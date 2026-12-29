extends "main.gd"
# What a script does to an animated MultiMesh while it is on screen (docs/ideas/mobile-animated-crowds.md): each case
# changes a crowd that has been drawn, and its picture is compared with the end state built from the start (or with
# Skeleton3D figures). One launch, every case.
#
# godot --path docs/bench/crowds --rendering-driver vulkan --rendering-method mobile --fixed-fps 30 states.tscn -- [options]
#   --cases=a,b        only these (default: all)
#   --out=DIR          save each case's two pictures there
# Prints CROWD_STATE case=... psnr=... PASS/FAIL (45 dB between crowds, 38 dB against skeletons).

const CASES := ["shrink", "grow", "empty", "unset", "rebake", "reload", "duplicate", "custom_box", "visible", "hidden_one",
		"move", "colors", "overlay", "cutout", "world_vertex", "second_view", "held", "pingpong", "backward", "speed_change",
		"swap_mesh", "omni", "spot", "far_time", "eight_weights", "cards", "cards_project", "cards_cut", "cards_lamp", "cards_tint", "cards_ortho",
		"cards_scaled", "cards_big_node", "cards_fewer", "cards_visible", "cards_move", "cards_off", "cards_back_on", "cards_reload",
		"cards_override", "cards_few", "cards_faded", "cards_appear", "cards_refused", "cards_lod_bias",
		"cards_material", "cards_lamp_map", "cards_rebaked",
		"between", "between_steps", "between_jump", "between_shown", "between_off", "between_bounds", "between_motion", "between_cards", "between_cards_steps",
		"shadow_moving", "shadow_kept", "shadow_dither", "undiced"]
const AGAINST_SKELETONS := ["held", "pingpong", "backward", "omni", "spot", "eight_weights"]
# Far figures as cards (docs/ideas/crowd-impostors.md) against the mesh itself: not alike to the pixel, but as bright.
const AGAINST_MESH := ["cards", "cards_cut", "cards_lamp", "cards_tint", "cards_ortho", "cards_scaled", "cards_big_node", "cards_lamp_map"]
const SAME_SHADOWS := ["shadow_kept", "shadow_dither"] # The same dots of a fade: stricter.
const T := 0.4

var trail_mesh: ArrayMesh
var card_mesh: ArrayMesh
var plain_mesh: ArrayMesh
var bake: BakedBoneAnimation
var world: Node3D
var playing: MultiMesh # Its clock when its picture was taken is the skeletons' pose.
var lamp_time := 0.0
var crowd: MultiMesh # Of a case with cards.
var early: Image # A case's own picture, taken before the usual frame.
var cards_from := [-1.0, -1.0]
var card_bake: BakedBoneAnimation

func _ready() -> void:
	var cases := PackedStringArray(CASES)
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--cases="): cases = a.substr(8).split(",")
		elif a.begins_with("--out="): out = a.substr(6)
	grid = 3
	library = _clips()
	_scene()
	card_mesh = _with_material(_figure_mesh(), true)
	clothes = false
	trail_mesh = _with_material(_figure_mesh(), true)
	plain_mesh = _with_material(_figure_mesh(), false)
	bake = _bake(trail_mesh)
	card_bake = bake.duplicate()
	var cards := AnimatedImpostor.new()
	cards.bake(card_mesh, card_bake)
	card_bake.impostor = cards
	await _frames(10) # Compatibility draws nothing in its first.
	for c in cases:
		var pictures: Array[Image] = []
		for reference in [false, true]:
			world = Node3D.new()
			add_child(world)
			players.clear()
			crowd = null
			early = null
			await call("_case_" + c, reference)
			await _frames(4)
			await RenderingServer.frame_post_draw
			if playing:
				lamp_time = playing.animation_time
				playing = null
			cards_from[1 if reference else 0] = crowd.get_impostor_distance() if crowd else -1.0
			var img := early if early else get_viewport().get_texture().get_image()
			img.convert(Image.FORMAT_RGB8)
			pictures.append(img)
			if not out.is_empty():
				img.save_png("%s/%s_%s.png" % [out, c, "ref" if reference else "crowd"])
			world.queue_free()
			await _frames(3)
		var p := _psnr(pictures[0], pictures[1])
		var ok := p >= (24.0 if c in AGAINST_MESH else (38.0 if c in AGAINST_SKELETONS else (75.0 if c in SAME_SHADOWS else 45.0)))
		var more := ""
		if c.contains("cards"):
			ok = ok and cards_from[0] > 0.0 and (cards_from[1] > 0.0) == (not c in AGAINST_MESH)
			if c in ["cards_off", "cards_override", "cards_few", "cards_refused"]: # Meshes, both of them.
				ok = p >= 45.0 and cards_from[0] < 0.0 and cards_from[1] < 0.0
			more = " cards_from=%.1f,%.1f" % [cards_from[0], cards_from[1]]
			if c in AGAINST_MESH:
				var light := _light(pictures[0]) / _light(pictures[1])
				ok = ok and absf(light - 1.0) < 0.03
				more += " light=%.3f" % light
		print("CROWD_STATE case=%s psnr=%.2f%s %s" % [c, p, more, "PASS" if ok else "FAIL"])
	print("CROWD_STATES done")
	get_tree().quit()

