extends Node
## Passes made by hand with RenderingDevice, each a case where vertex work must wait although most of its pass need not
## (docs/ideas/pass-overlap.md). There is nothing to look at: run it under synchronization validation, which reports a wait that
## is missing, and count the reports.
##
##   VK_LAYER_ENABLES=VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT godot --path docs/bench/pass_overlap \
##       --rendering-method mobile --gpu-validation --extra-gpu-memory-tracking [-- --case=vertex_write --frames=12]
##
## The last line gives the frames drawn and how many barriers held vertex work back.

const SIZE := 64
const VERTICES := 3

const VERTEX_PLAIN := "void main() { gl_Position = vec4(vec2((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2) * 2.0 - 1.0, 0.5, 1.0); }"
const VERTEX_WRITES := "layout(set = 0, binding = 0, std430) buffer Data { uint value[]; } data;
void main() { data.value[gl_VertexIndex] += 1; gl_Position = vec4(vec2((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2) * 2.0 - 1.0, 0.5, 1.0); }"
const VERTEX_ATTRIBUTE := "layout(location = 0) in vec4 position; void main() { gl_Position = position; }"
const VERTEX_SAMPLES := "layout(set = 0, binding = 0) uniform sampler2DArray source;
void main() { gl_Position = vec4(vec2((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2) * 2.0 - 1.0, 0.5, 1.0) + textureLod(source, vec3(0.5, 0.5, 1.0), 0.0) * 0.001; }"
const VERTEX_SAMPLES_SLICE := "layout(set = 0, binding = 0) uniform sampler2D source;
void main() { gl_Position = vec4(vec2((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2) * 2.0 - 1.0, 0.5, 1.0) + textureLod(source, vec2(0.5), 0.0) * 0.001; }"
const FRAGMENT_PLAIN := "layout(location = 0) out vec4 color; void main() { color = vec4(0.25); }"
const FRAGMENT_READS := "layout(set = 0, binding = 0, std430) readonly buffer Data { vec4 value[]; } data;
layout(location = 0) out vec4 color; void main() { color = data.value[int(gl_FragCoord.x) % 3]; }"
const FRAGMENT_SAMPLES := "layout(set = 0, binding = 0) uniform sampler2DArray source;
layout(location = 0) out vec4 color; void main() { color = textureLod(source, vec3(0.5, 0.5, 0.0), 0.0); }"
const COMPUTE_WRITES := "layout(local_size_x = 1) in;
layout(set = 0, binding = 0, std430) buffer Data { vec4 value[]; } data;
void main() { data.value[0] = vec4(-1, -1, 0.5, 1); data.value[1] = vec4(3, -1, 0.5, 1); data.value[2] = vec4(-1, 3, 0.5, 1); }"
const COMPUTE_WRITES_COUNTS := "layout(local_size_x = 1) in;
layout(set = 0, binding = 0, std430) buffer Data { uvec4 value[]; } data;
void main() { data.value[0] = uvec4(3, 1, 0, 0); data.value[1] = uvec4(0); data.value[2] = uvec4(0); }"
const COMPUTE_READS := "layout(local_size_x = 1) in;
layout(set = 0, binding = 0, std430) readonly buffer Source { vec4 value[]; } source;
layout(set = 0, binding = 1, std430) buffer Data { vec4 value; } data;
void main() { data.value = source.value[0]; }"

var rd: RenderingDevice
var frames := 12
var drawn := 0
var cases := {}
var sampler: RID


func _ready() -> void:
	var only := ""
	for argument in OS.get_cmdline_user_args():
		if argument.begins_with("--frames="):
			frames = int(argument.get_slice("=", 1))
		elif argument.begins_with("--case="):
			only = argument.get_slice("=", 1)
	RenderingServer.call_on_render_thread(_make.bind(only))


func _process(_delta: float) -> void:
	if drawn < frames:
		RenderingServer.call_on_render_thread(_draw)
		drawn += 1
		return
	var counters := RenderingServer.get_perf_feature_counters()
	print("PASS_OVERLAP frames %d, cases %s, barriers that wait for fragments %s, holding vertex work %s" % [drawn, ", ".join(cases.keys()),
			counters.get("shading_barriers"), counters.get("shading_barriers_vertex")])
	get_tree().quit()


func _make(only: String) -> void:
	rd = RenderingServer.get_rendering_device()
	sampler = rd.sampler_create(RDSamplerState.new())
	var makers := {
		"vertex_write": _make_vertex_write,
		"two_uses": _make_two_uses,
		"indirect": _make_indirect,
		"slices": _make_slices,
		"compute_after": _make_compute_after,
	}
	for title: String in makers:
		if only.is_empty() or only == title:
			cases[title] = makers[title].call()


func _draw() -> void:
	for title: String in cases:
		cases[title].call()


## Vertex work writes the same buffer in every frame: no transition, but this frame's writes follow the last frame's.
func _make_vertex_write() -> Callable:
	var target := _target()
	var buffer := rd.storage_buffer_create(VERTICES * 4)
	var shader := _shader(VERTEX_WRITES, FRAGMENT_PLAIN)
	var pipeline := _pipeline(shader, target)
	var uniforms := rd.uniform_set_create([_buffer(0, buffer)], shader, 0)
	return func() -> void:
		_pass(target, pipeline, uniforms)


## One list takes a buffer as its vertices and reads it in its fragments: the two uses have different stages.
func _make_two_uses() -> Callable:
	var target := _target()
	var buffer := rd.vertex_buffer_create(VERTICES * 16, PackedByteArray(), RenderingDevice.BUFFER_CREATION_AS_STORAGE_BIT)
	var attribute := RDVertexAttribute.new()
	attribute.format = RenderingDevice.DATA_FORMAT_R32G32B32A32_SFLOAT
	attribute.stride = 16
	var format := rd.vertex_format_create([attribute])
	var vertices := rd.vertex_array_create(VERTICES, format, [buffer])
	var writer := _compute(COMPUTE_WRITES)
	var written := rd.uniform_set_create([_buffer(0, buffer)], writer[0], 0)
	var shader := _shader(VERTEX_ATTRIBUTE, FRAGMENT_READS)
	var pipeline := _pipeline(shader, target, format)
	var uniforms := rd.uniform_set_create([_buffer(0, buffer)], shader, 0)
	return func() -> void:
		_dispatch(writer[1], written)
		_pass(target, pipeline, uniforms, vertices)


## The same with a buffer that holds the draw's counts.
func _make_indirect() -> Callable:
	var target := _target()
	var buffer := rd.storage_buffer_create(VERTICES * 16, PackedByteArray(), RenderingDevice.STORAGE_BUFFER_USAGE_DISPATCH_INDIRECT)
	var writer := _compute(COMPUTE_WRITES_COUNTS)
	var written := rd.uniform_set_create([_buffer(0, buffer)], writer[0], 0)
	var shader := _shader(VERTEX_PLAIN, FRAGMENT_READS)
	var pipeline := _pipeline(shader, target)
	var uniforms := rd.uniform_set_create([_buffer(0, buffer)], shader, 0)
	return func() -> void:
		_dispatch(writer[1], written)
		var list := rd.draw_list_begin(target, RenderingDevice.DRAW_CLEAR_ALL, [Color.BLACK])
		rd.draw_list_bind_render_pipeline(list, pipeline)
		rd.draw_list_bind_uniform_set(list, uniforms, 0)
		rd.draw_list_draw_indirect(list, false, buffer)
		rd.draw_list_end()


## Two passes draw a layer each. Fragments read the whole texture first, so its waits leave vertex work out; then vertex
## work reads the whole, and one layer.
func _make_slices() -> Callable:
	var texture := _texture(2)
	var layers: Array[RID] = []
	var layer_targets: Array[RID] = []
	for layer in 2:
		layers.push_back(rd.texture_create_shared_from_slice(RDTextureView.new(), texture, layer, 0))
		layer_targets.push_back(rd.framebuffer_create([layers[layer]]))
	var target := _target()
	var plain := _pipeline(_shader(VERTEX_PLAIN, FRAGMENT_PLAIN), layer_targets[0])
	var passes := []
	for sources: Array in [[VERTEX_PLAIN, FRAGMENT_SAMPLES, texture], [VERTEX_SAMPLES, FRAGMENT_PLAIN, texture], [VERTEX_SAMPLES_SLICE, FRAGMENT_PLAIN, layers[0]]]:
		var shader := _shader(sources[0], sources[1])
		passes.push_back([_pipeline(shader, target), rd.uniform_set_create([_sampled(0, sources[2])], shader, 0)])
	return func() -> void:
		for layer_target in layer_targets:
			_pass(layer_target, plain, RID())
		for sampling: Array in passes:
			_pass(target, sampling[0], sampling[1])


## Fragments read a buffer, then compute work reads it: the first wait did not cover compute.
func _make_compute_after() -> Callable:
	var target := _target()
	var buffer := rd.storage_buffer_create(VERTICES * 16)
	var result := rd.storage_buffer_create(16)
	var writer := _compute(COMPUTE_WRITES)
	var written := rd.uniform_set_create([_buffer(0, buffer)], writer[0], 0)
	var reader := _compute(COMPUTE_READS)
	var read := rd.uniform_set_create([_buffer(0, buffer), _buffer(1, result)], reader[0], 0)
	var shader := _shader(VERTEX_PLAIN, FRAGMENT_READS)
	var pipeline := _pipeline(shader, target)
	var uniforms := rd.uniform_set_create([_buffer(0, buffer)], shader, 0)
	return func() -> void:
		_dispatch(writer[1], written)
		_pass(target, pipeline, uniforms)
		_dispatch(reader[1], read)


func _pass(target: RID, pipeline: RID, uniforms: RID, vertices := RID()) -> void:
	var list := rd.draw_list_begin(target, RenderingDevice.DRAW_CLEAR_ALL, [Color.BLACK])
	rd.draw_list_bind_render_pipeline(list, pipeline)
	if uniforms.is_valid():
		rd.draw_list_bind_uniform_set(list, uniforms, 0)
	if vertices.is_valid():
		rd.draw_list_bind_vertex_array(list, vertices)
		rd.draw_list_draw(list, false, 1)
	else:
		rd.draw_list_draw(list, false, 1, VERTICES)
	rd.draw_list_end()


func _dispatch(pipeline: RID, uniforms: RID) -> void:
	var list := rd.compute_list_begin()
	rd.compute_list_bind_compute_pipeline(list, pipeline)
	rd.compute_list_bind_uniform_set(list, uniforms, 0)
	rd.compute_list_dispatch(list, 1, 1, 1)
	rd.compute_list_end()


func _texture(layers := 1) -> RID:
	var format := RDTextureFormat.new()
	format.width = SIZE
	format.height = SIZE
	format.array_layers = layers
	format.texture_type = RenderingDevice.TEXTURE_TYPE_2D_ARRAY if layers > 1 else RenderingDevice.TEXTURE_TYPE_2D
	format.format = RenderingDevice.DATA_FORMAT_R8G8B8A8_UNORM
	format.usage_bits = RenderingDevice.TEXTURE_USAGE_COLOR_ATTACHMENT_BIT | RenderingDevice.TEXTURE_USAGE_SAMPLING_BIT
	return rd.texture_create(format, RDTextureView.new())


func _target() -> RID:
	return rd.framebuffer_create([_texture()])


func _buffer(binding: int, buffer: RID) -> RDUniform:
	var uniform := RDUniform.new()
	uniform.uniform_type = RenderingDevice.UNIFORM_TYPE_STORAGE_BUFFER
	uniform.binding = binding
	uniform.add_id(buffer)
	return uniform


func _sampled(binding: int, texture: RID) -> RDUniform:
	var uniform := RDUniform.new()
	uniform.uniform_type = RenderingDevice.UNIFORM_TYPE_SAMPLER_WITH_TEXTURE
	uniform.binding = binding
	uniform.add_id(sampler)
	uniform.add_id(texture)
	return uniform


func _shader(vertex: String, fragment: String) -> RID:
	var source := RDShaderSource.new()
	source.source_vertex = "#version 450\n" + vertex
	source.source_fragment = "#version 450\n" + fragment
	return rd.shader_create_from_spirv(rd.shader_compile_spirv_from_source(source))


func _compute(code: String) -> Array[RID]:
	var source := RDShaderSource.new()
	source.source_compute = "#version 450\n" + code
	var shader := rd.shader_create_from_spirv(rd.shader_compile_spirv_from_source(source))
	return [shader, rd.compute_pipeline_create(shader)]


func _pipeline(shader: RID, target: RID, format := -1) -> RID:
	var blend := RDPipelineColorBlendState.new()
	blend.attachments = [RDPipelineColorBlendStateAttachment.new()]
	return rd.render_pipeline_create(shader, rd.framebuffer_get_format(target), format, RenderingDevice.RENDER_PRIMITIVE_TRIANGLES,
			RDPipelineRasterizationState.new(), RDPipelineMultisampleState.new(), RDPipelineDepthStencilState.new(), blend)
