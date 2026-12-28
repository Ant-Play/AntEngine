"""Paired native D3D12 measurements for the shipped Alder Creek camera routes."""
import argparse
import json
import statistics
from pathlib import Path

import numpy as np

from PrepareArt import SAMPLE, digest, environment, run, write_json
from SourceArt.NativeResolution.Capture import CAMERAS
from TownLayout import route_key
from VerifyTown import path_for, ppm, runtime_result


VIEWS = {
    'receiving': dict(eye=[5.41,10.44,1.64],target=[5.18,14.44,.98],fovy=58),
    **{k:CAMERAS[k] for k in ('arrival','cinema','inside','parked','blades')},
}


def read(path):
    return json.loads(path.read_bytes())


def check(condition, reason):
    if not condition:
        raise ValueError(reason)


def cameras():
    keys = []
    for i, view in enumerate(VIEWS.values()):
        for frame in (64*i+1, 64*i+64):
            keys.append(dict(route_key(frame,view['eye'],view['target']),FovY=view['fovy']))
    return dict(Version=1,Keys=keys)


class Study:
    def __init__(self, stage, root, height):
        self.stage, self.root = stage.resolve(strict=True), root.resolve()
        self.root.mkdir(parents=True, exist_ok=False)
        self.height = height
        self.env = environment(self.root)
        self.manifest = digest(self.stage / 'Manifest.json')
        self.results = dict(stage=self.manifest, height=height, simulationHz=60, hidden=True,
                            warmup=120, measurements={}, comparisons={})
        self.route = SAMPLE/'Acceptance/TownCadenceCameras.json'
        self.views = self.root/'camera.json'
        write_json(self.views,cameras())

    def measure(self, label, *, capture=False, tiled=True, **fields):
        work = self.root / label
        work.mkdir()
        route = self.views if capture else self.route
        frames = read(route)['Keys'][-1]['Frame']
        write_json(work/'settings.json', dict(version=1,volume=0))
        write_json(work/'options.json', dict(Version=1,**fields))
        args = [self.stage/'AntRuntime.exe','--render-hidden','--rhi=d3d12','--wait-regions','--photo-mode',
                '--render-hz=60','--lighting-view=lit',f'--frames={frames}',
                f'--resolution={self.height*16//9}x{self.height}','--region-route='+str(route),
                '--render-overrides='+str(work/'options.json'),'--save='+str(work/'slot.json'),
                '--timings='+str(work/'timings.json'),'--log='+str(work/'player.log')]
        if capture:
            args += ['--frame-capture='+str(work/'town.ppm'),'--capture-frames='+
                     ','.join(str(i*64) for i in range(1,len(VIEWS)+1)), '--rhi-validation=required']
        env = dict(self.env, ANT_RENDER_DISABLE_LOCAL_LIGHT_GRID='0' if tiled else '1')
        run(args,work/'console.log',work,env)
        result = runtime_result(work/'console.log')
        timing = read(work/'timings.json')
        rows = timing['renderFeatures']['frames']
        check(result['success'] and timing['success'] and result['presented']==frames and len(rows)==frames
              and not timing['droppedAdditiveRegionChanges'] and
              not any(r['virtualResources']['streamFailedPages'] for r in rows), f'incomplete run {label}')
        check(Path(timing['manifest']).resolve()==self.stage/'Manifest.json' and
              digest(self.stage/'Manifest.json')==self.manifest and timing['mode']['warmupFrames']==120,
              'unexpected package or window')
        samples = rows[120:]
        mean = statistics.fmean
        def avg(key, field=None):
            return mean((r[field] if field else r)[key] for r in samples)
        stats = timing['overall']['metrics']
        summary = dict(frames=frames,route=digest(route),options=fields,lightGrid=tiled,
                       adapter=timing['adapter'],driver=timing['driver'],timings=digest(work/'timings.json'),
                       readback=capture,visible=avg('visiblePrimitives'),draws=avg('surfaceDrawCalls'),
                       groups=avg('instancedSurfaceDraws'),groupedSections=avg('instancedSurfaceObjects'),
                       nativeTriangles=avg('nonVirtualSurfaceTriangles'),
                       vgTriangles=avg('geometrySelectedTriangles','virtualResources'),
                       occludedTriangles=avg('geometryHiddenTriangles','virtualResources'),
                       lightCount=avg('directSubmitted','localLights'),
                       shadowFaces=avg('renderedFaces','localShadows'),
                       reusedFaces=avg('reusedFaces','localShadows'),
                       cost={} if capture else {k:stats[k] for k in
                             ('drawPacket','commandRecording','cpuCriticalToSubmit','gpuFrame','presentInterval')},
                       passes={} if capture else {k:v['meanMs'] for k,v in timing['overall']['gpuPasses'].items()})
        self.results['measurements'][label]=summary
        write_json(self.root/'study.json',self.results)
        print(label, 'draws',round(summary['draws'],1),'batched',round(summary['groupedSections'],1),flush=True)
        return summary

    def pair(self, name, **options):
        # Reverse the second pair. Use all post-warmup intervals including hitches.
        trials = {True:[],False:[]}
        for i,enabled in enumerate([False,True,True,False]):
            sample = self.measure(f'{name}-{i}',MeshInstancing=enabled,**options)
            trials[enabled].append(sample)
        def summarize(rows):
            mean = statistics.fmean
            return dict(draws=mean(r['draws'] for r in rows), triangles=mean(r['nativeTriangles'] for r in rows),
                        grouped=mean(r['groupedSections'] for r in rows),
                        **{k:mean(r['cost'][k]['meanMs'] for r in rows) for k in rows[0]['cost']})
        before,after = summarize(trials[False]),summarize(trials[True])
        check(after['draws'] < before['draws'] and before['grouped']==0 and after['grouped']>0, 'no instancing')
        self.results['comparisons'][name]=dict(off=before,on=after)
        write_json(self.root/'study.json',self.results)

    def compare(self, label, **options):
        self.measure(label,capture=True,**options)
        output={}
        for i,key in enumerate(VIEWS,1):
            def pixels(name):
                frame=path_for(self.root/name,64*i,len(VIEWS)*64)
                width,height,data=ppm(frame)
                check((width,height)==(self.height*16//9,self.height),'readback dimensions')
                return np.frombuffer(data,np.uint8).reshape(height,width,3).astype(np.int16)
            a,b=pixels('standard'),pixels(label)
            absolute=np.abs(a-b)
            peak=absolute.max(axis=2)
            output[key]=dict(mean=float(absolute.mean()),max=int(peak.max()),above8=int((peak>8).sum()),
                             above32=int((peak>32).sum()),pixels=int(peak.size))
        self.results['comparisons'][label]=output
        write_json(self.root/'study.json',self.results)


if __name__=='__main__':
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--stage',type=Path,required=True)
    ap.add_argument('--work',type=Path,required=True)
    ap.add_argument('--height',type=int,choices=(1080,1440,2160),default=1080)
    ap.add_argument('--study',choices=['cost','quality','lighting'],required=True)
    args=ap.parse_args()
    study=Study(args.stage,args.work,args.height)
    if args.study=='cost':
        study.pair('street')
        study.pair('direct',VirtualGeometry=False)
    elif args.study=='quality':
        study.measure('standard',capture=True)
        study.compare('separate',MeshInstancing=False)
        study.compare('unoccluded',GeometryOcclusion=False)
        study.compare('detail',GeometryPixelError=.7)
        study.compare('unbinned',tiled=False)
    else:
        for i,tiled in enumerate([True,False,False,True]):
            study.measure('lights-'+str(i),tiled=tiled)
