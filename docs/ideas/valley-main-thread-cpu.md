# Valley main-thread CPU (8 Dec 2026)

The 4090's landscape S1 raster realtime frame was about 400-440 ms against about 95 ms of GPU. The same view
headless (no GPU work at all) ran 433 ms a frame, so the whole frame was main-thread CPU. At that frame time the
engine runs 8 physics ticks a frame (physics/common/max_physics_steps_per_frame), and every per-tick system is paid
8 times (the "spiral of death", Fiedler, "Fix Your Timestep!", 2004).

Profile (perf, headless, symbols): WeatherMap3D sea spray sources about 56% of the main thread (the falls' water
contract scanned every tube per query point; each spray cell read the terrain relief again on every sweep), the
grass flood map about 18% (4096 high-water queries in one frame every 5 s, each reading the ground four times for
the beach slope), the mists' path tracing atlas rebuilt once per mist per tick.

Fixes (same results):
1. PhysXWaterfalls3D: a uniform grid over x/z of the tubes' bounds (Ericson, Real-Time Collision Detection, 2005,
   7.1); a query reads only its cell's tubes, in build order, so ties resolve as before.
2. Sea spray: the ground under a spray cell is read when the cell enters the square, then every 8th sweep (about
   32 s); the water is still read every sweep.
3. Grass flood map: built a few rows a frame (time slicing), and refreshed every 30 s with the camera still (tide
   and sea state move over minutes) instead of every 5 s.
4. Water mists: uploads mark the shared atlas and it is rebuilt once at the end of the frame (dirty flag;
   Nystrom, Game Programming Patterns, "Dirty Flag").

Round 2 (8 Dec, later):
5. PhysXWaterSurface3D: the wind sea's sigma (a 256-step spectral sum) kept for its inputs (wind, amplitude, fetch)
   and shared by the breaking and shore-height contracts; it was recomputed per spray cell.
6. Mists: the path tracing atlas is not built while the view rasterises.
7. PhysXWaterSurface3D breakers: the lip mesh and spray points (drawn geometry, emission read at a rate by GPU
   particles) built once per drawn frame, not once per physics tick; at one tick a frame nothing changes.

Headless S1 (frames per second averaged over about two minutes): 433 ms -> 212 ms (1-3) -> 157 ms (1-4) -> 74 ms
(5-6) -> 33 ms (7). Each cut also cuts the physics ticks the next frame owes. On the 4090 the GPU (about 95 ms raster
realtime at 1440p, tier 2) and the render thread now set the frame; the landscape CPU job measures the split.

Round 3 (8 Dec, night). Headless S1 steady frame (median over about two minutes) 28.6 ms on the integration build
(the round 1-2 averages above include warm-up frames):
8. Grass flood map: one per viewport, shared by every GrassField3D in it (the flyweight pattern: intrinsic state held
   once, Gamma et al., Design Patterns, 1994). Every field built the same map round the same camera from the same
   water; now the first field to step in a process frame moves the shared map on and the rest show its texture.
9. Sea spray ground: the full reread came every 8 sweeps of 16 ticks, about 2 s, and one cell with no ground forced
   it on every sweep. Now the ground is read again in the first sweep after 10 min of weather time (NWS heavy snow is
   10 cm in 12 h, its worst bursts 5-8 cm/h: about 1 cm in 10 min, far below a breaker's lift), and a cell with no
   ground retries alone.
Result 28.6 -> 18.9 ms. The flood map is the same map; the spray differs only where the ground changes within 10 min.

Seen on the way: headless runs print "Parameter rd is null" at terrain_virtual_texture.cpp _render_frame every frame
(terrain VT branch; no RenderingDevice headless): a guard, not a cost on the GPU.

Render thread: lavapipe cannot render the valley or the meadow on the 15 GB cloud (OOM-killed at about 8.8 GB while
LLVM compiles pipelines, even with 2 worker threads), so the 4090 landscape CPU job's REALTIME_CPU split (main
thread, render thread CPU, frame setup, GPU) decides the next step there.

Round 4 (8 Dec, early morning):
10. PhysXWaterSurface3D breakers: every frame each wave train walked the whole grid for its wave's height, stage and
   surf similarity (a five-term group sum per node). A node breaks only where its stage passes 0.95, and the group
   factor of _shore_wave_set() is bounded (between lerp(1, 0, groups) and lerp(1, sqrt 5, groups)), so nodes whose
   stage cannot reach 0.95, or with no height, are now skipped and filled only when a breaking neighbour's crest needs
   them (a conservative bound test before the exact one, as in bounding-volume culling). Same nodes, same lip.
Result 18.9 -> 12.5 ms.

Round 5 (8 Dec, morning). Profiled at 12.8 ms median (p90 25 ms):
11. Water raster reflections: every water node walked the whole scene tree for its sun (once a second) and its lamps
   (twice a second); dozens of water nodes made those walks about a tenth of the frame. One walk of the tree, shared
   by all water nodes, lists the directional, omni and spot lights at most every 15 process frames (a cache of the
   query, as Unreal's light scene lists are kept per scene, not per primitive). Same lights chosen.
12. PhysXWaterSurface3D breakers: height and stage change only with a bake, so the nodes that can break (round 4's
   bound) are listed once per bake; a lake with none costs nothing, and the rest walk only their list and the cells
   that touch an active node, in the same order. Same lip, same spray.
13. Grass current bend (WaterCurrentBend, trample step): the water surface heights of its coarse grid come in one
   WorldWater::heights_at batch (height_at's answer, the thread-safe producers on workers), the flow only where there
   is water, and texels of coarse cells dry at all four corners are skipped (their bend is zero).
14. Mist upload: the wall fade is a product of one factor per axis, taken per row and column, not per cell.
Result 12.8 -> 8.8 ms median, p90 25 -> 11 ms.

Round 6 (8 Dec, late morning):
15. Sea strandline (PhysXWaterSurface3D::get_high_water_at): the beach slope for the run-up (Stockdon et al. 2006 take
   the foreshore slope) now comes from the terrain ground already baked under the square every 2 m
   (_bake_shore_ground()) where it covers the four points, instead of four reads of the deformed ground per call.
   Every grass field's flood map asks it at each cell, so a map in the making was a spike every 30 s. The slope is the
   terrain's, without the prints and ripples on it; elsewhere the deformed ground still answers.
16. Drainage winds: each cell's slope (direction, sine, the smoothstep of it) is kept until the cells' heights change,
   not taken again every frame.
Result 8.8 -> 8.3 ms median (the strandline spike falls outside the median; p90 11.2 -> 11.1).

Round 7 (9 Dec, rain cells and the river locate memo). Profiled on a build with the PhysX SDK (the rivers, falls and
sea live in that module): the weather cell update was about a fifth of the main thread, its rain step 11% (hill-fog
ground and canopy reads 4%), the river locate memo's hash lookups 3% (the ground's water grid asks every tick).
17. Rain, fog at the canopy: each cell's ground (the terrain wind's) and canopy height (the shelter's) were read again
   on every cell update, 16k reads each. Both change only when the terrain wind is derived or takes a new square, the
   shelter is baked, or the map moves, so the height each cell is read at is kept until one of those serials moves
   (a dirty flag on the inputs, Nystrom, Game Programming Patterns, "Dirty Flag"). Checked against the old reads over
   a 12 min run: 306 million cells, none different.
18. Surface water sources: each source walks only the cells over its rectangle (plus one each side; the exact test
   stays), not the whole map.
19. Foehn: the crest's reach over a cell (the descent's smoothstep and the distance fade, an exp) is taken with the
   crests (cached since round 4 while the terrain and wind direction hold), not every update; same product order.
