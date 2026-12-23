# Mobile smoke (tools/precheck.sh, #613): the precheck draws this scene with the Mobile renderer and with Forward+ on
# lavapipe, fails on any shader or engine error, and compares each Mobile still with the Forward+ one. Each shot turns
# on one group of features over the same lit scene: a sky background (the radiance map and its slice in one pass, #597),
# sun, omni and spot shadows, a decal, a MultiMesh with visibility ranges fading itself (#609), a shader reading
# PREV_TIME (#614), then volumetric fog, 4x MSAA, SSAO and SDFGI. Three more cover what the plain ones can't show:
#   far    a sun whose far cascades are kept every other frame (far_cascades_every_other_frame), on a frame
#          keeping them, without cached shadows
#   mist   a FogVolume with pixel_distance: Forward+ marches it per pixel, Mobile's froxels must draw it whole
#   glass  SSAO with 4x MSAA and a transparent surface, which takes no occlusion from what is behind it
#   screen a transparent disc that refracts the screen texture's mips and darkens with the depth behind it
#   glow   a bright ball, whose glow keeps its size on screen with dynamic resolution
#   fxaa   FXAA
# Dynamic resolution (docs/ideas/mobile-thermal-scaling.md): --part=S draws the render size's part, S of the frame, with
# BERLENGA_DYNRES_FORCE=S set, and --native=S draws buffers of that size; both through GSR 1, and must agree.
# Arguments (after --):
#   --shots=a,b,...  shots to draw (default lit,far,fog,mist,msaa,ssao,glass,screen; sdfgi wants GALLIVM_PERF=nopt on lavapipe)
#   --frames=N       frames per shot before its still (default 24)
#   --out=PREFIX     stills PREFIX_<shot>.png (default user://mobile_smoke)
extends Node3D

var _args := {}
var _env: Environment
var _shots: PackedStringArray
var _shot := -1
var _frame := 0
var _sun: DirectionalLight3D
var _omni: OmniLight3D
var _spot: SpotLight3D
var _mist: FogVolume
var _glass: MeshInstance3D
var _lens: MeshInstance3D
var _lamp: StandardMaterial3D

func _arg(name: String, fallback: String) -> String:
	return _args.get(name, fallback)

func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		var kv := a.trim_prefix("--").split("=", true, 1)
		_args[kv[0]] = kv[1] if kv.size() > 1 else "1"
	_shots = _arg("shots", "lit,far,fog,mist,msaa,ssao,glass,screen").split(",", false)

	var scaled := _arg("part", _arg("native", ""))
	if not scaled.is_empty():
		get_viewport().scaling_3d_mode = Viewport.SCALING_3D_MODE_GSR
		get_viewport().scaling_3d_scale = 1.0 if _args.has("part") else scaled.to_float()
		ProjectSettings.set_setting("rendering/scaling_3d/dynamic_resolution", _args.has("part"))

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

	_sun = DirectionalLight3D.new()
	_sun.rotation_degrees = Vector3(-50, -30, 0)
	_sun.shadow_enabled = true
	add_child(_sun)
	_omni = OmniLight3D.new()
	_omni.position = Vector3(-2.5, 1.5, 1.5)
	_omni.light_color = Color(1.0, 0.6, 0.3)
	_omni.light_energy = 3.0
	_omni.shadow_enabled = true
	add_child(_omni)
	_spot = SpotLight3D.new()
	_spot.position = Vector3(2.5, 3.0, 2.0)
	_spot.rotation_degrees = Vector3(-70, 20, 0)
	_spot.light_color = Color(0.4, 0.7, 1.0)
	_spot.light_energy = 4.0
	_spot.shadow_enabled = true
	add_child(_spot)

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
	_lamp = StandardMaterial3D.new()
	_lamp.emission = Color(1.0, 0.8, 0.5)
	_lamp.emission_energy_multiplier = 6.0
	ball.material_override = _lamp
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

	_add_mist()
	_add_glass()
	_add_lens()
	_next_shot()

func _add_mist() -> void:
	_mist = FogVolume.new()
	_mist.shape = RenderingServer.FOG_VOLUME_SHAPE_BOX
	_mist.size = Vector3(12, 2.4, 6)
	_mist.position = Vector3(0, 0.6, -1.5)
	_mist.pixel_distance = 50.0
	var fm := FogMaterial.new()
	fm.density = 0.8
	fm.edge_fade = 0.3
	_mist.material = fm
	add_child(_mist)

