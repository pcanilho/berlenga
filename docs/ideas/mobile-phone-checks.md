# Mobile renderer: what only a phone can prove

The Mobile renderer's features are checked for their pictures in the cloud (`docs/bench/mobile_smoke` against Forward+,
`docs/bench/xr_smoke`, on software Vulkan, in the precheck). Software Vulkan says nothing about time, tile memory,
heat or a phone's driver. This is the list of what is left, with the scene and the setting to change for each.

Devices: one Android phone with Adreno 7xx or later, one with Mali-G7xx, one iPhone (A15 or later). Every scene runs
with the Mobile renderer (`--rendering-method mobile`; in an export, `rendering/renderer/rendering_method.mobile`), in
the phone's native resolution. Bench arguments go in the export's `command_line/extra_args`, after `--`. Read GPU time
from Android GPU Inspector or an Xcode capture; `--gpu-profile` names the same passes in the log.

Memory traffic is counted without a phone: `RD_PASS_CENSUS=8` with `--gpu-markers` prints, for each pass, the bytes of
the attachments it loads and stores (what a tile based GPU moves to and from main memory), its draws and its compute
threads. Texture and geometry reads come on top. Shipped mobile games stay near 100 MB read and 1,000 draws a frame (Arm,
Moving Mobile Graphics 2026).

## Without a phone

`tools/phone_test.sh` runs a scene of `docs/bench` where it costs nothing, and brings back stills, a report and the log:

| Where | Proves | Doesn't |
|---|---|---|
| Android emulator (`phone-test-android.yml`: SwiftShader and lavapipe) | the app installs, starts, draws the desktop's pictures, fits in memory | time, heat, Adreno's and Mali's drivers |
| A Mac's graphics chip through the engine's own Metal driver (`phone-test-mac.yml`) | the Mobile renderer's shaders and resources on Metal | an iPhone's tile memory and time |
| iPhone simulator (`phone-test-ios.yml`) | the iOS app installs, starts and draws; with the Compatibility renderer, since the simulator's engine has no Metal | the Mobile renderer |

The same script runs a phone on a cable: `export`, then `run`, with no other device attached. `--measure` gives the times
of each feature between two plain shots, `--heat=1800` the half hour. No `--verbose`: it names the Vulkan objects, and the
Android 16 emulator's driver crashes on that (github.com/google/gfxstream/issues/199).

## On real phones, for free

