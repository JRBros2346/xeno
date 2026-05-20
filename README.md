# Writeup — Recovering the embedded ANSI-256 flag by binary patching

**Summary.**
You are given only a compiled Linux binary (a small terminal raycast game). The flag is displayed as an ANSI-256 image when the player reaches the victory tile; the game stores that image as a raw byte array (`victory`, palette indexes) inside the binary. The binary initializes the player position to the static C array:

```c
static float player[3] = { 1.5f, 14.5f, 0.0f };
```

We can recover the flag by *changing* that initial position in the **binary** so the game starts the player on the victory tile (or very near it). Two practical approaches:

* **Preferred (easy, reliable):** Patch the binary file on disk (static patch) to change the 3 floats to `10.5f, 7.5f, 0.0f` (or whatever coordinates put you on the victory tile). Run the patched binary and it will immediately show the victory ANSI-256 image (the flag).
* **Alternative (runtime):** Use `gdb`/`ptrace` or `LD_PRELOAD` to modify the in-memory bytes before the first frame is rendered. (I’ll focus on the static patch here.)

Below I give step-by-step instructions, exact byte values needed, and a safe Python patcher you can use.

---

## Why this works

* `player` is a static globally initialized array of 3 floats. Static initializers are embedded in the binary (in `.data` or `.rodata`).
* The binary stores IEEE-754 little-endian 32-bit floats. The initial values `1.5f`, `14.5f`, `0.0f` therefore appear as a 12-byte sequence inside the binary.
* We search for that 12-byte pattern, replace it with the bytes for `10.5f`, `7.5f`, `0.0f` (also 12 bytes).
* After patching, running the binary will start the player at a different map coordinate (10.5, 7.5) and trigger `victory()` (or make reaching it trivial). The game prints the ANSI256 image to the terminal (sixel/ANSI sequences). That image is the flag.

---

## Float byte values (IEEE-754 little-endian)

(Use these exact bytes when patching.)

| float | hex (little-endian bytes) |
| ----- | ------------------------: |
| 1.5   |             `00 00 c0 3f` |
| 14.5  |             `00 00 68 41` |
| 0.0   |             `00 00 00 00` |
| 10.5  |             `00 00 28 41` |
| 7.5   |             `00 00 f0 40` |

So the original 12-byte pattern for `player` is:

```
00 00 c0 3f 00 00 68 41 00 00 00 00
```

and the desired patched 12-byte pattern to set `player={10.5f,7.5f,0.0f}` is:

```
00 00 28 41 00 00 f0 40 00 00 00 00
```

---

## Step 1 — Find the bytes in the binary

Use a short Python snippet to find the offset (this is robust and avoids dealing with text tool pitfalls):

```bash
# usage: ./find_player.py path/to/game_binary
cat > find_player.py <<'PY'
import sys
from binascii import hexlify

if len(sys.argv) != 2:
    print("Usage: find_player.py <binary>")
    sys.exit(1)

fn = sys.argv[1]
orig = bytes.fromhex("0000c03f0000684100000000")  # 1.5, 14.5, 0.0 little endian
data = open(fn, "rb").read()
off = data.find(orig)
if off == -1:
    print("Pattern not found")
else:
    print("Found at offset 0x{:x} ({})".format(off, off))
PY

python3 find_player.py ./game_binary
```

If the pattern occurs multiple times (edge case), the script will find the first occurrence. If it does not find the exact pattern, try searching just for the first two floats `1.5f`/`14.5f` (8 bytes) or use a hexdump to visually inspect nearby bytes. In practice, the 12 bytes are highly likely to be unique.

---

## Step 2 — Patch the binary (safe static patch)

Here is a safe Python patcher that:

* Locates the pattern,
* Writes a backup copy,
* Patches the bytes in place.

```bash
# usage: python3 patch_player.py game_binary
cat > patch_player.py <<'PY'
import sys
from pathlib import Path

if len(sys.argv) != 2:
    print("usage: patch_player.py <binary>")
    sys.exit(1)

fn = Path(sys.argv[1])
data = fn.read_bytes()

orig = bytes.fromhex("0000c03f0000684100000000")    # 1.5, 14.5, 0.0
patch = bytes.fromhex("000028410000f04000000000")   # 10.5, 7.5, 0.0

off = data.find(orig)
if off == -1:
    print("original player pattern not found; aborting.")
    sys.exit(2)

backup = fn.with_suffix(fn.suffix + ".bak")
if not backup.exists():
    backup.write_bytes(data)
    print("Backup written to", backup)

newdata = data[:off] + patch + data[off+len(patch):]
fn.write_bytes(newdata)
print("Patched file at offset 0x{:x}".format(off))
print("You can run the patched binary now.")
PY

python3 patch_player.py ./game_binary
```

