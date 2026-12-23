extends Node3D
# Roulette bench: what rendering/pathtracing/russian_roulette_floor does to the noise, the average and the
# trace's time (docs/ideas/first-hit-roulette.md).
#
#   godot --path docs/bench/roulette --rendering-driver vulkan -- [options]
#     --scene=grass|room   grass (default): blades over a green ground under a sun and a sky; room: a closed room lit by
#                          one lamp and a lit panel, where nearly all light is bounce light
#     --floors=A,B,...     the floors, timed and stored one after another
#     --frames=N           frames stored for each setting, 1 sample a pixel each (48)
#     --ref-frames=N       frames of 64 samples a pixel at floor 1 stored as the reference (16)
#     --bounces=N          bounces (2)
#     --out=DIR            where the linear frames go (user://)
# Then: python3 docs/bench/roulette/judge.py DIR
# lavapipe: an override.cfg with [rendering] pathtracing/use_shader_execution_reordering=false

const BLADE_SHADER := """shader_type spatial;
render_mode cull_disabled;
void fragment() {
	vec3 c = mix(vec3(0.10, 0.20, 0.04), vec3(0.34, 0.42, 0.12), 1.0 - UV.y);
	ALBEDO = c;
	ROUGHNESS = 0.6;
	BACKLIGHT = ALBEDO * 0.5;
}
"""
const WARM_FRAMES := 12 # Left out after a switch: the first frames may still draw the setting before.

var args := {}
var floors: PackedStringArray
var frames := 48
var ref_frames := 16
var out := "user://"
var environment := Environment.new()


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		var kv: PackedStringArray = a.trim_prefix("--").split("=", true, 1)
		args[kv[0]] = kv[1] if kv.size() > 1 else ""
	frames = int(args.get("frames", "48"))
	ref_frames = int(args.get("ref-frames", "16"))
	out = args.get("out", out)
	floors = args.get("floors", "1,0.6,0.3,0.05").split(",")
	var viewport := get_viewport()
	viewport.use_hdr_2d = true
	RenderingServer.viewport_set_measure_render_time(viewport.get_viewport_rid(), true)
	environment.tonemap_mode = Environment.TONE_MAPPER_LINEAR
	environment.pathtracing_enabled = true
	environment.pathtracing_max_bounces = int(args.get("bounces", "2"))
	var world := WorldEnvironment.new()
	world.environment = environment
	add_child(world)
	if args.get("scene", "grass") == "room":
		_room()
	else:
		_grass()
	_run()


func _material(p_color: Color) -> StandardMaterial3D:
	var material := StandardMaterial3D.new()
	material.albedo_color = p_color
	return material


func _box(p_size: Vector3, p_position: Vector3, p_material: Material) -> void:
	var instance := MeshInstance3D.new()
	var mesh := BoxMesh.new()
	mesh.size = p_size
	instance.mesh = mesh
	instance.material_override = p_material
	instance.position = p_position
	add_child(instance)


func _camera(p_position: Vector3, p_target: Vector3) -> void:
	var camera := Camera3D.new()
	camera.position = p_position
	add_child(camera)
	camera.look_at(p_target)


func _grass() -> void:
	environment.background_mode = Environment.BG_SKY
	var sky := Sky.new()
	sky.sky_material = ProceduralSkyMaterial.new()
	environment.sky = sky
	environment.ambient_light_source = Environment.AMBIENT_SOURCE_SKY
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-38, -50, 0)
	sun.light_energy = 3.0
	sun.shadow_enabled = true
	add_child(sun)
	_box(Vector3(40, 0.2, 40), Vector3(0, -0.1, 0), _material(Color(0.16, 0.13, 0.08)))
	var shader := Shader.new()
	shader.code = BLADE_SHADER
	var blade := ShaderMaterial.new()
	blade.shader = shader
	var multimesh := MultiMesh.new()
	multimesh.transform_format = MultiMesh.TRANSFORM_3D
	var quad := QuadMesh.new()
	quad.size = Vector2(0.05, 0.7)
	quad.center_offset = Vector3(0, 0.35, 0)
	multimesh.mesh = quad
	multimesh.instance_count = 12000
	var random := RandomNumberGenerator.new()
	random.seed = 7
	for i in multimesh.instance_count:
		var tilt := Basis.from_euler(Vector3(random.randf_range(-0.5, 0.5), random.randf() * TAU, 0))
		multimesh.set_instance_transform(i, Transform3D(tilt, Vector3(random.randf_range(-5, 5), 0, random.randf_range(-6, 3))))
	var field := MultiMeshInstance3D.new()
	field.multimesh = multimesh
	field.material_override = blade
	add_child(field)
	_camera(Vector3(0, 1.1, 4.2), Vector3(0, 0.3, 0))


