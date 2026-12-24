# Mobile smoke (tools/precheck.sh, #613): the precheck draws this scene with the Mobile renderer and with Forward+ on
# lavapipe, fails on any shader or engine error, and compares each Mobile still with the Forward+ one. Each shot turns
# on one group of features over the same lit scene: a sky background (the radiance map and its slice in one pass, #597),
# sun, omni and spot shadows, a decal, a MultiMesh with visibility ranges fading itself (#609), a shader reading
# PREV_TIME (#614), then volumetric fog, 4x MSAA, SSAO and SDFGI. Three more cover what the plain ones can't show:
#   far    a sun whose far cascades are kept every other frame (far_cascades_every_other_frame), on a frame
#          keeping them, without cached shadows
#   mist   a FogVolume with pixel_distance: Forward+ marches it per pixel, Mobile's froxels must draw it whole
#   glass  SSAO with 4x MSAA and a transparent surface, which takes no occlusion from what is behind it
#   screen a transparent pane that refracts the screen texture's mips and darkens with the depth behind it, and a small
#          copy of the screen read in vertex()
#   glow   a bright ball, whose glow keeps its size on screen with dynamic resolution
#   fxaa   FXAA
#   smaa   SMAA
#   dof    near and far blur
#   effect a compositor effect that draws over the picture and reads the depth (part_effect.gd), and says it supports
#          dynamic resolution; with --undeclared it doesn't say so, and the frame must be held at the full size
#   cutout SSAO with a surface that cuts itself by SCREEN_UV, and a box that writes the stencil behind another: the
#          depth prepass before the AO must cut the first the same, and write no stencil where the box is hidden (a
#          disc drawn over everything shows where the stencil is written)
#   hole   the camera cut-out (camera_cutout global), opened half way: the Mobile renderer compiles its discard out of the
#          draws it cannot reach, and must have it in the frame it opens
#   fading a MultiMesh whose boxes fade out from 2 m to 12 m, and a floor drawn after them: the pixels a fade leaves out
#          must not write the depth, or the floor behind them is lost
#   skin   a chequered box whose light spreads under its surface (subsurface scattering), across the picture's right edge
#   wire   SSAO in the wireframe debug view
#   ranges a MultiMesh ending at 12 m, whose lamps' and sun's shadow layers are kept while the camera is 14 m further
#          off, then the camera comes to it: the kept layers must not lack what was out of range from there
#   formsnear, formsfar  a plant's near form, ending at 12 m, and its far form, beginning there, at the same places: the
#          camera jumps to them, or away, once the lamps' shadow layers are kept, and only the form in range may cast,
#          while a second camera at the other place draws the same lamps.
#          near and farform are the pictures to match: the one form, without a range
#   skyfog, skygi  volumetric fog, and SDFGI, lit by the sky alone
#   lens   a wide physical lens' falloff toward the corners (natural_vignetting), night the eye's loss of colour in dim
#          light (night_vision), through FXAA, whose edges read the picture a second time
#   canvas the 3D scene over a 2D background (BG_CANVAS)
#   layer  a sky shader whose half resolution pass writes an alpha, as clouds write their opacity
#   smoke  the smoke shadow of particles in world coordinates, away from the origin; smokelocal the same particles in
#          the emitter's, which must cast the same shadow
# The log says how many pipelines were compiled at draw time in the ssao shot, where a new material arrives half way,
# and in the ranges shot while the lights' first kept shadow layers are drawn; both must be 0.
# Dynamic resolution (docs/ideas/mobile-thermal-scaling.md): --part=S draws the render size's part, S of the frame, with
# BERLENGA_DYNRES_FORCE=S set, and --native=S draws buffers of that size; both through GSR 1, and must agree.
# Arguments (after --):
#   --shots=a,b,...  shots to draw (default lit,far,fog,mist,msaa,ssao,glass,screen; sdfgi wants GALLIVM_PERF=nopt on lavapipe)
#   --frames=N       frames per shot before its still (default 24)
#   --uncached       the lights keep no still part of their shadows (mobile/cached_shadows off), and nothing moves
#   --out=PREFIX     stills PREFIX_<shot>.png (default user://mobile_smoke)
#   --measure        PREFIX_report.json: times, draws, triangles and memory of each shot over the second half of its
#                    frames, every shot between two plain ones (lit), so that heat does not count as a shot's cost.
#                    With what each speed-up did (docs/ideas/perf-feature-audit.md), also as a PERF_FEATURES line a shot
#   --times=N        with --measure, once the stills are drawn: every shot again between two plain ones, N frames each and
#                    without a still, whose times are steady enough to compare on a phone (rows marked timed)
#   --heat=SECONDS   then the costly shot below for that long, one line of the report every 10 s
#   --hints=SECONDS  then a plain shot, the costly one and that under dynamic resolution towards 30 fps (rows hints_lit,
#                    hints_heat, hints_heat_scaled), each on, off, off, on for that long with Android's performance hints
#                    (rows' hints), the first quarter of each not counted
# tools/phone_test.sh exports this scene to a phone or an emulator and reads both back.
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
var _cam: Camera3D
var _eye := CameraAttributesPractical.new()
var _cut: Node3D
var _ranged: MultiMeshInstance3D
var _fading: Node3D
var _skin: MeshInstance3D
var _near_form: MultiMeshInstance3D
var _far_form: MultiMeshInstance3D
var _second_view: SubViewport
var _smoke: GPUParticles3D
var _smoke_local: GPUParticles3D
var _late_from := -1
var _measured: Array[Dictionary] = []
var _sample := {}
var _features_start := {}
var _heat_from := 0
var _hints := true
var _timed_from := -1 # The first of --times' shots, which only measure.
var _attributes: CameraAttributesPractical
var _compositor: Compositor
var _backdrop: CanvasLayer
var _plain_sky := ProceduralSkyMaterial.new()
var _layer_sky := ShaderMaterial.new()

