"""
import_crash_fx.py

UE 5.9 Editor Python: imports the crash sounds and the smoke and fire flipbooks,
and builds the seven materials that draw them. Touches no other asset and no config.

    UnrealEditor-Cmd <project>.uproject -run=pythonscript -script=<this file>

VDS_FX_WAVS and VDS_FX_TEXTURES override the input folders (default: wavs and
sources beside this script). VDS_FX_ONLY takes sound banks, such as WindLoop,Groan,
Flipbooks for the three textures, their materials and M_VDS_CrashBits, and the name of a
single texture or material, such as M_VDS_SmokeFlameFlip: only what is named is imported
or built, because every import saves its assets again. A material whose texture is not
imported in the same run uses the one already in the project. The game's volume for a
light crash is set for the CrashLight recording as it is built now, so import it together
with the textures (VDS_FX_ONLY=Flipbooks,CrashLight) unless it has been already.
Any failure is logged and raised at the end.
"""

import os
import re
import shutil
import tempfile

import unreal

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))

# Asset name, source file name, columns and rows. A file may carry its grid after the name, e.g. WispySmoke01_8x8.png.
# The grids must equal VDSSmokeFlip*/VDSFireFlip*/VDSBlastFlip* in VDSCrashFXSubsystem.cpp, which works out the UVs.
FLIPBOOKS = {
    "smoke": ("T_VDS_SmokeFlip", "WispySmoke01", (8, 8)),
    "fire": ("T_VDS_FlameFlip", "Flame02", (16, 4)),
    "explosion": ("T_VDS_ExplosionFlip", "Explosion00", (5, 5)),
}

AUDIO_DEST = "/Game/Audio"
TEX_DEST = "/Game/Textures"
MAT_DEST = "/Game/Materials"

# The names that VDSCrashFXSubsystem.cpp loads.
LOOP_BANKS = ("TyreScreech", "MetalScrape", "FireLoop", "EngineIdle", "EngineLow",
              "EngineHigh", "TruckIdle", "TruckHigh", "RoadNoise", "WindLoop", "SteamHiss", "HornStuck")
ONE_SHOT_BANKS = ("CrashLight", "CrashMedium", "CrashHeavy", "Crunch", "DebrisTail", "LowBoom",
                  "GlassBreak", "GlassTinkle", "PanelDrop", "WheelDrop", "TyreBlowout", "Explosion",
                  "ScenicHit", "Groan", "CrashRumble", "HotMetal")
UI_CUES = ("CountdownTick", "BlastReady", "TargetHit", "ResultNone", "ResultBronze",
           "ResultSilver", "ResultGold", "ResultPlatinum")

IMAGE_EXTS = (".tga", ".png", ".tif", ".tiff", ".exr")
# How much brighter than its own colour the hottest part is.
FLAME_GLOW = 0.8
EXPLOSION_GLOW = 1.5

ASSET_TOOLS = unreal.AssetToolsHelpers.get_asset_tools()
MAT_LIB = unreal.MaterialEditingLibrary
EDITOR_LIB = unreal.EditorAssetLibrary

ERRORS = []


def fail(message):
    ERRORS.append(message)
    unreal.log_error(f"[VDS] {message}")


def ensure_dir(content_path):
    if not EDITOR_LIB.does_directory_exist(content_path):
        EDITOR_LIB.make_directory(content_path)


def save(asset_path):
    if not EDITOR_LIB.save_asset(asset_path, only_if_is_dirty=False):
        raise RuntimeError(f"could not save {asset_path}")
    unreal.log(f"[VDS] Saved {asset_path}")


def set_prop(obj, names, value):
    """Sets the first property spelling that the engine accepts."""
    problems = []
    for name in names:
        try:
            obj.set_editor_property(name, value)
            return
        except Exception as e:  # the engine raises plain Exception for unknown names
            problems.append(f"{name}: {e}")
    raise RuntimeError(f"could not set any of {list(names)} on {obj}: {'; '.join(problems)}")


