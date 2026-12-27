### Fixed

- Ray-traced GI (`rendering/raytraced_gi/enabled`) no longer slows down until the driver resets the graphics card in scenes with many plants. Its rays met every plant's near and far form together, and the unused slots of the plants' draw blocks, parked far outside the world. (#PRNUM)
- Path tracing and ray-traced GI leave out MultiMesh instances scaled to zero, in place of building them into the ray tracing scene.
- Ray-traced GI splits its rays into dispatches no longer than `rendering/pathtracing/max_dispatch_time_ms`, as path tracing does.
