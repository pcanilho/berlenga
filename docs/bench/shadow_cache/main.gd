extends Node3D
# Cached sun shadows (docs/ideas/shadow-caching.md): a field of still casters, some swaying plants (a material whose
# vertices move with TIME) and some boxes that slide, under a sun with four cascades, seen from a camera that walks
# and turns while the sun turns. Everything moves by frame count, so two runs give the same frames; run once with
# the cache on and once off and compare the shots (tools/perf_gate.py --png).
#
#   godot --path docs/bench/shadow_cache --rendering-driver vulkan --fixed-fps 30 -- [options]
#     --cached=0|1      the cascades kept in two parts (near_cascades_cached and far_cascades_cached, and on the
#                       Mobile renderer mobile/cached_shadows, docs/ideas/mobile-shadow-caching.md), 1
#     --mobile-restore=pass|copy  mobile/cached_shadow_restore: the cache written in the moving casters' pass, or copied (pass)
#     --frames=N        frames drawn (240)
#     --shots=F,F,...   frames saved as --out=prefix: prefix_F.png (120,180,239)
#     --res=WxH         (960x540)
#     --casters=N       still boxes and columns over 600 m round the start (3000)
#     --plants=N        swaying plants (400), --movers=N sliding boxes (20)
#     --speed=M         metres the camera walks per frame (0.15), --turn=DEG its turn per frame (0.1)
#     --sun-turn=DEG    the sun's turn per frame (0.002, an hour of daylight a minute at 30 fps is 0.008)
#     --sun-hold=T      cached_sun_turn_texels (the setting's default, 0.35)
#     --stagger=0|1     cached_sun_turn_staggered (the setting's default, 1)
#     --spread=N        cached_sun_turn_spread_frames (the setting's default, 4; 1 draws a turned layer whole)
#     --depth-slack=N   cached_depth_slack_steps (the setting's default, 5; 1 is the old quarter range)
#     --sway=M          the plants' sway at the tip in metres (0.25)
#     --motion-bound=0|1  the plants declare their sway (vertex_motion_bound), so cascades with texels over four
#                       times it cache them (cached_motion_bound), 0
#     --mm-move=F       a MultiMesh with a fixed AABB whose instances move once, at frame F (its shadow must follow)
#     --set=NAME:VALUE,...  settings under rendering/lights_and_shadows/directional_shadow/, such as
#                       far_cascades_every_other_frame:false (every cascade drawn on every frame, the reference for the
#                       cascades kept between frames; run at --fixed-fps 60 for far_cascades_kept_frames 4)
#     --mover-from=F, --mover-to=F  the boxes slide only from frame F, and stop at frame F (0, never)
#     --other-view=N    another world's view draws its own sun shadows on every fourth frame (N, 0 to 3), which the main
#                       view skips. With --mover-to=0 (else each frame's copy under the boxes heals a lost cascade),
#                       --speed=0.02 and --sun-turn=0.0002
#     --beside=KIND     a second view drawn on every frame (docs/ideas/shadow-atlas-per-view.md): `world` has a world and a sun
#                       of its own, `same` shows this world from behind, `probe` is a reflection probe with shadows
#                       updated always. The main view draws as few shadow objects as without it, and with `world` and `same`
#                       the same shots
#     --beside-to=F     it goes at frame F (0, never)
#     --beside-jump=1   `same`: its camera jumps 30 m on every frame, so that it draws all its cascades on each (0)
#     --second-sun=1    a second sun, which `same` does not see: the two views place their cascades differently (0)
#     --splits=N        1, 2 or 4 cascades (4), --shadow-max=M (300), --size=N directional shadow size (4096)
#     --rigged=N        rigged hazels (TreeGenerator, TreeWind3D bones) in --rigged-cells=C MultiMeshes over
#                       --rigged-span=M metres round the start (0, 16, 2000), in a --rigged-wind=U m/s wind (10); their
#                       pose is solved by bench frame. TreeWind3D sets each MultiMesh's vertex_motion_bound from the poses;
#                       --tree-bound=0 clears it every frame (always moving casters, as before the bound)
#   With the engine's --gpu-profile, per-pass GPU times each frame. The log ends with
#   RESULT frame_ms=... and SHADOWS objects=... primitives=... draw_calls=... objects_p95=... objects_max=... (means over the frames after 100: casters count as moving for 90 frames after they are placed).

