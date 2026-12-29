class_name Benchmark
extends Node
## Measures one lap of the harbour, sailed by the autopilot, at a fixed picture size. Frame times are taken from the
## clock. What each part costs the graphics chip is read for half a second at every stop, and those frames are left out
## of the frame rates, since reading them costs a little time.

signal progressed(share: float)

## Change it whenever the lap or the settings change: results compare only within one version.
const VERSION := 4
## The 3D picture's height in pixels, whatever the screen has, so phones can be compared.
const RENDER_LINES := 540
const SETTLE_TIME := 3.0
const TIME_LIMIT := 300.0
const WARM_UP_TIME := 0.7
## At the tower: the shot flies, the tower breaks and the dust rises.
const WARM_UP_SHOT_TIME := 2.5
const WARM_UP_FRAMES := 8
## Longest wait at one stop for the shaders it still compiles, in seconds.
const WARM_UP_LIMIT := 30.0
## The sea builds its last shader once its settings have kept still for 3 seconds, so nothing may compile for longer.
const QUIET_TIME := 4.0
## A frame longer than this many milliseconds is a hitch, and the results name it.
const HITCH_MS := 50.0
const PIPELINES: Array[Performance.Monitor] = [
	Performance.PIPELINE_COMPILATIONS_CANVAS, Performance.PIPELINE_COMPILATIONS_MESH,
	Performance.PIPELINE_COMPILATIONS_SURFACE, Performance.PIPELINE_COMPILATIONS_DRAW,
	Performance.PIPELINE_COMPILATIONS_SPECIALIZATION,
]
const SAMPLE_FRAMES := 30
## Timings arrive a few frames late, so the first ones after switching on or off belong to other frames.
const SAMPLE_LAG := 5
const SETTINGS := {
	"rendering/scaling_3d/dynamic_resolution": false,
	"rendering/scaling_3d/dynamic_resolution.mobile": false,
}

var result: BenchmarkResult
var cancelled := false

var _helm: Control
var _saved := {}
var _last := 0
var _sample_left := 0
var _sampled := {}
var _pipelines := 0
## Which stops were awake in the last frame.
var _awake := {}
var _work_start := 0
var _work_ms := 0.0


func _ready() -> void:
	get_tree().physics_frame.connect(_on_work_started)
	get_tree().process_frame.connect(_on_work_started)
	RenderingServer.frame_pre_draw.connect(_on_work_done)


func cancel() -> void:
	cancelled = true


static func _compiling() -> bool:
	return RenderingServer.get_rendering_not_ready_reasons() & RenderingServer.RENDERING_NOT_READY_PIPELINE_COMPILATION != 0


## Puts the ship at every stop until nothing is left to compile there, so the shaders are ready and the files read
## before it sets off. The breakable stops are worn afterwards: start the world over.
func warm_up(world: Node3D, temporal := false) -> void:
	cancelled = false
	_take_over(world)
	var ship: Ship = world.ship
	world.autopilot.process_mode = Node.PROCESS_MODE_DISABLED
	ship.freeze = true
	var stops := get_tree().get_nodes_in_group("stops")
	for i in stops.size():
		var stop: Stop = stops[i]
		place_at(world, stop)
		var start := Time.get_ticks_msec()
		var shoots: bool = stop == world.tower_stop
		var until := start + int((WARM_UP_SHOT_TIME if shoots else WARM_UP_TIME) * 1000.0)
		var soaked := false
		var temporal_left := temporal
		var frames := 0
		while Time.get_ticks_msec() < until or frames < WARM_UP_FRAMES or not stop.awake:
			await get_tree().process_frame
			frames += 1
			if stop.awake and not soaked:
				# Cloth that falls into the sea looks wet, which is another shader.
				soaked = true
				for cloth: PhysXCloth3D in stop.content.find_children("*", "PhysXCloth3D", true, false):
					cloth.wetness = 1.0
			if frames == WARM_UP_FRAMES / 2 and shoots:
				ship.fire_at(stop.global_position + Vector3(0, 2, 0))
			if _compiling() and Time.get_ticks_msec() < start + int(WARM_UP_LIMIT * 1000.0):
				until = Time.get_ticks_msec() + 200
			elif temporal_left and Time.get_ticks_msec() >= until and frames >= WARM_UP_FRAMES and stop.awake:
				# The temporal upscalers draw motion too, which takes shaders of its own.
				temporal_left = false
				UpscalerCheck.choose(get_viewport(), "GSR 2")
				until = Time.get_ticks_msec() + 400
			if cancelled:
				break
		if temporal:
			UpscalerCheck.choose(get_viewport(), "GSR 1")
		progressed.emit((i + 1.0) / stops.size())
		if cancelled:
			break
	world.autopilot.process_mode = Node.PROCESS_MODE_INHERIT


