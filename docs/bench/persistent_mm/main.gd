extends Node3D
# Persistent path tracing slots of MultiMeshes: the still must be the same with the slots on and off.
#   godot --path docs/bench/persistent_mm --rendering-driver vulkan --fixed-fps 30 --resolution 160x90 -- [options]
#   --scene=S       mixed (default): a MultiMesh that merges, one that expands and two with captured vertices; their
#                   materials are edited, one is hidden and shown again, the camera moves, a mesh joins and another is
#                   edited in place at the end.
#                   cages: the only copies are tet-caged (a grove behind the camera, its shadows in view), so the slots
#                   hold cage jobs alone; another plant's cage lands later. Then path tracing pauses for longer than an untraced
#                   cage is kept, and goes on. Last, the first plant loses its cage and a third one's
#                   lands, while the second keeps its slots.
#                   bare: the grove with custom data, whose copies share their cage's rows, and copies in view without
#                   colours or custom data, written by the GPU record pass
#                   near: a grove in view of which only the nearest plants are captured one by one (vertex_capture_triangle_budget)
#                   and the others follow their cages. The camera walks along it, so other plants are the nearest, stands still, and
#                   the material is edited: three stills side by side. While the same plants are captured the grove must keep its slot
#                   parts: tiles of plants drawn as five parts of four materials under MultiMesh records (ArrayMesh.parts),
#                   with levels of detail and far planes, half of them swaying. The camera goes from far to near and back, a leaf material is
#                   edited: four stills side by side.
#                   rest: tiles of blades with rest variants (rt_vertex_rest_variants), the far ones resting. One is walked
#                   through (its blades drop over ten frames), one is hidden and shown, one is moved and one mirrored, the
#                   material is edited, the camera walks in and back out: five stills side by side.
#                   walk: rest's tiles, 5 km from their nodes' origins, their blades turned towards the camera and thinned with
#                   the distance from it, as a grass field's are. The camera walks past them, leaves and comes back: two
#                   stills, before and after. Between "walking" and "walked" every tile must stay one BLAS
#                   (BERLENGA_TLAS_CPU_STATS, RT_GRASS_PATCHES).
#                   cut: walk's tiles, the camera jumping from one end of them to the other in one frame: a still before, one
#                   16 frames after.
#                   views: walk's tiles seen by two path traced viewports from both ends, both still. Between "watching" and
#                   "watched" a tile is baked at most once more, to be compacted: each keeps the records of its nearest view. A still of each.
#                   moving: mesh instances of every kind that slide, turn, grow, stop, jump, mirror themselves and change
#                   material on the way, with lights among them: what only moved is moved in place in its slot. MultiMeshes
#                   (merged ones and expanded ones) do the same, and one has a record edited on the way
#                   lods: mesh instances with levels of detail, near to far. The camera walks past their switches in small steps and
#                   jumps back, one instance walks away by itself, some change their lod_bias: seven stills side by side.
#                   shaped: mesh instances whose vertex() makes their shape, as terrain pieces' does: captured once and kept, while
#                   some sway and are captured every frame. The shape changes, one moves, one hides and shows, the camera walks:
#                   seven stills side by side.
#                   stream: plots of tet-caged plants, of lumps written by the GPU record pass and of balls that merge, each of
#                   another size, two of which leave and two come every frame, as on a walk: what one gives up in the slots'
#                   arrays others take. A still halfway and one of the last frame, whose newest plots must have no motion (--motion).
#   --patches=on|off  rest, walk, cut, views: rendering/pathtracing/grass_patches
#   --keep=on|off   rest, walk, cut, views: the blades' colour, which a stain map rewritten in place changes on the way
#                   without moving a blade, is kept with their captures and records (RT_KEEP_0), or worked out at each hit:
#                   the stills must agree
#   --plants=on|off|switch  parts: rendering/pathtracing/merge_plant_parts; switch: off and on again every 3 frames
#   --dolly         parts: the camera walks from far to near and back, a step a frame, instead of jumping
#   --movers=N      moving: instances (default 60); thousands, with BERLENGA_TLAS_CPU_STATS=30, to time them
#   --groups=N      moving: MultiMeshes (default 8) of --copies=N each (default 12)
#   --group-light   moving: an expanded MultiMesh emits. Only for BERLENGA_PERSISTENT_VALIDATE=1: which light a ray samples
#                   follows their order, so the still's noise differs with slots
#   --fall          moving: every copy of the expanded MultiMeshes moves each frame, as falling leaves do
#   --motion        the still also holds the frame's motion vectors, bit for bit (velocity_dump.gd)
#   --gpu-records=on|off  rendering/pathtracing/gpu_tlas_records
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
const CAGES_PAUSE := 40 # Frame path tracing stops at in the cages scene, once both plants hold slots.
const CAGES_RESUME := 180 # Past the 120 frames a cage outlives its last trace.
const CAGES_EDIT := 190 # The first plant's mesh takes a blend shape, so it has no cage any more: the other's moves up in the shared tables.
const CAGES_NEXT := 200 # A third plant's cage lands where the second's stood.
const CAGES_STILL := 220
const REST_SHOTS := [20, 48, 72, 84, 104]
const LODS_SHOTS := [15, 25, 35, 44, 49, 54, 64]
const REST_BLADES := 1200
const STREAM_SHOTS := [50, 100]
const STAINS := [34, 58, 130] # Frames the map the blades take their colour from is rewritten in place at (--keep).
const WALK_SHOTS := [20, 150]
const NEAR_SHOTS := [40, 80, 120] # Before the walk, after it, and after the edit.
const WALK_FROM := 21
const WALK_TO := 100
const WALK_STEP := 0.05
const WALK_OFFSET := Vector3(5000, 0, 0)
const CUT_AT := 60
const CUT_SHOTS := [60, 76]
const VIEWS_SHOT := 150
const REST_FAR := Vector3(0, 1.6, 7.5)
const REST_OPPOSITE := Vector3(0, 1.6, -13.5) # As far from the tiles, on their other side.
const REST_NEAR := Vector3(0.4, 0.9, 1.0)

