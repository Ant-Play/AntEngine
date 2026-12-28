"""Bake Alder Creek's calibrated, sunless linear environment and its lighting mips."""

import hashlib
import json
import math
from pathlib import Path
import struct

import numpy as np


HERE = Path(__file__).resolve().parent
SOURCE = HERE / "Kloofendal48d.hdr"
TARGET = HERE / "Dome.anttex"
SOURCE_SHA256 = "5244534e9cf5b606f2ff513aa00ddb161b0a4826ffd88a0d3bd03ac29247d198"


def read_panorama():
    if hashlib.sha256(SOURCE.read_bytes()).hexdigest() != SOURCE_SHA256:
        raise ValueError("Unexpected source panorama")
    with SOURCE.open("rb") as f:
        header = []
        while line := f.readline().strip():
            header.append(line)
        if b"FORMAT=32-bit_rle_rgbe" not in header:
            raise ValueError("Expected Radiance RGBE")
        axis_y, h, axis_x, w = f.readline().split()
        if (axis_y, axis_x) != (b"-Y", b"+X"):
            raise ValueError("Unexpected panorama orientation")
        height, width = int(h), int(w)
        packed = np.empty((height, width, 4), dtype=np.uint8)
        for row in packed:
            if f.read(4) != bytes((2, 2, width >> 8, width & 255)):
                raise ValueError("Invalid Radiance scanline")
            for k in range(4):
                x = 0
                while x < width:
                    code = f.read(1)[0]
                    count = code - 128 if code > 128 else code
                    if not count or x + count > width:
                        raise ValueError("Invalid Radiance run")
                    row[x:x+count, k] = f.read(1)[0] if code > 128 else np.frombuffer(f.read(count), np.uint8)
                    x += count
    scale = np.ldexp(np.ones((height, width), np.float32), packed[:,:,3].astype(np.int32) - 136)
    return (packed[:,:,:3].astype(np.float32) + .5) * np.where(packed[:,:,3] > 0, scale, 0)[:,:,None]


def directions(width, height, rows):
    az = ((np.arange(width) + .5) / width - .5) * math.tau
    el = (.5 - (rows + .5) / height) * math.pi
    return np.stack(np.broadcast_arrays(np.cos(el)[:,None] * np.cos(az), np.cos(el)[:,None] * np.sin(az),
                                        np.sin(el)[:,None]), axis=-1).astype(np.float32)


