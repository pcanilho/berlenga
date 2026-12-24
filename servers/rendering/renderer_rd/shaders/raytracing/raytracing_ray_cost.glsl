#[compute]

#version 460

#VERSION_DEFINES

#extension GL_EXT_ray_query : require
#extension GL_EXT_samplerless_texture_functions : require

// BERLENGA_PT_RAY_COST (environment, read at startup), a measuring aid: what the frame's rays cost with almost no shader
// work, so the acceleration structures' share of the path tracer's time can be told from its shaders' (docs/ideas/
// pt-ray-cost.md). Every pixel traces the path tracer's set of rays through the same top level structure with the same
// masks: the camera's ray, then at each hit one ray to the sun, one to the sky and one bounce. Every surface is opaque.
// The hit's facing comes from the ray, not the mesh (nothing is fetched), so bounces scatter as widely as the real ones
// but not to the same places. Nothing is drawn.

layout(local_size_x = 8, local_size_y = 4, local_size_z = 1) in;

layout(set = 0, binding = 0) uniform accelerationStructureEXT tlas;

#define STATS_STRIDE 8u // rays, hits, hits nearer than 0.1 m, 1 m and 10 m, triangles met / 16, spare x2
layout(set = 0, binding = 1, std430) restrict buffer Stats {
	uint stats[]; // [set of rays * 4 kinds of ray * STATS_STRIDE], one pixel in 64
};

// The path tracer's picture, bound so that this waits for the trace to end: nothing overlaps what is timed.
layout(set = 0, binding = 2) uniform texture2D traced;

layout(push_constant, std430) uniform Params {
	vec4 origin; // w: 1 for an orthogonal camera
	vec4 corner; // the direction (or offset) of the frame's first pixel corner, w: the sun's angular radius
	vec4 step_x; // per pixel, w: near distance
	vec4 step_y; // per pixel
	vec4 sun; // towards it, w: 1 if there is one
	uvec2 size;
	uint rays; // RAYS_*
	uint frame;
	uint mask_camera;
	uint mask_bounce;
	uint mask_shadow;
	uint count; // 1: also count the triangles each sampled ray would meet on its whole way
}
params;

#define RAYS_CAMERA 0u
#define RAYS_CAMERA_SUN 1u
#define RAYS_CAMERA_SKY 2u
#define RAYS_BOUNCE 3u
#define RAYS_BOUNCE_LIGHT 4u
#define RAYS_ALL 5u // two bounces, each with its sun and sky rays

#define KIND_CAMERA 0u
#define KIND_SUN 1u
#define KIND_SKY 2u
#define KIND_BOUNCE 3u

#define T_FAR 10000.0

uint rng;

float rand() {
	rng = rng * 747796405u + 2891336453u;
	uint w = ((rng >> ((rng >> 28u) + 4u)) ^ rng) * 277803737u;
	return float((w >> 22u) ^ w) * (1.0 / 4294967296.0);
}

vec3 rand_sphere() {
	float z = rand() * 2.0 - 1.0;
	float a = rand() * 6.2831853;
	float r = sqrt(max(1.0 - z * z, 0.0));
	return vec3(r * cos(a), r * sin(a), z);
}

bool sampled;

void note(uint p_kind, float p_t, vec3 p_origin, vec3 p_dir, uint p_flags, uint p_mask) {
	uint o = (params.rays * 4u + p_kind) * STATS_STRIDE;
	atomicAdd(stats[o], 1u);
	if (p_t > 0.0) {
		atomicAdd(stats[o + 1u], 1u);
		if (p_t < 0.1) {
			atomicAdd(stats[o + 2u], 1u);
		}
		if (p_t < 1.0) {
			atomicAdd(stats[o + 3u], 1u);
		}
		if (p_t < 10.0) {
			atomicAdd(stats[o + 4u], 1u);
		}
	}
	if (params.count != 0u) {
		rayQueryEXT q;
		rayQueryInitializeEXT(q, tlas, (p_flags & gl_RayFlagsCullBackFacingTrianglesEXT) | gl_RayFlagsNoOpaqueEXT, p_mask, p_origin, 0.001, p_dir, T_FAR);
		uint met = 0u;
		while (rayQueryProceedEXT(q)) {
			met++;
		}
		atomicAdd(stats[o + 5u], met);
	}
}

