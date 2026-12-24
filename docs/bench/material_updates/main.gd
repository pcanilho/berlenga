extends Node3D
# Material updates: a global texture several systems publish to in turn, and parameters set to the value they have.
# Draws a grid of quads, each with a material of its own that reads one global texture, one array and one colour, and
# checks what is on screen after every kind of change (docs/ideas/frame-setup-material-updates.md).
#
#   godot --path docs/bench/material_updates --rendering-driver vulkan -- [--test] [--pt] [--wide] [--materials=N]
#     --test         check and quit: MATERIALS_RESULT PASS|FAIL
#     --pt           path traced
#     --wide         materials of more than 512 bytes, which the path tracer keeps in buffers of their own
#     --materials=N  quads and materials (400)
#
# It ends with STEADY_FRAMES frames in which three publishers set the global texture, an instance is freed after each
# of them and every material gets its parameters again, unchanged. With BERLENGA_FRAME_CPU_STATS=20 those frames must rebuild no material:
#   tools/material_updates_gate.py LOG

const GLOBAL := "bench_shared_map"
const STEADY_FRAMES := 70
const SHADER := """shader_type spatial;
render_mode unshaded;
global uniform sampler2D bench_shared_map : source_color, filter_nearest;
uniform vec4 tint = vec4(1.0);
uniform float gains[2];
WIDE
void fragment() {
	ALBEDO = texture(bench_shared_map, vec2(0.5)).rgb * tint.rgb * gains[0]EXTRA;
}
"""

var args := {}
var materials: Array[ShaderMaterial] = []
var failed := 0
var settle := 2


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		var kv := a.trim_prefix("--").split("=")
		args[kv[0]] = kv[1] if kv.size() > 1 else "1"
	var environment := Environment.new()
	environment.background_mode = Environment.BG_COLOR
	environment.background_color = Color.BLACK
	if args.has("pt"):
		settle = 4
		environment.pathtracing_enabled = true
		environment.pathtracing_samples_per_pixel = 1
		environment.pathtracing_max_bounces = 1
	var world := WorldEnvironment.new()
	world.environment = environment
	add_child(world)

	var red := _texture(Color.RED)
	RenderingServer.global_shader_parameter_add(GLOBAL, RenderingServer.GLOBAL_VAR_TYPE_SAMPLER2D, red.get_rid())
	var shader := Shader.new()
	# Its last element is read, so that a block cut short or left behind shows.
	shader.code = SHADER.replace("WIDE", "uniform vec4 wide[48];" if args.has("wide") else "").replace("EXTRA", " * wide[47].rgb" if args.has("wide") else "")
	var wide := PackedColorArray()
	wide.resize(48)
	wide.fill(Color.WHITE)
	var count := int(args.get("materials", "400"))
	var columns := ceili(sqrt(count * 16.0 / 9.0))
	var rows := ceili(float(count) / columns)
	var quad := QuadMesh.new()
	quad.size = Vector2.ONE * 1.02
	for i in columns * rows:
		var material := ShaderMaterial.new()
		material.shader = shader
		material.set_shader_parameter("tint", Color.WHITE)
		material.set_shader_parameter("gains", PackedFloat32Array([1.0, 1.0]))
		if args.has("wide"):
			material.set_shader_parameter("wide", wide)
		materials.push_back(material)
		var tile := MeshInstance3D.new()
		tile.mesh = quad
		tile.material_override = material
		tile.position = Vector3(i % columns - (columns - 1) * 0.5, i / columns - (rows - 1) * 0.5, 0.0)
		add_child(tile)
	var camera := Camera3D.new()
	camera.projection = Camera3D.PROJECTION_ORTHOGONAL
	camera.size = rows * 0.9
	camera.position.z = 5.0
	add_child(camera)
	_run(red)


func _texture(color: Color) -> ImageTexture:
	return ImageTexture.create_from_image(_image(color))


func _image(color: Color) -> Image:
	var image := Image.create_empty(4, 4, false, Image.FORMAT_RGBA8)
	image.fill(color)
	return image


func _publish(texture: Texture2D) -> void:
	RenderingServer.global_shader_parameter_set(GLOBAL, texture.get_rid() if texture else RID())


# Every tile must show the colour (the quads cover the whole view).
func _check(what: String, color: Color) -> void:
	for i in settle:
		await RenderingServer.frame_post_draw
	var image := get_viewport().get_texture().get_image()
	var worst := 0.0
	for y in range(2, image.get_height(), 4):
		for x in range(2, image.get_width(), 4):
			var c := image.get_pixel(x, y)
			worst = maxf(worst, maxf(absf(c.r - color.r), maxf(absf(c.g - color.g), absf(c.b - color.b))))
	var ok := worst < 0.06
	failed += 0 if ok else 1
	print("%s %s (off by %.3f, centre %s)" % ["PASS" if ok else "FAIL", what, worst, image.get_pixel(image.get_width() / 2, image.get_height() / 2)])


