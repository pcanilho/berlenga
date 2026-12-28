### Fixed
- Android: a project now draws at the screen's fastest rate (90, 120 or more), or at the one that fits Engine.max_fps. Nothing asked the screen for it before, so phones stayed at the rate they start games with, 60 on Android 15 and later. Compatibility asks for it too.
- Android: display/window/frame_pacing/android/swappy_mode did the reverse of what it says: the default never moved to a lower steady rate when the project couldn't hold the screen's, and pipeline_forced_on did. A maximum frame rate is also kept when the app returns from the background.
- Android: with V-Sync off, Swappy no longer holds frames back.
- The Android export templates now hold Swappy, the library that spaces frames evenly; they were built without it.
