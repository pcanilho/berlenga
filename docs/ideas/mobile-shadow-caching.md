# Cached sun and lamp shadows on the Mobile renderer

22 Dec 2026 (issue #611). Settings `rendering/lights_and_shadows/mobile/cached_shadows` (off then, on since 23 Dec) and
`rendering/lights_and_shadows/mobile/cached_shadow_restore` (Draw In Pass).

The sun's restored cascades share one render pass since 23 Dec: docs/ideas/mobile-shadow-budget.md.

## Why

Forward+ keeps every sun cascade and every lamp shadow in two parts (docs/ideas/shadow-caching.md,
docs/ideas/rigid-shadow-reuse.md): the casters that stand still are drawn into a cache of their own only where
they change, and each frame that cache is put back and only what moves is drawn over it. Mobile drew every caster
of every cascade and every updated lamp each frame: `supports_cached_shadows()` was true only in Forward+, so the
culling handed Mobile every caster as one set. A static city of a few thousand buildings paid its whole shadow
draw each frame for a few hundred moving casters.

## What shipped engines and talks do (latest first)

- Neverness to Everness (Hotta Studio, Unreal Fest Seoul 2026; PC and mobile, iPhone 16 Pro footage): near
  cascades every frame, far sun shadow in camera-anchored layered maps split into N x N tiles updated a few at a
  time, only as the player moves; pixels already drawn are reused and new tiles draw only the newly covered
  objects; the sun's angle is frozen within each of 12 day segments so far maps hold. Reported 90% fewer full
  shadow updates, 20-30% less GPU (PC numbers; no phone numbers given).
- Indiana Jones and the Great Circle (REAC 2025): static shadow cache updates spread over frames. Already the
  model for Forward+'s `cached_sun_turn_spread_frames`.
- Unreal Engine 5.5-5.7: `r.Shadow.CSMCaching` (static casters of the sun's cascades cached, movables drawn over
  them; not with virtual shadow maps) and `r.Shadow.CacheWholeSceneShadows` (movable point and spot lights keep the
  static and stationary primitives' shadow until the light or they change).
- Unity: HDRP shadow update modes (OnEnable / OnDemand) cache a light's map; URP has shadow map caching only as a
  planned roadmap item (Unity roadmap "Shadow maps caching", status Planned), so URP mobile titles redraw.
- Insomniac, "CSM Scrolling" (SIGGRAPH 2012): background for scrolling a cached cascade with the camera.

None of these sources gives a phone timing for cache on vs off; the cost has to be measured on Paulo's devices.

## The tile-based catch, and what this does about it

On a tile-based GPU (Mali, Adreno, Apple, PowerVR) the bandwidth to main memory is the cost, not the draws.
Arm's guidance ("Picking the most efficient load/store operations"; Vulkanised 2025, "Mobile best practices"):
a render pass that LOADs its attachment reads the whole area from memory, CLEAR and DONT_CARE are free, and work
kept inside one render pass never round-trips to memory.

Forward+ puts a cached layer back with a transfer copy into the atlas, then opens the atlas again with LOAD and
draws the moving casters: about four passes over the area (copy read, copy write, LOAD read, store write).
Mobile does that only when asked (`cached_shadow_restore` = Copy). By default (Draw In Pass) it opens the
cascade's or lamp's rectangle with DONT_CARE, writes the cached depth into tile memory with a full-rect quad
(`gl_FragDepth` from the cache, depth test ALWAYS: CopyEffects' COPY_TO_FB_COPY_DEPTH pipeline), and draws the
moving casters in the same pass: one read of the cache and one store. The depth written is the cached value
exactly (D16: k/65535 rounds back to k; D32F as is), so both modes give the same map; the bench checks that.

Omni lamps drawn as cubes keep the transfer copy: their faces go into the shared cube, which is then redrawn
into the atlas as dual paraboloids by a pass of its own anyway.

## What comes from Forward+ unchanged

- The culling side (renderer_scene_cull.cpp) is shared: the still and moving sets, the cascade page signatures and
  scrolling, the turn spread, the motion bound, the moving-caster update rate, rigid-motion reuse (PR 523) and
  the small moving caster cull (PR 532). Mobile now answers `supports_cached_shadows()` with the setting.
- The caches themselves (LightStorage's per-light pool, scratch texture) are shared. With Draw In Pass they are
  made with the atlas's own usage bits (23 Dec): they are part of a framebuffer's format, and with other bits the first
  kept layers compiled their casters' pipelines while drawing, 90 frames after a scene appears.
- The cached layer's casters take their mesh LOD from the cascade's texels only (lod multiplier 0, and the
  cascade's texel floor, `shadow_texel_lod`), so pages drawn frames apart match. Mobile's LOD pick now takes that
  floor (0, so unchanged, unless the cache is on).
- Not ported: single-pass cascades. The receiver masks came later: docs/ideas/mobile-shadow-receivers.md.

## Off is unchanged

With `cached_shadows` off, `supports_cached_shadows()` is false and every path is the old one: the whole
directional atlas cleared once, every cascade drawn whole. Checked byte-identical against main on the shadow_cache
and lamp_shadow_rate benches (lavapipe, Mobile).

## Measuring (needs Paulo's phones)

`docs/bench/shadow_cache` and `docs/bench/lamp_shadow_rate` take `--cached=0|1` and
`--mobile-restore=pass|copy`; run with `--rendering-method mobile`. The log's SHADOWS line gives shadow draw calls
and objects; GPU time comes from the device's own profiler (Android GPU Inspector / Xcode GPU capture) or
`--gpu-profile`. One Android and one iOS device, cache off, on with Draw In Pass, on with Copy.

## Results (cloud, lavapipe, 22 Dec; no phone timings yet)

Shadow draw calls per frame from the viewport's render info (Mobile now sums every shadow pass), means over
frames 100-160 (placed casters count as moving for their first 90 frames).

| Bench | Cache off | Cache on |
|---|---|---|
| shadow_cache, still camera and sun, 3,000 still casters, 200 sliding boxes | 3,913 draws, 925 k prims | 395 draws, 4.7 k prims |
| shadow_cache defaults (camera walks and turns, sun turns, 400 swaying plants) | 4,351 draws | 1,801 (p95 2,611) |
| lamp_shadow_rate, 3 omni (cube) lamps, 40 still boxes each, 1 mover each | 297 | 8 |
| the same with spot lamps | 186 | 5 |

Images:
- Cache off against main: byte-identical (shadow_cache shots 120 and 159; lamp bench omni and spot).
- Draw In Pass against Copy: byte-identical in every shot.
- Lamps, cache on against off: byte-identical.
- Sun, cache on against off: 913 and 1,589 px differ of 129,600 at 480x270 (PSNR 52-57 dB), the same kind and size
  as Forward+'s own cache against its uncached draw on the same bench (692 px, 62 dB at frame 39 against 726 px,
  61 dB on Mobile): cascade texel LOD and depth-range slack, not lost casters.
- Clang -fsyntax-only float and double: clean.

## Kept cascades (24 Dec 2026)

Forward+ draws the second cascade on every second frame and the last two on every fourth, and what goes places (people, cars)
into them on every frame (docs/ideas/shadow-caching.md, "Swaying casters kept"). Mobile drew the first two on every frame and
the last two on every second, so people would not step. It now does as Forward+ does:

- After a cascade is drawn, a copy of it is taken without what goes places, if something does in it.
- On each frame that copy is put back and what goes places is drawn over it. With Draw In Pass the copy is a quad in the
  same render pass, so a tile-based GPU loads nothing, and squares side by side share one pass.
- A cascade in which nothing goes places costs nothing on the frames it is kept.

The copy is a texture of the cascade's size (2 MB at 1024 and 16 bits), made when something first moves in it.

`docs/bench/shadow_cache`, 60 sliding boxes, everything else still, `--fixed-fps 60`: the shots are the same to the pixel as with
every cascade drawn on every frame. Before, up to 3 pixels differed, since the boxes in the far cascades were a frame late.

The bamboo meadow (`docs/bench/grass`, `--bamboo-shot --raster`, wind 7 m/s, Medium, 60 fps, lavapipe at 160x90; at a phone's size
the plants are drawn finer and all counts are higher), million shadow triangles once the scene has settled:

| | 31 m | 60 m | 151 m | 301 m | a frame, mean | worst |
|---|---|---|---|---|---|---|
| before | each frame, 2.75 | each frame, 3.57 | every 2nd, 3.61 | every 2nd, 1.03 | 8.6 | 9.9 |
| after | each frame, 2.75 | every 2nd, 3.90 | every 4th, 4.60 | every 4th, 1.18 | 6.3 | 7.5 |

A kept cascade draws a little more on its turn, since it allows for where the camera may go until the next. Below 57 fps the last
two are drawn on every second frame, as four are then too long. Not timed on a phone.
