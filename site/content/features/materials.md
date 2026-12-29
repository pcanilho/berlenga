---
title: "Materials"
weight: 20
group: "Path tracing"
summary: "Clearcoat, back lighting, thin-glass transmission, subsurface scattering; textures filter like raster."
---

- **Back lighting** (`rendering/pathtracing/back_lighting`): light through leaves, paper and curtains, with coloured shadows; back light texture.

  ![Back-lit leaf cards and a red curtain, back lighting on and off](media/back-lighting.jpg)

  *Back lighting: green and red light on the floor.*

  ![Checkered back light and transmission textures, raster vs path traced](media/layer-textures.jpg)

  *Layer textures: checkered coloured shadows.*

- **Transmission** (BaseMaterial3D section, `rendering/pathtracing/transmission`): thin glass, tinted and blurred by roughness, with tinted shadows; transmission texture; `TRANSMISSION` in shaders; glTF `KHR_materials_transmission`.

  ![Glass panes before coloured spheres: raster, path traced with transmission on, and off](media/transmission.jpg)

  *Transmission: the spheres show through and the floor gets green-tinted light.*

- **Raster refraction through solids** (`transmission_thickness`, glTF `KHR_materials_volume` thicknessFactor): raster refraction leaves a solid through its far side, not just the front face, filtered by the refracted footprint so thin curved ice and drops do not speckle.

- **Clearcoat** (`rendering/pathtracing/clearcoat`): matches raster, with traced coat reflections; coat texture.

  ![Red coated spheres: raster, path traced with clearcoat on, and off](media/clearcoat.jpg)

  *Clearcoat: sharp coat highlights, as in raster.*

- **Normal maps at grazing views** (`rendering/pathtracing/shading_normal_adaptation`): normal-mapped grass, bark and rock keep their detail seen edge-on; the shading normal bends only where its reflection would dip below the surface.
- **Tessellated displacement** (`rendering/pathtracing/tessellated_displacement`; `displacement_dice_rate`, `displacement_triangle_budget`, `displacement_multimesh_copies`; `DISPLACEMENT` and `displacement_max` in shaders): surfaces whose shader writes `DISPLACEMENT` are split finely by their size on screen each frame, within a triangle budget, and the relief fades out before it spans a pixel; the same relief in Forward+ and path traced.
- **Cheaper shaders per ray** (`rendering/pathtracing/cheap_camera_hits`, `diffuse_hit_groups`; `RAY_CHEAP_HIT`, `NEEDS_FULL_HIT`, `RAY_IS_DIFFUSE` in shaders): a material can give camera rays and rays past a diffuse bounce a lighter build of itself; hits that need the whole shader still get it.
- **Texture detail in custom shaders** (`rendering/pathtracing/custom_shader_texture_lod`, off by default): path traced, `texture()` in a ShaderMaterial reads the mip level that fits the ray, as raster does, where its coordinate follows `UV` or `UV2`.

- **Glints on tiny curved surfaces** (`rendering/pathtracing/specular_filtering`): bubbles, droplets and beads smaller than a pixel catch the sun at once instead of as rare bright speckles; larger surfaces stay sharp.
- **Six-way lit smoke** (`SmokeMaterial3D`): flipbook smoke baked from six light directions lights from the sun, lamps and sky as a volume does, with emission for fire.

- **Subsurface scattering** (`rendering/pathtracing/subsurface_scattering`, radius `subsurface_scattering_scale`): random walk inside closed meshes; skin, wax and marble soften and thin parts glow when backlit. In raster, `subsurf_scatter_enabled` materials spread light on Forward+ and Mobile (`rendering/environment/subsurface_scattering/subsurface_scattering_quality`).

  ![Backlit skin slabs 2 to 20 cm thick, subsurface scattering off and on](media/subsurface.jpg)

  *Subsurface scattering: thin slabs glow, thick ones stay dark.*

- **Wet surfaces** (BaseMaterial3D Wetness: `wetness_enabled`, `wetness_porosity`, `wetness_moving`): porous surfaces darken and turn glossier as the weather map gets wet, raster and path traced; walls run with wind-driven rain in streaks that lean with the wind while lee walls stay drier, and moving bodies such as vehicles blow their water back; `get_wetness_shader_code()` for ShaderMaterials.

  ![Spheres of rising porosity, dry and wet, raster and path traced](media/wet-materials.jpg)

  *Wet surfaces: the more porous, the darker and glossier when wet; raster and path traced match.*

- **Wet skin** (BaseMaterial3D `wetness_body`, `PhysXSkinWetness3D`): skin darkens and beads where rain or wading wets it, then dries, raster and path traced.

- Shaders writing `BACKLIGHT` or `TRANSMISSION` tint their shadows.
- Textures filter like raster (ray cones, anisotropic).
- Even, tinted glass shadows.
- `sun_visibility(world_position)` in spatial shaders returns the sun's shadow and cloud shadow at any point, as a 0 to 1 colour (raster, Forward+ and Mobile).
- `sun_visibility_off_screen(world_position)` does the same for points beside or behind the camera.
- `render_mode sun_and_sky_in_vertex` in spatial shaders: on Mobile, `vertex()` takes the sun's light with its shadow (`vertex_sun_light()`) and the sky's (`vertex_sky_light()`, `vertex_sky_reflection()`), for thin or dense surfaces that need no light per pixel.
- `sun_direction()` in spatial shaders gives the sun's world-space direction, and the fragment output `SUN_SHADOW` multiplies the sun's shadow (raster, Forward+ and Mobile).
- `GROUND_BOUNCE` and `GROUND_SUN` in `fragment()` give a surface the light the ground round it reflects: the ground's albedo and share of the view, and the sun's share on it. `SKY_VISIBILITY` hides the sky's ambient light alone and leaves global illumination, lightmaps and probes as they are (raster, Forward+ and Mobile).
- `OPAQUE_PREPASS_THRESHOLD` in `fragment()` picks which fragments of a `depth_prepass_alpha` material write depth (default 0.99), in all three renderers.
- `DITHER_COORD` in `fragment()`: `FRAGCOORD.xy` for dither patterns. In a shadow pass it counts the light's own texels, so the pattern stays in place when a caster comes to rest or the cascades move (raster, Forward+ and Mobile).
- Back-face normals in `vertex()`; `IN_SHADOW_PASS` in custom shaders; `SPECULAR_NORMAL` output, a separate normal for the specular lobe under path tracing.
- `RAY_FOOTPRINT` in spatial shaders: under path tracing, reads the ray cone's width at the hit, to filter detail smaller than a pixel.
- `ANISOTROPY` and `ANISOTROPY_FLOW` from custom shaders are path traced as anisotropic GGX.
- **Stochastic texture filtering** (`rendering/textures/stochastic_filtering`; `STOCHASTIC_FILTERING`, `STOCHASTIC_RANDOM` in spatial shaders): where the frame is averaged afterwards (TAA, temporal upscalers, the path tracer), the ground material reads one projection and one tile per layer instead of their blend.
