extends Node3D
# World links bench (docs/ideas/world-links.md): checks, in one scene, that the world's systems read each other
# through their shared sources. Each check prints PASS or FAIL with its numbers; a link whose system is not in the
# build prints SKIP. Exits 1 on any FAIL.
#
#   godot --path docs/bench/links --headless -- --test
#   godot --path docs/bench/links -- --frost=out.png [--frost-off]   grass, a fern, a rock and TerrainMaterial3D ground
#   godot --path docs/bench/links -- --snowpress=out.png [--snow-off]   grass, a crop strip and ferns under a settled
#             snowpack (pressed flat and buried), or the same day with no snow
#   godot --path docs/bench/links -- --current=out.png [--current-off]   grass and rushes in a shallow stream running
#             left to right, laid over by its current, or the same stream still
#   godot --path docs/bench/links -- --shimmer=out.png [--shimmer-off] [--pt] [--clear] [--frames=N]   a fire in front
#             of a striped wall, its heat shimmer on or off (--clear: the gas drawn invisible, only the bending);
#             --clip=dir saves every frame after the warm-up; --turbulence=x overrides heat_shimmer_turbulence
#   godot --path docs/bench/links -- --wall-rain=out.png [--rain-off] [--pt]   a block in a wind-driven downpour, its
#             windward wall running with streaks and its lee wall drier, or the same block dry
#   godot --path docs/bench/links -- --curtains=out.png [--curtains-off] [--pt]   a downpour's haze across a row of dark
#             blocks, in curtains carried by the wind, or even (rain_curtains off)
#   godot --path docs/bench/links -- --spray=out.png [--spray-off] [--spray-top] [--spray-nodrops] [--pt]   tall grass on a
#             slope in a windy downpour, from eye height or above, drops hidden to see the spray alone,
#             with or without the rain's splash spray
#   godot --path docs/bench/links -- --near-ground=out.png [--near-off] [--pt]   a grey block on a snowfield, its shaded
#             wall lit from below by the snow through the sky's lower hemisphere (WorldGround.albedo_at), or the fixed far albedo
#   godot --path docs/bench/links -- --cutout=out.png [--cutout-off] [--pt]   a figure behind a wall and under a roof seen
#             from a high camera, the camera cut-out opening a hole to it, or none
#             after a clear night at -2 C (hoarfrost), or the same night with dew_and_frost off
#
# Links checked:
#   air       no clock and no climate: the air is the settings, exactly
#             the day's cycle: dawn coldest, afternoon warmest, the day's mean kept, humidity up at night
#             the season: a winter day colder than a summer one, from the climate
#             clouds narrow the day's range
#   water     rain fills the surface film and puddles; the cold turns rain to snow
#             the sun dries puddles faster than the shade of a canopy and than the night
#   dew       a clear calm night wets open ground with dew, and frosts it below freezing; clouds and a canopy keep it
#             dry; the morning sun melts the frost
#   glaze     a warm nose aloft over -3 C air: the snow melts aloft and lands as freezing rain (rain_share_at
#             through the contract too), glazing twigs as Jones's (1998) model says; a deep cold layer refreezes it
#             to pellets (Bourgouin 2000); a thaw takes the ice off; the ice-storm knob holds a glaze
#   lightning a tall mast takes the strike meant for the ground beside it; striking distance on IEC 62305
#   fire      a long continuing current lights dry fuel, not wet (PhysX)
#   contact   a body in world_contact flattens grass without being in grass_trample, and herbs where there is no grass
#   lee       a wall and a moving prop (get_wind_obstacles) shelter the wind behind them; snow drifts into a wall's
#             lee and blows off its top, the ground past the drift swept; a moved prop takes its lee along
#   fog       a forest on ground standing in the cloud combs the fog out: it drips, wets the ground under it,
#             feeds the runoff; open ground gets little; none under the cloud base
#   spray     an onshore gale off a surf wets the first tens of metres of the shore and salts it for hundreds;
#             none offshore or calm; rain washes the salt off; a cliff face takes the spray, its top stays drier
#   tracks    a body wading out of a stream leaves wet prints fading over a dozen strides, drips where it
#             stands, and the prints dry with the weather
#   mud       a body out of mud prints its clay on firm ground, less each step
#   stand     stand age: youngest stand-replacing disturbance (fire, wind, beetle), change hook
#   walker    every CharacterBody3D is a walker: deformers press its soles, not its capsule
#   salt      a storm's sea salt melts a thin snowpack at -2 C, the unsalted snow beside stays
#   contracts the water contract picks the right water where several overlap (a pool in a hollow below the sea's
#             level, a body above the water); with no producer it answers -INF; the weather's defaults

# Stub producers for the water contract: a sea at 0 m everywhere, and a pool at -5 m over x < 0.
# A stream 30 cm deep over x < 0, running +z at 0.4 m/s.
class StreamStub extends WorldWater:
	func _height_at(p: Vector3) -> float:
		return 0.3 if p.x < 0.0 else -INF

	func _flow_at(p: Vector3) -> Vector3:
		return Vector3(0, 0, 0.4) if p.x < 0.0 else Vector3.ZERO


class SeaStub extends WorldWater:
	func _height_at(_p: Vector3) -> float:
		return 0.0


# A pond 1 m deep over x < 0 holding what flows into it: 1000 m3, so 1 kg/s for 1 s is 1 g/L.
class SiltPondStub extends WorldWater:
	var load := Vector2()

	func _height_at(p: Vector3) -> float:
		return 1.0 if p.x < 0.0 else -INF

	func _add_sediment(_p: Vector3, mineral: float, ash: float) -> void:
		load += Vector2(mineral, ash) / 1000.0

	func _add_sediment_mass(_p: Vector3, mineral: float, ash: float) -> void:
		load += Vector2(mineral, ash) / 1000.0

	func _sediment_at(_p: Vector3) -> Vector2:
		return load


# A sea at 0 m over x < 0: a surf zone of 1 m breakers over its last 40 m, whitecaps (cover times height) beyond.
class SurfStub extends WorldWater:
	func _height_at(p: Vector3) -> float:
		return 0.0 if p.x < 0.0 else -INF

	func _breaking_at(p: Vector3) -> float:
		if p.x >= 0.0:
			return 0.0
		return 1.0 if p.x > -40.0 else 0.03


# The shore under it: a 5 m deep seabed, then a beach rising 2 in 100; with cliff, a 25 m cliff 60 m inland.
class ShoreGround extends WorldGround:
	var cliff := false

	func _height_at(p: Vector3) -> float:
		if p.x < 0.0:
			return -5.0
		return p.x * 0.02 + (25.0 if cliff and p.x > 60.0 else 0.0)


# A weather stub laying sea salt over x < 0 (g/m2), nothing beyond; the rest of the weather from the map.
class SaltWeather extends WorldWeather:
	var salt := 60.0

	func _salt_at(p: Vector3) -> float:
		return salt if p.x < 0.0 else 0.0


# Mud over x < 0, firm ground beyond, recording the mud prints pressed onto it.
class MudGround extends WorldGround:
	var prints := []

	func _height_at(_p: Vector3) -> float:
		return 0.0

	func _mud_depth_at(p: Vector3) -> float:
		return 0.2 if p.x < 0.0 else 0.0

	func _track_mud(p: Vector3, radius: float, depth: float, wet: float, print: Vector4) -> float:
		prints.append(Vector4(p.x, p.z, depth, print.x))
		return PI * radius * radius * depth

# A ground stub taking runoff loads.
class RunoffStub extends WorldGround:
	var ash := 0.0

	func _add_runoff_load(_p: Vector3, _mineral: float, a: float) -> void:
		ash += a


class PoolStub extends WorldWater:
	func _height_at(p: Vector3) -> float:
		return -5.0 if p.x < 0.0 else -INF

	func _flow_at(_p: Vector3) -> Vector3:
		return Vector3(0.5, 0, 0)


# Packed snow 10 cm deep over x > 0.
# Red ground everywhere, for the gas's ground colour.
class RedGround extends WorldGround:
	func _albedo_at(_p: Vector3) -> Color:
		return Color(0.4, 0.1, 0.05, 1.0)


# Soaked ground everywhere.
class SoakedStub extends WorldWeather:
	func _surface_wetness_at(_p: Vector3) -> float:
		return 1.0


# Half a metre of aged snow (albedo 0.7) over x > 0.
class DeepSnowStub extends WorldSnow:
	func _depth_at(p: Vector3) -> float:
		return 0.5 if p.x > 0.0 else 0.0

	func _density_at(_p: Vector3) -> float:
		return 300.0

	func _albedo_at(_p: Vector3) -> float:
		return 0.7


class SnowStub extends WorldSnow:
	func _depth_at(p: Vector3) -> float:
		return 0.1 if p.x > 0.0 else 0.0

	func _density_at(_p: Vector3) -> float:
		return 350.0


# A pond 0.5 m deep over 10 < x < 30, its surface water running +x at 0.5 m/s; snow of a set depth over
# -30 < x < -10.
class LeafPondStub extends WorldWater:
	func _height_at(p: Vector3) -> float:
		return 0.5 if p.x > 10.0 and p.x < 30.0 else -INF

	func _flow_at(p: Vector3) -> Vector3:
		return Vector3(0.5, 0, 0) if p.x > 10.0 and p.x < 30.0 else Vector3.ZERO


class LeafSnowStub extends WorldSnow:
	var depth := 0.2

	func _depth_at(p: Vector3) -> float:
		return depth if p.x > -30.0 and p.x < -10.0 else 0.0


# A flood 0.3 m deep over x < 0 carrying 5 kg/m3 of silt and 1 of ash: still over -6 < x < 0, a 1 m/s current
# beyond.
class FloodStub extends WorldWater:
	func _height_at(p: Vector3) -> float:
		return 0.3 if p.x < 0.0 else -INF

	func _flow_at(p: Vector3) -> Vector3:
		return Vector3(0, 0, 1.0) if p.x < -6.0 else Vector3.ZERO

	func _sediment_at(p: Vector3) -> Vector2:
		return Vector2(5.0, 1.0) if p.x < 0.0 else Vector2.ZERO


# Ground burnt a year ago over x < -10 (no fire burning now).
class BurntStub extends WorldFire:
	func _burn_age_at(p: Vector3) -> float:
		return 1.0 if p.x < -10.0 else -1.0


# A fire stub: 50 kW/m2 burning over x > 0.
# Stand age: an old crown fire for x < 0, a surface fire (low scorch) for x > 20.
class StandFireStub extends WorldFire:
	func _burn_age_at(p: Vector3) -> float:
		return 30.0 if p.x < 0.0 or p.x > 20.0 else -1.0
	func _crown_scorch_at(p: Vector3) -> float:
		return 2.0 if p.x > 20.0 else 0.0


class FireStub extends WorldFire:
	func _heat_at(p: Vector3) -> float:
		return 50000.0 if p.x > 0.0 else 0.0


var fails := 0
var passes := 0
var skips := 0


func _check(name: String, ok: bool, detail: String = "") -> void:
	if ok:
		passes += 1
		print("PASS %s  %s" % [name, detail])
	else:
		fails += 1
		print("FAIL %s  %s" % [name, detail])


func _skip(name: String, why: String) -> void:
	skips += 1
	print("SKIP %s  %s" % [name, why])


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--salt="):
			await _salt_view(a.substr(7), not OS.get_cmdline_user_args().has("--salt-off"), OS.get_cmdline_user_args().has("--pt"))
			get_tree().quit()
			return
		if a.begins_with("--valley-fog="):
			await _valley_fog_view(a.substr(13), OS.get_cmdline_user_args().has("--fog-off"), OS.get_cmdline_user_args().has("--pt"))
			get_tree().quit()
			return
		if a.begins_with("--near-ground="):
			await _near_ground_view(a.substr(14), OS.get_cmdline_user_args().has("--near-off"), OS.get_cmdline_user_args().has("--pt"))
			get_tree().quit()
			return
		if a.begins_with("--cutout="):
			await _cutout_view(a.substr(9), OS.get_cmdline_user_args().has("--cutout-off"), OS.get_cmdline_user_args().has("--pt"))
			get_tree().quit()
			return
		if a.begins_with("--spray="):
			await _spray_view(a.substr(8), OS.get_cmdline_user_args().has("--spray-off"), OS.get_cmdline_user_args().has("--pt"))
			get_tree().quit()
			return
		if a.begins_with("--curtains="):
			await _curtain_view(a.substr(11), OS.get_cmdline_user_args().has("--curtains-off"), OS.get_cmdline_user_args().has("--pt"))
			get_tree().quit()
			return
		if a.begins_with("--wall-rain="):
			await _wall_rain_view(a.substr(12), OS.get_cmdline_user_args().has("--rain-off"), OS.get_cmdline_user_args().has("--pt"))
			get_tree().quit()
			return
		if a.begins_with("--rime="):
			await _rime_view(a.substr(7), OS.get_cmdline_user_args().has("--rime-off"), OS.get_cmdline_user_args().has("--pt"))
			get_tree().quit()
			return
		if a.begins_with("--frost="):
			await _frost_view(a.substr(8), OS.get_cmdline_user_args().has("--frost-off"))
			get_tree().quit()
			return
		if a.begins_with("--snowpress="):
			await _snow_press_view(a.substr(12), OS.get_cmdline_user_args().has("--snow-off"), OS.get_cmdline_user_args().has("--pt"), OS.get_cmdline_user_args().has("--snow-wind"))
			get_tree().quit()
			return
		if a.begins_with("--current="):
			await _current_view(a.substr(10), OS.get_cmdline_user_args().has("--current-off"))
			get_tree().quit()
			return
		if a.begins_with("--shimmer="):
			await _shimmer_view(a.substr(10))
			get_tree().quit()
			return
	if not ClassDB.class_exists("WeatherMap3D"):
		push_error("This build has no weather module.")
		get_tree().quit(1)
		return
	var cam := Camera3D.new()
	cam.position = Vector3(0, 3, 6)
	add_child(cam)
	cam.make_current()
	await _air_tests()
	await _water_tests()
	await _dew_tests()
	await _glaze_tests()
	await _lightning_tests()
	_fire_tests()
	await _contact_tests()
	await _snow_fire_tests()
	await _dirty_snow_tests()
	await _flood_ground_tests()
	await _lee_drift_tests()
	await _fog_drip_tests()
	await _sea_spray_tests()
	await _wet_track_tests()
	await _mud_track_tests()
	_walker_tests()
	_stand_tests()
	await _salt_snow_tests()
	await _leaf_kick_tests()
	await _leaf_surface_tests()
	await _washout_tests()
	_tyre_snow_tests()
	await _contract_tests()
	await _shimmer_tests()
	await _ground_color_tests()
	await _salt_bloom_tests()
	await _spray_sand_tests()
	await _orographic_tests()
	await _cold_pool_tests()
	await _drainage_tests()
	await _breeze_tests()
	await _high_water_tests()
	await _late_frost_tests()
	await _foehn_tests()
	await _valley_wind_tests()
	await _flow_smoke_tests()
	await _rime_tests()
	await _surface_rain_tests()
	await _wall_rain_tests()
	await _curtain_tests()
	await _cutout_tests()
	await _near_ground_tests()
	await _spray_tests()
	_eddy_tests()
	await _boundary_layer_tests()
	await _net_radiation_tests()
	await _streaming_source_tests()
	await _snow_roughness_tests()
	await _shadow_budget_tests()
	await _flicker_tests()
	await _relief_contract_tests()
	print("links: %d passed, %d failed, %d skipped" % [passes, fails, skips])
	print("LINKS_RESULT ", "PASS" if fails == 0 else "FAIL")
	get_tree().quit(1 if fails > 0 else 0)


func _new_map() -> Node3D:
	var m: Node3D = ClassDB.instantiate("WeatherMap3D")
	m.extent = 1024.0
	m.resolution = 64
	m.wind_speed = 2.0
	m.cloud_cover = 0.0
	m.cloud_variation = 0.0
	m.transition_time = 0.0
	add_child(m)
	return m


func _new_clock(month: int, hour: float) -> Node:
	var c: Node = ClassDB.instantiate("SkyClock")
	c.latitude = 46.0
	c.longitude = 0.0
	c.utc_offset = 0.0
	c.month = month
	c.day = 15
	c.time_of_day = hour
	c.time_scale = 0.0
	add_child(c)
	return c


func _air_at(m: Node3D, c: Node, hour: float) -> Vector2:
	c.time_of_day = hour
	m.snap_to_settings()
	return Vector2(m.get_air_temperature(), m.get_air_humidity())


func _air_tests() -> void:
	# No clock, no climate: exactly the settings, as before.
	var m := _new_map()
	m.temperature = 12.5
	m.humidity = 0.63
	m.snap_to_settings()
	await get_tree().physics_frame
	_check("air: settings without clock or climate", m.get_air_temperature() == 12.5 and is_equal_approx(m.get_air_humidity(), 0.63), "%.3f C, %.3f" % [m.get_air_temperature(), m.get_air_humidity()])

	# The day's cycle.
	var c := _new_clock(7, 12.0)
	m.sky_clock = m.get_path_to(c)
	m.humidity = 0.6
	await get_tree().physics_frame
	var sum := 0.0
	var lo := Vector2(1e9, 0)
	var hi := Vector2(-1e9, 0)
	var lo_h := 0.0
	var hi_h := 0.0
	for i in 48:
		var h := (i + 0.5) * 0.5
		var a := _air_at(m, c, h)
		sum += a.x
		if a.x < lo.x:
			lo = a
			lo_h = h
		if a.x > hi.x:
			hi = a
			hi_h = h
	var mean := sum / 48.0
	_check("air: coldest near dawn", lo_h >= 3.0 and lo_h <= 6.5, "min %.1f C at %.1f h" % [lo.x, lo_h])
	_check("air: warmest in the afternoon", hi_h >= 13.0 and hi_h <= 16.5, "max %.1f C at %.1f h" % [hi.x, hi_h])
	_check("air: range about daily_temperature_range", absf((hi.x - lo.x) - m.daily_temperature_range) < 1.5, "%.1f K against %.1f" % [hi.x - lo.x, m.daily_temperature_range])
	_check("air: the day's mean kept", absf(mean - 12.5) < 0.2, "%.2f C against 12.5" % mean)
	_check("air: humidity up at night", lo.y > hi.y + 0.15, "%.2f at dawn, %.2f in the afternoon" % [lo.y, hi.y])
	var dew: float = m.get_air_dew_point()
	_check("air: dew point held through the day", absf(dew - (_dew(12.5, 0.6))) < 0.3, "%.2f C" % dew)
	m.cloud_cover = 1.0
	var overcast := _air_at(m, c, 15.0).x - _air_at(m, c, 5.0).x
	_check("air: overcast narrows the range", overcast < 0.7 * (hi.x - lo.x), "%.1f K overcast" % overcast)
	m.cloud_cover = 0.0

	# The season, from the climate.
	var clim := Resource.new()
	clim.set_script(load("res://climate.gd"))
	m.climate = clim
	c.month = 1
	var winter := _air_at(m, c, 12.0).x
	c.month = 7
	var summer := _air_at(m, c, 12.0).x
	_check("air: winter colder than summer from the climate", summer - winter > 15.0, "%.1f C in January, %.1f C in July" % [winter, summer])
	# Open water lags the season: on an autumn dawn it is warmer than the air (steam fog over lakes).
	c.month = 10
	var dawn := _air_at(m, c, 5.0).x
	var water: float = m.get_water_temperature()
	_check("air: autumn water warmer than the dawn air", water - dawn > 3.0, "water %.1f C, dawn air %.1f C" % [water, dawn])
	m.climate = null
	m.queue_free()
	c.queue_free()
	await get_tree().physics_frame


func _dew(t: float, rh: float) -> float:
	var g := log(rh) + 17.62 * t / (243.12 + t)
	return 243.12 * g / (17.62 - g)


func _water_tests() -> void:
	var m := _new_map()
	m.temperature = 15.0
	m.humidity = 0.7
	m.rain_rate = 5.0
	m.cloud_cover = 1.0
	m.snap_to_settings()
	await get_tree().physics_frame
	m.advance(3600.0)
	var p := Vector3(10, 0, 10)
	_check("water: rain fills the film and puddles", m.get_wetness_at(p) > 0.9 and m.get_puddle_at(p) > 0.5, "wetness %.2f, puddles %.2f mm" % [m.get_wetness_at(p), m.get_puddle_at(p)])
	_check("water: rain falls as snow in the cold", WeatherMap3D.rain_fraction(-5.0, 0.8) < 0.1 and WeatherMap3D.rain_fraction(8.0, 0.8) > 0.9, "")

	# Sun against shade against night: the same wet film under a summer noon sun, under a dense canopy, at night.
	m.rain_rate = 0.0
	m.cloud_cover = 0.0
	var c := _new_clock(7, 12.0)
	m.sky_clock = m.get_path_to(c)
	m.air_daily_cycle = false
	m.add_canopy(Vector2(-200, -200), 60.0, 20.0, 4.0)
	m.snap_to_settings()
	var sun_p := Vector3(200, 0, 200)
	var shade_p := Vector3(-200, 0, -200)
	var times := {}
	for case_name in ["noon", "night"]:
		c.time_of_day = 12.0 if case_name == "noon" else 0.0
		m.rain_rate = 5.0
		m.cloud_cover = 1.0
		m.snap_to_settings()
		m.advance(3600.0)
		m.rain_rate = 0.0
		m.cloud_cover = 0.0
		m.snap_to_settings()
		var t_sun := -1.0
		var t_shade := -1.0
		var hours := 0.0
		while hours < 72.0 and (t_sun < 0.0 or t_shade < 0.0):
			m.advance(600.0)
			hours += 600.0 / 3600.0
			if t_sun < 0.0 and m.get_wetness_at(sun_p) <= 0.05:
				t_sun = hours
			if t_shade < 0.0 and m.get_wetness_at(shade_p) <= 0.05:
				t_shade = hours
		times[case_name] = Vector2(t_sun, t_shade)
	var noon: Vector2 = times["noon"]
	var night: Vector2 = times["night"]
	print("  surface dry: noon sun %.1f h, noon shade %.1f h, night %.1f h" % [noon.x, noon.y, night.x])
	if m.sun_drying:
		_check("water: sun dries the surface before the shade", noon.x > 0.0 and (noon.y < 0.0 or noon.x < 0.8 * noon.y), "%.1f h against %.1f h" % [noon.x, noon.y])
		_check("water: the noon sun dries before the night", noon.x > 0.0 and (night.x < 0.0 or noon.x < 0.8 * night.x), "%.1f h against %.1f h" % [noon.x, night.x])
	m.queue_free()
	c.queue_free()
	await get_tree().physics_frame


func _lightning_tests() -> void:
	if not ClassDB.class_exists("WeatherLightning3D"):
		_skip("lightning", "no WeatherLightning3D")
		return
	_check("lightning: striking distance 10 I^0.65", absf(WeatherLightning3D.striking_distance(30.0) - 91.2) < 1.0, "%.1f m at 30 kA" % WeatherLightning3D.striking_distance(30.0))
	var m := _new_map()
	m.snap_to_settings()
	# Flat ground and a 40 m mast 30 m from where the flash comes down.
	var ground := StaticBody3D.new()
	var gs := CollisionShape3D.new()
	var gb := BoxShape3D.new()
	gb.size = Vector3(2000, 1, 2000)
	gs.shape = gb
	ground.add_child(gs)
	ground.position = Vector3(0, -0.5, 0)
	add_child(ground)
	var mast := StaticBody3D.new()
	var ms := CollisionShape3D.new()
	var mb := BoxShape3D.new()
	mb.size = Vector3(1, 40, 1)
	ms.shape = mb
	mast.add_child(ms)
	mast.position = Vector3(30, 20, 0)
	add_child(mast)
	var l: Node3D = ClassDB.instantiate("WeatherLightning3D")
	add_child(l)
	await get_tree().physics_frame
	await get_tree().physics_frame
	var hit: Vector3 = l.find_strike_point(Vector3(0, 0, 0), 30.0)
	_check("lightning: the mast takes the strike", absf(hit.x - 30.0) < 8.0 and hit.y > 35.0, "landed at %s" % hit)
	var far: Vector3 = l.find_strike_point(Vector3(-300, 0, 0), 30.0)
	_check("lightning: open ground far from the mast", far.y < 2.0 and far.x < -150.0, "landed at %s" % far)
	# A strike into a forest crown is kept by the stand for the struck tree's variant; one on open ground is not.
	var stn: WorldStand = WorldContracts.get_stand()
	stn.clear_strikes()
	m.add_canopy(Vector2(200, 200), 20.0, 20.0, 4.0)
	await get_tree().physics_frame
	m.rebake_shelter()
	l.thunder_enabled = false
	l.strike(Vector3(200, 0, 200), true)
	l.strike(Vector3(-300, 0, -300), true)
	var sa0 := stn.strike_age_at(Vector3(201.5, 0, 200))
	var sa_near := stn.strike_age_at(Vector3(205, 0, 200))
	var sa_open := stn.strike_age_at(Vector3(-300, 0, -300))
	var sg := stn.get_stand_generation()
	stn.advance_years(6.0)
	var sa6 := stn.strike_age_at(Vector3(201.5, 0, 200))
	var sch: Dictionary = stn.get_stand_changes_since(sg)
	stn.clear_strikes()
	_check("lightning: a crown strike is kept as the struck tree's age (trunks within 3 m), not the neighbours' or open ground's; it ages with the years", sa0 == 0.0 and sa_near < 0.0 and sa_open < 0.0 and sa6 == 6.0 and Rect2(sch["area"]).has_point(Vector2(200, 200)), "at the tree %.0f y, 5 m off %.0f, open ground %.0f, 6 y on %.0f; change %s" % [sa0, sa_near, sa_open, sa6, str(sch)])
	l.queue_free()
	mast.queue_free()
	ground.queue_free()
	m.queue_free()
	await get_tree().physics_frame


func _fire_tests() -> void:
	if not ClassDB.class_exists("PhysXFireSpread3D"):
		_skip("fire: lightning ignition", "no PhysX in this build")
		return
	var dry: float = ClassDB.class_call_static("PhysXFireSpread3D", "lightning_ignition_chance", 0.15, 0.05, 0.25)
	var wet: float = ClassDB.class_call_static("PhysXFireSpread3D", "lightning_ignition_chance", 0.15, 0.3, 0.25)
	var short: float = ClassDB.class_call_static("PhysXFireSpread3D", "lightning_ignition_chance", 0.01, 0.05, 0.25)
	_check("fire: a continuing current lights dry fuel, not wet or brief", dry > 0.3 and wet == 0.0 and short == 0.0, "dry %.2f, wet %.2f, no continuing current %.2f" % [dry, wet, short])


func _contact_tests() -> void:
	if not ClassDB.class_exists("GrassField3D"):
		_skip("contact", "no GrassField3D")
		return
	var g: Node3D = ClassDB.instantiate("GrassField3D")
	add_child(g)
	var body := Node3D.new()
	body.add_to_group("world_contact")
	body.set_meta("trample_radius", 0.5)
	add_child(body)
	for i in 30:
		body.position = Vector3(0.1 * i, 0.2, 0)
		await get_tree().process_frame
	var t: Vector2 = g.get_trample_at(Vector3(1.5, 0, 0))
	_check("contact: a world_contact body flattens grass", t.length() > 0.1, "bend %.2f" % t.length())
	# A stream's current lays the sward downstream where it runs, nothing on the dry bank.
	WorldContracts.clear_overrides()
	WorldContracts.add_water_stub(StreamStub.new())
	# The current is resampled every 0.25 s: wait in time, not frames (headless frames are far shorter).
	await get_tree().create_timer(0.6).timeout
	await get_tree().process_frame
	var wet: Vector2 = g.get_trample_at(Vector3(-4, 0, 3))
	var dry: Vector2 = g.get_trample_at(Vector3(4, 0, 3))
	_check("current: a stream lays grass downstream, not on the bank", wet.y > 0.5 and absf(wet.x) < 0.05 and dry.length() < 0.01, "bend (%.2f, %.2f) in the stream, %.2f on the bank" % [wet.x, wet.y, dry.length()])
	# The field walks 12 m along the stream: the ground it comes onto is bent at once, and at the right place.
	var walker := Camera3D.new()
	add_child(walker)
	walker.make_current()
	for i in 48:
		walker.position = Vector3(0.1 * (i % 3), 2.0, 0.25 * (i + 1))
		await get_tree().process_frame
	await get_tree().process_frame
	wet = g.get_trample_at(Vector3(-4, 0, 24))
	dry = g.get_trample_at(Vector3(4, 0, 24))
	var edge := 0.0
	for i in 24:
		var x := -11.0 + i
		edge = maxf(edge, absf(g.get_trample_at(Vector3(x, 0, 24)).y - g.get_trample_at(Vector3(x, 0, 3)).y))
	_check("current: a walking field bends the ground it comes onto", wet.y > 0.5 and absf(wet.x) < 0.05 and dry.length() < 0.01 and edge < 0.15, "bend (%.2f, %.2f) in the stream, %.2f on the bank, at most %.2f from the ground it held" % [wet.x, wet.y, dry.length(), edge])
	walker.queue_free()
	WorldContracts.clear_overrides()
	g.queue_free()
	await get_tree().process_frame
	# No grass: a VegetationField3D keeps the field the other plants read.
	if ClassDB.class_exists("VegetationField3D"):
		var v: Node3D = ClassDB.instantiate("VegetationField3D")
		v.populate_on_ready = false
		add_child(v)
		for i in 30:
			body.position = Vector3(0.1 * i, 0.2, 0)
			await get_tree().process_frame
		var tv: Vector2 = v.get_contact_trample_at(Vector3(1.5, 0, 0))
		_check("contact: plants bend under bodies where there is no grass", tv.length() > 0.1, "bend %.2f" % tv.length())
		v.queue_free()
	body.queue_free()


