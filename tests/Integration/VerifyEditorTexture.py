"""Check native texel alignment and filtered-to-tiled transitions at fractional UI scales."""
import math
from pathlib import Path
import struct
import sys

from VerifyEditorComparison import load_image, require
from VerifyGameTemplates import invoke, staged_workspace


def verify_texels(tex, window, scale):
    data=tex.read_bytes()
    require(data[:9]==b"ANTTEX 2\n", "expected a native texture")
    fmt,_,w,h,pitch=struct.unpack_from('<IIIII',data,9)
    width,height,out=window
    dx=width/scale - math.floor(max(265,min(406,width/scale*.235))) - 4
    dy=height/scale-97
    nearest=lambda v:math.copysign(math.floor(abs(v)+.5),v)
    x=int(nearest((dx*scale-w)*.5))
    y=int(nearest((dy*scale-h)*.5+71*scale))
    def expected(px,py):
        pos=29+py*pitch
        if fmt!=2:return data[pos+px*4:pos+px*4+3]
        raw=struct.unpack_from('<eee',data,pos+px*8)
        return [round(255*math.sqrt(max(0,v)/(1+max(0,v)))) for v in raw]
    def probes(length,viewport):
        extent=int(min(length*.47,viewport*scale*.335))
        lo=length//2-extent
        hi=length//2+extent
        return sorted(set(range(lo,hi,9))|{u for u in range(lo,hi) if (u+2)%512<=4})
    def error(x,y):
        diffs=[]
        for py in probes(h,dy):
            for px in probes(w,dx):
                offset=((py+y)*width+px+x)*3
                diffs.extend(abs(a-b)for a,b in zip(expected(px,py),out[offset:offset+3]))
        return len(diffs),max(diffs),round(sum(diffs)/len(diffs),6),sum(n>1 for n in diffs)
    return (x,y),error(x,y)


def verify(folder, editor):
    project = folder / "Pixel test" / "Ranges.antproject"
    invoke(folder, editor, "--new-project", project, "--template=third-person")
    for name, scale, size in [("AlloyNormal", 100, "1600x900"), ("Summit", 100, "1600x900"),
                              ("Summit", 150, "1920x1080")]:
        run = folder / f"{name}-{scale}"
        run.mkdir()
        shot = run / "native.ppm"
        tex = project.parent / "Content/Starter" / f"{name}.anttex"
        source = tex.read_bytes()
        log = invoke(run, editor, "--render-hidden", "--rhi=d3d12", "--rhi-validation=required", "--max-frames=64",
                     f"--window-size={size}", f"--project={project}", f"--ui-scale={scale}", "--texture-native",
                     f"--inspect-asset=asset://Game/Starter/{tex.name}", f"--window-capture={shot}")
        require("[Error]" not in log and "RHI validation required and available" in log, "graphics error")
        require(source == tex.read_bytes(), "studio modified texture data")
        offset, values = verify_texels(tex, load_image(shot), scale/100)
        count, peak, mean, bad = values
        print(f"{name} @{scale}% offset={offset} channels={count} peak={peak} mae={mean} errors={bad}")
        require(count > 7500 and peak <= 1 and mean < .02 and not bad, "incorrect source texels or tile seam")


if __name__ == "__main__":
    with staged_workspace(Path(sys.argv[2]), "texture-inspector-") as scratch:
        verify(scratch, Path(sys.argv[1]).resolve())
