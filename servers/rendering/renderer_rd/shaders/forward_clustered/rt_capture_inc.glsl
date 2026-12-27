// Path tracer vertex capture: stores the final vertex() output of every point into the capture arena,
// in the deformed-mesh layout the ray tracing hit shaders decode (float3 positions, then packed TBN).

// Mirrors RTVertexCapture::DrawParams.
struct RTCaptureDraw {
	vec4 view_to_local[3];
	uint position_offset; // In uints.
	uint tbn_offset; // In uints.
	uint vertex_count;
	uint flags;
	vec3 dead_position; // In capture space.
	uint kept_offset; // In uints; written with RT_CAPTURE_FLAG_KEEP.
	uint rest_position_offset; // In uints; written with RT_CAPTURE_FLAG_REST.
	uint rest_tbn_offset; // In uints.
	// A capture of some owner records only (plant-assemblies.md step 7c): 1 + its list's first word in
	// rt_capture_record_lists; 0: the draw's record slots are the owner records.
	uint record_list;
	float dice_spacing_per_metre; // A diced capture's point spacing per metre of distance (0 when not diced).
	float dice_spacing; // Added (orthographic views).
	uint skip_first; // Drawn records collapsed to dead_position (diced on their own), in rt_capture_record_lists.
	uint skip_count;
	// displacement_fade()'s scale and bias, and the metres a pixel spans: per metre of distance and flat. Scale 0: none.
	float fade_scale;
	float fade_bias;
	float pixel_per_metre;
	float pixel;
	// dice_off_view()'s scale and sides.
	float off_view_scale;
	vec4 view_sides; // The rest record pass, never diced: the main camera's position its records are made from.
};

#define RT_CAPTURE_FLAG_NORMAL (1u << 0)
#define RT_CAPTURE_FLAG_TANGENT (1u << 1)
// A second block in the same layout holds the vertex() inputs, the rest pose the hit re-runs vertex() on.
#define RT_CAPTURE_FLAG_REST (1u << 2)
// IN_RT_REST is true in this draw: the rest variants of a material (render_mode rt_vertex_rest_variants), captured
// once, and the record pass, which reads each copy's RT_REST_VARIANT and RT_REST_TRANSFORM.
#define RT_CAPTURE_FLAG_IN_REST (1u << 3)
// The rest record pass: vertex 0 of each copy writes 16 words at position_offset + copy * 16, its RT_REST_TRANSFORM's
// rows then RT_REST_VARIANT, and nothing else is written (render_raytracing.cpp, _collect_rest_records).
#define RT_CAPTURE_FLAG_RECORDS (1u << 4)
// IN_RT_CAGE is true in this draw: its points are the corners of a tetrahedral cage (docs/ideas/tetrahedral-cages.md),
// off the mesh, each with the vertex() inputs of the mesh vertex nearest to it.
#define RT_CAPTURE_FLAG_IN_CAGE (1u << 5)
// RT_KEEP_0 to 2 of each copy, 12 words at kept_offset + copy * 12, written by its vertex 0.
#define RT_CAPTURE_FLAG_KEEP (1u << 6)

// Indexed by draw_call.instance_index so the push constant layout stays untouched.
layout(set = RT_CAPTURE_UNIFORM_SET, binding = 0, std430) restrict readonly buffer RTCaptureParams {
	RTCaptureDraw data[];
}
rt_capture_params;

layout(set = RT_CAPTURE_UNIFORM_SET, binding = 1, std430) restrict writeonly buffer RTCaptureOutput {
	uint data[];
}
rt_capture_output;

// The owner record lists of captures of some owner records only (RTCaptureDraw::record_list).
layout(set = RT_CAPTURE_UNIFORM_SET, binding = 2, std430) restrict readonly buffer RTCaptureRecords {
	uint data[];
}
rt_capture_record_lists;

// The captures of one shader, material and mesh are drawn by one indirect call, a command each: what the draws' push
// constants and set 2 hold elsewhere is read here (docs/ideas/rt-capture-calls.md).
// Mirrors RenderForwardClusteredPT::RTCaptureCall.
struct RTCaptureCall {
	uint instance_index;
	uint multimesh_motion_vectors_current_offset;
	uint multimesh_motion_vectors_previous_offset;
	uint assembly;
	uint assembly_band_parts;
	uint pad;
	uvec2 transforms_address;
	uvec2 states_address;
	uvec2 parts_address;
};

layout(set = RT_CAPTURE_UNIFORM_SET, binding = 3, std430) restrict readonly buffer RTCaptureCalls {
	RTCaptureCall data[];
}
rt_capture_calls;

layout(push_constant, std430) uniform RTCaptureBatch {
	uint first_call; // Of this indirect call's commands.
	uint whole; // 1: its one capture's copies take all the bits.
	uint pad0;
	uint pad1;
}
rt_capture_batch;

// A command's first instance holds its place in the call above the copies' bits, so no draw index is needed.
#define RT_CAPTURE_COPY_BITS 18

