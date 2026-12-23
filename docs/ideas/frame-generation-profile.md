# Frame generation and the NVIDIA driver's profiles

Research note and design, 23 Dec 2026. Follows docs/ideas/frame-generation.md. The problem: DLSS Frame Generation ran
without an error (status 0, 2x) on an RTX 4090 and showed one frame per rendered frame. The user had turned on NVIDIA
Smooth Motion for all programs in the driver.

## What the logs say

- 9 Dec: with Smooth Motion off for the program's own profile, the same scene showed 2.00 frames per rendered frame
  (22 to 44 fps, windowed). Nothing else was changed for that run but the DLSS overrides, set to follow the application.
- 9 Dec before that, and again on 22 Dec, 1.00. Both logs hold `NvAPI_DRS_FindApplicationByName -166`
  (`NVAPI_EXECUTABLE_NOT_FOUND`): the driver had **no profile for this executable**, so the global one applied.
- Both also hold sl.dlss_g's `Using multi-frame count override from global profile`. In the 9 Dec log NGX prints the
  values it read: multi-frame count 0 and mode 0, which are "not forced". So that line alone does not show a forced
  value; it only shows that no application profile answered. The 22 Dec log does not print the values.

Smooth Motion is therefore the likely cause and the overrides an unlikely one. This is inference from two logs and one
good run; the 4090 run below settles it.

## Sources (newest first)

- **NVAPI R620** (NVIDIA/nvapi, 10 Nov 2026, `nvapi.h`, `NvApiDriverSettings.h`,
  [GitHub](https://github.com/NVIDIA/nvapi)): driver settings (DRS) live in a global profile and in application
  profiles. `NvAPI_DRS_FindApplicationByName` with a full path "will always return the profile the driver will apply";
  `NvAPI_DRS_CreateApplication` recommends the absolute path. Ids of the frame generation overrides: mode
  `0x10308298` (0 not forced, 1 off, 2 on, 3 auto, 4 dynamic), multi-frame count `0x104D6667`, dynamic count
  `0x10562D0F`, dynamic target rate `0x10CF4125`. Smooth Motion is not in the header.
- **Streamline 2.14.16** (16 Oct 2026, programming guides and headers,
  [GitHub](https://github.com/NVIDIA-RTX/Streamline)): no call or state field reports a driver override or Smooth
  Motion. `DLSSGState::numFramesActuallyPresented` is the one figure that shows frames went missing. The Reflex guide
  itself sends developers to a per-program driver profile for its test overlay.
- **NVIDIA Profile Inspector** (Dec 2026 source, [GitHub](https://github.com/Orbmu2k/nvidiaProfileInspector)):
  "Smooth Motion - Enable" is `0xB0D384C0`, 0 off, 1 on, driver 571.86 and newer. Other tools use the same id
  ([open-shaders PR 664](https://github.com/alandtse/open-shaders/pull/664), which also turns its own frame generation
  off when it finds Smooth Motion on; [AnyXboxX PR 380](https://github.com/LooperSalty/AnyXboxX/pull/380), which writes it at
  launch and reports that no administrator rights are needed on driver 621.24).
- **NVIDIA driver README 595.58, Smooth Motion**
  ([link](https://download.nvidia.com/XFree86/Linux-x86_64/595.58.03/README/nvpresent.html)): for games *without* DLSS
  Frame Generation; it "overrides the application's presentation to inject additional frames".
  [NVIDIA's announcement](https://nvidia.com/en-us/geforce/news/nvidia-app-global-dlss-overrides-rtx-40-series-smooth-motion)
  says the same of the games it is for, and says nothing about running both.
- **Godot's OpenGL backend** (`GLManagerNative_Windows::_nvapi_setup_profile`): the precedent in this engine. Every
  start with the Compatibility renderer registers an application profile and turns threaded optimisation and windowed
  G-SYNC off in it. The Vulkan and Direct3D 12 backends had none.
- **Unreal Engine and its Streamline plugin**: no public source found that they write a driver profile or detect Smooth
  Motion. NVIDIA ships profiles for released games inside the driver, which is why those have one and a new game has not.

## Design

`NvidiaDriverProfile` (`drivers/streamline/`) runs at startup, before Streamline, NGX and the graphics driver load,
in the editor and in exported games alike, on Windows, when `sl.dlss_g.dll` is next to the executable:

1. Find the profile the driver applies to this executable's full path.
2. Decide what to pin to 0 in it. A setting the user made for this program is never touched.
   - Smooth Motion: always, even while it is off, so that turning it on for all programs later does not break this one.
   - Frame generation mode: when the global profile says Off, or Dynamic on Vulkan (Streamline: Direct3D 12 only).
   - The multiplier overrides: left alone. A player's "4x everywhere" is their choice and frame generation runs with it.
3. Without a profile, make one: named after the project in an export, after the engine for the editor's executable
   (it runs every project), holding the full path. The global profile is only ever read.
4. Save, load again and read back. One write per executable path; later starts only read.

`rendering/streamline/frame_generation_driver_profile` (on) turns the writing off. `BERLENGA_DRIVER_PROFILE` is for
tests: `off` (read and print), `on`, `strict` (pins the multiplier overrides too), `restore` (removes the pins).

**Detection.** Every 240 rendered frames the engine compares frames presented with frames rendered. Under 1.1 it warns
once with the best reason it has: Smooth Motion still on (and where), a mode override, a profile written in this very
run, `NvPresent64.dll` in the process, or none of these. `Streamline.get_frame_generation_state()` carries the same
facts for a game's settings menu. When the driver refuses the write, the warning says so and names the way out.

**OpenGL backend.** It looked its profile up by the project's name. It now uses the profile the driver applies to the
executable when there is one, or its settings would land in a second profile that a full path entry overrules.

## Open until the 4090 run

- Whether the driver uses a profile written in the same start, before it loads, or only from the next start.
- That Smooth Motion alone explains 1.00 (strict mode separates the multiplier override).
- Whether a normal user account may save driver settings on this driver.
