#[vertex]

#version 450

#VERSION_DEFINES

/* Include half precision types. */
#include "../billboard_inc.glsl"
#include "../half_inc.glsl"
#include "scene_forward_clustered_inc.glsl"

// The vertex stage body is in scene_forward_clustered_vertex_inc.glsl, written against these names.
#define VS_IN(m_location, m_type, m_name) layout(location = m_location) in m_type m_name;
#define VS_OUT(m_location, m_type, m_name) layout(location = m_location) out m_type m_name;
#define VS_OUT_FLAT(m_location, m_type, m_name) layout(location = m_location) out flat m_type m_name;
#ifdef MESH_SHADING_MESH
// The mesh stage writes gl_MeshVerticesEXT[v].gl_Position from a global (ShaderRD::_mesh_stage_from_vertex()).
#define VS_INVARIANT_POSITION
#else
// precise (SPIR-V NoContraction) as well as invariant: invariance holds only between shaders of one stage, and the
// mesh stage draws the same positions (mesh_gl_position is precise too), so neither may fuse the transform into FMAs
// its own way. Without it the 4090 drew 76 shadow pixels apart (MESH_SHADOW_TEST, A13); lavapipe never fuses.
#define VS_INVARIANT_POSITION invariant gl_Position; precise gl_Position;
#endif
#define VS_POSITION gl_Position
#define VS_VERTEX_INDEX gl_VertexIndex
#define VS_INSTANCE_INDEX gl_InstanceIndex
#define VS_POINT_SIZE gl_PointSize
#define VS_CLIP_DISTANCE gl_ClipDistance
#define VS_BASE_INSTANCE gl_BaseInstance
#define VS_DRAW_ID gl_DrawID
#define VS_BASE_VERTEX gl_BaseVertex

#ifdef MODE_VISIBILITY_RESOLVE
// The visibility resolve (docs/ideas/visibility-buffer.md, phase 2) draws each material over the screen tiles that hold
// it (visibility_resolve_tiles.glsl), a square point per tile, so no quad is shaded twice along a tile's diagonal. Its
// fragment stage runs this vertex stage's body per triangle corner (scene_forward_clustered_vertex_inc.glsl).
layout(set = 1, binding = 57, std430) restrict readonly buffer VisibilityResolveTiles {
	uint data[]; // Per material, its tiles: column, row in the high half.
}
visibility_resolve_tiles;

void main() {
	const float TILE = 8.0;
	uint tile = visibility_resolve_tiles.data[gl_VertexIndex];
	vec2 size = vec2(float(draw_call.uv_offset & 0xFFFFu), float(draw_call.uv_offset >> 16u)); // The viewport's.
	// A point whose centre is outside the view is clipped whole: the last row and column's tiles move inwards.
	vec2 corner = max(min(vec2(float(tile & 0xFFFFu), float(tile >> 16u)) * TILE, size - TILE), vec2(0.0));
	gl_Position = vec4((corner + 0.5 * TILE) / size * 2.0 - 1.0, 0.0, 1.0);
	gl_PointSize = TILE;
}
#else

#ifdef USE_MESH_SHADING
// Mesh shading variant: the task stage (culls meshlets, launches the mesh stage) and the mesh stage's declarations.
// ShaderRD turns the VS_IN/VS_OUT declarations into globals the mesh stage fills and per-vertex outputs.
#include "scene_forward_clustered_mesh_inc.glsl"
#endif

#ifndef MESH_SHADING_TASK
#include "scene_forward_clustered_vertex_decls_inc.glsl"
#ifdef MESH_SHADING_MESH
#include "scene_forward_clustered_mesh_fetch_inc.glsl"
#endif
#include "scene_forward_clustered_vertex_inc.glsl"

#ifdef MESH_SHADING_MESH
// The mesh stage draws only draws without a cull list, so vertex_stage_main() takes the record from the task
// stage's instance offset (VS_INSTANCE_INDEX).
void vertex_main() {
	vertex_stage_main();
}
#else
void main() {
	vertex_stage_main();
}
#endif
#endif // !MESH_SHADING_TASK

#endif

#[fragment]

#version 450

#VERSION_DEFINES

#define SHADER_IS_SRGB false
#define SHADER_SPACE_FAR 0.0
#ifdef MODE_RT_CAPTURE
#define SHADER_IN_PATH_TRACER true
#else
#define SHADER_IN_PATH_TRACER false
#endif
#define SHADER_IN_RT_REST false
#define SHADER_IN_RT_CAGE false
// IN_BAKE_PASS: render_material()'s bake pass (scenario_bake_material), where BAKE_OUTPUT0..4 go to the attachments.
#ifdef MODE_RENDER_MATERIAL
#define SHADER_IN_BAKE_PASS sc_bake_pass()
#else
#define SHADER_IN_BAKE_PASS false
#endif
// IN_DEPTH_ONLY_PASS: a pass that keeps only depth (shadow maps, the plain depth pre-pass), so a material can skip
// its colour work there.
#if defined(MODE_RENDER_DEPTH) && !defined(MODE_RENDER_NORMAL_ROUGHNESS) && !defined(MODE_RENDER_MATERIAL) && !defined(MODE_RENDER_SDF) && !defined(MODE_RENDER_VOXEL_GI) && !defined(MODE_RT_CAPTURE)
#define SHADER_IN_DEPTH_ONLY_PASS true
#if !defined(ALPHA_SCISSOR_USED) && !defined(ALPHA_HASH_USED) && !defined(ALPHA_ANTIALIASING_EDGE_USED) && !defined(USE_OPAQUE_PREPASS) && !defined(ENABLE_CLIP_ALPHA) && !defined(MOTION_VECTORS)
// Nothing reads what the material's fragment() leaves behind, so the shader compiler ends it after the last statement that
// may discard or write DEPTH (shader_compiler.cpp).
#define MATERIAL_ONLY_CUTS
#endif
#else
#define SHADER_IN_DEPTH_ONLY_PASS false
#endif

#ifdef USE_MULTIVIEW
#define OUTPUT_IS_MULTIVIEW true
#else
#define OUTPUT_IS_MULTIVIEW false
#endif

/* Include half precision types. */
#include "../half_inc.glsl"

#define REGION_GATES // Not in the vertex stage: it must place vertices as every other pass does, whatever the gates.
#include "scene_forward_clustered_inc.glsl"
#include "../six_way_inc.glsl"

#ifdef MODE_VISIBILITY_RESOLVE
// The visibility resolve (docs/ideas/visibility-buffer.md, phase 2): the vertex stage's declarations, its outputs as
// plain globals the resolve interpolates per pixel; its code follows the material's globals (visibility_resolve_inc.glsl).
#define VS_IN_FRAGMENT
#define VS_IN(m_location, m_type, m_name) m_type m_name;
#define VS_OUT(m_location, m_type, m_name) m_type m_name;
#define VS_OUT_FLAT(m_location, m_type, m_name) m_type m_name;
#define VS_INVARIANT_POSITION
precise vec4 vs_position; // As the prepass drew it: a small triangle's barycentrics magnify the last bits.
int vs_vertex_index;
int vs_instance_index = 0;
float vs_point_size;
float vs_clip_distance[8];
#define VS_POSITION vs_position
#define VS_VERTEX_INDEX vs_vertex_index
#define VS_INSTANCE_INDEX vs_instance_index
#define VS_POINT_SIZE vs_point_size
#define VS_CLIP_DISTANCE vs_clip_distance
#define VS_BASE_INSTANCE 0
#define VS_DRAW_ID 0
#define VS_BASE_VERTEX 0
#define FS_IN(m_location, m_type, m_name)
#define FS_IN_FLAT(m_location, m_type, m_name)
vec4 vs_frag_coord;
bool vs_front_facing;
// The prepass cut the pixels already. A lane that shades its neighbour's triangle past that triangle's edge must stay
// for its own.
bool visibility_resolve_cut;
#define discard visibility_resolve_cut = true
#define FS_FRAG_COORD vs_frag_coord
#define FS_FRAGMENT_SIZE uvec2(1u) // always full rate
#define FS_FRONT_FACING vs_front_facing
// The forward draw's push constants, per element here (draw_call.instance_index is the resolve's material key).
struct VisibilityResolveDrawCall {
	uint instance_index;
	uint uv_offset;
	uint multimesh_motion_vectors_current_offset;
	uint multimesh_motion_vectors_previous_offset;
	uint assembly;
	uint assembly_band_base;
	uint assembly_band_parts;
};
VisibilityResolveDrawCall visibility_resolve_draw_call;
// The declarations' functions read it too (assembly_part_rows()).
#define draw_call visibility_resolve_draw_call
#include "scene_forward_clustered_vertex_decls_inc.glsl"
#undef draw_call
#else
#define FS_IN(m_location, m_type, m_name) layout(location = m_location) in m_type m_name;
#define FS_IN_FLAT(m_location, m_type, m_name) layout(location = m_location) in flat m_type m_name;
#ifdef SHADOW_VIEWS_USED
// Where the fragment is in its own view's target: a face drawn beside others counts from its own corner (main()).
vec4 fs_frag_coord;
#define FS_FRAG_COORD fs_frag_coord
#else
#define FS_FRAG_COORD gl_FragCoord
#endif
#define FS_FRAGMENT_SIZE uvec2(max(round(abs(vec2(dFdx(gl_FragCoord.x), dFdy(gl_FragCoord.y)))), vec2(1.0))) // in pixels
#define FS_FRONT_FACING gl_FrontFacing
#endif

#if defined(MODE_RENDER_MATERIAL) && !defined(DEPTH_USED)
// The bake pass's margins (bake_margin_depth()). Never nearer than the surface, so hidden fragments still fail early.
layout(depth_less) out float gl_FragDepth;
#endif

/* Varyings */

#if !defined(MODE_RENDER_DEPTH) && (defined(PAGE_FEEDBACK_USED) || (defined(TEXTURE_STREAMING) && (defined(UV_USED) || defined(STREAMING_UV_USED))))
// Since material and page feedback write to a ssbo buffer, early fragment tests get disabled by the
// driver, and every hidden layer of the surface is shaded in full, so we need to force enable it again.
//
// To Early-Z, or Not To Early-Z
//  - https://therealmjp.github.io/posts/to-earlyz-or-not-to-earlyz/#uavsstorage-texturesstorage-buffers
// SCREEN_TEXTURE_USED: the two-layer refraction passes discard by layer (SCENE_DATA_FLAGS_PEEL_*).
#if defined(ALPHA_SCISSOR_USED) || defined(ALPHA_HASH_USED) || defined(ENABLE_CLIP_ALPHA) || defined(UBERSHADER) || defined(DISCARD_USED) || defined(SCREEN_TEXTURE_USED)
#define FEEDBACK_MAY_DISCARD
#endif

#if defined(DEPTH_TEST_DISABLED_USED) || defined(DEPTH_DRAW_NEVER_USED) || (defined(OPAQUE_DEPTH_PREPASS) && !defined(DEPTH_DRAW_ALWAYS_USED))
#define FEEDBACK_NO_DEPTH_WRITE
#endif

#if !defined(FEEDBACK_LATE_DEPTH_TESTS) && !defined(DEPTH_USED) && (!defined(FEEDBACK_MAY_DISCARD) || (defined(FEEDBACK_NO_DEPTH_WRITE) && !defined(STENCIL_WRITE_USED)))
layout(early_fragment_tests) in;
#endif
#endif // PAGE_FEEDBACK_USED || TEXTURE_STREAMING

FS_IN(0, vec3, vertex_interp)

#ifdef NORMAL_USED
FS_IN(1, vec3, normal_interp)
#endif

#if defined(COLOR_USED)
FS_IN(2, vec4, color_interp)
#endif

#ifdef UV_USED
FS_IN(3, vec2, uv_interp)
#endif

#if defined(TEXTURE_STREAMING) || defined(STREAMING_UV_USED)
vec2 streaming_uv; // STREAMING_UV: written by the shader even with streaming off, read only with it on
#endif

#if defined(UV2_USED) || defined(USE_LIGHTMAP)
FS_IN(4, vec2, uv2_interp)
#endif

#ifdef TANGENT_USED
FS_IN(5, vec3, tangent_interp)
FS_IN(6, vec3, binormal_interp)
#endif

#ifdef MOTION_VECTORS
FS_IN(7, vec4, screen_position)
FS_IN(8, vec4, prev_screen_position)
#endif

#ifdef MODE_DUAL_PARABOLOID

FS_IN(9, float, dp_clip)

#endif

FS_IN_FLAT(10, uint, instance_index_interp)
#ifdef SHADOW_VIEWS_USED
FS_IN_FLAT(13, uint, shadow_view_interp)
#endif

#ifdef MODE_VISIBILITY_IDS
FS_IN_FLAT(12, uint, visibility_record_interp)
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
#define ViewIndex gl_ViewIndex
vec3 multiview_uv(vec2 uv) {
	return vec3(uv, ViewIndex);
}
ivec3 multiview_uv(ivec2 uv) {
	return ivec3(uv, int(ViewIndex));
}
FS_IN(11, vec4, combined_projected)
#else // USE_MULTIVIEW
#define ViewIndex 0
// A screen, depth or normal-roughness texture lookup's UV: the view's UV, scaled with dynamic resolution to the
// rendered part's share of the buffers and kept half a texel inside it (dynamic-resolution.md, phase 2).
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
#endif // !USE_MULTIVIEW
#if !defined(MODE_RENDER_DEPTH) && !defined(MODE_UNSHADED) && defined(USE_VERTEX_LIGHTING)
FS_IN(12, vec4, diffuse_light_interp)
FS_IN(13, vec4, specular_light_interp)
#endif

#if defined(POINT_SIZE_USED) && defined(POINT_COORD_USED)
FS_IN(14, vec2, point_coord_interp)
#endif

//defines to keep compatibility with vertex

#ifdef MOTION_VECTORS
// The motion vector of a point that stands still in the world, from its view UV and device depth. Written out rather than
// left at the clear's (-1, -1): only the upscalers read the camera's motion into that, TAA and MetalFX don't.
vec2 camera_motion(in SceneData p_scene_data, vec2 p_view_uv, float p_depth) {
#ifdef USE_MULTIVIEW
	mat4 inv_projection = p_scene_data.inv_projection_matrix_view[ViewIndex];
	mat4 prev_projection = scene_data_block.prev_data.projection_matrix_view[ViewIndex];
#else
	mat4 inv_projection = p_scene_data.inv_projection_matrix;
	mat4 prev_projection = scene_data_block.prev_data.projection_matrix;
#endif
	vec2 position_clip = p_view_uv * 2.0 - 1.0;
	vec4 view = inv_projection * vec4(position_clip, p_depth, 1.0);
	mat3x4 xform = p_scene_data.inv_view_matrix;
	mat3x4 prev_xform = scene_data_block.prev_data.inv_view_matrix;
	// The cameras' distance first: far from the origin the world position itself has too few digits.
	vec3 travel = vec3(xform[0].w - prev_xform[0].w, xform[1].w - prev_xform[1].w, xform[2].w - prev_xform[2].w);
#ifdef USE_DOUBLE_PRECISION
	// The origins are stored negated, in two parts.
	travel = -travel - (p_scene_data.inv_view_precision.xyz - scene_data_block.prev_data.inv_view_precision.xyz);
#endif
	vec3 from_prev = vec4(view.xyz / view.w, 0.0) * xform + travel;
	vec3 prev_view = mat3(prev_xform[0].xyz, prev_xform[1].xyz, prev_xform[2].xyz) * from_prev;
	vec4 prev_position = prev_projection * vec4(prev_view, 1.0);
	if (prev_position.w <= 0.0) {
		return vec2(0.0); // Behind the last frame's camera.
	}
	return ((prev_position.xy / prev_position.w - scene_data_block.prev_data.taa_jitter) - (position_clip - p_scene_data.taa_jitter)) * 0.5;
}
#endif // MOTION_VECTORS

#ifdef USE_MULTIVIEW
#define projection_matrix scene_data.projection_matrix_view[ViewIndex]
#define inv_projection_matrix scene_data.inv_projection_matrix_view[ViewIndex]
#else
#define projection_matrix scene_data.projection_matrix
#define inv_projection_matrix scene_data.inv_projection_matrix
#endif

#define global_time scene_data_block.data.time
#define global_prev_time scene_data_block.prev_data.time
#define global_previous_frame false
float global_shadow_texel = 0.0; // SHADOW_TEXEL: the drawn view's (fragment_shader() sets it from its scene data)

