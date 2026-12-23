extends Node3D
# PREMUL_ALPHA_FACTOR on premultiplied cards: the same card written two ways has to look the same on every renderer.
# Left: full colour, scaled by PREMUL_ALPHA_FACTOR. Right: the colour multiplied by hand, factor left alone.
# Top pair lit, middle pair glowing, bottom pair clear (alpha 0.001; the right one discards), which has to leave the
# wall behind as it is.
#   --pt         path traced (Forward+)
#   --out=FILE   the still
# Prints the mean colour of each card; exit code 1 when a pair differs, or the clear pair shows.

const CARD := "shader_type spatial;
render_mode blend_premul_alpha, cull_disabled, depth_draw_never, shadows_disabled;
uniform float cover;
uniform float glow;
void fragment() {
	vec3 color = vec3(0.8, 0.5, 0.3);
	ALPHA = cover;
	SPECULAR = 0.0;
	ROUGHNESS = 1.0;
	%s
}"
const FACTOR := "ALBEDO = color; EMISSION = color * glow; PREMUL_ALPHA_FACTOR = cover;"
const BY_HAND := "ALBEDO = color * cover; EMISSION = color * glow * cover;"


func _ready() -> void:
	var pt := false
	var out := ""
	for a in OS.get_cmdline_user_args():
		if a == "--pt": pt = true
		elif a.begins_with("--out="): out = a.get_slice("=", 1)
	var env := WorldEnvironment.new()
	env.environment = Environment.new()
	env.environment.background_mode = Environment.BG_COLOR
	env.environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.environment.ambient_light_color = Color(0.2, 0.2, 0.2)
	if pt:
		env.environment.pathtracing_enabled = true
		env.environment.pathtracing_samples_per_pixel = 16
		env.environment.pathtracing_max_bounces = 2
	add_child(env)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-20, 25, 0)
	add_child(sun)
	var paint := StandardMaterial3D.new()
	paint.albedo_color = Color(0.3, 0.3, 0.3)
	_quad(Vector2(12, 8), Vector3(0, 0, -3), paint)
	var cases := [["lit", 0.3, 0.0], ["glow", 0.3, 0.6], ["clear", 0.001, 0.0]]
	for row in 3:
		for side in 2:
			var m := ShaderMaterial.new()
			m.shader = Shader.new()
			m.shader.code = CARD % ([FACTOR, BY_HAND][side] if row < 2 or side == 0 else "discard;")
			m.set_shader_parameter("cover", cases[row][1])
			m.set_shader_parameter("glow", cases[row][2])
			_quad(Vector2(1, 1), Vector3(side * 2.0 - 1.0, 1.4 - 1.4 * row, 0), m)
	var cam := Camera3D.new()
	cam.position.z = 5.0
	cam.fov = 50.0
	add_child(cam)
	for i in 12 if pt else 10:
		await RenderingServer.frame_post_draw
	var img := get_viewport().get_texture().get_image()
	if out != "":
		img.save_png(out)
	var wall := _mean(img, cam, Vector3(0, -1.4, 0))
	var ok := true
	for row in 3:
		var a := _mean(img, cam, Vector3(-1, 1.4 - 1.4 * row, 0))
		var b := _mean(img, cam, Vector3(1, 1.4 - 1.4 * row, 0))
		var good := _near(a, b) and (row != 2 or (_near(a, wall) and _near(b, wall)))
		ok = ok and good
		print("PREMUL_FACTOR %s: factor %s, by hand %s, wall %s: %s" % [cases[row][0], a, b, wall, "ok" if good else "DIFFERS"])
	print("PREMUL_FACTOR ", "PASS" if ok else "FAIL")
	get_tree().quit(0 if ok else 1)


func _quad(p_size: Vector2, p_pos: Vector3, p_material: Material) -> void:
	var quad := MeshInstance3D.new()
	quad.mesh = QuadMesh.new()
	quad.mesh.size = p_size
	quad.position = p_pos
	quad.material_override = p_material
	add_child(quad)


# The middle of a card.
func _mean(p_img: Image, p_cam: Camera3D, p_at: Vector3) -> Vector3:
	var c := Vector2i(p_cam.unproject_position(p_at))
	var sum := Vector3.ZERO
	for y in range(-12, 13):
		for x in range(-12, 13):
			var px := p_img.get_pixel(c.x + x, c.y + y)
			sum += Vector3(px.r, px.g, px.b)
	return (sum / 625.0).snapped(Vector3.ONE * 0.001)


func _near(p_a: Vector3, p_b: Vector3) -> bool:
	return (p_a - p_b).abs()[(p_a - p_b).abs().max_axis_index()] < 0.02