def import_file(path, dest_dir, name):
    """Imports one file and returns the asset. An old asset left by an earlier run does not count."""
    task = unreal.AssetImportTask()
    task.filename = path
    task.destination_path = dest_dir
    task.destination_name = name
    task.automated = True
    task.replace_existing = True
    task.save = False
    ASSET_TOOLS.import_asset_tasks([task])

    dest = f"{dest_dir}/{name}"
    imported = [str(p).split(".")[0] for p in task.get_editor_property("imported_object_paths")]
    if dest not in imported:
        raise RuntimeError(f"import of {path} did not produce {dest} (got {imported})")
    asset = unreal.load_asset(dest)
    if not asset:
        raise RuntimeError(f"cannot load {dest} after import")
    return asset


# --- sounds -------------------------------------------------------------------

def import_sounds(folder, only=()):
    if not os.path.isdir(folder):
        fail(f"WAV folder not found: {folder}")
        return
    loops = {f"SFX_{b}_{i:02d}" for b in LOOP_BANKS for i in range(1, 9)}
    known = loops | {f"SFX_{b}_{i:02d}" for b in ONE_SHOT_BANKS for i in range(1, 9)}
    known |= {f"UI_{c}" for c in UI_CUES}

    found = {}
    for file_name in sorted(os.listdir(folder)):
        stem, ext = os.path.splitext(file_name)
        if ext.lower() != ".wav":
            continue
        if stem in known:
            found[stem] = os.path.join(folder, file_name)
        else:
            unreal.log_warning(f"[VDS] Skipped {file_name}: the game loads no sound of that name")

    # A bank stops at its first gap, and a bank with nothing is silent in the game without complaint.
    for bank in LOOP_BANKS + ONE_SHOT_BANKS:
        numbers = [i for i in range(1, 9) if f"SFX_{bank}_{i:02d}" in found]
        if not numbers or numbers != list(range(1, len(numbers) + 1)):
            fail(f"bank {bank}: variants must run from 01 without gaps, found {numbers}")
    for cue in UI_CUES:
        if f"UI_{cue}" not in found:
            fail(f"missing UI_{cue}.wav")

    for bank in only:
        if bank not in LOOP_BANKS + ONE_SHOT_BANKS:
            fail(f"VDS_FX_ONLY: no sound bank, texture or material called {bank}")
    ensure_dir(AUDIO_DEST)
    for name, path in found.items():
        if only and name[4:-3] not in only:
            continue
        try:
            wave = import_file(path, AUDIO_DEST, name)
            set_prop(wave, ("looping",), name in loops)
            save(f"{AUDIO_DEST}/{name}")
        except Exception as e:
            fail(f"sound {name}: {e}")


# --- textures -----------------------------------------------------------------

def find_flipbook(folder, source, cpp_grid):
    wanted = source.lower()
    matches = []
    for root, _, files in os.walk(folder):
        for file_name in files:
            stem, ext = os.path.splitext(file_name.lower())
            if ext in IMAGE_EXTS and (stem == wanted or stem.startswith(wanted + "_")):
                matches.append(os.path.join(root, file_name))
    if len(matches) != 1:
        raise RuntimeError(f"expected one image named {source} under {folder}, found {sorted(matches)}")

    grid = re.search(r"(\d+)x(\d+)", os.path.basename(matches[0])[len(source):])
    if not grid:
        unreal.log_warning(f"[VDS] {matches[0]} names no grid; assuming {cpp_grid[0]}x{cpp_grid[1]}")
    elif (int(grid[1]), int(grid[2])) != cpp_grid:
        raise RuntimeError(f"{matches[0]} is {grid[1]}x{grid[2]} but the C++ reads {cpp_grid[0]}x{cpp_grid[1]}; "
                           "choose another flipbook in FLIPBOOKS or change the C++ constants")
    return matches[0]


