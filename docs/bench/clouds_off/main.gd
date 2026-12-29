# Part of the Berlenga fork. Licensed under the Mozilla Public License 2.0 (see COPYRIGHT.txt).
extends Node3D
# The clouds' code and the pipelines that leave it out (docs/ideas/mobile-shader-registers.md). Left of the middle is a plain
# material, right of it a shader that shows sun_visibility(). Without clouds both are lit; a projector on the sun darkens
# both; the clouds' sky map darkens the shade of the plain one. Then all go again and the first picture must be back, to
# the last bit. A pipeline that is still without the clouds' code would keep the bright picture.
#
#   godot --path docs/bench/clouds_off [--rendering-method forward_plus]
#
# --picture=<file> saves the picture without clouds, to compare two builds.

var _failed := 0


func _check(p_ok: bool, p_what: String) -> void:
	print("%s %s" % ["PASS" if p_ok else "FAIL", p_what])
	_failed += int(not p_ok)


func _flat(p_color: Color) -> ImageTexture:
	var image := Image.create_empty(64, 64, false, Image.FORMAT_RGBAF if p_color.r > 1.0 else Image.FORMAT_RGBA8)
	image.fill(p_color)
	return ImageTexture.create_from_image(image)


func _picture() -> Image:
	# (The short pipelines arrive on worker threads; until then the long one draws, which must look the same.)
	for i in 8:
		await RenderingServer.frame_post_draw
	return get_viewport().get_texture().get_image()


func _light(p_image: Image, p_x: float) -> float:
	var c := p_image.get_pixelv(Vector2i(Vector2(p_image.get_size()) * Vector2(p_x, 0.5)))
	return (c.r + c.g + c.b) / 3.0


func _ready() -> void:
	var camera := Camera3D.new()
	add_child(camera)
	camera.look_at_from_position(Vector3(0, 10, 0), Vector3.ZERO, Vector3.FORWARD)
	var sun := DirectionalLight3D.new()
	sun.shadow_enabled = true
	sun.light_energy = 0.5
	add_child(sun)
	sun.look_at_from_position(Vector3(1, 5, 1), Vector3.ZERO)
	var world := WorldEnvironment.new()
	world.environment = Environment.new()
	world.environment.background_mode = Environment.BG_SKY # (The clouds take from the sky's light, not from a flat ambient colour.)
	world.environment.sky = Sky.new()
	world.environment.sky.sky_material = ProceduralSkyMaterial.new()
	add_child(world)
	for side in [-1.0, 1.0]:
		var ground := MeshInstance3D.new()
		var plane := PlaneMesh.new()
		plane.size = Vector2(20, 40)
		ground.mesh = plane
		ground.position.x = 10.0 * side
		var material: Material = StandardMaterial3D.new()
		if side > 0.0:
			material = ShaderMaterial.new()
			material.shader = Shader.new()
			material.shader.code = "shader_type spatial;\nrender_mode unshaded;\nvarying vec3 w;\nvoid vertex() {\n\tw = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz;\n}\nvoid fragment() {\n\tALBEDO = sun_visibility(w) * 0.5;\n}\n"
		ground.material_override = material
		add_child(ground)
	var clear := await _picture()
	for arg in OS.get_cmdline_user_args():
		if arg.begins_with("--picture="):
			clear.save_png(arg.get_slice("=", 1))
	var before := RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_PIPELINE_COMPILATIONS_SPECIALIZATION)
	var plain := _light(clear, 0.25)
	var seen := _light(clear, 0.75)
	print("without clouds: plain %.3f, sun_visibility %.3f" % [plain, seen])
	_check(plain > 0.2 and seen > 0.4, "both sides are lit without clouds")

	var projected := _flat(Color(0.25, 0.25, 0.25)) # (Kept: a texture freed while the light still has it is an error.)
	sun.projector_offset = Vector2(-50, -50) # (Its rect is 100 m wide and starts there.)
	sun.light_projector = projected
	var shaded := await _picture()
	print("under a projector: plain %.3f, sun_visibility %.3f" % [_light(shaded, 0.25), _light(shaded, 0.75)])
	_check(_light(shaded, 0.25) < plain - 0.05 and _light(shaded, 0.75) < seen - 0.1, "a projector on the sun darkens both")
	var made := RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_PIPELINE_COMPILATIONS_SPECIALIZATION) - before
	print("pipelines made for it: %d" % made)
	sun.light_projector = null
	_check((await _picture()).get_data() == clear.get_data(), "without it the first picture is back")

	# The clouds' sky map: the share of the sky seen, the depth, the height; closed over the ground, open over the camera.
	var map := Image.create_empty(64, 64, false, Image.FORMAT_RGBAF)
	map.fill(Color(0.2, 1.0, 1000.0, 0.5))
	map.fill_rect(Rect2i(30, 30, 4, 4), Color(1.0, 0.0, 1000.0, 1.0))
	RenderingServer.global_shader_parameter_set("weather_cloud_sky_map", ImageTexture.create_from_image(map))
	RenderingServer.global_shader_parameter_set("weather_cloud_sky_rect", Vector4(-10, -10, 20, 0))
	shaded = await _picture()
	print("under a closed sky: plain %.3f" % _light(shaded, 0.25))
	_check(_light(shaded, 0.25) < plain - 0.02, "clouds in the sky map take the sky's light")
	RenderingServer.global_shader_parameter_set("weather_cloud_sky_rect", Vector4())
	_check((await _picture()).get_data() == clear.get_data(), "without them the first picture is back")
	print("CLOUDS_OFF %s" % ("PASS" if _failed == 0 else "FAIL"))
	get_tree().quit(int(_failed > 0))
