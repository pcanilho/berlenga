# Downloads of the same size land in the arrays earlier ones left, and never in one somebody still holds. Three readers ask
# each frame: one keeps nothing, one keeps its last download, one its last eight. All that is kept is compared with what
# went in, frames later. Then nothing is asked for until the arrays are let go, and the next download takes a new one.
# Last come downloads of a new size every frame: the arrays they leave, which no other can use, stay under a limit.
# godot --path docs/bench/large_downloads --rendering-driver vulkan -s reuse_test.gd
# The log ends with "DOWNLOADS_REUSED PASS" or FAIL and what differs.
extends SceneTree

const FRAMES := 200
const REST := 140 # DOWNLOAD_ARRAY_FRAMES_MAX in rendering_device.cpp is 120.
const SIZE_FRAMES := 60 # Downloads of a new size each, 4 to 5 MB: 270 MB if all were kept.
const IDLE_MB := 64.0 # DOWNLOAD_ARRAYS_IDLE_BYTES_MAX.
const KEEPS: Array[int] = [0, 1, 8]
const SIZES: Array[int] = [1 << 20, 3 << 18, 40000]

var _buffers: Array[RID] = []
var _kept: Array[Array] = [[], [], []] # Per reader: [what landed, its seed].
var _frame := 0
var _landed := 0
var _faults: PackedStringArray = []
var _start := Vector2i()
var _busy := Vector2i()
var _rested := Vector2i()
var _sized_buffer := RID()
var _sized_landed := 0
var _memory := 0
var _memory_most := 0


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


func _ask_size(p_step: int) -> void:
	var rd := RenderingServer.get_rendering_device()
	if not _sized_buffer.is_valid():
		_sized_buffer = rd.storage_buffer_create(8 << 20)
	rd.buffer_get_data_async(_sized_buffer, func(_got: PackedByteArray) -> void: _sized_landed += 1, 0, (4 << 20) + p_step * 16384)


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
	var first_size := FRAMES + 16 + REST
	if _frame == first_size:
		_rested = _counts() - _start
		_memory = OS.get_static_memory_usage()
	_memory_most = maxi(_memory_most, OS.get_static_memory_usage())
	if _frame < first_size + SIZE_FRAMES:
		RenderingServer.call_on_render_thread(_ask_size.bind(_frame - first_size))
		return false
	if _frame < first_size + SIZE_FRAMES + 8:
		return false
	var grown := (_memory_most - _memory) / 1048576.0
	if _sized_landed != SIZE_FRAMES:
		_faults.push_back("%d of %d downloads of new sizes landed" % [_sized_landed, SIZE_FRAMES])
	if grown > IDLE_MB + 24.0: # And those on their way, with the staging memory's bookkeeping.
		_faults.push_back("downloads of new sizes left %.0f MB" % grown)
	if _landed != 3 * (FRAMES + 1):
		_faults.push_back("%d of %d downloads landed" % [_landed, 3 * (FRAMES + 1)])
	if _busy.x - _busy.y > 24: # Each reader's own arrays, and one or two on their way.
		_faults.push_back("%d of %d downloads took a new array" % [_busy.x - _busy.y, _busy.x])
	if _rested.y != 0:
		_faults.push_back("%d arrays kept past their time" % _rested.y)
	print("downloads %d, in an array left by another %d; after a rest %d, %d" % [_busy.x, _busy.y, _rested.x, _rested.y])
	print("%d downloads of new sizes left at most %.0f MB" % [SIZE_FRAMES, grown])
	print("DOWNLOADS_REUSED PASS" if _faults.is_empty() else "DOWNLOADS_REUSED FAIL: " + ", ".join(_faults))
	for b in _buffers:
		RenderingServer.get_rendering_device().free_rid(b)
	RenderingServer.get_rendering_device().free_rid(_sized_buffer)
	quit(0 if _faults.is_empty() else 1)
	return true
