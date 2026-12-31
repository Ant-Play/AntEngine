"""Verify the editor construction grid against readbacks with and without an opaque blocker."""
import json
from pathlib import Path
import sys

from VerifyEditorComparison import render, require, patch, mae
from VerifyGameTemplates import invoke, staged_workspace


def with_blocker(blank, source):
    # Reuse the shipped component schema. The top of the block is one
    # metre above the XY plane and spans the origin under the blank camera.
    level = json.loads(blank)
    actor = next(a for a in json.loads(source)["Actors"] if a["Label"] == "End barrier east")
    actor.pop("EditorFolder", None)
    actor["Components"] = [c for c in actor["Components"] if c["Type"] != "BoxColliderComponent"]
    for component in actor["Components"]:
        level["ComponentOrder"].append(component["Id"])
        for field in component["Properties"]:
            if field["Name"] == "RelativeTransform":
                size = 1 if component["Type"] == "SceneComponent" else 8
                field["Value"]["Matrix"] = [size, 0, 0, 0, 0, size, 0, 0, 0, 0, 1, 0,
                                            0, 0, .5 if size == 1 else 0, 1]
            if field["Name"] == "Material":
                field["Value"] = None
    level["Actors"].append(actor)
    return json.dumps(level).encode("utf-8")


def verify(folder, editor):
    field = folder / "Field" / "Field.antproject"
    game = folder / "Course" / "Course.antproject"
    invoke(folder, editor, "--new-project", field, "--template=blank")
    invoke(folder, editor, "--new-project", game, "--template=third-person")
    relative = "Content/Scenes/Startup.antscene"
    source = field.parent / relative
    original = source.read_bytes()

    def take(name, active, *options):
        before = source.read_bytes()
        report, _, image = render(folder, editor, field, name, 84, *options, size=(1440, 900))
        require(report["editorGrid"] == active, "unexpected grid state for " + name)
        require(before == source.read_bytes(), "preview modified the level")
        return image

    def area(image, left, right, top, bottom):
        return patch(image, round(left*image[0]), round(right*image[0]), round(top*image[1]), round(bottom*image[1]))

    def middle(image):
        return area(image, .41, .59, .46, .56)

    editor_grid = take("Grid", True)
    reference = take("Reference", False, "--hide-grid")
    cover = take("Cover", False, "--show-grid", "--capture-cover")
    effect = mae(middle(editor_grid), middle(reference))
    sky = mae(area(editor_grid, 0, 1, 0, .07), area(reference, 0, 1, 0, .07))
    contamination = mae(reference[2], cover[2])
    print("plane MAE", effect, "sky", sky, "cover", contamination)
    require(effect > 1 and sky < .2 and contamination < .2, "wrong grid coverage or capture leak")
    require((field.parent / "Saved/Editor/ProjectCover.png").is_file(), "missing cover")
    source.write_bytes(with_blocker(original, (game.parent / relative).read_bytes()))
    for scale in (100, 150):
        default = take(f"Block{scale}", False, "--hide-grid", f"--ui-scale={scale}")
        visible = take(f"Grid{scale}", True, "--show-grid", f"--ui-scale={scale}")
        behind = mae(middle(default), middle(visible))
        outside = mae(default[2], visible[2])
        contrast = mae(middle(default), middle(reference)) if scale == 100 else None
        print(scale, "occluded", behind, "whole view", outside, "block vs empty", contrast)
        require(behind < .2 and outside > .1, "grid must be occluded by opaque camera depth")
        if scale == 100:
            require(contrast > 5, "block is not visible")

    # Opposing vertical TAA offsets. The ground plane and the starter deck
    # are coplanar, so using unjittered depth would blink every other frame.
    visible = []
    for phase in (114, 116):
        def sample(enabled):
            _, _, image = render(folder, editor, game, f"Phase{phase}-{enabled}", phase,
                                 "--show-grid" if enabled else "--hide-grid", size=(1440, 900))
            return area(image, .024, .215, .74, .946)
        amount = mae(sample(True), sample(False))
        print("phase", phase, "grid contrast", amount)
        visible.append(amount)
    require(min(visible) > 1 and min(visible) > .78 * max(visible), "grid flickered on a coplanar surface")


if __name__ == "__main__":
    with staged_workspace(Path(sys.argv[2]), "grid-") as scratch:
        verify(scratch, Path(sys.argv[1]).resolve())
