"""Alder Produce. Editable metric joinery, lift running gear and reusable apple boxes."""
from pathlib import Path
import sys

import bpy
import numpy as np

HERE = Path(__file__).resolve().parent
ART = HERE.parent
sys.path[:0] = [str(path) for path in (ART, ART.parent, ART / 'Foundry', ART / 'Foxtail',
                                      ART / 'Districts', ART / 'StreetStudy')]
from Fabrication import Draw
from TownMaterials import Palette, png, tile_noise


def finish(palette, name, base, seed, *, metal=False):
    size = 512
    rng = np.random.default_rng(seed)
    y, x = np.mgrid[:size, :size] / size
    cloud = tile_noise(size, 8, 9, rng)
    grain = tile_noise(size, 6 if not metal else 52, 242, rng)
    dust = rng.normal(0, .035, (size, size))
    if metal:
        wear = np.maximum(tile_noise(size, 32, 32, rng) + .45 * grain - .54, 0)
        height = .018 * cloud + .022 * grain - .27 * wear + .28 * dust
        tone = np.clip(1 + cloud * .12 + grain * .042 + dust, .44, 1.32)
        roughness = .54 + cloud * .075 + .22 * wear
    else:
        rings = np.sin(2 * np.pi * (y * 84 + 2.1 * cloud + .3 * np.sin(x * 2 * np.pi)))
        height = .059 * grain + .024 * rings + .32 * dust
        tone = 1 + .12 * cloud + .19 * grain + .069 * rings + dust
        roughness = .71 + .07 * grain
    color = np.array(base)[None, None, :] * tone[..., None]
    if metal:
        color = color + wear[..., None] * [.31, .22, .095]
    du = np.roll(height, 1, 1) - np.roll(height, -1, 1)
    dv = np.roll(height, 1, 0) - np.roll(height, -1, 0)
    normal = np.stack([du, dv, np.ones_like(x)], axis=2)
    normal /= np.linalg.norm(normal, axis=2, keepdims=True)
    orm = np.stack([.93 + .07 * cloud, roughness, np.full_like(y, .53 if metal else .0)], axis=2)
    for suffix, pixels in [('Albedo', color), ('Normal', normal * .5 + .5), ('ORM', orm)]:
        png(palette.cache / f'receiving-{seed}-{size}-{suffix}.png', np.rint(np.clip(pixels, 0, 1) * 255).astype(np.uint8))
    return palette.surface('Receiving ' + name, 'receiving', seed, size)


