"""Replay keyboard, focus and pointer samples in an isolated player. No desktop input injection."""
import argparse
import json
import math
from pathlib import Path
from PrepareArt import digest, write_json, run, environment
from VerifyTown import path_for,ppm,runtime_result,save_png


def require(check, why):
    if not check:
        raise ValueError(why)


def menu_route():
    route=[]
    def press(frame,key):
        route.extend([dict(frame=frame,type='down',key=key),dict(frame=frame+1,type='up',key=key)])
    press(4,ord('I'))
    press(7,ord('I'))
    route.append(dict(frame=9,type='wheel',delta=120))
    press(15,27)
    press(19,40)
    press(22,37)
    press(27,9)
    press(32,13)
    press(35,ord('S'))
    press(41,ord('K'))
    press(52,27)
    route.extend([dict(frame=57,type='down',key=ord('K')),dict(frame=73,type='blur'),
                  dict(frame=74,type='down',key=ord('K')),dict(frame=82,type='focus'),
                  dict(frame=85,type='mouse',x=51,y=-8)])
    return route


def check(stage,root,case,steps,resolution,route,shots,reopen=False,dpi=0):
    folder=root/case
    folder.mkdir()
    write_json(folder/'input.json',route)
    slot=root/'save.json'
    result=folder/'console.log'
    cmd=[stage/'AntRuntime.exe','--render-hidden','--rhi=d3d12','--rhi-validation=required',
         '--resolution='+resolution,'--wait-regions','--render-hz=60',f'--frames={steps}',
         '--device-route='+str(folder/'input.json'),'--log='+str(folder/'player.log'),'--save='+str(slot),
         '--timings='+str(folder/'timings.json'),'--frame-capture='+str(folder/'town.ppm'),
         '--capture-frames='+','.join(map(str,shots))]
    if dpi:
        cmd.append('--ui-dpi='+str(dpi))
    run(cmd,result,folder,environment(root))
    state=runtime_result(result)
    require(state['success'] and state['presented']==steps,'incomplete menu capture')
    player=state['gameplay']
    hud=state['presentation']
    require(hud['dpiOverride']==dpi,'DPI simulation did not reach presentation')
    require(hud['meterReads']>0 and all(p>=r>0 for p,r in zip(hud['mixPeak'],hud['mixMaxRms'])),
            'missing stereo submix')
    require(player['controls']['forward']=='K' and not player['controls']['paused'],'menu or binding did not survive')
    require(abs(hud['gains'][0]-.95)<.0001 and hud['hudDraws']<steps,'mixer state or redraw count')
    require(hud['hudUpdatedRows']>0 and hud['clockSamples']>0,'missing HUD or audio output')
    images={}
    for n in shots:
        w,h,data=ppm(path_for(folder,n,steps))
        require(f'{w}x{h}'==resolution and len(set(data[::47]))>=32,'unexpected frame size or empty frame')
        out=folder/f'ui-{n}.png'
        save_png(out,w,h,data)
        images[n]=digest(out)
    if not reopen:
        require(player['fixedSteps']==steps-37,'pause changed the number of fixed steps')
        require(set(e['subject'] for e in player['events'] if e['name']=='InputAction')>={'Inspect','Zoom'},
                'project actions were lost')
        require(0.1<math.dist(player['position'][:2],[-11.85,3.3])<1.2,'movement stuck after focus change')
        require(len(set(images.values()))==len(images),'menu states did not render to the swap chain')
    else:
        require(player['liveMovementSteps']>0 if 'liveMovementSteps' in player else
                math.dist(player['position'][:2],[-11.85,3.3])>.05,'new key did not move player after restart')
    return dict(controls=player['controls'],steps=player['fixedSteps'],position=player['position'],images=images,
                presentation=hud,route=digest(folder/'input.json'))


def verify(stage,root):
    root.mkdir(parents=True,exist_ok=False)
    write_json(root/'settings.json',dict(version=1,volume=0))
    frames=[12,24,29,38,46,92]
    data=dict(manifest=digest(stage/'Manifest.json'),input='device samples replayed inside AntRuntime',
              hidden=True,validation=True)
    data['native']=check(stage,root,'native',92,'1920x1080',menu_route(),frames)
    saved=json.loads((root/'settings.json').read_bytes())
    require(saved['version']==2 and saved['keys']['forward']=='K','settings persistence')
    write_json(root/'summary.json',data)
    second=[dict(frame=f,type=kind,key=key) for f,kind,key in [
            (4,'down',27),(5,'up',27),(7,'down',9),(8,'up',9),
            (16,'down',27),(17,'up',27),(22,'down',75),(36,'up',75)]]
    data['small']=check(stage,root,'small',50,'1280x720',second,[12,50],True,144)
    data['large']=check(stage,root,'large',50,'2560x1440',second,[12,50],True,192)
    write_json(root/'summary.json',data)
    print('UI and player inputs verified',stage)


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--stage',type=Path,required=True)
    parser.add_argument('--work',type=Path,required=True)
    args=parser.parse_args()
    verify(args.stage.resolve(strict=True),args.work.resolve())
