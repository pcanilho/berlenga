extends Node3D

# Every material feature, light option and color step in one still each, for tools/mobile_smoke_compare.py to set the
# Mobile renderer against Forward+:
#
# --rendering-method mobile|forward_plus -- --out=PREFIX [--shots=a,b]
#
# Four balls and a box: a smooth paint, a gold, a matte paint, a steel and a blue paint, under a sun, a lamp and a spot
# light with shadows. Mesh detail levels are off: Forward+ picks a coarser one sooner, since it fades the triangles that
# go, and per-vertex shading shows it.
#
# "clouds" stands in for WeatherMap3D: a cloud shadow map of 4 m round the balls on the sun, and past it the cloud sky map
# of 16 m with a deck that thickens toward one side, at 3 m up.

const FRAMES := 20 # Frames per shot: shadows and the sky settle in a few.
const SHOTS := [
	"base", "aniso", "rim", "backlight", "coat", "normal", "height", "detail", "burley", "wrap", "toon", "triplanar",
	"ao", "emission", "vertex_lit", "transmit", "skin", "soft", "area", "projector", "sun_projector", "decal", "proximity",
	"clouds", "refraction", "alpha", "hash", "shadow_only", "fog", "height_fog", "adjust", "agx", "glow",
	"blur", "blur_skin", "blur_msaa", "blur_screen", "blur_fog",
]

var shots: Array = SHOTS
var index := -1
var frame := 0
var out := ""

var env := Environment.new()
var sun := DirectionalLight3D.new()
var lamp := OmniLight3D.new()
var spot := SpotLight3D.new()
var area := AreaLight3D.new()
var decal := Decal.new()
var bodies: Array[MeshInstance3D] = []
var bumps: ImageTexture
var checker: ImageTexture
var waves: ImageTexture
var cloud_shadow: ImageTexture
var cloud_sky: ImageTexture


func _ready() -> void:
	for arg in OS.get_cmdline_user_args():
		if arg.begins_with("--out="):
			out = arg.trim_prefix("--out=")
		elif arg.begins_with("--shots="):
			shots = Array(arg.trim_prefix("--shots=").split(","))
	get_viewport().mesh_lod_threshold = 0.0

	bumps = _texture(func(x: int, y: int) -> Color:
		var n := Vector3(sin(x * 0.4) * 0.5, cos(y * 0.4) * 0.5, 1.0).normalized() * 0.5 + Vector3.ONE * 0.5
		return Color(n.x, n.y, n.z))
	checker = _texture(func(x: int, y: int) -> Color:
		return Color(0.9, 0.2, 0.1) if (x / 16 + y / 16) % 2 == 0 else Color(0.1, 0.5, 0.9))
	waves = _texture(func(x: int, y: int) -> Color:
		var v := sin(x * 0.3) * cos(y * 0.3) * 0.5 + 0.5
		return Color(v, v, v, v))

	# As WeatherMap3D stores them: the shadow's transmission with the mark 254 in alpha; the clear sky's share, the optical
	# depth, the height and the transmission straight up.
	var shadow_map := Image.create(128, 128, false, Image.FORMAT_RGBA8)
	for y in 128:
		for x in 128:
			var v := 0.45 + 0.35 * sin(x * 0.175) * cos(y * 0.175)
			shadow_map.set_pixel(x, y, Color(v, v, v, 254.5 / 255.0)) # set_pixel() rounds down.
	cloud_shadow = ImageTexture.create_from_image(shadow_map)
	var sky_map := Image.create(64, 64, true, Image.FORMAT_RGBAF)
	for y in 64:
		for x in 64:
			var tau := 0.4 * x
			sky_map.set_pixel(x, y, Color(1.0 / (1.0 + 0.05 * tau), tau, 3.0, 1.0 / (1.0 + 0.1125 * tau)))
	sky_map.generate_mipmaps()
	cloud_sky = ImageTexture.create_from_image(sky_map)

	var camera := Camera3D.new()
	camera.fov = 50.0
	add_child(camera)
	camera.look_at_from_position(Vector3(0.0, 1.6, 4.6), Vector3(0.0, 0.45, 0.0))

	env.sky = Sky.new()
	env.sky.sky_material = ProceduralSkyMaterial.new()
	env.background_mode = Environment.BG_SKY
	env.fog_density = 0.12
	env.fog_height = 0.6
	env.fog_sun_scatter = 0.5
	env.adjustment_brightness = 1.1
	env.adjustment_contrast = 1.2
	env.adjustment_saturation = 1.4
	env.glow_blend_mode = Environment.GLOW_BLEND_MODE_SOFTLIGHT
	var world := WorldEnvironment.new()
	world.environment = env
	add_child(world)

	sun.rotation_degrees = Vector3(-45.0, -35.0, 0.0)
	lamp.position = Vector3(-1.5, 1.6, 1.4)
	lamp.omni_range = 6.0
	lamp.light_color = Color(1.0, 0.6, 0.3)
	lamp.light_energy = 2.0
	spot.spot_range = 8.0
	spot.light_color = Color(0.4, 0.7, 1.0)
	spot.light_energy = 4.0
	area.position = Vector3(0.0, 1.8, 2.2)
	area.rotation_degrees = Vector3(-50.0, 0.0, 0.0)
	area.light_energy = 6.0
	for light: Light3D in [sun, lamp, spot, area]:
		light.shadow_enabled = light != area
		add_child(light)
	spot.look_at_from_position(Vector3(1.8, 2.4, 1.6), Vector3(0.8, 0.0, 0.0))

	var ground := MeshInstance3D.new()
	ground.mesh = PlaneMesh.new()
	ground.mesh.size = Vector2(12.0, 12.0)
	ground.material_override = StandardMaterial3D.new()
	ground.material_override.albedo_color = Color(0.6, 0.6, 0.6)
	add_child(ground)
	for i in 5:
		var body := MeshInstance3D.new()
		body.mesh = SphereMesh.new() if i < 4 else BoxMesh.new()
		body.position = Vector3(i - 2.0, 0.5, 0.0)
		add_child(body)
		bodies.append(body)

	decal.size = Vector3(3.0, 2.0, 3.0)
	decal.position = Vector3(-0.2, 0.5, 0.8)
	decal.texture_albedo = checker
	decal.texture_normal = bumps
	decal.texture_orm = waves
	decal.texture_emission = waves
	decal.emission_energy = 0.5
	add_child(decal)


