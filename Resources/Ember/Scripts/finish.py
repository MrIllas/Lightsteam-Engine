"""Composite the Cycles portrait passes and encode the in-place motion studies."""
import os, math, sys, json, subprocess
from pathlib import Path
from functools import lru_cache
import numpy as np
from PIL import Image
import imageio_ffmpeg as ff
D=Path(__file__).resolve().parents[1]
src=Path(os.environ.get("EMBER_TEMP",os.environ['TEMP']))/'EmberFrames'
out=D/'Previews'
@lru_cache(None)
def studio(n):
    v,u=np.mgrid[0:1:complex(n),0:1:complex(n)].astype('f')
    mid=np.exp(-((u-.5)**2*4.4+(v-.69)**2*3))
    floor=np.exp(-((v-.907)/.16)**2)
    field=np.array([21,26,47],dtype='f')+mid[:,:,None]*np.array([36,47,63],dtype='f')+floor[:,:,None]*np.array([25,25,29],dtype='f')
    return Image.fromarray(field.astype('uint8'))
def composite(name,settings):
    a,e,scale,z,lift,feet=settings
    fg=Image.open(src/(name+'.png')).convert('RGBA')
    n=fg.width
    x0,y0,x1,y1=fg.getbbox()
    assert min(x0,y0,n-x1,n-y1)>1,(name,x0,y0,x1,y1)
    bg=studio(n).copy()
    a,e=map(math.radians,(a,e))
    if e<1:
        k=n/scale
        horizon=.5*n+k*z*math.cos(e)
        y,x=np.mgrid[0:220,0:620].astype('f')
        x=(x-310)/620*scale
        y=(y-110)/620*scale
        def pool(u,v,w,h):
            return np.exp(-((x-u)/w)**2-((y-v)/h)**2)
        shade=.43*pool(.016,-.007,.324+lift*.19,.053+lift*.04)/(1+3*lift)
        for fx,fy,fz in feet:
            u=fx*math.cos(a)+fy*math.sin(a)
            v=(fx*math.sin(a)-fy*math.cos(a))*math.sin(e)
            h=max(0,fz+lift)
            shade+=.32*pool(u,v,.112+h,.026+h*.32)/(1+22*h)
            shade+=.44*pool(u,v,.078,.009)/(1+125*h)
        shadow=Image.fromarray(np.minimum(234,shade*255).astype('uint8')).resize((n,round(220*n/620)),Image.Resampling.BICUBIC)
        top=round(horizon-shadow.height/2)
        bg.paste((9,10,26),(0,top,n,top+shadow.height),shadow)
    bg.paste(fg,(0,0),fg)
    return bg
if 'stills' in sys.argv:
    for name,args in json.loads((src/'stills.json').read_text()).items():
        composite(name,args).save(out/(name+'.png'))
if 'movies' in sys.argv:
    records=json.loads((src/'movies.json').read_text())
    for name,n,repeats in [('Idle',90,2),('Walk',30,5),('Jump',55,2),('Turntable',180,1)]:
        path=out/(name+'.mp4')
        writer=ff.write_frames(str(path),(900,900),fps=30,codec='libx264',quality=None,macro_block_size=1,
            output_params=['-crf','15','-preset','fast','-movflags','+faststart','-threads','4'])
        writer.send(None)
        order=list(range(n))
        if name=='Jump': order=[0]*8+order+[n-1]*12
        for i in order*repeats:
            key=name+str(i)
            writer.send(composite(key,records[key]).tobytes())
        writer.close()
        video=ff.read_frames(str(path))
        meta=next(video)
        assert meta['size']==(900,900) and meta['fps']==30
        sheet=Image.new('RGB',(6*200,2*200))
        total=0
        for frame in video:
            if total in np.linspace(0,len(order)-1,12).astype(int):
                idx=np.linspace(0,len(order)-1,12).astype(int).tolist().index(total)
                sheet.paste(Image.frombytes('RGB',(900,900),frame).resize((200,200)),(idx%6*200,idx//6*200))
            total+=1
        print(name,total)
        assert total==len(order)*repeats
        sheet.save(src/(name+'Review.jpg'),quality=94)

