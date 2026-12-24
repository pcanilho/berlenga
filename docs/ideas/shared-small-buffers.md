# Small buffers share a few large ones (24 Dec)

A large outdoor scene holds about 100,000 small GPU buffers: records of MultiMeshes (half of them, 4 KB on average), index
buffers of levels of detail, small vertex and index buffers, small acceleration structures. Each was an allocation of its
own among the big ones. They live long, so after a jump to another view, when the big buffers go, a few small ones stay in
every 256 MB block of the allocator. No block empties and none goes back to the driver. A long path traced run ended with
14 GB in use and 6.3 GB of holes, 0.15 MB each on average, and ran into the memory budget.

## Sources

- **Unreal's Vulkan backend** (API reference, VulkanRHI: `FMemoryManager::AllocateBufferPooled`,
  `FVulkanSubresourceAllocator`, `FBufferSuballocation`; read in the 4.27 pages, the newest that list them). A small
  buffer is a range of a larger `VkBuffer`, inside the graphics backend.
- **Vulkan Memory Allocator**, "Virtual allocator" chapter: `VmaVirtualBlock` runs the allocator's own TLSF algorithm over
  any range, with handing out pieces of one large buffer as its first use.
- **Vulkan 1.4.346** (`VK_KHR_device_address_commands`, 2026) binds index and vertex data by address: the API moves away
  from one buffer object per resource.
- **Vulkan specification**: the alignment a buffer needs depends only on its usage and flags, so ranges of a buffer with the
  same usage need no more than that; acceleration structures start at multiples of 256.

## Design

- In the Vulkan driver (`RenderingDeviceDriverVulkan::_buffer_create()`), so nothing above it changes: a `BufferID` is still
  one buffer with its own size, address and barriers. `BufferInfo::offset` says where it starts; descriptors, binds, copies,
  clears, indirect draws, barriers and structure creation add it. "Whole buffer" barriers and clears end where the range does.
- Shared: device-local buffers up to 64 KB, structures included. Not shared: buffers the CPU maps, texel buffers, shader
  binding tables, micromap storage and input, structures about to be compacted (they have blocks of their own), and
  everything under `--extra-gpu-memory-tracking`.
- One pool per set of usage flags. A pool's shared buffers grow with it, 256 KB to 4 MB, so a small scene pays little.
  First fit in creation order lets the later ones empty; an empty one is freed, except one per pool.
- `RD_MEMORY_REPORT` prints how many small buffers there are, in how many shared ones.
- Under `--gpu-validation` and in captures the shared buffer has a name with its usage; its ranges have none.

Direct3D 12 and Metal are unchanged.

## Checks (software renderer)

- 60,000 MultiMeshes of 8 to 800 records made among textures, nine tenths dropped at each of ten jumps: holes went from 5,681
  (0.14 MB each on average) to 82 (8.2 MB), allocations from 6,925 to 256. Making them took 2.1 s instead of 2.4 s.
- Stills with and without sharing match to the pixel: 4,000 MultiMeshes in raster, GPU written records, cages and mesh
  parts path traced. The validation layers report nothing.
