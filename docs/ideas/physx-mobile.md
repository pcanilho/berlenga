# PhysX on Android and iOS

Paulo asked (22 Dec) whether the engine's PhysX module (`modules/godot_physx`) can run on phones. Short answer: yes for
everything that runs on the CPU, which is most of it. The PhysX 5 SDK and Blast now cross-build for Android arm64 with
three small patches, a PhysX smoke test passes on an Android arm64 binary, and the module compiles into the Android
template. What can't come to phones is NVIDIA's CUDA (GPU) code; the module already has CPU or compute-shader fallbacks
for each of those.

## What others ship (newest first)

- NVIDIA PhysX 5.13 (`ovphysx-0.8.1`, 30 Nov 2026), the newest release: presets for Windows and Linux (x86_64 and
  aarch64) only, CPU-only and GPU variants. No Android, iOS or macOS preset, and the docs list only those two OSes
  ([Building with PhysX](https://nvidia-omniverse.github.io/PhysX/physx/5.6.0/docs/BuildingWithPhysX.html)). The same
  holds for every 5.x tag back to 5.1.1 (Dec 2022): NVIDIA never published phone builds of PhysX 5. The source still
  carries the Apple and NEON code paths (`PX_OSX`/`PX_APPLE_FAMILY`, `PX_NEON`), and Android counts as `PX_LINUX`.
  NVIDIA's answer on the mobile build-folder issue ([PhysX #59](https://github.com/NVIDIA-Omniverse/PhysX/issues/59))
  was that the CMake modules are now in the repo, "feel free to fork/modify".
- O3DE 26.05 ([release notes](https://docs.o3de.org/docs/release-notes/2605-0-release-notes/)): PhysX 5 is the default
  for new projects and PhysX 4 is removed next release. O3DE builds its own PhysX 5.1.1 packages for Android
  (arm64-v8a, android-29) and iOS (`ios64`), in [o3de/3p-package-source](https://github.com/o3de/3p-package-source)
  `package-system/PhysX5`, from their fork with their own presets. This is the closest shipped proof that PhysX 5's CPU
  SDK runs on phones.
- Unity 6.x: the built-in 3D physics is still NVIDIA PhysX 4.1, on every platform including Android and iOS
  ([Unity 6.6 manual](https://docs.unity.com/en-us/engine/6000.6/manual/physics-section/physics-overview.md),
  [PhysX 4.1 upgrade in 2019.3](https://blog.unity.com/en/technology/physics-updates-in-unity-2019-3)). Unity's May 2025
  physics roadmap names PhysX 5 only as a possible future third-party backend
  ([status post](https://discussions.unity.com/t/physics-development-status-and-next-milestones-may-2025/1637988)).
  Cloth on phones is Unity's own CPU cloth. Qt Quick 3D Physics also ships PhysX 4.1.2.
- Unreal Engine 5: Chaos (Epic's own CPU physics) on all platforms, phones included. NvCloth and APEX were never
  enabled on mobile; UE 4.27's Android and iOS build rules switch NvCloth off (Epic forum, Mar 2026,
  [NvCloth for mobile](https://forums.unrealengine.com/t/nvcloth-for-mobile/2717379)).
- Godot 4.4+: Jolt (CPU) as the built-in alternative to Godot Physics, on every platform.
- Blast: plain C++ on the CPU. Flow: our module runs Flow's passes on Godot's own RenderingDevice
  (`flow/flow_context_rd.cpp`), not on a Vulkan device of Flow's own; NVIDIA builds `nvflow`/`nvflowext` for Windows
  and Linux only. No shipped game or engine runs a sparse-grid GPU smoke solver like Flow on phones that we could
  find, so Flow on phones has no precedent to copy (see "Flow on phones" below).

Every shipped engine runs game physics on phones on the CPU. Nobody ships GPU rigid bodies or GPU cloth on phones.

## What we tried (22 Dec, cloud)

PhysX SDK 5.10 at our pin (`ovphysx-0.5.11`), NDK r29 (the version `platform/android/detect.py` asks for), API 24,
`c++_shared` (as the engine), CPU only, static libraries, same switches as our desktop presets.

- NVIDIA's generator has no Android target, so `build_physx.py --platform android` drives the SDK's Linux CMake files
  with the NDK toolchain. Output folder: `bin/linux.aarch64/release`.
- Built after one patch, `0013-physx-android-bionic.patch` (4 errors in 2 files): bionic has no
  `<bits/local_lim.h>`, no `pthread_cancel`, and no priority-ceiling mutexes. `PxThread::kill()` (never called by
  PhysX's own dispatcher) warns instead of cancelling on Android.
- Smoke test `modules/godot_physx/tests/mobile/physx_smoke.cpp`, a static Android arm64 executable run under
  `qemu-aarch64`: 100-box stack sleeps, cooked convex hull rests at y = 0.500, reduced-coordinate articulation swings,
  raycast hits, 4 worker threads. `SMOKE OK`.
- Blast (`build_blast_plain.py --static`): two header fixes in `0014-blast-libcxx-mobile.patch`. `NV_C_EXPORT` was
  empty on Android and Apple, so Blast's C API got C++ linkage; and `NsArray.h` included `<tr1/type_traits>`, which
  libc++ (NDK and Xcode) doesn't have. The NEON fix `0009` was already needed for Linux arm64. All four libraries the
  module links build as `.a` archives.
- The module (`SCsub`): new `android`/`ios` branch, arm64 only, refuses `physx_gpu=yes`. One Android
  compile error in our own code: bionic's `<limits.h>` defines `PASS_MAX`, which clashed with our effects' enum
  values; renamed to `PASS_COUNT`.
- Android template (`template_debug`, arm64) with the module and Blast: compiles and links (`libgodot_android.so`,
  110 MB unstripped debug template; 33 `PhysX*3D` classes and Blast's C API inside). Not yet run on a device.
- iOS: needs Xcode, so it runs in CI only (`.github/workflows/physx-mobile.yml`, hosted Intel Mac, since hosted Apple
  Silicon Macs were not being handed out in Dec 2026): SDK + Blast + Flow for iOS arm64, a device link of the smoke
  test, and an iOS template build with the module.

## What works on a phone (checked 23 Dec)

PhysX has no CUDA on phones, so nothing of `PxParticleSystem`, `PxDeformableSurface` or `PxDeformableVolume` runs there.
Each feature takes a processor or compute path instead, or says in one warning what the device lacks. The scenes are
`docs/bench/phone_*`; each checks itself and prints `PHONE_SCENE <name> PASS`, `FAIL` or `UNSUPPORTED`. They pass on
the Mobile renderer on Linux x86_64 with a software GPU. None has run on a phone yet.

| Feature | On a phone | Without what it needs | Scene |
| --- | --- | --- | --- |
| Rigid bodies, joints, rays | PhysX on the processor | always there | `phone_physics`, `phone_physx` |
| Cars, motorcycles, tanks | PhysX on the processor | always there | `phone_physics` |
| Destruction (Blast fracture and break) | processor | always there | `phone_physics` |
| `PhysXCloth3D` | XPBD solver on worker threads | always there | `phone_cloth`, `phone_physx` |
| `SoftBody3D` | XPBD solver on the processor | always there | `phone_cloth` |
| `PhysXSkinnedCloth3D` (garments) | compute, 3 storage buffers | always there with Vulkan or Metal | `phone_cloth` |
| `PhysXHair3D` (strands) | compute, 15 storage buffers | not drawn, with a warning | `phone_cloth` |
| `PhysXParticleFluid3D`, `PhysXGranular3D` | MLS-MPM in compute, 12 storage buffers | nothing simulated, with a warning | `phone_fluid` |
| Screen-space liquid look | compute, 32-bit image atomics | drawn as an isosurface, with a warning | `phone_fluid` |
| `PhysXWaterSurface3D`, `PhysXBuoyancy3D` | compute + processor | flat water | `phone_water` |
| Lens dirt, flare, light shafts | same picture as Forward+ | highlights over 2.0 clip in Mobile's colour buffer; HDR 2D lifts that | `phone_lens` |
| Flow smoke and fire | compute, see "Flow on phones" | inert, with a warning | see "Flow on phones" |
| PXTGI, GPU rigid bodies | no | warns | |
| 32-bit Android | no PhysX at all: PhysX 5 has no 32-bit build | the engine falls back to its default physics and warns, and so does the export | `UNSUPPORTED` |

Storage buffers a shader stage: Vulkan promises 4, the Android Vulkan Profile 2025 asks for 35, and it covers 80% of
devices ([Android Vulkan Profiles](https://developer.android.com/ndk/guides/graphics/android-vulkan-profile)). Before
23 Dec a device with too few failed inside the driver with no word on which feature was off.
`godot_physx_missing_for_compute()` now counts what the shader declares against the device's limits first.

Garments took 18 until 24 Dec and now take 3: what only the processor writes, the particles' arrays, and the hash of the
self collision, each array a range of one buffer ([Khronos's Vulkan sample on descriptor and buffer management](https://docs.vulkan.org/samples/latest/samples/performance/descriptor_management/README.html)
advises few large buffers too). The three are uint or vec4 arrays read through one function an array, so integers never pass through a
float. Positions and normals of three moving skirts with bones, capsules, a box and self collision are the same bit for
bit over 200 frames on lavapipe, and a frame costs the same there.

Hair had grown to 24, exactly what many Adreno phones allow, so one more would have switched it off there. The seven
arrays of the groom as built are now one buffer and the four of the skinning binding another: 15. What the shader writes
keeps its own buffers. The strands are the same bit for bit in four scenes on lavapipe.

Fluids and sand declared 15 with foam or a drawn surface (this table said 14). The sparse grid's block count, block keys
and hash are now ranges of one buffer: 12, and 9 for the passes that only move particles.

A script that reads a cloth or sets a property of it every tick from `_physics_process` waits for its solver there, so
that cloth gains nothing from the worker thread.

What others do for the two hard ones:

- Hair: Unreal draws no strands on phones; grooms fall back to cards or meshes, authored per level of detail
  ([Groom platform support](https://dev.epicgames.com/documentation/en-us/unreal-engine/groom-platform-support-in-unreal-engine)).
  Ours draw strands where the GPU binds enough buffers. A game for older phones needs a modelled hair mesh beside them.
- Liquids: a WebGPU MLS-MPM demo (Feb 2025) runs about 100,000 particles in real time on a laptop's integrated GPU and
  its small setting on a 2019 iPad Air, drawing the surface in screen space at half size
  ([Codrops](https://tympanus.net/codrops/2025/02/26/webgpu-fluid-simulations-high-performance-real-time-rendering/)).
  It is the same method as ours, so a few thousand particles is a fair start on a phone.

## Cost on the processor (23 Dec)

A 2.1 GHz Xeon, 4 cores, headless, one physics tick a frame, median of 120. Phones are not measured.

| Scene | Before | Now |
| --- | --- | --- |
| 200 boxes piled, none asleep | 1.1 ms | 1.0 ms |
| 4 soft balls | 0.9 ms | 0.7 ms |
| 4 curtains of 1,073 points | 11.0 ms | 5.0 ms |
| 8 sheets of 289 points | 5.0 ms | 2.1 ms |

The first two are unchanged code: their difference is the machine's noise.

- Cloth steps on worker threads, every cloth beside the others, and is gathered before the tick ends. Unreal's Chaos
  Cloth and NvCloth's scheduler split work the same way. The motion is the same bit for bit (240 ticks of three cloths
  with wind, colliders and tearing).
- A cloth with nothing near it skips the two scene queries a point: one box query round the whole cloth decides.
- One that does touch something (24 Dec) asks the same of each run of 16 points and queries only the runs with a collider
  near their path, the usual middle phase between a whole object's box and its single points (Ericson, *Real-Time
  Collision Detection*, chapters 6 and 7). Curtain on a post, flag dragging on the ground, sheet on a box and a tape down
  to the ground, mean a cloth on a cloud core: 0.54 to 0.30 ms with PhysX, 0.48 to 0.24 ms with Godot Physics. Every
  position is the same bit for bit over 1,500 steps, on both. Where fewer than a quarter of the points were clear, as in
  a cloth that lies flat, the runs rest for 15 steps, so it costs what it did. Runs of 8 and 32 gained about the same.
  Test: `docs/bench/cloth_touch`.
- Its drawn mesh is written once a picture, after the last physics step before it (24 Dec), not after every step: at two
  steps a frame a cloth of 1,000 points spends 0.07 ms a step on it instead of 0.11. Motion and picture are the same.
- On phones a cloth's step is taken in when the next one begins, so the main thread does not wait for the solver
  (27 Dec, `physics/physx_3d/cloth/one_step_late`, off on desktop). [Magica Cloth](https://magicasoft.jp/en/magica-cloth-physics-manager-2/)
  offers the same as its delayed update and predicts the motion to hide it. Here the late cloth is carried along with its
  anchor instead: on an anchor moving at 6 m/s and turning, the pinned edge is drawn exactly on it, and only the folds are
  a sixtieth of a second old. The wind's eddies are worked out by the solver's worker too, the same cloth bit for bit.
  On a 4-core cloud machine the ship demo's lap past its cloths, one step a frame, fell from 4.0 to 2.5 ms a step, twice
  each; the wait for the solvers, 2.5 ms, was gone. A frame that owes several steps still waits between them. Test:
  `docs/bench/cloth_touch/late_test.gd`.
- The caustics map of `PhysXWaterSurface3D` was 2048 pixels wide on phones too, 32 MB written a frame.
  `physics/physx_3d/water/caustics_map_size` is 512 there now, with a grid to match. Desktop keeps 2048.
- The liquid grid's block pool stays under 128 MB a buffer on phones, the storage buffer range Vulkan promises.

## Simulators (23 Dec)

The Android emulator on a PC runs x86_64 Android, and iOS simulators run arm64 or x86_64 code against their own SDK, so
both used to get templates without PhysX: a scene naming a PhysX node didn't load. `build_physx.py --platform android`
now builds arm64 and x86_64, `--platform ios-simulator` builds both simulator slices, and `release.yml` uses them.

## Flow on phones (22 Dec)

Build. Flow's CPU side (`nvflow` + `nvflowext`, the grid ops and their parameter tables) is plain C++.
`build_flow_plain.py` compiles it into one static archive, `libnvflow_static.a`, leaving out Flow's own Vulkan and
CPU devices (unused by the module, and they pull in X11). `build_physx.py --platform android|ios --flow` runs it;
`SCsub` links the archive and defines `GODOT_PHYSX_FLOW_STATIC`, so `flow_backend.cpp` takes the op lists directly
instead of loading the libraries. Flow's shaders are SPIR-V headers made by Flow's Linux build (premake + slang), so
the iOS build takes them from Linux (`--flow-generated`; in CI the `phone-sdk` job hands them over). Android
template with Flow: 262 `NvFlow` strings in `libgodot_android.so`.

What Flow's shaders need, read from their SPIR-V (all 97, with the patches applied):

| Need | Shaders | Phones |
| --- | --- | --- |
| Storage images without a declared format (`StorageImageReadWithoutFormat` / `WriteWithoutFormat`) | 62 | Vulkan feature `shaderStorageImageReadWithoutFormat`; reported by recent Adreno and Mali drivers (e.g. Mali-G720 in a public readiness report, [peanuts-native #20](https://github.com/igawa6/peanuts-native/issues/20)), not by every older driver. Metal: read-write texture tier 2 (A13 and later) |
| Workgroups of 512 threads | 7: `RadixSortPadCS`, three texture clears, two NanoVDB exports, `ShadowNullCS` | Adreno and Apple: 1024. Arm's Mali: 512 on the ones seen (Mali-G310, and a Galaxy A35's Mali-G68). `RadixSortPadCS` was the only one of 1024 and kept Flow off there; patch 0018 runs it as two groups of 512 |
| 11 storage buffers in one shader | `EmitterPointScan1CS`, `EmitterPointScan2CS` | Vulkan promises 4; most phones allow 24 or more |
| 16-bit floats and ints (`Float16`, `Int16`) | `EmitterTextureCS`, `CopyFP32toFP16CS`, `EmitterNanoVdbCS` | Common on current phones |
| int64, subgroup operations | none | |

The engine's Vulkan driver already turns on the typeless storage-image features when a device has them. A new
RenderingDevice feature, `SUPPORTS_STORAGE_IMAGE_WITHOUT_FORMAT` (Vulkan: both features; Metal: tier 2; D3D12:
always, since the engine requires typed UAV loads), lets `FlowContextRD::device_supported` check all three needs.
On a GPU without them one warning names what is missing and the smoke is drawn as puffs moved on the CPU
([flow-stand-in-smoke.md](flow-stand-in-smoke.md)).

Pipelines (29 Dec, issue 1312). A grid runs about 30 of Flow's shaders and 14 passes of ours. Each was compiled by the
first step or drawing that used it, on the render thread, and nothing told a loading screen. Shipped engines list what
an object will draw with when it loads, compile that on worker threads and have the loading screen wait: Unreal's
[PSO precaching](https://dev.epicgames.com/documentation/en-us/unreal-engine/pso-precaching-for-unreal-engine) (why:
[Game engines and shader stuttering](https://www.unrealengine.com/en-US/tech-blog/game-engines-and-shader-stuttering-unreal-engines-solution-to-the-problem),
2025). Flow has no such list: it registers about a hundred shaders and picks as it steps, and one of them
(`EmitterNanoVdbCS`, never used here) takes most of a minute to compile. So `FlowBackend::list_pipelines` runs a small
grid for four steps on a context that only writes down which pipelines are asked for, on a worker thread and without
the GPU; those and our own passes are then compiled on the worker threads (`FlowPipelinesRD`). The gas starts when all
are there. The embers of a fire wait for their own particle shader, whose pipeline loading screens now wait for too,
as for that of every other `GPUParticles3D`. A burst that ended meanwhile is played after.

Cloud (software Vulkan, 960x540, Mobile): of 36 pipelines that frames waited for, none is left; all 43 are ready in 1.1
to 1.5 s on four threads, the list takes 0.1 to 0.2 s of that; the longest frame behind a loading screen is 0.1 to 0.4 s
(it was 5 s with the embers' shader). The first frame with gas, driver cache filled: 2.1 to 0.7 s, where the gas's usual
frame is 0.6 s. With an empty driver cache it stays at 3 to 8 s here, because the software driver compiles a shader when
it first runs, not when the pipeline is made; GPU drivers compile when it is made. Test: `docs/bench/flow_pipelines`.
On phones (30 Dec) all 45 were ready after 2.0 s on a Galaxy S25 and 6.5 s on a Galaxy A35.

Not done: per-format shader variants (would let GPUs without typeless storage reads run Flow; Flow picks image
formats at run time, so each shader would need several),
and a run on a real phone.

### Phone sizes (23 Dec)

No engine we could find publishes a phone budget for a 3D gas solver. Unreal's
[Niagara Fluids](https://dev.epicgames.com/documentation/en-us/unreal-engine/niagara-fluids-in-unreal-engine) offers
baking to a flipbook, and the newest real-time work
([Neural Six-way Lightmaps, 2026](https://arxiv.org/pdf/2604.03748)) is timed on a desktop card. So the sizes come from
what a phone is short of, memory traffic, and are to be corrected by timings. Arm's advice is to keep a whole game
under about 4 GB/s on an entry-level phone and under 8 GB/s on a high-end one, at some 80 mW per GB/s
([Peter Harris, Arm](https://community.arm.com/support-forums/f/mobile-graphics-and-gaming-forum/53575/how-to-determine-some-performance-budgets-in-pa/178887)).

`PhysXFlow3D.get_stats()` has `traffic_bytes`: for every pass, one texel of each bound texture a thread (never more than
the texture holds), and the buffers likewise. It is a floor: ray marches read more than a texel a thread. One column of
smoke from a source 1 m wide (`docs/bench/phone_flow`), counted on software Vulkan at 960 x 540 and 60 frames a second:

| Block budget | Blocks used | Memory | Traffic a frame, 30 steps/s | At 60 fps |
| --- | --- | --- | --- | --- |
| 64 | 48 | 36 MB | 39 MB | 2.3 GB/s |
| 128 | 95 | 65 MB | 61 MB | 3.6 GB/s |
| 256 | 144 | 116 MB | 86 MB | 5.0 GB/s |

A block is 32 x 16 x 16 cells. At 64 blocks a step moves about 32 MB and a drawn frame about 22 MB, so 60 steps a second
would be about 3.2 GB/s. Memory is about 0.45 MB a block and does not depend on the gas.

The phone defaults follow: 64 blocks a grid and 30 steps a second, a bit over a quarter of a high-end phone's total.
They are project settings, `physics/physx_3d/flow/max_blocks_limit` and `max_steps_per_second`, with `.mobile` values;
desktop has no limit. They cap each node, so the effects that make their own grid (steam, rock dust, building fire) are
capped too. When the gas needs more blocks than the cap, Flow grows its cells until it fits (`auto_cell_size`): the same
column asked for at 8 cm cells in 64 blocks still rose to 9.7 m, in 60 blocks. Between two steps the last gas is drawn
again. Two grids cost twice as much, and an entry-level phone should have none.

Also cut, on every platform: Flow wrote a NanoVDB copy of its fields each step whether or not anything read it. Only the
CPU readback does, so it is now written only then. That was a seventh of a step's traffic and 25 to 38 MB of a small
grid's memory (69 MB down to 31 MB at 64 blocks); the picture is the same (at most 1/255, as between two launches).

Considered and left out: Flow's 8-bit field formats. They hold 0 to 1, and our emitters put in smoke up to 20.

### Drawing the gas (27 Dec)

Measured on a Galaxy S25 at 1170 x 540: 20 to 22 ms where two smoke plumes stand close by, 8 to 11 ms with one, and about
four times that at 2340 x 1080. So the cost is per pixel. Flow marches a ray for every pixel of the view, gas or not, with
five depth reads each, and the Mobile renderer added a full precision copy of the frame before it and a full-screen draw
after it.

Now, on the Mobile renderer:

- The gas is drawn at half the frame's resolution (`physics/physx_3d/flow/mobile_resolution_divisor`), light scattering
  included, onto its own small texture: light added, and share of the frame let through.
- Only the part of the view that the gas's blocks cover is drawn (each block projected and cut at the camera: one box
  round them all held most of the view), through a projection onto that part, in steps of 16 texels so that textures are
  seldom made anew.
- Each low resolution texel takes the nearest or the farthest depth of the pixels it stands for, in a checkerboard, so both
  sides of an edge have a texel nearby.
- One draw blends it into the frame with the GPU's blend unit, over that part alone. A pixel takes the texels at its own
  depth (joint bilateral upsampling), or else the one nearest to it in depth. The frame is no longer copied out and back.

Cloud software GPU, half scale of 2340 x 1080, gas passes together: 364 to 108 ms at two plumes, 168 to 38 ms at a fire.
The pictures differ by 50 dB, the largest differences being single pixels at a sail's lower edge. What is left is Flow's
march (half), the scattering march (a quarter), Flow's own shading of the blocks and the blend.

Sources: Cantlay, "High-Speed, Off-Screen Particles", GPU Gems 3, 2007; Kopf et al., "Joint Bilateral Upsampling", SIGGRAPH
2007; Jansen and Bavoil, "Fast Rendering of Opacity-Mapped Particles", 2011 (nearest depth). Newest found: Mueller,
"Smolder", SIGGRAPH 2026 (007 First Light) tried half and quarter resolution on consoles and went back to the full one, as
its upsampling looked poor close to the camera; it says the cost follows the number of pixels. A phone can't pay that.
Arm's clustered fog sample draws at a quarter of the resolution each way.

**One march (27 Dec).** The half resolution gas took two marches with the same samples: Flow's for its own colour and
opacity, then the scattering pass for the light, blended over frames and upsampled onto the first. Now one march
(`FlowScatterRD::run()` with `p_draw`) does all of it, straight into the gas's texture:

- **Colour**: the temperature ramp, dimmed by the gas toward the sun over the stretch Flow's self-shadow counts (from one
  step on, `shadow_steps` steps), taken from the sun's shadow map. So Flow's march toward the sun from every cell isn't run
  either, except where no sun map is known.
- **Light** worked out once a frame on a 3D grid over the gas, which every step then reads (an in-scattering lighting cache,
  as Unreal's heterogeneous volumes keep; Nubis Cubed's light voxel grid). A voxel is one of the gas's cells, or two or
  four each way where that takes more than 262,144 of them, and only those within reach of gas are lit. Two values a voxel,
  for a view that is blocked and one that is open, both as logarithms: light fades exponentially, and the mean of a sunlit
  voxel and the dark one behind it put a grey haze over the fire.
- **Empty air** skipped by a distance map: per brick of 4 cells of the density atlas, how many bricks away the nearest gas
  is, up to 4 (Chebyshev distance, one pass an axis). Only 9% of the pixels drawn at the two plumes held gas, and the steps
  through empty blocks cost more than those in it. Kept until the gas steps; with several gases in view it is made for
  each.
- White noise and steps of 0.75 cells, as in Flow's march: gradient noise showed as a weave in the fire.

| Cloud software GPU, same views | Two marches | One |
| --- | --- | --- |
| Two smoke plumes | 108 ms | 48 ms |
| Fire on a tower | 38 ms | 10 ms |

Against the exact picture (full resolution, scattering at full resolution, nothing blended over frames) the plumes are 48 dB
away and the fire 44 dB, mostly softer grain and an edge a few percent darker. The two-pass picture with its blending over
frames, the default elsewhere, is 44 dB from that exact picture at the plumes: the light at their sunlit edge lags. Not timed on
a phone yet; there the light was most of the cost (Galaxy S25, two plumes: about 16 of 17 ms, fitted to four laps at two
resolutions), so the grid should save more than here. The profile lists the parts: "Gas light maps", "Gas light grid", "Gas march".

Sources: Deakin and Knoll, "Accelerated Volume Rendering with Chebyshev Distance Maps", SIGGRAPH Asia 2019; lighting at a
lower rate than density where it shows less: Mueller, "Smolder", SIGGRAPH 2026; the light grid: Schneider, "Nubis Cubed",
SIGGRAPH Advances 2023, and Unreal's [heterogeneous volumes](https://dev.epicgames.com/documentation/en-us/unreal-engine/heterogeneous-volumes-in-unreal-engine).

**Fewer map columns (29 Dec).** After the one march, the maps of the sun and sky light the gas blocks were the dearest gas
pass at a fire on a tower: 56 to 63 ms on the cloud software GPU, against 7 for the march. They are made anew each time the gas steps,
30 times a second on phones, so they also made frames uneven. Now:

- A column skips the bricks without gas by the march's own distance map, as well as Flow's empty blocks.
- A texel's four columns go down together, a slice at a time. One after the other, they kept every slice in an array of 128
  numbers: Arm's compiler counted 512 bytes of memory a thread for it, now 96 (Mali G925).
- `physics/physx_3d/flow/light_map_cells`: gas cells to a texel each way, 2 as before, 4 on phones. The gas's shadow is
  a little softer.

| Cloud software GPU, fire on a tower | "Gas light maps" |
| --- | --- |
| Before | 56 to 63 ms |
| Skipping bricks, columns together, 2 cells | 47 to 52 ms |
| 4 cells (phones) | 12 ms |

With the gas frozen, 4 cells differ from 2 by 0.02 levels in the test's picture and no more than two pictures at 2 cells do
in the harbour demo.

**The fire's shadow (29 Dec).** `fire_light` is a lamp, and a lamp with something moving in its reach draws its shadow each
frame: six cube faces, copied from their kept parts, then two passes into the atlas. `physics/physx_3d/flow/fire_light_shadows`
picks a cube, dual paraboloid (Brabec, Annen and Seidel, "Shadow Mapping for Hemispherical and Omnidirectional Light
Sources", 2002), the default on phones, or none. Dual paraboloid draws straight into the atlas in two passes: 31 to 20 ms of
shadow passes on the cloud software GPU. It keeps nothing between frames, so it draws more (62 against 27 draws at the demo's
fire). Large triangles near the fire bend; the demo's quay and tower don't show it.

Neither is timed on a phone yet. Test: `docs/bench/gas_light_maps`.

With `heat_shimmer` on, the gas is still drawn at the frame's resolution: hot air bends all of what is behind it.

## Phone worker threads (22 Dec)

A PhysX step ends when its last task does, so workers on slow cores stretch it. Unity's Android player classifies a
core as big when its capacity is at least twice the slowest core's
([Unity 7000 manual, Android thread configuration](https://docs.unity.com/en-us/engine/7000.0/manual/platform-specific/android/developing/optimization/thread-configuration)),
and Google's guidance for games is not to pin threads to cores
([Android GPU Inspector, thread scheduling](https://developer.android.com/agi/sys-trace/threads-scheduling)).
`godot_physx_cpu_cores.cpp` counts fast cores the same way (Android: `cpu_capacity`, else `cpuinfo_max_freq`; iOS:
`hw.perflevel0.logicalcpu`), sets no affinity, and the server then uses fast cores less one, 2 to 4 workers
(`simulation/cpu_worker_threads` still overrides). A 1 + 3 + 4 core Android phone gets 3, a 2 + 6 one (all within 2x)
4, a 2 + 4 iPhone 2. Desktop is unchanged. To confirm with device timings.

## Fewer steps while frames are slow (27 Dec)

**Problem.** A Galaxy A35 drew the ship demo at 4 to 6 frames a second (27 Dec). At 60 physics steps a second each frame
then ran the most it may, eight steps, 55 to 80 ms of the main thread, and showed the last. A Galaxy S25 at 23 to 48 frames
ran two.

**What others do.** Fiedler, [Fix Your Timestep](https://gafferongames.com/post/fix_your_timestep/) (2004), names the
spiral: steps that cost more than the time they simulate make the next frame need more of them. Godot caps the steps of a
frame, so the game slows down instead. Its documentation points to a lower tick rate with interpolation for weak devices,
but fixed for a whole game. Macklin et al., Small Steps in Physics Simulation (SCA 2019), split a step into substeps with
one collision pass: accuracy comes from the substeps, which cloth and PhysX's TGS solver keep here at a longer step.

**Built** (`core/config/slow_frame_ticks.h`, `physics/common/slow_frames_ticks_per_second`, 30 on phones, 0 = off elsewhere).
The rate drops once frames have been slow for a second and comes back after two fast ones. If it came back too early it
stays down for twice as long the next time, up to 32 s. One frame may still simulate as much time as before, in half the steps.

**Checked in the cloud** (ship demo, 1 min 40 s of its lap at 60 and at 30 steps a second): no body flew off and no cloth
burst. What floats, falls and tears does so in both; loose cargo and the boom's links end up in other places, and move slower
at 30. With frames slow enough for eight steps, physics took 8.1 ms a frame in place of 14.5. Not timed on a phone yet.

**Limit.** A jump's height and damping change a little with the step, as with any change of the tick rate. A game that needs
one rate (networking, replays) sets 0.

## What it would cost

Done in this branch: SDK, Blast and Flow cross-builds, patches, the module's platform branch, the Android compile
fix, CI.

1. iOS link (done 22 Dec). iOS templates are static archives linked by Xcode at export, so `-l` names never reach the
   app. The module hands the PhysX and Blast archives to `platform/ios/SCsub` by path, and its `libtool -static` step
   merges them into `libgodot.ios.*.a`. The simulator slices got the module on 23 Dec (see "Simulators").
2. Release builds (done 22 Dec, waits for a build-only run). `.github/actions/physx-sdk` takes `platform: android|ios`
   (cached per pin like the desktop SDKs); `release.yml` passes it to the Android arm64 and iOS device templates. A
   `phone-sdk` job builds the Android SDKs once and hands Flow's shader headers to the iOS template.
   Android arm32 leaves the module out (`config.py`).
3. Phone defaults. Worker threads from the fast cores: done (above). Solver iterations, substeps, cloth and MPM grid
   sizes and the CPU budget per frame wait for device timings: without them any number would be a guess. Flow's grid
   size and step rate: counted, see "Phone sizes".
4. Device timing (needs a real Android phone and an iPhone). Emulation proves correctness only; budgets need devices.
5. Flow on phones (built 22 Dec, see above). Left: a run on real phone GPUs, then per-format shader variants and
   512-thread versions of two shaders if phones that lack those needs matter.

Optional: move the pin to PhysX 5.13 (newest) at the same time, since the patches would be re-checked anyway.
