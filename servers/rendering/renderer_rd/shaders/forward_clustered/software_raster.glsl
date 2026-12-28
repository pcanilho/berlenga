#[compute]

#version 450

#VERSION_DEFINES

// Software rasterizer for small triangles (docs/ideas/software-raster.md). The camera's prepass draws a static opaque
// mesh's clusters in hardware, except those whose triangles are small on screen (multimesh_cull.glsl, MODE_CLUSTER,
// flag 16): those are rasterized here, one workgroup per cluster and one thread per triangle (Karis et al., "Nanite",
// SIGGRAPH 2021; UE 5.7's ClusterRasterize; NVIDIA vk_lod_clusters' render_raster_clusters_sw), into a 64-bit
// visibility buffer: the depth's bits on top, so one atomic max keeps the nearest (reversed Z), and below the cluster's
// slot in the list (25 bits) and the triangle in it (7 bits). MODE_SEED starts it from the hardware prepass's depth
// (no triangle: 0); software_raster_emit.glsl writes the pixels it won into the depth buffer and the triangle IDs.
//
// Raster rules as the hardware's: vertices snapped to 8 sub-pixel bits, pixel centre samples, the top-left fill rule,
// facing from the sign of the area in framebuffer space (front: clockwise, as Forward+'s pipelines), depth z / w
// interpolated linearly in screen space and clipped to [0, 1].

#if defined(MODE_COMPUTE_RASTER_COUNT) || defined(MODE_COMPUTE_RASTER_ARGS) || defined(MODE_COMPUTE_RASTER_BASES)

// The dispatches of scene_compute_raster.glsl from the GPU-culled draws they stand for. A batch is the draws of one pass
// and material, in blocks of 64 (its last block's rest is empty). MODE_COMPUTE_RASTER_COUNT, a workgroup per block:
// each draw's workgroups, summed over the draws before it in the block, and for a draw by clusters over the commands
// before each of its own. MODE_COMPUTE_RASTER_ARGS, a thread per batch: the same over its blocks, and the batch's
// dispatch, in rows of at most ROW_GROUPS (every device takes 65535 a dimension). MODE_COMPUTE_RASTER_BASES, one thread:
// the workgroups of the batches before each, so that a number names a workgroup of the whole pass.

#ifdef MODE_COMPUTE_RASTER_BASES
layout(local_size_x = 1, local_size_y = 1, local_size_z = 1) in;
#else
layout(local_size_x = 64, local_size_y = 1, local_size_z = 1) in;
#endif

#define ROW_GROUPS 65535u

struct DrawCount {
	uint instances;
	uint first_instance;
	uint groups_before;
};

layout(push_constant, std430) uniform Params {
	uint count; // Blocks, batches.
	uint command_offset; // MODE_COMPUTE_RASTER_COUNT: added to the whole draws' commands (the prepass's second phase).
	uint pad1;
	uint pad2;
}
params;

struct Batch {
	uint first_block;
	uint draws;
	uint groups;
	uint groups_before; // MODE_COMPUTE_RASTER_BASES
};

#ifdef MODE_COMPUTE_RASTER_COUNT

#extension GL_EXT_buffer_reference : require
#extension GL_EXT_buffer_reference_uvec2 : require

layout(buffer_reference, std430, buffer_reference_align = 4) readonly buffer Words {
	uint v[];
};

struct Draw {
	uint command; // 1 + the draw's culled command (index count, instances, first index, vertex offset, first instance), 0: none.
	uint meshlets;
	uint pack; // Copies per workgroup, over 1 only with one meshlet.
	uint clusters; // Over 0: its command is the first of a cluster job's, at most this many.
	uint count_slot; // How many commands the job has.
	uint sums; // The first of its commands' sums.
	uint list_base; // The first instance of its first cluster's list.
	uint records; // Entries per list.
	uvec2 clusters_address; // Per cluster: meshlets | first meshlet << 8.
	uint pad0;
	uint pad1;
};

layout(set = 0, binding = 0, std430) restrict readonly buffer Commands {
	uint data[];
}
commands;

layout(set = 0, binding = 1, std430) restrict readonly buffer Draws {
	Draw data[];
}
draws;

layout(set = 0, binding = 2, std430) restrict writeonly buffer DrawCounts {
	DrawCount data[];
}
draw_counts;

layout(set = 0, binding = 3, std430) restrict writeonly buffer Blocks {
	uint data[];
}
blocks;

layout(set = 0, binding = 4, std430) restrict readonly buffer ClusterCommands {
	uint data[];
}
cluster_commands;

layout(set = 0, binding = 5, std430) restrict readonly buffer ClusterCounts {
	uint data[];
}
cluster_counts;

layout(set = 0, binding = 6, std430) restrict writeonly buffer ClusterSums {
	uint data[];
}
cluster_sums;

