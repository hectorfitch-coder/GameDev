"""Builds M_VDS_Drawn: the edges of the marker, spray paint and chalk crash effects. Run in the Unreal editor:

UnrealEditor-Cmd.exe <uproject> -ExecutePythonScript="<path>/build_drawn_material.py" -unattended -nosplash -dx11 -AllowCommandletRendering

UVDSDrawnFX sends flat quads. Their corners give: UV0 the place in the shape, UV1 its DrawnShape and seed, UV2.x the
CrashStyle, UV3 the same place in cm, and the vertex colour its colour and strength. No textures are needed.
"""

import os
import sys

import unreal

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "look"))
from surface_nodes import OUTPUT, compile_material, custom, expr, link, number, output  # noqa: E402

FOLDER = "/Game/Materials"
NAME = "M_VDS_Drawn"
# How bright white paint is, whatever the camera's exposure. Just over 1, as the picture's tone curve dims white.
BRIGHTNESS = 1.35

# Kept the same as the preview that the shapes were drawn with: the distance inside the edge, then its softness.
SHAPE = """
struct FDrawn
{
    float Hash(float2 P) { return frac(sin(P.x * 127.1 + P.y * 311.7) * 43758.5453); }
    float Noise(float2 P)
    {
        float2 I = floor(P);
        float2 F = P - I;
        F = F * F * (3.0 - 2.0 * F);
        return lerp(lerp(Hash(I), Hash(I + float2(1, 0)), F.x), lerp(Hash(I + float2(0, 1)), Hash(I + float2(1, 1)), F.x), F.y);
    }
};
FDrawn D;
const float Pi = 3.14159265;
const int Kind = (int)round(Shape.x);
const int Style = (int)round(Look.x);
const float Seed = Shape.y * 37.0;
const float U = Place.x;
const float V = Place.y;
const float Wobble = D.Noise(float2(U * 3.5 + Seed, V * (Kind == 2 ? 7.0 : 3.5) + Seed * 1.7)) - 0.5;
float Inside;
if (Kind == 2) // a stroke
{
    Inside = min(1.0 - abs(U) + Wobble * 0.5, min(V, 1.0 - V) * 14.0 + Wobble);
}
else if (Kind == 1) // a star with straight edges
{
    const float Points = 11.0 + floor(Shape.y * 4.0);
    const float Turn = (atan2(V, U + (abs(U) < 1e-5 ? 1e-5 : 0.0)) / (2.0 * Pi) + 0.5) * Points;
    const float Tip = min(floor(Turn), Points - 1.0);
    const float HalfTurn = Pi / Points;
    const float Off = (1.0 - abs(Turn - Tip - 0.5) * 2.0) * HalfTurn;
    const float Outer = 0.72 + 0.26 * D.Hash(float2(Tip + 0.5, Seed));
    const float Inner = 0.5;
    const float Edge = Inner * Outer * sin(HalfTurn) / max(1e-4, Inner * sin(Off) + Outer * sin(HalfTurn - Off));
    Inside = (Edge - length(Place) + Wobble * 0.03) * 1.5;
}
else if (Kind == 3) // a flame
{
    const float Width = 0.95 * sqrt(max(0.0, 1.0 - V * V)) * (0.62 - 0.38 * V);
    Inside = Width - abs(U + 0.18 * sin(V * 3.0 + Seed)) + Wobble * 0.14;
}
else
{
    Inside = 0.94 - length(Place) + Wobble * 0.12;
}
const float Soft = Style == 2 ? (Kind == 2 ? 0.9 : 0.22) : 0.06;
// Never sharper than a pixel, so that edges don't crawl.
float Cover = saturate(Inside / max(Soft, fwidth(Inside)));

// Grain lies on the shape, in steps that grow with distance so that it never gets finer than the picture.
const float PixelCm = max(length(ddx(Size)), length(ddy(Size)));
const float2 Grain = Size / exp2(ceil(log2(max(0.8, PixelCm * 1.5)))) + Seed * 7.0;
if (Style == 2)
{
    Cover = Cover * Cover * (3.0 - 2.0 * Cover);
    Cover *= 0.72 + (D.Hash(floor(Grain)) < Cover * 1.3 ? 0.28 : 0.0);
}
else if (Style == 3)
{
    Cover *= D.Noise(Grain * 0.9) * 0.6 + D.Noise(Grain * 0.3) * 0.4 > 0.31 ? 1.0 : 0.12;
}
return Cover * Strength;
"""


def main():
    library = unreal.EditorAssetLibrary
    path = f"{FOLDER}/{NAME}"
    material = unreal.load_asset(path) if library.does_asset_exist(path) else None
    if material:
        unreal.MaterialEditingLibrary.delete_all_material_expressions(material)
    else:
        material = unreal.AssetToolsHelpers.get_asset_tools().create_asset(NAME, FOLDER, unreal.Material, unreal.MaterialFactoryNew())
    if not material:
        raise RuntimeError(f"[VDS] Could not make {path}")
    material.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    material.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    material.set_editor_property("two_sided", True)

    place, shape, look, size = (expr(material, "TextureCoordinate", -900, 200 + i * 120, coordinate_index=i) for i in range(4))
    paint = expr(material, "VertexColor", -900, -200)
    opacity = custom(material, "Drawn shape", OUTPUT.CMOT_FLOAT1, SHAPE,
                     {"Place": place, "Shape": shape, "Look": look, "Size": size, "Strength": (paint, "A")}, -400, 200)
    output(opacity, unreal.MaterialProperty.MP_OPACITY)

    # Paint keeps its colour at noon and at night alike.
    bright = expr(material, "Multiply", -600, -200)
    for source in ((paint, "RGB"), (paint, "")):
        try:
            link(source, bright, "A")
            break
        except RuntimeError:
            continue
    else:
        raise RuntimeError("[VDS] Could not read the vertex colour")
    link(number(material, BRIGHTNESS, -800, -60), bright, "B")
    steady = expr(material, "EyeAdaptationInverse", -400, -200)
    for pin in ("LightValue", "LightValueInput", "Light Value", ""):
        try:
            link(bright, steady, pin)
            break
        except RuntimeError:
            continue
    else:
        raise RuntimeError("[VDS] Could not link the exposure node")
    output(steady, unreal.MaterialProperty.MP_EMISSIVE_COLOR)

    compile_material(material)
    if not library.save_asset(path, only_if_is_dirty=False):
        raise RuntimeError(f"[VDS] Could not save {path}")
    unreal.log(f"[VDS] Saved {path}")


if __name__ == "__main__":
    main()
