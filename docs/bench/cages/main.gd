extends Node3D
# Tetrahedral cages against full capture and far-rest: swaying columns, three in view and a grove behind the camera
# (a MultiMesh and loose instances), with the sun behind them so their shadows reach the view.
#
# godot --gpu-profile --fixed-fps 30 --path docs/bench/cages -- [options]
#   --mode=M      full: every surface captured each frame; rest: off-view ones frozen (far-rest); cage: off-view
#                 ones move through their tetrahedral cages (default cage); rigid: render_mode rt_vertex_far_rigid, so
#                 the rested ones are rigid instances of the rest mesh and never caged
#   --face-grove  the camera looks at the grove, so the budget rests columns in view
#   --budget=MB   rendering/pathtracing/vertex_capture_memory_budget_mb (default 0, automatic): a small one rests the
#                 columns in view past the budget's distance too
#   --triangles=N rendering/pathtracing/vertex_capture_triangle_budget (default: the engine's; 0 no limit): with --mode=rest
#                 --near=1.5 --face-grove the nearest columns of the grove stay captured and the others take their cages.
#                 --mode=full is the reference
#   --tint        each column of the grove has a colour of its own, to see that a hit reads its own copy's record
#   --walk=M      the camera walks M metres into the grove by the last frame, so the captured columns change on the way
#   --mm=N        MultiMesh columns behind the camera (default 300)
#   --loose=N     MeshInstance3D columns behind the camera (default 60)
#   --spp=N       path tracing samples (default 1)
#   --plant=P     the grove is made of a PlantGenerator preset (its number, e.g. 7) in a 7 m/s wind instead of columns
#   --wind=W      that wind, m/s (default 7)
#   --near=M --far=M  the grove's depth from the camera's column row (default 8 and 20)
#   --fov=DEG     the camera's field of view (default 75)
#   --out=FILE    save the last frame
#   --async-builds  cages built on worker threads, landing over a few frames (rendering/pathtracing/tet_cage_async_build,
#                 the engine default); without it each cage lands in the frame that starts it, so launches repeat
#   --frames=N    the last frame (default 90)
#   --away=F      the grove is hidden from frame F until 10 frames before the last, and new meshes come meanwhile: their
#                 BLASes are compacted, so the addresses of the cages no instance traces are written again too
#   --clusters=0|1  captured surfaces traced from cluster BLASes rebuilt every frame (default 1, where the GPU has
#                 them) or from refitted BLASes under the update budget (0)
# Prints CAGE_BENCH: mean frame time over frames 60 to 90 and memory at frame 90.

var frames := 0
var t0 := 0
var mode := "cage"
var n_mm := 300
var n_loose := 60
var spp := 1
var out := ""
var async_builds := false
var budget_mb := 0
var face_grove := false
var plant := -1
var wind := 7.0
var near := 8.0
var far := 20.0
var fov := 75.0
var triangles := -1
var tint := false
var walk := 0.0
var last := 90
var away := 0
var grove_nodes: Array[Node3D] = []
var cam: Camera3D


func _init() -> void:
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--mode="): mode = a.substr(7)
		elif a.begins_with("--mm="): n_mm = int(a.substr(5))
		elif a.begins_with("--loose="): n_loose = int(a.substr(8))
		elif a.begins_with("--spp="): spp = int(a.substr(6))
		elif a.begins_with("--out="): out = a.substr(6)
		elif a.begins_with("--frames="): last = int(a.substr(9))
		elif a.begins_with("--away="): away = int(a.substr(7))
		elif a == "--async-builds": async_builds = true
		elif a.begins_with("--clusters="): ProjectSettings.set_setting("rendering/pathtracing/cluster_acceleration_structures", a.substr(11) != "0")
		elif a.begins_with("--budget="): budget_mb = int(a.substr(9))
		elif a == "--face-grove": face_grove = true
		elif a.begins_with("--triangles="): triangles = int(a.substr(12))
		elif a == "--tint": tint = true
		elif a.begins_with("--walk="): walk = float(a.substr(7))
		elif a.begins_with("--plant="): plant = int(a.substr(8))
		elif a.begins_with("--wind="): wind = float(a.substr(7))
		elif a.begins_with("--near="): near = float(a.substr(7))
		elif a.begins_with("--far="): far = float(a.substr(6))
		elif a.begins_with("--fov="): fov = float(a.substr(6))
	ProjectSettings.set_setting("rendering/pathtracing/vertex_capture_mode", 0)
	ProjectSettings.set_setting("rendering/pathtracing/tet_cages", mode == "cage")
	ProjectSettings.set_setting("rendering/pathtracing/tet_cage_async_build", async_builds)
	ProjectSettings.set_setting("rendering/pathtracing/vertex_capture_rest_distance", 0.0 if mode == "full" else 1.0)
	ProjectSettings.set_setting("rendering/pathtracing/vertex_capture_memory_budget_mb", budget_mb)
	if triangles >= 0:
		ProjectSettings.set_setting("rendering/pathtracing/vertex_capture_triangle_budget", triangles)


