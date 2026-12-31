"""Compare the isolated editor light layer with explicitly authored reference levels."""
import json
from pathlib import Path
import sys

from VerifyEditorComparison import mae, render, require
from VerifyGameTemplates import invoke, staged_workspace


def verify(folder, editor):
    project = folder / "Light bench" / "Rig.antproject"
    invoke(folder, editor, "--new-project", project, "--template=third-person")
    scene = project.parent / "Content/Scenes/Startup.antscene"
    original = scene.read_bytes()
    config = project.parent / "Config/Rendering.json"
    profile = config.read_bytes()

    def capture(label, *options):
        before = scene.read_bytes()
        _, _, image = render(folder, editor, project, label, 96, *options)
        require(before == scene.read_bytes() and profile == config.read_bytes(), "light preview changed its inputs")
        return image[2]

    default = capture("Default")
    unmodified = capture("Mixer", "--light-mixer")
    require(mae(unmodified, default) < .75, "opening the light mixer changed the scene rig")
    for number, name in enumerate(("Sun", "Sky", "Gate light west")):
        args = ["--select-actor=" + name]
        actual = capture(f"Solo{number}", "--light-mixer", "--solo-light", *args)
        authored = json.loads(original)
        changed = 0
        for actor in authored["Actors"]:
            if actor["Label"] == name:
                continue
            for component in actor["Components"]:
                if component["Type"] not in {"DirectionalLightComponent", "SkyLightComponent",
                                              "PointLightComponent", "SpotLightComponent"}:
                    continue
                for prop in component["Properties"]:
                    if prop["Name"] == "Intensity":
                        prop["Value"] = 0.0
                        changed += 1
        require(changed >= 3, "missing reference lights")
        scene.write_text(json.dumps(authored), encoding="utf-8")
        expected = capture(f"Reference{number}", *args)
        scene.write_bytes(original)
        difference, contrast = mae(actual, expected), mae(default, expected)
        print(f"{name}   authored MAE {difference:.5f}   full rig MAE {contrast:.5f}")
        require(contrast > 1 and difference < min(1, contrast * .12), "incorrect per-component lighting")
    require(original == scene.read_bytes() and profile == config.read_bytes(), "unexpected input changes")
    require(mae(capture("Return"), default) < .75, "preview leaked to the reopened project")


if __name__ == "__main__":
    with staged_workspace(Path(sys.argv[2]), "scene-lights-") as scratch:
        verify(scratch, Path(sys.argv[1]).resolve())
