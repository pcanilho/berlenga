extends Node3D
# Two-layer refraction (render_forward_clustered.cpp, _render_refraction_second_layer): a stream of water in front of a
# pool, both refracting the screen, over a textured floor, among many transparent surfaces that do not read the
# screen (smoke-like blended quads). Times frames and shoots a still for byte comparison between builds.
#
#   godot --path docs/bench/refraction_peel --rendering-driver vulkan -- [options]
#     --hidden=N   large water surfaces under the floor, all hidden (0): they must cost next to nothing and change no pixel
#     --clip       the water cuts itself out per pixel, as the sea does at river mouths
#     --rock       a block standing in the pool, so refracted lookups cross what covers the water
#     --msaa       4x MSAA
#     --taa        temporal anti-aliasing
#     --fsr2       FSR 2 upscaling (with --scale)
#     --ssao       ambient occlusion, which has the prepass write normals
#     --stones=N   a MultiMesh of N opaque stones (0)
#     --loading    the scene is made while the viewport draws no 3D, until its shaders are compiled, as behind a loading
#                  screen; then times the first two drawn frames. With PIPELINE_STALL_LOG=1 no draw may wait there.
#     --ready=N    how many times in a row it must hear that they are (1)
#     --scale=S    3D resolution scale (1)
#     --quads=N    blended quads that do not read the screen (3000)
#     --frames=N   frames timed (60), after --settle=N (30)
#     --out=FILE   still (refraction_peel.png)

var args := {}


func _log(s: String) -> void:
	print("[refraction_peel] ", s)


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		var kv: PackedStringArray = a.trim_prefix("--").split("=", true, 1)
		args[kv[0]] = kv[1] if kv.size() > 1 else ""
	_run.call_deferred()


const WATER := """shader_type spatial;
render_mode blend_mix, cull_back;
uniform sampler2D screen : hint_screen_texture, filter_linear_mipmap;
uniform sampler2D clip : filter_nearest;
uniform vec3 tint = vec3(0.2, 0.45, 0.5);
#ifdef CLIP
varying vec2 at;
void vertex() {
	at = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xz;
}
#endif
void fragment() {
#ifdef CLIP
	// As the sea where rivers own the water (PhysXWaterSurface3D, water_clip_weight()): capsules decide a discard, so
	// the depth-only passes run this too.
	for (int i = 0; i < 32; i++) {
		vec2 a = textureLod(clip, vec2((float(i) + 0.5) / 32.0, 0.25), 0.0).xy * 60.0 + 100.0;
		vec2 b = textureLod(clip, vec2((float(i) + 0.5) / 32.0, 0.75), 0.0).xy * 60.0 + 100.0;
		vec2 d = at - (a + (b - a) * clamp(dot(at - a, b - a) / max(dot(b - a, b - a), 1e-6), 0.0, 1.0));
		if (dot(d, d) < 1.0) {
			discard;
		}
	}
#endif
	vec2 w = vec2(sin(UV.y * 40.0), cos(UV.x * 35.0)) * 0.012;
	vec3 behind = textureLod(screen, SCREEN_UV + w, 1.0).rgb;
	ALBEDO = vec3(0.0);
	EMISSION = mix(behind, tint, 0.25);
	ROUGHNESS = 0.05;
	ALPHA = 0.9;
}
"""


