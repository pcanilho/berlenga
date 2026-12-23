extends Node3D
# Persistent path tracing slots of MultiMeshes: the still must be the same with the slots on and off.
#   godot --path docs/bench/persistent_mm --rendering-driver vulkan --fixed-fps 30 --resolution 160x90 -- [options]
#   --scene=S       mixed (default): a MultiMesh that merges, one that expands and two with captured vertices; their
#                   materials are edited, one is hidden and shown again, the camera moves, a mesh joins and another is
#                   edited in place at the end.
#                   cages: the only copies are tet-caged (a grove behind the camera, its shadows in view), so the slots
#                   hold cage jobs alone; another plant's cage lands later
#                   parts: tiles of plants drawn as parts under MultiMesh records (ArrayMesh.parts), with levels of detail
#                   and far planes, half of them swaying. The camera goes from far to near and back, a leaf material is
#                   edited: four stills side by side.
#                   moving: mesh instances of every kind that slide, turn, grow, stop, jump, mirror themselves and change
#                   material on the way, with lights among them: what only moved is moved in place in its slot
#   --movers=N      moving: instances (default 60); thousands, with BERLENGA_TLAS_CPU_STATS=30, to time them
#   --tiles=N       parts: tiles of each kind (default 6); hundreds, with BERLENGA_FRAME_CPU_STATS, to time them
#   --lod=off       parts: no levels of detail and no far planes, as rendering/pathtracing/mesh_lod is by default
#   --slots=on|off  rendering/pathtracing/persistent_instances
#   --out=FILE      save the still
#   --compare=FILE  print how many pixels differ from an earlier still
# tools/precheck.sh runs each scene with the slots on and off. BERLENGA_PERSISTENT_VALIDATE=1 must print no
# RT_PERSISTENT_MISMATCH. Run with RD_BLAS_COMPACTION_MOVE_ALL=1 on a software renderer: its BLASes never get smaller when
# compacted, so without it none moves, and the slots' addresses are never encoded again as they are on a GPU.

const EDITED := Color(0.1, 0.8, 0.1)
# Clear frames in a row before path tracing counts as ready: a frame can start another variant once the first is built.
const READY_CLEAR_FRAMES := 8
const READY_LIMIT_MS := 600000
const PARTS_FAR := 26.0 # Past the distance the far planes take over at.
const PARTS_NEAR := 4.0
const PARTS_SHOTS := [20, 36, 52, 64]

var scene := "mixed"
var out := ""
var compare := ""
var mats: Array[Material] = []
var last: Node3D # The MultiMesh that is hidden and shown again.
var camera := Camera3D.new()
var world := WorldEnvironment.new()
var tiles := 6
var movers: Array[MeshInstance3D] = []
var mover_count := 60
var lod := true
var edited_mesh := ArrayMesh.new()
var shots: Array[Image] = []
var clear := 0
var n := -1 # The scene's frame; -1 until path tracing is ready.


func _init() -> void:
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--scene="): scene = a.substr(8)
		elif a.begins_with("--slots="): ProjectSettings.set_setting("rendering/pathtracing/persistent_instances", a.substr(8) != "off")
		elif a == "--lod=off": lod = false
		elif a.begins_with("--tiles="): tiles = a.substr(8).to_int()
		elif a.begins_with("--movers="): mover_count = a.substr(9).to_int()
		elif a.begins_with("--out="): out = a.substr(6)
		elif a.begins_with("--compare="): compare = a.substr(10)
	ProjectSettings.set_setting("rendering/pathtracing/tet_cages", scene == "cages")
	ProjectSettings.set_setting("rendering/pathtracing/tet_cage_async_build", false)
	ProjectSettings.set_setting("rendering/pathtracing/radiance_cache", false) # Not repeatable to the bit.
	# The automatic choice switches to inline shadow rays, a new pipeline variant, some frames in: when depends on how long
	# that variant takes to compile.
	ProjectSettings.set_setting("rendering/pathtracing/inline_shadow_rays_auto", false)
	# Its draw hashes the TLAS instance index, which slots change: another noise pattern, not another picture.
	ProjectSettings.set_setting("rendering/pathtracing/shadow_transmittance_roulette", 0.0)
	if scene == "moving":
		ProjectSettings.set_setting("rendering/pathtracing/mesh_lod", false) # Its levels follow the camera: no slot.
	if scene == "parts" and lod:
		ProjectSettings.set_setting("rendering/pathtracing/mesh_lod", true)
		ProjectSettings.set_setting("rendering/pathtracing/mesh_lod_per_record", true)
	if scene == "cages":
		ProjectSettings.set_setting("rendering/pathtracing/vertex_capture_rest_distance", 1.0)


