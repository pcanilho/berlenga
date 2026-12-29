# Berlenga. Mozilla Public License 2.0 (see COPYRIGHT.txt).
# Temporal upscaling on the Mobile renderer (docs/ideas/mobile-temporal-upscaling.md): thin fences, wires and a fine
# floor under a camera that stands or pans, and one of each thing that moves by itself: a turning and a sliding box, a skinned
# tube, a MultiMesh written every frame, and leaves that sway in the vertex shader.
#
# Every pose follows from the frame's number, so with --fixed-fps two launches draw the same frames and their pictures can be
# compared one by one: tools/upscaling_compare.py takes a launch with --mode=reference as the truth.
#
# Prints UPSCALING <move> mode=<mode> scale=<scale> and the counters of the last frame, "UPSCALING_TIME <pass> <gpu ms>" per
# pass with --times, then "PHONE_SCENE mobile_upscaling PASS", or FAIL where a temporal mode upscaled nothing or a mover was
# not redrawn in some frame.
# Arguments (after --):
#   --mode=M        off, bilinear, fsr1, gsr1, gsr2, fsr2, metalfx, metalfx_spatial, reference (twice the size, 4x MSAA)
#   --scale=S       default 0.6
#   --move=M        still, pan, walk, stop (pans, then stands), default pan
#   --frames=N      default 48
#   --save=N        pictures of the last N frames (default 8, 0: none)
#   --out=DIR       default user://
#   --no-movers     only what stands
#   --crowd         the MultiMesh written every frame has 3000 instances, enough to be culled on the GPU
#   --steps=S       the 24 of that MultiMesh go from step to step, 15 a second. uniform: written once a step, a shader uniform
#                   blends between the steps and PREVIOUS_FRAME takes last frame's share. written: the same places, written every
#                   frame. Both should give the same pictures (tools/upscaling_compare.py, or byte by byte with a still camera).
#   --heavy         the pixels of a real game's scene: eight lamps, ambient occlusion and a ground worked out per pixel, so
#                   that the picture's size decides the frame's time
#   --dof --glow --glass --transparent   features that share the upscaled picture
#   --times         GPU time of each pass, mean over the last half of the frames
# Inside another app: times.gd, which runs the modes one after another and gives the times as text.
extends Node3D