func _arg(name: String, fallback: String) -> String:
	return _args.get(name, fallback)

func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		var kv := a.trim_prefix("--").split("=", true, 1)
		_args[kv[0]] = kv[1] if kv.size() > 1 else "1"
	_shots = _arg("shots", "lit,far,fog,mist,msaa,ssao,glass,screen").split(",", false)
	if _args.has("measure"):
		var between := PackedStringArray()
		for s in _shots:
			if s != "lit":
				between.append_array(["lit", s])
		between.append("lit")
		_shots = between
		if _args.has("times"):
			_timed_from = _shots.size()
			_shots.append_array(between)
		RenderingServer.viewport_set_measure_render_time(get_viewport().get_viewport_rid(), true)
	if _args.has("heat"):
		_shots.append("heat")
	if _args.has("hints"):
		_shots.append_array(["hints_lit", "hints_lit", "hints_lit", "hints_lit", "hints_heat", "hints_heat", "hints_heat", "hints_heat",
				"hints_heat_scaled", "hints_heat_scaled", "hints_heat_scaled", "hints_heat_scaled"])

	var scaled := _arg("part", _arg("native", ""))
	if not scaled.is_empty():
		get_viewport().scaling_3d_mode = Viewport.SCALING_3D_MODE_GSR
		get_viewport().scaling_3d_scale = 1.0 if _args.has("part") else scaled.to_float()
		ProjectSettings.set_setting("rendering/scaling_3d/dynamic_resolution", _args.has("part"))

	if "wire" in _shots:
		RenderingServer.set_debug_generate_wireframes(true) # Before any mesh is made.
	_cam = Camera3D.new()
	add_child(_cam)
	# (The blur's reach is in pixels of the buffers, which --native makes smaller, where a part keeps it on screen.)
	_attributes = CameraAttributesPractical.new()
	_attributes.dof_blur_amount = 0.15 * (scaled.to_float() if _args.has("native") else 1.0)
	_attributes.dof_blur_near_distance = 4.0
	_attributes.dof_blur_near_transition = 1.0
	_attributes.dof_blur_far_distance = 7.0
	_attributes.dof_blur_far_transition = 2.0
	if "effect" in _shots: # (an engine from before dynamic resolution's effects can't load the script)
		var effect: CompositorEffect = load("res://part_effect.gd").new()
		effect.set("supports_dynamic_resolution", not _args.has("undeclared"))
		_compositor = Compositor.new()
		_compositor.compositor_effects = [effect]
	for quadrant in 4: # One size, so a lamp keeps its map (and its kept layer) when the camera moves.
		get_viewport().set_positional_shadow_atlas_quadrant_subdiv(quadrant, Viewport.SHADOW_ATLAS_QUADRANT_SUBDIV_4)

	_env = Environment.new()
	_env.background_mode = Environment.BG_SKY
	var sky := Sky.new()
	sky.sky_material = _plain_sky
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

	var checks := Image.create(8, 8, false, Image.FORMAT_RGB8)
	for i in 64:
		checks.set_pixel(i % 8, i / 8, Color(0.9, 0.7, 0.6) if (i + i / 8) % 2 == 0 else Color(0.3, 0.05, 0.05))
	var skin := StandardMaterial3D.new()
	skin.albedo_texture = ImageTexture.create_from_image(checks)
	skin.texture_filter = BaseMaterial3D.TEXTURE_FILTER_NEAREST
	skin.roughness = 0.4
	skin.subsurf_scatter_enabled = true
	skin.subsurf_scatter_strength = 1.0
	_skin = MeshInstance3D.new()
	_skin.mesh = BoxMesh.new()
	_skin.mesh.size = Vector3(4.0, 1.6, 1.0)
	_skin.material_override = skin
	_skin.position = Vector3(3.0, 1.2, 2.2)
	add_child(_skin)

	# A vertex() that reads PREV_TIME, as the grass and plant shaders do (failed to compile on Mobile before #614).
	var sh := Shader.new()
	sh.code = "shader_type spatial;\nvoid vertex() { VERTEX.x += 0.05 * sin(TIME) - 0.05 * sin(PREV_TIME); }\nvoid fragment() { ALBEDO = vec3(0.3, 0.6, 0.25); }\n"
	var sm := ShaderMaterial.new()
	sm.shader = sh
	var swaying := MeshInstance3D.new()
	swaying.mesh = CylinderMesh.new()
	swaying.material_override = sm
	swaying.position = Vector3(2.0, 1.0, 1.0)
	swaying.visible = not _args.has("uncached") # it has the lamps draw their shadows again every frame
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

	if "mist" in _shots: # Compatibility has no fog volumes and says so with an error.
		_add_mist()
	_add_glass()
	_add_lens()
	_add_cutout()
	_add_ranged()
	_add_fading()
	_near_form = _add_form(Vector3(0.2, 1.0, 0.2))
	_far_form = _add_form(Vector3(0.45, 0.6, 0.45))
	# A second camera, far off when the first is close and close when it is far: the lamps keep one layer for both.
	_second_view = SubViewport.new()
	_second_view.size = Vector2i(64, 36)
	_second_view.add_child(Camera3D.new())
	add_child(_second_view)
	_add_backgrounds()
	_smoke = _add_smoke(false)
	_smoke_local = _add_smoke(true)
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

