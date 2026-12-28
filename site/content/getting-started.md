---
title: "Getting started"
weight: 10
description: "Download Berlenga, turn on path tracing and find the settings."
---

## Download

{{< downloads >}}


- **Windows**: for Ray Reconstruction, add NVIDIA's DLSS, Streamline and Reflex DLLs next to the exe (not shipped).
- **Linux** x86_64 and arm64: no Ray Reconstruction.
- **macOS**: raster only, PhysX on the CPU. On Intel Macs use Forward+, the default: the Mobile renderer can hang the graphics card and freeze the Mac. Not notarized: if macOS refuses to open it, choose Open Anyway in System Settings > Privacy & Security (before macOS 15: right-click `Berlenga.app` and choose Open), or run `xattr -cr Berlenga.app`.
- **Export templates** for Windows and Linux (x86_64, arm64), Web, Android, macOS and iOS: install each `.tpz` from Editor > Manage Export Templates > Install from File. Windows and Linux carry PhysX and its libraries, Android, macOS and iOS carry PhysX on the CPU; the Web uses Jolt Physics. Double precision templates cover Windows, Linux, Web and Android.
- **GDExtension API**: the files for building C++ and Rust extensions, see [C++ and Rust](#c-and-rust).
- **Double precision** builds: for very large worlds, where single precision jitters far from the origin. Use double export templates with the double editor and build GDExtensions with `precision=double`; projects open in either.

{{< latest-is "v0.1.1" >}}
**Export templates in 0.1.1**: after Install from File, the editor doesn't find them yet. Install all the packages you need first, then open the export templates folder and rename `4.8.dev` to `4.8.dev.berlenga-0.1.1` (double precision: `4.8.dev.double` to `4.8.dev.berlenga-0.1.1.double`). The folder is `%APPDATA%\Godot\export_templates` on Windows, `~/Library/Application Support/Godot/export_templates` on macOS and `~/.local/share/godot/export_templates` on Linux.
{{< /latest-is >}}

## First steps

1. Unpack the editor and run it. It isn't signed: if Windows holds it back, choose More info, then Run anyway. The macOS step is above.
2. Start a new project, or import a copy of a Godot 4 one.
3. Select the scene's `WorldEnvironment` node and turn on `pathtracing_enabled` in its Environment ([Turn on path tracing](#turn-on-path-tracing)).
4. Add a Berlenga node, such as `WeatherMap3D` or `Landscape3D`. The [feature pages](/) list them with their settings.

Questions go to [Discussions](https://github.com/pcanilho/berlenga/discussions){{< since "v0.1.1" >}}, also under Help > Community in the editor{{< /since >}}; bugs to [issues](https://github.com/pcanilho/berlenga/issues).

## Coming from Godot

- **Projects**: Berlenga is a fork of Godot, by way of [NVIDIA-RTX/godot](https://github.com/NVIDIA-RTX/godot). Godot 4 projects open as they would in a Godot 4.8 editor, and like any Godot upgrade the move is one-way once saved. A project that uses Berlenga's own nodes or settings won't open the same way in Godot.
- **Scripts and plugins**: GDScript, addons and GDExtensions built for Godot 4 work as in Godot 4.8. C# is not in the release builds.
- **Look**: path tracing is off until you turn it on, so a plain project renders as in Godot. Berlenga's sky, weather, terrain, water and vegetation appear when their nodes are in the scene, and render in raster too.

## Turn on path tracing

Path tracing needs a Vulkan GPU with hardware ray tracing. It is set per `Environment`:

- `pathtracing_enabled`: on.
- `pathtracing_samples_per_pixel` (1) and `pathtracing_max_bounces` (3).
- `pathtracing_denoiser`: Ray Reconstruction runs inside DLSS, so set the viewport's `scaling_3d_mode` to DLSS (`scaling_3d_scale` 1.0 gives DLAA). With any other scaling mode the path tracer runs without a denoiser.
- `pathtracing_sky_shader_enabled`: camera rays see the sky shader exactly; needed for path-traced clouds.

```gdscript
var env := $WorldEnvironment.environment
env.pathtracing_enabled = true
env.pathtracing_samples_per_pixel = 1
get_viewport().scaling_3d_mode = Viewport.SCALING_3D_MODE_DLSS
get_viewport().scaling_3d_scale = 1.0
```

`Viewport.use_pathtracing = false` keeps a small render-to-texture viewport rasterized.

## Settings

Path tracer settings live under **Project Settings > Rendering > Pathtracing** (`rendering/pathtracing/...`). Each feature page names its setting or node property. [Open worlds]({{< relref "features/open-worlds" >}}) lists settings for large scenes. Every setting with its default: [Settings]({{< relref "settings" >}}).

## Physics

Choose `PhysX` or `Jolt Physics` in **Project Settings > Physics > 3D > Physics Engine**. See [Physics]({{< relref "features/physics" >}}).

## Test scenes

Small projects under [`examples`](https://github.com/pcanilho/berlenga/tree/main/examples) show how a scene is put together. Each area has a bench project under [`docs/bench`](https://github.com/pcanilho/berlenga/tree/main/docs/bench):

```sh
godot --path docs/bench/landscape
godot --path docs/bench/open_world --gpu-profile -- --count=100000
```

## C++ and Rust

Game code can be written in C++ ([godot-cpp](https://github.com/godotengine/godot-cpp)) or Rust ([godot-rust](https://godot-rust.github.io)) as a GDExtension, with every Berlenga class available.

- **API files**: `extension_api.json`, `gdextension_interface.json` and `gdextension_interface.h`, from the same build as the editor. Each release has them as `berlenga-gdextension-api-<version>.zip` ([Download](#download)), or the editor writes them into the current folder:

  ```sh
  godot --headless --dump-extension-api \
    --dump-gdextension-interface --dump-gdextension-interface-json
  ```

- **C++**: put `extension_api.json` and `gdextension_interface.json` in one folder and pass it to godot-cpp's SCons build.

  ```sh
  scons gdextension_dir=path/to/api target=template_debug
  ```

  ```cpp
  #include <godot_cpp/classes/weather_map3d.hpp>

  WeatherMap3D *weather = memnew(WeatherMap3D);
  weather->set_cloud_cover(0.65);
  add_child(weather);
  ```

- **Rust**: turn on `api-custom-json` and `experimental-godot-api` (some Berlenga classes extend experimental Godot classes), and point the build at the files.

  ```toml
  [dependencies]
  godot = { version = "0.5", features = ["api-custom-json", "experimental-godot-api"] }
  ```

  ```sh
  export GDRUST_GODOT_API_JSON=path/to/api/extension_api.json
  export GDRUST_GODOT_INTERFACE_JSON=path/to/api/gdextension_interface.json
  cargo build
  ```

  ```rust
  use godot::classes::WeatherMap3D;

  let mut weather = WeatherMap3D::new_alloc();
  weather.set_cloud_cover(0.65);
  self.base_mut().add_child(&weather);
  ```

- **DLSS**: the Streamline and DLSS classes are in every platform's API files but only work on Windows; on other platforms they give no DLSS.
- **Precision**: single and double precision builds each have their own API files, `berlenga-gdextension-api-<version>.zip` and `berlenga-gdextension-api-double-<version>.zip`. For the double editor, build godot-cpp with `precision=double` or godot-rust with `double-precision`.
- **After an editor update**: dump the new files and rebuild the extension.

## Build from source

As Godot, for example `scons platform=linuxbsd target=editor`. Builds without the PhysX SDKs skip that module ([modules/godot_physx/README.md](https://github.com/pcanilho/berlenga/blob/main/modules/godot_physx/README.md)). Release flags: [release.yml](https://github.com/pcanilho/berlenga/blob/main/.github/workflows/release.yml).
