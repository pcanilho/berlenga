extends Node3D
# Plants in wind: raster and path tracing must draw every part of a plant in the same pose.
#
# Two bamboo culms against a white sky, seen from the side, in a strong wind that stops in one gust. A bamboo's culm is
# its mesh and its leaf sprays are instanced parts (RenderingServer.mesh_set_parts()), which the path tracer moves by
# other means: captures while they fit rendering/pathtracing/vertex_capture_memory_budget_mb, tetrahedral cages past it.
# Shots: one past the memory budget, with and without persistent instances, one with room for the nearest plant only
# (rendering/pathtracing/vertex_capture_triangle_budget), and one with
# rendering/pathtracing/sway_resting_parts off, which has to differ.
# For every row of the crown, the middle of the plant's dark pixels is compared between the shots.
#
# godot --path docs/bench/plant_pose --fixed-fps 30 -- [options]
#   --out=dir        save the shots as PNGs
#   --motion=how     only one shot of the motion vectors in the moving wind: raster, captured, resting or still_parts. At the
#                    same --fixed-fps each launch shows the same moment
#   --many=N         no comparison: N rows of 11 bamboos past the memory budget from the first frame on, then a walk through
#                    them. Poses used before their capture's shader has compiled crash here, or take minutes a frame
#   --changeover=motion or picture
#                    only this: plants change between their captures and their cages while time stands still. motion: each
#                    frame's vectors have to match those with every plant captured. picture: a plant eases to its cage, as
#                    large as in a picture of 1080 lines; the frames called sway show how far the wind moves it in 1/60 s
#   --wind=N         in m/s (default 14, a storm)
#   --frames=N       frames to settle in path tracing (default 24)
# Prints POSE lines, then POSE PASS or POSE FAIL (exit code 1).

# A row's middle may differ by this share of how far the wind moves it.
const ALLOWED := 0.12

var wind := Vector2(14.0, 0.0)
var out := ""
var pt_frames := 24
var motion := ""
var many := 0
var changeover := ""
var env: Environment
var grass: GrassField3D
var camera := Camera3D.new()
var images := {}


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--out="): out = a.substr(6)
		elif a.begins_with("--motion="): motion = a.substr(9)
		elif a.begins_with("--many="): many = int(a.substr(7))
		elif a.begins_with("--changeover="): changeover = a.substr(13)
		elif a.begins_with("--wind="): wind.x = float(a.substr(7))
		elif a.begins_with("--frames="): pt_frames = int(a.substr(9))
	ProjectSettings.set_setting("rendering/pathtracing/tet_cage_async_build", false)
	env = Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color.WHITE
	env.ambient_light_source = Environment.AMBIENT_SOURCE_DISABLED
	env.pathtracing_samples_per_pixel = 1
	env.pathtracing_max_bounces = 1
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)
	var species: PlantSpecies = PlantGenerator.make_bamboo(1, false, {}, 0.0)[0]
	var mesh: Mesh = species.meshes[0]
	var box := mesh.get_aabb()
	print("POSE plant ", box)
	var mm := MultiMesh.new()
	mm.transform_format = MultiMesh.TRANSFORM_3D
	mm.use_custom_data = true
	mm.mesh = mesh
	mm.instance_count = 2
	for i in 2:
		mm.set_instance_transform(i, Transform3D(Basis(Vector3.UP, 1.1 * i), Vector3(-4.5 + 7.0 * i, 0.0, 0.0)))
		mm.set_instance_custom_data(i, Color(0.0, 0.0, 1.0, 0.0))
	var mmi := MultiMeshInstance3D.new()
	mmi.multimesh = mm
	add_child(mmi)
	grass = GrassField3D.new() # Publishes the wind the plants read.
	grass.density = 0.1
	grass.radius = 1.0
	grass.position = Vector3(0.0, -50.0, 0.0)
	grass.trample_enabled = false
	add_child(grass)
	var cam := camera
	cam.fov = 40.0
	cam.position = Vector3(0.0, box.end.y * 0.55, box.end.y * 1.6)
	add_child(cam)
	cam.make_current()
	if many > 0:
		await _many(mm)
		return
	await _shot("raster_still", false, Vector2.ZERO, 0)
	grass.fallback_wind = wind
	for i in 60:
		await get_tree().process_frame
	if not motion.is_empty():
		await _motion()
		return
	if not changeover.is_empty():
		await _changeover(mm, box.end.y)
		return
	Engine.time_scale = 1e-6 # Every shot has the same gust.
	await _shot("raster_wind", false, wind, 0)
	await _shot("pt_captured", true, wind, -1)
	await _shot("pt_resting", true, wind, 1)
	# Without slots, every part is this frame's own.
	ProjectSettings.set_setting("rendering/pathtracing/persistent_instances", false)
	await _shot("pt_resting_no_slots", true, wind, 1)
	ProjectSettings.set_setting("rendering/pathtracing/persistent_instances", true)
	# The nearest bamboo captured, the other one of the same MultiMesh on its cage: culm and leaf sprays switch together.
	var triangles: int = ProjectSettings.get_setting("rendering/pathtracing/vertex_capture_triangle_budget")
	ProjectSettings.set_setting("rendering/pathtracing/vertex_capture_triangle_budget", 1)
	await _shot("pt_nearest", true, wind, 0)
	ProjectSettings.set_setting("rendering/pathtracing/vertex_capture_triangle_budget", triangles)
	ProjectSettings.set_setting("rendering/pathtracing/sway_resting_parts", false)
	await _shot("pt_still_parts", true, wind, 1)
	var ok := _compare("pt_captured")
	ok = _compare("pt_resting") and ok
	ok = _compare("pt_resting_no_slots") and ok
	ok = _compare("pt_nearest") and ok
	if _compare("pt_still_parts"):
		print("POSE: parts left at rest pass too, so the comparison sees nothing")
		ok = false
	print("POSE ", "PASS" if ok else "FAIL")
	get_tree().quit(0 if ok else 1)


