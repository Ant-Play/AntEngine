"""Restore the CC0 wall lantern source for Blender from Poly Haven's published 2K glTF."""

import argparse
import hashlib
from pathlib import Path
import tempfile
import urllib.request


CDN = "https://dl.polyhaven.org/file/ph-assets/Models/"
# Paths and checksums from https://api.polyhaven.com/files/street_lamp_02
FILES = (
    ("street_lamp_02_2k.gltf", "gltf/2k/street_lamp_02/street_lamp_02_2k.gltf", "95eb967639b4ffc2746f72fce7f16a27"),
    ("street_lamp_02.bin", "gltf/8k/street_lamp_02/street_lamp_02.bin", "5c89269a65d65cdb33d018012f003ef7"),
    ("textures/street_lamp_02_diff_2k.jpg", "jpg/2k/street_lamp_02/street_lamp_02_diff_2k.jpg", "d00366ed54812e700f14022036de5d30"),
    ("textures/street_lamp_02_nor_gl_2k.jpg", "jpg/2k/street_lamp_02/street_lamp_02_nor_gl_2k.jpg", "873f5e78389709e9a4674b6ce7a17d7d"),
    ("textures/street_lamp_02_arm_2k.jpg", "jpg/2k/street_lamp_02/street_lamp_02_arm_2k.jpg", "1b56d651674f6d18cb0ebae0b39ece25"),
)


def fetch(directory):
    for name, remote, digest in FILES:
        target = directory / name
        if target.is_file() and hashlib.md5(target.read_bytes()).hexdigest() == digest:
            continue
        target.parent.mkdir(parents=True, exist_ok=True)
        request = urllib.request.Request(CDN + remote, headers={"User-Agent": "AntEngine-ArtStudy/1.0"})
        with urllib.request.urlopen(request, timeout=60) as response:
            data = response.read()
        if hashlib.md5(data).hexdigest() != digest:
            raise ValueError(f"{name} differs from the pinned Poly Haven source")
        with tempfile.NamedTemporaryFile(dir=target.parent, delete=False) as temporary:
            temporary.write(data)
        Path(temporary.name).replace(target)
        print(f"{name}  {len(data)} bytes", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    fetch(parser.parse_args().directory)
