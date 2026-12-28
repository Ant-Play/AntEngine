# Alder Creek public realm and residential hillside

`PublicRealm.blend` holds the north square, south cinema forecourt, two-way road and crossings, sidewalks, service lane, stairs, ramp, fixtures and alders with tapered branches and cutout foliage. It is authored in Alder Creek world coordinates with the Orpheum entrance at `(0, -12.45, 0)` facing +Y. `Hillside.blend` holds four independent houses, the garden grade, retaining walls and the continuous route to Lookout House’s roof. Its geometry is local to the residential entrance. Translate the entire hillside by `(30.60, 13.0, 0.84)` in Blender world coordinates.

Both files use meters, +Z up, and -Y toward the front façade. `Export` contains the complete module. Named subcollections can be linked and instanced independently. Their Blender collection asset pivots are the anchors recorded in the route JSON files. Objects remain separately editable with stable `antId`, mesh UVs, and material slots. The preview cameras, light and base are outside `Export`. The mount axis for a complete import is `Ant = (Blender Y, Blender X, Blender Z)`, so the hillside insertion offset in Ant is `(13.0, 30.60, 0.84)`.

## Runtime assembly coordinates

| Location | Blender world `(X, Y, Z)` | Ant world `(X, Y, Z)` |
| --- | --- | --- |
| Orpheum forecourt at doorway | `(0.0, -12.45, 0.024)` | `(-12.45, 0.0, 0.024)` |
| Crosswalk at north sidewalk | `(8.5, -1.20, 0.021)` | `(-1.20, 8.5, 0.021)` |
| Crosswalk at south sidewalk | `(8.5, -11.85, 0.021)` | `(-11.85, 8.5, 0.021)` |
| West crosswalk at north sidewalk | `(-5.60, -1.20, 0.021)` | `(-1.20, -5.60, 0.021)` |
| West crosswalk at south sidewalk | `(-5.60, -11.85, 0.021)` | `(-11.85, -5.60, 0.021)` |
| Redbird front door approach | `(14.0, -0.03, 0.021)` | `(-0.03, 14.0, 0.021)` |
| Redbird service-door threshold | `(16.30, 7.92, 0.02)` | `(7.92, 16.30, 0.02)` |
| Redbird east return walk behind restaurant | `(20.30, 11.08, 0.021)` | `(11.08, 20.30, 0.021)` |
| Redbird east return walk at sidewalk | `(20.30, -1.20, 0.021)` | `(-1.20, 20.30, 0.021)` |
| Service lane east turn | `(16.30, 11.08, 0.02)` | `(11.08, 16.30, 0.02)` |
| Service ramp bottom | `(22.0, 11.08, 0.02)` | `(11.08, 22.0, 0.02)` |
| Service ramp top | `(29.0, 11.08, 0.90)` | `(11.08, 29.0, 0.90)` |
| Residential entrance | `(30.60, 13.0, 0.90)` | `(13.0, 30.60, 0.90)` |
| First landing center | `(30.60, 22.60, 2.02)` | `(22.60, 30.60, 2.02)` |
| Second landing center | `(40.0, 22.60, 3.01)` | `(22.60, 40.0, 3.01)` |
| Lookout terrace center | `(40.0, 33.8, 4.21)` | `(33.8, 40.0, 4.21)` |
| Roof approach end | `(40.0, 43.1, 5.44)` | `(43.1, 40.0, 5.44)` |
| Standing point inside roof deck | `(40.0, 45.2, 5.44)` | `(45.2, 40.0, 5.44)` |

The cinema approach follows the south sidewalk east to the crosswalk, heads north across the road and then turns east to reach Redbird’s front door. The north square keeps its view toward the cinema open. The Redbird back route runs north to the service lane and east through the ramp. The residential climb runs north, turns east at the first landing, and turns north again at the second landing. The final incline meets the timber roof deck at the same height. The six service steps are a parallel route to the high landing. The measured route uses the 2.16 m service ramp and then the 3.20 m hillside ramps. The home plots are separate from the public right of way. Their external doors, stormwater pipes and porch steps are authored meshes.

