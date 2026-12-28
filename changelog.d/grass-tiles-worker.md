### Changed
- GrassField3D builds its near and far tiles of blades on workers and puts each in place four updates later (later still when the workers are behind), its old tile drawn until then, so walking through grass no longer holds the frame up.
- GrassField3D's far tiles look their stones up as the near tiles do, without a hashed search per blade.
