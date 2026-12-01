"""Build Repair Station's original sound design and gameplay/presentation configuration."""

import argparse
import array
import json
import math
from pathlib import Path
import random
import wave

from AssembleStation import compose

RATE = 24000
TAU = math.tau


def write_json(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(
        json.dumps(data, ensure_ascii=False, indent=2) + "\n", encoding="utf-8", newline="\n"
    )


def sound(path, key, duration):
    frames = round(duration * RATE)
    rng = random.Random(key)
    hum = key in ("airlock", "generator")
    data = array.array("h")
    low = 0
    for i in range(frames):
        t = i / RATE
        low = 0.81 * low + 0.19 * rng.uniform(-1, 1)

        def tone(frequency):
            return math.sin(TAU * frequency * t)

        if hum:
            base = 48 if key == "airlock" else 63
            envelope = min(1, t * 7, (duration - t) * 7)
            amplitude = 0.42 + 0.055 * math.cos(TAU * t / duration)
            left = (
                0.32 * tone(base) + 0.125 * tone(base * 2) + 0.06 * tone(base * 3) + 0.2 * low
            ) * amplitude
            right = (
                0.30 * math.sin(TAU * base * t + 0.33)
                + 0.14 * tone(base * 2)
                + 0.055 * tone(base * 3 + 1)
                - 0.13 * low
            ) * amplitude
            values = (left * envelope, right * envelope)
        elif key == "relay":
            strike = 0.5 * math.exp(-18 * t) * (tone(152) + 0.2 * tone(875))
            motor = (t > 0.04) * math.sin(
                math.pi * min(1, (t - 0.04) / max(0.1, duration - 0.10))
            ) ** 2
            values = (strike + motor * (0.24 * (tone(91) + 0.4 * tone(185)) + 0.25 * low),)
        elif key == "pickup":
            values = (
                0.40 * tone(586) * math.exp(-9 * t)
                + (
                    0.36 * math.sin(TAU * 880 * (t - 0.07)) * math.exp(-9 * (t - 0.07))
                    if t > 0.07
                    else 0
                ),
            )
        elif key == "save":
            values = (
                0.25
                * (tone(440) + 0.6 * tone(554) + 0.5 * tone(659))
                * min(1, t * 16)
                * math.exp(-5 * t),
            )
        elif key == "service":
            values = (
                0.25
                * (tone(320) + 0.70 * tone(480) + 0.38 * tone(640))
                * min(1, t * 28)
                * math.exp(-7 * t)
                + 0.18 * low * math.exp(-16 * t),
            )
        else:
            notes = (392, 494, 587, 784)
            value = 0
            for j, f in enumerate(notes):
                age = t - 0.1 * j
                if age > 0:
                    value += 0.23 * math.sin(TAU * f * age) * min(1, age * 40) * math.exp(-4 * age)
            values = (value,)
        edge = min(1, i / 96, (frames - i) / 160)
        for v in values:
            data.append(round(max(-1, min(1, v * edge)) * 32767))
    path.parent.mkdir(parents=True, exist_ok=True)
    with wave.open(str(path), "wb") as w:
        w.setnchannels(2 if hum else 1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(data.tobytes())


PANELS = {
    "panel-grid": ("恢复配电母线", "总闸已并网", "母线电压稳定。前行检查紧急卸压阀。", []),
    "panel-thermal": (
        "校准卸压阀",
        "卸压阀已校准",
        "气锁热端已释放。涡轮区可以接收冷却液。",
        ["service/panel-grid"],
    ),
    "panel-regulator": (
        "校准转速控制器",
        "调速器已同步",
        "涡轮已锁相。检查回流旁路。",
        ["service/panel-thermal"],
    ),
    "panel-return": (
        "接通回流旁路",
        "回流已接通",
        "冷却回路已闭合。读取检修记录。",
        ["service/panel-regulator"],
    ),
    "panel-log": (
        "签署检修记录",
        "检修记录已签署",
        "全部维护工序已确认，可交接值班。",
        ["service/panel-return"],
    ),
}


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--project-root", type=Path, default=Path(__file__).resolve().parents[1])
    args = parser.parse_args()
    root = args.project_root.resolve()
    layouts = {name: scene.layout() for name, scene in zip(("arrival", "turbine"), compose({}))}
    configs = []
    for i, (area, layout) in enumerate(layouts.items()):
        actors = layout["actors"]

        def actor(name):
            return actors[name]["id"]

        colliders = [{k: v for k, v in c.items() if k != "key"} for c in layout["staticColliders"]]

        def box(name, kind, half, center=(0, 0, 0)):
            colliders.append(
                dict(actor=actor(name), kind=kind, center=list(center), halfExtents=list(half))
            )

        box("part", "interact", (0.4, 0.36, 0.5))
        box("door", "block", (0.20, 0.74, 1.42))
        box("door", "interact", (0.32, 0.79, 1.42))
        box("checkpoint", "trigger", (0.38, 2.5, 1.4), (0, 0, 1.4))
        box("exit", "trigger", (0.6, 2.65, 1.4), (0, 0, 1.4))

        def component(name, kind, **settings):
            return dict(actor=actor(name), type="RepairStation." + kind, args=settings)

        checkpoint = {"onEnter": True}
        if not i:
            checkpoint["prefetch"] = layouts["turbine"]["id"]
        components = [
            component("part", "Part", prompt="按 E 取下备用熔芯" if not i else "按 E 拾取励磁模块"),
            component(
                "door",
                "Door",
                requires=actor("part"),
                prompt="按 E 复位门锁",
                blockedPrompt="门锁断电。查找通道内的备用模块。",
                openZ=3.1,
            ),
            component("checkpoint", "Checkpoint", **checkpoint),
        ]
        for panel, info in layout["servicePanels"].items():
            action, done, detail, deps = PANELS[panel]
            colliders.append(info["collider"])
            components.append(
                component(
                    panel,
                    "ServicePanel",
                    stateKey="service/" + panel,
                    requiresState=deps,
                    prompt="按 E " + action,
                    blockedPrompt="上游工序尚未完成。沿着青色检修灯检查上一台设备。",
                    successPrompt=done,
                    notice=detail,
                )
            )
        if i:
            # A player who missed a service panel can take the return console back to the airlock.
            box("bench-2", "interact", (0.65, 0.62, 0.48), (0, 0, 0.74))
            components.append(
                component(
                    "bench-2",
                    "Exit",
                    target=layouts["arrival"]["id"],
                    onEnter=False,
                    prompt="按 E 调度返程升降机，回到入口气锁",
                )
            )
        data = dict(
            requires=actor("part"), onEnter=True, target=layouts["turbine"]["id"] if not i else ""
        )
        if i:
            data.update(
                endingRequires=["service/" + key for key in PANELS],
                fullyServicedNotice="机组和全部保护回路已交接。",
                mainRouteNotice="主机组恢复运行，旁路检修仍有未结项。",
            )
        components.append(component("exit", "Exit", **data))
        configs.append(
            dict(
                id=layout["id"],
                player=actor("player"),
                camera=actor("camera"),
                yaw=0,
                pitch=0,
                speed=2.8,
                eyeHeight=1.58,
                height=1.8,
                radius=0.26,
                stepHeight=0.34,
                interactionDistance=2.4,
                colliders=colliders,
                components=components,
            )
        )
    write_json(
        root / "Game/gameplay.json",
        dict(
            version=1,
            assembly="Game/RepairStation.Game.dll",
            saveSlot="RepairStation",
            scenes=configs,
        ),
    )
    cues = [
        ("PartCollected", "pickup", "零件已收纳", "给前方门锁恢复供电", 0.62, 10, False),
        (
            "DoorOpened",
            "relay",
            "门锁已复位",
            "前往检查点；侧室的检修台可以进一步恢复机组",
            0.68,
            14,
            False,
        ),
        (
            "CheckpointSaved",
            "save",
            "已保存检查点",
            "沿中央通道前往本区交接点，或继续检查侧室设备",
            0.49,
            12,
            False,
        ),
        ("PanelServiced", "service", "", "", 0.65, 13, True),
        ("EndingFullyServiced", "chime", "", "所有维护工序已完成", 0.52, 16, True),
        ("EndingMainRoute", "chime", "", "主机组已重新上线", 0.5, 16, True),
    ]
    zones = [
        dict(
            scene=layouts["arrival"]["id"],
            title="01  /  入口气锁",
            objective="找到备用熔芯，检修门锁",
            ambient="Game/Audio/airlock.wav",
            gain=0.36,
        ),
        dict(
            scene=layouts["turbine"]["id"],
            title="02  /  涡轮机房",
            objective="找到励磁模块，恢复机组并在交接点签退",
            ambient="Game/Audio/generator.wav",
            gain=0.40,
        ),
    ]
    write_json(
        root / "Game/presentation.json",
        dict(
            version=1,
            zones=zones,
            cues=[
                dict(
                    event=e,
                    file=f"Game/Audio/{f}.wav",
                    notice=n,
                    objective=o,
                    gain=v,
                    range=r,
                    useValue=b,
                )
                for e, f, n, o, v, r, b in cues
            ],
        ),
    )
    for name, length in [
        ("airlock", 6),
        ("generator", 6),
        ("relay", 0.73),
        ("pickup", 0.41),
        ("save", 0.78),
        ("service", 0.55),
        ("chime", 1.4),
    ]:
        sound(root / f"Game/Audio/{name}.wav", name, length)
    files = [
        "Game/gameplay.json",
        "Game/presentation.json",
        "Game/Credits.txt",
        "Game/Play.cmd",
        "Game/Notices/AntEngine.txt",
        "Game/Notices/ImGui.txt",
    ] + [
        f"Game/Audio/{s}.wav"
        for s in ("airlock", "generator", "relay", "pickup", "save", "service", "chime")
    ]
    sources = sorted(p.relative_to(root).as_posix() for p in (root / "Game").glob("*.cs"))
    write_json(
        root / "RepairStation.antcook",
        dict(
            Version=1,
            DeferredScenes=[layouts["turbine"]["scene"]],
            Files=[dict(Source=f, Path=f) for f in files],
            Managed=dict(
                Project="Game/RepairStation.Game.csproj",
                Assembly="RepairStation.Game",
                Inputs=sources,
            ),
        ),
    )
    print(
        f"Authored {len(configs)} playable regions, {len(cues)} event cues and two streamed ambiences."
    )


if __name__ == "__main__":
    main()
