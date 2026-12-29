extends Node3D
# Issue 1312: gas in a running scene, behind a loading screen that waits for the renderer. Prints PASS or FAIL.
#   godot --path docs/bench/flow_pipelines [--rendering-method forward_plus] -- [option]
#   --ahead  PhysXFlow3D.prepare_pipelines() before there is any gas: the gas then starts with nothing to wait for
#   --burst  a quarter of a second of smoke that ends while the pipelines are made: it comes late, not never
#   --quit   leaves while the pipelines are being made
# Start it with physics/physx_3d/flow/background_pipelines=false (override.cfg) to see what frames waited for before.

var failed := false

func check(what: String, ok: bool) -> void:
	print("  ", "ok    " if ok else "WRONG ", what)
	failed = failed or not ok

func _ready() -> void:
	var args := OS.get_cmdline_user_args()
	var camera := Camera3D.new()
	add_child(camera)
	camera.look_at_from_position(Vector3(0, 2, 10), Vector3(0, 1.5, 0))
	add_child(DirectionalLight3D.new())
	await wait_ready()
	var empty := picture()
	if args.has("--ahead"):
		PhysXFlow3D.prepare_pipelines()
		check("a loading screen waits for the pipelines", RenderingServer.get_rendering_not_ready_reasons() != 0)
		await wait_ready()
	var flow := gas(Vector3.ZERO)
	if args.has("--quit"):
		await get_tree().process_frame
		print("PASS left while pipelines are made")
		get_tree().quit()
		return
	if args.has("--burst"):
		var emitter: PhysXFlowEmitter3D = get_child(-1)
		var spent := 0.0
		while spent < 0.25 and RenderingServer.get_rendering_not_ready_reasons() != 0:
			await get_tree().process_frame
			spent += get_process_delta_time()
		emitter.enabled = false
		check("the burst was over before the pipelines were made", RenderingServer.get_rendering_not_ready_reasons() != 0)
	check("nothing left to wait for" if args.has("--ahead") else "a loading screen waits for the pipelines",
			(RenderingServer.get_rendering_not_ready_reasons() == 0) == args.has("--ahead"))
	await wait_ready()
	var most := 0.0 # of the picture: a burst is gone again by the end
	for i in 45:
		await get_tree().process_frame
		if i % 5 == 4:
			most = maxf(most, changed(empty, picture()))
	var stats := flow.get_stats()
	if not stats.running:
		print("SKIP Flow isn't running here: ", stats.error)
		get_tree().quit()
		return
	check("the gas is drawn (%.4f of the picture changed)" % most, most > 0.002)
	check("no frame waited for a pipeline (%d of %d)" % [stats.pipelines_late, stats.pipelines_built], stats.pipelines_late == 0)
	check("no pipeline was made for a draw", RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_PIPELINE_COMPILATIONS_DRAW) == 0)
	# A second one takes the same pipelines.
	var second := gas(Vector3(3, 0, 0))
	for i in 10:
		await get_tree().process_frame
	check("a second grid makes none", second.get_stats().running and second.get_stats().pipelines_built == stats.pipelines_built)
	# As after a change of scene.
	flow.queue_free()
	second.queue_free()
	for i in 5:
		await get_tree().process_frame
	var third := gas(Vector3.ZERO)
	for i in 10:
		await get_tree().process_frame
	check("nor one after both are gone", third.get_stats().running and third.get_stats().pipelines_built == stats.pipelines_built)
	print("FAIL" if failed else "PASS")
	get_tree().quit(1 if failed else 0)

func gas(at: Vector3) -> PhysXFlow3D:
	var flow := PhysXFlow3D.new()
	var emitter := PhysXFlowEmitter3D.new()
	emitter.smoke = 10.0
	add_child(flow)
	add_child(emitter)
	emitter.position = at
	emitter.flow = emitter.get_path_to(flow)
	return flow

func wait_ready() -> void:
	var longest := 0
	var start := Time.get_ticks_usec()
	var last := start
	while RenderingServer.get_rendering_not_ready_reasons() != 0:
		await get_tree().process_frame
		longest = maxi(longest, Time.get_ticks_usec() - last)
		last = Time.get_ticks_usec()
	print("  waited %d ms, longest frame %d ms" % [(last - start) / 1000, longest / 1000])

func picture() -> Image:
	return get_viewport().get_texture().get_image()

func changed(a: Image, b: Image) -> float:
	var count := 0
	for y in range(0, a.get_height(), 4):
		for x in range(0, a.get_width(), 4):
			var p := a.get_pixel(x, y)
			var q := b.get_pixel(x, y)
			count += int(absf(p.r - q.r) + absf(p.g - q.g) + absf(p.b - q.b) > 0.05)
	return count * 16.0 / (a.get_width() * a.get_height())
