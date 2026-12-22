# Specular filtering on the path's footprint

Issue: mirror-like spheres far smaller than a pixel under water (air bubbles, 1 to 6 mm, roughness 0.03) showed no
sun sparkle under the path tracer, while raster's closed form showed the expected E F(h) / 4 pi.

## Cause

A sample only sees the sun in a small mirror where it meets the one normal that turns the view toward the sun. On a
2 mm sphere with a GGX lobe of alpha 0.0009 that spot is microns across: its expected value is right, but it sits in
samples so rare that no frame finds them (and the few that would land past the radiance clamp). Raster never has the
problem: its screen-space roughness limiter widens the lobe by the normals a pixel covers (Godot's
`screen_space_roughness_limiter`, after Tokuyoshi and Kaplanyan), so a sub-pixel sphere already shades as a broad,
correctly normalised sparkle.

## Technique

Geometric specular antialiasing (NDF filtering): Kaplanyan, Hill, Patney and Lefohn, "Filtering Distributions of
Normals for Shading Antialiasing" (HPG 2016); Tokuyoshi and Kaplanyan, "Improved Geometric Specular Antialiasing"
(I3D 2019) and "Stable Geometric Specular Antialiasing with Projected-Space NDF Filtering" (JCGT 10(2), 2021, the
newest form; sigma^2 = 1 / (2 pi), kappa = 0.18, isotropic bound alpha^2 += min(2 sigma^2 (|dn/du|^2 + |dn/dv|^2),
kappa)). Those papers take dn from screen derivatives; ray tracing has none, so the derivative across a sample's
footprint comes from the ray cone (Akenine-Moller et al., Ray Tracing Gems 2019 ch. 20; JCGT 2021 "Improved Shader
and Texture Level of Detail Using Ray Cones"), already carried for texture LOD, times the hit triangle's largest
principal curvature (Rusinkiewicz 2004 fit, `rt_hit_curvature()`, already used for curved-mirror motion), stretched
by 1 / cos along the slant. The filtered lobe keeps the sphere's reflected energy (the NDF stays normalised) and
spreads it over the sphere as the pixel would.

## Built

`rt_specular_filtered_roughness()` in `shade_and_bounce()`, once a hit, before light samples, continuation, ReSTIR
replays and denoiser guides, so every consumer sees one roughness. Skipped for hair, procedural hits, cone-less
rays (caustic photons) and roughness >= 0.5 (alpha^2 >= 0.0625: the kernel's at most 0.18 barely shows, and the
curvature fetch is spared). Setting `rendering/pathtracing/specular_filtering`, default on (material feature bit 2048).

Near or large curved surfaces cover few normals per pixel (k w small): a 1 m sphere 5 m away at 1080p (4 mm footprint)
changes alpha^2 by about 4e-5. Distant waves: curvature 0.2/m at a 5 cm footprint gives 1e-4. The filter only matters where the geometry is
smaller than the footprint, which is where the path tracer could not converge.

## Check (22 Dec, lavapipe)

A 40 x 40 panel of 2 mm mirror spheres (metallic 1, roughness 0.03) 4 m away, sun 0.53 degrees, energy 3, linear tone
map, HDR (EXR) output at 240 x 135, 64 spp. The light was calibrated on a white Lambert plane (2.34 measured, E cos
theta = 2.31). A mirror sphere returns I = Irr r^2 / 4 in every direction, so the panel's mean excess radiance should be
N Irr r^2 / (4 A) = 0.0104. Filter off: 0.178 at 64 spp, 0.028 at 1024 spp (a few pixels at 1023 and 63 carry it; not
converged). Filter on: 0.0049 at 64 spp with no pixel above 0.22, about 47% of the analytic value: the lobe is capped at
kappa 0.18 (alpha about 0.65, Kaplanyan et al. 2016), narrower than the sphere's whole spread of normals, so the
camera direction gets part of it. Larger geometry is untouched (above).