func _many(p_first: MultiMesh) -> void:
	for k in many:
		var row := MultiMesh.new()
		row.transform_format = MultiMesh.TRANSFORM_3D
		row.use_custom_data = true
		row.mesh = p_first.mesh
		row.instance_count = 11
		for i in 11:
			row.set_instance_transform(i, Transform3D(Basis(Vector3.UP, 1.1 * i), Vector3(-30.0 + 6.0 * i, 0.0, -10.0 - 4.0 * k)))
			row.set_instance_custom_data(i, Color(0.0, 0.0, 1.0, 0.0))
		var node := MultiMeshInstance3D.new()
		node.multimesh = row
		add_child(node)
	ProjectSettings.set_setting("rendering/pathtracing/vertex_capture_memory_budget_mb", 1)
	env.pathtracing_enabled = true
	grass.fallback_wind = wind
	for i in 60:
		if i >= 30:
			camera.position.z -= 0.5
		await get_tree().process_frame
	print("POSE MANY done")
	get_tree().quit()


# Motion, four bamboos side by side: the camera steps from beside one to beside another (as many captured, another one),
# then room for all comes and goes. Picture, two bamboos: room for one of them goes, and the farther one eases to its cage.
func _changeover(p_multimesh: MultiMesh, p_height: float) -> void:
	var motion_run := changeover == "motion"
	p_multimesh.instance_count = 4 if motion_run else 2
	for i in p_multimesh.instance_count:
		var place := Vector3(-4.5 + 3.0 * i, 0.0, 0.0) if motion_run else Vector3(-1.5 + 3.0 * i, 0.0, 0.0)
		p_multimesh.set_instance_transform(i, Transform3D(Basis(Vector3.UP, 1.1 * i if motion_run else 0.0), place))
		p_multimesh.set_instance_custom_data(i, Color(0.0, 0.0, 1.0, 0.0))
	if not motion_run:
		_aim_at_changing(p_height)
		Engine.time_scale = 0.5 # At --fixed-fps 30.
		for i in 8:
			await get_tree().process_frame
			await RenderingServer.frame_post_draw
			if not out.is_empty():
				get_viewport().get_texture().get_image().save_png(out.path_join("sway_%d.png" % i))
	Engine.time_scale = 1e-6
	env.pathtracing_enabled = true
	ProjectSettings.set_setting("rendering/pathtracing/vertex_capture_memory_budget_mb", 0)
	if motion_run:
		await _changeover_frames("motion", p_height, 34, func(f: int) -> int: return 1000000 if f >= 10 and f < 20 else 1)
	else:
		await _changeover_frames("picture", p_height, 26, func(f: int) -> int: return 1000000 if f < 2 else 1)
		return
	get_tree().quit()


# The farther bamboo, as large as in a picture of 1080 lines at 40 degrees.
func _aim_at_changing(p_height: float) -> void:
	camera.fov = 13.0
	camera.position = Vector3(3.0, p_height * 0.6, 7.0)
	camera.look_at(Vector3(-0.6, p_height * 0.7, 0.0))