const VelocityDump := preload("velocity_dump.gd")

var scene := "mixed"
var keep := "" # --keep: "on", "off", or none (no stains).
var stain: ImageTexture
var out := ""
var compare := ""
var mats: Array[Material] = []
var last: Node3D # The MultiMesh that is hidden and shown again.
var grove_mesh := ArrayMesh.new() # The first plant of the cages scene.
var grove_arrays: Array
var camera := Camera3D.new()
var second: SubViewport # views: the second one.
var world := WorldEnvironment.new()
var tiles := 6
var movers: Array[MeshInstance3D] = []
var mover_count := 60
var groups: Array[MultiMeshInstance3D] = []
var group_count := 8
var comers: Array[Node3D] = []
var group_copies := 12
var group_light := false
var fall := false
var motion := false
var velocity: VelocityDump
var lod := true
var switch_plants := false
var dolly := false
var edited_mesh := ArrayMesh.new()
var shots: Array[Image] = []
var rest_tiles: Array[MultiMeshInstance3D] = []
var clear := 0
var plots: Array[MultiMeshInstance3D] = []
var plot_rng := RandomNumberGenerator.new()


# The scenes on the rest tiles whose blades follow the camera.
func _follows_camera() -> bool:
	return scene in ["walk", "cut", "views"]
var cage_jobs_held := 0 # Over the frames: plant copies on animated cages in the slots, and of those the ones sent to the GPU.
var cage_jobs_sent := 0
# And of docs/ideas/settled-buffers.md: a scene that never takes one of its paths says nothing about it.
const RUNNING := ["rt_mm_jobs_sent_total", "rt_slot_entries_reused", "rt_slot_resets"] # Counted over the run by the engine.
var rested := { "rt_mm_jobs_kept": 0, "rt_mm_jobs_sent": 0, "rt_cages_captured": 0, "rt_cages_in_place": 0, "address_reads": 0, "address_reads_settled": 0, "rt_mm_jobs_sent_total": 0, "rt_slot_entries_reused": 0, "rt_slot_resets": 0 }
var n := -1 # The scene's frame; -1 until path tracing is ready.


func _init() -> void:
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--scene="): scene = a.substr(8)
		elif a.begins_with("--slots="): ProjectSettings.set_setting("rendering/pathtracing/persistent_instances", a.substr(8) != "off")
		elif a.begins_with("--keep="): keep = a.substr(7)
		elif a.begins_with("--patches="): ProjectSettings.set_setting("rendering/pathtracing/grass_patches", a.substr(10) != "off")
		elif a.begins_with("--plants="):
			ProjectSettings.set_setting("rendering/pathtracing/merge_plant_parts", a.substr(9) != "off")
			switch_plants = a.substr(9) == "switch"
		elif a == "--dolly": dolly = true
		elif a == "--lod=off": lod = false
		elif a.begins_with("--tiles="): tiles = a.substr(8).to_int()
		elif a.begins_with("--movers="): mover_count = a.substr(9).to_int()
		elif a.begins_with("--groups="): group_count = a.substr(9).to_int()
		elif a.begins_with("--copies="): group_copies = a.substr(9).to_int()
		elif a == "--group-light": group_light = true
		elif a == "--fall": fall = true
		elif a == "--motion": motion = true
		elif a.begins_with("--gpu-records="): ProjectSettings.set_setting("rendering/pathtracing/gpu_tlas_records", a.substr(14) != "off")
		elif a.begins_with("--out="): out = a.substr(6)
		elif a.begins_with("--compare="): compare = a.substr(10)
	ProjectSettings.set_setting("rendering/pathtracing/tet_cages", scene in ["cages", "bare", "near", "stream"])
	ProjectSettings.set_setting("rendering/pathtracing/tet_cage_async_build", false)
	ProjectSettings.set_setting("rendering/pathtracing/radiance_cache", false) # Not repeatable to the bit.
	# The automatic choice switches to inline shadow rays, a new pipeline variant, some frames in: when depends on how long
	# that variant takes to compile.
	ProjectSettings.set_setting("rendering/pathtracing/inline_shadow_rays_auto", false)
	# Its draw hashes the TLAS instance index, which slots change: another noise pattern, not another picture.
	ProjectSettings.set_setting("rendering/pathtracing/shadow_transmittance_roulette", 0.0)
	if scene == "moving":
		ProjectSettings.set_setting("rendering/pathtracing/mesh_lod", false) # The lods scene has them.
	if scene == "lods":
		ProjectSettings.set_setting("rendering/pathtracing/mesh_lod", true)
	if scene == "parts" and lod:
		ProjectSettings.set_setting("rendering/pathtracing/mesh_lod", true)
		ProjectSettings.set_setting("rendering/pathtracing/mesh_lod_per_record", true)
	if scene == "near":
		ProjectSettings.set_setting("rendering/pathtracing/vertex_capture_triangle_budget", 60000) # 14 of its 60 plants.
	if scene in ["cages", "bare", "near", "rest", "stream"] or _follows_camera():
		ProjectSettings.set_setting("rendering/pathtracing/vertex_capture_rest_distance", 1.0)
	if scene == "rest" or _follows_camera():
		ProjectSettings.set_setting("rendering/pathtracing/vertex_capture_memory_budget_mb", 1) # Rests tiles in view.


