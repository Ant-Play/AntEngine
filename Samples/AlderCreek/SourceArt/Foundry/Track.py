"""Metric track alignment shared by the artist collection and collision assembly."""
from RoadProfile import road_z

CENTRE=-6.49
GAUGE=1.138
RADIUS=.317
AXLE=1.441
TOP=road_z(CENTRE+GAUGE*.5)+.0068
POLES=(-24.59,-14.99,-3.166,6.351,17.629,27.392,34.27)
SPAN=3

def support(i):
    return -2.615 if i%2==0 else -10.269

