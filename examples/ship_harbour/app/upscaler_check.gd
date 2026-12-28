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
## Timings arrive a few frames late.
const LAG := 6

## Upscaler to {seconds, frames, gpu: ms summed, parts: {pass: ms summed}, part_frames}.
var measured := {}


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
	for upscaler: String in there + back:
		choose(viewport, upscaler)
		await settle(get_tree())
		await get_tree().create_timer(START_SECONDS).timeout
		if benchmark.cancelled:
			break
		await _measure(upscaler)
	choose(viewport, "GSR 1")


func _measure(upscaler: String) -> void:
	if not measured.has(upscaler):
		measured[upscaler] = {seconds = 0.0, frames = 0, gpu = 0.0, parts = {}, part_frames = 0}
	var sums: Dictionary = measured[upscaler]
	var screen := get_viewport().get_viewport_rid()
	var start := Time.get_ticks_usec()
	while Time.get_ticks_usec() - start < SECONDS * 1e6:
		await get_tree().process_frame
		sums.frames += 1
		sums.gpu += RenderingServer.viewport_get_measured_render_time_gpu(screen)
	sums.seconds += (Time.get_ticks_usec() - start) / 1e6
	# Reading each pass costs a little itself, so it has frames of its own.
	if not RenderingServer.has_method("set_frame_profiling_enabled"):
		return
	RenderingServer.call("set_frame_profiling_enabled", true)
	for i in LAG + PART_FRAMES:
		await get_tree().process_frame
		if i >= LAG:
			_read_parts(sums)
	RenderingServer.call("set_frame_profiling_enabled", false)
	for i in LAG:
		await get_tree().process_frame


func _read_parts(sums: Dictionary) -> void:
	var device := RenderingServer.get_rendering_device()
	sums.part_frames += 1
	for i in device.get_captured_timestamps_count() - 1:
		var part := device.get_captured_timestamp_name(i)
		for known in PASSES:
			if part.begins_with(known):
				var ms := (device.get_captured_timestamp_gpu_time(i + 1) - device.get_captured_timestamp_gpu_time(i)) / 1e6
				sums.parts[part] = sums.parts.get(part, 0.0) + ms


func to_text() -> String:
	var text := "\nUpscalers, the harbour from the berth\n%-24s%8s%8s\n" % ["", "fps", "GPU ms"]
	for upscaler: String in measured:
		var sums: Dictionary = measured[upscaler]
		text += "%-24s%8.1f%8.2f\n" % [upscaler, sums.frames / sums.seconds, sums.gpu / sums.frames]
		for part: String in sums.parts:
			text += "  %-22s%8s%8.2f\n" % [part, "", sums.parts[part] / sums.part_frames]
		if not _supported(upscaler):
			text += "  Not on this device: the engine drew with another.\n"
	return text


func _supported(upscaler: String) -> bool:
	var device := RenderingServer.get_rendering_device()
	match upscaler:
		"MetalFX temporal":
			return device.has_feature(RenderingDevice.SUPPORTS_METALFX_TEMPORAL)
		"MetalFX spatial":
			return device.has_feature(RenderingDevice.SUPPORTS_METALFX_SPATIAL)
	return true
