### Fixed
- Android: the engine's threads have 8 MiB of stack, as on a desktop, instead of Android's 1 MiB. A very long shader could overflow it inside the graphics driver's compiler and end the app.