func _process(_delta: float) -> void:
	pass

func _frames(count: int) -> void:
	for i in count:
		await get_tree().process_frame

func _psnr(a: Image, b: Image) -> float:
	var m := a.compute_image_metrics(b, false)
	return minf(m["peak_snr"], 99.0) if m["root_mean_squared"] > 0.0 else 99.0

func _scene() -> void:
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color(0.55, 0.68, 0.85)
	env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.ambient_light_color = Color(0.45, 0.5, 0.6)
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)
	var sun := DirectionalLight3D.new()
	sun.name = "Sun"
	sun.rotation_degrees = Vector3(-50, 30, 0)
	sun.shadow_enabled = true
	add_child(sun)
	var ground := MeshInstance3D.new()
	var pm := PlaneMesh.new()
	pm.size = Vector2(60, 60)
	ground.mesh = pm
	add_child(ground)
	var cam := Camera3D.new()
	cam.position = Vector3(0, 2.6, 3.4)
	cam.rotation_degrees = Vector3(-20, 0, 0)
	add_child(cam)

func _with_material(mesh: ArrayMesh, trails: bool) -> ArrayMesh:
	var mat := StandardMaterial3D.new()
	mat.albedo_color = Color(0.75, 0.55, 0.4)
	mat.vertex_color_use_as_albedo = trails
	mat.vertex_color_is_srgb = trails # Compatibility reads them so either way.
	mat.use_particle_trails = trails
	mesh.surface_set_material(0, mat)
	return mesh

# count figures, frozen at T unless playing.
func _crowd(count: int, animation := bake, mesh: Mesh = trail_mesh, playing := false) -> MultiMesh:
	var m := MultiMesh.new()
	m.mesh = mesh
	m.baked_animation = animation
	_fill(m, 0, count)
	if not playing:
		_freeze(m, T)
	return m

func _fill(m: MultiMesh, from: int, count: int) -> void:
	m.set_animated_instance_count(count)
	for i in range(from, count):
		m.set_animated_instance(i, _placement(i), i % m.baked_animation.get_clip_count(), _offset_of(i))

func _freeze(m: MultiMesh, t: float) -> void:
	m.animation_speed = 0.0
	m.animation_time = t

func _show(m: MultiMesh) -> MultiMeshInstance3D:
	var mi := MultiMeshInstance3D.new()
	mi.multimesh = m
	world.add_child(mi)
	return mi

func _skeletons(names: Array, lib: AnimationLibrary, mesh: Mesh, speed := 0.0, t := T) -> void:
	for i in grid * grid:
		var rig := _rig(mesh)
		var ap: AnimationPlayer = rig.get_node("AnimationPlayer")
		ap.remove_animation_library("")
		ap.add_animation_library("", lib)
		rig.transform = _placement(i)
		world.add_child(rig)
		var clip: String = names[i % names.size()]
		ap.play(clip)
		if speed == 0.0:
			var a := lib.get_animation(clip)
			var at := t + _offset_of(i)
			if a.loop_mode == Animation.LOOP_NONE:
				at = clampf(at, 0.0, a.length)
			elif a.loop_mode == Animation.LOOP_PINGPONG:
				at = pingpong(at, a.length)
			else:
				at = fposmod(at, a.length)
			ap.seek(at, true)
			ap.pause()
		else:
			ap.seek(_offset_of(i), true)

func _case_shrink(reference: bool) -> void:
	var m := _crowd(4 if reference else 9)
	_show(m)
	if not reference:
		await _frames(4)
		m.set_animated_instance_count(4)

func _case_grow(reference: bool) -> void:
	var m := _crowd(9 if reference else 2)
	_show(m)
	if not reference:
		await _frames(4)
		_fill(m, 2, 9)

func _case_empty(reference: bool) -> void:
	if reference:
		return
	var m := _crowd(9)
	_show(m)
	await _frames(4)
	m.set_animated_instance_count(0)

func _case_unset(reference: bool) -> void:
	var m := _crowd(9)
	_show(m)
	if not reference:
		await _frames(4)
		m.baked_animation = null
		await _frames(4)
		m.baked_animation = bake
		_freeze(m, T)

func _case_rebake(reference: bool) -> void:
	# Baked again in place, with the clips in another order, as a reimport does.
	var b: BakedBoneAnimation = bake.duplicate()
	var rig := _rig(trail_mesh)
	world.add_child(rig)
	rig.visible = false
	var order := PackedStringArray(["idle", "walk"])
	if reference:
		b.bake(rig.get_node("Skeleton3D/Mesh"), rig.get_node("AnimationPlayer"), order, 30.0)
	var m := _crowd(9, b)
	for i in 9:
		m.set_animated_instance(i, _placement(i), i % 2, _offset_of(i))
	_show(m)
	if not reference:
		await _frames(4)
		b.bake(rig.get_node("Skeleton3D/Mesh"), rig.get_node("AnimationPlayer"), order, 30.0)

func _case_reload(reference: bool) -> void:
	var m := _crowd(9)
	if not reference:
		var path := "user://crowd_state.res"
		ResourceSaver.save(m, path)
		m = ResourceLoader.load(path, "", ResourceLoader.CACHE_MODE_IGNORE)
		_freeze(m, T)
	_show(m)