const SECOND_SUN_LAYER := 1 << 1

var args := {}
var cam: Camera3D
var sun: DirectionalLight3D
var sway: ShaderMaterial
var movers: Array[MeshInstance3D] = []
var mover_x: Array[float] = []
var per_frame: Array[int] = []
var mm: MultiMesh
var placed := 0
var other_view: SubViewport # --other-view
var beside: Node # --beside
var jumping: Camera3D # --beside-jump
var frame := 0
var sums := [0.0, 0.0, 0.0]
var counted := 0
var times: Array[float] = []
var last_usec := 0


func _log(s: String) -> void:
	print("[shadow_cache] ", s)


func _ready() -> void:
	_bench_time(0.0) # TIME starts with the bench, not with the engine's boot frames.
	for a in OS.get_cmdline_user_args():
		var kv: PackedStringArray = a.trim_prefix("--").split("=", true, 1)
		args[kv[0]] = kv[1] if kv.size() > 1 else ""
	var cached: bool = args.get("cached", "1") != "0"
	ProjectSettings.set_setting("rendering/lights_and_shadows/directional_shadow/near_cascades_cached", cached)
	ProjectSettings.set_setting("rendering/lights_and_shadows/directional_shadow/far_cascades_cached", cached)
	ProjectSettings.set_setting("rendering/lights_and_shadows/mobile/cached_shadows", cached)
	ProjectSettings.set_setting("rendering/lights_and_shadows/mobile/cached_shadow_restore", 1 if args.get("mobile-restore", "pass") == "copy" else 0)
	if args.has("stagger"):
		ProjectSettings.set_setting("rendering/lights_and_shadows/directional_shadow/cached_sun_turn_staggered", args["stagger"] != "0")
	if args.has("depth-slack"):
		ProjectSettings.set_setting("rendering/lights_and_shadows/directional_shadow/cached_depth_slack_steps", int(args["depth-slack"]))
	if args.has("spread"):
		ProjectSettings.set_setting("rendering/lights_and_shadows/directional_shadow/cached_sun_turn_spread_frames", int(args["spread"]))
	if args.has("sun-hold"):
		ProjectSettings.set_setting("rendering/lights_and_shadows/directional_shadow/cached_sun_turn_texels", float(args["sun-hold"]))
	for pair in args.get("set", "").split(",", false):
		var nv: PackedStringArray = pair.split(":")
		ProjectSettings.set_setting("rendering/lights_and_shadows/directional_shadow/" + nv[0], str_to_var(nv[1]))
	RenderingServer.directional_shadow_atlas_set_size(int(args.get("size", "4096")), true)
	var res: PackedStringArray = args.get("res", "960x540").split("x")
	get_window().size = Vector2i(int(res[0]), int(res[1]))
	_build()
	if args.has("other-view"):
		_build_other_view()
	if args.has("beside"):
		_build_beside(args["beside"])
	last_usec = Time.get_ticks_usec()
	RenderingServer.frame_post_draw.connect(_drawn)


# A shot of the state placed for frame `placed`, once that frame is drawn.
func _drawn() -> void:
	var shots: PackedStringArray = args.get("shots", "120,180,239").split(",")
	if str(placed) in shots and args.has("out"):
		get_viewport().get_texture().get_image().save_png("%s_%d.png" % [args["out"], placed])


