extends Node3D
# Async lighting bench (docs/ideas/async-lighting.md): a sun with shadows, an omni light with shadows, boxes and a
# floor, volumetric fog (with a fog volume), SSAO, SSIL and SSR, a turning camera, at a fixed frame rate.
#   --frames=N      frames before the still (default 48); run with --fixed-fps 30
#   --out=path.png  the last frame
#   --res=WxH       window size (default 960x540)
#   --no-fog / --no-ssao / --no-ssil / --no-ssr   turn one off
#   --shots=a,b,... one launch, a still per shot: each shot is NAME or NAME:setting=value;setting=value (project
#                   settings under rendering/rendering_device/, e.g. off:async_compute_lighting=false;async_compute_fill=false)
#   --time-frames=N mean frame time of N frames per shot (profiling off)
# Compare RD_LIGHTING_ASYNC=0 against RD_LIGHTING_ASYNC=1 RD_ASYNC_COMPUTE=force (one-queue devices run the split
# submissions without overlap), and RD_ASYNC_FILL=0 against 1. RD_GRAPH_STATS=2 prints each async group and the main
# queue work beside it.

var kv := {}
var cam: Camera3D
var frame := 0


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		var p: PackedStringArray = a.trim_prefix("--").split("=", true, 1)
		kv[p[0]] = p[1] if p.size() > 1 else "1"
	var res: PackedStringArray = String(kv.get("res", "960x540")).split("x")
	get_window().size = Vector2i(int(res[0]), int(res[1]))

	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color(0.35, 0.45, 0.6)
	env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.ambient_light_color = Color(0.4, 0.45, 0.5)
	env.volumetric_fog_enabled = not kv.has("no-fog")
	env.volumetric_fog_density = 0.03
	env.volumetric_fog_length = 60.0
	env.ssao_enabled = not kv.has("no-ssao")
	env.ssil_enabled = not kv.has("no-ssil")
	env.ssr_enabled = not kv.has("no-ssr")
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)

	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-40, 30, 0)
	sun.shadow_enabled = true
	add_child(sun)
	var omni := OmniLight3D.new()
	omni.position = Vector3(1, 2, -6)
	omni.light_color = Color(1.0, 0.6, 0.3)
	omni.light_energy = 4.0
	omni.omni_range = 10.0
	omni.shadow_enabled = true
	add_child(omni)

	var floor_mesh := MeshInstance3D.new()
	var plane := PlaneMesh.new()
	plane.size = Vector2(60, 60)
	floor_mesh.mesh = plane
	floor_mesh.position.y = -2.0
	var floor_mat := StandardMaterial3D.new()
	floor_mat.albedo_color = Color(0.5, 0.5, 0.45)
	floor_mat.roughness = 0.15
	floor_mesh.material_override = floor_mat
	add_child(floor_mesh)
	for i in 9:
		var box := MeshInstance3D.new()
		box.mesh = BoxMesh.new()
		box.position = Vector3(-6 + (i % 5) * 3, -1.5 + (i % 3) * 0.6, -6 - (i / 5) * 4)
		box.rotation_degrees.y = i * 23.0
		var m := StandardMaterial3D.new()
		m.albedo_color = Color.from_hsv(i / 9.0, 0.6, 0.8)
		box.material_override = m
		add_child(box)
	var fv := FogVolume.new()
	fv.size = Vector3(6, 3, 6)
	fv.position = Vector3(2, -1, -8)
	var fm := FogMaterial.new()
	fm.density = 0.4
	fm.albedo = Color(0.9, 0.8, 0.7)
	fv.material = fm
	add_child(fv)

	cam = Camera3D.new()
	cam.position = Vector3(0, 1.0, 4)
	add_child(cam)
	cam.make_current()

	var shots: PackedStringArray = String(kv.get("shots", "")).split(",", false)
	if shots.is_empty():
		shots = PackedStringArray(["frame"])
	var frames := int(kv.get("frames", "48"))
	var time_frames := int(kv.get("time-frames", "0"))
	var out := String(kv.get("out", ""))
	for shot in shots:
		var parts := shot.split(":", true, 1)
		var shot_name := parts[0]
		if parts.size() > 1:
			for kvs in parts[1].split(";", false):
				var nv := kvs.split("=")
				ProjectSettings.set_setting("rendering/rendering_device/" + nv[0], nv[1] == "true" or nv[1] == "1")
			ProjectSettings.settings_changed.emit()
		frame = 0
		for f in frames:
			await get_tree().process_frame
		if time_frames > 0:
			RenderingServer.viewport_set_measure_render_time(get_viewport().get_viewport_rid(), true)
			var t0 := Time.get_ticks_usec()
			var gpu := 0.0
			for f in time_frames:
				await get_tree().process_frame
				gpu += RenderingServer.viewport_get_measured_render_time_gpu(get_viewport().get_viewport_rid())
			print("ASYNC_LIGHTING shot %s frame %.3f ms gpu %.3f ms" % [shot_name, (Time.get_ticks_usec() - t0) / 1000.0 / time_frames, gpu / time_frames])
		if not out.is_empty():
			await RenderingServer.frame_post_draw
			var path := out if shots.size() == 1 else out.get_basename() + "_" + shot_name + ".png"
			get_viewport().get_texture().get_image().save_png(path)
			print("ASYNC_LIGHTING saved ", path)
	get_tree().quit()


func _process(_delta: float) -> void:
	frame += 1
	var a := frame * 0.02
	cam.position = Vector3(sin(a) * 4.0, 1.0, 4.0 + cos(a) * 1.0)
	cam.look_at(Vector3(0, -0.5, -8))
