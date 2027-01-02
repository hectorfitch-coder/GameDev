"""
import_crash_fx.py

UE 5.9 Editor Python: imports the crash sounds, the smoke and fire flipbooks and the
sheet of blood shapes, and builds the eleven materials that draw them. Imports the music tracks listed in
sources/music/MUSIC.json, if there are any. Touches no other asset and no config.

    UnrealEditor-Cmd <project>.uproject -run=pythonscript -script=<this file> -dx11 -AllowCommandletRendering

Materials cannot be compiled with -nullrhi. Each run also writes an AndroidFileServer section with a security token to
Config/DefaultEngine.ini: never commit it.

VDS_FX_WAVS, VDS_FX_TEXTURES and VDS_FX_MUSIC override the input folders (default: wavs,
sources and sources/music beside this script). Music, as a name in VDS_FX_ONLY, is the tracks.
MUSIC.json is {"tracks": [{"file": "a.ogg", "asset": "MUS_Drive_01", "title": ..., "artist": ...,
"licence": ..., "url": ..., "gain_db": -3.0}]}, with each file beside it. VDS_FX_ONLY takes sound banks, such as WindLoop,Groan,
interface sounds, such as UI_MenuMove,
Flipbooks for the four textures, their materials and M_VDS_CrashBits, and the name of a
single texture or material, such as M_VDS_SmokeFlameFlip: only what is named is imported
or built, because every import saves its assets again. A material whose texture is not
imported in the same run uses the one already in the project. The game's volume for a
light crash is set for the CrashLight recording as it is built now, so import it together
with the textures (VDS_FX_ONLY=Flipbooks,CrashLight) unless it has been already.
Any failure is logged and raised at the end.
"""

import json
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
    # Drawn by make_blood_sheet.py. Its grid must equal VDSBloodColumns and VDSBloodRows.
    "blood": ("T_VDS_BloodSheet", "blood_sheet", (4, 4)),
}
# Sheets that hold a thickness and no colour.
MASKS = ("T_VDS_BloodSheet",)

AUDIO_DEST = "/Game/Audio"
MUSIC_DEST = "/Game/Audio/Music"
TEX_DEST = "/Game/Textures"
MAT_DEST = "/Game/Materials"

# The names that VDSCrashFXSubsystem.cpp loads.
LOOP_BANKS = ("TyreScreech", "MetalScrape", "FireLoop", "EngineIdle", "EngineLow",
              "EngineHigh", "TruckIdle", "TruckHigh", "RoadNoise", "WindLoop", "SteamHiss", "HornStuck")
ONE_SHOT_BANKS = ("CrashLight", "CrashMedium", "CrashHeavy", "Crunch", "DebrisTail", "LowBoom",
                  "GlassBreak", "GlassTinkle", "PanelDrop", "WheelDrop", "TyreBlowout", "Explosion",
                  "ScenicHit", "Groan", "CrashRumble", "HotMetal", "BodyHit")
UI_CUES = ("CountdownTick", "BlastReady", "TargetHit", "ResultNone", "ResultBronze",
           "ResultSilver", "ResultGold", "ResultPlatinum", "MenuMove", "MenuSelect", "MenuBack",
           "ScoreTick", "MedalLand", "AimWon")

# The names that VDSMusicSubsystem.cpp loads: MUS_<list>_01 up to this many.
MUSIC_LISTS = {"Menu": 4, "Drive": 6, "Results": 2}
MUSIC_FIELDS = ("file", "asset", "title", "artist", "licence", "url", "gain_db")
MUSIC_QUALITY = 60

