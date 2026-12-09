extends Node3D
# Shadow rays bench: one caster of every kind the shadow-ray any-hit decides, on a white floor under a sun and an
# omni light, to compare traced shadow rays (the pipeline's any-hit) with inline ray queries
# (rendering/pathtracing/inline_shadow_rays) pixel by pixel, and to time them.
#
#   godot --path docs/bench/shadow_rays --rendering-driver vulkan -- [options]
#     --shadow-rays=inline|traced   inline ray queries (default) or the pipeline for every shadow ray
#     --scene=casters|forest        casters (default): the row below; forest: a field of alpha-cut cards
#                                   (StandardMaterial3D, hit group 0) for timing
#     --custom                      add the custom-shader casters (inline: their shadow callables; traced: their
#                                   any-hits). With --scene=forest the cards are a custom leaf shader instead
#     --scene=forest --custom       the cards cut and back-lit by a ShaderMaterial (custom hit group), as plants are
#     --scene=forest --albedo-opacity  the cards are BaseMaterial3D code with render_mode rt_opacity_albedo (inline:
#                                   hit group 0's alpha test against its threshold, no callable)
#     --haze                        aerosol haze medium: the raygen's own haze light samples trace shadow rays
#     --lamps=N                     N more omni lamps among the casters (half of them just above the floor)
#     --spp=N --bounces=N           path tracing samples and bounces (16, 1)
#     --frames=N                    frames rendered before the still and timing (8)
#     --time=N                      then time N frames and print SHADOW_RAYS_BENCH (0: none)
#     --out=FILE                    still (shadow_rays.png)
#     --pt-wait-max=S               longest wait for the path tracer to be ready, seconds (600)
#
# Repeatable: the bench first waits until no pipeline or hit group compiles and no surface is pending (two traced
# frames, then RenderingServer.get_rendering_not_ready_reasons()), then traces the still and the timing in a fresh
# SubViewport over the same world. A fresh viewport starts its path tracer's frame index (the samples' random
# seeds) and its temporal history at zero, so two launches give the same image whatever the wait took; frames traced
# while hit groups were still building never reach the still.
# The engine must also trace each frame repeatably: the radiance cache's resolve and the light visibility memory's
# fold run in their own dispatch before the trace (docs/ideas/pt-repeatable-frames.md). Without them two launches
# differ by a few hundred pixels with --haze.
#     --seq=K                       also save the K frames after the still as FILE_000.png ... (for frame means)
#     --pan=M                       the camera moves M metres sideways every frame
#     --mover=M                     a sphere moves M metres a frame across the lamp's light, its shadow sweeping the floor
#     --power-cull[=T]              rendering/pathtracing/light_power_culling on, threshold T (0.002)
#   rendering/pathtracing/shadow_penumbra_reuse is read at startup: put it in override.cfg.
#
# Casters, left to right, back row then front row:
#   alpha scissor (checker alpha), alpha scissor triplanar, alpha scissor nearest filter, instance fade (opaque at
#   GeometryInstance3D.transparency 0.5), transparent mix (alpha 0.5, red), transparent premultiplied,
#   Transmission thin pane (green tint), Transmission volume block (IOR 1.5, absorption), back-lit card,
#   refraction (transmission from alpha). With --custom: a ShaderMaterial with ALPHA_SCISSOR_THRESHOLD, one
#   writing TRANSMISSION, and a grass-like blade writing BACKLIGHT from its albedo (as the meadow's grass does).
#
# Software Vulkan (lavapipe) needs shader execution reordering off, read at startup, so put it in an
# override.cfg next to project.godot:
#   [rendering]
#   pathtracing/use_shader_execution_reordering=false

# A grass blade or leaf as the vegetation shaders write one: the colour varies along it, the outline is cut, and the
# light let through is its albedo times a share (BACKLIGHT), so its shadow is tinted and uneven.
const BLADE_SHADER := """shader_type spatial;
render_mode cull_disabled;
void fragment() {
	vec3 c = mix(vec3(0.18, 0.32, 0.08), vec3(0.62, 0.66, 0.22), UV.y);
	c *= 0.85 + 0.3 * fract(sin(dot(floor(UV * 8.0), vec2(12.9898, 78.233))) * 43758.5453);
	ALBEDO = c;
	ALPHA = step(abs(UV.x - 0.5) * 2.0, 1.0 - UV.y * UV.y);
	ALPHA_SCISSOR_THRESHOLD = 0.5;
	BACKLIGHT = ALBEDO * mix(0.65, 0.3, UV.y);
}
"""

