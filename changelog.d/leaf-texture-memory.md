### Changed
- Vegetation: the baked leaf and moss textures of plants are block compressed (BC7, BC5 and BC1; ASTC, EAC and ETC2 on phones) and kept once each, a seventh of their video memory.
- Textures compressed at run time (scans, plant bakes) are encoded to BC7 by bc7f, 5 to 60 times faster than before at about the same quality, in exported games for computers too.
- Vegetation: the path tracer's stand-ins for far plants are no longer baked where nothing can path trace (Mobile, Compatibility, cards without ray tracing), which nearly halves the first launch's plant growing there.
