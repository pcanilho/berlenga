### Changed
- Path tracing: the paths that train the radiance cache keep their records in a small buffer (8 MB) instead of registers that every path carried, so the ray generation shader needs fewer registers and half the scratch memory.
