extends SceneTree
# The sea's tide (PhysXWaterSurface3D tide_*, docs/ideas/water.md "Tide"). Run (lavapipe works):
#   xvfb-run -a godot --path docs/bench/water_surface --rendering-driver vulkan -s tide_test.gd
# 1. The harmonic prediction against NOAA's own for Boston (station 8443970, the defaults' gauge): the high and low
#    waters of December 2026 (NOAA CO-OPS API, product=predictions, interval=hilo, datum=MSL, GMT, metric).
# 2. A sea on a sloping beach under a WeatherMap3D with a SkyClock: the surface, depths and wet cells follow the
#    clock's tide without a rebuild.
# Prints PASS/FAIL lines and quits.

# NOAA CO-OPS predictions, Boston 8443970, Dec 2026: "YYYY-MM-DD HH:MM height(m, MSL) H|L".
const NOAA := [
	"2026-12-01 03:06 -1.603 L", "2026-12-01 09:28 1.309 H", "2026-12-01 15:30 -1.307 L", "2026-12-01 21:47 1.385 H",
	"2026-12-02 04:06 -1.49 L", "2026-12-02 10:30 1.326 H", "2026-12-02 16:36 -1.297 L", "2026-12-02 22:53 1.264 H",
	"2026-12-03 05:04 -1.395 L", "2026-12-03 11:29 1.361 H", "2026-12-03 17:40 -1.326 L", "2026-12-03 23:58 1.182 H",
	"2026-12-08 03:27 1.096 H", "2026-12-08 09:14 -1.197 L", "2026-12-08 15:27 1.497 H", "2026-12-08 21:54 -1.546 L",
	"2026-12-14 01:11 -1.396 L", "2026-12-14 07:27 0.996 H", "2026-12-14 13:21 -1.063 L", "2026-12-14 19:30 1.26 H",
	"2026-12-24 03:30 1.349 H", "2026-12-24 09:28 -1.647 L", "2026-12-24 15:40 2.007 H", "2026-12-24 22:13 -2.063 L",
	"2026-12-25 04:24 1.409 H", "2026-12-25 10:22 -1.7 L", "2026-12-25 16:35 2.022 H", "2026-12-25 23:06 -2.087 L",
]

var fails := 0
var sea: PhysXWaterSurface3D
var clock: SkyClock
var frame := 0
var mean_depth := 0.0
var probe := Vector3(6.0, 0.0, 0.0)


func check(label: String, ok: bool, value) -> void:
	print(("PASS " if ok else "FAIL ") + label + " = " + str(value))
	if not ok:
		fails += 1


func jd_of(date: String, hm: String) -> float:
	var d := date.split("-")
	var t := hm.split(":")
	var unix := Time.get_unix_time_from_datetime_dict({"year": int(d[0]), "month": int(d[1]), "day": int(d[2]), "hour": int(t[0]), "minute": int(t[1]), "second": 0})
	return unix / 86400.0 + 2440587.5


