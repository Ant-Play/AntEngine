"""Split AntImport's text mesh into independently reimportable rigs, bindings and motion clips."""
import argparse
import hashlib
import json
import math
from pathlib import Path
import re
import shlex


def interpolate(left, right, time, quaternion):
    alpha = (time-left[0])/(right[0]-left[0])
    a,b=left[1:],right[1:]
    if quaternion:
        dot=sum(u*v for u,v in zip(a,b))
        if dot<0:
            b=[-q for q in b]
        angle=math.acos(min(1.,abs(dot)))
        if angle>1e-5:
            return [(u*math.sin((1-alpha)*angle)+v*math.sin(alpha*angle))/math.sin(angle) for u,v in zip(a,b)]
    return [u+(v-u)*alpha for u,v in zip(a,b)]


def distance(a,b,rotation):
    if rotation:
        scale=math.sqrt(sum(v*v for v in a)*sum(v*v for v in b))
        return 2*math.acos(min(1.,abs(sum(u*v for u,v in zip(a,b)))/scale))
    return math.dist(a,b)


def simplify(keys, path, step):
    if step or len(keys)<2:
        return keys,0.
    # Bound local displacement in metres, quaternion angle in radians and relative scale.
    tolerance=(.000015,.00012,.00001)[path]
    fixed=max(distance(k[1:],keys[0][1:],path==1) for k in keys)
    if fixed<=tolerance:
        return [keys[0]],fixed
    retain={0,len(keys)-1}
    intervals=[(0,len(keys)-1)]
    max_error=0.
    while intervals:
        a,b=intervals.pop()
        if b<=a+1:
            continue
        error,split=max((distance(keys[i][1:],interpolate(keys[a],keys[b],keys[i][0],path==1),path==1),i)
                        for i in range(a+1,b))
        if error>tolerance:
            retain.add(split)
            intervals.extend([(a,split),(split,b)])
        else:
            max_error=max(max_error,error)
    return [keys[i] for i in sorted(retain)],max_error


def tail(path):
    # Skip the vertex and index payloads even on high resolution residents.
    with path.open('rb') as file:
        if file.readline().strip()!=b'ANTMESH 3':
            raise ValueError('Expected an AntImport text mesh, version 3')
        size=path.stat().st_size
        extent=min(size,1<<20)
        while True:
            file.seek(size-extent)
            data=file.read()
            at=data.rfind(b'\njoints ')
            if at>=0:
                return iter(data[at+1:].decode('utf-8').splitlines())
            if extent==size or extent>=64<<20:
                raise ValueError('Missing or oversized skeleton')
            extent=min(size,extent*2)


def store(folder, name, record):
    path=folder/name
    data=(json.dumps(record,ensure_ascii=False,allow_nan=False,separators=(',',':'))+'\n').encode()
    if not path.exists() or path.read_bytes()!=data:
        pending=folder/(name+'.pending')
        with pending.open('xb') as file:
            file.write(data)
        pending.replace(path)
    return hashlib.sha256(data).hexdigest()


def extract(mesh, path, folder, tag):
    lines=tail(mesh)
    joints=[]
    for _ in range(int(next(lines).split()[1])):
        name,parent,*data=shlex.split(next(lines))
        if len(data)!=26 or int(parent)>=len(joints):
            raise ValueError('Invalid joint record')
        joints.append(dict(name=name,parent=int(parent),bind=list(map(float,data[:10]))))
    if not joints or len(joints)>64 or len({j['name'] for j in joints})!=len(joints):
        raise ValueError('Missing joints or ambiguous joint name')
    rig=tag+'.antskeleton'
    fingerprint=store(folder,rig,dict(version=1,joints=joints))
    clips=[]
    report=dict(skeleton=fingerprint,joints=len(joints),clips={})
    for _ in range(int(next(lines).split()[1])):
        name,duration,tracks=shlex.split(next(lines))
        if not name or name in report['clips']:
            raise ValueError('Clip name is empty or duplicated')
        slug=name if re.fullmatch('[A-Za-z0-9_-]{1,72}',name) else 'clip-'+hashlib.sha256(name.encode()).hexdigest()[:20]
        clip=tag+'-'+slug+'.antclip'
        if clip.casefold() in {path.casefold() for path in clips}:
            raise ValueError('Clip file name collision: '+name)
        curves=[]
        before=after=0
        maxima=[0.,0.,0.]
        for _ in range(int(tracks)):
            joint,channel,step,count=map(int,next(lines).split())
            keys=[list(map(float,next(lines).split())) for i in range(count)]
            if any(len(k)!=5 for k in keys):
                raise ValueError('Malformed key')
            reduced,error=simplify(keys,channel,step)
            curves.append(dict(joint=joints[joint]['name'],path=channel,step=bool(step),keys=reduced))
            before+=count
            after+=len(reduced)
            maxima[channel]=max(maxima[channel],error)
        contacts=[]
        if name=='WalkInPlace':
            contacts=[dict(time=float(duration)*p,name=k) for p,k in ((.25,'LeftFoot'),(.75,'RightFoot'))]
        report['clips'][name]=dict(keys=before,stored=after,maxLocalMeters=maxima[0],maxRadians=maxima[1],
            maxScale=maxima[2],sha256=store(folder,clip,dict(version=1,rig=rig,name=name,duration=float(duration),
                                                             tracks=curves,events=contacts)))
        clips.append(clip)
    if next(lines)!='end':
        raise ValueError('Unexpected data after clips')
    descriptor=dict(version=1,mesh=path,skeleton=rig,aliases={},clips=clips,
                    root='Root' if any(j['name']=='Root' for j in joints) else joints[0]['name'],
                    lockRoot=True,rate=1.0)
    if any(j['name']=='foot_l' for j in joints):
        descriptor.update(plantFeet=['foot_l','foot_r'],
                          layer=dict(during='WalkInPlace',clip='Idle',joint='spine_03',weight=.085))
    report['binding']=store(folder,tag+'.antskin',descriptor)
    return report


def town(project, output):
    output.mkdir(exist_ok=True,parents=True)
    results={}
    for group in ('Nora','June','Tess','Jean','Iris'):
        root=project/'Content/Imported'/group
        meshes=[a for a in json.loads((root/'import.antimport.json').read_bytes())['Assets'] if a['Type']=='StaticMesh']
        if len(meshes)!=1:
            raise ValueError('Ambiguous skin binding for '+group)
        asset=meshes[0]
        results[group]=extract(root/asset['File'],asset['AssetPath'],output,group)
    return results


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--project',type=Path,default=Path(__file__).resolve().parents[2])
    parser.add_argument('--output',type=Path,required=True)
    parser.add_argument('--report',type=Path,required=True)
    args=parser.parse_args()
    summary=town(args.project,args.output)
    args.report.write_text(json.dumps(summary,indent=2)+'\n',encoding='utf-8')
    all_clips=[clip for rig in summary.values() for clip in rig['clips'].values()]
    print('Motion clips',len(all_clips),'keys',sum(c['keys'] for c in all_clips),
          'stored',sum(c['stored'] for c in all_clips))