# Bodies kick up fallen leaves: a body walking through lying leaves throws them; one standing still does not.
func _leaf_kick_tests() -> void:
	if not ClassDB.class_exists("LeafFall3D"):
		_skip("leaves: bodies kick them up", "no LeafFall3D")
		return
	WorldContracts.clear_overrides()
	var lf: Node3D = ClassDB.instantiate("LeafFall3D")
	lf.auto_crowns = false
	add_child(lf)
	var q := QuadMesh.new()
	q.size = Vector2(0.06, 0.05)
	lf.add_kind(q, 0.06, 0.003, 0.0003, 0.5)
	for i in 12:
		lf.drop_leaf(Vector3(0.15 * i, 0.05, 0.0), 0)
	for i in 120:
		await get_tree().physics_frame
	var lying := 0
	for s in lf.get_leaf_states():
		if s.w > 0.5:
			lying += 1
	var walker := Node3D.new()
	walker.add_to_group("world_contact")
	walker.set_meta("trample_radius", 0.3)
	add_child(walker)
	walker.position = Vector3(-2, 0.4, 0)
	for i in 30:
		await get_tree().physics_frame
	var still: int = lf.get_kicked_count()
	for i in 180:
		walker.position = Vector3(-2.0 + 6.0 * i / 180.0, 0.4, 0)
		await get_tree().physics_frame
	var kicked: int = lf.get_kicked_count()
	_check("leaves: a walking body kicks up the leaves it passes, a still one none", lying >= 10 and still == 0 and kicked >= 8, "%d lying; %d kicked standing, %d walking through" % [lying, still, kicked])
	walker.queue_free()
	lf.queue_free()
	await get_tree().physics_frame


# Leaves land on water and snow (WorldWater, WorldSnow): on a pond they float and drift with its current; on
# snow they lie on its surface, are buried when more falls and set down on the ground when it melts.
func _leaf_surface_tests() -> void:
	if not ClassDB.class_exists("LeafFall3D"):
		_skip("leaves: water and snow", "no LeafFall3D")
		return
	WorldContracts.clear_overrides()
	WorldContracts.add_water_stub(LeafPondStub.new())
	var snow := LeafSnowStub.new()
	WorldContracts.set_snow(snow)
	var lf: Node3D = ClassDB.instantiate("LeafFall3D")
	lf.auto_crowns = false
	lf.lie_time = 3600.0
	add_child(lf)
	var q := QuadMesh.new()
	q.size = Vector2(0.06, 0.05)
	lf.add_kind(q, 0.06, 0.003, 0.0003, 0.5)
	for i in 6:
		lf.drop_leaf(Vector3(15.0 + 0.5 * i, 1.5, 0.0), 0)
		lf.drop_leaf(Vector3(-20.0 + 0.5 * i, 1.0, 0.0), 0)
	for i in 240:
		await get_tree().physics_frame
	var floating: int = lf.get_floating_count()
	var on_water_x := 0.0
	var on_snow_y := 0.0
	var nw := 0
	var ns := 0
	for st in lf.get_leaf_states():
		if st.x > 10.0:
			on_water_x += st.x
			nw += 1
		elif st.x < -10.0 and st.w > 0.5:
			on_snow_y += st.y
			ns += 1
	on_water_x /= maxf(nw, 1)
	on_snow_y /= maxf(ns, 1)
	for i in 120:
		await get_tree().physics_frame
	var later_x := 0.0
	for st in lf.get_leaf_states():
		if st.x > 10.0:
			later_x += st.x / maxf(nw, 1)
	var drift := later_x - on_water_x
	_check("leaves: on a pond they float and drift with the current", floating == 6 and drift > 0.6 and drift < 1.4, "%d floating, drifted %.2f m in 2 s on a 0.5 m/s current" % [floating, drift])
	snow.depth = 0.35
	for i in 10:
		await get_tree().physics_frame
	var buried: int = lf.get_buried_count()
	snow.depth = 0.0
	for i in 10:
		await get_tree().physics_frame
	var melted_y := 0.0
	for st in lf.get_leaf_states():
		if st.x < -10.0:
			melted_y = maxf(melted_y, st.y)
	_check("leaves: on snow they lie on top, more snow buries them, the thaw sets them on the ground", ns == 6 and absf(on_snow_y - 0.2) < 0.02 and buried == 6 and lf.get_buried_count() == 0 and melted_y < 0.02, "%d on snow at %.3f m, %d buried by 15 cm more, highest after the thaw %.3f m" % [ns, on_snow_y, buried, melted_y])
	lf.queue_free()
	WorldContracts.clear_overrides()
	await get_tree().physics_frame


# Tyres on snow (WorldSnow): grip falls to packed snow's, and chains win much of it back.
func _tyre_snow_tests() -> void:
	if not ClassDB.class_exists("PhysXVehicle3D"):
		_skip("tyres: snow grip", "no PhysX in this build")
		return
	WorldContracts.clear_overrides()
	WorldContracts.set_snow(SnowStub.new())
	var road: float = ClassDB.class_call_static("PhysXVehicle3D", "get_firm_grip_at", Vector3(-5, 0, 0), 10.0, 0)
	var on_snow: float = ClassDB.class_call_static("PhysXVehicle3D", "get_firm_grip_at", Vector3(5, 0, 0), 10.0, 0)
	var chains: float = ClassDB.class_call_static("PhysXVehicle3D", "get_firm_grip_at", Vector3(5, 0, 0), 10.0, 3)
	_check("tyres: packed snow takes a road tyre's grip down, chains bring much of it back", on_snow < 0.4 * road and chains > 1.8 * on_snow, "road %.2f, snow %.2f, snow with chains %.2f" % [road, on_snow, chains])
	WorldContracts.clear_overrides()


# Rain washes smoke and dust out of the air (below-cloud scavenging): the weather contract's rate, coarse dust far
# faster than fine smoke and snow faster than rain; the weather map's smoke haze thins under hours of rain.
# Low cloud on a hill: base 100 m, overcast, dry air and a fresh wind (no radiation fog).
class HillCloudStub extends WorldWeather:
	func _cloud_base_at(_p: Vector3) -> float:
		return 100.0
	func _cloud_cover_at(_p: Vector3) -> float:
		return 1.0
	func _air_humidity_at(_p: Vector3) -> float:
		return 0.7
	func _mean_wind_at(_p: Vector3) -> Vector3:
		return Vector3(6, 0, 0)
	func _air_temperature_at(_p: Vector3) -> float:
		return 8.0
	# The hill cloud only: no shallow radiation mist over the valley (dry, windy, overcast).
	func _ground_mist_at(_p: Vector3) -> float:
		return 0.0


class WashStub extends WorldWeather:
	func _rainfall_at(p: Vector3) -> float:
		return 10.0 if p.x < 0.0 else 0.0
	func _snowfall_at(p: Vector3) -> float:
		return 10.0 if p.x > 100.0 else 0.0


func _washout_tests() -> void:
	WorldContracts.clear_overrides()
	WorldContracts.set_weather(WashStub.new())
	var w: WorldWeather = WorldContracts.get_weather()
	var smoke_rain := w.washout_at(Vector3(-5, 0, 0), false)
	var dust_rain := w.washout_at(Vector3(-5, 0, 0), true)
	var dry := w.washout_at(Vector3(5, 0, 0), true)
	var smoke_snow := w.washout_at(Vector3(150, 0, 0), false)
	_check("washout: dust washes out of rain far faster than smoke, snow faster than rain, none when dry", dry == 0.0 and dust_rain > 20.0 * smoke_rain and smoke_snow > 3.0 * smoke_rain and smoke_rain > 1e-5 and smoke_rain < 2e-4, "per hour: smoke %.3f, dust %.2f, dry %.2f, smoke in snow %.3f" % [smoke_rain * 3600.0, dust_rain * 3600.0, dry * 3600.0, smoke_snow * 3600.0])
	WorldContracts.clear_overrides()
	# The haze: the same smoke over a wet and a dry map, an hour of heavy rain apart.
	var amounts := []
	var rains := []
	for rain in [0.0, 30.0]:
		var m := _new_map()
		m.extent = 40000.0
		m.wind_speed = 0.0
		m.temperature = 12.0
		m.humidity = 0.95
		m.cloud_cover = 1.0
		m.rain_rate = rain
		m.snap_to_settings()
		await get_tree().physics_frame
		m.advance(1.0)
		m.add_smoke(Vector3(0, 0, 0), 2.0e6)
		var before: float = m.get_smoke_at(Vector3())
		m.advance(3600.0)
		amounts.append(m.get_smoke_at(Vector3()) / maxf(before, 1e-9))
		rains.append(WorldContracts.get_weather().rainfall_at(Vector3()) if rain > 0.0 else 0.0)
		m.queue_free()
		await get_tree().physics_frame
	var ratio: float = amounts[1] / maxf(amounts[0], 1e-9)
	_check("washout: an hour of heavy rain thins the smoke haze, the contract reports the map's rain", ratio < 0.85 and ratio > 0.2 and rains[1] > 1.0, "dry keeps %.3f, wet %.3f of it (%.2f); contract rainfall %.1f mm/h" % [amounts[0], amounts[1], ratio, rains[1]])


# Fire on lying snow: the fire contract's heat melts the pack under it, whatever the air.
func _snow_fire_tests() -> void:
	if not ClassDB.class_exists("SnowCover3D"):
		_skip("snow: fire melts the pack", "no SnowCover3D")
		return
	WorldContracts.clear_overrides()
	var ground_node := Node3D.new()
	ground_node.set_script(load("res://flat_ground.gd"))
	ground_node.name = "FireGround"
	add_child(ground_node)
	var m := _new_map()
	m.temperature = -4.0
	m.humidity = 0.9
	m.rain_rate = 3.0
	m.cloud_cover = 1.0
	m.snap_to_settings()
	await get_tree().physics_frame
	m.advance(1.0)
	var snow: Node3D = ClassDB.instantiate("SnowCover3D")
	snow.extent = 64.0
	snow.resolution = 64
	snow.update_rate = 0.0001
	add_child(snow)
	snow.height_source = snow.get_path_to(ground_node)
	snow.follow_target = snow.get_path_to(ground_node)
	snow.refresh_heights()
	snow.advance(10.0 * 3600.0)
	m.rain_rate = 0.0
	m.snap_to_settings()
	m.advance(1.0)
	var before: float = snow.get_depth_at(Vector3(10, 0, 0))
	WorldContracts.set_fire(FireStub.new())
	snow.advance(120.0)
	var burning: float = snow.get_depth_at(Vector3(10, 0, 0))
	var beside: float = snow.get_depth_at(Vector3(-10, 0, 0))
	_check("snow: a fire melts the pack under it, not beside it, at -4 C", before > 0.05 and burning < 0.6 * beside and beside > 0.9 * before, "%.3f m before, %.3f m under the fire, %.3f m beside it" % [before, burning, beside])
	WorldContracts.clear_overrides()
	# Tyre grip from the snow's own friction (WorldSnow.grip_at): loose snow, a packed road, the road polished to ice.
	if ClassDB.class_exists("PhysXVehicle3D"):
		var p_loose := Vector3(-24, 0, -20)
		var p_packed := Vector3(-24, 0, 0)
		var p_polished := Vector3(-24, 0, 20)
		snow.add_traffic(p_packed, 3.0, 1.0, 0.0)
		snow.add_traffic(p_polished, 3.0, 1.0, 2.0)
		var g_loose: float = ClassDB.class_call_static("PhysXVehicle3D", "get_firm_grip_at", p_loose, 10.0, 0)
		var g_packed: float = ClassDB.class_call_static("PhysXVehicle3D", "get_firm_grip_at", p_packed, 10.0, 0)
		var g_polished: float = ClassDB.class_call_static("PhysXVehicle3D", "get_firm_grip_at", p_polished, 10.0, 0)
		var g_chains: float = ClassDB.class_call_static("PhysXVehicle3D", "get_firm_grip_at", p_polished, 10.0, 3)
		var c_polished: float = WorldContracts.get_snow().grip_at(p_polished)
		_check("tyres: grip from the snow's own friction, loose over packed, dropping on snow polished to ice; chains bite the ice", is_equal_approx(c_polished, snow.get_grip_at(p_polished)) and g_loose > g_packed and g_polished < 0.6 * g_packed and g_polished <= 0.15 and g_chains > 2.5 * g_polished, "loose %.3f, packed %.3f, polished %.3f (contract %.3f), polished with chains %.3f" % [g_loose, g_packed, g_polished, c_polished, g_chains])
	else:
		_skip("tyres: snow's own grip", "no PhysX in this build")
	snow.queue_free()
	ground_node.queue_free()
	m.queue_free()
	await get_tree().physics_frame


# Dirty snow: particles on the snow lower its albedo and speed the melt in sun; fresh snow buries them and the melt
# brings them back; burnt forest sheds its char onto the snow under it.
func _dirty_snow_tests() -> void:
	if not ClassDB.class_exists("SnowCover3D"):
		_skip("snow: dirty snow", "no SnowCover3D")
		return
	WorldContracts.clear_overrides()
	var ground_node := Node3D.new()
	ground_node.set_script(load("res://flat_ground.gd"))
	ground_node.name = "DirtyGround"
	add_child(ground_node)
	var m := _new_map()
	m.temperature = -4.0
	m.humidity = 0.9
	m.rain_rate = 3.0
	m.cloud_cover = 1.0
	m.air_follows_climate = false
	m.snap_to_settings()
	await get_tree().physics_frame
	m.advance(1.0)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-50, 0, 0)
	add_child(sun)
	var snow: Node3D = ClassDB.instantiate("SnowCover3D")
	snow.extent = 64.0
	snow.resolution = 64
	snow.update_rate = 0.0001
	add_child(snow)
	snow.height_source = snow.get_path_to(ground_node)
	snow.follow_target = snow.get_path_to(ground_node)
	snow.sun_light = snow.get_path_to(sun)
	snow.refresh_heights()
	snow.advance(10.0 * 3600.0)
	var dirty := Vector3(10, 0, 0)
	var clean := Vector3(-5, 0, 0)
	snow.add_impurity(dirty, 5.0, 30.0)
	snow.advance(60.0)
	var a_dirty: float = snow.get_albedo_at(dirty)
	var a_clean: float = snow.get_albedo_at(clean)
	var shown: float = snow.get_impurity_at(dirty)
	# Fresh snow over it.
	snow.advance(3.0 * 3600.0)
	var buried: float = snow.get_impurity_at(dirty)
	_check("snow: dust darkens the snow it lands on; fresh snow buries it", absf(shown - 30.0) < 3.0 and a_clean - a_dirty > 0.2 and buried < 0.2 * shown and snow.get_impurity_at(clean) == 0.0, "albedo %.2f clean, %.2f dusty (%.0f mg/m2); %.1f mg/m2 showing after 3 h of snowfall" % [a_clean, a_dirty, shown, buried])
	# A sunny thaw: the dust melts out and the dusty snow goes faster.
	m.rain_rate = 0.0
	m.cloud_cover = 0.0
	m.temperature = 2.0
	m.snap_to_settings()
	m.advance(1.0)
	var d0: float = snow.get_depth_at(dirty)
	var c0: float = snow.get_depth_at(clean)
	snow.advance(8.0 * 3600.0)
	var dirty_melt: float = d0 - snow.get_depth_at(dirty)
	var clean_melt: float = c0 - snow.get_depth_at(clean)
	var out: float = snow.get_impurity_at(dirty)
	_check("snow: the thaw brings the dust back up and the dusty snow melts faster", out > 15.0 and dirty_melt > 1.15 * clean_melt and clean_melt > 0.0, "%.1f mg/m2 showing again; melt %.3f m dusty, %.3f m clean over 8 h" % [out, dirty_melt, clean_melt])
	# Burnt forest a year ago: its char falls on the snow over ten cold, dry days.
	m.temperature = -10.0
	m.snap_to_settings()
	m.advance(1.0)
	WorldContracts.set_fire(BurntStub.new())
	snow.advance(10.0 * 86400.0)
	var burnt: float = snow.get_impurity_at(Vector3(-20, 0, 0))
	var unburnt: float = snow.get_impurity_at(clean)
	_check("snow: burnt forest sheds char onto the snow under it", burnt > 1.0 and unburnt < 0.05, "%.2f mg/m2 under the burn after 10 days, %.2f beside it" % [burnt, unburnt])
	WorldContracts.clear_overrides()
	snow.queue_free()
	sun.queue_free()
	ground_node.queue_free()
	m.queue_free()
	await get_tree().physics_frame


# A prop that gives its own wind obstacles (as RockField3D and PhysXVehicle3D do): one box, 1.5 m high.
class CrateObstacle extends Node3D:
	func get_wind_obstacles(_rect: Rect2) -> Array:
		return [AABB(global_position - Vector3(1, 0, 1), Vector3(2, 1.5, 2))]


# Lee drifts (docs/ideas/world-links.md): obstacles in the weather_shelter group slow the wind behind them
# (WorldWeather.obstacle_lee_at), and stand in the snow's Sx (obstacle_height_at), so snow fills their lee.
func _lee_drift_tests() -> void:
	if not ClassDB.class_exists("SnowCover3D"):
		_skip("lee: snow drifts", "no SnowCover3D")
		return
	WorldContracts.clear_overrides()
	var ground_node := Node3D.new()
	ground_node.set_script(load("res://flat_ground.gd"))
	ground_node.name = "LeeGround"
	add_child(ground_node)
	# A wall 2 m high and 40 m long across a 14 m/s wind blowing to +x.
	var wall := MeshInstance3D.new()
	var bm := BoxMesh.new()
	bm.size = Vector3(1, 2, 40)
	wall.mesh = bm
	wall.position = Vector3(0, 1, 0)
	wall.add_to_group("weather_shelter")
	add_child(wall)
	var crate := CrateObstacle.new()
	crate.position = Vector3(-200, 0, 100)
	crate.add_to_group("weather_shelter")
	add_child(crate)
	var m := _new_map()
	m.wind_speed = 14.0
	m.wind_direction = Vector2(1, 0)
	m.temperature = -6.0
	m.humidity = 0.9
	m.rain_rate = 2.0
	m.cloud_cover = 1.0
	m.air_follows_climate = false
	m.snap_to_settings()
	await get_tree().physics_frame
	m.rebake_shelter()
	m.advance(1.0)
	var w: WorldWeather = WorldContracts.get_weather()
	var on_wall: float = w.obstacle_height_at(Vector3(0, 0, 0))
	var cavity: float = w.obstacle_lee_at(Vector3(3, 0, 0))
	var ten_h: float = w.obstacle_lee_at(Vector3(20, 0, 0))
	var upwind: float = w.obstacle_lee_at(Vector3(-6, 0, 0))
	_check("lee: a wall in the weather_shelter group shelters the wind behind it, from the terrain under it", absf(on_wall - 2.0) < 0.05 and cavity < 0.3 and ten_h > cavity and ten_h < 0.95 and upwind == 1.0, "wall %.2f m high; near-ground wind %.2f at 1.5 H behind, %.2f at 10 H, %.2f upwind" % [on_wall, cavity, ten_h, upwind])
	var crate_lee: float = w.obstacle_lee_at(Vector3(-196, 0, 100))
	crate.position = Vector3(-200, 0, 60)
	for i in 150:
		await get_tree().physics_frame
	var left: float = w.obstacle_lee_at(Vector3(-196, 0, 100))
	var moved: float = w.obstacle_lee_at(Vector3(-196, 0, 60))
	_check("lee: a prop's own obstacles (get_wind_obstacles) shelter, and a moved one takes its lee along", crate_lee < 0.5 and left == 1.0 and moved < 0.5 and absf(w.obstacle_height_at(Vector3(-200, 0, 60)) - 1.5) < 0.05, "%.2f behind it, %.2f there after it moved, %.2f behind it at its new place" % [crate_lee, left, moved])
	# Snow over a day of the gale: the wall's lee fills, its top is stripped.
	var snow: Node3D = ClassDB.instantiate("SnowCover3D")
	snow.extent = 64.0
	snow.resolution = 64
	snow.update_rate = 0.0001
	add_child(snow)
	snow.height_source = snow.get_path_to(ground_node)
	snow.follow_target = snow.get_path_to(ground_node)
	snow.refresh_heights()
	snow.advance(6.0 * 3600.0)
	var lee_d: float = snow.get_depth_at(Vector3(4, 0, 5))
	var far_d: float = snow.get_depth_at(Vector3(20, 0, 5))
	var open_d: float = snow.get_depth_at(Vector3(-15, 0, 5))
	var top_d: float = snow.get_depth_at(Vector3(0, 0, 5))
	var foot_d: float = snow.get_depth_at(Vector3(2.5, 0, 5))
	# The wall traps the blowing snow, so the ground past its drift is swept bare until the drift fills (what a snow
	# fence does for a road; Tabler 1991).
	_check("lee: snow drifts deep in a wall's lee, blows off its top, and the ground past the drift is swept", foot_d > 2.0 * open_d and lee_d > 1.2 * open_d and far_d < 0.5 * open_d and top_d < open_d and open_d > 0.05, "%.1f cm at its foot, %.1f cm at 2 H behind, %.1f cm at 10 H, %.1f cm in the open upwind, %.1f cm on the wall" % [foot_d * 100.0, lee_d * 100.0, far_d * 100.0, open_d * 100.0, top_d * 100.0])
	snow.drift_obstacles = false
	snow.advance(6.0 * 3600.0)
	var lee_off: float = snow.get_depth_at(Vector3(4, 0, 5)) - lee_d
	var foot_off: float = snow.get_depth_at(Vector3(2.5, 0, 5)) - foot_d
	var open_off: float = snow.get_depth_at(Vector3(-15, 0, 5)) - open_d
	# The wind sees the drift's own relief (SnowCover3D drift_relief): unsheltered, its crest is taken back while snow
	# still falls in the open.
	_check("lee: drift_obstacles off, the drift is no longer fed and the wind takes its crest back", foot_off < 0.0 and lee_off < 0.5 * open_off and open_off > 0.05, "%.1f cm at its foot, %.1f cm 2 H behind it, %.1f cm in the open over 6 more hours" % [foot_off * 100.0, lee_off * 100.0, open_off * 100.0])
	WorldContracts.clear_overrides()
	snow.queue_free()
	wall.queue_free()
	crate.queue_free()
	ground_node.queue_free()
	m.queue_free()
	await get_tree().physics_frame


# Fog drip (docs/ideas/world-links.md): ground standing in the sky's cloud deck, a forest on half of it.
func _fog_drip_tests() -> void:
	WorldContracts.clear_overrides()
	var m := _new_map()
	m.ground_height = 400.0
	m.cloud_base_height = 300.0
	m.cloud_cover = 1.0
	m.wind_speed = 6.0
	m.temperature = 8.0
	m.humidity = 0.95
	m.air_follows_climate = false
	m.snap_to_settings()
	m.add_canopy(Vector2(-150, 0), 120.0, 20.0, 2.5)
	await get_tree().physics_frame
	m.rebake_shelter()
	# A day in the cloud: the canopy fills its storage (about 1 mm) over the first hours, then drips (Rutter).
	m.advance(24.0 * 3600.0)
	var w: WorldWeather = WorldContracts.get_weather()
	var forest := Vector3(-150, 400, 0)
	var open := Vector3(200, 400, 0)
	var lwc: float = w.fog_water_at(open)
	var drip_f: float = w.fog_drip_at(forest)
	var drip_o: float = w.fog_drip_at(open)
	print("  fog: %.2f g/m3 at the ground; drip %.3f mm/h under the forest, %.3f in the open; wetness %.2f / %.2f; ground input %.3f mm/h" % [lwc, drip_f, drip_o, m.get_wetness_at(forest), m.get_wetness_at(open), w.ground_water_input_at(forest)])
	_check("fog: a forest standing in the cloud combs it out and, its leaves full, drips onto the ground (0.015 to 0.5 mm/h)", lwc > 0.05 and drip_f > 0.015 and drip_f < 0.5 and drip_f > 3.0 * drip_o and m.get_wetness_at(forest) > m.get_wetness_at(open) and w.ground_water_input_at(forest) >= drip_f * 0.99, "%.2f g/m3 of cloud water; %.3f mm/h under the forest, %.3f in the open; wetness %.2f under the trees, %.2f in the open" % [lwc, drip_f, drip_o, m.get_wetness_at(forest), m.get_wetness_at(open)])
	m.cloud_base_height = 1500.0
	m.snap_to_settings()
	m.advance(6.0 * 3600.0)
	_check("fog: none once the cloud base lifts over the ground", w.fog_water_at(forest) == 0.0 and w.fog_drip_at(forest) < 0.2 * drip_f, "%.2f g/m3, %.3f mm/h still draining" % [w.fog_water_at(forest), w.fog_drip_at(forest)])
	m.queue_free()
	await get_tree().physics_frame


# Sea spray (WorldWater.breaking_at into WeatherMap3D): an onshore gale off a surf wets the first tens of metres of the
# shore and salts it for hundreds; an offshore or calm wind brings none; rain washes the salt off; a cliff face takes
# the spray and leaves its top drier.
func _sea_spray_tests() -> void:
	WorldContracts.clear_overrides()
	var ground := ShoreGround.new()
	WorldContracts.set_ground(ground)
	WorldContracts.add_water_stub(SurfStub.new())
	var m := _new_map()
	m.ground_height = 0.0
	m.wind_speed = 12.0
	m.wind_direction = Vector2(1, 0)
	m.temperature = 12.0
	m.humidity = 0.8
	m.air_follows_climate = false
	m.snap_to_settings()
	await get_tree().physics_frame
	m.advance(6.0 * 3600.0)
	var w: WorldWeather = WorldContracts.get_weather()
	var near := Vector3(6, 0, 0)
	var mid := Vector3(60, 0, 0)
	var far := Vector3(220, 0, 0)
	var s_near: float = w.sea_spray_at(near)
	var s_mid: float = w.sea_spray_at(mid)
	var s_far: float = w.sea_spray_at(far)
	var salt_near: float = w.salt_at(near)
	var salt_mid: float = w.salt_at(mid)
	var salt_far: float = w.salt_at(far)
	print("  spray (12 m/s onshore, 1 m surf): %.3f mm/h at 6 m, %.4f at 60 m, %.5f at 220 m; salt %.2f / %.3f / %.3f g/m2 after 6 h; wetness %.2f / %.2f" % [s_near, s_mid, s_far, salt_near, salt_mid, salt_far, w.surface_wetness_at(near), w.surface_wetness_at(far)])
	_check("spray: an onshore gale off the surf wets the first tens of metres of the shore (0.05 to 3 mm/h at the waterline)", s_near > 0.05 and s_near < 3.0 and s_mid < 0.3 * s_near and s_far < 0.01 * s_near and w.surface_wetness_at(near) > 0.5 and w.surface_wetness_at(near) > w.surface_wetness_at(far) + 0.3 and w.ground_water_input_at(near) >= s_near * 0.99, "%.3f / %.4f / %.5f mm/h; wetness %.2f near, %.2f far" % [s_near, s_mid, s_far, w.surface_wetness_at(near), w.surface_wetness_at(far)])
	_check("spray: its salt lies thickest at the shore and, as fine aerosol, still reaches hundreds of metres inland", salt_near > salt_mid and salt_mid > salt_far and salt_far > 0.01 and salt_far < 0.2 * salt_near, "%.2f / %.3f / %.3f g/m2" % [salt_near, salt_mid, salt_far])
	# Offshore and calm: none comes ashore.
	m.wind_direction = Vector2(-1, 0)
	m.snap_to_settings()
	m.advance(60.0)
	var off: float = w.sea_spray_at(near)
	m.wind_direction = Vector2(1, 0)
	m.wind_speed = 1.5
	m.snap_to_settings()
	m.advance(60.0)
	var calm: float = w.sea_spray_at(near)
	_check("spray: none comes ashore in an offshore wind or a calm", off < 0.01 * s_near and calm == 0.0, "offshore %.4f, calm %.4f mm/h" % [off, calm])
	# Rain washes the salt off (about 5 mm takes all but a third).
	m.cloud_cover = 1.0
	m.rain_rate = 5.0
	m.snap_to_settings()
	m.advance(2.0 * 3600.0)
	var washed: float = w.salt_at(near)
	var fell: float = w.rainfall_at(near)
	m.rain_rate = 0.0
	m.cloud_cover = 0.0
	m.snap_to_settings()
	_check("spray: rain washes the salt off the shore", washed < 0.2 * salt_near and fell > 1.0, "%.2f -> %.2f g/m2 after two hours of %.1f mm/h" % [salt_near, washed, fell])
	# A cliff 60 m inland: its face catches the spray, its top stays drier than open ground there.
	m.clear_salt()
	m.wind_speed = 15.0
	m.snap_to_settings()
	m.advance(3600.0)
	var flat_top: float = w.sea_spray_at(Vector3(70, 0, 0))
	ground.cliff = true
	m.advance(3600.0)
	var face: float = w.sea_spray_at(Vector3(62, 0, 0))
	var top: float = w.sea_spray_at(Vector3(70, 25, 0))
	_check("spray: a cliff's face catches the spray, its top gets less than open ground", face > flat_top and top < 0.5 * flat_top, "face %.4f, top %.4f, open ground %.4f mm/h" % [face, top, flat_top])
	m.queue_free()
	WorldContracts.clear_overrides()
	await get_tree().physics_frame


