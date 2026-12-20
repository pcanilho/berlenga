### Changed
- Precheck memory stage: a run that reaches the 1800 s limit after the scene settled is judged on the settled samples it took (at least 8), instead of failing; it still fails when surfaces were pending or too few samples came.