func _texture(p_color: Callable) -> ImageTexture:
	var image := Image.create(128, 128, true, Image.FORMAT_RGBA8)
	for y in 128:
		for x in 128:
			image.set_pixel(x, y, p_color.call(x, y))
	image.generate_mipmaps()
	return ImageTexture.create_from_image(image)


func _set_shot(p_shot: String) -> void:
	sun.visible = p_shot not in ["area", "projector"]
	lamp.visible = p_shot not in ["area", "sun_projector"]
	spot.visible = lamp.visible
	area.visible = p_shot == "area"
	decal.visible = p_shot == "decal"
	spot.light_projector = checker if p_shot == "projector" else null
	sun.light_projector = null
	if p_shot == "sun_projector":
		sun.light_projector = checker
	elif p_shot == "clouds":
		sun.light_projector = cloud_shadow
	var width := 4.0
	sun.projector_size = Vector2(width, width)
	sun.projector_offset = Vector2(-width, -width) * 0.5
	RenderingServer.global_shader_parameter_set("weather_cloud_sky_map", cloud_sky)
	RenderingServer.global_shader_parameter_set("weather_cloud_sky_rect", Vector4(-8.0, -8.0, 16.0 if p_shot == "clouds" else 0.0, 0.0))
	var soft := p_shot == "soft"
	sun.light_angular_distance = 2.0 if soft else 0.0
	lamp.light_size = 0.3 if soft else 0.0
	spot.light_size = 0.3 if soft else 0.0

	env.fog_enabled = p_shot in ["fog", "height_fog", "blur_fog"]
	get_viewport().msaa_3d = Viewport.MSAA_4X if p_shot == "blur_msaa" else Viewport.MSAA_DISABLED
	env.fog_height_density = 1.2 if p_shot == "height_fog" else 0.0
	env.adjustment_enabled = p_shot == "adjust"
	env.glow_enabled = p_shot == "glow"
	env.tonemap_mode = Environment.TONE_MAPPER_AGX if p_shot == "agx" else Environment.TONE_MAPPER_LINEAR

	for i in bodies.size():
		bodies[i].material_override = _material(p_shot, i)