# Wet tracks: a body wading out of a stream leaves wet prints that fade over a dozen or so strides and drips where it
# stands; dry ground beside stays dry; the prints dry with the weather.
func _track_wet(m: Node3D, x0: float, x1: float) -> float:
	var best := 0.0
	var x := x0
	while x <= x1:
		var z := -0.4
		while z <= 0.4:
			best = maxf(best, m.get_contact_wetness_at(Vector3(x, 0, z)))
			z += 0.05
		x += 0.05
	return best


func _wet_track_tests() -> void:
	WorldContracts.clear_overrides()
	WorldContracts.add_water_stub(StreamStub.new())
	var m := _new_map()
	m.temperature = 15.0
	m.humidity = 0.6
	m.air_follows_climate = false
	m.snap_to_settings()
	var anchor := Node3D.new()
	add_child(anchor)
	m.follow_target = m.get_path_to(anchor)
	var body := Node3D.new()
	body.set_meta("trample_radius", 0.3)
	body.add_to_group("world_contact")
	add_child(body)
	body.position = Vector3(-3, 0.3, 0)
	for i in 30:
		await get_tree().physics_frame
	var soaked: Vector2 = m.get_body_water(body)
	# Walk out at 1.4 m/s to x = 12.
	while body.position.x < 12.0:
		body.position.x += 1.4 / 60.0
		await get_tree().physics_frame
	var near := _track_wet(m, 0.5, 1.5)
	var far := _track_wet(m, 9.0, 10.0)
	var beside: float = m.get_contact_wetness_at(Vector3(5, 0, 2.0))
	print("  tracks: body water %.2f / %.2f in the stream; prints %.2f at 1 m, %.2f at 9.5 m; beside %.2f" % [soaked.x, soaked.y, near, far, beside])
	_check("tracks: a body out of a stream leaves wet prints that fade along the way, dry ground beside", soaked.x > 0.99 and near > 0.5 and far < 0.6 * near and far > 0.02 and beside == 0.0, "prints %.2f at 1 m, %.2f at 9.5 m, beside %.2f" % [near, far, beside])
	for i in 120:
		await get_tree().physics_frame
	var under := _track_wet(m, 11.8, 12.6)
	_check("tracks: standing still, it drips round itself", under > 0.2, "%.2f under it after 2 s (body drip %.2f)" % [under, m.get_body_water(body).y])
	body.queue_free()
	m.time_scale = 2000.0
	for i in 60:
		await get_tree().physics_frame
	var dried := _track_wet(m, 0.5, 1.5)
	_check("tracks: the prints dry with the weather", dried < 0.3 * near, "%.2f -> %.2f after about %.0f s of weather (drying time %.0f s)" % [near, dried, 2000.0, m.get_contact_drying_time()])
	m.queue_free()
	anchor.queue_free()
	WorldContracts.clear_overrides()
	await get_tree().physics_frame


# Muddy prints: a body walking out of mud presses the clay it carries onto the firm ground, print by print, less
# each time; none while still in the mud.
# Characters print with their feet: every CharacterBody3D is a walker (deformers press its soles step by step, not
# its capsule), a meta turns that off or says its feet are contact bodies of their own.
# Stand age: the youngest stand-replacing disturbance (a crown fire from WorldFire, wind and beetle events), a surface
# fire leaving the stand, events ageing with the years, and the change hook readers re-place by.
func _stand_tests() -> void:
	WorldContracts.set_fire(StandFireStub.new())
	var st: WorldStand = WorldContracts.get_stand()
	st.clear_disturbances()
	var g0: int = st.get_stand_generation()
	var a_fire := st.stand_age_at(Vector3(-5, 0, 0))
	var k_fire := st.disturbance_at(Vector3(-5, 0, 0))
	var a_surface := st.stand_age_at(Vector3(25, 0, 0))
	var a_old := st.stand_age_at(Vector3(10, 0, 0))
	var wind := st.add_disturbance(Vector3(-5, 0, 0), 4.0, WorldStand.DISTURBANCE_WIND, 3.0)
	var a_wind := st.stand_age_at(Vector3(-5, 0, 1))
	var k_wind := st.disturbance_at(Vector3(-5, 0, 1))
	var ch: Dictionary = st.get_stand_changes_since(g0)
	st.advance_years(40.0)
	var a_aged := st.stand_age_at(Vector3(-5, 0, 1))
	var k_aged := st.disturbance_at(Vector3(-5, 0, 1))
	st.remove_disturbance(wind)
	# Events across the index's cells: a beetle patch over a cell corner, and a 2 km storm track (the wide list).
	var beetle := st.add_disturbance(Vector3(128, 0, 128), 30.0, WorldStand.DISTURBANCE_BEETLE, 2.0)
	var storm := st.add_disturbance(Vector3(5000, 0, 0), 1500.0, WorldStand.DISTURBANCE_WIND, 7.0)
	var grid_ok := st.stand_age_at(Vector3(110, 0, 140)) == 2.0 and st.stand_age_at(Vector3(150, 0, 110)) == 2.0 and st.stand_age_at(Vector3(170, 0, 170)) < 0.0 and st.stand_age_at(Vector3(4000, 0, 900)) == 7.0 and st.disturbance_at(Vector3(4000, 0, 900)) == WorldStand.DISTURBANCE_WIND
	var beaver := st.add_disturbance(Vector3(-300, 0, 0), 40.0, WorldStand.DISTURBANCE_BEAVER, 6.0)
	grid_ok = grid_ok and st.disturbance_at(Vector3(-300, 0, 10)) == WorldStand.DISTURBANCE_BEAVER and st.stand_age_at(Vector3(-300, 0, 10)) == 6.0
	st.remove_disturbance(beaver)
	# A beaver dam: no meadow while it holds; breached, the drained pond is a beaver meadow aging with the years; gone with the dam.
	var dam: Node3D = ClassDB.instantiate("WorldBeaverDam3D")
	dam.pond_radius = 30.0
	dam.position = Vector3(2000, 0, 2000)
	add_child(dam)
	var k_held := st.disturbance_at(Vector3(2000, 0, 2005))
	dam.breach()
	var k_breach := st.disturbance_at(Vector3(2000, 0, 2005))
	var a_breach := st.stand_age_at(Vector3(2000, 0, 2005))
	dam.years_drained = 12.0
	var a_set := st.stand_age_at(Vector3(2000, 0, 2005))
	var k_off := st.disturbance_at(Vector3(2000, 0, 2040))
	remove_child(dam)
	var k_gone := st.disturbance_at(Vector3(2000, 0, 2005))
	dam.free()
	_check("stand: a beaver dam that fails drains its pond into a beaver meadow (DISTURBANCE_BEAVER), aged by years_drained, only over the pond, gone with the dam", k_held == WorldStand.DISTURBANCE_NONE and k_breach == WorldStand.DISTURBANCE_BEAVER and a_breach == 0.0 and a_set == 12.0 and k_off == WorldStand.DISTURBANCE_NONE and k_gone == WorldStand.DISTURBANCE_NONE, "held %d, breached %d at %.0f y, set %.0f y, off the pond %d, dam removed %d" % [k_held, k_breach, a_breach, a_set, k_off, k_gone])
	# Boar rooting turns the field layer, not the stand: stand age and kind stay; rooting_age_at reads it.
	var wood := st.add_disturbance(Vector3(3000, 0, 3000), 60.0, WorldStand.DISTURBANCE_WIND, 40.0)
	var rooted := st.add_disturbance(Vector3(3000, 0, 3000), 8.0, WorldStand.DISTURBANCE_ROOTING, 0.25)
	var root_ok := is_equal_approx(st.rooting_age_at(Vector3(3002, 0, 3000)), 0.25) and st.rooting_age_at(Vector3(3020, 0, 3000)) < 0.0 and st.stand_age_at(Vector3(3002, 0, 3000)) == 40.0 and st.disturbance_at(Vector3(3002, 0, 3000)) == WorldStand.DISTURBANCE_WIND
	st.remove_disturbance(rooted)
	st.remove_disturbance(wood)
	_check("stand: boar rooting (DISTURBANCE_ROOTING) is read by rooting_age_at and leaves the stand's age and kind alone", root_ok, str(root_ok))
	# Game trails: published by their maker, read along their tread.
	var tg := st.get_stand_generation()
	st.set_trails([{"points": PackedVector3Array([Vector3(4000, 0, 4000), Vector3(4100, 0, 4000), Vector3(4100, 0, 4100)]), "width": 0.6, "passes": 900.0, "kind": "game_trail"}, {"points": PackedVector2Array([Vector2(4050, 3950), Vector2(4050, 4050)]), "width": 1.0, "passes_per_year": 200.0, "kind": "game_trail"}])
	var t_mid: Vector2 = st.trail_at(Vector3(4050, 0, 4000))
	var t_edge: Vector2 = st.trail_at(Vector3(4070, 0, 4000.25))
	var t_side: Vector2 = st.trail_at(Vector3(4050, 0, 4030))
	var t_off: Vector2 = st.trail_at(Vector3(4070, 0, 4005))
	var tch: Dictionary = st.get_stand_changes_since(tg)
	var t_count := st.get_trails().size()
	st.set_trails([])
	var t_gone: Vector2 = st.trail_at(Vector3(4050, 0, 4000))
	_check("stand: game trails published once, read by every system: the busiest trail's passes and tread share, eased at the edge, none off them; changes reported", t_count == 2 and t_mid == Vector2(900, 1) and t_edge.x == 900.0 and t_edge.y > 0.0 and t_edge.y < 1.0 and t_side == Vector2(200, 1) and t_off == Vector2.ZERO and t_gone == Vector2.ZERO and Rect2(tch["area"]).has_point(Vector2(4050, 4000)), "crossing %s, edge %s, side trail %s, off %s, cleared %s" % [t_mid, t_edge, t_side, t_off, t_gone])
	# Browsing: a red deer wood and a roe patch inside it; soft rim; pressure changes reported.
	var red := st.add_browse(Vector3(1000, 0, 1000), 50.0, 0.6)
	var roe := st.add_browse(Vector3(1010, 0, 1000), 10.0, 0.9, 1.1)
	var bg := st.get_stand_generation()
	var b_red := st.browse_at(Vector3(970, 0, 1000))
	var b_roe := st.browse_at(Vector3(1010, 0, 1000))
	var r_red := st.browse_reach_at(Vector3(970, 0, 1000))
	var r_roe := st.browse_reach_at(Vector3(1010, 0, 1000))
	var b_rim := st.browse_at(Vector3(1047, 0, 1000))
	var b_out := st.browse_at(Vector3(1060, 0, 1000))
	st.set_browse(red, 0.2)
	var b_set := st.browse_at(Vector3(970, 0, 1000))
	var bch: Dictionary = st.get_stand_changes_since(bg)
	st.remove_browse(roe)
	var b_gone := st.browse_at(Vector3(1010, 0, 1000))
	st.clear_browse()
	var b_clear := st.browse_at(Vector3(970, 0, 1000))
	_check("stand: browse pressure is the strongest disc's, with its reach (red deer 1.8 m, roe 1.1 m), soft over the rim, 0 outside; changes reported", is_equal_approx(b_red, 0.6) and is_equal_approx(b_roe, 0.9) and is_equal_approx(r_red, 1.8) and is_equal_approx(r_roe, 1.1) and b_rim > 0.0 and b_rim < 0.6 and b_out == 0.0 and is_equal_approx(b_set, 0.2) and is_equal_approx(b_gone, 0.2) and b_clear == 0.0 and Rect2(bch["area"]).has_point(Vector2(1000, 1000)), "red %.2f reach %.1f, roe %.2f reach %.1f, rim %.2f, outside %.2f, set %.2f, roe removed %.2f, cleared %.2f" % [b_red, r_red, b_roe, r_roe, b_rim, b_out, b_set, b_gone, b_clear])
	st.remove_disturbance(beetle)
	st.remove_disturbance(storm)
	grid_ok = grid_ok and st.stand_age_at(Vector3(128, 0, 128)) < 0.0
	_check("stand: disturbances found across grid cells and wide storm tracks (a drained beaver pond too), gone once removed", grid_ok, str(grid_ok))
	WorldContracts.set_fire(null)
	print("  stand: crown fire %.0f y (kind %d), surface fire %.0f, untouched %.0f; windthrow %.0f y (kind %d), 40 y on %.0f (kind %d); change %s" % [a_fire, k_fire, a_surface, a_old, a_wind, k_wind, a_aged, k_aged, str(ch)])
	_check("stand: the youngest stand-replacing disturbance gives the age (crown fire 30 y, windthrow 3 y over it, then the fire again once the windthrow is older); a surface fire and untouched ground stay old growth (-1)", a_fire == 30.0 and k_fire == WorldStand.DISTURBANCE_FIRE and a_surface < 0.0 and a_old < 0.0 and a_wind == 3.0 and k_wind == WorldStand.DISTURBANCE_WIND and a_aged == 30.0 and k_aged == WorldStand.DISTURBANCE_FIRE, "fire %.0f, surface %.0f, wind %.0f, aged %.0f" % [a_fire, a_surface, a_wind, a_aged])
	_check("stand: a new disturbance reports its area since the reader's generation", ch["complete"] and Rect2(ch["area"]).has_point(Vector2(-5, 0)), str(ch))


func _walker_tests() -> void:
	var wc: Object = Engine.get_singleton("WorldContracts")
	var ch := CharacterBody3D.new()
	var cs := CollisionShape3D.new()
	var cap := CapsuleShape3D.new()
	cap.height = 1.8
	cs.shape = cap
	ch.add_child(cs)
	add_child(ch)
	var rb := RigidBody3D.new()
	add_child(rb)
	var d1: Dictionary = wc.describe_body(ch)
	var d2: Dictionary = wc.describe_body(rb)
	ch.set_meta("world_contact_feet", true)
	var d3: Dictionary = wc.describe_body(ch)
	ch.set_meta("world_contact_walker", false)
	var d4: Dictionary = wc.describe_body(ch)
	_check("contact: a character is a walker (soles, not its capsule), a rigid body is not; metas say feet print or opt out", d1["walker"] and not d1["feet"] and not d2["walker"] and d3["feet"] and not d4["walker"], "character %s, rigid %s, with feet %s, opted out %s" % [d1["walker"], d2["walker"], d3["feet"], d4["walker"]])
	ch.queue_free()
	rb.queue_free()


func _mud_track_tests() -> void:
	WorldContracts.clear_overrides()
	var g := MudGround.new()
	WorldContracts.set_ground(g)
	var m := _new_map()
	var anchor := Node3D.new()
	add_child(anchor)
	m.follow_target = m.get_path_to(anchor)
	var body := Node3D.new()
	body.set_meta("trample_radius", 0.3)
	body.add_to_group("world_contact")
	add_child(body)
	body.position = Vector3(-4, 0.3, 0)
	for i in 10:
		await get_tree().physics_frame
	while body.position.x < 12.0:
		body.position.x += 1.4 / 60.0
		await get_tree().physics_frame
	var in_mud := 0
	var firm := []
	for pr in g.prints:
		if pr.x < 0.0:
			in_mud += 1
		else:
			firm.append(pr)
	var first: float = firm[0].z if firm.size() > 0 else 0.0
	var last: float = firm[firm.size() - 1].z if firm.size() > 0 else 0.0
	print("  mud prints: %d on firm ground, first %.2f mm, last %.3f mm, %d in the mud; carried %.4f mm at the end" % [firm.size(), first * 1000.0, last * 1000.0, in_mud, m.get_body_mud(body) * 1000.0])
	_check("mud: a body out of mud prints its clay on the firm ground, less each step, as soles (none in the mud)", firm.size() >= 8 and in_mud == 0 and first >= 0.0009 and last < 0.4 * first and firm[0].w == 2.0, "%d prints, %.2f -> %.3f mm, %d in the mud" % [firm.size(), first * 1000.0, last * 1000.0, in_mud])
	body.queue_free()
	m.queue_free()
	anchor.queue_free()
	WorldContracts.clear_overrides()
	await get_tree().physics_frame


# Salt on snow: a storm's sea salt (60 g/m2, near the waterline) on a thin pack melts it at -2 C (its brine freezes
# lower), the unsalted snow beside stays.
func _salt_snow_tests() -> void:
	if not ClassDB.class_exists("SnowCover3D"):
		_skip("snow: salt melts it", "no SnowCover3D")
		return
	WorldContracts.clear_overrides()
	var ground_node := Node3D.new()
	ground_node.set_script(load("res://flat_ground.gd"))
	ground_node.name = "SaltGround"
	add_child(ground_node)
	var m := _new_map()
	m.temperature = -2.0
	m.humidity = 0.9
	m.air_follows_climate = false
	m.rain_rate = 2.0
	m.cloud_cover = 1.0
	m.snap_to_settings()
	await get_tree().physics_frame
	m.advance(1.0)
	var snow: Node3D = ClassDB.instantiate("SnowCover3D")
	snow.extent = 64.0
	snow.resolution = 64
	snow.update_rate = 0.0001
	add_child(snow)
	snow.height_source = snow.get_path_to(ground_node)
	snow.follow_target = snow.get_path_to(ground_node)
	snow.refresh_heights()
	snow.advance(3.0 * 3600.0)
	m.rain_rate = 0.0
	m.cloud_cover = 0.0
	m.snap_to_settings()
	m.advance(1.0)
	var salted_at := Vector3(-10, 0, 0)
	var plain_at := Vector3(10, 0, 0)
	var before: float = snow.get_depth_at(salted_at)
	var sw := SaltWeather.new()
	WorldContracts.set_weather(sw)
	snow.advance(6.0 * 3600.0)
	var dep: float = snow.get_salt_depression_at(salted_at)
	var salted: float = snow.get_depth_at(salted_at)
	var plain: float = snow.get_depth_at(plain_at)
	print("  salt snow: %.3f m before; after 6 h at -2 C, %.3f m salted (brine %.1f K lower now), %.3f m unsalted" % [before, salted, dep, plain])
	# 60 g/m2 of salt at -2 C can only hold about 1.8 kg/m2 of brine, so the
	# salted pack loses that much and no more; the plain pack only settles.
	_check("snow: sea salt melts what its brine can hold at -2 C, the unsalted snow beside only settles", before > 0.005 and before - salted > 2.5 * (before - plain) and before - salted > 0.005 and plain > 0.8 * before, "%.3f m salted, %.3f m unsalted (from %.3f m), brine %.1f K" % [salted, plain, before, dep])
	WorldContracts.clear_overrides()
	snow.queue_free()
	ground_node.queue_free()
	m.queue_free()
	await get_tree().physics_frame


# Floods on the ground (WorldWater into GroundSurface3D): any producer's water soaks the ground it covers, and still
# water lays its load as fresh mud; a fast current keeps it up; dry ground beside gets neither.
func _flood_ground_tests() -> void:
	if not ClassDB.class_exists("GroundSurface3D"):
		_skip("ground: floods", "no GroundSurface3D")
		return
	WorldContracts.clear_overrides()
	var ground_node := Node3D.new()
	ground_node.set_script(load("res://flat_ground.gd"))
	ground_node.name = "FloodGround"
	add_child(ground_node)
	var g: Node3D = ClassDB.instantiate("GroundSurface3D")
	g.name = "FloodSurface"
	g.gpu_simulation = false
	g.near_field = false
	g.runoff_channels = false
	g.standing_water = false
	g.wind_ripples = false
	g.world_puddles = false
	add_child(g)
	g.height_source = g.get_path_to(ground_node)
	g.follow_target = g.get_path_to(ground_node)
	await get_tree().physics_frame
	WorldContracts.add_water_stub(FloodStub.new())
	for i in 480:
		await get_tree().physics_frame
	var wet_still: float = g.get_saturation_at(Vector3(-3, 0, 0))
	var wet_fast: float = g.get_saturation_at(Vector3(-9, 0, 0))
	var dry: float = g.get_saturation_at(Vector3(3, 0, 0))
	var silt_still: float = g.get_mud_deposit_at(Vector3(-3, 0, 0))
	var silt_fast: float = g.get_mud_deposit_at(Vector3(-9, 0, 0))
	var silt_dry: float = g.get_mud_deposit_at(Vector3(3, 0, 0)) # Green-Ampt fills the top 2 cm in about 10 s: over half in 8
	_check("ground: floodwater from any producer soaks the ground it covers, not beside it", wet_still > 0.5 and wet_fast > 0.5 and dry < 0.1, "saturation %.2f under still water, %.2f under the current, %.2f on dry ground" % [wet_still, wet_fast, dry])
	_check("ground: still floodwater lays its silt as fresh mud, a current keeps it up", silt_still > 1e-6 and silt_fast == 0.0 and silt_dry == 0.0, "%.1f um of silt under still water, %.1f um under the current, %.1f um beside" % [silt_still * 1e6, silt_fast * 1e6, silt_dry * 1e6])
	WorldContracts.clear_overrides()
	g.queue_free()
	ground_node.queue_free()
	await get_tree().physics_frame


func _contract_tests() -> void:
	WorldContracts.clear_overrides()
	var w: WorldWater = WorldContracts.get_water()
	if not w.has_provider():
		_check("contracts: no water producer gives -INF", is_inf(w.height_at(Vector3(0, -1, 0))) and w.height_at(Vector3.ZERO) < 0.0 and w.depth_at(Vector3.ZERO) == 0.0, "%f" % w.height_at(Vector3.ZERO))
	WorldContracts.add_water_stub(SeaStub.new())
	WorldContracts.add_water_stub(PoolStub.new())
	var out := w.height_at(Vector3(5, -2, 0))
	var in_pool := w.height_at(Vector3(-5, -7, 0))
	var between := w.height_at(Vector3(-5, -3, 0))
	var above := w.height_at(Vector3(-5, 3, 0))
	_check("contracts: a pool below the sea's level reads its own water", out == 0.0 and in_pool == -5.0 and between == 0.0 and above == 0.0, "sea side %.1f, in the pool %.1f, over the pool under the sea %.1f, above both %.1f" % [out, in_pool, between, above])
	_check("contracts: the flow comes from the water that answered", w.flow_at(Vector3(-5, -7, 0)).x == 0.5 and w.flow_at(Vector3(5, -2, 0)) == Vector3.ZERO, "")
	_check("contracts: depth under the surface", absf(w.depth_at(Vector3(-5, -7, 0)) - 2.0) < 1e-4, "%.2f m" % w.depth_at(Vector3(-5, -7, 0)))
	# A fire dries the surface water under it, through the fire contract.
	var m := _new_map()
	m.rain_rate = 5.0
	m.cloud_cover = 1.0
	m.snap_to_settings()
	await get_tree().physics_frame
	m.advance(3600.0)
	m.rain_rate = 0.0
	m.snap_to_settings()
	WorldContracts.set_fire(FireStub.new())
	m.advance(3600.0)
	var burning: float = m.get_wetness_at(Vector3(200, 0, 0))
	var beside: float = m.get_wetness_at(Vector3(-200, 0, 0))
	_check("contracts: a fire dries the ground under it", burning < 0.05 and beside > 0.5, "wetness %.2f under the fire, %.2f beside it" % [burning, beside])
	# Burn age: an authored scar answers over its area; the most recent of overlapping burns wins; -1 elsewhere.
	WorldContracts.clear_overrides()
	var old_scar := WorldBurnScar3D.new()
	old_scar.age_years = 12.0
	old_scar.size = Vector2(100, 100)
	add_child(old_scar)
	var new_scar := WorldBurnScar3D.new()
	new_scar.age_years = 2.0
	new_scar.polygon = PackedVector2Array([Vector2(0, 0), Vector2(30, 0), Vector2(0, 30)])
	add_child(new_scar)
	var fa: WorldFire = WorldContracts.get_fire()
	# The change log: a scar moved reports its old and new area; a reader older than the log reads everything again.
	var gen := fa.get_burn_generation()
	new_scar.position = Vector3(100, 0, 0)
	await get_tree().process_frame # transform changes reach the node at the frame's flush
	var ch: Dictionary = fa.get_burn_changes_since(gen)
	var moved_ok: bool = fa.get_burn_generation() > gen and ch["complete"] and (ch["area"] as Rect2).has_point(Vector2(10, 10)) and (ch["area"] as Rect2).has_point(Vector2(110, 10))
	var none: Dictionary = fa.get_burn_changes_since(fa.get_burn_generation())
	for i in 70:
		fa.burn_changed(Rect2(0, 0, 1, 1))
	var lost: Dictionary = fa.get_burn_changes_since(gen)
	_check("contracts: burn change log covers a moved scar's old and new area; too old means read all", moved_ok and none["complete"] and not (none["area"] as Rect2).has_area() and not lost["complete"], "%s, %s" % [ch, lost])
	new_scar.position = Vector3.ZERO
	_check("contracts: no fire gives no plumes or smoke", fa.plumes().is_empty() and fa.smoke_sources().is_empty(), "%d, %d" % [fa.plumes().size(), fa.smoke_sources().size()])
	var a_old := fa.burn_age_at(Vector3(-20, 0, -20))
	var a_new := fa.burn_age_at(Vector3(5, 0, 5))
	var a_none := fa.burn_age_at(Vector3(200, 0, 0))
	_check("contracts: burn age from authored scars, the latest burn wins", a_old == 12.0 and a_new == 2.0 and a_none == -1.0, "%.0f, %.0f, %.0f years" % [a_old, a_new, a_none])
	# Burnt: a scar answers its burnt share over the same area (rocks, litter and debris flows weigh it by the age).
	old_scar.burnt_share = 0.6
	new_scar.burnt_share = 0.4
	var b_old := fa.burnt_at(Vector3(-20, 0, -20))
	var b_both := fa.burnt_at(Vector3(5, 0, 5))
	var b_none := fa.burnt_at(Vector3(200, 0, 0))
	_check("contracts: authored scars report burnt where they answer a burn age", is_equal_approx(b_old, 0.6) and is_equal_approx(b_both, 0.6) and b_none == 0.0, "%.2f, %.2f, %.2f" % [b_old, b_both, b_none])
	old_scar.queue_free()
	new_scar.queue_free()
	m.queue_free()
	WorldContracts.clear_overrides()
	await get_tree().physics_frame
	# A waterfall answers inside its falling water, falling fast, and nowhere beside it.
	if ClassDB.class_exists("PhysXWaterfalls3D"):
		WorldContracts.clear_overrides()
		var cliff := Node3D.new()
		cliff.set_script(load("res://cliff_source.gd"))
		cliff.name = "Cliff"
		add_child(cliff)
		var falls: Node3D = ClassDB.instantiate("PhysXWaterfalls3D")
		add_child(falls)
		falls.source = falls.get_path_to(cliff)
		falls.rebuild()
		var wf: WorldWater = WorldContracts.get_water()
		var fastest := 0.0
		for xi in 40:
			for yi in 6:
				var q := Vector3(0.25 * xi, 5.0 + 4.0 * yi, 0.0)
				if is_finite(wf.height_at(q)):
					fastest = minf(fastest, wf.flow_at(q).y)
		var off_fall := wf.height_at(Vector3(5, 15, 30))
		_check("contracts: a waterfall's falling water answers the water contract, nothing beside it", fastest < -5.0 and is_inf(off_fall), "fastest %.1f m/s down; beside %f" % [fastest, off_fall])
		falls.queue_free()
		cliff.queue_free()
		await get_tree().process_frame
	# Runoff load: dropped quietly with no runoff producer, taken by a stub.
	var gr: WorldGround = WorldContracts.get_ground()
	var had_runoff := gr.has_runoff()
	gr.add_runoff_load(Vector3(5, 0, 0), 1.0, 1.0)
	var rs := RunoffStub.new()
	WorldContracts.set_ground(rs)
	WorldContracts.get_ground().add_runoff_load(Vector3(5, 0, 0), 0.0, 0.5)
	WorldContracts.get_ground().add_runoff_load(Vector3(6, 0, 0), 0.0, 0.25)
	_check("contracts: runoff loads reach the runoff producer (a stub here), none without one", rs.ash == 0.75 and rs.has_runoff() and not had_runoff, "%.2f kg ash" % rs.ash)
	WorldContracts.clear_overrides()
	# Sediment: a load goes to the water that answers where it enters, and that water reports it.
	WorldContracts.clear_overrides()
	var pond := SiltPondStub.new()
	WorldContracts.add_water_stub(pond)
	var ws: WorldWater = WorldContracts.get_water()
	ws.add_sediment(Vector3(-5, 0, 0), 0.0, 2.0)
	ws.add_sediment(Vector3(5, 0, 0), 9.0, 9.0) # no water there: dropped
	var sed := ws.sediment_at(Vector3(-5, 0, 0))
	_check("contracts: ash washed into a pond clouds it, none lands where there is no water", is_equal_approx(sed.y, 0.002) and sed.x == 0.0 and ws.sediment_at(Vector3(5, 0, 0)) == Vector2.ZERO, "%.4f kg/m3 ash, %.4f mineral" % [sed.y, sed.x])
	# A debris flow's fines dropped in at once (kg, not kg/s), and none where there is no water.
	ws.add_sediment_mass(Vector3(-5, 0, 0), 3000.0, 0.0)
	ws.add_sediment_mass(Vector3(5, 0, 0), 9000.0, 0.0)
	sed = ws.sediment_at(Vector3(-5, 0, 0))
	_check("contracts: a debris flow's fines dumped into a pond mix through it", is_equal_approx(sed.x, 3.0) and ws.sediment_at(Vector3(5, 0, 0)) == Vector2.ZERO, "%.3f kg/m3 mineral" % sed.x)
	WorldContracts.clear_overrides()
	var wx: WorldWeather = WorldContracts.get_weather()
	if not wx.has_provider():
		_check("contracts: weather defaults with no producer", wx.air_temperature_at(Vector3.ZERO) == 15.0 and wx.wind_at(Vector3.ZERO) == Vector3.ZERO and wx.rain_share_at(Vector3.ZERO) == 1.0, "")


