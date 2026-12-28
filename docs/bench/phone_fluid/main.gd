extends "res://phone_scene.gd"
# Liquids and sand on a phone. PhysX's own particles need an NVIDIA card: Auto runs the MLS-MPM
# compute solver instead. Each liquid must fall, pool in its tray and be drawn, in each of the three looks; sand must
# pile.

const LOOKS := ["particles", "surface", "screen_space"]
var pools: Array[Node3D] = []


func _ready() -> void:
	OS.set_environment("MPM_BENCH", "1") # time the solver
	if not stage("fluid"):
		return
	cam.look_at_from_position(Vector3(0, 2.6, 3.3), Vector3(0, 0.15, 0))
	cam.fov = 55
	for i in 3:
		_tray(Vector3(-1.95 + i * 1.15, 0, 0))
		var f := make("PhysXParticleFluid3D") as Node3D
		if f:
			_pour(f, Vector3(-1.95 + i * 1.15, 0.6, 0))
			f.set("render_mode", i)
			pools.append(f)
	var sand := make("PhysXGranular3D") as Node3D
	if sand:
		_pour(sand, Vector3(1.75, 0.6, 0))
		sand.set("material_override", paint(Color(0.8, 0.65, 0.4)))
	for f in pools + [sand]:
		if f:
			add_child(f)

	# The compute programs compile on other threads, and a liquid stands still until its own are there.
	await get_tree().physics_frame
	while PhysX.get_compute_kit_counts().pending > 0:
		await get_tree().process_frame
	await run("pour", 6)
	await shot("start")
	await run("settle", 84)
	var after := await shot("end")
	for i in pools.size():
		var f := pools[i]
		var n: int = f.call("get_live_particle_count")
		var pts: PackedVector3Array = f.call("get_particle_positions")
		var top := -INF
		var inside := 0
		for p in pts:
			top = maxf(top, p.y)
			if absf(p.x + 1.95 - i * 1.15) < 0.45 and absf(p.z) < 0.45 and p.y > -0.1:
				inside += 1
		number(LOOKS[i] + "_particles", n)
		number(LOOKS[i] + "_solver_ms", f.call("get_mpm_step_msec"))
		check(n > 500 and pts.size() > 0 and inside > pts.size() * 0.9, "%s: the liquid stays in its tray (%d of %d)" % [LOOKS[i], inside, pts.size()])
		check(top < 0.6, "%s: the liquid has fallen (top %.2f m)" % [LOOKS[i], top])
		f.visible = false
		for k in 2:
			await RenderingServer.frame_post_draw
		var without := await shot("without_" + LOOKS[i])
		var share := changed(after, without)
		after = without
		number(LOOKS[i] + "_pixels_share", share)
		check(share > 0.004, "%s: the liquid is drawn (%.2f%% of the picture)" % [LOOKS[i], share * 100.0])
	if sand:
		var pts: PackedVector3Array = sand.call("get_particle_positions")
		var top := -INF
		for p in pts:
			top = maxf(top, p.y)
		number("sand_top_m", top)
		check(pts.size() > 0 and top > 0.05 and top < 0.6, "the sand has piled (top %.2f m)" % top)
	finish()


func _pour(f: Node3D, at: Vector3) -> void:
	f.set("particle_count", 2000)
	f.set("particle_size", 0.05)
	f.set("mpm_domain_size", Vector3(1.6, 1.6, 1.6))
	f.set("spawn_region_size", Vector3(0.6, 0.7, 0.6))
	f.position = at


func _tray(at: Vector3) -> void:
	var body := StaticBody3D.new()
	# Walls two grid cells thick: a liquid is 0.1 m a cell here and seeps into anything thinner.
	for w in [[Vector3(1.1, 0.1, 1.1), Vector3(0, 0.05, 0)], [Vector3(0.2, 0.5, 1.1), Vector3(0.45, 0.25, 0)], [Vector3(0.2, 0.5, 1.1), Vector3(-0.45, 0.25, 0)],
			[Vector3(0.7, 0.5, 0.2), Vector3(0, 0.25, 0.45)], [Vector3(0.7, 0.5, 0.2), Vector3(0, 0.25, -0.45)]]:
		var cs := CollisionShape3D.new()
		var box := BoxShape3D.new()
		box.size = w[0]
		cs.shape = box
		cs.position = w[1]
		body.add_child(cs)
		body.add_child(solid(w[0], Color(0.3, 0.3, 0.33), w[1]))
	body.position = at
	add_child(body)
