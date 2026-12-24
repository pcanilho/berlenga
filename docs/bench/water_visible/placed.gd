extends SceneTree
# Water and glass are left out where nothing sees their bounds (rendering/transparency/cull_hidden_refraction): the bounds
# must hold what their shaders draw.
#
#   xvfb-run -a godot --path docs/bench/water_visible --rendering-driver vulkan --resolution 320x180 --script placed.gd
#
# screen quad: a material that reads the screen and places itself on it (POSITION), its mesh behind a wall.
# high lake:   PhysXWaterSurface3D with a water_level 6 m over its node, seen over a wall that hides the node's own height.
# Each is drawn with the setting on and off, and hidden: on must change as many pixels as off does, within a fifth (the
# waves move between the two pictures).
# boxes:       the culling boxes of a sea with an 8 m swell, a lake raised 6 m and a river with live water hold their waves.
# Prints PLACED_RESULT PASS or FAIL.

const SETTING := "rendering/transparency/cull_hidden_refraction"
var good := true


func _initialize() -> void:
	_run.call_deferred()


func check(p_ok: bool, p_what: String) -> void:
	good = good and p_ok
	print("PASS: " if p_ok else "FAIL: ", p_what)


func picture() -> Image:
	for i in 6:
		await RenderingServer.frame_post_draw
	return root.get_texture().get_image()


func changed(p_a: Image, p_b: Image) -> int:
	var n := 0
	for y in p_a.get_height():
		for x in p_a.get_width():
			var a := p_a.get_pixel(x, y)
			var b := p_b.get_pixel(x, y)
			n += int(maxf(absf(a.r - b.r), maxf(absf(a.g - b.g), absf(a.b - b.b))) > 0.03)
	return n


func compare(p_node: Node3D, p_what: String) -> void:
	p_node.visible = false
	var without: Image = await picture()
	p_node.visible = true
	for i in 30:
		await process_frame
	while RenderingServer.get_rendering_not_ready_reasons() != 0:
		await process_frame
	ProjectSettings.set_setting(SETTING, false)
	var off := changed(await picture(), without)
	ProjectSettings.set_setting(SETTING, true)
	var on := changed(await picture(), without)
	check(off > 500 and absi(on - off) <= off / 5, "%s: changes %d pixels with the setting, %d without it" % [p_what, on, off])


func drawn_box(p_node: Node3D) -> AABB:
	for c in p_node.get_children(true):
		var m := c as MeshInstance3D
		if m != null and m.mesh != null and m.mesh.get_surface_count() > 0 and m.custom_aabb.has_volume():
			return m.custom_aabb
	return AABB()


func wall(p_top: float, p_z: float) -> MeshInstance3D:
	var m := MeshInstance3D.new()
	m.mesh = BoxMesh.new()
	m.mesh.size = Vector3(200, 100, 0.5)
	m.position = Vector3(0, p_top - 50.0, p_z)
	root.add_child(m)
	return m


func _run() -> void:
	var env := WorldEnvironment.new()
	env.environment = Environment.new()
	env.environment.background_mode = Environment.BG_COLOR
	env.environment.background_color = Color(0.5, 0.6, 0.7)
	env.environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.environment.ambient_light_color = Color(0.5, 0.6, 0.7)
	root.add_child(env)
	var cam := Camera3D.new()
	root.add_child(cam)
	cam.make_current()

	cam.look_at_from_position(Vector3(0, 0, 10), Vector3.ZERO)
	var near := wall(50.0, 5.0)
	var quad := MeshInstance3D.new()
	quad.mesh = QuadMesh.new()
	quad.mesh.size = Vector2(2, 2)
	var mat := ShaderMaterial.new()
	mat.shader = Shader.new()
	mat.shader.code = "shader_type spatial;
render_mode unshaded, cull_disabled;
uniform sampler2D screen : hint_screen_texture;
void vertex() { POSITION = vec4(VERTEX.xy * 0.5, 0.9, 1.0); }
void fragment() { ALBEDO = vec3(1.0, 0.2, 0.1) * textureLod(screen, SCREEN_UV, 0.0).rgb; }
"
	quad.material_override = mat
	root.add_child(quad)
	await compare(quad, "screen quad")
	quad.free()
	near.free()

	# (The drawn water reaches 20 m to each side of the node, and its box 4 m further.)
	cam.look_at_from_position(Vector3(0, 8, 35), Vector3(0, 7, 0))
	near = wall(7.15, 25.0)
	var behind := wall(50.0, -9.0) # nothing is seen past it, where the lines of sight come lower
	var lake := PhysXWaterSurface3D.new()
	lake.domain_size = Vector2(16, 16)
	lake.depth = 2.0
	lake.water_level = 6.0
	lake.wave_cascades = 1
	root.add_child(lake)
	await compare(lake, "high lake")
	var box := drawn_box(lake)
	check(box.has_point(Vector3(0, 8, 0)) and box.has_point(Vector3(0, 4, 0)), "a lake raised 6 m: box from %.1f to %.1f m" % [box.position.y, box.end.y])
	lake.water_level = 1.0
	await process_frame
	box = drawn_box(lake)
	check(box.has_point(Vector3(0, 3, 0)) and box.position.y > -5.0, "lowered to 1 m: box from %.1f to %.1f m" % [box.position.y, box.end.y])
	lake.free()
	near.free()
	behind.free()

	var sea := PhysXWaterSurface3D.new()
	sea.domain_size = Vector2(32, 32)
	sea.render_extent = 400.0
	sea.wave_cascades = 1
	root.add_child(sea)
	await process_frame
	var calm := drawn_box(sea).end.y
	sea.swell_height = 8.0
	await process_frame
	check(drawn_box(sea).end.y > maxf(calm, 9.0), "a sea with 8 m of swell: box up to %.1f m, %.1f m without" % [drawn_box(sea).end.y, calm])
	sea.free()

	var river := PhysXRiver3D.new()
	river.curve = Curve3D.new()
	river.curve.add_point(Vector3(-40, 0, 0))
	river.curve.add_point(Vector3(40, -0.2, 0))
	river.snap_to_ground = false
	river.discharge = 6.0
	river.default_width = 6.0
	river.depths = PackedFloat32Array([1.0])
	root.add_child(river)
	for i in 3:
		await physics_frame
	river.rebuild()
	await physics_frame
	var still := drawn_box(river)
	river.live_flow = true
	var live := drawn_box(river)
	check(still.size.x > 70.0 and live.end.y > still.end.y + 1.0, "a river: box up to %.2f m, %.2f m with live water" % [still.end.y, live.end.y])
	print("PLACED_RESULT %s" % ("PASS" if good else "FAIL"))
	quit(0 if good else 1)
