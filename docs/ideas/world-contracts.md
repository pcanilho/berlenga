# World contracts: the interfaces between world systems

Every independent world system sits behind a contract: a small, documented interface that names what it provides,
in which units, with which defaults and guarantees. Consumers read the contract, never the producer's internals,
so each system can be tested alone against a stub of every contract it consumes, and the links bench
(`docs/bench/links`) tests them together. The living link matrix is [world-links.md](world-links.md).

## How it works

- `modules/world` holds the contracts: one abstract class per contract (`WorldWeather`, `WorldGround`, ...), each
  with script-overridable virtuals (`GDVIRTUAL`), so a stub can be written in GDScript.
- `WorldContracts` (an engine singleton) hands out the current provider of each contract:
  `WorldContracts.get_weather()`, `get_ground()`, ... The provider is the active producer node by default
  (`WeatherMap3D`, `GroundSurface3D`, ...), which registers itself on entering the tree. A test sets a stub with
  `WorldContracts.set_weather(stub)`; `clear_overrides()` puts the producers back.
- With no provider, every query returns the documented default, so a consumer never needs a null check and never
  needs the producer's module in the build (no `#ifdef MODULE_X_ENABLED` around a link).
- Producers keep their own richer APIs for their own tools and benches; only the contract is shared.
- A contract changes only additively. Removing or renaming a member, or changing a unit, needs every consumer
  moved in the same commit.

## Contracts

Units: metres, seconds, kg, degrees Celsius, mm of water, m/s. Positions are world space. "Default" is what the
contract returns with no provider.

### Weather (`WorldWeather`; producer `WeatherMap3D`)

