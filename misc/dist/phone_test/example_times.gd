# This file is part of Berlenga. Licensed under the Mozilla Public License 2.0 (see COPYRIGHT.txt).
extends Node
# Times a project of examples/ on a phone, stop by stop. tools/phone_test.sh adds it to the exported app as an autoload; the
# example itself holds none of it. An example that has laps marks them with two groups: "ship" (what goes round) and
# "stops" (nodes with a title). A frame belongs to the stop nearest to the ship.
#
#   first     the first lap after a start, as it ships: shaders and the stops' first loads show here
#   shipped   the same again
#   pictures  the same, with a still at every stop (its readback's frames are left out of the times)
#   free      at the whole size, no V-Sync, no limit: what the phone could do
#   apart     the same without pass overlap, so between two "free" laps (counted as one) it shows what that saves
#   flat1 ..  as "free" with every pixel shaded at the full rate, its analysis passes gone too
#   rates1 .. as "free" with the shading rates of rendering/vrs/mode = Adaptive. Each number is a lap of its own, so
#             --laps=first,flat1,rates1,rates2,flat2 evens out a phone that warms up. All count the rates at
#             every stop, and flat1 and rates1 take a still there.
#
# --laps=first,free plays only those. Saves user://<name>_report.json and user://<name>_<stop>.png, ends with
# "PHONE_SCENE <name> PASS".

const SKIPPED_AFTER_STILL := 12


class Scales:
	extends Logger
	# The last drawn scale and the reasons for a held one, from what the engine prints (from any thread).
	var _mutex := Mutex.new()
	var _scale := 1.0
	var _held := PackedStringArray()

	func _log_message(p_message: String, _error: bool) -> void:
		if not p_message.begins_with("DYNRES"):
			return
		_mutex.lock()
		if p_message.begins_with("DYNRES scale "):
			_scale = p_message.get_slice("-> ", 1).to_float()
		elif not _held.has(p_message.strip_edges()):
			_held.append(p_message.strip_edges())
		_mutex.unlock()

	func scale() -> float:
		_mutex.lock()
		var s := _scale
		_mutex.unlock()
		return s

	func held() -> PackedStringArray:
		_mutex.lock()
		var h := _held.duplicate()
		_mutex.unlock()
		return h


var _name: String = ProjectSettings.get_setting("phone_test/name", "example")
var _laps := PackedStringArray(["first", "shipped", "pictures", "free"])
var _lap := 0
var _ship: Node3D
var _stop: Node3D
var _seen := {}
var _rows := {} # "lap/stop": the sums below
var _stills := {}
var _rates := {} # "lap/stop": what was shaded at a lower rate.
var _saving: Array[int] = []
var _closest := INF
var _skip := 0
var _last := 0
var _tick_began := 0
var _physics := 0.0
var _began := Time.get_ticks_msec()
var _scales := Scales.new()
var _start := {}
var _start_log: Thread # Once a second while the start goes on, which blocks the main thread for seconds at a time.
var _started := false


# Memory beside the pipelines being built at that moment: does the peak come with them?
func _log_start() -> void:
	var rows := []
	while not _started and rows.size() < 180:
		var row := {"ms": Time.get_ticks_msec(), "pipelines_in_flight": RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_PIPELINE_COMPILES_IN_FLIGHT)}
		var status := FileAccess.open("/proc/self/status", FileAccess.READ) # (Linux and Android.)
		while status and not status.eof_reached():
			var line := status.get_line()
			if line.begins_with("VmRSS:") or line.begins_with("VmHWM:") or line.begins_with("VmSwap:"):
				row[line.get_slice(":", 0)] = roundi(line.get_slice(":", 1).strip_edges().to_float() / 1024.0)
		rows.append(row)
		OS.delay_msec(1000)
	_start.each_second = rows


func _ready() -> void:
	_start_log = Thread.new()
	_start_log.start(_log_start)
	for arg in OS.get_cmdline_user_args():
		if arg.begins_with("--laps="):
			_laps = arg.get_slice("=", 1).split(",")
	process_mode = PROCESS_MODE_ALWAYS
	OS.set_environment("BERLENGA_DYNRES_LOG", "1") # The engine then prints every change of the drawn scale.
	OS.add_logger(_scales)
	RenderingServer.viewport_set_measure_render_time(get_viewport().get_viewport_rid(), true)
	get_tree().physics_frame.connect(_on_tick)
	get_tree().process_frame.connect(_on_frame)
	await RenderingServer.frame_post_draw
	_start.first_picture_ms = Time.get_ticks_msec()


func _counters() -> Dictionary:
	return RenderingServer.call("get_perf_feature_counters") if RenderingServer.has_method("get_perf_feature_counters") else {}


