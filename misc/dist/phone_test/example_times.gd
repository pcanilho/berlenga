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
#   half      at half the width and height without dynamic resolution, so two phones, or two builds, draw the same pixels
#   nowater, nosmoke, nohair, noshadows
#             "half" without the sea, Flow's smoke and fire, the hair, or the lights' shadows: what is gone is its cost, also
#             inside a pass that --gpu-profile gives as one
#   flat      "half" with every pixel shaded at the full rate (rendering/vrs/mode off)
#   coarse    "half" with every tile at 2x2, which looks coarse: does the phone shade less at all where it is told to?
#   allsteps  "half" with every physics step taken in slow frames too (physics/common/slow_frames_ticks_per_second 0)
#   twice     "half" with the sea's pixels shaded again at every triangle's edge (rendering/shading/shade_once/enabled off)
#   keep4     "half" whose Keep Varyings pass draws a quarter of the pixels (the picture is wrong: only that pass counts)
#   keep0     the same with none of the pixels: what is left is the vertices
#   tiny      "twice" at a quarter of the width and height: a quarter of its pixels, all its vertices
#   clouds, nowaveshadows, noclear, nomirror
#             "twice" with the clouds' code left in the shaders, and "twice" whose sea leaves out one part: its waves' shadows,
#             the view into the water, the screen's reflections. Compare them with "twice", not with "half"
#   medium    "twice" whose sea has every number of its own in 16 bits, also those that need 32: the picture may be wrong.
#             The time is about the least that marking the safe ones could reach
#
#   new, old, new2, old2
#             "half" with the sea's screen mirror marched as it is now, and with the steps it had before
#
# With --gpu-profile, "TIMES_AT <lap>/<stop>" in the log says which stop a table of passes belongs to.
#
# --laps=first,free plays only those. Saves user://<name>_report.json and user://<name>_<stop>.png, ends with
# "PHONE_SCENE <name> PASS".

const SKIPPED_AFTER_STILL := 12
const FIXED := {"free": 1.0, "apart": 1.0, "half": 0.5, "nowater": 0.5, "nosmoke": 0.5, "nohair": 0.5, "noshadows": 0.5, "flat": 0.5, "coarse": 0.5, "allsteps": 0.5, "twice": 0.5, "keep4": 0.5, "keep0": 0.5, "tiny": 0.25, "clouds": 0.5, "nowaveshadows": 0.5, "noclear": 0.5, "nomirror": 0.5, "medium": 0.5, "new": 0.5, "old": 0.5, "new2": 0.5, "old2": 0.5} # Drawn scale.
const SLOW_TICKS := ["physics/common/slow_frames_ticks_per_second", "physics/common/slow_frames_ticks_per_second.mobile"]
const NOT_ONCE := ["twice", "tiny", "clouds", "nowaveshadows", "noclear", "nomirror", "medium"]
const SEA_PARTS := {"nowaveshadows": "wave_shadows", "noclear": "clear_water", "nomirror": "screen_reflections"}
const LEFT_OUT := {"nowater": "PhysXWaterSurface3D", "nosmoke": "PhysXFlow3D", "nohair": "PhysXHair3D", "noshadows": "Light3D"}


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
var _slow_ticks := {} # the project's own values
var _ship: Node3D
var _stop: Node3D
var _seen := {}
var _rows := {} # "lap/stop": the sums below
var _stills := {}
var _closest := INF
var _skip := 0
var _hidden: Array[Node] = []
var _seas: Array[Node] = []
var _whole := {} # sea: its shader, while a lap draws it in 16 bits
var _rates := -1 # The viewport's own shading rate mode.
var _last := 0
var _tick_began := 0
var _physics := 0.0
var _ticks := 0 # Physics steps since the last frame: a slow frame owes several, each with its waves and smoke.
var _steps := 0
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
	if not OS.has_environment("BERLENGA_SLOW_TICK_MS"):
		OS.set_environment("BERLENGA_SLOW_TICK_MS", "2") # Physics steps over 2 ms are printed by their parts.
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
	_ticks += 1
	if _tick_began == 0:
		_tick_began = Time.get_ticks_usec()


func _on_frame() -> void:
	var now := Time.get_ticks_usec()
	_physics = (now - _tick_began) / 1000.0 if _tick_began else 0.0
	_tick_began = 0
	_steps = _ticks
	_ticks = 0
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
	if FIXED.has(_laps[_lap]):
		Engine.max_fps = 0 # The example may set its own limit at any time.
	if LEFT_OUT.has(_laps[_lap]):
		_leave_out(LEFT_OUT[_laps[_lap]]) # Every frame: a stop loads what it shows when the ship comes near.
	_add(ms)
	_move()


