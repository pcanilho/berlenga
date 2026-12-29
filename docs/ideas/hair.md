# Hair under path tracing

Research note, 9 Nov 2026. Nothing built yet. Asked: is strand hair under path tracing a good
idea for this fork, and at what scope.

## Short answer

Yes, in two stages, and the first stage is not strands.

1. **A hair BCSDF for the hair we already have.** Characters come in as meshes whose hair is
   a sculpted shell or a set of cards. Under path tracing that hair is shaded with the same
   GGX lobe as skin and cloth, so it reads as plastic: no coloured second highlight, no light
   through the hair, no glints along the strands. A proper hair scattering function (Chiang
   et al. 2016) on mesh and card hair fixes the look of every character at once, costs one
   material feature, and needs no new geometry or assets.
2. **Strand geometry and strand simulation** later, when a project has close-range
   characters and grooms to feed it. Real strands need a groom per character (a
   curve asset, not something Tripo or glTF gives us), a curve primitive in the BLAS (which
   the RTX 40 cards do not have in hardware), and a strand solver. It pays off at close range
   (cutscenes, a third-person open world camera), much less behind a fixed isometric camera
   where a head is 20 to 40 pixels tall.

## What the fork has today

- Path tracer materials: GGX with multiple-scattering compensation, clearcoat, back lighting,
  Transmission with IOR, Beer-Lambert media and scattering (`brdf_inc.glsl`,
  `raytracing_material_eval_inc.glsl`). Anisotropy and an anisotropy flow vector already reach
  the hit shader (`raytracing_custom_globals_inc.glsl`), which gives a strand direction for
  free on any material that sets a flow map.
- BLAS: triangles, plus `TYPE_AABBS` procedural geometry and intersection shaders in the
  Vulkan driver (`rendering_device_driver_vulkan.cpp`, procedural hit groups). So a
  curve/capsule intersection shader can be added without driver work.
- Vulkan headers carry `VK_NV_ray_tracing_linear_swept_spheres`; nothing uses it.
- PhysX module (`modules/godot_physx`): PhysX 5 PBD particles, deformable surfaces and
  volumes, plus the module's own position-based cloth: `XPBDClothSolver` (CPU, Macklin et al.
  2019 small steps) and `SkinnedClothSolverGPU` (`skinned_cloth.glsl`, RenderingDevice compute,
  any GPU): skinned targets with a max distance, distance and bending constraints in colour
  batches, tethers, body capsules interpolated across substeps, optional self collision.
- Earlier notes: `valence-engine-rtx-takeaways.md` section 9 lists Valence's strand hair (LSS
  BLAS, RTXCR BCSDFs, hair feature on BaseMaterial3D) and found LSS absent on an RTX 4090;
  `witcher3-remaster.md` records CDPR shipping LSS on RTX 50 with a DOTS mod on RTX 40.

## Research

### Scattering models

- **Marschner et al. 2003**, "Light Scattering from Human Hair Fibers". Hair as a rough
  dielectric cylinder with a tilted cuticle; three lobes: R (surface reflection, white,
  shifted towards the root), TT (through the fibre, coloured, the backlit glow) and TRT (one
  internal bounce, coloured second highlight with glints). Every model since keeps these.
- **d'Eon et al. 2011**, "An Energy-Conserving Hair Reflectance Model". Fixes energy loss in
  Marschner's longitudinal term; adds the exact azimuthal integral over the fibre offset `h`.
- **Chiang, Bitterli, Tappan, Burley 2016** (Disney), "A Practical and Controllable Hair and Fur
  Model for Production Path Tracing". The production standard: lobes R, TT, TRT plus a
  residual lobe for all higher bounces, longitudinal roughness and azimuthal roughness as
  artist controls, melanin and pheomelanin concentrations mapped to absorption, exact
  importance sampling of every lobe. Used by pbrt-v3/v4 (`HairBxDF`, Apache-2.0), Cycles'
  Principled Hair "Chiang" model, Arnold's standard hair, RenderMan PxrMarschnerHair, and
  RTXCR's near-field model.
- **Huang, Hullin, Hanika 2022**, "A Microfacet-based Hair Scattering Model". Elliptical fibres
  and microfacet roughness; Cycles 4.0 added it as the Principled Hair "Huang" model, with the
  older model kept as "Chiang". Better for very rough or curly hair; costlier and newer.
- **Zinke et al. 2008**, "Dual Scattering Approximation for Fast Multiple Scattering in Hair".
  Raster engines use it (or a cheap version of it) for light that bounces between many
  strands. A path tracer traces those bounces, except where the hair is a single shell.
- **Karis 2016**, "Physically Based Hair Shading in Unreal" (SIGGRAPH course). Unreal's raster
  hair: Marschner lobes with cheap fits, and a scatter approximation in place of dual
  scattering. Hair cards in Unreal use the same shading with the offset `h` integrated.
- **RTXCR** (NVIDIA RTX Character Rendering SDK): Chiang's near-field model and a far-field
  analytic model (the `h` integral done in closed form, so one evaluation per hit).

### Strand geometry for ray tracing

- **Linear swept spheres (LSS)**: a hardware curve primitive on RTX 50 (Blackwell), exposed in
  Vulkan as `VK_NV_ray_tracing_linear_swept_spheres`. NVIDIA's numbers for animated human
  hair: about 2x faster than DOTS and about 5x less VRAM; LSS needs about one vertex per
  segment, triangle tubes and DOTS more than two. Not available on RTX 40 (checked on a 4090).
- **DOTS** (disjoint orthogonal triangle strips): NVIDIA's fallback for earlier RTX cards; each
  segment becomes two crossed strips, so a ray from any side hits a strip whose width matches
  the strand. Plain triangles, so our BLAS, refit and opacity paths all work unchanged.
- **Camera-facing ribbons / tubes**: what Unreal's ray tracing does with grooms (strands are
  expanded to triangle geometry for the ray tracing scene, radius scaled by
  `r.HairStrands.RaytracingRadiusScale`). Ribbons facing the camera break for secondary rays;
  DOTS exists to fix that.
- **Intersection shaders on AABBs**: round cones or capsules per segment (as LSS does in
  hardware), or Bezier curves (Woop et al. 2014 oriented bounds; Reshetov and Luebke 2018
  "Phantom Ray-Hair Intersector"). Exact and compact, but software intersection is slow on
  RT cores; Embree and OptiX use it on CPU or older hardware.

### Simulation

PhysX 5 has no hair or rod solver; the closest is PBD particles with springs. The methods
games and engines use:

- **Muller, Kim, Chentanez 2012**, "Fast Simulation of Inextensible Hair and Fur" (dynamic
  follow-the-leader, NVIDIA PhysX research). Each strand solved root to tip in one pass with a
  velocity correction; very cheap, no stretching, stable at game step sizes.
- **AMD TressFX** (MIT): guide strands on compute, length constraints, local and global shape
  constraints pulling each vertex towards the skinned rest pose, capsule collision, wind;
  a few percent of strands simulated, the rest interpolated from guides.
- **Kugelstadt and Schomer 2016**, "Position and Orientation Based Cosserat Rods". Adds twist
  and bend with orientations; Unreal's groom physics (Niagara strand solver) is rod-based.
- **Frostbite** strand hair (EA, SIGGRAPH 2019 course, shipped in Dragon Age: The Veilguard
  2024): compute-simulated guides, interpolated render strands, strand rasteriser.

The module's `skinned_cloth.glsl` is already the TressFX scheme in all but name: skinned
targets with a max distance are the global shape constraint, tethers are follow-the-leader's
length bound, and the capsules and wind are shared. A strand is a cloth with only edge and
bend constraints along a chain. So hair simulation reuses the PhysX module's GPU cloth solver
with a strand topology, rather than PhysX particles (which would put another CUDA step on an
already busy GPU, see `physx.md` finding 1).

### Level of detail

Unreal switches strands to cards to meshes by screen size; Frostbite and TressFX cull and thin
strands with distance. An open world can only afford strands within a few metres of the camera;
everything further is card or shell hair, which is why stage 1 matters even when stage 2 exists.

### Licences

- RTXCR is three repositories with different terms (checked 9 Nov 2026 by cloning them):
  - `RTXCR-Material-Library`: the hair BCSDF files (`HairChiangBSDF.hlsli`,
    `HairFarFieldBCSDF.hlsli`, `HairMaterial.hlsli`) each carry an MIT header, although the
    repository's `License.txt` is the NVIDIA RTX SDKs licence. Valence ported these files with
    their MIT header; we can do the same (one line in References, header kept).
  - `RTXCR-Geometry-Library` (`CurveTessellation.h`, which builds DOTS and tubes): NVIDIA
    proprietary header ("any use, reproduction ... without an express license agreement ...
    is strictly prohibited"). Not vendored. DOTS is simple enough to write from the
    description (two orthogonal strips per segment, widths scaled by `(pi/4) / sin(pi/4)` so a
    strip pair covers the same projected area as the round strand).
  - The RTXCR sample (`hair.hlsli` and the rest): proprietary header. Reference only.
- pbrt-v4 `HairBxDF` (Apache-2.0) and Cycles' hair BSDF (Apache-2.0) are the cross-checks for
  the port (white furnace, lobe values).
- TressFX is MIT.

## Design

### Stage 1: hair BCSDF on mesh and card hair

- **BaseMaterial3D Hair section** (feature flag, off by default): `hair_melanin`,
  `hair_melanin_redness` (pheomelanin share), or `hair_color` as absorption by colour (Chiang
  section 4.2 inversion); `hair_roughness` (longitudinal), `hair_radial_roughness`
  (azimuthal), cuticle tilt `hair_tilt` 2 degrees; IOR 1.55. Shader
  outputs `HAIR_MELANIN`, `HAIR_TANGENT` for custom shaders. Same properties drive raster.
- **Strand direction**: the anisotropy flow map if set, else the tangent along UV v (how card
  UVs are laid out), else a direction from a crown point projected onto the surface (for
  sculpted shells with arbitrary UVs; one `hair_crown` vector per material).
- **Path tracer**: port RTXCR's MIT hair files to GLSL. Chiang R/TT/TRT/residual lobes with
  its importance sampling, NEE and MIS through the existing `bsdf_pdf` path; the far-field
  model (one evaluation per hit, `h` integrated in closed form) as the default for cards and
  shells, where there is no true `h`. Apply the fix Valence found in RTXCR's Chiang pdf (a
  density error that made a white furnace return +7.6 %).
- **Thin cards**: alpha-tested cards pass TT straight through, as Transmission does.
- **Solid shells** (Tripo heads): TT and higher lobes would enter the head, which has no
  hair inside. Fold them back to the reflection side through Zinke's dual-scattering forward
  and backward terms, so a shell keeps the soft backlit colour without fake geometry.
- **Raster**: Karis 2016 fit of the same lobes in the scene shader, so raster and path traced
  hair agree in colour (the "path tracing must not remove detail" check compares them).