def import_flipbook(folder, asset_name, source, cpp_grid):
    path = find_flipbook(folder, source, cpp_grid)
    ensure_dir(TEX_DEST)
    # Interchange names an asset after its file and ignores destination_name, so import a renamed copy.
    with tempfile.TemporaryDirectory() as work:
        renamed = os.path.join(work, asset_name + os.path.splitext(path)[1].lower())
        shutil.copyfile(path, renamed)
        texture = import_file(renamed, TEX_DEST, asset_name)
    set_prop(texture, ("srgb",), True)
    set_prop(texture, ("address_x",), unreal.TextureAddress.TA_CLAMP)
    set_prop(texture, ("address_y",), unreal.TextureAddress.TA_CLAMP)
    set_prop(texture, ("max_texture_size",), 2048)
    set_prop(texture, ("mip_gen_settings",), unreal.TextureMipGenSettings.TMGS_FROM_TEXTURE_GROUP)
    # Nothing tells the streamer how large the billboards are, and it drew the sheets at their smallest.
    set_prop(texture, ("never_stream",), True)
    save(f"{TEX_DEST}/{asset_name}")
    return texture


# --- materials ----------------------------------------------------------------

def create_or_reset_material(mat_name):
    dest_path = f"{MAT_DEST}/{mat_name}"
    if EDITOR_LIB.does_asset_exist(dest_path):
        mat = unreal.load_asset(dest_path)
        if not mat:
            raise RuntimeError(f"{dest_path} exists but cannot be loaded")
        MAT_LIB.delete_all_material_expressions(mat)
        return mat
    mat = ASSET_TOOLS.create_asset(mat_name, MAT_DEST, unreal.Material, unreal.MaterialFactoryNew())
    if not mat:
        raise RuntimeError(f"could not create {dest_path}")
    return mat


def setup(mat, shading, blend, two_sided=True):
    set_prop(mat, ("shading_model",), shading)
    set_prop(mat, ("blend_mode",), blend)
    set_prop(mat, ("two_sided",), two_sided)


def node(mat, expr_class, x, y, **props):
    expr = MAT_LIB.create_material_expression(mat, expr_class, x, y)
    if not expr:
        raise RuntimeError(f"could not create {expr_class}")
    for name, value in props.items():
        set_prop(expr, (name,), value)
    return expr


def constant(mat, value, x, y):
    return node(mat, unreal.MaterialExpressionConstant, x, y, r=value)


def link(source, outputs, target, inputs):
    """Connects two nodes, trying each known pin spelling. A silent failure would leave a broken material."""
    for out in outputs:
        for pin in inputs:
            if MAT_LIB.connect_material_expressions(source, out, target, pin):
                return
    raise RuntimeError(f"no connection from {source} {list(outputs)} to {target} {list(inputs)}")


def output(source, outputs, prop):
    for out in outputs:
        if MAT_LIB.connect_material_property(source, out, prop):
            return
    raise RuntimeError(f"no connection from {source} {list(outputs)} to {prop}")


# First output of a node: unnamed, or RGB on colour nodes.
OUT = ("",)
RGB = ("RGB", "")
ALPHA = ("A",)


def binary(mat, expr_class, a, b, x, y, a_out=OUT, b_out=OUT):
    expr = node(mat, expr_class, x, y)
    link(a, a_out, expr, ("A",))
    link(b, b_out, expr, ("B",))
    return expr


def multiply(mat, a, b, x, y, a_out=OUT, b_out=OUT):
    return binary(mat, unreal.MaterialExpressionMultiply, a, b, x, y, a_out, b_out)


def uv(mat, index, x, y):
    return node(mat, unreal.MaterialExpressionTextureCoordinate, x, y, coordinate_index=index)


def channel(mat, source, name, x, y):
    mask = node(mat, unreal.MaterialExpressionComponentMask, x, y,
                r=name == "r", g=name == "g", b=name == "b", a=False)
    link(source, OUT, mask, ("", "Input"))
    return mask


