"""Runs import_crash_fx.py against a fake `unreal` module that records calls. Plain asserts."""

import json
import math
import os
import runpy
import sys
import tempfile
import types

HERE = os.path.dirname(os.path.abspath(__file__))
SCRIPT = os.path.join(HERE, "import_crash_fx.py")


class Names:
    """Stands for any enum or class: Names().A.B is the string 'A.B'."""
    def __init__(self, prefix):
        self.prefix = prefix

    def __getattr__(self, name):
        return f"{self.prefix}.{name}"


class Obj:
    def __init__(self, kind, path=""):
        self.kind, self.path, self.props = kind, path, {}

    def set_editor_property(self, name, value):
        self.props[name] = value

    def get_editor_property(self, name):
        return self.props[name]

    def __repr__(self):
        return self.kind


class Fake:
    """Faults: refuse(source, out, target, pin) -> bool, and sets of asset paths for import and save."""

    def __init__(self, refuse=None, no_import=(), no_save=(), existing=(), decal_outputs=("", "RGB", "A")):
        self.refuse = refuse or (lambda *a: False)
        # DecalColor alone refuses an output name it does not have.
        self.decal_outputs = set(decal_outputs)
        self.no_import, self.no_save = set(no_import), set(no_save)
        self.assets = {p: Obj("Old", p) for p in existing}
        self.saved, self.errors, self.links, self.reset, self.logged = [], [], [], [], []
        self.module = self._module()

    def unknown(self, source, out):
        return source.kind == "DecalColor" and out not in self.decal_outputs

    def _module(self):
        fake = self
        m = types.ModuleType("unreal")

        class Task(Obj):
            def __init__(self):
                super().__init__("AssetImportTask")
                self.props["imported_object_paths"] = []

        class Tools:
            def import_asset_tasks(self, tasks):
                for t in tasks:
                    assert os.path.isfile(t.filename), t.filename
                    # Like Interchange, the asset takes the file's name.
                    name = os.path.splitext(os.path.basename(t.filename))[0]
                    path = f"{t.destination_path}/{name}"
                    if path not in fake.no_import:
                        fake.assets[path] = Obj("Imported", path)
                        t.props["imported_object_paths"] = [f"{path}.{name}"]

            def create_asset(self, name, folder, cls, factory):
                path = f"{folder}/{name}"
                fake.assets[path] = Obj("Material", path)
                return fake.assets[path]

        class MatLib:
            @staticmethod
            def create_material_expression(mat, cls, x, y):
                return Obj(cls.prefix.replace("MaterialExpression", ""), mat.path)

            @staticmethod
            def connect_material_expressions(source, out, target, pin):
                if fake.unknown(source, out) or fake.refuse(source, out, target, pin):
                    return False
                fake.links.append((source, out, target, pin))
                return True

            @staticmethod
            def connect_material_property(source, out, prop):
                if fake.unknown(source, out) or fake.refuse(source, out, None, prop):
                    return False
                fake.links.append((source, out, None, prop))
                return True

            delete_all_material_expressions = staticmethod(lambda mat: fake.reset.append(mat.path))
            layout_material_expressions = recompile_material = staticmethod(lambda mat: None)

        class EditorLib:
            does_directory_exist = staticmethod(lambda p: False)
            make_directory = staticmethod(lambda p: True)
            does_asset_exist = staticmethod(lambda p: p in fake.assets)

            @staticmethod
            def save_asset(path, only_if_is_dirty=True):
                if path in fake.no_save:
                    return False
                fake.saved.append(path)
                return True

        m.AssetToolsHelpers = types.SimpleNamespace(get_asset_tools=lambda: Tools())
        m.AssetImportTask = Task
        m.MaterialEditingLibrary, m.EditorAssetLibrary = MatLib, EditorLib
        m.load_asset = lambda p: fake.assets.get(p)
        m.log = m.log_warning = fake.logged.append
        m.log_error = fake.errors.append
        m.LinearColor = lambda *a: a
        m.Material, m.MaterialFactoryNew = "Material", lambda: None
        m.__getattr__ = Names  # enums and expression classes
        return m

    def run(self):
        """Returns the RuntimeError the script ends with, or None."""
        sys.modules["unreal"] = self.module
        try:
            runpy.run_path(SCRIPT, run_name="__main__")
        except RuntimeError as e:
            assert self.errors, "raised without logging an error"
            return e
        finally:
            del sys.modules["unreal"]
        assert not self.errors, self.errors
        return None


