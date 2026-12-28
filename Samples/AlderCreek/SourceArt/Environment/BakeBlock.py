"""Prefilter the street and interior panoramas under the original sky in an HDR atlas."""

import argparse
import hashlib
import json
import math
from pathlib import Path
import struct

import numpy as np
from BakeSky import TARGET, directions, prefilter
from CaptureBlock import FACES, EYE, INTERIORS, path_for


def read_faces(folder, eye):
    info = json.loads((folder / "faces.json").read_bytes())
    if tuple(info["position"]) != eye or len(info["frames"]) != 6:
        raise ValueError("Capture does not match the probe position")
    frames = []
    for i, fingerprint in enumerate(info["frames"]):
        data = path_for(folder, 144 * (i + 1), 864).read_bytes()
        if fingerprint != hashlib.sha256(data).hexdigest():
            raise ValueError("Capture changed")
        magic, w, h, top, body = data.split(maxsplit=4)
        if (magic, w, h, top) != (b"P6", b"1024", b"1024", b"255"):
            raise ValueError("Expected a square 1024 PPM face")
        # Skip only the terminating newline. A valid image may begin with whitespace bytes.
        srgb = np.frombuffer(data[-1024 * 1024 * 3 :], np.uint8).reshape(1024, 1024, 3).astype(np.float32) / 255
        v = np.where(srgb < 0.04045, srgb / 12.92, ((srgb + 0.055) / 1.055) ** 2.4)
        # The capture disables the film curve and exposes at -2 EV. Limit the hot
        # tail of inverse Reinhard to avoid a single clipped texel flooding the mips.
        frames.append(np.minimum(4 * v / np.maximum(1 - v, 0.01), 10))
    return frames


def panorama(folder, w, h, eye=EYE):
    faces = read_faces(folder, eye)
    rays = directions(w, h, np.arange(h))
    result = np.zeros_like(rays)
    main = np.argmax(np.abs(rays), axis=-1)
    for i, (x, y, z) in enumerate(FACES):
        face = faces[i]
        mask = (main == i // 2) & ((rays[..., i // 2] > 0) == (i % 2 == 0))
        ray = rays[mask]
        right = np.array((-y, x, 0) if not z else (0, 1, 0), np.float32)
        forward = np.array((x, y, z), np.float32)
        up = np.cross(forward, right)
        uv = np.clip(((ray @ np.stack([right, -up], axis=1)) / (ray @ forward)[:, None] + 1) * 512 - 0.5, 0, 1023)
        a, b = np.floor(uv).astype(np.int32).T
        c, d = np.minimum(a + 1, 1023), np.minimum(b + 1, 1023)
        tx, ty = uv[:, 0:1] - a[:, None], uv[:, 1:] - b[:, None]
        result[mask] = ((1 - tx) * face[b, a] + tx * face[b, c]) * (1 - ty) + (
            (1 - tx) * face[d, a] + tx * face[d, c]
        ) * ty
    return result


def bake(work):
    with TARGET.open("rb") as src, (work / "Street.anttex").open("wb") as dest:
        header = src.read(17)
        assert header == b"ANTTEX 2\n" + struct.pack("<II", 2, 8)
        dest.write(header)
        panels = [panorama(work / name, 2048, 1024) for name in ("afternoon", "blue-hour")]
        small = [
            panorama(work / f"{room}-{name}", 1024, 512, eye)
            for room, eye in INTERIORS.items()
            for name in ("afternoon", "blue-hour")
        ]
        for level in range(8):
            w, h, pitch = struct.unpack("<III", src.read(12))
            if w != h * 2 or pitch != w * 8:
                raise ValueError("Expected an unstacked sky")
            dest.write(struct.pack("<III", w, h * 4, pitch))
            dest.write(src.read(pitch * h))
            for i, source in enumerate(panels):
                if level >= 2:
                    source = source.reshape(source.shape[0] // 2, 2, source.shape[1] // 2, 2, 3).mean(axis=(1, 3))
                    panels[i] = source
                rgb = source if level == 0 else prefilter(source, w, h, min(1, math.sqrt(level / 6)), level == 7)
                rgba = np.ones((h, w, 4), dtype="<f2")
                rgba[:, :, :3] = rgb
                dest.write(rgba.tobytes())
            # Integrate each quadrant separately, so a mip never contains light from another room or preset.
            packed = np.ones((h, w, 4), dtype="<f2")
            for i, source in enumerate(small):
                if level >= 2:
                    source = source.reshape(source.shape[0] // 2, 2, source.shape[1] // 2, 2, 3).mean(axis=(1, 3))
                    small[i] = source
                rgb = (
                    source
                    if level == 0
                    else prefilter(source, w // 2, h // 2, min(1, math.sqrt(level / 6)), level == 7)
                )
                x, y = (i % 2) * (w // 2), (i // 2) * (h // 2)
                packed[y : y + h // 2, x : x + w // 2, :3] = rgb
            dest.write(packed.tobytes())
            print(level, w, h, flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--work", type=Path, required=True)
    bake(parser.parse_args().work)
