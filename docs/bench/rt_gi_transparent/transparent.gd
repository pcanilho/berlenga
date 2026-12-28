extends SceneTree
# Transparent surfaces under the ray traced GI tier. Two transparent panels, a matt one and a glossy one, stand half in
# front of a sunlit red wall and half in front of the sky. What stands behind a panel must not change the light on it, so
# both halves have to match. The tier's own count of lit blocks shows that it ran.
#   berlenga --path docs/bench/rt_gi_transparent --script transparent.gd [-- --stills=DIR]
# Exits with 1 when the halves of a panel are over 5% apart or the tier lit nothing.

const LIMIT := 0.05

func arg(p_name: String, p_default: String) -> String:
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--%s=" % p_name):
			return a.get_slice("=", 1)
	return p_default

func box(p_size: Vector3, p_position: Vector3, p_material: Material) -> void:
	var mesh := BoxMesh.new()
	mesh.size = p_size
	var instance := MeshInstance3D.new()
	instance.mesh = mesh
	instance.material_override = p_material
	instance.position = p_position
	get_root().add_child(instance)

func material(p_colour: Color, p_roughness: float, p_transparent := false) -> StandardMaterial3D:
	var m := StandardMaterial3D.new()
	m.albedo_color = p_colour
	m.roughness = p_roughness
	if p_transparent:
		m.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	return m

func mean(p_image: Image, p_centre: Vector2) -> Color:
	var sum := Color(0, 0, 0)
	var size := Vector2(p_image.get_size())
	for y in 9:
		for x in 9:
			sum += p_image.get_pixelv(Vector2i(p_centre * size) + Vector2i(x - 4, y - 4)).srgb_to_linear()
	return sum / 81.0

func _initialize() -> void:
	var environment := Environment.new()
	environment.background_mode = Environment.BG_SKY
	environment.sky = Sky.new()
	environment.sky.sky_material = ProceduralSkyMaterial.new()
	environment.ambient_light_source = Environment.AMBIENT_SOURCE_SKY
	var holder := WorldEnvironment.new()
	holder.environment = environment
	get_root().add_child(holder)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-20, 160, 0) # From behind the camera's far side: the panels' faces are in shade.
	sun.shadow_enabled = true
	get_root().add_child(sun)

	box(Vector3(20, 0.2, 20), Vector3(0, -1.6, 0), material(Color(0.4, 0.4, 0.4), 0.9))
	# Behind the left half: a smooth red wall. The right half has the sky behind it.
	box(Vector3(3.0, 5.0, 0.3), Vector3(-1.5, 0.8, -2.0), material(Color(0.8, 0.05, 0.05), 0.15))
	box(Vector3(2.4, 0.7, 0.05), Vector3(0.0, 0.9, 0.0), material(Color(0.7, 0.7, 0.7, 0.995), 0.9, true))
	var gloss := material(Color(0.02, 0.02, 0.02, 0.995), 0.15, true)
	gloss.metallic = 1.0
	gloss.albedo_color = Color(0.9, 0.9, 0.9, 0.995)
	box(Vector3(2.4, 0.7, 0.05), Vector3(0.0, 0.0, 0.0), gloss)

	var camera := Camera3D.new()
	get_root().add_child(camera)
	camera.position = Vector3(0, 0.45, 3.0)
	camera.fov = 45
	camera.make_current()

	var failed := false
	for traced in [false, true]:
		ProjectSettings.set_setting("rendering/raytraced_gi/enabled", traced)
		for i in 30:
			await process_frame
		var ready := 0
		while traced and ready < 60:
			await process_frame
			ready = ready + 1 if RenderingServer.is_pathtracing_ready() else 0
		var image := get_root().get_texture().get_image()
		if arg("stills", "") != "":
			image.save_png("%s/transparent_%s.png" % [arg("stills", ""), "traced" if traced else "raster"])
		for panel in [["matt", 0.9], ["glossy", 0.0]]:
			var y: float = 0.5 - (panel[1] - 0.45) / (2.0 * 3.0 * tan(deg_to_rad(22.5)))
			var left := mean(image, Vector2(0.42, y))
			var right := mean(image, Vector2(0.58, y))
			var apart := maxf(maxf(absf(left.r / right.r - 1.0), absf(left.g / right.g - 1.0)), absf(left.b / right.b - 1.0))
			failed = failed or apart > LIMIT
			print("TRANSPARENT traced=%s %s before the wall %.4f %.4f %.4f, before the sky %.4f %.4f %.4f, %.1f%% apart" % [traced, panel[0], left.r, left.g, left.b, right.r, right.g, right.b, 100.0 * apart])
	RenderingServer.get_perf_feature_counters() # Asks for the GPU's own counts, back a few frames later.
	for i in 4:
		await process_frame
	var blocks: int = RenderingServer.get_perf_feature_counters().get("rt_gi_blocks", 0)
	print("TRANSPARENT the tier lit %d blocks" % blocks)
	quit(1 if failed or blocks == 0 else 0)
