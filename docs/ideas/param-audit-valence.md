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
| Ring wavelength 3.14 cm, front 0.004 + 0.15 t m, width 0.01 + 0.033 t m, height 0.1 mm at 0.8 s for a 2.8 mm drop | rain_ring_slope(), rain_ripples() | Craeye, Sobieski, Bliven and Guissard 1999 (IEEE J. Oceanic Eng. 24(3)); height scales as momentum^1.15 (their 2.2 vs 2.8 mm ratio 2.56); viscous decay 2 nu k^2 (Lamb 1932, Art. 348) | fixed 1 Dec (gap 1) |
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

1. **Raindrop rings: wavelength, height, life. Fixed 1 Dec (Paulo chose measured).** Was: Craeye, Sobieski, Bliven and Guissard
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
2. **Wet darkening. Fixed 2 Dec (Paulo chose measured): wet albedo a (1 - p) / (1 - p a), p 0.475 (Lekner and Dorf eq. 9, n 1.333), checked against Angstrom 1925 sand 0.182 to 0.091 (model 0.105) and black mould 0.141 to 0.084 (0.079). Still unmeasured: the wetted share (1 - metallic) smoothstep(0, 0.5, porosity) and Lagarde's roughness smoothing.** Was: Lagarde's game model. Albedo x mix(1, 0.2, porosity) (Lagarde 2013) is the same ratio for a
   bright and a dark material. Lekner and Dorf (1988) measured and derived darkening from the water film's internal
   reflection, A_wet = (1 - r_e)(1 - r_i) A / (1 - r_i A) with r_i about 0.6 for water: a 0.6 albedo goes to 0.35 and a
   0.2 albedo to 0.085, so dark materials darken more in proportion. **Changes the look of every wet surface: report first.**
3. **The remaining values, sourced where a measurement exists (1 Dec).**

   | Value (ours) | Measured source | Verdict |
   | --- | --- | --- |
   | Haze scale height 1200 m | Bruneton and Neyret 2008 take the aerosol (Mie) scale height as 1.2 km, the standard clear-day profile | matches; a fixed typical value, not the day's mixing height |
   | Puddles held only on faces under about 8 to 20 degrees | Wallingford Procedure (WASSP) depression storage, D = k / sqrt(S), k = 0.071 mm for paved and roof surfaces (InfoWorks ICM; TU Delft Hydrology 8.1, k1 0.07 impervious, 0.28 pervious): 0.5 mm at a 2% fall, 0.19 mm at 8 degrees, 0.12 mm at 20 | fixed (1 Dec, Paulo chose measured): a face holds min(pooled water, 0.071 / sqrt(max(slope, 0.002))) mm, WeatherMap3D::depression_storage() and rain_surface_puddle(), checked by the rain bench |
   | Ring size spread 0.6 to 1.4 | Craeye et al. 1999: ring height scales with drop momentum (height ratio 2.56 for a momentum ratio 2.26) | folds into gap 1 |
   | Ring cell sizes | none needed: they follow from the measured impact flux and ring life (cell = front + packet at end of life) | derived |
   | Wind at a face 0.6 of the 10 m wind (drop drag 0.011 U^2) | ISO 15927-3 terrain roughness factor 0.76 (town) to 0.90 (open flat) at 2 m, before the wall's own obstruction | partly: the 0.6 includes an assumed slowing at the wall; no measured wall factor found |
   | Material porosity 0.5, sand 0.6, bark 0.3 | Soil porosity 0.43 (sand) to 0.50 (silt loam), Saxton and Rawls 2006 (Minnesota Stormwater Manual table) | not comparable: our "porosity" is Lagarde's darkening control, not pore volume. Settled with gap 2 (Lekner-Dorf darkens by the water's optics, no porosity knob) |
   | Glass runner speed 0.06 to 0.16 m/s | Li et al. 2023 (Nat. Commun. 14:4571): water drops on glass-like surfaces slide at up to about 0.7 m/s; friction F = F0 + beta w eta U, water on ITO glass beta 82, F0/w 34 mN/m | inside the measured range; the per-drop speed could come from that friction law (drop weight along the pane against F0 + beta w eta U) |
   | Wall water running through from 4 mm/h | none found: Blocken and Carmeliet's 2004 review has no runoff-onset intensity (porous facades run only after their absorption saturates) | open |
   | Footstep wave height 0.3 and 1.6 s life | none found | open |
   | Leaf bead cover 0.6 x wetness, contact radius 0.6 to 1.3 mm | leaf water-shedding reviews (e.g. PMC8866647, not readable from the cloud) | open |
   | Glass drop occupancy and renewal times | none found | open |

