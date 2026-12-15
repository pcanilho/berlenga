// The vertex stage of the Forward+ scene shader, behind macros (VS_IN, VS_OUT, VS_POSITION, ...) that
// scene_forward_clustered.glsl defines per stage, so the visibility resolve can also run it inside a fragment
// (docs/ideas/visibility-buffer.md, phase 2). Forward draws expand the macros to the plain vertex stage.


// MultiMesh culling per view (docs/ideas/gpu-driven-plants.md, step 2): a culled draw's instances are the survivors of
// its view, listed by record; INSTANCE_INDEX (and so INSTANCE_ID, the record read, the instance state) is the record.
layout(set = 1, binding = 43, std430) restrict readonly buffer CullLists {
	uint data[];
}
cull_lists;

// The view of each entry of a multi-view job's list, at the same index (single-pass shadow cascades: the cascade).
layout(set = 1, binding = 48, std430) restrict readonly buffer CullListViews {
	uint data[];
}
cull_list_views;

#ifdef POINT_SIZE_USED
#define RAW_INSTANCE_INDEX (sc_emulate_point_size ? (VS_VERTEX_INDEX / 6) : VS_INSTANCE_INDEX)
#else
#define RAW_INSTANCE_INDEX VS_INSTANCE_INDEX
#endif
int vertex_instance_index;
uint vertex_record_fade;
#undef INSTANCE_INDEX
#define INSTANCE_INDEX vertex_instance_index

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

#ifdef MATERIAL_UNIFORMS_USED
/* clang-format off */
layout(set = MATERIAL_UNIFORM_SET, binding = 0, std140) uniform MaterialUniforms {
#MATERIAL_UNIFORMS
} material;
/* clang-format on */
#endif

float global_time;
float global_prev_time;
bool global_previous_frame = false; // PREVIOUS_FRAME: the vertex function runs for last frame (motion vectors)

