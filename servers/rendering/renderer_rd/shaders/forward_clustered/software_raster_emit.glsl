#[vertex]

#version 450

#VERSION_DEFINES

void main() {
	vec2 corner = vec2(float((gl_VertexIndex << 1) & 2), float(gl_VertexIndex & 2));
	gl_Position = vec4(corner * 2.0 - 1.0, 0.0, 1.0);
}

#[fragment]

#version 450

#VERSION_DEFINES

// Software rasterizer (docs/ideas/software-raster.md, software_raster.glsl): one full-screen triangle writes the pixels
// the compute rasterizer won into the prepass's depth and triangle IDs, as the hardware draw would have (x: 1 + the
// instance data index, the triangle's low byte on top; y: the surface's triangle, bit 30 marking it software, so the
// normal-roughness resolve fills those pixels' normals). Other pixels keep what the hardware prepass wrote.

#extension GL_EXT_shader_explicit_arithmetic_types_int64 : require

layout(set = 0, binding = 0, std430) restrict readonly buffer VisBuffer64 {
	uint64_t data[];
}
vis_buffer;

layout(set = 0, binding = 1, std430) restrict readonly buffer SoftwareRasterList {
	uint header[4];
	uvec4 entries[];
}
sw_list;

#define SOFTWARE_RASTER_JOB_UINTS 16
layout(set = 0, binding = 2, std430) restrict readonly buffer SoftwareRasterJobs {
	uint data[];
}
sw_jobs;

layout(push_constant, std430) uniform Params {
	ivec2 size;
	uint pad0;
	uint pad1;
}
params;

layout(location = 0) out uvec2 visibility_id_output;

void main() {
	ivec2 p = ivec2(gl_FragCoord.xy);
	if (any(greaterThanEqual(p, params.size))) {
		discard; // past the drawn part (dynamic resolution; the draw list's region already stops it)
	}
	uint64_t v = vis_buffer.data[p.y * params.size.x + p.x];
	uint low = uint(v & 0xFFFFFFFFul);
	if (low == 0u) {
		discard; // the hardware prepass's pixel
	}
	uint slot = (low >> 7u) - 1u;
	uvec4 entry = sw_list.entries[slot];
	uint element = sw_jobs.data[entry.x * SOFTWARE_RASTER_JOB_UINTS + 7u];
	uint primitive = entry.y / 3u + (low & 127u);
	gl_FragDepth = uintBitsToFloat(uint(v >> 32u));
	visibility_id_output = uvec2((element + 1u) | ((primitive & 0xFFu) << 24u), (primitive & 0x3FFFFFFFu) | 0x40000000u);
}
