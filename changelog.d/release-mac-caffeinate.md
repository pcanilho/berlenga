### Changed
- Release workflow: jobs on a self-hosted Mac keep it awake (caffeinate) so a sleeping laptop no longer stalls a build.
- Release workflow: on a self-hosted Mac, iOS simulator template slices are skipped (device exports only), cutting the Apple builds from 12 to 8.
- Release workflow: after publishing, keeps the newest three published releases and deletes drafts and older releases with their tags; workflow artifacts expire after 3 days (14 for build-only runs).
