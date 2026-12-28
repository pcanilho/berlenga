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

#ifdef MODE_LAMP
// An omni or spot light's map (docs/ideas/smoke-shadows-lamps.md): a stereographic picture of half the sphere around the
// lamp, on which a ball's outline is a circle everywhere.
layout(push_constant, std430) uniform Params {
	vec4 to_lamp_x; // caster local -> lamp space in metres (rows of an affine transform)
	vec4 to_lamp_y;
	vec4 to_lamp_z;
	uint stride;
	uint color_offset;
	uint base_instance;
	uint flags;
	float radius; // the mesh's radius times the caster's scale, in metres
	float density;
	float inv_range;
	float side; // -1: the half ahead of the lamp (-z), 1: the half behind
	float to_ndc; // stereographic radius -> the tile's -1..1
	float min_angle; // smaller particles are widened to this (radians), and thinned
	vec2 pad;
}
params;

layout(location = 0) out vec2 plane_interp; // on the stereographic plane
layout(location = 1) out flat vec3 centre_interp; // the particle's centre, in its radii
layout(location = 2) out flat vec2 splat_interp; // x optical depth at the centre, y radius over range
#else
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

layout(location = 0) out vec2 offset_interp; // -1..1 across the splat
layout(location = 1) out vec3 splat_interp; // x optical depth at the centre, y depth, z depth sigma
#endif

#define FLAG_HAS_RECORDS 1u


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
#ifdef MODE_LAMP
		plane_interp = vec2(0.0);
		centre_interp = vec3(0.0);
		splat_interp = vec2(0.0);
#else
		offset_interp = vec2(0.0);
		splat_interp = vec3(0.0);
#endif
		return;
	}
	vec4 p = vec4(local, 1.0);
#ifdef MODE_LAMP
	vec3 centre = vec3(dot(p, params.to_lamp_x), dot(p, params.to_lamp_y), dot(p, params.to_lamp_z));
	float dist = max(length(centre), 1e-5);
	float radius = params.radius * scale;
	float optical_depth = params.density * min(alpha, 1.0);
	if ((dist - radius) * params.inv_range > 1.0) {
		optical_depth = 0.0; // past the lamp's reach
	}
	// A particle too small for the texels is widened, with the same shadow in all.
	float widest = max(radius, dist * params.min_angle);
	optical_depth *= (radius * radius) / (widest * widest);
	radius = widest;

	float angle = acos(clamp(params.side * centre.z / dist, -1.0, 1.0)); // from the middle of this half
	float reach = asin(min(radius / dist, 1.0));
	vec2 ndc;
	if (radius * 1.42 > dist || angle + reach > 2.9) {
		ndc = corner; // the lamp is in the particle or near it, or the particle lies round the far pole: the whole tile
	} else {
		float inner = tan(0.5 * (angle - reach));
		float outer = tan(0.5 * (angle + reach));
		float across = length(centre.xy);
		vec2 towards = across > 1e-6 * dist ? centre.xy / across : vec2(0.0);
		ndc = (towards * (0.5 * (inner + outer)) + corner * (0.5 * (outer - inner))) * params.to_ndc;
	}
	plane_interp = ndc / params.to_ndc;
	centre_interp = centre / radius;
	splat_interp = vec2(optical_depth, radius * params.inv_range);
	gl_Position = optical_depth > 0.0 ? vec4(ndc, 0.5, 1.0) : vec4(2.0, 2.0, 2.0, 1.0);
#else
	vec3 uvw = vec3(dot(p, params.to_map_u), dot(p, params.to_map_v), dot(p, params.to_map_w));
	vec2 uv = uvw.xy + corner * params.radius_uv * scale;
	offset_interp = corner;
	// The particle's own depth as a Gaussian of half its radius, as across the map.
	splat_interp = vec3(params.density * min(alpha, 1.0), uvw.z, 0.5 * params.radius_depth * scale);
	gl_Position = vec4(uv * 2.0 - 1.0, 0.5, 1.0);
#endif
}

#[fragment]

#version 450

#VERSION_DEFINES

#ifdef MODE_LAMP
layout(push_constant, std430) uniform Params {
	vec4 to_lamp_x;
	vec4 to_lamp_y;
	vec4 to_lamp_z;
	uint stride;
	uint color_offset;
	uint base_instance;
	uint flags;
	float radius;
	float density;
	float inv_range;
	float side;
	float to_ndc;
	float min_angle;
	vec2 pad;
}
params;

layout(location = 0) in vec2 plane_interp;
layout(location = 1) in flat vec3 centre_interp;
layout(location = 2) in flat vec2 splat_interp;
#else
layout(location = 0) in vec2 offset_interp;
layout(location = 1) in vec3 splat_interp;
#endif

layout(location = 0) out vec4 out_a;
#ifdef MODE_FOURIER
layout(location = 1) out vec4 out_b;
#endif

#define M_PI 3.14159265359

void main() {
#ifdef MODE_LAMP
	// This texel's ray from the lamp, back off the stereographic plane, and how near it passes the particle's centre: the
	// same Gaussian as the sun's splat, exact on both halves, so they meet without a seam.
	float k = 2.0 / (1.0 + dot(plane_interp, plane_interp));
	vec3 ray = vec3(plane_interp * k, params.side * (k - 1.0));
	float along = dot(centre_interp, ray);
	float d2 = dot(centre_interp, centre_interp) - along * along;
	if (d2 > 1.0 || along < -1.0) {
		discard;
	}
	// Down to nothing at the particle's edge (exp(-2) of it is left there): near a lamp that edge is wide on the map, and a
	// step shows. With the lamp inside the particle, only the smoke on this ray's side of it.
	float t = splat_interp.x * (exp(-2.0 * d2) - 0.135335) * 1.156518 * smoothstep(-1.0, 1.0, along);
	float z = max(along, 0.0) * splat_interp.y;
	float sigma = 0.5 * splat_interp.y;
#else
	float d2 = dot(offset_interp, offset_interp);
	if (d2 > 1.0) {
		discard;
	}
	// A Gaussian of sigma half the radius across the splat.
	float t = splat_interp.x * exp(-2.0 * d2);
	float z = splat_interp.y;
	float sigma = splat_interp.z;
#endif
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
	float front = clamp(1.0 - (z - sigma), 0.0, 1.0);
#ifdef MODE_LAMP
	front *= min(4.0 * (1.0 - d2), 1.0) * smoothstep(-1.0, 0.0, along); // no step at the edge here either
#endif
	out_a = vec4(t, t * z, 0.0, front);
#endif
}