shared uint s_groups[64];

void main() {
	const uint lane = gl_LocalInvocationIndex;
	const uint i = gl_WorkGroupID.x * 64u + lane;
	const Draw d = draws.data[i];
	uint instances = 0u;
	uint first = 0u;
	uint cluster_groups = 0u;
	if (d.clusters != 0u) {
		instances = min(cluster_counts.data[d.count_slot], d.clusters);
		for (uint c = 0u; c < instances; c++) {
			const uint at = (d.command - 1u + c) * 5u;
			const uint cluster = (cluster_commands.data[at + 4u] - d.list_base) / d.records;
			cluster_sums.data[d.sums + c] = cluster_groups;
			cluster_groups += cluster_commands.data[at + 1u] * (Words(d.clusters_address).v[cluster] & 0xFFu);
		}
	} else if (d.command != 0u) {
		const uint at = (d.command - 1u + params.command_offset) * 5u;
		instances = commands.data[at + 1u];
		first = commands.data[at + 4u];
	}
	const uint groups = d.clusters != 0u ? cluster_groups : (d.pack > 1u ? (instances + d.pack - 1u) / d.pack : instances * d.meshlets);
	s_groups[lane] = groups;
	barrier();
	uint before = 0u;
	for (uint k = 0u; k < lane; k++) {
		before += s_groups[k];
	}
	draw_counts.data[i] = DrawCount(instances, first, before);
	if (lane == 63u) {
		blocks.data[gl_WorkGroupID.x] = before + groups;
	}
}

#elif defined(MODE_COMPUTE_RASTER_BASES)

layout(set = 0, binding = 0, std430) restrict buffer Batches {
	Batch data[];
}
batches;

void main() {
	uint before = 0u;
	for (uint i = 0u; i < params.count; i++) {
		batches.data[i].groups_before = before;
		before += batches.data[i].groups;
	}
}

#else

layout(set = 0, binding = 0, std430) restrict buffer Batches {
	Batch data[];
}
batches;

layout(set = 0, binding = 1, std430) restrict buffer Blocks {
	uint data[];
}
blocks;

layout(set = 0, binding = 2, std430) restrict writeonly buffer DispatchArgs {
	uint data[];
}
dispatch_args;

void main() {
	const uint i = gl_GlobalInvocationID.x;
	if (i >= params.count) {
		return;
	}
	const Batch batch = batches.data[i];
	uint groups = 0u;
	for (uint b = batch.first_block; b < batch.first_block + (batch.draws + 63u) / 64u; b++) {
		const uint of_block = blocks.data[b];
		blocks.data[b] = groups;
		groups += of_block;
	}
	batches.data[i].groups = groups;
	const uint rows = (groups + ROW_GROUPS - 1u) / ROW_GROUPS;
	dispatch_args.data[i * 3u + 0u] = rows > 0u ? (groups + rows - 1u) / rows : 0u;
	dispatch_args.data[i * 3u + 1u] = rows;
	dispatch_args.data[i * 3u + 2u] = 1u;
}

#endif

#else

#extension GL_EXT_shader_explicit_arithmetic_types_int64 : require
#extension GL_EXT_shader_atomic_int64 : require
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_buffer_reference_uvec2 : require

layout(set = 0, binding = 0, std430) restrict buffer VisBuffer64 {
	uint64_t data[];
}
vis_buffer;

layout(push_constant, std430) uniform Params {
	ivec2 size; // what the frame draws: the internal size, or the render size's part with dynamic resolution (rows of this width)
	uint pad0;
	uint pad1;
}
params;

#ifdef MODE_SEED

layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;

layout(set = 0, binding = 1) uniform sampler2D depth_buffer;

void main() {
	ivec2 p = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(p, params.size))) {
		return;
	}
	float depth = texelFetch(depth_buffer, p, 0).r;
	vis_buffer.data[p.y * params.size.x + p.x] = uint64_t(floatBitsToUint(depth)) << 32;
}

#endif // MODE_SEED

#ifdef MODE_RASTER

#define MAX_VIEWS 2
#include "../scene_data_inc.glsl"

layout(local_size_x = 128, local_size_y = 1, local_size_z = 1) in;

// multimesh_cull.glsl's list: header (clusters appended, 1, 1, capacity), then per cluster its job, first index and
// index count.
layout(set = 0, binding = 1, std430) restrict readonly buffer SoftwareRasterList {
	uint header[4];
	uvec4 entries[];
}
sw_list;

// Per cluster job (RenderForwardClustered::_software_raster_job()): SOFTWARE_RASTER_JOB_UINTS uints.
#define SOFTWARE_RASTER_JOB_UINTS 16
layout(set = 0, binding = 2, std430) restrict readonly buffer SoftwareRasterJobs {
	uint data[];
}
sw_jobs;

