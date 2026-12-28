"""Verify surviving meshes keep their keys and geometry outside the two counter objects."""
from pathlib import Path
import json
import hashlib
import numpy as np
import argparse


def read(p):
    return json.loads(p.read_bytes())


def load(path):
    with path.open('rb') as src:
        if src.readline().strip()!=b'ANTMESH 3':
            raise ValueError(path)
        count=int(src.readline().split()[1])
        lines=b''.join(src.readline() for _ in range(count))
        data=np.fromstring(lines.decode('ascii'),sep=' ').reshape(count,-1)
        tail=src.read()
    return data,hashlib.sha256(tail).hexdigest()


def check(root,source):
    results={}
    for group in ('Redbird','FountainGoods'):
        rel=Path('Content/Imported')/group
        def meshes(base):
            rows=read(base/rel/'import.antimport.json')['Assets']
            return {a['Key']:(a['Id'],a['File']) for a in rows if a['Type']=='StaticMesh'}
        old,new=meshes(root),meshes(source)
        if old!=new:
            raise ValueError('Changed identity in '+group)
        for key,(identifier,name) in old.items():
            row=results[key]=dict(id=identifier)
            if key.startswith('mesh:silver.counter.') or key in ('mesh:redbird.counter','mesh:redbird.bar'):
                continue
            a,t1=load(root/rel/name)
            b,t2=load(source/rel/name)
            row['topologyMatch']=t1==t2
            row['vertexCount']=len(a)
            for label,slot in (('position',slice(0,3)),('uv',slice(3,5)),('basis',slice(5,None))):
                row[label]=float(np.abs(a[:,slot]-b[:,slot]).max())
            if not row['topologyMatch'] or row['position']>1e-5 or row['uv']>1e-5:
                raise ValueError((key,row))
    return results


if __name__=='__main__':
    p=argparse.ArgumentParser()
    p.add_argument('backup',type=Path)
    p.add_argument('output',type=Path)
    opt=p.parse_args()
    audit=check(opt.backup,Path(__file__).resolve().parents[3])
    opt.output.write_text(json.dumps(audit,indent=2))
    print('Stable identities',len(audit))
    for k in ('position','uv','basis'):
        print(k,max(v[k]for v in audit.values() if k in v))
