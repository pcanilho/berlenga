# Partitioned TLAS: top-level builds that cost what changed

Status: design, 6 Dec 2026. Follows [mega-geometry.md](mega-geometry.md), whose cluster BLASes make every moving
plant change each frame; this step stops those changes from rebuilding the whole top level of a 44 km world.

## Problem

Every view builds its TLAS from scratch each frame (`RenderingDevice::acceleration_structure_build_batch()`). Keyed
builds (`TLASBuild::keyed`, the persistent instance slots) already send only the records that changed, but the build
still walks every instance. In a large world the instance count is set by everything traced (the whole cull distance
of terrain cells, rocks, trees, plants), while what changes in a frame is a small part near the camera plus the
animated plants. A full rebuild costs the first; it should cost the second.

## Sources

- Vulkan `VK_NV_partitioned_acceleration_structure`:
  [proposal](https://docs.vulkan.org/features/latest/features/proposals/VK_NV_partitioned_acceleration_structure.html),
  [VkBuildPartitionedAccelerationStructureInfoNV](https://docs.vulkan.org/refpages/latest/refpages/source/VkBuildPartitionedAccelerationStructureInfoNV.html)
  (source and destination "may be the same or different": in-place updates),
  [VkWriteDescriptorSetPartitionedAccelerationStructureNV](https://docs.vulkan.org/refpages/latest/refpages/source/VkWriteDescriptorSetPartitionedAccelerationStructureNV.html),
  [descriptor types](https://docs.vulkan.org/spec/latest/chapters/descriptors.html) ("from the perspective of ray
  tracing shaders, a PTLAS descriptor behaves identically to a conventional top-level acceleration structure
  descriptor", but it is its own descriptor type).
- NVIDIA [vk_partitioned_tlas](https://github.com/nvpro-samples/vk_partitioned_tlas): 170,000 dominoes on 1.2 M
  static objects in a uniform 2D grid of partitions; only moving instances are written. Three update policies:
  rewrite in place (best trace), move movers to the global partition (fastest update), and a mix by distance.
- Microsoft, [DXR clustered geometry and PTLAS preview](https://devblogs.microsoft.com/directx/clas-ptlas-preview/)
  (28 Oct 2026): full TLAS rebuild 2.88 ms against 0.79 ms for a PTLAS update with 4,702 localized writes, trace
  "somewhat slower". The same model is now cross-vendor in DXR (NVIDIA RTX, AMD RX 9000, Intel Arc B).
  `UPDATE_INSTANCE` swaps a BLAS (an LOD change) without touching the transform; `TRANSLATE_PARTITION` moves a
  whole partition, for origin-relative large worlds.

## What the extension gives

- Persistent instance records addressed by a stable `instanceIndex`, each in a partition (or the global partition).
  A build applies only the operations it is given; partitions with written instances rebuild their own structure
  and the top level combines the partitions. Writing an instance with a null BLAS address disables it.
- Operations read from GPU memory (`vkCmdBuildPartitionedAccelerationStructuresNV`): `WRITE_INSTANCE`,
  `UPDATE_INSTANCE`, `WRITE_PARTITION_TRANSLATION`. Capacities (instances, partitions, instances per partition,
  global partition) are fixed at allocation; sizes come from `vkGetPartitionedAccelerationStructuresBuildSizesNV`.
- Global partition: every instance in it is built and traced as if alone; for movers, at some trace cost.
- Bound with descriptor type `VK_DESCRIPTOR_TYPE_PARTITIONED_ACCELERATION_STRUCTURE_NV` (an address in the write's
  pNext); shaders keep `accelerationStructureEXT`.

## The fork's design

Behind `rendering/pathtracing/partitioned_tlas` (on by default where the device has the extension; restart, since
the descriptor layouts change). Off or without the extension, nothing changes.

1. **Every TLAS is partitioned** in that mode. RenderingDevice keeps its TLAS API (`tlas_create`, `tlas_build`,
   `acceleration_structure_build_batch`); the driver allocates a PTLAS for a TLAS, binds it with the partitioned
   descriptor type (acceleration structure bindings in every descriptor set layout take that type) and builds it
   from write operations. Callers above RenderingDevice (path tracer, fog shadows, decals) are unchanged.
2. **Keys are instance indices.** A keyed build writes only its changed keys, `instanceIndex` = key, and disables
   removed keys with a null BLAS. A non-keyed build writes every instance at its record position (the same index a
   regular TLAS gives it) and disables the positions the previous build used past the new count. Appended GPU records
   (tetrahedral cages) are partitioned write records since 6 Dec (see "Cages" below).
3. **Partitions are ground zones sized by count** (20 Dec, see "Zones" below; was fixed 128 m cells). A sparse
   quadtree over the ground plane, leaves of `rendering/pathtracing/partitioned_tlas_zone_size` metres (default 16):
   a zone gets a partition when it holds no more than `partitioned_tlas_partition_instances` (default 1024) and its
   parent holds more, as in NVIDIA's forest demo. Spatially disjoint partitions keep traversal close to a single TLAS
   (the overlap warning in the proposal). Zones past the partition limit share the global partition.
4. **Movers go global.** A key written in two consecutive builds moves to the global partition, so a swaying plant's
   per-frame write does not rebuild its whole cell; after 60 builds without a write it moves back to its cell
   (vk_partitioned_tlas's "move dynamic to global" policy with hysteresis).
5. **BLAS swaps** (a capture's cluster BLAS changing, an LOD swap) on an unmoved instance are `UPDATE_INSTANCE`,
   which keeps the partition's structure.
6. **Large worlds (next).** The path tracer rebases every transform on `trace_origin`; when that moves, every record
   changes. With partition translation the records stay cell-relative and an origin move is one translation write
   per partition.

## As built (6 Dec)

- Driver: `RenderingDeviceDriver::ptlas_*()` (Vulkan only). `ptlas_create()` sizes the structure for the TLAS's max
  instances, `min(maxPartitionCount, 1024)` partitions of `max(max/16, 1024)` instances, and all instances in the global
  partition at worst. Acceleration structure bindings take the partitioned descriptor type in this mode; the instance
  size trait reports the write record (104 bytes), so the tetrahedral cage path (64-byte GPU records) steps aside.
- RenderingDevice (`servers/rendering/rendering_device_ptlas.cpp`): keeps each TLAS's last records on the CPU, encodes
  the candidates, and sends only those that differ. Candidates: every key for non-keyed builds (the path tracer without
  `persistent_instances`), the changed keys for keyed builds, keys that disappeared, users of BLASes built or refit in
  place since the last build (a log of rebuilt BLASes), users of cluster BLAS views (rebuilt every frame), and global
  instances quiet for 60 builds. A record that differs only in BLAS and hit group goes as `UPDATE_INSTANCE`. No
  record changed: the build is skipped.
- From empty (first build, after BLAS storage moved, or when a TLAS fell behind the rebuilt log): every index is
  written, unused ones disabled, since the spec doesn't say what an unwritten index holds.

## Next

- PC measurement against the regular TLAS on the landscape and bamboo realtime runs (TLAS build time in the GPU
  profile, trace time, memory).
- Partition translation for the trace origin (step 6).
- Cage records in the partitioned layout.

## Streaming cells and BLAS prewarm (6 Dec)

On the stack branch only: main has no streaming cells, so the 20 Dec port to main left this part out.

Sources: DirectX CLAS/PTLAS preview (Microsoft, Oct 2026): group spatially coherent instances so an untouched group
keeps its build; movers in the global partition; overlapping partition bounds hurt traversal. Unreal's ray tracing
guide (5.x): BLAS work is capped per frame (r.RayTracing.DynamicGeometry.MaxUpdatePrimitivesPerFrame), static
geometry builds on first use.

- `RenderingServer.instance_set_streaming_cell(instance, cell_id)` (-1 none): instances of one streaming cell share a
  partition of their own (`AccelerationStructureInstance::partition_group`, carried through RTInstanceArrays.groups and
  persistent slots). Loading, unloading or editing a cell rebuilds that partition only. The partition is freed when its
  last instance leaves; a full one sends the rest to the global partition. A cell change rewrites the record.
- Prewarm: scene cull lists static meshes hidden by their visibility range or parent that show within
  `rendering/pathtracing/blas_prewarm_margin` (32 m) of the camera, or that a streamer flags with
  `instance_set_rt_prewarm`. RTTlasBuilder::prewarm_instances plans and applies each as if shown, keeps the BLAS work
  and drops its TLAS entries, under `blas_prewarm_triangle_budget` (524288 triangles a frame).
- Bench docs/bench/blas_prewarm (--streaming-cells, --flag, --trace). Lavapipe: the builds move 32 frames ahead of the
  switch, split over frames by the budget; stills with and without streaming cells are identical.

## Partition translation (6 Dec)

VK_NV_partitioned_acceleration_structure's partition translation (`enablePartitionTranslation`,
`VK_PARTITIONED_ACCELERATION_STRUCTURE_OP_TYPE_WRITE_PARTITION_TRANSLATION_NV`): instance records are stored
relative to their partition and each partition is placed by a translation, "to aid in large world support". Here:

- `RD::TLASBuild::origin` is the caller's floating origin (the path tracer's trace origin, which moves every ~48 m of
  travel on its 64 m grid). Records hold `(transform + origin) - partition origin` (a ground cell's corner; a streaming
  cell's corner under its first instance; the global partition re-bases past 1024 m), translations `partition origin -
  origin`. A new origin rewrites one translation per partition and no instance record.
- The persistent instance slots no longer reset on a new origin: their RD transforms shift by the difference in place
  (no re-planning) and the TLAS gets them all again, which a partitioned TLAS finds unchanged.
- Double-precision builds keep records exact; single-precision ones may still rewrite records whose float sums round
  differently far from the world origin.

## Cages in partitioned mode (6 Dec)

Before this, the instance size trait (104 bytes) turned the cage GPU records off, and moving cages fell back to one
CPU instance per tet at rest: more instances than far-rest and no sway. Now:

- `tet_cage_transforms.glsl` writes Vulkan's `VkPartitionedAccelerationStructureWriteInstanceDataNV` (26 words) when
  `record_words` is 26: instance index = key base + record, the global partition, no explicit box.
- The pass runs in `build_acceleration_structures()`, once the CPU's keys are known: the block's keys start at
  `instances.size()`, which is also `rt_cage_records.z` (gl_InstanceID of a partitioned instance is its instanceIndex).
- `_ptlas_write()` copies the block behind the CPU's write records in the same staging block (one write command),
  lets go of CPU keys the block now covers, and disables keys the last block held that nothing writes now
  (`PTLASState::gpu_first/gpu_count`). While a block exists the global partition follows the build origin exactly
  (rebase distance 0), so the GPU's origin-relative transforms need no translation of their own.
- Cage tets move every frame, so they lived in the global partition, as the movers do (20 Dec: their own zones, see "Zones").
- `acceleration_structure_instance_encode()` writes a partitioned record in this mode (the cage table reads the BLAS
  address from the record's last 8 bytes in both layouts).
- Unverified on hardware (lavapipe lacks the extension; the regular path is unchanged there, cage stills equal within
  run-to-run noise). 4090 check: cages bench with PTLAS on, mode cage vs full, frame diff and time.


## Zones (20 Dec, after NVIDIA's forest demo)

Source: nvpro-samples/vk_forest_ray_tracing (2c1831f8, Apache 2.0), `forest_3_register_plants.comp.glsl` and
`scene_shaderio.h` (`ZONES_*`), with the forest blog (NVIDIA-RTX/Whitepapers `blogs_demos/forest_blog`, 17 Dec 2026).
The demo sorts 60 million plants into a quadtree of zones (10 levels, 512 x 512 leaves) every frame on the GPU: a zone
gets a partition when it holds at most 1024 instances (or is a leaf) and its parent holds more. Partition sizes then
follow density: a dense meadow gets small partitions, so one change rebuilds ~1000 instances; empty hills get one large
one, so the top level stays small. Fixed cells do neither: a 128 m cell of grass rows held tens of thousands (past
the partition limit into the global partition), a 128 m cell of one rock a partition of one.

- `servers/rendering/rendering_device_ptlas_zones.h` (`PTLASZones`): sparse hashed quadtree (12 levels), counts per
  node, owners (the zones holding partitions) cut the tree. The demo rebuilds its zones every frame and rewrites every
  record anyway; the fork's CPU instances stay put between builds and a partition change rewrites its instances, so
  owners change with hysteresis: new owners take the demo's rule (highest zone at most the target, holding no other
  owner), an owner splits past twice the target, owners merge into a parent once it holds at most half. A split or
  merge rewrites the instances of the partitions it let go, nothing else (`PTLASState::last_moved`).
- Movers still go to the global partition (the demo has no CPU movers to compare with; vk_partitioned_tlas
  recommends it). A full partition leaves the rest of its zone in the global partition, counted, retried when quiet.
- GPU-written records (cages, instanced MultiMesh copies, grass rest tiles) no longer all sit in the global
  partition: before the record passes, `RD::acceleration_structure_tlas_place_gpu_records()` places each job (its
  centre and record count) by the demo's rule, every frame, and the job writes its partition into its records
  (`Job.partition`, the old pad word). Zones keep their partition from frame to frame. Their partitions follow the
  build origin (records stay relative to it), so they need no re-base.
- Checks: doctest `[PTLASZones]` (the cut stays whole under random moves, split and merge counts, hysteresis, the
  demo rule); `BERLENGA_PTLAS_VALIDATE=1` in dev builds checks every build's key lists and zones. Lavapipe has no
  PTLAS: off-path stills only. 4090 lines: fork/pc-jobs/next-batch-ptlas.md.

Next (phase B): the GPU records still go out every frame, so their partitions rebuild every frame. Persistent keys
per job and a GPU pass that writes only the rows that changed (the demo writes only plants whose state changed) would
leave still grass partitions alone. Needs the GPU to write the build's write count (indirect build).
