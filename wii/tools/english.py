"""Puts the game's menu pictures with English words into one file for the SD card.

    python wii/tools/english.py <folder holding PSP_GAME> lang/en_images.txt <folder for the pictures> <english.bin>

Tools/lang_images.py makes the pictures. Needs Pillow.

The file lists places in DivaDataList.afs and what to read there instead (english.c does it). A
picture stays a 256 colour one in the original's palette, as the game and the TV's memory are used
to, and has to fit the room the original has in the archive, so that nothing moves. What it makes is
the game's art: it stays on your computer and your SD card.
"""
import os
import struct
import sys
import zlib

from PIL import Image

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'Tools'))
import lang_images as li

SECTOR = 0x800


def chunks(data):
    at = 8
    while at < len(data):
        n = struct.unpack('>I', data[at:at + 4])[0]
        yield data[at + 4:at + 8], data[at + 8:at + 8 + n]
        at += n + 12


def indices_of(data, w, h):
    raw = zlib.decompress(b''.join(b for k, b in chunks(data) if k == b'IDAT'))
    rows, before = [], bytes(w)
    for y in range(h):
        kind, line = raw[y * (w + 1)], bytearray(raw[y * (w + 1) + 1:(y + 1) * (w + 1)])
        for x in range(w):
            a, b, c = (line[x - 1] if x else 0), before[x], (before[x - 1] if x else 0)
            if kind == 1: line[x] = (line[x] + a) & 255
            elif kind == 2: line[x] = (line[x] + b) & 255
            elif kind == 3: line[x] = (line[x] + (a + b) // 2) & 255
            elif kind == 4:
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                line[x] = (line[x] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        rows.append(line)
        before = line
    return rows


def packed(rows):
    best = None
    for kind in (0, 1, 2):
        raw = bytearray()
        for y, line in enumerate(rows):
            raw.append(kind)
            if kind == 0: raw += line
            elif kind == 1: raw += bytes((line[x] - (line[x - 1] if x else 0)) & 255 for x in range(len(line)))
            else: raw += bytes((line[x] - (rows[y - 1][x] if y else 0)) & 255 for x in range(len(line)))
        for strategy in (zlib.Z_DEFAULT_STRATEGY, zlib.Z_FILTERED, zlib.Z_RLE):
            c = zlib.compressobj(9, zlib.DEFLATED, 15, 9, strategy)
            z = c.compress(bytes(raw)) + c.flush()
            if best is None or len(z) < len(best): best = z
    return best


def convert(original, made):
    """`made`'s picture as the original's kind of PNG. Also the largest colour difference."""
    w, h, old = li.decode_png(original)
    _, _, new = li.decode_png(made)
    rows = indices_of(original, w, h)
    parts = dict((k, b) for k, b in chunks(original) if k in (b'IHDR', b'PLTE', b'tRNS'))
    plte = bytearray(parts[b'PLTE'].ljust(768, b'\0'))
    trns = bytearray(parts.get(b'tRNS', b'').ljust(256, b'\xff'))
    changed = {}
    for y in range(h):
        for x in range(w):
            if new[y][x] != old[y][x]: changed.setdefault(tuple(new[y][x]), []).append((x, y))
    gone = {p for spots in changed.values() for p in spots}
    used = {rows[y][x] for y in range(h) for x in range(w) if (x, y) not in gone}
    free = [i for i in range(256) if i not in used]
    worst = 0
    colours = {}
    for i in used: colours.setdefault((plte[i * 3], plte[i * 3 + 1], plte[i * 3 + 2], trns[i]), i)
    for colour, spots in sorted(changed.items(), key=lambda c: -len(c[1])):
        if colour not in colours and free:
            i = free.pop(0)
            plte[i * 3:i * 3 + 3] = bytes(colour[:3])
            trns[i] = colour[3]
            colours[colour] = i
        if colour in colours: i = colours[colour]
        else:
            near = min(colours, key=lambda c: sum((c[k] - colour[k]) ** 2 for k in range(4)))
            worst = max(worst, max(abs(near[k] - colour[k]) for k in range(4)))
            i = colours[near]
        for x, y in spots: rows[y][x] = i

    def chunk(kind, body):
        return struct.pack('>I', len(body)) + kind + body + struct.pack('>I', zlib.crc32(kind + body))
    png = b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', parts[b'IHDR']) + chunk(b'PLTE', bytes(plte))
    return png + chunk(b'tRNS', bytes(trns)) + chunk(b'IDAT', packed(rows)) + chunk(b'IEND', b''), worst


def draw_title(font, target, x, y, text, colour, clip, edge=None):
    """A song's title in the large font as it is, shadow and all, and half as large again if it fits.
    lang_images.py's own draws the shadow in white, under the larger letters the PC version has."""
    left, top, right, bottom = clip
    line = Image.new('RGBA', (len(text) * font.w, font.h))
    for n, ch in enumerate(text):
        at = font.cell(ch)
        for gy in range(font.h if at else 0):
            for gx in range(font.w): line.putpixel((n * font.w + gx, gy), tuple(font.pixels[at[1] + gy][at[0] + gx]))
    if line.width * 3 // 2 <= right - left: line = line.resize((line.width * 3 // 2, line.height * 3 // 2), Image.BICUBIC)
    # Few enough colours for the picture's palette.
    line = line.point(lambda v: min(255, (v + 8) // 17 * 17))
    x, y = left + (right - left - line.width) // 2, top + (bottom - top - line.height) // 2
    for py in range(line.height):
        for px in range(line.width):
            dot = line.getpixel((px, py))
            if dot[3] and left <= x + px < right and top <= y + py < bottom: target[y + py][x + px] = dot


def main():
    game, words, pictures, out = sys.argv[1:]
    small_draw = li.Font.draw
    li.Font.draw = lambda font, *a: (draw_title if font.h == li.LARGE_FONT[2] else small_draw)(font, *a)
    sys.argv[1:] = [game, words, pictures]
    li.main()
    archive = li.Archive(os.path.join(game, li.ARCHIVE))
    patches = []
    for i, (name, offset, size) in enumerate(archive.entries):
        path = os.path.join(pictures, name)
        if not name or not os.path.exists(path): continue
        with open(path, 'rb') as f: made = f.read()
        png, worst = convert(archive.read(name), made)
        room = (size + SECTOR - 1) // SECTOR * SECTOR
        print('%-22s was %6d, room %6d, now %6d, colours off by %d%s' % (name, size, room, len(png), worst, '' if len(png) <= room else '  DOES NOT FIT'))
        if len(png) > room: continue
        # The size stays in the same number of sectors: the game finds files by adding those up.
        listed = max(len(png), room - SECTOR + 1)
        patches.append((8 + i * 8 + 4, struct.pack('<I', listed)))
        patches.append((offset, png.ljust(listed, b'\0')))
    patches.sort()
    at = 8 + 12 * len(patches)
    head = struct.pack('>4sI', b'DWEN', len(patches))
    for where, data in patches:
        head += struct.pack('>III', where, len(data), at)
        at += len(data)
    with open(out, 'wb') as f: f.write(head + b''.join(d for _, d in patches))
    print('%d pictures, %d bytes' % (len(patches) // 2, at))


if __name__ == '__main__':
    main()