var args := {}
var frames := 8
var time_frames := 0
var cam: Camera3D
var out := "shadow_rays.png"
var seq := 0
var pan := 0.0
var mover_speed := 0.0
var mover: MeshInstance3D


func _log(s: String) -> void:
	print("[shadow_rays] ", s)


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		var kv: PackedStringArray = a.trim_prefix("--").split("=", true, 1)
		args[kv[0]] = kv[1] if kv.size() > 1 else ""
	var mode: String = args.get("shadow-rays", "inline")
	ProjectSettings.set_setting("rendering/pathtracing/inline_shadow_rays", mode == "inline")
	ProjectSettings.set_setting("rendering/pathtracing/use_simple_shadows", false)
	frames = int(args.get("frames", "8"))
	time_frames = int(args.get("time", "0"))
	out = args.get("out", out)
	seq = int(args.get("seq", "0"))
	pan = float(args.get("pan", "0"))
	mover_speed = float(args.get("mover", "0"))
	if args.has("power-cull"):
		ProjectSettings.set_setting("rendering/pathtracing/light_power_culling", true)
		if args["power-cull"] != "":
			ProjectSettings.set_setting("rendering/pathtracing/light_power_cull_threshold", float(args["power-cull"]))
	_log("shadow rays %s" % mode)
	RenderingServer.viewport_set_measure_render_time(get_viewport().get_viewport_rid(), true)

	if args.has("haze"):
		# --haze: WeatherMap3D's aerosol haze medium (extinction 1/m, albedo, scale height m, base m) and reach, so
		# every path segment takes a haze light sample: shadow rays the raygen traces itself.
		RenderingServer.global_shader_parameter_add("weather_haze_medium", RenderingServer.GLOBAL_VAR_TYPE_VEC4, Vector4(0.03, 0.9, 50.0, 0.0))
		RenderingServer.global_shader_parameter_add("weather_haze_reach", RenderingServer.GLOBAL_VAR_TYPE_FLOAT, 200.0)

	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color(0.35, 0.45, 0.6)
	env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.ambient_light_color = Color(0.35, 0.45, 0.6)
	env.tonemap_mode = Environment.TONE_MAPPER_AGX
	env.pathtracing_enabled = true
	env.pathtracing_samples_per_pixel = int(args.get("spp", "16"))
	env.pathtracing_max_bounces = int(args.get("bounces", "1"))
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)

	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-50, -30, 0)
	sun.shadow_enabled = true
	add_child(sun)
	var omni := OmniLight3D.new()
	omni.position = Vector3(3.0, 2.5, 2.0)
	omni.omni_range = 12.0
	omni.light_energy = 4.0
	omni.light_color = Color(1.0, 0.8, 0.6)
	omni.shadow_enabled = true
	add_child(omni)
	# --lamps=N: N more small lamps among the casters, half of them low (5 cm) so most surfaces face away from
	# some lamp; light samples with nothing to shadow then trace no ray (rendering/pathtracing/shadow_ray_skip_unlit).
	var lamp_rng := RandomNumberGenerator.new()
	lamp_rng.seed = 11
	for i in int(args.get("lamps", "0")):
		var lamp := OmniLight3D.new()
		lamp.position = Vector3(lamp_rng.randf_range(-7, 7), 0.05 if i % 2 == 0 else lamp_rng.randf_range(0.5, 4.0), lamp_rng.randf_range(-4, 4))
		lamp.omni_range = 6.0
		lamp.light_energy = 1.5
		lamp.light_color = Color.from_hsv(lamp_rng.randf(), 0.5, 1.0)
		lamp.shadow_enabled = true
		add_child(lamp)

	var floor_mat := StandardMaterial3D.new()
	floor_mat.albedo_color = Color(0.85, 0.85, 0.85)
	var floor_mi := MeshInstance3D.new()
	var plane := PlaneMesh.new()
	plane.size = Vector2(40, 40)
	floor_mi.mesh = plane
	floor_mi.material_override = floor_mat
	add_child(floor_mi)

	cam = Camera3D.new()
	cam.position = Vector3(0, 5.0, 6.5)
	add_child(cam)
	cam.look_at(Vector3(0, 0.3, 0.0))
	if mover_speed != 0.0:
		mover = MeshInstance3D.new()
		var ball := SphereMesh.new()
		ball.radius = 0.35
		ball.height = 0.7
		mover.mesh = ball
		mover.position = Vector3(-4.0, 1.2, 1.5)
		add_child(mover)

	if args.get("scene", "casters") == "forest":
		_forest()
	else:
		_casters()
	_run.call_deferred()


