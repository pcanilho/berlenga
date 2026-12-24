# XR smoke (tools/precheck.sh): a stereo multiview frame through the Native mobile XR interface (no headset needed),
# with the passes a multiview frame takes: the scene's render pass set (texture arrays), clustered lights with an omni
# shadow, the tonemapper (glow off, then on), SSAO, volumetric fog, a material that reads the screen and depth textures,
# two MultiMeshes culled and faded per record (Mobile), and the final blit of a layered target. Run it with --rendering-method forward_plus and mobile. Any uniform set or texture type
# error in the log fails the smoke. Arguments (after --):
#   --frames=N     frames per shot (default 8)
#   --out=PREFIX   stills PREFIX_<shot>.png, shots noglow glow ssao fog glass (default user://xr_smoke)
extends Node3D

var _args := {}
var _env: Environment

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
	get_viewport().use_xr = true

	var origin := XROrigin3D.new()
	origin.position = Vector3(0, 1.6, 4)
	var eye := XRCamera3D.new()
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

func _shot(name: String) -> void:
	for f in int(_arg("frames", "8")):
		await get_tree().process_frame
	await RenderingServer.frame_post_draw
	var path := _arg("out", "user://xr_smoke") + "_" + name + ".png"
	get_viewport().get_texture().get_image().save_png(path)
	print("XR_SMOKE still %s" % path)

# A transparent card that reads the screen and the depth behind it, which are texture arrays in a multiview frame.
func _add_glass() -> void:
	var shader := Shader.new()
	shader.code = """shader_type spatial;
render_mode unshaded;
uniform sampler2D screen : hint_screen_texture, filter_linear;
uniform sampler2D depth : hint_depth_texture, filter_nearest;
void fragment() {
	float z = texture(depth, SCREEN_UV).r;
	ALBEDO = texture(screen, SCREEN_UV).rgb * vec3(0.5, 1.0, 0.6) + vec3(z * 0.5, 0.0, 0.0);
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

func _run() -> void:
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
	print("XR_SMOKE done")
	get_tree().quit()
