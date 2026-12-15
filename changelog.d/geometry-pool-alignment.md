### Fixed
- Geometry streaming: pool slots are 128 KB aligned whatever offset the allocator gives the pool buffer; small pools no longer read pages at wrong addresses. New bench docs/bench/geometry_streaming (streaming gate: teleport settle, quarter pool vs its quality scaling).
