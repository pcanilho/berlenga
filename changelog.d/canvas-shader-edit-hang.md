### Fixed
- 2D: changing a canvas shader's code while its pipelines were still compiling in the background hung the engine, on every RenderingDevice renderer.
- 2D: changing a canvas shader's code no longer leaks the old code's shaders, with an error about the render thread for each.
