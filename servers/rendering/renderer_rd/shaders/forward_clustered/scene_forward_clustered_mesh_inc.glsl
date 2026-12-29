// Mesh shading path of the Forward+ scene shader (docs/ideas/raster-mesh-shader-clusters.md). Included by the
// vertex template in its USE_MESH_SHADING variants, which ShaderRD builds twice: as the task stage
// (MESH_SHADING_TASK) and as the mesh stage (MESH_SHADING_MESH, the vertex code itself, run once per meshlet vertex).
//
// A draw launches ceil(meshlet_count x instance_count / 32) task workgroups (split over y past the x limit): task lanes
// walk the draw's (copy, meshlet) pairs, meshlet fastest, so a workgroup tests 32 meshlets even when each copy has one
// or two (leaf cards, grass), as AMD's mesh shader guide asks of amplification groups (32-64 elements each; groups
// that launch little mesh work starve the mesh stage). Each task invocation tests one meshlet (frustum, normal cone,
// occlusion) and the workgroup launches one mesh workgroup per survivor. The payload holds the first pair and one byte
// per survivor (36 bytes; NVIDIA asks for under 108): the mesh stage derives the copy and meshlet, or reads phase 2's
// list entry. Meshlet data and the
// vertex fetch layout come from the surface's meshlet buffer (mesh_storage_meshlets.cpp):
//   header words 0-15: vertex buffer address, attribute buffer address, position stride, normal stream offset, normal
//                      stride, attribute stride, attribute offsets (4 words), arrays present (+ compressed bit 16),
//                      custom formats, vertex count
//   records (8 words): center.xyz, radius, cone (4 x snorm8), first vertex word, first triangle word,
//                      vertex_count | triangle_count << 8

#define MESH_TASK_GROUP 32
#ifdef MESH_PAGES
// Streamed pages (docs/ideas/geometry-streaming-pool.md, step 4): the draw is one job's record of the raster
// traversal (geometry_page_traversal.glsl): words 0-3 task arguments and entry count, 4-5 the surface's fetch header
// address (the meshlet header's layout; word 14 says which page stream holds positions, normals, attributes), then
// one entry (page address, cluster in the page) per cluster to draw. Bounds and cone come from the page's
// PageCluster (geometry_page_builder.h), as the meshlet records hold them. Clusters of the cluster LOD hierarchy are
// up to 128 vertices and 128 triangles (clodDefaultConfig(128), as nvpro vk_lod_clusters draws them).
#define MESH_MAX_VERTICES 128
#define MESH_MAX_TRIANGLES 128
#define MESH_PAGE_RECORD_WORDS 8
#else
#define MESH_MAX_VERTICES 64
#define MESH_MAX_TRIANGLES 124
#endif

#define MESH_FLAG_CULL 1 // Frustum culling: the material moves no vertex.
#define MESH_FLAG_CULL_BACK 2 // Normal cone culling too: back faces are culled and the winding is not flipped.
#define MESH_FLAG_CULL_FRONT 4 // Normal cone culling of meshlets facing only the camera: front faces are culled.
#define MESH_FLAG_HIZ 8 // Occlusion against this frame's prepass depth pyramid (depth_pyramid.glsl).
#define MESH_FLAG_HIZ_PREV 16 // Prepass phase 1: occlusion against last frame's pyramid, hidden meshlets listed.
#define MESH_FLAG_RECHECK 32 // Prepass phase 2: draws the listed meshlets that this frame's pyramid leaves in view.
#define MESH_FLAG_COUNT 64 // Counts what the pyramid test met and hid, in the record mesh_recheck_slot.

#include "scene_forward_clustered_mesh_words_inc.glsl"

struct MeshTaskPayload {
	uint first; // The workgroup's first (copy, meshlet) pair, or its first phase 2 list entry.
	uint lanes[MESH_TASK_GROUP / 4]; // Surviving lanes, one byte each, in mesh workgroup order.
};

taskPayloadSharedEXT MeshTaskPayload mesh_payload;

#ifdef MESH_SHADING_TASK

layout(local_size_x = MESH_TASK_GROUP) in;

#ifdef MESH_PAGES
// A paged MultiMesh draw's entries carry the slot of the copy's record in the MultiMesh cull's list (the vertex
// stage's culled-draw lists, scene_forward_clustered_vertex_decls_inc.glsl), which the task stage reads the record
// through to cull.
layout(set = 1, binding = 43, std430) restrict readonly buffer CullLists {
	uint data[];
}
cull_lists;
#endif

