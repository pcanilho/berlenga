# Leaf shadow rays without an alpha test

23 Dec 2026. Setting `rendering/pathtracing/opacity_micromap_2state_shadow_footprint` (metres, 0 = off, the default until
the 4090 says). Bench `docs/bench/leaf_shadows`.

## The gap

NVIDIA's forest demo runs no alpha-test shader on any ray. Here grass, herbs and bamboo are real leaf geometry and carry
the opaque flag ([thin-shadow-casters.md](thin-shadow-casters.md)); bounce rays and the sky's visibility ray read the
opacity micromaps in their two-state form ([opacity-micromaps.md](opacity-micromaps.md)). Left with an any-hit shader:
light shadow rays (sun, lamps, emitters) that meet an undecided micro-triangle of an alpha-cut surface, and camera rays.
What is cut that way among the plants:

- leaf cards cut from scans (hazel, lime, maples, oak, beech, hornbeam and birches, cherry, chestnut, willow) and pinnate
  leaflets (TreeGenerator, `rt_opacity_albedo`);
- fallen leaves of those species;
- far trees' stand-in planes (`ArrayMesh.ray_planes`, only with mesh LOD).

Conifer sprays use hashed alpha, take no micromap and keep their any-hit. The bamboo meadow has few of these; a broadleaf
wood is where it counts.

## What others do

- **NVIDIA forest demo and "Real-time Path Tracing of Massive Dynamic Foliage" (HPG 2026):** two-state micromaps on every
  ray, shadow rays `TerminateOnFirstHit | Opaque`, no any-hit.
- **Indiana Jones and the Great Circle (NVIDIA, 2025):** two-state on indirect rays, four-state on the sun's
  (0.83 -> 0.71 ms), because its sun shadows are looked at directly.
- **DirectX (OMM guidance, Feb 2026):** `FORCE_OMM_2_STATE` for effects where the edge is not seen, soft shadows named.
- **Unreal MegaLights (5.6, Arm 2026):** shadow rays skip material evaluation and trust the micromap.

## Method

Two-state where nobody can tell, exact where somebody could. The bake gives an undecided micro-triangle the state of the
texture at its centre, so the two-state outline strays from the exact one by less than a micro-triangle (about two texels
in area: 0.4 mm on a 10 cm leaf scanned at 512). A shadow keeps its caster's size, so the shadow's edge moves by the
same amount at most, and the sun's half-degree disc blurs it further (0.9 mm at 10 cm). The ray cone already gives the
pixel's footprint at the shaded point. So a light's shadow ray sets `ForceOpacityMicromap2State` where that footprint is
at least the setting; a hit behind a diffuse bounce always does, since its light is averaged over far more than a pixel;
a mirror's image keeps the eye's footprint. Closer than that the four-state form and the exact alpha test stay.

At 1 mm and a 1920x1080 render with a 60 degree view, that is everything beyond about a metre.

Limits:

- The rule knows the pixel, not the caster: a coarse texture on a big surface (a fence at 2 mm a texel) has bigger
  micro-triangles than a leaf. See the fence in the bench.
- The share of shadow rays that filters through thin casters traces with `NoOpaque`, so it still tests leaf cards it meets.
- Shadow rays traced from the raygen (ReSTIR reconnections, `path_core` 2's resume pass) keep the exact form.
- `raytracing_shadow_query_inc.glsl`'s own query (fog and probes) is unchanged.

## What it can win

Offline, a hazel card of the scans at the engine's subdivision has 3% undecided micro-triangles: the four-state map
already decides 97% of a leaf. So the two-state form saves little on leaf cards by itself. Most any-hit work left on them
is the share of shadow rays that filters through thin casters (a quarter by default): with `NoOpaque` it runs for decided
micro-triangles too. That is what the next change makes cheap.

## The alpha test without the material

Setting `rendering/pathtracing/albedo_opacity_any_hit` (on, read at start-up). A custom leaf shader's any-hit ran its whole
`fragment()` for one alpha. Where the material says that its cut-out is the albedo texture's (`rt_opacity_albedo` with an
alpha scissor) and nothing else in it discards, lets light through or is procedural, the any-hit and the shadow callable
now read that alpha alone, against the material's own threshold, as a StandardMaterial3D's do. The answer is the same.

## Pictures

`docs/bench/leaf_shadows`, 640x360, a device without micromaps, the two-state test emulated at the micro-triangle's centre
(`BERLENGA_RT_OMM_2STATE_EMULATE=1`), setting 0.001 against 0:

| View | Pixels that differ | By more than 8/255 | Mean brightness | PSNR |
|---|---|---|---|---|
| Near (0.4 m) | 8.07% | 0.32% | +0.010% | 48.7 dB |
| Mid (1.5 m) | 5.25% | 0.50% | +0.032% | 46.3 dB |
| Far (8 m) | 0.22% | 0.01% | +0.001% | 62.9 dB |
| Mid, under a lamp | 2.59% | 0.28% | +0.013% | 49.5 dB |
| Mid, custom shader | 5.48% | 0.51% | +0.032% | 46.3 dB |

At 100% crop the leaves' shadows are the same. What differs is the shadow of the wire fence, whose texels are coarse.

`albedo_opacity_any_hit` on against off, custom shader: no pixel differs.

