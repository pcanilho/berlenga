# Berlenga. Mozilla Public License 2.0 (see COPYRIGHT.txt).
# Adaptive variable rate shading (docs/ideas/adaptive-vrs.md, "Phones"): what each pixel was really shaded at, and what
# it does to the picture. A smooth wall, a floor of fine and coarse detail, a clear sky, and one surface of each kind that must stay at 1x1:
# alpha scissor, discard and a DEPTH writer. The glass shot adds a screen reader, with
# the pass split it brings: 1x1 on Forward+, which peels it, and by the image on Mobile. The boxes and balls
# carry the camera cut-out's discard as the ground does: coarse where the cut can't reach, 1x1 on the quad it can.
#
# The edge shot (Mobile) adds a wavy sheet with render_mode shade_once, whose outline the shader cuts: fragments of several
# pixels have to be cut inside, and the sheet has to cover the pixels it covers at full rate.
#
# Each shot runs the camera (still, turning, or moving) for some frames and saves the frame drawn with adaptive rates.
# Some frames later (reading a picture back makes the next frame shade at full rate) one frame has every material write
# the size of its fragments, from the derivatives of FRAGCOORD, in place of its colour: the rates of that frame come from
# the picture before it, so it shows the rates the picture gives. A device without shading rates writes 1x1 everywhere.
#
# Prints per shot: MOBILE_VRS <shot> <share of pixels at each size> shaded=<fragments shaded per pixel>, then
# "PHONE_SCENE mobile_vrs PASS", FAIL (a full-rate surface shaded coarsely, or none coarse where --expect-coarse) or
# UNSUPPORTED (no coarse pixel at all).
# Arguments (after --):
#   --shots=a,b,...    still,turn,move,msaa,ssao,glow,glass,edge,part,part_smaa,part_dof (default all; part* want BERLENGA_DYNRES_FORCE=S)
#   --frames=N         frames per shot before its still (default 12)
#   --expect-coarse    fail when nothing was shaded coarsely, or no cut-out surface the cut can't reach
#   --no-depth-test    draws back to front without a depth test or a sky: WARP, Microsoft's software Direct3D 12 device, stops in
#                      every draw that tests depth under a rate image (#822). Nothing writes depth then, so
#                      `move` and `ssao` say nothing.
#   --out=PREFIX       PREFIX_<shot>.png and PREFIX_<shot>_rates.png (default user://mobile_vrs)
# The full-rate picture to compare with: the same launch with rendering/vrs/adaptive_sensitivity = 0 (override.cfg).
extends Node3D

# The ground's own form of the cut-out (TerrainMaterial3D): two discards, neither of which a colour pass out of reach runs.
const CUT_UNIFORMS := "global uniform vec4 camera_cutout;\nbool camera_cutout_discard(vec3 p) {\n	return CAMERA_CUTOUT_REACH && distance(p, camera_cutout.xyz) < 0.01;\n}\n"
const CUT := """
	if (!IN_SHADOW_PASS && !IN_BAKE_PASS && camera_cutout.w > 0.0 && camera_cutout_discard((INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xyz)) {
		discard;
	}
	if (IN_BAKE_PASS && UV.x > 0.5) {
		discard;
	}
"""
const SETTLE := 20 # Frames from the picture to the one that shows the rates.
const RATE := "\nglobal uniform bool vrs_probe;\nvec3 rate(vec2 fc) { return vec3(abs(dFdx(fc.x)), abs(dFdy(fc.y)), 0.0) * 0.2; }\n"

var _args := {}
var _shots: PackedStringArray
var _shot := -1
var _frame := 0
var _cam: Camera3D
var _env: Environment
var _glass: MeshInstance3D
var _sheet: MeshInstance3D
var _dof: CameraAttributesPractical
var _probing := false
var _failed: PackedStringArray
var _coarse := false
var _cut_coarse := false
var _reader_coarse := false
var _added := 0

func _arg(p_name: String, p_fallback: String) -> String:
	return _args.get(p_name, p_fallback)

func _mobile() -> bool:
	return RenderingServer.get_current_rendering_method() == "mobile"

