### Changed

- The motion vector pass draws an unchanged MultiMesh with a pipeline that holds one vertex call, not a per-vertex test and a second call behind it (`rendering/gpu_driven/motion_specialization`, on by default).
