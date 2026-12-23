extends Node3D
# The ground's generated shader on a plane, for the Precheck's shader pass (tools/precheck.sh): every variant is compiled,
# and tools/early_depth_gate.py reads the page feedback variants, which write a storage buffer.
#
# godot --path docs/bench/ground_shader --rendering-driver vulkan -- [--frames=N]
var frames := 0
var limit := 5


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--frames="):
			limit = int(a.get_slice("=", 1))
	var mi := MeshInstance3D.new()
	mi.mesh = PlaneMesh.new()
	mi.material_override = TerrainMaterial3D.new()
	add_child(mi)
	var cam := Camera3D.new()
	add_child(cam)
	cam.look_at_from_position(Vector3(0, 2, 2), Vector3.ZERO)


func _process(_delta: float) -> void:
	frames += 1
	if frames == limit:
		get_tree().quit()
