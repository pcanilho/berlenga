extends Node3D
# Animated crowds on a MultiMesh (docs/ideas/mobile-animated-crowds.md) against one Skeleton3D + AnimationPlayer per
# character. A nine-bone figure walks, runs or idles; the crowd mode bakes its clips once (BakedBoneAnimation) and draws
# every figure from one MultiMesh whose bone records a GPU pass writes each frame.
#
# godot --path docs/bench/crowds --rendering-driver vulkan -- [options]   (Mobile renderer by default)
#   --mode=crowd       one animated MultiMesh (default)
#   --mode=skeleton    one Skeleton3D, MeshInstance3D and AnimationPlayer per figure (reference)
#   --mode=static      unanimated MultiMesh of the same figures in rest pose (cost floor)
#   --grid=N           N x N figures (default 3)
#   --fps=N            baked frames a second (default 60; the pass curves between them)
#   --bones=N          bones of the rig, at least its own 9; the rest skin nothing (default 9)
#   --pose-px=P        pixels a figure's pose may lag by before it is written again (default: the project's 0.25; 0: every
#                      figure, every frame)
#   --time=T           freeze every clock at T seconds (match runs; default: play)
#   --tick=S           move the crowd's clock S seconds every frame, whatever the frame takes: two runs then show the
#                      same moment in the same frame (compare --pose-px stills)
#   --pan=DEG          turns the camera that much every frame (figures coming into view)
#   --blend=W          figures blend walk to run by W on the shared phase (crowd and skeleton)
#   --impostor=P       far figures as cards (docs/ideas/crowd-impostors.md): on (default: the mesh gives way at the
#                      project's crowd_impostor_pixels), off, or the height in pixels; 1000 draws every figure as a card
#   --no-fade          the change over is a cut
#   --height=P         a far camera: the nearest figures stand about P pixels tall
#   --lamp=T           a lamp above the crowd, moving; T seconds along its way (-1: with the clock)
#   --probe            a mirror ball under a reflection probe behind the crowd
#   --linear           no tone curve: the means of two stills can be compared
#   --atlas=path.png   save the first layer of the cards' picture
#   --taa              TAA on (two motion-vector halves)
#   --detail=N         subdivides the figure N times finer (3: 14,580 triangles, past the cluster culling threshold)
#   --scale=S          crowd node scale (culling checks: compare with the MultiMesh cull off)
#   --frames=N         frames before the capture (default 40)
#   --out=path.png     save the last frame
#   --check-ref=path   PSNR of the last frame against a still: CROWD_MATCH psnr=... PASS/FAIL (40 dB)
#   --lod-bias=B       mesh LOD bias on the figures (LOD runs)
#   --pt=SPP           path traced at SPP samples a pixel (Forward+)
#   --inside           the camera stands in the middle of the crowd, most of it out of view (per-figure culling)
#   --steps=N          a simulation of N steps a second walks every figure; the GPU blends its places in between
#   --no-between       with --steps: the script blends them itself, every frame
#   --passes           the GPU time of every pass, ms a frame over the frames that count (CROWD_PASS); costs a little
#   --laps=N           with --impostor=off,16,32: the sizes in turn, N times over in one launch, 240 frames each, the last
#                      150 counted (CROWD_LAP a size, and with --passes a CROWD_LAP_PASS a pass)
#   --load=MS          a picture drawn beside the crowd every frame, always the same work: a card that waits between frames
#                      lowers its clock, so the cheaper row looks dearer. The work is set in the warm-up to take about MS;
#                      take more than a frame's time under a frame cap. Its time (load_ms) must agree between the sizes.
#   --warmup=S         seconds played before the frames that count (default 2; 0 with --out or --check-ref): start-up
#                      hitches last longer than a few hundred fast frames
# Prints CROWD_COST over the last half of the frames, or as many past the warm-up: frame_ms is the median time from one
# frame to the next (vsync off: the real cost, whoever waits for whom), with its 99th percentile and slowest; cpu_ms and
# gpu_ms the mean render CPU and the viewport's GPU time; gpu_all_ms the GPU time from the frame's first pass to its last,
# with the pose pass, which runs ahead of the viewport's timer (Forward+ and Mobile); script_ms the bench script's own.
# CROWD_POSED: figures whose bones were written a frame, and the bytes of bone data that is (80 a bone on Forward+ and
# Mobile, 48 on Compatibility).
# Not Performance.TIME_PROCESS: that is the slowest frame of the last whole second.

const BONES := ["hips", "spine", "head", "l_thigh", "l_shin", "r_thigh", "r_shin", "l_arm", "r_arm"]
const PARENT := [-1, 0, 1, 0, 3, 0, 5, 1, 1]
# Rest offsets from the parent (metres): a 1.75 m figure.
const REST := [Vector3(0, 0.95, 0), Vector3(0, 0.12, 0), Vector3(0, 0.5, 0), Vector3(-0.1, -0.02, 0), Vector3(0, -0.45, 0),
		Vector3(0.1, -0.02, 0), Vector3(0, -0.45, 0), Vector3(-0.22, 0.42, 0), Vector3(0.22, 0.42, 0)]
