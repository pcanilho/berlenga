# XR smoke (tools/precheck.sh): a stereo multiview frame through the Native mobile XR interface (no headset needed),
# with the passes a multiview frame takes: the scene's render pass set (texture arrays), clustered lights with an omni
# shadow, the tonemapper (glow off, then on), SSAO, volumetric fog, a material that reads the screen and depth textures,
# two MultiMeshes culled and faded per record, the near one's posts with three arms each as mesh parts (ArrayMesh.parts), and the final blit of a layered target. Run it with --rendering-method forward_plus and mobile. Any uniform set or texture type
# error in the log fails the smoke. Arguments (after --):
#   --frames=N     frames per shot (default 8)
#   --out=PREFIX   stills PREFIX_<shot>.png, shots noglow glow ssao fog glass smaa dof skin (default user://xr_smoke)
# Dynamic resolution (Mobile): --part=S draws the render size's part of each view, S of it, with BERLENGA_DYNRES_FORCE=S
# set; --native=S is what it must agree with (tools/mobile_smoke_compare.py). Without an upscaler the part is what the
# headset shows, and the still is cut to it: run --native=S in a window S times the size, whose views are that size. With
# --gsr both go through GSR 1, in windows of one size. Take 320x176 for S = 0.75, so that no size is rounded.
#   --only=SHOT    just that shot: glass, or water (not in a full run: its shader takes a CPU device minutes)
#   --window=PATH  the last shot's window too, both eyes side by side (X11 with ImageMagick)
extends Node3D

var _args := {}
var _env: Environment
var _eye: XRCamera3D
var _attributes: CameraAttributesPractical

func _arg(name: String, fallback: String) -> String:
	return _args.get(name, fallback)

func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		var kv := a.trim_prefix("--").split("=", true, 1)
		_args[kv[0]] = kv[1] if kv.size() > 1 else "1"
	var xr := XRServer.find_interface("Native mobile")
	if xr == null or not xr.initialize():
		print("XR_SMOKE FAIL no Native mobile interface")
		get_tree().quit(1)
		return
	if _args.has("gsr"):
		get_viewport().scaling_3d_mode = Viewport.SCALING_3D_MODE_GSR
	if _args.has("part"):
		ProjectSettings.set_setting("rendering/scaling_3d/dynamic_resolution", true)
	elif _args.has("native") and _args.has("gsr"):
		get_viewport().scaling_3d_scale = _args["native"].to_float()
	get_viewport().use_xr = true

	var origin := XROrigin3D.new()
	origin.position = Vector3(0, 1.6, 4)
	var eye := XRCamera3D.new()
	_attributes = CameraAttributesPractical.new()
	_attributes.dof_blur_amount = 0.15 * _arg("native", "1").to_float() # Its reach is in pixels of the buffers.
	_attributes.dof_blur_far_distance = 4.0
	_attributes.dof_blur_far_transition = 2.0
	_eye = eye
	origin.add_child(eye)
	add_child(origin)

	var ground := MeshInstance3D.new()
	var pm := PlaneMesh.new()
	pm.size = Vector2(20, 20)
	ground.mesh = pm
	add_child(ground)
	for i in 5:
		var box := MeshInstance3D.new()
		box.mesh = BoxMesh.new()
		box.position = Vector3(-2.0 + i, 0.5, -float(i))
		add_child(box)
	# 400 posts in two MultiMeshes meeting at 9 m, most of them out of view: culled and faded per record.
	for half in 2:
		var post := BoxMesh.new()
		post.size = Vector3(0.12, 0.8 if half == 0 else 0.4, 0.12)
		var mm := MultiMesh.new()
		mm.transform_format = MultiMesh.TRANSFORM_3D
		mm.mesh = post
		if half == 0:
			var arm := BoxMesh.new()
			arm.size = Vector3(0.4, 0.04, 0.04)
			var arms := MultiMesh.new()
			arms.transform_format = MultiMesh.TRANSFORM_3D
			arms.mesh = arm
			arms.instance_count = 3
			for i in 3:
				arms.set_instance_transform(i, Transform3D(Basis(Vector3.UP, i * 1.0), Vector3(0.0, 0.2 * i, 0.0)))
			var armed := ArrayMesh.new()
			armed.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, post.get_mesh_arrays())
			armed.parts = [arms]
			mm.mesh = armed
		mm.instance_count = 400
		for i in 400:
			mm.set_instance_transform(i, Transform3D(Basis(), Vector3((i % 20) - 9.5, post.size.y * 0.5, float(i / 20) - 9.5)))
		var posts := MultiMeshInstance3D.new()
		posts.multimesh = mm
		posts.visibility_range_begin = 0.0 if half == 0 else 9.0
		posts.visibility_range_end = 9.0 if half == 0 else 0.0
		posts.visibility_range_begin_margin = 1.0
		posts.visibility_range_end_margin = 1.0
		posts.visibility_range_fade_mode = GeometryInstance3D.VISIBILITY_RANGE_FADE_SELF
		add_child(posts)
	var omni := OmniLight3D.new()
	omni.position = Vector3(0, 2.5, 0)
	omni.omni_range = 12.0
	omni.shadow_enabled = true
	add_child(omni)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-40, 30, 0)
	sun.shadow_enabled = true
	add_child(sun)

	_env = Environment.new()
	_env.background_mode = Environment.BG_COLOR
	_env.background_color = Color(0.4, 0.5, 0.7)
	_env.tonemap_mode = Environment.TONE_MAPPER_FILMIC
	var we := WorldEnvironment.new()
	we.environment = _env
	add_child(we)
	_run.call_deferred()

