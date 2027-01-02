"""Run: python test_split_gltf.py"""

import json
import os
import struct
import tempfile
import unittest

from split_gltf import split

HERE = os.path.dirname(os.path.abspath(__file__))


class SplitTest(unittest.TestCase):
    def setUp(self):
        self.folder = tempfile.TemporaryDirectory()
        # Two triangles in one file, their places and normals interleaved. The second stands 5 m away.
        first = [(0, 0, 0), (1, 0, 0), (0, 2, 0)]
        second = [(0, 0, 0), (3, 0, 0), (0, 4, 1)]
        data = b"".join(struct.pack("<6f", *p, 0, 0, 1) for p in first + second) + struct.pack("<6H", 0, 1, 2, 2, 1, 0)
        doc = {"nodes": [{"name": "a", "mesh": 0}, {"name": "b", "mesh": 1, "translation": [5, 0, 0]}, {"name": "c", "mesh": 0, "scale": [2, 2, 1]},
                         {"name": "lying", "mesh": 1, "rotation": [0.70710683, 0, 0, 0.70710683], "scale": [0.5, 0.5, 0.5]},
                         {"name": "turned", "mesh": 1, "rotation": [0, 0.70710683, 0, 0.70710683]}],
               "meshes": [{"primitives": [{"attributes": {"POSITION": 0, "NORMAL": 1}, "indices": 4, "material": 0}]},
                          {"primitives": [{"attributes": {"POSITION": 2, "NORMAL": 3}, "indices": 5, "material": 0}]}],
               "accessors": [{"bufferView": 0, "byteOffset": o, "componentType": 5126, "count": 3, "type": "VEC3"} for o in (0, 12, 72, 84)]
               + [{"bufferView": 1, "byteOffset": o, "componentType": 5123, "count": 3, "type": "SCALAR"} for o in (0, 6)],
               "bufferViews": [{"buffer": 0, "byteOffset": 0, "byteLength": 144, "byteStride": 24}, {"buffer": 0, "byteOffset": 144, "byteLength": 12}],
               "buffers": [{"uri": "x.bin", "byteLength": len(data)}], "materials": [{}]}
        self.source = os.path.join(self.folder.name, "x.gltf")
        with open(self.source, "w") as file:
            json.dump(doc, file)
        with open(os.path.join(self.folder.name, "x.bin"), "wb") as file:
            file.write(data)

    def tearDown(self):
        self.folder.cleanup()

    def test_takes_one_model_scaled(self):
        target = os.path.join(self.folder.name, "out", "SM_B.gltf")
        self.assertAlmostEqual(split(self.source, "b", target, 2.0), 8.0)
        with open(target) as file:
            doc = json.load(file)
        with open(os.path.join(self.folder.name, "out", doc["buffers"][0]["uri"]), "rb") as file:
            data = file.read()
        self.assertEqual(len(data), doc["buffers"][0]["byteLength"])

        def read(index, kind):
            accessor = doc["accessors"][index]
            count = accessor["count"] * (3 if accessor["type"] == "VEC3" else 1)
            return list(struct.unpack_from(f"<{count}{kind}", data, doc["bufferViews"][accessor["bufferView"]]["byteOffset"]))
        part = doc["meshes"][0]["primitives"][0]
        self.assertEqual(read(part["attributes"]["POSITION"], "f"), [0, 0, 0, 6, 0, 0, 0, 8, 2])
        self.assertEqual(read(part["attributes"]["NORMAL"], "f"), [0, 0, 1] * 3)
        self.assertEqual(read(part["indices"], "H"), [2, 1, 0])
        self.assertEqual(doc["nodes"], [{"name": "SM_B", "mesh": 0}])
        self.assertNotIn("material", part)

    def test_stands_a_lying_model_up(self):
        target = os.path.join(self.folder.name, "out", "SM_L.gltf")
        split(self.source, "lying", target, 2.0)
        with open(target) as file:
            doc = json.load(file)
        with open(os.path.join(self.folder.name, "out", "SM_L.bin"), "rb") as file:
            data = file.read()
        places, normals = (struct.unpack_from("<9f", data, doc["bufferViews"][i]["byteOffset"]) for i in (0, 1))
        self.assertEqual(places, (0, 0, 0, 3, 0, 0, 0, -1, 4))
        self.assertEqual(normals, (0, -1, 0) * 3)

    def test_turns_a_model_as_its_node_does(self):
        target = os.path.join(self.folder.name, "out", "SM_T.gltf")
        self.assertAlmostEqual(split(self.source, "turned", target), 4.0, places=5)
        with open(target) as file:
            doc = json.load(file)
        with open(os.path.join(self.folder.name, "out", "SM_T.bin"), "rb") as file:
            data = file.read()
        places, normals = (struct.unpack_from("<9f", data, doc["bufferViews"][i]["byteOffset"]) for i in (0, 1))
        for got, wanted in zip(places + normals, (0, 0, 0, 0, 0, -3, 1, 4, 0) + (1, 0, 0) * 3):
            self.assertAlmostEqual(got, wanted, places=5)

    def test_refuses_what_it_cannot_do(self):
        for model in ("missing", "c"):
            with self.assertRaises(RuntimeError):
                split(self.source, model, os.path.join(self.folder.name, "out", "x.gltf"))

    def test_sources_list(self):
        with open(os.path.join(HERE, "sources.json")) as file:
            sources = json.load(file)
        self.assertEqual([p["name"] for p in sources["plants"]], ["Grass", "Weed", "Nettle", "Shrub"])
        for plant in sources["plants"]:
            self.assertEqual(len(plant["models"]), 3)


if __name__ == "__main__":
    unittest.main()