shared uint mesh_task_count;
shared uint mesh_task_lanes[MESH_TASK_GROUP / 4];

// The normal cone and occlusion tests assume one camera point and one projection: not a dual paraboloid half (the
// vertex code maps it, no matrix does) nor multiview (one draw for every eye; the frustum test uses the combined
// projection, which holds every eye's).
#if defined(MODE_DUAL_PARABOLOID) || defined(USE_MULTIVIEW)
#define MESH_SINGLE_VIEW_TESTS false
#else
#define MESH_SINGLE_VIEW_TESTS true
#endif

// Sphere against the six clip planes of projection * view * model (Gribb and Hartmann), in model space.
bool mesh_sphere_in_frustum(mat4 p_clip_from_model, vec3 p_center, float p_radius) {
	mat4 m = transpose(p_clip_from_model);
	vec4 planes[6] = vec4[](m[3] + m[0], m[3] - m[0], m[3] + m[1], m[3] - m[1], m[2], m[3] - m[2]);
	for (int i = 0; i < 6; i++) {
		float len = length(planes[i].xyz);
		if (dot(planes[i].xyz, p_center) + planes[i].w < -p_radius * len) {
			return false;
		}
	}
	return true;
}

// True when the sphere (view space) lies behind the depth prepass everywhere it covers: its nearest depth is farther
// than the farthest prepass depth over its screen rectangle (reverse Z: smaller is farther). The rectangle bounds the
// projected corners of the sphere's box and picks the pyramid level where it spans at most 2 x 2 texels.
bool mesh_sphere_occluded(vec3 p_center, float p_radius, mat4 p_projection, vec2 p_viewport_size) {
	mat4 projection = p_projection;
	vec2 rect_min = vec2(1e30);
	vec2 rect_max = vec2(-1e30);
	float nearest = 0.0;
	for (int i = 0; i < 8; i++) {
		vec3 corner = p_center + p_radius * vec3((i & 1) != 0 ? 1.0 : -1.0, (i & 2) != 0 ? 1.0 : -1.0, (i & 4) != 0 ? 1.0 : -1.0);
		vec4 clip = projection * vec4(corner, 1.0);
		if (clip.w <= 1e-6) {
			return false; // Crosses the camera plane.
		}
		vec3 ndc = clip.xyz / clip.w;
		rect_min = min(rect_min, ndc.xy);
		rect_max = max(rect_max, ndc.xy);
		nearest = max(nearest, ndc.z);
	}
	if (nearest >= 1.0) {
		return false;
	}
	vec2 size = p_viewport_size;
	vec2 pixel_min = clamp(rect_min * 0.5 + 0.5, 0.0, 1.0) * size;
	vec2 pixel_max = clamp(rect_max * 0.5 + 0.5, 0.0, 1.0) * size;
	float extent = max(pixel_max.x - pixel_min.x, pixel_max.y - pixel_min.y);
	int levels = textureQueryLevels(sampler2D(mesh_hiz, SAMPLER_NEAREST_CLAMP));
	// Texel x of level k covers pixels [x * 2^(k+1), (x + 1) * 2^(k+1)): one texel at least as wide as the rectangle.
	int level = clamp(int(ceil(log2(max(extent, 1.0)))) - 1, 0, levels - 1);
	// From level 0, which every invocation agrees on: llvmpipe answers textureSize() of a level that differs per invocation
	// with the first one's, and clusters in view were taken for hidden.
	ivec2 level_size = max(textureSize(sampler2D(mesh_hiz, SAMPLER_NEAREST_CLAMP), 0) >> level, ivec2(1));
	ivec2 texel_min = min(ivec2(pixel_min) >> (level + 1), level_size - 1);
	ivec2 texel_max = min(ivec2(pixel_max) >> (level + 1), level_size - 1);
	float farthest = 1.0;
	for (int y = texel_min.y; y <= texel_max.y; y++) {
		for (int x = texel_min.x; x <= texel_max.x; x++) {
			farthest = min(farthest, texelFetch(sampler2D(mesh_hiz, SAMPLER_NEAREST_CLAMP), ivec2(x, y), level).r);
		}
	}
	return nearest < farthest;
}

