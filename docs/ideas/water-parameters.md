# Water: physical parameters and their measured sources

Every physical constant of the water system (PhysXWaterSurface3D, PhysXRiver3D, the waterfalls, the mist), with its
measured source or "none", and the gap. The bench check `docs/bench/water_surface/measured_params_test.gd` asserts the
ones marked *checked*.

## Matched to data

| Parameter | Value | Measured | Source |
|---|---|---|---|
| Refractive index (all water shaders, raster Fresnel and Snell, path tracer IOR) *checked* | 1.333 (was 1.33) | 1.333 fresh water, 589 nm, 20 C; 1.339 sea water (35 PSU) | Daimon and Masumura 2007; Quan and Fry 1995 |
| Phase function mean cosine, sea and river *checked* | 0.90 (was 0.85) | Petzold average particle 0.924; with pure water's symmetric share of b, 0.88 to 0.92 | Petzold 1972 via Mobley, Ocean Optics Web Book |
| Absorption floor *checked* | at least pure water | 0.35, 0.06, 0.01 per m (RGB band means) | Pope and Fry 1997 |
| Scattering floor *checked* | at least pure water | 0.001, 0.002, 0.005 per m | Smith and Baker 1981 |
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

## Mismatch, waiting for a decision (changes the look)

| Parameter | Value | Measured | Source |
|---|---|---|---|
| Foam albedo (foam_color, sea, river, falls) | 0.92 to 0.97 | about 0.40 mean in the visible; 0.50 for fresh dense (stage A) whitecaps, spectrally flat; 0.18 thin residual foam; 0.50 to 0.75 bow foam | Dierssen 2019 (Front. Earth Sci. 7:14); Moore et al. 2000; Koepke 1984 |

## No measured source yet (gaps)

| Parameter | Value | Gap |
|---|---|---|
| Sea absorption beyond pure water | 0.45, 0.09, 0.05 per m | "clear coastal" not from a table: derive from CDOM and chlorophyll (Bricaud et al. 1981; Morel and Maritorena 2001) |
| River absorption | 0.6, 0.14, 0.10 per m | same; rivers carry more CDOM |
| Sea and river particle scattering | 0.05, 0.08, 0.12 / 0.09, 0.10, 0.09 per m | green lies between Petzold's clear ocean (0.037 at 530 nm) and coastal (0.22); spectral slope not from data |
| Bubble plume (bubble_scattering 4 per m, depth 0.6 m, colour) | | none; bubble optics: Zhang, Lewis and Johnson 1998 |
| Wet sand (wet_sand_color) | 0.16, 0.12, 0.07 at 0.45 | derive the darkening from Lekner and Dorf 1988 and the sand's own albedo |
| Raster tints (water_color, shallow_color, shallow_tint) | | not physical: only drawn with clear_water off; the default path uses the medium above |
| Crest glow | 1.0 | empirical (Atlas, GDC 2019), no measured scale |
| Shore look (edge softness, swash reach, film thickness, rim strength, foam relief and grain) | | artistic, no data |
