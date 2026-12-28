extends Node3D
# Smoke shadows of omni and spot lights (docs/ideas/smoke-shadows-lamps.md).
#   --test            the map against the exact transmittance of its puffs, summed along each pixel's ray from the lamp:
#                     a white ball lit from inside, seen from several places, so both halves of the map and their seam
#                     are read. Also: surfaces before the smoke, the light's switch, and a change of lamps fading in.
#                     Run it with --fixed-fps 60. Ends with PASS or FAIL.
#   --shots=a,b       stills and times of a night yard: off (no light asks for a shadow), lamps
#   --lamps=N         lamps in the yard (default 3: two omni lights and a spot light), --particles=N in each plume (300)
#   --frames=N        warm-up frames before each shot (default 60), --time-frames=N frames timed (default 200)
#   --res=WxH, --out=path.png (stills as path_<shot>.png)
# Prints LAMP_SMOKE shot NAME frame F ms gpu G ms pass P ms.

const BASE := "rendering/lights_and_shadows/smoke_shadows/"
const PUFF_RADIUS := 0.5

var kv := {}
var cam := Camera3D.new()
var failures := 0


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		var p: PackedStringArray = a.trim_prefix("--").split("=", true, 1)
		kv[p[0]] = p[1] if p.size() > 1 else "1"
	DisplayServer.window_set_vsync_mode(DisplayServer.VSYNC_DISABLED)
	Engine.max_fps = 0
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color.BLACK
	env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.ambient_light_energy = 0.0
	env.reflected_light_source = Environment.REFLECTION_SOURCE_DISABLED
	env.tonemap_mode = Environment.TONE_MAPPER_LINEAR
	cam.environment = env
	add_child(cam)
	if kv.has("test"):
		await _test()
		print("LAMP_SMOKE ", "PASS" if failures == 0 else "FAIL (%d)" % failures)
	else:
		await _shots(env)
	get_tree().quit(0 if failures == 0 else 1)


func _check(what: String, ok: bool, detail: String) -> void:
	print("LAMP_SMOKE %s %s: %s" % ["ok" if ok else "FAILED", what, detail])
	if not ok:
		failures += 1


func _picture(frames := 3) -> Image:
	for i in frames:
		await RenderingServer.frame_post_draw
	return get_viewport().get_texture().get_image()


# Puffs that cast a smoke shadow and are not seen themselves. puffs: [centre, radius, alpha].
func _puffs(puffs: Array, density: float) -> MultiMeshInstance3D:
	var hidden := Shader.new()
	hidden.code = "shader_type spatial; render_mode unshaded; void fragment() { ALPHA = 0.0; }"
	var mat := ShaderMaterial.new()
	mat.shader = hidden
	var quad := QuadMesh.new()
	quad.size = Vector2(2.0 * PUFF_RADIUS, 2.0 * PUFF_RADIUS)
	quad.material = mat
	var mm := MultiMesh.new()
	mm.transform_format = MultiMesh.TRANSFORM_3D
	mm.use_colors = true
	mm.mesh = quad
	mm.instance_count = puffs.size()
	for i in puffs.size():
		mm.set_instance_transform(i, Transform3D(Basis.from_scale(Vector3.ONE * (puffs[i][1] / PUFF_RADIUS)), puffs[i][0]))
		mm.set_instance_color(i, Color(1, 1, 1, puffs[i][2]))
	var node := MultiMeshInstance3D.new()
	node.multimesh = mm
	node.transmittance_shadow_density = density
	node.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	return node


# Transmittance from the lamp to p_point: each puff a Gaussian of half its radius, brought down to nothing at its radius.
func _exact(puffs: Array, density: float, lamp: Vector3, point: Vector3) -> float:
	var to := point - lamp
	var len := to.length()
	var ray := to / len
	var depth := 0.0
	for p in puffs:
		var c: Vector3 = (p[0] - lamp) / p[1]
		var along := c.dot(ray)
		var d2 := c.length_squared() - along * along
		if d2 > 1.0 or along < -1.0:
			continue
		# The Gaussian's share between the lamp and the surface, sigma half a radius.
		var share := clampf(_normal((len / p[1] - along) * 2.0) - _normal(-along * 2.0), 0.0, 1.0)
		depth += density * p[2] * (exp(-2.0 * d2) - exp(-2.0)) / (1.0 - exp(-2.0)) * share
	return exp(-depth)


func _normal(x: float) -> float: # The normal distribution's integral (a logistic fit, within 0.0002).
	return 1.0 / (1.0 + exp(-0.07056 * x * x * x - 1.5976 * x))


