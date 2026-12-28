# A drawn frame's physics ticks take one GPU step of a boat's wake, and leave the same wake as a step for each tick.
# Two boats run the same turning course on calm water: one wake steps with every tick (PhysXWaterSurface3D.step_mode), the
# other once a frame. Prints how far apart they end, over the wake's own size.
# godot --path docs/bench/water_surface --script wake_steps_test.gd   (15 fps: 4 ticks a frame at 60 Hz; or --fixed-fps N)
extends SceneTree

const SPEED := 6.0
const TURN := 0.25 # rad/s
const SECONDS := 8.0
const ALLOWED := 0.1

var boats: Array[RigidBody3D] = []
var wakes: Array[PhysXWaterWake3D] = []
var ticks := 0
var judging := false


func _initialize() -> void:
	Engine.max_fps = 15
	Engine.max_physics_steps_per_frame = 4 # a machine too slow for 15 fps still draws every 4 ticks
	for mode in [PhysXWaterSurface3D.STEP_MODE_PER_TICK, PhysXWaterSurface3D.STEP_MODE_PER_FRAME]:
		var water := PhysXWaterSurface3D.new()
		water.step_mode = mode
		water.wave_amplitude = 0.0
		water.grid_resolution = 32
		root.add_child(water)
		var boat := RigidBody3D.new()
		boat.gravity_scale = 0.0
		boat.linear_damp_mode = RigidBody3D.DAMP_MODE_REPLACE
		root.add_child(boat)
		var wake := PhysXWaterWake3D.new()
		wake.hull_length = 8.0
		wake.hull_beam = 2.4
		wake.hull_profile = PackedFloat32Array([0.15, 0.6, 0.9, 1.0, 1.0, 1.0, 0.95, 0.85])
		wake.source_count = 9
		wake.reference_speed = SPEED
		wake.propeller_thrust = 1.0
		wake.propeller_position = Vector3(0.0, 0.0, -4.0)
		water.name = "Water%d" % mode
		wake.water_surface_path = NodePath("/root/Water%d" % mode)
		boat.add_child(wake)
		boats.append(boat)
		wakes.append(wake)
	physics_frame.connect(_steer)


func _steer() -> void:
	ticks += 1
	for boat in boats:
		var heading := TURN * ticks / Engine.physics_ticks_per_second
		boat.angular_velocity = Vector3(0.0, TURN, 0.0)
		boat.linear_velocity = Vector3(sin(heading), 0.0, cos(heading)) * SPEED


func _process(_delta: float) -> bool:
	if ticks < SECONDS * Engine.physics_ticks_per_second:
		return false
	if not judging:
		judging = true
		RenderingServer.frame_post_draw.connect(_judge, CONNECT_ONE_SHOT) # this frame's ticks are in by then
	return false


func _judge() -> void:
	var grids: Array[PackedFloat32Array] = [_grid(wakes[0]), _grid(wakes[1])]
	var side := int(sqrt(grids[0].size() / 4.0))
	var fails := 0
	var names := ["height", "hull foam", "propeller foam"]
	for c in 3:
		var size := 0.0
		var off := 0.0
		var sums := [0.0, 0.0]
		for i in range(c, grids[0].size(), 4):
			var a := grids[0][i]
			var b := grids[1][i]
			size += a * a
			off += (a - b) * (a - b)
			sums[0] += a
			sums[1] += b
		var part := sqrt(off / maxf(size, 1e-12))
		var ok := size > 0.0 and part < ALLOWED
		fails += int(not ok)
		print("%s: rms %.4f, apart by %.3f of it, sums %.1f and %.1f: %s" % [names[c], sqrt(size / side / side), part, sums[0], sums[1], "ok" if ok else "FAIL"])
	var steps := [wakes[0].get_step_count(), wakes[1].get_step_count()]
	var frames := Engine.get_process_frames() + 1 # counted from 0
	print("GPU steps over %d frames and %d ticks: %d per tick, %d per frame" % [frames, ticks, steps[0], steps[1]])
	fails += int(steps[1] > frames)
	print("WAKE_RESULT %s" % ("PASS" if fails == 0 else "FAIL"))
	quit(int(fails > 0))


func _grid(wake: PhysXWaterWake3D) -> PackedFloat32Array:
	var rid := wake.get_height_texture().texture_rd_rid
	var rd := RenderingServer.get_rendering_device()
	var side := rd.texture_get_format(rid).width
	var image := Image.create_from_data(side, side, false, Image.FORMAT_RGBAH, rd.texture_get_data(rid, 0))
	image.convert(Image.FORMAT_RGBAF)
	return image.get_data().to_float32_array()