const CLIPS := ["walk", "run", "idle"]
const SPACING := 1.4

var mode := "crowd"
var grid := 3
var freeze := -1.0
var tick := 0.0
var pan := 0.0
var bake_fps := 60.0
var bones := 9
var posed := 0.0
var posed_max := 0
var blend := 0.0
var taa := false
var frames := 40
var detail := 1
var node_scale := 1.0
var out := ""
var check_ref := ""
var lod_bias := 1.0
var n := 0
var cpu_ms := 0.0
var gpu_ms := 0.0
var script_ms := 0.0
var draws := 0.0
var tris := 0.0 # As drawn, camera and shadows; the GPU cull of Forward+ and Mobile is not in it.
var gpu_all_ms := 0.0
var gpu_all_samples := 0
var warmup := -1.0
var passes := false
var steps := 0.0
var between := true
var step_due := 0.0
var set_calls := 0
var walk_starts: Array[Transform3D] = []
var walk_ends: Array[Transform3D] = []
var pass_ms := {}
var start_us := 0
var last_us := 0
var frame_ms: Array[float] = []
var samples := 0
var mm: MultiMesh
var players: Array[AnimationPlayer] = []
var player_clip: Array[int] = []
var player_offset: Array[float] = []
var library: AnimationLibrary
var pt := 0
var inside := false
var impostor := "on"
var impostor_fade := true
var height := 0.0
var lamp_at := -2.0
var lamp: OmniLight3D
var atlas := ""
var clothes := true
var probe := false
const LAP := 240
const LAP_SETTLE := 90
var laps := 0
var lap_sizes: PackedStringArray = []
var lap_at := 0
var lap_ms := {} # size -> {pass: ms}, summed over its frames
var lap_frames := {}
var load_target := 0.0
var load_rounds := 100
var load_material: ShaderMaterial
var load_view: SubViewport
var load_tuned := 0
var linear := false

