extends Node3D
# The scree as the terrain material draws it in the engine, on one slope of nothing else (no pages): a picture from each
# version of the engine shows whether a change to the stones reaches them the same way in both renderers.
#   godot --path docs/bench/scree_march --rendering-driver vulkan -- --out=FILE.png [--pathtraced] [--dist=3] [--size=640x360] [--frames=20]
const HEIGHT := 100.0 # over the beaches
var args := {}
var frames := 0


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		args[a.get_slice("=", 0).trim_prefix("--")] = a.get_slice("=", 1)
	var size: String = args.get("size", "640x360")
	get_window().size = Vector2i(int(size.get_slice("x", 0)), int(size.get_slice("x", 1)))
	# The generator's result as the material reads it: talus (z) everywhere, no rock, no water.
	var geology := Image.create_empty(4, 4, false, Image.FORMAT_RGBAF)
	geology.fill(Color(0.0, 0.0, 1.0, 0.0))
	RenderingServer.global_shader_parameter_set("terrain_geology_map", ImageTexture.create_from_image(geology))
	RenderingServer.global_shader_parameter_set("terrain_geology_rect", Vector4(-100, -100, 200, 200))
	var ground := MeshInstance3D.new()
	var plane := PlaneMesh.new()
	plane.size = Vector2(60, 60)
	ground.mesh = plane
	ground.rotation_degrees.x = 32.0 # talus at rest
	ground.position.y = HEIGHT
	ground.material_override = TerrainMaterial3D.new()
	add_child(ground)

	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color(0.5, 0.6, 0.75)
	env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.ambient_light_color = Color(0.5, 0.6, 0.75)
	env.pathtracing_enabled = args.has("pathtraced")
	env.pathtracing_samples_per_pixel = 4
	env.pathtracing_max_bounces = 2
	var world := WorldEnvironment.new()
	world.environment = env
	add_child(world)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-35, -60, 0)
	sun.light_energy = 2.0
	add_child(sun)
	var cam := Camera3D.new()
	add_child(cam)
	cam.look_at_from_position(Vector3(0.0, 0.5, 0.75).normalized() * float(args.get("dist", "3")) + Vector3(0, HEIGHT, 0), Vector3(0, HEIGHT, 0))


func _process(_delta: float) -> void:
	frames += 1
	if frames == int(args.get("frames", "20")):
		var image := get_viewport().get_texture().get_image()
		image.save_png(args.get("out", "user://slope.png"))
		get_tree().quit()
