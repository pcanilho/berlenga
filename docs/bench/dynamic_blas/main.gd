# Swaying stems (vertex-shader wind, captured and refitted by the path tracer) for dynamic BLAS compaction checks.
# godot --fixed-fps 30 --path docs/bench/dynamic_blas --rendering-driver vulkan -- [--out=path.png] [--frames=N]
# Env RD_BLAS_DYNAMIC_COMPACTION=0 is the before frame; RD_BLAS_COMPACTION_MOVE_ALL=1 forces the copies on drivers
# that report no saving (lavapipe). Prints the acceleration structure memory ("DYN acceleration structures").
# The radiance cache is off (not bit-repeatable), so the frames must match byte for byte.
# --collapsed: the stems are built with every point at their origin, then grow to full size once the path tracer is
# ready (hair whose first build ran before its solver wrote positions). Their AABB never changes, so only the bounds
# measured on the captured points can ask for the rebuild: BERLENGA_PT_REFIT_LOG=1 prints "PT_REFIT frame N: 80 BLASes
# rebuilt" once.
extends Node3D
var out := ""
var frames := 60
var collapsed := false
var mat: ShaderMaterial
func _ready() -> void:
	_bench_time(0.0) # TIME starts with the bench, not with the engine's boot frames.
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--out="): out = a.substr(6)
		elif a.begins_with("--frames="): frames = int(a.substr(9))
		elif a == "--collapsed": collapsed = true
	var sh := Shader.new()
	sh.code = "shader_type spatial;\nuniform float grow = 1.0;\nvoid vertex() { float h = max(VERTEX.y + 1.0, 0.0); VERTEX.x += sin(TIME * 2.0 + NODE_POSITION_WORLD.x) * 0.08 * h * h; VERTEX *= grow; }\nvoid fragment() { ALBEDO = vec3(0.3, 0.6, 0.2); ROUGHNESS = 0.6; }\n"
	mat = ShaderMaterial.new(); mat.shader = sh
	mat.set_shader_parameter("grow", 0.0 if collapsed else 1.0)
	seed(7)
	for i in 80:
		var m := CylinderMesh.new(); m.top_radius = 0.02; m.bottom_radius = 0.06; m.height = 2.0 + randf(); m.rings = 24; m.radial_segments = 8
		var mi := MeshInstance3D.new(); mi.mesh = m; mi.material_override = mat
		mi.position = Vector3(randf_range(-4, 4), 1.0, randf_range(-6, 0))
		add_child(mi)
	var floor_mi := MeshInstance3D.new(); var pm := PlaneMesh.new(); pm.size = Vector2(20, 20); floor_mi.mesh = pm; add_child(floor_mi)
	var sun := DirectionalLight3D.new(); sun.rotation_degrees = Vector3(-40, 35, 0); sun.shadow_enabled = true; add_child(sun)
	var env := Environment.new(); env.background_mode = Environment.BG_SKY; env.sky = Sky.new(); env.sky.sky_material = ProceduralSkyMaterial.new()
	env.pathtracing_enabled = true; env.pathtracing_samples_per_pixel = 1; env.pathtracing_max_bounces = 2
	var we := WorldEnvironment.new(); we.environment = env; add_child(we)
	var cam := Camera3D.new(); add_child(cam); cam.look_at_from_position(Vector3(0, 2.0, 5.0), Vector3(0, 1.0, -2.0))
	_run.call_deferred()
func _as_mb() -> float:
	return RenderingServer.get_rendering_device().get_memory_usage(RenderingDevice.MEMORY_ACCELERATION_STRUCTURES) / 1.0e6
func _run() -> void:
	for i in 600:
		await RenderingServer.frame_post_draw
		if get_viewport().get_render_info(Viewport.RENDER_INFO_TYPE_VISIBLE, Viewport.RENDER_INFO_RT_PENDING_SURFACES) == 0:
			break
	if collapsed:
		for i in 2:
			await RenderingServer.frame_post_draw
		mat.set_shader_parameter("grow", 1.0)
	for i in frames:
		await RenderingServer.frame_post_draw
	print("DYN acceleration structures %.2f MB" % _as_mb())
	if out != "":
		get_viewport().get_texture().get_image().save_png(out)
	get_tree().quit()


# Shader TIME from the bench's own clock (RenderingServer.set_shader_time(), fork): TIME-driven animation (wind, water,
# sky) then matches from launch to launch however many frames loading took. Older engines without it keep engine time.
static func _bench_time(p_seconds: float) -> void:
	if RenderingServer.has_method(&"set_shader_time"):
		RenderingServer.call(&"set_shader_time", p_seconds)
