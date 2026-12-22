# Markers in the world over map icons (1.4.3)

`world_marker.dylib` draws a small arrow and the distance in metres over the targets of map icons that ask for it
(`map.icon_add3` with option 2), only while no terrain and no building is before the target. Nothing is drawn when that
is not certain. Not in `make all`: on trial.
Seen in a game on 2026-12-22: hidden by a wall, back in clear sight, the distance of its own kept (150 m on, 4.1 m off,
150 m on again), a high free camera.

Build and test, nothing installed (Python 3.14 for the test's physics masks, read from your own game files):

    make -f optional/world_marker/build.mk APP=<app> world-marker
    make -f optional/world_marker/build.mk APP=<app> LIVE_MAP=<copy of map.dylib> world-marker-test
    make -f optional/world_marker/build.mk LIVE_SDK=<sdk.dylib in> NEW_SDK=<new one> LIVE_DATA=<nodes.txt, enums.txt> world-marker-contract

| File | What it is |
| --- | --- |
| `world_marker.c` | the library: when a marker may show, the few rays a frame, the commands below |
| `view.h` | the camera: the view object of the game's own `QueryActorIsInScreen`, its places taken from the instructions of the code that reads and writes it; each refusal has a name |
| `label.h` | the arrow and the digits as the loader's marks |
| `world_marker_test.m`, `nodes_contract_test.c` | the tests |
| `masks_test.py` | the ray masks against the game's files: its physics configuration, every actor's collision bodies, the fixed world's; and the masks for the test's scene |

## Commands (`tools/zn world_marker ...`)

| Command | What it does |
| --- | --- |
| `world_marker` | how it stands: drawn or why not, the camera's numbers, how often it was read or refused and why, each target's last answer |
| `world_marker test` | one fixed target on level ground 8 to 12 m left of the player and 2 to 6 m forward, nothing standing there; the log says where, and how far to turn when it is beside the picture |
| `world_marker test <x> <y> <z> [<metres>]` | one fixed target at that place, shown up to that far from Link |
| `world_marker distance <id> <metres>` | that one marker (`map.icon_add3`'s answer) shows up to so many metres from Link; `test` for the id: the test's target; `default` for the metres: 150 again |
| `world_marker here` | one where the player stands (walk 4 m away) |
| `world_marker clear` | the test's target out again |

## A marker's own distance

Each marker may have its own farthest distance, over 4 and up to 9999 m, measured from Link and not from the camera;
without one it is 150 m. It is the marker's alone: its icon on the maps stays as it is, and so do the other markers. It
is kept in this library, for this session, till the library is loaded again. Far away the game has no collision loaded:
there the marker stays out whatever its distance, as nothing is known of what is before it.

## The camera

The first build (2026-12-22) was loaded in the game and refused every reading of the camera while `follow_cam`'s shoulder
place with 25 degrees more view was on. It took the picture's shape from the view object's four side planes and refused
one leaning more than 0.001. The game makes these planes in 32-bit floats from points 0.1 m and kilometres away; they
lean by up to some hundredths, by an amount that jumps with the exact view angle and near and far, and is the same in
every frame while these stay. With a far 25,000 and more times near only a few angles in a hundred pass, so a view at
rest is refused for good, and one that eases over 25 degrees passes in some frame: as the game's log had it (refused for
a minute, then taken in the second `follow_cam` gave the camera back for a climb). Now the projection matrix beside them is used, which is exact, and
the planes only tell whose camera it is. The test runs the game's own frustum code (from its file, in the test's process)
for 300 cameras: the first rule refuses 230 of them, this one none.

## What hides a marker

- terrain, cliffs, cave walls and ceilings, buildings, bridges, fixed rocks: before its tip or its text
- no such ground found under the target: its collision is not loaded, so nothing is known. Under the camera none is
  asked for: a free camera may be as high as it likes, over an abyss, too
- no answer from the physics, or an SDK that does not know the mask
- the picture's edges, the minimap, nearer than 4 m from Link, farther than 150 m or than its own distance, a nearer marker in the same place
- a menu, the full map, a scene, the minimap switched off, a shrine, a large dungeon

Not Link, characters, enemies, animals, trees and other plants, nor loose things. A wall behind one of them still hides
it: the mask is part of the ray, so the ray goes on through them to the wall.

### How the game tells them apart

Each collision body is in one layer, and a ray takes a mask of layers (`QueryPhysicsRayCastEntity`, `LayerHitMask`).

| Layer | What is in it | `CanBeMiasma` | `HitOnlyGround` | `SoundOcclusion` | `FilterCameraBody` |
| --- | --- | --- | --- | --- | --- |
| `GroundHighRes`, `GroundHighResSmooth` | terrain, cliffs, caves, buildings, bridges | hits | hits | hits | hits |
| `GroundHighResRough` | the same bodies once more, for feet; never alone | | hits | hits | hits |
| `GroundObject` | felled trunks, planks, Zonai devices, doors, breakable rocks; the bodies of Taluses, dragons, evil trees; unseen helper volumes about houses | | hits | hits | hits |
| `GroundStaticTree`, `LowTree` | trees | | hits | | hits |
| `Player`, `Character`, `HugeCharacter`, `Friendly`, `Object`, `SmallObject` | Link, NPCs, enemies, animals, companions, things | | | | hits |

`CanBeMiasma` is the only one of the game's 129 masks with the fixed layers and none of the rest. The line of sight uses
it, and so does the look for ground under the target: were the terrain not in it, no marker would show.

### Known limits

- Closed doors, gates and breakable rocks do not hide a marker: to the game they are in one layer with felled trunks and
  Taluses, and the ray's node does not say which of them it hit.
- These do, though they are plants or alive: tree stumps, the hollow giant trees (`TreeGiantHollow`), `TreeGashamahi`,
  the depths' largest tree and two of its weeds, Molduga, one trader's donkey. The game has them as fixed ground.
- A free camera far from Link: a wall whose collision the game has not loaded does not hide a marker.
- Leaves, grass, cloth and smoke have no collision; they never hide one.
