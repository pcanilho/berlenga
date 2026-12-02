extends Node3D
# Blast pieces at rest under the default physics engine (Godot Physics): a stone slab, fractured, lies on a floor
# and is broken where it lies. Every piece should come to rest lying flat, as it lay. Before each piece got its centre
# of mass at its own chunks' centroid, Godot Physics put it at the shapes' origins (the slab's centre for every
# piece), so the pieces rocked about that point and came to rest standing on end.
#   godot --headless --path docs/bench/blast_rest
# Prints each piece's tilt after --secs (default 5) and PASS when every piece lies within 15 degrees of flat.
# --anchored: the same slab held 2 m up (static, anchor None) with one quarter's chunk in anchored_chunks, cracked
# along both midlines: PASS when that quarter stays where it was and the other three fall to the floor.

var secs := 5.0


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--secs="): secs = float(a.substr(7))
	if not ClassDB.class_exists("PhysXDestructible3D"):
		print("PhysXDestructible3D missing (built without blast_sdk)")
		get_tree().quit(1)
		return
	print("physics: ", ProjectSettings.get_setting("physics/3d/physics_engine"))
	var floor_body := StaticBody3D.new()
	var cs := CollisionShape3D.new()
	var box := BoxShape3D.new()
	box.size = Vector3(20, 1, 20)
	cs.shape = box
	cs.position = Vector3(0, -0.5, 0)
	floor_body.add_child(cs)
	add_child(floor_body)
	# The slab (1.2 x 0.12 x 0.9 m) cut in quarters outside Blast (build_prefractured: fracture_mesh needs PhysX).
	var full := Vector3(1.2, 0.12, 0.9)
	var root := _box(full, Vector3.ZERO)
	var pieces := []
	var q := Vector3(full.x * 0.5, full.y, full.z * 0.5)
	for i in 4:
		pieces.append(_box(q, Vector3((float(i & 1) - 0.5) * q.x, 0.0, (float(i >> 1) - 0.5) * q.z)))
	var bonds := []
	for pair in [[0, 1, Vector3.RIGHT, q.z], [2, 3, Vector3.RIGHT, q.z], [0, 2, Vector3.BACK, q.x], [1, 3, Vector3.BACK, q.x]]:
		var a: int = pair[0]
		var b: int = pair[1]
		var bd := {}
		bd["chunks"] = Vector2i(a, b)
		bd["normal"] = pair[2]
		bd["area"] = float(pair[3]) * full.y
		var ca: Vector3 = Vector3((float(a & 1) - 0.5) * q.x, 0.0, (float(a >> 1) - 0.5) * q.z)
		var cb: Vector3 = Vector3((float(b & 1) - 0.5) * q.x, 0.0, (float(b >> 1) - 0.5) * q.z)
		bd["centroid"] = (ca + cb) * 0.5
		bonds.append(bd)
	var authoring: Object = ClassDB.instantiate("PhysXBlastAuthoring")
	var asset: Resource = authoring.call("build_prefractured", root, pieces, bonds)
	if asset == null:
		print("FAIL build_prefractured: ", authoring.call("get_last_error"))
		get_tree().quit(1)
		return
	if "--anchored" in OS.get_cmdline_user_args():
		await _anchored(asset)
		return
	var d: Node3D = ClassDB.instantiate("PhysXDestructible3D")
	d.set("blast_asset", asset)
	d.set("dynamic", true)
	add_child(d)
	d.global_position = Vector3(0, 0.061, 0)
	for f in 10:
		await get_tree().physics_frame
	d.call("apply_radial_damage", d.global_position, 1e6, 2.0, 3.0)
	var frames := int(secs * Engine.physics_ticks_per_second)
	for f in frames:
		await get_tree().physics_frame
	var n: int = d.call("get_piece_count")
	var worst := 0.0
	for p in n:
		var t: Transform3D = d.call("get_piece_transform", p)
		# A slab piece lies flat when one of its own axes is near vertical: its thin (y) axis.
		var tilt := rad_to_deg(acos(clampf(absf(t.basis.y.normalized().dot(Vector3.UP)), 0.0, 1.0)))
		worst = maxf(worst, tilt)
		print("  piece %d: tilt %.1f deg, at y %.2f" % [p, tilt, t.origin.y])
	var ok := n > 1 and worst < 15.0
	print("%s %d pieces lie flat (worst tilt %.1f deg)" % ["PASS" if ok else "FAIL", n, worst])
	get_tree().quit(0 if ok else 1)


func _anchored(asset: Resource) -> void:
	var d: Node3D = ClassDB.instantiate("PhysXDestructible3D")
	d.set("blast_asset", asset)
	d.set("dynamic", false)
	d.set("anchor", 2) # ANCHOR_NONE: every piece would fall
	d.set("anchored_chunks", PackedInt32Array([1])) # the -x -z quarter (chunk 0 is the whole slab)
	add_child(d)
	d.global_position = Vector3(0, 2.0, 0)
	for f in 5:
		await get_tree().physics_frame
	var cut_x: int = d.call("apply_plane_cut", Plane(Vector3.RIGHT, 0.0))
	for f in 5:
		await get_tree().physics_frame
	var cut_z: int = d.call("apply_plane_cut", Plane(Vector3.BACK, 0.0))
	for f in int(secs * Engine.physics_ticks_per_second):
		await get_tree().physics_frame
	var held := 0
	var fell := 0
	var held_right := false
	for p in d.call("get_piece_count"):
		var c: Vector3 = d.call("get_piece_center", p)
		var chunks: PackedInt32Array = d.call("get_piece_chunks", p)
		print("  piece %d: chunks %s, centre %s" % [p, chunks, c])
		if c.y > 1.9:
			held += 1
			held_right = chunks == PackedInt32Array([1]) and c.distance_to(Vector3(-0.3, 2.0, -0.225)) < 0.05
		elif c.y < 0.2:
			fell += 1
	var ok := cut_x > 0 and cut_z > 0 and held == 1 and held_right and fell == 3
	print("%s anchored chunk stays, the rest falls (%d held, %d on the floor)" % ["PASS" if ok else "FAIL", held, fell])
	get_tree().quit(0 if ok else 1)


func _box(size: Vector3, at: Vector3) -> Array:
	var m := BoxMesh.new()
	m.size = size
	var arr := m.surface_get_arrays(0)
	var v: PackedVector3Array = arr[Mesh.ARRAY_VERTEX]
	for i in v.size():
		v[i] += at
	arr[Mesh.ARRAY_VERTEX] = v
	return arr
