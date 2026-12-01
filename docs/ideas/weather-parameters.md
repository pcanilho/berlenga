# Weather and cloud parameters against measured data

Audit (30 Nov): each physical default in the clouds, sky, haze and mist code, its measured source, or none, and the
gap. Values that are noise scales, quality or update controls are left out. The bench `--test=haze` asserts the
mist and height fog numbers below.

## Clouds

| Parameter | Default | Source | Gap |
| --- | --- | --- | --- |
| Peak extinction (wc_extinction), stratus to cumulus | 0.04 to 0.1 /m | 1.5 LWC / (rho r_e) (Stephens 1978) with LWC 0.2 to 0.5 g/m3, r_e about 10 um (Wood 2012 for stratocumulus; cumulus 0.3 to 1 g/m3) gives 0.03 to 0.08 | none: inside the range |
| cloud_droplet_size | 15 um diameter | cumulus mean diameter 10 to 20 um (Miles et al. 2000) | none |
| cloud_thickness | 1500 m | cumulus mediocris to congestus 1 to 3 km (WMO Atlas) | none |
| cloud_base_height | 1500 m in 15 C air at 45 % humidity | Espy's LCL, 125 m per K of dew point depression: 1480 m in that air | fixed 1 Dec (was 70 % humidity, 680 m) |
| cloud_lifetime | 900 s | small cumulus live 10 to 40 min (Plank 1969; Zhao and Austin 2005) | none |
| mid_cloud_height, thickness, optical depth | 4500 m, 400 m, 4 | altocumulus 2 to 7 km, layers a few hundred metres, optical depth 2 to 10 (WMO Atlas; Sassen and Wang 2012) | none |
| high_cloud_height, optical depth | 8000 m, 1 | mid-latitude cirrus 6 to 12 km, optical depth 0.03 to 3 (Sassen and Cho 1992) | none |
| wind_shear_aloft | 1.5 m/s per km | mid-latitude mean 0 to 6 km shear about 2 to 4 m/s per km (thermal wind; Holton) | low side, kept (sets anvil and cirrus slant only) |
| cloud_back_scatter | 0.5 of isotropic | none: a floor on the phase away from the sun (Bauer 2019, an artistic term) | no measured value |
| cloud_halo_strength | 8 % of cirrus single scattering | none measured directly; the 22 degree peak of a hexagonal column phase function holds a few per cent (Macke et al. 1996) | approximate |
| town_cloud_albedo | 0.8 | thick cloud base reflectance 0.6 to 0.9 (Kocifaj et al. 2025 use a Lambertian base) | none |

## Sky at night

| Parameter | Default | Source | Gap |
| --- | --- | --- | --- |
| airglow_luminance | 1.2e-4 cd/m2 | about 60 % of the 2e-4 natural zenith (Leinert et al. 1998) | none |
| milky_way_luminance | 1e-3 cd/m2 per texel of 1 | the band's brightest clouds about 7e-4 (20.5 mag per square arcsecond) | depends on the panorama's normalisation; off by default |
| town_ground_reflectance, town_direct_share | 0.15, 0.1 | Garstang 1986 (G, F) | none |

## Haze, fog and mist

| Parameter | Default | Source | Gap |
| --- | --- | --- | --- |
| haze_visibility | 40 km dry | clean continental 30 to 60 km (Hanel 1976) | none |
| haze_height | 1200 m | aerosol scale height 1 to 2 km (Garstang 1986 uses 1.5 km) | none |
| Hygroscopic growth exponent | 0.35 | continental gamma about 0.35 (Hanel 1976; Kasten 1969) | none |
| valley_fog_density | 0.02 /m | radiation fog LWC 0.1 g/m3, 144.7 LWC^0.88 per km (Kunkel 1984): 0.019 /m | none |
| ground_mist_density | 0.03 /m | thin ground fog 0.01 to 0.05 /m (Kunkel 1984) | none |
| ground_mist_depth | 2 m | WMO shallow fog under 2 m | none |
| Mist forms over, clears over | 1 h, 45 min after the sun passes 4 to 18 degrees | shallow fog clears one to three hours after sunrise (Roach et al. 1976; Smith et al. 2021) | none |
| Mist calm limit | 10 m wind 1.5 to 4 m/s | LANFEX fog nights under 1.75 m/s at 10 m (Smith et al. 2021); fog only in near still air (Price 2019) | none |
| Bank sizes, gaps | 60 m and 20 m, a third clear | submeso motions from about 10 m (Mahrt 2009); no measured fog patch sizes found | no measured value |
| Meander drift | 0.4 m/s, 10 min swing | submeso motions often off the wind and faster than it (Mahrt and Mills 2009) | no measured value |
| Mist off slopes | thins from 6 to 19 degrees | cold air drains off slopes and pools in hollows (Whiteman 2000); fog needs near still air (Price 2019) | no measured fog-slope limit |
| Mist bank edges | warp 8 m at 15 m, octave at 6 m | submeso motions down to about 10 m (Mahrt 2009) | no measured value |
| cold_pool_strength | 8 K | basin and valley inversions 5 to 10 K, up to 30 K in sinks (Whiteman 2000; Clements et al. 2003) | none |

## Ground and wind (shared with the map)

| Parameter | Default | Source | Gap |
| --- | --- | --- | --- |
| roughness_length | 0.03 m | open flat terrain (Wieringa 1992) | none |
| boundary_layer_height | 1000 m | daytime mixed layer 1 to 2 km (Stull 1988) | none |
| daily_temperature_range | 10 K | mid-latitude continental 8 to 12 K | none |
| surface_storage | 0.5 mm | depression storage on pavement 0.5 to 1.5 mm | none |
| canopy_storage, free throughfall | 1 mm, 0.25 | interception storage 0.5 to 2 mm, free throughfall 0.1 to 0.4 (Gash 1979) | none |

## The one mismatch: cloud base (fixed 1 Dec)

`cloud_base_height` (1500 m) is the base in the map's default air, and the base follows the air's lifting
condensation level from there. The default air was 15 C at 70 % humidity, whose condensation level (Espy) is
about 680 m: the base sat 800 m over the height that air lifts a cloud to. Paulo chose the drier air: the default
humidity is now 0.45, condensation level 1480 m, so the 1.5 km fair-weather base and its air agree. Side effects,
all toward the data for that air: the aerosol haze swells less (visibility about 32 km instead of 26), surfaces
dry faster, and dew, mist and fog need a humid night of their own.
