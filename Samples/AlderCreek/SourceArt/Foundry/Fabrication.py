"""Shared fabrication helpers. Metres, X east, negative Y facing the street."""
from pathlib import Path
from math import cos, sin, pi, tau, sqrt, atan2, hypot
import random

import bpy
from mathutils import Vector

from TownMaterials import Palette
from CoachSurface import Shell, arc, samples
from Coupe import typesetter
from Surface import Surfaces, SOURCES
from PrepareArt import digest


class Draw(Shell):
    def __init__(self, name, key, scale=1.24):
        super().__init__(name, "foundry." + key, scale)
        self.letters = typesetter(self)

    def bar(self, start, end, width, depth, material, reference=(0, 1, 0)):
        a, b = Vector(start), Vector(end)
        v = (b - a).normalized()
        d = Vector(reference)
        if abs(d.dot(v)) > .98:
            d = v.orthogonal()
        i = d.cross(v).normalized()
        j = v.cross(i)
        p = len(self.vertices)
        self.vertices.extend(tuple(c + i*(x*width*.5) + j*(y*depth*.5)) for c in (a,b)
                             for x,y in ((-1,-1),(1,-1),(1,1),(-1,1)))
        for ids in ((3,2,1,0),(4,5,6,7),(0,1,5,4),(1,2,6,5),(2,3,7,6),(3,0,4,7)):
            self.face([p+k for k in ids],material)

    def label(self, text, center, width, material, normal=(0,-1), script=False, stretch=1):
        x,y,z = center
        nx,ny = normal
        self.letters(text, width, lambda u,v:(x-ny*u, y+nx*u, z+stretch*v), material, script)

    def bolt(self, center, material, r=.014, axis=(0,-1,0)):
        self.roll(center,axis,[(0,r*1.38),(.003,r*1.38),(.004,r),(.009,r),(.011,r*.84)],material,8,True)

    def finish_asset(self, collection, bevel=.0):
        obj=self.finish(collection,bevel=bevel)
        if bevel:
            obj.modifiers[0].segments=2
        return obj


class Finishes:
    """Shared scans are packed once per Blender library. Values below are linear tints."""
    def __init__(self, raw, work):
        self.palette = Palette(work)
        self.maps = Surfaces(raw,work)
        self.used = {}

    def pigment(self, name, rgb, rough=.59, metallic=0., emission=None, both=False):
        return self.palette.plain("AC " + name, rgb, rough, metallic, emission, both)

    def source(self, key):
        maps=SOURCES[key]
        for v in maps['files'].values():
            f=self.maps.raw/v['file']
            if f.name not in self.used:
                if digest(f)!=v['sha256']:
                    raise ValueError("Source map changed: "+str(f))
                self.used[f.name]=v['sha256']

    def scanned(self, name, kind, rgb, *, vt=False, both=False):
        base={'concrete':'brushed_concrete','stone':'concrete_floor_worn_001','timber':'oak_wood_planks',
              'fabric':'rough_plaster_03','plaster':'rough_plaster_03','rustbrick':'red_brick_03',
              'bark':'bark_platanus','traffic':'brushed_concrete'}
        self.source(base.get(kind,'concrete_floor_worn_001'))
        material=self.pigment(name,rgb,both=both)
        self.maps.apply(material,kind,rgb,vt=vt)
        return material

    def metals(self):
        self.iron = self.scanned("Oiled iron","brushed",(.105,.12,.119))
        self.zinc = self.scanned("Aged zinc","brushed",(.66,.674,.608))
        self.oxidized = self.scanned("Oxide","stone",(.395,.177,.089))
        self.cream = self.scanned("Ochre wash","plaster",(.94,.783,.531))
        self.porcelain = self.pigment("Old enamel",(.721,.583,.353),.34,.095)
        self.brass = self.pigment("Rolled brass",(.503,.256,.071),.349,.79)
        self.dark = self.pigment("Deep green",(.014,.033,.029),.52,.22)
        self.red = self.scanned("Baked vermilion","paint",(.63,.073,.029))
        self.wine = self.scanned("Oxblood","paint",(.28,.039,.019))
        self.green = self.scanned("Faded pine","paint",(.106,.315,.233))
        self.wood = self.scanned("Cured oak","timber",(.495,.327,.207))
        self.aqua = self.scanned("Robins egg","paint",(.263,.589,.512))
        self.black = self.pigment("Black rubber",(.014,.013,.011),.76)
        self.letters = self.pigment("Sign face",(.876,.797,.545),.43,.07,(.067,.045,.015))
        self.light = self.pigment("Porcelain bulb",(.74,.58,.32),.23,.025,(1.02,.583,.222))
        self.chalk = self.pigment("Faded transfer",(.61,.512,.343),.81)
        return self

