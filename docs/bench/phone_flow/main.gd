extends Node3D
# One column of Flow smoke at a few sizes, for a phone (docs/ideas/physx-mobile.md, "Phone sizes"). Each size runs the
# same column of smoke, 1 m wide at its base, in the same view; the first has no smoke and is what the others are
# compared with, the second is the puffs drawn where the GPU can't run Flow (docs/ideas/flow-stand-in-smoke.md). Ends by itself.
#   godot --path docs/bench/phone_flow --rendering-method mobile -- [options]
#   --sizes=CELL:BLOCKS:RATE,...  cell size (m), block budget and steps a second (0: every frame) of each run; by
#                            default the phone defaults, then the same smoke finer and stepped every frame
#   --warm=S --time=S        seconds the column grows before it is timed (6), and seconds timed (4)
#   --out=DIR                where a still of each size goes (user://)
# Prints a line a size, then "PHONE_SCENE flow" with PASS, FAIL (a size, or the puffs, drew no smoke) or UNSUPPORTED (the GPU lacks
# what Flow's shaders need; the warning above it names what). Exit code 0, 1, 0.

var sizes := "0.2:64:30,0.2:64:0,0.15:128:30,0.1:256:30"
var warm := 6.0
var time := 4.0
var out := "user:/"


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--sizes="): sizes = a.get_slice("=", 1)
		elif a.begins_with("--warm="): warm = float(a.get_slice("=", 1))
		elif a.begins_with("--time="): time = float(a.get_slice("=", 1))
		elif a.begins_with("--out="): out = a.get_slice("=", 1)
	if not ClassDB.class_exists("PhysXFlow3D"):
		_end("UNSUPPORTED (this build has no Flow)", 0)
		return
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-40, -50, 0)
	add_child(sun)
	var env := WorldEnvironment.new()
	env.environment = Environment.new()
	env.environment.background_mode = Environment.BG_COLOR
	env.environment.background_color = Color(0.45, 0.55, 0.7)
	env.environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.environment.ambient_light_color = Color(0.45, 0.5, 0.55)
	add_child(env)
	var ground := MeshInstance3D.new()
	var pm := PlaneMesh.new()
	pm.size = Vector2(40, 40)
	ground.mesh = pm
	add_child(ground)
	var cam := Camera3D.new()
	add_child(cam)
	cam.look_at_from_position(Vector3(0, 2.5, 13), Vector3(0, 4.5, 0))
	RenderingServer.viewport_set_measure_render_time(get_viewport().get_viewport_rid(), true)
	print("PHONE_FLOW device %s, %s" % [RenderingServer.get_video_adapter_name(), str(get_viewport().get_visible_rect().size)])
	var base: float = (await _run(0.0, 0, 0)).frame
	var puffs: Dictionary = await _run(0.2, -1, 0)
	print("PHONE_FLOW the stand-in puffs add %.2f ms a frame" % (puffs.frame - base))
	var ok: bool = puffs.puffs > 0
	if not ok:
		_end("FAIL", 1)
		return
	for s in sizes.split(",", false):
		var r: Dictionary = await _run(float(s.get_slice(":", 0)), int(s.get_slice(":", 1)), int(s.get_slice(":", 2)))
		if not r.running:
			_end("UNSUPPORTED (Flow did not start)", 0)
			return
		ok = ok and r.blocks > 0
		print("PHONE_FLOW smoke adds %.2f ms a frame" % (r.frame - base))
	_end("PASS" if ok else "FAIL", 0 if ok else 1)


func _end(verdict: String, code: int) -> void:
	print("PHONE_SCENE flow ", verdict)
	get_tree().quit(code)


func _run(cell: float, blocks: int, rate: int) -> Dictionary:
	var flow: Node3D
	if blocks != 0:
		ProjectSettings.set_setting("physics/physx_3d/flow/simulation", 1 if blocks > 0 else 2) # Flow, or its stand-in
		for tag in ["", ".mobile"]: # each run sets its own limits
			ProjectSettings.set_setting("physics/physx_3d/flow/max_blocks_limit" + tag, 0)
			ProjectSettings.set_setting("physics/physx_3d/flow/max_steps_per_second" + tag, rate)
		flow = ClassDB.instantiate("PhysXFlow3D")
		flow.set("cell_size", cell)
		flow.set("max_blocks", maxi(blocks, 64))
		flow.set("buoyancy", 1.0)
		flow.set("cooling_rate", 0.4)
		flow.set("smoke_fade", 0.15)
		flow.set("smoke_density", 1.5)
		flow.set("emission_strength", 0.0)
		flow.set("fire_light", false)
		flow.set("embers", false)
		add_child(flow)
		var e: Node3D = ClassDB.instantiate("PhysXFlowEmitter3D")
		e.set("radius", 0.5)
		e.set("smoke", 8.0)
		e.set("couple_rate", 20.0)
		e.set("temperature", 1.0)
		e.set("velocity", Vector3(0, 3, 0))
		flow.add_child(e)
		e.set("flow", e.get_path_to(flow))
		e.position = Vector3(0, 0.6, 0)
	var t := 0.0
	while t < warm:
		await get_tree().process_frame
		t += get_process_delta_time()
	var frames := 0
	var gpu := 0.0
	var step := 0.0
	var most := 0
	t = 0.0
	var st := {}
	var st0: Dictionary = flow.call("get_stats") if flow else {}
	var start := Time.get_ticks_usec()
	while t < time:
		await get_tree().process_frame
		t += get_process_delta_time()
		frames += 1
		gpu += RenderingServer.viewport_get_measured_render_time_gpu(get_viewport().get_viewport_rid())
		if flow:
			st = flow.call("get_stats")
			step += float(st.get("step_ms", 0.0))
			most = maxi(most, int(st.get("active_blocks", 0)))
	var ms := (Time.get_ticks_usec() - start) / 1000.0 / frames
	if out != "":
		await RenderingServer.frame_post_draw
		get_viewport().get_texture().get_image().save_png("%s/flow_%s_%d_%d.png" % [out, str(cell), blocks, rate] if blocks >= 0 else out + "/flow_puffs.png")
	if flow and blocks < 0:
		var b: AABB = st.get("puff_bounds", AABB())
		print("PHONE_FLOW puffs: %d of them, smoke to %.1f m, moved in %.2f ms, frame %.2f ms, view gpu %.2f ms" % [int(st.get("puffs", 0)), b.end.y, float(st.get("puff_step_ms", 0.0)), ms, gpu / frames])
		flow.queue_free()
		for i in 4:
			await get_tree().process_frame
	elif flow:
		var b: AABB = st.get("block_bounds", AABB())
		var traffic := (int(st.get("traffic_bytes", 0)) - int(st0.get("traffic_bytes", 0))) / 1048576.0 / frames
		print("PHONE_FLOW cell %.2f m, budget %d, %d steps/s: %d blocks, gas to %.1f m, memory %.0f MB, traffic %.1f MB a frame, %d steps in %d frames, frame %.2f ms, view gpu %.2f ms, step cpu %.2f ms" % [cell, blocks, rate, most, b.end.y, int(st.get("gpu_bytes", 0)) / 1048576.0, traffic, int(st.get("steps", 0)) - int(st0.get("steps", 0)), frames, ms, gpu / frames, step / frames])
		flow.queue_free()
		for i in 4:
			await get_tree().process_frame
	else:
		print("PHONE_FLOW no smoke: frame %.2f ms, view gpu %.2f ms" % [ms, gpu / frames])
	return { "frame": ms, "running": bool(st.get("running", false)), "blocks": most, "puffs": int(st.get("puffs", 0)) }
