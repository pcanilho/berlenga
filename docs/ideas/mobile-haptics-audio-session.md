# Mobile haptics and audio session

Issues #590 (haptics) and #591 (audio session). Today the engine has one haptics call,
`Input.vibrate_handheld(duration_ms, amplitude)`, which plays one continuous buzz, and on mobile it has a startup-only
iOS audio category with interruptions mapped to focus out and in. Android takes no audio focus at all.

## What the platforms ship now (newest first)

- **iOS 27 audio session lifecycle** (Apple, "Handling audio interruptions", current docs): `AVAudioSession` posts
  `didBecomeActiveNotification`, `didBecomeInactiveNotification` (a `DeactivationContext` whose `source` is app or
  system) and `resumptionRecommendationNotification` (a `ResumptionContext` with `shouldResume` or
  `shouldNotResume`). They replace `interruptionNotification`, which is deprecated after iOS 26, because the old
  begin/end pair can get stuck when the end event never arrives. Code deploying to iOS 26 and earlier keeps the old
  notification.
- **iOS 27 UIKit**: `UIImpactFeedbackGenerator init(style:)` is deprecated at 27.0; the replacement since iOS 17.5 is
  `initWithStyle:view:` (and `initWithView:` for the selection and notification generators), which ties the feedback
  to a view.
- **Core Haptics** (iOS 13+): `CHHapticEngine` with `stoppedHandler` and `resetHandler` (the app must restart the
  engine after a server reset or an idle stop), `playsHapticsOnly` (the engine does not depend on the audio
  session), `capabilitiesForHardware().supportsHaptics`, transient and continuous events with intensity and
  sharpness, attack/decay/release, `CHHapticParameterCurve` for intensity and sharpness control over time, advanced
  players for stop and live `CHHapticDynamicParameter` changes, and AHAP (JSON) files.
- **Android 16 (API 36) envelope effects**: `VibrationEffect.BasicEnvelopeBuilder` (control points of intensity,
  sharpness and duration) and `WaveformEnvelopeBuilder` (amplitude and frequency); check
  `Vibrator.areEnvelopeEffectsSupported()` and respect `VibratorEnvelopeEffectInfo` limits. Android's haptics API
  page says to prefer the basic builder for compatibility. The newer `VibrationEffect.Builder` with presets and
  automatic fallback (Android 16 QPR, 26Q4) needs compileSdk 37; the fork builds against 36, so it waits for the SDK
  bump.
- **Android 11-12 compositions** (`startComposition`, primitives `CLICK`, `TICK`, `THUD`, `SPIN`, `QUICK_RISE`,
  `SLOW_RISE`, `QUICK_FALL`, `LOW_TICK`): no automatic fallback, a composition with one unsupported primitive plays
  nothing, so check `areAllPrimitivesSupported()` first (reliable from API 31).
- **Android waveforms and one-shots**: last resort; without `hasAmplitudeControl()` every non-zero amplitude plays at
  full strength. Android's guidance is that long buzzes feel muddy and should not be used for UI feedback.
- **Android vibration usage** (`VibrationAttributes`, API 33): `USAGE_TOUCH` for UI feedback and `USAGE_MEDIA` for
  game and media vibrations, so the user's per-category intensity settings apply. `View.performHapticFeedback` with
  `HapticFeedbackConstants` (`CONFIRM`, `REJECT`, `SEGMENT_TICK`...) follows the touch-feedback switch and needs no
  permission.
- **Android audio focus** ("Manage audio focus", current docs): `AudioFocusRequest` from API 26 with
  `USAGE_GAME`; API 31+ fades out the previous `USAGE_MEDIA`/`USAGE_GAME` holder when another app takes
  `AUDIOFOCUS_GAIN`, and mutes media during calls; apps targeting API 35+ can request focus only while on top or
  running a foreground service. `ACTION_AUDIO_BECOMING_NOISY` signals headphones being pulled.
- **Web**: `navigator.vibrate(pattern)`, on/off timings only.

Engines: Unity and Unreal ship no cross-platform rich-haptics API for phones (Unity's `Handheld.Vibrate()` is one
fixed buzz, Unreal has `PlayHapticEffect` for controllers); mobile projects buy plugins (Nice Vibrations, Mobile
Haptics Pro) that do the same split: native generators and Core Haptics on iOS, composition then waveform on
Android.

## Design: haptics (#590)

- **`Haptics` singleton** in `core/input/haptics.{h,cpp}` holds the portable logic and calls small `OS` hooks
  (`get_haptics_capabilities`, `haptics_prepare`, `haptics_play_preset`, `haptics_play_pattern`,
  `haptics_set_parameters`, `haptics_stop`, `haptics_stop_all`, `is_low_power_mode`). Every hook defaults to a no-op,
  so desktop, editor and headless report `is_supported() == false` and stay silent.
- **Capabilities**: a bitmask (`VIBRATE`, `AMPLITUDE`, `SHARPNESS`, `TRANSIENTS`, `ENVELOPES`, `PRESETS`,
  `LIVE_PARAMETERS`) plus `supports_primitive()` on Android, and `get_tier()`: none, buzz only, amplitude, full.
