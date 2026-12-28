# Pipeline precompilation bench (docs/ideas/pipeline-precompilation.md): a path traced view of meshes with several
# distinct shader materials (each its own path tracing hit group) and BaseMaterial3D features, timed from the first
# frame until every surface is traced, frame by frame.
#
# godot --path docs/bench/pipeline_precompile --rendering-driver vulkan [--verbose] -- [options]
#   --wipe            delete this project's shader and pipeline caches (user://shader_cache, user://vulkan) and quit,
#                     so the next launch is cold (clear the driver's own shader cache too for a true cold start)
#   --precompile=0|1  rendering/pathtracing/precompile/recorded_variants (default: the project setting, on)
#   --parallel=0|1    rendering/pathtracing/precompile/parallel_hit_groups (default on)
#   --cpu=0|1         rendering/pathtracing/precompile/on_cpu_device (lavapipe; default off)
#   --general-library=0|1  rendering/pathtracing/precompile/general_shader_library (default on)
#   --predict=0|1     rendering/pathtracing/precompile/predict_scene_features (default on)
#   --materials=N     distinct shader materials (default 12)
#   --stagger=N       add the shader-material spheres one every N traced frames, as a scene streaming in does
#                     (default 0: all at start); the readiness wait starts once the last one is in
#   --snow            also bring in a snowy BaseMaterial3D box as the last arrival (a feature the scene elides
#                     until then: the variant prediction keeps it compiled in on the next launch)
#   --spp=N           samples per pixel (default 1)
#   --frames=N        frames drawn after every surface is traced, before the saved one (default 30)
#   --max-frames=N    give up waiting after this many frames (default 3000)
#   --load-frames=N   draw N frames raster first, as a loading screen would, then turn path tracing on (default 0):
#                     recorded variants precompile during them
#   --fog-off=N       distance fog and volumetric fog on until everything is traced, then off; after N more frames
#                     saves <out>_after.png and prints PRECOMPILE_FOG_OFF with the frames not ready since the switch. The
#                     picture has to be path traced (the variant without fog may still be building, the one with fog
#                     stands in) and match a run with --no-fog but for the noise
#   --fog-off-snow    with --fog-off: a snowy box comes in with the switch, a feature the traced pipeline leaves out. Only
#                     the standby pipeline that leaves nothing out holds it, and that one was built with fog. The bench
#                     waits for the standby first (none is built on a CPU device)
#   --no-fog          with --fog-off: no fog from the start, the reference for its picture
#   --list-check      a first launch with the project's pipeline list: no shader material is in the scene until the start-up
#                     builds are done, then all come at once. With a list recorded before (--record-pathtracing-pipelines),
#                     every one must be traced with its own hit group from then on. Prints PRECOMPILE_LIST with PASS or
#                     FAIL. --wipe first: what the last launch recorded would hide the list
#   --list=path       rendering/pathtracing/precompile/project_list
#   --list-age        rewrite that list as one from another PC and engine, and quit: ray reordering and light reuse on in its
#                     variants, a variant with a feature this engine doesn't know, a shader that no longer compiles.
#                     --list-check must still pass with it, with "1 no longer compile"
#   --reuse           rendering/pathtracing/indirect_reuse: its passes are a pipeline variant beside the trace's. Record with
#                     --spp=4, and --list-age --reuse adds the same at 1 sample per pixel with one feature more compiled in,
#                     whose passes could stand in for the 4 sample ones: --list-check --reuse --spp=4 must still find both
#   --out=path.png    save the last frame
#   --raster          raster only, with the passes the fork adds over Godot's: blended OIT surfaces, two refracting
#                     (screen-reading) surfaces for the refraction second layer, plain alpha. Run on lavapipe with
#                     PIPELINE_CPU_UBERSHADERS=1 PIPELINE_STALL_LOG=1 to list the draws that waited for a pipeline.
#                     Also canvas shaders (six rects, one in an HDR SubViewport) loaded at start and first drawn halfway.
# Prints one PRECOMPILE_FRAME line per frame (index, wall ms since the first frame, frame ms, not-ready reasons)
# while anything is pending, then PRECOMPILE_SUMMARY: the first frame with no compile or pending surface, its time,
# the longest frame before it, and the last frame that still reported a precompile; then RESULT, the median frame
# over --frames frames once everything is traced (for tools/perf_gate.py, with --gpu-profile).
extends Node3D

