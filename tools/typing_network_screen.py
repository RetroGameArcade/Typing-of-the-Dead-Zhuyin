"""Offline preparation of the English NETWORK CONNECTION screen (Tod_e menu scene 0x12, state machine 0x477260).

The original loads four 8-bit bitmaps (tex/scr_etc000..003.bin) into DirectDraw surfaces and blits rectangles of a 27-record
table at 0x5B37D0 ({dest x0 y0 x1 y1, source x0 y0 x1 y1, surface}, 36 bytes).  Each record becomes one ARGB1555 texture
(bottom row first, opaque like the original's plain Blt) of a generated resource, and bank sprite 0xFD5 + record.
Mirrors PrepareNetworkScreen in src/setup/mkbank.cpp.
"""
import struct

NETWORK_FILE = 0x10302
NETWORK_TEXTURE = 0x70000010
RECORDS = 0x5B37D0
COUNT = 27
SIZES = ((512, 512), (512, 512), (512, 480), (536, 112))


def read_bmp8(path):
    """-> (width, height, rows top-down of ARGB1555)"""
    b = path.read_bytes()
    if b[:2] != b"BM":
        raise ValueError(f"not a bitmap: {path}")
    bits, dib = struct.unpack_from("<II", b, 10)
    width, height = struct.unpack_from("<ii", b, 18)
    bpp, = struct.unpack_from("<H", b, 28)
    compression, = struct.unpack_from("<I", b, 30)
    colors, = struct.unpack_from("<I", b, 46)
    if dib < 40 or bpp != 8 or compression or not 0 < width <= 1024 or not 0 < height <= 1024:
        raise ValueError(f"unexpected bitmap format: {path}")
    if colors == 0 or colors > 256:
        colors = 256
    palette, stride = 14 + dib, (width + 3) & ~3
    if palette + colors * 4 > len(b) or bits + stride * height > len(b):
        raise ValueError(f"truncated bitmap: {path}")
    pal = []
    for i in range(colors):
        blue, green, red = b[palette+i*4], b[palette+i*4+1], b[palette+i*4+2]
        pal.append(0x8000 | (red >> 3) << 10 | (green >> 3) << 5 | (blue >> 3))
    rows = []
    for y in range(height - 1, -1, -1):   # the file stores the bottom row first
        row = b[bits+y*stride:bits+y*stride+width]
        if max(row) >= colors:
            raise ValueError(f"bitmap index outside its palette: {path}")
        rows.append([pal[i] for i in row])
    return width, height, rows


def prepare_network_screen(source, root):
    """-> (resource tuple, [(file, texture)] * 27)"""
    surfaces = []
    for i in range(4):
        width, height, rows = read_bmp8(root / "tex" / f"scr_etc00{i}.bin")
        if (width, height) != SIZES[i]:
            raise ValueError("unexpected English network screen bitmap size")
        surfaces.append((width, height, rows))
    data, textures, sprites = bytearray(), bytearray(), []
    for n in range(COUNT):
        r = struct.unpack_from("<9i", source.image, RECORDS + n * 36 - source.base)
        if not 0 <= r[8] <= 3:
            raise ValueError("network sprite surface out of range")
        width, height, rows = surfaces[r[8]]
        x0, y0, x1, y1 = r[4], r[5], min(r[6], width), min(r[7], height)
        if x0 < 0 or y0 < 0 or x1 <= x0 or y1 <= y0:
            raise ValueError("network sprite source outside its bitmap")
        w, h = x1 - x0, y1 - y0
        textures += struct.pack("<hhIII", w, h, 0x900, len(data), NETWORK_TEXTURE + n)
        for j in range(h):   # stored bottom row first
            data += struct.pack(f"<{w}H", *rows[y0+h-1-j][x0:x1])
        sprites.append((NETWORK_FILE, NETWORK_TEXTURE + n))
    packed = struct.pack("<I", len(data)) + b"".join(b"\xff"+data[i:i+8] for i in range(0, len(data), 8)) + b"\x02\x00\x00"
    resource = (1, NETWORK_FILE, "typing_network.bin", packed, (), bytes(textures), bytes(COUNT), b"")
    return resource, sprites
