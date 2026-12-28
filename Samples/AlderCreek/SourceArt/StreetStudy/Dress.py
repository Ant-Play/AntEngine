"""Non-destructive refinements to the pre-study working copies. Never open an output as its input."""

import bpy, bmesh, numpy as np
from Surface import packed, png, norm, box_filter, tile_noise

RECIPE = {
    "Fired foothill brick": ("brick", (0.95, 0.837, 0.782)),
    "Rusticated brick": ("rustbrick", (0.889, 0.84, 0.797)),
    "Brick courses": ("brick", (0.93, 0.92, 0.94)),
    "Buttercream porcelain": ("polish", (0.758, 0.705, 0.568)),
    "Polished diner chrome": ("nickel", (0.821, 0.823, 0.794)),
    "Blackened steel": ("brushed", (0.091, 0.089, 0.073)),
    "Brushed aluminum": ("brushed", (0.682, 0.714, 0.723)),
    "Brushed champagne brass": ("brushed", (0.701, 0.473, 0.177)),
    "Sea glass counter enamel": ("glaze", (0.061, 0.194, 0.159)),
    "Honed lobby terrazzo": ("terrazzo", (0.977, 0.95, 0.893)),
    "Oxblood pleated vinyl": ("leather", (0.278, 0.028, 0.019)),
    "Muted oxblood plinth": ("grain", (0.094, 0.026, 0.021)),
    "Cherry piping": ("grain", (0.32, 0.041, 0.026)),
    "Chalkboard": ("coal", (0.025, 0.042, 0.041)),
    "Checker charcoal": ("glaze", (0.056, 0.068, 0.065)),
    "Brush nickel": ("nickel", (0.73, 0.738, 0.726)),
    "Malted milk teal": ("glaze", (0.058, 0.157, 0.143)),
    "Redbird china": ("polish", (0.88, 0.825, 0.71)),
    "Diner golden oak": ("timber", (0.672, 0.535, 0.339)),
    "Salvaged fir": ("timber", (0.591, 0.466, 0.338)),
    "Market display glazing": ("glass", (0.315, 0.407, 0.376)),
    "Indiana limestone": ("concrete", (0.591, 0.521, 0.404)),
    "Vehicle nickel": ("chrome", (0.81, 0.811, 0.767)),
    "Hub steel": ("nickel", (0.454, 0.493, 0.492)),
    "Vulcanized sidewalls": ("sidewall", (0.029, 0.028, 0.025)),
    "Porcelain whitewall compound": ("sidewall", (0.70, 0.661, 0.504)),
    "Tread face": ("rubber", (0.025, 0.026, 0.025)),
    "Flocked weather seal": ("rubber", (0.017, 0.017, 0.014)),
    "Pearl white hardtop": ("gloss", (0.737, 0.663, 0.508)),
    "Chestnut upholstery": ("leather", (0.171, 0.065, 0.026)),
    "Wheat bolsters": ("leather", (0.344, 0.173, 0.076)),
    "Dashboard satin black": ("grain", (0.033, 0.036, 0.032)),
    "Sealed beam lens": ("reflector", (0.41, 0.46, 0.433)),
    "Lens prisms": ("reflector", (0.182, 0.197, 0.184)),
    "Street lamp painted iron": ("brushed", (0.082, 0.092, 0.084)),
    "Street lamp rim bronze": ("brushed", (0.293, 0.182, 0.058)),
    "Weathered zinc downpipe": ("nickel", (0.316, 0.347, 0.307)),
    "Street lamp opal glazing": ("polish", (0.718, 0.645, 0.479)),
    "Street lamp bracket": ("brushed", (0.089, 0.093, 0.08)),
    "Traffic marking off-white": ("traffic", (0.778, 0.752, 0.665)),
    "Traffic marking oxidized amber": ("traffic", (0.818, 0.503, 0.063)),
    "Storm drain cast iron": ("brushed", (0.157, 0.132, 0.102)),
    "Alder ridged gray bark": ("bark", (0.921, 0.946, 0.917)),
    "Alder branch silver bark": ("bark", (0.856, 0.876, 0.815)),
    "Back lane wash concrete": ("stone", (0.379, 0.346, 0.292)),
    "Curb recess and repair": ("concrete", (0.159, 0.15, 0.126)),
    "Curb sand concrete": ("stone", (0.487, 0.456, 0.391)),
    "Public bench oiled slats": ("timber", (0.903, 0.759, 0.562)),
    "Public bench cast ends": ("brushed", (0.094, 0.091, 0.075)),
    "Planter endgrain": ("timber", (0.571, 0.48, 0.406)),
    "Planter honey cedar": ("timber", (0.871, 0.712, 0.541)),
    "Oiled shelving": ("timber", (0.505, 0.412, 0.322)),
    "Cypress painted timber": ("glaze", (0.028, 0.124, 0.114)),
    "Tea rose lobby plaster": ("plaster", (0.531, 0.353, 0.272)),
    "Orpheum spun brass": ("brushed", (0.537, 0.316, 0.093)),
    "Orpheum lacquered green": ("glaze", (0.019, 0.085, 0.067)),
    "Cardinal red vitreous": ("gloss", (0.362, 0.032, 0.019)),
    "Alder Walk natural cut stone": ("concrete", (0.451, 0.417, 0.342)),
    "Barn weatherboards": ("timber", (0.557, 0.132, 0.059)),
    "Graphite slate": ("brushed", (0.091, 0.12, 0.127)),
    "Galvanized roof seams": ("nickel", (0.222, 0.211, 0.184)),
    "Creek oak boards": ("timber", (0.563, 0.406, 0.274)),
    "Creek mill siding": ("timber", (0.717, 0.258, 0.158)),
    "Creek forged fittings": ("brushed", (0.05, 0.061, 0.052)),
    "Creek antique gold": ("nickel", (0.583, 0.319, 0.105)),
    "Creek polished steel": ("nickel", (0.659, 0.675, 0.685)),
    "Creek glazed earthenware": ("glaze", (0.26, 0.067, 0.027)),
    "Orpheum forecourt paver 1": ("concrete", (0.407, 0.31, 0.203)),
}


