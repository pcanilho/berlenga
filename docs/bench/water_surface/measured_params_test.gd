extends SceneTree
# The water's physical constants must match measured data (docs/ideas/water-parameters.md). Reads the shaders the
# water nodes actually build and checks each constant against its source. Run (lavapipe works):
#   xvfb-run -a godot --path docs/bench/water_surface --rendering-driver vulkan -s measured_params_test.gd
# Prints PASS/FAIL lines and quits.

const CLASSES := ["PhysXWaterSurface3D", "PhysXRiver3D"]
# Pure water, the floor any natural water's coefficients sit on (1/m, red, green, blue).
const PURE_ABSORPTION := Vector3(0.35, 0.06, 0.01) # Pope and Fry 1997
const PURE_SCATTERING := Vector3(0.001, 0.002, 0.005) # Smith and Baker 1981
# Petzold's average-particle mean cosine 0.924 (Mobley, Ocean Optics Web Book), mixed with pure water's
# symmetric share: 0.88 to 0.924 over clear to turbid water.
const G_RANGE := Vector2(0.88, 0.924)
# Fresh water at 589 nm, 20 C (Daimon and Masumura 2007): 1.333.
const IOR := "1.333"

var nodes := []
var frame := 0
var fails := 0


func check(label: String, ok: bool, value) -> void:
	print(("PASS " if ok else "FAIL ") + label + " = " + str(value))
	if not ok:
		fails += 1


func _initialize() -> void:
	var cam := Camera3D.new()
	cam.position = Vector3(0, 3, 10)
	root.add_child(cam)
	for c in CLASSES:
		if not ClassDB.class_exists(c):
			print("SKIP no " + c)
			continue
		var n = ClassDB.instantiate(c)
		n.name = c
		root.add_child(n)
		nodes.push_back(n)


func _codes(n: Node) -> Array:
	var out := []
	for c in n.find_children("*", "GeometryInstance3D", true, false):
		var mats := [c.material_override]
		if c is MeshInstance3D and c.mesh:
			for i in c.mesh.get_surface_count():
				mats.push_back(c.get_surface_override_material(i))
				mats.push_back(c.mesh.surface_get_material(i))
		for m in mats:
			if m is ShaderMaterial and m.shader and not out.has(m.shader.code):
				out.push_back(m.shader.code)
	return out


func _vec3(code: String, name: String):
	var re := RegEx.create_from_string("uniform vec3 " + name + "\\s*=\\s*vec3\\(([^)]*)\\)")
	var m := re.search(code)
	if m == null:
		return null
	var p := m.get_string(1).split(",")
	return Vector3(float(p[0]), float(p[1]), float(p[2]))


func _float(code: String, name: String):
	var re := RegEx.create_from_string("uniform float " + name + "[^=;]*=\\s*([0-9.]+)")
	var m := re.search(code)
	return null if m == null else float(m.get_string(1))


func _process(_delta: float) -> bool:
	frame += 1
	if frame < 10:
		return false
	var stale_ior := RegEx.create_from_string("(?<![\\d.])1\\.33(?!\\d)")
	for n in nodes:
		var codes := _codes(n)
		check(n.name + " has a water shader", not codes.is_empty(), codes.size())
		for code in codes:
			if not code.contains("pathtraced_absorption"):
				continue
			check(n.name + " IOR " + IOR, code.contains("IOR = " + IOR) and stale_ior.search(code) == null, IOR)
			var a = _vec3(code, "pathtraced_absorption")
			check(n.name + " absorption >= pure water (Pope and Fry 1997)", a != null and a.x >= PURE_ABSORPTION.x and a.y >= PURE_ABSORPTION.y and a.z >= PURE_ABSORPTION.z, a)
			var b = _vec3(code, "pathtraced_scattering")
			check(n.name + " scattering >= pure water (Smith and Baker 1981)", b != null and b.x >= PURE_SCATTERING.x and b.y >= PURE_SCATTERING.y and b.z >= PURE_SCATTERING.z, b)
			var g = _float(code, "pathtraced_scattering_anisotropy")
			check(n.name + " phase mean cosine (Petzold 0.924 with pure water)", g != null and g >= G_RANGE.x and g <= G_RANGE.y, g)
			break
	print("DONE fails=%d" % fails)
	quit(1 if fails > 0 else 0)
	return true