func _add(p_mesh: Mesh, p_transforms: Array[Transform3D], p_material: Material, p_custom := false) -> void:
	var m := MultiMesh.new()
	m.transform_format = MultiMesh.TRANSFORM_3D
	m.use_custom_data = p_custom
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
	if motion:
		velocity = VelocityDump.new()
		var compositor := Compositor.new()
		var effects: Array[CompositorEffect] = [velocity]
		compositor.compositor_effects = effects
		world.compositor = compositor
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
	if scene in ["cages", "bare"]:
		sun.rotation_degrees = Vector3(-25, 0, 0)
		camera.look_at_from_position(Vector3(0, 1.6, 4), Vector3(0, 0, 0))
		_add_grove()
		if scene == "bare":
			_add_bare()
		return
	if scene == "near":
		sun.rotation_degrees = Vector3(-40, 30, 0)
		camera.look_at_from_position(Vector3(-2.5, 1.8, 10), Vector3(-1, 0.8, 5))
		_add_grove()
		return
	if scene == "stream":
		sun.rotation_degrees = Vector3(-40, 30, 0)
		camera.look_at_from_position(Vector3(-2.5, 2.4, 12), Vector3(-0.5, 0.6, 5))
		_add_grove()
		_add_bare()
		var ball := SphereMesh.new()
		ball.radius = 0.15
		ball.height = 0.3
		ball.radial_segments = 8
		ball.rings = 4
		_add(ball, _grid(6, 1.0, 0.2), StandardMaterial3D.new())
		plot_rng.seed = 11
		for i in 48:
			_add_plot()
		return
	if scene == "parts":
		sun.rotation_degrees = Vector3(-40, 30, 0)
		camera.fov = 45.0
		camera.position = Vector3(0, 1.5, PARTS_FAR)
		_add_parts()
		return
	if scene == "rest" or _follows_camera():
		sun.rotation_degrees = Vector3(-35, 40, 0)
		camera.fov = 40.0
		camera.look_at_from_position(REST_FAR, Vector3(0, 0, -1))
		_add_rest_tiles()
		if scene == "views":
			second = SubViewport.new()
			second.size = get_window().size
			second.render_target_update_mode = SubViewport.UPDATE_ALWAYS
			add_child(second)
			var eye := Camera3D.new()
			eye.fov = camera.fov
			second.add_child(eye)
			eye.look_at_from_position(REST_OPPOSITE, Vector3(0, 0, -5))
		return
	if scene == "shaped":
		sun.rotation_degrees = Vector3(-30, 40, 0)
		camera.fov = 50.0
		camera.look_at_from_position(Vector3(0, 3.5, 5.0), Vector3(0, 0, -1.8))
		_add_shaped()
		return
	if scene == "lods":
		sun.rotation_degrees = Vector3(-40, 30, 0)
		camera.fov = 40.0
		camera.position = Vector3(0, 1.8, 14)
		_add_lods()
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
varying vec3 own;
void vertex() {
	float h = VERTEX.y + 1.0;
	VERTEX.x += 0.2 * h * h * sin(TIME * 2.0 + NODE_POSITION_WORLD.x);
	own = INSTANCE_CUSTOM.rgb;
}
void fragment() { ALBEDO = col + own; }"""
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
	grove_arrays = column.get_mesh_arrays()
	grove_mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, grove_arrays)
	_add(grove_mesh, list, mat, scene in ["bare", "near"])
	if scene == "near": # A tint of its own for each plant: a hit must read its own plant's data.
		for i in list.size():
			(last as MultiMeshInstance3D).multimesh.set_instance_custom_data(i, Color(rng.randf() * 0.7, rng.randf() * 0.3, rng.randf() * 0.7))


# Lumps on the ground in view: still, one entry a copy, no colours or custom data.
func _add_bare() -> void:
	var lump := BoxMesh.new()
	lump.size = Vector3.ONE * 0.3
	var sh := Shader.new()
	sh.code = """shader_type spatial;
