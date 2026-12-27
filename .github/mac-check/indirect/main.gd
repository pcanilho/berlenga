extends Node
# One kind of indirect call an own process, 400 frames: case=NAME. Words in the name switch parts on (see _words).
#   direct | indirect   the draw         cpu | gpu  who writes the commands (gpu: a compute pass of the same frame)
#   depth               no colour target gathered   32 bit indices written by a compute pass, else 16 bit from the CPU
#   zero                no instances     two        a second draw with another index buffer and no instances
#   dispatch            a compute pass with indirect workgroups, dispatch0: none of them
var rd: RenderingDevice
var words: PackedStringArray
var frame := 0
var o := {}
func on(w: String) -> bool: return words.has(w)
func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		if a.begins_with("case="): words = a.substr(5).split("_")
	rd = RenderingServer.get_rendering_device()
	RenderingServer.call_on_render_thread(_make)
func _process(_d: float) -> void:
	frame += 1
	if frame == 400:
		RenderingServer.call_on_render_thread(_check)
	elif frame > 402:
		get_tree().quit()
	elif frame < 400:
		RenderingServer.call_on_render_thread(_frame)
func _shader(src: Dictionary) -> RID:
	var s := RDShaderSource.new()
	for k in src: s.set_stage_source(k, "#version 450\n" + src[k])
	var spirv := rd.shader_compile_spirv_from_source(s)
	for k in src:
		var e := spirv.get_stage_compile_error(k)
		if e != "": print("SHADER ", e)
	return rd.shader_create_from_spirv(spirv)
func _uniform(b: int, r: RID) -> RDUniform:
	var u := RDUniform.new()
	u.uniform_type = RenderingDevice.UNIFORM_TYPE_STORAGE_BUFFER; u.binding = b; u.add_id(r)
	return u
func _make() -> void:
	var C := RenderingDevice.SHADER_STAGE_COMPUTE
	# The commands, laid out as the cluster compaction's: draw (5), whole (5), workgroups (3).
	var inst := 0 if on("zero") else 1
	var w := PackedInt32Array([6, inst, 0, 0, 0, 6, 0, 0, 0, 0, 0 if on("dispatch0") else 1, 1, 1])
	o.words = w.to_byte_array()
	o.commands = rd.storage_buffer_create(52, o.words, RenderingDevice.STORAGE_BUFFER_USAGE_DISPATCH_INDIRECT)
	o.fill = _shader({C: "layout(local_size_x=1) in; layout(set=0,binding=0,std430) restrict buffer B { uint d[]; } b; void main() { uint v[13] = uint[](6u,%du,0u,0u,0u,6u,0u,0u,0u,0u,%du,1u,1u); for (int i = 0; i < 13; i++) b.d[i] = v[i]; }" % [inst, w[10]]})
	o.fill_pipe = rd.compute_pipeline_create(o.fill)
	o.fill_set = rd.uniform_set_create([_uniform(0, o.commands)], o.fill, 0)
	o.gathered = rd.index_buffer_create(1 << 20, RenderingDevice.INDEX_BUFFER_FORMAT_UINT32, PackedByteArray(), false, RenderingDevice.BUFFER_CREATION_AS_STORAGE_BIT)
	o.gathered_array = rd.index_array_create(o.gathered, 0, 1 << 20)
	o.gather = _shader({C: "layout(local_size_x=6) in; layout(set=0,binding=0,std430) restrict writeonly buffer B { uint d[]; } b; void main() { uint q[6] = uint[](0u,1u,2u,2u,1u,3u); b.d[gl_LocalInvocationID.x] = q[gl_LocalInvocationID.x]; }"})
	o.gather_pipe = rd.compute_pipeline_create(o.gather)
	o.gather_set = rd.uniform_set_create([_uniform(0, o.gathered)], o.gather, 0)
	var idx := PackedByteArray(); idx.resize(12)
	var q := [0, 1, 2, 2, 1, 3]
	for i in 6: idx.encode_u16(i * 2, q[i])
	o.whole = rd.index_buffer_create(6, RenderingDevice.INDEX_BUFFER_FORMAT_UINT16, idx)
	o.whole_array = rd.index_array_create(o.whole, 0, 6)
	var pos := PackedFloat32Array([-0.5, -0.5, 0.5, 0.5, -0.5, 0.5, -0.5, 0.5, 0.5, 0.5, 0.5, 0.5]).to_byte_array()
	var vb := rd.vertex_buffer_create(pos.size(), pos)
	var at := RDVertexAttribute.new()
	at.format = RenderingDevice.DATA_FORMAT_R32G32B32_SFLOAT; at.stride = 12
	var vf := rd.vertex_format_create([at])
	o.va = rd.vertex_array_create(4, vf, [vb])
	var tf := RDTextureFormat.new()
	tf.width = 64; tf.height = 64
	tf.format = RenderingDevice.DATA_FORMAT_D32_SFLOAT if on("depth") else RenderingDevice.DATA_FORMAT_R8G8B8A8_UNORM
	tf.usage_bits = (RenderingDevice.TEXTURE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT if on("depth") else RenderingDevice.TEXTURE_USAGE_COLOR_ATTACHMENT_BIT) | RenderingDevice.TEXTURE_USAGE_CAN_COPY_FROM_BIT
	o.tex = rd.texture_create(tf, RDTextureView.new())
	o.fb = rd.framebuffer_create([o.tex])
	var fs := "void main() {}" if on("depth") else "layout(location=0) out vec4 c; void main() { c = vec4(1.0); }"
	o.draw = _shader({RenderingDevice.SHADER_STAGE_VERTEX: _vertex(), RenderingDevice.SHADER_STAGE_FRAGMENT: fs})
	if on("ssbo") or on("all"):
		var zero := PackedByteArray(); zero.resize(256)
		o.data = rd.storage_buffer_create(256, zero)
		o.draw_set = rd.uniform_set_create([_uniform(0, o.data)], o.draw, 0)
	var ds := RDPipelineDepthStencilState.new()
	var bl := RDPipelineColorBlendState.new()
	if on("depth"):
		ds.enable_depth_test = true; ds.enable_depth_write = true; ds.depth_compare_operator = RenderingDevice.COMPARE_OP_ALWAYS
	else:
		bl.attachments.push_back(RDPipelineColorBlendStateAttachment.new())
	o.pipe = rd.render_pipeline_create(o.draw, rd.framebuffer_get_format(o.fb), vf, RenderingDevice.RENDER_PRIMITIVE_TRIANGLES, RDPipelineRasterizationState.new(), RDPipelineMultisampleState.new(), ds, bl)
