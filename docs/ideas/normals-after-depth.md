# Normals drawn after the depth

Setting: `rendering/forward_clustered/normals_after_depth` (on). Forward+, raster.

## The problem

Ambient occlusion, reflections and global illumination need the normal and roughness of each visible pixel before the
lighting. The depth pass wrote them, so it ran every surface's whole material, for every layer that passed the depth test
when it was drawn. On a valley floor (RTX 4090, 1920x1080, 27 Dec) that pass takes 2.9 ms without ambient occlusion and
17.0 ms with it, with the ground already read from its pages. The colour pass, which runs far more shader for the visible
pixels only, takes 12.5 ms.

## What is done elsewhere

- A depth pass first, then the materials with the depth test set to equal, is what engines do for the lighting itself:
  Unity calls it [depth priming](https://docs.unity3d.com/Packages/com.unity.render-pipelines.universal@17.0/api/UnityEngine.Rendering.Universal.DepthPrimingMode.html),
  and Doom Eternal's forward renderer is built on [a depth prepass](https://advances.realtimerendering.com/s2020/RenderingDoomEternal.pdf).
- A visibility buffer goes further and shades each pixel from a triangle number. The engine has one
  ([visibility-buffer.md](visibility-buffer.md)); it lost 3 to 6 ms in the valley and is off.

## What the engine does

1. The depth pass is the one a view without ambient occlusion gets: depth alone, the shared shadow material for plain
   surfaces, two-phase occlusion, motion vectors for what moves.
2. The opaque list is culled again against that depth, as for the colour pass.
3. It is drawn with the normals' shader: depth test equal, no depth write. Cut-outs, dithers and hashed edges are not
   tested again, the depth has them (`color_after_prepass`). Streamed meshes draw their pages if the depth did.
4. The triangle IDs of the visible-record filter come out of this pass, so the colour pass still leaves out the plants
   that hold no pixel. It culls once more for that.

Written with the depth, as before: with the visibility resolve, with `BERLENGA_VIS_STATS`, without a depth prepass, and in
reflection probes. Views and 3D MSAA work as before. The depth test needs both passes to place a vertex at the same bits,
which the colour pass already relies on.

## Cost

The vertices of opaque geometry run one more time. Dense plants with small triangles pay that, large pixels gain.
Expected on the valley floor, an estimate until timed: 14 ms down to about 5.

## Checks

- `docs/bench/normals_after_depth`: the normal buffer and the picture, both ways, must match (leaves in a culled MultiMesh
  bent by a vertex shader, hashed alpha, opaque prepass, crossfade, normal map). In the Precheck, plain and with MSAA.
- `normals_after_depth` in the performance report, and in `tools/perf_reach.json` for the valley with ambient occlusion and
  the raster meadow.
