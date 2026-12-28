"""Drive town activities only through player movement, E, live ray tests and regular saves."""
from pathlib import Path
from collections import Counter
import json,argparse,sys,shutil,struct,subprocess
from PrepareArt import background_player,hidden_process,environment,run,digest,write_json
from VerifyTown import runtime_result


def read(path):return json.loads(path.read_bytes())


class Routes:
    def __init__(self,stage):
        self.stage=stage
        self.manifest=read(stage/'Manifest.json')
        self.actors={}
        self.regions={}
        for item in self.manifest['Assets']:
            if item['Type']!='Scene':continue
            scene=read(stage/item['File']['Path'])
            self.actors.update({a['Label']:a['Id']for a in scene['Actors']})
            self.regions[Path(item['LogicalPath']).stem]=item['Id']
        self.main=read(stage/'Game/Tours/MainWalk.json')['Waypoints']

    def route(self,mode):
        pts=[]
        def point(name,feet,actor=None,event=None,save=False,aim=None,**options):
            row=dict(Name=name,Feet=list(feet),TimeoutSeconds=22,Radius=.135,HeightTolerance=.241,**options)
            if actor:row.update(Interact=True,InteractActor=self.actors[actor])
            if event:row.update(ExpectEvent=dict(Name=event))
            if save:row.update(Checkpoint='save')
            if aim:row['LookAt']=list(aim)
            pts.append(row)
        entry=[3.76,14.02,.001];seat=[4.944,12.412,.001];aisle=[3.18,12.476,.001]
        tray=[4.191,11.077,1.023]
        booth='Redbird window booth'
        if mode=='show':
            pts.extend(self.main[:3])
            point('Collect a theatre ticket',[-14.41,-1.979,.001],'Tess','TicketIssued')
            point('Pass the ticket island',[-16.294,-2.021,.001])
            point('Approach the mechanical stage',[-17.434,.008,.001])
            point('Punch one ticket',[-17.434,.008,.001],'Night Train case','ShowStarted')
            point('Watch the night train',[-17.434,.008,.001],event='ShowCompleted',aim=[-19.543,0,1.702])
            point('No repeat on the same ticket',[-17.434,.008,.001],'Night Train case','AdmissionRequired')
            point('Pass the ticket island on return',[-16.348,-2.021,.001])
            point('Cross the carpet',[-13.118,-2.16,.021])
            point('Leave the cinema',[-11.519,-2.158,.021])
        elif mode=='photo':
            pts.extend(self.main[5:8])
            point('Walk to the bakery',[-.976,1.363,.021])
            point('Approach the west shop',[-1.061,-4.50,.021])
            point('Meet June',[-1.391,-7.393,.021],'June','FrameRequested')
            point('Stay for the exposure',[-1.391,-7.393,.021],event='PhotoShutter',aim=[-.661,-8.266,1.568])
        else:
            if mode not in ('resume','return','resume-ready','resume-drink'):
                pts.extend(self.main[5:11])
                point('Place the order',entry,'Nora','CoffeeOrdered',True)
                if mode=='order':return pts
            if mode in ('resume','return'):
                point('Restore order at the counter',entry,Checkpoint='restore')
            if mode=='return':
                # The side passage and main street take the order outside
                # Redbird's unload radius. Retrace it with no warp or reload.
                for i,p in enumerate([(1.23,14,.0),(-1.151,14,.021),(-1.221,8.5,.021),
                    (-6.52,8.5,-.12),(-6.52,-5.6,-.12),(-6.52,-19.612,-.12)]):
                    point('Leave district '+str(i),p)
                for i,p in enumerate([(-6.52,-5.6,-.12),(-6.52,8.5,-.12),(-1.221,8.5,.021),(-1.151,14,.021),
                    (1.23,14,.0),entry]):
                    point('Return to Redbird '+str(i),p)
                return pts
            if mode=='obstruct':
                point('Pause in the service aisle',aisle,event='YieldingAisle')
                point('Free the service aisle',[3.87,13.595,.001],event='AisleClear')
            if mode in ('resume-ready','resume-drink'):
                point('Restore at the occupied booth',seat,Checkpoint='restore')
            else:
                point('Reach the booth',seat)
                point('Sit facing the place setting',seat,booth,'BoothSeated')
                point('Wait for the plate to settle',seat,event='TrayServed',aim=tray)
                if mode=='ready':return pts
            if mode!='resume-drink':
                point('Accept the two coffees',seat,booth,'CoffeeCollected',True,aim=tray)
                if mode=='drink':return pts
            point('Watch the tray leave',seat,event='TrayRemoved',aim=tray)
            point('Wait for service to reset',seat,event='CoffeeComplete',aim=[3.761,12.368,1.421])
            point('Stand and walk into the aisle',[5.134,13.991,.001])
        return pts


