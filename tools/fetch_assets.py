"""Install the version of the Alder Creek project files named by this checkout."""
import argparse
import hashlib
from http.client import HTTPException
import json
import os
from pathlib import Path, PurePosixPath
import re
import shutil
import sys
import tempfile
import time
from urllib.error import HTTPError
from urllib.parse import quote, urlsplit
from urllib.request import HTTPRedirectHandler, Request, build_opener

ROOT = Path(__file__).resolve().parents[1]
SAMPLE = ROOT / 'Samples' / 'AlderCreek'
INDEX = SAMPLE / 'Dependencies.json'
STATE = ROOT / 'out' / 'setup' / 'installed.json'
RELEASES = 'https://github.com/Ant-Play/AntEngine/releases/download/'
BLOCK = 1024 * 1024


def sha(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


class AssetRedirect(HTTPRedirectHandler):
    def redirect_request(self, req, fp, code, msg, headers, newurl):
        u = urlsplit(newurl)
        if u.scheme != 'https' or u.hostname not in {
            'github.com', 'objects.githubusercontent.com', 'release-assets.githubusercontent.com'
        } or u.username or u.password or u.port not in (None, 443):
            raise ValueError('Unexpected release download location')
        return super().redirect_request(req, fp, code, msg, headers, newurl)


def inventory():
    doc = json.loads(INDEX.read_bytes())
    tag = doc['release']
    if doc['version'] != 1 or not re.fullmatch(r'alder-creek-assets-[a-zA-Z0-9.\-]+', tag):
        raise ValueError('Unsupported dependency manifest')
    names = set()
    if SAMPLE.resolve() != SAMPLE:
        raise ValueError('Unexpected project directory link')
    for item in doc['files']:
        path = PurePosixPath(item['path'])
        if (str(path) != item['path'] or not path.parts or path.parts[0] not in ('SourceArt','Content')
                or any(not re.fullmatch('[A-Za-z0-9_][A-Za-z0-9_.-]*', p) for p in path.parts)
                or not path.name.endswith(('.blend','.glb.gz','.anttex'))
                or path.name.casefold() in names or type(item['size']) is not int
                or not 0 < item['size'] < 2**31 or not re.fullmatch('[a-f0-9]{64}',item['sha256'])):
            raise ValueError('Invalid file entry in '+INDEX.name)
        names.add(path.name.casefold())
        dest = SAMPLE / path
        if dest.resolve() != dest or dest.is_symlink():
            raise ValueError('File points outside its expected location: '+str(path))
        yield dest, item, tag
    if not names:
        raise ValueError('Empty dependency manifest')


def atomic_state(previous):
    if STATE.resolve() != STATE:
        raise ValueError('Unexpected path for local installation state')
    STATE.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(dir=STATE.parent, mode='w', encoding='utf8', delete=False) as f:
        json.dump(previous, f, sort_keys=True, indent=2)
    try:
        os.replace(f.name, STATE)
    finally:
        Path(f.name).unlink(missing_ok=True)


def copy_verified(blocks, dest, info, existing):
    dest.parent.mkdir(parents=True, exist_ok=True)
    if dest.resolve()!=dest or dest.is_symlink():
        raise ValueError('File location changed: '+info['path'])
    tmp = None
    try:
        with tempfile.NamedTemporaryFile(dir=dest.parent, prefix='.ant-download-', delete=False) as output:
            tmp = Path(output.name)
            count = 0
            h = hashlib.sha256()
            next_progress = time.monotonic() + 8
            for buf in blocks:
                count += len(buf)
                if count > info['size']:
                    raise ValueError('Unexpected length for '+dest.name)
                output.write(buf)
                h.update(buf)
                if time.monotonic() >= next_progress:
                    print(f'    {count/2**20:.1f} / {info["size"]/2**20:.1f} MiB', flush=True)
                    next_progress = time.monotonic() + 8
        if count!=info['size'] or h.hexdigest()!=info['sha256']:
            raise ValueError('Size or SHA-256 mismatch for '+dest.name)
        # Another user or setup process may have touched a file while the request was in flight.
        if dest.resolve()!=dest or dest.is_symlink() or (sha(dest) if dest.exists() else None)!=existing:
            raise ValueError('File changed during download. Kept the local version of '+dest.name)
        if existing is None and os.name=='nt':
            tmp.rename(dest)  # Fails on Windows if a file appeared at the destination.
        else:
            os.replace(tmp, dest)
    finally:
        if tmp is not None:
            tmp.unlink(missing_ok=True)


def download_blocks(url, size, opener):
    # A short EOF can otherwise bypass the transport retry and reach the
    # digest check. Only append bytes at a verified offset in this attempt.
    received = 0
    for attempt in range(4):
        headers = {'User-Agent': 'AntEngine-Setup'}
        if received:
            headers['Range'] = f'bytes={received}-'
        try:
            with opener.open(Request(url, headers=headers), timeout=120) as source:
                if received or source.status == 206:
                    expected = f'bytes {received}-{size-1}/{size}'
                    if source.status != 206 or source.headers.get('Content-Range') != expected:
                        raise ValueError('Unexpected response range. Run Setup.bat again.')
                while buf := source.read(BLOCK):
                    received += len(buf)
                    yield buf
            if received >= size:
                return
            raise EOFError(f'Incomplete download ({received} of {size} bytes)')
        except (OSError, EOFError, HTTPException) as error:
            if attempt == 3 or isinstance(error, HTTPError) and error.code in (401,403,404,416):
                raise
            print(f'    Retrying from byte {received}...', flush=True)
            time.sleep(2**attempt)


def install(dest, item, tag, existing, local):
    if local:
        with (local/dest.name).open('rb') as source:
            copy_verified(iter(lambda: source.read(BLOCK), b''), dest, item, existing)
        return
    url = RELEASES+tag+'/'+quote(dest.name)
    copy_verified(download_blocks(url, item['size'], build_opener(AssetRedirect())), dest, item, existing)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    options = parser.add_mutually_exclusive_group()
    options.add_argument('--verify',action='store_true',help='Only check installed files. No network or writes.')
    options.add_argument('--from-directory',type=Path,help='Use a folder containing the original release attachments.')
    args = parser.parse_args()
    if sys.version_info < (3,11):
        raise ValueError('Install Python 3.11 or later.')
    entries = list(inventory())
    prior = json.loads(STATE.read_bytes()) if STATE.is_file() else {}
    queued, conflicts = [], []
    print(f'Alder Creek | Checking {len(entries)} files...',flush=True)
    for dest,item,tag in entries:
        current = sha(dest) if dest.is_file() else None
        if current==item['sha256']:
            prior[item['path']]=current
        elif current is not None and prior.get(item['path'])!=current:
            conflicts.append(item['path'])
        else:
            queued.append((dest,item,tag,current))
    if conflicts:
        for path in conflicts:
            print('Local changes kept: '+path,file=sys.stderr)
        raise ValueError('Move modified files aside before restoring the published version.')
    if args.verify:
        if queued:
            for _,entry,_,_ in queued:
                print('Missing or outdated: '+entry['path'])
            return 1
    else:
        size = sum(v[1]['size'] for v in queued)
        if size:
            print(f'{len(queued)} files to install ({size/2**30:.2f} GiB).',flush=True)
            if shutil.disk_usage(SAMPLE).free < size:
                raise ValueError('Not enough free space on the project drive')
        for i, (dest,item,tag,existing) in enumerate(queued,1):
            print(f'[{i}/{len(queued)}] {dest.name} ({item["size"]/2**20:.1f} MiB)',flush=True)
            install(dest,item,tag,existing,args.from_directory)
            prior[item['path']]=item['sha256']
            atomic_state(prior)
        if not queued and (not STATE.exists() or json.loads(STATE.read_bytes())!=prior):
            atomic_state(prior)
    print(f'OK | {len(entries)} files verified. See Samples/AlderCreek/README.md for the build and play steps.')
    return 0


if __name__=='__main__':
    try:
        raise SystemExit(main())
    except (OSError,ValueError,KeyError,TypeError,EOFError,HTTPException) as error:
        print('Setup failed:',error,file=sys.stderr)
        raise SystemExit(1)
