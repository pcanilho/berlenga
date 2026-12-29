extends Node3D
# Light scattered inside water, path traced: how close a limit on a path's scattering events comes to the whole walk, and what
# it saves. A channel 4 m deep with boulders, banks and a rippled surface, seen from in it and from the bank.
#
#   [BERLENGA_MEDIUM_MAX_SCATTER=N] godot --path docs/bench/water_scatter --rendering-driver vulkan --fixed-fps 30 -- [options]
#   --view=under|bank  the camera (under)
#   --murk=K           the water's extinction, times the clear sea's (1)
#   --g=G              how strongly it scatters forward (0.9)
#   --own=1            the water as a shader of its own (ABSORPTION, SCATTERING), as the river and the sea are
#   --bounces=N        surface bounces (3, the default of Environment), --segments=N  rendering/pathtracing/transmission_bounces (4)
#   --frames=N         frames averaged (32) of --spp=N samples (4)
#   --caustics=1       the sun's caustics on the bed (off by default), --cache=1  the radiance cache (off)
#   --cache-under-caustics=0  the cache answers no hit that caustics light (rendering/pathtracing/radiance_cache_under_caustics)
#   --settle=N         frames before the first one counted (12)
#   --out=FILE         the average and each value's variance between frames, raw 32 bit floats, RGB (water_scatter.bin)
# BERLENGA_MEDIUM_MAX_SCATTER: rendering/pathtracing/medium_max_scatter_events for this launch, -1 is no limit. A reference is
# no limit with --bounces=8 --segments=8. compare.py holds one output against another. BERLENGA_PT_LEAF_COUNT=N prints the
# points lit in water (RT_PATH_COUNT).

const OWN := "shader_type spatial;
uniform sampler2D ripples : hint_normal, repeat_enable;
uniform vec3 absorption;
uniform vec3 scattering;
uniform float anisotropy;
void fragment() {
	ALBEDO = vec3(1.0);
	ROUGHNESS = 0.0;
	TRANSMISSION = 1.0;
	IOR = 1.333;
	NORMAL_MAP = texture(ripples, UV * vec2(6.4, 24.8)).xyz;
	ABSORPTION = absorption;
	SCATTERING = scattering;
	SCATTERING_ANISOTROPY = anisotropy;
}"

