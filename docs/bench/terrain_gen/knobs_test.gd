extends SceneTree
# Template knobs (TerrainGenerator3D sea_level, river_runoff, river_month): changed after the auto generation built
# its water, they generate the ground again and rebuild the water. Run:
#   xvfb-run -a godot --path docs/bench/terrain_gen --rendering-driver vulkan -s knobs_test.gd
# Prints PASS/FAIL lines and quits.

var gen: TerrainGenerator3D
var frame := 0
var fails := 0
var first_holder := 0
var first_q := 0.0
var step := 0


func check(label: String, ok: bool, value) -> void:
	print(("PASS " if ok else "FAIL ") + label + " = " + str(value))
	if not ok:
		fails += 1


func holder() -> Node:
	for c in gen.get_children(true):
		if c.name == &"GeneratedWater":
			return c
	return null


func max_discharge() -> float:
	var q := 0.0
	var h := holder()
	if h == null:
		return 0.0
	for c in h.get_children():
		if c is PhysXRiver3D:
			q = maxf(q, c.discharge)
	return q


func _initialize() -> void:
	var cam := Camera3D.new()
	root.add_child(cam)
	gen = TerrainGenerator3D.new()
	gen.size = Vector2(4096, 4096)
	gen.cell_size = 32.0
	gen.glacial_enabled = false
	gen.glacial_converged = false
	gen.tile_erosion_enabled = false
	gen.strata_enabled = false
	gen.dunes_enabled = false
	gen.ocean_edges = 1
	gen.generate_on_ready = true
	gen.water_on_ready = true
	root.add_child(gen)


func _process(_delta: float) -> bool:
	frame += 1
	if step == 0 and holder() != null and max_discharge() > 0.0:
		first_holder = holder().get_instance_id()
		first_q = max_discharge()
		print("first water: largest river %.3f m3/s, sea level %.1f" % [first_q, gen.sea_level])
		gen.river_runoff = gen.river_runoff * 4.0
		gen.sea_level = gen.sea_level + 5.0 # two knobs in one frame: one regeneration
		step = 1
		frame = 0
	elif step == 1 and frame > 5 and holder() != null and holder().get_instance_id() != first_holder:
		var q := max_discharge()
		check("the water was rebuilt after the knobs moved", true, holder().get_instance_id())
		check("the largest river follows river_runoff x4 (m3/s)", q > first_q * 2.0, "%.3f -> %.3f" % [first_q, q])
		first_holder = holder().get_instance_id()
		gen.river_month = 3
		step = 2
		frame = 0
	elif step == 2 and frame > 5 and holder() != null and holder().get_instance_id() != first_holder:
		check("river_month rebuilds the water too", true, holder().get_instance_id())
		print("knobs test: %d failed" % fails)
		quit(1 if fails > 0 else 0)
	elif frame > 3000:
		check("rebuilt within 3000 frames", false, step)
		quit(1)
	return false