void rt_capture_load_call() {
	uint instance = uint(VS_INSTANCE_INDEX);
	bool whole = rt_capture_batch.whole != 0u;
	rt_capture_copy = int(whole ? instance : instance & ((1u << RT_CAPTURE_COPY_BITS) - 1u));
	RTCaptureCall call = rt_capture_calls.data[rt_capture_batch.first_call + (whole ? 0u : instance >> RT_CAPTURE_COPY_BITS)];
	draw_call.instance_index = call.instance_index;
	draw_call.uv_offset = 0u;
	draw_call.multimesh_motion_vectors_current_offset = call.multimesh_motion_vectors_current_offset;
	draw_call.multimesh_motion_vectors_previous_offset = call.multimesh_motion_vectors_previous_offset;
	draw_call.assembly = call.assembly;
	draw_call.assembly_band_base = 0u;
	draw_call.assembly_band_parts = call.assembly_band_parts;
	transforms = VisibilityResolveVectors(call.transforms_address);
	instance_states = VisibilityResolveVectors(call.states_address);
	assembly_parts = VisibilityResolveVectors(call.parts_address);
}

bool rt_capture_skipped(RTCaptureDraw p_draw, uint p_instance) {
	for (uint i = 0u; i < p_draw.skip_count; i++) {
		if (rt_capture_record_lists.data[p_draw.skip_first + i] == p_instance) {
			return true;
		}
	}
	return false;
}

uint rt_capture_pack_unorm2(vec2 p_value) {
	uvec2 v = uvec2(clamp(ivec2(p_value * 65535.0), ivec2(0), ivec2(0xFFFF)));
	return v.x | (v.y << 16);
}

vec2 rt_capture_sign_not_zero(vec2 p_v) {
	return mix(vec2(-1.0), vec2(1.0), greaterThanEqual(p_v, vec2(0.0)));
}

// Octahedral encoding in [0, 1], matching the mesh vertex format.
vec2 rt_capture_vec3_to_oct(vec3 p_n) {
	vec2 o = p_n.xy / (abs(p_n.x) + abs(p_n.y) + abs(p_n.z));
	o = p_n.z >= 0.0 ? o : (1.0 - abs(o.yx)) * rt_capture_sign_not_zero(o);
	return o * 0.5 + 0.5;
}

// Tangent octahedral encoding with the binormal sign folded into y, matching the mesh vertex format.
vec2 rt_capture_tangent_to_oct(vec3 p_t, float p_sign) {
	vec2 o = rt_capture_vec3_to_oct(p_t);
	o.y = o.y * 0.5 + 0.5;
	o.y = p_sign >= 0.0 ? o.y : 1.0 - o.y;
	return o;
}

bool rt_capture_in_rest() {
	return bool(rt_capture_params.data[draw_call.instance_index].flags & RT_CAPTURE_FLAG_IN_REST);
}

bool rt_capture_in_cage() {
	return bool(rt_capture_params.data[draw_call.instance_index].flags & RT_CAPTURE_FLAG_IN_CAGE);
}

bool rt_capture_records() {
	return bool(rt_capture_params.data[draw_call.instance_index].flags & RT_CAPTURE_FLAG_RECORDS);
}

// The rest record pass sees the main camera where its tile's records keep it (RT_REST_VIEW_ERROR), not where it is now.
vec3 rt_capture_main_camera(vec3 p_camera) {
	return rt_capture_records() ? rt_capture_params.data[draw_call.instance_index].view_sides.xyz : p_camera;
}

// A negative p_variant (or p_culled) drops the copy from the rested tile.
void rt_capture_store_record(int p_variant, mat4 p_transform, bool p_culled) {
	if (uint(VERTEX_INDEX) == 0u) {
		uint base = rt_capture_params.data[draw_call.instance_index].position_offset + uint(INSTANCE_INDEX) * 16u;
		for (uint r = 0u; r < 3u; r++) {
			for (uint c = 0u; c < 4u; c++) {
				rt_capture_output.data[base + r * 4u + c] = floatBitsToUint(p_transform[c][r]);
			}
		}
		rt_capture_output.data[base + 12u] = p_culled || p_variant < 0 ? 0xFFFFFFFFu : uint(p_variant);
	}
	gl_PointSize = 1.0;
}

#ifdef RT_KEEP_USED
void rt_capture_store_kept(uvec4 p_keep_0, uvec4 p_keep_1, uvec4 p_keep_2) {
	RTCaptureDraw draw = rt_capture_params.data[draw_call.instance_index];
	if (uint(VERTEX_INDEX) != 0u || !bool(draw.flags & RT_CAPTURE_FLAG_KEEP)) {
		return;
	}
	// The drawn copy, as rt_capture_store() places its points.
	uint base = draw.kept_offset + uint(RAW_INSTANCE_INDEX) * 12u;
	for (uint i = 0u; i < 4u; i++) {
		rt_capture_output.data[base + i] = p_keep_0[i];
		rt_capture_output.data[base + 4u + i] = p_keep_1[i];
		rt_capture_output.data[base + 8u + i] = p_keep_2[i];
	}
}
#endif

vec3 rt_capture_transform_dir(RTCaptureDraw p_draw, vec3 p_dir) {
	return normalize(vec3(dot(p_draw.view_to_local[0].xyz, p_dir), dot(p_draw.view_to_local[1].xyz, p_dir), dot(p_draw.view_to_local[2].xyz, p_dir)));
}

