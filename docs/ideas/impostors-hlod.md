# Impostors in HLOD: far trees and rocks placed in a world

Status: research 6 Dec 2026, building. Optimisation survey item 14 (octahedral impostors and HLOD clusters for far
trees and rocks). Builds on hlod.md (HLOD3D) and world-partition.md (WorldPartition3D).

## Why

A 44 km bowl shows forests and boulder fields placed by hand, by scripts or by the editor's scatter tools for tens
of kilometres. HLOD3D gives them one stand-in per cell, but its stand-in is "reduce, then aggregate": every surface
simplified by meshoptimizer to under a pixel at the switch distance. That is right for houses and walls and wrong for
foliage: a tree's leaf cards are thousands of separate parts, and simplifying them either keeps most of them (the
error is set by a pixel) or, with `Prune`, drops the small ones, so the crown thins and loses its colour. The tree
meshes also use shader materials, which HLOD3D treats as cutout and merges per cell, so a 128 m cell of 200 trees
becomes one large cutout mesh that still costs most of the originals. Far rocks merged per cell are fine in
triangles but every boulder kind is copied into every cell's mesh.

What already exists in the fork and is not rebuilt here:
- `VegetationField3D` far trees (steep-ranges.md, "Forest impostor band"): the streamed field's own trees past their
  range as octahedral impostors of their crown hulls to `far_trees_range` (4 km), the hulls when path traced.
- Streamed plant impostor cells (`PlantGenerator.add_impostors`), crown hulls (trees.md 9b), far thinning (9a),
  skyline trees (9c), the rocks' far tier (rocks.md, "Far rocks").
- `PlantGenerator.make_impostor`: an octahedral (hemisphere) impostor baker on the CPU with its shader.

The gap is everything that is not a streamed field: trees and rocks placed as `MeshInstance3D` or `MultiMeshInstance3D`
under an `HLOD3D` or a `WorldPartition3D` (which extends it).

## What the newest engines and talks do (read 6 Dec 2026, newest first)

- **Unreal Engine 5.7 to 5.9, Nanite Foliage** (Epic docs, UE 5.9, experimental,
  dev.epicgames.com/documentation/en-us/unreal-engine/nanite-foliage): dense trees as Nanite assemblies (up to 65k part
  instances; the Witcher 4 tree 3.5 GB to 29 MB on disk), and where triangles go sub-pixel the clusters switch to
  voxels (4x4x4 bricks, at most 128 per cluster, a normal distribution per voxel sampled per pixel) "without resorting
  to billboards or LODs in the distance". Skinning stops below 0.1 screen size. The page says nothing about ray
  tracing or HLOD.
- **Nanite Foliage in World Partition HLOD** (Epic staff answer, forums.unrealengine.com/t/nanite-world-partition-hlod/2735818,
  2026): foliage is collected into HLOD as **instancing**: an Instanced HLOD layer takes it by default; Merged and
  Simplified layers take it only when the component's HLOD batching policy says Instancing. A user report
  (forums.unrealengine.com/t/nanite-voxelization-and-hlods/2746892) found only the Instanced layer type builds for voxel
  foliage. Unreal does not merge or simplify foliage into HLOD meshes.
- **The Witcher 4 tech demo** (UE 5.6, State of Unreal, June 2025; NVIDIA's path-traced version, GDC 2026, reported by
  TechSpot, techspot.com/news/111936): about a million trees over 5 x 5 km, close trees up to 10 M polygons, distant
  trees as voxels, traced through RTX Mega Geometry; 80 fps on an RTX 5090 at 1440p upscaled to 4K. Path tracing far
  forests means real (or voxel) geometry, not cards.
- **Unreal Impostor Baker** (UE 5.9 docs, dev.epicgames.com/documentation/en-us/unreal-engine/impostor-baker-plugin-in-unreal-engine,
  changes in 5.5+): full-sphere or upper-hemisphere octahedral layouts; Fortnite uses 12 x 12 frames in a 2048 atlas
  for most distant foliage; the material blends the three nearest frames on one sprite, with optional depth-derived
  parallax. An impostor is 8 triangles where a 9-view billboard set is 72. Raster only.
