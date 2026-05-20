import sys
from pathlib import Path

if len(sys.argv) != 2:
    print("usage: player.py <binary>")
    sys.exit(1)

fn = Path(sys.argv[1])
data = fn.read_bytes()

orig = bytes.fromhex("0000c03f0000684100000000")  # 1.5, 14.5, 0.0
patch = bytes.fromhex("000028410000f04000000000")  # 10.5, 7.5, 0.0

off = data.find(orig)
if off == -1:
    print("original player pattern not found; aborting.")
    sys.exit(2)

output = fn.with_name(fn.name + "-patched")
newdata = data[:off] + patch + data[off + len(patch) :]
output.write_bytes(newdata)
print("Patched file at offset 0x{:x}".format(off))
print("You can run the patched binary now.")
