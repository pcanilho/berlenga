### Changed
- Timing no longer changes what it times. Water's own timestamps ran in every frame and ordered the GPU's work around each water pass: a pool went from 75 to 26 barrier levels a frame, with the same picture. Terrain pages and ray traced GI's passes are timed only when something reads the times, and baking many terrain pages in one frame no longer runs out of timestamps. (#746)
