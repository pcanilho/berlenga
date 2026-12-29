extends "res://phone_scene.gd"
# Far crowd figures as cards (MultiMesh.impostor, docs/ideas/crowd-impostors.md) against meshes, on the phone itself:
# 5,000 walking figures whose nearest stand 40, 20 and 10 pixels tall, drawn in turn as
#   cards      AnimatedImpostor's: six triangles each
#   low        a 54-triangle figure without cards, about the lowest level of detail such a figure can have
#   mesh       the 2,916-triangle figure with its own levels of detail, without cards
# and at 20 pixels again with the sun's shadows. One round as a game would run: read its frame rates (_1), not its GPU
# times, as a chip that waits for the screen lowers its clock and a cheaper crowd can look dearer. Then two rounds beside
# a picture that takes the same work every frame (_steady_1, _2) and keeps the chip busy: compare those GPU times, and only
# where its own time (_load_ms) agrees, as then the clock did too. steady_load_spread is its longest over its shortest.
# The numbers say from which size on the cards pay, which is what impostor_pixels should be.
# First it checks that cards are as bright as the mesh, in the sun and beside a lamp.
# --quick is for software drivers (fewer figures, each block a few frames).

const BONES := ["hips", "spine", "head", "l_thigh", "l_shin", "r_thigh", "r_shin", "l_arm", "r_arm"]
const PARENT := [-1, 0, 1, 0, 3, 0, 5, 1, 1]
const REST := [Vector3(0, 0.95, 0), Vector3(0, 0.12, 0), Vector3(0, 0.5, 0), Vector3(-0.1, -0.02, 0), Vector3(0, -0.45, 0),
		Vector3(0.1, -0.02, 0), Vector3(0, -0.45, 0), Vector3(-0.22, 0.42, 0), Vector3(0.22, 0.42, 0)]
# Per bone: the middle of its box from its joint, half its size, its colour.
const PARTS := [
	[Vector3(0, 0.02, 0), Vector3(0.17, 0.1, 0.1), Color(0.15, 0.2, 0.4)],
	[Vector3(0, 0.22, 0), Vector3(0.2, 0.24, 0.11), Color(0.7, 0.2, 0.15)],
	[Vector3(0, 0.12, 0), Vector3(0.1, 0.12, 0.11), Color(0.75, 0.55, 0.4)],
	[Vector3(0, -0.22, 0), Vector3(0.07, 0.23, 0.07), Color(0.15, 0.2, 0.4)],
	[Vector3(0, -0.24, 0.01), Vector3(0.06, 0.24, 0.06), Color(0.1, 0.1, 0.12)],
	[Vector3(0, -0.22, 0), Vector3(0.07, 0.23, 0.07), Color(0.15, 0.2, 0.4)],
	[Vector3(0, -0.24, 0.01), Vector3(0.06, 0.24, 0.06), Color(0.1, 0.1, 0.12)],
	[Vector3(0, -0.28, 0), Vector3(0.05, 0.28, 0.05), Color(0.8, 0.75, 0.6)],
	[Vector3(0, -0.28, 0), Vector3(0.05, 0.28, 0.05), Color(0.8, 0.75, 0.6)],
]
const WAYS := ["cards", "low", "mesh"]
const SIZES := [40, 20, 10]
const HEIGHT := 1.75
const SPACING := 0.9
const SETTLE := 2.0
const BLOCK := 8.0
const QUICK_FRAMES := 6
const SETTLE_FRAMES := 12
const LOAD_MS := 12.0 # With any crowd, more than a frame of a 120 Hz screen.
const LOAD_FRAMES := 20 # For a change to show in the time read back.

var _quick := false
var _across := 100
var _deep := 50
var _crowds := {}
var _shown: MultiMeshInstance3D
var _load: SubViewport
var _load_times := []


func _ready() -> void:
	if not stage("crowds", 0.0, false):
		return
	_quick = "--quick" in OS.get_cmdline_user_args()
	if _quick:
		_across = 40
		_deep = 20
	sun.shadow_enabled = false
	sun.directional_shadow_max_distance = 300.0
	# Tall screens draw many pixels: about 720 lines, as a game on such a phone would.
	get_viewport().scaling_3d_scale = clampf(720.0 / minf(get_window().size.x, get_window().size.y), 0.25, 1.0)
	# Also after another scene in one app, whose project has its own: no upscaler, edges, wait for the screen or limit.
	get_viewport().scaling_3d_mode = Viewport.SCALING_3D_MODE_BILINEAR
	get_viewport().screen_space_aa = Viewport.SCREEN_SPACE_AA_DISABLED
	Engine.max_fps = 0
	DisplayServer.window_set_vsync_mode(DisplayServer.VSYNC_DISABLED)
	await get_tree().process_frame
	if DisplayServer.window_get_vsync_mode() != DisplayServer.VSYNC_DISABLED: # Not on Android.
		DisplayServer.window_set_vsync_mode(DisplayServer.VSYNC_MAILBOX)
	number("vsync_mode", DisplayServer.window_get_vsync_mode())
	number("picture_lines", _lines())
	cam.fov = 30.0
	cam.far = 1000.0
	var ground := MeshInstance3D.new()
	ground.mesh = PlaneMesh.new()
	(ground.mesh as PlaneMesh).size = Vector2(2000, 2000)
	ground.material_override = paint(Color(0.35, 0.33, 0.3))
	add_child(ground)
	_crowd_of_each()
	_shown = MultiMeshInstance3D.new()
	add_child(_shown)

	await _alike()
	await _round("1")
	await _add_load()
	for r in (1 if _quick else 2):
		await _round("steady_%d" % (r + 1))
	number("steady_load_spread", snappedf(_load_times.max() / maxf(_load_times.min(), 0.001), 0.001))
	finish()


