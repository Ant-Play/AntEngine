"""Rebuild Redbird probes, optionally refreshing both street presets. Accept four or five panels."""
from pathlib import Path
import hashlib
import json
import struct
import sys
import numpy as np

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'Environment'))
from BakeBlock import panorama,prefilter
from CaptureBlock import INTERIORS,EYE
from Lighting import DETAIL

def digest(data):
    return hashlib.sha256(data).hexdigest()

def bake(source,capture,output,street=False):
    presets=('afternoon','blue-hour')
    positions={'redbird':INTERIORS['redbird'],**{n:row[:3]for n,row in DETAIL.items()}}
    faces={}
    images={}
    expected=digest((capture/'Stage/Manifest.json').read_bytes())
    if street:
        for preset in presets:
            folder=capture/preset
            record=json.loads((folder/'faces.json').read_bytes())
            if record['manifest']!=expected or tuple(record['position'])!=tuple(EYE):
                raise ValueError('Stale street capture '+preset)
            faces[preset]=record
            images[preset]=panorama(folder,2048,1024,EYE)
    for name,eye in positions.items():
        for preset in presets:
            label=name+'-'+preset
            folder=capture/label
            record=json.loads((folder/'faces.json').read_bytes())
            if record['manifest']!=expected or tuple(record['position'])!=tuple(eye):
                raise ValueError('Stale capture '+label)
            faces[label]=record
            images[label]=panorama(folder,1024,512,eye)
    if output.exists():
        raise FileExistsError(output)
    result=[]
    with source.open('rb') as src,output.open('xb') as dst:
        head=src.read(17)
        if head!=b'ANTTEX 2\n'+struct.pack('<II',2,8):
            raise ValueError('Expected the R17 environment map')
        dst.write(head)
        for level in range(8):
            w,h,pitch=struct.unpack('<III',src.read(12))
            if h not in (2*w,5*w//2) or pitch!=w*8 or w!=(2048>>level):
                raise ValueError('Expected a four- or five-panel RGBA16F mip chain')
            dst.write(struct.pack('<III',w,5*w//2,pitch))
            height=w//2
            original=src.read(h*pitch)
            prev=np.frombuffer(original,dtype='<f2').reshape(h,w,4)
            atlas=np.ones((5*height,w,4),dtype='<f2')
            atlas[:h]=prev
            if street:
                for j,preset in enumerate(presets):
                    raw=images[preset]
                    if level>=2:
                        raw=raw.reshape(raw.shape[0]//2,2,raw.shape[1]//2,2,3).mean(axis=(1,3))
                        images[preset]=raw
                    rgb=raw if level==0 else prefilter(raw,w,height,min(1,(level/6)**.5),level==7)
                    if not np.isfinite(rgb).all() or rgb.mean()<=0:
                        raise ValueError((level,preset))
                    atlas[(j+1)*height:(j+2)*height,:,:3]=rgb
            for j,name in enumerate(positions):
                # Do not modify the Orpheum row at index 7.
                row=(6,8,9)[j]
                for column,preset in enumerate(presets):
                    label=name+'-'+preset
                    raw=images[label]
                    if level>=2:
                        raw=raw.reshape(raw.shape[0]//2,2,raw.shape[1]//2,2,3).mean(axis=(1,3))
                        images[label]=raw
                    rgb=raw if level==0 else prefilter(raw,w//2,height//2,min(1,(level/6)**.5),level==7)
                    if not np.isfinite(rgb).all() or rgb.mean()<=0:
                        raise ValueError((level,label))
                    x,y=column*w//2,row*height//2
                    atlas[y:y+height//2,x:x+w//2,:3]=rgb
            unchanged=height if street else 3*height
            assert atlas[:unchanged].tobytes()==prev[:unchanged].tobytes()
            assert atlas[7*height//2:4*height].tobytes()==prev[7*height//2:4*height].tobytes()
            old=prev[3*height:7*height//2].tobytes()
            new=atlas[3*height:7*height//2].tobytes()
            if new==old:
                raise ValueError('No new room data')
            result.append(dict(level=level,width=w,rows=len(atlas),roomBefore=digest(old),roomAfter=digest(new),
                     **({'unchangedSky':digest(atlas[:height].tobytes()),
                        'street':digest(atlas[height:3*height].tobytes())} if street else
                        {'unchangedSkyAndStreet':digest(atlas[:3*height].tobytes())}),unchangedTheater=digest(atlas[7*height//2:4*height].tobytes())))
            dst.write(atlas.tobytes())
            print('Filtered',level,w,flush=True)
        if src.read(1):
            raise ValueError('Unrecognised texture suffix')
    report=dict(source=digest(source.read_bytes()),atlas=digest(output.read_bytes()),positions=positions,faces=faces,mips=result)
    output.with_suffix('.json').write_text(json.dumps(report,indent=2))
    return report

if __name__=='__main__':
    work=Path(sys.argv[1]).resolve()
    print(bake(work/'base/Content/Environment/ValleySky.anttex',work/'probes',work/'probes/Parlor.anttex',street='--street'in sys.argv)['atlas'])
