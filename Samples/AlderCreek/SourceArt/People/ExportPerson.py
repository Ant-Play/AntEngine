"""Export a manually edited Alder Creek .blend without rebuilding its source meshes."""

import argparse
from pathlib import Path
import runpy
import sys

import bpy


BRIDGE = Path(__file__).resolve().parents[4] / "programs" / "AntImport" / "Blender" / "ExportToAnt.py"


def export_person(output):
    previous = sys.argv
    previous_bytecode = sys.dont_write_bytecode
    try:
        sys.dont_write_bytecode = True
        sys.argv = [str(BRIDGE), "--", "--glb-only", "--output", str(output), "--collection", "Export"]
        runpy.run_path(str(BRIDGE), run_name="__main__")
    finally:
        sys.argv = previous
        sys.dont_write_bytecode = previous_bytecode


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args(sys.argv[sys.argv.index("--") + 1:])
    if not bpy.data.filepath or args.output.suffix.lower() != ".glb":
        raise ValueError("Open an Alder Creek resident source and choose an output ending in .glb")
    export_person(args.output)


if __name__ == "__main__":
    main()
