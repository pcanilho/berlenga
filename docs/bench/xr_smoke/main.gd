# XR smoke (tools/precheck.sh): a stereo multiview frame through the Native mobile XR interface (no headset needed),
# with the passes a multiview frame takes: the scene's render pass set (texture arrays), clustered lights with an omni
# shadow, the tonemapper (glow off, then on) and the final blit of a layered target. Any uniform set or texture type
# error in the log fails the smoke. Arguments (after --):
#   --frames=N     frames per shot (default 8)
#   --out=PREFIX   stills PREFIX_noglow.png and PREFIX_glow.png (default user://xr_smoke)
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

func _run() -> void:
	await _shot("noglow")
	_env.glow_enabled = true
	await _shot("glow")
	print("XR_SMOKE done")
	get_tree().quit()