// SCENE_DEPTH: opaque scene depth at this fragment (pre-transparent depth copy).
float scene_depth_fetch() {
#if defined(USE_MULTIVIEW) && !defined(MODE_RENDER_SDF)
	return texelFetch(multiviewSampler(depth_buffer, SAMPLER_NEAREST_CLAMP), ivec3(ivec2(FS_FRAG_COORD.xy), ViewIndex), 0).r;
#else
	return texelFetch(sampler2D(depth_buffer, SAMPLER_NEAREST_CLAMP), ivec2(FS_FRAG_COORD.xy), 0).r;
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

// sun_visibility_off_screen(world_position): sun_visibility() for points that may lie beside or behind the camera, as
// the water that lights a wall from there. A cascade picked by depth alone does not reach those; this takes the first
// that covers the point, and a point none covers counts as lit.
bool sun_cascade_covers(mat4 p_matrix, vec3 p_vertex, uint p_cascade, out vec3 r_coord) {
	uint cells = directional_lights.data[0].blend_splits; // light_data_inc.glsl
	vec4 coord = p_matrix * vec4(p_vertex, 1.0);
	r_coord = coord.xyz / coord.w;
	r_coord.z = max(r_coord.z, 0.0); // Past the map's far end, all it holds lies toward the sun.
	uint cell = cells >> (5u + 6u * p_cascade);
	vec2 inside = r_coord.xy * vec2(float(1u << ((cells >> 1u) & 3u)), float(1u << ((cells >> 3u) & 3u))) - vec2(float(cell & 7u), float((cell >> 3u) & 7u));
	return all(greaterThan(inside, vec2(0.002))) && all(lessThan(inside, vec2(0.998))) && r_coord.z < 1.0;
}
vec3 sun_visibility_off_screen(vec3 p_world) {
	if (scene_data_block.data.directional_light_count == 0u) {
		return vec3(1.0);
	}
	mat4 view = transpose(mat4(scene_data_block.data.view_matrix[0], scene_data_block.data.view_matrix[1], scene_data_block.data.view_matrix[2], vec4(0.0, 0.0, 0.0, 1.0)));
	vec3 vertex = (view * vec4(p_world, 1.0)).xyz;
	float shadow = 1.0;
	if (directional_lights.data[0].shadow_opacity > 0.001) {
		float depth_z = -vertex.z;
		vec4 splits = directional_lights.data[0].shadow_split_offsets; // The last one repeats where there are fewer.
		vec3 dir = directional_lights.data[0].direction;
		vec4 bias = directional_lights.data[0].shadow_bias;
		vec3 coord;
		bool covered = depth_z < splits.x && sun_cascade_covers(directional_lights.data[0].shadow_matrix1, vertex + dir * bias.x, 0u, coord);
		covered = covered || (depth_z < splits.y && splits.y > splits.x && sun_cascade_covers(directional_lights.data[0].shadow_matrix2, vertex + dir * bias.y, 1u, coord));
		covered = covered || (depth_z < splits.z && splits.z > splits.y && sun_cascade_covers(directional_lights.data[0].shadow_matrix3, vertex + dir * bias.z, 2u, coord));
		covered = covered || (depth_z < splits.w && splits.w > splits.z && sun_cascade_covers(directional_lights.data[0].shadow_matrix4, vertex + dir * bias.w, 3u, coord));
		if (covered) {
			shadow = textureProj(sampler2DShadow(directional_shadow_atlas, shadow_sampler), vec4(coord, 1.0));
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

// Two-layer refraction (depth peeling). color_buffer_peel holds, per pixel, the second screen-reading layer where
// there is one, else the front one, else the opaque scene; peel_depth and peel_depth_second hold the front and second
// layers' depths (reverse Z) where they are nearer than the opaque scene, and its depth elsewhere. A screen texture
// lookup reads it only where the layer it shows there is another sheet clearly behind this surface: the pool under or
// beside the falling stream, a second pane of glass. Elsewhere it reads the opaque copy, as without peeling, so a
// surface never refracts its own image. The shader compiler wraps screen texture lookups with this.
#if defined(MODE_RENDER_SDF) || defined(USE_MULTIVIEW)
#define color_buffer_peel color_buffer
#endif
float peel_linear_depth(float z) {
	// inv_projection_matrix is a macro needing a local scene_data here; view 0 is the same matrix.
	vec4 v = scene_data_block.data.inv_projection_matrix_view[0] * vec4(0.0, 0.0, z, 1.0);
	return -v.z / v.w;
}
// The depths of the texels that show a peeled surface, 0 where the opaque scene shows.
vec4 peel_visible(vec4 peel, vec4 opaque) {
	return mix(vec4(0.0), peel, greaterThan(peel, opaque));
}
// Whether the layer (nearest depth: nearest) ends among the texels: one shows the scene behind it. Where a nearer opaque
// surface covers the layer, it may go on behind.
bool peel_gap(vec4 layer, vec4 opaque, float nearest) {
	return any(lessThan(mix(opaque, vec4(nearest), greaterThan(layer, vec4(0.0))), vec4(nearest)));
}
// The depth (reverse Z) of the layer color_buffer_peel shows at uv when this surface may refract it, else 0.
float peel_find_layer_depth(vec2 uv) {
#if defined(MODE_RENDER_SDF) || defined(USE_MULTIVIEW)
	return 0.0;
#else
	// The 2x2 texels a filtered colour lookup at uv blends: all must agree, judged by the nearest of them, so the
	// edge of a layer never lets in a pixel of this surface's own image.
	// uv is the view's; the peel depths are read in the buffers' UVs (dynamic resolution, multiview_uv()).
	vec4 opaque4 = textureGather(sampler2D(depth_buffer, SAMPLER_NEAREST_CLAMP), multiview_uv(uv), 0);
	vec4 second4 = peel_visible(textureGather(sampler2D(peel_depth_second, SAMPLER_NEAREST_CLAMP), multiview_uv(uv), 0), opaque4);
	vec4 front4 = peel_visible(textureGather(sampler2D(peel_depth, SAMPLER_NEAREST_CLAMP), multiview_uv(uv), 0), opaque4);
	float second = max(max(second4.x, second4.y), max(second4.z, second4.w));
	float front = max(max(front4.x, front4.y), max(front4.z, front4.w));
	if (second > 0.0 && peel_gap(second4, opaque4, second)) {
		return 0.0; // the edge of the second layer
	}
	float own_lin = peel_linear_depth(FS_FRAG_COORD.z);
	if (second > 0.0) {
		// The second layer: it must lie clearly behind this surface, and no other screen-reading surface clearly in
		// front of this one there (else that second layer may be this very surface).
		bool ok = peel_linear_depth(second) - own_lin > 0.01 + 0.01 * own_lin && own_lin - peel_linear_depth(front) < 0.1 + 0.1 * own_lin;
		return ok ? second : 0.0;
	}
	if (front <= 0.0) {
		return 0.0; // nothing screen-reading there: both copies match
	}
	if (peel_gap(front4, opaque4, front)) {
		return 0.0; // the edge of the front layer
	}
	// The front layer: it must lie clearly behind this surface and be another sheet, not this one curving away. Walk
	// the front depth from here to there: this surface continues smoothly, another sheet starts at a jump or a gap.
	if (peel_linear_depth(front) - own_lin <= 0.01 + 0.01 * own_lin) {
		return 0.0;
	}
	vec2 start = FS_FRAG_COORD.xy * implementation_data.frag_coord_scale * scene_data_block.data.screen_pixel_size; // the view's UV
	// A jump: a step well beyond the last one (a curved surface's slope grows smoothly, even toward its rim).
	float prev = own_lin;
	float prev_step = 0.01 + 0.01 * own_lin;
	float steps = 1.0; // since the last sample that showed a screen-reading surface
	for (int i = 1; i <= 8; i++) {
		vec2 at = multiview_uv(mix(start, uv, float(i) * 0.125));
		float d = textureLod(sampler2D(peel_depth, SAMPLER_NEAREST_CLAMP), at, 0.0).r;
		float opaque = textureLod(sampler2D(depth_buffer, SAMPLER_NEAREST_CLAMP), at, 0.0).r;
		if (d <= opaque) {
			// The opaque scene: a gap, unless it is nearer than a jump of this surface (below) and may only cover it.
			if (opaque > 0.0 && peel_linear_depth(opaque) < prev + 3.0 * steps * max(prev_step, 0.0) + 0.005 + 0.005 * prev) {
				steps += 1.0;
				continue;
			}
			return front;
		}
		float l = peel_linear_depth(d);
		float step = (l - prev) / steps;
		float margin = (0.005 + 0.005 * l) / steps;
		steps = 1.0;
		float jump = 3.0 * abs(prev_step) + margin;
		if (step < -jump) {
			return 0.0; // another surface in front on the way: can't tell, keep the opaque copy
		}
		if (step > 3.0 * max(prev_step, 0.0) + margin) {
			return front;
		}
		prev = l;
		prev_step = step;
	}
	return 0.0;
#endif
}
// The front layer's own draw (PEEL_FRONT_COLOR with PEEL_ACTIVE) reads the opaque copy only, and notes here whether any of
// its lookups would have seen the peeled one: where none does, the transparent pass reuses what it shaded.
bool peel_layer_seen = false;
float peel_layer_depth(vec2 uv) {
	if (peel_layer_seen || !bool(scene_data_block.data.flags & SCENE_DATA_FLAGS_PEEL_ACTIVE)) {
		return 0.0;
	}
	float depth = peel_find_layer_depth(uv);
	if (bool(scene_data_block.data.flags & SCENE_DATA_FLAGS_PEEL_FRONT_COLOR)) {
		peel_layer_seen = depth > 0.0;
		return 0.0;
	}
	return depth;
}
bool peel_screen_ok(vec2 uv) {
	return peel_layer_depth(uv) > 0.0;
}
// A screen-reading surface's depth texture lookups also see that layer (nearer in reverse Z), so a refracted ray
// stops at the pool's surface rather than the bucket floor under it.
vec4 peel_depth_merge(vec2 uv, vec4 depth) {
#ifdef SCREEN_TEXTURE_USED
	depth.r = max(depth.r, peel_layer_depth(uv));
#endif
	return depth;
}

// STOCHASTIC_RANDOM: interleaved gradient noise (Jimenez, "Next Generation Post Processing in Call of Duty: Advanced
// Warfare", SIGGRAPH 2014), shifted each frame by 5.588238 pixels along the diagonal over a 64-frame cycle as Unreal's
// temporal AA does, so neighbouring pixels and consecutive frames take well spread values for TAA or DLSS to average.
float stochastic_random() {
	vec2 p = gl_FragCoord.xy + 5.588238 * float(scene_data_block.data.frame_number % 64u);
	return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715))));
}

#GLOBALS

// POSITIONAL_SHADOW_OFFSET (spatial fragment output): moves this fragment's omni and spot shadow
// lookups toward each light by that many metres (as DIRECTIONAL_SHADOW_OFFSET for directional
// lights), so a surface that shadows itself another way (strand hair's deep opacity maps) can skip
// its own layers in the shadow map and keep what lies beyond them. Global: the light functions
// read it. Declared in every pass, as the material's code writes it in every pass.
float positional_shadow_offset = 0.0;

#ifdef MODE_RENDER_DEPTH

#ifdef MODE_RENDER_MATERIAL

layout(location = 0) out vec4 albedo_output_buffer;
layout(location = 1) out vec4 normal_output_buffer;
layout(location = 2) out vec4 orm_output_buffer;
layout(location = 3) out vec4 emission_output_buffer;
layout(location = 4) out float depth_output_buffer;

#endif // MODE_RENDER_MATERIAL

#ifdef MODE_RENDER_NORMAL_ROUGHNESS
layout(location = 0) out vec4 normal_roughness_output_buffer;

#ifdef MODE_RENDER_VOXEL_GI
layout(location = 1) out uvec2 voxel_gi_buffer;
#elif defined(MODE_VISIBILITY_IDS)
// Triangle IDs (a shader version of their own, docs/ideas/visibility-buffer.md: only the framebuffer with the IDs'
// attachment may take a pipeline whose fragment stage writes location 1): x = 1 + instance data index (24 bits) with the
// primitive's low byte on top, y = a GPU-culled record's key with bit 31 set (the visible-record filter, step 5j), else
// the primitive (bits 0-29; bit 30 marks a pixel the software rasterizer drew, docs/ideas/software-raster.md). Phase 1 counts distinct IDs per 2x2 quad (visibility_stats.glsl); the rare collision only merges two
// triangles in a quad.
layout(location = 1) out uvec2 visibility_id_output;
#endif

#elif defined(MODE_VISIBILITY_IDS)
layout(location = 0) out uvec2 visibility_id_output; // The same IDs with no normals beside them.
#endif //MODE_RENDER_NORMAL_ROUGHNESS
#else // RENDER DEPTH

#ifdef MODE_SEPARATE_SPECULAR

layout(location = 0) out vec4 diffuse_buffer; //diffuse (rgb) and roughness
layout(location = 1) out vec4 specular_buffer; //specular and SSS (subsurface scatter)
#elif defined(MODE_OIT)

layout(location = 0) out vec4 oit_accum_buffer; // weighted premultiplied color (rgb), weight sum (a)
layout(location = 1) out float oit_reveal_buffer; // alpha, blended into the revealage product (OIT_EXTINCTION: -ln(1 - alpha), summed)
#else

layout(location = 0) out vec4 frag_color;
#endif // MODE_SEPARATE_SPECULAR

#endif // RENDER DEPTH

#ifdef MOTION_VECTORS
#ifndef MOTION_VECTOR_LOCATION
#define MOTION_VECTOR_LOCATION 2
#endif
// w: the alpha that alpha_motion_vectors surfaces blend their motion by (ignored by opaque ones). In the prepass versions
// with motion vectors (step 3h) the velocity attachment follows the version's own outputs (MOTION_VECTOR_LOCATION).
layout(location = MOTION_VECTOR_LOCATION) out vec4 motion_vector;
#endif

#include "../scene_forward_aa_inc.glsl"

#if !defined(MODE_RENDER_DEPTH) && !defined(MODE_UNSHADED)

// Default to SPECULAR_SCHLICK_GGX.
#if !defined(SPECULAR_DISABLED) && !defined(SPECULAR_SCHLICK_GGX) && !defined(SPECULAR_TOON)
#define SPECULAR_SCHLICK_GGX
#endif

#include "../material_inputs_inc.glsl"
#include "../scene_forward_gi_inc.glsl"

// The optical depth of the gas along a cone from view-space p_a to p_b, p_end_vox voxels wide at p_b, through the gas
// glow grid (LightStorage::GasGlow, alpha each voxel's opacity), the mip as wide as the cone or as long as a step,
// whichever is more (voxel cone tracing, Crassin et al. 2011). The surface's own voxel (at p_a) is skipped: its
// filtered opacity bleeds the gas beside the surface onto it.
float gas_cone_depth(vec3 p_a, vec3 p_b, float p_end_m, vec4 p_gu, vec4 p_gv, vec4 p_gw, vec3 p_dims, float p_lod_max) {
	vec3 a = vec3(dot(vec4(p_a, 1.0), p_gu), dot(vec4(p_a, 1.0), p_gv), dot(vec4(p_a, 1.0), p_gw));
	vec3 b = vec3(dot(vec4(p_b, 1.0), p_gu), dot(vec4(p_b, 1.0), p_gv), dot(vec4(p_b, 1.0), p_gw));
	vec3 d = b - a;
	vec3 inv = 1.0 / (abs(d) + 1e-8) * sign(d + 1e-12);
	vec3 t0 = (vec3(0.0) - a) * inv;
	vec3 t1 = (vec3(1.0) - a) * inv;
	float len_vox = length(d * p_dims);
	float end_vox = p_end_m * len_vox / max(length(p_b - p_a), 1e-6);
	float tn = max(max(max(min(t0.x, t1.x), min(t0.y, t1.y)), min(t0.z, t1.z)), 0.5 / max(len_vox, 1e-6));
	float tf = min(min(min(max(t0.x, t1.x), max(t0.y, t1.y)), max(t0.z, t1.z)), 1.0);
	if (tf <= tn) {
		return 0.0;
	}
	const int STEPS = 8;
	float step_vox = len_vox * (tf - tn) / float(STEPS);
	float tau = 0.0;
	for (int s = 0; s < STEPS; s++) {
		float t = mix(tn, tf, (float(s) + 0.5) / float(STEPS));
		float lod = clamp(log2(max(max(step_vox, end_vox * t), 1.0)), 0.0, p_lod_max);
		float o = textureLod(sampler3D(gas_glow_texture, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP), a + d * t, lod).a;
		tau -= step_vox / exp2(lod) * log(max(1.0 - min(o, 0.999), 1e-3));
	}
	return tau;
}

// The share of a point or spot light (view-space p_light, radius p_radius) that reaches view-space p_vertex through
// gas, as the path tracer's shadow rays find it tracking the gas to points sampled over the light's sphere: the
// two-stream total transmittance (as the sun's volume shadow, directional_volume_shadow) averaged over four cones to
// the sphere's face toward the surface, each to a quarter of it (centres at 0.7 of its radius across and 0.71 of it
// out toward the surface, each cone as wide as its quarter). One wide cone averages the opacity of a clumped plume
// before taking the log and lets far too much through; four narrow rays cast four hard shadows. A fire's light is a
// ball as wide as its flames: without this, standing in its smoke, it lit the ground round it straight through the
// plume.
#define GAS_LIGHT_TRANSMITTANCE
float gas_light_transmittance(vec3 p_vertex, vec3 p_light, float p_radius) {
	vec4 gu = gas_glow_data.data.u;
	if (gu != vec4(0.0)) {
		vec4 gv = gas_glow_data.data.v;
		vec4 gw = gas_glow_data.data.w;
		vec3 dims = vec3(textureSize(sampler3D(gas_glow_texture, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP), 0));
		float lod_max = float(textureQueryLevels(sampler3D(gas_glow_texture, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP)) - 1);
		if (textureLod(sampler3D(gas_glow_texture, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP), vec3(0.5), lod_max).a < 1e-6) {
			return 1.0;
		}
		float w = gas_glow_data.data.medium.x;
		float g = gas_glow_data.data.medium.y;
		vec3 to_light = p_light - p_vertex;
		float rad = min(p_radius, 0.9 * length(to_light));
		int n = rad > 0.01 ? 4 : 1;
		vec3 axis = normalize(to_light + vec3(1e-6));
		vec3 t1 = normalize(cross(axis, abs(axis.y) < 0.9 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0)));
		vec3 t2 = cross(axis, t1);
		float sum = 0.0;
		for (int j = 0; j < n; j++) {
			vec3 off = n == 1 ? vec3(0.0) : (j == 0 ? t1 : (j == 1 ? -t1 : (j == 2 ? t2 : -t2))) * (0.7 * rad) - axis * (0.71 * rad);
			float tau = gas_cone_depth(p_vertex, p_light + off, rad, gu, gv, gw, dims, lod_max);
			float tau_s = (1.0 - g) * w * tau;
			float tau_a = (1.0 - w) * tau;
			sum += max(exp(-tau * (1.0 - w * g * g)), exp(-sqrt(3.0 * tau_a * (tau_a + tau_s))) / (1.0 + 0.75 * tau_s));
		}
		return sum / float(n);
	}
	return 1.0;
}

#include "../smoke_shadow_lamps_inc.glsl"
#include "../scene_forward_lights_inc.glsl"

#endif //!defined(MODE_RENDER_DEPTH) && !defined(MODE_UNSHADED)

#ifndef MODE_RENDER_DEPTH

#include "../volumetric_fog_sampling_inc.glsl"

vec4 volumetric_fog_process(vec2 screen_uv, float z) {
	vec3 fog_pos = vec3(screen_uv, z * implementation_data.volumetric_fog_inv_length);
	if (fog_pos.z < 0.0) {
		return vec4(0.0, 0.0, 0.0, 1.0);
	} else if (fog_pos.z < 1.0) {
		fog_pos.z = pow(fog_pos.z, implementation_data.volumetric_fog_detail_spread);
	}

	return volumetric_fog_sample(volumetric_fog_texture, volumetric_fog_noise, SAMPLER_LINEAR_CLAMP, fog_pos, sc_volumetric_fog_sampling(), uvec2(FS_FRAG_COORD.xy), scene_data_block.data.frame_number);
}

vec3 fog_get_directional_color(uint index) {
	return directional_lights.data[index].color * directional_lights.data[index].energy;
}

vec3 fog_get_directional_direction(uint index) {
	return directional_lights.data[index].direction;
}

#define FOG_HAS_RADIANCE

vec3 fog_sample_radiance(vec3 vertex, float mip_level) {
	vec3 cube_view = scene_data_block.data.radiance_inverse_xform * vertex;
	vec2 border = vec2(scene_data_block.data.radiance_border_size,
			1.0 - scene_data_block.data.radiance_border_size * 2.0);
	vec2 cube_uv = vec3_to_oct_with_border(cube_view, border);
#ifdef USE_RADIANCE_OCTMAP_ARRAY
	float roughness_lod, blend;
	blend = modf(mip_level * MAX_ROUGHNESS_LOD, roughness_lod);
	float cube_lod = vec3_to_oct_lod(dFdx(cube_view), dFdy(cube_view), scene_data_block.data.radiance_pixel_size);
	vec3 sky_sample_a = textureLod(sampler2DArray(radiance_octmap, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP), vec3(cube_uv, roughness_lod), cube_lod).rgb;
	vec3 sky_sample_b = textureLod(sampler2DArray(radiance_octmap, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP), vec3(cube_uv, roughness_lod + 1), cube_lod).rgb;
	return mix(sky_sample_a, sky_sample_b, blend);
#else
	float roughness_lod = mip_level * MAX_ROUGHNESS_LOD;
	return textureLod(sampler2D(radiance_octmap, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP), cube_uv, roughness_lod).rgb;
#endif
}

#include "../fog_inc.glsl"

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

#endif //!MODE_RENDER DEPTH

#if defined(MODE_RENDER_NORMAL_ROUGHNESS) || defined(MODE_RENDER_MATERIAL)
// https://advances.realtimerendering.com/s2010/Kaplanyan-CryEngine3(SIGGRAPH%202010%20Advanced%20RealTime%20Rendering%20Course).pdf
vec3 encode24(vec3 v) {
	// Unsigned normal (handles most symmetry)
	vec3 vNormalUns = abs(v);
	// Get the major axis for our collapsed cubemap lookup
	float maxNAbs = max(vNormalUns.z, max(vNormalUns.x, vNormalUns.y));
	// Get the collapsed cubemap texture coordinates
	vec2 vTexCoord = vNormalUns.z < maxNAbs ? (vNormalUns.y < maxNAbs ? vNormalUns.yz : vNormalUns.xz) : vNormalUns.xy;
	vTexCoord /= maxNAbs;
	vTexCoord = vTexCoord.x < vTexCoord.y ? vTexCoord.yx : vTexCoord.xy;
	// Stretch:
	vTexCoord.y /= vTexCoord.x;
	float fFittingScale = texture(sampler2D(best_fit_normal_texture, SAMPLER_NEAREST_CLAMP), vTexCoord).r;
	// Make vector touch unit cube
	vec3 result = v / maxNAbs;
	// scale the normal to get the best fit
	result *= fFittingScale;
	return result;
}
#endif // MODE_RENDER_NORMAL_ROUGHNESS

#include "../smoke_shadow_inc.glsl"

