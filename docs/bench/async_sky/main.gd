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
# --pt: path traced, the screen sky behind the boxes and through a half see-through pane (pt-sky-after-trace.md);
# --ab: in one launch (still sky), shots off/on/off of rendering/pathtracing/sky_after_trace to --out with _off, _on,
# _off2 before .png; off vs off2 is the noise floor. --ab-setting=PATH switches another bool setting instead
# (rendering/pathtracing/sky_after_trace_mask: the after-trace sky's depth mask).
# --taa: TAA on (a frame tail for async_compute_frame_overlap).
# --weather-sky: the engine's WeatherSkyMaterial (cover 0.6) on a default Sky instead of the test shader;
# --sky-dirty moves its cover a little every frame so the radiance map updates every frame, as in play.
# --wall: a ridge all round hides the sky below its uneven top, up to 25 degrees (rendering/environment/sky/skip_hidden:
# the hidden sky is drawn rarely); --wall=H: up to H degrees. --reveal=F: the ridge goes at frame F.
# --jump=F: at frame F the camera is --jump-by=M metres to the side (default 600), out of the ridge (--wall), as a cut or a
# respawn puts it; --jump-turn=D: and turned by D degrees. The clouds' layer is 1500 m up (the --segments sky).
# --whip=F: from frame F the camera turns by --whip-turn=D degrees (default 9) a frame for 10 frames, past the ridge.
# --form=F: a clear sky until frame F, then the clouds are there (--segments), as when the weather's clock runs fast.
# --drift=M: the wind carries the clouds (--segments) by M metres a frame, as under a fast weather clock; --drift-at=F: they
# stand where they are at frame F, so the settled sky to compare with.
# --time-scale=S: how fast the test sky moves (default 1; far faster than clouds do).
# --shots=A,B,..: frames saved to --out with _A, _B.. before .png. --still: the camera does not turn. --move=M: it moves M
# metres a frame. Compare with RD_SKY_SKIP_HIDDEN=0; RD_PIPELINE_STATS=1 --gpu-profile counts the passes' work.

var kv := {}
var _wall: Node3D # --wall
var cam: Camera3D
var _weather_sky: Material # --weather-sky
var _form_sky: ShaderMaterial # --form
var _drift_sky: Sky # --drift


