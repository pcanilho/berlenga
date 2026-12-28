### Fixed
- Path tracing: bounced light passes blended surfaces that cast shadows (window glass, rain, smoke) instead of hitting them as solid ones, whatever their opacity; the sky's light sample is filtered by their opacity where bounces peel them (#751).