func _glaze_tests() -> void:
	var m := _new_map()
	m.air_daily_cycle = false
	m.ground_height = 0.0
	m.temperature = -3.0
	m.humidity = 0.95
	m.wind_speed = 5.0
	m.rain_rate = 3.0
	m.cloud_cover = 1.0
	var p := Vector3(10, 0, 10)
	# No warm layer: at -3 C nearly all of it is snow, no glaze.
	m.warm_nose_temperature = 0.0
	m.snap_to_settings()
	await get_tree().physics_frame
	m.advance(3.0 * 3600.0)
	var cold_glaze: float = m.get_glaze_at(p)
	var cold_share: float = m.get_rain_share_at(p)
	# A warm nose peaking at +4 C, its base 1 km up: the snow melts aloft, the drops reach the -3 C ground liquid.
	m.warm_nose_temperature = 4.0
	m.warm_nose_base = 1000.0
	m.snap_to_settings()
	var share: float = m.get_rain_share_at(p)
	var freezing: float = m.get_freezing_share_at(p)
	var wx: WorldWeather = WorldContracts.get_weather()
	_check("glaze: a warm layer aloft turns -3 C snow into freezing rain, through the contract too", cold_share < 0.1 and share > 0.95 and freezing > 0.95 and m.get_snowfall_at(p) < 0.1 * m.get_rain_at(p) and wx.rain_share_at(p) > 0.95, "share %.2f without, %.2f with (freezing %.2f, contract %.2f), snow %.2f mm/h" % [cold_share, share, freezing, wx.rain_share_at(p), m.get_snowfall_at(p)])
	var rate: float = m.get_rain_at(p) * freezing
	m.advance(6.0 * 3600.0)
	var glaze: float = m.get_glaze_at(p)
	var expect: float = WeatherMap3D.glaze_accretion_rate(rate, m.get_wind_at(p, 10.0).length()) * 6.0
	_check("glaze: six hours of freezing rain glaze twigs as Jones (1998), little without the warm layer", absf(glaze - expect) < 0.15 * expect and cold_glaze < 0.1 * glaze, "%.2f mm (model %.2f at %.2f mm/h), %.2f mm without the warm layer" % [glaze, expect, rate, cold_glaze])
	_check("glaze: WorldWeather.glaze_at reads the weather's glaze", wx.has_provider() and is_equal_approx(wx.glaze_at(p), glaze), "%.2f mm" % wx.glaze_at(p))
	# A deep, cold layer under the warm nose refreezes the drops to ice pellets: no glaze from them.
	m.warm_nose_base = 1500.0
	m.temperature = -10.0
	m.snap_to_settings()
	var pellets_freezing: float = m.get_freezing_share_at(p)
	_check("glaze: a deep cold layer refreezes the drops to pellets", pellets_freezing < 0.05, "freezing share %.3f" % pellets_freezing)
	# The thaw: +4 C and a fresh wind take it off.
	m.temperature = 4.0
	m.rain_rate = 0.0
	m.cloud_cover = 0.0
	m.wind_speed = 8.0
	m.snap_to_settings()
	m.advance(3.0 * 3600.0)
	var thawed: float = m.get_glaze_at(p)
	m.advance(6.0 * 3600.0)
	var gone: float = m.get_glaze_at(p)
	_check("glaze: a thaw takes the ice off (0.3 mm/h per K, Hock 2003)", absf(glaze - thawed - 3.6) < 0.4 and gone == 0.0, "%.2f mm left of %.2f after 3 h at 4 C, %.2f after 9 h" % [thawed, glaze, gone])
	# The ice-storm knob holds a glaze for tests and set pieces.
	m.ice_storm_glaze = 12.0
	_check("glaze: the ice-storm knob holds its glaze", m.get_glaze_at(p) >= 12.0 and wx.glaze_at(p) >= 12.0, "%.2f mm" % m.get_glaze_at(p))
	m.ice_storm_glaze = 0.0
	m.queue_free()
	await get_tree().physics_frame


func _dew_tests() -> void:
	var m := _new_map()
	var c := _new_clock(10, 0.0)
	m.sky_clock = m.get_path_to(c)
	m.air_daily_cycle = false
	m.wind_speed = 1.0
	m.humidity = 0.9
	m.add_canopy(Vector2(-200, -200), 60.0, 20.0, 4.0)
	var open_p := Vector3(200, 0, 200)
	var shade_p := Vector3(-200, 0, -200)
	# A mild clear night: dew.
	m.temperature = 8.0
	m.snap_to_settings()
	await get_tree().physics_frame
	m.advance(4.0 * 3600.0)
	var dew_open: float = m.get_wetness_at(open_p)
	var dew_shade: float = m.get_wetness_at(shade_p)
	var cool: float = m.get_surface_temperature_at(open_p) - m.get_air_temperature_at(open_p)
	# Dew forms at 0.02 to 0.07 mm/h on a clear calm night (Monteith 1957; Garratt and Segal 1988): 4 h on the
	# 0.5 mm film storage is a wetness of 0.16 to 0.56.
	_check("dew: a clear calm night wets open ground, not under a canopy", dew_open > 0.15 and dew_shade < 0.1 and m.get_frost_at(open_p) == 0.0, "film %.2f open, %.2f under the canopy; surface %.1f K under the air" % [dew_open, dew_shade, -cool])
	# A cold clear night: hoarfrost; an overcast one: none.
	m.temperature = 1.0
	m.snap_to_settings()
	m.advance(6.0 * 3600.0)
	var frost_open: float = m.get_frost_at(open_p)
	var frost_shade: float = m.get_frost_at(shade_p)
	_check("dew: hoarfrost below freezing at the surface, none under the canopy", frost_open > 0.05 and frost_shade < 0.01, "%.3f mm open, %.3f mm under the canopy" % [frost_open, frost_shade])
	var m2 := _new_map()
	m2.sky_clock = m2.get_path_to(c)
	m2.air_daily_cycle = false
	m2.wind_speed = 1.0
	m2.humidity = 0.9
	m2.temperature = 1.0
	m2.cloud_cover = 1.0
	m2.snap_to_settings()
	await get_tree().physics_frame
	m2.advance(6.0 * 3600.0)
	_check("dew: an overcast night leaves no frost", m2.get_frost_at(open_p) < 0.01, "%.3f mm" % m2.get_frost_at(open_p))
	# Morning sun melts it.
	c.time_of_day = 11.0
	m.temperature = 3.0
	m.snap_to_settings()
	m.advance(2.0 * 3600.0)
	_check("dew: the morning sun melts the frost", m.get_frost_at(open_p) < 0.01, "%.3f mm left after 2 h" % m.get_frost_at(open_p))
	# Radiation mist: wet ground and a surface cooled below the dew point bring it on sooner.
	if ClassDB.class_exists("VegetationMist3D"):
		var m3 := _new_map()
		m3.sky_clock = m3.get_path_to(c)
		m3.air_daily_cycle = false
		m3.wind_speed = 0.5
		m3.humidity = 0.85
		m3.temperature = 8.0
		m3.snap_to_settings()
		await get_tree().physics_frame
		c.time_of_day = 2.0
		var mist: Node3D = ClassDB.instantiate("VegetationMist3D")
		add_child(mist)
		mist.weather_map = mist.get_path_to(m3)
		m3.dew_and_frost = false
		m3.advance(600.0)
		var dry_level: float = mist.weather_mist_level()
		m3.rain_rate = 5.0
		m3.cloud_cover = 1.0
		m3.snap_to_settings()
		m3.advance(3600.0)
		m3.rain_rate = 0.0
		m3.cloud_cover = 0.0
		m3.dew_and_frost = true
		m3.snap_to_settings()
		m3.advance(600.0)
		var wet_level: float = mist.weather_mist_level()
		_check("mist: a clear night over wet ground mists sooner than over dry", wet_level > dry_level + 0.1, "level %.2f wet, %.2f dry" % [wet_level, dry_level])
		# Hill fog: ground at the cloud base stands in the cloud, in wind and under overcast; the valley below does not.
		WorldContracts.set_weather(HillCloudStub.new())
		var walker := Node3D.new()
		add_child(walker)
		mist.follow_target = mist.get_path_to(walker)
		walker.global_position = Vector3(0, 110, 0)
		var hill_level: float = mist.weather_mist_level()
		walker.global_position = Vector3(0, 20, 0)
		var valley_level: float = mist.weather_mist_level()
		WorldContracts.set_weather(null)
		walker.queue_free()
		_check("mist: ground at the cloud base (cloud_base_at) stands in hill fog, wind or not; the valley below stays clear", hill_level > 0.9 and valley_level < 0.05, "level %.2f at 110 m under a 100 m base, %.2f at 20 m" % [hill_level, valley_level])
		mist.queue_free()
		m3.queue_free()
	else:
		_skip("mist", "no VegetationMist3D")
	m.queue_free()
	m2.queue_free()
	c.queue_free()
	await get_tree().physics_frame



func _valley_fog_view(path: String, off: bool, pt: bool) -> void:
	# A valley 200 m deep after a clear calm night, seen from above its shoulder at sunrise.
	var vs := GDScript.new()
	vs.source_code = "extends Node3D\nfunc get_height(p: Vector3) -> float:\n\treturn 200.0 * (1.0 - exp(-p.x * p.x / (2.0 * 400.0 * 400.0))) + 30.0 * sin(p.z * 0.0021) * cos(p.x * 0.0013)\n"
	vs.reload()
	var valley := Node3D.new()
	valley.set_script(vs)
	add_child(valley)
	var st := SurfaceTool.new()
	st.begin(Mesh.PRIMITIVE_TRIANGLES)
	var step := 20.0
	var half := 1600.0
	var cells := int(2.0 * half / step)
	for zi in cells:
		for xi in cells:
			var quad := [Vector2(xi, zi), Vector2(xi + 1, zi), Vector2(xi + 1, zi + 1), Vector2(xi, zi), Vector2(xi + 1, zi + 1), Vector2(xi, zi + 1)]
			for q in quad:
				var px: float = -half + q.x * step
				var pz: float = -half + q.y * step
				st.add_vertex(Vector3(px, valley.get_height(Vector3(px, 0, pz)), pz))
	st.generate_normals()
	var ground := MeshInstance3D.new()
	ground.mesh = st.commit()
	ground.material_override = TerrainMaterial3D.new()
	add_child(ground)
	var c := _new_clock(10, 1.0)
	var m := _new_map()
	m.extent = 4096.0
	m.terrain_source = m.get_path_to(valley)
	m.terrain_wind_enabled = false
	m.sky_clock = m.get_path_to(c)
	m.air_daily_cycle = false
	m.air_follows_climate = false
	m.wind_speed = 1.0
	m.humidity = 0.95
	m.temperature = 6.0
	m.valley_fog = not off
	m.snap_to_settings()
	await get_tree().physics_frame
	m.advance(5.0 * 3600.0)
	print("valley fog %.0f m deep, top %.0f m" % [m.get_valley_fog_depth_at(Vector3.ZERO), m.get_valley_fog_top_at(Vector3.ZERO)])
	c.time_of_day = 8.0 # just after sunrise: the fog lasts an hour or two into the morning
	get_viewport().size = Vector2i(640, 360) if pt else Vector2i(1280, 720)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-18, 45, 0)
	sun.shadow_enabled = true
	add_child(sun)
	var env := WorldEnvironment.new()
	env.environment = Environment.new()
	env.environment.background_mode = Environment.BG_COLOR
	env.environment.background_color = Color(0.62, 0.7, 0.82)
	env.environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.environment.ambient_light_color = Color(0.6, 0.66, 0.75)
	env.environment.ambient_light_energy = 0.5
	env.environment.tonemap_mode = Environment.TONE_MAPPER_AGX
	if pt:
		env.environment.pathtracing_samples_per_pixel = 16
		env.environment.pathtracing_max_bounces = 2
	add_child(env)
	var cam := Camera3D.new()
	cam.position = Vector3(260, 110, 260)
	cam.far = 6000.0
	add_child(cam)
	cam.look_at(Vector3(-60, 15, -150))
	cam.make_current()
	for i in 40:
		await RenderingServer.frame_post_draw
	if pt:
		env.environment.pathtracing_enabled = true
		for i in 40:
			await RenderingServer.frame_post_draw
	get_viewport().get_texture().get_image().save_png(path)
	print("saved ", path)


func _rime_view(path: String, off: bool, pt: bool) -> void:
	# A ridge in supercooled cloud, the wind from the left (-x): rime on the faces turned that way.
	var m := _new_map()
	m.ground_height = 0.0
	m.cloud_base_height = -200.0
	m.cloud_cover = 1.0
	m.wind_speed = 10.0
	m.wind_direction = Vector2(1, 0)
	m.temperature = -6.0
	m.humidity = 0.98
	m.air_follows_climate = false
	m.rime = not off
	m.snap_to_settings()
	await get_tree().physics_frame
	m.advance(3.0 * 3600.0)
	print("rime %.1f mm" % m.get_rime_at(Vector3.ZERO).length())
	get_viewport().size = Vector2i(640, 360) if pt else Vector2i(1280, 720)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-30, -30, 0)
	sun.shadow_enabled = true
	add_child(sun)
	var env := WorldEnvironment.new()
	env.environment = Environment.new()
	env.environment.background_mode = Environment.BG_COLOR
	env.environment.background_color = Color(0.62, 0.66, 0.72)
	env.environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.environment.ambient_light_color = Color(0.6, 0.64, 0.7)
	env.environment.ambient_light_energy = 0.6
	env.environment.tonemap_mode = Environment.TONE_MAPPER_AGX
	if pt:
		env.environment.pathtracing_samples_per_pixel = 16
		env.environment.pathtracing_max_bounces = 2
	add_child(env)
	var wall := MeshInstance3D.new()
	var bm := BoxMesh.new()
	bm.size = Vector3(1.5, 3, 1.5)
	wall.mesh = bm
	wall.rotation_degrees = Vector3(0, 35, 0)
	wall.position = Vector3(2.2, 1.5, -1.5)
	wall.material_override = TerrainMaterial3D.new()
	add_child(wall)
	var gen := PlantGenerator.new()
	gen.preset = 0
	gen.apply_preset_colors()
	var fern := MeshInstance3D.new()
	fern.mesh = gen.generate()
	fern.position = Vector3(0.3, 0, 1.0)
	add_child(fern)
	var rg := RockGenerator.new()
	rg.seed = 3
	var rock := MeshInstance3D.new()
	rock.mesh = rg.generate()
	rock.position = Vector3(-1.6, 0, 0.5)
	add_child(rock)
	var cam := Camera3D.new()
	cam.position = Vector3(0, 1.4, 5.5)
	cam.rotation_degrees = Vector3(-10, 0, 0)
	add_child(cam)
	cam.make_current()
	for i in 30:
		await RenderingServer.frame_post_draw
	if pt:
		env.environment.pathtracing_enabled = true
		for i in 40:
			await RenderingServer.frame_post_draw
	get_viewport().get_texture().get_image().save_png(path)
	print("saved ", path)


func _frost_view(path: String, off: bool) -> void:
	var m := _new_map()
	var c := _new_clock(1, 2.0)
	m.sky_clock = m.get_path_to(c)
	m.air_daily_cycle = false
	m.air_follows_climate = false
	m.wind_speed = 1.0
	m.humidity = 0.9
	m.temperature = -2.0
	m.dew_and_frost = not off
	m.snap_to_settings()
	await get_tree().physics_frame
	m.advance(6.0 * 3600.0)
	print("frost %.3f mm" % m.get_frost_at(Vector3.ZERO))
	# Seen in a low morning light (the frost stays: the clock is not moved).
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-25, 150, 0)
	sun.shadow_enabled = true
	add_child(sun)
	var env := WorldEnvironment.new()
	env.environment = Environment.new()
	env.environment.background_mode = Environment.BG_COLOR
	env.environment.background_color = Color(0.55, 0.65, 0.8)
	env.environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.environment.ambient_light_color = Color(0.5, 0.58, 0.7)
	env.environment.ambient_light_energy = 0.6
	env.environment.tonemap_mode = Environment.TONE_MAPPER_AGX
	add_child(env)
	var ground := MeshInstance3D.new()
	var pm := PlaneMesh.new()
	pm.size = Vector2(40, 40)
	ground.mesh = pm
	ground.material_override = TerrainMaterial3D.new()
	ground.position.x = 8.0
	add_child(ground)
	var grass := GrassField3D.new()
	grass.radius = 12.0
	add_child(grass)
	var gen := PlantGenerator.new()
	gen.preset = 0
	gen.apply_preset_colors()
	var fern := MeshInstance3D.new()
	fern.mesh = gen.generate()
	fern.position = Vector3(1.2, 0, 2.0)
	add_child(fern)
	var rg := RockGenerator.new()
	rg.seed = 3
	var rock := MeshInstance3D.new()
	rock.mesh = rg.generate()
	rock.position = Vector3(-1.5, 0, 1.5)
	add_child(rock)
	var cam := Camera3D.new()
	cam.position = Vector3(0, 1.6, 6.5)
	cam.rotation_degrees = Vector3(-14, 0, 0)
	add_child(cam)
	cam.make_current()
	get_viewport().size = Vector2i(1280, 720)
	for i in 30:
		await RenderingServer.frame_post_draw
	get_viewport().get_texture().get_image().save_png(path)
	print("saved ", path)


# A fire in front of a striped wall (heat shimmer). p_clear: the gas draws nothing (no smoke, no glow), so the
# frame differs from the empty scene only by the bending.
func _shimmer_scene(p_clear: bool, p_pt: bool) -> Node3D:
	var root := Node3D.new()
	add_child(root)
	var env := WorldEnvironment.new()
	env.environment = Environment.new()
	env.environment.background_mode = Environment.BG_COLOR
	env.environment.background_color = Color(0.5, 0.6, 0.75)
	env.environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.environment.ambient_light_color = Color(0.6, 0.6, 0.65)
	env.environment.ambient_light_energy = 0.5
	env.environment.tonemap_mode = Environment.TONE_MAPPER_AGX
	if p_pt:
		env.environment.pathtracing_samples_per_pixel = 4 if not p_clear else 32
		env.environment.pathtracing_max_bounces = 2
	root.add_child(env)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-35, 30, 0)
	root.add_child(sun)
	var wall := MeshInstance3D.new()
	var qm := QuadMesh.new()
	qm.size = Vector2(8, 4)
	wall.mesh = qm
	wall.position = Vector3(0, 2, -5)
	var sm := ShaderMaterial.new()
	sm.shader = Shader.new()
	sm.shader.code = """shader_type spatial;
void fragment() {
	vec2 q = UV * vec2(48.0, 24.0);
	float s = step(0.5, fract(q.x)) * 0.7 + step(0.5, fract(q.y * 0.5)) * 0.2;
	ALBEDO = mix(vec3(0.08), vec3(0.85, 0.8, 0.7), s);
}"""
	wall.material_override = sm
	root.add_child(wall)
	var ground := MeshInstance3D.new()
	var pm := PlaneMesh.new()
	pm.size = Vector2(12, 12)
	ground.mesh = pm
	root.add_child(ground)
	var flow = ClassDB.instantiate("PhysXFlow3D")
	flow.cell_size = 0.03
	flow.combustion = true
	flow.cooling_rate = 3.0
	flow.vorticity = 4.0
	flow.buoyancy = 4.0
	flow.temperature_range = 1.0
	flow.emission_strength = 0.0 if p_clear else 8.0
	flow.smoke_density = 0.0 if p_clear else 0.7
	if p_clear:
		flow.embers = false
		flow.fire_light = false
	root.add_child(flow)
	var em = ClassDB.instantiate("PhysXFlowEmitter3D")
	em.position = Vector3(0, 0.05, 0)
	em.shape = 1
	em.size = Vector3(0.4, 0.06, 0.4)
	em.fuel = 1.0
	em.temperature = 1.0
	em.smoke = 0.0 if p_clear else 0.02
	em.divergence = 0.3
	em.velocity = Vector3(0, 1.0, 0)
	flow.add_child(em)
	em.flow = em.get_path_to(flow)
	var cam := Camera3D.new()
	cam.position = Vector3(0, 0.9, 3.0)
	cam.rotation_degrees = Vector3(-4, 0, 0)
	cam.fov = 40.0
	root.add_child(cam)
	cam.make_current()
	root.set_meta("flow", flow)
	return root


func _shimmer_view(path: String) -> void:
	var args := OS.get_cmdline_user_args()
	var frames := 90
	var clip := ""
	for a in args:
		if a.begins_with("--frames="):
			frames = int(a.substr(9))
		elif a.begins_with("--clip="):
			clip = a.substr(7)
	if not ClassDB.class_exists("PhysXFlow3D"):
		push_error("This build has no Flow.")
		return
	get_viewport().size = Vector2i(640, 360) if args.has("--pt") else Vector2i(1280, 720)
	var root := _shimmer_scene(args.has("--clear"), args.has("--pt"))
	(root.get_child(0) as WorldEnvironment).environment.pathtracing_enabled = false
	root.get_meta("flow").heat_shimmer = not args.has("--shimmer-off")
	for a in args:
		if a.begins_with("--turbulence="):
			root.get_meta("flow").heat_shimmer_turbulence = float(a.substr(13))
	var pt := args.has("--pt")
	for i in frames:
		await RenderingServer.frame_post_draw
	if pt:
		# The path tracer accumulates one frozen instant (the gas and its shimmer stop), as a raster frame shows one.
		Engine.time_scale = 0.0
		var env: Environment = root.get_child(0).environment
		env.pathtracing_enabled = true
		for i in 30:
			await RenderingServer.frame_post_draw
	if clip != "":
		DirAccess.make_dir_recursive_absolute(clip)
		for i in 48:
			await RenderingServer.frame_post_draw
			get_viewport().get_texture().get_image().save_png("%s/%03d.png" % [clip, i])
	get_viewport().get_texture().get_image().save_png(path)
	print("saved ", path)


# Spray-wet sand holds sharper prints: the spray's film counts in the weather's surface wetness, which GroundSurface3D
# takes as its sand's moisture, so beach sand under an onshore gale gains capillary cohesion (steeper print walls)
# where the same sand beyond the spray stays loose.
func _spray_sand_tests() -> void:
	if not ClassDB.class_exists("GroundSurface3D"):
		_skip("ground: spray-wet sand", "no GroundSurface3D")
		return
	WorldContracts.clear_overrides()
	WorldContracts.add_water_stub(SurfStub.new())
	var m := _new_map()
	m.ground_height = 0.0
	m.wind_speed = 12.0
	m.wind_direction = Vector2(1, 0)
	m.temperature = 12.0
	m.humidity = 0.8
	m.air_follows_climate = false
	m.snap_to_settings()
	# The shore: a 5 m deep seabed, then a beach rising 2 in 100 (ShoreGround's), as the ground's height source.
	var shore := GDScript.new()
	shore.source_code = "extends Node3D\nfunc get_height(p: Vector3) -> float:\n\treturn -5.0 if p.x < 0.0 else p.x * 0.02\n"
	shore.reload()
	var ground_node := Node3D.new()
	ground_node.set_script(shore)
	add_child(ground_node)
	var g: Node3D = ClassDB.instantiate("GroundSurface3D")
	g.ground_type = 0 # sand
	g.gpu_simulation = false
	g.near_field = false
	g.runoff_channels = false
	g.standing_water = false
	g.wind_ripples = false
	g.world_puddles = false
	add_child(g)
	g.height_source = g.get_path_to(ground_node)
	g.follow_target = g.get_path_to(ground_node)
	await get_tree().physics_frame
	m.advance(3.0 * 3600.0)
	for i in 120:
		await get_tree().physics_frame
	var w: WorldWeather = WorldContracts.get_weather()
	var near := Vector3(4, 0.08, 0)
	var far := Vector3(220, 4.4, 0)
	var c_near: float = WorldContracts.get_ground().soil_at(near)["cohesion"]
	var c_far: float = WorldContracts.get_ground().soil_at(far)["cohesion"]
	_check("ground: spray-wet beach sand gains capillary cohesion (sharper prints), sand beyond the spray stays loose", w.surface_wetness_at(near) > 0.3 and c_near > c_far + 0.1, "wetness %.2f / %.2f, cohesion %.2f / %.2f kPa at the waterline / inland" % [w.surface_wetness_at(near), w.surface_wetness_at(far), c_near, c_far])
	WorldContracts.clear_overrides()
	g.queue_free()
	ground_node.queue_free()
	m.queue_free()
	await get_tree().physics_frame


