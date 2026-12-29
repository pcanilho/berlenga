#[vertex]

#version 450

#VERSION_DEFINES

// render_mode shade_once (docs/ideas/shade-once.md): the lightmap version, which such a surface has no use for, keeps the
// varyings of the nearest surface in textures, and the color version shades each pixel once from them.
#if defined(SHADE_ONCE_USED) && defined(USE_LIGHTMAP)
#undef USE_LIGHTMAP
#define SHADE_ONCE_WRITE
#endif

/* Include half precision types. */
#include "../half_inc.glsl"

/* Include our forward mobile UBOs definitions etc. */
#include "../billboard_inc.glsl"
#include "scene_forward_mobile_inc.glsl"

#define SHADER_IS_SRGB false
#define SHADER_SPACE_FAR 0.0

#ifdef SHADOW_PASS
#define IN_SHADOW_PASS true
#else
#define IN_SHADOW_PASS false
#endif
// IN_BAKE_PASS: render_material()'s bake pass (scenario_bake_material), where BAKE_OUTPUT0..3 go to the attachments
// (the terrain virtual texture's pages), as on Forward+.
#ifdef MODE_RENDER_MATERIAL
#define SHADER_IN_BAKE_PASS sc_bake_pass()
#else
#define SHADER_IN_BAKE_PASS false
#endif
// IN_DEPTH_ONLY_PASS: a pass that keeps only depth (shadow maps, the depth prepass), as on Forward+.
#if defined(MODE_RENDER_DEPTH) && !defined(MODE_RENDER_MATERIAL) && !defined(MODE_RENDER_SDF)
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
layout(location = 0) in vec4 vertex_angle_attrib;

//only for pure render depth when normal is not used

#ifdef NORMAL_USED
// Contains Normal/Axis in RG, can contain tangent in BA.
layout(location = 1) in vec4 axis_tangent_attrib;
#endif

// Location 2 is unused.

#if defined(COLOR_USED)
layout(location = 3) in vec4 color_attrib;
#endif

#ifdef UV_USED
layout(location = 4) in vec2 uv_attrib;
#endif

#if defined(UV2_USED) || defined(USE_LIGHTMAP) || defined(MODE_RENDER_MATERIAL)
layout(location = 5) in vec2 uv2_attrib;
#endif // MODE_RENDER_MATERIAL

#if defined(CUSTOM0_USED)
layout(location = 6) in vec4 custom0_attrib;
#endif

#if defined(CUSTOM1_USED)
layout(location = 7) in vec4 custom1_attrib;
#endif

#if defined(CUSTOM2_USED)
layout(location = 8) in vec4 custom2_attrib;
#endif

#if defined(CUSTOM3_USED)
layout(location = 9) in vec4 custom3_attrib;
#endif

#if defined(BONES_USED) || defined(USE_PARTICLE_TRAILS)
layout(location = 10) in uvec4 bone_attrib;
#endif

#if defined(WEIGHTS_USED) || defined(USE_PARTICLE_TRAILS)
layout(location = 11) in vec4 weight_attrib;
#endif

#if defined(MODE_RENDER_MOTION_VECTORS)
layout(location = 12) in vec4 previous_vertex_attrib;

#if defined(NORMAL_USED) || defined(TANGENT_USED)
layout(location = 13) in vec4 previous_normal_attrib;
#endif

#endif // MODE_RENDER_MOTION_VECTORS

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

layout(location = 0) out vec3 vertex_interp;

#ifdef NORMAL_USED
layout(location = 1) out vec3 normal_interp;
#endif

#if defined(COLOR_USED)
layout(location = 2) out vec4 color_interp;
#endif

#ifdef UV_USED
layout(location = 3) out vec2 uv_interp;
#endif

#if defined(UV2_USED) || defined(USE_LIGHTMAP)
layout(location = 4) out vec2 uv2_interp;
#endif

#if defined(TANGENT_USED) || defined(NORMAL_MAP_USED) || defined(BENT_NORMAL_MAP_USED) || defined(LIGHT_ANISOTROPY_USED)
layout(location = 5) out vec3 tangent_interp;
layout(location = 6) out vec3 binormal_interp;
#endif
#if !defined(MODE_RENDER_DEPTH) && !defined(MODE_UNSHADED) && defined(USE_VERTEX_LIGHTING)
layout(location = 7) out vec4 diffuse_light_interp;
layout(location = 8) out vec4 specular_light_interp;

#include "../scene_forward_vertex_lights_inc.glsl"
#endif // !defined(MODE_RENDER_DEPTH) && !defined(MODE_UNSHADED) && defined(USE_VERTEX_LIGHTING)
#ifdef MATERIAL_UNIFORMS_USED
/* clang-format off */
layout(set = MATERIAL_UNIFORM_SET, binding = 0, std140) uniform MaterialUniforms {
#MATERIAL_UNIFORMS
} material;
/* clang-format on */
#endif

#ifdef MODE_DUAL_PARABOLOID

layout(location = 9) out float dp_clip;

#endif

// MultiMesh culling per view (docs/ideas/mobile-multimesh-culling.md, multimesh_cull.glsl): a culled draw's
// instances are the survivors of its view, listed by record with the record's range fade in the top byte. The list
// offset + 1 rides in the instance data's compressed_aabb_position_pad.w (0: not culled).
layout(set = 1, binding = 36, std430) restrict readonly buffer CullLists {
	uint data[];
}
cull_lists;

int vertex_instance_index;
// SHADOW_TEXEL: only where the cull thins the records (cull_list_resolve()): a draw without a list draws every one, and a
// material that widened them for the ones left out would cast several times the shadow.
float global_shadow_texel = 0.0;
// The record's visibility range fade (multimesh_cull.glsl, step 4) for the fragment's dither: bit 7 fades in, bits
// 0-6 the share faded, 0 none.
layout(location = 10) flat out uint record_fade_interp;

#ifdef ASSEMBLY_PARTS_SUPPORTED
// A mesh part under MultiMesh records: the part record this instance draws, and the scale its thinning gives it
// (sqrt(part records / kept), MeshStorage::assembly_thin_parts()).
uint vertex_assembly_part = 0u;
float vertex_assembly_scale = 1.0;
#endif

// The record a culled draw's instance draws, and its fade (Forward+'s scene_forward_clustered_vertex_inc.glsl).
void cull_list_resolve() {
	uint record_slot = uint(RAW_INSTANCE_INDEX);
	uint cull_list = sc_multimesh() ? floatBitsToUint(instances.data[draw_call.instance_index].compressed_aabb_position_pad.w) : 0u;
#ifdef ASSEMBLY_PARTS_SUPPORTED
	uint parts = ASSEMBLY_PART_COUNT;
	if (parts != 0u) {
		// Parts tested one by one: the draw's instances are a list of the slots of those that show (multimesh_cull.glsl's
		// PART_LIST_FLAG).
		if (cull_list != 0u && (record_slot & 0x80000000u) != 0u) {
			record_slot = cull_lists.data[record_slot & 0x7FFFFFFFu];
		}
		// Records x part records instances: the record's slot, then the part. The draw's first instance is its band's first
		// slot times every part record, each record drawing the first assembly_band_parts of them.
		uint kept = max(draw_call.assembly_band_parts, 1u);
		uint rel = record_slot - draw_call.assembly_band_base * parts;
		record_slot = draw_call.assembly_band_base + rel / kept;
		vertex_assembly_part = rel % kept;
		vertex_assembly_scale = sqrt(float(parts) / float(kept));
	}
#endif
	uint entry = cull_list != 0u ? cull_lists.data[cull_list - 1u + record_slot] : 0u;
	vertex_instance_index = int(cull_list != 0u ? entry & 0xFFFFFFu : record_slot);
	record_fade_interp = entry >> 24u;
	global_shadow_texel = cull_list != 0u ? scene_data_block.data.shadow_texel : 0.0;
}

// INSTANCE_STATE_VALID, INSTANCE_STATE_n: this frame's state of the MultiMesh record drawn (instance_state.glsl).
#ifdef MODE_RENDER_MOTION_VECTORS
float global_time = 0.0; // TIME: last frame's in the previous call.
bool global_previous_frame = false; // PREVIOUS_FRAME: vertex() runs for last frame.
bool instance_state_current = true; // The previous call works its values out itself.
#else
#define global_time scene_data_block.data.time
#define global_previous_frame false
const bool instance_state_current = true;
#endif

bool instance_state_valid() {
#ifdef INSTANCE_STATE_SUPPORTED
	return sc_instance_state_per() != 0u && instance_state_current;
#else
	return false;
#endif
}

vec4 instance_state_read(uint p_index) {
#ifdef INSTANCE_STATE_SUPPORTED
	if (p_index < sc_instance_state_per() && instance_state_current) {
		return instance_states.data[1u + uint(INSTANCE_INDEX) * sc_instance_state_per() + p_index];
	}
#endif
	return vec4(0.0);
}

#if defined(MODE_RENDER_MOTION_VECTORS)
layout(location = 12) out highp vec4 screen_position;
layout(location = 13) out highp vec4 prev_screen_position;
#endif

#ifdef USE_MULTIVIEW
#extension GL_EXT_multiview : enable
#endif

// As the fragment stage's: a screen or depth texture read in vertex() too, with dynamic resolution.
vec2 part_uv(vec2 uv) {
	const vec2 share = vec2(scene_data_block.data.buffer_uv_scale_x, scene_data_block.data.buffer_uv_scale_y);
	if (any(lessThan(share, vec2(1.0)))) {
		return min(uv, 1.0 - 0.5 * scene_data_block.data.screen_pixel_size) * share;
	}
	return uv;
}

#ifdef USE_MULTIVIEW
#define ViewIndex gl_ViewIndex
vec3 multiview_uv(vec2 uv) {
	return vec3(part_uv(uv), ViewIndex);
}
ivec3 multiview_uv(ivec2 uv) {
	return ivec3(uv, int(ViewIndex));
}
#else // USE_MULTIVIEW
#define ViewIndex 0
vec2 multiview_uv(vec2 uv) {
	return part_uv(uv);
}
ivec2 multiview_uv(ivec2 uv) {
	return uv;
}
#endif // !USE_MULTIVIEW

#if defined(POINT_SIZE_USED) && defined(POINT_COORD_USED)
layout(location = 14) out vec2 point_coord_interp;
#endif

invariant gl_Position;

#GLOBALS

#define scene_data scene_data_block.data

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

#if defined(NORMAL_USED) || defined(TANGENT_USED) || defined(NORMAL_MAP_USED) || defined(BENT_NORMAL_MAP_USED) || defined(LIGHT_ANISOTROPY_USED)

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

vec3 previous_vertex_unused; // PREVIOUS_VERTEX: no one-call motion vectors in this renderer.

void vertex_shader(in vec3 vertex,
#ifdef NORMAL_USED
		in vec3 normal_highp,
#endif
#if defined(NORMAL_USED) || defined(TANGENT_USED)
		in vec3 tangent_highp,
		in vec3 binormal_highp,
#endif
		in uint instance_index, in uint multimesh_offset, in mat3x4 in_model_matrix,
#ifdef USE_DOUBLE_PRECISION
		in vec3 model_precision,
		in vec3 view_precision,
#endif
#ifdef MODE_DUAL_PARABOLOID
		in float dual_paraboloid_side,
		in float z_far,
#endif
#if defined(MODE_RENDER_DEPTH) || defined(MODE_RENDER_MATERIAL)
		in uint scene_flags,
#endif
		in mat4 projection_matrix,
		in mat4 inv_projection_matrix,
#ifdef USE_MULTIVIEW
		in vec4 scene_eye_offset,
#endif
		in mat3x4 in_view_matrix,
		in mat3x4 in_inv_view_matrix,
		in vec2 viewport_size,
		in uint scene_directional_light_count,
		out vec4 screen_position_output) {
	vec4 instance_custom = vec4(0.0);
#if defined(COLOR_USED)
	vec4 color_highp = color_attrib;
#endif

	mat4 inv_view_matrix = transpose(mat4(in_inv_view_matrix[0],
			in_inv_view_matrix[1],
			in_inv_view_matrix[2],
			vec4(0.0, 0.0, 0.0, 1.0)));

	mat4 model_matrix = transpose(mat4(in_model_matrix[0],
			in_model_matrix[1],
			in_model_matrix[2],
			vec4(0.0, 0.0, 0.0, 1.0)));

	mat3 model_normal_matrix;
	if (bool(instances.data[instance_index].flags & INSTANCE_FLAGS_NON_UNIFORM_SCALE)) {
		model_normal_matrix = transpose(inverse(mat3(model_matrix)));
	} else {
		model_normal_matrix = mat3(model_matrix);
	}

	mat4 matrix;
	mat4 read_model_matrix = model_matrix;
	// ASSEMBLY_MATRIX, ASSEMBLY_CUSTOM: the plant (assembly) a vertex belongs to, in world space, and its custom data. A
	// mesh part's are its owner's: the instance (a single instance's part), or the instance times the MultiMesh record it
	// is drawn under. Any other draw is its own assembly: MODEL_MATRIX, INSTANCE_CUSTOM.
	mat4 assembly_matrix = model_matrix;
	// ASSEMBLY_PART_MATRIX: a part record's own transform, in its owner's space. Identity for any other draw.
	mat4 assembly_part_matrix = mat4(1.0);
	vec4 assembly_custom = vec4(0.0);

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
		// Four of a vertex's weights: less than 1 in all on a mesh that has eight.
		float weight_total = max(matrix[3].w, 1e-6);
		matrix /= weight_total;
#ifdef COLOR_USED
		pcolor /= weight_total;
#endif

		instance_custom = transforms.data[offset + 4];
		assembly_matrix = model_matrix * transpose(matrix);
		assembly_custom = instance_custom;

#ifdef COLOR_USED
		color_highp *= pcolor;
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
			color_highp *= transforms.data[offset];
#endif
			offset += 1;
		}

		if (sc_multimesh_has_custom_data()) {
			instance_custom = transforms.data[offset];
		}

		if (ASSEMBLY_OWNER_SINGLE) {
			assembly_part_matrix = transpose(matrix);
		} else {
			assembly_matrix = model_matrix * transpose(matrix);
			assembly_custom = instance_custom;
		}
#ifdef ASSEMBLY_PARTS_SUPPORTED
		if (ASSEMBLY_PART_COUNT != 0u) {
			// Under the record: owner space to the record's, then the part record's own colour and custom data. A thinned
			// part grows about its own origin (the rows' w).
			uint o = vertex_assembly_part * ASSEMBLY_PART_STRIDE;
			vec4 k = vec4(vec3(vertex_assembly_scale), 1.0);
			mat4 part_rows = mat4(assembly_parts.data[o + 0u] * k, assembly_parts.data[o + 1u] * k, assembly_parts.data[o + 2u] * k, vec4(0.0, 0.0, 0.0, 1.0));
			assembly_part_matrix = transpose(part_rows);
			matrix = part_rows * matrix;
			o += 3u;
			if (ASSEMBLY_PART_HAS_COLOR) {
#ifdef COLOR_USED
				color_highp *= assembly_parts.data[o];
#endif
				o += 1u;
			}
			instance_custom = ASSEMBLY_PART_HAS_CUSTOM ? assembly_parts.data[o] : vec4(0.0);
		}
#endif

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
	vec3 eye_offset = scene_eye_offset.xyz;
#else
	vec3 eye_offset = vec3(0.0, 0.0, 0.0);
#endif // USE_MULTIVIEW

//using world coordinates
#if !defined(SKIP_TRANSFORM_USED) && defined(VERTEX_WORLD_COORDS_USED)

	vertex = (model_matrix * vec4(vertex, 1.0)).xyz;

#ifdef NORMAL_USED
	normal_highp = model_normal_matrix * normal_highp;
#endif

#if defined(TANGENT_USED) || defined(NORMAL_MAP_USED) || defined(BENT_NORMAL_MAP_USED) || defined(LIGHT_ANISOTROPY_USED)

	tangent_highp = model_normal_matrix * tangent_highp;
	binormal_highp = model_normal_matrix * binormal_highp;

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
// RT_KEEP_0 to 2: only the path tracer's captures and rest records read them.
#ifdef RT_KEEP_USED
	uvec4 rt_keep_0 = uvec4(0u);
	uvec4 rt_keep_1 = uvec4(0u);
	uvec4 rt_keep_2 = uvec4(0u);