def touch(folder, name):
    with open(os.path.join(folder, name), "wb") as f:
        f.write(b"x")


def script_names():
    sys.modules["unreal"] = Fake().module
    try:
        return runpy.run_path(SCRIPT, run_name="names_only")
    finally:
        del sys.modules["unreal"]


def value(links, node, pin, inputs):
    """What a node of the made graph gives out, as a tuple of channels. inputs holds the UVs by index, the
    vertex colour, and the sheet's colour and alpha. Only the kinds of node that these checks meet."""
    into = {p: (source, out) for source, out, target, p in links if target is node}

    def of(*names):
        source, out = next(into[n] for n in names if n in into)
        return value(links, source, out, inputs)

    def each(f, *args):
        width = max(len(a) for a in args)
        return tuple(f(*(a[i if len(a) > 1 else 0] for a in args)) for i in range(width))

    kind, props = node.kind, node.props
    if kind == "Constant":
        return (props["r"],)
    if kind == "Constant3Vector":
        return tuple(props["constant"][:3])
    if kind in ("WorldPosition", "ObjectOrientation"):
        return inputs[kind]
    if kind in ("DDX", "DDY"):
        # The surface is flat here, so its steps between pixels are given.
        assert of("", "Value") == inputs["WorldPosition"]
        return inputs[kind]
    if kind == "CrossProduct":
        a, b = of("A"), of("B")
        return tuple(a[(i + 1) % 3] * b[(i + 2) % 3] - a[(i + 2) % 3] * b[(i + 1) % 3] for i in range(3))
    if kind == "DotProduct":
        return (sum(a * b for a, b in zip(of("A"), of("B"))),)
    if kind == "Normalize":
        vector = of("", "VectorInput")
        return tuple(v / math.sqrt(sum(c * c for c in vector)) for v in vector)
    if kind == "Abs":
        return each(abs, of("", "Input"))
    if kind == "TextureCoordinate":
        return inputs["uv"][props["coordinate_index"]]
    if kind in ("TextureSample", "VertexColor", "DecalColor"):
        colour = inputs[{"TextureSample": "sheet", "VertexColor": "vertex", "DecalColor": "decal"}[kind]]
        return colour[3:] if pin in ("A", "Alpha", "a") else colour[:3]
    if kind == "ComponentMask":
        return tuple(v for v, name in zip(of("", "Input"), "rgb") if props[name])
    if kind == "LinearInterpolate":
        return each(lambda a, b, t: a + (b - a) * t, of("A"), of("B"), of("Alpha"))
    if kind == "OneMinus":
        return each(lambda a: 1.0 - a, of("", "Input"))
    if kind == "Clamp":
        return each(lambda a: min(max(a, props["min_default"]), props["max_default"]), of("", "Input"))
    if kind == "Power":
        return each(lambda a: max(a, 0.0) ** props["const_exponent"], of("Base"))
    if kind == "DepthFade":
        return of("Opacity", "InOpacity")  # far from scenery
    operation = {"Add": lambda a, b: a + b, "Subtract": lambda a, b: a - b, "Multiply": lambda a, b: a * b,
                 "Divide": lambda a, b: a / b, "Max": max, "Min": min}[kind]
    return each(operation, of("A"), of("B"))


def result(links, material, prop, inputs):
    """What reaches one of the material's own inputs."""
    (source, out), = [(s, o) for s, o, t, p in links if t is None and s.path == material and p.endswith(prop)]
    return value(links, source, out, inputs)


