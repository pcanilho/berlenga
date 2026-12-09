### Changed
- Path tracer: sun and lamp samples share one light and material evaluation in the closest hit, so it compiles smaller with fewer spilled registers and the same image.