On the return, leave the service lane at `X=20.30`. The 1.69 m paved east walk from `Y=10.043` to `Y=-0.04` connects to the north sidewalk. Continue west past Printworks and use the second crossing at `X=-5.60` to return to the cinema forecourt. Both crossings have separate north and south curb ramps.

## Collision and export

The `*.route.json` files give bounds and elevations for the public road, curb ramps, service approaches, hillside ramps, landings and roof. A box ramp proxy aligns its long axis to the 3D vector from `start` to `end`. Use the provided width and authored thickness. With `up` projected onto the normal plane of the long axis, the center is the segment midpoint minus `up * thickness / 2`. The surface knots describe the top of the collision volume. Guard centerlines name their base positions, width and height. At the roof approach leave the 3.24 m entry open between the two front guards. `retainingWalls` provides top and bottom edge elevations. `shellWalls` and porch rail data describe individual house blockers. Foliage, raised flower beds, benches and lamp poles have separate anchors or bounding volumes.

The independent `Surrounding Sierra foothills` collection provides multi-scale terrain, a packed variation map and low-poly ridge vegetation. Its inner ground runs below the road at the town center and the hills rise beyond it. `TownTerrain.py` derives a heightfield from the published `district.horizon.foothills` visual triangles. Its companion `district.homes.terrain` heightfield uses the Cedar Heights additive scene transform and meets the persistent foothill ground at the garden's graded outer edge.

Use the existing Blender to Ant exporter with `--collection Export --apply-modifiers` for each module. Choose a named subcollection when exporting a single house. Since glTF export preserves world geometry in the open file, rebase an individual house by its asset anchor if the native scene will position multiple instances. The as-authored house footprints, façade depths and doorway positions are in `Hillside.route.json`.

## Rebuild and checks

Run Blender in the background with `BuildDistricts.py` and `--asset PublicRealm` or `--asset Hillside`. Each build checks stable exported identities, evaluated triangle counts, material slots, mesh UVs, and floor height and head clearance along the authored routes. `--receipt` saves the full inspection. `--contract` saves a compact collision and assembly file. Preview output is optional and uses the included Cycles cameras.

```powershell
$district = 'G:\AntEngine\Samples\AlderCreek\SourceArt\Districts'
$evidence = 'G:\AntEngine\out\m35\districts'
$env:BLENDER_USER_RESOURCES = "$evidence\blender-user"
$env:XDG_CACHE_HOME = "$evidence\blender-cache"
$env:TEMP = "$evidence\tmp"
$env:TMP = $env:TEMP
$env:PYTHONDONTWRITEBYTECODE = '1'
New-Item -ItemType Directory -Path $env:TEMP -Force | Out-Null
& 'G:\Blender\blender.exe' --background --factory-startup --python-exit-code 1 `
   --python "$district\BuildDistricts.py" -- --asset Hillside `
   --output "$district\Hillside.blend" --receipt "$evidence\Hillside.json" `
   --contract "$district\Hillside.route.json" --cache "$evidence\cache" `
   --preview "$evidence\previews"
```

## Market Row, the valley and the two interior sets

Place [MainStreet.blend](MainStreet.blend) at the origin with PublicRealm. Its `Export` collection includes the five storefronts, parked cars, street furniture, shop displays, rail-side workshops and roadside planting. The two bends continue the main road into the trees. [RoadProfile.py](RoadProfile.py) defines the cross slope used for road vertices, lane paint and tyre contact. [MainStreet.route.json](MainStreet.route.json) stores collider centers and full sizes in Blender metres. [TownLayout.py](../../TownLayout.py) swaps X/Y and halves the sizes when creating the native boxes. Keep the western gap to the field and the Redbird service passage clear.