## Rime shedding (weather_rain.cpp, 1 Dec)

Ours: rime falls away at an exponential rate of 0.7 /h per degree above 0 C (capped at 3 C), plus 0.5 /h times the
clear-sky sun's sine, plus 0.2 /h per mm/h of rain above freezing. None of the three is sourced. ISO 12494 and Makkonen
(2000) model accretion only. Shedding studies (Druez et al. 1995; Kollar and Farzaneh) model how a sleeve breaks off a
cable, not a rate.

What measured physics gives instead, by energy balance on a 1 cm twig with a rime density of 300 kg/m3 (latent heat
334 kJ/kg):
- **Air above 0 C:** Hilpert's cylinder correlation (Re about 3800 at 5 m/s) gives Nu about 28 and h about 70 W/m2K. That melts
  about 2.4 mm/h of rime per degree: a thickness loss, not a share. A 20 mm deposit loses about 0.12 of itself per hour
  per degree by melting, a sixth of our 0.7. Real deposits drop sooner than they melt, because the thin layer at the twig
  melts first and the deposit falls off whole. That timing is mechanical and has no measured rate.
- **Sun:** about 900 W/m2 on rime with albedo about 0.7 absorbs about 270 W/m2, which melts about 2.7 mm/h facing the sun.
  That is the same order as our term for a 20 mm deposit.
- **Rain:** 5 mm/h of rain at 2 C brings about 12 W/m2, which melts about 0.1 mm/h. That is far less than our 0.2 /h per
  mm/h (1 /h at 5 mm/h). Rain sheds rime mechanically, by wetting the twig layer and adding weight, not by heat.

Verdict: the melt and sun terms could come from this energy balance: melt depth = (h dT + absorbed sun) / (rho L),
with the deposit dropping when the twig layer melts. That moves the look (rime would stay longer in a mild thaw and
go with the sun), so it waits for a yes. The rain term has no measured source either way.

## The young ring (2 Dec, search for data before 0.8 s)

No measurement of a raindrop ring before about 0.7 s was found. Craeye et al. (1999) state their slope method cannot
see the early rings (first frames at 720 ms); Le Mehaute (1988, JFM 197) is linear theory; Liu, Liu and Duncan
(UMD, APS DFD 2016) measured crowns, stalks and rings by laser-induced fluorescence but published only an abstract.
What is measured and constrains the young ring:
- Ring waves carry about 2% of the drop's kinetic energy (2.8 mm drop near terminal speed; under 1% for 2.2 mm),
  Craeye et al. section IV.
- The crown and stalk collapse about 100 ms apart and send short waves (about 25 mm) ahead of the main rings.
Ours spreads the measured 0.8 s height back in time as 1/sqrt(front x width) (energy kept in a widening ring) but
caps it at 3x, which is not measured. A derived alternative: drop the cap and hold the 2% energy from the crown
collapse (about 0.1 s) on. That is physics from measured inputs, not a measurement of the young ring.

## The leading ripples (2 Dec, Paulo picked "Derive the leading ripples")

The ring is now derived rather than a fixed Gaussian packet: the Cauchy-Poisson problem on deep water with surface
tension (Lamb 1932 sec. 255; Le Mehaute 1988 for drops), omega^2 = g k + (sigma/rho) k^3, viscosity 2 nu k^2. The
source is a sunk crater, a Gaussian at rest. Its radius is the one input not measured directly; it is fitted to
Craeye et al. 1999's ring at 0.8 s by the exact Hankel integral (scratch scripts cp.py / fit.py):

