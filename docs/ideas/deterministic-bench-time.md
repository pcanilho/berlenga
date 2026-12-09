# Deterministic bench time

Problem (8 Dec 2026): stills from one bench differed between two launches of the same command line. The
shadow_cache bench gave one of two images (1,055 px on swaying plants). `--fixed-fps 30` fixes the step, but not
the origin: shader `TIME` counts every engine frame since boot, and the bench's first frame landed on engine frame
N in one launch and N + 1 in the next. Every material, sky and fog shader that reads `TIME` (wind, water, clouds)
then sat one step apart at the same bench frame. That breaks every exactness gate (perf_gate image pairs, PT
repeatable frames) for no reason in the code under test.

## What other engines do

- Unreal: `-benchmark -fps=N` fixes the step (our `--fixed-fps`). Movie Render Queue and Gauntlet perf runs go
  further: they evaluate the world at an explicit sequence time measured from the sequence start, after warm-up
  frames, so the origin is the sequence and not the boot.
- Unity: `Time.captureFramerate` fixes the step only. The load-time offset remains, which is our N vs N + 1 case.

So a fixed step is half of it. Time has to be anchored to the bench's own clock.

## What the fork does

- `RenderingServer.set_shader_time(seconds)`: the next drawn frame uses this `TIME`, and later frames advance by
  their step as usual. It is applied in `RenderingServerDefault::_draw()` before `begin_frame()`, under a mutex,
  so a call from the main thread is safe with a render thread. It reaches every `TIME` user: raster materials, the
  path tracer's hit groups, sky and fog, because they all read the compositor's total time.
- Benches call `_bench_time(0.0)` at the top of `_ready()`, so `TIME` starts with the bench. That covers grass,
  plants, landscape, cages, dynamic_blas, sky, async_sky and shadow_cache.
- Grass also re-anchors at each `--shots` shot (100 s x shot index) and after the weather sky's readiness wait in
  timed windows (+50 s). Those waits last a different number of frames from launch to launch.

## Rule for bench owners

Anchor `TIME` after any wait whose length varies (pipeline compiles, `_pt_ready`, sky bakes, streaming), with
`_bench_time(fixed value)`, before the frames a still or a gate depends on. Run with `--fixed-fps 30` for stills.

## Limits

Only shader `TIME` is fixed. Animation advanced on the CPU by process delta during load stays launch-variant:
weather map advection, PhysX water, cloud drift in scripts, and anything stepped by `_process(delta)`. Such benches
must drive those parts from the bench frame, as shadow_cache does with its movers, or freeze them for stills.
