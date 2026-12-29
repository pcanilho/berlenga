# Caustic photons by need (rendering/pathtracing/caustics_by_need, docs/ideas/water.md): a wide lawn of dry ground with a
# rippled pool in it, a small basin and a far pond, path traced. One launch a state, so both draw the same random numbers.
#
# godot --path docs/bench/caustics_by_need --rendering-driver vulkan --fixed-fps 30 -- [options]
#   --by-need=0       every photon every frame (rendering/pathtracing/caustics_by_need off)
#   --own-pass=0      the photons sent inside the main trace (rendering/pathtracing/caustics_own_pass off)
#   --by-tile=1       a lookup asks first whether a photon landed near it (caustics_lookup_by_tile, off by default)
#   --camera-medium=0 every pixel asks which medium the camera is in (rendering/pathtracing/camera_medium_once off)
#   --out=DIR         where the stills go
#   --spp=N           path tracing samples (default 4)
#   --shaders         the lawn is a ShaderMaterial, and a glass ball (ShaderMaterial, TRANSMISSION) and a refracting block
#                     (StandardMaterial3D) stand at the pool: what a photon meets first decides whether its material runs
#   --only=a,b        some of the shots: dry (no water within 300 m), edge (the pool's rim and the lawn), pool, moving (the
#                     camera walks from the lawn to the pool, three stills on the way), cut (from the lawn straight to the
#                     pool: 2 and 6 frames after), appears (the basin fills in view: 2, 18 and 40 frames after), sun
#                     (the sun turns by 40 degrees over the pool: 2 and 20 frames after), far (the pond 90 m away), lens (the
#                     camera's medium: under water, its edge across the lens, 4 cm over it, and a dive in twelve steps)
# BERLENGA_PT_LEAF_COUNT=N prints the photons sent and left out every N frames (RT_SUN_PHOTON_COUNT), and how many of the
# surfaces they met reported before their material ran (RT_SUN_PHOTON_HIT_COUNT). RT_CAUSTICS_LOOKUP_COUNT: the maps looked
# up at lit points, and how many of them one read answered. RT_CAMERA_MEDIUM_COUNT: rays that ask for the camera's medium.
extends Node3D

var out := ""
var spp := 4
var shaders := false
var only: PackedStringArray = []
var cam := Camera3D.new()
var sun := DirectionalLight3D.new()
var basin := MeshInstance3D.new()
var water: StandardMaterial3D
var frame := 0


func _ready() -> void:
	ProjectSettings.set_setting("rendering/pathtracing/radiance_cache", false) # Not repeatable between launches.
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--by-need="):
			ProjectSettings.set_setting("rendering/pathtracing/caustics_by_need", a.substr(10) != "0")
		elif a.begins_with("--own-pass="):
			ProjectSettings.set_setting("rendering/pathtracing/caustics_own_pass", a.substr(11) != "0")
		elif a.begins_with("--by-tile="):
			ProjectSettings.set_setting("rendering/pathtracing/caustics_lookup_by_tile", a.substr(10) != "0")
		elif a.begins_with("--camera-medium="):
			ProjectSettings.set_setting("rendering/pathtracing/camera_medium_once", a.substr(16) != "0")
		elif a.begins_with("--out="):
			out = a.substr(6)
		elif a.begins_with("--spp="):
			spp = int(a.substr(6))
		elif a == "--shaders":
			shaders = true
		elif a.begins_with("--only="):
			only = a.substr(7).split(",")
	_build()
	_run()


func _process(_delta: float) -> void:
	frame += 1
	water.uv1_offset = Vector3(frame * 0.004, frame * 0.0025, 0.0)


func _box(size: Vector3, pos: Vector3, m: Material) -> void:
	var mi := MeshInstance3D.new()
	var b := BoxMesh.new()
	b.size = size
	mi.mesh = b
	mi.material_override = m
	mi.position = pos
	add_child(mi)