func _case_duplicate(reference: bool) -> void:
	var m := _crowd(9)
	if not reference:
		m = m.duplicate()
		_freeze(m, T)
	_show(m)

func _case_custom_box(reference: bool) -> void:
	# A custom box taken off again: the crowd is back to its own.
	var m := _crowd(9)
	_show(m)
	if not reference:
		await _frames(3)
		m.custom_aabb = AABB(Vector3(500, 0, 0), Vector3.ONE)
		await _frames(3)
		m.custom_aabb = AABB()

func _case_visible(reference: bool) -> void:
	var m := _crowd(5 if reference else 9)
	_show(m)
	if not reference:
		await _frames(3)
		m.visible_instance_count = 5 * bake.bone_count

func _case_hidden_one(reference: bool) -> void:
	# A placement of zero hides one figure (handed over to a live skeleton).
	var m := _crowd(9)
	if reference:
		m = _crowd(8)
		for i in range(4, 8):
			m.set_animated_instance(i, _placement(i + 1), (i + 1) % 3, _offset_of(i + 1))
	_show(m)
	if not reference:
		await _frames(3)
		m.set_animated_instance_transform(4, Transform3D(Basis.from_scale(Vector3.ZERO), Vector3()))

func _case_move(reference: bool) -> void:
	# From behind the camera into view: the bounds must follow.
	var m := _crowd(9)
	_show(m)
	if not reference:
		for i in 9:
			m.set_animated_instance_transform(i, _placement(i).translated(Vector3(0, 0, 40)))
		await _frames(4)
		for i in 9:
			m.set_animated_instance_transform(i, _placement(i))

func _case_colors(reference: bool) -> void:
	var m := _crowd(9)
	_show(m)
	if not reference:
		await _frames(3)
	for i in 9:
		m.set_animated_instance_color(i, Color.from_hsv(i / 9.0, 0.8, 1.0))

func _case_overlay(reference: bool) -> void:
	# An overlay with the trail switch on, against a second crowd drawn with it.
	var overlay := StandardMaterial3D.new()
	overlay.use_particle_trails = true
	overlay.albedo_color = Color(1, 0, 0, 0.5)
	overlay.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	overlay.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	var mi := _show(_crowd(9))
	if reference:
		var second := _show(_crowd(9))
		second.material_override = overlay
		second.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	else:
		mi.material_overlay = overlay

func _case_cutout(reference: bool) -> void:
	# Alpha scissor, whose shadow and depth passes run the material's own shader, against opaque.
	var mi := _show(_crowd(9))
	var mat := StandardMaterial3D.new()
	mat.use_particle_trails = true
	mat.albedo_color = Color(0.75, 0.55, 0.4)
	if not reference:
		mat.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA_SCISSOR
	mi.material_override = mat

func _case_world_vertex(reference: bool) -> void:
	# vertex() in world space comes after the bones: a step up of 0.3 m.
	var s := Shader.new()
	s.code = "shader_type spatial; render_mode world_vertex_coords, particle_trails; void vertex() { VERTEX.y += %s; } void fragment() { ALBEDO = vec3(0.8, 0.4, 0.1); }" % ("0.0" if reference else "0.3")
	var mat := ShaderMaterial.new()
	mat.shader = s
	var m := _crowd(9)
	if reference:
		for i in 9:
			m.set_animated_instance_transform(i, _placement(i).translated(Vector3(0, 0.3, 0)))
	_show(m).material_override = mat

func _case_second_view(reference: bool) -> void:
	# A second camera that sees none of the crowd must not take it from the first.
	_show(_crowd(9))
	if not reference:
		var vp := SubViewport.new()
		vp.size = Vector2i(64, 64)
		vp.render_target_update_mode = SubViewport.UPDATE_ALWAYS
		var cam := Camera3D.new()
		cam.position = Vector3(0, 1, 8)
		cam.rotation_degrees = Vector3(0, 180, 0)
		vp.add_child(cam)
		world.add_child(vp)
		await _frames(3)

# The clips with another loop mode, baked and on skeletons.
func _other_loop(mode_: Animation.LoopMode) -> AnimationLibrary:
	var lib := _clips()
	for name in CLIPS:
		lib.get_animation(name).loop_mode = mode_
	return lib

func _bake_library(lib: AnimationLibrary, mesh: Mesh = trail_mesh) -> BakedBoneAnimation:
	var kept := library
	library = lib
	var b := _bake(mesh)
	library = kept
	return b

func _case_held(reference: bool) -> void:
	var lib := _other_loop(Animation.LOOP_NONE)
	if reference:
		_skeletons(CLIPS, lib, plain_mesh)
	else:
		_show(_crowd(9, _bake_library(lib)))

func _case_pingpong(reference: bool) -> void:
	var lib := _other_loop(Animation.LOOP_PINGPONG)
	if reference:
		_skeletons(CLIPS, lib, plain_mesh, 0.0, 1.3)
	else:
		var m := _crowd(9, _bake_library(lib))
		_freeze(m, 1.3)
		_show(m)

func _case_backward(reference: bool) -> void:
	# A clock below zero wraps as one above it does.
	if reference:
		_skeletons(CLIPS, library, plain_mesh, 0.0, -3.3)
	else:
		var m := _crowd(9)
		_freeze(m, -3.3)
		_show(m)