func _add(p_mesh: Mesh, p_transforms: Array[Transform3D], p_material: Material) -> void:
	var m := MultiMesh.new()
	m.transform_format = MultiMesh.TRANSFORM_3D
	m.mesh = p_mesh
	m.instance_count = p_transforms.size()
	for i in p_transforms.size():
		m.set_instance_transform(i, p_transforms[i])
	var mi := MultiMeshInstance3D.new()
	mi.multimesh = m
	mi.material_override = p_material
	add_child(mi)
	mats.push_back(p_material)
	last = mi


func _grid(p_count: int, p_x: float, p_y: float) -> Array[Transform3D]:
	var list: Array[Transform3D] = []
	for i in p_count:
		list.push_back(Transform3D(Basis(), Vector3(p_x + (i % 4) * 0.6, p_y + (i / 4) * 0.6, 0)))
	return list


func _ready() -> void:
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color(0.4, 0.5, 0.7)
	env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.ambient_light_color = Color.WHITE
	env.pathtracing_enabled = true
	env.pathtracing_samples_per_pixel = 2
	world.environment = env
	add_child(world)
	var sun := DirectionalLight3D.new()
	sun.shadow_enabled = true
	add_child(sun)
	add_child(camera)
	if scene == "cages":
		sun.rotation_degrees = Vector3(-25, 0, 0)
		camera.look_at_from_position(Vector3(0, 1.6, 4), Vector3(0, 0, 0))
		_add_grove()
		return
	if scene == "parts":
		sun.rotation_degrees = Vector3(-40, 30, 0)
		camera.fov = 45.0
		camera.position = Vector3(0, 1.5, PARTS_FAR)
		_add_parts()
		return
	if scene == "moving":
		sun.rotation_degrees = Vector3(-40, 30, 0)
		camera.look_at_from_position(Vector3(0, 3, 7), Vector3(0, 0, 0))
		_add_movers()
		return
	sun.rotation_degrees = Vector3(-40, 30, 0)
	camera.position = Vector3(0, 1, 5)
	var box := BoxMesh.new()
	box.size = Vector3.ONE * 0.4
	var sphere := SphereMesh.new()
	sphere.radius = 0.2
	sphere.height = 0.4
	edited_mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, sphere.get_mesh_arrays())
	for i in 2:
		var m := StandardMaterial3D.new()
		m.albedo_color = Color(0.8, 0.1, 0.1)
		_add([box, edited_mesh][i], _grid(12, [-2.4, 0.5][i], 0.3), m)
	# Captured: vertex() sways with TIME.
	var sh := Shader.new()
	sh.code = """shader_type spatial;
uniform vec3 col : source_color = vec3(0.8, 0.1, 0.1);
void vertex() { VERTEX.x += sin(TIME * 3.0 + VERTEX.y * 5.0) * 0.15; }
void fragment() { ALBEDO = col; }"""
	for i in 2:
		var m := ShaderMaterial.new()
		m.shader = sh
		_add([box, sphere][i], _grid(8, [-2.4, 0.5][i], -1.0), m)


# Flattens a mesh in place, which leaves the instances that draw it as they are.
func _edit_mesh() -> void:
	var data: PackedByteArray = RenderingServer.mesh_get_surface(edited_mesh.get_rid(), 0)["vertex_data"]
	for v in edited_mesh.surface_get_array_len(0): # Positions come first, 12 bytes each.
		data.encode_float(v * 12 + 4, data.decode_float(v * 12 + 4) * 0.4)
	edited_mesh.surface_update_vertex_region(0, 0, data)


