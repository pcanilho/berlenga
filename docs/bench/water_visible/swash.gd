extends SceneTree
# Wet sand of a sea at rest (physics/physx_3d/water/rest_when_unseen): waves run up a beach behind the camera, and the
# film and wetness over the sand are averaged over time. At rest the swash takes one step in eight; the averages
# must stay close to those of a sea that steps every frame.
#
#   godot --path docs/bench/water_visible --fixed-fps 60 --script swash.gd -- [--awake] [--frames=N (600)]

var args := {}
var water: PhysXWaterSurface3D


func _initialize() -> void:
	for a in OS.get_cmdline_user_args():
		var kv: PackedStringArray = a.trim_prefix("--").split("=", true, 1)
		args[kv[0]] = kv[1] if kv.size() > 1 else ""
	_run.call_deferred()


func _run() -> void:
	ProjectSettings.set_setting("physics/physx_3d/water/rest_when_unseen", not args.has("awake"))
	var beach := StaticBody3D.new()
	var shape := CollisionShape3D.new()
	shape.shape = BoxShape3D.new()
	shape.shape.size = Vector3(80, 2, 80)
	beach.add_child(shape)
	beach.rotation.z = atan(0.08) # the sand rises toward +x
	beach.position.y = -1.0
	root.add_child(beach)
	water = PhysXWaterSurface3D.new()
	water.domain_size = Vector2(48, 48)
	water.grid_resolution = 128
	water.seabed_from_floor = true
	water.wind_speed = 10.0
	water.fetch = 20000.0
	root.add_child(water)
	var cam := Camera3D.new()
	root.add_child(cam)
	cam.look_at_from_position(Vector3(0, 60, 0), Vector3(0, 90, -40))
	cam.make_current()
	for i in 200:
		await process_frame
		water.sample_swash(Vector3(1, 0, 0))
	print("[swash] ", "resting" if water.is_resting() else "awake (%s)" % water.get_awake_reason())
	var film := 0.0
	var wet := 0.0
	var reach := 0.0
	var n := 0
	var frames := int(args.get("frames", "600"))
	for i in frames:
		await process_frame
		if i % 4 != 0:
			continue
		n += 1
		for z in range(-20, 21, 2):
			var top := 0.0
			for k in 40:
				var x := k * 0.2
				var s := water.sample_swash(Vector3(x, 0, z))
				film += s.x
				wet += s.y
				if s.x > 0.0:
					top = x
			reach += top
	print("[swash] film %.5f m, wetness %.4f, reach up the sand %.3f m" % [film / (n * 21 * 40), wet / (n * 21 * 40), reach / (n * 21)])
	quit()