func _add_backgrounds() -> void:
	_backdrop = CanvasLayer.new()
	_backdrop.layer = -1
	var gradient := TextureRect.new()
	var fill := GradientTexture2D.new()
	fill.gradient = Gradient.new()
	fill.gradient.colors = PackedColorArray([Color(0.2, 0.3, 0.6), Color(1.0, 0.8, 0.5)])
	gradient.texture = fill
	gradient.set_anchors_preset(Control.PRESET_FULL_RECT)
	_backdrop.add_child(gradient)
	add_child(_backdrop)
	var sh := Shader.new()
	# (a third: one of the four alphas that two bits hold)
	sh.code = """shader_type sky;
render_mode use_half_res_pass;
void sky() {
	if (AT_HALF_RES_PASS) {
		COLOR = vec3(0.9, 0.85, 0.8);
		ALPHA = 1.0 / 3.0;
	} else {
		COLOR = mix(vec3(0.1, 0.2, 0.6), HALF_RES_COLOR.rgb, HALF_RES_COLOR.a);
	}
}
"""
	_layer_sky.shader = sh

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
	# A small copy of the screen, read once per vertex.
	var per_vertex := Shader.new()
	per_vertex.code = """shader_type spatial;
render_mode unshaded;
uniform sampler2D screen : hint_screen_texture, filter_linear_mipmap, repeat_disable;
uniform sampler2D depth : hint_depth_texture, filter_nearest, repeat_disable;
varying vec3 seen;
void vertex() { seen = textureLod(screen, UV, 2.0).rgb * (textureLod(depth, UV, 0.0).r > 0.0 ? 1.0 : 0.5); }
void fragment() { ALBEDO = seen; ALPHA = 1.0; }
"""
	var copy_material := ShaderMaterial.new()
	copy_material.shader = per_vertex
	var copy := QuadMesh.new()
	copy.size = Vector2(2.4, 1.35)
	copy.subdivide_width = 31
	copy.subdivide_depth = 17
	copy.material = copy_material
	var copy_node := MeshInstance3D.new()
	copy_node.mesh = copy
	copy_node.position = Vector3(-4.6, 0.6, 0.0)
	_lens.add_child(copy_node)