IMAGE_EXTS = (".tga", ".png", ".tif", ".tiff", ".exr")
# A flame's light is its sheet's brightness at this strength, tinted orange, with the sheet's colour deepened by the
# power: the hottest parts of the sheets are nearly white, which the low sun's exposure burns out.
FLAME_BRIGHTNESS = 0.8
FLAME_SATURATION = 1.5
FLAME_TINT = (1.0, 0.7, 0.35)
# A flame's rounded foot: how far up the quad the middle starts, how much higher the sides, and over what height it
# comes in.
FOOT_START = 0.02
FOOT_ROUNDNESS = 0.4
FOOT_SOFTNESS = 0.28
# An explosion comes in over this height above its ground.
EXPLOSION_GROUND_METRES = 1.0
# How much of its own colour a glinting fragment gives off, while its vertex alpha is under a half.
GLINT_GLOW = 0.9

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
        if bank not in LOOP_BANKS + ONE_SHOT_BANKS and bank not in {f"UI_{c}" for c in UI_CUES}:
            fail(f"VDS_FX_ONLY: no sound bank, interface sound, texture or material called {bank}")
    ensure_dir(AUDIO_DEST)
    for name, path in found.items():
        if only and name not in only and not (name.startswith("SFX_") and name[4:-3] in only):
            continue
        try:
            wave = import_file(path, AUDIO_DEST, name)
            set_prop(wave, ("looping",), name in loops)
            save(f"{AUDIO_DEST}/{name}")
        except Exception as e:
            fail(f"sound {name}: {e}")


# --- music --------------------------------------------------------------------

def import_music(folder):
    listing = os.path.join(folder, "MUSIC.json")
    if not os.path.isfile(listing):
        unreal.log(f"[VDS] No music imported: there is no {listing}")
        return
    try:
        with open(listing, encoding="utf-8") as f:
            tracks = json.load(f)["tracks"]
    except Exception as e:
        fail(f"{listing}: {e}")
        return
    if not tracks:
        unreal.log(f"[VDS] No music imported: {listing} lists none")
        return

    names = {f"MUS_{kind}_{i:02d}" for kind, count in MUSIC_LISTS.items() for i in range(1, count + 1)}
    ensure_dir(MUSIC_DEST)
    for track in tracks:
        try:
            missing = [field for field in MUSIC_FIELDS if track.get(field) in (None, "")]
            if missing:
                raise RuntimeError(f"{track} lacks {', '.join(missing)}")
            name = track["asset"]
            if name not in names:
                raise RuntimeError(f"the game loads no track called {name}")
            path = os.path.join(folder, track["file"])
            if not os.path.isfile(path):
                unreal.log_warning(f"[VDS] Skipped {name}: there is no {path}")
                continue
            # Interchange names an asset after its file, so import a renamed copy.
            with tempfile.TemporaryDirectory() as work:
                renamed = os.path.join(work, name + os.path.splitext(path)[1].lower())
                shutil.copyfile(path, renamed)
                wave = import_file(renamed, MUSIC_DEST, name)
            set_prop(wave, ("looping",), True)
            # Streamed: only the part about to be heard is in memory.
            set_prop(wave, ("loading_behavior",), unreal.SoundWaveLoadingBehavior.LOAD_ON_DEMAND)
            set_prop(wave, ("compression_quality",), MUSIC_QUALITY)
            set_prop(wave, ("volume",), 10.0 ** (float(track["gain_db"]) / 20.0))
            save(f"{MUSIC_DEST}/{name}")
        except Exception as e:
            fail(f"music {track.get('asset') if isinstance(track, dict) else track}: {e}")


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
        # The blood sheet is drawn here, to the C++ grid.
        if source != FLIPBOOKS["blood"][1]:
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
    mask = asset_name in MASKS
    set_prop(texture, ("srgb",), not mask)
    if mask:
        set_prop(texture, ("compression_settings",), unreal.TextureCompressionSettings.TC_MASKS)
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
# DecalColor's, whose spelling is not certain.
DECAL_ALPHA = ("A", "Alpha", "a")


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


def smooth(mat, value, x, y):
    """Smoothstep from 0 to 1 of a value."""
    t = node(mat, unreal.MaterialExpressionClamp, x, y, min_default=0.0, max_default=1.0)
    link(value, OUT, t, ("", "Input"))
    slope = binary(mat, unreal.MaterialExpressionSubtract, constant(mat, 3.0, x, y + 80),
                   multiply(mat, t, constant(mat, 2.0, x, y + 140), x + 80, y + 110), x + 160, y + 80)
    return multiply(mat, multiply(mat, t, t, x + 160, y), slope, x + 240, y)


