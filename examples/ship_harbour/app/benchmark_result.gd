class_name BenchmarkResult
extends RefCounted
## What one benchmark lap measured, and the short text of it that people share. It holds nothing about the person: no
## name, no identifier, no place.

const FILE := "user://ship-harbour-results.txt"

## The engine's names for the steps of a frame, by what they begin with or hold, and what a player would call them.
const PART_NAMES := {
	"Sea movement": ["water", "ripples", "foam", "swash"],
	"Smoke and fire": ["gas"],
	"Hair and cloth": ["hair", "cloth"],
	"Liquid and sand": ["fluid", "granular", "particle"],
	"Shadows": ["shadow"],
	"Finishing the picture": ["tonemap", "canvasitems", "motion", "glow", "blit"],
	"Drawing the scene and the sea": ["opaque", "transparent", "sky", "depth"],
}
const OTHER := "Everything else"
## So that a phone with many long frames still gets a text one can send.
const HITCHES_SHOWN := 30
const SHADERS_SHOWN := 15
const HEAT := {
	OS.THERMAL_STATE_UNKNOWN: "not reported",
	OS.THERMAL_STATE_NOMINAL: "normal",
	OS.THERMAL_STATE_FAIR: "warm",
	OS.THERMAL_STATE_SERIOUS: "hot",
	OS.THERMAL_STATE_CRITICAL: "critical",
}

var version := 0
var lines := 0
var share_sailed := 0.0
var seconds := 0.0
var heat_start := OS.THERMAL_STATE_UNKNOWN
var heat_end := OS.THERMAL_STATE_UNKNOWN

var average_fps := 0.0
## The mean rate of the slowest hundredth of the frames.
var slowest_fps := 0.0
## Stop title to {frames: PackedFloat32Array, gpu: float, cpu: float, physics: float}, in the order they were passed.
## physics is the slowest physics step of the last second, not what a frame spends on physics.
var stops := {}
## Part to milliseconds in an average measured frame, dearest first. Empty where the phone doesn't report them.
var parts: Dictionary[String, float] = {}
var gpu_ms := 0.0
var fps_by_second := PackedInt32Array()
## Frames that held the picture, in the order they came: {second: float, ms: float, cpu: float, stop: String, events: String}.
var hitches: Array[Dictionary] = []
## Shader variants compiled from their source before the lap and during it, -1 where the engine doesn't count them.
var shaders_before := -1
var shaders_built := -1
## Which ones: "name, variants" of each, dearest first. Empty where the engine doesn't name them.
var shaders_before_names := PackedStringArray()
var shaders_built_names := PackedStringArray()

## Goes at the end of the text as it is.
var notes := ""

var _part_sum: Dictionary[String, float] = {}
var _part_frames := 0
var _second_ms := 0.0
var _second_frames := 0
var _compiled_before := 0


func add_frame(stop: String, ms: float, gpu: float, cpu: float, physics: float) -> void:
	if not stops.has(stop):
		stops[stop] = {frames = PackedFloat32Array(), gpu = 0.0, cpu = 0.0, physics = 0.0}
	stops[stop].frames.append(ms)
	stops[stop].gpu += gpu
	stops[stop].cpu += cpu
	stops[stop].physics += physics
	_second_ms += ms
	_second_frames += 1
	if _second_ms >= 1000.0:
		fps_by_second.append(roundi(_second_frames * 1000.0 / _second_ms))
		_second_ms = 0.0
		_second_frames = 0


func add_hitch(second: float, ms: float, cpu: float, stop: String, events: PackedStringArray) -> void:
	hitches.append({second = second, ms = ms, cpu = cpu, stop = stop, events = ", ".join(events) if events else "nothing noted"})


func add_parts(_stop: String, measured: Dictionary[String, float]) -> void:
	if measured.is_empty():
		return
	_part_frames += 1
	for step in measured:
		var part := part_name(step)
		_part_sum[part] = _part_sum.get(part, 0.0) + measured[step]


static func part_name(step: String) -> String:
	step = step.to_lower()
	for part: String in PART_NAMES:
		for word: String in PART_NAMES[part]:
			if word in step:
				return part
	return OTHER


func start() -> void:
	shaders_before = _count_shaders()
	_compiled_before = _compiled_shaders().size()


static func _count_shaders() -> int:
	return RenderingServer.get_perf_feature_counters().get("shader_variants_compiled", -1)


## One entry for each compile so far, in order.
static func _compiled_shaders() -> Array:
	return RenderingServer.call("get_compiled_shaders") if RenderingServer.has_method("get_compiled_shaders") else []


## Compiles of one shader whose code is about as long are taken together: the exact length says nothing to a reader.
static func _shader_names(compiled: Array) -> PackedStringArray:
	var variants := {}
	for entry: Dictionary in compiled:
		var what := "%s, group %d, %d KB" % [entry.shader, entry.group, roundi(entry.code_size / 1024.0)]
		variants[what] = variants.get(what, 0) + int(entry.variants)
	var names := variants.keys()
	names.sort_custom(func(a: String, b: String) -> bool: return variants[a] > variants[b])
	var lines_out := PackedStringArray()
	for what: String in names:
		lines_out.append("%4d  %s" % [variants[what], what])
	return lines_out


