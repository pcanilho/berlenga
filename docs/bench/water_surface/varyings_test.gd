# The sea's shaders fit a phone: every kind (the surface, its breaking lips built by the CPU and by the GPU, seen from
# below and the fog under it) compiles where a GPU passes only 28 vectors from a vertex to a pixel, as an Adreno 830 does.
# A lone float takes a whole vector there. One too many and the material is not drawn at all.
# And every feature the water writes its shader for compiles, alone and with the rest: a sea of its own has few of them, so
# a fault in a lake's live flow shows in no picture of the sea.
# BERLENGA_MAX_SHADER_VARYINGS=28 godot --path docs/bench/water_surface --script varyings_test.gd
extends SceneTree

const KINDS: Dictionary[String, String] = {
	"surface": "",
	"lips": "#define BREAKER_LIP\n",
	"lips, GPU": "#define BREAKER_LIP\n#define BREAKER_LIP_GPU\n",
	"from below": "#define UNDERWATER_SURFACE\n",
	"fog": "#define UNDERWATER_FOG\n",
}
# water_variant_defines() in physx_water_surface_3d.cpp.
const FEATURES: PackedStringArray = ["WATER_SHORE_WAVES", "WATER_DETAIL", "WATER_CONTACT_FOAM", "WATER_FLOW", "WATER_SHORE_GROUND", "WATER_VERTEX_NORMALS"]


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
	var bare := ""
	for line in code.split("\n"):
		if not (line.begins_with("#define ") and FEATURES.has(line.trim_prefix("#define ").strip_edges())):
			bare += line + "\n"
	var compiled := 0
	for kind in KINDS:
		for bits in 1 << FEATURES.size():
			var defines := ""
			for i in FEATURES.size():
				if bits & (1 << i):
					defines += "#define %s\n" % FEATURES[i]
			errors.seen.clear()
			_compile(KINDS[kind] + defines + bare)
			compiled += 1
			if not errors.seen.is_empty():
				print("%s with %s: FAIL, %s" % [kind, defines.replace("#define ", "").replace("\n", " "), errors.seen[0]])
				fails += 1
	print("%d kinds and features compiled" % compiled)
	OS.remove_logger(errors)
	print("VARYINGS_RESULT %s" % ("PASS" if fails == 0 else "FAIL"))
	quit(mini(fails, 1))


func _compile(code: String) -> void:
	var shader := Shader.new()
	shader.code = code
	# Asks the renderer for the shader: made and compiled now.
	shader.get_rid()
