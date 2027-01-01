"""Takes one model out of a glTF file that holds several, as a file of its own. Plain Python, no Unreal needed."""

import json
import os
import struct

SIZES = {5120: 1, 5121: 1, 5122: 2, 5123: 2, 5125: 4, 5126: 4}
PARTS = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}


def split(source, model, target, scale=1.0):
    """Writes target (.gltf) and its .bin: that model alone, standing at the origin, scaled, with no materials.

    Returns its height in metres.
    """
    with open(source, encoding="utf-8") as file:
        doc = json.load(file)
    nodes = [n for n in doc["nodes"] if n.get("name") == model and "mesh" in n]
    if len(nodes) != 1:
        raise RuntimeError(f"{source} has {len(nodes)} models called {model}")
    if any(key in nodes[0] for key in ("rotation", "scale", "matrix")):
        raise RuntimeError(f"{model} in {source} is turned or scaled, which this script does not handle")
    with open(os.path.join(os.path.dirname(source), doc["buffers"][0]["uri"]), "rb") as file:
        data = file.read()

    out, views, accessors, done = bytearray(), [], [], {}

    def copy(index, is_place=False):
        if index in done:
            return done[index]
        accessor = doc["accessors"][index]
        view = doc["bufferViews"][accessor["bufferView"]]
        size = SIZES[accessor["componentType"]] * PARTS[accessor["type"]]
        stride = view.get("byteStride", size)
        start = view.get("byteOffset", 0) + accessor.get("byteOffset", 0)
        raw = b"".join(data[start + i * stride:start + i * stride + size] for i in range(accessor["count"]))
        new = {key: accessor[key] for key in ("componentType", "count", "type", "normalized") if key in accessor}
        if is_place:
            values = [v * scale for v in struct.unpack(f"<{len(raw) // 4}f", raw)]
            raw = struct.pack(f"<{len(values)}f", *values)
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
        primitives.append({"attributes": {key: copy(index, key == "POSITION") for key, index in old["attributes"].items()},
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
