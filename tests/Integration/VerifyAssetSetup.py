"""Check HTTP recovery and exercise the public setup command in an isolated checkout."""
import argparse
import hashlib
import io
import json
from pathlib import Path
import runpy
import shutil
import subprocess
import sys
from unittest.mock import patch


def check_partial_download(tool):
    blocks = runpy.run_path(str(tool))['download_blocks']

    class Reply(io.BytesIO):
        def __init__(self, data, start=None):
            super().__init__(data)
            self.status = 200 if start is None else 206
            self.headers = {} if start is None else {'Content-Range': f'bytes {start}-5/6'}

    class Server:
        def __init__(self, second):
            self.replies = [Reply(b'abc'), second]
            self.requests = []

        def open(self, req, timeout):
            self.requests.append(req.get_header('Range'))
            return self.replies.pop(0)

    with patch('time.sleep'):
        url = 'https://github.com/Ant-Play/AntEngine/releases/download/test/sample.blend'
        server = Server(Reply(b'def', 3))
        assert b''.join(blocks(url, 6, server)) == b'abcdef'
        assert server.requests == [None, 'bytes=3-']
        for response in (Reply(b'abcdef'), Reply(b'cdef', 2)):
            try:
                b''.join(blocks(url, 6, Server(response)))
            except ValueError:
                continue
            raise AssertionError('A mismatched range must not be appended')
    print('Interrupted response, range retry and wrong-offset rejection passed.')


def exercise(work):
    work.mkdir(parents=True,exist_ok=False)
    root=work/'Sample checkout'
    sample=root/'Samples/AlderCreek'
    sample.mkdir(parents=True)
    source=Path(__file__).resolve().parents[2]/'tools/fetch_assets.py'
    tool=root/'tools'/source.name
    tool.parent.mkdir()
    shutil.copyfile(source,tool)
    check_partial_download(tool)
    local=work/'Release files'
    local.mkdir()
    home=sample/'SourceArt/Districts'
    entry=home/'Test.blend'
    index=sample/'Dependencies.json'

    def version(contents):
        (local/entry.name).write_bytes(contents)
        row=dict(path=entry.relative_to(sample).as_posix(),size=len(contents),
                 sha256=hashlib.sha256(contents).hexdigest())
        index.write_text(json.dumps(dict(version=1,release='alder-creek-assets-0.2.0',files=[row])),
                         encoding='utf-8')

    def invoke(*options,success=True):
        args=options or ['--from-directory',str(local)]
        job=subprocess.run([sys.executable,'-B','-I',str(tool),*args],cwd=work,
                           capture_output=True,text=True,timeout=20)
        if job.returncode != (0 if success else 1):
            raise AssertionError((job.returncode,job.stdout,job.stderr))

    version(b'first')
    invoke('--verify',success=False)
    assert not entry.exists() and not (root/'out').exists()
    invoke()
    assert entry.read_bytes()==b'first'
    before=entry.stat().st_mtime_ns
    invoke('--verify')
    invoke()
    assert entry.stat().st_mtime_ns==before
    version(b'second')
    (local/entry.name).write_bytes(b'broken')
    invoke(success=False)
    assert entry.read_bytes()==b'first' and not list(home.glob('.ant-download-*'))
    version(b'second')
    invoke()
    assert entry.read_bytes()==b'second'
    entry.write_bytes(b'custom')
    version(b'third')
    invoke(success=False)
    assert entry.read_bytes()==b'custom'
    doc=json.loads(index.read_bytes())
    doc['files'][0]['path']='SourceArt/../../Test.blend'
    index.write_text(json.dumps(doc),encoding='utf-8')
    invoke(success=False)
    assert not (sample.parent/entry.name).exists()
    print('Offline install, skip, damaged attachment, update, local edit protection and path validation passed.')


if __name__=='__main__':
    cli=argparse.ArgumentParser(description=__doc__)
    cli.add_argument('--work',type=Path,required=True)
    exercise(cli.parse_args().work.resolve())
