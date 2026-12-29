// The vertex stage's declarations (inputs, outputs, buffers, material uniforms and globals) of the Forward+ scene
// shader; its code is in scene_forward_clustered_vertex_inc.glsl. The visibility resolve includes this one with the
// fragment stage's varyings and the code after the material's globals (VS_IN_FRAGMENT, docs/ideas/visibility-buffer.md).


// MultiMesh culling per view (docs/ideas/gpu-driven-plants.md, step 2): a culled draw's instances are the survivors of
// its view, listed by record; INSTANCE_INDEX (and so INSTANCE_ID, the record read, the instance state) is the record.
layout(set = 1, binding = 43, std430) restrict readonly buffer CullLists {
	uint data[];
}
cull_lists;

// Single-pass lamps: the instance data each element's faces draw, and the face in the top byte (shadow_views.records).
layout(set = 1, binding = 48, std430) restrict readonly buffer ShadowRecordList {
	uint data[];
}
shadow_record_list;

#ifdef MODE_RT_CAPTURE
int rt_capture_copy; // Of its capture (rt_capture_load_call()).
#define RAW_INSTANCE_INDEX rt_capture_copy
#elif defined(POINT_SIZE_USED)
#define RAW_INSTANCE_INDEX (sc_emulate_point_size ? (VS_VERTEX_INDEX / 6) : VS_INSTANCE_INDEX)
#else
#define RAW_INSTANCE_INDEX VS_INSTANCE_INDEX
#endif
int vertex_instance_index;
uint vertex_record_fade;
// A mesh part under MultiMesh records (draw_call.assembly): the part record this instance draws, and the scale its
// thinning gives it (sqrt(part records / kept), RenderForwardClustered::assembly_thin_parts()).
uint vertex_assembly_part;
float vertex_assembly_scale;

// The part record's transform, as the rows of a MultiMesh record (identity: not a part under MultiMesh records).
mat4 assembly_part_rows() {
	if (ASSEMBLY_PART_COUNT == 0u) {
		return mat4(1.0);
	}
	uint o = vertex_assembly_part * ASSEMBLY_PART_STRIDE;
	// Rows (x, y, z axis components, origin): a thinned part grows about its own origin.
	vec4 k = vec4(vec3(vertex_assembly_scale), 1.0);
	return mat4(assembly_parts.data[o + 0u] * k, assembly_parts.data[o + 1u] * k, assembly_parts.data[o + 2u] * k, vec4(0.0, 0.0, 0.0, 1.0));
}
#undef INSTANCE_INDEX
#define INSTANCE_INDEX vertex_instance_index
#if defined(VS_IN_FRAGMENT) || defined(VS_IN_COMPUTE)
#undef VERTEX_INDEX
#define VERTEX_INDEX VS_VERTEX_INDEX
#endif

#ifdef MODE_RT_CAPTURE
#include "rt_capture_inc.glsl"
#endif

#define SHADER_IS_SRGB false
#define SHADER_SPACE_FAR 0.0
#ifdef MODE_RT_CAPTURE
#define SHADER_IN_PATH_TRACER true
#else
#define SHADER_IN_PATH_TRACER false
#endif
#ifdef MODE_RT_CAPTURE
#define SHADER_IN_RT_REST rt_capture_in_rest()
#define SHADER_IN_RT_CAGE rt_capture_in_cage()
#else
#define SHADER_IN_RT_REST false
#define SHADER_IN_RT_CAGE false
#endif
// IN_BAKE_PASS: render_material()'s bake pass (scenario_bake_material), where BAKE_OUTPUT0..3 go to the attachments.
#ifdef MODE_RENDER_MATERIAL
#define SHADER_IN_BAKE_PASS sc_bake_pass()
#else
#define SHADER_IN_BAKE_PASS false
#endif
// IN_DEPTH_ONLY_PASS: a pass that keeps only depth (shadow maps, the plain depth pre-pass), so a material can skip
// its colour work there.
#if defined(MODE_RENDER_DEPTH) && !defined(MODE_RENDER_NORMAL_ROUGHNESS) && !defined(MODE_RENDER_MATERIAL) && !defined(MODE_RENDER_SDF) && !defined(MODE_RENDER_VOXEL_GI) && !defined(MODE_RT_CAPTURE)
#define SHADER_IN_DEPTH_ONLY_PASS true
#else
#define SHADER_IN_DEPTH_ONLY_PASS false
#endif

