### Fixed
- Path tracing: materials no longer drop out of the traced frame for long after they load. The traced pipeline variant's hit-group rebuild runs before a standby variant's, a freshly built variant without its hit groups is not traced while a complete one fits, and a rebuild that takes two seconds or more is logged (#438).
- Path tracing: the templates' shots wait until no hit group is compiling and no surface is pending, after at least two traced frames, instead of passing on the first frame before anything was counted (#438).