// The distance to the nearest surface, or to any if p_any; -1 where there is none.
float trace(uint p_kind, vec3 p_origin, vec3 p_dir, uint p_mask, bool p_any) {
	uint flags = gl_RayFlagsOpaqueEXT | (p_any ? gl_RayFlagsTerminateOnFirstHitEXT : gl_RayFlagsNoneEXT) |
			(p_kind == KIND_SUN ? gl_RayFlagsNoneEXT : gl_RayFlagsCullBackFacingTrianglesEXT);
	rayQueryEXT q;
	rayQueryInitializeEXT(q, tlas, flags, p_mask, p_origin, 0.001, p_dir, T_FAR);
	while (rayQueryProceedEXT(q)) {
	}
	float t = rayQueryGetIntersectionTypeEXT(q, true) != gl_RayQueryCommittedIntersectionNoneEXT ? rayQueryGetIntersectionTEXT(q, true) : -1.0;
	if (sampled) {
		note(p_kind, t, p_origin, p_dir, flags, p_mask);
	}
	return t;
}

void main() {
	uvec2 pixel = gl_GlobalInvocationID.xy;
	if (any(greaterThanEqual(pixel, params.size))) {
		return;
	}
	sampled = ((pixel.x | pixel.y) & 7u) == 0u;
	rng = pixel.x * 1973u + pixel.y * 9277u + params.frame * 26699u + 1u;

	vec3 at = params.corner.xyz + params.step_x.xyz * (float(pixel.x) + rand()) + params.step_y.xyz * (float(pixel.y) + rand());
	bool ortho = params.origin.w > 0.5;
	vec3 origin = params.origin.xyz + (ortho ? at : vec3(0.0));
	vec3 dir = ortho ? normalize(cross(params.step_x.xyz, -params.step_y.xyz)) : normalize(at);
	if (ortho) {
		dir = -dir;
	}

	float t = trace(KIND_CAMERA, origin, dir, params.mask_camera, false);
	float sum = t;
	uint bounces = params.rays >= RAYS_ALL ? 2u : (params.rays >= RAYS_BOUNCE ? 1u : 0u);
	for (uint vertex = 0u; vertex <= bounces && t > 0.0; vertex++) {
		vec3 hit = origin + dir * t - dir * max(t * 1e-4, 1e-3);
		bool lit = vertex == 0u ? true : params.rays >= RAYS_BOUNCE_LIGHT;
		if (lit && params.rays >= RAYS_CAMERA_SUN && params.sun.w > 0.5) {
			sum += trace(KIND_SUN, hit, normalize(params.sun.xyz + rand_sphere() * params.corner.w), params.mask_shadow, true);
		}
		if (lit && params.rays >= RAYS_CAMERA_SKY) {
			vec3 up = rand_sphere();
			up.y = abs(up.y);
			sum += trace(KIND_SKY, hit, up, params.mask_bounce, true);
		}
		if (vertex == bounces) {
			break;
		}
		// About a facing half towards the ray and half up: a leaf's or a blade's as often as the ground's.
		vec3 facing = normalize(-dir + vec3(0.0, 0.5, 0.0));
		dir = normalize(facing + rand_sphere() * 0.999);
		origin = hit;
		t = trace(KIND_BOUNCE, origin, dir, params.mask_bounce, false);
		sum += t;
	}
	// Never true: keeps the rays from being dropped as unused.
	if (sum == -12345.5) {
		atomicAdd(stats[6], uint(texelFetch(traced, ivec2(pixel), 0).r));
	}
}