def choose(mat):
    name = mat.name
    if name in RECIPE:
        return RECIPE[name]
    base = tuple(mat.diffuse_color[:3])
    if name.startswith("Baked lacquer"):
        return "paint", {
            "pear": (0.042, 0.231, 0.175),
            "butter": (0.489, 0.229, 0.046),
            "harbor": (0.028, 0.093, 0.137),
            "merlot": (0.218, 0.016, 0.009),
            "delivery": (0.322, 0.052, 0.024),
        }[name.split()[-1]]
    if name.startswith("Lower sill"):
        return "paint", base
    if "stripe" in name or name in ["Unbleached sailcloth", "Oatmeal canvas"]:
        return "fabric", tuple(c * 0.857 for c in base)
    if "limewash" in name or "aged exterior finish" in name or "spandrel" in name:
        return "plaster", tuple(min(1, c * 0.904) for c in base)
    if (
        "painted millwork" in name
        or "window paint" in name
        or "painted clapboard" in name
        or "enameled fascia" in name
    ):
        return "glaze", tuple(min(1, c * 0.811) for c in base)
    if "stone and sill" in name or "Orpheum forecourt paver" in name or "standing curb" in name:
        return "concrete", base
    if "stone asphalt shingle" in name:
        return "stone", base
    if "reflection " in name and name.startswith("Sash"):
        return "gloss", tuple(c * 0.854 for c in base)
    return None


def prune_nodes(material):
    graph = material.node_tree
    for node in list(graph.nodes):
        if node.type not in ("BSDF_PRINCIPLED", "OUTPUT_MATERIAL"):
            graph.nodes.remove(node)
    shader = graph.nodes.get("Principled BSDF")
    return shader