// The opaque list's instance data (scene_forward_clustered_inc.glsl's InstanceData, the fields read here).
struct InstanceData {
	mat3x4 transform;
	vec4 compressed_aabb_position_pad;
	vec3 compressed_aabb_size_pad;
	uint material_feedback_index;
	vec4 uv_scale;
	uint flags;
	uint instance_uniforms_ofs;
	uint gi_offset;
	uint layer_mask;
	mat3x4 prev_transform;
	vec4 lightmap_uv_scale;
#ifdef USE_DOUBLE_PRECISION
	vec4 model_precision;
	vec4 prev_model_precision;
#endif
};

layout(set = 0, binding = 3, std430) restrict readonly buffer InstanceDataBuffer {
	InstanceData data[];
}
instances;

layout(set = 0, binding = 4, std140) uniform SceneDataBlock {
	SceneData data;
	SceneData prev_data;
}
scene_data_block;

layout(buffer_reference, std430, buffer_reference_align = 4) readonly buffer Words {
	uint v[];
};

#define FORMAT_R32G32B32_SFLOAT 0u
#define FORMAT_R16G16B16A16_UNORM 3u

#define CULL_DISABLED 0u
#define CULL_BACK 1u
#define CULL_FRONT 2u

#ifdef USE_DOUBLE_PRECISION
// As scene_forward_clustered_vertex_inc.glsl: the model and view origins added with emulated doubles.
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

// What a covered pixel writes (software_raster_inc.glsl): the depth over the cluster's slot and the triangle.
uint64_t raster_payload;

void raster_write(int p_x, int p_y, float p_depth) {
	atomicMax(vis_buffer.data[p_y * params.size.x + p_x], (uint64_t(floatBitsToUint(p_depth)) << 32) | raster_payload);
}

#include "software_raster_inc.glsl"

// Vertex reuse (MeshStorage _mesh_cluster_local_data()): the cluster's distinct vertices, transformed once each.
#define SOFTWARE_RASTER_MAX_VERTICES 128
shared i64vec2 s_window[SOFTWARE_RASTER_MAX_VERTICES];
shared float s_depth[SOFTWARE_RASTER_MAX_VERTICES];
shared uint s_behind[SOFTWARE_RASTER_MAX_VERTICES];

// As the vertex stage: the vertex's position, modelview x position, projection x vertex, then the viewport transform
// and 8 sub-pixel bits rounded to nearest even (as the hardware snaps). Returns whether it is behind the eye.
bool transform_vertex(uint p_vertex, uvec2 p_position_address, uint p_position_offset, uint p_stride_format, vec3 p_aabb_position, vec3 p_aabb_size, mat4 p_modelview, mat4 p_projection, vec2 p_half_size, out i64vec2 r_window, out float r_depth) {
	Words w = Words(p_position_address);
	uint i = (p_position_offset + p_vertex * (p_stride_format & 0xFFFFu)) >> 2u;
	vec3 position;
	if ((p_stride_format >> 16u) == FORMAT_R16G16B16A16_UNORM) {
		// Compressed attributes (_unpack_vertex_attributes): unorm in the surface's box.
		uint w0 = w.v[i];
		uint w1 = w.v[i + 1u];
		position = vec3(float(w0 & 0xFFFFu), float(w0 >> 16u), float(w1 & 0xFFFFu)) / 65535.0;
		position = position * p_aabb_size + p_aabb_position;
	} else {
		position = vec3(uintBitsToFloat(w.v[i]), uintBitsToFloat(w.v[i + 1u]), uintBitsToFloat(w.v[i + 2u]));
	}
	vec3 view_vertex = (p_modelview * vec4(position, 1.0)).xyz;
	vec4 clip = p_projection * vec4(view_vertex, 1.0);
	float inv_w = 1.0 / clip.w;
	vec2 window = clip.xy * inv_w * p_half_size + p_half_size;
	r_window = i64vec2(roundEven(window * 256.0));
	r_depth = clip.z * inv_w;
	return clip.w <= 0.0;
}