func _add_cutout() -> void:
	_cut = Node3D.new()
	add_child(_cut)
	# [shader, position, scale, render priority]: the writer draws first and is then hidden behind the next box
	# (a stencil one too: those are sorted after the others).
	var parts := [
		["shader_type spatial;\nvoid fragment() { ALBEDO = vec3(0.8, 0.5, 0.2); if (fract((SCREEN_UV.x + SCREEN_UV.y) * 12.0) < 0.5) discard; }\n", Vector3(-1.0, 0.9, 2.6), Vector3(1.6, 1.8, 0.4), 0],
		["shader_type spatial;\nstencil_mode write, 1;\nvoid fragment() { ALBEDO = vec3(0.2, 0.4, 0.9); }\n", Vector3(1.2, 0.9, 2.0), Vector3(1.0, 1.8, 0.4), -1],
		["shader_type spatial;\nstencil_mode write_depth_fail, 2;\nvoid fragment() { ALBEDO = vec3(0.7); }\n", Vector3(1.2, 0.5, 2.6), Vector3(1.6, 1.0, 0.4), 0],
		["shader_type spatial;\nrender_mode unshaded, depth_test_disabled;\nstencil_mode read, compare_equal, 1;\nvoid fragment() { ALBEDO = vec3(1.0, 0.0, 1.0); ALPHA = 0.9; }\n", Vector3(1.1, 0.8, 3.2), Vector3(1.4, 1.4, 0.05), 1],
	]
	for part in parts:
		var sh := Shader.new()
		sh.code = part[0]
		var mat := ShaderMaterial.new()
		mat.shader = sh
		mat.render_priority = part[3]
		var box := MeshInstance3D.new()
		box.mesh = BoxMesh.new()
		box.scale = part[2]
		box.material_override = mat
		box.position = part[1]
		_cut.add_child(box)

func _add_ranged() -> void:
	var mm := MultiMesh.new()
	mm.transform_format = MultiMesh.TRANSFORM_3D
	var bm := BoxMesh.new()
	bm.size = Vector3(0.3, 1.2, 0.3)
	mm.mesh = bm
	mm.instance_count = 400
	for i in 400:
		mm.set_instance_transform(i, Transform3D(Basis(), Vector3((i % 20) * 1.4 - 13.3, 0.6, 4.0 - (i / 20) * 1.8)))
	_ranged = MultiMeshInstance3D.new()
	_ranged.multimesh = mm
	_ranged.visibility_range_end = 12.0
	_ranged.visibility_range_end_margin = 1.0
	_ranged.visibility_range_fade_mode = GeometryInstance3D.VISIBILITY_RANGE_FADE_SELF
	add_child(_ranged)

func _add_fading() -> void:
	_fading = Node3D.new()
	var boxes := _ranged.duplicate() as MultiMeshInstance3D
	boxes.visibility_range_end_margin = 10.0
	boxes.visible = true
	_fading.add_child(boxes)
	var floor_material := StandardMaterial3D.new()
	floor_material.albedo_color = Color(0.9, 0.5, 0.1)
	floor_material.render_priority = 1
	var plane := PlaneMesh.new()
	plane.size = Vector2(30, 24)
	plane.material = floor_material
	var late_floor := MeshInstance3D.new()
	late_floor.mesh = plane
	late_floor.position = Vector3(0, 0.02, -6)
	_fading.add_child(late_floor)
	add_child(_fading)