func _material(p_shot: String, p_index: int) -> StandardMaterial3D:
	var m := StandardMaterial3D.new()
	m.albedo_color = [Color(0.8, 0.3, 0.2), Color(0.8, 0.7, 0.3), Color(0.3, 0.7, 0.4), Color(0.8, 0.8, 0.8), Color(0.4, 0.4, 0.8)][p_index]
	m.metallic = [0.0, 1.0, 0.0, 1.0, 0.0][p_index]
	m.roughness = [0.2, 0.3, 0.8, 0.6, 0.5][p_index]
	match p_shot:
		"aniso":
			m.anisotropy_enabled = true
			m.anisotropy = 0.8 if p_index % 2 == 0 else -0.8
		"rim":
			m.rim_enabled = true
			m.rim_tint = 0.3
		"backlight":
			m.backlight_enabled = true
			m.backlight = Color(0.6, 0.3, 0.2)
		"coat":
			m.clearcoat_enabled = true
			m.clearcoat_roughness = 0.1 * p_index
		"normal":
			m.normal_enabled = true
			m.normal_texture = bumps
		"height":
			m.heightmap_enabled = true
			m.heightmap_texture = waves
			m.heightmap_scale = 8.0
		"detail":
			m.detail_enabled = true
			m.detail_albedo = checker
			m.detail_mask = waves
			m.detail_normal = bumps
		"burley":
			m.diffuse_mode = BaseMaterial3D.DIFFUSE_BURLEY
		"wrap":
			m.diffuse_mode = BaseMaterial3D.DIFFUSE_LAMBERT_WRAP
		"toon":
			m.diffuse_mode = BaseMaterial3D.DIFFUSE_TOON
			m.specular_mode = BaseMaterial3D.SPECULAR_TOON
		"triplanar":
			m.uv1_triplanar = true
			m.albedo_texture = checker
			m.normal_enabled = true
			m.normal_texture = bumps
		"ao":
			m.ao_enabled = true
			m.ao_texture = waves
			m.ao_light_affect = 0.7
		"emission":
			m.emission_enabled = true
			m.emission = m.albedo_color
			m.emission_energy_multiplier = 2.0
			m.emission_texture = waves
		"vertex_lit":
			m.shading_mode = BaseMaterial3D.SHADING_MODE_PER_VERTEX
		"transmit", "skin":
			# Deep enough for the sun behind the balls to reach the side that faces the camera.
			m.metallic = 0.0
			m.subsurf_scatter_enabled = true
			m.subsurf_scatter_strength = 0.5
			m.subsurf_scatter_skin_mode = p_shot == "skin"
			m.subsurf_scatter_transmittance_enabled = true
			m.subsurf_scatter_transmittance_color = Color(1.0, 0.3, 0.2)
			m.subsurf_scatter_transmittance_depth = 4.0
			m.subsurf_scatter_transmittance_boost = 0.3
		"blur", "blur_skin", "blur_msaa", "blur_screen", "blur_fog":
			# Checks whose edges the light under the surface softens. The last ball stays sharp; "blur_screen" makes it a
			# lens, which reads the picture before the see-through surfaces are drawn.
			m.metallic = 0.0
			m.albedo_color = Color.WHITE
			m.albedo_texture = checker
			m.subsurf_scatter_enabled = p_index != 3
			m.subsurf_scatter_strength = 1.0
			m.subsurf_scatter_skin_mode = p_shot == "blur_skin"
			if p_index == 3 and p_shot == "blur_screen":
				m.refraction_enabled = true
				m.refraction_scale = 0.2
				m.albedo_color.a = 0.3
		"proximity":
			m.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
			m.proximity_fade_enabled = true
			m.proximity_fade_distance = 0.5
		"refraction":
			m.refraction_enabled = true
			m.refraction_scale = 0.2
			m.albedo_color.a = 0.3
		"alpha":
			m.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
			m.albedo_color.a = 0.4
		"hash":
			m.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA_HASH
			m.albedo_color.a = 0.5
		"shadow_only":
			m.shadow_to_opacity = true
	return m


func _process(_delta: float) -> void:
	if frame % FRAMES == 0:
		if index >= 0:
			get_viewport().get_texture().get_image().save_png("%s_%s.png" % [out, shots[index]])
		index += 1
		if index >= shots.size():
			print("MATERIALS done shots=%d" % shots.size())
			get_tree().quit()
			return
		_set_shot(shots[index])
	frame += 1
