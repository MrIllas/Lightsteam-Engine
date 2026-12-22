import sys, os, math
from pathlib import Path
sys.dont_write_bytecode=True
sys.path.insert(0,str(Path(__file__).parent))
from _lib import boot
HERE, REPO=boot.init(__file__)
D=Path(HERE).parent
import bpy, numpy as np
from mathutils import Vector, Matrix
from math import sin, cos, pi, radians
S=bpy.context.scene
rig=bpy.data.objects['Ember']
def fbx(path,all_actions):
    opts=dict(filepath=str(path),object_types={'ARMATURE','MESH'},add_leaf_bones=False,
        use_mesh_modifiers=False,use_triangles=True,mesh_smooth_type='OFF',
        axis_forward='-Z',axis_up='Y',apply_scale_options='FBX_SCALE_UNITS',
        path_mode='RELATIVE',bake_anim=True,bake_anim_use_all_actions=all_actions,
        bake_anim_use_nla_strips=False,bake_anim_simplify_factor=0,bake_anim_step=1)
    assert 'FINISHED' in bpy.ops.export_scene.fbx(**opts)
assert 'FINISHED' in bpy.ops.export_scene.gltf(filepath=str(D/'Ember.glb'),
    export_format='GLB',export_animations=True,export_animation_mode='ACTIONS',
    export_frame_range=False,export_anim_slide_to_zero=True,export_force_sampling=True,
    export_optimize_animation_size=False,export_skins=True,export_yup=True)
fbx(D/'Ember.fbx',True)
for act in bpy.data.actions:
    S.name=act.name
    rig.animation_data.action=act
    S.frame_end=int(act.frame_range[1])
    S.frame_set(1)
    fbx(D/'Animations'/(act.name+'.fbx'),False)
