"""Summarize the same positions in each lap, retaining outliers from start through teardown."""
from pathlib import Path
import argparse,json,statistics
from PrepareArt import digest,write_json

def read(path):return json.loads(path.read_bytes())
import csv,re,bisect
from BenchmarkCadence import distribution

def qtile(values,fract):
    s=sorted(values)
    return s[round((len(s)-1)*fract)]

def summarize(folder,stage):
    r=read(folder/'result.json')
    assert digest(stage/'Manifest.json')==r['package'] and digest(stage/'AntRuntime.exe')==r['player']
    assert r['orders']=={k:24 for k in ('orders','delivered','collected','completed')}
    assert r['regions']['failures']==0 and r['regions']['unloads']>=24
    ledger=r['presentation']['events']
    for k in ('TicketIssued','ShowStarted','ShowCompleted','TrainWhistle','PhotoShutter','FrameRequested',
        'CoffeePoured','CoffeeOrdered','TrayRemoved','BoothSeated','BoothLeft','CoffeeCollected','TrayServed'):
        assert ledger[k]==24,(k,ledger[k])
    photos=list((folder/'Photos').glob('*.bmp'))
    assert len(photos)==24
    assert all(x.stat().st_size==54+1920*1080*4 for x in photos)
    lines=(folder/'player.log').read_text(encoding='utf8',errors='replace')
    assert 'EndPlay success=true'in lines and 'Checkpoint step='not in lines
    walk=read(folder/'walk.json')
    ways=walk['waypoints']
    labels={row['endStep']:row['name']for row in ways}
    labels_order=sorted(labels)
    rows=list(csv.DictReader((folder/'frames.csv').open()))
    assert len(rows)==r['presented']==r['fixedSteps']==labels_order[-1]
    assert all(int(row['frame'])==i for i,row in enumerate(rows,1))
    # The 60 Hz fixed tick walk sends exactly one simulation input per present.
    elapsed=[int(row['elapsed_us'])for row in rows]
    deadlines=[int(row['interval_us'])for row in rows[1:]]
    assert all(v>0 for v in deadlines)
    assert elapsed[-1]>=1_800_000_000
    def event(frame):return labels[labels_order[bisect.bisect_left(labels_order,frame)]]
    raw=[(int(row['frame']),int(row['interval_us']))for row in rows[1:]]
    slow=[dict(frame=f,ms=t/1e3,into=event(f),exact=f in labels,seconds=elapsed[f-1]/1e6)for f,t in raw if t>50000]
    commits=[dict(request=int(s),done=int(c),writeMs=float(ms))for s,c,ms in re.findall(
        r'Committed snapshot step=(\d+) completed=(\d+) writeMs=([\d.e+-]+)',lines)]
    if commits:
        assert len(commits)==96 and [c['request'] for c in commits]==sorted(c['request']for c in commits)
        assert all(c['done']>=c['request']for c in commits)
    actions=['Order','Delivery','Coffee','Clear table','Photograph','Pass hotel','Matinee']
    bins={k:[int(rows[f-1]['interval_us'])for f,v in labels.items()if v[3:]==k] for k in actions}
    assert all(len(a)==24 for a in bins.values())
    mem=list(csv.DictReader((folder/'memory.csv').open()))
    assert len(mem)>350
    bylap=[]
    for j,lap in enumerate(r['laps']):
        window=[int(row['interval_us'])for row in rows[max(lap['beginStep'],1):lap['endStep']]]
        section=distribution(window)
        section.update(lap=j+1,first=lap['beginStep'],last=lap['endStep'],metres=round(lap['meters'],3))
        bylap.append(section)
    def memory_summary(arr):
        result={}
        for k in ('privateBytes','workingBytes','peakWorkingBytes','peakCommitBytes','handles'):
            data=[int(r[k]) for r in arr]
            result[k]=dict(min=min(data),max=max(data),p50=statistics.median(data))
        return result
    active=[r for r in mem if float(r['seconds'])>90]
    stats=dict(samples=len(mem),periodSec=5,session=memory_summary(active),
        firstFiveMinutesAfterFirstLap=memory_summary(active[:60]),lastFiveMinutes=memory_summary(active[-60:]))
    return dict(stage=r['package'],player=r['player'],duration=elapsed[-1]/1e6,realSeconds=r['wallSeconds'],
        gameTime=r['fixedSteps']/60,io=commits,totalMeters=sum(x['meters']for x in r['laps']),
        presents=len(rows),pacing=distribution(deadlines),inputByAction={k:distribution(a)for k,a in bins.items()},
        walkSteps=len(ways),laps=bylap,receipts=ledger,photos=len(photos),memory=stats,regions=r['regions'],
        slow=slow,logs={name:digest(folder/name)for name in ('player.log','walk.json','memory.csv','frames.csv','journeys.json','slot.json')})


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--stage',type=Path,required=True)
    parser.add_argument('--work',type=Path,required=True,help="Completed 24-lap NightShift --play directory")
    args=parser.parse_args()
    report=summarize(args.work,args.stage)
    write_json(args.work/'endurance.json',report)
    print(report['stage'][:12],report['duration'],report['pacing'],len(report['io']))
