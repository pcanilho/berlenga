# Exposure for dark scenes under path tracing

Research note, 8 Nov 2026. How games keep night and storm scenes dark but
readable under automatic exposure, and what fits this fork.

## What the fork does today

Checked on the cloud renderer with a grey plane:
- A directional or omni light gives the same pixel value under the path tracer
  as under raster. Direct light is calibrated the same in both.
- Godot's auto exposure (CameraAttributes) works under the path tracer exactly
  as under raster.

So a path traced scene that looks darker than raster is not a scaling bug. The
raster image is lifted by ambient light and probes that the path tracer
replaces with real bounces, and by light that never reaches places in a traced
scene.

Godot's auto exposure meters the arithmetic mean of each pixel's brightest
channel (`luminance_reduce.glsl`), then scales the image so that mean lands on
a fixed key (`auto_exposure_scale`). Two consequences matter for dark scenes:
- An arithmetic mean is pulled up by a few very bright pixels: lamps, signs and
  specular highlights the camera sees directly. A night street with visible
  lamps is then exposed for the lamps and the street goes black.
- A fixed key drives every scene toward the same mid-grey. A night scene that
  is metered on its dark pixels comes out looking like dusk.

Path tracing makes both stronger: emissive surfaces and lamps are now visible
at full brightness, and bounce light lifts some dark areas while true shadow
stays black.

## Published methods

### Log average and histogram metering
- Reinhard et al., *Photographic Tone Reproduction for Digital Images*,
  SIGGRAPH 2002: meter the log-average luminance and map it to a key value
  (0.18 for a normal scene). The log average is far less sensitive to a few
  bright pixels than the arithmetic mean.
- Unreal Engine, *Auto Exposure Histogram*: a luminance histogram in EV, and
  the exposure is set from the mean of the bins between a low and a high
  percentile (defaults 80% and 98.3%). Lamps above the high percentile and
  black sky below the low one are ignored.
- Lagarde and de Rousiers, *Moving Frostbite to Physically Based Rendering*,
  SIGGRAPH 2014: exposure in EV100 with a physical camera, auto exposure from a
  histogram, and an exposure compensation the artists set.

### Keeping dark scenes dark
- Krawczyk, Myszkowski and Seidel, *Lightness Perception in Tone Reproduction
  for High Dynamic Range Images*, Eurographics 2005: the key value follows the
  scene's average luminance, key = 1.03 - 2 / (2 + log10(L + 1)). Dark scenes
  get a low key and stay dark, bright scenes a higher one.
- Unreal Engine, *Exposure Compensation Curve*: an artist curve from the
  metered scene EV to an exposure compensation, so a night (low EV) can be
  pushed one to two stops darker than mid-grey on purpose.

### Local exposure
- Mertens, Kautz and Van Reeth, *Exposure Fusion*, Pacific Graphics 2007, and
  Wronski, *Exposure Fusion: Local Tonemapping for Real-time Rendering*, 2022:
  blend a few exposures of the same frame by local weights. Lit windows keep
  detail while the street around them stays readable.
- Unreal Engine 5.1 *Local Exposure*: a bilateral grid of local luminance that
  compresses highlight and shadow contrast around the global exposure.

## What to take

| Item | Take |
|---|---|
| Metering | Histogram in EV (64 bins) with low and high percentiles, as Unreal. Replaces the arithmetic mean, so visible lamps no longer black out a night street. |
| Key | Krawczyk's luminance-dependent key, or a compensation curve over metered EV. Keeps night darker than day without per-scene numbers. |
| Settings | Project or CameraAttributes options: metering mode (average as now, or histogram), percentiles, dark-scene compensation. The default is Godot's current behaviour. |
| Local exposure | Later, after the above: exposure fusion as a post pass, for lit windows and signs at night. |

Order: histogram metering first (largest change for night scenes with visible
lamps), then the key curve, then local exposure.

## Daylight below full sun (2 Dec 2026; scene: low-sun frames several stops under)

- **Fault.** The eye's multiplier was 1 from 10 klux up, so a 7 degree sun (8.1 klux on the ground) took x1.23 where an
  incident meter wants x12.3 against full sun: low-sun and overcast frames came out three to four stops under noon's.
- **Reference.** The scene's own exposure (multiplier 1) is a meter's at full sun: 100 klux, EV100 15.3 by an incident
  meter (ISO 2720, C = 250, EV100 = log2(E / 2.5)).
- **Metered** (`SkyClock.metered`, for stills): 1e5 / E, every light shown as full sun, as a camera's meter does.
- **Eye** (default): Ward's contrast-based scale factor (Ward 1994, "A contrast-based scalefactor for luminance
  display", Graphics Gems IV), built on Blackwell's contrast thresholds against adaptation luminance (CIE 19/2.1, 1981):
  (1.219 + La^0.4)^2.5 against the same at full sun, La the luminance of the meter's 18 % grey under E (0.18 E / pi).
  It tracks the meter through daylight (30 klux x3.2 vs 3.3; 10 klux x8.7 vs 10; 8.1 klux x10.6 vs 12.3) and gives way
  below, as the eye does (1 klux x64 vs 100; 15 lux x920 vs 6700), so dusk reads darker than day.
- **Night** keeps the existing floor, 1e4 / E (a white surface under moonlight or starlight shows as under 10 klux),
  which lies above Ward's curve from about 3 lux down: no change below. Not from data: Ward's model shows moonlit
  ground near black on a display, as it is to the eye; the floor is the fork's earlier choice, kept.
- Above 100 klux the multiplier stays 1, as before, so noon frames do not change.
