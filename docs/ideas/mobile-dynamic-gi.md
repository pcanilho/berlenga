# Dynamic GI probes on the Mobile renderer

Issue #584, second half. The Mobile renderer (`forward_mobile`) has only baked GI (VoxelGI, LightmapGI). Scenes whose
lighting or geometry changes at run time (fires, destruction, day and night) have no indirect light that follows.
Paulo picked (19 Dec): after the Mobile froxel fog (PR 585), a DDGI-style probe grid as its own job.

## What others ship or published (newest first)

- Traverse, "Towards Real-time Dynamic GI on Mobile", SIGGRAPH 2026 Moving Mobile Graphics course (slides:
  community.arm.com 2026-mmg-jasper-rtgi.pdf). Hardware ray tracing: ReSTIR GI at quarter resolution, next event
  estimation, and a clipmap irradiance cache (16 directions per cell, 1 ray per cell per frame, compressed to L1 SH).
  All diffuse GI passes under about 10 ms on a Galaxy S26 Ultra (Adreno 840). Far over our 1.5 to 2 ms budget and
  needs ray queries, which most phones lack; its cache layout and update rate are still useful.
- You, Seo, Han, Ihm, "Mobile-DDGI: Lightweight Probe-Based Global Illumination via Adaptive Budget Allocation", I3D
  2026 poster (best poster; DOI 10.1145/3807895.3807920), Exynos 2600. DDGI probes under a fixed per-frame update
  budget: probes newly brought into view first, then probes the shading uses, weighted by camera distance and screen
  centre, then round robin with what is left. Quality close to updating every probe.
- Traverse and Samsung, "Neural Radiance Cache Implementation on Mobile GPU", SIGGRAPH Asia 2025 technical
  communications. Research stage; the 2026 talk says NRC is usable at the second vertex only.
- Tencent, "SmartGI" (BrickGI), SIGGRAPH 2024 Moving Mobile Graphics. No hardware RT: a two-level brick voxel scene
  (0.5 m voxels, 4 m bricks, 512x512x128 m), screen probes ray marched through the voxels, a quarter of the probes
  updated per frame, reprojection. About 2 ms and 28 to 30 MB on 2023 flagship phones. The closest shipped proof
  that marched (not hardware traced) GI fits the budget.
- Majercik et al., "Dynamic Diffuse Global Illumination with Ray-Traced Irradiance Fields", JCGT 2019 (DDGI):
  octahedral irradiance and depth-moment probes on a grid, Chebyshev visibility to stop leaks, hysteresis blend.
- Godot: SDFGI (Forward+ only; `_render_sdfgi()` is a stub on Mobile, "we don't do SDFGI in low end") is already a
  DDGI-style probe grid (6x6 octahedral probes every 16 cells, occlusion, cascades) traced against signed distance
  cascades instead of triangles. Its planned successor HDDAGI (godotengine/godot PR 86007/86267) is unmerged.
  Unreal Engine 5 has no Lumen on mobile.

## Design (draft)

Same approach as the fog: reuse the Forward+ system at a mobile size instead of writing a second GI.

1. **Scene representation:** SDFGI's SDF cascades (`RendererRD::GI::SDFGI`). Mobile needs the voxelisation pass that
   Forward+ runs through `_render_sdfgi()` (the scene shader's SDF mode writes albedo, emission and facing into 3D
   images). Mobile caps: cascade size 64 instead of 128, 2 to 4 cascades, half-size SDF only.
2. **Probes:** SDFGI's octahedral probes and occlusion, unchanged in format, so the fog's GI inject and the debug
   views keep working.
3. **Update budget:** Mobile-DDGI scheduling over SDFGI's per-frame probe integrate. A fixed number of probes per
   frame (setting), new-in-view probes first, then by use, distance and screen centre, then round robin. Cascades
   scroll as on Forward+.
4. **Shading:** the Mobile scene shader samples the probes per pixel (trilinear over the 8 surrounding probes with
   occlusion weights, as Forward+'s `sdfgi_process` probe fallback), with no screen-space per-pixel SDF trace. Mobile
   has no normal-roughness buffer for that pass.
5. **Settings:** `rendering/global_illumination/sdfgi/mobile/enabled` (off = upstream), probe budget per frame, and
   cascade size. Environment SDFGI settings drive it as on Forward+.

## Checks

- Lavapipe: Mobile vs Forward+ SDFGI stills in a room lit by a moving light; setting off byte-identical to main.
- Device: Android (Adreno, Mali) and iOS timing against 1.5 to 2 ms; needs Paulo's phones.

## Open questions

- Whether the voxelisation raster pass fits Mobile's subpass layout or needs its own render pass.
- Memory at cascade 64 x 4 (estimate before building, lesson 1/26).

## Status (19 Dec)

Built (steps 1, 2, 4, 5 without the probe budget): `rendering/global_illumination/sdfgi/mobile/enabled` and
`mobile/cascade_size` (64 or 128). Mobile voxelises with its own `MODE_RENDER_SDF` depth variant (compiled only once
a scene asks for SDFGI), runs SDFGI's cascade, light and probe updates as Forward+ does, stores the probes before
drawing, and every surface reads the probe grid (`scene_forward_sdfgi_inc.glsl`, shared with Forward+). Spec bit:
Mobile `packed_3` bit 0 (`constant_id` 4). Bindings: SDFGI UBO set 0 binding 18, probes set 1 binding 34, occlusion
35, voxel targets 28-31 and region UBO 32 (SDF variant only).

Lavapipe checks: the room shows the emitter's and the red wall's bounce; setting off is byte-identical to main on
Mobile, and Forward+ SDFGI is byte-identical to main.

Lavapipe artefact: with the setting on, llvmpipe's optimised build darkens the sun's shadow test on Mobile surfaces
(floor 13 vs 107). It needs only the occlusion weight's UBO math present in the shader, does not depend on the
values, and disappears with `GALLIVM_PERF=nopt` (LLVM optimisation off), which renders the same scene correctly.
Use `GALLIVM_PERF=nopt` for Mobile SDFGI stills in the cloud; confirm on a phone GPU.

Still open: Mobile-DDGI probe budget (step 3) if phone timing needs it; phone timing.