func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--mode="): mode = a.substr(7)
		elif a.begins_with("--bones="): bones = int(a.substr(8))
		elif a.begins_with("--pose-px="): ProjectSettings.set_setting("rendering/mesh_lod/lod_change/crowd_pose_threshold_pixels", float(a.substr(10)))
		elif a.begins_with("--pan="): pan = float(a.substr(6))
		elif a.begins_with("--tick="): tick = float(a.substr(7))
		elif a.begins_with("--steps="): steps = float(a.substr(8))
		elif a == "--no-between": between = false
		elif a.begins_with("--grid="): grid = int(a.substr(7))
		elif a.begins_with("--fps="): bake_fps = float(a.substr(6))
		elif a.begins_with("--time="): freeze = float(a.substr(7))
		elif a.begins_with("--blend="): blend = float(a.substr(8))
		elif a == "--taa": taa = true
		elif a.begins_with("--frames="): frames = int(a.substr(9))
		elif a == "--passes":
			passes = true
			RenderingServer.set_frame_profiling_enabled(true)
		elif a.begins_with("--warmup="): warmup = float(a.substr(9))
		elif a.begins_with("--out="): out = a.substr(6)
		elif a.begins_with("--check-ref="): check_ref = a.substr(12)
		elif a.begins_with("--lod-bias="): lod_bias = float(a.substr(11))
		elif a.begins_with("--detail="): detail = maxi(1, int(a.substr(9)))
		elif a.begins_with("--pt="): pt = int(a.substr(5))
		elif a == "--inside": inside = true
		elif a.begins_with("--impostor="): impostor = a.substr(11)
		elif a.begins_with("--laps="): laps = int(a.substr(7))
		elif a.begins_with("--load="): load_target = float(a.substr(7))
		elif a == "--no-fade": impostor_fade = false
		elif a.begins_with("--height="): height = float(a.substr(9))
		elif a.begins_with("--lamp="): lamp_at = float(a.substr(7))
		elif a == "--linear": linear = true
		elif a == "--probe": probe = true
		elif a.begins_with("--atlas="): atlas = a.substr(8)
		elif a.begins_with("--scale="): node_scale = float(a.substr(8))
	if laps > 0:
		lap_sizes = impostor.split(",")
		impostor = "on" # The cards are baked whatever comes first.
	if load_target > 0.0:
		_add_load()
	if warmup < 0.0:
		warmup = 2.0 if out.is_empty() and check_ref.is_empty() else 0.0
	RenderingServer.viewport_set_measure_render_time(get_viewport().get_viewport_rid(), true)
	get_viewport().use_taa = taa
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color(0.55, 0.68, 0.85)
	env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.ambient_light_color = Color(0.45, 0.5, 0.6)
	env.tonemap_mode = Environment.TONE_MAPPER_LINEAR if linear else Environment.TONE_MAPPER_AGX
	if pt > 0:
		env.pathtracing_enabled = true
		env.pathtracing_samples_per_pixel = pt
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-50, 30, 0)
	sun.shadow_enabled = true
	add_child(sun)
	var ground := MeshInstance3D.new()
	var pm := PlaneMesh.new()
	pm.size = Vector2(400, 400)
	var gm := StandardMaterial3D.new()
	gm.albedo_color = Color(0.35, 0.33, 0.3)
	pm.material = gm
	ground.mesh = pm
	add_child(ground)
	var cam := Camera3D.new()
	var depth := grid * SPACING
	cam.position = Vector3(0, 1.6 + depth * 0.25, 3.2 + depth * 0.15)
	cam.rotation_degrees = Vector3(-14 - minf(depth, 30.0) * 0.4, 0, 0)
	cam.far = 500.0
	add_child(cam)
	if height > 0.0: # 1.75 m tall figures.
		var distance := 1.75 * get_viewport().get_visible_rect().size.y / (height * 2.0 * tan(deg_to_rad(cam.fov * 0.5)))
		var up := 1.0 + distance * 0.3
		cam.position = Vector3(0, up, sqrt(maxf(distance * distance - up * up, 1.0)))
		cam.rotation = Vector3(-atan2(up, cam.position.z + depth * 0.25), 0, 0)
	if lamp_at > -2.0:
		lamp = OmniLight3D.new()
		lamp.omni_range = 40.0
		lamp.light_energy = 6.0
		lamp.light_color = Color(1.0, 0.7, 0.4)
		add_child(lamp)
		_move_lamp(maxf(lamp_at, 0.0))
		sun.light_energy = 0.15

	if probe:
		var ball := MeshInstance3D.new()
		var sphere := SphereMesh.new()
		sphere.radius = 6.0
		sphere.height = 12.0
		var mirror := StandardMaterial3D.new()
		mirror.metallic = 1.0
		mirror.roughness = 0.0
		sphere.material = mirror
		ball.mesh = sphere
		ball.position = Vector3(0, 6, -depth - 4.0)
		add_child(ball)
		var captured := ReflectionProbe.new()
		captured.size = Vector3(400, 200, 400)
		captured.max_distance = 400.0
		captured.position = ball.position
		captured.update_mode = ReflectionProbe.UPDATE_ALWAYS
		captured.cull_mask = 1
		ball.layers = 2
		cam.cull_mask = 3
		add_child(captured)

	library = _clips()
	var mesh := _figure_mesh()
	var mat := StandardMaterial3D.new()
	mat.vertex_color_use_as_albedo = true
	mat.vertex_color_is_srgb = true
	mat.roughness = 0.6
	if inside:
		cam.position = Vector3(0.6, 1.7, -depth * 0.5)
		cam.rotation_degrees = Vector3(-4, 25, 0)
	if mode == "skeleton":
		mesh.surface_set_material(0, mat)
		for i in grid * grid:
			_add_skeleton_figure(mesh, i)
	elif mode == "static":
		mesh.surface_set_material(0, mat)
		var smm := MultiMesh.new()
		smm.transform_format = MultiMesh.TRANSFORM_3D
		smm.mesh = mesh
		smm.instance_count = grid * grid
		for i in grid * grid:
			smm.set_instance_transform(i, _placement(i))
		var smi := MultiMeshInstance3D.new()
		smi.multimesh = smm
		smi.lod_bias = lod_bias
		add_child(smi)
	else:
		mat.use_particle_trails = true # Instance bones skin through the trail variant.
		mesh.surface_set_material(0, mat)
		var baked := _bake(mesh)
		mm = MultiMesh.new()
		mm.mesh = mesh
		mm.baked_animation = baked
		if impostor != "off":
			_bake_impostor(mesh, baked)
		mm.set_animated_instance_count(grid * grid)
		var walk := baked.find_clip("walk")
		var run := baked.find_clip("run")
		for i in grid * grid:
			var c := _clip_of(i)
			var bc := run if (blend > 0.0 and c == walk) else -1
			mm.set_animated_instance(i, _placement(i), c, _offset_of(i), 1.0, bc, blend if bc >= 0 else 0.0)
		if freeze >= 0.0 or tick > 0.0:
			mm.animation_speed = 0.0
			mm.animation_time = maxf(freeze, 0.0)
		var mi := MultiMeshInstance3D.new()
		mi.multimesh = mm
		mi.scale = Vector3.ONE * node_scale
		mi.lod_bias = lod_bias
		add_child(mi)

