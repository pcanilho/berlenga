# Frame setup: material updates (22 Dec 2026)

The landscape bench's closing valley view spends 14 ms a frame on the 4090 in frame setup
(`RenderingServer.get_frame_setup_time_cpu()`), in raster and path traced alike. Neither the shadow, culling nor
TLAS work of the viewports is in that figure.

## What it was

`BERLENGA_FRAME_CPU_STATS=N` splits a frame's CPU time. The same view on lavapipe with 3D drawing off (the setup
runs the same): 36-41 ms of setup, 97% of it queued material updates. About 1,000 materials, nearly all plants,
made their uniform sets again every frame, and each one marked the instances drawn with it dirty.

Three grass fields (grass, turf, undercoat) publish their trample map to the shader global `grass_trample_map` in
turn, every frame. Each set differs from the one before it, so each requeued all 969 materials that read the name,
although the last field's map, the same as last frame, is what every material ended up with. The path tracer's cached
texture indices of those materials were dropped as well. Another 500 `material_set_param` calls a frame set the
value the material had.

## What engines do

- Unreal: `r.DeferUniformExpressionCaching` is on by default. "Deferring updates is more efficient because multiple
  SetVectorParameterValue calls in a frame will only result in one update"
  (https://indxzero.github.io/ue544cvarwiki/articles/r.deferuniformexpressioncaching).
- Unity's SRP Batcher keeps material data on the GPU: "If the Material content does not change, there is no need to
  set up and upload the buffer to the GPU"
  (https://unity.com/blog/engine-platform/srp-batcher-speed-up-your-rendering).

No newer (2025-26) source describes a different approach.

## What is built

- A set or override of a global texture only marks the name. Before the queued materials are built, each marked name is
  settled once, and its materials are requeued only if the texture is not the one they were built with
  (`MaterialStorage::_apply_global_textures()`).
- `material_set_param` with the value and type the material has returns early. The renderer keeps
  its own (copy on write) copy of an array: scripts share theirs, so one changed in place and set again used to compare
  equal to itself, and the path tracer kept the old values.
- A global texture removed and added again in one frame lists its materials again (they kept the old texture before).
- Freeing an instance settles only that instance (`RendererSceneCull::free()`). It used to update every dirty instance,
  material and MultiMesh. With several grass fields publishing the bend map in turn and tiles dropped behind a walking
  camera, each free applied whichever map was set at that moment: about 1,700 materials rebuilt a frame.

## Checks

- `docs/bench/material_updates`: what is on screen after each kind of change, raster and path traced (`--pt`).
- Its last frames set one texture from three publishers, free an instance after each, and set every parameter unchanged;
  `tools/material_updates_gate.py` (Precheck) fails if any material is rebuilt in them.

## Result

The same view on lavapipe with 3D drawing off, terrain virtual texture off, settled, means of 20 frames:

| | before | after |
|---|---|---|
| frame setup | 41.2 ms | 0.86 ms |
| of which material updates | 35.5-40.7 ms | 0.67 ms |
| materials updated a frame | about 1,000 | 27 |
| uniform sets made again a frame | about 1,000 | 0 |

What is left are the few water and particle materials whose time parameters do change each frame. The 4090's gain is
not measured yet (its 14 ms came from a build whose terrain material did not compile).

Walking through the large valley at 4 m/s, lavapipe with GPU work skipped, medians of blocks of 20 frames, about 240
frames before and 1,720 after (24 Dec 2026). A slower frame also walks further, so it drops more tiles:

| ms a frame | before | after |
|---|---|---|
| scene updates | 122 | 24 |
| drawing, processor side | 136 | 66 |
| materials requeued a frame while walking | about 1,800 | 0 |
