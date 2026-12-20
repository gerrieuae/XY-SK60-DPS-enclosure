#!/usr/bin/env python3
"""Simulated XY-SK60 DPS: a Modbus-RTU slave on a USB-TTL adapter (CP2104, FT232, ...).

Stands in for the real XY-SK60 so the ESP32-C3 firmware in ../control can be tested over real
wires. Register map: ../docs/XY-SK60_Modbus_Protocol.pdf. See README.md for wiring and use.
"""
import argparse
import queue
import sys
import threading
import time

FC_READ, FC_WRITE_ONE, FC_WRITE_MANY = 0x03, 0x06, 0x10
EX_FUNCTION, EX_ADDRESS, EX_VALUE = 0x01, 0x02, 0x03
MAX_REGS = 32          # per request, from the manual
FRAME_GAP_S = 0.05     # silence after which a partial frame is abandoned (allows for USB delays)

V_SET, I_SET, VOUT, IOUT, POWER, UIN = range(0x00, 0x06)
AH_L, AH_H, WH_L, WH_H, OUT_H, OUT_M, OUT_S = range(0x06, 0x0D)
T_IN, T_EX, LOCK, PROTECT, CVCC, ONOFF = range(0x0D, 0x13)
MODEL, VERSION, SLAVE_ADD, BAUDRATE = range(0x16, 0x1A)
M0_V_SET, M0_I_SET = 0x50, 0x51

VALID = set(range(0x00, 0x24)) | set(range(0x30, 0x35))
for _group in range(10):                                   # memory groups M0-M9
    VALID |= set(range(0x50 + _group * 0x10, 0x5F + _group * 0x10))
READ_ONLY = set(range(VOUT, T_EX + 1)) | {CVCC, MODEL, VERSION}
ON_OFF_REGS = {LOCK, ONOFF}
NAMES = {V_SET: "V-SET", I_SET: "I-SET", LOCK: "LOCK", PROTECT: "PROTECT", ONOFF: "ONOFF",
         M0_V_SET: "M0 V-SET", M0_I_SET: "M0 I-SET"}
PROTECT_NAMES = ["normal", "OVP", "OCP", "OPP", "LVP", "OAH", "OHP", "OTP", "OEP", "OWH", "ICP",
                 "ETP"]
BAUD_CODES = {9600: 0, 14400: 1, 19200: 2, 38400: 3, 56000: 4, 57600: 5, 115200: 6}


def crc16(data):
    crc = 0xFFFF
    for byte in data:
        crc ^= byte
        for _ in range(8):
            crc = (crc >> 1) ^ 0xA001 if crc & 1 else crc >> 1
    return crc


def with_crc(body):
    return bytes(body) + crc16(body).to_bytes(2, "little")


def crc_ok(frame):
    return len(frame) >= 4 and crc16(frame[:-2]) == int.from_bytes(frame[-2:], "little")


