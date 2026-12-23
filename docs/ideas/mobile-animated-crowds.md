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
   blend, sample the two nearest baked frames of each clip, blend, multiply by the placement, write the bone's record.
2. **Skinning:** the records are this fork's MultiMesh instance bones (`bones_per_instance`, docs/ideas/
   multimesh-instance-bones.md): the Forward+ and Mobile vertex shaders already skin from them (the `particle_trails`
   variant, 4 weights), every pass, every LOD. Per-record culling, LOD bands and range fades on Mobile
   (mobile-multimesh-culling.md) already cull per drawn instance by its first record; the path tracer already captures
   and refits instance bones.

So the only new GPU code is the provider pass; everything downstream is shared and already tested.

## Design

- `BakedBoneAnimation` (resource): `bake(mesh_instance, player, clips, fps = 30)` seeks the `AnimationPlayer` to every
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

- Skipping off-screen instances in the provider pass (it needs the cull first; per bone it is a handful of loads).
- More than 4 weights per vertex (the instance-bone shader path reads 4).
- Expanded path-traced MultiMeshes (above `multimesh_merged_blas_max_triangles`) read the CPU mirror, which the GPU pass
  does not fill; merged ones refit from the GPU buffer.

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

This renderer draws a MultiMesh whole, at one LOD: split a large crowd into several MultiMeshes by area.

Match, llvmpipe, 640x360: 9 figures 42.68 dB (the same on OpenGL 3.3 and OpenGL ES 3), 50% walk to run blend 40.48 dB,
256 figures 37.98 dB with every figure at full detail (what differs is single pixels along edges). 1,024 figures: 7
draw calls instead of 2,276. Time on llvmpipe, all vertex work on the CPU: 264 ms a frame against 243 ms for the
unanimated MultiMesh and 187 ms for skeletons, which are culled and get their LOD per figure. A GPU run has to say where
that lands on real hardware. Not run in a browser yet.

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

## Import option (23 Dec)

Unreal's [AnimBank](https://dev.epicgames.com/documentation/en-us/unreal-engine/python-api/class/AnimBank) (5.8) is an asset
that names a skinned mesh and a list of sequences, built by the editor and read by the instanced component. Here a glTF
import already has both, and already saves meshes and animations to files of their own, so the bake is one more of those:

- Advanced Import Settings, on a skinned mesh's node, `crowd_animation/`: `bake`, `save_path` (`.res`, kept by uid as
  the other saved files), `animation_library` (clips from another file for the same skeleton; else the scene's own),
  `animations` (empty: all but RESET), `fps`, `root_motion_track`.
- It runs after the scene is packed and saved, since it poses the skeleton, and rebakes on every reimport; an open
  scene that plays the file takes the new bake.
- A clip that doesn't exist or no save path is an import error for the bake alone: the scene still imports.

Check (headless editor import of a glTF): the file equals a bake by script from the imported scene within 3e-7, with
the scene's clips, with root motion and with an external library; a reimport gives the same bytes and the same uid.

## Results (bench `docs/bench/crowds`, CPU Vulkan (lavapipe), 640x360, sun with 4 shadow splits)

A nine-bone, 1.75 m figure with three looping clips (walk 1.0 s, run 0.64 s, idle 2.4 s): 121 baked frames, 13,068
floats (52 KB), baked in 2-10 ms.

Match against one `Skeleton3D` + `AnimationPlayer` per figure, clocks frozen at 0.417 s (between baked frames for two of
the three clips), PSNR of the frame:

| | Mobile | Forward+ |
|---|---|---|
| 9 figures | 47.95 dB | 46.79 dB |
| 9 figures, walk blended 50% to run | 44.31 dB | |
| 256 figures | 41.15 dB | |
| rest pose (unanimated MultiMesh) against the same reference | 30.07 dB | |

- Forward+ with TAA, frozen: 53.42 dB against skeletons with TAA. While walking, TAA on vs off changes the crowd's frame
  as much as it changes the skeletons' (36.72 dB vs 36.97 dB), so the bone motion vectors behave like Godot's own.
- Clock: 40 frames at `--fixed-fps 30` put the crowd at exactly 1.3333 s.
- Per-instance cull on Mobile (`BERLENGA_MM_CULL_STATS=1`, 256 figures): 5 jobs, 1,268 of 1,280 instance-views drawn
  over three LOD bands, the same as the unanimated MultiMesh of the same figures.

Cost, Mobile renderer, every figure animating, mean of the last 20 of 40 frames (lavapipe runs the GPU work on the
CPU, so read the GPU column as relative):

| figures | mode | render CPU | GPU | draw calls |
|---|---|---|---|---|
| 256 | unanimated MultiMesh (floor) | 0.35 ms | 86 ms | 2 |
| 256 | animated MultiMesh | 0.37 ms | 92 ms | 2 |
| 256 | Skeleton3D each | 1.60 ms | 112 ms | 257 |
| 1,024 | unanimated MultiMesh (floor) | 0.34 ms | 94 ms | 2 |
| 1,024 | animated MultiMesh | 0.32 ms | 91 ms | 2 |
| 1,024 | Skeleton3D each | 7.56 ms | 196 ms | 1,023 |

Before the cull fix the 256-figure crowd cost 130 ms GPU, more than the skeletons. The skeleton rows leave out their
main-thread `AnimationPlayer` and `Skeleton3D` updates, which the crowd does not have.

Phone timing (the issue's 500-1,000 figures at 60 fps on a mid-range phone) waits for a device run.
