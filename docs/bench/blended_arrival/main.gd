extends Node3D
# rendering/pathtracing/blended_layer_elision: a scene without blended surfaces leaves their code out of the path
# tracer, and a blended surface that comes in still shows, over the camera, in a mirror and in bounced light.
#
#   godot --path docs/bench/blended_arrival --rendering-driver vulkan --fixed-fps 30 --resolution 160x90 -- [options]
#   --elide=on|off   the setting (on)
#   --probe=on|off   rendering/pathtracing/blended_layer_probe (on): the stills must match at every frame
#   --stays          the panes are there from the start and never leave
#   --out=PREFIX     stills: PREFIX_<frame>.png
# Prints rt_blended_instances and rt_features_left_out at each still. Stills with the setting on and off must match but
# for the first frame of an arrival, which is drawn without the panes.

const ARRIVES := 24
const LEAVES := 40
const RETURNS := 50
const SHOTS := [20, 24, 25, 26, 30, 38, 41, 46, 50, 51, 56]

var out := "blended_arrival"
var stays := false
var panes: Array[MeshInstance3D] = []


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--out="): out = a.substr(6)
		elif a.begins_with("--elide="): ProjectSettings.set_setting("rendering/pathtracing/blended_layer_elision", a.substr(8) != "off")
		elif a.begins_with("--probe="): ProjectSettings.set_setting("rendering/pathtracing/blended_layer_probe", a.substr(8) != "off")
		elif a == "--stays": stays = true
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color(0.5, 0.6, 0.8)
	env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.pathtracing_enabled = true
	env.pathtracing_samples_per_pixel = 2
	env.pathtracing_max_bounces = 2
	env.pathtracing_denoiser = RenderingServer.PT_DENOISER_NONE
	var world := WorldEnvironment.new()
	world.environment = env
	add_child(world)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-50, 40, 0)
	sun.shadow_enabled = true
	add_child(sun)
	var camera := Camera3D.new()
	camera.position = Vector3(0, 1.6, 4.5)
	add_child(camera)
	camera.look_at(Vector3(0, 0.8, 0))
	_box(Vector3(0, -0.1, 0), Vector3(8, 0.2, 8), Color(0.6, 0.55, 0.5), 0.9, 0.0, false)
	_box(Vector3(-1.6, 1.0, -1.5), Vector3(2.4, 2.0, 0.1), Color(0.9, 0.9, 0.9), 0.02, 1.0, false) # a mirror
	_box(Vector3(0.8, 0.5, -0.6), Vector3(0.8, 1.0, 0.8), Color(0.2, 0.6, 0.3), 0.8, 0.0, false)
	panes.append(_box(Vector3(0.7, 0.8, 0.8), Vector3(1.2, 1.2, 0.05), Color(0.9, 0.3, 0.2, 0.5), 0.3, 0.0, true))
	panes.append(_box(Vector3(-0.8, 0.6, 0.4), Vector3(0.8, 0.8, 0.05), Color(0.2, 0.4, 0.9, 0.4), 0.6, 0.0, true))
	_run()


func _box(p_at: Vector3, p_size: Vector3, p_color: Color, p_roughness: float, p_metallic: float, p_blended: bool) -> MeshInstance3D:
	var material := StandardMaterial3D.new()
	material.albedo_color = p_color
	material.roughness = p_roughness
	material.metallic = p_metallic
	if p_blended:
		material.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	var mesh := BoxMesh.new()
	mesh.size = p_size
	mesh.material = material
	var instance := MeshInstance3D.new()
	instance.mesh = mesh
	instance.position = p_at
	add_child(instance)
	return instance


func _run() -> void:
	for frame in SHOTS[-1] + 1:
		var shown: bool = stays or (frame >= ARRIVES and frame < LEAVES) or frame >= RETURNS
		for pane in panes:
			pane.visible = shown
		await RenderingServer.frame_post_draw
		if frame in SHOTS:
			get_viewport().get_texture().get_image().save_png("%s_%d.png" % [out, frame])
			var counts: Dictionary = RenderingServer.get_perf_feature_counters()
			print("BLENDED_ARRIVAL frame %d panes %s blended instances %s, left out %s" % [frame, "shown" if shown else "hidden", counts.get("rt_blended_instances", "?"), counts.get("rt_features_left_out", "?")])
	get_tree().quit()
