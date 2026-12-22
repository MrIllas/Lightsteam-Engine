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
from _lib import rig
temp=Path(os.environ.get("EMBER_TEMP",os.environ['TEMP']))
def setup(clay=False,wire=False):
    S.render.engine='CYCLES'
    S.cycles.samples=4
    S.cycles.use_denoising=False
    S.cycles.max_bounces=0
    S.render.film_transparent=True
    S.render.image_settings.file_format='PNG'
    S.render.image_settings.color_mode='RGBA'
    S.render.use_persistent_data=True
    S.render.resolution_percentage=100
    S.render.dither_intensity=0
    cam=bpy.data.cameras.new("Portrait")
    S.camera=bpy.data.objects.new("Portrait",cam)
    S.collection.objects.link(S.camera)
    cam.type='ORTHO'
    for ob in list(S.objects):
        if ob.type!='MESH': continue
        mat=bpy.data.materials.new('Studio')
        mat.use_nodes=True
        nt=mat.node_tree
        def node(kind,*args,**props):
            n=nt.nodes.new('ShaderNode'+kind)
            for k,v in props.items(): setattr(n,k,v)
            for i,a in enumerate(args):
                if isinstance(a,bpy.types.NodeSocket): nt.links.new(a,n.inputs[i])
                elif a is not None: n.inputs[i].default_value=a
            return n
        def mathop(op,*a):
            return node('Math',*a,operation=op).outputs[0]
        geo=node('NewGeometry').outputs
        n=geo['Normal']
        def dot(a,b):
            return node('VectorMath',a,b,operation='DOT_PRODUCT').outputs['Value']
        def mix(a,b,f,mode='MIX'):
            return node('MixRGB',f,a,b,blend_type=mode).outputs[0]
        if clay:
            base=(.013,.011,.018,1) if ob.name.startswith("Eye") else (.65,.52,.45,1)
        else:
            base=node('TexImage',image=bpy.data.images['Ember_Diffuse.png']).outputs[0]
        key=dot(n,(-.48,-.56,.68))
        light=mathop('MULTIPLY_ADD',key,.205,.94)
        edge=mathop('POWER',mathop('SUBTRACT',1,dot(n,geo['Incoming'])),2.3)
        tone=mix((.91,.78,.85,1),(1.05,1.03,1,1),mathop('MULTIPLY_ADD',key,.5,.5))
        color=mix(base,tone,1,'MULTIPLY')
        color=mix(color,(1,.72,.36,1),mathop('MULTIPLY',edge,.28),'ADD')
        em=node('Emission',color,light)
        nt.links.new(em.outputs[0],nt.nodes.get('Material Output').inputs[0])
        ob.data.materials.clear()
        ob.data.materials.append(mat)
def render(path,angle,elev,size=360,scale=1.24,z=.505):
    a,e=radians(angle),radians(elev)
    c=S.camera
    c.data.ortho_scale=scale
    ray=Vector((sin(a)*cos(e),-cos(a)*cos(e),sin(e)))
    c.location=Vector((0,0,z))+ray*8
    c.rotation_euler=(pi/2-e,0,a)
    S.render.resolution_x=S.render.resolution_y=size
    S.render.filepath=str(path)
    bpy.ops.render.render(write_still=True)
def proof(clay=False):
    setup(clay)
    for i,(a,e) in enumerate([(0,0),(-20,2),(90,0),(180,0),(-90,0),(0,90)]):
        render(temp/f'p{i}.png',a,e,z=0 if e==90 else .505)
def review():
    setup()
    ad=bpy.data.objects['Ember'].animation_data
    for name in ['Idle','Walk','Jump_Start','Jump_Air','Jump_Land','Jump_Full']:
        ad.action=bpy.data.actions[name]
        n=int(ad.action.frame_range[1])-1
        for i in range(7):
            S.frame_set(54 if name=='Idle' and i==4 else round(1+n*i/6))
            render(temp/f'{name}{i}.png',-47 if name=='Walk' else -18,5,205,1.51,.59)
if __name__=='__main__' and 'review' in sys.argv: review()

import json
def film(mode):
    setup()
    model=bpy.data.objects['Ember']
    ad=model.animation_data
    output=temp/'EmberFrames'
    output.mkdir(exist_ok=True)
    records={}
    def shot(name,angle,elev,size=1280,scale=1.27,z=.502,lift=0):
        render(output/(name+'.png'),angle,elev,size,scale,z-lift)
        feet=[]
        for side in ['L','R']:
            ob=bpy.data.objects['Foot.'+side].evaluated_get(bpy.context.evaluated_depsgraph_get())
            sole=[v.co for v in ob.data.vertices[:17]]
            feet.append([*np.mean(np.asarray(sole),axis=0)[:2].tolist(),min(v.z for v in sole)])
        records[name]=[angle,elev,scale,z,lift,feet]
    if mode=='stills':
        S.cycles.samples=24
        model.data.pose_position='REST'
        for name,a,e in [('Front',0,0),('Side',90,0),('Back',180,0),('ThreeQuarter',-32,8),('Left',-90,0),('Top',0,90)]:
            shot(name,a,e,z=0 if name=='Top' else .502)
        wire=bpy.data.materials.new('Ink')
        wire.use_nodes=True
        nt=wire.node_tree
        em=nt.nodes.new('ShaderNodeEmission')
        em.inputs[0].default_value=(.025,.016,.045,1)
        nt.links.new(em.outputs[0],nt.nodes['Material Output'].inputs[0])
        for o in list(S.objects):
            if o.type!='MESH': continue
            o.data.materials.append(wire)
            m=o.modifiers.new('Edges','WIREFRAME')
            m.use_replace=False
            m.use_even_offset=False
            m.thickness=.0016 if not o.name.startswith('Eye') else .00088
            m.material_offset=1
            m.offset=1
        shot('Wireframe',-25,8)
    if mode=='movies':
        S.cycles.samples=8
        for seq,n,angle,scale,z in [('Idle',90,-16,1.31,.53),('Walk',30,-42,1.37,.54),('Jump',55,-22,1.97,.855),('Turntable',180,-25,1.3,.51)]:
            model.data.pose_position='REST' if seq=='Turntable' else 'POSE'
            ad.action=bpy.data.actions[{'Turntable':'Idle','Jump':'Jump_Full'}.get(seq,seq)]
            for i in range(n):
                S.frame_set(i+1)
                u=(i-8)/34
                lift=max(0,2.52*u*(1-u)) if seq=='Jump' else 0
                shot(seq+str(i),angle+2*i if seq=='Turntable' else angle,8,900,scale,z,lift)
    (output/(mode+'.json')).write_text(json.dumps(records))
if __name__=='__main__':
    for job in ['stills','movies']:
        if job in sys.argv: film(job)

