extends Node3D
# PhysXFlow3D idle bench: one dust burst (a rockfall's, as PhysXRockDust3D makes it: 25 cm cells, heavier than the
# air, a 1 s burst), then nothing. Prints the grid's active blocks, its step time and the frame time each second:
# once the plume has faded and its blocks are freed, the grid should cost nothing (no step, no draw).
#   --secs=S   seconds simulated (default 60)
#   --shot=PATH  a sunlit sky and ground, the burst at 1.5 s saved there (dust shading check), then quits;
#                --pt path traces that frame (the gas frozen), --spp=N samples a pixel (default 64)
#   --clear    drop the gas (PhysXFlow3D.clear_gas, as PhysXRockDust3D does once the view is far from its plume) at
#              3 s, mid-plume: PASS when the blocks are gone and the grid idle within 2 frames
# Run with --fixed-fps 30. Render: VK_ICD_FILENAMES=.../lvp_icd.json xvfb-run -a godot --path . --rendering-driver
# vulkan --resolution 320x180 --fixed-fps 30 -- [--secs=S]
# PASS when the blocks are all freed by the end and the grid stops stepping after.
#   --rockfall  a rockfall's dust as PhysXRockDust3D drives it: 8 impacts 0.5 s apart down a 45 m slope (6 m along,
#               3.5 m down each), each a 1 s burst (the first again at 17 s, after the idle grid was released: --secs=20), its own 30x8x30 m wind box over them and the weather's 4 m/s wind
#               through the grid. Prints the most blocks and the grid's memory; PASS under max_blocks (no cut-off).
#               --air-reserve lets the wind box reserve its blocks (as it did before 2 Dec). --wind=W m/s (default 4).
#               --falls: the grid is a system's own (an internal child) and 18 waterfall mists without a `flow` path
#               stand 100 m apart: they must not feed it (they did, and filled it at load). FAIL if it has blocks
#               before the first impact.

