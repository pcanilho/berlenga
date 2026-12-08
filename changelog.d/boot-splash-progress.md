### Added
- Boot splash: keeps drawing while the main scene loads on a thread, with a progress line and phase label through pipeline and path tracing warm-up, a live light sweep over the default mark, and `SceneTree.release_boot_splash()` / `set_boot_splash_progress()` for a game's own loading screen (application/boot_splash/show_progress, on) (#456).
