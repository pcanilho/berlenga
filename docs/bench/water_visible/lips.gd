extends SceneTree
# Breaking waves and a sea at rest (physics/physx_3d/water/rest_when_unseen): the lips stand on heights read back, so
# they keep an unseen sea awake while they are near the camera, and only then. The camera looks up at the sky, away
# from the surf, and then turns to it within one frame.
#
#   godot --path docs/bench/water_visible --fixed-fps 60 --script lips.gd -- [options]
#     --at=M       metres from the surf (900)
#     --near       the lips are expected to be in reach (it grows with the window's height: 32 m at 270 lines, 65 m at 540)
#     --awake      rest_when_unseen off, for a still to compare with
#     --glance     a GroundSurface3D under the camera, which reads the water for its wet ground: a glance, so with
#                  --at=150 the sea must still rest
#     --read       the water's height is read in every frame, as a floating body does: the sea must stay awake
#     --hidden=N   frames looking away (400)
#     --shown=N    frames looking at the surf before the still (1)
#     --out=FILE   still (lips.png)
# Prints LIPS_RESULT: PASS or FAIL.

var args := {}


func _initialize() -> void:
	for a in OS.get_cmdline_user_args():
		var kv: PackedStringArray = a.trim_prefix("--").split("=", true, 1)
		args[kv[0]] = kv[1] if kv.size() > 1 else ""
	create_timer(240.0, true, false, true).timeout.connect(func(): print("LIPS_RESULT: FAIL (did not finish)"); quit(1)) # a script error stops _run()
	_run.call_deferred()


func _run() -> void:
	ProjectSettings.set_setting("physics/physx_3d/water/rest_when_unseen", not args.has("awake"))
	var at := float(args.get("at", "900"))
	var size := Vector3(300, 2, 400)
	var beach := StaticBody3D.new()
	var shape := CollisionShape3D.new()
	shape.shape = BoxShape3D.new()
	shape.shape.size = size
	beach.add_child(shape)
	var sand := MeshInstance3D.new()
	sand.mesh = BoxMesh.new()
	sand.mesh.size = size
	var mat := StandardMaterial3D.new()
	mat.albedo_color = Color(0.7, 0.6, 0.45)
	sand.material_override = mat
	beach.add_child(sand)
	beach.rotation.z = atan(1.0 / 12.0) # The sand rises toward +x: waves of 1.5 m plunge on it.
	beach.position.y = -1.0
	root.add_child(beach)
	var water := PhysXWaterSurface3D.new()
	water.domain_size = Vector2(256, 256)
	water.grid_resolution = 256
	water.seabed_from_floor = true
	water.render_extent = 256.0
	water.wind_speed = 8.0
	water.shore_waves = true
	water.shore_wave_height = 1.5
	water.shore_wave_direction = Vector2(1, 0)
	if args.has("no-foam"):
		water.foam_enabled = false
		water.shore_foam_band = 0.0
	root.add_child(water)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-40, 60, 0)
	root.add_child(sun)
	var we := WorldEnvironment.new()
	we.environment = Environment.new()
	we.environment.background_mode = Environment.BG_COLOR
	we.environment.background_color = Color(0.5, 0.65, 0.8)
	we.environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	we.environment.ambient_light_color = Color(0.5, 0.55, 0.6)
	root.add_child(we)
	var surf := Vector3(-25, 0, 0)
	var cam := Camera3D.new()
	cam.far = 4000.0
	root.add_child(cam)
	var eye := surf + Vector3(0.1, 0.8, 0.6).normalized() * at # above the water's box, so that the sky's view misses it
	cam.look_at_from_position(eye, eye + Vector3(1, 8, 0))
	cam.make_current()
	if args.has("glance"):
		var ground := GroundSurface3D.new()
		ground.water_coupling = true
		ground.position = surf
		root.add_child(ground)
	var awake := {}
	var with_lips := 0
	var wrong := 0
	var nearest := INF
	var last_lips := -100
	var reach := 11.0 / 60.0 * root.get_visible_rect().size.y / (2.0 * tan(deg_to_rad(cam.fov) * 0.5))
	for i in int(args.get("hidden", "400")):
		await process_frame
		if args.has("read"):
			water.sample_height(surf)
		if i < 150:
			continue
		var s: Dictionary = water.get_breaker_stats()
		var why := "resting" if water.is_resting() else water.get_awake_reason()
		awake[why] = awake.get(why, 0) + 1
		if s["crest_points"] > 0:
			with_lips += 1
			nearest = minf(nearest, s["nearest"])
			last_lips = i
		var near: bool = s["crest_points"] > 0 and s["nearest"] < reach * 0.95
		var far: bool = s["crest_points"] == 0 or s["nearest"] > reach * 1.05
		if (near and why == "resting") or (far and why == "breaking" and i - last_lips > 8):
			wrong += 1
	print("[lips] frames by state: %s, with lips %d, nearest %.1f m, reach %.1f m, wrong %d" % [awake, with_lips, nearest, reach, wrong])
	cam.look_at_from_position(eye, surf)
	for i in int(args.get("shown", "1")) - 1:
		await process_frame
	await RenderingServer.frame_post_draw
	root.get_texture().get_image().save_png(args.get("out", "lips.png"))
	print("[lips] lips in the still: %d" % water.get_breaker_stats()["crest_points"])
	var ok := with_lips > 50 and wrong == 0
	if args.has("read"):
		ok = ok and awake.get("resting", 0) == 0 and awake.get("read", 0) > 200
	elif not args.has("awake"):
		ok = ok and (awake.get("breaking", 0) > 50 if args.has("near") else awake.get("resting", 0) > 200)
	print("LIPS_RESULT: ", "PASS" if ok else "FAIL")
	quit(0 if ok else 1)
