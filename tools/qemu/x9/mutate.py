#!/usr/bin/env python3
"""#8 Y-lite QEMU tests: patch a merged 16 MB flash image in place. usage: mutate.py <flash.bin> <mutation>
Table Q offsets: otadata 0xd000 (2 x 4 KB sectors), factory 0x410000, ota_0 0x20000, table 0x8000."""
import sys, struct, zlib
f, m = sys.argv[1], sys.argv[2]
OTADATA, PT, FACT = 0xd000, 0x8000, 0x410000
VALID, UNDEF = 2, 0xffffffff
def entry(seq, state):
    e = struct.pack('<I', seq) + b'\xff' * 20 + struct.pack('<I', state)
    return e + struct.pack('<I', zlib.crc32(struct.pack('<I', seq), 0xffffffff))   # == esp_rom_crc32_le(UINT32_MAX, &seq, 4)
d = bytearray(open(f, 'rb').read())
def seed_valid_ota0(sector=0):
    d[OTADATA:OTADATA + 0x2000] = b'\xff' * 0x2000
    o = OTADATA + 0x1000 * sector
    d[o:o + 32] = entry(1, VALID)
if m == 'seed-valid':          # a stale bootable otadata (like an app that marked itself valid): selects ota_0
    seed_valid_ota0()
elif m == 'midcut':            # power cut in the middle of an otadata erase: sector 0 half erased (CRC-bad), sector 1 VALID
    d[OTADATA:OTADATA + 0x2000] = b'\xff' * 0x2000
    d[OTADATA:OTADATA + 32] = entry(1, VALID)
    d[OTADATA + 24] = 0x13                        # flip bits in state: CRC no longer matches
    d[OTADATA + 0x1000:OTADATA + 0x1000 + 32] = entry(2, VALID)
elif m == 'corrupt-pt':        # partition table MD5 mismatch + a bootable otadata
    seed_valid_ota0()
    d[PT + 12] ^= 0x20                            # flip one bit of the first entry's name
elif m == 'corrupt-factory':   # keeps the 0xE9 magic, breaks the body (checksum/SHA) + a bootable otadata
    seed_valid_ota0()
    assert d[FACT] == 0xE9
    d[FACT + 0x20000] ^= 0xFF
else:
    sys.exit('unknown mutation ' + m)
open(f, 'wb').write(d)
print('mutated', m)
