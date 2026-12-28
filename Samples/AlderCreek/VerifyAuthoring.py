"""Verify native Ant authoring against editable Alder Creek Blender sources."""

import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import sys
import uuid


SAMPLE = Path(__file__).resolve().parent
REPO = SAMPLE.parents[1]
sys.path.insert(0, str(SAMPLE.parent / 'BlenderAssetLab'))
from BuildLab import locate_tool, work_environment, write_json


def sha(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def run(command, work, environment, log, should_pass=True):
    with log.open('wb') as stream:
        result = subprocess.run(list(map(str, command)), cwd=work, env=environment, stdout=stream,
                                stderr=subprocess.STDOUT)
    if (result.returncode == 0) != should_pass:
        raise RuntimeError(f'{command[0]} exited {result.returncode}. See {log}\n' +
                           log.read_text(encoding='utf-8', errors='replace')[-2000:])


def asset_receipt(path):
    return json.loads(path.read_text(encoding='utf-8'))


def by_key(assets):
    return {item['Key']: item for item in assets}


def payload_inventory(path):
    return {file.relative_to(path).as_posix(): sha(file) for file in sorted(path.rglob('*')) if file.is_file()}


def locate_key(assets, identity):
    items = [item for item in assets if item['Key'].endswith(identity)]
    if len(items) != 1:
        raise ValueError(f'expected one native asset for {identity}: {[a["Key"] for a in items]}')
    return items[0]


def verify_sidecars(group, assets):
    evidence = {}
    for asset in assets:
        file = group / Path(asset['File']).name
        sidecar = file.with_suffix('.antmeta')
        value = asset_receipt(sidecar)
        assert file.is_file() and value['Id'] == asset['Id'] and value['Type'] == asset['Type']
        evidence[asset['Key']] = {'id': value['Id'], 'payload_sha256': sha(file), 'sidecar_sha256': sha(sidecar)}
    return evidence


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--blender', type=Path, required=True)
    parser.add_argument('--tools', type=Path, required=True)
    parser.add_argument('--probe', type=Path, required=True, help='Built AntAlderCreekAuthoringProof executable')
    parser.add_argument('--work', type=Path, required=True)
    parser.add_argument('--variants', type=Path, help='Reuse the saved Blender variant sources from this directory')
    args = parser.parse_args()
    work = args.work.resolve() / ('authoring-' + uuid.uuid4().hex[:10])
    work.mkdir(parents=True)
    environment = work_environment(work)
    extensions = work / 'scratch/blender/extensions'
    extensions.mkdir(parents=True)
    environment['BLENDER_USER_EXTENSIONS'] = str(extensions)
    blender, tool_dir, probe = args.blender.resolve(), args.tools.resolve(), args.probe.resolve()
    importer, editor = locate_tool(tool_dir, 'AntImport'), locate_tool(tool_dir, 'AntEditor')
    sources = SAMPLE / 'SourceArt/Architecture'
    authored_sources = {asset: sources / f'{asset}.blend' for asset in ('Printworks', 'Orpheum', 'Redbird')}
    original_hashes = {asset: sha(path) for asset, path in authored_sources.items()}
    variants = args.variants.resolve() if args.variants else work / 'BlenderVariants'
    if not args.variants:
        run([blender, '--background', '--factory-startup', '--offline-mode', '--disable-autoexec', authored_sources['Printworks'],
             '--python-exit-code', '1', '--python', SAMPLE / 'SourceArt/Reference/BuildAuthoringVariants.py',
             '--', variants], work, environment, work / 'blender-variants.log')
    source_variants = asset_receipt(variants / 'blender-variants.json')
    assert source_variants['original_source_sha256'] == original_hashes['Printworks']
    mirror = source_variants['variants']['hierarchy-mirror-rename']
    slots_added = source_variants['variants']['slot-added']['slots']
    slots_removed = source_variants['variants']['slot-removed']['slots']
    assert mirror['parent'] and mirror['world_determinant'] < 0 and 'Rehung' in mirror['name']
    assert len(slots_added) == len(slots_removed) + 1 and slots_removed == mirror['slots']

    project = work / 'Project/AlderCreekAuthoring.antproject'
    content = project.parent / 'Content'
    (content / 'Scenes').mkdir(parents=True)
    scene = content / 'Scenes/Gate.antscene'
    prefab = content / 'Scenes/Gate.antprefab'
    descriptor = {'FileVersion': 1, 'Name': 'Alder Creek Authoring Proof', 'EngineVersion': '0.1.0',
                  'ContentRoots': [{'Name': 'Game', 'Path': 'Content'}], 'Modules': []}
    write_json(project, descriptor)
    exports = work / 'exports'
    exports.mkdir()

    def export(name, source, destination, group, expected=True):
        glb = exports / f'{name}.glb'
        report = work / f'{name}-export.json'
        run([blender, '--background', '--factory-startup', '--offline-mode', '--disable-autoexec', source,
             '--python-exit-code', '1', '--python', REPO / 'programs/AntImport/Blender/ExportToAnt.py',
             '--', '--output', glb, '--importer', importer, '--collection', 'Export', '--apply-modifiers',
             '--destination', destination, '--asset-prefix', f'asset://Game/{group}', '--report', report,
             '--expected-source-sha256', sha(source)], work, environment, work / f'{name}-blender.log', expected)
        result = asset_receipt(report)
        assert result['GLBSHA256'] == sha(glb) and result['SourceSHA256'] == sha(source)
        assert result['Import']['Published'] == expected
        return result

    baseline = {asset: export(asset, path, content / asset, asset) for asset, path in authored_sources.items()}
    baseline_sidecars = {name: verify_sidecars(content / name, receipt['Import']['Assets'])
                         for name, receipt in baseline.items()}
    original_printworks = payload_inventory(content / 'Printworks')
    original_neighbors = {name: payload_inventory(content / name) for name in ('Orpheum', 'Redbird')}
    scratch_content = work / 'VariantCheck/Content'
    scratch_content.mkdir(parents=True)
    for name, source in source_variants['variants'].items():
        file = variants / Path(source['source']).name
        assert sha(file) == source['sha256']
        export(name, file, scratch_content / 'Printworks', 'Printworks', name != 'invalid-identity')

    gate = locate_key(baseline['Printworks']['Import']['Assets'], mirror['identity'])
    wire_id = source_variants['variants']['texture-replaced']['images']['wire_albedo']['identity']
    wire_albedo = locate_key(baseline['Printworks']['Import']['Assets'], wire_id)
    commands = [
        {'op': 'new'},
        {'op': 'create-mesh-actor', 'asset': gate['AssetPath'], 'as': 'prototype'},
        {'op': 'create-prefab', 'target': '$prototype', 'path': 'asset://Game/Scenes/Gate.antprefab'},
        {'op': 'delete-actor', 'target': '$prototype'},
        {'op': 'place-prefab', 'asset': 'asset://Game/Scenes/Gate.antprefab', 'as': 'gate'},
        {'op': 'rename-actor', 'target': '$gate', 'label': 'Edited Printworks gate'},
        {'op': 'set-transform', 'target': '$gate', 'value': {'location': [2, -3, .25], 'scale': [1, 1.1, 1]}},
        {'op': 'save-as', 'path': 'Content/Scenes/Gate.antscene'},
    ]
    batch = work / 'editor-authoring.json'
    write_json(batch, {'version': 1, 'commands': commands})
    run([editor, '--project', project, '--scene-commands', batch], work, environment, work / 'editor.log')
    descriptor['StartupScene'] = 'asset://Game/Scenes/Gate.antscene'
    write_json(project, descriptor)
    saved_hashes = {file.name: sha(file) for file in (scene, prefab)}

    native = work / 'native'
    native.mkdir()
    run([probe, project, scene, exports, native], work, environment, work / 'native-proof.log')
    before = by_key(baseline['Printworks']['Import']['Assets'])
    fingerprints = {}
    for name in ('hierarchy-mirror-rename', 'slot-added', 'slot-removed', 'texture-replaced'):
        result = asset_receipt(native / f'{name}-import.json')
        after = by_key(result['Assets'])
        assert result['Published']
        assert set(before) <= set(after)
        assert all(before[key]['Id'] == after[key]['Id'] and before[key]['AssetPath'] == after[key]['AssetPath']
                   for key in before)
        fingerprints[name] = {key: value['Id'] for key, value in after.items()}
    optional_key = next(key for key in fingerprints['slot-added'] if key.endswith(source_variants['added_material_identity']))
    assert optional_key not in fingerprints['slot-removed']
    rejected = asset_receipt(native / 'invalid-identity-import.json')
    assert not rejected['Published'] and 'antId' in rejected['Error']
    updated_printworks = payload_inventory(content / 'Printworks')
    updated_sidecars = verify_sidecars(content / 'Printworks', asset_receipt(native / 'texture-replaced-import.json')['Assets'])
    wire_file = Path(wire_albedo['File']).name
    assert original_printworks[wire_file] != updated_printworks[wire_file]
    assert {name: payload_inventory(content / name) for name in original_neighbors} == original_neighbors
    assert {file.name: sha(file) for file in (scene, prefab)} == saved_hashes
    assert {asset: sha(path) for asset, path in authored_sources.items()} == original_hashes

    report = work / 'verification.json'
    write_json(report, {'source_sha256': original_hashes, 'blender_variants': source_variants,
        'baseline_asset_count': {asset: len(result['Import']['Assets']) for asset, result in baseline.items()},
        'stable_ids': fingerprints, 'scene_prefab_sha256': saved_hashes, 'neighbors': original_neighbors,
        'initial_sidecars': baseline_sidecars, 'updated_printworks_sidecars': updated_sidecars,
        'initial_printworks_inventory': original_printworks, 'final_printworks_inventory': updated_printworks,
        'wire_payload': wire_file, 'rejection': rejected['Error'], 'editor': str(work / 'editor.log'),
        'native_probe': str(work / 'native-proof.log'), 'project': str(project),
        'gpu_material': asset_receipt(native / 'printworks-material.json'), 'captures': str(native)})
    print(report)


if __name__ == '__main__':
    main()