[Dressing.blend](../Architecture/Dressing.blend) contains two sets in their respective room coordinates. The names under `room.redbird.` belong on the dining room actor in DinerInterior. The names under `room.orpheum.` share the lobby actor's rotation and offset in CinemaQuarter. The sets overlap when viewed together at the local origin. Isolate the matching collection when editing.

With the process environment in the example above, generate review copies using the following commands. The survey is separate from the Blender file. When moving a blocking object, update its native collider as well and check the result with `VerifyStreet.py`. The standard import path keeps authored scenes and their IDs.

```powershell
& 'G:\Blender\blender.exe' --background --factory-startup --disable-autoexec --python-exit-code 1 `
   --python "$district\..\BuildStreetLife.py" -- --asset MainStreet `
   --output "$evidence\MainStreet.blend" --receipt "$evidence\MainStreet.json" `
   --contract "$evidence\MainStreet.route.json" --cache "$evidence\cache"
& 'G:\Blender\blender.exe' --background --factory-startup --disable-autoexec --python-exit-code 1 `
   --python "$district\..\BuildStreetLife.py" -- --asset Dressing `
   --output "$evidence\Dressing.blend" --receipt "$evidence\Dressing.json" --cache "$evidence\cache"
```

## South Main Street neighbors

`StreetNeighbours.blend` is a single `Export` group in Blender world coordinates. Place it at the world origin. Hansen Hardware and Alder Apothecary flank the Orpheum on the west. Foothill Trust and Elm House continue the street to the east. All four face `+Y` from `Y=-12.45`. The water tower at `(-28.60, -16.0, 0)` marks the west end. The route file lists four wall blockers per shop, the entry aprons, inset party walls and the tower footing. The entry thresholds connect to the existing south sidewalk. The window bays contain clear panes over recessed display geometry. The storefronts are closed exterior shells for this route.

`BuildStreetNeighbours.py` takes `--output`, `--cache`, `--contract`, `--receipt` and optional `--preview`. The preview appends the current PublicRealm, Hillside, Orpheum, Redbird and Printworks sources, and checks both crosswalk routes and the west approach sightline to the tower. This reference scene is used only for rendering and checks. The saved export contains the four shops, party walls and landmark. Use the same Blender-to-GLB `--collection Export --apply-modifiers` workflow as the other modules.

## Vehicles and high-density surfaces

[MotorCourt.py](MotorCourt.py) assembles each complete parked vehicle. [CoachPanels.py](CoachPanels.py) defines the shell and real wheel openings, [Greenhouse.py](Greenhouse.py) the windows and interior, [RunningGear.py](RunningGear.py) the radial profiles and tread blocks, and [CoachTrim.py](CoachTrim.py) the grille, lenses and plates. The five bodies are independently tagged for virtual geometry. The registration numbers are separate objects. Compare the profile through both windows when editing the roof or belt line.

The six relief masters are local meshes. Place them through [StreetPaving.py](../../StreetPaving.py), which uses the surveyed street profile. Macadam, ChipSeal and RoadMend replace the original road slab. Terrazzo and BroomFinish replace the concrete walk strips. Keep the joint bed, terracotta forecourts, ramps and curbs. SierraFired runs vertically on the exposed walls. The game does not draw the two original slab meshes in these areas.

```powershell
foreach ($name in 'Macadam','ChipSeal','RoadMend','BroomFinish','Terrazzo','SierraFired') {
    & 'G:\Blender\blender.exe' --background --factory-startup --disable-autoexec --python-exit-code 1 `
        --python "$district\..\BuildPavement.py" -- --asset $name `
        --output "$evidence\$name.blend" --cache "$evidence\$name-maps"
    if ($LASTEXITCODE -ne 0) { throw "Blender failed for $name" }
}
```

The imported XY lattice, material section, grid dimensions, continuous height, and triangle winding determine whether a surface can use the structured cluster path. The standard virtual geometry builder remains available if edits invalidate those conditions. After changing an authored shape or layout, use the [density and contact checks](../../../../docs/architecture/alder-creek-coachwork.md) against the cooked copy.
