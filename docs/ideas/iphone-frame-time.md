# Why an iPhone shows fewer frames than its GPU times allow

From the harbour demo's benchmark on an iPhone 17 Pro Max (A19 Pro, engine 841fbf9286, 540 lines, 29 December 2026). Read, modelled and
tested on Linux; the phone has not run the fix yet.

## 1. The pacing can hold a rate that is too low (fixed here)

`SteadyFrameRate` shows 120, 80, 60, 48, 40 or 30 frames a second, never in between. Six of the ten stops measure 7.1 to 8.9 ms on the
GPU and run at 63 to 85 fps, and most seconds of the lap show exactly 80 or 60.

It went back up only when the *measured* work fitted the faster rate. But the system lowers the GPU's clock while a held rate leaves it
idle, and the same work then measures longer:

- The bench scene, unchanged, took 1.20, 2.60 and 1.99 ms in three runs on this phone.
- On an A19, one demo went from 11 to about 30 ms with a trace that shows the GPU going from its maximum to its minimum performance state
  ([Apple forums, 853871](https://developer.apple.com/forums/thread/853871)). Apple names the performance state as a reason why the same
  workload runs at another speed ([Optimizing GPU performance](https://developer.apple.com/documentation/xcode/optimizing-gpu-performance)).

In a model of a GPU kept 70 to 90% busy by its clock, work of 6.0 ms at full clock, right after a heavy scene:

| | rate, 80 s later | GPU time it measures |
| --- | --- | --- |
| before | 80 | 8.7 to 11.3 ms |
| now | 120 | 6.0 to 7.5 ms |

Now, where only the GPU's time speaks against the next faster rate, that rate is tried and given up after half a second if a quarter of
its frames are late. Where it never fits, that is under a second of uneven frames after 2, 4, 8, 16 and then every 30 seconds. iOS has no public call for the
GPU's clock, so trying is the only way to know.

The harbour's `pace_check.gd` (test builds) times three stops that ran at 80 to 93 fps: as shipped, with frames shown at once, held at 60
with `Engine.max_fps`, and at once again. Clearly more GPU ms at 60 than at once confirm the lowered clock; the same or fewer speak
against it. "As shipped" can't tell, since the cure is in it. Overlap with the frame before (below) only lengthens the times at once, so
a small difference may hide.

## 2. What the GPU times can't tell

"GPU ms" runs from a frame's first pass to its last. It includes waiting beside the frame before and is longer at a lower clock. So it
is an upper bound, and passes compare only within one lap at one rate. MetalFX temporal's pass took 3.26 ms in the harbour and 4.84 in the far lighter bench
scene at the same output size, which a lower clock would explain; it isn't proven.

## 3. MetalFX may be timed before its final version is ready (open)

`requiresSynchronousInitialization` is false by default: the scaler then runs a slower version while the faster one compiles in the
background, and Apple's engineers advise setting it before measuring (same forum thread). The engine leaves it false, and the harbour measures each
upscaler from about a second after it is chosen.

## 4. `mediump` does nothing on Metal (open, size unknown)

SPIRV-Cross writes `half` only for explicit 16-bit types and ignores RelaxedPrecision in its Metal output. The scene shader uses explicit
types, so it is fine. What a material's own code marks `mediump`, the sea's foam for one, runs in 32 bits on Apple GPUs and in 16 on
Adreno and Mali. Apple recommends 16 bits wherever possible ([tech talk 111375](https://developer.apple.com/videos/play/tech-talks/111375/)).
A cure would be SPIRV-Tools' `--convert-relaxed-to-half` before SPIRV-Cross. Count the sea's operations it reaches before building it.

## Looked at and found right

Fast math is on, attachments that are cleared aren't loaded, compute encoders are concurrent, the screen's layer is framebuffer-only with three images.
