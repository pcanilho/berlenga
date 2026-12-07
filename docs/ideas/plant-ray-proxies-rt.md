# Plant ray proxies: the path tracer's side

The plants owner's note (docs/ideas/plant-ray-proxies.md, on the GPU-driven plants branch, 7d1f7cad) builds one static
stand-in mesh per plant: a quarter of the leaf cards by rank, each grown 2x about its pivot (Cook et al. 2007, stochastic
simplification of aggregate detail), plus stems at the coarsest LOD, in the rest pose, keeping the plant's materials.
It is shared by every instance. This note is how the path tracer traces it.

## Sources

- Assassin's Creed Shadows (SIGGRAPH Advances 2025, "Raytracing the world of Assassin's Creed Shadows", slides 80-85):
  alpha testing is "too expensive for real-time in dense forests". Capping any-hits at 2 costs 85% of the reference.
  Triangles scaled by average opacity and made opaque come "very close to the alpha-test reference, at almost half
  cost" (60%). Used for the diffuse GI. Specular keeps an alpha test capped at 4 any-hits. No foliage motion in the BVH.
- Indiana Jones and the Great Circle (NVIDIA 2025): approximate (two-state) opacity only on indirect rays, conservative
  four-state on shadow rays.
- Real-time Path Tracing of Massive Dynamic Foliage (NVIDIA, HPG 2026) and AMD's cages (HPG 2026): the paths for
  motion. The proxy here is static.

## Design

- Input: `RenderingServer.mesh_set_ray_proxy_mesh(mesh, proxy)`, a generic property like the shadow mesh. One static
  BLAS per proxy mesh (fast trace, compacted), shared by every instance and every MultiMesh copy, never captured or
  refit.
- Choice per ray, not per plant. The TLAS mask is 8 bits on both the instance and the ray, and all 8 are taken:
  - 0x01: opaque camera lane.
  - 0x02: transparent camera lane.
  - 0x04-0x80: six shadow-caster groups.

  A ray can't know which plant it will meet, so a per-plant footprint test can't run in traversal. Instead a ray
  picks its mask by its own footprint (PR 440's path footprint) against one global threshold:
  - Camera rays are always exact.
  - Mirror-like specular rays below the threshold are exact. Water reflecting a grove has to show its leaves.
  - Diffuse bounces and rough specular rays take the proxies.
- Choice per instance, on the CPU each frame. A proxied plant is two TLAS instances:
  - The exact one, carrying the camera bit and, where the plant is near, its shadow group.
  - The proxy one, carrying a bounce-only bit, and its shadow group once the camera's own pixel footprint passes the
    plant's largest card length. From then on a proxy shadow is sub-pixel at the plant, so no visible loss in the
    primary image.

  The bounce-only bit comes from the shadow groups (six to five).
- Static under the 448 motion bound: the proxy never moves, so it applies to swaying plants past the bound. Inside it,
  their captures stay exact for every ray.

## Steps

1. The RS call and the shared proxy BLAS, plus the second TLAS instance carrying a bounce-only mask bit.
2. The per-ray mask choice in raygen and the specular inline ray. A setting switches it, off until the meadow A/B.
3. The per-instance shadow band.
4. A lavapipe check that camera rays are pixel-identical, then a 4090 meadow A/B.

## Implementation (7 Dec, mega branch)

- API: `RenderingServer.mesh_set_ray_proxy_mesh(mesh, proxy)` and `mesh_set_ray_proxy_size(mesh, metres)` (the largest
  card, for the shadow band), and `ArrayMesh.ray_proxy_mesh` / `ray_proxy_size` properties so the stand-in is saved with
  the mesh resource. RD storage keeps owners like the shadow mesh: the proxy's surface changes re-pair the owners'
  instances, freeing it clears the link. GLES3 and dummy ignore it.
- Setting `rendering/pathtracing/ray_proxies` (restart, off until the meadow A/B). When on, RenderForwardClustered adds
  the proxy's surfaces to mesh and MultiMesh instances (not skinned or blend-shape ones) as surface caches flagged
  `rt_ray_proxy`; raster skips them. The path tracer treats them as ordinary static surfaces (never captured, diced or
  far-rest), so a MultiMesh's proxy merges into one static BLAS like any other surface (or expands per copy past
  multimesh_merged_blas_max_triangles); merged keys are offset by 256 so they never meet the exact surfaces'.
- Masks: bit 7 becomes RT_PROXY_BIT (five shadow groups). Exact surfaces of an instance with a proxy drop it; proxy
  surfaces carry it alone; every other instance a bounce ray meets carries it as well. Raygen traces a segment with
  `RT_PATH_BOUNCE_MASK(flags)`: diffuse segments (LAST_BOUNCE_DIFFUSE_FLAG) take bit 7, specular ones keep
  VIS | groups, as before. Camera, shadow, caustic photon, subsurface probe and indirect reuse visibility rays are
  unchanged, so exact.
- The per-ray footprint threshold of the design above is replaced by the lobe: AC Shadows applies the opaque stand-ins
  to diffuse GI and keeps specular exact, and our raygen knows the lobe before the trace but not the roughness.
- Not yet: the shadow band (step 3, reads ray_proxy_size). Bench docs/bench/ray_proxies (RAY_PROXY_BENCH).
