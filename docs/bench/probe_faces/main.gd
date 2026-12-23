# A mirror ball in a room of objects, seen through one reflection probe that is drawn every frame, once with the depth
# prepass of its faces and once without (rendering/reflections/reflection_probes/no_depth_prepass_max_size). Saves both
# pictures and prints how far apart they are: the two must show the same.
#   godot --path docs/bench/probe_faces --rendering-driver vulkan -- --out=DIR [--stencil] [--early] [--faces=N] [--boxes=N]
# --early: the second picture is taken 8 frames after the switch, while the general (uber) shaders still draw. On a
# software device that needs PIPELINE_CPU_UBERSHADERS=1.
# --faces=N: draw N faces a frame (update_always_faces_per_frame) for the second picture.
# --stencil: an opaque material that writes stencil, which keeps the whole prepass.
extends Node3D

const SETTING := "rendering/reflections/reflection_probes/no_depth_prepass_max_size"
const SETTLE := 90 # Pipelines are ready and the boot splash is gone by then.

var out := "user://"
var stencil := false
var early := false
var faces := 6
var boxes := 60
var images: Array[Image] = []
var frame := 0


func _material(p_color: Color) -> StandardMaterial3D:
	var m := StandardMaterial3D.new()
	m.albedo_color = p_color
	return m


func _add(p_mesh: Mesh, p_material: Material, p_position: Vector3) -> MeshInstance3D:
	var mi := MeshInstance3D.new()
	mi.mesh = p_mesh
	mi.material_override = p_material
	mi.position = p_position
	add_child(mi)
	return mi


# White with holes in a grid: alpha 0, a soft edge, alpha 1.
func _grid_texture() -> ImageTexture:
	var image := Image.create(64, 64, false, Image.FORMAT_RGBA8)
	for y in 64:
		for x in 64:
			var d := Vector2(x % 16 - 8, y % 16 - 8).length()
			image.set_pixel(x, y, Color(1, 1, 1, clampf((d - 3.0) / 4.0, 0.0, 1.0)))
	return ImageTexture.create_from_image(image)


func _ready() -> void:
	for arg in OS.get_cmdline_user_args():
		if arg.begins_with("--out="):
			out = arg.trim_prefix("--out=")
		elif arg == "--stencil":
			stencil = true
		elif arg == "--early":
			early = true
		elif arg.begins_with("--faces="):
			faces = arg.trim_prefix("--faces=").to_int()
		elif arg.begins_with("--boxes="):
			boxes = arg.trim_prefix("--boxes=").to_int()

	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color(0.2, 0.3, 0.5)
	env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.ambient_light_color = Color(0.5, 0.5, 0.5)
	var world := WorldEnvironment.new()
	world.environment = env
	add_child(world)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-50, 30, 0)
	sun.shadow_enabled = true
	add_child(sun)

	var rng := RandomNumberGenerator.new()
	rng.seed = 7
	var box := BoxMesh.new()
	for i in boxes:
		var angle := rng.randf() * TAU
		var far := rng.randf_range(3.5, 9.0)
		var b := _add(box, _material(Color.from_hsv(rng.randf(), 0.7, 0.9)), Vector3(cos(angle) * far, rng.randf_range(-1.5, 3.0), sin(angle) * far))
		b.rotation = Vector3(rng.randf(), rng.randf(), rng.randf()) * TAU
	var floor_mesh := PlaneMesh.new()
	floor_mesh.size = Vector2(30, 30)
	_add(floor_mesh, _material(Color(0.4, 0.4, 0.4)), Vector3(0, -2, 0))

	# One card of each way a surface can be cut out, blended or faded, in front of the boxes.
	var quad := QuadMesh.new()
	quad.size = Vector2(1.6, 1.6)
	var texture := _grid_texture()
	for i in 5:
		var m := _material(Color(1, 0.9, 0.6))
		m.albedo_texture = texture
		m.cull_mode = BaseMaterial3D.CULL_DISABLED
		m.transparency = [BaseMaterial3D.TRANSPARENCY_ALPHA_SCISSOR, BaseMaterial3D.TRANSPARENCY_ALPHA_HASH, BaseMaterial3D.TRANSPARENCY_ALPHA_DEPTH_PRE_PASS, BaseMaterial3D.TRANSPARENCY_ALPHA, BaseMaterial3D.TRANSPARENCY_DISABLED][i]
		for ring in 2: # Two deep, so that one shows through the other.
			var angle := (i + 0.5) / 5.0 * TAU
			var card := _add(quad, m, Vector3(cos(angle), 0.1 * ring, sin(angle)) * (2.2 + 0.5 * ring))
			card.rotation.y = -angle + PI / 2
			if i == 4:
				card.transparency = 0.4
	if stencil:
		var m := _material(Color(1, 0, 0))
		m.stencil_mode = BaseMaterial3D.STENCIL_MODE_OUTLINE
		m.stencil_outline_thickness = 0.1
		_add(box, m, Vector3(0, 0.3, 3))

	var ball := SphereMesh.new()
	ball.radius = 1.0
	ball.height = 2.0
	var mirror := _material(Color.WHITE)
	mirror.metallic = 1.0
	mirror.roughness = 0.0
	_add(ball, mirror, Vector3.ZERO).layers = 2
	var probe := ReflectionProbe.new()
	probe.size = Vector3(40, 20, 40)
	probe.update_mode = ReflectionProbe.UPDATE_ALWAYS
	probe.cull_mask = 1
	probe.enable_shadows = true
	add_child(probe)

	var camera := Camera3D.new()
	camera.position = Vector3(0, 0.4, 2.1)
	add_child(camera)
	camera.look_at(Vector3.ZERO)
	ProjectSettings.set_setting(SETTING, 0)


func _process(_delta: float) -> void:
	frame += 1
	if frame < SETTLE or (images.size() == 1 and frame < SETTLE + (8 if early else SETTLE)):
		return
	var image := get_viewport().get_texture().get_image()
	image.save_png(out.path_join("with_prepass.png" if images.is_empty() else "without_prepass.png"))
	images.push_back(image)
	if images.size() == 1:
		ProjectSettings.set_setting(SETTING, 512)
		ProjectSettings.set_setting("rendering/reflections/reflection_probes/update_always_faces_per_frame", faces)
		return
	var differ := 0
	var most := 0
	var a := images[0].get_data()
	var b := images[1].get_data()
	for i in a.size():
		var d := absi(a[i] - b[i])
		most = maxi(most, d)
		differ += int(d > 0)
	print("PROBE_FACES values that differ: %d of %d, by at most %d of 255" % [differ, a.size(), most])
	get_tree().quit(0 if most <= 2 else 1)