def smoothstep(t):
    t = min(max(t, 0.0), 1.0)
    return t * t * (3.0 - 2.0 * t)


def close(a, b):
    return len(a) == len(b) and all(abs(x - y) < 1e-9 for x, y in zip(a, b))


def check_looks(links, materials):
    """The formulas of the flames, the explosion and the glinting fragments, worked through the graphs."""
    flame, bits, blast, combined = materials[1], materials[2], materials[4], materials[5]
    for sheet in ((1.0, 1.0, 1.0, 0.9), (0.9, 0.5, 0.1, 0.6), (0.2, 0.05, 0.0, 1.0), (0.0, 0.0, 0.0, 0.0)):
        hottest = max(sheet[:3])
        light = tuple(0.8 * tint * hottest * (c / max(hottest, 0.0001)) ** 1.5
                      for c, tint in zip(sheet[:3], (1.0, 0.7, 0.35)))
        for height, across in ((0.0, 0.0), (0.16, 0.0), (0.16, 1.0), (0.16, -1.0), (0.3, 0.5), (0.9, 1.0)):
            inputs = dict(sheet=sheet, vertex=(1.0, 1.0, 1.0, 0.5),
                          uv={0: (0.0, 0.0), 1: (0.0, 0.0), 2: (0.25, height), 3: (1.0, across)})
            foot = smoothstep((height - 0.02 - 0.4 * across ** 2) / 0.28)
            for material in (flame, combined):
                assert close(result(links, material, "MP_EMISSIVE_COLOR", inputs), light), (material, sheet)
                found = result(links, material, "MP_OPACITY", inputs)
                assert close(found, (sheet[3] * 0.5 * foot,)), (material, height, across, found)
        # Here UV2.y is metres above the ground.
        for metres in (-0.5, 0.0, 0.4, 1.0, 100.0):
            inputs = dict(sheet=sheet, vertex=(1.0, 1.0, 1.0, 0.5),
                          uv={0: (0.0, 0.0), 1: (0.0, 0.0), 2: (0.25, metres)})
            assert close(result(links, blast, "MP_EMISSIVE_COLOR", inputs), light), sheet
            found = result(links, blast, "MP_OPACITY", inputs)
            assert close(found, (sheet[3] * 0.5 * smoothstep(metres),)), (metres, found)
    for alpha in (1.0, 0.8, 0.5, 0.4, 0.0):
        found = result(links, bits, "MP_EMISSIVE_COLOR", dict(vertex=(0.85, 0.95, 1.0, alpha)))
        assert close(found, tuple(c * min(max(1.0 - 2.0 * alpha, 0.0), 1.0) * 0.9 for c in (0.85, 0.95, 1.0))), (alpha, found)
    scorch = materials[7]
    assert result(links, scorch, "MP_BASE_COLOR", {}) == (0.008, 0.007, 0.006)
    assert result(links, scorch, "MP_ROUGHNESS", {}) == (0.95,) and result(links, scorch, "MP_SPECULAR", {}) == (0.1,)
    for u, v in ((0.5, 0.5), (0.8, 0.5), (0.5, 0.1), (0.9, 0.9), (1.0, 0.5), (0.0, 0.0)):
        for sheet_alpha in (0.0, 0.25, 0.5, 1.0):
            inputs = dict(sheet=(0.1, 0.1, 0.1, sheet_alpha), vertex=(0.0, 0.0, 0.0, 0.8),
                          uv={0: (u, v), 1: (0.0, 0.0)})
            rounded = smoothstep((1.0 - 4.0 * ((u - 0.5) ** 2 + (v - 0.5) ** 2)) / 0.6)
            ragged = min(0.3 + 1.4 * sheet_alpha, 1.0)
            found = result(links, scorch, "MP_OPACITY", inputs)
            assert close(found, (0.8 * rounded * ragged,)), (u, v, sheet_alpha, found)
    wet = materials[8]
    assert result(links, wet, "MP_ROUGHNESS", {}) == (0.08,) and result(links, wet, "MP_SPECULAR", {}) == (0.5,)
    assert result(links, wet, "MP_METALLIC", {}) == (0.0,)
    for u, v in ((0.5, 0.5), (0.8, 0.5), (0.5, 0.1), (0.9, 0.9), (1.0, 0.5), (0.0, 0.0)):
        for sheet_alpha in (0.0, 0.25, 0.5, 1.0):
            inputs = dict(sheet=(0.1, 0.1, 0.1, sheet_alpha), vertex=(0.014, 0.022, 0.018, 0.7),
                          uv={0: (u, v), 1: (0.0, 0.0)})
            assert close(result(links, wet, "MP_BASE_COLOR", inputs), (0.014, 0.022, 0.018))
            inside = 1.0 - 4.0 * ((u - 0.5) ** 2 + (v - 0.5) ** 2)
            found = result(links, wet, "MP_OPACITY", inputs)
            assert close(found, (0.7 * smoothstep((inside - 0.6 * (1.0 - sheet_alpha)) / 0.35),)), (u, v, sheet_alpha, found)


