# Downloads of the same size land in the arrays earlier ones left, and never in one somebody still holds. Three readers ask
# each frame: one keeps nothing, one keeps its last download, one its last eight. All that is kept is compared with what
# went in, frames later. Then nothing is asked for until the arrays are let go, and the next download takes a new one.
# godot --path docs/bench/large_downloads --rendering-driver vulkan -s reuse_test.gd
# The log ends with "DOWNLOADS_REUSED PASS" or FAIL and what differs.
extends SceneTree

const FRAMES := 200
const REST := 140 # DOWNLOAD_ARRAY_FRAMES_MAX in rendering_device.cpp is 120.
const KEEPS: Array[int] = [0, 1, 8]
const SIZES: Array[int] = [1 << 20, 3 << 18, 40000]

var _buffers: Array[RID] = []
var _kept: Array[Array] = [[], [], []] # Per reader: [what landed, its seed].
var _frame := 0
var _landed := 0
var _faults: PackedStringArray = []
var _start := Vector2i()
var _busy := Vector2i()


func _pattern(p_bytes: int, p_seed: int) -> PackedByteArray:
	var data := PackedInt32Array()
	data.resize(p_bytes / 4)
	data.fill(p_seed)
	return data.to_byte_array()


func _counts() -> Vector2i:
	var c := RenderingServer.get_perf_feature_counters()
	return Vector2i(c["downloads_large"], c["downloads_reused"])


func _ask(p_seed: int) -> void:
	var rd := RenderingServer.get_rendering_device()
	for k in KEEPS.size():
		if _buffers.size() <= k:
			_buffers.push_back(rd.storage_buffer_create(SIZES[k]))
		rd.buffer_update(_buffers[k], 0, SIZES[k], _pattern(SIZES[k], p_seed * 4 + k))
		rd.buffer_get_data_async(_buffers[k], _on_data.bind(k, p_seed * 4 + k))


func _on_data(p_got: PackedByteArray, p_reader: int, p_seed: int) -> void:
	_landed += 1
	var kept := _kept[p_reader]
	kept.push_back([p_got, p_seed])
	_compare(p_reader) # The new one, and those kept from frames before it.
	while kept.size() > KEEPS[p_reader]:
		kept.pop_front()


func _compare(p_reader: int) -> void:
	for one: Array in _kept[p_reader]:
		if one[0] != _pattern(SIZES[p_reader], one[1]) and _faults.size() < 8:
			_faults.push_back("reader %d, download %d" % [p_reader, one[1] / 4])


func _process(_delta: float) -> bool:
	_frame += 1
	if _frame == 1:
		_start = _counts()
	if _frame <= FRAMES:
		RenderingServer.call_on_render_thread(_ask.bind(_frame))
		return false
	if _frame == FRAMES + 8:
		_busy = _counts() - _start
		_start = _counts()
	if _frame == FRAMES + 8 + REST:
		RenderingServer.call_on_render_thread(_ask.bind(_frame))
	if _frame < FRAMES + 16 + REST:
		return false
	var rested := _counts() - _start
	if _landed != 3 * (FRAMES + 1):
		_faults.push_back("%d of %d downloads landed" % [_landed, 3 * (FRAMES + 1)])
	if _busy.x - _busy.y > 24: # Each reader's own arrays, and one or two on their way.
		_faults.push_back("%d of %d downloads took a new array" % [_busy.x - _busy.y, _busy.x])
	if rested.y != 0:
		_faults.push_back("%d arrays kept past their time" % rested.y)
	print("downloads %d, in an array left by another %d; after a rest %d, %d" % [_busy.x, _busy.y, rested.x, rested.y])
	print("DOWNLOADS_REUSED PASS" if _faults.is_empty() else "DOWNLOADS_REUSED FAIL: " + ", ".join(_faults))
	for b in _buffers:
		RenderingServer.get_rendering_device().free_rid(b)
	quit(0 if _faults.is_empty() else 1)
	return true
