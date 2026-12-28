"""Repeat ticket, service, unload and shutter workflows at player speed with no teleports."""
import argparse,json,subprocess,time,sys
from pathlib import Path
from VerifyActivities import Routes
from PrepareArt import background_player,hidden_process,digest,write_json,environment
from VerifyTown import runtime_result


def build(stage,laps):
    r=Routes(stage)
    frames=[]
    for j in range(laps):
        def go(name,feet,actor='',event='',aim=None):
            step=dict(Name=f'{j+1:02} {name}',Feet=feet,Radius=.168,HeightTolerance=.242,TimeoutSeconds=29)
            if actor:step.update(Interact=True,InteractActor=r.actors[actor])
            if event:step['ExpectEvent']=dict(Name=event)
            if aim:step['LookAt']=aim
            frames.append(step)
        go('Forecourt',[-11.60,-2.12,.02])
        if not j:go('Enter theatre',[-11.60,-2.12,.02],'Orpheum entrance 2','SwingDoor')
        go('Entrance carpet',[-13.52,-2.14,.02])
        go('Admission',[-14.41,-1.979,.001],'Tess','TicketIssued')
        go('Ticket island',[-16.294,-2.021,.001])
        go('Matinee',[-17.434,.008,.001],'Night Train case','ShowCompleted')
        go('End of carpet',[-16.348,-2.021,.001])
        go('Threshold',[-13.118,-2.16,.021])
        go('South pavement',[-11.66,-2.158,.021])
        go('East curb',[-11.85,8.5,.021])
        go('Crossing',[-6.52,8.5,-.12])
        go('North curb',[-1.2,8.5,.02])
        go('Diner entrance',[-1.12,14,.02])
        if not j:go('Open diner',[-1.12,14,.02],'Redbird front door','SwingDoor')
        go('Welcome mat',[1.38,14,0])
        go('Order',[3.76,14.02,.001],'Nora','CoffeeOrdered')
        chair=[4.944,12.412,.001];tray=[4.191,11.077,1.023]
        go('Sit',chair,'Redbird window booth','BoothSeated')
        go('Delivery',chair,event='TrayServed',aim=tray)
        go('Coffee',chair,'Redbird window booth','CoffeeCollected',tray)
        go('Clear table',chair,event='CoffeeComplete',aim=[3.76,12.368,1.421])
        go('Stand up',[5.134,13.991,.001])
        go('Leave counter',[1.23,14,.001])
        go('Go outside',[-1.151,14,.021])
        go('East sidewalk',[-1.221,8.50,.021])
        if 'Alder Creek Electric 7' in r.actors:
            # Cross at the ramps and use the continuous south footway. The old
            # 42 m stretch along the middle of the road is now a single track.
            go('South curb',[-11.85,8.50,.021])
            go('Pass hotel',[-11.85,-19.612,.021])
            go('West crossing',[-11.85,-5.60,.021])
        else:
            go('Road',[-6.52,8.50,-.12])
            go('Pass hotel',[-6.52,-19.612,-.12])
            go('West crossing',[-6.52,-5.60,-.12])
        go('The print shop',[-1.041,-5.60,.021])
        go('Photograph',[-1.51,-7.74,.021],'June','PhotoShutter')
        go('West sidewalk',[-1.04,-5.6,.021])
        go('Return to Orpheum',[-11.63,-5.6,.021])
    if len(frames)>1024:raise ValueError('Walk route exceeds 1024 waypoints')
    return dict(Version=1,Waypoints=frames)


def check(stage,folder,requested,seconds):
    walk=json.loads((folder/'walk.json').read_bytes())
    if not walk['complete']:
        failed=walk['waypoints'][-1]
        raise ValueError((walk['error'],failed['name'],failed['feet'],failed['status']))
    rr=runtime_result(folder/'console.log')
    assert rr['success'] and not rr['additiveRegions']['failures']
    rows=walk['waypoints'];seen=[]
    for j in range(requested):
        laps=[r for r in rows if r['name'].startswith(f'{j+1:02} ')]
        assert len(laps)==29+(2 if j==0 else 0) and all(r['passed'] and r['grounded']for r in laps)
        assert all(sum(e['name']==key for r in laps for e in r['events'])==1 for key in (
            'TicketIssued','ShowCompleted','CoffeeOrdered','BoothSeated','TrayServed','CoffeeCollected','CoffeeComplete','PhotoShutter'))
        seen.append(dict(beginStep=laps[0]['startStep'],endStep=laps[-1]['endStep'],
            meters=sum(r['horizontalTravelMeters']for r in laps)))
    ledger=json.loads((folder/'slot.json').read_bytes())['numbers']
    counts={name:ledger['alder/diner/'+name]['value'] for name in ('orders','delivered','collected','completed')}
    assert set(counts.values())=={requested}
    assert ledger['alder/diner/stage']['value']==0
    result=dict(package=digest(stage/'Manifest.json'),player=digest(stage/'AntRuntime.exe'),wallSeconds=seconds,
        laps=seen,orders=counts,regions=rr['additiveRegions'],presentation=rr.get('presentation'),
        fixedSteps=rr['gameplay']['fixedSteps'],waypoints=len(rows),route=digest(folder/'journeys.json'),
        save=digest(folder/'slot.json'),walk=digest(folder/'walk.json'),presented=rr['presented'])
    write_json(folder/'result.json',result)
    return result