func _add(p_ms: float) -> void:
	if _stop == null:
		return
	if _skip > 0:
		_skip -= 1
		return
	for sea in _seas:
		if not sea.is_shader_ready():
			return # A part was just taken out of its shader, or put back.
	if _laps[_lap] in ["medium", "new", "old", "new2", "old2"] and RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_PIPELINE_COMPILES_IN_FLIGHT) > 0:
		return
	var key: String = _laps[_lap] + "/" + _stop.title
	if not _rows.has(key):
		_rows[key] = {"lap": _laps[_lap], "stop": _stop.title, "frames": PackedFloat32Array(), "gpu": PackedFloat32Array(), "cpu": 0.0, "physics": 0.0, "steps": 0, "draws": 0, "triangles": 0, "scale": 0.0, "late": 0}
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
	row.steps += _steps
	row.draws = maxi(row.draws, RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_TOTAL_DRAW_CALLS_IN_FRAME))
	row.triangles = maxi(row.triangles, RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_TOTAL_PRIMITIVES_IN_FRAME))
	row.scale += FIXED.get(_laps[_lap], _scales.scale())
	row.late += int(p_ms > 1500.0 / row.target)


func _leave_out(p_class: String) -> void:
	for node in get_tree().root.find_children("*", p_class, true, false):
		if node is Light3D and node.shadow_enabled:
			node.shadow_enabled = false
			_hidden.append(node)
		elif node is not Light3D and node.visible:
			node.visible = false
			_hidden.append(node)


func _bring_back() -> void:
	for node in _hidden:
		if not is_instance_valid(node):
			continue
		if node is Light3D:
			node.shadow_enabled = true
		else:
			node.visible = true
	_hidden.clear()


# Before the first of these laps and after the last, "seas" is empty and nothing waits.
func _sea_parts() -> void:
	var out: String = SEA_PARTS.get(_laps[_lap], "") if _lap < _laps.size() else ""
	if out and _seas.is_empty():
		_seas.assign(get_tree().root.find_children("*", "PhysXWaterSurface3D", true, false))
	for sea in _seas:
		for part: String in SEA_PARTS.values():
			if out == part or sea.water_material.get_shader_parameter(part) != null:
				sea.water_material.set_shader_parameter(part, out != part)
	var medium := _lap < _laps.size() and _laps[_lap] == "medium"
	if medium and _whole.is_empty():
		for sea in get_tree().root.find_children("*", "PhysXWaterSurface3D", true, false):
			_whole[sea] = sea.water_material.shader
			var shader := Shader.new()
			shader.code = _in_16_bits(sea.water_material.shader.code)
			sea.water_material.shader = shader
	elif not medium:
		for sea in _whole:
			sea.water_material.shader = _whole[sea]
		_whole.clear()
	print("TIMES_SEA without: %s%s" % [out if out else "nothing", ", in 16 bits" if medium else ""])


# A shader whose functions mark all their floats mediump. Uniforms, varyings, constants and structs keep theirs.
func _in_16_bits(p_code: String) -> String:
	var float_type := RegEx.create_from_string("(?<!mediump )(?<!highp )(?<!lowp )\\b(float|vec[234]) (?=[A-Za-z_]\\w*\\s*[=;,()])")
	var lines := p_code.split("\n")
	var in_struct := false
	for i in lines.size():
		var line := lines[i]
		in_struct = in_struct or line.begins_with("struct")
		var kept := in_struct or line.begins_with("uniform") or line.begins_with("varying") or line.begins_with("const") or line.begins_with("global") or line.begins_with("instance") or line.begins_with("#") or line.strip_edges().begins_with("//") or line.strip_edges().begins_with("for")
		in_struct = in_struct and not line.begins_with("}")
		if not kept:
			lines[i] = float_type.sub(line, "mediump $1 ", true)
	return "\n".join(lines)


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
		if _lap < _laps.size():
			var counts := _counters() # (Asks for the rates, which arrive some frames later: these are of the stop before.)
			print("TIMES_ONCE before this stop: %s of %s surfaces shaded once" % [counts.get("shade_once_drawn", "?"), counts.get("shade_once_asked", "?")])
			print("TIMES_RATES before this stop: %s%% of the shading, %s of %s tiles coarse" % [counts.get("rate_shaded_percent", "?"), counts.get("rate_tiles_coarse", "?"), counts.get("rate_tiles", "?")])
			print("TIMES_AT %s/%s" % [_laps[_lap], _stop.title])
	_closest = minf(_closest, away)
	if _lap < _laps.size() and _laps[_lap] == "pictures" and away > _closest + 1.0 and not _stills.has(_stop.title):
		_stills[_stop.title] = null
		_skip = SKIPPED_AFTER_STILL
		var title: String = _stop.title
		await RenderingServer.frame_post_draw
		_stills[title] = get_viewport().get_texture().get_image()


