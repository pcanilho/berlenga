# A compositor effect that works on the part of the buffers a frame is drawn in (dynamic resolution): it darkens the
# picture towards its corners and draws a line where the depth jumps, so it reads the depth buffer by pixel and by the
# view's UV, and draws over the colour buffer. See CompositorEffect.supports_dynamic_resolution.
extends CompositorEffect

const VERTEX := """#version 450
void main() {
	vec2 p = vec2((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2);
	gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
"""
const FRAGMENT := """#version 450
layout(push_constant, std430) uniform Params {
	vec2 part; // the render size: what this frame drew, from the top left
	vec2 whole; // the internal size: the buffers' own
} p;
layout(set = 0, binding = 0) uniform sampler2D depth_tex;
layout(location = 0) out vec4 frag;
float depth_at(vec2 uv) { // uv: 0 to 1 over the view
	return texture(depth_tex, min(uv * p.part, p.part - 0.5) / p.whole).r;
}
void main() {
	vec2 uv = gl_FragCoord.xy / p.part;
	vec2 texel = 1.0 / p.part;
	float here = texelFetch(depth_tex, ivec2(gl_FragCoord.xy), 0).r;
	float jump = abs(depth_at(uv + vec2(texel.x, 0.0)) - here) + abs(depth_at(uv + vec2(0.0, texel.y)) - here);
	float corner = smoothstep(0.4, 0.75, length(uv - 0.5));
	frag = vec4(vec3(0.6, 0.1, 0.4) * corner, max(corner, step(0.004, jump)));
}
"""

var _shader: RID
var _pipelines := {}
var _sampler: RID

func _init() -> void:
	effect_callback_type = EFFECT_CALLBACK_TYPE_POST_TRANSPARENT
	access_resolved_color = true
	access_resolved_depth = true

func _notification(what: int) -> void:
	if what == NOTIFICATION_PREDELETE:
		var rd := RenderingServer.get_rendering_device()
		for rid: RID in [_shader, _sampler]: # (the pipelines go with their shader)
			if rd and rid.is_valid():
				rd.free_rid(rid)

func _render_callback(_type: int, render_data: RenderData) -> void:
	var rd := RenderingServer.get_rendering_device()
	var buffers: RenderSceneBuffersRD = render_data.get_render_scene_buffers()
	if not _shader.is_valid():
		var source := RDShaderSource.new()
		source.source_vertex = VERTEX
		source.source_fragment = FRAGMENT
		_shader = rd.shader_create_from_spirv(rd.shader_compile_spirv_from_source(source))
		_sampler = rd.sampler_create(RDSamplerState.new())
	var part := buffers.get_render_size()
	var whole := buffers.get_internal_size()
	var framebuffer := FramebufferCacheRD.get_cache_multipass([buffers.get_color_layer(0)], [], 1)
	var format := rd.framebuffer_get_format(framebuffer)
	if not _pipelines.has(format):
		var blend := RDPipelineColorBlendState.new()
		var attachment := RDPipelineColorBlendStateAttachment.new()
		attachment.set_as_mix()
		blend.attachments = [attachment]
		_pipelines[format] = rd.render_pipeline_create(_shader, format, RenderingDevice.INVALID_ID, RenderingDevice.RENDER_PRIMITIVE_TRIANGLES,
				RDPipelineRasterizationState.new(), RDPipelineMultisampleState.new(), RDPipelineDepthStencilState.new(), blend)
	var depth := RDUniform.new()
	depth.uniform_type = RenderingDevice.UNIFORM_TYPE_SAMPLER_WITH_TEXTURE
	depth.binding = 0
	depth.add_id(_sampler)
	depth.add_id(buffers.get_depth_layer(0))
	var list := rd.draw_list_begin(framebuffer, RenderingDevice.DRAW_DEFAULT_ALL, PackedColorArray(), 1.0, 0, Rect2(Vector2.ZERO, part))
	rd.draw_list_bind_render_pipeline(list, _pipelines[format])
	rd.draw_list_bind_uniform_set(list, UniformSetCacheRD.get_cache(_shader, 0, [depth]), 0)
	var push := PackedFloat32Array([part.x, part.y, whole.x, whole.y]).to_byte_array()
	rd.draw_list_set_push_constant(list, push, push.size())
	rd.draw_list_draw(list, false, 1, 3)
	rd.draw_list_end()
