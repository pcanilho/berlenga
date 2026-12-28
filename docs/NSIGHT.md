# From "this view is slow" to "this is what to change", with Nsight

What an Nsight GPU Trace can tell about a slow view, how to take one from the command line, and how to read it. Written from the captures
of 28 December 2026: RTX 4090, driver 621.47, Nsight Graphics 2026.4. The tool is [tools/nsight.py](../tools/nsight.py).
Rules for any run on the card are in [GPU-SLOTS.md](GPU-SLOTS.md).

## First: is it a question for Nsight?

| Question | Ask |
| --- | --- |
| How many milliseconds does the frame or a pass take? | Not Nsight. The bench without `--gpu-profile` for the frame, with it for the passes |
| Is it the processor? | Not Nsight. `BERLENGA_FRAME_CPU_STATS=60`, see "Reading a slow frame" in GPU-SLOTS.md |
| What does one feature cost? | Not Nsight. Two shots of one launch with the feature on and off |
| **Why** does this pass take so long: arithmetic, memory, rays, waiting for code, too few threads? | Nsight |
| Which shader, function or line? | Nsight, `nsight.py shaders`. Not the path tracer's own shaders so far, see "Which shader waits" |

Nsight explains a pass that is already known to be slow. Read shares from it, never milliseconds: a capture is one frame, slowed by the tool.

## Take a capture

```sh
python tools/nsight.py list
python tools/nsight.py capture floor_pt --kind shaders --exe <editor>.console.exe --repo <the build's checkout> --out C:/tmp/nsight
python tools/nsight.py table C:/tmp/nsight
python tools/nsight.py shaders C:/tmp/nsight
```

About 3 to 8 minutes a capture. A view of your own takes `--project`, `--args` and `--ready`, the text its log prints once the view is drawing.
`--setting rendering/x/y=false` sets a project setting from the start, and `--name` keeps two captures of one view apart.

| `--kind` | Metric set on Ada | Answers | Leaves out |
| --- | --- | --- | --- |
| `shaders` (take this first) | 2, Top-Level Triage, with the shader profiler | What the threads wait for, how many run, how full their groups are, which unit is busiest | Registers |
| `units` | 1, Throughput Metrics, multi-pass | How full the registers are, cache hit rates, the ray units | Waits for rays |
| `draws` | as `units`, with every draw timed alone | Which draws are dear | As `units`; the frame is slower still |

What the script does, and why. Each step stands for a capture that was lost:

1. **Launches the view once without Nsight.** Shaders with debug information have a cache of their own and compile for minutes. This also reads the card's clock.
2. **Runs `ngfx`** with this call:

   ```sh
   ngfx --activity "GPU Trace Profiler" --exe EDITOR --dir PROJECT --args "--gpu-markers --log-file LOG --generate-spirv-debug-info ..." \
     --start-after-frames 3500 --limit-to-frames 1 --auto-export --architecture=Ada --no-timeout --trace-timeout 1800 \
     --set-gpu-clocks unaltered --metric-set-id=2 --real-time-shader-profiler --output-dir DIR
   ```

   `--gpu-markers` gives the passes their names. `--generate-spirv-debug-info` gives functions theirs. Never add `--gpu-profile`.
3. **Accepts the capture only if** the view had been drawing for 15 seconds and `REPRO_INFO.xls` says `Real-Time Shader Profiler  Enabled`.
4. **After a capture that was broken off,** launches the view again and compares the clock.