#endif

	float roughness_highp = 1.0;

	mat4 read_view_matrix = transpose(mat4(in_view_matrix[0],
			in_view_matrix[1],
			in_view_matrix[2],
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
#ifdef DISPLACEMENT_USED
	float displacement = 0.0;
#endif

#ifdef BILLBOARD_RENDER_MODE_USED
	billboard_apply_render_modes(modelview, modelview_normal, read_view_matrix, scene_data.main_cam_inv_view_matrix, inv_view_matrix, projection_matrix, instance_custom, OUTPUT_IS_MULTIVIEW);
#endif

	{
#CODE : VERTEX
	}

#ifdef DISPLACEMENT_USED
	// DISPLACEMENT raises the point along its normal, in vertex()'s space (the path tracer dices it finer).
	vertex += normalize(normal_highp) * displacement;
#endif

#if defined(COLOR_USED)
	color_interp = hvec4(color_highp);
#endif

	half roughness = half(roughness_highp);

// using local coordinates (default)
#if !defined(SKIP_TRANSFORM_USED) && !defined(VERTEX_WORLD_COORDS_USED)

	vertex = (modelview * vec4(vertex, 1.0)).xyz;

#ifdef NORMAL_USED
	normal_highp = modelview_normal * normal_highp;
#endif

#if defined(TANGENT_USED) || defined(NORMAL_MAP_USED) || defined(BENT_NORMAL_MAP_USED) || defined(LIGHT_ANISOTROPY_USED)

	binormal_highp = modelview_normal * binormal_highp;
	tangent_highp = modelview_normal * tangent_highp;
#endif
#endif // !defined(SKIP_TRANSFORM_USED) && !defined(VERTEX_WORLD_COORDS_USED)

//using world coordinates
#if !defined(SKIP_TRANSFORM_USED) && defined(VERTEX_WORLD_COORDS_USED)

	vertex = (read_view_matrix * vec4(vertex, 1.0)).xyz;
#ifdef NORMAL_USED
	normal_highp = (read_view_matrix * vec4(normal_highp, 0.0)).xyz;
#endif

#if defined(TANGENT_USED) || defined(NORMAL_MAP_USED) || defined(BENT_NORMAL_MAP_USED) || defined(LIGHT_ANISOTROPY_USED)
	binormal_highp = (read_view_matrix * vec4(binormal_highp, 0.0)).xyz;
	tangent_highp = (read_view_matrix * vec4(tangent_highp, 0.0)).xyz;
#endif
#endif

	vertex_interp = vertex;

	// Normalize TBN vectors before interpolation, per MikkTSpace.
	// See: http://www.mikktspace.com/
#ifdef NORMAL_USED
	normal_interp = hvec3(normalize(normal_highp));
#endif

#if defined(TANGENT_USED) || defined(NORMAL_MAP_USED) || defined(LIGHT_ANISOTROPY_USED) || defined(BENT_NORMAL_MAP_USED)
	tangent_interp = hvec3(normalize(tangent_highp));
	binormal_interp = hvec3(normalize(binormal_highp));
#endif

// VERTEX LIGHTING
#if !defined(MODE_RENDER_DEPTH) && !defined(MODE_UNSHADED) && defined(USE_VERTEX_LIGHTING)
	hvec3 normal = hvec3(normal_interp);

#ifdef USE_MULTIVIEW
	hvec3 view = hvec3(-normalize(vertex_interp - eye_offset));
#else
	hvec3 view = hvec3(-normalize(vertex_interp));
#endif

	hvec4 diffuse_light = hvec4(0.0);
	hvec4 specular_light = hvec4(0.0);

	uint omni_light_count = sc_omni_lights(8);
	uvec2 omni_light_indices = instances.data[instance_index].omni_lights;
	for (uint i = 0; i < omni_light_count; i++) {
		uint light_index = (i > 3) ? ((omni_light_indices.y >> ((i - 4) * 8)) & 0xFF) : ((omni_light_indices.x >> (i * 8)) & 0xFF);
		if (i > 0 && light_index == 0xFF) {
			break;
		}

		light_process_omni_vertex(light_index, vertex, view, normal, roughness, diffuse_light.rgb, specular_light.rgb);
	}

	uint spot_light_count = sc_spot_lights(8);
	uvec2 spot_light_indices = instances.data[instance_index].spot_lights;
	for (uint i = 0; i < spot_light_count; i++) {
		uint light_index = (i > 3) ? ((spot_light_indices.y >> ((i - 4) * 8)) & 0xFF) : ((spot_light_indices.x >> (i * 8)) & 0xFF);
		if (i > 0 && light_index == 0xFF) {
			break;
		}

		light_process_spot_vertex(light_index, vertex, view, normal, roughness, diffuse_light.rgb, specular_light.rgb);
	}

	uint directional_lights_count = sc_directional_lights(scene_directional_light_count);
	if (directional_lights_count > 0) {
		// We process the first directional light separately as it may have shadows.
		hvec3 directional_diffuse = hvec3(0.0);
		hvec3 directional_specular = hvec3(0.0);

		for (uint i = 0; i < directional_lights_count; i++) {
			if (!bool(directional_lights.data[i].mask & instances.data[instance_index].layer_mask)) {
				continue; // Not masked, skip.
			}

			if (directional_lights.data[i].bake_mode == LIGHT_BAKE_STATIC && bool(instances.data[instance_index].flags & INSTANCE_FLAGS_USE_LIGHTMAP)) {
				continue; // Statically baked light and object uses lightmap, skip.
			}
			if (i == 0) {
				light_compute_vertex(normal, hvec3(directional_lights.data[0].direction), view,
						hvec3(directional_lights.data[0].color * directional_lights.data[0].energy),
						true, roughness,
						directional_diffuse,
						directional_specular);
			} else {
				light_compute_vertex(normal, hvec3(directional_lights.data[i].direction), view,
						hvec3(directional_lights.data[i].color * directional_lights.data[i].energy),
						true, roughness,
						diffuse_light.rgb,
						specular_light.rgb);
			}
		}

		// Calculate the contribution from the shadowed light so we can scale the shadows accordingly.
		half diff_avg = dot(diffuse_light.rgb, hvec3(0.33333));
		half diff_dir_avg = dot(directional_diffuse, hvec3(0.33333));
		if (diff_avg > half(0.0)) {
			diffuse_light.a = diff_dir_avg / (diff_avg + diff_dir_avg);
		} else {
			diffuse_light.a = half(1.0);
		}

		diffuse_light.rgb += directional_diffuse;

		half spec_avg = dot(specular_light.rgb, hvec3(0.33333));
		half spec_dir_avg = dot(directional_specular, hvec3(0.33333));
		if (spec_avg > half(0.0)) {
			specular_light.a = spec_dir_avg / (spec_avg + spec_dir_avg);
		} else {
			specular_light.a = half(1.0);
		}

		specular_light.rgb += directional_specular;
	}

	diffuse_light_interp = hvec4(diffuse_light);
	specular_light_interp = hvec4(specular_light);

#endif //!defined(MODE_RENDER_DEPTH) && !defined(MODE_UNSHADED) && defined(USE_VERTEX_LIGHTING)

#ifdef MODE_RENDER_DEPTH

#ifdef MODE_DUAL_PARABOLOID

	vertex_interp.z *= dual_paraboloid_side;

	dp_clip = vertex_interp.z; //this attempts to avoid noise caused by objects sent to the other parabolloid side due to bias

	//for dual paraboloid shadow mapping, this is the fastest but least correct way, as it curves straight edges

	vec3 vtx = vertex_interp;
	float distance = length(vtx);
	vtx = normalize(vtx);
	vtx.xy /= 1.0 - vtx.z;
	vtx.z = (distance / z_far);
	vtx.z = vtx.z * 2.0 - 1.0;
	vertex_interp = vtx;

#endif

#endif //MODE_RENDER_DEPTH

#ifdef OVERRIDE_POSITION
	gl_Position = position;
#else
	gl_Position = projection_matrix * vec4(vertex_interp, 1.0);
#endif // OVERRIDE_POSITION

#if defined(Z_CLIP_SCALE_USED) && !defined(SHADOW_PASS)
	gl_Position.z = mix(gl_Position.w, gl_Position.z, z_clip_scale);
#endif

#if defined(MODE_RENDER_DEPTH) && defined(THIN_SHADOW_CASTER)
	// Towards a directional shadow pass's light (orthogonal, so nothing moves sideways); 0 in every other pass.
	gl_Position.z += projection_matrix[2][2] * scene_data_block.data.thin_caster_push;
#endif
#ifdef MODE_RENDER_DEPTH
	if (bool(scene_flags & SCENE_DATA_FLAGS_USE_PANCAKE_SHADOWS)) {
		if (gl_Position.z >= 0.9999) {
			gl_Position.z = 0.9999;
		}
	}
#endif // MODE_RENDER_DEPTH
#ifdef MODE_RENDER_MATERIAL
	if (bool(scene_flags & SCENE_DATA_FLAGS_USE_UV2_MATERIAL)) {
		vec2 uv_dest_attrib;
		if (uv_scale != vec4(0.0)) {
			uv_dest_attrib = (uv2_attrib.xy - 0.5) * uv_scale.zw;
		} else {
			uv_dest_attrib = uv2_attrib.xy;
		}

		vec2 uv_offset = unpackHalf2x16(draw_call.uv_offset);
		gl_Position.xy = (uv_dest_attrib + uv_offset) * 2.0 - 1.0;
		gl_Position.z = 0.00001;
		gl_Position.w = 1.0;
	}
#endif // MODE_RENDER_MATERIAL
#ifdef MODE_RENDER_MOTION_VECTORS
	screen_position_output = gl_Position;
#endif // MODE_RENDER_MOTION_VECTORS

#ifdef POINT_SIZE_USED
	if (sc_emulate_point_size) {
		vec2 point_coords[6] = vec2[](
				vec2(0, 1),
				vec2(0, 0),
				vec2(1, 1),
				vec2(0, 0),
				vec2(1, 0),
				vec2(1, 1));

		vec2 point_coord = point_coords[gl_VertexIndex % 6];
		gl_Position.xy += (point_coord * 2.0 - 1.0) * (point_size / scene_data.viewport_size) * gl_Position.w;

#ifdef POINT_COORD_USED
		point_coord_interp = point_coord;
#endif
	} else {
		gl_PointSize = point_size;
	}
#endif
}

void main() {
#if defined(SHADE_ONCE_USED) && !defined(MODE_RENDER_DEPTH) && !defined(USE_MULTIVIEW) && !defined(SHADE_ONCE_WRITE)
	if (sc_shade_once()) {
		// One triangle over the screen, in front of everything: main() of the fragment stage tests the kept depth.
		record_fade_interp = 0u;
		vertex_interp = vec3(0.0);
		gl_Position = vec4(vec2((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2) * 2.0 - 1.0, 1.0, 1.0);
		return;
	}
#endif
	cull_list_resolve();
#if defined(MODE_RENDER_MOTION_VECTORS)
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
			instances.data[draw_call.instance_index].compressed_aabb_position_pad.xyz,
			instances.data[draw_call.instance_index].compressed_aabb_size_pad.xyz,
#if defined(NORMAL_USED) || defined(TANGENT_USED)
			previous_normal_attrib,
#ifdef NORMAL_USED
			prev_normal,
#endif
			prev_tangent,
			prev_binormal,
#endif
			prev_vertex);

	instance_state_current = false;
	global_previous_frame = true;
	global_time = scene_data_block.prev_data.time;
	vertex_shader(prev_vertex,
#ifdef NORMAL_USED
			prev_normal,
#endif
#if defined(NORMAL_USED) || defined(TANGENT_USED)
			prev_tangent,
			prev_binormal,
#endif
			draw_call.instance_index, draw_call.multimesh_motion_vectors_previous_offset, instances.data[draw_call.instance_index].prev_transform,
#ifdef USE_DOUBLE_PRECISION
			instances.data[draw_call.instance_index].prev_model_precision.xyz,
			scene_data_block.prev_data.inv_view_precision,
#endif

#ifdef MODE_DUAL_PARABOLOID
			scene_data_block.prev_data.dual_paraboloid_side,
			scene_data_block.prev_data.z_far,
#endif
#if defined(MODE_RENDER_DEPTH) || defined(MODE_RENDER_MATERIAL)
			scene_data_block.prev_data.flags,
#endif
#ifdef USE_MULTIVIEW
			scene_data_block.prev_data.projection_matrix_view[ViewIndex],
			scene_data_block.prev_data.inv_projection_matrix_view[ViewIndex],
			scene_data_block.prev_data.eye_offset[ViewIndex],
#else
			scene_data_block.prev_data.projection_matrix,
			scene_data_block.prev_data.inv_projection_matrix,
#endif
			scene_data_block.prev_data.view_matrix,
			scene_data_block.prev_data.inv_view_matrix,
			scene_data_block.prev_data.viewport_size,
			scene_data_block.prev_data.directional_light_count,
			prev_screen_position);
	instance_state_current = true;
	global_previous_frame = false;
	global_time = scene_data_block.data.time;
#else
	// Unused output.
	vec4 screen_position;
#endif // MODE_RENDER_MOTION_VECTORS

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
			instances.data[draw_call.instance_index].compressed_aabb_position_pad.xyz,
			instances.data[draw_call.instance_index].compressed_aabb_size_pad.xyz,
#if defined(NORMAL_USED) || defined(TANGENT_USED)
			axis_tangent_attrib,
#ifdef NORMAL_USED
			normal,
#endif
			tangent,
			binormal,
#endif
			vertex);

	vertex_shader(vertex,
#ifdef NORMAL_USED
			normal,
#endif
#if defined(NORMAL_USED) || defined(TANGENT_USED)
			tangent,
			binormal,
#endif
			draw_call.instance_index, draw_call.multimesh_motion_vectors_current_offset, instances.data[draw_call.instance_index].transform,
#ifdef USE_DOUBLE_PRECISION
			instances.data[draw_call.instance_index].model_precision.xyz,
			scene_data_block.data.inv_view_precision,
#endif
#ifdef MODE_DUAL_PARABOLOID
			scene_data_block.data.dual_paraboloid_side,
			scene_data_block.data.z_far,
#endif
#if defined(MODE_RENDER_DEPTH) || defined(MODE_RENDER_MATERIAL)
			scene_data_block.data.flags,
#endif
#ifdef USE_MULTIVIEW
			scene_data_block.data.projection_matrix_view[ViewIndex],
			scene_data_block.data.inv_projection_matrix_view[ViewIndex],
			scene_data_block.data.eye_offset[ViewIndex],
#else
			scene_data_block.data.projection_matrix,
			scene_data_block.data.inv_projection_matrix,
#endif
			scene_data_block.data.view_matrix,
			scene_data_block.data.inv_view_matrix,
			scene_data_block.data.viewport_size,
			scene_data_block.data.directional_light_count,
			screen_position);
}

#[fragment]

#version 450

#VERSION_DEFINES

// render_mode shade_once (docs/ideas/shade-once.md): the lightmap version, which such a surface has no use for, keeps the
// varyings of the nearest surface in textures, and the color version shades each pixel once from them.
#if defined(SHADE_ONCE_USED) && defined(USE_LIGHTMAP)
#undef USE_LIGHTMAP
#define SHADE_ONCE_WRITE
#endif
#if defined(SHADE_ONCE_USED) && !defined(MODE_RENDER_DEPTH) && !defined(USE_MULTIVIEW)
#define SHADE_ONCE
#define SHADE_ONCE_IN(m_name) m_name##_in
#else
#define SHADE_ONCE_IN(m_name) m_name
#endif

#define SHADER_IS_SRGB false
#define SHADER_SPACE_FAR 0.0

#ifdef SHADOW_PASS
#define IN_SHADOW_PASS true
#else
#define IN_SHADOW_PASS false
#endif
// IN_BAKE_PASS: render_material()'s bake pass (scenario_bake_material), where BAKE_OUTPUT0..3 go to the attachments
// (the terrain virtual texture's pages), as on Forward+.
#ifdef MODE_RENDER_MATERIAL
#define SHADER_IN_BAKE_PASS sc_bake_pass()
#else
#define SHADER_IN_BAKE_PASS false
#endif
// IN_DEPTH_ONLY_PASS: a pass that keeps only depth (shadow maps, the depth prepass), as on Forward+.
#if defined(MODE_RENDER_DEPTH) && !defined(MODE_RENDER_MATERIAL) && !defined(MODE_RENDER_SDF)
#define SHADER_IN_DEPTH_ONLY_PASS true
#if !defined(ALPHA_SCISSOR_USED) && !defined(ALPHA_HASH_USED) && !defined(ALPHA_ANTIALIASING_EDGE_USED) && !defined(USE_OPAQUE_PREPASS) && !defined(ENABLE_CLIP_ALPHA)
// Nothing reads what the material's fragment() leaves behind, so the shader compiler ends it after the last statement that
// may discard or write DEPTH (shader_compiler.cpp).
#define MATERIAL_ONLY_CUTS
#endif
#else
#define SHADER_IN_DEPTH_ONLY_PASS false
#endif
uvec2 page_feedback = uvec2(0u); // PAGE_FEEDBACK: a page this pixel wants (0 none)
bool needs_full_hit_unused; // NEEDS_FULL_HIT: path tracing only

#ifdef USE_MULTIVIEW
#define OUTPUT_IS_MULTIVIEW true
#else
#define OUTPUT_IS_MULTIVIEW false
#endif

/* Include half precision types. */
#include "../half_inc.glsl"

/* Include our forward mobile UBOs definitions etc. */
#include "scene_forward_mobile_inc.glsl"

#define global_shadow_texel scene_data_block.data.shadow_texel // SHADOW_TEXEL
// Before the material's own functions, which name them too.
#define global_time scene_data_block.data.time // TIME
#define global_previous_frame false // PREVIOUS_FRAME
#include "../six_way_inc.glsl"
#include "../float_color_dither_inc.glsl"

/* Varyings */

#if defined(TEXTURE_STREAMING) && !defined(MODE_RENDER_DEPTH) && (defined(UV_USED) || defined(STREAMING_UV_USED))
// When texture streaming is enabled subgroupMax is needed to properly handle texture feedback.
#extension GL_KHR_shader_subgroup_basic : enable

#ifndef NO_SUBGROUP_ARITHMETIC
#extension GL_KHR_shader_subgroup_arithmetic : enable
#endif

#endif // TEXTURE_STREAMING

#if !defined(MODE_RENDER_DEPTH) && defined(PAGE_FEEDBACK_USED) && defined(PAGE_FEEDBACK_SUPPORTED)
#define PAGE_FEEDBACK_WRITES
#endif

// Early depth tests are forced only where the shader never writes depth. Forced on a draw that does, they would write the
// depth of the pixels it discards, and any draw may discard: a MultiMesh's crossfade, the camera cut-out. Nor are they
// needed: a draw writes its feedback in one frame of PAGE_FEEDBACK_TURNS, and out of its turn the write is compiled out
// (sc_material_feedback(), sc_page_feedback()), as the discards that cannot reach it are, so the hardware tests early by
// itself and a tile GPU keeps its hidden surface removal, which a write costs with forced early tests too.
#if (defined(TEXTURE_STREAMING) || defined(PAGE_FEEDBACK_WRITES)) && !defined(MODE_RENDER_DEPTH) && !defined(DEPTH_USED) && (defined(DEPTH_TEST_DISABLED_USED) || defined(DEPTH_DRAW_NEVER_USED)) && !defined(STENCIL_WRITE_USED)
layout(early_fragment_tests) in;
#endif

#if defined(MODE_RENDER_MATERIAL) && !defined(DEPTH_USED)
// The bake pass's margins (bake_margin_depth()). Never nearer than the surface, so hidden fragments still fail early.
layout(depth_less) out float gl_FragDepth;
#endif

// All interpolators are intentionally kept at full precision as storageInputOutput16 is not
// checked for support. Devices with Adreno GPUs don't usually support this capability.

layout(location = 0) in vec3 SHADE_ONCE_IN(vertex_interp);

#ifdef NORMAL_USED
layout(location = 1) in vec3 SHADE_ONCE_IN(normal_interp);
#endif

#ifdef SHADE_ONCE
// What the rasterizer gives, or what the textures kept of it.
vec3 vertex_interp;
#ifdef NORMAL_USED
vec3 normal_interp;
#endif
float shade_once_depth;
bool shade_once_front;
highp vec2 shade_once_position;
#define SHADER_FRAGCOORD vec4(shade_once_position, shade_once_depth, gl_FragCoord.w)
#define SHADER_FRONT_FACING shade_once_front
#else
#define SHADER_FRAGCOORD gl_FragCoord
#define SHADER_FRONT_FACING gl_FrontFacing
#endif

#if defined(COLOR_USED)
layout(location = 2) in vec4 color_interp;
#endif

#ifdef UV_USED
layout(location = 3) in vec2 uv_interp;
#endif

#if defined(TEXTURE_STREAMING) || defined(STREAMING_UV_USED)
vec2 streaming_uv; // STREAMING_UV: written by the shader even with streaming off, read only with it on
#endif

#if defined(UV2_USED) || defined(USE_LIGHTMAP)
layout(location = 4) in vec2 uv2_interp;
#endif

#if defined(TANGENT_USED) || defined(NORMAL_MAP_USED) || defined(BENT_NORMAL_MAP_USED) || defined(LIGHT_ANISOTROPY_USED)
layout(location = 5) in vec3 tangent_interp;
layout(location = 6) in vec3 binormal_interp;
#endif

#if !defined(MODE_RENDER_DEPTH) && !defined(MODE_UNSHADED) && defined(USE_VERTEX_LIGHTING)
layout(location = 7) in vec4 diffuse_light_interp;
layout(location = 8) in vec4 specular_light_interp;
#endif

#ifdef MODE_DUAL_PARABOLOID

layout(location = 9) in float dp_clip;

#endif

#if defined(MODE_RENDER_MOTION_VECTORS)
layout(location = 12) in highp vec4 screen_position;
layout(location = 13) in highp vec4 prev_screen_position;
#endif