# A lit surface; p_body sets ALBEDO, p_keep marks (blue) a surface that has to stay at 1x1, p_cut (half blue) one with the cut-out,
# p_reader (a quarter) one that reads the screen.
func _material(p_body: String, p_keep := false, p_modes := "", p_uniforms := "", p_cut := false, p_reader := false) -> ShaderMaterial:
	if _args.has("no-depth-test") and not p_modes.contains("shade_once"): # Its own pass tests depth, without a rate image.
		p_modes += (", " if p_modes else "") + "depth_test_disabled, depth_draw_never"
	var shader := Shader.new()
	shader.code = "shader_type spatial;\n" + ("render_mode %s;\n" % p_modes if p_modes else "") + RATE + p_uniforms + (CUT_UNIFORMS if p_cut else "") + """
float hash(vec2 p) { return fract(sin(dot(p, vec2(12.9898, 78.233))) * 43758.5453); }
float noise(vec2 p) {
	vec2 i = floor(p);
	vec2 f = smoothstep(0.0, 1.0, fract(p));
	return mix(mix(hash(i), hash(i + vec2(1.0, 0.0)), f.x), mix(hash(i + vec2(0.0, 1.0)), hash(i + vec2(1.0)), f.x), f.y);
}
void fragment() {
""" + (CUT if p_cut else "") + """
	ROUGHNESS = 1.0;
	SPECULAR = 0.0;
""" + p_body + """
	if (vrs_probe) {
		ALBEDO = vec3(0.0);
		EMISSION = rate(FRAGCOORD.xy) + vec3(0.0, 0.0, %s);
	}
}
""" % ("0.8" if p_keep else ("0.4" if p_cut else ("0.2" if p_reader else "0.0")))
	var material := ShaderMaterial.new()
	material.shader = shader
	return material

func _add(p_mesh: Mesh, p_at: Vector3, p_material: Material) -> MeshInstance3D:
	var node := MeshInstance3D.new()
	node.mesh = p_mesh
	node.position = p_at
	node.material_override = p_material
	if _args.has("no-depth-test"):
		p_material.render_priority = _added # Added back to front.
		_added += 1
	add_child(node)
	return node

