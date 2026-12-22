### Changed
- Release workflow: jobs on a self-hosted Mac keep it awake (caffeinate) so a sleeping laptop no longer stalls a build.
- Release workflow: on a self-hosted Mac, iOS simulator template slices are skipped (device exports only), cutting the Apple builds from 12 to 8.