void main() {
	uint slot = gl_WorkGroupID.x;
	if (slot >= min(sw_list.header[0], sw_list.header[3])) {
		return; // the whole workgroup
	}
	uvec4 entry = sw_list.entries[slot];
	uint tri = gl_LocalInvocationID.x;
	bool live = tri * 3u < entry.z;
	uint j = entry.x * SOFTWARE_RASTER_JOB_UINTS;
	uvec2 position_address = uvec2(sw_jobs.data[j + 0u], sw_jobs.data[j + 1u]);
	uint position_offset = sw_jobs.data[j + 2u];
	uint stride_format = sw_jobs.data[j + 3u];
	uvec2 index_address = uvec2(sw_jobs.data[j + 4u], sw_jobs.data[j + 5u]);
	uint index_format = sw_jobs.data[j + 6u];
	uint element = sw_jobs.data[j + 7u];
	uint cull = sw_jobs.data[j + 8u];
	uvec2 local_address = uvec2(sw_jobs.data[j + 9u], sw_jobs.data[j + 10u]);
	uint local_triangles = sw_jobs.data[j + 11u];

	// As the vertex stage: modelview = view x model, vertex = modelview x position, clip = projection x vertex.
	SceneData scene_data = scene_data_block.data;
	mat3x4 in_model = instances.data[element].transform;
	mat4 model_matrix = transpose(mat4(in_model[0], in_model[1], in_model[2], vec4(0.0, 0.0, 0.0, 1.0)));
	mat4 read_view_matrix = transpose(mat4(scene_data.view_matrix[0], scene_data.view_matrix[1], scene_data.view_matrix[2], vec4(0.0, 0.0, 0.0, 1.0)));
	mat4 modelview = read_view_matrix * model_matrix;
#ifdef USE_DOUBLE_PRECISION
	{
		mat4 inv_view_matrix = transpose(mat4(scene_data.inv_view_matrix[0], scene_data.inv_view_matrix[1], scene_data.inv_view_matrix[2], vec4(0.0, 0.0, 0.0, 1.0)));
		vec3 temp_precision;
		modelview[3].xyz = double_add_vec3(model_matrix[3].xyz, instances.data[element].model_precision.xyz, inv_view_matrix[3].xyz, scene_data.inv_view_precision.xyz, temp_precision);
		modelview[3].xyz = mat3(read_view_matrix) * modelview[3].xyz;
	}
#endif
	vec3 aabb_position = instances.data[element].compressed_aabb_position_pad.xyz;
	vec3 aabb_size = instances.data[element].compressed_aabb_size_pad.xyz;

	vec2 half_size = vec2(params.size) * 0.5;
	i64vec2 v[3];
	float z[3];
	bool behind = false;
	// The cluster's list length, the same for every thread (0: no list, or too long for shared memory).
	uint vertices = 0u;
	if (local_address != uvec2(0u)) {
		vertices = Words(local_address).v[entry.y / 3u] >> 24u;
	}
	if (vertices != 0u) {
		Words local = Words(local_address);
		for (uint lv = tri; lv < vertices; lv += gl_WorkGroupSize.x) {
			uint vertex = local.v[local_triangles + entry.y + lv];
			i64vec2 window;
			float depth;
			s_behind[lv] = transform_vertex(vertex, position_address, position_offset, stride_format, aabb_position, aabb_size, modelview, scene_data.projection_matrix, half_size, window, depth) ? 1u : 0u;
			s_window[lv] = window;
			s_depth[lv] = depth;
		}
		barrier();
		if (!live) {
			return;
		}
		uint corners = local.v[entry.y / 3u + tri];
		for (uint c = 0u; c < 3u; c++) {
			uint at = (corners >> (8u * c)) & 0xFFu;
			v[c] = s_window[at];
			z[c] = s_depth[at];
			behind = behind || s_behind[at] != 0u;
		}
	} else {
		if (!live) {
			return;
		}
		for (uint c = 0u; c < 3u; c++) {
			uint k = entry.y + tri * 3u + c;
			uint vertex;
			if (index_format == 1u) {
				uint word = Words(index_address).v[k >> 1u];
				vertex = (k & 1u) != 0u ? (word >> 16u) : (word & 0xFFFFu);
			} else {
				vertex = Words(index_address).v[k];
			}
			behind = transform_vertex(vertex, position_address, position_offset, stride_format, aabb_position, aabb_size, modelview, scene_data.projection_matrix, half_size, v[c], z[c]) || behind;
		}
	}
	if (behind) {
		return; // the cull keeps clusters wholly in front of the near plane; a guard all the same
	}

	int64_t area = edge(v[0], v[1], v[2]);
	if (area == 0) {
		return;
	}
	// Facing as the hardware's for a clockwise front face: front when the shoelace sum is positive in y-down
	// framebuffer coordinates (Vulkan's a < 0).
	bool front = area > 0;
	if ((cull == CULL_BACK && !front) || (cull == CULL_FRONT && front)) {
		return;
	}
	if (!front) {
		// Wind it the other way so that the interior is on the positive side of every edge.
		i64vec2 t = v[1];
		v[1] = v[2];
		v[2] = t;
		float tz = z[1];
		z[1] = z[2];
		z[2] = tz;
		area = -area;
	}

	raster_payload = uint64_t(((slot + 1u) << 7u) | tri);
	raster_triangle_64(v, z, area, ivec2(0), params.size);
}

#endif // MODE_RASTER

#endif // !MODE_COMPUTE_RASTER_COUNT && !MODE_COMPUTE_RASTER_ARGS && !MODE_COMPUTE_RASTER_BASES