func _build() -> void:
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color(0.55, 0.65, 0.8)
	env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.ambient_light_color = Color(0.35, 0.4, 0.5)
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)

	sun = DirectionalLight3D.new()
	sun.shadow_enabled = true
	var splits: int = int(args.get("splits", "4"))
	sun.directional_shadow_mode = DirectionalLight3D.SHADOW_ORTHOGONAL if splits == 1 else (DirectionalLight3D.SHADOW_PARALLEL_2_SPLITS if splits == 2 else DirectionalLight3D.SHADOW_PARALLEL_4_SPLITS)
	sun.directional_shadow_max_distance = float(args.get("shadow-max", "300"))
	sun.rotation_degrees = Vector3(-38.0, 30.0, 0.0)
	add_child(sun)
	if int(args.get("second-sun", "0")) != 0:
		var second := DirectionalLight3D.new()
		second.shadow_enabled = true
		second.light_energy = 0.4
		second.directional_shadow_max_distance = sun.directional_shadow_max_distance
		second.rotation_degrees = Vector3(-50.0, -60.0, 0.0)
		second.layers = SECOND_SUN_LAYER
		add_child(second)

	var ground_mat := StandardMaterial3D.new()
	ground_mat.albedo_color = Color(0.45, 0.42, 0.36)
	var ground := MeshInstance3D.new()
	var plane := PlaneMesh.new()
	plane.size = Vector2(3000, 3000)
	ground.mesh = plane
	ground.material_override = ground_mat
	add_child(ground)

	var rng := RandomNumberGenerator.new()
	rng.seed = 7
	var box := BoxMesh.new()
	var column := CylinderMesh.new()
	column.top_radius = 0.4
	column.bottom_radius = 0.5
	column.height = 1.0
	var still_mat := StandardMaterial3D.new()
	still_mat.albedo_color = Color(0.7, 0.68, 0.62)
	for i in int(args.get("casters", "3000")):
		var m := MeshInstance3D.new()
		m.mesh = box if i % 3 else column
		m.material_override = still_mat
		var h := rng.randf_range(0.5, 12.0)
		m.scale = Vector3(rng.randf_range(0.3, 4.0), h, rng.randf_range(0.3, 4.0))
		m.position = Vector3(rng.randf_range(-300, 300), h * 0.5, rng.randf_range(-300, 300))
		m.rotation.y = rng.randf_range(0, TAU)
		add_child(m)

	# Plants that sway: their vertices move with the bench's own time (frame / 30, set in _place()), so they are among
	# each cascade's moving casters. Not TIME: the first bench frame lands on engine frame N or N + 1 from launch to
	# launch, so TIME at a given shot differed and two runs gave two images.
	sway = ShaderMaterial.new()
	sway.shader = Shader.new()
	sway.shader.code = """shader_type spatial;
uniform float bench_time = 0.0;
void vertex() {
	float h = max(VERTEX.y + 0.5, 0.0);
	// TIME only marks the material animated (its plants stay moving casters); the sway follows bench_time.
	float t = bench_time + 0.0 * TIME;
	VERTEX.x += sin(t * 1.7 + NODE_POSITION_WORLD.x * 0.3) * SWAY * h * h;
}
void fragment() { ALBEDO = vec3(0.25, 0.45, 0.2); }
""".replace("SWAY", "%.4f" % float(args.get("sway", "0.25")))
	var stalk := CylinderMesh.new()
	stalk.top_radius = 0.05
	stalk.bottom_radius = 0.3
	stalk.height = 1.0
	stalk.rings = 8
	for i in int(args.get("plants", "400")):
		var m := MeshInstance3D.new()
		m.mesh = stalk
		m.material_override = sway
		if args.get("motion-bound", "0") != "0":
			m.vertex_motion_bound = float(args.get("sway", "0.25"))
		var h := rng.randf_range(1.0, 4.0)
		m.scale = Vector3(1, h, 1)
		m.position = Vector3(rng.randf_range(-120, 120), h * 0.5, rng.randf_range(-120, 120))
		add_child(m)

	for i in int(args.get("movers", "20")):
		var m := MeshInstance3D.new()
		m.mesh = box
		m.material_override = still_mat
		m.scale = Vector3(2, 3, 2)
		m.position = Vector3(rng.randf_range(-100, 100), 1.5, rng.randf_range(-100, 100))
		add_child(m)
		movers.append(m)
		mover_x.append(m.position.x)

	# A MultiMesh with a fixed AABB whose instances are rewritten once (--mm-move=F): only its records change,
	# so a cached cascade must see that through the MultiMesh data notification.
	if args.has("mm-move"):
		mm = MultiMesh.new()
		mm.transform_format = MultiMesh.TRANSFORM_3D
		mm.mesh = box
		mm.instance_count = 40
		for i in mm.instance_count:
			mm.set_instance_transform(i, Transform3D(Basis().scaled(Vector3(1.5, 4.0, 1.5)), Vector3(-6.0 - (i % 8) * 4.0, 2.0, 4.0 + int(i / 8) * 4.0)))
		mm.custom_aabb = AABB(Vector3(-60, -1, -10), Vector3(80, 12, 60))
		var mmi := MultiMeshInstance3D.new()
		mmi.multimesh = mm
		mmi.material_override = still_mat
		add_child(mmi)

	if int(args.get("rigged", "0")) > 0:
		_build_rigged(rng)

	cam = Camera3D.new()
	cam.far = 2000.0
	add_child(cam)
	_place(0)