def check_blood(links, mark, stain):
    """The blood materials: colour and opacity by thickness, and the cell that a decal's colour picks."""
    thin, thick = (0.215, 0.001, 0.0017), (0.09, 0.0005, 0.0005)
    assert result(links, mark, "MP_ROUGHNESS", {}) == (0.3,) and result(links, mark, "MP_SPECULAR", {}) == (0.1,)
    assert result(links, stain, "MP_ROUGHNESS", {}) == (0.3,) and result(links, stain, "MP_SPECULAR", {}) == (0.28,)
    # A wall that faces the decal, its steps between pixels of any length.
    facing = dict(WorldPosition=(900.0, 50.0, -120.0), DDX=(0.0, 0.3, 0.0), DDY=(0.0, 0.1, -0.7))
    for t in (0.0, 0.08, 0.2, 0.5, 0.75, 1.0):
        inputs = dict(sheet=(t, t, t, t), vertex=(1.0, 1.0, 1.0, 0.8), decal=(0.5, 0.75, 0.0, 0.8),
                      uv={0: (0.25, 0.5)}, ObjectOrientation=(1.0, 0.0, 0.0), **facing)
        colour = tuple(a + (b - a) * t for a, b in zip(thin, thick))
        opacity = (smoothstep((t - 0.08) / 0.42) * 0.8 * 0.95,)
        for material in (mark, stain):
            assert close(result(links, material, "MP_BASE_COLOR", inputs), colour), (material, t)
            assert close(result(links, material, "MP_OPACITY", inputs), opacity), (material, t)
    # Turned away from the wall by this many degrees, or thrown from behind it.
    for degrees in (0, 30, 49, 55, 60, 65, 71, 90, 110, 180):
        cosine = math.cos(math.radians(degrees))
        thrown = (cosine, 0.0, math.sin(math.radians(degrees)))
        inputs = dict(sheet=(1.0, 1.0, 1.0, 1.0), decal=(0.0, 0.0, 0.0, 0.8), uv={0: (0.5, 0.5)},
                      ObjectOrientation=thrown, **facing)
        found = result(links, stain, "MP_OPACITY", inputs)
        assert close(found, (0.8 * 0.95 * smoothstep((abs(cosine) - 0.34) / 0.3),)), (degrees, found)
        if degrees in (0, 30, 49, 180):
            assert close(found, (0.76,)), degrees
        if degrees in (71, 90):
            assert close(found, (0.0,)), degrees
    for material, wanted in ((mark, (0.25, 0.5)), (stain, (0.5625, 0.875))):
        (source, out), = [(s, o) for s, o, target, p in links
                          if target is not None and target.path == material and target.kind == "TextureSample"]
        assert close(value(links, source, out, dict(uv={0: (0.25, 0.5)}, decal=(0.5, 0.75, 0.0, 1.0))), wanted), material