const MODES := {
	"off": Viewport.SCALING_3D_MODE_BILINEAR,
	"bilinear": Viewport.SCALING_3D_MODE_BILINEAR,
	"reference": Viewport.SCALING_3D_MODE_BILINEAR,
	"fsr1": Viewport.SCALING_3D_MODE_FSR,
	"fsr2": Viewport.SCALING_3D_MODE_FSR2,
	"metalfx_spatial": Viewport.SCALING_3D_MODE_METALFX_SPATIAL,
	"metalfx": Viewport.SCALING_3D_MODE_METALFX_TEMPORAL,
	"gsr1": Viewport.SCALING_3D_MODE_GSR,
}
const FLOOR := "shader_type spatial;\nvarying vec3 p;\nvoid vertex() { p = VERTEX; }\nvoid fragment() {\n	vec2 c = p.xz * 4.0;\n	vec2 w = fwidth(c) + 0.0001;\n	vec2 i = 2.0 * (abs(fract((c - 0.5 * w) * 0.5) - 0.5) - abs(fract((c + 0.5 * w) * 0.5) - 0.5)) / w;\n	ALBEDO = mix(vec3(0.12, 0.16, 0.1), vec3(0.5, 0.46, 0.38), 0.5 - 0.5 * i.x * i.y);\n	ROUGHNESS = 0.8;\n}\n"
const STEP_FRAMES := 4
const STEPS := "shader_type spatial;\nuniform float share = 1.0;\nuniform float share_before = 1.0;\nfloat at() { return PREVIOUS_FRAME ? share_before : share; }\nvoid vertex() { VERTEX += INSTANCE_CUSTOM.xyz * (at() - 1.0); }\nvoid fragment() { ALBEDO = vec3(0.95, 0.8, 0.2); ROUGHNESS = 0.8; }\n"
# The same ground, its two colours broken up by noise at eight sizes, twice.
const HEAVY_FLOOR := "shader_type spatial;\nvarying vec3 p;\nvoid vertex() { p = VERTEX; }\nfloat hash(vec3 c) { c = fract(c * 0.3183099 + 0.1); c *= 17.0; return fract(c.x * c.y * c.z * (c.x + c.y + c.z)); }\nfloat noise(vec3 x) {\n	vec3 i = floor(x);\n	vec3 f = fract(x);\n	f = f * f * (3.0 - 2.0 * f);\n	return mix(mix(mix(hash(i), hash(i + vec3(1, 0, 0)), f.x), mix(hash(i + vec3(0, 1, 0)), hash(i + vec3(1, 1, 0)), f.x), f.y), mix(mix(hash(i + vec3(0, 0, 1)), hash(i + vec3(1, 0, 1)), f.x), mix(hash(i + vec3(0, 1, 1)), hash(i + vec3(1, 1, 1)), f.x), f.y), f.z);\n}\nfloat rough(vec3 x) {\n	float sum = 0.0;\n	float share = 0.5;\n	for (int i = 0; i < 8; i++) { sum += noise(x) * share; x = x * 2.03 + 7.1; share *= 0.5; }\n	return sum;\n}\nvoid fragment() {\n	vec2 c = p.xz * 4.0;\n	vec2 w = fwidth(c) + 0.0001;\n	vec2 i = 2.0 * (abs(fract((c - 0.5 * w) * 0.5) - 0.5) - abs(fract((c + 0.5 * w) * 0.5) - 0.5)) / w;\n	float n = rough(p * 0.7 + rough(p * 0.4));\n	ALBEDO = mix(vec3(0.12, 0.16, 0.1), vec3(0.5, 0.46, 0.38), 0.5 - 0.5 * i.x * i.y) * (0.6 + 0.8 * n);\n	ROUGHNESS = 0.5 + 0.5 * n;\n}\n"
const LEAF := "shader_type spatial;\nrender_mode cull_disabled;\nvoid vertex() { VERTEX.x += sin(TIME * 5.0 + float(INSTANCE_ID)) * 0.12 * (VERTEX.y + 0.4); }\nvoid fragment() { ALBEDO = vec3(0.25, 0.5, 0.12); ROUGHNESS = 0.7; }\n"

## Set before the scene enters the tree: takes `arguments` in place of the command line's, moves until it is freed, and
## neither reads anything back nor ends the app.
var embedded := false
var arguments := {}

var _args := {}
var _frame := 0
var _frames := 48
var _save := 8
var _cam: Camera3D
var _spin: MeshInstance3D
var _slide: MeshInstance3D
var _skeleton: Skeleton3D
var _flock: MultiMesh
var _steps: ShaderMaterial
var _fewest_moving := 1 << 30
var _times := {}
var _time_frames := 0

func _arg(p_name: String, p_fallback: String) -> String:
	return _args.get(p_name, p_fallback)

func _ready() -> void:
	if embedded:
		_args = arguments
	for a in OS.get_cmdline_user_args() if not embedded else PackedStringArray():
		var parts := a.trim_prefix("--").split("=", true, 1)
		_args[parts[0]] = parts[1] if parts.size() > 1 else "true"
	_frames = int(_arg("frames", "48"))
	_save = int(_arg("save", "8"))
	var mode := _arg("mode", "gsr2")
	var vp := get_viewport()
	if mode == "gsr2":
		vp.set("scaling_3d_mode", 8) # SCALING_3D_MODE_GSR2, by number: the scene also runs in an engine without it.
	else:
		vp.scaling_3d_mode = MODES[mode]
	vp.scaling_3d_scale = 1.0 if mode == "off" else (2.0 if mode == "reference" else float(_arg("scale", "0.6")))
	if mode == "reference":
		vp.msaa_3d = Viewport.MSAA_4X
	vp.mesh_lod_threshold = 0.0
	vp.transparent_bg = _args.has("transparent")
	if _args.has("times"):
		RenderingServer.viewport_set_measure_render_time(vp.get_viewport_rid(), true)
		RenderingServer.set_frame_profiling_enabled(true) if RenderingServer.has_method("set_frame_profiling_enabled") else null
	_build()
	_pose(0)

