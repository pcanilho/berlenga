### Changed

- Grass and vegetation fields: less main thread time a frame. The undergrowth's ground map is baked about seven times faster and holds its frame budget, heavy trees are counted once a frame, and the flood map refreshes in smaller steps while the camera stays put. The maps are unchanged.
