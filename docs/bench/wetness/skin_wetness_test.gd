extends SceneTree
# PhysXSkinWetness3D (docs/ideas/wet-skin.md): soaked skin dries by Penman's evaporation at the skin's temperature.
# With no weather the air is 15 C and 70%: 0.26 (50.3 - 0.7 x 17.0) / 86400 = 1.16e-4 kg/m2/s from one face, so 0.06
# kg/m2 loses 0.00193 of itself a second. Also: soak_to() sets the waterline, dry() clears it, the state reaches the
# meshes as body_wet. Run: godot --headless --path docs/bench/wetness -s skin_wetness_test.gd

const RATE := 0.26 * (50.3 - 0.7 * 17.05) / 86400.0 / 0.06

var body: Node3D
var sw: Node
var mesh: MeshInstance3D
var frame := 0
var sim := 0.0
var timing := false
var w0 := 0.0
var fails := 0


func check(label: String, ok: bool, value) -> void:
	print(("PASS " if ok else "FAIL ") + label + " = " + str(value))
	if not ok:
		fails += 1


func _initialize() -> void:
	if not ClassDB.class_exists("PhysXSkinWetness3D"):
		print("SKIP no PhysXSkinWetness3D")
		quit(0)
		return
	body = Node3D.new()
	root.add_child(body)
	mesh = MeshInstance3D.new()
	var cm := CapsuleMesh.new()
	cm.height = 1.8
	cm.radius = 0.25
	mesh.mesh = cm
	mesh.position = Vector3(0, 0.9, 0)
	body.add_child(mesh)
	sw = ClassDB.instantiate("PhysXSkinWetness3D")
	body.add_child(sw)
	Engine.time_scale = 50.0


func _physics_process(delta: float) -> bool:
	if timing:
		sim += delta
	return false


func _process(_delta: float) -> bool:
	frame += 1
	if frame == 3:
		sw.soak_to(0.8)
		check("soak_to sets the waterline", absf(sw.get_wade_line() - 0.8) < 0.01, sw.get_wade_line())
		check("soaked band", sw.get_wade_wetness() == 1.0, sw.get_wade_wetness())
		var bw = mesh.get_instance_shader_parameter("body_wet")
		check("body_wet reaches the mesh", bw is Vector4 and absf(bw.y - 0.8) < 0.01 and bw.z == 1.0, bw)
		w0 = sw.get_wade_wetness()
		sim = 0.0
		timing = true
	elif frame == 400:
		timing = false
		var rate: float = (w0 - sw.get_wade_wetness()) / sim
		check("drying rate (Penman at 33 C skin)", absf(rate - RATE) < 0.15 * RATE, "%.5f /s, expected %.5f" % [rate, RATE])
		sw.dry()
		check("dry() clears it", sw.get_wade_wetness() == 0.0 and sw.get_wade_line() < -1000.0, sw.get_wade_line())
		print("DONE fails=%d" % fails)
		quit(1 if fails > 0 else 0)
		return true
	return false
