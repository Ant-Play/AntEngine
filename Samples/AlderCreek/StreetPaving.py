"""Place the surveyed road crown and the paving strips with reusable high relief meshes."""

from pathlib import Path
import math
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent / "SourceArt/Districts"))
from RoadProfile import CARRIAGEWAY


def surfaces():
    # Author axes are street length (X) and transverse distance (Y). The first
    # two matrix rows in Ant therefore run across the slope and along the kerb.
    mixes = ("Macadam", "ChipSeal", "Macadam", "RoadMend", "ChipSeal", "Macadam", "ChipSeal")
    for band, ((a, za), (b, zb)) in enumerate(zip(CARRIAGEWAY, CARRIAGEWAY[1:])):
        width, rise = b - a, zb - za
        length = math.hypot(width, rise)
        for j in range(24):
            asset = mixes[(j + band * 2) % len(mixes)]
            if asset == "RoadMend" and (band + j) % 3:
                asset = "Macadam"
            yield (
                f"road-{band}-{j}",
                asset,
                [
                    width / 2,
                    0,
                    rise / 2,
                    0,
                    0,
                    1,
                    0,
                    0,
                    -rise / length,
                    0,
                    width / length,
                    0,
                    a,
                    -25 + j * 2.5,
                    za,
                    1,
                ],
            )

    for i in range(56):
        start, end = -25 + i * 60 / 56, -25 + (i + 1) * 60 / 56
        for south in (False, True):
            ramps = [(-7.13, -4.07), (6.97, 10.03)]
            cuts = [x for pair in ramps for x in pair]
            if south:
                cuts += [-6.45, 6.45]
            knots = [start, *sorted(x for x in cuts if start < x < end), end]
            for k, (a, b) in enumerate(zip(knots, knots[1:])):
                ramp = any(x <= (a + b) * 0.5 <= y for x, y in ramps)
                if not south and b > -7.08 and a < 7.08:
                    continue
                low, high = (-12.3, -10.71 if ramp else -10) if south else (-2.15 if ramp else -2.82, -0.015)
                if south and -6.45 <= a and b <= 6.45:
                    low = max(low, -10.03)
                if b - a <= 0.016 or high - low <= 0.016:
                    continue
                asset = "BroomFinish" if (i + int(south)) % 5 in (0, 1, 3) else "Terrazzo"
                yield (
                    f"walk-{int(south)}-{i}-{k}",
                    asset,
                    [
                        (high - low - 0.016) / 2,
                        0,
                        0,
                        0,
                        0,
                        (b - a - 0.016) / 1.15,
                        0,
                        0,
                        0,
                        0,
                        1,
                        0,
                        low + 0.008,
                        a + 0.008,
                        0.021,
                        1,
                    ],
                )

    # Masonry returns on the three exposed gables. The projection runs up Z,
    # the support wall remains behind the brick, and side windows project past it.
    for wall, x, sign, span, height in (
        ("press", -7.10, 1, 6.60, 5.0),
        ("hotel", 21.4, -1, 8.40, 9.08),
        ("market", 8.52, 1, 8.06, 7.01),
    ):
        nx, nz = 3, round(height / 1.82)
        for i in range(nx):
            for j in range(nz):
                y = (i if sign == 1 else nx - i) * span / nx
                yield (
                    f"brick-{wall}-{i}-{j}",
                    "SierraFired",
                    [
                        0,
                        0,
                        height / nz / 2,
                        0,
                        sign * span / nx / 2.5,
                        0,
                        0,
                        0,
                        0,
                        sign,
                        0,
                        0,
                        y,
                        x + sign * 0.014,
                        j * height / nz,
                        1,
                    ],
                )


def assemble(scene, owner, assets):
    for _, name, matrix in surfaces():
        (mesh,) = [item for item in assets[name] if item["Type"] == "StaticMesh"]
        component = scene.component(owner, "StaticMeshComponent")
        angle = -math.atan2(matrix[2], matrix[0])
        if matrix[9]:
            sign = matrix[9]
            rotation = [-0.5 * sign, -0.5, -0.5 * sign, 0.5]
            scale = [matrix[2], abs(matrix[4]), 1]
        else:
            rotation = [0, math.sin(angle / 2), 0, math.cos(angle / 2)]
            scale = [math.hypot(matrix[0], matrix[2]), matrix[5], 1]
        scene.props(
            component,
            StaticMesh=mesh["AssetPath"],
            RelativeTransform={
                "location": matrix[12:15],
                "rotation": rotation,
                "scale": scale,
            },
        )