# Work that never changes, in a picture of its own.
func _add_load() -> void:
	load_view = SubViewport.new()
	load_view.size = Vector2i(1024, 1024)
	load_view.disable_3d = true
	load_view.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	var shader := Shader.new()
	shader.code = """shader_type canvas_item;
uniform int rounds;
void fragment() {
	vec2 z = UV;
	for (int i = 0; i < rounds; i++) {
		z = fract(sin(vec2(dot(z, vec2(12.9, 78.2)), dot(z, vec2(39.3, 11.1)))) * 43.7);
	}
	COLOR = vec4(z, 0.0, 1.0);
}"""
	load_material = ShaderMaterial.new()
	load_material.shader = shader
	load_material.set_shader_parameter("rounds", load_rounds)
	var rect := ColorRect.new()
	rect.size = Vector2(load_view.size)
	rect.material = load_material
	load_view.add_child(rect)
	add_child(load_view)
	RenderingServer.viewport_set_measure_render_time(load_view.get_viewport_rid(), true)

# In the warm-up: twenty frames for a number of rounds to show in the time read back, then towards the target.
func _tune_load() -> void:
	load_tuned += 1
	if load_tuned % 20 != 0:
		return
	var ms := RenderingServer.viewport_get_measured_render_time_gpu(load_view.get_viewport_rid())
	if ms > 0.0:
		load_rounds = clampi(roundi(load_rounds * clampf(load_target / ms, 0.25, 4.0)), 1, 200000)
		load_material.set_shader_parameter("rounds", load_rounds)

func _set_lap() -> void:
	var size := lap_sizes[lap_at % lap_sizes.size()]
	mm.impostor_pixels = 0.0 if size == "off" else float(size)

# One frame of a lap. False when the last lap is over.
func _lap(rd: RenderingDevice) -> bool:
	var at := n % LAP
	if at == 0:
		lap_at += 1
		if lap_at >= laps * lap_sizes.size():
			return false
		_set_lap()
	if at < LAP_SETTLE:
		return true
	var size := lap_sizes[lap_at % lap_sizes.size()]
	if not lap_ms.has(size):
		lap_ms[size] = {}
		lap_frames[size] = 0
	var sums: Dictionary = lap_ms[size]
	lap_frames[size] += 1
	sums["crowd"] = sums.get("crowd", 0.0) + RenderingServer.viewport_get_measured_render_time_gpu(get_viewport().get_viewport_rid())
	if load_view:
		sums["load"] = sums.get("load", 0.0) + RenderingServer.viewport_get_measured_render_time_gpu(load_view.get_viewport_rid())
	if passes and rd:
		for i in rd.get_captured_timestamps_count() - 1:
			var pass_name := "pass " + rd.get_captured_timestamp_name(i)
			sums[pass_name] = sums.get(pass_name, 0.0) + (rd.get_captured_timestamp_gpu_time(i + 1) - rd.get_captured_timestamp_gpu_time(i)) / 1.0e6
	return true

func _print_laps() -> void:
	for size in lap_sizes:
		var sums: Dictionary = lap_ms[size]
		var count: float = lap_frames[size]
		print("CROWD_LAP size=%s crowd_ms=%.3f load_ms=%.3f frames=%d" % [size, sums["crowd"] / count, sums.get("load", 0.0) / count, count])
	if passes:
		var names := {}
		for size in lap_sizes:
			names.merge(lap_ms[size])
		for key in names:
			var row := PackedStringArray()
			var most := 0.0
			for size in lap_sizes:
				var ms: float = lap_ms[size].get(key, 0.0) / lap_frames[size]
				most = maxf(most, ms)
				row.append("%s=%.3f" % [size, ms])
			if key.begins_with("pass ") and most >= 0.002:
				print("CROWD_LAP_PASS %-40s %s" % [key.substr(5), " ".join(row)])
	print("CROWD_LAPS done load_rounds=%d" % load_rounds)

func _move_lamp(t: float) -> void:
	lamp.position = Vector3(12.0 * sin(t), 3.0, -10.0 + 8.0 * cos(t * 0.7))

func _bake_impostor(mesh: Mesh, baked: BakedBoneAnimation) -> void:
	var cards := AnimatedImpostor.new()
	var t0 := Time.get_ticks_usec()
	var err := cards.bake(mesh, baked)
	print("CROWD_IMPOSTOR err=%d ms=%.0f frame_size=%d bytes=%d coverage=%.2f" % [err, (Time.get_ticks_usec() - t0) / 1000.0, cards.frame_size, cards.get_texture_memory(), cards.get_card_coverage()])
	if err == OK and not atlas.is_empty():
		var picture: Image = cards.get_albedo_images()[0]
		if picture.is_compressed():
			picture = picture.duplicate()
			picture.decompress()
		picture.save_png(atlas)
	baked.impostor = cards
	mm.impostor_fade = impostor_fade
	if impostor != "on":
		mm.impostor_pixels = float(impostor)

