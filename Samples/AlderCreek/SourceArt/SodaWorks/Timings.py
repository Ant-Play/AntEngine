"""Measure the same nine positions without capture or frame pacing. Alternate order for the second pair."""
from pathlib import Path
import argparse
import statistics

from Views import cameras, route_key, digest, run, environment, write_json, runtime_result, json


def measure(stage, folder, route, count):
    folder.mkdir(parents=True, exist_ok=False)
    write_json(folder/'settings.json',dict(version=1,volume=0))
    run([stage/'AntRuntime.exe','--rhi=d3d12','--render-hidden','--resolution=1920x1080',
         '--uncapped','--wait-regions','--photo-mode','--lighting-preset=afternoon',
         '--region-route='+str(route),'--frames='+str(count),'--timings='+str(folder/'timing.json'),
         '--log='+str(folder/'engine.log'),'--save='+str(folder/'private.json')],
        folder/'stdout.log',folder,environment(folder))
    result = runtime_result(folder/'stdout.log')
    data = json.loads((folder/'timing.json').read_bytes())
    if (not data['success'] or not result['success'] or result['presented']!=count
            or result['additiveRegions']['failures']):
        raise RuntimeError('Incomplete test '+str(folder))
    stats = data['overall']
    metrics = {key:stats['metrics'][key] for key in ('presentInterval','gpuFrame','cpuCriticalToSubmit')}
    hits = {k:stats['gpuPasses'][k]['p50Ms'] for k in stats['gpuPasses']}
    return dict(adapter=data['adapter'],manifest=digest(stage/'Manifest.json'),frames=count,
                metrics=metrics,localBytes=stats['dxgiMemory']['peakLocalBytes'],
                gpuPassP50=hits,route=digest(route),trace=digest(folder/'timing.json'))


def check(old, new, work, hold):
    route = work/'tour.json'
    keys = []
    for i,(eye,look,fov) in enumerate(cameras().values(),1):
        for t in ((i-1)*hold+1,i*hold):
            keys.append(dict(route_key(t,eye,look),FovY=fov))
    write_json(route,dict(Version=1,Keys=keys))
    runs = {'original':[], 'revised':[]}
    for i,(label,path) in enumerate([('original',old),('revised',new),('revised',new),('original',old)]):
        sample=measure(path,work/(str(i)+'-'+label),route,t)
        runs[label].append(sample)
        print(label,sample['metrics']['presentInterval'],flush=True)
    report = {}
    for label,pair in runs.items():
        report[label]={k:{stat:round(statistics.mean(r['metrics'][k][stat] for r in pair),3)
                         for stat in ('p50Ms','p95Ms','p99Ms')} for k in pair[0]['metrics']}
    write_json(work/'performance.json',dict(samples=runs,meanOfRunPercentiles=report))


if __name__=='__main__':
    p=argparse.ArgumentParser()
    p.add_argument('original',type=Path)
    p.add_argument('revised',type=Path)
    p.add_argument('work',type=Path)
    p.add_argument('--hold',type=int,default=90)
    args=p.parse_args()
    check(args.original.resolve(strict=True),args.revised.resolve(strict=True),args.work.resolve(),args.hold)