var out := ""
var spp := 1
var frames := 30
var max_frames := 3000
var material_count := 12
var load_frames := 0
var stagger := 0
var fog_off := 0
var no_fog := false
var fog_off_snow := false
var snow := false
var reuse := false
var pending_nodes: Array = [] # Nodes, or "snow": its material is made on arrival (a material counts once it exists).
var raster := false
var list_check := false
var env: Environment


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		if a == "--wipe":
			_wipe("user://shader_cache")
			_wipe("user://vulkan")
			print("PRECOMPILE_WIPE done")
			get_tree().quit()
			return
		elif a.begins_with("--precompile="):
			ProjectSettings.set_setting("rendering/pathtracing/precompile/recorded_variants", a.substr(13) == "1")
		elif a.begins_with("--parallel="):
			ProjectSettings.set_setting("rendering/pathtracing/precompile/parallel_hit_groups", a.substr(11) == "1")
		elif a.begins_with("--cpu="):
			ProjectSettings.set_setting("rendering/pathtracing/precompile/on_cpu_device", a.substr(6) == "1")
		elif a.begins_with("--general-library="):
			ProjectSettings.set_setting("rendering/pathtracing/precompile/general_shader_library", a.substr(18) == "1")
		elif a.begins_with("--predict="):
			ProjectSettings.set_setting("rendering/pathtracing/precompile/predict_scene_features", a.substr(10) == "1")
		elif a.begins_with("--materials="):
			material_count = int(a.substr(12))
		elif a.begins_with("--stagger="):
			stagger = int(a.substr(10))
		elif a == "--snow":
			snow = true
		elif a.begins_with("--spp="):
			spp = int(a.substr(6))
		elif a.begins_with("--frames="):
			frames = int(a.substr(9))
		elif a.begins_with("--max-frames="):
			max_frames = int(a.substr(13))
		elif a.begins_with("--fog-off="):
			fog_off = int(a.substr(10))
		elif a == "--fog-off-snow":
			fog_off_snow = true
		elif a == "--no-fog":
			no_fog = true
		elif a.begins_with("--load-frames="):
			load_frames = int(a.substr(14))
		elif a == "--list-check":
			list_check = true
			# Off, or some 20 frames after the materials came in the shadow rays go inline and the exact variant builds behind
			# the one that draws the same: not ready by its reasons, which are all this check has to go by.
			ProjectSettings.set_setting("rendering/pathtracing/inline_shadow_rays_auto", false)
		elif a == "--list-age":
			_age_list.call_deferred()
			return
		elif a.begins_with("--list="):
			ProjectSettings.set_setting("rendering/pathtracing/precompile/project_list", a.substr(7))
		elif a == "--reuse":
			reuse = true
			ProjectSettings.set_setting("rendering/pathtracing/indirect_reuse", true)
		elif a == "--raster":
			raster = true
		elif a.begins_with("--out="):
			out = a.substr(6)
	_build()
	_run()


func _wipe(path: String) -> void:
	var dir := DirAccess.open(path)
	if dir == null:
		return
	for f in dir.get_files():
		dir.remove(f)
	for d in dir.get_directories():
		_wipe(path.path_join(d))
		dir.remove(d)