var secs := 60.0
var flow: PhysXFlow3D
var emitter: PhysXFlowEmitter3D
var shot_env: Environment


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--secs="): secs = float(a.substr(7))
	var cam := Camera3D.new()
	add_child(cam)
	cam.position = Vector3(0, 3, 12)
	cam.look_at(Vector3(0, 1, 0))
	flow = PhysXFlow3D.new()
	flow.cell_size = 0.25
	flow.max_blocks = 1024
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--blocks="): flow.max_blocks = int(a.substr(9)) # a small budget: the gas cut off
	flow.combustion = false
	flow.buoyancy = 0.0
	flow.smoke_buoyancy = -0.3
	flow.smoke_fade = 0.08
	flow.vorticity = 5.0
	flow.emission_strength = 0.0
	flow.smoke_density = 1.5
	if "--falls" in OS.get_cmdline_user_args():
		add_child(flow, false, Node.INTERNAL_MODE_FRONT) # a system's own grid, as PhysXRockDust3D makes it
	else:
		add_child(flow)
	emitter = PhysXFlowEmitter3D.new()
	emitter.radius = 0.6
	emitter.smoke = 20.0
	emitter.temperature = 0.0
	emitter.divergence = 18.0
	emitter.couple_rate = 4.0
	emitter.velocity = Vector3(0, 2, 0)
	flow.add_child(emitter)
	emitter.flow = emitter.get_path_to(flow)
	emitter.position = Vector3(0, 1, 0)
	var shot := ""
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--shot="): shot = a.substr(7)
	if shot != "":
		var sun := DirectionalLight3D.new()
		sun.rotation_degrees = Vector3(-35, -40, 0)
		sun.shadow_enabled = true
		for a in OS.get_cmdline_user_args():
			if a.begins_with("--shadow-max="): sun.directional_shadow_max_distance = float(a.substr(13))
		add_child(sun)
		var env := Environment.new()
		env.background_mode = Environment.BG_SKY
		env.sky = Sky.new()
		env.sky.sky_material = ProceduralSkyMaterial.new()
		env.tonemap_mode = Environment.TONE_MAPPER_AGX
		shot_env = env
		var we := WorldEnvironment.new()
		we.environment = env
		add_child(we)
		var ground := MeshInstance3D.new()
		var pm := PlaneMesh.new()
		pm.size = Vector2(60, 60)
		ground.mesh = pm
		add_child(ground)
		if "--two" in OS.get_cmdline_user_args(): # a second grid in the scene (the landscape's mist), far off
			var f2 := PhysXFlow3D.new()
			f2.cell_size = 0.5
			f2.combustion = false
			add_child(f2)
			var e2 := PhysXFlowEmitter3D.new()
			e2.radius = 1.0
			e2.smoke = 1.0
			e2.temperature = 0.0
			f2.add_child(e2)
			e2.flow = e2.get_path_to(f2)
			e2.position = Vector3(-200, 1, -200)
		# The weather's dust optics, as the rockfall and ground dust take them (physx_apply_dust_optics).
		var da := WeatherMap3D.get_dust_albedo()
		var dm := maxf(maxf(da.x, da.y), da.z)
		flow.scattering_albedo = dm
		flow.smoke_color = Color(da.x / dm, da.y / dm, da.z / dm).linear_to_srgb()
		flow.scattering_anisotropy = da.w
		cam.position = Vector3(0, 2.5, 7)
		cam.look_at(Vector3(0, 1.2, 0))
	if "--rockfall" in OS.get_cmdline_user_args():
		await _rockfall()
		return
	var clear := "--clear" in OS.get_cmdline_user_args()
	var cleared_at := -1
	var frames := int(secs * 30)
	var last_frame := 0
	var freed_at := -1.0
	var steps_after := 0
	var t_sec := Time.get_ticks_usec()
	for f in frames:
		if f == 30:
			emitter.enabled = false
		if clear and f == 90:
			var t0 := Time.get_ticks_usec()
			flow.clear_gas()
			print("clear_gas: %.0f ms (blocks before %d)" % [(Time.get_ticks_usec() - t0) / 1000.0, int(flow.get_stats().get("active_blocks", -1))])
			cleared_at = f
		await get_tree().process_frame
		if shot != "" and f == 45:
			if "--pt" in OS.get_cmdline_user_args():
				var spp := 64
				for a in OS.get_cmdline_user_args():
					if a.begins_with("--spp="): spp = int(a.substr(6))
				flow.process_mode = Node.PROCESS_MODE_DISABLED
				shot_env.pathtracing_samples_per_pixel = spp
				shot_env.pathtracing_enabled = true
				for i in 6:
					await RenderingServer.frame_post_draw
			await RenderingServer.frame_post_draw
			get_viewport().get_texture().get_image().save_png(shot)
			print("shot: ", shot, " ", flow.get_stats())
			get_tree().quit(0)
			return
		if clear and cleared_at >= 0 and f == cleared_at + 2:
			var cs: Dictionary = flow.get_stats()
			var ok_c := int(cs.get("active_blocks", -1)) == 0 and bool(cs.get("idle", false))
			print("%s clear_gas: %d blocks, idle %s two frames after" % ["PASS" if ok_c else "FAIL", int(cs.get("active_blocks", -1)), str(cs.get("idle", "?"))])
			get_tree().quit(0 if ok_c else 1)
			return
		var st: Dictionary = flow.get_stats()
		if freed_at < 0.0 and f > 30 and int(st.get("active_blocks", 1)) == 0:
			freed_at = f / 30.0
		if freed_at >= 0.0 and f / 30.0 > freed_at + 1.0 and not bool(st.get("idle", false)):
			steps_after += 1
		if f % 30 == 29:
			var now := Time.get_ticks_usec()
			print("t %2d s: %4d blocks, step %.1f ms, idle %s, %.0f ms a frame" % [(f + 1) / 30, int(st.get("active_blocks", -1)), float(st.get("step_ms", 0.0)), str(st.get("idle", "?")), (now - t_sec) / 1000.0 / (f + 1 - last_frame)])
			last_frame = f + 1
			t_sec = now
	var ok := freed_at >= 0.0 and steps_after == 0
	print("%s plume freed its blocks at %.0f s, %d frames stepped after" % ["PASS" if ok else "FAIL", freed_at, steps_after])
	get_tree().quit(0 if ok else 1)