func finish() -> void:
	if shaders_before >= 0:
		shaders_built = _count_shaders() - shaders_before
	var compiled := _compiled_shaders()
	shaders_before_names = _shader_names(compiled.slice(0, _compiled_before))
	shaders_built_names = _shader_names(compiled.slice(_compiled_before))
	var all := PackedFloat32Array()
	for title: String in stops:
		var stop: Dictionary = stops[title]
		all.append_array(stop.frames)
		stop.fps = _mean_fps(stop.frames)
		stop.slowest = _slowest_fps(stop.frames)
		stop.gpu /= maxi(stop.frames.size(), 1)
		stop.cpu /= maxi(stop.frames.size(), 1)
		stop.physics /= maxi(stop.frames.size(), 1)
		gpu_ms += stop.gpu * stop.frames.size()
	average_fps = _mean_fps(all)
	slowest_fps = _slowest_fps(all)
	gpu_ms /= maxi(all.size(), 1)
	var names := _part_sum.keys()
	names.sort_custom(func(a: String, b: String) -> bool: return _part_sum[a] > _part_sum[b])
	for part: String in names:
		parts[part] = _part_sum[part] / _part_frames


func is_whole_lap() -> bool:
	return share_sailed >= 1.0


func heat() -> String:
	return HEAT[heat_start] if heat_start == heat_end else "%s to %s" % [HEAT[heat_start], HEAT[heat_end]]


func save() -> void:
	var file := FileAccess.open(FILE, FileAccess.WRITE)
	if file:
		file.store_string(to_text())


func to_text() -> String:
	var engine := Engine.get_version_info()
	var screen := DisplayServer.screen_get_size()
	var text := "Berlenga Mobile Demo: Harbour, benchmark %d\n\n" % version
	text += _line("Average", "%.1f fps" % average_fps)
	text += _line("Slowest 1%", "%.1f fps" % slowest_fps)
	if not is_whole_lap():
		text += _line("Lap", "stopped by the time limit at %d%%" % roundi(share_sailed * 100.0))
	text += _line("Phone", OS.get_model_name())
	text += _line("System", "%s %s" % [OS.get_name(), OS.get_version()])
	text += _line("Graphics", "%s, %s" % [RenderingServer.get_video_adapter_name(), RenderingServer.get_current_rendering_driver_name()])
	var rate := DisplayServer.screen_get_refresh_rate()
	text += _line("Screen", "%d x %d, %s" % [screen.x, screen.y, "%d Hz" % roundi(rate) if rate > 0.0 else "rate not reported"])
	text += _line("3D picture", "%d lines, fixed" % lines)
	text += _line("Engine", "%s %s" % [engine.string, engine.hash.left(10)])
	text += _line("Temperature", heat())
	text += _line("Time", "%d s" % roundi(seconds))

	text += "\n%-26s%6s%8s%8s%8s%9s\n" % ["Stop", "fps", "slowest", "GPU ms", "CPU ms", "step ms"]
	for title: String in stops:
		var stop: Dictionary = stops[title]
		var gpu := "%.1f" % stop.gpu if stop.gpu > 0.0 else "-"
		text += "%-26s%6.1f%8.1f%8s%8.1f%9.1f\n" % [title, stop.fps, stop.slowest, gpu, stop.cpu, stop.physics]
	text += "step ms: the slowest physics step of the last second, averaged.\n"

	text += "\nFrames over %d ms, and what happened in them\n" % roundi(Benchmark.HITCH_MS)
	if hitches.is_empty():
		text += "None.\n"
	var longest := hitches.duplicate()
	longest.sort_custom(func(a: Dictionary, b: Dictionary) -> bool: return a.ms > b.ms)
	longest.resize(mini(longest.size(), HITCHES_SHOWN))
	longest.sort_custom(func(a: Dictionary, b: Dictionary) -> bool: return a.second < b.second)
	for hitch in longest:
		text += "%6.1f s%6d ms, CPU %d  %s: %s\n" % [hitch.second, roundi(hitch.ms), roundi(hitch.cpu), hitch.stop, hitch.events]
	if hitches.size() > HITCHES_SHOWN:
		text += "and %d shorter ones\n" % (hitches.size() - HITCHES_SHOWN)

	if shaders_built >= 0:
		text += "\nShaders built on the phone: %d while loading, %d during the lap\n" % [shaders_before, shaders_built]
		text += _shader_list("While loading", shaders_before_names)
		text += _shader_list("During the lap", shaders_built_names)

	text += "\nGPU ms by part, average of the stops\n"
	if parts.is_empty():
		text += "This phone doesn't report GPU times by part.\n"
	for part in parts:
		text += "%-32s%6.2f\n" % [part, parts[part]]

	text += "\nfps, second by second\n"
	for i in range(0, fps_by_second.size(), 20):
		text += " ".join(Array(fps_by_second.slice(i, i + 20)).map(str)) + "\n"
	return text + notes


static func _shader_list(title: String, names: PackedStringArray) -> String:
	if names.is_empty():
		return ""
	var text := "%s, variants of:\n" % title
	for shader in names.slice(0, SHADERS_SHOWN):
		text += shader + "\n"
	if names.size() > SHADERS_SHOWN:
		text += "and %d more\n" % (names.size() - SHADERS_SHOWN)
	return text


static func _line(what: String, value: String) -> String:
	return "%-14s%s\n" % [what, value]


static func _mean_fps(frames: PackedFloat32Array) -> float:
	var sum := 0.0
	for ms in frames:
		sum += ms
	return 1000.0 * frames.size() / sum if sum > 0.0 else 0.0


static func _slowest_fps(frames: PackedFloat32Array) -> float:
	var sorted := frames.duplicate()
	sorted.sort()
	return _mean_fps(sorted.slice(sorted.size() - maxi(1, ceili(sorted.size() * 0.01))))
