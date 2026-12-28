"""Author, play, retarget and recook the Sorting Room using public tools and input."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
import time
import uuid


def read_json(path):
    return json.loads(path.read_text(encoding="utf-8-sig"))


def write_json(path, document):
    path.write_text(json.dumps(document, indent=2) + "\n", encoding="utf-8")


class Fixture:
    def __init__(self, evidence):
        evidence.mkdir(parents=True, exist_ok=True)
        self.root = evidence / ("m27sort-" + uuid.uuid4().hex[:12])
        self.root.mkdir()
        temporary = self.root / "Temp"
        temporary.mkdir()
        self.env = {**os.environ, "TEMP": str(temporary), "TMP": str(temporary)}
        self.elapsed = {}
        self.captures = {}

    def invoke(self, tag, command, expected_success=True):
        start = time.perf_counter()
        result = subprocess.run(
            [str(arg) for arg in command], cwd=self.root, env=self.env,
            stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=240, check=False,
        )
        self.elapsed[tag] = time.perf_counter() - start
        stdout = result.stdout.decode("utf-8-sig", errors="replace")
        stderr = result.stderr.decode("utf-8-sig", errors="replace")
        (self.root / f"{tag}.stdout.log").write_text(stdout, encoding="utf-8")
        (self.root / f"{tag}.stderr.log").write_text(stderr, encoding="utf-8")
        if (result.returncode == 0) != expected_success:
            raise RuntimeError(f"{tag} exited {result.returncode}. Evidence: {self.root}\n{stderr[-4000:]}\n{stdout[-4000:]}")
        return stdout + "\n" + stderr

    def marked(self, tag, command, marker, expected_success=True):
        output = self.invoke(tag, command, expected_success)
        matches = [line[len(marker) + 1:] for line in output.splitlines() if line.startswith(marker + " ")]
        if len(matches) != 1:
            raise RuntimeError(f"{tag} did not report exactly one {marker}. Evidence: {self.root}")
        report = json.loads(matches[0])
        assert report["success"] == expected_success, (tag, report)
        return report

    def runtime(self, tag, stage, save, frames, rhi, resume=False, expected_success=True):
        replay = self.root / f"{tag}.replay.json"
        write_json(replay, {"version": 1, "simulationHz": 60, "frames": frames})
        command = [stage / "AntRuntime.exe", f"--rhi={rhi}", "--render-hz=60", f"--save={save}", f"--replay={replay}"]
        if resume:
            command.append("--resume")
        if rhi == "d3d12":
            command.append("--rhi-validation=required")
            if expected_success:
                capture = self.root / f"{tag}.ppm"
                timing = self.root / f"{tag}.timings.json"
                command.extend(("--resolution=960x720", f"--frames={len(frames)}",
                                f"--frame-capture={capture}", f"--timings={timing}"))
        report = self.marked(tag, command, "AntRuntimeResult", expected_success)
        if rhi == "d3d12" and expected_success:
            bitmap = capture.read_bytes()
            header = b"P6\n960 720\n255\n"
            assert bitmap.startswith(header) and len(bitmap) == len(header) + 960 * 720 * 3
            assert len(set(bitmap[len(header):])) > 16, capture
            assert report["presented"] == len(frames) and report["draws"] > 0, report
            assert timing.is_file() and timing.stat().st_size > 0
            self.captures[tag] = {"image": capture.name, "sha256": hashlib.sha256(bitmap).hexdigest(),
                                  "presented": report["presented"], "draws": report["draws"],
                                  "timings": timing.name}
        return report

    def cook(self, tag, executable, project, stage):
        return self.marked(tag, [executable, f"--project={project}", f"--stage={stage}",
                                 f"--cache={self.root / 'CookCache'}"], "AntCookResult")

    def editor(self, tag, executable, project, command):
        target = self.root / f"{tag}.json"
        write_json(target, command)
        response = json.loads(self.invoke(tag, [executable, "--project", project, "--scene-commands", target]))
        assert response["ok"], response
        return response


def frame(look=0, interact=False):
    return [0, 0, look, 0, interact]


def events(report, name):
    return [event for event in report["gameplay"]["events"] if event["name"] == name]


def details(report, name, actor):
    return [json.loads(event["value"]) for event in events(report, name) if event["subject"] == actor]


def number(save, key, number_type):
    entry = save["numbers"][key]
    assert entry["type"] == number_type, (key, entry)
    return entry["value"]


def contracts(save, primary, secondary, first, second, primary_count, second_count, instance_count):
    assert save["version"] == 3, save
    assert len(save["instances"]) == instance_count, save["instances"]
    assert number(save, f"sorting/sorter/{primary}/count", "int32") == primary_count
    assert number(save, f"sorting/sorter/{secondary}/count", "int32") == 1
    for target, count in ((first, 3), (second, second_count)):
        assert number(save, f"sorting/destination/{target}/count", "int32") == count
        assert number(save, f"sorting/destination/{target}/mass", "double") == count * 1.25


def source_hashes(project):
    paths = [project, *project.parent.glob("*.antcook")]
    for subdirectory in ("Content", "Game"):
        paths.extend(path for path in (project.parent / subdirectory).rglob("*") if path.is_file())
    return {path.relative_to(project.parent).as_posix(): hashlib.sha256(path.read_bytes()).hexdigest()
            for path in paths if not {"bin", "obj", ".ant-atomic"}.intersection(path.parts)}


def main():
    parser = argparse.ArgumentParser()
    for key in ("editor", "cook", "evidence"):
        parser.add_argument(f"--{key}", type=Path, required=True)
    parser.add_argument("--rhi", choices=("null", "d3d12"), default="null")
    options = parser.parse_args()
    fixture = Fixture(options.evidence.resolve())
    print(f"Sorting Room evidence: {fixture.root}", flush=True)
    builder = Path(__file__).resolve().parents[2] / "Samples/SortingRoom/BuildRoom.py"
    authoring = fixture.root / "Author"
    fixture.invoke("author-room", [sys.executable, builder, "--editor", options.editor.resolve(), "--work", authoring])
    metadata = read_json(authoring / "authoring.json")
    project = Path(metadata["project"])
    scene = Path(metadata["scene"])
    primary = metadata["actors"]["Sorter A"]
    secondary = metadata["actors"]["Sorter B"]
    first = metadata["actors"]["Destination A"]
    second = metadata["actors"]["Destination B"]
    binding = metadata["bindings"]["Sorter A"]

    stage_a = fixture.root / "PackageA"
    cooked_a = fixture.cook("cook-original", options.cook.resolve(), project, stage_a)
    save_file = fixture.root / "User" / "sorting.json"
    original = fixture.runtime("play-original", stage_a, save_file,
        [frame(), frame(interact=True), frame(interact=True), frame(interact=True),
         frame(interact=True), frame(750, True), frame(-750)], options.rhi)
    assert [entry["destination"] for entry in details(original, "SortAdmitted", primary)] == [first] * 3
    assert [entry["destination"] for entry in details(original, "SortAdmitted", secondary)] == [second]
    assert [entry["reason"] for entry in details(original, "SortRejected", primary)] == ["capacity"]
    assert not events(original, "PrefabSpawnFailed"), original
    baseline = read_json(save_file)
    contracts(baseline, primary, secondary, first, second, 3, 1, 4)
    assert len({record["prefab"] for record in baseline["instances"]}) == 1
    original_ids = {record["actor"] for record in baseline["instances"]}
    assert {event["subject"] for event in events(original, "ParcelCreated")} == original_ids
    assert {event["subject"] for event in events(original, "ParcelBegun")} == original_ids
    assert original["gameplay"]["liveManagedComponents"] == 0
    write_json(fixture.root / "original-save.json", baseline)

    before = source_hashes(project)
    edit = {
        "version": 2, "mode": "preview", "scene": str(scene), "save": True,
        "commands": [
            {"op": "set-managed-field", "target": binding, "field": "destination", "value": second},
            {"op": "set-managed-field", "target": binding, "field": "capacity", "value": 5},
        ],
    }
    retarget_start = time.perf_counter()
    preview = fixture.editor("preview-retarget", options.editor.resolve(), project, edit)
    assert before == source_hashes(project), "transaction preview changed authored files"
    committed = fixture.editor("commit-retarget", options.editor.resolve(), project,
        {**edit, "mode": "commit", "expectedDocumentVersion": preview["documentVersion"],
         "expectedDiskFingerprint": preview["diskFingerprint"]})
    after = source_hashes(project)
    changed = sorted(path for path in before.keys() | after.keys() if before.get(path) != after.get(path))
    assert changed == [scene.relative_to(project.parent).as_posix()], (changed, committed)
    stage_b = fixture.root / "PackageB"
    cooked_b = fixture.cook("cook-retargeted", options.cook.resolve(), project, stage_b)
    assert cooked_a["assets"] == cooked_b["assets"]
    assert cooked_b["derivedBuilds"] < cooked_a["derivedBuilds"], (cooked_a, cooked_b)

    revised = fixture.runtime("resume-retargeted", stage_b, save_file,
        [frame(), frame(-750, True), frame(interact=True), frame(interact=True), frame(1500, True), frame(-1500)],
        options.rhi, resume=True)
    assert revised["gameplay"]["restored"] and len(events(revised, "CheckpointRestored")) == 1
    assert details(revised, "SorterReady", primary) == [
        {"destination": second, "capacity": 5, "sorterCount": 3, "restoredParcel": True}
    ]
    assert details(revised, "SorterReady", secondary) == [
        {"destination": second, "capacity": 3, "sorterCount": 1, "restoredParcel": True}
    ]
    admitted = details(revised, "SortAdmitted", primary)
    assert [(entry["destination"], entry["sorterCount"], entry["destinationCount"]) for entry in admitted] == [
        (second, 4, 2), (second, 5, 3)
    ]
    assert [entry["reason"] for entry in details(revised, "SortRejected", primary)] == ["capacity"]
    assert not events(revised, "PrefabSpawnFailed"), revised
    lifecycle = {event["subject"]: event for event in events(revised, "ParcelCreated")}
    assert len(lifecycle) == 6
    assert all(lifecycle[identity]["step"] == 0 for identity in original_ids)
    returned, = events(revised, "ParcelReturned")
    assert returned["value"] == primary
    destroyed, = [entry["subject"] for entry in events(revised, "ParcelDestroyed") if entry["step"] == returned["step"]]
    assert destroyed in lifecycle and destroyed not in original_ids
    assert any(entry["subject"] == destroyed and entry["step"] == returned["step"] for entry in events(revised, "ParcelEnded"))
    assert revised["gameplay"]["liveManagedComponents"] == 0
    upgraded = read_json(save_file)
    contracts(upgraded, primary, secondary, first, second, 5, 3, 5)
    assert {record["actor"] for record in upgraded["instances"]} == set(lifecycle) - {destroyed}
    assert not upgraded["references"].get(f"sorting/sorter/{primary}/lastParcel")
    persistent = upgraded["references"][f"sorting/sorter/{secondary}/lastParcel"]
    assert persistent["scene"] == upgraded["scene"] and persistent["object"] in original_ids
    unchanged = {record["actor"]: record for record in upgraded["instances"] if record["actor"] in original_ids}
    assert unchanged == {record["actor"]: record for record in baseline["instances"]}
    retarget_seconds = time.perf_counter() - retarget_start

    duplicate = fixture.root / "User" / "duplicate.json"
    corrupt = read_json(save_file)
    record = corrupt["instances"][0]
    template_actor, = [source for source, actual in record["mapping"].items() if actual == record["actor"]]
    record["actor"] = primary
    record["mapping"][template_actor] = primary
    write_json(duplicate, corrupt)
    rejected = fixture.runtime("reject-duplicate-instance", stage_b, duplicate, [frame()], options.rhi,
                               resume=True, expected_success=False)
    assert primary in rejected["error"] and "duplicate live/checkpoint" in rejected["error"], rejected

    changed_pixels = None
    if options.rhi == "d3d12":
        # Identical scene, executable, camera, counters, settings and input. Only
        # the saved dynamic geometry differs between these two native frames.
        images = []
        draws = []
        for tag, instances in (("empty-conveyors", []), ("loaded-conveyors", upgraded["instances"])):
            slot = fixture.root / "User" / f"{tag}.json"
            write_json(slot, {**upgraded, "yaw": 0, "pitch": 0, "references": {}, "instances": instances})
            sample = fixture.runtime(tag, stage_b, slot, [frame(), frame()], options.rhi, resume=True)
            images.append((fixture.root / (tag + ".ppm")).read_bytes().split(b"\n", 3)[3])
            draws.append(sample["draws"])
        changed_pixels = sum(images[0][i:i + 3] != images[1][i:i + 3] for i in range(0, len(images[0]), 3))
        assert changed_pixels > 100 and draws[1] > draws[0], (changed_pixels, draws)

    summary = {
        "changedAuthoringFiles": changed,
        "retargetToVerifiedPlaySeconds": retarget_seconds,
        "elapsedSeconds": fixture.elapsed,
        "initialSceneObjects": sorted(original_ids),
        "restoredInstanceCount": len(original_ids),
        "returnedInstance": destroyed,
        "savedInstancesAfterReturn": len(upgraded["instances"]),
        "firstDestinationCount": 3,
        "secondDestinationCount": 3,
        "originalDerivedBuilds": cooked_a["derivedBuilds"],
        "retargetedDerivedBuilds": cooked_b["derivedBuilds"],
        "captures": fixture.captures,
        "visibleParcelPixels": changed_pixels,
    }
    write_json(fixture.root / "summary.json", summary)
    print(json.dumps(summary))


if __name__ == "__main__":
    main()
