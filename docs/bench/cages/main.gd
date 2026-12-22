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
#   --mm=N        MultiMesh columns behind the camera (default 300)
#   --loose=N     MeshInstance3D columns behind the camera (default 60)
#   --spp=N       path tracing samples (default 1)
#   --out=FILE    save the last frame
#   --async-builds  cages built on worker threads, landing over a few frames (rendering/pathtracing/tet_cage_async_build,
#                 the engine default); without it each cage lands in the frame that starts it, so launches repeat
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


func _init() -> void:
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--mode="): mode = a.substr(7)
		elif a.begins_with("--mm="): n_mm = int(a.substr(5))
		elif a.begins_with("--loose="): n_loose = int(a.substr(8))
		elif a.begins_with("--spp="): spp = int(a.substr(6))
		elif a.begins_with("--out="): out = a.substr(6)
		elif a == "--async-builds": async_builds = true
		elif a.begins_with("--clusters="): ProjectSettings.set_setting("rendering/pathtracing/cluster_acceleration_structures", a.substr(11) != "0")
		elif a.begins_with("--budget="): budget_mb = int(a.substr(9))
		elif a == "--face-grove": face_grove = true
	ProjectSettings.set_setting("rendering/pathtracing/vertex_capture_mode", 0)
	ProjectSettings.set_setting("rendering/pathtracing/tet_cages", mode == "cage")
	ProjectSettings.set_setting("rendering/pathtracing/tet_cage_async_build", async_builds)
	ProjectSettings.set_setting("rendering/pathtracing/vertex_capture_rest_distance", 0.0 if mode == "full" else 1.0)
	ProjectSettings.set_setting("rendering/pathtracing/vertex_capture_memory_budget_mb", budget_mb)


func _ready() -> void:
	_bench_time(0.0) # TIME starts with the bench, not with the engine's boot frames.
	var sh := Shader.new()
	sh.code = """shader_type spatial;
render_mode %s;
void vertex() {
	float h = VERTEX.y + 1.0;
	VERTEX.x += 0.2 * h * h * sin(TIME * 2.0 + NODE_POSITION_WORLD.x);
}
void fragment() { ALBEDO = vec3(0.2, 0.6, 0.25); ROUGHNESS = 0.6; }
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
	for i in 3:
		var mi := MeshInstance3D.new()
		mi.mesh = cyl
		mi.position = Vector3(-0.6 + 0.6 * i, 1.0, 0)
		add_child(mi)
	var rng := RandomNumberGenerator.new()
	rng.seed = 7
	var mm := MultiMesh.new()
	mm.transform_format = MultiMesh.TRANSFORM_3D
	mm.mesh = cyl
	mm.instance_count = n_mm
	for i in n_mm:
		mm.set_instance_transform(i, Transform3D(Basis(Vector3.UP, rng.randf() * TAU), Vector3(rng.randf_range(-8, 8), 1.0, rng.randf_range(8, 20))))
	var mmi := MultiMeshInstance3D.new()
	mmi.multimesh = mm
	add_child(mmi)
	for i in n_loose:
		var mi := MeshInstance3D.new()
		mi.mesh = cyl
		mi.position = Vector3(rng.randf_range(-8, 8), 1.0, rng.randf_range(8, 20))
		add_child(mi)
	var ground := MeshInstance3D.new()
	var pm := PlaneMesh.new()
	pm.size = Vector2(60, 60)
	ground.mesh = pm
	add_child(ground)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-25, 180, 0)
	sun.shadow_enabled = true
	add_child(sun)
	var cam := Camera3D.new()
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
	if frames == 60:
		t0 = Time.get_ticks_usec()
	if frames == 90:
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