def flame_look(mat, texture, rounded_foot):
    """A flame's own orange light, and its opacity before the depth fade."""
    colour, alpha = flipbook(mat, texture)
    red, green, blue = (channel(mat, colour, name, -450, -550 + i * 80) for i, name in enumerate("rgb"))
    hottest = binary(mat, unreal.MaterialExpressionMax,
                     binary(mat, unreal.MaterialExpressionMax, red, green, -320, -550), blue, -220, -500)
    floored = binary(mat, unreal.MaterialExpressionMax, hottest, constant(mat, 0.0001, -220, -420), -150, -460)
    # The colour with its strongest channel at 1, deepened, then at the strength of that channel again.
    hue = binary(mat, unreal.MaterialExpressionDivide, colour, floored, -80, -460)
    deep = node(mat, unreal.MaterialExpressionPower, 0, -460, const_exponent=FLAME_SATURATION)
    link(hue, OUT, deep, ("Base",))
    tint = node(mat, unreal.MaterialExpressionConstant3Vector, -80, -320,
                constant=unreal.LinearColor(*FLAME_TINT, 1.0))
    strength = multiply(mat, hottest, constant(mat, FLAME_BRIGHTNESS, -220, -340), -120, -380)
    emissive = multiply(mat, multiply(mat, deep, tint, 80, -400), strength, 160, -300)
    # The particle comes and goes by vertex alpha. The vertex colour is not used.
    vc = node(mat, unreal.MaterialExpressionVertexColor, -600, -350)
    opacity = multiply(mat, alpha, vc, -350, 100, b_out=ALPHA)
    if rounded_foot:
        # The sheet's flames end in a flat foot: fade it in from low in the middle (UV2.y is the height in the
        # quad) and higher at the sides (UV3.y is across, -1 to 1).
        height = channel(mat, uv(mat, 2, -900, 600), "g", -750, 600)
        across = channel(mat, uv(mat, 3, -900, 720), "g", -750, 720)
        bulge = multiply(mat, multiply(mat, across, across, -600, 720), constant(mat, FOOT_ROUNDNESS, -600, 800),
                         -480, 720)
        raised = binary(mat, unreal.MaterialExpressionSubtract, height, constant(mat, FOOT_START, -600, 660),
                        -480, 600)
        above = binary(mat, unreal.MaterialExpressionSubtract, raised, bulge, -360, 640)
        rise = binary(mat, unreal.MaterialExpressionDivide, above, constant(mat, FOOT_SOFTNESS, -360, 740), -260, 640)
        opacity = multiply(mat, opacity, smooth(mat, rise, -160, 600), 150, 200)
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


def unlit_flames(mat):
    """Fire and explosions: their own light, covering what is behind them."""
    setup(mat, unreal.MaterialShadingModel.MSM_UNLIT, unreal.BlendMode.BLEND_TRANSLUCENT)


