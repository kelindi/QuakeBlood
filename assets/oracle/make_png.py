"""Writes small PNG files of every kind the format has into the folder given: assets/fixtures/png.
The bytes depend only on this file, as nothing is compressed."""
import os, struct, sys, zlib

W, H = 19, 13
CHANNELS = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}
DEPTHS = {0: (1, 2, 4, 8, 16), 2: (8, 16), 3: (1, 2, 4, 8), 4: (8, 16), 6: (8, 16)}
PASSES = ((0, 0, 8, 8), (4, 0, 8, 8), (0, 4, 4, 8), (2, 0, 4, 4), (0, 2, 2, 4), (1, 0, 2, 2), (0, 1, 1, 2))


def chunk(kind, data):
    return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))


def paeth(a, b, c):
    p = a + b - c
    pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
    return a if pa <= pb and pa <= pc else b if pb <= pc else c


def value(x, y, c, depth):
    return ((x * 7 * (c + 1) + y * 11 + (x ^ y)) * (257 if depth == 16 else 1)) & ((1 << depth) - 1)


def rows(xs, ys, kind, depth, row_filter):
    """The rows of one pass, each after its filter's number."""
    n = CHANNELS[kind]
    bpp = max(1, n * depth // 8)
    out, above = b"", None
    for i, y in enumerate(ys):
        bits = "".join(format(value(x, y, c, depth), "0%db" % depth) for x in xs for c in range(n))
        bits += "0" * (-len(bits) % 8)
        raw = bytes(int(bits[k : k + 8], 2) for k in range(0, len(bits), 8))
        above = above or bytes(len(raw))
        f = i % 5 if row_filter is None else row_filter
        line = bytearray()
        for k, v in enumerate(raw):
            a = raw[k - bpp] if k >= bpp else 0
            b = above[k]
            c = above[k - bpp] if k >= bpp else 0
            line.append((v - (0, a, b, (a + b) // 2, paeth(a, b, c))[f]) & 255)
        out += bytes([f]) + bytes(line)
        above = raw
    return out


def png(kind, depth, interlaced=False, transparent=False, row_filter=None, w=W, h=H, pieces=1, damage=None):
    if interlaced:
        data = b"".join(
            rows(range(x0, w, dx), range(y0, h, dy), kind, depth, row_filter)
            for x0, y0, dx, dy in PASSES if x0 < w and y0 < h)
    else:
        data = rows(range(w), range(h), kind, depth, row_filter)
    out = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, depth, kind, 0, 0, int(interlaced)))
    if kind == 3:
        out += chunk(b"PLTE", b"".join(bytes(((i * 37) & 255, (i * 91 + 5) & 255, 255 - i)) for i in range(1 << depth)))
    if transparent:
        out += chunk(b"tRNS", bytes((i * 29) & 255 for i in range(1 << depth)) if kind == 3
                     else struct.pack(">%dH" % CHANNELS[kind], *(value(3, 2, c, depth) for c in range(CHANNELS[kind]))))
    packed = zlib.compress(data, 0)
    step = -(-len(packed) // pieces)
    body = b"".join(chunk(b"IDAT", packed[k : k + step]) for k in range(0, len(packed), step))
    out += body + chunk(b"IEND", b"")
    return out[: len(out) * 2 // 3] if damage == "short" else out


folder = sys.argv[1]
os.makedirs(folder, exist_ok=True)
files = {}
for kind, depths in DEPTHS.items():
    for depth in depths:
        for interlaced in (False, True):
            for transparent in ((False, True) if kind in (0, 2, 3) else (False,)):
                name = "kind%d_%d%s%s" % (kind, depth, "_interlaced" * interlaced, "_transparent" * transparent)
                files[name] = png(kind, depth, interlaced, transparent)
for f in range(5):
    files["filter%d" % f] = png(6, 8, row_filter=f)
files["pixel"] = png(2, 8, w=1, h=1)
files["pixel_interlaced"] = png(2, 8, interlaced=True, w=1, h=1)
files["pieces"] = png(6, 8, pieces=7)
files["short"] = png(6, 8, damage="short")
for name, data in files.items():
    with open(os.path.join(folder, name + ".png"), "wb") as f:
        f.write(data)
