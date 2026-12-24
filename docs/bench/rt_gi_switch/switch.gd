extends SceneTree
# The ray traced GI tier while a new shader variant builds. A closed room lit by one lamp: the raster ambient fills it
# with sky light that the gathered light keeps out, so a frame that falls back to it shows. Once the light has settled, a
# small object brings a feature no material had (subsurface scattering), which asks for another variant.
#   berlenga --path docs/bench/rt_gi_switch --script switch.gd [-- --frames=200] [--stills=DIR]
# Run it twice: the second launch starts from the materials and shaders the first one recorded, which takes another path.
# Prints the room's light before and the brightest and darkest frame after, and exits with 1 when one is over 5% away.

const SETTLE := 200
const LIMIT := 0.05

func arg(p_name: String, p_default: String) -> String:
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--%s=" % p_name):
			return a.get_slice("=", 1)
	return p_default

func box(p_world: Node3D, p_size: Vector3, p_position: Vector3, p_material: Material) -> void:
	var mesh := BoxMesh.new()
	mesh.size = p_size
	var instance := MeshInstance3D.new()
	instance.mesh = mesh
	instance.material_override = p_material
	instance.position = p_position
	p_world.add_child(instance)

func light(p_image: Image) -> float:
	var small := p_image.duplicate() as Image
	small.convert(Image.FORMAT_RGBF)
	small.srgb_to_linear()
	small.resize(1, 1, Image.INTERPOLATE_TRILINEAR)
	return small.get_pixel(0, 0).get_luminance()

func _initialize() -> void:
	var world := Node3D.new()
	get_root().add_child(world)
	var environment := Environment.new()
	environment.background_mode = Environment.BG_SKY
	environment.sky = Sky.new()
	environment.sky.sky_material = ProceduralSkyMaterial.new()
	environment.ambient_light_source = Environment.AMBIENT_SOURCE_SKY
	var holder := WorldEnvironment.new()
	holder.environment = environment
	world.add_child(holder)

	var wall := StandardMaterial3D.new()
	wall.albedo_color = Color(0.6, 0.6, 0.6)
	for axis in 3:
		for side in [-1.0, 1.0]:
			var size := Vector3(6.4, 6.4, 6.4)
			size[axis] = 0.2
			var position := Vector3.ZERO
			position[axis] = side * 3.1
			box(world, size, position, wall)
	box(world, Vector3(1.4, 2.0, 1.4), Vector3(-0.8, -2.0, -0.8), wall)
	# A material with a hit group of its own, which the first frames have to register and build.
	var shader := Shader.new()
	shader.code = "shader_type spatial;\nvoid fragment() { ALBEDO = vec3(0.5, 0.4, 0.3) + 0.1 * sin(UV.x * 40.0); ROUGHNESS = 0.8; }"
	var own := ShaderMaterial.new()
	own.shader = shader
	box(world, Vector3(0.6, 0.6, 0.6), Vector3(1.6, -2.7, -1.6), own)
	var lamp := OmniLight3D.new()
	lamp.position = Vector3(1.0, 1.5, 0.5)
	lamp.omni_range = 8.0
	lamp.light_energy = 0.5
	lamp.shadow_enabled = true
	world.add_child(lamp)
	var camera := Camera3D.new()
	world.add_child(camera)
	camera.position = Vector3(2.2, 0.4, 2.6)
	camera.look_at(Vector3(-0.6, -1.0, -0.8))
	camera.make_current()

	var stills := arg("stills", "")
	var frames := int(arg("frames", "200"))
	var ready := 0
	while ready < SETTLE:
		await process_frame
		ready = ready + 1 if RenderingServer.is_pathtracing_ready() else 0
	var before := light(get_root().get_texture().get_image())

	var skin := StandardMaterial3D.new()
	skin.subsurf_scatter_enabled = true
	skin.subsurf_scatter_strength = 0.5
	box(world, Vector3(0.05, 0.05, 0.05), Vector3(1.0, -2.9, -2.0), skin)
	var low := INF
	var high := 0.0
	var built := false # The variant was missing, then came.
	var missing := 0
	var after := 0
	while after < frames:
		await process_frame
		if not RenderingServer.is_pathtracing_ready():
			missing += 1
		elif missing > 0:
			built = true
		after += 1 if built or missing == 0 else 0
		var image := get_root().get_texture().get_image()
		var value := light(image)
		if stills != "" and (value < low or value > high):
			image.save_png(stills.path_join("light_%.4f.png" % value))
		low = minf(low, value)
		high = maxf(high, value)
	var steady := low > before * (1.0 - LIMIT) and high < before * (1.0 + LIMIT)
	print("RT_GI_SWITCH before %.4f, after %.4f to %.4f, %d frames without the variant: %s" % [before, low, high, missing, "steady" if steady else "JUMPED"])
	if not built:
		print("RT_GI_SWITCH no variant was built: nothing tested")
	# The gathered light must be the one that settled: the raster ambient would be just as steady.
	ProjectSettings.set_setting("rendering/raytraced_gi/enabled", false)
	for i in 4:
		await process_frame
	var ambient := light(get_root().get_texture().get_image())
	var gathered := before < ambient * (1.0 - LIMIT)
	print("RT_GI_SWITCH raster ambient %.4f: %s" % [ambient, "the light was gathered" if gathered else "NEVER GATHERED"])
	quit(0 if steady and built and gathered else 1)
