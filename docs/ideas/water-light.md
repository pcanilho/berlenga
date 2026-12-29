# Sunlight off the water onto hulls, walls and undersides

The moving net of light on a moored boat's side and under a bridge: the sun mirrored by the waves, focused by their
hollows. `PhysXWaterSurface3D.reflected_light_enabled` sends it, `BaseMaterial3D.water_light` (or
`BaseMaterial3D.get_water_light_shader_code()`) receives it. Both are off by default.

## What others do

- **Caustics mapping** (Shah, Konttinen and Pattanaik 2007): draw the water's grid from the light, move each vertex along
  its bent ray to where it lands, add up the triangles. The engine's refracted map (`water_caustics_map.glsl`) is this.
- **Ray-guided water caustics** (Yang and Ouyang, Ray Tracing Gems II, ch. 30): the same with traced rays, 0.5 to 2 ms on
  desktop ray tracing cards. Too much for a phone.
- **Skyrim Community Shaders' reflected caustics** (pull request 3436, 2026): the receiver goes back down the mirrored ray to the water and
  asks the sun's shadow there, not at the receiver. We took this: it is right, and it needs no map of where the water is.
- **Unity HDRP** water caustics: one map drawn for one plane distance, sharp there and blurred elsewhere.
- Cox and Munk (1954): the slopes of a sea by wind speed. Clean water 0.003 + 0.00512 U (mean square slope), water under a
  film of oil 0.008 + 0.00156 U, whose waves under about 30 cm are gone.

## What a simulation showed first

A dense ray count over the sea's own spectrum (wind 3.5 m/s, fetch 600 m), contrast = standard deviation over mean:

| waves | sun | low | | | high |
|---|---|---|---|---|---|
| all | 42 degrees | 0.49 at 0.2 m | 0.27 at 0.6 m | 0.10 at 1.5 m | 0.035 at 4 m |
| over 0.3 m, slick slope | 42 degrees | 1.1 at 0.3 m | 0.88 at 1 m | 0.38 at 3 m | 0.21 at 6 m |
| over 0.3 m, slick slope | 15 degrees | 0.74 at 0.3 m | 0.45 at 1 m | 0.19 at 3 m | 0.10 at 6 m |

- The short waves wash the pattern out half a metre over the water. Harbours show it because a film on the water damps
  them. So the light comes from waves over 0.3 m, no steeper than the slick sea's.
- Strength is Fresnel's: about 2.5% of the sun at 42 degrees, 20% at 15. A true picture at noon has almost none.

## How it works

`WaterLightMap` (`modules/water/water_light_map.*`), each frame the water moved:

1. **Waves** (processor): 48 waves that fit an 8 m patch, picked along the running sum of their share of the slope
   (importance sampling) from the JONSWAP and TMA spectrum the sea is made from. Each keeps its own true speed, so the pattern does not
   loop. The wind goes in by steps (1 m/s, 15 degrees): a turning breeze does not pick new waves each frame.
2. **Slopes** (compute, `water_light_slopes.glsl`): height and slopes, 96 x 96, and from
   them where each point's mirrored ray goes and how much light it holds.
3. **Map** (raster, `water_light_map.glsl`): the grid moved along those rays to 0.25, 0.71, 2 and 5.7 m over the
   water, one height a channel, added up, 256 x 256 RGBA16F. Four copies of each 8 x 8 piece keep the edges joined.
   Fresnel's share is in the map, facet by facet.
4. **Sun's width** (compute, `water_light_blur.glsl`): its half degree softens each height by the ray's length. The least
   width, 0.8 texel, also hides triangles folded smaller than a texel.
5. **Mip levels** (compute, `water_light_mips.glsl`): four levels a dispatch, two dispatches. The last texel is the mean. What it lacks
   of the light the water mirrors (known in closed form) is added evenly by the next map, so no height loses light.

A lit pixel goes back down the mirrored ray to the water, reads the map once, blends between the heights, and asks the
sun's shadow at that point of the water. Ground over the water's level shades that point, so nothing on land catches the light.
That point may lie beside or behind the camera, where the cascade its depth picks does not reach:
`sun_visibility_off_screen()` takes the first cascade whose own part of the shadow atlas holds the point, and none means lit.
It is asked where the sun's ray passes the wind waves' crests, or the path tracer's ray would start inside a wave.

## Cost

Counted with Arm's offline compiler, not timed on a phone yet:

| | Mali-G68 | Mali-G715 |
|---|---|---|
| slopes, cycles a point (9 216) | 33 | 26 |
| map, cycles a vertex (load/store), a pixel | 3 + 3, 1 | 3, 0.22 |
| blur, cycles a texel, each way | 2 | 2 |
| mip levels, cycles a 2 x 2 block | 25 | 25 |
| **a lit pixel** (map read, sun's shadow at the water) | up to 4.6 | up to 1.7 |

- The map is about 2.5 million cycles on the G68, some 0.65 ms, and does not grow with the screen.
- The slopes first took 400 cycles a point: 48 waves in registers spilled to memory. Waves packed two to a vector, and a loop that
  reads them from the uniform buffer, ended that.
- Off costs nothing: the material's code is not in the shader, the water draws no map.

## Path tracing

The path tracer's photons only find light bent into water; light mirrored up was missing. A material with
`water_light` now runs its own shader there (a hit group of its own, as for vertex colours) and `sun_visibility()` traces a ray. Under
`rendering/pathtracing/path_core` 2 shade kernels trace nothing, so the light is absent there.

## Limits

- The pattern is a patch of the sea, not the waves drawn at that spot. Wakes and splashes do not bend it.
- What stands between the water and the lit surface does not shade the light.
- `tighter_shadow_caster_culling` (on by default) leaves out what casts no shadow into the camera's view. A ship wholly behind
  the camera may then miss from the shadow map, and the water it shades still lights the wall.
- The first water that turns it on has the light; a second one sends none, until the first is hidden or switched off.
- Path traced, a swell higher than the wind waves can dim the light: the ray to the sun may pass through its crest.
- Faces see it by their geometric normal, not their normal map.

## Test

`docs/bench/water_light` (`-- --test`): a wall in the sea. The light is within 25% of the closed form at four heights
(measured: 1 to 6% over it on Mobile and Forward+, 2% under to 8% over path traced; path traced a kilometre out with the water drawn, 2 to 7% over the raster), the pattern softens with height, a slab over the water shades its share of the wall, off
leaves nothing. Then the camera goes so near the wall that the water which lights it is behind it, and a second water takes
the light when the first is hidden. `--far` does it all a kilometre from the world's middle. With `--pt` a software driver builds shaders for ten minutes first.
