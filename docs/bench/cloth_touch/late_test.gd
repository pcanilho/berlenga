extends SceneTree
# A cloth on the processor taken in one step late (physics/physx_3d/cloth/one_step_late, on by default on phones): its
# pinned edge must be drawn exactly on its moving anchor, and a cloth that nothing carries must not follow its node.
#
# godot --headless --path docs/bench/cloth_touch --script late_test.gd

const SETTING := "physics/physx_3d/cloth/one_step_late"
const COLUMNS := 12

var failures := 0
var ticks := 0
var carrier: Node3D


func _check(ok: bool, what: String) -> void:
	print("%s %s" % ["PASS" if ok else "FAIL", what])
	failures += 0 if ok else 1


func _cloth(pin_mode: int) -> Node3D:
	var cloth: Node3D = ClassDB.instantiate("PhysXCloth3D")
	cloth.set("simulation_mode", 2) # the processor's solver
	cloth.set("grid_size", Vector2(2, 2))
	cloth.set("grid_columns", COLUMNS)
	cloth.set("grid_rows", COLUMNS)
	cloth.set("pin_mode", pin_mode)
	cloth.set("weather_wind", false)
	cloth.set("wind", Vector3(3, 0, 2))
	cloth.set("wind_turbulence", 0.5)
	return cloth


func _drawn(cloth: Node3D) -> PackedVector3Array:
	return RenderingServer.mesh_surface_get_arrays((cloth as GeometryInstance3D).get_base(), 0)[Mesh.ARRAY_VERTEX]


# A mast at 6 m/s that turns.
func _move() -> void:
	ticks += 1
	carrier.position = Vector3(0.1 * ticks, 100, 0)
	carrier.rotation.y = 0.01 * ticks


func _initialize() -> void:
	await process_frame
	_check(ProjectSettings.has_setting(SETTING + ".mobile") and ProjectSettings.get_setting(SETTING + ".mobile"), "on by default on phones")
	_check(not ProjectSettings.get_setting(SETTING), "off by default elsewhere")
	physics_frame.connect(_move)
	var middles: Array[PackedVector3Array] = []
	for late: bool in [false, true]:
		ProjectSettings.set_setting(SETTING, late)
		ticks = 0
		carrier = Node3D.new()
		carrier.position.y = 100
		root.add_child(carrier)
		var sail := _cloth(1) # its top edge
		sail.set("anchor_path", NodePath(".."))
		carrier.add_child(sail)
		var middle := PackedVector3Array()
		var off := 0.0
		var rest := PackedVector3Array()
		while ticks < 120:
			await process_frame
			var points := _drawn(sail)
			if rest.is_empty():
				rest = points
			for i in COLUMNS:
				off = maxf(off, points[i].distance_to(rest[i]))
			middle.append(points[points.size() / 2])
		middles.append(middle)
		_check(off < 1e-3, "one step late %s: the pinned edge is drawn on the mast (%.3f mm off at most)" % [late, off * 1000.0])
		carrier.free()
	var folds := 0.0
	for i in mini(middles[0].size(), middles[1].size()):
		folds = maxf(folds, middles[0][i].distance_to(middles[1][i]))
	_check(folds > 0.0, "the setting acts: the folds are a step old (%.0f mm at most)" % (folds * 1000.0))

	# Loose in the air, its node moved 5 m aside: it stays where it is in the world.
	carrier = Node3D.new()
	root.add_child(carrier)
	var loose := _cloth(0)
	loose.position = Vector3(0, 100, 0)
	root.add_child(loose)
	for i in 30:
		await process_frame
	var before: Vector3 = loose.global_transform * _drawn(loose)[0]
	loose.position.x += 5.0
	await process_frame
	await process_frame
	var after: Vector3 = loose.global_transform * _drawn(loose)[0]
	_check(before.distance_to(after) < 1.5, "a loose cloth stays in the world when its node is moved (%.2f m)" % before.distance_to(after))
	print("LATE_RESULT %s" % ("PASS" if failures == 0 else "FAIL"))
	quit(0 if failures == 0 else 1)
