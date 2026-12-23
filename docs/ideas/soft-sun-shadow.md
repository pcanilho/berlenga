# The width of a sized sun's shadow

A `DirectionalLight3D` with a `light_angular_distance` blurs its shadows by percentage-closer soft shadows (Fernando 2005):
look for blockers around the receiver's texel, then filter over the width their mean distance gives. The width was wrong
in four ways, all in upstream Godot too:

1. The receiver's depth in the map was its view-space position along the light minus the window's start in world space, so it
   changed with where the camera stood in the world. Upstream: issue 86536, fixed by PR 120774 (cherry-picked for 4.7.2), which
   makes the start relative to the camera.
2. The width was scaled by `(blocker - receiver) / (1 - blocker)`, the rule for a lamp at a finite distance. A sun's rays are
   parallel: the blur is the distance between the two, times the tangent of the sun's angular radius, to either side.
3. The tangent was the angular diameter's. Path tracing uses the radius (half the property), so the two renderers differed.
4. Anything nearer to the light anywhere in the search counted as a blocker. For a surface slanted to the light that is the
   surface itself, and at a wall's foot the ground before it: lit walls speckled, and the mean distance came out too short.

Now everything comes from the map's own depth: `(1 - z) * shadow_z_range` is how far the receiver lies from the window's
start, in any space. PR 120774's camera-relative start would not do here: a cascade kept from the last frame
(`far_cascades_every_other_frame`) or cached has the start of the frame it was drawn in. Blockers are looked for no farther than the
window's depth without a cached layer's slack, which is what its border is made for; the border is half as wide as before.

A blocker counts only when it lies inside the sun's cone from the receiver, that is, when its distance across the map is
under its height times the tangent. The filter compares against half that cone for the same reason. A receiver plane depth
bias (Isidoro, GDC 2006; NVIDIA's PCSS samples) was built first: it cures the surface itself but not the ground at a wall's
foot, and the cone covers both. The search takes its samples straight up first and then on a spiral with radii in even ratios
from one texel out: an even spread misses near blockers, whose cone is narrow. The number of texture reads is the same as before.

No newer filter of this kind turned up in a search of 2024 to 2026 sources. Unreal's virtual shadow maps march rays through the
map instead (SMRT), at several reads a ray; that is the next step if a filter's one mean distance ever shows.

## Test

`docs/bench/soft_sun_shadow`: a slab's edge 3, 6 and 12 m over flat ground, the sun 4 degrees across and overhead, the whole
scene moved with its camera to five places. The light's 10 to 90 percent width against the sun's geometry (0.687 of
`2 h tan(angle / 2)`), in metres, lavapipe:

| Slab | Geometry | Before, over the five places | After |
|---|---|---|---|
| 3 m | 0.144 | 0.141 to 2.034 | 0.128 to 0.135 |
| 6 m | 0.288 | 0.302 to 3.580 | 0.263 |
| 12 m | 0.576 | 0.693 to 3.394 | 0.526 to 0.532 |

After is 6 to 11 percent narrow: at the very edge of the penumbra few samples meet the blocker.

`--picture=FILE.png` draws a railing, a post, an awning and a wall under a light 62 degrees up, and `--pt` path traces the same
view as the reference (64 samples). Against it, raster at 960x540:

| Light | Filter quality | Before | After |
|---|---|---|---|
| 4 degrees | highest | 30.6 dB | 38.7 dB |
| 4 degrees | default | 30.0 dB | 38.2 dB |
| 0.5 degrees | default | 39.1 dB | 39.1 dB |

Lights without a size do not run this code. Not timed on a GPU.