def make(target, temp):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.context.preferences.filepaths.save_version = 0
    bpy.context.preferences.filepaths.file_preview_type = 'NONE'
    bpy.context.scene.unit_settings.system = 'METRIC'
    col = bpy.data.collections.new('Export')
    bpy.context.scene.collection.children.link(col)
    pal = Palette(temp)
    boards = [finish(pal, 'Fir ' + str(i), rgb, 361 + i)
              for i, rgb in enumerate([(.62,.421,.246), (.55,.357,.193), (.682,.49,.308)])]
    green = finish(pal, 'Machine green', (.095,.32,.264), 364, metal=True)
    steel = finish(pal, 'Black oxide', (.22,.235,.246), 365, metal=True)
    zinc = pal.plain('Receiving zinc', (.45,.46,.41), .4, .74)
    ivory = pal.plain('Receiving ink', (.93,.796,.492), .58)
    yellow = pal.plain('Receiving caution enamel', (.89,.42,.024), .48, .22)
    red = pal.plain('Receiving carmine', (.38,.037,.016), .59)
    black = pal.plain('Receiving rubber', (.025,.019,.015), .85)

    # Body origins coincide with the center of each collision volume.
    crate = Draw('Valley • apple return', 'receiving.bin', .68)
    for s in (-1, 1):
        for t in (-1, 1):
            crate.box((s*.269, t*.215, 0), (.041, .04, .416), boards[1])
        for i in range(4):
            h = -.151 + i*.101
            crate.box((0, s*.246, h), (.596,.021,.089), boards[(i+s)%3])
            if i < 3:
                crate.box((s*.289,0,h), (.021,.461,.089), boards[(i+1)%3])
            else:
                for t in (-1,1):
                    crate.box((s*.289,t*.156,h), (.021,.149,.089), boards[0])
                crate.box((s*.289,0,h+.026),(.021,.165,.037),boards[0])
            for t in (-1,1):
                crate.bolt((t*.269,s*.256,h),zinc,.005,(0,s,0))
        crate.box((0, s*.228, .201), (.59,.055,.017), boards[1])
        crate.box((0, s*.257, -.005), (.303,.003,.154), red)
        crate.label('ALDER', (0,s*.259,.015), .223, ivory, (0,s))
        crate.label('VALLEY  PRODUCE', (0,s*.259,-.055), .192, ivory, (0,s))
        for t in (-1,1):
            crate.box((t*.212,s*.258,-.004), (.021,.004,.385), zinc)
    for i in range(5):
        crate.box((0,(i-2)*.091,-.197),(.536,.088,.025),boards[i%3])
        crate.box(((i-2)*.103,0,.184),(.1,.409,.018),boards[(i+1)%3])
    crate.finish_asset(col, .002)

    lift = Draw('Freight lift • tread plate', 'receiving.table', .79)
    lift.box((0,0,0),(1.20,1.84,.098),green)
    lift.box((0,0,.053),(1.19,1.83,.012),steel)
    for i in range(-7,8):
        for j in range(-13,14):
            x,y=i*.072,j*.064
            t = .009 if (i+j)%2 == 0 else -.009
            lift.bar((x-.016,y-t,.059),(x+.016,y+t,.059),.007,.002,zinc,(0,0,1))
    for s in (-1,1):
        lift.box((s*.574,0,.06),(.04,1.82,.003),yellow)
        lift.box((0,s*.902,.06),(1.104,.026,.003),yellow)
        lift.box((s*.559,0,-.049),(.072,1.78,.022),steel)
        for j in range(-3,4):
            lift.bolt((s*.572,j*.265,.061),zinc,.006,(0,0,1))
        lift.roll((s*.481,0,-.045),(0,0,-1),[(0,.066),(.6,.066)],zinc,20,True)
    lift.finish_asset(col, .002)

    gate = Draw('Swing gate • dispatch', 'receiving.gate', .98)
    for h in (-.391,.391,-.136,.136):
        gate.box((0,0,h),(1.124,.046,.047),green)
    for s in (-1,1):
        gate.box((s*.539,0,0),(.041,.048,.804),green)
        gate.bar((s*.525,0,-.369),(s*.052,0,.37),.028,.022,green)
        gate.roll((.562,0,s*.316),(0,0,1),[(-.061,.028),(.061,.028)],zinc,18,True)
    gate.box((0,-.027,0),(.702,.012,.218),yellow)
    gate.box((0,-.035,0),(.665,.005,.19),green)
    gate.label('RECEIVING', (0,-.039,.024),.514,ivory)
    gate.label('P U S H', (0,-.039,-.061),.143,ivory)
    gate.hose([(-.475,-.02,.25),(-.475,-.067,.238),(-.475,-.071,-.23),(-.475,-.02,-.246)],.013,zinc)
    for s in (-1,1):
        for t in (-1,1):
            gate.bolt((s*.321,-.037,t*.081),zinc,.006)
    gate.finish_asset(col, .003)

    # Fixed pieces share one mesh anchored to the center of the left deck. Dimensions are
    # measured from the barn face so the street, delivery door and mountain path remain clear.
    dock = Draw('Alder Produce • receiving dock', 'receiving.deck', 1.4)
    def timber(center, size, mat):
        dock.box(center, size, mat)
    for x0,x1,y0,y1 in [(4.12,6.04,13.52,16.21),(6.04,7.42,14.94,16.21)]:
        count = round((y1-y0)/.146)
        spacing = (y1-y0)/count
        for i in range(count):
            y = y0+(i+.5)*spacing
            timber(((x0+x1)/2,y,.525),(x1-x0-.004,spacing-.004,.07), boards[(i*7)%3])
            for x in (x0+.068,x1-.068):
                dock.bolt((x,y,.552),steel,.008,(0,0,1))
        for x in (x0+.093,x1-.093):
            timber((x,(y0+y1)/2,.371),(.158,y1-y0,.231),boards[1])
            for y in (y0+.126,y1-.126):
                timber((x,y,-.057),(.173,.189,.64),boards[1])
                timber((x,y,-.24),(.286,.28,.32),steel)
        timber(((x0+x1)/2,y0,.391),(x1-x0,.064,.204),green)
    for x in (4.34,5.77):
        timber((x,13.425,.431),(.198,.127,.313),black)
        for h in (.35,.51): dock.bolt((x,13.361,h),zinc,.017)
    dock.label('ALDER   /   02', (5.05,13.485,.381),.765,ivory)
    for x in (4.17,5.99):
        timber((x,14.875,.657),(.087,2.64,.194),green)
    for y in (13.569,16.154):
        timber((5.08,y,.655),(1.73,.091,.19),green)
    for x in (6.072,7.388):
        for y in (13.18,14.89):
            timber((x,y,.431),(.081,.093,1.579),green)
            timber((x,y,1.213),(.094,.107,.033),yellow)
            timber((x,y,.337),(.1,.108,.238),steel)
        for z in (.692,1.113):
            dock.hose([(x,13.18,z),(x,14.89,z)],.027,green)
        for y in (13.26,14.81):
            for z in (.271,.485,.935):dock.bolt((x,y,z),zinc,.011)
    for x in (6.25,7.21):
        dock.roll((x,13.985,-.46),(0,0,1),[(0,.108),(.432,.108),(.453,.09)],steel,24,True)
    timber((7.307,14.992,.98),(.072,.093,1.065),steel)
    for h in (.7,1.338):
        timber((7.286,14.989,h),(.126,.081,.046),zinc)
    for i in range(8):
        x = 6.28 + .128*i
        timber((x,14.906,.393),(.055,.004,.146),yellow if i%2 else ivory)
    dock.vertices=[(x-5.08,y-14.865,z-.46) for x,y,z in dock.vertices]
    dock.finish_asset(col, .004)
    bpy.data.orphans_purge(do_recursive=True)
    if target.exists():
        raise FileExistsError(target)
    bpy.ops.wm.save_as_mainfile(filepath=str(target),compress=True)
    print({obj['antId']:len(obj.data.polygons) for obj in col.all_objects})


if __name__ == '__main__':
    output, cache = sys.argv[sys.argv.index('--')+1:]
    make(Path(output), Path(cache))
