### Fixed
- Windows: two callables made with `callable_mp()` to the same method of an engine class with several base classes compare equal, so `is_connected()` finds such a connection and connecting it again no longer prints "already connected" errors (rivers that flow into another river did on every rebuild).
