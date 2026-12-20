### Added

- Mobile renderer: volumetric fog (`rendering/environment/volumetric_fog/mobile/enabled`, off by default). The same froxel fog as Forward+ (sun and its shadow, fog volumes, omni, spot and area lights) in a smaller grid (`mobile/volume_size` 48, `mobile/volume_depth` 32), composited by opaque, transparent and sky passes.