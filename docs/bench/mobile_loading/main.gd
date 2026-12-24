# What a first launch on the Mobile renderer spends its time on: a small game's world (a Landscape3D ground with
# TerrainMaterial3D pages, a grass field, a few hundred trees saved as resources) loaded as a game loads it, on a thread,
# then drawn. Prints the time from the process's start to each step and the shaders and pipelines each step waited for.
#
# godot --path docs/bench/mobile_loading --rendering-driver vulkan -- [options]
#   --prepare          write the world's resources (res://world), then quit; once, before the first run or an export
#   --frames=N         frames drawn before the last line (default 4)
#   --only=A,B         of ground, grass, trees: the others left out
#   --trees=N          with --prepare: trees of each of the three kinds (default 6; software rendering draws each in seconds)
# As an export runs it, with the shaders the exporter bakes: prepare, then
#   godot --path docs/bench/mobile_loading --rendering-driver vulkan --rendering-method mobile --record-shaders
#   godot --path docs/bench/mobile_loading --rendering-driver vulkan --rendering-method mobile --export-pack Linux /tmp/loading.pck
#   godot --main-pack /tmp/loading.pck --rendering-driver vulkan --rendering-method mobile
extends Node3D

const WORLD := "res://world/world.tscn"

var _args := {}


func _arg(name: String, fallback: String) -> String:
	return _args.get(name, fallback)


func _step(name: String) -> void:
	var counts := []
	for m: int in [Performance.PIPELINE_COMPILATIONS_CANVAS, Performance.PIPELINE_COMPILATIONS_MESH, Performance.PIPELINE_COMPILATIONS_SURFACE, Performance.PIPELINE_COMPILATIONS_DRAW, Performance.PIPELINE_COMPILATIONS_SPECIALIZATION]:
		counts.append(int(Performance.get_monitor(m)))
	var compiled: int = RenderingServer.get_perf_feature_counters().get("shader_variants_compiled", 0)
	print("LOADING %s ms=%d pipelines canvas/mesh/surface/draw/specialization=%s shaders_compiled=%d" % [name, Time.get_ticks_msec(), "/".join(counts), compiled])


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		var kv := a.trim_prefix("--").split("=", true, 1)
		_args[kv[0]] = kv[1] if kv.size() > 1 else "1"
	if _args.has("prepare"):
		_prepare()
		get_tree().quit()
		return
	_step("script")
	await RenderingServer.frame_post_draw
	_step("first_frame")
	ResourceLoader.load_threaded_request(WORLD)
	while ResourceLoader.load_threaded_get_status(WORLD) == ResourceLoader.THREAD_LOAD_IN_PROGRESS:
		await get_tree().process_frame
	var packed: PackedScene = ResourceLoader.load_threaded_get(WORLD)
	_step("loaded")
	var world := packed.instantiate()
	if _args.has("only"):
		var keep := _arg("only", "").split(",")
		for n: String in ["ground", "grass", "trees"]:
			if n not in keep:
				var node := world.get_node(n.capitalize())
				world.remove_child(node)
				node.free()
	_step("instantiated")
	add_child(world)
	_step("in_tree")
	var longest := 0
	for i in int(_arg("frames", "4")):
		var t := Time.get_ticks_usec()
		await RenderingServer.frame_post_draw
		if i == 0:
			_step("world_frame")
		t = Time.get_ticks_usec() - t
		if t > 200000:
			print("LOADING frame %d took %d ms" % [i, t / 1000])
		longest = maxi(longest, t)
	_step("settled")
	if _args.has("out"):
		get_viewport().get_texture().get_image().save_png(_arg("out", ""))
	get_tree().quit()


func _own(node: Node, root: Node) -> void:
	root.add_child(node)
	node.owner = root


func _prepare() -> void:
	DirAccess.make_dir_recursive_absolute("res://world")
	var root := Node3D.new()
	root.name = "World"
	var gen := TerrainGenerator3D.new()
	gen.name = "Terrain"
	for step: String in ["glacial_enabled", "glacial_converged", "tile_erosion_enabled", "strata_enabled", "dunes_enabled"]:
		gen.set(step, false)
	for age: String in ["deposition", "moraine_age", "scree_age", "meander_age", "outwash_age"]:
		gen.set(age, 0.0)
	gen.size = Vector2(512, 512)
	gen.cell_size = 16.0
	gen.seed = 3
	gen.uplift = 0.05
	_own(gen, root)

	var env := Environment.new()
	env.background_mode = Environment.BG_SKY
	env.sky = Sky.new()
	env.sky.sky_material = ProceduralSkyMaterial.new()
	env.ambient_light_source = Environment.AMBIENT_SOURCE_SKY
	env.tonemap_mode = Environment.TONE_MAPPER_AGX
	var we := WorldEnvironment.new()
	we.name = "Environment"
	we.environment = env
	_own(we, root)
	var sun := DirectionalLight3D.new()
	sun.name = "Sun"
	sun.light_energy = 1.6
	sun.shadow_enabled = true
	sun.directional_shadow_max_distance = 150.0
	sun.rotation_degrees = Vector3(-50, 30, 0)
	_own(sun, root)

	add_child(root)
	gen.generate()
	var land := Landscape3D.new()
	land.name = "Ground"
	land.spacing = 1.0
	var material := TerrainMaterial3D.new()
	land.material = material
	_own(land, root)
	land.source = NodePath("../Terrain")

	var eye := Vector3(0, gen.get_height(Vector3.ZERO) + 3.0, 0)
	var cam := Camera3D.new()
	cam.name = "Camera"
	cam.position = eye
	cam.rotation_degrees = Vector3(-8, 0, 0)
	cam.current = true
	_own(cam, root)
	land.camera = NodePath("../Camera")

	var grass := GrassField3D.new()
	grass.name = "Grass"
	grass.radius = 25.0
	grass.density = 80.0
	grass.fallback_wind = Vector2(3, 1)
	grass.position = Vector3(0, eye.y - 3.0, 0)
	_own(grass, root)

	var trees := Node3D.new()
	trees.name = "Trees"
	_own(trees, root)
	var rng := RandomNumberGenerator.new()
	rng.seed = 7
	for kind in 3:
		var maker := TreeGenerator.new()
		maker.preset = kind
		maker.seed = 3 + kind
		var path := "res://world/tree%d.res" % kind
		ResourceSaver.save(maker.generate(), path, ResourceSaver.FLAG_COMPRESS)
		var mm := MultiMesh.new()
		mm.transform_format = MultiMesh.TRANSFORM_3D
		mm.mesh = load(path)
		mm.instance_count = int(_arg("trees", "6"))
		for i in mm.instance_count:
			var at := Vector3(rng.randf_range(-90, 90), 0, rng.randf_range(-150, -8))
			at.y = gen.get_height(at)
			mm.set_instance_transform(i, Transform3D(Basis(Vector3.UP, rng.randf() * TAU), at))
		var node := MultiMeshInstance3D.new()
		node.name = "Kind%d" % kind
		node.multimesh = mm
		trees.add_child(node)
		node.owner = root
	var packed := PackedScene.new()
	packed.pack(root)
	print("PREPARED ", error_string(ResourceSaver.save(packed, WORLD)))
