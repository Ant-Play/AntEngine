"""Exercise a real side-by-side update. Never start a launcher or use a player's save."""
import argparse
import json
import struct
import time
import uuid
from pathlib import Path

from PrepareArt import SAMPLE, digest, environment, run, write_json
from VerifyPhysics import Bay, read, require


def symbol_id(exe):
    """Match a PE CodeView record to the identity stream in its MSF 7 PDB."""
    payload = exe.read_bytes()
    pdb = exe.with_suffix('.pdb')
    with pdb.open('rb') as f:
        header = f.read(56)
        require(header.startswith(b'Microsoft C/C++ MSF 7.00'), 'not an MSF 7 PDB')
        size, _, _, length, _, block = struct.unpack_from('<6I', header, 32)
        require(512 <= size <= 65536, 'bad PDB block size')

        def blocks(count):
            return (count + size - 1) // size

        def get(index, length=size):
            f.seek(index * size)
            return f.read(length)

        directory = b''.join(get(page) for (page,) in struct.iter_unpack('<I', get(block, blocks(length)*4)))
        entries, first, second = struct.unpack_from('<3I', directory)
        require(entries >= 2 and second >= 28, 'no PDB identity')
        offset = 4 * (entries + 1 + (0 if first == 0xffffffff else blocks(first)))
        info = get(struct.unpack_from('<I', directory, offset)[0], 28)
        age, guid = struct.unpack_from('<I16s', info, 8)
        require(b'RSDS' + guid + struct.pack('<I', age) in payload, 'binary and symbols do not match')
        return dict(guid=str(uuid.UUID(bytes_le=guid)), age=age, binary=digest(exe), symbols=digest(pdb))


def recovery(previous, save, work):
    """Inject a mid-copy write failure on a small isolated R33 migration fixture."""
    from importlib.util import module_from_spec, spec_from_file_location
    from unittest.mock import patch
    import shutil

    spec=spec_from_file_location('ant_upgrade',SAMPLE.parents[1]/'programs/AntCook/Tools/UpgradeProject.py')
    upgrade=module_from_spec(spec)
    spec.loader.exec_module(upgrade)
    home=work/'Project'
    home.mkdir(parents=True,exist_ok=False)
    project=home/'AlderCreek.antproject'
    write_json(project,dict(read(SAMPLE/project.name),EngineVersion='0.1.0'))
    wave=Path('Game/Audio/Steps.wav')
    write_json(project.with_suffix('.antcook'),dict(Version=1,Files=[dict(Source=wave.as_posix(),Path=wave.as_posix())]))
    (home/wave).parent.mkdir(parents=True)
    for name in (wave,Path('Game/gameplay.json'),Path('Game/presentation.json')):
        shutil.copyfile(previous/name,home/name)
    before=upgrade.plan(project,save)[0]
    output=work/'Migrated'
    try:
        with patch.object(upgrade.shutil,'copy2',side_effect=OSError('injected copy failure')):
            upgrade.publish(project,save,output,before['plan'])
    except OSError as error:
        require(str(error)=='injected copy failure','unexpected migration error')
    else:
        raise ValueError('expected the injected failure')
    require(not output.exists() and not list(work.glob('.upgrade-*')),'partially published upgrade')
    require(before==upgrade.plan(project,save)[0],'source changed after migration error')
    retried=upgrade.publish(project,save,output,before['plan'])
    require(retried==before and read(output/'Migration/receipt.json')==before,'different plan after recovery')
    check=read(output/'Game/gameplay.json')['scenes'][0]
    require('walkSpeed' in check and 'speed' not in check and digest(home/wave)==digest(output/wave),
            'recovered source mismatch')
    result=dict(inputFiles=before['files'],plan=before['plan'],midCopyFailure=True,partialOutputs=0,
                inputUnchanged=True,retrySucceeded=True)
    write_json(work/'recovery.json',result)
    return result


def verify(tools, previous, current, work, old=None, migrated=None):
    work.mkdir(parents=True, exist_ok=False)
    env = environment(work)
    cook = tools / 'AntCook.exe'
    agent = tools / 'AntRuntime.exe'
    result = dict(player=symbol_id(agent), cooker=symbol_id(cook), previous=digest(previous/'Manifest.json'),
                  target=digest(current/'Manifest.json'), shader=digest(current/'Shaders/AntBuiltin.ashlib'))
    require(digest(current / agent.name) == result['player']['binary'], 'unexpected runtime')
    patch = work/'Patch'
    then = time.perf_counter()
    run([cook, f'--patch-base={previous}', f'--patch-target={current}', f'--patch={patch}'],
        work/'create.json', work, env)
    result['createSeconds'] = round(time.perf_counter()-then, 3)
    check_install(tools, previous, current, work, old, migrated, result)


def check_install(tools, previous, current, work, old, migrated, result):
    then = time.perf_counter()
    env = environment(work)
    cook = tools / 'AntCook.exe'
    patch, output = work/'Patch', work/'Installed'
    result['patch'] = json.loads((work/'create.json').read_text(encoding='utf-8-sig').removeprefix('AntCookResult '))
    print('Patch size', result['patch']['patchPayloadBytes'], flush=True)
    # A wrong base must fail before any new installation becomes visible.
    rejected = work/'WrongBase'
    try:
        run([cook, f'--patch-base={current}', f'--apply-patch={patch}', f'--stage={rejected}'],
            work/'reject.json', work, env)
    except RuntimeError as e:
        require('does not match the base package' in str(e) and not rejected.exists(), str(e))
        result['rejectedWrongBase'] = True
    else:
        raise ValueError('accepted a patch on the wrong release')
    run([cook, f'--patch-base={previous}', f'--apply-patch={patch}', f'--stage={output}'],
        work/'apply.json', work, env)
    result['updateExerciseSeconds'] = round(time.perf_counter()-then, 3)

    def inventory(root):
        return {file.relative_to(root).as_posix(): digest(file) for file in root.rglob('*') if file.is_file()}

    expected = inventory(current)
    require(inventory(output) == expected, 'installed tree differs')
    result['identicalFiles'] = len(expected)
    run([output/'AntRuntime.exe', '--rhi=null', '--validate-only'], work/'validate.log', work, env)
    require(digest(previous/'Manifest.json') == result['previous'], 'base changed')
    if old and migrated:
        if (previous/'Game/Audio/Steps.wav').exists():
            result['recovery']=recovery(previous,old,work/'recovery')
        bay = Bay(output, work/'compatibility', gpu=True)
        saves = []
        for name, slot in [('legacy', old), ('upgraded', migrated)]:
            state = bay.player(name, read(slot), frames=144)
            require(state['restored'] and state['events'], 'checkpoint was not restored')
            saves.append({key:state[key] for key in ('position','events') if key in state})
        require('position' in saves[0] and saves[0] == saves[1], 'migrated save changed gameplay')
        result['checkpoint'] = dict(source=digest(old), upgraded=digest(migrated), gameplay=saves[0])
    write_json(work/'report.json', result)
    print('Verified', result['identicalFiles'], 'files', work)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ('tools','previous','current','work','old','migrated'):
        parser.add_argument('--'+arg, type=lambda s:Path(s).resolve(), required=arg not in ('old','migrated'))
    verify(**vars(parser.parse_args()))
