extends SceneTree
# The water's physical constants must match measured data (docs/ideas/water-parameters.md). Reads the shaders the
# water nodes actually build and checks each constant against its source. Run (lavapipe works):
#   xvfb-run -a godot --path docs/bench/water_surface --rendering-driver vulkan -s measured_params_test.gd
# Prints PASS/FAIL lines and quits.

const CLASSES := ["PhysXWaterSurface3D", "PhysXRiver3D"]
# Pure water, the floor any natural water's coefficients sit on (1/m, red, green, blue; each spectrum over the sRGB
# channels under sunlight, a 2 m path: docs/ideas/water-parameters.md).
const PURE_ABSORPTION := Vector3(0.198, 0.053, 0.0088) # Pope and Fry 1997
const PURE_SCATTERING := Vector3(0.0023, 0.0033, 0.0069) # Morel 1974
# Fresh water scatters 0.77 of pure sea water (Morel 1974): the floor for the inland water types.
const PURE_FRESH_SCATTERING := PURE_SCATTERING * 0.77
# Black-disc sighting ranges of the measured water types (water_types.h), the field data they are checked against:
# Jerlov IB and 5C from Williamson and Hollins 2022's c(550), Blue Lake 70 to 80 m (Gall et al. 2013), the Rio
# Negro's tea-brown water under 2 m.
const SIGHTING := {1: Vector2(20.0, 32.0), 6: Vector2(2.5, 5.0), 7: Vector2(70.0, 80.0), 8: Vector2(1.0, 2.5)}
# The open sea (PhysXWaterSurface3D): Chl 0.16 mg/m3 (Babin et al. 2003, Atlantic) through the Case 1 model
# (Bricaud et al. 1998 particles, CDOM 0.2 of them at 440 nm, Gordon and Morel 1983 scattering).
const SEA_ABSORPTION := Vector3(0.202, 0.058, 0.026)
const SEA_SCATTERING := Vector3(0.092, 0.102, 0.124)
# Fresh dense whitecap foam: albedo 0.5, flat (Dierssen 2019); linear, as the shader reads its sRGB colour.
const FOAM_ALBEDO := 0.5
# Wet sand keeps 0.53 to 0.63 of its dry albedo (Lekner and Dorf 1988, dry albedo 0.25 to 0.45).
const WET_KEEP := Vector2(0.53, 0.63)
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


func _vec4(code: String, name: String):
	var re := RegEx.create_from_string("uniform vec4 " + name + "[^=;]*=\\s*vec4\\(([^)]*)\\)")
	var m := re.search(code)
	if m == null:
		return null
	var p := m.get_string(1).split(",")
	return Vector4(float(p[0]), float(p[1]), float(p[2]), float(p[3]))


func _near(a, b: Vector3, tol: float) -> bool:
	return a != null and absf(a.x - b.x) <= tol * b.x and absf(a.y - b.y) <= tol * b.y and absf(a.z - b.z) <= tol * b.z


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
			check(n.name + " scattering >= pure water (Morel 1974)", b != null and b.x >= PURE_SCATTERING.x and b.y >= PURE_SCATTERING.y and b.z >= PURE_SCATTERING.z, b)
			if n.name == "PhysXWaterSurface3D":
				check(n.name + " absorption = measured open sea", _near(a, SEA_ABSORPTION, 0.02), a)
				check(n.name + " scattering = measured open sea", _near(b, SEA_SCATTERING, 0.02), b)
				var w = _vec4(code, "wet_sand_color")
				var keep = 1.0 - w.w if w != null else -1.0
				check(n.name + " wet sand darkening (Lekner and Dorf 1988)", w != null and Vector3(w.x, w.y, w.z) == Vector3.ZERO and keep >= WET_KEEP.x and keep <= WET_KEEP.y, w)
			var f = _vec4(code, "foam_color")
			var fl = Color(f.x, f.y, f.z).srgb_to_linear() if f != null else Color()
			check(n.name + " foam albedo 0.5 (Dierssen 2019)", f != null and absf(fl.r - FOAM_ALBEDO) < 0.01 and absf(fl.g - FOAM_ALBEDO) < 0.01 and absf(fl.b - FOAM_ALBEDO) < 0.01, fl)
			var g = _float(code, "pathtraced_scattering_anisotropy")
			check(n.name + " phase mean cosine (Petzold 0.924 with pure water)", g != null and g >= G_RANGE.x and g <= G_RANGE.y, g)
			break
		_check_water_types(n)
	print("DONE fails=%d" % fails)
	quit(1 if fails > 0 else 0)
	return true


# Each measured water type writes its medium into the node's material, at or above pure water, and its sighting range
# matches the field data it was fitted to.
func _check_water_types(n: Node) -> void:
	if not n.has_method("set_water_type"):
		check(n.name + " has water_type", false, null)
		return
	var hint := ""
	for p in n.get_property_list():
		if p.name == "water_type":
			hint = p.hint_string
	var count := hint.split(",").size()
	check(n.name + " water types listed", count >= 10, hint)
	var last := INF
	for t in range(1, count):
		n.water_type = t
		var m: ShaderMaterial = n.water_material
		var a = m.get_shader_parameter("pathtraced_absorption")
		var b = m.get_shader_parameter("pathtraced_scattering")
		var g = m.get_shader_parameter("pathtraced_scattering_anisotropy")
		var name: String = hint.split(",")[t]
		check(n.name + " " + name + " absorption >= pure water", a is Vector3 and a.x >= PURE_ABSORPTION.x * 0.999 and a.y >= PURE_ABSORPTION.y * 0.999 and a.z >= PURE_ABSORPTION.z * 0.999, a)
		check(n.name + " " + name + " scattering >= pure fresh water", b is Vector3 and b.x >= PURE_FRESH_SCATTERING.x and b.y >= PURE_FRESH_SCATTERING.y and b.z >= PURE_FRESH_SCATTERING.z, b)
		check(n.name + " " + name + " phase mean cosine", g is float and g >= G_RANGE.x and g <= G_RANGE.y, g)
		var y: float = n.get_water_sighting_range()
		if SIGHTING.has(t):
			check(n.name + " " + name + " sighting range (field data)", y >= SIGHTING[t].x and y <= SIGHTING[t].y, y)
		if t <= 6:
			# The sea types run clearest to most turbid.
			check(n.name + " " + name + " sighting below the clearer type", y < last, y)
			last = y
	n.water_type = 0
	check(n.name + " Custom reports no sighting range", n.get_water_sighting_range() == 0.0, n.get_water_sighting_range())