func _next_lap() -> void:
	print("PHONE_LAP %s done after %d s" % [_laps[_lap], (Time.get_ticks_msec() - _began) / 1000])
	for wake in get_tree().root.find_children("*", "PhysXWaterWake3D", true, false):
		if wake.has_method("get_step_count"):
			print("TIMES_WAKE %s: %d rounds on the GPU by frame %d" % [wake.name, wake.call("get_step_count"), Engine.get_frames_drawn()])
	_bring_back()
	if _rates < 0:
		_rates = get_viewport().vrs_mode
	_lap += 1
	if _lap < _laps.size():
		if _laps[_lap] == "coarse" and get_viewport().vrs_texture == null:
			var rate := Image.create_empty(16, 16, false, Image.FORMAT_RGBA8)
			rate.fill(Color8(85, 85, 0)) # 2x2, see Viewport.vrs_texture
			get_viewport().vrs_texture = ImageTexture.create_from_image(rate)
			get_viewport().vrs_update_mode = Viewport.VRS_UPDATE_ALWAYS
		get_viewport().vrs_mode = {"flat": Viewport.VRS_DISABLED, "coarse": Viewport.VRS_TEXTURE}.get(_laps[_lap], _rates)
		for setting in SLOW_TICKS:
			if ProjectSettings.has_setting(setting):
				if not _slow_ticks.has(setting):
					_slow_ticks[setting] = ProjectSettings.get_setting(setting)
				ProjectSettings.set_setting(setting, 0 if _laps[_lap] == "allsteps" else _slow_ticks[setting])
	_sea_parts()
	if _lap < _laps.size():
		ProjectSettings.set_setting("rendering/shading/lab_old_mirror", _laps[_lap].begins_with("old"))
		if _seas.is_empty():
			_seas.assign(get_tree().root.find_children("*", "PhysXWaterSurface3D", true, false))
	_skip = 30
	if _lap == _laps.size():
		_finish()
	elif FIXED.has(_laps[_lap]):
		ProjectSettings.set_setting("rendering/rendering_device/pass_overlap", _laps[_lap] != "apart")
		ProjectSettings.set_setting("rendering/shading/shade_once/enabled", _laps[_lap] not in NOT_ONCE)
		ProjectSettings.set_setting("rendering/shading/shade_once/lab_keep", {"keep4": 1, "keep0": 2}.get(_laps[_lap], 0))
		ProjectSettings.set_setting("rendering/shading/lab_clouds_code", _laps[_lap] == "clouds")
		if DisplayServer.window_get_vsync_mode() == DisplayServer.VSYNC_ENABLED:
			DisplayServer.window_set_vsync_mode(DisplayServer.VSYNC_DISABLED)
			await get_tree().process_frame
			if DisplayServer.window_get_vsync_mode() != DisplayServer.VSYNC_DISABLED: # (Not on Android.)
				DisplayServer.window_set_vsync_mode(DisplayServer.VSYNC_MAILBOX)
		# (A phone reads the setting's ".mobile" form where the project has one.)
		for setting in ["rendering/scaling_3d/dynamic_resolution", "rendering/scaling_3d/dynamic_resolution.mobile"]:
			if ProjectSettings.has_setting(setting):
				ProjectSettings.set_setting(setting, false)
		get_viewport().scaling_3d_scale = FIXED[_laps[_lap]]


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
			"cpu_ms": snappedf(row.cpu / n, 0.01), "physics_ms": snappedf(row.physics / n, 0.01), "steps": snappedf(float(row.steps) / n, 0.01),
			"scale": snappedf(row.scale / n, 0.01), "draws": row.draws, "triangles": row.triangles,
		})
	var size := get_window().size
	var report := {
		"device": OS.get_model_name(), "gpu": RenderingServer.get_video_adapter_name(), "system": OS.get_version(),
		"renderer": RenderingServer.get_current_rendering_method(), "width": size.x, "height": size.y,
		"screen_hz": DisplayServer.screen_get_refresh_rate(), "resolution_held": _scales.held(), "stops": rows,
		"start": _start, "pipelines": _pipelines(), "features": _counters(), # The counts of the last frame, or since the start.
	}
	for title: String in _stills:
		if _stills[title]:
			_stills[title].save_png("user://%s_%s.png" % [_name, title.to_snake_case().replace(" ", "_")])
	var f := FileAccess.open("user://%s_report.json" % _name, FileAccess.WRITE)
	f.store_string(JSON.stringify(report, "\t"))
	f.close()
	print("PHONE_SCENE %s PASS" % _name)
	# As a scene after it in the same app expects them.
	Engine.max_fps = 0
	get_tree().physics_interpolation = false
	DisplayServer.window_set_vsync_mode(DisplayServer.VSYNC_ENABLED)
	get_tree().quit()
