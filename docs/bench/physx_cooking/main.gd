extends Node3D
# Collision mesh cooking on a threaded load (docs/ideas/physx-parameters.md "Mesh cooking off the main thread").
#   godot --headless --path docs/bench/physx_cooking -- --make=1000 --convex
#       saves 1000 static bodies, each a distinct 2400-triangle ConcavePolygonShape3D (+ a ConvexPolygonShape3D with
#       --convex), to user://bodies.scn
#   godot --headless --path docs/bench/physx_cooking
#       loads it with ResourceLoader.load_threaded_request, adds it to the tree, casts a ray on it; prints
#       RESULT (worst main-thread frame while loading, load time, hit) and STATS (PhysX.get_cooking_stats()).
# Runs on PhysX (project.godot). Switch the cases with override.cfg beside this file:
#   [physics] physx_3d/cooking/cook_on_loading_threads=false / physx_3d/cooking/disk_cache=false
# A cold disk cache: delete physx_cooked/ in the project's user data folder (--make fills it).
func _ready() -> void:
	var a := {}
	for s in OS.get_cmdline_user_args():
		var kv := s.trim_prefix("--").split("=", true, 1)
		a[kv[0]] = kv[1] if kv.size() > 1 else ""
	if a.has("make"):
		var root := Node3D.new()
		root.name = "Bodies"
		var mesh := SphereMesh.new()
		mesh.radial_segments = 48
		mesh.rings = 24
		var faces := mesh.get_faces()
		var pts := PackedVector3Array()
		for i in range(0, faces.size(), 7):
			pts.append(faces[i])
		for i in int(a["make"]):
			var b := StaticBody3D.new()
			b.name = "B%d" % i
			b.position = Vector3(i % 50, 0, i / 50) * 3.0
			var f := 1.0 + 0.0001 * i
			var cs := CollisionShape3D.new()
			var cp := ConcavePolygonShape3D.new()
			var ff := faces.duplicate()
			for j in ff.size():
				ff[j] *= f
			cp.set_faces(ff)
			cs.shape = cp
			b.add_child(cs)
			if a.has("convex"):
				var cv := CollisionShape3D.new()
				var c := ConvexPolygonShape3D.new()
				var pp := pts.duplicate()
				for j in pp.size():
					pp[j] *= f
				c.points = pp
				cv.shape = c
				b.add_child(cv)
			root.add_child(b)
			b.owner = root
			for c in b.get_children():
				c.owner = root
		var ps := PackedScene.new()
		ps.pack(root)
		print("saved ", ResourceSaver.save(ps, "user://bodies.scn"), " ", faces.size() / 3, " tris each")
		root.free()
		get_tree().quit()
		return
	await get_tree().process_frame
	var t0 := Time.get_ticks_usec()
	ResourceLoader.load_threaded_request("user://bodies.scn")
	var worst := 0
	var frames := 0
	while ResourceLoader.load_threaded_get_status("user://bodies.scn") == ResourceLoader.THREAD_LOAD_IN_PROGRESS:
		var f0 := Time.get_ticks_usec()
		await get_tree().process_frame
		worst = max(worst, Time.get_ticks_usec() - f0)
		frames += 1
	var ps: PackedScene = ResourceLoader.load_threaded_get("user://bodies.scn")
	var t1 := Time.get_ticks_usec()
	var inst := ps.instantiate()
	add_child(inst)
	var t2 := Time.get_ticks_usec()
	await get_tree().physics_frame
	var t3 := Time.get_ticks_usec()
	await get_tree().physics_frame
	var q := PhysicsRayQueryParameters3D.create(Vector3(0, 10, 0), Vector3(0, -10, 0))
	var hit := get_world_3d().direct_space_state.intersect_ray(q)
	print("RESULT load_ms=%.1f frames=%d worst_frame_ms=%.1f instantiate_add_ms=%.1f first_physics_frame_ms=%.1f hit=%s" % [(t1 - t0) / 1000.0, frames, worst / 1000.0, (t2 - t1) / 1000.0, (t3 - t2) / 1000.0, hit.has("position")])
	print("STATS ", PhysX.get_cooking_stats())
	get_tree().quit()
