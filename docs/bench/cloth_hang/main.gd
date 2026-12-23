extends Node3D
# Hanging cloth on the CPU solver, for before/after stills of a cloth solver change: a curtain hung by its top
# edge, a banner by its two top corners and a flag by its left edge in a steady 5 m/s wind. Run at a fixed 30 fps
# (the clip is the same every run), then the sim is frozen and a still saved, raster or path traced.
#
# godot --path docs/bench/cloth_hang --rendering-driver vulkan --fixed-fps 30 -- [options]
#   --secs=S       simulated seconds before the still (4)
#   --out=PATH     where the still goes (user://cloth_hang.png)
#   --pt           path trace the still (the run itself raster)


var secs := 4.0
var out := "user://cloth_hang.png"
var pt := false

func _cloth(size: Vector2, cols: int, rows: int, pin: int, color: Color, at: Vector3) -> Node3D:
	var c: Node3D = ClassDB.instantiate("PhysXCloth3D")
	c.set("simulation_mode", 2) # CPU: the solver under test
	c.set("grid_size", size)
	c.set("grid_columns", cols)
	c.set("grid_rows", rows)
	c.set("pin_mode", pin)
	c.set("weather_wind", false)
	c.set("wind_turbulence", 0.0)
	var m := StandardMaterial3D.new()
	m.albedo_color = color
	m.roughness = 0.85
	m.cull_mode = BaseMaterial3D.CULL_DISABLED
	c.set("material_override", m)
	add_child(c)
	c.global_position = at
	return c

func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--secs="): secs = float(a.get_slice("=", 1))
		elif a.begins_with("--out="): out = a.get_slice("=", 1)
		elif a == "--pt": pt = true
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
	env.environment.pathtracing_samples_per_pixel = 16
	add_child(env)
	var ground := MeshInstance3D.new()
	var pm := PlaneMesh.new()
	pm.size = Vector2(20, 20)
	ground.mesh = pm
	add_child(ground)
	var cloths := [
		_cloth(Vector2(1.0, 1.4), 41, 57, 1, Color(0.55, 0.12, 0.1), Vector3(-1.3, 1.9, 0)), # curtain: top edge
		_cloth(Vector2(0.9, 0.6), 37, 25, 2, Color(0.15, 0.3, 0.55), Vector3(0.0, 1.9, 0)), # banner: top corners
		_cloth(Vector2(0.9, 0.6), 37, 25, 3, Color(0.85, 0.8, 0.65), Vector3(1.3, 1.6, 0)), # flag: left edge
	]
	cloths[2].set("wind", Vector3(5, 0, -1))
	var cam := Camera3D.new()
	add_child(cam)
	cam.look_at_from_position(Vector3(0, 1.4, 4.2), Vector3(0, 1.25, 0))
	cam.fov = 50
	cam.current = true
	var frames := int(secs * 30.0)
	for f in frames:
		await get_tree().physics_frame
	for c in cloths:
		c.set("simulating", false)
	if pt:
		env.environment.pathtracing_enabled = true
		for i in 8:
			await RenderingServer.frame_post_draw
	for i in 2:
		await RenderingServer.frame_post_draw
	get_viewport().get_texture().get_image().save_png(out)
	print("saved ", out)
	get_tree().quit()
