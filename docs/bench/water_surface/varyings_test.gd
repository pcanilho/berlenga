# The sea's shaders fit a phone: every kind (the surface, its breaking lips built by the CPU and by the GPU, seen from
# below and the fog under it) compiles where a GPU passes only 28 vectors from a vertex to a pixel, as an Adreno 830 does.
# A lone float takes a whole vector there. One too many and the material is not drawn at all.
# BERLENGA_MAX_SHADER_VARYINGS=28 godot --path docs/bench/water_surface --script varyings_test.gd
extends SceneTree

const KINDS: Dictionary[String, String] = {
	"surface": "",
	"lips": "#define BREAKER_LIP\n",
	"lips, GPU": "#define BREAKER_LIP\n#define BREAKER_LIP_GPU\n",
	"from below": "#define UNDERWATER_SURFACE\n",
	"fog": "#define UNDERWATER_FOG\n",
}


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
	var fails := 0
	_compile(full + "void vertex() {\n" + body + "}\n")
	print("a shader over the limit: %s" % ("refused" if errors.seen.size() > 0 else "FAIL, taken: set BERLENGA_MAX_SHADER_VARYINGS=28"))
	fails += int(errors.seen.is_empty())
	# Handed from fragment() to light() nothing crosses, so nothing counts.
	errors.seen.clear()
	_compile(full + "void fragment() {\n" + body + "}\n")
	print("the same from fragment() to light(): %s" % ("taken" if errors.seen.is_empty() else "FAIL"))
	fails += int(not errors.seen.is_empty())

	var water := PhysXWaterSurface3D.new()
	root.add_child(water)
	await process_frame
	var code: String = (water.water_material as ShaderMaterial).shader.code
	for kind in KINDS:
		errors.seen.clear()
		_compile(KINDS[kind] + code)
		print("%s: %s" % [kind, "fits" if errors.seen.is_empty() else "FAIL, " + errors.seen[0]])
		fails += int(not errors.seen.is_empty())
	OS.remove_logger(errors)
	print("VARYINGS_RESULT %s" % ("PASS" if fails == 0 else "FAIL"))
	quit(fails)


func _compile(code: String) -> void:
	var shader := Shader.new()
	shader.code = code
	# Asks the renderer for the shader: made and compiled now.
	shader.get_rid()