# One of a plant's two forms, at the same places round the lamps.
func _add_form(size: Vector3) -> MultiMeshInstance3D:
	var mm := MultiMesh.new()
	mm.transform_format = MultiMesh.TRANSFORM_3D
	var bm := BoxMesh.new()
	bm.size = size
	mm.mesh = bm
	mm.instance_count = 80
	for i in 80:
		mm.set_instance_transform(i, Transform3D(Basis(), Vector3((i % 10) * 0.7 - 3.15, size.y * 0.5, 2.6 - (i / 10) * 0.6)))
	var mi := MultiMeshInstance3D.new()
	mi.multimesh = mm
	mi.visibility_range_fade_mode = GeometryInstance3D.VISIBILITY_RANGE_FADE_SELF
	add_child(mi)
	return mi

func _add_smoke(local: bool) -> GPUParticles3D:
	# A still cloud: every particle born at once, never moving, so both emitters hold the same one.
	var ppm := ParticleProcessMaterial.new()
	ppm.gravity = Vector3.ZERO
	ppm.emission_shape = ParticleProcessMaterial.EMISSION_SHAPE_BOX
	ppm.emission_box_extents = Vector3(0.9, 0.3, 0.6)
	var mat := StandardMaterial3D.new()
	mat.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	mat.billboard_mode = BaseMaterial3D.BILLBOARD_PARTICLES
	mat.albedo_color = Color(0.8, 0.8, 0.8, 0.05)
	var quad := QuadMesh.new()
	quad.size = Vector2(0.6, 0.6)
	quad.material = mat
	var smoke := GPUParticles3D.new()
	smoke.amount = 64
	smoke.lifetime = 1000.0
	smoke.explosiveness = 1.0
	smoke.use_fixed_seed = true
	smoke.seed = 7
	smoke.local_coords = local
	smoke.process_material = ppm
	smoke.draw_pass_1 = quad
	smoke.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	smoke.transmittance_shadow_density = 1.0
	smoke.visibility_aabb = AABB(Vector3(-2, -2, -2), Vector3(4, 4, 4))
	smoke.position = Vector3(1.2, 1.6, 2.6)
	add_child(smoke)
	return smoke

func _add_late() -> void:
	var sh := Shader.new()
	sh.code = "shader_type spatial;\nvoid vertex() { VERTEX.x += 0.1 * sin(VERTEX.y); }\nvoid fragment() { ALBEDO = vec3(0.2, 0.7, 0.3); }\n"
	var mat := ShaderMaterial.new()
	mat.shader = sh
	var torus := MeshInstance3D.new()
	torus.mesh = TorusMesh.new()
	torus.material_override = mat
	torus.position = Vector3(1.0, 1.0, 0.8)
	add_child(torus)

func _draw_time_pipelines() -> int:
	return RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_PIPELINE_COMPILATIONS_DRAW)

