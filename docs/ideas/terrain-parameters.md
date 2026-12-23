# Terrain parameters against measured data (30 Nov)

Rule: every physical parameter comes from measured data (papers, tables, engine references), never a hand-tuned
guess. This page lists TerrainGenerator3D's and Landscape3D's physical defaults, each with its source or "none" and
the gap. The sourced ones are asserted by `docs/bench/terrain_gen` `--measured` (each check names its source).

## Sourced, inside the measured range (asserted)

| Parameter | Default | Measured | Source |
|---|---|---|---|
| area_exponent / flow_exponent (concavity m/n) | 0.5 | 0.35 to 0.6, about 0.45 | Whipple 2004; Harel, Mudd and Attal 2016 |
| erodibility K (m = 0.5) | 2e-5 /yr | 1e-7 to 1e-4 | Stock and Montgomery 1999 |
| uplift | 2 mm/yr | 0.5 to 10 (Alps 1 to 2) | Burbank and Anderson 2011 |
| hillslope_diffusion | 0.01 m2/yr | 0.001 to 0.05 | Fernandes and Dietrich 1997; Roering, Kirchner and Dietrich 1999; Martin 2000 |
| critical_slope | 40 deg | modal 30 to 40, critical up to 51 | Burbank et al. 1996; Roering et al. 1999; Larsen and Montgomery 2012 |
| soil_production | 0.5 mm/yr | up to about 2.5 on fast-eroding ranges | Heimsath et al. 1997; Larsen et al. 2014 |
| soil_depth_scale | 0.5 m | e-folding 0.3 to 0.6 m | Heimsath et al. 1997 |
| talus_angle | 35 deg | 32 to 38 | Statham 1976; Carson 1977 |
| strata_hardness | 100 | 1 to 900 (tensile strength squared, 1 to 30 MPa) | Sklar and Dietrich 2001 |
| glacial_erosion | 1 (x Kg 2.7e-7, l 2.02) | as measured | Herman et al. 2015 |
| river_width_coefficient | 7 | 7.2 (4 to 8) | Moody and Troutman 2002; Leopold and Maddock 1953 |
| seabed_profile (Dean A) | 0.1 m^(1/3) | 0.1 for 0.2 mm sand | Dean 1991 |
| beach_slope | 0.03 | 0.01 to 0.1 | Bascom 1951 |
| spring_recession | 60 days | 10 to 200 | Tallaksen 1995 |
| lake_evaporation | 1000 mm/yr | 400 to 1500 (temperate) | Shuttleworth 1993 |
| dune_supply | 250 m3/m | 20 to 500 | Hesp 2002; Davidson-Arnott 2010 |
| Landscape3D.bank_relief | 0.8 m | slump scarps 0.3 to 1.5 | Varnes 1978; Cruden and Varnes 1996 |
| Landscape3D.cliff_relief | 0.6 m | ledges a few decimetres to a metre | Varnes 1978 |
| terracette tread | 0.95 m (was 1.02) | generally under 1 m | Weihs and Shroder 2011 |
| terracette slopes | 25 to 51 deg | grazed slopes of 25 to 51 | Seleb, Chatterjee and Bhamla 2025 |

Fixed: `WorldContracts::TERRACETTE_TREAD` 0.3 to 0.28 (treads 1.02 m to 0.95 m on a 36 degree slope), and the GLSL
layout now takes the tread share from the C++ constant instead of its own literals.

## Shelf slope (1 Dec, Paulo picked the measured value)

- `shelf_slope` 0.03 to 0.003 past the surf zone: continental shelves average about 0.1 degree (0.002) (Shepard
  1973). The shallows now stay turquoise far further out; Paulo chose it from the raster pair
  (fork/terrain/shelf_slope_raster_pair.png). Asserted by `--measured`.

## No measured source yet (the gap)

- `cell_size`, `steps`, `time_step`, `coarse_levels`, `refine_steps`, tile erosion's droplets, spacing and tile sizes:
  numerical, not physical.
- `deposition` (G of Yuan et al. 2019, 0.5): dimensionless; Yuan et al. use about 1. Needs a calibration from
  measured valley-fill ratios.
- `detail_*` (wavelength 128 m, depth 0.08, octaves, crest 2): procedural. Measured now (1 Dec, terrain_gen
  `--spectrum --spectrum-full`, 2 m samples along 24 rows of 2 km across the bench range, detrended, Hann window):
  log-log slope of the 1D power spectrum -3.98 at 8 to 32 m, -2.15 at 32 to 128 m, -3.47 at 128 to 512 m, -1.4 at
  512 to 2048 m (4 bins only). Measured erosional topography: S(k) ~ k^-2 (Huang and Turcotte 1989; Matsushita and
  Ouchi 1989, H 0.55 so -2.1; reviewed by Pelletier 1997) from DEMs of about 30 m and coarser, steepening below the
  ridge-valley spacing where creep smooths hillslopes (Perron, Kirchner and Dietrich 2008). So the gullies' band
  (32 to 128 m) matches and is asserted; the 128 to 512 m band is too smooth (-3.5 against -2), and 8 to 32 m (-4)
  needs lidar spectra to judge. Raising the 128 to 512 m band means more relief at valley-side scale: it changes the
  look, so it waits for Paulo.
- `range_width`, `uplift_noise_strength`, `base_uplift`, `initial_roughness`: the tectonic layout, a design input.
- Strata `spacing`, `hard_fraction`, `dip`, `wobble`, `cliff_angle`: site geology; any measured section fits.
  Gap: presets from real sections (e.g. the Colorado Plateau's, Grand Canyon Supergroup).
- `glacial_ela` 500 m: depends on climate. Now derivable (1 Dec): `get_climate_ela()` solves Ohmura, Kasser and
  Funk 1992 (P = 645 + 296 T + 9 T^2, P annual precipitation mm w.e. and T the June to August free-air temperature at
  the ELA, 70 glaciers, standard error 200 mm) on the climate_recipe's precipitation, at the height where the recipe's
  summer reaches T. The ice ages stand `glacial_ela_depression` (900 m, the LGM's mid-range, Hooke 2011, Quaternary
  Research 75) below it when `glacial_ela_from_climate` is on. Off until Paulo sees it: the showcase's climate (July
  17 C, January 1 C, 1100 mm) gives today's ELA at about 2310 m and the ice ages' at about 1410 m, against 500 m now,
  so far less ice and fewer troughs. Gap: the precipitation is the recipe's flat-ground value, not the orographic
  value at the ELA's height.
- `river_runoff` 1000 mm/yr: used only without a climate recipe.
- Coast (`coast_distance`, `coast_roughness`, `coast_wavelength`, `beach_width`, `max_sea_depth`): map layout.
- Dunes and sand seas (`dune_cell`, `sand_sea_scale` with dunes about 100 m apart, `sand_sea_depth`, steps):
  dune spacing 100 m sits at the low end of measured transverse dunes (100 m to 1 km); no check yet.
- Lakes (`lake_depth`, `lake_spacing`, `lake_catchment`, `lake_min_area`): layout.
- `spring_infiltration` 0.35, `spring_min_discharge`: no source found yet.
- Terracette spacing (3.4 m along the slope): from a grazing model (Seleb et al. 2025), not field measurement.
