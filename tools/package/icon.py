#!/usr/bin/env python3
"""icon.py <Logo.bmp> <out.png|out.ico>: the ROM's icon, four times the size,
for the AppImage; or in the sizes Windows asks for, for the program and its
setup (windows/hlds-convert.ico: made again whenever Logo.bmp changes).
Standard library only: a 4-bit BMP in."""
import struct
import sys
import zlib


def read(src):
    """The picture's rows, from the top: a (red, green, blue) for each pixel."""
    data = open(src, 'rb').read()
    offset = struct.unpack_from('<I', data, 10)[0]
    width, height = struct.unpack_from('<ii', data, 18)
    palette = [tuple(data[54 + i * 4:54 + i * 4 + 3][::-1]) for i in range(16)]
    stride = (width // 2 + 3) & ~3
    rows = []
    for y in range(height - 1, -1, -1):
        row = data[offset + y * stride:offset + (y + 1) * stride]
        rows.append([palette[(row[x // 2] >> (0 if x & 1 else 4)) & 15] for x in range(width)])
    return rows


def larger(rows, scale):
    return [[pixel for pixel in row for _ in range(scale)] for row in rows for _ in range(scale)]


def halved(rows):
    """Each 2 x 2 pixels' mean."""
    return [[tuple((a + b + c + d + 2) // 4 for a, b, c, d in zip(rows[y][x], rows[y][x + 1], rows[y + 1][x], rows[y + 1][x + 1]))
             for x in range(0, len(rows[0]), 2)] for y in range(0, len(rows), 2)]


def png(rows):
    def chunk(kind, body):
        return struct.pack('>I', len(body)) + kind + body + struct.pack('>I', zlib.crc32(kind + body))

    out = b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', len(rows[0]), len(rows), 8, 2, 0, 0, 0))
    body = b''.join(b'\0' + bytes(v for pixel in row for v in pixel) for row in rows)
    return out + chunk(b'IDAT', zlib.compress(body)) + chunk(b'IEND', b'')


def dib(rows):
    """An icon's picture as every Windows reads it: 32-bit, then its mask."""
    side = len(rows)
    head = struct.pack('<IiiHHIIiiII', 40, side, side * 2, 1, 32, 0, 0, 0, 0, 0, 0)
    body = b''.join(bytes((b, g, r, 255)) for row in reversed(rows) for r, g, b in row)
    return head + body + bytes((side + 31) // 32 * 4 * side)


def ico(rows):
    images = [(16, dib(halved(rows))), (32, dib(rows)), (48, dib(halved(larger(rows, 3)))), (64, dib(larger(rows, 2))), (256, png(larger(rows, 8)))]
    out, at = struct.pack('<HHH', 0, 1, len(images)), 6 + 16 * len(images)
    for side, image in images:
        out += struct.pack('<BBBBHHII', side & 255, side & 255, 0, 0, 1, 32, len(image), at)
        at += len(image)
    return out + b''.join(image for _, image in images)


def main(src, dst):
    rows = read(src)
    open(dst, 'wb').write(ico(rows) if dst.endswith('.ico') else png(larger(rows, 4)))


if __name__ == '__main__':
    main(sys.argv[1], sys.argv[2])
