extends "res://phone_scene.gd"
# What a generated river valley takes on a phone: main memory and video memory through its set-up and the first minutes,
# then GPU time and frame rate standing, walking, and standing without one part at a time (plain_sky: a plain sky for the weather's with its clouds). The scene is docs/templates/river_valley with stones, all of it the
# engine's own content. The first start works the whole valley out on the phone. A later one finds it in the world cache, so
# compare first starts only: report "world_cache" says which it was.
#   --size=M     metres across (2048)
#   --minutes=N  the camera stands this long before the first timed block, memory noted every ten seconds (3)
#   --quick      for software drivers: a quarter of the resolution, short blocks and no clouds. (Such a driver compiles
#                every shader into gigabytes of processor code: with clouds it needs more than 14 GB.)
#
# Memory is of three kinds, in MB:
#   engine    what the engine counts itself (needs a debug build, 0 in a release one)
#   anon      the process's own pages and what the system swapped out of them (RssAnon + VmSwap). Google Play's limits
#             count these: support.google.com/googleplay/android-developer/answer/18852573. The driver's are in it.
#   resident  with the files it has mapped (VmRSS)
#   video     textures, buffers and the rest that the renderer asked the driver for. On a phone they are in the same
#             memory; whether the driver counts them as the process's own pages differs, so read both.

const EYE := 1.7
const WALK := 1.4 # Metres a second.
const BLOCK := 30.0
const SETTLE := 5.0
const LIMITS := [[4, 2.25], [6, 2.75], [8, 3.5], [12, 4.0], [16, 5.0]] # GB of the phone, GB that Google Play allows.

var _size := 2048.0
var _minutes := 3.0
var _block_seconds := BLOCK
var _quick := false
var _terrain: TerrainGenerator3D
var _ground: Landscape3D
var _data: TerrainDataMap3D
var _grass: GrassField3D
var _plants: VegetationField3D
var _rocks: RockField3D
var _weather: WeatherMap3D
var _climate := ClimateRecipe.new()
# Builds near leaves as the camera moves, so it stays.
var _trees := TreeGenerator.new()

var _stage := "start"
var _began := Time.get_ticks_msec()
var _peaks := {} # Of each stage: its largest numbers, by a thread, since the main one is busy.
var _peaks_lock := Mutex.new()
var _sampler := Thread.new()
var _sampling := true
var _walked := 0.0
var _path: PackedVector3Array = []


func _ready() -> void:
	if not stage("valley", 0.0):
		return
	for argument in OS.get_cmdline_user_args():
		if argument.begins_with("--size="):
			_size = argument.get_slice("=", 1).to_float()
		elif argument.begins_with("--minutes="):
			_minutes = argument.get_slice("=", 1).to_float()
	get_viewport().scaling_3d_scale = clampf(720.0 / minf(get_window().size.x, get_window().size.y), 0.25, 1.0)
	if "--quick" in OS.get_cmdline_user_args():
		get_viewport().scaling_3d_scale *= 0.25
		_block_seconds = 5.0
		_quick = true
	number("size_m", _size)
	number("quality_level", RenderingQuality.get_level())
	number("phone_memory_mb", OS.get_memory_info().physical / 1048576)
	_sampler.start(_sample)
	# (--disable-render-loop: an export's list of shaders needs the scene built, not drawn.)
	var recording := not RenderingServer.render_loop_enabled
	if recording:
		RenderingServer.viewport_set_active(get_viewport().get_viewport_rid(), false)

	_enter("sky")
	_sky()
	await _frames(2)
	_enter("land")
	_land()
	await _frames(2)
	_enter("rivers")
	await _rivers()
	_enter("plants")
	_grow()
	await _frames(2)
	_find_path()
	check(_path.size() > 1, "there is a dry way along the river")
	_place(0.0)
	_enter("stones")
	_stones()
	await _frames(2)
	if not recording:
		_rocks.finish_streaming(300000.0) # As a loading screen does.
	_enter("streaming")
	await _streamed()
	if recording:
		get_tree().quit()
		return
	number("setup_seconds", snappedf((Time.get_ticks_msec() - _began) / 1000.0, 0.1))
	check(_plants.get_plant_count() > 100, "plants stand by the river (%d)" % _plants.get_plant_count())
	await shot("start")

	_enter("standing")
	await _stand(_minutes * 60.0)
	await _block("stand", 0.0)
	await shot("stand")
	_enter("walking")
	await _block("walk", WALK)
	await shot("walk")
	await _block("walk2", WALK)
	_place(0.0)
	_enter("back")
	await _block("stand2", 0.0)
	_enter("parts")
	await _parts()
	_sampling = false
	_sampler.wait_to_finish()
	_judge()
	finish()