# Until the pipelines of what was just added or changed are made: Mobile draws a view as it was till then, without the
# light under skin for example. A minute at most.
func _pipelines_made() -> void:
	var clear := 0
	var until := Time.get_ticks_msec() + 60000
	while clear < 4 and Time.get_ticks_msec() < until:
		await RenderingServer.frame_post_draw
		clear = 0 if RenderingServer.get_rendering_not_ready_reasons() & RenderingServer.RENDERING_NOT_READY_PIPELINE_COMPILATION else clear + 1

func _shot(name: String) -> void:
	await _pipelines_made()
	for f in int(_arg("frames", "8")):
		await get_tree().process_frame
	await RenderingServer.frame_post_draw
	var path := _arg("out", "user://xr_smoke") + "_" + name + ".png"
	var image := get_viewport().get_texture().get_image()
	if _args.has("part") and not _args.has("gsr"):
		image = image.get_region(Rect2i(Vector2i.ZERO, Vector2i(Vector2(image.get_size()) * _args["part"].to_float())))
	image.save_png(path)
	print("XR_SMOKE still %s" % path)
	# Glow and SSAO on Compatibility each left both eyes black with no error in the log.
	if image.get_pixelv(image.get_size() / 4).get_luminance() < 0.05:
		print("XR_SMOKE FAIL the sky is black in %s" % name)
	if name == "glass":
		# The card at the view's middle shows what is behind it, tinted green. It was black on Compatibility.
		var seen := image.get_pixelv(image.get_size() * Vector2i(50, 72) / 100)
		if seen.g < 0.2 or seen.g < seen.r * 1.1:
			print("XR_SMOKE FAIL the glass card doesn't show the screen: %s" % seen)

# A transparent card that reads the screen and the depth behind it, which are texture arrays in a multiview frame, in a
# function of its own.
func _add_glass() -> void:
	var shader := Shader.new()
	shader.code = """shader_type spatial;
render_mode unshaded;
uniform sampler2D screen : hint_screen_texture, filter_linear;
uniform sampler2D depth : hint_depth_texture, filter_nearest;
vec3 tint(sampler2D from, highp sampler2D at, vec2 uv) {
	float z = texture(at, uv).r;
	return texture(from, uv).rgb * vec3(0.5, 1.0, 0.6) + vec3(z * 0.5, 0.0, 0.0);
}
void fragment() {
	ALBEDO = tint(screen, depth, SCREEN_UV);
	ALPHA = 1.0;
}
"""
	var mat := ShaderMaterial.new()
	mat.shader = shader
	var quad := QuadMesh.new()
	quad.size = Vector2(1.5, 1.5)
	quad.material = mat
	var card := MeshInstance3D.new()
	card.mesh = quad
	card.position = Vector3(0, 1.2, 1.5)
	add_child(card)

# A chequered ball whose light spreads under its surface (subsurface scattering).
func _add_skin() -> void:
	var checks := Image.create(16, 8, false, Image.FORMAT_RGB8)
	for i in 128:
		checks.set_pixel(i % 16, i / 16, Color(0.9, 0.7, 0.6) if (i + i / 16) % 2 == 0 else Color(0.3, 0.05, 0.05))
	var mat := StandardMaterial3D.new()
	mat.albedo_texture = ImageTexture.create_from_image(checks)
	mat.texture_filter = BaseMaterial3D.TEXTURE_FILTER_NEAREST
	mat.subsurf_scatter_enabled = true
	mat.subsurf_scatter_strength = 1.0
	var ball := MeshInstance3D.new()
	ball.mesh = SphereMesh.new()
	ball.material_override = mat
	ball.position = Vector3(-0.8, 1.4, 2.2)
	add_child(ball)

# A pool over the ground, between the boxes.
func _add_water() -> bool:
	if not ClassDB.class_exists("PhysXWaterSurface3D"):
		return false
	var water: Node3D = ClassDB.instantiate("PhysXWaterSurface3D")
	water.set("domain_size", Vector2(20, 20))
	water.set("grid_resolution", 64)
	water.set("ocean_grid_resolution", 64)
	water.set("wind_speed", 4.0)
	water.position.y = 0.4
	add_child(water)
	return true

func _save_window() -> void:
	if _args.has("window"):
		OS.execute("import", ["-window", "root", _args["window"]])

func _run() -> void:
	if _args.has("only"):
		var known := true
		match _args["only"]:
			"water":
				known = _add_water()
			"glass":
				_add_glass()
		if known:
			await _shot(_args["only"])
			_save_window()
		print("XR_SMOKE done")
		get_tree().quit()
		return
	await _shot("noglow")
	_env.glow_enabled = true
	await _shot("glow")
	_env.glow_enabled = false
	_env.ssao_enabled = true
	await _shot("ssao")
	_env.volumetric_fog_enabled = true
	_env.volumetric_fog_density = 0.06
	await _shot("fog")
	_env.volumetric_fog_enabled = false
	_env.ssao_enabled = false
	_add_glass()
	await _shot("glass")
	get_viewport().screen_space_aa = Viewport.SCREEN_SPACE_AA_SMAA
	await _shot("smaa")
	get_viewport().screen_space_aa = Viewport.SCREEN_SPACE_AA_DISABLED
	_attributes.dof_blur_far_enabled = true
	_eye.attributes = _attributes
	await _shot("dof")
	_attributes.dof_blur_far_enabled = false
	_add_skin()
	get_viewport().mesh_lod_threshold = 0.0 # The ball's lighter levels are built in the background, some launches later.
	await _shot("skin")

	_save_window()
	print("XR_SMOKE done")
	get_tree().quit()