# Each material its own shader code (a different constant), so each is its own hit group.
func _shader_material(i: int) -> ShaderMaterial:
	var sh := Shader.new()
	var hue: float = float(i) / maxf(1.0, float(material_count))
	sh.code = """shader_type spatial;
uniform float stripes = %d.0;
void fragment() {
	vec3 base = vec3(%f, %f, %f);
	float s = step(0.5, fract(UV.x * stripes));
	ALBEDO = mix(base, base * 0.35, s);
	ROUGHNESS = 0.3 + 0.05 * %d.0;
}
""" % [4 + i, 0.5 + 0.5 * sin(hue * TAU), 0.5 + 0.5 * sin(hue * TAU + 2.1), 0.5 + 0.5 * sin(hue * TAU + 4.2), i % 8]
	var m := ShaderMaterial.new()
	m.shader = sh
	return m


func _snow_box() -> MeshInstance3D:
	var sm := StandardMaterial3D.new()
	sm.albedo_color = Color(0.3, 0.5, 0.2)
	sm.snow_enabled = true
	var sb := MeshInstance3D.new()
	sb.mesh = BoxMesh.new()
	sb.material_override = sm
	sb.position = Vector3(2.0, 0.5, 1.4)
	return sb


func _build() -> void:
	var sphere := SphereMesh.new()
	var cols := 6
	for i in material_count:
		var mi := MeshInstance3D.new()
		mi.mesh = sphere
		mi.material_override = _shader_material(i)
		mi.position = Vector3((i % cols - (cols - 1) * 0.5) * 1.2, 0.5, -int(i / cols) * 1.3)
		if stagger > 0 or list_check:
			pending_nodes.append(mi)
		else:
			add_child(mi)
	if snow:
		if stagger > 0:
			pending_nodes.append("snow")
		else:
			add_child(_snow_box())
	# BaseMaterial3D features the elision bits follow: clearcoat on one, a plain one beside it.
	var coat := StandardMaterial3D.new()
	coat.albedo_color = Color(0.7, 0.1, 0.1)
	coat.clearcoat_enabled = true
	var box := MeshInstance3D.new()
	box.mesh = BoxMesh.new()
	box.material_override = coat
	box.position = Vector3(-2.0, 0.5, 1.4)
	add_child(box)
	var ground := MeshInstance3D.new()
	var plane := PlaneMesh.new()
	plane.size = Vector2(30, 30)
	ground.mesh = plane
	var gm := StandardMaterial3D.new()
	gm.albedo_color = Color(0.6, 0.6, 0.6)
	gm.roughness = 0.8
	ground.material_override = gm
	add_child(ground)

	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-40, 35, 0)
	sun.shadow_enabled = true
	add_child(sun)
	env = Environment.new()
	env.background_mode = Environment.BG_SKY
	env.sky = Sky.new()
	env.sky.sky_material = ProceduralSkyMaterial.new()
	env.pathtracing_enabled = load_frames == 0 and not raster
	env.pathtracing_samples_per_pixel = spp
	env.pathtracing_max_bounces = 2
	if fog_off > 0:
		# Strong enough that a frame still fogged shows at a glance.
		env.fog_light_color = Color(0.9, 0.5, 0.2)
		env.fog_density = 0.08
		env.fog_height_density = 0.3
		env.fog_height = 1.0
		env.fog_sun_scatter = 0.5
		env.fog_aerial_perspective = 0.3
		env.fog_sky_affect = 1.0
		env.volumetric_fog_density = 0.08
		env.volumetric_fog_sky_affect = 1.0
		_set_fog(not no_fog)
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)
	var cam := Camera3D.new()
	add_child(cam)
	cam.look_at_from_position(Vector3(0, 3.0, 5.0), Vector3(0, 0.3, -1.5))


func _set_fog(on: bool) -> void:
	env.fog_enabled = on
	env.volumetric_fog_enabled = on


func _raster_shader(code: String) -> ShaderMaterial:
	var sh := Shader.new()
	sh.code = code
	var m := ShaderMaterial.new()
	m.shader = sh
	return m


