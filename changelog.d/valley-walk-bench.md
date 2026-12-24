### Added

- `BERLENGA_FRAME_CPU_LONG_MS=N` prints what each frame over N ms did: its parts, its costliest nodes and its costliest render passes. `BERLENGA_FRAME_CPU_STATS` also names the costliest nodes.
- The landscape bench can walk its camera through the timed frames (`--time-walk`).
- Landscape bench: `--go` lets the weather run through the timed frames; without it they are timed with the weather held for the still, as before.
