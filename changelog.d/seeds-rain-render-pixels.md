### Fixed
- SeedDown3D: small flying seeds no longer flicker out at low render scales: each is drawn about a pixel and a half wide, and as many fewer of them as keeps their cover (`min_pixels`). A seed that lands or dies no longer gives other seeds its motion vectors.
- RainFall3D, SnowFall3D, GroundStreamers3D: particles keep their least width in pixels of the 3D render, not of the window, so they hold together under an upscaler.
