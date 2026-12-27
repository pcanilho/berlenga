extends Node3D
# Cluster culling with few parts, 300 frames. case=WORDS: sphere (4,096 triangles, has clusters), light (under 4,096), n8 (eight of them),
# sun (a light), shadow (its shadows), box, sky, small (shadow map 1024), offscreen (behind the camera)
var words: PackedStringArray
func on(w: String) -> bool: return words.has(w)
func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		if a.begins_with("case="): words = a.substr(5).split("_")
	var cam := Camera3D.new(); add_child(cam)
	cam.look_at_from_position(Vector3(0, 1, 5), Vector3.ZERO)
	if on("small"): RenderingServer.directional_shadow_atlas_set_size(1024, true)
	if on("sun") or on("shadow"):
		var sun := DirectionalLight3D.new(); sun.rotation_degrees = Vector3(-50, 30, 0); sun.shadow_enabled = on("shadow"); add_child(sun)
	if on("sky"):
		var we := WorldEnvironment.new(); we.environment = Environment.new(); we.environment.background_mode = Environment.BG_SKY
		we.environment.sky = Sky.new(); we.environment.sky.sky_material = ProceduralSkyMaterial.new(); add_child(we)
	if on("box"):
		var b := MeshInstance3D.new(); b.mesh = BoxMesh.new(); b.position.x = -1.5; add_child(b)
	if on("sphere") or on("light"):
		for i in (8 if on("n8") else 1):
			var s := MeshInstance3D.new(); var m := SphereMesh.new()
			if on("light"): m.radial_segments = 32; m.rings = 16
			s.mesh = m; s.position = Vector3(i % 4 - 0.5, i / 4, 20 if on("offscreen") else 0); add_child(s)
	for i in 300: await RenderingServer.frame_post_draw
	var im := get_viewport().get_texture().get_image()
	print("CASE ", "_".join(words), " done, centre ", im.get_pixel(im.get_width() / 2 - 20, im.get_height() / 2))
	get_tree().quit()