# A hole in the lawn: a floor at -p_depth and four walls.
func _hole(r: Rect2, depth: float, m: Material) -> void:
	var c := r.get_center()
	_box(Vector3(r.size.x + 0.4, 0.2, r.size.y + 0.4), Vector3(c.x, -depth - 0.1, c.y), m)
	_box(Vector3(0.2, depth, r.size.y), Vector3(r.position.x - 0.1, -depth * 0.5, c.y), m)
	_box(Vector3(0.2, depth, r.size.y), Vector3(r.end.x + 0.1, -depth * 0.5, c.y), m)
	_box(Vector3(r.size.x, depth, 0.2), Vector3(c.x, -depth * 0.5, r.position.y - 0.1), m)
	_box(Vector3(r.size.x, depth, 0.2), Vector3(c.x, -depth * 0.5, r.end.y + 0.1), m)


func _surface(mi: MeshInstance3D, r: Rect2) -> void:
	var p := PlaneMesh.new()
	p.size = r.size
	mi.mesh = p
	mi.material_override = water
	mi.position = Vector3(r.get_center().x, -0.05, r.get_center().y)
	add_child(mi)


# The lawn at height 0 as strips round the holes, which lie one behind the other along z.
func _lawn(holes: Array[Rect2], m: Material) -> void:
	var z := -400.0
	for h in holes:
		_box(Vector3(1600, 0.5, h.position.y - z), Vector3(0, -0.25, (h.position.y + z) * 0.5), m)
		var left := h.position.x + 800.0
		var right := 800.0 - h.end.x
		_box(Vector3(left, 0.5, h.size.y), Vector3(-800.0 + left * 0.5, -0.25, h.get_center().y), m)
		_box(Vector3(right, 0.5, h.size.y), Vector3(800.0 - right * 0.5, -0.25, h.get_center().y), m)
		z = h.end.y
	_box(Vector3(1600, 0.5, 400.0 - z), Vector3(0, -0.25, (400.0 + z) * 0.5), m)


func _shader(code: String) -> ShaderMaterial:
	var m := ShaderMaterial.new()
	m.shader = Shader.new()
	m.shader.code = "shader_type spatial;\n" + code
	return m


# --shaders: the lawn's material, and glass of both kinds at the pool's near edge.
func _shader_lawn() -> ShaderMaterial:
	var ball := MeshInstance3D.new()
	ball.mesh = SphereMesh.new()
	ball.material_override = _shader("void fragment() { ALBEDO = vec3(1.0); ROUGHNESS = 0.03; TRANSMISSION = 1.0; IOR = 1.5; }")
	ball.position = Vector3(2.0, 0.7, 4.2)
	add_child(ball)
	var block := StandardMaterial3D.new()
	block.refraction_enabled = true
	block.refraction_scale = 0.05
	block.roughness = 0.05
	_box(Vector3(0.8, 0.8, 0.8), Vector3(0.2, 0.6, 4.2), block)
	return _shader("varying vec3 at;\nvoid vertex() { at = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz; }\n" +
			"void fragment() { ALBEDO = vec3(0.35, 0.4, 0.25) * (0.8 + 0.2 * sin(at.x * 9.0) * sin(at.z * 9.0)); ROUGHNESS = 0.9; }")


func _build() -> void:
	var noise := FastNoiseLite.new()
	noise.seed = 3
	noise.frequency = 0.02
	noise.fractal_octaves = 2
	var img := noise.get_seamless_image(256, 256)
	img.bump_map_to_normal_map(3.0)
	water = StandardMaterial3D.new()
	water.albedo_color = Color(1, 1, 1)
	water.roughness = 0.02
	water.normal_enabled = true
	water.normal_texture = ImageTexture.create_from_image(img)
	water.uv1_triplanar = true
	water.uv1_world_triplanar = true
	water.uv1_scale = Vector3(0.5, 0.5, 0.5)
	water.transmission_enabled = true
	water.transmission_amount = 1.0
	water.transmission_thin_walled = false
	water.transmission_ior = 1.33
	water.transmission_attenuation_color = Color(0.6, 0.85, 0.9)
	water.transmission_attenuation_distance = 4.0
	var grass: Material = _shader_lawn() if shaders else StandardMaterial3D.new()
	if grass is StandardMaterial3D:
		grass.albedo_color = Color(0.35, 0.4, 0.25)
		grass.roughness = 0.9
	var tiles := StandardMaterial3D.new()
	tiles.albedo_color = Color(0.75, 0.75, 0.72)
	tiles.roughness = 0.8
	# Far pond, pool and basin, in the order they lie along z.
	var pond := Rect2(-30, -120, 60, 30)
	var pool := Rect2(-4, -3, 8, 6)
	var small := Rect2(-0.4, 9.0, 0.8, 0.8)
	_lawn([pond, pool, small], grass)
	_hole(pond, 2.0, tiles)
	_hole(pool, 1.5, tiles)
	_hole(small, 0.5, tiles)
	_surface(MeshInstance3D.new(), pond)
	_surface(MeshInstance3D.new(), pool)
	_surface(basin, small)
	basin.visible = false
	for i in 60:
		_box(Vector3(0.3, 1.5, 0.3), Vector3(700.0 + fmod(i * 7.3, 30.0) - 15.0, 0.75, fmod(i * 4.7, 30.0) - 15.0), tiles)
	sun.rotation_degrees = Vector3(-50, 35, 0)
	sun.shadow_enabled = true
	add_child(sun)
	var env := Environment.new()
	env.background_mode = Environment.BG_SKY
	env.sky = Sky.new()
	env.sky.sky_material = ProceduralSkyMaterial.new()
	env.pathtracing_enabled = true
	env.pathtracing_samples_per_pixel = spp
	env.pathtracing_max_bounces = 3
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)
	add_child(cam)
	_dry()


