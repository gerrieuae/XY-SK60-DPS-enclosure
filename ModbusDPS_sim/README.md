# ModbusDPS_sim: a simulated XY-SK60

Makes a PC with a USB-TTL adapter (CP2104 or FT232) behave like an XY-SK60 on Modbus-RTU, so the
ESP32-C3 Super Mini can be tested over real wires without the real supply. The Super Mini is the
Modbus **master**; this program is the **slave** (address 1, 115200 8N1).

## Wiring

| USB-TTL adapter | ESP32-C3 Super Mini |
|---|---|
| TX (TXD) | RX (GPIO20) |
| RX (RXD) | TX (GPIO21) |
| GND | GND |

- **Use 3.3 V logic.** Many FT232 boards have a 3.3 V / 5 V jumper: set it to 3.3 V. The C3's pins
  are not 5 V tolerant.
- **Leave the adapter's VCC / 3V3 / 5V pin unconnected.** Power the Super Mini from its own USB port.

## Run

The Super Mini needs the real firmware, not the simulated one:

    cd control
    pio run -e ESP32 -t upload

Then, in Windows (Python 3 and `python -m pip install pyserial`):

    cd ModbusDPS_sim
    python dps_sim.py

It finds the adapter by itself; otherwise use `--port COM5`. `--trace` shows the raw bytes. Open
http://xy-sk60.local and use the page as normal: writes appear in the simulator's window.

Type `help` for the commands: change the load, input voltage or temperature, trip a protection, or
make the replies fail (`fault silent`, `fault crc`, `fault exception`, `fault slow`) to see how the
firmware copes. The firmware waits 200 ms for a reply and retries 3 times.

## Limits

Built from the manual, not from a real unit. These parts are assumptions:

- which error code an invalid request gets, and that read-only registers refuse writes
- the model and version numbers
- that switching the output on clears a protection trip

Protections only trip by command; the limits stored in the memory groups are not acted on. Writing
the address or baud rate register stores the value but does not change the link.

## Tests

    python -m unittest -v

The test messages include the three worked examples from the manual, checksums included.
