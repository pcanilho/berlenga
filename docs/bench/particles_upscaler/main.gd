extends Node3D
# Particles while a temporal upscaler starts and stops. It needs motion vectors, for which the particles' instance buffer
# is made again, twice as long: their instances must take the new one. A steady cloud of particles is counted in the
# picture before, with and after the upscaler, and the engine must report no error.
# Exits 1 on a failure; "PARTUPSCALE_RESULT PASS" on success.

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


func _ready() -> void:
	get_window().size = Vector2i(SIZE, SIZE)
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color.BLACK
	var cam := Camera3D.new()
	cam.environment = env
	cam.position = Vector3(0, 0, 4)
	add_child(cam)
	var material := StandardMaterial3D.new()
	material.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	material.albedo_color = Color(1, 0.8, 0)
	var mesh := QuadMesh.new()
	mesh.size = Vector2(0.15, 0.15)
	mesh.material = material
	var process := ParticleProcessMaterial.new()
	process.emission_shape = ParticleProcessMaterial.EMISSION_SHAPE_BOX
	process.emission_box_extents = Vector3(1.2, 1.2, 0.1)
	process.gravity = Vector3.ZERO
	var particles := GPUParticles3D.new()
	particles.amount = 64
	particles.lifetime = 600.0
	particles.explosiveness = 1.0
	particles.use_fixed_seed = true
	particles.seed = 7
	particles.process_material = process
	particles.draw_pass_1 = mesh
	add_child(particles)
	_run()


func _run() -> void:
	await _frames(30)
	OS.add_logger(errors)
	var before := await _covered()
	get_viewport().scaling_3d_mode = Viewport.SCALING_3D_MODE_GSR2
	get_viewport().scaling_3d_scale = 0.67
	await _frames(20)
	var during := await _covered()
	get_viewport().scaling_3d_mode = Viewport.SCALING_3D_MODE_BILINEAR
	get_viewport().scaling_3d_scale = 1.0
	await _frames(20)
	var after := await _covered()
	OS.remove_logger(errors)
	_check(before > 0.03, "particles are drawn: %.1f%% of the picture" % (before * 100.0))
	_check(absf(during - before) < before * 0.15, "the same with the upscaler: %.1f%%" % (during * 100.0))
	_check(absf(after - before) < before * 0.02, "the same after it: %.1f%%" % (after * 100.0))
	_check(errors.count == 0, "no error: %d %s" % [errors.count, errors.first])
	print("PARTUPSCALE_RESULT ", "FAIL" if failed else "PASS")
	get_tree().quit(1 if failed else 0)


func _frames(count: int) -> void:
	for i in count:
		await RenderingServer.frame_post_draw


# The part of the picture that particles cover.
func _covered() -> float:
	await RenderingServer.frame_post_draw
	var image := get_viewport().get_texture().get_image()
	var sum := 0.0
	for y in image.get_height():
		for x in image.get_width():
			sum += image.get_pixel(x, y).r
	return sum / (image.get_width() * image.get_height())


func _check(ok: bool, what: String) -> void:
	print("PARTUPSCALE ", "ok   " if ok else "FAIL ", what)
	failed = failed or not ok
