# Path tracer raygen: one call site for the media light sample (8 Dec 2026)

Measured on the RADV null device with the engine's flags (`RT_FLAGS=0x40006`: Ray Reconstruction, fog, sky NEE), the
meadow's raygen on the ReSTIR head cf8e301f: 316 k instructions, 17.3 k spilled VGPRs, 63 KB scratch, 928 B stack.
Bisecting its trace sites showed `rt_volume_direct()` (the lights' sample for a point in gas, haze or water, with its
shadow rays through the media) inlined at its three call sites (gas collision, haze next event, water collision): each
copy carries the light loop, the grid selection, the bent water path and up to four shadow traces.

Only one medium lights a point on a segment: a gas collision ends the segment, and haze and water exclude each other
(`in_medium`). So each medium states its point (`vd_kind`, `vd_x`, `vd_g`) and one call lights it; then each medium
goes on as before with the result. The random numbers are drawn in the same order as with a call at each site.

`rendering/pathtracing/raygen_single_volume_light` (restart, on; off compiles the old code):

| raygen (meadow, RADV navi31) | instructions | spilled VGPRs | scratch (B) | stack (B) |
| --- | --- | --- | --- | --- |
| flags 0x40006, off | 316 k | 17.3 k | 63 488 | 928 |
| flags 0x40006, on | 269 k | 13.2 k | 57 856 | 928 |
| + indirect and light reuse (0x40606), off | 1 168 k | 70.3 k | 89 088 | 4128 |
| + indirect and light reuse (0x40606), on | 1 095 k | 64.2 k | 83 456 | 4128 |

The stack is set elsewhere (928 B: a raygen shadow trace outside the media code).

Lavapipe, on vs off: showcase room (`--spp=2 --frames=3`, radiance cache off) byte-identical; meadow
(`--terrain-material`, GRASS_DIAG=nofog,nograss) 101.8 dB; glass (water) 67.7 dB, same-mode 79.9 dB, means equal to
0.001. Gas needs PhysX Flow, which the cloud build lacks: checked on the 4090 only.
