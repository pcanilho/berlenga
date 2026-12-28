class_name FramePace
extends Label
## Runs at the screen's own rate (120 on some phones) and, if the phone can't keep that up, at an even 60 instead. An
## even 60 looks smoother than a rate that jumps about. Tap the figure in the corner to change it by hand.
## A line for every stop goes to frame_times.csv in the app's documents.

## The share of late frames in a window that counts as not keeping up.
@export var late_share := 0.1
@export var window := 3.0
## Windows in a row that must fail before it drops to 60.
@export var patience := 2
@export var write_file := true

var _screen_rate := 60.0
var _rate := 60.0
var _by_hand := false
var _failed := 0
var _frames := PackedFloat32Array()
var _stop_frames := PackedFloat32Array()
var _stop: Stop
var _gpu := 0.0
var _physics := 0.0
var _file: FileAccess
var _last := 0


func _ready() -> void:
	visible = OS.has_feature("mobile")
	mouse_filter = MOUSE_FILTER_STOP
	RenderingServer.viewport_set_measure_render_time(get_viewport().get_viewport_rid(), true)
	_screen_rate = maxf(DisplayServer.screen_get_refresh_rate(), 60.0)
	_run_at(_screen_rate)
	if write_file and visible:
		_file = FileAccess.open("user://frame_times.csv", FileAccess.WRITE)
		_file.store_line("stop,target_fps,frames,mean_ms,p99_ms,gpu_ms,physics_ms")


func _gui_input(event: InputEvent) -> void:
	if event is InputEventScreenTouch and event.pressed:
		_by_hand = true
		_run_at(60.0 if _rate > 60.0 else _screen_rate)
		accept_event()


func _run_at(rate: float) -> void:
	_rate = rate
	# At the screen's own rate the screen keeps time; below it the engine has to.
	Engine.max_fps = 0 if rate >= _screen_rate else int(rate)
	ProjectSettings.set_setting("rendering/scaling_3d/dynamic_resolution_target_fps", rate)
	_failed = 0
	_frames.clear()


func _process(_delta: float) -> void:
	var now := Time.get_ticks_usec()
	var ms := (now - _last) / 1000.0
	_last = now
	if ms > 1000.0:
		return # The first frame, or back from the background.
	_frames.append(ms)
	_stop_frames.append(ms)
	_gpu += RenderingServer.viewport_get_measured_render_time_gpu(get_viewport().get_viewport_rid())
	_physics += Performance.get_monitor(Performance.TIME_PHYSICS_PROCESS) * 1000.0
	if _frames.size() >= window * _rate:
		_judge()
	var stop := Stop.nearest(get_tree())
	if stop != _stop:
		_write_stop()
		_stop = stop


func _judge() -> void:
	var late := 0
	var sum := 0.0
	for ms in _frames:
		sum += ms
		if ms > 1500.0 / _rate:
			late += 1
	text = "%d fps" % roundi(1000.0 * _frames.size() / sum)
	_failed = _failed + 1 if late > late_share * _frames.size() else 0
	_frames.clear()
	if _failed >= patience and _rate > 60.0 and not _by_hand:
		_run_at(60.0)


func _write_stop() -> void:
	var n := _stop_frames.size()
	if _file and _stop and n > 0:
		var sum := 0.0
		for ms in _stop_frames:
			sum += ms
		_stop_frames.sort()
		_file.store_line("%s,%d,%d,%.2f,%.2f,%.2f,%.2f" % [_stop.title, _rate, n, sum / n, _stop_frames[int(n * 0.99)], _gpu / n, _physics / n])
		_file.flush()
	_stop_frames.clear()
	_gpu = 0.0
	_physics = 0.0