- **Presets** (`SELECTION`, `LIGHT`, `MEDIUM`, `HEAVY`, `SOFT`, `RIGID`, `SUCCESS`, `WARNING`, `ERROR`): iOS feedback
  generators (view-based init on 17.5+), Android `performHapticFeedback` for selection, success and error, and
  predefined effects (`EFFECT_TICK`, `EFFECT_CLICK`, `EFFECT_HEAVY_CLICK`, `EFFECT_DOUBLE_CLICK`) with
  `USAGE_TOUCH` for the rest. Web plays short pulses.
- **`HapticPattern` resource**: events `{time, type (transient or continuous), duration, intensity, sharpness,
  attack, decay, release, sustained}` and two control curves (intensity scale and sharpness offset, AHAP's
  `HapticIntensityControl` and `HapticSharpnessControl`), a `usage` (gameplay or UI), AHAP import and export, and a
  `.ahap` loader so `load("res://x.ahap")` returns a pattern.
- **Single events**: `play_transient(intensity, sharpness)`, `play_continuous(duration, intensity, sharpness)`, built
  as one-event patterns.
- **Playback**: `play_pattern()` returns an id; `stop(id)`, `stop_all()`, `set_pattern_parameters(id, intensity,
  sharpness)` (Core Haptics dynamic parameters; elsewhere ignored and reported by capabilities).
- **iOS**: one engine with `playsHapticsOnly`, auto shutdown, stopped and reset handlers that drop players and
  restart lazily; patterns become `CHHapticPattern` with parameter curves on an advanced player. The two bugs in the
  issue (log on every call, no reset handling) go away with this path.
- **Android translation** is a pure C++ function, unit tested without a device, that picks the richest form the
  device plays: (1) composition when every event is transient and the primitives exist (sharp transients `CLICK`,
  soft heavy ones `THUD`, light ones `TICK`/`LOW_TICK`, intensity as scale, gaps as delays); (2) a basic envelope on
  API 36 when supported (transients as short ramps up and down, continuous events with attack and release, curves
  sampled at the device's minimum control-point time); (3) an amplitude waveform (transients as 12 ms pulses, sharpness
  dropped); (4) on/off timings. Web uses (4). Each step's loss is listed in `docs/CAPABILITIES.md`.
- **The user and the device**: project settings `input_devices/haptics/enabled`, `intensity`,
  `min_interval_ms` (rate limit), `low_power_scale` (scale in Low Power Mode or battery saver); runtime properties
  `Haptics.enabled` and `Haptics.intensity` for an in-app toggle. Everything stops when the app goes to the
  background. `debug_log` prints each call so a pattern can be checked without a phone.
- **Compatibility**: `Input.vibrate_handheld()` keeps its platform calls, now through `Haptics` so the enable flag,
  master intensity and background stop apply. With default settings it behaves as before (off = upstream).

## Design: audio session (#591)

- **`AudioSession` singleton** (`servers/audio/audio_session.{h,cpp}`) with OS hooks, no-op on desktop and web.
- `set_category(category, options)`: `AMBIENT`, `SOLO_AMBIENT`, `PLAYBACK`, `PLAY_AND_RECORD`; options
  `MIX_WITH_OTHERS`, `DUCK_OTHERS`. iOS sets the session category at runtime. Android maps it to focus: ambient asks
  for none (the user's music keeps playing), solo ambient and playback ask for `AUDIOFOCUS_GAIN`, duck-others asks for
  `GAIN_TRANSIENT_MAY_DUCK`, always with `USAGE_GAME` attributes, delayed gain accepted, and a pause-when-ducked flag
  off so the system ducks for us. The startup value still comes from `audio/general/ios/session_category`; Android
  gets `audio/general/android/session_category` (default Ambient: no focus request, as today).
- Signals `interruption_began()`, `interruption_ended(should_resume)`: iOS 27 lifecycle notifications when built
  with the iOS 27 SDK and running on 27, else the legacy notification with its `shouldResume` flag; Android focus
  loss and gain.
- `is_other_audio_playing()` and `secondary_audio_hint_changed(silence)`: iOS `secondaryAudioShouldBeSilencedHint`
  and its notification; Android from focus loss (`LOSS_TRANSIENT_CAN_DUCK` counts) and, while holding no focus,
  `AudioManager.isMusicActive()` (which can include the game's own output; documented).
- `get_output_route()` (speaker, wired headphones, Bluetooth, AirPlay or cast, USB, HDMI, other) and
  `route_changed(reason)` (`NEW_DEVICE`, `OLD_DEVICE_UNAVAILABLE`, `CATEGORY_CHANGE`, `OTHER`): iOS
  `routeChangeNotification` with the current route's port types; Android `AudioDeviceCallback` and
  `ACTION_AUDIO_BECOMING_NOISY`, the active device from `getAudioDevicesForAttributes()` on API 33+.
- **Automatic behaviour** (settings, on by default): `audio/general/mobile/silence_bus_on_other_audio` (default
  `Music`, Apple's guidance to mute the game's own music, not its effects, while the user's music plays; skipped when
  no bus has that name) and `audio/general/mobile/pause_on_headphones_unplugged` (pauses output until the next
  `AudioSession.resume_output()` or app focus). Interruptions keep today's iOS behaviour (output stops, resumes on
  end) and gain it on Android when focus is held.
- Media services reset on iOS: set the category again, reactivate and restart the audio driver.

## Checks

Cloud: unit tests for the pattern resource, AHAP round trip, the Android translation tiers and the no-op paths;
Android and iOS builds through the Precheck and release jobs. Feel and timing need a recent iPhone, a Pixel-class
Android phone with primitives, and an Android phone without amplitude control.
