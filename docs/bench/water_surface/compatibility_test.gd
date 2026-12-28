# The sea in the Compatibility renderer: every kind of its shader links there, with none of its features and with all of
# them, and declares no more textures than leave room for the renderer's own in the 16 a stage that OpenGL ES 3 promises.
# A program that doesn't link draws nothing, and only the drawing asks for the link: a mesh carries each kind for a few
# frames. --kind=NAME for one of them.
# godot --path docs/bench/water_surface --rendering-method gl_compatibility --script compatibility_test.gd
extends SceneTree

const KINDS: Dictionary[String, String] = {
	"surface": "",
	"lips": "#define BREAKER_LIP\n",
	"from below": "#define UNDERWATER_SURFACE\n",
	"fog": "#define UNDERWATER_FOG\n",
}
const FEATURES: Dictionary[String, String] = {"no features": "", "every feature": "#define WATER_ALL_FEATURES\n"}
# Beside these: the screen, its depth, the sky, the sun's shadow, and the rain's map.
const MOST_TEXTURES := 12


class Errors:
	extends Logger
	var seen: PackedStringArray = []

	func _log_error(_function: String, _file: String, _line: int, code: String, rationale: String, _notify: bool, _type: int, _traces: Array[ScriptBacktrace]) -> void:
		seen.append(rationale if rationale != "" else code)


func _initialize() -> void:
	if RenderingServer.get_current_rendering_method() != "gl_compatibility":
		print("COMPATIBILITY_RESULT FAIL: run with --rendering-method gl_compatibility and a window")
		quit(1)
		return
	var only := ""
	for arg in OS.get_cmdline_user_args():
		if arg.begins_with("--kind="):
			only = arg.trim_prefix("--kind=")
	var water := PhysXWaterSurface3D.new()
	root.add_child(water)
	await process_frame
	var code: String = (water.water_material as ShaderMaterial).shader.code
	water.queue_free()
	var camera := Camera3D.new()
	camera.position = Vector3(0, 2, 4)
	root.add_child(camera)
	camera.look_at(Vector3.ZERO)
	var sun := DirectionalLight3D.new()
	sun.shadow_enabled = true
	sun.rotation_degrees.x = -50
	root.add_child(sun)
	var sheet := MeshInstance3D.new()
	sheet.mesh = PlaneMesh.new()
	root.add_child(sheet)
	var errors := Errors.new()
	OS.add_logger(errors)
	var fails := 0
	for kind in KINDS:
		if only != "" and kind != only:
			continue
		for features in FEATURES:
			errors.seen.clear()
			var shader := Shader.new()
			shader.code = KINDS[kind] + FEATURES[features] + code
			var material := ShaderMaterial.new()
			material.shader = shader
			sheet.material_override = material
			for i in 3:
				await process_frame
			var textures := 0
			for uniform in shader.get_shader_uniform_list():
				textures += int((uniform.hint_string as String).contains("Texture"))
			var good := errors.seen.is_empty() and textures > 0 and textures <= MOST_TEXTURES
			print("%s, %s: %d textures, %s" % [kind, features, textures, "links" if errors.seen.is_empty() else "FAIL, " + errors.seen[0].left(300)])
			fails += int(not good)
	OS.remove_logger(errors)
	print("COMPATIBILITY_RESULT %s" % ("PASS" if fails == 0 else "FAIL"))
	quit(mini(fails, 1))
