extends Node3D
# Precheck smoke (tools/precheck.sh): a TerrainMaterial3D with every overlay scan set, its generated ground shader
# drawn for a few frames, so a scan function's signature change that a caller misses fails as a shader compile error
# (21 Dec: tm_ov_snow lost its relief argument and every terrain with a snow scan failed to compile on the 4090).
#
# godot --path docs/bench/terrain_shader_smoke --rendering-driver vulkan -- [--frames=N]
var frames := 0
var limit := 5

func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--frames="):
			limit = int(a.get_slice("=", 1))
	var img := Image.create(8, 8, false, Image.FORMAT_RGBA8)
	img.fill(Color(0.5, 0.5, 0.5))
	var tex := ImageTexture.create_from_image(img)
	var m := TerrainMaterial3D.new()
	for i in TerrainMaterial3D.OVERLAY_MAX:
		var l := TerrainMaterialLayer.new()
		l.albedo_texture = tex
		l.normal_texture = tex
		l.height_texture = tex
		m.set_overlay(i, l)
	var mi := MeshInstance3D.new()
	mi.mesh = PlaneMesh.new()
	mi.material_override = m
	add_child(mi)
	var cam := Camera3D.new()
	add_child(cam)
	cam.look_at_from_position(Vector3(0, 2, 2), Vector3.ZERO)

func _process(_d: float) -> void:
	frames += 1
	if frames == limit:
		print("TERRAIN_SHADER_SMOKE done")
		get_tree().quit()