#ifdef USE_MULTIVIEW
#define OUTPUT_IS_MULTIVIEW true
#else
#define OUTPUT_IS_MULTIVIEW false
#endif

/* INPUT ATTRIBS */

// Always contains vertex position in XYZ, can contain tangent angle in W.
VS_IN(0, vec4, vertex_angle_attrib)

//only for pure render depth when normal is not used

#if defined(NORMAL_USED) || defined(TANGENT_USED)
// Contains Normal/Axis in RG, can contain tangent in BA.
VS_IN(1, vec4, axis_tangent_attrib)
#endif

// Location 2 is unused.

#if defined(COLOR_USED)
VS_IN(3, vec4, color_attrib)
#endif

#ifdef UV_USED
VS_IN(4, vec2, uv_attrib)
#endif

#if defined(UV2_USED) || defined(USE_LIGHTMAP) || defined(MODE_RENDER_MATERIAL)
VS_IN(5, vec2, uv2_attrib)
#endif

#if defined(CUSTOM0_USED)
VS_IN(6, vec4, custom0_attrib)
#endif

#if defined(CUSTOM1_USED)
VS_IN(7, vec4, custom1_attrib)
#endif

#if defined(CUSTOM2_USED)
VS_IN(8, vec4, custom2_attrib)
#endif

#if defined(CUSTOM3_USED)
VS_IN(9, vec4, custom3_attrib)
#endif

#if defined(BONES_USED) || defined(USE_PARTICLE_TRAILS)
VS_IN(10, uvec4, bone_attrib)
#endif

#if defined(WEIGHTS_USED) || defined(USE_PARTICLE_TRAILS)
VS_IN(11, vec4, weight_attrib)
#endif

#ifdef MOTION_VECTORS
VS_IN(12, vec4, previous_vertex_attrib)

#if defined(NORMAL_USED) || defined(TANGENT_USED)
VS_IN(13, vec4, previous_normal_attrib)
#endif

#endif // MOTION_VECTORS

void axis_angle_to_tbn(vec3 axis, float angle, out vec3 tangent, out vec3 binormal, out vec3 normal) {
	float c = cos(angle);
	float s = sin(angle);
	vec3 omc_axis = (1.0 - c) * axis;
	vec3 s_axis = s * axis;
	tangent = omc_axis.xxx * axis + vec3(c, -s_axis.z, s_axis.y);
	binormal = omc_axis.yyy * axis + vec3(s_axis.z, c, -s_axis.x);
	normal = omc_axis.zzz * axis + vec3(-s_axis.y, s_axis.x, c);
}

/* Varyings */

VS_OUT(0, vec3, vertex_interp)

#ifdef NORMAL_USED
VS_OUT(1, vec3, normal_interp)
#endif

#if defined(COLOR_USED)
VS_OUT(2, vec4, color_interp)
#endif

#ifdef UV_USED
VS_OUT(3, vec2, uv_interp)
#endif

#if defined(UV2_USED) || defined(USE_LIGHTMAP)
VS_OUT(4, vec2, uv2_interp)
#endif

#ifdef TANGENT_USED
VS_OUT(5, vec3, tangent_interp)
VS_OUT(6, vec3, binormal_interp)
#endif

#ifdef MOTION_VECTORS
VS_OUT(7, vec4, screen_position)
VS_OUT(8, vec4, prev_screen_position)
#endif

#if defined(MATERIAL_UNIFORMS_USED) && !defined(VS_IN_FRAGMENT)
/* clang-format off */
layout(set = MATERIAL_UNIFORM_SET, binding = 0, std140) uniform MaterialUniforms {
#MATERIAL_UNIFORMS
} material;
/* clang-format on */
#endif

