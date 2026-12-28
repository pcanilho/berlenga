### Changed
- macOS: Berlenga.app has its own app id, `dev.berlenga.editor`, so macOS no longer takes it for Godot. Settings and projects are untouched. macOS may ask again which app opens project files.
- Linux: windows report themselves as Berlenga (X11 class `Berlenga`, Wayland app id `dev.berlenga.Editor`). A launcher or window rule you made for `Godot` needs the new name.
