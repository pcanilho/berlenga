# Material switches smoke (tools/precheck.sh): one StandardMaterial3D per boolean property, that property flipped, and
# the ground print features combined. BaseMaterial3D writes its shader code itself and hands it to the server without
# the shader preprocessor, so a line only a Shader resource could compile (an #if) breaks each material that switch
# is on. Each gets a frame, which builds its shader; the precheck fails on any shader error in the log. The ground
# print materials are also drawn, so their GLSL compiles too.
extends Node3D

const FRAMES := 8

var _materials: Array[StandardMaterial3D] = []


func _ready() -> void:
	var switches := 0
	for p: Dictionary in StandardMaterial3D.new().get_property_list():
		if p.type != TYPE_BOOL or not (p.usage & PROPERTY_USAGE_STORAGE) or p.name.begins_with("resource_"):
			continue
		var m := StandardMaterial3D.new()
		m.set(p.name, not m.get(p.name))
		await _build(m, p.name)
		switches += 1
	var drawn: Array[StandardMaterial3D] = []
	for patch: bool in [false, true]:
		for wet: bool in [false, true]:
			var m := StandardMaterial3D.new()
			m.ground_deform_enabled = true
			m.ground_deform_patch = patch
			m.wetness_enabled = wet
			m.wetness_from_weather = wet
			await _build(m, "ground_deform patch=%s wet=%s" % [patch, wet])
			drawn.append(m)
	var cam := Camera3D.new()
	cam.position = Vector3(0, 0, 4)
	add_child(cam)
	add_child(DirectionalLight3D.new())
	for i in drawn.size():
		var q := MeshInstance3D.new()
		q.mesh = QuadMesh.new()
		q.material_override = drawn[i]
		q.position = Vector3(i * 1.1 - 1.65, 0, 0)
		add_child(q)
	for i in FRAMES:
		await get_tree().process_frame
	print("MATERIAL_SWITCHES done switches=%d drawn=%d" % [switches, drawn.size()])
	get_tree().quit()


func _build(p_material: StandardMaterial3D, p_name: String) -> void:
	print("switch ", p_name)
	_materials.append(p_material)
	p_material.get_rid() # A material makes its shader when its RID is first asked for; most here are never drawn.
	await get_tree().process_frame
