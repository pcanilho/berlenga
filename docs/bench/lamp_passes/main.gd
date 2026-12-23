# Single-pass lamps bench (docs/ideas/shadow-caching.md, "Single-pass lamps"): spot and omni lights over a field of moving
# casters, drawn face by face and in one pass over every face (positional_shadow/single_pass_lamps), in one launch:
# off, on, off, on. The two pictures of each setting give the noise the off-on difference is judged by.
#
#   godot --path docs/bench/lamp_passes --fixed-fps 60 -- --out=/tmp/lamps
# Arguments (after --):
#   --lamps=N         lamps of each kind (6)
#   --side=N          the field's casters per side (12)
#   --kinds=A,B       only these casters: plain, mirror, shader, cutout, screen, quad, double, blend, multimesh, heavy, fade (all)
#   --lights=A,B      only these: spot, omni, reverse (casters' back faces swapped), moving (never kept) (all)
#   --view=wide|close (wide)
#   --atlas=N         positional shadow atlas size (4096)
#   --time=N          instead of pictures, N frames of each setting for BERLENGA_FRAME_CPU_STATS and the draw counts
#   --out=PREFIX      the stills: PREFIX_<n>_<off|on>.png
# LAMP_PASSES prints the shadow draws per frame of each setting; LAMP_PASSES_DIFF the largest difference, the pixels over
# 2 of 255 and the PSNR of off-off, on-on and off-on. Exit code 1 when off-on is worse than the limit (--limit=50 dB).
extends Node3D

const SETTING := "rendering/lights_and_shadows/positional_shadow/single_pass_lamps"

var _args := {}
var _movers: Array[Node3D] = []
var _rest: Array[Transform3D] = []
var _moving_lamps: Array[Light3D] = []
var _moving_lamps_rest: Array[Transform3D] = []

func _arg(name: String, fallback: String) -> String:
	return _args.get(name, fallback)

func _lumpy(segments: int, bumps: float) -> Array:
	var sphere := SphereMesh.new()
	sphere.radial_segments = segments
	sphere.rings = segments / 2
	sphere.radius = 0.35
	sphere.height = 0.7
	var arrays := sphere.get_mesh_arrays()
	var verts: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
	var noise := FastNoiseLite.new()
	noise.seed = 3
	noise.frequency = 1.6
	for i in verts.size():
		verts[i] *= 1.0 + bumps * noise.get_noise_3dv(verts[i] * 4.0)
	arrays[Mesh.ARRAY_VERTEX] = verts
	return arrays

func _add(node: Node3D, at: Transform3D) -> void:
	add_child(node)
	node.transform = at
	_movers.push_back(node)
	_rest.push_back(at)

