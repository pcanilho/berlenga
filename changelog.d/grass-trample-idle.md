### Changed
- Grass and plants bent by a steady river current cost less processor time: the bend map goes to the graphics card only when it changes, and blades that spring back come to rest instead of moving by ever less.
- `BERLENGA_FRAME_CPU_STATS` prints a `FRAME_CPU_NODES` line: the 24 costliest nodes in process and physics steps, by name.
