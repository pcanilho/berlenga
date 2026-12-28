#[vertex]

#version 450

#VERSION_DEFINES

// The pixels the depth prepass marked in the stencil as thin casters' (render_mode thin_shadow_caster), into a texture the
// screen-space sun shadows read. The stencil test keeps the other pixels out.

void main() {
	vec2 corner = vec2(float((gl_VertexIndex << 1) & 2), float(gl_VertexIndex & 2));
	gl_Position = vec4(corner * 2.0 - 1.0, 0.0, 1.0);
}

#[fragment]

#version 450

#VERSION_DEFINES

#ifdef MODE_MASK
layout(location = 0) out float mask_output;
#endif

void main() {
#ifdef MODE_MASK
	mask_output = 1.0;
#endif
}
