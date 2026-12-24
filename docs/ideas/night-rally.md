# Night rally: mud, snow, water and lit fog in one phone scene

Note for `examples/night_rally`, 24 Dec 2026. The example adds no technique of its own. It puts five of the engine's in
one lap, at night, and counts each of them.

## What it is made of, and where the method is written up

| Seen | Node | Method |
|---|---|---|
| Ruts that slump and push up a lip | `GroundSurface3D` | Column height field that keeps its volume, Sumner, O'Brien and Hodgins 1999; [ground-deform.md](ground-deform.md) |
| Tracks through drifts | `SnowCover3D`, `SnowSurface3D` | The same field with snow's numbers; [snow.md](snow.md) |
| Bow wave and wash at the fords | `PhysXLiveWater3D` | Shallow water on a grid, pushed by the hull |
| Beams and flares in fog | `Environment` volumetric fog, `FogVolume` | Froxels, Wronski 2014 and Hillaire 2015; [mobile-volumetric-fog.md](mobile-volumetric-fog.md) |
| Flare smoke | `PhysXFlow3D` | Sparse grid smoke, simulated |
| Rain in the beams, wet ground | `RainFall3D`, `WeatherMap3D` | [rain.md](rain.md) |

## Checked against newer work

- Müller, [Smolder](https://advances.realtimerendering.com/s2026/content/AlexanderMueller_Smolder_Siggraph26.pdf)
  (007 First Light, SIGGRAPH 2026 Advances): fog stays in froxels of 8 x 8 pixels or larger, and dense smoke is a
  separate ray march through sparse bricks that takes fewer light samples where little light is left. That is the split
  used here, except that our smoke is simulated and theirs is baked beforehand.
- No talk from 2025 or 2026 on ruts in a shipped game was found, so the ground follows the sources in ground-deform.md.

## Choices

- **Thaw at 2 °C.** Rain in the lights, mud in the low ground and old snow on the high side can all be true at once. A
  freezing night would lose the mud and the open water.
- **Few lights, all in fog.** Three floodlights, two headlamps and three flares. Each camera post looks toward a light,
  because fog scatters forward and beams seen from the side are faint.
- **Cameras at bumper height**, 0.45 to 1.3 m over the ground, beside the mud and the fords.
- **The car is a scan** (README). Its licence allows sharing, but models stay out of this repository, so the example
  cuts the download itself. The download has no parts and no colours. `parts.json` stores the part of each triangle as
  run lengths and the paint as one of 28 colours for each cell of a 2 cm grid, keyed by the way the surface faces, since a thin panel
  is sand outside and black inside.

## Counted, not assumed

`ui/tally.gd` prints the lap's highest value of each feature from the running scene, at its default settings.
