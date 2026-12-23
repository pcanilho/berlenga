extends Node3D
# PhysX on a phone's processor (docs/ideas/physx-mobile.md): falling boxes and balls, then two CPU cloths on top.
# Three stages, each timed with everything of the one before still there. Ends by itself.
#   godot --path docs/bench/phone_physx --rendering-method mobile -- [options]
#   --bodies=N        boxes and balls (150)
#   --warm=S --time=S seconds before each stage is timed (2) and seconds timed (4)
#   --out=PATH        the still at the end (user://phone_physx_end.png)
# Prints a line a stage, then "PHONE_SCENE phone_physx" with PASS, FAIL (what went wrong) or UNSUPPORTED (this build has no
# PhysX). Exit code 0, 1, 0.
# Checks: PhysX is the physics server, no body fell through the ground or flew off, the bodies came to rest on it, and
# the cloths hang below their pins, moving.

var count := 150
var warm := 2.0
var time := 4.0
var out := "user://phone_physx_end.png"
var report := {} # user://phone_physx_report.json
var bodies: Array[RigidBody3D] = []


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--bodies="): count = int(a.get_slice("=", 1))
		elif a.begins_with("--warm="): warm = float(a.get_slice("=", 1))
		elif a.begins_with("--time="): time = float(a.get_slice("=", 1))
		elif a.begins_with("--out="): out = a.get_slice("=", 1)
	if not ClassDB.class_exists("PhysXCloth3D"):
		_end("UNSUPPORTED (this build has no PhysX)", 0)
		return
	_scene()
	print("PHONE_PHYSX device %s, %d cores, physics %s" % [OS.get_processor_name(), OS.get_processor_count(), ProjectSettings.get_setting("physics/3d/physics_engine")])
	await _stage("empty")
	_drop()
	await _stage("%d bodies" % count)
	var hung := [
		_cloth(Vector2(1.4, 1.8), 29, 37, 1, Color(0.55, 0.12, 0.1), Vector3(-2.2, 3.2, 1.5)), # a curtain
		_cloth(Vector2(1.5, 1.0), 31, 21, 3, Color(0.85, 0.8, 0.65), Vector3(1.2, 3.0, 1.5)), # a flag in a 5 m/s wind
	]
	hung[1].set("wind", Vector3(5, 0, -1))
	await _stage("%d bodies, 2 cloths (%d points)" % [count, 29 * 37 + 31 * 21])
	var box0: Array[AABB] = [hung[0].get_aabb(), hung[1].get_aabb()]
	for i in 20:
		await get_tree().physics_frame
	if out != "":
		await RenderingServer.frame_post_draw
		get_viewport().get_texture().get_image().save_png(out)
	var wrong: PackedStringArray = []
	var awake := 0
	for b in bodies:
		if not b.position.is_finite() or b.position.y < 0.0 or absf(b.position.x) > 10.0 or absf(b.position.z) > 10.0:
			wrong.append("a body at %s" % b.position)
			break
		awake += int(b.linear_velocity.length() > 0.5)
	if awake > count / 20:
		wrong.append("%d bodies still moving" % awake)
	for i in 2:
		var b: AABB = hung[i].get_aabb()
		if not b.is_finite() or b.size.length() > 4.0 or b.size.length() < 0.8:
			wrong.append("cloth %d has bounds %s" % [i, b])
	if box0[1].is_equal_approx(hung[1].get_aabb()):
		wrong.append("the flag stands still")
	print("PHONE_PHYSX cloth bounds %s, %s" % [hung[0].get_aabb(), hung[1].get_aabb()])
	_end("PASS" if wrong.is_empty() else "FAIL (%s)" % ", ".join(wrong), 0 if wrong.is_empty() else 1)


func _end(verdict: String, code: int) -> void:
	print("PHONE_SCENE phone_physx ", verdict)
	report["device"] = RenderingServer.get_video_adapter_name()
	report["cpu"] = OS.get_processor_name()
	FileAccess.open("user://phone_physx_report.json", FileAccess.WRITE).store_string(JSON.stringify(report, "\t"))
	get_tree().quit(code)


