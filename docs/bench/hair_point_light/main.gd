extends Node3D
# Hair lit once per strand point (physics/physx_3d/hair/light_per_point) against hair lit at every pixel: the same groom
# in two worlds, stepped and drawn in the same frames, so the pictures differ by the setting alone.
#
# godot --path docs/bench/hair_point_light --rendering-method mobile -- [options]
#   --test         every light below, PASS or FAIL (HAIRPOINT_RESULT)
#   --out=PREFIX   saves PREFIX_<light>.png: every pixel, every point, 4 times their difference
#   --size=N       each picture, N x N pixels (default 256)
var args := {}
var views: Array[SubViewport] = []
var parts: Array[Dictionary] = []
var failed := false

# Name: what is on. "limit" is the largest mean difference over the hair, in 8 bit levels.
const LIGHTS := {
	"sun and sky": { "sun": true, "sky": true, "limit": 1.5 },
	"sun": { "sun": true, "limit": 1.5 },
	"sky": { "sky": true, "limit": 1.5 },
	"plain ambient light": { "ambient": true, "limit": 1.5 },
	"lamp alone": { "lamp": true, "limit": 1.0 },
	"sun and lamp": { "sun": true, "lamp": true, "limit": 1.5 },
	"two suns": { "sun": true, "second": true, "limit": 1.5 },
	"sky and a reflection probe": { "sky": true, "probe": true, "limit": 1.0 },
	"sun on other layers": { "sun": true, "sky": true, "masked": true, "limit": 1.5 },
}


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		var kv := a.trim_prefix("--").split("=", true, 1)
		args[kv[0]] = kv[1] if kv.size() > 1 else ""
	var g := HairGroom.new()
	var head := SphereMesh.new()
	head.radius = 0.1
	head.height = 0.22
	g.grow_on_mesh(head, 0, 6000, 0.12, 16, null, Vector3(0, 0.11, -0.03), 0.8, 0.8, 0.01, 9.0, 0.02, 11)
	ProjectSettings.set_setting("physics/physx_3d/hair/light_per_point", false)
	_world(g)
	_world(g)
	_run()


func _world(g: HairGroom) -> void:
	var n := int(args.get("size", "256"))
	var v := SubViewport.new()
	v.own_world_3d = true
	v.size = Vector2i(n, n)
	v.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	add_child(v)
	var p := {}
	p.env = Environment.new()
	p.env.background_mode = Environment.BG_COLOR
	p.env.background_color = Color(0.2, 0.25, 0.3)
	var sky := Sky.new()
	sky.sky_material = ProceduralSkyMaterial.new()
	p.env.sky = sky
	var we := WorldEnvironment.new()
	we.environment = p.env
	v.add_child(we)
	p.sun = DirectionalLight3D.new()
	p.sun.rotation_degrees = Vector3(-35, -40, 0)
	p.sun.shadow_enabled = true
	p.sun.directional_shadow_max_distance = 5.0
	v.add_child(p.sun)
	p.second = DirectionalLight3D.new()
	p.second.rotation_degrees = Vector3(-20, 120, 0)
	p.second.light_color = Color(0.4, 0.5, 1.0)
	v.add_child(p.second)
	p.lamp = OmniLight3D.new()
	p.lamp.position = Vector3(-0.4, 0.2, 0.5)
	p.lamp.light_color = Color(1.0, 0.5, 0.2)
	p.lamp.light_energy = 0.3
	p.lamp.omni_range = 2.0
	v.add_child(p.lamp)
	p.probe = ReflectionProbe.new()
	p.probe.size = Vector3(4, 4, 4)
	p.probe.update_mode = ReflectionProbe.UPDATE_ALWAYS
	v.add_child(p.probe)
	# A bar whose shadow crosses the hair.
	var bar := MeshInstance3D.new()
	var box := BoxMesh.new()
	box.size = Vector3(0.6, 0.04, 0.04)
	bar.mesh = box
	bar.position = p.sun.basis.z * 0.5 + Vector3(0, 0.04, 0)
	v.add_child(bar)
	var skull := MeshInstance3D.new()
	var ball := SphereMesh.new()
	ball.radius = 0.095
	ball.height = 0.21
	skull.mesh = ball
	v.add_child(skull)
	p.hair = PhysXHair3D.new()
	p.hair.groom = g
	p.hair.root_width = 0.0006
	p.hair.tip_width = 0.0002
	p.hair.melanin = 0.25
	p.hair.lod_enabled = false
	p.hair.collision_spheres = PackedVector4Array([Vector4(0, 0, 0, 0.095)])
	v.add_child(p.hair)
	var c := Camera3D.new()
	c.fov = 30.0
	v.add_child(c)
	c.look_at_from_position(Vector3(0.35, 0.15, 0.6), Vector3(0, -0.02, 0))
	views.append(v)
	parts.append(p)


