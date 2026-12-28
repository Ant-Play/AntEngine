"""Exercise the editor protocol on isolated scene files with immutable shared mesh inputs."""
import argparse
import json
import os
import shutil
import subprocess
import time
from pathlib import Path

from PrepareArt import SAMPLE, digest, environment, hidden_process, write_json
from BuildTown import tools_in, json_output


def check(ok, why):
    if not ok:
        raise ValueError(why)


def copy_project(folder):
    target=folder/'Project'
    target.mkdir()
    for f in ('AlderCreek.antproject','AlderCreek.antcook'):
        shutil.copy2(SAMPLE/f,target/f)
    for name in ['Config','Game','Shaders','Content']:
        def isolated(src,dst):
            path=Path(src).relative_to(SAMPLE)
            if path.parts[:2]==('Content','Imported') and path.suffix in ('.antmesh','.anttex','.antheight'):
                os.link(src,dst)
                return dst
            return shutil.copy2(src,dst)
        shutil.copytree(SAMPLE/name,target/name,copy_function=isolated,
                        ignore=shutil.ignore_patterns('__pycache__','bin','obj'))
    return target/'AlderCreek.antproject'


def verify(tool_root,folder):
    folder.mkdir(exist_ok=False,parents=True)
    project=copy_project(folder)
    editor=tools_in(tool_root,'AntEditor')
    env=environment(folder)
    evidence=dict(editor=digest(editor),operations=[])
    scene='asset://Game/Scenes/DinerInterior.antscene'
    scene_file=project.parent/'Content/Scenes/DinerInterior.antscene'

    def invoke(label,batch=None,ok=True):
        request=folder/(label+'.request.json')
        reply=folder/(label+'.json')
        command=[editor,'--scene-command-schema']
        if batch:
            write_json(request,batch)
            command=[editor,'--project',project,'--scene-commands',request]
        start=time.perf_counter()
        with reply.open('wb') as log:
            status=subprocess.run(command,cwd=folder,stdout=log,stderr=subprocess.STDOUT,
                                  env=env,**hidden_process()).returncode
        report=json_output(reply)
        check((status==0)==ok and report.get('ok',ok)==ok, str(report.get('error',report))[:440])
        row=dict(name=label,elapsedMs=(time.perf_counter()-start)*1000,status=status,
                 report=digest(reply),scene=digest(scene_file))
        evidence['operations'].append(row)
        write_json(folder/'proof.json',evidence)
        print(label,status,round(row['elapsedMs'],1),flush=True)
        return report

    def preview(commands):
        return dict(version=2,mode='preview',scene=scene,save=True,commands=commands)

    def commit(batch,version):
        return dict(batch,mode='commit',expectedDocumentVersion=version['documentVersion'],
                    expectedDiskFingerprint=version['diskFingerprint'])

    before=digest(scene_file)
    schema=invoke('schema')
    check('replace-references' in json.dumps(schema),'capabilities incomplete')
    info=invoke('query',preview([dict(op=k) for k in ['types','managed-types','assets','list','references']]))
    assets=info['results'][2]['assets']
    refs=info['results'][4]['references']
    def unique(pattern,kind):
        entries=[r['path'] for r in assets if pattern in r['path'] and r['path'].endswith(kind)]
        check(len(entries)==1,str(entries[:4]))
        return entries[0]
    source=unique('/Receiving/Valley','antmesh')
    target=unique('/Receiving/Freight','antmesh')
    material=next(a['path'] for a in assets if '/Receiving/' in a['path'] and a['path'].endswith('antmat'))
    selected=[r for r in refs if r['path']==source]
    check(len(selected)==3,'incorrect references before editing')
    batch=preview([{'op':'replace-references','from':source,'to':target},
                   dict(op='set-property',target=selected[0]['target'],name='Material',value=material)])
    dry=invoke('preview',batch)
    check(digest(scene_file)==before and len(dry['results'][0]['references'])==3,'preview mutated the scene')
    failed=commit(batch,dry)
    failed['commands']=batch['commands']+[dict(op='rename-actor',target='00000000-0000-0000-0000-000000000111',label='Absent')]
    error=invoke('rollback',failed,False)
    check(digest(scene_file)==before,'failed batch wrote the scene')
    changed=invoke('commit',commit(batch,dry))
    check(digest(scene_file)!=before,'no saved changes')
    stale=invoke('conflict',commit(batch,dry),False)
    check('version_conflict' in json.dumps(stale),'stale commit was not rejected')
    after=invoke('reopen',preview([dict(op='references',value=target),dict(op='references',value=material)]))
    check(len(after['results'][0]['references'])==4 and len(after['results'][1]['references'])>=1,
          'changed references did not survive reopening')
    check(changed['documentVersion']==after['documentVersion'],'document fingerprint drift')
    check(digest(SAMPLE/'Content/Scenes/DinerInterior.antscene')==before,'original document changed')
    evidence.update(verified=True,affected=selected,oldAsset=source,newAsset=target,material=material,
                    conflict=stale.get('error'),failure=error.get('error'),changes=dry['changes'])
    write_json(folder/'proof.json',evidence)


if __name__=='__main__':
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--tools',type=Path,required=True)
    ap.add_argument('--work',type=Path,required=True)
    args=ap.parse_args()
    verify(args.tools.resolve(strict=True),args.work.resolve())