#ifdef USE_LIGHTMAP
// w0, w1, w2, and w3 are the four cubic B-spline basis functions
float w0(float a) {
	return (1.0 / 6.0) * (a * (a * (-a + 3.0) - 3.0) + 1.0);
}

float w1(float a) {
	return (1.0 / 6.0) * (a * a * (3.0 * a - 6.0) + 4.0);
}

float w2(float a) {
	return (1.0 / 6.0) * (a * (a * (-3.0 * a + 3.0) + 3.0) + 1.0);
}

float w3(float a) {
	return (1.0 / 6.0) * (a * a * a);
}

// g0 and g1 are the two amplitude functions
float g0(float a) {
	return w0(a) + w1(a);
}

float g1(float a) {
	return w2(a) + w3(a);
}

// h0 and h1 are the two offset functions
float h0(float a) {
	return -1.0 + w1(a) / (w0(a) + w1(a));
}

float h1(float a) {
	return 1.0 + w3(a) / (w2(a) + w3(a));
}

vec4 textureArray_bicubic(texture2DArray tex, vec3 uv, vec2 texture_size) {
	vec2 texel_size = vec2(1.0) / texture_size;

	uv.xy = uv.xy * texture_size + vec2(0.5);

	vec2 iuv = floor(uv.xy);
	vec2 fuv = fract(uv.xy);

	float g0x = g0(fuv.x);
	float g1x = g1(fuv.x);
	float h0x = h0(fuv.x);
	float h1x = h1(fuv.x);
	float h0y = h0(fuv.y);
	float h1y = h1(fuv.y);

	vec2 p0 = (vec2(iuv.x + h0x, iuv.y + h0y) - vec2(0.5)) * texel_size;
	vec2 p1 = (vec2(iuv.x + h1x, iuv.y + h0y) - vec2(0.5)) * texel_size;
	vec2 p2 = (vec2(iuv.x + h0x, iuv.y + h1y) - vec2(0.5)) * texel_size;
	vec2 p3 = (vec2(iuv.x + h1x, iuv.y + h1y) - vec2(0.5)) * texel_size;

	return (g0(fuv.y) * (g0x * texture(sampler2DArray(tex, SAMPLER_LINEAR_CLAMP), vec3(p0, uv.z)) + g1x * texture(sampler2DArray(tex, SAMPLER_LINEAR_CLAMP), vec3(p1, uv.z)))) +
			(g1(fuv.y) * (g0x * texture(sampler2DArray(tex, SAMPLER_LINEAR_CLAMP), vec3(p2, uv.z)) + g1x * texture(sampler2DArray(tex, SAMPLER_LINEAR_CLAMP), vec3(p3, uv.z))));
}
#endif //USE_LIGHTMAP

#ifdef USE_MULTIVIEW
#extension GL_EXT_multiview : enable
#endif

// A screen, depth or AO texture lookup's UV: the view's UV, scaled with dynamic resolution to the rendered part's
// share of the buffers and kept half a texel inside it, as on Forward+. Here screen_pixel_size is the part's.
vec2 part_uv(vec2 uv) {
	const vec2 share = vec2(scene_data_block.data.buffer_uv_scale_x, scene_data_block.data.buffer_uv_scale_y);
	if (any(lessThan(share, vec2(1.0)))) {
		return min(uv, 1.0 - 0.5 * scene_data_block.data.screen_pixel_size) * share;
	}
	return uv;
}

#ifdef USE_MULTIVIEW
#define ViewIndex gl_ViewIndex
vec3 multiview_uv(vec2 uv) {
	return vec3(part_uv(uv), ViewIndex);
}
ivec3 multiview_uv(ivec2 uv) {
	return ivec3(uv, int(ViewIndex));
}
#else // USE_MULTIVIEW
#define ViewIndex 0
vec2 multiview_uv(vec2 uv) {
	return part_uv(uv);
}
ivec2 multiview_uv(ivec2 uv) {
	return uv;
}
#endif // !USE_MULTIVIEW

#if defined(POINT_SIZE_USED) && defined(POINT_COORD_USED)
layout(location = 14) in vec2 point_coord_interp;
#endif

// A GPU-culled MultiMesh record's visibility range fade (multimesh_cull.glsl, step 4): bit 7 fades in, bits 0-6 the
// share faded, 0 none.
layout(location = 10) flat in uint record_fade_interp;

#ifdef USE_MULTIVIEW
// The combined frustum's UV, as Forward+ reads the fog volume under multiview. Above the defines below: they rename
// `projection_matrix`, the struct member included.
vec2 multiview_combined_uv(vec3 p_vertex) {
	vec4 combined_projected = scene_data_block.data.projection_matrix * vec4(p_vertex, 1.0);
	return (combined_projected.xy / combined_projected.w) * 0.5 + 0.5;
}
#endif

//defines to keep compatibility with vertex

#ifdef USE_MULTIVIEW
#define projection_matrix scene_data.projection_matrix_view[ViewIndex]
#define inv_projection_matrix scene_data.inv_projection_matrix_view[ViewIndex]
#else
#define projection_matrix scene_data.projection_matrix
#define inv_projection_matrix scene_data.inv_projection_matrix
#endif

// SCENE_DEPTH: opaque scene depth at this fragment (pre-transparent depth copy).
float scene_depth_fetch() {
	if (sc_half_size()) {
		// The depth this pixel is tested against (effects/half_size_blend.glsl, MODE_DEPTH).
		highp vec2 uv = gl_FragCoord.xy * scene_data_block.data.screen_pixel_size;
#ifdef USE_MULTIVIEW
		highp vec4 d = textureGather(multiviewSampler(depth_buffer, SAMPLER_NEAREST_CLAMP), multiview_uv(uv));
#else
		highp vec4 d = textureGather(sampler2D(depth_buffer, SAMPLER_NEAREST_CLAMP), multiview_uv(uv));
#endif
		ivec2 p = ivec2(gl_FragCoord.xy);
		return ((p.x + p.y) & 1) == 0 ? max(max(d.x, d.y), max(d.z, d.w)) : min(min(d.x, d.y), min(d.z, d.w));
	}
#ifdef USE_MULTIVIEW
	return texelFetch(multiviewSampler(depth_buffer, SAMPLER_NEAREST_CLAMP), ivec3(ivec2(gl_FragCoord.xy), ViewIndex), 0).r;
#else
	return texelFetch(sampler2D(depth_buffer, SAMPLER_NEAREST_CLAMP), ivec2(SHADER_FRAGCOORD.xy), 0).r;
#endif
}

#if defined(ENABLE_SSS) && defined(ENABLE_TRANSMITTANCE)
//both required for transmittance to be enabled
#define LIGHT_TRANSMITTANCE_USED
#endif

#ifdef MATERIAL_UNIFORMS_USED
/* clang-format off */
layout(set = MATERIAL_UNIFORM_SET, binding = 0, std140) uniform MaterialUniforms {
#MATERIAL_UNIFORMS
} material;
/* clang-format on */
#endif

#include "../cloud_sky_inc.glsl"

#ifdef GROUND_BOUNCE_USED
#include "../ground_bounce_inc.glsl"
#endif

// sun_visibility(world_position) (spatial fragment and light): the first directional light's shadow,
// with its projector (the cloud shadow), at any world position. One hardware PCF tap from the cascade
// that covers the point; callers that march through a medium jitter their steps instead.
vec3 sun_visibility(vec3 p_world) {
	if (scene_data_block.data.directional_light_count == 0u) {
		return vec3(1.0);
	}
	mat4 view = transpose(mat4(scene_data_block.data.view_matrix[0], scene_data_block.data.view_matrix[1], scene_data_block.data.view_matrix[2], vec4(0.0, 0.0, 0.0, 1.0)));
	vec3 vertex = (view * vec4(p_world, 1.0)).xyz;
	float shadow = 1.0;
	if (directional_lights.data[0].shadow_opacity > 0.001) {
		float depth_z = -vertex.z;
		vec4 splits = directional_lights.data[0].shadow_split_offsets;
		vec4 coord = vec4(-1.0);
		if (depth_z < splits.x) {
			coord = directional_lights.data[0].shadow_matrix1 * vec4(vertex + directional_lights.data[0].direction * directional_lights.data[0].shadow_bias.x, 1.0);
		} else if (depth_z < splits.y) {
			coord = directional_lights.data[0].shadow_matrix2 * vec4(vertex + directional_lights.data[0].direction * directional_lights.data[0].shadow_bias.y, 1.0);
		} else if (depth_z < splits.z) {
			coord = directional_lights.data[0].shadow_matrix3 * vec4(vertex + directional_lights.data[0].direction * directional_lights.data[0].shadow_bias.z, 1.0);
		} else if (depth_z < splits.w) {
			coord = directional_lights.data[0].shadow_matrix4 * vec4(vertex + directional_lights.data[0].direction * directional_lights.data[0].shadow_bias.w, 1.0);
		}
		if (coord.w > 0.0) {
			coord /= coord.w;
			shadow = textureProj(sampler2DShadow(directional_shadow_atlas, shadow_sampler), vec4(coord.xy, coord.z, 1.0));
			shadow = mix(shadow, 1.0, smoothstep(directional_lights.data[0].fade_from, directional_lights.data[0].fade_to, vertex.z));
			shadow = mix(1.0, shadow, directional_lights.data[0].shadow_opacity);
		}
	}
	return shadow * directional_cloud_projector(0u, vertex);
}

// sun_direction() (spatial fragment and light): the first directional light's direction, toward the light, in
// world space; zero without one. For a surface that shadows itself per pixel and hands the result to SUN_SHADOW.
vec3 sun_direction() {
	if (scene_data_block.data.directional_light_count == 0u) {
		return vec3(0.0);
	}
	mat3 inv_view = mat3(transpose(mat4(scene_data_block.data.inv_view_matrix[0], scene_data_block.data.inv_view_matrix[1], scene_data_block.data.inv_view_matrix[2], vec4(0.0, 0.0, 0.0, 1.0))));
	return normalize(inv_view * directional_lights.data[0].direction);
}

// relief_sun_direction(): sun_direction() for relief without geometry (parallax); the path tracer's is nonzero.
vec3 relief_sun_direction() {
	return sun_direction();
}

#GLOBALS

// POSITIONAL_SHADOW_OFFSET (spatial fragment output): moves this fragment's omni and spot shadow
// lookups toward each light by that many metres (as DIRECTIONAL_SHADOW_OFFSET for directional
// lights), so a surface that shadows itself another way (strand hair's deep opacity maps) can skip
// its own layers in the shadow map and keep what lies beyond them. Global: the light functions
// read it. Declared in every pass, as the material's code writes it in every pass.
float positional_shadow_offset = 0.0;

#define scene_data scene_data_block.data

/* clang-format on */

#ifdef MODE_RENDER_DEPTH

#ifdef MODE_RENDER_MATERIAL

layout(location = 0) out vec4 albedo_output_buffer;
layout(location = 1) out vec4 normal_output_buffer;
layout(location = 2) out vec4 orm_output_buffer;
layout(location = 3) out vec4 emission_output_buffer;
layout(location = 4) out float depth_output_buffer;

#endif // MODE_RENDER_MATERIAL

#ifdef MODE_RENDER_MOTION_VECTORS
layout(location = 0) out highp vec2 motion_vector;
#endif

#else // RENDER DEPTH

#ifdef SHADE_ONCE_WRITE
vec4 frag_color; // The outputs are shade_once_store()'s.
#else
layout(location = 0) out vec4 frag_color;
#endif

#endif // RENDER DEPTH

#include "../scene_forward_aa_inc.glsl"

#if !defined(MODE_RENDER_DEPTH) && !defined(MODE_UNSHADED) // && !defined(USE_VERTEX_LIGHTING)

// Default to SPECULAR_SCHLICK_GGX.
#if !defined(SPECULAR_DISABLED) && !defined(SPECULAR_SCHLICK_GGX) && !defined(SPECULAR_TOON)
#define SPECULAR_SCHLICK_GGX
#endif

// Mobile's viewport_size is already the rendered part with dynamic resolution.
#define VIEWPORT_SIZE_IS_RENDERED_PART
#include "../smoke_shadow_lamps_inc.glsl"
#include "../scene_forward_lights_inc.glsl"
#include "../smoke_shadow_inc.glsl"

#endif //!defined(MODE_RENDER_DEPTH) && !defined(MODE_UNSHADED) && !defined(USE_VERTEX_LIGHTING)

#ifndef MODE_RENDER_DEPTH

/*
	Only supporting normal fog here.
*/

#if !defined(MODE_RENDER_DEPTH) && !defined(MODE_UNSHADED) && !defined(USE_LIGHTMAP)
#include "../scene_forward_sdfgi_inc.glsl"
#endif

#if !defined(MODE_RENDER_DEPTH) && !defined(FOG_DISABLED) && !defined(CUSTOM_FOG_USED)

#include "../volumetric_fog_sampling_inc.glsl"

// As Forward+ looks up the froxel volume; returns premultiplied in-scattering and transmittance.
vec4 volumetric_fog_process(vec2 screen_uv, float z) {
	vec3 fog_pos = vec3(screen_uv, z * scene_data_block.data.volumetric_fog_inv_length);
	if (fog_pos.z < 0.0) {
		return vec4(0.0, 0.0, 0.0, 1.0);
	} else if (fog_pos.z < 1.0) {
		fog_pos.z = pow(fog_pos.z, scene_data_block.data.volumetric_fog_detail_spread);
	}

	return volumetric_fog_sample(volumetric_fog_texture, volumetric_fog_noise, SAMPLER_LINEAR_CLAMP, fog_pos, scene_data_block.data.volumetric_fog_sampling & 0xFFu, uvec2(gl_FragCoord.xy), scene_data_block.data.frame_number);
}

#endif

hvec4 fog_process(vec3 vertex) {
	vec3 fog_color = scene_data_block.data.fog_light_color;

	if (sc_use_fog_aerial_perspective()) {
		vec3 sky_fog_color = vec3(0.0);
		vec3 cube_view = scene_data_block.data.radiance_inverse_xform * vertex;
		// mip_level always reads from the second mipmap and higher so the fog is always slightly blurred
		float mip_level = mix(1.0 / MAX_ROUGHNESS_LOD, 1.0, 1.0 - (abs(vertex.z) - scene_data_block.data.z_near) / (scene_data_block.data.z_far - scene_data_block.data.z_near));
#ifdef USE_RADIANCE_OCTMAP_ARRAY
		float roughness_lod, blend;
		blend = modf(mip_level * MAX_ROUGHNESS_LOD, roughness_lod);
		float cube_lod = vec3_to_oct_lod(dFdx(cube_view), dFdy(cube_view), scene_data_block.data.radiance_pixel_size);
		vec2 cube_uv = vec3_to_oct_with_border(cube_view, vec2(scene_data_block.data.radiance_border_size, 1.0 - scene_data_block.data.radiance_border_size * 2.0));
		vec3 sky_sample_a = textureLod(sampler2DArray(radiance_octmap, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP), vec3(cube_uv, roughness_lod), cube_lod).rgb;
		vec3 sky_sample_b = textureLod(sampler2DArray(radiance_octmap, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP), vec3(cube_uv, roughness_lod + 1), cube_lod).rgb;
		sky_fog_color = mix(sky_sample_a, sky_sample_b, blend);
#else
		float roughness_lod = mip_level * MAX_ROUGHNESS_LOD;
		vec2 cube_uv = vec3_to_oct_with_border(cube_view, vec2(scene_data_block.data.radiance_border_size, 1.0 - scene_data_block.data.radiance_border_size * 2.0));
		sky_fog_color = textureLod(sampler2D(radiance_octmap, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP), cube_uv, roughness_lod).rgb;
#endif //USE_RADIANCE_OCTMAP_ARRAY
		fog_color = mix(fog_color, sky_fog_color * REFLECTION_MULTIPLIER, scene_data_block.data.fog_aerial_perspective);
	}

	if (sc_use_fog_sun_scatter()) {
		vec4 sun_scatter = vec4(0.0);
		float sun_total = 0.0;
		vec3 view = normalize(vertex);

		uint directional_lights_count = sc_directional_lights(scene_data.directional_light_count);
		for (uint i = 0; i < directional_lights_count; i++) {
			vec3 light_color = directional_lights.data[i].color * directional_lights.data[i].energy;
			float light_amount = pow(max(dot(view, directional_lights.data[i].direction), 0.0), 8.0);
			fog_color += light_color * light_amount * scene_data_block.data.fog_sun_scatter;
		}
	}

	float fog_amount = 0.0;

	if (sc_use_depth_fog()) {
		float fog_z = smoothstep(scene_data_block.data.fog_depth_begin, scene_data_block.data.fog_depth_end, length(vertex));
		float fog_quad_amount = pow(fog_z, scene_data_block.data.fog_depth_curve) * scene_data_block.data.fog_density;
		fog_amount = fog_quad_amount;
	} else {
		fog_amount = 1 - exp(min(0.0, -length(vertex) * scene_data_block.data.fog_density));
	}

	if (sc_use_fog_height_density()) {
		mat4 inv_view_matrix = transpose(mat4(scene_data_block.data.inv_view_matrix[0],
				scene_data_block.data.inv_view_matrix[1],
				scene_data_block.data.inv_view_matrix[2],
				vec4(0.0, 0.0, 0.0, 1.0)));

		float y = (inv_view_matrix * vec4(vertex, 1.0)).y;

		if (scene_data_block.data.fog_height_falloff > 0.0) {
			// Exponential height fog integrated along the ray (see fog_inc.glsl).
			float dist = length(vertex);
			float cam_y = inv_view_matrix[3].y;
			float s = min(scene_data_block.data.fog_height_start, dist);
			float y_s = mix(cam_y, y, dist > 0.0 ? s / dist : 0.0);
			float k = scene_data_block.data.fog_height_falloff;
			float u = k * abs(y - y_s);
			float g = u < 1e-3 ? 1.0 - 0.5 * u : (1.0 - exp(-u)) / u;
			float tau = max(scene_data_block.data.fog_height_density, 0.0) * (dist - s) * exp(min(-k * (min(y_s, y) - scene_data_block.data.fog_height), 60.0)) * g;
			if (sc_use_depth_fog()) {
				fog_amount = max(fog_amount, 1.0 - exp(-tau));
			} else {
				fog_amount = 1.0 - exp(-(dist * scene_data_block.data.fog_density + tau));
			}
			return hvec4(fog_color, fog_amount);
		}

		float y_dist = y - scene_data_block.data.fog_height;

		float vfog_amount = 1.0 - exp(min(0.0, y_dist * scene_data_block.data.fog_height_density));

		fog_amount = max(vfog_amount, fog_amount);
	}

	return hvec4(fog_color, fog_amount);
}

#endif //!MODE_RENDER DEPTH