# Snow line and upslope rain: a 600 m ridge across a westerly; the terrain climate (TerrainDataMap3D, Smith and Barstad
# 2004) gives more on its windward side than in its lee, the weather's cells take that factor, and each cell's rain
# or snow goes by the air at its own height; the snowpack divides the weather's factor out of its own.
func _orographic_tests() -> void:
	if not ClassDB.class_exists("TerrainDataMap3D") or not ClassDB.class_exists("ClimateRecipe"):
		_skip("orographic rain", "no terrain modules")
		return
	WorldContracts.clear_overrides()
	var ridge_script := GDScript.new()
	ridge_script.source_code = "extends Node3D\nfunc get_height(p: Vector3) -> float:\n\treturn 600.0 * exp(-p.x * p.x / (2.0 * 400.0 * 400.0))\n"
	ridge_script.reload()
	var ridge := Node3D.new()
	ridge.set_script(ridge_script)
	add_child(ridge)
	var r := ClimateRecipe.new()
	r.latitude = 46.0
	r.reference_height = 0.0
	r.temperature_january = 2.0
	r.temperature_july = 19.0
	r.precipitation = 1200.0
	r.wind_from = 270.0
	r.wind_speed = 10.0
	var dm := TerrainDataMap3D.new()
	dm.size = 4096.0
	dm.resolution = 256
	add_child(dm)
	dm.height_source = dm.get_path_to(ridge)
	dm.climate_recipe = r
	await get_tree().physics_frame
	dm.bake()
	dm.bake_climate()
	var m := _new_map()
	m.extent = 4096.0
	m.terrain_source = m.get_path_to(ridge)
	m.terrain_wind_enabled = false
	m.ground_height = 0.0
	m.temperature = 3.0
	m.humidity = 0.8
	m.cloud_cover = 1.0
	m.rain_rate = 2.0
	m.wind_speed = 10.0
	m.wind_direction = Vector2(1, 0)
	m.air_follows_climate = false
	m.fog_drip = false # the summit stands in the cloud base (hill fog would wet it too)
	m.snap_to_settings()
	await get_tree().physics_frame
	# The first two minutes of rain on the dry ground: the foot's film fills, the summit's (sleet, a tenth of it liquid)
	# barely. Half an hour wets both through (the film holds a few tenths of a millimetre).
	m.advance(120.0)
	var w: WorldWeather = WorldContracts.get_weather()
	var wet_foot: float = w.surface_wetness_at(Vector3(-1600, 0, 0))
	var wet_top: float = w.surface_wetness_at(Vector3(0, 600, 0))
	m.advance(1680.0)
	w = WorldContracts.get_weather()
	var wind_side := Vector3(-450, 0, 0)
	var lee := Vector3(900, 0, 0)
	var foot := Vector3(-1600, 0, 0)
	var top := Vector3(0, 600, 0)
	var f_wind: float = WorldContracts.climate_precipitation_factor_at(wind_side)
	var f_lee: float = WorldContracts.climate_precipitation_factor_at(lee)
	var r_wind: float = w.precipitation_at(wind_side)
	var r_lee: float = w.precipitation_at(lee)
	var wf: float = w.orographic_factor_at(wind_side)
	# A ridge 1 km across in a 10 m/s wind: the linear model's condensation and fall delays (about 1000 s each) carry
	# its precipitation over the crest into the lee (spillover), so the lee gets the most here.
	_check("orographic: the weather's rain carries the terrain climate's orographic pattern over the ridge", absf(f_wind - f_lee) > 0.1 and absf(r_wind / r_lee - f_wind / f_lee) < 0.05 * f_wind / f_lee and absf(wf - f_wind) < 0.05 * f_wind, "climate factor %.2f windward, %.2f lee; rain %.2f / %.2f mm/h; weather factor %.2f" % [f_wind, f_lee, r_wind, r_lee, wf])
	_check("orographic: rain wets the foot at +3 C, the 600 m summit (-0.9 C) gets snow (the snow line by each cell's height), its surface wets slower", w.rain_share_at(Vector3(foot.x, 0, 0)) > 0.6 and w.rain_share_at(top) < 0.4 and wet_foot > 0.05 and wet_foot > 4.0 * wet_top, "rain share %.2f at the foot, %.2f on top; wetness after 2 min %.2f / %.2f" % [w.rain_share_at(Vector3(foot.x, 0, 0)), w.rain_share_at(top), wet_foot, wet_top])
	if ClassDB.class_exists("SnowCover3D"):
		var snow: Node3D = ClassDB.instantiate("SnowCover3D")
		snow.extent = 64.0
		snow.resolution = 16
		add_child(snow)
		snow.climate_map = snow.get_path_to(dm)
		var s_rate: float = snow.get_snowfall_rate_at(top)
		var expect: float = w.precipitation_at(top) * (1.0 - w.rain_share_at(top))
		_check("orographic: the snowpack does not count the climate's factor twice (its snowfall matches the weather's on the summit)", absf(s_rate - expect) < 0.2 * expect + 0.01, "snow %.3f mm/h, weather's snowfall %.3f" % [s_rate, expect])
		snow.queue_free()
	m.orographic_rain = false
	m.advance(60.0)
	var off_ratio: float = w.precipitation_at(wind_side) / maxf(w.precipitation_at(lee), 1e-4)
	_check("orographic: off, the rain is even again", absf(off_ratio - 1.0) < 0.05, "windward over lee %.2f" % off_ratio)
	WorldContracts.clear_overrides()
	m.queue_free()
	dm.queue_free()
	ridge.queue_free()
	await get_tree().physics_frame


# Cold air pools: a valley 200 m deep on a clear calm night fills with cold air; the shoulders above stay milder.
# Night drainage winds (docs/ideas/world-links.md, "Drainage winds"): the same 200 m valley on a clear calm night; the
# slope's air runs down the fall line in a jet a few metres up, none on the flat floor, none overcast, none by day.
func _drainage_tests() -> void:
	WorldContracts.clear_overrides()
	var vs := GDScript.new()
	vs.source_code = "extends Node3D\nfunc get_height(p: Vector3) -> float:\n\treturn 200.0 * (1.0 - exp(-p.x * p.x / (2.0 * 400.0 * 400.0)))\n"
	vs.reload()
	var valley := Node3D.new()
	valley.set_script(vs)
	add_child(valley)
	var c := _new_clock(10, 1.0)
	var m := _new_map()
	m.extent = 4096.0
	m.terrain_source = m.get_path_to(valley)
	m.terrain_wind_enabled = false
	m.sky_clock = m.get_path_to(c)
	m.air_daily_cycle = false
	m.air_follows_climate = false
	m.wind_speed = 1.0
	m.humidity = 0.6
	m.temperature = 6.0
	m.cloud_cover = 0.0
	m.snap_to_settings()
	await get_tree().physics_frame
	m.advance(2.0 * 3600.0)
	var w: WorldWeather = WorldContracts.get_weather()
	var slope := Vector3(400, 0, 0) # about 14 degrees
	var jet := Vector3()
	var jet_h := 0.0
	for hh in [1.0, 2.0, 4.0, 6.0, 8.0, 12.0, 16.0, 24.0]:
		var d: Vector3 = m.get_drainage_wind_at(slope, hh)
		if d.length() > jet.length():
			jet = d
			jet_h = hh
	var high: float = m.get_drainage_wind_at(slope, 80.0).length()
	var floor_w: float = m.get_drainage_wind_at(Vector3(0, 0, 0), 5.0).length()
	var with_drain: Vector3 = w.wind_at(slope, jet_h)
	m.drainage_winds = false
	var seen: Vector3 = with_drain - w.wind_at(slope, jet_h)
	m.drainage_winds = true
	m.advance(60.0)
	_check("drainage winds: a clear calm night runs the slope's air down the fall line in a jet a few metres up (Prandtl 1942; Horst and Doran 1986), none far above it or on the flat floor", jet.x < -0.8 and jet.length() < 3.5 and absf(jet.z) < 0.1 * jet.length() and jet_h >= 2.0 and jet_h <= 16.0 and high < 0.1 * jet.length() and floor_w < 0.1, "%.2f m/s toward (%.2f, %.2f) at %.0f m; %.2f m/s at 80 m; %.2f m/s on the floor" % [jet.length(), jet.x / maxf(jet.length(), 1e-4), jet.z / maxf(jet.length(), 1e-4), jet_h, high, floor_w])
	_check("drainage winds: WorldWeather.wind_at carries it", seen.distance_to(jet) < 0.05 * jet.length() + 1e-3, "%.2f m/s of %.2f" % [seen.length(), jet.length()])
	# Smoke let out on the valley floor under the night's pool stays under its lid (Lavdas 1996), and mixes up into the
	# layer once the sun breaks the pool.
	m.add_smoke(Vector3(0, 0, 0), 2000.0)
	m.advance(600.0)
	var col: float = w.smoke_at(Vector3(0, 0, 0))
	var c_low: float = w.smoke_concentration_at(Vector3(0, 3, 0))
	var c_high: float = w.smoke_concentration_at(Vector3(0, 400, 0))
	_check("smoke in cold pools: smoke let out under the night's pool stays near the ground, tens of times the day layer's mix, clean above the lid", c_low > 10.0 * col / 2000.0 and c_high < 0.5 * col / 2000.0, "%.2f mg/m3 at 3 m, %.3f at 400 m; the 2 km mix would be %.3f" % [c_low * 1000.0, c_high * 1000.0, col / 2000.0 * 1000.0])
	c.time_of_day = 11.0
	m.snap_to_settings()
	m.advance(3.0 * 3600.0)
	var c_day: float = w.smoke_concentration_at(Vector3(0, 3, 0))
	_check("smoke in cold pools: the morning's mixing layer takes it up through the layer (and the wind aloft away)", c_day < 0.01 * c_low, "%.3f mg/m3 at 3 m by 14:00 (%.1f at night)" % [c_day * 1000.0, c_low * 1000.0])
	m.clear_smoke()
	c.time_of_day = 1.0
	m.cloud_cover = 1.0
	m.snap_to_settings()
	m.advance(2.0 * 3600.0)
	var overcast: float = m.get_drainage_wind_at(slope, jet_h).length()
	m.cloud_cover = 0.0
	m.upslope_winds = false # its own check below
	c.time_of_day = 13.0
	m.snap_to_settings()
	m.advance(2.0 * 3600.0)
	var day: float = m.get_drainage_wind_at(slope, jet_h).length()
	_check("drainage winds: none under an overcast sky or by day", overcast < 0.05 and day < 0.05, "%.2f m/s overcast, %.2f m/s at 13:00" % [overcast, day])
	m.drainage_winds = false
	_check("drainage winds: off, none", m.get_drainage_wind_at(slope, jet_h) == Vector3(), "")
	# By day the sunlit slope's air runs up it (upslope_winds), deeper, and fair-weather cumulus gathers over the
	# crests where the flanks' flows meet (Whiteman 2000; Banta 1990). The valley's shoulders (200 m over the floor)
	# are its crests here.
	m.upslope_winds = true
	m.humidity = 0.7
	m.temperature = 18.0
	m.snap_to_settings()
	m.advance(3.0 * 3600.0)
	var up := Vector3()
	var up_h := 0.0
	for hh in [2.0, 5.0, 10.0, 15.0, 20.0, 30.0, 45.0]:
		var d: Vector3 = m.get_drainage_wind_at(slope, hh)
		if d.length() > up.length():
			up = d
			up_h = hh
	_check("upslope winds: a sunny calm afternoon runs the slope's air up the fall line, deeper than the night's jet", up.x > 0.5 and up.length() < 4.0 and up_h > jet_h, "%.2f m/s toward (%.2f, %.2f) at %.0f m (the night's jet at %.0f m)" % [up.length(), up.x / maxf(up.length(), 1e-4), up.z / maxf(up.length(), 1e-4), up_h, jet_h])
	m.upslope_winds = false
	m.queue_free()
	await get_tree().physics_frame
	# A 250 m hill: the flanks' upslope flows meet over its top and the day's first cumulus sits there.
	var rs := GDScript.new()
	rs.source_code = "extends Node3D\nfunc get_height(p: Vector3) -> float:\n\treturn 250.0 * exp(-(p.x * p.x + p.z * p.z) / (2.0 * 300.0 * 300.0))\n"
	rs.reload()
	var ridge := Node3D.new()
	ridge.set_script(rs)
	add_child(ridge)
	m = _new_map()
	m.extent = 4096.0
	m.terrain_source = m.get_path_to(ridge)
	m.terrain_wind_enabled = false
	m.sky_clock = m.get_path_to(c)
	m.air_daily_cycle = false
	m.air_follows_climate = false
	m.wind_speed = 1.0
	m.cloud_cover = 0.0
	m.humidity = 0.7
	m.temperature = 18.0
	m.snap_to_settings()
	await get_tree().physics_frame
	m.advance(3.0 * 3600.0)
	var crests: int = m.get_ridge_cloud_count()
	var over: float = m.get_cloud_cover_at(Vector3(0, 250, 0))
	var beside: float = m.get_cloud_cover_at(Vector3(1800, 0, 0))
	_check("ridge cumulus: fair-weather cumulus gathers over the crest where the upslope flows meet (Banta 1990), not over the plain beside it", crests == 1 and over > beside + 0.2, "%d ridge cumulus; cover %.2f over the crest, %.2f 1.8 km off" % [crests, over, beside])
	m.humidity = 0.2
	m.snap_to_settings()
	m.advance(3.0 * 3600.0)
	_check("ridge cumulus: in dry air (the condensation level far above the crest) none forms", m.get_ridge_cloud_count() == 0, "%d" % m.get_ridge_cloud_count())
	ridge.queue_free()
	m.queue_free()
	c.queue_free()
	valley.queue_free()
	await get_tree().physics_frame


# Sea breezes (docs/ideas/world-links.md, "Sea breezes"): a sea over x < 0, land beyond. A warm afternoon over a cooler
# sea blows onshore near the coast and fades inland; a cool night blows a weaker land breeze off the shore.
class BreezeSeaStub extends WorldWater:
	func _height_at(p: Vector3) -> float:
		return 0.0 if p.x < 0.0 else -INF


func _breeze_tests() -> void:
	WorldContracts.clear_overrides()
	var vs := GDScript.new()
	vs.source_code = "extends Node3D\nfunc get_height(p: Vector3) -> float:\n\treturn -5.0 if p.x < 0.0 else 5.0\n"
	vs.reload()
	var land := Node3D.new()
	land.set_script(vs)
	add_child(land)
	WorldContracts.set_water(BreezeSeaStub.new())
	var m := _new_map()
	m.terrain_source = m.get_path_to(land)
	m.terrain_wind_enabled = false
	m.air_daily_cycle = false
	m.air_follows_climate = false
	m.lake_effect_snow = false
	m.wind_speed = 1.0
	m.wind_direction = Vector2(0, 1)
	m.temperature = 24.0
	m.water_temperature = 17.0
	m.snap_to_settings()
	for i in 20:
		await get_tree().physics_frame
	m.advance(4.0 * 3600.0)
	var coast: Vector2 = m.get_sea_breeze_at(Vector3(3000, 0, 0))
	var mid: Vector2 = m.get_sea_breeze_at(Vector3(15000, 0, 0))
	var inland: Vector2 = m.get_sea_breeze_at(Vector3(60000, 0, 0))
	var w: WorldWeather = WorldContracts.get_weather()
	var seen: Vector3 = w.wind_at(Vector3(3000, 5, 0), 10.0)
	_check("sea breeze: a warm afternoon over a cooler sea blows onshore at the coast (Simpson 1994), a few m/s, fading inland; the wind contract carries it", coast.x > 2.0 and coast.x < 6.0 and absf(coast.y) < 0.3 and mid.x > 0.2 * coast.x and inland.length() < 0.1 * coast.length() and seen.x > 1.5, "%.1f m/s onshore 3 km in, %.1f m/s 15 km in, %.1f m/s 60 km in; wind_at %.1f m/s east at 10 m" % [coast.x, mid.x, inland.length(), seen.x])
	m.temperature = 11.0
	m.snap_to_settings()
	m.advance(4.0 * 3600.0)
	var night: Vector2 = m.get_sea_breeze_at(Vector3(3000, 0, 0))
	_check("sea breeze: a cool night turns it into a weaker land breeze off the shore", night.x < -0.5 and night.length() < coast.length(), "%.1f m/s" % night.x)
	m.wind_speed = 12.0
	m.snap_to_settings()
	m.advance(4.0 * 3600.0)
	_check("sea breeze: a strong wind sweeps it away; off, none", m.get_sea_breeze_at(Vector3(3000, 0, 0)).length() < 0.1, "%.2f m/s" % m.get_sea_breeze_at(Vector3(3000, 0, 0)).length())
	m.sea_breezes = false
	m.queue_free()
	land.queue_free()
	WorldContracts.clear_overrides()
	await get_tree().physics_frame


func _cold_pool_tests() -> void:
	var vs := GDScript.new()
	vs.source_code = "extends Node3D\nfunc get_height(p: Vector3) -> float:\n\treturn 200.0 * (1.0 - exp(-p.x * p.x / (2.0 * 400.0 * 400.0)))\n"
	vs.reload()
	var valley := Node3D.new()
	valley.set_script(vs)
	add_child(valley)
	var c := _new_clock(10, 1.0)
	var m := _new_map()
	m.extent = 4096.0
	m.terrain_source = m.get_path_to(valley)
	m.terrain_wind_enabled = false
	m.sky_clock = m.get_path_to(c)
	m.air_daily_cycle = false
	m.air_follows_climate = false
	m.wind_speed = 1.0
	m.humidity = 0.8
	m.temperature = 6.0
	m.snap_to_settings()
	await get_tree().physics_frame
	m.advance(4.0 * 3600.0)
	var floor_p := Vector3(0, 0, 0)
	var slope_p := Vector3(500, 108, 0)
	var shoulder := Vector3(1500, 200, 0)
	var t_floor: float = m.get_air_temperature_at(floor_p)
	var t_slope: float = m.get_air_temperature_at(slope_p)
	var t_shoulder: float = m.get_air_temperature_at(shoulder)
	var pool: float = m.get_cold_pool_at(floor_p)
	_check("cold pool: a clear calm night pools cold air on the valley floor, warmer up the slope (an inversion)", pool > 4.0 and t_floor < t_slope - 2.0 and m.get_cold_pool_at(shoulder) < 0.2, "pool %.1f C; air %.1f C on the floor, %.1f C 108 m up the slope, %.1f C on the shoulder" % [pool, t_floor, t_slope, t_shoulder])
	var w: WorldWeather = WorldContracts.get_weather()
	var rh_floor: float = w.air_humidity_at(floor_p)
	var rh_shoulder: float = w.air_humidity_at(shoulder)
	var fr_floor: float = m.get_frost_at(floor_p)
	var fr_shoulder: float = m.get_frost_at(shoulder)
	_check("cold pool: the floor's air saturates (valley fog) and frosts first, the contract reads it", rh_floor > 0.98 and rh_shoulder < 0.92 and fr_floor > fr_shoulder + 0.02 and absf(w.air_temperature_at(floor_p) - t_floor) < 0.01, "humidity %.2f on the floor, %.2f on the shoulder; frost %.3f / %.3f mm" % [rh_floor, rh_shoulder, fr_floor, fr_shoulder])
	# The saturated pool fills with radiation fog, flat-topped below the shoulders (a sea of fog seen from above).
	var fog_top: float = w.valley_fog_top_at(floor_p)
	var fog_depth: float = m.get_valley_fog_depth_at(floor_p)
	var fog_side: float = w.valley_fog_top_at(Vector3(150, 0, 0))
	var fog_up: float = w.valley_fog_top_at(Vector3(300, 0, 0))
	_check("valley fog: the saturated pool fills with fog, its top level across the valley; the slopes above it and the shoulders clear", fog_depth > 20.0 and fog_top < 200.0 and absf(fog_side - fog_top) < 3.0 and fog_up == -INF and w.valley_fog_top_at(shoulder) == -INF, "%.0f m deep on the floor, top at %.0f m there and %.0f m 150 m across (ground 14 m); clear at 300 m (ground 49 m) and on the shoulder" % [fog_depth, fog_top, fog_side])
	var fw_floor: float = w.fog_water_at(floor_p)
	var fw_shoulder: float = w.fog_water_at(shoulder)
	_check("valley fog: what stands in it stands in cloud water (fog_water_at: the drip under trees, rime below 0 C), the shoulders above it none", fw_floor > 0.05 and fw_floor < 0.4 and fw_shoulder == 0.0, "%.2f g/m3 on the floor, %.2f on the shoulder" % [fw_floor, fw_shoulder])
	m.wind_speed = 8.0
	m.snap_to_settings()
	m.advance(2.0 * 3600.0)
	_check("valley fog: a wind lifts it with the pool", m.get_valley_fog_depth_at(floor_p) < 1.0, "%.1f m left" % m.get_valley_fog_depth_at(floor_p))
	var windy: float = m.get_cold_pool_at(floor_p)
	_check("cold pool: a wind mixes the pool out", windy < 0.5, "pool %.2f C after 2 hours at 8 m/s" % windy)
	m.wind_speed = 1.0
	m.cold_pools = false
	m.snap_to_settings()
	m.advance(600.0)
	_check("cold pool: off, the floor has the free air's temperature", m.get_cold_pool_at(floor_p) == 0.0 and absf(m.get_air_temperature_at(floor_p) - 6.0) < 0.05, "%.2f C" % m.get_air_temperature_at(floor_p))
	m.queue_free()
	c.queue_free()
	valley.queue_free()
	await get_tree().physics_frame


# Rime: a summit in supercooled cloud and a westerly wind; the deposit grows into the wind and goes in a thaw.
func _rime_tests() -> void:
	WorldContracts.clear_overrides()
	var m := _new_map()
	m.ground_height = 1200.0
	m.cloud_base_height = 1000.0
	m.cloud_cover = 1.0
	m.wind_speed = 10.0
	m.wind_direction = Vector2(1, 0)
	m.temperature = -6.0
	m.humidity = 0.98
	m.air_follows_climate = false
	m.snap_to_settings()
	await get_tree().physics_frame
	var w: WorldWeather = WorldContracts.get_weather()
	var at := Vector3(0, 1200, 0)
	# The deck's water varies as its cells drift over the summit (0.14 to 0.39 g/m3 here), so the expected deposit is
	# the rate summed over the run, not six hours of whatever the last moment holds.
	var expected := 0.0
	var lwc_sum := 0.0
	for k in 36:
		m.advance(600.0)
		var l: float = w.fog_water_at(at)
		lwc_sum += l
		expected += WeatherMap3D.rime_accretion_rate(l, 10.0, -6.0) / 6.0
	var lwc: float = lwc_sum / 36.0
	var r: Vector3 = w.rime_at(at)
	_check("rime: a summit in supercooled cloud grows rime into the wind (Makkonen 2000), the rate summed over the run", r.length() > 5.0 and r.x < -0.95 * r.length() and absf(r.length() - expected) < 0.2 * expected + 1.0, "%.1f mm toward (%.2f, %.2f) in 6 h of %.2f g/m3 mean cloud at 10 m/s (%.1f mm expected)" % [r.length(), r.x / maxf(r.length(), 1e-4), r.z / maxf(r.length(), 1e-4), lwc, expected])
	var warm: float = WeatherMap3D.rime_accretion_rate(lwc, 10.0, 0.5)
	m.cloud_base_height = 2500.0
	m.temperature = 4.0
	m.snap_to_settings()
	m.advance(6.0 * 3600.0)
	var left: float = w.rime_at(at).length()
	_check("rime: none grows above freezing (wet growth is glaze), and a thaw out of the cloud sheds it", warm == 0.0 and left < 0.5, "%.2f mm/h at +0.5 C; %.2f mm left after 6 h at +4 C" % [warm, left])
	m.rime = false
	_check("rime: off, none", w.rime_at(at) == Vector3(), "")
	m.queue_free()
	await get_tree().physics_frame


# The drawn ground's relief over the heightfield (WorldGround.relief_at): nothing with no producer, a stub's answer
# with one (Landscape3D fills it from its cliff and bank relief).


# Late frost (WeatherMap3D.late_frost): a clear calm spring night pools air below -2 C on the valley floor; the new
# leaves of the species already out there brown (TreeGenerator), those on the slopes above and those still in bud
# do not, and the second flush replaces them over three to six weeks.
func _late_frost_tests() -> void:
	var vs := GDScript.new()
	vs.source_code = "extends Node3D\nfunc get_height(p: Vector3) -> float:\n\treturn 200.0 * (1.0 - exp(-p.x * p.x / (2.0 * 400.0 * 400.0)))\n"
	vs.reload()
	var valley := Node3D.new()
	valley.set_script(vs)
	add_child(valley)
	var c := _new_clock(4, 2.0)
	c.day = 5
	var m := _new_map()
	m.extent = 4096.0
	m.terrain_source = m.get_path_to(valley)
	m.terrain_wind_enabled = false
	m.sky_clock = m.get_path_to(c)
	m.air_daily_cycle = false
	m.air_follows_climate = false
	m.wind_speed = 1.0
	m.humidity = 0.6
	m.temperature = 2.0
	m.snap_to_settings()
	await get_tree().physics_frame
	m.advance(4.0 * 3600.0)
	var floor_p := Vector3(0, 0, 0)
	var shoulder := Vector3(1500, 200, 0)
	var w: WorldWeather = WorldContracts.get_weather()
	var lf: Vector3 = m.get_leaf_frost_at(floor_p)
	var s_floor: Dictionary = w.season_at(floor_p)
	var s_top: Dictionary = w.season_at(shoulder)
	var birch_floor: Dictionary = TreeGenerator.get_leaf_season(TreeGenerator.PRESET_BIRCH, s_floor)
	var birch_top: Dictionary = TreeGenerator.get_leaf_season(TreeGenerator.PRESET_BIRCH, s_top)
	var ash_floor: Dictionary = TreeGenerator.get_leaf_season(TreeGenerator.PRESET_ASH, s_floor)
	print("late frost: air %.1f C floor, %.1f shoulder; event %s; forcing %.0f; birch out %.2f, ash out %.2f" % [m.get_air_temperature_at(floor_p), m.get_air_temperature_at(shoulder), lf, float(s_floor.get("forcing", 0.0)), float(birch_floor.leaf_out), float(ash_floor.leaf_out)])
	_check("late frost: the night's pool kills the young birch leaves on the valley floor, none on the shoulder above it", float(birch_floor.frost_browned) > 0.5 and float(birch_top.frost_browned) == 0.0,
			"%.2f browned on the floor (air %.1f C), %.2f on the shoulder (%.1f C)" % [birch_floor.frost_browned, m.get_air_temperature_at(floor_p), birch_top.frost_browned, m.get_air_temperature_at(shoulder)])
	_check("late frost: ash, still in bud that night, comes through", float(ash_floor.frost_browned) == 0.0, "%.2f" % ash_floor.frost_browned)
	m.temperature = 12.0
	m.snap_to_settings()
	m.advance(2.0 * 86400.0)
	var s_later: Dictionary = w.season_at(floor_p)
	var aged := s_later.duplicate()
	aged["leaf_frost_days"] = 45.0
	var later: Dictionary = TreeGenerator.get_leaf_season(TreeGenerator.PRESET_BIRCH, aged)
	_check("late frost: the mark keeps through mild days, and the second flush has replaced the browned leaves six weeks on",
			absf(float(s_later.get("leaf_frost_days", -1.0)) - 2.0) < 0.3 and float(TreeGenerator.get_leaf_season(TreeGenerator.PRESET_BIRCH, s_later).frost_browned) > 0.5 and float(later.frost_browned) == 0.0,
			"%.1f days on; %.2f browned at 45 days" % [float(s_later.get("leaf_frost_days", -1.0)), later.frost_browned])
	m.late_frost = false
	_check("late frost: off, no mark", m.get_leaf_frost_at(floor_p).z < 0.0)
	m.queue_free()
	c.queue_free()
	valley.queue_free()
	await get_tree().physics_frame


# Foehn (WeatherMap3D.foehn_winds): a moist wind across a 1500 m range rains out on the windward side and comes
# down the lee several K warmer and far drier under a gap in the cloud; a dry wind warms the lee by drawdown alone;
# a light wind none.
func _foehn_tests() -> void:
	var rs := GDScript.new()
	rs.source_code = "extends Node3D\nfunc get_height(p: Vector3) -> float:\n\treturn 1500.0 * exp(-p.x * p.x / (2.0 * 3000.0 * 3000.0))\n"
	rs.reload()
	var ridge := Node3D.new()
	ridge.set_script(rs)
	add_child(ridge)
	var c := _new_clock(3, 12.0)
	var m := _new_map()
	m.extent = 32768.0
	m.terrain_source = m.get_path_to(ridge)
	m.terrain_wind_enabled = false
	m.sky_clock = m.get_path_to(c)
	m.air_daily_cycle = false
	m.air_follows_climate = false
	m.wind_direction = Vector2(1, 0)
	m.wind_speed = 10.0
	m.humidity = 0.95
	m.temperature = 10.0
	m.cloud_cover = 0.8
	m.snap_to_settings()
	await get_tree().physics_frame
	m.advance(3.0 * 3600.0)
	var lee := Vector3(8000, 0, 0)
	var wind := Vector3(-8000, 0, 0)
	lee.y = 1500.0 * exp(-lee.x * lee.x / (2.0 * 3000.0 * 3000.0))
	wind.y = lee.y
	var w: WorldWeather = WorldContracts.get_weather()
	var t_lee: float = w.air_temperature_at(lee)
	var t_wind: float = w.air_temperature_at(wind)
	var rh_lee: float = w.air_humidity_at(lee)
	var rh_wind: float = w.air_humidity_at(wind)
	var cc_lee: float = m.get_cloud_cover_at(lee)
	var cc_wind: float = m.get_cloud_cover_at(wind)
	_check("foehn: a moist wind across the range comes down the lee warm and dry (Elvidge and Renfrew 2016), the contract carries it",
			t_lee > t_wind + 5.0 and rh_lee < rh_wind - 0.35,
			"lee %.1f C at %.0f%%, windward %.1f C at %.0f%% (same height %.0f m)" % [t_lee, rh_lee * 100.0, t_wind, rh_wind * 100.0, lee.y])
	_check("foehn: a gap opens in the cloud over the lee", cc_lee < cc_wind - 0.3, "cover %.2f lee, %.2f windward" % [cc_lee, cc_wind])
	m.humidity = 0.4
	m.snap_to_settings()
	m.advance(4.0 * 3600.0)
	var dry: float = w.air_temperature_at(lee) - w.air_temperature_at(wind)
	_check("foehn: dry air warms the lee by drawdown alone, about 3 K a km of descent", dry > 3.0 and dry < 6.0, "%.1f K over %.0f m of descent" % [dry, 1500.0 - lee.y])
	m.wind_speed = 3.0
	m.snap_to_settings()
	m.advance(4.0 * 3600.0)
	var calm: float = w.air_temperature_at(lee) - w.air_temperature_at(wind)
	_check("foehn: a light wind brings none down", absf(calm) < 0.3, "%.2f K" % calm)
	m.queue_free()
	c.queue_free()
	ridge.queue_free()
	await get_tree().physics_frame


