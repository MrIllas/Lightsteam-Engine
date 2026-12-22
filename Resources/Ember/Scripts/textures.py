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
from _lib import paint, shading
from mathutils.bvhtree import BVHTree
def unwrap(parts):
    for ob in parts:
        me=ob.data
        for e in me.edges:
            i,j=e.key
            if 'Eye' in ob.name:
                e.use_seam=33<=i and j<=48
            if ob.name=='Flame' and 481<=i and j<=512: e.use_seam=True
    bpy.ops.object.mode_set(mode='EDIT')
    bpy.ops.mesh.select_all(action='SELECT')
    bpy.ops.uv.unwrap(method='ANGLE_BASED',margin=.004)
    bpy.ops.uv.average_islands_scale()
    bpy.ops.uv.pack_islands(rotate=True,shape_method='CONVEX',margin_method='FRACTION',margin=.011)
    bpy.ops.object.mode_set(mode='OBJECT')

def occlusion(parts):
    verts,faces=[],[]
    for ob in parts:
        if 'Eye' in ob.name: continue
        me=ob.data
        faces.extend([[len(verts)+i for i in p.vertices] for p in me.polygons])
        verts.extend([v.co.copy() for v in me.vertices])
    bvh=BVHTree.FromPolygons(verts,faces)
    rays=[Vector((math.sqrt(i/80)*cos(i*2.4),math.sqrt(i/80)*sin(i*2.4),math.sqrt(1-i/80))) for i in range(80)]
    def bake(v):
        q=v.normal.to_track_quat('Z','Y')
        hits=[bvh.ray_cast(v.co+.001*v.normal,q@d,.14)[3] for d in rays]
        return sum(1-h/.14 for h in hits if h is not None)/len(rays)
    return bake

def ramp(x,a,b):
    f=np.clip((x-a)/(b-a),0,1)
    return f*f*(3-2*f)
def boundary(z,points):
    t=np.linspace(0,1,80)[:,None]
    path=np.concatenate([(1-t)**3*a+3*t*(1-t)**2*b+3*t*t*(1-t)*c+t**3*d
        for a,b,c,d in [np.array(points[i:i+4]) for i in range(0,len(points)-1,3)]])
    return np.interp(z,path[:,1],path[:,0])
def brush(name,samples,colors):
    orange,cream,ink=colors
    x,y,z,nx,ny,nz,ao,shade=samples.T
    if name.startswith('Eye'): return np.broadcast_to(ink,(len(z),3))
    def wash(rgb,w): return np.array(rgb,dtype='f')*w[:,None]
    def daub(a,b,w,h,k=0): return np.exp(-((x-a-k*(z-b))/w)**2-((z-b)/h)**2)
    color=orange+wash((17,23,9),ramp(z,19,44))+wash((-26,-44,-35),ramp(z,21,6))
    color+=wash((10,12,10),ramp(nx,.04,-1))
    if name=="Flame":
        # Broad ochre and apricot strokes following the two flanks and the hook.
        color+=wash((7,13,16),daub(-10,26,2,5,.36)*ramp(y,0,-6))
        color+=wash((5,17,13),daub(-3,41,2.1,3,.78))
        color+=wash((8,13,7),ramp(z,42,46))
        color+=wash((5,15,12),ramp(-nz,.4,1))
        color+=wash((9,17,15),np.exp(-((z-12-.32*abs(x)-1.9*np.sin(x*.31)) / 3.9)**2)*ramp(y,-8,8))
        left=boundary(z,[(0,10.95),(-6.5,10.95),(-11.82,14.4),(-11.82,19.5),
            (-11.82,24.8),(-7.3,25.9),(-3.9,27.5),(-1.36,28.7),(-1.45,30.65),(-.28,32.15)])
        right=boundary(z,[(0,10.95),(6.64,10.95),(11.8,14.22),(11.8,19.55),
            (11.8,24.1),(8.44,26.24),(5.32,27.7),(2.81,28.88),(2.68,31.76),(-.28,32.15)])
        dist=np.minimum(x-left,right-x)
        mask=ramp(dist,-.035,.035)*ramp(y,0,-2)*ramp(z,10.92,11.02)*ramp(z,32.17,32.11)
        color+=wash((-3,-14,-13),np.exp(-abs(dist)*1.75)*ramp(y,1,-1)*ramp(z,10,12)*ramp(z,33,32))
        face=cream+wash((-3,-19,-25),ramp(z,20,10))+wash((9,8,7),ramp(z,20,30))
        face+=wash((6,-8,-11),(daub(7.7,16.9,2.3,1.35)+daub(-7.7,16.9,2.3,1.35)))
        color+=wash(1,mask)*(face-color)
    elif name.startswith('Foot'):
        color=orange+wash((-35,-52,-42),ramp(z,2.5,0))+wash((14,17,10),ramp(y,-2,-7))
        color+=wash((-17,-34,-31),ramp(z,4.2,9))
    else:
        color=orange+wash((20,38,19),ramp(z,43,46.1))
    return color*(1-.18*ao-.31*(1-shade))[:,None]

