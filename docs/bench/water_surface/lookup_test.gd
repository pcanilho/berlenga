# The lights and waters the waters, the rain, the bubbles, the grass and the terrain look up are the scene's groups
# "_lights_3d" and "_water_bodies" (docs/ideas/optimisation.md, "No walks of the scene"): always what a walk of the
# whole scene finds, and as cheap in a scene of many nodes.
# godot --headless --path docs/bench/water_surface --script lookup_test.gd
extends SceneTree

const NODES := 60000

var fails := 0


func check(ok: bool, what: String) -> void:
	print("%s: %s" % ["PASS" if ok else "FAIL", what])
	if not ok:
		fails += 1


func same(what: String) -> void:
	var lights := root.find_children("*", "Light3D", true, false)
	var waters: Array[Node] = []
	for type: String in ["PhysXWaterSurface3D", "PhysXRiver3D", "PhysXLiveWater3D"]:
		waters.append_array(root.find_children("*", type, true, false))
	var listed := get_nodes_in_group("_lights_3d")
	var bodies := get_nodes_in_group("_water_bodies")
	var ok := listed == lights and bodies.size() == waters.size()
	for w in waters:
		ok = ok and bodies.has(w)
	check(ok, "%s: %d lights, %d waters" % [what, lights.size(), waters.size()])


func _initialize() -> void:
	var world := Node3D.new()
	root.add_child(world)
	await process_frame
	var water := PhysXWaterSurface3D.new()
	world.add_child(water)
	var sun := DirectionalLight3D.new()
	world.add_child(sun)
	var lamp := OmniLight3D.new()
	sun.add_child(lamp)
	world.add_child(SpotLight3D.new())
	same("added")
	world.remove_child(sun)
	same("two taken out")
	world.add_child(sun)
	world.move_child(sun, 0)
	same("back, first in the tree")
	world.add_child(sun.duplicate())
	same("duplicated")
	var packed := PackedScene.new()
	for n: Node in [lamp]:
		n.owner = sun
	packed.pack(sun)
	check(packed.get_state().get_node_groups(0).is_empty(), "the group is not saved with a scene")
	world.add_child(packed.instantiate())
	same("from a scene file")
	lamp.free()
	same("one freed")

	# Many nodes: the waters' steps cost what they did.
	var longest := [0.0, 0.0]
	for pass_i in 2:
		var frames: Array[float] = []
		var last := Time.get_ticks_usec()
		for i in 400:
			await process_frame
			var now := Time.get_ticks_usec()
			frames.append((now - last) / 1000.0)
			last = now
		# The third longest: the water looks for its sun every 60 frames, so a walk shows six times, a stray frame of
		# the machine once or twice.
		frames.sort()
		longest[pass_i] = frames[-3]
		if pass_i == 0:
			var many := Node3D.new()
			for i in NODES:
				many.add_child(Node.new())
			world.add_child(many)
			for i in 60:
				await process_frame
	var t := Time.get_ticks_usec()
	root.find_children("*", "Light3D", true, false)
	var walk := (Time.get_ticks_usec() - t) / 1000.0
	check(longest[1] < longest[0] + 0.5 * walk, "long frames %.1f ms, with %d more nodes %.1f (one walk of the scene: %.1f)" % [longest[0], NODES, longest[1], walk])
	print("LOOKUP_RESULT %s" % ("PASS" if fails == 0 else "FAIL"))
	quit(0 if fails == 0 else 1)