- **Simplygon, "How to Optimize Vegetation"** (Microsoft, January 2026,
  developer.microsoft.com/en-us/games/articles/2026/01/how-to-optimize-vegetation-with-simplygon/): reduction for the near
  LODs; billboard clouds or impostors for distant vegetation ("the most common setup"); flipbook impostors when
  triangle-bound; remeshing "usually avoided" for vegetation except very distant HLOD. Pushing reduction too far makes a
  plant "break apart".
- **Reshadable impostors with LOD** (Wu, Zeng, Zhu, Wang, Computer Graphics Forum 44(4), 2025, doi 10.1111/cgf.70183):
  geometry and material per reference view, forward-mapped to new views under dynamic light, with LOD transitions.
  Confirms the G-buffer impostor (albedo, normal, depth, lit at runtime) as the current form; ours already is one.
- **Neural volumetric LOD for path tracing** (Stadter, Hofmann, Stamminger, VMV 2024): far foliage areas as a baked
  sparse volume, noise-free at low spp with slight bias. With Nanite's voxels, the direction for a traced far form;
  that belongs to the Mega Geometry and trees threads (cluster LOD), not here.
- **Real-time path tracing of massive dynamic foliage** (van Antwerpen et al., 2026; trees.md section 4): clustered LOD
  plus opacity micromaps and a partitioned TLAS for tens of millions of plants.
- **Godot** (Bittner, "Plants, Polygons and Pixels", GodotFest 2025): LOD plus impostors are what make large-scale
  vegetation feasible in Godot; visibility ranges are the switch (godot-docs visibility_ranges).

Background (older, still the reference where nothing newer exists): Brucks, "Octahedral Impostors" (Fortnite, 2018);
Croteam, Serious Sam 4 (GDC 2019): near trees, impostors with depth that cast and take shadows, forest in the terrain;
Unreal World Partition HLOD layer types (Instancing, Merged, Simplified, Approximated), Unity HLODSystem (hlod.md).

**Takeaways.** (1) Foliage joins HLOD as instancing of a far form, never merged: Unreal does it for Nanite foliage,
Simplygon advises it. (2) The far form for raster is the octahedral G-buffer impostor (Unreal, Fortnite, Simplygon,
Serious Sam 4, CGF 2025). (3) No engine traces impostors: path-traced forests keep geometry (Witcher 4 voxels via Mega
Geometry; our crown hulls and LODs). So the path tracer keeps the real meshes here, and impostors are raster only.

## Design

`HLOD3D.impostors` (on). At `bake()`, a placed mesh becomes an **impostor kind** when it is compact and heavy:
its largest extent at most `impostor_max_size` (64 m; a tall tree, not a building row) and at least
`impostor_min_triangles` (1,000) triangles, static (no skin, no blend shapes), and not marked `hlod_impostor = false`
in its meta, and only when the baker can read every surface's material (`PlantGenerator.can_make_impostor`: no
material, `BaseMaterial3D`, the plant shader, or a shader converted from `BaseMaterial3D` such as the trees' leaves
and bark). Trees qualify; houses, props and meshes with a custom look shader (the generated rocks, whose vertex
colours mean other things) stay merged, which keeps their look exactly.

