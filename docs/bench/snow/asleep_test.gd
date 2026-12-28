# Snow's nodes rest while there is none (docs/ideas/snow.md, "Asleep in summer"): the cover leaves out what only snow and
# ice read, the falling snow ends after reading the weather. A year in six parts: bare and warm, rain, snowfall,
# thaw, warm again, snowfall. The pack must be the one a build without the rest gives: compare the YEAR lines of two builds.
# godot --headless --path docs/bench/snow --fixed-fps 60 --script asleep_test.gd
extends SceneTree

const N := 64

# One value everywhere (the cover's own settings say the same). Salt lies on everything from the start.
class Weather extends WorldWeather:
	var celsius := 20.0
	var mm_per_hour := 0.0
	func _air_temperature_at(_p: Vector3) -> float:
		return celsius
	func _air_humidity_at(_p: Vector3) -> float:
		return 0.8
	func _precipitation_at(_p: Vector3) -> float:
		return mm_per_hour
	func _rain_share_at(_p: Vector3) -> float:
		return WeatherMap3D.rain_fraction(celsius, 0.8)
	func _salt_at(_p: Vector3) -> float:
		return 40.0


var fails := 0
var world: Node3D
var snow: SnowCover3D
var fall: SnowFall3D
var weather := Weather.new()
var last := {}


func check(ok: bool, what: String) -> void:
	print("%s: %s" % ["PASS" if ok else "FAIL", what])
	if not ok:
		fails += 1


# How often each has rested since the last call; -1 in a build that has no such rest.
func rested() -> Vector2i:
	var now := RenderingServer.get_perf_feature_counters()
	var out := Vector2i(-1, -1)
	if now.has("snow_fall_asleep"):
		out = Vector2i(now["snow_fall_asleep"] - last.get("snow_fall_asleep", 0), now["snow_cover_asleep"] - last.get("snow_cover_asleep", 0))
	last = now
	return out


# Some hours of weather (one a second), then what lies.
func spell(what: String, celsius: float, mm_per_hour: float, hours: int) -> Dictionary:
	weather.celsius = celsius
	weather.mm_per_hour = mm_per_hour
	snow.temperature = celsius
	snow.precipitation_rate = mm_per_hour
	rested()
	var idle: int = last.get("shelter_idle", 0)
	await physics_frame
	await process_frame
	await process_frame
	var first := fall.get_visible_flakes()
	for i in hours * 60:
		await physics_frame
		await process_frame
	var lies := PackedFloat32Array()
	var r := snow.get_map_rect()
	for z in N:
		for x in N:
			var at := Vector3(r.position.x + (x + 0.5) * r.size.x / N, 0.0, r.position.y + (z + 0.5) * r.size.y / N)
			lies.append_array([snow.get_swe_at(at), snow.get_density_at(at), snow.get_albedo_at(at), snow.get_wetness_at(at), snow.get_salt_depression_at(at)])
	var out := {first = first, flakes = fall.get_visible_flakes(), water = snow.get_total_water(), rests = rested()}
	out.idle = last.get("shelter_idle", 0) - idle
	print("YEAR %s: water %.4f kg, flakes %d, pack %d" % [what, out.water, out.flakes, hash(lies)])
	return out


func _initialize() -> void:
	WorldContracts.set_weather(weather)
	world = Node3D.new()
	get_root().add_child(world)
	await process_frame
	var gen := TerrainGenerator3D.new()
	gen.generate_on_ready = false
	gen.glacial_enabled = false
	gen.glacial_converged = false
	gen.tile_erosion_enabled = false
	gen.dunes_enabled = false
	gen.size = Vector2(1024.0, 1024.0)
	gen.cell_size = 8.0
	gen.seed = 3
	gen.uplift = 6.0
	world.add_child(gen)
	gen.generate()
	snow = SnowCover3D.new()
	snow.extent = 256.0
	snow.resolution = N
	snow.update_rate = 60.0
	snow.humidity = 0.8
	snow.time_scale = 3600.0
	snow.background_updates = false # every step at its own time, so two builds step alike
	world.add_child(snow)
	snow.height_source = snow.get_path_to(gen)
	fall = SnowFall3D.new()
	world.add_child(fall)

	var summer: Dictionary = await spell("summer", 20.0, 0.0, 20)
	var rain: Dictionary = await spell("rain at 12 C", 12.0, 5.0, 20)
	var winter: Dictionary = await spell("snowfall", -3.0, 2.0, 6)
	var thaw: Dictionary = await spell("thaw", 14.0, 0.0, 60)
	var again: Dictionary = await spell("summer again", 20.0, 0.0, 20)
	var second: Dictionary = await spell("second snowfall", -3.0, 2.0, 6)

	check(summer.water == 0.0 and summer.flakes == 0, "nothing lies or falls in summer")
	check(rain.idle > 1100, "the snow's shelter map is left alone in rain at 12 C: %d of 1200 frames" % rain.idle)
	check(winter.water > 0.0 and winter.first > 0, "it snows, and the first flakes fall at once (%d)" % winter.first)
	check(second.water > 0.0 and second.first > 0, "and after a second summer too (%d)" % second.first)
	if summer.rests.x >= 0:
		check(summer.rests.x > 500 and summer.rests.y > 1100, "both rest in summer: %s of 1200 frames" % summer.rests)
		check(rain.rests.x > 1100, "the falling snow in rain at 12 C too: %d (the cover: %d, as its highest cells are under 10 C)" % [rain.rests.x, rain.rests.y])
		check(winter.rests.x <= 2 and winter.rests.y <= 2, "neither while it snows: %s" % winter.rests)
		check(thaw.rests.y < 60 * 60 - 60, "the cover works while a pack thaws: %s" % thaw.rests)
		check(again.rests.y > 1100, "and rests once it is gone: %s" % again.rests)
	print("SNOW_ASLEEP_RESULT %s" % ("PASS" if fails == 0 else "FAIL"))
	WorldContracts.set_weather(null)
	quit(1 if fails else 0)
