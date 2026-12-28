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
	if on("mm") or on("mmi"): # a MultiMesh of one light sphere, drawn directly or by commands (mmi)
		var mm := MultiMesh.new(); var m := SphereMesh.new(); m.radial_segments = 32; m.rings = 16
		RenderingServer.multimesh_allocate_data(mm.get_rid(), 1, RenderingServer.MULTIMESH_TRANSFORM_3D, false, false, on("mmi"))
		RenderingServer.multimesh_set_mesh(mm.get_rid(), m.get_rid())
		RenderingServer.multimesh_instance_set_transform(mm.get_rid(), 0, Transform3D(Basis(), Vector3(-0.5, 0, 0)))
		var r := RenderingServer.instance_create2(mm.get_rid(), get_world_3d().scenario)
		RenderingServer.instance_set_custom_aabb(r, AABB(Vector3(-9, -9, -9), Vector3(18, 18, 18)))
		set_meta("keep", [mm, m])
		if on("mmi"):
			var b := RenderingServer.multimesh_get_command_buffer_rd_rid(mm.get_rid())
			RenderingServer.call_on_render_thread(func() -> void: RenderingServer.get_rendering_device().buffer_update(b, 4, 4, PackedInt32Array([1]).to_byte_array()))
	if on("circle"): # canvas polygons, most of them far from the start of their buffer's memory
		for i in 6:
			var c := Polygon2D.new(); var pts := PackedVector2Array()
			for a in 24: pts.push_back(Vector2.from_angle(a * TAU / 24.0) * 22.0)
			c.polygon = pts; c.color = Color.from_hsv(i / 6.0, 1, 1); c.position = Vector2(30 + i * 52, 170); add_child(c)
	for i in (int(OS.get_environment("FRAMES")) if OS.has_environment("FRAMES") else 300): await RenderingServer.frame_post_draw
	var im := get_viewport().get_texture().get_image()
	if OS.has_environment("SHOT"): im.save_png(OS.get_environment("SHOT"))
	print("CASE ", "_".join(words), " done, centre ", im.get_pixel(im.get_width() / 2 - 20, im.get_height() / 2))
	get_tree().quit()