def flipbook(mat, texture):
    """The two frames the C++ puts in UV0 and UV1, blended by UV2.x. Returns the colour and alpha nodes."""
    frames = []
    for index in (0, 1):
        sample = node(mat, unreal.MaterialExpressionTextureSample, -900, -200 + index * 300,
                      texture=texture, sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_COLOR)
        link(uv(mat, index, -1150, -200 + index * 300), OUT, sample, ("UVs", "Coordinates"))
        frames.append(sample)
    blend = channel(mat, uv(mat, 2, -900, 420), "r", -720, 420)
    mixed = []
    for i, pin in enumerate((RGB, ALPHA)):
        lerp = node(mat, unreal.MaterialExpressionLinearInterpolate, -600, -150 + i * 220)
        link(frames[0], pin, lerp, ("A",))
        link(frames[1], pin, lerp, ("B",))
        link(blend, OUT, lerp, ("Alpha",))
        mixed.append(lerp)
    return mixed


def depth_fade(mat, distance_cm, opacity, x, y):
    """Fades a puff where it cuts into scenery, so that there is no hard line."""
    fade = node(mat, unreal.MaterialExpressionDepthFade, x, y,
                fade_distance_default=distance_cm, opacity_default=1.0)
    if opacity is not None:
        link(opacity, OUT, fade, ("Opacity", "InOpacity"))
    return fade


def smoke_look(mat, texture):
    """The smoke's base colour, and its opacity before the depth fade."""
    colour, alpha = flipbook(mat, texture)
    vc = node(mat, unreal.MaterialExpressionVertexColor, -600, -350)
    # The sheet is a dark grey (about 0.1 in linear light), which would turn white tyre smoke black.
    # Lift it to a light shade, keeping the billows' own light and dark, and let the particle set the colour.
    lifted = binary(mat, unreal.MaterialExpressionAdd, multiply(mat, colour, constant(mat, 5.0, -600, -500), -500, -450),
                    constant(mat, 0.1, -600, -420), -450, -400)
    shade = node(mat, unreal.MaterialExpressionClamp, -400, -350, min_default=0.0, max_default=1.0)
    link(lifted, OUT, shade, ("", "Input"))
    base = multiply(mat, vc, shade, -350, -250, a_out=RGB)
    # Cut the faintest haze and firm up the rest, so that a puff has an edge.
    trimmed = binary(mat, unreal.MaterialExpressionSubtract, alpha, constant(mat, 0.1, -500, 200), -450, 150)
    firmed = node(mat, unreal.MaterialExpressionClamp, -300, 150, min_default=0.0, max_default=1.0)
    link(multiply(mat, trimmed, constant(mat, 1.6, -450, 250), -380, 150), OUT, firmed, ("", "Input"))
    return base, multiply(mat, firmed, vc, -250, 100, b_out=ALPHA)


def flame_look(mat, texture, glow, base_fade):
    """A flame's own light, brighter where hotter, and its opacity before the depth fade."""
    colour, alpha = flipbook(mat, texture)
    red, green, blue = (channel(mat, colour, name, -450, -550 + i * 80) for i, name in enumerate("rgb"))
    hottest = binary(mat, unreal.MaterialExpressionMax,
                     binary(mat, unreal.MaterialExpressionMax, red, green, -320, -550), blue, -220, -500)
    gain = binary(mat, unreal.MaterialExpressionAdd, multiply(mat, hottest, constant(mat, glow, -220, -380), -120, -450),
                  constant(mat, 1.0, -120, -340), -40, -400)
    emissive = multiply(mat, colour, gain, -50, -150)
    # The particle comes and goes by vertex alpha. The vertex colour is not used.
    vc = node(mat, unreal.MaterialExpressionVertexColor, -600, -350)
    opacity = multiply(mat, alpha, vc, -350, 100, b_out=ALPHA)
    if base_fade:
        # The sheet's flames end in a flat foot: fade it in over the lowest fifth of the quad (UV2.y), squared.
        height = channel(mat, uv(mat, 2, -600, 600), "g", -450, 600)
        rise = node(mat, unreal.MaterialExpressionClamp, -250, 600, min_default=0.0, max_default=1.0)
        link(multiply(mat, height, constant(mat, 5.0, -450, 680), -350, 600), OUT, rise, ("", "Input"))
        opacity = multiply(mat, opacity, multiply(mat, rise, rise, -150, 600), -50, 200)
    return emissive, opacity