func _add_raster_features() -> void:
	var quad := QuadMesh.new()
	quad.size = Vector2(1.6, 1.0)
	# Weighted blended OIT (blend_oit) panes.
	for i in 3:
		var mi := MeshInstance3D.new()
		mi.mesh = quad
		mi.material_override = _raster_shader("shader_type spatial;\nrender_mode blend_oit, cull_disabled;\nvoid fragment() { ALBEDO = vec3(0.2, 0.5 + 0.1 * %d.0, 0.9); ALPHA = 0.4; }\n" % i)
		mi.position = Vector3(-2.0 + i * 0.3, 0.8, 1.2 + i * 0.2)
		add_child(mi)
	# Two refracting surfaces one behind the other: the refraction second layer runs.
	for i in 2:
		var mi := MeshInstance3D.new()
		mi.mesh = quad
		mi.material_override = _raster_shader("shader_type spatial;\nrender_mode cull_disabled;\nuniform sampler2D screen_tex : hint_screen_texture, filter_linear;\nvoid fragment() { vec2 uv = SCREEN_UV + NORMAL.xy * 0.02; ALBEDO = texture(screen_tex, uv).rgb * vec3(0.8, 0.95, 1.0); ALPHA = 0.85; ROUGHNESS = 0.05; }\n")
		mi.position = Vector3(1.5, 0.6, 1.0 - i * 0.8)
		add_child(mi)
	# Plain alpha blend.
	var glass := StandardMaterial3D.new()
	glass.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	glass.albedo_color = Color(1.0, 0.8, 0.6, 0.5)
	var g := MeshInstance3D.new()
	g.mesh = quad
	g.material_override = glass
	g.position = Vector3(0.0, 1.0, 1.8)
	add_child(g)


# 2D: canvas shaders loaded now and first drawn at frame 10 + frames / 2, into the main viewport and into an HDR
# SubViewport (as a table baked by a canvas shader would be). Without canvas precompilation each one's first draw
# compiles its pipeline.
var canvas_items: Array[CanvasItem] = []
var canvas_viewport: SubViewport


func _add_canvas_features() -> void:
	var layer := CanvasLayer.new()
	add_child(layer)
	for i in 6:
		var rect := ColorRect.new()
		rect.position = Vector2(8 + i * 40, 8)
		rect.size = Vector2(32, 32)
		rect.material = _canvas_shader("shader_type canvas_item;\nvoid fragment() { COLOR = vec4(UV, 0.%d, 1.0); }\n" % (i + 1))
		rect.visible = false
		layer.add_child(rect)
		canvas_items.append(rect)
	canvas_viewport = SubViewport.new()
	canvas_viewport.size = Vector2i(64, 32)
	canvas_viewport.use_hdr_2d = true
	canvas_viewport.render_target_update_mode = SubViewport.UPDATE_DISABLED
	var table := ColorRect.new()
	table.size = Vector2(64, 32)
	table.material = _canvas_shader("shader_type canvas_item;\nvoid fragment() { COLOR = vec4(exp(-4.0 * UV.y) * vec3(0.3, 0.6, 1.4), 1.0); }\n")
	canvas_viewport.add_child(table)
	add_child(canvas_viewport)
	var shown := TextureRect.new()
	shown.texture = canvas_viewport.get_texture()
	shown.position = Vector2(8, 48)
	shown.visible = false
	layer.add_child(shown)
	canvas_items.append(shown)


func _canvas_shader(code: String) -> ShaderMaterial:
	var sh := Shader.new()
	sh.code = code
	var m := ShaderMaterial.new()
	m.shader = sh
	return m


