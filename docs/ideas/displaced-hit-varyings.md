# Varyings of vertex-displaced surfaces at a path traced hit

Research note, 9 Nov 2026, for issue #169. Written before the fix.

## The problem

A shader whose `vertex()` moves `VERTEX` is traced from a capture: the raster pass runs
`vertex()` once per point and writes the moved positions and TBN, and the BLAS is built over
them. At a hit, the material still needs what `vertex()` hands the fragment stage (its
varyings, and `UV`, `UV2`, `COLOR` when it writes them), so the hit shader re-runs `vertex()`.
Until now it ran it on the hit point. That point is already moved, so `vertex()` moved it a
second time and every varying it derived from its input came out wrong: a rest position, a
world position before the offset, a triplanar coordinate, a wind phase read from the
position. The water surface hid its own case by inverting its displacement inside its
`#if defined(RT)` branch (four fixed-point steps), but every other displacing shader with a
varying was still off, by as much as it displaces.

## How other engines do it

- **Unreal Engine.** World Position Offset under hardware ray tracing is applied by a
  separate dynamic geometry pass that writes the moved vertices the BLAS is built from
  ("Evaluate World Position Offset" in the Ray Tracing settings of a primitive; Epic's ray
  tracing performance guide covers its cost). The material's hit shader does not see that
  buffer as its input: it loads the vertex factory's own streams for the three corners of the
  hit triangle (`LoadVertexFactoryInputForHWRT` in `RayTracingMaterialHitShaders.usf`) and
  builds the interpolants from them with the hit's barycentrics. So the deformed positions
  give the intersection, and the undeformed inputs give the shading.
- **Unity HDRP.** Hit shaders never run the vertex stage. They fetch the triangle's mesh
  attributes and interpolate them (`FetchIntersectionVertex`); vertex animation reaches the
  ray tracer only through skinned or dynamic geometry, and the path tracing limitations page
  lists vertex displacement among what it doesn't reproduce.
- **Vulkan.** `VK_KHR_ray_tracing_position_fetch` returns the positions the BLAS was built
  from, which is the displaced point again: it helps normals, not inputs.

The common rule: build the acceleration structure from the deformed result, shade from the
inputs the vertex stage started with. Raster gives `vertex()` its inputs and interpolates
its outputs; the hit should do the same thing.

## What we build

The capture keeps a second block, in the same layout as the displaced one (float3
positions, then packed TBN): `vertex()`'s inputs, `VERTEX`, `NORMAL`, `TANGENT`,
`BINORMAL`, taken to capture space by the transform raster applies to its outputs (so they
sit in the same space as the hit's object space, MultiMesh instance transform included).
The hit interpolates them with its barycentrics and runs `vertex()` on them; afterwards it
still restores the captured position and TBN, as before, so geometry and shading normals
come from the capture.

Cost and scope:

- The block is only stored when `vertex()` leaves something the hit keeps: a varying that
  reaches the fragment stage, or a write to `UV`, `UV2` or `COLOR`. A wind shader that only
  moves grass doubles nothing. Otherwise the capture doubles in size for that surface.
- Both trace paths keep it: single meshes (copied with the capture into the deformed
  buffer) and merged MultiMesh / particle surfaces (copied by the merge dispatch).
- `GeometryData` grows by 8 bytes (`rest_byte_offset` and the `FLAG_REST` bit).
- The water surface drops its inversion: its `vertex()` is the same under path tracing as in
  raster.

Left as it was:

- The hit evaluates `vertex()` once, at the interpolated inputs, where raster interpolates
  `vertex()`'s results from the three corners. The two agree for anything linear in the
  inputs (positions, offsets, most varyings) and differ only inside a triangle for strongly
  curved functions of the position. Unreal's three-corner evaluation would remove that at
  three times the cost per hit; not worth it until a shader shows the difference.
- `MODEL_MATRIX` in `fragment()` of a MultiMesh traced as one entry per copy is the copy's (raster: the node's; a
  merged one has it as raster does), and `INSTANCE_ID` is 0 at every hit: a capture of some copies doesn't know their
  numbers. None of the engine's own materials reads either there; one that wants the copy's axes in `fragment()` hands
  them on from `vertex()`.
- A plant drawn with several bones' records (instance bones) gives a hit its first bone's transform up to 12 bones, and
  the node's space past that, where the row can't hold the stride.

A shader whose varyings do not come from the vertex inputs needs neither the block nor its displacement at a hit
(24 Dec 2026). `render_mode rt_vertex_hit_no_inputs` leaves the block out, `IN_SHAPED_HIT` is true where the surface went
through `vertex()` already, and `IN_RAY_TRACING` at any hit at all. The generated plants use all three:
[plant-generator.md](plant-generator.md), "A hit does not pose the plant again". What is the same all over a MultiMesh copy can be kept with its capture instead:
`RT_KEEP_0` to `RT_KEEP_2`, [grass.md](grass.md), "A hit reads what its blade kept".

## The copies of a MultiMesh

A merged MultiMesh (every one with a displaced material, and the small ones) is one mesh in the node's space, so a hit
takes the copy's own transform back out before it runs `vertex()` again (`RT_GEOM_FLAG_INSTANCE_XFORM`). Until 24 Dec
2026 it did so only for records with colours or custom data after the transform. Without them `VERTEX` was the place in
the whole MultiMesh and `MODEL_MATRIX` the node's: world positions agreed with raster, anything read in the copy's own
space or from the copy's origin did not. Now every 3D record gives its transform, also for the copies a capture holds
a part of, and for the parts of a plant without custom data (a tree's flowers).

Two built-ins were off beside it, with custom data too, and follow raster now: `ASSEMBLY_MATRIX` of a copy that is no
part is the copy's (`RT_GEOM_FLAG_SINGLE_OWNER` tells the parts of one mesh instance apart, whose owner is the node), so
trees of a MultiMesh have their own crown tone, and `fragment()` gets the node's `MODEL_MATRIX`.

`docs/bench/displaced_varyings/copies_test.gd` draws 20 cases of these path traced and in raster and compares them: 6
differed over half of their pixels, now none in any pixel worth counting (0.0%). In the Precheck.

## Check

Bench `docs/bench/water_surface --view=beach`, path traced against raster at 100% crop: the
shore depth, swash and foam line sit where raster draws them, as they did with the inversion,
now without it.
