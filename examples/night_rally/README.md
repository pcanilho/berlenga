# Night rally

A buggy laps a forest road at night, in the thaw: rain and fog in its lights, ruts in the mud, tracks in the snow, a
stream across the road and red flares round the hairpin. It is made for phones: the Mobile renderer, held sideways.

    berlenga --path examples/night_rally --import
    berlenga --path examples/night_rally

The first line is needed once, or open the project in the editor: it makes the class names known.

The buggy drives itself. Drag sideways to steer, and let go to hand the wheel back.

## Get the scanned buggy

The example runs without any download, with a plain buggy built from scripts. The one in the pictures is a 3D scan of a
real car, free on Sketchfab:

1. Sign in to Sketchfab (a free account will do), open
   [Off Road Buggy](https://sketchfab.com/3d-models/off-road-buggy-97e40fc5b19e419591d0fd1626ffcb51), press
   **Download 3D Model** and choose **glTF**.
2. Put the zip in `examples/night_rally/buggy/scan/`. Leave it zipped; its name doesn't matter.
3. Run this once:

       berlenga --headless --path examples/night_rally -s buggy/scan/cut_scan.gd

It answers `The buggy is ready: 37 parts, 176973 triangles.` The next start uses it.

The download is one still piece of 1.8 million triangles, without colours. `cut_scan.gd` cuts it into a body, four wheels
and the arms, links and springs between them, paints them, opens the windscreen and makes it light enough for a phone.
`parts.json` tells it which triangle belongs to which part. To go back, delete `buggy/scan/scan.tscn`.

"[Off Road Buggy](https://sketchfab.com/3d-models/off-road-buggy-97e40fc5b19e419591d0fd1626ffcb51)" by
[Direct Dimensions](https://sketchfab.com/dirdim) is licensed under
[CC BY 4.0](https://creativecommons.org/licenses/by/4.0/). Cut into parts, painted and simplified here.

## The scene

| Node | What it is |
|---|---|
| `Course` | The road's curve and the shape of the ground (`course/course.gd`). Everything else reads its heights |
| `Ground` | `Landscape3D` with a `TerrainMaterial3D` |
| `Mud` | `GroundSurface3D`: wheels sink, push the mud aside and leave ruts, deepest where `wallows` says |
| `Snow`, `SnowSurface` | `SnowCover3D` holds the banks and drifts; `SnowSurface3D` is the snow round the buggy that its wheels press down |
| `Stream` | `PhysXLiveWater3D`: the buggy pushes a wave ahead of it through two fords |
| `Splash` | The sheets of water the tyres throw in the fords (`buggy/splash.gd`), as much as each wheel pushes aside |
| `Spray` | `PhysXGroundGrains3D`: mud thrown by the wheels |
| `Weather`, `Rain` | `WeatherMap3D` at 2 °C and `RainFall3D`. The same rain wets the ground |
| `Buggy` | `PhysXVehicle3D` with four-wheel drive |
| `Floodlights`, `Flares` | Spot and omni lights that light the fog. The flares' smoke is one `PhysXFlow3D` |
| `Environment`, `StreamMist` | Volumetric fog, and a `FogVolume` low over the water |
| `Camera`, `CameraPosts` | Cuts between the posts as the buggy comes past, like rally television |
| `Spruces` | Two trees from `TreeGenerator`, planted many times |
| `Tally` | Prints once a lap what every part really did, so that a feature that is off shows as 0 |

To move a camera, drag its marker under `CameraPosts`. To move the road, drag the points of `Course`.

## Kept small for a phone

- The mud is worked out on two grids of 256 x 256 cells, 9 cm across the field and 3 cm beside the buggy. The defaults are
  twice as fine and cost four times as much.
- The scan is 177,000 triangles with its paint in the vertices, so it needs no textures. Only its body and wheels cast
  shadows.
- `ui/frame_pace.gd` runs at the screen's own rate, 120 where the phone has it, while dynamic resolution holds that rate.
  If the phone still falls behind, it goes to an even 60. Tap the figure in the corner to change it by hand.

## Not here

- Real ground scans. The earth and gravel are noise textures made when the scene loads.
- Path tracing and the effects built on it.

## Techniques

- Steering: pure pursuit, R. Craig Coulter, *Implementation of the Pure Pursuit Path Tracking Algorithm*, CMU-RI-TR-92-01,
  1992.
- Ruts: Sumner, O'Brien and Hodgins, *Animating Sand, Mud, and Snow*, Computer Graphics Forum 18(1), 1999.
- Splash: the side wave of Weir, Strange and Heffley, 1978, as used in
  [a splash and spray model from Virginia Tech](https://vtechworks.lib.vt.edu/bitstream/10919/50471/1/SURF2012_0090.pdf),
  2012.
- Fog: Wronski, *Volumetric Fog*, SIGGRAPH 2014.
