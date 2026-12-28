### Fixed
- A loading screen that turns 3D off (`Viewport.disable_3d`) can now wait for the scene's shaders: they are compiled while it shows, including those that temporal anti-aliasing or upscaling, SSR, SSAO, SSIL and SDFGI need. They were only asked for at the first 3D frame, which then froze until they were ready (31 s once, for a large water shader).