class Psu:
    """Register contents plus a simple resistive-load model of the supply."""

    def __init__(self, address=1, baud=115200, load_ohms=10.0, uin=36.0):
        self.regs = dict.fromkeys(VALID, 0)
        self.load_ohms, self.uin = load_ohms, uin
        self.t_in, self.t_ex = 28.0, 0.0
        self.amp_hours = self.watt_hours = self.on_seconds = 0.0
        self.regs[SLAVE_ADD] = address
        self.regs[BAUDRATE] = BAUD_CODES.get(baud, 6)
        self.regs[MODEL], self.regs[VERSION] = 60, 100     # made up: real values are unknown
        self.write(V_SET, 500)                             # 5.00 V
        self.write(I_SET, 1000)                            # 1.000 A
        self.update(0.0)

    def write(self, reg, value):
        self.regs[reg] = value
        # M0 is the active group, so it mirrors the main setpoints.
        mirror = {V_SET: M0_V_SET, I_SET: M0_I_SET, M0_V_SET: V_SET, M0_I_SET: I_SET}.get(reg)
        if mirror is not None:
            self.regs[mirror] = value
        if reg == ONOFF and value:
            self.regs[PROTECT] = 0                         # switching on clears a past trip

    def trip(self, code):
        self.regs[PROTECT] = code
        if code:
            self.regs[ONOFF] = 0

    def update(self, dt):
        r = self.regs
        volts = amps = 0.0
        constant_current = False
        if r[ONOFF]:
            volts = min(r[V_SET] / 100, self.uin)          # buck converter: never above input
            limit = r[I_SET] / 1000
            if self.load_ohms is not None:
                amps = volts / self.load_ohms
                if amps > limit:
                    amps, volts, constant_current = limit, limit * self.load_ohms, True
            self.on_seconds += dt
            self.amp_hours += amps * dt / 3600
            self.watt_hours += volts * amps * dt / 3600
        r[VOUT], r[IOUT] = round(volts * 100), min(round(amps * 1000), 0xFFFF)
        r[POWER] = min(round(volts * amps * 100), 0xFFFF)
        r[UIN], r[CVCC] = round(self.uin * 100), int(constant_current)
        mah, mwh, secs = int(self.amp_hours * 1000), int(self.watt_hours * 1000), int(self.on_seconds)
        r[AH_L], r[AH_H] = mah & 0xFFFF, mah >> 16 & 0xFFFF
        r[WH_L], r[WH_H] = mwh & 0xFFFF, mwh >> 16 & 0xFFFF
        r[OUT_H], r[OUT_M], r[OUT_S] = secs // 3600, secs // 60 % 60, secs % 60
        r[T_IN], r[T_EX] = round(self.t_in * 10) & 0xFFFF, round(self.t_ex * 10) & 0xFFFF

    def summary(self):
        r = self.regs
        code = r[PROTECT]
        load = "open" if self.load_ohms is None else f"{self.load_ohms:g} ohm"
        return (f"output {'ON' if r[ONOFF] else 'off'}  set {r[V_SET] / 100:.2f}V "
                f"{r[I_SET] / 1000:.3f}A  out {r[VOUT] / 100:.2f}V {r[IOUT] / 1000:.3f}A "
                f"{r[POWER] / 100:.2f}W {'CC' if r[CVCC] else 'CV'}  in {self.uin:.2f}V  "
                f"load {load}  Tin {self.t_in:.1f}C  lock {r[LOCK]}  protect "
                f"{PROTECT_NAMES[code] if code < len(PROTECT_NAMES) else code}")


class Slave:
    """Modbus-RTU framing and function codes. feed() takes raw bytes and returns replies."""

    def __init__(self, psu, address=1, log=print):
        self.psu, self.address, self.log = psu, address, log
        self.buffer = bytearray()
        self.stats = dict(requests=0, writes=0, exceptions=0, junk_bytes=0, other_address=0)

    @staticmethod
    def _length(buf):
        """Expected request length, None if more bytes are needed, 0 if not a known function."""
        if len(buf) < 2:
            return None
        if buf[1] in (FC_READ, FC_WRITE_ONE):
            return 8
        if buf[1] == FC_WRITE_MANY:
            return None if len(buf) < 7 else 9 + buf[6]
        return 0

    def feed(self, data):
        self.buffer += data
        replies = []
        while self.buffer:
            length = self._length(self.buffer)
            if length is None or len(self.buffer) < length:
                break
            if length and crc_ok(self.buffer[:length]):
                frame = bytes(self.buffer[:length])
                del self.buffer[:length]
                reply = self.handle(frame)
                if reply:
                    replies.append(reply)
            elif length == 0 and crc_ok(self.buffer):      # valid frame, unsupported function
                frame = bytes(self.buffer)
                self.buffer.clear()
                reply = self.handle(frame)
                if reply:
                    replies.append(reply)
            elif length == 0 and self.buffer[0] == self.address and len(self.buffer) < 8:
                break                                      # may still become a valid frame
            else:                                          # noise: slide along to resynchronise
                del self.buffer[0]
                self.stats["junk_bytes"] += 1
        return replies

    def idle(self):
        """The line has gone quiet, so anything left over is not a complete request."""
        if self.buffer:
            self.stats["junk_bytes"] += len(self.buffer)
            self.buffer.clear()

    def _exception(self, function, code):
        self.stats["exceptions"] += 1
        self.log(f"exception {code:02X} returned for function {function:02X}")
        return with_crc([self.address, function | 0x80, code])

    def handle(self, frame):
        address, function = frame[0], frame[1]
        if address != self.address:
            self.stats["other_address"] += 1
            self.log(f"ignored request for address {address} (this is {self.address})")
            return None
        self.stats["requests"] += 1
        if function not in (FC_READ, FC_WRITE_ONE, FC_WRITE_MANY):
            return self._exception(function, EX_FUNCTION)
        start, word = int.from_bytes(frame[2:4], "big"), int.from_bytes(frame[4:6], "big")
        if function == FC_READ:
            if not 1 <= word <= MAX_REGS:
                return self._exception(function, EX_VALUE)
            wanted = range(start, start + word)
            if not VALID.issuperset(wanted):
                return self._exception(function, EX_ADDRESS)
            data = b"".join(self.psu.regs[reg].to_bytes(2, "big") for reg in wanted)
            return with_crc(bytes([address, function, len(data)]) + data)
        if function == FC_WRITE_ONE:
            values = {start: word}
        else:
            if not 1 <= word <= MAX_REGS or frame[6] != word * 2:
                return self._exception(function, EX_VALUE)
            values = {start + i: int.from_bytes(frame[7 + 2 * i:9 + 2 * i], "big")
                      for i in range(word)}
        if any(reg not in VALID or reg in READ_ONLY for reg in values):
            return self._exception(function, EX_ADDRESS)
        if any(reg in ON_OFF_REGS and value > 1 for reg, value in values.items()):
            return self._exception(function, EX_VALUE)
        for reg, value in values.items():
            self.psu.write(reg, value)
            self.log(f"write {NAMES.get(reg, f'0x{reg:04X}')} = {value}")
        self.psu.update(0.0)
        self.stats["writes"] += 1
        return with_crc(frame[:6])