def lit_translucent(mat):
    setup(mat, unreal.MaterialShadingModel.MSM_DEFAULT_LIT, unreal.BlendMode.BLEND_TRANSLUCENT)
    set_prop(mat, ("translucency_lighting_mode",),
             unreal.TranslucencyLightingMode.TLM_VOLUMETRIC_PER_VERTEX_NON_DIRECTIONAL)
    output(constant(mat, 0.95, -350, -100), OUT, unreal.MaterialProperty.MP_ROUGHNESS)


def faded_opacity(mat, opacity, distance_cm=60.0):
    output(depth_fade(mat, distance_cm, opacity, -150, 100), OUT, unreal.MaterialProperty.MP_OPACITY)


def build_smoke_flip(mat, texture):
    lit_translucent(mat)
    base, opacity = smoke_look(mat, texture)
    output(base, OUT, unreal.MaterialProperty.MP_BASE_COLOR)
    faded_opacity(mat, opacity)


def unlit_flames(mat, texture, glow, base_fade, fade_cm):
    """Fire and explosions: their own colours, covering what is behind them."""
    setup(mat, unreal.MaterialShadingModel.MSM_UNLIT, unreal.BlendMode.BLEND_TRANSLUCENT)
    emissive, opacity = flame_look(mat, texture, glow, base_fade)
    output(emissive, OUT, unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    faded_opacity(mat, opacity, fade_cm)


def build_flame_flip(mat, texture):
    unlit_flames(mat, texture, FLAME_GLOW, True, 60.0)


def build_explosion_flip(mat, texture):
    # Wider and softer where it meets the ground, which it sits on. Its sheet has no flat foot.
    unlit_flames(mat, texture, EXPLOSION_GLOW, False, 150.0)


def build_spark_streak(mat):
    """Additive streaks, bright down the middle (UV0.x is across), kept sharp by responsive anti-aliasing."""
    setup(mat, unreal.MaterialShadingModel.MSM_UNLIT, unreal.BlendMode.BLEND_ADDITIVE)
    set_prop(mat, ("enable_responsive_aa",), True)
    across = channel(mat, uv(mat, 0, -900, 100), "r", -750, 100)
    other_side = node(mat, unreal.MaterialExpressionOneMinus, -600, 180)
    link(across, OUT, other_side, ("", "Input"))
    nearest = binary(mat, unreal.MaterialExpressionMin, across, other_side, -450, 100)
    profile = multiply(mat, nearest, constant(mat, 2.0, -450, 200), -350, 100)
    soft = multiply(mat, profile, profile, -250, 100)
    vc = node(mat, unreal.MaterialExpressionVertexColor, -600, -200)
    bright = multiply(mat, vc, constant(mat, 30.0, -450, -120), -300, -200, a_out=RGB)
    output(multiply(mat, bright, soft, -150, -100), OUT, unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    output(vc, ALPHA, unreal.MaterialProperty.MP_OPACITY)


def build_smoke_flame_flip(mat, smoke_texture, flame_texture):
    """Smoke and flames in one material, so that one mesh can sort them together. UV3.x is 0 for smoke
    and 1 for a flame. Smoke looks as in M_VDS_SmokeFlip; a flame is black to the lights and glows."""
    lit_translucent(mat)
    base, smoke_opacity = smoke_look(mat, smoke_texture)
    emissive, flame_opacity = flame_look(mat, flame_texture, FLAME_GLOW, True)
    kind = channel(mat, uv(mat, 3, -500, 500), "r", -350, 500)
    smoke = node(mat, unreal.MaterialExpressionOneMinus, -250, 450)
    link(kind, OUT, smoke, ("", "Input"))
    output(multiply(mat, base, smoke, -150, -250), OUT, unreal.MaterialProperty.MP_BASE_COLOR)
    output(multiply(mat, emissive, kind, -20, -150), OUT, unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    opacity = node(mat, unreal.MaterialExpressionLinearInterpolate, -220, 100)
    link(smoke_opacity, OUT, opacity, ("A",))
    link(flame_opacity, OUT, opacity, ("B",))
    link(kind, OUT, opacity, ("Alpha",))
    faded_opacity(mat, opacity)


def build_crash_bits(mat):
    setup(mat, unreal.MaterialShadingModel.MSM_DEFAULT_LIT, unreal.BlendMode.BLEND_OPAQUE)
    vc = node(mat, unreal.MaterialExpressionVertexColor, -400, -100)
    output(vc, RGB, unreal.MaterialProperty.MP_BASE_COLOR)
    # Glass that glints: the C++ lowers vertex alpha, which makes a fragment smoother and shinier, so that it
    # catches whatever light there is. Vertex alpha 1 is the ordinary matt fragment.
    for i, (glinting, matt, prop) in enumerate(((0.08, 0.45, unreal.MaterialProperty.MP_ROUGHNESS),
                                                (1.0, 0.5, unreal.MaterialProperty.MP_SPECULAR))):
        lerp = node(mat, unreal.MaterialExpressionLinearInterpolate, -200, 60 + i * 200)
        link(constant(mat, glinting, -400, 60 + i * 200), OUT, lerp, ("A",))
        link(constant(mat, matt, -400, 140 + i * 200), OUT, lerp, ("B",))
        link(vc, ALPHA, lerp, ("Alpha",))
        output(lerp, OUT, prop)


def build_skid_mark(mat):
    setup(mat, unreal.MaterialShadingModel.MSM_DEFAULT_LIT, unreal.BlendMode.BLEND_TRANSLUCENT)
    colour = node(mat, unreal.MaterialExpressionConstant3Vector, -400, -300,
                  constant=unreal.LinearColor(0.015, 0.015, 0.018, 1.0))
    output(colour, OUT, unreal.MaterialProperty.MP_BASE_COLOR)
    output(constant(mat, 0.85, -400, -180), OUT, unreal.MaterialProperty.MP_ROUGHNESS)

    coords = uv(mat, 0, -1400, 100)
    across = channel(mat, coords, "r", -1200, 60)
    metres = channel(mat, coords, "g", -1200, 300)

    # Soft edges: rises over the outer fifth on each side.
    other_side = node(mat, unreal.MaterialExpressionOneMinus, -1050, 120)
    link(across, OUT, other_side, ("", "Input"))
    nearest = binary(mat, unreal.MaterialExpressionMin, across, other_side, -900, 60)
    edge = node(mat, unreal.MaterialExpressionClamp, -600, 60, min_default=0.0, max_default=1.0)
    link(multiply(mat, nearest, constant(mat, 5.0, -900, 160), -750, 60), OUT, edge, ("", "Input"))

    # Streaks run along the mark and wander a little with distance: 0.82 + 0.18 sin(6u + wander).
    # A period of 1 makes the sine nodes count in cycles.
    wander = node(mat, unreal.MaterialExpressionSine, -900, 300, period=1.0)
    link(multiply(mat, metres, constant(mat, 0.35, -1200, 400), -1050, 300), OUT, wander, ("", "Input"))
    bend = multiply(mat, wander, constant(mat, 0.15, -900, 400), -750, 300)
    lanes = multiply(mat, across, constant(mat, 6.0, -900, 220), -750, 200)
    phase = binary(mat, unreal.MaterialExpressionAdd, lanes, bend, -600, 240)
    wave = node(mat, unreal.MaterialExpressionSine, -450, 240, period=1.0)
    link(phase, OUT, wave, ("", "Input"))
    depth = multiply(mat, wave, constant(mat, 0.18, -450, 340), -300, 240)
    streaks = binary(mat, unreal.MaterialExpressionAdd, depth, constant(mat, 0.82, -300, 340), -180, 240)

    vc = node(mat, unreal.MaterialExpressionVertexColor, -600, -80)
    strength = multiply(mat, vc, constant(mat, 0.72, -600, -20), -400, -60, a_out=ALPHA)
    shaped = multiply(mat, strength, edge, -250, 0)
    output(multiply(mat, shaped, streaks, -100, 80), OUT, unreal.MaterialProperty.MP_OPACITY)


def build_material(mat_name, builder, *args):
    """Saves only a complete graph, so a failed run leaves the material on disk as it was."""
    try:
        ensure_dir(MAT_DEST)
        mat = create_or_reset_material(mat_name)
        builder(mat, *args)
        MAT_LIB.layout_material_expressions(mat)
        MAT_LIB.recompile_material(mat)
        save(f"{MAT_DEST}/{mat_name}")
    except Exception as e:
        fail(f"material {mat_name}: {e}")


# Each material's builder and the flipbooks it samples.
MATERIALS = {
    "M_VDS_SmokeFlip": (build_smoke_flip, ("smoke",)),
    "M_VDS_FlameFlip": (build_flame_flip, ("fire",)),
    "M_VDS_ExplosionFlip": (build_explosion_flip, ("explosion",)),
    "M_VDS_SmokeFlameFlip": (build_smoke_flame_flip, ("smoke", "fire")),
    "M_VDS_CrashBits": (build_crash_bits, ()),
    "M_VDS_SkidMark": (build_skid_mark, ()),
    "M_VDS_SparkStreak": (build_spark_streak, ()),
}


def project_texture(key):
    """The texture an earlier run imported."""
    path = f"{TEX_DEST}/{FLIPBOOKS[key][0]}"
    texture = unreal.load_asset(path) if EDITOR_LIB.does_asset_exist(path) else None
    if not texture:
        raise RuntimeError(f"{path} is not in the project: import it in the same run")
    return texture


def main():
    ERRORS.clear()
    wavs = os.environ.get("VDS_FX_WAVS") or os.path.join(SCRIPT_DIR, "wavs")
    folder = os.environ.get("VDS_FX_TEXTURES") or os.path.join(SCRIPT_DIR, "sources")

    only = tuple(b.strip() for b in os.environ.get("VDS_FX_ONLY", "").split(",") if b.strip())

    assets = {"Flipbooks", *MATERIALS, *(flipbook_asset[0] for flipbook_asset in FLIPBOOKS.values())}
    banks = tuple(name for name in only if name not in assets)
    if banks or not only:
        import_sounds(wavs, banks)

    everything, books = not only, "Flipbooks" in only
    # A texture that fails here is None, and the materials that need it are left alone.
    imported = {}
    for key, (asset_name, source, grid) in FLIPBOOKS.items():
        if everything or books or asset_name in only:
            try:
                imported[key] = import_flipbook(folder, asset_name, source, grid)
            except Exception as e:
                imported[key] = None
                fail(f"{key} flipbook: {e}")

    for mat_name, (builder, keys) in MATERIALS.items():
        if not (everything or mat_name in only or (books and (keys or mat_name == "M_VDS_CrashBits"))):
            continue
        # Without its texture a material is not touched: the game then keeps what it had.
        if any(key in imported and imported[key] is None for key in keys):
            continue
        try:
            textures = [imported[key] if key in imported else project_texture(key) for key in keys]
        except Exception as e:
            fail(f"material {mat_name}: {e}")
            continue
        build_material(mat_name, builder, *textures)

    if ERRORS:
        raise RuntimeError(f"[VDS] Crash FX import failed with {len(ERRORS)} error(s):\n" + "\n".join(ERRORS))
    unreal.log("[VDS] Crash sounds, flipbooks and materials imported.")


if __name__ == "__main__":
    main()
