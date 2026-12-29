extends Node
## Starts the demo: checks the phone, loads the harbour (main.tscn) behind a curtain, and runs the benchmark when asked.
## `-- --benchmark` on the command line runs it straight away and quits when done; `-- --results=PATH` also copies the
## results there.

const HARBOUR := "res://main.tscn"
const TITLE := "Berlenga Mobile Demo: Harbour"

var _world: Node3D
var _busy := false
var _upscaler_chosen := 0

@onready var _benchmark: Benchmark = $Benchmark
@onready var _open: Button = $UI/Open
@onready var _upscaler: Button = $UI/Upscaler
@onready var _run: Control = $UI/Run
@onready var _run_progress: Label = $UI/Run/Progress
@onready var _curtain: Control = $UI/Curtain
@onready var _title: Label = $UI/Curtain/Box/Title
@onready var _message: Label = $UI/Curtain/Box/Message
@onready var _bar: ProgressBar = $UI/Curtain/Box/Bar
@onready var _go: Button = $UI/Curtain/Box/Go
@onready var _results: ResultsScreen = $UI/Results


func _ready() -> void:
	_open.pressed.connect(run_benchmark)
	_run.get_node("Cancel").pressed.connect(_benchmark.cancel)
	_results.again.connect(run_benchmark)
	_results.closed.connect(_sail)
	_benchmark.progressed.connect(_on_progress)
	_fit_safe_area()
	get_tree().root.size_changed.connect(_fit_safe_area)
	_open.hide()
	_upscaler.hide()
	_upscaler.pressed.connect(func() -> void: _choose_upscaler((_upscaler_chosen + 1) % UpscalerCheck.UPSCALERS.size()))
	_run.hide()
	_results.hide()
	_go.hide()

	var phone := PhoneCheck.new()
	if phone.verdict != PhoneCheck.Verdict.GOOD:
		_curtain_up("This phone is below what the demo needs", phone.reason, false)
		if phone.verdict == PhoneCheck.Verdict.CANNOT_RUN:
			get_tree().release_boot_splash()
			return
		_go.text = "Try anyway"
		_go.show()
		get_tree().release_boot_splash()
		if not _automatic():
			await _go.pressed
		_go.hide()

	await _load()
	if _world == null:
		return
	await _rehearse()
	if _automatic():
		await run_benchmark()
		_copy_results()
		get_tree().quit()
	else:
		_sail()


func run_benchmark() -> void:
	if _busy:
		return
	_busy = true
	_results.hide()
	_open.hide()
	_upscaler.hide()
	_choose_upscaler(0, true)
	_benchmark.cancelled = false
	_run_progress.text = "Benchmark, one lap: back to the berth"
	_run.show()
	_world.process_mode = Node.PROCESS_MODE_INHERIT
	_world.get_node("UI").show()
	await _world.start_over()
	await _benchmark.settle(_world)
	if not _benchmark.cancelled:
		_on_progress(0.0)
		await _benchmark.run(_world)
	if checks_upscalers() and not _benchmark.cancelled:
		await _compare()
	_run.hide()
	_busy = false
	if _benchmark.cancelled:
		_sail()
		return
	_world.process_mode = Node.PROCESS_MODE_DISABLED
	_world.get_node("UI").hide()
	_results.show_result(_benchmark.result)


## Test builds have the feature `picture_checks` in their export preset; `-- --picture-checks` asks for it too.
static func checks_upscalers() -> bool:
	return OS.has_feature("picture_checks") or "--picture-checks" in OS.get_cmdline_user_args()


## The upscalers in the harbour, what each part of its picture costs, what frame pacing holds back, then the upscalers in a copy of
## docs/bench/mobile_upscaling, which also compares still views. A stop leaves out what isn't done yet; the lap is
## complete by then, so its results are shown.
func _compare() -> void:
	var result := _benchmark.result
	_run_progress.text = "Benchmark: the lap is done, comparing the upscalers for three minutes"
	await _world.start_over()
	await _benchmark.settle(_world)
	_world.autopilot.process_mode = Node.PROCESS_MODE_DISABLED
	var harbour_check := UpscalerCheck.new()
	add_child(harbour_check)
	await harbour_check.run(_benchmark)
	result.notes = "\nThe comparison of the upscalers was stopped.\n" if _benchmark.cancelled else harbour_check.to_text()
	result.save()
	harbour_check.queue_free()
	if not _benchmark.cancelled:
		_run_progress.text = "Benchmark: timing each part of the picture for two minutes"
		var costs := CostCheck.new()
		add_child(costs)
		await costs.run(_world, _benchmark)
		result.notes += costs.to_text()
		result.save()
		costs.queue_free()
	if PaceCheck.applies() and not _benchmark.cancelled:
		_run_progress.text = "Benchmark: timing the frame pacing for a minute and a half"
		var pace := PaceCheck.new()
		add_child(pace)
		await pace.run(_world, _benchmark)
		result.notes += pace.to_text()
		result.save()
		pace.queue_free()
	_world.autopilot.process_mode = Node.PROCESS_MODE_INHERIT
	if not _benchmark.cancelled:
		_run_progress.text = "Benchmark: comparing the upscalers on still and moving views"
		var upscaling: Node = load("res://app/upscaling/times.gd").new()
		upscaling.modes = PackedStringArray(["off", "gsr1", "gsr2", "metalfx"])
		add_child(upscaling)
		_world.hide()
		await upscaling.run()
		result.notes += upscaling.to_text()
		result.save()
		upscaling.queue_free()
		_world.show()
	_benchmark.cancelled = false


