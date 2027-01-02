"""Runs make_people_faces.py against a fake `unreal` module. Plain asserts."""

import os
import runpy
import sys
import types

SCRIPT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "make_people_faces.py")
PACK, OUT = "/Game/CitySampleCrowd/Character", "/Game/VDSPeople"


class Obj:
    def __init__(self, path="", **props):
        self.path, self.props = path, props

    def set_editor_property(self, name, value):
        assert name in self.props, f"no property {name}"
        self.props[name] = value

    def get_editor_property(self, name):
        return self.props[name]

    def get_name(self):
        return self.path.rsplit("/", 1)[-1]

    get_path_name = get_name


class Instance(Obj):
    def __init__(self, path="", cell=None, uses=None, parent=None):
        super().__init__(path)
        self.cell, self.uses, self.parent = cell, uses, parent


class Level(Obj):
    def __init__(self, default=0):
        super().__init__(default=default)


def face(path, cell, levels=8):
    head = Instance(f"{path}/M_HeadSynthesized", cell, True)
    used = [Obj(material_slot_name="head", material_interface=head), Obj(material_slot_name="eye", material_interface=Obj("M_Eye"))]
    mesh = Obj(path, min_lod=Level(1), lod_settings="shared", post_process_anim_blueprint="anim", materials=used)
    mesh.levels = levels
    return mesh


def run(own_skin=(), missing=(), levels=8, before=None):
    assets = before if before is not None else {}
    shared = Instance("M_BodySynthesized", 0.0, True)
    for kind, body in (("Male", "m"), ("Female", "f")):
        path = f"{PACK}/{kind}/NormalWeight/Meshes/{body}_tal_nrw_body"
        assets[path] = Obj(path, materials=[Obj(material_slot_name="body", material_interface=shared)])
    people = [("Male", "m_001", "Hair_S_AfroFade"), ("Male", "m_002", "Hair_S_CurlyFade"),
              ("Female", "f_003", "Hair_S_LowPonytail"), ("Female", "f_005", "Hair_M_BobCurly")]
    for number, (kind, who, hair) in enumerate(people, 1):
        for path, asset in ((f"{PACK}/{kind}/{who}/Face/{who}_nrw_FaceMesh", face(who, float(number), levels)),
                            (f"{PACK}/{kind}/{who}/Hair/Helmets/{hair}_Helmet_LOD5", Obj(hair))):
            if path not in missing:
                assets[path] = asset
        if who in own_skin:
            assets[f"{PACK}/{kind}/{who}/Materials/M_BodySynthesized"] = Instance(f"own_{who}", 9.0, True)
    saved, errors = [], []

    def duplicate(source, path):
        old = assets[source]
        new = Obj(path, **old.props)
        new.levels = getattr(old, "levels", 0)
        assets[path] = new
        return new

    def create(name, folder, kind, factory):
        assets[f"{folder}/{name}"] = Instance(f"{folder}/{name}")
        return assets[f"{folder}/{name}"]

    def save(asset, only_if_is_dirty):
        saved.append(asset.path)
        return True

    def set_cell(instance, name, value):
        assert name == "AtlasSelector"
        instance.cell = value

    m = types.ModuleType("unreal")
    m.EditorAssetLibrary = types.SimpleNamespace(
        does_asset_exist=assets.__contains__, load_asset=assets.get, duplicate_asset=duplicate, save_loaded_asset=save)
    m.MaterialEditingLibrary = types.SimpleNamespace(
        get_scalar_parameter_names=lambda i: ["AtlasSelector"] if i.cell is not None else [],
        get_static_switch_parameter_names=lambda i: ["UseAtlasSelection"] if i.uses is not None else [],
        get_material_instance_scalar_parameter_value=lambda i, n: i.cell,
        get_material_instance_static_switch_parameter_value=lambda i, n: i.uses,
        set_material_instance_scalar_parameter_value=set_cell,
        set_material_instance_parent=lambda i, p: setattr(i, "parent", p),
        update_material_instance=lambda i: None)
    m.get_editor_subsystem = lambda kind: types.SimpleNamespace(
        get_lod_count=lambda mesh: mesh.levels, get_num_sections=lambda mesh, lod: 2,
        get_lod_material_slot=lambda mesh, lod, s: s, get_num_verts=lambda mesh, lod: 1000)
    m.SkeletalMeshEditorSubsystem = None
    m.MaterialInstanceConstant, m.MaterialInstanceConstantFactoryNew, m.PerPlatformInt = Instance, Obj, Level
    m.AssetToolsHelpers = types.SimpleNamespace(get_asset_tools=lambda: types.SimpleNamespace(create_asset=create))
    m.log, m.log_warning, m.log_error = lambda t: None, errors.append, errors.append
    sys.modules["unreal"] = m
    runpy.run_path(SCRIPT, run_name="__main__")
    assert all(p.startswith(OUT) for p in saved), f"saved outside {OUT}: {saved}"
    return assets, saved, errors


assets, saved, errors = run(own_skin=("f_003",))
assert not errors, errors
assert len(saved) == 12, saved
for who, cell in (("m_001", 1.0), ("m_002", 2.0), ("f_003", None), ("f_005", 4.0)):
    mesh, skin = assets[f"{OUT}/SK_VDS_Face_{who}"], assets[f"{OUT}/MI_VDS_Skin_{who}"]
    assert mesh.props["min_lod"].props["default"] == 3
    assert mesh.props["lod_settings"] is None and mesh.props["post_process_anim_blueprint"] is None
    assert f"{OUT}/SM_VDS_Hair_{who}" in assets
    assert skin.cell == cell and skin.parent.path == (f"own_{who}" if cell is None else "M_BodySynthesized")
# The pack is left as it was.
assert assets[f"{PACK}/Male/m_001/Face/m_001_nrw_FaceMesh"].props["lod_settings"] == "shared"

again, saved, errors = run(own_skin=("f_003",), before=assets)
assert not errors and len(saved) == 12

_, saved, errors = run(missing=(f"{PACK}/Male/m_002/Face/m_002_nrw_FaceMesh",))
assert len(errors) == 1 and "m_002" in errors[0] and len(saved) == 9, (errors, saved)

_, saved, errors = run(levels=3)
assert len(errors) == 4 and not saved

# The names here and in the game must agree.
with open(os.path.join(os.path.dirname(SCRIPT), "../../ue5/VehicleDestructionSandbox/Source/VDSVehicles/Private/VDSPeopleFaces.cpp")) as f:
    game = f.read()
for name in ("m_001", "m_002", "f_003", "f_005", "SK_VDS_Face_", "SM_VDS_Hair_", "MI_VDS_Skin_", f"{OUT}/"):
    assert f'"{name}"' in game, name
print("OK")
