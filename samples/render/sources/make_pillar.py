"""Create the model and the textures of the pillar. The results are in the folder pillar beside this script."""

import json
import math
import pathlib
import random
import struct
import zlib

FOLDER = pathlib.Path(__file__).parent / "pillar"
SIZE = 512

# Radius and height in meters from the bottom to the top. Each part has its own normals.
PARTS = [
    [(1.1, 0.0), (1.1, 0.35)],
    [(1.1, 0.35), (0.95, 0.45)],
    [(0.95, 0.45), (0.8, 0.55), (0.72, 0.7), (0.7, 0.9), (0.68, 2.5), (0.64, 4.0), (0.6, 5.2)],
    [(0.6, 5.2), (0.66, 5.4), (0.8, 5.55), (0.95, 5.62)],
    [(0.95, 5.62), (0.95, 5.9)],
    [(0.95, 5.9), (0.0, 5.9)],
]


def write_png(name, pixels):
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))

    rows = bytearray()
    for y in range(SIZE):
        row = pixels[y * SIZE * 3 : (y + 1) * SIZE * 3]
        rows.append(1)
        rows += row[:3]
        rows += bytes((row[i] - row[i - 3]) & 255 for i in range(3, len(row)))
    header = struct.pack(">IIBBBBB", SIZE, SIZE, 8, 2, 0, 0, 0)
    data = chunk(b"IHDR", header) + chunk(b"IDAT", zlib.compress(bytes(rows), 9)) + chunk(b"IEND", b"")
    (FOLDER / name).write_bytes(b"\x89PNG\r\n\x1a\n" + data)


def make_noise(cells, seed):
    """Return smooth noise that repeats at the borders."""
    values = random.Random(seed)
    grid = [[values.random() for _ in range(cells)] for _ in range(cells)]

    def sample(x, y):
        u, v = x * cells / SIZE, y * cells / SIZE
        column, row = int(u), int(v)
        u, v = u - column, v - row
        u, v = u * u * (3 - 2 * u), v * v * (3 - 2 * v)
        right, below = (column + 1) % cells, (row + 1) % cells
        top = grid[row][column] * (1 - u) + grid[row][right] * u
        bottom = grid[below][column] * (1 - u) + grid[below][right] * u
        return top * (1 - v) + bottom * v

    return sample


def make_textures():
    coarse, fine = make_noise(8, 1), make_noise(64, 2)
    shades = random.Random(3)
    bricks = [[shades.random() for _ in range(4)] for _ in range(8)]
    height, color, surface = [], bytearray(), bytearray()
    for y in range(SIZE):
        row = y // 64
        for x in range(SIZE):
            along = (x + row % 2 * 64) % SIZE
            edge = min(along % 128, 127 - along % 128, y % 64, 63 - y % 64)
            brick = min(max((edge - 2) / 5, 0), 1)
            grain = coarse(x, y) * 0.5 + fine(x, y) * 0.5
            shade = bricks[row][along // 128]
            height.append(brick * (0.8 + shade * 0.1) + grain * 0.2)
            light = 0.75 + 0.35 * grain
            stone = (165 + 50 * shade, 120 + 45 * shade, 90 + 30 * shade)
            mortar = (120, 116, 108)
            color += bytes(int((m + (s - m) * brick) * light) for s, m in zip(stone, mortar))
            surface += bytes((int(150 + 105 * brick), int(235 - 110 * brick * grain), 0))

    normal = bytearray()
    for y in range(SIZE):
        for x in range(SIZE):
            slope_x = height[y * SIZE + (x + 1) % SIZE] - height[y * SIZE + x - 1 + (SIZE if x == 0 else 0)]
            slope_y = height[(y + 1) % SIZE * SIZE + x] - height[(y - 1) % SIZE * SIZE + x]
            vector = (-slope_x * 2, slope_y * 2, 1)
            length = math.sqrt(sum(value * value for value in vector))
            normal += bytes(int(127.5 + 127.5 * value / length) for value in vector)

    write_png("bricks_color.png", color)
    write_png("bricks_normal.png", normal)
    write_png("bricks_surface.png", surface)


def make_lod(sides):
    positions, normals, uvs, indices = [], [], [], []
    start = 0.0
    for part in PARTS:
        lengths = [0.0]
        for (r0, h0), (r1, h1) in zip(part, part[1:]):
            lengths.append(lengths[-1] + math.hypot(r1 - r0, h1 - h0))
        first = len(positions)
        for i, (radius, height) in enumerate(part):
            below, above = part[max(i - 1, 0)], part[min(i + 1, len(part) - 1)]
            out, up = above[1] - below[1], below[0] - above[0]
            scale = 1 / math.hypot(out, up)
            for side in range(sides + 1):
                angle = side / sides * 2 * math.pi
                x, z = math.sin(angle), math.cos(angle)
                positions.append((radius * x, height, radius * z))
                normals.append((x * out * scale, up * scale, z * out * scale))
                uvs.append((side / sides * 3, -(start + lengths[i]) / 1.5))
        for ring in range(len(part) - 1):
            for side in range(sides):
                a = first + ring * (sides + 1) + side
                b = a + sides + 1
                indices += [a, a + 1, b + 1]
                if part[ring + 1][0] > 0:
                    indices += [a, b + 1, b]
        start += lengths[-1]
    return positions, normals, uvs, indices


def make_model():
    data, views, accessors, meshes, nodes = bytearray(), [], [], [], []

    def add(values, kind, component, pack, **extra):
        views.append({"buffer": 0, "byteOffset": len(data), "byteLength": len(pack)})
        data.extend(pack)
        accessors.append({"bufferView": len(views) - 1, "componentType": component, "count": len(values), "type": kind, **extra})
        return len(accessors) - 1

    def floats(values):
        return b"".join(struct.pack("<%df" % len(value), *value) for value in values)

    for level, sides in enumerate((96, 32, 12)):
        positions, normals, uvs, indices = make_lod(sides)
        bounds = {"min": [min(axis) for axis in zip(*positions)], "max": [max(axis) for axis in zip(*positions)]}
        attributes = {
            "POSITION": add(positions, "VEC3", 5126, floats(positions), **bounds),
            "NORMAL": add(normals, "VEC3", 5126, floats(normals)),
            "TEXCOORD_0": add(uvs, "VEC2", 5126, floats(uvs)),
        }
        index = add(indices, "SCALAR", 5125, struct.pack("<%dI" % len(indices), *indices))
        meshes.append({"primitives": [{"attributes": attributes, "indices": index, "material": 0}]})
        nodes.append({"name": "pillar_LOD%d" % level, "mesh": level})

    document = {
        "asset": {"version": "2.0", "generator": "make_pillar.py"},
        "scene": 0,
        "scenes": [{"nodes": list(range(len(nodes)))}],
        "nodes": nodes,
        "meshes": meshes,
        "materials": [{"name": "bricks"}],
        "accessors": accessors,
        "bufferViews": views,
        "buffers": [{"byteLength": len(data)}],
    }
    text = json.dumps(document, separators=(",", ":")).encode()
    text += b" " * (-len(text) % 4)
    size = 12 + 8 + len(text) + 8 + len(data)
    chunks = struct.pack("<II", len(text), 0x4E4F534A) + text + struct.pack("<II", len(data), 0x004E4942) + data
    (FOLDER / "pillar.glb").write_bytes(struct.pack("<III", 0x46546C67, 2, size) + chunks)


if __name__ == "__main__":
    FOLDER.mkdir(exist_ok=True)
    make_textures()
    make_model()
