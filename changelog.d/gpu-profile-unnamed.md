### Added
- `--gpu-profile` names the compute work of water wakes, live water, ground deformation, ground ripples, street water, grass tile fill, cloth and hair.
### Changed
- The default of `debug/settings/profiler/max_timestamp_query_elements` is now 1024 (was 256), room for the extra names in scenes with many water bodies.
### Fixed
- `--gpu-profile` left out the work recorded between a pass group's marker and the next pass, so its lines could add up to less than the total. That work now has its own "(unnamed, ...)" line.
