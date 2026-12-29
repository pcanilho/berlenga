class_name UpscalerCheck
extends Node
## For test builds: the harbour from the berth with one upscaler after the other, from the benchmark's picture size, there
## and back again so that a phone that warms up slows them alike. The engine takes another upscaler where the phone lacks
## one, so the text says when one is missing.

const UPSCALERS: Dictionary[String, Viewport.Scaling3DMode] = {
	"GSR 1": Viewport.SCALING_3D_MODE_GSR,
	"GSR 2": Viewport.SCALING_3D_MODE_GSR2,
	"MetalFX temporal": Viewport.SCALING_3D_MODE_METALFX_TEMPORAL,
	"MetalFX spatial": Viewport.SCALING_3D_MODE_METALFX_SPATIAL,
}
## They smooth edges themselves. FXAA after them only costs time and sharpness.
const TEMPORAL: PackedStringArray = ["GSR 2", "MetalFX temporal"]
## Passes of an upscaler, by what the engine's name for them begins with.
const PASSES: PackedStringArray = ["MetalFX", "GSR", "Motion Vectors", "Camera Motion", "FXAA", "Tonemap"]
const QUIET_FRAMES := 30
const FRAME_LIMIT := 1800
const SECONDS := 3.0
## An upscaler is made on its first frame, and the phone's clock needs a moment.
const START_SECONDS := 1.0
const PART_FRAMES := 30
## MetalFX temporal starts with a slower version and compiles the fast one beside it (requiresSynchronousInitialization).
## Its pass is timed once a second for this long before it is measured: the times show when the fast one took over.
const MAKING_SECONDS := 10
const MAKING_FRAMES := 5
## A held frame rate leaves the graphics chip idle, iOS then lowers its clock, and the same work takes more ms.
const HELD_RATE := "display/window/frame_pacing/ios/steady_frame_rate"
## Timings arrive a few frames late.
const LAG := 6

## A step of the frame outside the upscaler is listed where its time is this far from the first upscaler's.
const DIFFERS_MS := 0.2

## Upscaler to {seconds, frames, gpu: ms summed, parts: {pass: ms summed}, rest: {step: ms summed}, part_frames,
## overlap: ms summed, overlap_frames}. The overlap is how long before the last frame's end a frame began on the graphics
## chip: that time is in both frames' GPU ms.
var measured := {}
## Upscaler to the ms of its pass in each second after it was chosen, one list for each time it was.
var making := {}
var _last_frame := -1
var _last_end := 0


static func choose(viewport: Viewport, upscaler: String) -> void:
	viewport.scaling_3d_mode = UPSCALERS[upscaler]
	viewport.screen_space_aa = Viewport.SCREEN_SPACE_AA_DISABLED if upscaler in TEMPORAL else Viewport.SCREEN_SPACE_AA_FXAA


## Draws until nothing has been compiled for a while.
static func settle(tree: SceneTree) -> void:
	var quiet := 0
	for i in FRAME_LIMIT:
		await tree.process_frame
		var busy := RenderingServer.get_rendering_not_ready_reasons() & RenderingServer.RENDERING_NOT_READY_PIPELINE_COMPILATION
		quiet = 0 if busy else quiet + 1
		if quiet >= QUIET_FRAMES:
			return


## Stops between two upscalers once `benchmark` is cancelled, by the button or because the app left the screen.
func run(benchmark: Benchmark) -> void:
	var viewport := get_viewport()
	var there := UPSCALERS.keys()
	var back := there.duplicate()
	back.reverse()
	var held: Variant = ProjectSettings.get_setting(HELD_RATE)
	if held != null:
		ProjectSettings.set_setting(HELD_RATE, false)
	for upscaler: String in there + back:
		choose(viewport, upscaler)
		await settle(get_tree())
		await get_tree().create_timer(START_SECONDS).timeout
		if benchmark.cancelled:
			break
		if upscaler == "MetalFX temporal" and _supported(upscaler):
			await _watch(upscaler, benchmark)
			if benchmark.cancelled:
				break
		await _measure(upscaler)
	choose(viewport, "GSR 1")
	if held != null:
		ProjectSettings.set_setting(HELD_RATE, held)


func _watch(upscaler: String, benchmark: Benchmark) -> void:
	if not RenderingServer.has_method("set_frame_profiling_enabled"):
		return
	var seconds := PackedFloat32Array()
	for second in MAKING_SECONDS:
		if benchmark.cancelled:
			return
		var sums := {parts = {}, rest = {}, part_frames = 0, overlap = 0.0, overlap_frames = 0}
		await _time_parts(sums, MAKING_FRAMES)
		var ms := 0.0
		for part: String in sums.parts:
			if part.begins_with(upscaler.get_slice(" ", 0)):
				ms += sums.parts[part] / sums.part_frames
		seconds.append(ms)
		await get_tree().create_timer(1.0).timeout
	making.get_or_add(upscaler, []).append(seconds)


