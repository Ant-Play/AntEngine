"""Run the optional Redbird visibility study. Static opaque geometry, not a game preset."""
from pathlib import Path
import argparse
import statistics
from PrepareArt import digest, environment, run, write_json
import json


def analyze(place, program):
    import numpy as np
    gpu=json.loads((place/"gpu.json").read_bytes())
    geometry=json.loads((place/"study.json").read_bytes())
    stamps=[digest(place/n) for n in ("vertices.bin","indices.bin")]
    if stamps!=geometry["geometry"]:
        raise ValueError("The BLAS inputs do not match the Blender receipt")
    shape=(2,5,gpu["height"],gpu["width"])
    samples=np.fromfile(place/"images.bin",dtype="<f4").reshape(shape)
    if not np.isfinite(samples).all() or samples.max()>1.00001 or samples.min()<-1:
        raise ValueError("Invalid GPU visibility samples")
    results=dict(geometry=geometry,resource=gpu,program=digest(program),shader=digest(place/"visibility.dxil"),
        scope="Static opaque surfaces only. Cube texel depths traced at pixel centers. The engine's LocalVisibility filter uses software PCF in this isolated compute test. No shading, temporal accumulation, TLAS updates or primary ray cost in the marginal visibility timestamps.",
        views={})
    for view,name in enumerate(("cake","cups")):
        ref=samples[view,-1]
        receivers=ref>=0
        penumbra=(ref>.02)&(ref<.98)
        if receivers.sum()<1000 or penumbra.sum()<100:
            raise ValueError(f"Insufficient visible receivers for {name}")
        row=results["views"][name]=dict(surfacePixels=int(receivers.sum()),penumbraPixels=int(penumbra.sum()),paths={})
        for index,method in enumerate(("atlas-filter","dxr1","dxr4","dxr16","dxr128")):
            elapsed=[t[3] for t in gpu["timings"] if t[:2]==[view,index]]
            img=samples[view,index]
            if len(elapsed)!=6 or min(elapsed)<=0 or not np.array_equal(img>=0,receivers):
                raise ValueError("Bad timestamp or different visible surface")
            error=np.abs(img-ref)
            row["paths"][method]=dict(medianMs=statistics.median(elapsed),absolute=float(error[receivers].mean()),
                penumbra=float(error[penumbra].mean()),p95=float(np.percentile(error[penumbra],95)),error25=int((error>.25).sum()))
            gray=np.clip(img*255+.5,0,255).astype("uint8")
            rgb=np.repeat(gray[:,:,None],3,axis=2)
            rgb[~receivers]=[23,35,58]
            header=f"P6\n{gpu['width']} {gpu['height']}\n255\n".encode()
            (place/f"{name}-{method}.ppm").write_bytes(header+rgb.tobytes())
    write_json(place/"results.json",results)
    return results


if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--work",type=Path,required=True)
    p.add_argument("--blender",type=Path,required=True)
    p.add_argument("--program",type=Path,required=True,help="AntRayVisibilityStudy.exe")
    p.add_argument("--dxc",type=Path,required=True)
    p.add_argument("--reuse",type=Path,help="Previous input directory for an exact geometry A/B comparison")
    p.add_argument("--shader-root",type=Path,help="Folder containing the chosen LocalShadow.ash")
    args=p.parse_args()
    root=Path(__file__).resolve().parents[2]
    place=args.work.resolve()
    place.mkdir(parents=True,exist_ok=False)
    env=environment(place)
    if args.reuse:
        import shutil
        for old in ("study.json","vertices.bin","indices.bin"):
            shutil.copyfile(args.reuse/old,place/old)
    else:
        run([args.blender.resolve(),"--background","--factory-startup","--disable-autoexec","--threads","5",
            "--python-exit-code","17","--python",root/"Samples/AlderCreek/SourceArt/Juniper/VisibilityStudy.py","--",place],
            place/"blender.log",place,env)
    folder=(args.shader_root or root/"engine/Shaders/Private").resolve()
    run([args.dxc.resolve(),"-T","cs_6_5","-E","Main","-O3","-WX","-I",folder,"-Fo",place/"visibility.dxil",
         root/"tests/Renderer/RayVisibilityStudy.hlsl"],place/"compile.log",place,env)
    program=args.program.resolve()
    run([program,place],place/"adapter.log",place,env)
    report=analyze(place,program)
    report["filter"]=digest(folder/"LocalShadow.ash")
    write_json(place/"results.json",report)
    print(report["views"],flush=True)
