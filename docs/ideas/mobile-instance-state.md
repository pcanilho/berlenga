# Instance state on Mobile: wind once per plant, not per vertex

Forward+ runs a material's `instance_state()` in compute once per MultiMesh record per frame, and every pass's
`vertex()` reads the result (docs/ideas/gpu-driven-plants.md, step 1). On Mobile `INSTANCE_STATE_VALID` was always
false, so each vertex of each plant worked out its plant's wind, ground, snow and burn again, in the colour pass, the
depth prepass and every shadow map.

## Latest first (checked 24 Dec 2026)

- Vulkanised 2026, "GPU driven rendering" (DevSH): per-instance work in a compute pass over a job table, draws read its
  buffer. The table form reaches the buffers by device address, optional on phones, so the pass keeps its other form,
  one dispatch per MultiMesh.
- Arm, "Mori to Nanite: billions of triangles on mobile" (June 2026): compute ahead of the geometry work is a shipped
  path on current Mali phones.
- No newer source was found on wind per instance on phones as such.

## Design

- One pass for both renderers: `RendererRD::InstanceStateRD` (`instance_state_rd.h`) holds what was in Forward+: the
  second compile of the material's code, the choice of the material that runs for a MultiMesh, the uniform sets and the
  dispatches. The renderers give it their material types.
- Mobile runs it before anything is drawn in `_render_scene()`, so shadow maps, the depth prepass and the colour pass
  read one state.
- The draw knows whether the state was written this frame. Three specialization bits hold the vec4s per record (0: no
  state), so `INSTANCE_STATE_VALID` and the record's stride are constants, `vertex()` reads no header, and the code for
  the other case compiles out. An ubershader reads the same bits from the push constant.
- A MultiMesh whose state was not written this frame (its material's uniforms are not uploaded yet) draws as before.
- `CULL` works too: Mobile's MultiMesh cull already read the state buffer, which had nothing in it.
- A material with an `instance_state()` counts as animated for cached shadows, as on Forward+.
- The motion pass (headsets only) works its previous position out per vertex, as before.

## Memory: only what is drawn

A state is read in the frame that writes it and never after, yet every MultiMesh whose material has an
`instance_state()` held a buffer for it from the moment it was placed: about 160 MB in the river valley on Mobile, most
of it for plants behind the camera.

- The buffer is made by the first frame that draws the MultiMesh (camera or shadow) and given back once no frame has
  drawn it for 240 frames, on both renderers. Unity 6.2 to 6.4 (2025-2026) treats its per-frame buffers the same way: one
  unused for 200 frames is freed (`-d3d12-scratch-release-delay`, "Graphics memory optimizations for DX12, Vulkan and
  Metal"). The delay keeps a camera that looks to and fro from making buffers again at every turn.
- `DEPENDENCY_CHANGED_MULTIMESH_STATE` tells the instances that draw it, which take the new uniform set and nothing
  else: their surfaces and pipelines stay as they are.
- Mobile writes no previous half. Nothing there reads it, so the pass runs a material's `instance_state()` once per
  record instead of twice.
- `BERLENGA_INSTANCE_STATE_STATS=1` prints the MultiMeshes that hold a buffer and their size (`held`, `held_kb`).

## Storage buffers

The state buffer is one more storage buffer in the scene shader: 12 a stage, page feedback's makes 13. Of the Android
reports in mobile-multimesh-culling.md, 95.6% allow 18 or more. Where a GPU allows fewer than 12 (Adreno 5xx, Mali-T8xx
and other Vulkan 1.0 drivers, which allow 4) the buffer is not declared and the pass not made: every vertex works its
values out itself, and the verbose log says so.

## Checks

Software rendering (lavapipe), `docs/bench/mobile_parity`, 24 Dec 2026. No phone has run it yet.

- Pictures, pass on against off, Mobile: plants and the bush field identical; grass identical, in one of two pictures.
  The grass bench draws one of two pictures from launch to launch (35 dB apart, specks where blades overlap), with the
  pass, without it, and before this change.
- Mobile against Forward+ at 320x180: plants 39.2 dB, grass 35.9.
- Plants that appear, and a MultiMesh that grows, against per-vertex wind: 0 pixels differ in the first frame and the
  next, bamboo and beech.
- With 4, 8 and 12 storage buffers a stage reported: no errors; below 12 the pass is off and the picture the same.
- Grass blades left by the cull, of 564,221 it was given in one render: 163,773 with `CULL`, 452,665 without.
- Frame time at 480x270, grass: 740 and 700 ms with the pass, 1,211 without. Plants and the bush field: no difference
  outside the noise, since software rendering spends their frame on pixels.
- Plant leaves' vertex shader in the colour pass, compiled for RDNA3 (`tools/rt_shader_stats`): 8,121 instructions
  without a state, 1,050 with one. Grass stays at 8,353 against 8,270 (it still
  works out the values its fragments need), with a latency estimate of 7,740 against 13,538.
