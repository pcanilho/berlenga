# Sunlight mirrored by water onto a wall (PhysXWaterSurface3D.reflected_light_enabled, BaseMaterial3D.water_light;
# docs/ideas/water-light.md): a wall stands in a small sea and faces a low sun, a slab over the water shades part of it.
#
# godot --path docs/bench/water_light --rendering-method mobile --fixed-fps 30 -- [options]
#   --test       checks the light (strength at every height, pattern, shade, off means off) and ends with 0 or 1
#   --sun=20     the sun's height in degrees
#   --wind=3.5   m/s
#   --custom     the wall is a ShaderMaterial with BaseMaterial3D.get_water_light_shader_code()
#   --pt         path traced (Forward+), the water in the way of the rays as in a game
#   --far        everything stands a kilometre from the world's middle
#   --out=DIR    stills, without and with the light
extends Node3D

const LAND := 6.0 # m from the wall to the slab's far edge
var args := {}
var water: PhysXWaterSurface3D
var sun := DirectionalLight3D.new()
var cam := Camera3D.new()
var wall_material: Material
var failed := 0


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		args[a.get_slice("=", 0).trim_prefix("--")] = a.get_slice("=", 1)
	if args.has("far"):
		position = Vector3(1000, 0, -700)
	_build()
	_run()


func _box(p_size: Vector3, p_at: Vector3, p_material: Material) -> void:
	var m := MeshInstance3D.new()
	var b := BoxMesh.new()
	b.size = p_size
	b.material = p_material
	m.mesh = b
	m.position = p_at
	add_child(m)


func _build() -> void:
	var e := Environment.new()
	e.background_mode = Environment.BG_COLOR
	e.background_color = Color.BLACK
	e.ambient_light_source = Environment.AMBIENT_SOURCE_DISABLED
	if args.has("pt"):
		e.pathtracing_enabled = true
		e.pathtracing_samples_per_pixel = 8
		e.pathtracing_max_bounces = 2
	var we := WorldEnvironment.new()
	we.environment = e
	add_child(we)
	var up := deg_to_rad(float(args.get("sun", "20")))
	sun.transform = Transform3D(Basis.looking_at(Vector3(0, -sin(up), -cos(up))), Vector3.ZERO)
	sun.light_energy = 0.7
	sun.shadow_enabled = true
	sun.directional_shadow_max_distance = 60.0
	add_child(sun)
	water = PhysXWaterSurface3D.new()
	water.domain_size = Vector2(60, 60)
	water.grid_resolution = 64
	water.depth = 5.0
	water.fetch = 600.0
	water.wind_speed = float(args.get("wind", "3.5"))
	water.wind_direction = Vector2(0.6, -0.8)
	water.caustics_enabled = false
	add_child(water)
	if args.has("custom"):
		var s := Shader.new()
		s.code = "shader_type spatial;\n" + BaseMaterial3D.get_water_light_shader_code() + """
void fragment() {
	ALBEDO = vec3(0.8);
	ROUGHNESS = 1.0;
	SPECULAR = 0.0;
	EMISSION = ALBEDO * water_light((INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xyz, normalize((INV_VIEW_MATRIX * vec4(NORMAL, 0.0)).xyz));
}
"""
		wall_material = ShaderMaterial.new()
		wall_material.shader = s
	else:
		wall_material = StandardMaterial3D.new()
		wall_material.albedo_color = Color(0.8, 0.8, 0.8).linear_to_srgb()
		wall_material.roughness = 1.0
		wall_material.metallic_specular = 0.0
		wall_material.water_light = true
	_box(Vector3(12, 12, 0.5), Vector3(0, 1.0, -0.25), wall_material) # to 7 m over the water
	_box(Vector3(3, 0.3, LAND), Vector3(4.5, 0.25, LAND * 0.5 + 0.01), StandardMaterial3D.new()) # over the water, right
	add_child(cam)
	cam.fov = 2.0 * rad_to_deg(atan(3.5 / 20.0)) # 7 m of the wall
	_look(Vector3(0, 3.5, 20), 3.5)
	if args.has("test") and not args.has("pt"): # the sea's own shader takes a minute to build, and the light does not need it drawn
		cam.cull_mask = 1
	cam.current = true


