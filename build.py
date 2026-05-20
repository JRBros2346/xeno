from PIL import Image
import os
import time

fheader = open("header.h", "w")
fvictory = open("victory.h", "w")
fdied = open("died.h", "w")
fwin = open("win.h", "w")


def map_texture():
    img = Image.open("textures/map.bmp")
    hi = 0
    lo = 0
    win = []
    for y in range(img.height):
        for x in range(img.width):
            pixel = img.getpixel((x, y))
            bit = pixel[0] == 0 and pixel[1] == 0 and pixel[2] == 0
            if y < 8:
                hi = (hi << 1) | bit
            else:
                lo = (lo << 1) | bit
            if pixel[0] == 128 and pixel[1] == 128 and pixel[2] == 128:
                win.append((x, y))
    hi_hi = (hi >> 64) & 0xFFFFFFFFFFFFFFFF
    hi_lo = hi & 0xFFFFFFFFFFFFFFFF
    lo_hi = (lo >> 64) & 0xFFFFFFFFFFFFFFFF
    lo_lo = lo & 0xFFFFFFFFFFFFFFFF
    fheader.write(
        "const unsigned __int128 MAP[2] = {{\n"
        "    ((unsigned __int128)0x{:016x}ULL << 64 | 0x{:016x}ULL),\n"
        "    ((unsigned __int128)0x{:016x}ULL << 64 | 0x{:016x}ULL),\n"
        "}};\n".format(hi_hi, hi_lo, lo_hi, lo_lo)
    )
    fwin.write("bool win(int x, int y) {\n")
    for x, y in win:
        fwin.write(f"    if (x == {x} && y == {y}) return true;\n")
    fwin.write("    return false;\n")
    fwin.write("}\n")


def rgb_to_ansi256(r, g, b):
    if r == g == b:
        # Grayscale approximation
        if r < 8:
            return 16
        if r > 248:
            return 231
        return round(((r - 8) / 247) * 24) + 232

    # Color cube (6x6x6)
    r_val = round(r / 255 * 5)
    g_val = round(g / 255 * 5)
    b_val = round(b / 255 * 5)
    return 16 + 36 * r_val + 6 * g_val + b_val


def wall_texture():
    img = Image.open("textures/wall.bmp")
    content = [0 for _ in range(16)]
    for y in range(img.height):
        for x in range(img.width):
            pixel = img.getpixel((x, y))
            code = rgb_to_ansi256(*pixel)
            content[y] |= (code & 0xFF) << (8 * (15 - x))
    fheader.write("const unsigned __int128 WALL[16] = {\n")
    for row in content:
        hi = (row >> 64) & 0xFFFFFFFFFFFFFFFF
        lo = row & 0xFFFFFFFFFFFFFFFF
        fheader.write(
            f"    ((unsigned __int128)0x{hi:016x}ULL << 64 | 0x{lo:016x}ULL),\n"
        )
    fheader.write("};\n")


def died():
    with open("textures/died.ascii", "r") as fin:
        lines = [line.rstrip("\n") for line in fin]
    width = max(len(line) for line in lines)
    fdied.write("char* died(int i) {\n")
    for i, line in enumerate(lines):
        fdied.write(f'    if (i == {i}) return "{line.replace("\\", "\\\\")}";\n')
    fdied.write("    return NULL;\n")
    fdied.write("}\n")
    fheader.write(f"#define DIED_WIDTH {width}\n")
    fheader.write(f"#define DIED_HEIGHT {len(lines)}\n")


def sixel():
    header = "\\x1bPq"
    for r in range(6):
        for g in range(6):
            for b in range(6):
                code = 16 + r * 36 + g * 6 + b
                rr = 100 * (r * 8 + 11 if r != 0 else 0) // 51
                gg = 100 * (g * 8 + 11 if g != 0 else 0) // 51
                bb = 100 * (b * 8 + 11 if b != 0 else 0) // 51
                header += f"#{code};2;{rr};{gg};{bb}"
    for gray in range(24):
        l = gray * 10 + 8
        code = 232 + gray
        header += f"#{code};2;{l};{l};{l}"
    fheader.write(f'#define SIXEL_HEADER "{header}"\n')
    fheader.write('#define SIXEL_FOOTER "\\x1b\\\\"\n')


def victory():
    img = Image.open("textures/victory.bmp")
    content = [0 for _ in range(img.width * img.height)]
    for y in range(img.height):
        for x in range(img.width):
            pixel = img.getpixel((x, y))
            code = rgb_to_ansi256(*pixel)
            content[y * img.width + x] = str(code)
    fvictory.write("unsigned char victory[] = {\n")
    for y in range(img.height):
        fvictory.write(
            f"    {', '.join(content[y * img.width : (y + 1) * img.width])},\n"
        )
    fvictory.write("};\n")
    fvictory.write(f"#define VWIDTH {img.width}\n")
    fvictory.write(f"#define VHEIGHT {img.width}\n")


map_texture()
wall_texture()
died()
sixel()
victory()


fheader.close()
fdied.close()
fwin.close()
fvictory.close()


os.system("clang main.c -o xeno -lm")
