# Leaving out plants hidden behind others on Mobile

The Mobile renderer culls every record of a large MultiMesh against the camera's view
(docs/ideas/mobile-multimesh-culling.md), but not against what stands in front of it. In a dense meadow most records in
view are behind others: their vertices are transformed and binned for nothing. A tile based GPU rejects their pixels
cheaply (hidden surface removal, low-resolution Z), so what this saves is vertex and tiling work.

## Latest first (checked 24 Dec 2026)

- Vulkanised 2026, "GPU driven rendering" (DevSH,
  https://vulkan.org/user/pages/09.events/vulkanised-2026/1415-Lucas-Silva-DevshGraphicsProgramming.pptx.pdf): two-pass
  culling on Adreno is "two renderpasses around a dispatch". The depth's way out of the tile memory and back "costs > 0.5
  ms", and the second pass starts without the low-resolution Z of the first.
- Arm, "Mali and Unreal Engine's Nanite" (June 2026,
  https://developer.arm.com/community/arm-community-blogs/b/mobile-graphics-and-gaming-blog/posts/mali-and-unreal-engine-s-nanite-enabling-the-future-of-mobile-graphics):
  Nanite's two passes run on Mali, against the last Z-buffer and then the current one, the second doing very little. Mali's
  hidden surface removal lowers what depth culling is worth.
- Unity 6 (URP, GPU occlusion culling) tests against the current and the previous frame's depth, and warns that the extra
  work can cost more than it saves.
- Background: Haar and Aaltonen, "GPU-Driven Rendering Pipelines" (SIGGRAPH 2015); Karis, "Nanite" (SIGGRAPH 2021). Forward+
  has it since step 5e of docs/ideas/gpu-driven-plants.md, in its depth prepass, which Mobile does not draw.

## Considered

- **Last frame's depth alone** (no second pass, nothing stored twice): a plant that comes out from behind another shows a
  frame late. Not taken: the picture must not change.
- **Last frame's depth moved to this frame's camera**: right for what stands still, not for what moves (plants in the
  wind), and the holes must count as open.
- **Two passes in the frame** (taken): exact.

## Design

1. Phase one (compute, before the opaque pass): the records in view that the last depth pyramid does not hide, seen from
   the camera it was built for. The hidden ones are listed.
2. The opaque pass: those, everything else opaque, and the sky, while the low-resolution Z is there to use. It ends, so
   the colour and depth are stored.
3. This frame's pyramid from that depth (`depth_pyramid.glsl`, Forward+'s), and phase two: the listed records tested again.
4. A second pass loads colour and depth, draws those that show, then the transparent pass and the tonemap's subpass as
   before. Same framebuffer format, so no pipeline is made for it. The 2D buffer is not stored after the first pass, which
   writes nothing in it.

With a depth prepass (ambient occlusion, contact shadows) it is the prepass that is split, and the opaque pass draws both
phases' records once.

**Only where it pays.** Phase two counts what stays hidden by the detail level it would have drawn, and the counts are read
back without a stall. Fewer triangles than `occlusion_culling_mobile_min_hidden` a pixel (1): the pass goes back to one
piece for 120 frames, is tried for as long as a count takes, and rests twice as long each time, up to 480. One that pays goes
on down to half that. The line is a first guess from the cost above (about a million triangles at 1280x720 for something over
half a millisecond); a phone run should set it.

**Only the MultiMeshes that hide enough.** A second round is a dispatch per MultiMesh and an indirect draw per surface and
level, empty or not, and phones can't take the number of draws from the GPU (`drawIndirectCount` is optional). In the
meadow a quarter of the MultiMeshes hold 95% of what is hidden and 40% of them none of it. So one frame in 16 is counted
per MultiMesh: those with 1000 hidden triangles for each of their draws take part until the count falls under half of that,
and an eighth of the others joins each counted frame, so every one gets its turn in 128. The rest are drawn whole in phase
one, and what they hide doesn't count towards the line above: a scene where many hide a little each rests. When the total falls below the line, all take part once more before the pass rests. A view tries only from its fourth
frame in a row (a bake's views draw a few).

**Not used** with MSAA (four samples stored and loaded), reflection probes, several views, an opaque material that writes
the stencil (its readers' order), a partial render region, motion vectors handed to a headset (drawn before the pass), or a
subsampled image. Blended MultiMeshes are drawn whole: phase two would break their order.

The compute reads no more storage buffers than before (8, which is all some phones allow): phase one's counts, the hidden
ones and the lists' lengths are further parts of the counters buffer.

## Measured (24 Dec 2026, software Vulkan: counts, no times)

The bamboo meadow in a 7 m/s wind, 1280x720, default settings, the `OCCLUSION mobile` line:

| Frame | MultiMeshes taking part | Hidden records | Hidden triangles | Phase two drew | Camera triangles, off |
| --- | --- | --- | --- | --- | --- |
| first tested | 831 of 1162 (the trial) | 14,496 | 6,542,960 | 7 records | 29,643,070 |
| next | 301 of 1155 | 12,340 | 6,431,986 | 0 | 29,824,639 |

The picture is the same to the last bit. So it is in a test scene (9000 instances behind walls, a camera that dollies, turns
and jumps) over 8 frames with nothing else, a colour adjustment, blended MultiMeshes, visibility ranges and a 0.7 scale;
with ambient occlusion and with glow a pixel in two frames differs, as it does between two runs with the setting off.
Standing still where 81,000 triangles are hidden, under the line of 230,400 at 640x360, it runs 2 frames, rests 120, runs 2,
rests 240.

Not timed on a phone. The split costs more than the store and load: the second pass's vertices wait for the compute, and
that for the first pass's fragments, a full stop between vertex and fragment work that otherwise overlap. So time the
whole frame with the setting on and off, on a Mali and an Adreno, not the passes alone. What stays: a plant is tested whole, by a box with room for its sway; Forward+ also tests its leaves
part by part, and hides about half of the meadow's triangles.

## Code

`render_forward_mobile_occlusion.cpp`; `multimesh_cull.glsl` (`MM_CULL_BASIC`); `RenderListParameters::cull_phase`. Settings:
`rendering/gpu_driven/occlusion_culling_mobile`, `occlusion_culling_mobile_min_hidden`. `BERLENGA_MM_CULL_STATS=1` prints an
`OCCLUSION mobile` line a frame; the counters are `mobile_occlusion` and `mobile_occlusion_hidden_ktris`.