## The ship on its route beside a stop, facing along the route.
func place_at(world: Node3D, stop: Stop) -> void:
	var ship: Ship = world.ship
	var route: Path3D = world.autopilot.route
	var offset := route.curve.get_closest_offset(route.to_local(stop.global_position))
	var at := route.to_global(route.curve.sample_baked(offset, true))
	var ahead := route.to_global(route.curve.sample_baked(fposmod(offset + 1.0, route.curve.get_baked_length()), true))
	at.y = ship.global_position.y
	ahead.y = at.y
	ship.look_at_from_position(at, ahead, Vector3.UP, true)
	ship.reset_physics_interpolation()


## Whether the sea is still drawn with a shader it will replace: a second one, made for its settings, follows some
## seconds after the first. Without PhysXWaterSurface3D.is_shader_ready() (an older engine) it can't tell.
static func _sea_changes(world: Node3D) -> bool:
	for sea in world.find_children("*", "PhysXWaterSurface3D", true, false):
		if sea.has_method("is_shader_ready") and not sea.call("is_shader_ready"):
			return true
	return false


## The first seconds at the berth: the swell starts and the ship finds its trim. With until_quiet it stays there until
## nothing is left to compile.
func settle(world: Node3D, until_quiet := false) -> void:
	_take_over(world)
	world.autopilot.process_mode = Node.PROCESS_MODE_DISABLED
	world.ship.throttle = 0.0
	await get_tree().create_timer(SETTLE_TIME, true, true).timeout
	var start := Time.get_ticks_msec()
	var quiet_from := start
	while until_quiet and Time.get_ticks_msec() - quiet_from < QUIET_TIME * 1000.0:
		await get_tree().process_frame
		if _compiling() or _sea_changes(world):
			quiet_from = Time.get_ticks_msec()
		if Time.get_ticks_msec() - start > WARM_UP_LIMIT * 1000.0:
			break
	world.autopilot.process_mode = Node.PROCESS_MODE_INHERIT


## Sails and measures the lap.
func run(world: Node3D) -> void:
	result = BenchmarkResult.new()
	result.lines = RENDER_LINES
	result.version = VERSION
	result.start()
	result.heat_start = OS.get_thermal_state()
	_sampled.clear()
	_sample_left = 0
	_pipelines = _count_pipelines()
	_awake.clear()
	for stop: Stop in get_tree().get_nodes_in_group("stops"):
		_awake[stop] = stop.awake
	var ship: Ship = world.ship
	var route: Path3D = world.autopilot.route
	var length := route.curve.get_baked_length()
	var was := route.curve.get_closest_offset(route.to_local(ship.global_position))
	var sailed := 0.0
	var start := Time.get_ticks_usec()
	await get_tree().process_frame
	_last = Time.get_ticks_usec()
	while sailed < length and not cancelled:
		await get_tree().process_frame
		var now := Time.get_ticks_usec()
		var stop := Stop.nearest(get_tree())
		var ms := (now - _last) / 1000.0
		var events := _events()
		if ms > HITCH_MS:
			result.add_hitch((now - start) / 1e6, ms, _cpu_ms(), stop.title, events)
		_measure(stop, ms)
		_last = now
		var here := route.curve.get_closest_offset(route.to_local(ship.global_position))
		sailed += wrapf(here - was, -length * 0.5, length * 0.5)
		was = here
		progressed.emit(clampf(sailed / length, 0.0, 1.0))
		if now - start > TIME_LIMIT * 1e6:
			break
	if _can_time_parts():
		RenderingServer.call("set_frame_profiling_enabled", false)
	result.share_sailed = clampf(sailed / length, 0.0, 1.0)
	result.seconds = (Time.get_ticks_usec() - start) / 1e6
	result.heat_end = OS.get_thermal_state()
	if not cancelled:
		result.finish()
		result.save()