class Server:
    """Connects a Slave to a serial port and applies any requested fault to its replies."""

    FAULTS = ("none", "silent", "crc", "exception", "slow")

    def __init__(self, port, slave, log=print, trace=False):
        self.port, self.slave, self.log, self.trace = port, slave, log, trace
        self.fault, self.slow_s = "none", 0.3
        self.last_rx = self.last_update = time.monotonic()
        self.first_request_seen = False

    def step(self):
        data = self.port.read(self.port.in_waiting or 1)   # blocks for the port's short timeout
        now = time.monotonic()
        self.slave.psu.update(now - self.last_update)
        self.last_update = now
        if not data:
            if now - self.last_rx > FRAME_GAP_S:
                self.slave.idle()
            return
        self.last_rx = now
        if self.trace:
            self.log("rx " + data.hex(" "))
        for reply in self.slave.feed(data):
            if not self.first_request_seen:
                self.first_request_seen = True
                self.log("first valid request received - the master is talking to us")
            self.send(reply)

    def send(self, reply):
        if self.fault == "silent":
            return
        if self.fault == "crc":
            reply = reply[:-1] + bytes([reply[-1] ^ 0xFF])
        elif self.fault == "exception":
            reply = with_crc([reply[0], reply[1] | 0x80, 0x04])
        elif self.fault == "slow":
            time.sleep(self.slow_s)
        self.port.write(reply)
        if self.trace:
            self.log("tx " + reply.hex(" "))


HELP = """Commands:
  status             show the simulated supply and message counts
  load <ohms>|open   change the load on the output (default 10 ohm)
  uin <volts>        input voltage
  tin <C> / tex <C>  internal / external temperature (tex 0 = no probe)
  trip <0-11>        trip a protection: 1 OVP, 2 OCP, 3 OPP, 4 LVP, 7 OTP ... (0 clears)
  lock <0|1>         panel key lock
  fault <type>       none, silent, crc, exception, or slow [ms]
  trace              show/hide raw bytes
  help / quit"""


