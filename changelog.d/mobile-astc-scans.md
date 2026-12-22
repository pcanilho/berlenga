### Added

- Scanned textures loaded at run time: devices that cannot sample BC (phones) compress them to ASTC 4x4 and their normal maps to EAC RG11, at the same size as BC7 and BC5, kept in the world cache. The Android and iOS templates build with the encoders (`astcenc_export_templates`, `etcpak_export_templates`).
