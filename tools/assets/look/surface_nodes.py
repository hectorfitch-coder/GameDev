"""Material pieces shared by the scripts that build Pileup Lab's surfaces. Every link is checked."""

import unreal

MAT_LIB = unreal.MaterialEditingLibrary
SAMPLER = unreal.MaterialSamplerType
OUTPUT = unreal.CustomMaterialOutputType


def compile_material(mat):
    """Stops on a shader error, so a broken material is never saved. Checks only the graphics mode the editor runs in."""
    errors = MAT_LIB.recompile_material(mat)
    if errors:
        raise RuntimeError(f"[VDS] {mat.get_name()} did not compile: " + "; ".join(str(e) for e in errors))


def expr(mat, name, x=0, y=0, **props):
    node = MAT_LIB.create_material_expression(mat, getattr(unreal, "MaterialExpression" + name), x, y)
    for key, value in props.items():
        node.set_editor_property(key, value)
    return node


def link(source, target, pin):
    """source is a node, or a (node, output name) pair."""
    node, out = source if isinstance(source, tuple) else (source, "")
    if not MAT_LIB.connect_material_expressions(node, out, target, pin):
        raise RuntimeError(f"[VDS] Could not link {node.get_name()}.{out} to {target.get_name()}.{pin}")


def output(source, prop):
    node, out = source if isinstance(source, tuple) else (source, "")
    if not MAT_LIB.connect_material_property(node, out, prop):
        raise RuntimeError(f"[VDS] Could not link {node.get_name()}.{out} to {prop}")


def custom(mat, description, kind, code, inputs, x=0, y=0):
    """Shader code with named inputs."""
    pins = []
    for name in inputs:
        pin = unreal.CustomInput()
        pin.set_editor_property("input_name", name)
        pins.append(pin)
    node = expr(mat, "Custom", x, y, description=description, output_type=kind, inputs=pins, code=code)
    for name, source in inputs.items():
        link(source, node, name)
    return node


def by_quality(mat, full, medium, low, x=0, y=0):
    """Chooses by the game's Effects setting: low at Low, medium at Medium, full above. What isn't chosen costs nothing."""
    node = expr(mat, "QualitySwitch", x, y)
    for pin, source in (("Default", full), ("Medium", medium), ("Low", low)):
        link(source, node, pin)
    return node


def number(mat, value, x=0, y=0):
    return expr(mat, "Constant", x, y, r=value)


def world_noise(mat, size_cm, x=0, y=0, stretch=(1.0, 1.0, 1.0), local=False):
    """Procedural noise from -1 to 1, with lumps of about size_cm. local keeps it still on things that move.

    Coarser at Medium effects and none at Low.
    """
    place = expr(mat, "LocalPosition" if local else "WorldPosition", x - 500, y)
    if stretch != (1.0, 1.0, 1.0):
        scale = expr(mat, "Constant3Vector", x - 500, y + 100, constant=unreal.LinearColor(*stretch, 1.0))
        scaled = expr(mat, "Multiply", x - 250, y)
        link(place, scaled, "A")
        link(scale, scaled, "B")
        place = scaled
    noises = []
    for levels in (2, 1):
        node = expr(mat, "Noise", x, y + 60 * levels, noise_function=unreal.NoiseFunction.NOISEFUNCTION_GRADIENT_TEX3D,
                    scale=1.0 / size_cm, levels=levels, turbulence=False, output_min=-1.0, output_max=1.0)
        link(place, node, "")  # its first input, Position, whose name follows the node's own settings
        noises.append(node)
    return by_quality(mat, *noises, number(mat, 0.0, x, y + 200), x + 200, y)


def texture(mat, tex, sampler, uv, x=0, y=0):
    node = expr(mat, "TextureSample", x, y, texture=tex, sampler_type=sampler)
    if uv is not None:
        link(uv, node, "UVs")
    return node