func _add_grove() -> void:
	var ground := MeshInstance3D.new()
	var plane := PlaneMesh.new()
	plane.size = Vector2(60, 60)
	ground.mesh = plane
	add_child(ground)
	var sh := Shader.new()
	sh.code = """shader_type spatial;
render_mode rt_vertex_far_rest;
uniform vec3 col : source_color = vec3(0.2, 0.6, 0.25);
void vertex() {
	float h = VERTEX.y + 1.0;
	VERTEX.x += 0.2 * h * h * sin(TIME * 2.0 + NODE_POSITION_WORLD.x);
}
void fragment() { ALBEDO = col; }"""
	var mat := ShaderMaterial.new()
	mat.shader = sh
	var column := CylinderMesh.new()
	column.top_radius = 0.06
	column.bottom_radius = 0.1
	column.height = 2.0
	column.rings = 64
	column.radial_segments = 32
	var rng := RandomNumberGenerator.new()
	rng.seed = 7
	var list: Array[Transform3D] = []
	for i in 60:
		list.push_back(Transform3D(Basis(Vector3.UP, rng.randf() * TAU), Vector3(rng.randf_range(-4, 4), 1.0, rng.randf_range(5.5, 8))))
	_add(column, list, mat)


# Another plant, whose cage lands while the first one's copies hold their slots.
func _add_late_grove() -> void:
	var post := CylinderMesh.new()
	post.top_radius = 0.12
	post.bottom_radius = 0.05
	post.height = 1.6
	post.rings = 48
	post.radial_segments = 24
	var list: Array[Transform3D] = []
	for i in 24:
		list.push_back(Transform3D(Basis(Vector3.UP, i * 0.7), Vector3((i % 8 - 3.5) * 1.1, 0.8, 4.8 + (i / 8) * 0.9)))
	_add(post, list, mats[0])


# A round leaf with levels of detail, so that a plant's records pick theirs one by one.
func _leaf() -> ArrayMesh:
	var sphere := SphereMesh.new()
	sphere.radius = 0.16
	sphere.height = 0.2
	sphere.radial_segments = 8
	sphere.rings = 4
	var im := ImporterMesh.new()
	im.add_surface(Mesh.PRIMITIVE_TRIANGLES, sphere.get_mesh_arrays())
	im.generate_lods(60.0, 0.0, [])
	return im.get_mesh()


func _add_parts() -> void:
	var trunk := BoxMesh.new()
	trunk.size = Vector3(0.12, 2.0, 0.12)
	var leaf := _leaf()
	var planes := QuadMesh.new()
	planes.size = Vector2(1.0, 1.4)
	planes.center_offset = Vector3(0, 1.2, 0)
	var rng := RandomNumberGenerator.new()
	rng.seed = 11
	for kind in 2:
		var bark := StandardMaterial3D.new()
		bark.albedo_color = Color(0.4, 0.25, 0.15)
		var sh := Shader.new()
		sh.code = """shader_type spatial;
render_mode cull_disabled, %s;
uniform vec3 col : source_color = vec3(0.2, 0.6, 0.25);
varying vec3 tint;
void vertex() { %s tint = INSTANCE_CUSTOM.rgb; }
void fragment() { ALBEDO = col * (0.5 + tint); }""" % [["rt_vertex_static", "rt_vertex_far_rest"][kind], ["", "VERTEX.x += 0.03 * sin(TIME * 3.0);"][kind]]
		var m := ShaderMaterial.new()
		m.shader = sh
		mats.push_back(m)
		var leaves := MultiMesh.new()
		leaves.transform_format = MultiMesh.TRANSFORM_3D
		leaves.use_custom_data = true
		var leaf_mesh: ArrayMesh = leaf.duplicate()
		leaf_mesh.surface_set_material(0, m)
		leaves.mesh = leaf_mesh
		leaves.instance_count = 14
		for i in 14:
			leaves.set_instance_transform(i, Transform3D(Basis(Vector3.UP, rng.randf() * TAU), Vector3(rng.randf_range(-0.45, 0.45), rng.randf_range(0.6, 1.8), rng.randf_range(-0.45, 0.45))))
			leaves.set_instance_custom_data(i, Color(rng.randf(), rng.randf(), rng.randf(), 1.0))
		RenderingServer.multimesh_set_rt_merged(leaves.get_rid(), true) # As the plant generators' parts, on any device.
		var plant := ArrayMesh.new()
		plant.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, trunk.get_mesh_arrays())
		plant.surface_set_material(0, bark)
		plant.parts = [leaves]
		plant.parts_thinning = 0.75
		var far: ArrayMesh = ArrayMesh.new()
		far.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, planes.get_mesh_arrays())
		var far_mat := StandardMaterial3D.new() # Never sways: it stands in for resting plants only.
		far_mat.albedo_color = Color(0.7, 0.6, 0.1)
		far_mat.cull_mode = BaseMaterial3D.CULL_DISABLED
		far.surface_set_material(0, far_mat)
		plant.ray_planes = far
		plant.ray_planes_error = 0.25
		for t in tiles:
			var mm := MultiMesh.new()
			mm.transform_format = MultiMesh.TRANSFORM_3D
			mm.use_custom_data = true
			mm.mesh = plant
			mm.instance_count = 3
			var side := ceili(sqrt(tiles))
			var at := Vector3((t % side - (side - 1) * 0.5) * 1.6, 0, -(t / side) * 2.4 - kind * 1.2)
			for i in 3:
				mm.set_instance_transform(i, Transform3D(Basis(Vector3.UP, rng.randf() * TAU).scaled(Vector3.ONE * rng.randf_range(0.8, 1.2)), Vector3((i - 1) * 0.5, -0.4, rng.randf_range(-0.4, 0.4))))
				mm.set_instance_custom_data(i, Color(rng.randf(), rng.randf(), rng.randf(), 1.0))
			var mi := MultiMeshInstance3D.new()
			mi.multimesh = mm
			mi.position = at
			if kind == 1:
				mi.vertex_motion_bound = 0.2 # Captured near, resting far.
			add_child(mi)


