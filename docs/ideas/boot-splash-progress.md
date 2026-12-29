# Boot splash with loading progress and a live mark

Research note, 8 Dec 2026, written before the code. Choice made 8 Dec: progress hairline with a game hand-over, plus a
short live intro of the silver mark.

## Why

The boot splash is one still image. `Main::setup_boot_logo()` hands it to
`RenderingServer::set_boot_image_with_stretch()`, which blits it once and presents. `Main::start()` then loads the
main scene with a blocking `ResourceLoader::load()` and adds it, which runs every `_ready()`. Nothing redraws the
splash until the first real frame. A heavy scene (a procedural bench with synchronous path tracing shader compiles and
cold caches) sits on a still image for about a minute with no sign of life.

## What others do

- **Upstream Godot.** Same one-shot image, settings `bg_color`, `image`, `stretch_mode`, `minimum_display_time`.
  Proposal godot-proposals#14166 (scene as boot splash, with a progress bar) was closed in February 2026: the splash is
  the gate while the engine sets up, and loading screens belong in the game's first scene. No PR adds progress.
- **Unreal Engine 5** ([PSO precaching](https://dev.epicgames.com/documentation/unreal-engine/pso-precaching-for-unreal-engine),
  [shader stutter post, 2025](https://www.unrealengine.com/en-US/tech-blog/game-engines-and-shader-stuttering-unreal-engines-solution-to-the-problem)).
  Objects created during a map load precache their pipelines while the loading screen is up. The loading screen stays
  until `FShaderPipelineCache::NumPrecompilesRemaining()` reaches zero, with a time limit so a game can start with
  compiles still outstanding. Epic expects under a minute on an empty driver cache.
- **Unity 6.** The splash is optional on every plan; Unity's own splash animates a logo and its loading runs behind
  it.
- **Shipped games.** A short engine mark (about 2 s, skippable), then the game's own loading screen with a real bar,
  often labelled "compiling shaders" on a first launch.

## Design

The splash stops being a one-shot blit and becomes an overlay the engine draws on every frame until hand-over
(`BootSplash`, an internal node on the root window, top canvas layer). It draws the same image, colour and stretch as
the boot blit, in window pixels, so the change from blit to overlay is invisible.

Main scene load becomes threaded (`ResourceLoader::load_threaded_request`), so the engine keeps iterating and the
overlay redraws while the scene loads.

One hairline under the lockup moves forward only. Phases and their share of the line:

| Phase | Signal | Share |
|---|---|---|
| Loading | `load_threaded_get_status()` progress, determinate | 0 to 0.55 |
| Game | the game's own `SceneTree.set_boot_splash_progress()`, determinate | 0.55 to 0.8 |
| Compiling pipelines | `RENDERING_NOT_READY_PIPELINE_COMPILATION`, completed compiles from `get_rendering_info(PIPELINE_COMPILATIONS_*)` | 0.8 to 1 |
| Preparing path tracing | `RT_SHADER_COMPILATION`, `RT_PENDING_SURFACES` | 0.8 to 1 |

The compile phases have no known total on main (PR 442's recorded variant list adds one later), so their share
eases toward its end as compiles complete and snaps to the end when the bits clear. The splash is released once the
reasons stay clear for a run of frames: the path tracer's bits flip before they settle, so one clear frame is not
enough. `RT_STALE_GEOMETRY` is ignored because animated scenes keep it set.

A label under the line names the phase in plain words. No numbers, no hardware.

### Hand-over

- A game with its own loading screen calls `SceneTree.release_boot_splash()` (for example in its first scene's
  `_ready()`); the overlay fades out over a few frames.
- A game that reports `set_boot_splash_progress(fraction, text)` holds the splash until it reports 1 or releases it.
- Otherwise the splash releases itself when the scene is ready to draw, or after `ready_timeout`.
- `boot_splash_finished` fires when the overlay is gone.

Heavy work inside `_ready()` still blocks the main thread and freezes the line. The engine cannot draw while it is
blocked; the guide says to spread such builds over frames or threads and report them.

### Live mark

Engine marks in shipped games are almost always pre-rendered video. Ours is drawn live, because the engine drawing
its own logo is the point. The mark (open ring, ladder tower, beam, hill) is built at start from its outline, embedded
in the binary: the face is the outline inset by the bevel width (`Geometry2D::offset_polygon`), joined to the full
outline one bevel depth back, then the sides. Silver is a metal with a low roughness; the look of the approved renders
came from a gradient reflection card. Live, the same card is a bright band in a small sky shader, swept across the
reflection over about 2 seconds (a studio light sweep, the usual product and logo reveal). The mark then settles into
the still lockup with a crossfade. A key or click skips the sweep; loading carries on. Rendered in its own small
raster sub-viewport, so it adds a handful of pipelines and never path traces. It is only shown with the default
splash.

### Settings

- `application/boot_splash/show_progress` (on). Off: the upstream path, unchanged.
- `application/boot_splash/wait_until_ready` (on): hold until pipelines and path tracing are ready.
- `application/boot_splash/ready_timeout` (120 s).
- `application/boot_splash/ready_frames` (30): clear frames in a row before release.
- `application/boot_splash/intro` (on): the live mark, default splash only.

The overlay is skipped in headless runs, in the editor and the project manager, and when no main scene is set.

## Shader compile progress (8 Dec 2026, evening)

Paulo asked for the splash to cover shader compiles, look modern, and follow how the best games and engines do it. A
bench sat on a grey window for over two minutes while pipelines compiled, because benches had opted out of the splash so
their stills would not hold it.

### What current games and engines do (latest first)

- **Advanced Shader Delivery (Microsoft, Nov 2026).** 74 games in the Xbox app on PC ship precompiled shaders,
  including Call of Duty: Black Ops 7 and Modern Warfare 4, Crimson Desert, Kingdom Come: Deliverance II, STALKER 2 and
  Oblivion Remastered ([list](https://developer.microsoft.com/en-us/games/articles/2026/11/great-games-that-load-faster-with-advanced-shader-delivery/)).
  The best compile screen is none, which needs a store and a driver path we do not have. For everyone else the
  compile stays on the player's machine.
- **Modern Warfare 4 (Oct 2026).** Shader preloading in the launcher before Play; Steam still compiles once at first
  launch ([report](https://www.scenegamers.com/en/artikel/modern-warfare-4-das-nervige-compiling-shaders-auf-dem-pc-ist-geschichte.html)).
- **Phantom Blade Zero (2026).** Full-screen key art, "Compiling Shaders..." with a percentage and a thin bar under it,
  cannot be skipped ([guide](https://allthings.how/phantom-blade-zero-compiling-shaders/)). The common shape in 2025-26
  releases: one quiet line, a label, a percentage.
- **Unreal Engine 5.6/5.7.** Hold the first loading screen until `FShaderPipelineCache::NumPrecompilesRemaining()` is
  zero, global shaders included; budget under a minute on a cold driver cache
  ([docs](https://dev.epicgames.com/documentation/en-us/unreal-engine/pso-precaching-for-unreal-engine)). Epic, on the
  forum: this is the recommended approach, and their own projects let it run on every launch
  ([thread](https://forums.unrealengine.com/t/pso-precache-loading-screen/2658405)). No built-in bar; a game
  divides the remaining count against its start.
- **What players dislike** (PC Gamer, Aug 2025, [article](https://www.pcgamer.com/games/the-compiling-shaders-screen-is-the-worst-screen-in-gaming-heres-how-to-make-it-suck-less)):
  raw counts such as "1,239 of 22,594 shaders" and a screen with no sign of life.
- **Linear progress style.** Material 3's 2024 update gives the line rounded ends, a gap between the filled part and
  the rest of the track ([Flutter notes](https://docs.flutter.dev/release/breaking-changes/updated-material-3-progress-indicators)).
  Harrison et al. ([CHI 2010](https://www.chrisharrison.net/index.php/Research/ProgressBars2)): a pattern moving
  backwards over the filled part makes the same wait feel shorter.

### Design

- **Two segments** on one line: loading (scene, then the game's own progress), then shaders. A phase never resets the
  line, and each segment reads on its own. Gap and rounded ends as in Material 3; silver fill to match the mark.
- **Caption** under the line: the phase in spaced capitals on the left ("LOADING", "COMPILING SHADERS", or the game's
  own text) and a percentage on the right. No counts.
- **Real numbers.** New `RenderingServer.get_rendering_info()` values `RENDERING_INFO_PIPELINE_COMPILES_IN_FLIGHT`
  and `RENDERING_INFO_PIPELINE_COMPILES_FINISHED` count raster pipelines (`PipelineHashMapRD`) and path tracing
  variants (the `PT_PIPELINE` start and landing points, recorded precompiles included). The shader share is finished
  over finished plus in flight since the splash started, held below 98% until the not-ready reasons clear. With a
  warm cache nothing is queued: the segment fills as the frames clear and shows no percentage.
- **Sheen** running backwards over the filled part, so a long single compile still shows life.
- **Ring for the default mark** (mocks shown to Paulo 8 Dec; built as the recommended option). The mark is a lighthouse
  in a ring, so with the default splash the progress runs round a thin second ring outside it, from the top clockwise:
  loading takes the first half of the turn, compiles the second. Its head is a lamp whose glow breathes while work
  goes on (the beam turning). The caption sits centred under the lockup with the share of the whole turn. A custom
  splash image keeps the two-segment line.
- **Never in captures.** The splash draws into a viewport of its own that composites over the window after the root
  viewport (a transparent viewport's screen blit now alpha blends over earlier blits to the same window). Root
  viewport textures, stills and Movie Maker never hold it, so benches no longer opt out: they show the splash until
  rendering is ready. The Compatibility renderer presents each window once, after the last viewport that draws to
  it, and blends a transparent one over the earlier blits as the RD blit does, so the splash runs there too.
- **Fixed rate (`--fixed-fps`).** The frame that adds the scene waits for its load, as Godot's own start and Movie Maker
  do. Before (24 Dec), the splash drew two or three frames while a small scene loaded, by how fast the thread was, and
  shader `TIME`, physics and the frame count ran on in them: a still at frame N of a bench in the wind was one of two
  pictures from launch to launch, a frame apart (`docs/bench/mobile_parity --subject=grass`). Of 26
  launches, 3 started a frame off before and none do now. The line stands still while such a run loads its scene.
- **Slow frames.** Ready also when two clear frames span half a second, so a path traced bench at seconds per frame
  is not held for 30 frames.

A compile that blocks the main or render thread (synchronous path tracing compiles) still freezes the window: nothing
can draw then.

## Web and every exporter (13 Dec 2026)

Asked: "All exporters need to use the best design." Until then the splash above ran only with the RD renderers, and
the Web export still showed Godot's page: the splash image and a browser `<progress>` bar while the game downloaded,
then the engine's one-shot image under the Compatibility renderer, which is the only one on the Web.

What others do on the Web, checked 13 Dec:

- **Godot** ([Custom HTML page for Web export](https://docs.godotengine.org/en/stable/tutorials/platform/web/customizing_html5_shell.html)):
  the page owns the loader until `startGame()` resolves; `onProgress(current, total)` reports the download. A game can
  replace the whole page (`html/custom_html_shell`) or add to it (`html/head_include`).
- **Unity 6** ([Web templates](https://docs.unity3d.com/Manual/web-templates-structure.html)): the same split, a
  template page with `createUnityInstance(..., onProgress)` drawing the loader, swappable per project.
- **Browsers** ([web.dev, animations overview](https://web.dev/articles/animations-overview)): opacity and transform
  animations run on the compositor, so they keep moving while the page's main thread is busy. Starting the engine
  (`callMain`: setup, then the main scene load) blocks the main thread for seconds.

Built:

- The Compatibility renderer runs the splash (desktop, Android, iOS and Web set to Compatibility): ring, lamp head,
  caption and hand-over. The live mark is left out there: its sky radiance does not blur the reflection card into the
  approved gradient, so the silver renders dark (tried roughness 0.08 to 0.4 on llvmpipe GL); the still mark shows.
- The Web page draws the same splash in the engine's pixels (device pixels, the same stretch rect, scale, ring,
  lamp head, caption, or the two-segment line for a custom image) while the game downloads. The download fills the
  first 60% of the loading segment. The page passes `--boot-splash-from=0.6`, and the engine's splash carries on from
  there with no fade-in, in the same place, so the hand-over does not show. The lamp's breathing glow and the sheen
  are compositor animations, so they keep moving while the engine starts. They stop under
  `prefers-reduced-motion`.
- The export page gets the classes `stretch-mode--N`, `default-mark--true|false` and `show-progress--true|false`.
  With `show_progress` off the page keeps Godot's bar.
- Games can still use their own: `html/custom_html_shell` on the Web, the `application/boot_splash/*` settings, or
  their own loading scene with `SceneTree.release_boot_splash()`.


## Steps, never frozen (14 Dec 2026)

Asked, with a Web export sitting at "LOADING 36%": "could we actually display the current step in the loading? it just
seems stuck which is bad UX?" Paulo picked option A on the card: name each step, and never let the splash freeze.

What others do, checked 14 Dec, latest first:

- **PC Gamer, Aug 2025** ("The 'compiling shaders' screen is the worst"): players accept the wait when the screen says
  what it is doing and shows it moving (a count or a percent); a bar that stops reads as a hang.
- **Microsoft Advanced Shader Delivery** (DirectX, Aug 2025, Xbox Ally): ship precompiled shaders so the step mostly
  goes away; where it cannot, it is named.
- **Unreal Engine 5.4 to 5.6** ([PSO precaching](https://dev.epicgames.com/documentation/en-us/unreal-engine/pso-precaching-for-unreal-engine)):
  the loading screen waits on `FShaderPipelineCache::NumPrecompilesRemaining()` and shows it; the loading screen itself
  runs on its own thread (MoviePlayer / PreLoadScreen) so it keeps moving while the game thread is blocked.
- **Godot Web shell / Unity 6 Web templates**: the page names the download, then the engine start.

Built:

- Step names in the caption: DOWNLOADING (Web page, with percent), STARTING ENGINE (Web page, wasm compile and setup,
  no percent), LOADING SCENE, STARTING SCENE (a frame is drawn naming it before the scene's `_ready()` blocks),
  COMPILING SHADERS, PREPARING PATH TRACING (the path tracer's first build of the scene). A game's own
  `set_boot_splash_progress(f, text)` still replaces the text.
- The Compatibility renderer used to compile every variant of a material's shader in the first frame that drew it,
  so a scene with many materials froze the splash for seconds (120 materials on llvmpipe: one 12 s frame, 33 frames in
  51 s). While the splash is up it now compiles only what is drawn, in the background where the driver has
  `KHR_parallel_shader_compile` (WebGL in Chrome and Firefox, Mesa, NVIDIA), held to 8 ms of issuing per frame and a
  few compiles in flight per core; without the extension, at most 8 ms of compiles per frame (one always goes). Draws
  whose shader is still compiling are skipped, which the splash hides, and the splash waits for them
  (`RENDERING_NOT_READY_PIPELINE_COMPILATION`, compile counters as on RD). Same test: 252 frames, worst 0.3 s.
- After the splash nothing changes: compiles happen on the spot as before, and one still in the background is waited for.
- Left: a game's own long `_ready()` still blocks the main thread; the frame before it names the step. A loading thread
  like Unreal's would need the splash drawn off the main thread.

## Android, from the first frame (20 Dec 2026)

Asked: "Do we have an android export template? If not, please do it using our loading screen design." The template
existed and ran the engine's splash, but the first second or two of a launch were Android's: the system splash
(the app icon on its background colour) while the process starts and `Main::setup` runs, then the engine's one-shot
boot blit while `Main::setup2` creates the renderer. The ring only appeared once the main loop ran.

What others do, checked 20 Dec:

- **Android 12+ SplashScreen API** ([developer.android.com, Splash screens](https://developer.android.com/develop/ui/views/launch/splash-screen)):
  every app gets a system splash from launch until its first frame; the theme sets its background colour
  (`windowSplashScreenBackground`) and icon (`windowSplashScreenAnimatedIcon`), and the app's first frame replaces it.
- **Godot** keeps the system splash up until the engine runs (`--disable_godot_splash`) or shows the boot image blit.

Built:

- `BootSplashView` (Kotlin, in the Android library) draws the engine's splash in window pixels over the render view
  from the Activity's first frame: the same image and stretch rect, the ring and its breathing lamp head at the start
  of the turn (or the empty two-segment line for a custom image), and the caption STARTING ENGINE, as the Web page
  names the same step. When the main loop starts, the engine's splash is drawing underneath in the same place, and the
  view fades across to it (350 ms) and removes itself.
- The engine starts with `--boot-splash-from=0`: nothing is measured before it, so the ring carries on from its
  start, and the line does not fade in a second time (`BootSplash::carried_on`).
- The export writes `--boot_splash_android <#bg>,<stretch>,<filter>,<default mark>` to the command line and the
  splash image to `assets/_bs_.png` when `application/boot_splash/show_progress` is on (default). The system splash
  then has no icon and, in Gradle builds, the boot splash colour, so the player sees one splash. A splash icon or
  colour set in the preset still wins; the legacy (non-Gradle) build keeps the launcher icon's background colour for
  the system splash, which it cannot change.
- `splash_screen/disable_godot_boot_splash` keeps Godot's behaviour (the system splash until the engine runs).

## One scale for every screen (28 Dec 2026)

Asked, from an iPhone: "the letters stating what is being loaded are too small. Maybe the whole thing should scale with
screen size?" The default mark was drawn at 800 x 600 window pixels whatever the screen, and the caption at 11 pixels,
stepping up only with the window's height: 11 pixels on a 460 ppi phone is under 4 points.

What others do, checked 28 Dec:

- **Unreal Engine** ([DPI scaling](https://dev.epicgames.com/documentation/en-us/unreal-engine/dpi-scaling-in-unreal-engine)):
  the interface is laid out once and scaled by a curve over the window; its page calls the shortest side the most
  common rule.
- **Xbox Accessibility Guideline 101** ([text display](https://devdocs.xbox.com/build/game-principles/accessibility/xag-deep-dives/xag-101-text-display.md)):
  text at least 18 pixels tall on a PC at 1080p and 36 at 4K, and on phones growing with the screen's density.
- **Apple, Designing for games** ([text sizes](https://developer.apple.com/design/human-interface-guidelines/designing-for-games)):
  at least 11 points on iPhone and iPad, 10 on the Mac.

Built:

- One scale for the whole splash (`BootSplash::get_ui_scale()`): the window's shorter side over 1080, or the display's
  density where that is larger (phones, tablets, HiDPI laptops), never below 1, and never more than fits the 800 x 600
  canvas in the window. Mark, ring, lamp, lettering, caption and the custom image's line all use it.
- The caption is 20 pixels at scale 1 (was 11). A 2868 x 1320 phone gets 44 pixels (14.7 points) on its side
  and 33 (11 points) upright; 4K gets 40.
- `main/splash.png` holds the canvas at three times its size (`misc/scripts/make_boot_splash_image.py`), and the engine
  resizes it once (Lanczos) to the pixels it covers, so it is sharp at every scale. The live mark's view follows.
- The Web page, Android's `BootSplashView` and the iOS launch screen repeat the rule, so each hand-over stays in place.
  On iOS the launch image is a box of at most 800 x 600 points that fits the screen, the same rule in points.
- The editor's and the project manager's own splash are unchanged, and a custom image keeps its stretch mode.
