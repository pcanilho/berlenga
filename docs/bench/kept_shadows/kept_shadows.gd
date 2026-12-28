## A box under a sun and a lamp, both with kept shadows, is changed from state to state (shadow casting, materials,
## transparency, an instance uniform its vertex code reads) and left until its shadows are kept again. Then each state is
## built from new: the old box freed and the new one placed in the same frame. Both pictures of a state must be the same,
## and each state but the first and last must differ from the plain box.
##   berlenga --path docs/bench/kept_shadows
## Exits with 1 if a pair differs. A minute on lavapipe.
extends Node3D

const STATES: Array[String] = ["plain", "noshadow", "shadowonly", "override", "override2", "overlay", "surface",
		"transparent", "lift", "lift2", "plain"]
const KEPT_AFTER := 100  # frames: past SHADOW_MOVING_FRAMES

var mats := {}


func _ready() -> void:
	get_window().size = Vector2i(480, 320)
	mats.red = _material(Color.RED)
	mats.green = _material(Color.GREEN)
	mats.blue = _material(Color.BLUE)
	mats.overlay = _material(Color(1, 1, 0, 0.4))
	mats.overlay.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	var shader := Shader.new()
	shader.code = """shader_type spatial;
instance uniform float lift = 0.0;
void vertex() {
	VERTEX.y += lift;
	VERTEX.x *= 1.0 + lift;
}
void fragment() {
	ALBEDO = vec3(0.8, 0.5, 0.2);
}"""
	mats.lift = ShaderMaterial.new()
	mats.lift.shader = shader

	var camera := Camera3D.new()
	add_child(camera)
	camera.look_at_from_position(Vector3(4, 5, 6), Vector3.ZERO)
	var ground := MeshInstance3D.new()
	ground.mesh = PlaneMesh.new()
	ground.mesh.size = Vector2(12, 12)
	add_child(ground)
	var sun := DirectionalLight3D.new()
	sun.shadow_enabled = true
	sun.rotation_degrees = Vector3(-50, 40, 0)
	sun.light_energy = 0.6
	add_child(sun)
	var lamp := OmniLight3D.new()
	lamp.shadow_enabled = true
	lamp.position = Vector3(2, 4, 1)
	lamp.omni_range = 12
	add_child(lamp)

	var changed: Array[Image] = []
	var box := _box()
	add_child(box)
	for state in STATES:
		_apply(box, state)
		changed.append(await _picture())
	var failed := 0
	for i in STATES.size():
		box.free()
		box = _box()
		_apply(box, STATES[i])
		add_child(box)
		var built := await _picture()
		var off: float = built.compute_image_metrics(changed[i], false).max
		var from_plain: float = changed[i].compute_image_metrics(changed[0], false).mean
		var ok := off == 0.0 and (from_plain > 0.0) == (STATES[i] != "plain")
		failed += 0 if ok else 1
		print("KEPT_SHADOWS %-12s %s: changed against built max %.0f, against the plain box mean %.3f" % [STATES[i],
				"ok" if ok else "FAILED", off, from_plain])
	print("KEPT_SHADOWS %s" % ("all the same" if failed == 0 else "%d FAILED" % failed))
	get_tree().quit(0 if failed == 0 else 1)


func _material(color: Color) -> StandardMaterial3D:
	var material := StandardMaterial3D.new()
	material.albedo_color = color
	return material


func _box() -> MeshInstance3D:
	var box := MeshInstance3D.new()
	box.mesh = BoxMesh.new()
	box.position = Vector3(0, 1, 0)
	return box


func _apply(box: MeshInstance3D, state: String) -> void:
	box.cast_shadow = {
		"noshadow": GeometryInstance3D.SHADOW_CASTING_SETTING_OFF,
		"shadowonly": GeometryInstance3D.SHADOW_CASTING_SETTING_SHADOWS_ONLY,
	}.get(state, GeometryInstance3D.SHADOW_CASTING_SETTING_ON)
	box.material_override = {"override": mats.red, "override2": mats.green, "lift": mats.lift, "lift2": mats.lift}.get(state)
	box.material_overlay = mats.overlay if state == "overlay" else null
	box.set_surface_override_material(0, mats.blue if state == "surface" else null)
	box.transparency = 0.5 if state == "transparent" else 0.0
	box.set_instance_shader_parameter("lift", {"lift": 0.7, "lift2": 0.2}.get(state, 0.0))


func _picture() -> Image:
	for i in KEPT_AFTER:
		await RenderingServer.frame_post_draw
	return get_viewport().get_texture().get_image()
