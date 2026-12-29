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
# phone that warms up slows them alike. About 20 seconds for two modes in two scenes at 60 fps, and the shaders' first compiling.
#
# Then a still view of each mode, at a fixed size, against the same view at twice the size: how close it is soon after it
# starts and once it has settled. A temporal upscaler that gets the right jitter ends well above bilinear scaling. Then a
# panning view with things that move in it, each picture against the same frame at twice the size: a trail or a wrong motion
# vector ends below bilinear scaling.
extends Node

## Of main.gd's --mode. "off" is the full size.
var modes := PackedStringArray(["off", "metalfx"])
var scale := 0.6
## Of the picture; zero takes the screen's.
var size := Vector2i()
## Also times each mode with main.gd's --heavy: on a fast phone the plain scene is so cheap that no upscaler can pay for itself.
var heavy := true
## A folder, such as "user://": the compared pictures are saved there as upscaling_<mode>_still.png and _pan.png.
var save_to := ""
## Other arguments of main.gd, such as {"move": "walk"}.
var arguments := {}

## Mode, with ", heavy" after it in the heavy scene, to {gpu: ms a frame, fps, frames, upscaled: frames, parts: {pass: ms}}. A time the phone doesn't report is 0.
var measured := {}
## Mode to {early, late, moving}: PSNR in dB against the view at twice the size.
var pictures := {}

const PICTURE_SIZE := Vector2i(960, 540)
const EARLY_FRAME := 3
const LATE_FRAMES := 60
const WRONG_BELOW_BILINEAR := 6.0 # dB. No upscaler that works is that far off; a black picture has about 4.6 dB.
const MOVING_FRAMES := 8 # Compared one by one, after LATE_FRAMES of the pan.

const SETTLE_FRAMES := 30 # With no shader compiling, before the first time is read.
const FRAME_LIMIT := 1200
const WHOLE_FRAMES := 90 # For the whole frame, without the passes' own times, which cost a little to read.
const PART_FRAMES := 30
const LAG := 6 # Times arrive some frames late.
## MetalFX temporal starts with a slower version and compiles the fast one beside it (requiresSynchronousInitialization).
const MAKING_SECONDS := 10.0
## A held frame rate leaves the graphics chip idle, iOS then lowers its clock, and the same work takes more ms.
const HELD_RATE := "display/window/frame_pacing/ios/steady_frame_rate"
const PARTS: PackedStringArray = ["Motion Vectors", "Camera Motion", "MetalFX Temporal", "GSR 2 Convert", "GSR 2 Upscale", "GSR 1 Upscale"]


func run() -> void:
	measured.clear()
	if size.x <= 0 or size.y <= 0:
		size = DisplayServer.screen_get_size()
	var order := modes.duplicate()
	order.reverse()
	var held: Variant = ProjectSettings.get_setting(HELD_RATE)
	if held != null:
		ProjectSettings.set_setting(HELD_RATE, false)
	for more: Dictionary in [{}, {"heavy": "true"}] if heavy else [{}]:
		for mode in modes + order:
			await _run_mode(mode, more)
	if held != null:
		ProjectSettings.set_setting(HELD_RATE, held)
	for mode: String in measured:
		var m: Dictionary = measured[mode]
		m.gpu /= maxi(m.timed, 1)
		m.fps = m.frames * 1e6 / maxf(m.usec, 1.0)
		for part: String in m.parts:
			m.parts[part] /= maxi(m.part_frames, 1)
	await _compare_pictures()


func to_text() -> String:
	var text := "\nTemporal upscaling, %d x %d, 3D at %d%% of each side\n" % [size.x, size.y, roundi(scale * 100.0)]
	text += "%-18s%8s%8s%10s\n" % ["", "GPU ms", "fps", "upscaled"]
	for mode: String in measured:
		var m: Dictionary = measured[mode]
		text += "%-18s%8s%8.1f%10s\n" % [mode, _ms(m.gpu), m.fps, "%d%%" % roundi(100.0 * m.upscaled / maxi(m.frames, 1))]
		for part: String in m.parts:
			text += "  %-16s%8s\n" % [part, _ms(m.parts[part])]
		if mode.begins_with("metalfx") and m.parts.has("GSR 2 Upscale"):
			text += "  GSR 2 took MetalFX's place; the engine's log says why.\n"
		elif mode.begins_with("metalfx") and not m.parts.has("MetalFX Temporal"):
			text += "  No MetalFX among the %d passes read.\n" % m.passes
	text += "\nPicture, dB against twice the size\n%-18s%8s%8s%8s\n" % ["", "early", "settled", "panning"]
	for mode: String in pictures:
		text += "%-18s%8.1f%8.1f%8.1f\n" % [mode, pictures[mode].early, pictures[mode].late, pictures[mode].moving]
		if minf(pictures[mode].late - pictures.bilinear.late, pictures[mode].moving - pictures.bilinear.moving) < -WRONG_BELOW_BILINEAR:
			text += "  WRONG PICTURE\n"
	return text