# Straight at the wall, at a height.
func _look(p_from: Vector3, p_height: float) -> void:
	cam.look_at_from_position(position + p_from, position + Vector3(p_from.x, p_height, 0))


func _shot(p_name: String) -> Image:
	for i in 4:
		await get_tree().process_frame
	await RenderingServer.frame_post_draw
	var im := get_viewport().get_texture().get_image()
	if args.has("out"):
		var o: Image = im.duplicate()
		if o.get_format() == Image.FORMAT_RGBAH:
			o.linear_to_srgb()
		o.convert(Image.FORMAT_RGB8)
		o.save_png("%s/%s.png" % [args.out, p_name])
	im.convert(Image.FORMAT_RGBAF)
	return im


# Mean and contrast of the light added, over a stretch of the wall (m, world).
func _added(p_on: Image, p_off: Image, p_x0: float, p_x1: float, p_y0: float, p_y1: float) -> Vector2:
	var h := p_on.get_height()
	var scale := h / 7.0
	var brightest := 1.0 if args.has("pt") else INF # the few paths that find the sun in the water are 100 times brighter than the wall
	var x0 := int(p_on.get_width() * 0.5 + p_x0 * scale)
	var x1 := int(p_on.get_width() * 0.5 + p_x1 * scale)
	var sum := 0.0
	var squares := 0.0
	var n := 0
	for y in range(int((7.0 - p_y1) * scale), int((7.0 - p_y0) * scale)):
		for x in range(x0, x1):
			var v := minf(p_on.get_pixel(x, y).g, brightest) - minf(p_off.get_pixel(x, y).g, brightest)
			sum += v
			squares += v * v
			n += 1
	var mean := sum / n
	return Vector2(mean, sqrt(maxf(squares / n - mean * mean, 0.0)) / maxf(mean, 1e-6))


func _check(p_what: String, p_ok: bool, p_value: Variant) -> void:
	print("%s %s: %s" % ["ok  " if p_ok else "FAIL", p_what, p_value])
	failed += 0 if p_ok else 1


# What the waves mirror of the sun, by the same slopes the engine may use at most (Cox and Munk 1954, slick).
func _expected() -> float:
	var up := deg_to_rad(float(args.get("sun", "20")))
	var d := Vector3(0, -sin(up), -cos(up))
	var rng := RandomNumberGenerator.new()
	rng.seed = 1
	var sd := sqrt((0.008 + 0.00156 * water.wind_speed) * 0.5)
	var sum := 0.0
	for i in 20000:
		var n := Vector3(-rng.randfn() * sd, 1.0, -rng.randfn() * sd)
		var c := maxf(-d.dot(n.normalized()), 0.0)
		if (d + 2.0 * c * n.normalized()).y > 0.05:
			sum += (0.02 + 0.98 * pow(1.0 - c, 5.0)) * c * n.length() / sin(up)
	return sum / 20000.0


