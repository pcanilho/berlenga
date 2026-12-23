# Many instances bench (docs/ideas/path-tracing-cpu-passes.md): a field of thousands of small MultiMeshes, path traced,
# so the render thread's cost per instance shows. Read it with BERLENGA_FRAME_CPU_STATS=20 (FRAME_CPU_PASSES).
#
#   BERLENGA_FRAME_CPU_STATS=20 godot --path docs/bench/many_instances --rendering-driver vulkan --fixed-fps 30 -- [arguments]
#     --count=N    MultiMeshes, 4 cards each (default 20000)
#     --wind=P     percent of them whose vertex() sways with TIME, resting far off (default 20)
#     --raster     raster instead of path traced
#     --frames=N   frames before the still (default 120)
#     --out=PATH   still path (default user://many_instances.png)
extends Node3D

const WIND := "shader_type spatial;
render_mode cull_disabled, rt_vertex_far_rest;
void vertex() {
	VERTEX.x += sin(TIME * 2.0 + NODE_POSITION_WORLD.x) * 0.2 * UV.y;
}
void fragment() {
	ALBEDO = vec3(0.2, 0.5, 0.1);
}
"

var _args := {}
var _frame := 0


func _arg(name: String, fallback: String) -> String:
	return _args.get(name, fallback)


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		var parts := a.trim_prefix("--").split("=", true, 1)
		_args[parts[0]] = parts[1] if parts.size() > 1 else "1"
	var count := int(_arg("count", "20000"))
	var wind := int(_arg("wind", "20"))
	var environment := Environment.new()
	environment.background_mode = Environment.BG_COLOR
	environment.background_color = Color(0.5, 0.6, 0.8)
	environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	environment.ambient_light_color = Color.WHITE
	if not _args.has("raster"):
		environment.pathtracing_enabled = true
		environment.pathtracing_samples_per_pixel = 1
		environment.pathtracing_max_bounces = 1
	var world := WorldEnvironment.new()
	world.environment = environment
	add_child(world)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-50, 30, 0)
	sun.shadow_enabled = true
	add_child(sun)
	var side := ceili(sqrt(float(count)))
	var camera := Camera3D.new()
	camera.position = Vector3(0, 6, side * 0.25)
	camera.rotation_degrees = Vector3(-15, 0, 0)
	add_child(camera)

	var still := StandardMaterial3D.new()
	still.albedo_color = Color(0.5, 0.35, 0.2)
	still.cull_mode = BaseMaterial3D.CULL_DISABLED
	var swaying := ShaderMaterial.new()
	swaying.shader = Shader.new()
	swaying.shader.code = WIND
	var meshes: Array[Mesh] = []
	for material: Material in [still, swaying]:
		var card := QuadMesh.new()
		card.size = Vector2(0.4, 0.8)
		card.material = material
		meshes.push_back(card)
	var rng := RandomNumberGenerator.new()
	rng.seed = 1
	for i in count:
		var multimesh := MultiMesh.new()
		multimesh.transform_format = MultiMesh.TRANSFORM_3D
		multimesh.mesh = meshes[1 if i % 100 < wind else 0]
		multimesh.instance_count = 4
		for k in 4:
			multimesh.set_instance_transform(k, Transform3D(Basis(Vector3.UP, rng.randf() * TAU), Vector3(rng.randf(), 0.4, rng.randf())))
		var instance := MultiMeshInstance3D.new()
		instance.multimesh = multimesh
		instance.position = Vector3(i % side - side / 2.0, 0, i / side - side / 2.0)
		add_child(instance)


func _process(_delta: float) -> void:
	_frame += 1
	if _frame == int(_arg("frames", "120")):
		await RenderingServer.frame_post_draw
		get_viewport().get_texture().get_image().save_png(_arg("out", "user://many_instances.png"))
		print("MANY_INSTANCES saved")
		get_tree().quit()