bool rt_capture_is_non_finite(vec3 p_v) {
	return any(isinf(p_v)) || any(isnan(p_v));
}

// A copy raster draws nothing of: a dead particle (non-finite origin) or an unused copy of a pool (no extent).
bool rt_capture_unused_copy(mat4 p_matrix) {
	return rt_capture_is_non_finite(p_matrix[3].xyz) || mat3(p_matrix) == mat3(0.0);
}

// Writes one point (view-space position and TBN) into a block of the capture layout.
void rt_capture_store_block(RTCaptureDraw p_draw, uint p_idx, uint p_position_offset, uint p_tbn_offset, vec3 p_vertex, vec3 p_normal, vec3 p_tangent, vec3 p_binormal, bool p_culled) {
	vec4 v = vec4(p_vertex, 1.0);
	vec3 local = vec3(dot(p_draw.view_to_local[0], v), dot(p_draw.view_to_local[1], v), dot(p_draw.view_to_local[2], v));
	if (p_culled || rt_capture_is_non_finite(local)) {
		local = p_draw.dead_position;
	}
	uint pos = p_position_offset + p_idx * 3u;
	rt_capture_output.data[pos + 0u] = floatBitsToUint(local.x);
	rt_capture_output.data[pos + 1u] = floatBitsToUint(local.y);
	rt_capture_output.data[pos + 2u] = floatBitsToUint(local.z);

	if (bool(p_draw.flags & RT_CAPTURE_FLAG_NORMAL)) {
		bool has_tangent = bool(p_draw.flags & RT_CAPTURE_FLAG_TANGENT);
		uint tbn = p_tbn_offset + p_idx * (has_tangent ? 2u : 1u);
		vec3 n = rt_capture_transform_dir(p_draw, p_normal);
		rt_capture_output.data[tbn] = rt_capture_pack_unorm2(rt_capture_vec3_to_oct(n));
		if (has_tangent) {
			vec3 t = rt_capture_transform_dir(p_draw, p_tangent);
			vec3 b = rt_capture_transform_dir(p_draw, p_binormal);
			float binormal_sign = dot(cross(n, t), b) >= 0.0 ? 1.0 : -1.0;
			rt_capture_output.data[tbn + 1u] = rt_capture_pack_unorm2(rt_capture_tangent_to_oct(t, binormal_sign));
		}
	}
}

// Metres between a diced capture's points at p_distance from the camera; 0 for captures of a mesh's own vertices.
float rt_capture_displacement_spacing(float p_distance) {
	RTCaptureDraw draw = rt_capture_params.data[draw_call.instance_index];
	return draw.dice_spacing_per_metre * p_distance + draw.dice_spacing;
}

// How much wider that spacing is at p_point (view space) for lying outside the view (dice_off_view()).
float rt_capture_off_view(vec3 p_point) {
	RTCaptureDraw draw = rt_capture_params.data[draw_call.instance_index];
	return dice_off_view(p_point, draw.view_sides, draw.off_view_scale);
}

// The share of a displacement of at most p_bound metres kept at p_distance from the camera (displacement_fade()).
float rt_capture_displacement_fade(float p_bound, float p_distance) {
	RTCaptureDraw draw = rt_capture_params.data[draw_call.instance_index];
	return displacement_fade(p_bound, p_distance, vec2(draw.pixel_per_metre, draw.pixel), vec2(draw.fade_scale, draw.fade_bias));
}

// p_culled is set for copies raster draws nothing of (rt_capture_unused_copy()). Their points collapse to
// dead_position: Vulkan requires primitives active at BLAS build time to stay active on refit, so they can't be NaN.
// The p_rest_* inputs are vertex()'s inputs taken to view space by the transform raster applies after vertex().
void rt_capture_store(vec3 p_vertex, vec3 p_normal, vec3 p_tangent, vec3 p_binormal, vec3 p_rest_vertex, vec3 p_rest_normal, vec3 p_rest_tangent, vec3 p_rest_binormal, bool p_culled) {
	RTCaptureDraw draw = rt_capture_params.data[draw_call.instance_index];
	// The drawn instance, not its record (INSTANCE_INDEX): a mesh part under MultiMesh records draws records x part
	// records instances, each its own copy in the capture.
	uint idx = uint(RAW_INSTANCE_INDEX) * draw.vertex_count + uint(VERTEX_INDEX);
	p_culled = p_culled || (draw.skip_count > 0u && rt_capture_skipped(draw, uint(INSTANCE_INDEX)));

	rt_capture_store_block(draw, idx, draw.position_offset, draw.tbn_offset, p_vertex, p_normal, p_tangent, p_binormal, p_culled);
	if (bool(draw.flags & RT_CAPTURE_FLAG_REST)) {
		rt_capture_store_block(draw, idx, draw.rest_position_offset, draw.rest_tbn_offset, p_rest_vertex, p_rest_normal, p_rest_tangent, p_rest_binormal, p_culled);
	}

	gl_PointSize = 1.0;
}