def command(line, server):
    """Runs one console command. Returns False to quit."""
    words = line.split()
    if not words:
        return True
    name, args = words[0].lower(), words[1:]
    psu, log = server.slave.psu, server.log
    try:
        if name in ("quit", "exit", "q"):
            return False
        if name == "status":
            log(psu.summary())
            log("  ".join(f"{k} {v}" for k, v in server.slave.stats.items())
                + f"  fault {server.fault}")
            return True
        if name == "trace":
            server.trace = not server.trace
            return True
        if name == "load":
            ohms = None if args[0].lower() == "open" else float(args[0])
            if ohms is not None and not 0 < ohms < float("inf"):
                raise ValueError
            psu.load_ohms = ohms
        elif name == "uin":
            volts = float(args[0])
            if not 0 <= volts <= 100:
                raise ValueError
            psu.uin = volts
        elif name in ("tin", "tex"):
            degrees = float(args[0])
            if not -50 <= degrees <= 200:
                raise ValueError
            setattr(psu, "t_in" if name == "tin" else "t_ex", degrees)
        elif name == "trip":
            code = int(args[0])
            if not 0 <= code < len(PROTECT_NAMES):
                raise ValueError
            psu.trip(code)
        elif name == "lock":
            psu.write(LOCK, {"0": 0, "1": 1}[args[0]])
        elif name == "fault":
            if args[0] not in server.FAULTS:
                raise ValueError
            if args[0] == "slow" and len(args) > 1:
                delay = float(args[1]) / 1000
                if not 0 <= delay <= 10:
                    raise ValueError
                server.slow_s = delay
            server.fault = args[0]
            log(f"fault: {server.fault}")
            return True
        else:
            log(HELP)
            return True
    except (IndexError, ValueError, KeyError):
        log("not understood - type help")
        return True
    psu.update(0.0)
    log(psu.summary())
    return True


def find_adapter(list_ports):
    """Finds the one CP210x/FTDI adapter. The ESP32-C3's own USB port is never chosen."""
    ports = list(list_ports.comports())
    found = [p for p in ports if p.vid in (0x10C4, 0x0403)]
    if len(found) == 1:
        return found[0].device
    print("Found more than one adapter; choose with --port:" if found else
          "No CP210x or FTDI adapter found. Plug it in, or choose with --port:")
    for p in found or ports:
        print(f"  {p.device}  {p.description}")
    sys.exit(1)


def main():
    parser = argparse.ArgumentParser(description="Simulated XY-SK60 (Modbus-RTU slave)")
    parser.add_argument("--port", help="serial port, e.g. COM5 (default: find the adapter)")
    parser.add_argument("--baud", type=int, default=115200)
    parser.add_argument("--address", type=int, default=1, choices=range(1, 248), metavar="1-247")
    parser.add_argument("--trace", action="store_true", help="show raw bytes")
    args = parser.parse_args()
    try:
        import serial
        from serial.tools import list_ports
    except ImportError:
        sys.exit("pyserial is missing. Install it with: python -m pip install pyserial")

    def log(text):
        print(f"{time.strftime('%H:%M:%S')}  {text}", flush=True)

    name = args.port or find_adapter(list_ports)
    try:
        port = serial.Serial(name, args.baud, timeout=0.01, write_timeout=1)
    except serial.SerialException as error:
        sys.exit(f"Cannot open {name}: {error}")
    server = Server(port, Slave(Psu(args.address, args.baud), args.address, log), log, args.trace)
    log(f"simulated XY-SK60 on {name}, {args.baud} 8N1, address {args.address}. Type help.")

    commands = queue.Queue()

    def read_console():
        for line in sys.stdin:
            commands.put(line)

    threading.Thread(target=read_console, daemon=True).start()
    started, hinted = time.monotonic(), False
    try:
        while True:
            server.step()
            while not commands.empty():
                if not command(commands.get(), server):
                    return
            if not hinted and not server.first_request_seen and time.monotonic() - started > 10:
                hinted = True
                junk = server.slave.stats["junk_bytes"]
                log(f"no valid request yet, but {junk} unreadable bytes arrived: check baud and GND"
                    if junk else "nothing received yet: check TX/RX are crossed, GND is joined, "
                                 "and the board runs the real firmware (not ESP32-sim)")
    except KeyboardInterrupt:
        pass
    except serial.SerialException as error:
        sys.exit(f"Lost {name}: {error}")
    finally:
        port.close()


if __name__ == "__main__":
    main()