def create(parts):
    unwrap(parts)
    ref=os.environ.get('EMBER_REFERENCE',r'C:\Users\Robert\Documents\_Agents\Lightsteam-Engine\Ember\Mascot\Ember.png')
    colors=[(236,164,119),(239,233,223),(28,27,30)]
    if Path(ref).exists():
        src=paint.oiio.ImageInput.open(ref)
        pixels=src.read_image(format=paint.oiio.UINT8)
        colors=[pixels[y*32+16,x*32+16,:3].tolist() for x,y in [(19,10),(21,26),(25,27)]]
        src.close()
    print('Sampled',colors)
    bake=occlusion(parts)
    N=2048
    atlas=np.zeros((N,N,3),dtype='f')
    done=np.zeros((N,N),bool)
    for ob in parts:
        me=ob.data
        table=np.array([(* (v.co*46),*v.normal,bake(v),shading.brightness(v.normal,v.co.z)) for v in me.vertices],dtype='f')
        uv=np.array([d.uv[:] for d in me.uv_layers.active.data])*N-.5
        samples=np.empty((N,N,8),dtype='f')
        valid=np.zeros_like(done)
        for t in me.loop_triangles:
            a,b,c=uv[list(t.loops)]
            x0,y0=np.ceil(np.minimum(np.minimum(a,b),c)).astype(int)
            x1,y1=np.floor(np.maximum(np.maximum(a,b),c)).astype(int)+1
            y,x=np.mgrid[y0:y1,x0:x1]
            m=np.linalg.inv(np.array([b-a,c-a]))
            u=(x-a[0])*m[0,0]+(y-a[1])*m[1,0]
            v=(x-a[0])*m[0,1]+(y-a[1])*m[1,1]
            inside=(u>=0)&(v>=0)&(u+v<=1)
            y,x,u,v=[p[inside] for p in (y,x,u,v)]
            valid[y,x]=True
            samples[y,x]=np.stack([1-u-v,u,v],axis=1)@table[list(t.vertices)]
        assert not (done&valid).any()
        for start in range(0,N,128):
            rows=slice(start,start+128)
            at=valid[rows]
            if at.any(): atlas[rows][at]=brush(ob.name,samples[rows][at],colors)
        done|=valid
    count=done.reshape(512,4,512,4).sum((1,3))
    art=atlas.reshape(512,4,512,4,3).sum((1,3))/np.maximum(1,count[:,:,None])
    filled=count>0
    print('Coverage',filled.mean())
    for i in range(10):
        old=filled.copy()
        for axis in (0,1):
            for d in (1,-1):
                mask=np.roll(old,d,axis)&~filled
                art[mask]=np.roll(art,d,axis)[mask]
                filled|=mask
    art[~filled]=colors[0]
    target=D/'Textures/Ember_Diffuse.png'
    paint.save_png(str(target),paint.quantize(art[::-1].clip(0,255).astype('f'),48))
    mat=bpy.data.materials.new('Ember | Apricot')
    mat.use_nodes=True
    mat.use_backface_culling=True
    tree=mat.node_tree
    bs=tree.nodes.get('Principled BSDF')
    bs.inputs['Roughness'].default_value=1
    bs.inputs['Specular IOR Level'].default_value=0
    tex=tree.nodes.new('ShaderNodeTexImage')
    tex.image=bpy.data.images.load(str(target))
    tex.location=(-600,300)
    tree.links.new(tex.outputs[0],bs.inputs['Base Color'])
    tree.nodes.active=tex
    for ob in parts: ob.data.materials.append(mat)

