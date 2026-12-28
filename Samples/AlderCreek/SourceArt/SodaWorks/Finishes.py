"""Instruments, counters and upholstery. Metric texture repeats are in metres."""
from pathlib import Path
import hashlib
import json

import numpy as np
from Surface import Surfaces, image_pixels, packed, norm
from TownMaterials import Palette, png, tile_noise


class Finishes:
    def __init__(self, work):
        self.sources = json.loads(Path(__file__).with_name('Sources.json').read_bytes())['assets']
        self.maps = Surfaces(work/'maps', work/'cache/soda')
        self.palette = Palette(work/'cache/soda')
        self.black = self.plain('Vulcanised isolation pad', (.013,.012,.011), .59)
        self.ink = self.plain('Blind port', (.004,.004,.003), .72)
        self.brass = self.plain('Clear lacquer over brass', (.65,.356,.117), .272, .907)
        self.thread = self.plain('Wheat twist', (.728,.513,.284), .68)
        self.bone = self.plain('Ivory dial', (.733,.647,.444), .33)
        self.steel = self.milled('Scotch finish', (.774,.763,.727), .32, .91, 25)
        self.chrome = self.milled('Nickel chrome', (.869,.868,.843), .183, .97, 71)

    def plain(self, name, rgb, rough, metal=0):
        return self.palette.plain('Soda '+name, rgb, rough, metal)

    def paths(self, key):
        return [self.maps.root / ('soda-'+key+'-'+suffix+'.png') for suffix in ('base','normal','orm')]

    def textured(self, name, files, tint=(1,1,1), vt=False):
        return self.maps.apply(self.plain(name, (1,1,1), .54), None, tint, vt=vt, files=files)

    def surface(self, key, tint, rough, strength, name):
        # Only use measurements from the actual family of surface being made.
        files = self.paths(key+'-dyed' if key=='leather_red_02' else key)
        inputs = [self.sources[key]['files'][role] for role in ('Diffuse','nor_gl','arm')]
        for src in inputs:
            if hashlib.sha256((self.maps.raw/src['file']).read_bytes()).hexdigest() != src['sha256']:
                raise ValueError(src['file'])
        if not all(f.exists() for f in files):
            color, normal, orm = [image_pixels(self.maps.raw/src['file']) for src in inputs]
            print('Measured',key,color.shape,color.mean((0,1)),flush=True)
            if key == 'leather_red_02':
                # Coll1 has a very brown dye. Retain the grain and the measured relief.
                color *= np.array([1.81,1.10,1.36],np.float32)
            orm[:,:,1] = np.clip(rough + .7*(orm[:,:,1]-orm[:,:,1].mean()), .139, .81)
            orm[:,:,2] = 0
            for path, pixels in zip(files, (color,norm(normal,strength),orm)):
                png(path,packed(pixels))
        return self.textured(name,files,tint,vt=True)

    def milled(self, name, base, rough, metal, seed):
        # Brushed sheet, bright plating, and sprayed enamel have different slopes.
        files = self.paths('finish'+str(seed))
        if not all(f.exists() for f in files):
            rng = np.random.default_rng(seed)
            n = 1024
            noise = lambda x,y: tile_noise(n,x,y,rng)
            dust = rng.standard_normal((n,n),dtype=np.float32)
            haze = noise(18,17)*noise(32,37)
            high = noise(352,352)
            if metal:
                draw = noise(7,860) + .5*noise(25,540)
                scratch = np.maximum(0,noise(11,940)-.77)*4
                slope = (draw*.174 + .052*dust - .44*scratch)*(.28 if seed==71 else .72)
                sheen = .063*draw + .126*scratch + .035*haze
            else:
                # Orange peel is isotropic. Only a small variation in pigment.
                slope = .071*high + .033*noise(98,103) + .011*dust
                sheen = .024*high + .04*haze
            dx,dy = (np.roll(slope,1,a)-np.roll(slope,-1,a) for a in (1,0))
            normals = np.dstack((dx,dy,np.ones_like(dx)))
            normals /= np.linalg.norm(normals,axis=2,keepdims=True)
            color = np.array(base,np.float32)*(1.0+.019*haze+.009*dust)[...,None]
            orm = np.dstack((1-.06*abs(haze),np.clip(rough+sheen+.012*dust,.09,.78),np.full_like(dx,metal)))
            for path, pixels in zip(files,(color,.5+.5*normals,orm)):
                png(path,packed(pixels))
        return self.textured(name,files)
