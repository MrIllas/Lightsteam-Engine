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
from mathutils.bvhtree import BVHTree
from mathutils.kdtree import KDTree
import itertools, json
from collections import Counter
parts={ob.name:ob for ob in S.objects if ob.type=='MESH'}
rig=bpy.data.objects['Ember']
def validate():
    alluv=[]
    ratios=[]
    densities=[]
    area=[]
    for ob in parts.values():
        me=ob.data
        uv=np.array([v.uv[:] for v in me.uv_layers.active.data])
        for v in me.vertices:
            assert len(v.groups)<=2 and abs(sum(g.weight for g in v.groups)-1)<1e-5
        for t in me.loop_triangles:
            tri=uv[list(t.loops)]
            alluv.append(tri)
            a,b,c=np.array([me.vertices[k].co[:] for k in t.vertices])
            v=b-a
            w=c-a
            length=np.linalg.norm(v)
            plane=[[length,0],[v@w/length,np.linalg.norm(np.cross(v,w))/length]]
            sv=np.linalg.svd(np.linalg.solve(plane,(tri[1:]-tri[0])*512),compute_uv=False)
            ratios.append(sv[0]/sv[1])
            densities.append(np.sqrt(sv.prod()))
            area.append(t.area)
    u=np.array(alluv)
    A=u[:,1:]-u[:,:1]
    print('UV bounds, signed areas',u.min(),u.max(),np.linalg.det(A).min(),np.linalg.det(A).max())
    lo=u.min(axis=1)
    hi=u.max(axis=1)
    hits=0
    for i,tri in enumerate(u):
        cand=u[:i][((lo[:i]<hi[i])&(hi[:i]>lo[i])).all(axis=1)]
        if len(cand):
            axes=np.concatenate((np.broadcast_to(tri,cand.shape),cand),axis=1).reshape(-1,2,3,2)
            axes=(axes-np.roll(axes,1,axis=2)).reshape(-1,6,2)
            axes=axes[:,:,::-1]*[1,-1]
            axes/=np.linalg.norm(axes,axis=2)[:,:,None]
            a=axes@tri.T
            b=axes@cand.transpose(0,2,1)
            hits+=int(np.sum((np.minimum(a.max(2),b.max(2))-np.maximum(a.min(2),b.min(2))>1e-8).all(axis=1)))
    print('UV overlaps',hits)
    assert hits==0 and np.linalg.det(A).min()>0
    for metrics in [ratios,densities]:
        order=np.argsort(metrics)
        print('area weighted median, p95, max',np.interp([.5,.95,1],np.cumsum(np.array(area)[order])/sum(area),np.array(metrics)[order]))
    print('area above 2:1 stretch',np.average(np.array(ratios)>2,weights=area))
    print('atlas used',np.linalg.det(A).sum()*.5)
    for act in bpy.data.actions:
        rig.animation_data.action=act
        errors=Counter()
        clearance=100
        low=100
        poses=[]
        planted={}
        slip=0
        for frame in range(1,int(act.frame_range[1])+1):
            S.frame_set(frame)
            dg=bpy.context.evaluated_depsgraph_get()
            assert all(abs(n)<1e-6 for row in (rig.pose.bones['Root'].matrix_basis-Matrix.Identity(4)) for n in row)
            trees={}
            pose=[]
            for name,ob in parts.items():
                me=ob.evaluated_get(dg).data
                verts=[v.co.copy() for v in me.vertices]
                pose.extend(verts)
                tris=[t.vertices[:] for t in me.loop_triangles]
                b=BVHTree.FromPolygons(verts,tris,all_triangles=True)
                trees[name]=b
                if any(not set(tris[i]).intersection(tris[j]) for i,j in b.overlap(b)):
                    errors['fold '+name]+=1
                if name.startswith('Foot'):
                    bottom=min(v.z for v in verts)
                    low=min(low,bottom)
                    cycle,support,speed = (20,6,1.55) if act.name=='Run' else (30,15,.64)
                    if act.name in ('Walk','Run') and (frame-1+(cycle//2 if name=='Foot.R' else 0))%cycle<=support:
                        contact=np.array(verts[:17])+[0,-(frame-1)*speed/46,0]
                        if name in planted:
                            last,p=planted[name]
                            if last+1==frame: slip=max(slip,abs(contact-p).max())
                        planted[name]=(frame,contact)
                        if abs(bottom)>1e-5: errors['ground']+=1
                if name=='Cinder': spark=verts
            for a,b in itertools.combinations(trees,2):
                overlap=bool(trees[a].overlap(trees[b]))
                if overlap!=('Flame' in (a,b) and 'Cinder' not in (a,b)): errors[a+'/'+b]+=1
            clearance=min(clearance,min(trees['Flame'].find_nearest(v)[3] for v in spark))
            poses.append(np.array(pose))
        print(act.name,'floor',round(low,6),'spark',round(clearance,4),'errors',errors,'end delta',round(abs(poses[-1]-poses[0]).max(),7))
        if act.name in ('Walk','Run'): print('foot slip',slip)
        if act.use_cyclic: assert abs(poses[-1]-poses[0]).max()<1e-5
        assert not errors and low>=-1e-6 and slip<1e-6
validate()


def geometry_at(frame):
    bpy.context.scene.frame_set(frame)
    dg=bpy.context.evaluated_depsgraph_get()
    return {o.name:[o.matrix_world@v.co for v in o.evaluated_get(dg).data.vertices]
        for o in bpy.context.scene.objects if o.type=='MESH'}
def reimport():
    skeleton={b.name:b.parent.name if b.parent else '' for b in rig.data.bones}
    original={}
    for act in bpy.data.actions:
        rig.animation_data.action=act
        n=int(act.frame_range[1])
        original[act.name]=[geometry_at(i) for i in range(1,n+1)]
    for path in [D/'Ember.fbx',D/'Ember.glb',*sorted((D/'Animations').glob('*.fbx'))]:
        bpy.ops.wm.read_factory_settings(use_empty=True)
        scene=bpy.context.scene
        scene.render.fps=30
        if path.suffix=='.glb':
            bpy.ops.import_scene.gltf(filepath=str(path),bone_heuristic='BLENDER')
        else:
            bpy.ops.import_scene.fbx(filepath=str(path),use_image_search=False,anim_offset=0)
        model=next(o for o in scene.objects if o.type=='ARMATURE')
        bones={b.name:b.parent.name if b.parent else '' for b in model.data.bones}
        shapes={p.custom_shape for p in model.pose.bones}
        meshes=[o for o in scene.objects if o.type=='MESH' and o not in shapes]
        images={n.image for o in meshes for m in o.data.materials for n in m.node_tree.nodes if n.type=='TEX_IMAGE'}
        print(path.name,'bones',bones==skeleton,'fps',scene.render.fps,'texture',[(i.name,i.size[:],bool(i.packed_file)) for i in images],
            'clips',[(a.name,list(a.frame_range)) for a in bpy.data.actions])
        assert bones==skeleton and len(images)==1 and next(iter(images)).size[:]==(512,512)
        assert sum(len(o.data.loop_triangles) for o in meshes)==2872
        assert all(o.find_armature()==model and len(o.data.uv_layers)==1 for o in meshes)
        if model.animation_data:
            for track in model.animation_data.nla_tracks: track.mute=True
        expected=set(original) if path.stem=='Ember' else {path.stem}
        for act in bpy.data.actions:
            name=act.name.rsplit('|',1)[-1]
            if path.stem!='Ember' and name not in original: name=path.stem
            expected.remove(name)
            model.animation_data.action=act
            model.animation_data.action_slot=act.slots[0]
            start,end=map(round,act.frame_range)
            samples=original[name]
            assert end-start+1==len(samples)
            worst=0
            for i,src in enumerate(samples):
                dst=geometry_at(i+start)
                for obj,verts in src.items():
                    kd=KDTree(len(verts))
                    for j,v in enumerate(verts): kd.insert(v,j)
                    kd.balance()
                    worst=max(worst,max(kd.find(v)[2] for v in dst[obj]))
            print(name,'peak deviation mm',round(worst*1000,5))
            assert worst<.0001
        assert not expected
if 'imports' in sys.argv: reimport()