# Plain, two materials on one mesh, glass, plain (one of them a light) and a mesh with one-sided faces, in turn.
func _add_movers() -> void:
	var ground := MeshInstance3D.new()
	var plane := PlaneMesh.new()
	plane.size = Vector2(60, 60)
	ground.mesh = plane
	ground.position.y = -0.5
	add_child(ground)
	for i in 5:
		var m := StandardMaterial3D.new()
		m.albedo_color = Color.from_hsv(i * 0.2, 0.7, 0.8, 0.4 if i == 2 else 1.0)
		if i == 2:
			m.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
		elif i == 3:
			m.emission_enabled = true
			m.emission = Color(1.0, 0.8, 0.4)
			m.emission_energy_multiplier = 4.0
		mats.push_back(m)
	var box := BoxMesh.new()
	box.size = Vector3.ONE * 0.4
	var pair := ArrayMesh.new()
	pair.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, box.get_mesh_arrays())
	var knob := SphereMesh.new()
	knob.radius = 0.28
	knob.height = 0.56
	pair.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, knob.get_mesh_arrays())
	pair.surface_set_material(0, mats[0])
	pair.surface_set_material(1, mats[1])
	var quad := QuadMesh.new()
	quad.size = Vector2.ONE * 0.5
	for i in mover_count:
		var mi := MeshInstance3D.new()
		mi.mesh = [box, pair, box, box, quad][i % 5]
		if i % 5 != 1:
			# One light: which of several a ray samples follows their order, another noise pattern with slots.
			mi.material_override = mats[0 if i % 5 == 3 and i != 8 else i % 5]
		add_child(mi)
		movers.push_back(mi)
	_move(0)


func _move(p_frame: int) -> void:
	for i in movers.size():
		var frame := p_frame
		if i % 7 == 3:
			frame = mini(frame, 20 + i % 11) # Stops.
		elif i % 7 == 5:
			frame = frame / 4 * 4 # Moves every fourth frame.
		elif i % 7 == 6:
			continue # Never moves.
		var angle := i * 2.4
		var radius := 0.35 * sqrt(i)
		var at := Vector3(cos(angle) * radius, 0.1 * (i % 4), sin(angle) * radius) + Vector3(sin(frame * 0.1 + i) * 0.4, 0, 0)
		if i % 9 == 4 and frame >= 30:
			at.z += 1.0 # Jumps.
		var basis := Basis(Vector3.UP, frame * 0.05 * (i % 3))
		if i % 6 == 2:
			basis = basis.scaled(Vector3.ONE * (1.0 + 0.3 * sin(frame * 0.2)))
		if i % 8 == 1 and frame >= 40:
			basis = basis.scaled(Vector3(-1, 1, 1)) # Turns inside out.
		movers[i].transform = Transform3D(basis, at)
	if p_frame == 25:
		for i in range(0, movers.size(), 10):
			movers[i].material_override = mats[4]
	elif p_frame == 33:
		mats[0].albedo_color = EDITED
	elif p_frame == 45:
		for i in range(3, movers.size(), 20):
			movers[i].visible = false
	elif p_frame == 52:
		for i in range(3, movers.size(), 20):
			movers[i].visible = true


