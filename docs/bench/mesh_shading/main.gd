# RenderingDevice mesh shading check (docs/ideas/raster-mesh-shader-clusters.md, step 1): a task shader keeps the even
# cells of an 8 x 8 grid and launches one mesh workgroup per kept cell, which emits its quad; the vertex path draws
# the same quads. Prints MESH_TEST ... differing=0 when the two images match. Runs on lavapipe.
extends Node3D
const N := 8
var rd: RenderingDevice

func _shader(src: RDShaderSource) -> RID:
	var spirv := rd.shader_compile_spirv_from_source(src)
	for st in [RenderingDevice.SHADER_STAGE_VERTEX, RenderingDevice.SHADER_STAGE_FRAGMENT, RenderingDevice.SHADER_STAGE_TASK, RenderingDevice.SHADER_STAGE_MESH]:
		var e := spirv.get_stage_compile_error(st)
		if e != "":
			print("COMPILE ERROR stage ", st, ": ", e)
	return rd.shader_create_from_spirv(spirv)

func _draw(shader: RID, mesh: bool) -> PackedByteArray:
	var fmt := RDTextureFormat.new()
	fmt.width = 64
	fmt.height = 64
	fmt.format = RenderingDevice.DATA_FORMAT_R8G8B8A8_UNORM
	fmt.usage_bits = RenderingDevice.TEXTURE_USAGE_COLOR_ATTACHMENT_BIT | RenderingDevice.TEXTURE_USAGE_CAN_COPY_FROM_BIT
	var tex := rd.texture_create(fmt, RDTextureView.new())
	var fb := rd.framebuffer_create([tex])
	var pipe := rd.render_pipeline_create(shader, rd.framebuffer_get_format(fb), -1, RenderingDevice.RENDER_PRIMITIVE_TRIANGLES, RDPipelineRasterizationState.new(), RDPipelineMultisampleState.new(), RDPipelineDepthStencilState.new(), _blend())
	var dl := rd.draw_list_begin(fb, RenderingDevice.DRAW_CLEAR_COLOR_0, [Color(0, 0, 0, 1)])
	rd.draw_list_bind_render_pipeline(dl, pipe)
	if mesh:
		rd.draw_list_draw_mesh_tasks(dl, 1)
	else:
		rd.draw_list_draw(dl, false, 1, N * N * 6)
	rd.draw_list_end()
	rd.submit()
	rd.sync()
	return rd.texture_get_data(tex, 0)

func _blend() -> RDPipelineColorBlendState:
	var b := RDPipelineColorBlendState.new()
	b.attachments = [RDPipelineColorBlendStateAttachment.new()]
	return b

func _ready():
	rd = RenderingServer.create_local_rendering_device()
	print("MESH_SHADING supported=", rd.is_mesh_shading_supported())
	var frag := "#version 450\nlayout(location=0) in vec3 c;\nlayout(location=0) out vec4 o;\nvoid main(){ o = vec4(c, 1.0); }\n"
	var cell := "vec2 corner(uint cell, uint k){ vec2 base = vec2(cell %% %d, cell / %d) / %d.0 * 2.0 - 1.0; vec2 off[6] = vec2[](vec2(0,0),vec2(1,0),vec2(1,1),vec2(0,0),vec2(1,1),vec2(0,1)); return base + off[k] * (1.6 / %d.0); }\nvec3 colour(uint cell){ return vec3(float(cell %% 8u) / 7.0, float(cell / 8u) / 7.0, 0.5); }\n" % [N, N, N, N]
	var vs := RDShaderSource.new()
	vs.source_vertex = "#version 450\nlayout(location=0) out vec3 c;\n" + cell + "void main(){ uint cell = gl_VertexIndex / 6; if ((cell & 1u) != 0u) { gl_Position = vec4(2.0, 2.0, 2.0, 1.0); c = vec3(0); return; } gl_Position = vec4(corner(cell, gl_VertexIndex % 6), 0.0, 1.0); c = colour(cell); }\n"
	vs.source_fragment = frag
	var ms := RDShaderSource.new()
	ms.source_task = "#version 450\n#extension GL_EXT_mesh_shader : require\nlayout(local_size_x = 64) in;\nstruct P { uint cells[64]; };\ntaskPayloadSharedEXT P p;\nshared uint count;\nvoid main(){ if (gl_LocalInvocationIndex == 0u) count = 0u; barrier(); uint cell = gl_LocalInvocationIndex; if ((cell & 1u) == 0u) { uint i = atomicAdd(count, 1u); p.cells[i] = cell; } barrier(); EmitMeshTasksEXT(count, 1, 1); }\n"
	ms.source_mesh = "#version 450\n#extension GL_EXT_mesh_shader : require\nlayout(local_size_x = 1) in;\nlayout(triangles, max_vertices = 4, max_primitives = 2) out;\nlayout(location=0) out vec3 c[];\nstruct P { uint cells[64]; };\ntaskPayloadSharedEXT P p;\n" + cell + "void main(){ uint cell = p.cells[gl_WorkGroupID.x]; SetMeshOutputsEXT(4, 2); gl_MeshVerticesEXT[0].gl_Position = vec4(corner(cell,0),0,1); gl_MeshVerticesEXT[1].gl_Position = vec4(corner(cell,1),0,1); gl_MeshVerticesEXT[2].gl_Position = vec4(corner(cell,2),0,1); gl_MeshVerticesEXT[3].gl_Position = vec4(corner(cell,5),0,1); for (int k = 0; k < 4; k++) c[k] = colour(cell); gl_PrimitiveTriangleIndicesEXT[0] = uvec3(0,1,2); gl_PrimitiveTriangleIndicesEXT[1] = uvec3(0,2,3); }\n"
	ms.source_fragment = frag
	var a := _draw(_shader(vs), false)
	var b := _draw(_shader(ms), true)
	var diff := 0
	var lit := 0
	for i in range(0, a.size(), 4):
		if a[i] != b[i] or a[i + 1] != b[i + 1] or a[i + 2] != b[i + 2]:
			diff += 1
		if b[i + 2] > 0:
			lit += 1
	print("MESH_TEST pixels=", a.size() / 4, " lit=", lit, " differing=", diff)
	get_tree().quit()