`phone-test-device.yml` (by hand only) runs a scene in Firebase Test Lab's free plan: 5 tests a day on real phones, one
phone is one test, 45 minutes at most (firebase.google.com/docs/test-lab/usage-quotas-pricing). It closes on 30 September
2027. A lab takes an app and a test app and no commands, so `export-device` builds both: the scene as a release build,
and `misc/dist/phone_test/device`, which starts it in its own process, waits for its last line and leaves the log, stills,
report and `heat.csv` (thermal status, headroom, battery temperature, memory, the screen's refresh rate, every 5 s) where the lab can read them.
`run-device` does the same on an attached phone, and the Android emulator's workflow rehearses it.

`SCENE=phone_physx+phone_cloth` joins scenes in one app, which plays them one after the other in one test. The physics
scenes: `phone_physx+phone_physics+phone_cloth+phone_fluid+phone_lens+phone_water+phone_flow`, the likeliest to stop the
app last. The report lists what the phone's driver allows (`vulkan.json`), every warning, and each scene's numbers.

`--times=240` draws every feature again after the stills, 240 frames each between two plain shots, which is what
`tools/phone_test_report.py` takes a feature's cost from; `--heat=600` is ten minutes of the costly shot. The first pair:
a Galaxy A35 (Mali, mid-range) and a Galaxy S25 (Adreno, high end). `phones: none` only prints the lab's phones.

## Cost: on against off, same scene

| Question | Scene | Setting | Pass when |
|---|---|---|---|
| Does culling per instance save GPU time? | `docs/bench/vegetation --far-trees --raster` | `rendering/gpu_driven/multimesh_culling_mobile` true, false | the frame is shorter with it on; default on |
| Do kept sun shadows save time, and is drawing them back in the pass cheaper than a copy? | `docs/bench/shadow_cache` | `--cached=1`, `--cached=0`, then `--cached=1 --mobile-restore=copy` | on beats off, and pass beats copy; default on, pass |
| The same for lamps | `docs/bench/lamp_shadow_rate --still=40 --warm=100`, then with `--spot=1` | `--cached=1`, `--cached=0` | on beats off |
| Does shadow thinning save time in grass? | `docs/bench/mobile_parity --subject=grass --frames=600` | `rendering/gpu_driven/shadow_thinning` and `rendering/mesh_lod/lod_change/shadow_only_meshes` true, false | the shadow passes are shorter with both on |
| Screen-space sun shadows | `docs/bench/mobile_smoke --shots=ssao --frames=600`, then `--shots=lit` | `BERLENGA_SCREEN_SPACE_SHADOWS` 0, 1 | with SSAO 0.5 ms or less; without it they also cost the depth prepass, and only Ultra pays that |
| SSAO | `docs/bench/mobile_smoke --shots=lit,ssao --frames=600` | the two shots | 1 to 1.5 ms |
| Volumetric fog | the same, `--shots=lit,fog` | the two shots; then `rendering/environment/volumetric_fog/mobile/volume_size` 32, 48, 64 | 1.5 to 2 ms at 48 |
| SDFGI | the same, `--shots=lit,sdfgi` | the two shots; `rendering/global_illumination/sdfgi/mobile/cascade_size` 64, 128 | 1.5 to 2 ms at 64 |
| Smoke shadows and six-way smoke | `docs/bench/smoke_shadows --shots=off,one,fourier,off --plumes=1 --particles=300 --mm-plumes=0` | the shots | One Layer adds 0.5 ms or less |
| Animated crowds | `docs/bench/crowds --grid=32 --frames=600` | `--mode=crowd`, `--mode=static` | 1,024 figures at 60 fps |
| The float color format | `docs/bench/mobile_smoke --shots=lit,glow --frames=600`, then `docs/bench/smoke_shadows --shots=off --plumes=1 --particles=300` for the look of layered smoke | `rendering/viewport/mobile_color_format` 2, 1 | no slower on Adreno; the smoke as grey as with 10 bits |
| Water reflections | `docs/bench/water_surface --view=beach --raster`, then `--view=sea_level` | `--water=screen_reflections:true`, `:false` | 1 to 1.5 ms with water on a third of the screen |
| Which upscaler is cheaper | `docs/bench/mobile_smoke --native=0.75 --shots=lit --frames=600` | GSR 1 as is, FSR 1 with `Viewport.scaling_3d_mode` | the cheaper one becomes the phone rows' choice |
| What does a lower render size save with each post effect? | the same, `--shots=lit,smaa,dof,effect --frames=600` | `--part=1`, `--part=0.75` with `BERLENGA_DYNRES_FORCE=0.75` | the frame is shorter at 0.75 in every shot |

Culling per instance is the one to doubt: that talk measured a GPU frame 9.5% longer (18.28 ms against 16.69) once draws
became indirect, in their own games. Ours has to win back at least that much by dropping instances.

The first and last runs of each pair must be on a cool phone, and in the order off, on, off, so heat does not count as
cost.

## Heat

`docs/bench/vegetation --far-trees --raster` for 30 minutes with `rendering/quality/thermal/enabled` and
`rendering/scaling_3d/dynamic_resolution` on, `rendering/scaling_3d/dynamic_resolution_target_fps` 60 and the
environment variable `BERLENGA_DYNRES_LOG=1`; then the same with both off. Proven when the log shows the steps follow
the phone's own thermal state, the frame rate holds nearer the target than with them off, and no step can be seen
hunting up and down.

## Drivers and tile memory

| Question | Scene | Look for |
|---|---|---|
| Does each phone's driver draw what software Vulkan draws? | `docs/bench/mobile_smoke --shots=lit,far,fog,mist,msaa,ssao,glass,cutout,wire,ranges,smoke,smokelocal,sdfgi,glow,screen,fxaa,smaa,dof,effect` | its stills against a desktop run's (`tools/mobile_smoke_compare.py`), no errors in the log |
| Does the sun's shadow in SDFGI scenes keep its strength? | the same, `--shots=sdfgi` | llvmpipe's optimiser darkens it, so the cloud runs with it off |
| Does the depth prepass cost tile memory twice? | `--shots=msaa,glass` in the GPU capture | no store and load of the MSAA depth between the prepass and the opaque pass beyond the resolve SSAO reads |
| Do kept shadows stay in tile memory? | `docs/bench/shadow_cache` in the capture | the cascade's pass opens with DONT_CARE, not LOAD; cascades side by side in the atlas are one render pass |
| Do detail levels past the first draw? | `docs/bench/vegetation --far-trees --raster` with `BERLENGA_MM_CULL_STATS=1` | more than one band above 0 (Adreno 5xx has no `drawIndirectFirstInstance` and keeps one) |
| Does leaving out hidden plants pay for its second pass? | `docs/bench/phone_meadow`, which switches `rendering/gpu_driven/occlusion_culling_mobile` off and on in turn, on a Mali and an Adreno | a shorter whole frame, not only shorter passes: the second pass's vertices wait for the first's fragments. `mobile_occlusion_hidden_ktris` above 0 |
| Do clusters cost less than the triangles they save? | `docs/bench/mobile_parity --subject=plants`, then with `rendering/gpu_driven/cluster_culling_mobile` off | a lower GPU time with it on, "Cluster Compaction" well under the difference, the same picture |
| What does wind worked out once per plant save? | `docs/bench/mobile_parity --subject=plants` and `--subject=field`, with and without `--no-state`, in the GPU capture | less vertex (non-fragment) time in the colour and shadow passes than the Instance State pass adds, the same picture |
| Storage buffers per stage | any scene with `--verbose` on an Android 7 or 8 phone with a Vulkan 1.0 driver (Adreno 5xx, Mali-T8xx) | "MultiMesh culling is off" and "Instance state is off", and every plant drawn, in the wind |

## VR

`docs/bench/xr_smoke` proves two views draw through Godot's own test interface. A headset is needed for the runtime's
swapchain, foveation and frame timing: a standalone Android headset with OpenXR on, the same scene, then with SSAO,
volumetric fog and MSAA 4x in turn.

Dynamic resolution on the headset: the same scene with `--part=0.75` and `BERLENGA_DYNRES_FORCE=0.75`. Both eyes must
show the whole view at the usual size and only softer, with no edge or black border, and stay steady while the head
turns (the runtime reprojects with the depth's part too). Then with foveation on: the log must say `DYNRES held ...
variable rate shading`.

## Held back until then

**Planar water reflections** (mobile-ssao-water.md, section 3) are not built. Water marches the screen and falls back to
the probe or the sky. The planar pass (Ghost Recon Wildlands) replaces that march on flat water, so it is only worth
its own compute passes if the march is what costs; the water row above decides it (agreed 23 Dec 2026).
