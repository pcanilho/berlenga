extends Node3D
# The maps of the light that gas blocks (docs/ideas/physx-mobile.md, "Fewer map columns") and the shadow of a fire's
# light: a fire and its smoke in the sun, frozen, drawn with each setting.
#   --out=PATH   saves PATH_<shot>.png
# Prints the pictures' distances (levels) and PASS or FAIL: coarser maps must change the picture, but hardly, and the
# ground behind a box must be as dark under a dual paraboloid shadow as under a cube.
#   BERLENGA_LAVAPIPE_FP16=1 VK_ICD_FILENAMES=.../lvp_icd.json xvfb-run -a godot --path . --rendering-method mobile \
#     --resolution 640x360 --fixed-fps 30

const CELLS := "physics/physx_3d/flow/light_map_cells"
const SHADOWS := "physics/physx_3d/flow/fire_light_shadows"

var flow: PhysXFlow3D
var sun: DirectionalLight3D


func _box(size: Vector3, at: Vector3) -> void:
	var box := MeshInstance3D.new()
	box.mesh = BoxMesh.new()
	(box.mesh as BoxMesh).size = size
	box.position = at
	add_child(box)


func _shot(shot: String, out: String, images: Dictionary) -> void:
	# The light of the last frames is blended into the gas: long enough for all of it to be this setting's.
	for i in 40:
		await RenderingServer.frame_post_draw
	images[shot] = get_viewport().get_texture().get_image()
	if out != "":
		images[shot].save_png("%s_%s.png" % [out, shot])


# The red of the ground just behind the near box on the left, seen from the fire.
func _behind_box(image: Image) -> float:
	var at := Vector2i(get_viewport().get_camera_3d().unproject_position(Vector3(-2.2, 0, 2.3)))
	var red := 0.0
	for y in 5:
		for x in 5:
			red += image.get_pixel(at.x + x - 2, at.y + y - 2).r / 25.0
	return red


func _distance(a: Image, b: Image) -> float:
	return a.compute_image_metrics(b, false)["mean"]


func _ready() -> void:
	var out := ""
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--out="):
			out = a.trim_prefix("--out=")
	var cam := Camera3D.new()
	add_child(cam)
	cam.look_at_from_position(Vector3(0, 2.6, 5.5), Vector3(0, 1.3, 0))
	sun = DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-45, -60, 0)
	sun.shadow_enabled = true
	add_child(sun)
	var env := Environment.new()
	env.background_mode = Environment.BG_SKY
	env.sky = Sky.new()
	env.sky.sky_material = ProceduralSkyMaterial.new()
	env.tonemap_mode = Environment.TONE_MAPPER_AGX
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)
	_box(Vector3(30, 1, 30), Vector3(0, -0.5, 0))
	for i in 5:
		_box(Vector3(0.4, 0.6 + 0.3 * i, 0.4), Vector3(-3.0 + 1.5 * i, 0.3, 1.6 if i % 2 else -1.4))

	flow = PhysXFlow3D.new()
	flow.cell_size = 0.08
	flow.smoke_density = 3.0
	add_child(flow)
	var e := PhysXFlowEmitter3D.new()
	flow.add_child(e)
	e.flow = e.get_path_to(flow)
	e.radius = 0.5
	e.smoke = 3.0
	e.position = Vector3(0, 0.5, 0)

	for i in 120:
		await get_tree().process_frame
	flow.process_mode = Node.PROCESS_MODE_DISABLED

	var images := {}
	ProjectSettings.set_setting(SHADOWS, 2)
	for cells in [2, 4]:
		ProjectSettings.set_setting(CELLS, cells)
		await _shot("cells%d" % cells, out, images)
	ProjectSettings.set_setting(CELLS, 2)
	await _shot("again", out, images)
	# Set on the light: the node that would read the setting stands still.
	var fire: OmniLight3D
	for n in flow.get_children(true):
		if n is OmniLight3D:
			fire = n
	var ok: bool = fire != null and int(flow.get_stats().get("active_blocks", 1)) > 0
	if fire != null:
		fire.omni_shadow_mode = OmniLight3D.SHADOW_DUAL_PARABOLOID
		await _shot("dual", out, images)
		fire.shadow_enabled = false
		await _shot("unshadowed", out, images)
		fire.shadow_enabled = true
		fire.omni_shadow_mode = OmniLight3D.SHADOW_CUBE
		# The setting reaches the light.
		for mode in 3:
			ProjectSettings.set_setting(SHADOWS, mode)
			flow.process_mode = Node.PROCESS_MODE_INHERIT
			for i in 3:
				await get_tree().process_frame
			ok = ok and fire.shadow_enabled == (mode > 0) and (fire.omni_shadow_mode == OmniLight3D.SHADOW_DUAL_PARABOLOID) == (mode == 1)
		if not ok:
			print("GAS_MAPS the fire's light doesn't follow the setting")
		var same := _distance(images.cells2, images.again)
		var coarse := _distance(images.cells2, images.cells4)
		var dual := _distance(images.again, images.dual)
		var none := _distance(images.again, images.unshadowed)
		var spot := _behind_box(images.unshadowed)
		var shade := (spot - _behind_box(images.dual)) / maxf(spot - _behind_box(images.again), 0.001)
		print("GAS_MAPS distance: again %.3f, 4 cells %.3f, dual paraboloid %.3f, no shadow %.3f; shade behind a box %.2f of the cube's" % [same, coarse, dual, none, shade])
		ok = ok and same < 0.01 and coarse > same and coarse < 0.1 and dual < 0.7 * none and shade > 0.7 and shade < 1.3
	print("GASMAPS_RESULT ", "PASS" if ok else "FAIL")
	get_tree().quit(0 if ok else 1)