# The picture with the light's switch on over the one with it off, against the exact transmittance.
func _compare(what: String, light: Light3D, puffs: Array, density: float, ball: float, views: Array, limit: float) -> void:
	var sum := 0.0
	var worst := 0.0
	var count := 0
	var dark := 1.0
	for view in views:
		cam.look_at_from_position(view[0], view[1], Vector3.UP if absf((view[1] - view[0]).normalized().y) < 0.9 else Vector3.RIGHT)
		light.smoke_shadow_enabled = false
		var off := await _picture()
		light.smoke_shadow_enabled = true
		var on := await _picture()
		if kv.has("out"):
			on.save_png("%s_%s_%d.png" % [String(kv["out"]).get_basename(), what.validate_filename().replace(" ", "_"), views.find(view)])
		var n := off.get_size()
		for y in range(2, n.y, 5):
			for x in range(2, n.x, 5):
				var lit := off.get_pixel(x, y).srgb_to_linear().g
				if lit < 0.1:
					continue
				var from := cam.project_ray_origin(Vector2(x + 0.5, y + 0.5))
				var dir := cam.project_ray_normal(Vector2(x + 0.5, y + 0.5))
				var b := from.dot(dir)
				var hit := from + dir * (-b + sqrt(b * b - from.length_squared() + ball * ball))
				var got := on.get_pixel(x, y).srgb_to_linear().g / lit
				var want := _exact(puffs, density, light.position, hit)
				dark = minf(dark, want)
				var e := absf(got - want)
				sum += e * e
				worst = maxf(worst, e)
				count += 1
	var rmse := sqrt(sum / maxf(count, 1))
	_check(what, count > 500 and rmse < limit, "rmse %.4f (limit %.3f) worst %.3f darkest %.3f pixels %d" % [rmse, limit, worst, dark, count])


func _test() -> void:
	get_window().size = Vector2i(320, 320)
	cam.fov = 90
	var room := MeshInstance3D.new()
	var sphere := SphereMesh.new()
	sphere.radius = 1.0
	sphere.height = 2.0
	sphere.radial_segments = 256
	sphere.rings = 128
	sphere.flip_faces = true
	var white := StandardMaterial3D.new()
	white.roughness = 1.0
	white.metallic_specular = 0.0
	sphere.material = white
	room.mesh = sphere
	add_child(room)

	# Round the lamp: ahead (-z), behind, across the seam (z = 0), at the poles, two in line, a thin and a small one.
	var puffs := [
		[Vector3(0, 0, -3), 0.8, 1.0], [Vector3(0.5, 0.2, 3), 0.8, 1.0], [Vector3(3, 0, 0), 0.9, 1.0], [Vector3(-3, 0.3, 0.1), 0.7, 0.6],
		[Vector3(0, 3, 0), 0.8, 1.0], [Vector3(0, -2, -0.5), 0.6, 1.0], [Vector3(1.6, 1.6, -1.6), 0.5, 1.0], [Vector3(2.4, 2.4, -2.4), 0.8, 0.5],
		[Vector3(-1.5, -1.0, 2.0), 0.35, 1.0], [Vector3(-2.2, 1.5, -2.2), 1.2, 0.3],
	]
	var node := _puffs(puffs, 1.5)
	add_child(node)
	var omni := OmniLight3D.new()
	omni.omni_range = 12.0
	omni.omni_attenuation = 0.0
	omni.light_energy = 0.7
	omni.light_specular = 0.0
	add_child(omni)
	var spot := SpotLight3D.new()
	spot.spot_range = 12.0
	spot.spot_attenuation = 0.0
	spot.spot_angle_attenuation = 0.0001
	spot.light_energy = 0.7
	spot.light_specular = 0.0

	var o := Vector3.ZERO
	var around := [[o, Vector3.FORWARD], [o, Vector3.BACK], [o, Vector3.RIGHT], [o, Vector3.LEFT], [o, Vector3.UP], [o, Vector3.DOWN]]
	room.scale = Vector3.ONE * 6.0
	await _picture(10)
	await _compare("omni, behind the smoke", omni, puffs, 1.5, 6.0, around, 0.01)
	await _compare("omni, seen from the side", omni, puffs, 1.5, 6.0, [[Vector3(2, 3, 2), Vector3(-1, -2, -3)], [Vector3(-3, 1, -2), Vector3(3, 0, 1)]], 0.01)
	omni.position = Vector3(0.4, -0.3, 0.6)
	omni.rotation_degrees = Vector3(20, 130, 40)
	await _compare("omni, moved and turned", omni, puffs, 1.5, 6.0, around, 0.01)
	omni.position = Vector3(2.7, 0, 0.1)
	await _compare("omni, inside a puff", omni, puffs, 1.5, 6.0, around, 0.02)
	omni.position = o
	omni.rotation = o
	room.scale = Vector3.ONE * 1.2
	await _compare("omni, before the smoke", omni, puffs, 1.5, 1.2, around, 0.02)
	room.scale = Vector3.ONE * 3.0
	await _compare("omni, in the smoke", omni, puffs, 1.5, 3.0, around, 0.03)
	room.scale = Vector3.ONE * 6.0
	omni.visible = false
	add_child(spot)
	for angle in [25.0, 60.0, 74.0, 110.0]:
		spot.spot_angle = angle
		spot.rotation_degrees = Vector3(10, 0, 30)
		await _compare("spot, %d degrees" % angle, spot, puffs, 1.5, 6.0, [around[0], around[2], around[4]], 0.01)
	spot.queue_free()
	node.queue_free()
	room.queue_free()
	omni.queue_free()
	await _test_change()