func _measure(stop: Stop, ms: float) -> void:
	if _sample_left > 0:
		_sample_left -= 1
		if _sample_left == SAMPLE_LAG:
			RenderingServer.call("set_frame_profiling_enabled", false)
		elif _sample_left > SAMPLE_LAG and _sample_left <= SAMPLE_FRAMES:
			result.add_parts(stop.title, _read_parts())
		return
	var gpu := RenderingServer.viewport_get_measured_render_time_gpu(get_viewport().get_viewport_rid())
	result.add_frame(stop.title, ms, gpu, _cpu_ms(), Performance.get_monitor(Performance.TIME_PHYSICS_PROCESS) * 1000.0)
	if _can_time_parts() and not _sampled.has(stop) and absf(stop.route_distance()) < 3.0:
		_sampled[stop] = true
		_sample_left = SAMPLE_FRAMES + SAMPLE_LAG
		RenderingServer.call("set_frame_profiling_enabled", true)


## What happened in the last frame that could have held it.
func _events() -> PackedStringArray:
	var events := PackedStringArray()
	var pipelines := _count_pipelines()
	if pipelines > _pipelines:
		events.append("%d shaders compiled" % (pipelines - _pipelines))
	_pipelines = pipelines
	for stop: Stop in _awake:
		if stop.awake != _awake[stop]:
			events.append("%s %s" % [stop.title, "wakes" if stop.awake else "sleeps"])
			_awake[stop] = stop.awake
	if _sample_left > 0:
		events.append("parts being timed")
	return events


static func _count_pipelines() -> int:
	var count := 0
	for monitor in PIPELINES:
		count += int(Performance.get_monitor(monitor))
	return count


## The processor's part of the last frame: physics steps and scripts from _on_work_started() to _on_work_done(), then the
## drawing, which the engine times itself. Waiting for the graphics chip or the screen isn't in it.
func _cpu_ms() -> float:
	return _work_ms + RenderingServer.get_frame_setup_time_cpu() \
			+ RenderingServer.viewport_get_measured_render_time_cpu(get_viewport().get_viewport_rid())


func _on_work_started() -> void:
	if _work_start == 0:
		_work_start = Time.get_ticks_usec()


func _on_work_done() -> void:
	_work_ms = (Time.get_ticks_usec() - _work_start) / 1000.0 if _work_start else 0.0
	_work_start = 0


## Milliseconds on the graphics chip by the engine's own name for each step of a frame.
func _read_parts() -> Dictionary[String, float]:
	var device := RenderingServer.get_rendering_device()
	var parts: Dictionary[String, float] = {}
	for i in device.get_captured_timestamps_count() - 1:
		var ms := (device.get_captured_timestamp_gpu_time(i + 1) - device.get_captured_timestamp_gpu_time(i)) / 1e6
		var part := device.get_captured_timestamp_name(i)
		if ms > 0.0 and ms < 1000.0:
			parts[part] = parts.get(part, 0.0) + ms
	return parts


func _can_time_parts() -> bool:
	return RenderingServer.has_method("set_frame_profiling_enabled")


func _take_over(world: Node3D) -> void:
	_helm = world.get_node("UI/Helm")
	_helm.set_process_unhandled_input(false)
	var pace: Control = _helm.get_node("FramePace")
	if not _saved.is_empty():
		return
	_saved.pace_shown = pace.visible
	pace.process_mode = Node.PROCESS_MODE_DISABLED
	pace.hide()
	for setting: String in SETTINGS:
		_saved[setting] = ProjectSettings.get_setting(setting)
		ProjectSettings.set_setting(setting, SETTINGS[setting])
	_saved.max_fps = Engine.max_fps
	Engine.max_fps = 0
	var viewport := get_viewport()
	_saved.scale = viewport.scaling_3d_scale
	viewport.scaling_3d_scale = minf(1.0, RENDER_LINES / float(DisplayServer.window_get_size().y))
	RenderingServer.viewport_set_measure_render_time(viewport.get_viewport_rid(), true)


## The settings, the helm and the frame pacing as they were.
func give_back() -> void:
	if _saved.is_empty():
		return
	for setting: String in SETTINGS:
		ProjectSettings.set_setting(setting, _saved[setting])
	Engine.max_fps = _saved.max_fps
	get_viewport().scaling_3d_scale = _saved.scale
	_helm.set_process_unhandled_input(true)
	var pace: Control = _helm.get_node("FramePace")
	pace.process_mode = Node.PROCESS_MODE_INHERIT
	pace.visible = _saved.pace_shown
	_saved.clear()
