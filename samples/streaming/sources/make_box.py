"""Create box.glb beside this script: a box with sides of one meter that stands on its origin."""

import json
import pathlib
import struct

FACES = [
    ((1, 0, 0), (0, 0, -1), (0, 1, 0)),
    ((-1, 0, 0), (0, 0, 1), (0, 1, 0)),
    ((0, 1, 0), (1, 0, 0), (0, 0, -1)),
    ((0, -1, 0), (1, 0, 0), (0, 0, 1)),
    ((0, 0, 1), (1, 0, 0), (0, 1, 0)),
    ((0, 0, -1), (-1, 0, 0), (0, 1, 0)),
]
CORNERS = [(-1, -1), (1, -1), (1, 1), (-1, 1)]


def make_box():
    positions, normals, uvs, indices = [], [], [], []
    for normal, right, up in FACES:
        first = len(positions)
        for u, v in CORNERS:
            x, y, z = (0.5 * (normal[i] + u * right[i] + v * up[i]) for i in range(3))
            positions.append((x, y + 0.5, z))
            normals.append(normal)
            uvs.append(((u + 1) / 2, (1 - v) / 2))
        indices += [first, first + 1, first + 2, first, first + 2, first + 3]

    data, views, accessors = bytearray(), [], []

    def add(values, kind, component, code, **extra):
        pack = b"".join(struct.pack("<%d%s" % (len(value), code), *value) for value in values)
        count = len(values) if kind != "SCALAR" else len(values[0])
        views.append({"buffer": 0, "byteOffset": len(data), "byteLength": len(pack)})
        data.extend(pack)
        accessors.append(
            {"bufferView": len(views) - 1, "componentType": component, "count": count, "type": kind, **extra}
        )
        return len(accessors) - 1

    attributes = {
        "POSITION": add(positions, "VEC3", 5126, "f", min=[-0.5, 0, -0.5], max=[0.5, 1, 0.5]),
        "NORMAL": add(normals, "VEC3", 5126, "f"),
        "TEXCOORD_0": add(uvs, "VEC2", 5126, "f"),
    }
    document = {
        "asset": {"version": "2.0", "generator": "make_box.py"},
        "scene": 0,
        "scenes": [{"nodes": [0]}],
        "nodes": [{"name": "box", "mesh": 0}],
        "materials": [{"name": "surface"}],
        "accessors": accessors,
        "bufferViews": views,
    }
    index = add([indices], "SCALAR", 5125, "I")
    document["meshes"] = [{"primitives": [{"attributes": attributes, "indices": index, "material": 0}]}]
    document["buffers"] = [{"byteLength": len(data)}]
    text = json.dumps(document, separators=(",", ":")).encode()
    text += b" " * (-len(text) % 4)
    size = 12 + 8 + len(text) + 8 + len(data)
    chunks = struct.pack("<II", len(text), 0x4E4F534A) + text + struct.pack("<II", len(data), 0x004E4942) + data
    return struct.pack("<III", 0x46546C67, 2, size) + chunks


if __name__ == "__main__":
    (pathlib.Path(__file__).parent / "box.glb").write_bytes(make_box())
