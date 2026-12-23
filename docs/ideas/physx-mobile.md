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

## What works on a phone

| Feature | Phone path | Notes |
| --- | --- | --- |
| Rigid bodies, joints, scene queries, CCD | PhysX CPU | Smoke tested (Android arm64, emulated) |
| Articulations (ragdolls, rigs) | PhysX CPU | Smoke tested |
| Vehicles, motorcycles, tanks, winches (PxVehicle2) | PhysX CPU | Builds; no device timing yet |
| Collision cooking (convex, triangle, height field) | PhysX CPU | Smoke tested; our cook cache works as on desktop |
| Destruction (Blast fracture + authoring) | CPU | Builds as static libs |
| Cloth (`PhysXCloth3D`, skinned cloth) | built-in CPU XPBD solver | GPU `PxDeformableSurface` is CUDA only; Auto already falls back |
| Soft bodies | built-in CPU XPBD solver | `PxDeformableVolume` is CUDA only; Auto already falls back |
| Particle fluid | MLS-MPM on compute shaders | PhysX PBD particles are CUDA only; Auto already picks MPM without CUDA. Needs a phone GPU timing |
| Hair strands | compute shaders | Already "any GPU" |
| Water surfaces, rivers | no PhysX calls | PR 596 moves them into `modules/water`, which builds without the SDK |
| Buoyancy, boats, live water | PhysX CPU + compute | Come with the module |
| Flow smoke, fire, dust | compute shaders through RenderingDevice | Builds and links (Android checked locally, iOS in CI); runs only where the GPU has what Flow's shaders need (below). Needs a phone GPU timing |
| GPU rigid bodies (`physx_gpu=yes`) | no | CUDA; phones have no CUDA |

## Flow on phones (22 Dec)

Build. Flow's CPU side (`nvflow` + `nvflowext`, the grid ops and their parameter tables) is plain C++.
`build_flow_plain.py` compiles it into one static archive, `libnvflow_static.a`, leaving out Flow's own Vulkan and
CPU devices (unused by the module, and they pull in X11). `build_physx.py --platform android|ios --flow` runs it;
`SCsub` links the archive and defines `GODOT_PHYSX_FLOW_STATIC`, so `flow_backend.cpp` takes the op lists directly
instead of loading the libraries. Flow's shaders are SPIR-V headers made by Flow's Linux build (premake + slang), so
the iOS build takes them from Linux (`--flow-generated`; in CI the `phone-sdk` job hands them over). Android
template with Flow: 262 `NvFlow` strings in `libgodot_android.so`.

What Flow's shaders need, read from their SPIR-V (all 97):

| Need | Shaders | Phones |
| --- | --- | --- |
| Storage images without a declared format (`StorageImageReadWithoutFormat` / `WriteWithoutFormat`) | 62 | Vulkan feature `shaderStorageImageReadWithoutFormat`; reported by recent Adreno and Mali drivers (e.g. Mali-G720 in a public readiness report, [peanuts-native #20](https://github.com/igawa6/peanuts-native/issues/20)), not by every older driver. Metal: read-write texture tier 2 (A13 and later) |
| Workgroups of 1024 threads | `RadixSortPadCS`, `EmitterNanoVdbCS` | Adreno and Apple: 1024. Some Mali GPUs cap at 512 (Mali-G310) |
| 16-bit floats and ints (`Float16`, `Int16`) | `EmitterTextureCS`, `CopyFP32toFP16CS`, `EmitterNanoVdbCS` | Common on current phones |
| int64, subgroup operations | none | |

The engine's Vulkan driver already turns on the typeless storage-image features when a device has them. A new
RenderingDevice feature, `SUPPORTS_STORAGE_IMAGE_WITHOUT_FORMAT` (Vulkan: both features; Metal: tier 2; D3D12:
always, since the engine requires typed UAV loads), lets `FlowContextRD::device_supported` check all three needs.
On a GPU without them Flow nodes stay in the scene, simulate nothing, and one warning names what is missing.

Not done: per-format shader variants (would let GPUs without typeless storage reads run Flow; Flow picks image
formats at run time, so each shader would need several), splitting the two 1024-thread shaders for 512-thread GPUs,
phone budgets for grid size and memory (Flow's desktop defaults are sized for desktop VRAM), and a run on a real
phone.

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

## What it would cost

Done in this branch: SDK, Blast and Flow cross-builds, patches, the module's platform branch, the Android compile
fix, CI.

1. iOS link (done 22 Dec). iOS templates are static archives linked by Xcode at export, so `-l` names never reach the
   app. The module hands the PhysX and Blast archives to `platform/ios/SCsub` by path, and its `libtool -static` step
   merges them into `libgodot.ios.*.a`. Device slice only: the simulator slices leave the module out (no SDK built).
2. Release builds (done 22 Dec, waits for a build-only run). `.github/actions/physx-sdk` takes `platform: android|ios`
   (cached per pin like the desktop SDKs); `release.yml` passes it to the Android arm64 and iOS device templates. A
   `phone-sdk` job builds the Android SDKs once and hands Flow's shader headers to the iOS template.
   Android arm32 and x86_64 leave the module out (`config.py`).
3. Phone defaults. Worker threads from the fast cores: done (above). Solver iterations, substeps, cloth and MPM grid
   sizes, Flow grid size and the CPU budget per frame wait for device timings: without them any number would be a
   guess.
4. Device timing (needs a real Android phone and an iPhone). Emulation proves correctness only; budgets need devices.
5. Flow on phones (built 22 Dec, see above). Left: a run on real phone GPUs, then per-format shader variants and
   512-thread versions of two shaders if phones that lack those needs matter.

Optional: move the pin to PhysX 5.13 (newest) at the same time, since the patches would be re-checked anyway.
