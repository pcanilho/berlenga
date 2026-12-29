class_name CostCheck
extends Node
## For test builds: what each part of the picture costs the graphics chip, by leaving it out. At a few stops the picture is
## timed whole, then without one part, whole again, without the next, so a phone that warms up slows both alike. A phone
## draws tile by tile, so times between passes say little about one object, and this does.

const STOPS: PackedStringArray = ["Harbour", "Smoke floats", "Sea giant", "Fire beacon"]
const SETTLE_SECONDS := 2.0
const SKIP_FRAMES := 12
const FRAMES := 40
const FRAME_LIMIT := 600
## A fire that was left out goes out, and needs this long to burn as before.
const BURN_SECONDS := 3.0
## Not in the picture otherwise: put in instead of left out. Name to quality.
const SSAO: Dictionary[String, RenderingServer.EnvironmentSSAOQuality] = {
	"With SSAO, very low": RenderingServer.ENV_SSAO_QUALITY_VERY_LOW,
	"With SSAO, medium": RenderingServer.ENV_SSAO_QUALITY_MEDIUM,
}
const PUTS_FIRE_OUT: PackedStringArray = ["Smoke and fire", "The whole stop"]

## A held frame rate leaves the graphics chip idle, iOS then lowers its clock, and the same work takes more ms.
const HELD_RATE := "display/window/frame_pacing/ios/steady_frame_rate"

## Stop to {whole: ms summed, times, without: {part: ms saved}, fps: {part: frames a second without it}}.
var measured := {}

var _world: Node3D
var _fps := 0.0 # In the last _time().


func run(world: Node3D, benchmark: Benchmark) -> void:
	_world = world
	world.autopilot.process_mode = Node.PROCESS_MODE_DISABLED
	world.ship.freeze = true
	var held: Variant = ProjectSettings.get_setting(HELD_RATE)
	if held != null:
		ProjectSettings.set_setting(HELD_RATE, false)
	for stop: Stop in get_tree().get_nodes_in_group("stops"):
		if stop.title in STOPS and not benchmark.cancelled:
			await _check(stop, benchmark)
	if held != null:
		ProjectSettings.set_setting(HELD_RATE, held)
	world.ship.freeze = false
	world.autopilot.process_mode = Node.PROCESS_MODE_INHERIT


func _check(stop: Stop, benchmark: Benchmark) -> void:
	benchmark.place_at(_world, stop)
	await get_tree().create_timer(SETTLE_SECONDS).timeout
	var sums := {whole = 0.0, times = 0, without = {}, fps = {}}
	var parts := _parts(stop)
	var before := await _time()
	for part: String in parts:
		if benchmark.cancelled:
			return
		var switch: Callable = parts[part]
		switch.call(false)
		var without := await _time()
		sums.fps[part] = _fps
		switch.call(true)
		if part in PUTS_FIRE_OUT:
			await get_tree().create_timer(BURN_SECONDS).timeout
		var after := await _time()
		var cost := (before + after) * 0.5 - without
		sums.without[part] = -cost if part in SSAO else cost
		sums.whole += before
		sums.times += 1
		before = after
	measured[stop.title] = sums


## Milliseconds a frame on the graphics chip, once nothing is compiled any more.
func _time() -> float:
	var quiet := 0
	for i in FRAME_LIMIT:
		await get_tree().process_frame
		var busy := RenderingServer.get_rendering_not_ready_reasons() & RenderingServer.RENDERING_NOT_READY_PIPELINE_COMPILATION
		quiet = 0 if busy else quiet + 1
		if quiet >= SKIP_FRAMES:
			break
	var screen := get_viewport().get_viewport_rid()
	var sum := 0.0
	var start := Time.get_ticks_usec()
	for i in FRAMES:
		await get_tree().process_frame
		sum += RenderingServer.viewport_get_measured_render_time_gpu(screen)
	_fps = FRAMES * 1e6 / (Time.get_ticks_usec() - start)
	return sum / FRAMES


