extends Node3D
# rendering/forward_clustered/normals_after_depth: the normals and roughness that ambient occlusion, reflections and
# global illumination read, drawn over the finished depth or with it. Both must give the same normals and the same picture.
#   godot --path docs/bench/normals_after_depth --rendering-driver vulkan --resolution 480x270 --
#       [--taa | --fsr | --msaa | --sdfgi | --voxelgi] [--layers=N] [--out=DIR]
#       [--control: the setting stays on, what a history alone differs by]
#       [--ssao: rendering/forward_clustered/ssao_normals_from_depth instead. The occlusion with normals from the depth must stay
#       close to the one with drawn normals, against a picture without any, with no material run before the colour pass]
# With TAA or FSR only the normals are judged: a history differs from round to round by itself. The other numbers must be
# those of a launch with --control, which keeps the setting on.
# In view: cut-out leaves in many layers (alpha scissor) that a vertex shader bends, one MultiMesh the GPU culls and one
# near mesh; an alpha-hashed fan; a quad with an opaque depth prepass; a crossfading sphere; a normal-mapped floor.
# Prints NORMALS_AFTER_DEPTH same=, the largest difference of each view and both ways' GPU time. Exit code 1 when a view
# differs, or when the engine's counter says the normals were not drawn the way asked for.
const SETTING := "rendering/forward_clustered/normals_after_depth"
const SSAO_SETTING := "rendering/forward_clustered/ssao_normals_from_depth"
const WAIT := 32 # frames for each picture: two rounds of TAA's 16 offsets, one of FSR's at half size
const VIEWS := { "normals": Viewport.DEBUG_DRAW_NORMAL_BUFFER, "motion": Viewport.DEBUG_DRAW_MOTION_VECTORS, "picture": Viewport.DEBUG_DRAW_DISABLED }

var args := {}
var keep := []
var mover: MeshInstance3D # Goes back and forth, the same in every round.


func _shader(p_code: String) -> ShaderMaterial:
	var m := ShaderMaterial.new()
	m.shader = Shader.new()
	m.shader.code = "shader_type spatial;\n" + p_code
	keep.push_back(m)
	return m


