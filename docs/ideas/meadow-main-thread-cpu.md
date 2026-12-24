# Meadow main-thread CPU (23 Dec 2026)

The bamboo meadow without a renderer (headless, two 1/60 s physics steps a frame, 4 cloud cores) spent 25 ms a frame in
physics steps and 0.5 ms in process steps (`BERLENGA_FRAME_CPU_STATS`). About 90% was one node, `LeafFall3D`: up to
12,000 leaves, each reading the wind and integrating its flight in turn on the main thread. Every step also filled one
buffer per leaf kind at the size of the whole budget (ten kinds of 12,000 records, 5.8 MB) and uploaded them all.

## What engines do

- Unity Entities: parallel jobs record changes under a sort key that does not depend on scheduling, and one thread plays
  them back in that order, "making the playback order deterministic"
  (https://docs.unity3d.com/Packages/com.unity.entities@1.3/manual/systems-entity-command-buffer-playback.html).
  Read in parallel, commit in order.
- A step whose result nobody sees need not be uploaded: rendering reads the state once a drawn frame (Fiedler, "Fix Your
  Timestep!", 2004; no newer source changes this).

## What is built

- `_step_ahead()` runs on the worker pool, 128 leaves an item: the wind at each leaf, and for a leaf aloft its flight,
  into scratch. `_step_leaf()` then runs in leaf order on the main thread with everything that needs the order: random
  numbers, settling, lifting, slots, the litter cache. With a fire's indraft the flight stays on the main thread, and a
  script's weather is asked there too.
- One upload a drawn frame. Each kind's buffer holds the leaves it has, doubling when they outgrow it. The frame that
  grows it writes last frame's leaves first, so motion vectors carry over.

## Checks

- Every step worked out twice, on the pool and one by one: 30 million leaf steps, none different.
- 2,226 falling leaves of three kinds, raster, three frames: 0 px different. With TAA the old build differs from itself by
  8 to 169 px from launch to launch while leaves are being added (unused records are never cleared); old against new differs by
  61 to 192 px there and by 0 px once no more are added.

| headless, 4 cores | before | after |
|---|---|---|
| physics steps a frame | 25.0 ms | 6.6 ms |

The memory report (`RD_MEMORY_REPORT=60`) explains the meadow's 90 ms spike every 60 frames: four reports in each timed
window of 240 frames, four spikes, on two launches. Leave it unset for timed runs.

## Read-backs with the render thread separate (23 Dec)

With `--render-thread separate` (`rendering/driver/threads/thread_model=2`) every RenderingServer call that returns a
value stops the main thread until the render thread has run everything queued before it. On the 4090 the meadow took
601 ms a frame that way and 45 ms with the default model: 196,817 `material_get_param()` warnings in one run. WeatherMap3D
copies the sky's cloud and atmosphere parameters into its baking materials (cell table, sky view, sky visibility, shafts)
about 320 times a frame, and asked the server for each.

- `MaterialParamMirror`: off the render thread, a parameter that was read once is answered on the caller's side;
  `material_set_param()` keeps the copy current. This serves every caller, scripts included.
- The weather reads each baking shader's parameter list once, when its material is made.
- `BERLENGA_SERVER_SYNC_STATS=N` counts the main thread's waiting calls and names their callers (`addr2line` offsets on
  Linux, script lines everywhere). `tools/server_sync_check.py` fails when settled frames make any; the Precheck runs it
  on the meadow, headless.
- A headless run covers the callers but not their cost: the dummy renderer answers at once.

## Bend map sent every frame beside a river (23 Dec)

`FRAME_CPU_NODES` (with `BERLENGA_FRAME_CPU_STATS=N`) names the 24 costliest nodes of the process and physics steps. In
the settled valley (headless, main thread sampled for 8 s) the grass fields took about a third of the main thread, and
56% of that was the trample step, with nothing moving through the grass. Two causes:

- A river's current holds blades down (`WaterCurrentBend`), so the field stays active and its 128 x 128 map was encoded
  and uploaded every frame, though a steady current gives the same map.
- A blade springs back by a half-life, so it never quite reached upright. It kept the map "changed", which also redraws
  the cached shadows over it. The current also left a blade up to 0.001 short of its bend before setting it again.

Now a blade under a thousandth of its length stands, the current sets every blade it holds each step, and the map is
encoded and sent only when it differs. The upload fell from 25% to 8% of the grass's time and the trample step from 56%
to 36%. The wind reads for lodging (`_lodge_rows`) are now the larger part.

## A full budget of leaves (24 Dec 2026)

In a 7 m/s wind the meadow sheds 300 to 570 leaves a step into a budget of 12,000 that is already full. For each, the
step went over every leaf to find the one to give up: the one that has lain longest, or with none lying the farthest
from the camera. That was 8 to 14 ms of a 14 to 21 ms step on a cloud core, the largest single function of the frame.

- The order is kept in two binary heaps (Williams, "Algorithm 232: Heapsort", 1964: a priority queue), made at a step's
  first spawn over the budget and dropped at its end, because the leaves move between steps. A tie goes to the lowest
  index, as before.
- `WeatherMap3D` read two of the season's values by building its whole Dictionary every step; it reads the state now.

Checked with both searches in one process: 880,000 leaves given up, 71,000 of them lying ones, the same leaf each time.