def play(stage,work,mode,backend='null',preset='afternoon',resume=None,replay=False,captures=(),wait=True):
    work.mkdir(parents=True,exist_ok=False)
    routes=Routes(stage)
    points=routes.route(mode)
    path=work/'route.json'
    write_json(path,dict(Version=1,Waypoints=points))
    report=work/'walk.json';slot=work/'player.save.json'
    log=work/'console.log'
    args=[stage/'AntRuntime.exe','--rhi='+backend,'--render-hz=60','--log='+str(work/'player.log'),
          '--resolution=1920x1080','--lighting-preset='+preset,'--save='+str(slot),
          '--walk-route='+str(path),'--walk-report='+str(report)]
    if wait:args.append('--wait-regions')
    if backend=='null':args.extend(['--gi=off','--vt=off','--vsm=off','--vg=off'])
    else:args.extend(['--render-hidden','--frames=20000','--timings='+str(work/'timing.json')])
    if resume:
        shutil.copyfile(resume,slot)
        args.append('--resume')
    if captures:
        args[args.index('--frames=20000')]='--frames='+str(max(captures))
        args.extend(['--frame-capture='+str(work/'scene.ppm'),'--capture-frames='+','.join(map(str,captures))])
    if replay:args.append('--record='+str(work/'actions.json'))
    env=environment(work)
    with log.open('wb')as out:
        result=subprocess.run(background_player(args),cwd=work,env=env,stdout=out,stderr=subprocess.STDOUT,**hidden_process())
    if not report.exists():raise RuntimeError(log.read_text(encoding='utf8')[-460:])
    data=read(report)
    rows=data['waypoints']
    if result.returncode or not data['complete'] or data['completed']!=len(points):
        raise RuntimeError((data['error'],rows[-1] if rows else 'no walk report'))
    rr=runtime_result(log)
    if not rr['success']or rr['additiveRegions']['failures']or not all(w['grounded'] for w in rows):
        raise ValueError('Unstable player travel')
    events=rr['gameplay']['events']
    totals=Counter(e['name']for e in events)
    if totals['ResidentAnimationMissing']:raise ValueError('Unresolved animation')
    details=dict(package=digest(stage/'Manifest.json'),player=digest(stage/'AntRuntime.exe'),camera=preset,
        route=digest(path),walk=digest(report),backend=backend,waypoints=len(rows),events=totals,
        restored=rr['gameplay']['restored'],frames=rr['presented'],lastStep=rows[-1]['endStep'],
        activeRegions=rr['additiveRegions'],cues=rr.get('presentation',{}))
    if slot.is_file():
        save=read(slot)
        details['numbers']={k:v for k,v in save['numbers'].items() if k.startswith('alder/diner/')}
        details['save']=digest(slot)
        details['seated']=save['state'].get('alder/diner/boothOccupied',False)
    if mode=='show':
        assert all(totals[name]==1 for name in ('TicketIssued','ShowStarted','TrainWhistle','ShowCompleted','AdmissionRequired'))
    if mode=='photo':
        assert totals['PhotoShutter']==1
        if backend!='null':
            file,=(work/'Photos').glob('*.bmp')
            with file.open('rb')as f:
                header=f.read(54)
                assert header[:2]==b'BM' and file.stat().st_size==struct.unpack_from('<I',header,2)[0]
                assert struct.unpack_from('<ii',header,18)==(1920,-1080)
                buf=f.read()
                assert len(set(buf[::257]))>75
            details['print']=dict(name=file.name,digest=digest(file))
    if mode=='obstruct':
        assert totals['YieldingAisle']>=1 and totals['AisleClear']>=1
    if mode=='return':
        key=routes.regions['DinerInterior']
        assert any(key not in a['activeRegions']for a in rows)
        assert key in rows[-1]['activeRegions'] and totals['CoffeeResumed']>=2 and totals['CoffeeOrdered']==0
    if mode in ('full','obstruct','resume','resume-ready','resume-drink'):
        assert totals['CoffeeCollected']==int(mode!='resume-drink') and totals['CoffeeComplete']==1
        assert totals['TrayRemoved']==1 and totals['TrayServed']==int(mode not in ('resume-ready','resume-drink'))
        assert totals['CoffeeOrdered']==int(mode in ('full','obstruct'))
    if resume:assert details['restored']
    write_json(work/'proof.json',details)
    print(backend,mode,len(rows),rows[-1]['endStep'],[(n,t)for n,t in totals.items()if n.startswith('Coffee')],flush=True)
    return details


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--stage',type=Path,required=True)
    parser.add_argument('--work',type=Path,required=True)
    parser.add_argument('--backend',choices=['null','d3d12'],default='null')
    parser.add_argument('--modes',nargs='+',default=['order','full','ready','drink','resume','resume-ready','resume-drink',
            'obstruct','show','photo','return'])
    parser.add_argument('--preset',choices=['afternoon','blue-hour'],default='afternoon')
    parser.add_argument('--record',action='store_true')
    parser.add_argument('--async-streaming',action='store_true')
    args=parser.parse_args()
    folder=args.work.resolve()
    restore={'resume':'order','resume-ready':'ready','resume-drink':'drink','return':'order'}
    failures=[]
    for mode in args.modes:
        sub=folder/mode
        if (sub/'proof.json').exists():raise ValueError('Use a fresh directory')
        try:
            source=folder/restore[mode]/'player.save.json' if mode in restore else None
            play(args.stage.resolve(),sub,mode,args.backend,args.preset,source,args.record,wait=not args.async_streaming)
        except Exception as e:
            print(mode,repr(e)[:357],flush=True)
            failures.append(mode)
    if failures:raise RuntimeError(failures)

