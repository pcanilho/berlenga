# Animated crowds on MultiMesh (Mobile first)

Issue #660. Research note, 22 Dec 2026, written before the code. Draw hundreds of animated characters or creatures on
the Mobile renderer as one MultiMesh per mesh LOD instead of one skinned `MeshInstance3D` each.

## The problem

A skinned `MeshInstance3D` costs a `Skeleton3D` update on the CPU, its own compute skinning dispatch (a skinned copy of
its vertices) and its own draw calls per pass. Fine for tens of characters on a phone, not for a few hundred: swarms,
flocks, armies, stands. A MultiMesh draws them in one call per surface and LOD band, but has no animation.

## Latest first (checked 22 Dec 2026)

- **Unreal Engine 5.7-5.9, Instanced Skinned Mesh Component (ISKM) + AnimBank / AnimSequenceTransformProvider.**
  Epic's current crowd path: instances of one skinned mesh, bone transforms written on the GPU by a "transform
  provider" (AnimBank for baked sequences; `UAnimSequenceTransformProviderDataInstance` in 5.9 keeps per-track play
  rate, loop mode, layer weight, position and blend spaces), then skinned per instance. Epic recommends Mass + ISKM +
  AnimSequenceTransformProvider from 5.8, with hand-off from "dehydrated" ISKM instances to full skeletal mesh actors
  near the camera. ISKM has no anim blueprints; 5.8 forum notes said no blending yet. Sources: Epic forum threads
  "AnimBank and Instanced Skinned Mesh Component" (2026) and "AnimBank & InstancedSkinnedMeshComponent" (Nov 2025),
  UE 5.9 API page for `UAnimSequenceTransformProviderDataInstance`.
