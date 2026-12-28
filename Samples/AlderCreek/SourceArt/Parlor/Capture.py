"""Capture or verify the six groups of Redbird lighting faces without editing the source project."""
import argparse
from pathlib import Path
import json
import shutil
import sys
from Lighting import DETAIL

source=Path(__file__).resolve().parents[2]
sys.path[:0]=[str(source/'SourceArt/Environment'),str(source)]
from CaptureBlock import INTERIORS,strip_receivers,shoot
from BuildTown import TownBuild
from PrepareArt import digest,write_json
from VerifyTown import path_for


def prepare(project,work):
    dest=work/'Project'
    if dest.is_relative_to(project/'Content') or dest.is_relative_to(project/'Game'):
        raise ValueError('Create the capture work directory outside project content')
    dest.mkdir(exist_ok=False,parents=True)
    for name in ('Config','Game','Shaders','Content'):
        shutil.copytree(project/name,dest/name)
    for name in ('AlderCreek.antproject','AlderCreek.antcook'):
        shutil.copyfile(project/name,dest/name)
    skip={a['AssetPath'] for f in (dest/'Content/Imported').glob('*/import.antimport.json')
          for a in json.loads(f.read_bytes())['Assets']
          if a['Key'].startswith(('mesh:street.auto.','mesh:silver.motors.','mesh:foundry.motors.'))}
    strip_receivers(dest,skip)
    for room in ('CinemaQuarter','DinerInterior'):
        path=dest/'Content/Scenes'/(room+'.antscene')
        data=json.loads(path.read_bytes())
        for a in data['Actors'][:]:
            if a['Label'] in ('Nora','June','Tess'):
                for c in a['Components']:
                    data['ComponentOrder'].remove(c['Id'])
                data['Actors'].remove(a)
        write_json(path,data)


def collect(work,verify_only):
    stage=digest(work/'Stage/Manifest.json')
    locations={'redbird':INTERIORS['redbird'],**{name:q[:3]for name,q in DETAIL.items()}}
    for preset in ('afternoon','blue-hour'):
        for name,eye in locations.items():
            directory=work/(name+'-'+preset)
            receipt=directory/'faces.json'
            if not verify_only and not receipt.is_file():
                directory.mkdir(exist_ok=False)
                write_json(directory/'settings.json',dict(version=1,volume=0))
                shoot(work,preset,name,eye)
            info=json.loads(receipt.read_bytes())
            hashes=[digest(path_for(directory,i*144,864))for i in range(1,7)]
            if info['manifest']!=stage or tuple(info['position'])!=tuple(eye) or info['frames']!=hashes:
                raise ValueError('Capture mismatch in '+str(directory))
            print(name,preset,'verified',flush=True)


if __name__=='__main__':
    parser=argparse.ArgumentParser()
    parser.add_argument('work',type=Path)
    parser.add_argument('--project',type=Path,default=source)
    choice=parser.add_mutually_exclusive_group(required=True)
    choice.add_argument('--tools',type=Path,help='Create a new static capture project, cook and render it')
    choice.add_argument('--resume',action='store_true',help='Collect missing views from the existing static stage')
    choice.add_argument('--verify-only',action='store_true')
    opt=parser.parse_args()
    root=opt.work.resolve()
    if opt.tools:
        prepare(opt.project.resolve(strict=True),root)
        TownBuild(opt.tools.resolve(strict=True),root,root/'exchange').stage(False)
    collect(root,opt.verify_only)
