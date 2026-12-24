# Light from the sky and from reflection probes (docs/ideas/mobile-color-format.md): the precheck draws this scene with the
# Mobile renderer and with Forward+ on lavapipe and compares the stills. Four balls, from a mirror to rough and one that is
# not metal, are lit by nothing else.
#   sun     a sky picture with a sun of 2,000 over 3 degrees, as in an HDRI: most of its light is far above 2
#   soft    a sky 4 times as bright as white, shown at a third of that
#   eye     sun, through a camera with an exposure of its own
#   coat    the same balls with clear coat, painted dark: the coat's reflection
#   fog     a far wall in depth fog that takes its color from the sky (fog_aerial_perspective)
#   gold   gold of four roughnesses under a sun and an even sky: rough metal must not lose light
#   probe   a closed white room with three lamps of 20, seen through a reflection probe that also gives the ambient light
#   layer   a sky shader whose half resolution pass writes a ramp of alpha, as clouds write their opacity
#   layer4  the same at quarter resolution
# Arguments (after --):
#   --shots=a,b,...  shots to draw (all by default)
#   --out=PREFIX     stills PREFIX_<shot>.png (default user://sky_light)
extends Node3D

const FRAMES := 24

var _args := {}
var _shots: PackedStringArray
var _shot := -1
var _frame := 0
var _env := Environment.new()
var _sky := Sky.new()
var _cam := Camera3D.new()
var _eye := CameraAttributesPractical.new()
var _room := Node3D.new()
var _sun := DirectionalLight3D.new()
var _wall := MeshInstance3D.new()
var _balls: Array[StandardMaterial3D] = []

func _arg(key: String, default_value: String) -> String:
	return _args.get(key, default_value)

func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		var parts := a.trim_prefix("--").split("=", true, 1)
		_args[parts[0]] = parts[1] if parts.size() > 1 else "1"
	_shots = _arg("shots", "sun,soft,eye,coat,fog,gold,probe,layer,layer4").split(",", false)
	_cam.position = Vector3(0, 0.6, 4.2)
	_cam.fov = 50.0
	add_child(_cam)
	_eye.exposure_multiplier = 0.4
	_env.background_mode = Environment.BG_SKY
	_env.sky = _sky
	_env.tonemap_mode = Environment.TONE_MAPPER_ACES
	_env.tonemap_white = 6.0
	_env.fog_mode = Environment.FOG_MODE_DEPTH
	_env.fog_depth_begin = 2.0
	_env.fog_depth_end = 60.0
	_env.fog_aerial_perspective = 1.0
	_env.fog_sky_affect = 0.0
	var we := WorldEnvironment.new()
	we.environment = _env
	add_child(we)
	for i in 4:
		var mat := StandardMaterial3D.new()
		mat.metallic = 0.0 if i == 3 else 1.0
		mat.roughness = [0.05, 0.25, 0.5, 0.9][i]
		_balls.append(mat)
		var ball := MeshInstance3D.new()
		ball.mesh = SphereMesh.new()
		ball.material_override = mat
		ball.position = Vector3(-1.8 + 1.2 * i, 0.5, 0)
		add_child(ball)
	_wall.mesh = BoxMesh.new()
	_wall.scale = Vector3(60, 12, 1)
	_wall.position = Vector3(0, 0, -40)
	add_child(_wall)
	_sun.rotation_degrees = Vector3(-35, -40, 0)
	add_child(_sun)
	_add_room()
	_next_shot()

func _add_room() -> void:
	add_child(_room)
	var sides := [
		[Vector3(0, -0.1, 0), Vector3(12, 0.2, 12)], [Vector3(0, 5, 0), Vector3(12, 0.2, 12)],
		[Vector3(-6, 2.5, 0), Vector3(0.2, 5, 12)], [Vector3(6, 2.5, 0), Vector3(0.2, 5, 12)],
		[Vector3(0, 2.5, -6), Vector3(12, 5, 0.2)], [Vector3(0, 2.5, 6), Vector3(12, 5, 0.2)],
	]
	for side in sides:
		_add_box(side[0], side[1], 0.0)
	for i in 3:
		_add_box(Vector3(-3 + 3 * i, 4.8, 0), Vector3(0.4, 0.1, 9), 20.0)
	var probe := ReflectionProbe.new()
	probe.size = Vector3(12, 5.2, 12)
	probe.position = Vector3(0, 2.4, 0)
	probe.interior = true
	probe.box_projection = true
	_room.add_child(probe)

