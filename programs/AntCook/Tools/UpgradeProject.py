"""Preview or publish a separate 0.2 project. Keep the input and all user data untouched."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import uuid

CURRENT='0.2.0'
OUTPUT_AUDIO='Game/Audio/Footsteps/Boards.wav'
ORIGINAL_AUDIO='Game/Audio/Steps.wav'


def sha(data):
    return hashlib.sha256(data).hexdigest()


def read(path):
    return json.loads(path.read_text(encoding='utf-8-sig'))


def encode(doc):
    return (json.dumps(doc,ensure_ascii=False,indent=2,allow_nan=False)+'\n').encode()


def convert(project,save=None):
    home=project.parent
    descriptor=read(project)
    if descriptor.get('EngineVersion') not in ('0.1.0',CURRENT) or descriptor['FileVersion']!=1:
        raise ValueError('Unsupported project version')
    edits={}
    reasons=[]
    descriptor['EngineVersion']=CURRENT
    edits[project.name]=encode(descriptor)
    profile=read(project.with_suffix('.antcook'))
    play=read(home/'Game/gameplay.json')
    for scene in play['scenes']:
        if 'speed' in scene:
            if 'walkSpeed' in scene:
                raise ValueError('Conflicting speed and walkSpeed for scene '+scene['id'])
            scene['walkSpeed']=scene.pop('speed')
            reasons.append(dict(change='rename',scene=scene['id'],source='speed',target='walkSpeed'))
    edits['Game/gameplay.json']=encode(play)
    # Relocate the staged asset and its references together. Retain the source waveform so
    # an existing DCC export, the asset hash and older package descriptions stay reusable.
    paths=[entry['Path'] for entry in profile['Files']]
    if ORIGINAL_AUDIO in paths:
        if OUTPUT_AUDIO.casefold() in [p.casefold() for p in paths]:
            raise ValueError('Destination is already in the cook profile')
        item=next(a for a in profile['Files'] if a['Path']==ORIGINAL_AUDIO)
        item['Path']=OUTPUT_AUDIO
        spec=read(home/'Game/presentation.json')
        users=[]
        for cue in spec['cues']:
            if cue['file']==ORIGINAL_AUDIO:
                cue['file']=OUTPUT_AUDIO
                users.append(cue['event'])
        edits['Game/presentation.json']=encode(spec)
        edits[project.with_suffix('.antcook').name]=encode(profile)
        reasons.append(dict(change='move-runtime-asset',source=ORIGINAL_AUDIO,target=OUTPUT_AUDIO,users=users))
    reasons.append(dict(change='recook-shaders',source=2,target=3,oldCodeReusable=False))
    if save:
        data=read(save)
        version=data.get('version')
        if version not in (3,4,5,6):
            raise ValueError('Use the 0.1 player to resave early v1/v2 checkpoints before offline conversion')
        if not any(v['id']==data['scene'] and v['player']==data['player'] for v in play['scenes']):
            raise ValueError('The checkpoint does not belong to this project')
        data.setdefault('regions',[])
        data.setdefault('velocity',[0.,0.,0.])
        data.setdefault('bodies',[])
        data.setdefault('motions',[])
        data['version']=6
        edits['Migration/save.json']=encode(data)
        reasons.append(dict(change='checkpoint',source=version,target=6))
    return edits,reasons


def plan(project,save=None):
    edits,reasons=convert(project,save)
    home=project.parent
    files={}
    for f in sorted(home.rglob('*')):
        rel=f.relative_to(home)
        if set(rel.parts)&{'Intermediate','Saved','bin','obj','__pycache__','.git','PlayerData','Migration'}:
            continue
        if f.is_symlink() or (getattr(f,'is_junction',lambda:False)()) or not f.resolve().is_relative_to(home):
            raise ValueError('Refusing a link outside the source set '+str(rel))
        if not f.is_file():continue
        with f.open('rb') as src:
            files[rel.as_posix()]=hashlib.file_digest(src,'sha256').hexdigest()
    oldHash=sha(encode(files))
    for key in list(edits):
        if key in files and sha(edits[key])==files[key]: del edits[key]
    report=dict(format='AntProjectUpgrade',version=1,engine=CURRENT,inputDigest=oldHash,files=len(files),
                checkpoint=sha(save.read_bytes()) if save else None,operations=reasons,
                writes={k:sha(v) for k,v in edits.items()})
    report['plan']=sha(encode(report))
    return report,files,edits


def publish(project,save,destination,expected):
    home=project.parent
    if destination.exists() or destination.is_relative_to(home) or home.is_relative_to(destination):
        raise ValueError('A new sibling output is required')
    report,files,edits=plan(project,save)
    if expected!=report['plan']:raise ValueError('Source or migration plan changed. Preview again.')
    scratch=destination.with_name('.upgrade-'+uuid.uuid4().hex)
    scratch.mkdir(parents=True)
    try:
        for key in sorted(set(files)|set(edits)):
            out=scratch/key
            out.parent.mkdir(exist_ok=True,parents=True)
            if key in edits:
                if key in files and sha((home/key).read_bytes())!=files[key]:
                    raise ValueError('Input changed during migration '+key)
                out.write_bytes(edits[key])
                checksum=sha(edits[key])
            else:
                shutil.copy2(home/key,out)
                checksum=files[key]
            with out.open('rb') as src:
                if hashlib.file_digest(src,'sha256').hexdigest()!=checksum:
                    raise ValueError('Content changed while copying '+key)
        # Publish the receipt with the project, after every staged file passed readback.
        (scratch/'Migration').mkdir(exist_ok=True)
        (scratch/'Migration/receipt.json').write_bytes(encode(report))
        if destination.exists():raise FileExistsError(destination)
        scratch.rename(destination)
    except BaseException:
        if scratch.exists() and scratch.resolve().parent==destination.parent and not scratch.is_symlink():
            shutil.rmtree(scratch)
        raise
    return report


if __name__=='__main__':
    args=argparse.ArgumentParser(description=__doc__)
    args.add_argument('--project',type=Path,required=True)
    args.add_argument('--save',type=Path)
    args.add_argument('--destination',type=Path)
    args.add_argument('--expect-plan')
    opt=args.parse_args()
    project=opt.project.resolve(strict=True)
    if opt.destination:
        result=publish(project,opt.save,opt.destination.resolve(),opt.expect_plan)
    else:
        result=plan(project,opt.save)[0]
    print(json.dumps(result,ensure_ascii=False))