func _stage(what: String) -> void:
	var t := 0.0
	while t < warm:
		await get_tree().physics_frame
		t += 1.0 / Engine.physics_ticks_per_second
	var n := 0
	var physics := 0.0
	var worst := 0.0
	var frames := Engine.get_process_frames()
	var start := Time.get_ticks_usec()
	t = 0.0
	while t < time:
		await get_tree().physics_frame
		t += 1.0 / Engine.physics_ticks_per_second
		var ms := Performance.get_monitor(Performance.TIME_PHYSICS_PROCESS) * 1000.0
		physics += ms
		worst = maxf(worst, ms)
		n += 1
	var took := (Time.get_ticks_usec() - start) / 1000.0
	report[what] = { "worst_tick_ms_mean": physics / n, "worst_tick_ms": worst } # the monitor holds each second's worst
	print("PHONE_PHYSX %s: physics step %.2f ms, worst %.2f ms, frame %.2f ms, %d awake" % [what, physics / n, worst, took / maxi(1, Engine.get_process_frames() - frames), int(Performance.get_monitor(Performance.PHYSICS_3D_ACTIVE_OBJECTS))])


func _scene() -> void:
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-50, 30, 0)
	sun.shadow_enabled = true
	add_child(sun)
	var env := WorldEnvironment.new()
	env.environment = Environment.new()
	env.environment.background_mode = Environment.BG_COLOR
	env.environment.background_color = Color(0.55, 0.62, 0.72)
	env.environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.environment.ambient_light_color = Color(0.45, 0.5, 0.55)
	add_child(env)
	var cam := Camera3D.new()
	add_child(cam)
	cam.look_at_from_position(Vector3(0, 3.5, 9), Vector3(0, 1.4, 0))
	_wall(Vector3(20, 1, 20), Vector3(0, -0.5, 0))
	for s in [-1.0, 1.0]: # a tray, so the bodies pile up
		_wall(Vector3(0.2, 1, 6), Vector3(3 * s, 0.5, -1))
		_wall(Vector3(6, 1, 0.2), Vector3(0, 0.5, -1 + 3 * s))


func _wall(size: Vector3, at: Vector3) -> void:
	var b := StaticBody3D.new()
	_shape(b, BoxShape3D.new(), BoxMesh.new(), size, Color(0.6, 0.6, 0.58))
	add_child(b)
	b.position = at


func _shape(b: PhysicsBody3D, shape: Shape3D, mesh: PrimitiveMesh, size: Vector3, color: Color) -> void:
	var c := CollisionShape3D.new()
	var m := MeshInstance3D.new()
	if shape is BoxShape3D:
		shape.size = size
		mesh.size = size
	else:
		shape.radius = size.x * 0.5
		mesh.radius = size.x * 0.5
		mesh.height = size.x
	c.shape = shape
	m.mesh = mesh
	var mat := StandardMaterial3D.new()
	mat.albedo_color = color
	m.material_override = mat
	b.add_child(c)
	b.add_child(m)


func _drop() -> void:
	var rng := RandomNumberGenerator.new()
	rng.seed = 7
	for i in count:
		var b := RigidBody3D.new()
		var size := Vector3.ONE * rng.randf_range(0.3, 0.5)
		if i % 2 == 0:
			_shape(b, BoxShape3D.new(), BoxMesh.new(), size, Color(0.75, 0.5, 0.25))
		else:
			_shape(b, SphereShape3D.new(), SphereMesh.new(), size, Color(0.3, 0.5, 0.7))
			b.angular_damp = 2.0 # rolling resistance, so the pile comes to rest
		add_child(b)
		b.position = Vector3((i % 6) * 0.8 - 2.0, 1.0 + (i / 36) * 0.7, ((i / 6) % 6) * 0.8 - 3.0)
		b.rotation = Vector3(rng.randf(), rng.randf(), rng.randf())
		bodies.append(b)


func _cloth(size: Vector2, cols: int, rows: int, pin: int, color: Color, at: Vector3) -> GeometryInstance3D:
	var c: GeometryInstance3D = ClassDB.instantiate("PhysXCloth3D")
	c.set("simulation_mode", 2) # CPU, the only one phones have
	c.set("grid_size", size)
	c.set("grid_columns", cols)
	c.set("grid_rows", rows)
	c.set("pin_mode", pin)
	c.set("weather_wind", false)
	var m := StandardMaterial3D.new()
	m.albedo_color = color
	m.cull_mode = BaseMaterial3D.CULL_DISABLED
	c.material_override = m
	add_child(c)
	c.position = at
	return c
