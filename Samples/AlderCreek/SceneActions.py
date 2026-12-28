"""Query scene bindings, replace an imported asset and reverse or replay that exact change."""
import argparse,json,sys
from pathlib import Path
from PrepareArt import digest,environment,run,write_json


def read(path):return json.loads(path.read_bytes())


def select(rows,description):
    if len(rows)!=1:raise ValueError(f'{description} matched {len(rows)} items, expected one')
    return rows[0]


def scene_info(project,selector):
    root=project.parent/'Content/Scenes'
    groups=[]
    for file in root.glob('*.antscene'):
        obj=read(file)
        if selector in (file.stem,obj['SceneId']):groups.append((file,obj))
    return select(groups,'scene')


def prop(component,name):
    return select([p for p in component['Properties']if p['Name']==name],'property')['Value']


def query(project,scene,actor):
    path,data=scene_info(project,scene)
    result=[]
    for a in data['Actors']:
        if actor and actor not in (a['Label'],a['Id']):continue
        components=[]
        for c in a['Components']:
            props={p['Name']:p['Value']for p in c['Properties'] if p['Name']in
                ('Active','Material','StaticMesh','TypeId','FieldId','Value','Kind','Center')}
            components.append(dict(component=c['Id'],type=c['Type'],properties=props))
        result.append(dict(actor=a['Id'],name=a['Label'],components=components))
    if actor:select(result,'actor')
    return dict(scene=data['SceneId'],name=path.stem,source=digest(path),objects=result)


def imported(project,group,identity,expected):
    base=project.parent/'Content/Imported'
    hits=[]
    for source in base.glob('*/import.antimport.json'):
        if group and source.parent.name!=group:continue
        for item in read(source)['Assets']:
            if item['Type']==expected and identity in (item['Key'],item['Id'],item['AssetPath']):
                hits.append((source,item))
    source,item=select(hits,'imported '+expected)
    file=(source.parent/item['File']).resolve(strict=True)
    if not file.is_relative_to(base.resolve()):raise ValueError('Asset path escaped the project')
    return dict(group=source.parent.name,key=item['Key'],kind=expected,id=item['Id'],
                path=item['AssetPath'],payload=digest(file))


def plan(project,scene,actor,component,prop_name,group,target):
    inventory=query(project,scene,actor)
    hit=select([c for c in inventory['objects'][0]['components']if c['type']=='StaticMeshComponent'
        and (not component or c['component']==component)],'mesh component')
    before=hit['properties'][prop_name]
    old=imported(project,None,before,prop_name)if before else None
    new=imported(project,group,target,prop_name)
    if old==new:raise ValueError('Asset already assigned')
    return dict(version=1,scene=inventory['scene'],before=inventory['source'],actor=inventory['objects'][0]['actor'],
        component=hit['component'],property=prop_name,old=old,new=new)


def perform(project,editor,work,event,reverse):
    if event['version']!=1 or event['property']not in ('Material','StaticMesh'):raise ValueError('Invalid action')
    work.mkdir(parents=True,exist_ok=False)
    path,data=scene_info(project,event['scene'])
    owner=select([a for a in data['Actors']if a['Id']==event['actor']],'owner')
    obj=select([c for c in owner['Components'] if c['Id']==event['component'] and c['Type']=='StaticMeshComponent'],'component')
    key=event['property']
    initial,final=(event['new'],event['old'])if reverse else (event['old'],event['new'])
    old_path=initial['path']if initial else None
    new_path=final['path']if final else None
    current=digest(path)
    if current!=event['after' if reverse else 'before']or prop(obj,key)!=old_path:raise ValueError('Stale scene or assignment')
    for row in (initial,final):
        if row and row!=imported(project,row['group'],row['id'],key):
            raise ValueError('An asset changed since planning')
    inspect=dict(op='inspect',target=obj['Id'])
    commands=[dict(op='open',path='asset://Game/Scenes/'+path.name),inspect,
              dict(op='set-property',target=obj['Id'],name=key,value=new_path),inspect,
              dict(op='undo'),inspect,dict(op='redo'),inspect,dict(op='save')]
    batch=work/'commands.json'
    write_json(batch,dict(version=1,commands=commands))
    (work/'input.antscene').write_bytes(path.read_bytes())
    assert digest(work/'input.antscene')==current
    log=work/'editor.log'
    run([editor,'--project',project,'--scene-commands',batch],log,work,environment(work))
    result=read(log)
    if not result['ok']:raise RuntimeError(result['error'])
    # Check editor state after applying, undoing and redoing. Saving and
    # reading the file independently also verifies no other binding changed.
    snapshots=[result['results'][i]['properties'][key]for i in (1,3,5,7)]
    write_json(work/'observations.json',snapshots)
    if snapshots[0]!=snapshots[2]or snapshots[1]!=snapshots[3]or snapshots[1]==snapshots[0]:
        raise ValueError('Unexpected inspection after undo or redo')
    select([q for q in obj['Properties']if q['Name']==key],'asset field')['Value']=new_path
    actual=read(path)
    if data!=actual:raise ValueError('Saved file differs outside the requested edit')
    after=digest(path)
    if reverse and event['before']!=after:raise ValueError('Rollback did not restore original bytes')
    if not reverse:
        if 'after'in event and after!=event['after']:raise ValueError('Replay did not reproduce the assigned scene')
        event=dict(event,after=after)
    write_json(work/'action.json',event)
    return dict(applied=not reverse,rollback=reverse,scene=event['scene'],component=obj['Id'],
                before=current,after=after,editor=digest(editor),commands=digest(batch))


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('mode',choices=('query','plan','apply','replay','rollback'))
    p.add_argument('--project',required=True,type=Path)
    for key in ('editor','work','action','report'):p.add_argument('--'+key,type=Path)
    for key in ('actor','component','scene','group','asset'):p.add_argument('--'+key)
    p.add_argument('--property',choices=['StaticMesh','Material'],default='StaticMesh')
    args=p.parse_args()
    project=args.project.resolve(strict=True)
    if args.mode=='query':result=query(project,args.scene,args.actor)
    elif args.mode=='plan':
        if not args.actor or not args.asset:p.error('A plan requires --actor and --asset')
        result=plan(project,args.scene,args.actor,args.component,args.property,args.group,args.asset)
    else:
        if not args.editor or not args.work or not args.action:p.error('Need --editor, --work and --action')
        event=read(args.action)
        if args.mode in ('replay','rollback')and 'after'not in event:p.error('A completed action is required')
        result=perform(project,args.editor.resolve(strict=True),args.work.resolve(),event,args.mode=='rollback')
    if args.report:write_json(args.report,result)
    print(json.dumps(result,ensure_ascii=False))


if __name__=='__main__':main()

