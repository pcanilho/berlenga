extends Node3D
# The ground's generated shader on a plane, for the Precheck's shader pass (tools/precheck.sh): every variant is compiled,
# and tools/early_depth_gate.py reads the page feedback variants, which write a storage buffer.
#
# godot --path docs/bench/ground_shader --rendering-driver vulkan -- [--frames=N] [--patch]
# --patch: the shaders of the ground round a character (GroundSurface3D's copy of the material) instead: the full one, the
# page shader and the pick, for tools/rt_shader_stats and the checks.
var frames := 0
var limit := 5
var held: Array[TerrainMaterial3D] = []


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--frames="):
			limit = int(a.get_slice("=", 1))
	var mi := MeshInstance3D.new()
	mi.mesh = PlaneMesh.new()
	var ground := TerrainMaterial3D.new()
	mi.material_override = ground
	add_child(mi)
	if OS.get_cmdline_user_args().has("--patch"):
		ground.ground_deform_enabled = true
		ground.set_vt_driven(true)
		var patch: TerrainMaterial3D = ground.duplicate()
		patch.set_vt_driven(true)
		patch.set_shader_parameter("ground_deform_patch", true)
		mi.material_override = patch
		RenderingServer.instance_geometry_set_color_material(mi.get_instance(), patch.get_page_material(false), patch.get_page_pick_material())
		held = [ground, patch]
	var cam := Camera3D.new()
	add_child(cam)
	cam.look_at_from_position(Vector3(0, 2, 2), Vector3.ZERO)


func _process(_delta: float) -> void:
	frames += 1
	if frames == limit:
		get_tree().quit()
