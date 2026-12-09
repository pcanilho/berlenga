### Changed
- Path tracing: ray proxies (rendering/pathtracing/ray_proxies) are on by default; diffuse bounces trace opaque stand-ins of alpha-tested plants, about 0.8 ms faster on a dense meadow and 1-2 ms less trace in a valley at 2560x1440 on an RTX 4090, with no visible change.
