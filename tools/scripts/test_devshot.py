import base64
import io
import struct
import tempfile
import unittest
import zlib
from pathlib import Path
from unittest.mock import patch

import devshot


class DecoderTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.raw = b"\xe0\x07" * (466 * 466)
        crc = zlib.crc32(cls.raw)
        cls.dump = [f"FBBEGIN bench 466 466 rgb565le crc32={crc:08x}".encode()]
        cls.dump.extend(b"FB:" + base64.b64encode(cls.raw[i:i+378])
                        for i in range(0, len(cls.raw), 378))
        cls.dump.append(b"FBEND bench")

    def test_frame_and_png(self):
        frame = devshot.decode_frame(self.dump, "bench")
        self.assertEqual(frame, self.raw)
        data = devshot.png(frame)
        self.assertEqual(struct.unpack_from(">II", data, 16), (466, 466))
        n = struct.unpack_from(">I", data, 33)[0]
        self.assertEqual(data[37:41], b"IDAT")
        rgb = zlib.decompress(data[41:41+n])
        center = 233 * (1 + 466 * 3) + 1 + 233 * 3
        self.assertEqual(rgb[center:center+3], b"\0\xff\0")
        self.assertEqual(rgb[1:4], b"\0\0\0")

    def test_bad_crc(self):
        with self.assertRaisesRegex(devshot.ShotError, "CRC"):
            devshot.decode_frame([self.dump[0][:-8] + b"00000000", *self.dump[1:]], "bench")

    def test_truncated(self):
        for dump in (self.dump[:-1], self.dump[:-2] + self.dump[-1:]):
            with self.assertRaises(devshot.ShotError):
                devshot.decode_frame(dump, "bench")

    def test_refusal_leaves_no_file_or_console_output(self):
        with tempfile.TemporaryDirectory() as tmp, patch("devshot.open_port"), \
                patch("devshot.serial_lines", return_value=[b"SHOTERR passkey"]), \
                patch("sys.stdout", new_callable=io.StringIO) as out, \
                patch("sys.stderr", new_callable=io.StringIO) as err:
            with self.assertRaises(devshot.PasskeyVisible):
                devshot.main(["--port", "mock", "--out", tmp])
            self.assertEqual(list(Path(tmp).iterdir()), [])
            self.assertEqual(out.getvalue() + err.getvalue(), "")

    def test_control_lines_set_before_open(self):
        with patch("serial.Serial") as constructor:
            port = constructor.return_value

            def verify():
                self.assertFalse(any([port.dtr, port.rts, port.dsrdtr, port.rtscts]))
                self.assertIs(port.exclusive, True)

            port.open.side_effect = verify
            devshot.open_port("mock")
            constructor.assert_called_once_with()
            port.open.assert_called_once_with()


if __name__ == "__main__":
    unittest.main()