var tree_wind: TreeWind3D
var rigged_mmis: Array[MultiMeshInstance3D] = []

func _build_rigged(rng: RandomNumberGenerator) -> void:
	var g := TreeGenerator.new()
	g.preset = 5 # hazel
	g.seed = 1
	g.rigged = true
	var mesh := g.generate()
	var holder := Node3D.new()
	add_child(holder)
	var n := int(args.get("rigged", "0"))
	var cells := maxi(int(args.get("rigged-cells", "16")), 1)
	var span := float(args.get("rigged-span", "2000"))
	var side := int(ceil(sqrt(float(cells))))
	for c in cells:
		var xs: Array[Transform3D] = []
		var cx := (float(c % side) + 0.5) / side - 0.5
		var cz := (float(c / side) + 0.5) / side - 0.5
		for i in n / cells:
			var p := Vector3((cx + rng.randf_range(-0.5, 0.5) / side) * span, 0.0, (cz + rng.randf_range(-0.5, 0.5) / side) * span)
			xs.append(Transform3D(Basis(Vector3.UP, rng.randf_range(0, TAU)), p))
		var mmi := MultiMeshInstance3D.new()
		mmi.multimesh = TreeWind3D.make_multimesh(mesh, xs)
		holder.add_child(mmi)
		rigged_mmis.append(mmi)
	tree_wind = TreeWind3D.new()
	tree_wind.active = false
	tree_wind.wind_range = span
	tree_wind.fallback_wind = Vector2(float(args.get("rigged-wind", "10")), 0.0)
	add_child(tree_wind)
	tree_wind.target = tree_wind.get_path_to(holder)
	tree_wind.rescan()


func _place(f: int) -> void:
	var speed: float = float(args.get("speed", "0.15"))
	var turn: float = deg_to_rad(float(args.get("turn", "0.1")))
	var yaw: float = f * turn
	cam.transform = Transform3D(Basis.from_euler(Vector3(deg_to_rad(-12.0), yaw, 0.0)), Vector3(-f * speed, 6.0, f * speed * 0.5))
	sun.rotation_degrees = Vector3(-38.0, 30.0 + f * float(args.get("sun-turn", "0.002")), 0.0)
	if sway:
		sway.set_shader_parameter("bench_time", f / 30.0)
	if f == 0 or (f >= int(args.get("mover-from", "0")) and f <= int(args.get("mover-to", "1000000"))):
		for i in movers.size():
			movers[i].position.x = mover_x[i] + 4.0 * sin(f * 0.05 + i)
	if tree_wind:
		tree_wind.time = f / 30.0
		tree_wind.update(1.0 / 30.0)
		if args.get("tree-bound", "1") == "0":
			for m in rigged_mmis:
				m.vertex_motion_bound = -1.0
		if f % 30 == 0:
			var b := PackedFloat32Array()
			for m in rigged_mmis:
				b.append(m.vertex_motion_bound)
			b.sort()
			_log("frame %d rigged bounds min %.3f median %.3f max %.3f" % [f, b[0], b[b.size() / 2], b[b.size() - 1]])
	if mm and f == int(args.get("mm-move", "-1")):
		for i in mm.instance_count:
			var t: Transform3D = mm.get_instance_transform(i)
			t.origin.z += 3.0
			mm.set_instance_transform(i, t)
	placed = f


# Slabs over a floor, under a sun of their own.
func _build_other_view() -> void:
	other_view = SubViewport.new()
	other_view.own_world_3d = true
	other_view.size = Vector2i(64, 64)
	other_view.render_target_update_mode = SubViewport.UPDATE_DISABLED
	var light := DirectionalLight3D.new()
	light.shadow_enabled = true
	light.rotation_degrees = Vector3(-60.0, 20.0, 0.0)
	other_view.add_child(light)
	var camera := Camera3D.new()
	camera.position = Vector3(0.0, 2.0, 5.0)
	other_view.add_child(camera)
	for i in 401:
		var slab := MeshInstance3D.new()
		slab.mesh = BoxMesh.new()
		slab.scale = Vector3(30.0, 1.0, 8.0) if i < 400 else Vector3(4000.0, 1.0, 4000.0)
		slab.position = Vector3((i % 20) * 32.0 - 320.0, 1.0, -(i / 20) * 14.0) if i < 400 else Vector3(0.0, -1.0, 0.0)
		other_view.add_child(slab)
	add_child(other_view)