func _ms(ms: float) -> String:
	return "%.2f" % ms if ms > 0.0 else "-"


func _add_view(mode: String, view_size: Vector2i, more: Dictionary) -> SubViewport:
	var viewport := SubViewport.new()
	viewport.own_world_3d = true
	viewport.size = view_size
	viewport.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	add_child(viewport)
	var world: Node3D = load((get_script() as Script).resource_path.get_base_dir().path_join("main.gd")).new()
	world.embedded = true
	world.arguments = more.merged({"mode": mode, "scale": str(scale)}, true)
	viewport.add_child(world)
	return viewport


func _settle() -> void:
	var still := 0
	var frames := 0
	while still < SETTLE_FRAMES and frames < FRAME_LIMIT:
		await RenderingServer.frame_post_draw
		var compiling := RenderingServer.get_rendering_not_ready_reasons() & RenderingServer.RENDERING_NOT_READY_PIPELINE_COMPILATION
		still = 0 if compiling else still + 1
		frames += 1


func _compare_pictures() -> void:
	pictures.clear()
	var reference: Image
	var moving_reference: Array[Image] = []
	for mode: String in PackedStringArray(["reference", "bilinear"]) + modes:
		var still_view := {"move": "still", "no-movers": "true"}
		var viewport := _add_view(mode, PICTURE_SIZE, still_view) # Compiles the shaders.
		await _settle()
		viewport.queue_free()
		viewport = _add_view(mode, PICTURE_SIZE, still_view)
		for i in EARLY_FRAME:
			await RenderingServer.frame_post_draw
		var early := viewport.get_texture().get_image()
		for i in LATE_FRAMES:
			await RenderingServer.frame_post_draw
		var late := viewport.get_texture().get_image()
		viewport.queue_free()
		var moving := await _panning_pictures(mode)
		if save_to:
			late.save_png(save_to.path_join("upscaling_%s_still.png" % mode))
			moving[-1].save_png(save_to.path_join("upscaling_%s_pan.png" % mode))
		if mode == "reference":
			reference = late
			moving_reference = moving
			continue
		var moving_psnr := 0.0
		for i in MOVING_FRAMES:
			moving_psnr += _psnr(moving[i], moving_reference[i]) / MOVING_FRAMES
		pictures[mode] = {early = _psnr(early, reference), late = _psnr(late, reference), moving = moving_psnr}


## main.gd poses by its frame number, so the same frames of two modes show the same moment.
func _panning_pictures(mode: String) -> Array[Image]:
	var viewport := _add_view(mode, PICTURE_SIZE, {"move": "pan"}) # Compiles what moves.
	await _settle()
	viewport.queue_free()
	viewport = _add_view(mode, PICTURE_SIZE, {"move": "pan"})
	for i in LATE_FRAMES:
		await RenderingServer.frame_post_draw
	var images: Array[Image] = []
	for i in MOVING_FRAMES:
		await RenderingServer.frame_post_draw
		images.append(viewport.get_texture().get_image())
	viewport.queue_free()
	return images


func _psnr(picture: Image, reference: Image) -> float:
	picture.convert(Image.FORMAT_RGB8)
	reference.convert(Image.FORMAT_RGB8)
	return picture.compute_image_metrics(reference, false).peak_snr


func _run_mode(mode: String, more: Dictionary) -> void:
	var viewport := _add_view(mode, size, arguments.merged(more, true))
	if more.has("heavy"):
		mode += ", heavy"
	var rid := viewport.get_viewport_rid()
	RenderingServer.viewport_set_measure_render_time(rid, true)
	await _settle()
	if mode.begins_with("metalfx") and RenderingServer.get_rendering_device().has_feature(RenderingDevice.SUPPORTS_METALFX_TEMPORAL):
		await get_tree().create_timer(MAKING_SECONDS).timeout

	if not measured.has(mode):
		measured[mode] = {gpu = 0.0, timed = 0, fps = 0.0, usec = 0.0, frames = 0, upscaled = 0, parts = {}, part_frames = 0, passes = 0}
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
	m.passes = maxi(m.passes, device.get_captured_timestamps_count())
	for i in device.get_captured_timestamps_count() - 1:
		var part := device.get_captured_timestamp_name(i)
		if part in PARTS:
			var ms := (device.get_captured_timestamp_gpu_time(i + 1) - device.get_captured_timestamp_gpu_time(i)) / 1e6
			m.parts[part] = m.parts.get(part, 0.0) + ms
