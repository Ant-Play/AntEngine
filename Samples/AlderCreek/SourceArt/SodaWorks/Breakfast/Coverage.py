"""Check the red channel of the imported surfaces and of the resident game texture (VT tail for VT)."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import struct


def read(p):
    return json.loads(p.read_bytes())


def samples(path):
    with path.open('rb') as f:
        if f.readline()!=b'ANTTEX 2\n':
            raise ValueError('Expected ANTTEX 2 '+str(path))
        flags,mips,w,h,pitch=struct.unpack('<5I',f.read(20))
        if flags or mips<1 or pitch!=w*4 or w*h>16384*16384:
            raise ValueError('Unrecognised linear texture '+str(path))
        red=f.read(h*pitch)[::4]
    if len(red)!=w*h:
        raise ValueError('Short first mip '+str(path))
    return dict(width=w,height=h,low=min(red),high=max(red),mean=round(sum(red)/len(red),3),
                varied=min(red)<max(red),digest=hashlib.sha256(red).hexdigest())


def report(sample,stage=None):
    result={}
    if stage:
        cooked={r['Id']:r for r in read(stage/'Manifest.json')['Assets']}
    for n in ('Redbird','FountainGoods'):
        g=sample/'Content/Imported'/n
        rows=read(g/'import.antimport.json')['Assets']
        lookup={x['Id']:g/x['File'] for x in rows}
        for row in rows:
            if row['Type']!='Material':
                continue
            raw=lookup[row['Id']].read_bytes()
            match=re.search(rb'^OrmTexture = AssetRef\(Id=([^,]+),',raw,re.M)
            if not match:
                continue
            ident=match[1].decode('ascii')
            key=n+'/'+row['DisplayName']
            result[key]=dict(imported=samples(lookup[ident]))
            if stage:
                info=cooked[ident]
                path=stage/info['File']['Path']
                if hashlib.sha256(path.read_bytes()).hexdigest()!=info['File']['Sha256']:
                    raise ValueError('Changed cooked texture '+key)
                result[key].update(resident=samples(path),virtual='Virtual' in info)
    return result


def audit(sample,stage):
    result=report(sample,stage)
    for key in ('Redbird/Soda Honed vein cut','Redbird/Soda Counter service stainless',
                'FountainGoods/Soda Oxblood shoulder','FountainGoods/Soda Pressed hide',
                'FountainGoods/Study CashRegister_01 0','Redbird/Soda Porcelain seafoam',
                'FountainGoods/Study wooden_cutting_board 0','FountainGoods/Study vintage_electric_kettle 0'):
        row=result[key]
        src,gpu=row['imported'],row['resident']
        if not src['varied'] or not gpu['varied'] or abs(src['mean']-gpu['mean'])>3:
            raise ValueError(('Lost occlusion in '+key,src,gpu))
        if not row['virtual'] and src['digest']!=gpu['digest']:
            raise ValueError('Full-resolution red channel changed for '+key)
    for key in ('Redbird/Soda Honed vein cut','Redbird/Soda Counter service stainless'):
        if result[key]['imported']['low']>85 or result[key]['imported']['high']<220:
            raise ValueError('Deck lost its contact visibility '+key)
    active=sum(r['imported']['varied'] for r in result.values())
    return dict(channels=result,variable=active,total=len(result))


if __name__=='__main__':
    p=argparse.ArgumentParser()
    p.add_argument('stage',type=Path)
    p.add_argument('output',type=Path)
    p.add_argument('--sample',type=Path,default=Path(__file__).resolve().parents[3])
    opt=p.parse_args()
    stats=audit(opt.sample,opt.stage)
    opt.output.write_text(json.dumps(stats,indent=2)+'\n')
    print('Material bindings with varying occlusion',stats['variable'],'of',stats['total'])
