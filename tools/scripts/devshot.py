#!/usr/bin/env python3
"""Capture a launcher screenshot. Script files contain a name or 'shot NAME' per line."""
import argparse
import base64
import binascii
import re
import struct
import sys
import time
import zlib
from pathlib import Path

SIDE = 466
FRAME_BYTES = SIDE * SIDE * 2
NAME = re.compile(r"[A-Za-z0-9_-]{1,64}")
HEADER = re.compile(rb"FBBEGIN ([A-Za-z0-9_-]{1,64}) 466 466 rgb565le crc32=([0-9a-fA-F]{8})")


class ShotError(Exception):
    pass


class PasskeyVisible(ShotError):
    pass


def decode_frame(lines, name):
    """Return verified RGB565LE pixels. Device console text is never echoed."""
    pixels = bytearray()
    crc = None
    for raw in lines:
        line = raw.rstrip(b"\r\n")
        if line == b"SHOTERR passkey":
            raise PasskeyVisible()
        if line.startswith(b"SHOTERR "):
            raise ShotError("Device refused the screenshot")
        if line.startswith(b"FBBEGIN "):
            header = HEADER.fullmatch(line)
            if crc is not None or not header or header[1] != name.encode("ascii"):
                raise ShotError("Unexpected frame header")
            crc = int(header[2], 16)
        elif crc is not None and line.startswith(b"FB:"):
            if len(line) > 515:
                raise ShotError("Oversized framebuffer line")
            try:
                pixels.extend(base64.b64decode(line[3:], validate=True))
            except binascii.Error:
                raise ShotError("Invalid framebuffer encoding") from None
            if len(pixels) > FRAME_BYTES:
                raise ShotError("Oversized framebuffer")
        elif crc is not None and line.startswith(b"FBEND"):
            if line != b"FBEND " + name.encode("ascii") or len(pixels) != FRAME_BYTES:
                raise ShotError("Incomplete framebuffer")
            if zlib.crc32(pixels) != crc:
                raise ShotError("Framebuffer CRC mismatch")
            return pixels
    raise ShotError("Timed out or truncated before FBEND")


def png(pixels):
    """RGB8 PNG using the QEMU harness's channel expansion and circular mask."""
    pitch = 1 + SIDE * 3
    scanlines = bytearray(SIDE * pitch)
    radius = SIDE // 2
    for y in range(SIDE):
        for x in range(SIDE):
            if (x - radius)**2 + (y - radius)**2 > radius**2:
                continue
            i = 2 * (y * SIDE + x)
            v = pixels[i] | (pixels[i + 1] << 8)
            j = y * pitch + 1 + x * 3
            scanlines[j] = (v >> 11) * 255 // 31
            scanlines[j + 1] = ((v >> 5) & 63) * 255 // 63
            scanlines[j + 2] = (v & 31) * 255 // 31

    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))

    header = struct.pack(">IIBBBBB", SIDE, SIDE, 8, 2, 0, 0, 0)
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) + chunk(b"IDAT", zlib.compress(scanlines)) + chunk(b"IEND", b"")


def open_port(path):
    import serial
    port = serial.Serial()
    port.port = path
    port.baudrate = 2000000
    port.timeout = 0.25
    port.write_timeout = 1
    port.exclusive = True
    port.dtr = port.rts = port.dsrdtr = port.rtscts = False
    port.open()
    return port


def serial_lines(port):
    deadline = time.monotonic() + 30
    pending = b""
    while time.monotonic() < deadline:
        block = port.read(max(1, min(8192, port.in_waiting)))
        lines = (pending + block).split(b"\n")
        pending = lines.pop()
        if len(pending) > 8192:
            raise ShotError("Unterminated console line")
        yield from lines


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", required=True)
    parser.add_argument("--out", type=Path, required=True)
    source = parser.add_mutually_exclusive_group()
    source.add_argument("--name", default="shot")
    source.add_argument("--script", type=Path)
    args = parser.parse_args(argv)
    names = [args.name]
    if args.script:
        names = [line.removeprefix("shot ").strip()
                 for raw in args.script.read_text().splitlines()
                 if (line := raw.strip()) and not line.startswith("#")]
    if not names or any(not NAME.fullmatch(name) for name in names):
        raise ShotError("Expected a screenshot name of 1–64 letters, digits, hyphens or underscores")

    with open_port(args.port) as port:
        for name in names:
            port.write(f"shot {name}\n".encode("ascii"))
            data = png(decode_frame(serial_lines(port), name))
            args.out.mkdir(parents=True, exist_ok=True)
            (args.out / f"{name}.png").write_bytes(data)


if __name__ == "__main__":
    try:
        main()
    except PasskeyVisible:
        sys.exit(1)
    except (ShotError, OSError) as error:
        sys.exit(str(error))
