"""Fixed observation cameras and a separate, collision-driven pedestrian tour."""

import math
from TownLayout import ant, route_key


VIEWPOINTS = {
    "cinema": ((3.4, -1.65, 1.76), (0, -12.5, 4.2)),
    "relief": ((.75, -7.1, 5.65), (0, -12.45, 6.96)),
    "dedication": ((5.27, -10.73, 1.62), (5.26, -12.38, 1.455)),
    "dedication-oblique": ((6.78, -10.92, 1.64), (5.26, -12.38, 1.455)),
    "dedication-street": ((7.0, -7.1, 1.66), (2.8, -12.37, 2.58)),
    "marquee-crest": ((2.9, -3.45, 1.73), (-.10, -9.12, 4.55)),
    "marquee-wing": ((5.4, -6.35, 1.73), (3.95, -9.13, 4.68)),
    "lobby": ((2.21, -13.25, 1.64), (-.2, -17.15, 1.46)),
    "tess": ((-2.55, -12.12, 1.59), (-2.36, -14.1, 1.62)),
    "street": ((3.4, -10.1, 1.66), (12.7, .1, 2.18)),
    "diner": ((11.8, -8.0, 1.8), (14, 0, 2.05)),
    "counter": ((14.01, .55, 1.64), (12.8, 4.14, 1.22)),
    "nora": ((14.06, 2.60, 1.59), (13.18, 3.54, 1.58)),
    "gate": ((-13.37, 5.03, 1.48), (-12.69, 7.06, 1.01)),
    "alley": ((18.8, 11.0, 1.64), (14.0, 6.9, 2.2)),
    "hill": ((30.6, 15.3, 2.78), (26.8, 21.1, 3.9)),
    "overlook": ((40.0, 45.2, 7.07), (4.6, -7.0, 4.9)),
    "june": ((-7.77, -2.56, 1.54), (-8.06, -.66, 1.55)),
}
for person in ("nora", "june", "tess"):
    VIEWPOINTS[person + "-action"] = VIEWPOINTS[person]


def portrait_subjects(actors, scenes):
    views = {}
    for name, region, height in (("Nora", "DinerInterior", 1.57), ("June", "CinemaQuarter", 1.55),
                               ("Tess", "CinemaQuarter", 1.66)):
        actor = actors[region][name]
        entity = next(a for a in scenes[region]["Actors"] if a["Id"] == actor)
        fields = {}
        for component in entity["Components"]:
            if not component["Type"].endswith("Field"):
                continue
            properties = {p["Name"]: p["Value"] for p in component["Properties"]}
            fields[properties["FieldId"]] = properties["Value"]
        walk = math.hypot(fields["walkX"], fields["walkY"]) / fields.get("speed", 1.05)
        rest = fields.get("restSeconds", 3.5)
        work = fields.get("workSeconds", 5)
        clock = {"Offset": fields["phase"], "Period": rest + work + 2 * walk}
        views[name.lower()] = {"FovY": 34, "Subject": {"Actor": actor, "EyeOffset": [-1.16, .20, height + .035],
                             "FocusOffset": [-.012, 0, height]},
                             "Schedule": {**clock, "From": .45, "Until": rest - .2, "Clip": "Idle"}}
        views[name.lower() + "-action"] = {"FovY": 47, "Subject": {"Actor": actor, "EyeOffset": [-2.16, -.49, 1.39],
                                     "FocusOffset": [-.03, 0, 1.06]},
                                     "Schedule": {**clock, "From": rest + walk + .5, "Until": rest + walk + work - .2, "Clip": fields["work"]}}
    return {"Version": 1, "Shots": views}