def prepare_sky(image):
    h,w = image.shape[:2]
    rays = directions(w,h,np.arange(h))
    luminance = image @ np.array([.2126,.7152,.0722], np.float32)
    peak = np.unravel_index(luminance[:h//2].argmax(), (h//2,w))
    sun = rays[peak]
    cosine = np.sum(rays * sun, axis=-1)
    core = math.cos(math.radians(3.0))
    outer = math.cos(math.radians(10.0))
    ring = (cosine < outer) & (cosine > math.cos(math.radians(13)))
    replacement = np.median(image[ring], axis=0)
    weight = np.clip((cosine - outer) / (core - outer), 0, 1)
    weight *= weight * (3 - 2 * weight)
    image = image * (1 - weight[:,:,None]) + replacement * weight[:,:,None]
    # Upward-facing irradiance uses cos(elevation angle to the normal) and pixel solid angle.
    z = np.maximum(rays[:,:,2],0)
    measure = z * np.sqrt(np.maximum(0,1-z*z))
    mean = np.sum((image @ np.array([.2126,.7152,.0722],np.float32)) * measure) / np.sum(measure)
    image *= 1.0 / mean
    # The source is a sky dome. Below the horizon, reflect the local dry valley floor.
    blend = np.clip(-rays[:,:,2] / .16,0,1)
    blend = blend * blend * (3 - 2*blend)
    image[h//2:] = (image[h//2-1:h//2] * (1-blend[h//2:, :, None]) +
                    np.array([.19,.15,.10],np.float32) * blend[h//2:, :, None])
    return image, {"sunAzimuthDegrees":math.degrees(math.atan2(float(sun[1]),float(sun[0]))),
                   "sunElevationDegrees":math.degrees(math.asin(float(sun[2]))),
                   "linearMultiplier":float(1/mean),"maximumSunlessRadiance":float(image.max())}


def sample(src, ray):
    h,w=src.shape[:2]
    x=(np.arctan2(ray[:,:,1],ray[:,:,0])/math.tau+.5)*w-.5
    y=np.clip(np.arccos(np.clip(ray[:,:,2],-1,1))/math.pi*h-.5,0,h-1)
    ix=np.floor(x).astype(np.int32); iy=np.floor(y).astype(np.int32)
    fx=(x-ix).astype(np.float32)[:,:,None]; fy=(y-iy).astype(np.float32)[:,:,None]
    a=src[iy,ix%w]*(1-fx)+src[iy,(ix+1)%w]*fx
    b=src[np.minimum(iy+1,h-1),ix%w]*(1-fx)+src[np.minimum(iy+1,h-1),(ix+1)%w]*fx
    return a*(1-fy)+b*fy


def prefilter(src, w, h, roughness, diffuse):
    result=np.empty((h,w,3),np.float32)
    count=512 if diffuse else (192 if w<=256 else 64)
    bits=(count-1).bit_length()
    alpha2=roughness**4
    bases=[]
    for i in range(count):
        u=(i+.5)/count
        az=math.tau*int(f"{i:0{bits}b}"[::-1],2)/(1<<bits)
        if diffuse:
            cz=math.sqrt(1-u)
        else:
            hcos2=(1-u)/(1+(alpha2-1)*u)
            cz=2*hcos2-1  # L = reflect(-N,H)
            if cz<=0:continue
        sine=math.sqrt(max(0,1-cz*cz))
        bases.append((math.cos(az)*sine,math.sin(az)*sine,cz,1. if diffuse else cz))
    for row in range(0,h,24):
        n=directions(w,h,np.arange(row,min(row+24,h)))
        t=np.stack((-n[:,:,1],n[:,:,0],np.zeros(n.shape[:2],np.float32)),axis=-1)
        t/=np.linalg.norm(t,axis=-1,keepdims=True)
        b=np.cross(n,t); accum=np.zeros_like(n)
        for x,y,z,weight in bases:accum+=sample(src,t*x+b*y+n*z)*weight
        result[row:row+n.shape[0]]=accum/sum(v[3] for v in bases)
    return result


def main():
    source,info=prepare_sky(read_panorama())
    h,w=source.shape[:2]
    palette=[source]; low=source
    # Integrate samples over solid angle when generating the source pyramid used for quadrature.
    while low.shape[0]>32:
        rows=low.shape[0]
        edges=np.cos(np.arange(rows+1)*math.pi/rows)
        wt=(edges[:-1]-edges[1:]).astype(np.float32).reshape(-1,2)
        pairs=low.reshape(rows//2,2,low.shape[1]//2,2,3).mean(axis=3)
        low=(pairs*wt[:,:,None,None]).sum(axis=1)/wt.sum(axis=1)[:,None,None]
        palette.append(low)
    levels=8
    TARGET.parent.mkdir(parents=True,exist_ok=True)
    pending=TARGET.with_suffix(".anttex.tmp")
    with pending.open("wb") as f:
        f.write(b"ANTTEX 2\n"+struct.pack("<II",2,levels))
        for level in range(levels):
            diffuse=level==levels-1
            roughness=min(1, math.sqrt(level/(levels-2)))
            src=palette[min(len(palette)-1,max(0,level-1))]
            rgb=source if level==0 else prefilter(src,w>>level,h>>level,roughness,diffuse)
            rgba=np.ones((*rgb.shape[:2],4),dtype="<f2");rgba[:,:,:3]=rgb
            f.write(struct.pack("<III",w>>level,h>>level,(w>>level)*8));f.write(rgba.tobytes())
    pending.replace(TARGET)
    print(json.dumps({**info,"nativeSHA256":hashlib.sha256(TARGET.read_bytes()).hexdigest()}))


if __name__=="__main__":
    main()