func _pipelines() -> Dictionary:
	return {
		"canvas": Performance.get_monitor(Performance.PIPELINE_COMPILATIONS_CANVAS), "mesh": Performance.get_monitor(Performance.PIPELINE_COMPILATIONS_MESH),
		"surface": Performance.get_monitor(Performance.PIPELINE_COMPILATIONS_SURFACE), "draw": Performance.get_monitor(Performance.PIPELINE_COMPILATIONS_DRAW),
		"specialization": Performance.get_monitor(Performance.PIPELINE_COMPILATIONS_SPECIALIZATION),
	}


func _exit_tree() -> void:
	_started = true
	if _start_log.is_started():
		_start_log.wait_to_finish()


func _on_tick() -> void:
	if _tick_began == 0:
		_tick_began = Time.get_ticks_usec()


func _on_frame() -> void:
	var now := Time.get_ticks_usec()
	_physics = (now - _tick_began) / 1000.0 if _tick_began else 0.0
	_tick_began = 0
	var ms := (now - _last) / 1000.0
	var first := _last == 0
	_last = now
	if Engine.get_frames_drawn() == 60: # A start is over when frames follow each other.
		_start.frame_60_ms = Time.get_ticks_msec()
		_start.shaders_compiled = _counters().get("shader_variants_compiled", -1)
		_start.pipelines = _pipelines()
		_started = true
		_start_log.wait_to_finish()
		print("PHONE_START ", JSON.stringify(_start))
	if _lap >= _laps.size() or first:
		return
	if _ship == null:
		_ship = get_tree().get_first_node_in_group("ship")
		return
	if _is_free():
		Engine.max_fps = 0 # The example may set its own limit at any time.
	_add(ms)
	_move()


func _is_free() -> bool:
	return _laps[_lap] in ["free", "apart"] or _is_rated()


func _is_rated() -> bool:
	return _laps[_lap].begins_with("flat") or _laps[_lap].begins_with("rates")


func _add(p_ms: float) -> void:
	if _stop == null:
		return
	if _skip > 0:
		_skip -= 1
		return
	var key: String = _laps[_lap] + "/" + _stop.title
	if not _rows.has(key):
		_rows[key] = {"lap": _laps[_lap], "stop": _stop.title, "frames": PackedFloat32Array(), "gpu": PackedFloat32Array(), "cpu": 0.0, "physics": 0.0, "draws": 0, "triangles": 0, "scale": 0.0, "late": 0, "heat": 0, "headroom": -1.0}
	var row: Dictionary = _rows[key]
	var viewport := get_viewport().get_viewport_rid()
	var rate := DisplayServer.screen_get_refresh_rate()
	if not rate > 0.0: # (Unknown is -1, or not a number.)
		rate = 60.0
	row.target = roundi(minf(rate, Engine.max_fps) if Engine.max_fps > 0 else rate)
	row.frames.append(p_ms)
	row.gpu.append(RenderingServer.viewport_get_measured_render_time_gpu(viewport))
	row.cpu += RenderingServer.viewport_get_measured_render_time_cpu(viewport) + RenderingServer.get_frame_setup_time_cpu()
	row.physics += _physics
	row.draws = maxi(row.draws, RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_TOTAL_DRAW_CALLS_IN_FRAME))
	row.triangles = maxi(row.triangles, RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_TOTAL_PRIMITIVES_IN_FRAME))
	row.scale += _scales.scale() if not _is_free() else 1.0
	row.heat = maxi(row.heat, OS.get_thermal_state()) # OS.ThermalState: 0 nominal to 3 critical, -1 unknown.
	row.headroom = maxf(row.headroom, OS.get_thermal_headroom(0)) # 1.0: the system throttles hard. -1.0 unknown.
	row.late += int(p_ms > 1500.0 / row.target)


func _move() -> void:
	var stops := get_tree().get_nodes_in_group("stops")
	var nearest: Node3D
	var away := INF
	for stop: Node3D in stops:
		var d := Vector2(stop.global_position.x - _ship.global_position.x, stop.global_position.z - _ship.global_position.z).length()
		if d < away:
			away = d
			nearest = stop
	if nearest != _stop:
		_closest = INF
		if _seen.size() == stops.size() and nearest == _seen.keys()[0]:
			_next_lap()
			_seen.clear()
		_stop = nearest
		_seen[nearest] = true
	_closest = minf(_closest, away)
	if _lap < _laps.size() and (_laps[_lap] == "pictures" or _is_rated()) and away > _closest + 1.0 and not _stills.has(_still_name()):
		var title := _still_name()
		_stills[title] = null
		_skip = SKIPPED_AFTER_STILL
		if _is_rated():
			_count_rates(title)
			if not _laps[_lap].ends_with("1"):
				return
		await RenderingServer.frame_post_draw
		var still := get_viewport().get_texture().get_image()
		if title.begins_with("flat") or title.begins_with("rates"): # Two a stop are too many to hold in a phone's memory.
			_saving.append(WorkerThreadPool.add_task(func() -> void: still.save_png(_still_path(title)))) # (A Callable of the image would not keep it.)
		else:
			_stills[title] = still


