# The puddles' step on the graphics card (GroundSurface3D) runs only where water can be: not on wet ground without a
# print, not in a print above the ground water, but in one that reaches it, which fills (docs/ideas/mud.md, stage 2), and
# not any more once that print has dried.
# The field is the graphics card's, so not headless:
# godot --resolution 64x64 --path docs/bench/ground --rendering-driver vulkan --script water_rest_test.gd
extends SceneTree

var fails := 0
var ground: GroundSurface3D


func check(ok: bool, what: String) -> void:
	print("%s: %s" % ["PASS" if ok else "FAIL", what])
	if not ok:
		fails += 1


# Water steps taken over so many physics frames.
func steps(frames: int) -> int:
	var before: int = ground.get_gpu_water_steps()
	for i in frames:
		await physics_frame
	return ground.get_gpu_water_steps() - before


func _initialize() -> void:
	var walker := Node3D.new()
	get_root().add_child(walker)
	ground = GroundSurface3D.new()
	ground.ground_type = GroundSurface3D.GROUND_SAND
	ground.moisture = 0.9 # the ground water stands 6 cm down
	ground.light_budget = true
	ground.wind_ripples = false
	ground.keep_ruts = false
	ground.runoff_channels = false
	get_root().add_child(ground)
	ground.follow_target = ground.get_path_to(walker)

	await steps(200) # the first field comes in: until it is read back once, a print may be anywhere
	var idle: int = await steps(60)
	check(idle == 0, "wet ground, no print: %d water steps in 60 frames" % idle)

	ground.press(Vector3(1.0, 0.0, 0.0), 0.15, -0.02, 0.02)
	await steps(100)
	var shallow: int = await steps(60)
	check(shallow == 0, "a print 2 cm deep: %d water steps in 60 frames" % shallow)
	check(ground.get_dent_at(Vector3(1.0, 0.0, 0.0)) > 0.01, "it is there: %.3f m" % ground.get_dent_at(Vector3(1.0, 0.0, 0.0)))

	var deep := Vector3(-1.0, 0.0, 0.0)
	for i in 6:
		ground.press(deep, 0.2, -0.15, 0.15)
		await physics_frame
	var water := 0.0
	var waited := 0
	while water < 0.005 and waited < 1200:
		await steps(20)
		waited += 20
		water = ground.get_standing_water_at(deep)
	check(water >= 0.005, "a print %.3f m deep fills: %.3f m of water after %d frames" % [ground.get_dent_at(deep), water, waited])
	var wet: int = await steps(60)
	check(wet > 0, "water in it: %d water steps in 60 frames" % wet)
	var st: Dictionary = ground.get_gpu_water_stats()
	check(st["steps"] == st["runoff"] + st["rain"] + st["standing"] + st["seeping"] and st["steps"] < st["of"], "the counts add up: %s" % [st])
	check(st["standing"] > 0 and st["rain"] == 0, "the water that stands kept it running")

	ground.moisture = 0.3 # the ground water falls to 42 cm
	waited = 0
	var dry := 1
	while dry > 0 and waited < 1200:
		ground.add_water(deep, 0.3, -0.01) # bailed out: pressed sand takes minutes to drain
		await steps(20)
		dry = await steps(60)
		waited += 80
	await steps(20) # the last read back
	check(dry == 0, "ground water gone, the print dry: no water step after %d frames, %.4f m left" % [waited, ground.get_standing_water_at(deep)])
	check(ground.get_standing_water_at(deep) <= 0.0, "nothing is left standing when the steps stop")
	print("water_rest_test: %s" % ("PASS" if fails == 0 else "%d FAILED" % fails))
	quit(1 if fails else 0)