func _ready() -> void:
	_bench_time(0.0) # TIME starts with the bench, not with the engine's boot frames.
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
	if kv.has("pt") or kv.has("ab"):
		mat.set_shader_parameter("time_scale", 0.0) # a still sky: A/B shots compare
	if kv.has("time-scale"):
		mat.set_shader_parameter("time_scale", float(kv["time-scale"]))
	if kv.has("density"):
		mat.set_shader_parameter("density", float(kv["density"]))
	if kv.has("form"):
		_form_sky = mat
	var sky := Sky.new()
	sky.sky_material = mat
	sky.process_mode = Sky.PROCESS_MODE_REALTIME
	sky.radiance_size = Sky.RADIANCE_SIZE_64
	if kv.has("taa"):
		# --taa: TAA on, so the frame has a tail (upscale/TAA and post) for the next frame's async sky to overlap
		# (async-frame-overlap.md, rendering/rendering_device/async_compute_frame_overlap).
		get_viewport().use_taa = true
	if kv.has("weather-sky"):
		# The engine's weather sky as the grass bench's meadow shot sets it (cover 0.6, the Sky's own defaults), to
		# see which of its passes go async (RD_GRAPH_STATS=2/3).
		var ws = ClassDB.instantiate("WeatherSkyMaterial")
		ws.set_shader_parameter("cloud_cover", 0.6)
		sky = Sky.new()
		sky.sky_material = ws
		_weather_sky = ws
	var env := Environment.new()
	env.background_mode = Environment.BG_SKY
	env.sky = sky
	if kv.has("pt"):
		env.pathtracing_enabled = true
		env.pathtracing_sky_shader_enabled = true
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

	if kv.has("wall"):
		_wall = Node3D.new()
		add_child(_wall)
		var top := 25.0 if kv["wall"] == "1" else float(kv["wall"])
		for i in 72:
			var peak := MeshInstance3D.new()
			peak.mesh = BoxMesh.new()
			var h := 40.0 * tan(deg_to_rad(top * (0.75 + 0.25 * sin(i * 1.7))))
			peak.mesh.size = Vector3(4.0, 40.0 + h, 1.0)
			var a := TAU * i / 72.0
			peak.position = Vector3(sin(a) * 40.0, (h - 40.0) * 0.5, -cos(a) * 40.0)
			peak.rotation.y = -a
			_wall.add_child(peak)

	if kv.has("pt"):
		# Sky seen through a blended layer: the sky weight goes through the transparency peel.
		var pane := MeshInstance3D.new()
		pane.mesh = QuadMesh.new()
		pane.mesh.size = Vector2(6, 3)
		pane.position = Vector3(2, 1.5, -6)
		var glass := StandardMaterial3D.new()
		glass.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
		glass.albedo_color = Color(0.3, 0.6, 1.0, 0.5)
		glass.cull_mode = BaseMaterial3D.CULL_DISABLED
		pane.material_override = glass
		add_child(pane)

	if kv.has("jump") or kv.has("whip"):
		RenderingServer.sky_set_reprojection_layer(sky.get_rid(), Vector3(), 1500.0)
	if kv.has("drift"):
		_drift_sky = sky
	cam = Camera3D.new()
	cam.fov = 70
	add_child(cam)
	cam.make_current()

	if kv.has("pt"):
		# Two traced frames, then until no pipeline or ray tracing shader compiles and no surface is pending.
		var mask := RenderingServer.RENDERING_NOT_READY_PIPELINE_COMPILATION | RenderingServer.RENDERING_NOT_READY_RT_SHADER_COMPILATION | RenderingServer.RENDERING_NOT_READY_RT_PENDING_SURFACES
		var waited := 0
		var start := Time.get_ticks_msec()
		while waited < 2 or ((int(RenderingServer.get_rendering_not_ready_reasons()) & mask) != 0 and Time.get_ticks_msec() - start < 900000):
			_pose(0)
			await RenderingServer.frame_post_draw
			waited += 1
		print("ASYNC_SKY_PT_READY frames=%d" % waited)
	var frames := int(kv.get("frames", "48"))
	var shots := Array(String(kv.get("shots", "")).split(",", false)).map(func(v: String) -> int: return int(v))
	for f in frames:
		_pose(f)
		if _wall and kv.has("reveal"):
			_wall.visible = f < int(kv["reveal"])
		await RenderingServer.frame_post_draw
		if shots.has(f):
			get_viewport().get_texture().get_image().save_png(String(kv["out"]).trim_suffix(".png") + "_%d.png" % f)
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
	if kv.has("ab"):
		var base := String(kv.get("out", "/tmp/ab.png")).trim_suffix(".png")
		for shot in [["off", false], ["on", true], ["off2", false]]:
			ProjectSettings.set_setting(String(kv.get("ab-setting", "rendering/pathtracing/sky_after_trace")), shot[1])
			for f in frames:
				_pose(frames - 1)
				await RenderingServer.frame_post_draw
			get_viewport().get_texture().get_image().save_png(base + "_" + shot[0] + ".png")
			print("ASYNC_SKY_AB ", shot[0])
		get_tree().quit()
		return
	if kv.has("out"):
		get_viewport().get_texture().get_image().save_png(kv["out"])
		print("ASYNC_SKY_OUT ", kv["out"])
	get_tree().quit()


func _pose(f: int) -> void:
	if _weather_sky and kv.has("sky-dirty"):
		# --sky-dirty: a sky parameter moves every frame, as the weather's do in play, so the radiance map updates
		# (time-sliced) every frame.
		_weather_sky.set_shader_parameter("cloud_cover", 0.6 + 0.0001 * sin(f * 0.1))
	cam.position.x = f * float(kv.get("move", "0"))
	# A slow turn and a tilt: the reprojection's history moves, and the horizon (grazing rays) stays in frame.
	cam.rotation_degrees = Vector3(12.0, 0.0, 0.0) if kv.has("still") else Vector3(12.0 + 4.0 * sin(f * 0.05), -f * 0.4, 0.0)
	if kv.has("jump") and f >= int(kv["jump"]):
		cam.position.x += float(kv.get("jump-by", "600"))
		cam.rotation_degrees.y += float(kv.get("jump-turn", "0"))
	if kv.has("whip"):
		cam.rotation_degrees.y += float(kv.get("whip-turn", "9")) * clampi(f - int(kv["whip"]) + 1, 0, 10)
	if _form_sky:
		_form_sky.set_shader_parameter("cover", 1.0 if f >= int(kv["form"]) else 0.0)
	if _drift_sky:
		var drift := float(kv["drift"]) * int(kv.get("drift-at", str(f)))
		_drift_sky.sky_material.set_shader_parameter("drift", drift)
		RenderingServer.sky_set_reprojection_layer(_drift_sky.get_rid(), Vector3(drift, 0.0, 0.0), 1500.0)


# Shader TIME from the bench's own clock (RenderingServer.set_shader_time(), fork): TIME-driven animation (wind, water,
# sky) then matches from launch to launch however many frames loading took. Older engines without it keep engine time.
static func _bench_time(p_seconds: float) -> void:
	if RenderingServer.has_method(&"set_shader_time"):
		RenderingServer.call(&"set_shader_time", p_seconds)
