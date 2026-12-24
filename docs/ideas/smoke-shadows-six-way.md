# Smoke shadows and six-way lit smoke on Mobile

Issue #601. Particle smoke (GPUParticles3D, CPUParticles3D, MultiMesh billboards) casts no soft shadow on any
renderer, and simulated gas (`PhysXFlow3D.cast_shadows`) casts one on Forward+ only. Smoke billboards are lit as flat
cards. This note covers transmittance shadows from particles and gas on Mobile and Forward+, and a six-way lit smoke
material. Everything is off by default.

## What others ship (newest first)

- **007 First Light, IOI Glacier "Smolder"** (Mueller, SIGGRAPH 2026 Advances): ray-marched sparse volumes write
  transmittance shadows as four power moments plus the zeroth (MBOIT-style, 16 bits each, 64x64 to 1k); surfaces take
  one bilinear sample, the volume shadows itself from the same moments, the zeroth moment skips texels outside any
  smoke. Volumetric shadow sampling costs about 30% of a regular shadow lookup. The moments are written by a compute
  ray march that sees each texel's whole column at once, so no blending is involved.
- **Unity VFX Graph / URP / HDRP six-way lighting** (VFX Graph 17, Unity 6, current docs): two RGBA lightmaps, A =
  right, top, back, transparency; B = left, bottom, front, emission. Lights blend the six maps by their direction in
  the particle's frame; probe light is evaluated in the vertex stage; smoke is treated as fully diffuse (no specular);
  optional colour absorption (`SixWayLighting.hlsl`: density scale `1 + log2(colour) / log2(0.2)` applied as a power on
  the transmission). EmberGen and Houdini export this layout.
- **Unreal Engine 5** (lit translucency docs, current): translucent shadows use Fourier opacity maps, "great for
  blobby volumes" with "severe ringing" for opaque layers; directional lights self-shadow translucency per pixel.
  The mobile renderer does not list translucent shadows.
- **Moment-based OIT** (Münstermann, Krumpen, Klein, Peters, I3D 2018) and **moment shadow maps for translucent
  occluders** (Peters et al., I3D 2016): additive moments of absorbance, Hamburger reconstruction. Their 16-bit power
  moments need a quantising transform that reads the previous value (rasterizer ordered views); without it 4 power
  moments need 32-bit floats.
- **Frostbite** (Hillaire, SIGGRAPH 2015): particles are voxelised as spheres into the extinction volume that both
  lights the fog and shadows the scene.
- **Fourier opacity mapping** (Jansen and Bavoil, I3D 2010) and **opacity shadow maps** (Kim and Neumann, EGWR 2001):
  additive, order independent; FOM stores a few Fourier coefficients of the absorbance along the light.

## Choice

The billboards are drawn with fixed-function additive blending: phones have no rasterizer ordered views, and blending
32-bit float targets is optional in Vulkan and missing on much Mali hardware. Blending `R16G16B16A16_SFLOAT` is
required by the Vulkan spec, so every level stores 16-bit floats written by blending.

