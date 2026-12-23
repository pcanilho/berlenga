### Fixed

- Path tracing: switching to another scene or cutting the camera no longer traces the first frames in dispatches sized for the old view, which could run past the system's 2 s GPU limit and lose the device.