| Member | Unit | Default | Guarantee |
| --- | --- | --- | --- |
| `air_temperature_at(pos)` | C | 15 | The live air (season, day's cycle, 6.5 K/km above the map's ground height). Without a clock and a climate it equals the `temperature` setting, eased |
| `air_humidity_at(pos)` | 0..1 | 0.7 | Relative, at the live air temperature |
| `dew_point_at(pos)` | C | from the two above | |
| `wind_at(pos, height_above_ground)` | m/s, Vector3 | 0 | Mean plus gusts, sheltered by canopy and obstacles, with the terrain's speed-up, turning and updraught; height < 0 is measured from the ground under pos |
| `wind_at` note: wind vortices | m/s | none | WeatherMap3D `add_vortex(foot, R, swirl, updraft, spin)` / `set_vortex(id, ...)` each frame by the owner / `remove_vortex(id)` (22 Nov). `wind_at` (and `get_wind_parts`' mean, and the shader `weather_wind`, first four vortices) adds a Rankine field round each (Tratt et al. 2003): tangential swirl r/R inside R, swirl R/r outside, gone by 5R; updraft x exp(-(r/R)^2), fading from 4R to 10R up; inflow 0.3 swirl in the lowest R. Owner: PhysXDustDevils3D (updraft 0.3 swirl); lee whirls can use the same call. `get_vortex_wind_at(pos, h)` returns the vortices' part alone. Readers: GroundStreamers3D (grains round the foot, sand lifted where the local u* passes the threshold). The owner also writes GroundSurface3D `add_scour` (the devil's track on the ripples, healed by the ground's own saltation flux) |
| `wind_at` note: gust fronts | m/s | none | WeatherMap3D `add_gust_front(origin, direction, peak, half_width, reach, speed, rise, decay, depth, age = 0)` / `remove_gust_front(id)` / `clear_gust_fronts()` (20 Dec, [gust-fronts.md](gust-fronts.md)). A travelling front: where it has reached (age - s / speed > 0), `wind_at` (and `get_wind_parts`' mean, `get_wind_speed_bound`, and the shader `weather_wind`, four nearest the camera) adds peak m/s along direction at 10 m, a linear rise over rise s then exp decay (Xhelaj, Burlando and Solari 2020), a Gaussian of half_width across, faded over the last 40% of reach, with height on Wood et al. 2001 (depth = delta). Real-time clock, ends by itself after reach / speed + rise + 6 decay. Owners: a game's squalls and trains; `get_gust_front_wind_at(pos, h)` returns the fronts' part alone |
| `mean_wind_at(pos)` | m/s, Vector3 (y 0) | 0 | 10 m mean, terrain included, no gusts |
| `wind_aloft_at(pos, altitude)` | m/s, Vector3 (y 0) | 0 | Free wind: log law and Ekman veer to `boundary_layer_height`, then `wind_shear_aloft` |
| `terrain_lee_at(pos)` | rad | NaN | Winstral's Sx from the terrain wind (positive in a lee; NaN outside it); fire's lee-slope whirls |
| `precipitation_at(pos)` | mm/h | 0 | Water equivalent falling |
| `rain_share_at(pos)` | 0..1 | 1 | Liquid share (Jennings 2018) at the air there; under a warm nose aloft its melted share too (freezing rain), less what a deep cold layer refreezes to pellets (weather.md "Freezing rain and glaze") |
| `air_temperature_at(pos)` note | C | | Includes WeatherMap3D's cold air pools (22 Nov): colder in hollows on clear calm nights, fading to the free air at the pool's top; `air_humidity_at` follows with the same vapour |
| `rainfall_at(pos)`, `snowfall_at(pos)` | mm/h of water | 0 | The precipitation split by `rain_share_at` |
| `rime_at(pos)` | Vector3: length mm of rime on an exposed twig, direction into the wind it grew from | (0, 0, 0) | WeatherMap3D `rime`: supercooled cloud below 0 C (Makkonen 2000) |
| `orographic_factor_at(pos)` | ratio | 1 | The terrain climate's factor `precipitation_at` already carries (WeatherMap3D `orographic_rain`); a reader with its own climate read divides it out |
| `WorldContracts.climate_precipitation_factor_at(pos)` (static) | ratio of the region mean | 1 | The terrain climate slot (`WorldClimateProvider`, TerrainDataMap3D's baked precipitation); the first provider that covers the point answers |
| `smoke_at(pos)` | g/m2 | 0 | Fires' smoke particulate in the column (the haze layer) |
| `smoke_concentration_at(pos)` | g/m3 at the point | `smoke_at` / 2000 (a stub that only overrides smoke_at gets this) | The column over its mixing depth: the 2 km layer, or under a night's cold pool the smoke held there through the pool's depth (WeatherMap3D `smoke_in_pools`). Readers: the camera's haze, SnowCover3D's black carbon deposition |
| `dust_at(pos)`, `dust_top_at(pos)`, `dust_concentration_at(pos)` | g/m2; m above the ground; g/m3 | 0 | Mineral dust (WeatherMap3D `dust_storms`, 22 Nov): raised by dry wind over loose ground (WorldGround blown sand, else `dust_source_share`; Marticorena and Bergametti 1995), its own field beside the smoke, carried by the near-ground wind, settling 1.5 cm/s, washed out as coarse. A storm's outflow piles it at the gust front (the haboob): the top rises to 1.75 x `dust_layer_depth` on the leading edge. Concentration densest at the ground, scale a third of the top. Readers: sun transmittance, haze, the cloud march's dust wall |
| `obstacle_height_at(pos)` | m | 0 | Wind-blocking obstacles (rocks, walls, buildings, vehicles) over the ground, on the provider's shelter grid |
| `obstacle_lee_at(pos)` | 0..1 | 1 | Near-ground wind behind upwind obstacles over the open wind: 0.15 in the cavity, back to 1 by 25 H |
| `washout_at(pos, coarse)`, static `washout_rate(rain, snow, coarse)` | 1/s | 0 | Below-cloud scavenging of particles, a R^b: fine smoke about 1e-5 at 1 mm/h, coarse dust about 3e-4, snow five times rain |
| `fog_water_at(pos)` | g/m3 | 0 | Cloud liquid water at pos (cloud on the ground: hill fog) |
| `fog_drip_at(pos)` | mm/h | 0 | Fog water combed out by the canopy and dripping to the ground (part of the ground water input) |
| `sea_spray_at(pos)` | mm/h of sea water | 0 | Spray from breaking waves settling, within tens of metres of the surf downwind (part of the surface wetness and the ground water input) |
| `salt_at(pos)` | g/m2 | 0 | Sea salt on surfaces: spray and fine aerosol, washed off by rain |
| `surface_wetness_at(pos)` | 0..1 | 0 | Film over storage; 1 where puddles stand |
| `puddle_at(pos)` | mm | 0 | |
| `contact_wetness_at(pos)` / `add_contact_wetness(pos, radius, amount)` | 0..1 | 0 / no-op | Water any system splashes |
| `sun_direction()`, `sun_visibility_at(pos)` | unit vector, 0..1 | (0,1,0), 1 | Cloud shadow |
| `canopy_closure_at(pos)`, `shelter_at(pos, h)` | 0..1 | 0, 1 | |
| `season()` | dictionary (weather_season.h State) | 15 May, no snow | |
| `frost_at(pos)` | mm | 0 | Hoarfrost on exposed surfaces (`dew_and_frost`) |
| `glaze_at(pos)` | mm | 0 | Radial clear ice from freezing rain on exposed twigs and wires (ice storms); provider WeatherMap3D (`warm_nose_temperature`, `warm_nose_base`, test knob `ice_storm_glaze`), readers trees (trees.md 5be) |
| Events: `ground_strikes_after(serial)` | list | empty | Lightning, from `WeatherLightning3D` |
| `day_of_year()` | 1..365 | 135 | The clock's date, else the map's season day |
| `season_at(pos, day = -1)` | dictionary (season State) | the default climate at pos.y | At the point's height, the live departure included; day < 1 is today |
| `season_climate(climate)` (C++) | `WeatherSeason::Climate` | false | The place's climate, for consumers that integrate over days (ground regrowth, frost seed); the math is `modules/world/world_season.h` |
| `cloud_cover_at(pos)` | 0..1 | 0 | |
| `high_cloud_cover_at(pos)` | 0..1 | 0 | The high (cirrus) sheet, `WeatherMap3D.get_high_cloud_cover_at`. Kept out of `cloud_cover_at`: optically thin, it shades only through the sun visibility and cloud shadow bake by its own optical depth |
| `mid_cloud_cover_at(pos)` | 0..1 | 0 | The mid (altocumulus) layer, `WeatherMap3D.get_mid_cloud_cover_at`; its optical depth `get_mid_cloud_optical_depth_at`. Kept out of `cloud_cover_at`: it shades only by its own optical depth through the sun visibility. Follows the rain state, never makes rain. |
| `cloud_effector_at(pos)` | -1..1 | 0 | Summed strength of the cloud density effectors at a point (`WeatherMap3D.add_cloud_effector`): negative clears cloud, positive adds. Effectors ride the cumulus drift. |
| `cloud_base_at(pos)` | m | 1500 | Base of the low cloud, at the condensation level of the day's air (`WeatherMap3D.get_cloud_base_now`), never under the ground plus 30 m. Readers: mist, lightning, snow line, orographic rain |
| `mountain_wave_at(pos)` | m | 0 | Vertical displacement in mountain waves (WeatherMap3D, linear theory over the terrain); no rotors |
| `mountain_wave_velocity_at(pos)` | m/s | 0 | Their vertical wind; `get_wind_at` adds it above the boundary layer, blended over 300 m |
| `wave_cloud_density_at(pos)` | 1/m | 0 | Wave cloud (lenticular) extinction. Kept out of `cloud_cover_at`; shades the ground by its own optical depth in the shadow bake |
| `surface_temperature_at(pos)` | C | the air | Exposed ground under a clear night sky runs below the air (`dew_and_frost`) |
| `water_temperature()` | C | 15 | Open water, lagging the air by about a month |
| `ground_height_at(pos)` | m | 0 | The terrain the weather sees under the point (its wind terrain), else the map's ground height |
| `time_scale()` | | 1 | The weather's time per real second |

Shader globals (the GPU side of the same contract): `weather_wind_map`, `weather_state_map`, `weather_map_rect`,
`weather_contact_map`, `weather_shelter_map`, `weather_frost_map` (R frost mm, G surface cooling K),
`weather_precip_phase`, `weather_vortex_0..3` (x, z, R, swirl x spin) and `weather_vortex_up` (their updrafts),
`weather_dust_map` (over `weather_map_rect`: R column g/m2, G top m above the ground, B front head share),
`weather_dust_optics` (x mass extinction 0.6 m2/g at 550 nm, yzw relative optical depth R G B) and
`weather_dust_albedo` (rgb single scattering albedo, w asymmetry g), `weather_dust_near` (x, z, radius, height: the
cylinder PhysXHaboobFront3D draws the front's billows in, zero radius when none; the sky's dust wall fades its dust
out inside it);
formats in weather.md. Wind in shaders: `weather_wind(world_pos, height)`,
`weather_height_above_ground(world_pos)`, `weather_terrain(xz)` from `WeatherMap3D.get_wind_shader_code()`; all
globals are declared at start, so a shader compiles with no weather and has no wind.

The full wind side (gust parts and waves for solvers, terrain getters `get_terrain_speed_factor_at`,
`get_terrain_divert_at`, `get_terrain_lee_at`, `get_terrain_ground_at`, consumers' settings) is in wind.md, "The
wind contract"; solvers that filter the turbulence themselves still read `WeatherMap3D` for `get_wind_parts` and
`get_gust_waves`. Stub for the terrain under the wind: `docs/bench/weather/hill.gd` (any node with
`get_height(position)`).

Consumers: ground, snow, rocks, grass, plants, trees, pollen, mist, fire, firebrands, Flow dust, cloth, hair,
water (sea wind, mist, falls), vehicles, lightning.

### Contact bodies (`WorldContact`; producers: every moving body)

| Member | Unit | Guarantee |
| --- | --- | --- |
| group `world_contact` | | Every CharacterBody3D, RigidBody3D, PhysicalBone3D (project setting `physics/3d/world_contact/auto_join`) and vehicle wheel joins it; meta `world_contact_exclude` stays out |
| `describe(node)` | Body | Centre, radius, half height, shape (round, box, wheel), mass on the ground, contact area, velocity; one reader for every consumer (metas `trample_radius`, `touch_radius`, `ground_*`, `snow_*`, `deform_wheel_*`, else the first collision shape) |
| meta `ground_self_pressing` | | The body ruts the ground its own way (car wheels): the generic ground press skips it |
| walkers | | Every CharacterBody3D is a walker (`describe(node).walker`; meta `world_contact_walker` true or false overrides). The ground, snow, sand and mud never press a walker's body shape: they press its soles one step at a time with `WorldWalkerSteps` (modules/world/world_walker_steps.h: step 0.41 of stature, feet 0.18 m apart, sole 0.27 x 0.10 m, the full body weight on the landing foot: single support carries it most of the stride, heel strike about 1.2 body weights), unless meta `world_contact_feet` says its feet are contact bodies of their own (then they skip the walker). Grass, plants, branches, water ripples and wet tracks still feel its shape. With meta `world_contact_feet` the walker's steps are the footfalls its FootPlacementModifier3D publishes to `WorldFootfalls` (modules/world/world_walker_steps.h: where the animated feet really planted, each read once per deformer); feet that are contact bodies of their own publish nothing and the walker presses nothing |

Consumers: ground, snow, grass, plants, trees, pollen, water. Each reads the group once per step; a body in two
groups counts once.

### Ground (`WorldGround`; producer `GroundSurface3D`)

Built 18 Nov (mud thread; sand adds its own reads on top). `WorldContracts::ground()` in C++,
`WorldContracts.get_ground()` in scripts; `set_ground(stub)` for a test, where the stub's unset methods fall back to
the live ground.

| Member | Unit | Default |
| --- | --- | --- |
| `height_at(pos)` | m, the deformed surface | the first physics surface under the point, else -INF |
| `known_height_at(pos)` | m, the deformed surface | NaN: only the producer (or a stub) answers, never the collider fallback (whose ray from 1000 m up finds roofs and upper floors). Reader: FootPlacementModifier3D, which probes its own short ray otherwise |
| `soil_at(pos)` | soft, cohesion kPa, friction angle degrees, stickiness 0..1 | firm (soft false) |
| `standing_water_at(pos)` | m | 0 |
| `ice_at(pos)` | (thickness m, broken share) | 0 |
| `frost_at(pos)` | (thawed top m, frost depth m, weakening 0..1) | 0 |
| `dent_at(pos)`, `rim_at(pos)` | m | 0 |
| `runoff_at(pos)` | (depth m, speed m/s) | 0 |
| `add_runoff_load(pos, mineral_kg, ash_kg)` | kg since the caller's last call | dropped with no runoff producer | Loose material put on the runoff there; the catchment carries it down its D8 path into `WorldWater.add_sediment` where the flow reaches a river or lake. A separate producer slot (`WorldRunoffProvider`, `WorldContracts::register_runoff`; WeatherRunoff3D), so the near ground need not implement it. `has_runoff()`. Callers: burnt ground's ash (PhysX), soil erosion |
| `mud_depth_at(pos)` | m of slurry | 0 |
| `needle_ice_at(pos)` | (height m, crumbs 0..1) | 0 |
| `rut_guidance_at(contact, lateral, half_width)` | (cross slope along lateral, wall m on -lateral, wall m on +lateral) | 0 |
| `sand_at(pos)` | loose sand's share of the top, 0..1 | 0 |
| `ripple_at(pos)` | wind ripples' height about their mean, m | 0 |
| `blown_sand_at(pos)` | share of the sand the wind moves there now (dry, out of shelter), 0..1 | 0 |
| `track_mud(pos, radius, depth, wet, print)` | m of film in; returns m3 laid | 0 laid with no provider | Clay a body carries pressed onto the ground; print x 1 tyre, 2 sole (0 a thrown lump), y yaw, z w length and width. Callers: WeatherMap3D wet tracks (round 7) |
| `coarse_cover_at(pos)` | share of the ground 0..1: (pebbles, gravel, fine grains) | 0 | The stone fields' cover maps (RockField3D, a separate `WorldCoverProvider` slot, any number of fields, the largest answers). Reader: GroundSurface3D sand (a gravel lag armours the sand: blown share and ripples x 1 - smoothstep(0.1, 0.35, pebble + gravel); Bagnold 1941, Sharp 1963) |
| `albedo_at(pos)` | linear rgb; a: share known (1 a ground colour answers, the snow's cover alone past it, 0 nothing) | (0, 0, 0, 0) | The ground as drawn, a few metres' mean: TerrainMaterial3D's layer colours weighed as its shader weighs them (generator geology and slope, no texture detail; a separate `WorldGroundColorProvider` slot, registered by `use_generator`), wet by the weather's surface wetness (x mix(1, 0.2, porosity), Lagarde 2013), under the snow (WorldSnow.albedo_at by the materials' level-ground cover). Reader: PhysXFlow3D `ground_from_world` (the light the ground sends up into gas). Plant cover (21 Nov): a `WorldPlantColorProvider` slot (`contract_plant_albedo_at`: rgb the plants' far colour, a the share of ground they hide, < 0 past the producer); GrassField3D (the ground field: its far colour over the ground map's sward cover) and VegetationField3D (its far map, colour and cover) register, each laid over the ground colour in turn, leaves not darkened by rain |
| `relief_at(pos)` | x m to add to the heightfield's height, y share 0..1 | (0, 0) | The drawn ground over the heightfield (22 Nov, with terrain): a `WorldReliefProvider` slot (`contract_relief_at`, x NaN past the producer; the first that knows the point answers). Landscape3D's cliff relief (50 to 62 degrees) and bank relief (40 to 50) push points along the slope's horizontal normal by d, analytic from the heights alone (no LOD state, the stitch weight ignored), so a placer at fixed xz adds about d tan(slope). GPU placers: globals `terrain_relief_map` (RG half, R m, G share) over `terrain_relief_rect`. Provider: Landscape3D (terrain fills it with the bank relief). Readers to come: VegetationField3D, rock scatter, GrassField3D and ground detail (the map), GroundSurface3D's base height, Landscape3D's own collider on its finest chunks. `get_cliff_point` stays for things laid on the face itself (falls) |
| pressing | | through the `world_contact` group |

The ground also publishes a shader global, `ground_wet_map` (GroundSurface3D; drawn by `material.cpp`, the path
tracer's raygen and GrassField3D). Its last row tags the blocks present: texel k carries w = 2.5 + k for k 0..6
(0 the fine lattice, 1 the far one, 2 cracks, 3 puddle ice, 4 mud on plants, 5 fresh deposits with their colour,
6 salt crust). Blocks are stacked in that order and only tagged ones exist, so a reader that finds block N must count
every tag below it (all seven today), not stop at the ones it reads; a writer adding a block takes the next texel and
updates every reader's count. `ground_wet_blocks()` in material.cpp is the reference.

Consumers: vehicles, snow, grass (ruts tear the sward), fire (fuel on bare ground), water (wet sand), ground mud on
legs. Moving the vehicle's direct GroundSurface3D calls onto it is the next step (they also need the richer
terramechanics and pressing calls, which stay on the producer for now).

### Snow (`WorldSnow`; producers `SnowCover3D`, `SnowSurface3D`)

| Member | Unit | Default |
| --- | --- | --- |
| `depth_at(pos)` | m | 0 |
| `swe_at(pos)` | mm | 0 |
| `density_at(pos)`, `wetness_at(pos)`, `crust_strength_at(pos)` | kg/m3, 0..1, kPa | 0 |
| `surface_height_at(pos)` | m | ground height |
| `runoff_at(pos)` | mm/h | 0 |
| `canopy_load_at(pos)` | kg/m2 | 0 |
| `canopy_capacity_at(pos)` | kg/m2 | 0 |
| `shake_canopy(pos, radius, share)` | kg moved (the share of the held snow in the radius drops onto the pack below as fresh snow, mass kept; trees call it when a crown is jolted) | no-op, 0 |
| `lake_ice_at(pos)` | (m, white share) | (0, 0) |
| `avalanche_pressure_at(pos)`, `avalanche_peak_pressure_at(pos)` | Pa (dense flow, else powder cloud; peak so far) | 0 |
| `add_impurity(pos, radius, mg_per_m2)`, `impurity_at(pos)` | mg/m2 black carbon equivalent (dust 0.013 of its mass) | no-op, 0 |
| `albedo_at(pos)` | broadband albedo of the surface (aged, less impurities) | 0.8 where the producer does not say; 0 with no snow system |
| `grip_at(pos)` | tyre-road friction: loose 0.3, packed 0.25, polished to ice 0.05-0.15 (SnowCover3D.get_grip_at: traffic packing and glaze, ice by air and wetness) | -1 bare or not known (PhysXVehicle3D then estimates from density, wetness and crust) |
| shader globals `snow_cover`, `snow_rect`, `snow_depth` | | |

Consumers: ground, plants (burial), trees (load), vehicles (grip, ruts), cloth and hair, weather (runoff into the
surface water).

### Water (`WorldWater`; producers `PhysXWaterSurface3D` (sea, lakes, pools), `PhysXRiver3D`, `PhysXLiveWater3D`, `TerrainDataMap3D` (baked lakes and streams), `GroundSurface3D` (standing water), `PhysXWaterfalls3D` (inside the falling sheets and columns, above where they land: thin, fast water), `CaveNetwork3D` (the sea surging into sea caves))

Every producer is live at once and answers only where it really has water: the sea where its depth over the seabed
is above 0, a river inside its ribbon, live water and pools in cells with depth, the terrain map where its baked
water depth is above 5 mm, the ground where water stands over 2 mm. Of the producers that answer, the point reads
the surface nearest above it, else the nearest below it, so a cave stream, a rimstone pool or a pool in a hollow
below the sea's level reads its own water, and a body above the water reads the water under it.

| Member | Unit | Default | Guarantee |
| --- | --- | --- | --- |
| `height_at(pos)` | m | -INF (no water) | The rule above |
| `depth_at(pos)` | m | 0 | How far the point lies under that surface |
| `flow_at(pos)` | m/s, Vector3 | 0 | From the producer that answered `height_at` |
| `wake_depth_at(pos)` | m | 0 | |
| `disturb(owner, pos, radius, strength)`, `clear(owner)`, `impulse(pos, radius, strength)` | | no-op | Sent to every producer; each acts only where it has water |
| `sediment_at(pos)` | kg/m3 (x mineral, y ash and char) | (0, 0) | Suspended load of the water that answers; river and lake shading cloud and darken by it |
| `breaking_at(pos)` | m | 0 | Height of the waves breaking: the broken waves in a surf zone (about 0.78 of the depth), whitecap cover times wave height on open water; the largest any producer reports |
| `add_sediment(pos, mineral_kg_s, ash_kg_s)` | kg/s | dropped with no water | A load entering the water that answers there (runoff off burnt or bare ground, banks, slides); it carries it downstream |
| `high_water_at(pos)` | Vector4: x the last flood's highest surface (m, world), y days since that peak, z w the peak flow's direction (unit x, z; 0 unknown) | (-INF, -1, 0, 0) | Producers keep their peak stage: PhysXRiver3D per section and PhysXWaterSurface3D lakes (level_from_flows; the sea and fixed lakes: the storm waves' 2% run-up, Stockdon 2006), the median annual flood (flood_peak_ratio x base flow, on flood_peak_day) or a higher storm in the last year (water.md "High-water marks"); the highest mark answers; the sea keeps none. Readers: vegetation wrack lines, GrassField3D flood wash |

Tests: `WorldContracts.set_water(stub)` replaces the whole contract; `WorldContracts.add_water_stub(stub)` adds a
script producer beside the real ones (a pool or a sea for a buoyancy bench without one).

Consumers: buoyancy, bodies in world_contact, plants (lean with the current), cloth (wading wetness), mist, ground
(wet shore), snow (lake ice).

### Canopy and crowns (`WorldCanopy`; producers `VegetationField3D`, `TreeWind3D`)

| Member | Unit | Default |
| --- | --- | --- |
| `crowns_near(pos, radius)` | list of (position, height, crown base, crown radius, conifer) | empty |
| `canopy_water_at(pos)` | mm | 0 |
| `trample_at(pos)` | Vector2, 0..1 | 0 |
| shader globals `grass_trample_map`, `grass_trample_rect` | | |

Consumers: fire (crown fire), lightning (attachment), weather (shelter), snow (interception), rain (drip).

### Fire (`WorldFire`; producer `PhysXFireSpread3D`, every live one)

| Member | Unit | Default | Guarantee |
| --- | --- | --- | --- |
| `heat_at(pos)` | W/m2 | 0 | The most heat release of any fire over the point, now |
| `burnt_at(pos)` | 0..1 | 0 | |
| `wind_at(pos)` | m/s, horizontal | 0 | The fires' indraft near the ground, summed over fires; adds to the weather's wind |
| `stem_char_at(pos)` | m | 0 | Char a stem foot there took (bark and wood), the most of any fire; trees weaken by it |
| `burn_age_at(pos)` | years (game time) | -1 (never burnt) | Since the ground last burnt, the most recent of any producer; vegetation's regrowth stage |
| `water_repellency_at(pos)` | 0..1 | 0 | Burnt soil shedding rain (fades over 1-2 game years); the ground cuts its infiltration by up to 0.9 |
| `burn_changed(area)`, `get_burn_generation()`, `burn_changes_since(gen, &area)` (scripts: `get_burn_changes_since(gen)`) | Rect2 in x, z (m) | generation 0 | Change log for `burn_age_at`: producers report where ages changed (`WorldContracts::fire_burn_changed(area)` reaches the built-in contract and any stub); readers keep the generation they read at and refresh only the merged area. The log keeps 64 reports; false: read everything again |
| `smoke_sources()` | (x, y, z, kg/s) | empty | Every fire's smoke particulate (PM2.5) per second of its own time; the weather carries it as a smoke layer (haze, sun, cooler day) |
| `plumes()` | (x, y, z, W) | empty | Every fire's convection column: its base and convective heat; the weather makes fire clouds from them |
| `crown_scorch_at(pos)` | m | 0 | Height crowns were killed to (lethal scorch, 1000 for a burnt crown), the most of any fire; trees die and stand as snags |
| shader globals `fire_wind_map`, `fire_wind_rect` | m/s | rect width 0 | The same indraft over the fire's area (RG: x, z), for grass |
| shader globals `fire_state_map`, `fire_char_rect` | | | burnt, glow, flame length, scorch height |
| shader global `fire_age_map` (over `fire_char_rect`) | years / 2 (R8) | 0 (never burnt) | Game years since the cell caught over 2, about 3-day steps; trees cast dead needles by it |

Producers: PhysXFireSpread3D (fires in play; `burn_age_at` in the weather's game time; `crown_scorch_at`), WorldBurnScar3D (an
authored old burn: a rect or polygon and `age_years`, modules/world; reports its old and new area on entering, moving and
leaving). Every producer of `burn_age_at` reports its changes with `fire_burn_changed`.

Tests: `WorldContracts.set_fire(stub)` (`_burn_age_at` in a stub), or WorldBurnScar3D nodes.

Consumers: weather (the surface film boils off under a fire), plants (char; grass leans into `fire_wind_map`), cloth
(`wind_at` adds to its wind), trees (TreeWind3D weakens stem feet by `stem_char_at`; trees killed by `crown_scorch_at` stand as snags that weaken by `burn_age_at`), snow (melt), water (steam), vegetation (VegetationField3D and GrassField3D regrowth by `burn_age_at`, refreshed through the change log).

### Stand age (`WorldStand`; kept by the contract)

Built 20 Nov for forests that age (trees.md 5aq). `WorldContracts::stand()` in C++, `WorldContracts.get_stand()` in
scripts; `set_stand(stub)` for a test.

| Member | Unit | Default |
| --- | --- | --- |
| `stand_age_at(pos)` | years since the last stand-replacing disturbance (world xz) | -1 (old growth) |
| `disturbance_at(pos)` | int: 0 none, 1 fire, 2 wind, 3 beetle, 4 beaver (pond drained; years since), 5 rooting (boar; field layer only, left out here: `rooting_age_at`), 6 avalanche (SnowAvalanche3D `stand_damage`; years since) (new kinds appended only) | 0 |
| `add_disturbance(center, radius, kind, age_years)`, `set_disturbance_age(id, years)`, `remove_disturbance(id)`, `clear_disturbances()` | a disc, years ago; returns an id | |
| `strike_age_at(pos)` | years since the youngest lightning strike within 3 m of a trunk at pos (xz) | -1 (none) |
| `add_strike(pos, age_years)`, `clear_strikes()`, `get_strike_count()`, `get_strikes_in(rect, out)` (C++: (x, z, age) copies touching rect, taken on the main thread for worker placement; stubs' `_strike_age_at` has no list) | the crown attachment point, years ago; up to 4096, oldest dropped | |
| `add_disturbances(centers, radius, kind, age)` | write: many discs of one kind in one batch, earlier discs of that kind they cover replaced | |
| `rooting_age_at(pos)` | fractional years since the youngest boar rooting disc (DISTURBANCE_ROOTING) | -1 (none) |
| `set_trails(Array)`, `get_trails()` | the worn-path network: Dictionaries with points (world xz), width m, passes per year, kind | empty |
| `trail_at(pos)` | Vector2 (passes per year of the busiest trail, tread share 0..1) | (0, 0) |
| `browse_at(pos)` | deer browsing pressure 0..1: the strongest disc's, soft over its outer 20 % | 0 |
| `browse_reach_at(pos)` | m, that disc's browse line (red deer 1.8, fallow 1.6, roe 1.1) | 0 |
| `add_browse(center, radius, pressure, reach_m = 1.8)`, `set_browse(id, pressure)`, `remove_browse(id)`, `clear_browse()` | a disc; returns an id; changes go through `stand_changed` | |
| `advance_years(years)` | ages every event and strike added here (fire ages through its producers) | |
| signal `stand_changed(area)` (raised by `notify_stand_changed(area)`), `get_stand_generation()`, `stand_changes_since(gen, area)` / `get_stand_changes_since(gen)` | world xz Rect2; as WorldFire's burn changes, which are forwarded here | |

The youngest disturbance at a point wins. Fire comes from `WorldFire.burn_age_at`, stand-replacing unless
`crown_scorch_at` is between 0 and 5 m (a surface fire); an authored burn scar (no scorch on record) counts. Wind and
beetle kills are events the trees report: TreeWind3D for a storm's stand-replacing throws, VegetationField3D for
a placed windthrow or beetle stand (species meta `stand_disturbance`; trees.md 5aq). No stage edges here: each species' own age ranges set them. Strikes come from WeatherLightning3D (`record_tree_strikes`, on), one per canopy strike (20 Nov). Readers:
vegetation (stand age and disturbance rules, struck-tree variants by `strike_age_at` and mesh meta `tree_lightning_years`), trees (succession). Browse (20 Nov): vegetation RULE_BROWSE 31, trees' browsed variants by pressure.

## Testing

- Each system's bench runs alone against stubs: `docs/bench/<system>` sets a GDScript stub for each contract it
  consumes (a still, 10 C, dry weather; flat firm ground; no snow) through `WorldContracts.set_*()`, so its numbers do
  not move when another system changes.
- `docs/bench/links --test` runs the real producers together and checks the links listed in world-links.md.
- A contract test per contract (`docs/bench/links --test=contracts`) checks each producer against its table:
  units, defaults with the producer absent, and guarantees.

## Migration

Today systems reach into each other through `X::get_active()`, `#include "modules/x/..."` under
`#ifdef MODULE_X_ENABLED`, `ClassDB` names and shader globals. Cross-module includes found (18 Nov): PhysX → weather
(15 files), vegetation → weather (8), vegetation → terrain data map (5), snow → weather (4), rocks → terrain
generator (3), PhysX → ground (3), snow → ground deform (3), and about 15 single ones. The order:

1. `modules/world` with the registry, the weather and contact contracts, and stubs. Producers register. Done 18 Nov
   (weather, water, contacts).
2. Weather consumers move to `WorldContracts::weather()`, module by module. Done 18 Nov: PhysX (fire, firebrands,
   burnables, cloth, hair, wetness, vehicles, waterfalls, cave mist, rock dust), rockfall, ground (all reads; no
   longer depends on the weather module), snow (point reads: air with its own lapse rate from the ground under the
   point, snowfall, canopy, icicles, falling and blowing snow), vegetation (grass season, mist, pollen, leaf fall).
   Kept on the producer as its richer API: snow's whole-map snapshot and its writes into the weather (precipitation
   extinction, melt water), the cornice's cell sampling, the tree wind solver's gust parts and waves, the wind
   shader code (static), the placement skew. A `set_weather(stub)` script stub counts as a provider.
3. The contact reader replaces the copies of the body-size code: done 18 Nov for grass, the plants' trample field,
   pollen and water (`WorldContracts::body_extent`); the ground keeps its own reader (mass, wheels) until mud and
   sand move it onto `describe_body`.
4. Ground, snow, water, canopy and fire contracts, then their consumers.
5. Each bench gets its stubs.
