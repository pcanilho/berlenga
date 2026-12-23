# Water: physical parameters and their measured sources

Every physical constant of the water system (PhysXWaterSurface3D, PhysXRiver3D, the waterfalls, the mist), with its
measured source or "none", and the gap. The bench check `docs/bench/water_surface/measured_params_test.gd` asserts the
ones marked *checked*.

## Matched to data

| Parameter | Value | Measured | Source |
|---|---|---|---|
| Refractive index (all water shaders, raster Fresnel and Snell, path tracer IOR) *checked* | 1.333 (was 1.33) | 1.333 fresh water, 589 nm, 20 C; 1.339 sea water (35 PSU) | Daimon and Masumura 2007; Quan and Fry 1995 |
| Phase function mean cosine, sea and river *checked* | 0.90 (was 0.85) | Petzold average particle 0.924; with pure water's symmetric share of b, 0.88 to 0.92 | Petzold 1972 via Mobley, Ocean Optics Web Book |
| Absorption floor *checked* | at least pure water | 0.198, 0.053, 0.0088 per m | Pope and Fry 1997, reduced to sRGB channels (below) |
| Scattering floor *checked* | at least pure water | 0.0023, 0.0033, 0.0069 per m | Morel 1974, reduced the same way |
| Sea absorption *checked* | 0.202, 0.058, 0.026 per m (was 0.45, 0.09, 0.05) | open Atlantic, Chl 0.16 mg/m3 | Babin et al. 2003 (L&O 48:843) Chl; Case 1 model: Pope and Fry 1997 water, Bricaud et al. 1998 particles, CDOM 0.2 of particles at 440 nm with slope 0.014 |
| Sea scattering *checked* | 0.092, 0.102, 0.124 per m (was 0.05, 0.08, 0.12) | same water | Morel 1974 pure sea water + 0.30 Chl^0.62 (550/lambda) (Gordon and Morel 1983) |
| Foam albedo (foam_color: sea, river, falls) *checked* | 0.5 linear, flat (sRGB 0.735; was 0.92 to 0.97) | 0.50 fresh dense (stage A) whitecaps, spectrally flat; about 0.40 visible mean | Dierssen 2019 (Front. Earth Sci. 7:14) |
| Wet sand darkening (wet_sand_color) *checked* | black at 0.42: keeps 0.58 of the dry albedo (was 0.16, 0.12, 0.07 at 0.45) | 0.53 to 0.63 kept for dry albedo 0.25 to 0.45; reproduces Angstrom's 0.182 dry, 0.091 wet | Lekner and Dorf 1988 |
| Sub-pixel slope variance | 0.003 + 0.00512 U | same | Cox and Munk 1954 (clean surface) |
| Wind-sea spectrum | JONSWAP, alpha 0.076 (U^2/Fg)^0.22, peak 22 (g^2/UF)^(1/3) | same | Hasselmann et al. 1973 |
| Fully developed height | 0.21 U^2 / g | same | Pierson and Moskowitz 1964 |
| Breaker index | 0.78 of depth | 0.78 | McCowan 1894 |
| Breaker type | Iribarren 0.5 / 3.3 | same | Battjes 1974 |
| Whitecap cover | 3.84e-6 U^3.41 | same | Monahan and O'Muircheartaigh 1980 |
| Spume onset | about 9 m/s | same | Monahan et al. 1986; Andreas 1998 |
| Foam streaks | Beaufort 7 to 9 (14 to 22 m/s) | same | WMO Beaufort sea-state descriptions |
| Foam decay | 2.5 s | a few seconds (20 to 55% reflectance falling to 3 to 10% in 10 s) | Koepke 1984 |
| Gravity | 9.81 m/s^2 | same | |
| Mist drops' phase mean cosine | 0.85 | 0.85 for 10 to 50 um drops | Hansen and Travis 1974 |

## No measured source yet (gaps)

| Parameter | Value | Gap |
|---|---|---|
| River absorption | 0.6, 0.14, 0.10 per m | river CDOM and sediment spectra not found in an open table (Babin et al. 2003 JGR absorption paper unreachable); kept, documented, skipped for now (Paulo 1 Dec). Measured alternatives now ship as water types (water-types.md: Tannin river, Clear spring) |
| River particle scattering | 0.09, 0.10, 0.09 per m | Babin 2003 gives b_p(555)/SPM 0.51 m2/g for coastal water but no river SPM for our rivers; skipped for now |
| Bubble plume (bubble_scattering 4 per m, depth 0.6 m, colour) | | none; bubble optics: Zhang, Lewis and Johnson 1998 |
| Raster tints (water_color, shallow_color, shallow_tint) | | not physical: only drawn with clear_water off; the default path uses the medium above |
| Crest glow | 1.0 | empirical (Atlas, GDC 2019), no measured scale |
| Shore look (edge softness, swash reach, film thickness, rim strength, foam relief and grain) | | artistic, no data |

## How spectra become RGB

Each spectrum is reduced to the shader's three channels as the eye would see it through 2 m of water under
sunlight: CIE colour matching functions (Wyman, Sloan and Shirley 2013 fit) weighted by a 6504 K blackbody, to
linear sRGB, then sigma_c = -ln(sum T w_c / sum w_c) / 2 m.