func _initialize() -> void:
	# 1. Prediction against NOAA's.
	var w := PhysXWaterSurface3D.new()
	var t_sq := 0.0
	var h_sq := 0.0
	var t_max := 0.0
	for line in NOAA:
		var p: PackedStringArray = line.split(" ")
		var jd := jd_of(p[0], p[1])
		var high := p[3] == "H"
		var best_m := 0
		var best_h := -INF if high else INF
		for m in range(-120, 121):
			var h := w.get_tide_at_julian_day(jd + m / 1440.0)
			if (high and h > best_h) or (not high and h < best_h):
				best_h = h
				best_m = m
		t_sq += best_m * best_m
		h_sq += (best_h - float(p[2])) ** 2
		t_max = maxf(t_max, absf(best_m))
	var t_rms := sqrt(t_sq / NOAA.size())
	var h_rms := sqrt(h_sq / NOAA.size())
	check("high and low waters' time vs NOAA, rms (min)", t_rms < 15.0, snappedf(t_rms, 0.1))
	check("high and low waters' time vs NOAA, worst (min)", t_max <= 25.0, t_max)
	check("high and low waters' height vs NOAA, rms (m)", h_rms < 0.12, snappedf(h_rms, 0.001))
	# Spring and neap: the largest and smallest daily range (highest minus lowest water in a day) over a lunar month.
	# NOAA's December 2026: 4.11 m on 25 Dec (perigee spring), 2.39 m on 17 Dec (neap).
	var lo := INF
	var hi := 0.0
	for day in 30:
		var mn := INF
		var mx := -INF
		for k in 25 * 6:
			var h := w.get_tide_at_julian_day(jd_of("2026-12-01", "00:00") + day + k / 144.0)
			mn = minf(mn, h)
			mx = maxf(mx, h)
		lo = minf(lo, mx - mn)
		hi = maxf(hi, mx - mn)
	check("spring range (m, NOAA 4.11)", absf(hi - 4.11) < 0.3, snappedf(hi, 0.01))
	check("neap range (m, NOAA 2.39; five constituents read it 0.3 m low)", absf(lo - 2.39) < 0.4, snappedf(lo, 0.01))
	w.free()

	# 2. A live sea on a beach. Floor: a plane rising 1 in 10 towards +x, crossing the mean level at x = 0.
	var cam := Camera3D.new()
	cam.position = Vector3(0, 20, 30)
	root.add_child(cam)
	cam.look_at_from_position(cam.position, Vector3.ZERO)
	var ground := StaticBody3D.new()
	var shape := CollisionShape3D.new()
	var box := BoxShape3D.new()
	box.size = Vector3(200, 1, 200)
	shape.shape = box
	ground.add_child(shape)
	ground.rotation.z = atan(0.1)
	ground.position = Vector3(0, -0.5 / cos(atan(0.1)), 0)
	root.add_child(ground)
	clock = SkyClock.new()
	clock.name = "Clock"
	root.add_child(clock)
	var weather := WeatherMap3D.new()
	weather.name = "Weather"
	root.add_child(weather)
	weather.sky_clock = weather.get_path_to(clock)
	clock.set_julian_day(jd_of("2026-12-24", "15:40")) # spring high water, +2.0 m at Boston
	sea = PhysXWaterSurface3D.new()
	sea.domain_size = Vector2(64, 64)
	sea.grid_resolution = 64
	sea.seabed_from_floor = true
	sea.wave_amplitude = 0.0
	sea.follow_weather = false
	sea.shore_waves = false
	sea.tide_enabled = true
	root.add_child(sea)


func _process(_delta: float) -> bool:
	frame += 1
	if frame == 30:
		# Mean-level depth at the probe (6 m up the beach: 0.6 m of dry sand at mean level) with no tide.
		sea.tide_enabled = false
	if frame == 40:
		mean_depth = sea.sample_depth(probe)
		check("tide off: the surface at the mean level", absf(sea.get_tide_height()) < 1e-4, sea.get_tide_height())
		check("tide off: the probe 6 m up the beach is dry", not sea.is_wet(probe), mean_depth)
		sea.tide_enabled = true
	if frame == 60:
		var want := sea.get_tide_at_julian_day(clock.get_julian_day())
		var tide := sea.get_tide_height()
		check("the surface follows the clock's tide (m)", absf(tide - want) < 0.02, "%.3f (predicted %.3f)" % [tide, want])
		var h := sea.sample_height(Vector3(-20, 0, 0))
		check("height out at sea is the mean level + tide (m)", absf(h - tide) < 0.05, snappedf(h, 0.001))
		var d := sea.sample_depth(probe)
		check("the beach's depth follows the tide (m)", absf(d - mean_depth - tide) < 0.05, "%.3f -> %.3f" % [mean_depth, d])
		check("the probe is under water at high water", sea.is_wet(probe), d)
		# Low water half a tide later: the clock moves 6.2 h.
		clock.set_julian_day(clock.get_julian_day() + 6.21 / 24.0)
	if frame == 80:
		var want := sea.get_tide_at_julian_day(clock.get_julian_day())
		check("low water follows the clock (m)", absf(sea.get_tide_height() - want) < 0.02 and want < -1.0, "%.3f (predicted %.3f)" % [sea.get_tide_height(), want])
		check("the probe is dry at low water", not sea.is_wet(probe), sea.sample_depth(probe))
		print("tide test: %d failed" % fails)
		quit(1 if fails > 0 else 0)
	return false
