"""Build a self-contained, local results page. Does not open the browser or contact a server."""
from pathlib import Path
import argparse
import json
from html.parser import HTMLParser
import hashlib

def read(file):
    return json.loads(file.read_bytes())

def digest(file):
    with file.open('rb')as stream:
        return hashlib.file_digest(stream,'sha256').hexdigest()

def build(root):
    info=read(root/'results.json')
    stamp=info['packages']['PortableStage']['manifest']
    video=read(root/'video.json')
    plates=read(root/'views.json')
    series=read(root/'cadence/report.json')['series']
    coverage=read(root/'foundry.json')
    assert plates['player']==video['stage']==stamp==coverage['stage']
    assert digest(root/video['file'])==video['sha256']
    assert digest(root/'actions.json')==video['input']
    assert len(plates['views'])==43
    entries=[]
    for v in plates['views']:
        name=v['name']
        files=root/'screens'
        assert digest(files/(name+'-juniper.png'))==v['previous']
        assert digest(files/(name+'-foundry.png'))==v['png']
        assert (files/(name+'-foundry-tn.jpg')).is_file()
        if v['cycles']:assert digest(files/v['cycles']['path'])==v['cycles']['sha']
        entries.append(dict({k:r for k,r in v.items() if k not in ('cycles','source','previous','png','route')},
                            hasCycle=bool(v['cycles'])))
    assert sum(p['hasCycle']for p in entries)==15
    for row in series['Foundry'].values():assert row['manifest']==stamp
    assert set(series['Juniper'])==set(series['Foundry'])
    data=dict(video=video,views=entries,series=series,motion=read(root/'rigid.json')['release'],
              cost=read(root/'cost.json'),proof=dict(version=stamp[:12],
       unique=coverage['density']['usedUniqueTriangles'],placed=coverage['density']['placedTriangles'],
       repeat=100.*coverage['pavingAndGables']/coverage['density']['placedTriangles'],
       peak=info['lighting']['traces'][0]['peakSelectedVGTriangles'],waypoints=info['walk']['waypoints']))
    template=Path(__file__).with_suffix('.html').read_text(encoding='utf8')
    assert template.count('@@JSON@@')==1
    packed=json.dumps(data,ensure_ascii=False,separators=(',',':')).replace('<','\\u003c')
    output=template.replace('@@JSON@@',packed)
    class Check(HTMLParser):
        def handle_starttag(self,tag,attrs):
            for k,v in attrs:
                if k not in ('src','poster','href')or not v or v.startswith('#'):continue
                if v.startswith('https://'):
                    assert k=='href' and tag=='a'
                else:
                    path=(root/v).resolve()
                    assert path.is_relative_to(root)and path.is_file(),path
    Check().feed(output)
    (root/'index.html').write_text(output,encoding='utf8')
    print('Verified',len(entries),'matched views and 15 static references',root/'index.html')


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--root',required=True,type=Path)
    build(parser.parse_args().root.resolve())