func _exit_tree() -> void:
	_sampling = false
	if _sampler.is_started():
		_sampler.wait_to_finish()


# The parts, each a stage of its own in the report.

func _sky() -> void:
	_climate.temperature_january = 1.0
	_climate.temperature_july = 17.0
	_climate.precipitation = 1100.0
	var clock := SkyClock.new()
	clock.latitude = 45.0
	clock.longitude = 0.0
	clock.month = 6
	clock.day = 21
	clock.time_of_day = 16.0
	clock.name = "Clock"
	add_child(clock)
	clock.sun_light = clock.get_path_to(sun)
	_weather = WeatherMap3D.new()
	_weather.extent = 4096.0
	_weather.climate = _climate
	_weather.transition_time = 0.0
	_weather.cloud_regime_from_weather = false
	_weather.cloud_cover = 0.15
	_weather.cloud_type = 0.3
	_weather.humidity = 0.45
	_weather.temperature = 24.0
	_weather.rain_rate = 0.0
	_weather.name = "Weather"
	add_child(_weather)
	_weather.sky_clock = _weather.get_path_to(clock)
	_weather.sun_light = _weather.get_path_to(sun)
	var environment := Environment.new()
	environment.background_mode = Environment.BG_SKY
	environment.sky = Sky.new()
	environment.sky.sky_material = ProceduralSkyMaterial.new() if _quick else WeatherSkyMaterial.new()
	environment.sky.process_mode = Sky.PROCESS_MODE_INCREMENTAL
	environment.ambient_light_source = Environment.AMBIENT_SOURCE_SKY
	environment.reflected_light_source = Environment.REFLECTION_SOURCE_SKY
	environment.tonemap_mode = Environment.TONE_MAPPER_AGX
	(find_children("*", "WorldEnvironment", true, false)[0] as WorldEnvironment).environment = environment
	cam.far = 20000.0
	cam.fov = 60.0
	cam.position = Vector3(12, 56, -95)


func _land() -> void:
	var by := _size / 2048.0
	_terrain = TerrainGenerator3D.new()
	_terrain.name = "Terrain"
	_terrain.size = Vector2(_size, _size)
	_terrain.seed = 7
	_terrain.base_uplift = 0.6
	_terrain.outlet_edges = 0
	_terrain.ocean_edges = TerrainGenerator3D.OUTLET_POSITIVE_Z
	_terrain.water_river_min_area = 200000.0
	_terrain.glacial_enabled = false
	_terrain.dunes_enabled = false
	_terrain.climate_recipe = _climate
	_terrain.river_month = 5
	var valley := TerrainGuide3D.new()
	valley.mode = TerrainGuide3D.MODE_LOWER
	valley.width = 400.0 * by
	valley.strength = 0.2
	valley.curve = Curve3D.new()
	for point: Vector3 in [Vector3(-150, 0, -1000), Vector3(120, 0, -450), Vector3(-80, 0, 150), Vector3(60, 0, 1000)]:
		valley.curve.add_point(point * by)
	_terrain.add_child(valley)
	# The river's land beyond the map's edge.
	var upstream := Marker3D.new()
	upstream.name = "Upstream"
	upstream.position = Vector3(-150, 0, -1000) * by
	upstream.set_meta("area", 150.0)
	_terrain.add_child(upstream)
	_terrain.inflows = [NodePath("Upstream")]
	add_child(_terrain)
	var material := TerrainMaterial3D.new()
	material.geology_enabled = false
	_ground = Landscape3D.new()
	_ground.name = "Ground"
	_ground.material = material
	add_child(_ground)
	_ground.source = _ground.get_path_to(_terrain)
	_data = TerrainDataMap3D.new()
	_data.name = "Map"
	_data.size = _size * 1.5
	_data.climate_recipe = _climate
	_data.bake_on_ready = false
	add_child(_data)
	_data.height_source = _data.get_path_to(_terrain)
	_data.geology_source = _data.get_path_to(_terrain)