varying vec4 custom;
void vertex() { custom = INSTANCE_CUSTOM; }
void fragment() { ALBEDO = vec3(0.6, 0.4, 0.2) + custom.rgb; }"""
	var mat := ShaderMaterial.new()
	mat.shader = sh
	_add(lump, _grid(16, -1.2, 0.2), mat)
	RenderingServer.multimesh_set_rt_instanced((last as MultiMeshInstance3D).multimesh.get_rid(), true)


# A plot of one of the three plants the scene began with, filled copy by copy.
func _add_plot() -> void:
	var kind := plot_rng.randi() % 3
	var first := get_child(get_child_count() - 1)
	for c in get_children():
		if c is MultiMeshInstance3D and c.material_override == mats[kind]:
			first = c
			break
	var list: Array[Transform3D] = []
	var corner := Vector3(plot_rng.randf_range(-4, 3), [1.0, 0.15, 0.15][kind], plot_rng.randf_range(2, 9))
	for i in plot_rng.randi_range(1, 14):
		list.push_back(Transform3D(Basis(Vector3.UP, plot_rng.randf() * TAU), corner + Vector3(plot_rng.randf() * 1.5, 0, plot_rng.randf() * 1.5)))
	_add((first as MultiMeshInstance3D).multimesh.mesh, list, mats[kind], kind == 0)
	mats.pop_back()
	if kind == 1:
		RenderingServer.multimesh_set_rt_instanced((last as MultiMeshInstance3D).multimesh.get_rid(), true)
	plots.push_back(last)


# Another plant, whose cage lands while the first one's copies hold their slots (past the 1 m rest distance, or it takes none).
func _add_late_grove(p_height: float) -> void:
	var post := CylinderMesh.new()
	post.top_radius = 0.12
	post.bottom_radius = 0.05
	post.height = p_height
	post.rings = 48
	post.radial_segments = 24
	var list: Array[Transform3D] = []
	for i in 24:
		list.push_back(Transform3D(Basis(Vector3.UP, i * 0.7), Vector3((i % 8 - 3.5) * 1.1, p_height * 0.5, 5.6 + (i / 8) * 0.9)))
	_add(post, list, mats[0])


func _with_lods(p_sphere: SphereMesh, p_radius: float, p_segments: int) -> ArrayMesh:
	p_sphere.radius = p_radius
	p_sphere.radial_segments = p_segments
	p_sphere.rings = p_segments / 2
	var im := ImporterMesh.new()
	im.add_surface(Mesh.PRIMITIVE_TRIANGLES, p_sphere.get_mesh_arrays())
	im.generate_lods(60.0, 0.0, [])
	return im.get_mesh()


# A round leaf with levels of detail, so that a plant's records pick theirs one by one.
func _leaf() -> ArrayMesh:
	var sphere := SphereMesh.new()
	sphere.height = 0.2
	return _with_lods(sphere, 0.16, 8)


# Mesh instances with levels of detail, near to far, so that a walk takes each past its switches at another time.
func _add_lods() -> void:
	var sphere := SphereMesh.new()
	sphere.height = 0.8
	var mesh := _with_lods(sphere, 0.4, 32)
	for i in 3:
		var m := StandardMaterial3D.new()
		m.albedo_color = Color.from_hsv(i * 0.3, 0.7, 0.8)
		m.roughness = 0.4
		mats.push_back(m)
	for i in 60:
		var mi := MeshInstance3D.new()
		mi.mesh = mesh
		mi.material_override = mats[i % 3]
		mi.scale = Vector3.ONE * (0.6 + 0.15 * (i % 5))
		mi.position = Vector3((i % 6 - 2.5) * (1.25 + 0.12 * (i / 6)), 0.32 * (i / 6), -1.3 * (i / 6))
		add_child(mi)
		movers.push_back(mi)


# Pieces shaped by their shader: every fifth one sways with TIME.
func _add_shaped() -> void:
	var plane := PlaneMesh.new()
	plane.size = Vector2.ONE * 1.1
	plane.subdivide_width = 14
	plane.subdivide_depth = 14
	for sways in 2:
		var shader := Shader.new()
		shader.code = """shader_type spatial;
