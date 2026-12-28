class_name ResultsScreen
extends Control
## The benchmark's results, with a button that hands them to the phone's own share sheet.

signal again
signal closed

const PARTS_SHOWN := 5

@onready var _average: Label = %Average
@onready var _slowest: Label = %Slowest
@onready var _facts: Label = %Facts
@onready var _stops: VBoxContainer = %Stops
@onready var _parts: VBoxContainer = %Parts
@onready var _no_parts: Label = %NoParts
@onready var _share: Button = %Share
@onready var _note: Label = %Note
@onready var _row: Control = %Row


func _ready() -> void:
	_row.hide()
	_share.pressed.connect(_on_share)
	%Again.pressed.connect(again.emit)
	%Sail.pressed.connect(closed.emit)


func show_result(result: BenchmarkResult) -> void:
	_average.text = "%.0f" % result.average_fps
	_slowest.text = "%.0f" % result.slowest_fps
	_facts.text = "%s, %s %s\nTemperature: %s" % [OS.get_model_name(), OS.get_name(), OS.get_version(), result.heat()]
	if not result.is_whole_lap():
		_facts.text += "\nTime ran out at %d%% of the lap" % roundi(result.share_sailed * 100.0)

	_clear(_stops)
	_clear(_parts)
	var fastest := 1.0
	for title: String in result.stops:
		fastest = maxf(fastest, result.stops[title].fps)
	for title: String in result.stops:
		var fps: float = result.stops[title].fps
		_add_row(_stops, title, "%.0f" % fps, fps / fastest)
	var dearest := 0.001
	for part in result.parts:
		dearest = maxf(dearest, result.parts[part])
	for part in result.parts.keys().slice(0, PARTS_SHOWN):
		_add_row(_parts, part, "%.1f ms" % result.parts[part], result.parts[part] / dearest)
	_no_parts.visible = result.parts.is_empty()
	if result.gpu_ms > 0.0:
		_no_parts.text = "This phone only reports the whole frame: %.1f ms." % result.gpu_ms
	else:
		_no_parts.text = "This phone doesn't report GPU times."
	_note.text = ""
	show()


func set_side_margin(side: float) -> void:
	for margin: String in ["margin_left", "margin_right"]:
		$Margin.add_theme_constant_override(margin, int(side))


func _on_share() -> void:
	# Older builds of the engine have no share sheet, and a computer never does.
	if OS.has_method("shell_share_file"):
		if OS.call("shell_share_file", ProjectSettings.globalize_path(BenchmarkResult.FILE)) == OK:
			return
	DisplayServer.clipboard_set(FileAccess.get_file_as_string(BenchmarkResult.FILE))
	_note.text = "Copied as text."


func _add_row(list: VBoxContainer, text: String, value: String, share: float) -> void:
	var row: Control = _row.duplicate()
	row.get_node("Text").text = text
	row.get_node("Value").text = value
	row.get_node("Bar").value = share
	row.show()
	list.add_child(row)


func _clear(list: VBoxContainer) -> void:
	for row in list.get_children():
		row.queue_free()