# A river lays its sections on its first physics frame, and only then the map knows where the water is.
func _rivers() -> void:
	for i in 2:
		await get_tree().physics_frame
	var water: Array[NodePath] = []
	for node in _terrain.find_children("*", "", true, false):
		if node is PhysXRiver3D:
			if node.get_section_count() < 2:
				node.rebuild()
			water.append(_data.get_path_to(node))
		elif node.has_method("get_water_level"):
			water.append(_data.get_path_to(node))
	check(water.size() > 1, "the valley has rivers and a sea (%d)" % water.size())
	_data.water_sources = water
	_data.bake()


func _grow() -> void:
	var sward := PlantSpecies.new()
	sward.slope_range = Vector2(0, 35)
	var grass := GrassField3D.new()
	grass.rules = sward
	grass.ground_tint_enabled = true
	grass.far_shell = true
	grass.far_shell_range = 500.0
	grass.far_bake = true
	add_child(grass)
	_grass = grass
	grass.data_map = grass.get_path_to(_data)
	var season := _weather.get_season()
	_trees.set_season(season)
	var biome := _trees.make_stand(TreeGenerator.STAND_FLOODPLAIN_WILLOW, 3)
	for species in PlantGenerator.make_banks(PlantGenerator.BANKS_STREAM, 3, true, season):
		biome.species.append(species)
	_plants = VegetationField3D.new()
	_plants.populate_on_ready = false
	add_child(_plants)
	_plants.data_map = _plants.get_path_to(_data)
	_plants.weather_map = _plants.get_path_to(_weather)
	_plants.biome = biome
	_plants.populate()


func _stones() -> void:
	_rocks = RockField3D.new()
	add_child(_rocks)
	_rocks.generator = _rocks.get_path_to(_terrain)


# Along the longest river, at the side of its water.
func _find_path() -> void:
	var longest: PhysXRiver3D
	for river: PhysXRiver3D in _terrain.find_children("*", "PhysXRiver3D", true, false):
		if longest == null or river.curve.get_baked_length() > longest.curve.get_baked_length():
			longest = river
	if longest == null:
		return
	var points := longest.curve.get_baked_points()
	var last := Vector3.INF
	for i in range(points.size() / 3, points.size() - 1):
		var at := longest.to_global(points[i])
		if last.is_finite() and Vector2(at.x - last.x, at.z - last.z).length() < 8.0:
			continue
		var along := longest.to_global(points[i + 1]) - at
		var side := Vector3(-along.z, 0.0, along.x).normalized()
		last = at
		for off: float in [12.0, 16.0, 22.0, 30.0]:
			var ground := at + side * off
			ground.y = _terrain.get_height(ground)
			if ground.y > at.y + 0.3:
				_path.append(ground)
				break
		if _path.size() > 60:
			break


func _place(p_metres: float) -> void:
	var left := p_metres
	for i in _path.size() - 1:
		var a := _path[i]
		var b := _path[i + 1]
		var length := Vector2(b.x - a.x, b.z - a.z).length()
		if left <= length or i == _path.size() - 2:
			var at := a.lerp(b, clampf(left / length, 0.0, 1.0))
			at.y = _terrain.get_height(at) + EYE
			var ahead := _path[mini(i + 6, _path.size() - 1)]
			ahead.y = at.y - 1.0
			if ahead.distance_to(at) > 1.0:
				# (Turned slowly, or each corner of the way would be a jump.)
				var wanted := Transform3D(Basis.IDENTITY, at).looking_at(ahead).basis.get_rotation_quaternion()
				cam.quaternion = wanted if p_metres == 0.0 else cam.quaternion.slerp(wanted, 0.05)
			cam.position = at
			return
		left -= length


# What is still being built, at most two minutes.
func _streamed() -> void:
	var until := Time.get_ticks_msec() + 120000
	while Time.get_ticks_msec() < until:
		await _frames(5)
		if _rocks.get_cells_pending() == 0 and _plants.get_stream_pending() == 0 and not _ground.get_stats().get("busy", false):
			return
	print("  still streaming after two minutes: %d cells of stones, %d tiles of plants" % [_rocks.get_cells_pending(), _plants.get_stream_pending()])