func _show(p_mesh: Mesh, p_material: Material, p_at: Vector3) -> MeshInstance3D:
	var mi := MeshInstance3D.new()
	mi.mesh = p_mesh
	mi.material_override = p_material
	mi.position = p_at
	add_child(mi)
	return mi


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		var kv := a.trim_prefix("--").split("=")
		args[kv[0]] = kv[1] if kv.size() > 1 else "1"
	var leaf := _shader("""render_mode cull_disabled;
uniform float bend = 0.2;
void vertex() { VERTEX.x += bend * VERTEX.y * VERTEX.y * sin(float(INSTANCE_ID) + 1.0); }
void fragment() {
	vec2 p = fract(UV * vec2(6.0, 1.0)) - vec2(0.5, 0.0);
	ALPHA = step(abs(p.x), 0.4 * (1.0 - p.y));
	ALPHA_SCISSOR_THRESHOLD = 0.5;
	ALBEDO = vec3(0.1, 0.3, 0.05);
	ROUGHNESS = 0.3 + 0.5 * UV.y;
	NORMAL = normalize(NORMAL + 0.4 * vec3(p.x, 0.0, 0.0));
}""")
	var card := QuadMesh.new()
	card.size = Vector2(1.5, 1.0)
	card.center_offset = Vector3(0, 0.5, 0)
	card.subdivide_depth = 4
	var layers := int(args.get("layers", "12"))
	var mm := MultiMesh.new()
	mm.transform_format = MultiMesh.TRANSFORM_3D
	mm.mesh = card
	mm.instance_count = layers * 6 # Enough of them that the GPU culls them.
	for i in mm.instance_count:
		# Far to near: every layer passes the depth test when the normals are drawn with the depth.
		mm.set_instance_transform(i, Transform3D(Basis(Vector3.UP, 0.3 * sin(i * 1.7)), Vector3((i % 6) * 1.2 - 3.0, 0, -4.0 + 4.0 * floorf(i / 6.0) / layers)))
	var grass := MultiMeshInstance3D.new()
	grass.multimesh = mm
	grass.material_override = leaf
	add_child(grass)
	mover = _show(card, leaf, Vector3(0.4, 0, 0.6))
	var hashed := StandardMaterial3D.new()
	hashed.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA_HASH
	hashed.albedo_color = Color(0.8, 0.3, 0.2, 0.6)
	_show(card, hashed, Vector3(-1.4, 0, 0.9))
	var glass := StandardMaterial3D.new()
	glass.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA_DEPTH_PRE_PASS
	glass.albedo_color = Color(0.2, 0.3, 0.8, 1.0)
	_show(card, glass, Vector3(1.6, 0, 0.9))
	var ball := SphereMesh.new()
	var fading := _show(ball, StandardMaterial3D.new(), Vector3(2.4, 0.6, 0))
	fading.visibility_range_end = 5.5
	fading.visibility_range_end_margin = 2.0
	fading.visibility_range_fade_mode = GeometryInstance3D.VISIBILITY_RANGE_FADE_SELF
	var bumps := NoiseTexture2D.new()
	bumps.noise = FastNoiseLite.new()
	bumps.as_normal_map = true
	bumps.width = 128
	bumps.height = 128
	await bumps.changed
	var floor_material := StandardMaterial3D.new()
	floor_material.albedo_color = Color(0.35, 0.3, 0.25) # Not white: the occlusion has to show.
	floor_material.normal_enabled = true
	floor_material.normal_texture = bumps
	floor_material.uv1_scale = Vector3(4, 4, 4)
	var plane := PlaneMesh.new()
	plane.size = Vector2(14, 14)
	_show(plane, floor_material, Vector3.ZERO)

	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-50, 30, 0)
	add_child(sun)
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color(0.5, 0.6, 0.7)
	env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.ambient_light_color = Color.WHITE
	env.ssao_enabled = true
	env.ssao_intensity = 4.0
	env.sdfgi_enabled = args.has("sdfgi")
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)
	if args.has("voxelgi"):
		var gi := VoxelGI.new()
		gi.size = Vector3(14, 6, 14)
		gi.subdiv = VoxelGI.SUBDIV_64
		add_child(gi)
		gi.bake()
	var cam := Camera3D.new()
	cam.position = Vector3(0, 1.2, 4)
	cam.rotation_degrees = Vector3(-12, 0, 0)
	add_child(cam)
	get_viewport().use_taa = args.has("taa")
	if args.has("fsr"): # Its upscaler asks the depth pass for the motion vectors of what moves.
		get_viewport().scaling_3d_mode = Viewport.SCALING_3D_MODE_FSR2
		get_viewport().scaling_3d_scale = 0.5
	get_viewport().msaa_3d = Viewport.MSAA_4X if args.has("msaa") else Viewport.MSAA_DISABLED
	RenderingServer.viewport_set_measure_render_time(get_viewport().get_viewport_rid(), true)
	if args.has("ssao"):
		_run_ssao(env)
		return
	ProjectSettings.set_setting(SSAO_SETTING, false) # Else nothing here asks for normals.
	_run()


# The mean difference of two pictures, in values of 255.
func _apart(p_a: Image, p_b: Image) -> float:
	var a := p_a.get_data()
	var b := p_b.get_data()
	var sum := 0
	for i in a.size():
		sum += absi(a[i] - b[i])
	return float(sum) / a.size()