func _round(p_name: String) -> void:
	sun.shadow_enabled = false
	for size: int in SIZES:
		_stand(size)
		for way: String in WAYS:
			await _block("%s_%dpx_%s" % [way, size, p_name], way)
	await shot("last")
	sun.shadow_enabled = true
	_stand(20)
	for way: String in WAYS:
		await _block("%s_20px_shadows_%s" % [way, p_name], way)
	await shot("shadows")


# Work of about LOAD_MS that never changes afterwards.
func _add_load() -> void:
	_load = SubViewport.new()
	_load.size = Vector2i(1024, 1024)
	_load.disable_3d = true
	_load.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	var material := ShaderMaterial.new()
	material.shader = load("res://load.gdshader")
	var rounds := 20
	material.set_shader_parameter("rounds", rounds)
	var rect := ColorRect.new()
	rect.size = Vector2(_load.size)
	rect.material = material
	_load.add_child(rect)
	add_child(_load)
	RenderingServer.viewport_set_measure_render_time(_load.get_viewport_rid(), true)
	for i in 12:
		for f in LOAD_FRAMES:
			await get_tree().process_frame
		var ms := RenderingServer.viewport_get_measured_render_time_gpu(_load.get_viewport_rid())
		if ms <= 0.0:
			continue
		if absf(ms / LOAD_MS - 1.0) < 0.05:
			break
		rounds = clampi(roundi(rounds * clampf(LOAD_MS / ms, 0.25, 4.0)), 1, 200000)
		material.set_shader_parameter("rounds", rounds)
	number("load_rounds", rounds)


# The lines the scene is drawn in. (The visible rectangle and the texture count the interface's, which a project may stretch.)
func _lines() -> float:
	return get_window().size.y * get_viewport().scaling_3d_scale


# The nearest figures at p_pixels, seen from a little above.
func _stand(p_pixels: float) -> void:
	var lines := _lines()
	var distance := HEIGHT * lines / (p_pixels * 2.0 * tan(deg_to_rad(cam.fov * 0.5)))
	var up := distance * 0.3
	cam.look_at_from_position(Vector3(0, up, sqrt(distance * distance - up * up)), Vector3(0, HEIGHT * 0.5, -_deep * SPACING * 0.4))


func _show(p_way: String) -> void:
	for way: String in WAYS:
		_crowds[way].animation_speed = 1.0 if way == p_way else 0.0
	_shown.multimesh = _crowds[p_way]


# Standing still, the cards against the mesh: as bright within 3 percent, under the sun and beside a lamp.
func _alike() -> void:
	_stand(20)
	var lamp := OmniLight3D.new()
	lamp.position = Vector3(4, 3, -_deep * SPACING * 0.3)
	lamp.omni_range = 30.0
	lamp.light_energy = 6.0
	add_child(lamp)
	for light: String in ["sun", "lamp"]:
		sun.visible = light == "sun"
		lamp.visible = light == "lamp"
		var sums := []
		for way: String in ["cards", "mesh"]:
			_show(way)
			_crowds[way].animation_speed = 0.0
			_crowds[way].animation_time = 0.4
			for i in SETTLE_FRAMES:
				await get_tree().process_frame
			sums.append(_light(await shot("%s_%s" % [way, light])))
		var share: float = sums[0] / sums[1]
		number("brightness_%s" % light, snappedf(share, 0.001))
		check(absf(share - 1.0) < 0.03, "cards beside the %s are as bright as the mesh (%.3f of it)" % [light, share])
	lamp.queue_free()
	sun.visible = true


func _light(p_image: Image) -> float:
	p_image.srgb_to_linear()
	p_image.convert(Image.FORMAT_RGBF)
	p_image.shrink_x2()
	var sum := 0.0
	for v in p_image.get_data().to_float32_array():
		sum += v
	return sum