func _checker(p_alpha: bool, p_size := 32, p_cells := 8) -> ImageTexture:
	var img := Image.create(p_size, p_size, false, Image.FORMAT_RGBA8)
	var cell := p_size / p_cells
	for y in p_size:
		for x in p_size:
			var on := ((x / cell) + (y / cell)) % 2 == 0
			var c := Color(0.9, 0.6, 0.2) if on else Color(0.2, 0.5, 0.9)
			c.a = (1.0 if on else 0.0) if p_alpha else 1.0
			img.set_pixel(x, y, c)
	img.generate_mipmaps()
	return ImageTexture.create_from_image(img)


func _card(p_pos: Vector3, p_mat: Material, p_size := Vector2(1.2, 1.2)) -> MeshInstance3D:
	var mi := MeshInstance3D.new()
	var quad := QuadMesh.new()
	quad.size = p_size
	mi.mesh = quad
	mi.material_override = p_mat
	mi.position = p_pos
	mi.rotation_degrees = Vector3(0, -30, 0)
	add_child(mi)
	return mi


func _casters() -> void:
	var tex := _checker(true)
	var x0 := -6.0
	var dx := 2.4

	var scissor := StandardMaterial3D.new()
	scissor.albedo_texture = tex
	scissor.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA_SCISSOR
	scissor.cull_mode = BaseMaterial3D.CULL_DISABLED
	_card(Vector3(x0, 1.2, -1.5), scissor)

	var tri := scissor.duplicate()
	tri.uv1_triplanar = true
	tri.uv1_scale = Vector3(0.7, 0.7, 0.7)
	_card(Vector3(x0 + dx, 1.2, -1.5), tri)

	var nearest := scissor.duplicate()
	nearest.texture_filter = BaseMaterial3D.TEXTURE_FILTER_NEAREST
	nearest.uv1_scale = Vector3(0.37, 0.41, 1.0)
	_card(Vector3(x0 + 2.0 * dx, 1.2, -1.5), nearest)

	var opaque := StandardMaterial3D.new()
	opaque.albedo_color = Color(0.7, 0.7, 0.7)
	var faded := MeshInstance3D.new()
	var box := BoxMesh.new()
	box.size = Vector3(0.8, 0.8, 0.8)
	faded.mesh = box
	faded.material_override = opaque
	faded.transparency = 0.5
	faded.position = Vector3(x0 + 3.0 * dx, 1.0, -1.5)
	add_child(faded)

	var mix := StandardMaterial3D.new()
	mix.albedo_color = Color(0.9, 0.1, 0.1, 0.5)
	mix.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	mix.cull_mode = BaseMaterial3D.CULL_DISABLED
	_card(Vector3(x0 + 4.0 * dx, 1.2, -1.5), mix)

	var premult := StandardMaterial3D.new()
	premult.albedo_texture = _checker(false)
	premult.albedo_color = Color(1, 1, 1, 0.4)
	premult.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	premult.blend_mode = BaseMaterial3D.BLEND_MODE_PREMULT_ALPHA
	premult.cull_mode = BaseMaterial3D.CULL_DISABLED
	_card(Vector3(x0 + 5.0 * dx, 1.2, -1.5), premult)

	var pane := StandardMaterial3D.new()
	pane.albedo_color = Color(0.55, 0.9, 0.6)
	pane.transmission_enabled = true
	pane.transmission_amount = 1.0
	pane.cull_mode = BaseMaterial3D.CULL_DISABLED
	_card(Vector3(x0, 1.2, 1.5), pane)

	var glass := StandardMaterial3D.new()
	glass.albedo_color = Color(0.8, 0.9, 1.0)
	glass.transmission_enabled = true
	glass.transmission_amount = 1.0
	glass.transmission_thin_walled = false
	glass.transmission_ior = 1.5
	var block := MeshInstance3D.new()
	var bm := BoxMesh.new()
	bm.size = Vector3(1.0, 1.0, 1.0)
	block.mesh = bm
	block.material_override = glass
	block.position = Vector3(x0 + dx, 0.5, 1.5)
	add_child(block)

	var back := StandardMaterial3D.new()
	back.albedo_texture = _checker(false)
	back.backlight_enabled = true
	back.backlight = Color(0.6, 0.8, 0.3)
	back.cull_mode = BaseMaterial3D.CULL_DISABLED
	_card(Vector3(x0 + 2.0 * dx, 1.2, 1.5), back)

	var refr := StandardMaterial3D.new()
	refr.albedo_color = Color(0.9, 0.9, 1.0, 0.3)
	refr.refraction_enabled = true
	refr.cull_mode = BaseMaterial3D.CULL_DISABLED
	_card(Vector3(x0 + 3.0 * dx, 1.2, 1.5), refr)

	if args.has("custom"):
		var cut := Shader.new()
		cut.code = """shader_type spatial;
render_mode cull_disabled;
uniform sampler2D tex : source_color, hint_default_white;
void fragment() {
	vec4 c = texture(tex, UV * 2.0);
	ALBEDO = c.rgb;
	ALPHA = c.a * (0.5 + 0.5 * sin(UV.x * 9.0));
	ALPHA_SCISSOR_THRESHOLD = 0.3;
}
"""
		var cm := ShaderMaterial.new()
		cm.shader = cut
		cm.set_shader_parameter("tex", tex)
		_card(Vector3(x0 + 4.0 * dx, 1.2, 1.5), cm)

		var tr := Shader.new()
		tr.code = """shader_type spatial;
render_mode cull_disabled;
void fragment() {
	ALBEDO = vec3(0.3, 0.5, 0.9);
	TRANSMISSION = 0.5 + 0.5 * step(0.5, fract(UV.y * 4.0));
}
"""
		var tm := ShaderMaterial.new()
		tm.shader = tr
		_card(Vector3(x0 + 5.0 * dx, 1.2, 1.5), tm)

		var bl := Shader.new()
		bl.code = BLADE_SHADER
		var blade := ShaderMaterial.new()
		blade.shader = bl
		_card(Vector3(x0 + 4.5 * dx, 1.2, 0.0), blade)