# Along-valley winds (WeatherMap3D.valley_winds): a valley 250 m deep rising toward +x; a sunny calm afternoon blows
# up it, a clear calm night down it, the plain beside none, a wind sweeps it away.
func _valley_wind_tests() -> void:
	var vs := GDScript.new()
	vs.source_code = "extends Node3D\nfunc get_height(p: Vector3) -> float:\n\treturn 0.02 * p.x + 250.0 * (1.0 - exp(-p.z * p.z / (2.0 * 600.0 * 600.0)))\n"
	vs.reload()
	var valley := Node3D.new()
	valley.set_script(vs)
	add_child(valley)
	var c := _new_clock(7, 13.0)
	var m := _new_map()
	m.extent = 8192.0
	m.terrain_source = m.get_path_to(valley)
	m.terrain_wind_enabled = false
	m.sky_clock = m.get_path_to(c)
	m.air_daily_cycle = false
	m.air_follows_climate = false
	m.wind_speed = 1.0
	m.humidity = 0.5
	m.temperature = 22.0
	m.snap_to_settings()
	await get_tree().physics_frame
	m.advance(6.0 * 3600.0)
	var floor_p := Vector3(0, 0, 0)
	var plain := Vector3(0, 250, 3000)
	var w: WorldWeather = WorldContracts.get_weather()
	var day: Vector3 = m.get_valley_wind_at(floor_p)
	var day_plain: Vector3 = m.get_valley_wind_at(plain)
	var wind10: Vector3 = w.wind_at(floor_p + Vector3(0, 10, 0)) - m.get_wind_at(floor_p + Vector3(0, 10, 0)) # the contract is the map's
	_check("valley winds: a sunny calm afternoon blows up the valley (Whiteman 2000), a few m/s, none over the plain beside it",
			day.x > 2.0 and absf(day.z) < 0.5 and day_plain.length() < 0.2 and wind10.length() < 0.01,
			"%.1f m/s toward (%.2f, %.2f) on the floor; %.2f m/s on the plain" % [day.length(), day.normalized().x, day.normalized().z, day_plain.length()])
	var wind_floor: Vector3 = m.get_wind_at(floor_p + Vector3(0, 10, 0))
	_check("valley winds: in the map's wind (smoke, fog and every wind reader take it)", wind_floor.x > 2.0, "wind at 10 m %s" % wind_floor)
	c.time_of_day = 2.0
	m.advance(6.0 * 3600.0)
	var night: Vector3 = m.get_valley_wind_at(floor_p)
	_check("valley winds: a clear calm night turns it down the valley", night.x < -1.5, "%.1f m/s toward x %.2f" % [night.length(), signf(night.x)])
	m.wind_speed = 12.0
	m.snap_to_settings()
	m.advance(4.0 * 3600.0)
	var windy: Vector3 = m.get_valley_wind_at(floor_p)
	m.valley_winds = false
	_check("valley winds: a strong wind sweeps them away; off, none", windy.length() < 0.3 and m.get_valley_wind_at(floor_p).length() == 0.0, "%.2f m/s in a 12 m/s wind" % windy.length())
	m.queue_free()
	c.queue_free()
	valley.queue_free()
	await get_tree().physics_frame


# Flow emitters' smoke to the regional field (PhysXFlowEmitter3D.regional_smoke, WorldFire.smoke_sources): a
# campfire on a valley floor on a clear calm night fills the cold pool with its smoke; a cold emitter (dust, mist)
# and one whose owner reports its own smoke add none.
func _flow_smoke_tests() -> void:
	if not ClassDB.class_exists("PhysXFlowEmitter3D"):
		_skip("flow smoke", "needs the PhysX module with Flow")
		return
	var vs := GDScript.new()
	vs.source_code = "extends Node3D\nfunc get_height(p: Vector3) -> float:\n\treturn 200.0 * (1.0 - exp(-p.x * p.x / (2.0 * 400.0 * 400.0)))\n"
	vs.reload()
	var valley := Node3D.new()
	valley.set_script(vs)
	add_child(valley)
	var c := _new_clock(10, 1.0)
	var m := _new_map()
	m.extent = 4096.0
	m.terrain_source = m.get_path_to(valley)
	m.terrain_wind_enabled = false
	m.sky_clock = m.get_path_to(c)
	m.air_daily_cycle = false
	m.air_follows_climate = false
	m.wind_speed = 1.0
	m.humidity = 0.6
	m.temperature = 6.0
	m.snap_to_settings()
	var fire: Node3D = ClassDB.instantiate("PhysXFlowEmitter3D")
	fire.radius = 0.5
	fire.velocity = Vector3(0, 2, 0)
	fire.temperature = 1.0
	fire.smoke = 1.0
	add_child(fire)
	fire.global_position = Vector3(0, 0.3, 0)
	var dust: Node3D = ClassDB.instantiate("PhysXFlowEmitter3D")
	dust.temperature = 0.0
	dust.smoke = 2.0
	add_child(dust)
	dust.global_position = Vector3(30, 0.3, 0)
	await get_tree().physics_frame
	var srcs: PackedVector4Array = WorldContracts.get_fire().smoke_sources()
	var rate: float = fire.get_regional_smoke_rate()
	_check("flow smoke: a hot emitter's smoke goes on the fire contract at a campfire's rate (some mg/s), a cold one's not",
			srcs.size() == 1 and absf(srcs[0].w - rate) < 1e-9 and rate > 2e-6 and rate < 2e-5 and dust.get_regional_smoke_rate() == 0.0,
			"%d source(s), %.1f mg/s" % [srcs.size(), rate * 1e6])
	m.advance(3.0 * 3600.0)
	var w: WorldWeather = WorldContracts.get_weather()
	var low: float = w.smoke_concentration_at(Vector3(0, 3, 0))
	var high: float = w.smoke_concentration_at(Vector3(0, 400, 0))
	_check("flow smoke: the campfire's smoke fills the night's cold pool on the valley floor, little above it",
			low > 1e-6 and low > 20.0 * high,
			"%.1f ug/m3 at 3 m, %.2f ug/m3 at 400 m" % [low * 1e6, high * 1e6])
	fire.regional_smoke = false
	_check("flow smoke: off on the emitter, none on the contract", WorldContracts.get_fire().smoke_sources().size() == 0)
	fire.queue_free()
	dust.queue_free()
	m.queue_free()
	c.queue_free()
	valley.queue_free()
	await get_tree().physics_frame
	_check("flow smoke: the emitters' provider leaves with the last of them", not WorldContracts.get_fire().has_provider())

# The last flood's mark from its real producers (WorldWater.high_water_at): a river's sections and a lake fed over a
# weir keep one, the sea its storm strandline (Stockdon 2006 run-up); the contract hands the river's on to a reader (GrassField3D's flood wash).
func _high_water_tests() -> void:
	if not ClassDB.class_exists("PhysXRiver3D") or not ClassDB.class_exists("GrassField3D"):
		_skip("high-water marks", "needs the PhysX module and the vegetation")
		return
	var ground := StaticBody3D.new()
	var shape := CollisionShape3D.new()
	var box := BoxShape3D.new()
	box.size = Vector3(600, 2, 400)
	shape.shape = box
	shape.position = Vector3(0, -1, 0)
	ground.add_child(shape)
	add_child(ground)
	var r := PhysXRiver3D.new()
	var c := Curve3D.new()
	for k in 7:
		c.add_point(Vector3(0, 0.0 - 0.1 * k, -60.0 + 20.0 * k))
	r.curve = c
	r.discharge = 5.0
	r.step_length = 2.0
	r.rain_response = false
	add_child(r)
	var lake := PhysXWaterSurface3D.new()
	lake.domain_size = Vector2(40, 40)
	lake.position = Vector3(150.0, 0.0, 0.0)
	add_child(lake)
	lake.set_outflow(1234, Vector3(170.0, 0.0, 0.0), Vector3(1, 0, 0), 4.0, 0.0, 1.0)
	lake.catchment_inflow = 2.0
	lake.level_from_flows = true
	var sea := PhysXWaterSurface3D.new()
	sea.domain_size = Vector2(60, 60)
	sea.position = Vector3(-200.0, 0.0, 0.0)
	add_child(sea)
	for i in 5:
		await get_tree().physics_frame
	r.rebuild()
	await get_tree().physics_frame
	var water := WorldContracts.get_water()
	var head := r.to_global(c.sample_baked(30.0))
	var at_lake := Vector3(150.0, 0.0, 5.0)
	var at_sea := Vector3(-200.0, 0.0, 5.0)
	var hr: Vector4 = water.high_water_at(head)
	var hl: Vector4 = water.high_water_at(at_lake)
	var hs: Vector4 = water.high_water_at(at_sea)
	_check("high-water marks: the river's sections and the lake keep the last flood's mark through WorldWater, the sea its strandline",
			hr.is_equal_approx(r.get_high_water_at(head)) and hr.x > r.sample_height(head) and hl.is_equal_approx(lake.get_high_water_at(at_lake)) and hl.x > lake.global_position.y + lake.water_level and hs.is_equal_approx(sea.get_high_water_at(at_sea)) and hs.x > sea.global_position.y + sea.water_level,
			"river %.2f m over its surface, lake %.3f m over its level, sea %s" % [hr.x - r.sample_height(head), hl.x - lake.global_position.y - lake.water_level, hs])
	var grass := GrassField3D.new()
	var bank := Vector3(head.x + 3.0, hr.x - 0.05, head.z)
	var wash: Vector3 = grass.get_flood_wash_at(bank)
	var above: Vector3 = grass.get_flood_wash_at(Vector3(bank.x, hr.x + 0.5, bank.z))
	_check("high-water marks: grass on the bank under the river's mark lies washed, none above it", wash.z >= 0.0 and above.z < 0.0,
			"under: %s, above: %s" % [wash, above])
	grass.free()
	for n in [r, lake, sea, ground]:
		n.queue_free()
	await get_tree().physics_frame

func _relief_contract_tests() -> void:
	# The landscape of the test before is only freed at the end of the frame; until then it answers for the ground.
	await get_tree().process_frame
	WorldContracts.clear_overrides()
	var none: Vector2 = WorldContracts.get_ground().relief_at(Vector3(10, 0, 10))
	var stub := GDScript.new()
	stub.source_code = "extends WorldGround\nfunc _relief_at(p: Vector3) -> Vector2:\n\treturn Vector2(0.25, 0.8) if p.x > 0.0 else Vector2()\n"
	stub.reload()
	WorldContracts.set_ground(stub.new())
	var r: Vector2 = WorldContracts.get_ground().relief_at(Vector3(10, 0, 10))
	WorldContracts.clear_overrides()
	_check("relief contract: (0, 0) with no producer, a stub's relief with one", none == Vector2() and r.is_equal_approx(Vector2(0.25, 0.8)), "none %s, stub %s" % [none, r])
	# Landscape3D answers it from its bank relief: a 45 degree soil bank between flats (terrain 57b253b5).
	var img := Image.create(64, 64, false, Image.FORMAT_RF)
	for j in 64:
		for i in 64:
			img.set_pixel(i, j, Color(clampf(float(i) * 2.0 - 40.0, 0.0, 40.0), 0, 0))
	var land := Landscape3D.new()
	land.height_image = img
	land.spacing = 2.0
	add_child(land)
	land.rebuild()
	land.load_all_heights()
	var on_bank := 0.0
	var share := 0.0
	for k in 40:
		var q := Vector3(48.0 + float(k % 8) * 3.1, 0.0, 20.0 + float(k / 8) * 9.7)
		var rv: Vector2 = WorldContracts.get_ground().relief_at(q)
		on_bank = maxf(on_bank, absf(rv.x))
		share = maxf(share, rv.y)
	var flat: Vector2 = WorldContracts.get_ground().relief_at(Vector3(110, 0, 60))
	land.queue_free()
	_check("relief contract: Landscape3D's bank relief answers on a 45 degree bank, none on the flat", on_bank > 0.05 and on_bank < 2.0 and share > 0.3 and flat == Vector2(), "up to %.2f m over the heightfield, share %.2f; flat %s" % [on_bank, share, flat])


# Salt bloom on the terrain's sea cliffs: a rock wall (TerrainMaterial3D, steep faces are rock) under the spray's salt
# (weather_spray_map G) and without it.
func _salt_scene(p_pt: bool) -> Node3D:
	var root := Node3D.new()
	add_child(root)
	var env := WorldEnvironment.new()
	env.environment = Environment.new()
	env.environment.background_mode = Environment.BG_COLOR
	env.environment.background_color = Color(0.5, 0.6, 0.75)
	env.environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.environment.ambient_light_color = Color(0.6, 0.6, 0.65)
	env.environment.ambient_light_energy = 0.5
	env.environment.tonemap_mode = Environment.TONE_MAPPER_AGX
	if p_pt:
		env.environment.pathtracing_samples_per_pixel = 16
		env.environment.pathtracing_max_bounces = 2
	root.add_child(env)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-35, 30, 0)
	root.add_child(sun)
	var wall := MeshInstance3D.new()
	var bm := BoxMesh.new()
	bm.size = Vector3(8, 4, 0.5)
	wall.mesh = bm
	wall.position = Vector3(0, 2, -3)
	wall.material_override = TerrainMaterial3D.new()
	root.add_child(wall)
	var cam := Camera3D.new()
	cam.position = Vector3(0, 2, 2)
	root.add_child(cam)
	cam.make_current()
	var img := Image.create(4, 4, false, Image.FORMAT_RG8)
	img.fill(Color(0, 0.6, 0)) # about 9 g/m2 of salt
	RenderingServer.global_shader_parameter_set("weather_spray_map", ImageTexture.create_from_image(img))
	RenderingServer.global_shader_parameter_set("weather_spray_rect", Vector4(-50, -50, 100, 100))
	return root


func _salt_view(path: String, salt: bool, pt: bool) -> void:
	get_viewport().size = Vector2i(640, 360) if pt else Vector2i(1280, 720)
	var root := _salt_scene(pt)
	if not salt:
		RenderingServer.global_shader_parameter_set("weather_spray_rect", Vector4(0, 0, 0, 0))
	for i in 20:
		await RenderingServer.frame_post_draw
	if pt:
		(root.get_child(0) as WorldEnvironment).environment.pathtracing_enabled = true
		for i in 40:
			await RenderingServer.frame_post_draw
	get_viewport().get_texture().get_image().save_png(path)
	print("saved ", path)


func _salt_bloom_tests() -> void:
	if not ClassDB.class_exists("TerrainMaterial3D") or DisplayServer.get_name() == "headless":
		_skip("salt bloom", "needs a rendering device")
		return
	var root := _salt_scene(false)
	for i in 20:
		await RenderingServer.frame_post_draw
	var salted := _centre_luminance(get_viewport().get_texture().get_image())
	RenderingServer.global_shader_parameter_set("weather_spray_rect", Vector4(0, 0, 0, 0))
	for i in 5:
		await RenderingServer.frame_post_draw
	var bare := _centre_luminance(get_viewport().get_texture().get_image())
	root.queue_free()
	await get_tree().process_frame
	_check("salt bloom: the spray's salt crusts the sea cliff's dry rock white (terrain material), none without salt", salted > 1.2 * bare, "centre luminance %.3f salted, %.3f bare" % [salted, bare])


# The rain a face catches (BaseMaterial3D.get_surface_rain_shader_code()): one quad split in four, each quarter read
# with a fixed normal: a level roof, a wall facing into the wind, a wall facing away, a wall the wind runs along.
func _surface_rain_tests() -> void:
	if DisplayServer.get_name() == "headless":
		_skip("surface rain", "needs a rendering device")
		return
	var m := _new_map()
	m.wind_speed = 8.0
	m.wind_direction = Vector2(1, 0)
	m.temperature = 15.0
	m.humidity = 0.9
	m.rain_rate = 5.0
	m.cloud_cover = 1.0
	m.air_follows_climate = false
	m.snap_to_settings()
	m.advance(1.0)
	var sh := Shader.new()
	sh.code = "shader_type spatial;\nrender_mode unshaded;\n" + BaseMaterial3D.get_surface_rain_shader_code() + """
void fragment() {
	vec3 wp = (INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xyz;
	int q = int(SCREEN_UV.x * 4.0);
	vec3 n = q == 0 ? vec3(0.0, 1.0, 0.0) : q == 1 ? vec3(-1.0, 0.0, 0.0) : q == 2 ? vec3(1.0, 0.0, 0.0) : vec3(0.0, 0.0, 1.0);
	vec4 r = weather_surface_rain(wp, n);
	ALBEDO = vec3(r.x / 20.0, r.y, length(r.zw) / 3.0);
}
"""
	var mat := ShaderMaterial.new()
	mat.shader = sh
	var quad := MeshInstance3D.new()
	var qm := QuadMesh.new()
	qm.size = Vector2(400, 400)
	quad.mesh = qm
	quad.material_override = mat
	add_child(quad)
	var cam := Camera3D.new()
	cam.position = Vector3(0, 0, 10)
	cam.fov = 120.0
	add_child(cam)
	cam.make_current()
	for i in 10:
		await RenderingServer.frame_post_draw
	var img := get_viewport().get_texture().get_image()
	var vals: Array = []
	for k in 4:
		vals.append(img.get_pixel(int(img.get_width() * (k + 0.5) / 4.0), img.get_height() / 2).srgb_to_linear())
	var w: WorldWeather = WorldContracts.get_weather()
	var rain: float = w.rainfall_at(Vector3())
	var wind: Vector3 = m.get_wind_at(Vector3(), 10.0)
	var driven: float = 2.0 / 9.0 * wind.length() * pow(rain, 8.0 / 9.0)
	var roof: float = vals[0].r * 20.0
	var windward: float = vals[1].r * 20.0
	var leeward: float = vals[2].r * 20.0
	var side_push: float = vals[3].b * 3.0
	_check("surface rain: a roof catches the rain, a wall into the wind the driven rain (ISO 15927-3), a lee wall none; the wind pushes drops along a wall it runs along",
			absf(roof - rain) < 0.15 * rain + 0.1 and absf(windward - driven) < 0.3 * driven + 0.1 and leeward < 0.05 and windward > 1.0 and side_push > 0.3 and vals[1].b < 0.03,
			"rain %.2f mm/h, roof %.2f, windward %.2f (ISO %.2f at %.1f m/s), leeward %.2f; push %.2f along the side wall, %.2f square to it" % [rain, roof, windward, driven, wind.length(), leeward, side_push, vals[1].b * 3.0])
	# A downpour pools on level faces (the weather's puddle), none on a steep one.
	m.rain_rate = 40.0
	m.advance(1800.0)
	mat.shader.code = mat.shader.code.replace("ALBEDO = vec3(r.x / 20.0, r.y, length(r.zw) / 3.0);", "ALBEDO = vec3(weather_surface_puddle(wp, q == 0 ? n : normalize(vec3(-0.5, 1.0, 0.0))) / 20.0);")
	for i in 5:
		await RenderingServer.frame_post_draw
	img = get_viewport().get_texture().get_image()
	var level: float = img.get_pixel(int(img.get_width() * 0.125), img.get_height() / 2).srgb_to_linear().r * 20.0
	var steep: float = img.get_pixel(int(img.get_width() * 0.375), img.get_height() / 2).srgb_to_linear().r * 20.0
	var pooled: float = m.get_puddle_at(Vector3())
	# Each face holds its depression storage of the pool (Wallingford Procedure, 0.071 mm / sqrt(slope)).
	var hold_level: float = minf(pooled, WeatherMap3D.depression_storage(0.0))
	var hold_steep: float = minf(pooled, WeatherMap3D.depression_storage(0.5))
	_check("surface rain: the weather's pooled water stands on a face to its depression storage, deeper on a level face than a 27 degree one", absf(level - hold_level) < 0.15 * hold_level + 0.1 and pooled > 1.0 and absf(steep - hold_steep) < 0.05 and steep < 0.5 * level,
			"pooled %.2f mm; level face %.2f mm (holds %.2f), steep face %.2f mm (holds %.2f)" % [pooled, level, hold_level, steep, hold_steep])
	quad.queue_free()
	cam.queue_free()
	m.queue_free()
	await get_tree().process_frame


# A block in a wind-driven downpour (wind to +x): its left face is windward and runs with streaks, its right face is
# in the lee. With rain_off the same block dry.
func _wall_rain_scene(rain_off: bool, pt: bool) -> Node3D:
	var root := Node3D.new()
	add_child(root)
	var m := _new_map()
	m.reparent(root)
	m.wind_speed = 0.0 if rain_off else 9.0
	m.wind_direction = Vector2(1, 0)
	m.temperature = 12.0
	m.humidity = 0.95
	m.rain_rate = 0.0 if rain_off else 8.0
	m.cloud_cover = 1.0
	m.air_follows_climate = false
	m.snap_to_settings()
	m.advance(1.0)
	var env := WorldEnvironment.new()
	env.environment = Environment.new()
	env.environment.background_mode = Environment.BG_COLOR
	env.environment.background_color = Color(0.5, 0.53, 0.57)
	env.environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.environment.ambient_light_color = Color(0.55, 0.58, 0.62)
	env.environment.ambient_light_energy = 0.9
	env.environment.tonemap_mode = Environment.TONE_MAPPER_AGX
	if pt:
		env.environment.pathtracing_samples_per_pixel = 16
		env.environment.pathtracing_max_bounces = 2
	root.add_child(env)
	root.set_meta("env", env)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-50, 10, 0)
	sun.light_energy = 0.5
	root.add_child(sun)
	var mat := StandardMaterial3D.new()
	mat.albedo_color = Color(0.62, 0.58, 0.52)
	var tex := NoiseTexture2D.new()
	tex.width = 512
	tex.height = 512
	tex.seamless = true
	tex.noise = FastNoiseLite.new()
	tex.noise.frequency = 0.05
	tex.color_ramp = Gradient.new()
	tex.color_ramp.set_color(0, Color(0.8, 0.8, 0.8))
	tex.color_ramp.set_color(1, Color(1, 1, 1))
	mat.albedo_texture = tex
	mat.uv1_triplanar = true
	mat.uv1_scale = Vector3(0.5, 0.5, 0.5)
	mat.roughness = 0.9
	mat.wetness_enabled = true
	mat.wetness_porosity = 0.7
	var block := MeshInstance3D.new()
	var bm := BoxMesh.new()
	bm.size = Vector3(4, 4, 4)
	block.mesh = bm
	block.material_override = mat
	block.rotation_degrees = Vector3(0, 45, 0)
	block.position = Vector3(0, 2, 0)
	root.add_child(block)
	var floor_mi := MeshInstance3D.new()
	var pm := PlaneMesh.new()
	pm.size = Vector2(40, 40)
	floor_mi.mesh = pm
	floor_mi.material_override = mat
	root.add_child(floor_mi)
	var cam := Camera3D.new()
	cam.position = Vector3(0, 2.6, 9.0)
	cam.rotation_degrees = Vector3(-6, 0, 0)
	cam.fov = 50.0
	root.add_child(cam)
	cam.make_current()
	root.set_meta("cam", cam)
	return root


func _wall_rain_view(path: String, rain_off: bool, pt: bool) -> void:
	get_viewport().size = Vector2i(640, 360) if pt else Vector2i(1280, 720)
	var root := _wall_rain_scene(rain_off, pt)
	for i in 30:
		await RenderingServer.frame_post_draw
	if pt:
		root.get_meta("env").environment.pathtracing_enabled = true
		for i in 60:
			await RenderingServer.frame_post_draw
	get_viewport().get_texture().get_image().save_png(path)
	print("saved ", path)


func _face_luminance(img: Image, cam: Camera3D, at: Vector3) -> float:
	var c := cam.unproject_position(at)
	var sx := float(img.get_width()) / float(get_viewport().get_visible_rect().size.x)
	var sum := 0.0
	var n := 0
	for dy in range(-20, 21, 2):
		for dx in range(-20, 21, 2):
			sum += img.get_pixel(clampi(int(c.x * sx) + dx, 0, img.get_width() - 1), clampi(int(c.y * sx) + dy, 0, img.get_height() - 1)).get_luminance()
			n += 1
	return sum / n


func _wall_rain_tests() -> void:
	if DisplayServer.get_name() == "headless":
		_skip("wall rain", "needs a rendering device")
		return
	var lum := []
	for off in [true, false]:
		var root := _wall_rain_scene(off, false)
		for i in 20:
			await RenderingServer.frame_post_draw
		var img := get_viewport().get_texture().get_image()
		var cam: Camera3D = root.get_meta("cam")
		lum.append([_face_luminance(img, cam, Vector3(-1.41, 2.2, 1.41)), _face_luminance(img, cam, Vector3(1.41, 2.2, 1.41))])
		root.queue_free()
		await get_tree().process_frame
	var wind_drop: float = lum[1][0] / lum[0][0]
	var lee_drop: float = lum[1][1] / lum[0][1]
	_check("wall rain: a windward wall runs dark with the driven rain, the lee wall stays far drier (BaseMaterial3D wetness)",
			wind_drop < 0.8 and lee_drop > wind_drop + 0.1,
			"windward keeps %.2f of its dry luminance, lee %.2f" % [wind_drop, lee_drop])


# A heavy downpour's haze (visibility about 200 m) seen across a row of dark blocks 20 to 90 m away.
func _curtain_scene(off: bool, pt: bool) -> Node3D:
	var root := Node3D.new()
	add_child(root)
	var env := WorldEnvironment.new()
	env.environment = Environment.new()
	# An overcast sky: the even haze takes its colour (aerial perspective).
	env.environment.background_mode = Environment.BG_SKY
	env.environment.sky = Sky.new()
	var sky_mat := ProceduralSkyMaterial.new()
	sky_mat.sky_top_color = Color(0.42, 0.45, 0.5)
	sky_mat.sky_horizon_color = Color(0.55, 0.57, 0.6)
	sky_mat.ground_horizon_color = Color(0.55, 0.57, 0.6)
	sky_mat.ground_bottom_color = Color(0.2, 0.2, 0.2)
	env.environment.sky.sky_material = sky_mat
	env.environment.tonemap_mode = Environment.TONE_MAPPER_AGX
	if pt:
		env.environment.pathtracing_samples_per_pixel = 16
		env.environment.pathtracing_max_bounces = 2
	root.add_child(env)
	root.set_meta("env", env)
	var m := _new_map()
	m.reparent(root)
	m.wind_speed = 8.0
	m.wind_direction = Vector2(1, 0)
	m.rain_curtains = not off
	m.snap_to_settings()
	m.set_precipitation_extinction(root, 0.02, 0.0, 0.99, Vector3(), 0.0, 7.0)
	# Lit by the overcast sky alone, as a downpour is; a lamp in the haze shows the curtains drifting through its light.
	var lamp := OmniLight3D.new()
	lamp.position = Vector3(6, 4, -8)
	lamp.omni_range = 25.0
	lamp.light_energy = 6.0
	lamp.light_color = Color(1.0, 0.8, 0.55)
	lamp.light_volumetric_fog_energy = 3.0
	root.add_child(lamp)
	var dark := StandardMaterial3D.new()
	dark.albedo_color = Color(0.05, 0.05, 0.05)
	var floor_mi := MeshInstance3D.new()
	var pm := PlaneMesh.new()
	pm.size = Vector2(400, 400)
	floor_mi.mesh = pm
	floor_mi.material_override = dark
	root.add_child(floor_mi)
	for i in 8:
		var b := MeshInstance3D.new()
		var bm := BoxMesh.new()
		bm.size = Vector3(14, 30, 2)
		b.mesh = bm
		b.material_override = dark
		b.position = Vector3(-56 + 16 * i, 15, -20 - 10 * i)
		root.add_child(b)
	var cam := Camera3D.new()
	cam.position = Vector3(0, 3, 10)
	cam.fov = 70.0
	root.add_child(cam)
	cam.make_current()
	return root