# Five lamps in a row and four maps: the fifth gets one when it becomes the brightest, and its shadow fades in.
func _test_change() -> void:
	var floor_mesh := PlaneMesh.new()
	floor_mesh.size = Vector2(60, 10)
	var ground := MeshInstance3D.new()
	ground.mesh = floor_mesh
	add_child(ground)
	var lamps: Array[OmniLight3D] = []
	for i in 5:
		var at := Vector3(-16 + i * 8, 0, 0)
		add_child(_puffs([[at + Vector3(0, 1.5, 0), 0.8, 1.0]], 3.0))
		var lamp := OmniLight3D.new()
		lamp.position = at + Vector3(0, 3, 0)
		lamp.omni_range = 5.0
		lamp.light_energy = 1.0 if i < 4 else 0.5
		lamp.light_specular = 0.0
		lamp.smoke_shadow_enabled = true
		add_child(lamp)
		lamps.append(lamp)
	cam.look_at_from_position(Vector3(0, 20, 20), Vector3.ZERO)
	cam.fov = 80
	await _picture(5)
	var spot_at := cam.unproject_position(Vector3(16, 0, 0))
	var beside := cam.unproject_position(Vector3(16, 0, 3))
	var ratio := func(img: Image) -> float:
		return img.get_pixelv(Vector2i(spot_at)).srgb_to_linear().g / maxf(img.get_pixelv(Vector2i(beside)).srgb_to_linear().g, 0.001)
	var open: float = ratio.call(await _picture())
	lamps[4].light_energy = 1.6
	var steps: Array[float] = []
	for f in 90:
		steps.append(ratio.call(await _picture(1)))
	var largest := 0.0
	for f in range(1, steps.size()):
		largest = maxf(largest, absf(steps[f] - steps[f - 1]))
	var change: float = open - steps[-1]
	_check("a lamp's turn for a map", change > 0.5 * open and largest < 0.12 * change, "beneath over beside %.3f to %.3f, largest step %.3f" % [open, steps[-1], largest])


