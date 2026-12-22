### Added
- `Haptics` singleton and `HapticPattern` resource: presets, crisp transients, continuous events and patterns with intensity and sharpness on iOS (Core Haptics) and Android (compositions, API 36 envelopes, waveforms), `.ahap` import, capability queries, an enable switch, master strength, rate limit and low power scaling (#590).
- `AudioSession` singleton: runtime audio category, interruption and route change signals, output route, other-audio hint, Android audio focus, and iOS media services reset handling (#591).

### Fixed
- iOS haptics logged an error on every successful vibration and never restarted the haptic engine after a reset or stop (#590).
