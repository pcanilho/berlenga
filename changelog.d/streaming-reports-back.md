### Fixed
- Texture streaming: rasterized materials tell the streamer again which detail they need. Since 24 December every streamed texture stayed at its coarsest allowed size (512 px of a 4K one), however close the camera was.
- Texture streaming in the Mobile renderer no longer needs subgroup arithmetic, which Apple chips up to the A13 don't have.
- PhysXFlow3D: `terrain_path` is read again, so smoke lies on a terrain without a collision shape.
