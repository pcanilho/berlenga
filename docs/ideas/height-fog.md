# Exponential height fog: ground mist that thickens with distance

Gap (30 Nov, from a bamboo meadow shot): Godot's height fog is `1 - exp(min(0, (y - fog_height) * fog_height_density))`
at the shaded point, whatever the distance to it. Below fog_height it is a flat wash, the same 10 m or 10 km away, and
above it nothing: a low mist can never thin out near the camera and thicken toward the horizon, which is what a ground
layer seen from inside it does (the eye looks through more of it the further it looks). The froxel volumetric fog
(Wronski, "Volumetric Fog", SIGGRAPH 2014; Hillaire, "Physically Based and Unified Volumetric Rendering in
Frostbite", SIGGRAPH 2015) does integrate along the ray, but only to its length (300 m to 1.5 km here).

## The established method

Density falling off exponentially with height, sigma(y) = d0 exp(-k (y - h0)), integrated along the view ray in
closed form:

    tau(camera c to point p) = d0 exp(-k (c_y - h0)) L (1 - exp(-k dy)) / (k dy),   dy = p_y - c_y, L = |p - c|

(the last factor goes to 1 as dy goes to 0: a level ray sees the density at its own height). Fog amount 1 - exp(-tau).

- Wenzel, "Real-time Atmospheric Effects in Games Revisited", GDC 2007 (Crytek; CryEngine 2's height fog): this
  integral, per pixel, from the camera.
- Quilez, "Better fog" (2010): the same closed form, `(a / b) exp(-ro.y b) (1 - exp(-dist rd.y b)) / rd.y`.
- Unreal's Exponential Height Fog: Fog Density and Fog Height Falloff (d0 and k), a Start Distance (no fog nearer),
  a second layer, and volumetric fog in front of it. The start distance is how the froxels and the analytic fog
  share a ray without counting the near part twice.

The integral from a start distance s instead of the camera: d0 exp(-k (c_y - h0)) (exp(-k r_y s) - exp(-k r_y L)) /
(k r_y), r the unit ray (the limit r_y -> 0 is (L - s) exp(-k (c_y - h0))).

## Plan

1. **Engine:** `Environment.fog_height_falloff` (k, 1/m; 0 keeps Godot's height fog as it was) and
   `fog_height_start` (m). With k > 0, fog_height_density is the density at fog_height (1/m) and the height fog is the
   integral above from the start distance, added to the distance fog's optical depth. In the shared fog_inc.glsl, so
   the raster and the path tracer's hit shading read the same.
2. **WeatherMap3D:** the haze layers (radiation mist, the ground layers with a height scale) give their mean
   density at the ground and their height scale to the environment as d0 and 1 / k, the start at the froxels' reach:
   the froxels keep the near mist with its shafts and detail, the analytic fog carries it to the horizon.
3. **Checks:** a low meadow mist thin at the camera and thick far off; raster and PT at 100% crop.

## As built (30 Nov)

- **Engine:** `Environment.fog_height_falloff` (k, 1/m) and `fog_height_start` (m), `RenderingServer.environment_set_fog_height_falloff`.
  With k > 0 the height fog is `fog_height_density` (the density at `fog_height`) integrated along the ray from the
  start, written from the ray's lower end so neither exponential overflows: tau = d0 (L - s) exp(-k (y_low - h0))
  (1 - exp(-u)) / u, u = k |dy|. Exponential mode adds it to `fog_density`'s optical depth; depth mode takes the larger.
  k = 0 keeps Godot's height fog as it was. In the shared fog_inc.glsl (Forward+ and the path tracer's hits alike) and
  in the mobile renderer's own copy; the sky's fixed fog is untouched.
- **WeatherMap3D** (`far_layers`, on): the map-wide ground layers (blowing snow and other layers with a scale height,
  and the ground mist) go to it, their densities at one base with a sigma-weighted scale height (the column kept),
  from the froxels' reach. The aerosol stays out: its kilometre scale height cannot share one exponential with layers
  metres deep (a second layer, as Unreal has, would take it; the sky carries it past the froxels meanwhile).
- **Checks** (`--test=haze`): the hand-off's numbers, the closed form against a sum along two rays (to 1e-4), the
  environment's own height fog back when the layers go. Raster: a 15 m layer seen from 40 m now carries on past
  the froxels' 1.5 km instead of stopping in a clear band at the horizon.

## The far sea under the layer (2 Dec; measured, no change)

- **Report** (scene's height fog pair, `--ground-fog=0.0005,60,0.9` from 15 m over the coast): the far sea does not
  melt into the horizon.
- **Measured** on the scene's 1920 pair (mean grey over the frame's middle, rows under the horizon): with the layer the
  sea rises from 128 a few degrees down to 150 at the horizon (125 without it), against 155 for the sky just above. So
  the layer does carry the far sea toward the horizon, over its last 25 rows; what is left is a step of about 5 grey.
- **Where the step comes from.** Under aerial perspective the layer's colour is the sky map (radiance) in the view
  direction, and the map's horizon is a little darker than the sky drawn on screen.
- **Tried and dropped** (each rendered at 480 on the same view, no visible change):
  - The layer's depth in Godot's own sky fog. Its colour under aerial perspective is the pixel itself.
  - The layer over the sky's far water. Past the camera's 20 km far plane that water is under a pixel high.
  - The layer's colour read just above the horizon, instead of in the view direction. The map there is already
    about the same colour.
- **Bench.** The weather bench takes `--height-fog=d0,k,h0[,start[,aerial]]` to check a layer against its sky.