func _run(red: ImageTexture) -> void:
	for i in 60 if args.has("pt") else 10:
		await RenderingServer.frame_post_draw
	var green := _texture(Color.GREEN)
	var blue := _texture(Color.BLUE)
	var white := _texture(Color.WHITE)
	await _check("first texture", Color.RED)
	_publish(green)
	await _check("another texture", Color.GREEN)
	_publish(blue)
	_publish(white)
	_publish(red)
	await _check("three publishers, the last one wins", Color.RED)
	_publish(blue)
	_publish(red)
	_publish(blue)
	await _check("three publishers, a new last one", Color.BLUE)
	RenderingServer.global_shader_parameter_set_override(GLOBAL, green.get_rid())
	await _check("override", Color.GREEN)
	_publish(red)
	await _check("set under an override", Color.GREEN)
	RenderingServer.global_shader_parameter_set_override(GLOBAL, null)
	await _check("override removed", Color.RED)
	red.update(_image(Color.YELLOW))
	_publish(red)
	await _check("same texture, new contents", Color.YELLOW)
	RenderingServer.global_shader_parameter_remove(GLOBAL)
	RenderingServer.global_shader_parameter_add(GLOBAL, RenderingServer.GLOBAL_VAR_TYPE_SAMPLER2D, blue.get_rid())
	await _check("removed and added again", Color.BLUE)
	var passing := _texture(Color.GREEN)
	_publish(passing)
	await _check("a texture about to be freed", Color.GREEN)
	_publish(white)
	passing = null
	await _check("replaced as it was freed", Color.WHITE)

	for material in materials:
		material.set_shader_parameter("tint", Color.RED)
	await _check("parameter", Color.RED)
	for material in materials:
		material.set_shader_parameter("tint", Color.GREEN)
		material.set_shader_parameter("tint", Color.GREEN)
	await _check("parameter set twice", Color.GREEN)
	for material in materials:
		material.set_shader_parameter("tint", null)
	await _check("parameter back to its default", Color.WHITE)
	var gains := PackedFloat32Array([0.0, 1.0])
	for material in materials:
		material.set_shader_parameter("gains", gains)
	await _check("array", Color.BLACK)
	gains[0] = 1.0
	for material in materials:
		material.set_shader_parameter("gains", gains)
	await _check("array changed in place", Color.WHITE)

	# Instances freed with changes still waiting (mesh, material, place, skeleton) leave nothing behind.
	var scenario := get_world_3d().scenario
	var cover := QuadMesh.new()
	cover.size = Vector2(100.0, 100.0)
	var skeleton := RenderingServer.skeleton_create()
	RenderingServer.skeleton_allocate_data(skeleton, 1)
	for i in 16:
		var instance := RenderingServer.instance_create2(cover.get_rid(), scenario)
		if i % 2:
			await RenderingServer.frame_post_draw
		RenderingServer.instance_set_transform(instance, Transform3D(Basis(), Vector3(0.0, 0.0, 1.0 + i * 0.1)))
		RenderingServer.instance_geometry_set_material_override(instance, materials[i].get_rid())
		RenderingServer.instance_attach_skeleton(instance, skeleton)
		RenderingServer.instance_set_base(instance, cover.get_rid() if i % 3 else RID())
		RenderingServer.free_rid(instance)
	RenderingServer.free_rid(skeleton)
	cover = null
	await _check("instances freed with changes waiting", Color.WHITE)

	# A new value every frame, for longer than frames are in flight: every frame shows its own.
	var settled := settle
	settle = 1
	for i in 12:
		var color: Color = [Color.RED, Color.GREEN, Color.BLUE, Color.YELLOW, Color.MAGENTA][i % 5]
		for material in materials:
			material.set_shader_parameter("tint", color)
		await _check("a new value every frame, frame %d" % i, color)
	settle = settled

	print("MATERIALS_STEADY")
	for material in materials:
		material.set_shader_parameter("tint", Color.GREEN)
	var quad_rid: RID = (get_child(1) as MeshInstance3D).mesh.get_rid()
	for i in STEADY_FRAMES:
		# Between two publishers an instance is freed, as streamed tiles are: it must not apply what is set so far.
		for texture in [red, blue, white]:
			var passing_by := RenderingServer.instance_create2(quad_rid, scenario)
			_publish(texture)
			RenderingServer.free_rid(passing_by)
		for material in materials:
			RenderingServer.material_set_param(material.get_rid(), "tint", Color.GREEN)
		await RenderingServer.frame_post_draw
	await _check("steady frames", Color.GREEN)
	print("MATERIALS_RESULT %s" % ("PASS" if failed == 0 else "FAIL"))
	if args.has("test"):
		get_tree().quit(1 if failed else 0)
