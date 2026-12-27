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
from _lib import geometry
from mathutils.bvhtree import BVHTree
assert bpy.app.background
geometry.reset_scene()
S.render.fps=30
S.unit_settings.system='METRIC'
S.view_settings.view_transform='Standard'
bpy.context.preferences.filepaths.save_version=0
C=geometry.coll("Ember")
parts=[]
def sp(x,n):
    return math.copysign(abs(x)**n,x)
def shell(name,steps,rings,start,end,shape,seam=0):
    v=[start]
    for row in rings:
        v.extend(shape(row,2*pi*i/steps) for i in range(steps))
    v.append(end)
    faces=[]
    cuts=set()
    for i in range(steps):
        a,b=i+1,(i+1)%steps+1
        faces.append([0,b,a])
        if i% (steps//2)==seam:
            cuts.add((0,a))
        for j in range(len(rings)-1):
            faces.append([a,b,b+steps,a+steps])
            if i%(steps//2)==seam:
                cuts.add((a,a+steps))
            a+=steps
            b+=steps
        faces.append([a,b,len(v)-1])
        if i%(steps//2)==seam:
            cuts.add((a,len(v)-1))
    me=bpy.data.meshes.new(name)
    me.from_pydata(np.array(v)/46,[],faces)
    me.update()
    for p in me.polygons: p.use_smooth=True
    for e in me.edges:
        e.use_seam=e.key in cuts
    ob=bpy.data.objects.new(name,me)
    C.objects.link(ob)
    parts.append(ob)
    return ob
# Opposing contour rails follow the curl up and over its apex.
def volume(row,t):
    l,z,r,h,d,y=row
    return ((l+r+(r-l)*cos(t))/2,y+d*sin(t),(z+h+(h-z)*cos(t))/2)
body=shell("Flame",32,[
(-4,7,4,7,3.8,0),(-7,7.45,7,7.45,6.6,0),
(-9.8,8.35,9.8,8.35,9,0),(-12,9.65,12,9.65,11,0),
(-13.95,11.4,13.95,11.4,12.7,0),(-15.35,13.7,15.35,13.7,13.85,0),
(-16.15,16.2,16.15,16.2,14.55,0),(-16.55,18.7,16.55,18.7,14.85,0),
(-16.52,21,16.52,21,14.85,0),(-16.05,23.35,16.05,23.35,14.42,0),
(-15.25,25.45,15.15,25.45,13.65,.05),(-14.15,27.35,13.85,27.35,12.55,.18),
(-12.7,29.3,12.1,29.3,11.2,.36),(-10.95,31.25,9.8,31.25,9.5,.65),
(-9.45,33.15,7.45,33.15,7.95,1),(-8.8,35,5.7,34.8,6.95,1.4),
(-8.75,37.05,4.76,36.1,6.15,1.8),(-8.15,39.4,4.58,37.27,5.6,2.2),
(-6.9,41.45,4.9,38.52,5.02,2.55),(-4.75,43.15,5.75,39.72,4.41,2.85),
(-1.9,44.55,6.95,40.65,3.72,3.05),(1.45,45.55,8.45,41.29,3,3.15),
(4.85,46,9.65,41.51,2.34,3.15),(7.7,45.92,10.56,41.35,1.84,3.05),
(9.9,45.32,11.28,41.08,1.36,2.85),(11.65,44.23,11.89,40.69,1.04,2.65),
(12.75,42.57,12.49,40.19,.67,2.45)
],(0,0,6.85),(13.08,2.18,39.44),volume)
spark=shell("Cinder",12,[
(15.7,43.25,17.35,43.25,.78,2.5),(15.37,43.86,17.97,43.86,1.18,2.5),
(15.45,44.64,18.29,44.64,1.29,2.55),(15.98,45.36,18.33,45.36,1.04,2.67),
(16.85,45.95,18.15,45.95,.58,2.8)
],(16.45,2.5,43),(18.1,2.86,46.47),volume)
tree=BVHTree.FromPolygons([v.co*46 for v in body.data.vertices],[p.vertices[:] for p in body.data.polygons])
for side,sign in [('L',1),('R',-1)]:
    def foot(row,t):
        z,w,d,y,k=row
        dx=w*sp(cos(t),.84)*(1-.13*sin(t))
        dy=d*sp(sin(t),.87)
        return (sign*(8+k-.16*dy)+dx,y+dy+.16*dx*sign,z)
    f=shell("Foot."+side,16,[
        (0,2.55,3.74,-1.47,.35),(.24,3.34,4.63,-1.56,.36),
        (.84,3.8,5.12,-1.68,.37),(1.74,3.94,5.22,-1.7,.39),
        (2.76,3.81,4.98,-1.65,.36),(3.68,3.42,4.34,-1.34,.31),
        (4.42,3,3.46,-.84,.23),(5.32,2.64,2.81,-.26,.1),
        (6.6,2.43,2.37,0,0),(8.2,2.51,2.4,0,-.17),(9.42,2.19,2.05,0,-.4)
    ],(sign*8.35,-1.47,0),(sign*7.6,0,10),foot,4)
    for e in f.data.edges:
        if min(e.vertices)>0 and max(e.vertices)<=16: e.use_edge_sharp=True
    def eye(row,t):
        r,offset=row
        x=sign*3.67+r*1.56*sp(cos(t),.60)
        z=20+r*3.02*sp(sin(t),.60)
        y=tree.ray_cast(Vector((x,-23,z)),Vector((0,1,0)))[0].y
        return (x,y-offset,z)
    shell("Eye."+side,16,[(.72,-.74),(.94,-.35),(1,.23),(.95,.39),(.73,.46)],
        eye((0,-.84),0),eye((0,.49),0),eye,4)
geometry.report_tris(parts)
bpy.context.view_layer.objects.active=body
for ob in parts: ob.select_set(True)
if 'clay' in sys.argv:
    preview=boot.local(__file__,'render_previews')
    preview.proof(True)
    sys.exit(0)
if 'reuse' in sys.argv:
    bpy.ops.wm.open_mainfile(filepath=str(D/'Ember.blend'))
    S=bpy.context.scene
    C=bpy.data.collections['Ember']
    parts=[o for o in C.objects if o.type=='MESH']
    for ob in parts:
        ob.parent=None
        ob.vertex_groups.clear()
        ob.modifiers.clear()
    bpy.data.objects.remove(bpy.data.objects['Ember'],do_unlink=True)
    for act in list(bpy.data.actions): bpy.data.actions.remove(act)
else: boot.local(__file__,'textures').create(parts)
if 'paint' in sys.argv:
    boot.local(__file__,'render_previews').proof()
    sys.exit(0)
from mathutils import Euler
arm=bpy.data.armatures.new("Ember")
rig=bpy.data.objects.new("Ember",arm)
C.objects.link(rig)
bpy.ops.object.select_all(action='DESELECT')
rig.select_set(True)
bpy.context.view_layer.objects.active=rig
bpy.ops.object.mode_set(mode='EDIT')
def bone(name,parent,x,y,z,length):
    b=arm.edit_bones.new(name)
    b.head=Vector((x,y,z))/46
    b.tail=b.head+Vector((0,0,length/46))
    if parent: b.parent=arm.edit_bones[parent]
bone("Root",None,0,0,0,5)
bone("Body","Root",0,0,7,7)
bone("Upper","Body",0,0,14,14)
bone("Crest.01","Upper",0,0,29,6)
bone("Crest.02","Crest.01",-2,1.6,35,5)
bone("Crest.03","Crest.02",1,2.6,40,4)
bone("Tip","Crest.03",8.5,3,43,2)
bone("Cinder","Upper",16.9,2.5,44.5,2)
for side,s in [('L',1),('R',-1)]:
    bone("Foot."+side,"Root",8*s,0,3.8,4)
    bone("Eye."+side,"Upper",3.67*s,-14.5,20,3)
bpy.ops.object.mode_set(mode='OBJECT')
arm.display_type='STICK'
for group,names,pal in [('Core',['Root','Body','Upper'],'THEME04'),('Wick',['Crest.01','Crest.02','Crest.03','Tip','Cinder'],'THEME09'),('Feet',['Foot.L','Foot.R'],'THEME03'),('Blink',['Eye.L','Eye.R'],'THEME02')]:
    collection=arm.collections.new(group)
    for n in names:
        collection.assign(arm.bones[n])
        arm.bones[n].color.palette=pal
def weights(ob,v):
    z=v.co.z*46
    if ob.name=='Flame':
        row=0 if not v.index else (v.index-1)//32+1
        for a,b,start,stop in [('Body','Upper',3,7),('Upper','Crest.01',12,16),('Crest.01','Crest.02',16,19),
                              ('Crest.02','Crest.03',19,23),('Crest.03','Tip',23,26)]:
            if row<=stop:
                t=max(0,(row-start)/(stop-start))
                t=t*t*(3-2*t)
                return {a:1-t,b:t}
        return {'Tip':1}
    if ob.name.startswith('Foot'):
        f=float(np.interp(z,[4.4,5.32,6.6,8.2,9.42],[0,.12,.43,.84,1]))
        return {ob.name:1-f,'Body':f}
    return {ob.name:1}
for ob in parts:
    ob.parent=rig
    ob.modifiers.new('Skin','ARMATURE').object=rig
    for v in ob.data.vertices:
        for name,w in weights(ob,v).items():
            if w>0:
                g=ob.vertex_groups.get(name) or ob.vertex_groups.new(name=name)
                g.add([v.index],w,'REPLACE')
ad=rig.animation_data_create()
clips={'Idle':90,'Walk':30,'Jump_Start':10,'Jump_Air':30,'Jump_Land':15,'Jump_Full':55}
clips.update(Run=20, Fall=24, Turn_Left=16, Turn_Right=16, Hard_Landing=21, Idle_Look=104)
loops={'Idle','Walk','Jump_Air','Run','Fall'}
def pose(clip,t):
    # All offsets in design pixels, rotations in degrees, values in rig space.
    def key(name,x=0,y=0,z=0,pitch=0,roll=0,yaw=0,stretch=1,width=1,depth=None):
        p=rig.pose.bones[name]
        p.location=(x/46,z/46,-y/46)
        p.rotation_quaternion=Euler((radians(pitch),radians(yaw),-radians(roll)),'XYZ').to_quaternion()
        p.scale=(width,stretch,width if depth is None else depth)
    key('Root')
    if clip=='Jump_Full':
        if t<10: clip='Jump_Start'
        elif t<40: clip,t='Jump_Air',t-10
        else: clip,t='Jump_Land',t-40
    sx=lean=yaw=blink=0
    feet={}
    if clip=='Idle':
        a=2*pi*t/90
        stretch=1+.023*sin(2*a)
        bounce=.37*sin(2*a-.25)
        lean=1.85*sin(a)
        yaw=3*sin(a)**3
        pitch=.96*sin(2*a-.6)
        curl=3.9*sin(2*a-1)
        wave=5*sin(2*a-2)
        flick=6*sin(2*a-3)
        drift=1.16*sin(2*a-2.2)
        bob=1.48*sin(3*a-.45)
        blink=np.interp(t,[0,51,53,54,57,90],[0,0,1,1,0,0])
    elif clip=='Run':
        a = 2*pi*t/20
        # Six frames of support at 1.55 design pixels per frame, then flight.
        phase = pi*((t%10)-3)/5
        stretch = 1-.054*cos(phase)
        bounce = .48-1.16*cos(phase)
        sx = 1.16*sin(a+.45)
        lean = -5*sin(a)
        yaw = -9*cos(a)
        pitch = 11+3.4*cos(phase-.65)
        curl = -6*sin(a-1)
        wave = 8*sin(a-1.4)
        flick = 10*sin(a-2)
        drift = 2*sin(a-1.5)
        bob = 1.65*cos(phase-1.4)
        for side,shift,s in [('L',0,1),('R',10,-1)]:
            u = (t+shift)%20
            if u<=6:
                feet[side] = (0,(u-3)*1.55,0,0,0)
            else:
                h = (u-6)/14
                lift = sin(pi*h)**1.25
                feet[side] = (s*.86*lift,4.65*cos(pi*h)+1.05*sin(2*pi*h),
                              3.9*lift,13*sin(2*pi*h)*lift,s*4*lift)
    elif clip in ('Turn_Left','Turn_Right'):
        if t in (0,15): return pose('Idle',0)
        s = 1 if clip=='Turn_Left' else -1
        u = t/15
        weight = sin(pi*u)**2
        stretch = 1-.04*sin(4*pi*u)
        bounce = .58*sin(2*pi*u)**2
        sx = -s*1.35*sin(2*pi*u)
        lean = s*5*sin(2*pi*u)
        yaw = s*19*weight
        pitch = 4*weight
        curl = -s*8*weight
        wave = -s*10*sin(pi*u-.6)*weight
        flick = -s*12*sin(pi*u-1)*weight
        drift = -s*2*weight
        bob = sin(4*pi*u)
        for side,direction in [('L',1),('R',-1)]:
            step = max(0,min(1,2*u-(s!=direction)))
            lift = sin(pi*step)**2
            feet[side] = (s*1.6*lift,s*direction*2.7*lift,3.8*lift,0,-s*5*lift)
    elif clip=='Idle_Look':
        if t in (0,103): return pose('Idle',0)
        a = 2*pi*t/104
        def look(start,end):
            return sin(pi*min(1,max(0,(t-start)/(end-start))))**2
        side = look(6,47)-.85*look(47,98)
        stretch = 1+.029*sin(2*a)
        bounce = .52*sin(2*a)
        sx = .85*side
        lean = 6*side
        yaw = 24*side
        pitch = -9*look(12,48)+5*look(50,97)
        curl = 4*sin(2*a-1)-3*side
        wave = 5*sin(2*a-2)-6*side
        flick = 7*sin(2*a-3)-7*side
        drift = 1.8*sin(2*a)-2*side
        bob = 1.6*sin(3*a-1)
        blink = look(43,50)+look(90,96)
    elif clip=='Fall':
        a = 2*pi*t/24
        stretch = 1.072+.019*sin(a)
        bounce = .36+.4*sin(a)
        lean = 3*sin(a)
        pitch = 8+3*sin(a)
        curl = 6*sin(a)
        wave = 6*sin(a-1)
        flick = 11*sin(a-2)
        drift = 1.45*sin(a)
        bob = 2+1.4*sin(a-1)
        for side,s in [('L',1),('R',-1)]:
            feet[side] = (s*1.4,s*2.1,2.1+s*.75*sin(a),-7+s*4*sin(a),s*8)
    elif clip=='Hard_Landing':
        if t==0: return pose('Fall',0)
        if t==20: return pose('Idle',0)
        def impact(values):
            return np.interp(t,[0,2,4,6,9,12,16,20],values)
        stretch = impact([1.072,.91,.717,.725,.89,1.08,.975,1])
        bounce = impact([.36,-1,-2.72,-2.68,-1,.28,-.38,0])
        pitch = impact([8,12,17,17,6,-6,2,0])
        curl = impact([0,5,11,15,12,-6,-3,-3])
        wave = impact([-5,1,14,20,16,0,-10,-4])
        flick = impact([-10,-8,6,19,23,4,-13,0])
        drift = impact([0,1,3,3,1,-1,0,0])
        bob = impact([1,1,4,5,2,-2,1,0])
        blink = impact([0,.6,1,1,.25,0,0,0])
    elif clip=='Walk':
        a=2*pi*t/30
        stretch=1-.048*sin(2*a+.25)
        bounce=-.95*sin(2*a+.34)
        sx=1.35*sin(a)
        lean=-3.9*sin(a-.28)
        yaw=-6.5*cos(a)
        pitch=4.8+2.25*sin(2*a-.6)
        curl=-6.2*sin(a-1)
        wave=7*sin(a-1.6)
        flick=7*sin(2*a-1)
        drift=1.5*sin(a-1)
        bob=1.32*sin(2*a-2)
        for side,shift,s in [('L',0,1),('R',15,-1)]:
            u=(t+shift)%30
            if u<=15:
                feet[side]=(0,(u-7.5)*.64,0,0,0)
            else:
                h=(u-15)/15
                lift=sin(pi*h)**1.4
                feet[side]=(s*.72*lift,4.8*cos(pi*h)+1.55*sin(2*pi*h),3.75*lift,14*sin(2*pi*h)*lift**.55,s*4*lift)
    else:
        # Poses are shared across the takeoff, flight and landing boundaries.
        if clip=='Jump_Air':
            a=t*2*pi/30
            stretch=1.115+.025*sin(a)
            bounce=.6+.35*sin(a)
            pitch=-4+3*sin(a)
            lean=2*sin(a)
            curl=5+5*sin(a)
            wave=-9+6*sin(a)
            flick=-12+9*sin(a)
            drift=1.5+.7*sin(a)
            bob=-2+1.55*sin(a)
            tuck=1+.13*sin(a)
        else:
            if clip=='Jump_Start':
                times=[0,2,5,6,8,9,10]
                values=[[1,-.092,-.54,-3.28,-4.55,-.85,-.65,0,0,0],
                 [1.035,.18,-2,-1,-3,3,0,.8,0,0],
                 [.757,-2.62,13,9,13,16,2,4.5,0,.86],
                 [.748,-2.55,11,7,14,21,2.5,5,0,.67],
                 [1.094,-.25,-3,-5,-9,-8,.5,-2,0,0],
                 [1.19,.57,-7,-2,-14,-19,1,-4,.39,0],
                 [1.115,.6,-4,5,-9,-12,1.5,-2,1,0]]
            else:
                times=[0,2,4,5,8,11,14]
                values=[[1.115,.6,-4,5,-9,-12,1.5,-2,1,0],
                 [1.072,.05,4,8,-2,-6,2,1,0,0],
                 [.715,-2.87,14,12,17,14,3,4,0,1],
                 [.753,-2.6,10,9,18,24,3,3,0,.9],
                 [1.073,.36,-5,-7,-7,4,1,-2,0,0],
                 [.97,-.38,1,2,-6,-12,0,-1.7,0,0],
                 [1,-.092,-.54,-3.28,-4.55,-.85,-.65,0,0,0]]
            stretch,bounce,pitch,curl,wave,flick,drift,bob,tuck,blink=[np.interp(t,times,row) for row in zip(*values)]
        for side,s in [('L',1),('R',-1)]:
            feet[side]=(s*1.72*tuck,(-1-3.1*s)*tuck,(3.17+.28*s)*tuck,(-2-14*s)*tuck,s*9*tuck)
    if (clip=='Jump_Start' and t==0) or (clip=='Jump_Land' and t==14):
        return pose('Idle',0)
    key('Body',x=sx,z=bounce,stretch=stretch,width=stretch**(-.45))
    key('Upper',pitch=pitch,roll=lean,yaw=yaw)
    key('Crest.01',roll=curl*.49,pitch=-.36*pitch)
    key('Crest.02',roll=curl*.59,pitch=-pitch*.34)
    key('Crest.03',roll=wave,pitch=flick*.64)
    key('Tip',roll=flick,pitch=wave*.86)
    key('Cinder',x=drift+.56,y=wave*.14,z=bob,roll=wave*2,yaw=flick*2,stretch=1+bob*.04,width=1-bob*.022)
    for side in ['L','R']:
        step=feet.get(side,(0,0,0,0,0))
        scale=1-.075*step[2]
        key('Foot.'+side,step[0],step[1],step[2]-3.8*(1-scale),step[3],step[4],stretch=scale)
        key('Eye.'+side,y=-.38*blink,stretch=1-.881*blink,width=1+.061*blink,depth=1)
from bpy_extras.anim_utils import action_get_channelbag_for_slot
for name,length in clips.items():
    action=bpy.data.actions.new(name)
    ad.action=action
    action.use_fake_user=True
    for t in range(length+(name in loops)):
        S.frame_set(t+1)
        pose(name,t)
        for p in rig.pose.bones:
            for channel in ['location','rotation_quaternion','scale']:
                p.keyframe_insert(channel,frame=t+1,group=p.name)
    bag=action_get_channelbag_for_slot(action,ad.action_slot)
    for curve in bag.fcurves:
        for k in curve.keyframe_points: k.interpolation='LINEAR'
    action.use_cyclic=name in loops
ad.action=bpy.data.actions['Idle']
S.frame_start=1
S.frame_end=90
S.frame_set(1)
bpy.ops.object.select_all(action='DESELECT')
bpy.context.view_layer.objects.active=rig
for area in bpy.context.screen.areas:
    if area.type=='VIEW_3D':
        v=area.spaces.active
        v.overlay.show_overlays=False
        v.shading.type='SOLID'
        v.shading.color_type='TEXTURE'
        v.shading.light='FLAT'
        v.region_3d.view_distance=1.72
        v.region_3d.view_location=(0,0,.51)
        v.region_3d.view_rotation=Euler((1.47,0,-.32)).to_quaternion()
        v.region_3d.view_perspective='ORTHO'
bpy.ops.wm.save_as_mainfile(filepath=str(D/'Ember.blend'),relative_remap=True)
