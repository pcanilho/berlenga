### Fixed
- `PREMUL_ALPHA_FACTOR`: a shader that wrote it didn't compile on the Compatibility renderer, and the path tracer ignored it, adding the full colour over the clear part of premultiplied cards.
- Path tracing: texels that a premultiplied shader discards no longer add white.