func _case_speed_change(reference: bool) -> void:
	var m := _crowd(9)
	_show(m)
	if not reference:
		m.animation_speed = 2.0
		await _frames(5)
		_freeze(m, T)

func _case_swap_mesh(reference: bool) -> void:
	var thin := _with_material(_figure_mesh(), true)
	(thin.surface_get_material(0) as StandardMaterial3D).albedo_color = Color(0.2, 0.6, 0.3)
	var m := _crowd(9, bake, thin if reference else trail_mesh)
	_show(m)
	if not reference:
		await _frames(3)
		m.mesh = thin

func _case_far_time(reference: bool) -> void:
	# Ten hours in: 36,000 s is a whole number of the clips' common cycle (48 s), so the picture is that at T.
	var m := _crowd(9)
	if not reference:
		_freeze(m, 36000.0 + T)
	_show(m)

# Playing figures under a lamp: past the frames after which a renderer may keep the shadow of what stands still.
func _lamp(reference: bool, lamp: Light3D) -> void:
	get_node("Sun").visible = false
	lamp.position = Vector3(1.0, 4.0, 1.0)
	lamp.shadow_enabled = true
	lamp.light_energy = 6.0
	world.add_child(lamp)
	if reference:
		_skeletons(CLIPS, library, plain_mesh, 0.0, lamp_time)
	else:
		var m := _crowd(9, bake, trail_mesh, true)
		_show(m)
		playing = m
		await _frames(120)
	world.tree_exited.connect(func(): get_node("Sun").visible = true)

func _case_omni(reference: bool) -> void:
	var lamp := OmniLight3D.new()
	lamp.omni_range = 14.0
	await _lamp(reference, lamp)

func _case_spot(reference: bool) -> void:
	var lamp := SpotLight3D.new()
	lamp.spot_range = 14.0
	lamp.spot_angle = 60.0
	lamp.rotation_degrees = Vector3(-60, 20, 0)
	await _lamp(reference, lamp)

# The same figure with eight weights a vertex, the last four zero.
func _case_eight_weights(reference: bool) -> void:
	var arrays := plain_mesh.surface_get_arrays(0)
	var bones: PackedInt32Array = arrays[Mesh.ARRAY_BONES]
	var weights: PackedFloat32Array = arrays[Mesh.ARRAY_WEIGHTS]
	var bones8 := PackedInt32Array()
	var weights8 := PackedFloat32Array()
	for v in bones.size() / 4:
		bones8.append_array(bones.slice(v * 4, v * 4 + 4))
		bones8.append_array(PackedInt32Array([0, 0, 0, 0]))
		weights8.append_array(weights.slice(v * 4, v * 4 + 4))
		weights8.append_array(PackedFloat32Array([0, 0, 0, 0]))
	arrays[Mesh.ARRAY_BONES] = bones8
	arrays[Mesh.ARRAY_WEIGHTS] = weights8
	var mesh := ArrayMesh.new()
	mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays, [], {}, Mesh.ARRAY_FLAG_USE_8_BONE_WEIGHTS)
	_with_material(mesh, not reference)
	if reference:
		_skeletons(CLIPS, library, plain_mesh)
	else:
		_show(_crowd(9, bake, mesh))

# The mean of a picture's lower half in linear light.
func _light(img: Image) -> float:
	var half := img.get_region(Rect2i(0, img.get_height() / 4, img.get_width(), img.get_height() / 2))
	half.srgb_to_linear()
	half.convert(Image.FORMAT_RGBF)
	var sum := 0.0
	for v in half.get_data().to_float32_array():
		sum += v
	return sum

# A crowd of 12 x 12 far enough off to be cards, and what it looks like as meshes.
func _far_crowd(as_cards: bool, count := 144, mesh: Mesh = card_mesh, animation := card_bake) -> MultiMeshInstance3D:
	grid = 12
	crowd = MultiMesh.new()
	crowd.mesh = mesh
	crowd.baked_animation = animation
	crowd.impostor_pixels = 32.0 if as_cards else 0.0
	_fill(crowd, 0, count)
	_freeze(crowd, T)
	grid = 3
	var mi := _show(crowd)
	mi.position.z = -10.0
	return mi

func _case_cards(reference: bool) -> void:
	_far_crowd(not reference)

func _case_cards_project(reference: bool) -> void:
	# The project's size, changed while the crowd is drawn.
	_far_crowd(true)
	if not reference:
		const SETTING := "rendering/mesh_lod/lod_change/crowd_impostor_pixels"
		var before: float = ProjectSettings.get_setting(SETTING)
		crowd.impostor_pixels = -1.0
		ProjectSettings.set_setting(SETTING, 0.0)
		await _frames(4)
		if crowd.get_impostor_distance() >= 0.0:
			crowd.impostor_pixels = 0.0 # Fails: none asked for, some drawn.
		ProjectSettings.set_setting(SETTING, 32.0)
		world.tree_exited.connect(func(): ProjectSettings.set_setting(SETTING, before))

func _case_cards_cut(reference: bool) -> void:
	_far_crowd(not reference)
	crowd.impostor_fade = false

