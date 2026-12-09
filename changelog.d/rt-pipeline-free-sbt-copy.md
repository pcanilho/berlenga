### Fixed
- A path tracing variant freed before its first trace (dropped after a worker build, or still building at exit) no longer releases its shader binding table while the transfer copy into it is pending; this crashed the device at exit.