func _run_ssao(p_env: Environment) -> void:
	var images := {}
	var wrong := 0
	# Pipelines and the culling's first frames.
	for i in WAIT:
		await RenderingServer.frame_post_draw
	for way: String in ["drawn", "depth", "none", "depth_again"]:
		p_env.ssao_enabled = way != "none"
		ProjectSettings.set_setting(SSAO_SETTING, way.begins_with("depth"))
		var gpu := []
		for i in WAIT:
			await RenderingServer.frame_post_draw
			if i > 4:
				gpu.push_back(RenderingServer.viewport_get_measured_render_time_gpu(get_viewport().get_viewport_rid()))
		gpu.sort()
		images[way] = get_viewport().get_texture().get_image()
		images[way].convert(Image.FORMAT_RGB8)
		if args.has("out"):
			images[way].save_png(String(args["out"]).path_join("ssao_%s.png" % way))
		var seen := RenderingServer.get_perf_feature_counters()
		var from_depth := int(seen.get("ssao_normals_from_depth", -1))
		print("SSAO_NORMALS way=%s gpu_ms=%.2f from_depth=%d prepass_writes=%d visible_record_filter=%d records_left_out=%d" % [way, gpu[gpu.size() / 2], from_depth, seen.get("prepass_writes", -1), seen.get("visible_record_filter", -1), seen.get("cull_records_unmarked", -1)])
		wrong += 0 if from_depth == int(way.begins_with("depth")) else 1
		if way.begins_with("depth"): # Bit 1 of prepass_writes: normals. Bit 0, the triangle IDs, only where the drawn way has them.
			wrong += 0 if int(seen.get("prepass_writes", -1)) & 2 == 0 else 1
	var whole := _apart(images.drawn, images.none)
	var apart := _apart(images.drawn, images.depth)
	var again := _apart(images.depth, images.depth_again)
	print("SSAO_NORMALS occlusion=%.3f depth_against_drawn=%.3f depth_against_itself=%.3f" % [whole, apart, again])
	wrong += 0 if whole > 1.0 and apart < 0.35 * whole and again < 0.01 else 1
	print("SSAO_NORMALS done same=%s" % (wrong == 0))
	get_tree().quit(1 if wrong > 0 else 0)


func _run() -> void:
	# Pipelines and the culling's first frames.
	for i in WAIT:
		await RenderingServer.frame_post_draw
	var wrong := 0
	var images := {}
	var times := { true: 0.0, false: 0.0 }
	var temporal := args.has("taa") or args.has("fsr")
	for view: String in VIEWS:
		if view == "motion" and not temporal:
			continue
		get_viewport().debug_draw = VIEWS[view]
		ProjectSettings.set_setting(SETTING, true)
		for i in WAIT * 2 if temporal else 0: # The last view leaves the history.
			mover.position.x = 0.4 + 0.3 * sin(TAU * i / WAIT)
			await RenderingServer.frame_post_draw
		for after: bool in ([true, true, true] if args.has("control") else [true, false, true]):
			ProjectSettings.set_setting(SETTING, after)
			var gpu := []
			for i in WAIT:
				mover.position.x = 0.4 + 0.3 * sin(TAU * i / WAIT)
				await RenderingServer.frame_post_draw
				if i > 4:
					gpu.push_back(RenderingServer.viewport_get_measured_render_time_gpu(get_viewport().get_viewport_rid()))
			gpu.sort()
			times[after] = gpu[gpu.size() / 2]
			var img := get_viewport().get_texture().get_image()
			img.convert(Image.FORMAT_RGB8)
			if args.has("out"):
				img.save_png(String(args["out"]).path_join("%s_%s.png" % [view, "after" if after else "with"]))
			var used := int(RenderingServer.get_perf_feature_counters().get("normals_after_depth", -1))
			if used != int(after):
				print("NORMALS_AFTER_DEPTH asked for after=%s, drawn=%d" % [after, used])
				wrong += 1
			if not images.has(view):
				images[view] = img
				print("NORMALS_AFTER_DEPTH view=%s after=%s gpu_ms=%.2f drawn=%d" % [view, after, times[after], used])
				continue
			var a: PackedByteArray = images[view].get_data()
			var b := img.get_data()
			var most := 0
			var pixels := 0
			for i in a.size():
				var d := absi(a[i] - b[i])
				most = maxi(most, d)
				pixels += 1 if d > 1 else 0
			print("NORMALS_AFTER_DEPTH view=%s after=%s gpu_ms=%.2f drawn=%d largest_difference=%d values_over_1=%d" % [view, after, times[after], used, most, pixels])
			# A history does not repeat to the bit: see the header.
			if not temporal or view == "normals":
				wrong += 1 if most > 1 else 0
	var seen := RenderingServer.get_perf_feature_counters()
	for counter: String in ["prepass_writes", "prepass_two_phase", "visible_record_filter", "cull_records_prepass", "cull_records_unmarked", "prepass_draws", "prepass_draws_material"]:
		print("NORMALS_AFTER_DEPTH %s=%d" % [counter, seen.get(counter, -1)])
	print("NORMALS_AFTER_DEPTH done same=%s" % (wrong == 0))
	get_tree().quit(1 if wrong > 0 else 0)