func _run() -> void:
	var start := Time.get_ticks_msec()
	for i in 20:
		await get_tree().process_frame
	if args.has("test") and not args.has("pt"):
		for m: MeshInstance3D in water.find_children("*", "MeshInstance3D", true, false):
			m.layers = 2
	while not args.has("test") and not water.is_shader_ready() and Time.get_ticks_msec() - start < 100000:
		await get_tree().process_frame
	var traced := 0 # The path tracer's pipelines take minutes on a software driver; until then the frames are raster or black.
	while args.has("pt") and traced < 5:
		await get_tree().process_frame
		traced = traced + 1 if RenderingServer.is_pathtracing_ready() else 0
	print("water ready after %d ms" % (Time.get_ticks_msec() - start))
	var off := await _shot("off")
	water.reflected_light_enabled = true
	for i in 6:
		await get_tree().process_frame
	var on := await _shot("on")
	if not args.has("test"):
		if args.has("out"):
			get_tree().quit()
		return
	var up := deg_to_rad(float(args.get("sun", "20")))
	var full := 0.8 * 0.7 * cos(up) * _expected()
	var rows: Array[Vector2] = []
	for y in [0.6, 1.2, 2.4, 4.8]:
		rows.append(_added(on, off, -5.5, 1.5, y * 0.8, y * 1.25))
		_check("light at %.1f m, share of what the water mirrors (0.75 to 1.25)" % y, absf(rows[-1].x / full - 1.0) < 0.25, rows[-1].x / full)
	_check("pattern sharp near the water (contrast over 0.3)", rows[0].y > 0.3, rows[0].y)
	_check("pattern softer with height", rows[3].y < rows[1].y, rows[3].y)
	var top := LAND * tan(up)
	var shade := _added(on, off, 3.4, 5.6, 0.6, top * 0.85)
	# Path traced, two frames of the same scene differ there by up to 0.1 of the light: 8 paths a pixel.
	_check("no light from water under the slab", shade.x < (0.15 if args.has("pt") else 0.05) * full, shade.x / full)
	var again := await _shot("later")
	var moved := _added(again, on, -5.5, 1.5, 0.5, 1.5)
	_check("the pattern moves", absf(moved.x) * absf(moved.y) > 0.05 * full or moved.y > 1.0, moved)
	water.reflected_light_enabled = false
	var gone := await _shot("gone")
	_check("switched off, no light is left", _added(gone, off, -5.5, 5.5, 0.4, 6.5).x < (0.05 if args.has("pt") else 0.01) * full, _added(gone, off, -5.5, 5.5, 0.4, 6.5).x / full)
	if not args.has("pt"):
		await _near_test(full)
		await _two_waters_test(full)
	print("%d failed" % failed)
	get_tree().quit(1 if failed else 0)


# The camera so near the wall that the water which lights it lies behind the camera: its shade must hold there too.
func _near_test(p_full: float) -> void:
	var fov := cam.fov
	cam.fov = 60.0
	var shown: Array[Image] = []
	for x: float in [-2.0, 4.5]:
		_look(Vector3(x, 1.4, 1.0), 1.4)
		water.reflected_light_enabled = false
		var off := await _shot("near_off_%d" % shown.size())
		water.reflected_light_enabled = true
		for i in 6:
			await get_tree().process_frame
		var on := await _shot("near_on_%d" % shown.size())
		shown.append(on)
		var sum := 0.0
		var n := 0
		for y in range(on.get_height() / 4, on.get_height() * 3 / 4):
			for px in range(on.get_width() * 3 / 8, on.get_width() * 5 / 8):
				sum += on.get_pixel(px, y).g - off.get_pixel(px, y).g
				n += 1
		var share := sum / n / p_full
		if x < 0.0:
			_check("water behind the camera lights the wall (0.7 to 1.3)", absf(share - 1.0) < 0.3, share)
		else:
			_check("a slab behind the camera still shades it", share < 0.05, share)
	cam.fov = fov
	_look(Vector3(0, 3.5, 20), 3.5)


# A hidden water lets another one light the wall, and gets it back.
func _two_waters_test(p_full: float) -> void:
	var other := PhysXWaterSurface3D.new()
	other.domain_size = Vector2(60, 60)
	other.grid_resolution = 64
	other.depth = 5.0
	other.fetch = 600.0
	other.wind_speed = water.wind_speed
	other.caustics_enabled = false
	other.position = Vector3(200, 0, 0) # lights nothing here
	add_child(other)
	for m: MeshInstance3D in other.find_children("*", "MeshInstance3D", true, false):
		m.layers = 2
	water.reflected_light_enabled = false
	var off := await _shot("two_off")
	other.reflected_light_enabled = true
	for i in 3:
		await get_tree().process_frame
	water.reflected_light_enabled = true
	for i in 10:
		await get_tree().process_frame
	var theirs := await _shot("two_other")
	_check("the other water has the light, far from the wall", absf(_added(theirs, off, -5.5, 1.5, 1.0, 5.0).x) < 0.01 * p_full, _added(theirs, off, -5.5, 1.5, 1.0, 5.0).x / p_full)
	other.visible = false
	for i in 10:
		await get_tree().process_frame
	var ours := await _shot("two_ours")
	var share := _added(ours, off, -5.5, 1.5, 1.0, 5.0).x / p_full
	_check("hidden, it lets this one light the wall", absf(share - 1.0) < 0.25, share)
