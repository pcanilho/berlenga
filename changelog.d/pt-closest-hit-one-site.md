### Changed
- Path tracer: the closest hit evaluates hair, the specular lobe, the bounce densities and the vehicle mud's gradient through one call each, so its compiled code is up to a fifth smaller (more with vehicle mud) with fewer spilled registers and the same image.
