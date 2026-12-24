extends SceneTree
# A cloth that stops between two physics steps of one frame (PhysXCloth3D on the processor): only a frame's last step
# writes the drawn mesh, so a cloth stopped after an earlier one must still be drawn where that step left it.
#
# godot --headless --path docs/bench/cloth_touch --script stop_test.gd

var failures := 0


func _check(ok: bool, what: String) -> void:
	print("%s %s" % ["PASS" if ok else "FAIL", what])
	failures += 0 if ok else 1


func _initialize() -> void:
	# About eight steps in every frame.
	Engine.physics_ticks_per_second = 240
	Engine.max_physics_steps_per_frame = 16
	Engine.max_fps = 30
	await process_frame
	var stops := {
		"its simulation is switched off": func(cloth: Node3D) -> void: cloth.set("simulating", false),
		"the tree pauses": func(_cloth: Node3D) -> void: paused = true,
		"its node is disabled": func(cloth: Node3D) -> void: cloth.process_mode = Node.PROCESS_MODE_DISABLED,
	}
	for how: String in stops:
		var cloth: Node3D = ClassDB.instantiate("PhysXCloth3D")
		cloth.set("simulation_mode", 2) # the processor's solver
		cloth.set("grid_size", Vector2(1, 1))
		cloth.set("grid_columns", 12)
		cloth.set("grid_rows", 12)
		cloth.set("pin_mode", 0) # carried off by the wind, so every step moves it
		cloth.set("weather_wind", false)
		cloth.set("wind_turbulence", 0.0)
		cloth.set("wind", Vector3(0, 0, 4))
		cloth.position = Vector3(0, 100, 0)
		root.add_child(cloth)
		for i in 60:
			await physics_frame
		await process_frame
		await physics_frame # before the frame's first step
		await physics_frame # before its second
		var frame := Engine.get_process_frames()
		stops[how].call(cloth)
		await physics_frame
		var between := Engine.get_process_frames() == frame
		await process_frame
		await process_frame
		var arrays := RenderingServer.mesh_surface_get_arrays((cloth as GeometryInstance3D).get_base(), 0)
		var drawn: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
		var box := AABB(drawn[0], Vector3.ZERO)
		for p in drawn:
			box = box.expand(p)
		var kept := (cloth as VisualInstance3D).get_aabb()
		var off := box.get_center().distance_to(kept.get_center())
		_check(between, "the cloth stops between two steps of a frame")
		_check(kept.get_center().z > 0.1, "the wind was carrying it (%.2f m so far)" % kept.get_center().z)
		_check(off < 1e-4, "drawn where its last step left it when %s (%.2f mm off)" % [how, off * 1000.0])
		paused = false
		cloth.free()
	print("STOP_RESULT %s" % ("PASS" if failures == 0 else "FAIL"))
	quit(0 if failures == 0 else 1)
