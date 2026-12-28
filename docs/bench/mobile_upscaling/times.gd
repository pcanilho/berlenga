# Berlenga. Mozilla Public License 2.0 (see COPYRIGHT.txt).
# The times of main.gd's modes, measured inside another app. The world is drawn in a view of its own that nobody sees; hide the
# app's own 3D view meanwhile, as both share the graphics chip. Copy main.gd and this file into one folder of the app, then:
#
#   var check = load("res://mobile_upscaling/times.gd").new()
#   add_child(check)
#   await check.run()
#   var text: String = check.to_text()
#   check.queue_free()
#
# Nothing quits, and no setting of the app stays changed. Each mode runs twice, the second time in reverse order, so that a
# phone that warms up slows them alike. About 10 seconds for two modes at 60 fps, and the shaders' first compiling.
extends Node

## Of main.gd's --mode. "off" is the full size.
var modes := PackedStringArray(["off", "metalfx"])
var scale := 0.6
## Of the picture; zero takes the screen's.
var size := Vector2i()
## Other arguments of main.gd, such as {"move": "walk"}.
var arguments := {}

## Mode to {gpu: ms a frame, fps, frames, upscaled: frames, parts: {pass: ms}}. A time the phone doesn't report is 0.
var measured := {}

const SETTLE_FRAMES := 30 # With no shader compiling, before the first time is read.
const FRAME_LIMIT := 1200
const WHOLE_FRAMES := 90 # For the whole frame, without the passes' own times, which cost a little to read.
const PART_FRAMES := 30
const LAG := 6 # Times arrive some frames late.
const PARTS: PackedStringArray = ["Motion Vectors", "Camera Motion", "MetalFX Temporal", "GSR 2 Convert", "GSR 2 Upscale"]


func run() -> void:
	measured.clear()
	if size.x <= 0 or size.y <= 0:
		size = DisplayServer.screen_get_size()
	var order := modes.duplicate()
	order.reverse()
	for mode in modes + order:
		await _run_mode(mode)
	for mode: String in measured:
		var m: Dictionary = measured[mode]
		m.gpu /= maxi(m.timed, 1)
		m.fps = m.frames * 1e6 / maxf(m.usec, 1.0)
		for part: String in m.parts:
			m.parts[part] /= maxi(m.part_frames, 1)


func to_text() -> String:
	var text := "\nTemporal upscaling, %d x %d, 3D at %d%% of each side\n" % [size.x, size.y, roundi(scale * 100.0)]
	text += "%-18s%8s%8s%10s\n" % ["", "GPU ms", "fps", "upscaled"]
	for mode: String in measured:
		var m: Dictionary = measured[mode]
		text += "%-18s%8s%8.1f%10s\n" % [mode, _ms(m.gpu), m.fps, "%d%%" % roundi(100.0 * m.upscaled / maxi(m.frames, 1))]
		for part: String in m.parts:
			text += "  %-16s%8s\n" % [part, _ms(m.parts[part])]
	if "metalfx" in modes and not _has_part("MetalFX Temporal"):
		text += "No time for MetalFX Temporal: this phone doesn't report times by pass, or another upscaler took its place.\n"
	return text


func _has_part(part: String) -> bool:
	return measured.values().any(func(m: Dictionary) -> bool: return m.parts.has(part))


func _ms(ms: float) -> String:
	return "%.2f" % ms if ms > 0.0 else "-"


func _run_mode(mode: String) -> void:
	var viewport := SubViewport.new()
	viewport.own_world_3d = true
	viewport.size = size
	viewport.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	add_child(viewport)
	var rid := viewport.get_viewport_rid()
	RenderingServer.viewport_set_measure_render_time(rid, true)
	var world: Node3D = load((get_script() as Script).resource_path.get_base_dir().path_join("main.gd")).new()
	world.embedded = true
	world.arguments = arguments.merged({"mode": mode, "scale": str(scale)}, true)
	viewport.add_child(world)

	var still := 0
	var frames := 0
	while still < SETTLE_FRAMES and frames < FRAME_LIMIT:
		await RenderingServer.frame_post_draw
		var compiling := RenderingServer.get_rendering_not_ready_reasons() & RenderingServer.RENDERING_NOT_READY_PIPELINE_COMPILATION
		still = 0 if compiling else still + 1
		frames += 1

	if not measured.has(mode):
		measured[mode] = {gpu = 0.0, timed = 0, fps = 0.0, usec = 0.0, frames = 0, upscaled = 0, parts = {}, part_frames = 0}
	var m: Dictionary = measured[mode]
	var upscaled := _upscaled()
	var start := Time.get_ticks_usec()
	for i in WHOLE_FRAMES:
		await RenderingServer.frame_post_draw
		var ms := RenderingServer.viewport_get_measured_render_time_gpu(rid)
		if ms > 0.0:
			m.gpu += ms
			m.timed += 1
	m.usec += Time.get_ticks_usec() - start
	m.frames += WHOLE_FRAMES
	m.upscaled += _upscaled() - upscaled

	RenderingServer.set_frame_profiling_enabled(true)
	for i in PART_FRAMES + LAG:
		await RenderingServer.frame_post_draw
		if i >= LAG:
			_read_parts(m)
	RenderingServer.set_frame_profiling_enabled(false)
	viewport.queue_free()
	for i in LAG: # The next mode's profile starts clean.
		await RenderingServer.frame_post_draw


func _upscaled() -> int:
	return RenderingServer.get_perf_feature_counters().get("temporal_upscales", 0)


func _read_parts(m: Dictionary) -> void:
	var device := RenderingServer.get_rendering_device()
	m.part_frames += 1
	for i in device.get_captured_timestamps_count() - 1:
		var part := device.get_captured_timestamp_name(i)
		if part in PARTS:
			var ms := (device.get_captured_timestamp_gpu_time(i + 1) - device.get_captured_timestamp_gpu_time(i)) / 1e6
			m.parts[part] = m.parts.get(part, 0.0) + ms