## Each part's switch: true draws it, false leaves it out.
func _parts(stop: Stop) -> Dictionary:
	var parts := {
		"Sea": _show_sea(),
		"Hair": _show(stop, ["PhysXHair3D"]),
		"Smoke and fire": _show(_world, ["PhysXFlow3D"]),
		"Spray and wake": _show(_world.ship, ["GPUParticles3D", "PhysXWaterSpray3D"]),
		"The whole stop": func(on: bool) -> void: (stop.content as Node3D).visible = on,
		"Ship": func(on: bool) -> void: _world.ship.visible = on,
	}
	parts["Quays and walls"] = _show(_world.get_node("Harbour/Walls"), ["MeshInstance3D"]) # The sea is beside it.
	var sun: DirectionalLight3D = _world.find_children("*", "DirectionalLight3D", true, false)[0]
	parts["Shadows"] = func(on: bool) -> void: sun.shadow_enabled = on
	var viewport := get_viewport()
	var scale := viewport.scaling_3d_scale
	parts["Half of the pixels"] = func(on: bool) -> void: viewport.scaling_3d_scale = scale if on else scale * sqrt(0.5)
	if ProjectSettings.has_setting("rendering/shading/shade_once/enabled"):
		var once: bool = ProjectSettings.get_setting("rendering/shading/shade_once/enabled")
		parts["Sea shaded once: %s" % ("on" if once else "off")] = func(on: bool) -> void:
			ProjectSettings.set_setting("rendering/shading/shade_once/enabled", once == on)
	for part in SSAO:
		parts[part] = _add_ssao(SSAO[part])
	for part: String in parts.keys():
		if not parts[part].is_valid():
			parts.erase(part)
	return parts


## The sea goes on moving, only its picture is left out: others read its textures.
func _show_sea() -> Callable:
	var drawn: Array[VisualInstance3D] = []
	for sea in _world.find_children("*", "PhysXWaterSurface3D", true, false):
		for part in sea.get_children(true):
			if part is VisualInstance3D:
				drawn.append(part)
	return func(on: bool) -> void:
		for part in drawn:
			part.layers = 1 if on else 0


func _add_ssao(quality: RenderingServer.EnvironmentSSAOQuality) -> Callable:
	var environment := get_viewport().world_3d.environment
	return func(on: bool) -> void:
		environment.ssao_enabled = not on
		if not on:
			RenderingServer.environment_set_ssao_quality(quality, true, 0.5, 2, 50.0, 300.0)


func _show(root: Node, types: PackedStringArray) -> Callable:
	var nodes: Array[Node3D] = []
	for type in types:
		for node: Node3D in root.find_children("*", type, true, false):
			if node.is_visible_in_tree():
				nodes.append(node)
	if nodes.is_empty():
		return Callable()
	return func(on: bool) -> void:
		for node in nodes:
			node.visible = on


func to_text() -> String:
	var text := "\nGPU ms each part costs, by leaving it out (ship at the stop, %d lines), and the fps without it, frames shown as soon as they are done.\nDrawing only: what is left out is still simulated. The whole stop holds its hair, smoke and fire too. SSAO is not in the picture otherwise: its rows are what it adds, and the fps with it.\n%-28s" % [Benchmark.RENDER_LINES, ""]
	var rows: PackedStringArray = []
	for stop: String in measured:
		text += "%13s" % stop.left(12)
		for part: String in measured[stop].without:
			if part not in rows:
				rows.append(part)
	text += "\n%-28s" % "Whole picture"
	for stop: String in measured:
		text += "%13.2f" % (measured[stop].whole / maxi(measured[stop].times, 1))
	for part in rows:
		text += "\n%-28s" % part
		for stop: String in measured:
			var without: Dictionary = measured[stop].without
			text += "%8.2f%5d" % [without[part], roundi(measured[stop].fps[part])] if without.has(part) else "%13s" % "-"
	return text + "\n"
