### Fixed

- Mobile in VR (stereo multiview): lit surfaces draw again. Their shader had not compiled for two views since Mobile gained volumetric fog, and the render pass set was made for one view.
- Mobile: with `mobile/cached_shadows` off (the default until lately), distant sun shadows no longer flicker off every second frame: the far cascades kept from the last frame were cleared.
- Mobile: a `FogVolume` with `pixel_distance`, such as `WeatherMap3D`'s ground mist, is no longer missing near the camera when volumetric fog is on: the froxels draw the whole volume. The same goes for Forward+ with MSAA.
- Smoke shadows: particles in world coordinates (the default) cast their shadow under the smoke, no longer moved by the emitter's position a second time (Forward+ and Mobile).
- Mobile SSAO: surfaces that cut themselves by `SCREEN_UV` no longer leave holes under dynamic resolution, a surface that writes and tests its own stencil no longer vanishes, transparent surfaces no longer take the occlusion of what is behind them, and the wireframe debug view works with it.
- Mobile SSAO: the depth prepass's pipelines are compiled ahead with the others instead of at first draw.
- Mobile cached sun shadows: a MultiMesh's visibility ranges are measured from the held position the cache counts, as in Forward+.
- Mobile: per-instance visibility ranges follow `rendering/gpu_driven/multimesh_culling_mobile` alone, no longer Forward+'s `multimesh_culling` too.
- `VegetationField3D` groups its tiles in draw blocks only where the renderer in use culls per instance, so Compatibility, and Mobile with that cull off, no longer swap or end whole blocks at once.
- Editor: SSAO, fog volumes and MultiMesh range fades no longer warn that they do not work on Mobile, and the Mobile inspector shows every SSAO property.

### Changed

- Dynamic resolution on Mobile says once in the log which feature keeps it at full size, and the thermal steps say when dynamic resolution is off, as steps 1 and 2 then do nothing.