func _case_cards_lamp(reference: bool) -> void:
	_far_crowd(not reference)
	get_node("Sun").visible = false
	var lamp := OmniLight3D.new()
	lamp.position = Vector3(3.0, 3.0, -14.0)
	lamp.omni_range = 20.0
	lamp.light_energy = 6.0
	lamp.shadow_enabled = true
	world.add_child(lamp)
	world.tree_exited.connect(func(): get_node("Sun").visible = true)

func _case_cards_tint(reference: bool) -> void:
	# A figure's colour goes on the surface that takes it (its left half), not on the other.
	var mesh := ArrayMesh.new()
	var arrays := trail_mesh.surface_get_arrays(0)
	var parts := [PackedInt32Array(), PackedInt32Array()]
	var vertices: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
	var indices: PackedInt32Array = arrays[Mesh.ARRAY_INDEX]
	for i in range(0, indices.size(), 3):
		parts[0 if vertices[indices[i]].y > 0.95 else 1].append_array(indices.slice(i, i + 3))
	for k in 2:
		arrays[Mesh.ARRAY_INDEX] = parts[k]
		arrays[Mesh.ARRAY_COLOR] = null
		mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays)
		var mat := StandardMaterial3D.new()
		mat.albedo_color = Color(0.9, 0.9, 0.85) if k == 0 else Color(0.2, 0.25, 0.4)
		mat.vertex_color_use_as_albedo = k == 0
		mat.vertex_color_is_srgb = true
		mat.use_particle_trails = true
		mesh.surface_set_material(k, mat)
	var b: BakedBoneAnimation = bake.duplicate()
	var cards := AnimatedImpostor.new()
	cards.bake(mesh, b)
	b.impostor = cards
	_far_crowd(not reference, 144, mesh, b)
	for i in 144:
		crowd.set_animated_instance_color(i, Color.from_hsv(i / 144.0, 0.8, 1.0))

# Cards drawn by a shader of this project's (AnimatedImpostor.material).
func _own_material(code: String) -> ShaderMaterial:
	var material := ShaderMaterial.new()
	material.shader = Shader.new()
	material.shader.code = "shader_type spatial;\nrender_mode cull_disabled;\n#include \"berlenga/crowd_card.gdshaderinc\"\n" + code
	return material

func _case_cards_material(reference: bool) -> void:
	# One that adds nothing looks like the engine's own.
	if not reference:
		var b: BakedBoneAnimation = card_bake.duplicate()
		b.impostor = card_bake.impostor.duplicate()
		b.impostor.material = _own_material("void vertex() { CROWD_CARD_VERTEX; }\nvoid fragment() { CROWD_CARD_FRAGMENT; }")
		_far_crowd(true, 144, card_mesh, b)
	else:
		_far_crowd(true)

func _case_cards_lamp_map(reference: bool) -> void:
	# Baked lamps read by world position, and a flash in each figure's custom data: the mesh's shader and the cards' alike.
	var noise := Image.create_empty(16, 16, false, Image.FORMAT_RGBF)
	for y in 16:
		for x in 16:
			noise.set_pixel(x, y, Color(0.3 + 1.5 * ((x / 4 + y / 4) % 2), 0.6, 1.4 - 0.08 * x))
	var lamps := ImageTexture.create_from_image(noise)
	const LIGHT := """
uniform sampler2D lamps : filter_linear, repeat_enable;
varying flat float v_flash;
vec3 lamp(vec3 at, float flash) {
	return texture(lamps, at.xz / 24.0).rgb * (0.4 + 0.3 * at.y) + vec3(flash, 0.0, 0.0);
}
"""
	var mesh: ArrayMesh = card_mesh.duplicate()
	var near := ShaderMaterial.new()
	near.shader = Shader.new()
	near.shader.code = "shader_type spatial;\nrender_mode particle_trails;\nuniform vec4 albedo : source_color;\n" + LIGHT + """
void vertex() {
	v_flash = INSTANCE_CUSTOM.z;
}
void fragment() {
	ALBEDO = albedo.rgb;
	EMISSION = albedo.rgb * lamp((INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xyz, v_flash);
}
"""
	near.set_shader_parameter("albedo", Color(0.75, 0.55, 0.4))
	near.set_shader_parameter("lamps", lamps)
	mesh.surface_set_material(0, near)
	var b: BakedBoneAnimation = bake.duplicate()
	var cards := AnimatedImpostor.new()
	cards.material = _own_material(LIGHT + """
void vertex() {
	v_flash = INSTANCE_CUSTOM.z;
	CROWD_CARD_VERTEX;
}
void fragment() {
	CROWD_CARD_FRAGMENT;
	EMISSION = ALBEDO * lamp(CROWD_CARD_WORLD_POSITION, v_flash);
}
""")
	cards.material.set_shader_parameter("lamps", lamps)
	cards.bake(mesh, b)
	b.impostor = cards
	_far_crowd(not reference, 144, mesh, b)
	for i in 144:
		crowd.set_animated_instance_custom_data(i, Color(9.0, 9.0, 0.5 * (i % 3), 0.0))
	get_node("Sun").visible = false
	world.tree_exited.connect(func(): get_node("Sun").visible = true)

