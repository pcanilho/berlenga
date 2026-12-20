### Fixed
- Plant sets loaded from the world cache share the trees' bark and moss textures and the ray-plane shader with every other set in the process, as freshly grown sets do, instead of holding a copy each; sets grown on several workers at once share them too.
