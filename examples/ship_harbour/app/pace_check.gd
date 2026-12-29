class_name PaceCheck
extends Node
## For test builds on an iPhone: what the steady frame rate holds back. At a few stops the picture is timed as shipped, then
## with frames shown as soon as they are done, then as shipped again. The same picture taking fewer GPU ms in the middle means
## that the phone had lowered the graphics chip's clock, because a held rate left it idle.

const SETTING := "display/window/frame_pacing/ios/steady_frame_rate"
const STOPS: PackedStringArray = ["Harbour", "Sea giant", "Fire beacon"]
const SETTLE_SECONDS := 2.0
## The rate is judged every two seconds, and the clock follows.
const ADAPT_SECONDS := 3.0
const SECONDS := 3.0

## Stop to [as shipped, at once, as shipped], each {fps, gpu: ms}.
var measured := {}


static func applies() -> bool:
	return OS.get_name() == "iOS" and ProjectSettings.get_setting(SETTING, false)


func run(world: Node3D, benchmark: Benchmark) -> void:
	world.autopilot.process_mode = Node.PROCESS_MODE_DISABLED
	world.ship.freeze = true
	for stop: Stop in get_tree().get_nodes_in_group("stops"):
		if stop.title not in STOPS or benchmark.cancelled:
			continue
		benchmark.place_at(world, stop)
		await get_tree().create_timer(SETTLE_SECONDS).timeout
		await UpscalerCheck.settle(get_tree())
		var times: Array[Dictionary] = []
		for steady: bool in [true, false, true]:
			ProjectSettings.set_setting(SETTING, steady)
			await get_tree().create_timer(ADAPT_SECONDS).timeout
			times.append(await _time())
		measured[stop.title] = times
	ProjectSettings.set_setting(SETTING, true)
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
	var text := "\nFrame pacing: as shipped, frames shown at once, as shipped (fps and GPU ms)\n"
	for stop: String in measured:
		text += "%-16s" % stop
		for time: Dictionary in measured[stop]:
			text += "%8.1f%7.2f" % [time.fps, time.gpu]
		text += "\n"
	return text