func _case_cards_rebaked(reference: bool) -> void:
	# The impostor of the baked animation baked again while its crowd is drawn.
	var again: BakedBoneAnimation = card_bake.duplicate()
	var cards := AnimatedImpostor.new()
	cards.bake(card_mesh, again)
	again.impostor = cards
	_far_crowd(true, 144, card_mesh, again)
	if not reference:
		await _frames(3)
		cards.bake(card_mesh, again)

func _case_cards_ortho(reference: bool) -> void:
	_far_crowd(not reference)
	var cam := Camera3D.new()
	cam.projection = Camera3D.PROJECTION_ORTHOGONAL
	cam.size = get_viewport().get_visible_rect().size.y / 12.0 # A figure 22 pixels tall, whatever the window.
	cam.position = Vector3(0, 12, 6)
	cam.rotation_degrees = Vector3(-30, 0, 0)
	world.add_child(cam)
	cam.current = true

func _case_cards_scaled(reference: bool) -> void:
	_far_crowd(not reference)
	for i in 144:
		crowd.set_animated_instance_transform(i, crowd.get_animated_instance_transform(i).scaled_local(Vector3.ONE * (0.6 + 0.5 * (i % 3) / 2.0)))

func _case_cards_big_node(reference: bool) -> void:
	var mi := _far_crowd(not reference)
	mi.scale = Vector3.ONE * 1.5
	mi.position.z = -20.0

func _case_cards_fewer(reference: bool) -> void:
	_far_crowd(true, 100 if reference else 144)
	if not reference:
		await _frames(4)
		crowd.set_animated_instance_count(100)

func _case_cards_visible(reference: bool) -> void:
	_far_crowd(true, 100 if reference else 144)
	if not reference:
		await _frames(4)
		crowd.visible_instance_count = 100 * bake.bone_count

func _case_cards_move(reference: bool) -> void:
	# Seen near, as meshes, then sent off: no figure of the last pose may stay behind.
	var mi := _far_crowd(true)
	if not reference:
		mi.position.z = 1.0
		await _frames(6)
		mi.position.z = -10.0
		await _frames(2)

func _case_cards_off(reference: bool) -> void:
	_far_crowd(not reference)
	if not reference:
		await _frames(4)
		crowd.impostor_pixels = 0.0

func _case_cards_back_on(reference: bool) -> void:
	_far_crowd(reference)
	if not reference:
		await _frames(4)
		crowd.impostor_pixels = 32.0

func _case_cards_reload(reference: bool) -> void:
	var mi := _far_crowd(true)
	if not reference:
		var path := "user://crowd_cards.res"
		ResourceSaver.save(crowd, path)
		crowd = ResourceLoader.load(path, "", ResourceLoader.CACHE_MODE_IGNORE_DEEP)
		_freeze(crowd, T)
		mi.multimesh = crowd

func _case_cards_override(reference: bool) -> void:
	# Another material than the cards show: the figures stay meshes.
	var mat := StandardMaterial3D.new()
	mat.use_particle_trails = true
	mat.albedo_color = Color(0.2, 0.7, 0.3)
	_far_crowd(not reference).material_override = mat

func _case_cards_few(reference: bool) -> void:
	_far_crowd(not reference, 40)

func _case_cards_appear(reference: bool) -> void:
	# The first frame of a crowd, against a later one. No sun: a first frame lacks shadows, of meshes too.
	get_node("Sun").visible = false
	world.tree_exited.connect(func(): get_node("Sun").visible = true)
	var last := _far_crowd(true) # Their shaders: Compatibility draws nothing with one it still compiles.
	await _frames(60)
	last.queue_free()
	await _frames(2)
	_far_crowd(true)
	if not reference:
		await RenderingServer.frame_post_draw
		early = get_viewport().get_texture().get_image()

func _case_cards_refused(reference: bool) -> void:
	# Poses of another animation, on cards that are gone a frame later: the figures stay meshes.
	_far_crowd(false)
	if not reference:
		var cards := MultiMesh.new()
		cards.transform_format = MultiMesh.TRANSFORM_3D
		cards.instance_count = 144
		Engine.print_error_messages = false # The refusal is the point here; tools/precheck.sh fails on any error line.
		RenderingServer.multimesh_set_impostor(crowd.get_rid(), cards.get_rid(), PackedInt32Array([0, 1]), 32.0, 1.9, false)
		await _frames(2)
		Engine.print_error_messages = true

func _case_cards_lod_bias(reference: bool) -> void:
	# At a bias of 0 every figure is a card, and only that.
	var mi := _far_crowd(true)
	crowd.impostor_fade = false
	if reference:
		crowd.impostor_pixels = 10000.0
	else:
		mi.lod_bias = 0.0

func _case_cards_faded(reference: bool) -> void:
	# A crowd's own range still ends it: figure by figure, or on Compatibility all at once (here: not yet).
	var mi := _far_crowd(true, 144)
	mi.visibility_range_end = 18.0 if RenderingServer.get_rendering_device() else 60.0
	if reference:
		mi.visibility_range_end = 0.0
		if RenderingServer.get_rendering_device() == null:
			return
		var at := get_viewport().get_camera_3d().global_position
		for i in 144:
			if (mi.global_transform * crowd.get_animated_instance_transform(i)).origin.distance_to(at) > 18.0:
				crowd.set_animated_instance_transform(i, Transform3D(Basis.from_scale(Vector3.ZERO), Vector3()))

