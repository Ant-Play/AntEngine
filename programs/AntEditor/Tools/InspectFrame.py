"""Join AntRuntime captures without comparing absolute CPU and GPU timestamps."""
import argparse
from collections import defaultdict,Counter
import hashlib
import json
from pathlib import Path


def read(path):
    return json.loads(path.read_bytes())


def digest(path):
    with path.open('rb') as src:
        return hashlib.file_digest(src,'sha256').hexdigest()


def inspect(timing,stage,frame=None,subject=None,asset=None):
    data=read(timing)
    stage=stage.resolve(strict=True)
    manifest=read(stage/'Manifest.json')
    captured=Path(data['manifest'])
    # Older captures name the manifest but do not carry its digest. Fail closed if it
    # is missing, even if an unrelated project uses exactly the same executable.
    identity=data.get('manifestSha256') or (digest(captured) if captured.is_file() else '')
    if not identity or identity!=digest(stage/'Manifest.json'):
        raise ValueError('The captured manifest is missing or different')
    if (not data.get('success') or manifest['Executable']['Sha256']!=data.get('executableSha256') or
            manifest.get('ShaderArtifact',{}).get('Sha256','')!=data.get('shaderSha256') or
            read(stage/'Runtime.antproject')['Manifest']['Sha256']!=digest(stage/'Manifest.json')):
        raise ValueError('Capture and runtime identities do not match')
    def slices(track):
        result=defaultdict(list)
        for span in read(Path(str(timing)+'.'+track+'.trace.json'))['traceEvents']:
            if span.get('ph')!='X' or span.get('dur',0)<0:continue
            args=span['args']
            result[args['frame'],args['fence']].append((span['name'],round(span['dur']/1000,6)))
        return result
    cpu,gpu=slices('cpu'),slices('gpu')
    rows=data['renderFeatures']['frames']
    if not frame:
        # Include the cold-start frame only on an explicit request.
        warmup=data['mode']['warmupFrames']
        candidates=[r for r in rows if r['frame']>warmup and (r['frame'],r['submittedFence']) in cpu]
        if not candidates:raise ValueError('No post-warmup CPU samples. Specify --frame.')
        frame=max(candidates,key=lambda r:dict(cpu[r['frame'],r['submittedFence']]).get('RuntimeFrame',0))['frame']
    row=next((r for r in rows if r['frame']==frame),None)
    if not row:raise ValueError('Frame is outside the retained trace window')
    key=(frame,row['submittedFence'])
    def spans(items,exclude):
        return [dict(stage=name,ms=duration) for name,duration in
                sorted(items,key=lambda r:-r[1]) if name!=exclude][:8]
    if key not in cpu:raise ValueError('Missing exact frame and submission fence in the CPU trace')
    waiting=row['acquireWaitFence']
    cause=next((k for k in gpu if k[1]==waiting),None) if waiting else None
    assets={v['Id']:v for v in manifest['Assets']}
    by_path={v['LogicalPath']:v['Id'] for v in assets.values()}
    focus=set()
    selected=by_path.get(asset,asset)
    if selected:
        if selected not in assets:raise ValueError('Asset is absent from this build')
        focus.add(selected)
    subjects={subject} if subject else {e['subject'] for e in row['events'] if e['subject']}
    actors=[]
    dependents=defaultdict(set)
    for uid,entry in assets.items():
        for dep in entry['Dependencies']:dependents[dep].add(uid)
    affected=set(focus)
    queue=list(affected)
    while queue:
        for parent in dependents[queue.pop()]:
            if parent not in affected:
                affected.add(parent)
                queue.append(parent)
    for item in assets.values():
        if item['Type']!='Scene':continue
        file=(stage/item['File']['Path']).resolve(strict=True)
        if not file.is_relative_to(stage) or digest(file)!=item['File']['Sha256']:
            raise ValueError('Scene identity mismatch')
        for actor in read(file)['Actors']:
            refs=defaultdict(list)
            for c in actor['Components']:
                for prop in c['Properties']:
                    if prop['Type']!='AssetReference' or not isinstance(prop['Value'],str):continue
                    text=prop['Value']
                    path=by_path.get(text)
                    if not path and text: path=next((u for u in assets if u in text),None)
                    if path:refs[path].append(dict(component=c['Id'],field=prop['Name'],asset=path))
            if actor['Id'] in subjects or set(refs)&affected:
                actors.append(dict(scene=item['LogicalPath'],actor=actor['Id'],label=actor['Label'],
                                   references=[r for k,items in refs.items() if not selected or k in affected for r in items]))
                if actor['Id'] in subjects:focus.update(refs)
    if subject and not actors:raise ValueError('No matching authored actor')
    queue=list(focus)
    while queue:
        for uid in assets[queue.pop()]['Dependencies']:
            if uid not in focus:
                focus.add(uid)
                queue.append(uid)
    stream=data['assetStreamEvents']
    if not focus:
        focus={r['asset'] for r in stream if r['frameCollected']==frame and r['asset'] in assets}
    groups=defaultdict(list)
    for event in stream:
        if event['asset'] in focus:groups[event['asset']].append(event)
    summaries=[]
    for uid in sorted(focus):
        io=groups[uid]
        stages,here=Counter(),Counter()
        requests=set()
        for e in io:
            stages[e['stage']]+=e['durationUs']
            if e['frameCollected']==frame:
                here[e['stage']]+=e['durationUs']
                requests.add(e['ticket'])
        summaries.append(dict(id=uid,path=assets[uid]['LogicalPath'],type=assets[uid]['Type'],
                              requestsCollectedHere=sorted(requests),collectedHereUs=dict(here),
                              requestIds=sorted({e['ticket'] for e in io}),workIds=sorted({e['work'] for e in io}),
                              collected=sorted({e['frameCollected'] for e in io}),stageUs=dict(stages)))
    summaries.sort(key=lambda x:(sum(x['collectedHereUs'].values()),sum(x['stageUs'].values())),reverse=True)
    record=dict(format='AntFrame',version=1,manifest=digest(stage/'Manifest.json'),runtime=data['executableSha256'],
                frame=frame,fence=key[1],scene=row['scene'],firstStep=row['firstStep'],lastStep=row['lastStep'],
                controls=row['lastAction'],events=row['events'],omittedEvents=row['omittedEvents'],
                cpu=spans(cpu[key],'RuntimeFrame'),cpuFrameMs=dict(cpu[key]).get('RuntimeFrame'),
                gpu=spans(gpu[key],'Frame'),gpuFrameMs=dict(gpu[key]).get('Frame'),
                acquireWaitFence=waiting,acquireWaitMs=row['fenceWaitMs'],presentApiMs=row['presentMs'],
                waitedGpuFrame=cause[0] if cause else None,waitedPasses=spans(gpu[cause],'Frame') if cause else [],
                objects=actors,resources=summaries,lostStreamEvents=data['droppedAssetStreamEvents'],
                sourcePaths=data['sourcePaths'],trace=digest(timing))
    # IO collection can occur after the work. Never turn a shared ticket into a time attribution.
    record['lines']=[f'Frame {frame}    Fence {key[1]}    Step {row["lastStep"]}',
        f'CPU {record["cpuFrameMs"]} ms    GPU {record["gpuFrameMs"]} ms    Present {row["presentMs"]:.3f} ms',
        f'Acquire {row["fenceWaitMs"]:.3f} ms    Wait fence {waiting}    GPU frame {record["waitedGpuFrame"]}']
    for kind in ('cpu','gpu'):
        record['lines']+=[f'{kind.upper()}  {x["ms"]:.3f} ms  {x["stage"]}' for x in record[kind][:5]]
    record['lines'] += [f'Step {e["step"]}  {e["event"]}   {e["subject"]}' for e in row['events']]
    record['lines'] += [f'{v["type"]}  {v["path"]}  Collected read {v["collectedHereUs"].get("read",0)} us'
                        f'  Decode {v["collectedHereUs"].get("decode",0)} us  All reads {v["stageUs"].get("read",0)} us'
                        for v in summaries[:20]]
    return record


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--timings',type=Path,required=True)
    p.add_argument('--stage',type=Path,required=True)
    p.add_argument('--frame',type=int)
    p.add_argument('--actor')
    p.add_argument('--asset')
    p.add_argument('--output',type=Path,required=True)
    args=p.parse_args()
    data=inspect(args.timings.resolve(strict=True),args.stage.resolve(strict=True),args.frame,args.actor,args.asset)
    with args.output.open('x',encoding='utf-8') as target:
        json.dump(data,target,ensure_ascii=False,indent=2)
    print(json.dumps(dict(frame=data['frame'],fence=data['fence'],resources=len(data['resources']),
                          objects=len(data['objects']),gpuFrameMs=data['gpuFrameMs'])))
