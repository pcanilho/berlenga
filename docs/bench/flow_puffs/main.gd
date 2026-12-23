extends Node3D
# Smoke from one emitter, by Flow's grid and by the puffs that stand in for it (docs/ideas/flow-stand-in-smoke.md):
# the same settings, the same view, a still and the numbers of each.
#   godot --path docs/bench/flow_puffs -- [options]
#   --cases=column,wind,dust,steam,fire   what to run (all of them)
#   --modes=1,2              physics/physx_3d/flow/simulation of each run: 1 Flow, 2 puffs
#   --time=S                 seconds before the still (8)
#   --out=DIR                where the stills go
#   --after=S                then switch the emitter off and count what is left S seconds later
# Prints a line a run; exit code 1 when a run of puffs drew none.

var cases := "column,wind,dust,steam,fire"
var modes := "1,2"
var time := 8.0
var out := ""
var after := 0.0


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--cases="): cases = a.get_slice("=", 1)
		elif a.begins_with("--modes="): modes = a.get_slice("=", 1)
		elif a.begins_with("--time="): time = float(a.get_slice("=", 1))
		elif a.begins_with("--after="): after = float(a.get_slice("=", 1))
		elif a.begins_with("--out="): out = a.get_slice("=", 1)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-40, -50, 0)
	sun.shadow_enabled = true
	add_child(sun)
	var env := WorldEnvironment.new()
	env.environment = Environment.new()
	env.environment.background_mode = Environment.BG_SKY
	env.environment.sky = Sky.new()
	env.environment.sky.sky_material = ProceduralSkyMaterial.new()
	add_child(env)
	var body := StaticBody3D.new()
	var shape := CollisionShape3D.new()
	var box := BoxShape3D.new()
	box.size = Vector3(80, 1, 80)
	shape.shape = box
	body.add_child(shape)
	body.position.y = -0.5
	add_child(body)
	var ground := MeshInstance3D.new()
	var pm := PlaneMesh.new()
	pm.size = Vector2(80, 80)
	ground.mesh = pm
	var gm := StandardMaterial3D.new()
	gm.albedo_color = Color(0.35, 0.36, 0.32)
	ground.material_override = gm
	add_child(ground)
	var cam := Camera3D.new()
	add_child(cam)
	cam.look_at_from_position(Vector3(0, 2.5, 13), Vector3(0, 4.0, 0))
	var ok := true
	for c in cases.split(",", false):
		for m in modes.split(",", false):
			ok = await _run(c, int(m)) and ok
	get_tree().quit(0 if ok else 1)


func _run(case: String, mode: int) -> bool:
	ProjectSettings.set_setting("physics/physx_3d/flow/simulation", mode)
	var flow: Node3D = ClassDB.instantiate("PhysXFlow3D")
	var e: Node3D = ClassDB.instantiate("PhysXFlowEmitter3D")
	var at := Vector3(0, 0.6, 0)
	var f := { "cell_size": 0.1, "max_blocks": 1024, "buoyancy": 1.0, "cooling_rate": 0.4, "smoke_fade": 0.15, "smoke_density": 1.5, "emission_strength": 0.0, "fire_light": false, "embers": false, "smoke_color": Color(0.7, 0.7, 0.7) }
	var s := { "radius": 0.5, "smoke": 4.0, "couple_rate": 20.0, "temperature": 1.0, "velocity": Vector3(0, 2, 0) }
	match case:
		"wind": # a crosswind, as an emitter that only pushes air
			s.radius = 0.35
			at = Vector3(-6, 0.6, 0)
		"dust": # heavy dust thrown forward along the ground
			f.merge({ "smoke_buoyancy": -0.4, "buoyancy": 0.0, "combustion": false, "smoke_density": 2.0, "smoke_color": Color(0.62, 0.52, 0.4) }, true)
			s = { "radius": 0.5, "smoke": 1.5, "couple_rate": 10.0, "temperature": 0.0, "velocity": Vector3(4, 2.5, 0) }
			at = Vector3(-5, 0.5, 0)
		"steam": # PhysXSteam's own settings
			f.merge({ "combustion": false, "smoke_buoyancy": 6.0, "smoke_density": 3.0, "smoke_fade": 0.5, "smoke_color": Color(0.93, 0.94, 0.96) }, true)
			s = { "radius": 0.4, "smoke": 0.4, "couple_rate": 5.0, "temperature": 0.3, "velocity": Vector3(0, 1, 0) }
		"fire": # PhysXFireSpread3D's grid with one of its flames
			f.merge({ "buoyancy": 4.0, "cooling_rate": 6.0, "smoke_buoyancy": 0.5, "smoke_fade": 0.65, "smoke_density": 0.8, "temperature_range": 1.0, "emission_strength": 8.0, "smoke_color": Color(0.8, 0.8, 0.8) }, true)
			s = { "radius": 0.5, "smoke": 0.0, "fuel": 0.8, "couple_rate": 2.0, "temperature": 1.0, "velocity": Vector3(0, 1.5, 0) }
	for k in f: flow.set(k, f[k])
	add_child(flow)
	for k in s: e.set(k, s[k])
	flow.add_child(e)
	e.set("flow", e.get_path_to(flow))
	e.position = at
	if case == "wind":
		var w: Node3D = ClassDB.instantiate("PhysXFlowEmitter3D")
		for k in { "shape": 1, "size": Vector3(16, 12, 6), "smoke": 0.0, "temperature": 0.0, "velocity": Vector3(2, 0, 0), "couple_rate": 0.5, "reserve_blocks": false }.keys():
			w.set(k, { "shape": 1, "size": Vector3(16, 12, 6), "smoke": 0.0, "temperature": 0.0, "velocity": Vector3(2, 0, 0), "couple_rate": 0.5, "reserve_blocks": false }[k])
		flow.add_child(w)
		w.set("flow", w.get_path_to(flow))
		w.position = Vector3(1, 6, 0)
	var t := 0.0
	while t < time:
		await get_tree().process_frame
		t += get_process_delta_time()
	if out != "" and DisplayServer.get_name() != "headless":
		await RenderingServer.frame_post_draw
		get_viewport().get_texture().get_image().save_png("%s/%s_%d.png" % [out, case, mode])
	var st: Dictionary = flow.call("get_stats")
	var b: AABB = st.get("puff_bounds" if mode == 2 else "block_bounds", AABB())
	print("FLOW_PUFFS %s mode %d: %d puffs, %d blocks, from %s to %s, smoke %.2f, step %.3f ms" % [case, mode, st.get("puffs", 0), st.get("active_blocks", 0), b.position, b.end, st.get("puff_smoke", 0.0), st.get("puff_step_ms", 0.0)])
	if after > 0.0:
		e.set("enabled", false)
		t = 0.0
		while t < after:
			await get_tree().process_frame
			t += get_process_delta_time()
		var left: Dictionary = flow.call("get_stats")
		print("FLOW_PUFFS %s mode %d: %d puffs, %d blocks %.0f s after its source stopped" % [case, mode, left.get("puffs", 0), left.get("active_blocks", 0), after])
	flow.queue_free()
	for i in 4:
		await get_tree().process_frame
	return mode != 2 or int(st.get("puffs", 0)) > 0