# A crowd that moves (a new one counts as moving) keeps the shadow of every figure, culled one by one as drawn whole.
func _case_shadow_moving(reference: bool) -> void:
	const SETTING := "rendering/gpu_driven/multimesh_culling"
	var before: bool = ProjectSettings.get_setting(SETTING)
	ProjectSettings.set_setting(SETTING, before and not reference)
	_far_crowd(false).lod_bias = 1000.0 # Drawn whole, all would take one level of detail.
	early = await _picture(8)
	ProjectSettings.set_setting(SETTING, before)

# Its shadow stays as it is when the crowd has stood still and goes into the sun's kept layer: figures between mesh and
# card keep the same dots. The reference is told a placement, the one it has, every frame: it counts as moving.
func _case_shadow_kept(reference: bool) -> void:
	_far_crowd(true, 400)
	var cam := Camera3D.new() # Low, so that figures between the two stand in the later cascades.
	cam.position = Vector3(0, 2, 2)
	cam.rotation_degrees = Vector3(-6, 0, 0)
	world.add_child(cam)
	cam.current = true
	# A kept layer picks mesh or card from where the camera last was 2 m away (SHADOW_RECORD_EYE_STEP): make that here.
	cam.position.z = 12.0
	await _frames(3)
	cam.position.z = 2.0
	for i in 120:
		if reference:
			crowd.set_animated_instance_transform(0, crowd.get_animated_instance_transform(0))
		await _frames(1)
	early = await _picture(0)

# The shadow of a StandardMaterial3D's dithered distance fade keeps its dots when its caster comes to rest. The reference is
# told a place that changes nothing you see, every frame.
func _case_shadow_dither(reference: bool) -> void:
	var material := StandardMaterial3D.new()
	material.distance_fade_mode = BaseMaterial3D.DISTANCE_FADE_PIXEL_DITHER
	material.distance_fade_min_distance = -1000.0 # A sun's shadow pass sees from far away: about half of the texels.
	material.distance_fade_max_distance = 1100.0
	var caster := MeshInstance3D.new()
	var box := BoxMesh.new()
	box.size = Vector3(5, 0.05, 5)
	box.material = material
	caster.mesh = box
	caster.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_SHADOWS_ONLY
	caster.position = Vector3(0, 1, -14) # In the second cascade: the first has the same corner in the atlas and its kept layer.
	world.add_child(caster)
	for i in 90:
		caster.position.y = 1.0 + (1e-6 if reference and i % 2 == 0 else 0.0)
		await _frames(1)
	early = await _picture(0)

# Copies with bones are never diced: DISPLACEMENT_SPACING is 0, whatever their number of bones.
func _case_undiced(reference: bool) -> void:
	if RenderingServer.get_current_rendering_method() == "gl_compatibility":
		return # No instance bones there.
	var plane := PlaneMesh.new()
	plane.orientation = PlaneMesh.FACE_Z
	plane.subdivide_width = 3
	plane.subdivide_depth = 3
	var arrays := plane.get_mesh_arrays()
	var bones := PackedInt32Array()
	var weights := PackedFloat32Array()
	for i in arrays[Mesh.ARRAY_VERTEX].size():
		bones.append_array([0, 0, 0, 0])
		weights.append_array([1.0, 0.0, 0.0, 0.0])
	arrays[Mesh.ARRAY_BONES] = bones
	arrays[Mesh.ARRAY_WEIGHTS] = weights
	var mesh := ArrayMesh.new()
	mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays)
	var material := ShaderMaterial.new()
	material.shader = Shader.new()
	material.shader.code = """shader_type spatial;
render_mode unshaded, cull_disabled, particle_trails;
varying float v_spacing;
void vertex() {
	v_spacing = DISPLACEMENT_SPACING;
	DISPLACEMENT = 0.1 * VERTEX.x;
}
void fragment() {
	ALBEDO = v_spacing > 0.0 ? vec3(1.0, 0.0, 0.0) : vec3(0.0, 1.0, 0.0);
}
"""
	mesh.surface_set_material(0, material)
	var copies := MultiMesh.new()
	copies.transform_format = MultiMesh.TRANSFORM_3D
	copies.use_colors = true
	copies.use_custom_data = true
	copies.mesh = mesh
	copies.bones_per_instance = 8 if reference else 5
	copies.instance_count = copies.bones_per_instance
	for i in copies.instance_count:
		copies.set_instance_transform(i, Transform3D(Basis(), Vector3(0, 1.2, 0)))
		copies.set_instance_color(i, Color.WHITE)
	_show(copies)

func _picture(after: int) -> Image:
	await _frames(after)
	await RenderingServer.frame_post_draw
	return get_viewport().get_texture().get_image()

# Placements between two steps, which the GPU blends, against the same worked out here.
func _step_placement(i: int, step: float, grows := 0.25) -> Transform3D:
	# A step: 0.4 m aside, 80 degrees around, a quarter larger. In between, each axis goes straight from one end to the
	# other but for its length: the angle doesn't go evenly.
	var whole := floorf(step)
	var part := step - whole
	var turn := deg_to_rad(80.0)
	var from := (0.7 + grows * whole) * (1.0 - part)
	var to := (0.7 + grows * (whole + 1.0)) * part
	var angle := whole * turn + atan2(to * sin(turn), from + to * cos(turn))
	var at := _placement(i)
	return Transform3D(at.basis * Basis(Vector3.UP, angle) * Basis.from_scale(Vector3.ONE * (from + to)), at.origin + Vector3(0.4 * step - 0.4, 0, 0))

