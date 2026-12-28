"""Validate the exact raw road maps. Optional download is restricted to the listed public asset files."""
from pathlib import Path
from urllib.parse import urlsplit
from urllib.request import Request,urlopen
import argparse
import hashlib
import json
import shutil
import tempfile


def check(p,item):
    if p.is_symlink() or not p.is_file() or p.stat().st_size!=item['bytes']:
        raise ValueError('Unexpected map length or type: '+str(p))
    with p.open('rb')as stream:
        if hashlib.file_digest(stream,'sha256').hexdigest()!=item['sha256']:
            raise ValueError('Map checksum mismatch: '+str(p))


def ensure(folder,item,download):
    url=urlsplit(item['url'])
    name=item['file']
    if (Path(name).name!=name or url.scheme!='https' or url.netloc!='dl.polyhaven.org'
            or not url.path.startswith('/file/ph-assets/Textures/') or not url.path.endswith('/'+name)):
        raise ValueError(name)
    p=folder/name
    if not p.exists()and download:
        request=Request(item['url'],headers={'User-Agent':'AlderCreek/1.0 (independent authoring)'})
        with tempfile.NamedTemporaryFile(dir=folder,suffix='.part',delete=False)as stream:
            tmp=Path(stream.name)
            try:
                with urlopen(request,timeout=160)as response:
                    shutil.copyfileobj(response,stream)
                stream.close()
                check(tmp,item)
                # Publish without replacing any other worker's new file.
                try:p.hardlink_to(tmp)
                except FileExistsError:pass
            finally:
                stream.close()
                tmp.unlink(missing_ok=True)
    check(p,item)
    return p


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--folder',required=True,type=Path)
    p.add_argument('--download',action='store_true')
    opts=p.parse_args()
    folder=opts.folder.resolve()
    if opts.download:folder.mkdir(parents=True,exist_ok=True)
    record=json.loads(Path(__file__).with_name('PavingSources.json').read_bytes())
    for tag,group in record['sets'].items():
        for role,file in group['files'].items():
            print(tag,role,ensure(folder,file,opts.download))

