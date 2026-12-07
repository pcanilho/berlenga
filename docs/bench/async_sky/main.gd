extends Node3D
# Async sky bench (docs/ideas/async-sky.md): a test sky with quarter and half resolution passes, reprojection,
# implicit-LOD texture reads and derivatives, a turning camera and a few boxes, at a fixed frame rate.
#   --frames=N      frames before the still (default 48); run with --fixed-fps 30
#   --out=path.png  the last frame
#   --res=WxH       window size (default 960x540)
# Compare RD_SKY_ASYNC=0 (raster), RD_SKY_ASYNC=compute (compute on the main queue) and RD_SKY_ASYNC=1 with
# RD_ASYNC_COMPUTE=force (async queue; on one-queue devices the split submissions run without overlap).
# --segments: the cloud slab sky (sky_segments.gdshader), which marches by REPROJECTION_SEGMENT; compare
# RD_SKY_SEGMENTS=4 against 1 and against RD_SKY_ASYNC=0; RD_SKY_SEGMENT_SHARE=0 turns early termination across
# segments off. --density=D thickens the slab (default 0.004).
# --time-frames=N: also print the mean frame time of N frames (GPU time from the viewport, profiling off).

var kv := {}
var cam: Camera3D


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		var p: PackedStringArray = a.trim_prefix("--").split("=", true, 1)
		kv[p[0]] = p[1] if p.size() > 1 else "1"
	var res: PackedStringArray = String(kv.get("res", "960x540")).split("x")
	get_window().size = Vector2i(int(res[0]), int(res[1]))

	var noise := NoiseTexture2D.new()
	noise.width = 256
	noise.height = 256
	noise.seamless = true
	noise.generate_mipmaps = true
	var fnl := FastNoiseLite.new()
	fnl.seed = 7
	fnl.frequency = 0.02
	noise.noise = fnl
	await noise.changed

	var mat := ShaderMaterial.new()
	mat.shader = load("res://sky_segments.gdshader" if kv.has("segments") else "res://sky_test.gdshader")
	mat.set_shader_parameter("noise_tex", noise)
	if kv.has("cost"):
		mat.set_shader_parameter("show_cost", true)
	if kv.has("density"):
		mat.set_shader_parameter("density", float(kv["density"]))
	var sky := Sky.new()
	sky.sky_material = mat
	sky.process_mode = Sky.PROCESS_MODE_REALTIME
	sky.radiance_size = Sky.RADIANCE_SIZE_64
	var env := Environment.new()
	env.background_mode = Environment.BG_SKY
	env.sky = sky
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)

	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-40, 30, 0)
	add_child(sun)
	for i in 5:
		var box := MeshInstance3D.new()
		box.mesh = BoxMesh.new()
		box.position = Vector3(-4 + i * 2, -1.5 + i * 0.4, -8)
		add_child(box)

	cam = Camera3D.new()
	cam.fov = 70
	add_child(cam)
	cam.make_current()

	var frames := int(kv.get("frames", "48"))
	for f in frames:
		_pose(f)
		await RenderingServer.frame_post_draw
	if kv.has("time-frames"):
		var vp := get_viewport().get_viewport_rid()
		RenderingServer.viewport_set_measure_render_time(vp, true)
		var n := int(kv["time-frames"])
		var gpu := 0.0
		for f in n:
			_pose(frames + f)
			await RenderingServer.frame_post_draw
			gpu += RenderingServer.viewport_get_measured_render_time_gpu(vp)
		print("ASYNC_SKY_TIME gpu_ms=%.3f frames=%d" % [gpu / n, n])
	if kv.has("out"):
		get_viewport().get_texture().get_image().save_png(kv["out"])
		print("ASYNC_SKY_OUT ", kv["out"])
	get_tree().quit()


func _pose(f: int) -> void:
	# A slow turn and a tilt: the reprojection's history moves, and the horizon (grazing rays) stays in frame.
	cam.rotation_degrees = Vector3(12.0 + 4.0 * sin(f * 0.05), -f * 0.4, 0.0)
