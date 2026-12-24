# Buffers read back beside the frame

24 Dec 2026. A raster walk through the valley on the 4090 had clusters of long frames, with 40 to 80 ms in one step of the
main thread. The step changed: footprints, weather, ground cover, or what follows the draw. The same pattern came up in the
cloud with a test driver that pretends a frame takes the card 37 ms: 58 of 1,200 walked frames were over twice the median,
and some 170 waits of 37 to 93 ms fell in the walk.

## Cause
A mesh made on a worker thread is read back by whoever needs its triangles: the plant generators, the world cache as it
saves, a cut stalk. The engine keeps no copy on the processor (only for four frames after it was made, and 4 MB in all:
[phone-wake-freezes](phone-wake-freezes.md)). `RenderingDevice::buffers_get_data()` put the copy into the frame's commands,
sent the unfinished frame off and waited for every frame in flight. A worker can't do that itself, so the call is queued,
and the next server call of the main thread runs it. That node, whichever it was, showed the cost.

Found with `BERLENGA_GPU_WAIT_MS` and its `QUEUED CALL` lines. Not timed on the 4090 yet.

## Technique
A copy queue. Vulkan and Direct3D 12 cards have a queue for copies alone, which runs while the graphics queue draws; Khronos'
tutorial describes it for uploads (Vulkan tutorial, "Non-Blocking Data Uploads: Utilizing the Dedicated Transfer Queue",
https://docs.vulkan.org/tutorial/latest/Synchronization/Transfer_Queues_Streaming/02_non_blocking_uploads.html). The engine
sends new meshes and textures to the card that way (transfer workers, from Godot 4.4). Reads now take it too:
`RenderingDevice::_read_buffers_aside()` copies on that queue and waits for its own fence alone.

- **Which buffers**: those that still hold what they were made with. The render graph now notes on a buffer that a command
  wrote it (`ResourceTracker::written`). Such a buffer is read the old way, after the frames that write it. So is one made
  empty, as a shader may have written it through its device address, which the graph can't see, and one the processor writes
  in place. Meshes that aren't skinned or edited all qualify.
- **Contents still on their way**: a buffer made in this frame is waiting in a transfer worker's command buffer. That one is
  sent off and waited for first.
- **Sharing**: buffers are made for both queue families (`VK_SHARING_MODE_CONCURRENT`), so none changes hands.
- **A card with one queue** (many phones): the copy is a submission of its own. It runs behind the frames already sent, but
  the frame being recorded stays whole.
- **Direct3D 12 without enhanced barriers** keeps the old way: it moves a buffer between states to copy it, which a copy queue
  can't do.
- **Textures** are not covered: a texture belongs to one layout at a time, and the graph moves it between them.

## Other ways
- An asynchronous read (`buffer_get_data_async`) costs the caller two or three frames for each mesh. The world cache reads
  meshes one after the other as it saves a new world (some 1,900 reads in the test walk), so that would add up.
- A copy on the processor of every mesh would cost its size in memory a second time.

## Checking it
- `docs/bench/buffer_reads` (in tools/precheck.sh): buffers read in the frame that made them, later, in part, after an update,
  bound to a shader but not written, and written by one. Every byte must match, and the counters must show which way each took.
- `PERF_FEATURES`: `buffer_reads` and `buffer_reads_aside` should be equal over a walk.