func _build() -> void:
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color(0.55, 0.68, 0.85)
	env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.ambient_light_color = Color(0.6, 0.7, 0.85)
	env.ambient_light_energy = 0.6
	env.glow_enabled = _args.has("glow")
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-48, 35, 0)
	sun.light_energy = 1.4
	add_child(sun)
	_cam = Camera3D.new()
	_cam.fov = 60
	add_child(_cam)
	if _args.has("dof"):
		var attributes := CameraAttributesPractical.new()
		attributes.dof_blur_far_enabled = true
		attributes.dof_blur_far_distance = 8.0
		attributes.dof_blur_far_transition = 4.0
		_cam.attributes = attributes

	var floor_mesh := PlaneMesh.new()
	floor_mesh.size = Vector2(60, 60)
	_add(floor_mesh, Transform3D(), _shader(HEAVY_FLOOR if _args.has("heavy") else FLOOR))
	if _args.has("heavy"):
		env.ssao_enabled = true
		for i in 8: # As many as the Mobile renderer lights one object with.
			var lamp := OmniLight3D.new()
			lamp.position = Vector3((i % 4 - 1.5) * 3.0, 2.5, -3.0 - 5.0 * (i / 4))
			lamp.omni_range = 14.0
			lamp.light_color = Color.from_hsv(i / 8.0, 0.4, 1.0)
			lamp.light_energy = 0.6
			add_child(lamp)
	# Fences: posts and rails a pixel wide and less, near and far.
	for row in 3:
		var z := -4.0 - 5.0 * row
		var posts := MultiMesh.new()
		posts.transform_format = MultiMesh.TRANSFORM_3D
		var post := BoxMesh.new()
		post.size = Vector3(0.02, 1.2, 0.02)
		posts.mesh = post
		posts.instance_count = 90
		for i in 90:
			posts.set_instance_transform(i, Transform3D(Basis(), Vector3((i - 45) * 0.18, 0.6, z)))
		var node := MultiMeshInstance3D.new()
		node.multimesh = posts
		node.material_override = _flat(Color(0.85, 0.85, 0.8))
		add_child(node)
		var rail := BoxMesh.new()
		rail.size = Vector3(16.2, 0.02, 0.02)
		for y in [0.25, 1.1]:
			_add(rail, Transform3D(Basis(), Vector3(0, y, z)), _flat(Color(0.2, 0.15, 0.1)))
	for i in 5: # Wires, slanted.
		var wire := BoxMesh.new()
		wire.size = Vector3(24, 0.015, 0.015)
		_add(wire, Transform3D(Basis(Vector3(0, 0, 1), 0.05 + 0.03 * i), Vector3(0, 2.2 + 0.25 * i, -9)), _flat(Color(0.05, 0.05, 0.06)))
	if _args.has("glass"):
		var pane := QuadMesh.new()
		pane.size = Vector2(1.4, 1.4)
		_add(pane, Transform3D(Basis(), Vector3(-2.6, 1.0, -2.8)), _shader("shader_type spatial;\nuniform sampler2D screen : hint_screen_texture, filter_linear;\nvoid fragment() { ALBEDO = vec3(0.0); ROUGHNESS = 0.2; EMISSION = texture(screen, SCREEN_UV + vec2(0.02 * sin(UV.y * 20.0), 0.0)).rgb * vec3(0.7, 0.95, 0.8); }\n"))
	if _args.has("no-movers"):
		return
	var box := BoxMesh.new()
	box.size = Vector3(0.7, 0.7, 0.7)
	_spin = _add(box, Transform3D(), _flat(Color(0.8, 0.25, 0.15)))
	_slide = _add(box, Transform3D(), _flat(Color(0.15, 0.35, 0.8)))
	_add_tube()
	_flock = MultiMesh.new()
	_flock.transform_format = MultiMesh.TRANSFORM_3D
	_flock.use_custom_data = _args.has("steps")
	var ball := SphereMesh.new()
	ball.radius = 0.12
	ball.height = 0.24
	_flock.mesh = ball
	_flock.instance_count = 3000 if _args.has("crowd") else 24
	var flock := MultiMeshInstance3D.new()
	flock.multimesh = _flock
	flock.custom_aabb = AABB(Vector3(-25, 0, -25), Vector3(50, 5, 25))
	flock.material_override = _flat(Color(0.95, 0.8, 0.2))
	if _args.has("steps"):
		_steps = _shader(STEPS)
		flock.material_override = _steps
	add_child(flock)
	var leaves := MultiMesh.new()
	leaves.transform_format = MultiMesh.TRANSFORM_3D
	var leaf := QuadMesh.new()
	leaf.size = Vector2(0.05, 0.8)
	leaves.mesh = leaf
	leaves.instance_count = 60
	for i in 60:
		leaves.set_instance_transform(i, Transform3D(Basis(Vector3.UP, i * 0.7), Vector3(1.6 + (i % 10) * 0.12, 0.4, -3.0 - (i / 10) * 0.15)))
	var plants := MultiMeshInstance3D.new()
	plants.multimesh = leaves
	plants.material_override = _shader(LEAF)
	add_child(plants)