void main() {
	if (gl_LocalInvocationIndex < MESH_TASK_GROUP / 4) {
		mesh_task_lanes[gl_LocalInvocationIndex] = 0u;
	}
	if (gl_LocalInvocationIndex == 0) {
		mesh_task_count = 0;
	}
	barrier();

	const uint group = gl_WorkGroupID.y * gl_NumWorkGroups.x + gl_WorkGroupID.x;
	const uint pair = group * MESH_TASK_GROUP + gl_LocalInvocationIndex;
#ifdef MESH_PAGES
	// One lane per entry of the job's record: a single instance, or for a MultiMesh the copy's list slot in the entry.
	MeshWords record = MeshWords(draw_call.meshlet_address);
	uint meshlet = pair; // The entry.
	const uint entries = record.w[3];
	// Lanes past the record's entries read its last (lavapipe hoists loads above their guards), and an entry with no
	// page draws nothing (a MultiMesh copy's block entry the traversal left empty, geometry_page_traversal.glsl).
	const uint at = MESH_PAGE_RECORD_WORDS + min(pair, max(entries, 1u) - 1u) * 4u;
	bool visible = pair < entries && (record.w[at + 0] | record.w[at + 1]) != 0u;
	uint instance_offset = (visible && sc_multimesh()) ? record.w[at + 3u] : 0u;
#else
	uint instance_offset = pair / max(draw_call.meshlet_count, 1u);
	uint meshlet = pair - instance_offset * draw_call.meshlet_count;
	bool visible = instance_offset < draw_call.mesh_instance_count;
#endif
	if (bool(draw_call.mesh_flags & MESH_FLAG_RECHECK)) {
		// Phase 2 of the prepass: the meshlets phase 1 listed, one group of 32 per task workgroup.
		uint entry = pair;
		visible = entry < mesh_recheck_args.data[draw_call.mesh_recheck_slot * 4 + 3];
		if (visible) {
			uvec2 e = mesh_recheck_list.data[draw_call.mesh_recheck_offset + entry];
			instance_offset = e.x;
			meshlet = e.y;
		}
	}

	// Culling needs the meshlet where the vertex code leaves it: MESH_FLAG_CULL only for materials that move no vertex.
	// A MultiMesh copy is placed by its record, as the vertex code reads it (3D records only).
	if (visible && !(sc_multimesh() && sc_multimesh_format_2d()) && bool(draw_call.mesh_flags & MESH_FLAG_CULL)) {
		uint instance_index = sc_multimesh() ? draw_call.instance_index : draw_call.instance_index + instance_offset;
#ifdef MESH_PAGES
		const uint e = MESH_PAGE_RECORD_WORDS + meshlet * 4u;
		MeshWords m = MeshWords(uvec2(record.w[e + 0], record.w[e + 1]));
		const uint r = (m.w[7] >> 2) + record.w[e + 2] * 8u - 1u; // PageCluster: cone at r + 4, sphere at r + 5.
		vec3 center = vec3(uintBitsToFloat(m.w[r + 5]), uintBitsToFloat(m.w[r + 6]), uintBitsToFloat(m.w[r + 7]));
		float radius = uintBitsToFloat(m.w[r + 8]);
		const uint cone_word = m.w[r + 4];
		const bool has_bounds = radius >= 0.0; // A page cluster without bounds is never culled.
#else
		MeshWords m = MeshWords(draw_call.meshlet_address);
		uint r = MESH_HEADER_WORDS + (draw_call.meshlet_first + meshlet) * MESH_RECORD_WORDS;
		vec3 center = vec3(uintBitsToFloat(m.w[r + 0]), uintBitsToFloat(m.w[r + 1]), uintBitsToFloat(m.w[r + 2]));
		float radius = uintBitsToFloat(m.w[r + 3]);
		const uint cone_word = m.w[r + 4];
		const bool has_bounds = true;
#endif
		// A vertex() that moves vertices within a box its mesh declares (plants' sway, card growth) keeps every
		// triangle inside the sphere grown by that reach, as Nanite grows cluster bounds by Max World Position Offset
		// Displacement. The host sets no normal-cone flag then.
		radius += draw_call.mesh_cull_margin;
		mat3x4 t = instances.data[instance_index].transform;
		mat4 model_matrix = transpose(mat4(t[0], t[1], t[2], vec4(0.0, 0.0, 0.0, 1.0)));
		if (sc_multimesh()) {
			uint stride = 3u + (sc_multimesh_has_color() ? 1u : 0u) + (sc_multimesh_has_custom_data() ? 1u : 0u);
			uint record_index = instance_offset;
#ifdef MESH_PAGES
			// A list slot: the record is the list's entry there (fade bits above).
			const uint cull_list = floatBitsToUint(instances.data[draw_call.instance_index].compressed_aabb_position_pad.w);
			record_index = cull_list != 0u ? (cull_lists.data[cull_list - 1u + instance_offset] & 0xFFFFFFu) : instance_offset;
#endif
			uint offset = stride * (record_index + draw_call.multimesh_motion_vectors_current_offset);
			mat4 record = transpose(mat4(transforms.data[offset + 0], transforms.data[offset + 1], transforms.data[offset + 2], vec4(0.0, 0.0, 0.0, 1.0)));
			model_matrix = model_matrix * record;
		}
		mat3x4 vt = scene_data_block.data.view_matrix;
		mat4 view_matrix = transpose(mat4(vt[0], vt[1], vt[2], vec4(0.0, 0.0, 0.0, 1.0)));
		mat4 clip_from_model = scene_data_block.data.projection_matrix * view_matrix * model_matrix;
#ifdef MODE_DUAL_PARABOLOID
		// A paraboloid half of an omni shadow: no projection matrix places it (the vertex code maps the light's view
		// space itself), so the test is the half-space it keeps (view z times the side <= 0, the fragment's dp_clip)
		// and the light's range.
		if (has_bounds) {
			const float view_scale = sqrt(max(dot(model_matrix[0].xyz, model_matrix[0].xyz), max(dot(model_matrix[1].xyz, model_matrix[1].xyz), dot(model_matrix[2].xyz, model_matrix[2].xyz))));
			const float view_radius = radius * view_scale * 1.01 + 1e-4;
			const vec3 view_center = (view_matrix * model_matrix * vec4(center, 1.0)).xyz;
			visible = view_center.z * scene_data_block.data.dual_paraboloid_side <= view_radius && length(view_center) <= scene_data_block.data.z_far + view_radius;
		}
#else
		visible = !has_bounds || mesh_sphere_in_frustum(clip_from_model, center, radius);
#endif

		// Normal cone (meshoptimizer: dot(center - camera, axis) >= cutoff * |center - camera| + radius rejects), only
		// when back faces are culled and the scale keeps handedness.
		if (visible && has_bounds && MESH_SINGLE_VIEW_TESTS && bool(draw_call.mesh_flags & (MESH_FLAG_CULL_BACK | MESH_FLAG_CULL_FRONT))) {
			vec4 cone = unpackSnorm4x8(cone_word);
			// meshoptimizer's test rejects meshlets whose every triangle faces away from the camera. Which way the
			// raster culls depends on the pass's culled face and on whether the transform mirrors the winding
			// (checked on lavapipe both ways: shadow passes cull front faces, the camera's back faces; the wrong
			// sign loses geometry in both).
			float facing = determinant(clip_from_model) < 0.0 ? -1.0 : 1.0;
			if (bool(draw_call.mesh_flags & MESH_FLAG_CULL_FRONT)) {
				facing = -facing;
			}
			cone.xyz *= facing;
			if (cone.w < 1.0) {
				mat4 model_from_view = inverse(view_matrix * model_matrix);
				if (scene_data_block.data.projection_matrix[3][3] != 0.0) {
					// Orthographic: a direction, not a point.
					vec3 view_dir = normalize((model_from_view * vec4(0.0, 0.0, -1.0, 0.0)).xyz);
					visible = dot(view_dir, cone.xyz) < cone.w;
				} else {
					vec3 camera = (model_from_view * vec4(0.0, 0.0, 0.0, 1.0)).xyz;
					vec3 d = center - camera;
					visible = dot(d, cone.xyz) < cone.w * length(d) + radius;
				}
			}
		}

		// Occlusion. The view keeps lengths: the sphere scales by the model's largest axis scale (1% slack for rounding).
		float scaled_radius = radius * sqrt(max(dot(model_matrix[0].xyz, model_matrix[0].xyz), max(dot(model_matrix[1].xyz, model_matrix[1].xyz), dot(model_matrix[2].xyz, model_matrix[2].xyz)))) * 1.01 + 1e-4;
		if (visible && has_bounds && MESH_SINGLE_VIEW_TESTS && bool(draw_call.mesh_flags & MESH_FLAG_HIZ)) {
			vec3 view_center = (view_matrix * model_matrix * vec4(center, 1.0)).xyz;
			// The pyramid covers the pixels the frame drew: the render size's part with dynamic resolution.
			visible = !mesh_sphere_occluded(view_center, scaled_radius, scene_data_block.data.projection_matrix, scene_data_block.data.viewport_size * vec2(scene_data_block.data.buffer_uv_scale_x, scene_data_block.data.buffer_uv_scale_y));
			if (bool(draw_call.mesh_flags & MESH_FLAG_COUNT)) {
				atomicAdd(mesh_recheck_args.data[draw_call.mesh_recheck_slot * 4 + 0], 1);
				atomicAdd(mesh_recheck_args.data[draw_call.mesh_recheck_slot * 4 + 1], visible ? 0 : 1);
#ifdef MESH_PAGES
				if (visible) {
					// What is left: its triangles, and the clusters under 16 pixels across.
					const float pixels = scaled_radius * scene_data_block.data.projection_matrix[1][1] * scene_data_block.data.viewport_size.y * scene_data_block.data.buffer_uv_scale_y;
					atomicAdd(mesh_recheck_args.data[draw_call.mesh_recheck_slot * 4 + 2], (m.w[r + 3] >> 24) + 1u);
					atomicAdd(mesh_recheck_args.data[draw_call.mesh_recheck_slot * 4 + 3], abs(pixels) < 16.0 * -view_center.z ? 1u : 0u);
				}
#endif
			}
		}
		if (visible && has_bounds && MESH_SINGLE_VIEW_TESTS && bool(draw_call.mesh_flags & MESH_FLAG_HIZ_PREV)) {
			// Phase 1 of the prepass: last frame's pyramid, seen from last frame's camera. A meshlet it hides is listed
			// for phase 2, which re-tests it against this frame's first depth.
			mat3x4 pvt = scene_data_block.prev_data.view_matrix;
			mat4 prev_view_matrix = transpose(mat4(pvt[0], pvt[1], pvt[2], vec4(0.0, 0.0, 0.0, 1.0)));
			vec3 prev_view_center = (prev_view_matrix * model_matrix * vec4(center, 1.0)).xyz;
			// Last frame's pyramid covers last frame's part.
			if (mesh_sphere_occluded(prev_view_center, scaled_radius, scene_data_block.prev_data.projection_matrix, scene_data_block.data.viewport_size * vec2(scene_data_block.prev_data.buffer_uv_scale_x, scene_data_block.prev_data.buffer_uv_scale_y))) {
				visible = false;
				const uint base = draw_call.mesh_recheck_slot * 4;
				uint entry = atomicAdd(mesh_recheck_args.data[base + 3], 1);
				mesh_recheck_list.data[draw_call.mesh_recheck_offset + entry] = uvec2(instance_offset, meshlet);
				atomicMax(mesh_recheck_args.data[base + 0], entry / MESH_TASK_GROUP + 1);
				mesh_recheck_args.data[base + 1] = 1;
				mesh_recheck_args.data[base + 2] = 1;
			}
		}
	}

	if (visible) {
		uint slot = atomicAdd(mesh_task_count, 1);
		atomicOr(mesh_task_lanes[slot >> 2], gl_LocalInvocationIndex << ((slot & 3u) * 8u));
	}
	barrier();
	if (gl_LocalInvocationIndex < MESH_TASK_GROUP / 4) {
		mesh_payload.lanes[gl_LocalInvocationIndex] = mesh_task_lanes[gl_LocalInvocationIndex];
	}
	if (gl_LocalInvocationIndex == 0) {
		mesh_payload.first = group * MESH_TASK_GROUP;
	}
	barrier();
	EmitMeshTasksEXT(mesh_task_count, 1, 1);
}

#endif // MESH_SHADING_TASK

#ifdef MESH_SHADING_MESH

layout(local_size_x = MESH_TASK_GROUP) in;
layout(triangles, max_vertices = MESH_MAX_VERTICES, max_primitives = MESH_MAX_TRIANGLES) out;

// Vertex built-ins the vertex code writes or reads (ShaderRD renames them in this stage).
vec4 mesh_gl_position;
// As the vertex path's gl_Position (scene_forward_clustered.glsl VS_INVARIANT_POSITION). On its own line: glslang gives a
// global declared "precise vec4 x;" no storage class and makes it a local of one function, invalid SPIR-V in the others.
precise mesh_gl_position;
float mesh_gl_point_size;
uint mesh_vertex_index;
uint mesh_instance_offset;

void mesh_store_varyings(uint v); // Defined by ShaderRD after the code.

#endif // MESH_SHADING_MESH
