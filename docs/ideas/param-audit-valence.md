# Valence and path tracer: physical values against measured data (30 Nov 2026)

Standing rule: every physical value comes from measured data (papers, tables, references), never a hand-tuned guess.
This audits the values the Valence/PT side owns: rain, ripples, wet surfaces, rain on glass, the aerosol haze and the
light units. "Checked" marks those `docs/bench/rain --test` asserts ("measured" group).

## Sourced and matching

| Value | Where | Source | Status |
| --- | --- | --- | --- |
| Drop sizes N0 8000 /m3/mm, slope 4.1 R^-0.21 | raytracing_rain_inc.glsl, RainFall3D | Marshall and Palmer 1948 | checked |
| Terminal speed 9.65 - 10.3 exp(-0.6 D) | same | Atlas, Srivastava and Sekhon 1973 fit; within 1.4% of Gunn and Kinzer 1949 | checked |
| Rain and snow share, logistic -10.04 + 1.41 T + 0.09 RH | rain_liquid_share(), WeatherMap3D::rain_fraction() | Jennings et al. 2018 | checked |
| Warm nose: rain below 46 + 0.66 PA J/kg, pellets above 66 + 0.66 PA | rain_liquid_share_nose() | Bourgouin 2000 | sourced |
| Wind-driven rain (2/9) U R^(8/9) | rain_surface_catch() | ISO 15927-3, Lacy 1965 | sourced |
| Ring front speed 0.23 m/s, wavelength 1.7 cm | rain_ring_slope() | capillary-gravity minimum, (4 g sigma / rho)^(1/4) = 0.231 m/s, 2 pi sqrt(sigma / rho g) = 1.71 cm | theory, but see gap 1 |
| Footstep wave 4 cm at 0.26 m/s in 1 cm of water | water_impact_ripple() | Lamb 1932 dispersion with depth (gives 0.26) | sourced |
| Leaf drop contact angle 90 to 150 degrees | rain_surface_beads() | Wang et al. 2014 survey | sourced |
| Glass contact angle 40 to 60 degrees, runner at 2 to 3 mm | rain_glass() | Furmidge 1962 (Bond number about 0.6) | sourced |
| Bead spacing 9 thread radii | rain_glass() | Rayleigh-Plateau fastest-growing mode, 9.02 R | sourced |
| Water index 1.333 | raygen water, glass drops | IAPWS, 20 C, 589 nm | glass drops were 1.33: fixed |
| Haze extinction 3.912 / V | WeatherMap3D::aerosol_extinction() | Koschmieder 1924 (2% contrast) | checked |
| Humidity growth (1 - RH)^-0.35 | same | Hanel 1976, Kasten 1969 (continental) | sourced |
| Haze albedo 0.9, phase g 0.6 | weather_haze.cpp, raygen haze | d'Almeida et al. 1991 continental aerosol | sourced |
| Sky illuminance by sun altitude | SkyClock::_sky_illuminance() | Bond and Henderson 1963, Seidelmann 1992 | sourced |
| Star and moon light E = 10^(-0.4 (m + 14.18)) lux | SkyClock | standard magnitude to lux | sourced |

## Gaps

1. **Raindrop rings: wavelength, height, life (mismatch with measurement).** Craeye, Sobieski, Bliven and Guissard
   (1999, IEEE J. Oceanic Eng. 24(3)) measured rings from 2.2 and 2.8 mm drops near terminal speed. The characteristic
   wavenumber was 0.2 /mm (wavelength about 3 cm) for both sizes. About 0.8 s after impact the ring's peak was 11 to
   13 cm out (about 0.15 m/s, the group speed, not the 0.23 m/s phase-speed minimum), the ring was about 6 cm wide,
   and its height was about 0.1 mm (2.8 mm drop) or 0.05 mm (2.2 mm drop). That is a slope of about 0.02.
   Ours: wavelengths 1.2, 1.6 and 2.2 cm by size class, lives 0.45, 0.7 and 1.0 s with a (1 - t / life)^2 fade, peak
   slopes 0.10 to 0.28, front at 0.23 m/s. At 0.8 s the large class has a slope of about 0.003 with its front at 0.19 m:
   rings too fine, too fast and gone too soon. A fix moves the classes to measured wavelength and speed, sets their
   height from Craeye's amplitudes (height scaling with drop momentum, ratio 2.56 between the two sizes), and replaces
   the fade with viscous damping of the 3 cm wave (Lamb: decay rate 2 nu k^2, about 0.09 /s: under the measured
   1 s window, the 1/sqrt(r) spread dominates). **Changes the look of every rained-on water surface: report first.**
2. **Wet darkening is Lagarde's game model.** Albedo x mix(1, 0.2, porosity) (Lagarde 2013) is the same ratio for a
   bright and a dark material. Lekner and Dorf (1988) measured and derived darkening from the water film's internal
   reflection, A_wet = (1 - r_e)(1 - r_i) A / (1 - r_i A) with r_i about 0.6 for water: a 0.6 albedo goes to 0.35 and a
   0.2 albedo to 0.085, so dark materials darken more in proportion. **Changes the look of every wet surface: report first.**
3. **No source yet** (artistic or derived values): ring cell sizes and the 0.6 to 1.4 size spread; footstep wave height
   (0.3) and its 1.6 s life; wall water running "through" from 4 mm/h; puddles holding from 20 to 8 degrees of slope;
   leaf bead cover (0.6 x wetness) and contact radius 0.6 to 1.3 mm; glass runner speed 0.06 to 0.16 m/s, periods and
   drop occupancy and renewal times; drop drag on a face 0.011 U^2 (derived from Cd about 1 and a 0.6 wind factor, the
   factor assumed); haze scale height 1200 m (a typical boundary layer, not tied to the weather's mixing height);
   material porosity defaults (0.5, sand 0.6, bark 0.3). Each needs a measured value or a derivation from one.