func _frames(p_count: int) -> void:
	for i in p_count:
		await get_tree().process_frame


# Memory every ten seconds.
func _stand(p_seconds: float) -> void:
	var rows := []
	var began := Time.get_ticks_msec()
	var next := 0.0
	while true:
		var now := (Time.get_ticks_msec() - began) / 1000.0
		if now >= next:
			var row := _memory()
			row["seconds"] = snappedf(now, 0.1)
			rows.append(row)
			next += 10.0
		if now >= p_seconds:
			break
		await get_tree().process_frame
	number("minutes", rows)


# Real seconds, here and in the blocks: --fixed-fps counts drawn frames, and a timer would wait for those.
func _wait(p_seconds: float) -> void:
	var began := Time.get_ticks_usec()
	var frames := 0
	while Time.get_ticks_usec() - began < p_seconds * 1e6 or frames < 3:
		await get_tree().process_frame
		frames += 1


# The same view without one part at a time: what each part costs is the difference to "stand2". With a quarter of the
# pixels last: a frame that gets no shorter spends its time on triangles, not on pixels.
func _parts() -> void:
	var seconds := minf(_block_seconds, 10.0)
	for part: Array in [["no_grass", _grass], ["no_plants", _plants], ["no_stones", _rocks]]:
		part[1].visible = false
		await _block(part[0], 0.0, seconds)
		part[1].visible = true
	sun.shadow_enabled = false
	await _block("no_shadows", 0.0, seconds)
	sun.shadow_enabled = true
	if not _quick:
		var sky: Sky = (find_children("*", "WorldEnvironment", true, false)[0] as WorldEnvironment).environment.sky
		var weather_sky := sky.sky_material
		sky.sky_material = ProceduralSkyMaterial.new()
		await _block("plain_sky", 0.0, seconds)
		sky.sky_material = weather_sky
	if not _quick:
		await _restores()
	get_viewport().scaling_3d_scale *= 0.5
	await _block("quarter_pixels", 0.0, seconds)
	get_viewport().scaling_3d_scale *= 2.0


# The two ways to put a kept shadow map back under what moves, in the order that a warming phone favours neither.
func _restores() -> void:
	const SETTING := "rendering/lights_and_shadows/mobile/cached_shadow_restore"
	var was: int = ProjectSettings.get_setting(SETTING, 0)
	for lap: Array in [["restore_in_pass_1", 0], ["restore_copied_1", 1], ["restore_copied_2", 1], ["restore_in_pass_2", 0]]:
		ProjectSettings.set_setting(SETTING, lap[1])
		var before := RenderingServer.get_perf_feature_counters()
		await _block(lap[0], 0.0, minf(_block_seconds, 10.0))
		var after := RenderingServer.get_perf_feature_counters()
		for way: String in ["shadow_restores_in_pass", "shadow_restores_copied"]:
			number("%s_%s" % [lap[0], way.trim_prefix("shadow_restores_")], after.get(way, 0) - before.get(way, 0))
	ProjectSettings.set_setting(SETTING, was)


func _block(p_key: String, p_speed: float, p_seconds := _block_seconds) -> void:
	await _wait(SETTLE)
	var viewport := get_viewport().get_viewport_rid()
	var gpu := []
	var frame := []
	var began := Time.get_ticks_usec()
	var last := began
	while Time.get_ticks_usec() - began < p_seconds * 1e6 or frame.size() < 3:
		await get_tree().process_frame
		var now := Time.get_ticks_usec()
		if p_speed > 0.0:
			_walked += p_speed * minf((now - last) / 1e6, 0.1)
			_place(_walked)
		frame.append((now - last) / 1000.0)
		last = now
		gpu.append(RenderingServer.viewport_get_measured_render_time_gpu(viewport))
	for list: Array in [gpu, frame]:
		list.sort()
	number(p_key + "_gpu_ms", snappedf(gpu[gpu.size() / 2], 0.01))
	number(p_key + "_frame_ms", snappedf(frame[frame.size() / 2], 0.01))
	number(p_key + "_frame_ms_p99", snappedf(frame[int((frame.size() - 1) * 0.99)], 0.01))
	number(p_key + "_fps", snappedf(frame.size() * 1e6 / (last - began), 0.1))
	number(p_key + "_frames", frame.size())
	for info: Array in [["ktris", RenderingServer.VIEWPORT_RENDER_INFO_PRIMITIVES_IN_FRAME, 1000], ["draws", RenderingServer.VIEWPORT_RENDER_INFO_DRAW_CALLS_IN_FRAME, 1]]:
		for pass_type: Array in [["", RenderingServer.VIEWPORT_RENDER_INFO_TYPE_VISIBLE], ["shadow_", RenderingServer.VIEWPORT_RENDER_INFO_TYPE_SHADOW]]:
			number("%s_%s%s" % [p_key, pass_type[0], info[0]], RenderingServer.viewport_get_render_info(viewport, pass_type[1], info[1]) / info[2])
	print("  %s: %s ms GPU, %s fps, slowest hundredth %s ms" % [p_key, report[p_key + "_gpu_ms"], report[p_key + "_fps"], report[p_key + "_frame_ms_p99"]])