func _ready() -> void:
	_bench_time(0.0) # TIME starts with the bench, not with the engine's boot frames.
	var sh := Shader.new()
	sh.code = """shader_type spatial;
render_mode %s;
void vertex() {
	float h = VERTEX.y + 1.0;
	VERTEX.x += 0.2 * h * h * sin(TIME * 2.0 + NODE_POSITION_WORLD.x);
}
void fragment() { ALBEDO = vec3(0.2, 0.6, 0.25) * COLOR.rgb; ROUGHNESS = 0.6; }
""" % ("rt_vertex_far_rigid" if mode == "rigid" else "rt_vertex_far_rest")
	var mat := ShaderMaterial.new()
	mat.shader = sh
	var cyl := CylinderMesh.new()
	cyl.top_radius = 0.06
	cyl.bottom_radius = 0.1
	cyl.height = 2.0
	cyl.rings = 64
	cyl.radial_segments = 32
	cyl.material = mat
	var grove: Mesh = cyl
	var stand := 1.0 # A column's origin is its middle, a plant's its foot.
	if plant >= 0:
		var gen := PlantGenerator.new()
		gen.preset = plant
		gen.apply_preset_colors()
		grove = gen.generate_variants(1)[0]
		stand = 0.0
		RenderingServer.global_shader_parameter_set("grass_wind", Vector4(wind, 0, 0, 0))
	for i in 3 if plant < 0 else 0:
		var mi := MeshInstance3D.new()
		mi.mesh = cyl
		mi.position = Vector3(-0.6 + 0.6 * i, 1.0, 0)
		add_child(mi)
	var rng := RandomNumberGenerator.new()
	rng.seed = 7
	var mm := MultiMesh.new()
	mm.transform_format = MultiMesh.TRANSFORM_3D
	mm.use_colors = tint
	mm.mesh = grove
	mm.instance_count = n_mm
	for i in n_mm:
		mm.set_instance_transform(i, Transform3D(Basis(Vector3.UP, rng.randf() * TAU), Vector3(rng.randf_range(-8, 8), stand, rng.randf_range(near, far))))
		if tint:
			mm.set_instance_color(i, Color.from_hsv(fmod(i * 0.618, 1.0), 0.8, 1.0))
	var mmi := MultiMeshInstance3D.new()
	mmi.multimesh = mm
	add_child(mmi)
	grove_nodes.push_back(mmi)
	for i in n_loose:
		var mi := MeshInstance3D.new()
		mi.mesh = grove
		mi.position = Vector3(rng.randf_range(-8, 8), stand, rng.randf_range(near, far))
		add_child(mi)
		grove_nodes.push_back(mi)
	var ground := MeshInstance3D.new()
	var pm := PlaneMesh.new()
	pm.size = Vector2(60, 60)
	ground.mesh = pm
	add_child(ground)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-25, 180, 0)
	sun.shadow_enabled = true
	add_child(sun)
	cam = Camera3D.new()
	cam.fov = fov
	cam.look_at_from_position(Vector3(0, 1.2, 4.0), Vector3(0, 1.0, 14.0) if face_grove else Vector3(0, 1.0, 0))
	add_child(cam)
	cam.current = true
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color(0.5, 0.6, 0.75)
	env.ambient_light_source = Environment.AMBIENT_SOURCE_BG
	env.pathtracing_enabled = true
	env.pathtracing_samples_per_pixel = spp
	env.pathtracing_max_bounces = 1
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)


func _process(_delta: float) -> void:
	frames += 1
	cam.position.z = 4.0 + walk * minf(frames / 88.0, 1.0)
	if away > 0 and (frames == away or frames == last - 10):
		for node in grove_nodes:
			node.visible = frames != away
	if away > 0 and frames > away and frames % 5 == 0:
		var mi := MeshInstance3D.new()
		var sphere := SphereMesh.new()
		sphere.radius = 0.1 + 0.001 * frames
		mi.mesh = sphere
		mi.position = Vector3(-2.0 + 0.02 * frames, 0.5, -1.0)
		add_child(mi)
	if frames == last - 30:
		t0 = Time.get_ticks_usec()
	if frames == last:
		var rd := RenderingServer.get_rendering_device()
		print("CAGE_BENCH mode=%s mm=%d loose=%d frame_ms=%.2f video_mb=%.1f buffer_mb=%.1f" % [mode, n_mm, n_loose,
				(Time.get_ticks_usec() - t0) / 30000.0, RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_VIDEO_MEM_USED) / 1e6,
				RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_BUFFER_MEM_USED) / 1e6])
		if not out.is_empty():
			get_viewport().get_texture().get_image().save_png(out)
		get_tree().quit()


# Shader TIME from the bench's own clock (RenderingServer.set_shader_time(), fork): TIME-driven animation (wind, water,
# sky) then matches from launch to launch however many frames loading took. Older engines without it keep engine time.
static func _bench_time(p_seconds: float) -> void:
	if RenderingServer.has_method(&"set_shader_time"):
		RenderingServer.call(&"set_shader_time", p_seconds)
