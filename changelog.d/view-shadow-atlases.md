### Changed
- Forward+ and Mobile: each viewport keeps the sun's shadows in an atlas of its own (up to eight), so a second view, such as a split screen, a `SubViewport` with its own world or a reflection probe, no longer makes the main view draw all its shadow cascades again. An atlas goes back after 60 frames without use.
### Fixed
- Forward+ and Mobile: far sun shadows of the main view shifted slightly while a second view was drawn.
