"""Validate the raw player captures before rendering the inspection reel.
Run with Blender's bundled Python (NumPy), not the interactive Blender UI.
"""
from pathlib import Path
import sys,json,hashlib,zlib,struct
from concurrent.futures import ThreadPoolExecutor
import numpy as np
sys.path.insert(0,str(Path(__file__).resolve().parents[2]))
from VerifyTown import ppm
from PrepareArt import digest,write_json

def chunk(tag,body):
    return struct.pack('>I',len(body))+tag+body+struct.pack('>I',zlib.crc32(tag+body))

def image_file(path,pixels):
    h,w,c=pixels.shape
    scan=np.zeros((h,w*c+1),np.uint8)
    scan[:,1:]=pixels.reshape(h,w*c)
    header=struct.pack('>IIBBBBB',w,h,8,2,0,0,0)
    out=b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',header)+chunk(b'IDAT',zlib.compress(scan.tobytes(),1))+chunk(b'IEND',b'')
    path.write_bytes(out)

def trace(root,clip,section,result=None):
    folder=root/'motion'/clip/section
    capture=json.loads((folder/'record.json').read_bytes())
    if digest(folder/'route.json')!=capture['route']:
        raise ValueError('Route changed')
    def read(item):
        src=folder/item['file']
        if digest(src)!=item['sha256']:raise ValueError('Capture changed')
        w,h,raw=ppm(src,allow_uniform=True)
        rgb=np.frombuffer(raw,np.uint8).reshape(h,w,3)
        if result is not None:
            if (w,h)!=(1920,1080):raise ValueError('Unexpected frame extent')
            target=result/(section+'-'+str(item['tick']).zfill(5)+'.png')
            image_file(target,rgb)
        sampled=rgb[::4,::4].astype('f')
        return sampled@np.asarray([.2126,.7152,.0722],np.float32)
    with ThreadPoolExecutor(max_workers=4)as pool:
        luma=np.asarray(list(pool.map(read,capture['frames'])))
    if not np.isfinite(luma).all()or np.min(luma.std(axis=(1,2)))<8:raise ValueError('Bad frames')
    mean=np.mean(luma,(1,2))
    delta=np.abs(np.diff(luma,axis=0))
    stat=dict(frames=len(luma),manifest=capture['stage'],route=capture['route'],draw=capture['draws'][-1],
          meanLumaRange=[float(mean.min()),float(mean.max())],maxMeanLumaStep=float(abs(np.diff(mean)).max()),
          meanAbsoluteStep=float(delta.mean()),p95AbsoluteStep=float(np.percentile(delta.mean((1,2)),95)))
    if result is not None:
        stat['files']=[section+'-'+str(i['tick']).zfill(5)+'.png' for i in capture['frames']]
    return stat

if __name__=='__main__':
    w=Path(sys.argv[1]).resolve()
    dest=w/'checked/encoding'
    dest.mkdir(exist_ok=True,parents=True)
    sequence=[]
    stats={}
    for name in ('bell','chrome','coffee','window'):
        left=trace(w,'before',name)
        right=trace(w,'final',name,dest)
        assert left['route']==right['route']and left['frames']==right['frames']==108
        assert right['manifest']==digest(w/'issue/PortableStage/Manifest.json')
        assert left['manifest']==digest(w.parent/'r17b/issue/PortableStage/Manifest.json')
        if name!='window':
            assert right['draw']['opaqueRadianceCopies']==1 and right['draw']['refractivePackets']>0
        if name=='coffee':
            assert right['draw']['vaporPackets'] and right['draw']['ripplePackets']
        sequence.extend(right.pop('files'))
        stats[name]=dict(before=left,final=right)
        print(name,right,flush=True)
    exterior=trace(w,'final','outside')
    if exterior['draw']['opaqueRadianceCopies']!=0:raise ValueError(exterior)
    stats['outside']=exterior
    write_json(w/'checked/motion.json',stats)
    write_json(dest/'frames.json',sequence)