# What the vertex stage reads: inst gl_InstanceIndex, vert gl_VertexIndex, push a push constant, ssbo a storage buffer, all of them.
func _vertex() -> String:
	var head := "layout(location=0) in vec3 p;"
	var body := "vec3 q = p;"
	if on("push") or on("all"): head += "layout(push_constant) uniform P { vec4 v; } pc;"; body += " q += pc.v.xyz;"
	if on("inst") or on("all"): body += " q.x += float(gl_InstanceIndex);"
	if on("vert") or on("all"): body += " q.y += gl_VertexIndex > 100 ? 1.0 : 0.0;"
	if on("ssbo") or on("all"): head += "layout(set=0,binding=0,std430) restrict readonly buffer S { vec4 d[]; } s;"; body += " q += s.d[%s].xyz;" % ("gl_InstanceIndex" if on("all") else "0")
	return head + " void main() { " + body + " gl_Position = vec4(q, 1.0); }"
func _run(pipe: RID, s: RID, indirect: bool) -> void:
	var l := rd.compute_list_begin()
	rd.compute_list_bind_compute_pipeline(l, pipe)
	rd.compute_list_bind_uniform_set(l, s, 0)
	if indirect: rd.compute_list_dispatch_indirect(l, o.commands, 40)
	else: rd.compute_list_dispatch(l, 1, 1, 1)
	rd.compute_list_end()
func _frame() -> void:
	if not o.has("pipe"): return
	if on("cpu"): rd.buffer_update(o.commands, 0, 52, o.words)
	if on("gpu"): _run(o.fill_pipe, o.fill_set, false)
	if on("gathered") or on("dispatch") or on("dispatch0"): _run(o.gather_pipe, o.gather_set, on("dispatch") or on("dispatch0"))
	if not on("direct") and not on("indirect"): return
	var l := rd.draw_list_begin(o.fb, RenderingDevice.DRAW_CLEAR_ALL, [Color(0, 0, 0, 1)], 0.0)
	rd.draw_list_bind_render_pipeline(l, o.pipe)
	rd.draw_list_bind_vertex_array(l, o.va)
	rd.draw_list_bind_index_array(l, o.gathered_array if on("gathered") else o.whole_array)
	if o.has("draw_set"): rd.draw_list_bind_uniform_set(l, o.draw_set, 0)
	if on("push") or on("all"):
		var zero := PackedByteArray(); zero.resize(16)
		rd.draw_list_set_push_constant(l, zero, 16)
	if on("direct"): rd.draw_list_draw(l, true, 1)
	else: rd.draw_list_draw_indirect(l, true, o.commands, 0, 1, 0)
	if on("two"):
		rd.draw_list_bind_index_array(l, o.whole_array)
		rd.draw_list_draw_indirect(l, true, o.commands, 20, 1, 0)
	rd.draw_list_end()
func _check() -> void:
	var d := rd.texture_get_data(o.tex, 0)
	print("CASE ", "_".join(words), " done, middle ", d[(32 * 64 + 32) * 4 + 3], " ", d[(32 * 64 + 32) * 4 + 2], " corner ", d[2])