func _rockfall() -> void:
	emitter.enabled = false
	var m: Node3D = ClassDB.instantiate("WeatherMap3D")
	m.extent = 2048.0
	m.resolution = 64
	m.wind_speed = 4.0
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--wind="): m.wind_speed = float(a.substr(7))
	m.wind_direction = Vector2(1, 0)
	m.cloud_cover = 0.0
	m.transition_time = 0.0
	add_child(m)
	flow.collision_range = 10.0 # as PhysXRockDust3D
	var air := PhysXFlowEmitter3D.new()
	air.shape = PhysXFlowEmitter3D.SHAPE_BOX
	air.size = Vector3(30, 8, 30)
	air.smoke = 0.0
	air.temperature = 0.0
	air.couple_rate = 0.4
	air.velocity = Vector3(4, 0, 0)
	air.reserve_blocks = "--air-reserve" in OS.get_cmdline_user_args() # PhysXRockDust3D's reserves none
	air.enabled = false
	flow.add_child(air)
	air.flow = air.get_path_to(flow)
	var hits: Array[PhysXFlowEmitter3D] = []
	for i in 8:
		var e := PhysXFlowEmitter3D.new()
		e.radius = 0.9
		e.smoke = 20.0
		e.temperature = 0.0
		e.divergence = 18.0
		e.couple_rate = 4.0
		e.velocity = Vector3(3, 2, 0)
		e.enabled = false
		flow.add_child(e)
		e.flow = e.get_path_to(flow)
		e.position = Vector3(6.0 * i, 30.0 - 3.5 * i, 0)
		hits.append(e)
	var falls := "--falls" in OS.get_cmdline_user_args()
	if falls:
		for i in 18:
			var fm := PhysXFlowEmitter3D.new() # as PhysXRiver3D's FallMist, before it named its grid
			fm.shape = PhysXFlowEmitter3D.SHAPE_BOX
			fm.size = Vector3(4, 1.2, 2)
			fm.temperature = 0.0
			fm.smoke = 1.0
			add_child(fm)
			fm.position = Vector3(100.0 * (i % 6) - 250.0, 0.6, 100.0 * (i / 6) - 100.0)
		for i in 30:
			await get_tree().process_frame
		var early: Dictionary = flow.get_stats()
		var fed := int(early.get("active_blocks", 0)) > 0
		print("%s falls: %d blocks before the rockfall, running %s" % ["FAIL" if fed else "PASS", int(early.get("active_blocks", 0)), str(early.get("running", "?"))])
		if fed:
			get_tree().quit(1)
			return
	var most := 0
	var most_bytes := 0
	var frame_ms := Time.get_ticks_usec() / 1000.0
	var frames := int(secs * 30)
	for f in frames:
		var t := f / 30.0
		var live := 0
		var mid := Vector3()
		for i in 8:
			var on := (t >= 0.5 * i and t < 0.5 * i + 1.0) or (i == 0 and t >= 17.0 and t < 18.0) # a second fall after the release
			hits[i].enabled = on
			if on:
				live += 1
				mid += hits[i].position
		air.enabled = live > 0
		if live > 0:
			air.position = mid / live + Vector3(0, 2, 0)
		await get_tree().process_frame
		var st: Dictionary = flow.get_stats()
		if f >= 510 and f <= 514:
			print("remade: frame %.0f ms, start %.1f ms, step %.1f ms, running %s" % [Time.get_ticks_usec() / 1000.0 - frame_ms, float(st.get("start_ms", 0.0)), float(st.get("step_ms", 0.0)), str(st.get("running", "?"))])
		frame_ms = Time.get_ticks_usec() / 1000.0
		most = maxi(most, int(st.get("active_blocks", 0)))
		most_bytes = maxi(most_bytes, int(st.get("gpu_bytes", 0)))
		if f % 30 == 29:
			var b: AABB = st.get("block_bounds", AABB()) # how far downwind the gas's blocks reach
			print("t %2d s: %4d blocks, %d corridors, %.0f MB, running %s, idle %s, blocks x %.0f..%.0f m" % [(f + 1) / 30, int(st.get("active_blocks", -1)), int(st.get("corridors", 0)), int(st.get("gpu_bytes", 0)) / 1048576.0, str(st.get("running", "?")), str(st.get("idle", "?")), b.position.x, b.end.x])
	var ok := most < flow.max_blocks
	print("%s rockfall dust: at most %d of %d blocks, %.0f MB of Flow memory at most" % ["PASS" if ok else "FAIL", most, flow.max_blocks, most_bytes / 1048576.0])
	get_tree().quit(0 if ok else 1)