func _dry() -> void:
	cam.look_at_from_position(Vector3(700, 4, 14), Vector3(700, 0, 0))


func _pool() -> void:
	cam.look_at_from_position(Vector3(1.5, 5, 7), Vector3(0, -0.8, 0))


func _lens(height: float) -> void:
	cam.look_at_from_position(Vector3(1.5, height, 2.0), Vector3(-3.0, height, -2.0))


func _wait(n: int) -> void:
	for i in n:
		await RenderingServer.frame_post_draw


func _still(shot: String) -> void:
	print("SHOT ", shot, " frame ", frame)
	if out != "":
		get_viewport().get_texture().get_image().save_png(out.path_join(shot + ".png"))


func _wanted(shot: String) -> bool:
	return only.is_empty() or only.has(shot)


func _run() -> void:
	for i in 600:
		await RenderingServer.frame_post_draw
		if get_viewport().get_render_info(Viewport.RENDER_INFO_TYPE_VISIBLE, Viewport.RENDER_INFO_RT_PENDING_SURFACES) == 0:
			break
	if _wanted("dry"):
		await _wait(24)
		_still("dry")
	if _wanted("cut"):
		_dry()
		await _wait(20)
		_pool()
		await _wait(2)
		_still("cut_2")
		await _wait(4)
		_still("cut_6")
	if _wanted("pool"):
		_pool()
		await _wait(24)
		_still("pool")
	if _wanted("edge"):
		cam.look_at_from_position(Vector3(9, 3, 3), Vector3(4, 0, 0))
		await _wait(24)
		_still("edge")
	if _wanted("moving"):
		for i in 60:
			var x := 40.0 - i * 0.6
			cam.look_at_from_position(Vector3(x + 1.5, 4, 5), Vector3(x - 2.0, 0, 0))
			await _wait(1)
			if i in [30, 45, 59]:
				_still("moving_%d" % i)
	if _wanted("sun"):
		_pool()
		await _wait(20)
		sun.rotation_degrees.y += 40.0
		await _wait(2)
		_still("sun_2")
		await _wait(18)
		_still("sun_20")
		sun.rotation_degrees.y -= 40.0
	if _wanted("appears"):
		cam.look_at_from_position(Vector3(0.6, 1.6, 11.2), Vector3(0, -0.2, 9.4))
		await _wait(24)
		basin.visible = true
		await _wait(2)
		_still("appears_2")
		await _wait(16)
		_still("appears_18")
		await _wait(22)
		_still("appears_40")
	if _wanted("far"):
		cam.look_at_from_position(Vector3(0, 12, -10), Vector3(0, -2, -100))
		await _wait(24)
		_still("far")
	if _wanted("lens"):
		for shot in [["under", -0.8], ["line", -0.05], ["over", -0.01]]:
			_lens(shot[1])
			await _wait(24)
			_still("lens_" + shot[0])
		for i in 12:
			_lens(0.4 - i * 0.1)
			await _wait(1)
			_still("lens_dive_%d" % i)
	get_tree().quit()
