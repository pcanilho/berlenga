extends Node3D
# A hidden PhysXParticleFluid3D drawn in screen space: its liquid leaves the picture and none of its passes run, also when
# the node stands still (process mode off), as a level does with a place that is far away. The picture changes its size
# meanwhile, and the liquid comes back when it is shown again, without an error.
# Exits 1 on a failure; "HIDDENFLUID_RESULT PASS" on success.

const SIZE := 192


class Errors extends Logger:
	var count := 0
	var first := ""

	func _log_error(function: String, file: String, line: int, code: String, rationale: String, _editor_notify: bool, error_type: int, _script_backtraces: Array[ScriptBacktrace]) -> void:
		if error_type == ERROR_TYPE_WARNING:
			return
		if count == 0:
			first = "%s:%d %s: %s %s" % [file, line, function, code, rationale]
		count += 1


var errors := Errors.new()
var failed := false
var place := Node3D.new()


func _ready() -> void:
	get_window().size = Vector2i(SIZE, SIZE)
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color.BLACK
	var cam := Camera3D.new()
	cam.environment = env
	cam.position = Vector3(0, 1, 3)
	add_child(cam)
	var body := StaticBody3D.new()
	var shape := CollisionShape3D.new()
	shape.shape = WorldBoundaryShape3D.new()
	body.add_child(shape)
	add_child(body)
	var fluid := PhysXParticleFluid3D.new()
	fluid.render_mode = PhysXParticleFluid3D.RENDER_MODE_SCREEN_SPACE
	fluid.position = Vector3(0, 1, 0)
	var paint := StandardMaterial3D.new()
	paint.albedo_color = Color.WHITE
	paint.emission_enabled = true
	paint.emission = Color.WHITE
	fluid.material_override = paint
	add_child(place)
	place.add_child(fluid)
	_run()


func _run() -> void:
	RenderingServer.set_frame_profiling_enabled(true)
	OS.add_logger(errors)
	var shown := 0.0
	for i in 600:
		await _frames(5)
		shown = _lit()
		if shown > 0.01:
			break
	await _frames(10)
	shown = _lit()
	_check(shown > 0.01 and _drawn(), "the liquid is drawn: %.1f%% of the picture" % (shown * 100.0))
	place.visible = false
	place.process_mode = Node.PROCESS_MODE_DISABLED
	await _frames(12)
	_check(_lit() == 0.0, "hidden, it is not in the picture: %.1f%%" % (_lit() * 100.0))
	_check(not _drawn(), "hidden, none of its passes run")
	get_viewport().scaling_3d_scale = 0.75
	await _frames(12)
	_check(_lit() == 0.0, "nor after a change of the picture's size")
	place.visible = true
	place.process_mode = Node.PROCESS_MODE_INHERIT
	await _frames(40)
	_check(_lit() > 0.01 and _drawn(), "shown again, it is back: %.1f%%" % (_lit() * 100.0))
	OS.remove_logger(errors)
	_check(errors.count == 0, "no error: %d %s" % [errors.count, errors.first])
	print("HIDDENFLUID_RESULT ", "FAIL" if failed else "PASS")
	get_tree().quit(1 if failed else 0)


func _frames(count: int) -> void:
	for i in count:
		await RenderingServer.frame_post_draw


## The part of the picture that isn't black.
func _lit() -> float:
	var image := get_viewport().get_texture().get_image()
	var count := 0
	for y in image.get_height():
		for x in image.get_width():
			count += int(image.get_pixel(x, y).get_luminance() > 0.02)
	return float(count) / (image.get_width() * image.get_height())


## Whether the frame's timings name a pass of the liquid.
func _drawn() -> bool:
	var device := RenderingServer.get_rendering_device()
	for i in device.get_captured_timestamps_count():
		if "fluid" in device.get_captured_timestamp_name(i).to_lower():
			return true
	return false


func _check(ok: bool, what: String) -> void:
	print("HIDDENFLUID ", "ok   " if ok else "FAIL ", what)
	failed = failed or not ok