func _place_all(m: MultiMesh, step: float) -> void:
	var cells := grid
	grid = roundi(sqrt(m.get_animated_instance_count()))
	for i in m.get_animated_instance_count():
		m.set_animated_instance_transform(i, _step_placement(i, step, 0.0 if m == crowd else 0.25)) # Cards begin by the largest.
	grid = cells

func _case_between(reference: bool) -> void:
	var m := _crowd(9)
	_show(m)
	_place_all(m, 0.3 if reference else 0.0)
	if not reference:
		m.advance_animated_instances()
		_place_all(m, 1.0)
		m.animated_instances_fraction = 0.3

# Two steps, eight frames each, up to 0.7 of the second: nothing is set from the script but the fraction in between.
func _walk_steps(m: MultiMesh) -> void:
	_place_all(m, 0.0)
	for f in 14:
		if f % 8 == 0:
			m.advance_animated_instances()
			_place_all(m, f / 8 + 1.0)
		m.animated_instances_fraction = f % 8 / 8.0
		await _frames(1)
	m.animated_instances_fraction = 0.7

func _case_between_steps(reference: bool) -> void:
	var m := _crowd(9)
	_show(m)
	if reference:
		_place_all(m, 1.7)
	else:
		await _walk_steps(m)

func _case_between_jump(reference: bool) -> void:
	# One is set down elsewhere, two are new.
	var m := _crowd(7)
	_show(m)
	for i in 7:
		m.set_animated_instance_transform(i, _step_placement(i, 0.0))
	if not reference:
		await _frames(3)
	m.advance_animated_instances()
	m.animated_instances_fraction = 0.4
	_fill(m, 7, 9)
	for i in 9:
		m.set_animated_instance_transform(i, _step_placement(i, 1.0))
	m.reset_animated_instance_interpolation(4)
	if reference:
		m.reset_animated_instances_interpolation()
		for i in [0, 1, 2, 3, 5, 6]:
			m.set_animated_instance_transform(i, _step_placement(i, 0.4))

func _case_between_shown(reference: bool) -> void:
	# Taken over from a live skeleton, and handed to one: neither slides or grows there.
	var m := _crowd(9)
	_show(m)
	var none := Transform3D(Basis.from_scale(Vector3.ZERO), Vector3(3, 0, 1))
	m.set_animated_instance_transform(3, none)
	if not reference:
		await _frames(3)
		m.advance_animated_instances()
		m.animated_instances_fraction = 0.2
	m.set_animated_instance_transform(3, _placement(3))
	m.set_animated_instance_transform(5, none)

func _case_between_off(reference: bool) -> void:
	var m := _crowd(9)
	_show(m)
	_place_all(m, 0.0)
	if not reference:
		m.advance_animated_instances()
		_place_all(m, 1.0)
		m.animated_instances_fraction = 0.3
		await _frames(4)
		m.reset_animated_instances_interpolation()
	_place_all(m, 1.0)

func _case_between_bounds(reference: bool) -> void:
	# Both ends of the step are out of view.
	var m := _crowd(9)
	_show(m)
	if not reference:
		for i in 9:
			m.set_animated_instance_transform(i, _placement(i).translated(Vector3(-40, 0, 0)))
		m.advance_animated_instances()
		for i in 9:
			m.set_animated_instance_transform(i, _placement(i).translated(Vector3(40, 0, 0)))
		m.animated_instances_fraction = 0.5

func _case_between_motion(reference: bool) -> void:
	# The motion vectors themselves (Forward+), against figures placed anew every frame.
	var viewport := get_viewport()
	if RenderingServer.get_current_rendering_method() == "forward_plus":
		viewport.use_taa = true
		viewport.debug_draw = Viewport.DEBUG_DRAW_MOTION_VECTORS
		world.tree_exited.connect(func():
			viewport.use_taa = false
			viewport.debug_draw = Viewport.DEBUG_DRAW_DISABLED)
	var m := _crowd(9)
	_show(m)
	_place_all(m, 0.0)
	await _frames(16 - Engine.get_frames_drawn() % 16) # Alike in how TAA shakes the camera.
	if not reference:
		m.advance_animated_instances()
		_place_all(m, 1.0)
	for f in 9:
		if reference:
			_place_all(m, f * 0.1)
		else:
			m.animated_instances_fraction = f * 0.1
		if f == 8:
			await RenderingServer.frame_post_draw
			early = viewport.get_texture().get_image()
		await _frames(1)

func _case_between_cards(reference: bool) -> void:
	_far_crowd(true)
	_place_all(crowd, 0.3 if reference else 0.0)
	if not reference:
		crowd.advance_animated_instances()
		_place_all(crowd, 1.0)
		crowd.animated_instances_fraction = 0.3

func _case_between_cards_steps(reference: bool) -> void:
	_far_crowd(true)
	if reference:
		_place_all(crowd, 1.7)
	else:
		await _walk_steps(crowd)
