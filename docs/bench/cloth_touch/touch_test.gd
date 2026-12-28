extends SceneTree
# A cloth that touches the scene with a few of its points only (PhysXCloth3D on the processor): each must still meet
# what is there. Points are asked about in runs, and a run is passed over when no collider is near its path, so a
# collider that one run alone reaches is the case to watch.
#
# godot --headless --path docs/bench/cloth_touch --script touch_test.gd

const STEPS := 240
var failures := 0


func _check(ok: bool, what: String) -> void:
	print("%s %s" % ["PASS" if ok else "FAIL", what])
	failures += 0 if ok else 1


func _box(size: Vector3, at: Vector3) -> StaticBody3D:
	var body := StaticBody3D.new()
	var shape := BoxShape3D.new()
	shape.size = size
	var owner_shape := CollisionShape3D.new()
	owner_shape.shape = shape
	body.add_child(owner_shape)
	body.position = at
	root.add_child(body)
	return body


func _cloth(size: Vector2, columns: int, rows: int, pin: int, wind: Vector3, at: Vector3) -> Node3D:
	var cloth: Node3D = ClassDB.instantiate("PhysXCloth3D")
	cloth.set("simulation_mode", 2) # the processor's solver
	cloth.set("grid_size", size)
	cloth.set("grid_columns", columns)
	cloth.set("grid_rows", rows)
	cloth.set("pin_mode", pin)
	cloth.set("weather_wind", false)
	cloth.set("wind_turbulence", 0.0)
	cloth.set("wind", wind)
	cloth.position = at
	root.add_child(cloth)
	return cloth


func _points(cloth: Node3D) -> PackedVector3Array:
	var arrays := RenderingServer.mesh_surface_get_arrays((cloth as GeometryInstance3D).get_base(), 0)
	return cloth.global_transform * (arrays[Mesh.ARRAY_VERTEX] as PackedVector3Array)


# The deepest any point lies inside a box, in metres.
func _depth(points: PackedVector3Array, size: Vector3, at: Vector3) -> float:
	var deepest := 0.0
	for p in points:
		var inside := size * 0.5 - (p - at).abs()
		deepest = maxf(deepest, minf(inside.x, minf(inside.y, inside.z)))
	return deepest


func _initialize() -> void:
	await process_frame
	var shelf := Vector3(0.12, 0.1, 0.4)
	var tables := []
	var sheets := []
	# A curtain the wind blows onto a small block, met low, in the middle and high up its height, and at either edge.
	var spots := [Vector2(-0.4, 0.3), Vector2(0.0, 0.7), Vector2(0.35, 1.1), Vector2(0.0, 0.25)]
	for i in spots.size():
		var x := i * 3.0
		sheets.append(_cloth(Vector2(1.0, 1.4), 41, 57, 1, Vector3(0, 0, 0.8), Vector3(x, 0.9, 0)))
		tables.append(Vector3(x + spots[i].x, spots[i].y, 0.3))
		_box(shelf, tables[i])
	var free := _cloth(Vector2(1.0, 1.4), 41, 57, 1, Vector3(0, 0, 0.8), Vector3(-4, 0.9, 0))
	for i in STEPS:
		await physics_frame

	var blown := 0.0
	for p in _points(free):
		blown = maxf(blown, p.z)
	_check(blown > 0.2, "the wind carries a free curtain past where the blocks stand (%.2f m)" % blown)
	for i in sheets.size():
		var points := _points(sheets[i])
		var near := 0
		for p in points:
			var d: Vector3 = ((p - tables[i]).abs() - shelf * 0.5).max(Vector3.ZERO)
			near += 1 if d.length() < 0.035 else 0
		var deep := _depth(points, shelf, tables[i])
		_check(near > 0, "curtain %d rests on its block (%d of %d points)" % [i, near, points.size()])
		_check(near < points.size() / 4, "curtain %d touches with a few points only" % i)
		_check(deep < 0.01, "curtain %d stays out of its block (%.1f mm in)" % [i, deep * 1000.0])
	print("TOUCH_RESULT %s" % ("PASS" if failures == 0 else "FAIL"))
	quit(0 if failures == 0 else 1)