# Memory.

func _enter(p_stage: String) -> void:
	_peaks_lock.lock()
	_stage = p_stage
	_peaks_lock.unlock()
	print("PHONE_VALLEY %.1f s: %s, %s" % [(Time.get_ticks_msec() - _began) / 1000.0, p_stage, _memory()])


static func _process_memory() -> Dictionary:
	var text := ""
	if OS.has_feature("android"):
		# FileAccess goes through Android's storage there, which has no /proc; a command of the app's own may read it.
		var output := []
		OS.execute("/system/bin/cat", ["/proc/%d/status" % OS.get_process_id()], output)
		text = "".join(output)
	else:
		var file := FileAccess.open("/proc/self/status", FileAccess.READ)
		while file != null:
			var line := file.get_line() # (Its length is given as 0, so it can't be read whole.)
			if line.is_empty():
				break
			text += line + "\n"
	var found := {}
	for line in text.split("\n", false):
		var part := line.replace("\t", " ").split(" ", false)
		if part.size() == 3 and part[0] in ["VmRSS:", "VmHWM:", "RssAnon:", "VmSwap:"]:
			found[part[0].trim_suffix(":")] = part[1].to_int() / 1024
	return found


static func _memory() -> Dictionary:
	var process := _process_memory()
	return {
		"engine": OS.get_static_memory_usage() / 1048576,
		"anon": process.get("RssAnon", 0) + process.get("VmSwap", 0),
		"resident": process.get("VmRSS", 0),
		"textures": RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_TEXTURE_MEM_USED) / 1048576,
		"buffers": RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_BUFFER_MEM_USED) / 1048576,
		"video": RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_VIDEO_MEM_USED) / 1048576,
	}


func _sample() -> void:
	while _sampling:
		var process := _process_memory()
		var now := {"engine": OS.get_static_memory_usage() / 1048576, "anon": process.get("RssAnon", 0) + process.get("VmSwap", 0), "resident": process.get("VmRSS", 0)}
		_peaks_lock.lock()
		var peak: Dictionary = _peaks.get_or_add(_stage, {})
		for key: String in now:
			peak[key] = maxi(peak.get(key, 0), now[key])
		_peaks_lock.unlock()
		OS.delay_msec(500 if OS.has_feature("android") else 100) # (A command for each look there.)


func _judge() -> void:
	number("peak_mb", _peaks)
	number("end_mb", _memory())
	number("engine_peak_mb", OS.get_static_memory_peak_usage() / 1048576)
	number("resident_peak_mb", _process_memory().get("VmHWM", 0))
	var most := 0
	for peak: Dictionary in _peaks.values():
		most = maxi(most, peak["anon"])
	number("anon_peak_mb", most)
	var cache := TerrainGenerator3D.get_world_cache_stats()
	cache.erase("stages")
	number("world_cache", cache)
	check(most > 0, "the process's own memory can be read")
	var gb: float = report["phone_memory_mb"] / 1024.0
	for limit: Array in LIMITS:
		if gb <= limit[0]:
			number("google_play_limit_mb", int(limit[1] * 1024))
			if _quick: # Its driver's gigabytes are no phone's.
				break
			check(most < limit[1] * 1024, "its peak of %d MB fits what Google Play allows on this phone (%d)" % [most, limit[1] * 1024])
			break