- **Setting**: `rendering/pathtracing/hair` (off = today's GGX on hair materials).
- **glTF**: no hair extension exists; the Hair section is set after import (or by a material
  override in the import settings).
- **Tests**: white furnace on lavapipe (Chiang is energy conserving: an absorption-free fibre
  must return 1 within noise), the Disney paper's colour chart for melanin values, a
  `docs/bench/materials --scene=hair` shot pair; RR check on the PC (hair highlights are a
  known DLSS RR weak spot, compare with `--no-rr`).

### Stage 2: strands (later)

- **Asset**: a `HairGroom` resource of guide and render curves bound to a skinned mesh,
  imported from Blender hair curves (Alembic or a glTF extras block); scalp binding by
  nearest triangle and barycentrics, as Unreal and TressFX do.
- **Geometry**: DOTS triangles by default (works on every RTX card and on lavapipe), LSS when
  the extension is present (RTX 50), same BCSDF with the true `h` from the hit. Rebuilt, not
  refitted (stage 2 "Rebuilt BLAS" below); strand LOD by screen size, falling back to the stage 1 card or shell.
- **Raster**: strands drawn as camera-facing ribbons with the stage 1 raster shading;
  a strand rasteriser (Frostbite, Unreal visibility buffer) only if measured necessary.
- **Simulation**: guide strands on `SkinnedClothSolverGPU` with a chain topology, Muller 2012
  follow-the-leader for inextensibility, skinned rest pose as global shape, the character's
  existing cloth capsules for collision, world wind. Render strands interpolated from guides.
- **Cost at scale**: strands for the player and characters within a few metres only; crowds
  and anything past the cutoff use stage 1 hair.

## Stage 1 as built

Paulo picked B (stage 1 now, strands after). Stage 1 differs from the design above where the
code was simpler or measured better:

- **Properties**: `hair_enabled`, `hair_color_mode` (albedo or melanin), `hair_melanin`,
  `hair_melanin_redness`, `hair_roughness`, `hair_radial_roughness`, `hair_cuticle_tilt`,
  `hair_direction` (crown, tangent, bitangent), `hair_crown`, `hair_cards`, `hair_mask_texture`
  (for single-material characters such as Tripo's). No custom shader outputs yet.
- **Path tracer** (`raytracing_hair_inc.glsl`): written from pbrt-v3/v4's `HairBxDF`
  (Chiang 2016, residual lobe included in the pdf and sampled), not ported from RTXCR. The
  fibre offset `h` is drawn per path vertex, which averages over the fibre the way a far-field
  model does. Checked in a Python mirror: white furnace 1.000, pdf integrates to 1, sampling
  density matches the pdf.
- **Shells** fold the scattering across the geometry plane (`f(L) + f(mirror L)`), cards pass
  it through. Instead of Zinke's dual scattering, both use the colour Chiang's section 4.2
  gives a mass of hair: the fibre's absorption is raised to `-ln(c) / (pi / 2)`, which makes one
  fibre's albedo match `c` within 0.05 for `c` from 0.3 to 0.9, so the path tracer, the raster
  and `rendering/pathtracing/hair` off all show the same hair colour. The cost: one scatter, so
  no soft multiple-scattering glow deep in light hair.
- **Raster**: anisotropic GGX across the strands (ANISOTROPY 0.8, Kajiya-Kay-like band) and
  the melanin colour, not the Karis fit. A Karis/Marschner raster lobe is a follow-up.
- **Bench**: `docs/bench/materials --scene=hair [--hair=back|mask|cards]`.
- **Open**: RR check on the PC (hair speckle is a known RR weak spot).

## Stage 2a as built: strand geometry

- **HairGroom** resource: strands as polylines (`points`, `strand_point_counts`), root triangle and
  barycentrics when grown. `grow_on_mesh()` spreads roots by area under a mask, leaves the
  surface combed away from a crown, droops, curls (helix) and frizzes, kept outside the ellipsoid
  of the scalp's bounds. `load_hair_file()` reads Cem Yuksel's HAIR format.
- **HairMesh** (PrimitiveMesh): two crossed strips per segment (the DOTS layout, written from its
  description, not NVIDIA's proprietary geometry library), tapered root to tip, strip frames
  carried by parallel transport. UV.x across the strip (its tangent), UV.y root to tip.
- **Hair direction Strands** on BaseMaterial3D: strands along the bitangent, light passes through,
  and the path tracer takes the true fibre offset `h` from the hit instead of drawing it: the
  offset across the strip, projected on the axis across the view (pbrt's sign convention).
- From Blender (hair curves object selected), a HAIR file for `load_hair_file()`:

```python
import bpy, struct
obj = bpy.context.active_object
curves = obj.data
sizes = [c.points_length for c in curves.curves]
with open(bpy.path.abspath("//hair.hair"), "wb") as f:
    f.write(b"HAIR" + struct.pack("<III", len(sizes), len(curves.points), 3))
    f.write(struct.pack("<Ifffff", 0, 1.0, 0.0, 1.0, 1.0, 1.0) + bytes(88))  # 128-byte header
    f.write(struct.pack(f"<{len(sizes)}H", *[n - 1 for n in sizes]))
    for p in curves.points:
        v = obj.matrix_world @ p.position
        f.write(struct.pack("<fff", v.x, v.y, v.z))
```

  (Blender is Z-up in metres: load with `load_hair_file(path, 1.0, true)`.)
- **Next (2b)**: guide strands simulated on the cloth compute, render strands following them.

## Stage 2b as built: strand simulation

- **PhysXHair3D** (PhysX module, `cloth/`): a node that is the head. It simulates every strand of
  a HairGroom on compute (`hair_strands.glsl`, one thread per strand, any GPU, no CUDA) and draws
  it as crossed strips rebuilt in `vertex()` from a positions texture (no CPU readback). Its own
  pass next to `skinned_cloth.glsl` rather than the cloth solver itself: a strand is a chain, so
  one thread walks it root to tip and the cloth's graph colouring and tethers are not needed.
- Per substep: the root moves with the head (transform blended across substeps, so a fast head
  sweeps its roots); the other points take a Verlet step under gravity, wind with per-strand
  gusts and drag, and are pulled toward the groomed pose carried by the head (TressFX global
  shape, `root_follow` fading to `tip_follow` over `follow_range`, 0.3 of the strand: pulled along the
  whole strand, even a gale barely moved the hair). Then root to tip: local shape (each rest segment turned
  by the parent's change of direction, `shape_stiffness`), collision spheres, and
  follow-the-leader length with the DFTL velocity correction (`length_damping`, Muller 2012).
- Every strand simulates; no guide interpolation yet. 5,000 strands of 20 points is 100k points,
  a small dispatch next to the path tracer. Guides plus interpolation (TressFX, Frostbite) are the
  step for 100k-strand grooms.
- Custom shaders shade as hair under PT: new outputs `HAIR`, `HAIR_ABSORPTION`, `HAIR_ROUGHNESS`
  and render modes `hair_strands` / `hair_cards`, read by the custom hit-group path the same way
  BaseMaterial3D's Hair section is. The node's built-in shader uses them, with melanin colour.
- No strand-strand collision (TressFX and Frostbite skip it too; shape constraints keep volume).
- Revision after the first clips read as heavy rope (HairWorks' Physical tab as the reference:
  mass scale, damping, inertia scale and limit, stiffness strength / damping / root / tip / bend,
  hair interaction; guide curves with interpolated strands):
  - **Air**: velocity relaxes toward the air's at `air_drag` (5/s; one loose fibre is ~20/s,
    falling at ~0.5 m/s), implicit. `wind` is the air's velocity in m/s, with `turbulence`:
    eddies of `turbulence_size` carried along by the wind (Taylor's frozen turbulence).
  - **Guides**: `guide_ratio` (0.1) of the strands simulate; the rest follow their three nearest
    guides by root (inverse square distance), each guide's point at the same share of its length
    plus the groomed offset turned with the guide's segment (TressFX follow hairs). Strands move
    in clumps and keep their own curl.
  - **Inertia scale / limit** (0.6, 0.5 m/s): above the limit, part of the head's motion carries
    the strands instead of being left to inertia.
  - **Shape damping** (0.5): part of the global shape pull moves the point without becoming
    velocity, so it settles instead of bouncing.
- Bench: `docs/bench/materials --scene=strands_sim --fixed-fps 30 --write-movie` (`--hair=wind`: head
  still in a gusty gale).

## Stage 2c: the TressFX solver

The approximation above (DFTL, my own shape and inertia terms) was replaced by a port of AMD
TressFX 4.1's simulation (MIT, GPUOpen; `TressFXSimulation.hlsl`), after Paulo asked for the
weight of HairWorks hair (HairWorks itself is DX11/12, GameWorks-licensed and discontinued).
TressFX runs one kernel per stage over all strands; here one thread walks a guide strand through
the same stages, which is the same maths (length constraints run Gauss-Seidel root to tip
instead of TressFX's red-black Jacobi, which converges faster). Per substep:

1. **Pinned roots**: the first two points follow the head (TressFX's immovable vertices), so the
   root segment keeps the groomed direction.
2. **Integrate**: Verlet with TressFX's `decay = exp(-damping * 60 dt)` (damping 0.08), except
   the velocity decays toward the air's rather than zero: in still air it is TressFX's, in
   `wind` (m/s, with gusts and carried turbulence, kept from 2b) the hair takes up the air at
   4.8/s, the drag rate that read right in 2b.
3. **Global shape**: `p += global_stiffness * (groomed - p)` for points within `global_range`
   (0.1 per 1/60 s over 0.3 of the strand; TressFX ships 0 and 0, so this is a groom choice).
4. **Velocity shock propagation**: the rotation from the old root segment to the new, plus the
   root's move, applied to the rest of the strand and its previous positions with weight
   `vsp_coeff` (0.8), or 1 when the root's acceleration exceeds `vsp_accel_threshold`
   (TressFX's 1.4 cm/frame² at 60 Hz, about 50 m/s²). This is what makes the hair weighty but
   attached: it keeps up with a turning head instead of trailing like rope.
5. **Local shape**, `local_iterations` (2) times: for each point, the next segment's groomed
   vector turned by the rotation from the groomed parent segment to the current one; both ends
   moved toward it, stiffness `0.5 * min(local_stiffness, 0.95)` (0.9 by default). Keeps waves
   and curls.
6. **Length**, `length_iterations` (2) times: distance constraints, half each, all on the free
   end next to a pinned point.
7. **Collisions**: points inside a sphere are pushed out and their velocity zeroed (prev = pos).
8. **Speed clamp**: `max_speed` (12 m/s; TressFX's 20 cm per frame).

Stiffnesses given per 1/60 s are converted per substep (`1 - (1 - s)^(60 dt)`), so `substeps`
changes accuracy, not the look. Follow strands are unchanged from 2b (three nearest guides, the
groomed offset turned with the guide segment; TressFX adds its offset unturned).

Test head: 30,000 strands (3,000 guides) of 20 points, 0.3 mm wide at the root.

## Stage 2d: raster strands (TressFX coverage)

Raster strands 0.3 mm wide are far below a pixel, so each pixel either hits one or misses: grain
that no amount of strands fixes. TressFX (`TressFXStrands.hlsl`, `ComputeCoverage` in
`TressFXRendering.hlsl`), HairWorks (MSAA coverage) and Unreal (minimum pixel width plus
coverage, resolved by TAA) all draw strands at least a pixel wide and fade them to the share of
the pixel the real fibre covers. Ours, in the PhysXHair3D render shader, raster only:

- One ribbon facing the camera (the second crossed strip collapsed), half width = real half
  width + 0.71 px, the pixel measured from the projection and `VIEWPORT_SIZE` at the point's depth.
- Coverage: wider than a pixel, solid with a one-pixel soft edge; thinner, a tent across the
  ribbon whose area equals the strand's real width, so the hair's total opacity is physical.
- Blended, as TressFX blends: `ALPHA` = coverage. First tried hashed alpha (`ALPHA_HASH_SCALE`,
  #203): order-free, but dither that only TAA cleans up, so stills stayed grainy. Blending needs
  order: unsorted, the far side of the head painted over the near side and the skull showed as a
  dark disc. So the solver sorts the strands every frame (MODE_SORT_KEYS: each strand's middle
  point's view depth; MODE_SORT_STEP: bitonic sort on the GPU, 120 passes for 32k strands) and
  MODE_OUTPUT writes the positions in that order, fixed-size slots per strand (padded, w = -1),
  so the static index buffer draws far to near. Per-strand order, not per-fragment (TressFX's
  PPLL/ShortCut): a strand that wraps from back to front can still be slightly off, which thin
  strands hide. Smooth with no AA; TAA or MSAA still help on edges.
- Shadow maps: the same ribbons; coverage as the share of texels kept (interleaved gradient noise
  discard, no blending there), so the hair's shadow is partial and accumulates through the volume, a stochastic stand-in for TressFX's and Unreal's deep opacity maps. The
  widening is capped at 2 mm there (a far cascade's texel would make every strand centimetres
  wide; that stalled lavapipe) and at 1 cm elsewhere.
- Path tracing keeps the real-width crossed strips (`IN_PATH_TRACER`, a new spatial built-in:
  true in the RT capture variant and in hit shaders), so PT detail is unchanged.

Bench: `--scene=strands_sim --raster --aa=taa|msaa|both|none`.

## Stage 2e: raster hair shading and light through the hair

With Godot's standard anisotropic GGX on the strands, the side away from the light fell black: a
lambert-style N.L on a ribbon facing the camera, and shadow maps where every strand blocked
light fully. Real hair is lit there by light travelling through the fibres (TT) and by multiple
scattering between them, which is most of what blonde hair looks like (Zinke et al. 2008: the
multiply scattered part dominates for light hair). What engines do:

- Unreal (Karis 2016, `HairShading` in `ShadingModels.ush`): Marschner's R, TT and TRT lobes with
  Gaussian longitudinal terms and cheap fits for the azimuthal terms (`Np` R `0.25 cos(phi/2)`,
  TT `exp(-3.65 cos phi - 3.98)`, TRT `exp(17 cos phi - 16.78)`), absorption as powers of the base
  colour, and a multiple scattering approximation: light wrapped around a normal facing the
  viewer, mixed with Kajiya-Kay diffuse, tinted `pow(base / luma, 1 - shadow)` so deeper hair
  turns a richer colour. Strand groom adds deep opacity maps and a dual scattering LUT.
- TressFX: Kajiya-Kay with two shifted highlights plus deep shadow / opacity fragments.
- Frostbite and others: Marschner-like lobes in one form or another, with deep opacity shadows.
- Zinke et al. 2008, dual scattering: global multiple scattering along the shadow path is the
  forward transmittance of one fibre to the power of the strands crossed (from a deep opacity map),
  plus a local constant term.

Ours (PhysXHair3D `hair_shading`, default on; off = the previous standard lighting):

- A `light()` in the render shader evaluates Unreal's model per light, with the strand tangent
  from the vertex stage. The longitudinal widths use Chiang's mapping of the fibre roughness and
  the same 2 degree cuticle tilt, so the raster highlights sit where the path tracer puts them.
  All of it goes to `SPECULAR_LIGHT` (colour is already in the lobes).
- The shadow term for the tint is the light's attenuation for directional lights (shadow only);
  omni and spot lights mix falloff into it, so their tint uses 1 (no tint).
- Shadow maps: each strand keeps `coverage * (1 - 0.91 * luma(sqrt(base)))` of its texels: one
  fibre's forward transmittance (two Fresnel crossings at n = 1.55, absorption across it as
  Unreal's `Tp` at normal incidence). Through n strands, light falls as that to the n-th power,
  the dual scattering global term, with no deep opacity map: our stochastic shadow map already
  counts strands. Blonde lets about 60% through a fibre, dark brown about 20%.
- The path tracer ignores `light()` and keeps its own Chiang BSDF.

Bench: `--scene=strands_sim --raster --hair=wind_wavy[_back][_blonde][_plain]`.

## Stage 2f: distance LOD

Hair far away is all fill: tens of thousands of blended ribbons, each under a pixel. What
engines do:

- TressFX 4.1: `LODStartDistance`, `LODEndDistance`, `LODPercent` and `LODWidthMultiplier`;
  the strands are shuffled at load, so drawing the first share of them is an even random subset,
  and the drawn ones are widened.
- Unreal groom: LOD levels with a curve decimation share and a thickness scale per level, then
  cards and meshes further out; strand count follows screen size.
- HairWorks: density and width scaled with distance (`lodDistanceFactor`, `lodWidthFactor`).

Ours (PhysXHair3D `lod_enabled`, `lod_start_distance` 2 m, `lod_end_distance` 12 m,
`lod_strand_ratio` 0.25): the share drawn falls linearly with camera distance to the ratio. Each
strand has a fixed random rank (PCG hash of its index), and MODE_OUTPUT flags a strand ranked
above the share by adding 2 to its texels' w. The render shader collapses flagged strands in
raster (zero width, no fragments) and widens the rest by 1 / share, so with TressFX coverage the
hair's total opacity stays the same. The padding past a strand's end now also draws nothing
(before, a zero-coverage ribbon). The simulation (guides and followers) and the path tracer keep
every strand at real width: path tracing must not lose detail, and a dropped strand that came
back would need its follow positions anyway.

Found while measuring it: since #203 the pixel size was computed from `PROJECTION_MATRIX[1][1]`,
which is negative (the projection flips y), so it came out huge and every raster strand was
widened by the 1 cm cap (2 mm in shadow maps) instead of 0.71 px: hair was a soft smudge of 2 cm
ribbons at any distance, and that much wider ribbon hid the LOD's drop in strands. With `abs()`
the strands are sharp, a near frame renders about 3x faster on lavapipe, and LOD at 8 m matches
drawing every strand (mean colour within 0.3/255) while the frame takes about a third less.

Cards at range came with stage 3, the vertex work and screen size with stage 2k.

## Stage 2k: strands by size on screen, and fewer waits on the GPU

An Nsight capture of the game's metro (4090, raster, 23 Dec 2026) put one character's five grooms at
8.1 ms and his garments at 4.0 ms, with his head about 16 pixels across. Two causes:

- Everything ran for every strand. The thick strands of stage 3 take over only once the widest clump is
  2 pixels across, and one wide clump kept all 119,290 scalp strands going just short of it. Passes
  that only touch guides were also dispatched over every strand and point.
- 515 hair and 845 garment dispatches ran one after another, each with a barrier, most with a few
  microseconds of work. The GPU waited more than it worked.

What engines do:

- Indiana Jones and the Great Circle ([SIGGRAPH 2025, Advances](https://www.advances.realtimerendering.com/s2025/content/Strand%20Hair%20in%20IJGC%20-%20Final%20Slides%20(Post-Conference).pdf)):
  the strands are in random order, a level of detail is the first part of the buffer with the thickness
  scaled up, and the budget is about half a segment a pixel.
- Unreal's grooms ([docs](https://dev.epicgames.com/documentation/en-us/unreal-engine/setting-up-level-of-detail-for-grooms-in-unreal-engine)):
  Auto mode sets the curve count from the size on screen.
- Dragon Age: The Veilguard ([EA](https://www.ea.com/technology/news/strand-hair-dragon-age-the-veilguard)):
  strands thinned out for shadows, hair not simulated off screen.
- Unreal's Niagara runs the same simulation stage of many emitters side by side between barriers.

Ours:

- **Strands** (`lod_strands_per_pixel` 16): the strands kept cross each pixel of the hair 16 times on
  average, 1024 at least. One fixed random order (hair cards' strands, guides, followers) makes the
  first N an even subset; only those are placed, kept off the body, put in the opacity maps, sorted and
  written. The guides always solve in full and a follower's place comes from its guides alone, so the
  motion is the same at any count and a returning strand is where it would have been. A returning
  strand has no motion vector for one frame.
  The size is that of the viewport that shows the hair largest, in the pixels it is shown at (the window's content
  scale included); hair beside or behind the camera counts as if at the view's corner. With `simulating` off no more
  steps follow the cameras, so the last one draws every strand (`docs/bench/hair_lod --rules` checks all of this).
- **Opacity maps**: no more cells across than the hair has pixels (32 to 256).
- **Render mesh**: also made with a quarter of the slots, a sixteenth and so on, and the smallest that
  holds the strands is drawn. The path tracer takes its strand count from these meshes, so its
  acceleration structure is remade only at those steps, with a fifth of hysteresis. The new structure is
  built in the frame of the change, outside the build budgets, so one hair in the scene changes a frame:
  after a camera cut the others keep their mesh and its strands until their turn, those that need more
  strands first. The size goes by distance there, not by depth in the view, so it stays when the camera
  turns away: rays still meet hair behind it. Ray traced GI traces the same meshes, so with it on the full mesh stays.
- **Sort**: 1024 strands at a time in one thread group's shared memory (`MODE_SORT_BLOCK`), and the
  strides longer than that up to three a pass (`MODE_SORT_STEP`, a thread sorting the 8 strands they tie
  together, as a radix 8 FFT does), so 131,072 slots take 21 dispatches instead of 153 and a distant
  head's 1024 take 2. The path tracer doesn't blend, so there it isn't sorted.
- **Waits** (`SolverPassBatch`): every cloth's and hair's passes are collected and run just before the
  frame is drawn. Each pass has a stage, one past the last pass whose data it reads, and a stage's passes
  run side by side, then one barrier: the dependency levels of a frame graph
  ([O'Donnell, GDC 2017](https://www.gdcvault.com/play/1024612/FrameGraph-Extensible-Rendering-Architecture-in)).
  In one groom the body's distance field is built beside the steps, the opacity maps beside each other and
  beside the sort. With 131,072 slots, 4 maps and 4 substeps that is 32 rounds instead of 78, 13 instead of 36 for a
  distant head (counted
  with the volume grid made once a frame; made each substep, up to two more for every substep past the first), and other grooms fit in the same rounds. The picture is the same to the last bit
  (`docs/bench/solver_batch --apart`, 900 to 70,000 strands a head). Cloth
  runs before hair, so hair resting on a cloth now meets this frame's cloth, not last frame's.
  `BERLENGA_SOLVERS_ONE_BY_ONE=1` runs them apart, for timing.

Measured on lavapipe with a real groom (119,290 strands) beside every strand drawn, in the same
frames (`docs/bench/hair_lod`), raster:

| hair on screen | strands drawn | against every strand | average colour |
|---|---|---|---|
| 18 px | 1,955 | 47.9 dB | within 0.1 levels |
| 24 px | 2,606 | 43.2 dB | within 0.1 |
| 48 px | 5,213 | 37.2 dB (distance LOD alone, 30,000 strands: 38.4) | within 0.2 |
| back at 96 px after being 20 px | all | 42.3 dB | |

Two copies that both draw every strand differ by 42.4 dB in the same scene: strand collision is not
repeatable from run to run. Three times the strands (48 a pixel) at 48 px gave the same 37.2 dB, so 16 is
where more strands stop helping. Growing from 10 to 96 px over 60 frames, no frame changed the picture more than
0.9 levels RMS beyond what the hair with every strand changed.

Path traced (`--pt`, 64 samples a pixel), in the same frames:

| hair on screen | strands traced | against every strand | average colour |
|---|---|---|---|
| 24 px | 6,495 | 33.3 dB | within 0.2 levels |
| 48 px | 6,495 | 32.5 dB | within 0.8 |
| 120 px | 29,054 | 33.0 dB | within 0.2 |

Measured with `rendering/pathtracing/dynamic_blas_build_triangle_budget` lifted. Every strand of this groom is
far over the default budget of 500,000 triangles a frame, so its structure could be some frames old while
the smaller one kept up, and the two showed different poses (3 dB lower). Such hair is now rebuilt outside the
budget once it could be a pixel behind; with fewer strands it fits the budget again.

Bench: `docs/bench/hair_lod` (`--sweep` for pops and the pictures where a count changes, `--back` for the return to full detail,
`--cut --heads=4` for a camera cut with several heads),
`docs/bench/solver_batch`.

On an RTX 4090 the path traced game went from 31.4 to 19.9 ms a frame on the train and from 28.0 to 18.8 ms on the roof with
fewer strands (86980a23, 1080p, DLSS Quality, two launches each way within half a millisecond). The acceleration structure
builds, vertex capture and solving are what shrink; tracing costs the same.

Bench: `--scene=strands_sim --raster --hair=wind_wavy_far[_nolod]`.

### One ribbon a strand in raster

The render mesh had two crossed ribbons a strand, as rays need. The rasterizer turns the first to the camera and
collapses the second to a line, but its vertices still ran in every pass, shadow maps included, and its triangles were
still culled one by one. On phones that counts for more: "the vertex shading must be executed even if the primitive is
eventually culled" ([Arm GPU Best Practices, revision 3.4, 2025](https://documentation-service.arm.com/static/67a62b17091bfc3e0a947695),
section 3.3), and with deferred vertex shading (Immortalis-G720 on) a small triangle's positions may be worked out up to
three times ([Arm on the G925](https://developer.arm.com/community/arm-community-blogs/b/mobile-graphics-and-gaming-blog/posts/immortalis-g925-the-fragment-prepass)).

The mesh now has one ribbon where only the rasterizer draws it, and two in Forward+ while a view that shows the hair is
path traced, while ray traced GI is on, and under a shader of the user's own. It is asked every frame, paused or not, so
a photo mode that turns path tracing on gets the crossed ribbons. With one ribbon a change of level rebuilds no ray
tracing structure, so the levels halve instead of quartering and fewer empty slots run.

Hair of 6,400 strands of 13 points and its shadows under a sun, Mobile: 1.25 M triangles a frame to 635 k up close, 164 k
to 87 k five times farther. The pictures are the same bit for bit.

### Fewer strands on phones

`physics/physx_3d/hair/strands_per_pixel_scale` multiplies `lod_strands_per_pixel` of every hair: 1, and 0.5 on phones,
so 8 strands cross a pixel instead of 16. Strands are blended, so each one is shaded: on a GPU that draws in tiles the
hidden surface removal that spares opaque layers skips them ("for compatible, transparent primitives, it simply skips
them", [Arm on the G925](https://developer.arm.com/community/arm-community-blogs/b/mobile-graphics-and-gaming-blog/posts/immortalis-g925-the-fragment-prepass)).
Indiana Jones and the Great Circle allows about half a segment a pixel on consoles (above). A phone's pixel is also about
a third of a monitor's across.

The same 6,400 strands, 107 pixels across, Mobile, against every strand, over the hair's own pixels (lavapipe, so the
time only ranks them):

| strands a pixel | drawn | against every strand | average colour | frame |
|---|---|---|---|---|
| 16 | 6,400 | same | same | 1 |
| 8 | 3,288 | 31.2 dB | within 0.3 levels | 0.7 |
| 5 | 2,055 | 28.4 dB | within 0.2 | 0.6 |
| 3 | 1,233 | 27.0 dB | within 0.5 | 0.45 |

At 8 the outline, the mass and the locks are the same and the thin strands over the brow are fewer. At 3 they clump into
bars. The guides solve in full at any count, so the hair moves the same.

### Light per strand point

`physics/physx_3d/hair/light_per_point` (on for phones, Mobile renderer, hair with `hair_shading`) works the sun's and
the sky's light out once per strand point, in vertex(), and each pixel only interpolates it. A pixel under the hair is
drawn by many strands (above), and each of them ran the whole lighting: the three lobes, the shadow map, the sky map. The
points of a strand are closer together than the light changes. Indiana Jones and the Great Circle does the same for its
software-drawn strands ("Strand Hair in IJGC", SIGGRAPH 2025, Advances in Real-Time Rendering).

Lamps stay per pixel: they are near, and their loops leave the shader when none reaches the hair.

- **Engine** (`render_mode sun_and_sky_in_vertex`, for any spatial shader): vertex() asks for the light with
  `vertex_sun_direction()`, `vertex_sun_light(world_position)` (energy, shadow map, clouds and smoke included),
  `vertex_sky_light(world_position, normal)` and `vertex_sky_reflection(world_position, direction, roughness)`, all in
  world space, and hands the result to fragment(), which writes it to EMISSION (with this mode EMISSION is taken as
  already exposed). The fragment stage then leaves the first directional light and the sky out. A second directional light
  stays per pixel. Where a lightmap, SDFGI, a reflection probe or ambient occlusion changes the sky's light at each pixel,
  the sky functions return zero and the fragment stage keeps it. The other renderers light per pixel: there the functions
  return zero and the mode does nothing.
- **Shadow edges** run along the strands over one segment instead of one pixel: the only difference to see.

Arm's offline compiler (malioc 2026.7), the hair's colour pass with sun, sky and fog, per pixel:

| | arithmetic, Mali-G68 | arithmetic, Immortalis-G925 | load/store, G925 | registers |
|---|---|---|---|---|
| per pixel | 22.1 | 9.6 | 15 | 64 (half the threads) |
| per strand point | 1.5 | 0.7 | 1 | 27 (all threads) |

The vertex stage grows from about 11 to 30 arithmetic cycles (G68, all paths added up): the trade pays while a segment covers
more than a few pixels. No phone time yet. In the Harbour demo's giant (2,650 strands of 13 points) on lavapipe, two
runs: the hair's share of the frame went from 94 to 37 ms and from 88 to 24 ms.

Test: `docs/bench/hair_point_light` (`--test`), the same hair both ways under nine sets of lights: less than 1 level of
255 apart on average over the hair.

The strands' raster normal now faces the viewer. It faced away, so hair took the sky's light from behind it: in shade it was
lit by the horizon it stands against.

## Stage 2g: body collision (signed distance field)

Spheres fit a skull well and shoulders, collars and backs badly. What engines do:

- TressFX 4.1 (`TressFXSDFCollision.hlsl`): every frame the skinned collision mesh writes a
  signed distance field on the GPU (per triangle, the cells in its padded box take the smaller
  distance with an atomic min, signed by the face), then each hair vertex inside the margin moves
  out along the field's gradient (central differences of trilinear samples).
- Unreal groom: physics asset capsules and spheres (Niagara), optionally a skinned mesh SDF.
- HairWorks: collision spheres and capsules.

Ours (PhysXHair3D `collision_body`, `collision_cell_size` 1 cm): the TressFX scheme, with the
field filled everywhere. The body's triangles are skinned on the CPU (skeleton x bone pose x bind
pose, weighted, as the GPU skins; rigid meshes take their transform) and uploaded. In a grid of at
most 64^3 reaching 5 cm past the body: MODE_SDF_BUILD gives each cell a triangle crosses its
smallest distance (`atomicMin` on the float's bits), MODE_SDF_SEED marks which triangle that is,
jump flooding (Rong and Tan 2006, steps 32..1 plus one extra step 1) carries the nearest triangle
to every cell, and MODE_SDF_FINAL stores the distance to it, signed by its face. TressFX keeps only
a narrow band, so a strand more than a few cells inside stayed there; tried first, and a groom
whose rest pose crossed the shoulders hung straight through them. MODE_SDF_COLLIDE runs after the
followers are placed, per strand past the two pinned points, and like the spheres it stops a
pushed point (prev = pos). Limits: a closed mesh is assumed; the sign comes from the nearest face,
right past convex edges and approximate in concave ones.

Bench: `--scene=strands_sim --raster --hair=wavy_box[_body][_skinned]`.

## Stage 2h: hair volume (strand interaction)

Without it, strands pass through each other: hair falling on the shoulders or blown flat packs
into a thin sheet, and every strand swings on its own. Simulating strand-strand contacts directly
costs O(n^2) and is noisy; production and engines use a grid instead:

- Petrovic, Henne, Anderson 2005 (Pixar, "Volumetric Methods for Simulation and Rendering of
  Hair"): splat the hair's density and velocity into a coarse grid; filter each point's velocity
  toward the grid's (friction), and push hair out of cells denser than a target (pressure).
- McAdams, Selle, Ward, Sifakis, Teran 2009 ("Detail Preserving Continuum Simulation of Straight
  Hair"): the same continuum view with an incompressible-style pressure solve, plus point
  contacts where detail matters (film, offline).
- Unreal's groom solver (Niagara): a velocity and density grid built from the strands each step,
  used for friction and a pressure push between strands, as Petrovic.
- TressFX 4.1 and HairWorks: none (strands pass through each other).

Ours (PhysXHair3D `volume_enabled`, on; `volume_friction` 0.2, `volume_stiffness` 1.0):
Petrovic's scheme. The grid is 32 cells a side in groom space (it moves with the head), covering
the groom grown by half its longest strand. At build the CPU splats the groom's own guide points
into it (the rest density); each substep MODE_VOL_SPLAT splats the guide points' density and
velocity (trilinear, fixed point atomics) and in MODE_STEP every point takes `volume_friction` of
the gap to its neighbours' mean velocity and is pushed down the gradient of the density above
the rest one (never below half the groom's mean, so blown hair can gather a little before it
pushes). Only guides take part (follow strands ride them). Off: as before.

The pressure is explicit, so its strength has a bound: a pressure wave (its speed squared is `volume_stiffness` times the
density in means of the groom's) may cross 0.4 of a cell in a step, as in weakly compressible SPH (Monaghan 1992; Becker
and Teschner 2007). On a head's grid of 6 mm cells the default 1.0 was 40 times past it at 60 fps, with one grid a frame:
hair at rest jumped 4 mm a frame (the median point) and never settled. The grid is now made anew each substep, and the
strength nears the bound smoothly, by the density at each point (0.28 for 1.0 on that head at the mean density): 0.04 mm
a frame at rest, and the hair as full as before.
The bound goes by the square of the substep, so under a low frame rate the same `volume_stiffness` pushes less (about 0.09
at 30 fps with the same substeps) and the hair settles a little flatter; more `substeps` give it back.

Bench: `--scene=strands_sim --raster --hair=wavy` against `--hair=wavy_novolume`.

## Stage 2i: motion vectors for raster strands

TAA, FSR 2 and DLSS reproject each pixel by its motion vector. Godot writes motion vectors only
for opaque surfaces, so the blended strands took the vectors of what lay behind them (the head,
or the still background): moving hair smeared and ghosted. Two things were missing: the vertex
function, which Godot runs a second time with last frame's transforms for the motion vector, read
this frame's strand positions both times; and the alpha pass did not write motion vectors at all.

What engines do: Unreal writes hair strand velocity from its own previous-position buffer (the
groom keeps last frame's positions), and translucent materials can opt in to writing velocity
("Output Velocity"). TressFX keeps no previous positions.

Ours: MODE_OUTPUT keeps where each point was put last frame (per point, so the far-to-near draw
order can change between frames) and writes it beside this frame's positions in a second image;
the shader built-in PREVIOUS_FRAME (true while the vertex function runs for last frame) makes the
hair shader rebuild the ribbon there. The render mode `alpha_motion_vectors` lets a blended
surface write motion vectors in the alpha pass, blended by its alpha (the shader passes alpha in
the vector's w; other blended surfaces leave the target untouched), so dense hair takes over a
pixel's motion as it takes over its colour. A paused simulation copies the current positions to
the previous ones (no stale motion). Raster only; the path tracer's own motion is unchanged.

Bench: `--scene=strands_sim --raster --hair=wavy_taa`.

## Stage 2j: deep opacity shadows

The raster strands shadowed themselves through Godot's shadow maps: each strand kept a share of
the texels it covered (its coverage against interleaved gradient noise). Two faults: every strand
at a texel compared against the same noise, so a texel behind several strands kept the largest
coverage rather than 1 - (1 - c1)(1 - c2)...; and a depth map holds one depth, so the hair's
self-shadow was grain that PCF only partly smoothed.

What engines do:

- Lokovic and Veach 2000, deep shadow maps: per texel, a transmittance function of depth (film).
- Kim and Neumann 2001, opacity shadow maps: opacity in slices at fixed depths.
- Yuksel and Keyser 2008, deep opacity maps: the slices start at each texel's first hair, so a
  few layers cover the hair closely; one depth pass and one accumulation pass.
- Unreal's hair: deep opacity maps (first depth plus four layers) for hair receivers, per light.
- TressFX 4.1: the distance past the first hair in the shadow map times a fibre density.
- Enderton et al. 2010, stochastic transparency: each layer draws its own random threshold, so a
  depth shadow map's coverage averages to the product of the layers' transmittance.

Ours (PhysXHair3D `deep_shadows`, on, with `hair_shading`; `deep_shadow_light`, or the brightest
shadowed DirectionalLight3D): Yuksel's map from the solver's final strand positions, 256 x 256
cells across the hair's bounding sphere, in compute: MODE_DOM_FRONT keeps each cell's first hair
(atomicMin), MODE_DOM_ACCUM adds every strand sample's coverage (width times length over the
cell's area, bilinear) to one of three layers ending 1, 4 and 15 cm past it, and the collision
spheres and collision body give the first opaque depth (the head shadows the hair behind it).
The hair shader sums the coverage up to its own depth (linear within the layers) over 4 cells and
takes `exp(-a * coverage)`, with `a` the fibre's share of light it stops (as the shadow-map pass,
light through blonde hair). So the hair is not shadowed twice, it moves its directional shadow
lookup to just in front of the first hair with a new shader output, `DIRECTIONAL_SHADOW_OFFSET`
(metres toward the light, an extra shadow bias for that fragment), which keeps everything beyond
the groom. The hair still casts into the shadow maps for every other surface, now with each
strand's own noise threshold (stochastic transparency), so the shadow behind several strands is
their product. Limits: one light; opaque things inside the hair count only through the collision
spheres and body; other directional lights lose the hair's self-shadow (their lookup moves too).

The map is read per strand point in the vertex function (4 cells, bilinear) and interpolated: a
strand is far thinner than a cell and its segments are about one cell long, so per fragment it
cost twice as much for the same picture. The fibre density in the exponent, `dom_density` 0.3,
is calibrated against a path traced frame of the same groom: mean brightness over five regions
(lit side, centre, far side, crown, lower left) is off by 130 levels in total without the map
and 43 with it; the hard terminator the head drew across the hair is gone. The far side stays
darker than the path tracer (light scattered several times inside the hair is not carried).

Cost (cloud, software Vulkan, 30k strands, 60 frames): 139 s without, 158 s with (+14%), most
of it the four compute passes; the GPU cost is on the PC queue.

Bench: `--scene=strands_sim --raster --hair=wavy` against `--hair=wavy_nodeep`.

Tried and not kept: Zinke's dual scattering (as Unreal) driven by the map's hair count, with
the forward transmittance af^n, the lobes spread by n fibre widths and the back-scattering A_b
in place of the wrapped multiple-scattering term. Against the same path traced frame the error
rose from 43 to 60-82 (best fibre density): for brown hair a fibre passes little light forward,
so A_b is small and the lit side lost the light the wrapped term gave it. The far side's
remaining gap does not move with any of it: there the head blocks the sun, and the path tracer
lights it with the sky and the light the floor bounces, which raster gets only from global
illumination (SDFGI, VoxelGI), not from the hair shading.

Also tried and not kept: sky occlusion through the hair, as Unreal's hair voxels. The solver's
32^3 density grid went to the material (head and body opaque), and each strand point marched 14
directions through it for an AO term and a bent normal for the ambient light. Against the path
traced frame the error rose from 43 to 48: the hair's raster colour is already the colour of a mass
of fibres (its own shadowing included), so occlusion only darkened hair the path tracer shows
brighter. Turning the reflections to the bent normal did lift the far side, but with a grey sky
sheen from grazing Fresnel, not the hair's colour. The experiment is kept as a patch outside the
tree. On the way it found two path tracer bugs, fixed: a material writing BENT_NORMAL_MAP failed
to compile its hit shader (the object vanished), and the dynamic BLAS scheduler never refit an item
larger than the whole refit budget (1.5 M triangles), so a 30k-strand groom stayed where it was
first built while the raster hair moved.

## Rebuilt BLAS, and a new start after a jump

A refit keeps the tree of the last build and only grows its boxes. Hair is thousands of strands thinner than the way
they swing: once each has moved by more than its own width in its own direction, the boxes overlap all through the hair,
while the bounds of the whole groom hardly change. So the bounds test of dynamic-blas-compaction.md never asks for a
rebuild, and a few rays visit a large part of the groom.

- Kulikov (MachineGames), Choi (NVIDIA). Path-Traced Hair Rendering in Indiana Jones and the Great Circle. Vulkanised
  2026: "No Refits", "No BLAS compaction"; at most 2 million segments a frame for all models together; the BLAS builds
  of a frame take 1.07 ms without hair and 2.03 ms with it as triangles (155 MB of hair BLAS) on an RTX 5080.
- NVIDIA. Best Practices for Using NVIDIA RTX Ray Tracing (updated): "Consider using only rebuilds with unpredictable
  deformations"; "Rebuild BLASes after large deformations".
- Unreal Engine, `HairSimulationSetup`: `teleport_distance`, "Teleport distance threshold to reset the simulation".

What the fork does: `PhysXHair3D` sets `rt_blas_update` to rebuild on grooms with strands over 2 cm; shorter ones (brows,
lashes, stubble) move with the skin and are refitted. A rebuild-only BLAS is made without ALLOW_UPDATE and is not
compacted. A groom larger than the build triangle budget is rebuilt as soon as it could be a pixel behind on screen,
one such groom a frame; with several due, the one farthest behind goes first. How far it is behind comes from the solver
(`RenderingServer.instance_geometry_set_rt_travel()`, C++ only): the bound roots' motion at once, the simulated points'
read back two or three frames later, as a histogram of a sample of them. The distance is taken from an anchor pose, set
anew past 1 mm, so a tremble around one pose doesn't add up, and 1 point in 50 may be farther. Hair at rest is left
alone; out of view it is rebuilt every (triangles / budget) frames while it moves. A groom with no structure for its mesh
yet is built in the same frame whatever the budgets hold, as its mesh without the solver's positions is no stand-in.
Other rebuild-only objects report no travel: they are taken to turn at 180 degrees a second. The pixel, the turn, the
anchor's reach and the 2 cm are chosen here, not published.
`BERLENGA_PT_REBUILD_LAG_PIXELS` sets the pixels, for timing (0: every frame; a large value: the budget's pace only).

`teleport_distance` (3 m at 60 fps, up to three times that in longer steps): when the head moves farther than this in
one step, the strands start over in their groomed
pose at the new place, before anything draws or traces them. Dragged along, they would span the whole way for some frames.

Measured on an RTX 4090 (1281x721, 6.26 million triangle points in the largest groom, in-launch A/B): refitted 225 ms of
GPU time a frame, rebuilt 41 ms, hair hidden 37 ms.

## Stage 2k: deep shadows from omni and spot lights

Stage 2j's deep opacity map follows one directional light; under lamps (night streets, rooms)
the hair fell back to the shadow maps' grain. Unreal's hair builds a deep shadow map per light and
groom, for local lights a perspective view from the light that just holds the groom's bounds;
TressFX's shadow likewise follows whichever light casts it.

Ours (`deep_shadow_local_lights`, default 3): up to three shadowed OmniLight3D / SpotLight3D
nodes, the ones that light the hair most (energy times Godot's omni falloff at the hair's centre,
spot lights outside their cone skipped), each get a map beside the directional light's, built by
the same passes with the map index in the push constant. A local map is a perspective view from
the light: cells across by angle (the half angle's tangent just holds the hair's bounding
sphere), depth the distance from the light less that to the sphere's near side, so the layers
(1, 4, 15 cm past the first hair) mean the same as in the directional map. Strand coverage uses the
cell's width at the segment's depth and the segment's length across the light's ray; the head's
spheres are hit by rays from the light through each cell. A light inside the bounding sphere gets
no map. The hair shader reads every map per strand point (4 cells each) and light() finds a
light's map by direction (toward an omni or spot light's position, or along a directional one).

So the hair does not shadow itself twice, a new fragment output, `POSITIONAL_SHADOW_OFFSET`, moves
the omni and spot shadow lookups toward each light by that many metres (as
`DIRECTIONAL_SHADOW_OFFSET`); the hair sets it to the largest of its local maps' distances past
the first hair. Lights without a map lose the hair's self-shadow through it (their lookups move
too), the reason the strongest lights take the maps. The raster's second (collapsed) strip now
skips the map lookups, which halves their per-vertex cost.

Measured (bench `--hair=wavy_lamp`, an omni light up and to the side, sun off, sky dimmed; mean
brightness over the five regions against a 16 spp path traced frame): error 321 with the shadow
maps alone (`wavy_lamp_nolocal`, the hair washed out pale), 105 with the lamp's map (the warm,
darker mass the path tracer shows). The sun scene is unchanged (error 42.9 before and after).
`wavy_spotlamp` renders the spot light's map. Cost on the cloud's software Vulkan, 60 frames: 184 s
without the lamp's map, 197 s with it (+7%); the GPU cost is on the PC queue.

## Stage 2l: cheaper deep shadows

The maps' splat passes (MODE_DOM_FRONT and MODE_DOM_ACCUM) cost most of the maps: every strand
segment sampled twice per cell it crosses, each sample splatted bilinearly into 4 cells with an
atomic each. Unreal rasterizes each strand into its deep shadow map as a line (one texel per
step); the hair shader already filters across 4 cells when it reads. So each segment is now
sampled once per cell it crosses, each sample into its nearest cell: an eighth of the atomics.
Measured on the cloud with the map passes run 20 times a frame to isolate them: 5.6 s per 20
frames before, 1.8 s after (-68%). Picture: sun scene mean difference 0.04 levels (error against
the path tracer 42.9 -> 41.4), lamp scene 0.11 levels (104.8 -> 109.4, about one level a region).

## Stage 2m: strand-strand collision

The hair volume (Petrovic et al. 2005, stage 2f) keeps the hair's density but its cells are about
2 cm, so single guide strands still pass through each other. Huang et al. 2023 handle hair-hair
contact on a 1 cm Eulerian grid with Drucker-Prager friction, which still cannot stop two strands
crossing inside a cell; the established real time answer is position based contact between strand
points (Müller et al. 2007) found through a spatial hash (Teschner et al. 2003), with each point's
corrections averaged (Jacobi, Macklin et al. 2014) so the result does not depend on the order.

Built on the guides only (the followers take their places from them), once a frame after the
substeps: MODE_COLL_CLEAR empties a hash of buckets (the next power of two at least twice the guide
points, 8 points a bucket), MODE_COLL_INSERT puts each guide point into its cell's bucket,
MODE_COLL_SOLVE looks through the 27 neighbouring cells for points of other strands closer than
`strand_collision_radius` (default 2 mm, a lock's thickness) and averages the push apart, less
`strand_collision_friction` of the sliding between them, and MODE_COLL_APPLY moves the points. The
two root points stay pinned. On the wavy bench head shake the hair is a little fuller where it
falls over itself (frame 75 against no collision: mean 0.25 levels, 99th percentile 6.3); with an
8 mm radius 0.45 / 12. Cloud time with and without is within its noise (four small passes over
the guide points).

## Stage 2n: swept spheres on GPUs that have them (plan)

Linear swept spheres (LSS, `VK_NV_ray_tracing_linear_swept_spheres`, NVIDIA RTX Hair; shipped in
Indiana Jones and The Witcher 3 remaster, 50-series only): the ray tracing hardware intersects a
round tube between two points with a radius at each end, so a strand segment is one primitive with
one point and one radius per strand point, against our four triangles over eight vertices. NVIDIA
measures about 2x faster tracing and 5x less memory than its own crossed-strip geometry (DOTS), and
the hit is on the real round fibre, so the fibre offset h of the Chiang model is exact instead of
read across a flat strip.

The path tracer already knows which surfaces are strands (`render_mode hair_strands`, HairMesh
layout: four vertices per point, two strips, four triangles per segment). On a device with the
extension, such a surface whose index list has that pattern is built as LSS instead of triangles:

- Driver: the extension and its `linearSweptSpheres` feature are requested; the BLAS takes a new
  geometry type (`VkAccelerationStructureGeometryLinearSweptSpheresDataNV` chained on the geometry,
  positions and radii from one vec4 buffer, successive indexing, chained end caps); ray tracing
  pipelines get `VK_PIPELINE_CREATE_2_RAY_TRACING_ALLOW_SPHERES_AND_LINEAR_SWEPT_SPHERES_BIT_NV`.
- Every frame, after the vertex capture, a small pass writes each point's centre (between the two
  sides of its first strip) and radius (half the strip's width); the segment list is built once.
- Shaders get `RT_LSS` (and `GL_NV_linear_swept_spheres`) only on such devices. A swept sphere hit
  is mapped to the first strip's triangle at the same place along the segment, with barycentrics on
  the strip's centre line, so every attribute (UV, colour, previous position for motion vectors)
  comes from the same captured vertices as today; the hair shading then takes the exact h from the
  hit and the round fibre's normal.
- Ray queries (shadows, transmitted shadows) treat a swept sphere candidate as an opaque hit
  (the strands are `rt_force_opaque`).

Everywhere else the shaders and the BLAS are built exactly as before, which is all the cloud and a
40-series card can check; the LSS path needs a 50-series GPU to test.

Built (#258). The setting is off by default until the swept sphere path has run on a 50-series GPU.

## Stage 2o: wet hair from the rain

What changes when hair gets wet, from the literature:

- Ward, Galoppo and Lin, "Modeling Hair Influenced by Water and Styling Products" (CASA 2004): wet hair
  is darker and shinier, heavier, softer and gathers into clumps. A thin water film smooths the
  cuticle scales into a near mirror surface; light kept inside the wet mass is absorbed more.
- Gupta and Magnenat-Thalmann, "Interactive Rendering of Optical Effects in Wet Hair" (VRST 2007):
  hair takes up about 45% of its dry weight in water; the fibre roughness falls as
  alpha (1 - c w); bending stiffness x (1 - 0.45 w); child strands are pulled onto their guides
  as w rises.
- Lekner and Dorf, "Why some things are darker when wet" (Applied Optics 1988): water between
  the scatterers nearly matches their index (1.33 against keratin's 1.55, relative 1.165, so a
  fibre's reflection at normal incidence drops from 4.6% to 0.6%), light goes deeper and is
  absorbed over more fibres.
- Bico, Roman, Moulin and Boudaoud, "Adhesion: Elastocapillary coalescence in wet hair" (Nature 2004):
  water pulls neighbouring fibres together where their free length beats their bending stiffness,
  so clumps close from a little past the root out to the tips.
- None of them gives a drying rate.

Built on PhysXHair3D (`wetness`, `weather_wetting`, `water_capacity`, `drying_time`,
`wet_clumping`), off when nothing wets the hair:

- Wetting: rain from the WeatherMap3D (mm/h) less what the canopy catches (free throughfall,
  Gash 1979: the share of sky the canopy leaves open), none under a roof (a ray up from the top of
  the hair every 0.5 s), fills `water_capacity` (1 mm: about 27 g of water, 45% of a head of hair,
  over a 0.03 m2 crown). Drying is an even rate, soaked to dry in `drying_time` (1 h by default, a
  guess at air drying long hair; no measured rate found).
- Look (raster and path tracer, the same parameters): the longitudinal roughness halves when soaked
  and the fibre absorption rises by half (the darkening, standing in for index matching; tuned, not
  measured). The raster mass colour follows the absorption.
- Motion: mass x (1 + 0.45 w), so the air's drag moves the strands less; global and local shape
  stiffness x (1 - 0.45 w), so the hair hangs flatter; the volume's push apart x (1 - w);
  followers' groomed offsets from their guides shrink by `wet_clumping` x w, ramping in over the
  first 30% of the strand.
- The fibre index in the path tracer stays 1.55: a wet index would need a new HAIR output through
  every renderer, for a highlight change the roughness already gives.

## Stage 2p: hair cards for crowds

Far away a head of strands costs the same simulation, sort and deep shadow work as up close, and
the path tracer still refits every strand. Games draw distant (and most) hair as cards: textured
strips laid along clumps of strands. How cards are made from a strand groom:

- Unreal's groom cards (Groom asset Cards, Hair Card Generator, Dataflow): clumps of strands each
  become a few cards; per card textures of coverage, depth, tangent, root UV, along-the-strand
  coordinate and a seed; "Guide-Based" cards are skinned to the nearest simulated guide; the
  groom's LOD switches strands to cards by screen size.
- K. Wu et al., DiffHairCard (2025, arXiv 2505.18805): k-means on strands with Wang et al.'s 2009
  shape distance; the card follows the cluster's mean strand with rotation-minimising (Bishop)
  frames; its half width at each sample is the largest offset of the cluster's strands along the
  card's binormal; the root orientation is the one (of a set of candidates) with the least
  out-of-plane error; the strands are projected into card space as 2D curves (not rasterised
  from a render) for coverage, tangent, depth and occlusion; optional crossed second card.
  Their differentiable-rendering refinement takes ~46 min a groom, too slow at load.
- Tojo, Hu, Umetani, Li, Strands2Cards (SIGGRAPH Asia 2025): wisps clustered, each skinned to a
  normalised pose in UV space for its texture, textures shared between similar wisps, strips fitted
  by differentiable rendering.

Built (`cards_enabled`, off by default; `card_count`, `card_distance`), DiffHairCard's fitting
without the optimisation pass, baked once when the hair is built:

- k-means (k-means++ seeds) of the strands resampled to 8 points by length, Wang's shape distance;
  each card is the cluster's mean strand at the drawn point count (up to 16), with Bishop frames
  and the angle about it with the least spread of the strands out of its plane (DiffHairCard
  searches candidates; the least-squares answer is the principal axis of the offsets, in closed
  form); half width from the strands' offsets along the axis (a 95th percentile, so one flyaway
  does not widen it). Baked once per groom and settings and shared by every node using them.
- Two crossed strips a card, each with its own projection baked into a shared atlas tile:
  coverage (each strand's width over the texel, summed as 1 - prod(1 - c)), the strands' tilt in
  the card plane (the raster highlight follows the real strands, not the card) and a per-strand
  seed. Each strip counts by how squarely it faces the view, the two weights summing to one, as
  optical depth (opacity 1 - (1 - c)^w), so crossed cards neither double nor thin the hair.
- The card's mean strand is simulated as one more follower strand (its three nearest guides), so
  cards move with the same guides, wind, collisions and wet clumping as the strands. In card mode
  only the guides and the card strands run: the other followers and the draw-order sort are
  skipped.
- Self-shadowing: the deep opacity maps are made from the cards' strands, each splatted as wide as
  its clump with the clump's coverage (a strand heaped into one cell lets light through beside it
  and left the cards too bright), and read per card point as the strands read them.
- The cards take the strands' raster hair shading (the strand direction from the card, tilted by
  the baked tilt). Opacity is blended as the strands' is; the hair is one colour, so the unsorted
  cards' order barely shows. Alpha hash (Unreal's masked cards) was tried first and is noise
  without TAA. Shadow maps keep a share of texels (stochastic transparency).
- Raster only. Under the path tracer the hair stays strands at every distance: traced as cards
  (opaque at random by coverage) the hair came out near black and lost its strands, which the
  path tracer must not do. Crowds under the path tracer keep the strands' cost.

### Checked: cards against strands at the switch distance

Compared at 8, 15 and 25 m (`--hair=farN_cards` against `farN`), straight hair shaken and wavy hair
in wind. The cards read lighter, bluish and see-through, the head showing through them, at every
distance. Three causes, three fixes:

- Lighting: the cards took Godot's ambient and reflected light by their own face, so cards tipped
  up caught the sky. They now light with the normal facing the viewer about the strands, as the
  strands' ribbons do (and as Unreal's hair lights its cards, Karis 2016). The blue cast is gone.
- Fanning: the cards keep the clump's width from the groom, but a draped clump fans out with its
  guides (its strands sit between the same guides), so the strands spread over the head while
  the cards stayed narrow ribbons with gaps between. Each card point now takes how far its guides
  have moved apart since the groom (the solver writes it with the card's strand) and the card
  widens by that much, thinning by the same factor (optical depth over the fan), so the strands'
  total width is kept. The gaps close.
- Points: the cards took the drawn point count, which simplify_tolerance cuts to the two ends of
  a straight strand; a card through only those cuts through the head as the strand drapes. Cards
  now take up to 16 groomed points (the solver's slots grow to hold them; the strands' mesh keeps
  its own points).

Tried and not kept: more cards (512, 1024), full width instead of the 95th percentile, cards faced
out from the groom's centre, and a coverage gain of 2 to 4 all left the gaps; the gaps were the
fanning. Left then: the cards still read lighter than the strands, put down to weaker
self-shadowing.

Measured again, one light at a time (bench `--hair=far8_cards` against `far8`, the hair's mean
luminance; and close up): with the sun off the cards were 2.5 times as bright as the strands, with
the sky's light off only 1.5 times. Three causes, none of them the deep opacity maps:

- Sky reflection: the cards faced their normal toward the viewer, but the strands' ribbon frame
  (across = strand x eye, normal = across x strand) faces away from it, and Godot's horizon term
  then leaves out the reflected sky on the strands. The cards took a full sky reflection (a grey
  sheen; setting SPECULAR to 0 took 20% off the cards and 1% off the strands). The cards now build
  the strands' own frame about their strand direction.
- Scalp through the cards at the crown: a card is a slab of strands centred on its simulated strand,
  which the collision keeps only just off the body, so the slab's inner half and a flat strip's
  edges (the sagitta over the round scalp) sank into the head, and the scalp showed between the
  cards. The card strand now keeps half the clump's thickness more off the body (spheres and the
  distance field), and near the scalp (a sphere fitted to the roots, least squares) each strip is
  raised until its slab clears it.
- Deep opacity lookups at the strip's edges: the edges reach sideways out of the hair the map was
  built from, in front of it toward the light, and read as lit. The cards now read the maps on
  their centre line.

Result: close up the cards are within 7% of the strands (mean 47.1 against 44.1), at 8 m within 38%
(28.8 against 20.9; before, 40.7: 95% lighter). What is left at 8 m is mostly the body showing
between the hanging cards at the shoulders, where the strands cover it (fixed below). Also found, in the
renderer's code (not yet measured): Godot leaves alpha-blended materials out of its shadow
passes, so the strands' and cards' shadow-pass code only runs for the path tracer's shadow rays,
and the deep opacity maps carry the hair's self-shadowing in raster. Cards stay off by default.

### Fixed: cards see-through over the shoulders and head

Turning the cards' opacity to 1 wherever the atlas holds any hair showed no gaps: the body showed
through low opacity, not between cards. Four causes:

- Draw order: the strands are sorted far to near every frame (bitonic sort on the GPU) because
  they are blended, but the cards kept a fixed order (card c in slot c, sorted once). A card
  behind drew over one in front, and lit hair from the back of the head showed through the dark
  front layer everywhere but in front of the head (where the head hides it): the head's outline
  showed as a dark disc. The cards' strands are now sorted every frame too (only theirs, a few
  hundred), and the card in each slot is named in the previous positions' w (-2 - card), so the
  card mesh reads its card's axes, widths and tiles from a small texture (card_data).
- Mipmaps: the atlas held coverage, and its mipmaps averaged it. A pixel spanning several texels
  sees all their strands, each by its share of the pixel, so it lets through exp(-mean depth); the
  mean of the texels' transmittances is more (exp is convex), so the cards grew see-through with
  distance. The atlas now holds the optical depth (16 bits: R high, B low byte; filtering is linear
  in each) and makes its own mipmaps of it.
- Sub-pixel cards: a card under a pixel wide falls between pixel centres. As the strands
  (TressFX), it is now drawn at least 0.71 px a side (capped at 1 cm, 2 mm in shadow maps) and
  its depth thinned by as much.
- Oblique strips: a strip seen at an angle packs its strands into less of the screen, so their
  depth per pixel grows by sin a / |f| (a the view's angle to the strands, f the strip's facing).
  The strips' weights (f^2 / (f^2 + o^2)) left this out, and an oblique card lost up to a third of
  its opacity.

Result (bench mean luminance): close up 44.8 against the strands' 44.1 (47.1 before), at 8 m 23.6
against 21.0 (28.8 before), at 15 m 24.8 against 22.9. The sort adds about 36 small dispatches a
frame for 256 cards (the strands' own sort runs over all 30,000).

The rest at 8 m, and a faint outline of the head through the crown, was not opacity: drawn as
black hair, cards and strands let through the same light (52.1 against 52.3). With the sun alone
and no deep shadows the cards read 25.3 against 20.7, with no shadow maps 44.0 against 42.8, and
with the head casting no shadow 37.2 against 36.5: the head's shadow, on the hair hanging beside
it. Both hang in the same place (a map of each fragment's distance from the head's shadow volume
matches), and drawn opaque, the front layers of both lie in the shadow alike. The difference is
the blend: a card runs the whole length of the hair, and the cards are sorted whole by their
middle, so a lit card from beside the head still drew over the shadowed front of another.

Fix, the two-pass hair of Scheuermann (GDC 2004): the cards' dense cores (80% or more) write depth
in the pre-pass (depth_prepass_alpha), then all of the cards blend far to near over them. Godot's
pre-pass keeps only fragments of 99% or more, so a spatial shader can now set its own threshold
(OPAQUE_PREPASS_THRESHOLD, fragment output; the shadow passes keep theirs). The pre-pass would let
the cards cast into the shadow maps, so they cast none, as the strands. Result: close up 43.8
against 44.1, at 8 m 22.1 against 21.0, at 15 m 23.9 against 22.9, and no outline. Wavy hair in
wind (whose cards were 22% lighter, 52.4 against 43.0) now reads 13% darker (37.6), with a few
dark blotches where the frizz's cores overlap; cards stay off by default.

### Fixed: dots, stepped edges and stripes on cards seen enlarged

Seen at 1080p from 8 m and enlarged, the cards showed rows of bright dots, hard stepped edges where
the strands fade out, and stripes with the skin showing low between them. Causes and fixes:

- Dots: the pre-pass took a fragment by its own texel's opacity, so single bright texels inside a
  strip wrote depth and the lit hair behind showed in specks. A strip now joins the pre-pass by its
  row: the atlas row's mean depth at the mip the strip is drawn with (its 32 texels across in one
  read), turned to coverage over the clump's own width; 70% or more, and not within half a pixel
  of the strip's edge.
- Stepped edges: a strip's edge cut its texels off at once. Strips over 4 px wide now fade over
  their last pixel (fwidth across the strip), as an antialiased line; under 2 px they are left.
- Stripes: 256 cards for 30,000 strands drew strips 6 to 8 px wide at 8 m on a 1080p screen, too
  few to hide that each is one strip. 1024 cards (now the default; 3% of the strands) close the
  gaps; the bake's clustering runs on the worker threads (1.3 s for 1024 cards on 4 cores).
- Deep shadows: a card's strand sits in the middle of its clump, so the maps saw the clump start
  there and its own half in front of it was missing; the cards over the crown read lit where the
  strands are shaded. A card now reads the maps half its width further from the light, as its
  clump's strands are on average.

Result (bench mean luminance, against the strands): close up 42.5 against 44.1, at 8 m 21.2 against
20.7, at 15 m 22.6 against 22.9. Still seen enlarged: a faint line where the skull's shadow on the
hanging hair begins.

### Fixed: black specks on strands with deep shadows

Rare black 2x2 pixel blocks on strands, only with deep shadows on. Turned off one step at a time:
not the shadow-map offset into the hair (DIRECTIONAL_SHADOW_OFFSET), not the multiple-scattering
term; gone when light() does not multiply by the map's transmittance, and gone as well with that
transmittance clamped to 0..1 (min alone and max alone each clear it, so the value reaching light()
was not a number). The per-vertex values check finite and in range, so the bad value appears
between vertex and light(); not pinned further on llvmpipe. light() now clamps it, which changes
nothing for any valid value. Bench `--hair=far8`: 12 to 22 black pixels on the hair before, 0
after in every run (far8, near, wind).


### Cards by screen size, not distance

Cards stand in for clumps of strands; large on screen each shows as its own strip with its tip
(seen in the docs pair at 8 m enlarged 4x, and in any zoomed-in shot past card_distance). How
others pick: Unreal's groom LODs switch by screen size (the bounds' projected size over the
screen's height), as its static mesh LODs; TressFX and Frostbite thin strands by distance, but
for the hair's own LOD, not a switch to cards. Paulo picked screen size (12 Nov).

`card_screen_size` (default 0.07): the hair's bounding sphere's diameter over the view's height,
from the camera's projection (so the field of view and an orthographic camera count, and the
resolution does not); cards below it, strands back 5% above it. 0.07 is about 15 m with a 75
degree field of view for the bench's long hair (bench: 8 m 0.129 strands, 15 m 0.069 and 20 m
0.052 cards), so a default camera switches where it did. `card_distance` stays for
`card_screen_size` 0; `get_screen_size()` reports the current value.

### The step at the switch: clump self-shadow and a cross-fade

On the bench's backlit head, card interiors read warmer and lighter than the strands at the
switch (15 m, inside the hair away from its edges, 0..255 after tone mapping: strands R 18.6,
G 10.0, B 4.2; cards 21.9, 12.0, 4.3, 15% brighter), a visible step in one frame. Checked, in
order:

- Colour space: the atlas holds optical depth as data (RGBA8, no source_color hint) and is read
  linear, as it should be. Not the cause.
- Sun and sky apart (bench `BNOSUN`, `BNOAMB`, linear tone mapping, same pixels for both): under
  sky light alone the cards match within 4% (blue 20% low); under the sun alone they take about
  2.3x the strands' light, all of it through the deep opacity maps, in lit patches on the far
  side of the head from the light.
- Not the deep map's content (cards reading the strands' own map: same patches), not where the
  cards read it (on the card as drawn, lifted off the scalp: same), not the splat's footprint
  (a box sized to the clump, 3x wider: same), not the head's shadow (opaque test off: same).
- Cards drawn solid (alpha 1) match the strands drawn solid within 5%. The patches are sunlit
  hair behind showing through the front cards: each card blends one clump over what lies behind
  it, where the strands blend many at different depths. A lower pre-pass threshold (0.25 or
  0.35) hides it but streaks the hair and darkens it 10 to 20% at 8 m: rejected.

Two parts, both kept:

- Clump self-shadow: a card is lit as its clump's centre strand, while the clump's own strands
  shade each other. Its mean transmittance through its own depth, (1 - e^-k) / k with
  k = absorb x dom_density x the row's optical depth from the atlas, scales the light (strands: 1).
  15 m interior 21.1, 11.5, 4.1 (was 21.9, 12.0, 4.3).
- Cross-fade (`card_transition`, 0.5 s), as LOD transitions are (Unreal's groom LODs, Godot's
  visibility ranges). The cards fade in over the strands, then the strands fade out beneath them
  (the hair never thins midway: a straight alpha cross-fade of two blended layers would); the
  strands stay simulated, and the deep maps and the shadow casters stay the strands', until the
  cards are drawn alone. Cards draw over the strands while both are drawn (render priority 1).
  Dithered fades (complementary screen-door masks) need TAA to resolve; this needs nothing.
  Bench at 15 m, whole hair, along the fade: 28.9 (strands), 28.5, 27.5 (both full), 27.9, 28.7
  (cards), so the step becomes a 0.5 s glide with a 4% dip. The path tracer switches at once (it
  always keeps the strands).

### Fixed: a line where the skull's shadow starts on hanging cards

Seen from 8 m at 1080p and enlarged, the cards showed a faint outline: a dark disc over the crown,
a lighter band and V-shaped lines below it. The usual suspects were ruled out one at a time:
- not the raster shadow of the head (DIRECTIONAL_SHADOW_OFFSET off: unchanged);
- not the collision spheres' opaque depth in the deep opacity map (its test off: unchanged);
- not the cards' points lying cm apart (the maps read per fragment: unchanged);
- not how a card is splatted into the map. Unreal voxelizes the cards' own geometry for their
  self-shadowing, and both a round bundle (a disc of cells, each with its chord in depth) and a
  twice-wider square left it as it was.
With the cards' pre-pass off, the outline grew into the head's whole shape. So it was what lies
behind the front cards showing through them: the hair on the far side of the head where the
front cards turned see-through, and the lit hair hanging below it elsewhere. The strands' front
layer, many thin fibres evenly spread, hides it.

Fix: front cards join the pre-pass (Scheuermann's opaque first pass) from a row coverage of 50%,
not 70%. The half-clump-deeper read of the maps added in the last fix only offset the darker,
fuller front layer, and goes. Result against the strands: 8 m 20.7 against 20.7, 15 m 23.0
against 22.9, close up 41.8 against 44.1; the outline is gone. A dithered threshold (30% to 70%
by pixel noise) softened the edge further, but stippled the hair without TAA; not used.
Still seen enlarged 4x: a few small lit flecks where the crown cards' tips end.

### Fixed: the strands cast no shadow in raster

The strands' material blends (ALPHA), and Godot leaves blended materials out of the shadow maps
(casts_shadows), so the stochastic shadow-pass discard in the strand shader never ran: no shadow of
the hair on the face, neck, shoulders or ground, only the deep opacity maps' self-shadow. Unreal and
TressFX draw the strands into the shadow maps. Fix: a copy of the strands, drawn only into the
shadow maps (SHADOWS_ONLY), with the same shader compiled without ALPHA (HAIR_SHADOW_COPY), its
uniforms copied from the strands' each frame. `cast_hair_shadows` (on by default) turns it off. It
is hidden while cards are drawn, with a user's own render_material, and under the path tracer (whose
rays meet the strands). The hair's own look does not change (its lookups already skip its layers
with deep shadows on): bench `--hair=near` hair 28.5 against 28.4 before; the neck under it 37.8
against 38.3; the ground beside 53.4 against 63.4. Cost: one more depth-only draw of the strands per
shadow cascade (the LOD share applies), not measured on the cloud (no GPU).

## Stage 2s: grey hairs and sun-bleached lengths

Real heads are not one colour. How others do it: Unreal's groom carries a per-strand seed and root
and tip colours for the material to vary; Frostbite and the Pixar/Weta hair shaders vary melanin per
strand (Chiang et al. 2016's melanin parametrisation, which the strands already use). The causes:

- Grey hair (canities): follicles stop making melanin, and the strand grows with only the keratin's
  own faint yellow absorption. Grey heads are a mix, strand by strand, so grey reads as salt and
  pepper, not as a lighter colour.
- Sun bleaching: UV and visible light break eumelanin down faster than pheomelanin (Nogueira and
  Joekes 2004, J. Photochem. Photobiol. B 74), so hair lightens and warms. The lengths that have
  grown out longest, toward the tips, have had the most sun.

Ours: `grey_ratio` (share of strands with no melanin; each strand picks by its own seed) and
`sun_bleaching` (0..1: from a fifth of the way down to the tips, eumelanin falls by up to 80% and
pheomelanin by 30%). The fibre's absorption and its mass colour (d'Eon et al. 2011) are computed
per fragment, so the path tracer's hair BSDF gets the same fibre. Cards mix the grey share into each
clump's colour. Both 0 by default; the strands' look is then unchanged (bench `--hair=near` the
same). Bench tokens `grey` (0.17) and `bleach` (0.8).

## Stage 2t: snow and wetness on cards

The snow's clumps (stage 2r) are drawn on the strands only, so hair that switched to cards lost
its snow. The cards now take it in their own fragment: the same snow deep opacity map gives each
card point the hair above it toward where the snow comes from, and the top layer holds snow as on
the strands (snow_cover x exp(-2 x hair above)). A clump is 2.5 mm across, far under a pixel at
card distances, so each atlas texel is snow or fibre by its own hash, at the clumps' share of the
top layer (one a strand where snow holds, about 3 strands a cm^2, about 15%). Snow texels are lit
as snow (Lambert, albedo 0.85, facing where the snow comes from), not as fibre. Bench
`--hair=far15_cards_snow` against `far15_snow`: specks of the same density, on the windward side.

Wetness already reaches the cards: `_set_look` gives them the darker, glossier fibres and
`card_clump` the wet clumping (bench `far15_cards_wet` against `far15_wet` alike).

## Stage 2q: hair resting on cloth

Long hair lies on a collar, a hood or a coat's shoulders, and the cloth there moves. The collision
body (stage 2h) is a skinned proxy of the body; a simulated garment is not in it, so hair sank into
the cloth down to the body under it. How others do it:

- AMD TressFX 4.1: hair collides with a signed distance field built on the GPU each frame from a
  skinned collision mesh's triangles (seeded, then jump flooded); that is what the collision body
  already is.
- Unreal's groom: hair collides with the physics asset's capsules (Niagara), not with Chaos cloth;
  hair on cloth is faked with the body's capsules swollen.
- Bridson, Fedkiw, Anderson, Robust Treatment of Collisions, Contact and Friction for Cloth (2002):
  a cloth is a sheet with a thickness, kept apart from what touches it by its distance less that
  thickness.

Built (`collision_cloth` names a PhysXSkinnedCloth3D, `cloth_thickness`): TressFX's distance field
fed the cloth's simulated triangles as well as the body's. The node gives the solver the cloth's
triangles once (its render copy's indices mapped to particles); each frame a pass reads their
corners straight from the cloth's position texture on the GPU (no readback), into the triangle
buffer after the body's, and the field is seeded and flooded over both. Cloth triangles are marked
and their distance has its thickness taken off. The distance is signed by the cloth's face, as the
body's is (its outside is where the mesh normals face), not unsigned as a free sheet's: tried
unsigned first, hair that the groom's rest pose already put under the capelet stayed under it
(the push only ever moved it further from the sheet, on the side it was). Signed, hair under the
cloth near its surface goes back over it, which is where hair lies on clothes. The cloth's triangles also shadow the hair in the
deep opacity maps, as the body's do. One frame of lag at most (the cloth's step order), under a
centimetre at walking speed. Cost: one pass over the cloth's triangles plus their share of the
seeding (the field's flood is the same size); measured below.

Bench: `--hair=cloth` puts a capelet 4 cm off the shoulders, its hem free to move 3 cm;
`--hair=nocloth` is the same without the collision.

## Stage 2r: snow settling on hair

Snow on a head of hair lies on the top layer only, as small white clumps of crystals caught
between strands, thicker on the side the wind drives it at; above freezing, or warmed by the
head, it melts into the hair as water. Before this, the hair's weather wetting (stage 2o) took the
weather's whole precipitation as rain, so a snowfall soaked the hair. How others do it:

- Hedstrom and Pomeroy (1998), snow interception by a canopy: the catch is the snowfall times how
  much room is left, `dL = P (1 - L / L_max)`; the load fills fast at first, then slows.
- Hock (2003), degree-day melt: about 0.2 to 0.6 mm of water an hour per degree above freezing for
  snow; the low end for snow lying in the open on a cold surface.
- Jennings et al. (2018), rain/snow split from air temperature and humidity: the weather map
  already uses it for its own surfaces (`WeatherMap3D.rain_fraction`).
- Games (Red Dead Redemption 2, The Last of Us Part II): snow on characters is a texture mask
  painted from above; it does not follow the hair's layers or move with the strands.

Built (`snow`, `snow_capacity`): the precipitation splits into rain and snow; rain wets as before,
snow fills a load by Hedstrom and Pomeroy, melts by a degree-day rate (0.2 mm/h/°C) plus 0.05 mm/h
from the head's warmth, and the melt adds to the wetness. Where it lies: one more deep opacity map
(stage 2j) seen from where the snow comes from, the fall (1 m/s, Locatelli and Hobbs 1974's
aggregates) against the wind, so the map gives each strand point the hair above it, in the snow's
direction. Snow is drawn as its own mesh: six small blobs per strand (octahedra, smooth shaded,
irregularly scaled), each at a random point along its strand, keyed by the strand's root so a
strand keeps its clumps when the blend sort moves it between slots. A blob shows with a weight
`snow · exp(-2 · hair above)` against its own random number, so only the top layer holds snow, and
sits on the strand's side the snow came from; clumps are 1.25 to 3.75 mm across at full load
(white, albedo 0.85, matte). The others shrink to nothing. Tried first: widening the strand itself
where it held snow; the width ran along the whole segment between two strand points, so snow
showed as white streaks a couple of centimetres long, not clumps. The blobs are opaque geometry,
so the path tracer traces the same clumps. The map costs one more slot only while snow lies, and
needs hair_shading's deep opacity maps. Not on the cards yet (hidden in card mode).

Bench: `--hair=snow` holds snow at 1.

## Checked: lighter path traced strands

The path tracer sees each strand as two crossed strips, four triangles a segment (a 30k-strand,
24-point groom is 2.8 M triangles, refit every frame). Checked before building anything lighter:

- NVIDIA's disjoint orthogonal triangle strips (DOTS, RTXCR sample, `CurveTessellation.cpp`) are
  also two orthogonal quads a segment, four triangles: the same count as ours, so no saving.
- Linear swept spheres (LSS, `VK_NV_linear_swept_spheres`): one vertex a segment, NVIDIA measures
  about 2x faster and 5x less memory than DOTS, but only 50-series GPUs have it; it cannot be
  tested on the cloud's software Vulkan or a 40-series card.
- Fewer segments where a strand runs straight (Douglas-Peucker on the groomed strand, as Unreal's
  groom LOD vertex decimation): with a tolerance of 0.2 mm (below a root width) the straight bench
  groom keeps 14 of 20 points on average, 17 for the 95th percentile and 18 at most, so the fixed
  slots shrink by about 10%; the wavy groom keeps all 24 (waves and frizz need every point).

None was built: no option gives a large saving without losing detail on a 40-series GPU.

Built afterwards at Paulo's pick (`simplify_tolerance`, default 0.5 of the root width): each
strand is drawn through its Douglas-Peucker points only, chosen once on the groomed strand; the
solver's output pass maps a slot's k-th texel to the strand's k-th drawn point (a per-strand list
in a new buffer), so every point still simulates, collides and casts into the deep shadows. The
render mesh's slots are as long as the strand that keeps the most points (the strands are sorted
into the slots each frame for blending), so the saving follows the worst strand, not the mean:
the 20-point straight bench groom draws at most 19 (5% fewer triangles), a 64-point straight
groom at most 37 (42% fewer); wavy and frizzy grooms keep every point. Raster and path traced
frames at 100% crop are the same with and without (raster mean difference 0.19 levels, the path
traced difference is its noise). Capping the slots at the 95th percentile would save 16% on the
bench groom but moves 2.6% of strands by up to 0.28 mm, so it was not done.

## Round 4 candidates (researched 12 Nov)

What the hair does now against the published state of the art, and what each would change.

- **Thick strands instead of cards** (Huang et al., Real-time Level-of-Detail Strand-based Hair
  Rendering, EGSR 2025). Clusters of strands are replaced, past a width of about 2 px, by one
  elliptical "thick hair" each, shaded with an aggregated elliptical BCSDF fitted to the cluster,
  so the far hair keeps the strands' look and their dynamics (the thick hairs follow the guides).
  Reported up to 13x faster far away (0.4 ms against 5.3 ms, RTX 3090), the same up close.
  Against our cards: no baked atlas, no switch to hide (the clusters thicken continuously), no
  sorting of long strips, the same deep opacity maps. Their prototype uses tessellation and
  geometry shaders; ours would draw the thick hairs as the strands' camera-facing ribbons, in the
  same pass. Cost: precomputing the aggregated BCSDF (minutes in their prototype; per hair colour).
  Cloud: all of it except GPU timings.
- **Dual scattering in raster** (Zinke et al. 2008; Unreal's hair uses it with its voxel
  transmittance; Frostbite's strand hair the same family). Our raster multiple scattering is a
  wrapped-light term tinted by depth, tuned to the bench; dual scattering derives the forward
  scattered light through the hair from the fibre's own attenuation and spread, so blonde and
  grey hair, which scatter most, match the path tracer without tuning. Uses the deep opacity maps
  we already build (counts of strands in front). Cloud: all of it.
- **Software rasterized strands** (Lipp et al., Deferred Software Rasterization for Efficient
  Real-time Hair Rendering, 2026). Compute shaders draw strands as one-pixel lines into a deferred
  64-bit buffer (atomic min), then filter: 4.4x faster than mesh-shader strands close up, 11x far
  with LOD (RTX 5080, 127k strands). Needs 64-bit atomics (Vulkan 1.2 or an extension); opaque
  deferred strands, so our blended look and the shadow pass would change. Large; GPU timings.
- **ADMM hair dynamics** (Daviet, Interactive Hair Simulation on the GPU using ADMM, SIGGRAPH
  2023). Discrete elastic rods with Coulomb friction, solved local-global on the GPU: real
  bending and twisting stiffness and hair-hair friction, where ours is TressFX shape matching
  with Jacobi collisions on guides. Large.
- Not taken: hair meshes (Bhokare and Yuksel, SIGGRAPH 2024; strands generated in mesh shaders
  from a coarse mesh, 100 heads in 2 ms) are patented, and need mesh shaders.

Recommendation: thick strands first. They remove the cards' known limits (strips show up close,
the step at the switch, the back hair through the front cards) and cost the least far away.

## Stage 3: thick strands instead of cards (Paulo picked 12 Nov)

Huang et al. (EGSR 2025), read in full. What it does:

- Clusters: k-means over whole strands (sum of squared control point distances), a hierarchy of
  5 to 6 levels, each level's cross-section about 4x the area of the finer one's. A cluster's
  "thick hair" runs along the mean of its strands' points; per point, PCA of the strands' points
  gives the cross-section's ellipse (the axis nearest the tangent dropped), radii r_A, r_B, and
  four corner strands at the ellipse's ends. At run time the centre and corners are skinned from
  the simulated guides with the strands' own weights, so the thick hair moves as its strands.
- Drawn as camera-facing strips, picked per segment: a segment takes the coarsest level whose
  projected width is at most 2 px (Eq. 16, from last frame's widths, one level a frame). No
  blending between levels: the shading is built to look the same at every level, which is what
  keeps it from popping (frame-to-frame PSNR above cards in their Fig. 9).
- Shading: the single-fibre lobes widened and dimmed by how many fibres a ray crosses inside the
  cluster, n = rho l sqrt(n_total / (pi r_A r_B)) with rho = n_total r^2 / (r_A r_B): A_p =
  a_F^(n-1) a_p, longitudinal and azimuthal variances grown by (n-1) sigma_F^2 (dual scattering's
  forward spread, Zinke 2008), a back-scatter lobe, and a shadowing-masking term S (fibres in the
  cluster hiding each other: without it far hair reads too bright, their Fig. 12, as our cards
  did). Shadows: the deep opacity maps, as ours.
- Results: far (0.3% of the screen) 0.4 ms against 5.3 ms, near the same as full strands.
  Limits: uniform fibres assumed (dual scattering's), afro hair, glints under 2 px, overlapping
  thick hairs not sorted, no environment light in their prototype.

How it maps onto ours:

- Clusters: the card bake already clusters the groom into `card_count` clumps (1024) and the
  solver already simulates one strand per clump (the clump's centre, fanned with its guides).
  Level 1 is that; coarser levels merge clumps 4 to 1 (256, 64, 16), each with its own simulated
  centre strand and per point radii. No atlas: a thick hair's coverage is analytic, as a strand's
  (TressFX): its strands' total width over its drawn width, 1 - exp(-depth).
- Drawn by the strand pass itself, in the same slots and the same sort, not a second mesh: each
  segment picks its level by its projected width (2 px), so the switch is per segment and gradual
  across the head instead of the whole hair at once. Strands left out by a coarser level collapse
  as the distance LOD's dropped strands do today.
- Shading: our raster light() (Marschner R, TT, TRT plus the scattering term) with the paper's
  per-cluster changes: attenuation a_F^(n-1), widened lobes, and S. Sky light keeps Godot's.
- Shadow maps and deep maps: built from the same thick hairs at their level, coverage spread over
  their width (the cards' path today).
- Path tracer: unchanged, strands at every distance.
- Cards: kept until thick strands match or beat them in the bench, then `cards_enabled` maps onto
  thick strands and the atlas bake goes.

Stage 3a, done (`thick_strands`, on by default): the card mesh draws each clump as one thick
strand, one strip facing the camera (the second collapses), as wide as the clump's ellipse seen
from the camera (half extent sqrt((r_A a.e)^2 + (r_B b.e)^2), e = t x eye, never under the
clump's strands packed tight, sqrt(N) fibres across), opaque by the chord through the ellipse,
1 - exp(-(4/pi) D sqrt(1 - x^2)), D its N strands' widths over its width. Light inside the clump:
the fibres along the chord each behind 0 to n of the others, (1 - e^-kn) / kn with the deep maps'
own k per fibre; with light and view on one side, the paper's shadowing-masking S (P_s a_F + P_n,
a_F the fibre's TT). Bench, 1080p, all the hair (0..255 after tone mapping):

| | strands | textured cards | thick strands |
|---|---|---|---|
| 8 m | 28.5 / 18.2 / 10.7 | 27.8 / 17.3 / 9.1 | 28.8 / 18.5 / 10.8 |
| 15 m | 28.7 / 18.4 / 10.9 | 28.7 / 17.9 / 9.3 | 29.1 / 18.7 / 10.8 |

Inside the hair, away from its edges, thick strands read 8% (8 m) and 16% (15 m) lighter, as the
cards did, with the strands' hue (cards: blue a fifth low). One strip a clump instead of two, no
atlas reads. Dropped on the way: depth from the drawn width (a strip widened to a pixel thinned
its clump: 15 m sunlit 1.7x), a_F from the deep maps' calibration in S (too weak), and an unbounded
depth where a clump's end has no width (black segments).

Stage 3b, done: the switch is the paper's, per segment. A strand segment whose clump is at most
2 px across (its widest point there, in the pixel at the hair's centre) collapses and its clump's
thick strand draws that stretch; wider clumps draw their strands and their thick strand
collapses. The clump rides to the strand shader on last frame's position (w = along + 8 (clump
+ 1)), so it costs no buffer. Every clump that thin (2.1 px to leave): the thick strands alone
with only the guides and clump strands simulated, as the cards did; none: the strands alone.
Both meshes cast shadows while mixed, each collapsing where the other draws, so the hair's shadow
stays whole. No cross-fade and no whole-head jump: the hair goes over a few clumps at a time as it
recedes. Bench, all the hair, 1080p:

| | strands | mixed |
|---|---|---|
| 3 m | 27.9 | 27.9 (all strands) |
| 8 m | 28.5 / 18.2 / 10.7 | 28.0 / 17.8 / 10.3 |
| 15 m | 28.7 / 18.4 / 10.9 | 29.2 / 18.9 / 11.1 |
| 30 m | 49.8 | 49.8 (all thick) |

Within 3% at every distance, hue kept. Path tracer: strands throughout, as before.

Stages: (a) hierarchy and thick strands drawn with today's shading and analytic coverage;
(b) the aggregated shading and S; (c) shadows and deep maps from thick strands, cards retired.
Cloud: all of it; GPU timings go on the PC list.

Tried and dropped: the paper's coarser levels (clumps merged about 4 to 1 by k-means on their mean
strands: 256, 64, 16; each drawn by its member nearest the merged mean strand, offset to it, each
segment taking the coarsest level at most 2 px across). At 30 and 60 m the hair went blocky with
ragged tips, where level 1 stays smooth, and it saves nothing here: the clump mesh runs the same
vertices at every level, and at those sizes the hair covers a few hundred pixels.

Textured cards retired (Paulo picked 13 Nov). Against thick strands at 30 and 60 m both sit within
about 8% of the strands (thick strands a little lighter, cards a little warmer); at 8 and 15 m the
cards read a fifth low in blue. Thick strands draw one strip a clump against two, read no texture
and need no atlas (2048 x 4096 RGBA8 with mips at 1024 clumps, about 45 MB a groom). Gone:
`thick_strands`, `card_screen_size`, `card_distance`, `card_transition` and the cross-fade; the
switch is only the per-segment 2 px one. `cards_enabled` and `card_count` turn on and size the
thick strands. The clump data is three texels a point (two axes with half widths, the direction
at rest with the strand count). The strip's v is now its share along the clump, so sun bleaching
on far hair follows the strand's length (it read the atlas's v before).

## Stage 4: roots bound to a deforming face (9 Dec)

Facial hair (brows, a moustache, stubble) sits on a face that moves with morphs (a MetaHuman face's
jawOpen moves the chin about 3 cm, the brows about 8 mm), which the node's rigid transform could not
follow; HairGroom kept root triangles and barycentrics that nothing read.

Current practice:
- Unreal (groom binding docs, UE 5.x): a groom is attached "Rigid" (follows a bone or socket) or
  "Skinning" (follows the skin surface of the skeletal mesh); the binding asset holds each root's
  triangle and barycentrics on the target mesh (a source mesh with the same UVs can carry a groom
  authored elsewhere). RBF global interpolation (about 100 samples or fewer, "good enough") corrects
  the groom between the roots from samples on the skinned mesh, for long hair over large motion.
- Epic's forum, July 2026 ("Groom binding algorithm improvement"): per-root triangle frames make
  triangle-shaped clumps; a user's Houdini-style smoothed per-vertex rotations fixed it but took the
  interpolation pass from 2.7 to 3.2-4.0 ms on Epic's test map, so Epic did not take it ("we are
  likely going to change how binding works overall").

Built (PhysXHair3D.binding_mesh, binding_surface):
- Each strand's root triangle's three vertices are gathered into slots once. Each frame only those
  vertices are deformed on the CPU as the renderer does (skeleton.glsl: relative blend shapes add
  offsets at their weights, normalized ones take what weight is left; then skeleton * bone pose *
  bind pose, weighted) and sent to the solver with last frame's.
- The bones are taken while the skeleton sends `skeleton_updated`, the only time its modifiers' pose (look at, IK, spring
  bones) can be read, and the hair steps after every skeleton has. Read in the process step they were the clip's, so the
  hair of a head that looks at someone stayed where the clip had it. `docs/bench/hair_binding --check`, "looking".
- On the GPU each strand's groom space -> world is its triangle's frame now (blended through the
  substeps) times the inverse of its frame at rest (origin the root, x the first edge, z the
  normal): the pinned points, the global shape target, the local shape and the follow strands
  (their guides' own frames) all use it, so a strand keeps its angle to the skin.
- Not built: RBF global interpolation (for long hair on a large rig; facial hair is short and every
  root is bound) and per-vertex smoothed frames (Epic's cost above; only if clumps show).

- Thick strands (23 Dec): a clump's strand rides the triangle of the bound strand whose root is nearest
  its own (Unreal's guide-based cards take the nearest guide). Before, only the groom's own strands were
  bound, so hair small enough on screen to be drawn by its clumps stayed at the node's rest pose.
- Bounds (23 Dec): with a binding the hair's bounds follow the deformed root vertices, grown by how far
  the groom reached past them at rest. Culling, the deep shadow maps' centre and the clump switch's
  pixel size read them; before, they stayed at rest, so a seated character's hair had no self shadow.

Check (cloud, lavapipe; docs/bench/hair_binding): a skinned 10 cm patch with a 3 cm blend shape, a
25 degree bone turn and the skeleton turned, 400 strands read back from the solver against the
deformed triangles computed in the script: roots 0.000 mm off (mean and worst), second points 0.00
degrees off their groomed angle to the skin. Without the binding (the node's transform) the same
frame is 9.2 mm off on average, 39.6 mm at worst, and 59 degrees.

Real head (9 Dec; docs/bench/hair_binding/head.gd, --head=HEAD.glb --groom=DIR): a MetaHuman head,
skinned, 52 ARKit morphs, with four grooms on its triangles (scalp 129,309 strands simulated; stubble
29,570, moustache 3,446, brows 3,002 riding the skin). --check reads every strand back at rest, talk
(jawOpen 0.6, smile 0.5), blink (eyes shut, browInnerUp 1) and a 20 degree head bone turn: brows,
moustache and stubble roots 0.001 mm or less off, second points 0.06 degrees or less on average.
Scalp: 25 to 52 strands over 2 mm (followers placed from their guides; the 2 mm search cannot tell
them from neighbours) against 49,744 unbound after the turn. Found on the way: short facial hair left
with gravity, volume pressure and strand-strand collision on splays 15 to 40 degrees off its groom
(dense stubble pushes itself apart), so hair that only rides the skin turns those off (the bench does;
the face pipeline's loader should too). A later saving: such hair needs no solver step at all.

## Options for scope

- **A. Stage 1 only, now.** Hair BCSDF on mesh and card hair, PT and raster, one setting.
  One PR; every existing character benefits; fully testable in the cloud except the RR check.
- **B. Stage 1, then stage 2.** As A, then the groom resource, DOTS/LSS geometry and the strand
  solver on the module's cloth compute. Several PRs; useful only once there are grooms and a
  close camera; GPU cost measured on the PC.
- **C. Defer.** Keep hair as GGX until a project needs close-range characters.

Recommendation: A now, B's strand work once the open-world game has a close camera and a
groom to test with.

## References

- Huang et al. Real-time Level-of-Detail Strand-based Hair Rendering. EGSR 2025 (arXiv 2405.10565).
- Zinke, Yuksel, Weber, Keyser. Dual Scattering Approximation for Fast Multiple Scattering in Hair. SIGGRAPH 2008.
- Lipp, Jarabo, Wimmer et al. Deferred Software Rasterization for Efficient Real-time Hair Rendering. 2026 (arXiv 2607.04230).
- Daviet. Interactive Hair Simulation on the GPU using ADMM. SIGGRAPH 2023.
- Bhokare, Montalvo, Diaz, Allen, Yuksel. Real-Time Hair Rendering with Hair Meshes. SIGGRAPH 2024.

- Marschner, Jensen, Cammarano, Worley, Hanrahan. Light Scattering from Human Hair Fibers. SIGGRAPH 2003.
- d'Eon, Francois, Hill, Letteri, Aubry. An Energy-Conserving Hair Reflectance Model. EGSR 2011.
- Chiang, Bitterli, Tappan, Burley. A Practical and Controllable Hair and Fur Model for Production Path Tracing. CGF 2016.
- Huang, Hullin, Hanika. A Microfacet-based Hair Scattering Model. CGF (EGSR) 2022.
- Zinke, Yuksel, Weber, Keyser. Dual Scattering Approximation for Fast Multiple Scattering in Hair. SIGGRAPH 2008.
- Karis. Physically Based Hair Shading in Unreal. SIGGRAPH 2016 course.
- Monaghan. Smoothed Particle Hydrodynamics. Annual Review of Astronomy and Astrophysics 30, 1992.
- Becker, Teschner. Weakly compressible SPH for free surface flows. SCA 2007.
- Petrovic, Henne, Anderson. Volumetric Methods for Simulation and Rendering of Hair. Pixar Technical Memo 06-08, 2005.
- McAdams, Selle, Ward, Sifakis, Teran. Detail Preserving Continuum Simulation of Straight Hair. SIGGRAPH 2009.
- Muller, Kim, Chentanez. Fast Simulation of Inextensible Hair and Fur. VRIPHYS 2012.
- AMD. TressFX 4.1, `TressFXSimulation.hlsl` and `TressFXSettings.h` (GPUOpen, MIT, 2019). Han, Harada. Real-time Hair Simulation with Efficient Hair Style Preservation. VRIPHYS 2012.
- Kugelstadt, Schomer. Position and Orientation Based Cosserat Rods. SCA 2016.
- Woop, Benthin, Wald, Johnson, Tabellion. Exploiting Local Orientation Similarity for Efficient Ray Traversal of Hair and Fur. HPG 2014.
- Reshetov, Luebke. Phantom Ray-Hair Intersector. HPG 2018.
- NVIDIA. Render Path-Traced Hair in Real Time with NVIDIA GeForce RTX 50 Series GPUs (blog, Feb 2025); RTXCR repository and licence.
- Blender manual, Principled Hair BSDF (Chiang and Huang models).
- Unreal Engine documentation, Groom Strands; AMD TressFX (GPUOpen).
- pbrt-v4, `HairBxDF` (Pharr, Jakob, Humphreys).
- Ward, Galoppo, Lin. Modeling Hair Influenced by Water and Styling Products. CASA 2004.
- Gupta, Magnenat-Thalmann. Interactive Rendering of Optical Effects in Wet Hair. VRST 2007.
- Lekner, Dorf. Why Some Things Are Darker When Wet. Applied Optics 27(7), 1988.
- Bico, Roman, Moulin, Boudaoud. Elastocapillary Coalescence in Wet Hair. Nature 432, 2004.
- Gash. An Analytical Model of Rainfall Interception by Forests. QJRMS 105, 1979.
- K. Wu et al. DiffHairCard: Auto Hair Card Extraction with Differentiable Rendering. arXiv 2505.18805, 2025.
- Tojo, Hu, Umetani, Li. Strands2Cards: Automatic Generation of Hair Cards from Strands. SIGGRAPH Asia 2025.
- Wang, Yu, Zhou, Guo, Shum. Example-based Hair Geometry Synthesis. SIGGRAPH 2009.
- Epic Games. Unreal Engine documentation: Setting up Cards and Meshes for Grooms; Hair Card Generator.
- Bridson, Fedkiw, Anderson. Robust Treatment of Collisions, Contact and Friction for Cloth Animation. SIGGRAPH 2002.
- Hedstrom, Pomeroy. Measurements and Modelling of Snow Interception in the Boreal Forest. Hydrological Processes 12, 1998.
- Hock. Temperature Index Melt Modelling in Mountain Areas. Journal of Hydrology 282, 2003.
- Jennings, Winchell, Livneh, Molotch. Spatial Variation of the Rain-Snow Temperature Threshold across the Northern Hemisphere. Nature Communications 9, 2018.
- Locatelli, Hobbs. Fall Speeds and Masses of Solid Precipitation Particles. JGR 79, 1974.