func _build_beside(p_kind: String) -> void:
	if p_kind == "probe":
		var probe := ReflectionProbe.new()
		probe.update_mode = ReflectionProbe.UPDATE_ALWAYS
		probe.enable_shadows = true
		probe.size = Vector3(40.0, 20.0, 40.0)
		probe.position = Vector3(0.0, 5.0, -10.0) # Drawn only while the camera sees its box.
		beside = probe
		add_child(beside)
		return
	if p_kind == "world":
		_build_other_view()
		beside = other_view
		other_view = null
	else:
		beside = SubViewport.new()
		beside.size = Vector2i(320, 180)
		var camera := Camera3D.new()
		camera.position = Vector3(0.0, 3.0, 0.0)
		camera.rotation_degrees = Vector3(-10.0, 180.0, 0.0)
		camera.cull_mask &= ~SECOND_SUN_LAYER
		beside.add_child(camera)
		if int(args.get("beside-jump", "0")) != 0:
			jumping = camera
		add_child(beside)
	beside.render_target_update_mode = SubViewport.UPDATE_ALWAYS


func _process(_delta: float) -> void:
	if beside and frame > 0 and frame == int(args.get("beside-to", "0")):
		beside.queue_free()
		beside = null
		jumping = null
	if jumping:
		jumping.position.x = 30.0 * (frame % 2)
	if other_view:
		var other := frame % 4 == int(args["other-view"])
		other_view.render_target_update_mode = SubViewport.UPDATE_ONCE if other else SubViewport.UPDATE_DISABLED
		get_viewport().disable_3d = other
	var now := Time.get_ticks_usec()
	var vp := get_viewport().get_viewport_rid()
	if frame > 100:
		times.append((now - last_usec) / 1000.0)
		var objects: int = RenderingServer.viewport_get_render_info(vp, RenderingServer.VIEWPORT_RENDER_INFO_TYPE_SHADOW, RenderingServer.VIEWPORT_RENDER_INFO_OBJECTS_IN_FRAME)
		sums[0] += objects
		per_frame.append(objects)
		if OS.has_environment("SHADOW_BENCH_FRAMES"):
			print("FRAME %d objects=%d" % [frame, objects])
		sums[1] += RenderingServer.viewport_get_render_info(vp, RenderingServer.VIEWPORT_RENDER_INFO_TYPE_SHADOW, RenderingServer.VIEWPORT_RENDER_INFO_PRIMITIVES_IN_FRAME)
		sums[2] += RenderingServer.viewport_get_render_info(vp, RenderingServer.VIEWPORT_RENDER_INFO_TYPE_SHADOW, RenderingServer.VIEWPORT_RENDER_INFO_DRAW_CALLS_IN_FRAME)
		counted += 1
	last_usec = now
	frame += 1
	if frame > int(args.get("frames", "240")):
		times.sort()
		_log("done")
		print("RESULT frame_ms=%.3f" % (times[times.size() / 2] if times.size() else 0.0))
		per_frame.sort()
		var p95: int = per_frame[int(per_frame.size() * 0.95)] if per_frame.size() else 0
		var top: int = per_frame[per_frame.size() - 1] if per_frame.size() else 0
		print("SHADOWS objects=%.1f primitives=%.1f draw_calls=%.1f objects_p95=%d objects_max=%d" % [sums[0] / max(counted, 1), sums[1] / max(counted, 1), sums[2] / max(counted, 1), p95, top])
		get_tree().quit()
		return
	_place(frame)


# Shader TIME from the bench's own clock (RenderingServer.set_shader_time(), fork): TIME-driven animation (wind, water,
# sky) then matches from launch to launch however many frames loading took. Older engines without it keep engine time.
static func _bench_time(p_seconds: float) -> void:
	if RenderingServer.has_method(&"set_shader_time"):
		RenderingServer.call(&"set_shader_time", p_seconds)
