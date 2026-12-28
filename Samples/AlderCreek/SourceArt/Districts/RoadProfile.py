"""Shared cross slope in Blender metres, measured from the south gutter."""

CARRIAGEWAY = ((-9.9, -0.148), (-8.8, -0.139), (-6.5, -0.111), (-5.1, -0.128), (-3.0, -0.155))


def road_z(y):
    for (a, ha), (b, hb) in zip(CARRIAGEWAY, CARRIAGEWAY[1:]):
        if a <= y <= b:
            return ha + (y - a) / (b - a) * (hb - ha)
    raise ValueError(f"Outside the two gutters at y={y}")
