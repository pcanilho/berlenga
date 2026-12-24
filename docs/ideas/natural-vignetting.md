# Natural lens vignetting (1 Dec 2026)

Asked for by the vegetation grade step: the reference clip's corners sit at about 0.4 of the centre, and the
renderer had no lens falloff.

## What a real lens does

- **Natural vignetting, the cos^4 law.** An image point at field angle theta gets cos^4(theta) of the centre's
  irradiance: cos^2 from the inverse square of the longer path, one cos from the aperture seen obliquely, one from
  the light's tilt onto the sensor (Kingslake, Lens Design Fundamentals, 1978; Smith, Modern Optical Engineering,
  4th ed., 2.7). Pure geometry, so it follows from the field of view alone.
- **Real lenses deviate.** Aggarwal, Hua and Ahuja (2001, "On Cosine-fourth and Vignetting Effects in Real Lenses",
  ICCV) measured falloff steeper than cos^4 at wide apertures, from mechanical vignetting (the barrel clipping the
  oblique beam). It was absent above f/4 in their lenses, and pupil aberration moves the curve too, so "the
  fall-off curves do not coincide with the cosine-fourth curves for any of the aperture settings".
- **Measured full-frame 35 mm lens** (Lenstip, Sony FE 35 mm f/1.4 GM): corners -3.08 EV at f/1.4, -2.00 at f/2,
  -1.63 at f/2.8, -1.34 at f/4, no further change stopped down. cos^4 for 35 mm on the 36 x 24 frame gives 0.52
  (-0.94 EV) at the corner; the measured floor (-1.34 EV, 0.40, the reference clip's value) adds the sensor's own
  angular response and the camera's processing.

## Other engines

- Unreal's tonemapper vignette is an artist intensity, shaped after cos^4 (TonemapCommon.ush, ComputeVignetteMask),
  not driven by the lens.
- Unity's and Filament's vignettes are artistic masks (intensity, roundness, feather).
- Frostbite's physical camera (Lagarde and de Rousiers 2014) covers exposure only.

## What we built

`CameraAttributes.natural_vignetting`: cos^4 of the field angle from the camera's own projection, in the tonemap
pass before tone mapping (tonemap.glsl natural_vignetting()), so the raster and the path tracer get the same falloff.
It is on by default for CameraAttributesPhysical (a real lens), off for Practical. Orthographic and multiview views are
skipped. Forward+, and Mobile since 24 Dec 2026 (compiled in only when it is on; with dynamic resolution the axis is the
drawn part's middle). Not in Compatibility.

Not built, no general measurement: aperture-dependent mechanical vignetting (it needs per-lens data like Lenstip's
table) and the sensor's angular response. Checked by `docs/bench/sky --vignette-test`.
