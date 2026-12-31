"""Check camera framing, guide overlays, pixel alignment and edit isolation."""
import hashlib
import json
from pathlib import Path
import sys

from VerifyEditorComparison import render, require
from VerifyGameTemplates import invoke, staged_workspace


def compare_gate(wnd,scene,x,y):
    screen_w,screen_h,rgb=wnd
    w,h,raw=scene
    require(0<=x and 0<=y and x+w<=screen_w and y+h<=screen_h, 'frame outside window')
    def delta(row,col):
        k=(row*w+col)*3
        q=((row+y)*screen_w+col+x)*3
        return sum(abs(raw[k+c]-rgb[q+c]) for c in range(3))/3
    def guides(t,n):
        return min(abs(t-n*u) for u in (.05,.10,1/3,2/3,.9,.95))
    xclean=[x for x in range(2,w-2,2) if guides(x,w)>4]
    yclean=[y for y in range(2,h-2,2) if guides(y,h)>4]
    clean=[delta(r,c) for c in xclean for r in yclean]
    top=[delta(r,c) for c in xclean for r in yclean if r<48]
    vertical=[max(delta(r,int(w*u)+v) for v in range(-3,4)) for u in (1/3,2/3) for r in yclean]
    horizontal=[max(delta(int(h*u)+v,c) for v in range(-3,4)) for u in (1/3,2/3) for c in xclean]
    return {name:round(sum(a)/len(a),4) for name,a in [('clean',clean),('top',top),('vertical',vertical),('horizontal',horizontal)]}


def verify(root, editor):
    project = root / "Camera Test" / "Director.antproject"
    invoke(root, editor, "--new-project", project, "--template=third-person")
    sources = [project, project.parent / "Content/Scenes/Startup.antscene", project.parent / "Config/Rendering.json"]

    def digest():
        return [hashlib.sha256(p.read_bytes()).hexdigest() for p in sources]

    before = digest()
    for name, gate, aspect, scale, size in [
        ("wide", "2.39:1", 2.39, 100, (1280, 720)),
        ("portrait", "9:16", 9/16, 100, (1440, 900)),
        ("square", "1:1", 1, 125, (1100, 700)),
        ("scaled", "16:9", 16/9, 150, (1920, 1080)),
    ]:
        report, window, scene = render(root, editor, project, name, 96, "--select-actor=Camera",
                                       "--pilot-camera="+gate, f"--ui-scale={scale}", size=size)
        w, h = scene[:2]
        require(min(w, h) > 170 and abs(w-aspect*h) <= 1.25, "wrong sensor proportions")
        x, y = report["view"]["x"], report["view"]["y"]
        require(abs(x-round(x)) < .001 and abs(y-round(y)) < .001, "viewport was not pixel aligned")
        metrics = compare_gate(window, scene, round(x), round(y))
        print(json.dumps(dict(name=name, w=w, h=h, x=x, y=y, **metrics)))
        require(metrics["clean"] < .5 and metrics["top"] < .5, "pilot UI overlaps picture or blurred the frame")
        require(min(metrics["horizontal"], metrics["vertical"]) > 8, "thirds overlay missing or baked into camera")
        require(digest() == before, "camera preview changed saved inputs")


if __name__ == "__main__":
    with staged_workspace(Path(sys.argv[2]), "camera-pilot-") as output:
        verify(output, Path(sys.argv[1]).resolve())
