### Changed
- Path tracing: the lists that gather MultiMesh and particle surfaces for the TLAS keep their memory between frames, so scenes with tens of thousands of surfaces spend less render thread time growing them (20,000 MultiMeshes: about half).