func _next_shot() -> void:
	_shot += 1
	_frame = 0
	_sample = {}
	if _shot >= _shots.size():
		if _args.has("measure") or _args.has("heat"):
			_write_report()
		# The sky read back, as water mirrors it and LightmapGI bakes with it: PREFIX_skybake.png
		var sky := RenderingServer.sky_bake_panorama(_env.sky.get_rid(), 1.0, false, Vector2i(64, 32)) as Image
		if sky:
			sky.convert(Image.FORMAT_RGB8)
			sky.save_png(_arg("out", "user://mobile_smoke") + "_skybake.png")
		print("MOBILE_SMOKE done %s" % RenderingServer.get_current_rendering_method())
		get_tree().quit()
		return
	var s := _shots[_shot]
	if s.begins_with("hints"):
		_heat_from = Time.get_ticks_msec()
		_hints = (_shots.size() - _shot) % 4 in [0, 1]
		ProjectSettings.set_setting("display/window/frame_pacing/android/performance_hints", _hints)
		Engine.max_fps = 1000 if Engine.max_fps == 0 else 0 # The setting is read when this changes; both mean the screen's rate.
		var by_time := s.ends_with("_scaled")
		ProjectSettings.set_setting("rendering/scaling_3d/dynamic_resolution_target_fps", 30.0)
		ProjectSettings.set_setting("rendering/scaling_3d/dynamic_resolution", by_time)
		get_viewport().scaling_3d_mode = Viewport.SCALING_3D_MODE_GSR if by_time else Viewport.SCALING_3D_MODE_BILINEAR
		s = s.trim_prefix("hints_").trim_suffix("_scaled")
	_cam.look_at_from_position(Vector3(0, 2.0, 5.5), Vector3(0, 0.6, -1.0))
	_env.volumetric_fog_enabled = s in ["fog", "mist", "skyfog", "heat"]
	_env.volumetric_fog_ambient_inject = 1.0 if s == "skyfog" else 0.0
	_env.volumetric_fog_density = 0.0 if s == "mist" else 0.03
	# A low sun alone: casters in the near cascades, and the boxes' shadows in the far ones.
	_sun.rotation_degrees.x = -20.0 if s == "far" else -50.0
	_sun.directional_shadow_max_distance = 25.0 if s == "far" else 100.0
	ProjectSettings.set_setting("rendering/lights_and_shadows/mobile/cached_shadows", s != "far" and not _args.has("uncached"))
	_omni.visible = not s in ["far", "skyfog", "skygi"]
	_spot.visible = _omni.visible
	if _mist:
		_mist.visible = s == "mist"
	_glass.visible = s == "glass"
	_lens.visible = s == "screen"
	_cut.visible = s == "cutout"
	_ranged.visible = s == "ranges"
	_fading.visible = s == "fading"
	_skin.visible = s == "skin"
	# (near and far alone have no range: the picture the two forms must give)
	_near_form.visible = s in ["formsnear", "formsfar", "near"]
	_far_form.visible = s in ["formsnear", "formsfar", "farform"]
	_near_form.visibility_range_end = 12.0 if s.begins_with("forms") else 0.0
	_far_form.visibility_range_begin = 12.0 if s.begins_with("forms") else 0.0
	_second_view.render_target_update_mode = SubViewport.UPDATE_ALWAYS if s.begins_with("forms") else SubViewport.UPDATE_DISABLED
	_smoke.visible = s == "smoke"
	_smoke_local.visible = s == "smokelocal"
	ProjectSettings.set_setting("rendering/lights_and_shadows/smoke_shadows/mode", 1 if s.begins_with("smoke") else 0)
	get_viewport().debug_draw = Viewport.DEBUG_DRAW_WIREFRAME if s == "wire" else Viewport.DEBUG_DRAW_DISABLED
	_lamp.emission_enabled = s == "glow"
	_env.glow_blend_mode = Environment.GLOW_BLEND_MODE_ADDITIVE if s == "glow" else Environment.GLOW_BLEND_MODE_SCREEN
	_env.glow_intensity = 2.5 if s == "glow" else 0.3
	_env.background_energy_multiplier = 0.1 if s == "glow" else 1.0
	_sun.visible = not (s in ["glow", "formsnear", "formsfar", "near", "farform", "skyfog", "skygi"]) # The lamps' shadows alone.
	get_viewport().screen_space_aa = Viewport.SCREEN_SPACE_AA_FXAA if s in ["fxaa", "night"] else (Viewport.SCREEN_SPACE_AA_SMAA if s == "smaa" else Viewport.SCREEN_SPACE_AA_DISABLED)
	_attributes.dof_blur_near_enabled = s == "dof"
	_attributes.dof_blur_far_enabled = s == "dof"
	_eye.natural_vignetting = s == "lens"
	_eye.luminance_per_energy = 0.1 if s == "night" else 0.0
	_cam.attributes = _attributes if s == "dof" else (_eye if s in ["lens", "night"] else null)
	_cam.compositor = _compositor if s == "effect" else null
	_env.ssao_enabled = s in ["ssao", "glass", "cutout", "wire", "heat"]
	_env.background_mode = Environment.BG_CANVAS if s == "canvas" else Environment.BG_SKY
	_env.background_canvas_max_layer = -1
	_backdrop.visible = s == "canvas"
	_env.sky.sky_material = _layer_sky if s == "layer" else _plain_sky
	_env.sdfgi_enabled = s in ["sdfgi", "skygi"]
	get_viewport().msaa_3d = Viewport.MSAA_4X if s in ["msaa", "glass", "heat"] else Viewport.MSAA_DISABLED