func _run_raster() -> void:
	_add_raster_features()
	_add_canvas_features()
	var show_frame := 10 + frames / 2
	var t0 := Time.get_ticks_usec()
	var last := t0
	var longest := 0.0
	var times: Array[float] = []
	for i in frames + 10:
		await RenderingServer.frame_post_draw
		var now := Time.get_ticks_usec()
		var frame_ms := (now - last) / 1000.0
		last = now
		print("PRECOMPILE_FRAME %d t=%.1f ms=%.1f reasons=%d draw_compiles=%d" % [i, (now - t0) / 1000.0, frame_ms, _reasons(), RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_PIPELINE_COMPILATIONS_DRAW)])
		if i == show_frame - 1:
			print("PRECOMPILE_CANVAS_SHOW next frame")
			for item in canvas_items:
				item.visible = true
			canvas_viewport.render_target_update_mode = SubViewport.UPDATE_ALWAYS
		if i >= 10:
			times.append(frame_ms)
		else:
			longest = maxf(longest, frame_ms)
	times.sort()
	print("PRECOMPILE_SUMMARY raster first_frames_longest_ms=%.1f draw_compiles=%d surface_compiles=%d" % [longest, RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_PIPELINE_COMPILATIONS_DRAW), RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_PIPELINE_COMPILATIONS_SURFACE)])
	print("RESULT frame_median_ms=%.3f" % (times[times.size() / 2] if times.size() > 0 else 0.0))
	if out != "":
		get_viewport().get_texture().get_image().save_png(out)
		print("saved ", out)
	get_tree().quit()


func _reasons() -> int:
	return RenderingServer.get_rendering_not_ready_reasons()


func _age_list() -> void:
	var path: String = ProjectSettings.get_setting("rendering/pathtracing/precompile/project_list")
	var f := FileAccess.open_compressed(path, FileAccess.READ, FileAccess.COMPRESSION_ZSTD)
	var list: Dictionary = f.get_var()
	f = null
	if reuse:
		for v in list.variants.duplicate(true):
			var with_mud := PackedStringArray(v.features)
			assert(with_mud.has("no_moving_wet"))
			with_mud.remove_at(with_mud.find("no_moving_wet"))
			list.variants.append({"features": with_mud, "samples": 1, "bounces": v.bounces, "frames": 1000})
	for v in list.variants:
		var features := PackedStringArray(v.features)
		features.append_array(["reordering", "light_reuse", "no_feature_left_out_since"])
		v.features = features
	list.variants.append({"features": PackedStringArray(["not_known_here"]), "samples": 1, "bounces": 2, "frames": 1000000})
	list.materials.append({"code": "shader_type spatial;\nvoid fragment() { ALBEDO = gone_since(); }\n", "procedural": false})
	f = FileAccess.open_compressed(path, FileAccess.WRITE, FileAccess.COMPRESSION_ZSTD)
	f.store_var(list)
	f = null
	print("PRECOMPILE_LIST aged variants=%d materials=%d" % [list.variants.size(), list.materials.size()])
	get_tree().quit()


func _run_list_check() -> void:
	var pending := RenderingServer.RENDERING_NOT_READY_RT_SHADER_COMPILATION | RenderingServer.RENDERING_NOT_READY_RT_PENDING_SURFACES
	var t0 := Time.get_ticks_usec()
	var built := false
	var quiet := 0
	while quiet < 5 and Time.get_ticks_usec() - t0 < 600000000:
		await RenderingServer.frame_post_draw
		var r := _reasons()
		built = built or (r & RenderingServer.RENDERING_NOT_READY_PIPELINE_PRECOMPILE) != 0
		quiet = quiet + 1 if (r & (pending | RenderingServer.RENDERING_NOT_READY_PIPELINE_PRECOMPILE)) == 0 else 0
	var loaded_ms := (Time.get_ticks_usec() - t0) / 1000.0
	for n in pending_nodes:
		add_child(n)
	var not_ready := 0
	for i in frames:
		await RenderingServer.frame_post_draw
		# (The first frame after they come in may still report what it gathered before them.)
		not_ready += 1 if i > 0 and (_reasons() & pending) != 0 else 0
	print("PRECOMPILE_LIST built_at_start=%d loading_ms=%.1f frames=%d not_ready=%d %s" % [int(built), loaded_ms, frames, not_ready, "PASS" if built and not_ready == 0 else "FAIL"])
	if out != "":
		get_viewport().get_texture().get_image().save_png(out)
	get_tree().quit()