func _measure(upscaler: String) -> void:
	if not measured.has(upscaler):
		measured[upscaler] = {seconds = 0.0, frames = 0, gpu = 0.0, parts = {}, rest = {}, part_frames = 0, overlap = 0.0, overlap_frames = 0}
	var sums: Dictionary = measured[upscaler]
	var screen := get_viewport().get_viewport_rid()
	var start := Time.get_ticks_usec()
	while Time.get_ticks_usec() - start < SECONDS * 1e6:
		await get_tree().process_frame
		sums.frames += 1
		sums.gpu += RenderingServer.viewport_get_measured_render_time_gpu(screen)
	sums.seconds += (Time.get_ticks_usec() - start) / 1e6
	# Reading each pass costs a little itself, so it has frames of its own.
	if RenderingServer.has_method("set_frame_profiling_enabled"):
		await _time_parts(sums, PART_FRAMES)


func _time_parts(sums: Dictionary, frames: int) -> void:
	RenderingServer.call("set_frame_profiling_enabled", true)
	_last_frame = -1
	for i in LAG + frames:
		await get_tree().process_frame
		if i >= LAG:
			_read_parts(sums)
	RenderingServer.call("set_frame_profiling_enabled", false)
	for i in LAG:
		await get_tree().process_frame


func _read_parts(sums: Dictionary) -> void:
	var device := RenderingServer.get_rendering_device()
	var frame := device.get_captured_timestamps_frame()
	var count := device.get_captured_timestamps_count()
	if frame == _last_frame or count < 2:
		return
	sums.part_frames += 1
	for i in count - 1:
		var part := device.get_captured_timestamp_name(i)
		var ms := (device.get_captured_timestamp_gpu_time(i + 1) - device.get_captured_timestamp_gpu_time(i)) / 1e6
		var into: Dictionary = sums.parts if _is_upscaler_pass(part) else sums.rest
		into[part] = into.get(part, 0.0) + ms
	if _last_frame >= 0 and frame == _last_frame + 1:
		sums.overlap += maxf((_last_end - device.get_captured_timestamp_gpu_time(0)) / 1e6, 0.0)
		sums.overlap_frames += 1
	_last_frame = frame
	_last_end = device.get_captured_timestamp_gpu_time(count - 1)


func _is_upscaler_pass(part: String) -> bool:
	for known in PASSES:
		if part.begins_with(known):
			return true
	return false


func to_text() -> String:
	var text := "\nUpscalers, the harbour from the berth, frames shown as soon as they are done\n%-24s%8s%8s\n" % ["", "fps", "GPU ms"]
	for upscaler: String in measured:
		var sums: Dictionary = measured[upscaler]
		text += "%-24s%8.1f%8.2f\n" % [upscaler, sums.frames / sums.seconds, sums.gpu / sums.frames]
		for part: String in sums.parts:
			text += "  %-22s%8s%8.2f\n" % [part, "", sums.parts[part] / sums.part_frames]
		if sums.part_frames:
			var rest := 0.0
			for part: String in sums.rest:
				rest += sums.rest[part] / sums.part_frames
			text += "  %-22s%8s%8.2f\n" % ["Rest of the frame", "", rest]
			text += _differences(sums)
		if sums.overlap_frames:
			text += "  %-22s%8s%8.2f\n" % ["Beside the last frame", "", sums.overlap / sums.overlap_frames]
		for seconds: PackedFloat32Array in making.get(upscaler, []):
			text += "  Its pass, second by second:"
			for ms in seconds:
				text += " %.2f" % ms
			text += "\n"
		if not _supported(upscaler):
			text += "  Not on this device: the engine drew with another.\n"
	return text


## The steps outside the upscaler that take longer or shorter than with the first one.
func _differences(sums: Dictionary) -> String:
	var first: Dictionary = measured.values()[0]
	if first == sums or not first.part_frames:
		return ""
	var text := ""
	var steps: Dictionary = first.rest.merged(sums.rest)
	for part: String in steps:
		var ms: float = sums.rest.get(part, 0.0) / sums.part_frames - first.rest.get(part, 0.0) / first.part_frames
		if absf(ms) >= DIFFERS_MS:
			text += "    %-20s%8s%+8.2f\n" % [part.left(20), "", ms]
	return text


func _supported(upscaler: String) -> bool:
	var device := RenderingServer.get_rendering_device()
	match upscaler:
		"MetalFX temporal":
			return device.has_feature(RenderingDevice.SUPPORTS_METALFX_TEMPORAL)
		"MetalFX spatial":
			return device.has_feature(RenderingDevice.SUPPORTS_METALFX_SPATIAL)
	return true