func _shots(env: Environment) -> void:
	var res: PackedStringArray = String(kv.get("res", "%dx%d" % [get_window().size.x, get_window().size.y])).split("x")
	get_window().size = Vector2i(int(res[0]), int(res[1]))
	env.tonemap_mode = Environment.TONE_MAPPER_FILMIC
	env.ambient_light_color = Color(0.35, 0.45, 0.7)
	env.ambient_light_energy = 0.08
	for b in [[Vector3(40, 0.2, 40), Vector3(0, -0.1, 0)], [Vector3(14, 6, 0.4), Vector3(0, 3, -5)], [Vector3(0.4, 6, 12), Vector3(-7, 3, 1)], [Vector3(1, 1, 1), Vector3(3.4, 0.5, -2)]]:
		var box := BoxMesh.new()
		box.size = b[0]
		var mat := StandardMaterial3D.new()
		mat.albedo_color = Color(0.55, 0.52, 0.48)
		mat.roughness = 0.9
		box.material = mat
		var node := MeshInstance3D.new()
		node.mesh = box
		node.position = b[1]
		add_child(node)

	var lights: Array[Light3D] = []
	for i in int(kv.get("lamps", "3")):
		var light: Light3D
		if i % 3 == 2:
			light = SpotLight3D.new()
			light.spot_range = 14.0
			light.spot_angle = 38.0
			light.light_energy = 14.0
			light.light_color = Color(0.75, 0.85, 1.0)
			light.look_at_from_position(Vector3(6.5, 4.0, 4.5 - i / 3), Vector3(-1.0, 0.8, -2.5))
		else:
			light = OmniLight3D.new()
			light.omni_range = 12.0
			light.light_energy = 4.0
			light.light_color = Color(1.0, 0.75, 0.45)
			light.position = [Vector3(-3.5, 3.0, 1.5), Vector3(2.0, 3.6, -0.5)][i % 2] + Vector3(0, 0, i / 3)
		light.shadow_enabled = true
		add_child(light)
		lights.append(light)

	var gradient := Gradient.new()
	gradient.colors = PackedColorArray([Color.WHITE, Color(1, 1, 1, 0)])
	var disc := GradientTexture2D.new()
	disc.gradient = gradient
	disc.fill = GradientTexture2D.FILL_RADIAL
	disc.fill_from = Vector2(0.5, 0.5)
	disc.fill_to = Vector2(0.5, 0.0)
	var smoke := StandardMaterial3D.new()
	smoke.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	smoke.albedo_texture = disc
	smoke.albedo_color = Color(0.8, 0.8, 0.8, 0.35)
	smoke.vertex_color_use_as_albedo = true
	smoke.billboard_mode = BaseMaterial3D.BILLBOARD_PARTICLES
	var quad := QuadMesh.new()
	quad.size = Vector2(0.9, 0.9)
	quad.material = smoke
	for x in [-1.8, 1.6]:
		var plume := GPUParticles3D.new()
		plume.amount = int(kv.get("particles", "300"))
		plume.lifetime = 5.0
		plume.preprocess = 5.0
		plume.use_fixed_seed = true
		plume.seed = 5
		plume.position = Vector3(x, 0.2, -0.5)
		plume.visibility_aabb = AABB(Vector3(-3, -1, -3), Vector3(6, 8, 6))
		plume.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
		plume.transmittance_shadow_density = 0.25
		var pm := ParticleProcessMaterial.new()
		pm.direction = Vector3.UP
		pm.spread = 9.0
		pm.initial_velocity_min = 0.7
		pm.initial_velocity_max = 1.1
		pm.gravity = Vector3.ZERO
		pm.scale_min = 0.6
		pm.scale_max = 1.4
		plume.process_material = pm
		plume.draw_pass_1 = quad
		add_child(plume)
	cam.look_at_from_position(Vector3(1.5, 3.4, 9.0), Vector3(-0.6, 1.6, -1.5))
	cam.fov = 60

	RenderingServer.viewport_set_measure_render_time(get_viewport().get_viewport_rid(), true)
	RenderingServer.set_frame_profiling_enabled(true)
	var drawn := 0.0
	for shot in String(kv.get("shots", "off,lamps,off,lamps")).split(","):
		for light in lights:
			light.smoke_shadow_enabled = shot == "lamps"
		for f in int(kv.get("frames", "60")):
			await RenderingServer.frame_post_draw
		var n := int(kv.get("time-frames", "200"))
		var t0 := Time.get_ticks_usec()
		var gpu := 0.0
		var pass_ms := 0.0
		for f in n:
			await RenderingServer.frame_post_draw
			gpu += RenderingServer.viewport_get_measured_render_time_gpu(get_viewport().get_viewport_rid())
			pass_ms += _pass_ms()
		print("LAMP_SMOKE shot %s frame %.3f ms gpu %.3f ms pass %.3f ms" % [shot, (Time.get_ticks_usec() - t0) / 1000.0 / maxi(n, 1), gpu / maxi(n, 1), pass_ms / maxi(n, 1)])
		if shot == "lamps":
			drawn += pass_ms
		(await _picture(1)).save_png("user://lamp_smoke_%s.png" % shot)
	print("PHONE_SCENE lamp_smoke ", "PASS" if drawn > 0.0 else "FAIL no lamp map was drawn")


# The maps' GPU time from their timestamps (effects/smoke_shadow.cpp), 0 when no map was drawn.
func _pass_ms() -> float:
	var rd := RenderingServer.get_rendering_device()
	if rd == null:
		return 0.0
	var begin := -1.0
	for i in rd.get_captured_timestamps_count():
		var tn := rd.get_captured_timestamp_name(i)
		if tn == "Lamp Smoke Shadows Begin":
			begin = rd.get_captured_timestamp_gpu_time(i)
		elif tn == "Lamp Smoke Shadows End" and begin >= 0.0:
			return (rd.get_captured_timestamp_gpu_time(i) - begin) / 1.0e6
	return 0.0