func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		var kv := a.trim_prefix("--").split("=", true, 1)
		_args[kv[0]] = kv[1] if kv.size() > 1 else "1"
	_shots = _arg("shots", "still,turn,move,msaa,ssao,glow,glass,edge,part,part_smaa,part_dof").split(",", false)
	RenderingServer.global_shader_parameter_add("vrs_probe", RenderingServer.GLOBAL_VAR_TYPE_BOOL, false)

	_cam = Camera3D.new()
	_cam.fov = 65.0
	add_child(_cam)
	_env = Environment.new()
	_env.background_mode = Environment.BG_COLOR if _args.has("no-depth-test") else Environment.BG_SKY
	var sky := Sky.new()
	var sky_shader := Shader.new()
	sky_shader.code = "shader_type sky;\n" + RATE + "void sky() {\n\tCOLOR = mix(vec3(0.5, 0.65, 0.8), vec3(0.12, 0.25, 0.55), clamp(EYEDIR.y, 0.0, 1.0));\n\tif (vrs_probe && !AT_CUBEMAP_PASS) {\n\t\tCOLOR = rate(FRAGCOORD.xy);\n\t}\n}\n"
	var sky_material := ShaderMaterial.new()
	sky_material.shader = sky_shader
	sky.sky_material = sky_material
	_env.sky = sky
	_env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	_env.ambient_light_color = Color(0.5, 0.55, 0.6)
	_env.glow_enabled = false
	var world := WorldEnvironment.new()
	world.environment = _env
	add_child(world)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-45, -35, 0)
	sun.shadow_enabled = true
	add_child(sun)

	var floor_mesh := PlaneMesh.new()
	floor_mesh.size = Vector2(40, 40)
	_dof = CameraAttributesPractical.new()
	_dof.dof_blur_far_enabled = true
	_dof.dof_blur_far_distance = 6.0
	_dof.dof_blur_far_transition = 2.0
	_add(floor_mesh, Vector3.ZERO, _material("""
	vec3 at = (INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xyz;
	float fine = noise(at.xz * 60.0) * 0.5 + noise(at.xz * 23.0) * 0.5;
	float patches = smoothstep(0.35, 0.65, noise(at.xz * 0.7));
	fine = mix(0.5, fine, clamp(1.0 - length(fwidth(at.xz)) * 30.0, 0.0, 1.0));
	ALBEDO = vec3(0.42, 0.36, 0.27) * mix(0.8, 0.4 + 1.2 * fine, patches);"""))
	var wall := BoxMesh.new()
	wall.size = Vector3(7, 3, 0.3)
	_add(wall, Vector3(-1.5, 1.5, -4.0), _material("""
	ALBEDO = vec3(0.75, 0.7, 0.62) * (0.97 + 0.06 * noise(UV * 24.0));"""))
	for i in 4:
		_add(SphereMesh.new() if i % 2 else BoxMesh.new(), Vector3(-3.6 + 1.3 * i, 0.5, -1.8 - 0.4 * (i % 3)), _material("""
	ALBEDO = vec3(%f, 0.4, %f);""" % [0.2 + 0.2 * i, 0.7 - 0.15 * i], false, "", "", true))

	var quad := QuadMesh.new()
	quad.size = Vector2(1.3, 1.6)
	var leaves := "\n	float hole = noise(UV * 14.0);\n	ALBEDO = vec3(0.2, 0.42, 0.14);\n"
	_add(quad, Vector3(1.6, 0.8, -1.6), _material(leaves + "	ALPHA = hole;\n	ALPHA_SCISSOR_THRESHOLD = 0.45;", true, "cull_disabled"))
	_add(quad, Vector3(3.1, 0.8, -1.6), _material(leaves + "	if (hole < 0.45) {\n		discard;\n	}", true, "cull_disabled"))
	_add(quad, Vector3(4.6, 0.8, -1.9), _material("\n	ALBEDO = vec3(0.5, 0.3, 0.3);\n	DEPTH = FRAGCOORD.z;", true))
	# In the cut's reach, which lies between the camera and a point behind it.
	RenderingServer.global_shader_parameter_set("camera_cutout", Vector4(-6.5, 0.45, -2.5, 0.8))
	_add(quad, Vector3(-4.2, 0.8, -0.6), _material("\n	ALBEDO = vec3(0.4, 0.45, 0.5);", true, "", "", true))
	_glass = _add(quad, Vector3(0.3, 0.9, -0.6), _material("""
	vec2 bend = vec2(noise(UV * 9.0), noise(UV * 9.0 + 5.0)) * 0.03;
	ALBEDO = vec3(0.0);
	EMISSION = textureLod(screen, SCREEN_UV + bend, 0.0).rgb * vec3(0.8, 0.95, 0.9);
	ALPHA = 1.0;""", not _mobile(), "", "uniform sampler2D screen : hint_screen_texture, repeat_disable, filter_linear_mipmap;\n", false, _mobile()))
	var waves := PlaneMesh.new()
	waves.size = Vector2(3.0, 1.6)
	waves.subdivide_width = 60
	waves.subdivide_depth = 40
	waves.orientation = PlaneMesh.FACE_Z
	_sheet = _add(waves, Vector3(0.2, 1.5, -1.2), _material("""
	ALBEDO = vec3(0.0);
	EMISSION = vec3(0.1, 0.25, 0.4) * (1.0 + 0.2 * UV.x) + textureLod(screen, SCREEN_UV, 0.0).rgb * 0.05;
	ALPHA = 1.0;""", false, "shade_once, cull_disabled", """uniform sampler2D screen : hint_screen_texture, repeat_disable, filter_linear_mipmap;
void vertex() {
	VERTEX.xy += 0.12 * vec2(sin(VERTEX.y * 9.0), sin(VERTEX.x * 7.0));
	VERTEX.z += 0.1 * sin(VERTEX.x * 5.0) * cos(VERTEX.y * 4.0);
}
""", false, true))
	print("MOBILE_VRS %s %s %s" % [RenderingServer.get_current_rendering_method(), RenderingServer.get_video_adapter_name(), RenderingServer.get_current_rendering_driver_name()])
	_next_shot()

