extends SceneTree
# The heights a boat rides (PhysXWaterSurface3D.sample_height), read straight from the wave grids the GPU's readback left
# (WaterOceanGrid, docs/ideas/valley-main-thread-cpu.md "The wave grids as they arrive"). Run (lavapipe works):
#   xvfb-run -a godot --path docs/bench/water_surface --rendering-driver vulkan --fixed-fps 60 -s wave_height_test.gd
# 1. The sea has waves, and with chop its crests stand sharper than without: the sideways displacement
#    is read as well as the height.
# 2. The speed a boat is lifted with is the rate its height changes at.
# Prints PASS/FAIL lines, a line of heights to compare two builds with (HEIGHTS), and quits.

const SEA := 64.0
const FRAMES := 240

var fails := 0
var sea: PhysXWaterSurface3D
var spent := 0


func check(label: String, ok: bool, value) -> void:
	print("%s %s = %s" % ["PASS" if ok else "FAIL", label, value])
	if not ok:
		fails += 1


func _initialize() -> void:
	root.disable_3d = true # Nothing here is judged by the drawn frame, but the readbacks come with the frames.
	root.size = Vector2i(64, 64)
	var cam := Camera3D.new()
	cam.position = Vector3(0.0, 6.0, 0.0)
	root.add_child(cam)
	sea = PhysXWaterSurface3D.new()
	sea.domain_size = Vector2(SEA, SEA)
	sea.ocean_domain_size = Vector2(SEA, SEA)
	sea.follow_weather = false
	sea.wind_speed = 9.0
	sea.fetch = 20000.0
	sea.wind_direction = Vector2(1.0, 0.0)
	root.add_child(sea)
	_run()


func heights() -> PackedFloat32Array:
	var out := PackedFloat32Array()
	for j in 48:
		for i in 48:
			out.append(sea.sample_height(Vector3(-20.0 + 0.83 * i, 0.0, -20.0 + 0.83 * j)))
	return out


func spread(h: PackedFloat32Array) -> Vector2: # rms and skewness
	var mean := 0.0
	for v in h:
		mean += v / h.size()
	var m2 := 0.0
	var m3 := 0.0
	for v in h:
		m2 += pow(v - mean, 2.0) / h.size()
		m3 += pow(v - mean, 3.0) / h.size()
	return Vector2(sqrt(m2), m3 / maxf(pow(m2, 1.5), 1e-12))


func _run() -> void:
	for i in FRAMES:
		sea.sample_height(Vector3.ZERO) # Asked every frame, so it is read back every frame.
		await physics_frame
	var chop := heights()
	print("HEIGHTS chop %s rms and skewness %s" % [String.num(hash(chop)), spread(chop)])
	check("the sea has waves", spread(chop).x > 0.02, spread(chop).x)

	# The lift against the heights a few steps apart.
	var points: Array[Vector3] = []
	for i in 40:
		points.append(Vector3(-19.0 + 0.97 * i, 0.0, 7.3 - 0.41 * i))
	var error := 0.0
	var size := 0.0
	var last := PackedFloat32Array()
	var speeds := PackedFloat32Array()
	for k in 30:
		var now := PackedFloat32Array()
		var speed := PackedFloat32Array()
		for p in points:
			now.append(sea.sample_height(p))
			speed.append(sea.sample_vertical_speed(p))
		if not last.is_empty():
			for i in points.size():
				error += pow((now[i] - last[i]) * Engine.physics_ticks_per_second - speed[i], 2.0)
				size += pow(speed[i], 2.0)
		last = now
		speeds = speed
		await physics_frame
	check("the lift is the rate the height changes at", size > 0.0 and error < 0.05 * size, sqrt(error / maxf(size, 1e-12)))

	sea.choppiness = 0.0
	for i in 20:
		sea.sample_height(Vector3.ZERO)
		await physics_frame
	var smooth := heights()
	print("HEIGHTS smooth %s rms and skewness %s" % [String.num(hash(smooth)), spread(smooth)])
	check("chop sharpens the crests", spread(chop).y > spread(smooth).y + 0.05, [spread(chop).y, spread(smooth).y])
	print("wave_height_test: %d failures" % fails)
	quit(1 if fails > 0 else 0)
