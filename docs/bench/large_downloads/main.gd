# Buffers and textures larger than the staging memory (16 MB here), read back through RenderingDevice's asynchronous
# downloads and compared byte for byte with what went in. A download that has to wait for the staging memory halfway used
# to lose the part it had already copied. Then downloads whose callbacks ask for the next one, which used to go on for ever.
# godot --path docs/bench/large_downloads --rendering-driver vulkan -s main.gd
# The log ends with "LARGE_DOWNLOADS PASS" or FAIL and what differs.
extends SceneTree

var _left := 0
var _faults: PackedStringArray = []
var _chain: Array[Dictionary] = []


func _initialize() -> void:
	RenderingServer.call_on_render_thread(_ask)


func _pattern(p_bytes: int, p_seed: int) -> PackedByteArray:
	var data := PackedInt32Array()
	data.resize(p_bytes / 4)
	for i in range(0, data.size(), 61):
		data[i] = i ^ (p_seed << 16)
	return data.to_byte_array()


func _ask() -> void:
	var rd := RenderingServer.get_rendering_device()
	for mb: int in [3, 12, 40, 5, 25, 16, 1, 90]: # All in one frame, so some start with little staging memory left.
		var data := _pattern(mb << 20, mb)
		var buffer := rd.storage_buffer_create(data.size(), data)
		_left += 1
		if rd.buffer_get_data_async(buffer, _landed.bind("buffer of %d MB" % mb, data, buffer)) != OK:
			_faults.push_back("asking for %d MB" % mb)
			_left -= 1
	for side: int in [512, 3000, 1024, 4096]:
		var format := RDTextureFormat.new()
		format.width = side
		format.height = side
		format.format = RenderingDevice.DATA_FORMAT_R8G8B8A8_UNORM
		format.usage_bits = RenderingDevice.TEXTURE_USAGE_CAN_COPY_FROM_BIT | RenderingDevice.TEXTURE_USAGE_CAN_UPDATE_BIT | RenderingDevice.TEXTURE_USAGE_SAMPLING_BIT
		var data := _pattern(side * side * 4, side)
		var texture := rd.texture_create(format, RDTextureView.new(), [data])
		_left += 1
		if rd.texture_get_data_async(texture, 0, _landed.bind("texture of %d x %d" % [side, side], data, texture)) != OK:
			_faults.push_back("asking for %d x %d" % [side, side])
			_left -= 1


	for k in 4:
		var data := _pattern(1200000 + k * 4000, 100 + k)
		_chain.push_back({ data = data, buffer = rd.storage_buffer_create(data.size(), data) })
	for k in 4:
		_left += 6
		_ask_next(k, 6)


func _ask_next(p_link: int, p_more: int) -> void:
	RenderingServer.get_rendering_device().buffer_get_data_async(_chain[p_link % 4].buffer, _next_landed.bind(p_link, p_more))


func _next_landed(p_got: PackedByteArray, p_link: int, p_more: int) -> void:
	if p_got != _chain[p_link % 4].data:
		_faults.push_back("link %d of a chain" % p_link)
	_left -= 1
	if p_more > 1:
		_ask_next(p_link + 1, p_more - 1)


func _landed(p_got: PackedByteArray, p_name: String, p_want: PackedByteArray, p_rid: RID) -> void:
	if p_got != p_want:
		_faults.push_back(p_name)
	_left -= 1
	RenderingServer.get_rendering_device().free_rid(p_rid)


func _process(_delta: float) -> bool:
	if _left > 0 or Engine.get_process_frames() < 4:
		return false
	for link in _chain:
		RenderingServer.get_rendering_device().free_rid(link.buffer)
	print("LARGE_DOWNLOADS PASS" if _faults.is_empty() else "LARGE_DOWNLOADS FAIL: " + ", ".join(_faults))
	quit(0 if _faults.is_empty() else 1)
	return true