## Test builds have a button that goes through the upscalers, to judge the picture by eye. The benchmark's lap is always
## with the first.
func _choose_upscaler(index: int, for_lap := false) -> void:
	if not checks_upscalers():
		return
	if not for_lap:
		_upscaler_chosen = index
	var upscaler: String = UpscalerCheck.UPSCALERS.keys()[index]
	UpscalerCheck.choose(get_viewport(), upscaler)
	_upscaler.text = "Upscaler: %s" % upscaler


## Everything that is done once, before the ship sets off: every stop is shown until all it needs is compiled, and the
## sea until its shader is the one it keeps. The visits wear the breakable stops, so those are made again.
func _rehearse() -> void:
	await _benchmark.warm_up(_world, checks_upscalers())
	_prepare(0.95, "Casting off")
	await _world.start_over()
	await _benchmark.settle(_world, true)
	_benchmark.give_back()
	_curtain.hide()
	get_tree().set_boot_splash_progress(1.0, "Casting off")
	while get_tree().is_boot_splash_visible():
		await get_tree().process_frame


## Free play, from wherever the ship is.
func _sail() -> void:
	_benchmark.give_back()
	_results.hide()
	_world.process_mode = Node.PROCESS_MODE_INHERIT
	_world.get_node("UI").show()
	_open.show()
	_upscaler.visible = checks_upscalers()
	_choose_upscaler(_upscaler_chosen)


func _load() -> void:
	_curtain_up(TITLE, "Loading", true)
	ResourceLoader.load_threaded_request(HARBOUR)
	var progress := []
	while ResourceLoader.load_threaded_get_status(HARBOUR, progress) == ResourceLoader.THREAD_LOAD_IN_PROGRESS:
		_prepare(progress[0] * 0.3, "Loading the harbour")
		await get_tree().process_frame
	var scene: PackedScene = ResourceLoader.load_threaded_get(HARBOUR)
	if scene == null:
		get_tree().release_boot_splash()
		_curtain_up("The harbour could not be loaded", "Please install the app again.", false)
		return
	_prepare(0.3, "Building every stop")
	# Lets the words reach the screen first: making the harbour holds the frame.
	await get_tree().process_frame
	await get_tree().process_frame
	_world = scene.instantiate()
	$World.add_child(_world)
	for tick in Stop.SET_UP_TICKS + 5:
		await get_tree().physics_frame


## The engine's own loading screen shows it, so there is one from the start to the open sea. The curtain is behind that,
## for a run without it.
func _prepare(share: float, message: String) -> void:
	_bar.value = share
	_message.text = message
	get_tree().set_boot_splash_progress(minf(share, 0.99), message)


func _on_progress(share: float) -> void:
	if _busy:
		_run_progress.text = "Benchmark, one lap: %d%%" % roundi(share * 100.0)
	else:
		_prepare(lerpf(0.35, 0.95, share), "Preparing every stop")


func _curtain_up(title: String, message: String, bar: bool) -> void:
	_title.text = title
	_message.text = message
	_bar.visible = bar
	_bar.value = 0.0
	_curtain.show()


func _notification(what: int) -> void:
	if what == NOTIFICATION_APPLICATION_PAUSED and _busy:
		# Time spent in the background would count as slow frames.
		_benchmark.cancel()


## Keeps the text clear of the camera cut-out and the round corners.
func _fit_safe_area() -> void:
	var window := Vector2(DisplayServer.window_get_size())
	var safe := Rect2(DisplayServer.get_display_safe_area())
	var to_canvas := get_viewport().get_visible_rect().size / window.max(Vector2.ONE)
	var side := 28.0
	if OS.has_feature("mobile"):
		side = maxf(side, maxf(safe.position.x, window.x - safe.end.x) * to_canvas.x + 8.0)
	_open.offset_left = side
	_open.offset_right = side + _open.size.x
	_run.offset_left = side
	_results.set_side_margin(side)


func _automatic() -> bool:
	return "--benchmark" in OS.get_cmdline_user_args()


func _copy_results() -> void:
	print(_benchmark.result.to_text())
	for argument in OS.get_cmdline_user_args():
		if argument.begins_with("--results="):
			DirAccess.copy_absolute(ProjectSettings.globalize_path(BenchmarkResult.FILE), argument.trim_prefix("--results="))
