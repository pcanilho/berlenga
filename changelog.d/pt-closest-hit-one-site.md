### Changed
- Path tracer: the closest hit evaluates hair, the specular lobe and the bounce densities once per call, so its compiled code is up to a fifth smaller with fewer spilled registers and the same image.
