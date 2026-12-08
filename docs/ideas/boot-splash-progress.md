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
