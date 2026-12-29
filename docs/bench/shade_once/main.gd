extends Node3D
# render_mode shade_once (docs/ideas/shade-once.md): a finely tessellated, transparent, wavy sheet over a checked floor,
# with a box standing through it. The same frame with the setting off and on must match, and the counters must say the
# sheet was shaded once only where it can be. Mobile renderer:
#   godot --path docs/bench/shade_once --rendering-method mobile
# Exit code 0: all passed. --shots=DIR keeps the pictures.

const SETTING := "rendering/shading/shade_once/enabled"
const SHEET := "
shader_type spatial;
render_mode blend_mix, cull_disabled, %s;
uniform sampler2D screen : hint_screen_texture, filter_linear, repeat_disable;
uniform float cut = 0.0;
varying vec2 v_place;
varying mediump vec4 v_shape;
varying float v_height;
void vertex() {
	float a = VERTEX.x * 2.1;
	float b = VERTEX.z * 1.7;
	VERTEX.y += 0.12 * sin(a) * cos(b);
	NORMAL = normalize(vec3(-0.12 * 2.1 * cos(a) * cos(b), 1.0, 0.12 * 1.7 * sin(a) * sin(b)));
	v_place = VERTEX.xz;
	v_shape = vec4(NORMAL, 0.5 + 0.5 * sin(a));
	v_height = VERTEX.y;
}
void fragment() {
	if (length(v_place) < cut) {
		discard;
	}
	vec2 width = fwidth(v_place * 4.0);
	vec2 cell = abs(fract(v_place * 4.0) - 0.5);
	float line = smoothstep(0.5 - 1.5 * max(width.x, width.y), 0.5, max(cell.x, cell.y));
	vec3 n = normalize(v_shape.xyz);
	NORMAL = normalize((VIEW_MATRIX * vec4(FRONT_FACING ? n : -n, 0.0)).xyz);
	vec3 behind = textureLod(screen, SCREEN_UV + n.xz * 0.05, 0.0).rgb;
	vec3 place = (INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xyz;
	ALBEDO = mix(vec3(0.05, 0.2, 0.4), vec3(v_shape.w, 0.5 + v_height * 3.0, FRAGCOORD.z * 4.0), 0.5);
	ALPHA = mix(0.5, 0.9, line) * smoothstep(3.0, 2.8, abs(place.x));
	ROUGHNESS = 0.3;
	EMISSION = behind * 0.2;
}
"
const FLAT := "
shader_type spatial;
render_mode blend_mix, cull_disabled, shade_once;
varying flat int v_side;
void vertex() {
	v_side = VERTEX_ID & 1;
}
void fragment() {
	ALBEDO = vec3(float(v_side));
	ALPHA = 0.5;
}
"

var failed := 0
var shots := ""
var settle := 4 # Frames before a picture.


func check(p_what: String, p_ok: bool) -> void:
	print("SHADE_ONCE %s: %s" % ["ok" if p_ok else "FAILED", p_what])
	if not p_ok:
		failed += 1


func sheet(p_code: String, p_y: float) -> MeshInstance3D:
	var mesh := PlaneMesh.new()
	mesh.size = Vector2(6.0, 4.0)
	mesh.subdivide_width = 160
	mesh.subdivide_depth = 160
	var material := ShaderMaterial.new()
	material.shader = Shader.new()
	material.shader.code = p_code
	mesh.material = material
	var node := MeshInstance3D.new()
	node.mesh = mesh
	node.position.y = p_y
	add_child(node)
	return node


func picture(p_on: bool, p_name: String) -> Image:
	ProjectSettings.set_setting(SETTING, p_on)
	for i in settle:
		await RenderingServer.frame_post_draw
	var image := get_viewport().get_texture().get_image()
	image.convert(Image.FORMAT_RGB8)
	if not shots.is_empty():
		image.save_png(shots.path_join(p_name + ("_on" if p_on else "_off") + ".png"))
	return image


func counters() -> Vector2i:
	RenderingServer.get_perf_feature_counters()
	for i in 3:
		await RenderingServer.frame_post_draw
	var all := RenderingServer.get_perf_feature_counters()
	return Vector2i(all["shade_once_asked"], all["shade_once_drawn"])


# The mean difference of a channel, and the share of pixels whose largest is over 8 of 255.
func difference(p_a: Image, p_b: Image) -> Vector2:
	var a := p_a.get_data()
	var b := p_b.get_data()
	var sum := 0
	var far := 0
	for i in range(0, a.size(), 3):
		var worst := 0
		for c in 3:
			var d := absi(a[i + c] - b[i + c])
			sum += d
			worst = maxi(worst, d)
		far += int(worst > 8)
	return Vector2(float(sum) / a.size(), float(far) * 3.0 / a.size())


# A changed setting is taken over once its pipelines are made (docs/bench/settings_no_freeze).
func taken() -> void:
	var quiet := 0
	while quiet < 5:
		await RenderingServer.frame_post_draw
		quiet = quiet + 1 if RenderingServer.get_rendering_not_ready_reasons() == 0 else 0


# p_noise: how far two pictures of the same setting are apart.
func same(p_name: String, p_drawn: Vector2i, p_noise := 0.0) -> void:
	var off: Image = await picture(false, p_name)
	var none: Vector2i = await counters()
	check("%s, off: %d ask, %d shaded once" % [p_name, none.x, none.y], none == Vector2i(p_drawn.x, 0))
	var on: Image = await picture(true, p_name)
	var some: Vector2i = await counters()
	check("%s, on: %d ask, %d shaded once" % [p_name, some.x, some.y], some == p_drawn)
	var d := difference(off, on)
	check("%s, same picture: mean %.3f, %.3f %% of pixels differ" % [p_name, d.x, d.y * 100.0], d.x < 0.1 + p_noise and d.y < 0.002)


func _ready() -> void:
	for arg in OS.get_cmdline_user_args():
		if arg.begins_with("--shots="):
			shots = arg.trim_prefix("--shots=")
	if RenderingServer.get_current_rendering_method() != "mobile":
		print("SHADE_ONCE needs --rendering-method mobile")
		get_tree().quit(1)
		return

	var camera := Camera3D.new()
	add_child(camera)
	camera.look_at_from_position(Vector3(1.0, 1.7, 3.2), Vector3(0.0, 0.0, 0.0))
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-50.0, 30.0, 0.0)
	add_child(sun)
	var floor_mesh := MeshInstance3D.new()
	floor_mesh.mesh = BoxMesh.new()
	floor_mesh.mesh.size = Vector3(8.0, 0.1, 6.0)
	floor_mesh.position.y = -1.6
	add_child(floor_mesh)
	var post := MeshInstance3D.new()
	post.mesh = BoxMesh.new()
	post.mesh.size = Vector3(0.4, 1.4, 0.4)
	post.mesh.material = StandardMaterial3D.new()
	post.mesh.material.albedo_color = Color(0.9, 0.3, 0.1)
	add_child(post)

	var view := get_viewport()
	var water := sheet(SHEET % "shade_once", 0.0)
	await same("sheet", Vector2i(1, 1))
	var with: Image = await picture(true, "sheet, seen")
	water.hide()
	var share := difference(with, await picture(true, "sheet, hidden")).y
	water.show()
	check("sheet, drawn over %.0f %% of the picture" % (share * 100.0), share > 0.2)
	(water.mesh.material as ShaderMaterial).set_shader_parameter("cut", 0.8)
	await same("discard", Vector2i(1, 1))
	(water.mesh.material as ShaderMaterial).set_shader_parameter("cut", 0.0)

	# Steep enough that no wave hides another: shaded once, only the nearest of them is drawn.
	camera.look_at_from_position(Vector3(0.5, -1.3, 1.3), Vector3(0.0, 0.0, 0.0))
	await same("from below", Vector2i(1, 1))
	camera.look_at_from_position(Vector3(1.0, 1.7, 3.2), Vector3(0.0, 0.0, 0.0))

	camera.projection = Camera3D.PROJECTION_ORTHOGONAL
	camera.size = 4.0
	await same("orthogonal", Vector2i(1, 1))
	camera.projection = Camera3D.PROJECTION_PERSPECTIVE

	view.scaling_3d_scale = 0.5
	await same("half size", Vector2i(1, 1))

	# The picture moves by part of a pixel every frame: with counters()'s 3, both pictures come after the same offsets.
	view.scaling_3d_mode = Viewport.SCALING_3D_MODE_GSR2
	settle = 93
	var upscales: int = RenderingServer.get_perf_feature_counters()["temporal_upscales"]
	var first: Image = await picture(false, "temporal upscaling, first")
	await counters()
	var noise := difference(first, await picture(false, "temporal upscaling, second")).x
	await counters()
	check("temporal upscaling, two pictures of the same: mean %.3f" % noise, noise < 0.5)
	await same("temporal upscaling", Vector2i(1, 1), noise)
	check("temporal upscaling ran", RenderingServer.get_perf_feature_counters()["temporal_upscales"] > upscales)
	settle = 4
	view.scaling_3d_mode = Viewport.SCALING_3D_MODE_BILINEAR
	view.scaling_3d_scale = 1.0

	# One a view: the second sheet draws as usual.
	var second := sheet(SHEET % "shade_once", 0.4)
	second.scale = Vector3(0.5, 1.0, 0.5)
	await same("two sheets", Vector2i(2, 1))
	second.free()

	view.msaa_3d = Viewport.MSAA_4X
	await taken()
	await same("MSAA", Vector2i(1, 0))
	view.msaa_3d = Viewport.MSAA_DISABLED
	await taken()

	# Varyings that can't be kept, and a shader that doesn't ask.
	water.free()
	water = sheet(FLAT, 0.0)
	await same("flat integers", Vector2i(0, 0))
	water.free()
	water = sheet(SHEET % "diffuse_lambert", 0.0)
	await same("not asked", Vector2i(0, 0))

	print("SHADE_ONCE %s" % ("PASSED" if failed == 0 else "%d FAILED" % failed))
	get_tree().quit(1 if failed > 0 else 0)
