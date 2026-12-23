### Fixed
- `PREMUL_ALPHA_FACTOR`: a shader that wrote it didn't compile on the Compatibility renderer, and the path tracer ignored it, adding the full colour over the clear part of premultiplied cards.
- Path tracing: texels that a premultiplied shader discards no longer add white.
- Path tracing with inline shadow rays: a texel a custom shader discards no longer cancels the shadow of another surface with the same shader behind it.
