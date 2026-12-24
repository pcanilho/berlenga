### Fixed

- See-through materials no longer count as shadow casters: moving glass, water, smoke or blended hair near a lamp made it draw its shadow map again every frame, and filled the sun's caster lists. The shadows are the same (#1057)