// The light gas scatters onto a surface at view-space p_vertex with normal p_normal, and how much of the light from
// around (the sky) still reaches it through the gas: voxel cone tracing (Crassin et al. 2011, "Interactive indirect
// illumination using voxel cone tracing") through the gas glow grid (LightStorage::GasGlow), a mipmapped voxel grid
// over the gas of the sun's and the lights' light each voxel scatters times its opacity (rgb) and its opacity (a).
// Six 60-degree cones cover the hemisphere around the normal (one along it, weight 1/4, five around at 60 degrees,
// 3/20 each: the cosine-weighted split of Crassin's diffuse cones); each marches front to back from half a voxel out,
// reading the mip as wide as the cone, stepping half its width. The sky's light is not in the grid: a bright gas
// passes it on by scattering, so each cone lets through the two-stream total transmittance of the gas it crossed (as
// the volume shadow lets the sun through, see directional_volume_shadow), and the gas sends back its semi-infinite
// two-stream reflectance of the light on its side facing the surface: half the sky's, half the ground's around the
// surface (taken as like the surface: its albedo, lit by the sun unshadowed and the sky), the light a white cloud's
// underside takes from the sunlit snow around it. A white cloud hides little of the sky, a grey smoke most of it.
// p_ambient: the surface's ambient light (a mean radiance over its hemisphere), p_albedo its albedo, p_up the world's up
// (view space). Returns the ambient light with the gas's: as the path tracer's surfaces see a sunlit cloud beside them
// glow and dark smoke hide the sky.
vec3 gas_glow(vec3 p_vertex, vec3 p_normal, uint p_directional_count, vec3 p_ambient, vec3 p_albedo, vec3 p_up) {
	vec4 gu = gas_glow_data.data.u;
	if (gu != vec4(0.0)) {
		vec4 gv = gas_glow_data.data.v;
		vec4 gw = gas_glow_data.data.w;
		mat3 to_uvw = transpose(mat3(gu.xyz, gv.xyz, gw.xyz));
		vec3 uvw0 = to_uvw * p_vertex + vec3(gu.w, gv.w, gw.w);
		ivec3 dims = textureSize(sampler3D(gas_glow_texture, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP), 0);
		float lod_max = float(textureQueryLevels(sampler3D(gas_glow_texture, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP)) - 1);
		// No gas in the grid at all: its last mip (the whole grid's mean) is empty.
		if (textureLod(sampler3D(gas_glow_texture, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP), vec3(0.5), lod_max).a < 1e-6) {
			return p_ambient;
		}
		vec3 vdims = vec3(dims);
		float vox = 1.0 / (length(gu.xyz) * vdims.x); // meters per voxel (they are cubes)
		// Farther out than the grid's size, the gas fills ever less of a surface's sky: faded out over a second size.
		float reach = max(vdims.x, max(vdims.y, vdims.z));
		float out_vox = length(max(max(-uvw0, uvw0 - 1.0), 0.0) * vdims);
		if (out_vox >= 2.0 * reach) {
			return p_ambient;
		}
		float fade = 1.0 - smoothstep(reach, 2.0 * reach, out_vox);
		vec3 n = p_normal;
		vec3 t = normalize(cross(abs(n.y) < 0.99 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0), n));
		vec3 b = cross(n, t);
		// The medium's single-scattering albedo and anisotropy (the volume shadow's) and its reflectance: the similarity
		// relation's albedo w' = (1 - g) w / (1 - g w), R = (1 - k) / (1 + k), k = sqrt(1 - w').
		float wa = gas_glow_data.data.medium.x;
		float ga = gas_glow_data.data.medium.y;
		float ws = (1.0 - ga) * wa / max(1.0 - ga * wa, 1e-4);
		float k = sqrt(max(1.0 - ws, 0.0));
		float r_inf = (1.0 - k) / (1.0 + k);
		// The light on the gas's side facing the surface: half the sky's, half the ground's around the surface.
		vec3 sun_e = vec3(0.0); // the suns' light on open ground (none at night)
		for (uint i = 0; i < p_directional_count; i++) {
			sun_e += directional_lights.data[i].color * directional_lights.data[i].energy * max(dot(p_up, directional_lights.data[i].direction), 0.0);
		}
		vec3 side = 0.5 * (p_ambient + p_albedo * (sun_e * (1.0 / 3.14159265) + p_ambient));
		vec3 glow = vec3(0.0);
		float vis = 0.0;
		float refl = 0.0;
		for (int c = 0; c < 6; c++) {
			float ang = float(c - 1) * (6.28318531 / 5.0);
			vec3 d = c == 0 ? n : n * 0.5 + (t * cos(ang) + b * sin(ang)) * 0.8660254;
			float w = c == 0 ? 0.25 : 0.15;
			vec3 duvw = to_uvw * d; // per meter along the cone
			vec3 acc = vec3(0.0);
			float tau = 0.0;
			float dist = 0.5 * vox;
			for (int s = 0; s < 16 && tau < 20.0; s++) {
				float dia = max(1.1547005 * dist, vox); // 2 tan(30 degrees) dist
				float lod = min(log2(dia / vox), lod_max);
				vec3 q = uvw0 + duvw * dist;
				// Past the grid by more than the cone's half width: nothing there (the clamped edge would smear the grid's
				// border voxels outward).
				vec3 past = max(max(-q, q - 1.0), 0.0) * vdims;
				if (all(lessThanEqual(past, vec3(0.5 * dia / vox)))) {
					vec4 sm = textureLod(sampler3D(gas_glow_texture, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP), q, lod);
					if (sm.a > 1e-5) {
						// The opacity over this step (half the cone's width) through voxels exp2(lod) across.
						float a = 1.0 - pow(max(1.0 - min(sm.a, 0.999), 1e-3), 0.5 * dia / (vox * exp2(lod)));
						acc += exp(-tau) * sm.rgb * (a / sm.a);
						tau -= log(max(1.0 - a, 1e-4));
					}
				} else if (dist * length(duvw) > 3.0) {
					break; // out of the grid and on past it
				}
				dist += 0.5 * dia;
			}
			glow += w * acc;
			float tau_s = (1.0 - ga) * wa * tau;
			float tau_a = (1.0 - wa) * tau;
			float total = max(exp(-tau * (1.0 - wa * ga * ga)), exp(-sqrt(3.0 * tau_a * (tau_a + tau_s))) / (1.0 + 0.75 * tau_s));
			vis += w * total;
			refl += w * r_inf * (1.0 - total);
		}
		return mix(p_ambient, p_ambient * vis + side * refl + glow, fade);
	}
	return p_ambient;
}

// The prepass already cut this surface's pixels (sc_color_after_prepass()): colour passes, and normals drawn over a
// finished depth. Not where the alpha also feeds alpha-to-coverage edges.
bool prepass_cut_done() {
#if (defined(MODE_RENDER_DEPTH) && !defined(MODE_RENDER_NORMAL_ROUGHNESS)) || defined(ALPHA_ANTIALIASING_EDGE_USED)
	return false;
#else
	return sc_color_after_prepass();
#endif
}

void fragment_shader(in SceneData scene_data) {
	global_shadow_texel = scene_data.shadow_texel;
	uint instance_index = instance_index_interp & 0xFFFFFFu;
	{
		// A MultiMesh record crossfading between two forms by its own distance (multimesh_cull.glsl, step 4): one
		// form keeps the pixels under the share, the other the rest, by the same per-pixel threshold, so each pixel
		// shows exactly one form, opaque, through the depth prepass (UE and Unity's dithered LOD crossfade).
		uint record_fade = instance_index_interp >> 24u;
		if (record_fade != 0u && !prepass_cut_done()) {
			float share = float(record_fade & 0x7Fu) / 127.0;
			float threshold = fract(52.9829189 * fract(dot(dither_pixel(FS_FRAG_COORD.xy, scene_data.dither_origin), vec2(0.06711056, 0.00583715)))); // Jimenez 2014, interleaved gradient noise
			if (((record_fade & 0x80u) != 0u) ? (threshold >= share) : (threshold < share)) {
				discard;
			}
		}
	}

#ifdef PREMUL_ALPHA_USED
	float premul_alpha = 1.0;
#endif // PREMUL_ALPHA_USED
	//lay out everything, whatever is unused is optimized away anyway
	vec3 vertex = vertex_interp;
#ifdef USE_MULTIVIEW
	vec3 eye_offset = scene_data.eye_offset[ViewIndex].xyz;
	vec3 view_highp = -normalize(vertex_interp - eye_offset);

	// UV in our combined frustum space is used for certain screen uv processes where it's
	// overkill to render separate left and right eye views
	vec2 combined_uv = (combined_projected.xy / combined_projected.w) * 0.5 + 0.5;
#else
	vec3 eye_offset = vec3(0.0, 0.0, 0.0);
	vec3 view_highp = -normalize(vertex_interp);
#endif
	vec3 albedo_highp = vec3(1.0);
	vec3 backlight = vec3(0.0);
	vec4 transmittance_color = vec4(0.0, 0.0, 0.0, 1.0);
	float transmittance_depth = 0.0;
	float transmittance_boost = 0.0;
	float metallic_highp = 0.0;
	float specular = 0.5;
	vec3 emission = vec3(0.0);
	float emission_indirect = 1.0;
	// BAKE_OUTPUT0..3: what a material writes to the attachments in the bake pass (IN_BAKE_PASS).
	vec4 bake_output0 = vec4(0.0);
	vec4 bake_output1 = vec4(0.0);
	vec4 bake_output2 = vec4(0.0);
	vec4 bake_output3 = vec4(0.0);
	float bake_output4 = 0.0; // to the fifth attachment (R32F), where depth goes outside the bake pass
	uvec2 page_feedback = uvec2(0u); // PAGE_FEEDBACK: a page this pixel wants (0 none)
	bool needs_full_hit_unused; // NEEDS_FULL_HIT: path tracing only.
	float transmission = 0.0; // Written by TRANSMISSION; path tracing only.
	float ior = 0.0; // Written by IOR; path tracing only.
	vec3 absorption = vec3(0.0); // Written by ABSORPTION; path tracing only.
	vec3 scattering = vec3(0.0); // Written by SCATTERING; path tracing only.
	float scattering_anisotropy = 0.0; // Written by SCATTERING_ANISOTROPY; path tracing only.
	float hair = 0.0; // Written by HAIR; path tracing only.
	vec3 hair_absorption = vec3(-1.0); // Written by HAIR_ABSORPTION; path tracing only.
	vec2 hair_roughness = vec2(0.3); // Written by HAIR_ROUGHNESS; path tracing only.
	float roughness_highp = 1.0;
	float rim = 0.0;
	float rim_tint = 0.0;
	float clearcoat = 0.0;
	float clearcoat_roughness = 0.0;
	vec3 specular_normal = vec3(0.0); // SPECULAR_NORMAL: path tracing only; raster ignores it.
	float anisotropy = 0.0;
	vec2 anisotropy_flow = vec2(1.0, 0.0);
	vec3 energy_compensation = vec3(1.0);
	vec4 fog = vec4(0.0, 0.0, 0.0, 1.0);
#if defined(CUSTOM_RADIANCE_USED)
	vec4 custom_radiance = vec4(0.0);
#endif
#if defined(CUSTOM_IRRADIANCE_USED)
	vec4 custom_irradiance = vec4(0.0);
#endif

	float ao = 1.0;
	float ao_light_affect = 0.0;

	float alpha_highp = float(instances.data[instance_index].flags >> INSTANCE_FLAGS_FADE_SHIFT) / float(255.0);
	if (sc_dither_fade()) {
		// Dithered visibility-range fade (Unreal's dithered LOD transition): the fading draw stays in the opaque passes
		// and keeps a share of its pixels equal to its fade, chosen by interleaved gradient noise (Jimenez 2014) that
		// moves each frame for the temporal resolve; the depth prepass and the colour pass agree pixel for pixel.
		vec2 p = dither_pixel(FS_FRAG_COORD.xy, scene_data.dither_origin) + 0.5 + 5.588238 * float(uint(scene_data.taa_frame_count) & 63U);
		float noise = fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715))));
		if (noise >= alpha_highp) {
			discard;
		}
		alpha_highp = 1.0;
	}

#ifdef TANGENT_USED
	vec3 binormal = binormal_interp;
	vec3 tangent = tangent_interp;
#else
	vec3 binormal = vec3(0.0);
	vec3 tangent = vec3(0.0);
#endif

#ifdef NORMAL_USED
	vec3 normal_highp = normal_interp;
