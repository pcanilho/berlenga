# Using a GPU slot well

A slot is a stretch of time in which a real graphics card is free for measurements. This page holds what stays true from slot to slot.
The dated plan is in [GPU-SLOT-NEXT.md](GPU-SLOT-NEXT.md).

## Before the slot

1. **Finish one build.** One editor, checked, with everything that is to be measured. No build per commit, and no waiting for a newer one with the card idle.
2. **Write the list** as a `slot.json` for [tools/run_slot.py](../tools/run_slot.py). Order it by what the answer decides, not by who asked.
   Every row says its question, its minutes (from the last run's log, or marked as a guess) and the log lines that prove it ran as meant.
3. **Check the list without a card:**

   ```sh
   python tools/run_slot.py slot.json --check --exe main=<editor> --repo main=<worktree of the build's commit>
   ```

   It must print `SLOT_CHECK PASS`. It finds arguments, settings and variables the build does not know, missing files, pictures written twice, and proof lines that neither the bench nor the engine prints. When a bench script comes from another commit, name that commit for every bench in the list, not only the first.
4. **Compare each row with what ships.** See "Measure what ships" below.
5. **Queue more than fits:** at least 40 minutes of rows that can wait, so that the end of the slot is not idle.

## During the slot

```sh
python tools/run_slot.py slot.json --until 15:30Z --wait --exe main=<editor> --repo main=<worktree> --out <folder>
```

- Change orders by editing the list. The runner reads it before every launch; a launch is never stopped for a new order.
- A row whose program is not there yet waits by itself. Unpack a build under another name and rename its folder when it is whole.
- `status.json` in the output folder says how each row ended: lived, lost (the device), failed, stopped (time, silence or memory) or void.
- A row with a mistake in it, or a list that does not read, is skipped with a message. The runner goes on.
- The runner stops only programs it started. If another editor or game is open, it ends without touching it.

## Proof

- **Every switch prints its state,** the default included: `shadow rays walk through gas in form 0`, not only a line when somebody changes it. The row names that line in its `needs`. A switch without a line gets one before the slot.
- A log that does not show its switch was on is void, whatever it measured. The same goes for a wrong render size, an `ERROR` line, or a clock that stood still.
  The runner looks for the row's `needs` and for lines that start with `ERROR:`. Lines that are known and harmless go into `errors_ok`. The render size and the clock need a line in `needs`.
- Give the mean frame, not the median, when a technique works every second frame (far shadows, the sky). The median shows only one kind of frame.
- A build's first launch compiles its shaders, and draws with slower stand-ins meanwhile. Ask for the benches' `TIMING_SHADERS ready` line in `needs`: without it the raster valley read 34.9 ms instead of 19.1.
- A speed-up shows three numbers: how many of what it should reach, the milliseconds expected, the milliseconds measured.
- Reaches its share but gains nothing: off, with the reason. Reaches too little: not done.
- Judge the distance to a frame-time target without `--gpu-profile`. Its timestamps keep async work from running beside the rest. Use it for the shares of the passes.
- Compare only pictures and times of the same render size, weather and shot length.

## Measure what ships

A bench has settings and habits of its own. Each of these gave a wrong picture on 24 December 2026:

| The bench | A player gets | What to do |
| --- | --- | --- |
| Stopped the wind and held the weather before the timed frames | Both run | `--go`, and a proof line that the clock ran (`GRASS_CLOCK`, `REALTIME_CLOCK`) |
| Stood still in every timed shot | Walks. The valley took 32 ms standing and about 200 ms walking, and nobody knew | At least one walk a scene, dry and in rain |
| Walked in the mode for stills, which fills every plant tile at once | Tiles arrive over many frames | Walk with streaming as in play; keep one shot in the old mode to compare with older figures |
| Draws on the main thread, the engine's default | A game may ship with `rendering/driver/threads/thread_model` on separate | A pair with `--render-thread separate`. Standing views showed no difference (18.5 and 18.5 ms, 31.8 and 31.8 ms, 20.2 and 19.7 ms), so only rows where the processor waits for the card need it |
| Leaves the generated trees out of the valley (`--trees=none`) | The valley with its trees | One as-played row with `--trees=generated`, and "without trees" beside every figure taken without them |
| Set the physics to at most 3 steps a frame | The engine's default is 8, unless the project sets it | Compare the project settings of bench and game before the slot |

Before a list is final, compare the bench's `project.godot` and its command line with the game's `project.godot`, setting by setting. Judge by the game's value, or print both.

## Reading a slow frame

1. Compare the frame with the card's total. If the frame is much longer, the time is on the processor or in work outside the measured view.
2. For the processor: `BERLENGA_FRAME_CPU_STATS=60`, then `FRAME_CPU` (physics, process, drawing) and `FRAME_CPU_NODES` (which node, how many steps). The valley's slope took 61 to 122 ms while the card needed about 30: one node's physics steps were the rest.
3. For the card: `--gpu-profile`, and read the whole list, not only the passes one expects. The walk's 278 ms were two height maps for rain and snow shelter, drawn again at every step in dry weather.
   With the profiler on, the walk took 326 ms, without it about 200: take shares from the profiler, not frame times.
4. When two shots with the same settings differ by more than the effect, there is no result. Look for what grows over the launch.

## Where a slot's time goes

Measured on 24 December 2026 (RTX 4090, 176 minutes): the card was busy in 35% of the samples.

| Wait | How long | What to do |
| --- | --- | --- |
| Compiling the path tracer | about 2 minutes for each new shader version; 31 minutes or more in that slot | Keep the shader caches between rows. The benches set `rendering_device/pipeline_cache/max_size_mb` to 8192, as one valley launch uses more than the default 1024. A log with "This launch alone uses more pipelines" means that the next launch starts cold. |
| Timing a first start | - | `BERLENGA_SHADER_SALT=N` with a new N makes the scene's and the canvas's fragment shaders new to every cache, the driver's too. Vertex, compute and ray tracing shaders stay as the driver knows them. Without it a second build's first start is only half cold. |
| Loading the valley scene | 95 seconds a launch | One launch per scene and renderer, with `--shots`. |
| Placing plants at a new view | 4 and 8 minutes in one launch | Sort the shots by view. |
| Growing plants for a new build | about 5 minutes, once | Let the first row that needs them pay for it. |
| Nothing queued | 16 minutes | `--until`, and rows that can wait. |

## Crash tests

- One question a launch.
- **Run a control beside every cure:** the unchanged build with nothing set, launched between two launches of the cure. The control must crash and the cure must live twice. Otherwise nothing is shown.
- The control is the old build, not the new one with a switch back to the old code. A switch often brings back only half of it.
- When several switches together cure the crash, split them: each alone, then the control. On 24 December seven changes came down to one in five launches.
- Build the fallback into the same editor as a switch, and put its rows in the list with `"if"`, so that a cure that fails does not end the slot.
- Try a cure at default settings before the rest of the list, as every later row depends on it.
- Stop after 60 traced frames: the crash comes within the first few.
- Look at the driver version and its known issues before bisecting the engine.
- Find out first whether the crash depends on what a cold start compiles.

## Nsight

- When to use it, how to take a capture and what the usual patterns lead to: [NSIGHT.md](NSIGHT.md), with [tools/nsight.py](../tools/nsight.py).
- Never together with `--gpu-profile`. Start with `--start-after-frames`, not after milliseconds.
- Check in the first trace that the shader profiler is on before taking more.
