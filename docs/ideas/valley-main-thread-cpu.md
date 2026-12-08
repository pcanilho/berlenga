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

Next: the grass flood map's high-water queries (each reads the ground four times for the beach slope; several grass
fields each build the same map), the spray sources' relief reads, the mists' per-cell wall fade.
