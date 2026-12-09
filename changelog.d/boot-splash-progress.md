### Added
- Boot splash: keeps drawing while the main scene loads on a thread, with a two-part progress line (loading, then shader and pipeline compiles with a percentage), a live light sweep over the default mark, and `SceneTree.release_boot_splash()` / `set_boot_splash_progress()` for a game's own loading screen; drawn in its own viewport so screenshots and stills never hold it (application/boot_splash/show_progress, on) (#456).
- `RenderingServer` rendering info `RENDERING_INFO_PIPELINE_COMPILES_IN_FLIGHT` and `RENDERING_INFO_PIPELINE_COMPILES_FINISHED` for warm-up progress (#456).
