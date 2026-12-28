extends SceneTree
# A storm's own cloud base (a cumulus over a ridge, a fire's cloud) takes over from the map's as the storm grows. At its
# full strength from the first moment, the clouds for kilometres round jumped to it when it was born and back when it
# was gone. A sunny day over a 250 m hill: its cumulus forms, and by night dissolves, read every 10 s of weather.
#
#   godot --headless --path docs/bench/weather --script res://storm_base.gd

const STEP := 10.0 # s of weather
const JUMP := 0.1 # of the way between the two bases, the most in one step

func _init() -> void:
	_run.call_deferred()

func _run() -> void:
	var hill := Node3D.new()
	var code := GDScript.new()
	code.source_code = "extends Node3D\nfunc get_height(p: Vector3) -> float:\n\treturn 250.0 * exp(-(p.x * p.x + p.z * p.z) / (2.0 * 300.0 * 300.0))\n"
	code.reload()
	hill.set_script(code)
	root.add_child(hill)
	var clock := SkyClock.new()
	clock.latitude = 45.0
	clock.month = 7
	clock.day = 1
	clock.time_of_day = 7.0
	root.add_child(clock)
	var weather := WeatherMap3D.new()
	root.add_child(weather)
	weather.extent = 4096.0
	weather.terrain_source = weather.get_path_to(hill)
	weather.terrain_wind_enabled = false
	weather.sky_clock = weather.get_path_to(clock)
	weather.air_daily_cycle = false
	weather.air_follows_climate = false
	weather.wind_speed = 1.0
	weather.cloud_cover = 0.0
	weather.humidity = 0.7
	weather.temperature = 18.0
	weather.snap_to_settings()
	await physics_frame
	var over := Vector3(0, 250, 0)
	var lowest := INF
	var highest := -INF
	var step := 0.0
	var before: float = weather.get_cloud_base_at(over)
	var most := 0
	for i in int(17.0 * 3600.0 / STEP):
		clock.time_of_day = fposmod(7.0 + (i + 1) * STEP / 3600.0, 24.0)
		weather.advance(STEP)
		var base: float = weather.get_cloud_base_at(over)
		step = maxf(step, absf(base - before))
		before = base
		lowest = minf(lowest, base)
		highest = maxf(highest, base)
		most = maxi(most, weather.get_ridge_cloud_count())
	var span := highest - lowest
	var formed := most > 0 and weather.get_ridge_cloud_count() == 0 and span > 50.0
	var eased := step <= JUMP * span
	print("%s a cumulus formed over the hill and dissolved, its base %.0f m from the map's" % ["PASS" if formed else "FAIL", span])
	print("%s the base over the hill moved %.1f m at most in %.0f s" % ["PASS" if eased else "FAIL", step, STEP])
	print("STORM_BASE_RESULT ", "PASS" if formed and eased else "FAIL")
	quit(0 if formed and eased else 1)
