"""Rasterize the game's polygon-only SVG into PNG-compressed Windows icons."""
import struct
import sys
import zlib
from pathlib import Path
from xml.etree import ElementTree


def inside(x, y, polygon):
    result = False
    for (ax, ay), (bx, by) in zip(polygon, polygon[1:] + polygon[:1]):
        if (ay > y) != (by > y) and x < ax + (bx - ax) * (y - ay) / (by - ay):
            result = not result
    return result


def chunk(kind, payload):
    return struct.pack(">I", len(payload)) + kind + payload + struct.pack(">I", zlib.crc32(kind + payload))


source, output = map(Path, sys.argv[1:])
root = ElementTree.parse(source).getroot()
layers = []
for node in root:
    points = [tuple(map(float, point.split(","))) for point in node.attrib["points"].split()]
    layers.append((points, bytes.fromhex(node.attrib["fill"][1:]) + b"\xff"))

sizes = (16, 32, 48)
directory, payload = bytearray(struct.pack("<HHH", 0, 1, len(sizes))), bytearray()
for size in sizes:
    pixels = bytearray()
    for y in range(size):
        pixels.append(0)
        for x in range(size):
            rgb = [0, 0, 0]
            covered = 0
            for sy in (0.25, 0.75):
                for sx in (0.25, 0.75):
                    for polygon, fill in reversed(layers):
                        if inside((x + sx) * 32 / size, (y + sy) * 32 / size, polygon):
                            covered += 1
                            for i in range(3):
                                rgb[i] += fill[i]
                            break
            pixels.extend([*(channel // max(covered, 1) for channel in rgb), covered * 255 // 4])
    png = (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", size, size, 8, 6, 0, 0, 0)) +
           chunk(b"IDAT", zlib.compress(pixels, 9)) + chunk(b"IEND", b""))
    if output.suffix == ".c":
        if size == 32:
            output.write_text("#include \"game.h\"\nvoid game_icon(void) {\n"
                              "static const unsigned char png[] = {" + ",".join(map(str, png)) + "};\n"
                              'Image icon = LoadImageFromMemory(".png", png, sizeof png);\n'
                              "if (icon.data) { SetWindowIcon(icon); UnloadImage(icon); }\n}\n")
            break
        continue
    directory.extend(struct.pack("<BBBBHHII", size, size, 0, 0, 1, 32, len(png), 6 + 16 * len(sizes) + len(payload)))
    payload.extend(png)
if output.suffix != ".c":
    output.write_bytes(directory + payload)