# Each figure's clip and start offset (seconds), the same in every mode.
func _clip_of(i: int) -> int:
	return i % 3 if blend <= 0.0 else 0
func _offset_of(i: int) -> float:
	return fmod(0.37 * i, 2.0)

func _placement(i: int) -> Transform3D:
	var x := (float(i % grid) - (grid - 1) * 0.5) * SPACING
	var z := -float(i / grid) * SPACING
	return Transform3D(Basis(Vector3.UP, 0.3 * sin(i * 1.7)), Vector3(x, 0, z))

func _skeleton() -> Skeleton3D:
	var sk := Skeleton3D.new()
	for b in BONES.size():
		sk.add_bone(BONES[b])
		if PARENT[b] >= 0:
			sk.set_bone_parent(b, PARENT[b])
		sk.set_bone_rest(b, Transform3D(Basis(), REST[b]))
		sk.set_bone_pose_position(b, REST[b])
	for k in range(BONES.size(), bones): # Fingers, twist and face bones of a real rig: posed, and skinning nothing here.
		var b := sk.add_bone("extra_%d" % k)
		sk.set_bone_parent(b, 2)
		sk.set_bone_rest(b, Transform3D.IDENTITY)
	return sk

func _bone_origin(b: int) -> Vector3:
	var p := Vector3()
	var k := b
	while k >= 0:
		p += REST[k]
		k = PARENT[k]
	return p

# Boxes per bone, rigid except the knees and the waist, which blend two bones. Indexed and with LODs, as the GPU
# MultiMesh cull and LOD bands expect.
func _figure_mesh() -> ArrayMesh:
	var st := SurfaceTool.new()
	st.set_skin_weight_count(SurfaceTool.SKIN_4_WEIGHTS)
	st.begin(Mesh.PRIMITIVE_TRIANGLES)
	# bone, centre offset from its origin, half size, blend bone below (or -1)
	var parts := [
		[0, Vector3(0, 0.02, 0), Vector3(0.17, 0.1, 0.1), -1],
		[1, Vector3(0, 0.22, 0), Vector3(0.2, 0.24, 0.11), 0],
		[2, Vector3(0, 0.12, 0), Vector3(0.1, 0.12, 0.11), -1],
		[3, Vector3(0, -0.22, 0), Vector3(0.07, 0.23, 0.07), -1],
		[4, Vector3(0, -0.24, 0.01), Vector3(0.06, 0.24, 0.06), 3],
		[5, Vector3(0, -0.22, 0), Vector3(0.07, 0.23, 0.07), -1],
		[6, Vector3(0, -0.24, 0.01), Vector3(0.06, 0.24, 0.06), 5],
		[7, Vector3(0, -0.28, 0), Vector3(0.05, 0.28, 0.05), -1],
		[8, Vector3(0, -0.28, 0), Vector3(0.05, 0.28, 0.05), -1],
	]
	for p in parts:
		if clothes:
			st.set_color([Color(0.15, 0.2, 0.4), Color(0.7, 0.2, 0.15), Color(0.75, 0.55, 0.4), Color(0.15, 0.2, 0.4), Color(0.1, 0.1, 0.12),
					Color(0.15, 0.2, 0.4), Color(0.1, 0.1, 0.12), Color(0.8, 0.75, 0.6), Color(0.8, 0.75, 0.6)][p[0]])
		_box(st, p[0], _bone_origin(p[0]) + p[1], p[2], p[3])
	st.index()
	st.generate_normals()
	var base := st.commit()
	# Rebuild with automatic LODs (ImporterMesh), so --lod-bias runs exercise the LOD bands.
	var im := ImporterMesh.new()
	var arrays := base.surface_get_arrays(0)
	im.add_surface(Mesh.PRIMITIVE_TRIANGLES, arrays)
	im.generate_lods(25.0, 60.0, [])
	return im.get_mesh()

