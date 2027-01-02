"""Takes one model out of a glTF file that holds several, as a file of its own. Plain Python, no Unreal needed."""

import json
import os
import struct

SIZES = {5120: 1, 5121: 1, 5122: 2, 5123: 2, 5125: 4, 5126: 4}
PARTS = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}
STANDING = (0.7071068, 0.0, 0.0, 0.7071068)  # a quarter turn about X, for models stored lying down


def turned(v, q):
    """The point v turned by the quaternion q (x, y, z, w)."""
    axis, w = q[:3], q[3]
    cross = lambda a, b: (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])
    half = cross(axis, v)
    return [a + 2.0 * (w * b + c) for a, b, c in zip(v, half, cross(axis, half))]


def split(source, model, target, scale=1.0):
    """Writes target (.gltf) and its .bin: that model alone, standing at the origin, scaled, with no materials or colours.

    Returns its height in metres.
    """
    with open(source, encoding="utf-8") as file:
        doc = json.load(file)
    nodes = [n for n in doc["nodes"] if n.get("name") == model and "mesh" in n]
    if len(nodes) != 1:
        raise RuntimeError(f"{source} has {len(nodes)} models called {model}")
    turn, sizes = nodes[0].get("rotation", [0.0, 0.0, 0.0, 1.0]), nodes[0].get("scale", [1.0, 1.0, 1.0])
    lying = all(abs(a - b) < 1e-4 for a, b in zip(turn, STANDING))
    if "matrix" in nodes[0] or max(sizes) - min(sizes) > 1e-6 or abs(sum(t * t for t in turn) - 1.0) > 1e-4:
        raise RuntimeError(f"{model} in {source} is stretched in a way this script does not handle")
    scale *= sizes[0]
    with open(os.path.join(os.path.dirname(source), doc["buffers"][0]["uri"]), "rb") as file:
        data = file.read()

    out, views, accessors, done = bytearray(), [], [], {}

    def copy(index, name=""):
        if index in done:
            return done[index]
        accessor = doc["accessors"][index]
        view = doc["bufferViews"][accessor["bufferView"]]
        size = SIZES[accessor["componentType"]] * PARTS[accessor["type"]]
        stride = view.get("byteStride", size)
        start = view.get("byteOffset", 0) + accessor.get("byteOffset", 0)
        raw = b"".join(data[start + i * stride:start + i * stride + size] for i in range(accessor["count"]))
        new = {key: accessor[key] for key in ("componentType", "count", "type", "normalized") if key in accessor}
        if name in ("POSITION", "NORMAL", "TANGENT"):
            values = list(struct.unpack(f"<{len(raw) // 4}f", raw))
            if lying:
                step = PARTS[accessor["type"]]
                values[1::step], values[2::step] = [-v for v in values[2::step]], values[1::step]
            elif abs(turn[3]) < 0.99999:
                step = PARTS[accessor["type"]]
                for i in range(0, len(values), step):
                    values[i:i + 3] = turned(values[i:i + 3], turn)
            if name == "POSITION":
                values = [v * scale for v in values]
            raw = struct.pack(f"<{len(values)}f", *values)
        if name == "POSITION":
            stored = struct.unpack(f"<{len(values)}f", raw)
            new["min"] = [min(stored[i::3]) for i in range(3)]
            new["max"] = [max(stored[i::3]) for i in range(3)]
        out.extend(b"\0" * (-len(out) % 4))
        views.append({"buffer": 0, "byteOffset": len(out), "byteLength": len(raw)})
        out.extend(raw)
        new["bufferView"] = len(views) - 1
        accessors.append(new)
        done[index] = len(accessors) - 1
        return done[index]

    primitives = []
    for old in doc["meshes"][nodes[0]["mesh"]]["primitives"]:
        primitives.append({"attributes": {key: copy(index, key) for key, index in old["attributes"].items() if not key.startswith("COLOR")},
                           "indices": copy(old["indices"]), "mode": old.get("mode", 4)})
    name = os.path.splitext(os.path.basename(target))[0]
    os.makedirs(os.path.dirname(target), exist_ok=True)
    with open(os.path.splitext(target)[0] + ".bin", "wb") as file:
        file.write(out)
    with open(target, "w", encoding="utf-8") as file:
        json.dump({"asset": {"version": "2.0"}, "scene": 0, "scenes": [{"nodes": [0]}], "nodes": [{"name": name, "mesh": 0}],
                   "meshes": [{"name": name, "primitives": primitives}], "accessors": accessors, "bufferViews": views,
                   "buffers": [{"uri": name + ".bin", "byteLength": len(out)}]}, file)
    return max(accessors[p["attributes"]["POSITION"]]["max"][1] for p in primitives)