def check_music(root):
    folder = os.path.join(root, "music")
    os.environ["VDS_FX_MUSIC"], os.environ["VDS_FX_ONLY"] = folder, "Music"
    # No folder, then no tracks in the list: nothing is done, and it says so.
    none = Fake()
    assert none.run() is None and not none.saved and any("No music" in m for m in none.logged)
    os.makedirs(folder)
    listing = os.path.join(folder, "MUSIC.json")

    def write(*tracks):
        with open(listing, "w", encoding="utf-8") as f:
            json.dump({"tracks": list(tracks)}, f)

    write()
    empty = Fake()
    assert empty.run() is None and not empty.saved and any("No music" in m for m in empty.logged)

    track = dict(file="a b.ogg", asset="MUS_Drive_06", title="T", artist="A", licence="CC0", url="u", gain_db=-6.0)
    # A listed file that has not arrived is passed over.
    write(track)
    absent = Fake()
    assert absent.run() is None and not absent.saved and any("MUS_Drive_06" in m for m in absent.logged)

    touch(folder, "a b.ogg")
    good = Fake()
    assert good.run() is None and good.saved == ["/Game/Audio/Music/MUS_Drive_06"], good.saved
    props = good.assets["/Game/Audio/Music/MUS_Drive_06"].props
    assert props["looping"] is True and props["compression_quality"] == 60
    assert props["loading_behavior"] == "SoundWaveLoadingBehavior.LOAD_ON_DEMAND"
    assert abs(props["volume"] - 10.0 ** -0.3) < 1e-9

    for wrong in (dict(track, asset="MUS_Drive_07"), dict(track, licence=""), {k: v for k, v in track.items() if k != "gain_db"}):
        write(wrong)
        bad = Fake()
        assert bad.run() is not None and not bad.saved, wrong
    write(track)
    assert Fake(no_import=["/Game/Audio/Music/MUS_Drive_06"]).run() is not None
    with open(listing, "w") as f:
        f.write("{")
    assert Fake().run() is not None
    del os.environ["VDS_FX_ONLY"]
    os.environ["VDS_FX_MUSIC"] = os.path.join(root, "nowhere")


