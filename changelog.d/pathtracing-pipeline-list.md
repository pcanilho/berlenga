### Added

- Path tracing: a project can ship a list of its pipelines, so a player's first launch builds them behind the loading screen instead of during play. Play through the project with `--record-pathtracing-pipelines`; exports include the list (`rendering/pathtracing/precompile/project_list`). It serves any GPU and stays valid across engine versions.

### Changed

- Path tracing: pipelines built at start-up are linked with their materials right away, and recorded ones follow the settings and GPU in use now.