func _run() -> void:
	if list_check:
		await _run_list_check()
		return
	# The loading screen: raster frames while the recorded variants precompile; the clock starts when tracing does.
	if load_frames > 0:
		for i in load_frames:
			await RenderingServer.frame_post_draw
		var r := _reasons()
		print("PRECOMPILE_LOADING frames=%d precompile_pending=%d" % [load_frames, 1 if (r & RenderingServer.RENDERING_NOT_READY_PIPELINE_PRECOMPILE) else 0])
		env.pathtracing_enabled = true
	var t0 := Time.get_ticks_usec()
	var last := t0
	var longest := 0.0
	var ready_frame := -1
	var ready_ms := 0.0
	var last_precompile := -1
	if raster:
		await _run_raster()
		return
	var waiting := RenderingServer.RENDERING_NOT_READY_RT_SHADER_COMPILATION | RenderingServer.RENDERING_NOT_READY_RT_PENDING_SURFACES | RenderingServer.RENDERING_NOT_READY_PIPELINE_COMPILATION
	for i in max_frames:
		await RenderingServer.frame_post_draw
		if not pending_nodes.is_empty() and i % stagger == 0:
			var next = pending_nodes.pop_front()
			add_child(_snow_box() if next is String else next)
			print("PRECOMPILE_ARRIVAL frame=%d left=%d" % [i, pending_nodes.size()])
		var now := Time.get_ticks_usec()
		var frame_ms := (now - last) / 1000.0
		last = now
		var r := _reasons()
		if r & RenderingServer.RENDERING_NOT_READY_PIPELINE_PRECOMPILE:
			last_precompile = i
		print("PRECOMPILE_FRAME %d t=%.1f ms=%.1f reasons=%d" % [i, (now - t0) / 1000.0, frame_ms, r])
		# Frame 0 can report nothing before the first traced frame has gathered its surfaces: wait two frames.
		if i >= 2 and (r & waiting) == 0 and pending_nodes.is_empty():
			ready_frame = i
			ready_ms = (now - t0) / 1000.0
			break
		longest = maxf(longest, frame_ms)
	print("PRECOMPILE_SUMMARY ready_frame=%d ready_ms=%.1f longest_frame_ms=%.1f last_precompile_frame=%d" % [ready_frame, ready_ms, longest, last_precompile])
	# Steady state after everything is traced (perf_gate.py reads the RESULT line): precompiling must not slow it.
	var times: Array[float] = []
	last = Time.get_ticks_usec()
	for i in frames:
		await RenderingServer.frame_post_draw
		var now := Time.get_ticks_usec()
		times.append((now - last) / 1000.0)
		last = now
	times.sort()
	print("RESULT frame_median_ms=%.3f" % (times[times.size() / 2] if times.size() > 0 else 0.0))
	if out != "":
		get_viewport().get_texture().get_image().save_png(out)
		print("saved ", out)
	if fog_off > 0:
		if fog_off_snow:
			for i in max_frames:
				await RenderingServer.frame_post_draw
				if i >= 2 and (_reasons() & waiting) == 0:
					break
			add_child(_snow_box())
		_set_fog(false)
		var unready := 0
		for i in fog_off:
			await RenderingServer.frame_post_draw
			unready += 1 if (_reasons() & waiting) != 0 else 0
		print("PRECOMPILE_FOG_OFF frames=%d not_ready=%d" % [fog_off, unready])
		if out != "":
			get_viewport().get_texture().get_image().save_png(out.get_basename() + "_after.png")
	get_tree().quit()
