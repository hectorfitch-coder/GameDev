"""Merge Hector's SUV into the four meshes Pileup Lab expects.

blender -b --python merge_suv.py -- <folder with SUV_LOD1.blend and SUV_LOD2.blend> <output folder>
Bodywork and wheels come from LOD1; the cabin comes from LOD2, because the game deforms every vertex on the CPU.
"""
import os
import sys

import bpy
from mathutils import Matrix

SRC, OUT = sys.argv[sys.argv.index('--') + 1:][:2]
CABIN = ('SM_Interior', 'SM_SteeringWheel')
os.makedirs(OUT, exist_ok=True)
bpy.ops.wm.open_mainfile(filepath=os.path.join(SRC, 'SUV_LOD1.blend'))
for n in CABIN:
    bpy.data.objects.remove(bpy.data.objects[n], do_unlink=True)
with bpy.data.libraries.load(os.path.join(SRC, 'SUV_LOD2.blend')) as (_, dst):
    dst.objects = list(CABIN)
for o in dst.objects:
    bpy.context.scene.collection.objects.link(o)
    o.name = o.name.split('.')[0]
bpy.context.view_layer.update()

parts = [o for o in bpy.data.objects if o.type == 'MESH' and o.name.startswith('SM_')]
groups = {'SM_VDS_SUV': [], 'SM_VDS_SUV_Glass': [], 'SM_VDS_SUV_WheelFL': [], 'SM_VDS_SUV_WheelRL': []}
for o in parts:
    n = o.name
    if n.startswith('SM_Wheel_'):
        if n[-2:] in ('FL', 'RL'):
            groups['SM_VDS_SUV_Wheel' + n[-2:]].append(o)
    elif n.startswith('SM_Glass'):
        groups['SM_VDS_SUV_Glass'].append(o)
    else:
        groups['SM_VDS_SUV'].append(o)

bpy.context.scene.unit_settings.scale_length = .01
done = []
for name, objs in groups.items():
    assert objs, name
    copies = []
    for o in objs:
        c = bpy.data.objects.new('tmp', o.data.copy())
        c.data.transform(Matrix.Scale(100, 4) @ o.matrix_world)
        for i, m in enumerate(c.data.materials):
            c.data.materials[i] = bpy.data.materials.get(m.name.split('.')[0]) or m
        bpy.context.scene.collection.objects.link(c)
        copies.append(c)
    bpy.ops.object.select_all(action='DESELECT')
    for c in copies:
        c.select_set(True)
    bpy.context.view_layer.objects.active = copies[0]
    if len(copies) > 1:
        bpy.ops.object.join()
    done.append((name, copies[0]))

for name, o in done:
    o.name = o.data.name = name
    used = {p.material_index for p in o.data.polygons}
    bpy.context.view_layer.objects.active = o
    bpy.ops.object.select_all(action='DESELECT')
    o.select_set(True)
    bpy.ops.object.material_slot_remove_unused()
    bpy.ops.export_scene.fbx(filepath=os.path.join(OUT, name + '.fbx'), use_selection=True, object_types={'MESH'}, global_scale=1.,
                             apply_unit_scale=True, apply_scale_options='FBX_SCALE_NONE', use_space_transform=True,
                             bake_space_transform=False, axis_forward='Y', axis_up='Z', mesh_smooth_type='FACE',
                             use_mesh_modifiers=False, use_tspace=False, bake_anim=False, path_mode='STRIP')
    lo = [min(v.co[k] for v in o.data.vertices) for k in range(3)]
    hi = [max(v.co[k] for v in o.data.vertices) for k in range(3)]
    tris = sum(len(p.vertices) - 2 for p in o.data.polygons)
    print('MERGED', name, 'tris', tris, 'slots', [m.name for m in o.data.materials], 'min', [round(v, 1) for v in lo], 'max', [round(v, 1) for v in hi])
