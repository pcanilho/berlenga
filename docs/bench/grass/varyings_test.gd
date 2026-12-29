# The grass fits a phone: its material compiles where a GPU passes only 28 vectors from a vertex to a pixel, as Adreno's do
# (Apple's pass 31). A lone float takes a whole vector there. One too many and the blades come out as grey shards.
# BERLENGA_MAX_SHADER_VARYINGS=28 godot --path docs/bench/grass --rendering-method mobile --script varyings_test.gd
extends SceneTree


class Errors:
	extends Logger
	var seen: PackedStringArray = []

	func _log_error(_function: String, _file: String, _line: int, code: String, rationale: String, _notify: bool, _type: int, _traces: Array[ScriptBacktrace]) -> void:
		seen.append(rationale if rationale != "" else code)


func _initialize() -> void:
	var errors := Errors.new()
	OS.add_logger(errors)
	# The check itself works: 14 floats of a shader's own don't fit beside the renderer's 15 vectors.
	var full := "shader_type spatial;\n"
	var body := ""
	for i in 14:
		full += "varying float v%d;\n" % i
		body += "\tv%d = VERTEX.x;\n" % i
	var probe := Shader.new()
	probe.code = full + "void vertex() {\n" + body + "}\n"
	probe.get_rid()
	var fails := int(errors.seen.is_empty())
	print("a shader over the limit: %s" % ("FAIL, taken: set BERLENGA_MAX_SHADER_VARYINGS=28" if errors.seen.is_empty() else "refused"))

	errors.seen.clear()
	var camera := Camera3D.new()
	camera.position = Vector3(0, 1.5, 0)
	root.add_child(camera)
	var grass := GrassField3D.new()
	grass.radius = 10.0
	root.add_child(grass)
	for i in 8:
		await process_frame
	var over := Array(errors.seen).filter(func(e: String) -> bool: return e.contains("varyings"))
	print("grass: %s" % ("fits" if over.is_empty() else "FAIL, " + over[0]))
	fails += int(not over.is_empty())
	OS.remove_logger(errors)
	print("VARYINGS_RESULT %s" % ("PASS" if fails == 0 else "FAIL"))
	quit(mini(fails, 1))
