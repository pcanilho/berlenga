extends Node3D
# Persistent path tracing slots of MultiMeshes: the still must be the same with the slots on and off.
#   godot --path docs/bench/persistent_mm --rendering-driver vulkan --fixed-fps 30 --resolution 160x90 -- [options]
#   --scene=S       mixed (default): a MultiMesh that merges, one that expands and two with captured vertices; their
#                   materials are edited, one is hidden and shown again, the camera moves and a mesh joins at the end.
#                   cages: the only copies are tet-caged (a grove behind the camera, its shadows in view), so the slots
#                   hold cage jobs alone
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

var scene := "mixed"
var out := ""
var compare := ""
var mats: Array[Material] = []
var last: Node3D # The MultiMesh that is hidden and shown again.
var camera := Camera3D.new()
var world := WorldEnvironment.new()
var clear := 0
var n := -1 # The scene's frame; -1 until path tracing is ready.


func _init() -> void:
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--scene="): scene = a.substr(8)
		elif a.begins_with("--slots="): ProjectSettings.set_setting("rendering/pathtracing/persistent_instances", a.substr(8) != "off")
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
	sun.rotation_degrees = Vector3(-40, 30, 0)
	camera.position = Vector3(0, 1, 5)
	var box := BoxMesh.new()
	box.size = Vector3.ONE * 0.4
	var sphere := SphereMesh.new()
	sphere.radius = 0.2
	sphere.height = 0.4
	for i in 2:
		var m := StandardMaterial3D.new()
		m.albedo_color = Color(0.8, 0.1, 0.1)
		_add([box, sphere][i], _grid(12, [-2.4, 0.5][i], 0.3), m)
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
	if n == 65:
		await RenderingServer.frame_post_draw
		var image := get_viewport().get_texture().get_image()
		image.convert(Image.FORMAT_RGB8)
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