def walkthrough(actors):
    points = []

    def walk(name, point, **settings):
        points.append({"Name": name, "Feet": ant(point), "Radius": .22, "HeightTolerance": .32, "TimeoutSeconds": 16, **settings})

    def interact(name, point, target, event, value=None, save=False):
        expected = {"Name": event}
        if value is not None:
            expected["Value"] = value
        fields = {"Interact": True, "InteractActor": target, "ExpectEvent": expected}
        if save:
            fields["Checkpoint"] = "save"
        walk(name, point, **fields)
    plaza = actors["CinemaQuarter"]
    diner = actors["DinerInterior"]
    walk("Cinema forecourt", (-2.12, -11.60, .02), RequireRegion="asset://Game/Scenes/CinemaQuarter.antscene")
    interact("Push theatre door", (-2.12, -11.60, .02), plaza["Orpheum entrance 2"], "SwingDoor", "open")
    walk("Enter Orpheum lobby", (-2.14, -13.52, 0))
    interact("Talk to Tess", (-1.96, -14.4, 0), plaza["Tess"], "TownGreeting")
    walk("Leave through open theatre door", (-2.11, -11.56, .02))
    for name, p in (("South walk", (8.5, -11.85, .021)), ("East crossing", (8.5, -6.52, -.12)),
                   ("North curb", (8.5, -1.20, .02)), ("Redbird approach", (14, -1.2, .02))):
                       walk(name, p)
    interact("Push Redbird front door", (14, -1.12, .02), diner["Redbird front door"], "SwingDoor", "open")
    walk("Enter Redbird", (14, 1.38, 0))
    interact("Talk to Nora", (14.02, 3.76, 0), diner["Nora"], "TownGreeting")
    # Turn through the gap between the last stool and the coffee station.
    walk("Pass lunch counter", (14.05, 6.69, 0), Radius=.10)
    walk("Behind counter stools", (15.535, 6.779, 0), Radius=.09)
    interact("Open delivery door", (16.30, 7.41, 0), diner["Redbird delivery door"], "SwingDoor", "open")
    for name, p in (("Back threshold", (16.30, 8.43, .02)), ("Delivery alley", (16.3, 11.08, .02)),
                   ("Service slope", (22, 11.08, .02)), ("Raised landing", (29, 11.08, .90)),
                   ("Cedar Heights entrance", (30.60, 11.08, .90))):
                       walk(name, p)
    hill = [(30.60, 13.00, .90), (30.60, 21.0, 2.02), (30.60, 22.60, 2.02), (32.2, 22.60, 2.02),
          (38.40, 22.60, 3.01), (40.0, 22.6, 3.01), (40.0, 24.2, 3.01), (40, 32.2, 4.21),
          (40, 35.4, 4.21), (40, 43.1, 5.44), (40, 45.2, 5.44)]
    for i, p in enumerate(hill):
        walk("Ascent " + str(i + 1), p)
    interact("Sign lookout register", hill[-1], actors["CedarHeights"]["Lookout guest book"], "LookoutSigned", "Cedar Heights", True)
    for i, p in enumerate(reversed(hill[:-1])):
        walk("Descent " + str(i + 1), p)
    for name, p in (("Service stairs landing", (30.60, 12.55, .90)), ("Return stairs high", (29, 12.55, .90)),
                   ("Return stairs low", (24.55, 12.55, .02)), ("Alley return", (21.7, 11.08, .02)),
                   ("East side passage", (20.30, 11.08, .02)), ("East side walk", (20.30, 3.0, .021)),
                   ("North walk return", (20.30, -1.20, .021))):
                       walk(name, p)
    # Follow the gap between the wayfinding post, lamps and flourished planter near the crossing.
    for name, p in (("East storefronts", (10.5, -1.50, .021)), ("Between planter and streetlight", (6.8, -1.60, .021)),
                   ("Past plaza benches", (1, -.90, .021)), ("West end of plaza", (-4.6, -1.0, .021)),
                   ("Print shop approach", (-7.20, -1.50, .021))):
                       walk(name, p, Radius=.09)
    interact("Talk to June", (-7.74, -1.51, .021), plaza["June"], "TownGreeting")
    for name, p in (("West crossing approach", (-5.60, -1.20, .021)), ("West crossing", (-5.6, -6.5, -.12)),
                   ("South forecourt", (-5.6, -11.63, .021)), ("Complete the circuit", (-2.12, -11.60, .021))):
                       walk(name, p)
    return {"Version": 1, "Waypoints": points}


def camera_tour(points):
    keys = []
    frame = 1
    previous = None
    for index, stop in enumerate(points["Waypoints"]):
        feet = stop["Feet"]
        eye = (feet[1], feet[0], feet[2] + 1.6)
        if previous:
            frame += max(8, round(math.dist(previous, eye) / 2.65 * 60))
        if index + 1 < len(points["Waypoints"]):
            ahead = points["Waypoints"][index + 1]["Feet"]
            target = (ahead[1], ahead[0], ahead[2] + 1.54)
        else:
            target = (0, -12.45, 4.23)
        if math.dist(eye, target) < .15 or math.hypot(target[0] - eye[0], target[1] - eye[1]) < .1:
            target = (eye[0] - .9, eye[1] + 1.2, eye[2])
        keys.append(route_key(frame, eye, target))
        previous = eye
    return {"Version": 1, "Keys": keys}
