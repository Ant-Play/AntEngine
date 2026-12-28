"""Static radiance capture with a common sky and separate low-sun and day panels."""
import json
import sys
from pathlib import Path
HERE=Path(__file__).resolve().parent
sys.path.insert(0,str(HERE.parents[1]))
from SourceArt.Environment.CaptureBlock import shoot
from PrepareArt import digest,write_json


def locations(cfg):
    a,b,z,rx,ry,_=cfg['ReflectionBox']
    nx,ny=cfg['ReflectionGrid']
    positions={'exterior':[a,b,z]}
    for j in range(ny):
        for i in range(nx):
            positions[f'grid-{j*nx+i}']=[a+((i+.5)*2/nx-1)*rx,b+((j+.5)*2/ny-1)*ry,z]
    for i,room in enumerate(cfg['InteriorReflectionBoxes']):
        positions['room-'+str(i)]=room[:3]
    return positions


def capture(work):
    positions=json.loads((work/'positions.json').read_bytes())
    identity=digest(work/'Stage/Manifest.json')
    for key,eye in positions.items():
        for preset in ('afternoon','blue-hour'):
            dest=work/(key+'-'+preset)
            record=dest/'faces.json'
            if record.exists():
                prior=json.loads(record.read_bytes())
                if prior['manifest']!=identity or prior['position']!=eye:raise ValueError('Stale capture '+key)
                continue
            write_json(dest/'settings.json',dict(version=1,volume=0))
            shoot(work,preset,key,tuple(eye))
            print(key,preset,'complete',flush=True)


if __name__=='__main__':capture(Path(sys.argv[1]).resolve())