# Adds this frame to the shot's sums. The times are of the last frame the GPU has finished.
func _measure() -> void:
	var vp := get_viewport().get_viewport_rid()
	var now := Time.get_ticks_usec()
	if _sample.is_empty():
		_sample = {frames = 0, late = 0, frame_ms = 0.0, slowest_ms = 0.0, cpu_ms = 0.0, gpu_ms = 0.0, draws = 0, shadow_draws = 0, triangles = 0, shadow_triangles = 0, last = now}
		_features_start = RenderingServer.get_perf_feature_counters()
		return
	var ms := (now - int(_sample.last)) / 1000.0
	_sample.last = now
	_sample.frames += 1
	_sample.frame_ms += ms
	_sample.slowest_ms = maxf(_sample.slowest_ms, ms)
	_sample.late += 1 if ms > 1.5 * 1000.0 / 60.0 else 0
	_sample.cpu_ms += RenderingServer.viewport_get_measured_render_time_cpu(vp) + RenderingServer.get_frame_setup_time_cpu()
	_sample.gpu_ms += RenderingServer.viewport_get_measured_render_time_gpu(vp)
	var visible_pass := RenderingServer.VIEWPORT_RENDER_INFO_TYPE_VISIBLE
	var shadow_pass := RenderingServer.VIEWPORT_RENDER_INFO_TYPE_SHADOW
	_sample.draws = RenderingServer.viewport_get_render_info(vp, visible_pass, RenderingServer.VIEWPORT_RENDER_INFO_DRAW_CALLS_IN_FRAME)
	_sample.shadow_draws = RenderingServer.viewport_get_render_info(vp, shadow_pass, RenderingServer.VIEWPORT_RENDER_INFO_DRAW_CALLS_IN_FRAME)
	_sample.triangles = RenderingServer.viewport_get_render_info(vp, visible_pass, RenderingServer.VIEWPORT_RENDER_INFO_PRIMITIVES_IN_FRAME)
	_sample.shadow_triangles = RenderingServer.viewport_get_render_info(vp, shadow_pass, RenderingServer.VIEWPORT_RENDER_INFO_PRIMITIVES_IN_FRAME)

func _end_measure(shot: String) -> void:
	var n := maxi(int(_sample.get("frames", 0)), 1)
	var row := {shot = shot, frames = n}
	for key: String in ["frame_ms", "cpu_ms", "gpu_ms"]:
		row[key] = snappedf(float(_sample.get(key, 0.0)) / n, 0.001)
	for key: String in ["slowest_ms", "late", "draws", "shadow_draws", "triangles", "shadow_triangles"]:
		row[key] = _sample.get(key, 0)
	row.video_mb = snappedf(RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_VIDEO_MEM_USED) / 1048576.0, 0.1)
	row.texture_mb = snappedf(RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_TEXTURE_MEM_USED) / 1048576.0, 0.1)
	row.buffer_mb = snappedf(RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_BUFFER_MEM_USED) / 1048576.0, 0.1)
	row.timed = _timed_from >= 0 and _shot >= _timed_from and not shot.begins_with("hints")
	if shot.begins_with("hints"):
		row.hints = _hints
	row.heat = OS.get_thermal_state() # OS.ThermalState: 0 nominal to 3 critical, -1 unknown
	row.seconds = snappedf(Time.get_ticks_msec() / 1000.0, 0.1)
	row.features = _features(n)
	_measured.append(row)
	print("MOBILE_SMOKE measured ", JSON.stringify(row))
	_sample = {}

# What each speed-up did in the shot's last frame, the ones that count on (_total, sky_frames_) over its timed frames.
func _features(frames: int) -> Dictionary:
	var now := RenderingServer.get_perf_feature_counters()
	var line := PackedStringArray(["PERF_FEATURES frames=%d" % frames])
	var reached := {}
	for key: String in now:
		var on := key.ends_with("_total") or key.begins_with("sky_frames_")
		var value := int(now[key]) - (int(_features_start.get(key, 0)) if on else 0)
		line.append("%s=%d" % [key, value])
		if value != 0:
			reached[key] = value
	print(" ".join(line))
	return reached