func _run() -> void:
	if args.has("loading"):
		# As a loading screen does: the scene is made while the viewport draws no 3D (--loading), after the engine's
		# splash, whose own 3D picture has every waiting surface ask for its shaders.
		while get_tree().root.get_children(true).any(func(n: Node) -> bool: return n.is_class("BootSplash")):
			await get_tree().process_frame
		get_viewport().disable_3d = true
		_log("LOADING starts")
	var quads := int(args.get("quads", "3000"))
	var frames := int(args.get("frames", "60"))
	var settle := int(args.get("settle", "30"))

	get_viewport().use_taa = args.has("taa")
	if args.has("fsr2"):
		get_viewport().scaling_3d_mode = Viewport.SCALING_3D_MODE_FSR2
	if args.has("msaa"):
		get_viewport().msaa_3d = Viewport.MSAA_4X
	get_viewport().scaling_3d_scale = float(args.get("scale", "1"))
	var hidden := int(args.get("hidden", "0"))

	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-45, 35, 0)
	add_child(sun)
	var env := WorldEnvironment.new()
	env.environment = Environment.new()
	env.environment.background_mode = Environment.BG_COLOR
	env.environment.background_color = Color(0.45, 0.55, 0.7)
	env.environment.ssao_enabled = args.has("ssao")
	add_child(env)
	var cam := Camera3D.new()
	cam.position = Vector3(0, 6, 14)
	add_child(cam)
	cam.look_at(Vector3(0, 0, 0))

	# Floor with a checker, so refraction offsets show.
	var floor_mat := StandardMaterial3D.new()
	var img := Image.create(64, 64, false, Image.FORMAT_RGB8)
	for y in 64:
		for x in 64:
			img.set_pixel(x, y, Color(0.8, 0.7, 0.5) if ((x / 8 + y / 8) % 2) == 0 else Color(0.3, 0.25, 0.2))
	floor_mat.albedo_texture = ImageTexture.create_from_image(img)
	floor_mat.uv1_scale = Vector3(4, 4, 1)
	var floor_mesh := PlaneMesh.new()
	floor_mesh.size = Vector2(40, 40)
	var floor := MeshInstance3D.new()
	floor.mesh = floor_mesh
	floor.material_override = floor_mat
	add_child(floor)

	# The pool, and a stream in front of it: two screen-reading layers.
	var water := Shader.new()
	water.code = WATER.replace("render_mode", "#define CLIP\nrender_mode") if args.has("clip") else WATER
	for spec in [[Vector3(0, 0.3, -2), Vector2(16, 8)], [Vector3(0, 1.6, 3), Vector2(3, 6)]]:
		var m := ShaderMaterial.new()
		m.shader = water
		var pm := PlaneMesh.new()
		pm.size = spec[1]
		var w := MeshInstance3D.new()
		w.mesh = pm
		w.material_override = m
		w.position = spec[0]
		if spec[1].x < 4.0:
			w.rotation_degrees = Vector3(55, 0, 0)
		add_child(w)

	# Water the floor hides, as a sea below a valley.
	for i in hidden:
		var hm := ShaderMaterial.new()
		hm.render_priority = i # drawn furthest first, as sorted surfaces of a landscape
		hm.shader = water
		var hp := PlaneMesh.new()
		hp.size = Vector2(36, 36)
		hp.subdivide_width = 63
		hp.subdivide_depth = 63
		var h := MeshInstance3D.new()
		h.mesh = hp
		h.material_override = hm
		h.position = Vector3(0, -0.3 - 0.05 * (hidden - i), 0)
		add_child(h)
	if args.has("rock"):
		var rock := MeshInstance3D.new()
		rock.mesh = BoxMesh.new()
		rock.scale = Vector3(1.2, 1.6, 0.8)
		rock.position = Vector3(3.0, 0.6, -0.5)
		rock.material_override = floor_mat
		add_child(rock)

	# Blended quads that do not read the screen.
	var smoke := StandardMaterial3D.new()
	smoke.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	smoke.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	smoke.albedo_color = Color(0.9, 0.9, 0.95, 0.08)
	smoke.billboard_mode = BaseMaterial3D.BILLBOARD_ENABLED
	var qm := QuadMesh.new()
	qm.size = Vector2(2.5, 2.5)
	var mm := MultiMesh.new()
	mm.transform_format = MultiMesh.TRANSFORM_3D
	mm.mesh = qm
	mm.instance_count = quads
	var rng := RandomNumberGenerator.new()
	rng.seed = 7
	for i in quads:
		mm.set_instance_transform(i, Transform3D(Basis(), Vector3(rng.randf_range(-12, 12), rng.randf_range(0.5, 6), rng.randf_range(-10, 6))))
	var mmi := MultiMeshInstance3D.new()
	mmi.multimesh = mm
	mmi.material_override = smoke
	add_child(mmi)
	if int(args.get("stones", "0")) > 0:
		var stones := MultiMesh.new()
		stones.transform_format = MultiMesh.TRANSFORM_3D
		stones.mesh = SphereMesh.new()
		stones.instance_count = int(args["stones"])
		for i in stones.instance_count:
			stones.set_instance_transform(i, Transform3D(Basis().scaled(Vector3.ONE * 0.3), Vector3(rng.randf_range(-6, 6), 0.1, rng.randf_range(-6, 4))))
		var stones_node := MultiMeshInstance3D.new()
		stones_node.multimesh = stones
		stones_node.material_override = floor_mat
		add_child(stones_node)
	# And some separate blended objects, as particles and foliage cards give.
	for i in 200:
		var s := MeshInstance3D.new()
		var sm := SphereMesh.new()
		sm.radius = 0.4
		sm.height = 0.8
		s.mesh = sm
		s.material_override = smoke
		s.position = Vector3(rng.randf_range(-10, 10), rng.randf_range(0.5, 4), rng.randf_range(-8, 6))
		add_child(s)

	if args.has("loading"):
		# No 3D until every shader asked for is ready, then the first frames drawn.
		var from := Time.get_ticks_usec()
		var ready_in_a_row := 0
		while true:
			var busy := RenderingServer.get_rendering_not_ready_reasons() & RenderingServer.RENDERING_NOT_READY_PIPELINE_COMPILATION
			ready_in_a_row = 0 if busy else ready_in_a_row + 1
			if ready_in_a_row >= int(args.get("ready", "1")):
				break
			await RenderingServer.frame_post_draw
		_log("LOADING ends")
		var shown := Time.get_ticks_usec()
		get_viewport().disable_3d = false
		for i in 2:
			await RenderingServer.frame_post_draw
		_log("LOADING %.2f s undrawn, first two frames drawn %.2f s" % [(shown - from) / 1e6, (Time.get_ticks_usec() - shown) / 1e6])
	for i in settle:
		await RenderingServer.frame_post_draw
	var t := Time.get_ticks_usec()
	for i in frames:
		await RenderingServer.frame_post_draw
	_log("quads=%d hidden=%d mean frame %.2f ms over %d" % [quads, hidden, (Time.get_ticks_usec() - t) / 1000.0 / frames, frames])
	var out: String = args.get("out", "refraction_peel.png")
	get_viewport().get_texture().get_image().save_png(out)
	_log("saved %s" % out)
	get_tree().quit()
