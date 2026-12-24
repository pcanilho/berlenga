### Fixed
- Path tracing with shader execution reordering: the walk of shadow and sky rays through simulated gas is one plain loop, a candidate cure for a lost device in large scenes with waterfall mist on NVIDIA cards.