// INSTANCE_STATE_VALID: the half this call reads (previous frame in the motion pass's first call) was written for the
// time this call runs at. A MultiMesh no pass of this frame gathered (or one with no state) reads as not valid, so
// vertex() works its values out itself rather than use stale ones. Only a MultiMesh draw: a plain mesh's draw leaves
// set 2 as the last MultiMesh bound it, whose states are not its own.
bool instance_state_valid_half(bool p_previous, float p_time) {
	if (!sc_multimesh()) {
		return false;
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

VS_OUT(10, flat uint, instance_index_interp)

#ifdef MODE_VISIBILITY_IDS
// The GPU-culled record's key, for the triangle IDs (MODE_VISIBILITY_IDS). Location 12 is vertex lighting's, never in depth.
VS_OUT(12, flat uint, visibility_record_interp)
#endif

#ifdef USE_MULTIVIEW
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
vec2 multiview_uv(vec2 uv) {
	return uv;
}
ivec2 multiview_uv(ivec2 uv) {
	return uv;
}
#endif //USE_MULTIVIEW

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

#GLOBALS

#ifdef USE_DOUBLE_PRECISION
// Helper functions for emulating double precision when adding floats.
vec3 quick_two_sum(vec3 a, vec3 b, out vec3 out_p) {
	vec3 s = a + b;
	out_p = b - (s - a);
	return s;
}

vec3 two_sum(vec3 a, vec3 b, out vec3 out_p) {
	vec3 s = a + b;
	vec3 v = s - a;
	out_p = (a - (s - v)) + (b - v);
	return s;
}

vec3 double_add_vec3(vec3 base_a, vec3 prec_a, vec3 base_b, vec3 prec_b, out vec3 out_precision) {
	vec3 s, t, se, te;
	s = two_sum(base_a, base_b, se);
	t = two_sum(prec_a, prec_b, te);
	se += t;
	s = quick_two_sum(s, se, se);
	se += te;
	s = quick_two_sum(s, se, out_precision);
	return s;
}
#endif

uint multimesh_stride() {
	uint stride = sc_multimesh_format_2d() ? 2 : 3;
	stride += sc_multimesh_has_color() ? 1 : 0;
	stride += sc_multimesh_has_custom_data() ? 1 : 0;
	return stride;
}

void vertex_shader(vec3 vertex_input,
#ifdef NORMAL_USED
		in vec3 normal_input,
#endif
#ifdef TANGENT_USED
		in vec3 tangent_input,
		in vec3 binormal_input,
#endif
		in uint instance_index, in uint multimesh_offset, in SceneData scene_data, in mat3x4 in_model_matrix,
#ifdef USE_DOUBLE_PRECISION
		in vec3 model_precision,
#endif
		out vec4 screen_pos) {
	vec4 instance_custom = vec4(0.0);
#if defined(COLOR_USED)
	color_interp = color_attrib;
#endif

	mat4 inv_view_matrix = transpose(mat4(scene_data.inv_view_matrix[0],
			scene_data.inv_view_matrix[1],
			scene_data.inv_view_matrix[2],
			vec4(0.0, 0.0, 0.0, 1.0)));

	mat4 model_matrix = transpose(mat4(in_model_matrix[0],
			in_model_matrix[1],
			in_model_matrix[2],
			vec4(0.0, 0.0, 0.0, 1.0)));

#ifdef USE_DOUBLE_PRECISION
	vec3 view_precision = scene_data.inv_view_precision.xyz;
#endif

	mat3 model_normal_matrix;
	if (bool(instances.data[instance_index].flags & INSTANCE_FLAGS_NON_UNIFORM_SCALE)) {
		model_normal_matrix = transpose(inverse(mat3(model_matrix)));
	} else {
		model_normal_matrix = mat3(model_matrix);
	}

	mat4 matrix;
	mat4 read_model_matrix = model_matrix;

	if (sc_multimesh()) {
		//multimesh, instances are for it

#ifdef USE_PARTICLE_TRAILS
		uint trail_size = (instances.data[instance_index].flags >> INSTANCE_FLAGS_PARTICLE_TRAIL_SHIFT) & INSTANCE_FLAGS_PARTICLE_TRAIL_MASK;
		uint stride = 3 + 1 + 1; //particles always uses this format

		// A MultiMesh with instance bones uses the same layout and reads its current motion-vector half.
		uint record_offset = bool(instances.data[instance_index].flags & INSTANCE_FLAGS_PARTICLES) ? 0u : multimesh_offset;
		uint offset = stride * (trail_size * INSTANCE_INDEX + record_offset);

#ifdef COLOR_USED
		vec4 pcolor;
#endif
		{
			uint boffset = offset + bone_attrib.x * stride;
			matrix = mat4(transforms.data[boffset + 0], transforms.data[boffset + 1], transforms.data[boffset + 2], vec4(0.0, 0.0, 0.0, 1.0)) * weight_attrib.x;
#ifdef COLOR_USED
			pcolor = transforms.data[boffset + 3] * weight_attrib.x;
#endif
		}
		if (weight_attrib.y > 0.001) {
			uint boffset = offset + bone_attrib.y * stride;
			matrix += mat4(transforms.data[boffset + 0], transforms.data[boffset + 1], transforms.data[boffset + 2], vec4(0.0, 0.0, 0.0, 1.0)) * weight_attrib.y;
#ifdef COLOR_USED
			pcolor += transforms.data[boffset + 3] * weight_attrib.y;
#endif
		}
		if (weight_attrib.z > 0.001) {
			uint boffset = offset + bone_attrib.z * stride;
			matrix += mat4(transforms.data[boffset + 0], transforms.data[boffset + 1], transforms.data[boffset + 2], vec4(0.0, 0.0, 0.0, 1.0)) * weight_attrib.z;
#ifdef COLOR_USED
			pcolor += transforms.data[boffset + 3] * weight_attrib.z;
#endif
		}
		if (weight_attrib.w > 0.001) {
			uint boffset = offset + bone_attrib.w * stride;
			matrix += mat4(transforms.data[boffset + 0], transforms.data[boffset + 1], transforms.data[boffset + 2], vec4(0.0, 0.0, 0.0, 1.0)) * weight_attrib.w;
#ifdef COLOR_USED
			pcolor += transforms.data[boffset + 3] * weight_attrib.w;
#endif
		}

		instance_custom = transforms.data[offset + 4];

#ifdef COLOR_USED
		color_interp *= pcolor;
#endif

#else
		uint stride = multimesh_stride();
		uint offset = stride * (INSTANCE_INDEX + multimesh_offset);

		if (sc_multimesh_format_2d()) {
			matrix = mat4(transforms.data[offset + 0], transforms.data[offset + 1], vec4(0.0, 0.0, 1.0, 0.0), vec4(0.0, 0.0, 0.0, 1.0));
			offset += 2;
		} else {
			matrix = mat4(transforms.data[offset + 0], transforms.data[offset + 1], transforms.data[offset + 2], vec4(0.0, 0.0, 0.0, 1.0));
			offset += 3;
		}

		if (sc_multimesh_has_color()) {
#ifdef COLOR_USED
			color_interp *= transforms.data[offset];
#endif
			offset += 1;
		}

		if (sc_multimesh_has_custom_data()) {
			instance_custom = transforms.data[offset];
		}

#endif
		//transpose
		matrix = transpose(matrix);
#if !defined(USE_DOUBLE_PRECISION) || defined(SKIP_TRANSFORM_USED) || defined(VERTEX_WORLD_COORDS_USED) || defined(MODEL_MATRIX_USED)
		// Normally we can bake the multimesh transform into the model matrix, but when using double precision
		// we avoid baking it in so we can emulate high precision.
		read_model_matrix = model_matrix * matrix;
#if !defined(USE_DOUBLE_PRECISION) || defined(SKIP_TRANSFORM_USED) || defined(VERTEX_WORLD_COORDS_USED)
		model_matrix = read_model_matrix;
#endif // !defined(USE_DOUBLE_PRECISION) || defined(SKIP_TRANSFORM_USED) || defined(VERTEX_WORLD_COORDS_USED)
#endif // !defined(USE_DOUBLE_PRECISION) || defined(SKIP_TRANSFORM_USED) || defined(VERTEX_WORLD_COORDS_USED) || defined(MODEL_MATRIX_USED)
		model_normal_matrix = model_normal_matrix * mat3(matrix);
	}

	vec3 vertex = vertex_input;
#ifdef NORMAL_USED
	vec3 normal_highp = normal_input;
#endif

#ifdef TANGENT_USED
	vec3 tangent = tangent_input;
	vec3 binormal = binormal_input;
#endif

#ifdef UV_USED
	uv_interp = uv_attrib;
#endif

#if defined(UV2_USED) || defined(USE_LIGHTMAP)
	uv2_interp = uv2_attrib;
#endif

	vec4 uv_scale = instances.data[instance_index].uv_scale;

	if (uv_scale != vec4(0.0)) { // Compression enabled
#ifdef UV_USED
		uv_interp = (uv_interp - 0.5) * uv_scale.xy;
#endif
#if defined(UV2_USED) || defined(USE_LIGHTMAP)
		uv2_interp = (uv2_interp - 0.5) * uv_scale.zw;
#endif
	}

#ifdef OVERRIDE_POSITION
	vec4 position = vec4(1.0);
#endif

#ifdef USE_MULTIVIEW
	mat4 combined_projection = scene_data.projection_matrix;
	mat4 projection_matrix = scene_data.projection_matrix_view[ViewIndex];
	mat4 inv_projection_matrix = scene_data.inv_projection_matrix_view[ViewIndex];
	vec3 eye_offset = scene_data.eye_offset[ViewIndex].xyz;
#else
	mat4 projection_matrix = scene_data.projection_matrix;
	mat4 inv_projection_matrix = scene_data.inv_projection_matrix;
	vec3 eye_offset = vec3(0.0, 0.0, 0.0);
#endif //USE_MULTIVIEW

//using world coordinates
#if !defined(SKIP_TRANSFORM_USED) && defined(VERTEX_WORLD_COORDS_USED)

	vertex = (model_matrix * vec4(vertex, 1.0)).xyz;

#ifdef NORMAL_USED
	normal_highp = model_normal_matrix * normal_highp;
#endif

#ifdef TANGENT_USED

	tangent = model_normal_matrix * tangent;
	binormal = model_normal_matrix * binormal;

#endif
#endif

#ifdef Z_CLIP_SCALE_USED
	float z_clip_scale = 1.0;
#endif

// The path tracer's rest variant outputs (RT_REST_VARIANT, RT_REST_TRANSFORM): only its record pass reads them.
#ifdef RT_REST_VARIANT_USED
	int rt_rest_variant = -1;
#endif
#ifdef RT_REST_TRANSFORM_USED
	mat4 rt_rest_transform = mat4(1.0);
#endif

	float roughness_highp = 1.0;

	mat4 read_view_matrix = transpose(mat4(scene_data.view_matrix[0],
			scene_data.view_matrix[1],
			scene_data.view_matrix[2],
			vec4(0.0, 0.0, 0.0, 1.0)));

#ifdef USE_DOUBLE_PRECISION
	mat4 modelview = read_view_matrix * model_matrix;

	// We separate the basis from the origin because the basis is fine with single point precision.
	// Then we combine the translations from the model matrix and the view matrix using emulated doubles.
	// We add the result to the vertex and ignore the final lost precision.
	vec3 model_origin = model_matrix[3].xyz;
	if (sc_multimesh()) {
		modelview = modelview * matrix;

		vec3 instance_origin = mat3(model_matrix) * matrix[3].xyz;
		model_origin = double_add_vec3(model_origin, model_precision, instance_origin, vec3(0.0), model_precision);
	}

	// Overwrite the translation part of modelview with improved precision.
	vec3 temp_precision; // Will be ignored.
	modelview[3].xyz = double_add_vec3(model_origin, model_precision, inv_view_matrix[3].xyz, view_precision, temp_precision);
	modelview[3].xyz = mat3(read_view_matrix) * modelview[3].xyz;
#else
	mat4 modelview = read_view_matrix * model_matrix;
#endif
	mat3 modelview_normal = mat3(read_view_matrix) * model_normal_matrix;
	vec2 read_viewport_size = scene_data.viewport_size;

#ifdef POINT_SIZE_USED
	float point_size = 1.0;
#endif

#ifdef BILLBOARD_RENDER_MODE_USED
	billboard_apply_render_modes(modelview, modelview_normal, read_view_matrix, scene_data.main_cam_inv_view_matrix, inv_view_matrix, projection_matrix, instance_custom, OUTPUT_IS_MULTIVIEW);
#endif

#ifdef MODE_RT_CAPTURE
	// vertex()'s inputs, taken to view space like its outputs are below, but with the transforms before vertex()
	// could override MODELVIEW_MATRIX: the rest pose the path tracer's hits re-run vertex() on.
#if defined(SKIP_TRANSFORM_USED)
	vec3 rt_rest_vertex = vertex;
	vec3 rt_rest_normal = normal_highp;
	vec3 rt_rest_tangent = tangent;
	vec3 rt_rest_binormal = binormal;
#elif defined(VERTEX_WORLD_COORDS_USED)
	vec3 rt_rest_vertex = (read_view_matrix * vec4(vertex, 1.0)).xyz;
	vec3 rt_rest_normal = mat3(read_view_matrix) * normal_highp;
	vec3 rt_rest_tangent = mat3(read_view_matrix) * tangent;
	vec3 rt_rest_binormal = mat3(read_view_matrix) * binormal;
#else
	vec3 rt_rest_vertex = (modelview * vec4(vertex, 1.0)).xyz;
	vec3 rt_rest_normal = modelview_normal * normal_highp;
	vec3 rt_rest_tangent = modelview_normal * tangent;
	vec3 rt_rest_binormal = modelview_normal * binormal;
#endif
#endif

	global_previous_vertex = vertex; // PREVIOUS_VERTEX: rigid motion only, where vertex() leaves it.
	{
#CODE : VERTEX
	}

	float roughness = roughness_highp;
#ifdef NORMAL_USED
	vec3 normal = normal_highp;
#endif

// using local coordinates (default)
#if !defined(SKIP_TRANSFORM_USED) && !defined(VERTEX_WORLD_COORDS_USED)

	vertex = (modelview * vec4(vertex, 1.0)).xyz;

#ifdef NORMAL_USED
	normal = modelview_normal * normal;
#endif

#ifdef TANGENT_USED

	binormal = modelview_normal * binormal;
	tangent = modelview_normal * tangent;
#endif
#endif // !defined(SKIP_TRANSFORM_USED) && !defined(VERTEX_WORLD_COORDS_USED)

//using world coordinates
#if !defined(SKIP_TRANSFORM_USED) && defined(VERTEX_WORLD_COORDS_USED)

	vertex = (read_view_matrix * vec4(vertex, 1.0)).xyz;
#ifdef NORMAL_USED
	normal = (read_view_matrix * vec4(normal, 0.0)).xyz;
#endif

#ifdef TANGENT_USED
	binormal = (read_view_matrix * vec4(binormal, 0.0)).xyz;
	tangent = (read_view_matrix * vec4(tangent, 0.0)).xyz;
#endif
#endif

#ifdef MODE_RT_CAPTURE
	rt_capture_store(vertex, normal, tangent, binormal, rt_rest_vertex, rt_rest_normal, rt_rest_tangent, rt_rest_binormal, sc_multimesh() && rt_capture_is_non_finite(matrix[3].xyz));
#endif

	vertex_interp = vertex;

	// Normalize TBN vectors before interpolation, per MikkTSpace.
	// See: http://www.mikktspace.com/
#ifdef NORMAL_USED
	normal_interp = normalize(normal);
#endif

#ifdef TANGENT_USED
	tangent_interp = normalize(tangent);
	binormal_interp = normalize(binormal);
#endif

#ifdef MODE_RENDER_DEPTH

#ifdef MODE_DUAL_PARABOLOID

	vertex_interp.z *= scene_data.dual_paraboloid_side;

	dp_clip = vertex_interp.z; //this attempts to avoid noise caused by objects sent to the other parabolloid side due to bias

	//for dual paraboloid shadow mapping, this is the fastest but least correct way, as it curves straight edges

	vec3 vtx = vertex_interp;
	float distance = length(vtx);
	vtx = normalize(vtx);
	vtx.xy /= 1.0 - vtx.z;
	vtx.z = (distance / scene_data.z_far);
	vtx.z = vtx.z * 2.0 - 1.0;
	vertex_interp = vtx;

#endif

#endif //MODE_RENDER_DEPTH

#ifdef OVERRIDE_POSITION
	VS_POSITION = position;
#else
	VS_POSITION = projection_matrix * vec4(vertex_interp, 1.0);
#endif

#ifdef USE_MULTIVIEW
	combined_projected = combined_projection * vec4(vertex_interp, 1.0);
#endif

#ifdef MOTION_VECTORS
	screen_pos = VS_POSITION;
#endif

#if !defined(MODE_RENDER_DEPTH) && !defined(MODE_UNSHADED) && defined(USE_VERTEX_LIGHTING)
	diffuse_light_interp = vec4(0.0);
	specular_light_interp = vec4(0.0);

#ifdef USE_MULTIVIEW
	vec3 view = -normalize(vertex_interp - eye_offset);
	vec2 clip_pos = clamp((combined_projected.xy / combined_projected.w) * 0.5 + 0.5, 0.0, 1.0);
#else
	vec3 view = -normalize(vertex_interp);
	vec2 clip_pos = clamp((VS_POSITION.xy / VS_POSITION.w) * 0.5 + 0.5, 0.0, 1.0);
#endif

	uvec2 screen_size = uvec2(1.0 / scene_data.screen_pixel_size);
	uvec2 screen_pixel = clamp(uvec2(clip_pos * vec2(screen_size)), uvec2(0), screen_size - uvec2(1));
	uvec2 cluster_pos = screen_pixel >> implementation_data.cluster_shift;
	uint cluster_offset = (implementation_data.cluster_width * cluster_pos.y + cluster_pos.x) * (implementation_data.max_cluster_element_count_div_32 + 32);
	uint cluster_z = uint(clamp((-vertex_interp.z / scene_data.z_far) * 32.0, 0.0, 31.0));

	{ //omni lights

		uint cluster_omni_offset = cluster_offset;

		uint item_min;
		uint item_max;
		uint item_from;
		uint item_to;

		cluster_get_item_range(cluster_omni_offset + implementation_data.max_cluster_element_count_div_32 + cluster_z, item_min, item_max, item_from, item_to);

		for (uint i = item_from; i < item_to; i++) {
			uint mask = cluster_buffer.data[cluster_omni_offset + i];
			mask &= cluster_get_range_clip_mask(i, item_min, item_max);
			uint merged_mask = mask;

			while (merged_mask != 0) {
				uint bit = findMSB(merged_mask);
				merged_mask &= ~(1u << bit);
				uint light_index = 32 * i + bit;

				if (!bool(omni_lights.data[light_index].mask & instances.data[instance_index].layer_mask)) {
					continue; //not masked
				}

				if (omni_lights.data[light_index].bake_mode == LIGHT_BAKE_STATIC && bool(instances.data[instance_index].flags & INSTANCE_FLAGS_USE_LIGHTMAP)) {
					continue; // Statically baked light and object uses lightmap, skip
				}

				light_process_omni_vertex(light_index, vertex, view, normal, roughness,
						diffuse_light_interp.rgb, specular_light_interp.rgb);
			}
		}
	}

	{ //spot lights
		uint cluster_spot_offset = cluster_offset + implementation_data.cluster_type_size;

		uint item_min;
		uint item_max;
		uint item_from;
		uint item_to;

		cluster_get_item_range(cluster_spot_offset + implementation_data.max_cluster_element_count_div_32 + cluster_z, item_min, item_max, item_from, item_to);

		for (uint i = item_from; i < item_to; i++) {
			uint mask = cluster_buffer.data[cluster_spot_offset + i];
			mask &= cluster_get_range_clip_mask(i, item_min, item_max);
			uint merged_mask = mask;

			while (merged_mask != 0) {
				uint bit = findMSB(merged_mask);
				merged_mask &= ~(1u << bit);

				uint light_index = 32 * i + bit;

				if (!bool(spot_lights.data[light_index].mask & instances.data[instance_index].layer_mask)) {
					continue; //not masked
				}

				if (spot_lights.data[light_index].bake_mode == LIGHT_BAKE_STATIC && bool(instances.data[instance_index].flags & INSTANCE_FLAGS_USE_LIGHTMAP)) {
					continue; // Statically baked light and object uses lightmap, skip
				}

				light_process_spot_vertex(light_index, vertex, view, normal, roughness,
						diffuse_light_interp.rgb, specular_light_interp.rgb);
			}
		}
	}

	{ // Directional light.

		// We process the first directional light separately as it may have shadows.
		vec3 directional_diffuse = vec3(0.0);
		vec3 directional_specular = vec3(0.0);

		for (uint i = 0; i < scene_data.directional_light_count; i++) {
			if (!bool(directional_lights.data[i].mask & instances.data[instance_index].layer_mask)) {
				continue; // Not masked, skip.
			}

			if (directional_lights.data[i].bake_mode == LIGHT_BAKE_STATIC && bool(instances.data[instance_index].flags & INSTANCE_FLAGS_USE_LIGHTMAP)) {
				continue; // Statically baked light and object uses lightmap, skip.
			}
			if (i == 0) {
				light_compute_vertex(normal, directional_lights.data[0].direction, view,
						directional_lights.data[0].color * directional_lights.data[0].energy,
						true, roughness,
						directional_diffuse,
						directional_specular);
			} else {
				light_compute_vertex(normal, directional_lights.data[i].direction, view,
						directional_lights.data[i].color * directional_lights.data[i].energy,
						true, roughness,
						diffuse_light_interp.rgb,
						specular_light_interp.rgb);
			}
		}

		// Calculate the contribution from the shadowed light so we can scale the shadows accordingly.
		float diff_avg = dot(diffuse_light_interp.rgb, vec3(0.33333));
		float diff_dir_avg = dot(directional_diffuse, vec3(0.33333));
		if (diff_avg > 0.0) {
			diffuse_light_interp.a = diff_dir_avg / (diff_avg + diff_dir_avg);
		} else {
			diffuse_light_interp.a = 1.0;
		}

		diffuse_light_interp.rgb += directional_diffuse;

		float spec_avg = dot(specular_light_interp.rgb, vec3(0.33333));
		float spec_dir_avg = dot(directional_specular, vec3(0.33333));
		if (spec_avg > 0.0) {
			specular_light_interp.a = spec_dir_avg / (spec_avg + spec_dir_avg);
		} else {
			specular_light_interp.a = 1.0;
		}

		specular_light_interp.rgb += directional_specular;
	}

#endif //!defined(MODE_RENDER_DEPTH) && !defined(MODE_UNSHADED) && defined(USE_VERTEX_LIGHTING)

#ifdef MODE_RENDER_DEPTH
	if (bool(scene_data.flags & SCENE_DATA_FLAGS_USE_PANCAKE_SHADOWS)) {
		if (VS_POSITION.z >= 0.9999) {
			VS_POSITION.z = 0.9999;
		}
	}
#endif
#ifdef MODE_RENDER_MATERIAL
	if (bool(scene_data.flags & SCENE_DATA_FLAGS_USE_UV2_MATERIAL)) {
		vec2 uv_dest_attrib;
		if (uv_scale != vec4(0.0)) {
			uv_dest_attrib = (uv2_attrib.xy - 0.5) * uv_scale.zw;
		} else {
			uv_dest_attrib = uv2_attrib.xy;
		}

		vec2 uv_offset = unpackHalf2x16(draw_call.uv_offset);
		VS_POSITION.xy = (uv_dest_attrib + uv_offset) * 2.0 - 1.0;
		VS_POSITION.z = 0.00001;
		VS_POSITION.w = 1.0;
	}
#endif

#ifdef Z_CLIP_SCALE_USED
	if (!bool(scene_data.flags & SCENE_DATA_FLAGS_IN_SHADOW_PASS)) {
		VS_POSITION.z = mix(VS_POSITION.w, VS_POSITION.z, z_clip_scale);
	}
#endif

#ifdef POINT_SIZE_USED
	if (sc_emulate_point_size) {
		vec2 point_coords[6] = vec2[](
				vec2(0, 1),
				vec2(0, 0),
				vec2(1, 1),
				vec2(0, 0),
				vec2(1, 0),
				vec2(1, 1));

		vec2 point_coord = point_coords[VS_VERTEX_INDEX % 6];
		VS_POSITION.xy += (point_coord * 2.0 - 1.0) * (point_size / scene_data.viewport_size) * VS_POSITION.w;

#ifdef POINT_COORD_USED
		point_coord_interp = point_coord;
#endif
	} else {
		VS_POINT_SIZE = point_size;
	}
#endif
}

void _unpack_vertex_attributes(vec4 p_vertex_in, vec3 p_compressed_aabb_position, vec3 p_compressed_aabb_size,
#if defined(NORMAL_USED) || defined(TANGENT_USED)
		vec4 p_normal_in,
#ifdef NORMAL_USED
		out vec3 r_normal,
#endif
		out vec3 r_tangent,
		out vec3 r_binormal,
#endif
		out vec3 r_vertex) {

	r_vertex = p_vertex_in.xyz * p_compressed_aabb_size + p_compressed_aabb_position;
#ifdef NORMAL_USED
	r_normal = oct_to_vec3(p_normal_in.xy * 2.0 - 1.0);
#endif

#if defined(NORMAL_USED) || defined(TANGENT_USED)

	float binormal_sign;

	// This works because the oct value (0, 1) maps onto (0, 0, -1) which encodes to (1, 1).
	// Accordingly, if p_normal_in.z contains octahedral values, it won't equal (0, 1).
	if (p_normal_in.z > 0.0 || p_normal_in.w < 1.0) {
		// Uncompressed format.
		vec2 signed_tangent_attrib = p_normal_in.zw * 2.0 - 1.0;
		r_tangent = oct_to_vec3(vec2(signed_tangent_attrib.x, abs(signed_tangent_attrib.y) * 2.0 - 1.0));
		binormal_sign = sign(signed_tangent_attrib.y);
		r_binormal = normalize(cross(r_normal, r_tangent) * binormal_sign);
	} else {
		// Compressed format.
		float angle = p_vertex_in.w;
		binormal_sign = angle > 0.5 ? 1.0 : -1.0; // 0.5 does not exist in UNORM16, so values are either greater or smaller.
		angle = abs(angle * 2.0 - 1.0) * M_PI; // 0.5 is basically zero, allowing to encode both signs reliably.
		vec3 axis = r_normal;
		axis_angle_to_tbn(axis, angle, r_tangent, r_binormal, r_normal);
		r_binormal *= binormal_sign;
	}
#endif
}

#ifdef MOTION_PREVIOUS_VERTEX
// The instance's transform and its MultiMesh record (every field: the transform, colour and custom data) as last
// frame's.
bool previous_vertex_same_instance(uint p_instance_index) {
	mat3x4 pt = instances.data[p_instance_index].prev_transform;
	mat3x4 ct = instances.data[p_instance_index].transform;
	bool same = all(equal(pt[0], ct[0])) && all(equal(pt[1], ct[1])) && all(equal(pt[2], ct[2]));
#ifdef USE_DOUBLE_PRECISION
	same = same && all(equal(instances.data[p_instance_index].prev_model_precision.xyz, instances.data[p_instance_index].model_precision.xyz));
#endif
	if (sc_multimesh() && same && draw_call.multimesh_motion_vectors_previous_offset != draw_call.multimesh_motion_vectors_current_offset) {
		uint stride = multimesh_stride();
		uint o_prev = stride * (INSTANCE_INDEX + draw_call.multimesh_motion_vectors_previous_offset);
		uint o_cur = stride * (INSTANCE_INDEX + draw_call.multimesh_motion_vectors_current_offset);
		for (uint k = 0u; k < stride; k++) {
			same = same && all(equal(transforms.data[o_prev + k], transforms.data[o_cur + k]));
		}
	}
	return same;
}

// Last frame's clip position of PREVIOUS_VERTEX: the same transforms the previous-frame call applies after vertex()
// (last frame's instance transform, MultiMesh record and camera), in the same order, so a PREVIOUS_VERTEX equal to
// that call's VERTEX gives the same bits.
vec4 previous_vertex_clip(vec3 p_vertex, uint p_instance_index) {
	mat3x4 pt = instances.data[p_instance_index].prev_transform;
	mat4 model_matrix = transpose(mat4(pt[0], pt[1], pt[2], vec4(0.0, 0.0, 0.0, 1.0)));
	mat4 matrix = mat4(1.0);
	if (sc_multimesh()) {
		uint offset = multimesh_stride() * (INSTANCE_INDEX + draw_call.multimesh_motion_vectors_previous_offset);
		if (sc_multimesh_format_2d()) {
			matrix = mat4(transforms.data[offset + 0], transforms.data[offset + 1], vec4(0.0, 0.0, 1.0, 0.0), vec4(0.0, 0.0, 0.0, 1.0));
		} else {
			matrix = mat4(transforms.data[offset + 0], transforms.data[offset + 1], transforms.data[offset + 2], vec4(0.0, 0.0, 0.0, 1.0));
		}
		matrix = transpose(matrix);
#ifndef USE_DOUBLE_PRECISION
		model_matrix = model_matrix * matrix;
#endif
	}
	mat4 read_view_matrix = transpose(mat4(scene_data_block.prev_data.view_matrix[0],
			scene_data_block.prev_data.view_matrix[1],
			scene_data_block.prev_data.view_matrix[2],
			vec4(0.0, 0.0, 0.0, 1.0)));
#ifdef USE_DOUBLE_PRECISION
	// As vertex_shader(): the basis in single precision, the origins added in emulated doubles.
	mat4 inv_view_matrix = transpose(mat4(scene_data_block.prev_data.inv_view_matrix[0],
			scene_data_block.prev_data.inv_view_matrix[1],
			scene_data_block.prev_data.inv_view_matrix[2],
			vec4(0.0, 0.0, 0.0, 1.0)));
	vec3 model_precision = instances.data[p_instance_index].prev_model_precision.xyz;
	mat4 modelview = read_view_matrix * model_matrix;
	vec3 model_origin = model_matrix[3].xyz;
	if (sc_multimesh()) {
		modelview = modelview * matrix;
		vec3 instance_origin = mat3(model_matrix) * matrix[3].xyz;
		model_origin = double_add_vec3(model_origin, model_precision, instance_origin, vec3(0.0), model_precision);
	}
	vec3 temp_precision;
	modelview[3].xyz = double_add_vec3(model_origin, model_precision, inv_view_matrix[3].xyz, scene_data_block.prev_data.inv_view_precision.xyz, temp_precision);
	modelview[3].xyz = mat3(read_view_matrix) * modelview[3].xyz;
#else
	mat4 modelview = read_view_matrix * model_matrix;
#endif
#ifdef USE_MULTIVIEW
	mat4 projection_matrix = scene_data_block.prev_data.projection_matrix_view[ViewIndex];
#else
	mat4 projection_matrix = scene_data_block.prev_data.projection_matrix;
#endif
	return projection_matrix * vec4((modelview * vec4(p_vertex, 1.0)).xyz, 1.0);
}
#endif

void vertex_stage_main() {
#ifdef MODE_VISIBILITY_IDS
	uint visibility_key = 0u;
#endif
	{
		// The pad holds 1 + the draw's cull list offset (RenderForwardClustered::_fill_instance_data()), 0: none.
		// Each entry: the record's index, its visibility range fade in the top byte (multimesh_cull.glsl, step 4).
		uint cull_list = floatBitsToUint(instances.data[draw_call.instance_index].compressed_aabb_position_pad.w);
		uint cull_entry = (sc_multimesh() && cull_list != 0u) ? cull_lists.data[cull_list - 1u + uint(RAW_INSTANCE_INDEX)] : 0u;
		vertex_instance_index = (sc_multimesh() && cull_list != 0u) ? int(cull_entry & 0xFFFFFFu) : RAW_INSTANCE_INDEX;
		vertex_record_fade = cull_entry >> 24u;
#ifdef MODE_VISIBILITY_IDS
		// A GPU-culled record's key: its slot in the job's list region (draw's list start + record), unique per job
		// and band. The visible-record filter (multimesh_cull.glsl, step 5j) marks what reached a pixel.
		visibility_key = (sc_multimesh() && cull_list != 0u) ? (0x80000000u | (cull_list - 1u + uint(vertex_instance_index))) : 0u;
#endif
	}
	uint instance_index = draw_call.instance_index;
	if (!sc_multimesh()) {
		instance_index += INSTANCE_INDEX;
	}

	// The record's fade goes to the fragment in the top byte (instance data indices stay far below 2^24).
	instance_index_interp = instance_index | (vertex_record_fade << 24u);
#ifdef MODE_VISIBILITY_IDS
	visibility_record_interp = visibility_key;
#endif

	// This frame's vertex first: the one-call path compares it with last frame's.
	vec3 vertex;
#ifdef NORMAL_USED
	vec3 normal;
#endif
#if defined(NORMAL_USED) || defined(TANGENT_USED)
	vec3 tangent;
	vec3 binormal;
#endif

	_unpack_vertex_attributes(
			vertex_angle_attrib,
			instances.data[instance_index].compressed_aabb_position_pad.xyz,
			instances.data[instance_index].compressed_aabb_size_pad.xyz,
#if defined(NORMAL_USED) || defined(TANGENT_USED)
			axis_tangent_attrib,
#ifdef NORMAL_USED
			normal,
#endif
			tangent,
			binormal,
#endif
			vertex);

#ifdef MOTION_VECTORS
	// Previous vertex.
	vec3 prev_vertex;
#ifdef NORMAL_USED
	vec3 prev_normal;
#endif
#if defined(NORMAL_USED) || defined(TANGENT_USED)
	vec3 prev_tangent;
	vec3 prev_binormal;
#endif

	_unpack_vertex_attributes(
			previous_vertex_attrib,
			instances.data[instance_index].compressed_aabb_position_pad.xyz,
			instances.data[instance_index].compressed_aabb_size_pad.xyz,

#if defined(NORMAL_USED) || defined(TANGENT_USED)
			previous_normal_attrib,
#ifdef NORMAL_USED
			prev_normal,
#endif
			prev_tangent,
			prev_binormal,
#endif
			prev_vertex);

#ifdef MOTION_PREVIOUS_VERTEX
	// One call (step 3g): where nothing but time and the camera changed since last frame (the same vertex stream, so no
	// skinning or blend shape moved it; the same instance transform; the same MultiMesh record, so its buffer was not
	// rewritten), the material's PREVIOUS_VERTEX gives last frame's position and the previous-frame call is skipped.
	// vertex() then sees this frame's MODEL_MATRIX and INSTANCE_CUSTOM, which are last frame's too. Anything else
	// takes the two calls, as before.
	global_previous_vertex_wanted = bool(scene_data_block.data.flags & SCENE_DATA_FLAGS_MOTION_PREVIOUS_VERTEX) && prev_vertex == vertex && previous_vertex_same_instance(instance_index);
	if (!global_previous_vertex_wanted)
#endif
	{
		global_time = scene_data_block.prev_data.time;
		global_previous_frame = true;
		vertex_shader(prev_vertex,
#ifdef NORMAL_USED
				prev_normal,
#endif
#ifdef TANGENT_USED
				prev_tangent,
				prev_binormal,
#endif
				instance_index, draw_call.multimesh_motion_vectors_previous_offset, scene_data_block.prev_data, instances.data[instance_index].prev_transform,
#ifdef USE_DOUBLE_PRECISION
				instances.data[instance_index].prev_model_precision.xyz,
#endif
				prev_screen_position);
	}
#else
	// Unused output.
	vec4 screen_position;
#endif

	// Current vertex.
	global_time = scene_data_block.data.time;
	global_prev_time = scene_data_block.prev_data.time;
	global_previous_frame = false;
	vertex_shader(vertex,
#ifdef NORMAL_USED
			normal,
#endif
#ifdef TANGENT_USED
			tangent,
			binormal,
#endif
			instance_index, draw_call.multimesh_motion_vectors_current_offset, scene_data_block.data, instances.data[instance_index].transform,
#ifdef USE_DOUBLE_PRECISION
			instances.data[instance_index].model_precision.xyz,
#endif

			screen_position);
#ifdef MOTION_PREVIOUS_VERTEX
	if (global_previous_vertex_wanted) {
		prev_screen_position = previous_vertex_clip(global_previous_vertex, instance_index);
	}
#endif
}