def observe_windows(proc,started,out):
    import ctypes as c
    from ctypes import wintypes as win
    class Memory(c.Structure):
        _fields_=[('size',win.DWORD),('faults',win.DWORD)]+[(name,c.c_size_t)for name in
            ('peakWorking','working','peakPaged','paged','peakNonpaged','nonpaged','commit','peakCommit','private')]
    core=c.WinDLL('kernel32',use_last_error=True)
    core.OpenProcess.argtypes=(win.DWORD,win.BOOL,win.DWORD);core.OpenProcess.restype=win.HANDLE
    core.CloseHandle.argtypes=(win.HANDLE,)
    core.K32GetProcessMemoryInfo.argtypes=(win.HANDLE,c.POINTER(Memory),win.DWORD)
    core.GetProcessHandleCount.argtypes=(win.HANDLE,c.POINTER(win.DWORD))
    user=c.WinDLL('user32',use_last_error=True)
    user.GetForegroundWindow.restype=win.HWND
    user.GetWindowThreadProcessId.argtypes=(win.HWND,c.POINTER(win.DWORD))
    user.IsWindowVisible.argtypes=(win.HWND,)
    user.EnumWindows.argtypes=(c.WINFUNCTYPE(win.BOOL,win.HWND,win.LPARAM),win.LPARAM)
    def belongs(hwnd):
        pid=win.DWORD()
        if hwnd:user.GetWindowThreadProcessId(hwnd,c.byref(pid))
        return pid.value==proc.pid
    visible=[]
    @c.WINFUNCTYPE(win.BOOL,win.HWND,win.LPARAM)
    def owned(hwnd,data):
        if belongs(hwnd) and user.IsWindowVisible(hwnd):visible.append(hwnd)
        return True
    handle=core.OpenProcess(0x410,False,proc.pid)
    if not handle:raise c.WinError(c.get_last_error())
    try:
        with out.open('w',encoding='utf8',newline='')as file:
            file.write('seconds,workingBytes,privateBytes,peakWorkingBytes,peakCommitBytes,handles,pageFaults,visibleWindows,foreground\n')
            while proc.poll() is None:
                visible.clear()
                user.EnumWindows(owned,0)
                foreground=belongs(user.GetForegroundWindow())
                counters=Memory();counters.size=c.sizeof(counters)
                count=win.DWORD()
                if core.K32GetProcessMemoryInfo(handle,c.byref(counters),counters.size) and core.GetProcessHandleCount(handle,c.byref(count)):
                    file.write(','.join(map(str,[round(time.monotonic()-started,3),counters.working,
                        counters.private,counters.peakWorking,counters.peakCommit,count.value,counters.faults,len(visible),int(foreground)]))+'\n')
                    file.flush()
                try:proc.wait(timeout=5.)
                except subprocess.TimeoutExpired:pass
        return proc.wait()
    finally:core.CloseHandle(handle)


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--stage',type=Path,required=True)
    parser.add_argument('--work',type=Path,required=True)
    parser.add_argument('--laps',type=int,default=2)
    parser.add_argument('--play',action='store_true')
    parser.add_argument('--silent',action='store_true',help='Mute only this isolated run')
    parser.add_argument('--wait-regions',action='store_true')
    parser.add_argument('--prepare-only',action='store_true')
    args=parser.parse_args()
    stage,folder=args.stage.resolve(),args.work.resolve()
    folder.mkdir(parents=True,exist_ok=False)
    if args.silent:write_json(folder/'settings.json',dict(version=1,volume=0))
    journeys=build(stage,args.laps)
    write_json(folder/'journeys.json',journeys)
    if args.prepare_only:return
    cmd=[stage/'AntRuntime.exe','--render-hz=60','--frames=300000','--resolution=1920x1080',
        '--walk-route='+str(folder/'journeys.json'),'--walk-report='+str(folder/'walk.json'),
        '--save='+str(folder/'slot.json'),'--log='+str(folder/'player.log')]
    if args.wait_regions:cmd+=['--wait-regions']
    if args.play:cmd+=['--rhi=d3d12','--render-hidden','--pace-render','--frame-times='+str(folder/'frames.csv')]
    else:cmd+=['--rhi=null','--gi=off','--vt=off','--vg=off','--vsm=off']
    cmd=background_player(cmd)
    write_json(folder/'arguments.json',cmd)
    t=time.monotonic()
    with (folder/'console.log').open('wb')as out:
        proc=subprocess.Popen(cmd,cwd=folder,env=environment(folder),stdout=out,stderr=subprocess.STDOUT,**hidden_process())
        write_json(folder/'pid.json',dict(player=proc.pid))
        try:
            if sys.platform=='win32':code=observe_windows(proc,t,folder/'memory.csv')
            else:code=proc.wait()
        finally:
            if proc.poll()is None:
                proc.terminate()
                proc.wait()
    elapsed=time.monotonic()-t
    if not (folder/'walk.json').exists():raise RuntimeError((code,(folder/'console.log').read_text(encoding='utf8')[-300:]))
    proof=check(stage,folder,args.laps,elapsed)
    assert code==0
    print('Complete',args.laps,proof['waypoints'],proof['fixedSteps'],round(elapsed,2),flush=True)


if __name__=='__main__':main()