func _next_shot() -> void:
	_shot += 1
	_frame = 0
	if _shot >= _shots.size():
		var verdict := "PASS"
		if not _failed.is_empty() or (_args.has("expect-coarse") and not (_coarse and _cut_coarse)):
			verdict = "FAIL " + (", ".join(_failed) if not _failed.is_empty() else ("no surface with the cut-out was shaded coarsely" if _coarse else "nothing was shaded coarsely"))
		elif not _coarse:
			verdict = "UNSUPPORTED every pixel was shaded at full rate"
		print("PHONE_SCENE mobile_vrs " + verdict)
		get_tree().quit(1 if verdict.begins_with("FAIL") else 0)
		return
	var s := _shots[_shot]
	_glass.visible = s == "glass"
	_sheet.visible = s == "edge"
	_env.glow_enabled = s == "glow"
	_env.ssao_enabled = s == "ssao"
	get_viewport().msaa_3d = Viewport.MSAA_4X if s == "msaa" else Viewport.MSAA_DISABLED
	# The setting first: the upscaler stays on at scale 1 only when dynamic resolution was on as the buffers were made.
	ProjectSettings.set_setting("rendering/scaling_3d/dynamic_resolution", s.begins_with("part"))
	get_viewport().scaling_3d_mode = Viewport.SCALING_3D_MODE_GSR if s.begins_with("part") else Viewport.SCALING_3D_MODE_BILINEAR
	get_viewport().screen_space_aa = Viewport.SCREEN_SPACE_AA_SMAA if s == "part_smaa" else Viewport.SCREEN_SPACE_AA_DISABLED
	_cam.attributes = _dof if s == "part_dof" else null

func _place_camera(p_shot: String, p_frame: int) -> void:
	var at := Vector3(0.4, 1.5, 3.2)
	var yaw := 0.0
	if p_shot == "turn":
		# Degrees a frame: 90 a second at 60 Hz. Counted back from the rates' frame, so the surfaces are in view in both pictures.
		yaw = 1.5 * (p_frame - int(_arg("frames", "12")) - SETTLE + 11)
	elif p_shot == "move":
		at += Vector3(0.08, 0.0, -0.05) * p_frame # 5.7 m/s at 60 Hz.
	_cam.position = at
	_cam.rotation_degrees = Vector3(-8.0, 10.0 - yaw, 0.0)

func _process(_delta: float) -> void:
	if _shot < 0 or _shot >= _shots.size():
		return
	var shot := _shots[_shot]
	var frames := int(_arg("frames", "12"))
	_frame += 1
	_place_camera(shot, _frame)
	if _frame == frames:
		await RenderingServer.frame_post_draw
		var picture := get_viewport().get_texture().get_image()
		picture.save_png("%s_%s.png" % [_arg("out", "user://mobile_vrs"), shot])
	elif _frame == frames + SETTLE:
		await RenderingServer.frame_post_draw
		RenderingServer.global_shader_parameter_set("vrs_probe", true)
	elif _frame == frames + SETTLE + 1:
		await RenderingServer.frame_post_draw
		RenderingServer.global_shader_parameter_set("vrs_probe", false)
		var rates := get_viewport().get_texture().get_image()
		if shot == "edge":
			_frame = frames + SETTLE + 2 # Hold the shot for the frame after a read back, which shades at full rate.
			RenderingServer.global_shader_parameter_set("vrs_probe", true)
			await RenderingServer.frame_post_draw
			var full := get_viewport().get_texture().get_image()
			RenderingServer.global_shader_parameter_set("vrs_probe", false)
			_judge_edge(rates.duplicate(), full)
		_judge(shot, rates)
		_next_shot()

# Kept surface two pixels up, down, left and right as well: an upscaler blends a surface's rim with what is beside it.
func _inside(p_data: PackedByteArray, p_at: int, p_row: int) -> bool:
	for step: int in [-2 * p_row, -6, 6, 2 * p_row]:
		var i := p_at + step + 2
		if i < 0 or i >= p_data.size() or p_data[i] < 204: # sRGB of 0.6.
			return false
	return true