def build_flame_flip(mat, texture):
    unlit_flames(mat)
    emissive, opacity = flame_look(mat, texture, True)
    output(emissive, OUT, unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    faded_opacity(mat, opacity)


def build_explosion_flip(mat, texture):
    unlit_flames(mat)
    emissive, opacity = flame_look(mat, texture, False)  # its sheet has no flat foot
    output(emissive, OUT, unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    # The depth fade runs along the view, so a low camera still sees a line where the ground cuts the billboard.
    # UV2.y is each corner's height above that ground in metres: fade over the lowest of it as well.
    metres = channel(mat, uv(mat, 2, -900, 600), "g", -750, 600)
    share = binary(mat, unreal.MaterialExpressionDivide, metres, constant(mat, EXPLOSION_GROUND_METRES, -750, 680),
                   -600, 600)
    # Wide and soft against walls and cars too.
    faded_opacity(mat, multiply(mat, opacity, smooth(mat, share, -460, 600), -160, 200), 150.0)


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
    emissive, flame_opacity = flame_look(mat, flame_texture, True)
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
    # catches whatever light there is. Below a half it also gives off a little of its own colour, as it tumbles;
    # a settled one sits at a half and gives off none, or it would glow on a dark road. Vertex alpha 1 is the
    # ordinary matt fragment.
    twice = multiply(mat, vc, constant(mat, 2.0, -420, -220), -340, -260, a_out=ALPHA)
    under = binary(mat, unreal.MaterialExpressionSubtract, constant(mat, 1.0, -340, -320), twice, -260, -280)
    lowered = node(mat, unreal.MaterialExpressionClamp, -200, -280, min_default=0.0, max_default=1.0)
    link(under, OUT, lowered, ("", "Input"))
    lit = multiply(mat, vc, lowered, -180, -260, a_out=RGB)
    output(multiply(mat, lit, constant(mat, GLINT_GLOW, -180, -160), -60, -220), OUT,
           unreal.MaterialProperty.MP_EMISSIVE_COLOR)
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


def inside_quad(mat):
    """1 at the middle of the quad (UV0), 0 at the middle of each side: the square of the distance needs no root."""
    coords = uv(mat, 0, -1400, 100)
    squares = []
    for i, name in enumerate("rg"):
        off = binary(mat, unreal.MaterialExpressionSubtract, channel(mat, coords, name, -1200, 60 + i * 200),
                     constant(mat, 0.5, -1200, 140 + i * 200), -1050, 60 + i * 200)
        squares.append(multiply(mat, off, off, -900, 60 + i * 200))
    distance = binary(mat, unreal.MaterialExpressionAdd, squares[0], squares[1], -780, 160)
    return binary(mat, unreal.MaterialExpressionSubtract, constant(mat, 1.0, -780, 260),
                  multiply(mat, distance, constant(mat, 4.0, -780, 320), -660, 160), -540, 160)


def sheet_cell(mat, smoke_texture):
    """One sample of the smoke sheet at UV1."""
    sample = node(mat, unreal.MaterialExpressionTextureSample, -900, 500,
                  texture=smoke_texture, sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_COLOR)
    link(uv(mat, 1, -1150, 500), OUT, sample, ("UVs", "Coordinates"))
    return sample


def build_scorch(mat, smoke_texture):
    """A scorch mark: as matt as a skid mark and nearer black, round and ragged. Opacity is vertex alpha, a soft
    circle over the quad (UV0) and the shape of one cell of the smoke sheet (UV1, which the C++ picks)."""
    setup(mat, unreal.MaterialShadingModel.MSM_DEFAULT_LIT, unreal.BlendMode.BLEND_TRANSLUCENT)
    colour = node(mat, unreal.MaterialExpressionConstant3Vector, -400, -300,
                  constant=unreal.LinearColor(0.008, 0.007, 0.006, 1.0))
    output(colour, OUT, unreal.MaterialProperty.MP_BASE_COLOR)
    output(constant(mat, 0.95, -400, -180), OUT, unreal.MaterialProperty.MP_ROUGHNESS)
    output(constant(mat, 0.1, -400, -120), OUT, unreal.MaterialProperty.MP_SPECULAR)

    share = binary(mat, unreal.MaterialExpressionDivide, inside_quad(mat), constant(mat, 0.6, -540, 260), -420, 160)
    rounded = smooth(mat, share, -300, 160)
    sample = sheet_cell(mat, smoke_texture)
    firmed = binary(mat, unreal.MaterialExpressionAdd,
                    multiply(mat, sample, constant(mat, 1.4, -750, 620), -620, 500, a_out=ALPHA),
                    constant(mat, 0.3, -620, 620), -500, 500)
    ragged = node(mat, unreal.MaterialExpressionClamp, -380, 500, min_default=0.0, max_default=1.0)
    link(firmed, OUT, ragged, ("", "Input"))

    vc = node(mat, unreal.MaterialExpressionVertexColor, -300, -20)
    strength = multiply(mat, vc, rounded, 100, 100, a_out=ALPHA)
    output(multiply(mat, strength, ragged, 220, 200), OUT, unreal.MaterialProperty.MP_OPACITY)


def build_wet_patch(mat, smoke_texture):
    """Oil or coolant on the road: smooth enough to reflect sky and lamps, its colour and strength from the vertex
    colour, with a crisp ragged outline. The sheet's thin parts eat into a circle over the quad (UV0); its cell is
    in UV1, which the C++ picks."""
    setup(mat, unreal.MaterialShadingModel.MSM_DEFAULT_LIT, unreal.BlendMode.BLEND_TRANSLUCENT)
    # The one translucent lighting mode with reflections.
    set_prop(mat, ("translucency_lighting_mode",),
             unreal.TranslucencyLightingMode.TLM_SURFACE_PER_PIXEL_LIGHTING)
    vc = node(mat, unreal.MaterialExpressionVertexColor, -400, -300)
    output(vc, RGB, unreal.MaterialProperty.MP_BASE_COLOR)
    output(constant(mat, 0.08, -400, -180), OUT, unreal.MaterialProperty.MP_ROUGHNESS)
    output(constant(mat, 0.5, -400, -120), OUT, unreal.MaterialProperty.MP_SPECULAR)
    output(constant(mat, 0.0, -400, -60), OUT, unreal.MaterialProperty.MP_METALLIC)

    sample = sheet_cell(mat, smoke_texture)
    thin = node(mat, unreal.MaterialExpressionOneMinus, -750, 500)
    link(sample, ALPHA, thin, ("", "Input"))
    eaten = binary(mat, unreal.MaterialExpressionSubtract, inside_quad(mat),
                   multiply(mat, thin, constant(mat, 0.6, -750, 620), -620, 500), -420, 300)
    share = binary(mat, unreal.MaterialExpressionDivide, eaten, constant(mat, 0.35, -420, 400), -300, 300)
    output(multiply(mat, vc, smooth(mat, share, -180, 300), 180, 100, a_out=ALPHA), OUT,
           unreal.MaterialProperty.MP_OPACITY)


# Blood where it is thin and where it is thick.
# The Physically Based database (https://physicallybased.info) gives blood the colour (0.644, 0.003, 0.005), for light
# that goes through a thin layer, and a refractive index of 1.35. Here it lies on a grey road that returns about a
# third of the light; the thick colour is for three times the layer.
BLOOD_THIN = (0.215, 0.001, 0.0017)
BLOOD_THICK = (0.09, 0.0005, 0.0005)
BLOOD_SPECULAR = 0.28  # that index: ((1.35 - 1) / (1.35 + 1)) ** 2 / 0.08
# On the road it is seen at a shallow angle, where it would mirror a dusk sky and look purple. Unreal takes the mirroring
# at such angles down with a specular below 0.25.
BLOOD_MARK_SPECULAR = 0.1
# A decal is stretched into bars over what turns away from it. Between these cosines it fades out: gone at 70 degrees,
# whole at 50.
STAIN_GONE = 0.34
STAIN_WHOLE = 0.64


def blood_look(mat, texture, coords, strength, strength_out):
    """Colour and opacity from the thickness in the blood sheet at these UVs."""
    sample = node(mat, unreal.MaterialExpressionTextureSample, -900, 0,
                  texture=texture, sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_MASKS)
    link(coords, OUT, sample, ("UVs", "Coordinates"))
    thick = channel(mat, sample, "r", -720, 0)
    colours = [node(mat, unreal.MaterialExpressionConstant3Vector, -600, -300 + i * 100,
                    constant=unreal.LinearColor(*colour, 1.0)) for i, colour in enumerate((BLOOD_THIN, BLOOD_THICK))]
    colour = node(mat, unreal.MaterialExpressionLinearInterpolate, -420, -260)
    link(colours[0], OUT, colour, ("A",))
    link(colours[1], OUT, colour, ("B",))
    link(thick, OUT, colour, ("Alpha",))
    output(colour, OUT, unreal.MaterialProperty.MP_BASE_COLOR)
    share = binary(mat, unreal.MaterialExpressionDivide,
                   binary(mat, unreal.MaterialExpressionSubtract, thick, constant(mat, 0.08, -600, 100), -540, 40),
                   constant(mat, 0.42, -540, 140), -420, 40)
    faded = multiply(mat, smooth(mat, share, -320, 40), strength, 60, 60, b_out=strength_out)
    output(multiply(mat, faded, constant(mat, 0.95, 60, 180), 180, 100), OUT, unreal.MaterialProperty.MP_OPACITY)


def facing_decal(mat):
    """1 where the surface faces the decal, 0 where the decal would be stretched over it. The surface's direction
    comes from how its position changes between pixels, because a decal cannot read the normal underneath."""
    where = node(mat, unreal.MaterialExpressionWorldPosition, -1700, 500,
                 world_position_shader_offset=unreal.WorldPositionIncludedOffsets.WPT_CAMERA_RELATIVE)
    steps = [node(mat, kind, -1550, 460 + i * 80)
             for i, kind in enumerate((unreal.MaterialExpressionDDX, unreal.MaterialExpressionDDY))]
    for step in steps:
        link(where, ("", "XYZ"), step, ("", "Value"))
    across = binary(mat, unreal.MaterialExpressionCrossProduct, steps[0], steps[1], -1400, 500)
    normal = node(mat, unreal.MaterialExpressionNormalize, -1250, 500)
    link(across, OUT, normal, ("", "VectorInput"))
    # For a decal this is the way it is thrown.
    thrown = node(mat, unreal.MaterialExpressionObjectOrientation, -1250, 600)
    cosine = node(mat, unreal.MaterialExpressionAbs, -950, 540)
    link(binary(mat, unreal.MaterialExpressionDotProduct, normal, thrown, -1100, 540), OUT, cosine, ("", "Input"))
    share = binary(mat, unreal.MaterialExpressionDivide,
                   binary(mat, unreal.MaterialExpressionSubtract, cosine, constant(mat, STAIN_GONE, -950, 640), -800, 540),
                   constant(mat, STAIN_WHOLE - STAIN_GONE, -800, 640), -680, 540)
    return smooth(mat, share, -560, 540)


def build_blood_mark(mat, sheet):
    """Blood on the road: wet, its shape from the cell of the blood sheet that the C++ puts in UV0, its strength
    from vertex alpha."""
    setup(mat, unreal.MaterialShadingModel.MSM_DEFAULT_LIT, unreal.BlendMode.BLEND_TRANSLUCENT)
    set_prop(mat, ("translucency_lighting_mode",),
             unreal.TranslucencyLightingMode.TLM_SURFACE_PER_PIXEL_LIGHTING)
    # Smoother than this, it mirrors so much blue sky that it looks purple.
    output(constant(mat, 0.3, -400, -180), OUT, unreal.MaterialProperty.MP_ROUGHNESS)
    output(constant(mat, BLOOD_MARK_SPECULAR, -400, -120), OUT, unreal.MaterialProperty.MP_SPECULAR)
    vc = node(mat, unreal.MaterialExpressionVertexColor, -300, 200)
    blood_look(mat, sheet, uv(mat, 0, -1100, 0), vc, ALPHA)


def build_blood_stain(mat, sheet):
    """Blood on cars, walls and clothing: a deferred decal. The C++ picks the cell through the decal's colour,
    R its column / 4 and G its row / 4, and A is its strength."""
    # The blend first: an opaque decal does not compile.
    set_prop(mat, ("blend_mode",), unreal.BlendMode.BLEND_TRANSLUCENT)
    set_prop(mat, ("material_domain",), unreal.MaterialDomain.MD_DEFERRED_DECAL)
    output(constant(mat, 0.3, -400, -180), OUT, unreal.MaterialProperty.MP_ROUGHNESS)
    output(constant(mat, BLOOD_SPECULAR, -400, -120), OUT, unreal.MaterialProperty.MP_SPECULAR)
    picked = node(mat, unreal.MaterialExpressionDecalColor, -1300, 200)
    corner = node(mat, unreal.MaterialExpressionComponentMask, -1150, 200, r=True, g=True, b=False, a=False)
    link(picked, OUT, corner, ("", "Input"))
    strength = multiply(mat, facing_decal(mat), picked, -200, 300, b_out=DECAL_ALPHA)
    within = multiply(mat, uv(mat, 0, -1300, 0), constant(mat, 0.25, -1300, 80), -1150, 0)
    coords = binary(mat, unreal.MaterialExpressionAdd, within, corner, -1040, 100)
    blood_look(mat, sheet, coords, strength, OUT)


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
    "M_VDS_Scorch": (build_scorch, ("smoke",)),
    "M_VDS_WetPatch": (build_wet_patch, ("smoke",)),
    "M_VDS_SparkStreak": (build_spark_streak, ()),
    "M_VDS_BloodMark": (build_blood_mark, ("blood",)),
    "M_VDS_BloodStain": (build_blood_stain, ("blood",)),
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

    assets = {"Flipbooks", "Music", *MATERIALS, *(flipbook_asset[0] for flipbook_asset in FLIPBOOKS.values())}
    banks = tuple(name for name in only if name not in assets)
    if banks or not only:
        import_sounds(wavs, banks)
    if not only or "Music" in only:
        import_music(os.environ.get("VDS_FX_MUSIC") or os.path.join(SCRIPT_DIR, "sources", "music"))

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
