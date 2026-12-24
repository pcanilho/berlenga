# Path tracing: ground a GroundSurface3D does not reach keeps its traced geometry while prints are pressed
# (docs/ideas/still-ground-captures.md). Needs a device with ray tracing pipelines.
# godot --path docs/bench/landscape_edits --script still_ground_test.gd --resolution 96x54 [-- --out=DIR --terrain]
# --terrain: TerrainMaterial3D in place of a plain material (minutes of shader compiles on a software device; --wait=S, 1200).
# --out=DIR: a still with prints pressed, and one after the field has moved away, at --spp=16 samples a pixel.
extends SceneTree

const EXTENT := 32.0
var fails := 0
var args := {}
var env: Environment


func check(ok: bool, what: String) -> void:
	print("%s: %s" % ["PASS" if ok else "FAIL", what])
	if not ok:
		fails += 1


func info(what: int) -> int:
	return get_root().get_render_info(Viewport.RENDER_INFO_TYPE_VISIBLE, what)


# Surfaces that asked for a refit, per frame: those served and those the budget made wait.
func asked(frames: int, each: Callable = Callable()) -> Dictionary:
	var updated := 0
	var waiting := 0
	var most := 0
	for i in frames:
		if each.is_valid():
			each.call(i)
		await process_frame
		var u := info(Viewport.RENDER_INFO_RT_DYNAMIC_UPDATED)
		var w := info(Viewport.RENDER_INFO_RT_DYNAMIC_BUDGET_LIMITED)
		updated += u
		waiting += w
		most = maxi(most, u + w)
	return { "updated": updated / float(frames), "waiting": waiting / float(frames), "most": most }


func still(name: String) -> void:
	if not args.has("out"):
		return
	env.pathtracing_samples_per_pixel = int(args.get("spp", "16"))
	for i in 2:
		await process_frame
	await RenderingServer.frame_post_draw
	get_root().get_texture().get_image().save_png(String(args["out"]).path_join(name + ".png"))
	env.pathtracing_samples_per_pixel = 1


func _initialize() -> void:
	for a in OS.get_cmdline_user_args():
		var kv := a.trim_prefix("--").split("=", true, 1)
		args[kv[0]] = kv[1] if kv.size() > 1 else "1"
	var world := Node3D.new()
	get_root().add_child(world)
	await process_frame
	var gen := TerrainGenerator3D.new()
	gen.name = "Gen"
	gen.generate_on_ready = false
	for flag in ["glacial_enabled", "glacial_converged", "tile_erosion_enabled", "strata_enabled", "dunes_enabled"]:
		gen.set(flag, false)
	gen.size = Vector2(512, 512)
	gen.cell_size = 16.0
	gen.seed = 3
	gen.uplift = 0.1
	world.add_child(gen)
	gen.generate()

	env = Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color(0.5, 0.6, 0.7)
	env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.ambient_light_color = Color(0.5, 0.6, 0.7)
	env.pathtracing_enabled = true
	env.pathtracing_samples_per_pixel = 1
	env.pathtracing_max_bounces = 1
	var we := WorldEnvironment.new()
	we.environment = env
	world.add_child(we)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-25, 60, 0)
	sun.shadow_enabled = true
	world.add_child(sun)

	var mat: Material
	if args.has("terrain"):
		mat = TerrainMaterial3D.new()
		mat.use_generator(gen)
		mat.update_shader()
	else:
		mat = StandardMaterial3D.new()
		mat.albedo_color = Color(0.35, 0.3, 0.22)
		mat.ground_deform_enabled = true
	var land := Landscape3D.new()
	land.spacing = 1.0
	land.chunk_quads = 16
	land.cliff_relief = 0.0
	land.bank_relief = 0.0
	land.terracette_relief = 0.0
	land.material = mat
	world.add_child(land)
	land.source = land.get_path_to(gen)
	land.rebuild()
	land.load_all_heights()

	var target := Node3D.new()
	world.add_child(target)
	target.position = Vector3(8.0, land.get_height(Vector3(8, 0, 8)), 8.0)
	var ground := GroundSurface3D.new()
	ground.deform_extent = EXTENT
	ground.light_budget = true
	ground.keep_ruts = false
	ground.ground_type = GroundSurface3D.GROUND_SOIL
	ground.material = mat
	world.add_child(ground)
	ground.follow_target = ground.get_path_to(target)
	ground.height_source = ground.get_path_to(land)
	var cam := Camera3D.new()
	world.add_child(cam)
	cam.position = target.position + Vector3(0, 2.2, 3.5)
	cam.look_at(target.position)
	cam.make_current()

	var waited := 0
	var started := Time.get_ticks_msec()
	while Time.get_ticks_msec() - started < 1000 * int(args.get("wait", "1200")) and (waited < 8 or info(Viewport.RENDER_INFO_RT_PENDING_SURFACES) > 0 or info(Viewport.RENDER_INFO_RT_DYNAMIC_BUDGET_LIMITED) > 0):
		await process_frame
		waited += 1
	print("surfaces ready after %d frames, %d traced, %d pending" % [waited, info(Viewport.RENDER_INFO_RT_TLAS_INSTANCES), info(Viewport.RENDER_INFO_RT_PENDING_SURFACES)])

	var rest: Dictionary = await asked(30)
	print("at rest: ", rest)
	# A walker's prints: one every other frame, in a ring round the followed point.
	var press := func(i: int) -> void:
		if i % 2 == 0:
			var a := i * 0.35
			var at: Vector3 = target.position + Vector3(cos(a), 0.0, sin(a)) * 1.2
			ground.press(at, 0.13, land.get_height(at) - 0.06)
	var pressed: Dictionary = await asked(60, press)
	print("prints pressed: ", pressed)
	await still("pressed")
	# The chunks the field touches, with the patch and its rings.
	var chunks := pow(ceilf((EXTENT + 4.0) / 16.0) + 1.0, 2.0) + 8.0
	check(info(Viewport.RENDER_INFO_RT_TLAS_INSTANCES) > 4 * chunks, "the ground is many more pieces than the field reaches")
	check(pressed["most"] <= chunks, "prints ask only for the ground they reach (at most %d of %d)" % [pressed["most"], chunks])

	# The field leaves: the ground it was lowered under comes back up, and the ground it comes to goes down.
	var before: float = target.position.x
	target.position.x += 3.0 * EXTENT
	target.position.y = land.get_height(target.position)
	var moved: Dictionary = await asked(30)
	print("field moved: ", moved)
	check(moved["updated"] > 0.0, "ground the field leaves or comes to is captured again")
	check(moved["most"] <= 2 * chunks, "and no other ground is (at most %d of %d)" % [moved["most"], 2 * chunks])
	await still("left")
	target.position.x = before
	target.position.y = land.get_height(target.position)
	print("STILL_GROUND_RESULT %s" % ("PASS" if fails == 0 else "FAIL %d" % fails))
	quit(1 if fails else 0)
