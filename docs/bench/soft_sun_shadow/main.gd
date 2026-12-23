extends Node3D
## The penumbra of a sun with a size: a slab's straight edge over flat ground, the sun overhead. An edge p_height above
## the ground blurs over p_height * 2 tan(angular diameter / 2), and a round sun's 10 to 90 percent of light lies in 0.687
## of that. The whole scene is then moved, camera and all: the shadow must stay the same.
##
##   godot --path docs/bench/soft_sun_shadow -- [--angle=4] [--out=PREFIX]
##   ... -- --picture=FILE.png [--pt] [--angle=4]   a railing, a post, an awning and a wall under a high light; path traced
##       with --pt, which is the reference for the raster picture
##   ... -- --picture=FILE.png --slats [--pt]   a low wide box under high slats: the box's own shadow must stay dark where
##       the slats, far above it, count among its blockers

const EYE := 2.0 # The camera's height over the ground, under the slab.
const HEIGHTS := [3.0, 6.0, 12.0]
const OFFSETS := [Vector3(0, 0, 0), Vector3(0, 30, 0), Vector3(0, -30, 0), Vector3(200, 0, 0), Vector3(0, 300, 0)]

var angle := 4.0
var out := ""
var picture := ""
var traced := false
var slats := false
var world := Node3D.new()
var slab := MeshInstance3D.new()


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--angle="):
			angle = float(a.substr(8))
		elif a.begins_with("--out="):
			out = a.substr(6)
		elif a.begins_with("--picture="):
			picture = a.substr(10)
		elif a == "--pt":
			traced = true
		elif a == "--slats":
			slats = true
	add_child(world)
	var white := StandardMaterial3D.new()
	white.roughness = 1.0
	white.metallic_specular = 0.0
	var ground := MeshInstance3D.new()
	var plane := PlaneMesh.new()
	plane.size = Vector2(60, 60)
	ground.mesh = plane
	ground.material_override = white
	world.add_child(ground)
	var box := BoxMesh.new()
	box.size = Vector3(20, 0.1, 40)
	slab.mesh = box
	world.add_child(slab)
	var cam := Camera3D.new()
	cam.fov = 60
	cam.position = Vector3(0, EYE, 0)
	cam.rotation_degrees = Vector3(-90, 0, 0)
	world.add_child(cam)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-90, 0, 0)
	sun.shadow_enabled = true
	sun.light_angular_distance = angle
	sun.shadow_normal_bias = 0.0
	sun.directional_shadow_mode = DirectionalLight3D.SHADOW_ORTHOGONAL
	sun.directional_shadow_max_distance = 10.0
	sun.light_energy = 0.8
	world.add_child(sun)
	var env := WorldEnvironment.new()
	env.environment = Environment.new()
	env.environment.background_mode = Environment.BG_COLOR
	add_child(env)
	if picture.is_empty():
		_run()
	else:
		_picture(white, cam, sun, env.environment)


func _run() -> void:
	var bad := 0
	for h: float in HEIGHTS:
		slab.position = Vector3(-10, h, 0)
		var want := 0.687 * h * 2.0 * tan(deg_to_rad(angle * 0.5))
		for o: Vector3 in OFFSETS:
			world.position = o
			for i in 6:
				await RenderingServer.frame_post_draw
			var img := get_viewport().get_texture().get_image()
			if not out.is_empty():
				img.save_png("%s_%d_%d_%d.png" % [out, h, o.x, o.y])
			# The light along x, averaged over the middle rows.
			var w := img.get_width()
			var rows := img.get_height() / 2
			var light := PackedFloat32Array()
			for x in w:
				var sum := 0.0
				for y in range(rows / 2, rows / 2 + rows):
					sum += img.get_pixel(x, y).srgb_to_linear().g
				light.append(sum / rows)
			var top := light[w - 1]
			var from := 0.0
			var to := 0.0
			for x in range(1, w):
				if light[x - 1] < 0.1 * top and light[x] >= 0.1 * top:
					from = x
				if to == 0.0 and light[x - 1] < 0.9 * top and light[x] >= 0.9 * top:
					to = x
			var metres := 2.0 * EYE * tan(deg_to_rad(30.0)) / img.get_height()
			var got := (to - from) * metres
			var ok := absf(got - want) < 0.15 * want
			bad += 0 if ok else 1
			print("SOFT_SUN height %.0f m, moved %s: 10 to 90 %% over %.3f m, the sun's geometry gives %.3f m %s" % [h, o, got, want, "PASS" if ok else "FAIL"])
	print("SOFT_SUN_RESULT ", "PASS" if bad == 0 else "FAIL (%d)" % bad)
	get_tree().quit(0 if bad == 0 else 1)


func _block(p_size: Vector3, p_at: Vector3, p_material: Material) -> void:
	var node := MeshInstance3D.new()
	var box := BoxMesh.new()
	box.size = p_size
	node.mesh = box
	node.position = p_at
	node.material_override = p_material
	world.add_child(node)


func _picture(p_material: Material, p_cam: Camera3D, p_sun: DirectionalLight3D, p_env: Environment) -> void:
	slab.hide()
	if slats:
		_block(Vector3(3, 0.1, 2), Vector3(0.4, 0.55, -1.0), p_material) # A low table top.
		for i in 40: # Slats, half of the sky between them.
			_block(Vector3(0.2, 0.05, 16), Vector3(-8.0 + i * 0.4, 9.0, 2.0), p_material)
	else:
		_block(Vector3(8, 6, 0.3), Vector3(0, 3, -4), p_material) # A wall.
		_block(Vector3(3, 0.06, 1.6), Vector3(1.6, 2.6, -3.05), p_material) # An awning on it.
		_block(Vector3(0.14, 5, 0.14), Vector3(-1.6, 2.5, -1.6), p_material) # A post.
		_block(Vector3(1.2, 0.1, 0.25), Vector3(-1.1, 4.95, -1.6), p_material)
		for i in 14: # A railing.
			_block(Vector3(0.03, 1.0, 0.03), Vector3(-0.3 + i * 0.2, 0.5, -0.6), p_material)
		_block(Vector3(2.7, 0.05, 0.05), Vector3(1.0, 1.02, -0.6), p_material)
	p_cam.position = Vector3(0.4, 1.7, 3.6)
	p_cam.rotation_degrees = Vector3(-12, 0, 0)
	p_sun.rotation_degrees = Vector3(-62, 25, 0)
	p_sun.shadow_normal_bias = 1.0
	p_sun.light_energy = 0.45
	p_sun.directional_shadow_mode = DirectionalLight3D.SHADOW_PARALLEL_4_SPLITS
	p_sun.directional_shadow_max_distance = 60.0
	p_env.background_color = Color(0.25, 0.28, 0.34)
	p_env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	p_env.ambient_light_color = Color(0.25, 0.28, 0.34)
	p_env.pathtracing_enabled = traced
	p_env.pathtracing_samples_per_pixel = 64
	p_env.pathtracing_max_bounces = 0 # The sun and the ambient colour only, as in raster.
	for i in 12:
		await RenderingServer.frame_post_draw
	while traced and not RenderingServer.is_pathtracing_ready(): # The pipeline compiles; until then the frames are raster.
		await RenderingServer.frame_post_draw
	for i in 4:
		await RenderingServer.frame_post_draw
	get_viewport().get_texture().get_image().save_png(picture)
	get_tree().quit()
