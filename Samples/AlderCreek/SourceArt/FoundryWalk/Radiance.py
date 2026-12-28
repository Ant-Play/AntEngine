"""Assemble independent street and room probes into an eight-level RGBA16F environment."""
from pathlib import Path
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
import math
import struct
import sys

import numpy as np

HERE=Path(__file__).resolve().parent
sys.path[:0]=[str(HERE.parent/'Environment'),str(HERE.parents[1])]
from BakeBlock import panorama, prefilter
from PrepareArt import digest, write_json
from SourceArt.FoundryWalk.CaptureGrid import locations

PRESETS=('afternoon','blue-hour')
HEADER=b'ANTTEX 2\n'+struct.pack('<II',2,8)


def read(path):
    return json.loads(path.read_bytes())


def filter_probe(work,key,eye,manifest):
    folder=work/key
    stamp=read(folder/'faces.json')
    if stamp['position']!=eye or stamp['manifest']!=manifest:
        raise ValueError(f'Capture belongs to another scene or position: {key}')
    # The projection code also verifies all six native frame hashes.
    width=2048 if key.startswith('exterior-') else 1024
    target=folder/'filtered.rgba16f'
    meta=folder/'convolution.json'
    if meta.exists():
        prior=read(meta)
        if (prior['source']==stamp and prior['sha256']==digest(target) and
                prior['baker']==digest(Path(__file__))):
            return prior
    raw=panorama(folder,width,width//2,tuple(eye))
    temp=target.with_suffix('.pending')
    with temp.open('wb') as f:
        for level in range(8):
            w=width>>level
            if level>=2:
                raw=raw.reshape(raw.shape[0]//2,2,raw.shape[1]//2,2,3).mean(axis=(1,3))
            rgb=raw if not level else prefilter(raw,w,w//2,min(1.,math.sqrt(level/6)),level==7)
            if not np.isfinite(rgb).all() or rgb.mean()<=0:raise ValueError((key,level))
            rgba=np.ones((w//2,w,4),'<f2')
            rgba[:,:,:3]=rgb
            f.write(rgba.tobytes())
    temp.replace(target)
    result=dict(source=stamp,sha256=digest(target),baker=digest(Path(__file__)))
    write_json(meta,result)
    print('Prefiltered',key,flush=True)
    return result


def bake(work,output,partial=False):
    manifest=digest(work/'Stage/Manifest.json')
    config=read(work.parent/'Project/Config/Rendering.json')
    positions=locations(config)
    if positions!=read(work/'positions.json'):raise ValueError('Positions changed')
    tasks={key+'-'+preset:eye for key,eye in positions.items() for preset in PRESETS}
    def job(pair):
        name,eye=pair
        return name,filter_probe(work,name,eye,manifest)
    todo=[pair for pair in tasks.items() if not partial or (work/pair[0]/'faces.json').is_file()]
    with ThreadPoolExecutor(max_workers=3) as pool:
        records=dict(pool.map(job,todo))
    if partial:return
    if len(records)!=len(tasks):raise ValueError('Incomplete probe bank')
    nx,ny=config['ReflectionGrid']
    interiors=config['InteriorReflectionBoxes']
    exteriorRows=(nx*ny+1)//2
    rows=3+exteriorRows+(len(interiors)+1)//2
    mips=[]
    sky=HERE.parent/'Environment/Dome.anttex'
    if output.exists():raise FileExistsError(output)
    tmp=output.with_suffix('.incoming')
    with sky.open('rb') as src,tmp.open('wb') as dst:
        if src.read(17)!=HEADER:raise ValueError('Expected unstacked sky')
        dst.write(HEADER)
        for level in range(8):
            w,h,pitch=struct.unpack('<III',src.read(12))
            assert w==2048>>level and h*2==w and pitch==w*8
            original=src.read(h*pitch)
            atlas=np.ones((h*rows,w,4),'<f2')
            atlas[:h]=np.frombuffer(original,dtype='<f2').reshape(h,w,4)
            for name in positions:
                for i,preset in enumerate(PRESETS):
                    full=name=='exterior'
                    width=w if full else w//2
                    prior=sum((width<<j)**2*4 for j in range(1,level+1))
                    probe=work/(name+'-'+preset)/'filtered.rgba16f'
                    with probe.open('rb') as f:
                        f.seek(prior)
                        pixels=f.read(width*width*4)
                    if full:row,col=(1+i)*h,0
                    else:
                        offset=int(name.split('-')[-1])
                        row=(6+offset+(0 if name.startswith('grid-') else 2*exteriorRows))*h//2
                        col=width*i
                    atlas[row:row+width//2,col:col+width]=np.frombuffer(pixels,dtype='<f2').reshape(width//2,width,4)
            if atlas[:h].tobytes()!=original:raise ValueError('Source sky changed')
            dst.write(struct.pack('<III',w,rows*h,pitch))
            dst.write(atlas.tobytes())
            mips.append(dict(level=level,width=w,height=rows*h,sky=hashlib.sha256(original).hexdigest(),
                             panels=hashlib.sha256(atlas.tobytes()).hexdigest()))
        if src.read(1):raise ValueError('Unexpected sky suffix')
    tmp.replace(output)
    receipt=dict(manifest=manifest,positions=positions,sky=digest(sky),atlas=digest(output),mips=mips,captures=records)
    write_json(output.with_suffix('.json'),receipt)
    print('Atlas',receipt['atlas'],len(tasks)*6,'checked faces')


if __name__=='__main__':
    bake(Path(sys.argv[1]).resolve(),Path(sys.argv[2]).resolve(),'--partial' in sys.argv)