Rights: on 28 December every capture ran as an ordinary user, shader profiler included, and `ngfx` never asked for more. The driver may still
refuse its counters elsewhere (`ERR_NVGPUCTRPERM`). NVIDIA's cure is a switch in the NVIDIA Control Panel that opens them to all users
([NVIDIA](https://developer.nvidia.com/nvidia-development-tools-solutions-err-nvgpuctrperm-nsight-graphics)). That changes the machine, so ask its owner first.

## Read the tables

`table` prints two lists for each capture. Start with the slowest pass in the first, then find it in the second.

| Column | Means |
| --- | --- |
| busiest units | Share of each unit's peak. SM is the shader cores, L1TEX and L2 the caches, VRAM the memory, CROP and ZROP colour and depth writes |
| seats filled of 48 | Thread groups (NVIDIA: warps) living on a shader core at once. An Ada core has room for 48. In brackets: vertex, pixel and compute threads |
| waiting for: code | "No instruction": the next piece of the shader is not in the instruction cache |
| rays, memory | "Long scoreboard": an answer from the ray units, or from a texture or buffer |
| maths, fixed, barrier | The arithmetic units are full; a short fixed delay; a compute group waits for its other threads |
| none | The thread ran, or could have |
| lanes | How many of a group's 32 threads do useful work, in percent |
| registers | Share of the register file in use, only in `units` and `draws` |
| ray units | Share of the time the ray tracing cores are busy |
| code in L2 | Share of the L2 cache's peak that goes to fetching shader code and constants |
| instructions a pixel group | Instructions run for each 32 pixels written, the vertex work included. Pixels are colour writes, or depth writes in a pass without colour. Overdraw and helper threads count too, so it is more than one group runs: 98,000 in the raster ground pass, which starts 2.5 threads for each pixel it writes. Compare passes with it. "-" for compute and ray tracing, and below 10,000 pixels |

A share in the waits is a share of the resident threads' time, not of the pass. Halving a wait of 70% does not promise 35% of the milliseconds.

## What a pattern means, and what to try

First the busiest unit. NVIDIA's rule: [above 80% the pass is efficient, so give that unit less work; below 60% something is waiting, so find out what; between them, both](https://developer.nvidia.com/blog/the-peak-performance-analysis-method-for-optimizing-any-gpu-workload).

| Pattern | Reading | Try | Known here |
| --- | --- | --- | --- |
| One unit above 80% | That unit is the limit | Less work for it: fewer pixels, smaller formats, fewer texture reads | Only small passes, such as depth reconstruction on L1TEX (0.1 ms) |
| `code` is the largest wait, `code in L2` near 33 | The threads need more different code than the instruction cache holds | **Run less code**: fewer hits shaded, fewer light rays, rare work in a pass of its own. In the path tracer, making the shader smaller does not do it; for raster that is not tested yet | Path tracer: 13 to 18% less code gave 0.5 ms or less. Lighting half of the bounces gave 3.7 of 45 ms. The caustic photons in a pass of their own (`caustics_own_pass`) gave 5.3 ms in the high view, 6.7 on the slope and 8.4 on the floor, that pass already paid |
| `rays` is the largest wait, ray units busy | Traversal is the cost | Fewer or shorter rays, simpler geometry, opacity micromaps | Not seen yet: 19% at most, in the meadow |
| `memory` is the largest wait | Texture or buffer latency | Lower mip levels, fewer dependent reads, reads grouped together. [NVIDIA's example](https://developer.nvidia.com/blog/optimizing-vk-vkr-and-dx12-dxr-applications-using-nsight-graphics-gpu-trace-advanced-mode-metrics/): mip levels in hit shaders, 5.18 to 4.64 ms | Vertex capture for the path tracer: 15 to 41% |
| Registers near 100%, few seats filled | No room for more threads, so every wait hurts | Less live state across trace calls. [Indiana Jones](https://developer.nvidia.com/blog/path-tracing-optimization-in-indiana-jones-shader-execution-reordering-and-live-state-reductions/): 222 to 84 bytes, 15% off the trace | Path tracer: 97% full, 15 of 48 seats |
| Few seats filled, registers with room | Threads are not started fast enough, or the pass is small | Look at the geometry in front of the pixels, thread group size, passes that wait for each other | Raster ground: 6 of 48 seats, 64% of the registers |
| `lanes` near 50 | Neighbours take different branches or materials | Sorting (SER), one material path for more surfaces | Path tracer 45 to 58 |
| A depth-only pass runs about as many instructions a pixel group as its colour twin | The compiler kept colour code whose result nobody uses | Leave that code out of the depth variant | The water's second refraction layer: 25,800 against 28,500, and 0.73 ms against 0.87. The cure is not timed yet |
| Many vertex seats, hardly any pixel seats | The vertices are the cost, not the pixels | Fewer or simpler vertices: levels of detail, culling | Raster depth pre-pass: 8.3 against 0.1 |
| `waits for other passes` beside a pass | Barriers drain the card around it | Merge or move the pass, async compute | Small passes only |

On "no instruction" NVIDIA adds two cautions. It is [harmless when the shader cores are near their peak, and otherwise more resident
threads can hide it](https://forums.developer.nvidia.com/t/finding-cause-of-no-instruction-stall-and-optimizing-for-it/236499); with the registers full, that way is closed until live state shrinks.
And smaller code does help where [one hot loop just overflows the cache](https://developer.nvidia.com/blog/improving-gpu-performance-by-reducing-instruction-cache-misses-2/) (39,360 to 16,912 instructions). Many materials in one trace are not that case.

A pattern is a reading, not a proof. The proof is a pair of timed shots with the change on and off.

## Worked example: the path traced valley floor, 28 December 2026

1. **Known before Nsight:** 57 ms a frame, 45 of them in the trace.
2. **`table`** for the `shaders` capture. Trace pass: busiest unit L2 at 26%. No unit is the limit, so something waits.
3. **Waits:** code 74, rays 8, memory 7. Seats 15 of 48, lanes 45. The `units` capture adds: registers 97% full, ray units busy 8% of the time.
4. **Reading:** neither rays nor memory. The threads wait for shader code, and no more of them fit.
5. **What earlier trials say about the cures:** smaller shaders gave almost nothing, and so did ending bounces before their shader starts. That leaves running less code.
6. **What to change:** the parts whose code runs for every hit. Switching them off one at a time gave their size: caustics 10.0 ms, light at the bounces' hits 7.7 at a rate of one in eight, the sky's own ray 4.3.
7. **Proof of the first cut:** lighting half of the bounces, timed on and off in turn, 45.0 to 41.4 ms.
8. **Proof of the second:** the caustic photons moved out of the trace into a pass of their own. The trace went from 43.3 to 33.8 ms, and the new pass takes 1.2. Leaving caustics out altogether saves only 1.1 ms more of trace.

The other views the same day:

| View | Code | Rays | Memory | Running | Seats of 48 | Lanes |
| --- | --- | --- | --- | --- | --- | --- |
| Floor, path traced | 74 | 8 | 7 | 2 | 15 | 45 |
| High view, path traced | 79 | 4 | 5 | 2 | 15 | 53 |
| Slope with plants, path traced | 74 | 10 | 5 | 2 | 15 | 50 |
| Bamboo meadow, path traced | 63 | 19 | 5 | 2 | 15 | 58 |
| Floor, raster, ground pass | 35 | 0 | 10 | 23 | 6 | 58 |

## Traps

- **The card stays slow after a broken-off capture.** By default Nsight [locks the card to its base clock](https://docs.nvidia.com/nsight-graphics/UserGuide/gpu-trace-overview.html). After a capture that was
  stopped by hand, everything ran 1.24 times slower for over half an hour, the ratio of the 4090's boost to its base clock (2,775 to 2,235 MHz). No clock was logged at the time, so the lock is the likely
  cause and not a proven one. It was gone after the next captures ran to their end, without a restart. Check under load: `nvidia-smi --query-gpu=clocks.gr --format=csv -l 1` while a view draws. The script passes `unaltered` and warns when the clock comes back lower.
  The exports tell too: folder `BASE` is a locked capture, `BASE_UNLOCKED` one at normal clocks. Milliseconds of the two do not compare.
- **240 seconds.** `--trace-timeout` counts from the start of the wait, not from the capture. With debug information the shaders alone can use it up. The message is "Data fetching never started".
- **The shader profiler switched itself off.** Metric set 0 refuses it, with one line in the output ("it will be disabled"). Two days of captures were empty for that. Look at `REPRO_INFO.xls`.
- **"Unattributed" threads.** In set 2, compute and pixel threads are counted by shader, but every ray tracing thread is "unattributed". The waits still hold for the pass as a whole; which shader waits is not in the exports, see "Which shader waits".
- **`No module named 'run_slot'`.** `nsight.py` needs `tools/run_slot.py` beside it. Copy both when it runs outside the source tree.
- **Percent or number.** Most columns come twice, as a number per core and as a share of the peak. 9.5% of 48 seats is under 5 threads, not 9.5.
- **Shares from multi-pass captures** leave out the ray waits and the threads that ran, so all others look larger. The script prints waits for `shaders` captures only.
- **Counts that mislead.** Indirect draws count as 0 in `fe__draw_count`. 33 columns of a `units` export come twice, the second copy with other values; the script takes the first.
- **"Timestamp overflow. Trace may be missing some data"** in the output: the frame had more than 100,000 timestamps (`draws` in the valley, the meadow). Treat its smallest passes as incomplete.
- **Too early.** `--start-after-frames` counts loading frames as well. A capture of the loading screen looks like a valid one.
- **One frame.** The path tracer rebuilds plants on some frames only. A pass that is missing or doubled may be that frame's luck.

## Which shader waits

`ngfx --auto-export` writes the pass tables, not the shader samples. `nsight.py shaders DIR` reads those out of finished `shaders` captures and writes two files beside each:

| File | Holds |
| --- | --- |
| `shader_pipelines.csv` | Every shader with its share of the frame's samples and its four largest waits |
| `hotspots.csv` | The source lines with the most samples, with file, function and line: first the frame's (`frame`), then those of each of the six busiest shaders (`shader N`). Nsight gives at most 40 lines a list, whatever is asked for |

Captures taken without the shader profiler (`units`, `draws`) are skipped. Shares are percent of the whole frame's samples, not of one pass. Shaders carry no names of ours, only a hash as file name; the functions in `hotspots.csv` tell which one it is.

**The path tracer's own shaders need one setting.** In a normal run 87% of the valley floor's samples and 80% of the slope's are "(unattributed)", and no ray generation, hit or miss shader is in the list.
The ray generation and miss shaders come from a pipeline library of their own (`general_shader_library`). Compiled into the link instead, every shader is listed and 1% is left without a name (28 December, the valley floor):

```sh
python tools/nsight.py capture floor_pt --kind shaders --setting rendering/pathtracing/precompile/general_shader_library=false --name raygen --exe ... --out C:/tmp/nsight
```

It takes about ten minutes, since the pipeline is compiled anew. The trace waits the same there as in a normal run (74% for code, 8% for rays), so the shares hold for both. What it showed on the floor, in percent of the frame's samples:

| Shader | Share | Waits for its code | What it is |
| --- | --- | --- | --- |
| Ray generation | 22 | 84% | Camera program: the path's loop, lights, sky, water and air |
| Closest hit `0xa65a3a58` | 15 | 76 to 78% | Ground: attributes, virtual texture, shadow rays; in one of its uses mostly the scree's stones |
| Ray Tracing Traversal, Scheduler | 13 | 14%, 63% | NVIDIA's own |
| Closest hit `0xbd8b4914` | 11 | 76% | Ground, the scree's stones: `tm_rd_near_cell`, `tm_rd_stone1`, `tm_rd_pom` |
| Closest hit `0x9cd8d3f5`, any hit `0x25269406` | 14 | 63 to 84% | The river's surface |

One program can be listed more than once, with another index for each use: add those with the same `file`.

**Find the line.** `line` counts in the shader as compiled, with its includes put in, so it is not the line of a file. Look for the function's own line there and count from it. In the ray generation shader the two busiest lines of `main()`
follow the path's trace and the call of the hit shader, the next ones a shadow ray's trace. The wait is for the code of the shader a thread comes back to. So fewer trace and shader calls shorten it, and smaller shaders hardly do ([pt-code-size.md](ideas/pt-code-size.md)).
That is our reading of these lines, not something Nsight says.

How the script reads a capture, for whoever extends it: `ngfx-mcp.exe` lies beside `ngfx.exe` (2026.4, an alpha). It answers JSON lines on its standard streams with `--transport stdio --profile native`, protocol 2026-07-28.
There is no `initialize`; it starts with `server/discover`, and every request carries protocol version, client info and capabilities in `params._meta`, or it says "Invalid request metadata". The tools used are
`gpu_trace.open_trace`, `gpu_trace.get_shader_catalog` and `gpu_trace.get_shader_profile`.

Still only in Nsight's window: **Ray Tracing Live State**, what is kept across each trace call in bytes, and **Top-Down Calls**, the samples by function
([NVIDIA's description](https://docs.nvidia.com/nsight-graphics/UserGuide/shader-profiler.html)). Open the `.ngfx-gputrace` there and select the pass on the timeline first. No export is documented: take a screenshot.

## More from NVIDIA

- [GPU Trace, with every command line option](https://docs.nvidia.com/nsight-graphics/UserGuide/gpu-trace-overview.html); `ngfx --help-all` lists those of the installed version
- [Shader Profiler: the views and each stall reason](https://docs.nvidia.com/nsight-graphics/UserGuide/shader-profiler.html)
- [The peak performance percentage method](https://developer.nvidia.com/blog/the-peak-performance-analysis-method-for-optimizing-any-gpu-workload)
- [Finding a shader's limit with the Shader Profiler](https://developer.nvidia.com/blog/identifying-shader-limiters-with-the-shader-profiler-in-nvidia-nsight-graphics/)

Our own notes that used it: [pt-code-size.md](ideas/pt-code-size.md), [pt-core-occupancy.md](ideas/pt-core-occupancy.md), [pt-closest-hit-registers.md](ideas/pt-closest-hit-registers.md).
