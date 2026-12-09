### Added
- Path tracing samples the sky's light directly, by an importance map of its radiance (rendering/pathtracing/sky_light_sampling) (#439).
- ReSTIR PT indirect light reuse in its own temporal and paired spatial passes, with one reservoir for direct and indirect light, hybrid shift, colour weights and dual motion vectors (rendering/pathtracing/indirect_reuse, off by default) (#439).
- Path guiding of the first bounce from the directions the reuse keeps (ReSTIR PG; rendering/pathtracing/indirect_reuse_guiding, off by default) (#439).
- Compatibility-guided neighbour selection for the reuse's spatial pass (rendering/pathtracing/indirect_reuse_neighbor_selection, off by default) (#439).
- Temporal fallback for indirect light reuse at disocclusions (rendering/pathtracing/indirect_reuse_temporal_fallback, off by default) (#439).
- Temporal visibility shortcut for indirect light reuse (rendering/pathtracing/indirect_reuse_temporal_visibility_shortcut, off by default) (#439).
- A switch for the Enhanced rules' duplication cap (rendering/pathtracing/indirect_reuse_duplication_cap, on) (#439).
- Fewer spatial reuse partners for pixels with a full history (rendering/pathtracing/indirect_reuse_adaptive_neighbors, off by default) (#439).
- Variable rate ray tracing for the path tracer: a fixed sample budget, fewer bounces traced where the reuse's history is settled (rendering/pathtracing/indirect_reuse_variable_rate, off by default, and indirect_reuse_variable_rate_budget) (#439).

### Changed
- The path tracer's ray generation shader keeps less state across its rays (radiance cache records keep the cell key, the reuse keeps its candidate in memory), about a third less scratch with the reuse on (#439).
- The path tracing radiance cache also serves surfaces under environment fog (#439).
- Indirect light reuse (rendering/pathtracing/indirect_reuse) also runs under environment fog (#439).
- Indirect light reuse's passes run in a pipeline variant of their own, so the trace's shader carries none of their code (#439).
- With indirect light reuse at one sample a pixel the trace's shader keeps about as many registers as without it: the reuse's candidates are made in its temporal pass, and its per-sample state waits in memory (#439).

### Fixed
- Indirect light reuse no longer lets reused light through translucent or backlit surfaces (foliage turned white with Ray Reconstruction), and drops last frame's samples whose point moved away (#439).
- Indirect light reuse leaves out reused light that is not finite instead of adding it to the frame (#439).
- The Enhanced duplication cap counts copies of a sample by its identity, as the paper does, instead of counting every
  sample of one point light as a copy (#439).
- Motion vectors of still geometry no longer depend on the driver's world-to-object matrix (#439).
- The path tracer's trace with indirect light reuse on uses about as many registers as with reuse off, and the reuse passes leave out the hybrid shift's replay unless Enhanced reuse is on (#439).
- With indirect light reuse on and Enhanced off, the path tracer's hit shaders leave out the Enhanced rules and the hybrid shift (#439).
- The grass bench takes --pt-scale=S for path traced stills through DLSS at a realtime scale (#439).
- Indirect light reuse stores its per-pixel reservoirs and records word by word across the screen, so neighbouring pixels write neighbouring memory (#439).