func _run() -> void:
	await _frames(20)
	# The hair makes its material again when hair_shading changes, so both have moved for the same steps.
	ProjectSettings.set_setting("physics/physx_3d/hair/light_per_point", true)
	parts[1].hair.hair_shading = false
	parts[1].hair.hair_shading = true
	await _frames(2)
	var own := [_own_mode(parts[0].hair), _own_mode(parts[1].hair)]
	_check(own == [false, true], "the setting picks the light per point (%s)" % [own])
	# From here the hair stands still: what is left between two lights is the light.
	for p in parts:
		p.hair.process_mode = Node.PROCESS_MODE_DISABLED
	for title: String in LIGHTS:
		var l: Dictionary = LIGHTS[title]
		for p in parts:
			p.sun.visible = l.has("sun")
			p.sun.light_cull_mask = 2 if l.has("masked") else 0xFFFFF
			p.second.visible = l.has("second")
			p.lamp.visible = l.has("lamp")
			p.probe.visible = l.has("probe")
			var source := Environment.AMBIENT_SOURCE_DISABLED
			if l.has("sky"):
				source = Environment.AMBIENT_SOURCE_SKY
			elif l.has("ambient"):
				source = Environment.AMBIENT_SOURCE_COLOR
			p.env.ambient_light_source = source
			p.env.reflected_light_source = Environment.REFLECTION_SOURCE_SKY if l.has("sky") else Environment.REFLECTION_SOURCE_DISABLED
			p.env.ambient_light_color = Color(0.6, 0.7, 0.8)
		await _settled()
		var lit := _shots()
		for p in parts:
			p.hair.visible = false
		await _settled()
		var bare := _shots()
		for p in parts:
			p.hair.visible = true
		_compare(title, lit, bare, l.limit)
	print("HAIRPOINT_RESULT ", "FAIL" if failed else "PASS")
	get_tree().quit(1 if failed else 0)


func _compare(title: String, lit: Array[Image], bare: Array[Image], limit: float) -> void:
	var size := lit[0].get_size()
	var mean := [Vector3(), Vector3()]
	var apart := 0.0
	var count := 0
	for y in size.y:
		for x in size.x:
			var a := lit[0].get_pixel(x, y)
			var b := lit[1].get_pixel(x, y)
			var under := bare[0].get_pixel(x, y)
			if absf(a.r - under.r) + absf(a.g - under.g) + absf(a.b - under.b) < 0.03:
				continue
			mean[0] += Vector3(a.r, a.g, a.b) * 255.0
			mean[1] += Vector3(b.r, b.g, b.b) * 255.0
			apart += (absf(a.r - b.r) + absf(a.g - b.g) + absf(a.b - b.b)) * 85.0
			count += 1
	mean[0] /= maxf(count, 1.0)
	mean[1] /= maxf(count, 1.0)
	apart /= maxf(count, 1.0)
	var shift: Vector3 = (mean[1] - mean[0]).abs()
	_check(count > 2000 and apart <= limit and maxf(shift.x, maxf(shift.y, shift.z)) <= 0.5 * limit,
			"%s: %d pixels of hair, %.2f levels apart (at most %.1f), mean %s and %s" % [title, count, apart, limit, mean[0].snappedf(0.1), mean[1].snappedf(0.1)])
	if args.has("out"):
		var out := Image.create_empty(size.x * 3, size.y, false, Image.FORMAT_RGB8)
		out.blit_rect(lit[0], Rect2i(Vector2i(), size), Vector2i())
		out.blit_rect(lit[1], Rect2i(Vector2i(), size), Vector2i(size.x, 0))
		for y in size.y:
			for x in size.x:
				var d := lit[0].get_pixel(x, y) - lit[1].get_pixel(x, y)
				out.set_pixel(size.x * 2 + x, y, Color(absf(d.r) * 4.0, absf(d.g) * 4.0, absf(d.b) * 4.0))
		out.save_png("%s_%s.png" % [args.out, title.replace(" ", "_")])


func _own_mode(hair: PhysXHair3D) -> bool:
	for c in hair.get_children(true):
		if c is GeometryInstance3D and c.material_override is ShaderMaterial and "HAIR_POINT_LIGHT\n" in c.material_override.shader.code.get_slice("uniform", 0):
			return true
	return false


func _shots() -> Array[Image]:
	var out: Array[Image] = []
	for v in views:
		var im := v.get_texture().get_image()
		im.convert(Image.FORMAT_RGB8)
		out.append(im)
	return out


# Until every pipeline is there, and the sky's and the probe's maps.
func _settled() -> void:
	await _frames(12)
	for i in 600:
		if not RenderingServer.get_rendering_not_ready_reasons() & RenderingServer.RENDERING_NOT_READY_PIPELINE_COMPILATION:
			break
		await _frames(1)
	await _frames(4)


func _frames(count: int) -> void:
	for i in count:
		await RenderingServer.frame_post_draw


func _check(ok: bool, what: String) -> void:
	print("HAIRPOINT ", "ok   " if ok else "FAIL ", what)
	failed = failed or not ok
