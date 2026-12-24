extends CompositorEffect
## Copies the frame's motion vectors out: image() holds every bit of them, for comparing two runs exactly.

const SOURCE := "#version 450
layout(local_size_x = 1, local_size_y = 1) in;
layout(set = 0, binding = 0) uniform sampler2D velocity;
layout(set = 0, binding = 1, std430) buffer Packed {
	uint words[]; // A pixel: x and y as the half floats the texture holds.
};
void main() {
	ivec2 p = ivec2(gl_GlobalInvocationID.xy);
	words[p.y * textureSize(velocity, 0).x + p.x] = packHalf2x16(texelFetch(velocity, p, 0).xy);
}"

var armed := false # Set it before the frame to copy.
var _buffer: RID
var _size := Vector2i()


func _init() -> void:
	effect_callback_type = EFFECT_CALLBACK_TYPE_POST_TRANSPARENT
	needs_motion_vectors = true


func _render_callback(_type: int, p_data: RenderData) -> void:
	if not armed or _buffer.is_valid():
		return
	var rd := RenderingServer.get_rendering_device()
	var texture: RID = p_data.get_render_scene_buffers().get_velocity_texture()
	var format := rd.texture_get_format(texture)
	_size = Vector2i(format.width, format.height)
	var source := RDShaderSource.new()
	source.source_compute = SOURCE
	var shader := rd.shader_create_from_spirv(rd.shader_compile_spirv_from_source(source))
	_buffer = rd.storage_buffer_create(_size.x * _size.y * 4)
	var sampler := RDUniform.new()
	sampler.uniform_type = RenderingDevice.UNIFORM_TYPE_SAMPLER_WITH_TEXTURE
	sampler.binding = 0
	sampler.add_id(rd.sampler_create(RDSamplerState.new()))
	sampler.add_id(texture)
	var output := RDUniform.new()
	output.uniform_type = RenderingDevice.UNIFORM_TYPE_STORAGE_BUFFER
	output.binding = 1
	output.add_id(_buffer)
	var list := rd.compute_list_begin()
	rd.compute_list_bind_compute_pipeline(list, rd.compute_pipeline_create(shader))
	rd.compute_list_bind_uniform_set(list, rd.uniform_set_create([sampler, output], shader, 0), 0)
	rd.compute_list_dispatch(list, _size.x, _size.y, 1)
	rd.compute_list_end()


## x over y, each a 16-bit float in red (low byte) and green (high byte).
func image() -> Image:
	var bits := RenderingServer.get_rendering_device().buffer_get_data(_buffer)
	var count := _size.x * _size.y
	var bytes := PackedByteArray()
	bytes.resize(count * 6)
	for i in count:
		for axis in 2:
			bytes[(axis * count + i) * 3] = bits[i * 4 + axis * 2]
			bytes[(axis * count + i) * 3 + 1] = bits[i * 4 + axis * 2 + 1]
	return Image.create_from_data(_size.x, _size.y * 2, false, Image.FORMAT_RGB8, bytes)