func _still_name() -> String:
	return _stop.title if _laps[_lap] == "pictures" else _laps[_lap] + " " + _stop.title


func _still_path(p_title: String) -> String:
	return "user://%s_%s.png" % [_name, p_title.to_snake_case().replace(" ", "_")]


# The counters ask the next frames for their counts, which arrive some frames later: ask, wait, read.
func _count_rates(p_title: String) -> void:
	_counters()
	for i in 8:
		await get_tree().process_frame
	var counters := _counters()
	_rates[p_title] = {"tiles": counters.get("rate_tiles", -1), "coarse": counters.get("rate_tiles_coarse", -1), "shaded_percent": counters.get("rate_shaded_percent", -1)}


func _next_lap() -> void:
	print("PHONE_LAP %s done after %d s" % [_laps[_lap], (Time.get_ticks_msec() - _began) / 1000])
	_lap += 1
	_skip = 30
	if _lap == _laps.size():
		_finish()
	elif _is_free():
		ProjectSettings.set_setting("rendering/rendering_device/pass_overlap", _laps[_lap] != "apart")
		if _is_rated():
			get_viewport().vrs_mode = Viewport.VRS_ADAPTIVE if _laps[_lap].begins_with("rates") else Viewport.VRS_DISABLED
		DisplayServer.window_set_vsync_mode(DisplayServer.VSYNC_DISABLED)
		await get_tree().process_frame
		if DisplayServer.window_get_vsync_mode() != DisplayServer.VSYNC_DISABLED: # (Not on Android.)
			DisplayServer.window_set_vsync_mode(DisplayServer.VSYNC_MAILBOX)
		# (A phone reads the setting's ".mobile" form where the project has one.)
		for setting in ["rendering/scaling_3d/dynamic_resolution", "rendering/scaling_3d/dynamic_resolution.mobile"]:
			if ProjectSettings.has_setting(setting):
				ProjectSettings.set_setting(setting, false)


func _finish() -> void:
	var rows := []
	for row: Dictionary in _rows.values():
		var n: int = row.frames.size()
		var total := 0.0
		for ms in row.frames:
			total += ms
		row.frames.sort()
		row.gpu.sort()
		rows.append({
			"lap": row.lap, "stop": row.stop, "target": row.target, "frames": n,
			"fps": snappedf(1000.0 * n / total, 0.1),
			"ms_p99": snappedf(row.frames[int((n - 1) * 0.99)], 0.01), "ms_worst": snappedf(row.frames[-1], 0.01),
			"late": snappedf(float(row.late) / n, 0.001),
			"gpu_ms": snappedf(row.gpu[n / 2], 0.01), "gpu_ms_p99": snappedf(row.gpu[int((n - 1) * 0.99)], 0.01),
			"cpu_ms": snappedf(row.cpu / n, 0.01), "physics_ms": snappedf(row.physics / n, 0.01),
			"scale": snappedf(row.scale / n, 0.01), "heat": row.heat, "headroom": snappedf(row.headroom, 0.01), "draws": row.draws, "triangles": row.triangles,
		})
	var size := get_window().size
	var report := {
		"device": OS.get_model_name(), "gpu": RenderingServer.get_video_adapter_name(), "system": OS.get_version(),
		"renderer": RenderingServer.get_current_rendering_method(), "width": size.x, "height": size.y,
		"screen_hz": DisplayServer.screen_get_refresh_rate(), "resolution_held": _scales.held(), "stops": rows,
		"start": _start, "pipelines": _pipelines(), "features": _counters(), "rates": _rates, # The counts of the last frame, or since the start.
	}
	for title: String in _stills:
		if _stills[title]:
			_stills[title].save_png(_still_path(title))
	for task in _saving:
		WorkerThreadPool.wait_for_task_completion(task)
	var f := FileAccess.open("user://%s_report.json" % _name, FileAccess.WRITE)
	f.store_string(JSON.stringify(report, "\t"))
	f.close()
	print("PHONE_SCENE %s PASS" % _name)
	# As a scene after it in the same app expects them.
	Engine.max_fps = 0
	get_tree().physics_interpolation = false
	DisplayServer.window_set_vsync_mode(DisplayServer.VSYNC_ENABLED)
	get_tree().quit()
