extends Node
## Starts the demo: checks the phone, loads the harbour (main.tscn) behind a curtain, and runs the benchmark when asked.
## `-- --benchmark` on the command line runs it straight away and quits when done; `-- --results=PATH` also copies the
## results there.

const HARBOUR := "res://main.tscn"
const TITLE := "Berlenga Mobile Demo: Harbour"

var _scene: PackedScene
var _world: Node3D
var _busy := false
var _checking := false

@onready var _benchmark: Benchmark = $Benchmark
@onready var _open: Button = $UI/Open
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
	_run.hide()
	_results.hide()
	_go.hide()

	var phone := PhoneCheck.new()
	if phone.verdict != PhoneCheck.Verdict.GOOD:
		_curtain_up("This phone is below what the demo needs", phone.reason, false)
		if phone.verdict == PhoneCheck.Verdict.CANNOT_RUN:
			return
		_go.text = "Try anyway"
		_go.show()
		if not _automatic():
			await _go.pressed
		_go.hide()

	await _load()
	if _scene == null:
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
	_benchmark.cancelled = false
	_curtain_up("Benchmark", "One lap of the harbour, a minute or two. Leave the phone alone until the results show.", false)
	await _fresh_world()
	await _benchmark.settle(_world)
	_curtain.hide()
	_on_progress(0.0)
	_run.show()
	await _benchmark.run(_world)
	_run.hide()
	_busy = false
	if _benchmark.cancelled:
		_sail()
		return
	_world.process_mode = Node.PROCESS_MODE_DISABLED
	_world.get_node("UI").hide()
	if _checks_picture():
		await _check_picture()
	_results.show_result(_benchmark.result)


## Everything that is done once, before the ship sets off: every stop is shown behind the curtain until its shaders are
## compiled, so neither the free trip nor the benchmark has to wait for them on the way.
func _rehearse() -> void:
	_curtain_up(TITLE, "Preparing every stop, so the trip runs without a pause", true)
	await _fresh_world()
	await _benchmark.warm_up(_world)


## Free play, in a new harbour: the benchmark has taken the helm of the old one.
func _sail() -> void:
	_results.hide()
	_curtain_up(TITLE, "Casting off", false)
	await _fresh_world()
	_curtain.hide()
	_open.show()


func _load() -> void:
	_curtain_up(TITLE, "Loading", true)
	ResourceLoader.load_threaded_request(HARBOUR)
	var progress := []
	while ResourceLoader.load_threaded_get_status(HARBOUR, progress) == ResourceLoader.THREAD_LOAD_IN_PROGRESS:
		_bar.value = progress[0]
		await get_tree().process_frame
	_scene = ResourceLoader.load_threaded_get(HARBOUR)
	if _scene == null:
		_curtain_up("The harbour could not be loaded", "Please install the app again.", false)


## A new harbour with every stop whole and the ship at its berth.
func _fresh_world() -> void:
	if _world:
		_world.queue_free()
		await _world.tree_exited
	# Lets the curtain reach the screen first: making the harbour holds the frame.
	await get_tree().process_frame
	await get_tree().process_frame
	_world = _scene.instantiate()
	$World.add_child(_world)
	for tick in Stop.SET_UP_TICKS + 5:
		await get_tree().physics_frame
	await get_tree().process_frame


func _on_progress(share: float) -> void:
	_bar.value = share
	_run_progress.text = "Benchmark, one lap: %d%%" % roundi(share * 100.0)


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
	elif what == NOTIFICATION_APPLICATION_PAUSED and _checking:
		_benchmark.result.notes += "\nThe app was in the background during the checks: don't count their times.\n"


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


## Test builds have the feature `picture_checks` in their export preset; `-- --picture-checks` asks for them too.
func _checks_picture() -> bool:
	return OS.has_feature("picture_checks") or "--picture-checks" in OS.get_cmdline_user_args()


func _check_picture() -> void:
	_checking = true
	_curtain_up("Benchmark", "Checking the picture", false)
	var check := SSAOCheck.new()
	add_child(check)
	await check.run()
	_benchmark.result.notes += check.to_text()
	_benchmark.result.save()
	check.queue_free()
	_message.text = "Checking the upscaling"
	# A copy of docs/bench/mobile_upscaling, for as long as test builds measure it on phones.
	var upscaling: Node = load("res://app/upscaling/times.gd").new()
	add_child(upscaling)
	_world.hide()
	await upscaling.run()
	_benchmark.result.notes += upscaling.to_text()
	_benchmark.result.save()
	upscaling.queue_free()
	_world.show()
	_checking = false
	_curtain.hide()


func _copy_results() -> void:
	print(_benchmark.result.to_text())
	for argument in OS.get_cmdline_user_args():
		if argument.begins_with("--results="):
			DirAccess.copy_absolute(ProjectSettings.globalize_path(BenchmarkResult.FILE), argument.trim_prefix("--results="))
