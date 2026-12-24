### Fixed
- 2D: changing a canvas shader's code while its pipelines were still compiling in the background hung the engine, on every RenderingDevice renderer.
- 2D: changing a canvas shader's code no longer leaks the old code's shaders, with an error about the render thread for each.
- 3D (Forward+): changing a shader's code waits for the old code's pipelines first, so none is built from settings that are half old and half new.
- Volumetric fog: changing a fog shader's code no longer frees one of its pipelines twice, with an error for each edit.