func _write_report() -> void:
	var size := get_viewport().get_visible_rect().size
	var report := {
		device = OS.get_model_name(),
		system = "%s %s" % [OS.get_name(), OS.get_version()],
		gpu = RenderingServer.get_video_adapter_name(),
		driver = RenderingServer.get_video_adapter_api_version(),
		renderer = RenderingServer.get_current_rendering_method(),
		width = int(size.x),
		height = int(size.y),
		memory = OS.get_memory_info(),
		shots = _measured,
	}
	var file := FileAccess.open(_arg("out", "user://mobile_smoke") + "_report.json", FileAccess.WRITE)
	file.store_string(JSON.stringify(report, "\t"))
	file.close()

func _process(_delta: float) -> void:
	if _shot < 0 or _shot >= _shots.size():
		return
	_frame += 1
	var shot := _shots[_shot]
	if shot == "heat":
		if _frame == 1:
			_heat_from = Time.get_ticks_msec()
		_measure()
		if Time.get_ticks_msec() - _heat_from >= int(_arg("heat", "0").to_float() * 1000.0):
			_end_measure(shot)
			_next_shot()
		elif int(_sample.frame_ms) >= 10000:
			_end_measure(shot)
		return
	if shot.begins_with("hints"):
		var length := int(_arg("hints", "20").to_float() * 1000.0)
		var passed := Time.get_ticks_msec() - _heat_from
		if passed >= length / 4:
			_measure()
		if passed >= length:
			_end_measure(shot)
			_next_shot()
		return
	var timed := _timed_from >= 0 and _shot >= _timed_from
	var frames := int(_arg("times", "240") if timed else _arg("frames", "24"))
	if _args.has("measure") and _frame > frames / 2:
		_measure()
	if shot == "ranges":
		# Casters count as moving for 90 frames after they arrive, and only still ones are kept.
		if _frame == 60:
			_late_from = _draw_time_pipelines()
		_cam.position.z = 5.5 + 14.0 * clampf((130 - _frame) / 20.0, 0.0, 1.0)
	if shot in ["formsnear", "formsfar", "near", "farform"]:
		# One jump, once the lamps' layers are kept: to the plants, or away from them.
		var close := (_frame >= 120) == (shot in ["formsnear", "near"])
		_cam.look_at_from_position(Vector3(0, 2.5, 5.5) if close else Vector3(0, 6.0, 24.0), Vector3(0, 0.6, 0.0))
		_cam.fov = 75.0 if close else 20.0
		var second: Camera3D = _second_view.get_child(0)
		second.look_at_from_position(Vector3(0, 6.0, 24.0) if close else Vector3(0, 2.5, 5.5), Vector3(0, 0.6, 0.0))
	else:
		_cam.fov = 75.0
	RenderingServer.global_shader_parameter_set("camera_cutout", Vector4(0, 0.2, -1.0, 0.9 if shot == "hole" and _frame >= 12 else 0.0))
	if shot == "ssao" and _frame == 12 and not timed:
		_late_from = _draw_time_pipelines()
		_add_late()
	if timed:
		if _frame >= frames:
			_end_measure(shot)
			_next_shot()
		return
	if _frame < frames or (shot in ["ranges", "formsnear", "formsfar", "near", "farform"] and _frame < 134):
		return
	# The still is of the frame before this one: an odd one, which keeps the far cascades of the frame before it.
	if Engine.get_frames_drawn() % 2 == 1:
		return
	var path := "%s_%s.png" % [_arg("out", "user://mobile_smoke"), _shots[_shot]]
	get_viewport().get_texture().get_image().save_png(path)
	print("MOBILE_SMOKE shot %s %s" % [_shots[_shot], path])
	if _args.has("measure"):
		_end_measure(shot)
	if shot in ["ssao", "ranges"]:
		print("MOBILE_SMOKE %s pipelines compiled at draw time: %d" % [shot, _draw_time_pipelines() - _late_from])
	_next_shot()