func _add_box(at: Vector3, size: Vector3, energy: float) -> void:
	var mesh := BoxMesh.new()
	mesh.size = size
	var mat := StandardMaterial3D.new()
	mat.emission_enabled = true # The walls glow a little, so that the probe has them to show.
	mat.emission = Color.WHITE if energy > 0.0 else Color(0.5, 0.3, 0.2)
	mat.emission_energy_multiplier = energy if energy > 0.0 else 0.4
	var box := MeshInstance3D.new()
	box.mesh = mesh
	box.material_override = mat
	box.position = at
	_room.add_child(box)

func _picture_sky(sun: float, level: float) -> Material:
	var image := Image.create(512, 256, false, Image.FORMAT_RGBF)
	for y in 256:
		for x in 512:
			var color := (Color(0.35, 0.5, 0.9) if y < 128 else Color(0.2, 0.17, 0.14)) * level
			if Vector2(x - 330, y - 80).length() < 4.0:
				color = Color(1.0, 0.9, 0.75) * sun
			image.set_pixel(x, y, color)
	var mat := PanoramaSkyMaterial.new()
	mat.panorama = ImageTexture.create_from_image(image)
	return mat

func _layer_sky(quarter: bool) -> Material:
	var shader := Shader.new()
	shader.code = """shader_type sky;
render_mode use_PASS_res_pass;
void sky() {
	if (AT_PASS_RES_PASS) {
		COLOR = vec3(0.9);
		ALPHA = 0.5 + 0.5 * EYEDIR.x;
	} else {
		COLOR = mix(vec3(0.1, 0.2, 0.6), PASS_RES_COLOR.rgb, PASS_RES_COLOR.a);
	}
}
""".replace("use_PASS", "use_quarter" if quarter else "use_half").replace("PASS_RES", "QUARTER_RES" if quarter else "HALF_RES")
	var mat := ShaderMaterial.new()
	mat.shader = shader
	return mat

func _next_shot() -> void:
	_shot += 1
	_frame = 0
	if _shot >= _shots.size():
		print("SKY_LIGHT done %s" % RenderingServer.get_current_rendering_method())
		get_tree().quit()
		return
	var s := _shots[_shot]
	if s.begins_with("layer"):
		_sky.sky_material = _layer_sky(s == "layer4")
	elif s in ["soft", "fog", "gold"]:
		_sky.sky_material = _picture_sky(5.0, 4.0)
	else:
		_sky.sky_material = _picture_sky(2000.0, 0.6)
	_env.background_energy_multiplier = 0.35 if s in ["soft", "fog"] else 0.15 if s == "gold" else (0.25 if s == "sun" else 1.0)
	_env.fog_enabled = s == "fog"
	_cam.attributes = _eye if s == "eye" else null
	_wall.visible = s == "fog"
	_room.visible = s == "probe"
	_sun.visible = s == "gold"
	for i in 4:
		var mat := _balls[i]
		mat.clearcoat_enabled = s == "coat"
		mat.albedo_color = Color(0.02, 0.02, 0.02) if s == "coat" else (Color(1.0, 0.86, 0.57) if s == "gold" else Color.WHITE)
		mat.metallic = 1.0 if i < 3 or s == "gold" else 0.0

func _process(_delta: float) -> void:
	if _shot >= _shots.size():
		return
	_frame += 1
	if _frame < FRAMES:
		return
	var path := "%s_%s.png" % [_arg("out", "user://sky_light"), _shots[_shot]]
	get_viewport().get_texture().get_image().save_png(path)
	print("SKY_LIGHT shot %s %s" % [_shots[_shot], path])
	_next_shot()
