#[vertex]

#version 450

#VERSION_DEFINES

// Splats particle smoke into the transmittance (smoke) shadow map of a directional light
// (docs/ideas/smoke-shadows-six-way.md; RendererRD::SmokeShadow). Each instance of a particles, MultiMesh or mesh
// caster is a Gaussian of its world size: one quad, additive, no sorting.

layout(set = 0, binding = 0, std430) restrict readonly buffer Instances {
	float data[];
}
instances;

layout(push_constant, std430) uniform Params {
	vec4 to_map_u; // caster local -> map u, v, depth (rows of an affine transform)
	vec4 to_map_v;
	vec4 to_map_w;
	uint stride; // floats per instance record
	uint color_offset; // floats to the instance colour, 0xFFFFFFFF without one
	uint base_instance;
	uint flags;
	float radius_uv; // the mesh's radius times the caster's scale, in map u (and v) units
	float radius_depth; // the same in depth units
	float density; // peak optical depth of a fully opaque particle
	float pad;
}
params;

#define FLAG_HAS_RECORDS 1u

layout(location = 0) out vec2 offset_interp; // -1..1 across the splat
layout(location = 1) out vec3 splat_interp; // x optical depth at the centre, y depth, z depth sigma

void main() {
	vec2 corners[6] = vec2[](vec2(-1.0, -1.0), vec2(1.0, -1.0), vec2(1.0, 1.0), vec2(-1.0, -1.0), vec2(1.0, 1.0), vec2(-1.0, 1.0));
	vec2 corner = corners[gl_VertexIndex % 6];

	vec3 local = vec3(0.0);
	float scale = 1.0;
	float alpha = 1.0;
	if (bool(params.flags & FLAG_HAS_RECORDS)) {
		uint base = (params.base_instance + uint(gl_InstanceIndex)) * params.stride;
		// Rows of the record's 3x4 transform (as particles_copy.glsl and MultiMesh write it).
		vec4 r0 = vec4(instances.data[base + 0], instances.data[base + 1], instances.data[base + 2], instances.data[base + 3]);
		vec4 r1 = vec4(instances.data[base + 4], instances.data[base + 5], instances.data[base + 6], instances.data[base + 7]);
		vec4 r2 = vec4(instances.data[base + 8], instances.data[base + 9], instances.data[base + 10], instances.data[base + 11]);
		local = vec3(r0.w, r1.w, r2.w);
		scale = (length(vec3(r0.x, r1.x, r2.x)) + length(vec3(r0.y, r1.y, r2.y)) + length(vec3(r0.z, r1.z, r2.z))) * (1.0 / 3.0);
		if (params.color_offset != 0xFFFFFFFFu) {
			alpha = instances.data[base + params.color_offset + 3];
		}
	}
	// Dead particles are written with no scale at infinity (particles_copy.glsl).
	if (!(scale > 0.0) || !(alpha > 0.0) || any(isinf(local)) || any(isnan(local))) {
		gl_Position = vec4(2.0, 2.0, 2.0, 1.0); // outside the clip volume
		offset_interp = vec2(0.0);
		splat_interp = vec3(0.0);
		return;
	}
	vec4 p = vec4(local, 1.0);
	vec3 uvw = vec3(dot(p, params.to_map_u), dot(p, params.to_map_v), dot(p, params.to_map_w));
	vec2 uv = uvw.xy + corner * params.radius_uv * scale;
	offset_interp = corner;
	// The particle's own depth as a Gaussian of half its radius, as across the map.
	splat_interp = vec3(params.density * min(alpha, 1.0), uvw.z, 0.5 * params.radius_depth * scale);
	gl_Position = vec4(uv * 2.0 - 1.0, 0.5, 1.0);
}

#[fragment]

#version 450

#VERSION_DEFINES

layout(location = 0) in vec2 offset_interp;
layout(location = 1) in vec3 splat_interp;

layout(location = 0) out vec4 out_a;
#ifdef MODE_FOURIER
layout(location = 1) out vec4 out_b;
#endif

#define M_PI 3.14159265359

void main() {
	float d2 = dot(offset_interp, offset_interp);
	if (d2 > 1.0) {
		discard;
	}
	// A Gaussian of sigma half the radius across the splat.
	float t = splat_interp.x * exp(-2.0 * d2);
	float z = splat_interp.y;
	float sigma = splat_interp.z;
#ifdef MODE_FOURIER
	// The depth Gaussian damps the k-th Fourier term by exp(-2 pi^2 k^2 sigma^2).
	vec3 k = vec3(1.0, 2.0, 3.0);
	vec3 damp = exp(-2.0 * M_PI * M_PI * k * k * sigma * sigma);
	vec3 phase = 2.0 * M_PI * k * z;
	vec3 c = t * damp * cos(phase);
	vec3 s = t * damp * sin(phase);
	out_a = vec4(t, c.x, s.x, c.y);
	out_b = vec4(s.y, c.z, s.z, 0.0);
#else
	// Added: optical depth and depth weighted by it. MAX blended: 1 - the front depth, one deviation before the particle's
	// centre (the least error against the exact sum of the Gaussians, docs/ideas/smoke-shadows-six-way.md).
	out_a = vec4(t, t * z, 0.0, clamp(1.0 - (z - sigma), 0.0, 1.0));
#endif
}
