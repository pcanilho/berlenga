### Added
- Stochastic texture filtering: spatial shaders get STOCHASTIC_FILTERING and STOCHASTIC_RANDOM, true wherever the frame is averaged afterwards (TAA, temporal upscalers, the path tracer). TerrainMaterial3D reads one projection and one hex tile for each layer's colour instead of their weighted blend. Setting rendering/textures/stochastic_filtering (on).
