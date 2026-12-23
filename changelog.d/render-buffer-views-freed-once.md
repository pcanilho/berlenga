### Fixed

- Path tracing: closing or resizing a path-traced viewport that draws the sky with its own shader no longer prints "Attempted to free invalid ID": a texture view of the render buffers was freed after the texture it shares, which had already freed it.
