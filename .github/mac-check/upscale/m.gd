extends Node3D
# A still view of thin tilted bars at 60%, by each upscaler: how far it is from the same view at full size with 4x4 samples, over
# the first frames. A temporal upscaler that knows its jitter gets closer as frames gather; one that doesn't stays where it began.

const SIZE := Vector2i(640, 360)
const FRAMES: Array[int] = [2, 8, 32, 64]
const MODES := {"bilinear": Viewport.SCALING_3D_MODE_BILINEAR, "fsr2": Viewport.SCALING_3D_MODE_FSR2, "metalfx_temporal": Viewport.SCALING_3D_MODE_METALFX_TEMPORAL}

var world: Node3D


func _ready() -> void:
	RenderingServer.set_default_clear_color(Color.BLACK)
	world = Node3D.new()
	var mat := StandardMaterial3D.new()
	mat.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	var bar := BoxMesh.new()
	bar.size = Vector3(0.012, 3.0, 0.012)
	bar.material = mat
	for i in 40:
		var m := MeshInstance3D.new()
		m.mesh = bar
		m.position = Vector3(-2.0 + i * 0.1, 0.0, -2.5)
		m.rotation.z = 0.05 + i * 0.03
		world.add_child(m)
	var cam := Camera3D.new()
	world.add_child(cam)
	add_child(world)

	var out := OS.get_environment("SSAO_OUT")
	var full := await _shots(SIZE * 4, Viewport.SCALING_3D_MODE_BILINEAR, 1.0, [4] as Array[int])
	var ref: Image = full[0]
	ref.convert(Image.FORMAT_RGBF)
	ref.shrink_x2()
	ref.shrink_x2()
	print("GRAPHICS ", RenderingServer.get_current_rendering_method(), " ", RenderingServer.get_current_rendering_driver_name(), " ", RenderingServer.get_video_adapter_name())
	for key: String in MODES:
		var imgs := await _shots(SIZE, MODES[key], 0.6, FRAMES)
		var line := "UPSCALE %s rms from full size:" % key
		for i in imgs.size():
			line += " frame %d %.4f" % [FRAMES[i], _rms(imgs[i], ref)]
		print(line)
		if not out.is_empty():
			imgs[-1].save_png(out.path_join(key + ".png"))
	if not out.is_empty():
		ref.convert(Image.FORMAT_RGB8)
		ref.save_png(out.path_join("reference.png"))
	get_tree().quit()


func _shots(p_size: Vector2i, p_mode: int, p_scale: float, p_frames: Array[int]) -> Array[Image]:
	var vp := SubViewport.new()
	vp.size = p_size
	vp.scaling_3d_mode = p_mode as Viewport.Scaling3DMode
	vp.scaling_3d_scale = p_scale
	vp.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	vp.world_3d = get_world_3d()
	var cam := Camera3D.new()
	vp.add_child(cam)
	add_child(vp)
	var imgs: Array[Image] = []
	for i in range(1, p_frames[-1] + 1):
		await RenderingServer.frame_post_draw
		if i in p_frames:
			imgs.append(vp.get_texture().get_image())
	vp.queue_free()
	return imgs


func _rms(a: Image, b: Image) -> float:
	var sum := 0.0
	for y in SIZE.y:
		for x in SIZE.x:
			var d := a.get_pixel(x, y).g - b.get_pixel(x, y).g
			sum += d * d
	return sqrt(sum / (SIZE.x * SIZE.y))
