extends SceneTree
# A lake's flood marks (PhysXWaterSurface3D.get_high_water_at, docs/ideas/water.md "High-water marks") lie on its own
# shore: not on the valley its square also covers, and no higher than its own short waves run. Run (lavapipe works):
#   xvfb-run -a godot --path docs/bench/water_surface --rendering-driver vulkan -s lake_marks_test.gd
# A tarn at 450 m, 20 m wide along the diagonal of its square, a rim round it and a valley 325 m lower in the corners.
# Prints PASS/FAIL lines and quits.

const LEVEL := 450.0

class Ground extends WorldGround:
	# Up from the water's edge at 1 in 10 for 30 m to the rim, then a cliff down to the valley.
	func _height_at(p: Vector3) -> float:
		var out := absf(p.x - p.z) / sqrt(2.0) - 10.0
		return 125.0 if out > 30.0 else LEVEL + 0.1 * out


var fails := 0
var frame := 0
var ground := Ground.new()
var storm: PhysXWaterSurface3D
var weir: PhysXWaterSurface3D


func check(label: String, ok: bool, value) -> void:
	print(("PASS " if ok else "FAIL ") + label + " = " + str(value))
	if not ok:
		fails += 1


# A strip 20 m wide from corner to corner of a 200 m square.
func strip() -> ArrayMesh:
	var a := Vector3(-100, 0, -100)
	var b := Vector3(100, 0, 100)
	var s := Vector3(1, 0, -1).normalized() * 10.0
	var arrays := []
	arrays.resize(Mesh.ARRAY_MAX)
	arrays[Mesh.ARRAY_VERTEX] = PackedVector3Array([a + s, b + s, a - s, b + s, b - s, a - s])
	var m := ArrayMesh.new()
	m.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays)
	return m


func lake() -> PhysXWaterSurface3D:
	var w := PhysXWaterSurface3D.new()
	w.surface_mesh = strip()
	w.wind_speed = 4.0
	w.position = Vector3(0, LEVEL, 0)
	root.add_child(w)
	return w


func across(p_out: float) -> Vector3: # a place this far from the lake's middle line
	var s := Vector3(1, 0, -1).normalized() * p_out
	return Vector3(s.x, ground._height_at(s), s.z)


func _initialize() -> void:
	WorldContracts.set_ground(ground)
	storm = lake()
	weir = lake()


func _process(_delta: float) -> bool:
	frame += 1
	if frame == 3: # its level is solved in the tree
		weir.set_outflow(1234, Vector3(100, LEVEL, 100), Vector3(1, 0, 1), 4.0, LEVEL, 1.0)
		weir.catchment_inflow = 2.0
		weir.level_from_flows = true
	if frame < 10:
		return false
	for k in 2:
		var w: PhysXWaterSurface3D = [storm, weir][k]
		var n: String = ["storm", "flood"][k]
		var level: float = w.global_position.y + w.water_level
		var on: Vector4 = w.get_high_water_at(across(0.0))
		check(n + " mark over the lake, m above it", on.x > level, on.x - level)
		var edge := 10.0 + 0.5 * (on.x - level) / 0.1
		check(n + " mark on the beach under it", w.get_high_water_at(across(edge)).x > across(edge).y, w.get_high_water_at(across(edge)).x - across(edge).y)
		check(n + " mark on the valley floor", is_inf(w.get_high_water_at(across(80.0)).x), w.get_high_water_at(across(80.0)).x)
		check(n + " mark just past the rim", is_inf(w.get_high_water_at(across(45.0)).x), w.get_high_water_at(across(45.0)).x)
	# Up 0.8 m in a flood: the beach under the water now keeps the mark it had.
	var still: float = weir.water_level
	var beach := across(10.0 + 0.5 * 0.8 / 0.1 + 10.0 * still)
	var before: float = weir.get_high_water_at(beach).x
	weir.water_level = still + 0.8
	var during: float = weir.get_high_water_at(beach).x
	check("flood mark on a beach the flood stands on, m over it", beach.y < LEVEL + weir.water_level and before > beach.y and during > beach.y, [before - beach.y, during - beach.y])
	# 4 m/s over 200 m: waves of a few cm and half a metre long; four times that still runs up under half a metre.
	var up: float = storm.get_high_water_at(across(10.0)).x - LEVEL
	check("storm mark of a small lake, m", up > 0.0 and up < 0.5, up)
	print("LAKE MARKS " + ("PASS" if fails == 0 else "FAIL %d" % fails))
	quit(1 if fails > 0 else 0)
	return true
