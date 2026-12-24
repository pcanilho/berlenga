extends SceneTree
# RainFall3D's and SnowFall3D's shelter (the height field their drops and flakes stop on) is left alone while nothing
# falls, and is right again on the first frame something does (docs/ideas/rain.md).
# Run (lavapipe works):
#   xvfb-run -a godot --path docs/bench/rain --rendering-driver vulkan --fixed-fps 30 -s shelter_test.gd
# 1. Dry, a camera that walks draws no height field; in rain or snow it draws one when it has left the
#    middle of the last by a step (ShelterPlace), not one a frame.
# 2. The rain starts after a walk to a roof the field has never seen: from its first frame the picture is the same, pixel
#    for pixel, as with the field drawn on every frame of the walk.
# 3. The same with no shelter differs: the picture does show the drops the roof stops.
# Prints PASS/FAIL lines and quits.

const AFTER := [1, 2, 5, 45] # Frames after the start of the rain.

var fails := 0


func check(label: String, ok: bool, value) -> void:
	print("%s %s = %s" % ["PASS" if ok else "FAIL", label, value])
	if not ok:
		fails += 1


func draws() -> int:
	return RenderingServer.get_perf_feature_counters()["height_field_draws"]


func box(world: Node, size: Vector3, at: Vector3) -> void:
	var m := MeshInstance3D.new()
	m.mesh = BoxMesh.new()
	m.mesh.size = size
	m.position = at
	var mat := StandardMaterial3D.new()
	mat.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	mat.albedo_color = Color.BLACK
	m.material_override = mat
	world.add_child(m)


# A world of its own with ground, a roof 30 m from where the camera starts, and the rain or snow. Side by side in one
# run, since the drops' random numbers go by the clock.
func make_view(kind: String, mode: String) -> Dictionary:
	var view := SubViewport.new()
	view.size = Vector2i(320, 180)
	view.own_world_3d = true
	view.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	root.add_child(view)
	var we := WorldEnvironment.new()
	we.environment = Environment.new()
	we.environment.background_mode = Environment.BG_COLOR
	we.environment.background_color = Color.BLACK
	we.environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	we.environment.ambient_light_color = Color.WHITE
	we.environment.ambient_light_energy = 4.0
	view.add_child(we)
	var sun := DirectionalLight3D.new()
	sun.light_energy = 8.0
	sun.rotation_degrees = Vector3(-30, 160, 0)
	view.add_child(sun)
	var cam := Camera3D.new()
	cam.position = Vector3(-30, 1.7, 6)
	view.add_child(cam)
	box(view, Vector3(200, 1, 40), Vector3(0, -0.5, 0))
	box(view, Vector3(8, 0.2, 8), Vector3(0, 3.5, 2)) # Over what the camera looks at in the end.
	var f: Node3D = ClassDB.instantiate(kind)
	f.shelter_enabled = mode != "none"
	f.set(rate_of(kind), 0.0)
	view.add_child(f)
	for c in f.get_children(true):
		if c is GPUParticles3D:
			c.use_fixed_seed = true
			c.seed = 7
			c.restart(true)
	return {"view": view, "cam": cam, "fall": f, "mode": mode, "shots": []}


func rate_of(kind: String) -> String:
	return "rainfall_rate_override" if kind == "RainFall3D" else "snowfall_rate_override"


func walk(views: Array) -> void:
	for i in 60:
		for v in views:
			v.cam.position.x += 0.5
		await process_frame
		for v in views:
			if v.mode == "always": # As if it were in use all along.
				for c in v.fall.get_children(true):
					if c is GPUParticlesCollisionHeightField3D:
						c.visible = true
						c.global_position = v.cam.global_position


func same(a: Array, b: Array) -> Array:
	var out := []
	for i in a.size():
		out.append(a[i].get_data() == b[i].get_data())
	return out


func _initialize() -> void:
	run()


func run() -> void:
	for kind in ["RainFall3D", "SnowFall3D"]:
		# The counts, with one view alone.
		var one := make_view(kind, "idle")
		for i in 5:
			await process_frame
		var at := draws()
		check("%s: drawn once at the start" % kind, at > 0, at)
		await walk([one])
		check("%s: not drawn while walking dry" % kind, draws() == at, draws() - at)
		one.fall.set(rate_of(kind), 20.0)
		await RenderingServer.frame_post_draw
		check("%s: drawn on the first frame it falls" % kind, draws() - at == 1, draws() - at)
		# What moved in the last 90 frames is kept out of the kept layer, and the boxes are new.
		for i in 100:
			await process_frame
		at = draws()
		await walk([one])
		# 30 m of it, in 4 m steps, one draw each: what stands still goes straight into the kept layer.
		check("%s: drawn at each step of a walk in it, not between" % kind, draws() - at >= 7 and draws() - at <= 10, draws() - at)
		one.view.free()
		await process_frame
		# The pictures.
		var views := [make_view(kind, "idle"), make_view(kind, "always"), make_view(kind, "none")]
		await walk(views)
		for v in views:
			v.fall.set(rate_of(kind), 20.0)
		for i in range(1, AFTER[-1] + 1):
			await RenderingServer.frame_post_draw
			if i in AFTER:
				for v in views:
					v.shots.append(v.view.get_texture().get_image())
		var s := same(views[0].shots, views[1].shots)
		check("%s: the same picture from the first frame" % kind, not s.has(false), s)
		s = same(views[0].shots, views[2].shots)
		check("%s: without a shelter it differs" % kind, not s[-1], s)
		if OS.has_environment("SHELTER_OUT"):
			for v in views:
				v.shots[-1].save_png("%s_%s_%s.png" % [OS.get_environment("SHELTER_OUT"), kind, v.mode])
		for v in views:
			v.view.free()
		await process_frame
	print("RESULT %s" % ("PASS" if fails == 0 else "FAIL %d" % fails))
	quit(1 if fails > 0 else 0)
