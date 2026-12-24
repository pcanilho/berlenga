extends SceneTree
# Where the splashes of RainFall3D are and how large their rectangles are: each is painted red over the whole of it.
#   berlenga --path docs/bench/rain --script splash_test.gd --fixed-fps 60 [-- --still=FILE.png]
# Rain on an open floor, seen from eye height. A splash stands on the ground, so nothing red may show over the horizon,
# and it is no larger than what it has in the air: over the full reach of every splash the floor would be red all over.

const SIZE := Vector2i(960, 540)
const MOST := 0.6 # of the lower half; 0.98 with rectangles over the full reach
const LEAST := 0.05

func _initialize() -> void:
	root.size = SIZE
	var world := Node3D.new()
	root.add_child(world)
	var environment := Environment.new()
	environment.background_mode = Environment.BG_COLOR
	environment.background_color = Color(0.0, 0.0, 0.3)
	var holder := WorldEnvironment.new()
	holder.environment = environment
	world.add_child(holder)
	var floor_mesh := BoxMesh.new()
	floor_mesh.size = Vector3(200.0, 0.2, 200.0)
	var ground := MeshInstance3D.new()
	ground.mesh = floor_mesh
	ground.position.y = -0.1
	world.add_child(ground)
	var camera := Camera3D.new()
	world.add_child(camera)
	camera.position = Vector3(0.0, 1.7, 0.0)
	camera.fov = 60.0
	camera.make_current()
	var rain := RainFall3D.new()
	rain.rainfall_rate_override = 8.0
	rain.haze_enabled = false
	rain.drips_enabled = false
	world.add_child(rain)
	run(rain)

func run(rain: RainFall3D) -> void:
	await process_frame # Its particles are made in the tree.
	for child in rain.get_children(true):
		if child is GPUParticles3D:
			var shader: Shader = child.draw_pass_1.surface_get_material(0).shader
			var end := shader.code.rfind("}")
			shader.code = shader.code.substr(0, end) + "\tif (v_state.y < 0.0) {\n\t\tdiscard;\n\t}\n\tALBEDO = vec3(0.0);\n\tEMISSION = vec3(4.0, 0.0, 0.0);\n\tALPHA = 1.0;\n}\n"
			# What the material drops as empty has to show too.
			shader.code = shader.code.replace("if (ALPHA < 0.002) {", "if (false) {")
			break
	for i in 180:
		await process_frame
	await RenderingServer.frame_post_draw
	var image := root.get_texture().get_image()
	var above := 0
	var below := 0
	for y in image.get_height():
		for x in image.get_width():
			var c := image.get_pixel(x, y)
			if c.r > 0.5 and c.g < 0.6 * c.r + 0.3 and c.b < 0.5 * c.r + 0.3:
				if y < image.get_height() / 2:
					above += 1
				else:
					below += 1
	var share := below / (0.5 * image.get_width() * image.get_height())
	for arg in OS.get_cmdline_user_args():
		if arg.begins_with("--still="):
			image.save_png(arg.trim_prefix("--still="))
	var ok := above == 0 and share > LEAST and share < MOST
	print("RAIN_SPLASH over the horizon %d px, %.3f of the floor under a splash's rectangle: %s" % [above, share, "ok" if ok else "FAILED"])
	quit(0 if ok else 1)
