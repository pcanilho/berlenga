extends Node3D
# What the Direct3D 12 driver must get right and no other check draws: shadow maps, kept (copied in parts) and drawn over,
# and the shading rate image. Runs on WARP, Microsoft's software device (.github/workflows/d3d12.yml), on any renderer with a
# RenderingDevice.
#
#   godot --path docs/bench/d3d12_smoke --rendering-driver d3d12 --rendering-method forward_plus|mobile -- --out=PREFIX [--expect-rates]
#
# A box that stands and a box that moves over a floor, under a sun, a spot light and an omni light in turn: the floor behind each
# box must be dark and the floor beside it lit, and dark where the moving box went and lit where it was. Then the floor shows how
# many pixels wide its fragments are, under a texture that asks for 2x2. --expect-rates: the device has shading rate images.
# Ends with "D3D12_SMOKE PASS" or FAIL and why.
const FRAMES := 12
const HEIGHT := 1.0 # of the boxes' tops

var args := {}
var camera := Camera3D.new()
var floor_mesh := MeshInstance3D.new()
var moving: MeshInstance3D
var faults: PackedStringArray = []


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		var kv := a.trim_prefix("--").split("=", true, 1)
		args[kv[0]] = kv[1] if kv.size() > 1 else "1"
	var world := WorldEnvironment.new()
	world.environment = Environment.new()
	world.environment.background_mode = Environment.BG_COLOR
	add_child(world)
	var plane := PlaneMesh.new()
	plane.size = Vector2(20, 20)
	floor_mesh.mesh = plane
	add_child(floor_mesh)
	_box(Vector3(-2, HEIGHT / 2, 0))
	moving = _box(Vector3(2, HEIGHT / 2, -1.5))
	add_child(camera)
	camera.look_at_from_position(Vector3(0, 9, 7), Vector3.ZERO)
	if args.has("rates-case"):
		_case(args["rates-case"])
	else:
		_run()


# One scene under a rate texture, to narrow a crash down: one kind of draw each, in a process of its own.
func _case(what: String) -> void:
	var boxes := get_children().filter(func(n: Node) -> bool: return n is MeshInstance3D and n != floor_mesh)
	for box: Node3D in boxes:
		box.visible = what == "boxes" or what == "lit"
	floor_mesh.visible = what != "empty"
	if what == "lit":
		var sun := DirectionalLight3D.new()
		sun.rotation = Vector3(-PI / 4, -PI / 2, 0)
		add_child(sun)
	var mode := "unshaded"
	match what:
		"no_depth_test": mode += ", depth_test_disabled, depth_draw_never"
		"no_depth_write": mode += ", depth_draw_never"
		"transparent": mode += ", blend_add"
	await _rates(mode, what == "plain" or what == "lit")
	for fault in faults:
		print("D3D12_SMOKE fault: ", fault)
	print("D3D12_SMOKE case ", what, " drawn, ", "PASS" if faults.is_empty() else "FAIL")
	get_tree().quit(0 if faults.is_empty() else 1)


func _box(at: Vector3) -> MeshInstance3D:
	var box := MeshInstance3D.new()
	box.mesh = BoxMesh.new()
	box.position = at
	add_child(box)
	return box


