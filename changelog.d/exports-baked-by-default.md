### Changed
- Export: the shader baker (`shader_baker/enabled`) is on by default, so a device's first launch doesn't compile the shaders. The export warns when nothing could be baked (a `--headless` editor, or a rendering driver this machine can't make shaders for) and when the editor runs another renderer than the target's.