# A tube on two bones.
func _add_tube() -> void:
	_skeleton = Skeleton3D.new()
	_skeleton.add_bone("low")
	_skeleton.add_bone("high")
	_skeleton.set_bone_parent(1, 0)
	_skeleton.set_bone_rest(1, Transform3D(Basis(), Vector3(0, 0.8, 0)))
	_skeleton.reset_bone_poses()
	_skeleton.position = Vector3(-1.1, 0, -3.2)
	add_child(_skeleton)
	var st := SurfaceTool.new()
	st.begin(Mesh.PRIMITIVE_TRIANGLES)
	for ring in 9:
		for side in 12:
			var a := TAU * side / 12.0
			var share := clampf((ring - 2) / 4.0, 0.0, 1.0)
			st.set_bones(PackedInt32Array([0, 1, 0, 0]))
			st.set_weights(PackedFloat32Array([1.0 - share, share, 0, 0]))
			st.set_normal(Vector3(cos(a), 0, sin(a)))
			st.add_vertex(Vector3(cos(a) * 0.12, ring * 0.2, sin(a) * 0.12))
	for ring in 8:
		for side in 12:
			var a := ring * 12 + side
			var b := ring * 12 + (side + 1) % 12
			for index in [a, b, a + 12, b, b + 12, a + 12]:
				st.add_index(index)
	var tube := MeshInstance3D.new()
	tube.mesh = st.commit()
	tube.skin = _skeleton.create_skin_from_rest_transforms()
	tube.material_override = _flat(Color(0.7, 0.3, 0.7))
	(tube.material_override as StandardMaterial3D).cull_mode = BaseMaterial3D.CULL_DISABLED
	_skeleton.add_child(tube)
	tube.skeleton = NodePath("..")

func _add(p_mesh: Mesh, p_at: Transform3D, p_material: Material) -> MeshInstance3D:
	var node := MeshInstance3D.new()
	node.mesh = p_mesh
	node.transform = p_at
	node.material_override = p_material
	add_child(node)
	return node

func _flat(p_color: Color) -> StandardMaterial3D:
	var material := StandardMaterial3D.new()
	material.albedo_color = p_color
	material.roughness = 0.8
	return material

func _shader(p_code: String) -> ShaderMaterial:
	var material := ShaderMaterial.new()
	material.shader = Shader.new()
	material.shader.code = p_code
	return material

func _pose(p_frame: int) -> void:
	var t := p_frame / 60.0
	var move := _arg("move", "pan")
	var at := Vector3(0, 1.5, 1.5)
	var turn := 0.0
	match move:
		"pan":
			turn = sin(t * 1.2) * 0.3
		"walk":
			at += Vector3(sin(t) * 1.0, 0.03 * sin(t * 9.0), -t * 0.8)
		"stop":
			turn = sin(mini(p_frame, _frames / 2) / 60.0 * 1.2) * 0.3
	_cam.transform = Transform3D(Basis(Vector3.UP, turn) * Basis(Vector3.RIGHT, -0.1), at)
	if _spin == null:
		return
	_spin.transform = Transform3D(Basis(Vector3(0.3, 1, 0).normalized(), t * 3.0), Vector3(0.3, 0.8, -2.6))
	_slide.transform = Transform3D(Basis(), Vector3(sin(t * 4.0) * 1.5, 1.7, -5.5))
	_skeleton.set_bone_pose_rotation(1, Quaternion(Vector3(0, 0, 1), sin(t * 6.0) * 0.9))
	if _steps:
		_pose_steps(p_frame)
		return
	for i in _flock.instance_count:
		if _flock.instance_count > 24: # Rows that slide past each other.
			var row := i / 100
			_flock.set_instance_transform(i, Transform3D(Basis(), Vector3((i % 100 - 50) * 0.35 + sin(t * 4.0 + row) * 1.5, 0.15 + (row % 6) * 0.35, -6.0 - row * 0.5)))
			continue
		var a := t * 2.0 + TAU * i / _flock.instance_count
		_flock.set_instance_transform(i, Transform3D(Basis(), Vector3(cos(a) * 2.6, 2.6 + 0.3 * sin(a * 3.0), -6.0 + sin(a) * 2.0)))

