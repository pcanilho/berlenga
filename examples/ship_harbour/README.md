# Ship harbour

A ship sails one lap of a rectangular harbour. Every stop on the way is one or two PhysX features doing something you
can bump into, break or set swinging. It is made for phones: the Mobile renderer, held sideways.

    berlenga --path examples/ship_harbour --import
    berlenga --path examples/ship_harbour

The first line is needed once, or open the project in the editor: it makes the class names known.

The autopilot sails the lap. Drag sideways to steer, tap anything to fire the cannon at it, and let go to hand the helm
back.

## On an iPhone

Needs a Mac with Xcode and a free Apple account.

1. Export the `iOS` preset, or take the `ship_harbour-xcode` artifact of an *Examples (iPhone)* run, and open
   `ship_harbour.xcodeproj`.
2. Under Signing & Capabilities choose your Personal Team, and change the bundle identifier if Xcode says it is taken.
3. Connect the phone, choose it at the top of the window and press Run. The phone asks once for Developer Mode
   (Settings > Privacy & Security) and once to trust you as the developer (Settings > General > VPN & Device
   Management).
4. Turn Low Power Mode off, since it holds the screen at 60.

An app signed with a free account runs for 7 days. `frame_times.csv` is in the Files app, under On My iPhone.

For the app on TestFlight see [`ship_harbour_ios`](../ship_harbour_ios).

## The benchmark

There is one loading screen, at the start. Behind it the app makes every stop, shows each one once so that all shaders are
compiled, and waits for the sea's last shader. Nothing is made, freed or compiled after that. Benchmark at the top left
puts the ship back at its berth, mends the stops it has worn, and sails one lap by itself. The 3D picture is 540 lines high on every phone, dynamic resolution is off and the
frame rate runs up to the screen's own.

The results are the average frame rate, that of the slowest hundredth of the frames, each stop's with its time on the
graphics chip and on the processor, every frame over 50 ms with what happened in it, the shaders
the phone had to build, and the biggest costs on the graphics chip where the phone reports them. Share results opens the phone's share sheet with
`ship-harbour-results.txt`, a page of plain text.

The costs are read for half a second at every stop. Reading them takes a little time itself, so those frames don't count
towards the frame rates.

From the command line, `-- --benchmark` runs it at once and quits, and `--results=PATH` keeps the text:

    berlenga --path examples/ship_harbour -- --benchmark --results=results.txt

Results compare only within one benchmark number (`Benchmark.VERSION`): raise it when the lap or a setting changes.

## The lap

| Stop | Scene | Nodes to look at |
|---|---|---|
| Harbour | `stops/quay.tscn` | `PhysXCloth3D` flags, a crane's load on a chain of `PinJoint3D` |
| Drifting cargo | `stops/cargo.tscn` | `PhysXBuoyancy3D` on crates and barrels, a boom of buoys that parts |
| Rubber pillars | `stops/pillars.tscn` | `SoftBody3D` tubes that keep their volume: the hull bends them aside, they spring back |
| Smoke floats | `stops/smoke.tscn` | `PhysXFlow3D` smoke from four drifting drums, which the hull parts and drags along, and one on the pier with its shadow |
| Winched gate | `stops/gate.tscn` | `PhysXVehicle3D` pulls a `HingeJoint3D` gate open with `PhysXWinch3D`; `PhysXTank3D`, `PhysXMotorcycle3D` |
| Old tower | `stops/tower.tscn` | `PhysXDestructible3D`: Blast breaks it where the cannonball lands |
| Aqueduct and sand hopper | `stops/aqueduct.tscn` | `PhysXParticleFluid3D`, `PhysXGranular3D` |
| Drying sheets | `stops/cloths.tscn` | `PhysXCloth3D` with `tear_factor` and `tear()`: the mast and yards rip them to ribbons |
| Sea giant | `stops/giant.tscn` | `PhysXHair3D` hair and beard, a `PhysXSkinnedCloth3D` cloak |
| Fire beacon | `stops/beacon.tscn` | `PhysXFlow3D` fire and smoke |
| West beach | `harbour/harbour.tscn` | `PhysXWaterSurface3D` swell that curls over and breaks (`shore_waves`, `shore_wave_curl`) |

## How the scene is composed

- **App** (`app/app.tscn`): checks the phone, loads Main behind the engine's loading screen, runs the benchmark. `main.tscn` runs by itself too.
- **Main** (`main.tscn`): Harbour, Ship, Stops, Autopilot, Camera, UI. Nothing else is built by code.
- **Harbour** (`harbour/harbour.tscn`): sun, sky, quays, the route (`Path3D`) and the sea. The sea is one
  `PhysXWaterSurface3D`. Things that float find it by its group.
  Its `reflected_light_enabled` throws the sun's light back onto the hull, the stone and the planks, whose shaders
  include `materials/water_light.gdshaderinc`.
- **Ship** (`ship/ship.tscn`): a `RigidBody3D`. `PhysXBuoyancy3D` holds it up, `PhysXBoat3D` drives it,
  `PhysXWaterWake3D` and `PhysXWaterSpray3D` draw the wake, and the sail is `PhysXCloth3D`. Hull and sail are
  `PrimitiveMesh` scripts, so their numbers are in the inspector.
- **Stops** (`stops/stop.gd`): all are made with the harbour. A stop wakes when the ship is 24 m of route away and
  sleeps, hidden and not processed, once passed, so two or three run at a time. One that a visit breaks or moves about
  (`wears`) is made again before the next lap, which finds the tower whole and the sheets untorn.

To add a stop: save a scene in `stops/`, add a `Node3D` with `stop.gd` under `Main/Stops`, and give it the scene, a title
and a camera lean.

## Kept small for a phone

- Liquid and sand use the compute solver (`solver = 2`) with a few thousand particles each.
- The fire and the smoke keep to 64 blocks of 20 cm cells each, and never run together.
- The hair simulates 1 strand in 20; the others follow. Three plain shapes cast its shadow, since strands drawn into each
  shadow map cost ten times what the camera sees.
- One shadow map, no MSAA, no reflection probes.
- `ui/frame_pace.gd` runs at the screen's own rate, 120 where the phone has it, while dynamic resolution
  (`rendering/scaling_3d/dynamic_resolution`) holds that rate. If the phone still falls behind, it goes to an even 60.
  Tap the figure in the corner to change it by hand. Frame times for every stop go to `frame_times.csv` in the app's
  documents.

Where the GPU can't run Flow, its stand-in puffs of smoke are drawn instead.

## Not here

- PhysX on the graphics card (GPU rigid bodies, the PBD particle solver) needs CUDA, which phones don't have. Liquid and
  sand have a compute solver for that reason. Rigid bodies, joints, vehicles, cloth and Blast run on the processor.
- Path tracing and the effects built on it.

## Techniques

- Steering: pure pursuit, R. Craig Coulter, *Implementation of the Pure Pursuit Path Tracking Algorithm*, CMU-RI-TR-92-01,
  1992.
- Breaking waves: Thuerey et al., *Real-time Breaking Waves for Shallow Water Simulations*, Pacific Graphics 2007.
- Wake: eWave, Jerry Tessendorf, 2014.
- Boat forces (damping, drag, slamming): Jacques Kerner,
  [Water interaction model for boats in video games, part 2](https://www.gamedeveloper.com/programming/water-interaction-model-for-boats-in-video-games-part-2),
  2016.
- Flame colour: the engine's blackbody ramp, after Nguyen, Fedkiw and Jensen, *Physically Based Modeling and Animation of
  Fire*, 2002.