# How many frames shader compiles take depends on the shader cache. The scene starts once they are done, from the same
# state in every launch: TIME at 0, and an environment of its own, for which the path tracer starts a new viewport state
# (its noise sequence and slots).
func _start_when_ready() -> void:
	const MASK := RenderingServer.RENDERING_NOT_READY_PIPELINE_COMPILATION | RenderingServer.RENDERING_NOT_READY_RT_SHADER_COMPILATION | RenderingServer.RENDERING_NOT_READY_RT_PENDING_SURFACES
	clear = clear + 1 if Engine.get_frames_drawn() > 2 and (int(RenderingServer.get_rendering_not_ready_reasons()) & MASK) == 0 else 0
	if clear < READY_CLEAR_FRAMES:
		if Time.get_ticks_msec() > READY_LIMIT_MS:
			push_error("PERSISTENT_MM path tracing not ready")
			get_tree().quit(1)
		return
	print("PERSISTENT_MM ready after %d frames" % Engine.get_frames_drawn())
	world.environment = world.environment.duplicate()
	RenderingServer.set_shader_time(0.0)
	n = 0


func _process(_delta: float) -> void:
	if n < 0:
		_start_when_ready()
		return
	n += 1
	if scene == "moving":
		_move(n)
	if scene == "cages" and n == 25:
		_add_late_grove()
	if scene == "mixed":
		if n == 25:
			for m in mats:
				if m is ShaderMaterial:
					m.set_shader_parameter("col", EDITED)
				else:
					m.albedo_color = EDITED
		elif n == 35:
			last.visible = false
		elif n == 40:
			last.visible = true
			camera.position.x = 0.3
		elif n == 45:
			# After every edit: once this mesh's BLAS is compacted and moves, every kept slot encodes its addresses again,
			# and nothing writes the slots anew before the still.
			var late := MeshInstance3D.new()
			late.mesh = PrismMesh.new()
			late.mesh.size = Vector3.ONE * 0.4
			late.material_override = mats[0]
			late.position = Vector3(0, 0.6, 0)
			add_child(late)
		elif n == 50:
			_edit_mesh()
	if scene == "parts":
		if n in PARTS_SHOTS:
			await RenderingServer.frame_post_draw
			shots.push_back(get_viewport().get_texture().get_image())
			shots[-1].convert(Image.FORMAT_RGB8)
			if shots.size() == 1:
				camera.position.z = PARTS_NEAR
			elif shots.size() == 2:
				camera.position.z = PARTS_FAR
			elif shots.size() == 3:
				camera.position.z = PARTS_NEAR
				mats[0].set_shader_parameter("col", EDITED)
	if n == 65:
		await RenderingServer.frame_post_draw
		var image := get_viewport().get_texture().get_image()
		image.convert(Image.FORMAT_RGB8)
		if not shots.is_empty():
			image = Image.create_empty(shots[0].get_width() * shots.size(), shots[0].get_height(), false, Image.FORMAT_RGB8)
			for i in shots.size():
				image.blit_rect(shots[i], Rect2i(Vector2i(), shots[i].get_size()), Vector2i(i * shots[i].get_width(), 0))
		if not out.is_empty():
			image.save_png(out)
		if not compare.is_empty():
			print("PERSISTENT_MM %s differing_pixels=%d" % [scene, _differing(image, Image.load_from_file(compare))])
		print("PERSISTENT_MM done")
		get_tree().quit()


func _differing(p_a: Image, p_b: Image) -> int:
	if p_b == null or p_b.get_size() != p_a.get_size():
		return p_a.get_width() * p_a.get_height()
	p_b.convert(Image.FORMAT_RGB8)
	var a := p_a.get_data()
	var b := p_b.get_data()
	var count := 0
	for i in range(0, a.size(), 3):
		if a[i] != b[i] or a[i + 1] != b[i + 1] or a[i + 2] != b[i + 2]:
			count += 1
	return count
