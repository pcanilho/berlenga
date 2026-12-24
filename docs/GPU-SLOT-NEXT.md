# The next GPU slot

Written on 24 December 2026, after the slot of that afternoon. This page changes with every slot; the rules are in [GPU-SLOTS.md](GPU-SLOTS.md).

## What the last slot showed

Integration build `46c191a710`, drawn at 1920x1080 for 2560x1440, clocks running, without the profiler. The valley without its trees. Target: 16.7 ms.

| View | Mean frame |
| --- | --- |
| Meadow, raster | 18.0 to 18.5 ms |
| Meadow, path traced | 31.8 ms |
| Valley from above, raster | 20.2 ms |
| Valley from above, raster, ground drawn from stored pages (a test switch) | 13.6 ms |
| Valley floor, raster, standing | 31.6 ms |
| Valley floor, raster, walking | 197 and 202 ms |
| Valley slope, raster, standing, profiler on | 61 to 122 ms |
| Valley, path traced, without the sky ray's walk through gas | 49 ms |

- **The lost device in the path traced valley** comes with the sky ray's walk through simulated gas. Without that walk the valley lived twice, and the control between them was lost. A rewritten walk is in the next build. It is a candidate, not a proven cure.
- **Walking** is slow because of the height maps for rain and snow shelter. The next build rests them while nothing falls.
- **The slope** is slow because of leaves and seeds on the processor, 39 to 78 ms a frame. The next build has a cheaper river lookup for them.
- Async compute saves 1.3 to 2.5 ms in the raster meadow. A separate render thread changes nothing in standing views.

## The next build

It needs a finished editor and a green full check. In this order:

| Launches | Question | Minutes |
| --- | --- | --- |
| Valley path traced at default settings, then the control | Is the lost device cured? | 13 |
| Meadow raster and path traced, valley raster, as played | How far from 60 frames a second? | 13 |
| Valley floor on foot: dry, on a separate render thread, in rain | Did the shelter maps' rest cure the walk? What does rain cost? | 25 |
| Valley slope standing, on a separate render thread | What is left without the slow lookups? | 10 (guess) |
| Three scenes with the profiler | Which passes changed? | 6 |
| Valley with its trees, raster | What do the trees cost, and what do the tree changes reach? | 8 (guess) |
| Valley path traced, 22 shots | The second launch of the cure, and the first full figures | 18 (guess) |
| Valley raster, 55 shots | Floor and slope, and what each change gives | 24 (guess) |

That is about 2 hours, or 1 hour 35 minutes without the last row. If time is left, in this order: which half of the gas change was the cure, fewer bounce rays in the meadow, drifting seeds in fixed numbers, plants in compute, leaves at half size.

## Open

- Walking in rain or snow still draws one shelter map every frame.
- Frame time and look of the change for black gaps between fallen blocks, on the real valley floor.
- Why one valley launch needs more than 1 GB of compiled shaders. Players would compile again too.
- Placing plants uses 9 of 32 processor threads. More while a scene loads is proposed, not built.