1. **Bake once per kind** (`PlantGenerator.make_impostor`, Brucks' hemisphere octahedron, 8 x 8 views, the three
   nearest blended, depth for parallax, pixel depth offset and lighting at the rebuilt surface). The frame size comes
   from the pixel rule, so the impostor is never blurrier than a pixel where it starts: a frame texel
   (2 r / size, r the kind's radius) must be at most the HLOD error at the switch distance (`error_at`, one pixel of
   2160 lines through 60 degrees), size = next power of two of 2 r / error_at(begin), 32 to 256. A 20 m tree from
   800 m takes 64 texels a view (a 512 x 512 atlas pair, about 2.7 MB with mips). Kinds with no wind response of their
   own (no `stiffness` parameter: rocks, standard materials) are baked rigid.
   The bake reads what the source material does to the colour, not only its textures: alpha scissor and alpha hash
   (dithered with interleaved gradient noise) cut-outs, UV scale and offset, vertex colours only where the material
   uses them, back light kept unclipped (stored as r / (r + 1)), plant wear only for the plant shader. For the trees'
   leaf shader it also keeps the **crown occlusion** (CUSTOM0.r, the share of sky the crown hides, which the shader
   writes to AO with no effect on direct light), the paler **leaf underside** seen from behind, and where the
   **per-tree crown tone** applies: a third atlas (RG, BC5) holds sky visibility and tone share, the impostor writes
   the same AO and hashes the same tone from each instance's position. Without these the far trees came out 1.8x too
   bright (the crown's inside is about a fifth as lit by the sky as its outside).
   **Hashed cut** (23 Dec; every impostor but the plant shader's, whose cards grow with distance): a texel kept at a
   coverage of one half loses a crown thinner than that at every mip, so a spruce one or two pixels wide was not drawn
   at all and far conifer forests were bare hills. The pixel is kept with the chance of its coverage instead: hashed
   alpha testing (Wyman and McGuire, "Hashed Alpha Testing", I3D 2017), the hash fixed to the quad in cells about a
   pixel wide so it does not crawl, two octaves blended and their distribution flattened. The atlases' colour, sky light
   and tone mips are coverage-weighted means (the colour in linear light; premultiplied averaging, Porter and Duff
   1984): a plain mean counts the empty frame round a tree as black, and small far trees went nearly black.
   **Filtered light** (HLOD's impostors only; the vegetation fields keep theirs): a texel covers many leaves facing
   every way, and their mean normal points about at the viewer, so a crown lit by that normal shades flat and too
   dark or too bright with the sun's side. The bake keeps the mean normal's length k per texel (the shade atlas's
   third channel) and builds the normal mips itself (coverage-weighted mean of the children's mean normals, so k
   falls with distance as a pixel covers more leaves). The impostor's `light()` filters the clamped cosine by that
   spread: its Legendre bands to order 2 (Ramamoorthi and Hanrahan 2001) attenuated as for a von Mises-Fisher lobe of
   mean length k (Han et al., "Frequency Domain Normal Map Filtering", SIGGRAPH 2007; kappa after Banerjee et al.
   2005, giving band 2 a factor 2 k^2 / (3 - k^2)), added as a correction to the exact cosine so k = 1 is the
   engine's Lambert; back light as the engine's; GGX specular with Toksvig's widened roughness.
   **Sun in the crown** (23 Dec, HLOD's impostors of leafy kinds). The bake stores what each texel's visible leaves get
   of the sun, for every way it can stand: the share no other leaf hides from it (`impostor_sun`), and that share with
   each leaf weighed by its cosine to the sun, which is what a Lambert leaf reflects (`impostor_sun_facing`); the
   difference passes through the leaves. The crown is drawn into a depth map from each of 13 directions over the sky
   (`CrownLight`, which the path tracer's leaf planes already use), each sample is tested against them, and the 13
   values are fitted by four coefficients, the usual size of a hemispherical basis (Habel and Wimmer, "Efficient
   Irradiance Normal Mapping", I3D 2010). The texels hold them as they are, so mips are coverage-weighted means. Each of the atlas's views keeps the leaves seen from there, so a crown seen from the sun's side shows more lit
   leaves than one seen across it. Two more BC7 atlases and six samples a pixel. Solid kinds (rocks) have none.
   With the crown's shade baked, nothing else may draw it again: its shadow caster stands where the light leaves the
   crown's box (still casting on the ground and on what is behind), and render mode `screen_space_shadows_disabled`
   keeps the screen's sun shadow march off a surface that is a mean of leaves, not a relief (it drew blocks on it).
   Forward+ and Mobile both keep to it. A lamp near a far crown takes no baked shade (it holds for a sun's parallel light
   alone) and the crown casts none on itself, so its leaves do not shade each other there.
   **What the four numbers stand for** (24 Dec). Plain x, y and z drew a spruce 1.5 to 2.4 times too bright with a low sun at
   its side and a seventh as bright with the sun behind it. On the baked samples themselves (spruce, willow, birch; the
   13 directions, true against fitted):
   - A crown keeps its light until the sun stands high, then loses it fast: y^4 fits that, y does not (45 degrees: 0.84 to
     0.90 of the truth with y, 0.97 to 1.00 with y^4).
   - What leaves turn to the sun falls off with the angle between sun and camera as light does on flakes that face every
     way: ((sin a + (pi - a) cos a) / pi, the diffuse phase function of Heitz et al., "The SGGX Microflake
     Distribution", SIGGRAPH 2015). `impostor_sun_facing` holds the share over that curve, fitted for each of the
     atlas's views. Low sun at the side: 1.32 to 1.93 times the truth before, 1.03 to 1.08 now.
   **Light through the leaves** (24 Dec). A birch still had 0.88 of its light, 0.74 with the sun behind it. Drawn with and
   without back light, what its leaves reflect was right and what they let through was a sixth short, for every sun:
   - The path tracer's shadow rays are filtered by each leaf they cross (thin-shadow-casters.md): a birch's leaf passes
     a tenth of the light on to the leaf behind it. The depth maps took the first leaf as solid. They now also hold where
     the light ends (the second leaf, or the first wood), and what lies between gets what one leaf passes, in its
     colour. 0.88 to 0.98 of the path traced light for the birch, 0.96 to 1.00 for the aspen. The second leaf's own share,
     1 to 2%, is left out. Both maps are 16 bit (0.5 mm on a 35 m tree), so two take the memory of one before.
   - The atlas held light let through over light reflected. A ratio does not average: white bark that lets nothing
     through, beside leaves that let through ten times what they reflect, gave a wrong mean at every mip. It holds the light
     itself now, and the shader divides by the albedo of the same texels. The bark no longer has a say in `back_tint`.
   - Four numbers a texel leave a curve over the whole crown, by the angle between camera and sun and the sun's height:
     `sun_curve` and `facing_curve`, fitted over all views (side views count most) and 13 directions.
   - A leaf is tested against a map with a tolerance of its own slope over half a texel (slope-scaled bias), not two
     texels for all: needles right behind others stood in the sun.
   **The glint** (24 Dec). Specular light came from the texel's mean normal, so it went out where the crown is
   seen against the sun, which is where needles glint most. It is now one reflection off the same flakes, F D(h) G / (4
   sigma), their matrix measured on the plant's triangles (`leaf_facing`: the leaves' area seen from the side and from
   above) and widened by their roughness, with GGX's masking on the leaf, on the leaves in the sun.
   The sun's depth maps hold 2048 x 2048 texels fitted to the plant's outline (8 mm on a 35 m spruce, 7 cm before).
   The path tracer's far cards and planes read the same maps: aspen cards 1.19 to 1.10 times the shoots' light, planes
   1.17 to 1.05; birch cards 1.05 to 0.99.
   A tree of instanced shoots is baked with each shoot posed at its records in turn, not from one laid out mesh.
   No newer method was found that a phone can draw: neural prefiltering (Bako et al., "Deep Appearance Prefiltering",
   ACM TOG 2022) runs a network per sample.
   Checked against the path traced tree under the sun alone, 12 suns (elevation 15, 35, 60 degrees; 0, 60, 120, 180
   degrees from behind the camera), mean green light over the picture:
   | | spruce | willow | aspen | birch |
   | --- | --- | --- | --- | --- |
   | path traced | 1 | 1 | 1 | 1 |
   | near mesh, raster | 1.35 | 1.15 | 1.27 | 1.14 |
   | impostor before: mean of the 12 suns | 1.12 | 0.97 | 1.06 | 0.95 |
   | impostor before: one sun | 0.14 to 2.36 | 0.76 to 1.08 | 0.92 to 1.27 | 0.86 to 1.18 |
   | impostor now: mean of the 12 suns | 1.09 | 1.06 | 1.00 | 0.98 |
   | impostor now: one sun | 1.00 to 2.33 | 0.84 to 1.12 | 0.86 to 1.08 | 0.92 to 1.02 |
   The two worst of the spruce are the sun at 15 degrees behind the tree (2.33) and beside it (1.47), where the crown
   is nearly black. Blue, most of it glint: willow 0.74 before, 1.17 now; aspen 0.90, 1.00. The near mesh in raster is the
   brightest of all: its shadow map is coarser than its needles and leaves.
   A birch the same way (its near leaves turned the right way first, trees.md 8p), green light of the 12 suns: path traced
   1, mesh 0.84, impostor before 0.62, now 0.96; sun behind the camera 0.90 to 0.91, 60 degrees aside 0.97 to 1.07,
   behind the tree 0.86 to 0.98. Red over green with the sun behind the camera, 60 and 120 degrees aside: path traced
   0.57, 0.50, 0.39, mesh 0.60, 0.53, 0.42, impostor 0.58, 0.54, 0.42 (with the shade back but a plain mean colour 0.66, 0.63, 0.55). It took three things
   more: the crown's shade that instanced shoots carry in their records' custom data (flattening dropped it), each
   texel's colour weighed by the light its samples get (white limbs stand in the shade of green leaves), and the colour
   of the light let through (`back_tint`), of which the atlas holds only the amount.
   Two faults showed on the way. Needle sprays cut by an alpha hash were baked as whole cards (the bake knew only the
   alpha scissor), 14% too much cover; each overlapping card now also takes its own dither. And in `fragment()`
   `MODEL_MATRIX` is the node's, not the MultiMesh copy's, so every turned or scaled copy took its normals, its depth
   and its light in the wrong frame: the copy's axes come from `vertex()` now.
2. **Per cell and kind, one `MultiMeshInstance3D`** of impostor quads on level 0's grid (Unreal's Instancing HLOD
   with an impostor mesh). Its begin is the level's distance, or later where the kind's frame needs it, plus the
   cell's half diagonal, so every instance is past its own switch. The originals hang on their kind's node by
   `visibility_parent`, as merged originals hang on their cell. Impostor nodes do not join the coarser levels (an
   impostor is already two triangles); they end where the kind is under half a pixel (`visibility_range_end`).
3. **Shadows**: impostors cast (their shader rebuilds the surface from the light's frames, offset 8% of the radius);
   no hulls for cutout kinds, as before.
4. **Path tracing keeps the real meshes.** While the viewport path traces (checked four times a second and when the
   cells are made, as VegetationField3D does), each impostor node's MultiMesh draws the original mesh instead
   (`impostor_of`), with the same transforms and switch: the path tracer sees exactly the geometry it saw without
   HLOD, so it loses nothing.
5. **Stored**: each kind's impostor saved under `bake_path` keyed by a hash of its mesh and frame size; loaded when
   the hash matches.
6. **WorldPartition3D**: originals hung on an impostor node give their cell its reach from that node's begin (the
   same rule as stand-ins), and an unloaded cell holds its impostor node like any stand-in.

7. **Atlases stream** (8 Dec). Under `bake_path`, each atlas is saved as a streamed texture (`.stex`, the same
   blocks and mips) and loaded as `StreamedTexture2D`; the impostor shader writes `STREAMING_UV` (the nearest frame's
   atlas coordinates), so the GPU's mip feedback keeps only the mips a kind draws: a species far away or out of view
   holds its small mips, not 16 MB of three 2048 atlases. This is the engine's texture streaming (Unreal's streaming
   pool, Unity's mipmap streaming: engine-gaps-from-game.md F), nothing new. `STREAMING_UV` now has a declaration in every
   renderer (Forward+ and Mobile declared it only with streaming on; the compatibility renderer and the path tracer's
   hit shaders had none; the last two ignore it).
8. **No pop at the switch** (8 Dec). The originals fade out over their impostor node across `margin` each side of the
   switch (Godot's `VISIBILITY_RANGE_FADE_DEPENDENCIES`; `impostor_fade`, on). Godot draws a fade through the
   transparent pass, which loses depth, the prepass and sorting, and costs blending on whole trees; so the fork adds
   `rendering/visibility_range/dithered_fade` (on): an opaque surface's visibility fade stays in the opaque passes and
   keeps a share of its pixels equal to the fade, by interleaved gradient noise (Jimenez, "Next Generation Post
   Processing in Call of Duty: Advanced Warfare", SIGGRAPH 2014) that moves each frame so the temporal resolve (TAA,
   DLSS) blends it. This is Unreal's Dithered LOD Transition (UE 5 material setting, used for foliage LODs and HLOD;
   Cesium for Unreal's tile fade, 2022, shows the same mask with a 0.5 s ramp) and Unity's LOD cross-fade. The newest
   form, Nanite Foliage (UE 5.7+), has no switch at all because clusters refine continuously; for impostors the
   dithered fade is still what shipped engines use. The discard sits behind a specialisation constant set only for
   fading draws, so every other draw keeps early depth tests. Shadows stay whole (both forms cast the same shape).
   The pixel rule now takes the switch less its margin, where the impostor first shows.

Settings: `impostors`, `impostor_max_size`, `impostor_min_triangles`, `impostor_frames` (8), `impostor_fade`. Stats per bake:
`impostor_kinds`, `impostor_nodes`, `impostor_instances`, `impostor_bake_msec`, `impostor_texture_mb`.

## Results (cloud, lavapipe, 6 Dec)

Forest bench, 300 trees (six far meshes of four species) and 200 rocks over 1 km, 960 x 540:

| view | primitives off | primitives on | shadow primitives off | shadow primitives on |
| --- | --- | --- | --- | --- |
| 1 km | 39.5 M | 15.9 M (near trees stay meshes) | 68.8 M | 21.7 M |
| 2.5 km | 39.5 M | 56.6 K | 79.2 M | 114 K |

(CPU times on a shared cloud machine are noise; the PC job times the GPU.)

Rocks (a custom shader) now merge instead of becoming impostors, which costs 2.5 km about 55 K primitives over
impostors and keeps their look exactly. Near views (300 m) are byte-identical but for 0.001% of pixels.

Look, against a 4x supersampled render of the originals (the fair reference: the originals at 960 x 540 alias, their
sub-pixel leaves letting sky through), in 8 x 8 blocks where the impostors draw: at 1 km the impostors are 5 levels
darker (RMS 8.6), the originals drawn at the same resolution 4 levels (RMS 6.3); at 2.5 km 7.6 against 5.6 (RMS 9.2
against 7.4). Before crown occlusion and filtered light the impostors were 10 to 16 levels off (RMS 13 to 17). The
rest is the ambient sky light, which the engine takes from the one mean normal. PC: 1920 frames with DLSS (whose
temporal filter resolves the originals' leaves), next-batch-impostors.md.

Streaming and fade (8 Dec, same bench, 960 x 540). The margin-aware pixel rule raised two 25 m kinds to 256 texels a
view (atlases 48 MB resident in all). Streamed, after the feedback settles: 0.8 MB resident at 2.5 km, 1.6 MB at 850 m.
The 2.5 km frame with streamed atlases is byte-identical to the same bake with resident atlases (`--no-stream`) and to
streamed atlases pinned whole (`--stream-pin`). At 850 m (inside the fade band) the fading trees draw both forms,
dithered, with no holes against the fade-off frame; 1,246 objects against 1,227. The dither's look under DLSS, and
the cost against the blended fade (`--dither=0`), go to the PC (next-batch-impostors.md).

## Far rays for placed forests: motion bounds (22 Dec)

The path tracer's far trees (plant-assemblies.md step 7) trace a tree's parts at per-record levels and, past the
planes' error, as three crossed micromap planes, but only for a record that rests: one that is out of view, past the
capture budget, or whose vertex motion is under 4 px on screen (`MeshStorage::motion_rests()`, the screen-size
animation cutoff of NVIDIA's "Real-time Path Tracing of Massive Dynamic Foliage", HPG 2026). The motion comes from
`GeometryInstance3D.vertex_motion_bound`, which only `VegetationField3D` (its own cells) and `TreeWind3D` (rigged
trees) set. Trees placed under `HLOD3D` or `WorldPartition3D` kept -1 (unknown), so none ever rested by motion: on
the forest bench below, 80 beeches at 300 m traced 372 M triangles with `mesh_lod` on.

What the newest engines do for far foliage in rays (read 22 Dec 2026, newest first):
- **NVIDIA, massive dynamic foliage (HPG 2026, vk_forest_ray_tracing)**: animation stops past a screen-size cutoff;
  past it plants are rigid instances that merge and take coarser levels. Built here as step 7c; this change feeds it.
- **Unreal Engine 5.9**: per-primitive World Position Offset Disable Distance, and
  `bEvaluateWorldPositionOffsetInRayTracing`; Nanite foliage in rays through fallback meshes
  (`r.RayTracing.Nanite.Mode`). A distance, not a screen size: the motion bound here gives the screen-size rule.
- **Lumen HWRT far field** (UE 5.x): an HLOD1 scene traced past 200 m out to 10 km (`r.LumenScene.FarField`). The
  fork's equivalent for fields is open PR 586 (per-cell far plane aggregates, ray cards); not repeated here.

The bound alone was not enough. A tree placed as a single `MeshInstance3D` draws its parts as part MultiMeshes of
that one instance (`assembly_single_owner`), and only owners that are MultiMesh records got the far planes part and the
per-record choice between planes and parts (`_push_part_levels()`). Single trees traced every part at the instance's
mesh LOD whatever their distance: 4.65 M triangles a beech at 300 m.

Built:
- `VegetationMotionBound::wind_speed_bound()` and `mesh_offset()` (vegetation_motion_bound.cpp), the field's own rule
  moved out of `VegetationField3D::_motion_bound_step()`. A mesh drawn only with built-in materials
  (StandardMaterial3D, no billboard) now gets 0: they never move a vertex in time.
- `HLOD3D` (and so `WorldPartition3D`) runs the same step twice a second at runtime, never in the editor (scenes keep
  -1): each impostor node gets its current mesh's bound (the plant while path traced, the impostor's lean while raster)
  times its largest record scale; each unrigged original hung on an impostor node, whose bound was unknown and which
  has no material override, gets its mesh's bound times its scale.
- A single instance's parts get the far planes too (scene cull, renderers that keep ray-only parts out of raster) and
  `RenderGeometryInstance::set_assembly_owner_mesh()`. The path tracer picks planes or parts per instance
  (`RTTlasBuilder::_single_owner_traces()`): planes once their error passes the 4 px test (as per record) and the
  instance's motion is under the same 4 px (`motion_rests()`); an unknown bound never rests, since a captured part
  would sway while its planes stand still. Both sides test the same instance values, so exactly one traces.

Without a `WeatherMap3D` the bound is the plant shader's hard cap (lean 1.3 rad), and the weather map's bound takes
three sigma of gusts: at a mean 8 m/s the beech's crown may move 22 m (21 m/s gusts), so it stays whole at 300 m and
traces its parts, which is right.

Lavapipe, forest bench `--forest=80 --town=400 --species=1 --tree-variants=1 --views=300 --distance=150 --pt --spp=1
--res=320x180 --frames=12 --settle=4 --skip-off`, `mesh_lod` on, after the path tracer is ready (the bench now waits
for it; before, a shot could catch levels still building and trace nothing):

| wind (`--weather-wind`) | bound (m) | traced triangles | frame (lavapipe) |
| --- | --- | --- | --- |
| 8 m/s, before this change (no bound) | -1 | 372.1 M | 3.4 s |
| 8 m/s | 22 to 28 | 372.1 M (whole: the trees sway) | 3.4 s |
| 2 m/s | 2.0 to 2.4 | 44.4 M (planes) | 0.28 s |

`mesh_lod` off traces 587.6 M on the same view. The 2 m/s crowns on planes are lighter and flatter than the whole
trees (8 x 8 block RMS 3.8 levels over the frame, 1 spp; the tree band 1.3 levels darker in red and blue): the
planes' known look (plant-assemblies.md step 7d), judged with the rest of `mesh_lod` on the 4090
(next-batch-far-foliage-rays.md).

## Tests

HLOD bench `--forest=N`: N generated trees of a few species plus rock kinds over the square, placed as single meshes
and as MultiMesh tiles, under HLOD3D. Views at 200 m, 1 km and 3 km: originals only, HLOD with impostors off (merge),
HLOD with impostors on. Raster frames at 100% crop (near views must be byte-identical, far within the impostor's
error), objects, primitives and render CPU; path traced on and off must match (same geometry). GPU times and the
1920 frames go to the PC (next-batch-impostors.md).

## Shadows off, and instance colours (23 Dec 2026)

- A source with its shadow off keeps it off in its far stand-in: merged meshes and impostors are split into a part that
  casts and one that does not (before, a far group cast for all of them).
- A MultiMesh's instance colours tint the merged copies (in their vertex colours) and the impostors (`instance_tint`).
- An impostor's bake reads a converted material's unset parameters at the shader's own defaults.

Test: `godot --headless --path docs/bench/hlod --script res://test.gd`. Render layers and `INSTANCE_CUSTOM` of merged
sources are still not kept.
