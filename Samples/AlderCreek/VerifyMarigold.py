"""Walk through the active door and behind both bakery cases, then close it again."""
import argparse,json
from pathlib import Path
from PrepareArt import digest,write_json,environment,run
from VerifyTerrain import waypoint,checkpoint_start,execute
from VerifyTown import runtime_result


def inspect(stage,work,backend,lighting='afternoon'):
    work.mkdir(parents=True,exist_ok=False)
    contract=json.loads((stage/'Game/gameplay.json').read_bytes())['scenes'][0]
    manifest=json.loads((stage/'Manifest.json').read_bytes())
    startup=next(a for a in manifest['Assets'] if a['LogicalPath'].endswith('/Startup.antscene'))
    store=json.loads((stage/startup['File']['Path']).read_bytes())
    door=next(a['Id'] for a in store['Actors'] if a['Label']=='Marigold front door')
    outside=[-1.35,-.44,.021]
    def use(label,expect,pos):
        return waypoint(label,pos,Interact=True,InteractActor=door,ExpectEvent={'Name':'SwingDoor','Value':expect})
    route=work/'through.json'
    write_json(route,dict(Version=1,Waypoints=[
        waypoint('Approach Marigold',outside,Checkpoint='restore'),
        use('Push the entrance','open',outside),
        waypoint('Pass the saddle',[.53,-.388,.026]),waypoint('At the brass scale',[1.486,-.378,.026]),
        waypoint('Behind the east case',[1.277,1.864,.026]),
        waypoint('Pass the till',[1.392,-.22,.026]),
        waypoint('Leave clearance around the open leaf',[1.584,-.598,.026]),
        waypoint('Behind the west case',[1.648,-2.636,.026]),
        waypoint('Face the street',[1.601,-.385,.026]),
        waypoint('Return through door',[.117,-.413,.026]),
        waypoint('Step onto pavement',outside),use('Shut the door','closed',outside),
        waypoint('Walk to the west window',[-1.079,-2.27,.021])]))
    if backend=='null':
        code,walk=execute(stage,work,route,checkpoint_start(outside),contract,False)
    else:
        slot=work/'copy.save.json'
        write_json(slot,dict(version=4,scene=contract['id'],player=contract['player'],position=checkpoint_start(outside),
                             yaw=0,pitch=0,state={},regions=[],numbers={},references={},instances=[]))
        args=[stage/'AntRuntime.exe','--rhi=d3d12','--wait-regions','--render-hidden','--frames=1800','--resolution=1920x1080',
            '--walk-route='+str(route),'--walk-report='+str(work/'walk.json'),'--render-hz=60',
            '--log='+str(work/'player.log'),'--timings='+str(work/'timings.json'),'--lighting-preset='+lighting,
            '--save='+str(slot),'--resume']
        run(args,work/'console.log',work,environment(work))
        rr=runtime_result(work/'console.log')
        assert rr['success'] and rr['presented']>0
        walk=json.loads((work/'walk.json').read_bytes());code=0
    if code or not walk['complete'] or not all(k['grounded']for k in walk['waypoints']):
        raise RuntimeError((walk['error'],walk['waypoints'][-1]))
    write_json(work/'proof.json',dict(manifest=digest(stage/'Manifest.json'),actor=door,route=digest(route),
        walk=digest(work/'walk.json'),backend=backend,completed=walk['completed']))
    print(backend,lighting,walk['completed'],flush=True)


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--stage',type=Path,required=True)
    parser.add_argument('--work',type=Path,required=True)
    parser.add_argument('--backend',choices=('null','d3d12'),default='null')
    parser.add_argument('--preset',default='afternoon',choices=('afternoon','blue-hour'))
    args=parser.parse_args()
    inspect(args.stage.resolve(),args.work.resolve(),args.backend,args.preset)