- **One layer (default level when on):** one RGBA16F texel = optical depth `t`, `t*z` (added) and `1 - front` (alpha,
  MAX blended). A Beer shadow map (Hillaire 2016, Unreal's volumetric cloud shadows): the smoke is an even layer from
  its front depth to as far behind its mean depth, and a surface at `z` sees
  `exp(-t * (z - front) / (2 (mean - front)))`. Surfaces in front of the smoke stay lit, surfaces behind get the full
  depth. The Smolder talk rejected it for self-shadowing (even density); here that is the Fourier level's job.
  - The first version stored `t*z^2` and fitted a Gaussian. Its variance, `E[z^2] - mean^2`, is a small difference of
    two large 16-bit sums: with 40 to 150 overlapping particles the rounding was as large as the variance, and roofs
    level with the smoke came out speckled (4090 and lavapipe alike, docs/bench/smoke_shadows). A front depth kept by
    MAX blending carries no summed error.
  - Checked against the exact float64 sum of the bench's Gaussians (RMSE of transmittance, street / inside the smoke):
    Beer 0.027 / 0.045, Fourier 0.060 / 0.066, the 16-bit Gaussian fit 0.044 / 0.150. Each particle's front is one
    deviation before its centre, which did best of 0, 0.5, 1, 1.4 and 1.73.
- **Fourier (high level):** two RGBA16F targets with `a0` and three cosine/sine pairs (Jansen and Bavoil). Better
  for surfaces inside the smoke, including the smoke shading itself. A Hann-style window on the higher terms damps the
  ringing that Unreal's docs warn about.
- The Smolder moment form needs either ROVs or 32-bit blending for blended billboards, so it waits for a compute
  producer (a gas grid is one; see below).

**Particles as Gaussian splats.** Like Frostbite's sphere voxelisation, each particle or MultiMesh instance is splatted
as a Gaussian of its world-space size (the mesh's bounds times the instance scale) with peak optical depth
`density * colour.a`, into the light's map, by a small raster pipeline that reads the instance buffer directly. No
material shader runs, so no extra scene-shader variants or pipelines, and it is the same code on Forward+ and Mobile.
At shadow-map resolution (512 texels over 64 m is 12.5 cm a texel) a sprite's shape below that is lost anyway.

**Map placement.** Orthographic along the first shadowed directional light, centred on the camera, twice
`max_distance` across, texel-snapped so it does not shimmer. Depth is fitted to the casters' bounds so the 16-bit sums keep their
precision. Casters are the instances with `transmittance_shadow_density > 0` whose bounds reach the map.

**Gas.** `PhysXFlow3D.cast_shadows` already writes a 32-slice optical depth map along the sun (an opacity shadow map,
Kim and Neumann's form). The Mobile scene shader now reads it exactly as Forward+ does, so gas shadows work on Mobile
where Flow runs. Both shadows multiply.

## Six-way material

- Spatial shader built-ins `SIX_WAY_RTB` and `SIX_WAY_LBF` (fragment, `vec3`): light received from right, top, back
  and left, bottom, front, in the billboard's tangent frame (`TANGENT` right, `BINORMAL` up, `NORMAL` toward the
  camera). Writing either switches the surface to six-way shading in both renderers' light loops.
- Direct light: the light direction in that frame, squared and split by sign, weights the six maps (the weights sum to
  one). That replaces Lambert's `N.L`; the 1/pi and shadows stay as for any diffuse surface. No specular.
- Ambient: the sky's roughest radiance sampled along the six axes, weighted by the maps and by (4 pi / 6) / pi so that
  a uniform sky matches the integral of the same weights.
- `SmokeMaterial3D`: two lightmap textures, flipbook with frame blending (driven by particle `INSTANCE_CUSTOM` like
  `BaseMaterial3D`), a colour multiply (Unity's per-channel absorption needs a colour per direction, so it is a
  later step), emission from B's alpha through a colour ramp, premultiplied
  output so fire (adds) and smoke (covers) sort in one pass, soft particles. It casts transmittance shadows when its
  instance asks for them.

## Settings

- `rendering/lights_and_shadows/smoke_shadows/mode`: Disabled (default), One Layer, Fourier.
- `.../size` (512), `.../max_distance` (32 m: the map spans 64 m, 12.5 cm a texel).
- `GeometryInstance3D.transmittance_shadow_density` (0, off).
- With everything off both renderers draw byte-identical frames to main.

## Cost and what needs a phone

Splat cost is one quad per particle into a 512x512 RGBA16F target (two for Fourier). The issue's budget, 0.5 ms for
300 particles, needs an Android and an iOS device to measure; the cloud checks correctness only (lavapipe).
Six-way lighting is evaluated per pixel; if phone timing shows overdraw cost, the next step is evaluating the six
axes per vertex and interpolating them (Unity's probe path).
