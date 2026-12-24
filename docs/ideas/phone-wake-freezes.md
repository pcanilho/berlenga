# Physics nodes that wake without a freeze

A phone scene that wakes and frees its parts as the player moves (a harbour with nine physics stops, two to four awake)
had a steady physics cost that fits a phone, and freezes that don't fit anything: 0.7 s for a liquid, 0.7 s for sand,
over 3 s for hair with a cloak. All of it was work done once, on the main thread, in the frame the scene woke.

## What others do

- Unreal Engine: [PSO precaching](https://dev.epicgames.com/documentation/en-us/unreal-engine/pso-precaching-for-unreal-engine)
  starts a component's pipelines on worker threads when the component loads, and leaves the component out of the picture
  until they are ready. Epic's [write-up](https://www.unrealengine.com/en-US/tech-blog/game-engines-and-shader-stuttering-unreal-engines-solution-to-the-problem)
  names compute shaders made at first use as one of the remaining causes of stutter.
- Godot: ubershaders and pipelines compiled while a scene loads, and the export's shader baker, but only for shaders that
  go through `ShaderRD`. The physics module's compute shaders were GLSL strings compiled where they were used, so nothing
  cached them: not in memory, on disk or in an export.
- Jolt Physics: a soft body finds the shapes near it once an update
  ([`SoftBodyMotionProperties::DetermineCollidingShapes`](https://jrouwe.github.io/JoltPhysics/class_soft_body_motion_properties.html)),
  not once a point, and soft bodies are updated as jobs.

## What was built

**Compute kits** (`servers/rendering/renderer_rd/compute_kit_rd.h`). A static list of named compute passes with one
`ShaderRD` each. `start()` compiles them on worker threads, `is_ready()` and `when_ready()` ask without waiting, `wait()`
waits. Being `ShaderRD`, they are in the disk cache, the export's baked shaders and the offline variant check. Every node
of a kind shares one set. Used by liquids and sand (23 passes), their drawing (6), strand hair and skinned cloth.

**Started when the scene is read.** `SceneState::add_type_callback()` calls back when a scene file that names a node type
is loaded, so the compile starts on the loading thread's time, seconds before the first such node is made.

**Not drawn until ready.** A liquid whose passes are still compiling waits, unsimulated, and starts when they are done.
At a fixed frame rate (movie recording, tests) it is waited for, so every run has the same frames.

**Fire** kept its 120 pipelines only while a Flow node lived; a scene freed and loaded again rebuilt them. They now stay
until the engine closes.

**Hair cards** are baked on a worker thread and kept by what the groom holds, not by which object it is, so a groom that
is loaded again finds its cards.

**Reading meshes back.** Buoyancy, water pushers and debris flows asked a collision shape for its debug mesh to get its
size. That uploads a mesh, and with `debug_fill` reads it back, which waits for every frame the graphics card has
queued. `Shape3D::get_debug_bounds()` takes the same bounds from the shape's lines; for all nine shape types the two
agree to 0.00002 m. The skinned cloth read its source mesh three times a build, now once. A mesh that code makes and hands on (a soft body
reads its own three times: the script, the physics server and the drawing) is answered from the arrays it was made
from: `MeshStorage` keeps those of the last 4 frames, 4 MB at most, shared and not copied, and drops one as soon as it
is written to.

**The water's shader features** are remembered in a small file; a worker thread writes it now.

**Freeing a scene whose pipelines still compile.** Freeing a shader waited for all its queued pipelines, and the waiting
thread compiled them itself, only to delete them. The ones that have not begun are now dropped
(`PipelineHashMapRD::clear_pipelines()`).

**Soft bodies** (`SoftBody3D` on the processor): workers solve their own constraints while the rigid bodies step, and
the collision pass follows, against that step's poses as before. It asks once per body which shapes are near; each
point then tests those only, and is pushed out of the one it is deepest in (it was the first one the query happened to
return).

## Proof

The harbour demo, the frame a stop wakes or is freed, ms. Cloud processor, lavapipe, Mobile, fixed frame rate unless
said. Lavapipe draws on the processor, so waits for the graphics card are longer than a phone's.

| | before | after |
|---|---|---|
| aqueduct: water, sand | 721, 719 | 5 for both |
| giant: hair, free frame rate | 780 | 193 |
| giant: hair, fixed frame rate (the bake is waited for) | 2416 | 357 |
| giant: cloak | 1290 | 1280: still one wait for the frames under way (9 where its mesh was made in the last 4 frames) |
| beacon: fire, second wake | 156 | 27 |
| quay, cargo: floating bodies | 45 to 160 | under 25 |
| fenders | 45 to 80 | 8 |
| freeing a stop | 750 to 3570 | 2 to 7 |
| physics step with six soft bodies awake (headless, quiet) | 3.4 | 2.4 |

Counts at default settings, Mobile and Forward+ alike:

```
compute kits: compiled 30, on_workers 30, reused 2, waits 0, wait_ms 0
hair cards:   baked 1, on_workers 1 (free frame rate; 0 at a fixed one, where the bake is waited for)
flow:         pipelines_built 20, pipelines_reused 20 (after the second wake)
soft bodies:  bodies 9090, on_workers 9090, points 1490760, points_tested 1299870, colliders 10613 (one lap)
```

30 of 30 passes are the scene's liquid, sand, liquid drawing, hair and cloak. The points not tested are pinned ones. The fenders' wake reads 18 meshes: `MESH_READS from_recent=18 waited=0`.

What turns it off by itself: with GPU PhysX the liquids and sand do not use these passes, so none are compiled for
them; soft bodies with fewer than 64 points together are solved on the main thread; at a fixed frame rate a pass that is
not ready is waited for (counted in `waits`); headless has no compute.

## Left

- The skinned cloth's one read of its source mesh still waits for the graphics card: one frame, once per wake.
- A liquid made by script, not by a scene file, starts compiling when it is made and stands still until then. A loading
  screen can wait for `PhysX.get_compute_kit_counts().pending` to reach 0.
- Street water, ground ripples, the ocean and the screen effects still compile their compute shaders at first use. They
  can move to a kit one by one.
