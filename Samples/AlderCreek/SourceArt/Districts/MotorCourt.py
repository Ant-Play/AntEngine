"""Original series of two-tone coupes and delivery pickups, nose along +X."""

from CoachPanels import side, upper
from CoachSurface import Finish, Shell
from CoachTrim import mask, plates
from Greenhouse import greenhouse, upholstery
from RoadProfile import road_z
from RunningGear import TRACK, wheels


PARKING = (
    ("pear", 0.44, -4.08, -1, (0.060, 0.355, 0.281), False),
    ("delivery", 18.44, -8.85, 1, (0.461, 0.036, 0.013), True),
    ("butter", -12.6, -4.16, -1, (0.788, 0.371, 0.067), False),
    ("harbor", 28.6, -4.15, -1, (0.041, 0.149, 0.232), True),
    ("merlot", -20.1, -8.86, 1, (0.206, 0.011, 0.022), False),
)


def parked_car(export, palette, spec):
    name, x, y, sign, color, pickup = spec
    f = Finish(palette, name, color)
    car = Shell(
        "Parked " + ("delivery truck " if pickup else "touring coupe ") + name, "street.auto." + name, 1.2
    )
    for s in (-1, 1):
        side(car, f, s, pickup)
    upper(car, f, pickup)
    greenhouse(car, f, pickup)
    upholstery(car, f, pickup)
    mask(car, f, pickup)
    patches = wheels(car, f, pickup)
    # Fit each axle to the surveyed crown and flatten the four contact patches.
    left, right = road_z(y - TRACK), road_z(y + TRACK)
    slope = (right - left) / (2 * TRACK)
    height = (left + right) / 2 - 0.008
    car.vertices = [(x + sign * u, y + sign * v, height + z + slope * sign * v) for u, v, z in car.vertices]
    for a, b in patches:
        for i in range(a, b):
            u, v, z = car.vertices[i]
            car.vertices[i] = (u, v, max(z, road_z(v) - 0.001))
        if abs(min(z - road_z(v) for u, v, z in car.vertices[a:b])) > 0.0011:
            raise ValueError(f"{name}: tyre misses the road")
    car.finish(export, virtual=True)
    plates(export, name, x, y, sign, f, height, slope)