#ifdef VS_IN_FRAGMENT
// The fragment stage defines these names as macros (after this file); the vertex stage's code reads these, through the
// same names mapped here and around the code's include (visibility_resolve_inc.glsl).
float vs_global_time;
float vs_global_prev_time;
bool vs_global_previous_frame = false;
#define global_time vs_global_time
#define global_prev_time vs_global_prev_time
#define global_previous_frame vs_global_previous_frame
#else
float global_time;
float global_prev_time;
bool global_previous_frame = false; // PREVIOUS_FRAME: the vertex function runs for last frame (motion vectors)
float global_shadow_texel = 0.0; // SHADOW_TEXEL: the drawn view's (vertex_shader() sets it from its scene data)
#endif

// INSTANCE_STATE_VALID: the half this call reads (previous frame in the motion pass's first call) was written for the
// time this call runs at. A MultiMesh no pass of this frame gathered (or one with no state) reads as not valid, so
// vertex() works its values out itself rather than use stale ones. Only a MultiMesh draw: a plain mesh's draw leaves
// set 2 as the last MultiMesh bound it, whose states are not its own.
bool instance_state_valid_half(bool p_previous, float p_time) {
	if (!sc_multimesh()) {
		return false;
	}
	if (sc_instance_state_valid()) {
		return true; // Known when the draw was recorded.
	}
	vec4 h = instance_states.data[0];
	return h.y > 0.0 && float(INSTANCE_INDEX) < h.y && (p_previous ? h.z : h.w) == p_time;
}

bool instance_state_valid() {
	return instance_state_valid_half(global_previous_frame, global_time);
}

vec4 instance_state_read_half(uint k, bool p_previous) {
	vec4 h = instance_states.data[0];
	uint per = uint(h.x);
	uint count = uint(h.y);
	if (!sc_multimesh() || k >= per || uint(INSTANCE_INDEX) >= count) {
		return vec4(0.0);
	}
	return instance_states.data[1u + (p_previous ? count * per : 0u) + uint(INSTANCE_INDEX) * per + k];
}

vec4 instance_state_read(uint k) {
	return instance_state_read_half(k, global_previous_frame);
}

// One-call motion vectors (docs/ideas/gpu-driven-plants.md, step 3g): a material that writes PREVIOUS_VERTEX gives
// last frame's position from the one vertex() call; the motion pass then skips the previous-frame call. Not with
// paths whose position is not model space through the instance's transforms.
#if defined(MOTION_VECTORS) && defined(PREVIOUS_VERTEX_USED) && !defined(SKIP_TRANSFORM_USED) && !defined(VERTEX_WORLD_COORDS_USED) && !defined(OVERRIDE_POSITION) && !defined(BILLBOARD_RENDER_MODE_USED) && !defined(USE_PARTICLE_TRAILS) && !defined(Z_CLIP_SCALE_USED)
#define MOTION_PREVIOUS_VERTEX
#endif
bool global_previous_vertex_wanted = false; // PREVIOUS_VERTEX_WANTED
vec3 global_previous_vertex; // PREVIOUS_VERTEX

#ifdef MODE_DUAL_PARABOLOID

VS_OUT(9, float, dp_clip)

#endif

VS_OUT_FLAT(10, uint, instance_index_interp)
#ifdef SHADOW_VIEWS_USED
// Single-pass cascades: the cascade this vertex is drawn into, and the clip planes of its rectangle of the atlas.
VS_OUT_FLAT(13, uint, shadow_view_interp) // 13 is vertex lighting's, never in depth; 15 on are varyings
#ifdef VS_IN_COMPUTE
float vs_clip_distance[4];
#else
out float gl_ClipDistance[4];
#endif
#endif

#ifdef MODE_VISIBILITY_IDS
// The GPU-culled record's key, for the triangle IDs (MODE_VISIBILITY_IDS). Location 12 is vertex lighting's, never in depth.
VS_OUT_FLAT(12, uint, visibility_record_interp)
#endif

#if defined(VS_IN_FRAGMENT) && (defined(USE_MULTIVIEW) || defined(USE_VERTEX_LIGHTING) || defined(POINT_SIZE_USED))
#error The visibility resolve runs neither multiview, vertex lighting nor point sizes.
#endif

