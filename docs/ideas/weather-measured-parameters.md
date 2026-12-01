# Weather parameters against measured data (30 Nov)

Every physical parameter of the weather, the wind map, the shelter and the contracts they publish, with its measured
source, or "none" and the gap. Scene inputs (today's wind, cover, rain, temperature) are not listed: they are the
weather a scene asks for. State, caches and render budgets are not listed either.

Legend: **ok** matches a measured source; **fixed** was a mismatch, fixed in this pass; **gap** no source or a known
mismatch, with the next step; **look** a fix that would change the look, waiting for Paulo.

## Wind map

| Parameter | Value | Source | Status |
|---|---|---|---|
| von Karman constant | 0.40 | Hogstrom 1996 (0.40 +- 0.01) | ok |
| sigma_u / u* | 2.4 | Panofsky and Dutton 1984 (2.39 neutral) | ok |
| sigma_v, sigma_w / sigma_u | 0.8, 0.5 | IEC 61400-1 Kaimal (Panofsky and Dutton: 1.92 and 1.25 u*) | ok |
| Kaimal Lambda below 60 m | 0.7 z, at 10 m | IEC 61400-1 | ok |
| Kaimal integral lengths | 8.1, 2.7, 0.66 Lambda | IEC 61400-1 | ok |
| Kaimal waves' band range | n 0.004 to 25 | the spectrum's variance past n = 25 (3.5%) was dropped | fixed: the eddies now carry the variance past two eddy sizes |
| roughness_length | 0.03 m | Davenport-Wieringa class "open" (Wieringa 1992) | ok |
| roughness under snow | blends in log z0 to 0.5 mm as snow depth reaches 10 z0 (WorldSnow.depth_at) | snow z0 0.1 to 1 mm (Andreas 1987; Brock et al. 2006); elements about 10 z0 tall (Raupach 1994) | fixed (1 Dec): was the bare ground's 0.03 m under any snow |
| eddy_strength | was 0.4 of sigma_u, on top of the waves | none: total turbulence was 8% over sigma_u | fixed: the eddies carry the Kaimal variance under two eddy sizes (0.28 / 0.32 / 0.30 of sigma_u for 4 m), the waves stop there, total = 2.4 u* (bench check) |
| eddy_size | 4 m | Raupach, Finnigan and Brunet 1996: canopy eddies' spacing about 3 to 5 canopy heights | gap: fixed size; should follow the canopy height under each point (shelter map) |
| gust_patch_size | 6 m | Raupach et al. 1996, as above | gap: same, should follow the canopy height |
| gust_patch_strength | 0.35 | Finnigan 2000: 0.3 to 0.5 at canopy top | ok |
| gust patch drift | 1.8 U(h) | Raupach et al. 1996 (convection velocity 1.8 U_h) | ok |
| boundary_layer_height | by the day: convective growth (Tennekes 1973, A 0.2, gamma 5 K/km), night stable 0.4 sqrt(u* L / f) (Zilitinkevich 1972; Nieuwstadt 1981); heat from FAO-56 net radiation, G 0.1 / 0.5 Rn, evaporative fraction 0.65 (Crago 1996); the fixed 1000 m only with no sun | Stull 1988: 1 to 2 km by day, 100 to 300 m at night | fixed (1 Dec) |
| wind_shear_aloft | 1.5 m/s per km | mid-latitude troposphere averages about 2 to 3 (thermal wind, Holton 2004) | look: raising it to 2.5 leans clouds further |
| Ekman veer | 20 deg sea, 30 land | Holton 2004 | ok |
| downburst profile | Oseguera-Bowles | Oseguera and Bowles 1988 | ok |
| vortex (dust devil) | Rankine, inflow 0.3 | Tratt et al. 2003 | ok |
| cold_pool_strength | 8 C | Whiteman 2000: 5 to 25 K in basins | ok |

## Shelter

| Parameter | Value | Source | Status |
|---|---|---|---|
| canopy profile | exp(a (z/h - 1)), d = 0.7 h, z0 = 0.1 h | Cionco 1965; Raupach 1994 rules of thumb | ok |
| leaf area to closure | 1 - exp(-0.5 a) | Monsi and Saeki 1953 | ok |
| lee minimum, cavity, recovery, reach | 0.15, 2 H, 6 H, 25 H | Hosker 1984; Heisler and DeWalle 1988 | ok |
| canopy interception | S 1 mm, p 0.25 | Rutter et al. 1971, 1975 | ok |
| canopy drainage | Ds 0.0014 mm/min, b 3.7 /mm | Rutter et al. 1975 | ok |

## Haze, rain and spray

| Parameter | Value | Source | Status |
|---|---|---|---|
| haze_visibility | 40 km dry | Koschmieder; continental rural 23 to 50 km (MODTRAN rural 23 km) | ok |
| haze_height | 1200 m | Bruneton and Neyret 2008 (Mie scale height 1.2 km) | ok |
| rain drop sizes | Marshall-Palmer, Lambda 4.1 R^-0.21 | Marshall and Palmer 1948 | ok |
| rain terminal speed | Atlas et al. 1973 | | ok |
| rain turbulence | was 2.5 x 0.41 u*, z0 fixed 0.03 | the map's sigma_u is 2.4 x 0.40 over its own roughness | fixed: RainFall3D reads WeatherMap3D.get_sigma_u (8% calmer streak jitter) |
| rain fit floor | 0.01 mm/h | the Marshall-Palmer fit's range (Marshall and Palmer 1948, about 1 to 25 mm/h) | ok |
| splash spray share | 5% of the rain in 50 um drops | Stow and Stainer 1977 give the size range, not the fine share | gap: no measured fine-mass share found yet |
| splash spray wind rise | doubles by 10 m/s | none | gap |
| splash spray height | 0.3 + 0.05 m per m/s | eddy diffusivity k u* z over Stokes settling | ok (derived) |
| curtains' kept share | 0.4 | Kedem and Chiu 1987 give the lognormal, not the split | gap: render split, no physical meaning |
| valley_fog_density | 0.02 /m (200 m) | Gultepe et al. 2007: radiation fog 100 to 1000 m | ok |

## Surface water

| Parameter | Value | Source | Status |
|---|---|---|---|
| surface_storage | 0.5 mm film | impervious initial wetting loss 0.5 to 1 mm; depression storage 1.3 to 2.5 mm (ASCE 1992) | ok as the film; puddles hold the depression storage |
| puddle_max_depth | 20 mm | none | gap: depth should come from the ground's micro-relief (WorldGround) |
| puddle_drain_rate | 2 mm/h | saturated conductivity of clay loam to loam about 2 to 13 mm/h (Rawls et al. 1982); compacted ground lower | ok |
| evaporation | Penman-Monteith, wet surface (rs 0), ra from z0 (FAO-56 eqs 3-4), G 0.1 / 0.5 Rn hourly (eqs 45-46) | Allen et al. 1998; formula checked on FAO-56 example 19 (0.63 mm/h) | fixed (1 Dec): was Penman 1948's wind function, about 50% faster with no sun |
| saturation vapour pressure | Magnus, Alduchov and Eskridge 1996 | | ok |
| contact_wetness_dry_time | 600 s | none | gap: no measured drying time for wet skin and clothing used |
| curve_number | 75 | SCS TR-55: 65 to 81 for mixed pasture, woods and crops on B soils | ok |
| debris-flow thresholds | Staley et al. 2017 | | ok |

## Others

| Parameter | Value | Source | Status |
|---|---|---|---|
| dust mass extinction, settling, threshold | 0.6 m2/g, 0.015 m/s, u* 0.35 | Gillette 1980; Marticorena et al. 1997 | ok |
| smoke mass extinction | 4.5 m2/g | Reid et al. 2005 | ok |
| sea spray production | 1 mm/h and 0.25 g/m2/h per m of breaking | calibrated to ISO 9223 S2 to S3 deposition | ok (calibrated) |
| sea salt | 35 g/kg | | ok |
| salt wash and lifetime | 5 mm, 14 days | none | gap |
| track constants (print share, drip time, mud film) | 0.15, 40 s, 1 mm | none | gap: game-feel values; need measured shoe-sole transfer and drip data |
| lightning leader, energy, sound | 2e5 m/s, 1e5 J/m, 340 m/s | Rakov and Uman 2003 | ok |
| town lights | 1000 lm per inhabitant, 2100 K, ground 0.15 | Garstang 1986; HPS lamps; Taha 1997 | ok |

## Contracts

The contracts carry quantities between producers and readers; their own numbers are the neutral answers with no
producer (lee 1, obstacle height 0, ground height 0), not physical parameters. Readers now share one sigma_u
(`WeatherMap3D.get_sigma_u`). Gap: SnowFall3D still uses 2.5 x 0.41 u* over its own snow roughness (snow thread's); the map's `get_roughness_now` now gives the snow z0 to share.
