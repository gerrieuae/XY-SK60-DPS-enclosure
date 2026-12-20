"""Run with: python -m unittest -v   (no adapter or pyserial needed)"""
import unittest

import dps_sim as sim


def quiet(_text):
    pass


class FakePort:
    """Delivers queued chunks one read at a time, like USB packets."""

    def __init__(self, chunks):
        self.chunks, self.sent = list(chunks), b""
        self.in_waiting = 0

    def read(self, _size):
        return self.chunks.pop(0) if self.chunks else b""

    def write(self, data):
        self.sent += data


class SimTest(unittest.TestCase):
    def setUp(self):
        self.psu = sim.Psu()
        self.slave = sim.Slave(self.psu, 1, quiet)

    def ask(self, *body):
        return b"".join(self.slave.feed(sim.with_crc(bytes(body))))

    def regs(self, reply):
        return [int.from_bytes(reply[i:i + 2], "big") for i in range(3, len(reply) - 2, 2)]

    # Complete frames, CRCs included, from the manual's section 3.
    def test_manual_example_1_read(self):
        self.psu.regs[sim.VOUT], self.psu.regs[sim.IOUT] = 0x01F4, 0x05DC
        self.assertEqual(self.slave.feed(bytes.fromhex("01030002000265CB")),
                         [bytes.fromhex("01030401F405DCB8F4")])

    def test_manual_example_2_write_single(self):
        frame = bytes.fromhex("0106000009608FB2")
        self.assertEqual(self.slave.feed(frame), [frame])
        self.assertEqual(self.psu.regs[sim.V_SET], 2400)

    def test_manual_example_3_write_multiple(self):
        self.assertEqual(self.slave.feed(bytes.fromhex("01100000000204096005DCF2E4")),
                         [bytes.fromhex("01100000000241C8")])
        self.assertEqual((self.psu.regs[sim.V_SET], self.psu.regs[sim.I_SET]), (2400, 1500))

    def test_firmware_poll_and_controls(self):
        self.ask(1, 6, 0, 0, *(1200).to_bytes(2, "big"))
        self.ask(1, 6, 0, 1, *(2000).to_bytes(2, "big"))
        self.ask(1, 6, 0, 0x12, 0, 1)
        reply = self.ask(1, 3, 0, 0, 0, 19)                # the firmware's routine poll
        self.assertEqual(len(reply), 43)
        self.assertEqual(self.regs(reply)[:6], [1200, 2000, 1200, 1200, 1440, 3600])
        self.assertEqual(self.regs(reply)[17:], [0, 1])    # CV, on

    def test_constant_current(self):
        self.psu.load_ohms = 2.0
        self.psu.write(sim.ONOFF, 1)
        self.psu.update(0)
        self.assertEqual([self.psu.regs[r] for r in (sim.VOUT, sim.IOUT, sim.CVCC)], [200, 1000, 1])

    def test_trip_turns_output_off_until_switched_on(self):
        self.psu.write(sim.ONOFF, 1)
        self.psu.trip(2)
        self.assertEqual((self.psu.regs[sim.ONOFF], self.psu.regs[sim.PROTECT]), (0, 2))
        self.ask(1, 6, 0, 0x12, 0, 1)
        self.assertEqual((self.psu.regs[sim.ONOFF], self.psu.regs[sim.PROTECT]), (1, 0))

    def test_errors(self):
        self.assertEqual(self.ask(1, 3, 0x0F, 0, 0, 1)[1:3], b"\x83\x02")   # unknown register
        self.assertEqual(self.ask(1, 3, 0, 0, 0, 33)[1:3], b"\x83\x03")     # too many
        self.assertEqual(self.ask(1, 6, 0, 2, 0, 1)[1:3], b"\x86\x02")      # read-only
        self.assertEqual(self.ask(1, 6, 0, 0x12, 0, 2)[1:3], b"\x86\x03")   # on/off is 0 or 1
        self.assertEqual(self.ask(1, 4, 0, 0, 0, 1)[1:3], b"\x84\x01")      # function 4

    def test_ignores_bad_crc_and_other_addresses(self):
        self.assertEqual(self.slave.feed(bytes.fromhex("01030002000265CC")), [])
        self.slave.idle()
        self.assertEqual(self.ask(2, 3, 0, 2, 0, 2), b"")
        self.assertEqual(len(self.ask(1, 3, 0, 2, 0, 2)), 9)

    def test_recovers_after_boot_rom_text(self):
        text = b"ESP-ROM:esp32c3-api1-20210207\r\nentry 0x403cc710\r\n"
        self.slave.feed(text)
        self.slave.idle()
        self.assertEqual(len(self.ask(1, 3, 0, 2, 0, 2)), 9)

    def test_server_split_frames_and_faults(self):
        frame = bytes.fromhex("01030002000265CB")
        for fault, check in (("none", lambda r: len(r) == 9 and sim.crc_ok(r)),
                             ("silent", lambda r: r == b""),
                             ("crc", lambda r: len(r) == 9 and not sim.crc_ok(r)),
                             ("exception", lambda r: r[1] == 0x83 and sim.crc_ok(r))):
            port = FakePort([frame[:3], frame[3:]])
            server = sim.Server(port, self.slave, quiet)
            server.fault = fault
            server.step()
            server.step()
            self.assertTrue(check(port.sent), fault)

    def test_commands(self):
        server = sim.Server(FakePort([]), self.slave, quiet)
        self.assertTrue(sim.command("load 5", server))
        self.assertEqual(self.psu.load_ohms, 5)
        for bad in ("load 0", "load", "trip 99", "lock 2", "fault x", "tin nan"):
            self.assertTrue(sim.command(bad, server))
        self.assertEqual((self.psu.load_ohms, server.fault, self.psu.t_in), (5, "none", 28.0))
        self.assertFalse(sim.command("quit", server))


if __name__ == "__main__":
    unittest.main()