void main() {
#ifdef SHADER_SALT
	// Never true. BERLENGA_SHADER_SALT makes every pipeline new to the driver's cache this way.
	if (gl_FragCoord.x < -SHADER_SALT) {
		discard;
	}
#endif
#ifdef SHADE_ONCE
#ifndef SHADE_ONCE_WRITE
	if (sc_shade_once()) {
		// The surface's edge is cut here and not by the rasterizer, and at a lower shading rate a discard would cut whole
		// fragments of 2x2 pixels. So every pixel under the fragment is tested, and the sample mask keeps those that pass.
		const ivec2 fragment_size = clamp(ivec2(round(abs(vec2(dFdx(gl_FragCoord.x), dFdy(gl_FragCoord.y))))), ivec2(1), ivec2(4));
		const ivec2 middle = ivec2(gl_FragCoord.xy);
		const ivec2 corner = middle - fragment_size / 2;
		const int pixels = fragment_size.x * fragment_size.y;
		int cover = 0; // The corner's bit is the highest (Vulkan's coverage index, D3D12's SV_Coverage).
		ivec2 shaded = middle; // The pixel whose varyings are used: the middle one, or the last one seen if that is not.
		for (int i = 0; i < pixels; i++) {
			const ivec2 pixel = corner + ivec2(i & (fragment_size.x - 1), i >> (fragment_size.x >> 1)); // 1, 2 or 4 wide.
			const highp float pixel_depth = abs(texelFetch(sampler2D(shade_once_buffers[0], SAMPLER_NEAREST_CLAMP), pixel, 0).r);
			// Something is here, and not behind what the opaque pass drew.
			const bool seen = pixel_depth > 0.0 && pixel_depth >= texelFetch(sampler2D(depth_buffer, SAMPLER_NEAREST_CLAMP), pixel, 0).r;
			if (seen && (cover == 0 || shaded != middle)) {
				shaded = pixel;
			}
			cover = (cover << 1) | int(seen);
		}
		if (cover == 0) {
			discard;
		}
		gl_SampleMask[0] = cover;
		const float kept = shade_once_load(shaded);
		shade_once_depth = abs(kept);
		shade_once_front = kept > 0.0;
		// A whole fragment is shaded at its middle, a cut one at the pixel it took, whose neighbours may be another surface's.
		shade_once_position = cover == (1 << pixels) - 1 ? gl_FragCoord.xy : vec2(shaded) + 0.5;
		vec4 shade_once_view = inv_projection_matrix * vec4(shade_once_position * scene_data.screen_pixel_size * 2.0 - 1.0, shade_once_depth, 1.0);
		vertex_interp = shade_once_view.xyz / shade_once_view.w;
#ifdef NORMAL_USED
		// The triangle's own: a normal vertex() smooths is for the material to keep in a varying.
		normal_interp = normalize(cross(dFdy(vertex_interp), dFdx(vertex_interp))) * (shade_once_front ? 1.0 : -1.0);
#endif
	} else
#endif // !SHADE_ONCE_WRITE
	{
		shade_once_from_inputs();
		vertex_interp = SHADE_ONCE_IN(vertex_interp);
#ifdef NORMAL_USED
		normal_interp = SHADE_ONCE_IN(normal_interp);
#endif
		shade_once_depth = gl_FragCoord.z;
		shade_once_front = gl_FrontFacing;
		shade_once_position = gl_FragCoord.xy;
#ifndef SHADE_ONCE_WRITE
		gl_SampleMask[0] = -1; // Left unwritten it is undefined.
#endif
	}
#endif // SHADE_ONCE
	{
		// A MultiMesh record crossfading between two forms by its own distance: one form keeps the pixels under the
		// share, the other the rest, by the same per-pixel threshold, so each pixel shows exactly one form, opaque (UE
		// and Unity's dithered LOD crossfade; Jimenez 2014, interleaved gradient noise). As on Forward+.
		// Behind the MultiMesh specialization: a discard any other pipeline keeps would cost tile GPUs their early
		// depth test (Arm Mali's Forward Pixel Kill, Adreno's LRZ).
		uint record_fade = sc_multimesh() ? record_fade_interp : 0u;
		if (record_fade != 0u) {
			float share = float(record_fade & 0x7Fu) / 127.0;
			float threshold = fract(52.9829189 * fract(dot(dither_pixel(gl_FragCoord.xy, scene_data_block.data.dither_origin), vec2(0.06711056, 0.00583715))));
			if (((record_fade & 0x80u) != 0u) ? (threshold >= share) : (threshold < share)) {
				discard;
			}
		}
	}
#ifdef UBERSHADER
	bool front_facing = gl_FrontFacing;
	if (uc_cull_mode() == POLYGON_CULL_BACK && !front_facing) {
		discard;
	} else if (uc_cull_mode() == POLYGON_CULL_FRONT && front_facing) {
		discard;
	}
#endif
#ifdef MODE_DUAL_PARABOLOID

	if (dp_clip > 0.0) {
		discard;
	}
#endif
#if defined(MODE_RENDER_DEPTH) && !defined(MODE_RENDER_NORMAL_ROUGHNESS) && !defined(MODE_RENDER_MATERIAL) && !defined(MODE_RENDER_SDF)
	if (sc_shadow_near_cut() && gl_FragCoord.w > 1.0 / 0.025) {
		discard;
	}
#endif

	//lay out everything, whatever is unused is optimized away anyway
	vec3 vertex = vertex_interp;
#ifdef USE_MULTIVIEW
	vec3 eye_offset = scene_data.eye_offset[ViewIndex].xyz;
	vec3 view_highp = -normalize(vertex_interp - eye_offset);
#else
	vec3 eye_offset = vec3(0.0, 0.0, 0.0);
	vec3 view_highp = -normalize(vertex_interp);
#endif
	vec3 albedo_highp = vec3(1.0);
	vec3 backlight_highp = vec3(0.0);
	vec4 transmittance_color_highp = vec4(0.0, 0.0, 0.0, 1.0);
	float transmittance_depth_highp = 0.0;
	float transmittance_boost_highp = 0.0;
	float metallic_highp = 0.0;
	float specular_highp = 0.5;
	vec3 emission_highp = vec3(0.0);
	float emission_indirect = 1.0; // Written by EMISSION_INDIRECT; no indirect emission here.
	// BAKE_OUTPUT0..4: what a material writes to the attachments in the bake pass (IN_BAKE_PASS).
	vec4 bake_output0 = vec4(0.0);
	vec4 bake_output1 = vec4(0.0);
	vec4 bake_output2 = vec4(0.0);
	vec4 bake_output3 = vec4(0.0);
	float bake_output4 = 0.0; // BAKE_OUTPUT4 (the VT bake's R32F relief): no fifth attachment on Mobile, dropped.
	float transmission = 0.0; // Written by TRANSMISSION; path tracing only.
	float ior = 0.0; // Written by IOR; path tracing only.
	vec3 absorption = vec3(0.0); // Written by ABSORPTION; path tracing only.
	vec3 scattering = vec3(0.0); // Written by SCATTERING; path tracing only.
	float scattering_anisotropy = 0.0; // Written by SCATTERING_ANISOTROPY; path tracing only.
	float hair = 0.0; // Written by HAIR; path tracing only.
	vec3 hair_absorption = vec3(-1.0); // Written by HAIR_ABSORPTION; path tracing only.
	vec2 hair_roughness = vec2(0.3); // Written by HAIR_ROUGHNESS; path tracing only.
	float roughness_highp = 1.0;
	float rim_highp = 0.0;
	float rim_tint_highp = 0.0;
	float clearcoat_highp = 0.0;
	float clearcoat_roughness_highp = 0.0;
	vec3 specular_normal = vec3(0.0); // SPECULAR_NORMAL: path tracing only; raster ignores it.
	float anisotropy_highp = 0.0;
	vec2 anisotropy_flow_highp = vec2(1.0, 0.0);
#ifdef PREMUL_ALPHA_USED
	float premul_alpha_highp = 1.0;
#endif
	vec4 fog_highp = vec4(0.0);
#if defined(CUSTOM_RADIANCE_USED)
	vec4 custom_radiance_highp = vec4(0.0);
#endif
#if defined(CUSTOM_IRRADIANCE_USED)
	vec4 custom_irradiance_highp = vec4(0.0);
#endif

	float ao_highp = 1.0;
	float ao_light_affect_highp = 0.0;

	float alpha_highp = 1.0;

#if defined(TANGENT_USED) || defined(NORMAL_MAP_USED) || defined(LIGHT_ANISOTROPY_USED) || defined(BENT_NORMAL_MAP_USED)
	vec3 binormal_highp = binormal_interp;
	vec3 tangent_highp = tangent_interp;
#else // TANGENT_USED || NORMAL_MAP_USED || LIGHT_ANISOTROPY_USED || BENT_NORMAL_MAP_USED
	vec3 binormal_highp = vec3(0.0);
	vec3 tangent_highp = vec3(0.0);
#endif

#ifdef NORMAL_USED
	vec3 normal_highp = normal_interp;
#if defined(DO_SIDE_CHECK)
	if (!SHADER_FRONT_FACING) {
		normal_highp = -normal_highp;
	}
#endif // DO_SIDE_CHECK
#endif // NORMAL_USED

#ifdef UV_USED
	vec2 uv = uv_interp;
#endif

#if defined(UV2_USED) || defined(USE_LIGHTMAP)
	vec2 uv2 = uv2_interp;
#endif

#if defined(COLOR_USED)
	vec4 color_highp = color_interp;
#endif

#if defined(NORMAL_MAP_USED)

	vec3 normal_map_highp = vec3(0.5);
#endif

#if defined(BENT_NORMAL_MAP_USED)
	hvec3 bent_normal_vector;
	vec3 bent_normal_map_highp = vec3(0.5);
#endif

	float normal_map_depth_highp = 1.0;

	vec2 screen_uv = SHADER_FRAGCOORD.xy * scene_data.screen_pixel_size;

	float sss_strength_highp = 0.0;

#ifdef ALPHA_SCISSOR_USED
	float alpha_scissor_threshold_highp = 1.0;
#endif // ALPHA_SCISSOR_USED

#ifdef ALPHA_HASH_USED
	float alpha_hash_scale_highp = 1.0;
#endif // ALPHA_HASH_USED

#ifdef OPAQUE_PREPASS_THRESHOLD_USED
	float opaque_prepass_threshold_out = scene_data.opaque_prepass_threshold;
#endif

#ifdef ALPHA_ANTIALIASING_EDGE_USED
	float alpha_antialiasing_edge_highp = 0.0;
	vec2 alpha_texture_coordinate = vec2(0.0, 0.0);
#endif // ALPHA_ANTIALIASING_EDGE_USED

	mat4 inv_view_matrix = transpose(mat4(scene_data.inv_view_matrix[0],
			scene_data.inv_view_matrix[1],
			scene_data.inv_view_matrix[2],
			vec4(0.0, 0.0, 0.0, 1.0)));
	mat4 read_model_matrix = transpose(mat4(instances.data[draw_call.instance_index].transform[0],
			instances.data[draw_call.instance_index].transform[1],
			instances.data[draw_call.instance_index].transform[2],
			vec4(0.0, 0.0, 0.0, 1.0)));

#ifdef LIGHT_VERTEX_USED
	vec3 light_vertex = vertex;
#endif //LIGHT_VERTEX_USED
	float directional_shadow_offset = 0.0; // DIRECTIONAL_SHADOW_OFFSET
	float sun_shadow = 1.0; // SUN_SHADOW: multiplies the first directional light's shadow (a surface's own relief)
#ifdef GROUND_BOUNCE_USED
	vec4 ground_bounce = vec4(0.0); // GROUND_BOUNCE: the light the ground reflects onto the surface
	float ground_sun = 1.0; // GROUND_SUN: the sun's share in it
	float sky_visibility = 1.0; // SKY_VISIBILITY: the share of the sky's ambient light that reaches the surface
#endif

	mat3 model_normal_matrix;
	if (bool(instances.data[draw_call.instance_index].flags & INSTANCE_FLAGS_NON_UNIFORM_SCALE)) {
		model_normal_matrix = transpose(inverse(mat3(read_model_matrix)));
	} else {
		model_normal_matrix = mat3(read_model_matrix);
	}

	mat4 read_view_matrix = transpose(mat4(scene_data.view_matrix[0],
			scene_data.view_matrix[1],
			scene_data.view_matrix[2],
			vec4(0.0, 0.0, 0.0, 1.0)));
	vec2 read_viewport_size = scene_data.viewport_size;

#ifdef POINT_COORD_USED
#ifdef POINT_SIZE_USED
	vec2 point_coord;
	if (sc_emulate_point_size) {
		point_coord = point_coord_interp;
	} else {
		point_coord = gl_PointCoord;
	}
#else // !POINT_SIZE_USED
	vec2 point_coord = vec2(0.5);
#endif
#endif

	{
#CODE : FRAGMENT
	}

#ifdef SHADE_ONCE_WRITE
	// Of fragment() only its discards count here: the driver's compiler drops the rest.
	shade_once_store(shade_once_front ? shade_once_depth : -shade_once_depth);
	return;
#endif

	// Store variables in half precision after user shader code is run.
	hvec3 view = hvec3(view_highp);
	hvec3 albedo = hvec3(albedo_highp);
	hvec3 backlight = hvec3(backlight_highp);
	hvec4 transmittance_color = hvec4(transmittance_color_highp);
	half transmittance_depth = half(transmittance_depth_highp);
	half transmittance_boost = half(transmittance_boost_highp);
	half metallic = half(metallic_highp);
	half specular = half(specular_highp);
	hvec3 emission = hvec3(emission_highp);
	half roughness = half(roughness_highp);
	half rim = half(rim_highp);
	half rim_tint = half(rim_tint_highp);
	half clearcoat = half(clearcoat_highp);
	half clearcoat_roughness = half(clearcoat_roughness_highp);
	half anisotropy = half(anisotropy_highp);
	hvec2 anisotropy_flow = hvec2(anisotropy_flow_highp);
	half ao = half(ao_highp);
	half ao_light_affect = half(ao_light_affect_highp);
	half alpha = half(alpha_highp);
	half normal_map_depth = half(normal_map_depth_highp);
	half sss_strength = half(sss_strength_highp);
#ifdef PREMUL_ALPHA_USED
	half premul_alpha = half(premul_alpha_highp);
#endif
	hvec4 fog = hvec4(fog_highp);
#ifdef CUSTOM_RADIANCE_USED
	hvec4 custom_radiance = hvec4(custom_radiance_highp);
#endif
#ifdef CUSTOM_IRRADIANCE_USED
	hvec4 custom_irradiance = hvec4(custom_irradiance_highp);
#endif
#if defined(TANGENT_USED) || defined(NORMAL_MAP_USED) || defined(LIGHT_ANISOTROPY_USED) || defined(BENT_NORMAL_MAP_USED)
	hvec3 binormal = hvec3(binormal_highp);
	hvec3 tangent = hvec3(tangent_highp);
#else
	hvec3 binormal = hvec3(binormal_highp);
	hvec3 tangent = hvec3(tangent_highp);
#endif
#ifdef NORMAL_USED
	hvec3 normal = hvec3(normal_highp);
#endif
#if defined(COLOR_USED)
	hvec4 color = hvec4(color_highp);
#endif
#if defined(NORMAL_MAP_USED)
	hvec3 normal_map = hvec3(normal_map_highp);
#endif
#if defined(BENT_NORMAL_MAP_USED)
	hvec3 bent_normal_map = hvec3(bent_normal_map_highp);
#endif
#ifdef ALPHA_SCISSOR_USED
	half alpha_scissor_threshold = half(alpha_scissor_threshold_highp);
#endif
#ifdef ALPHA_HASH_USED
	half alpha_hash_scale = half(alpha_hash_scale_highp);
#endif
#ifdef ALPHA_ANTIALIASING_EDGE_USED
	half alpha_antialiasing_edge = half(alpha_antialiasing_edge_highp);
#endif

#ifdef LIGHT_VERTEX_USED
	vertex = light_vertex;
#ifdef USE_MULTIVIEW
	view = hvec3(-normalize(vertex - eye_offset));
#else
	view = hvec3(-normalize(vertex));
#endif //USE_MULTIVIEW
#endif //LIGHT_VERTEX_USED

#ifdef NORMAL_USED
	hvec3 geo_normal = normalize(normal);
#endif // NORMAL_USED

#ifdef LIGHT_TRANSMITTANCE_USED
	transmittance_color.a *= sss_strength;
#endif

#ifndef USE_SHADOW_TO_OPACITY

#ifdef ALPHA_SCISSOR_USED
#ifdef MODE_RENDER_MATERIAL
	if (alpha < alpha_scissor_threshold) {
		alpha = half(0.0);
	} else {
		alpha = half(1.0);
	}
#else
	if (alpha < alpha_scissor_threshold) {
		discard;
	}
#endif // MODE_RENDER_MATERIAL
#endif // ALPHA_SCISSOR_USED

#ifdef PAGE_FEEDBACK_WRITES
	// Page feedback, as Forward+'s: in this draw's turn one pixel of each cell stores the page it wanted, another one each
	// turn. The pick's columns are odd and even by cell in a checkerboard: a material that asks for one thing in odd columns
	// and another in even ones (TerrainMaterial3D) gets both each turn.
	// Pixels a fragment covers: more than one at a coarse shading rate, where gl_FragCoord is its centre. Derivatives want
	// no branch around them.
	uvec2 fb_rate = uvec2(max(round(abs(vec2(dFdx(gl_FragCoord.x), dFdy(gl_FragCoord.y)))), vec2(1.0)));
	if (sc_page_feedback() && page_feedback != uvec2(0u)) { // a helper pixel's write has no effect
		uvec2 fb_px = uvec2(gl_FragCoord.xy);
		uvec2 fb_size = uvec2(scene_data.viewport_size);
		uint fb_shift = fb_size.x * fb_size.y > 1920u * 1080u ? 3u : 2u;
		uint fb_mask = (1u << fb_shift) - 1u;
		uvec2 fb_cell = fb_px >> fb_shift;
		uint fb_pick = (scene_data.frame_number / PAGE_FEEDBACK_TURNS * 7u + fb_cell.x * 5u + fb_cell.y * 3u) & ((1u << (2u * fb_shift)) - 1u);
		uvec2 fb_target = (fb_cell << fb_shift) + uvec2(fb_pick & fb_mask, fb_pick >> fb_shift);
		if (all(equal(fb_target / fb_rate, fb_px / fb_rate))) { // the fragment that covers it
			uint fb_i = fb_cell.y * ((fb_size.x + fb_mask) >> fb_shift) + fb_cell.x;
			// A draw that writes here is depth tested after its shader ran, so ground behind a ridge gets here too, and later
			// than the ridge: the nearest pixel (reverse Z) keeps the cell. Two draws at once may still mix, for one readback.
			if (fb_i < PAGE_FEEDBACK_CELLS) {
				uint fb_depth = floatBitsToUint(max(gl_FragCoord.z, 0.0));
				if (atomicMax(page_feedback_buffer.data[2u * PAGE_FEEDBACK_CELLS + fb_i], fb_depth) <= fb_depth) {
					page_feedback_buffer.data[2u * fb_i] = page_feedback.x;
					page_feedback_buffer.data[2u * fb_i + 1u] = page_feedback.y;
				}
			}
		}
	}
#endif

#if defined(TEXTURE_STREAMING) && !defined(MODE_RENDER_DEPTH) && (defined(UV_USED) || defined(STREAMING_UV_USED))
	if (sc_material_feedback()) {
		// Instance has materials which require feedback.
#if !defined(STREAMING_UV_USED)
		vec2 streaming_uv = uv_interp;
#endif
		vec2 uv_dx = dFdxCoarse(streaming_uv);
		vec2 uv_dy = dFdyCoarse(streaming_uv);

		// Calculate the mip level needed for the current fragment based on UV derivatives.
		float px_sq = dot(uv_dx, uv_dx);
		float py_sq = dot(uv_dy, uv_dy);
		float min_sq = min(px_sq, py_sq);
		float max_sq = max(px_sq, py_sq);

		// Anisotropic filtering allows using the mip level of the minor axis (min_sq),
		// but limited by the max anisotropy (usually 16x).
		// If the anisotropy ratio exceeds 16, we are forced to use a lower res mip.
		const float MAX_ANISOTROPY = 16.0;
		float lod_sq = max(min_sq, max_sq / (MAX_ANISOTROPY * MAX_ANISOTROPY));

		// Bitwise NOT inverts the ordering so that smaller lod_sq (higher quality)
		// maps to larger uint values, allowing atomicMax with a 0-cleared buffer.
		uint required_mip = ~floatBitsToUint(lod_sq);

		// The subgroup's largest value is written by the pixels that hold it (all of a quad: the derivatives are coarse), so
		// one of them is no helper pixel, whose write has no effect. Asking which pixels are helpers would end the
		// fragment prepass of Arm's GPUs for the rest of the tile (Mali-G725 on).
		// Right now this assumes all invocations will have the same instance index.
		// If that is not true then probably need a subgroupAllEqual check first + fallback.
#ifdef NO_SUBGROUP_ARITHMETIC
		// One pixel of a quad: the derivatives are coarse, so all four want the same.
		if (((uint(gl_FragCoord.x) | uint(gl_FragCoord.y)) & 1u) == 0u) {
#else
		if (subgroupMax(required_mip) == required_mip) {
#endif
			const uint material_feedback_index = instances.data[draw_call.instance_index].material_feedback_index;
			atomicMax(material_feedback.data[material_feedback_index], required_mip);
		}
	}
#endif //TEXTURE_STREAMING

// alpha hash can be used in unison with alpha antialiasing
#ifdef ALPHA_HASH_USED
	vec3 object_pos = (inverse(read_model_matrix) * inv_view_matrix * vec4(vertex, 1.0)).xyz;
#ifdef MODE_RENDER_MATERIAL
	if (alpha < compute_alpha_hash_threshold(object_pos, alpha_hash_scale)) {
		alpha = half(0.0);
	} else {
		alpha = half(1.0);
	}
#else
	if (alpha < compute_alpha_hash_threshold(object_pos, alpha_hash_scale)) {
		discard;
	}
#endif // MODE_RENDER_MATERIAL
#endif // ALPHA_HASH_USED

// If we are not edge antialiasing, we need to remove the output alpha channel from scissor and hash
#if (defined(ALPHA_SCISSOR_USED) || defined(ALPHA_HASH_USED)) && !defined(ALPHA_ANTIALIASING_EDGE_USED) && !defined(MODE_RENDER_MATERIAL)
	alpha = half(1.0);
#endif

#ifdef ALPHA_ANTIALIASING_EDGE_USED
// If alpha scissor is used, we must further the edge threshold, otherwise we won't get any edge feather
#ifdef ALPHA_SCISSOR_USED
	alpha_antialiasing_edge = clamp(alpha_scissor_threshold + alpha_antialiasing_edge, half(0.0), half(1.0));
#endif
	alpha = compute_alpha_antialiasing_edge(alpha, alpha_texture_coordinate, alpha_antialiasing_edge);
#endif // ALPHA_ANTIALIASING_EDGE_USED

#ifdef MODE_RENDER_DEPTH
#if defined(USE_OPAQUE_PREPASS) || defined(ALPHA_ANTIALIASING_EDGE_USED)
#ifdef OPAQUE_PREPASS_THRESHOLD_USED
	float prepass_threshold = scene_data.opaque_prepass_threshold > 0.9 ? opaque_prepass_threshold_out : scene_data.opaque_prepass_threshold;
#else
	float prepass_threshold = scene_data.opaque_prepass_threshold;
#endif
	if (alpha < half(prepass_threshold)) {
		discard;
	}
#endif // USE_OPAQUE_PREPASS || ALPHA_ANTIALIASING_EDGE_USED
#endif // MODE_RENDER_DEPTH

#endif // !USE_SHADOW_TO_OPACITY

#if defined(NORMAL_MAP_USED)
	normal_map.xy = normal_map.xy * half(2.0) - half(1.0);
	normal_map.z = sqrt(max(half(0.0), half(1.0) - dot(normal_map.xy, normal_map.xy))); //always ignore Z, as it can be RG packed, Z may be pos/neg, etc.

	// Tangent-space transformation is performed using unnormalized TBN vectors, per MikkTSpace.
	// See: http://www.mikktspace.com/
	normal = normalize(mix(normal, tangent * normal_map.x + binormal * normal_map.y + normal * normal_map.z, normal_map_depth));
#elif defined(NORMAL_USED)
	normal = geo_normal;
#endif // NORMAL_MAP_USED

#ifdef BENT_NORMAL_MAP_USED
	bent_normal_map.xy = bent_normal_map.xy * half(2.0) - half(1.0);
	bent_normal_map.z = sqrt(max(half(0.0), half(1.0) - dot(bent_normal_map.xy, bent_normal_map.xy)));

	bent_normal_vector = normalize(tangent * bent_normal_map.x + binormal * bent_normal_map.y + normal * bent_normal_map.z);
#endif

#ifdef LIGHT_ANISOTROPY_USED

	if (anisotropy > half(0.01)) {
		hmat3 rot = hmat3(tangent, binormal, normal);
		// Make local to space.
		tangent = normalize(rot * hvec3(anisotropy_flow.x, anisotropy_flow.y, 0.0));
		binormal = normalize(rot * hvec3(-anisotropy_flow.y, anisotropy_flow.x, 0.0));
	}

#endif

#ifdef ENABLE_CLIP_ALPHA
#ifdef MODE_RENDER_MATERIAL
	if (albedo.a < half(0.99)) {
		// Used for doublepass and shadowmapping.
		albedo.a = half(0.0);
		alpha = half(0.0);
	} else {
		albedo.a = half(1.0);
		alpha = half(1.0);
	}
#else
	if (albedo.a < half(0.99)) {
		//used for doublepass and shadowmapping
		discard;
	}
#endif // MODE_RENDER_MATERIAL
#endif

	/////////////////////// FOG //////////////////////
#ifndef MODE_RENDER_DEPTH

#ifndef FOG_DISABLED
#ifndef CUSTOM_FOG_USED
	// Draw "fixed" fog before volumetric fog to ensure volumetric fog can appear in front of the sky.

	if (!sc_disable_fog() && bool(scene_data.flags & SCENE_DATA_FLAGS_USE_FOG)) {
		fog = fog_process(vertex);
	}

	// Not gated by sc_disable_fog(), which only says the environment's fixed fog is off.
	if (sc_use_volumetric_fog()) {
#ifdef USE_MULTIVIEW
		vec2 fog_uv = multiview_combined_uv(vertex);
#else
		vec2 fog_uv = screen_uv;
#endif
		vec4 volumetric_fog = volumetric_fog_process(fog_uv, -vertex.z);
		// Forward+'s blend in premultiplied colour and transmittance; no fixed fog is (0, 1).
		vec4 fixed_fog = vec4(vec3(fog.rgb) * float(fog.a), 1.0 - float(fog.a));
		vec4 res;
		if ((scene_data_block.data.volumetric_fog_sampling & 0x100u) != 0u) {
			// rendering/environment/fog/use_legacy_blending
			res.a = fixed_fog.a * volumetric_fog.a;
			res.rgb = mix(volumetric_fog.rgb, fixed_fog.rgb, volumetric_fog.a);
		} else {
			res.a = fixed_fog.a * volumetric_fog.a;
			res.rgb = fixed_fog.rgb * volumetric_fog.a + volumetric_fog.rgb;
		}
		// Back to Mobile's colour and opacity, applied as mix(colour, fog.rgb, fog.a).
		float opacity = 1.0 - res.a;
		fog = hvec4(hvec3(opacity > 1e-4 ? res.rgb / opacity : vec3(0.0)), half(opacity));
	}

#endif //!CUSTOM_FOG_USED

#endif //!FOG_DISABLED
#endif //!MODE_RENDER_DEPTH

	/////////////////////// DECALS ////////////////////////////////

#ifndef MODE_RENDER_DEPTH

	vec3 vertex_ddx = dFdx(vertex);
	vec3 vertex_ddy = dFdy(vertex);

	uint decal_count = sc_decals(8);
	uvec2 decal_indices = instances.data[draw_call.instance_index].decals;
	for (uint i = 0; i < decal_count; i++) {
		uint decal_index = (i > 3) ? ((decal_indices.y >> ((i - 4) * 8)) & 0xFF) : ((decal_indices.x >> (i * 8)) & 0xFF);
		if (decal_index == 0xFF) {
			break;
		}

		vec3 uv_local = (decals.data[decal_index].xform * vec4(vertex, 1.0)).xyz;
		if (any(lessThan(uv_local, vec3(0.0, -1.0, 0.0))) || any(greaterThan(uv_local, vec3(1.0)))) {
			continue; //out of decal
		}

		float fade = pow(1.0 - (uv_local.y > 0.0 ? uv_local.y : -uv_local.y), uv_local.y > 0.0 ? decals.data[decal_index].upper_fade : decals.data[decal_index].lower_fade);

		if (decals.data[decal_index].normal_fade > 0.0) {
			fade *= smoothstep(decals.data[decal_index].normal_fade, 1.0, dot(vec3(geo_normal), decals.data[decal_index].normal) * 0.5 + 0.5);
		}

		//we need ddx/ddy for mipmaps, so simulate them
		vec2 ddx = (decals.data[decal_index].xform * vec4(vertex_ddx, 0.0)).xz;
		vec2 ddy = (decals.data[decal_index].xform * vec4(vertex_ddy, 0.0)).xz;

		if (decals.data[decal_index].albedo_rect != vec4(0.0)) {
			//has albedo
			vec4 decal_albedo;
			if (sc_decal_use_mipmaps()) {
				decal_albedo = textureGrad(sampler2D(decal_atlas_srgb, decal_sampler), uv_local.xz * decals.data[decal_index].albedo_rect.zw + decals.data[decal_index].albedo_rect.xy, ddx * decals.data[decal_index].albedo_rect.zw, ddy * decals.data[decal_index].albedo_rect.zw);
			} else {
				decal_albedo = textureLod(sampler2D(decal_atlas_srgb, decal_sampler), uv_local.xz * decals.data[decal_index].albedo_rect.zw + decals.data[decal_index].albedo_rect.xy, 0.0);
			}
			decal_albedo *= decals.data[decal_index].modulate;
			decal_albedo.a *= fade;
			albedo = hvec3(mix(vec3(albedo), decal_albedo.rgb, decal_albedo.a * decals.data[decal_index].albedo_mix));

			if (decals.data[decal_index].normal_rect != vec4(0.0)) {
				vec3 decal_normal;
				if (sc_decal_use_mipmaps()) {
					decal_normal = textureGrad(sampler2D(decal_atlas, decal_sampler), uv_local.xz * decals.data[decal_index].normal_rect.zw + decals.data[decal_index].normal_rect.xy, ddx * decals.data[decal_index].normal_rect.zw, ddy * decals.data[decal_index].normal_rect.zw).xyz;
				} else {
					decal_normal = textureLod(sampler2D(decal_atlas, decal_sampler), uv_local.xz * decals.data[decal_index].normal_rect.zw + decals.data[decal_index].normal_rect.xy, 0.0).xyz;
				}
				decal_normal.xy = decal_normal.xy * vec2(2.0, -2.0) - vec2(1.0, -1.0); //users prefer flipped y normal maps in most authoring software
				decal_normal.z = sqrt(max(0.0, 1.0 - dot(decal_normal.xy, decal_normal.xy)));
				//convert to view space, use xzy because y is up
				decal_normal = (decals.data[decal_index].normal_xform * decal_normal.xzy).xyz;

				normal = hvec3(normalize(mix(vec3(normal), decal_normal, decal_albedo.a)));
			}

			if (decals.data[decal_index].orm_rect != vec4(0.0)) {
				vec3 decal_orm;
				if (sc_decal_use_mipmaps()) {
					decal_orm = textureGrad(sampler2D(decal_atlas, decal_sampler), uv_local.xz * decals.data[decal_index].orm_rect.zw + decals.data[decal_index].orm_rect.xy, ddx * decals.data[decal_index].orm_rect.zw, ddy * decals.data[decal_index].orm_rect.zw).xyz;
				} else {
					decal_orm = textureLod(sampler2D(decal_atlas, decal_sampler), uv_local.xz * decals.data[decal_index].orm_rect.zw + decals.data[decal_index].orm_rect.xy, 0.0).xyz;
				}
				ao = half(mix(float(ao), decal_orm.r, decal_albedo.a));
				roughness = half(mix(float(roughness), decal_orm.g, decal_albedo.a));
				metallic = half(mix(float(metallic), decal_orm.b, decal_albedo.a));
			}
		}

		if (decals.data[decal_index].emission_rect != vec4(0.0)) {
			//emission is additive, so its independent from albedo
			if (sc_decal_use_mipmaps()) {
				emission += hvec3(textureGrad(sampler2D(decal_atlas_srgb, decal_sampler), uv_local.xz * decals.data[decal_index].emission_rect.zw + decals.data[decal_index].emission_rect.xy, ddx * decals.data[decal_index].emission_rect.zw, ddy * decals.data[decal_index].emission_rect.zw).xyz * decals.data[decal_index].emission_energy * fade);
			} else {
				emission += hvec3(textureLod(sampler2D(decal_atlas_srgb, decal_sampler), uv_local.xz * decals.data[decal_index].emission_rect.zw + decals.data[decal_index].emission_rect.xy, 0.0).xyz * decals.data[decal_index].emission_energy * fade);
			}
		}
	}
#endif //!MODE_RENDER_DEPTH

	/////////////////////// LIGHTING //////////////////////////////

#ifdef NORMAL_USED
	if (sc_scene_roughness_limiter_enabled()) {
		//https://www.jp.square-enix.com/tech/library/pdf/ImprovedGeometricSpecularAA.pdf
		// SPIR-V Validation claims that derivatives of FP16 vectors are not valid code generation (see #108009).
		vec3 dn = vec3(normal);
		vec3 dndu = dFdx(dn), dndv = dFdy(dn);
		half roughness2 = roughness * roughness;
		half variance = half(scene_data.roughness_limiter_amount) * half(dot(dndu, dndu) + dot(dndv, dndv));
		half kernelRoughness2 = min(half(2.0) * variance, half(scene_data.roughness_limiter_limit));
		half filteredRoughness2 = min(half(1.0), roughness2 + kernelRoughness2);
		roughness = sqrt(filteredRoughness2);
	}
#endif // NORMAL_USED
	//apply energy conservation

	hvec3 indirect_specular_light = hvec3(0.0);
	hvec3 energy_compensation = hvec3(1.0);
	hvec3 direct_specular_light = hvec3(0.0);
	hvec3 diffuse_light = hvec3(0.0);
	hvec3 ambient_light = hvec3(0.0);

#ifndef MODE_UNSHADED
	// Used in regular draw pass and when drawing SDFs for SDFGI and materials for VoxelGI.
	emission *= half(scene_data.emissive_exposure_normalization);
#endif

#if !defined(MODE_RENDER_DEPTH) && !defined(MODE_UNSHADED)

#ifdef LIGHT_ANISOTROPY_USED
	// The anisotropic lobe's frame squared to the normal it lights. The normal map (and decals) bend `normal` after the
	// mesh's tangent frame is set, and D_GGX_anisotropic()/V_GGX_anisotropic() take T, B and N as orthonormal: a stale
	// frame turned a tilt along the tangent into one towards the view. Gram-Schmidt, as pbrt-v4's shading frame and the
	// path tracer's prepareBRDFData() (brdf_inc.glsl) do: the tangent onto the shaded plane, the binormal across it.
	{
		hvec3 t_sq = tangent - dot(tangent, normal) * normal;
		if (dot(t_sq, t_sq) > half(1e-4)) {
			tangent = normalize(t_sq);
			binormal = cross(normal, tangent);
		}
	}
#endif

#ifndef AMBIENT_LIGHT_DISABLED
#ifdef BENT_NORMAL_MAP_USED
	hvec3 indirect_normal = bent_normal_vector;
#else
	hvec3 indirect_normal = normal;
#endif

	// The sky's light through the clouds over this point (cloud_sky_light()).
	float sky_light_clouds = cloud_sky_light(vec3(dot(scene_data.inv_view_matrix[0], vec4(vertex, 1.0)), dot(scene_data.inv_view_matrix[1], vec4(vertex, 1.0)), dot(scene_data.inv_view_matrix[2], vec4(vertex, 1.0))),
			vec3(scene_data.inv_view_matrix[0].w, scene_data.inv_view_matrix[1].w, scene_data.inv_view_matrix[2].w));

	if (sc_scene_use_reflection_cubemap()) {
#ifdef LIGHT_ANISOTROPY_USED
		// https://google.github.io/filament/Filament.html#lighting/imagebasedlights/anisotropy
		hvec3 anisotropic_direction = anisotropy >= 0.0 ? binormal : tangent;
		hvec3 anisotropic_tangent = cross(anisotropic_direction, view);
		hvec3 anisotropic_normal = cross(anisotropic_tangent, anisotropic_direction);
		hvec3 bent_normal = normalize(mix(indirect_normal, anisotropic_normal, abs(anisotropy) * clamp(half(5.0) * roughness, half(0.0), half(1.0))));
		hvec3 ref_vec = reflect(-view, bent_normal);
		ref_vec = mix(ref_vec, bent_normal, roughness * roughness);
#else
		hvec3 ref_vec = reflect(-view, indirect_normal);
		ref_vec = mix(ref_vec, indirect_normal, roughness * roughness);
#endif
		half horizon = min(half(1.0) + dot(ref_vec, indirect_normal), half(1.0));
		ref_vec = hvec3(scene_data.radiance_inverse_xform * vec3(ref_vec));
#ifdef USE_RADIANCE_OCTMAP_ARRAY
		float lod;
		half blend = half(modf(float(sqrt(roughness) * MAX_ROUGHNESS_LOD), lod));

		float ref_lod = vec3_to_oct_lod(dFdx(vec3(ref_vec)), dFdy(vec3(ref_vec)), scene_data_block.data.radiance_pixel_size);
		vec2 ref_uv = vec3_to_oct_with_border(ref_vec, vec2(scene_data_block.data.radiance_border_size, 1.0 - scene_data_block.data.radiance_border_size * 2.0));
		vec3 indirect_sample_a = textureLod(sampler2DArray(radiance_octmap, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP), vec3(ref_uv, float(lod)), ref_lod).rgb;
		vec3 indirect_sample_b = textureLod(sampler2DArray(radiance_octmap, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP), vec3(ref_uv, float(lod) + 1.0), ref_lod).rgb;
		vec3 sky_light = mix(indirect_sample_a, indirect_sample_b, float(blend));
#else // USE_RADIANCE_OCTMAP_ARRAY
		float lod = sqrt(roughness) * MAX_ROUGHNESS_LOD;
		vec2 ref_uv = vec3_to_oct_with_border(ref_vec, vec2(scene_data_block.data.radiance_border_size, 1.0 - scene_data_block.data.radiance_border_size * 2.0));
		vec3 sky_light = textureLod(sampler2D(radiance_octmap, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP), ref_uv, lod).rgb;
#endif //USE_RADIANCE_OCTMAP_ARRAY
		indirect_specular_light = half_map_light(sky_light * (REFLECTION_MULTIPLIER * scene_data.IBL_exposure_normalization * sky_light_clouds * scene_data.ambient_light_color_energy.a));
		indirect_specular_light *= horizon * horizon;
	}

#if defined(CUSTOM_RADIANCE_USED)
	indirect_specular_light = mix(indirect_specular_light, custom_radiance.rgb, custom_radiance.a);
#endif // CUSTOM_RADIANCE_USED

#ifndef USE_LIGHTMAP
	//lightmap overrides everything
	if (bool(scene_data.flags & SCENE_DATA_FLAGS_USE_AMBIENT_LIGHT)) {
		ambient_light = hvec3(scene_data.ambient_light_color_energy.rgb);

		if (sc_scene_use_ambient_cubemap()) {
			vec3 ambient_dir = scene_data.radiance_inverse_xform * indirect_normal;
#ifdef USE_RADIANCE_OCTMAP_ARRAY
			float ambient_lod = vec3_to_oct_lod(dFdx(ambient_dir), dFdy(ambient_dir), scene_data_block.data.radiance_pixel_size);
			vec2 ambient_uv = vec3_to_oct_with_border(ambient_dir, vec2(scene_data_block.data.radiance_border_size, 1.0 - scene_data_block.data.radiance_border_size * 2.0));
			vec3 octmap_ambient = textureLod(sampler2DArray(radiance_octmap, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP), vec3(ambient_uv, MAX_ROUGHNESS_LOD), ambient_lod).rgb;
#else
			float roughness_lod = MAX_ROUGHNESS_LOD;
			vec2 ambient_uv = vec3_to_oct_with_border(ambient_dir, vec2(scene_data_block.data.radiance_border_size, 1.0 - scene_data_block.data.radiance_border_size * 2.0));
			vec3 octmap_ambient = textureLod(sampler2D(radiance_octmap, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP), ambient_uv, roughness_lod).rgb;
#endif //USE_RADIANCE_OCTMAP_ARRAY
			hvec3 sky_ambient = half_map_light(octmap_ambient * (REFLECTION_MULTIPLIER * scene_data.IBL_exposure_normalization * sky_light_clouds * scene_data.ambient_light_color_energy.a));
			ambient_light = mix(ambient_light, sky_ambient, half(scene_data.ambient_color_sky_mix));
		}
	}
#endif // !USE_LIGHTMAP

#if defined(CUSTOM_IRRADIANCE_USED)
	ambient_light = mix(ambient_light, custom_irradiance.rgb, custom_irradiance.a);
#endif // CUSTOM_IRRADIANCE_USED
#ifdef GROUND_BOUNCE_USED
	// The sky's light past what hides it, and kept apart the light the ground gives instead. SDFGI, lightmaps and probes
	// below bring their own of both and take their place.
	hvec3 ground_light = hvec3(0.0);
	half ground_ao = half(1.0);
	half ground_share = half(0.0); // what no SDFGI, lightmap or probe covers
#ifndef USE_LIGHTMAP
	ambient_light *= half(sky_visibility);
	ground_share = half(1.0);
	if (ground_bounce.a > 0.0) {
		ground_light = half_map_light(ground_radiance(ground_bounce.rgb, ground_sun, vec3(vertex), sc_directional_lights(scene_data.directional_light_count), sc_scene_use_ambient_cubemap(), REFLECTION_MULTIPLIER * scene_data.IBL_exposure_normalization * sky_light_clouds * scene_data.ambient_light_color_energy.a));
	}
#endif // !USE_LIGHTMAP
#endif // GROUND_BOUNCE_USED
#ifdef SIX_WAY_USED
	six_way_t = normalize(vec3(tangent));
	six_way_b = normalize(vec3(binormal));
	six_way_n = normalize(vec3(normal));
#ifndef USE_LIGHTMAP
	if (bool(scene_data.flags & SCENE_DATA_FLAGS_USE_AMBIENT_LIGHT)) {
		ambient_light = hvec3(six_way_ambient(scene_data.ambient_light_color_energy.rgb, sc_scene_use_ambient_cubemap(), REFLECTION_MULTIPLIER * scene_data.IBL_exposure_normalization * sky_light_clouds * scene_data.ambient_light_color_energy.a, scene_data.ambient_color_sky_mix));
	}
#endif // !USE_LIGHTMAP
#endif // SIX_WAY_USED
#ifdef LIGHT_CLEARCOAT_USED
	hvec3 cc_specular_light = hvec3(0.0);
	hvec3 cc_ref_vec = hvec3(0.0);

	if (sc_scene_use_reflection_cubemap()) {
		cc_ref_vec = reflect(-view, geo_normal);
		cc_ref_vec = mix(cc_ref_vec, geo_normal, mix(half(0.001), half(0.1), clearcoat_roughness));

		hvec3 cc_radiance_ref_vec = hvec3(scene_data.radiance_inverse_xform * vec3(cc_ref_vec));
		float roughness_lod = sqrt(mix(0.001, 0.1, float(clearcoat_roughness))) * MAX_ROUGHNESS_LOD;
#ifdef USE_RADIANCE_OCTMAP_ARRAY

		float lod;
		half blend = half(modf(roughness_lod, lod));

		float ref_lod = vec3_to_oct_lod(dFdx(vec3(cc_radiance_ref_vec)), dFdy(vec3(cc_radiance_ref_vec)), scene_data_block.data.radiance_pixel_size);
		vec2 ref_uv = vec3_to_oct_with_border(cc_radiance_ref_vec, vec2(scene_data_block.data.radiance_border_size, 1.0 - scene_data_block.data.radiance_border_size * 2.0));
		vec3 clearcoat_sample_a = textureLod(sampler2DArray(radiance_octmap, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP), vec3(ref_uv, lod), ref_lod).rgb;
		vec3 clearcoat_sample_b = textureLod(sampler2DArray(radiance_octmap, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP), vec3(ref_uv, lod + 1), ref_lod).rgb;
		vec3 clearcoat_light = mix(clearcoat_sample_a, clearcoat_sample_b, float(blend));
#else
		vec2 ref_uv = vec3_to_oct_with_border(cc_radiance_ref_vec, vec2(scene_data_block.data.radiance_border_size, 1.0 - scene_data_block.data.radiance_border_size * 2.0));
		vec3 clearcoat_light = textureLod(sampler2D(radiance_octmap, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP), ref_uv, roughness_lod).rgb;

#endif //USE_RADIANCE_OCTMAP_ARRAY
		cc_specular_light += half_map_light(clearcoat_light * (REFLECTION_MULTIPLIER * scene_data.IBL_exposure_normalization * sky_light_clouds * scene_data.ambient_light_color_energy.a));
	}
#endif // LIGHT_CLEARCOAT_USED
#endif // !AMBIENT_LIGHT_DISABLED
#endif //!defined(MODE_RENDER_DEPTH) && !defined(MODE_UNSHADED)

	//radiance

#if !defined(MODE_RENDER_DEPTH) && !defined(MODE_UNSHADED)
#ifndef AMBIENT_LIGHT_DISABLED
#ifdef USE_LIGHTMAP

	//lightmap
	if (bool(instances.data[draw_call.instance_index].flags & INSTANCE_FLAGS_USE_LIGHTMAP_CAPTURE)) { //has lightmap capture
#ifdef GROUND_BOUNCE_USED
		ground_share = half(0.0);
#endif
		uint index = instances.data[draw_call.instance_index].gi_offset;

		// The world normal.
		hvec3 wnormal = hmat3(inv_view_matrix) * indirect_normal;

		// The SH coefficients used for evaluating diffuse data from SH probes.
		const half c[5] = half[](
				half(0.886227), // l0 				sqrt(1.0/(4.0*PI)) 	* PI
				half(1.023327), // l1 				sqrt(3.0/(4.0*PI)) 	* PI*2.0/3.0
				half(0.858086), // l2n2, l2n1, l2p1	sqrt(15.0/(4.0*PI)) * PI*1.0/4.0
				half(0.247708), // l20 				sqrt(5.0/(16.0*PI)) * PI*1.0/4.0
				half(0.429043) // l2p2 			sqrt(15.0/(16.0*PI))* PI*1.0/4.0
		);

		half norm = half(scene_data.IBL_exposure_normalization);
		ambient_light += c[0] * hvec3(lightmap_captures.data[index].sh[0].rgb) * norm;
		ambient_light += c[1] * hvec3(lightmap_captures.data[index].sh[1].rgb) * wnormal.y * norm;
		ambient_light += c[1] * hvec3(lightmap_captures.data[index].sh[2].rgb) * wnormal.z * norm;
		ambient_light += c[1] * hvec3(lightmap_captures.data[index].sh[3].rgb) * wnormal.x * norm;
		ambient_light += c[2] * hvec3(lightmap_captures.data[index].sh[4].rgb) * wnormal.x * wnormal.y * norm;
		ambient_light += c[2] * hvec3(lightmap_captures.data[index].sh[5].rgb) * wnormal.y * wnormal.z * norm;
		ambient_light += c[3] * hvec3(lightmap_captures.data[index].sh[6].rgb) * (half(3.0) * wnormal.z * wnormal.z - half(1.0)) * norm;
		ambient_light += c[2] * hvec3(lightmap_captures.data[index].sh[7].rgb) * wnormal.x * wnormal.z * norm;
		ambient_light += c[4] * hvec3(lightmap_captures.data[index].sh[8].rgb) * (wnormal.x * wnormal.x - wnormal.y * wnormal.y) * norm;

	} else if (bool(instances.data[draw_call.instance_index].flags & INSTANCE_FLAGS_USE_LIGHTMAP)) { // has actual lightmap
		bool uses_sh = bool(instances.data[draw_call.instance_index].flags & INSTANCE_FLAGS_USE_SH_LIGHTMAP);
		uint ofs = instances.data[draw_call.instance_index].gi_offset & 0xFFFF;
		uint slice = instances.data[draw_call.instance_index].gi_offset >> 16;
		vec3 uvw;
		uvw.xy = uv2 * instances.data[draw_call.instance_index].lightmap_uv_scale.zw + instances.data[draw_call.instance_index].lightmap_uv_scale.xy;
		uvw.z = float(slice);

		if (uses_sh) {
			uvw.z *= 4.0; //SH textures use 4 times more data
			hvec3 lm_light_l0;
			hvec3 lm_light_l1n1;
			hvec3 lm_light_l1_0;
			hvec3 lm_light_l1p1;

			if (sc_use_lightmap_bicubic_filter()) {
				lm_light_l0 = hvec3(textureArray_bicubic(lightmap_textures[ofs], uvw + vec3(0.0, 0.0, 0.0), lightmaps.data[ofs].light_texture_size).rgb);
				lm_light_l1n1 = hvec3((textureArray_bicubic(lightmap_textures[ofs], uvw + vec3(0.0, 0.0, 1.0), lightmaps.data[ofs].light_texture_size).rgb - vec3(0.5)) * 2.0);
				lm_light_l1_0 = hvec3((textureArray_bicubic(lightmap_textures[ofs], uvw + vec3(0.0, 0.0, 2.0), lightmaps.data[ofs].light_texture_size).rgb - vec3(0.5)) * 2.0);
				lm_light_l1p1 = hvec3((textureArray_bicubic(lightmap_textures[ofs], uvw + vec3(0.0, 0.0, 3.0), lightmaps.data[ofs].light_texture_size).rgb - vec3(0.5)) * 2.0);
			} else {
				lm_light_l0 = hvec3(textureLod(sampler2DArray(lightmap_textures[ofs], SAMPLER_LINEAR_CLAMP), uvw + vec3(0.0, 0.0, 0.0), 0.0).rgb);
				lm_light_l1n1 = hvec3((textureLod(sampler2DArray(lightmap_textures[ofs], SAMPLER_LINEAR_CLAMP), uvw + vec3(0.0, 0.0, 1.0), 0.0).rgb - vec3(0.5)) * 2.0);
				lm_light_l1_0 = hvec3((textureLod(sampler2DArray(lightmap_textures[ofs], SAMPLER_LINEAR_CLAMP), uvw + vec3(0.0, 0.0, 2.0), 0.0).rgb - vec3(0.5)) * 2.0);
				lm_light_l1p1 = hvec3((textureLod(sampler2DArray(lightmap_textures[ofs], SAMPLER_LINEAR_CLAMP), uvw + vec3(0.0, 0.0, 3.0), 0.0).rgb - vec3(0.5)) * 2.0);
			}

			hvec3 n = hvec3(normalize(lightmaps.data[ofs].normal_xform * indirect_normal));
			half exposure_normalization = half(lightmaps.data[ofs].exposure_normalization);

			ambient_light += lm_light_l0 * exposure_normalization;
			ambient_light += lm_light_l1n1 * n.y * lm_light_l0 * exposure_normalization * half(4.0);
			ambient_light += lm_light_l1_0 * n.z * lm_light_l0 * exposure_normalization * half(4.0);
			ambient_light += lm_light_l1p1 * n.x * lm_light_l0 * exposure_normalization * half(4.0);
		} else {
			if (sc_use_lightmap_bicubic_filter()) {
				ambient_light += hvec3(textureArray_bicubic(lightmap_textures[ofs], uvw, lightmaps.data[ofs].light_texture_size).rgb * lightmaps.data[ofs].exposure_normalization);
			} else {
				ambient_light += hvec3(textureLod(sampler2DArray(lightmap_textures[ofs], SAMPLER_LINEAR_CLAMP), uvw, 0.0).rgb * lightmaps.data[ofs].exposure_normalization);
			}
		}
	}

	// No GI nor non low end mode...

#else // !USE_LIGHTMAP

	// SDFGI probes (rendering/global_illumination/sdfgi/mobile/enabled): every surface reads the probes, as Forward+
	// reads them for dynamic objects (scene_forward_clustered.glsl, sc_use_forward_gi()); Mobile has no screen-space
	// gather pass. Energy as Forward+'s gather applies it (environment/gi.glsl).
	if (sc_use_sdfgi()) {
		// World orientation, still relative to the camera.
		vec3 cam_pos = mat3(inv_view_matrix) * vertex;
		vec3 cam_normal = mat3(inv_view_matrix) * vec3(indirect_normal);
		vec3 cam_reflection = mat3(inv_view_matrix) * reflect(-vec3(view), vec3(indirect_normal));

		cam_pos.y *= sdfgi.y_mult;
		cam_normal.y *= sdfgi.y_mult;
		cam_normal = normalize(cam_normal);
		cam_reflection.y *= sdfgi.y_mult;
		cam_reflection = normalize(cam_reflection);

		uint cascade = 0xFFFFFFFF;
		vec3 cascade_pos;
		for (uint i = 0; i < sdfgi.max_cascades; i++) {
			cascade_pos = (cam_pos - sdfgi.cascades[i].position) * sdfgi.cascades[i].to_probe;
			if (any(lessThan(cascade_pos, vec3(0.0))) || any(greaterThanEqual(cascade_pos, sdfgi.cascade_probe_size))) {
				continue;
			}
			cascade = i;
			break;
		}

		if (cascade < SDFGI_MAX_CASCADES) {
#ifdef GROUND_BOUNCE_USED
			ground_share = half(0.0);
#endif
			bool use_specular = true;
			float blend;
			vec3 diffuse, specular;
			sdfgi_process(cascade, cascade_pos, cam_pos, cam_normal, cam_reflection, use_specular, float(roughness), diffuse, specular, blend);
			diffuse *= sdfgi.energy;
			specular *= sdfgi.energy;

			if (blend > 0.0) {
				if (cascade == sdfgi.max_cascades - 1) {
					// Past the last cascade: fade to the environment's ambient and reflection.
					diffuse = mix(diffuse, vec3(ambient_light), blend);
#ifdef GROUND_BOUNCE_USED
					ground_share = half(blend);
#endif
					specular = mix(specular, vec3(indirect_specular_light), blend);
				} else {
					vec3 diffuse2, specular2;
					float blend2;
					cascade_pos = (cam_pos - sdfgi.cascades[cascade + 1].position) * sdfgi.cascades[cascade + 1].to_probe;
					sdfgi_process(cascade + 1, cascade_pos, cam_pos, cam_normal, cam_reflection, use_specular, float(roughness), diffuse2, specular2, blend2);
					diffuse = mix(diffuse, diffuse2 * sdfgi.energy, blend);
					specular = mix(specular, specular2 * sdfgi.energy, blend);
				}
			}

			ambient_light = hvec3(diffuse);
			indirect_specular_light = hvec3(specular);
		}
	}

#endif // USE_LIGHTMAP

#if !defined(MODE_RENDER_DEPTH) && !defined(MODE_RENDER_MOTION_VECTORS)
	// Screen-space ambient occlusion from the depth prepass, combined as Forward+ does: it darkens ambient light, and
	// direct light by ssao_light_affect.
	if (sc_use_ssao()) {
		half ssao = half(texture(multiviewSampler(ao_buffer, SAMPLER_LINEAR_CLAMP), multiview_uv(screen_uv)).r);
#ifdef GROUND_BOUNCE_USED
		ground_ao = ssao;
		// Of the hidden sky and what hides it nearby, the darker one, not both: the ambient light has the first already.
		ssao = half(min(float(ssao) / max(mix(1.0, sky_visibility, float(ground_share)), 1e-3), 1.0));
#endif
		ao = min(ao, ssao);
		ao_light_affect = mix(ao_light_affect, max(ao_light_affect, half(scene_data.ssao_light_affect)), half(scene_data.ssao_ao_affect));
	}
#endif

	uint reflection_probe_count = sc_reflection_probes(8);
	if (reflection_probe_count > 0) {
		hvec4 reflection_accum = hvec4(0.0);
		hvec4 ambient_accum = hvec4(0.0);
#ifdef LIGHT_CLEARCOAT_USED
		hvec4 cc_reflection_accum = hvec4(0.0);
#endif

#ifdef LIGHT_ANISOTROPY_USED
		// https://google.github.io/filament/Filament.html#lighting/imagebasedlights/anisotropy
		hvec3 anisotropic_direction = anisotropy >= 0.0 ? binormal : tangent;
		hvec3 anisotropic_tangent = cross(anisotropic_direction, view);
		hvec3 anisotropic_normal = cross(anisotropic_tangent, anisotropic_direction);
		hvec3 bent_normal = normalize(mix(normal, anisotropic_normal, abs(anisotropy) * clamp(half(5.0) * roughness, half(0.0), half(1.0))));
#else
		hvec3 bent_normal = normal;
#endif
		hvec3 ref_vec = normalize(reflect(-view, bent_normal));
		// Interpolate between mirror and rough reflection by using linear_roughness * linear_roughness.
		ref_vec = mix(ref_vec, bent_normal, roughness * roughness * roughness * roughness);

		uvec2 reflection_indices = instances.data[draw_call.instance_index].reflection_probes;
		for (uint i = 0; i < reflection_probe_count; i++) {
			uint reflection_index = (i > 3) ? ((reflection_indices.y >> ((i - 4) * 8)) & 0xFF) : ((reflection_indices.x >> (i * 8)) & 0xFF);
			if (reflection_index == 0xFF) {
				break;
			}

#ifndef LIGHT_CLEARCOAT_USED
			if (reflection_accum.a >= half(1.0) && ambient_accum.a >= half(1.0)) {
				break;
			}
#else
			if (reflection_accum.a >= half(1.0) && cc_reflection_accum.a >= half(1.0) && ambient_accum.a >= half(1.0)) {
				break;
			}
#endif // LIGHT_CLEARCOAT_USED

			reflection_process(reflection_index, vertex, ref_vec, normal, roughness, ambient_light,
#ifdef LIGHT_CLEARCOAT_USED
					cc_ref_vec, mix(half(0.001), half(0.1), clearcoat_roughness), cc_reflection_accum,
#endif
					ambient_accum, reflection_accum);
		}

		if (ambient_accum.a < half(1.0)) {
			ambient_accum.rgb = ambient_light * (half(1.0) - ambient_accum.a) + ambient_accum.rgb;
		}

		if (reflection_accum.a < half(1.0)) {
			reflection_accum.rgb = indirect_specular_light * (half(1.0) - reflection_accum.a) + reflection_accum.rgb;
		}

#ifdef LIGHT_CLEARCOAT_USED
		if (cc_reflection_accum.a < half(1.0)) {
			cc_reflection_accum.rgb = cc_specular_light * (half(1.0) - reflection_accum.a) + cc_reflection_accum.rgb;
		}
#endif

		if (reflection_accum.a > half(0.0)) {
			indirect_specular_light = reflection_accum.rgb;
		}

#ifdef LIGHT_CLEARCOAT_USED
		if (cc_reflection_accum.a > half(0.0)) {
			cc_specular_light = cc_reflection_accum.rgb;
		}
#endif

#if !defined(USE_LIGHTMAP)
		if (ambient_accum.a > half(0.0)) {
			ambient_light = ambient_accum.rgb;
#ifdef GROUND_BOUNCE_USED
			ground_share *= max(half(1.0) - ambient_accum.a, half(0.0)); // a probe holds the ground
#endif
		}
#endif
	} //Reflection probes

	// finalize ambient light here
	ambient_light *= ao;
#ifndef SPECULAR_OCCLUSION_DISABLED
#ifdef BENT_NORMAL_MAP_USED
	// Simplified bent normal occlusion.
	half cos_b = max(dot(reflect(-view, normal), bent_normal_vector), half(0.0));
	half specular_occlusion = clamp((ao - (half(1.0) - cos_b)) / roughness, half(0.0), half(1.0));
	specular_occlusion = mix(specular_occlusion, cos_b * (half(1.0) - ao), roughness);
	indirect_specular_light *= specular_occlusion;
#else // BENT_NORMAL_MAP_USED
	half specular_occlusion = (ambient_light.r * half(0.3) + ambient_light.g * half(0.59) + ambient_light.b * half(0.11)) * half(2.0); // Luminance of ambient light.
	specular_occlusion = min(specular_occlusion * half(4.0), half(1.0)); // This multiplication preserves speculars on bright areas.

	half reflective_f = (half(1.0) - roughness) * metallic;
	// 10.0 is a magic number, it gives the intended effect in most scenarios.
	// Low enough for occlusion, high enough for reaction to lights and shadows.
	specular_occlusion = max(min(reflective_f * specular_occlusion * half(10.0), half(1.0)), specular_occlusion);
	indirect_specular_light *= specular_occlusion;
#endif // BENT_NORMAL_MAP_USED
#endif // USE_SPECULAR_OCCLUSION
#ifdef GROUND_BOUNCE_USED
	// After the specular occlusion, which takes little ambient light for little sky to reflect: the ground's light
	// must not bring the sky's reflection back where the ground hides it. The ground reflects there instead.
	if (ground_share > half(0.0) && ground_bounce.a > 0.0) {
		vec3 ground_up = vec3(scene_data.view_matrix[0].y, scene_data.view_matrix[1].y, scene_data.view_matrix[2].y);
		ambient_light += ground_light * (half(ground_bounce.a) * ground_share * ground_ao);
		indirect_specular_light = mix(indirect_specular_light, ground_light * ground_ao, ground_share * half(ground_reflection_share(dot(ground_up, reflect(-vec3(view), vec3(normal))), float(roughness), ground_bounce.a)));
	}
#endif
	ambient_light *= albedo.rgb;

#endif // !AMBIENT_LIGHT_DISABLED

	// convert ao to direct light ao
	ao = mix(half(1.0), ao, ao_light_affect);

	//this saves some VGPRs
	hvec3 f0 = F0(metallic, specular, albedo);

#ifdef LIGHT_CLEARCOAT_USED
	// The base layer's f0 is computed assuming an interface from air to an IOR
	// of 1.5, but the clear coat layer forms an interface from IOR 1.5 to IOR
	// 1.5. We recompute f0 by first computing its IOR, then reconverting to f0
	// by using the correct interface
	f0 = mix(f0, f0_Clear_Coat_To_Surface(f0), clearcoat);
#endif

#ifndef AMBIENT_LIGHT_DISABLED
	{
#if defined(DIFFUSE_TOON)
		//simplify for toon, as
		indirect_specular_light *= specular * metallic * albedo * half(2.0);
#else

		// scales the specular reflections, needs to be computed before lighting happens,
		// but after environment, GI, and reflection probes are added
		// Environment brdf approximation (Lazarov 2013)
		// see https://www.unrealengine.com/en-US/blog/physically-based-shading-on-mobile
		const hvec4 c0 = hvec4(-1.0, -0.0275, -0.572, 0.022);
		const hvec4 c1 = hvec4(1.0, 0.0425, 1.04, -0.04);
		hvec4 r = roughness * c0 + c1;
		half ndotv = clamp(dot(normal, view), half(0.0), half(1.0));
		half a004 = min(r.x * r.x, exp2(half(-9.28) * ndotv)) * r.x + r.y;
		hvec2 env = hvec2(-1.04, 1.04) * a004 + r.zw;

		// Light that bounces more than once between microfacets, which rough metal would lose, as on Forward+. The two
		// terms together are what a white mirror of this roughness reflects.
		// https://google.github.io/filament/Filament.html#listing_energycompensationimpl
		energy_compensation = hvec3(1.0) + f0 * (half(1.0) / (env.x + env.y) - half(1.0));

		indirect_specular_light *= energy_compensation * (env.x * f0 + env.y * clamp(half(50.0) * f0.g, metallic, half(1.0)));

#ifdef LIGHT_CLEARCOAT_USED
		half geo_NdotV = max(dot(geo_normal, view), half(0.0001)); // We want to use geometric normal, not normal_map
		// The clearcoat layer assumes an IOR of 1.5 (4% reflectance).
		// Attenuate underlying diffuse/specular by clearcoat fresnel (ONLY fresnel, hence we don't just invert the BRDF below).
		half NdotV5 = SchlickFresnel(geo_NdotV);
		half F = mix(half(0.04), half(1.0), NdotV5) * clearcoat;
		half cc_attenuation = half(1.0) - F;

		ambient_light *= cc_attenuation;
		indirect_specular_light *= cc_attenuation;

		// We don't need a BRDF approximation for clearcoat, so we can use the fresnel directly.
		indirect_specular_light += cc_specular_light * F;
#endif

#endif // DIFFUSE_TOON
	}

#endif // !AMBIENT_LIGHT_DISABLED
#endif // !defined(MODE_RENDER_DEPTH) && !defined(MODE_UNSHADED)

// LIGHTING
#if !defined(MODE_RENDER_DEPTH) && !defined(MODE_UNSHADED)
#ifdef USE_VERTEX_LIGHTING
	diffuse_light += hvec3(diffuse_light_interp.rgb);
	direct_specular_light += hvec3(specular_light_interp.rgb) * f0;
#endif

	uint directional_lights_count = sc_directional_lights(scene_data.directional_light_count);
	if (directional_lights_count > 0) {
#ifndef SHADOWS_DISABLED
		// Do shadow and lighting in two passes to reduce register pressure
		half shadows[8];

		half shadowmask = half(1.0);

#ifdef USE_LIGHTMAP
		uint shadowmask_mode = LIGHTMAP_SHADOWMASK_MODE_NONE;

		if (bool(instances.data[draw_call.instance_index].flags & INSTANCE_FLAGS_USE_LIGHTMAP)) {
			const uint ofs = instances.data[draw_call.instance_index].gi_offset & 0xFFFF;
			shadowmask_mode = lightmaps.data[ofs].flags;

			if (shadowmask_mode != LIGHTMAP_SHADOWMASK_MODE_NONE) {
				const uint slice = instances.data[draw_call.instance_index].gi_offset >> 16;
				const vec2 scaled_uv = uv2 * instances.data[draw_call.instance_index].lightmap_uv_scale.zw + instances.data[draw_call.instance_index].lightmap_uv_scale.xy;
				const vec3 uvw = vec3(scaled_uv, float(slice));

				if (sc_use_lightmap_bicubic_filter()) {
					shadowmask = half(textureArray_bicubic(lightmap_textures[MAX_LIGHTMAP_TEXTURES + ofs], uvw, lightmaps.data[ofs].light_texture_size).x);
				} else {
					shadowmask = half(textureLod(sampler2DArray(lightmap_textures[MAX_LIGHTMAP_TEXTURES + ofs], SAMPLER_LINEAR_CLAMP), uvw, 0.0).x);
				}
			}
		}

		if (shadowmask_mode != LIGHTMAP_SHADOWMASK_MODE_ONLY) {
#endif // USE_LIGHTMAP

#ifdef USE_VERTEX_LIGHTING
			// Only process the first light's shadow for vertex lighting.
			for (uint i = 0; i < 1; i++) {
#else
		for (uint i = 0; i < directional_lights_count; i++) {
#endif
				if (!bool(directional_lights.data[i].mask & instances.data[draw_call.instance_index].layer_mask)) {
					continue; //not masked
				}

				if (directional_lights.data[i].bake_mode == LIGHT_BAKE_STATIC && bool(instances.data[draw_call.instance_index].flags & INSTANCE_FLAGS_USE_LIGHTMAP)) {
					continue; // Statically baked light and object uses lightmap, skip.
				}

				half shadow = half(1.0);

				if (directional_lights.data[i].shadow_opacity > 0.001) {
					float depth_z = -vertex.z;

					vec4 pssm_coord;
					float blur_factor;
					hvec3 light_dir = hvec3(directional_lights.data[i].direction);
					hvec3 base_normal_bias = geo_normal * (half(1.0) - max(half(0.0), dot(light_dir, -geo_normal)));

#define BIAS_FUNC(m_var, m_idx) \
	hvec3 normal_bias = base_normal_bias * half(directional_lights.data[i].shadow_normal_bias[m_idx]); \
	normal_bias -= light_dir * dot(light_dir, normal_bias); \
	normal_bias += light_dir * half(directional_lights.data[i].shadow_bias[m_idx] + directional_shadow_offset); \
	m_var.xyz += vec3(normal_bias);

					if (depth_z < directional_lights.data[i].shadow_split_offsets.x) {
						vec4 v = vec4(vertex, 1.0);

						BIAS_FUNC(v, 0)

						pssm_coord = (directional_lights.data[i].shadow_matrix1 * v);
						blur_factor = 1.0;
					} else if (depth_z < directional_lights.data[i].shadow_split_offsets.y) {
						vec4 v = vec4(vertex, 1.0);

						BIAS_FUNC(v, 1)

						pssm_coord = (directional_lights.data[i].shadow_matrix2 * v);
						// Adjust shadow blur with reference to the first split to reduce discrepancy between shadow splits.
						blur_factor = directional_lights.data[i].shadow_split_offsets.x / directional_lights.data[i].shadow_split_offsets.y;
					} else if (depth_z < directional_lights.data[i].shadow_split_offsets.z) {
						vec4 v = vec4(vertex, 1.0);

						BIAS_FUNC(v, 2)

						pssm_coord = (directional_lights.data[i].shadow_matrix3 * v);
						// Adjust shadow blur with reference to the first split to reduce discrepancy between shadow splits.
						blur_factor = directional_lights.data[i].shadow_split_offsets.x / directional_lights.data[i].shadow_split_offsets.z;
					} else {
						vec4 v = vec4(vertex, 1.0);

						BIAS_FUNC(v, 3)

						pssm_coord = (directional_lights.data[i].shadow_matrix4 * v);
						// Adjust shadow blur with reference to the first split to reduce discrepancy between shadow splits.
						blur_factor = directional_lights.data[i].shadow_split_offsets.x / directional_lights.data[i].shadow_split_offsets.w;
					}

					pssm_coord /= pssm_coord.w;

					bool blend_split = sc_directional_light_blend_split(i);
					float blend_split_weight = blend_split ? 1.0f : 0.0f;
					shadow = half(sample_directional_pcf_shadow(directional_shadow_atlas, scene_data.directional_shadow_pixel_size * directional_lights.data[i].soft_shadow_scale * (blur_factor + (1.0 - blur_factor) * blend_split_weight), pssm_coord, scene_data.taa_frame_count));

					if (blend_split) {
						half pssm_blend;
						float blur_factor2;

						if (depth_z < directional_lights.data[i].shadow_split_offsets.x) {
							vec4 v = vec4(vertex, 1.0);
							BIAS_FUNC(v, 1)
							pssm_coord = (directional_lights.data[i].shadow_matrix2 * v);
							pssm_blend = half(smoothstep(directional_lights.data[i].shadow_split_offsets.x - directional_lights.data[i].shadow_split_offsets.x * 0.1, directional_lights.data[i].shadow_split_offsets.x, depth_z));
							// Adjust shadow blur with reference to the first split to reduce discrepancy between shadow splits.
							blur_factor2 = directional_lights.data[i].shadow_split_offsets.x / directional_lights.data[i].shadow_split_offsets.y;
						} else if (depth_z < directional_lights.data[i].shadow_split_offsets.y) {
							vec4 v = vec4(vertex, 1.0);
							BIAS_FUNC(v, 2)
							pssm_coord = (directional_lights.data[i].shadow_matrix3 * v);
							pssm_blend = half(smoothstep(directional_lights.data[i].shadow_split_offsets.y - directional_lights.data[i].shadow_split_offsets.y * 0.1, directional_lights.data[i].shadow_split_offsets.y, depth_z));
							// Adjust shadow blur with reference to the first split to reduce discrepancy between shadow splits.
							blur_factor2 = directional_lights.data[i].shadow_split_offsets.x / directional_lights.data[i].shadow_split_offsets.z;
						} else if (depth_z < directional_lights.data[i].shadow_split_offsets.z) {
							vec4 v = vec4(vertex, 1.0);
							BIAS_FUNC(v, 3)
							pssm_coord = (directional_lights.data[i].shadow_matrix4 * v);
							pssm_blend = half(smoothstep(directional_lights.data[i].shadow_split_offsets.z - directional_lights.data[i].shadow_split_offsets.z * 0.1, directional_lights.data[i].shadow_split_offsets.z, depth_z));
							// Adjust shadow blur with reference to the first split to reduce discrepancy between shadow splits.
							blur_factor2 = directional_lights.data[i].shadow_split_offsets.x / directional_lights.data[i].shadow_split_offsets.w;
						} else {
							pssm_blend = half(0.0); //if no blend, same coord will be used (divide by z will result in same value, and already cached)
							blur_factor2 = 1.0;
						}

						pssm_coord /= pssm_coord.w;

						half shadow2 = half(sample_directional_pcf_shadow(directional_shadow_atlas, scene_data.directional_shadow_pixel_size * directional_lights.data[i].soft_shadow_scale * (blur_factor2 + (1.0 - blur_factor2) * blend_split_weight), pssm_coord, scene_data.taa_frame_count));
						shadow = mix(shadow, shadow2, pssm_blend);
					}

#ifdef USE_LIGHTMAP
					if (shadowmask_mode == LIGHTMAP_SHADOWMASK_MODE_REPLACE) {
						shadow = mix(shadow, shadowmask, half(smoothstep(directional_lights.data[i].fade_from, directional_lights.data[i].fade_to, vertex.z))); //done with negative values for performance
					} else if (shadowmask_mode == LIGHTMAP_SHADOWMASK_MODE_OVERLAY) {
						shadow = shadowmask * mix(shadow, half(1.0), half(smoothstep(directional_lights.data[i].fade_from, directional_lights.data[i].fade_to, vertex.z))); //done with negative values for performance
					} else {
#endif
						shadow = mix(shadow, half(1.0), half(smoothstep(directional_lights.data[i].fade_from, directional_lights.data[i].fade_to, vertex.z)));
#ifdef USE_LIGHTMAP
					}
#endif

#ifdef USE_VERTEX_LIGHTING
					diffuse_light *= mix(half(1.0), shadow, half(diffuse_light_interp.a));
					direct_specular_light *= mix(half(1.0), shadow, half(specular_light_interp.a));
#endif
#undef BIAS_FUNC
				}

				if (i == 0u) {
					shadow *= half(sun_shadow); // SUN_SHADOW
#ifndef USE_MULTIVIEW
#ifndef SCREEN_SPACE_SHADOWS_DISABLED
					if (sc_use_screen_space_shadows()) {
						half contact_shadow = half(texelFetch(sampler2D(screen_space_shadow, SAMPLER_NEAREST_CLAMP), ivec2(gl_FragCoord.xy), 0).r);
#ifdef LIGHT_BACKLIGHT_USED
						// A leaf lit from behind does not shadow itself, as in Forward+ (docs/ideas/grass-shadow-lod.md).
						vec3 contact_plane = cross(vertex_ddx, vertex_ddy);
						contact_plane *= sign(dot(contact_plane, vec3(view))) / max(length(contact_plane), 1e-20);
						contact_shadow = mix(half(1.0), contact_shadow, half(smoothstep(0.0, 0.25, dot(contact_plane, directional_lights.data[i].direction))));
#endif
						shadow *= contact_shadow;
					}
#endif
#endif
				}
				shadows[i] = shadow;
			}

#ifdef USE_LIGHTMAP
		} else { // shadowmask_mode == LIGHTMAP_SHADOWMASK_MODE_ONLY

#ifdef USE_VERTEX_LIGHTING
			diffuse_light *= mix(half(1.0), shadowmask, half(diffuse_light_interp.a));
			direct_specular_light *= mix(half(1.0), shadowmask, half(specular_light_interp.a));
#endif

			shadows[0] = shadowmask;
		}
#endif // USE_LIGHTMAP

#endif // SHADOWS_DISABLED

#ifndef USE_VERTEX_LIGHTING
		uint directional_lights_count = sc_directional_lights(scene_data.directional_light_count);
		for (uint i = 0; i < directional_lights_count; i++) {
			if (!bool(directional_lights.data[i].mask & instances.data[draw_call.instance_index].layer_mask)) {
				continue; //not masked
			}

			if (directional_lights.data[i].bake_mode == LIGHT_BAKE_STATIC && bool(instances.data[draw_call.instance_index].flags & INSTANCE_FLAGS_USE_LIGHTMAP)) {
				continue; // Statically baked light and object uses lightmap, skip.
			}

#ifdef LIGHT_TRANSMITTANCE_USED
			// Thickness from the shadow map, as in Forward+ (Jimenez et al. 2010, "Real-Time Realistic Skin
			// Translucency"): the way the light went between where it entered the surface and this point. No depth
			// without a shadow map: the full transmittance_depth.
			half transmittance_z = transmittance_depth;
#ifndef SHADOWS_DISABLED
			if (directional_lights.data[i].shadow_opacity > 0.001) {
				float depth_z = -vertex.z;
				mat4 trans_matrix;
				float trans_bias;
				float trans_z_range;

				if (depth_z < directional_lights.data[i].shadow_split_offsets.x) {
					trans_matrix = directional_lights.data[i].shadow_matrix1;
					trans_bias = directional_lights.data[i].shadow_transmittance_bias.x;
					trans_z_range = directional_lights.data[i].shadow_z_range.x;
				} else if (depth_z < directional_lights.data[i].shadow_split_offsets.y) {
					trans_matrix = directional_lights.data[i].shadow_matrix2;
					trans_bias = directional_lights.data[i].shadow_transmittance_bias.y;
					trans_z_range = directional_lights.data[i].shadow_z_range.y;
				} else if (depth_z < directional_lights.data[i].shadow_split_offsets.z) {
					trans_matrix = directional_lights.data[i].shadow_matrix3;
					trans_bias = directional_lights.data[i].shadow_transmittance_bias.z;
					trans_z_range = directional_lights.data[i].shadow_z_range.z;
				} else {
					trans_matrix = directional_lights.data[i].shadow_matrix4;
					trans_bias = directional_lights.data[i].shadow_transmittance_bias.w;
					trans_z_range = directional_lights.data[i].shadow_z_range.w;
				}

				vec4 trans_coord = trans_matrix * vec4(vertex - vec3(geo_normal) * trans_bias, 1.0);
				trans_coord /= trans_coord.w;
				float shadow_z = textureLod(sampler2D(directional_shadow_atlas, SAMPLER_LINEAR_CLAMP), trans_coord.xy, 0.0).r;
				transmittance_z = half((trans_coord.z - shadow_z) * trans_z_range);
			}
#endif // !SHADOWS_DISABLED
#endif // LIGHT_TRANSMITTANCE_USED

			half shadow = half(1.0);
#ifndef SHADOWS_DISABLED
			shadow = mix(half(1.0), shadows[i], half(directional_lights.data[i].shadow_opacity));
#endif
			blur_shadow(shadow);

			vec3 tint = vec3(1.0);
#ifdef DEBUG_DRAW_PSSM_SPLITS
			if (-vertex.z < directional_lights.data[i].shadow_split_offsets.x) {
				tint = vec3(1.0, 0.0, 0.0);
			} else if (-vertex.z < directional_lights.data[i].shadow_split_offsets.y) {
				tint = vec3(0.0, 1.0, 0.0);
			} else if (-vertex.z < directional_lights.data[i].shadow_split_offsets.z) {
				tint = vec3(0.0, 0.0, 1.0);
			} else {
				tint = vec3(1.0, 1.0, 0.0);
			}
			tint = mix(tint, vec3(1.0), float(shadow));
			shadow = half(1.0);
#endif

			float size_A = sc_use_light_soft_shadows() ? directional_lights.data[i].size : 0.0;

			light_compute(normal, hvec3(directional_lights.data[i].direction), view, saturateHalf(size_A),
					hvec3(directional_lights.data[i].color * directional_lights.data[i].energy * tint * directional_cloud_projector(i, vec3(vertex)) * (directional_volume_shadow(i, vec3(vertex)) * directional_smoke_shadow(i, vec3(vertex)))),
					true, shadow, f0, roughness, metallic, half(directional_lights.data[i].specular), albedo, alpha,
					screen_uv, energy_compensation,
#ifdef LIGHT_BACKLIGHT_USED
					backlight,
#endif
#ifdef LIGHT_TRANSMITTANCE_USED
					transmittance_color,
					transmittance_depth,
					transmittance_boost,
					transmittance_z,
#endif
#ifdef LIGHT_RIM_USED
					rim, rim_tint,
#endif
#ifdef LIGHT_CLEARCOAT_USED
					clearcoat, clearcoat_roughness, geo_normal,
#endif // LIGHT_CLEARCOAT_USED
#ifdef LIGHT_ANISOTROPY_USED
					binormal, tangent, anisotropy,
#endif
					diffuse_light,
					direct_specular_light);
		}
#endif // USE_VERTEX_LIGHTING
	} //directional light

#ifndef USE_VERTEX_LIGHTING
	uint omni_light_count = sc_omni_lights(8);
	uvec2 omni_indices = instances.data[draw_call.instance_index].omni_lights;
	for (uint i = 0; i < omni_light_count; i++) {
		uint light_index = (i > 3) ? ((omni_indices.y >> ((i - 4) * 8)) & 0xFF) : ((omni_indices.x >> (i * 8)) & 0xFF);
		if (i > 0 && light_index == 0xFF) {
			break;
		}

		light_process_omni(light_index, vertex, view, normal, vertex_ddx, vertex_ddy, f0, roughness, metallic, scene_data.taa_frame_count, albedo, alpha, screen_uv, energy_compensation,
#ifdef LIGHT_BACKLIGHT_USED
				backlight,
#endif
#ifdef LIGHT_TRANSMITTANCE_USED
				transmittance_color,
				transmittance_depth,
				transmittance_boost,
#endif
#ifdef LIGHT_RIM_USED
				rim,
				rim_tint,
#endif
#ifdef LIGHT_CLEARCOAT_USED
				clearcoat, clearcoat_roughness, geo_normal,
#endif // LIGHT_CLEARCOAT_USED
#ifdef LIGHT_ANISOTROPY_USED
				binormal, tangent, anisotropy,
#endif
				diffuse_light, direct_specular_light);
	}

	uint spot_light_count = sc_spot_lights(8);
	uvec2 spot_indices = instances.data[draw_call.instance_index].spot_lights;
	for (uint i = 0; i < spot_light_count; i++) {
		uint light_index = (i > 3) ? ((spot_indices.y >> ((i - 4) * 8)) & 0xFF) : ((spot_indices.x >> (i * 8)) & 0xFF);
		if (i > 0 && light_index == 0xFF) {
			break;
		}

		light_process_spot(light_index, vertex, view, normal, vertex_ddx, vertex_ddy, f0, roughness, metallic, scene_data.taa_frame_count, albedo, alpha, screen_uv, energy_compensation,
#ifdef LIGHT_BACKLIGHT_USED
				backlight,
#endif
#ifdef LIGHT_TRANSMITTANCE_USED
				transmittance_color,
				transmittance_depth,
				transmittance_boost,
#endif
#ifdef LIGHT_RIM_USED
				rim,
				rim_tint,
#endif
#ifdef LIGHT_CLEARCOAT_USED
				clearcoat, clearcoat_roughness, geo_normal,
#endif // LIGHT_CLEARCOAT_USED
#ifdef LIGHT_ANISOTROPY_USED
				binormal, tangent, anisotropy,
#endif
				diffuse_light, direct_specular_light);
	}

	uint area_light_count = sc_area_lights(8);
	uvec2 area_indices = instances.data[draw_call.instance_index].area_lights;
	for (uint i = 0; i < area_light_count; i++) {
		uint light_index = (i > 3) ? ((area_indices.y >> ((i - 4) * 8)) & 0xFF) : ((area_indices.x >> (i * 8)) & 0xFF);
		if (i > 0 && light_index == 0xFF) {
			break;
		}

		light_process_area(light_index, vertex, view, normal, vertex_ddx, vertex_ddy, f0, roughness, metallic, scene_data.taa_frame_count, albedo, alpha, screen_uv, energy_compensation,
#ifdef LIGHT_BACKLIGHT_USED
				backlight,
#endif
#ifdef LIGHT_TRANSMITTANCE_USED
				transmittance_color,
				transmittance_depth,
				transmittance_boost,
#endif
#ifdef LIGHT_RIM_USED
				rim,
				rim_tint,
#endif
#ifdef LIGHT_CLEARCOAT_USED
				clearcoat, clearcoat_roughness, geo_normal,
#endif // LIGHT_CLEARCOAT_USED
#ifdef LIGHT_ANISOTROPY_USED
				binormal, tangent, anisotropy,
#endif
				diffuse_light, direct_specular_light);
	}
#endif // !VERTEX_LIGHTING

#endif //!defined(MODE_RENDER_DEPTH) && !defined(MODE_UNSHADED)

#ifdef USE_SHADOW_TO_OPACITY
#ifndef MODE_RENDER_DEPTH
	alpha = min(alpha, clamp(length(ambient_light), half(0.0), half(1.0)));

#if defined(ALPHA_SCISSOR_USED)
#ifdef MODE_RENDER_MATERIAL
	if (alpha < alpha_scissor_threshold) {
		alpha = half(0.0);
	} else {
		alpha = half(1.0);
	}
#else
	if (alpha < alpha_scissor_threshold) {
		discard;
	}
#endif // MODE_RENDER_MATERIAL
#endif // !ALPHA_SCISSOR_USED

#endif // !MODE_RENDER_DEPTH
#endif // USE_SHADOW_TO_OPACITY

#ifdef MODE_RENDER_SDF

	{
		// Ported from Forward+ (scene_forward_clustered.glsl).
		vec3 sdf_albedo = vec3(albedo);
		vec3 sdf_emission = vec3(emission);
		vec3 local_pos = (sdf_region.sdf_to_bounds * vec4(vertex, 1.0)).xyz;
		ivec3 grid_pos = sdf_region.sdf_offset + ivec3(local_pos * vec3(sdf_region.sdf_size));

		uint albedo16 = 0x1; //solid flag
		albedo16 |= clamp(uint(sdf_albedo.r * 31.0), 0, 31) << 11;
		albedo16 |= clamp(uint(sdf_albedo.g * 31.0), 0, 31) << 6;
		albedo16 |= clamp(uint(sdf_albedo.b * 31.0), 0, 31) << 1;

		imageStore(albedo_volume_grid, grid_pos, uvec4(albedo16));

		uint facing_bits = 0;
		const vec3 aniso_dir[6] = vec3[](
				vec3(1, 0, 0),
				vec3(0, 1, 0),
				vec3(0, 0, 1),
				vec3(-1, 0, 0),
				vec3(0, -1, 0),
				vec3(0, 0, -1));

		vec3 cam_normal = mat3(inv_view_matrix) * normalize(vec3(normal_interp));

		float closest_dist = -1e20;

		for (uint i = 0; i < 6; i++) {
			float d = dot(cam_normal, aniso_dir[i]);
			if (d > closest_dist) {
				closest_dist = d;
				facing_bits = (1 << i);
			}
		}

#ifdef NO_IMAGE_ATOMICS
		imageStore(geom_facing_grid, grid_pos, uvec4(imageLoad(geom_facing_grid, grid_pos).r | facing_bits)); //store facing bits
#else
		imageAtomicOr(geom_facing_grid, grid_pos, facing_bits); //store facing bits
#endif

		sdf_emission *= emission_indirect;
		if (length(sdf_emission) > 0.001) {
			float lumas[6];
			vec3 light_total = vec3(0);

			for (int i = 0; i < 6; i++) {
				float strength = max(0.0, dot(cam_normal, aniso_dir[i]));
				vec3 light = sdf_emission * strength;
				light_total += light;
				lumas[i] = max(light.r, max(light.g, light.b));
			}

			float luma_total = max(light_total.r, max(light_total.g, light_total.b));

			uint light_aniso = 0;

			for (int i = 0; i < 6; i++) {
				light_aniso |= min(31, uint((lumas[i] / luma_total) * 31.0)) << (i * 5);
			}

			//compress to RGBE9995 to save space

			const float pow2to9 = 512.0f;
			const float B = 15.0f;
			const float N = 9.0f;
			const float LN2 = 0.6931471805599453094172321215;

			float cRed = clamp(light_total.r, 0.0, 65408.0);
			float cGreen = clamp(light_total.g, 0.0, 65408.0);
			float cBlue = clamp(light_total.b, 0.0, 65408.0);

			float cMax = max(cRed, max(cGreen, cBlue));

			float expp = max(-B - 1.0f, floor(log(cMax) / LN2)) + 1.0f + B;

			float sMax = floor((cMax / pow(2.0f, expp - B - N)) + 0.5f);

			float exps = expp + 1.0f;

			if (0.0 <= sMax && sMax < pow2to9) {
				exps = expp;
			}

			float sRed = floor((cRed / pow(2.0f, exps - B - N)) + 0.5f);
			float sGreen = floor((cGreen / pow(2.0f, exps - B - N)) + 0.5f);
			float sBlue = floor((cBlue / pow(2.0f, exps - B - N)) + 0.5f);
			//store as 8985 to have 2 extra neighbor bits
			uint light_rgbe = ((uint(sRed) & 0x1FFu) >> 1) | ((uint(sGreen) & 0x1FFu) << 8) | (((uint(sBlue) & 0x1FFu) >> 1) << 17) | ((uint(exps) & 0x1Fu) << 25);

			imageStore(emission_grid, grid_pos, uvec4(light_rgbe));
			imageStore(emission_aniso_grid, grid_pos, uvec4(light_aniso));
		}
	}

#endif

#ifdef MODE_RENDER_DEPTH

#ifdef MODE_RENDER_MATERIAL

#ifndef DEPTH_USED
	gl_FragDepth = sc_bake_pass() ? bake_margin_depth(gl_FragCoord.z, projection_matrix) : gl_FragCoord.z;
#endif
	if (sc_bake_pass()) {
		albedo_output_buffer = bake_output0;
		normal_output_buffer = bake_output1;
		orm_output_buffer = bake_output2;
		emission_output_buffer = bake_output3;
		depth_output_buffer.r = -vertex.z;
		return;
	}

	albedo_output_buffer.rgb = albedo;
	albedo_output_buffer.a = alpha;

	normal_output_buffer.rgb = normal * 0.5 + 0.5;
	normal_output_buffer.a = 0.0;
	depth_output_buffer.r = -vertex.z;

	orm_output_buffer.r = ao;
	orm_output_buffer.g = roughness;
	orm_output_buffer.b = metallic;
	orm_output_buffer.a = sss_strength;

	emission_output_buffer.rgb = emission;
	emission_output_buffer.a = 0.0;
#endif // MODE_RENDER_MATERIAL

#else // MODE_RENDER_DEPTH

	// multiply by albedo
	diffuse_light *= albedo; // ambient must be multiplied by albedo at the end

	// apply direct light AO
	diffuse_light *= ao;
	direct_specular_light *= ao;

	// apply metallic
	diffuse_light *= half(1.0) - metallic;
	ambient_light *= half(1.0) - metallic;

#ifdef MODE_UNSHADED
	hvec4 out_color = hvec4(albedo, alpha);
#else // MODE_UNSHADED
	hvec4 out_color = hvec4(emission + ambient_light + diffuse_light + direct_specular_light + indirect_specular_light, alpha);
#endif // MODE_UNSHADED

#ifndef FOG_DISABLED
	// Draw "fixed" fog before volumetric fog to ensure volumetric fog can appear in front of the sky.
	out_color.rgb = mix(out_color.rgb, fog.rgb, fog.a);
#endif // !FOG_DISABLED

#if defined(ENABLE_SSS) && !defined(MODE_UNSHADED)
	// Split lighting, for the blur of the light under the surface (Forward+'s separate specular target): the two draws
	// add up to the color above. The fog goes with the light, as on Forward+.
	if (sc_sss_specular_only()) {
		out_color.rgb = direct_specular_light + indirect_specular_light;
#ifndef FOG_DISABLED
		out_color.rgb *= half(1.0) - half(fog.a);
#endif
	} else if (sc_sss_diffuse_only()) {
		out_color = hvec4(emission + ambient_light + diffuse_light, half(sss_strength));
#ifdef SSS_MODE_SKIN
		out_color.a = -out_color.a;
#endif
#ifndef FOG_DISABLED
		out_color.rgb = mix(out_color.rgb, fog.rgb, fog.a);
#endif
	}
#endif

	// A UNORM buffer with 10bpp (transparent viewports, phones without a good float format) has a range from 0.0 - 1.0 resulting in HDR breaking
	// We divide by sc_luminance_multiplier to support a range from 0.0 - 2.0 both increasing precision on bright and darker images
	out_color.rgb = out_color.rgb / sc_luminance_multiplier();
#ifdef PREMUL_ALPHA_USED
	out_color.rgb *= premul_alpha;
#endif

	frag_color = out_color;

	if (sc_float_color_dither()) {
		frag_color.rgb = float_color_dither(vec3(frag_color.rgb), float_color_dither_noise(gl_FragCoord.xy));
	} else if (sc_use_material_debanding()) {
		// From https://alex.vlachos.com/graphics/Alex_Vlachos_Advanced_VR_Rendering_GDC2015.pdf
		// and https://www.shadertoy.com/view/MslGR8 (5th one starting from the bottom)
		// NOTE: `gl_FragCoord` is in pixels (i.e. not normalized UV).
		// This dithering must be applied after encoding changes (linear/nonlinear) have been applied
		// as the final step before quantization from floating point to integer values.

		// Iestyn's RGB dither (7 asm instructions) from Portal 2 X360, slightly modified for VR.
		// Removed the time component to avoid passing time into this shader.
		// This dither offset was chosen because it meshes nicely with the no-offset dither that
		// is used for Viewport debanding.
		const vec2 dither_offset = vec2(0.535, 8.715);
		vec3 dither = vec3(dot(vec2(171.0, 231.0), gl_FragCoord.xy + dither_offset));
		dither.rgb = fract(dither.rgb / vec3(103.0, 71.0, 97.0));

		// Subtract 0.5 to avoid slightly brightening the whole viewport.
		// Use a dither strength of 100% rather than the 37.5% suggested by the original source.
		// Assume that this shader always writes to a 10-bit buffer, so divide by 1023 to align
		// to 10-bit quantization.
		frag_color.rgb += (dither.rgb - 0.5) / 1023.0;
	}

#endif //MODE_RENDER_DEPTH

#if defined(MODE_RENDER_MOTION_VECTORS) && defined(MODE_RENDER_DEPTH)
	// For the temporal upscalers: where the surface was minus where it is, in UV of the view and without jitter, as in
	// Forward+.
	motion_vector = vec2(0.0);
	if (prev_screen_position.w > 0.0) { // Not behind the last frame's camera.
		motion_vector = ((prev_screen_position.xy / prev_screen_position.w - scene_data_block.prev_data.taa_jitter) - (screen_position.xy / screen_position.w - scene_data_block.data.taa_jitter)) * 0.5;
	}
#elif defined(MODE_RENDER_MOTION_VECTORS)
	// These motion vectors are in NDC space (as opposed to screen space) to fit the OpenXR XR_FB_space_warp specification.
	// https://registry.khronos.org/OpenXR/specs/1.0/html/xrspec.html#XR_FB_space_warp

	vec3 ndc = screen_position.xyz / screen_position.w;
	ndc.y = -ndc.y;
	vec3 prev_ndc = prev_screen_position.xyz / prev_screen_position.w;
	prev_ndc.y = -prev_ndc.y;
	frag_color = vec4(ndc - prev_ndc, 0.0);
#endif
}
