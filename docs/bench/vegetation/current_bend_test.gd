extends SceneTree
# How often grass reads the water round the camera to lie down in its current (WaterCurrentBend), and that it still
# follows a current that starts, spreads or ends (docs/ideas/valley-main-thread-cpu.md, "Dry ground asks the water less often").
# Run (lavapipe works):
#   xvfb-run -a godot --path docs/bench/vegetation --rendering-driver vulkan --fixed-fps 60 -s current_bend_test.gd
# Prints PASS/FAIL lines and quits.

const FULL := 77.0 # A sweep of all 34 x 34 samples in 0.25 s, at 60 frames a second.


class Stream extends WorldWater:
	var edge := 8.0 # Water flows east of this x, 30 cm deep.
	var reads := 0
	func _height_at(p: Vector3) -> float:
		reads += 1
		return 0.3 if p.x > edge else -INF
	func _flow_at(p: Vector3) -> Vector3:
		return Vector3(0, 0, 1.5) if p.x > edge else Vector3.ZERO


var fails := 0


func check(label: String, ok: bool, value) -> void:
	print("%s %s = %s" % ["PASS" if ok else "FAIL", label, value])
	if not ok:
		fails += 1


func wait(seconds: float) -> void:
	for i in roundi(seconds * 60.0):
		await process_frame


func _initialize() -> void:
	root.size = Vector2i(64, 64)
	root.disable_3d = true # The step is counted, not the picture.
	var world := Node3D.new()
	root.add_child(world)
	var cam := Camera3D.new()
	cam.position = Vector3(0, 1.7, 0)
	world.add_child(cam)
	cam.make_current()
	var water := Stream.new()
	WorldContracts.set_water(water)
	var field := GrassField3D.new()
	field.trample_recovery = 0.05
	world.add_child(field)
	await wait(1.0)
	var bent := func(x: float) -> float: return field.get_trample_at(Vector3(x, 0, 1.0)).length()
	check("the current holds the grass down in the water, not beside it", bent.call(12.0) > 0.2 and bent.call(0.0) == 0.0, [bent.call(12.0), bent.call(0.0)])
	water.reads = 0
	await wait(4.0)
	var a_frame: float = water.reads / 240.0
	check("mostly dry ground is read far less than %d times a frame" % FULL, a_frame > 5.0 and a_frame < 0.55 * FULL, "%.1f" % a_frame)
	water.edge = 5.0
	await wait(0.8)
	check("a stream that widens by 3 m is followed within a second", bent.call(6.5) > 0.2, bent.call(6.5))
	water.edge = -20.0
	await wait(2.3)
	check("water over all the ground is found within two seconds", bent.call(-13.0) > 0.2 and bent.call(0.0) > 0.2, [bent.call(-13.0), bent.call(0.0)])
	water.edge = 100.0
	await wait(1.0)
	check("grass stands up again when the water has gone", bent.call(0.0) < 0.05 and bent.call(12.0) < 0.05, [bent.call(0.0), bent.call(12.0)])
	water.reads = 0
	await wait(4.0)
	a_frame = water.reads / 240.0
	check("dry ground alone is read an eighth as often", a_frame > 5.0 and a_frame < 14.0, "%.1f" % a_frame)
	water.reads = 0
	for i in 240:
		cam.position.x += 4.0 / 60.0
		await process_frame
	check("walking over it adds only the samples the camera comes to", water.reads / 240.0 < 20.0, "%.1f" % (water.reads / 240.0))
	WorldContracts.set_water(null)
	quit(1 if fails else 0)