**Important:** Keep the `.bak` file so you can restore the original binary. Don’t patch repeatedly without backing up.

---

## Step 3 — Run the patched binary

Run the binary in a real terminal (not in some simple stdout capture or non-TTY environment) because it outputs ANSI graphics and uses terminal alternate buffer:

```bash
chmod +x ./game_binary
./game_binary
```

* The game uses the alternate screen (`\033[?1049h`) and sixel/ANSI 256 output to draw the flag. You will likely immediately see the victory image or be able to step into the victory area with little/no movement.
* If the game expects you to press a key, simply press any key; the victory routine prints the ANSI image immediately so you should see the flag.

---

## Alternative: Runtime patch via `gdb` (no disk modification)

If you prefer not to modify the file on disk, you can also patch the memory after program start but before the game uses `player`. Example `gdb` steps:

1. Start program but stop at `main` or early:

   ```bash
   gdb --args ./game_binary
   (gdb) break main
   (gdb) run
   ```
2. Find the global data address by searching memory for the `1.5f 14.5f 0.0f` pattern (use `find`):

   ```gdb
   (gdb) find &__data_start, +0x200000, 0x00,0x00,0xc0,0x3f, 0x00,0x00,0x68,0x41, 0x00,0x00,0x00,0x00
   ```

   `__data_start` symbol may differ; you can use numeric address ranges from `/proc/<pid>/maps`. If you find an address `0x601050` for example, patch floats:

   ```gdb
   (gdb) set {float}0x601050 = 10.5
   (gdb) set {float}0x601054 = 7.5
   (gdb) continue
   ```

   Then the running process will use the patched player position.

(This is more fiddly but useful if you cannot overwrite the binary.)

---

## Extracting the embedded image directly (forensics, optional)

You can also extract the `victory` byte array from the binary and convert it to a visible PNG without running the game:

1. Use `objdump -s --section .rodata <binary>` or `readelf -W -x .rodata <binary>` to dump `.rodata` and look for a large contiguous region of byte values that are mostly in range `0–255` and length `W*H` (the victory image size). Often the `victory` array is placed in `.rodata` nearby other constants (like `VWIDTH`/`VHEIGHT`).
2. If you can find `VWIDTH` and `VHEIGHT` integers in the binary (search for the small integer constants), you can try extracting the following `W*H` bytes and interpret them as an 8-bit indexed image:

   ```python
   from PIL import Image
   data = open("extracted_bytes.bin","rb").read()
   img = Image.frombytes('P', (VWIDTH, VHEIGHT), data)
   img = img.convert('RGB')
   img.save('flag.png')
   ```
3. Converting indexed values to actual RGB requires a palette; if the ASCII image is ANSI256, you can map indices to the standard xterm-256 palette to convert to colors.

> Note: this forensic extraction path is feasible but can require a bit more reverse engineering (finding VWIDTH/VHEIGHT and the correct offset). Since you already know the easiest route is to force victory by altering `player`, the patch approach is usually much faster.

---

## Caveats, tips and safety

* Always make a backup before you overwrite the binary.
* Ensure the patched bytes are aligned and you only modify the 12 bytes for the three floats — changing nearby data can crash the program.
* Use a proper terminal (e.g., `xterm`, `kitty`, `gnome-terminal`) since the flag is shown with ANSI/terminal graphics; some terminals interpret sixel differently — `kitty` and `xterm` variants should work. If sixel is used, ensure your terminal supports sixel or the program also writes fallback ANSI 256 color sequences.
* If the patched position doesn’t immediately show victory, try a few different nearby coordinates (e.g., `10.5, 8.5`, `9.5, 7.5`), simply by editing the patch bytes to different float values.

---

## Quick checklist

1. `find_player.py` → locate the 12-byte `player` initializer.
2. `patch_player.py` → backup and patch to `10.5,7.5,0.0`.
3. `chmod +x game_binary && ./game_binary` → see the flag image on the terminal.
