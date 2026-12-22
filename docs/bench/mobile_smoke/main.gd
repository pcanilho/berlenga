# Mobile smoke (tools/precheck.sh, #613): the precheck draws this scene with the Mobile renderer and with Forward+ on
# lavapipe, fails on any shader or engine error, and compares each Mobile still with the Forward+ one. Each shot turns
# on one group of features over the same lit scene: a sky background (the radiance map and its slice in one pass, #597),
# sun, omni and spot shadows, a decal, a MultiMesh with visibility ranges fading itself (#609), a shader reading
# PREV_TIME (#614), then volumetric fog, 4x MSAA, SSAO and SDFGI. Arguments (after --):
#   --shots=a,b,...  shots to draw (default lit,fog,msaa,ssao; sdfgi wants GALLIVM_PERF=nopt on lavapipe)
#   --frames=N       frames per shot before its still (default 24)
#   --out=PREFIX     stills PREFIX_<shot>.png (default user://mobile_smoke)
extends Node3D

var _args := {}
var _env: Environment
var _shots: PackedStringArray
var _shot := -1
var _frame := 0

func _arg(name: String, fallback: String) -> String:
	return _args.get(name, fallback)

func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		var kv := a.trim_prefix("--").split("=", true, 1)
		_args[kv[0]] = kv[1] if kv.size() > 1 else "1"
	_shots = _arg("shots", "lit,fog,msaa,ssao").split(",", false)

	var cam := Camera3D.new()
	cam.position = Vector3(0, 2.0, 5.5)
	add_child(cam)
	cam.look_at(Vector3(0, 0.6, -1.0))

	_env = Environment.new()
	_env.background_mode = Environment.BG_SKY
	var sky := Sky.new()
	sky.sky_material = ProceduralSkyMaterial.new()
	_env.sky = sky
	_env.ambient_light_source = Environment.AMBIENT_SOURCE_SKY
	_env.tonemap_mode = Environment.TONE_MAPPER_FILMIC
	_env.glow_enabled = true
	var we := WorldEnvironment.new()
	we.environment = _env
	add_child(we)

	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-50, -30, 0)
	sun.shadow_enabled = true
	add_child(sun)
	var omni := OmniLight3D.new()
	omni.position = Vector3(-2.5, 1.5, 1.5)
	omni.light_color = Color(1.0, 0.6, 0.3)
	omni.light_energy = 3.0
	omni.shadow_enabled = true
	add_child(omni)
	var spot := SpotLight3D.new()
	spot.position = Vector3(2.5, 3.0, 2.0)
	spot.rotation_degrees = Vector3(-70, 20, 0)
	spot.light_color = Color(0.4, 0.7, 1.0)
	spot.light_energy = 4.0
	spot.shadow_enabled = true
	add_child(spot)

	var ground := MeshInstance3D.new()
	var pm := PlaneMesh.new()
	pm.size = Vector2(30, 30)
	ground.mesh = pm
	add_child(ground)
	for i in 5:
		var box := MeshInstance3D.new()
		box.mesh = BoxMesh.new()
		box.position = Vector3(-3.0 + 1.5 * i, 0.5, -float(i % 3))
		add_child(box)
	var ball := MeshInstance3D.new()
	ball.mesh = SphereMesh.new()
	ball.position = Vector3(0, 1.0, 1.5)
	add_child(ball)

	# A vertex() that reads PREV_TIME, as the grass and plant shaders do (failed to compile on Mobile before #614).
	var sh := Shader.new()
	sh.code = "shader_type spatial;\nvoid vertex() { VERTEX.x += 0.05 * sin(TIME) - 0.05 * sin(PREV_TIME); }\nvoid fragment() { ALBEDO = vec3(0.3, 0.6, 0.25); }\n"
	var sm := ShaderMaterial.new()
	sm.shader = sh
	var swaying := MeshInstance3D.new()
	swaying.mesh = CylinderMesh.new()
	swaying.material_override = sm
	swaying.position = Vector3(2.0, 1.0, 1.0)
	add_child(swaying)

	# A decal with a generated texture (no image files in the repository).
	var img := Image.create(64, 64, false, Image.FORMAT_RGBA8)
	for y in 64:
		for x in 64:
			var on := ((x / 8) + (y / 8)) % 2 == 0
			img.set_pixel(x, y, Color(0.9, 0.1, 0.1, 1.0) if on else Color(0, 0, 0, 0))
	var decal := Decal.new()
	decal.texture_albedo = ImageTexture.create_from_image(img)
	decal.size = Vector3(2, 1, 2)
	decal.position = Vector3(-1.5, 0.0, 2.0)
	add_child(decal)

	# 100 boxes in two MultiMeshes meeting at 20 m and fading themselves (64 records or more: #609's widened ranges).
	for half in 2:
		var mm := MultiMesh.new()
		mm.transform_format = MultiMesh.TRANSFORM_3D
		var bm := BoxMesh.new()
		bm.size = Vector3(0.3, 0.3, 0.3) * (1.0 + half)
		mm.mesh = bm
		mm.instance_count = 100
		for i in 100:
			mm.set_instance_transform(i, Transform3D(Basis(), Vector3((i % 10) * 0.8 - 4.0, 0.15, -6.0 - (i / 10) * 0.8)))
		var mmi := MultiMeshInstance3D.new()
		mmi.multimesh = mm
		mmi.visibility_range_begin = 0.0 if half == 0 else 20.0
		mmi.visibility_range_end = 20.0 if half == 0 else 0.0
		mmi.visibility_range_begin_margin = 2.0
		mmi.visibility_range_end_margin = 2.0
		mmi.visibility_range_fade_mode = GeometryInstance3D.VISIBILITY_RANGE_FADE_SELF
		add_child(mmi)

	_next_shot()

func _next_shot() -> void:
	_shot += 1
	_frame = 0
	if _shot >= _shots.size():
		print("MOBILE_SMOKE done %s" % RenderingServer.get_current_rendering_method())
		get_tree().quit()
		return
	var s := _shots[_shot]
	_env.volumetric_fog_enabled = s == "fog"
	_env.volumetric_fog_density = 0.03
	_env.ssao_enabled = s == "ssao"
	_env.sdfgi_enabled = s == "sdfgi"
	get_viewport().msaa_3d = Viewport.MSAA_4X if s == "msaa" else Viewport.MSAA_DISABLED

func _process(_delta: float) -> void:
	if _shot < 0 or _shot >= _shots.size():
		return
	_frame += 1
	if _frame < int(_arg("frames", "24")):
		return
	var path := "%s_%s.png" % [_arg("out", "user://mobile_smoke"), _shots[_shot]]
	get_viewport().get_texture().get_image().save_png(path)
	print("MOBILE_SMOKE shot %s %s" % [_shots[_shot], path])
	_next_shot()