uniform vec3 col : source_color = vec3(0.7, 0.5, 0.3);
uniform float height = 0.3;
void vertex() {
	vec2 p = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xz;
	VERTEX.y += height * sin(p.x * 3.0%s) * cos(p.y * 2.0);
	NORMAL = normalize(vec3(-height * 3.0 * cos(p.x * 3.0%s) * cos(p.y * 2.0), 1.0, height * 2.0 * sin(p.x * 3.0%s) * sin(p.y * 2.0)));
}
void fragment() {
	ALBEDO = col;
}
""".replace("%s", " + TIME * 4.0" if sways else "")
		var m := ShaderMaterial.new()
		m.shader = shader
		mats.push_back(m)
	mats[1].set_shader_parameter("col", Color(0.3, 0.6, 0.3))
	for i in 40:
		var mi := MeshInstance3D.new()
		mi.mesh = plane
		mi.material_override = mats[1 if i % 5 == 4 else 0]
		mi.position = Vector3((i % 8 - 3.5) * 1.1, 0, -1.1 * (i / 8))
		add_child(mi)
		movers.push_back(mi)


func _shaped_step() -> void:
	if n >= 5 and n < 60:
		camera.position.x += 0.01
	if n == 25:
		mats[0].set_shader_parameter("height", 0.5)
	elif n >= 32 and n < 36:
		movers[10].position.y += 0.1
	elif n == 40:
		movers[3].visible = false
	elif n == 46:
		movers[3].visible = true
		mats[0].set_shader_parameter("col", EDITED)


func _lods_step() -> void:
	if n >= 5 and n < 45:
		camera.position.z -= 0.2 # Small steps: most copies keep their level, a few switch.
	elif n == 50:
		camera.position.z = 16.0 # And a jump back.
	if n >= 20 and n < 40:
		movers[7].position.y += 0.05
		movers[7].position.z -= 0.4 # Away from the camera, through levels of its own.
	elif n == 55:
		for i in range(1, movers.size(), 7):
			movers[i].lod_bias = 0.25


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
		# A leaf with holes: its hit runs its shader to know them, the others' do not.
		var holes := ShaderMaterial.new()
		holes.shader = Shader.new()
		holes.shader.code = sh.code.replace("void fragment() {", "void fragment() { if (fract(UV.x * 6.0) < 0.5) { discard; }")
		# Two-sided as the leaves are, so in one object with them; the bark is not.
		var moss := bark.duplicate()
		moss.albedo_color = Color(0.2, 0.3, 0.6)
		moss.cull_mode = BaseMaterial3D.CULL_DISABLED
		# Three kinds of leaf and two of twig, of four materials: a plant's parts span one box.
		var plant_parts: Array[MultiMesh] = []
		for part in 5:
			var twig := part >= 3
			var leaves := MultiMesh.new()
			leaves.transform_format = MultiMesh.TRANSFORM_3D
			leaves.use_custom_data = true
			var leaf_mesh: ArrayMesh = leaf.duplicate()
			leaf_mesh.surface_set_material(0, [m, m, holes, bark, moss][part])
			leaves.mesh = leaf_mesh
			leaves.instance_count = 6 + part
			for i in leaves.instance_count:
				var shape := Basis(Vector3.UP, rng.randf() * TAU).scaled(Vector3(0.15, 1.2, 0.15) if twig else Vector3.ONE * (1.0 - 0.2 * part))
				leaves.set_instance_transform(i, Transform3D(shape, Vector3(rng.randf_range(-0.45, 0.45), rng.randf_range(0.6, 1.8), rng.randf_range(-0.45, 0.45))))
				leaves.set_instance_custom_data(i, Color(rng.randf(), rng.randf(), rng.randf(), 1.0))
			RenderingServer.multimesh_set_rt_merged(leaves.get_rid(), true) # As the plant generators' parts, on any device.
			plant_parts.push_back(leaves)
		var plant := ArrayMesh.new()
		plant.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, trunk.get_mesh_arrays())
		plant.surface_set_material(0, bark)
		plant.parts = plant_parts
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


# Nine tiles of blades. Each copy at rest is one of three shared variants (leans), stretched by its rest transform.
func _add_rest_tiles() -> void:
	var ground := MeshInstance3D.new()
	var plane := PlaneMesh.new()
	plane.size = Vector2(30, 30)
	ground.mesh = plane
	add_child(ground)
	var sh := Shader.new()
	sh.code = """shader_type spatial;