# Real seconds, as --fixed-fps counts others, and enough frames for the counts to be read back.
func _wait(p_seconds: float, p_frames: int) -> void:
	var began := Time.get_ticks_usec()
	var frames := 0
	while frames < p_frames or (not _quick and Time.get_ticks_usec() - began < p_seconds * 1e6):
		await get_tree().process_frame
		frames += 1


func _block(p_key: String, p_way: String) -> void:
	_show(p_way)
	await _wait(SETTLE, SETTLE_FRAMES)
	var crowd: MultiMesh = _crowds[p_way]
	var from := crowd.get_impostor_distance()
	check((from >= 0.0) == (p_way == "cards"), "%s: %s" % [p_key, "cards from %.1f m on" % from if from >= 0.0 else "no cards"])
	var viewport := get_viewport().get_viewport_rid()
	var gpu := []
	var frame := []
	var work := []
	var posed := 0
	var began := Time.get_ticks_usec()
	var last := began
	while frame.size() < QUICK_FRAMES or (not _quick and Time.get_ticks_usec() - began < BLOCK * 1e6):
		await get_tree().process_frame
		var now := Time.get_ticks_usec()
		frame.append((now - last) / 1000.0)
		last = now
		gpu.append(RenderingServer.viewport_get_measured_render_time_gpu(viewport))
		if _load:
			work.append(RenderingServer.viewport_get_measured_render_time_gpu(_load.get_viewport_rid()))
		posed += RenderingServer.multimesh_get_animation_posed_count(crowd.get_rid())
	gpu.sort()
	frame.sort()
	number(p_key + "_gpu_ms", snappedf(gpu[gpu.size() / 2], 0.01))
	number(p_key + "_frame_ms", snappedf(frame[frame.size() / 2], 0.01))
	number(p_key + "_fps", snappedf(frame.size() * 1e6 / (last - began), 0.1))
	number(p_key + "_posed", posed / frame.size())
	if _load:
		work.sort()
		_load_times.append(work[work.size() / 2])
		number(p_key + "_load_ms", snappedf(_load_times[-1], 0.01))
	print("  %s: %s ms GPU, %s ms a frame, %s fps, %d figures posed a frame" % [p_key, report[p_key + "_gpu_ms"], report[p_key + "_frame_ms"], report[p_key + "_fps"], posed / frame.size()])


func _crowd_of_each() -> void:
	var library := _clips()
	var fine := _figure(true)
	var low := _figure(false)
	var baked := _bake(fine, library)
	var plain := _bake(low, library)
	var cards := AnimatedImpostor.new()
	var began := Time.get_ticks_msec()
	check(cards.bake(fine, baked) == OK, "the impostor bakes")
	number("impostor_bake_ms", Time.get_ticks_msec() - began)
	number("impostor_kilobytes", cards.get_texture_memory() / 1024)
	number("impostor_card_coverage", snappedf(cards.get_card_coverage(), 0.01)) # The rest of a card is drawn for nothing.
	number("figures", _across * _deep)
	number("low_triangles", low.get_faces().size() / 3)
	number("mesh_triangles", fine.get_faces().size() / 3)
	for way: String in WAYS:
		var crowd := MultiMesh.new()
		crowd.mesh = low if way == "low" else fine
		crowd.baked_animation = plain if way == "low" else baked
		crowd.impostor = cards if way == "cards" else null
		crowd.impostor_pixels = 1000.0 if way == "cards" else 0.0 # Every figure.
		crowd.set_animated_instance_count(_across * _deep)
		for i in _across * _deep:
			var at := Vector3((i % _across - (_across - 1) * 0.5) * SPACING, 0, -float(i / _across) * SPACING)
			crowd.set_animated_instance(i, Transform3D(Basis(Vector3.UP, 0.3 * sin(i * 1.7)), at), i % 3, fmod(0.37 * i, 2.0))
		_crowds[way] = crowd


func _joint(p_bone: int) -> Vector3:
	var at := Vector3()
	while p_bone >= 0:
		at += REST[p_bone]
		p_bone = PARENT[p_bone]
	return at