func _curtain_view(path: String, off: bool, pt: bool) -> void:
	get_viewport().size = Vector2i(640, 360) if pt else Vector2i(1280, 720)
	var root := _curtain_scene(off, pt)
	for i in 40:
		await RenderingServer.frame_post_draw
	if pt:
		root.get_meta("env").environment.pathtracing_enabled = true
		for i in 60:
			await RenderingServer.frame_post_draw
	get_viewport().get_texture().get_image().save_png(path)
	print("saved ", path)


func _curtain_tests() -> void:
	if DisplayServer.get_name() == "headless":
		_skip("rain curtains", "needs a rendering device")
		return
	# The curtains ride the wind: two frames 3 s apart differ where the haze is in curtains, not where it is even;
	# and the mean haze is the same.
	var stats := []
	for off in [true, false]:
		var root := _curtain_scene(off, false)
		for i in 30:
			await RenderingServer.frame_post_draw
		var a := get_viewport().get_texture().get_image()
		await get_tree().create_timer(3.0).timeout
		for i in 3:
			await RenderingServer.frame_post_draw
		var b := get_viewport().get_texture().get_image()
		var mean := 0.0
		var moved := 0.0
		var n := 0
		for y in range(int(a.get_height() * 0.2), int(a.get_height() * 0.8), 6):
			for x in range(0, a.get_width(), 6):
				var la := a.get_pixel(x, y).get_luminance()
				mean += la
				moved += absf(la - b.get_pixel(x, y).get_luminance())
				n += 1
		stats.append([mean / n, moved / n])
		root.queue_free()
		await get_tree().process_frame
	_check("rain curtains: the downpour's haze moves through the view in curtains on the wind (rain_curtains), its mean that of the even haze",
			stats[1][1] > 4.0 * stats[0][1] + 0.001 and absf(stats[1][0] / stats[0][0] - 1.0) < 0.1,
			"change over 3 s %.4f even, %.4f in curtains; mean %.3f in curtains over the even" % [stats[0][1], stats[1][1], stats[1][0] / stats[0][0]])


# A bright figure behind a wall and under a roof, seen from a high camera; the camera cut-out (BaseMaterial3D,
# camera_cutout globals) opens a hole to it.
func _cutout_scene(off: bool, pt: bool) -> Node3D:
	var root := Node3D.new()
	add_child(root)
	var env := WorldEnvironment.new()
	env.environment = Environment.new()
	env.environment.background_mode = Environment.BG_COLOR
	env.environment.background_color = Color(0.4, 0.45, 0.5)
	env.environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.environment.ambient_light_color = Color(0.6, 0.6, 0.6)
	env.environment.tonemap_mode = Environment.TONE_MAPPER_AGX
	if pt:
		env.environment.pathtracing_samples_per_pixel = 16
		env.environment.pathtracing_max_bounces = 2
	root.add_child(env)
	root.set_meta("env", env)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-55, 30, 0)
	sun.shadow_enabled = true
	root.add_child(sun)
	var grey := StandardMaterial3D.new()
	grey.albedo_color = Color(0.45, 0.43, 0.4)
	var floor_mi := MeshInstance3D.new()
	var pm := PlaneMesh.new()
	pm.size = Vector2(30, 30)
	floor_mi.mesh = pm
	floor_mi.material_override = grey
	root.add_child(floor_mi)
	var wall := MeshInstance3D.new()
	var wm := BoxMesh.new()
	wm.size = Vector3(8, 3, 0.3)
	wall.mesh = wm
	wall.material_override = grey
	wall.position = Vector3(0, 1.5, 1.5)
	root.add_child(wall)
	var roof := MeshInstance3D.new()
	var rm := BoxMesh.new()
	rm.size = Vector3(8, 0.2, 4)
	roof.mesh = rm
	roof.material_override = grey
	roof.position = Vector3(0, 3.1, -0.3)
	root.add_child(roof)
	var figure := MeshInstance3D.new()
	var cm := CapsuleMesh.new()
	cm.radius = 0.3
	cm.height = 1.8
	figure.mesh = cm
	var red := StandardMaterial3D.new()
	red.albedo_color = Color(0.9, 0.1, 0.05)
	figure.material_override = red
	figure.position = Vector3(0, 0.9, 0)
	root.add_child(figure)
	# Two blue blocks in the hole, in front of everything: one keeps out of the cut (camera_cutout off, as a
	# character would), the other is cut like the walls.
	for k in 2:
		var blk := MeshInstance3D.new()
		var bmesh := BoxMesh.new()
		bmesh.size = Vector3(0.6, 0.6, 0.6)
		blk.mesh = bmesh
		var blue := StandardMaterial3D.new()
		blue.albedo_color = Color(0.05, 0.1, 0.9)
		blue.camera_cutout = k == 1
		blk.material_override = blue
		blk.position = Vector3(0.7 if k == 0 else -0.7, 3.8, 3.0)
		root.add_child(blk)
		root.set_meta("block%d" % k, blk.position)
	var cam := Camera3D.new()
	cam.position = Vector3(0, 9, 9)
	cam.rotation_degrees = Vector3(-40, 0, 0)
	cam.fov = 50.0
	root.add_child(cam)
	cam.make_current()
	root.set_meta("cam", cam)
	RenderingServer.global_shader_parameter_set("camera_cutout", Vector4(0, 1.2, 0, 0.0 if off else 2.0))
	RenderingServer.global_shader_parameter_set("camera_cutout_floor", 0.05)
	return root


func _cutout_view(path: String, off: bool, pt: bool) -> void:
	get_viewport().size = Vector2i(640, 360) if pt else Vector2i(1280, 720)
	var root := _cutout_scene(off, pt)
	for i in 30:
		await RenderingServer.frame_post_draw
	if pt:
		root.get_meta("env").environment.pathtracing_enabled = true
		for i in 60:
			await RenderingServer.frame_post_draw
	get_viewport().get_texture().get_image().save_png(path)
	print("saved ", path)


func _red_share(img: Image, cam: Camera3D, at: Vector3) -> float:
	var c := cam.unproject_position(at)
	var sx := float(img.get_width()) / float(get_viewport().get_visible_rect().size.x)
	var red := 0
	var n := 0
	for dy in range(-12, 13, 2):
		for dx in range(-12, 13, 2):
			var px := img.get_pixel(clampi(int(c.x * sx) + dx, 0, img.get_width() - 1), clampi(int(c.y * sx) + dy, 0, img.get_height() - 1))
			if px.r > 2.0 * px.g and px.r > 0.2:
				red += 1
			n += 1
	return float(red) / n


func _blue_share(img: Image, cam: Camera3D, at: Vector3) -> float:
	var c := cam.unproject_position(at)
	var sx := float(img.get_width()) / float(get_viewport().get_visible_rect().size.x)
	var blue := 0
	var n := 0
	for dy in range(-8, 9, 2):
		for dx in range(-8, 9, 2):
			var px := img.get_pixel(clampi(int(c.x * sx) + dx, 0, img.get_width() - 1), clampi(int(c.y * sx) + dy, 0, img.get_height() - 1))
			if px.b > 2.0 * px.g and px.b > 0.2:
				blue += 1
			n += 1
	return float(blue) / n


# Snow under the whole scene, for the sky's near ground.
class SnowGround extends WorldGround:
	func _albedo_at(_p: Vector3) -> Color:
		return Color(0.85, 0.87, 0.9, 1.0)


# Tall grass on a slope rising along x, in 40 mm/h of rain and a 12 m/s wind, under an overcast sky.
func _spray_view(path: String, off: bool, pt: bool) -> void:
	get_viewport().size = Vector2i(640, 360) if pt else Vector2i(1280, 720)
	WorldContracts.clear_overrides()
	WorldContracts.set_ground(SlopeGround.new())
	var root := Node3D.new()
	add_child(root)
	var env := WorldEnvironment.new()
	env.environment = Environment.new()
	env.environment.background_mode = Environment.BG_SKY
	env.environment.sky = Sky.new()
	var sky_mat := ProceduralSkyMaterial.new()
	sky_mat.sky_top_color = Color(0.42, 0.45, 0.5)
	sky_mat.sky_horizon_color = Color(0.55, 0.57, 0.6)
	sky_mat.ground_horizon_color = Color(0.55, 0.57, 0.6)
	sky_mat.ground_bottom_color = Color(0.2, 0.2, 0.2)
	env.environment.sky.sky_material = sky_mat
	env.environment.tonemap_mode = Environment.TONE_MAPPER_AGX
	if pt:
		env.environment.pathtracing_samples_per_pixel = 16
		env.environment.pathtracing_max_bounces = 2
	root.add_child(env)
	root.set_meta("env", env)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-50, 30, 0)
	sun.light_energy = 0.3
	root.add_child(sun)
	var m := _new_map()
	m.reparent(root)
	m.wind_speed = 12.0
	m.wind_direction = Vector2(1, 0)
	m.snap_to_settings()
	var ground_mat := StandardMaterial3D.new()
	ground_mat.albedo_color = Color(0.12, 0.1, 0.07)
	var floor_mi := MeshInstance3D.new()
	var pm := PlaneMesh.new()
	pm.size = Vector2(300, 300)
	floor_mi.mesh = pm
	floor_mi.material_override = ground_mat
	floor_mi.rotation = Vector3(0, 0, atan(0.1))
	root.add_child(floor_mi)
	var grass_mat := StandardMaterial3D.new()
	grass_mat.albedo_color = Color(0.2, 0.3, 0.1)
	var blade := BoxMesh.new()
	blade.size = Vector3(0.04, 1.2, 0.04)
	var mm := MultiMesh.new()
	mm.transform_format = MultiMesh.TRANSFORM_3D
	mm.mesh = blade
	mm.instance_count = 40000
	var rng := RandomNumberGenerator.new()
	rng.seed = 7
	for i in mm.instance_count:
		var x := rng.randf_range(-40.0, 40.0)
		var z := rng.randf_range(-60.0, 6.0)
		var b := Basis(Vector3(rng.randf_range(-1, 1), 0, rng.randf_range(-1, 1)).normalized(), rng.randf_range(0.0, 0.3))
		mm.set_instance_transform(i, Transform3D(b, Vector3(x, 0.1 * x + 0.6, z)))
	var grass := MultiMeshInstance3D.new()
	grass.multimesh = mm
	grass.material_override = grass_mat
	root.add_child(grass)
	var cam := Camera3D.new()
	cam.position = Vector3(0, 3.0, 10)
	cam.rotation_degrees = Vector3(-8, 0, 0)
	if OS.get_cmdline_user_args().has("--spray-top"):
		# From above, as the game's camera: the streaks are seen across, not averaged along a long ray.
		cam.position = Vector3(0, 22.0, 18)
		cam.rotation_degrees = Vector3(-50, 0, 0)
	cam.fov = 60.0
	root.add_child(cam)
	cam.make_current()
	var rain: Node3D = ClassDB.instantiate("RainFall3D")
	rain.rainfall_rate_override = 40.0
	rain.spray_enabled = not off
	if OS.get_cmdline_user_args().has("--spray-nodrops"):
		rain.max_drops = 1
		rain.splashes_enabled = false
	root.add_child(rain)
	for i in 60:
		await RenderingServer.frame_post_draw
	if pt:
		# Frozen (the weather paused) so the raster frame saved beside it shows the same air.
		get_tree().paused = true
		for i in 4:
			await RenderingServer.frame_post_draw
		get_viewport().get_texture().get_image().save_png(path.get_basename() + "_raster.png")
		env.environment.pathtracing_enabled = true
		for i in 60:
			await RenderingServer.frame_post_draw
	get_viewport().get_texture().get_image().save_png(path)
	get_tree().paused = false
	print("saved ", path, " spray at the ground %.4f /m" % m.get_precipitation_extinction_at(Vector3(0, 0.1, 0)))
	WorldContracts.set_ground(null)


# Eddies: curl noise, divergence free with the ground ramp, still at the ground, spread 1 per unit; get_wind_at carries
# eddy_strength times sigma_u of it near the ground and none high up.
func _eddy_tests() -> void:
	var worst := 0.0
	var mean_abs := 0.0
	var at_ground := 0.0
	var sum2 := 0.0
	var rng := RandomNumberGenerator.new()
	rng.seed = 11
	var e := 4e-3 # central differences in single precision: small coordinates and a step well above rounding
	for i in 400:
		var q := Vector3(rng.randf_range(0, 8), rng.randf_range(0.1, 3.9), rng.randf_range(0, 8))
		var c: Vector3 = WeatherMap3D.eddy_curl(q, q.y)
		var dx: float = (WeatherMap3D.eddy_curl(q + Vector3(e, 0, 0), q.y).x - WeatherMap3D.eddy_curl(q - Vector3(e, 0, 0), q.y).x) / (2 * e)
		var dy: float = (WeatherMap3D.eddy_curl(q + Vector3(0, e, 0), q.y + e).y - WeatherMap3D.eddy_curl(q - Vector3(0, e, 0), q.y - e).y) / (2 * e)
		var dz: float = (WeatherMap3D.eddy_curl(q + Vector3(0, 0, e), q.y).z - WeatherMap3D.eddy_curl(q - Vector3(0, 0, e), q.y).z) / (2 * e)
		worst = max(worst, absf(dx + dy + dz))
		mean_abs += (absf(dx) + absf(dz)) / 800.0
		at_ground = max(at_ground, absf(WeatherMap3D.eddy_curl(Vector3(q.x, 1e-3, q.z), 1e-3).y))
		var h: Vector3 = WeatherMap3D.eddy_curl(Vector3(q.x, 1.5, q.z), 1.5)
		sum2 += (h.x * h.x + h.z * h.z) / 800.0
	_check("eddies: curl noise is divergence free with its ground ramp, no air flows into the ground, spread 1",
			worst < 0.01 * mean_abs + 1e-3 and at_ground < 0.01 and absf(sqrt(sum2) - 1.0) < 0.25,
			"worst divergence %.5f against derivatives of %.3f; vertical at the ground %.4f; spread %.2f" % [worst, mean_abs, at_ground, sqrt(sum2)])
	# Measured: sigma_u = 2.4 u* in the surface layer (Panofsky and Dutton 1984). The Kaimal waves stop at two eddy
	# sizes and the eddies carry the spectrum's variance past it, so the two together give sigma_u, no more.
	var m := _new_map()
	m.wind_speed = 10.0
	m.gust_intensity = 1.0
	m.gust_patch_strength = 0.0
	m.snap_to_settings()
	var sigma: float = m.get_sigma_u(10.0)
	var want: float = 2.4 * 0.4 / log(10.0 / m.roughness_length) * 10.0
	var u := PackedFloat32Array()
	for line in 8:
		for i in 6000:
			u.append(m.get_wind_at(Vector3(i * 1.7, 0, line * 900.0), 6.0).x)
	var mu := 0.0
	for v in u:
		mu += v / u.size()
	var sd := 0.0
	for v in u:
		sd += (v - mu) * (v - mu) / u.size()
	sd = sqrt(sd)
	var share: float = m.get_eddy_share()
	_check("eddies: Kaimal waves and eddies together give the measured sigma_u (2.4 u*), the eddies the spectrum's share under two sizes",
			absf(sigma - want) < 1e-4 and absf(sd / sigma - 1.0) < 0.08 and absf(share - 0.30) < 0.03,
			"along-wind spread %.3f m/s at 6 m against sigma_u %.3f (%.2f); eddies %.2f of sigma_u" % [sd, sigma, sd / sigma, share])
	m.queue_free()


# The boundary layer through a clear July day at 46 N in a light wind: the convective layer grows to 1 to 2 km by
# mid-afternoon (Stull 1988) and settles to a stable layer of 100 to 300 m at night; the stable depth itself against
# Zilitinkevich's formula worked by hand.
func _boundary_layer_tests() -> void:
	var by_hand: float = WeatherMap3D.stable_boundary_layer_depth(0.2, -30.0, 1.03e-4, 283.0)
	var m := _new_map()
	m.wind_speed = 3.0
	m.cloud_cover = 0.0
	m.humidity = 0.6
	var c := _new_clock(7, 4.0)
	m.sky_clock = m.get_path_to(c)
	m.snap_to_settings()
	await get_tree().physics_frame
	var at := {}
	var h := 4.0
	while h < 28.0:
		c.time_of_day = fmod(h, 24.0)
		m.advance(900.0)
		h += 0.25
		for k in [9.0, 12.0, 15.0, 27.0]:
			if absf(h - k) < 0.01:
				at[k] = m.get_boundary_layer_now()
	_check("boundary layer: stable depth by Zilitinkevich, the day's convective growth and the night's stable layer (Stull 1988)",
			absf(by_hand - 85.0) < 5.0 and at[15.0] > 1000.0 and at[15.0] < 2200.0 and at[9.0] < at[12.0] and at[12.0] <= at[15.0] + 1.0 and at[27.0] > 60.0 and at[27.0] < 350.0,
			"stable %.0f m by hand (85 wanted); %.0f m at 9 h, %.0f at noon, %.0f at 15 h, %.0f at 3 h" % [by_hand, at[9.0], at[12.0], at[15.0], at[27.0]])
	m.queue_free()
	c.queue_free()


# Streaming sources (after Unreal World Partition's): every system streams round the union of its own viewer and the
# StreamingSource3D nodes that drive it. Landscape3D's collision is the reference reader: a second viewer 800 m from
# the target gets its own collision tiles, a source for other systems adds none, and a disabled one frees its tiles.
func _streaming_source_tests() -> void:
	var img := Image.create(512, 512, false, Image.FORMAT_RF)
	img.fill(Color(5.0, 0, 0))
	var land := Landscape3D.new()
	land.height_image = img
	land.spacing = 2.0
	land.chunk_quads = 32
	land.collision_radius = 100.0
	land.collision_layer = 1 << 6
	var target := Node3D.new()
	target.position = Vector3(100, 6, 100)
	add_child(target)
	add_child(land)
	land.collision_target = land.get_path_to(target)
	land.rebuild()
	land.load_all_heights()
	var src := StreamingSource3D.new()
	src.position = Vector3(900, 6, 900)
	src.priority = 64
	add_child(src)
	var size := 64.0
	var at := func(p: Vector3) -> Vector2i: return Vector2i(floori(p.x / size), floori(p.z / size))
	land.update_collision()
	var both: bool = land.has_chunk_collision(at.call(target.position)) and land.has_chunk_collision(at.call(src.position))
	var tiles_two: int = land.get_stats()["collision_tiles"]
	var views: Array = StreamingSource3D.get_views(StreamingSource3D.SYSTEM_TERRAIN_COLLISION, 100.0, target)
	src.systems = StreamingSource3D.SYSTEM_ROCKS
	land.update_collision()
	var other_only: bool = not land.has_chunk_collision(at.call(src.position))
	var views_rocks: int = StreamingSource3D.get_views(StreamingSource3D.SYSTEM_TERRAIN_COLLISION, 100.0, target).size()
	src.systems = StreamingSource3D.SYSTEM_ALL
	src.radius = 300.0
	land.update_collision()
	var wide: bool = land.has_chunk_collision(at.call(src.position - Vector3(250, 0, 0)))
	src.enabled = false
	land.update_collision()
	var freed: bool = not land.has_chunk_collision(at.call(src.position)) and land.has_chunk_collision(at.call(target.position))
	var tiles_one: int = land.get_stats()["collision_tiles"]
	_check("streaming sources: terrain collision loads round every viewer that drives it, at its own radius or the system's range, and frees it when the source goes",
			both and other_only and wide and freed and views.size() == 2 and views_rocks == 1 and float(views[1]["reach"]) == 100.0 and int(views[1]["priority"]) == 64 and tiles_two > tiles_one,
			"under both %s (%d tiles, %d with the target alone); rocks-only source adds none %s; 300 m radius reaches 250 m out %s; disabled frees %s; views %d" % [both, tiles_two, tiles_one, other_only, wide, freed, views.size()])
	src.queue_free()
	land.queue_free()
	target.queue_free()


# Net radiation through the weather contract and Penman-Monteith drying (FAO-56). The formula against FAO-56's hourly
# example 19 (N'Diaye, 1 Oct, 14-15 h: Rn 1.749 MJ/m2/h, G 0.175, 38 C, 52%, u2 3.3 m/s, the reference grass: 0.63
# mm/h); the map's net radiation on a clear noon, under overcast and on a clear night; and the sun drying a wet
# surface faster than the air alone.
func _net_radiation_tests() -> void:
	var et0: float = WorldWeather.penman_monteith(1.749e6 / 3600.0, 0.175e6 / 3600.0, 3.3, 38.0, 0.52, 0.123 * 0.12, 70.0, 101.2)
	var m := _new_map()
	m.wind_speed = 3.0
	m.cloud_cover = 0.0
	m.humidity = 0.5
	var c := _new_clock(6, 12.0)
	m.sky_clock = m.get_path_to(c)
	m.snap_to_settings()
	await get_tree().physics_frame
	m.advance(60.0)
	var at := Vector3(0, m.get_ground_height(), 0) if m.has_method("get_ground_height") else Vector3.ZERO
	var w := WorldContracts.get_weather()
	var noon: float = w.net_radiation_at(at) if w else NAN
	var noon_wet: float = m.get_net_radiation_at(at, 0.1)
	m.cloud_cover = 1.0
	m.snap_to_settings()
	m.advance(60.0)
	var overcast: float = m.get_net_radiation_at(at)
	m.cloud_cover = 0.0
	c.time_of_day = 1.0
	m.snap_to_settings()
	m.advance(60.0)
	var night: float = m.get_net_radiation_at(at)
	var sun: float = WeatherMap3D.penman_evaporation(noon_wet, 2.0, 20.0, 0.5)
	var shade: float = WeatherMap3D.penman_evaporation(0.0, 2.0, 20.0, 0.5)
	_check("net radiation: the contract answers FAO-56's balance and Penman-Monteith dries by it (FAO-56 example 19: 0.63 mm/h)",
			absf(et0 - 0.63) < 0.02 and noon > 350.0 and noon < 750.0 and noon_wet > noon and overcast < 0.5 * noon and night < -30.0 and night > -120.0 and sun > 3.0 * shade,
			"ET0 %.3f mm/h; Rn %.0f W/m2 clear noon (albedo 0.23), %.0f wet, %.0f overcast, %.0f clear night; wet surface %.2f mm/h in sun, %.2f without" % [et0, noon, noon_wet, overcast, night, sun, shade])
	m.queue_free()
	c.queue_free()


# Snow buries the ground's roughness: z0 goes from the ground's 0.03 m to the snow's 0.5 mm (Andreas 1987; Brock et al.
# 2006) as the snow reaches the roughness elements' height (10 z0), and the gusts follow (sigma_u = 2.4 u*).
func _snow_roughness_tests() -> void:
	var bare: float = WeatherMap3D.snow_roughness(0.03, 0.0)
	var half: float = WeatherMap3D.snow_roughness(0.03, 0.15)
	var full: float = WeatherMap3D.snow_roughness(0.03, 0.5)
	var m := _new_map()
	m.wind_speed = 10.0
	var walker := Node3D.new()
	add_child(walker)
	m.follow_target = m.get_path_to(walker)
	walker.global_position = Vector3(50, 0, 0)
	WorldContracts.set_snow(DeepSnowStub.new())
	m.snap_to_settings()
	m.advance(60.0)
	var on_snow: float = m.get_roughness_now()
	var sigma_snow: float = m.get_sigma_u(10.0)
	walker.global_position = Vector3(-50, 0, 0)
	m.advance(60.0)
	var off_snow: float = m.get_roughness_now()
	var sigma_bare: float = m.get_sigma_u(10.0)
	WorldContracts.set_snow(null)
	walker.queue_free()
	m.queue_free()
	_check("snow roughness: snow burying the ground takes z0 to 0.5 mm and the gusts calm by the log law",
			is_equal_approx(bare, 0.03) and absf(half - sqrt(0.03 * 0.0005)) < 1e-4 and absf(full - 0.0005) < 1e-6 and absf(on_snow - 0.0005) < 1e-6 and absf(off_snow - 0.03) < 1e-6 and absf(sigma_snow - 0.96 / log(10.0 / 0.0005) * 10.0) < 0.01 and absf(sigma_bare - 0.96 / log(10.0 / 0.03) * 10.0) < 0.01,
			"z0 %.4f bare, %.4f half buried, %.4f buried; the map %.4f on snow (sigma_u %.2f m/s), %.4f beside it (%.2f)" % [bare, half, full, on_snow, sigma_snow, off_snow, sigma_bare])


# A slope rising 1 m in 10 along +x.
class SlopeGround extends WorldGround:
	func _height_at(p: Vector3) -> float:
		return 0.1 * p.x


# A local haze layer lies on the ground under each point, not flat at its centre's height; rain pushes its splash
# spray as one, thicker at the ground than above.
func _spray_tests() -> void:
	WorldContracts.clear_overrides()
	WorldContracts.set_ground(SlopeGround.new())
	var m := _new_map()
	var key := Node.new()
	add_child(key)
	m.set_precipitation_extinction(key, 0.1, 1.0, 0.99, Vector3(0, 0, 0), 100.0)
	var up: float = m.get_precipitation_extinction_at(Vector3(40, 5, 0))
	var down: float = m.get_precipitation_extinction_at(Vector3(-40, -3, 0))
	_check("haze layers: a local layer lies 1 m deep on the ground uphill and downhill alike", absf(up - 0.1 * exp(-1.0)) < 0.002 and absf(down - 0.1 * exp(-1.0)) < 0.002, "%.4f uphill, %.4f downhill at 1 m (0.0368 wanted)" % [up, down])
	m.clear_precipitation_extinction(key)
	key.queue_free()
	var rain: Node3D = ClassDB.instantiate("RainFall3D")
	rain.rainfall_rate_override = 20.0
	m.add_child(rain)
	for i in 6:
		await get_tree().physics_frame
	var low: float = m.get_precipitation_extinction_at(Vector3(0, 0.1, 0))
	var high: float = m.get_precipitation_extinction_at(Vector3(0, 30, 0))
	var want: float = RainFall3D.splash_spray_extinction(20.0, 0.0)
	_check("rain spray: a downpour's splash spray lies over the ground", low - high > 0.8 * want and high > 0.0, "%.4f /m at the ground, %.4f at 30 m, spray in calm air %.4f" % [low, high, want])
	rain.queue_free()
	m.queue_free()
	WorldContracts.set_ground(null)
	await get_tree().process_frame


# A grey block on a snowfield under WeatherSkyMaterial, the sun low behind it; the camera sees its shaded wall and the
# sky above the horizon. With the ground's albedo (SnowGround) the sky's lower hemisphere is snow-bright.
func _near_ground_scene(off: bool, pt: bool) -> Node3D:
	WorldContracts.clear_overrides()
	if not off:
		WorldContracts.set_ground(SnowGround.new())
	var root := Node3D.new()
	add_child(root)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-20, 180, 0) # from the -z side: the block's +z wall is in shade
	sun.shadow_enabled = true
	root.add_child(sun)
	var w := WeatherMap3D.new()
	w.cloud_cover = 0.0
	w.rain_rate = 0.0
	root.add_child(w)
	w.sun_light = w.get_path_to(sun)
	w.snap_to_settings()
	var env := WorldEnvironment.new()
	env.environment = Environment.new()
	var sky := Sky.new()
	sky.sky_material = WeatherSkyMaterial.new()
	env.environment.background_mode = Environment.BG_SKY
	env.environment.sky = sky
	env.environment.ambient_light_source = Environment.AMBIENT_SOURCE_SKY
	env.environment.reflected_light_source = Environment.REFLECTION_SOURCE_SKY
	env.environment.tonemap_mode = Environment.TONE_MAPPER_AGX
	root.add_child(env)
	root.set_meta("env", env)
	var snow := StandardMaterial3D.new()
	snow.albedo_color = Color(0.85, 0.87, 0.9)
	snow.roughness = 0.9
	var ground := MeshInstance3D.new()
	var pm := PlaneMesh.new()
	pm.size = Vector2(400, 400)
	ground.mesh = pm
	ground.material_override = snow
	root.add_child(ground)
	var grey := StandardMaterial3D.new()
	grey.albedo_color = Color(0.4, 0.4, 0.4)
	grey.roughness = 0.9
	var block := MeshInstance3D.new()
	var bm := BoxMesh.new()
	bm.size = Vector3(6, 4, 2)
	block.mesh = bm
	block.material_override = grey
	block.position = Vector3(0, 2, 0)
	root.add_child(block)
	var cam := Camera3D.new()
	root.add_child(cam)
	cam.look_at_from_position(Vector3(0, 1.7, 10), Vector3(0, 3.5, 0))
	cam.current = true
	root.set_meta("cam", cam)
	return root