func _room() -> void:
	environment.background_mode = Environment.BG_COLOR
	environment.background_color = Color.BLACK
	environment.ambient_light_source = Environment.AMBIENT_SOURCE_DISABLED
	var wall := _material(Color(0.6, 0.58, 0.52))
	_box(Vector3(6, 0.2, 6), Vector3(0, -0.1, 0), _material(Color(0.25, 0.18, 0.12)))
	_box(Vector3(6, 0.2, 6), Vector3(0, 3.1, 0), wall)
	_box(Vector3(6, 3, 0.2), Vector3(0, 1.5, -3), wall)
	_box(Vector3(6, 3, 0.2), Vector3(0, 1.5, 3), wall)
	_box(Vector3(0.2, 3, 6), Vector3(-3, 1.5, 0), _material(Color(0.55, 0.08, 0.06)))
	_box(Vector3(0.2, 3, 6), Vector3(3, 1.5, 0), _material(Color(0.08, 0.35, 0.10)))
	_box(Vector3(1, 1.4, 1), Vector3(-1.1, 0.7, -1.2), wall)
	var steel := _material(Color(0.8, 0.8, 0.8))
	steel.metallic = 1.0
	steel.roughness = 0.25
	_box(Vector3(0.9, 0.9, 0.9), Vector3(1.2, 0.45, -0.6), steel)
	var lit := _material(Color(0.5, 0.5, 0.5))
	lit.emission_enabled = true
	lit.emission = Color(1.0, 0.8, 0.5)
	lit.emission_energy_multiplier = 4.0
	_box(Vector3(1.2, 0.4, 0.05), Vector3(1.4, 2.2, -2.87), lit)
	# Behind a screen, so most of the room sees only what it bounces.
	var lamp := OmniLight3D.new()
	lamp.position = Vector3(-2.3, 2.6, -2.4)
	lamp.omni_range = 9.0
	lamp.light_energy = 6.0
	lamp.shadow_enabled = true
	add_child(lamp)
	_box(Vector3(1.6, 0.05, 1.2), Vector3(-2.1, 2.3, -2.3), wall)
	_camera(Vector3(0, 1.5, 2.7), Vector3(0, 1.2, -1))


func _store(p_name: String, p_frames: int) -> void:
	for i in WARM_FRAMES:
		await RenderingServer.frame_post_draw
	var file := FileAccess.open(out.path_join(p_name + ".rgbah"), FileAccess.WRITE)
	var viewport := get_viewport()
	var gpu := 0.0
	for i in p_frames:
		await RenderingServer.frame_post_draw
		var image := viewport.get_texture().get_image()
		image.convert(Image.FORMAT_RGBAH)
		file.store_buffer(image.get_data())
		gpu += RenderingServer.viewport_get_measured_render_time_gpu(viewport.get_viewport_rid())
	print("ROULETTE %s size=%dx%d frames=%d gpu_ms=%.2f" % [p_name, viewport.size.x, viewport.size.y, p_frames, gpu / p_frames])


func _run() -> void:
	ProjectSettings.set_setting("rendering/pathtracing/russian_roulette_floor", 1.0)
	environment.pathtracing_samples_per_pixel = 1
	for i in 30:
		await RenderingServer.frame_post_draw
	environment.pathtracing_samples_per_pixel = 64
	await _store("reference", ref_frames)
	environment.pathtracing_samples_per_pixel = 1
	for f in floors:
		ProjectSettings.set_setting("rendering/pathtracing/russian_roulette_floor", float(f))
		await _store("floor_" + f, frames)
	get_tree().quit()
