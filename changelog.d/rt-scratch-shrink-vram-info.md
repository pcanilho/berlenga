### Added
- The shared acceleration structure build scratch buffer shrinks back to twice its recent peak (at least 32 MB) a minute after a build spike, instead of keeping its largest size for the session (from NVIDIA's path tracer branch).
- The 3D view's frame info shows video memory: total, textures (streamed in brackets), buffers and acceleration structures.
- Streamline logs which features (DLSS, frame generation, Ray Reconstruction, Reflex) it supports and why not, and warns once when Ray Reconstruction is asked for but cannot run.