render_mode cull_disabled, rt_vertex_rest_variants;
%s
uniform sampler2D stain : filter_nearest;
uniform vec3 col : source_color = vec3(0.2, 0.6, 0.25);
uniform float facing = 0.0;
uniform vec4 band; // The eye's xz, the distance the blades are gone at and the run they shrink over (0: none).
varying vec3 tint;
vec3 blade(vec2 p, float lean) { return vec3(p.x * (1.0 - 0.8 * p.y), p.y * cos(lean * p.y), p.y * sin(lean * p.y)); }
void vertex() {
	vec2 p = vec2(VERTEX.x, VERTEX.y + 0.5);
#ifdef KEEP
	if (IN_RAY_TRACING) {
		p = vec2(UV.x - 0.5, 1.0 - UV.y); // VERTEX is the hit: the captures hold no strip.
	}
#endif
	tint = vec3(UV, 0.0);
	if (!IN_RAY_TRACING && IN_RT_REST && INSTANCE_CUSTOM.x < 0.0) {
		float lean = INSTANCE_CUSTOM.y * 0.45;
		VERTEX = blade(p, lean);
		NORMAL = vec3(0.0, -sin(lean * p.y), cos(lean * p.y));
		RT_REST_VARIANT = -1;
	} else {
		// Custom: x the cut share of the height (1: gone), y the variant, z the height, w the colour.
		int variant = int(INSTANCE_CUSTOM.y);
		float lean = float(variant) * 0.45;
		float h = INSTANCE_CUSTOM.z * (1.0 - INSTANCE_CUSTOM.x);
		vec3 base = MODEL_MATRIX[3].xyz;
		if (band.w > 0.0) {
			h *= clamp((band.z - length(base.xz - band.xy)) / band.w, 0.0, 1.0);
		}
		vec2 cam = normalize((inverse(mat3(MODEL_MATRIX)) * (MAIN_CAM_INV_VIEW_MATRIX[3].xyz - base)).xz);
		vec2 across = vec2(1.0, 0.0) + vec2(-cam.y, cam.x) * sign(cam.x + 1e-6) * (1.0 - abs(cam.y)) * facing;
		mat4 rest = mat4(vec4(across.x * 0.05, 0.0, across.y * 0.05, 0.0), vec4(0.0, h, 0.0, 0.0), vec4(0.0, 0.0, h, 0.0), vec4(0.0, 0.0, 0.0, 1.0));
		VERTEX = (rest * vec4(blade(p, lean), 1.0)).xyz;
		NORMAL = vec3(0.0, -sin(lean * p.y), cos(lean * p.y));
		if (IN_RT_REST) {
			RT_REST_VARIANT = h > 1e-3 ? variant : -1;
			RT_REST_TRANSFORM = rest;
		} else {
			VERTEX.x += 0.1 * p.y * sin(TIME * 2.0 + NODE_POSITION_WORLD.x);
		}
		vec2 kept;
#ifdef KEEP
		if (IN_RAY_TRACING) {
			kept = uintBitsToFloat(RT_KEEP_0.xy);
		} else
#endif
		{
			kept = vec2(INSTANCE_CUSTOM.w, 0.3 + textureLod(stain, fract(base.xz * 0.37), 0.0).r);
#ifdef KEEP
			RT_KEEP_0 = uvec4(floatBitsToUint(kept), 0u, 0u);
#endif
		}
		tint = vec3(UV.y, kept);
	}
}
void fragment() { ALBEDO = col * (0.4 + tint); }""" % ("#define KEEP" if keep == "on" else "")
	stain = ImageTexture.create_from_image(_stain(1))
	var mat := ShaderMaterial.new()
	mat.shader = sh
	mat.set_shader_parameter("stain", stain)
	mats.push_back(mat)
	var offset := Vector3()
	if _follows_camera():
		mat.set_shader_parameter("facing", 0.6)
		offset = WALK_OFFSET
	var strip := PlaneMesh.new()
	strip.orientation = PlaneMesh.FACE_Z
	strip.size = Vector2.ONE
	strip.subdivide_depth = 2
	strip.material = mat
	var variants: Array[RID] = []
	for v in 3:
		var one := MultiMesh.new()
		one.transform_format = MultiMesh.TRANSFORM_3D
		one.use_custom_data = true
		one.mesh = strip
		one.instance_count = 1
		one.set_instance_transform(0, Transform3D())
		one.set_instance_custom_data(0, Color(-1, v, 0, 0))
		var hidden := MultiMeshInstance3D.new()
		hidden.multimesh = one
		hidden.layers = 0
		hidden.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
		add_child(hidden)
		variants.push_back(hidden.get_instance())
	var rng := RandomNumberGenerator.new()
	rng.seed = 5
	for t in 9:
		var mm := MultiMesh.new()
		mm.transform_format = MultiMesh.TRANSFORM_3D
		mm.use_custom_data = true
		mm.mesh = strip
		mm.instance_count = REST_BLADES
		for i in REST_BLADES:
			mm.set_instance_transform(i, Transform3D(Basis(Vector3.UP, rng.randf() * TAU), offset + Vector3(rng.randf_range(-1, 1), 0, rng.randf_range(-1, 1))))
			mm.set_instance_custom_data(i, Color(1.0 if rng.randf() < 0.1 else 0.0, rng.randi() % 3, rng.randf_range(0.2, 0.5), rng.randf()))
		var mi := MultiMeshInstance3D.new()
		mi.multimesh = mm
		mi.custom_aabb = AABB(offset + Vector3(-1.2, 0, -1.2), Vector3(2.4, 0.6, 2.4))
		mi.position = Vector3((t % 3 - 1) * 2.0, 0, 1.0 - (t / 3) * 2.0) - offset
		add_child(mi)
		RenderingServer.instance_set_rt_rest_variants(mi.get_instance(), variants)
		rest_tiles.push_back(mi)


# A map of stains the blades take their colour from (--keep).
func _stain(p_seed: int) -> Image:
	var rng := RandomNumberGenerator.new()
	rng.seed = p_seed
	var image := Image.create_empty(16, 16, false, Image.FORMAT_R8)
	if not keep.is_empty():
		for i in 256:
			image.set_pixel(i % 16, i / 16, Color(rng.randf(), 0, 0))
	return image


# What happens to the resting tiles between the stills.
func _rest_step() -> void:
	if n > 20 and n <= 30: # Walked through: a tenth of a tile's blades a frame are cut, to half or to nothing.
		var mm := rest_tiles[7].multimesh
		for i in range((n - 21) * REST_BLADES / 10, (n - 20) * REST_BLADES / 10):
			var custom := mm.get_instance_custom_data(i)
			custom.r = 0.5 if i % 2 == 0 else 1.0
			mm.set_instance_custom_data(i, custom)
	elif n == 49:
		rest_tiles[8].visible = false
		rest_tiles[6].position += Vector3(0.3, 0.2, -0.4)
		rest_tiles[4].scale.x = -1.0
		mats[0].set_shader_parameter("col", Color(0.7, 0.5, 0.1))
	elif n == 53:
		rest_tiles[8].visible = true
	elif n == 73:
		camera.look_at_from_position(REST_NEAR, Vector3(0, 0, -2))
	elif n == 85:
		camera.look_at_from_position(REST_FAR, Vector3(0, 0, -1))


# The camera past the tiles, a walking pace; then away and back, so both runs last made their blades from the same place.
func _walk_step() -> void:
	if n == WALK_FROM:
		print("PERSISTENT_MM walking")
	elif n == WALK_TO + 1:
		print("PERSISTENT_MM walked")
		camera.position = REST_FAR + Vector3(0, 0, 6)
	elif n == WALK_TO + 24:
		camera.position = REST_FAR
	if n >= WALK_FROM and n <= WALK_TO:
		camera.position.x += WALK_STEP * (1.0 if n < 41 or n > 80 else -1.0)
	mats[0].set_shader_parameter("band", Vector4(camera.position.x, camera.position.z, 13.0, 5.0))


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
	for i in 2: # Comes from so far that it is a speck there, on the tiny lane (tiny_far_cull).
		var mi := MeshInstance3D.new()
		mi.mesh = box
		mi.material_override = mats[1]
		add_child(mi)
		comers.push_back(mi)
	var ball := SphereMesh.new() # Its copies are too many triangles to merge.
	ball.radius = 0.1
	ball.height = 0.2
	for i in group_count:
		var m := MultiMesh.new()
		m.transform_format = MultiMesh.TRANSFORM_3D
		m.mesh = ball if i % 2 == 1 else box
		m.instance_count = group_copies
		for c in group_copies:
			var basis := Basis(Vector3(1, 2, 3).normalized(), c * 0.7).scaled(Vector3.ONE * (0.4 + 0.1 * (c % 5)))
			m.set_instance_transform(c, Transform3D(basis, Vector3((c % 4) * 0.35 - 0.5, (c / 4) * 0.25, 0)))
		var mi := MultiMeshInstance3D.new()
		mi.multimesh = m
		mi.material_override = mats[3 if group_light and i == 1 else 2 if i % 8 == 6 else i % 2]
		add_child(mi)
		groups.push_back(mi)
	if groups.size() > 1: # And a merged MultiMesh with them.
		var mi := groups[0].duplicate()
		add_child(mi)
		comers.push_back(mi)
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
	for i in groups.size():
		var frame := mini(p_frame, 28) if i % 4 == 2 else p_frame # Some stop.
		if i % 8 == 7:
			frame = p_frame / 4 * 4 # Moves every fourth frame.
		var at := Vector3((i % 4) * 1.6 - 2.4 + sin(frame * 0.1 + i) * 0.4, 0.2 + (i / 4) * 0.9, 1.5 - (i / 4))
		var basis := Basis(Vector3.UP, frame * 0.04 * (i % 3))
		if i % 8 == 5 and frame >= 40:
			basis = basis.scaled(Vector3(-1, 1, 1))
		groups[i].transform = Transform3D(basis, at)
		if fall and i % 2 == 1:
			var m := groups[i].multimesh
			for c in m.instance_count:
				var turn := Basis(Vector3(1, 2, 3).normalized(), c * 0.7 + p_frame * 0.1).scaled(Vector3.ONE * (0.4 + 0.1 * (c % 5)))
				var drop := fposmod(0.5 + c * 0.37 - p_frame * 0.05, 1.2)
				m.set_instance_transform(c, Transform3D(turn, Vector3((c % 4) * 0.35 - 0.5, drop, 0.05 * (c % 3))))
	for i in comers.size():
		comers[i].position = Vector3(i * 1.2 - 3.4, 1.6, 2.0 - 2000.0 * maxf(0.0, 1.0 - p_frame / 40.0))
	if p_frame == 25:
		for i in range(0, movers.size(), 10):
			movers[i].material_override = mats[4]
		for i in range(1, groups.size(), 4):
			var place := groups[i].multimesh.get_instance_transform(0)
			groups[i].multimesh.set_instance_transform(0, place.translated(Vector3(0, 0.4, 0)))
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
	var counts := RenderingServer.get_perf_feature_counters()
	cage_jobs_held += counts.get("rt_cage_jobs_kept", 0)
	cage_jobs_sent += counts.get("rt_cage_jobs_sent", 0)
	for k in rested:
		rested[k] = counts.get(k, 0) if k in RUNNING else rested[k] + counts.get(k, 0)
	if scene == "moving":
		_move(n)
	if scene == "cages" and n == 25:
		_add_late_grove(1.6)
	if scene == "cages" and (n == CAGES_PAUSE or n == CAGES_RESUME):
		world.environment.pathtracing_enabled = n == CAGES_RESUME
	if scene == "cages" and n == CAGES_EDIT:
		grove_mesh.clear_surfaces()
		grove_mesh.add_blend_shape("unused")
		var shape := []
		shape.resize(Mesh.ARRAY_MAX)
		for k in [Mesh.ARRAY_VERTEX, Mesh.ARRAY_NORMAL, Mesh.ARRAY_TANGENT]:
			shape[k] = grove_arrays[k]
		grove_mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, grove_arrays, [shape])
	if scene == "cages" and n == CAGES_NEXT:
		_add_late_grove(0.9)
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
	if scene in ["lods", "shaped"]:
		if n in LODS_SHOTS:
			await RenderingServer.frame_post_draw
			shots.push_back(get_viewport().get_texture().get_image())
			shots[-1].convert(Image.FORMAT_RGB8)
		if scene == "lods":
			_lods_step()
		else:
			_shaped_step()
	if not keep.is_empty() and stain and n in STAINS:
		stain.update(_stain(n))
	if scene == "rest":
		if n in REST_SHOTS:
			await RenderingServer.frame_post_draw
			shots.push_back(get_viewport().get_texture().get_image())
			shots[-1].convert(Image.FORMAT_RGB8)
		_rest_step()
	if scene == "walk":
		if n in WALK_SHOTS:
			await RenderingServer.frame_post_draw
			shots.push_back(get_viewport().get_texture().get_image())
			shots[-1].convert(Image.FORMAT_RGB8)
		_walk_step()
	if scene == "stream":
		if n == STREAM_SHOTS[0]:
			await RenderingServer.frame_post_draw
			shots.push_back(get_viewport().get_texture().get_image())
			shots[-1].convert(Image.FORMAT_RGB8)
		for i in 2:
			plots.pop_at(plot_rng.randi() % plots.size()).queue_free()
			_add_plot()
	if scene == "near":
		if n in NEAR_SHOTS:
			await RenderingServer.frame_post_draw
			shots.push_back(get_viewport().get_texture().get_image())
			shots[-1].convert(Image.FORMAT_RGB8)
		if n >= NEAR_SHOTS[0] and n < NEAR_SHOTS[0] + 20:
			camera.position.x += 0.25
		elif n == NEAR_SHOTS[1]:
			mats[0].set_shader_parameter("col", EDITED)
	if scene == "cut":
		mats[0].set_shader_parameter("band", Vector4(camera.position.x, camera.position.z, 13.0, 5.0))
		if n in CUT_SHOTS:
			await RenderingServer.frame_post_draw
			shots.push_back(get_viewport().get_texture().get_image())
			shots[-1].convert(Image.FORMAT_RGB8)
		if n == CUT_AT:
			camera.look_at_from_position(REST_OPPOSITE, Vector3(0, 0, -5))
			mats[0].set_shader_parameter("band", Vector4(camera.position.x, camera.position.z, 13.0, 5.0))
	if scene == "views":
		if n == VIEWS_SHOT - 60:
			print("PERSISTENT_MM watching")
		elif n == VIEWS_SHOT:
			print("PERSISTENT_MM watched")
			await RenderingServer.frame_post_draw
			for v: Viewport in [get_viewport(), second]:
				shots.push_back(v.get_texture().get_image())
				shots[-1].convert(Image.FORMAT_RGB8)
	if scene == "parts":
		if switch_plants:
			ProjectSettings.set_setting("rendering/pathtracing/merge_plant_parts", (n / 3) % 2 == 0)
		if dolly:
			camera.position.z = lerpf(PARTS_FAR, PARTS_NEAR, pingpong(maxf(n - 20.0, 0.0), 16.0) / 16.0)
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
	if n == ({"cages": CAGES_STILL, "rest": REST_SHOTS[-1] + 1, "walk": WALK_SHOTS[-1] + 1, "cut": CUT_SHOTS[-1] + 1, "views": VIEWS_SHOT + 1, "near": NEAR_SHOTS[-1] + 1, "stream": STREAM_SHOTS[-1]}.get(scene, 65)):
		if velocity:
			velocity.armed = true
		await RenderingServer.frame_post_draw
		var image := get_viewport().get_texture().get_image()
		image.convert(Image.FORMAT_RGB8)
		if velocity:
			shots = [image, velocity.image()]
		elif scene == "stream":
			shots.push_back(image)
		if not shots.is_empty():
			image = Image.create_empty(shots[0].get_width() * shots.size(), shots.map(func(i: Image) -> int: return i.get_height()).max(), false, Image.FORMAT_RGB8)
			for i in shots.size():
				image.blit_rect(shots[i], Rect2i(Vector2i(), shots[i].get_size()), Vector2i(i * shots[i].get_width(), 0))
		if not out.is_empty():
			image.save_png(out)
		if not compare.is_empty():
			var other := Image.load_from_file(compare)
			print("PERSISTENT_MM %s largest_step=%d" % [scene, _largest_step(image, other)])
			print("PERSISTENT_MM %s differing_pixels=%d" % [scene, _differing(image, other)])
		print("PERSISTENT_MM %s cage_jobs_held=%d sent=%d" % [scene, cage_jobs_held, cage_jobs_sent])
		print("PERSISTENT_MM %s %s" % [scene, " ".join(rested.keys().map(func(k: String) -> String: return "%s=%d" % [k, rested[k]]))])
		print("PERSISTENT_MM done")
		get_tree().quit()


# The largest difference of any channel, of 255.
func _largest_step(a: Image, b: Image) -> int:
	if b == null or a.get_size() != b.get_size():
		return 255
	b.convert(Image.FORMAT_RGB8)
	var da := a.get_data()
	var db := b.get_data()
	var step := 0
	for i in da.size():
		step = maxi(step, absi(da[i] - db[i]))
	return step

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
