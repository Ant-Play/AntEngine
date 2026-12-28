"""Drive the ordinary player through the receiving bay. No writes to the installation."""
import argparse
import json
import math
from pathlib import Path

from PrepareArt import digest, environment, run, write_json
from TownLayout import ant
from VerifyTown import runtime_result


def read(file):
    return json.loads(file.read_bytes())


def require(ok, reason):
    if not ok:
        raise ValueError(reason)


class Bay:
    def __init__(self, stage, work, gpu=False):
        self.stage = stage.resolve(strict=True)
        self.work = work.resolve()
        self.work.mkdir(parents=True, exist_ok=False)
        self.gpu = gpu
        self.env = environment(self.work)
        self.manifest = digest(self.stage / 'Manifest.json')
        self.game = read(stage / 'Game/gameplay.json')['scenes'][0]
        scenes = [a for a in read(stage / 'Manifest.json')['Assets'] if a['Type'] == 'Scene']
        scene = next(a for a in scenes if a['LogicalPath'].endswith('/DinerInterior.antscene'))
        data = read(stage / scene['File']['Path'])
        self.region = data['SceneId']
        self.actors, self.bodies = {}, {}
        for a in data['Actors']:
            if not a['Label'].startswith('Produce / '):
                continue
            key = a['Label'].split(' / ')[-1]
            self.actors[key] = a['Id']
            self.bodies[key] = next(c['Id'] for c in a['Components'] if c['Type'] == 'RigidBodyComponent')
        require(len(self.actors) == 13, 'Incomplete authored receiving bay')

    def start(self, feet):
        return dict(version=4, scene=self.game['id'], player=self.game['player'], position=ant(feet),
                    yaw=0, pitch=0, state={}, regions=[self.region], numbers={}, references={}, instances=[])

    def player(self, name, checkpoint, *, points=None, replay=None, hz=60, frames=None, extra=()):
        cwd = self.work / name
        cwd.mkdir()
        slot = cwd / 'save.json'
        write_json(cwd / 'settings.json',dict(version=1,volume=0))
        cmd = [self.stage / 'AntRuntime.exe', '--render-hidden', '--wait-regions', f'--render-hz={hz}',
               '--log=' + str(cwd / 'player.log'), '--save=' + str(slot), '--resolution=1920x1080']
        if checkpoint is not None:
            write_json(slot, checkpoint)
            cmd.append('--resume')
        if self.gpu:
            cmd += ['--rhi=d3d12','--rhi-validation=required']
        else:
            cmd += ['--rhi=null','--gi=off','--vt=off','--vsm=off','--vg=off']
        if points:
            write_json(cwd / 'route.json',dict(Version=1,Waypoints=points))
            cmd += ['--walk-route=' + str(cwd / 'route.json'), '--walk-report=' + str(cwd / 'walk.json'),
                    '--record=' + str(cwd / 'record.json')]
        elif replay:
            frames = math.ceil(len(read(replay)['frames']) * hz / 60)
            cmd.append('--replay=' + str(replay))
        if frames:
            cmd.append(f'--frames={frames}')
        log = cwd / 'console.log'
        run(cmd + list(extra), log, cwd, self.env)
        state = runtime_result(log)
        require(state['success'], state.get('error','player failed'))
        if points:
            walk = read(cwd / 'walk.json')
            require(walk['complete'] and len(walk['waypoints']) == len(points), walk.get('error','walk stopped'))
        return state['gameplay']

    def waypoint(self, name, xyz, *, use=None, tolerance=.12, radius=.13, **fields):
        stop = dict(Name=name, Feet=ant(xyz), Radius=radius, HeightTolerance=tolerance, TimeoutSeconds=14, **fields)
        if use:
            stop.update(Interact=True, InteractActor=self.actors[use],
                        ExpectEvent=dict(Name='BodyPushed',Subject=self.actors[use]))
        return stop

    def body(self, state, key):
        return next(b for b in state['physics']['bodies'] if b['id']==self.bodies[key])

    def drop(self):
        checkpoint = self.start((5.445,12.33,.022))
        checkpoint.update(version=5, velocity=[0,0,0], bodies=[])
        # Release one empty crate over the sidewalk and one over the authored valley heightfield.
        surfaces = [('apple bin 2', (6.73,11.48,2.5), .02), ('apple bin 3', (8.89,14.68,2.5), -.24)]
        for name, pos, _ in surfaces:
            checkpoint['bodies'].append(dict(id=self.bodies[name], kinematic=False, phase=0,
                position=ant(pos),rotation=[0,0,0,1],linear=[0,0,0],angular=[0,0,0],sleeping=False))
        result = self.player('ground',checkpoint,frames=210)
        rows = {}
        for name, pos, top in surfaces:
            box = self.body(result,name)
            error = abs(box['position'][2] - .21 - top)
            require(box['sleeping'] and error < .02, f'{name} not resting on its surface')
            rows[name] = dict(state=box, heightErrorMeters=error)
        return rows

    def circuit(self):
        points = read(Path(__file__).parent/'Game/Tours/MainWalk.json')['Waypoints']
        result = self.player('town',None,points=points)
        walk = read(self.work/'town/walk.json')['waypoints']
        save = read(self.work/'town/save.json')
        require(all(row['grounded'] for row in walk), 'Lost grounding on the town route')
        index = next(i for i,stop in enumerate(points) if stop['Name']=='Sign lookout register')
        require(self.region not in walk[index]['activeRegions'] and self.region not in save['regions'],
                'The receiving bay must unload at the lookout')
        require(len(save['bodies'])==5 and all(b['resident'] for b in result['physics']['bodies']),
                'Rigid bodies did not survive the complete tour')
        restored = self.player('hill',save,frames=12)
        require(restored['restored'] and len(restored['physics']['bodies'])==5 and
                not any(b['resident'] for b in restored['physics']['bodies']), 'Off-region body became active')
        back = self.player('return',save,points=points[index+1:])
        require(len(back['physics']['bodies'])==5 and all(b['resident'] for b in back['physics']['bodies']),
                'Region reload did not restore all bodies')
        for key in ('apple bin 1','apple bin 2','apple bin 3','swing gate'):
            expected = next(b for b in save['bodies'] if b['id']==self.bodies[key])
            require(math.dist(expected['position'],self.body(back,key)['position']) < .01,
                    f'Unexpected pose after reloading {key}')
        return dict(waypoints=len(walk),steps=result['fixedSteps'],physics=result['physics'],
                    restoreSteps=back['fixedSteps'],hill=restored['physics'],returning=back['physics'])

    def cargo(self):
        start = self.start((5.445,12.33,.022))
        reach = self.waypoint('Dispatch the upper apple box', (5.445,12.84,.022),
                              use='apple bin 2',Checkpoint='save')
        state = self.player('cargo',start,points=[reach])
        slot = read(self.work / 'cargo/save.json')
        require(slot['version']>=5 and len(slot['bodies'])==5, 'Physics checkpoint is incomplete')
        upper = self.body(state, 'apple bin 2')
        require(upper['resident'], 'The physics body must be present while interacting')
        resumed = self.player('resumed',slot,frames=120)
        after = self.body(resumed,'apple bin 2')
        require(resumed['restored'] and after['position'][0]>14.12, 'Pushed box did not move after resuming')
        return dict(steps=state['fixedSteps'],before=upper,restored=after)

    def ride(self):
        start = self.start((6.73,12.45,.022))
        steps = [
            self.waypoint('Board the lift', (6.73,13.82,.195), tolerance=.10),
            self.waypoint('Ride to the landing', (6.73,13.82,.551), tolerance=.018),
            self.waypoint('Swing the gate', (6.73,14.08,.55), tolerance=.16, use='swing gate'),
            self.waypoint('Leave the lift', (6.73,12.48,.022), tolerance=.10),
        ]
        state = self.player('ride',start,points=steps)
        rows = read(self.work / 'ride/walk.json')['waypoints']
        require(all(x['support']==self.actors['freight lift'] for x in rows[:2]), 'Wrong platform under player')
        require(rows[1]['supportDelta'][2]>0 and rows[-1]['support']!=rows[1]['support'], 'Rider did not dismount')
        require(abs(self.body(state,'swing gate')['rotation'][2])>.05, 'Gate failed to turn')
        recording = self.work / 'ride/record.json'
        checks = {}
        for hz in (30,60,120):
            other = self.player(f'replay-{hz}',start,replay=recording,hz=hz)
            require(other['replayFinished'] and other['fixedSteps']==state['fixedSteps'], 'Replay duration changed')
            position = math.dist(other['position'],state['position'])
            bodies = [(self.body(state,key),self.body(other,key)) for key in
                      ('freight lift','swing gate','apple bin 1','apple bin 2','apple bin 3')]
            error = max(math.dist(a[k],b[k]) for a,b in bodies for k in ('position','velocity','rotation'))
            def events(game):
                return [(e['name'],e['subject'],e['step']) for e in game['events']
                        if e['name'] in ('TriggerEnter','TriggerLeave','BodyPushed')]
            require(position<1e-5 and error<1e-5 and events(other)==events(state), f'{hz} Hz replay diverged')
            checks[hz]=dict(playerMeters=position,maxBodyError=error,events=events(state))
        return dict(steps=state['fixedSteps'],checks=checks,walk=rows)


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--stage',type=Path,required=True)
    parser.add_argument('--work',type=Path,required=True)
    parser.add_argument('--gpu',action='store_true')
    parser.add_argument('--only',choices=['cargo','ride','drop','circuit'])
    args=parser.parse_args()
    test=Bay(args.stage,args.work,args.gpu)
    results=dict(manifest=test.manifest,backend='d3d12' if args.gpu else 'null')
    for case in [args.only] if args.only else ['cargo','ride','drop','circuit']:
        results[case]=getattr(test,case)()
        write_json(test.work/'verification.json',results)
        print(case, 'passed', flush=True)
