# Far ring: occlusion and streaming at basin scale

For a world about 56 km across (a 44 km basin inside a 5 to 7 km mountain band; [steep-ranges.md](steep-ranges.md),
"City-scale ring"). The terrain itself (quadtree, disk tiles, per-tile generator passes, the nested fine run for the
walls) is in steep-ranges.md. This note covers the two other parts: culling what the ring hides, and streaming plants
and objects over that much ground. Nothing here may change a picture: occlusion culls only what is hidden, and the
streamed bands keep the look the near field has today.

## Occlusion

### What there is

- `RaycastOcclusionCull` (modules/raycast): a CPU depth buffer built each frame by casting Embree rays against the
  occluder meshes (`OccluderInstance3D`), tested per instance AABB in `RendererSceneCull` (`OCCLUSION_CULLED`).
  Setting `rendering/occlusion_culling/use_occlusion_culling` (off by default). With the jittered buffer an instance
  goes only after 9 frames hidden, so nothing flickers.
- It culls the camera pass only. Shadow casters are not culled by it, and the path tracer gathers its own instance
  list (`rt_geometry_instances`, renderer_scene_cull.cpp), so traced shadows, reflections and bounce keep the far
  side.
- No system is an occluder. Terrain, the main occluder in a basin, is not used, so from the floor raster draws the
  whole far side of the ring and everything streamed behind its ridges.

### Established techniques

- **CPU occlusion buffer from simplified occluders**: Battlefield 3 software occlusion (Collin, "Culling the
  Battlefield", GDC 2011); Masked Software Occlusion Culling (Hasselgren, Andersson and Akenine-Möller, HPG 2016);
  Umbra. Godot's buffer is this family (raycast instead of raster).
- **GPU hierarchical Z, two passes**: last frame's visible set draws first, a depth pyramid is built, the rest is
  tested against it (Hill and Collin, "Practical, Dynamic Visibility for Games", GPU Pro 2, 2011; Haar and Aaltonen,
  "GPU-Driven Rendering Pipelines", SIGGRAPH 2015; Karis, Nanite, SIGGRAPH 2021).
- **Terrain horizon occlusion**: a heightfield's horizon seen from the eye hides whatever lies below it (Lloyd and
  Egbert, "Horizon Occlusion Culling for Real-time Rendering of Hierarchical Terrains", IEEE Vis 2002; Downs,
  Möller and Séquin, "Occlusion Horizons for Driving through Urban Scenery", I3D 2001).
- **Conservative occluders**: an occluder must never cover anything visible, so it lies inside the real surface.
  For terrain this means a lower envelope: each coarse vertex at the lowest height of the fine ground it stands
  for, so the coarse surface never rises above the real one.

### Plan

1. **Terrain as occluder (CPU buffer, no new pass).** The terrain quadtree's coarse nodes publish a lower-envelope
   occluder mesh, with cells of about 128 m over the world (about 190 k triangles at 56 km). Only the coarse levels
   take part: near ground hides little at that size. The buffer, its per-instance test and its 9-frame hold are
   Godot's. Raster only, as above.
2. **Instances small enough to cull.** Culling is per instance AABB. Foliage tiles, rock zones and object cells
   past a few km must be split per cell (no merged multimesh spanning a ridge), or a far forest on both sides of a
   crest is drawn whole.
3. **GPU two-pass HZB only if measured.** Do this only if (1) leaves the far side's cost high (for example
   instances behind near rocks or buildings in the city). It is a large RD change (per-instance test and indirect
   draws).

Test: the mountain_ring bench from the basin floor and from a pass, frames with occlusion on and off must match
byte for byte at 1920x1080 with `--fixed-fps`; report draws, primitives and CPU cull time on both.

## Plant and object streaming

### What there is

VegetationField3D streams tiles around the camera to `stream_radius` (200 m; the bench's cover 80 m), each species
to its visibility range, with impostor cells farther out and the grass far colour baked into the ground. Rocks have
a near detail field and a far tier. All of it is placed on CPU workers per tile and kept in memory while in range.
Past the stream radius a forest is only the terrain's colour.

### Established techniques

- **Per-tile placement on demand around the camera**, from rules and maps instead of stored instances: Horizon
  Zero Dawn GPU placement (van Muijden, GDC 2017); Far Cry 5 procedural world (Carrier, GDC 2018); Ghost of
  Tsushima fields (Wohllaib, GDC 2021).
- **Distance bands with cheaper stand-ins**: meshes near, octahedral impostors mid (Brucks, Fortnite, 2018), and
  far forest as a canopy layer of the terrain (height and colour from the stand density), as open-world titles do
  for whole mountain sides.
- **Cells with loading ranges and HLOD** for objects: Unreal World Partition (grid cells, loading range per layer,
  HLOD proxies built per cell), Frostbite/Assassin's Creed streaming by cell priority.
- **Budgets, not radii**: a fixed memory and per-frame placement budget, filled nearest and most visible first.

### Plan

1. **Bands over the ring.** Near: today's tiles. Mid (about 0.3 to 3 km): impostor clusters per 128 m cell, placed
   from the same rules and seeded the same way, so a plant keeps its place when it moves to a nearer band. Far: the
   forest canopy as a terrain layer (height offset and colour from the stand map), so the mountainsides keep
   their woods past the mid band.
2. **Per-tile, cached.** Mid cells are placed on workers on demand and cached by the world cache key (inputs +
   build), so flying back over ground costs nothing.
3. **Objects by cell.** Rocks' far tier and props go into the same 128 m cells with an HLOD per cell for the far
   band, built once and cached.
4. **Budget.** A per-frame placement budget and a memory cap per band, filled by distance and screen size.

Test: the mountain_ring bench with forests and rocks on, flying at 200 m/s: report memory, the worst frame and
placement per frame. Near-field frames must match today's byte for byte.

## Order

Occlusion 1 and 2 first (they need only the terrain quadtree's coarse nodes), then the streaming bands. Each step
gets its own pick before building.
