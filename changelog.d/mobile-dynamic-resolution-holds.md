### Added

- `CompositorEffect.supports_dynamic_resolution` and `RenderSceneBuffersRD.get_render_size()`: a compositor effect that works on the part of the buffers a frame is drawn in can say so, and dynamic resolution stays on while it runs (Forward+ and Mobile). Lens dirt, lens flare, light shafts, fluid surfaces and gas do.

### Changed

- Dynamic resolution on Mobile now works with SMAA, depth of field and VR. In VR it goes through FSR 1 or GSR 1, or, with no upscaler, draws each view in a part of the headset's image and has the headset show that part (OpenXR and the native mobile interface). A headset's own shading rates (`Viewport.VRS_XR`) still hold the full size.

### Fixed

- VR (Forward+ and Mobile): SMAA, FSR 1, GSR 1, and FXAA with a 3D scale other than 1 drew nothing (a black headset, with errors in the log). They draw both views now.
- Mobile in VR: FXAA and the glow map read the right view.
- Mobile: depth of field keeps what is in focus sharp. At Medium and High quality the whole picture was softened and moved by up to a pixel.
- Mobile: depth of field with physical camera attributes blurs by the camera's own aperture and focus, as on Forward+.
- Dynamic resolution, all renderers: leftover memory in a new buffer's undrawn area could reach the picture at the right and bottom edge (a black or colored strip, most with HDR 2D or light shafts). Scene buffers are cleared the first time they are used.