# A leaf written as BaseMaterial3D code with render_mode rt_opacity_albedo: its cut-out is the albedo's, so inline
# shadow rays test that alpha themselves instead of running the shader as a callable.
const ALBEDO_OPACITY_LEAF_SHADER := """shader_type spatial;
render_mode cull_disabled, rt_opacity_albedo;
uniform vec4 albedo : source_color;
uniform sampler2D texture_albedo : source_color, filter_linear_mipmap, repeat_enable;
uniform float alpha_scissor_threshold;
uniform vec3 uv1_scale;
uniform vec3 uv1_offset;
void vertex() {
	UV = UV * uv1_scale.xy + uv1_offset.xy;
}
void fragment() {
	vec4 albedo_tex = texture(texture_albedo, UV);
	ALBEDO = albedo.rgb * albedo_tex.rgb;
	ALPHA = albedo.a * albedo_tex.a;
	ALPHA_SCISSOR_THRESHOLD = alpha_scissor_threshold;
	BACKLIGHT = ALBEDO * 0.5;
}
"""


# A field of alpha-cut cards, for timing: most shadow rays pass several cut-outs before they reach the floor.
func _forest() -> void:
	var leaf: Material
	if args.has("albedo-opacity"):
		var sh := Shader.new()
		sh.code = ALBEDO_OPACITY_LEAF_SHADER
		var sm := ShaderMaterial.new()
		sm.shader = sh
		sm.set_shader_parameter("albedo", Color(0.4, 0.7, 0.3))
		sm.set_shader_parameter("texture_albedo", _checker(true, 64, 16))
		sm.set_shader_parameter("alpha_scissor_threshold", 0.35)
		sm.set_shader_parameter("uv1_scale", Vector3(1.5, 1.5, 1.0))
		sm.set_shader_parameter("uv1_offset", Vector3(0.25, 0.0, 0.0))
		leaf = sm
	elif args.has("custom"):
		var sh := Shader.new()
		sh.code = BLADE_SHADER
		leaf = ShaderMaterial.new()
		leaf.shader = sh
	else:
		var std := StandardMaterial3D.new()
		std.albedo_texture = _checker(true, 64, 16)
		std.albedo_color = Color(0.4, 0.7, 0.3)
		std.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA_SCISSOR
		std.cull_mode = BaseMaterial3D.CULL_DISABLED
		leaf = std
	var mm := MultiMesh.new()
	mm.transform_format = MultiMesh.TRANSFORM_3D
	var quad := QuadMesh.new()
	quad.size = Vector2(0.8, 0.8)
	mm.mesh = quad
	mm.instance_count = 4000
	var rng := RandomNumberGenerator.new()
	rng.seed = 7
	for i in mm.instance_count:
		var b := Basis.from_euler(Vector3(rng.randf_range(-1.2, 1.2), rng.randf() * TAU, rng.randf_range(-0.6, 0.6)))
		var p := Vector3(rng.randf_range(-8, 8), rng.randf_range(0.6, 3.5), rng.randf_range(-5, 5))
		mm.set_instance_transform(i, Transform3D(b, p))
	var mmi := MultiMeshInstance3D.new()
	mmi.multimesh = mm
	mmi.material_override = leaf
	add_child(mmi)