# A box subdivided 3 x 6 x 3 (times --detail), so a blended part bends smoothly and LODs have something to reduce.
func _box(st: SurfaceTool, bone: int, c: Vector3, h: Vector3, blend_bone: int) -> void:
	var div := Vector3i(3, 6, 3) * detail
	for axis in 3:
		for sgn in [-1.0, 1.0]:
			var u_axis := (axis + 1) % 3
			var v_axis := (axis + 2) % 3
			var nu: int = div[u_axis]
			var nv: int = div[v_axis]
			for iu in nu:
				for iv in nv:
					var q := []
					for d in [Vector2i(0, 0), Vector2i(1, 0), Vector2i(1, 1), Vector2i(0, 1)]:
						var p := Vector3()
						p[axis] = sgn
						p[u_axis] = -1.0 + 2.0 * float(iu + d.x) / nu
						p[v_axis] = -1.0 + 2.0 * float(iv + d.y) / nv
						q.append(c + p * h)
					var order := [0, 1, 2, 0, 2, 3] if sgn < 0.0 else [0, 2, 1, 0, 3, 2] # Clockwise from outside.
					for k in order:
						var v: Vector3 = q[k]
						var w := 1.0
						if blend_bone >= 0:
							# Top quarter of the part blends into the bone above (knee, waist).
							var t := clampf(((v.y - c.y) / h.y - 0.5) / 0.5, 0.0, 1.0)
							w = 1.0 - 0.5 * t
						st.set_bones(PackedInt32Array([bone, maxi(blend_bone, 0), 0, 0]))
						st.set_weights(PackedFloat32Array([w, 1.0 - w, 0.0, 0.0]))
						st.add_vertex(v)

# walk 1.0 s, run 0.64 s, idle 2.4 s, all looping: rotation keys every 1/12 of the cycle, cubic.
func _clips() -> AnimationLibrary:
	var lib := AnimationLibrary.new()
	var specs := {"walk": [1.0, 0.45, 0.35, 0.03], "run": [0.64, 0.8, 0.7, 0.06], "idle": [2.4, 0.04, 0.06, 0.01]}
	for name in CLIPS:
		var s: Array = specs[name]
		var length: float = s[0]
		var a := Animation.new()
		a.length = length
		a.loop_mode = Animation.LOOP_LINEAR
		var tracks := {}
		for b in BONES:
			var t := a.add_track(Animation.TYPE_ROTATION_3D)
			a.track_set_path(t, NodePath("Skeleton3D:" + b))
			a.track_set_interpolation_type(t, Animation.INTERPOLATION_CUBIC)
			tracks[b] = t
		var hip_t := a.add_track(Animation.TYPE_POSITION_3D)
		a.track_set_path(hip_t, NodePath("Skeleton3D:hips"))
		for k in 13:
			var ph := float(k) / 12.0
			var time := ph * length
			var sw := sin(TAU * ph)
			var leg: float = s[1]
			var arm: float = s[2]
			var rot := {
				"hips": Quaternion(Vector3.UP, 0.1 * sw * leg),
				"spine": Quaternion(Vector3.RIGHT, 0.05 + 0.04 * leg),
				"head": Quaternion(Vector3.RIGHT, -0.05),
				"l_thigh": Quaternion(Vector3.RIGHT, leg * sw),
				"r_thigh": Quaternion(Vector3.RIGHT, -leg * sw),
				"l_shin": Quaternion(Vector3.RIGHT, -leg * maxf(0.0, -cos(TAU * ph)) * 1.2),
				"r_shin": Quaternion(Vector3.RIGHT, -leg * maxf(0.0, cos(TAU * ph)) * 1.2),
				"l_arm": Quaternion(Vector3.RIGHT, -arm * sw) * Quaternion(Vector3.BACK, -0.08),
				"r_arm": Quaternion(Vector3.RIGHT, arm * sw) * Quaternion(Vector3.BACK, 0.08),
			}
			for b in BONES:
				a.rotation_track_insert_key(tracks[b], time, rot[b])
			a.position_track_insert_key(hip_t, time, REST[0] + Vector3(0, s[3] * cos(2.0 * TAU * ph), 0))
		lib.add_animation(name, a)
	return lib

func _rig(mesh: Mesh) -> Node3D:
	var root := Node3D.new()
	var sk := _skeleton()
	sk.name = "Skeleton3D"
	root.add_child(sk)
	var mi := MeshInstance3D.new()
	mi.name = "Mesh"
	mi.mesh = mesh
	mi.lod_bias = lod_bias
	sk.add_child(mi)
	mi.skeleton = NodePath("..")
	var ap := AnimationPlayer.new()
	ap.name = "AnimationPlayer"
	root.add_child(ap)
	ap.add_animation_library("", library)
	return root

func _bake(mesh: Mesh) -> BakedBoneAnimation:
	var rig := _rig(mesh)
	add_child(rig)
	var baked := BakedBoneAnimation.new()
	var t0 := Time.get_ticks_usec()
	var err := baked.bake(rig.get_node("Skeleton3D/Mesh"), rig.get_node("AnimationPlayer"), PackedStringArray(CLIPS), bake_fps)
	print("CROWD_BAKE err=%d bones=%d frames=%d clips=%d floats=%d ms=%.1f bounds=%s" % [err, baked.bone_count, baked.get_frame_count(), baked.get_clip_count(), baked.frames.size(), (Time.get_ticks_usec() - t0) / 1000.0, baked.bounds])
	rig.queue_free()
	return baked

