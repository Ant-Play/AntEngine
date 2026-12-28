"""Check three local packages against the editable town, import seeds, binaries and symbols."""
import argparse
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

from BuildTown import tools_in
from PrepareArt import ASSETS, SAMPLE, digest, environment, run, write_json
from VerifyPhysics import read, require
from VerifyTown import runtime_result
from VerifyUpgrade import symbol_id


def check_hash(path, expected):
    require(path.is_file() and digest(path)==expected, f'Checksum mismatch at {path}')


def source_files(receipt, stage):
    project = SAMPLE/'AlderCreek.antproject'
    check_hash(project,receipt['SourceProjectSha256'])
    def verify_asset(row):
        name = row['LogicalPath']
        require(name.startswith('asset://Game/'), 'Unexpected asset root')
        path = (SAMPLE/'Content'/name.removeprefix('asset://Game/')).resolve(strict=True)
        require(path.is_relative_to(SAMPLE/'Content'), 'Unexpected asset location')
        check_hash(path,row['Sha256'])
    managed = {k:v for k,v in receipt['Managed']['Inputs'].items() if not k.startswith('@')}
    for name, checksum in managed.items():
        check_hash(SAMPLE/name,checksum)
    publication = SAMPLE/'SourceArt/Published/manifest.json'
    groups = read(publication)['Assets']
    require(groups.keys()==ASSETS.keys(), 'Art packages missing or no longer in the build list')
    def verify_art(name):
        record = groups[name]
        check_hash(SAMPLE/record['blend'],record['blendSHA256'])
        check_hash(publication.parent/record['archive'],record['archiveSHA256'])
        seeds = read(SAMPLE/'SourceArt/IdentitySeeds'/(name+'.json'))['Assets']
        known = {v['Key']:(v['Id'],v['File']) for v in seeds}
        doc = read(SAMPLE/'Content/Imported'/name/'import.antimport.json')
        require(any(d['File'].lower().endswith('.glb') and d['SHA256']==record['glbSHA256']
                    for d in doc['InputDependencies']), 'Changed import source '+name)
        for item in doc['Assets']:
            require(known.get(item['Key'])==(item['Id'],item['File']), 'Unstable import '+item['Key'])
        return len(doc['Assets'])
    with ThreadPoolExecutor(max_workers=3) as jobs:
        list(jobs.map(verify_asset,receipt['Assets']))
        counts=list(jobs.map(verify_art,groups))
    profile = project.with_suffix('.antcook')
    files = read(profile)['Files']
    for entry in files:
        check_hash(stage/entry['Path'],digest(SAMPLE/entry['Source']))
    return dict(assets=len(receipt['Assets']),managed=managed,groups=len(counts),imports=sum(counts),
                archives=digest(publication),project=digest(project),profile=digest(profile),files=len(files))


def verify(tools, town, work):
    work.mkdir(parents=True,exist_ok=False)
    binaries = {key:symbol_id(tools_in(tools,exe)) for key,exe in
                [('editor','AntEditor'),('cooker','AntCook'),('runtime','AntRuntime')]}
    shader = digest(tools_in(tools,'AntRuntime').parent/'Shaders/AntBuiltin.ashlib')
    env=environment(work)
    proof=dict(version=1,**binaries,packages={})
    shared=None
    for name in ('PortableStage','Stage','ReferenceStage'):
        folder=town/name
        receipt_path=town/(name+'.cook.json')
        receipt=read(receipt_path)
        files=receipt['StageFiles']
        actual={f.relative_to(folder).as_posix() for f in folder.rglob('*') if f.is_file()}
        require(actual==files.keys(),'Incomplete or unexpected package files in '+name)
        require(receipt['ToolSha256']==binaries['cooker']['binary'],'Unexpected AntCook')
        def verify_file(rel):
            path=folder/rel
            require(path.resolve()==path and path.stat().st_size==files[rel]['Bytes'],'Unexpected file '+rel)
            check_hash(path,files[rel]['Sha256'])
        with ThreadPoolExecutor(max_workers=4) as jobs:
            list(jobs.map(verify_file,files))
        manifest=read(folder/'Manifest.json')
        checksum=digest(folder/'Manifest.json')
        require(read(folder/'Runtime.antproject')['Manifest']['Sha256']==checksum==receipt['ManifestSha256'],
                'Manifest mismatch in '+name)
        check_hash(folder/'AntRuntime.exe',binaries['runtime']['binary'])
        check_hash(folder/'Shaders/AntBuiltin.ashlib',shader)
        require((folder/'dotnet').is_dir()==(name=='PortableStage'),'Unexpected runtime layout')
        require((folder/'Game/Licenses/Jolt.txt').is_file(),'Missing physics license')
        catalog={a['Id']:a['LogicalPath'] for a in manifest['Assets']}
        require(len(catalog)==len(manifest['Assets'])==len(receipt['Assets']),'Incomplete identity inventory')
        if shared is None:
            shared=catalog
            proof['authoring']=source_files(receipt,folder)
        require(catalog==shared, 'Different logical identities in '+name)
        log=work/(name+'.log')
        run([folder/'AntRuntime.exe','--validate-only','--rhi=null','--log='+str(work/(name+'-player.log'))],
            log,work,env)
        status=runtime_result(log)
        require(status['success'] and status['validatedOnly'] and not status['additiveRegions']['failures'],
                'Validation failed for '+name)
        proof['packages'][name]=dict(manifest=checksum,receipt=digest(receipt_path),assets=len(catalog),
            checked=len(files),totalBytes=sum(r['Bytes'] for r in files.values()),assetTypes=status['assets'],
            resident=receipt['RenderAssetMode'],shader=manifest['ShaderArtifact'],cacheHits=receipt['CacheHits'],
            computed=receipt['DerivedBuilds'])
        write_json(work/'delivery.json',proof)
        print(name,checksum,len(files),flush=True)


if __name__=='__main__':
    ap=argparse.ArgumentParser(description=__doc__)
    for field in ('tools','town','work'):
        ap.add_argument('--'+field,type=Path,required=True)
    options=ap.parse_args()
    verify(options.tools.resolve(strict=True),options.town.resolve(strict=True),options.work.resolve())
