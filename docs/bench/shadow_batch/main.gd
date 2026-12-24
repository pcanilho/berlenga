extends Node3D
# Path tracing, inline shadow rays: surfaces of one custom shader decided in one call must not change each other.
# Two cards of one shader over the ground: one discards everything, the other nothing. The solid card's shadow has to
# be the same alone, with the clear card above it and with the clear card below it.
#   --out=FILE   the still
# Prints the ground's brightness in each shadow; exit code 1 when one isn't dark.

const CARD := "shader_type spatial;
render_mode cull_disabled;
uniform bool clear;
void fragment() {
	if (clear) {
		discard;
	}
	ALBEDO = vec3(0.5);
}"


func _ready() -> void:
	var out := ""
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--out="): out = a.get_slice("=", 1)
	var env := WorldEnvironment.new()
	env.environment = Environment.new()
	env.environment.background_mode = Environment.BG_COLOR
	env.environment.pathtracing_enabled = true
	env.environment.pathtracing_samples_per_pixel = 4
	env.environment.pathtracing_max_bounces = 1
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
	var shader := Shader.new()
	shader.code = CARD
	for column in 3:
		var x := (column - 1) * 2.5
		_card(shader, Vector3(x, 3.0, 3.0), false)
		if column > 0:
			var y := 3.5 if column == 1 else 2.5
			_card(shader, Vector3(x, y, y), true)
	var cam := Camera3D.new()
	cam.position = Vector3(0, 8, -4)
	cam.rotation_degrees = Vector3(-65, 180, 0)
	add_child(cam)
	for i in 12:
		await RenderingServer.frame_post_draw
	var img := get_viewport().get_texture().get_image()
	if out != "":
		img.save_png(out)
	var ok := true
	for column in 4:
		var c := Vector2i(cam.unproject_position(Vector3((column - 1) * 2.5 if column < 3 else 1.25, 0, 0)))
		var sum := 0.0
		for y in range(-4, 5):
			for x in range(-4, 5):
				sum += img.get_pixel(c.x + x, c.y + y).get_luminance() / 81.0
		var good := sum < 0.1 if column < 3 else sum > 0.4
		ok = ok and good
		print("SHADOW_BATCH %s: %.3f %s" % [["alone", "clear card above", "clear card below", "open ground"][column], sum, "ok" if good else "WRONG"])
	print("SHADOW_BATCH ", "PASS" if ok else "FAIL")
	get_tree().quit(0 if ok else 1)


func _card(p_shader: Shader, p_pos: Vector3, p_clear: bool) -> void:
	var card := MeshInstance3D.new()
	card.mesh = PlaneMesh.new()
	card.mesh.size = Vector2(1.5, 1.5)
	card.position = p_pos
	card.material_override = ShaderMaterial.new()
	card.material_override.shader = p_shader
	card.material_override.set_shader_parameter("clear", p_clear)
	add_child(card)