func _add_skeleton_figure(mesh: Mesh, i: int) -> void:
	var rig := _rig(mesh)
	rig.transform = _placement(i)
	add_child(rig)
	var ap: AnimationPlayer = rig.get_node("AnimationPlayer")
	var c := _clip_of(i)
	players.append(ap)
	player_clip.append(c)
	player_offset.append(_offset_of(i))
	if blend > 0.0:
		# The crowd's blend: both clips on walk's normalised phase, weighted. An AnimationTree would do the same with a
		# sync blend; set the pose by hand so the reference is exact.
		ap.active = false
	else:
		ap.play(CLIPS[c])
		ap.seek(_offset_of(i), true)
		if freeze >= 0.0:
			ap.pause()
			ap.seek(fposmod(freeze + _offset_of(i), library.get_animation(CLIPS[c]).length), true)

# Blended reference pose: walk and run sampled at walk's phase, local poses lerped (rotations slerped).
func _blend_pose(ap: AnimationPlayer, t: float) -> void:
	var walk := library.get_animation("walk")
	var run := library.get_animation("run")
	var ph := fposmod(t / walk.length, 1.0)
	var sk: Skeleton3D = ap.get_parent().get_node("Skeleton3D")
	for b in BONES.size():
		var path := NodePath("Skeleton3D:" + BONES[b])
		var tw := walk.find_track(path, Animation.TYPE_ROTATION_3D)
		var tr := run.find_track(path, Animation.TYPE_ROTATION_3D)
		var qa := walk.rotation_track_interpolate(tw, ph * walk.length)
		var qb := run.rotation_track_interpolate(tr, ph * run.length)
		sk.set_bone_pose_rotation(b, qa.slerp(qb, blend))
	var pw := walk.find_track(NodePath("Skeleton3D:hips"), Animation.TYPE_POSITION_3D)
	var pr := run.find_track(NodePath("Skeleton3D:hips"), Animation.TYPE_POSITION_3D)
	sk.set_bone_pose_position(0, walk.position_track_interpolate(pw, ph * walk.length).lerp(run.position_track_interpolate(pr, ph * run.length), blend))

func _process(delta: float) -> void:
	n += 1
	if mm and tick > 0.0:
		mm.animation_time = n * tick
	if lamp and lamp_at < 0.0:
		_move_lamp(n / 60.0)
	if pan != 0.0:
		get_viewport().get_camera_3d().rotate_y(deg_to_rad(pan))
	var t0 := Time.get_ticks_usec()
	if start_us == 0:
		start_us = t0
	if blend > 0.0 and not players.is_empty():
		var t := freeze if freeze >= 0.0 else n * delta
		for i in players.size():
			_blend_pose(players[i], t + player_offset[i])
	var warm := t0 - start_us >= warmup * 1e6
	var rd := RenderingServer.get_rendering_device()
	if rd:
		_sample_gpu_frame(rd, warm and samples > 0)
		rd.capture_timestamp("crowd_frame")
	if mm and steps > 0.0:
		_walk(delta)
	if load_view and not warm:
		_tune_load()
	if laps > 0:
		if not warm:
			n = -1 # The first lap begins once the start is over.
			lap_at = -1
		elif not _lap(rd):
			set_process(false)
			_print_laps()
			get_tree().quit()
		return
	if n > frames / 2 and warm:
		if samples > 0:
			frame_ms.append((t0 - last_us) / 1000.0)
		last_us = t0
		script_ms += (Time.get_ticks_usec() - t0) / 1000.0
		var vp := get_viewport().get_viewport_rid()
		cpu_ms += RenderingServer.viewport_get_measured_render_time_cpu(vp) + RenderingServer.get_frame_setup_time_cpu()
		gpu_ms += RenderingServer.viewport_get_measured_render_time_gpu(vp)
		draws += RenderingServer.viewport_get_render_info(vp, RenderingServer.VIEWPORT_RENDER_INFO_TYPE_VISIBLE, RenderingServer.VIEWPORT_RENDER_INFO_DRAW_CALLS_IN_FRAME)
		for pass_type in [RenderingServer.VIEWPORT_RENDER_INFO_TYPE_VISIBLE, RenderingServer.VIEWPORT_RENDER_INFO_TYPE_SHADOW]:
			tris += RenderingServer.viewport_get_render_info(vp, pass_type, RenderingServer.VIEWPORT_RENDER_INFO_PRIMITIVES_IN_FRAME)
		if mm:
			var written := RenderingServer.multimesh_get_animation_posed_count(mm.get_rid())
			posed += written
			posed_max = maxi(posed_max, written)
		samples += 1
	if n < frames or not warm or samples < frames / 2:
		return
	set_process(false)
	if samples > 1:
		frame_ms.sort()
		var last := frame_ms.size() - 1
		var gpu_all := "%.3f" % (gpu_all_ms / gpu_all_samples) if gpu_all_samples > 0 else "-"
		for pass_name in pass_ms:
			print("CROWD_PASS %-40s %.3f" % [pass_name, pass_ms[pass_name] / gpu_all_samples])
		if steps > 0.0:
			print("CROWD_STEPS frames=%d placements_sent=%d" % [n, set_calls])
		print("CROWD_COST mode=%s figures=%d frame_ms=%.3f frame_p99=%.3f frame_max=%.3f cpu_ms=%.3f gpu_ms=%.3f gpu_all_ms=%s script_ms=%.3f draws=%.0f tris=%.0f samples=%d" % [mode, grid * grid, frame_ms[last / 2], frame_ms[int(last * 0.99)], frame_ms[last], cpu_ms / samples, gpu_ms / samples, gpu_all, script_ms / samples, draws / samples, tris / samples, samples])
	if mm and samples > 0:
		var bone_bytes := 80 if RenderingServer.get_rendering_device() else 48
		print("CROWD_POSED figures=%d posed=%.1f posed_max=%d bytes=%.0f bytes_all=%d" % [grid * grid, posed / samples, posed_max, posed / samples * mm.baked_animation.bone_count * bone_bytes, grid * grid * mm.baked_animation.bone_count * bone_bytes])
	if mm and mm.get_impostor_distance() >= 0.0:
		print("CROWD_CARDS from=%.1f m" % mm.get_impostor_distance())
	if mm:
		print("CROWD_TIME animation_time=%.4f clip_time0=%.4f" % [mm.animation_time, mm.get_animated_instance_clip_time(0)])
	elif not players.is_empty() and blend <= 0.0:
		print("CROWD_TIME player_position0=%.4f" % players[0].current_animation_position)
	await RenderingServer.frame_post_draw
	if not out.is_empty():
		get_viewport().get_texture().get_image().save_png(out)
		print("saved ", out)
	if not check_ref.is_empty():
		_check_ref()
	get_tree().quit()

