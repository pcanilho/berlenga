### Fixed
- A looped `AudioStreamWAV` whose loop ends at its last sample no longer reads one sample past its data, which could
  stop an app on Android (a waterfall's sound did). The loop now ends before `loop_end` in every loop mode, points
  outside the data are held inside it, and an empty loop plays the sound once.
