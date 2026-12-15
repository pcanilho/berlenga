### Added
- Path tracer: cached levels of detail of streamed static meshes can build their ray tracing clusters straight from resident geometry pages, and hits read those clusters from their pages (`rendering/streaming/path_traced_pages`, off until a 4090 A/B; devices with cluster acceleration structures).
