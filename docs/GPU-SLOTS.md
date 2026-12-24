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
4. **Queue more than fits:** at least 40 minutes of rows that can wait, so that the end of the slot is not idle.

## During the slot

```sh
python tools/run_slot.py slot.json --until 15:30Z --wait --exe main=<editor> --repo main=<worktree> --out <folder>
```

- Change orders by editing the list. The runner reads it before every launch; a launch is never stopped for a new order.
- A row whose program is not there yet waits by itself. Unpack a build under another name and rename its folder when it is whole.
- `status.json` in the output folder says how each row ended: lived, lost (the device), failed, stopped (time, silence or memory) or void.
- The runner stops only programs it started. If another editor or game is open, it ends without touching it.

## Proof

- A log that does not show its switch was on is void, whatever it measured. The same goes for a wrong render size, an `ERROR` line, or a clock that stood still.
- A speed-up shows three numbers: how many of what it should reach, the milliseconds expected, the milliseconds measured.
- Reaches its share but gains nothing: off, with the reason. Reaches too little: not done.
- Judge the distance to a frame-time target without `--gpu-profile`. Its timestamps keep async work from running beside the rest. Use it for the shares of the passes.
- Compare only pictures and times of the same render size, weather and shot length.

## Where a slot's time goes

Measured on 24 December 2026 (RTX 4090, 176 minutes): the card was busy in 35% of the samples.

| Wait | How long | What to do |
| --- | --- | --- |
| Compiling the path tracer | about 2 minutes for each new shader version; 31 minutes or more in that slot | Keep the shader caches between rows. The benches set `rendering_device/pipeline_cache/max_size_mb` to 8192, as one valley launch uses more than the default 1024. A log with "This launch alone uses more pipelines" means that the next launch starts cold. |
| Loading the valley scene | 95 seconds a launch | One launch per scene and renderer, with `--shots`. |
| Placing plants at a new view | 4 and 8 minutes in one launch | Sort the shots by view. |
| Growing plants for a new build | about 5 minutes, once | Let the first row that needs them pay for it. |
| Nothing queued | 16 minutes | `--until`, and rows that can wait. |

## Crash tests

- One question a launch. A control without the cure must still crash, or the test proves nothing. A cure has to live twice.
- Stop after 60 traced frames: the crash comes within the first few.
- Look at the driver version and its known issues before bisecting the engine.
- Find out first whether the crash depends on what a cold start compiles.

## Nsight

- Never together with `--gpu-profile`. Start with `--start-after-frames`, not after milliseconds.
- Check in the first trace that the shader profiler is on before taking more.