# A box a bone: fine ones of 324 triangles with levels of detail, or three sides without ends, six triangles.
func _figure(p_fine: bool) -> ArrayMesh:
	var st := SurfaceTool.new()
	st.begin(Mesh.PRIMITIVE_TRIANGLES)
	var sides := 4 if p_fine else 3
	var div := Vector2i(3, 12) if p_fine else Vector2i(1, 1)
	for b in PARTS.size():
		var middle: Vector3 = _joint(b) + PARTS[b][0]
		var half: Vector3 = PARTS[b][1]
		st.set_color(PARTS[b][2])
		st.set_bones(PackedInt32Array([b, 0, 0, 0]))
		st.set_weights(PackedFloat32Array([1, 0, 0, 0]))
		for side in sides:
			var a0 := TAU * (side - 0.5) / sides
			var a1 := TAU * (side + 0.5) / sides
			var wide := sqrt(2.0) if p_fine else 1.35
			var c0 := Vector3(sin(a0) * half.x, 0, cos(a0) * half.z) * wide
			var c1 := Vector3(sin(a1) * half.x, 0, cos(a1) * half.z) * wide
			_sheet(st, middle, c0, c1, Vector3(0, half.y, 0), div)
		if p_fine:
			for end: float in [-1.0, 1.0]:
				_sheet(st, middle + Vector3(0, half.y * end, 0), Vector3(-half.x, 0, half.z * end), Vector3(half.x, 0, half.z * end), Vector3(0, 0, -half.z * end), Vector2i(3, 3))
	st.index()
	st.generate_normals()
	var mat := StandardMaterial3D.new()
	mat.vertex_color_use_as_albedo = true
	mat.vertex_color_is_srgb = true
	mat.roughness = 0.6
	mat.use_particle_trails = true # Instance bones skin through the trail variant.
	var mesh := st.commit()
	if p_fine:
		var levels := ImporterMesh.new()
		levels.add_surface(Mesh.PRIMITIVE_TRIANGLES, mesh.surface_get_arrays(0))
		levels.generate_lods(25.0, 60.0, [])
		mesh = levels.get_mesh()
	mesh.surface_set_material(0, mat)
	return mesh


func _sheet(st: SurfaceTool, p_middle: Vector3, p_from: Vector3, p_to: Vector3, p_up: Vector3, p_div: Vector2i) -> void:
	for y in p_div.y:
		for x in p_div.x:
			var q := []
			for d: Vector2i in [Vector2i(0, 0), Vector2i(0, 1), Vector2i(1, 1), Vector2i(1, 0)]:
				q.append(p_middle + p_from.lerp(p_to, float(x + d.x) / p_div.x) + p_up * (2.0 * float(y + d.y) / p_div.y - 1.0))
			for k: int in [0, 1, 2, 0, 2, 3]: # Clockwise from outside.
				st.add_vertex(q[k])


# Walk, run, idle, looping.
func _clips() -> AnimationLibrary:
	var library := AnimationLibrary.new()
	var specs := {"walk": [1.0, 0.45, 0.35, 0.03], "run": [0.64, 0.8, 0.7, 0.06], "idle": [2.4, 0.04, 0.06, 0.01]}
	for clip: String in specs:
		var s: Array = specs[clip]
		var animation := Animation.new()
		animation.length = s[0]
		animation.loop_mode = Animation.LOOP_LINEAR
		var tracks := []
		for bone: String in BONES:
			tracks.append(animation.add_track(Animation.TYPE_ROTATION_3D))
			animation.track_set_path(tracks[-1], NodePath("Skeleton3D:" + bone))
		var bob := animation.add_track(Animation.TYPE_POSITION_3D)
		animation.track_set_path(bob, NodePath("Skeleton3D:hips"))
		for k in 13:
			var phase := k / 12.0
			var time: float = phase * s[0]
			var swing := sin(TAU * phase)
			var angles := [0.0, 0.05, -0.05, s[1] * swing, -s[1] * maxf(0.0, -cos(TAU * phase)) * 1.2, -s[1] * swing,
					-s[1] * maxf(0.0, cos(TAU * phase)) * 1.2, -s[2] * swing, s[2] * swing]
			for b in BONES.size():
				animation.rotation_track_insert_key(tracks[b], time, Quaternion(Vector3.RIGHT, angles[b]))
			animation.position_track_insert_key(bob, time, REST[0] + Vector3(0, s[3] * cos(2.0 * TAU * phase), 0))
		library.add_animation(clip, animation)
	return library


func _bake(p_mesh: Mesh, p_library: AnimationLibrary) -> BakedBoneAnimation:
	var rig := Node3D.new()
	var skeleton := Skeleton3D.new()
	skeleton.name = "Skeleton3D"
	for b in BONES.size():
		skeleton.add_bone(BONES[b])
		skeleton.set_bone_parent(b, PARENT[b])
		skeleton.set_bone_rest(b, Transform3D(Basis(), REST[b]))
		skeleton.set_bone_pose_position(b, REST[b])
	rig.add_child(skeleton)
	var skinned := MeshInstance3D.new()
	skinned.mesh = p_mesh
	skeleton.add_child(skinned)
	skinned.skeleton = NodePath("..")
	var player := AnimationPlayer.new()
	rig.add_child(player)
	player.add_animation_library("", p_library)
	add_child(rig)
	var baked := BakedBoneAnimation.new()
	check(baked.bake(skinned, player, PackedStringArray(["walk", "run", "idle"]), 30.0) == OK, "the clips bake")
	rig.queue_free()
	return baked
