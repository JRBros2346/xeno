import sys
from binascii import hexlify

if len(sys.argv) != 2:
    print("Usage: player.py <binary>")
    sys.exit(1)

fn = sys.argv[1]
orig = bytes.fromhex("0000c03f0000684100000000")  # 1.5, 14.5, 0.0 little endian
data = open(fn, "rb").read()
off = data.find(orig)
if off == -1:
    print("Pattern not found")
else:
    print("Found at offset 0x{:x} ({})".format(off, off))
