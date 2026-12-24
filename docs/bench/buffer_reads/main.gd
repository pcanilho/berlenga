# Buffers read back in the middle of a frame (docs/ideas/buffer-reads-aside.md): what comes back must be what the buffer
# holds, byte for byte, and only a buffer nothing has written since it was made may be copied beside the frame.
# godot --path docs/bench/buffer_reads --rendering-driver vulkan -s main.gd
# The log ends with "BUFFER_READS PASS" or FAIL and what differs.
extends SceneTree

const ADD_ONE := "#version 450
layout(local_size_x = 64) in;
layout(set = 0, binding = 0, std430) buffer Data { uint data[]; };
void main() { data[gl_GlobalInvocationID.x] += 1; }
"

var _faults: PackedStringArray = []
var _made: Array[Dictionary] = []
var _mesh := ArrayMesh.new()
var _other := ArrayMesh.new()
var _points := PackedVector3Array()
var _frame := 0


func _initialize() -> void:
	RenderingServer.call_on_render_thread(_make)
	for i in 3000:
		_points.push_back(Vector3(i % 7, i * 0.01, i % 11))
	_mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, _mesh_arrays())


func _mesh_arrays() -> Array:
	var arrays := []
	arrays.resize(Mesh.ARRAY_MAX)
	arrays[Mesh.ARRAY_VERTEX] = _points
	return arrays


func _pattern(p_bytes: int, p_seed: int) -> PackedByteArray:
	var data := PackedInt32Array()
	data.resize(p_bytes / 4)
	for i in data.size():
		data[i] = i * 7 + (p_seed << 20)
	return data.to_byte_array()


func _counters() -> Vector2i:
	var c := RenderingServer.get_perf_feature_counters()
	return Vector2i(c.buffer_reads, c.buffer_reads_aside)


# p_aside: whether this read may leave the frame alone.
func _check(p_what: String, p_buffer: RID, p_want: PackedByteArray, p_aside: bool, p_offset := 0, p_size := 0) -> void:
	var before := _counters()
	var got := RenderingServer.get_rendering_device().buffer_get_data(p_buffer, p_offset, p_size)
	var reads := _counters() - before
	if got != p_want:
		_faults.push_back("%s: other bytes (%d of %d)" % [p_what, got.size(), p_want.size()])
	if reads != Vector2i(1, 1 if p_aside else 0):
		_faults.push_back("%s: read %d times, %d beside the frame" % [p_what, reads.x, reads.y])


func _make() -> void:
	var rd := RenderingServer.get_rendering_device()
	for k in 4:
		var data := _pattern([64, 4096, 1 << 20, 6 << 20][k], k + 1)
		_made.push_back({ data = data, buffer = rd.storage_buffer_create(data.size(), data) })
	# Their contents are still on the way to the card.
	for k in 4:
		_check("new buffer %d" % k, _made[k].buffer, _made[k].data, true)
	var vertices := _pattern(48000, 9)
	_check("new vertex buffer", rd.vertex_buffer_create(vertices.size(), vertices), vertices, true)
	var indices := _pattern(12000, 0)
	_check("new index buffer", rd.index_buffer_create(3000, RenderingDevice.INDEX_BUFFER_FORMAT_UINT32, indices), indices, true)
	# Written in the frame that reads it.
	var changed: PackedByteArray = _made[1].data.duplicate()
	var part := _pattern(256, 30)
	for i in 256:
		changed[512 + i] = part[i]
	rd.buffer_update(_made[1].buffer, 512, 256, part)
	_made[1].data = changed
	_check("updated in this frame", _made[1].buffer, changed, false)


func _add_one(p_buffer: RID, p_words: int) -> void:
	var rd := RenderingServer.get_rendering_device()
	var source := RDShaderSource.new()
	source.source_compute = ADD_ONE
	var shader := rd.shader_create_from_spirv(rd.shader_compile_spirv_from_source(source))
	var uniform := RDUniform.new()
	uniform.uniform_type = RenderingDevice.UNIFORM_TYPE_STORAGE_BUFFER
	uniform.binding = 0
	uniform.add_id(p_buffer)
	var uniforms := rd.uniform_set_create([uniform], shader, 0)
	var pipeline := rd.compute_pipeline_create(shader)
	_check("bound, not yet written", p_buffer, _made[2].data, true)
	var list := rd.compute_list_begin()
	rd.compute_list_bind_compute_pipeline(list, pipeline)
	rd.compute_list_bind_uniform_set(list, uniforms, 0)
	rd.compute_list_dispatch(list, p_words / 64, 1, 1)
	rd.compute_list_end()


func _later() -> void:
	_check("frames later", _made[0].buffer, _made[0].data, true)
	_check("a part", _made[3].buffer, _made[3].data.slice(4096, 4096 + 8000), true, 4096, 8000)
	_check("updated frames ago", _made[1].buffer, _made[1].data, false)
	_add_one(_made[2].buffer, 1 << 16)
	var words: PackedInt32Array = _made[2].data.to_int32_array()
	for i in 1 << 16:
		words[i] += 1
	_made[2].data = words.to_byte_array()
	_check("written by a shader in this frame", _made[2].buffer, _made[2].data, false)


func _process(_delta: float) -> bool:
	_frame += 1
	if _frame == 9: # Another mesh: the engine drops its own copy of the first, kept for a few frames, when it makes one.
		_other.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, _mesh_arrays())
	elif _frame == 10:
		RenderingServer.call_on_render_thread(_later)
		var before := _counters()
		if _mesh.surface_get_arrays(0)[Mesh.ARRAY_VERTEX] != _points:
			_faults.push_back("mesh: other vertices")
		var reads := _counters() - before
		if reads.x == 0 or reads.x != reads.y:
			_faults.push_back("mesh: read %d times, %d beside the frame" % [reads.x, reads.y])
	elif _frame == 20:
		RenderingServer.call_on_render_thread(func() -> void: _check("written by a shader frames ago", _made[2].buffer, _made[2].data, false))
	elif _frame == 25:
		print("BUFFER_READS %s, %s" % ["PASS" if _faults.is_empty() else "FAIL: " + "; ".join(_faults), "%d reads, %d beside the frame" % [_counters().x, _counters().y]])
		quit(0 if _faults.is_empty() else 1)
	return false
