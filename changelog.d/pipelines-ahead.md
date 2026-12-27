### Fixed
- Forward+: a surface that moves no longer stalls the first frame that draws it: the prepass that writes its motion vectors has its pipelines made ahead of time. A large ground shader waited up to 117 ms.
- The first frame of a `GPUParticlesCollisionHeightField3D` no longer stalls on the pipelines that draw the scene into it, in Forward+ and Mobile.