def trim_faces(obj, test):
    mesh = bmesh.new()
    mesh.from_mesh(obj.data)
    names = [m.name for m in obj.data.materials]
    dead = [f for f in mesh.faces if test(names[f.material_index], f.calc_center_median())]
    if dead:
        bmesh.ops.delete(mesh, geom=dead, context="FACES")
    mesh.to_mesh(obj.data)
    mesh.free()
    obj.data.update()


def stretch(obj, material, axis, limit, delta):
    # Free the interior of the reveal while preserving the stone apron and piers.
    ids = set()
    mesh = obj.data
    for f in mesh.polygons:
        if mesh.materials[f.material_index].name == material:
            ids.update(f.vertices)
    for i in ids:
        pt = mesh.vertices[i].co
        if pt[axis] < limit:
            pt[axis] += delta
    mesh.update()


def paving(ob, group, maps):
    mat = ob.data.materials[0]
    t = [node for node in mat.node_tree.nodes if node.type == "TEX_IMAGE"]
    road = group in ("Macadam", "ChipSeal", "RoadMend")
    if group == "SierraFired":
        # Retain the measured brick joint positions. The scan contributes only
        # mineral microvariation, not a second set of mismatched mortar lines.
        source = "brick_wall_09"
    else:
        source = "asphalt_02" if road else "concrete_floor_worn_001"
    base, normal, orm = maps.source(source, 2048)
    rng = np.random.default_rng(143)
    wide = tile_noise(2048, 9, 7, rng)
    dust = tile_noise(2048, 344, 325, rng)
    variation = base.mean(axis=2)
    if group == "SierraFired":
        variation = variation - box_filter(box_filter(variation, 2), 4)
    else:
        variation = variation - variation.mean()
    # The sculpt, its matching normal map and the VT identifiers stay intact.
    for node in t:
        im = node.image
        width, height = im.size
        raw = np.empty(width * height * 4, np.float32)
        colorspace = im.colorspace_settings.name
        im.colorspace_settings.name = "Non-Color"
        im.pixels.foreach_get(raw)
        data = raw.reshape(height, width, 4)[:, :, :3].copy()
        im.colorspace_settings.name = colorspace
        if width != 2048 or height != 2048:
            raise ValueError((im.name, width, height))
        title = im.name.lower()
        if "normal" in title:
            data = norm(data * 0.73 + normal * 0.27, 1.16)
            kind = "normal"
        elif "orm" in title or "rough" in title or "surface" in title or "response" in title:
            data[:, :, 1] = np.clip(
                data[:, :, 1] * 0.69 + orm[:, :, 1] * 0.31 + wide * 0.041 + variation * 0.267, 0.27, 0.989
            )
            kind = "orm"
        else:
            if road:
                data = data * 0.77 + base * 0.161 + np.array([0.015, 0.014, 0.009])
                data += (0.014 * wide + 0.04 * dust + variation * 0.385)[..., None]
            elif group == "SierraFired":
                data = data * np.array([0.915, 0.94, 0.969]) + (variation * 0.71 + wide * 0.028)[..., None]
            else:
                data = (
                    data * 0.834
                    + normal[:, :, 2:] * 0.019
                    + (variation * 0.78 + 0.029 * wide + 0.021 * dust)[..., None]
                )
            kind = "color"
        path = maps.root / (group + "-" + kind + ".png")
        png(path, packed(data))
        new = bpy.data.images.load(str(path), check_existing=False)
        new.colorspace_settings.name = colorspace
        for k, v in im.items():
            new[k] = v
        old = im.name
        im.name = "pre-study." + old
        new.name = old
        new.pack()
        new.filepath_raw = "//SurfaceMaps/" + path.name
        node.image = new
        print("Layer", old, kind, flush=True)