20. Rain and valley fog maps: uploaded only when the packed bytes differ from what the texture holds. A dry day or a
   fogless one makes the same map update after update.
21. River locate memo: the shards hold an AHashMap (keys and hits in one array, open addressing) instead of a HashMap
   (one allocated node per entry, kept in insertion order): a lookup is one probe into a flat array instead of a chase
   to a node (flat tables, Kulukundis, "Designing a Fast, Efficient, Cache-friendly Hash Table", CppCon 2017).
Result, headless S1 over about 7 minutes each after warm-up (1 s averages, cloud): mean 14.4 -> 13.2 ms, median 11.9 ->
9.6 ms, p90 21.3 -> 15.4 ms. Same values throughout (no result depends on the order of a cache).

Round 8 (9 Dec, the sea spray). The sea spray ran every physics tick (60 a second here) and, with the bench's weather time
standing still (dt 0 in the measured window), worked out the same answer each time: 1024 water reads for a band of
source rows (2.2 ms) and the whole steady transport solve (0.45 ms), about 2.8 ms a tick.
22. Spray sources swept by weather time: one full sweep per SOURCE_SWEEP_S (4 s) of weather time, the band owed
   carried between steps and capped at the old n / 16 rows (weather run fast while a scene settles sweeps slower, as
   before). What the sources read (tide, sea state, a river's level) moves with weather time, so nothing is read while
   it stands still. The transport's steady state (dA/ds = P - A / L) only holds over the air's transit time across
   the square, 512 m at 4 m/s about 2 min, far longer than a sweep.
23. The steady transport solved again only when what it reads changes (dirty flag, Nystrom, Game Programming
   Patterns): a finished sweep that changed a source or the ground, cells newly read as the square moves, the wind
   past 1% in speed or 0.01 rad in direction since the last solve. The map cells' mean of the spray likewise.
24. A move of the square read every source again at once (16384 water reads, a spike each time the view crossed a 4 m
   cell); now only the cells the move brings in are read, the rest keep theirs and the sweep goes on.
Check: a fresh solve against the held one, every 5 s through the run: max difference 0 once a sweep is in (mid-sweep
it differs by the sweep's new sources until the sweep ends, by design). Spray step 2.8 ms -> 1.6 us a tick in the
measured window. Headless S1 frame (A/B pairs, same session): old 13.9 / 22.2 ms median (p90 25.6 / 83.3; an earlier
old run 9.7), new 10.2 / 10.4 ms (p90 14.5 / 14.9). The cloud's frame times swing run to run; the step cost is the
firm number.

The sea's depth reads (PhysXWaterSurface3D::contract_water_height_at), timed in the measured window: about 44,000 a
second at 0.10 us each, 4.6 ms a second, about 0.05 ms a frame (most points are dry and leave at the wet test). Each
read worked out the surface height twice (once inside sample_depth, once for the answer); it now reads it once, same
answers. No gain shows here (the second read was on wet points only); a coast view with most points wet pays half.
Nothing more to take from the sea's reads on this view; the "2 us a point" above was heights_at over all producers.

Round 9 (9 Dec, ripples and the ground's water grid: tried and dropped). On the round 7 build the ground's sand ripples were about 10% of the main thread
(the ripple automaton, up to 4 steps a tick over a 320 x 320 window, and the per-tick scan of the field for changed
texels) and the ground's water grid about 3% (one river read per point every half second). Tried, each checked
bit-identical against the old code over a 13 min run (4,500 ripple steps, a million water points):
- Ripple creep and avalanche passes sliced over the worker pool (each slice its own rows, or columns, in the serial
  order), wraps as compares instead of modulos: median 9.5 -> 17.5 ms.
- The ground's water grid as one batch (a new WorldWater::heights_except_at, the river's reads on workers as
  heights_at does): with the ripples back on the main thread still median 20 ms, p90 125 ms.
- Neither batch, compares kept: 10.1 ms against 9.5 ms (no gain).
The main thread waits for each group task, and on the cloud's 4 cores the workers are often inside long low-priority
jobs (cover tiles, streaming), so a short fan-out costs a long wait. All reverted. Worth an A/B for the same reason: the
batched reads that are already in (WaterCurrentBend via heights_at, round 5).

25. Ripples' field scan: every tick the ripples read the deformation field's surface at each of its texels over the
   window (rim minus dent, two bilinear reads each) to plane off ripples where a print or a slump changed it. The
   field now counts its writes (GroundDeformField::writes: prints, deposits, slump, ageing, wind infill, the GPU
   read back, the rut store, a shift, a clear), and a scan with the same count, size and texels is skipped: every
   change would be 0 and what it saw stays (a dirty flag). Checked by re-doing each skipped scan in a 12 min run:
   16,000 skipped, none different. Headless S1 on current main (A/B, 7 min each after warm-up): mean 10.1 -> 9.1 ms,
   median 8.8 -> 8.2, p90 11.2 -> 10.0.

Next on the main thread, ripples: the automaton itself (about 4.6%, a few steps a second over 320 x 320). The
established route is the automaton on the GPU (a compute pass over the window, as the deformation field already has
GroundDeformGPU), or stepping it a frame behind on a worker (double-buffered); both change when a step lands, so they
need a visual check first.

Round 10 (9 Dec, the ripple automaton off the main thread). The water batch flagged in round 9 timed first (A/B in one
session, 7 min each): batched median 7.8 and 8.1 ms, serial 8.8. It stays.
26. Setting ground/ripples/step_mode: Main Thread (default, as before), Worker (the saltation steps of a tick run as
   one task on a copy of the window and land next tick, double-buffered) or GPU Compute (a compute pass, same
   timing). Either way the result of a tick's steps lands one tick later; anything that moved the window or changed
   the cell config in between drops it (no stale field is ever applied), and plane-offs made in between scale it.
27. The GPU pass follows the gather formulation of Nilles et al. ("Oasis", GRAPP 2025), who moved their desertscape
   model (GRAPP 2024, CUDA, atomic scatter) to a backward gather so that each cell reads the cells whose hops can land
   on it and no atomics are needed. A hop's length is L0 +- b * hs (5.2 to 7.6 cells here), so each cell reads a box
   of ceil(spread) + 2 cells upwind; creep is a neighbour gather; the avalanche runs as two Jacobi passes (x, then z)
   instead of the serial Gauss-Seidel sweep. modules/ground/ground_ripples.glsl, GroundRipplesGPU (async readback,
   buffer_get_data_async, as GroundDeformGPU).
Check: GroundRipplesGPU.compare_with_cpu (docs/bench/ripples_gpu) runs both paths from one seed on lavapipe: after 60
steps max difference 1e-5 mm (rms field 2.9 mm), after 600 steps 2e-5 mm (rms 20 mm), dominant wavelength 11.8 cm and
39.8 cm on both. Main thread on the 4090 and the look of the one-tick delay are PC lines.

S1 on the 4090 (PC, 1a71b98d): REALTIME_CPU physics_ms 112-185 is the median of Performance TIME_PHYSICS_PROCESS,
which the engine sets once a second to the LONGEST physics step of that second (main.cpp physics_process_max), and
the same for process_ms. So the frame has a step of 100-380 ms about once a second, not a slow mean. To find it:
BERLENGA_SLOW_TICK_MS=N prints each tree step (physics or process) longer than N ms with its phases (signals, nodes,
queue, timers, delete) and the 8 slowest nodes, and main.cpp prints the server side of a long physics step (server
sync, tree, server step, end). Off, it costs a branch per step and per node group.
Headless S1 with it at 20 ms (12 min): steps over 20 ms about one in 60, mostly 20-25 ms (FallVeil 6-12 ms,
Weather 5-10, Prints up to 12, Sea 2-3 in physics; RainFall3D 19 ms and GrassField3D 20 ms in process every few
seconds); the worst were Weather 122 ms once, Prints 52 ms once. Nothing near 184 ms, so the PC's long step is work
that only runs with a RenderingDevice: the PC run with the trace names it.

Round 11 (9 Dec, steps the trace showed on the cloud).
28. RainFall3D's stop-height grid (64 x 64 snow and water reads, about 19 ms) was made every 2 s with no rain. Only the
   drops read it, so it now lives like the shelter heightfield: kept while drops fall and 10 s after, dropped when
   idle and made again on the first frame with drops, before they are drawn. Same grid whenever a drop reads it.
29. GrassField3D's flood map (64 x 64 high-water reads, refreshed every 30 s) was made four rows a frame: 16 frames of
   about 20 ms, because a cell in the sea's reach reads the deformed ground four times for the beach's slope (about
   80 us a cell). It is now made within a 2 ms budget a frame (checked every 16 cells), the usual time-sliced update
   (as WorldPartition3D's frame_budget_usec); same cells, the shown map stays until the new one is whole, about 2.7 s
   later at 60 fps; a map forced for a still is still made whole at once.
Headless S1 with the trace at 15 ms (12 min): neither shows any more; the worst steps are 28-35 ms (Prints, Weather,
FallVeil, Snow together). Median 7.6 ms.
Left: FallVeil (PhysXWaterMist3D of the waterfalls) 6-12 ms in a quarter of the over-15 ms steps; Prints up to 20 ms;
WeatherMap3D's cell update (about 20% of the main thread, rain_update, valley fog, drainage, foehn) at update_rate.

Worker pool (9 Dec, main 6016130e). BERLENGA_SLOW_POOL_MS=N prints every pool task, or group share, that ran longer
than N ms: its description (or Callable method), the code address that added it (PIE: subtract the load base from
/proc/PID/maps), priority and worker thread. Headless S1 at 30 ms, measured window (about 5 min, 4 cores, 4 workers,
1 low-priority slot):
- No high-priority task over 30 ms except one WeatherMap3D cells share (50 ms, the 74 ms Weather step).
- The one low-priority slot is busy all the time with a back-to-back chain repeating every 7-8 s: Sky cloud shadow
  2.8-3.4 s, Cloud shadow 1.6-2.4 s, Cloud light grid 0.4-0.7 s, VegetationField3D tiles 0.1-1 s each, WaterMistStep
  70-100 ms. A low-priority group runs all its items in one share (only one low slot), so a cloud shadow bake holds
  the slot for seconds, and every other low task waits behind it: the waterfall mist steps run about once per cycle,
  and vegetation tiles wait up to 3 s.
Fix: a low-priority group share now takes 10 ms turns (LOW_PRIORITY_SLICE_USEC) while other low-priority tasks wait:
past its slice it goes to the back of the low queue and the next low task runs (round robin, as an OS scheduler's
time quantum); the items it leaves go to the group's other shares or to it on its next turn. Nothing changes without
competition. Checked: a stress project (10 low groups of 400 items, 10 low single tasks, 10 high groups waited on from
main) sums every group's items exactly once and completes every task, 3 runs of 3. Headless S1 (same 30 ms trace, same
length): cloud shadow bakes now run in slices (longest share 63 ms, was 3.4 s), the waterfall mist steps ran 1,015
times instead of 51, frame median 7.93 -> 7.63 ms, p90 10.75 -> 9.52, worst main step 75 -> 46 ms. Left on the low
slot: VegetationField3D tiles, single tasks of up to 2.3 s (a single task cannot be sliced; the owner could split it).

Round 12 (10 Dec, main 788a4620). Profile of the measured window (90 s, main thread): PhysXWaterSurface3D breakers
29% (lips built on the physics thread since 2ef52b3a), WeatherMap3D 17%, GrassField3D trample 12.5% (of it the water
current's reads 5%), GroundSurface3D 11.5%.
30. WaterCurrentBend samples shared: the valley's three grass fields trample the same square round the camera and
   each read the water over it every 0.25 s. A field due to resample now takes a sample another field made over the
   same grid and ground less than 0.25 s ago (four slots, main thread), so each field's bend is at most 0.25 s old,
   as with its own sample.
31. Canopy water (_rain_update): the wind's length once a cell instead of three calls, and the canopy's evaporation
   only when weather time moves (the steps are the only reader). Same values.
Headless S1 A/B, same session, 12 min each: median 7.04 -> 6.99 ms, p90 7.40 -> 7.24, mean 7.16 -> 7.08 (small; the cloud main thread is near its floor here).

## Physics off the main thread: what the PhysX step costs (13 Dec)

Measured, not assumed. The 4090's W1 slow-tick log (d5117884, BERLENGA_SLOW_TICK_MS=30) splits each long physics step
into server sync, tree + navigation, server step and end: over 182 slow steps the PhysX server step (simulate +
fetchResults + pull of the active actors) averaged 0.65 ms, at most 2 ms, server sync 0.0; the 83 ms to 24 s steps were
all tree work (the nodes' _physics_process). So an asynchronous PhysX step can win at most about 0.65 ms a tick.

Sources (newest first):
- Unreal Engine 5 Chaos async physics (project setting Tick Physics Async, p.DefaultAsyncDt, p.UseAsyncInterpolation;
  forum threads 2025-2026 "Is Async Physics Tick really async?", "Async physics slows down at low game thread FPS"):
  the solver runs fixed steps on its own thread and the game reads interpolated results one step behind; when the
  game thread falls behind, the physics slows with it (catch-up is capped), it is not a free speed-up.
- PhysX 5 manual, Simulation (simulate() returns at once, fetchResults(false) polls; writes during a step are buffered):
  the step can overlap other work only by reading last step's results, i.e. one tick of latency.
- Background, no newer source with a number: Fiedler, "Fix Your Timestep!" (2004), the spiral of death; Unity's
  Maximum Allowed Timestep (default 0.333 s) and Unreal's MaxSubsteps / MaxPhysicsDeltaTime cap catch-up the same way
  as Godot's physics/common/max_physics_steps_per_frame (8).

Conclusion: the step itself stays synchronous (no visible gain, one tick of latency for every body). The lever is the
catch-up cap: a frame that overruns runs up to 8 ticks of tree work next frame. Capping it (game time slows under
overload, as Chaos async and Unity do) is a feel decision, put to Paulo on a card.

## Group waits help (13 Dec)

The slow tick trace on the cloud S1 (lavapipe, 960 raster realtime) shows WeatherMap3D at 25-122 ms a physics step,
against 5-12 ms headless. Its cell pass is a high-priority WorkerThreadPool group the main thread waits for
(wait_for_group_task_completion); that wait slept on the group's semaphore, so when every worker was busy with a
long task (pipeline compiles of 0.3-3.3 s on lavapipe, cloud shadow bakes, vegetation tiles) the main thread sat idle
until a worker came free. The same stall was behind the breakers' 95-160 ms waits (2ef52b3a moved them off the pool)
and the round-5 note "don't fan out short main-thread work to groups on the cloud".

What shipped job systems do: the waiting thread runs the work it waits for. Unreal's Tasks System retracts a task
that has not started and runs it on the waiting thread (FTaskBase::TryRetractAndExecute; UE 5.5+ also wakes another
worker while one waits, "oversubscription", Tasks System docs, UE 5.9); oneTBB's task_group::wait() has the calling
thread take part in the group's work; Unity's JobHandle.Complete() runs scheduled jobs on the main thread.

Built: WorkerThreadPool::wait_for_group_task_completion now runs the group's untaken items on the waiting thread
(_wait_help_group: take an index, run it, count it; the thread that completes the last item posts and frees the
userdata, as in _process_task). Items are independent by the group contract, so results are the same. A wait now
costs at most the group's serial time, never a wait behind unrelated tasks. BERLENGA_WTP_WAIT_HELPS=0 restores the
old wait for A/B.

## Worker pool wait trace (13 Dec, main 5dbfb866)

 The open question from 2ef52b3a: what the "~100 ms pool job every 3 s"
was that frame-critical group waits queued behind.
Trace: BERLENGA_SLOW_POOL_MS now also prints every group (or task) wait longer than the threshold: SLOW GROUP WAIT
with the group, its items, how many the waiter ran itself, how long its first pool share queued, which thread waited,
and what every pool thread was running when the wait began (task, running time, priority, adding address).
Headless S1, 10 min at 30 ms, help off (old wait):
- After loading, the main thread's WeatherMap3D cells group waited 31-124 ms twelve times in 11 s (first pool share
  queued 28-121 ms), and TerrainSunHorizon 94 ms. Each time three or four pool threads were running "Cloud light grid"
  shares of 50-170 ms: WeatherMap3D's first sky light grid, 32 levels of 128 rows, baked at high priority (so the sky
  does not march without it), which holds every worker for about 4 s. The fourth thread held a low-priority
  Landscape3D meshes share or Ground ripples. Later bakes (every 4 x cloud_shadow_interval) run at low priority.
- Steady state (the measured window): no group or task wait over 30 ms. The remaining slow steps are WeatherMap3D's own
  main-thread work (about 118 ms every ~70 s), not a pool wait (owned by the thread moving Weather off the main thread).
Research (job systems, latest first):
- Unreal's Tasks System (5.x): priorities High, Normal, Background High/Normal/Low; busy waiting deprecated in 5.5 for
  oversubscription (waking another worker during a wait); Epic's guidance: split long tasks rather than wait, run
  blocking ones elsewhere, and in 5.6 a decompression task runs inline on the waiting thread when every worker is busy
  (dev.epicgames.com "Tasks Systems in Unreal Engine"; Unreal forums "When and where to allow oversubscription",
  "GUseNewTaskBackend merges pooled threads").
- Microsoft GDK, "Game performance in hybrid CPU environments" (2024-26): use work stealing across the whole job system
  and let frame-critical threads take part in it; keep a job near 2% of the frame; a 10 ms job makes its thread frame
  critical for that time.
- CD Projekt RED, "The Job System in Cyberpunk 2077" (GDC 2024): counters for dependencies, how CPU resources are
  shared between systems.
- Naughty Dog, "Parallelizing the Naughty Dog engine using fibers" (GDC 2015, background): a wait never blocks a worker,
  it switches to other work.
- Parallel-for practice (UE ParallelFor, TBB, OpenMP): the calling thread runs iterations too.
Godot's pool did none of this for a group: a waiting thread (main, physics, or a pool thread) only slept on the
group's semaphore, and the group's shares sat in the FIFO behind whatever the workers held. The fix is "Group waits
help" above (the waiting thread runs the group's untaken items). This change adds the trace, and keeps Callable
(script) groups on pool threads, which have scripting's thread setup. BERLENGA_WTP_WAIT_HELPS=0 gives the old wait.
Checked with the same helping (before the two branches were joined), headless S1, 10 min each at 30 ms (off / on):
- WeatherMap3D cells and TerrainSunHorizon waits over 30 ms: 13 (31-124 ms) / 0.
- Plant impostor bakes (pool threads waiting on their own groups): 18 waits totalling 7.8 s / 4.3 s.
- Generation output identical (the 58 terrain, water, dune and rock summary lines match); measured window median 7.04 /
  7.04 ms, p90 7.24 / 7.24 (the steady state had no slow waits to remove).

## Task retraction for single-task waits (14 Dec)

The 4090 valley runs of 14 Dec (pc-results/14dec, out_v21_A2 logs) show the main thread in SLOW TASK WAIT on
"PipelineCompilation ... queued when the wait began" for up to 78 s (66 s, 61 s, several of 2.7-2.8 s), while all 31
workers compiled other pipelines (single compiles of 46-77 s, PT pipelines) with 11-34 more queued. The renderer
needs that one pipeline now (PipelineHashMapRD::get_pipeline with wait, PipelineDeferredRD::_wait), but its task sat
in the FIFO behind every compile queued before it. Group waits already help since PR 483; single tasks did not.
Research (latest first):
- Unreal Tasks System: a wait first tries FTaskBase::TryRetractAndExecute, which takes a task no worker has picked up
  and runs it on the waiting thread (UE 5.x API reference); 5.5 replaced busy waiting with oversubscription; 5.6 runs
  a decompression task inline when every worker is busy (Epic, "When and where to allow oversubscription").
- .NET TPL: Task.Wait asks TaskScheduler.TryExecuteTaskInline to run a queued task on the waiting thread and remove it
  from the queue: "the more tasks that can be inlined, the better the scheduler will scale ... a scheduler that inlines
  too little may be prone to deadlocks" (learn.microsoft.com).
- oneTBB / Cilk work stealing: the joining thread runs the work it joins first.
Built: wait_for_task_completion from a thread outside the pool takes a task that no pool thread has started off its
queue (normal or low priority; a promoted low task gives its slot to the next) and runs it on the waiting thread, then
completes it as a pool thread would (other waiters released, pool waiters woken). A pool thread waiting
collaboratively now runs its awaited task first if it is still queued, instead of the queue's head. Not retracted:
Callable tasks (scripting's thread setup), pump tasks, and tasks marked WorkerThreadPool::keep_task_on_pool:
ResourceLoader load tasks, which tell their pool thread from the caller's by task id. BERLENGA_WTP_WAIT_RETRACTS=0 gives
the old wait. The wait for a pipeline becomes that pipeline's own compile time.

## GPU waits on the main thread (13 Dec)

Headless runs the dummy rendering server, so every RenderingServer call costs nothing there. On the 4090 the
project's thread model is "Safe" (rendering/driver/threads/thread_model): the rendering server runs on the main
thread and a call from a node's physics or process step runs inline. Three things in RenderingDevice then make that
step wait on the GPU, which is busy with the previous frames (S1 PT about 120 ms of GPU a frame):
- a synchronous readback (buffer_get_data, texture_get_data): flush, then wait for every frame in flight;
- the upload staging buffer full (rendering/rendering_device/staging_buffer/max_size_mb, 128 MB by default, across
  the frames in flight): "stall previous" waits for the older frames, "flush and stall all" for this one too;
- a local RenderingDevice's sync() right after its submit(), and a transfer worker's fence.
This matches what the PC shows and headless does not: on 1a71b98d, S1 had one physics step of 100-380 ms about
once a second, headless never over about 60 ms. Note: TIME_PROCESS (REALTIME_CPU process_ms) includes
RenderingServer::draw and its frame pacing wait in the Safe model, so process_ms near the frame time is not by
itself CPU-bound evidence; physics_ms is (no draw in it).

Trace (built on the slow tick trace): with BERLENGA_SLOW_TICK_MS set, every RenderingServer and PhysicsServer call
times its outermost call per thread (SERVER_CALL_TRACE in the server wrappers), and the RenderingDevice waits above
count per thread and print a "GPU WAIT <ms>: <reason>, in <server call>, <thread> thread" line when at least
BERLENGA_GPU_WAIT_MS long (default 2). SLOW TICK lines then add, per slow node, its time in server calls and GPU
waits, and the step's slowest server calls with counts. Frame pacing (the wait at the start of each frame) is not
counted: that is the GPU setting the frame, not a stall.

Added 24 Dec, for long frames whose cost wanders from node to node (the valley on foot):
- Either variable turns the trace on. BERLENGA_GPU_WAIT_MS set alone was ignored without a word before.
- "QUEUED CALL <ms>: <server call>, run by <server call>, <thread> thread": a call another thread queued ran inside this
  one. The first server call after it pays for it, so a cheap getter could look slow. Printed from BERLENGA_GPU_WAIT_MS up;
  GPU waits in it are named after the queued call too.
- "UPLOADS <MB> in a frame: [<server call> in <node> <MB>]": what went through the upload ring, from 8 MB a frame. Large
  frames there make a later, small update wait for the card, and only that one shows as a GPU WAIT.
- "GPU WAIT <ms>: driver allocating a block of memory", "driver freeing a block of memory" and "driver taking a submission":
  the three driver calls that can block without a fence of ours in sight (Vulkan only).
- Each kind of line prints at most 40 times a second, then how many it left out. The 2,000 a run it was before were used up
  while the valley loaded (1,950 reads of meshes and textures), before the first timed frame.
- BERLENGA_FRAME_CPU_STATS and BERLENGA_FRAME_CPU_LONG_MS name the two passes after the draw: "who waited for the frame"
  (listeners of frame_post_draw and coroutines) and "the frame's times and memory".

Fixes by cause, as shipped engines do them:
- Readback: request it and use it frames later (RenderingDevice buffer_get_data_async / texture_get_data_async, as
  WaterSolverGPU's shared path does; D3D12 readback heaps behind a fence, Microsoft, "Fence-based resource
  management"; NVIDIA, "Advanced API Performance: Synchronization", 2023: never wait on a fence the GPU has not
  passed yet in the frame that issued it).
- Staging full: an upload budget per frame (big texture and buffer updates spread over frames) and the upload ring
  sized to the budget times the frames in flight; first uploads of new resources through the transfer workers
  (Godot 4.4), which never wait on the frame.
- Local device: submit in one tick and read the result in a later one (double buffering), never submit + sync in
  the same step.
No newer (2024-26) talk on this specific point was found; these are the standing recommendations of the API owners.

Cloud light grid finish (13 Dec). With BERLENGA_SLOW_TICK_MS set, WeatherMap3D now prints "WEATHER SLOW STEP" with
each part of a slow physics step. Headless S1 (12 min): every slow Weather step (37, 82-93 ms) was the light grid
bake's finish, about every 10 s: after the bottom level, the main thread ran the grid's 3 by 3 by 3 min and box
blurs, the empty-space grid's Chebyshev distances and the cloud sky map (128 x 128 x 32 voxels, 32 directions a
column). These now run on the pool as the bake's last stage (three independent items, LightGridBake::post), the same
job-then-commit pattern as the levels themselves (Nubis amortises its grid over frames; Unity schedules a job and
completes it on a later frame; Unreal's async tasks hand results back to the game thread). The main thread only
creates or updates the textures (WeatherMap3D::_publish_light_grid). The compute bodies moved unchanged, so the
images are the same; the grid lands a few frames later, well inside the empty-space grid's 30 s window.
Headless S1, same session and length: worst physics step 98.8 -> 28.3 ms, Weather's worst part of a slow step
93 -> 11 ms; median 6.94 ms both (the steps were rare). The last stage takes 60-73 ms of pool time every ~20 s.
Left: the FIRST bake runs its levels at high priority on every worker for about 4 s, and WeatherMap3D's cell update
then takes 35-115 ms a tick. Leaving one worker free (oneTBB task_arena reserved slots) changed nothing on 4 cloud
cores (cell steps 35-115 vs 27-98 ms), so it was not kept: there the main thread competes for the cores themselves.
PR 483 (the waiter runs its group's items) and PR 484's SLOW GROUP WAIT trace cover the rest.

## Physics steps outdoors (24 December 2026)

On the 4090 the valley's slope view spends 14 to 41 ms a frame in physics, against 1 ms at the usual high view. The
profile there counts two "Ground deform" passes a step and 6 a frame: once a frame is slow, three steps run in it (the
bench's catch-up cap), each 8 to 11 ms, and those make the next frame slow too (Fiedler, "Fix Your Timestep!": the
spiral of death). Headless shows none of it, because headless keeps the ground field on the CPU. What a step did with
nobody touching the ground:

- unpacked both ground fields (2 x 512 x 512 texels, 8 half floats each) from every read back, 15 a second;
- compared the field under the wind ripples with the last one on every step, because every step counted as a write;
- built the 320 x 897 RGBA32F ripple map and uploaded all 4.6 MB of it after every ripple step, up to three times a
  frame, of which only the last was drawn;
- ran the ripple automaton on the main thread, about 5 ms a step on a cloud core, several steps a second in a wind over
  about 10 m/s;
- four falling-leaf, pollen, seed and turf nodes searched the whole scene tree for the vegetation fields.

What newer engines do, and what was taken:

- Unreal's async physics runs the solver off the game thread at a fixed step; the game thread never waits, takes the
  last finished result and interpolates by time stamp (Epic forums, "Is async physics tick really async" and "Async
  physics slows down at low game thread FPS"). The catch-up is capped, and past the cap time slows.
- Intel, "Decoupling non-critical workloads": work whose result may be a period or two old belongs in a task the main
  thread never waits for, with the last finished result kept for reading.
- Box3D (June 2026) splits large islands by graph colouring over the host's threads. Its gain is in the solver.
- Ghost of Yotei keeps its ground simulation on the GPU and reads back only what the CPU needs.

The PhysX solver step is 0.2 to 2 ms on the PC, so moving it beside rendering would buy little for a tick of latency on
every contact. The time is in nodes that run in the step. So each heavy part goes beside rendering on its own, where a
tick of latency cannot be seen, and the solver stays in the step.

Built:
1. Dirty tiles (GroundDeformGPUHost::take_field): a read back is compared with the last one per 64 x 64 tile, and only
   the tiles that differ are unpacked, half floats without branches (Giesen, "half_to_float_fast5"). Anything else that
   writes the field makes the next read back unpack in full. A print that goes to the GPU as a stamp is not such a
   write; a scripted press(), which also writes the CPU copy, is.
2. The field's write count moves only when a tile changed, so the ripples' scan rests.
3. The ripple map is uploaded once a drawn frame, and only its heights and its last row are written again unless the
   sand, the template or the window changed.
4. ground/ripples/step_mode is Worker by default (round 10's double-buffered steps): they run beside rendering and land
   on a later tick, and the main thread never waits for them.
5. Vegetation fields join a group the four nodes read.
6. LeafFall3D gives each leaf a place in its MultiMesh for its life. Packed in order, every leaf after one that died was
   drawn for a frame with its neighbour's last transform (9 of 9 in the vegetation bench's check, now 0).
7. The soil refresh every two seconds (_update_cells(), 15 ms at a time in the valley on a cloud core, up to 28) and the
   water read at every metre twice a second (_water_update(), 6 ms, up to 16) go over their rows a share a step, half a second
   a sweep, as the far lattice's phases already did (time slicing; Intel's "Decoupling non-critical workloads" for data
   a period old). The GPU takes the cells when the sweep is done. A cell is refreshed up to half a second later than
   before, a water point is read up to half a second before it is used.

Walking (the same day). A walk of 400 m down the valley at 4 m/s, on a cloud machine with the GPU's work skipped, showed
what a camera standing still never does: one step of about 95 ms for every 4 m tile the patch moved onto. A move worked
out the soil of all 17 thousand cells, the ground heights of the new rows (the landscape's relief read twice a point) and
the whole 4 m window of wind ripples, 102 thousand cells. A clipmap's levels take only the strips they come onto (Losasso and
Hoppe, "Geometry Clipmaps", 2004), and terrain engines read what the viewer moves towards ahead of time. So:
1. The soil of the kept cells moves with the lattice and only the new cells are worked out (_shift_cells).
2. The next tile is foretold from the followed point's velocity (_look_ahead). Its heights are taken a few a step, done
   by half the way to the tile's edge, and its ripple window is filled on a worker. What is not ready is worked out at
   the move, as before; a jump foretells nothing. An edit of the ground drops what was read ahead.
Frames over 150 ms in which the ground was a third or more: 58 of 940 before, 1 after. The strip was ready on 49 of 50
moves. docs/bench/ground/walk_cells_test.gd compares soil, heights and ripples with those worked out whole.

The sweeps of item 7 in the valley's slope view, headless on a cloud core, physics steps over 8 ms in all: the ground was
over 5 ms in 216 of 14,600 steps before and 53 of 18,300 after, over 10 ms in 90 and 5, the longest 28.1 and 17.2 ms.

Checked with both unpackings run on the same read backs in one process (lavapipe, sloped sand; still ground, wind, a
gale, rolling bodies, scripted presses): every array, live tile, owed second and depth bit-identical, and the ripple map
the same bytes as one built whole. Cloud CPU, ms a read back: still ground 2.4 to 0.6, rolling bodies 3.0 to 0.7,
scripted presses 2.9 to 2.4. One map upload is about 1 ms, where building and uploading it took 2.2 for each step. The
4090 numbers come with the next slope run.

### Drifting seeds (24 December 2026)

On the valley's slope the 4090's physics step doubled within a minute of the view standing still and fell back when it
moved. SeedDown3D behaves that way: its seeds build up to 1,500 over lie_time (90 s) and go when the camera leaves
them. In the valley, 1,500 seeds took 25 ms a step on a cloud core, most of it in WorldWater.height_at, which asks
every river and lake in turn for each seed.

Built, the double loop LeafFall3D already uses, and the batched water read of the shore plants (WorldWater.heights_at):
1. Each seed's wind, ground and wetness are read first, on the worker threads. They depend on its place alone.
2. The seeds then move on the main thread in their order, so the random draws are the same ones.
3. The water under the seeds aloft is asked for in one batch, and they land.
4. The seeds are written to the renderer once a drawn frame, and only the kinds that have any.

Checked with the old and the new step run on the same seeds in the valley, 2.6 million seed steps: place, speed, gust,
rest, turn and the random state are bit-identical. Cloud CPU, ms a step: 1,280 aloft 25.2 to 2.6, 255 aloft 6.6 to 1.0,
800 lying 0.84 to 0.41. Whether the seeds are all of the slope's growth on the 4090 waits for its next slope launch,
which names the time of each node.

## Snow and the cliff kit's recess (24 December 2026)

With rocks on, SnowCover3D asked the rock field for the recess behind the cliff pillars at a sixteenth of its cells
(4,096 points) on every update, twice a second, in July too. Each point looks up nine squares of the kit and tests
their boxes: 3 to 10 ms on a cloud core, on the main thread. The answer depends on the point and the kit alone, and
WorldGround already says when the kit changes (recess_changed, which the drawn landscape listens to).

So each cell keeps the height its recess was read at, and is read again when that height differs (edited ground, water
over the bed), when recess_changed covers it, or when it enters the square. A producer still waiting for its ground
(contract_recess_ready), one whose ground was freed, and a scripted one are swept as before
(WorldGround.is_recess_settled). docs/bench/snow/recess_test.gd changes the rocks and their terrain under the snow.

Checked in the valley against a full read of each swept row: 1,920 rows, no cell different, 0.01 ms an update.

## Rivers say no at once (24 December 2026)

The seeds' step still read 8 to 25 ms on a cloud core with 1,000 to 1,500 aloft, and the workers were not the reason.
Asking each producer on its own: the sea and three lakes 0.06 us a place each, the falls, the data map and the ground 0.03
together, and the thirteen rivers 18.3. A river searches its whole curve for the nearest point before it can tell that
the place is not in it, and every place in the valley is asked of every river: by seeds, leaves, spray, snow, plants
and bodies.

The cure is the oldest one, a bounding volume tested first, as every ray tracer and physics broad phase does. The
difficulty is that a river's answer is not simply "within half its width": the nearest point is found in space and the
width measured in plan, so high above a steep reach it answers for places some way along the stream. The bound follows
from that geometry. With S the curve's slope, d the angle between the curve and the section's own tangent, and dy the
height above it, a place the river accepts lies within half + (|dy| S + half sin d) / cos d of the nearest point, in
plan. `PhysXRiver3D::_reach_of()` takes the worst of each over every sixteen sections, exactly, at each point where the
curve or the sections turn, and keeps one box for each stretch and one for the whole river.

Checked beside the full search at 500,000 places round 24 rivers from nearly flat to steeper than 45 degrees: none refused
that the search accepts. `docs/bench/river/reach_test.gd` repeats the check against its own search and fails when the
height term is left out.

## Idle workers take background work (24 December 2026)

Plant tiles, cloud shadow maps and terrain maps are low priority tasks of the WorkerThreadPool, held to 30% of its
threads so that a frame's own tasks always find one. The rest stayed idle when no frame task came: on foot in the valley
on four cores one tile ran while three workers slept, and the tiles queued behind the cloud shadows' bakes.

Schedulers in use let background work have the idle threads. Unreal's task graph keeps two foreground workers and lets
the others take both kinds, background workers at a lower thread priority. Godot's editor runs with a ratio of 0.75.
A task that has begun is not taken off its thread, so some threads have to stay free.

So a low priority task past the 30% may borrow a thread, up to half of them
(threading/worker_pool/low_priority_idle_thread_ratio):

- Only an idle thread decides it, after it found no other task. When every thread is busy the order is as before.
- A share of a low priority group on a borrowed thread looks every 0.5 ms whether a frame task waits, and goes back to
  the queue if one does. The next share carries on with the items left.
- A task that is not split runs to its end. That is why half of the threads is never lent: a path traced frame spreads
  its capture plan and object list over them, and would find 8 of 32 free at 75%. A thread that waits for a
  task takes it over if it has not begun, so the main thread waits for no queue.

More tiles at once means they arrive in another order. A picture taken after everything has arrived can differ by a few
pixels where the order counts (optimisation.md, "Ground cover tiles"). docs/bench/worker_pool/borrow_test.gd counts the
tasks that run at once, how long frame tasks wait beside a full group, and that every item runs once.

## Dry ground asks the water less often (24 December 2026)

Half of the grass fields' step on a walk in the valley went into the trample map's water: is there a current here, and how
deep? `WaterCurrentBend` asked at 34 x 34 places round the camera, every one of them four times a second, 77 a frame at
60 frames a second. Nearly all of them were dry, and had been a quarter of a second before.

The sweep now passes over a place that holds no bend and has no neighbour that does, seven times in eight. That is the
narrow band of the level set methods (Adalsteinsson and Sethian 1995): a front can only move into the cells next to it. The
eighth pass, every two seconds, finds water that comes from nowhere near, such as a flood over the whole field. Places the
camera walks onto are read at once, as before.

`docs/bench/vegetation/current_bend_test.gd`, reads a frame:

| | Before | After |
| --- | --- | --- |
| At the edge of a stream | 77 | 30 |
| Dry ground, standing | 77 | 10 |
| Dry ground, walking 4 m/s | 79 | 12 |

It also checks that the grass follows a stream that widens by 3 m within 0.8 s, a flood over all the ground within 2.3 s,
and stands up when the water goes. In the valley walk (cloud, 60 steps a second) the trample part of the three grass fields
fell from 0.37 to 0.11 ms a frame.

## One sky for all the water (24 December 2026)

A water surface mirrors the sky from a small picture of it (128 x 64, `WaterRasterReflections`), baked on the card, read
back and summed for the light it sends on level water. Every river, lake and sea kept its own, although they lie under the
same sky: the valley's 17 or so waters were made in the same frame, so each 240th frame baked, read back, summed and
uploaded about 17 equal pictures in one frame. In the cloud that is about 0.9 ms of the main thread for each (an estimate
from call stacks).

Unreal's sky light works from one capture of the scene's sky, which everything it lights reads. `_sky_bake()` does the same:
one bake for each sky, asked for by the first water that needs it in the frame it is due, held by all of them as one texture
that is updated in place.

- A water that comes later (a lake dug in the editor, a river streamed in) takes the picture there is, with no bake.
- Under a new sky the water keeps the last picture until the new sky's lands, as before.
- A black picture is read again every 10 frames and taken after three, as before, counted once for the sky and not by each water.
- A sky no water asked for in 3,600 frames is let go when the next new one comes.

Counter: `water_sky_bakes` (the landscape bench's PERF_FEATURES). Test: `docs/bench/water_surface/sky_bake_test.gd`.

## What the GPU sends back lands in memory used before (24 December 2026)

A recording of the walk through the valley (cloud, main thread) put 7.6% in `RenderingDevice::_stall_for_frame()`, where
asynchronous downloads are copied out of the staging memory into the array a callback gets. That copy is needed. Two
things round it were not:

- One array served all downloads. When a callback kept it, as the wave grids and the ground's print field do so as not to copy it, the
  next `resize()` made a new one and first copied the old download into it, only for the new one to be written over that.
- Every large array was taken from the allocator and given back. On Windows a block of about 1 MB and more comes straight from
  the system, page by page and zeroed: about 175 us a MB on first touch (B. Dawson's figure, used in
  A. Kapoulkine, [A queue of page faults](https://zeux.io/2014/12/21/page-fault-queue/), 2014).

Readback rings are the usual cure ([GpuReadbackBelt](https://ref.rerun.io/docs/rust/head/re_renderer/allocator/gpu_readback_belt/struct.GpuReadbackBelt.html)
keeps its chunks on a free list; the staging buffers here are a ring already). `RenderingDevice::DownloadArrays` does the same for the arrays: it
keeps the last 128 of 16 KB and more, and a download takes one of its size that nobody else holds. The array's reference
count says so, so a reader need not hand anything back: one that swaps its last download for the new one goes round two or
three arrays. An array unused for 120 frames is let go, and of those nobody holds at most 64 MB stay: downloads whose size
changes every frame each leave one that no other can use (60 of 4 to 5 MB left 268 MB before that limit, 68 MB with it).

PERF_FEATURES counts `downloads_large` and `downloads_reused`. `docs/bench/large_downloads/reuse_test.gd` has readers that
keep none, one and eight downloads, and compares all they keep with what went in, frames later. It also measures what downloads
of a new size every frame leave.

In the same walk 5,281 of 5,286 downloads in 600 frames landed in a kept array; 56 were kept at most (32, the first limit tried, gave 78%).
A note on such recordings: glibc tidies all its small blocks at a large `malloc()` or `free()` (`malloc_consolidate()`), so when one large request goes, that
cost shows up under the next one. It is not saved, and Windows' heap does not have it.

## The wave grids as they arrive (24 December 2026)

What floats or stands in the water asks the CPU for its height, so each awake water reads its wave grids back from the GPU:
two buffers of 256 x 256 cells for each cascade, two floats a cell. The callback took each buffer apart into two arrays
(height and x displacement, z displacement and slope), and the water then took those. The arrays were shared between the
solver and the water when the next readback came, so each write first copied the array it was about to overwrite. Clean call
stacks of the valley walk (batch 8, cloud) have 4.7% of the main thread in the two callbacks and 1.6% in freeing the
arrays, more than all the grass fields; the slope was only ever read by a test.

Now the readback's own memory is the grid (`WaterOceanGrid`): held by reference, never written, read with a stride of two.
The two floats a sample needs together, the height and the x displacement, also lie side by side. The same values reach the
same samples; the probe that tests the solver still gets separate arrays, made when it asks.

Counter: `water_grids_read` (the landscape bench's PERF_FEATURES). Test: `docs/bench/water_surface/wave_height_test.gd`; its
HEIGHTS lines are the same on a build without this change.

## Water asked by the patch (24 December 2026)

The ground patch round the camera, the grass in a current and the rain's stop heights each read the water at hundreds or
thousands of places at once. Each place was put to every water in the world. "Rivers say no at once" (above) made one such
answer cheap, but a valley's 13 rivers still gave it for each place: clean call stacks of the walk have 1.8% of the main
thread there, and 1.3% more in the rain's grid, which asked each river 4,096 times each time it moved.

A batch now asks each water once whether it may hold water anywhere in the batch's box, the broad phase before the narrow
one. `PhysXRiver3D` answers from the outline it has already (its reach grows with the height above or below the river, so
the box's farthest height decides); a water without an outline says it may. What is left is read in runs, so what every read
needs (the transform, the snapshot) is taken once for 64 places on the main thread too, as the workers' runs did already.

Counters: `water_batch_producers` and `water_batch_asked` (the landscape bench's PERF_FEATURES). Test:
`docs/bench/river/reach_test.gd` holds 9,600 boxes against 64 places read in each refused one.

## Plant cells and the trampled ground, walking (28 Dec)

On a 4090's machine, path traced slope at 8 m/s, the plant cover's step took 3.2 ms a frame (0.3 to 0.5 standing) and the
grass's 3 to 5. The same walk on 4 cloud cores, 372 tiles and about 7,200 cells of 7 to 17 plants:

1. **A cell's wind bound is set once.** Twice a second every cell was asked for its name, mesh and scale to work out how far the
   wind can bend it: 23% of the step. A cell is now bounded in the step after it is made (or its scale or mesh changes),
   and all of them again only when the wind's bound changes. Checked 308 times over a run: no cell with another bound.
2. **A cell's records are handed over whole.** One `multimesh_set_buffer()` in place of two calls a plant, and a MultiMesh
   makes its records buffer when the records come: with motion vectors on it was made twice, the first thrown away unused.
   The first records of a MultiMesh count as unmoved. Turning to the other motion vector half counted as motion for two frames.
   Old and new in turn in one run: 10.5 to 28.6 us a cell before, 7.2 to 17.9 after.
3. **The plants under a changed trample map come from the scene's box tree** (`instances_cull_aabb()`), then the same test as
   before. Every pressable cell was asked for its box, once a frame while something walks: 2.7 to 3.5 ms a call before, 1.1
   after, the same plants in 750 of 750 calls.

4. **A close-up tree brings its sway limit along.** `TreeGenerator` grows it on a worker, but the frame that first drew it read the
   whole mesh back from the GPU to learn how far it sways: 35 to 120 ms, about once in 1,000 frames. The worker now works that
   out from the arrays it still holds. Five trees, four wind speeds: 0 to 2% above the limit read back, never below.
5. **What is left of a single long step is spread.** A new wind bound reaches 256 cells a step (6,000 at once took 10 to 25 ms),
   and plants that leave the stream take at most half of `stream_budget_msec` a step.

Counters: `plant_cells_bounded`, `multimesh_buffers_made_once`, `plant_sway_read_back` (none expected in play),
`plant_kinds_left_in`. Not timed on a 4090.

Left: a quarter of the kinds put in on the walk were there already and are built whole again for more of their plants
(`PlantSpecies` with a far tail, 1.3 times as many each time), and taking cells out is now as large as putting them in.

## Close-up bark's search for trunks (28 Dec)

`BarkDetail3D` asks its field for the trunks near the camera every half metre walked, or 4 times a second.
`VegetationField3D::get_trunks_near()` looked at every child of the field for that: about 10,000 cells on the path traced slope, of
which 80 draw trees. As cells come and go every frame there, it also sorted the whole list of children anew each time. The field
now keeps the cells that draw trees in a list of their own, by the node tree's own add and remove calls.

- Walking the slope, cloud: 6 to 14 ms a search before, 0.03 to 0.05 after. All 332 searches of a run found the same cells in the
  same order as the old one. Counters: `trunk_searches`, `trunk_cells_asked`, `trunk_cells_passed` (5,871 against 736,748 over 120
  frames).
- On the PC before the change (S14): `BarkDetail` 1.3 to 2.0 ms a frame walking, 0.3 standing. One frame in a few
  pays all of it. Not timed there since.
- Left in this walk's scripts, none a single lump: grass tiles (3 to 5 ms with every field), `Cover` 3.2, `Landscape` 1.7. Of the
  grass, a third is the undergrowth's shade on a new tile (11 grids a frame): in the tile's worker task since 29 Dec
  ([grass.md](grass.md)).
