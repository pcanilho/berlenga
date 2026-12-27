extends SceneTree
# The sky the water mirrors, baked once for all the water nodes under it (docs/ideas/valley-main-thread-cpu.md, "One sky
# for all the water"). Run (lavapipe works):
#   xvfb-run -a godot --path docs/bench/water_surface --rendering-driver vulkan --fixed-fps 60 -s sky_bake_test.gd
# 1. Three waters under one sky hold the same picture, and it is baked once every 240 frames, not once for each water.
# 2. A water that comes later holds the picture as soon as it is built, with no bake of its own.
# 3. A changed sky reaches every water within the 240 frames; another sky gets a bake of its own.
# 4. A black night sky is taken after three black reads, and every water gets it.
# Prints PASS/FAIL lines and quits.

const PERIOD := 240

var fails := 0
var sky_material := ShaderMaterial.new()
var environment := Environment.new()
var waters: Array[PhysXRiver3D] = []


func check(label: String, ok: bool, value) -> void:
	print("%s %s = %s" % ["PASS" if ok else "FAIL", label, value])
	if not ok:
		fails += 1


func water(at: Vector3) -> PhysXRiver3D:
	var r := PhysXRiver3D.new()
	var c := Curve3D.new()
	for i in 4:
		c.add_point(Vector3(0.0, -0.1 * i, 8.0 * i))
	r.curve = c
	r.discharge = 2.0
	r.step_length = 4.0
	r.rain_response = false
	r.raster_reflections = true
	r.position = at
	root.add_child(r)
	waters.append(r)
	return r


func picture(w: PhysXRiver3D) -> Texture2D:
	var m := w.get_water_material()
	return m.get_shader_parameter("raster_sky_panorama") if m != null else null # none before its first step


func irradiance(w: PhysXRiver3D) -> Vector3:
	var m := w.get_water_material()
	var v = m.get_shader_parameter("raster_sky_irradiance") if m != null else null
	return v if v is Vector3 else Vector3.ZERO


func same_picture() -> bool:
	for w in waters:
		if picture(w) == null or picture(w) != picture(waters[0]):
			return false
	return true


func bakes() -> int:
	return RenderingServer.get_perf_feature_counters().get("water_sky_bakes", -1)


func frames(count: int) -> void:
	for i in count:
		await process_frame


func set_sky(color: Color) -> void:
	sky_material.set_shader_parameter("tint", Vector3(color.r, color.g, color.b))


func bakes_over(count: int) -> int:
	var before := bakes()
	await frames(count)
	return bakes() - before


func _initialize() -> void:
	root.size = Vector2i(64, 64)
	var shader := Shader.new()
	shader.code = "shader_type sky;\nuniform vec3 tint;\nvoid sky() { COLOR = tint; }\n"
	sky_material.shader = shader
	set_sky(Color(0.2, 0.4, 0.8))
	var sky := Sky.new()
	sky.sky_material = sky_material
	environment.background_mode = Environment.BG_SKY
	environment.sky = sky
	var we := WorldEnvironment.new()
	we.environment = environment
	root.add_child(we)
	var cam := Camera3D.new()
	cam.position = Vector3(0.0, 5.0, 0.0) # The waters lie behind it: only the sky is drawn.
	root.add_child(cam)
	cam.make_current()
	for i in 3:
		water(Vector3(20.0 * i, 0.0, 30.0))
	_run()


func _run() -> void:
	var waited := 0
	while waited < 200 and not same_picture():
		await process_frame
		waited += 1
	await frames(30)
	check("three waters hold one picture", same_picture(), "after %d frames" % waited)
	var blue := irradiance(waters[0])
	# A sky of one radiance L lights a level surface with pi x L.
	check("its light on level ground is pi times the sky's", absf(blue.z - PI * 0.8) < 0.1, blue)
	var n := await bakes_over(PERIOD * 2)
	check("bakes in 480 frames for three waters", n >= 1 and n <= 2, n)

	var late := water(Vector3(-20.0, 0.0, 30.0))
	var built := 0
	while built < 120 and late.get_water_material() == null: # A river is built about half a second after it comes.
		await process_frame
		built += 1
	var baked := bakes()
	var steps := 0
	while steps < 60 and picture(late) == null:
		await process_frame
		steps += 1
	check("a later water holds the picture at once", steps <= 1 and bakes() == baked and picture(late) == picture(waters[0]), "%d frames after it is built" % steps)

	set_sky(Color(0.8, 0.4, 0.2))
	await frames(PERIOD + 20)
	var red := true
	for w in waters:
		red = red and absf(irradiance(w).x - PI * 0.8) < 0.1
	check("a changed sky reaches every water", red and same_picture(), irradiance(late))

	var other := ShaderMaterial.new()
	other.shader = sky_material.shader
	other.set_shader_parameter("tint", Vector3(0.1, 0.9, 0.1))
	var sky_2 := Sky.new()
	sky_2.sky_material = other
	var before := picture(waters[0])
	environment.sky = sky_2
	await frames(40)
	check("another sky has a picture of its own", same_picture() and picture(waters[0]) != before and absf(irradiance(late).y - PI * 0.9) < 0.1, irradiance(late))

	other.set_shader_parameter("tint", Vector3.ZERO)
	await frames(PERIOD + 60)
	var dark := true
	for w in waters:
		dark = dark and irradiance(w).length() < 0.01
	check("a black sky is taken by every water", dark, irradiance(late))
	print("sky_bake_test: %d failures" % fails)
	quit(1 if fails > 0 else 0)