def refine(group, export, maps):
    items = {o["antId"]: o for o in export.all_objects if o.type == "MESH"}
    if group in ["Macadam", "ChipSeal", "RoadMend", "Terrazzo", "BroomFinish", "SierraFired"]:
        paving(next(iter(items.values())), group, maps)
        return
    if group == "MainStreet":
        # Move the dark frontage and the front wall of each shop behind the new display case.
        for shop in ("bakery", "market"):
            ob = items["street." + shop + ".store"]
            stretch(ob, "Store recess", 1, 1.22, 2.686)
            for v in ob.data.vertices:
                if abs(v.co.y - 0.955) < 0.001:
                    v.co.y = 3.698
            ob.data.update()
        trim_faces(
            items["street.bakery.stock"],
            lambda m, p: (
                m in ("Brioche", "Golden crust", "Dark chocolate", "Cherry preserve", "Sign lettering glazeware")
                and p.z < 1.9
            )
            or (m in ("bakery painted millwork", "Warm shadow reveal") and p.y > 0.625 and p.z < 2.25),
        )
        trim_faces(
            items["street.market.stock"],
            lambda m, p: p.y > 0.16
            and p.y < 0.60
            and 0.826 < p.z < 1.93
            and m not in ("Salvaged fir", "Aged copper coping"),
        )
        # Preserve parking meters and utility fittings. The fireplugs are replaced by measured castings.
        trim_faces(
            items["street.fittings"],
            lambda m, p: any(
                abs(p.x - x) < 0.31 and abs(p.y - y) < 0.31
                for x, y in ((6.9, -2.42), (16.38, -10.48), (-15.48, -2.31), (-7.29, -2.32))
            ),
        )
    elif group == "Dressing":
        trim_faces(
            items["room.redbird.bar"],
            lambda m, p: p.x > 4.79 and p.x < 5.09 and (2.017 < p.z < 2.390 or 2.52 < p.z < 2.90),
        )
        trim_faces(items["room.redbird.place"], lambda m, p: p.x > 2.48 and p.z > 1.115)
    elif group == "Redbird":
        trim_faces(items["redbird.counter"], lambda m, p: m in ("Baked pastry", "Cherry pie filling"))
        # Reduce the chrome cake stand to a 47 cm rim without changing its height.
        for v in items["redbird.counter"].data.vertices:
            if v.co.z > 1.1168 and (v.co.x - 3.16) ** 2 + (v.co.y - 2.07) ** 2 < 0.40**2:
                v.co.x = 3.16 + (v.co.x - 3.16) * 0.64
                v.co.y = 2.07 + (v.co.y - 2.07) * 0.64
        trim_faces(items["redbird.tables"], lambda m, p: p.z > 0.85)
        # Turned bases and cream bands get a finer radial finish on the upholstery.
        for obj in (items["redbird.counter"], items["redbird.booths"]):
            if "BEVEL" in [m.type for m in obj.modifiers]:
                m = next(m for m in obj.modifiers if m.type == "BEVEL")
                m.segments = 4
                m.width = min(m.width, 0.0065)
    elif group == "PublicRealm":
        from Trees import ridge

        ridge(items)
    elif group == "Harvest":
        # The seasonal flags made every vista read as a decorative model. Keep
        # the original wire, brackets and lamp sockets at real-world scale.
        trim_faces(items["harvest.street.festival"], lambda m, p: m.startswith("Creek poppy"))
    done = set()
    for ob in list(export.all_objects):
        for m in list(ob.data.materials):
            if m is None or m.name in done:
                continue
            done.add(m.name)
            layer = choose(m)
            if not layer:
                continue
            key, tint = layer
            shader = m.node_tree.nodes.get("Principled BSDF")
            if key == "glass":
                shader.inputs["Alpha"].default_value = 0.141
                shader.inputs["Specular IOR Level"].default_value = 0.316
                shader.inputs["Roughness"].default_value = 0.137
                continue
            prune_nodes(m)
            maps.apply(m, key, tint, vt=key in ("brick", "rustbrick", "plaster", "leather", "concrete", "timber"))
            if key == "paint":
                shader.inputs["Coat Weight"].default_value = 0.855
                shader.inputs["Coat Roughness"].default_value = 0.147
            if key in ("fabric", "leather", "grain"):
                m["antFabricSheen"] = 0.18
            if key in ("chrome", "nickel", "polish"):
                shader.inputs["Specular IOR Level"].default_value = 0.384
    print(group, "materials", len(done), "maps", len(maps.images), flush=True)
