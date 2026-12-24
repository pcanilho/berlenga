### Fixed
- Grass: the far shell leaves keep-out areas and run-time ground edits bare, and follows them when they change.
- Grass: the far shell leaves openings in the terrain (cave mouths) bare too, follows an edit at its tiles' borders, and builds changed path tracing stand-ins over several frames instead of all in one.
- Grass: with several fields in a world, an edit no longer lets one field drop another's path tracing stand-ins, and a stand-in whose ground was bare is linked to all its tiles once grass stands there again.