#ifdef VS_IN_FRAGMENT
// The fragment stage has its own multiview_uv().
#elif defined(USE_MULTIVIEW)
#extension GL_EXT_multiview : enable
#define ViewIndex gl_ViewIndex

vec3 multiview_uv(vec2 uv) {
	return vec3(uv, ViewIndex);
}
ivec3 multiview_uv(ivec2 uv) {
	return ivec3(uv, int(ViewIndex));
}
VS_OUT(11, vec4, combined_projected)
#else // USE_MULTIVIEW
#define ViewIndex 0
// As the fragment stage's: a screen or depth texture read in vertex() too, with dynamic resolution.
vec2 multiview_uv(vec2 uv) {
	const vec2 share = vec2(scene_data_block.data.buffer_uv_scale_x, scene_data_block.data.buffer_uv_scale_y);
	if (any(lessThan(share, vec2(1.0)))) {
		return min(uv * share, share - 0.5 * scene_data_block.data.screen_pixel_size);
	}
	return uv;
}
ivec2 multiview_uv(ivec2 uv) {
	return uv;
}
#endif //USE_MULTIVIEW

#ifndef VS_IN_FRAGMENT
// The shader compiler wraps every screen and depth texture lookup of a screen-reading material for two-layer refraction
// (scene_forward_clustered.glsl), those in vertex() too: here they read the opaque copy.
#if defined(MODE_RENDER_SDF) || defined(USE_MULTIVIEW)
#define color_buffer_peel color_buffer
#endif
bool peel_screen_ok(vec2 uv) {
	return false;
}
vec4 peel_depth_merge(vec2 uv, vec4 depth) {
	return depth;
}
#endif // !VS_IN_FRAGMENT

#if !defined(MODE_RENDER_DEPTH) && !defined(MODE_UNSHADED) && defined(USE_VERTEX_LIGHTING)
VS_OUT(12, vec4, diffuse_light_interp)
VS_OUT(13, vec4, specular_light_interp)

#include "../scene_forward_vertex_lights_inc.glsl"

void cluster_get_item_range(uint p_offset, out uint item_min, out uint item_max, out uint item_from, out uint item_to) {
	uint item_min_max = cluster_buffer.data[p_offset];
	item_min = item_min_max & 0xFFFFu;
	item_max = item_min_max >> 16;

	item_from = item_min >> 5;
	item_to = (item_max == 0) ? 0 : ((item_max - 1) >> 5) + 1; //side effect of how it is stored, as item_max 0 means no elements
}

uint cluster_get_range_clip_mask(uint i, uint z_min, uint z_max) {
	int local_min = clamp(int(z_min) - int(i) * 32, 0, 31);
	int mask_width = min(int(z_max) - int(z_min), 32 - local_min);
	return bitfieldInsert(uint(0), uint(0xFFFFFFFF), local_min, mask_width);
}
#endif // !defined(MODE_RENDER_DEPTH) && !defined(MODE_UNSHADED) && defined(USE_VERTEX_LIGHTING)

#if defined(POINT_SIZE_USED) && defined(POINT_COORD_USED)
VS_OUT(14, vec2, point_coord_interp)
#endif

VS_INVARIANT_POSITION

#ifndef VS_IN_FRAGMENT
// The light a material works out in vertex() (sun_and_sky_in_vertex): the Mobile renderer's. Here the fragment stage has it.
vec3 vertex_sun_direction() {
	return vec3(0.0);
}

vec3 vertex_sun_light(vec3 p_world) {
	return vec3(0.0);
}

vec3 vertex_sky_light(vec3 p_world, vec3 p_normal) {
	return vec3(0.0);
}

vec3 vertex_sky_reflection(vec3 p_world, vec3 p_direction, float p_roughness) {
	return vec3(0.0);
}

#GLOBALS
#endif

#ifdef VS_IN_FRAGMENT
#undef global_time
#undef global_prev_time
#undef global_previous_frame
#endif