# The GPU time of the newest frame read back, from the bench's own timestamp ahead of every pass to the last one.
func _sample_gpu_frame(rd: RenderingDevice, count: bool) -> void:
	var begin := -1
	for i in rd.get_captured_timestamps_count():
		if rd.get_captured_timestamp_name(i) == "crowd_frame":
			begin = rd.get_captured_timestamp_gpu_time(i)
			break
	var i_last := rd.get_captured_timestamps_count() - 1
	if count and begin >= 0 and i_last > 0:
		gpu_all_ms += (rd.get_captured_timestamp_gpu_time(i_last) - begin) / 1.0e6
		gpu_all_samples += 1
	if count and passes and begin >= 0:
		for i in i_last:
			var pass_name := rd.get_captured_timestamp_name(i)
			pass_ms[pass_name] = pass_ms.get(pass_name, 0.0) + (rd.get_captured_timestamp_gpu_time(i + 1) - rd.get_captured_timestamp_gpu_time(i)) / 1.0e6

func _walk(delta: float) -> void:
	step_due += delta * steps
	if step_due >= 1.0:
		step_due -= floorf(step_due)
		mm.advance_animated_instances()
		var way := Vector3(0, 0, 1.4 / steps)
		for i in grid * grid:
			var at := mm.get_animated_instance_transform(i) if walk_ends.is_empty() else walk_ends[i]
			mm.set_animated_instance_transform(i, at.translated_local(way))
		set_calls += 1
		if not between:
			walk_ends.assign(range(grid * grid).map(func(i): return mm.get_animated_instance_transform(i)))
			walk_starts.assign(walk_ends.map(func(t): return t.translated_local(-way)))
	if between:
		mm.animated_instances_fraction = step_due
	elif not walk_ends.is_empty():
		mm.reset_animated_instances_interpolation()
		for i in walk_ends.size():
			mm.set_animated_instance_transform(i, walk_starts[i].interpolate_with(walk_ends[i], step_due))
		set_calls += 1

func _check_ref() -> void:
	var a := get_viewport().get_texture().get_image()
	var b := Image.load_from_file(check_ref)
	if b == null or b.get_size() != a.get_size():
		print("CROWD_MATCH FAIL no reference ", check_ref)
		return
	a.convert(Image.FORMAT_RGB8)
	b.convert(Image.FORMAT_RGB8)
	var da := a.get_data()
	var db := b.get_data()
	var se := 0.0
	var diff_px := 0
	for i in da.size():
		var d := float(da[i]) - float(db[i])
		se += d * d
		if absf(d) > 8.0:
			diff_px += 1
	var mse := se / float(da.size()) / (255.0 * 255.0)
	var p := 99.0 if mse <= 0.0 else 10.0 * log(1.0 / mse) / log(10.0)
	print("CROWD_MATCH psnr=%.2f channels_off_by_8=%d %s" % [p, diff_px, "PASS" if p >= 40.0 else "FAIL"])