func _add_glass() -> void:
	# A pale disc over the boxes' corners: any occlusion on it is that of the surfaces behind.
	var mat := StandardMaterial3D.new()
	mat.albedo_color = Color(0.9, 0.8, 0.2, 0.9)
	mat.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	_glass = MeshInstance3D.new()
	_glass.mesh = SphereMesh.new()
	_glass.scale = Vector3(1.6, 1.6, 0.05)
	_glass.material_override = mat
	_glass.position = Vector3(-0.9, 1.0, 3.2)
	add_child(_glass)

func _add_lens() -> void:
	var shader := Shader.new()
	shader.code = """shader_type spatial;
render_mode unshaded;
uniform sampler2D screen : hint_screen_texture, filter_linear_mipmap, repeat_disable;
uniform sampler2D depth : hint_depth_texture, filter_nearest;
void fragment() {
	vec2 uv = SCREEN_UV + 0.06 * (UV - 0.5);
	vec4 behind = INV_PROJECTION_MATRIX * vec4(SCREEN_UV * 2.0 - 1.0, texture(depth, SCREEN_UV).r, 1.0);
	float thickness = VERTEX.z - behind.z / behind.w;
	ALBEDO = textureLod(screen, uv, 1.0).rgb * exp(-0.25 * thickness * vec3(1.0, 0.3, 0.2));
	ALPHA = 1.0;
}
"""
	var mat := ShaderMaterial.new()
	mat.shader = shader
	# Wide enough to reach the picture's right and bottom edges, where a lookup could leave the drawn part.
	var quad := QuadMesh.new()
	quad.size = Vector2(6.0, 3.0)
	quad.material = mat
	_lens = MeshInstance3D.new()
	_lens.mesh = quad
	_lens.position = Vector3(3.0, 0.8, 3.0)
	add_child(_lens)

func _next_shot() -> void:
	_shot += 1
	_frame = 0
	if _shot >= _shots.size():
		print("MOBILE_SMOKE done %s" % RenderingServer.get_current_rendering_method())
		get_tree().quit()
		return
	var s := _shots[_shot]
	_env.volumetric_fog_enabled = s in ["fog", "mist"]
	_env.volumetric_fog_density = 0.0 if s == "mist" else 0.03
	# A low sun alone: casters in the near cascades, and the boxes' shadows in the far ones.
	_sun.rotation_degrees.x = -20.0 if s == "far" else -50.0
	_sun.directional_shadow_max_distance = 25.0 if s == "far" else 100.0
	ProjectSettings.set_setting("rendering/lights_and_shadows/mobile/cached_shadows", s != "far")
	_omni.visible = s != "far"
	_spot.visible = s != "far"
	_mist.visible = s == "mist"
	_glass.visible = s == "glass"
	_lens.visible = s == "screen"
	_lamp.emission_enabled = s == "glow"
	_env.glow_blend_mode = Environment.GLOW_BLEND_MODE_ADDITIVE if s == "glow" else Environment.GLOW_BLEND_MODE_SCREEN
	_env.glow_intensity = 2.5 if s == "glow" else 0.3
	_env.background_energy_multiplier = 0.1 if s == "glow" else 1.0
	_sun.visible = s != "glow"
	get_viewport().screen_space_aa = Viewport.SCREEN_SPACE_AA_FXAA if s == "fxaa" else Viewport.SCREEN_SPACE_AA_DISABLED
	_env.ssao_enabled = s in ["ssao", "glass"]
	_env.sdfgi_enabled = s == "sdfgi"
	get_viewport().msaa_3d = Viewport.MSAA_4X if s in ["msaa", "glass"] else Viewport.MSAA_DISABLED

func _process(_delta: float) -> void:
	if _shot < 0 or _shot >= _shots.size():
		return
	_frame += 1
	if _frame < int(_arg("frames", "24")):
		return
	# The still is of the frame before this one: an odd one, which keeps the far cascades of the frame before it.
	if Engine.get_frames_drawn() % 2 == 1:
		return
	var path := "%s_%s.png" % [_arg("out", "user://mobile_smoke"), _shots[_shot]]
	get_viewport().get_texture().get_image().save_png(path)
	print("MOBILE_SMOKE shot %s %s" % [_shots[_shot], path])
	_next_shot()
