### Fixed
- GPU-culled MultiMesh shadows: a shadow pass that outgrew the instance buffer no longer fills the earlier cascades' draws again under its own view (crashed single-pass cascades, mis-culled the others on that frame); a multi-view MultiMesh job keeps its draw commands for every cascade.
- Instance uniforms on GPU-culled MultiMesh draws (tree parts) read the right instance while a record fades.