- **Vertex animation textures (VAT) are still what shipped crowds use in UE.** 80.lv, 10 June 2026 ("6,000 agents on
  one game thread", Houdini VAT + HISM): 6,072 spectators, game thread 0.66 ms vs 34.15 ms, draw 0.74 vs 16.22 ms,
  276 vs 21,369 draw calls, against skeletal mesh actors (RTX 3070). Unreal's AnimToTexture plugin bakes vertex or
  bone mode; users report 8-bit textures step visibly, 16-bit float is the fix.
- **Godot community:** OpenVAT for Godot (2025-2026, VAT on MultiMeshInstance3D); the "Animating thousands of fish"
  docs page (vertex shader sway, no skeleton).
- **Unity:** Animation Instancing (Unity's own, for mobile): bone matrices baked in an RGBAHalf texture, 4 texels per
  bone per frame; iPhone 6, 900 characters at 30 fps vs about 150 skinned, 800 characters in about 50 draw calls. No
  transitions or layers. Entities Graphics skins from per-entity bone buffers.
- **Background:** Dudash, "Animated Crowd Rendering", GPU Gems 3 ch. 2 (2007): bone matrices of every frame in one
  texture (3 texels per bone), per-instance animation offset and frame, instanced draws, CPU LOD per instance; 9,547
  characters in 160 draw calls.

## Which form, and why

| | Vertex animation texture | Bone animation (baked skin matrices) |
|---|---|---|
| Data | every vertex, every frame (position + normal) | every bone, every frame |
| Size, 5,000 vertices, 30 bones, 300 frames | 5,000 x 300 x 2 x 8 B = 24 MB per LOD | 30 x 300 x 48 B = 0.43 MB for all LODs |
| Mesh LODs | one bake per LOD | shared: LODs keep the bone weights |
| Blend two clips | blend positions (fine) | blend matrices (fine at a shared phase) |
| Hand over to a live skeleton | needs the skeleton anyway | same bones, same matrices |
| Vertex cost | 2 fetches | 4 bones x 3 rows |

Bone animation wins on memory, LODs and hand-over, which the issue asks for; VAT only wins where there is no skeleton
(cloth, destruction), and that stays a material-level technique.

Where the bones are sampled: Unity and GPU Gems sample the texture in the vertex shader (per vertex: 4 bones x 2 frames
x 2 clips x 3 rows = 48 fetches with frame and clip blending, repeated in every shadow pass). Unreal's ISKM samples once
per bone per instance in a transform provider pass and skins from the result. We take Unreal's split:

1. **Provider pass (compute, once per frame):** per bone of every instance, read the instance's clip, rate, offset and
   blend, sample each clip on a curve through its four nearest baked frames, blend, multiply by the placement, write the bone's record.
2. **Skinning:** the records are this fork's MultiMesh instance bones (`bones_per_instance`, docs/ideas/
   multimesh-instance-bones.md): the Forward+ and Mobile vertex shaders already skin from them (the `particle_trails`
   variant, 4 weights), every pass, every LOD. Per-record culling, LOD bands and range fades on Mobile
   (mobile-multimesh-culling.md) already cull per drawn instance by its first record; the path tracer already captures
   and refits instance bones.

So the only new GPU code is the provider pass; everything downstream is shared and already tested.

## Design

- `BakedBoneAnimation` (resource): `bake(mesh_instance, player, clips, fps = 60)` seeks the `AnimationPlayer` to every
  frame and stores the skin matrix of every skin bind in the mesh's space (mesh instance^-1 x skeleton x bone global
  pose x bind pose, the matrix Godot's skinning applies), so a live skeleton and the baked frame match exactly. Looping
  clips take round(length x fps) frames over [0, length) and wrap; held clips one more. Float32, three rows per bone
  (precision: half floats step at about 1 mm at 2 m and worse with root offsets; the data is small anyway).
  Bounds: per skin bind, the box of the vertices it moves; the union of every frame's transformed boxes bounds every
  pose (a skinned vertex lies in the hull of its binds' transforms).
- `RenderingServer.multimesh_set_baked_animation(multimesh, bone_count, frames, clips, bounds)`,
  `multimesh_set_animated_instances(multimesh, data)` (24 floats each: placement, colour, custom data, playback),
  `multimesh_set_animation_time/speed`, `multimesh_get_animation_time`.
- Playback per instance: clip, rate, offset (seconds) and a blend weight to a second clip. Phase =
  (time x rate + offset) / length of the first clip; the second clip plays on the same normalised phase (Unreal's sync
  groups: walk and run keep their feet together).
- Time: the MultiMesh's animation clock advances by the render frame step x speed, so Movie Maker and `--fixed-fps`
  runs are exact, and a game can set it (pause, slow motion).
- The pass runs once per frame before culling, only for MultiMeshes whose clock moved or whose instances changed; a
  paused crowd costs nothing. It writes the current motion-vector half, so TAA, DLSS and FSR see real bone motion.
- `MultiMesh` scene API: `baked_animation`, `set_animated_instance_count()`, `set_animated_instance()` (and colour,
  custom data, transform), `animation_time`, `animation_speed`, `get_animated_instance_clip_time()` for hand-over.
- Materials: `use_particle_trails` (as for every instance-bone MultiMesh).
- Hand-over (hero LOD): play the same clip on a live skeleton at `get_animated_instance_clip_time()` and move the
  instance out of the crowd (zero scale or a smaller `visible_instance_count`); at baked frames the two poses are the
  same matrices.

## Not in this step

- Skipping off-screen instances in the provider pass (done since: "Posed only when it shows").
- More than 4 weights per vertex (the instance-bone shader path reads 4).

## Built (22 Dec)

- `servers/rendering/renderer_rd/shaders/multimesh_animation.glsl`: the provider pass, one thread per bone of every
  instance. `MeshStorage::_update_animated_multimeshes()` runs it from `update_dirty_resources()`, once per frame, in
  one compute list for every animated MultiMesh whose clock moved or whose instances changed.
- `BakedBoneAnimation` (scene/resources), the `MultiMesh` API above and five `RenderingServer` calls. Float32, 12 floats per bone per frame.
- Snag found on the way: the Mobile per-record GPU cull skipped every `particle_trails` surface, so instance-bone
  MultiMeshes (crowds, rigged plants) drew every instance at one LOD in every shadow view. Forward+ already culled them
  per instance. The Mobile cull now takes them too (particle systems stay out), and both renderers grow the culled box
  by the most a baked pose reaches past the mesh's box placed by the first bone (measured from the bake's bounds and
  that bone's matrices), since that bone moves with the animation.

- The box grows in the record's own space, so a scaled figure's margin scales with it. Forward+'s per-cluster cull is
  skipped for instance bones: its cluster spheres and backface cones are the rest pose's.
- Ping-pong clips are baked forward then backward and wrap like any loop. The bake uses no blend times, method calls or
  audio of the player, and leaves it as it found it.

## Between baked frames (23 Dec)

Blending two baked bone matrices in a straight line cuts the corner of every arc between them. From inside the crowd that
missed the bench's 40 dB bar at 30 frames a second (36.59 dB on Compatibility). No published rate or error for baked
crowds turned up: the 2025 paper on [GPU crowd animation](https://arxiv.org/html/2505.06703v1) gives neither, nor did a search on
Unreal's AnimBank. The usual curve for sampled animation is
[Catmull-Rom](https://nfrechette.github.io/2016/12/10/anim_compression_curve_fitting), a cubic through four samples.

Skinned vertex error against the same clip baked 16 times finer, looping off, scaled to a 1.75 m model (Khronos sample
models Fox, CesiumMan, BrainStem), rms / 99th percentile in mm:

| clip | 30 fps linear | 30 fps curve | 60 fps linear | 60 fps curve |
|---|---|---|---|---|
| Fox walk | 2.66 / 12.19 | 1.97 / 8.54 | 0.97 / 4.83 | 0.71 / 3.23 |
| Fox run | 1.79 / 7.45 | 1.30 / 5.18 | 0.76 / 3.53 | 0.55 / 2.44 |
| Fox survey | 0.09 / 0.31 | 0.06 / 0.21 | 0.03 / 0.09 | 0.02 / 0.08 |
| CesiumMan | 0.56 / 2.41 | 0.38 / 1.56 | 0.20 / 0.89 | 0.16 / 0.69 |
| BrainStem | 6.73 / 25.26 | 3.29 / 12.84 | 2.08 / 8.31 | 1.29 / 4.94 |

The worst vertex improves in each of these too, so overshoot on abrupt keys is not a problem. Neither half is enough alone:
the curve at 30 still misses the bar in some close-ups (35.25 dB), so the default rate is now 60 as well. That is 48 bytes
per bone and frame: 173 KB for each second of a 60-bone clip. The curve reads four frames a bone instead of two; its cost
is within the noise of the runs below. The bake boxes the curve's midpoints into its bounds.

## Compatibility (23 Dec)

OpenGL ES 3.0 and WebGL 2 have no compute shaders and no storage buffers, so instance bones as Forward+ and Mobile have
them do not exist there. What ships on that hardware, latest first:

- Babylon.js 9 (2026), `BakedVertexAnimationManager`: skin matrices per frame in a float texture (four texels a bone,
  a row a frame), a per-instance vec4 (first frame, last frame, offset, rate), and the vertex shader fetches its bones
  for the nearest frame. No blend between frames or clips. ([shader source](https://www.npmjs.com/package/@babylonjs/core), `Shaders/ShadersInclude/bakedVertexAnimation`)
- luma.gl's [animated crowds](https://luma.gl/docs/api-reference/gltf/gltf-animated-crowd): baked clips sampled in the
  vertex shader, on WebGPU and WebGL 2.
- three.js, [InstancedMesh2](https://www.npmjs.com/package/@three.ez/instanced-mesh): one texture with the current bones
  of every instance; the vertex shader reads its own.
- GPU Gems 3, ch. 2 (2007): the texture both descend from.

Sampling the clips per vertex costs 12 fetches a bone when two frames and two clips blend, 48 a vertex with four
weights. So the pose is computed once per bone, as in the compute pass, and the vertex shader fetches the three rows of
each of its four bones:

- `drivers/gles3/shaders/multimesh_animation.glsl`: one point per bone (`gl_VertexID`), drawn instanced, captured with
  transform feedback, the way this renderer already skins skeletons and simulates particles. It samples clips, frames
  and the blend as the compute pass does. The baked frames are a float texture; each instance carries its two clips.
- The captured matrices go from the feedback buffer to a float texture with a pixel unpack buffer, all on the GPU. They
  land in the MultiMesh's own record buffer, which nothing else reads there.
- `scene.glsl` has a `USE_INSTANCE_BONES` specialization that skins before the instance's placement. Its texture units
  sit past the fragment stage's (ES 3.0 has 32 in all, 16 for fragments), so materials lose none.
- With motion vectors, a second bones texture and instance buffer keep the last frame.
- Snag: a mesh's bones were read with the four-weight stride on eight-weight surfaces. Fixed; the first four count.
- Snag: with `far_cascades_every_other_frame` (on by default) this renderer still cleared the whole directional atlas
  each frame, so the far cascades' shadows vanished on every other frame, for every caster. Each cascade now clears its
  own part when it is drawn.

### Culling and LOD per figure

A MultiMesh is one object to this renderer: drawn whole, at the LOD of its nearest point, in the camera and in every
shadow cascade. With 1,024 figures that cost more than separate skeletons, which are culled one by one. What ships
without a compute cull, latest first:

- three.js [InstancedMesh2](https://agargaro.github.io/instanced-mesh/getting-started/00-introduction): the CPU tests
  each instance against the frustum, and a per-instance attribute lists the visible indices, with LOD and a shadow LOD.
  Its [author](https://discourse.threejs.org/t/ideas-on-performing-fast-per-instance-frustum-culling-on-instancedmesh/85156)
  (2025) dropped reordering the instance data for that index list; another user there measured 5-10% CPU for the rebuild
  and no gain at all from rejecting instances in the shader.
- Unity's [BatchRendererGroup](https://unity.com/en/blog/engine-platform/batchrenderergroup-sample-high-frame-rate-on-budget-devices)
  (2023, OpenGL ES 3.0 phones): the culling job writes a list of visible instance indices per draw, and the shader reads
  the instance through it.

So `_cull_crowd()` tests every figure's box (its placement of the bake's bounds), `_add_crowd_bands()` groups the visible
ones by LOD and `_upload_crowds()` streams the list:

- The bones texture holds placement x skin, so a list entry is the figure's index plus its color and custom data, 20
  bytes. One draw per LOD; OpenGL ES 3.0 has no base instance, so the attribute pointers start at the band's first entry.
- A directional cascade culls figures against the planes the scene cull tested the node with (the cascade's box and the
  light culler's, which drop casters whose shadow can't reach the view). The projection's own planes alone let through about
  three times as many figures. Other lights use their projection's planes.
- A figure scaled to zero (handed over to a live skeleton) is not drawn.
- The last frame's bones texture holds the last placement too, so motion vectors need no second instance buffer.
  Not run: this renderer's motion vector variant doesn't compile yet (#692).

Match against skeletons, llvmpipe, 640x360: 9 figures 52.93 dB, 50% walk to run blend 42.81 dB, 256 figures 46.51 dB,
from inside a 256-figure crowd 41.56 and 46.51 dB (two moments). Tightening the shadow cull changed no pixel.

1,024 figures, every one animating, median frame over 20 frames after a 2 s warm-up, two runs (llvmpipe does the vertex work
on the CPU, so read the times as relative):

| camera | mode | frame | GPU | triangles | draw calls |
|---|---|---|---|---|---|
| in front | animated MultiMesh | 160-178 ms | 142-157 ms | 0.75 M | 14 |
| in front | Skeleton3D each | 205-267 ms | 135-156 ms | 0.73-0.74 M | 2,210 |
| in front | unanimated MultiMesh | 309-326 ms | 284-287 ms | 2.49 M | 7 |
| in the crowd (`--inside`) | animated MultiMesh | 181-199 ms | 173-176 ms | 1.10 M | 14 |
| in the crowd (`--inside`) | Skeleton3D each | 201-221 ms | 148-158 ms | 1.03 M | 1,149 |
| in the crowd (`--inside`) | unanimated MultiMesh | 493-544 ms | 460-490 ms | 6.64 M | 8 |

GPU time is on par with separate skeletons here, a little above from inside the crowd; the frame gain is the draw calls and
skeleton updates, and from inside it is small. On a graphics card the gap is far wider, below.

Not run in a browser yet.

## Path tracing (23 Dec)

Crowds animate there: the material's `use_particle_trails` makes every surface a captured one, which reads the records
from the GPU whatever `multimesh_merged_blas_max_triangles` says. Against path-traced skeletons (lavapipe, 640x360, 4
samples): 9 figures 55.60 dB, 256 figures 47.14 dB. A playing crowd's still equals the same clock frozen (59.49 dB).

## Root motion (23 Dec)

A walk that carries the character keeps its feet planted; an in-place walk slides unless the game matches its speed.
Checked first, latest first:

- Unity 7 (2026), `ClipSampler`: [SampleRootMotion](https://docs.unity.com/en-us/engine/7000.0/script-reference/unity/animations/clipsampler/samplerootmotion)
  gives the root's move from the timer's previous time to its current one, relative to the character and with the whole
  cycles crossed; `SampleExtractingRootMotion` keeps it out of the pose; clips blend it with the weights of the poses.
- [GPU Animation Entities Pro](https://sniveler-code.gitbook.io/dots/gpu-animation-entities-pro/9.-root-motion) (Unity
  crowds): one rigid transform per baked frame, the frame's difference applied on the CPU, or handed to physics instead.
- Unreal 5.8: nothing on root motion for AnimBank or instanced skinned meshes in its class reference or forum.

So the pose stays on the GPU and the placement on the CPU, where the game needs it for its own movement:

- `bake()` with a `root_motion_track` on the player leaves that bone (or node) where it is, as playback does, and bakes
  per frame the transform M that carries the in-place mesh along the clip: with C the root's parent in the mesh's space,
  R the track and P the pose the root kept, M = C R P^-1 C^-1. It holds whatever the rest rotation, armature scale or
  mesh offset. Each clip stores one frame more, its end: a looping clip's own frames stop one short of it.
- `get_root_motion_delta(clip, from, to)` = M(from)^-1 K^n M(to), K the move of a whole cycle and n the cycles crossed.
- `MultiMesh.apply_root_motion(from, to)` moves every instance with its rate, offset and blend (both clips on one phase,
  as in the pose pass). `get_animated_instance_root_motion()` gives one instance's move to a game with its own movement.

Check: placement by root motion times the in-place matrices equals the bake with the motion left in, within 1e-6 over
every frame of looping, ping-pong and held clips, with the track on a bone and on a node; 40 small steps equal one large
one within 5e-6 (`tests/scene/test_baked_bone_animation.cpp`). 1,024 blended instances take 1.5 ms on the cloud CPU.

## Posed only when it shows (23 Dec)

The pass wrote every bone of every figure every frame: 1,024 figures of 60 bones are 4.9 MB a frame on Mobile, far and
hidden ones included.

What others do (checked 23 Dec 2026):

- Unreal's [update rate optimisation](https://dev.epicgames.com/documentation/unreal-engine/API/Runtime/Engine/FAnimUpdateRateParameters?lang=en-US)
  skips frames by screen size bands or per LOD, with a separate rate for meshes not rendered, and can interpolate the
  skipped ones. Its [budget allocator](https://dev.epicgames.com/documentation/en-us/unreal-engine/animation-budget-allocator-in-unreal-engine)
  fits updates into a time budget (1 ms by default), the nearest first, and no slower than every tenth frame.
- [GPU Animation Entities Pro](https://sniveler-code.gitbook.io/dots/gpu-animation-entities-pro/8.-lods-and-performance-optimization)
  (Unity) halves the rate past one distance and quarters it past another, and stops updating what is out of the frustum.

A distance band knows neither the resolution nor how fast the figure moves: an idle one near the camera could skip more
than a runner far away. Here the test is what shows, as the mesh LOD's is:

- **How far a figure has moved since its last pose, in pixels.** The bake's frames and the box each bone skins give every
  clip's fastest point, at the peak of the curve between frames. That speed x rate x the clock since, plus how far its
  placement moved and turned, is the most any point of it is off by. On screen a metre at depth Z and distance D from the
  eye is up to D / Z^2 as many pixels as one a metre in front of it, taken at the nearest and widest the figure's bounding
  sphere gets. Over `rendering/mesh_lod/lod_change/crowd_pose_threshold_pixels` (0.25) in any view, it is posed. 0 poses
  every figure every frame, and so does the quality ladder's Ultra (mesh LOD quality scale 0).
- **Its shadows too**, which can fall much nearer the camera than the figure. For each shadow light the sphere is swept
  away from the light, wider as it goes, and clipped to the view. The same test runs on what is left of the way, with the
  move stretched as on level ground (up to 10 times) and by how much farther from a lamp the shadow is.
  A wall under a high sun is not in that: a shadow edge moves farther there, on light that is fainter by as much.
- **Out of sight** (neither the sphere nor a swept shadow in the view): every fourth frame at most, and in the frame it
  comes into sight. In a path traced view a figure outside the frustum goes by its distance instead: rays reach it.
- A change of clip, blend, rate, offset, color or custom data poses the figure when next in sight.
- XR views pose every figure: the headset places the eyes after the poses are written.

`MultiMeshPoseSchedule` (servers/rendering/storage) decides on the CPU, on the render thread, for every renderer:
`RendererSceneCull` gives it this frame's cameras before the pass runs. Forward+ and Mobile upload the list of figures and
dispatch only those. With motion vectors the records have two halves that take turns, so a figure posed in one frame is
copied to the other half in the next, unless it is posed again. Compatibility has no storage buffers to scatter to: its
bones texture is a ring of twice as many poses as there are figures, a frame's poses go in next to each other in up to six
copies, and the draw's list of visible figures says where each one's are. A figure whose old pose the ring comes round to is
posed again.

Figures posed a frame, mean over 20 frames of a clock at 60 a second (a third of them walk, run and stand; Mobile and
Compatibility, `--tick=0.01667`), and the bone data written with 60 bones:

| 1,024 figures | Mobile | bytes | Compatibility | bytes |
|---|---|---|---|---|
| before | 1,024 | 4.92 MB | 1,024 | 2.95 MB |
| from the front, 1920x1080 | 811 | 3.89 MB | 830 | 2.39 MB |
| inside the crowd, 1920x1080 | 589 | 2.83 MB | 705 | 2.03 MB |

Forward+ with TAA writes more, for the copies: 777 from the front at 640x360, where Mobile writes 731.

The picture against every figure posed every frame, at the same moment, 640x360:

| | Mobile | Compatibility | Forward+ |
|---|---|---|---|
| from the front | 47.18 dB | 43.10 dB | 57.46 dB, TAA |
| inside the crowd | 78.64 dB | 73.58 dB | 65.98 dB, TAA, camera turning 5 degrees a frame |
| two more crowds, half of the figures moving, a lamp, from the front | 57.71 dB | 53.60 dB | 56.17 dB |
| the same inside | 66.32 dB | 64.46 dB | 67.02 dB |
| all figures turning and walking, camera turning 7 degrees a frame | no pixel differs | no pixel differs | no pixel differs |

Path traced, 256 figures from inside: 58.24 dB, 218 posed a frame.

The first version measured by the distance to the figure alone, with the straight step between frames for the speed. It
posed 757 and 560 at 1080p, but let the lag pass the threshold off the middle of the view and in shadows: the moving
crowds from the front came to 40.50, 37.49 and 39.75 dB. The unit test now moves a figure in small steps around the view, with
and without a low sun or a lamp near its head, and checks every corner of its box and of its shadow on the ground against the threshold.

Time, Mobile, 60 bones, 640x360 on the CPU (lavapipe): GPU work and frame times stay within the spread of the runs.
Picking the figures adds 0.04 to 0.06 ms to the render thread's time. What it saves on a real GPU, and on a phone, is not
measured yet.

## Import option (23 Dec)

Unreal's [AnimBank](https://dev.epicgames.com/documentation/en-us/unreal-engine/python-api/class/AnimBank) (5.8) is an asset
that names a skinned mesh and a list of sequences, built by the editor and read by the instanced component. Here a glTF
import already has both, and already saves meshes and animations to files of their own, so the bake is one more of those:

- Advanced Import Settings, on a skinned mesh's node, `crowd_animation/`: `bake`, `save_path` (`.res`, kept by uid as
  the other saved files), `animation_library` (a file with clips for the same skeleton; else the scene's own),
  `animations` (empty: all but RESET), `fps`, `root_motion_track`.
- It runs after the scene is packed and saved, since it poses the skeleton, and rebakes on every reimport; an open
  scene that plays the file takes the new bake.
- The library is a path, not a resource: in a fresh checkout its own 3D file may not be imported yet, and a resource that
  can't load would lose every setting of the file. The bake imports it first when it is missing. When only the library's
  file changes, reimport the baked one by hand.
- A clip that doesn't exist or no save path is an import error for the bake alone: the scene still imports.

Check (headless editor import of a glTF): the file equals a bake by script from the imported scene within 3e-7, with
the scene's clips, with root motion and with an external library; a reimport gives the same bytes and the same uid.

## Results (bench `docs/bench/crowds`, CPU Vulkan (lavapipe), 640x360, sun with 4 shadow splits)

A nine-bone, 1.75 m figure with three looping clips (walk 1.0 s, run 0.64 s, idle 2.4 s): 242 baked frames, 26,136
floats (105 KB), baked in 2-10 ms.

(23 Dec: the figures were wound inside out until now. The match and cost tables are retaken with the fixed mesh; the TAA
and cull count lines below are from before, and so is the rest pose row.)

Match against one `Skeleton3D` + `AnimationPlayer` per figure, clocks frozen at 0.417 s (inside the crowd: 1.0 s
and 0.5 s), PSNR of the frame:

| | Mobile | Forward+ |
|---|---|---|
| 9 figures | 57.05 dB | 55.77 dB |
| 9 figures, walk blended 50% to run | 46.85 dB | 46.82 dB |
| 256 figures | 46.16 dB | 45.65 dB |
| 256 figures, camera inside the crowd | 45.69, 52.60 dB | 43.64, 47.89 dB |
| rest pose (unanimated MultiMesh) against the same reference | 30.07 dB | |

- Forward+ with TAA, frozen: 53.42 dB against skeletons with TAA. While walking, TAA on vs off changes the crowd's frame
  as much as it changes the skeletons' (36.72 dB vs 36.97 dB), so the bone motion vectors behave like Godot's own.
- Clock: 40 frames at `--fixed-fps 30` put the crowd at exactly 1.3333 s.
- Per-instance cull on Mobile (`BERLENGA_MM_CULL_STATS=1`, 256 figures): 5 jobs, 1,268 of 1,280 instance-views drawn
  over three LOD bands, the same as the unanimated MultiMesh of the same figures.

Cost, every figure animating, over 20 frames after a 2 s warm-up, one run (lavapipe runs the GPU work on the CPU, so read the
times as relative). Frame is the median time from one frame to the next, with everything in it:

| renderer | figures | mode | render CPU | GPU | frame | draw calls |
|---|---|---|---|---|---|---|
| Mobile | 256 | unanimated MultiMesh | 0.32 ms | 115 ms | 128 ms | 2 |
| Mobile | 256 | animated MultiMesh | 0.36 ms | 131 ms | 134 ms | 2 |
| Mobile | 256 | Skeleton3D each | 1.78 ms | 116 ms | 125 ms | 257 |
| Mobile | 1,024 | unanimated MultiMesh | 0.32 ms | 129 ms | 115 ms | 2 |
| Mobile | 1,024 | animated MultiMesh | 0.35 ms | 137 ms | 142 ms | 2 |
| Mobile | 1,024 | Skeleton3D each | 6.67 ms | 203 ms | 226 ms | 1,023 |
| Forward+ | 256 | unanimated MultiMesh | 0.67 ms | 174 ms | 192 ms | 2 |
| Forward+ | 256 | animated MultiMesh | 0.78 ms | 176 ms | 202 ms | 2 |
| Forward+ | 256 | Skeleton3D each | 2.27 ms | 168 ms | 195 ms | 257 |
| Forward+ | 1,024 | unanimated MultiMesh | 0.61 ms | 178 ms | 199 ms | 2 |
| Forward+ | 1,024 | animated MultiMesh | 0.67 ms | 183 ms | 192 ms | 2 |
| Forward+ | 1,024 | Skeleton3D each | 7.24 ms | 276 ms | 325 ms | 1,023 |

At 256 figures the crowd gains nothing here; it pulls ahead at 1,024. Runs of the same mode differ by up to a fifth.

RTX 4090, 1,024 figures, 1920x1080 (23 Dec, tree 86980a23, mean over 150 frames):

| renderer | mode | render CPU | GPU | draw calls |
|---|---|---|---|---|
| Mobile | unanimated MultiMesh | 0.130 ms | 0.213 ms | 2 |
| Mobile | animated MultiMesh | 0.135 ms | 0.309 ms | 2 |
| Mobile | Skeleton3D each | 2.644 ms | 0.746 ms | 1,023 |
| Forward+ | unanimated MultiMesh | 0.206 ms | 0.565 ms | 2 |
| Forward+ | animated MultiMesh | 0.226 ms | 0.670 ms | 2 |
| Forward+ | Skeleton3D each | 3.509 ms | 1.060 ms | 1,023 |
| Compatibility | unanimated MultiMesh | 0.292 ms | 0.400 ms | 7 |
| Compatibility | animated MultiMesh | 0.498 ms | 0.385 ms | 9 |
| Compatibility | Skeleton3D each | 16.455 ms | 15.000 ms | 2,210 |
| Compatibility, in the crowd | animated MultiMesh | 0.484 ms | 0.234 ms | 8 |
| Compatibility, in the crowd | Skeleton3D each | 7.555 ms | 6.772 ms | 1,146 |

- Picture match there, 9 figures: 59.40 dB on Mobile, 57.35 dB on Forward+.
- The GPU column is the viewport's timer. The pose pass runs ahead of it, so its cost is not in there yet; `gpu_all_ms` in the
  bench now holds it.
- Animating costs about 0.10 ms of GPU time over the unanimated crowd on Mobile and Forward+, before the pose pass. The
  likely cause is skinning in the vertex shader, once for the camera and for each shadow. A launch with the clocks frozen
  (`--time=0.4 --warmup=2`) will tell it from the rest.
- That run has no usable frame time. The bench read `Performance.TIME_PROCESS`, the slowest frame of the last whole second:
  its 300 frames were over so soon that it held a start-up hitch. The bench now times each frame after a warm-up.

`docs/bench/crowds/states.tscn` (23 Dec, in the precheck) puts 25 changes through a crowd on screen (clip, blend, rate, count,
materials, eight-weight meshes, lamp shadows and others) and compares each with skeletons or a fresh crowd, on all three
renderers. It found eight-weight crowds invisible on Forward+ and Mobile (the vertex layout counted four weights) and
lamps' shadows standing still on Compatibility (the bones were written without telling the lights).

Phone timing (the issue's 500-1,000 figures at 60 fps on a mid-range phone) waits for a device run.

Far figures are drawn as cards since 28 Dec 2026: [crowd-impostors.md](crowd-impostors.md).
