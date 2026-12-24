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

The map holds one depth a texel, the nearest to the light. Under high slats a low table is hidden in the map wherever a slat
covers it, and the mean blocker is nearly the slats' height, so the filter's cone passed over the table and lit its shadow.
Unreal's shadow map ray tracing has the same single layer and fills the gap by extrapolation ("a gap-filling heuristic that
extrapolates depths behind the first occluder", Virtual Shadow Maps, UE 5 documentation). Here the search does it: the first
surface it meets outside the cone, once the receiver's own texel is hidden, is taken to go on behind the blockers. If it lies
under half their height and well above the receiver (steeper than 2 to 1, two texels off), the receiver is dark. That costs one
more read, and only where such a surface is found.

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

`--slats` draws a table 0.5 m up under slats 9 m up, half of the sky between them. Against path tracing at 640x360, 4 degrees,
over the table's shadow: 14.6 dB before the gap was filled, 26.2 dB with it; the whole picture 26.5 and 32.3 dB. The railing
picture stays the same (36.55 and 36.54 dB). Leaning the cone by the nearest blocker instead of the mean was tried first and
cured only the strips between the slats (17.8 dB).

What is left is a guess wherever the map cannot tell: something low beside the receiver and not over it (tall grass, a post, a
kerb) reads the same as something above it. In a model of the filter with a canopy or slats at 5 to 10 m and things 0.05 to
1.2 m high, the error against the true light falls or stays the same in nearly every case (tall grass under a canopy, half a
degree: 9.8 to 7.3%; a kerb under slats, 4 degrees: 32 to 30%). One case is worse: ground 75 degrees from the light under
slats at 4 degrees, 11.8 to 15.0%. Asking for the same surface on the opposite side of the receiver as well, one to three more
reads, changed none of this by more than about 1%.

Lights without a size do not run this code. Not timed on a GPU.