func _run() -> void:
	var sun := DirectionalLight3D.new()
	sun.directional_shadow_max_distance = 30.0
	sun.rotation = Vector3(-PI / 4, -PI / 2, 0) # to +x, 45 degrees down
	var spot := SpotLight3D.new()
	spot.position = Vector3(-6, 5, 0)
	spot.rotation = Vector3(-PI / 4, -PI / 2, 0)
	spot.spot_range = 20.0
	spot.spot_angle = 60.0
	spot.light_energy = 20.0
	var omni := OmniLight3D.new()
	omni.position = Vector3(-6, 5, 0)
	omni.omni_range = 20.0
	omni.light_energy = 20.0
	for light: Light3D in [sun, spot, omni]:
		light.shadow_enabled = true
		add_child(light)
		moving.position.z = -1.5
		var image := await _picture(light.get_class())
		_shadow(image, light, Vector3(-2, HEIGHT / 2, 0), true, "the standing box's shadow")
		_shadow(image, light, moving.position, true, "the moving box's shadow")
		_shadow(image, light, Vector3(2, HEIGHT / 2, 1.5), false, "the floor the moving box has not reached")
		for i in 6:
			moving.position.z += 0.5
			await get_tree().process_frame
		image = await _picture(light.get_class() + "_moved")
		_shadow(image, light, Vector3(-2, HEIGHT / 2, 0), true, "the standing box's kept shadow")
		_shadow(image, light, moving.position, true, "the moved box's shadow")
		_shadow(image, light, Vector3(2, HEIGHT / 2, -1.5), false, "the floor the moved box left")
		light.queue_free()
	await _rates()
	for fault in faults:
		print("D3D12_SMOKE fault: ", fault)
	print("D3D12_SMOKE ", "PASS" if faults.is_empty() else "FAIL")
	get_tree().quit(0 if faults.is_empty() else 1)


# The floor where the ray from the light through the middle of a box's far top edge lands, a little short of it.
func _shadow(image: Image, light: Light3D, box: Vector3, dark: bool, what: String) -> void:
	var edge := box + Vector3(0.3, HEIGHT / 2 - 0.1, 0)
	var ray := -light.global_basis.z if light is DirectionalLight3D else edge - light.position
	var lands := edge - ray * (edge.y / ray.y)
	lands.x = maxf(lands.x, box.x + 0.65) # clear of the box itself
	var got := image.get_pixelv(Vector2i(camera.unproject_position(lands))).get_luminance()
	print("D3D12_SMOKE %s, %s: %.3f" % [light.get_class(), what, got])
	if (got > 0.05) if dark else (got < 0.2):
		faults.append("%s: %s is %.3f" % [light.get_class(), what, got])


func _rates(render_mode := "unshaded", standard := false) -> void:
	var shader := Shader.new()
	shader.code = "shader_type spatial; render_mode %s; void fragment() { ALBEDO = vec3(abs(dFdx(FRAGCOORD.x)) > 1.5 && abs(dFdy(FRAGCOORD.y)) > 1.5 ? 1.0 : 0.0, 1.0, 0.0); }" % render_mode
	var material := ShaderMaterial.new()
	material.shader = shader
	if not standard:
		floor_mesh.material_override = material
	var rates := Image.create_empty(8, 8, false, Image.FORMAT_RGBA8)
	rates.fill(Color8(85, 85, 0)) # 2x2
	rates.fill_rect(Rect2i(0, 0, 4, 8), Color8(0, 0, 0)) # 1x1 on the left
	get_viewport().vrs_texture = ImageTexture.create_from_image(rates)
	get_viewport().vrs_mode = Viewport.VRS_TEXTURE
	var image := await _picture("rates")
	if standard or not floor_mesh.visible:
		return
	var size := image.get_size()
	# The floor in front of the boxes, in both halves.
	var fine := image.get_pixel(size.x / 4, size.y * 7 / 8).r
	var coarse := image.get_pixel(size.x * 3 / 4, size.y * 7 / 8).r
	print("D3D12_SMOKE coarse fragments: left %.0f, right %.0f" % [fine, coarse])
	if fine > 0.5:
		faults.append("fragments are coarse where the rate texture asks for full rate")
	if args.has("expect-rates") and coarse < 0.5:
		faults.append("the rate texture asks for 2x2 fragments and gets 1x1")


func _picture(name: String) -> Image:
	for i in FRAMES:
		await get_tree().process_frame
	await RenderingServer.frame_post_draw
	var image := get_viewport().get_texture().get_image()
	if args.has("out"):
		image.save_png("%s_%s.png" % [args["out"], name])
	return image
