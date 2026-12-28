### Changed
- Materials no longer read weather, snow and mud maps with nothing on them: a dry summer scene stops paying for rain, frost, salt and snow at every pixel and path traced hit (`rendering/shading/skip_empty_effect_maps`).