func _changeover_frames(p_name: String, p_height: float, p_frames: int, p_room: Callable) -> void:
	var vectors := p_name == "motion"
	var viewport := get_viewport()
	viewport.debug_draw = Viewport.DEBUG_DRAW_MOTION_VECTORS if vectors else Viewport.DEBUG_DRAW_DISABLED
	viewport.use_taa = vectors
	var frames := [[], []]
	for run in 2:
		for f in range(-pt_frames, p_frames if vectors or run == 1 else 1): # Time stands still: one picture of all captured does.
			ProjectSettings.set_setting("rendering/pathtracing/vertex_capture_triangle_budget", p_room.call(f) if run == 1 else 0)
			camera.position = Vector3(-0.6 if vectors and f < 4 else 0.6, p_height * 0.6, 7.0)
			if not vectors:
				_aim_at_changing(p_height)
			await get_tree().process_frame
			await RenderingServer.frame_post_draw
			if f >= 0:
				frames[run].push_back(viewport.get_texture().get_image())
	var line := ""
	var steps := PackedFloat32Array()
	for f in frames[1].size():
		# Motion: against every plant captured. Picture: against the frame before.
		var captured: Image = frames[0][mini(f, frames[0].size() - 1)]
		var other: Image = captured if vectors else frames[1][maxi(f - 1, 0)]
		steps.push_back(frames[1][f].compute_image_metrics(other, true)["root_mean_squared"])
		line += "%.1f " % steps[-1]
		if not out.is_empty():
			frames[1][f].save_png(out.path_join("%s_%03d.png" % [p_name, f]))
			if f < frames[0].size():
				captured.save_png(out.path_join("%s_%03d_captured.png" % [p_name, f]))
	print("POSE changeover %s, RMS difference a frame: %s" % [p_name, line])
	print("POSE changeover %s, captured against cages at the end: %.1f" % [p_name, frames[1][-1].compute_image_metrics(frames[0][-1], true)["root_mean_squared"]])
	if vectors:
		return
	# Evenly to the cage: no step much larger than the others.
	var moving := PackedFloat32Array()
	for step in steps:
		if step > 2.0:
			moving.push_back(step)
	moving.sort()
	var ok := moving.size() > 10 and moving[-1] < 1.5 * moving[moving.size() / 2]
	print("POSE ", "PASS" if ok else "FAIL")
	get_tree().quit(0 if ok else 1)


func _motion() -> void:
	get_viewport().debug_draw = Viewport.DEBUG_DRAW_MOTION_VECTORS
	get_viewport().use_taa = true
	ProjectSettings.set_setting("rendering/pathtracing/sway_resting_parts", motion != "still_parts")
	pt_frames = 40
	await _shot("motion_" + motion, motion != "raster", wind, -1 if motion == "captured" else 1)
	get_tree().quit()


func _shot(p_name: String, p_pt: bool, p_wind: Vector2, p_budget_mb: int) -> void:
	env.pathtracing_enabled = p_pt
	grass.fallback_wind = p_wind
	ProjectSettings.set_setting("rendering/pathtracing/vertex_capture_memory_budget_mb", p_budget_mb)
	for i in (pt_frames if p_pt or not motion.is_empty() else 12):
		if p_name.begins_with("pt_resting") or p_name == "pt_nearest": # A walk aside and back, and a cut, on the way.
			camera.position.x = 0.5 * i if i < 6 else 40.0 if i < 8 else 0.0
		await get_tree().process_frame
	await RenderingServer.frame_post_draw
	var image := get_viewport().get_texture().get_image()
	images[p_name] = image
	if not out.is_empty():
		image.save_png(out.path_join(p_name + ".png"))
	print("POSE shot ", p_name)


# Per row and plant (one a half of the picture), the mean column of the dark pixels: -1 for a row with few.
func _rows(p_name: String, p_half: int) -> PackedFloat32Array:
	var image: Image = images[p_name]
	var w := image.get_width() / 2
	var rows := PackedFloat32Array()
	for y in int(image.get_height() * 0.6): # Below lies the ground.
		var sum := 0.0
		var dark := 0.0
		for x in range(p_half * w, (p_half + 1) * w):
			var d := 1.0 - image.get_pixel(x, y).get_luminance()
			if d > 0.3:
				sum += d * x
				dark += d
		rows.push_back(sum / dark if dark > 6.0 else -1.0)
	return rows


func _compare(p_name: String) -> bool:
	var moved := 0.0
	var off := 0.0
	var count := 0
	for half in 2:
		var still := _rows("raster_still", half)
		var wind := _rows("raster_wind", half)
		var got := _rows(p_name, half)
		for y in still.size():
			if still[y] >= 0.0 and wind[y] >= 0.0 and got[y] >= 0.0:
				moved += absf(wind[y] - still[y])
				off += absf(got[y] - wind[y])
				count += 1
	var share := off / maxf(moved, 1e-3)
	var ok := count > 40 and moved / maxi(count, 1) > 2.0 and share < ALLOWED
	print("POSE %s: %d rows, the wind moves them %.2f px, off raster by %.2f px (%.0f%%): %s" % [p_name, count, moved / maxi(count, 1), off / maxi(count, 1), share * 100.0, "ok" if ok else "WRONG"])
	return ok
