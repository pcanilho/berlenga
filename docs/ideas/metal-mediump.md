# `mediump` on Metal

A shader's `mediump` lets a phone calculate in 16 bits. Vulkan drivers of Adreno and Mali GPUs do so. On Metal nothing did:
SPIRV-Cross writes `half` only for explicit 16-bit types and ignores SPIR-V's RelaxedPrecision mark, so everything that a material, GSR 1
or GSR 2 marks ran in 32 bits. The scene shader's own lighting uses explicit types (`half_inc.glsl`) and was right already.

## Why it matters

- The Apple10 GPUs (A19, A19 Pro, M5) do 16-bit maths twice as fast as the generation before
  ([Apple tech talk 111431](https://developer.apple.com/videos/play/tech-talks/111431), said of the M5; it puts the A19 in the same family).
- On all of them 16-bit values take half the registers. The same talk names register pressure as a reason why a GPU runs fewer threads at once.

## Technique

SPIRV-Tools' `--convert-relaxed-to-half`, which LunarG wrote for this case, iOS through MoltenVK
([Automatic RelaxedPrecision Decoration and Conversion in Spirv-Opt](https://www.lunarg.com/news-insights/white-papers/automatic-relaxedprecision-decoration-and-conversion-in-spirv-opt/)).
SPIRV-Tools isn't in the engine, so `drivers/metal/spirv_relaxed_to_half.h` does the part that is needed: marked operations take and give 16-bit
values, variables and interfaces keep their types, and Metal's compiler removes the conversions there and back. It runs before
SPIRV-Cross, in the shader baker and on the device.

Two things stay in 32 bits, unlike in SPIRV-Tools: operations marked as exact (`precise`), and those with a constant beyond what 16 bits hold
(over 65504, or under 0.00006 but not 0), since they would turn into infinity or 0.

## Counted

Arithmetic operations of the fragment shaders, main on 29 December 2026:

| | all | in 16 bits, before | now | `spirv-opt` |
| --- | --- | --- | --- | --- |
| GSR 1 | 114 | 0 | 95 | 95 |
| GSR 2, upscale | 197 | 0 | 118 | 118 |

`spirv-val` accepts all of them.

## What it reaches

- GSR 1 and GSR 2.
- Materials: whatever marks itself `mediump`. In the engine only the foam of the sea and rivers does (`modules/water/water_foam_shared.h`), and
  the sea on Mobile reads most of its foam from a table instead. In the harbour demo's pack (1.2) the sea's fragment shader names a
  32-bit float type about 4,500 times and a 16-bit one 600 times, nearly all of those in the engine's lighting. So this alone does little
  for the sea: its material has to mark what is safe.
- SSAO's visibility bitmask (`ssao.glsl`).

## The risk

Whatever is marked now really runs in 16 bits on Apple's GPUs, as it already does on Android phones: over 65504 is infinity, and steps
under a thousandth of the value are lost. GSR 2's dither was black on Android for that reason (`mobile-temporal-upscaling.md`, which also
says how to test a shader for it in software).

`BERLENGA_MEDIUMP_16=1` runs the same conversion on Vulkan in debug builds, so a computer's GPU or lavapipe shows the mistake. Compare a picture
with it against one without. It reaches what the shader itself marks; the engine's lighting on lavapipe stays in 32 bits, as Mesa's
compiler gets that variant wrong (`lavapipe_fp16_miscompile` in the Vulkan driver).

## Open

- No iPhone has run it. GSR 2's upscale took 1.80 ms and GSR 1 0.6 ms on an iPhone 17 Pro Max in 32 bits; the harbour's upscaler check shows the change.
- Mark what is safe in the sea's material.
