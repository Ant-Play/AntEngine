"""Publish the checked-in station with installed tools, relocate it, then complete a public input replay."""

import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


def invoke(args, cwd, tag):
    done = subprocess.run(
        list(map(str, args)), cwd=cwd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=180
    )
    output = done.stdout.decode("utf-8-sig", errors="replace")
    (cwd / (tag + ".log")).write_text(output, encoding="utf-8")
    if done.returncode:
        raise RuntimeError(tag + f" exited {done.returncode}\n" + output[-4000:])
    return output


def receipt(text, name):
    return json.loads(
        next(
            row[len(name) + 1 :]
            for row in reversed(text.splitlines())
            if row.startswith(name + " ")
        )
    )


def main():
    p = argparse.ArgumentParser()
    for key in ("sample", "cook", "evidence", "route-generator"):
        p.add_argument("--" + key, type=Path, required=True)
    a = p.parse_args()
    a.evidence.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=a.evidence, prefix="station-") as path:
        root = Path(path)
        author = root / "Author"
        author.mkdir()
        for name in ("Content", "Game"):
            shutil.copytree(
                a.sample / name, author / name, ignore=shutil.ignore_patterns("bin", "obj", "Saved")
            )
        for name in ("RepairStation.antproject", "RepairStation.antcook"):
            shutil.copy2(a.sample / name, author / name)
        bundle = root / "new-package"
        cooked = receipt(
            invoke(
                [
                    a.cook,
                    "--project=" + str(author / "RepairStation.antproject"),
                    "--stage=" + str(bundle),
                    "--cache=" + str(root / "cache"),
                ],
                root,
                "cook",
            ),
            "AntCookResult",
        )
        assert cooked["success"] and cooked["assets"] >= 35
        original_assembly = hashlib.sha256(
            (bundle / "Game/RepairStation.Game.dll").read_bytes()
        ).digest()
        # An SDK-style project implicitly compiles a newly added script even if its project
        # and explicit cook Inputs have not changed.
        (author / "Game/CommissioningLog.cs").write_text(
            "using System.Text.Json; using Ant.Managed; namespace RepairStation; "
            "public sealed class CommissioningLog : GameComponent { "
            "public CommissioningLog(JsonElement args) {} "
            'public override void OnBeginPlay(GameCall game) => game.Emit("AuthorModuleReady"); }',
            encoding="utf-8",
        )
        config_file = author / "Game/gameplay.json"
        config = json.loads(config_file.read_text(encoding="utf-8"))
        first = config["scenes"][0]
        first["components"].append(
            {"actor": first["player"], "type": "RepairStation.CommissioningLog", "args": {}}
        )
        config_file.write_text(json.dumps(config, ensure_ascii=False), encoding="utf-8")
        bundle = root / "script-revised"
        revised = receipt(
            invoke(
                [
                    a.cook,
                    "--project=" + str(author / "RepairStation.antproject"),
                    "--stage=" + str(bundle),
                    "--cache=" + str(root / "cache"),
                ],
                root,
                "cook-new-source",
            ),
            "AntCookResult",
        )
        assert revised["derivedBuilds"] == 0 and revised["cacheHits"] == cooked["assets"]
        assert (
            hashlib.sha256((bundle / "Game/RepairStation.Game.dll").read_bytes()).digest()
            != original_assembly
        )
        author.rename(root / "offline-inputs")
        installed = root / "独立发行"
        bundle.rename(installed)
        work = root / "Empty"
        work.mkdir()
        exe = installed / "AntRuntime.exe"
        valid = receipt(invoke([exe, "--validate-only"], work, "validate"), "AntRuntimeResult")
        assert valid["success"]
        route = root / "route.json"
        invoke([sys.executable, a.route_generator, route], root, "route")
        out = receipt(
            invoke(
                [
                    exe,
                    "--rhi=null",
                    "--render-hz=60",
                    "--replay=" + str(route),
                    "--save=" + str(root / "User/slot.json"),
                ],
                work,
                "run",
            ),
            "AntRuntimeResult",
        )
        assert out["success"]
        names = [r["name"] for r in out["gameplay"]["events"]]
        assert names.count("AuthorModuleReady") == 1
        assert (
            names.count("PartCollected") == 2
            and names.count("DoorOpened") == 2
            and names.count("PanelServiced") == 5
        )
        assert names.count("LevelCompleted") == 1 and names.count("EndingFullyServiced") == 1
        assert out["gameplay"]["liveManagedComponents"] == 0
        data = {
            "assets": cooked["assets"],
            "manifestSha256": hashlib.sha256(
                (installed / "Manifest.json").read_bytes()
            ).hexdigest(),
            "host": out["gameplay"]["managedRuntime"],
            "fixedSteps": out["gameplay"]["fixedSteps"],
            "addedProjectSource": names.count("AuthorModuleReady"),
            "unchangedAssetRebuilds": revised["derivedBuilds"],
            "panels": names.count("PanelServiced"),
            "presented": out["presented"],
            "ending": "fullyServiced",
        }
        (a.evidence / "summary.json").write_text(
            json.dumps(data, indent=2) + "\n", encoding="utf-8"
        )
        print(json.dumps(data))


if __name__ == "__main__":
    main()
