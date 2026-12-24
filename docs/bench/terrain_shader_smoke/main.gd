extends Node3D
# Precheck smoke (tools/precheck.sh): a TerrainMaterial3D with every overlay scan and every class map surface slot set, and
# its layers' relief displacing the ground, its generated ground shader
# (and the one for ground whose pages are all held) drawn for a few frames, so a scan function's signature change that a caller misses fails as a shader compile error
# (21 Dec: tm_ov_snow lost its relief argument and every terrain with a snow scan failed to compile on the 4090).
#
# godot --path docs/bench/terrain_shader_smoke --rendering-driver vulkan -- [--frames=N]
var frames := 0
var limit := 5
var page_plane: MeshInstance3D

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
	m.relief_displacement = true
	# A class map using every surface slot (asphalt, paving, gravel, concrete), each with its own scan.
	var classes := Image.create(4, 4, false, Image.FORMAT_L8)
	for i in 16:
		classes.set_pixel(i % 4, i / 4, Color.from_rgba8(1 + i % 4, 1 + i % 4, 1 + i % 4))
	for i in TerrainMaterial3D.SURFACE_MAX:
		var l := TerrainMaterialLayer.new()
		l.albedo_texture = tex
		l.normal_texture = tex
		l.height_texture = tex
		m.set_surface(i, l)
		m.set_surface_class(1 + i, TerrainMaterial3D.TARGET_ASPHALT + i)
	m.surface_class_map = classes
	m.surface_class_rect = Rect2(-1, -1, 2, 2)
	var mi := MeshInstance3D.new()
	mi.mesh = PlaneMesh.new()
	mi.material_override = m
	add_child(mi)
	# A second plane whose colour pass draws the page shader (get_page_material: the same material without the blend).
	m.set_vt_driven(true)
	page_plane = mi.duplicate()
	page_plane.position.x = 2.0
	add_child(page_plane)
	RenderingServer.instance_geometry_set_color_material(page_plane.get_instance(), m.get_page_material())
	# A third one shares its pixels between the two, as the pick shader says.
	var split_plane: MeshInstance3D = mi.duplicate()
	split_plane.position.x = -2.0
	add_child(split_plane)
	RenderingServer.instance_geometry_set_color_material(split_plane.get_instance(), m.get_page_material(), m.get_page_pick_material())
	var cam := Camera3D.new()
	add_child(cam)
	cam.look_at_from_position(Vector3(0, 2, 2), Vector3.ZERO)

func _process(_d: float) -> void:
	frames += 1
	if frames == limit:
		print("TERRAIN_SHADER_SMOKE done")
		get_tree().quit()