def main():
    s = script_names()
    loops, shots, cues = s["LOOP_BANKS"], s["ONE_SHOT_BANKS"], s["UI_CUES"]
    materials = [f"/Game/Materials/M_VDS_{n}" for n in ("SmokeFlip", "FlameFlip", "CrashBits", "SkidMark", "ExplosionFlip", "SmokeFlameFlip", "SparkStreak", "Scorch", "WetPatch", "BloodMark", "BloodStain")]

    with tempfile.TemporaryDirectory() as root:
        wavs, tex = os.path.join(root, "wavs"), os.path.join(root, "tex")
        os.makedirs(wavs)
        os.makedirs(os.path.join(tex, "sub"))
        for bank in loops + shots:
            touch(wavs, f"SFX_{bank}_01.wav")
        touch(wavs, "SFX_Crunch_02.wav")
        touch(wavs, "stray.wav")
        for cue in cues:
            touch(wavs, f"UI_{cue}.wav")
        touch(tex, "WispySmoke01_8x8.tga")
        touch(os.path.join(tex, "sub"), "Flame02_16x4.tga")
        touch(tex, "Flame02-light_16x4.tga")
        touch(tex, "Explosion00_5x5.tga")
        touch(tex, "Explosion01-nofire_5x5.tga")
        os.makedirs(os.path.join(tex, "generated"))
        touch(os.path.join(tex, "generated"), "blood_sheet.png")
        os.environ["VDS_FX_WAVS"], os.environ["VDS_FX_TEXTURES"] = wavs, tex
        check_music(root)

        # A clean run, over materials that already exist.
        good = Fake(existing=materials)
        err = good.run()
        assert err is None, err
        assert set(materials) <= set(good.saved) and set(good.reset) == set(materials)
        assert len([p for p in good.saved if p.startswith("/Game/Audio/")]) == len(loops + shots + cues) + 1
        assert "/Game/Audio/stray" not in good.assets
        for bank in loops + shots:
            assert good.assets[f"/Game/Audio/SFX_{bank}_01"].props["looping"] == (bank in loops), bank
        textures = [f"/Game/Textures/T_VDS_{n}Flip" for n in ("Smoke", "Flame", "Explosion")]
        for path in textures:
            props = good.assets[path].props
            assert props["never_stream"] is True
            assert props["srgb"] and props["max_texture_size"] == 2048
            assert props["address_x"] == props["address_y"] == "TextureAddress.TA_CLAMP"
        sheet = "/Game/Textures/T_VDS_BloodSheet"
        props = good.assets[sheet].props
        assert not props["srgb"] and props["compression_settings"] == "TextureCompressionSettings.TC_MASKS"
        assert props["address_x"] == props["address_y"] == "TextureAddress.TA_CLAMP" and props["never_stream"] is True
        assert good.assets[materials[9]].props["translucency_lighting_mode"].endswith("TLM_SURFACE_PER_PIXEL_LIGHTING")
        assert good.assets[materials[9]].props["blend_mode"] == "BlendMode.BLEND_TRANSLUCENT"
        assert good.assets[materials[10]].props["material_domain"] == "MaterialDomain.MD_DEFERRED_DECAL"
        assert good.assets[materials[10]].props["blend_mode"] == "BlendMode.BLEND_TRANSLUCENT"
        check_blood(good.links, materials[9], materials[10])
        for path in (materials[0], materials[5]):
            props = good.assets[path].props
            assert props["translucency_lighting_mode"].endswith("PER_VERTEX_NON_DIRECTIONAL")
            assert props["shading_model"] == "MaterialShadingModel.MSM_DEFAULT_LIT"
            assert props["blend_mode"] == "BlendMode.BLEND_TRANSLUCENT"
        for path in (materials[1], materials[4]):
            assert good.assets[path].props["blend_mode"] == "BlendMode.BLEND_TRANSLUCENT"
            assert good.assets[path].props["shading_model"] == "MaterialShadingModel.MSM_UNLIT"
        assert good.assets[materials[2]].props["blend_mode"] == "BlendMode.BLEND_OPAQUE"
        for name in ("shading_model", "blend_mode"):
            assert good.assets[materials[7]].props[name] == good.assets[materials[3]].props[name], name
        coords = {t.path: set() for _, _, t, _ in good.links if t}
        for source, _, target, _ in good.links:
            if source.kind == "TextureCoordinate":
                coords[target.path].add(source.props["coordinate_index"])
        assert coords[materials[0]] == coords[materials[4]] == {0, 1, 2}
        assert coords[materials[1]] == coords[materials[5]] == {0, 1, 2, 3}
        sheets = {source.props["texture"].path for source, _, target, _ in good.links
                  if source.kind == "TextureSample" and target.path == materials[5]}
        assert len({s for s, _, t, _ in good.links if s.kind == "TextureSample" and s.path == materials[7]}) == 1
        assert len({s for s, _, t, _ in good.links if s.kind == "TextureSample" and s.path == materials[8]}) == 1
        props = good.assets[materials[8]].props
        assert props["translucency_lighting_mode"].endswith("TLM_SURFACE_PER_PIXEL_LIGHTING") and props["two_sided"] is True
        for name in ("shading_model", "blend_mode"):
            assert props[name] == good.assets[materials[3]].props[name], name
        assert sheets == {textures[0], textures[1]}, sheets
        # All the work of the two separate materials is in the combined one, up to the depth fade.
        def graph(path):
            return {(a.kind, t.kind, p) for a, _, t, p in good.links
                    if t and t.path == path and t.kind != "DepthFade"}
        assert graph(materials[0]) <= graph(materials[5]), graph(materials[0]) - graph(materials[5])
        assert graph(materials[1]) <= graph(materials[5]), graph(materials[1]) - graph(materials[5])
        emissive = {t for t in materials for source, _, target, pin in good.links
                    if target is None and source.path == t and pin.endswith("MP_EMISSIVE_COLOR")}
        assert emissive == {materials[1], materials[2], materials[4], materials[5], materials[6]}
        # Only flames have a rounded foot, which needs UV3.y. The explosion fades by its height above the ground.
        rounded = {t.path for source, _, t, _ in good.links
                   if t and t.kind == "ComponentMask" and t.props["g"] and source.kind == "TextureCoordinate"
                   and source.props["coordinate_index"] == 3}
        assert rounded == {materials[1], materials[5]}, rounded
        check_looks(good.links, materials)
        fades = {source.path: source.props["fade_distance_default"] for source, _, target, _ in good.links
                 if target is None and source.kind == "DepthFade"}
        assert fades == {materials[0]: 60.0, materials[1]: 60.0, materials[4]: 150.0, materials[5]: 60.0}, fades
        spark = good.assets[materials[6]].props
        assert spark["shading_model"] == "MaterialShadingModel.MSM_UNLIT" and spark["blend_mode"] == "BlendMode.BLEND_ADDITIVE"
        assert spark["two_sided"] is True and spark["enable_responsive_aa"] is True
        # A glint is a smoother, shinier fragment that also gives off a little light of its own.
        bits = {pin.split(".")[-1]: source for source, _, target, pin in good.links
                if target is None and source.path == materials[2]}
        assert set(bits) == {"MP_BASE_COLOR", "MP_ROUGHNESS", "MP_SPECULAR", "MP_EMISSIVE_COLOR"}, set(bits)
        assert bits["MP_ROUGHNESS"].kind == bits["MP_SPECULAR"].kind == "LinearInterpolate"

        # Every single connection is checked: refuse each in turn, under all its spellings.
        def key(source, target, pin):
            return (source.path, source.kind, target.kind if target else None,
                    {"UVs": "uv", "Coordinates": "uv", "Opacity": "op", "InOpacity": "op", "": "in", "Input": "in",
                     "Value": "in", "VectorInput": "in"}.get(pin, pin))

        wanted = sorted({key(a, t, p) for a, _, t, p in good.links}, key=str)
        for k in wanted:
            bad = Fake(refuse=lambda a, o, t, p: key(a, t, p) == k, existing=materials)
            assert bad.run() is not None, k
            assert k[0] not in bad.saved, k
            assert set(materials) - {k[0]} <= set(bad.saved), k

        # The second spelling of a pin is tried.
        alt = Fake(refuse=lambda a, o, t, p: p in ("UVs", "Opacity"))
        assert alt.run() is None

        # Each spelling of DecalColor's alpha is tried, and with none of them the material is not saved.
        for name in ("Alpha", "a"):
            other = Fake(decal_outputs=("", name))
            assert other.run() is None, name
            assert [o for s, o, _, _ in other.links if s.kind == "DecalColor" and o] == [name]
        none = Fake(decal_outputs=("",), existing=materials)
        message = str(none.run())
        assert "DecalColor" in message and "['A', 'Alpha', 'a']" in message, message
        assert materials[10] not in none.saved and materials[9] in none.saved

        # A failed import is not hidden by the asset from an earlier run.
        for path in ("/Game/Audio/SFX_Crunch_01", "/Game/Textures/T_VDS_FlameFlip"):
            bad = Fake(no_import=[path], existing=[path])
            assert bad.run() is not None and path not in bad.saved
        assert materials[1] not in bad.saved and materials[5] not in bad.saved and materials[0] in bad.saved

        for path in ("/Game/Audio/UI_TargetHit", "/Game/Textures/T_VDS_SmokeFlip", materials[3]):
            assert Fake(no_save=[path]).run() is not None, path

        # Named banks alone, leaving the rest as it was.
        os.environ["VDS_FX_ONLY"] = "Crunch, WindLoop"
        few = Fake(existing=materials)
        assert few.run() is None and not few.reset
        assert set(few.saved) == {f"/Game/Audio/SFX_{n}" for n in ("Crunch_01", "Crunch_02", "WindLoop_01")}, few.saved
        # Interface sounds go by their whole name.
        os.environ["VDS_FX_ONLY"] = "UI_MenuMove,UI_TargetHit,WindLoop"
        few = Fake(existing=materials)
        assert few.run() is None and not few.reset
        assert set(few.saved) == {f"/Game/Audio/{n}" for n in ("UI_MenuMove", "UI_TargetHit", "SFX_WindLoop_01")}, few.saved
        os.environ["VDS_FX_ONLY"] = "MenuMove"
        assert "MenuMove" in str(Fake(existing=materials).run())
        # The textures and their materials alone, which need no sounds.
        os.environ["VDS_FX_ONLY"] = "Flipbooks"
        os.environ["VDS_FX_WAVS"] = os.path.join(root, "nowhere")
        books = Fake(existing=materials)
        assert books.run() is None
        flip_materials = [materials[i] for i in (0, 1, 2, 4, 5, 7, 8, 9, 10)]
        textures.append(sheet)
        assert sorted(books.saved) == sorted(textures + flip_materials), books.saved
        assert sorted(books.reset) == sorted(flip_materials)
        os.environ["VDS_FX_WAVS"] = wavs
        os.environ["VDS_FX_ONLY"] = "Flipbooks,WindLoop"
        both = Fake()
        assert both.run() is None and set(both.saved) == set(textures + flip_materials) | {"/Game/Audio/SFX_WindLoop_01"}
        # One material or texture, named, and nothing else. No sounds are needed.
        os.environ["VDS_FX_WAVS"] = os.path.join(root, "nowhere")
        for path in materials + textures:
            os.environ["VDS_FX_ONLY"] = path.rsplit("/", 1)[1]
            one = Fake(existing=materials + textures)
            assert one.run() is None and one.saved == [path], (path, one.saved)
        os.environ["VDS_FX_ONLY"] = "M_VDS_SmokeFlameFlip"
        one = Fake(existing=textures)
        assert one.run() is None
        assert {s.props["texture"] for s, _, _, _ in one.links if s.kind == "TextureSample"} \
            == {one.assets[textures[0]], one.assets[textures[1]]}
        bare = Fake(existing=textures[:1])
        assert textures[1] in str(bare.run()) and not bare.saved
        os.environ["VDS_FX_ONLY"] = "M_VDS_SmokeFlameFlip,T_VDS_FlameFlip"
        pair = Fake(existing=textures[:1])
        assert pair.run() is None and sorted(pair.saved) == sorted([materials[5], textures[1]]), pair.saved
        os.environ["VDS_FX_WAVS"] = wavs
        os.environ["VDS_FX_ONLY"] = "Wind"
        assert Fake(existing=materials).run() is not None
        del os.environ["VDS_FX_ONLY"]

        # A flipbook whose grid the C++ cannot read.
        os.rename(os.path.join(tex, "sub", "Flame02_16x4.tga"), os.path.join(tex, "sub", "Flame02_8x8.tga"))
        bad = Fake()
        assert "8x8" in str(bad.run()) and materials[1] not in bad.saved
        os.rename(os.path.join(tex, "sub", "Flame02_8x8.tga"), os.path.join(tex, "sub", "Flame02_16x4.tga"))

        # A missing bank, a missing cue and a missing folder.
        for name in ("SFX_RoadNoise_01.wav", "UI_BlastReady.wav", "SFX_Crunch_01.wav"):
            os.rename(os.path.join(wavs, name), os.path.join(root, name))
            assert Fake().run() is not None, name
            os.rename(os.path.join(root, name), os.path.join(wavs, name))
        os.environ["VDS_FX_WAVS"] = os.path.join(root, "nowhere")
        bad = Fake()
        assert bad.run() is not None and set(materials) <= set(bad.saved)

    print(f"OK: {len(wanted)} connections checked")


if __name__ == "__main__":
    main()