var view := "under"
var own := false
var murk := 1.0
var g := 0.9
var bounces := 3
var segments := 4
var frames := 32
var spp := 4
var out := "water_scatter.bin"
var settle := 12
var caustics := false
var cache := false


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		var kv := a.trim_prefix("--").split("=", true, 1)
		match kv[0]:
			"view": view = kv[1]
			"murk": murk = float(kv[1])
			"g": g = float(kv[1])
			"own": own = kv[1] == "1"
			"bounces": bounces = int(kv[1])
			"segments": segments = int(kv[1])
			"frames": frames = int(kv[1])
			"spp": spp = int(kv[1])
			"out": out = kv[1]
			"settle": settle = int(kv[1])
			"caustics": caustics = kv[1] == "1"
			"cache": cache = kv[1] == "1"
			"cache-under-caustics": ProjectSettings.set_setting("rendering/pathtracing/radiance_cache_under_caustics", kv[1] == "1")
	ProjectSettings.set_setting("rendering/pathtracing/transmission_bounces", segments)
	ProjectSettings.set_setting("rendering/pathtracing/radiance_cache", cache)
	ProjectSettings.set_setting("rendering/pathtracing/caustics", caustics)
	var env := Environment.new()
	env.background_mode = Environment.BG_SKY
	env.sky = Sky.new()
	env.sky.sky_material = ProceduralSkyMaterial.new()
	env.tonemap_mode = Environment.TONE_MAPPER_LINEAR
	env.pathtracing_enabled = true
	env.pathtracing_samples_per_pixel = spp
	env.pathtracing_max_bounces = bounces
	env.pathtracing_denoiser = RenderingServer.PT_DENOISER_NONE
	var world := WorldEnvironment.new()
	world.environment = env
	add_child(world)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-50, 40, 0)
	sun.light_energy = 1.0
	sun.shadow_enabled = true
	add_child(sun)
	var camera := Camera3D.new()
	camera.fov = 70
	add_child(camera)
	if view == "bank":
		camera.look_at_from_position(Vector3(8.5, 2.2, 6), Vector3(0, -1.0, -2))
	else:
		camera.look_at_from_position(Vector3(1.0, -2.3, 9), Vector3(-0.5, -1.9, 0))
	var bed := Color(0.42, 0.38, 0.32)
	_box(Vector3(0, -4.5, 0), Vector3(16, 1, 60), bed)
	_box(Vector3(-13, -2, 0), Vector3(12, 5, 60), bed)
	_box(Vector3(13, -2, 0), Vector3(12, 5, 60), bed)
	_box(Vector3(0, -2, -32), Vector3(40, 5, 4), bed)
	_box(Vector3(0, -2, 32), Vector3(40, 5, 4), bed)
	var random := RandomNumberGenerator.new()
	random.seed = 5
	for i in 14:
		var rock := SphereMesh.new()
		rock.radius = random.randf_range(0.4, 1.3)
		rock.height = rock.radius * 1.5
		_mesh(rock, Vector3(random.randf_range(-6, 6), -3.9, random.randf_range(-16, 5)), Color(0.3, 0.3, 0.3))
	_box(Vector3(-2.5, -0.6, 1), Vector3(1.2, 1.6, 4), Color(0.45, 0.3, 0.18)) # a boat's hull in the light
	# The clear sea's extinction (docs/ideas/water.md, "Scattering past the cap") as a colour over a metre. A StandardMaterial3D
	# scatters more of it than the sea does, which --own=1 has right.
	var sigma_t := Vector3(0.294, 0.160, 0.150) * murk
	var water := StandardMaterial3D.new()
	water.roughness = 0.0
	water.transmission_enabled = true
	water.transmission_thin_walled = false
	water.transmission_ior = 1.333
	water.transmission_attenuation_color = Color(exp(-sigma_t.x), exp(-sigma_t.y), exp(-sigma_t.z)).linear_to_srgb()
	water.transmission_attenuation_distance = 1.0
	water.transmission_scatter_strength = 1.0
	water.transmission_scatter_color = Color(0.09, 0.27, 0.45).linear_to_srgb()
	water.transmission_scatter_anisotropy = g
	var noise := FastNoiseLite.new()
	noise.seed = 3
	noise.frequency = 0.02
	noise.fractal_octaves = 2
	var ripples := noise.get_seamless_image(256, 256)
	ripples.bump_map_to_normal_map(2.0)
	water.normal_enabled = true
	water.normal_texture = ImageTexture.create_from_image(ripples)
	water.uv1_triplanar = true
	water.uv1_world_triplanar = true
	water.uv1_scale = Vector3(0.4, 0.4, 0.4)
	var surface := PlaneMesh.new()
	surface.size = Vector2(16, 62)
	var instance := MeshInstance3D.new()
	instance.mesh = surface
	instance.material_override = water
	if own:
		var shader := ShaderMaterial.new()
		shader.shader = Shader.new()
		shader.shader.code = OWN
		shader.set_shader_parameter("ripples", water.normal_texture)
		shader.set_shader_parameter("absorption", Vector3(0.202, 0.058, 0.026) * murk)
		shader.set_shader_parameter("scattering", Vector3(0.092, 0.102, 0.124) * murk)
		shader.set_shader_parameter("anisotropy", g)
		instance.material_override = shader
	add_child(instance)
	_run()


func _box(p_at: Vector3, p_size: Vector3, p_color: Color) -> void:
	var mesh := BoxMesh.new()
	mesh.size = p_size
	_mesh(mesh, p_at, p_color)


func _mesh(p_mesh: PrimitiveMesh, p_at: Vector3, p_color: Color) -> void:
	var material := StandardMaterial3D.new()
	material.albedo_color = p_color
	material.roughness = 0.9
	p_mesh.material = material
	var instance := MeshInstance3D.new()
	instance.mesh = p_mesh
	instance.position = p_at
	add_child(instance)


func _run() -> void:
	get_viewport().use_hdr_2d = true # the picture in linear half floats
	for i in settle:
		await RenderingServer.frame_post_draw
	var sum := PackedFloat32Array()
	var squares := PackedFloat32Array()
	var size := Vector2i.ZERO
	var spent := 0
	for i in frames:
		var begin := Time.get_ticks_usec()
		await RenderingServer.frame_post_draw
		var image := get_viewport().get_texture().get_image()
		spent += Time.get_ticks_usec() - begin
		size = image.get_size()
		image.convert(Image.FORMAT_RGBF)
		var data := image.get_data().to_float32_array()
		if sum.is_empty():
			sum.resize(data.size())
			squares.resize(data.size())
		for k in data.size():
			sum[k] += data[k] / frames
			squares[k] += data[k] * data[k] / frames
	for k in sum.size():
		squares[k] = maxf(squares[k] - sum[k] * sum[k], 0.0)
	var file := FileAccess.open(out, FileAccess.WRITE)
	file.store_32(size.x)
	file.store_32(size.y)
	file.store_32(frames)
	file.store_buffer(sum.to_byte_array())
	file.store_buffer(squares.to_byte_array())
	var mean := 0.0
	for v in sum:
		mean += v / sum.size()
	print("WATER_SCATTER %s, %d frames of %d samples: mean %.6f, %.0f ms a frame" % [view, frames, spp, mean, spent / 1000.0 / frames])
	get_tree().quit()