# The size of the fragment that drew a pixel of the sheet, or zero.
func _sheet_at(p_data: PackedByteArray, p_at: int) -> Vector2i:
	var c := Color8(p_data[p_at], p_data[p_at + 1], p_data[p_at + 2]).srgb_to_linear()
	return Vector2i(roundi(c.r / 0.2), roundi(c.g / 0.2)) if c.b > 0.14 and c.b < 0.26 else Vector2i.ZERO

func _judge_edge(p_rates: Image, p_full: Image) -> void:
	p_rates.convert(Image.FORMAT_RGB8)
	p_full.convert(Image.FORMAT_RGB8)
	var data := p_rates.get_data()
	var full := p_full.get_data()
	var width := p_rates.get_width()
	var covered := 0
	var wrong := 0
	var coarse := 0
	var cut := 0
	for y in p_rates.get_height():
		for x in width:
			var size := _sheet_at(data, (y * width + x) * 3)
			var there := _sheet_at(full, (y * width + x) * 3)
			covered += int(there != Vector2i.ZERO)
			wrong += int((size == Vector2i.ZERO) != (there == Vector2i.ZERO))
			if size.x * size.y > 1:
				coarse += 1
				var corner := Vector2i(x - x % size.x, y - y % size.y)
				for i in size.x * size.y:
					var at := corner + Vector2i(i % size.x, i / size.x)
					if _sheet_at(data, (at.y * width + at.x) * 3) == Vector2i.ZERO:
						cut += 1
						break
	var once: int = RenderingServer.get_perf_feature_counters()["shade_once_drawn"]
	print("MOBILE_VRS edge sheet=%d coarse=%d in_cut_fragments=%d wrong=%d shade_once_drawn=%d" % [covered, coarse, cut, wrong, once])
	if covered < 1000 or once == 0:
		_failed.push_back("edge: the sheet was not shaded once")
	if wrong > 0:
		_failed.push_back("edge: %d pixels of the sheet's outline follow the fragment, not the sheet" % wrong)
	if _args.has("expect-coarse") and (coarse == 0 or cut == 0):
		_failed.push_back("edge: no coarse fragment was cut inside")

func _judge(p_shot: String, p_rates: Image) -> void:
	p_rates.convert(Image.FORMAT_RGB8)
	p_rates.save_png("%s_%s_rates.png" % [_arg("out", "user://mobile_vrs"), p_shot])
	var data := p_rates.get_data()
	var count := {}
	var pixels := 0
	var fragments := 0.0
	var kept := 0
	var kept_coarse := 0
	for i in range(0, data.size(), 3):
		var c := Color8(data[i], data[i + 1], data[i + 2]).srgb_to_linear()
		var w := int(roundf(c.r / 0.2))
		var h := int(roundf(c.g / 0.2))
		if not (w in [1, 2, 4] and h in [1, 2, 4]):
			continue # Blended by the upscaler, MSAA's resolve or glow.
		pixels += 1
		fragments += 1.0 / (w * h)
		var key := "%dx%d" % [w, h]
		count[key] = count.get(key, 0) + 1
		if c.b > 0.3 and c.b < 0.5 and w * h > 1:
			_cut_coarse = true
		if c.b > 0.14 and c.b < 0.26 and w * h > 1:
			_reader_coarse = true
		if c.b > 0.6 and _inside(data, i, p_rates.get_width() * 3):
			kept += 1
			kept_coarse += 1 if w * h > 1 else 0
	var line := "MOBILE_VRS %s" % p_shot
	var keys := count.keys()
	keys.sort()
	for key in keys:
		line += " %s=%.1f%%" % [key, 100.0 * count[key] / pixels]
	print(line + " shaded=%.3f kept=%d kept_coarse=%d read=%.1f%%" % [fragments / maxi(pixels, 1), kept, kept_coarse, 300.0 * pixels / data.size()])
	_coarse = _coarse or fragments < 0.999 * pixels
	if p_shot == "glass" and _mobile() and _args.has("expect-coarse") and not _reader_coarse:
		_failed.push_back("glass: no pixel of the screen reader was coarse")
	if kept < 100:
		_failed.push_back(p_shot + ": no full-rate surface in view")
	if kept_coarse > 0:
		_failed.push_back("%s: %d of %d pixels of full-rate surfaces were coarse" % [p_shot, kept_coarse, kept])