func _step_place(p_index: int, p_step: int) -> Vector3:
	var a := p_step * STEP_FRAMES / 60.0 * 2.0 + TAU * p_index / _flock.instance_count
	return Vector3(cos(a) * 2.6, 2.6 + 0.3 * sin(a * 3.0), -6.0 + sin(a) * 2.0)

func _pose_steps(p_frame: int) -> void:
	var step := p_frame / STEP_FRAMES
	var share := float(p_frame % STEP_FRAMES) / STEP_FRAMES
	var written := _arg("steps", "uniform") == "written"
	if not written:
		_steps.set_shader_parameter("share_before", _steps.get_shader_parameter("share") if p_frame > 0 else share)
		_steps.set_shader_parameter("share", share)
		if p_frame % STEP_FRAMES != 0:
			return
	for i in _flock.instance_count:
		var from := _step_place(i, step)
		var to := _step_place(i, step + 1)
		_flock.set_instance_transform(i, Transform3D(Basis(), from.lerp(to, share) if written else to))
		var way := Vector3() if written else to - from
		_flock.set_instance_custom_data(i, Color(way.x, way.y, way.z))

func _process(_delta: float) -> void:
	if embedded:
		_frame += 1
		_pose(_frame)
		return
	if _frame > 0 and _frame > _frames - _save:
		var image := get_viewport().get_texture().get_image()
		image.save_png("%s/%s_%03d.png" % [_arg("out", "user://"), _arg("mode", "gsr2"), _frame])
	if _frame > 8 and RenderingServer.has_method("get_perf_feature_counters"):
		_fewest_moving = mini(_fewest_moving, RenderingServer.call("get_perf_feature_counters").get("object_motion_draws", 0))
	if _args.has("times") and _frame > _frames / 2:
		_read_times()
	if _frame >= _frames:
		_finish()
		return
	_frame += 1
	_pose(_frame)

func _read_times() -> void:
	_time_frames += 1
	var rd := RenderingServer.get_rendering_device()
	var count := rd.get_captured_timestamps_count()
	for i in count - 1:
		var span := (rd.get_captured_timestamp_gpu_time(i + 1) - rd.get_captured_timestamp_gpu_time(i)) / 1000000.0
		var pass_name := rd.get_captured_timestamp_name(i)
		_times[pass_name] = _times.get(pass_name, 0.0) + span

func _finish() -> void:
	set_process(false)
	for pass_name in _times:
		print("UPSCALING_TIME %s %.3f" % [pass_name, _times[pass_name] / _time_frames])
	var mode := _arg("mode", "gsr2")
	var ok := true
	var line := "UPSCALING %s mode=%s scale=%.3f" % [_arg("move", "pan"), mode, get_viewport().scaling_3d_scale]
	if RenderingServer.has_method("get_perf_feature_counters"):
		var counters: Dictionary = RenderingServer.call("get_perf_feature_counters")
		if _args.has("crowd"):
			print("UPSCALING_COUNTERS ", counters)
		for key in ["temporal_upscales", "object_motion_draws", "object_motion_listed"]:
			line += " %s=%d" % [key, counters.get(key, -1)]
		if mode in ["gsr2", "fsr2", "metalfx"]:
			ok = counters.get("temporal_upscales", 0) > 0 and (_args.has("no-movers") or _fewest_moving >= 5)
			line += " fewest_moving=%d" % _fewest_moving
	print(line)
	print("PHONE_SCENE mobile_upscaling ", "PASS" if ok else "FAIL")
	get_tree().quit(0 if ok else 1)
