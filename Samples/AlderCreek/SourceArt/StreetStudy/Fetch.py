"""Verify an existing art cache or explicitly fetch the pinned CC0 source maps."""

from pathlib import Path
import argparse
import hashlib
import json
from tempfile import NamedTemporaryFile
from urllib.parse import urlsplit
from urllib.request import Request, urlopen


def check_url(url):
    parts = urlsplit(url)
    if (
        parts.scheme != "https"
        or parts.netloc != "dl.polyhaven.org"
        or not parts.path.startswith("/file/ph-assets/")
    ):
        raise ValueError("Unexpected asset host or path")


def verify(path, entry):
    if path.stat().st_size != entry["bytes"]:
        raise ValueError(f"Wrong file length for {path}")
    with path.open("rb") as stream:
        if hashlib.file_digest(stream, "sha256").hexdigest() != entry["sha256"]:
            raise ValueError(f"Source checksum mismatch for {path}")


def materialize(root, download=False, sources=None):
    root = root.resolve()
    index = json.loads((sources or Path(__file__).with_name("Sources.json")).read_bytes())
    if index["license"] != "CC0-1.0":
        raise ValueError("Review the source license before importing")
    if download:
        root.mkdir(parents=True, exist_ok=True)
    count, total = 0, 0
    for asset in index["assets"].values():
        for entry in asset["files"].values():
            name = entry["file"]
            target = root / name
            if name in ("", ".", "..") or target.name != name or ":" in name or target.resolve().parent != root:
                raise ValueError("Invalid cache name")
            check_url(entry["url"])
            if not target.is_file():
                if not download:
                    raise FileNotFoundError(target)
                request = Request(
                    entry["url"], headers={"User-Agent": "AntEngine-AlderCreek/1.0 (offline source art)"}
                )
                with NamedTemporaryFile(dir=root, delete=False) as dest:
                    temp = Path(dest.name)
                    try:
                        with urlopen(request, timeout=60) as response:
                            check_url(response.geturl())
                            while chunk := response.read(1024 * 1024):
                                if dest.tell() + len(chunk) > entry["bytes"]:
                                    raise ValueError(name)
                                dest.write(chunk)
                        dest.close()
                        verify(temp, entry)
                        temp.rename(target)
                    finally:
                        dest.close()
                        temp.unlink(missing_ok=True)
            verify(target, entry)
            total += entry["bytes"]
            count += 1
    print(len(index["assets"]), "assets,", count, "files,", total, "bytes verified")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--target", type=Path, required=True)
    parser.add_argument("--sources", type=Path, help="Use another pinned Poly Haven CC0 asset list")
    parser.add_argument("--download", action="store_true", help="Retrieve missing files only")
    args = parser.parse_args()
    materialize(args.target, args.download, args.sources)
