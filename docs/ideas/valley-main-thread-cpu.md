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

Headless S1: 433 ms -> 212 ms (1-3) -> 157 ms (1-4). Next: the spray's breaking_at per wet cell (the shore's
wind-sea height is recomputed per query), the breakers' lip mesh every tick, the mist atlas built when nothing
path traces.