#if defined(DO_SIDE_CHECK)
	if (!FS_FRONT_FACING) {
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
	vec4 color = color_interp;
#endif

#if defined(NORMAL_MAP_USED)

	vec3 normal_map = vec3(0.5);
#endif

#if defined(BENT_NORMAL_MAP_USED)
	vec3 bent_normal_vector = vec3(0.5);
	vec3 bent_normal_map = vec3(0.5);
#endif

	float normal_map_depth = 1.0;

	vec2 screen_uv = FS_FRAG_COORD.xy * implementation_data.frag_coord_scale * scene_data.screen_pixel_size;
	// Where the screen-space buffers (SSAO, SSIL, SSR) hold this pixel: the view's UV inside the part rendered this frame
	// (dynamic resolution, scene_data_inc.glsl), half a texel inside its edge for bilinear reads. screen_uv itself.
	const vec2 buffer_uv_scale = vec2(scene_data.buffer_uv_scale_x, scene_data.buffer_uv_scale_y);
	const vec2 buffer_uv = min(screen_uv * buffer_uv_scale, buffer_uv_scale - 0.5 * scene_data.screen_pixel_size);

	float sss_strength = 0.0;

#ifdef ALPHA_SCISSOR_USED
	float alpha_scissor_threshold = 1.0;
#endif // ALPHA_SCISSOR_USED

#ifdef ALPHA_HASH_USED
	float alpha_hash_scale = 1.0;
#endif // ALPHA_HASH_USED

#ifdef OPAQUE_PREPASS_THRESHOLD_USED
	float opaque_prepass_threshold_out = scene_data.opaque_prepass_threshold;
#endif

#ifdef ALPHA_ANTIALIASING_EDGE_USED
	float alpha_antialiasing_edge = 0.0;
	vec2 alpha_texture_coordinate = vec2(0.0, 0.0);
#endif // ALPHA_ANTIALIASING_EDGE_USED

	mat4 inv_view_matrix = transpose(mat4(scene_data.inv_view_matrix[0],
			scene_data.inv_view_matrix[1],
			scene_data.inv_view_matrix[2],
			vec4(0.0, 0.0, 0.0, 1.0)));
	mat4 read_model_matrix = transpose(mat4(instances.data[instance_index].transform[0],
			instances.data[instance_index].transform[1],
			instances.data[instance_index].transform[2],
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
	if (bool(instances.data[instance_index].flags & INSTANCE_FLAGS_NON_UNIFORM_SCALE)) {
		model_normal_matrix = transpose(inverse(mat3(read_model_matrix)));
	} else {
		model_normal_matrix = mat3(read_model_matrix);
	}

	mat4 read_view_matrix = transpose(mat4(scene_data.view_matrix[0],
			scene_data.view_matrix[1],
			scene_data.view_matrix[2],
			vec4(0.0, 0.0, 0.0, 1.0)));
	vec2 read_viewport_size = scene_data.viewport_size * vec2(scene_data.buffer_uv_scale_x, scene_data.buffer_uv_scale_y); // VIEWPORT_SIZE: the rendered part with dynamic resolution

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

#if defined(PAGE_FEEDBACK_USED) && !defined(MODE_RENDER_DEPTH)
	// Page feedback (id Tech 5; Call of Duty's terrain, Advances 2023): one pixel of each 8 x 8 cell, a different one
	// each frame, stores the page it wanted; the CPU reads the buffer back a few frames later. Unsynchronised like
	// Call of Duty's: overlapping fragments of that pixel may leave either request.
	// A coarse fragment (variable rate shading) stores for the pixel if it covers it: its coordinate is its centre's.
	uvec2 fb_size = FS_FRAGMENT_SIZE;
	if (page_feedback != uvec2(0u) && !SHADER_IN_BAKE_PASS && !gl_HelperInvocation) {
		uvec2 fb_px = uvec2(FS_FRAG_COORD.xy);
		uint fb_pick = (scene_data.frame_number * 37u) & 63u;
		uvec2 fb_target = (fb_px & ~7u) + uvec2(fb_pick & 7u, fb_pick >> 3u);
		if (all(equal(fb_target / fb_size, fb_px / fb_size))) {
			uvec2 fb_cell = fb_px >> 3u;
			uint fb_w = (uint(scene_data.viewport_size.x) + 7u) >> 3u;
			uint fb_i = fb_cell.y * fb_w + fb_cell.x;
			if (fb_i < PAGE_FEEDBACK_CELLS) {
				page_feedback_buffer.data[fb_i] = page_feedback;
			}
		}
	}
#endif

	float roughness = roughness_highp;
	float metallic = metallic_highp;
	vec3 albedo = albedo_highp;
	float alpha = alpha_highp;
#ifdef NORMAL_USED
	vec3 normal = normal_highp;
#endif

#ifdef LIGHT_TRANSMITTANCE_USED
	transmittance_color.a *= sss_strength;
#endif

#ifdef LIGHT_VERTEX_USED
	vertex = light_vertex;
#ifdef USE_MULTIVIEW
	vec3 view = -normalize(vertex - eye_offset);
#else
	vec3 view = -normalize(vertex);
#endif //USE_MULTIVIEW
#else
	vec3 view = view_highp;
#endif //LIGHT_VERTEX_USED

#ifdef NORMAL_USED
	vec3 geo_normal = normalize(normal);
#endif // NORMAL_USED

#ifndef USE_SHADOW_TO_OPACITY

#ifdef ALPHA_SCISSOR_USED
#ifdef MODE_RENDER_MATERIAL
	if (alpha < alpha_scissor_threshold) {
		alpha = 0.0;
	} else {
		alpha = 1.0;
	}
#else
	if (alpha < alpha_scissor_threshold && !prepass_cut_done()) {
		discard;
	}
#endif // MODE_RENDER_MATERIAL
#endif // ALPHA_SCISSOR_USED

#if defined(UV_USED) || defined(STREAMING_UV_USED)
#if defined(TEXTURE_STREAMING)
#if !defined(MODE_RENDER_DEPTH)
	if (sc_material_feedback()) {
// When STREAMING_UV_USED is not used just use normal UVs.
#if !defined(STREAMING_UV_USED)
		streaming_uv = uv_interp;
#endif
		// Instance has materials which require feedback.
		vec2 uv_dx = dFdx(streaming_uv);
		vec2 uv_dy = dFdy(streaming_uv);

		if (!gl_HelperInvocation) {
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

			// Reduce atomic contention using subgroup operations.
			// Find maximum inverted mip level across all invocations in the subgroup, then only
			// one invocation performs the atomic write.
			// Right now this assumes all invocations will have the same instance index.
			// If that is not true then probably need a subgroupAllEqual check first + fallback.
			uint subgroup_max_mip = subgroupMax(required_mip);
			if (subgroupElect()) {
				const uint material_feedback_index = instances.data[instance_index].material_feedback_index;
				atomicMax(material_feedback.data[material_feedback_index], subgroup_max_mip);
			}
		}
	}
#endif // MODE_RENDER_DEPTH
#endif // TEXTURE_STREAMING
#endif // UV_USED || STREAMING_UV_USED

// alpha hash can be used in unison with alpha antialiasing
#ifdef ALPHA_HASH_USED
	vec3 object_pos = (inverse(read_model_matrix) * inv_view_matrix * vec4(vertex, 1.0)).xyz;
#ifdef MODE_RENDER_MATERIAL
	if (alpha < compute_alpha_hash_threshold(object_pos, alpha_hash_scale)) {
		alpha = 0.0;
	} else {
		alpha = 1.0;
	}
#else
	if (!prepass_cut_done() && alpha < compute_alpha_hash_threshold(object_pos, alpha_hash_scale)) {
		discard;
	}
#endif // MODE_RENDER_MATERIAL
#endif // ALPHA_HASH_USED

// If we are not edge antialiasing, we need to remove the output alpha channel from scissor and hash
#if (defined(ALPHA_SCISSOR_USED) || defined(ALPHA_HASH_USED)) && !defined(ALPHA_ANTIALIASING_EDGE_USED) && !defined(MODE_RENDER_MATERIAL)
	alpha = 1.0;
#endif

#ifdef ALPHA_ANTIALIASING_EDGE_USED
// If alpha scissor is used, we must further the edge threshold, otherwise we won't get any edge feather
#ifdef ALPHA_SCISSOR_USED
	alpha_antialiasing_edge = clamp(alpha_scissor_threshold + alpha_antialiasing_edge, 0.0, 1.0);
#endif
	alpha = compute_alpha_antialiasing_edge(alpha, alpha_texture_coordinate, alpha_antialiasing_edge);
#endif // ALPHA_ANTIALIASING_EDGE_USED

#ifdef MODE_RENDER_DEPTH
#if defined(USE_OPAQUE_PREPASS) || defined(ALPHA_ANTIALIASING_EDGE_USED)
#ifdef OPAQUE_PREPASS_THRESHOLD_USED
	// The material's own threshold in the pre-pass (0.99 there by default); the other depth
	// passes (shadows: 0.1) keep theirs.
	float prepass_threshold = scene_data.opaque_prepass_threshold > 0.9 ? opaque_prepass_threshold_out : scene_data.opaque_prepass_threshold;
#else
	float prepass_threshold = scene_data.opaque_prepass_threshold;
#endif
	if (alpha < prepass_threshold) {
		discard;
	}
#endif // USE_OPAQUE_PREPASS || ALPHA_ANTIALIASING_EDGE_USED
#endif // MODE_RENDER_DEPTH

#endif // !USE_SHADOW_TO_OPACITY

#if defined(NORMAL_MAP_USED)
	normal_map.xy = normal_map.xy * 2.0 - 1.0;
	normal_map.z = sqrt(max(0.0, 1.0 - dot(normal_map.xy, normal_map.xy))); //always ignore Z, as it can be RG packed, Z may be pos/neg, etc.

	// Tangent-space transformation is performed using unnormalized TBN vectors, per MikkTSpace.
	// See: http://www.mikktspace.com/
	normal = normalize(mix(normal, tangent * normal_map.x + binormal * normal_map.y + normal * normal_map.z, normal_map_depth));
#elif defined(NORMAL_USED)
	normal = geo_normal;
#endif // NORMAL_MAP_USED

#ifdef BENT_NORMAL_MAP_USED
	bent_normal_map.xy = bent_normal_map.xy * 2.0 - 1.0;
	bent_normal_map.z = sqrt(max(0.0, 1.0 - dot(bent_normal_map.xy, bent_normal_map.xy)));

	bent_normal_vector = normalize(tangent * bent_normal_map.x + binormal * bent_normal_map.y + normal * bent_normal_map.z);
#endif

#ifdef LIGHT_ANISOTROPY_USED

	if (anisotropy > 0.01) {
		mat3 rot = mat3(normalize(tangent), normalize(binormal), normal);
		// Make local to space.
		tangent = normalize(rot * vec3(anisotropy_flow.x, anisotropy_flow.y, 0.0));
		binormal = normalize(rot * vec3(-anisotropy_flow.y, anisotropy_flow.x, 0.0));
	}

#endif

#ifdef ENABLE_CLIP_ALPHA
#ifdef MODE_RENDER_MATERIAL
	if (albedo.a < 0.99) {
		// Used for doublepass and shadowmapping.
		albedo.a = 0.0;
		alpha = 0.0;
	} else {
		albedo.a = 1.0;
		alpha = 1.0;
	}
#else
	if (albedo.a < 0.99) {
		//used for doublepass and shadowmapping
		discard;
	}
#endif // MODE_RENDER_MATERIAL
#endif

	/////////////////////// FOG //////////////////////
#ifndef MODE_RENDER_DEPTH

#ifndef FOG_DISABLED
	vec4 volumetric_fog = vec4(0.0, 0.0, 0.0, 1.0);
#ifndef CUSTOM_FOG_USED
	// fog must be processed as early as possible and then packed.
	// to maximize VGPR usage
	// Draw "fixed" fog before volumetric fog to ensure volumetric fog can appear in front of the sky.

	if (bool(scene_data.flags & SCENE_DATA_FLAGS_USE_FOG)) {
		fog = fog_process(scene_data_block.data, vertex);
		// Premultiply by opacity and convert opacity to transmittance to match volumetric fog.
		fog.rgb *= fog.a;
		fog.a = 1.0 - fog.a;
	}

	if (implementation_data.volumetric_fog_enabled) {
#ifdef USE_MULTIVIEW
		volumetric_fog = volumetric_fog_process(combined_uv, -vertex.z);
#else
		volumetric_fog = volumetric_fog_process(screen_uv, -vertex.z);
#endif
		vec4 res = vec4(0.0);
		if (bool(scene_data.flags & SCENE_DATA_FLAGS_USE_FOG)) {
			//must use the full blending equation here to blend fogs
			if (sc_fog_use_legacy_blending()) {
				res.a = mix(0.0, fog.a, volumetric_fog.a);
				res.rgb = mix(volumetric_fog.rgb, fog.rgb, volumetric_fog.a);
			} else {
				res.a = fog.a * volumetric_fog.a;
				res.rgb = fog.rgb * volumetric_fog.a + volumetric_fog.rgb;
			}
		} else {
			res = volumetric_fog;
			if (sc_fog_use_legacy_blending()) {
				res.rgb *= 1.0 - res.a;
			}
		}
		fog = res;
	}
#else
	// Premultiply by opacity and convert opacity to transmittance to match volumetric fog.
	fog.rgb *= fog.a;
	fog.a = 1.0 - fog.a;
#endif //!CUSTOM_FOG_USED

	if (bool(scene_data.flags & (SCENE_DATA_FLAGS_DEBUG_VOLUMETRIC_FOG | SCENE_DATA_FLAGS_DEBUG_VOLUMETRIC_FOG_TRANSMITTANCE))) {
		vec3 debug_color = vec3(1.0, 0.0, 1.0);
		if (implementation_data.volumetric_fog_enabled) {
			debug_color = bool(scene_data.flags & SCENE_DATA_FLAGS_DEBUG_VOLUMETRIC_FOG) ? volumetric_fog.rgb : vec3(volumetric_fog.a);
		}
		fog = vec4(debug_color, 0.0);
	}

	uint fog_rg = packHalf2x16(fog.rg);
	uint fog_ba = packHalf2x16(fog.ba);

#endif //!FOG_DISABLED
#endif //!MODE_RENDER_DEPTH

	/////////////////////// DECALS ////////////////////////////////

#ifndef MODE_RENDER_DEPTH

#ifdef USE_MULTIVIEW
	uvec2 cluster_pos = uvec2(combined_uv.xy / scene_data.screen_pixel_size) >> implementation_data.cluster_shift;
#else
	uvec2 cluster_pos = uvec2(FS_FRAG_COORD.xy * implementation_data.frag_coord_scale) >> implementation_data.cluster_shift;
#endif
	uint cluster_offset = (implementation_data.cluster_width * cluster_pos.y + cluster_pos.x) * (implementation_data.max_cluster_element_count_div_32 + 32);

	uint cluster_z = uint(clamp((-vertex.z / scene_data.z_far) * 32.0, 0.0, 31.0));

	//used for interpolating anything cluster related
	vec3 vertex_ddx = dFdx(vertex);
	vec3 vertex_ddy = dFdy(vertex);

	{ // process decals

		uint cluster_decal_offset = cluster_offset + implementation_data.cluster_type_size * 3;

		uint item_min;
		uint item_max;
		uint item_from;
		uint item_to;

		cluster_get_item_range(cluster_decal_offset + implementation_data.max_cluster_element_count_div_32 + cluster_z, item_min, item_max, item_from, item_to);

		item_from = subgroupBroadcastFirst(subgroupMin(item_from));
		item_to = subgroupBroadcastFirst(subgroupMax(item_to));

		// Decals are sorted nearest first (index 0 on top), so blend from the highest index down.
		for (uint word = item_to; word > item_from; word--) {
			uint i = word - 1;
			uint mask = cluster_buffer.data[cluster_decal_offset + i];
			mask &= cluster_get_range_clip_mask(i, item_min, item_max);

			uint merged_mask = subgroupBroadcastFirst(subgroupOr(mask));
			while (merged_mask != 0) {
				uint bit = findMSB(merged_mask);
				merged_mask &= ~(1u << bit);

				if (((1u << bit) & mask) == 0) { //do not process if not originally here
					continue;
				}

				uint decal_index = 32 * i + bit;

				if (!bool(decals.data[decal_index].mask & instances.data[instance_index].layer_mask)) {
					continue; //not masked
				}

				vec3 uv_local = (decals.data[decal_index].xform * vec4(vertex, 1.0)).xyz;
				if (any(lessThan(uv_local, vec3(0.0, -1.0, 0.0))) || any(greaterThan(uv_local, vec3(1.0)))) {
					continue; //out of decal
				}

				float fade = pow(1.0 - (uv_local.y > 0.0 ? uv_local.y : -uv_local.y), uv_local.y > 0.0 ? decals.data[decal_index].upper_fade : decals.data[decal_index].lower_fade);

				if (decals.data[decal_index].normal_fade > 0.0) {
					fade *= smoothstep(decals.data[decal_index].normal_fade, 1.0, dot(geo_normal, decals.data[decal_index].normal) * 0.5 + 0.5);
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
					albedo = mix(albedo, decal_albedo.rgb, decal_albedo.a * decals.data[decal_index].albedo_mix);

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

						normal = normalize(mix(normal, decal_normal, decal_albedo.a));
					}

					if (decals.data[decal_index].orm_rect != vec4(0.0)) {
						vec3 decal_orm;
						if (sc_decal_use_mipmaps()) {
							decal_orm = textureGrad(sampler2D(decal_atlas, decal_sampler), uv_local.xz * decals.data[decal_index].orm_rect.zw + decals.data[decal_index].orm_rect.xy, ddx * decals.data[decal_index].orm_rect.zw, ddy * decals.data[decal_index].orm_rect.zw).xyz;
						} else {
							decal_orm = textureLod(sampler2D(decal_atlas, decal_sampler), uv_local.xz * decals.data[decal_index].orm_rect.zw + decals.data[decal_index].orm_rect.xy, 0.0).xyz;
						}
						ao = mix(ao, decal_orm.r, decal_albedo.a);
						roughness = mix(roughness, decal_orm.g, decal_albedo.a);
						metallic = mix(metallic, decal_orm.b, decal_albedo.a);
					}
				}

				if (decals.data[decal_index].emission_rect != vec4(0.0)) {
					//emission is additive, so its independent from albedo
					if (sc_decal_use_mipmaps()) {
						emission += textureGrad(sampler2D(decal_atlas_srgb, decal_sampler), uv_local.xz * decals.data[decal_index].emission_rect.zw + decals.data[decal_index].emission_rect.xy, ddx * decals.data[decal_index].emission_rect.zw, ddy * decals.data[decal_index].emission_rect.zw).xyz * decals.data[decal_index].modulate.rgb * decals.data[decal_index].emission_energy * fade;
					} else {
						emission += textureLod(sampler2D(decal_atlas_srgb, decal_sampler), uv_local.xz * decals.data[decal_index].emission_rect.zw + decals.data[decal_index].emission_rect.xy, 0.0).xyz * decals.data[decal_index].modulate.rgb * decals.data[decal_index].emission_energy * fade;
					}
				}
			}
		}
	}

	//pack albedo until needed again, saves 2 VGPRs in the meantime

#endif //not render depth
	/////////////////////// LIGHTING //////////////////////////////

#ifdef NORMAL_USED
	if (bool(scene_data.flags & SCENE_DATA_FLAGS_USE_ROUGHNESS_LIMITER)) {
		//https://www.jp.square-enix.com/tech/library/pdf/ImprovedGeometricSpecularAA.pdf
		float roughness2 = roughness * roughness;
		vec3 dndu = dFdx(normal), dndv = dFdy(normal);
		float variance = scene_data.roughness_limiter_amount * (dot(dndu, dndu) + dot(dndv, dndv));
		float kernelRoughness2 = min(2.0 * variance, scene_data.roughness_limiter_limit); //limit effect
		float filteredRoughness2 = min(1.0, roughness2 + kernelRoughness2);
		roughness = sqrt(filteredRoughness2);

		// Reject very small roughness values. Lack of precision can collapse
		// roughness^4 to 0 in GGX specular equations and cause divisions by zero.
		if (roughness < 0.00000001) {
			roughness = 0.0;
		}
	}
#endif
	//apply energy conservation

	vec3 direct_specular_light = vec3(0.0, 0.0, 0.0);
	vec3 indirect_specular_light = vec3(0.0, 0.0, 0.0);
	vec3 diffuse_light = vec3(0.0, 0.0, 0.0);
	vec3 ambient_light = vec3(0.0, 0.0, 0.0);

	// Under path tracing, the transparents' light from the trace's light cache (#72): its
	// irradiance splits into a directional part along its luminance-weighted direction,
	// lit as a light, and the rest, spread evenly, as ambient (a sphere's average cosine
	// is 1/4, and radiance is irradiance over pi). It stands in for the raster lights,
	// shadow maps, ambient and reflection probes, which know nothing of the traced scene.
	bool pt_lit = false;
	vec3 pt_ambient = vec3(0.0);
	vec3 pt_light_color = vec3(0.0);
	vec3 pt_light_dir = vec3(0.0, 1.0, 0.0);
	float pt_light_spread = 0.0;
#if !defined(MODE_RENDER_DEPTH) && !defined(MODE_UNSHADED) && !defined(MODE_RENDER_SDF)
	pt_lit = implementation_data.pt_light_cache_enabled;
	if (pt_lit) {
		vec3 pt_at = vertex;
		vec2 pt_uv = screen_uv;
		if (!bool(instances.data[instance_index].flags & INSTANCE_FLAGS_PARTICLES)) {
			// A surface divides the light on its two sides, but a cell it cuts through holds a mix of both, another in each
			// cell: a window of a lit room showed the grid. So the light is read off the surface, on the viewer's side, as
			// probe volumes bias their lookup (Majercik et al., "Dynamic Diffuse Global Illumination with Ray-Traced
			// Irradiance Fields", 2019): as far as the cells the filter reads reach along the normal.
			mat4 pt_projection = projection_matrix;
			vec3 pt_cells = vec3(textureSize(sampler3D(pt_light_cache_irradiance, SAMPLER_LINEAR_CLAMP), 0));
			bool pt_ortho = pt_projection[2][3] == 0.0;
			vec3 pt_cell = vec3((pt_ortho ? 1.0 : -vertex.z) * 2.0 / (abs(vec2(pt_projection[0][0], pt_projection[1][1])) * pt_cells.xy),
					-vertex.z * (exp(1.0 / (implementation_data.pt_light_cache_inv_log * pt_cells.z)) - 1.0));
			vec3 pt_normal = dot(geo_normal, view) < 0.0 ? -geo_normal : geo_normal;
			pt_at += pt_normal * (1.5 * dot(abs(pt_normal), pt_cell));
			vec4 pt_clip = pt_projection * vec4(pt_at, 1.0);
			vec4 pt_clip_from = pt_projection * vec4(vertex, 1.0);
			if (pt_clip.w > 0.0) {
				pt_uv += (pt_clip.xy / pt_clip.w - pt_clip_from.xy / pt_clip_from.w) * 0.5;
			}
		}
		float pt_s = log(max(-pt_at.z, implementation_data.pt_light_cache_near) / implementation_data.pt_light_cache_near) * implementation_data.pt_light_cache_inv_log;
		vec3 pt_uvw = vec3(pt_uv, clamp(pt_s, 0.0, 1.0));
		vec3 pt_e = textureLod(sampler3D(pt_light_cache_irradiance, SAMPLER_LINEAR_CLAMP), pt_uvw, 0.0).rgb;
		vec3 pt_d = textureLod(sampler3D(pt_light_cache_direction, SAMPLER_LINEAR_CLAMP), pt_uvw, 0.0).xyz;
		float pt_lum = max(dot(pt_e, vec3(0.2126, 0.7152, 0.0722)), 1e-6);
		float pt_len = length(pt_d);
		float pt_k = clamp(pt_len / pt_lum, 0.0, 1.0);
		mat3 pt_view = transpose(mat3(scene_data.view_matrix[0].xyz, scene_data.view_matrix[1].xyz, scene_data.view_matrix[2].xyz));
		pt_light_dir = pt_len > 1e-6 ? normalize(pt_view * (pt_d / pt_len)) : vec3(0.0, 1.0, 0.0);
		pt_light_color = pt_e * pt_k;
		// The cell's light is a mean over directions, not one lamp: a von Mises-Fisher lobe with that mean's length
		// (Banerjee et al. 2005), which a smooth surface mirrors as a glow as wide as the lobe. As a point light, its
		// highlight would be a spark in one cell and not in the next. In the half vector's domain, the GGX lobe's
		// squared width grows by 1 / (2 kappa) (Wang et al., "All-Frequency Rendering of Dynamic, Spatially-Varying
		// Reflectance", 2009); Frostbite widens its lightmaps' highlight by the same length (O'Donnell, GDC 2018).
		pt_light_spread = 0.5 * (1.0 - pt_k * pt_k) / max(pt_k * (3.0 - pt_k * pt_k), 1e-4);
		pt_ambient = pt_e * (1.0 - pt_k) * (1.0 / (4.0 * M_PI));
	}
#endif
#ifndef MODE_UNSHADED
	// Used in regular draw pass and when drawing SDFs for SDFGI and materials for VoxelGI.
	emission *= scene_data.emissive_exposure_normalization;
#endif

#include "material_debug_capture_inc.glsl"

#if !defined(MODE_RENDER_DEPTH) && !defined(MODE_UNSHADED)

#ifdef LIGHT_ANISOTROPY_USED
	// The anisotropic lobe's frame squared to the normal it lights. The normal map (and decals) bend `normal` after the
	// mesh's tangent frame is set, and D_GGX_anisotropic()/V_GGX_anisotropic() take T, B and N as orthonormal: a stale
	// frame turned a tilt along the tangent into one towards the view. Gram-Schmidt, as pbrt-v4's shading frame and the
	// path tracer's prepareBRDFData() (brdf_inc.glsl) do: the tangent onto the shaded plane, the binormal across it.
	{
		vec3 t_sq = tangent - dot(tangent, normal) * normal;
		if (dot(t_sq, t_sq) > 1e-12) {
			tangent = normalize(t_sq);
			binormal = cross(normal, tangent);
		}
	}
#endif

#ifndef AMBIENT_LIGHT_DISABLED
// Use bent normal for indirect lighting where possible
#ifdef BENT_NORMAL_MAP_USED
	vec3 indirect_normal = bent_normal_vector;
#else
	vec3 indirect_normal = normal;
#endif

	// The sky's light through the clouds over this point (cloud_sky_light()).
	float sky_light_clouds = cloud_sky_light(vec3(dot(scene_data.inv_view_matrix[0], vec4(vertex, 1.0)), dot(scene_data.inv_view_matrix[1], vec4(vertex, 1.0)), dot(scene_data.inv_view_matrix[2], vec4(vertex, 1.0))),
			vec3(scene_data.inv_view_matrix[0].w, scene_data.inv_view_matrix[1].w, scene_data.inv_view_matrix[2].w));

	if (bool(scene_data.flags & SCENE_DATA_FLAGS_USE_REFLECTION_CUBEMAP)) {
#ifdef LIGHT_ANISOTROPY_USED
		// https://google.github.io/filament/Filament.html#lighting/imagebasedlights/anisotropy
		vec3 anisotropic_direction = anisotropy >= 0.0 ? binormal : tangent;
		vec3 anisotropic_tangent = cross(anisotropic_direction, view);
		vec3 anisotropic_normal = cross(anisotropic_tangent, anisotropic_direction);
		vec3 bent_normal = normalize(mix(normal, anisotropic_normal, abs(anisotropy) * clamp(5.0 * roughness, 0.0, 1.0)));
		vec3 ref_vec = reflect(-view, bent_normal);
		ref_vec = mix(ref_vec, bent_normal, roughness * roughness);
#else
		vec3 ref_vec = reflect(-view, normal);
		ref_vec = mix(ref_vec, normal, roughness * roughness);
#endif

		float horizon = min(1.0 + dot(ref_vec, normal), 1.0);
		ref_vec = scene_data.radiance_inverse_xform * ref_vec;

#ifdef USE_RADIANCE_OCTMAP_ARRAY

		float roughness_lod, blend;

		blend = modf(sqrt(roughness) * MAX_ROUGHNESS_LOD, roughness_lod);

		float ref_lod = vec3_to_oct_lod(dFdx(ref_vec), dFdy(ref_vec), scene_data_block.data.radiance_pixel_size);
		vec2 ref_uv = vec3_to_oct_with_border(ref_vec, vec2(scene_data_block.data.radiance_border_size, 1.0 - scene_data_block.data.radiance_border_size * 2.0));
		vec3 indirect_sample_a = textureLod(sampler2DArray(radiance_octmap, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP), vec3(ref_uv, roughness_lod), ref_lod).rgb;
		vec3 indirect_sample_b = textureLod(sampler2DArray(radiance_octmap, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP), vec3(ref_uv, roughness_lod + 1), ref_lod).rgb;
		indirect_specular_light = mix(indirect_sample_a, indirect_sample_b, blend);

#else
		float roughness_lod = sqrt(roughness) * MAX_ROUGHNESS_LOD;
		vec2 ref_uv = vec3_to_oct_with_border(ref_vec, vec2(scene_data_block.data.radiance_border_size, 1.0 - scene_data_block.data.radiance_border_size * 2.0));
		indirect_specular_light = textureLod(sampler2D(radiance_octmap, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP), ref_uv, roughness_lod).rgb;

#endif //USE_RADIANCE_OCTMAP_ARRAY
		indirect_specular_light *= scene_data.IBL_exposure_normalization;
		indirect_specular_light *= horizon * horizon;
		indirect_specular_light *= scene_data.ambient_light_color_energy.a;
		indirect_specular_light *= sky_light_clouds;
	}

#if defined(CUSTOM_RADIANCE_USED)
	indirect_specular_light = mix(indirect_specular_light, custom_radiance.rgb, custom_radiance.a);
#endif

#ifndef USE_LIGHTMAP
	//lightmap overrides everything
	if (bool(scene_data.flags & SCENE_DATA_FLAGS_USE_AMBIENT_LIGHT)) {
		ambient_light = scene_data.ambient_light_color_energy.rgb;

		if (bool(scene_data.flags & SCENE_DATA_FLAGS_USE_AMBIENT_CUBEMAP)) {
			vec3 ambient_dir = scene_data.radiance_inverse_xform * indirect_normal;
#ifdef USE_RADIANCE_OCTMAP_ARRAY
			float ambient_lod = vec3_to_oct_lod(dFdx(ambient_dir), dFdy(ambient_dir), scene_data_block.data.radiance_pixel_size);
			vec2 ambient_uv = vec3_to_oct_with_border(ambient_dir, vec2(scene_data_block.data.radiance_border_size, 1.0 - scene_data_block.data.radiance_border_size * 2.0));
			vec3 cubemap_ambient = textureLod(sampler2DArray(radiance_octmap, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP), vec3(ambient_uv, MAX_ROUGHNESS_LOD), ambient_lod).rgb;
#else
			float roughness_lod = MAX_ROUGHNESS_LOD;
			vec2 ambient_uv = vec3_to_oct_with_border(ambient_dir, vec2(scene_data_block.data.radiance_border_size, 1.0 - scene_data_block.data.radiance_border_size * 2.0));
			vec3 cubemap_ambient = textureLod(sampler2D(radiance_octmap, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP), ambient_uv, roughness_lod).rgb;
#endif //USE_RADIANCE_OCTMAP_ARRAY
			cubemap_ambient *= scene_data.IBL_exposure_normalization * sky_light_clouds;
			ambient_light = mix(ambient_light, cubemap_ambient * scene_data.ambient_light_color_energy.a, scene_data.ambient_color_sky_mix);
		}
	}
#endif // USE_LIGHTMAP
	bool traced_reflection = false; // the ray traced GI tier gathered the reflected light (a bool: no vector register held)
#if defined(CUSTOM_IRRADIANCE_USED)
	ambient_light = mix(ambient_light, custom_irradiance.rgb, custom_irradiance.a);
#endif
#ifdef GROUND_BOUNCE_USED
	// The sky's light past what hides it, and kept apart the light the ground gives instead. Any global illumination
	// below brings its own of both and takes their place.
	vec3 ground_light = vec3(0.0);
	float ground_ao = 1.0;
	float ground_share = 0.0; // what no global illumination or probe covers
#ifndef USE_LIGHTMAP
	ambient_light *= sky_visibility;
	ground_share = pt_lit ? 0.0 : 1.0;
	if (!pt_lit && ground_bounce.a > 0.0) {
		ground_light = ground_radiance(ground_bounce.rgb, ground_sun, vertex, scene_data.directional_light_count, bool(scene_data.flags & SCENE_DATA_FLAGS_USE_AMBIENT_CUBEMAP), scene_data.IBL_exposure_normalization * sky_light_clouds * scene_data.ambient_light_color_energy.a);
	}
#endif
#endif
#ifdef SIX_WAY_USED
	six_way_t = normalize(tangent);
	six_way_b = normalize(binormal);
	six_way_n = normalize(normal);
#ifndef USE_LIGHTMAP
	if (bool(scene_data.flags & SCENE_DATA_FLAGS_USE_AMBIENT_LIGHT)) {
		ambient_light = six_way_ambient(scene_data.ambient_light_color_energy.rgb, bool(scene_data.flags & SCENE_DATA_FLAGS_USE_AMBIENT_CUBEMAP), REFLECTION_MULTIPLIER * scene_data.IBL_exposure_normalization * sky_light_clouds * scene_data.ambient_light_color_energy.a, scene_data.ambient_color_sky_mix);
	}
#endif // !USE_LIGHTMAP
#endif // SIX_WAY_USED

#ifdef LIGHT_CLEARCOAT_USED
	vec3 cc_specular_light = vec3(0.0);
	vec3 cc_ref_vec = vec3(0.0);

	if (bool(scene_data.flags & SCENE_DATA_FLAGS_USE_REFLECTION_CUBEMAP)) {
		cc_ref_vec = reflect(-view, geo_normal);
		cc_ref_vec = mix(cc_ref_vec, geo_normal, mix(0.001, 0.1, clearcoat_roughness));

		vec3 cc_radiance_ref_vec = scene_data.radiance_inverse_xform * cc_ref_vec;
		float roughness_lod = sqrt(mix(0.001, 0.1, clearcoat_roughness)) * MAX_ROUGHNESS_LOD;
#ifdef USE_RADIANCE_OCTMAP_ARRAY

		float lod, blend;
		blend = modf(roughness_lod, lod);

		float ref_lod = vec3_to_oct_lod(dFdx(cc_radiance_ref_vec), dFdy(cc_radiance_ref_vec), scene_data_block.data.radiance_pixel_size);
		vec2 ref_uv = vec3_to_oct_with_border(cc_radiance_ref_vec, vec2(scene_data_block.data.radiance_border_size, 1.0 - scene_data_block.data.radiance_border_size * 2.0));
		vec3 clearcoat_sample_a = textureLod(sampler2DArray(radiance_octmap, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP), vec3(ref_uv, lod), ref_lod).rgb;
		vec3 clearcoat_sample_b = textureLod(sampler2DArray(radiance_octmap, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP), vec3(ref_uv, lod + 1), ref_lod).rgb;
		vec3 clearcoat_light = mix(clearcoat_sample_a, clearcoat_sample_b, blend);

#else
		vec2 ref_uv = vec3_to_oct_with_border(cc_radiance_ref_vec, vec2(scene_data_block.data.radiance_border_size, 1.0 - scene_data_block.data.radiance_border_size * 2.0));
		vec3 clearcoat_light = textureLod(sampler2D(radiance_octmap, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP), ref_uv, roughness_lod).rgb;

#endif //USE_RADIANCE_OCTMAP_ARRAY
		cc_specular_light += clearcoat_light * scene_data.IBL_exposure_normalization * sky_light_clouds * scene_data.ambient_light_color_energy.a;
	}
#endif // LIGHT_CLEARCOAT_USED
#endif // !AMBIENT_LIGHT_DISABLED
#endif //!defined(MODE_RENDER_DEPTH) && !defined(MODE_UNSHADED)

	//radiance

/// GI ///
#if !defined(MODE_RENDER_DEPTH) && !defined(MODE_UNSHADED)
#ifndef AMBIENT_LIGHT_DISABLED
#ifdef USE_LIGHTMAP

	//lightmap
	if (bool(instances.data[instance_index].flags & INSTANCE_FLAGS_USE_LIGHTMAP_CAPTURE)) { //has lightmap capture
#ifdef GROUND_BOUNCE_USED
		ground_share = 0.0;
#endif
		uint index = instances.data[instance_index].gi_offset;

		// The world normal.
		vec3 wnormal = mat3(inv_view_matrix) * indirect_normal;

		// The SH coefficients used for evaluating diffuse data from SH probes.
		const float c[5] = float[](
				0.886227, // l0 				sqrt(1.0/(4.0*PI)) 	* PI
				1.023327, // l1 				sqrt(3.0/(4.0*PI)) 	* PI*2.0/3.0
				0.858086, // l2n2, l2n1, l2p1	sqrt(15.0/(4.0*PI)) * PI*1.0/4.0
				0.247708, // l20 				sqrt(5.0/(16.0*PI)) * PI*1.0/4.0
				0.429043 // l2p2 				sqrt(15.0/(16.0*PI))* PI*1.0/4.0
		);

		ambient_light += (c[0] * lightmap_captures.data[index].sh[0].rgb +
								 c[1] * lightmap_captures.data[index].sh[1].rgb * wnormal.y +
								 c[1] * lightmap_captures.data[index].sh[2].rgb * wnormal.z +
								 c[1] * lightmap_captures.data[index].sh[3].rgb * wnormal.x +
								 c[2] * lightmap_captures.data[index].sh[4].rgb * wnormal.x * wnormal.y +
								 c[2] * lightmap_captures.data[index].sh[5].rgb * wnormal.y * wnormal.z +
								 c[3] * lightmap_captures.data[index].sh[6].rgb * (3.0 * wnormal.z * wnormal.z - 1.0) +
								 c[2] * lightmap_captures.data[index].sh[7].rgb * wnormal.x * wnormal.z +
								 c[4] * lightmap_captures.data[index].sh[8].rgb * (wnormal.x * wnormal.x - wnormal.y * wnormal.y)) *
				scene_data.IBL_exposure_normalization;

	} else if (bool(instances.data[instance_index].flags & INSTANCE_FLAGS_USE_LIGHTMAP)) { // has actual lightmap
		bool uses_sh = bool(instances.data[instance_index].flags & INSTANCE_FLAGS_USE_SH_LIGHTMAP);
		uint ofs = instances.data[instance_index].gi_offset & 0xFFFF;
		uint slice = instances.data[instance_index].gi_offset >> 16;
		vec3 uvw;
		uvw.xy = uv2 * instances.data[instance_index].lightmap_uv_scale.zw + instances.data[instance_index].lightmap_uv_scale.xy;
		uvw.z = float(slice);

		if (uses_sh) {
			uvw.z *= 4.0; //SH textures use 4 times more data
			vec3 lm_light_l0;
			vec3 lm_light_l1n1;
			vec3 lm_light_l1_0;
			vec3 lm_light_l1p1;

			if (sc_use_lightmap_bicubic_filter()) {
				lm_light_l0 = textureArray_bicubic(lightmap_textures[ofs], uvw + vec3(0.0, 0.0, 0.0), lightmaps.data[ofs].light_texture_size).rgb;
				lm_light_l1n1 = (textureArray_bicubic(lightmap_textures[ofs], uvw + vec3(0.0, 0.0, 1.0), lightmaps.data[ofs].light_texture_size).rgb - vec3(0.5)) * 2.0;
				lm_light_l1_0 = (textureArray_bicubic(lightmap_textures[ofs], uvw + vec3(0.0, 0.0, 2.0), lightmaps.data[ofs].light_texture_size).rgb - vec3(0.5)) * 2.0;
				lm_light_l1p1 = (textureArray_bicubic(lightmap_textures[ofs], uvw + vec3(0.0, 0.0, 3.0), lightmaps.data[ofs].light_texture_size).rgb - vec3(0.5)) * 2.0;
			} else {
				lm_light_l0 = textureLod(sampler2DArray(lightmap_textures[ofs], SAMPLER_LINEAR_CLAMP), uvw + vec3(0.0, 0.0, 0.0), 0.0).rgb;
				lm_light_l1n1 = (textureLod(sampler2DArray(lightmap_textures[ofs], SAMPLER_LINEAR_CLAMP), uvw + vec3(0.0, 0.0, 1.0), 0.0).rgb - vec3(0.5)) * 2.0;
				lm_light_l1_0 = (textureLod(sampler2DArray(lightmap_textures[ofs], SAMPLER_LINEAR_CLAMP), uvw + vec3(0.0, 0.0, 2.0), 0.0).rgb - vec3(0.5)) * 2.0;
				lm_light_l1p1 = (textureLod(sampler2DArray(lightmap_textures[ofs], SAMPLER_LINEAR_CLAMP), uvw + vec3(0.0, 0.0, 3.0), 0.0).rgb - vec3(0.5)) * 2.0;
			}

			vec3 n = normalize(lightmaps.data[ofs].normal_xform * indirect_normal);
			float en = lightmaps.data[ofs].exposure_normalization;

			ambient_light += lm_light_l0 * en;
			ambient_light += lm_light_l1n1 * n.y * (lm_light_l0 * en * 4.0);
			ambient_light += lm_light_l1_0 * n.z * (lm_light_l0 * en * 4.0);
			ambient_light += lm_light_l1p1 * n.x * (lm_light_l0 * en * 4.0);

		} else {
			if (sc_use_lightmap_bicubic_filter()) {
				ambient_light += textureArray_bicubic(lightmap_textures[ofs], uvw, lightmaps.data[ofs].light_texture_size).rgb * lightmaps.data[ofs].exposure_normalization;
			} else {
				ambient_light += textureLod(sampler2DArray(lightmap_textures[ofs], SAMPLER_LINEAR_CLAMP), uvw, 0.0).rgb * lightmaps.data[ofs].exposure_normalization;
			}
		}
	}
#else

	if (sc_use_forward_gi() && bool(instances.data[instance_index].flags & INSTANCE_FLAGS_USE_SDFGI)) { //has lightmap capture
#ifdef GROUND_BOUNCE_USED
		ground_share = 0.0;
#endif

		//make vertex orientation the world one, but still align to camera
		vec3 cam_pos = mat3(inv_view_matrix) * vertex;
		vec3 cam_normal = mat3(inv_view_matrix) * indirect_normal;
		vec3 cam_reflection = mat3(inv_view_matrix) * reflect(-view, indirect_normal);

		//apply y-mult
		cam_pos.y *= sdfgi.y_mult;
		cam_normal.y *= sdfgi.y_mult;
		cam_normal = normalize(cam_normal);
		cam_reflection.y *= sdfgi.y_mult;
		cam_normal = normalize(cam_normal);
		cam_reflection = normalize(cam_reflection);

		vec4 light_accum = vec4(0.0);
		float weight_accum = 0.0;

		vec4 light_blend_accum = vec4(0.0);
		float weight_blend_accum = 0.0;

		float blend = -1.0;

		// helper constants, compute once

		uint cascade = 0xFFFFFFFF;
		vec3 cascade_pos;
		vec3 cascade_normal;

		for (uint i = 0; i < sdfgi.max_cascades; i++) {
			cascade_pos = (cam_pos - sdfgi.cascades[i].position) * sdfgi.cascades[i].to_probe;

			if (any(lessThan(cascade_pos, vec3(0.0))) || any(greaterThanEqual(cascade_pos, sdfgi.cascade_probe_size))) {
				continue; //skip cascade
			}

			cascade = i;
			break;
		}

		if (cascade < SDFGI_MAX_CASCADES) {
			bool use_specular = true;
			float blend;
			vec3 diffuse, specular;
			sdfgi_process(cascade, cascade_pos, cam_pos, cam_normal, cam_reflection, use_specular, roughness, diffuse, specular, blend);

			if (blend > 0.0) {
				//blend
				if (cascade == sdfgi.max_cascades - 1) {
					diffuse = mix(diffuse, ambient_light, blend);
#ifdef GROUND_BOUNCE_USED
					ground_share = blend;
#endif
					if (use_specular) {
						indirect_specular_light = mix(specular, indirect_specular_light, blend);
					}
				} else {
					vec3 diffuse2, specular2;
					float blend2;
					cascade_pos = (cam_pos - sdfgi.cascades[cascade + 1].position) * sdfgi.cascades[cascade + 1].to_probe;
					sdfgi_process(cascade + 1, cascade_pos, cam_pos, cam_normal, cam_reflection, use_specular, roughness, diffuse2, specular2, blend2);
					diffuse = mix(diffuse, diffuse2, blend);
					if (use_specular) {
						specular = mix(specular, specular2, blend);
					}
				}
			}

			ambient_light = diffuse;
			if (use_specular) {
				indirect_specular_light = specular;
			}
		}
	}

	if (sc_use_forward_gi() && bool(instances.data[instance_index].flags & INSTANCE_FLAGS_USE_VOXEL_GI)) { // process voxel_gi_instances
#ifdef GROUND_BOUNCE_USED
		ground_share = 0.0;
#endif
		uint index1 = instances.data[instance_index].gi_offset & 0xFFFF;
		// Make vertex orientation the world one, but still align to camera.
		vec3 cam_pos = mat3(inv_view_matrix) * vertex;
		vec3 cam_normal = mat3(inv_view_matrix) * indirect_normal;
		vec3 ref_vec = mat3(inv_view_matrix) * normalize(reflect(-view, indirect_normal));

		//find arbitrary tangent and bitangent, then build a matrix
		vec3 v0 = abs(cam_normal.z) < 0.999 ? vec3(0.0, 0.0, 1.0) : vec3(0.0, 1.0, 0.0);
		vec3 tangent = normalize(cross(v0, cam_normal));
		vec3 bitangent = normalize(cross(tangent, cam_normal));
		mat3 normal_mat = mat3(tangent, bitangent, cam_normal);

		vec4 amb_accum = vec4(0.0);
		vec4 spec_accum = vec4(0.0);
		voxel_gi_compute(index1, cam_pos, cam_normal, ref_vec, normal_mat, roughness * roughness, ambient_light, indirect_specular_light, spec_accum, amb_accum);

		uint index2 = instances.data[instance_index].gi_offset >> 16;

		if (index2 != 0xFFFF) {
			voxel_gi_compute(index2, cam_pos, cam_normal, ref_vec, normal_mat, roughness * roughness, ambient_light, indirect_specular_light, spec_accum, amb_accum);
		}

		if (amb_accum.a > 0.0) {
			amb_accum.rgb /= amb_accum.a;
		}

		if (spec_accum.a > 0.0) {
			spec_accum.rgb /= spec_accum.a;
		}

		indirect_specular_light = spec_accum.rgb;
		ambient_light = amb_accum.rgb;
	}

	if (!sc_use_forward_gi() && bool(instances.data[instance_index].flags & INSTANCE_FLAGS_USE_GI_BUFFERS)) { //use GI buffers

		vec2 coord;

		if (implementation_data.gi_upscale_for_msaa) {
			vec2 base_coord = screen_uv;
			vec2 closest_coord = base_coord;
#ifdef USE_MULTIVIEW
			float closest_ang = dot(indirect_normal, normalize(textureLod(sampler2DArray(normal_roughness_buffer, SAMPLER_LINEAR_CLAMP), vec3(base_coord, ViewIndex), 0.0).xyz * 2.0 - 1.0));
#else // USE_MULTIVIEW
			float closest_ang = dot(indirect_normal, normalize(textureLod(sampler2D(normal_roughness_buffer, SAMPLER_LINEAR_CLAMP), base_coord, 0.0).xyz * 2.0 - 1.0));
#endif // USE_MULTIVIEW

			for (int i = 0; i < 4; i++) {
				const vec2 neighbors[4] = vec2[](vec2(-1, 0), vec2(1, 0), vec2(0, -1), vec2(0, 1));
				vec2 neighbour_coord = base_coord + neighbors[i] * scene_data.screen_pixel_size;
#ifdef USE_MULTIVIEW
				float neighbour_ang = dot(indirect_normal, normalize(textureLod(sampler2DArray(normal_roughness_buffer, SAMPLER_LINEAR_CLAMP), vec3(neighbour_coord, ViewIndex), 0.0).xyz * 2.0 - 1.0));
#else // USE_MULTIVIEW
				float neighbour_ang = dot(indirect_normal, normalize(textureLod(sampler2D(normal_roughness_buffer, SAMPLER_LINEAR_CLAMP), neighbour_coord, 0.0).xyz * 2.0 - 1.0));
#endif // USE_MULTIVIEW
				if (neighbour_ang > closest_ang) {
					closest_ang = neighbour_ang;
					closest_coord = neighbour_coord;
				}
			}

			coord = closest_coord;

		} else {
			coord = screen_uv;
		}

#ifdef USE_MULTIVIEW
		vec4 buffer_ambient = textureLod(sampler2DArray(ambient_buffer, SAMPLER_LINEAR_CLAMP), vec3(coord, ViewIndex), 0.0);
		vec4 buffer_reflection = textureLod(sampler2DArray(reflection_buffer, SAMPLER_LINEAR_CLAMP), vec3(coord, ViewIndex), 0.0);
#else // USE_MULTIVIEW
		vec4 buffer_ambient = textureLod(sampler2D(ambient_buffer, SAMPLER_LINEAR_CLAMP), multiview_uv(coord), 0.0); // dynamic resolution: the drawn part's UV
		vec4 buffer_reflection = textureLod(sampler2D(reflection_buffer, SAMPLER_LINEAR_CLAMP), multiview_uv(coord), 0.0);
#endif // USE_MULTIVIEW

		ambient_light = mix(ambient_light, buffer_ambient.rgb, buffer_ambient.a);
#ifdef GROUND_BOUNCE_USED
		ground_share *= 1.0 - buffer_ambient.a;
		// The specular occlusion below goes by the ambient light, now the gathered one: what is still the sky's
		// reflection is hidden here as its light is.
		indirect_specular_light *= mix(1.0, sky_visibility, buffer_ambient.a);
#endif
		indirect_specular_light = mix(indirect_specular_light, buffer_reflection.rgb, buffer_reflection.a);
		traced_reflection = bool(implementation_data.ss_effects_flags & SCREEN_SPACE_EFFECTS_FLAGS_RAYTRACED_GI) && buffer_reflection.a > 0.5;
	}
#endif // !USE_LIGHTMAP

	if (bool(implementation_data.ss_effects_flags & SCREEN_SPACE_EFFECTS_FLAGS_USE_SSAO)) {
#ifdef USE_MULTIVIEW
		float ssao = texture(sampler2DArray(ao_buffer, SAMPLER_LINEAR_CLAMP), vec3(buffer_uv, ViewIndex)).r;
#else
		float ssao = texture(sampler2D(ao_buffer, SAMPLER_LINEAR_CLAMP), buffer_uv).r;
#endif
#ifdef GROUND_BOUNCE_USED
		ground_ao = ssao;
		// Of the hidden sky and what hides it nearby, the darker one, not both: the ambient light has the first already.
		ssao = min(ssao / max(mix(1.0, sky_visibility, ground_share), 1e-3), 1.0);
#endif
		ao = min(ao, ssao);
		ao_light_affect = mix(ao_light_affect, max(ao_light_affect, implementation_data.ssao_light_affect), implementation_data.ssao_ao_affect);
	}

	{ // process reflections

		vec4 reflection_accum = vec4(0.0, 0.0, 0.0, 0.0);
		vec4 ambient_accum = vec4(0.0, 0.0, 0.0, 0.0);
#ifdef LIGHT_CLEARCOAT_USED
		vec4 cc_reflection_accum = vec4(0.0, 0.0, 0.0, 0.0);
#endif

		uint cluster_reflection_offset = cluster_offset + implementation_data.cluster_type_size * 4;

		uint item_min;
		uint item_max;
		uint item_from;
		uint item_to;

		cluster_get_item_range(cluster_reflection_offset + implementation_data.max_cluster_element_count_div_32 + cluster_z, item_min, item_max, item_from, item_to);

		item_from = subgroupBroadcastFirst(subgroupMin(item_from));
		item_to = subgroupBroadcastFirst(subgroupMax(item_to));

#ifdef LIGHT_ANISOTROPY_USED
		// https://google.github.io/filament/Filament.html#lighting/imagebasedlights/anisotropy
		vec3 anisotropic_direction = anisotropy >= 0.0 ? binormal : tangent;
		vec3 anisotropic_tangent = cross(anisotropic_direction, view);
		vec3 anisotropic_normal = cross(anisotropic_tangent, anisotropic_direction);
		vec3 bent_normal = normalize(mix(normal, anisotropic_normal, abs(anisotropy) * clamp(5.0 * roughness, 0.0, 1.0)));
#else
		vec3 bent_normal = normal;
#endif
		vec3 ref_vec = normalize(reflect(-view, bent_normal));
		// Interpolate between mirror and rough reflection by using linear_roughness * linear_roughness.
		ref_vec = mix(ref_vec, bent_normal, roughness * roughness * roughness * roughness);

		for (uint i = item_from; i < item_to; i++) {
			uint mask = cluster_buffer.data[cluster_reflection_offset + i];
			mask &= cluster_get_range_clip_mask(i, item_min, item_max);

			uint merged_mask = subgroupBroadcastFirst(subgroupOr(mask));
			while (merged_mask != 0) {
				uint bit = findMSB(merged_mask);
				merged_mask &= ~(1u << bit);

				if (((1u << bit) & mask) == 0) { //do not process if not originally here
					continue;
				}

				uint reflection_index = 32 * i + bit;

				if (!bool(reflections.data[reflection_index].mask & instances.data[instance_index].layer_mask)) {
					continue; //not masked
				}

#ifndef LIGHT_CLEARCOAT_USED
				if (reflection_accum.a >= 1.0 && ambient_accum.a >= 1.0) {
					break;
				}
#else
				if (reflection_accum.a >= 1.0 && cc_reflection_accum.a >= 1.0 && ambient_accum.a >= 1.0) {
					break;
				}
#endif // LIGHT_CLEARCOAT_USED

				reflection_process(reflection_index, vertex, ref_vec, normal, roughness, ambient_light,
#ifdef LIGHT_CLEARCOAT_USED
						cc_ref_vec, mix(0.001, 0.1, clearcoat_roughness), cc_reflection_accum,
#endif
						ambient_accum, reflection_accum);
			}
		}

		if (ambient_accum.a < 1.0) {
			ambient_accum.rgb = ambient_light * (1.0 - ambient_accum.a) + ambient_accum.rgb;
		}

		if (reflection_accum.a < 1.0) {
			reflection_accum.rgb = indirect_specular_light * (1.0 - reflection_accum.a) + reflection_accum.rgb;
		}

#ifdef LIGHT_CLEARCOAT_USED
		if (cc_reflection_accum.a < 1.0) {
			cc_reflection_accum.rgb = cc_specular_light * (1.0 - cc_reflection_accum.a) + cc_reflection_accum.rgb;
		}
#endif

		if (reflection_accum.a > 0.0) {
			indirect_specular_light = reflection_accum.rgb;
		}

#ifdef LIGHT_CLEARCOAT_USED
		if (cc_reflection_accum.a > 0.0) {
			cc_specular_light = cc_reflection_accum.rgb;
		}
#endif

#if !defined(USE_LIGHTMAP)
		if (ambient_accum.a > 0.0) {
			ambient_light = ambient_accum.rgb;
#ifdef GROUND_BOUNCE_USED
			ground_share *= max(1.0 - ambient_accum.a, 0.0); // a probe holds the ground
#endif
		}
#endif
	}

#ifndef AMBIENT_LIGHT_DISABLED
	if (!pt_lit) {
		// Gas nearby: the light it scatters onto the surface, and the sky it hides (the path tracer has both).
		vec3 up = vec3(scene_data.view_matrix[0].y, scene_data.view_matrix[1].y, scene_data.view_matrix[2].y);
		ambient_light = gas_glow(vertex, normal, scene_data.directional_light_count, ambient_light, albedo, up);
	}
#endif

	if (pt_lit) {
		ambient_light = pt_ambient;
		indirect_specular_light = pt_ambient;
	}

	//finalize ambient light here
	{
		ambient_light *= ao;
#ifndef SPECULAR_OCCLUSION_DISABLED
#ifdef BENT_NORMAL_MAP_USED
		// Apply cone to cone intersection with cosine weighted assumption:
		// https://blog.selfshadow.com/publications/s2016-shading-course/activision/s2016_pbs_activision_occlusion.pdf
		float cos_a_v = sqrt(1.0 - ao);
		float limited_roughness = max(roughness, 0.01); // Avoid artifacts at really low roughness.
		float cos_a_s = exp2((-log(10.0) / log(2.0)) * limited_roughness * limited_roughness);
		float cos_b = dot(bent_normal_vector, reflect(-view, normal));

		// Intersection between the spherical caps of the visibility and specular cone.
		// Based on Christopher Oat and Pedro V. Sander's "Ambient aperture lighting":
		// https://advances.realtimerendering.com/s2006/Chapter8-Ambient_Aperture_Lighting.pdf
		float r1 = acos(cos_a_v);
		float r2 = acos(cos_a_s);
		float d = acos(cos_b);
		float area = 0.0;

		if (d <= max(r1, r2) - min(r1, r2)) {
			// One cap is enclosed in the other.
			area = M_TAU - M_TAU * max(cos_a_v, cos_a_s);
		} else if (d >= r1 + r2) {
			// No intersection.
			area = 0.0;
		} else {
			float delta = abs(r1 - r2);
			float x = 1.0 - clamp((d - delta) / (r1 + r2 - delta), 0.0, 1.0);
			area = smoothstep(0.0, 1.0, x);
			area *= M_TAU - M_TAU * max(cos_a_v, cos_a_s);
		}

		float specular_occlusion = area / (M_TAU * (1.0 - cos_a_s));
		indirect_specular_light *= specular_occlusion;
#else // BENT_NORMAL_MAP_USED
		float specular_occlusion = (ambient_light.r * 0.3 + ambient_light.g * 0.59 + ambient_light.b * 0.11) * 2.0; // Luminance of ambient light.
		specular_occlusion = min(specular_occlusion * 4.0, 1.0); // This multiplication preserves speculars on bright areas.

		float reflective_f = (1.0 - roughness) * metallic;
		// 10.0 is a magic number, it gives the intended effect in most scenarios.
		// Low enough for occlusion, high enough for reaction to lights and shadows.
		specular_occlusion = max(min(reflective_f * specular_occlusion * 10.0, 1.0), specular_occlusion);
		if (traced_reflection) {
			// Light the gather's rays brought is what reaches the surface: dimming it again by how dark the surface is
			// halved the reflections under blocks. The material's own occlusion, finer than any ray, still hides it
			// (Lagarde and de Rousiers, "Moving Frostbite to Physically Based Rendering 3.0", 2014, listing 26).
			float n_dot_v = clamp(dot(normal, view), 0.0, 1.0);
			specular_occlusion = clamp(pow(n_dot_v + ao, exp2(-16.0 * roughness - 1.0)) - 1.0 + ao, 0.0, 1.0);
		}
		indirect_specular_light *= specular_occlusion;
#endif // BENT_NORMAL_MAP_USED
#endif // SPECULAR_OCCLUSION_DISABLED
#ifdef GROUND_BOUNCE_USED
		// After the specular occlusion, which takes little ambient light for little sky to reflect: the ground's light
		// must not bring the sky's reflection back where the ground hides it. The ground reflects there instead.
		if (ground_share > 0.0 && ground_bounce.a > 0.0) {
			vec3 ground_up = vec3(scene_data.view_matrix[0].y, scene_data.view_matrix[1].y, scene_data.view_matrix[2].y);
			ambient_light += ground_light * (ground_bounce.a * ground_share * ground_ao);
			indirect_specular_light = mix(indirect_specular_light, ground_light * ground_ao, ground_share * ground_reflection_share(dot(ground_up, reflect(-view, normal)), roughness, ground_bounce.a));
		}
#endif
		ambient_light *= albedo.rgb;

		if (bool(implementation_data.ss_effects_flags & SCREEN_SPACE_EFFECTS_FLAGS_USE_SSIL)) {
#ifdef USE_MULTIVIEW
			vec4 ssil = textureLod(sampler2DArray(ssil_buffer, SAMPLER_LINEAR_CLAMP), vec3(buffer_uv, ViewIndex), 0.0);
#else
			vec4 ssil = textureLod(sampler2D(ssil_buffer, SAMPLER_LINEAR_CLAMP), buffer_uv, 0.0);
#endif // USE_MULTIVIEW
			ambient_light *= 1.0 - ssil.a;
			ambient_light += ssil.rgb * albedo.rgb;
		}

		//process ssr
		if (bool(implementation_data.ss_effects_flags & SCREEN_SPACE_EFFECTS_FLAGS_USE_SSR)) {
			bool resolve_ssr = bool(implementation_data.ss_effects_flags & SCREEN_SPACE_EFFECTS_FLAGS_RESOLVE_SSR);

			float ssr_mip_level = 0.0;
			if (resolve_ssr) {
#ifdef USE_MULTIVIEW
				ssr_mip_level = textureLod(sampler2DArray(ssr_mip_level_buffer, SAMPLER_NEAREST_CLAMP), vec3(buffer_uv, ViewIndex), 0.0).x;
#else
				ssr_mip_level = textureLod(sampler2D(ssr_mip_level_buffer, SAMPLER_NEAREST_CLAMP), buffer_uv, 0.0).x;
#endif // USE_MULTIVIEW

				ssr_mip_level *= 14.0;
			}

#ifdef USE_MULTIVIEW
			vec4 ssr = textureLod(sampler2DArray(ssr_buffer, SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP), vec3(buffer_uv, ViewIndex), ssr_mip_level);
#else
			vec4 ssr = textureLod(sampler2D(ssr_buffer, SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP), buffer_uv, ssr_mip_level);
#endif // USE_MULTIVIEW

			if (resolve_ssr) {
				const vec3 rec709_luminance_weights = vec3(0.2126, 0.7152, 0.0722);
				ssr.rgb /= 1.0 - dot(ssr.rgb, rec709_luminance_weights);
			}

			// Apply fade when approaching 0.7 roughness to smoothen the harsh cutoff in the main SSR trace pass.
			ssr *= smoothstep(0.0, 1.0, 1.0 - clamp((roughness - 0.6) / (0.7 - 0.6), 0.0, 1.0));

			// Alpha is premultiplied.
			indirect_specular_light = indirect_specular_light * (1.0 - ssr.a) + ssr.rgb;
		}
	}
#endif // AMBIENT_LIGHT_DISABLED

	// convert ao to direct light ao
	ao = mix(1.0, ao, ao_light_affect);

	//this saves some VGPRs
	vec3 f0 = F0(metallic, specular, albedo);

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
		indirect_specular_light *= specular * metallic * albedo * 2.0;
#else
		// Base Layer
		float NdotV = clamp(dot(normal, view), 0.0001, 1.0);
		vec2 envBRDF = prefiltered_dfg(roughness, NdotV).xy;
		// Multiscattering
		energy_compensation = get_energy_compensation(f0, envBRDF.y);

		// cheap luminance approximation
		float f90 = clamp(50.0 * f0.g, metallic, 1.0);
		indirect_specular_light *= energy_compensation * ((f90 - f0) * envBRDF.x + f0 * envBRDF.y);

#ifdef LIGHT_CLEARCOAT_USED
		float geo_NdotV = max(dot(geo_normal, view), 0.0001); // We want to use geometric normal, not normal_map
		// The clearcoat layer assumes an IOR of 1.5 (4% reflectance).
		// Attenuate underlying diffuse/specular by clearcoat fresnel (ONLY fresnel, hence we don't just invert the BRDF below).
		float NdotV5 = SchlickFresnel(geo_NdotV);
		float F = mix(0.04, 1.0, NdotV5) * clearcoat;
		float cc_attenuation = 1.0 - F;

		ambient_light *= cc_attenuation;
		indirect_specular_light *= cc_attenuation;

		// Clearcoat Layer
		// We don't need DFG for clearcoat, so we can use the fresnel directly.
		indirect_specular_light += cc_specular_light * F;
#endif

#endif // DIFFUSE_TOON
	}

#endif // !AMBIENT_LIGHT_DISABLED
#endif //GI !defined(MODE_RENDER_DEPTH) && !defined(MODE_UNSHADED)

// LIGHTING
#if !defined(MODE_RENDER_DEPTH) && !defined(MODE_UNSHADED)

#ifdef USE_VERTEX_LIGHTING
	diffuse_light += diffuse_light_interp.rgb;
	direct_specular_light += specular_light_interp.rgb * f0;
#endif

	{ // Directional light.

		// Do shadow and lighting in two passes to reduce register pressure.
#ifndef SHADOWS_DISABLED
		uint shadow0 = 0;
		uint shadow1 = 0;

		float shadowmask = 1.0;

#ifdef USE_LIGHTMAP
		uint shadowmask_mode = LIGHTMAP_SHADOWMASK_MODE_NONE;

		if (bool(instances.data[instance_index].flags & INSTANCE_FLAGS_USE_LIGHTMAP)) {
			const uint ofs = instances.data[instance_index].gi_offset & 0xFFFF;
			shadowmask_mode = lightmaps.data[ofs].flags;

			if (shadowmask_mode != LIGHTMAP_SHADOWMASK_MODE_NONE) {
				const uint slice = instances.data[instance_index].gi_offset >> 16;
				const vec2 scaled_uv = uv2 * instances.data[instance_index].lightmap_uv_scale.zw + instances.data[instance_index].lightmap_uv_scale.xy;
				const vec3 uvw = vec3(scaled_uv, float(slice));

				if (sc_use_lightmap_bicubic_filter()) {
					shadowmask = textureArray_bicubic(lightmap_textures[MAX_LIGHTMAP_TEXTURES + ofs], uvw, lightmaps.data[ofs].light_texture_size).x;
				} else {
					shadowmask = textureLod(sampler2DArray(lightmap_textures[MAX_LIGHTMAP_TEXTURES + ofs], SAMPLER_LINEAR_CLAMP), uvw, 0.0).x;
				}
			}
		}

		if (shadowmask_mode != LIGHTMAP_SHADOWMASK_MODE_ONLY) {
#endif // USE_LIGHTMAP

#ifdef USE_VERTEX_LIGHTING
			// Only process the first light's shadow for vertex lighting.
			for (uint i = 0; i < 1; i++) {
#else
		for (uint i = 0; i < 8; i++) {
			if (i >= scene_data.directional_light_count || pt_lit) {
				break;
			}
#endif

				if (!bool(directional_lights.data[i].mask & instances.data[instance_index].layer_mask)) {
					continue; //not masked
				}

				if (directional_lights.data[i].bake_mode == LIGHT_BAKE_STATIC && bool(instances.data[instance_index].flags & INSTANCE_FLAGS_USE_LIGHTMAP)) {
					continue; // Statically baked light and object uses lightmap, skip
				}

				float shadow = 1.0;

				if (directional_lights.data[i].shadow_opacity > 0.001) {
					float depth_z = -vertex.z;
					vec3 light_dir = directional_lights.data[i].direction;
					vec3 base_normal_bias = geo_normal * (1.0 - max(0.0, dot(light_dir, -geo_normal)));

#define BIAS_FUNC(m_var, m_idx) \
	m_var.xyz += light_dir * (directional_lights.data[i].shadow_bias[m_idx] + directional_shadow_offset); \
	vec3 normal_bias = base_normal_bias * directional_lights.data[i].shadow_normal_bias[m_idx]; \
	normal_bias -= light_dir * dot(light_dir, normal_bias); \
	m_var.xyz += normal_bias;

					//version with soft shadows, more expensive
					if (sc_use_directional_soft_shadows() && directional_lights.data[i].softshadow_angle > 0) {
						uint blend_count = 0;
						const uint blend_max = (directional_lights.data[i].blend_splits & 1u) != 0u ? 2 : 1;
						const float tex_tan = directional_lights.data[i].softshadow_angle * directional_lights.data[i].soft_shadow_scale;

						if (depth_z < directional_lights.data[i].shadow_split_offsets.x) {
							vec4 v = vec4(vertex, 1.0);

							BIAS_FUNC(v, 0)

							vec4 pssm_coord = (directional_lights.data[i].shadow_matrix1 * v);
							pssm_coord /= pssm_coord.w;

							// How far the edge of the sun's disc moves across the map over its whole depth.
							vec2 tex_scale = directional_lights.data[i].uv_scale1 * (directional_lights.data[i].shadow_z_range.x * directional_lights.data[i].softshadow_angle);
							shadow = sample_directional_soft_shadow(directional_shadow_atlas, pssm_coord.xyz, tex_scale * directional_lights.data[i].soft_shadow_scale, directional_lights.data[i].shadow_soft_reach.x / directional_lights.data[i].shadow_z_range.x, tex_tan, scene_data.taa_frame_count);
							blend_count++;
						}

						if (blend_count < blend_max && depth_z < directional_lights.data[i].shadow_split_offsets.y) {
							vec4 v = vec4(vertex, 1.0);

							BIAS_FUNC(v, 1)

							vec4 pssm_coord = (directional_lights.data[i].shadow_matrix2 * v);
							pssm_coord /= pssm_coord.w;

							// How far the edge of the sun's disc moves across the map over its whole depth.
							vec2 tex_scale = directional_lights.data[i].uv_scale2 * (directional_lights.data[i].shadow_z_range.y * directional_lights.data[i].softshadow_angle);
							float s = sample_directional_soft_shadow(directional_shadow_atlas, pssm_coord.xyz, tex_scale * directional_lights.data[i].soft_shadow_scale, directional_lights.data[i].shadow_soft_reach.y / directional_lights.data[i].shadow_z_range.y, tex_tan, scene_data.taa_frame_count);

							if (blend_count == 0) {
								shadow = s;
							} else {
								//blend
								float blend = smoothstep(0.0, directional_lights.data[i].shadow_split_offsets.x, depth_z);
								shadow = mix(shadow, s, blend);
							}

							blend_count++;
						}

						if (blend_count < blend_max && depth_z < directional_lights.data[i].shadow_split_offsets.z) {
							vec4 v = vec4(vertex, 1.0);

							BIAS_FUNC(v, 2)

							vec4 pssm_coord = (directional_lights.data[i].shadow_matrix3 * v);
							pssm_coord /= pssm_coord.w;

							// How far the edge of the sun's disc moves across the map over its whole depth.
							vec2 tex_scale = directional_lights.data[i].uv_scale3 * (directional_lights.data[i].shadow_z_range.z * directional_lights.data[i].softshadow_angle);
							float s = sample_directional_soft_shadow(directional_shadow_atlas, pssm_coord.xyz, tex_scale * directional_lights.data[i].soft_shadow_scale, directional_lights.data[i].shadow_soft_reach.z / directional_lights.data[i].shadow_z_range.z, tex_tan, scene_data.taa_frame_count);

							if (blend_count == 0) {
								shadow = s;
							} else {
								//blend
								float blend = smoothstep(directional_lights.data[i].shadow_split_offsets.x, directional_lights.data[i].shadow_split_offsets.y, depth_z);
								shadow = mix(shadow, s, blend);
							}

							blend_count++;
						}

						if (blend_count < blend_max) {
							vec4 v = vec4(vertex, 1.0);

							BIAS_FUNC(v, 3)

							vec4 pssm_coord = (directional_lights.data[i].shadow_matrix4 * v);
							pssm_coord /= pssm_coord.w;

							// How far the edge of the sun's disc moves across the map over its whole depth.
							vec2 tex_scale = directional_lights.data[i].uv_scale4 * (directional_lights.data[i].shadow_z_range.w * directional_lights.data[i].softshadow_angle);
							float s = sample_directional_soft_shadow(directional_shadow_atlas, pssm_coord.xyz, tex_scale * directional_lights.data[i].soft_shadow_scale, directional_lights.data[i].shadow_soft_reach.w / directional_lights.data[i].shadow_z_range.w, tex_tan, scene_data.taa_frame_count);

							if (blend_count == 0) {
								shadow = s;
							} else {
								//blend
								float blend = smoothstep(directional_lights.data[i].shadow_split_offsets.y, directional_lights.data[i].shadow_split_offsets.z, depth_z);
								shadow = mix(shadow, s, blend);
							}
						}

					} else { //no soft shadows

						vec4 pssm_coord;
						float blur_factor;
						vec3 rp_plane;
						float rp_on = bool(scene_data.flags & SCENE_DATA_FLAGS_RECEIVER_PLANE_BIAS) ? 1.0 : 0.0;

						if (depth_z < directional_lights.data[i].shadow_split_offsets.x) {
							vec4 v = vec4(vertex, 1.0);

							BIAS_FUNC(v, 0)

							pssm_coord = (directional_lights.data[i].shadow_matrix1 * v);
							rp_plane = directional_receiver_plane(directional_lights.data[i].shadow_matrix1, vertex_ddx, vertex_ddy, scene_data.directional_shadow_pixel_size, light_dir);
							blur_factor = 1.0;
						} else if (depth_z < directional_lights.data[i].shadow_split_offsets.y) {
							vec4 v = vec4(vertex, 1.0);

							BIAS_FUNC(v, 1)

							pssm_coord = (directional_lights.data[i].shadow_matrix2 * v);
							rp_plane = directional_receiver_plane(directional_lights.data[i].shadow_matrix2, vertex_ddx, vertex_ddy, scene_data.directional_shadow_pixel_size, light_dir);
							// Adjust shadow blur with reference to the first split to reduce discrepancy between shadow splits.
							blur_factor = directional_lights.data[i].shadow_split_offsets.x / directional_lights.data[i].shadow_split_offsets.y;
						} else if (depth_z < directional_lights.data[i].shadow_split_offsets.z) {
							vec4 v = vec4(vertex, 1.0);

							BIAS_FUNC(v, 2)

							pssm_coord = (directional_lights.data[i].shadow_matrix3 * v);
							rp_plane = directional_receiver_plane(directional_lights.data[i].shadow_matrix3, vertex_ddx, vertex_ddy, scene_data.directional_shadow_pixel_size, light_dir);
							// Adjust shadow blur with reference to the first split to reduce discrepancy between shadow splits.
							blur_factor = directional_lights.data[i].shadow_split_offsets.x / directional_lights.data[i].shadow_split_offsets.z;
						} else {
							vec4 v = vec4(vertex, 1.0);

							BIAS_FUNC(v, 3)

							pssm_coord = (directional_lights.data[i].shadow_matrix4 * v);
							rp_plane = directional_receiver_plane(directional_lights.data[i].shadow_matrix4, vertex_ddx, vertex_ddy, scene_data.directional_shadow_pixel_size, light_dir);
							// Adjust shadow blur with reference to the first split to reduce discrepancy between shadow splits.
							blur_factor = directional_lights.data[i].shadow_split_offsets.x / directional_lights.data[i].shadow_split_offsets.w;
						}

						pssm_coord /= pssm_coord.w;

						shadow = sample_directional_pcf_shadow_rp(directional_shadow_atlas, scene_data.directional_shadow_pixel_size * directional_lights.data[i].soft_shadow_scale * (blur_factor + (1.0 - blur_factor) * float(directional_lights.data[i].blend_splits & 1u)), pssm_coord, scene_data.taa_frame_count, rp_plane * rp_on);

						if ((directional_lights.data[i].blend_splits & 1u) != 0u) {
							float pssm_blend;
							float blur_factor2;

							if (depth_z < directional_lights.data[i].shadow_split_offsets.x) {
								vec4 v = vec4(vertex, 1.0);
								BIAS_FUNC(v, 1)
								pssm_coord = (directional_lights.data[i].shadow_matrix2 * v);
								rp_plane = directional_receiver_plane(directional_lights.data[i].shadow_matrix2, vertex_ddx, vertex_ddy, scene_data.directional_shadow_pixel_size, light_dir);
								pssm_blend = smoothstep(directional_lights.data[i].shadow_split_offsets.x - directional_lights.data[i].shadow_split_offsets.x * 0.1, directional_lights.data[i].shadow_split_offsets.x, depth_z);
								// Adjust shadow blur with reference to the first split to reduce discrepancy between shadow splits.
								blur_factor2 = directional_lights.data[i].shadow_split_offsets.x / directional_lights.data[i].shadow_split_offsets.y;
							} else if (depth_z < directional_lights.data[i].shadow_split_offsets.y) {
								vec4 v = vec4(vertex, 1.0);
								BIAS_FUNC(v, 2)
								pssm_coord = (directional_lights.data[i].shadow_matrix3 * v);
								rp_plane = directional_receiver_plane(directional_lights.data[i].shadow_matrix3, vertex_ddx, vertex_ddy, scene_data.directional_shadow_pixel_size, light_dir);
								pssm_blend = smoothstep(directional_lights.data[i].shadow_split_offsets.y - directional_lights.data[i].shadow_split_offsets.y * 0.1, directional_lights.data[i].shadow_split_offsets.y, depth_z);
								// Adjust shadow blur with reference to the first split to reduce discrepancy between shadow splits.
								blur_factor2 = directional_lights.data[i].shadow_split_offsets.x / directional_lights.data[i].shadow_split_offsets.z;
							} else if (depth_z < directional_lights.data[i].shadow_split_offsets.z) {
								vec4 v = vec4(vertex, 1.0);
								BIAS_FUNC(v, 3)
								pssm_coord = (directional_lights.data[i].shadow_matrix4 * v);
								rp_plane = directional_receiver_plane(directional_lights.data[i].shadow_matrix4, vertex_ddx, vertex_ddy, scene_data.directional_shadow_pixel_size, light_dir);
								pssm_blend = smoothstep(directional_lights.data[i].shadow_split_offsets.z - directional_lights.data[i].shadow_split_offsets.z * 0.1, directional_lights.data[i].shadow_split_offsets.z, depth_z);
								// Adjust shadow blur with reference to the first split to reduce discrepancy between shadow splits.
								blur_factor2 = directional_lights.data[i].shadow_split_offsets.x / directional_lights.data[i].shadow_split_offsets.w;
							} else {
								pssm_blend = 0.0; //if no blend, same coord will be used (divide by z will result in same value, and already cached)
								blur_factor2 = 1.0;
							}

							pssm_coord /= pssm_coord.w;

							float shadow2 = sample_directional_pcf_shadow_rp(directional_shadow_atlas, scene_data.directional_shadow_pixel_size * directional_lights.data[i].soft_shadow_scale * (blur_factor2 + (1.0 - blur_factor2) * float(directional_lights.data[i].blend_splits & 1u)), pssm_coord, scene_data.taa_frame_count, rp_plane * rp_on);
							shadow = mix(shadow, shadow2, pssm_blend);
						}
					}

#ifdef USE_LIGHTMAP
					if (shadowmask_mode == LIGHTMAP_SHADOWMASK_MODE_REPLACE) {
						shadow = mix(shadow, shadowmask, smoothstep(directional_lights.data[i].fade_from, directional_lights.data[i].fade_to, vertex.z)); //done with negative values for performance
					} else if (shadowmask_mode == LIGHTMAP_SHADOWMASK_MODE_OVERLAY) {
						shadow = shadowmask * mix(shadow, 1.0, smoothstep(directional_lights.data[i].fade_from, directional_lights.data[i].fade_to, vertex.z)); //done with negative values for performance
					} else {
#endif
						shadow = mix(shadow, 1.0, smoothstep(directional_lights.data[i].fade_from, directional_lights.data[i].fade_to, vertex.z)); //done with negative values for performance
#ifdef USE_LIGHTMAP
					}
#endif

#ifdef USE_VERTEX_LIGHTING
					diffuse_light *= mix(1.0, shadow, diffuse_light_interp.a);
					direct_specular_light *= mix(1.0, shadow, specular_light_interp.a);
#endif

#undef BIAS_FUNC
				} // shadows

				if (i == 0u) {
					shadow *= sun_shadow; // SUN_SHADOW
#if !defined(USE_MULTIVIEW) && !defined(SCREEN_SPACE_SHADOWS_DISABLED)
					// Screen-space sun shadows (the 1x1 white stand-in when off). They are the depth pre-pass's surface's: in the
					// transparent pass (opaque_prepass_threshold above 0) only what the pre-pass drew takes them, or a
					// snowflake or a pane would stand in the shadow of whatever is behind it.
#if defined(DEPTH_DRAW_NEVER_USED) || defined(DEPTH_TEST_DISABLED_USED)
					bool in_prepass = scene_data.opaque_prepass_threshold <= 0.0;
#elif (defined(USE_OPAQUE_PREPASS) || defined(ALPHA_ANTIALIASING_EDGE_USED)) && defined(OPAQUE_PREPASS_THRESHOLD_USED)
					bool in_prepass = scene_data.opaque_prepass_threshold <= 0.0 || alpha >= opaque_prepass_threshold_out;
#elif defined(USE_OPAQUE_PREPASS) || defined(ALPHA_ANTIALIASING_EDGE_USED)
					bool in_prepass = alpha >= scene_data.opaque_prepass_threshold;
#else
					bool in_prepass = scene_data.opaque_prepass_threshold <= 0.0;
#endif
					if (in_prepass) {
						float contact_shadow = texelFetch(sampler2D(screen_space_shadow, SAMPLER_NEAREST_CLAMP), min(ivec2(FS_FRAG_COORD.xy), textureSize(sampler2D(screen_space_shadow, SAMPLER_NEAREST_CLAMP), 0) - 1), 0).r;
#ifdef LIGHT_BACKLIGHT_USED
						// Light through a leaf leaves for the sun from its far side, and the march starts on the near one: its
						// first hit is the leaf itself (docs/ideas/grass-shadow-lod.md). By the triangle's own plane, as plants bend their normals.
						vec3 contact_plane = cross(vertex_ddx, vertex_ddy);
						contact_plane *= sign(dot(contact_plane, view)) / max(length(contact_plane), 1e-20);
						contact_shadow = mix(1.0, contact_shadow, smoothstep(0.0, 0.25, dot(contact_plane, directional_lights.data[i].direction)));
#endif
						shadow *= contact_shadow;
					}
#endif
				}
				if (i < 4) {
					shadow0 |= uint(clamp(shadow * 255.0, 0.0, 255.0)) << (i * 8);
				} else {
					shadow1 |= uint(clamp(shadow * 255.0, 0.0, 255.0)) << ((i - 4) * 8);
				}
			}

#ifdef USE_LIGHTMAP
		} else { // shadowmask_mode == LIGHTMAP_SHADOWMASK_MODE_ONLY

#ifdef USE_VERTEX_LIGHTING
			diffuse_light *= mix(1.0, shadowmask, diffuse_light_interp.a);
			direct_specular_light *= mix(1.0, shadowmask, specular_light_interp.a);
#endif

			shadow0 |= uint(clamp(shadowmask * 255.0, 0.0, 255.0));
		}
#endif // USE_LIGHTMAP

#endif // SHADOWS_DISABLED

#ifndef USE_VERTEX_LIGHTING

		for (uint i = 0; i < 8; i++) {
			if (i >= scene_data.directional_light_count || pt_lit) {
				break;
			}

			if (!bool(directional_lights.data[i].mask & instances.data[instance_index].layer_mask)) {
				continue; //not masked
			}

			if (directional_lights.data[i].bake_mode == LIGHT_BAKE_STATIC && bool(instances.data[instance_index].flags & INSTANCE_FLAGS_USE_LIGHTMAP)) {
				continue; // Statically baked light and object uses lightmap, skip
			}

#ifdef LIGHT_TRANSMITTANCE_USED
			float transmittance_z = transmittance_depth;
#ifndef SHADOWS_DISABLED
			if (directional_lights.data[i].shadow_opacity > 0.001) {
				float depth_z = -vertex.z;

				if (depth_z < directional_lights.data[i].shadow_split_offsets.x) {
					vec4 trans_vertex = vec4(vertex - geo_normal * directional_lights.data[i].shadow_transmittance_bias.x, 1.0);
					vec4 trans_coord = directional_lights.data[i].shadow_matrix1 * trans_vertex;
					trans_coord /= trans_coord.w;

					float shadow_z = textureLod(sampler2D(directional_shadow_atlas, SAMPLER_LINEAR_CLAMP), trans_coord.xy, 0.0).r;
					shadow_z *= directional_lights.data[i].shadow_z_range.x;
					float z = trans_coord.z * directional_lights.data[i].shadow_z_range.x;

					transmittance_z = z - shadow_z;
				} else if (depth_z < directional_lights.data[i].shadow_split_offsets.y) {
					vec4 trans_vertex = vec4(vertex - geo_normal * directional_lights.data[i].shadow_transmittance_bias.y, 1.0);
					vec4 trans_coord = directional_lights.data[i].shadow_matrix2 * trans_vertex;
					trans_coord /= trans_coord.w;

					float shadow_z = textureLod(sampler2D(directional_shadow_atlas, SAMPLER_LINEAR_CLAMP), trans_coord.xy, 0.0).r;
					shadow_z *= directional_lights.data[i].shadow_z_range.y;
					float z = trans_coord.z * directional_lights.data[i].shadow_z_range.y;

					transmittance_z = z - shadow_z;
				} else if (depth_z < directional_lights.data[i].shadow_split_offsets.z) {
					vec4 trans_vertex = vec4(vertex - geo_normal * directional_lights.data[i].shadow_transmittance_bias.z, 1.0);
					vec4 trans_coord = directional_lights.data[i].shadow_matrix3 * trans_vertex;
					trans_coord /= trans_coord.w;

					float shadow_z = textureLod(sampler2D(directional_shadow_atlas, SAMPLER_LINEAR_CLAMP), trans_coord.xy, 0.0).r;
					shadow_z *= directional_lights.data[i].shadow_z_range.z;
					float z = trans_coord.z * directional_lights.data[i].shadow_z_range.z;

					transmittance_z = z - shadow_z;
				} else {
					vec4 trans_vertex = vec4(vertex - geo_normal * directional_lights.data[i].shadow_transmittance_bias.w, 1.0);
					vec4 trans_coord = directional_lights.data[i].shadow_matrix4 * trans_vertex;
					trans_coord /= trans_coord.w;

					float shadow_z = textureLod(sampler2D(directional_shadow_atlas, SAMPLER_LINEAR_CLAMP), trans_coord.xy, 0.0).r;
					shadow_z *= directional_lights.data[i].shadow_z_range.w;
					float z = trans_coord.z * directional_lights.data[i].shadow_z_range.w;

					transmittance_z = z - shadow_z;
				}
			}
#endif // !SHADOWS_DISABLED
#endif // LIGHT_TRANSMITTANCE_USED

			float shadow = 1.0;
#ifndef SHADOWS_DISABLED
			if (i < 4) {
				shadow = float(shadow0 >> (i * 8u) & 0xFFu) / 255.0;
			} else {
				shadow = float(shadow1 >> ((i - 4u) * 8u) & 0xFFu) / 255.0;
			}

			shadow = mix(1.0, shadow, directional_lights.data[i].shadow_opacity);
#endif

			blur_shadow(shadow);

#ifdef DEBUG_DRAW_PSSM_SPLITS
			vec3 tint = vec3(1.0);
			if (-vertex.z < directional_lights.data[i].shadow_split_offsets.x) {
				tint = vec3(1.0, 0.0, 0.0);
			} else if (-vertex.z < directional_lights.data[i].shadow_split_offsets.y) {
				tint = vec3(0.0, 1.0, 0.0);
			} else if (-vertex.z < directional_lights.data[i].shadow_split_offsets.z) {
				tint = vec3(0.0, 0.0, 1.0);
			} else {
				tint = vec3(1.0, 1.0, 0.0);
			}
			tint = mix(tint, vec3(1.0), shadow);
			shadow = 1.0;
#endif

			float size_A = sc_use_directional_soft_shadows() ? directional_lights.data[i].size : 0.0;

			light_compute(normal, directional_lights.data[i].direction, normalize(view), size_A,
#ifndef DEBUG_DRAW_PSSM_SPLITS
					directional_lights.data[i].color * directional_lights.data[i].energy * directional_cloud_projector(i, vertex) * directional_volume_shadow(i, vertex) * directional_smoke_shadow(i, vertex),
#else
					directional_lights.data[i].color * directional_lights.data[i].energy * tint * directional_cloud_projector(i, vertex) * directional_volume_shadow(i, vertex) * directional_smoke_shadow(i, vertex),
#endif
					true, shadow, f0, roughness, metallic, directional_lights.data[i].specular, albedo, alpha, screen_uv, energy_compensation,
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
					binormal,
					tangent, anisotropy,
#endif
					diffuse_light,
					direct_specular_light);
		}
#endif // USE_VERTEX_LIGHTING
	}

#ifndef USE_VERTEX_LIGHTING
	if (pt_lit && dot(pt_light_color, vec3(1.0)) > 0.0 && bool(instances.data[instance_index].flags & INSTANCE_FLAGS_PARTICLES)) {
		// A particle is a cloud of drops or grains, not a surface: its light scatters by a
		// phase function, mostly forward, so rain glints when a lamp or headlight is behind it
		// and dims side-on (a water drop's lobe, after Garg and Nayar 2006; Henyey-Greenstein
		// with an isotropic share for the light refracted wide).
		float g = implementation_data.pt_particle_anisotropy;
		float c = dot(-pt_light_dir, normalize(view));
		float hg = (1.0 - g * g) / (4.0 * M_PI * pow(max(1.0 + g * g - 2.0 * g * c, 1e-4), 1.5));
		diffuse_light += pt_light_color * (0.7 * hg + 0.3 / (4.0 * M_PI));
	} else if (pt_lit && dot(pt_light_color, vec3(1.0)) > 0.0) {
		float pt_alpha = roughness * roughness;
		float pt_roughness = sqrt(sqrt(min(pt_alpha * pt_alpha + pt_light_spread, 1.0)));
		light_compute(normal, pt_light_dir, normalize(view), 0.0, pt_light_color,
				true, 1.0, f0, pt_roughness, metallic, 1.0, albedo, alpha, screen_uv, energy_compensation,
#ifdef LIGHT_BACKLIGHT_USED
				backlight,
#endif
#ifdef LIGHT_TRANSMITTANCE_USED
				transmittance_color,
				transmittance_depth,
				transmittance_boost,
				0.0,
#endif
#ifdef LIGHT_RIM_USED
				rim, rim_tint,
#endif
#ifdef LIGHT_CLEARCOAT_USED
				clearcoat, clearcoat_roughness, geo_normal,
#endif // LIGHT_CLEARCOAT_USED
#ifdef LIGHT_ANISOTROPY_USED
				binormal,
				tangent, anisotropy,
#endif
				diffuse_light,
				direct_specular_light);
	}
#endif // !USE_VERTEX_LIGHTING

#ifndef USE_VERTEX_LIGHTING
	{ //omni lights

		uint cluster_omni_offset = cluster_offset;

		uint item_min;
		uint item_max;
		uint item_from;
		uint item_to;

		cluster_get_item_range(cluster_omni_offset + implementation_data.max_cluster_element_count_div_32 + cluster_z, item_min, item_max, item_from, item_to);

		item_from = subgroupBroadcastFirst(subgroupMin(item_from));
		item_to = subgroupBroadcastFirst(subgroupMax(item_to));
		if (pt_lit) {
			item_to = item_from; // lit by the path tracer's light cache
		}

		for (uint i = item_from; i < item_to; i++) {
			uint mask = cluster_buffer.data[cluster_omni_offset + i];
			mask &= cluster_get_range_clip_mask(i, item_min, item_max);

			uint merged_mask = subgroupBroadcastFirst(subgroupOr(mask));
			while (merged_mask != 0) {
				uint bit = findMSB(merged_mask);
				merged_mask &= ~(1u << bit);

				if (((1u << bit) & mask) == 0) { //do not process if not originally here
					continue;
				}

				uint light_index = 32 * i + bit;

				if (!bool(omni_lights.data[light_index].mask & instances.data[instance_index].layer_mask)) {
					continue; //not masked
				}

				if (omni_lights.data[light_index].bake_mode == LIGHT_BAKE_STATIC && bool(instances.data[instance_index].flags & INSTANCE_FLAGS_USE_LIGHTMAP)) {
					continue; // Statically baked light and object uses lightmap, skip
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
		}
	}

	{ //spot lights

		uint cluster_spot_offset = cluster_offset + implementation_data.cluster_type_size;

		uint item_min;
		uint item_max;
		uint item_from;
		uint item_to;

		cluster_get_item_range(cluster_spot_offset + implementation_data.max_cluster_element_count_div_32 + cluster_z, item_min, item_max, item_from, item_to);

		item_from = subgroupBroadcastFirst(subgroupMin(item_from));
		item_to = subgroupBroadcastFirst(subgroupMax(item_to));
		if (pt_lit) {
			item_to = item_from; // lit by the path tracer's light cache
		}

		for (uint i = item_from; i < item_to; i++) {
			uint mask = cluster_buffer.data[cluster_spot_offset + i];
			mask &= cluster_get_range_clip_mask(i, item_min, item_max);

			uint merged_mask = subgroupBroadcastFirst(subgroupOr(mask));
			while (merged_mask != 0) {
				uint bit = findMSB(merged_mask);
				merged_mask &= ~(1u << bit);

				if (((1u << bit) & mask) == 0) { //do not process if not originally here
					continue;
				}

				uint light_index = 32 * i + bit;

				if (!bool(spot_lights.data[light_index].mask & instances.data[instance_index].layer_mask)) {
					continue; //not masked
				}

				if (spot_lights.data[light_index].bake_mode == LIGHT_BAKE_STATIC && bool(instances.data[instance_index].flags & INSTANCE_FLAGS_USE_LIGHTMAP)) {
					continue; // Statically baked light and object uses lightmap, skip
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
		}
	}

	if (sc_cluster_has_area_light()) { // area lights

		uint cluster_area_offset = cluster_offset + implementation_data.cluster_type_size * 2;

		uint item_min;
		uint item_max;
		uint item_from;
		uint item_to;

		cluster_get_item_range(cluster_area_offset + implementation_data.max_cluster_element_count_div_32 + cluster_z, item_min, item_max, item_from, item_to);

		item_from = subgroupBroadcastFirst(subgroupMin(item_from));
		item_to = subgroupBroadcastFirst(subgroupMax(item_to));
		if (pt_lit) {
			item_to = item_from; // lit by the path tracer's light cache
		}

		for (uint i = item_from; i < item_to; i++) {
			uint mask = cluster_buffer.data[cluster_area_offset + i];
			mask &= cluster_get_range_clip_mask(i, item_min, item_max);

			uint merged_mask = subgroupBroadcastFirst(subgroupOr(mask));
			while (merged_mask != 0) {
				uint bit = findMSB(merged_mask);
				merged_mask &= ~(1u << bit);

				if (((1u << bit) & mask) == 0) { //do not process if not originally here
					continue;
				}

				uint light_index = 32 * i + bit;

				if (!bool(area_lights.data[light_index].mask & instances.data[instance_index].layer_mask)) {
					continue; //not masked
				}

				if (area_lights.data[light_index].bake_mode == LIGHT_BAKE_STATIC && bool(instances.data[instance_index].flags & INSTANCE_FLAGS_USE_LIGHTMAP)) {
					continue; // Statically baked light and object uses lightmap, skip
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
#endif
#ifdef LIGHT_ANISOTROPY_USED
						binormal, tangent, anisotropy,
#endif
						diffuse_light, direct_specular_light);
			}
		}
	}
#endif // !USE_VERTEX_LIGHTING
#endif //!defined(MODE_RENDER_DEPTH) && !defined(MODE_UNSHADED)

#ifdef USE_SHADOW_TO_OPACITY
#ifndef MODE_RENDER_DEPTH
	alpha = min(alpha, clamp(length(ambient_light), 0.0, 1.0));

#if defined(ALPHA_SCISSOR_USED)
#ifdef MODE_RENDER_MATERIAL
	if (alpha < alpha_scissor_threshold) {
		alpha = 0.0;
	} else {
		alpha = 1.0;
	}
#else
	if (alpha < alpha_scissor_threshold) {
		discard;
	}
#endif // MODE_RENDER_MATERIAL
#endif // ALPHA_SCISSOR_USED

#endif // !MODE_RENDER_DEPTH
#endif // USE_SHADOW_TO_OPACITY

#ifdef MODE_RENDER_DEPTH

#ifdef MODE_RENDER_SDF

	{
		vec3 local_pos = (implementation_data.sdf_to_bounds * vec4(vertex, 1.0)).xyz;
		ivec3 grid_pos = implementation_data.sdf_offset + ivec3(local_pos * vec3(implementation_data.sdf_size));

		uint albedo16 = 0x1; //solid flag
		albedo16 |= clamp(uint(albedo.r * 31.0), 0, 31) << 11;
		albedo16 |= clamp(uint(albedo.g * 31.0), 0, 31) << 6;
		albedo16 |= clamp(uint(albedo.b * 31.0), 0, 31) << 1;

		imageStore(albedo_volume_grid, grid_pos, uvec4(albedo16));

		uint facing_bits = 0;
		const vec3 aniso_dir[6] = vec3[](
				vec3(1, 0, 0),
				vec3(0, 1, 0),
				vec3(0, 0, 1),
				vec3(-1, 0, 0),
				vec3(0, -1, 0),
				vec3(0, 0, -1));

		vec3 cam_normal = mat3(inv_view_matrix) * normalize(normal_interp);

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

		emission *= emission_indirect;
		if (length(emission) > 0.001) {
			float lumas[6];
			vec3 light_total = vec3(0);

			for (int i = 0; i < 6; i++) {
				float strength = max(0.0, dot(cam_normal, aniso_dir[i]));
				vec3 light = emission * strength;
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

#ifdef MODE_RENDER_MATERIAL

#ifndef DEPTH_USED
	gl_FragDepth = sc_bake_pass() ? bake_margin_depth(gl_FragCoord.z, projection_matrix) : gl_FragCoord.z;
#endif
	if (sc_bake_pass()) {
		albedo_output_buffer = bake_output0;
		normal_output_buffer = bake_output1;
		orm_output_buffer = bake_output2;
		emission_output_buffer = bake_output3;
		depth_output_buffer.r = bake_output4;
		return;
	}

	albedo_output_buffer.rgb = albedo;
	albedo_output_buffer.a = alpha;

	normal_output_buffer.rgb = encode24(normal) * 0.5 + 0.5;
	normal_output_buffer.a = 0.0;
	depth_output_buffer.r = -vertex.z;

	orm_output_buffer.r = ao;
	orm_output_buffer.g = roughness;
	orm_output_buffer.b = metallic;
	orm_output_buffer.a = sss_strength;

	emission_output_buffer.rgb = emission;
	emission_output_buffer.a = 0.0;
#endif

#ifdef MODE_RENDER_NORMAL_ROUGHNESS
	normal_roughness_output_buffer = vec4(encode24(normal) * 0.5 + 0.5, roughness);

	// We encode the dynamic static into roughness.
	// Values over 0.5 are dynamic, under 0.5 are static.
	normal_roughness_output_buffer.w = normal_roughness_output_buffer.w * (127.0 / 255.0);
	if (bool(instances.data[instance_index].flags & INSTANCE_FLAGS_DYNAMIC)) {
		normal_roughness_output_buffer.w = 1.0 - normal_roughness_output_buffer.w;
	}
	normal_roughness_output_buffer.w = normal_roughness_output_buffer.w;

#ifdef MODE_RENDER_VOXEL_GI
	if (bool(instances.data[instance_index].flags & INSTANCE_FLAGS_USE_VOXEL_GI)) { // process voxel_gi_instances
		uint index1 = instances.data[instance_index].gi_offset & 0xFFFF;
		uint index2 = instances.data[instance_index].gi_offset >> 16;
		voxel_gi_buffer.x = index1 & 0xFFu;
		voxel_gi_buffer.y = index2 & 0xFFu;
	} else {
		voxel_gi_buffer.x = 0xFF;
		voxel_gi_buffer.y = 0xFF;
	}
#endif

#endif //MODE_RENDER_NORMAL_ROUGHNESS

#ifdef MODE_VISIBILITY_IDS
	// x: 1 + the instance data index, the primitive's low byte on top; y: a culled record's key (bit 31 set), else the
	// primitive (visibility_stats.glsl compares whole IDs; marks read y).
	// A lone mesh's cluster draw (bits 31-30 = 01): its first triangle plus the draw's primitive, the surface's triangle.
	uint visibility_primitive = (visibility_record_interp & 0xC0000000u) == 0x40000000u ? (visibility_record_interp & 0x3FFFFFFFu) + uint(gl_PrimitiveID) : uint(gl_PrimitiveID);
	visibility_id_output = uvec2(((instance_index_interp & 0xFFFFFFu) + 1u) | ((visibility_primitive & 0xFFu) << 24u), (visibility_record_interp & 0x80000000u) != 0u ? visibility_record_interp : (visibility_primitive & 0x3FFFFFFFu));
	if ((visibility_record_interp & 0xC0000000u) == 0xC0000000u) {
		visibility_id_output.y |= uint(gl_PrimitiveID) >> 8u; // A record the resolve shades: the rest of its triangle.
	}
#endif

//nothing happens, so a tree-ssa optimizer will result in no fragment shader :)
#else

	// multiply by albedo
	diffuse_light *= albedo; // ambient must be multiplied by albedo at the end

	// apply direct light AO
	diffuse_light *= ao;
	direct_specular_light *= ao;

	// apply metallic
	diffuse_light *= 1.0 - metallic;
	ambient_light *= 1.0 - metallic;

#ifndef FOG_DISABLED
	//restore fog
	fog = vec4(unpackHalf2x16(fog_rg), unpackHalf2x16(fog_ba));
#endif //!FOG_DISABLED

#include "material_debug_apply_inc.glsl"

#ifdef MODE_SEPARATE_SPECULAR

#ifdef MODE_UNSHADED
	diffuse_buffer = vec4(albedo.rgb, 0.0);
	specular_buffer = vec4(0.0);

#else

#ifdef SSS_MODE_SKIN
	sss_strength = -sss_strength;
#endif
	diffuse_buffer = vec4(emission + diffuse_light + ambient_light, sss_strength);
	specular_buffer = vec4(direct_specular_light + indirect_specular_light, metallic);
#endif

#ifndef FOG_DISABLED
	diffuse_buffer.rgb = diffuse_buffer.rgb * fog.a + fog.rgb;
	specular_buffer.rgb = specular_buffer.rgb * fog.a;
#endif //!FOG_DISABLED

#else //MODE_SEPARATE_SPECULAR

#ifdef MODE_OIT
	vec4 frag_color; // Local; converted to the weighted OIT outputs below.
#endif

	alpha *= scene_data.pass_alpha_multiplier;

#ifdef MODE_UNSHADED
	frag_color = vec4(albedo, alpha);
#else
	frag_color = vec4(emission + ambient_light + diffuse_light + direct_specular_light + indirect_specular_light, alpha);
//frag_color = vec4(1.0);
#endif //USE_NO_SHADING

#ifndef FOG_DISABLED
	frag_color.rgb = frag_color.rgb * fog.a + fog.rgb;
#endif //!FOG_DISABLED

#if defined(PREMUL_ALPHA_USED) && !defined(MODE_RENDER_DEPTH)
	frag_color.rgb *= premul_alpha;
#endif //PREMUL_ALPHA_USED

#ifdef MODE_OIT
	// Weighted-blended OIT, McGuire/Bavoil eq. 10: post-projection depth,
	// scene-scale independent. Reverse-Z, so the near-weight is d^3 directly.
	// Path-traced transparency uses bounded peeling instead of this weight.
	float oit_weighted_alpha = alpha * max(0.01, 3000.0 * pow(FS_FRAG_COORD.z, 3.0));
	oit_accum_buffer = vec4(frag_color.rgb * oit_weighted_alpha, oit_weighted_alpha);
#ifdef OIT_EXTINCTION
	// Optical depth, summed by additive blending (alpha 1 kept finite: 1e-4 transmittance is opaque at 8 bits).
	oit_reveal_buffer = -log(max(1.0 - clamp(alpha, 0.0, 1.0), 1e-4));
#else
	oit_reveal_buffer = alpha;
#endif
#endif //MODE_OIT

#endif //MODE_SEPARATE_SPECULAR

#endif //MODE_RENDER_DEPTH
#ifdef MOTION_VECTORS
	vec2 position_clip = (screen_position.xy / screen_position.w) - scene_data.taa_jitter;
	vec2 prev_position_clip = (prev_screen_position.xy / prev_screen_position.w) - scene_data_block.prev_data.taa_jitter;

	vec2 position_uv = position_clip * vec2(0.5, 0.5);
	vec2 prev_position_uv = prev_position_clip * vec2(0.5, 0.5);

	motion_vector = vec4(prev_position_uv - position_uv, 0.0, clamp(alpha, 0.0, 1.0));

#ifndef POINT_SIZE_USED // A point's varyings are its centre's, all over it.
	// On a sliver (a strand seen almost end on) the varyings can be extrapolated far outside the triangle: its area is
	// near zero, and they are divided by it. Where this pixel's own position comes back off the pixel, the previous one is
	// no better, and a vector of screens or infinities would stand for the 3x3 pixels the temporal resolves search.
	// Such a fragment moves with the camera alone; blended, it keeps what is under it.
	vec2 view_uv = FS_FRAG_COORD.xy * implementation_data.frag_coord_scale * scene_data.screen_pixel_size;
	vec2 off_pixel = abs(screen_position.xy / screen_position.w * 0.5 + 0.5 - view_uv);
	if (!all(lessThan(off_pixel, 2.0 * implementation_data.frag_coord_scale * scene_data.screen_pixel_size))) { // NaN too
		motion_vector = vec4(camera_motion(scene_data, view_uv, FS_FRAG_COORD.z), 0.0, 0.0);
	}
#endif // !POINT_SIZE_USED
#endif
}

#ifdef MODE_VISIBILITY_RESOLVE
#include "visibility_resolve_inc.glsl"
#else
#if defined(SCREEN_TEXTURE_USED) && !defined(MODE_RENDER_DEPTH) && !defined(MODE_RENDER_SDF) && !defined(MODE_SEPARATE_SPECULAR) && !defined(MODE_OIT) && !defined(MOTION_VECTORS) && !defined(USE_MULTIVIEW) && !defined(DEPTH_USED) && !defined(PEEL_SHADES_TWICE)
#define PEEL_REUSES_SHADING
#endif
void main() {
#ifdef SHADER_SALT
	// Never true. BERLENGA_SHADER_SALT makes every pipeline new to the driver's cache this way.
	if (gl_FragCoord.x < -SHADER_SALT) {
		discard;
	}
#endif
#ifdef SHADOW_VIEWS_USED
	fs_frag_coord = gl_FragCoord;
	if (sc_shadow_views()) {
		fs_frag_coord.xy -= shadow_views.origin[shadow_view_interp].xy;
	}
#endif
#ifdef UBERSHADER
	bool front_facing = FS_FRONT_FACING;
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

	bool peel_dropped = false;
#ifndef MODE_RENDER_SDF
	// Two-layer refraction (depth peeling, Everitt 2001): the front-depth and second-layer passes draw only
	// screen-reading surfaces (water, glass), and the second layer only the nearest of them behind the front one,
	// so the front layer's refraction can show it.
	if (bool(scene_data_block.data.flags & (SCENE_DATA_FLAGS_PEEL_FRONT | SCENE_DATA_FLAGS_PEEL_BEHIND | SCENE_DATA_FLAGS_PEEL_FRONT_COLOR))) {
#ifndef SCREEN_TEXTURE_USED
		discard;
#else
#ifdef MODE_RENDER_DEPTH
		// These passes' depth buffers start empty: what the opaque scene hides goes before the material runs.
		if (FS_FRAG_COORD.z <= scene_depth_fetch()) {
			discard;
		}
#endif
		if (bool(scene_data_block.data.flags & SCENE_DATA_FLAGS_PEEL_BEHIND)) {
			float front = texelFetch(sampler2D(peel_depth, SAMPLER_NEAREST_CLAMP), ivec2(FS_FRAG_COORD.xy), 0).r;
			if (FS_FRAG_COORD.z >= front * (1.0 - 1.0e-3)) {
				discard; // the front layer itself, or nothing in front (front 0: no screen-reading surface here)
			}
		} else if (bool(scene_data_block.data.flags & SCENE_DATA_FLAGS_PEEL_FRONT_COLOR)) {
			float front = texelFetch(sampler2D(peel_depth, SAMPLER_NEAREST_CLAMP), ivec2(FS_FRAG_COORD.xy), 0).r;
			// Behind the front layer. Where the quad has pixels on it, they need this one's derivatives, as they get them
			// in the transparent pass, which reuses their shading: it goes after the material then (peel_dropped).
			// A kept layer (PEEL_ACTIVE) holds the one sheet that pass may reuse, not those close behind it as well.
			peel_dropped = FS_FRAG_COORD.z < front * (bool(scene_data_block.data.flags & SCENE_DATA_FLAGS_PEEL_ACTIVE) ? 1.0 - 1.0e-5 : 1.0 - 1.0e-3);
			float stays = peel_dropped || gl_HelperInvocation ? 0.0 : 1.0;
			stays = max(stays, abs(dFdxFine(stays)));
			if (peel_dropped && max(stays, abs(dFdyFine(stays))) == 0.0) {
				discard;
			}
		}
#endif
	}
#ifdef PEEL_REUSES_SHADING
	if ((scene_data_block.data.flags & (SCENE_DATA_FLAGS_PEEL_ACTIVE | SCENE_DATA_FLAGS_PEEL_FRONT_COLOR)) == SCENE_DATA_FLAGS_PEEL_ACTIVE) {
		// The front layer was shaded in full a moment ago, with the same inputs (peel_layer_seen): not again. Whole quads
		// only, or the neighbours that go on would take derivatives from a pixel that has left.
		float front = texelFetch(sampler2D(peel_depth, SAMPLER_NEAREST_CLAMP), ivec2(FS_FRAG_COORD.xy), 0).r;
		vec4 shaded = texelFetch(sampler2D(peel_front_shade, SAMPLER_NEAREST_CLAMP), ivec2(FS_FRAG_COORD.xy), 0);
		// One draw's value (see the end of main()), its colour not marked.
		bool reuse = shaded.a < 0.0 && shaded.a > -1.9 && all(lessThanEqual(shaded.rgb, vec3(0.0))) && abs(FS_FRAG_COORD.z - front) <= front * 1.0e-5;
		float row = reuse || gl_HelperInvocation ? 0.0 : 1.0;
		row = max(row, abs(dFdxFine(row)));
		if (max(row, abs(dFdyFine(row))) == 0.0) {
			frag_color = vec4(shaded.rgb / shaded.a, max(-shaded.a - 0.75, 0.0));
			return;
		}
	}
#endif
#endif
#ifdef SHADOW_VIEWS_USED
	if (sc_shadow_views()) {
		fragment_shader(shadow_views.data[shadow_view_interp]);
	} else
#endif
	{
		fragment_shader(scene_data_block.data);
	}
	if (peel_dropped) {
		discard;
	}
#ifdef PEEL_REUSES_SHADING
	const uint peel_kept = SCENE_DATA_FLAGS_PEEL_ACTIVE | SCENE_DATA_FLAGS_PEEL_FRONT_COLOR;
	if ((scene_data_block.data.flags & peel_kept) == peel_kept) {
		// The front layer as the transparent pass reads it back. The alpha is written as -(alpha + 0.75), which the blend
		// over the cleared target keeps: 1 minus the target's alpha is the product of (alpha + 1.75) over the draws, so one
		// draw leaves -1.75 to -0.75 and more leave under -2, and a texel that sheets at one depth share is known. A
		// negative colour marks shading that is not to be reused.
		float alpha = clamp(frag_color.a, 0.0, 1.0);
		if (peel_layer_seen || alpha != frag_color.a || any(lessThan(frag_color.rgb, vec3(0.0)))) {
			frag_color.rgb = -max(frag_color.rgb, vec3(1.0e-4));
		}
		frag_color.a = -(alpha + 0.75);
	}
#endif
}
#endif // !MODE_VISIBILITY_RESOLVE