func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		var kv := a.trim_prefix("--").split("=", true, 1)
		_args[kv[0]] = kv[1] if kv.size() > 1 else "1"
	# Every lamp draws its movers every frame, so each still is of this frame's shadows.
	ProjectSettings.set_setting("rendering/lights_and_shadows/positional_shadow/moving_caster_update", 0)
	get_viewport().positional_shadow_atlas_size = int(_arg("atlas", "4096"))
	var kinds := _arg("kinds", "plain,mirror,shader,cutout,screen,quad,double,blend,multimesh,heavy,fade").split(",")
	var lights := _arg("lights", "spot,omni,reverse,moving").split(",")
	var rng := RandomNumberGenerator.new()
	rng.seed = 11

	var stone := StandardMaterial3D.new()
	stone.albedo_color = Color(0.55, 0.5, 0.44)
	var stone2 := stone.duplicate() as StandardMaterial3D
	stone2.albedo_color = Color(0.4, 0.5, 0.6)
	var cutout := stone.duplicate() as StandardMaterial3D
	cutout.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA_SCISSOR
	cutout.cull_mode = BaseMaterial3D.CULL_DISABLED
	var checker := Image.create(16, 16, true, Image.FORMAT_RGBA8)
	for y in 16:
		for x in 16:
			checker.set_pixel(x, y, Color(0.8, 0.8, 0.6, 1.0 if (x / 2 + y / 2) % 2 == 0 else 0.0))
	checker.generate_mipmaps()
	cutout.albedo_texture = ImageTexture.create_from_image(checker)
	var bent := ShaderMaterial.new()
	bent.shader = Shader.new()
	bent.shader.code = """shader_type spatial;
instance uniform float bend = 0.0;
void vertex() { VERTEX.x += bend * VERTEX.y * VERTEX.y; }
void fragment() { ALBEDO = vec3(0.6, 0.35, 0.3); }"""
	# Cuts itself by where it is in the view drawn: a cube lamp's face, not the target that holds all six.
	var screen := ShaderMaterial.new()
	screen.shader = Shader.new()
	screen.shader.code = """shader_type spatial;
render_mode cull_disabled;
void fragment() {
	if (sin(SCREEN_UV.x * 200.0) + sin(FRAGCOORD.y * 0.4) > 0.2) { discard; }
	ALBEDO = vec3(0.3, 0.6, 0.35);
}"""

	var lumpy := ArrayMesh.new()
	lumpy.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, _lumpy(24, 0.5))
	var heavy := ArrayMesh.new()
	heavy.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, _lumpy(256, 0.6))
	var box := BoxMesh.new()
	box.size = Vector3(0.5, 0.7, 0.3)
	var pole := CylinderMesh.new()
	pole.top_radius = 0.06
	pole.bottom_radius = 0.1
	pole.height = 1.4
	var quad := QuadMesh.new()
	quad.size = Vector2(0.8, 0.8)
	var blend := ArrayMesh.new()
	blend.add_blend_shape("grown")
	var base := _lumpy(20, 0.3)
	var grown := []
	grown.resize(Mesh.ARRAY_MAX)
	var verts: PackedVector3Array = base[Mesh.ARRAY_VERTEX].duplicate()
	for i in verts.size():
		verts[i] *= Vector3(0.5, 1.8, 0.5)
	grown[Mesh.ARRAY_VERTEX] = verts
	grown[Mesh.ARRAY_NORMAL] = base[Mesh.ARRAY_NORMAL]
	grown[Mesh.ARRAY_TANGENT] = base[Mesh.ARRAY_TANGENT]
	blend.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, base, [grown])

	var side := int(_arg("side", "12"))
	var n := 0
	for z in side:
		for x in side:
			var kind := kinds[n % kinds.size()]
			n += 1
			var at := Transform3D(Basis(Vector3(0.2, 1, 0.1).normalized(), rng.randf() * TAU).scaled(Vector3.ONE * rng.randf_range(0.7, 1.2)), Vector3((x - side * 0.5 + 0.5) * 1.1, 0.75, (z - side * 0.5 + 0.5) * 1.1))
			if kind == "multimesh":
				var many := MultiMesh.new()
				many.transform_format = MultiMesh.TRANSFORM_3D
				many.mesh = lumpy
				many.instance_count = 60
				for i in many.instance_count:
					many.set_instance_transform(i, Transform3D(Basis().scaled(Vector3.ONE * 0.2), Vector3(rng.randf_range(-0.5, 0.5), rng.randf_range(-0.6, 0.8), rng.randf_range(-0.5, 0.5))))
				var mm := MultiMeshInstance3D.new()
				mm.multimesh = many
				mm.material_override = stone
				_add(mm, at)
				continue
			var mi := MeshInstance3D.new()
			mi.mesh = [box, pole, lumpy][rng.randi() % 3]
			mi.material_override = [stone, stone2][rng.randi() % 2]
			match kind:
				"mirror":
					mi.mesh = lumpy
					at.basis = at.basis * Basis.from_scale(Vector3(-1, 1, 1))
				"shader":
					mi.material_override = bent
					mi.set_instance_shader_parameter("bend", rng.randf_range(-0.8, 0.8))
				"cutout":
					mi.mesh = quad
					mi.material_override = cutout
				"screen":
					mi.material_override = screen
				"quad": # The double kind's mesh and materials, one-sided: the two must not join.
					mi.mesh = quad
				"double":
					mi.mesh = quad
					mi.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_DOUBLE_SIDED
				"blend":
					mi.mesh = blend
				"heavy":
					mi.mesh = heavy
				"fade":
					mi.visibility_range_end = 14.0
					mi.visibility_range_end_margin = 6.0
					mi.visibility_range_fade_mode = GeometryInstance3D.VISIBILITY_RANGE_FADE_SELF
			_add(mi, at)
			if kind == "blend":
				mi.set_blend_shape_value(0, rng.randf())
	for i in 9: # What never moves: the lamps' kept layers.
		var post := MeshInstance3D.new()
		post.mesh = pole
		post.scale = Vector3(1.5, 1.6, 1.5)
		post.position = Vector3((i % 3 - 1) * side * 0.3, 1.0, (i / 3 - 1) * side * 0.3)
		add_child(post)
	var ground := MeshInstance3D.new()
	var plane := PlaneMesh.new()
	plane.size = Vector2(40, 40)
	ground.mesh = plane
	add_child(ground)

	var lamps := int(_arg("lamps", "6"))
	for i in lamps:
		for kind in lights:
			if (kind == "reverse" or kind == "moving") and i > 1:
				continue
			for spot in [true, false]:
				if (kind == "spot" and not spot) or (kind == "omni" and spot):
					continue
				var light: Light3D
				if spot:
					var s := SpotLight3D.new()
					s.spot_range = 9.0
					s.spot_angle = 55.0
					light = s
				else:
					var o := OmniLight3D.new()
					o.omni_range = 3.0 + (i % 3) * 3.0 # Squares of several sizes in the atlas.
					o.omni_shadow_mode = OmniLight3D.SHADOW_CUBE
					light = o
				light.light_color = Color.from_hsv(rng.randf(), 0.35, 1.0)
				light.light_energy = 1.5
				light.shadow_enabled = true
				light.shadow_reverse_cull_face = kind == "reverse"
				add_child(light)
				var from := Vector3(rng.randf_range(-0.5, 0.5) * side, rng.randf_range(2.0, 3.2), rng.randf_range(-0.5, 0.5) * side)
				light.look_at_from_position(from, from + Vector3(rng.randf_range(-0.4, 0.4), -1, 0.2))
				if kind == "moving":
					_moving_lamps.push_back(light)
					_moving_lamps_rest.push_back(light.transform)

	var cam := Camera3D.new()
	cam.fov = 50.0
	add_child(cam)
	if _arg("view", "wide") == "close":
		cam.look_at_from_position(Vector3(1.5, 2.2, 3.5), Vector3(0.2, 0.2, -0.5))
	else:
		cam.look_at_from_position(Vector3(4.0, 9.0, side * 0.95), Vector3(0, 0, 0.5))
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.ambient_light_color = Color(0.12, 0.13, 0.16)
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)

	await _frames(int(_arg("settle", "12")))
	var timed := int(_arg("time", "0"))
	var images: Array[Image] = []
	for i in 4:
		var on := i % 2 == 1
		ProjectSettings.set_setting(SETTING, on)
		await _frames(timed if timed > 0 else 4)
		var draws := get_viewport().get_render_info(Viewport.RENDER_INFO_TYPE_SHADOW, Viewport.RENDER_INFO_DRAW_CALLS_IN_FRAME)
		var objects := get_viewport().get_render_info(Viewport.RENDER_INFO_TYPE_SHADOW, Viewport.RENDER_INFO_OBJECTS_IN_FRAME)
		print("LAMP_PASSES %s draws=%d objects=%d" % ["on" if on else "off", draws, objects])
		if timed > 0:
			continue
		var image := get_viewport().get_texture().get_image()
		image.convert(Image.FORMAT_RGB8)
		images.push_back(image)
		if _args.has("out"):
			image.save_png("%s_%d_%s.png" % [_arg("out", ""), i, "on" if on else "off"])
	var code := 0
	if timed == 0:
		_compare("off-off", images[0], images[2])
		_compare("on-on", images[1], images[3])
		if _compare("off-on", images[2], images[3]) < float(_arg("limit", "50")):
			code = 1
	get_tree().quit(code)

# The movers sway between two places, so none counts as still; the last frame is always at the same one.
func _frames(count: int) -> void:
	for f in count:
		var away := (count - 1 - f) % 2 == 1
		for i in _movers.size():
			_movers[i].transform = _rest[i].translated(Vector3(0.05, 0.02, 0.03)) if away else _rest[i]
		for i in _moving_lamps.size():
			_moving_lamps[i].transform = _moving_lamps_rest[i].translated(Vector3(0.03, 0, 0.02)) if away else _moving_lamps_rest[i]
		await RenderingServer.frame_post_draw

func _compare(what: String, a: Image, b: Image) -> float:
	var da := a.get_data()
	var db := b.get_data()
	var worst := 0
	var over := 0
	var sum := 0.0
	for i in da.size():
		var d := absi(da[i] - db[i])
		worst = maxi(worst, d)
		over += 1 if d > 2 else 0
		sum += d * d
	var psnr := 99.0 if sum == 0.0 else 10.0 * log(255.0 * 255.0 * da.size() / sum) / log(10.0)
	print("LAMP_PASSES_DIFF %s psnr=%.1f max=%d values_over_2=%d" % [what, psnr, worst, over])
	return psnr
