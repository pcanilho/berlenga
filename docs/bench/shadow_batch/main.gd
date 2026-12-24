extends Node3D
# Path tracing, inline shadow rays: surfaces of one custom shader decided in one call must not change each other, and
# the call must know what the traced shadow ray knows.
# Cards: one discards everything, the other nothing. The solid card's shadow has to be the same alone, with the clear
# card above it and with the clear card below it.
# Media: boxes of one shader, one inside the other, seen with inline shadow rays and then with traced ones, which
# decide every surface by itself. Only the murky box writes ABSORPTION, so the clear one has to stay clear. The
# scattering box checks the light that reaches its similar medium (medium_max_scatter_events 0 here), which shadow rays
# from the raygen (raygen_inline_shadows, on here) have to leave by that medium.
#   --part=NAME  cards or media alone (both by default; the shaders take minutes to build on a software GPU)
#   --out=FILE   the still (FILE_media_inline.png and FILE_media_traced.png beside it)
# Prints the brightness of each; exit code 1 when a shadow isn't dark or a medium differs by more than 3%.

const CARD := "shader_type spatial;
render_mode cull_disabled;
uniform bool clear;
void fragment() {
	if (clear) {
		discard;
	}
	ALBEDO = vec3(0.5);
}"
const MEDIUM := "shader_type spatial;
render_mode cull_disabled;
uniform float murk;
uniform float scatter;
void fragment() {
	ALBEDO = vec3(1.0);
	ROUGHNESS = 0.0;
	TRANSMISSION = 1.0;
	IOR = 1.02;
	if (murk > 0.0) {
		ABSORPTION = vec3(murk);
	}
	if (scatter > 0.0) {
		SCATTERING = vec3(scatter);
		SCATTERING_ANISOTROPY = 0.9;
	}
}"

var out := ""
var part := ""


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--out="): out = a.get_slice("=", 1)
		elif a.begins_with("--part="): part = a.get_slice("=", 1)
	var env := WorldEnvironment.new()
	env.environment = Environment.new()
	env.environment.background_mode = Environment.BG_COLOR
	env.environment.pathtracing_enabled = true
	env.environment.pathtracing_samples_per_pixel = 4
	env.environment.pathtracing_max_bounces = 4
	add_child(env)
	# The sun leans, so the camera sees the shadows beside the cards.
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-45, 0, 0)
	sun.shadow_enabled = true
	add_child(sun)
	var ground := MeshInstance3D.new()
	ground.mesh = PlaneMesh.new()
	ground.mesh.size = Vector2(20, 20)
	ground.material_override = StandardMaterial3D.new()
	add_child(ground)
	var cam := Camera3D.new()
	cam.position = Vector3(0, 8, -4)
	cam.rotation_degrees = Vector3(-65, 180, 0)
	add_child(cam)
	var ok := true
	if part != "media":
		ok = await _cards(cam)
	if part != "cards":
		ok = await _media(cam) and ok
	print("SHADOW_BATCH ", "PASS" if ok else "FAIL")
	get_tree().quit(0 if ok else 1)


func _cards(p_cam: Camera3D) -> bool:
	var shader := Shader.new()
	shader.code = CARD
	for column in 3:
		var x := (column - 1) * 2.5
		_card(shader, Vector3(x, 3.0, 3.0), false)
		if column > 0:
			var y := 3.5 if column == 1 else 2.5
			_card(shader, Vector3(x, y, y), true)
	for i in 12:
		await RenderingServer.frame_post_draw
	var img := get_viewport().get_texture().get_image()
	if out != "":
		img.save_png(out)
	var ok := true
	for column in 4:
		var c := Vector2i(p_cam.unproject_position(Vector3((column - 1) * 2.5 if column < 3 else 1.25, 0, 0)))
		var sum := 0.0
		for y in range(-4, 5):
			for x in range(-4, 5):
				sum += img.get_pixel(c.x + x, c.y + y).get_luminance() / 81.0
		var good := sum < 0.1 if column < 3 else sum > 0.4
		ok = ok and good
		print("SHADOW_BATCH %s: %.3f %s" % [["alone", "clear card above", "clear card below", "open ground"][column], sum, "ok" if good else "WRONG"])
	for card in get_tree().get_nodes_in_group("cards"):
		card.queue_free()
	return ok


# Where the cards stood, now boxes standing in the ground; the inline picture against the traced one.
func _media(p_cam: Camera3D) -> bool:
	var medium := Shader.new()
	medium.code = MEDIUM
	# Each pair in both orders of the scene too: which surface the ray meets first is the driver's to choose.
	_box(medium, -5.0, 1.0, 0.5, 0.0)
	_box(medium, -5.0, 1.6, 0.0, 0.0)
	_box(medium, -2.5, 1.6, 0.0, 0.0)
	_box(medium, -2.5, 1.0, 0.5, 0.0)
	_box(medium, 0.0, 1.0, 0.0, 0.0)
	_box(medium, 0.0, 1.6, 0.5, 0.0)
	_box(medium, 2.5, 1.6, 0.5, 0.0)
	_box(medium, 2.5, 1.0, 0.0, 0.0)
	_box(medium, 5.0, 1.6, 0.0, 3.0)
	var seen: Array[PackedFloat32Array] = []
	for traced in [false, true]:
		ProjectSettings.set_setting("rendering/pathtracing/inline_shadow_rays", not traced)
		for i in 6:
			await RenderingServer.frame_post_draw
		var sums := PackedFloat32Array([0.0, 0.0, 0.0, 0.0, 0.0])
		for i in 48:
			await RenderingServer.frame_post_draw
			var img := get_viewport().get_texture().get_image()
			if i == 0 and out != "":
				img.save_png("%s_media_%s.png" % [out.get_basename(), "traced" if traced else "inline"])
			for column in 5:
				var c := Vector2i(p_cam.unproject_position(Vector3((column - 2) * 2.5, 0.0, 0.0)))
				for y in range(-5, 6):
					for x in range(-5, 6):
						sums[column] += img.get_pixel(c.x + x, c.y + y).srgb_to_linear().get_luminance() / (121.0 * 48.0)
		seen.append(sums)
	var ok := true
	for column in 5:
		var good := seen[1][column] > 0.01 and absf(seen[0][column] / seen[1][column] - 1.0) < 0.03
		ok = ok and good
		print("SHADOW_BATCH %s: inline %.4f, traced %.4f %s" % [["murky in clear", "murky in clear, added last", "clear in murky", "clear in murky, added last", "scattering"][column], seen[0][column], seen[1][column], "ok" if good else "WRONG"])
	return ok


func _box(p_shader: Shader, p_x: float, p_size: float, p_murk: float, p_scatter: float) -> void:
	var box := MeshInstance3D.new()
	box.mesh = BoxMesh.new()
	box.mesh.size = Vector3(p_size, p_size * 2.0, p_size)
	box.position.x = p_x
	box.material_override = ShaderMaterial.new()
	box.material_override.shader = p_shader
	box.material_override.set_shader_parameter("murk", p_murk)
	box.material_override.set_shader_parameter("scatter", p_scatter)
	add_child(box)


func _card(p_shader: Shader, p_pos: Vector3, p_clear: bool) -> void:
	var card := MeshInstance3D.new()
	card.mesh = PlaneMesh.new()
	card.mesh.size = Vector2(1.5, 1.5)
	card.position = p_pos
	card.material_override = ShaderMaterial.new()
	card.material_override.shader = p_shader
	card.material_override.set_shader_parameter("clear", p_clear)
	card.add_to_group("cards")
	add_child(card)
