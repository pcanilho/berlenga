class_name PaceCheck
extends Node
## For test builds on an iPhone: whether a held frame rate lowers the graphics chip's clock. At a few stops that run well above
## 60, the picture is timed as shipped, then with frames shown as soon as they are done, held at 60, and at once again. The
## same picture taking more GPU ms at 60 than at once, on both sides, means a lower clock.

const SETTING := "display/window/frame_pacing/ios/steady_frame_rate"
const STOPS: PackedStringArray = ["Drifting cargo", "Winched gate", "Old tower"]
const SETTLE_SECONDS := 2.0
## The rate is judged every two seconds, and the clock follows.
const ADAPT_SECONDS := 3.0
const SECONDS := 3.0
const HELD_RATE := 60
## Steady frame rate and Engine.max_fps (0: none). With a maximum the engine tries nothing faster.
const WAYS: Array[Array] = [[true, 0], [false, 0], [true, HELD_RATE], [false, 0]]

## Stop to one {fps, gpu: ms} for each of WAYS.
var measured := {}


static func applies() -> bool:
	return OS.get_name() == "iOS" and ProjectSettings.get_setting(SETTING, false)


func run(world: Node3D, benchmark: Benchmark) -> void:
	world.autopilot.process_mode = Node.PROCESS_MODE_DISABLED
	world.ship.freeze = true
	var max_fps := Engine.max_fps
	for stop: Stop in get_tree().get_nodes_in_group("stops"):
		if stop.title not in STOPS or benchmark.cancelled:
			continue
		benchmark.place_at(world, stop)
		await get_tree().create_timer(SETTLE_SECONDS).timeout
		await UpscalerCheck.settle(get_tree())
		var times: Array[Dictionary] = []
		for way: Array in WAYS:
			ProjectSettings.set_setting(SETTING, way[0])
			Engine.max_fps = way[1]
			await get_tree().create_timer(ADAPT_SECONDS).timeout
			times.append(await _time())
		measured[stop.title] = times
	ProjectSettings.set_setting(SETTING, true)
	Engine.max_fps = max_fps
	world.ship.freeze = false
	world.autopilot.process_mode = Node.PROCESS_MODE_INHERIT


func _time() -> Dictionary:
	var screen := get_viewport().get_viewport_rid()
	var frames := 0
	var gpu := 0.0
	var start := Time.get_ticks_usec()
	while Time.get_ticks_usec() - start < SECONDS * 1e6:
		await get_tree().process_frame
		frames += 1
		gpu += RenderingServer.viewport_get_measured_render_time_gpu(screen)
	return {fps = frames * 1e6 / (Time.get_ticks_usec() - start), gpu = gpu / frames}


func to_text() -> String:
	var text := "\nFrame pacing: as shipped, frames shown at once, held at 60, at once again (fps and GPU ms)\n"
	for stop: String in measured:
		text += "%-16s" % stop
		for time: Dictionary in measured[stop]:
			text += "%8.1f%7.2f" % [time.fps, time.gpu]
		text += "\n"
	return text