func _near_ground_view(path: String, off: bool, pt: bool) -> void:
	get_viewport().size = Vector2i(640, 360) if pt else Vector2i(1280, 720)
	var root := _near_ground_scene(off, pt)
	for i in 40:
		await RenderingServer.frame_post_draw
	if pt:
		root.get_meta("env").environment.pathtracing_enabled = true
		for i in 60:
			await RenderingServer.frame_post_draw
	var img := get_viewport().get_texture().get_image()
	img.save_png(path)
	var cam: Camera3D = root.get_meta("cam")
	print("saved ", path, ": shaded wall %.3f, sky %.3f" % [_spot_luminance(img, cam, Vector3(0, 2.0, 1.0)), _spot_luminance(img, cam, Vector3(-120, 60.0, -100.0))])
	WorldContracts.clear_overrides()


func _spot_luminance(img: Image, cam: Camera3D, at: Vector3) -> float:
	var c := cam.unproject_position(at)
	var sx := float(img.get_width()) / float(get_viewport().get_visible_rect().size.x)
	var sum := 0.0
	var n := 0
	for dy in range(-6, 7, 2):
		for dx in range(-6, 7, 2):
			sum += img.get_pixel(clampi(int(c.x * sx) + dx, 0, img.get_width() - 1), clampi(int(c.y * sx) + dy, 0, img.get_height() - 1)).get_luminance()
			n += 1
	return sum / n


func _near_ground_tests() -> void:
	if DisplayServer.get_name() == "headless":
		_skip("sky near ground", "needs a rendering device")
		return
	var got := []
	for off in [true, false]:
		var root := _near_ground_scene(off, false)
		for i in 40:
			await RenderingServer.frame_post_draw
		var img := get_viewport().get_texture().get_image()
		var cam: Camera3D = root.get_meta("cam")
		got.append([_spot_luminance(img, cam, Vector3(0, 2.0, 1.0)), _spot_luminance(img, cam, Vector3(-120, 60.0, -100.0))])
		root.queue_free()
		await get_tree().process_frame
	WorldContracts.clear_overrides()
	_check("sky near ground: snow round the camera (WorldGround.albedo_at) lights a shaded wall from below; the sky above the horizon is unchanged",
			got[1][0] > got[0][0] * 1.1 and absf(got[1][1] - got[0][1]) < 0.01 + 0.02 * got[0][1],
			"shaded wall %.3f with the fixed ground, %.3f with the snow; sky %.3f, %.3f" % [got[0][0], got[1][0], got[0][1], got[1][1]])


func _cutout_tests() -> void:
	if DisplayServer.get_name() == "headless":
		_skip("camera cut-out", "needs a rendering device")
		return
	var shares := []
	for off in [true, false]:
		var root := _cutout_scene(off, false)
		for i in 20:
			await RenderingServer.frame_post_draw
		var img := get_viewport().get_texture().get_image()
		var cam: Camera3D = root.get_meta("cam")
		shares.append([_red_share(img, cam, Vector3(0, 1.0, 0)), _centre_luminance(img), _blue_share(img, cam, root.get_meta("block0")), _blue_share(img, cam, root.get_meta("block1"))])
		root.queue_free()
		await get_tree().process_frame
	RenderingServer.global_shader_parameter_set("camera_cutout", Vector4())
	_check("camera cut-out: a figure hidden behind a wall and a roof shows through the hole (camera_cutout globals)",
			shares[0][0] < 0.1 and shares[1][0] > 0.4,
			"figure's share of its spot: %.2f without, %.2f with the cut-out" % [shares[0][0], shares[1][0]])
	_check("camera cut-out: a surface with camera_cutout off stays in view in the hole, one with it on opens",
			shares[0][2] > 0.8 and shares[0][3] > 0.8 and shares[1][2] > 0.8 and shares[1][3] < 0.2,
			"kept block %.2f, cut block %.2f without the cut-out; %.2f, %.2f with it" % [shares[0][2], shares[0][3], shares[1][2], shares[1][3]])


# The shadow budget (rendering/lights_and_shadows/positional_shadow/max_shadowed_lights): two lamps over two posts,
# a bright one and a dim one; with a budget of one, the bright lamp keeps its shadow and the dim one gives its up.
func _shadow_budget_tests() -> void:
	if DisplayServer.get_name() == "headless":
		_skip("shadow budget", "needs a rendering device")
		return
	var root := Node3D.new()
	add_child(root)
	var env := WorldEnvironment.new()
	env.environment = Environment.new()
	env.environment.background_mode = Environment.BG_COLOR
	env.environment.background_color = Color(0, 0, 0)
	env.environment.ambient_light_source = Environment.AMBIENT_SOURCE_DISABLED
	root.add_child(env)
	var white := StandardMaterial3D.new()
	var floor_mi := MeshInstance3D.new()
	var pm := PlaneMesh.new()
	pm.size = Vector2(40, 40)
	floor_mi.mesh = pm
	floor_mi.material_override = white
	root.add_child(floor_mi)
	var spots := []
	var lamps := []
	for k in 2:
		var x := -5.0 if k == 0 else 5.0
		var post := MeshInstance3D.new()
		var bm := BoxMesh.new()
		bm.size = Vector3(0.6, 2.0, 0.6)
		post.mesh = bm
		post.material_override = white
		post.position = Vector3(x, 1.0, 0)
		root.add_child(post)
		var lamp := OmniLight3D.new()
		lamp.position = Vector3(x, 4.0, -2.0)
		lamp.omni_range = 12.0
		lamp.light_energy = 4.0 if k == 0 else 1.0
		lamp.shadow_enabled = true
		root.add_child(lamp)
		lamps.append(lamp)
		spots.append(Vector3(x, 0.0, 1.6))
	var cam := Camera3D.new()
	cam.position = Vector3(0, 12, 10)
	cam.rotation_degrees = Vector3(-50, 0, 0)
	root.add_child(cam)
	cam.make_current()
	var res := []
	for budget in [0, 1]:
		ProjectSettings.set_setting("rendering/lights_and_shadows/positional_shadow/max_shadowed_lights", budget)
		for i in 15:
			await RenderingServer.frame_post_draw
		var img := get_viewport().get_texture().get_image()
		var row := []
		for k in 2:
			# Shadowed spot behind the post over the lit floor beside it.
			var shade := _face_luminance(img, cam, spots[k])
			var lit := _face_luminance(img, cam, spots[k] + Vector3(2.0, 0, 0))
			row.append(shade / maxf(lit, 1e-4))
		res.append(row)
	# Hysteresis: the dim lamp a little brighter than the holder doesn't take the shadow; far brighter, it does.
	var swap := []
	for e in [4.8, 9.0]:
		lamps[1].light_energy = e
		for i in 10:
			await RenderingServer.frame_post_draw
		var img := get_viewport().get_texture().get_image()
		var row := []
		for k in 2:
			row.append(_face_luminance(img, cam, spots[k]) / maxf(_face_luminance(img, cam, spots[k] + Vector3(2.0, 0, 0)), 1e-4))
		swap.append(row)
	ProjectSettings.set_setting("rendering/lights_and_shadows/positional_shadow/max_shadowed_lights", 0)
	root.queue_free()
	await get_tree().process_frame
	_check("shadow budget: with room for one shadow the brighter lamp keeps it and the dimmer one gives it up; no budget, both shadow",
			res[0][0] < 0.85 and res[0][1] < 0.85 and absf(res[1][0] - res[0][0]) < 0.05 and res[1][1] > res[0][1] + 0.2,
			"shadow over lit floor: no budget bright %.2f dim %.2f; budget 1 bright %.2f dim %.2f" % [res[0][0], res[0][1], res[1][0], res[1][1]])
	_check("shadow budget: the lamp holding the shadow keeps it until another is clearly more important",
			swap[0][0] < res[1][1] - 0.2 and swap[0][1] > swap[0][0] + 0.2 and swap[1][1] < swap[1][0] - 0.2,
			"1.2x: holder %.2f other %.2f; 2.25x: holder %.2f other %.2f" % [swap[0][0], swap[0][1], swap[1][0], swap[1][1]])


func _centre_luminance(img: Image) -> float:
	var w := img.get_width()
	var h := img.get_height()
	var sum := 0.0
	var n := 0
	for y in range(int(h * 0.3), int(h * 0.7), 4):
		for x in range(int(w * 0.3), int(w * 0.7), 4):
			sum += img.get_pixel(x, y).get_luminance()
			n += 1
	return sum / maxf(n, 1)


# The bending alone (the gas drawn invisible): with heat_shimmer on the frame moves above the fire and nowhere
# else; off, it matches the empty scene.
func _shimmer_tests() -> void:
	if not ClassDB.class_exists("PhysXFlow3D") or DisplayServer.get_name() == "headless":
		_skip("shimmer", "needs Flow and a rendering device")
		return
	var root := _shimmer_scene(true, false)
	var flow = root.get_meta("flow")
	for i in 60:
		await RenderingServer.frame_post_draw
	var on := get_viewport().get_texture().get_image()
	flow.heat_shimmer = false
	for i in 3:
		await RenderingServer.frame_post_draw
	var off := get_viewport().get_texture().get_image()
	var w := on.get_width()
	var h := on.get_height()
	var above := 0.0
	var side := 0.0
	var n_above := 0
	var n_side := 0
	for y in range(int(h * 0.15), int(h * 0.75), 2):
		for x in range(0, w, 2):
			var d := absf(on.get_pixel(x, y).get_luminance() - off.get_pixel(x, y).get_luminance())
			if absf(x - w * 0.5) < w * 0.06:
				above += d
				n_above += 1
			elif absf(x - w * 0.5) > w * 0.3:
				side += d
				n_side += 1
	above /= max(n_above, 1)
	side /= max(n_side, 1)
	_check("shimmer: the hot air bends the wall above the fire, nothing beside it", above > 0.004 and side < 0.0005, "mean change %.4f above the fire, %.5f beside it" % [above, side])
	# The gas reads the ground's colour under it from the world (ground_from_world).
	WorldContracts.set_ground(RedGround.new())
	for i in 40:
		await RenderingServer.frame_post_draw
	var wg: Color = flow.get_world_ground_albedo()
	WorldContracts.set_ground(null)
	_check("ground colour: the gas reads the ground under it from the world", wg.a == 1.0 and is_equal_approx(wg.r, 0.4) and is_equal_approx(wg.b, 0.05), str(wg))

	root.queue_free()
	await get_tree().process_frame


# Snow on plants: a day of snowfall at -4 C, settled for a day, over grass, wheat and ferns.
func _snow_press_view(path: String, off: bool, pt := false, windy := false) -> void:
	get_viewport().size = Vector2i(640, 360) if pt else Vector2i(1280, 720)
	var ground_node := Node3D.new()
	ground_node.set_script(load("res://flat_ground.gd"))
	ground_node.name = "Ground"
	add_child(ground_node)
	var sun := DirectionalLight3D.new()
	sun.name = "Sun"
	sun.rotation_degrees = Vector3(-30, 140, 0)
	sun.shadow_enabled = true
	add_child(sun)
	var m := _new_map()
	m.temperature = -4.0
	m.humidity = 0.9
	if OS.get_cmdline_user_args().has("--snow-rough-off") and m.has_method("set_snow_roughness_enabled"):
		m.snow_roughness_enabled = false
	if windy:
		# A fresh breeze over the snow: the grass bends with the mean wind near the ground, which the snow's
		# roughness sets.
		m.wind_speed = 9.0
	m.set_physics_process_internal(false)
	m.snap_to_settings()
	m.advance(1.0)
	if not off:
		var snow: Node3D = ClassDB.instantiate("SnowCover3D")
		snow.name = "SnowCover3D"
		snow.extent = 64.0
		snow.resolution = 128
		snow.height_source = NodePath("../Ground")
		snow.sun_light = NodePath("../Sun")
		snow.follow_target = NodePath("../Ground")
		snow.update_rate = 0.0001
		add_child(snow)
		snow.refresh_heights()
		m.rain_rate = 3.0
		m.cloud_cover = 1.0
		m.snap_to_settings()
		m.advance(1.0)
		snow.advance(20.0 * 3600.0)
		m.rain_rate = 0.0
		m.cloud_cover = 0.0
		m.snap_to_settings()
		m.advance(1.0)
		snow.advance(24.0 * 3600.0)
		m.advance(1.0)
		print("snow depth %.2f m" % snow.get_depth_at(Vector3.ZERO))
	var env := WorldEnvironment.new()
	env.environment = Environment.new()
	env.environment.background_mode = Environment.BG_COLOR
	env.environment.background_color = Color(0.55, 0.65, 0.8)
	env.environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.environment.ambient_light_color = Color(0.55, 0.6, 0.7)
	env.environment.ambient_light_energy = 0.6
	env.environment.tonemap_mode = Environment.TONE_MAPPER_AGX
	add_child(env)
	var ground := MeshInstance3D.new()
	var pm := PlaneMesh.new()
	pm.size = Vector2(60, 60)
	ground.mesh = pm
	ground.material_override = TerrainMaterial3D.new()
	add_child(ground)
	var grass := GrassField3D.new()
	grass.radius = 14.0
	add_child(grass)
	var gen := PlantGenerator.new()
	gen.preset = 0
	gen.apply_preset_colors()
	var mesh := gen.generate()
	for k in 5:
		var fern := MeshInstance3D.new()
		fern.mesh = mesh
		fern.position = Vector3(-2.0 + k * 1.1, 0, 1.5 + 0.4 * (k % 2))
		add_child(fern)
	var cam := Camera3D.new()
	cam.position = Vector3(0, 1.4, 5.5)
	cam.rotation_degrees = Vector3(-14, 0, 0)
	add_child(cam)
	cam.make_current()
	if pt:
		env.environment.pathtracing_samples_per_pixel = 16
		env.environment.pathtracing_max_bounces = 2
	for i in 40:
		await RenderingServer.frame_post_draw
	if pt:
		env.environment.pathtracing_enabled = true
		for i in 60:
			await RenderingServer.frame_post_draw
	get_viewport().get_texture().get_image().save_png(path)
	print("saved ", path, " z0 now ", m.get_roughness_now() if m.has_method("get_roughness_now") else m.roughness_length)


# A stream 25 cm deep over z > 0 (towards the camera), running +x at 0.5 m/s, or still.
class ViewStreamStub extends WorldWater:
	var speed := 0.5

	func _height_at(p: Vector3) -> float:
		return 0.25 if p.z > 0.0 else -INF

	func _flow_at(p: Vector3) -> Vector3:
		return Vector3(speed, 0, 0) if p.z > 0.0 else Vector3.ZERO


func _current_view(path: String, still: bool) -> void:
	get_viewport().size = Vector2i(1280, 720)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-40, 150, 0)
	sun.shadow_enabled = true
	add_child(sun)
	var env := WorldEnvironment.new()
	env.environment = Environment.new()
	env.environment.background_mode = Environment.BG_COLOR
	env.environment.background_color = Color(0.55, 0.65, 0.8)
	env.environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.environment.ambient_light_color = Color(0.55, 0.6, 0.7)
	env.environment.ambient_light_energy = 0.6
	env.environment.tonemap_mode = Environment.TONE_MAPPER_AGX
	add_child(env)
	WorldContracts.clear_overrides()
	var stub := ViewStreamStub.new()
	stub.speed = 0.0 if still else 0.5
	WorldContracts.add_water_stub(stub)
	var ground := MeshInstance3D.new()
	var pm := PlaneMesh.new()
	pm.size = Vector2(60, 60)
	ground.mesh = pm
	ground.material_override = TerrainMaterial3D.new()
	add_child(ground)
	var water := MeshInstance3D.new()
	var wm := PlaneMesh.new()
	wm.size = Vector2(30, 8)
	water.mesh = wm
	water.position = Vector3(0, 0.25, 4.0)
	var mat := StandardMaterial3D.new()
	mat.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	mat.albedo_color = Color(0.18, 0.3, 0.32, 0.3)
	mat.roughness = 0.05
	mat.metallic_specular = 0.6
	water.material_override = mat
	add_child(water)
	var grass := GrassField3D.new()
	grass.radius = 14.0
	add_child(grass)
	var gen := PlantGenerator.new()
	gen.preset = PlantGenerator.PRESET_RUSH
	gen.apply_preset_colors()
	var mesh := gen.generate()
	for k in 7:
		var rush := MeshInstance3D.new()
		rush.mesh = mesh
		rush.position = Vector3(-3.0 + k * 1.0, 0, 1.2 + 0.5 * (k % 2))
		add_child(rush)
	var cam := Camera3D.new()
	cam.position = Vector3(0, 1.3, 5.5)
	cam.rotation_degrees = Vector3(-16, 0, 0)
	add_child(cam)
	cam.make_current()
	for i in 40:
		await RenderingServer.frame_post_draw
	get_viewport().get_texture().get_image().save_png(path)
	print("saved ", path)
	WorldContracts.clear_overrides()


# The ground's colour (WorldGround.albedo_at) for the light it sends up into gas: the terrain material's layers as its
# shader weighs them, darkened when wet by porosity, under the snow's cover; PhysXFlow3D reads it under its gas.
func _ground_color_tests() -> void:
	if not ClassDB.class_exists("TerrainMaterial3D"):
		_skip("ground colour", "needs the terrain modules")
		return
	var gen := TerrainGenerator3D.new()
	gen.generate_on_ready = false # this bench generates itself, with its own settings
	gen.glacial_enabled = false
	gen.glacial_converged = false
	gen.tile_erosion_enabled = false
	gen.strata_enabled = false
	gen.guide_preview = false
	gen.dunes_enabled = false
	gen.deposition = 0.0
	gen.moraine_age = 0.0
	gen.scree_age = 0.0
	gen.meander_age = 0.0
	gen.outwash_age = 0.0
	gen.size = Vector2(512, 512)
	gen.cell_size = 8.0
	gen.seed = 4
	gen.uplift = 3.0
	add_child(gen)
	gen.generate()
	var g := WorldContracts.get_ground()
	var none: Color = g.albedo_at(Vector3(100, 0, 100))
	var tm := TerrainMaterial3D.new()
	var colors := [Color(0.3, 0.35, 0.6), Color(0.45, 0.45, 0.45), Color(0.5, 0.25, 0.15), Color(0.35, 0.3, 0.2), Color(0.8, 0.7, 0.5)]
	for i in 5:
		var l := TerrainMaterialLayer.new()
		l.color = colors[i]
		l.porosity = 0.5
		tm.set_layer(i, l)
	tm.sea_level = -1000.0
	tm.use_generator(gen)
	# The steepest and flattest points on a 16 m grid.
	var steep_p := Vector3.ZERO
	var flat_p := Vector3.ZERO
	var best_steep := -1.0
	var best_flat := 1e9
	for z in range(-200, 201, 16):
		for x in range(-200, 201, 16):
			var p := Vector3(x, 0, z)
			var s := absf(gen.get_height(p + Vector3(2, 0, 0)) - gen.get_height(p - Vector3(2, 0, 0))) + absf(gen.get_height(p + Vector3(0, 0, 2)) - gen.get_height(p - Vector3(0, 0, 2)))
			if s > best_steep:
				best_steep = s
				steep_p = p
			if s < best_flat:
				best_flat = s
				flat_p = p
	var a_steep: Color = g.albedo_at(steep_p)
	var a_flat: Color = g.albedo_at(flat_p)
	var a_out: Color = g.albedo_at(Vector3(5000, 0, 5000))
	var rock: Color = (colors[0] as Color).srgb_to_linear()
	var blue_steep := a_steep.b / maxf(a_steep.r, 1e-4)
	var blue_flat := a_flat.b / maxf(a_flat.r, 1e-4)
	_check("ground colour: none without a terrain material; with one, its layers' colours as laid (rock on the steepest ground, bluer here, than the flattest); none past the terrain", none.a == 0.0 and a_flat.a == 1.0 and a_steep.a == 1.0 and blue_steep > blue_flat and a_steep.b <= rock.b + 1e-4 and a_out.a == 0.0, "no material %s; steep %s (B/R %.2f), flat %s (B/R %.2f); outside a %.1f" % [none, a_steep, blue_steep, a_flat, blue_flat, a_out.a])
	WorldContracts.set_weather(SoakedStub.new())
	var a_wet: Color = g.albedo_at(flat_p)
	WorldContracts.set_weather(null)
	WorldContracts.set_snow(DeepSnowStub.new())
	var p_snow := Vector3(absf(flat_p.x) + 1.0, 0, flat_p.z)
	var a_snow: Color = g.albedo_at(p_snow)
	var a_snow_far: Color = g.albedo_at(Vector3(5000, 0, 5000))
	var a_bare: Color = g.albedo_at(Vector3(-absf(flat_p.x) - 1.0, 0, flat_p.z))
	WorldContracts.set_snow(null)
	# Porosity 0.5 wets through: soaked, a (1 - p) / (1 - p a) with p = 0.475 (Lekner and Dorf 1988).
	_check("ground colour: rain darkens it (Lekner and Dorf 1988), snow covers it with its albedo, snow beyond the terrain answers alone", absf(a_wet.r - a_flat.r * 0.525 / (1.0 - 0.475 * a_flat.r)) < 1e-4 and is_equal_approx(a_snow.r, 0.7) and is_equal_approx(a_snow.b, 0.7) and a_snow.a == 1.0 and is_equal_approx(a_snow_far.r, 0.7) and a_snow_far.a == 1.0 and a_bare.a == 1.0 and a_bare.r < 0.6, "wet %s (dry %s), snow %s, snow past the terrain %s, bare %s" % [a_wet, a_flat, a_snow, a_snow_far, a_bare])
	tm = null
	gen.queue_free()
	await _ground_color_meadow_tests()


# The plants' colour over the ground (WorldPlantColorProvider, GrassField3D's sward cover): gas over a meadow takes its
# green, gas over a worn path through it the bare tread.
func _ground_color_meadow_tests() -> void:
	if not ClassDB.class_exists("GrassField3D"):
		_skip("ground colour meadow", "needs the vegetation module")
		return
	var root := Node3D.new()
	add_child(root)
	var w := 65
	var data := PackedFloat32Array()
	data.resize(w * w)
	var shape := HeightMapShape3D.new()
	shape.map_width = w
	shape.map_depth = w
	shape.map_data = data
	var body := StaticBody3D.new()
	var cs := CollisionShape3D.new()
	cs.shape = shape
	body.add_child(cs)
	root.add_child(body)
	var dm := TerrainDataMap3D.new()
	dm.size = 64.0
	dm.resolution = 64
	root.add_child(dm)
	await get_tree().physics_frame
	dm.bake()
	var grass := GrassField3D.new()
	grass.radius = 8.0
	# A worn path along x = 0 (1500 walkers a year, bare soil in its tread).
	grass.paths = [{"points": PackedVector3Array([Vector3(0, 0, -30), Vector3(0, 0, 30)]), "width": 1.5, "passes": 1500.0}]
	root.add_child(grass)
	grass.data_map = grass.get_path_to(dm)
	for i in 10:
		grass.update_at(Vector3(10, 0, 0))
		await get_tree().process_frame
	var meadow: Color = WorldContracts.get_ground().albedo_at(Vector3(12, 0, 5))
	var path: Color = WorldContracts.get_ground().albedo_at(Vector3(0, 0, 5))
	var far: Color = grass.get_far_color()
	root.queue_free()
	await get_tree().process_frame
	_check("ground colour: gas over a meadow takes the sward's green (its far colour), over a worn path through it little of it", meadow.a > 0.8 and meadow.g > meadow.r and absf(meadow.g - far.g) < 0.02 and path.a < 0.5 * meadow.a, "meadow %s (far %s), path %s" % [meadow, far, path])


func _flicker_run(light: Light3D, seconds: float, step: float = 0.05) -> PackedFloat32Array:
	var out := PackedFloat32Array()
	var t := 0.0
	while t < seconds:
		light.advance_flicker(step)
		out.append(light.get_flicker_level())
		t += step
	return out


func _flicker_tests() -> void:
	# Light styles: 'a' dark, 'm' normal, 'z' about double, stepped at flicker_rate.
	var lamp := OmniLight3D.new()
	lamp.light_energy = 3.0
	lamp.flicker_pattern = "amz"
	lamp.flicker_rate = 2.0
	lamp.flicker_mode = Light3D.FLICKER_PATTERN
	var lv := _flicker_run(lamp, 1.5, 0.01)
	# Levels at the end of each half-second letter (snapped by then).
	var a := lv[48]
	var m := lv[98]
	var z := lv[148]
	_check("flicker: a light style steps dark, normal, double; the stored energy stays",
			a < 0.02 and absf(m - 1.0) < 0.02 and absf(z - 25.0 / 12.0) < 0.03 and is_equal_approx(lamp.light_energy, 3.0),
			"a %.3f m %.3f z %.3f energy %.2f" % [a, m, z, lamp.light_energy])
	# Failing lamp: seeded, so the same seed fails the same way; mostly on, with real faults.
	var runs := []
	for seed in [7, 7, 8]:
		var f := OmniLight3D.new()
		f.flicker_seed = seed
		f.flicker_failure = 0.5
		f.flicker_mode = Light3D.FLICKER_FAILING
		runs.append(_flicker_run(f, 120.0, 1.0 / 60.0))
		f.free()
	var same: bool = runs[0] == runs[1]
	var differ: bool = runs[0] != runs[2]
	var total := 0.0
	var low := 0
	for v: float in runs[0]:
		total += v
		if v < 0.3:
			low += 1
	var mean: float = total / (runs[0] as PackedFloat32Array).size()
	_check("flicker: a failing lamp is the same every run for its seed, mostly on, with drop-outs",
			same and differ and mean > 0.75 and mean < 0.99 and low > 10,
			"same %s differ %s mean %.2f dark frames %d" % [same, differ, mean, low])
	# A healthy lamp (failure 0) only hums; its emissive partner follows; off restores.
	var g := OmniLight3D.new()
	var mat := StandardMaterial3D.new()
	mat.emission_enabled = true
	mat.emission_energy_multiplier = 9.0
	g.flicker_material = mat
	g.flicker_failure = 0.0
	g.flicker_mode = Light3D.FLICKER_FAILING
	var hv := _flicker_run(g, 10.0, 1.0 / 60.0)
	var lo := 9.0
	var hi := 0.0
	for v in hv:
		lo = minf(lo, v)
		hi = maxf(hi, v)
	var follows := absf(mat.emission_energy_multiplier - 9.0 * g.get_flicker_level()) < 1e-3
	g.flicker_mode = Light3D.FLICKER_NONE
	_check("flicker: a healthy lamp only hums, its glow follows, and switching flicker off restores both",
			lo > 0.96 and hi < 1.04 and follows and is_equal_approx(g.get_flicker_level(), 1.0) and is_equal_approx(mat.emission_energy_multiplier, 9.0),
			"hum %.3f..%.3f follows %s after %.3f / %.2f" % [lo, hi, follows, g.get_flicker_level(), mat.emission_energy_multiplier])
	g.free()
	lamp.free()
	if DisplayServer.get_name() == "headless":
		_skip("flicker render", "needs a rendering device")
		return
	# The renderer sees the flicker: a lamp held on 'a' leaves the floor dark, on 'm' lit.
	var root := Node3D.new()
	add_child(root)
	var env := WorldEnvironment.new()
	env.environment = Environment.new()
	env.environment.background_mode = Environment.BG_COLOR
	env.environment.background_color = Color(0, 0, 0)
	env.environment.ambient_light_source = Environment.AMBIENT_SOURCE_DISABLED
	root.add_child(env)
	var floor_mi := MeshInstance3D.new()
	var pm := PlaneMesh.new()
	pm.size = Vector2(20, 20)
	floor_mi.mesh = pm
	floor_mi.material_override = StandardMaterial3D.new()
	root.add_child(floor_mi)
	var o := OmniLight3D.new()
	o.position = Vector3(0, 3, 0)
	o.omni_range = 10.0
	o.light_energy = 2.0
	root.add_child(o)
	var cam := Camera3D.new()
	cam.position = Vector3(0, 8, 6)
	cam.rotation_degrees = Vector3(-55, 0, 0)
	root.add_child(cam)
	cam.make_current()
	var lum := []
	for pat in ["m", "a"]:
		o.flicker_pattern = pat
		o.flicker_mode = Light3D.FLICKER_PATTERN
		o.advance_flicker(1.0)
		for i in 6:
			await RenderingServer.frame_post_draw
		lum.append(_face_luminance(get_viewport().get_texture().get_image(), cam, Vector3(0, 0, 0)))
		o.flicker_mode = Light3D.FLICKER_NONE
	root.queue_free()
	await get_tree().process_frame
	_check("flicker: the renderer draws the flickered energy",
			lum[0] > 0.05 and lum[1] < lum[0] * 0.05,
			"floor under the lamp: normal %.3f dark %.3f" % [lum[0], lum[1]])
