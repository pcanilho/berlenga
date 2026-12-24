### Fixed
- `PhysXFlow3D` runs on phones whose GPU allows compute workgroups of 512 threads, as Arm's Mali does; it asked for 1,024 and drew puffs there (#1025)
