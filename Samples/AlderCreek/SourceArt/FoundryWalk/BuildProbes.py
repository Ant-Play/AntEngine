"""Capture the currently installed sample, bake independent mips and verify the source sky."""
import argparse
import json
from pathlib import Path
import sys

HERE=Path(__file__).resolve().parent
SAMPLE=HERE.parents[1]
sys.path.insert(0,str(SAMPLE))
from PrepareArt import write_json
from SourceArt.Environment.CaptureBlock import prepare
from SourceArt.FoundryWalk.CaptureGrid import locations,capture
from SourceArt.FoundryWalk.Radiance import bake


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--tools',type=Path,required=True,help='Directory containing RuntimeTools')
    p.add_argument('--work',type=Path,required=True,help='Separate working directory')
    p.add_argument('--resume',action='store_true',help='Continue the original staged scene')
    args=p.parse_args()
    root=args.work.resolve()
    if root==SAMPLE or root.is_relative_to(SAMPLE):
        p.error('Use a working directory outside the sample')
    survey=root/'survey'
    cfg=root/'Project/Config/Rendering.json'
    if not args.resume:
        if root.exists() and any(root.iterdir()):p.error('Use an empty directory for a new bake')
        settings=json.loads((SAMPLE/'Config/Rendering.json').read_bytes())
        write_json(cfg,settings)
        write_json(survey/'positions.json',locations(settings))
        prepare(args.tools.resolve(strict=True),survey)
    else:
        if locations(json.loads(cfg.read_bytes()))!=json.loads((survey/'positions.json').read_bytes()):
            raise ValueError('Original capture layout has changed')
    capture(survey)
    bake(survey,root/'ValleySky.anttex')


if __name__=='__main__':main()