| crater radius | ring wavenumber | ring width (2 sd) |
|---|---|---|
| 4 mm | 0.25 /mm | 5.6 cm |
| **5 mm** | **0.20 /mm** | **4.8 cm** |
| 6 mm | 0.18 /mm | 4.6 cm |
| measured | 0.2 /mm | about 6 cm |

What follows from it, with nothing tuned:
- The crest group rides the minimum group speed, 0.178 m/s at k 144 /m. That is why Craeye found the same
  wavenumber for both drop sizes.
- Ahead of it run capillary ripples, shorter and faster towards the front (1 to 2 cm), as tall as the main crest at
  first and losing to viscosity (2 nu k^2, 3 to 9 /s). The train gains crests with time and distance (Le Mehaute).
- Height is anchored to the measured 0.1 mm at 0.8 s. The energy that implies is 0.9% of a 2.8 mm drop's kinetic
  energy, against Craeye's "about 2%": the same order, so both measurements hold.
- The shader evaluates it in closed form within 10% (rms) of the exact integral from 0.2 to 1.6 s: an Airy function
  at the caustic of minimum group speed (uniform asymptotics), blending into stationary phase on the capillary branch
  (Newton's method for c_g(k) = r/t). The ring's slope-squared integral for the roughness split is 0.0425 (was
  0.0247), so rain dulls distant water 1.7x more.
Not modelled (no data): the long gravity waves the crater also sends (heights under a tenth of the ring's, slopes
negligible), the crown and stalk as separate sources (Craeye's 25 mm leading wave), and non-linear effects before
0.1 s.

### What makes rain visible on a pond (2 Dec, first pass)

Ren Liu's thesis (UMD 2017, advisor J. H. Duncan, "An Experimental Study of Water Surface Features in Response to
Rain", drum.lib.umd.edu 1903/19397) is the full LIF study behind the 2016 abstract. Measured, 2.5 to 2.8 mm drops,
85 to 300 mm/h:
- Stalks (Worthington jets): single drops follow H/D = 0.8 x 1.43 Fr^(1/4) (Fedorchenko and Wang's model scaled by the
  measured 80% of the crater's added mass); inside a rain field they are lower, about 15 mm on average, with a wide
  spread that follows rain intensity rather than impact speed. RainFall3D's jet rule (about 1 cm per mm of drop)
  should be checked against this.
- Bliven, Sobieski and Craeye (cited there): rain waves from 2.8 mm drops at 5 to 200 mm/h carry their energy at 2
  to 15 cm wavelength, peak 5.3 cm. Houk and Green: rms height goes as the rain's kinetic energy flux. These are the
  measured aggregate for the roughness split, still to read in full.
- Radar sees the rain field's crowns, stalks, craters and secondary droplets strongly and the rings ahead of it
  weakly, the same ranking as the optics here: single rings are faint, the splash features are what show.
- The rings one sees are the big drops'. Marshall-Palmer at 10 mm/h gives about 130 impacts per m2 per second of 2-3 mm
  drops, 12 of 3-4 mm and 1 of 4-8 mm; by momentum their rings stand 0.05, 0.19 and 0.56 mm at 0.8 s. The shader
  drew everything above 2 mm at one mean size (2.4 mm), which hid the tail. Split into 2-3, 3-4 and 4-8 mm classes
  (0.5-1 mm rings, under a micrometre, now only roughen): the rings show in the rain bench, with the derived train's
  many crests. Height above 2.8 mm is extrapolated by Craeye's two-size ratio (momentum^1.15); Le Mehaute's theory
  (momentum^1) gives 0.18 and 0.45 mm, within 20%. Cost: four drawn classes instead of three.
- Rain-field check (Bliven, NASA RP-1322, 1993, Rain-Sea Interaction Facility, terminal-speed drops): the measured
  elevation spectrum of a rained-on tank peaks at 6.4 Hz, k 1.43 rad/cm, near the minimum phase speed. The derived
  ring's crest group sits at k 1.44 rad/cm: the independent rain-field measurement lands on the same wavenumber.
  Their elevation variance grows as sqrt(R), not R as independent rings would add: heavy rain damps its own waves
  (rain-induced turbulence; Liu 2017 and Braun et al.). No absolute variance could be read from the report's
  figures, so the roughness term still adds rings linearly: document and skip until a table is found.