# One frame's motion: the camera pans (--pan) and the sphere crosses the lamp's light (--mover).
func _step(c: Camera3D) -> void:
	if pan != 0.0:
		c.position.x += pan
	if mover:
		mover.position.x += mover_speed


func _run() -> void:
	await _wait_for_path_tracer()
	# The still and the timing in a fresh viewport over the same world: frame index and history from zero.
	var sv := SubViewport.new()
	sv.size = get_viewport().get_visible_rect().size
	sv.world_3d = get_viewport().world_3d
	sv.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	var sv_cam := Camera3D.new()
	sv_cam.transform = cam.global_transform
	sv_cam.fov = cam.fov
	sv.add_child(sv_cam)
	add_child(sv)
	sv_cam.current = true
	get_viewport().disable_3d = true
	RenderingServer.viewport_set_measure_render_time(sv.get_viewport_rid(), true)
	for i in frames:
		_step(sv_cam)
		await RenderingServer.frame_post_draw
	if not _pt_ready():
		push_warning("path tracer not ready at the still (%s): it may differ between launches" % _not_ready_reasons())
	sv.get_texture().get_image().save_png(out)
	_log("saved %s" % out)
	# The frames after the still, for frame means (--seq), still panning and moving.
	for k in seq:
		_step(sv_cam)
		await RenderingServer.frame_post_draw
		sv.get_texture().get_image().save_png(out.get_basename() + "_%03d.png" % k)
	if time_frames <= 0:
		get_tree().quit()
		return
	var t0 := Time.get_ticks_usec()
	for i in time_frames:
		await RenderingServer.frame_post_draw
	var ms := (Time.get_ticks_usec() - t0) / 1000.0 / time_frames
	var gpu := RenderingServer.viewport_get_measured_render_time_gpu(sv.get_viewport_rid())
	print("SHADOW_RAYS_BENCH mode=%s scene=%s frame_ms=%.3f gpu_ms=%.3f" % [args.get("shadow-rays", "inline"), args.get("scene", "casters"), ms, gpu])
	print("RESULT frame_ms=%.3f gpu_ms=%.3f" % [ms, gpu]) # tools/perf_gate.py
	get_tree().quit()


# Ready: no surface pending, no pipeline or hit group compiling.
func _pt_ready() -> bool:
	var mask := RenderingServer.RENDERING_NOT_READY_PIPELINE_COMPILATION | RenderingServer.RENDERING_NOT_READY_RT_SHADER_COMPILATION | RenderingServer.RENDERING_NOT_READY_RT_PENDING_SURFACES
	return (int(RenderingServer.get_rendering_not_ready_reasons()) & mask) == 0


# Two traced frames first (nothing is pending before the first one has looked at the scene), then until ready.
func _wait_for_path_tracer() -> void:
	var start := Time.get_ticks_msec()
	var limit := float(args.get("pt-wait-max", "600")) * 1000.0
	var waited := 0
	while waited < 2 or (not _pt_ready() and Time.get_ticks_msec() - start < limit):
		await RenderingServer.frame_post_draw
		waited += 1
	if _pt_ready():
		_log("path tracer ready after %d frames, %.1f s" % [waited, (Time.get_ticks_msec() - start) / 1000.0])
	else:
		push_warning("path tracer still not ready after %.0f s (%s): tracing anyway" % [limit / 1000.0, _not_ready_reasons()])


func _not_ready_reasons() -> String:
	var r := RenderingServer.get_rendering_not_ready_reasons()
	var names := PackedStringArray()
	if r & RenderingServer.RENDERING_NOT_READY_PIPELINE_COMPILATION:
		names.append("pipelines compiling")
	if r & RenderingServer.RENDERING_NOT_READY_RT_SHADER_COMPILATION:
		names.append("hit groups compiling")
	if r & RenderingServer.RENDERING_NOT_READY_RT_PENDING_SURFACES:
		names.append("surfaces pending")
	return ", ".join(names) if not names.is_empty() else "ready"
