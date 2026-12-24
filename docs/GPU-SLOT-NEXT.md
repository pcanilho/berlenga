# The next GPU slot

Written on 24 December 2026. This page changes with every slot; the rules are in [GPU-SLOTS.md](GPU-SLOTS.md).

## What the last slot showed

Integration build `46c191a710`, drawn at 1920x1080 for 2560x1440, with the profiler. Target: 16.7 ms.

| View | 23 December | 24 December |
| --- | --- | --- |
| Meadow, raster | 72.1 ms | 18.8 ms |
| Valley from above, raster | 116.1 ms | 21.0 ms |
| Meadow, path traced | 45.4 ms | 31.2 ms |
| Valley floor, raster | not measured | 48 ms |
| Valley slope, raster | not measured | 53 to 106 ms, growing with time |
| Valley, path traced | 109.8 ms | device lost |

- Kept on: culling plant parts (about 5 ms in the meadow) and plant shadows drawn in compute (about 4 ms).
- Off again: the smaller ground shader round the player, which cost about 6 ms on the valley floor.
- The slope slows down because the physics step grows from 15 to 33 ms, from drifting seeds. The change for it has not run on the card.
- The path traced valley loses the device on its first traced frames. It survives without shader reordering, and without sky light sampling (twice).
  The suspect is the sky's own shadow ray. Not proven.

## Part 1: the crash, and the last build as played

On builds that exist already.

| Launches | Question | Minutes |
| --- | --- | --- |
| Lost device, 4 to 6 launches | Does another form of the sky's ray cure it? | 18 to 28 |
| The three scenes as played, without the profiler | How much does the profiler hide? | 9 |
| Valley on foot | What makes the long frames? | 8 (guess) |
| The usual high view, taken apart | What is its opaque pass made of? | 5 (guess) |
| The slope with the weather | The figure to hold the next build against | 15 (guess) |

## Part 2: the next build

It needs one finished editor with the cure for the crash, the missing counts and a green full check.

| Order | Launches | Question | Minutes |
| --- | --- | --- | --- |
| 1 | Meadow as played, async compute on and off | Is the sky faster beside the other work? | 5 (guess) |
| 2 | Three scenes without the profiler | How far from 60 frames a second? | 13 (guess) |
| 3 | The same three with it | Which passes changed? | 6 |
| 4 | Valley raster, 56 shots | Floor and slope, and what each change gives | 24 (guess) |
| 5 | Meadow path traced, 28 shots | Fewer bounce rays, cheaper leaf shadows | 12 (guess) |
| 6 | The same, 6 stills | Do fewer bounce rays show? | 5 (guess) |
| 7 | Valley path traced, 22 shots | Its first full figures. Only if the crash is cured | 18 (guess) |
| 8 | Valley with its trees | What do the tree changes reach? | 8 (guess) |
| 9 | Slope with a fixed number of seeds | Is the growing physics step gone? | 8 (guess) |

If time runs short, rows drop from the bottom. If time is left: plants in compute, leaves at half size, back-lit crowns.

## Open

- Frame time and look of the change for black gaps between fallen blocks, on the real valley floor.
- Why one valley launch needs more than 1 GB of compiled shaders. Players would compile again too.
- Placing plants uses 9 of 32 processor threads. More while a scene loads is proposed, not built.
