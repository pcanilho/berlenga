### Changed
- Sky: a real-time sky's radiance filtering runs on the lighting async compute queue beside the depth pre-pass and shadows (or the path tracer's acceleration structure builds) (rendering/environment/sky/async_radiance_filter, on; same image).
