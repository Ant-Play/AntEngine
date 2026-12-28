"""Fixed cameras in town space for comparing the delivered game, without lighting overrides."""
from pathlib import Path
import argparse
import json
import sys

sample = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(sample))
from TownLayout import route_key
from PrepareArt import environment, digest, run, write_json
from VerifyTown import runtime_result, path_for, save_png, ppm, scene_content


def cameras():
    previous = json.loads((sample / 'SourceArt/StreetStudy/Cameras.json').read_bytes())['views']['close']
    return {
        'bar': (previous['eye'], previous['target'], previous['fovy']),
        'seat': ((15.02, 3.58, 1.18), (15.78, 4.05, .754), 47),
        'pedestal': ((15.22, 2.59, .42), (15.76, 3.02, .407), 62),
        'malt': ((16.52, 4.96, 1.52), (17.13, 5.409, 1.363), 43),
        'motor': ((16.75, 5.705, 1.61), (17.124, 5.407, 1.478), 33),
        'till': ((16.31, 2.19, 1.616), (17.292, 2.76, 1.356), 41),
        'pass': ((16.32, 6.534, 1.64), (17.63, 4.821, 1.46), 53),
        'kitchen': ((17.9, 5.02, 1.61), (18.8, 5.96, 1.53), 53),
        'aisle': ((14.34, 6.75, 1.53), (16.68, 3.28, 1.213), 49),
    }


def detail_cameras():
    return {
        'espresso': ((17.72,5.26,1.5),(18.61,5.418,1.285),44),
        'citrus': ((16.728,4.45,1.749),(17.415,4.696,1.197),42),
        'spoon': ((16.46,5.71,1.438),(17.106,6.03,1.178),37),
        'upholstery': ((16.416,3.588,1.059),(16.024,4.04,.879),37),
        'plaque': ((16.17,3.546,.61),(16.551,4.11,.554),37),
    }


def service_cameras():
    return {
        'sundae': ((16.306,3.32,1.393),(16.804,3.535,1.264),41),
        'order': ((16.355,5.227,1.549),(16.782,5.478,1.131),30),
        'cloth': ((15.862,4.948,1.376),(16.563,4.512,1.029),43),
        'cake': ((16.309,1.529,1.672),(17.132,2.022,1.389),41),
        'lime': ((16.976,4.611,1.643),(17.444,4.846,1.177),28),
        'tickets': ((17.38,3.556,1.662),(18.564,3.622,1.65),37),
    }


def inspect(stage, work, preset, hold, resolution, details_only=False, service=False):
    work.mkdir(parents=True, exist_ok=False)
    keys, frames = [], {}
    shots = service_cameras() if service else detail_cameras() if details_only else cameras()
    for i, (name, (eye, look, fov)) in enumerate(shots.items(), 1):
        for tick in ((i-1)*hold+1, i*hold):
            keys.append(dict(route_key(tick,eye,look), FovY=fov))
        frames[name] = tick
    route = work/'route.json'
    write_json(route, dict(Version=1, Keys=keys))
    write_json(work/'settings.json', dict(version=1, volume=0))
    run([stage/'AntRuntime.exe', '--rhi=d3d12', '--render-hidden', '--photo-mode',
         '--wait-regions', '--render-hz=60', '--lighting-preset='+preset,
         '--resolution='+resolution, '--frames='+str(tick), '--region-route='+str(route),
         '--save='+str(work/'private.json'), '--log='+str(work/'engine.log'),
         '--timings='+str(work/'timing.json'), '--frame-capture='+str(work/'town.ppm'),
         '--capture-frames='+','.join(map(str,frames.values()))], work/'stdout.log', work, environment(work))
    result = runtime_result(work/'stdout.log')
    if not result['success'] or result['presented'] != tick or result['additiveRegions']['failures']:
        raise RuntimeError('Incomplete player route')
    details = {}
    for name, frame in frames.items():
        img = ppm(path_for(work,frame,tick))
        dest = work/(name+'.png')
        save_png(dest,*img)
        details[name] = dict(frame=frame, sha256=digest(dest), **scene_content(*img))
    write_json(work/'captures.json', dict(stage=digest(stage/'Manifest.json'), route=digest(route),
              resolution=resolution, preset=preset, views=details))


if __name__ == '__main__':
    p = argparse.ArgumentParser()
    p.add_argument('stage',type=Path)
    p.add_argument('work',type=Path)
    p.add_argument('--preset',default='afternoon')
    p.add_argument('--hold',type=int,default=64)
    p.add_argument('--resolution',default='1920x1080')
    selection = p.add_mutually_exclusive_group()
    selection.add_argument('--details',action='store_true')
    selection.add_argument('--service',action='store_true')
    opt = p.parse_args()
    inspect(opt.stage.resolve(strict=True),opt.work.resolve(),opt.preset,opt.hold,opt.resolution,opt.details,opt.service)
