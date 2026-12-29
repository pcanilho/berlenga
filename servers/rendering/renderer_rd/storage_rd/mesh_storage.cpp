/**************************************************************************/
/*  mesh_storage.cpp                                                      */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

#include "mesh_storage.h"

#include "clas_pool.h"
#include "cluster_pack.h"
#include "geometry_page_raster.h"
#include "geometry_streaming.h"
#include "page_clas_records.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/crypto/crypto_core.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/object/callable_mp.h"
#include "core/os/frame_cpu_stats.h"
#include "core/os/os.h"
#include "servers/rendering/renderer_rd/settled_reads_test.h"
#include "servers/rendering/renderer_viewport.h"
#include "servers/rendering/rendering_perf_features.h"
#include "servers/rendering/rendering_server.h"
#include "servers/rendering/rendering_server_types.h"
#include "servers/rendering/storage/cluster_order.h"
#include "servers/rendering/storage/geometry_page_file.h"

#include "modules/modules_enabled.gen.h" // For meshoptimizer (clusters).

// rendering/streaming/quantized_positions (restart): streamed pages store positions on a grid of at most 2^-15.
static bool _geometry_pages_quantized() {
	static const bool quantized = bool(GLOBAL_GET("rendering/streaming/quantized_positions"));
	return quantized;
}

#ifdef MODULE_MESHOPTIMIZER_ENABLED
#include "thirdparty/meshoptimizer/meshoptimizer.h"

#include <assert.h>
#define CLUSTERLOD_IMPLEMENTATION
#include "thirdparty/meshoptimizer/clusterlod.h"
#endif

using namespace RendererRD;

// Names a mesh's video memory by kind, so RD_MEMORY_REPORT can tell mesh data apart from the rest (its groups drop
// the " [path]" part; the largest-buffer list keeps it).
static void _mesh_name_surface_buffers(const String &p_path, RID p_vertex, RID p_attribute, RID p_skin, RID p_index, RID p_blend) {
	RD *rd = RD::get_singleton();
	const String suffix = p_path.is_empty() ? String() : " [" + p_path + "]";
	if (p_vertex.is_valid()) {
		rd->set_resource_name(p_vertex, "Mesh vertex" + suffix);
	}
	if (p_attribute.is_valid()) {
		rd->set_resource_name(p_attribute, "Mesh attribute" + suffix);
	}
	if (p_skin.is_valid()) {
		rd->set_resource_name(p_skin, "Mesh skin" + suffix);
	}
	if (p_index.is_valid()) {
		rd->set_resource_name(p_index, "Mesh index" + suffix);
	}
	if (p_blend.is_valid()) {
		rd->set_resource_name(p_blend, "Mesh blend shapes" + suffix);
	}
}

void MeshStorage::_mesh_name_buffers(Mesh *p_mesh, uint32_t p_surface) {
	const Mesh::Surface *s = p_mesh->surfaces[p_surface];
	// Meshes built at run time have no path: their size names them instead (vertices, LOD0 indices, compressed or not).
	const String label = p_mesh->path.is_empty()
			? vformat("%d v, %d i%s", s->vertex_count, s->index_count, (s->format & RSE::ARRAY_FLAG_COMPRESS_ATTRIBUTES) ? ", compressed" : "")
			: p_mesh->path;
	_mesh_name_surface_buffers(label, s->vertex_buffer, s->attribute_buffer, s->skin_buffer, s->index_buffer, s->blend_shape_buffer);
	const String suffix = " [" + label + "]";
	if (s->joined_index_buffer.is_valid()) {
		RD::get_singleton()->set_resource_name(s->joined_index_buffer, "Mesh index, all levels" + suffix);
	}
	for (uint32_t i = 0; i < s->lod_count; i++) {
		if (s->lods[i].index_buffer.is_valid()) {
			RD::get_singleton()->set_resource_name(s->lods[i].index_buffer, "Mesh LOD index" + suffix);
		}
	}
}

MeshStorage *MeshStorage::singleton = nullptr;

MeshStorage *MeshStorage::get_singleton() {
	return singleton;
}

// The mesh shading page variant (docs/ideas/geometry-streaming-pool.md, step 4): 128-vertex, 128-triangle clusters; no
// meshlets needed. Not on a CPU device unless asked (lavapipe emulates the stages), so the cloud benches keep their timings.
bool MeshStorage::geometry_pages_drawable() {
	static const bool drawable = []() {
		const RD *rd = RD::get_singleton();
		if (rd->get_device_type() == RenderingDeviceEnums::DEVICE_TYPE_CPU && !bool(GLOBAL_GET("rendering/mesh_shading/cpu_devices"))) {
			return false;
		}
		const RDD::MeshShaderCapabilities &caps = rd->get_mesh_shader_capabilities();
		return caps.supported && caps.task_supported && caps.max_output_vertices >= 128 && caps.max_output_primitives >= 128 && caps.max_task_payload_size >= 36 && caps.max_task_work_group_invocations >= 32 && caps.max_mesh_work_group_invocations >= 32 && rd->has_feature(RD::SUPPORTS_BUFFER_DEVICE_ADDRESS);
	}();
	return drawable;
}

MeshStorage::MeshStorage() {
	singleton = this;

	// Not on a CPU device unless asked: nothing there draws them (render_forward_clustered.cpp, _mesh_shadows_supported).
	const bool cpu_device = RD::get_singleton()->get_device_type() == RenderingDeviceEnums::DEVICE_TYPE_CPU;
	meshlets_enabled = bool(GLOBAL_GET("rendering/mesh_shading/meshlets")) && RD::get_singleton()->is_mesh_shading_supported() && (!cpu_device || bool(GLOBAL_GET("rendering/mesh_shading/cpu_devices")));
	{
		// The compute rasterizer reads them too; on a CPU device only when asked, as it draws nothing faster there.
		const String env = OS::get_singleton()->get_environment("BERLENGA_COMPUTE_RASTER");
		// BERLENGA_COMPUTE_RASTER: 0 off, 1 the shadow maps, 2 also what the camera's prepass needs, so that its setting
		// can be turned on and off in one launch.
		const bool camera = env.is_empty() ? bool(GLOBAL_GET("rendering/gpu_driven/prepass_compute_raster")) : env.to_int() == 2;
		const bool wanted = env.is_empty() ? ((camera || bool(GLOBAL_GET("rendering/gpu_driven/shadow_compute_raster"))) && !cpu_device) : env.to_int() != 0;
		const RD *rd = RD::get_singleton();
		compute_raster_enabled = wanted && OS::get_singleton()->get_current_rendering_method() == "forward_plus" && rd->has_feature(RD::SUPPORTS_BUFFER_DEVICE_ADDRESS) && rd->has_feature(RD::SUPPORTS_BUFFER_INT64_ATOMICS) && rd->has_feature(RD::SUPPORTS_RASTER_SETS_IN_COMPUTE);
		compute_raster_camera = compute_raster_enabled && camera;
	}
	if (bool(GLOBAL_GET("rendering/streaming/geometry_streaming"))) {
		// The pool is made at its full size (256 MB at least): not where neither the raster nor the path tracer can read
		// it. raster_pages may be switched while running, so it isn't asked here.
		const bool traced = RD::get_singleton()->get_cluster_acceleration_structure_capabilities().supported && (bool(GLOBAL_GET("rendering/streaming/path_traced_pages")) || bool(GLOBAL_GET("rendering/streaming/hit_streaming")));
		stream_geometry = traced || geometry_pages_drawable();
		if (!stream_geometry) {
			print_verbose("Geometry streaming: nothing on this device can read the pages (no mesh shaders, or too small ones); meshes stay whole.");
		}
	}
	release_mesh_buffers = stream_geometry && bool(GLOBAL_GET("rendering/streaming/release_mesh_buffers"));

	default_rd_storage_buffer = RD::get_singleton()->storage_buffer_create(sizeof(uint32_t) * 4);
	{
		Vector<uint8_t> zero;
		// Read by address too, where a driver may move the state's own reads above the check of its header.
		zero.resize_initialized(sizeof(float) * 4 * 16);
		BitField<RD::BufferCreationBits> flags = 0;
		if (RD::get_singleton()->has_feature(RD::SUPPORTS_BUFFER_DEVICE_ADDRESS)) {
			flags.set_flag(RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT);
		}
		instance_state_dummy_buffer = RD::get_singleton()->storage_buffer_create(zero.size(), zero, 0, flags);
	}

	//default rd buffers
	{
		Vector<uint8_t> buffer;
		{
			buffer.resize(sizeof(float) * 3);
			{
				uint8_t *w = buffer.ptrw();
				float *fptr = reinterpret_cast<float *>(w);
				fptr[0] = 0.0;
				fptr[1] = 0.0;
				fptr[2] = 0.0;
			}
			mesh_default_rd_buffers[DEFAULT_RD_BUFFER_VERTEX] = RD::get_singleton()->vertex_buffer_create(buffer.size(), buffer);
		}

		{ //normal
			buffer.resize(sizeof(float) * 3);
			{
				uint8_t *w = buffer.ptrw();
				float *fptr = reinterpret_cast<float *>(w);
				fptr[0] = 1.0;
				fptr[1] = 0.0;
				fptr[2] = 0.0;
			}
			mesh_default_rd_buffers[DEFAULT_RD_BUFFER_NORMAL] = RD::get_singleton()->vertex_buffer_create(buffer.size(), buffer);
		}

		{ //tangent
			buffer.resize(sizeof(float) * 4);
			{
				uint8_t *w = buffer.ptrw();
				float *fptr = reinterpret_cast<float *>(w);
				fptr[0] = 1.0;
				fptr[1] = 0.0;
				fptr[2] = 0.0;
				fptr[3] = 0.0;
			}
			mesh_default_rd_buffers[DEFAULT_RD_BUFFER_TANGENT] = RD::get_singleton()->vertex_buffer_create(buffer.size(), buffer);
		}

		{ //color
			buffer.resize(sizeof(float) * 4);
			{
				uint8_t *w = buffer.ptrw();
				float *fptr = reinterpret_cast<float *>(w);
				fptr[0] = 1.0;
				fptr[1] = 1.0;
				fptr[2] = 1.0;
				fptr[3] = 1.0;
			}
			mesh_default_rd_buffers[DEFAULT_RD_BUFFER_COLOR] = RD::get_singleton()->vertex_buffer_create(buffer.size(), buffer);
		}

		{ //tex uv 1
			buffer.resize(sizeof(float) * 2);
			{
				uint8_t *w = buffer.ptrw();
				float *fptr = reinterpret_cast<float *>(w);
				fptr[0] = 0.0;
				fptr[1] = 0.0;
			}
			mesh_default_rd_buffers[DEFAULT_RD_BUFFER_TEX_UV] = RD::get_singleton()->vertex_buffer_create(buffer.size(), buffer);
		}
		{ //tex uv 2
			buffer.resize(sizeof(float) * 2);
			{
				uint8_t *w = buffer.ptrw();
				float *fptr = reinterpret_cast<float *>(w);
				fptr[0] = 0.0;
				fptr[1] = 0.0;
			}
			mesh_default_rd_buffers[DEFAULT_RD_BUFFER_TEX_UV2] = RD::get_singleton()->vertex_buffer_create(buffer.size(), buffer);
		}

		for (int i = 0; i < RSE::ARRAY_CUSTOM_COUNT; i++) {
			buffer.resize(sizeof(float) * 4);
			{
				uint8_t *w = buffer.ptrw();
				float *fptr = reinterpret_cast<float *>(w);
				fptr[0] = 0.0;
				fptr[1] = 0.0;
				fptr[2] = 0.0;
				fptr[3] = 0.0;
			}
			mesh_default_rd_buffers[DEFAULT_RD_BUFFER_CUSTOM0 + i] = RD::get_singleton()->vertex_buffer_create(buffer.size(), buffer);
		}

		{ //bones
			buffer.resize(sizeof(uint32_t) * 4);
			{
				uint8_t *w = buffer.ptrw();
				uint32_t *fptr = reinterpret_cast<uint32_t *>(w);
				fptr[0] = 0;
				fptr[1] = 0;
				fptr[2] = 0;
				fptr[3] = 0;
			}
			mesh_default_rd_buffers[DEFAULT_RD_BUFFER_BONES] = RD::get_singleton()->vertex_buffer_create(buffer.size(), buffer);
		}

		{ //weights
			buffer.resize(sizeof(float) * 4);
			{
				uint8_t *w = buffer.ptrw();
				float *fptr = reinterpret_cast<float *>(w);
				fptr[0] = 0.0;
				fptr[1] = 0.0;
				fptr[2] = 0.0;
				fptr[3] = 0.0;
			}
			mesh_default_rd_buffers[DEFAULT_RD_BUFFER_WEIGHTS] = RD::get_singleton()->vertex_buffer_create(buffer.size(), buffer);
		}
	}

	{
		Vector<String> modes;
		modes.push_back("");
		modes.push_back("\n#define MODE_CARDS\n");
		multimesh_animation_shader.shader.initialize(modes);
		multimesh_animation_shader.version = multimesh_animation_shader.shader.version_create();
		multimesh_animation_shader.version_shader = multimesh_animation_shader.shader.version_get_shader(multimesh_animation_shader.version, 0);
		multimesh_animation_shader.pipeline = RD::get_singleton()->compute_pipeline_create(multimesh_animation_shader.version_shader);
		multimesh_animation_shader.cards_shader = multimesh_animation_shader.shader.version_get_shader(multimesh_animation_shader.version, 1);
		multimesh_animation_shader.cards_pipeline = RD::get_singleton()->compute_pipeline_create(multimesh_animation_shader.cards_shader);
	}

	{
		Vector<String> skeleton_modes;
		skeleton_modes.push_back("\n#define MODE_2D\n");
		skeleton_modes.push_back("");

		skeleton_shader.shader.initialize(skeleton_modes);
		skeleton_shader.version = skeleton_shader.shader.version_create();
		for (int i = 0; i < SkeletonShader::SHADER_MODE_MAX; i++) {
			skeleton_shader.version_shader[i] = skeleton_shader.shader.version_get_shader(skeleton_shader.version, i);
			skeleton_shader.pipeline[i] = RD::get_singleton()->compute_pipeline_create(skeleton_shader.version_shader[i]);
		}

		{
			Vector<RD::Uniform> uniforms;
			{
				RD::Uniform u;
				u.binding = 0;
				u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
				u.append_id(default_rd_storage_buffer);
				uniforms.push_back(u);
			}
			skeleton_shader.default_skeleton_uniform_set = RD::get_singleton()->uniform_set_create(uniforms, skeleton_shader.version_shader[0], SkeletonShader::UNIFORM_SET_SKELETON);
		}
	}

	if (!OS::get_singleton()->get_environment("BERLENGA_GEOMETRY_STREAMING_SELFTEST").is_empty()) {
		GeometryStreaming::self_test(RD::get_singleton()); // docs/ideas/geometry-streaming-pool.md
	}
	if (!OS::get_singleton()->get_environment("BERLENGA_CLAS_POOL_SELFTEST").is_empty()) {
		ClasPool::self_test(RD::get_singleton()); // docs/ideas/geometry-streaming-pool.md step 5
	}
	if (!OS::get_singleton()->get_environment("BERLENGA_PAGE_CLAS_RECORDS_SELFTEST").is_empty()) {
		PageClasRecords::self_test(RD::get_singleton()); // docs/ideas/geometry-streaming-pool.md step 5d
	}
	if (!OS::get_singleton()->get_environment("BERLENGA_SETTLED_READS_SELFTEST").is_empty()) {
		settled_reads_self_test(RD::get_singleton()); // docs/ideas/settled-buffers.md
	}
}

MeshStorage::~MeshStorage() {
	// The builds run at low priority, a few at a time: the running ones stop at their next check rather than hold the exit.
	for (ClusterBuild *build : cluster_build_queue) {
		memdelete(build);
	}
	cluster_build_queue.clear();
	for (ClusterBuild *build : cluster_builds) {
		build->cancelled.set();
	}
	_meshlets_free_all();
	_levels_free_all();

	for (ClusterBuild *build : cluster_builds) {
		WorkerThreadPool::get_singleton()->wait_for_task_completion(build->task);
		memdelete(build);
	}
	cluster_builds.clear();
	if (geometry_streaming) {
		if (geometry_page_raster) {
			memdelete(geometry_page_raster);
			geometry_page_raster = nullptr;
		}
		memdelete(geometry_streaming); // Its surfaces' pages go with it.
		geometry_streaming = nullptr;
	}
	//def buffers
	for (int i = 0; i < DEFAULT_RD_BUFFER_MAX; i++) {
		RD::get_singleton()->free_rid(mesh_default_rd_buffers[i]);
	}

	skeleton_shader.shader.version_free(skeleton_shader.version);
	multimesh_animation_shader.shader.version_free(multimesh_animation_shader.version);

	RD::get_singleton()->free_rid(default_rd_storage_buffer);
	RD::get_singleton()->free_rid(instance_state_dummy_buffer);
	if (instance_state_group != UINT32_MAX) {
		RD::get_singleton()->buffer_group_free(instance_state_group);
	}

	singleton = nullptr;
}

bool MeshStorage::free(RID p_rid) {
	if (owns_mesh(p_rid)) {
		mesh_free(p_rid);
		return true;
	} else if (owns_mesh_instance(p_rid)) {
		mesh_instance_free(p_rid);
		return true;
	} else if (owns_multimesh(p_rid)) {
		multimesh_free(p_rid);
		return true;
	} else if (owns_skeleton(p_rid)) {
		skeleton_free(p_rid);
		return true;
	}

	return false;
}

/* MESH API */

RID MeshStorage::mesh_allocate() {
	return mesh_owner.allocate_rid();
}

void MeshStorage::mesh_initialize(RID p_rid) {
	mesh_owner.initialize_rid(p_rid, Mesh());
}

void MeshStorage::mesh_free(RID p_rid) {
	mesh_clear(p_rid);
	mesh_set_shadow_mesh(p_rid, RID());
	Mesh *mesh = mesh_owner.get_or_null(p_rid);
	ERR_FAIL_NULL(mesh);

	mesh->dependency.deleted_notify(p_rid);
	if (mesh->instances.size()) {
		ERR_PRINT("deleting mesh with active instances");
	}
	if (mesh->shadow_owners.size()) {
		for (Mesh *E : mesh->shadow_owners) {
			Mesh *shadow_owner = E;
			shadow_owner->shadow_mesh = RID();
			shadow_owner->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_MESH);
		}
	}
	mesh_owner.free(p_rid);
}

void MeshStorage::mesh_set_blend_shape_count(RID p_mesh, int p_blend_shape_count) {
	ERR_FAIL_COND(p_blend_shape_count < 0);

	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL(mesh);

	ERR_FAIL_COND(mesh->surface_count > 0); //surfaces already exist

	mesh->blend_shape_count = p_blend_shape_count;
}

// LOD::draws_nothing. Such a level is a triangle or two: a longer one isn't read.
bool MeshStorage::_lod_draws_nothing(const Vector<uint8_t> &p_index_data, bool p_index_16) {
	const uint32_t count = p_index_data.size() / (p_index_16 ? sizeof(uint16_t) : sizeof(uint32_t));
	if (count == 0 || count > 12) {
		return false;
	}
	const auto index = [&](uint32_t p_i) { return p_index_16 ? uint32_t(reinterpret_cast<const uint16_t *>(p_index_data.ptr())[p_i]) : reinterpret_cast<const uint32_t *>(p_index_data.ptr())[p_i]; };
	for (uint32_t i = 0; i + 2 < count; i += 3) {
		if (index(i) != index(i + 1) && index(i + 1) != index(i + 2) && index(i) != index(i + 2)) {
			return false;
		}
	}
	return true;
}

// Step 5 (docs/ideas/gpu-driven-plants.md): a big triangle mesh split into clusters of up to 128 triangles
// (meshoptimizer's meshlets, built for culling with a cone weight), the shape every GPU-driven renderer culls at
// (Haar and Aaltonen 2015, AC Unity's 64-triangle clusters; Wihlidal 2016; Karis 2021, Nanite; Anvil's micropolygon
// pipeline, GDC 2026). Returns the indices in cluster order, in the surface's index format, and the table.
static bool _mesh_cluster_positions(const RenderingServerTypes::SurfaceData &p_surface, LocalVector<float> &r_positions) {
	if (p_surface.primitive != RSE::PRIMITIVE_TRIANGLES || p_surface.index_count < 3 || p_surface.vertex_count == 0 || (p_surface.format & RSE::ARRAY_FLAG_USE_2D_VERTICES) || !(p_surface.format & RSE::ARRAY_FORMAT_VERTEX)) {
		return false;
	}
	const bool compressed = p_surface.format & RSE::ARRAY_FLAG_COMPRESS_ATTRIBUTES;
	// The vertex buffer starts with the positions, a stream of their own (float3, or 4 x uint16 over the AABB when
	// compressed); normals and tangents follow in a second stream.
	const uint32_t stride = compressed ? 8 : 12;
	if (uint64_t(stride) * p_surface.vertex_count > uint64_t(p_surface.vertex_data.size())) {
		return false;
	}
	r_positions.resize(p_surface.vertex_count * 3);
	const uint8_t *vr = p_surface.vertex_data.ptr();
	for (uint32_t v = 0; v < p_surface.vertex_count; v++) {
		const uint8_t *src = vr + v * stride;
		if (compressed) {
			uint16_t q[3];
			memcpy(q, src, sizeof(q));
			for (int a = 0; a < 3; a++) {
				r_positions[v * 3 + a] = float(p_surface.aabb.position[a] + p_surface.aabb.size[a] * (real_t(q[a]) / 65535.0));
			}
		} else {
			memcpy(&r_positions[v * 3], src, sizeof(float) * 3);
		}
	}
	return true;
}

#ifdef MODULE_MESHOPTIMIZER_ENABLED
// One row of a cluster table (MeshStorage::CLUSTER_ROW_SIZE bytes, ClusterPack's input): culling sphere,
// normal cone, cone apex, index range, then for cluster LOD the bounds of the cluster's own group and of the group
// it was simplified from, and their errors (FLT_MAX: never coarse enough; -1: original geometry, nothing finer).
// The cluster's longest triangle edge in mesh units (Nanite keeps it per cluster, FPackedCluster's
// LODErrorAndEdgeLength): the software rasterizer's split tests it on screen instead of the mean-edge estimate.
static float _mesh_cluster_max_edge(const uint32_t *p_indices, uint32_t p_index_count, const float *p_positions) {
	float longest = 0.0f;
	for (uint32_t t = 0; t + 2 < p_index_count; t += 3) {
		for (uint32_t e = 0; e < 3; e++) {
			const float *a = p_positions + p_indices[t + e] * 3;
			const float *b = p_positions + p_indices[t + (e + 1) % 3] * 3;
			const float dx = a[0] - b[0];
			const float dy = a[1] - b[1];
			const float dz = a[2] - b[2];
			longest = MAX(longest, dx * dx + dy * dy + dz * dz);
		}
	}
	return Math::sqrt(longest);
}

static void _mesh_cluster_row(uint8_t *r_row, const meshopt_Bounds &p_bounds, uint32_t p_first, uint32_t p_count, const float *p_self, const float *p_refined, float p_self_error, float p_refined_error, float p_max_edge) {
	float row[28] = {};
	row[0] = p_bounds.center[0];
	row[1] = p_bounds.center[1];
	row[2] = p_bounds.center[2];
	row[3] = p_bounds.radius;
	row[4] = p_bounds.cone_axis[0];
	row[5] = p_bounds.cone_axis[1];
	row[6] = p_bounds.cone_axis[2];
	row[7] = p_bounds.cone_cutoff;
	row[8] = p_bounds.cone_apex[0];
	row[9] = p_bounds.cone_apex[1];
	row[10] = p_bounds.cone_apex[2];
	if (p_self) {
		memcpy(&row[16], p_self, sizeof(float) * 4);
	}
	if (p_refined) {
		memcpy(&row[20], p_refined, sizeof(float) * 4);
	}
	row[24] = p_self_error;
	row[25] = p_refined_error;
	memcpy(r_row, row, sizeof(row));
	uint32_t max_edge_bits;
	memcpy(&max_edge_bits, &p_max_edge, sizeof(max_edge_bits));
	const uint32_t range[4] = { p_first, p_count, max_edge_bits, 0 };
	memcpy(r_row + 48, range, sizeof(range));
}
#endif

// Clusters of one index set (the full mesh or one LOD). Returns the indices in cluster order, in the same index
// format, and the table: 64 bytes per cluster (sphere, cone axis and cutoff, cone apex, first index and count).
// r_own_indices: the index set is in cluster order as it is (ClusterOrder), and r_indices is p_index_data itself.
static bool _mesh_build_clusters(const LocalVector<float> &p_positions, const Vector<uint8_t> &p_index_data, bool p_index_16, Vector<uint8_t> &r_indices, Vector<uint8_t> &r_table, uint32_t &r_count, bool &r_own_indices) {
	r_own_indices = false;
#ifdef MODULE_MESHOPTIMIZER_ENABLED
	const uint32_t index_size = p_index_16 ? 2 : 4;
	const uint32_t index_count = p_index_data.size() / index_size;
	const uint32_t vertex_count = p_positions.size() / 3;
	if (index_count < 3) {
		return false;
	}
	LocalVector<uint32_t> indices;
	indices.resize(index_count);
	for (uint32_t i = 0; i < index_count; i++) {
		if (p_index_16) {
			uint16_t x;
			memcpy(&x, p_index_data.ptr() + i * 2, 2);
			indices[i] = x;
		} else {
			memcpy(&indices[i], p_index_data.ptr() + i * 4, 4);
		}
		if (indices[i] >= vertex_count) {
			return false;
		}
	}
	LocalVector<uint32_t> starts;
	if (ClusterOrder::read(indices.ptr(), index_count / 3, vertex_count, starts)) {
		const uint32_t cluster_count = starts.size() - 1;
		r_table.resize(cluster_count * MeshStorage::CLUSTER_ROW_SIZE);
		uint8_t *tw = r_table.ptrw();
		for (uint32_t c = 0; c < cluster_count; c++) {
			const uint32_t first = starts[c] * 3;
			const uint32_t corners = (starts[c + 1] - starts[c]) * 3;
			// Two corners swapped for the cone, as below.
			unsigned int flipped[ClusterOrder::MAX_TRIANGLES * 3];
			for (uint32_t t = 0; t < corners; t += 3) {
				flipped[t + 0] = indices[first + t + 0];
				flipped[t + 1] = indices[first + t + 2];
				flipped[t + 2] = indices[first + t + 1];
			}
			const meshopt_Bounds b = meshopt_computeClusterBounds(flipped, corners, p_positions.ptr(), vertex_count, sizeof(float) * 3);
			_mesh_cluster_row(tw + c * MeshStorage::CLUSTER_ROW_SIZE, b, first, corners, nullptr, nullptr, FLT_MAX, -1.0f, _mesh_cluster_max_edge(&indices[first], corners, p_positions.ptr()));
		}
		r_indices = p_index_data;
		r_count = cluster_count;
		r_own_indices = true;
		return true;
	}
	const size_t max_vertices = ClusterOrder::MAX_VERTICES;
	const size_t max_triangles = ClusterOrder::MAX_TRIANGLES;
	const size_t bound = meshopt_buildMeshletsBound(indices.size(), max_vertices, max_triangles);
	LocalVector<meshopt_Meshlet> meshlets;
	meshlets.resize(bound);
	LocalVector<unsigned int> meshlet_vertices;
	meshlet_vertices.resize(bound * max_vertices);
	LocalVector<unsigned char> meshlet_triangles;
	meshlet_triangles.resize(bound * max_triangles * 3);
	const size_t count = meshopt_buildMeshlets(meshlets.ptr(), meshlet_vertices.ptr(), meshlet_triangles.ptr(), indices.ptr(), indices.size(), p_positions.ptr(), vertex_count, sizeof(float) * 3, max_vertices, max_triangles, ClusterOrder::CONE_WEIGHT);
	if (count == 0) {
		return false;
	}
	r_indices.resize(index_count * index_size);
	r_table.resize(count * MeshStorage::CLUSTER_ROW_SIZE);
	uint8_t *iw = r_indices.ptrw();
	uint8_t *tw = r_table.ptrw();
	uint32_t at = 0;
	for (size_t m = 0; m < count; m++) {
		const meshopt_Meshlet &ml = meshlets[m];
		// Godot's front faces wind clockwise, meshoptimizer's counter-clockwise: the cone comes from the triangles
		// with two corners swapped, so its axis and apex face the way the drawn faces do.
		unsigned char flipped[128 * 3];
		for (uint32_t t = 0; t < ml.triangle_count; t++) {
			flipped[t * 3 + 0] = meshlet_triangles[ml.triangle_offset + t * 3 + 0];
			flipped[t * 3 + 1] = meshlet_triangles[ml.triangle_offset + t * 3 + 2];
			flipped[t * 3 + 2] = meshlet_triangles[ml.triangle_offset + t * 3 + 1];
		}
		const meshopt_Bounds b = meshopt_computeMeshletBounds(&meshlet_vertices[ml.vertex_offset], flipped, ml.triangle_count, p_positions.ptr(), vertex_count, sizeof(float) * 3);
		const uint32_t first = at;
		uint32_t cluster_indices[128 * 3];
		for (uint32_t t = 0; t < ml.triangle_count * 3; t++) {
			const uint32_t vi = meshlet_vertices[ml.vertex_offset + meshlet_triangles[ml.triangle_offset + t]];
			cluster_indices[t] = vi;
			if (p_index_16) {
				const uint16_t x = uint16_t(vi);
				memcpy(iw + at * 2, &x, 2);
			} else {
				memcpy(iw + at * 4, &vi, 4);
			}
			at++;
		}
		_mesh_cluster_row(tw + m * MeshStorage::CLUSTER_ROW_SIZE, b, first, ml.triangle_count * 3, nullptr, nullptr, FLT_MAX, -1.0f, _mesh_cluster_max_edge(cluster_indices, ml.triangle_count * 3, p_positions.ptr()));
	}
	// meshoptimizer leaves out degenerate triangles (two equal indices: no pixels), so the clusters may hold fewer
	// indices than the surface; the rest of the buffer stays unused.
	ERR_FAIL_COND_V(at > index_count, false);
	memset(iw + at * index_size, 0, (index_count - at) * index_size);
	r_count = count;
	return true;
#else
	return false;
#endif
}

// Step 5c (docs/ideas/gpu-driven-plants.md): the cluster LOD hierarchy of a big mesh, Nanite's DAG (Karis 2021) as
// meshoptimizer's clusterlod builds it (Kapoulkine 2025): clusters of 128, grouped and simplified together with
// their shared borders locked, level after level. Every level's clusters go into one index buffer, each row
// carrying its own group's simplified bounds and the bounds of the group it came from: the GPU draws a cluster when
// its own group is too coarse for the view and the finer one fine enough, the cut Nanite draws, crack-free.
// BERLENGA_CLUSTER_PAGES_DUMP=DIR: each hierarchy's page source as DIR/pages_<clusters>_<n>.bin, for
// tools/cluster_cut_check.cpp (which replays the streamed cut on it). Little-endian uint32 counts, then arrays:
// clusters, page groups, hierarchy groups + 1, parents; table rows (CLUSTER_ROW_SIZE bytes each); per cluster
// cluster_group, cluster_source_group, cluster_refined; refined_group_offsets; refined_groups; per page group depth;
// group_parent_offsets; group_parents.
static void _dump_cluster_pages(const MeshStorage::ClusterPages &p_pages) {
	static const String dir = OS::get_singleton()->get_environment("BERLENGA_CLUSTER_PAGES_DUMP");
	if (dir.is_empty()) {
		return;
	}
	static SafeNumeric<uint32_t> serial;
	const String path = dir.path_join(vformat("pages_%d_%d.bin", p_pages.cluster_count, serial.increment()));
	Ref<FileAccess> f = FileAccess::open(path, FileAccess::WRITE);
	ERR_FAIL_COND_MSG(f.is_null(), "Can't write " + path);
	const uint32_t counts[4] = { p_pages.cluster_count, p_pages.groups.size(), p_pages.refined_group_offsets.size(), p_pages.group_parents.size() };
	f->store_buffer(reinterpret_cast<const uint8_t *>(counts), sizeof(counts));
	f->store_buffer(p_pages.table.ptr(), p_pages.table.size());
	f->store_buffer(reinterpret_cast<const uint8_t *>(p_pages.cluster_group.ptr()), p_pages.cluster_group.size() * 4);
	f->store_buffer(reinterpret_cast<const uint8_t *>(p_pages.cluster_source_group.ptr()), p_pages.cluster_source_group.size() * 4);
	f->store_buffer(reinterpret_cast<const uint8_t *>(p_pages.cluster_refined.ptr()), p_pages.cluster_refined.size() * 4);
	f->store_buffer(reinterpret_cast<const uint8_t *>(p_pages.refined_group_offsets.ptr()), p_pages.refined_group_offsets.size() * 4);
	f->store_buffer(reinterpret_cast<const uint8_t *>(p_pages.refined_groups.ptr()), p_pages.refined_groups.size() * 4);
	for (const MeshStorage::ClusterGroup &group : p_pages.groups) {
		f->store_32(uint32_t(group.depth));
	}
	f->store_buffer(reinterpret_cast<const uint8_t *>(p_pages.group_parent_offsets.ptr()), p_pages.group_parent_offsets.size() * 4);
	f->store_buffer(reinterpret_cast<const uint8_t *>(p_pages.group_parents.ptr()), p_pages.group_parents.size() * 4);
}

// Area of a cluster's triangles (p_indices into p_positions, float3).
static double _mesh_cluster_area(const unsigned int *p_indices, size_t p_index_count, const float *p_positions) {
	double area = 0.0;
	for (size_t t = 0; t + 2 < p_index_count; t += 3) {
		const float *a = p_positions + p_indices[t + 0] * 3;
		const float *b = p_positions + p_indices[t + 1] * 3;
		const float *c = p_positions + p_indices[t + 2] * 3;
		const Vector3 e1(b[0] - a[0], b[1] - a[1], b[2] - a[2]);
		const Vector3 e2(c[0] - a[0], c[1] - a[1], c[2] - a[2]);
		area += 0.5 * double(e1.cross(e2).length());
	}
	return area;
}

// Coverage bound for foliage hierarchies. The simplifier's error is a distance, so a group passes the cut once that
// distance is under a pixel; leaves are mostly open border, so a sub-pixel shift of every edge still loses a large
// share of the plant's area (a fern at 50 px kept 65% of its alpha-tested coverage at the 1 px cut even with dilated
// borders; Nanite's Preserve Area has the same limit, and UE 5.7 hands far foliage to voxels). Here a group's error is
// raised so that the area it has lost against the original triangles it stands for, A (m^2), stays within
// p_max_px2 square pixels where the cut draws it: the cut takes a group while error * s <= 1 px (s: pixels per metre),
// and A * s^2 <= p_max_px2 holds for every such s when error >= sqrt(A / p_max_px2). Plain triangle area is enough:
// alpha-weighted area gave the same cuts on fern, bamboo and beech leaf surfaces. Errors are then made monotonic again
// (a group at least as coarse as every group its clusters came from), as the cut needs.
static void _mesh_cluster_coverage_error(LocalVector<clodBounds> &r_groups, const LocalVector<uint32_t> &p_cluster_group, const LocalVector<int> &p_cluster_refined, const LocalVector<double> &p_cluster_area, float p_max_px2) {
	const uint32_t group_count = r_groups.size();
	const uint32_t cluster_count = p_cluster_group.size();
	// Per cluster: the original area it stands for (its own for original clusters, a share of its source group's).
	LocalVector<double> original;
	original.resize(cluster_count);
	LocalVector<double> group_original; // per group: the original area of its clusters
	LocalVector<double> simplified_area; // per group: the area of the clusters simplified from it
	group_original.resize(group_count);
	simplified_area.resize(group_count);
	for (uint32_t g = 0; g < group_count; g++) {
		group_original[g] = 0.0;
		simplified_area[g] = 0.0;
	}
	for (uint32_t c = 0; c < cluster_count; c++) {
		if (p_cluster_refined[c] >= 0) {
			simplified_area[p_cluster_refined[c]] += p_cluster_area[c];
		}
	}
	// clodBuild emits groups finest first, and a cluster comes out with the group it belongs to, after the group it was
	// simplified from: so by cluster order, a cluster's source group is complete before the cluster is reached.
	for (uint32_t c = 0; c < cluster_count; c++) {
		const int refined = p_cluster_refined[c];
		if (refined < 0) {
			original[c] = p_cluster_area[c];
		} else {
			original[c] = simplified_area[refined] > 0.0 ? group_original[refined] * p_cluster_area[c] / simplified_area[refined] : 0.0;
		}
		group_original[p_cluster_group[c]] += original[c];
	}
	for (uint32_t g = 0; g < group_count; g++) {
		if (r_groups[g].error == FLT_MAX || simplified_area[g] <= 0.0) {
			continue; // A root, or a group nothing was simplified from.
		}
		const double lost = Math::abs(group_original[g] - simplified_area[g]); // Lost, or grown by the dilation.
		r_groups[g].error = MAX(r_groups[g].error, float(Math::sqrt(lost / double(p_max_px2))));
	}
	for (uint32_t c = 0; c < cluster_count; c++) {
		if (p_cluster_refined[c] < 0) {
			continue;
		}
		clodBounds &own = r_groups[p_cluster_group[c]];
		own.error = MAX(own.error, r_groups[p_cluster_refined[c]].error); // FLT_MAX (roots) stays.
	}
}

// Whether a mesh is thin, open pieces (leaves, cards, needles, blades): an eighth or more of its edges belong to one
// triangle alone (a leaf of 8 triangles has 6 of 15, a long blade five vertices wide 2 of 13; a sheet of a thousand
// triangles has a few in a hundred). Vertices are taken by position, so neither UV seams nor hard edges count as open, and
// two faces on the same points (a card built with a back) count as one.
static bool _mesh_is_thin_pieces(const LocalVector<uint32_t> &p_indices, const LocalVector<float> &p_positions) {
	const uint32_t vertex_count = p_positions.size() / 3;
	LocalVector<unsigned int> same;
	same.resize(vertex_count);
	meshopt_generateVertexRemap(same.ptr(), p_indices.ptr(), p_indices.size(), p_positions.ptr(), vertex_count, sizeof(float) * 3);
	struct Face {
		uint32_t v[3];
		bool operator<(const Face &p_other) const {
			return v[0] != p_other.v[0] ? v[0] < p_other.v[0] : (v[1] != p_other.v[1] ? v[1] < p_other.v[1] : v[2] < p_other.v[2]);
		}
	};
	LocalVector<Face> faces;
	faces.reserve(p_indices.size() / 3);
	for (uint32_t t = 0; t + 2 < p_indices.size(); t += 3) {
		Face face = { { same[p_indices[t]], same[p_indices[t + 1]], same[p_indices[t + 2]] } };
		if (face.v[0] > face.v[1]) {
			SWAP(face.v[0], face.v[1]);
		}
		if (face.v[1] > face.v[2]) {
			SWAP(face.v[1], face.v[2]);
		}
		if (face.v[0] > face.v[1]) {
			SWAP(face.v[0], face.v[1]);
		}
		if (face.v[0] != face.v[1] && face.v[1] != face.v[2]) {
			faces.push_back(face);
		}
	}
	faces.sort();
	LocalVector<uint64_t> edges;
	edges.reserve(faces.size() * 3);
	for (uint32_t i = 0; i < faces.size(); i++) {
		const Face &face = faces[i];
		if (i > 0 && !(faces[i - 1] < face)) {
			continue;
		}
		edges.push_back((uint64_t(face.v[0]) << 32) | face.v[1]);
		edges.push_back((uint64_t(face.v[1]) << 32) | face.v[2]);
		edges.push_back((uint64_t(face.v[0]) << 32) | face.v[2]);
	}
	edges.sort();
	uint32_t kinds = 0;
	uint32_t open = 0;
	for (uint32_t i = 0; i < edges.size();) {
		uint32_t end = i + 1;
		while (end < edges.size() && edges[end] == edges[i]) {
			end++;
		}
		kinds++;
		open += end - i == 1 ? 1 : 0;
		i = end;
	}
	return kinds > 0 && uint64_t(open) * 8 >= kinds;
}

// p_foliage: dilate open cluster borders as the levels simplify (positions kept per cluster in r_pages), for the pages
// only. p_foliage_coverage_error: with p_foliage, the area in square pixels a group may lose at the 1 px cut (0: no
// bound; rendering/gpu_driven/cluster_foliage_coverage_error). p_vertex_bytes: what a page stores per cluster vertex,
// to size groups to pages.
static bool _mesh_build_cluster_dag(const RenderingServerTypes::SurfaceData &p_surface, const LocalVector<float> &p_positions, bool p_index_16, bool p_foliage, float p_foliage_coverage_error, const MeshStorage::ClusterCards &p_cards, uint32_t p_vertex_bytes, const SafeFlag &p_cancelled, Vector<uint8_t> &r_indices, Vector<uint8_t> &r_table, uint32_t &r_count, MeshStorage::ClusterPages &r_pages) {
#ifdef MODULE_MESHOPTIMIZER_ENABLED
	const uint32_t index_size = p_index_16 ? 2 : 4;
	const uint32_t vertex_count = p_positions.size() / 3;
	LocalVector<uint32_t> indices;
	indices.resize(p_surface.index_count);
	for (uint32_t i = 0; i < p_surface.index_count; i++) {
		if (p_index_16) {
			uint16_t x;
			memcpy(&x, p_surface.index_data.ptr() + i * 2, 2);
			indices[i] = x;
		} else {
			memcpy(&indices[i], p_surface.index_data.ptr() + i * 4, 4);
		}
		if (indices[i] >= vertex_count) {
			return false;
		}
	}
	// Collapsing edges takes leaves, cards and blades away, and with them a plant's covered area, long before the error (a
	// distance) says so: a tree went bare at a 2 px mesh LOD threshold. Such a mesh keeps its own levels of detail, cut into
	// clusters each (docs/ideas/mobile-cluster-culling.md).
	if (!p_foliage && _mesh_is_thin_pieces(indices, p_positions)) {
		return false;
	}
	// Normals steer the simplifier (attribute-aware), as the clusterlod demo weighs them.
	LocalVector<float> normals;
	float normal_weights[3] = { 0.5f, 0.5f, 0.5f };
	if (p_surface.format & RSE::ARRAY_FORMAT_NORMAL) {
		const Array arrays = RenderingServer::get_singleton()->mesh_create_arrays_from_surface_data(p_surface);
		const PackedVector3Array n = arrays[RSE::ARRAY_NORMAL];
		if (uint32_t(n.size()) == vertex_count) {
			normals.resize(vertex_count * 3);
			for (uint32_t v = 0; v < vertex_count; v++) {
				normals[v * 3 + 0] = n[v].x;
				normals[v * 3 + 1] = n[v].y;
				normals[v * 3 + 2] = n[v].z;
			}
		}
	}

	// Leaf cards (mesh_set_cluster_foliage_cards()): the mesh's shader shrinks them out by rank and grows the survivors
	// (SpeedTree's leaf reduction), so the plant keeps its covered area at every distance; simplifying a card's
	// triangles instead loses that area wherever cards are smaller than a pixel, which no border dilation recovers
	// (UE 5.7 hands such foliage to voxels). Cards therefore keep their triangles, in clusters of cards that leave at
	// about the same distance, and a card cluster's row draws until the camera is past the distance at which the
	// shader has shrunk all of its cards to nothing (its own error: minus that distance). Cards that never leave
	// (rank at most min_rank) are root rows. Everything else goes through the hierarchy as before.
	LocalVector<uint32_t> stem_indices; // triangles that are not cards
	LocalVector<uint32_t> card_triangles; // card triangles (first index)
	LocalVector<float> card_distance; // per card triangle: where the shader has shrunk it to nothing (FLT_MAX: never)
	LocalVector<Vector3> card_pivot;
	const bool cards = p_foliage && p_cards.reach > 0.0f && (p_surface.format & RSE::ARRAY_FORMAT_CUSTOM0) && ((p_surface.format >> RSE::ARRAY_FORMAT_CUSTOM0_SHIFT) & RSE::ARRAY_FORMAT_CUSTOM_MASK) == RSE::ARRAY_CUSTOM_RGBA_FLOAT;
	if (cards) {
		const Array arrays = RenderingServer::get_singleton()->mesh_create_arrays_from_surface_data(p_surface);
		const PackedFloat32Array custom0 = arrays[RSE::ARRAY_CUSTOM0];
		if (uint32_t(custom0.size()) == vertex_count * 4) {
			for (uint32_t t = 0; t + 2 < indices.size(); t += 3) {
				bool card = true;
				float distance = 0.0f;
				for (uint32_t k = 0; k < 3 && card; k++) {
					const float w = custom0[indices[t + k] * 4 + 3];
					card = w >= 1.0f;
					const float rank = w - Math::floor(w);
					// The shader's card is gone once keep x 1.1 <= rank, keep = length x 935 / 4 / distance at most.
					const float d = rank > p_cards.min_rank ? float(Math::floor(w)) * 0.001f * p_cards.reach / rank : FLT_MAX;
					distance = MAX(distance, d);
				}
				if (!card) {
					stem_indices.push_back(indices[t + 0]);
					stem_indices.push_back(indices[t + 1]);
					stem_indices.push_back(indices[t + 2]);
					continue;
				}
				const uint32_t v = indices[t];
				card_triangles.push_back(t);
				card_distance.push_back(distance);
				card_pivot.push_back(Vector3(custom0[v * 4 + 0], custom0[v * 4 + 1], custom0[v * 4 + 2]));
			}
		}
	}
	const bool card_split = !card_triangles.is_empty();

	// 128-triangle clusters in groups of about 16, so a group fits one 128 KB page: 16 x (128 vertices x 40 B + 128
	// triangles x 3 B + 16 B) = 88 KB with a plain vertex layout. The partitioner can overshoot its target (by up to a
	// third), and foliage carries more streams per vertex: such groups are split into page-sized runs below.
	clodConfig config = clodDefaultConfig(128);
	config.partition_size = 16;
	// Regular simplification only: it keeps attribute seams (UVs, hard normals) where permissive and sloppy would cross
	// them; a group that cannot simplify far enough stays finer, which costs triangles, never looks.
	config.simplify_permissive = false;
	config.simplify_fallback_permissive = false;
	config.simplify_fallback_sloppy = false;
	config.optimize_bounds = true;
	// Foliage loses area as its open borders (card and leaf edges) collapse; clodBuild pushes them out along the
	// surface to keep it (meshoptimizer 1.3, the area preservation Nanite used for foliage before UE 5.7's voxels). It
	// moves vertex_positions in place, level after level, so each cluster's positions are copied as it comes out.
	config.simplify_dilate_borders = p_foliage;

	LocalVector<float> work; // The positions clodBuild may move (foliage), else the mesh's own.
	if (p_foliage) {
		work = p_positions;
	}
	const float *positions = p_foliage ? work.ptr() : p_positions.ptr();

	clodMesh mesh = {};
	mesh.indices = card_split ? stem_indices.ptr() : indices.ptr();
	mesh.index_count = card_split ? stem_indices.size() : indices.size();
	mesh.vertex_count = vertex_count;
	mesh.vertex_positions = positions;
	mesh.vertex_positions_stride = sizeof(float) * 3;
	if (normals.size()) {
		mesh.vertex_attributes = normals.ptr();
		mesh.vertex_attributes_stride = sizeof(float) * 3;
		mesh.attribute_weights = normal_weights;
		mesh.attribute_count = 3;
	}

	const uint32_t vertex_bytes = MAX(p_vertex_bytes, uint32_t(sizeof(float) * 3));
	static_assert(MeshStorage::CLUSTER_PAGE_HEADER_BYTES == sizeof(GeometryPageBuilder::PageHeader));
	static_assert(MeshStorage::CLUSTER_PAGE_GROUP_BYTES == sizeof(GeometryPageBuilder::PageGroup));
	static_assert(MeshStorage::CLUSTER_PAGE_CLUSTER_BYTES == sizeof(GeometryPageBuilder::PageCluster));
	static_assert(GeometryPageBuilder::MAX_STREAMS == 4);
	const uint32_t page_budget = MeshStorage::CLUSTER_PAGE_SIZE - MeshStorage::CLUSTER_PAGE_HEADER_BYTES - MeshStorage::CLUSTER_PAGE_ALIGN_SLACK;
	struct Out {
		LocalVector<clodBounds> groups; // simplified bounds per group, by the id the callback returns
		LocalVector<uint32_t> cluster_group; // per cluster: its own group
		LocalVector<int> cluster_refined;
		LocalVector<meshopt_Bounds> cluster_bounds;
		LocalVector<uint32_t> cluster_first;
		LocalVector<uint32_t> cluster_count;
		LocalVector<uint32_t> cluster_position_first;
		LocalVector<double> cluster_area; // foliage with a coverage bound: per cluster, its triangles' area
		LocalVector<float> override_positions;
		LocalVector<uint32_t> indices;
		LocalVector<MeshStorage::ClusterGroup> runs;
		LocalVector<uint32_t> run_group; // per run: the clodBuild group it is (part of)
	} out;
	LocalVector<uint32_t> local_of; // per mesh vertex: 1 + its local index in the cluster being copied, 0 when unused
	LocalVector<uint32_t> local_vertices;
	if (p_foliage) {
		local_of.resize(vertex_count);
		memset(local_of.ptr(), 0, vertex_count * sizeof(uint32_t));
	}
	// A cancelled build (its surface freed) stops after the group in hand: clodAbort is a Berlenga patch
	// (thirdparty/meshoptimizer/patches), as clodBuild has no stop of its own and a scanned cliff runs for minutes.
	auto on_group = [&](clodGroup p_group, const clodCluster *p_clusters, size_t p_cluster_count) -> int {
		if (p_cancelled.is_set()) {
			return clodAbort;
		}
		const int group_id = int(out.groups.size());
		out.groups.push_back(p_group.simplified);
		// Page-sized runs of the group's clusters (all one run unless the group is too big for a page).
		MeshStorage::ClusterGroup run;
		run.depth = p_group.depth;
		run.center[0] = p_group.simplified.center[0];
		run.center[1] = p_group.simplified.center[1];
		run.center[2] = p_group.simplified.center[2];
		run.radius = p_group.simplified.radius;
		run.error = p_group.simplified.error;
		run.first_cluster = out.cluster_group.size();
		run.first_index = out.indices.size();
		LocalVector<uint32_t> flipped;
		for (size_t i = 0; i < p_cluster_count; i++) {
			const clodCluster &cl = p_clusters[i];
			const uint32_t cluster_bytes = uint32_t(cl.vertex_count) * vertex_bytes + ((uint32_t(cl.index_count) + 3) & ~3u) + MeshStorage::CLUSTER_PAGE_CLUSTER_BYTES;
			if (run.cluster_count > 0 && run.bytes + cluster_bytes > page_budget) {
				out.runs.push_back(run);
				out.run_group.push_back(group_id);
				run.first_cluster += run.cluster_count;
				run.first_index += run.index_count;
				run.cluster_count = 0;
				run.index_count = 0;
				run.bytes = 0;
			}
			if (run.cluster_count == 0) {
				run.bytes = MeshStorage::CLUSTER_PAGE_GROUP_BYTES; // The run's group record.
			}
			run.cluster_count++;
			run.index_count += cl.index_count;
			run.bytes += cluster_bytes;
			// The cone from the triangles wound counter-clockwise (Godot's front faces are clockwise).
			flipped.resize(cl.index_count);
			for (size_t t = 0; t < cl.index_count; t += 3) {
				flipped[t + 0] = cl.indices[t + 0];
				flipped[t + 1] = cl.indices[t + 2];
				flipped[t + 2] = cl.indices[t + 1];
			}
			out.cluster_bounds.push_back(meshopt_computeClusterBounds(flipped.ptr(), cl.index_count, positions, vertex_count, sizeof(float) * 3));
			out.cluster_group.push_back(group_id);
			out.cluster_refined.push_back(cl.refined);
			out.cluster_first.push_back(out.indices.size());
			out.cluster_count.push_back(cl.index_count);
			if (p_foliage && p_foliage_coverage_error > 0.0f) {
				out.cluster_area.push_back(_mesh_cluster_area(cl.indices, cl.index_count, positions));
			}
			for (size_t k = 0; k < cl.index_count; k++) {
				out.indices.push_back(cl.indices[k]);
			}
			if (p_foliage) {
				// The cluster's positions as they are now (the next levels move them again), in first use by its
				// indices; kept only when one moved.
				local_vertices.clear();
				bool moved = false;
				for (size_t k = 0; k < cl.index_count; k++) {
					const uint32_t v = cl.indices[k];
					if (local_of[v] == 0) {
						local_vertices.push_back(v);
						local_of[v] = local_vertices.size();
						moved = moved || memcmp(positions + v * 3, p_positions.ptr() + v * 3, sizeof(float) * 3) != 0;
					}
				}
				if (moved) {
					out.cluster_position_first.push_back(out.override_positions.size() / 3);
					for (uint32_t v : local_vertices) {
						out.override_positions.push_back(positions[v * 3 + 0]);
						out.override_positions.push_back(positions[v * 3 + 1]);
						out.override_positions.push_back(positions[v * 3 + 2]);
					}
				} else {
					out.cluster_position_first.push_back(MeshStorage::ClusterPages::INVALID_POSITIONS);
				}
				for (uint32_t v : local_vertices) {
					local_of[v] = 0;
				}
			}
		}
		if (run.cluster_count > 0) {
			out.runs.push_back(run);
			out.run_group.push_back(group_id);
		}
		return group_id;
	};
	if (mesh.index_count > 0) {
		clodBuild(config, mesh, on_group);
	}
	uint32_t card_clusters = 0;
	const uint32_t first_card_group = out.groups.size();
	if (card_split && !p_cancelled.is_set()) {
		// Card clusters: cards sorted by the distance they leave at (in steps of 2^(1/4), farthest first), then along a
		// Morton curve of their pivots so a cluster's cards are neighbours; a cluster leaves with its last card.
		AABB pivots;
		for (uint32_t i = 0; i < card_pivot.size(); i++) {
			pivots = i == 0 ? AABB(card_pivot[i], Vector3()) : pivots.merge(AABB(card_pivot[i], Vector3()));
		}
		const Vector3 extent = pivots.size.max(Vector3(1e-6, 1e-6, 1e-6));
		auto step_of = [](float p_distance) -> uint32_t {
			return p_distance == FLT_MAX ? 0xFFFFu : uint32_t(CLAMP(int(Math::floor(Math::log2(MAX(p_distance, 1e-6f)) * 4.0f)) + 0x8000, 0, 0xFFFE));
		};
		LocalVector<uint64_t> order;
		order.resize(card_triangles.size());
		for (uint32_t i = 0; i < card_triangles.size(); i++) {
			const Vector3 u = ((card_pivot[i] - pivots.position) / extent).clampf(0.0, 1.0) * 1023.0;
			const uint32_t q[3] = { uint32_t(u.x), uint32_t(u.y), uint32_t(u.z) };
			uint64_t morton = 0;
			for (uint32_t bit = 0; bit < 10; bit++) {
				for (uint32_t axis = 0; axis < 3; axis++) {
					morton |= uint64_t((q[axis] >> bit) & 1) << (bit * 3 + axis);
				}
			}
			// Farthest step first, then the curve; the triangle's place in the list (under 2^22 cards) last.
			ERR_FAIL_COND_V(i >= (1u << 22), false);
			order[i] = (uint64_t(0xFFFF - step_of(card_distance[i])) << 52) | (morton << 22) | i;
		}
		order.sort();
		const uint32_t max_triangles = uint32_t(config.max_triangles);
		const uint32_t max_vertices = uint32_t(config.max_vertices);
		LocalVector<uint32_t> cluster_indices; // the group's clusters' indices, back to back
		LocalVector<uint32_t> cluster_ends;
		LocalVector<uint32_t> cluster_vertices;
		LocalVector<uint32_t> seen; // per mesh vertex: 1 + the cluster it was last counted in
		seen.resize_initialized(vertex_count);
		uint32_t cluster_serial = 0;
		uint32_t i = 0;
		while (i < order.size() && !p_cancelled.is_set()) {
			// One group: up to config.partition_size clusters of one distance step.
			const uint32_t step = step_of(card_distance[order[i] & 0x3FFFFF]);
			cluster_indices.clear();
			cluster_ends.clear();
			cluster_vertices.clear();
			float group_distance = 0.0f;
			Vector3 lo(FLT_MAX, FLT_MAX, FLT_MAX);
			Vector3 hi(-FLT_MAX, -FLT_MAX, -FLT_MAX);
			while (i < order.size() && cluster_ends.size() < config.partition_size && step_of(card_distance[order[i] & 0x3FFFFF]) == step) {
				cluster_serial++;
				uint32_t triangles = 0;
				uint32_t vertices = 0;
				while (i < order.size() && triangles < max_triangles && step_of(card_distance[order[i] & 0x3FFFFF]) == step) {
					const uint32_t c = uint32_t(order[i] & 0x3FFFFF);
					const uint32_t t = card_triangles[c];
					uint32_t fresh = 0;
					for (uint32_t k = 0; k < 3; k++) {
						fresh += seen[indices[t + k]] != cluster_serial ? 1 : 0;
					}
					if (vertices + fresh > max_vertices) {
						break;
					}
					for (uint32_t k = 0; k < 3; k++) {
						const uint32_t v = indices[t + k];
						if (seen[v] != cluster_serial) {
							seen[v] = cluster_serial;
							vertices++;
						}
						cluster_indices.push_back(v);
						const Vector3 pos(p_positions[v * 3 + 0], p_positions[v * 3 + 1], p_positions[v * 3 + 2]);
						lo = lo.min(pos);
						hi = hi.max(pos);
					}
					group_distance = MAX(group_distance, card_distance[c]);
					triangles++;
					i++;
				}
				cluster_ends.push_back(cluster_indices.size());
				cluster_vertices.push_back(vertices);
			}
			clodGroup group = {};
			group.depth = 0;
			const Vector3 center = (lo + hi) * 0.5;
			float radius = 0.0f;
			for (uint32_t v : cluster_indices) {
				radius = MAX(radius, float(center.distance_to(Vector3(p_positions[v * 3 + 0], p_positions[v * 3 + 1], p_positions[v * 3 + 2]))));
			}
			group.simplified.center[0] = center.x;
			group.simplified.center[1] = center.y;
			group.simplified.center[2] = center.z;
			group.simplified.radius = radius;
			group.simplified.error = group_distance == FLT_MAX ? FLT_MAX : -group_distance;
			LocalVector<clodCluster> clusters;
			clusters.resize(cluster_ends.size());
			for (uint32_t c = 0; c < cluster_ends.size(); c++) {
				const uint32_t first = c == 0 ? 0 : cluster_ends[c - 1];
				clusters[c] = clodCluster();
				clusters[c].refined = -1;
				clusters[c].bounds = group.simplified;
				clusters[c].indices = cluster_indices.ptr() + first;
				clusters[c].index_count = cluster_ends[c] - first;
				clusters[c].vertex_count = cluster_vertices[c];
			}
			on_group(group, clusters.ptr(), clusters.size());
			card_clusters += clusters.size();
		}
	}
	const uint32_t count = out.cluster_group.size();
	if (count == 0 || p_cancelled.is_set()) {
		return false;
	}
	if (p_foliage && p_foliage_coverage_error > 0.0f) {
		_mesh_cluster_coverage_error(out.groups, out.cluster_group, out.cluster_refined, out.cluster_area, p_foliage_coverage_error);
		for (uint32_t r = 0; r < out.runs.size(); r++) {
			out.runs[r].error = out.groups[out.run_group[r]].error;
		}
	}
	r_indices.resize(out.indices.size() * index_size);
	uint8_t *iw = r_indices.ptrw();
	for (uint32_t i = 0; i < out.indices.size(); i++) {
		if (p_index_16) {
			const uint16_t x = uint16_t(out.indices[i]);
			memcpy(iw + i * 2, &x, 2);
		} else {
			memcpy(iw + i * 4, &out.indices[i], 4);
		}
	}
	r_table.resize(count * MeshStorage::CLUSTER_ROW_SIZE);
	uint8_t *tw = r_table.ptrw();
	for (uint32_t i = 0; i < count; i++) {
		const clodBounds &self = out.groups[out.cluster_group[i]];
		const float self_sphere[4] = { self.center[0], self.center[1], self.center[2], self.radius };
		float refined_sphere[4] = {};
		float refined_error = -1.0f;
		if (out.cluster_refined[i] >= 0) {
			const clodBounds &refined = out.groups[out.cluster_refined[i]];
			refined_sphere[0] = refined.center[0];
			refined_sphere[1] = refined.center[1];
			refined_sphere[2] = refined.center[2];
			refined_sphere[3] = refined.radius;
			refined_error = refined.error;
		}
		_mesh_cluster_row(tw + i * MeshStorage::CLUSTER_ROW_SIZE, out.cluster_bounds[i], out.cluster_first[i], out.cluster_count[i], self_sphere, refined_sphere, self.error, refined_error, _mesh_cluster_max_edge(out.indices.ptr() + out.cluster_first[i], out.cluster_count[i], p_positions.ptr()));
	}

	// Card groups (from first_card_group on) have no simplification depth: the ones that leave go finest (0), the
	// ones that never leave sit above every other group's depth, and the leaving ones hang under one of them (or under
	// a root of the rest, raised to depth 1 when it is the only level), so parents stay coarser and packed earlier.
	int card_parent = -1;
	if (first_card_group < out.groups.size()) {
		int top = 1;
		for (uint32_t r = 0; r < out.runs.size(); r++) {
			if (out.run_group[r] < first_card_group) {
				top = MAX(top, out.runs[r].depth);
			}
		}
		for (uint32_t g = first_card_group; g < out.groups.size() && card_parent < 0; g++) {
			card_parent = out.groups[g].error == FLT_MAX ? int(g) : -1;
		}
		for (uint32_t g = 0; g < first_card_group && card_parent < 0; g++) {
			card_parent = out.groups[g].error == FLT_MAX ? int(g) : -1;
		}
		for (uint32_t r = 0; r < out.runs.size(); r++) {
			const uint32_t g = out.run_group[r];
			if (g >= first_card_group) {
				out.runs[r].depth = out.groups[g].error == FLT_MAX ? top : 0;
			} else if (int(g) == card_parent) {
				out.runs[r].depth = MAX(out.runs[r].depth, 1);
			}
		}
	}

	// Packing order (vk_lod_clusters, Nanite): coarse to fine, so root groups come first, then by Morton order of the
	// group centers within the mesh's bounds, so neighbours share pages.
	const uint32_t run_count = out.runs.size();
	ERR_FAIL_COND_V(run_count >= (1u << 18), false); // The sort key's run field.
	AABB bounds;
	for (uint32_t r = 0; r < run_count; r++) {
		const Vector3 c(out.runs[r].center[0], out.runs[r].center[1], out.runs[r].center[2]);
		if (r == 0) {
			bounds = AABB(c, Vector3());
		} else {
			bounds.expand_to(c);
		}
	}
	const Vector3 extent = bounds.size.max(Vector3(1e-6, 1e-6, 1e-6));
	LocalVector<uint64_t> keys; // depth (inverted) above a 30-bit Morton code, then the run, so the sort is stable
	keys.resize(run_count);
	for (uint32_t r = 0; r < run_count; r++) {
		const Vector3 c(out.runs[r].center[0], out.runs[r].center[1], out.runs[r].center[2]);
		const Vector3 u = ((c - bounds.position) / extent).clampf(0.0, 1.0) * 1023.0;
		uint64_t morton = 0;
		const uint32_t q[3] = { uint32_t(u.x), uint32_t(u.y), uint32_t(u.z) };
		for (uint32_t bit = 0; bit < 10; bit++) {
			for (uint32_t axis = 0; axis < 3; axis++) {
				morton |= uint64_t((q[axis] >> bit) & 1) << (bit * 3 + axis);
			}
		}
		const uint64_t depth = uint64_t(0xFFFF - CLAMP(out.runs[r].depth, 0, 0xFFFF));
		keys[r] = (depth << 48) | (morton << 18) | r;
	}
	keys.sort();
	LocalVector<uint32_t> packed_of; // per run: its index in packing order
	packed_of.resize(run_count);
	r_pages.groups.resize(run_count);
	for (uint32_t i = 0; i < run_count; i++) {
		const uint32_t r = uint32_t(keys[i] & 0x3FFFF);
		packed_of[r] = i;
		r_pages.groups[i] = out.runs[r];
	}
	// Parents: run P holds a cluster simplified from group G, so every run of P's group is a parent of every run of G
	// (a group is swapped whole, so all its parts must be in before any finer group).
	LocalVector<uint32_t> group_run_offsets; // per clodBuild group: its runs (runs of a group are consecutive)
	group_run_offsets.resize(out.groups.size() + 1);
	memset(group_run_offsets.ptr(), 0, group_run_offsets.size() * sizeof(uint32_t));
	for (uint32_t r = 0; r < run_count; r++) {
		group_run_offsets[out.run_group[r] + 1]++;
	}
	for (uint32_t g = 0; g < out.groups.size(); g++) {
		group_run_offsets[g + 1] += group_run_offsets[g];
	}
	LocalVector<LocalVector<uint32_t>> parents;
	parents.resize(run_count);
	for (uint32_t r = 0; r < run_count; r++) {
		const MeshStorage::ClusterGroup &run = out.runs[r];
		for (uint32_t c = run.first_cluster; c < run.first_cluster + run.cluster_count; c++) {
			const int refined = out.cluster_refined[c];
			if (refined < 0) {
				continue;
			}
			const uint32_t own = out.run_group[r];
			for (uint32_t child = group_run_offsets[refined]; child < group_run_offsets[refined + 1]; child++) {
				for (uint32_t part = group_run_offsets[own]; part < group_run_offsets[own + 1]; part++) {
					parents[packed_of[child]].push_back(packed_of[part]);
				}
			}
		}
	}
	// Card groups (own error < 0) have no coarser group: they hang under a root group's runs (card_parent above), so
	// they stream like any other group (a group without parents is a root, kept resident).
	if (card_parent >= 0) {
		for (uint32_t r = 0; r < run_count; r++) {
			if (out.groups[out.run_group[r]].error < 0.0f) {
				for (uint32_t part = group_run_offsets[card_parent]; part < group_run_offsets[card_parent + 1]; part++) {
					parents[packed_of[r]].push_back(packed_of[part]);
				}
			}
		}
	}
	r_pages.group_parent_offsets.resize(run_count + 1);
	r_pages.group_parents.clear();
	for (uint32_t i = 0; i < run_count; i++) {
		r_pages.group_parent_offsets[i] = r_pages.group_parents.size();
		LocalVector<uint32_t> &list = parents[i];
		list.sort();
		for (uint32_t k = 0; k < list.size(); k++) {
			if (k == 0 || list[k] != list[k - 1]) {
				r_pages.group_parents.push_back(list[k]);
			}
		}
	}
	r_pages.group_parent_offsets[run_count] = r_pages.group_parents.size();
	r_pages.cluster_group.resize(count);
	for (uint32_t r = 0; r < run_count; r++) {
		for (uint32_t c = out.runs[r].first_cluster; c < out.runs[r].first_cluster + out.runs[r].cluster_count; c++) {
			r_pages.cluster_group[c] = packed_of[r];
		}
	}
	r_pages.cluster_refined.resize(count);
	for (uint32_t c = 0; c < count; c++) {
		r_pages.cluster_refined[c] = out.cluster_refined[c];
	}
	r_pages.cluster_source_group = out.cluster_group;
	r_pages.refined_group_offsets = group_run_offsets;
	r_pages.refined_groups = packed_of; // Runs are numbered group by group, so a group's runs are a range of them.
	r_pages.table = r_table;
	r_pages.indices = r_indices;
	r_pages.index_16 = p_index_16;
	r_pages.cluster_count = count;
	r_pages.cluster_first_index = out.cluster_first;
	r_pages.cluster_index_count = out.cluster_count;
	if (!out.override_positions.is_empty()) {
		r_pages.cluster_position_first = out.cluster_position_first; // Else no cluster moved (cards only, say).
	}
	r_pages.override_positions = out.override_positions;
	r_pages.vertex_bytes = vertex_bytes;
	r_pages.foliage = p_foliage;
	r_pages.card_clusters = card_clusters;
	r_count = count;
	_dump_cluster_pages(r_pages);
	return true;
#else
	return false;
#endif
}

// The hierarchy as geometry pages (docs/ideas/geometry-streaming-pool.md): streams are the surface's own, except the
// positions, stored as float3 always (decoded when the surface is compressed), so every page reads positions the same
// way and per-cluster dilated positions (foliage) fit in place. Skinned data stays out: pages are for static shapes.
// Stage B of geometry streaming (docs/ideas/geometry-streaming-pool.md): a surface's pages go to a page file, named
// by a SHA-256 of everything the hierarchy and its pages are built from (the surface's arrays and format, the foliage
// flag, the hierarchy, page and file versions), so system memory keeps only root pages and tables and later runs reuse
// the file. The name needs no hierarchy build, so an export finds a surface's file without one. Nanite keeps
// streaming pages on disk the same way: built when a mesh is imported, cooked into the shipped package. Looked up in
// GEOMETRY_PAGES_SHIPPED_DIR first (written by the editor, packed by GeometryPagesExportPlugin), then in
// rendering/streaming/geometry_page_cache. Returns "" when p_dir is empty.
static String _mesh_page_file_name(const RenderingServerTypes::SurfaceData &p_surface, bool p_foliage, float p_foliage_coverage_error, const MeshStorage::ClusterCards &p_cards, const String &p_dir) {
	if (p_dir.is_empty()) {
		return String();
	}
	CryptoCore::SHA256Context ctx;
	ctx.start();
	auto add = [&](const void *p_data, size_t p_size) {
		if (p_size > 0) {
			ctx.update(reinterpret_cast<const uint8_t *>(p_data), p_size);
		}
	};
	// The foliage coverage bound changes the hierarchy's errors, so it is part of the name.
	const float coverage = p_foliage ? MAX(p_foliage_coverage_error, 0.0f) : 0.0f;
	uint32_t coverage_bits;
	memcpy(&coverage_bits, &coverage, sizeof(coverage_bits));
	const uint32_t versions[9] = { GeometryPageFile::VERSION, GeometryPageBuilder::VERSION, MeshStorage::CLUSTER_DAG_VERSION, GeometryPageBuilder::Input().page_size, uint32_t(p_surface.format), uint32_t(p_surface.format >> 32), p_foliage ? 1u : 0u, coverage_bits, _geometry_pages_quantized() ? 1u : 0u };
	add(versions, sizeof(versions));
	if (p_foliage && p_cards.reach > 0.0f) {
		// Leaf cards keep their own rows (mesh_set_cluster_foliage_cards()): a different hierarchy.
		const float cards[2] = { p_cards.reach, p_cards.min_rank };
		add(cards, sizeof(cards));
	}
	const uint32_t counts[3] = { p_surface.vertex_count, p_surface.index_count, uint32_t(p_surface.primitive) };
	add(counts, sizeof(counts));
	add(p_surface.vertex_data.ptr(), p_surface.vertex_data.size());
	add(p_surface.attribute_data.ptr(), p_surface.attribute_data.size());
	add(p_surface.index_data.ptr(), p_surface.index_data.size());
	uint8_t digest[32];
	ctx.finish(digest);
	return p_dir.path_join(String::hex_encode_buffer(digest, 16) + ".begf");
}

// A cached page file this hierarchy can use: present, its tables in bounds and as many groups as the hierarchy has.
// Anything else (a truncated file, a crash mid-write before the rename existed) is rebuilt and written again.
static bool _mesh_page_file_readable(const String &p_path, const MeshStorage::ClusterPages *p_pages) {
	if (p_path.is_empty() || !FileAccess::exists(p_path)) {
		return false;
	}
	GeometryPageBuilder::Output tables;
	LocalVector<GeometryPageFile::PageEntry> entries;
	return GeometryPageFile::load_tables(p_path, tables, entries) == OK && (p_pages == nullptr || tables.group_page.size() == p_pages->groups.size());
}

// Writes the pages to p_path and checks the file reads back; on success the pages leave system memory (r_pages is
// freed) and the surface streams from the file, else p_path is cleared and the pages stay in memory (stage A).
static void _mesh_save_page_file(GeometryPageBuilder::Output *&r_pages, String &r_path) {
	if (r_path.is_empty() || r_pages == nullptr) {
		r_path = String();
		return;
	}
	// Written under a temporary name and renamed: another build of the same surface (or a crash) never leaves a
	// half-written file under the final name.
	const String tmp = r_path + vformat(".%d.tmp", int64_t(OS::get_singleton()->get_ticks_usec() & 0xFFFFFFF));
	Error err = DirAccess::make_dir_recursive_absolute(r_path.get_base_dir());
	if (err == OK || err == ERR_ALREADY_EXISTS) {
		err = GeometryPageFile::save(tmp, *r_pages);
	}
	GeometryPageBuilder::Output check;
	LocalVector<GeometryPageFile::PageEntry> entries;
	if (err == OK) {
		err = GeometryPageFile::load_tables(tmp, check, entries);
	}
	if (err == OK && (check.pages.size() != r_pages->pages.size() || check.root_pages.size() != r_pages->root_pages.size() || check.group_page.size() != r_pages->group_page.size())) {
		err = ERR_FILE_CORRUPT;
	}
	// Every page reads back byte for byte before the in-memory copy goes (once per surface and file).
	for (uint32_t i = 0; err == OK && i < check.root_pages.size(); i++) {
		if (check.root_pages[i].size() != r_pages->root_pages[i].size() || memcmp(check.root_pages[i].ptr(), r_pages->root_pages[i].ptr(), check.root_pages[i].size()) != 0) {
			err = ERR_FILE_CORRUPT;
		}
	}
	for (uint32_t i = 0; err == OK && i < r_pages->pages.size(); i++) {
		Vector<uint8_t> bytes;
		err = GeometryPageFile::read_page(tmp, entries[i], bytes);
		if (err == OK && (bytes.size() != r_pages->pages[i].size() || memcmp(bytes.ptr(), r_pages->pages[i].ptr(), bytes.size()) != 0)) {
			err = ERR_FILE_CORRUPT;
		}
	}
	if (err == OK) {
		Ref<DirAccess> dir = DirAccess::create_for_path(tmp);
		err = dir.is_valid() ? dir->rename(tmp, r_path) : ERR_CANT_CREATE;
	}
	if (err != OK) {
		WARN_PRINT_ONCE(vformat("Geometry streaming: can't write page files under %s (%s); pages stay in system memory.", r_path.get_base_dir(), error_names[err]));
		DirAccess::remove_absolute(tmp);
		r_path = String();
		return;
	}
	memdelete(r_pages);
	r_pages = nullptr;
}

// What a page stores per cluster vertex (_mesh_build_geometry_pages()): float3 positions, the normal/tangent and
// attribute streams as the mesh holds them, and for a compressed mesh its own position stream too (the raster's mesh
// stage reads it, unorm16 positions with the tangent angle in w, so a page draws exactly what the vertex path does).
static uint32_t _mesh_page_vertex_bytes(uint64_t p_format) {
	const RenderingServer *rs = RenderingServer::get_singleton();
	return uint32_t(sizeof(float) * 3) + rs->mesh_surface_get_format_normal_tangent_stride(p_format, 1) + rs->mesh_surface_get_format_attribute_stride(p_format, 1) +
			((p_format & RSE::ARRAY_FLAG_COMPRESS_ATTRIBUTES) ? rs->mesh_surface_get_format_vertex_stride(p_format, 1) : 0u);
}

static GeometryPageBuilder::Output *_mesh_build_geometry_pages(const RenderingServerTypes::SurfaceData &p_surface, const LocalVector<float> &p_positions, const MeshStorage::ClusterPages &p_pages) {
	const RenderingServer *rs = RenderingServer::get_singleton();
	const uint32_t vertex_count = p_surface.vertex_count;
	const uint32_t position_stride = rs->mesh_surface_get_format_vertex_stride(p_surface.format, 1);
	const uint32_t nt_stride = rs->mesh_surface_get_format_normal_tangent_stride(p_surface.format, 1);
	const uint32_t attribute_stride = rs->mesh_surface_get_format_attribute_stride(p_surface.format, 1);
	if (p_positions.size() != vertex_count * 3 || uint64_t(p_surface.vertex_data.size()) < uint64_t(vertex_count) * (position_stride + nt_stride) ||
			uint64_t(p_surface.attribute_data.size()) < uint64_t(vertex_count) * attribute_stride) {
		return nullptr;
	}
	GeometryPageBuilder::Input input;
	input.vertex_count = vertex_count;
	input.streams.push_back({ reinterpret_cast<const uint8_t *>(p_positions.ptr()), 12 });
	if (nt_stride > 0) {
		input.streams.push_back({ p_surface.vertex_data.ptr() + uint64_t(vertex_count) * position_stride, nt_stride });
	}
	if (attribute_stride > 0) {
		input.streams.push_back({ p_surface.attribute_data.ptr(), attribute_stride });
	}
	if (p_surface.format & RSE::ARRAY_FLAG_COMPRESS_ATTRIBUTES) {
		// The mesh's own compressed positions, last (MeshStorage::mesh_surface_get_page_raster_table()).
		input.streams.push_back({ p_surface.vertex_data.ptr(), position_stride });
	}
	LocalVector<uint32_t> indices;
	const uint32_t index_count = p_pages.indices.size() / (p_pages.index_16 ? 2 : 4);
	indices.resize(index_count);
	for (uint32_t i = 0; i < index_count; i++) {
		indices[i] = p_pages.index_16 ? reinterpret_cast<const uint16_t *>(p_pages.indices.ptr())[i] : reinterpret_cast<const uint32_t *>(p_pages.indices.ptr())[i];
	}
	input.indices = indices.ptr();
	input.cluster_first_index = p_pages.cluster_first_index;
	input.cluster_index_count = p_pages.cluster_index_count;
	for (const MeshStorage::ClusterGroup &group : p_pages.groups) {
		input.group_first_cluster.push_back(group.first_cluster);
		input.group_cluster_count.push_back(group.cluster_count);
	}
	input.group_parent_offsets = p_pages.group_parent_offsets;
	input.group_parents = p_pages.group_parents;
	if (!p_pages.cluster_position_first.is_empty()) {
		input.position_stream = 0;
		input.cluster_position_first = p_pages.cluster_position_first;
		input.override_positions = p_pages.override_positions.ptr();
		input.override_position_count = p_pages.override_positions.size() / 3;
	}
	// docs/ideas/geometry-page-quantization.md (Paulo 15 Dec: at most 1/256 cm).
	input.quantize_positions = _geometry_pages_quantized();
	GeometryPageBuilder::Output *output = memnew(GeometryPageBuilder::Output);
	if (GeometryPageBuilder::build(input, *output) != OK) {
		memdelete(output);
		return nullptr;
	}
	return output;
}

void MeshStorage::_cluster_build_task(void *p_build) {
	ClusterBuild *build = static_cast<ClusterBuild *>(p_build);
	_cluster_build_run(build);
	// The copy of the surface's arrays goes as soon as the work ends (finished or cancelled), not when the renderer
	// next collects the build: a freed mesh's arrays are held only while a worker still reads them.
	build->data = RenderingServerTypes::SurfaceData();
	if (build->cancelled.is_set()) {
		build->levels.clear();
	}
}

// The software rasterizer's vertex reuse (docs/ideas/software-raster.md): as Nanite's clusters carry their own vertex
// lists (Karis et al. 2021) and vk_lod_clusters' compute rasterizer loads them into shared memory, each cluster's
// distinct vertices in first-use order, so a workgroup transforms each vertex once instead of once per corner. One
// uint per triangle (the level's triangle t at first index / 3 + t): its corners' places in the cluster's list, 8 bits
// each, and the list's length in the top 8 bits (0: more than SOFTWARE_RASTER_MAX_VERTICES, the cluster transforms
// per corner). Then, at triangle count + first index, the cluster's list of vertex indices (a cluster of n triangles
// has at most 3n distinct vertices, so its index range always holds its list).
static constexpr uint32_t SOFTWARE_RASTER_MAX_VERTICES = 128;
static void _mesh_cluster_local_data(const Vector<uint8_t> &p_indices, bool p_index_16, const Vector<uint8_t> &p_table, uint32_t p_count, Vector<uint8_t> &r_local) {
	const uint32_t index_size = p_index_16 ? 2 : 4;
	const uint32_t index_count = p_indices.size() / index_size;
	const uint32_t triangle_count = index_count / 3;
	r_local.resize((triangle_count + index_count) * sizeof(uint32_t));
	memset(r_local.ptrw(), 0, r_local.size());
	uint32_t *w = reinterpret_cast<uint32_t *>(r_local.ptrw());
	const uint8_t *ir = p_indices.ptr();
	uint32_t list[SOFTWARE_RASTER_MAX_VERTICES];
	for (uint32_t c = 0; c < p_count; c++) {
		uint32_t range[2];
		memcpy(range, p_table.ptr() + c * MeshStorage::CLUSTER_ROW_SIZE + 48, sizeof(range));
		const uint32_t first = range[0];
		const uint32_t corners = range[1];
		ERR_CONTINUE(first % 3 != 0 || corners % 3 != 0 || first + corners > index_count);
		uint32_t vertices = 0;
		bool fits = true;
		for (uint32_t k = 0; k < corners && fits; k++) {
			uint32_t vi;
			if (p_index_16) {
				uint16_t x;
				memcpy(&x, ir + (first + k) * 2, 2);
				vi = x;
			} else {
				memcpy(&vi, ir + (first + k) * 4, 4);
			}
			uint32_t at = 0;
			while (at < vertices && list[at] != vi) {
				at++;
			}
			if (at == vertices) {
				if (vertices == SOFTWARE_RASTER_MAX_VERTICES) {
					fits = false;
					break;
				}
				list[vertices++] = vi;
			}
			w[(first + k) / 3] |= at << (8 * (k % 3));
		}
		for (uint32_t t = first / 3; t < (first + corners) / 3; t++) {
			w[t] = fits ? (w[t] | (vertices << 24)) : 0;
		}
		if (fits) {
			memcpy(w + triangle_count + first, list, vertices * sizeof(uint32_t));
		}
	}
}

void MeshStorage::_cluster_build_run(ClusterBuild *p_build) {
	if (p_build->from_file && !p_build->cancelled.is_set()) {
		// The arrays in the levels' order, which the packs' indices have to follow.
		MeshLevels levels;
		p_build->pack_error = p_build->level_file.read_all(levels);
		if (p_build->pack_error != OK) {
			return;
		}
		p_build->data.vertex_data = levels.vertex_data;
		p_build->data.attribute_data = levels.attribute_data;
		p_build->data.index_data = levels.index_data[0];
		for (int l = 0; l < p_build->data.lods.size(); l++) {
			p_build->data.lods.write[l].index_data = levels.index_data[l + 1];
		}
	}
	_cluster_build_levels(p_build);
	if (!p_build->pack) {
		for (ClusterBuildLevel &level : p_build->levels) {
			level.pack = ClusterPack::encode_rows(level.table, level.count);
			if (!p_build->dag) {
				level.table = Vector<uint8_t>(); // A hierarchy's stays on the host, for the path tracer's cut.
			}
		}
		return;
	}
	for (uint32_t l = 0; l < p_build->levels.size(); l++) {
		ClusterBuildLevel &level = p_build->levels[l];
		level.pack = ClusterPack::encode(level.table, level.count, level.indices, p_build->index_16);
		level.table = Vector<uint8_t>();
		level.indices = Vector<uint8_t>();
		if (level.pack.is_empty()) {
			p_build->levels.resize(l); // This level and those past it are drawn whole.
		}
	}
	if (p_build->from_file && p_build->levels.size() && !p_build->cancelled.is_set()) {
		LocalVector<Vector<uint8_t>> packs;
		LocalVector<uint32_t> counts;
		for (ClusterBuildLevel &level : p_build->levels) {
			packs.push_back(level.pack);
			counts.push_back(level.count);
			level.pack = Vector<uint8_t>();
		}
		p_build->pack_error = MeshLevelPackFile::save(p_build->pack_file, p_build->dag, packs, counts);
		p_build->data = RenderingServerTypes::SurfaceData();
	}
}

void MeshStorage::_cluster_build_levels(ClusterBuild *p_build) {
	ClusterBuild *build = p_build;
	if (build->cancelled.is_set()) {
		return;
	}
	LocalVector<float> positions;
	if (!_mesh_cluster_positions(build->data, positions)) {
		return;
	}
	// Step 5c: one cluster LOD hierarchy in place of the discrete levels (their LODs stay for everything else); or a
	// foliage hierarchy for the geometry pages only.
	if (build->lod || build->pages_only) {
		ClusterBuildLevel level;
		ClusterPages *pages = memnew(ClusterPages);
		if (_mesh_build_cluster_dag(build->data, positions, build->index_16, build->pages_only, build->foliage_coverage_error, build->cards, build->vertex_bytes, build->cancelled, level.indices, level.table, level.count, *pages)) {
			if (build->local && !build->pages_only) {
				_mesh_cluster_local_data(level.indices, build->index_16, level.table, level.count, level.local);
			}
			build->levels.push_back(level);
			build->pages = pages;
			build->dag = true;
			if (build->stream && !build->cancelled.is_set()) {
				// A shipped file (the export packed it) first; the editor writes its files there itself.
				const String shipped = Engine::get_singleton()->is_editor_hint() ? String() : _mesh_page_file_name(build->data, build->pages_only, build->foliage_coverage_error, build->cards, MeshStorage::GEOMETRY_PAGES_SHIPPED_DIR);
				if (_mesh_page_file_readable(shipped, pages)) {
					build->page_file = shipped;
				} else {
					build->page_file = _mesh_page_file_name(build->data, build->pages_only, build->foliage_coverage_error, build->cards, build->page_cache);
					if (!_mesh_page_file_readable(build->page_file, pages)) {
						build->page_output = _mesh_build_geometry_pages(build->data, positions, *pages);
						_mesh_save_page_file(build->page_output, build->page_file);
					}
				}
			}
			return;
		}
		memdelete(pages);
		if (build->pages_only) {
			return;
		}
	}
	for (int l = 0; l <= build->data.lods.size() && !build->cancelled.is_set(); l++) {
		const Vector<uint8_t> &index_data = l == 0 ? build->data.index_data : build->data.lods[l - 1].index_data;
		if (index_data.size() / (build->index_16 ? 2 : 4) / 3 < build->min_triangles) {
			break;
		}
		ClusterBuildLevel level;
		if (!_mesh_build_clusters(positions, index_data, build->index_16, level.indices, level.table, level.count, level.own_indices)) {
			break;
		}
		if (build->local) {
			_mesh_cluster_local_data(level.indices, build->index_16, level.table, level.count, level.local);
		}
		build->levels.push_back(level);
	}
}

// BERLENGA_CLUSTER_PAGES_STATS=1: one line per hierarchy handed to a surface for the pages, with its invariants
// checked (packing order coarse to fine, parents coarser and listed, groups within a page, override ranges).
static void _print_cluster_pages(const MeshStorage::ClusterPages &p_pages) {
	static const bool print_stats = OS::get_singleton()->has_environment("BERLENGA_CLUSTER_PAGES_STATS");
	if (!print_stats) {
		return;
	}
	const uint32_t group_count = p_pages.groups.size();
	uint32_t roots = 0;
	uint32_t max_bytes = 0;
	uint32_t bad = 0;
	uint32_t max_depth = 0;
	for (uint32_t g = 0; g < group_count; g++) {
		const MeshStorage::ClusterGroup &group = p_pages.groups[g];
		max_bytes = MAX(max_bytes, group.bytes);
		max_depth = MAX(max_depth, uint32_t(group.depth));
		bad += group.bytes + MeshStorage::CLUSTER_PAGE_HEADER_BYTES + MeshStorage::CLUSTER_PAGE_ALIGN_SLACK > MeshStorage::CLUSTER_PAGE_SIZE ? 1 : 0;
		bad += (g > 0 && group.depth > p_pages.groups[g - 1].depth) ? 1 : 0;
		const uint32_t first = p_pages.group_parent_offsets[g];
		const uint32_t end = p_pages.group_parent_offsets[g + 1];
		roots += first == end ? 1 : 0;
		for (uint32_t k = first; k < end; k++) {
			const uint32_t parent = p_pages.group_parents[k];
			bad += (parent >= g || p_pages.groups[parent].depth <= group.depth) ? 1 : 0; // Coarser, packed earlier.
		}
	}
	uint32_t dilated = 0;
	for (uint32_t c = 0; c < p_pages.cluster_position_first.size(); c++) {
		if (p_pages.cluster_position_first[c] != MeshStorage::ClusterPages::INVALID_POSITIONS) {
			dilated++;
			bad += uint64_t(p_pages.cluster_position_first[c]) * 3 >= p_pages.override_positions.size() ? 1 : 0;
		}
	}
	print_line(vformat("CLUSTER_PAGES foliage=%d clusters=%d groups=%d roots=%d depth=%d max_group_bytes=%d vertex_bytes=%d dilated_clusters=%d override_positions=%d parents=%d bad=%d",
			p_pages.foliage ? 1 : 0, p_pages.cluster_count, group_count, roots, max_depth, max_bytes, p_pages.vertex_bytes, dilated, p_pages.override_positions.size() / 3, p_pages.group_parents.size(), bad));
}

void MeshStorage::process_cluster_builds() {
	_geometry_streaming_update();
	for (uint32_t i = 0; i < cluster_builds.size();) {
		ClusterBuild *build = cluster_builds[i];
		if (!WorkerThreadPool::get_singleton()->is_task_completed(build->task)) {
			i++;
			continue;
		}
		WorkerThreadPool::get_singleton()->wait_for_task_completion(build->task);
		Mesh *mesh = mesh_owner.get_or_null(build->mesh);
		// The surface may have gone (or been rebuilt, or its vertices moved) while the worker ran.
		Mesh::Surface *s = (mesh && build->surface < mesh->surface_count) ? mesh->surfaces[build->surface] : nullptr;
		bool landed = false;
		if (s && build->pages_only) {
			if (s->cluster_pages_build == build->id && build->pages) {
				if (s->cluster_pages) {
					memdelete(s->cluster_pages);
					_surface_drop_streaming(*s);
				}
				s->cluster_pages = build->pages; // Host only: the resident draw keeps its own (the mesh's opt-out).
				_surface_attach_streaming(*s, build);
				build->pages = nullptr;
				_print_cluster_pages(*s->cluster_pages);
				landed = true;
			}
			if (s->cluster_pages_build == build->id) {
				s->cluster_pages_build = 0;
			}
		} else if (s && s->cluster_build == build->id && build->from_file) {
			_levels_clusters_built(s, build);
		} else if (s && s->cluster_build == build->id && build->levels.size()) {
			s->cluster_levels = memnew_arr(Mesh::Surface::ClusterLevel, build->levels.size());
			s->cluster_index_16 = build->index_16;
			// The visibility resolve and the software rasterizer read the clusters' indices by address (where the
			// surface's own buffers have addresses: ray tracing).
			BitField<RD::BufferCreationBits> cluster_index_flags = 0;
			if (RD::get_singleton()->has_feature(RD::SUPPORTS_RAYTRACING_PIPELINE) || RD::get_singleton()->has_feature(RD::SUPPORTS_RAY_QUERY)) {
				cluster_index_flags.set_flag(RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT);
			}
			s->cluster_level_count = build->levels.size();
			for (uint32_t l = 0; l < build->levels.size(); l++) {
				const ClusterBuildLevel &level = build->levels[l];
				const uint32_t index_count = level.indices.size() / (build->index_16 ? 2 : 4);
				Mesh::Surface::ClusterLevel &cl = s->cluster_levels[l];
				if (cluster_builds_draw_only) {
					cl.pack = RD::get_singleton()->storage_buffer_create(level.pack.size(), level.pack);
					RD::get_singleton()->set_resource_name(cl.pack, "Mesh cluster pack");
					cl.count = level.count;
					continue;
				}
				// A hierarchy's index buffer is read by ray tracing too (cached levels' hit shading, BLAS builds), as
				// the mesh's own index buffers are.
				BitField<RD::BufferCreationBits> index_bits = cluster_index_flags;
				if (build->dag && l == 0 && cluster_index_flags.has_flag(RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT)) {
					index_bits.set_flag(RD::BUFFER_CREATION_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT);
					index_bits.set_flag(RD::BUFFER_CREATION_AS_STORAGE_BIT);
				}
				cl.own_indices = level.own_indices;
				if (!cl.own_indices) {
					cl.index_buffer = RD::get_singleton()->index_buffer_create(index_count, build->index_16 ? RD::INDEX_BUFFER_FORMAT_UINT16 : RD::INDEX_BUFFER_FORMAT_UINT32, level.indices, false, index_bits);
					cl.index_array = RD::get_singleton()->index_array_create(cl.index_buffer, 0, index_count);
					// Named for the memory report (RD_MEMORY_REPORT groups buffers by name), as the rest below.
					RD::get_singleton()->set_resource_name(cl.index_buffer, "Mesh cluster index");
				}
				BitField<RD::BufferCreationBits> table_bits = 0;
				if (RD::get_singleton()->has_feature(RD::SUPPORTS_BUFFER_DEVICE_ADDRESS)) {
					table_bits.set_flag(RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT); // The visibility resolve reads each cluster's first triangle.
				}
				cl.table = RD::get_singleton()->storage_buffer_create(level.pack.size(), level.pack, 0, table_bits);
				if (!level.local.is_empty() && cluster_index_flags.has_flag(RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT)) {
					cl.local_buffer = RD::get_singleton()->storage_buffer_create(level.local.size(), level.local, 0, cluster_index_flags);
					cl.local_triangles = index_count / 3;
				}
				RD::get_singleton()->set_resource_name(cl.table, "Mesh cluster table");
				if (cl.local_buffer.is_valid()) {
					RD::get_singleton()->set_resource_name(cl.local_buffer, "Mesh cluster vertex lists");
				}
				cl.count = level.count;
				cl.index_count = index_count;
				cl.index_16 = build->index_16;
				if (build->dag && l == 0) {
					cl.table_host = level.table;
				}
			}
			s->cluster_dag = build->dag;
			s->cluster_build = 0;
			landed = true;
			// A foliage hierarchy for the pages wins over the resident one (it keeps the area the resident one loses).
			if (build->pages && !cluster_builds_draw_only && !(s->cluster_pages && s->cluster_pages->foliage)) {
				if (s->cluster_pages) {
					memdelete(s->cluster_pages);
					_surface_drop_streaming(*s);
				}
				s->cluster_pages = build->pages;
				_surface_attach_streaming(*s, build);
				build->pages = nullptr;
				_print_cluster_pages(*s->cluster_pages);
			}
		}
		if (landed) {
			// The path tracer picks a copy's level from the hierarchy: a persistent slot written before it landed holds
			// full detail, and would keep it. Only this mesh's instances write their slots again.
			mesh->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_MULTIMESH_DATA);
		}
		memdelete(build);
		cluster_builds.remove_at_unordered(i);
	}
	_cluster_builds_submit();
	_cluster_builds_read();
}

void MeshStorage::_cluster_builds_submit() {
	// As many as the pool runs low-priority tasks at once (its 0.3 ratio): more would only wait inside the pool
	// holding their arrays, where here a waiting build of a freed surface is dropped at once.
	const uint32_t running_max = MAX(1, int(WorkerThreadPool::get_singleton()->get_thread_count() * 0.3f));
	// In order, oldest first, but for those whose arrays are not here yet.
	uint32_t kept = 0;
	for (uint32_t i = 0; i < cluster_build_queue.size(); i++) {
		ClusterBuild *build = cluster_build_queue[i];
		if (cluster_builds.size() < running_max && build->arrays == ClusterBuild::ARRAYS_HELD) {
			build->task = WorkerThreadPool::get_singleton()->add_native_task(&MeshStorage::_cluster_build_task, build, false, build->pages_only ? "Mesh cluster pages" : "Mesh clusters");
			cluster_builds.push_back(build);
		} else {
			cluster_build_queue[kept++] = build;
		}
	}
	cluster_build_queue.resize(kept);
}

// The arrays that waiting and running builds hold, or will once a read lands.
uint64_t MeshStorage::_cluster_builds_held_bytes() const {
	uint64_t held = 0;
	for (const ClusterBuild *build : cluster_build_queue) {
		held += build->arrays == ClusterBuild::ARRAYS_ON_DEVICE ? 0 : build->array_bytes;
	}
	for (const ClusterBuild *build : cluster_builds) {
		held += build->array_bytes;
	}
	return held;
}

// Once a frame: the next builds in the line get their arrays back from the surfaces' buffers, without waiting for the
// device (its asynchronous downloads), as far as what is held and one frame's step allow.
void MeshStorage::_cluster_builds_read() {
	uint64_t held = _cluster_builds_held_bytes();
	uint64_t step = 0;
	for (uint32_t i = 0; i < cluster_build_queue.size();) {
		ClusterBuild *build = cluster_build_queue[i];
		if (build->arrays != ClusterBuild::ARRAYS_ON_DEVICE) {
			i++;
			continue;
		}
		// A surface larger than either limit goes alone.
		if ((held > 0 && held + build->array_bytes > CLUSTER_QUEUE_BYTES) || (step > 0 && step + build->array_bytes > CLUSTER_QUEUE_READ_BYTES)) {
			break;
		}
		if (!_cluster_build_read(build)) {
			memdelete(build);
			cluster_build_queue.remove_at(i);
			continue;
		}
		held += build->array_bytes;
		step += build->array_bytes;
		i++;
	}
	cluster_queue_stats.held_peak = MAX(cluster_queue_stats.held_peak, held);
	if (cluster_queue_stats.builds > 0 && cluster_build_queue.is_empty() && cluster_builds.is_empty()) {
		if (is_print_verbose_enabled()) {
			print_line(vformat("MESH_CLUSTER_QUEUE: %d builds of %.1f MB, at most %.1f MB of it held at once; %d waited with their arrays on the device alone.", cluster_queue_stats.builds, double(cluster_queue_stats.bytes) / 1048576.0, double(cluster_queue_stats.held_peak) / 1048576.0, cluster_queue_stats.read_back));
		}
		cluster_queue_stats = ClusterQueueStats();
	}
}

// Parts: vertices, attributes, indices, then the levels' indices. False when the surface went or a read failed.
bool MeshStorage::_cluster_build_read(ClusterBuild *p_build) {
	Mesh *mesh = mesh_owner.get_or_null(p_build->mesh);
	Mesh::Surface *s = (mesh && p_build->surface < mesh->surface_count) ? mesh->surfaces[p_build->surface] : nullptr;
	if (!s || s->cluster_build != p_build->id) {
		return false;
	}
	LocalVector<RID> buffers;
	buffers.push_back(s->vertex_buffer);
	buffers.push_back(s->attribute_buffer);
	buffers.push_back(s->index_buffer);
	for (uint32_t l = 0; l < s->lod_count; l++) {
		buffers.push_back(s->lods[l].index_buffer);
	}
	ERR_FAIL_COND_V(int64_t(s->lod_count) != p_build->data.lods.size(), false);
	p_build->arrays = ClusterBuild::ARRAYS_READING;
	// Counted before the first is asked for: a request that finds no staging memory waits for the device, and earlier
	// parts land inside that call.
	for (const RID &buffer : buffers) {
		p_build->reads_pending += buffer.is_valid() ? 1 : 0;
	}
	if (p_build->reads_pending == 0) {
		return false;
	}
	for (uint32_t part = 0; part < buffers.size(); part++) {
		if (buffers[part].is_null()) {
			continue;
		}
		if (RD::get_singleton()->buffer_get_data_async(buffers[part], callable_mp_static(&MeshStorage::_cluster_build_read_landed).bind(p_build->id, int(part))) != OK) {
			ERR_PRINT("Clusters: reading the surface back failed; it draws without them.");
			s->cluster_build = 0;
			return false;
		}
	}
	return true;
}

void MeshStorage::_cluster_build_read_landed(const Vector<uint8_t> &p_data, uint64_t p_id, int p_part) {
	if (!singleton) {
		return; // Landed while the engine quits.
	}
	for (ClusterBuild *build : singleton->cluster_build_queue) {
		if (build->id != p_id) {
			continue;
		}
		if (p_part == 0) {
			build->data.vertex_data = p_data;
			_surface_read_trim(build->data.format, build->data.vertex_data);
		} else if (p_part == 1) {
			build->data.attribute_data = p_data;
		} else if (p_part == 2) {
			build->data.index_data = p_data;
		} else {
			build->data.lods.write[p_part - 3].index_data = p_data;
		}
		if (--build->reads_pending == 0) {
			build->arrays = ClusterBuild::ARRAYS_HELD; // The next frame's submit takes it.
		}
		return;
	}
	// Its surface went while the read ran.
}

void MeshStorage::_surface_free_clusters(Mesh::Surface &r_surface, bool p_keep_foliage_pages) {
	_cluster_meshlets_drop(&r_surface);
	for (uint32_t j = 0; j < r_surface.cluster_level_count; j++) {
		if (r_surface.cluster_levels[j].pack.is_valid()) {
			RD::get_singleton()->free_rid(r_surface.cluster_levels[j].pack);
			continue;
		}
		if (cluster_builds_draw_only) {
			continue; // A level that waits in its file (mesh_storage_levels.cpp).
		}
		if (r_surface.cluster_levels[j].index_buffer.is_valid()) {
			RD::get_singleton()->free_rid(r_surface.cluster_levels[j].index_buffer); // Its index array goes with it.
		}
		RD::get_singleton()->free_rid(r_surface.cluster_levels[j].table);
		if (r_surface.cluster_levels[j].meshlets.is_valid()) {
			RD::get_singleton()->free_rid(r_surface.cluster_levels[j].meshlets);
		}
		if (r_surface.cluster_levels[j].local_buffer.is_valid()) {
			RD::get_singleton()->free_rid(r_surface.cluster_levels[j].local_buffer);
		}
	}
	if (r_surface.cluster_levels) {
		memdelete_arr(r_surface.cluster_levels);
	}
	r_surface.cluster_levels = nullptr;
	r_surface.cluster_level_count = 0;
	r_surface.cluster_dag = false;
	const bool keep_pages = p_keep_foliage_pages && ((r_surface.cluster_pages && r_surface.cluster_pages->foliage) || r_surface.cluster_pages_build);
	if (r_surface.cluster_pages && !keep_pages) {
		memdelete(r_surface.cluster_pages);
		r_surface.cluster_pages = nullptr;
		_surface_drop_streaming(r_surface);
	}
	const uint64_t cancel_ids[2] = { r_surface.cluster_build, keep_pages ? 0 : r_surface.cluster_pages_build };
	for (const uint64_t cancel_id : cancel_ids) {
		if (!cancel_id) {
			continue;
		}
		bool found = false;
		for (uint32_t i = 0; i < cluster_build_queue.size(); i++) {
			if (cluster_build_queue[i]->id == cancel_id) {
				memdelete(cluster_build_queue[i]); // Not started: its arrays go now.
				cluster_build_queue.remove_at(i);
				found = true;
				break;
			}
		}
		for (uint32_t i = 0; !found && i < cluster_builds.size(); i++) {
			if (cluster_builds[i]->id == cancel_id) {
				cluster_builds[i]->cancelled.set(); // Stops at its next check; its arrays go when the worker leaves it.
				break;
			}
		}
	}
	r_surface.cluster_build = 0;
	if (!keep_pages) {
		r_surface.cluster_pages_build = 0;
	}
}

PackedStringArray MeshStorage::mesh_bake_geometry_pages(RID p_mesh, const String &p_dir) {
	PackedStringArray paths;
	// The setting alone: the card an export is made on says nothing about the player's.
	static const bool geometry_streaming_on = GLOBAL_GET("rendering/streaming/geometry_streaming");
	static const bool clusters = GLOBAL_GET("rendering/gpu_driven/cluster_culling");
	static const bool cluster_lod = GLOBAL_GET("rendering/gpu_driven/cluster_lod");
	static const int cluster_min = GLOBAL_GET("rendering/gpu_driven/cluster_culling_min_triangles");
	static const float foliage_coverage_error = GLOBAL_GET("rendering/gpu_driven/cluster_foliage_coverage_error");
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL_V(mesh, paths);
	if (!geometry_streaming_on || p_dir.is_empty()) {
		return paths;
	}
	for (uint32_t i = 0; i < mesh->surface_count; i++) {
		const RenderingServerTypes::SurfaceData data = static_cast<const MeshStorage *>(this)->mesh_get_surface(p_mesh, int(i));
		// The same surfaces mesh_add_surface() builds a streamed hierarchy for: the resident cluster LOD one, a foliage one.
		const bool cluster_mesh = data.primitive == RSE::PRIMITIVE_TRIANGLES && data.index_count / 3 >= uint32_t(MAX(cluster_min, 1));
		const bool use_as_storage = data.skin_data.size() || mesh->blend_shape_count > 0 || _surface_moves(data.format);
		bool kinds[2] = { clusters && !mesh->clusters_off && !use_as_storage && cluster_mesh && cluster_lod && !mesh->cluster_lod_off, mesh->cluster_foliage && !mesh->clusters_off && cluster_mesh };
		for (int k = 0; k < 2; k++) {
			if (!kinds[k]) {
				continue;
			}
			const bool foliage = k == 1;
			const ClusterCards cards = foliage ? mesh->cluster_cards : ClusterCards();
			String path = _mesh_page_file_name(data, foliage, foliage_coverage_error, cards, p_dir);
			if (!_mesh_page_file_readable(path, nullptr)) {
				LocalVector<float> positions;
				ClusterPages pages;
				Vector<uint8_t> level_indices;
				Vector<uint8_t> level_table;
				uint32_t level_count = 0;
				const SafeFlag not_cancelled; // An export bake runs to the end.
				const bool index_16 = data.vertex_count <= 65536 && data.vertex_count > 0;
				const uint32_t vertex_bytes = _mesh_page_vertex_bytes(data.format);
				if (!_mesh_cluster_positions(data, positions) || !_mesh_build_cluster_dag(data, positions, index_16, foliage, foliage_coverage_error, cards, vertex_bytes, not_cancelled, level_indices, level_table, level_count, pages)) {
					continue;
				}
				GeometryPageBuilder::Output *output = _mesh_build_geometry_pages(data, positions, pages);
				_mesh_save_page_file(output, path);
				if (output) {
					memdelete(output);
				}
			}
			if (!path.is_empty()) {
				paths.push_back(path);
			}
		}
	}
	return paths;
}

void MeshStorage::_surface_start_cluster_build(Mesh *p_mesh, Mesh::Surface *p_surface_data, RID p_mesh_rid, uint32_t p_surface, const RenderingServerTypes::SurfaceData &p_data, bool p_pages_only, bool p_plain, const String &p_pack_file) {
	if (!cluster_builds_enabled || (p_pages_only && cluster_builds_draw_only)) {
		return; // No cluster path in this renderer: nothing would collect the build.
	}
	static const int cluster_min = GLOBAL_GET("rendering/gpu_driven/cluster_culling_min_triangles");
	static const bool cluster_lod = GLOBAL_GET("rendering/gpu_driven/cluster_lod");
	static const float foliage_coverage_error = GLOBAL_GET("rendering/gpu_driven/cluster_foliage_coverage_error");
	Mesh::Surface *s = p_surface_data;
	ClusterBuild *build = memnew(ClusterBuild);
	build->mesh = p_mesh_rid;
	build->surface = p_surface;
	build->id = cluster_build_next++;
	build->data = p_data;
	build->index_16 = p_data.vertex_count <= 65536 && p_data.vertex_count > 0;
	build->min_triangles = uint32_t(MAX(cluster_min, 1));
	build->pages_only = p_pages_only;
	build->foliage_coverage_error = foliage_coverage_error;
	build->cards = p_pages_only ? p_mesh->cluster_cards : ClusterCards();
	build->stream = stream_geometry && !cluster_builds_draw_only;
	// The editor writes page files where an export packs them (GeometryPagesExportPlugin), so a shipped game finds
	// every surface the editor drew without writing its own first.
	static const String geometry_page_cache = Engine::get_singleton()->is_editor_hint() ? ProjectSettings::get_singleton()->globalize_path(GEOMETRY_PAGES_SHIPPED_DIR) : String(GLOBAL_GET("rendering/streaming/geometry_page_cache"));
	build->page_cache = geometry_page_cache;
	build->lod = !p_pages_only && !p_plain && cluster_lod && !p_mesh->cluster_lod_off;
	// The software rasterizer's vertex lists, only while it can run (they cost about 1.3x the cluster indices).
	static const bool cluster_local = []() {
		const String env = OS::get_singleton()->get_environment("BERLENGA_SW_RASTER");
		const bool sw = env == "1" || (env != "0" && bool(GLOBAL_GET("rendering/gpu_driven/software_raster")));
		const String reuse = OS::get_singleton()->get_environment("BERLENGA_SW_RASTER_VERTEX_REUSE");
		return sw && (reuse.is_empty() ? bool(GLOBAL_GET("rendering/gpu_driven/software_raster_vertex_reuse")) : reuse == "1");
	}();
	build->local = !p_pages_only && cluster_local && !cluster_builds_draw_only;
	build->pack = cluster_builds_draw_only;
	if (!p_pack_file.is_empty()) {
		build->from_file = true;
		build->level_file = s->levels->file;
		build->pack_file = p_pack_file;
	}
	build->vertex_bytes = _mesh_page_vertex_bytes(p_data.format);
	if (p_pages_only) {
		s->cluster_pages_build = build->id;
	} else {
		s->cluster_build = build->id;
	}
	build->array_bytes = p_data.vertex_data.size() + p_data.attribute_data.size() + p_data.index_data.size();
	for (const RenderingServerTypes::SurfaceData::LOD &lod : p_data.lods) {
		build->array_bytes += lod.index_data.size();
	}
	cluster_queue_stats.builds++;
	cluster_queue_stats.bytes += build->array_bytes;
	// On a phone the surface's buffers and these copies share one memory, and a scene that grows or loads its plants
	// queues hundreds of megabytes before its first frame.
	const uint64_t held = _cluster_builds_held_bytes();
	if (cluster_builds_draw_only && !build->from_file && held > 0 && held + build->array_bytes > CLUSTER_QUEUE_BYTES) {
		build->arrays = ClusterBuild::ARRAYS_ON_DEVICE;
		build->data.vertex_data = Vector<uint8_t>();
		build->data.attribute_data = Vector<uint8_t>();
		build->data.index_data = Vector<uint8_t>();
		for (RenderingServerTypes::SurfaceData::LOD &lod : build->data.lods) {
			lod.index_data = Vector<uint8_t>();
		}
		cluster_queue_stats.read_back++;
	} else {
		cluster_queue_stats.held_peak = MAX(cluster_queue_stats.held_peak, held + build->array_bytes);
	}
	cluster_build_queue.push_back(build);
	_cluster_builds_submit();
}

// The full mesh's index buffer and array and every level's, from index_count and lods[].index_count. Where the device
// can, they are parts of one buffer (Surface::joined_index_buffer).
void MeshStorage::_surface_create_index_buffers(Mesh::Surface *p_surface, RD::IndexBufferFormat p_format, const Vector<uint8_t> &p_indices, const LocalVector<Vector<uint8_t>> &p_lod_indices, BitField<RD::BufferCreationBits> p_flags) {
	RD *rd = RD::get_singleton();
	const uint32_t index_size = p_format == RD::INDEX_BUFFER_FORMAT_UINT16 ? 2 : 4;
	const uint32_t lod_count = MIN(p_surface->lod_count, p_lod_indices.size());

	// In indices, not bytes: a shadow mesh with the same levels has its own at the same places, whatever its format.
	const uint64_t alignment = RD::BUFFER_RANGE_ALIGNMENT / sizeof(uint16_t);
	uint64_t joined_count = p_surface->index_count;
	bool join = lod_count > 0 && rd->has_feature(RD::SUPPORTS_BUFFER_RANGES);
	for (uint32_t i = 0; i < lod_count; i++) {
		joined_count = (joined_count + alignment - 1) / alignment * alignment;
		p_surface->lods[i].joined_first_index = joined_count;
		joined_count += p_surface->lods[i].index_count;
		join = join && !p_lod_indices[i].is_empty();
	}
	if (join && joined_count * index_size <= UINT32_MAX) {
		Vector<uint8_t> joined;
		joined.resize_initialized(joined_count * index_size);
		uint8_t *w = joined.ptrw();
		memcpy(w, p_indices.ptr(), p_indices.size());
		for (uint32_t i = 0; i < lod_count; i++) {
			memcpy(w + uint64_t(p_surface->lods[i].joined_first_index) * index_size, p_lod_indices[i].ptr(), p_lod_indices[i].size());
		}
		p_surface->joined_index_buffer = rd->index_buffer_create(joined_count, p_format, joined, false, p_flags);
	}
	if (p_surface->joined_index_buffer.is_valid()) {
		p_surface->joined_index_array = rd->index_array_create(p_surface->joined_index_buffer, 0, joined_count);
		p_surface->index_buffer = rd->index_buffer_create_range(p_surface->joined_index_buffer, 0, p_surface->index_count);
	} else {
		p_surface->index_buffer = rd->index_buffer_create(p_surface->index_count, p_format, p_indices, false, p_flags);
	}
	p_surface->index_array = rd->index_array_create(p_surface->index_buffer, 0, p_surface->index_count);
	for (uint32_t i = 0; i < lod_count; i++) {
		Mesh::Surface::LOD &lod = p_surface->lods[i];
		if (p_surface->joined_index_buffer.is_valid()) {
			lod.index_buffer = rd->index_buffer_create_range(p_surface->joined_index_buffer, lod.joined_first_index, lod.index_count);
		} else {
			lod.index_buffer = rd->index_buffer_create(lod.index_count, p_format, p_lod_indices[i], false, p_flags);
		}
		lod.index_array = rd->index_array_create(lod.index_buffer, 0, lod.index_count);
	}
}

void MeshStorage::mesh_add_surface(RID p_mesh, const RenderingServerTypes::SurfaceData &p_surface) {
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL(mesh);

	ERR_FAIL_COND(mesh->surface_count == RSE::MAX_MESH_SURFACES);

#ifdef DEBUG_ENABLED
	//do a validation, to catch errors first
	{
		uint32_t stride = 0;
		uint32_t attrib_stride = 0;
		uint32_t skin_stride = 0;

		for (int i = 0; i < RSE::ARRAY_WEIGHTS; i++) {
			if ((p_surface.format & (1ULL << i))) {
				switch (i) {
					case RSE::ARRAY_VERTEX: {
						if ((p_surface.format & RSE::ARRAY_FLAG_USE_2D_VERTICES) || (p_surface.format & RSE::ARRAY_FLAG_COMPRESS_ATTRIBUTES)) {
							stride += sizeof(float) * 2;
						} else {
							stride += sizeof(float) * 3;
						}

					} break;
					case RSE::ARRAY_NORMAL: {
						stride += sizeof(uint16_t) * 2;

					} break;
					case RSE::ARRAY_TANGENT: {
						if (!(p_surface.format & RSE::ARRAY_FLAG_COMPRESS_ATTRIBUTES)) {
							stride += sizeof(uint16_t) * 2;
						}
					} break;
					case RSE::ARRAY_COLOR: {
						attrib_stride += sizeof(uint32_t);
					} break;
					case RSE::ARRAY_TEX_UV: {
						if (p_surface.format & RSE::ARRAY_FLAG_COMPRESS_ATTRIBUTES) {
							attrib_stride += sizeof(uint16_t) * 2;
						} else {
							attrib_stride += sizeof(float) * 2;
						}

					} break;
					case RSE::ARRAY_TEX_UV2: {
						if (p_surface.format & RSE::ARRAY_FLAG_COMPRESS_ATTRIBUTES) {
							attrib_stride += sizeof(uint16_t) * 2;
						} else {
							attrib_stride += sizeof(float) * 2;
						}

					} break;
					case RSE::ARRAY_CUSTOM0:
					case RSE::ARRAY_CUSTOM1:
					case RSE::ARRAY_CUSTOM2:
					case RSE::ARRAY_CUSTOM3: {
						int idx = i - RSE::ARRAY_CUSTOM0;
						const uint32_t fmt_shift[RSE::ARRAY_CUSTOM_COUNT] = { RSE::ARRAY_FORMAT_CUSTOM0_SHIFT, RSE::ARRAY_FORMAT_CUSTOM1_SHIFT, RSE::ARRAY_FORMAT_CUSTOM2_SHIFT, RSE::ARRAY_FORMAT_CUSTOM3_SHIFT };
						uint32_t fmt = (p_surface.format >> fmt_shift[idx]) & RSE::ARRAY_FORMAT_CUSTOM_MASK;
						const uint32_t fmtsize[RSE::ARRAY_CUSTOM_MAX] = { 4, 4, 4, 8, 4, 8, 12, 16 };
						attrib_stride += fmtsize[fmt];

					} break;
					case RSE::ARRAY_WEIGHTS:
					case RSE::ARRAY_BONES: {
						//uses a separate array
						bool use_8 = p_surface.format & RSE::ARRAY_FLAG_USE_8_BONE_WEIGHTS;
						skin_stride += sizeof(int16_t) * (use_8 ? 16 : 8);
					} break;
				}
			}
		}

		int expected_size = stride * p_surface.vertex_count;
		ERR_FAIL_COND_MSG(expected_size != p_surface.vertex_data.size(), "Size of vertex data provided (" + itos(p_surface.vertex_data.size()) + ") does not match expected (" + itos(expected_size) + ")");

		int bs_expected_size = expected_size * mesh->blend_shape_count;

		ERR_FAIL_COND_MSG(bs_expected_size != p_surface.blend_shape_data.size(), "Size of blend shape data provided (" + itos(p_surface.blend_shape_data.size()) + ") does not match expected (" + itos(bs_expected_size) + ")");

		int expected_attrib_size = attrib_stride * p_surface.vertex_count;
		ERR_FAIL_COND_MSG(expected_attrib_size != p_surface.attribute_data.size(), "Size of attribute data provided (" + itos(p_surface.attribute_data.size()) + ") does not match expected (" + itos(expected_attrib_size) + ")");

		if ((p_surface.format & RSE::ARRAY_FORMAT_WEIGHTS) && (p_surface.format & RSE::ARRAY_FORMAT_BONES)) {
			expected_size = skin_stride * p_surface.vertex_count;
			ERR_FAIL_COND_MSG(expected_size != p_surface.skin_data.size(), "Size of skin data provided (" + itos(p_surface.skin_data.size()) + ") does not match expected (" + itos(expected_size) + ")");
		}
	}

#endif

	uint64_t surface_version = p_surface.format & (uint64_t(RSE::ARRAY_FLAG_FORMAT_VERSION_MASK) << RSE::ARRAY_FLAG_FORMAT_VERSION_SHIFT);
	RenderingServerTypes::SurfaceData new_surface = p_surface;
#ifdef DISABLE_DEPRECATED

	ERR_FAIL_COND_MSG(surface_version != RSE::ARRAY_FLAG_FORMAT_CURRENT_VERSION, "Surface version provided (" + itos(int(surface_version >> RSE::ARRAY_FLAG_FORMAT_VERSION_SHIFT)) + ") does not match current version (" + itos(RSE::ARRAY_FLAG_FORMAT_CURRENT_VERSION >> RSE::ARRAY_FLAG_FORMAT_VERSION_SHIFT) + ")");

#else

	if (surface_version != uint64_t(RSE::ARRAY_FLAG_FORMAT_CURRENT_VERSION)) {
		RS::get_singleton()->fix_surface_compatibility(new_surface);
		surface_version = new_surface.format & (RSE::ARRAY_FLAG_FORMAT_VERSION_MASK << RSE::ARRAY_FLAG_FORMAT_VERSION_SHIFT);
		ERR_FAIL_COND_MSG(surface_version != RSE::ARRAY_FLAG_FORMAT_CURRENT_VERSION,
				vformat("Surface version provided (%d) does not match current version (%d).",
						(surface_version >> RSE::ARRAY_FLAG_FORMAT_VERSION_SHIFT) & RSE::ARRAY_FLAG_FORMAT_VERSION_MASK,
						(RSE::ARRAY_FLAG_FORMAT_CURRENT_VERSION >> RSE::ARRAY_FLAG_FORMAT_VERSION_SHIFT) & RSE::ARRAY_FLAG_FORMAT_VERSION_MASK));
	}
#endif

	Mesh::Surface *s = memnew(Mesh::Surface);
	_surface_rt_invalidate(s);

	s->format = new_surface.format;
	s->primitive = new_surface.primitive;
	s->cluster_lod_asked = mesh->cluster_lod_asked;

	const bool use_as_storage = (new_surface.skin_data.size() || mesh->blend_shape_count > 0 || _surface_moves(new_surface.format));
	const bool requested_storage_buffer = (new_surface.format & RSE::ARRAY_FLAG_USE_STORAGE_BUFFER);
	BitField<RD::BufferCreationBits> as_storage_flag = (use_as_storage || requested_storage_buffer) ? RD::BUFFER_CREATION_AS_STORAGE_BIT : 0;
	BitField<RD::BufferCreationBits> requested_storage_flag = requested_storage_buffer ? RD::BUFFER_CREATION_AS_STORAGE_BIT : 0;
	// Raytracing needs all geometry buffers usable as acceleration-structure build
	// inputs and addressable via buffer device address for bindless closest-hit access.
	if (RD::get_singleton()->has_feature(RD::SUPPORTS_RAYTRACING_PIPELINE) || RD::get_singleton()->has_feature(RD::SUPPORTS_RAY_QUERY)) {
		as_storage_flag.set_flag(RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT);
		as_storage_flag.set_flag(RD::BUFFER_CREATION_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT);
		as_storage_flag.set_flag(RD::BUFFER_CREATION_AS_STORAGE_BIT);
		requested_storage_flag.set_flag(RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT);
		requested_storage_flag.set_flag(RD::BUFFER_CREATION_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT);
		requested_storage_flag.set_flag(RD::BUFFER_CREATION_AS_STORAGE_BIT);
	}
	// The mesh shading path and the compute rasterizer fetch the vertices of meshlet surfaces by address
	// (mesh_storage_meshlets.cpp).
	if ((meshlets_enabled || compute_raster_enabled) && RD::get_singleton()->has_feature(RD::SUPPORTS_BUFFER_DEVICE_ADDRESS)) {
		as_storage_flag.set_flag(RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT);
		requested_storage_flag.set_flag(RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT);
	}

	// A heavy mesh on Mobile gets its far levels here; the rest waits in a file (mesh_storage_levels.cpp).
	s->levels = _levels_start(mesh, p_mesh, s, new_surface);

	if (new_surface.vertex_data.size() && !s->levels) {
		// If we have an uncompressed surface that contains normals, but not tangents, we need to differentiate the array
		// from a compressed array in the shader. To do so, we allow the normal to read 4 components out of the buffer
		// But only give it 2 components per normal. So essentially, each vertex reads the next normal in normal.zw.
		// This allows us to avoid adding a shader permutation, and avoid passing dummy tangents. Since the stride is kept small
		// this should still be a net win for bandwidth.
		// If we do this, then the last normal will read past the end of the array. So we need to pad the array with dummy data.
		if (!(new_surface.format & RSE::ARRAY_FLAG_COMPRESS_ATTRIBUTES) && (new_surface.format & RSE::ARRAY_FORMAT_NORMAL) && !(new_surface.format & RSE::ARRAY_FORMAT_TANGENT)) {
			// Unfortunately, we need to copy the buffer, which is fine as doing a resize triggers a CoW anyway.
			Vector<uint8_t> new_vertex_data;
			new_vertex_data.resize_initialized(new_surface.vertex_data.size() + sizeof(uint16_t) * 2);
			memcpy(new_vertex_data.ptrw(), new_surface.vertex_data.ptr(), new_surface.vertex_data.size());
			s->vertex_buffer = RD::get_singleton()->vertex_buffer_create(new_vertex_data.size(), new_vertex_data, as_storage_flag);
			s->vertex_buffer_size = new_vertex_data.size();
		} else {
			s->vertex_buffer = RD::get_singleton()->vertex_buffer_create(new_surface.vertex_data.size(), new_surface.vertex_data, as_storage_flag);
			s->vertex_buffer_size = new_surface.vertex_data.size();
		}
	}

	if (new_surface.attribute_data.size() && !s->levels) {
		s->attribute_buffer = RD::get_singleton()->vertex_buffer_create(new_surface.attribute_data.size(), new_surface.attribute_data, requested_storage_flag);
		s->attribute_buffer_size = new_surface.attribute_data.size();
	}
	if (new_surface.skin_data.size()) {
		s->skin_buffer = RD::get_singleton()->vertex_buffer_create(new_surface.skin_data.size(), new_surface.skin_data, as_storage_flag);
		s->skin_buffer_size = new_surface.skin_data.size();
	}

	s->vertex_count = new_surface.vertex_count;

	if (new_surface.format & RSE::ARRAY_FORMAT_BONES) {
		mesh->has_bone_weights = true;
	}
	if (_surface_moves(new_surface.format)) {
		mesh->has_moving_vertices = true;
	}

	if (new_surface.index_count && !s->levels) {
		bool is_index_16 = new_surface.vertex_count <= 65536 && new_surface.vertex_count > 0;

		s->index_buffer_size = new_surface.index_data.size();
		s->index_count = new_surface.index_count;
		if (mesh->rt_bone_parts && new_surface.skin_data.size() && new_surface.primitive == RSE::PRIMITIVE_TRIANGLES) {
			const bool eight = new_surface.format & RSE::ARRAY_FLAG_USE_8_BONE_WEIGHTS;
			Vector<uint8_t> parted;
			group_rt_bone_parts(new_surface.skin_data.ptr(), new_surface.skin_data.size() / new_surface.vertex_count, eight, new_surface.index_data.ptr(), new_surface.index_count, is_index_16, parted, s->rt_bone_parts);
			if (!s->rt_bone_parts.is_empty()) {
				s->rt_bone_part_index_buffer = RD::get_singleton()->index_buffer_create(new_surface.index_count, is_index_16 ? RD::INDEX_BUFFER_FORMAT_UINT16 : RD::INDEX_BUFFER_FORMAT_UINT32, parted, false, requested_storage_flag);
			}
		}
		LocalVector<Vector<uint8_t>> lod_indices;
		if (new_surface.lods.size()) {
			s->lods = memnew_arr(Mesh::Surface::LOD, new_surface.lods.size());
			s->lod_count = new_surface.lods.size();
			s->part_thinning_error = mesh->part_thinning_error;

			for (int i = 0; i < new_surface.lods.size(); i++) {
				uint32_t indices = new_surface.lods[i].index_data.size() / (is_index_16 ? 2 : 4);
				s->lods[i].index_buffer_size = new_surface.lods[i].index_data.size();
				s->lods[i].edge_length = new_surface.lods[i].edge_length;
				s->lods[i].index_count = indices;
				s->lods[i].matches_base = new_surface.lods[i].index_data == new_surface.index_data;
				s->lods[i].draws_nothing = new_surface.primitive == RSE::PRIMITIVE_TRIANGLES && _lod_draws_nothing(new_surface.lods[i].index_data, is_index_16);
				lod_indices.push_back(new_surface.lods[i].index_data);
			}
		}
		_surface_create_index_buffers(s, is_index_16 ? RD::INDEX_BUFFER_FORMAT_UINT16 : RD::INDEX_BUFFER_FORMAT_UINT32, new_surface.index_data, lod_indices, requested_storage_flag);
	}

	ERR_FAIL_COND_MSG(!new_surface.index_count && !new_surface.vertex_count, "Meshes must contain a vertex array, an index array, or both");

	s->aabb = new_surface.aabb;
	s->bone_aabbs = new_surface.bone_aabbs; //only really useful for returning them.
	s->mesh_to_skeleton_xform = p_surface.mesh_to_skeleton_xform;

	s->uv_scale = new_surface.uv_scale;

	if (mesh->blend_shape_count > 0) {
		s->blend_shape_buffer = RD::get_singleton()->storage_buffer_create(new_surface.blend_shape_data.size(), new_surface.blend_shape_data);
		RD::get_singleton()->set_resource_name(s->blend_shape_buffer, "Mesh blend shapes");
		s->blend_shape_buffer_size = new_surface.blend_shape_data.size();
	}

	if (use_as_storage) {
		Vector<RD::Uniform> uniforms;
		{
			RD::Uniform u;
			u.binding = 0;
			u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
			if (s->vertex_buffer.is_valid()) {
				u.append_id(s->vertex_buffer);
			} else {
				u.append_id(default_rd_storage_buffer);
			}
			uniforms.push_back(u);
		}
		{
			RD::Uniform u;
			u.binding = 1;
			u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
			if (s->skin_buffer.is_valid()) {
				u.append_id(s->skin_buffer);
			} else {
				u.append_id(default_rd_storage_buffer);
			}
			uniforms.push_back(u);
		}
		{
			RD::Uniform u;
			u.binding = 2;
			u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
			if (s->blend_shape_buffer.is_valid()) {
				u.append_id(s->blend_shape_buffer);
			} else {
				u.append_id(default_rd_storage_buffer);
			}
			uniforms.push_back(u);
		}

		s->uniform_set = RD::get_singleton()->uniform_set_create(uniforms, skeleton_shader.version_shader[0], SkeletonShader::UNIFORM_SET_SURFACE);
	}

	if (mesh->surface_count == 0) {
		mesh->aabb = new_surface.aabb;
	} else {
		mesh->aabb.merge_with(new_surface.aabb);
	}
	mesh->skeleton_aabb_version = 0;

	s->material = new_surface.material;

	mesh->surfaces = (Mesh::Surface **)memrealloc(mesh->surfaces, sizeof(Mesh::Surface *) * (mesh->surface_count + 1));
	mesh->surfaces[mesh->surface_count] = s;
	mesh->surface_count++;
	if (!s->levels && !requested_storage_buffer) { // Else others may write to its buffers.
		_recent_add(s, new_surface);
	}
	_mesh_name_buffers(mesh, mesh->surface_count - 1);

	// The background builds of the surface (clusters, meshlets, the host copy that streaming releases to) go through
	// lists all meshes share, which only the render thread touches. RenderingServer::mesh_create_from_surfaces() runs
	// this on the caller's thread, a loading worker among them: the surface then keeps its request until the render
	// thread takes it (mesh_start_builds(), queued behind the mesh).
	s->build_request = memnew(Mesh::Surface::BuildRequest);
	if (!s->levels) {
		s->build_request->data = new_surface;
	}
	s->build_request->storage_flags = as_storage_flag;
	s->build_request->other_flags = requested_storage_flag;
	if (RS::get_singleton()->is_on_render_thread()) {
		mesh_start_builds(p_mesh);
	}

	for (MeshInstance *mi : mesh->instances) {
		_mesh_instance_add_surface(mi, mesh, mesh->surface_count - 1);
	}

	mesh->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_MESH);

	for (Mesh *E : mesh->shadow_owners) {
		Mesh *shadow_owner = E;
		shadow_owner->shadow_mesh = RID();
		shadow_owner->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_MESH);
	}

	mesh->material_cache.clear();
}

void MeshStorage::mesh_start_builds(RID p_mesh) {
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	if (!mesh) {
		return; // Freed since it was queued.
	}
	for (uint32_t i = 0; i < mesh->surface_count; i++) {
		if (mesh->surfaces[i]->build_request) {
			_surface_start_builds(mesh, p_mesh, i);
		}
	}
}

void MeshStorage::_surface_start_builds(Mesh *p_mesh, RID p_mesh_rid, uint32_t p_surface) {
	Mesh::Surface *s = p_mesh->surfaces[p_surface];
	Mesh::Surface::BuildRequest *request = s->build_request;
	s->build_request = nullptr;
	if (s->levels) {
		_levels_register(s); // Its clusters are built from the file.
		memdelete(request);
		return;
	}
	const RenderingServerTypes::SurfaceData &data = request->data;
	const bool use_as_storage = data.skin_data.size() || p_mesh->blend_shape_count > 0 || _surface_moves(data.format);

	if (data.index_count) {
		// Clusters for big meshes (step 5), for the full mesh and each LOD while they keep enough triangles; read
		// when the surface is made, so a change applies to new meshes. Built on a worker (a scanned cliff takes
		// seconds); the surface draws as before until process_cluster_builds() attaches them. Low priority: these
		// builds can run for minutes on a small CPU, and as high-priority tasks they took every worker while a
		// pipeline compile the frame waits on sat behind them (the frame stalled until the last build ended).
		static const bool clusters = GLOBAL_GET("rendering/gpu_driven/cluster_culling");
		static const int cluster_min = GLOBAL_GET("rendering/gpu_driven/cluster_culling_min_triangles");
		const bool cluster_mesh = data.primitive == RSE::PRIMITIVE_TRIANGLES && data.index_count / 3 >= uint32_t(MAX(cluster_min, 1));
		if (clusters && !p_mesh->clusters_off && !use_as_storage && cluster_mesh) {
			_surface_start_cluster_build(p_mesh, s, p_mesh_rid, p_surface, data, false);
		}
		// A foliage hierarchy is only for the geometry pages: without streaming nothing reads it.
		if (p_mesh->cluster_foliage && !p_mesh->clusters_off && cluster_mesh && stream_geometry) {
			_surface_start_cluster_build(p_mesh, s, p_mesh_rid, p_surface, data, true);
		}
	}

	_meshlets_request(s, data);
	// Only surfaces on their way to geometry pages (a hierarchy build started): the rest never release, so keep no copy.
	if (release_mesh_buffers && !cluster_builds_draw_only && (s->cluster_build || s->cluster_pages_build || s->streaming_surface != 0xFFFFFFFFu) && data.primitive == RSE::PRIMITIVE_TRIANGLES && !use_as_storage && p_mesh->blend_shape_count == 0 && !(data.format & RSE::ARRAY_FLAG_USE_2D_VERTICES) && s->vertex_buffer.is_valid() && s->index_buffer.is_valid()) {
		_buffers_keep_host(s, data.vertex_data, data.attribute_data, data.index_data, data, request->storage_flags, request->other_flags);
	}
	memdelete(request);
}

void MeshStorage::_mesh_surface_clear(Mesh *p_mesh, int p_surface) {
	Mesh::Surface &s = *p_mesh->surfaces[p_surface];
	_recent_drop(&s);
	_buffers_free_host(&s);
	_levels_free(&s);
	if (s.build_request) {
		memdelete(s.build_request);
	}

	if (s.vertex_buffer.is_valid()) {
		RD::get_singleton()->free_rid(s.vertex_buffer); // Clears arrays as dependency automatically, including all versions.
	}
	if (s.attribute_buffer.is_valid()) {
		RD::get_singleton()->free_rid(s.attribute_buffer);
	}
	if (s.skin_buffer.is_valid()) {
		RD::get_singleton()->free_rid(s.skin_buffer);
	}
	if (s.rt_bone_part_index_buffer.is_valid()) {
		RD::get_singleton()->free_rid(s.rt_bone_part_index_buffer);
	}
	if (s.versions) {
		memfree(s.versions); // reallocs, so free with memfree.
	}

	if (s.index_buffer.is_valid()) {
		RD::get_singleton()->free_rid(s.index_buffer);
	}
	_surface_free_clusters(s);

	if (s.lod_count) {
		for (uint32_t j = 0; j < s.lod_count; j++) {
			if (s.lods[j].index_buffer.is_valid()) {
				RD::get_singleton()->free_rid(s.lods[j].index_buffer);
			}
		}
		memdelete_arr(s.lods);
	}
	if (s.joined_index_buffer.is_valid()) {
		RD::get_singleton()->free_rid(s.joined_index_buffer); // After its parts.
	}

	if (s.blend_shape_buffer.is_valid()) {
		RD::get_singleton()->free_rid(s.blend_shape_buffer);
	}

	_meshlets_drop(&s);

	memdelete(p_mesh->surfaces[p_surface]);
}

int MeshStorage::mesh_get_blend_shape_count(RID p_mesh) const {
	const Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL_V(mesh, -1);
	return mesh->blend_shape_count;
}

void MeshStorage::mesh_set_blend_shape_mode(RID p_mesh, RSE::BlendShapeMode p_mode) {
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL(mesh);
	ERR_FAIL_INDEX((int)p_mode, 2);

	mesh->blend_shape_mode = p_mode;
}

RSE::BlendShapeMode MeshStorage::mesh_get_blend_shape_mode(RID p_mesh) const {
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL_V(mesh, RSE::BLEND_SHAPE_MODE_NORMALIZED);
	return mesh->blend_shape_mode;
}

void MeshStorage::mesh_surface_update_vertex_region(RID p_mesh, int p_surface, int p_offset, const Vector<uint8_t> &p_data) {
	ERR_FAIL_COND(p_data.is_empty());
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL(mesh);
	ERR_FAIL_UNSIGNED_INDEX((uint32_t)p_surface, mesh->surface_count);
	ERR_FAIL_COND(!_levels_leave(mesh, p_surface)); // The offset is one in the whole buffer.
	_buffers_use(mesh->surfaces[p_surface]);
	_buffers_free_host(mesh->surfaces[p_surface]); // Edited in place: the host bytes no longer match, so it keeps its buffers.
	ERR_FAIL_COND(mesh->surfaces[p_surface]->vertex_buffer.is_null());

	uint64_t data_size = p_data.size();
	const uint8_t *r = p_data.ptr();

	_recent_drop(mesh->surfaces[p_surface]);
	RD::get_singleton()->buffer_update(mesh->surfaces[p_surface]->vertex_buffer, p_offset, data_size, r);
	_meshlets_drop(mesh->surfaces[p_surface]); // The bounds and meshlets no longer match; the surface keeps the vertex path.
	mesh->surfaces[p_surface]->meshlets_off = true;

	// Moved vertices leave the clusters' bounds behind (step 5): the surface draws whole from now on.
	_surface_free_clusters(*mesh->surfaces[p_surface]);

	// Invalidate RT cache for this surface.
	_surface_rt_invalidate(mesh->surfaces[p_surface], true);
	for (MeshInstance *mi : mesh->instances) {
		mi->dirty = true; // Their buffers are written from this one.
	}
	mesh->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_MESH_VERTICES);
}

void MeshStorage::mesh_surface_update_attribute_region(RID p_mesh, int p_surface, int p_offset, const Vector<uint8_t> &p_data) {
	ERR_FAIL_COND(p_data.is_empty());
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL(mesh);
	ERR_FAIL_UNSIGNED_INDEX((uint32_t)p_surface, mesh->surface_count);
	ERR_FAIL_COND(!_levels_leave(mesh, p_surface)); // The offset is one in the whole buffer.
	_buffers_use(mesh->surfaces[p_surface]);
	_buffers_free_host(mesh->surfaces[p_surface]); // Edited in place: the host bytes no longer match, so it keeps its buffers.
	ERR_FAIL_COND(mesh->surfaces[p_surface]->attribute_buffer.is_null());

	uint64_t data_size = p_data.size();
	const uint8_t *r = p_data.ptr();

	_recent_drop(mesh->surfaces[p_surface]);
	RD::get_singleton()->buffer_update(mesh->surfaces[p_surface]->attribute_buffer, p_offset, data_size, r);

	// Invalidate RT cache for this surface (attributes include UVs).
	_surface_rt_invalidate(mesh->surfaces[p_surface]);
	mesh->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_MESH_VERTICES);
}

void MeshStorage::mesh_surface_update_skin_region(RID p_mesh, int p_surface, int p_offset, const Vector<uint8_t> &p_data) {
	ERR_FAIL_COND(p_data.is_empty());
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL(mesh);
	ERR_FAIL_UNSIGNED_INDEX((uint32_t)p_surface, mesh->surface_count);
	ERR_FAIL_COND(!_levels_leave(mesh, p_surface)); // The offset is one in the whole buffer.
	_buffers_use(mesh->surfaces[p_surface]);
	_buffers_free_host(mesh->surfaces[p_surface]); // Edited in place: the host bytes no longer match, so it keeps its buffers.
	ERR_FAIL_COND(mesh->surfaces[p_surface]->skin_buffer.is_null());

	uint64_t data_size = p_data.size();
	const uint8_t *r = p_data.ptr();

	_recent_drop(mesh->surfaces[p_surface]);
	RD::get_singleton()->buffer_update(mesh->surfaces[p_surface]->skin_buffer, p_offset, data_size, r);

	// Invalidate RT cache for this surface (skinned meshes need BLAS rebuild).
	_surface_rt_invalidate(mesh->surfaces[p_surface]);
	mesh->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_MESH_VERTICES);
}

void RendererRD::MeshStorage::mesh_surface_update_index_region(RID p_mesh, int p_surface, int p_offset, const Vector<uint8_t> &p_data) {
	ERR_FAIL_COND(p_data.is_empty());
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL(mesh);
	ERR_FAIL_UNSIGNED_INDEX((uint32_t)p_surface, mesh->surface_count);
	ERR_FAIL_COND(!_levels_leave(mesh, p_surface)); // The offset is one in the whole buffer.
	_buffers_use(mesh->surfaces[p_surface]);
	_buffers_free_host(mesh->surfaces[p_surface]); // Edited in place: the host bytes no longer match, so it keeps its buffers.
	ERR_FAIL_COND(mesh->surfaces[p_surface]->index_buffer.is_null());

	uint64_t data_size = p_data.size();
	const uint8_t *r = p_data.ptr();

	_recent_drop(mesh->surfaces[p_surface]);
	mesh->surfaces[p_surface]->joined_index_edited = true;
	RD::get_singleton()->buffer_update(mesh->surfaces[p_surface]->index_buffer, p_offset, data_size, r);
	_meshlets_drop(mesh->surfaces[p_surface]); // The bounds and meshlets no longer match; the surface keeps the vertex path.
	_surface_free_clusters(*mesh->surfaces[p_surface]); // Nor do the clusters: the surface draws whole from now on.
	mesh->surfaces[p_surface]->meshlets_off = true;

	// Invalidate RT cache for this surface.
	_surface_rt_invalidate(mesh->surfaces[p_surface]);
}

void MeshStorage::mesh_surface_set_index_count(RID p_mesh, int p_surface, int p_count) {
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL(mesh);
	ERR_FAIL_UNSIGNED_INDEX((uint32_t)p_surface, mesh->surface_count);
	Mesh::Surface *s = mesh->surfaces[p_surface];
	_buffers_use(s);
	_buffers_free_host(s); // The host copy's index array is made for the whole buffer, so it keeps its buffers.
	ERR_FAIL_COND_MSG(s->index_buffer.is_null() || s->lod_count > 0, "Only a surface with indices and without levels of detail can draw a part of them.");
	const bool index_16 = s->vertex_count <= 65536 && s->vertex_count > 0;
	ERR_FAIL_COND_MSG(p_count < 1 || uint32_t(p_count) > s->index_buffer_size / (index_16 ? 2 : 4), "The index count is outside the surface's index buffer.");
	if (uint32_t(p_count) == s->index_count) {
		return;
	}
	RD::get_singleton()->free_rid(s->index_array);
	s->index_count = p_count;
	s->index_array = RD::get_singleton()->index_array_create(s->index_buffer, 0, s->index_count);
	_meshlets_drop(s); // Both were made from all the indices, as in mesh_surface_update_index_region().
	_surface_free_clusters(*s);
	_surface_rt_invalidate(s);
}

RID MeshStorage::mesh_surface_get_vertex_buffer_rd_rid(RID p_mesh, int p_surface) const {
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL_V(mesh, RID());
	ERR_FAIL_UNSIGNED_INDEX_V((uint32_t)p_surface, mesh->surface_count, RID());
	ERR_FAIL_COND_V(!const_cast<MeshStorage *>(this)->_levels_leave(mesh, p_surface), RID());
	const_cast<MeshStorage *>(this)->_buffers_use(mesh->surfaces[p_surface]);
	const_cast<MeshStorage *>(this)->_buffers_free_host(mesh->surfaces[p_surface]); // A script keeps the RID: never released.
	return mesh->surfaces[p_surface]->vertex_buffer;
}

RID MeshStorage::mesh_surface_get_attribute_buffer_rd_rid(RID p_mesh, int p_surface) const {
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL_V(mesh, RID());
	ERR_FAIL_UNSIGNED_INDEX_V((uint32_t)p_surface, mesh->surface_count, RID());
	ERR_FAIL_COND_V(!const_cast<MeshStorage *>(this)->_levels_leave(mesh, p_surface), RID());
	const_cast<MeshStorage *>(this)->_buffers_use(mesh->surfaces[p_surface]);
	const_cast<MeshStorage *>(this)->_buffers_free_host(mesh->surfaces[p_surface]); // A script keeps the RID: never released.
	return mesh->surfaces[p_surface]->attribute_buffer;
}

RID MeshStorage::mesh_surface_get_skin_buffer_rd_rid(RID p_mesh, int p_surface) const {
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL_V(mesh, RID());
	ERR_FAIL_UNSIGNED_INDEX_V((uint32_t)p_surface, mesh->surface_count, RID());
	return mesh->surfaces[p_surface]->skin_buffer;
}

RID MeshStorage::mesh_surface_get_index_buffer_rd_rid(RID p_mesh, int p_surface) const {
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL_V(mesh, RID());
	ERR_FAIL_UNSIGNED_INDEX_V((uint32_t)p_surface, mesh->surface_count, RID());
	ERR_FAIL_COND_V(!const_cast<MeshStorage *>(this)->_levels_leave(mesh, p_surface), RID());
	const_cast<MeshStorage *>(this)->_buffers_use(mesh->surfaces[p_surface]);
	const_cast<MeshStorage *>(this)->_buffers_free_host(mesh->surfaces[p_surface]); // A script keeps the RID: never released.
	mesh->surfaces[p_surface]->joined_index_edited = true; // It can be written from now on.
	return mesh->surfaces[p_surface]->index_buffer;
}

void MeshStorage::mesh_surface_set_material(RID p_mesh, int p_surface, RID p_material) {
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL(mesh);
	ERR_FAIL_UNSIGNED_INDEX((uint32_t)p_surface, mesh->surface_count);
	mesh->surfaces[p_surface]->material = p_material;

	mesh->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_MATERIAL);
	mesh->material_cache.clear();
}

RID MeshStorage::mesh_surface_get_material(RID p_mesh, int p_surface) const {
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL_V(mesh, RID());
	ERR_FAIL_UNSIGNED_INDEX_V((uint32_t)p_surface, mesh->surface_count, RID());

	return mesh->surfaces[p_surface]->material;
}

// When using an uncompressed buffer with normals, but without tangents, we have to trim the padding.
static void _trim_vertex_padding(RenderingServerTypes::SurfaceData &r_data) {
	if (!(r_data.format & RSE::ARRAY_FLAG_COMPRESS_ATTRIBUTES) && (r_data.format & RSE::ARRAY_FORMAT_NORMAL) && !(r_data.format & RSE::ARRAY_FORMAT_TANGENT)) {
		r_data.vertex_data.resize(r_data.vertex_data.size() - sizeof(uint16_t) * 2);
	}
}

void MeshStorage::_recent_add(const Mesh::Surface *p_surface, const RenderingServerTypes::SurfaceData &p_data) {
	uint64_t bytes = p_data.vertex_data.size() + p_data.attribute_data.size() + p_data.skin_data.size() + p_data.index_data.size() + p_data.blend_shape_data.size();
	for (const RenderingServerTypes::SurfaceData::LOD &lod : p_data.lods) {
		bytes += lod.index_data.size();
	}
	if (bytes > RECENT_BYTES) {
		return;
	}
	MutexLock lock(recent_mutex);
	_recent_expire_locked(); // Here too: with no 3D view nothing calls it each frame.
	while (recent_bytes + bytes > RECENT_BYTES) {
		recent_bytes -= recent_surfaces[0].bytes;
		recent_surfaces.remove_at(0);
	}
	RecentSurface r;
	r.surface = p_surface;
	r.data = p_data;
	r.bytes = bytes;
	r.frame = RSG::rasterizer->get_frame_number();
	recent_surfaces.push_back(r);
	recent_bytes += bytes;
}

bool MeshStorage::_recent_get(const Mesh::Surface *p_surface, RenderingServerTypes::SurfaceData &r_data) const {
	MutexLock lock(recent_mutex);
	for (const RecentSurface &r : recent_surfaces) {
		if (r.surface == p_surface) {
			r_data = r.data;
			return true;
		}
	}
	return false;
}

void MeshStorage::_recent_drop(const Mesh::Surface *p_surface) {
	MutexLock lock(recent_mutex);
	for (uint32_t i = 0; i < recent_surfaces.size(); i++) {
		if (recent_surfaces[i].surface == p_surface) {
			recent_bytes -= recent_surfaces[i].bytes;
			recent_surfaces.remove_at(i);
			return;
		}
	}
}

void MeshStorage::_recent_expire_locked() {
	const uint64_t frame = RSG::rasterizer->get_frame_number();
	while (!recent_surfaces.is_empty() && recent_surfaces[0].frame + RECENT_FRAMES < frame) {
		recent_bytes -= recent_surfaces[0].bytes;
		recent_surfaces.remove_at(0);
	}
}

void MeshStorage::_recent_expire() {
	{
		MutexLock lock(recent_mutex);
		_recent_expire_locked();
	}
	static const bool print_stats = OS::get_singleton()->has_environment("BERLENGA_FRAME_CPU_STATS");
	const int recent = read_stats_recent.get();
	const int waited = read_stats_waited.get();
	if (print_stats && (recent > 0 || waited > 0)) {
		print_line(vformat("MESH_READS frame=%d from_recent=%d waited=%d", RSG::rasterizer->get_frame_number(), recent, waited));
		read_stats_recent.sub(recent);
		read_stats_waited.sub(waited);
	}
}

RenderingServerTypes::SurfaceData MeshStorage::mesh_get_surface(RID p_mesh, int p_surface) const {
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL_V(mesh, RenderingServerTypes::SurfaceData());
	ERR_FAIL_UNSIGNED_INDEX_V((uint32_t)p_surface, mesh->surface_count, RenderingServerTypes::SurfaceData());

	Mesh::Surface &s = *mesh->surfaces[p_surface];

	RenderingServerTypes::SurfaceData sd;
	sd.format = s.format;
	if (s.levels) {
		ERR_FAIL_COND_V(!_levels_source(&s, sd), RenderingServerTypes::SurfaceData());
		return sd;
	}
	if (s.buffers_released) {
		const_cast<MeshStorage *>(this)->_buffers_restore(&s); // Read back what the host copy makes again (rare: editor, tools).
	}
	// Every buffer for one wait: a plant generator or a cut mesh reads hundreds of surfaces in a row.
	LocalVector<RID> buffers;
	LocalVector<Vector<uint8_t> *> targets;
	RenderingServerTypes::SurfaceData recent_data; // its arrays are shared with the list's
	const RenderingServerTypes::SurfaceData *recent = _recent_get(&s, recent_data) ? &recent_data : nullptr;
	const auto read = [&](const RID &p_buffer, Vector<uint8_t> &r_target, const Vector<uint8_t> *p_recent) {
		if (p_recent != nullptr) {
			r_target = *p_recent;
		} else if (p_buffer.is_valid()) {
			buffers.push_back(p_buffer);
			targets.push_back(&r_target);
		}
	};
	read(s.vertex_buffer, sd.vertex_data, recent != nullptr ? &recent->vertex_data : nullptr);
	read(s.attribute_buffer, sd.attribute_data, recent != nullptr ? &recent->attribute_data : nullptr);
	read(s.skin_buffer, sd.skin_data, recent != nullptr ? &recent->skin_data : nullptr);
	sd.vertex_count = s.vertex_count;
	sd.index_count = s.index_count;
	sd.primitive = s.primitive;
	if (sd.index_count) {
		read(s.index_buffer, sd.index_data, recent != nullptr ? &recent->index_data : nullptr);
	}
	sd.aabb = s.aabb;
	sd.uv_scale = s.uv_scale;
	sd.lods.resize(s.lod_count);
	for (uint32_t i = 0; i < s.lod_count; i++) {
		RenderingServerTypes::SurfaceData::LOD &lod = sd.lods.write[i];
		lod.edge_length = s.lods[i].edge_length;
		read(s.lods[i].index_buffer, lod.index_data, recent != nullptr ? &recent->lods[i].index_data : nullptr);
	}
	sd.bone_aabbs = s.bone_aabbs;
	sd.mesh_to_skeleton_xform = s.mesh_to_skeleton_xform;
	read(s.blend_shape_buffer, sd.blend_shape_data, recent != nullptr ? &recent->blend_shape_data : nullptr);

	if (recent != nullptr) {
		read_stats_recent.increment();
		return sd;
	}
	read_stats_waited.increment();

	LocalVector<Vector<uint8_t>> data;
	RD::get_singleton()->buffers_get_data(buffers, data);
	for (uint32_t i = 0; i < data.size(); i++) {
		*targets[i] = data[i];
	}
	if (!sd.vertex_data.is_empty()) {
		_trim_vertex_padding(sd);
	}

	return sd;
}

uint32_t MeshStorage::mesh_surface_read_async(RID p_mesh, int p_surface, RenderingServerTypes::SurfaceData &r_data, const Callable &p_callback) const {
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL_V(mesh, 0);
	ERR_FAIL_UNSIGNED_INDEX_V((uint32_t)p_surface, mesh->surface_count, 0);
	const Mesh::Surface &s = *mesh->surfaces[p_surface];
	if (s.buffers_released || s.levels || !s.vertex_buffer.is_valid()) {
		return 0;
	}
	r_data = RenderingServerTypes::SurfaceData();
	r_data.format = s.format;
	r_data.primitive = s.primitive;
	r_data.vertex_count = s.vertex_count;
	r_data.index_count = s.index_count;
	r_data.aabb = s.aabb;
	r_data.uv_scale = s.uv_scale;
	r_data.bone_aabbs = s.bone_aabbs;
	r_data.mesh_to_skeleton_xform = s.mesh_to_skeleton_xform;

	const RID buffers[] = { s.vertex_buffer, s.attribute_buffer, s.skin_buffer, s.index_count ? s.index_buffer : RID() };
	uint32_t parts = 0;
	for (uint32_t part = 0; part < 4; part++) {
		if (!buffers[part].is_valid()) {
			continue;
		}
		if (RD::get_singleton()->buffer_get_data_async(buffers[part], p_callback.bind(part)) != OK) {
			return 0;
		}
		parts |= 1u << part;
	}
	return parts;
}

void MeshStorage::mesh_surface_read_part(RenderingServerTypes::SurfaceData &r_data, SurfaceReadPart p_part, const PackedByteArray &p_bytes) {
	switch (p_part) {
		case SURFACE_READ_VERTEX: {
			r_data.vertex_data = p_bytes;
			_trim_vertex_padding(r_data);
		} break;
		case SURFACE_READ_ATTRIBUTE: {
			r_data.attribute_data = p_bytes;
		} break;
		case SURFACE_READ_SKIN: {
			r_data.skin_data = p_bytes;
		} break;
		case SURFACE_READ_INDEX: {
			r_data.index_data = p_bytes;
		} break;
	}
}

int MeshStorage::mesh_get_surface_count(RID p_mesh) const {
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL_V(mesh, 0);
	return mesh->surface_count;
}

void MeshStorage::mesh_set_custom_aabb(RID p_mesh, const AABB &p_aabb) {
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL(mesh);
	mesh->custom_aabb = p_aabb;

	mesh->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_AABB);
}

void MeshStorage::mesh_set_no_clusters(RID p_mesh) {
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL(mesh);
	mesh->clusters_off = true;
}

void MeshStorage::group_rt_bone_parts(const uint8_t *p_skin, uint32_t p_skin_stride, bool p_eight_weights, const uint8_t *p_indices, uint32_t p_index_count, bool p_index_16, Vector<uint8_t> &r_indices, LocalVector<Vector3i> &r_parts) {
	r_parts.clear();
	r_indices.clear();
	const uint32_t weights = p_eight_weights ? 8 : 4;
	const uint32_t triangles = p_index_count / 3;
	if (triangles == 0 || p_skin_stride < weights * 4) {
		return;
	}
	auto index = [&](uint32_t p_i) -> uint32_t {
		return p_index_16 ? uint32_t(reinterpret_cast<const uint16_t *>(p_indices)[p_i]) : reinterpret_cast<const uint32_t *>(p_indices)[p_i];
	};
	// Bones then weights per vertex, uint16 each (weights unorm), as RenderingServer packs the skin array.
	LocalVector<uint32_t> bone_of;
	bone_of.resize(triangles);
	uint32_t max_bone = 0;
	for (uint32_t t = 0; t < triangles; t++) {
		uint32_t bones[24];
		uint32_t sums[24];
		uint32_t n = 0;
		for (uint32_t c = 0; c < 3; c++) {
			const uint16_t *v = reinterpret_cast<const uint16_t *>(p_skin + size_t(index(t * 3 + c)) * p_skin_stride);
			for (uint32_t k = 0; k < weights; k++) {
				const uint32_t w = v[weights + k];
				if (w == 0) {
					continue;
				}
				uint32_t j = 0;
				while (j < n && bones[j] != v[k]) {
					j++;
				}
				if (j == n) {
					bones[n] = v[k];
					sums[n++] = 0;
				}
				sums[j] += w;
			}
		}
		uint32_t best = 0;
		for (uint32_t j = 1; j < n; j++) {
			// The heavier bone, the lower index on a tie (the parent side of a joint blend), so the split is stable.
			if (sums[j] > sums[best] || (sums[j] == sums[best] && bones[j] < bones[best])) {
				best = j;
			}
		}
		bone_of[t] = n > 0 ? bones[best] : 0;
		max_bone = MAX(max_bone, bone_of[t]);
	}
	// A counting sort by bone keeps each part's triangles in their original order.
	LocalVector<uint32_t> start;
	start.resize(max_bone + 2);
	for (uint32_t &v : start) {
		v = 0;
	}
	for (uint32_t t = 0; t < triangles; t++) {
		start[bone_of[t] + 1]++;
	}
	for (uint32_t b = 0; b <= max_bone; b++) {
		if (start[b + 1] > 0) {
			r_parts.push_back(Vector3i(int(b), int(start[b] * 3), int(start[b + 1] * 3)));
		}
		start[b + 1] += start[b];
	}
	const uint32_t index_size = p_index_16 ? 2 : 4;
	r_indices.resize(triangles * 3 * index_size);
	uint8_t *w = r_indices.ptrw();
	LocalVector<uint32_t> cursor;
	cursor.resize(start.size());
	for (uint32_t b = 0; b < start.size(); b++) {
		cursor[b] = start[b];
	}
	for (uint32_t t = 0; t < triangles; t++) {
		const uint32_t to = cursor[bone_of[t]]++;
		memcpy(w + size_t(to) * 3 * index_size, p_indices + size_t(t) * 3 * index_size, 3 * index_size);
	}
}

void MeshStorage::mesh_set_rt_bone_parts(RID p_mesh, bool p_enable) {
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL(mesh);
	if (mesh->rt_bone_parts == p_enable) {
		return;
	}
	mesh->rt_bone_parts = p_enable;
	RD *rd = RD::get_singleton();
	for (uint32_t i = 0; i < mesh->surface_count; i++) {
		Mesh::Surface *s = mesh->surfaces[i];
		if (s->rt_bone_part_index_buffer.is_valid()) {
			rd->free_rid(s->rt_bone_part_index_buffer);
			s->rt_bone_part_index_buffer = RID();
		}
		s->rt_bone_parts.clear();
		if (!p_enable || !s->skin_buffer.is_valid() || !s->index_buffer.is_valid() || s->vertex_count == 0 || s->primitive != RSE::PRIMITIVE_TRIANGLES) {
			continue;
		}
		// Once per mesh, at set-up: read the skin and indices back (the storage keeps no CPU copy).
		const Vector<uint8_t> skin = rd->buffer_get_data(s->skin_buffer);
		const Vector<uint8_t> indices = rd->buffer_get_data(s->index_buffer);
		const bool index_16 = s->vertex_count <= 65536;
		Vector<uint8_t> parted;
		group_rt_bone_parts(skin.ptr(), skin.size() / s->vertex_count, s->format & RSE::ARRAY_FLAG_USE_8_BONE_WEIGHTS, indices.ptr(), s->index_count, index_16, parted, s->rt_bone_parts);
		if (s->rt_bone_parts.is_empty()) {
			continue;
		}
		BitField<RD::BufferCreationBits> flags = 0;
		if (rd->has_feature(RD::SUPPORTS_RAYTRACING_PIPELINE) || rd->has_feature(RD::SUPPORTS_RAY_QUERY)) {
			flags.set_flag(RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT);
			flags.set_flag(RD::BUFFER_CREATION_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT);
			flags.set_flag(RD::BUFFER_CREATION_AS_STORAGE_BIT);
		}
		s->rt_bone_part_index_buffer = rd->index_buffer_create(s->index_count, index_16 ? RD::INDEX_BUFFER_FORMAT_UINT16 : RD::INDEX_BUFFER_FORMAT_UINT32, parted, false, flags);
	}
	mesh->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_MESH);
}

void MeshStorage::mesh_set_cluster_lod(RID p_mesh, bool p_enable) {
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL(mesh);
	mesh->cluster_lod_off = !p_enable;
	mesh->cluster_lod_asked = p_enable;
	for (uint32_t i = 0; i < mesh->surface_count; i++) {
		mesh->surfaces[i]->cluster_lod_asked = p_enable;
	}
	if (p_enable) {
		return; // Surfaces added from now on; those built without one keep their discrete levels.
	}
	// Surfaces already given a hierarchy (or waiting for one) drop it and draw by their discrete LODs, each cut into plain
	// clusters for culling: the same triangles, less those in clusters no view sees.
	for (uint32_t i = 0; i < mesh->surface_count; i++) {
		Mesh::Surface *s = mesh->surfaces[i];
		if (s->levels) {
			if (s->cluster_dag || s->cluster_build) {
				_levels_detach_packs(s);
				_levels_start_clusters(mesh, s);
			}
			continue;
		}
		if (!s->cluster_dag && !s->cluster_build) {
			continue;
		}
		// A build still queued gives its arrays if it holds them; else, or when a worker has it and may be dropping them,
		// the surface is read back.
		bool hierarchy = s->cluster_dag;
		const ClusterBuild *queued = nullptr;
		if (!hierarchy) {
			for (const ClusterBuild *build : cluster_build_queue) {
				if (build->id == s->cluster_build && build->lod) {
					queued = build->arrays == ClusterBuild::ARRAYS_HELD ? build : nullptr;
					hierarchy = true;
				}
			}
			for (const ClusterBuild *build : cluster_builds) {
				hierarchy = hierarchy || (build->id == s->cluster_build && build->lod);
			}
		}
		if (!hierarchy) {
			continue; // Plain clusters already on their way (or being read back for).
		}
		const bool from_queue = queued != nullptr;
		const RenderingServerTypes::SurfaceData data = from_queue ? queued->data : RenderingServerTypes::SurfaceData();
		_surface_free_clusters(*s, true);
		// The path tracer may hold levels of it, over index buffers that just went.
		_surface_rt_invalidate(s);
		if (from_queue) {
			_surface_start_cluster_build(mesh, s, p_mesh, i, data, false, true);
		} else {
			_foliage_readback_start(mesh, p_mesh, i, false);
		}
	}
}

void MeshStorage::mesh_set_cluster_foliage(RID p_mesh, bool p_enable) {
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL(mesh);
	if (mesh->cluster_foliage == p_enable) {
		return;
	}
	mesh->cluster_foliage = p_enable;
	static const int cluster_min = GLOBAL_GET("rendering/gpu_driven/cluster_culling_min_triangles");
	for (uint32_t i = 0; i < mesh->surface_count; i++) {
		Mesh::Surface *s = mesh->surfaces[i];
		// Whatever pages hierarchy the surface had (or waits for) goes; a foliage one is built in its place, or the
		// resident hierarchy's returns with the surface's next build.
		if (s->cluster_pages) {
			memdelete(s->cluster_pages);
			s->cluster_pages = nullptr;
			_surface_drop_streaming(*s);
			// The path tracer may hold levels traced from those pages.
			_surface_rt_invalidate(s);
		}
		for (ClusterBuild *build : cluster_builds) {
			if (s->cluster_pages_build && build->id == s->cluster_pages_build) {
				build->cancelled.set();
			}
		}
		s->cluster_pages_build = 0;
		if (p_enable && stream_geometry && s->primitive == RSE::PRIMITIVE_TRIANGLES && s->index_count / 3 >= uint32_t(MAX(cluster_min, 1))) {
			// Its arrays left the host when it was added: read them back without stalling the frame (mesh_get_surface()
			// waits for every frame in flight), as plants are flagged while cells stream in.
			_foliage_readback_start(mesh, p_mesh, i);
		}
	}
}

void MeshStorage::mesh_surface_set_lod_drop_distances(RID p_mesh, int p_surface, const Vector<Vector3> &p_levels) {
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL(mesh);
	ERR_FAIL_UNSIGNED_INDEX((uint32_t)p_surface, mesh->surface_count);
	Mesh::Surface *s = mesh->surfaces[p_surface];
	for (uint32_t i = 0; i < s->lod_count; i++) {
		Mesh::Surface::LOD &lod = s->lods[i];
		lod.drop_distance = 0.0f;
		lod.drop_error = 0.0f;
		for (const Vector3 &level : p_levels) {
			if (lod.edge_length > 0.0f && Math::abs(float(level.x) - lod.edge_length) <= lod.edge_length * 1e-5f) {
				lod.drop_distance = MAX(float(level.y), 0.0f);
				lod.drop_error = MAX(float(level.z), 0.0f);
				break;
			}
		}
	}
}

void MeshStorage::mesh_set_motion_bounds(RID p_mesh, const AABB &p_near_aabb, float p_near_distance, float p_displacement, const Vector2 &p_lift) {
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL(mesh);
	mesh->motion_bounds.near_aabb = p_near_aabb;
	mesh->motion_bounds.near_distance = p_near_distance;
	mesh->motion_bounds.displacement = p_displacement;
	mesh->motion_bounds.lift = p_lift;
}

void MeshStorage::mesh_set_part_lean(RID p_mesh, float p_max_angle, float p_card_length) {
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL(mesh);
	mesh->motion_bounds.lean_max = CLAMP(p_max_angle, 0.0f, float(Math::PI));
	mesh->motion_bounds.lean_card = MAX(p_card_length, 0.0f);
}

void MeshStorage::mesh_set_lod_aabb(RID p_mesh, const AABB &p_aabb) {
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL(mesh);
	mesh->lod_aabb = p_aabb;
}

const MeshStorage::MotionBounds *MeshStorage::mesh_get_motion_bounds(RID p_mesh) const {
	const Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	return mesh && mesh->motion_bounds.displacement >= 0.0f && mesh->custom_aabb != AABB() ? &mesh->motion_bounds : nullptr;
}

const MeshStorage::MotionBounds *MeshStorage::mesh_get_part_motion_bounds(RID p_mesh) const {
	const Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	return mesh && mesh->motion_bounds.displacement >= 0.0f ? &mesh->motion_bounds : nullptr;
}

uint32_t MeshStorage::multimesh_get_custom_vec4(RID p_multimesh) const {
	const MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	return multimesh && multimesh->uses_custom_data ? multimesh->custom_data_offset_cache / 4 : 0xFFFFFFFF;
}

float MeshStorage::multimesh_get_part_displacement(RID p_multimesh) const {
	const MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	const MotionBounds *declared = multimesh ? mesh_get_part_motion_bounds(multimesh->mesh) : nullptr;
	return declared && declared->lean_max <= 0.0f ? declared->displacement * multimesh->record_scale : -1.0f;
}

void MeshStorage::mesh_set_cluster_foliage_cards(RID p_mesh, float p_reach, float p_min_rank) {
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL(mesh);
	ClusterCards cards;
	cards.reach = MAX(p_reach, 0.0f);
	cards.min_rank = cards.reach > 0.0f ? CLAMP(p_min_rank, 0.0f, 1.0f) : 0.0f;
	if (cards.reach == mesh->cluster_cards.reach && cards.min_rank == mesh->cluster_cards.min_rank) {
		return;
	}
	mesh->cluster_cards = cards;
	if (mesh->cluster_foliage) {
		// Built again with the cards (their pages file name holds them).
		mesh_set_cluster_foliage(p_mesh, false);
		mesh_set_cluster_foliage(p_mesh, true);
	}
}

// An uncompressed buffer with normals but no tangents carries padding (as mesh_get_surface() trims).
void MeshStorage::_surface_read_trim(uint64_t p_format, Vector<uint8_t> &r_vertex_data) {
	if (!(p_format & RSE::ARRAY_FLAG_COMPRESS_ATTRIBUTES) && (p_format & RSE::ARRAY_FORMAT_NORMAL) && !(p_format & RSE::ARRAY_FORMAT_TANGENT)) {
		r_vertex_data.resize(r_vertex_data.size() - sizeof(uint16_t) * 2);
	}
}

void MeshStorage::_foliage_readback_start(Mesh *p_mesh, RID p_mesh_rid, uint32_t p_surface, bool p_pages_only) {
	if (p_pages_only && cluster_builds_draw_only) {
		return; // No pages in this renderer.
	}
	Mesh::Surface &s = *p_mesh->surfaces[p_surface];
	if (s.buffer_host) {
		// Mesh buffer residency keeps the bytes as uploaded on the host (and the GPU buffers may be released): no
		// download needed.
		RenderingServerTypes::SurfaceData data;
		data.format = s.format;
		data.vertex_count = s.vertex_count;
		data.index_count = s.index_count;
		data.primitive = s.primitive;
		data.aabb = s.aabb;
		data.uv_scale = s.uv_scale;
		data.vertex_data = s.buffer_host->vertex;
		_surface_read_trim(s.format, data.vertex_data);
		data.attribute_data = s.buffer_host->attribute;
		data.index_data = s.buffer_host->index;
		if (!p_pages_only) {
			for (uint32_t l = 0; l < s.lod_count; l++) {
				RenderingServerTypes::SurfaceData::LOD lod;
				lod.edge_length = s.lods[l].edge_length;
				lod.index_data = s.buffer_host->lods[l];
				data.lods.push_back(lod);
			}
		}
		_surface_start_cluster_build(p_mesh, &s, p_mesh_rid, p_surface, data, p_pages_only, !p_pages_only);
		return;
	}
	const uint64_t id = cluster_build_next++;
	uint64_t &waits_for = p_pages_only ? s.cluster_pages_build : s.cluster_build;
	waits_for = id;
	FoliageReadback &r = foliage_readbacks.insert(id, FoliageReadback())->value;
	r.pages_only = p_pages_only;
	r.mesh = p_mesh_rid;
	r.surface = p_surface;
	r.data.format = s.format;
	r.data.vertex_count = s.vertex_count;
	r.data.index_count = s.index_count;
	r.data.primitive = s.primitive;
	r.data.aabb = s.aabb;
	r.data.uv_scale = s.uv_scale;
	// Parts: vertices, attributes (pages only), indices, then the levels' indices (plain clusters are cut per level).
	LocalVector<RID> buffers;
	buffers.push_back(s.vertex_buffer);
	buffers.push_back(p_pages_only ? s.attribute_buffer : RID());
	buffers.push_back(s.index_count ? s.index_buffer : RID());
	if (!p_pages_only) {
		for (uint32_t l = 0; l < s.lod_count; l++) {
			RenderingServerTypes::SurfaceData::LOD lod;
			lod.edge_length = s.lods[l].edge_length;
			r.data.lods.push_back(lod);
			buffers.push_back(s.lods[l].index_buffer);
		}
	}
	// Counted before the first is asked for, as in _cluster_build_read().
	for (const RID &buffer : buffers) {
		r.pending += buffer.is_valid() ? 1 : 0;
	}
	if (r.pending == 0) {
		foliage_readbacks.erase(id);
		waits_for = 0;
		return;
	}
	for (int part = 0; part < int(buffers.size()); part++) {
		if (buffers[part].is_null()) {
			continue;
		}
		if (RD::get_singleton()->buffer_get_data_async(buffers[part], callable_mp_static(&MeshStorage::_foliage_readback_landed).bind(id, part)) != OK) {
			// Nothing will land for it: no foliage hierarchy (pages keep none for this surface).
			ERR_PRINT("Clusters: reading the surface back failed; it draws without them.");
			waits_for = 0;
			foliage_readbacks.erase(id); // Parts still under way find nobody.
			return;
		}
	}
}

void MeshStorage::_foliage_readback_landed(const Vector<uint8_t> &p_data, uint64_t p_id, int p_part) {
	MeshStorage *self = singleton;
	FoliageReadback *r = self ? self->foliage_readbacks.getptr(p_id) : nullptr;
	if (!r) {
		return;
	}
	if (p_part == 0) {
		r->data.vertex_data = p_data;
		_surface_read_trim(r->data.format, r->data.vertex_data);
	} else if (p_part == 1) {
		r->data.attribute_data = p_data;
	} else if (p_part == 2) {
		r->data.index_data = p_data;
	} else {
		r->data.lods.write[p_part - 3].index_data = p_data;
	}
	if (--r->pending > 0) {
		return;
	}
	const FoliageReadback done = *r;
	self->foliage_readbacks.erase(p_id);
	// The surface may have gone, or been switched again, while the downloads ran.
	Mesh *mesh = self->mesh_owner.get_or_null(done.mesh);
	if (!mesh || done.surface >= mesh->surface_count) {
		return;
	}
	Mesh::Surface *s = mesh->surfaces[done.surface];
	if (done.pages_only ? (s->cluster_pages_build != p_id || !mesh->cluster_foliage) : s->cluster_build != p_id) {
		return;
	}
	self->_surface_start_cluster_build(mesh, s, done.mesh, done.surface, done.data, done.pages_only, !done.pages_only); // Plain clusters even if the hierarchy is asked for again by now: that is for surfaces added later.
}

AABB MeshStorage::mesh_get_custom_aabb(RID p_mesh) const {
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL_V(mesh, AABB());
	return mesh->custom_aabb;
}

AABB MeshStorage::mesh_get_rest_aabb(RID p_mesh) const {
	const Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL_V(mesh, AABB());
	return mesh->aabb;
}

// The box a record's level of detail is measured to: the vertices' own, not a custom AABB's. A level's error is of the
// shape at rest, while a custom AABB holds the farthest any effect may move a vertex: measured to that, a grass within
// some 25 m counted as at the camera and drew in full (docs/ideas/gpu-driven-plants.md). Nor the vertices that only far
// levels use, where the mesh says what its full form takes (mesh_set_lod_aabb()).
AABB MeshStorage::mesh_get_lod_aabb(RID p_mesh) const {
	const Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL_V(mesh, AABB());
	if (mesh->lod_aabb.size != Vector3()) {
		return mesh->lod_aabb;
	}
	return mesh->aabb.size == Vector3() ? mesh->custom_aabb : mesh->aabb; // No size: the shader places its vertices.
}

AABB MeshStorage::mesh_get_aabb(RID p_mesh, RID p_skeleton) {
	AABB box = _mesh_get_own_aabb(p_mesh, p_skeleton);
	const Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	if (mesh == nullptr) {
		return box;
	}
	// Its parts' boxes, each grown by the scale the thinning gives its records at the deepest level they draw at.
	for (const RID &part : mesh->parts) {
		if (multimesh_owner.owns(part)) {
			const AABB part_box = multimesh_get_thinned_aabb(part, mesh->parts_thin_step, -1);
			box = box == AABB() ? part_box : box.merge(part_box);
		}
	}
	return box;
}

void MeshStorage::mesh_set_parts_bounds(RID p_mesh, const Vector<RID> &p_multimeshes) {
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL(mesh);
	mesh->parts.clear();
	for (const RID &part : p_multimeshes) {
		mesh->parts.push_back(part);
	}
	mesh->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_AABB);
	mesh->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_MESH); // Its MultiMeshes' instance state may come from a part.
}

const LocalVector<RID> &MeshStorage::mesh_get_parts(RID p_mesh) const {
	static const LocalVector<RID> none;
	const Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	return mesh ? mesh->parts : none;
}

AABB MeshStorage::multimesh_get_thinned_aabb(RID p_multimesh, uint32_t p_step, int p_level) {
	const AABB box = _multimesh_get_aabb(p_multimesh);
	const MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	if (multimesh == nullptr || p_step == 0 || multimesh->instances == 0 || multimesh->reach <= 0.0f) {
		return box;
	}
	uint32_t level = MAX(p_level, 0);
	if (p_level < 0) {
		// The deepest level its mesh's surfaces have (a part draws at its own surface's level of detail), counted past
		// their shadow-only levels, which thin nothing (parts_thin_level()).
		const Mesh *part_mesh = mesh_owner.get_or_null(multimesh->mesh);
		for (uint32_t i = 0; part_mesh && i < part_mesh->surface_count; i++) {
			level = MAX(level, parts_thin_level(part_mesh->surfaces[i]->lod_count, mesh_surface_get_whole_lod_count(part_mesh->surfaces[i])));
		}
	}
	const uint32_t parts = multimesh->instances;
	const float scale = Math::sqrt(float(parts) / float(MAX(parts_thinned(parts, p_step, level), 1u)));
	// A record scaled by s about its origin reaches (s - 1) x its reach further.
	return box.grow((scale - 1.0f) * multimesh->reach);
}

void MeshStorage::mesh_set_parts_thinning(RID p_mesh, float p_keep_per_level) {
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL(mesh);
	// The nearest of the steps the shaders take (RenderForwardClustered::assembly_thin_parts()).
	static const float keep[4] = { 1.0f, 0.75f, 0.5f, 0.375f };
	uint32_t step = 0;
	for (uint32_t i = 1; i < 4; i++) {
		if (Math::abs(p_keep_per_level - keep[i]) < Math::abs(p_keep_per_level - keep[step])) {
			step = i;
		}
	}
	if (mesh->parts_thin_step != step) {
		mesh->parts_thin_step = step;
		mesh->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_AABB); // Thinned parts grow (mesh_get_aabb()).
	}
}

void MeshStorage::mesh_set_part_thinning_error(RID p_mesh, float p_error) {
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL(mesh);
	const float error = MAX(p_error, 0.0f);
	if (mesh->part_thinning_error == error) {
		return;
	}
	mesh->part_thinning_error = error;
	for (uint32_t i = 0; i < mesh->surface_count; i++) {
		mesh->surfaces[i]->part_thinning_error = error;
	}
	mesh->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_MESH); // Its records per level.
}

void MeshStorage::mesh_set_parts_ray_planes(RID p_mesh, RID p_planes, float p_error) {
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL(mesh);
	const float error = p_planes.is_valid() ? MAX(p_error, 0.0f) : 0.0f;
	if (mesh->ray_planes == p_planes && mesh->ray_planes_error == error) {
		return;
	}
	mesh->ray_planes = p_planes;
	mesh->ray_planes_error = error;
	mesh->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_MULTIMESH_DATA); // Path tracing picks parts by these.
}

RID MeshStorage::mesh_get_parts_ray_planes(RID p_mesh, float &r_error) const {
	const Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	r_error = mesh ? mesh->ray_planes_error : 0.0f;
	return mesh ? mesh->ray_planes : RID();
}

void MeshStorage::mesh_set_parts_ray_cards(RID p_mesh, RID p_cards, float p_error) {
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL(mesh);
	const float error = p_cards.is_valid() ? MAX(p_error, 0.0f) : 0.0f;
	if (mesh->ray_cards == p_cards && mesh->ray_cards_error == error) {
		return;
	}
	mesh->ray_cards = p_cards;
	mesh->ray_cards_error = error;
	mesh->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_MULTIMESH_DATA); // Path tracing picks parts by these.
}

RID MeshStorage::mesh_get_parts_ray_cards(RID p_mesh, float &r_error) const {
	const Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	r_error = mesh ? mesh->ray_cards_error : 0.0f;
	return mesh ? mesh->ray_cards : RID();
}

uint32_t MeshStorage::mesh_get_parts_thin_step(RID p_mesh) const {
	const Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	return mesh ? mesh->parts_thin_step : 0;
}

AABB MeshStorage::_mesh_get_own_aabb(RID p_mesh, RID p_skeleton) {
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL_V(mesh, AABB());

	if (mesh->custom_aabb != AABB()) {
		return mesh->custom_aabb;
	}

	Skeleton *skeleton = skeleton_owner.get_or_null(p_skeleton);

	// A mesh can be shared by multiple skeletons and we need to avoid using the AABB from a different skeleton.
	if (!skeleton || skeleton->size == 0 || (mesh->skeleton_aabb_version == skeleton->version && mesh->skeleton_aabb_rid == p_skeleton)) {
		return mesh->aabb;
	}

	AABB aabb;

	for (uint32_t i = 0; i < mesh->surface_count; i++) {
		AABB laabb;
		const Mesh::Surface &surface = *mesh->surfaces[i];
		if ((surface.format & RSE::ARRAY_FORMAT_BONES) && surface.bone_aabbs.size()) {
			int bs = surface.bone_aabbs.size();
			const AABB *skbones = surface.bone_aabbs.ptr();

			int sbs = skeleton->size;
			ERR_CONTINUE(bs > sbs);
			const float *baseptr = skeleton->data.ptr();

			bool found_bone_aabb = false;

			if (skeleton->use_2d) {
				for (int j = 0; j < bs; j++) {
					if (skbones[j].size == Vector3(-1, -1, -1)) {
						continue; //bone is unused
					}

					const float *dataptr = baseptr + j * 8;

					Transform3D mtx;

					mtx.basis.rows[0][0] = dataptr[0];
					mtx.basis.rows[0][1] = dataptr[1];
					mtx.origin.x = dataptr[3];

					mtx.basis.rows[1][0] = dataptr[4];
					mtx.basis.rows[1][1] = dataptr[5];
					mtx.origin.y = dataptr[7];

					// Transform bounds to skeleton's space before applying animation data.
					AABB baabb = surface.mesh_to_skeleton_xform.xform(skbones[j]);
					baabb = mtx.xform(baabb);

					if (!found_bone_aabb) {
						laabb = baabb;
						found_bone_aabb = true;
					} else {
						laabb.merge_with(baabb);
					}
				}
			} else {
				for (int j = 0; j < bs; j++) {
					if (skbones[j].size == Vector3(-1, -1, -1)) {
						continue; //bone is unused
					}

					const float *dataptr = baseptr + j * 12;

					Transform3D mtx;

					mtx.basis.rows[0][0] = dataptr[0];
					mtx.basis.rows[0][1] = dataptr[1];
					mtx.basis.rows[0][2] = dataptr[2];
					mtx.origin.x = dataptr[3];
					mtx.basis.rows[1][0] = dataptr[4];
					mtx.basis.rows[1][1] = dataptr[5];
					mtx.basis.rows[1][2] = dataptr[6];
					mtx.origin.y = dataptr[7];
					mtx.basis.rows[2][0] = dataptr[8];
					mtx.basis.rows[2][1] = dataptr[9];
					mtx.basis.rows[2][2] = dataptr[10];
					mtx.origin.z = dataptr[11];

					// Transform bounds to skeleton's space before applying animation data.
					AABB baabb = surface.mesh_to_skeleton_xform.xform(skbones[j]);
					baabb = mtx.xform(baabb);

					if (!found_bone_aabb) {
						laabb = baabb;
						found_bone_aabb = true;
					} else {
						laabb.merge_with(baabb);
					}
				}
			}

			if (found_bone_aabb) {
				// Transform skeleton bounds back to mesh's space if any animated AABB applied.
				laabb = surface.mesh_to_skeleton_xform.affine_inverse().xform(laabb);
			}

			if (laabb.size == Vector3()) {
				laabb = surface.aabb;
			}
		} else {
			laabb = surface.aabb;
		}

		if (i == 0) {
			aabb = laabb;
		} else {
			aabb.merge_with(laabb);
		}
	}

	mesh->aabb = aabb;

	mesh->skeleton_aabb_version = skeleton->version;
	mesh->skeleton_aabb_rid = p_skeleton;
	return aabb;
}

void MeshStorage::mesh_set_path(RID p_mesh, const String &p_path) {
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL(mesh);

	mesh->path = p_path;
	for (uint32_t i = 0; i < mesh->surface_count; i++) {
		_mesh_name_buffers(mesh, i);
	}
}

String MeshStorage::mesh_get_path(RID p_mesh) const {
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL_V(mesh, String());

	return mesh->path;
}

void MeshStorage::mesh_set_shadow_mesh(RID p_mesh, RID p_shadow_mesh) {
	ERR_FAIL_COND_MSG(p_mesh == p_shadow_mesh, "Cannot set a mesh as its own shadow mesh.");
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL(mesh);

	Mesh *shadow_mesh = mesh_owner.get_or_null(mesh->shadow_mesh);
	if (shadow_mesh) {
		shadow_mesh->shadow_owners.erase(mesh);
	}
	mesh->shadow_mesh = p_shadow_mesh;

	shadow_mesh = mesh_owner.get_or_null(mesh->shadow_mesh);

	if (shadow_mesh) {
		shadow_mesh->shadow_owners.insert(mesh);
	}

	mesh->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_MESH);
}

void MeshStorage::mesh_clear(RID p_mesh) {
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL(mesh);

	// Clear instance data before mesh data.
	for (MeshInstance *mi : mesh->instances) {
		_mesh_instance_clear(mi);
	}

	for (uint32_t i = 0; i < mesh->surface_count; i++) {
		_mesh_surface_clear(mesh, i);
	}
	if (mesh->surfaces) {
		memfree(mesh->surfaces);
	}

	mesh->surfaces = nullptr;
	mesh->surface_count = 0;
	mesh->material_cache.clear();
	mesh->has_bone_weights = false;
	mesh->has_moving_vertices = false;
	mesh->aabb = AABB();
	mesh->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_MESH);

	for (Mesh *E : mesh->shadow_owners) {
		Mesh *shadow_owner = E;
		shadow_owner->shadow_mesh = RID();
		shadow_owner->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_MESH);
	}
}

void MeshStorage::mesh_surface_remove(RID p_mesh, int p_surface) {
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL(mesh);
	ERR_FAIL_UNSIGNED_INDEX((uint32_t)p_surface, mesh->surface_count);

	// Clear instance data before mesh data.
	for (MeshInstance *mi : mesh->instances) {
		_mesh_instance_remove_surface(mi, p_surface);
	}

	_mesh_surface_clear(mesh, p_surface);

	if ((uint32_t)p_surface < mesh->surface_count - 1) {
		memmove(mesh->surfaces + p_surface, mesh->surfaces + p_surface + 1, sizeof(Mesh::Surface *) * (mesh->surface_count - (p_surface + 1)));
	}
	mesh->surfaces = (Mesh::Surface **)memrealloc(mesh->surfaces, sizeof(Mesh::Surface *) * (mesh->surface_count - 1));
	--mesh->surface_count;

	mesh->material_cache.clear();

	mesh->skeleton_aabb_version = 0;

	if (mesh->has_bone_weights) {
		mesh->has_bone_weights = false;
		for (uint32_t i = 0; i < mesh->surface_count; i++) {
			if (mesh->surfaces[i]->format & RSE::ARRAY_FORMAT_BONES) {
				mesh->has_bone_weights = true;
				break;
			}
		}
	}

	mesh->has_moving_vertices = false;
	for (uint32_t i = 0; i < mesh->surface_count; i++) {
		mesh->has_moving_vertices = mesh->has_moving_vertices || _surface_moves(mesh->surfaces[i]->format);
	}

	if (mesh->surface_count == 0) {
		mesh->aabb = AABB();
	} else {
		mesh->aabb = mesh->surfaces[0]->aabb;
		for (uint32_t i = 1; i < mesh->surface_count; i++) {
			mesh->aabb.merge_with(mesh->surfaces[i]->aabb);
		}
	}

	mesh->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_MESH);

	for (Mesh *E : mesh->shadow_owners) {
		Mesh *shadow_owner = E;
		shadow_owner->shadow_mesh = RID();
		shadow_owner->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_MESH);
	}
}

void MeshStorage::mesh_debug_usage(List<RenderingServerTypes::MeshInfo> *r_info) {
	for (const RID &mesh_rid : mesh_owner.get_owned_list()) {
		Mesh *mesh = mesh_owner.get_or_null(mesh_rid);
		if (!mesh) {
			continue;
		}
		RenderingServerTypes::MeshInfo mesh_info;
		mesh_info.mesh = mesh_rid;
		mesh_info.path = mesh->path;

		for (uint32_t surface_index = 0; surface_index < mesh->surface_count; surface_index++) {
			MeshStorage::Mesh::Surface *surface = mesh->surfaces[surface_index];

			mesh_info.vertex_buffer_size += surface->vertex_buffer_size;
			mesh_info.attribute_buffer_size += surface->attribute_buffer_size;
			mesh_info.skin_buffer_size += surface->skin_buffer_size;
			mesh_info.index_buffer_size += surface->index_buffer_size;
			mesh_info.blend_shape_buffer_size += surface->blend_shape_buffer_size;
			mesh_info.vertex_count += surface->vertex_count;

			for (uint32_t lod_index = 0; lod_index < surface->lod_count; lod_index++) {
				mesh_info.lod_index_buffers_size += surface->lods[lod_index].index_buffer_size;
			}
		}

		r_info->push_back(mesh_info);
	}
}

bool MeshStorage::mesh_needs_instance(RID p_mesh, bool p_has_skeleton) {
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL_V(mesh, false);

	return mesh->blend_shape_count > 0 || mesh->has_moving_vertices || (mesh->has_bone_weights && p_has_skeleton);
}

Dependency *MeshStorage::mesh_get_dependency(RID p_mesh) const {
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL_V(mesh, nullptr);

	return &mesh->dependency;
}

/* MESH INSTANCE */

RID MeshStorage::mesh_instance_create(RID p_base) {
	Mesh *mesh = mesh_owner.get_or_null(p_base);
	ERR_FAIL_NULL_V(mesh, RID());

	RID rid = mesh_instance_owner.make_rid();
	MeshInstance *mi = mesh_instance_owner.get_or_null(rid);

	mi->mesh = mesh;

	for (uint32_t i = 0; i < mesh->surface_count; i++) {
		_mesh_instance_add_surface(mi, mesh, i);
	}

	mi->I = mesh->instances.push_back(mi);

	mi->dirty = true;

	return rid;
}

void MeshStorage::mesh_instance_free(RID p_rid) {
	MeshInstance *mi = mesh_instance_owner.get_or_null(p_rid);
	_mesh_instance_clear(mi);
	mi->mesh->instances.erase(mi->I);
	mi->I = nullptr;

	mesh_instance_owner.free(p_rid);
}

void MeshStorage::mesh_instance_set_skeleton(RID p_mesh_instance, RID p_skeleton) {
	MeshInstance *mi = mesh_instance_owner.get_or_null(p_mesh_instance);
	if (mi->skeleton == p_skeleton) {
		return;
	}
	mi->skeleton = p_skeleton;
	mi->skeleton_version = 0;
	mi->dirty = true;
}

void MeshStorage::mesh_instance_set_blend_shape_weight(RID p_mesh_instance, int p_shape, float p_weight) {
	MeshInstance *mi = mesh_instance_owner.get_or_null(p_mesh_instance);
	ERR_FAIL_NULL(mi);
	ERR_FAIL_INDEX(p_shape, (int)mi->blend_weights.size());
	mi->blend_weights[p_shape] = p_weight;
	mi->weights_dirty = true;
	//will be eventually updated
}

void MeshStorage::_mesh_instance_clear(MeshInstance *mi) {
	while (mi->surfaces.size()) {
		_mesh_instance_remove_surface(mi, mi->surfaces.size() - 1);
	}
	mi->dirty = false;
}

void MeshStorage::_mesh_instance_add_surface(MeshInstance *mi, Mesh *mesh, uint32_t p_surface) {
	if (mesh->blend_shape_count > 0 && mi->blend_weights_buffer.is_null()) {
		mi->blend_weights.resize(mesh->blend_shape_count);
		for (float &weight : mi->blend_weights) {
			weight = 0;
		}
		mi->blend_weights_buffer = RD::get_singleton()->storage_buffer_create(sizeof(float) * mi->blend_weights.size(), mi->blend_weights.span().reinterpret<uint8_t>());
		RD::get_singleton()->set_resource_name(mi->blend_weights_buffer, "Mesh blend weights");
		mi->weights_dirty = true;
	}

	_levels_leave(mesh, p_surface); // Its vertex arrays are the instance's to keep.
	MeshInstance::Surface s;
	if ((mesh->blend_shape_count > 0 || (mesh->surfaces[p_surface]->format & RSE::ARRAY_FORMAT_BONES) || _surface_moves(mesh->surfaces[p_surface]->format)) && mesh->surfaces[p_surface]->vertex_buffer_size > 0) {
		_mesh_instance_add_surface_buffer(mi, mesh, &s, p_surface, 0);
	}

	mi->surfaces.push_back(s);
	mi->dirty = true;
}

void MeshStorage::_mesh_instance_add_surface_buffer(MeshInstance *mi, Mesh *mesh, MeshInstance::Surface *s, uint32_t p_surface, uint32_t p_buffer_index) {
	BitField<RD::BufferCreationBits> buffer_flags = RD::BUFFER_CREATION_AS_STORAGE_BIT;
	// Allow this skinned/blend-shape output buffer to be consumed by the raytracing path as a BLAS triangle source.
	if (RD::get_singleton()->has_feature(RD::SUPPORTS_RAYTRACING_PIPELINE) || RD::get_singleton()->has_feature(RD::SUPPORTS_RAY_QUERY)) {
		buffer_flags.set_flag(RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT);
		buffer_flags.set_flag(RD::BUFFER_CREATION_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT);
	}
	s->vertex_buffer[p_buffer_index] = RD::get_singleton()->vertex_buffer_create(mesh->surfaces[p_surface]->vertex_buffer_size, Vector<uint8_t>(), buffer_flags);
	RD::get_singleton()->set_resource_name(s->vertex_buffer[p_buffer_index], "Mesh instance deformed vertex");

	Vector<RD::Uniform> uniforms;
	{
		RD::Uniform u;
		u.binding = 1;
		u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
		u.append_id(s->vertex_buffer[p_buffer_index]);
		uniforms.push_back(u);
	}
	{
		RD::Uniform u;
		u.binding = 2;
		u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
		if (mi->blend_weights_buffer.is_valid()) {
			u.append_id(mi->blend_weights_buffer);
		} else {
			u.append_id(default_rd_storage_buffer);
		}
		uniforms.push_back(u);
	}
	s->uniform_set[p_buffer_index] = RD::get_singleton()->uniform_set_create(uniforms, skeleton_shader.version_shader[0], SkeletonShader::UNIFORM_SET_INSTANCE);
}

void MeshStorage::_mesh_instance_remove_surface(MeshInstance *mi, int p_surface) {
	MeshInstance::Surface &surface = mi->surfaces[p_surface];

	if (surface.versions) {
		for (uint32_t j = 0; j < surface.version_count; j++) {
			RD::get_singleton()->free_rid(surface.versions[j].vertex_array);
		}
		memfree(surface.versions);
	}
	for (uint32_t i = 0; i < 2; i++) {
		if (surface.vertex_buffer[i].is_valid()) {
			RD::get_singleton()->free_rid(surface.vertex_buffer[i]);
		}
	}

	mi->surfaces.remove_at(p_surface);

	if (mi->surfaces.is_empty()) {
		if (mi->blend_weights_buffer.is_valid()) {
			RD::get_singleton()->free_rid(mi->blend_weights_buffer);
			mi->blend_weights_buffer = RID();
		}

		mi->blend_weights.clear();
		mi->weights_dirty = false;
		mi->skeleton_version = 0;
	}
	mi->dirty = true;
}

void MeshStorage::mesh_instance_check_for_update(RID p_mesh_instance) {
	MeshInstance *mi = mesh_instance_owner.get_or_null(p_mesh_instance);

	bool needs_update = mi->dirty;

	if (mi->weights_dirty && !mi->weight_update_list.in_list()) {
		dirty_mesh_instance_weights.add(&mi->weight_update_list);
		needs_update = true;
	}

	if (mi->array_update_list.in_list()) {
		return;
	}

	if (!needs_update && mi->skeleton.is_valid()) {
		Skeleton *sk = skeleton_owner.get_or_null(mi->skeleton);
		if (sk && sk->version != mi->skeleton_version) {
			needs_update = true;
		}
	}

	if (needs_update) {
		dirty_mesh_instance_arrays.add(&mi->array_update_list);
	}
}

void MeshStorage::mesh_instance_set_canvas_item_transform(RID p_mesh_instance, const Transform2D &p_transform) {
	MeshInstance *mi = mesh_instance_owner.get_or_null(p_mesh_instance);
	mi->canvas_item_transform_2d = p_transform;
}

void MeshStorage::update_mesh_instances() {
	_recent_expire();
	while (dirty_mesh_instance_weights.first()) {
		MeshInstance *mi = dirty_mesh_instance_weights.first()->self();

		if (mi->blend_weights_buffer.is_valid()) {
			RD::get_singleton()->buffer_update(mi->blend_weights_buffer, 0, mi->blend_weights.size() * sizeof(float), mi->blend_weights.ptr());
		}
		dirty_mesh_instance_weights.remove(&mi->weight_update_list);
		mi->weights_dirty = false;
	}
	if (dirty_mesh_instance_arrays.first() == nullptr) {
		return; //nothing to do
	}

	//process skeletons and blend shapes
	uint64_t frame = RSG::rasterizer->get_frame_number();
	bool uses_motion_vectors = (RSG::viewport->get_num_viewports_with_motion_vectors() > 0) || (RendererCompositorStorage::get_singleton()->get_num_compositor_effects_with_motion_vectors() > 0);
	RD::ComputeListID compute_list = RD::get_singleton()->compute_list_begin();

	while (dirty_mesh_instance_arrays.first()) {
		MeshInstance *mi = dirty_mesh_instance_arrays.first()->self();

		Skeleton *sk = skeleton_owner.get_or_null(mi->skeleton);

		for (uint32_t i = 0; i < mi->surfaces.size(); i++) {
			if (mi->surfaces[i].uniform_set[0].is_null() || mi->mesh->surfaces[i]->uniform_set.is_null()) {
				// Skip over mesh instances that don't require their own uniform buffers.
				continue;
			}

			mi->surfaces[i].previous_buffer = mi->surfaces[i].current_buffer;

			if (uses_motion_vectors && mi->surfaces[i].last_change && (frame - mi->surfaces[i].last_change) <= 2) {
				// Use a 2-frame tolerance so that stepped skeletal animations have correct motion vectors
				// (stepped animation is common for distant NPCs).
				uint32_t new_buffer_index = mi->surfaces[i].current_buffer ^ 1;

				if (mi->surfaces[i].uniform_set[new_buffer_index].is_null()) {
					// Create the new vertex buffer on demand where the result for the current frame will be stored.
					_mesh_instance_add_surface_buffer(mi, mi->mesh, &mi->surfaces[i], i, new_buffer_index);
				}

				mi->surfaces[i].current_buffer = new_buffer_index;
			}

			mi->surfaces[i].last_change = frame;

			RID mi_surface_uniform_set = mi->surfaces[i].uniform_set[mi->surfaces[i].current_buffer];
			if (mi_surface_uniform_set.is_null()) {
				continue;
			}

			bool array_is_2d = mi->mesh->surfaces[i]->format & RSE::ARRAY_FLAG_USE_2D_VERTICES;

			RD::get_singleton()->compute_list_bind_compute_pipeline(compute_list, skeleton_shader.pipeline[array_is_2d ? SkeletonShader::SHADER_MODE_2D : SkeletonShader::SHADER_MODE_3D]);

			RD::get_singleton()->compute_list_bind_uniform_set(compute_list, mi_surface_uniform_set, SkeletonShader::UNIFORM_SET_INSTANCE);
			RD::get_singleton()->compute_list_bind_uniform_set(compute_list, mi->mesh->surfaces[i]->uniform_set, SkeletonShader::UNIFORM_SET_SURFACE);
			if (sk && sk->uniform_set_mi.is_valid()) {
				RD::get_singleton()->compute_list_bind_uniform_set(compute_list, sk->uniform_set_mi, SkeletonShader::UNIFORM_SET_SKELETON);
			} else {
				RD::get_singleton()->compute_list_bind_uniform_set(compute_list, skeleton_shader.default_skeleton_uniform_set, SkeletonShader::UNIFORM_SET_SKELETON);
			}

			SkeletonShader::PushConstant push_constant;

			push_constant.has_normal = mi->mesh->surfaces[i]->format & RSE::ARRAY_FORMAT_NORMAL;
			push_constant.has_tangent = mi->mesh->surfaces[i]->format & RSE::ARRAY_FORMAT_TANGENT;
			push_constant.has_skeleton = sk != nullptr && sk->use_2d == array_is_2d && (mi->mesh->surfaces[i]->format & RSE::ARRAY_FORMAT_BONES);
			push_constant.has_blend_shape = mi->mesh->blend_shape_count > 0;

			push_constant.normal_tangent_stride = (push_constant.has_normal ? 1 : 0) + (push_constant.has_tangent ? 1 : 0);

			push_constant.vertex_count = mi->mesh->surfaces[i]->vertex_count;
			push_constant.vertex_stride = ((mi->mesh->surfaces[i]->vertex_buffer_size / mi->mesh->surfaces[i]->vertex_count) / 4) - push_constant.normal_tangent_stride;
			push_constant.skin_stride = (mi->mesh->surfaces[i]->skin_buffer_size / mi->mesh->surfaces[i]->vertex_count) / 4;
			push_constant.skin_weight_offset = (mi->mesh->surfaces[i]->format & RSE::ARRAY_FLAG_USE_8_BONE_WEIGHTS) ? 4 : 2;

			Transform2D transform = Transform2D();
			if (sk && sk->use_2d) {
				transform = mi->canvas_item_transform_2d.affine_inverse() * sk->base_transform_2d;
			}
			push_constant.skeleton_transform_x[0] = transform.columns[0][0];
			push_constant.skeleton_transform_x[1] = transform.columns[0][1];
			push_constant.skeleton_transform_y[0] = transform.columns[1][0];
			push_constant.skeleton_transform_y[1] = transform.columns[1][1];
			push_constant.skeleton_transform_offset[0] = transform.columns[2][0];
			push_constant.skeleton_transform_offset[1] = transform.columns[2][1];

			Transform2D inverse_transform = transform.affine_inverse();
			push_constant.inverse_transform_x[0] = inverse_transform.columns[0][0];
			push_constant.inverse_transform_x[1] = inverse_transform.columns[0][1];
			push_constant.inverse_transform_y[0] = inverse_transform.columns[1][0];
			push_constant.inverse_transform_y[1] = inverse_transform.columns[1][1];
			push_constant.inverse_transform_offset[0] = inverse_transform.columns[2][0];
			push_constant.inverse_transform_offset[1] = inverse_transform.columns[2][1];

			push_constant.blend_shape_count = mi->mesh->blend_shape_count;
			push_constant.normalized_blend_shapes = mi->mesh->blend_shape_mode == RSE::BLEND_SHAPE_MODE_NORMALIZED;
			push_constant.pad1 = 0;

			RD::get_singleton()->compute_list_set_push_constant(compute_list, &push_constant, sizeof(SkeletonShader::PushConstant));

			//dispatch without barrier, so all is done at the same time
			RD::get_singleton()->compute_list_dispatch_threads(compute_list, push_constant.vertex_count, 1, 1);
		}

		mi->dirty = false;
		if (sk) {
			mi->skeleton_version = sk->version;
		}
		dirty_mesh_instance_arrays.remove(&mi->array_update_list);
	}

	RD::get_singleton()->compute_list_end();
}

Vector<RD::VertexAttribute> MeshStorage::_mesh_surface_vertex_attributes(uint64_t p_surface_format, uint64_t p_input_mask, bool p_instanced_surface, bool p_input_motion_vectors, bool p_point_size_emulated, uint32_t &r_position_stride) {
	Vector<RD::VertexAttribute> attributes;
	uint32_t normal_tangent_stride = 0;
	uint32_t attribute_stride = 0;
	uint32_t skin_stride = 0;

	r_position_stride = 0;

	for (int i = 0; i < RSE::ARRAY_INDEX; i++) {
		RD::VertexAttribute vd;
		vd.location = i;

		if (!(p_surface_format & (1ULL << i))) {
			vd.stride = 0;
			switch (i) {
				case RSE::ARRAY_VERTEX:
				case RSE::ARRAY_NORMAL:
					vd.format = RD::DATA_FORMAT_R32G32B32_SFLOAT;
					break;
				case RSE::ARRAY_TEX_UV:
				case RSE::ARRAY_TEX_UV2:
					vd.format = RD::DATA_FORMAT_R32G32_SFLOAT;
					break;
				case RSE::ARRAY_BONES:
					vd.format = RD::DATA_FORMAT_R32G32B32A32_UINT;
					break;
				case RSE::ARRAY_TANGENT:
				case RSE::ARRAY_COLOR:
				case RSE::ARRAY_CUSTOM0:
				case RSE::ARRAY_CUSTOM1:
				case RSE::ARRAY_CUSTOM2:
				case RSE::ARRAY_CUSTOM3:
				case RSE::ARRAY_WEIGHTS:
					vd.format = RD::DATA_FORMAT_R32G32B32A32_SFLOAT;
					break;
				default:
					DEV_ASSERT(false && "Unknown vertex format element.");
					break;
			}
		} else {
			// Mark that it needs a stride set (default uses 0).
			vd.stride = 1;

			switch (i) {
				case RSE::ARRAY_VERTEX: {
					vd.offset = r_position_stride;

					if (p_surface_format & RSE::ARRAY_FLAG_USE_2D_VERTICES) {
						vd.format = RD::DATA_FORMAT_R32G32_SFLOAT;
						r_position_stride = sizeof(float) * 2;
					} else {
						if (!p_instanced_surface && (p_surface_format & RSE::ARRAY_FLAG_COMPRESS_ATTRIBUTES)) {
							vd.format = RD::DATA_FORMAT_R16G16B16A16_UNORM;
							r_position_stride = sizeof(uint16_t) * 4;
						} else {
							vd.format = RD::DATA_FORMAT_R32G32B32_SFLOAT;
							r_position_stride = sizeof(float) * 3;
						}
					}

				} break;
				case RSE::ARRAY_NORMAL: {
					vd.offset = 0;

					if (!p_instanced_surface && (p_surface_format & RSE::ARRAY_FLAG_COMPRESS_ATTRIBUTES)) {
						vd.format = RD::DATA_FORMAT_R16G16_UNORM;
						normal_tangent_stride += sizeof(uint16_t) * 2;
					} else {
						vd.format = RD::DATA_FORMAT_R16G16B16A16_UNORM;
						// A small trick here: if we are uncompressed and we have normals, but no tangents. We need
						// the shader to think there are 4 components to "axis_tangent_attrib". So we give a size of 4,
						// but a stride based on only having 2 elements.
						if (!(p_surface_format & RSE::ARRAY_FORMAT_TANGENT)) {
							normal_tangent_stride += sizeof(uint16_t) * 2;
						} else {
							normal_tangent_stride += sizeof(uint16_t) * 4;
						}
					}
				} break;
				case RSE::ARRAY_TANGENT: {
					vd.stride = 0;
					vd.format = RD::DATA_FORMAT_R32G32B32A32_SFLOAT;
				} break;
				case RSE::ARRAY_COLOR: {
					vd.offset = attribute_stride;

					vd.format = RD::DATA_FORMAT_R8G8B8A8_UNORM;
					attribute_stride += sizeof(int8_t) * 4;
				} break;
				case RSE::ARRAY_TEX_UV: {
					vd.offset = attribute_stride;
					if (p_surface_format & RSE::ARRAY_FLAG_COMPRESS_ATTRIBUTES) {
						vd.format = RD::DATA_FORMAT_R16G16_UNORM;
						attribute_stride += sizeof(uint16_t) * 2;
					} else {
						vd.format = RD::DATA_FORMAT_R32G32_SFLOAT;
						attribute_stride += sizeof(float) * 2;
					}

				} break;
				case RSE::ARRAY_TEX_UV2: {
					vd.offset = attribute_stride;
					if (p_surface_format & RSE::ARRAY_FLAG_COMPRESS_ATTRIBUTES) {
						vd.format = RD::DATA_FORMAT_R16G16_UNORM;
						attribute_stride += sizeof(uint16_t) * 2;
					} else {
						vd.format = RD::DATA_FORMAT_R32G32_SFLOAT;
						attribute_stride += sizeof(float) * 2;
					}
				} break;
				case RSE::ARRAY_CUSTOM0:
				case RSE::ARRAY_CUSTOM1:
				case RSE::ARRAY_CUSTOM2:
				case RSE::ARRAY_CUSTOM3: {
					vd.offset = attribute_stride;

					int idx = i - RSE::ARRAY_CUSTOM0;
					const uint32_t fmt_shift[RSE::ARRAY_CUSTOM_COUNT] = { RSE::ARRAY_FORMAT_CUSTOM0_SHIFT, RSE::ARRAY_FORMAT_CUSTOM1_SHIFT, RSE::ARRAY_FORMAT_CUSTOM2_SHIFT, RSE::ARRAY_FORMAT_CUSTOM3_SHIFT };
					uint32_t fmt = (p_surface_format >> fmt_shift[idx]) & RSE::ARRAY_FORMAT_CUSTOM_MASK;
					const uint32_t fmtsize[RSE::ARRAY_CUSTOM_MAX] = { 4, 4, 4, 8, 4, 8, 12, 16 };
					const RD::DataFormat fmtrd[RSE::ARRAY_CUSTOM_MAX] = { RD::DATA_FORMAT_R8G8B8A8_UNORM, RD::DATA_FORMAT_R8G8B8A8_SNORM, RD::DATA_FORMAT_R16G16_SFLOAT, RD::DATA_FORMAT_R16G16B16A16_SFLOAT, RD::DATA_FORMAT_R32_SFLOAT, RD::DATA_FORMAT_R32G32_SFLOAT, RD::DATA_FORMAT_R32G32B32_SFLOAT, RD::DATA_FORMAT_R32G32B32A32_SFLOAT };
					vd.format = fmtrd[fmt];
					attribute_stride += fmtsize[fmt];
				} break;
				case RSE::ARRAY_BONES: {
					vd.offset = skin_stride;

					vd.format = RD::DATA_FORMAT_R16G16B16A16_UINT;
					skin_stride += sizeof(int16_t) * (p_surface_format & RSE::ARRAY_FLAG_USE_8_BONE_WEIGHTS ? 8 : 4); // The shader reads the first four of eight.
				} break;
				case RSE::ARRAY_WEIGHTS: {
					vd.offset = skin_stride;

					vd.format = RD::DATA_FORMAT_R16G16B16A16_UNORM;
					skin_stride += sizeof(int16_t) * (p_surface_format & RSE::ARRAY_FLAG_USE_8_BONE_WEIGHTS ? 8 : 4);
				} break;
			}

			if (p_point_size_emulated) {
				vd.frequency = RD::VERTEX_FREQUENCY_INSTANCE;
			}
		}

		if (!(p_input_mask & (1ULL << i))) {
			continue; // Shader does not need this, skip it (but computing stride was important anyway)
		}

		attributes.push_back(vd);

		if (p_input_motion_vectors) {
			// Since the previous vertex, normal and tangent can't be part of the vertex format but they are required when
			// motion vectors are enabled, we opt to push a copy of the vertex attribute with a different location.
			switch (i) {
				case RSE::ARRAY_VERTEX: {
					vd.location = ATTRIBUTE_LOCATION_PREV_VERTEX;
				} break;
				case RSE::ARRAY_NORMAL: {
					vd.location = ATTRIBUTE_LOCATION_PREV_NORMAL;
				} break;
				case RSE::ARRAY_TANGENT: {
					vd.location = ATTRIBUTE_LOCATION_PREV_TANGENT;
				} break;
			}

			if (int(vd.location) != i) {
				attributes.push_back(vd);
			}
		}
	}

	// Update final stride.
	for (int i = 0; i < attributes.size(); i++) {
		if (attributes[i].stride == 0) {
			// Default location.
			continue;
		}

		int loc = attributes[i].location;
		if (loc == RSE::ARRAY_VERTEX || loc == ATTRIBUTE_LOCATION_PREV_VERTEX) {
			attributes.write[i].stride = r_position_stride;
		} else if ((loc < RSE::ARRAY_COLOR) || ((loc >= ATTRIBUTE_LOCATION_PREV_NORMAL) && (loc <= ATTRIBUTE_LOCATION_PREV_TANGENT))) {
			attributes.write[i].stride = normal_tangent_stride;
		} else if (loc < RSE::ARRAY_BONES) {
			attributes.write[i].stride = attribute_stride;
		} else {
			attributes.write[i].stride = skin_stride;
		}
	}

	return attributes;
}

RD::VertexFormatID MeshStorage::_mesh_surface_generate_vertex_format(uint64_t p_surface_format, uint64_t p_input_mask, bool p_instanced_surface, bool p_input_motion_vectors, bool p_point_size_emulated, uint32_t &r_position_stride) {
	return RD::get_singleton()->vertex_format_create(_mesh_surface_vertex_attributes(p_surface_format, p_input_mask, p_instanced_surface, p_input_motion_vectors, p_point_size_emulated, r_position_stride));
}

// The forward draw's vertex inputs of a surface, location by location (ARRAY_VERTEX to ARRAY_CUSTOM3), for passes that
// read them from the buffers themselves (the visibility resolve, docs/ideas/visibility-buffer.md). A location the surface
// lacks gets an invalid buffer: the default buffer's value (mesh_default_rd_buffers).
void MeshStorage::mesh_surface_get_vertex_fetch(void *p_surface, VertexFetch r_fetch[RSE::ARRAY_CUSTOM3 + 1]) {
	Mesh::Surface *s = reinterpret_cast<Mesh::Surface *>(p_surface);
	_buffers_use(s); // A residency-making accessor (the visibility resolve's element table, step 5c).
	uint32_t position_stride = 0;
	const Vector<RD::VertexAttribute> attributes = _mesh_surface_vertex_attributes(s->format, (1ULL << (RSE::ARRAY_CUSTOM3 + 1)) - 1, false, false, false, position_stride);
	for (int i = 0; i <= RSE::ARRAY_CUSTOM3; i++) {
		r_fetch[i] = VertexFetch();
	}
	for (const RD::VertexAttribute &vd : attributes) {
		const int i = int(vd.location);
		if (i > RSE::ARRAY_CUSTOM3 || vd.stride == 0 || !(s->format & (1ULL << i))) {
			continue; // Not supplied: the default buffer.
		}
		VertexFetch &f = r_fetch[i];
		switch (i) {
			case RSE::ARRAY_VERTEX:
			case RSE::ARRAY_NORMAL:
				f.buffer = s->vertex_buffer;
				f.offset = (i == RSE::ARRAY_NORMAL ? position_stride * s->vertex_count : 0) + vd.offset;
				break;
			case RSE::ARRAY_TANGENT:
				continue; // Packed with the normal; the forward draw binds the default buffer here.
			default:
				f.buffer = s->attribute_buffer;
				f.offset = vd.offset;
				break;
		}
		f.stride = vd.stride;
		f.format = vd.format;
	}
}

void MeshStorage::_mesh_surface_generate_version_for_input_mask(Mesh::Surface::Version &v, Mesh::Surface *s, uint64_t p_input_mask, bool p_input_motion_vectors, bool p_point_size_emulated, MeshInstance::Surface *mis, uint32_t p_current_buffer, uint32_t p_previous_buffer) {
	uint32_t position_stride = 0;
	v.vertex_format = _mesh_surface_generate_vertex_format(s->format, p_input_mask, mis != nullptr, p_input_motion_vectors, p_point_size_emulated, position_stride);
	const uint32_t vertices = s->levels ? s->levels->vertices : s->vertex_count;

	Vector<RID> buffers;
	Vector<uint64_t> offsets;
	RID buffer;
	uint64_t offset = 0;
	for (int i = 0; i < RSE::ARRAY_INDEX; i++) {
		offset = 0;

		if (!(s->format & (1ULL << i))) {
			// Not supplied by surface, use default buffers.
			buffer = mesh_default_rd_buffers[i];
		} else {
			// Supplied by surface, use buffer.
			switch (i) {
				case RSE::ARRAY_VERTEX:
				case RSE::ARRAY_NORMAL:
					offset = i == RSE::ARRAY_NORMAL ? position_stride * vertices : 0;
					buffer = mis != nullptr ? mis->vertex_buffer[p_current_buffer] : s->vertex_buffer;
					break;
				case RSE::ARRAY_TANGENT:
					buffer = mesh_default_rd_buffers[i];
					break;
				case RSE::ARRAY_COLOR:
				case RSE::ARRAY_TEX_UV:
				case RSE::ARRAY_TEX_UV2:
				case RSE::ARRAY_CUSTOM0:
				case RSE::ARRAY_CUSTOM1:
				case RSE::ARRAY_CUSTOM2:
				case RSE::ARRAY_CUSTOM3:
					buffer = s->attribute_buffer;
					break;
				case RSE::ARRAY_BONES:
				case RSE::ARRAY_WEIGHTS:
					buffer = s->skin_buffer;
					break;
			}
		}

		if (!(p_input_mask & (1ULL << i))) {
			continue; // Shader does not need this, skip it (but computing stride was important anyway)
		}

		buffers.push_back(buffer);
		offsets.push_back(offset);

		if (p_input_motion_vectors) {
			// Push the buffer for motion vector inputs.
			if (i == RSE::ARRAY_VERTEX || i == RSE::ARRAY_NORMAL || i == RSE::ARRAY_TANGENT) {
				if (mis && buffer != mesh_default_rd_buffers[i]) {
					buffers.push_back(mis->vertex_buffer[p_previous_buffer]);
				} else {
					buffers.push_back(buffer);
				}

				offsets.push_back(offset);
			}
		}
	}

	v.input_mask = p_input_mask;
	v.current_buffer = p_current_buffer;
	v.previous_buffer = p_previous_buffer;
	v.input_motion_vectors = p_input_motion_vectors;
	v.point_size_emulated = p_point_size_emulated;
	v.vertex_array = RD::get_singleton()->vertex_array_create(p_point_size_emulated ? 0 : vertices, v.vertex_format, buffers, offsets);
}

////////////////// MULTIMESH

RID MeshStorage::_multimesh_allocate() {
	return multimesh_owner.allocate_rid();
}
void MeshStorage::_multimesh_initialize(RID p_rid) {
	multimesh_owner.initialize_rid(p_rid, MultiMesh());
}

void MeshStorage::_multimesh_free(RID p_rid) {
	// Remove from interpolator.
	_interpolation_data.notify_free_multimesh(p_rid);
	_update_dirty_multimeshes();
	multimesh_allocate_data(p_rid, 0, RSE::MULTIMESH_TRANSFORM_2D);
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_rid);
	_multimesh_free_animation(multimesh);
	animated_multimeshes.erase(p_rid);
	multimesh->dependency.deleted_notify(p_rid);
	multimesh_owner.free(p_rid);
}

void MeshStorage::_multimesh_allocate_data(RID p_multimesh, int p_instances, RSE::MultimeshTransformFormat p_transform_format, bool p_use_colors, bool p_use_custom_data, bool p_use_indirect) {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL(multimesh);

	if (multimesh->instances == p_instances && multimesh->xform_format == p_transform_format && multimesh->uses_colors == p_use_colors && multimesh->uses_custom_data == p_use_custom_data) {
		return;
	}

	multimesh->rd_readback_ticket++; // A readback still in flight describes the old records.
	multimesh->rd_readback_in_flight = false;
	multimesh->rd_readback_again = false;

	// Sized by the record count; the next geometry update asks for it again.
	_multimesh_free_state(multimesh);
	multimesh->state_wanted = false;
	multimesh->state_per = 0;

	if (multimesh->buffer.is_valid()) {
		RD::get_singleton()->free_rid(multimesh->buffer);
		multimesh->buffer = RID();
		multimesh->uniform_set_2d = RID(); //cleared by dependency
		multimesh->uniform_set_3d = RID(); //cleared by dependency
		multimesh->assembly_uniform_sets.clear(); // Cleared by dependency.
	}

	if (multimesh->data_cache_dirty_regions) {
		memdelete_arr(multimesh->data_cache_dirty_regions);
		multimesh->data_cache_dirty_regions = nullptr;
		multimesh->data_cache_dirty_region_count = 0;
	}

	if (multimesh->previous_data_cache_dirty_regions) {
		memdelete_arr(multimesh->previous_data_cache_dirty_regions);
		multimesh->previous_data_cache_dirty_regions = nullptr;
		multimesh->previous_data_cache_dirty_region_count = 0;
	}

	multimesh->instances = p_instances;
	multimesh->xform_format = p_transform_format;
	multimesh->uses_colors = p_use_colors;
	multimesh->color_offset_cache = p_transform_format == RSE::MULTIMESH_TRANSFORM_2D ? 8 : 12;
	multimesh->uses_custom_data = p_use_custom_data;
	multimesh->custom_data_offset_cache = multimesh->color_offset_cache + (p_use_colors ? 4 : 0);
	multimesh->stride_cache = multimesh->custom_data_offset_cache + (p_use_custom_data ? 4 : 0);
	multimesh->buffer_set = false;
	multimesh->buffer_pending = false;

	multimesh->indirect = p_use_indirect;
	multimesh->command_buffer = RID();

	//print_line("allocate, elements: " + itos(p_instances) + " 2D: " + itos(p_transform_format == RSE::MULTIMESH_TRANSFORM_2D) + " colors " + itos(multimesh->uses_colors) + " data " + itos(multimesh->uses_custom_data) + " stride " + itos(multimesh->stride_cache) + " total size " + itos(multimesh->stride_cache * multimesh->instances));
	multimesh->data_cache = Vector<float>();
	multimesh->aabb = AABB();
	multimesh->aabb_dirty = false;
	multimesh->visible_instances = MIN(multimesh->visible_instances, multimesh->instances);
	multimesh->motion_vectors_current_offset = 0;
	multimesh->motion_vectors_previous_offset = 0;
	multimesh->motion_vectors_last_change = -1;
	multimesh->motion_vectors_enabled = false;

	// Its buffer is made when the records come, or before the next frame draws: with motion vectors on, the records need
	// one of twice the size (_multimesh_enable_motion_vectors()), and the one made here was thrown away at once.
	multimesh->buffer_pending = multimesh->instances > 0;
	if (multimesh->buffer_pending) {
		multimesh_pending_buffers.push_back(p_multimesh);
	}

	multimesh->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_MULTIMESH);
}

void MeshStorage::_multimesh_make_buffer(MultiMesh *multimesh) {
	if (multimesh->buffer_pending) {
		multimesh->buffer_pending = false;
		uint32_t buffer_size = multimesh->instances * multimesh->stride_cache * sizeof(float);
		// Device addresses: ray tracing reads records through them, and the batched Instance State pass
		// (InstanceStateRD) reaches every MultiMesh in one dispatch.
		BitField<RD::BufferCreationBits> mm_flags = 0;
		if (RD::get_singleton()->has_feature(RD::SUPPORTS_BUFFER_DEVICE_ADDRESS)) {
			mm_flags.set_flag(RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT);
		}
		// Cleared on the GPU: a zeroed CPU copy sent through the staging buffer cost more than the rest
		// of a MultiMesh's creation, which grass and plant tiles do several times a frame.
		multimesh->buffer = RD::get_singleton()->storage_buffer_create(buffer_size, {}, 0, mm_flags);
		RD::get_singleton()->set_resource_name(multimesh->buffer, "MultiMesh records");
		RD::get_singleton()->buffer_clear(multimesh->buffer, 0, buffer_size);
	}
}

void MeshStorage::_multimesh_make_pending_buffers() {
	for (const RID &rid : multimesh_pending_buffers) {
		MultiMesh *multimesh = multimesh_owner.get_or_null(rid);
		if (multimesh) {
			_multimesh_make_buffer(multimesh);
		}
	}
	multimesh_pending_buffers.clear();
}

/* MultiMesh instance state (docs/ideas/gpu-driven-plants.md) */

void MeshStorage::multimesh_set_instance_state(RID p_multimesh, uint32_t p_per, bool p_cull, bool p_previous) {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL(multimesh);
	const bool wanted = multimesh->instances > 0 && (p_per > 0 || p_cull);
	const uint32_t per = wanted ? p_per : 0;
	if (multimesh->state_wanted == wanted && multimesh->state_per == per && multimesh->state_previous == p_previous) {
		return;
	}
	const bool held = multimesh->state_buffer.is_valid();
	_multimesh_free_state(multimesh);
	multimesh->state_wanted = wanted;
	multimesh->state_per = per;
	multimesh->state_previous = p_previous;
	if (held) {
		_multimesh_state_sets_changed(multimesh);
	}
}

void MeshStorage::_multimesh_create_state(RID p_rid, MultiMesh *p_multimesh) {
	const uint32_t size = _multimesh_state_vec4s(p_multimesh) * sizeof(float) * 4;
	BitField<RD::BufferCreationBits> state_flags = 0;
	if (RD::get_singleton()->has_feature(RD::SUPPORTS_BUFFER_DEVICE_ADDRESS)) {
		state_flags.set_flag(RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT); // The batched Instance State pass writes it by address.
	}
	p_multimesh->state_buffer = RD::get_singleton()->storage_buffer_create(size, {}, 0, state_flags);
	RD::get_singleton()->set_resource_name(p_multimesh->state_buffer, "MultiMesh instance state");
	// One pass writes every state and the draws read them together: the frame graph follows them as one.
	if (instance_state_group == UINT32_MAX) {
		instance_state_group = RD::get_singleton()->buffer_group_create();
	}
	RD::get_singleton()->buffer_join_group(p_multimesh->state_buffer, instance_state_group);
	// A zero header reads as no state; the pass writes it with the first state, or multimesh_clear_unwritten_states().
	multimesh_states_new.push_back(p_rid);
	if (!p_multimesh->state_listed) {
		p_multimesh->state_listed = true;
		multimesh_states_held.push_back(p_rid);
	}
	_multimesh_state_sets_changed(p_multimesh);
}

void MeshStorage::_multimesh_free_state(MultiMesh *p_multimesh) {
	if (p_multimesh->state_buffer.is_valid()) {
		RD::get_singleton()->free_rid(p_multimesh->state_buffer); // Its uniform sets go with it.
		p_multimesh->state_buffer = RID();
	}
	p_multimesh->state_frame = UINT64_MAX;
	p_multimesh->state_written_frame = UINT64_MAX;
	p_multimesh->state_compute_set = RID();
}

// The sets its records are drawn and culled with bind the state buffer too, or the dummy, which stays valid: a set made
// before the buffer existed would never see the states.
void MeshStorage::_multimesh_state_sets_changed(MultiMesh *p_multimesh) {
	RD *rd = RD::get_singleton();
	if (p_multimesh->cull_compute_set.is_valid() && rd->uniform_set_is_valid(p_multimesh->cull_compute_set)) {
		rd->free_rid(p_multimesh->cull_compute_set);
	}
	p_multimesh->cull_compute_set = RID();
	if (p_multimesh->uniform_set_3d.is_valid() && rd->uniform_set_is_valid(p_multimesh->uniform_set_3d)) {
		rd->free_rid(p_multimesh->uniform_set_3d);
	}
	p_multimesh->uniform_set_3d = RID();
	for (const KeyValue<RID, RID> &kv : p_multimesh->assembly_uniform_sets) {
		if (rd->uniform_set_is_valid(kv.value)) {
			rd->free_rid(kv.value);
		}
	}
	p_multimesh->assembly_uniform_sets.clear();
	p_multimesh->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_MULTIMESH_STATE);
}

RID MeshStorage::multimesh_claim_instance_state(RID p_multimesh, uint64_t p_frame) {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	if (multimesh == nullptr || !multimesh->state_wanted || !multimesh->buffer.is_valid() || multimesh->state_frame == p_frame) {
		return RID();
	}
	if (!multimesh->state_buffer.is_valid()) {
		_multimesh_create_state(p_multimesh, multimesh);
	}
	multimesh->state_frame = p_frame;
	return multimesh->state_buffer;
}

void MeshStorage::multimesh_release_instance_states(uint64_t p_frame) {
	if (multimesh_states_released_frame == p_frame) {
		return;
	}
	multimesh_states_released_frame = p_frame;
	for (uint32_t i = 0; i < multimesh_states_held.size();) {
		MultiMesh *multimesh = multimesh_owner.get_or_null(multimesh_states_held[i]);
		if (multimesh != nullptr && multimesh->state_buffer.is_valid()) {
			if (p_frame - multimesh->state_frame <= STATE_KEEP_FRAMES) {
				i++;
				continue;
			}
			_multimesh_free_state(multimesh);
			_multimesh_state_sets_changed(multimesh);
		}
		if (multimesh != nullptr) {
			multimesh->state_listed = false;
		}
		multimesh_states_held.remove_at_unordered(i);
	}
}

void MeshStorage::multimesh_clear_unwritten_states() {
	for (const RID &rid : multimesh_states_new) {
		const MultiMesh *multimesh = multimesh_owner.get_or_null(rid);
		if (multimesh != nullptr && multimesh->state_buffer.is_valid() && multimesh->state_written_frame == UINT64_MAX) {
			RD::get_singleton()->buffer_clear(multimesh->state_buffer, 0, sizeof(float) * 4);
		}
	}
	multimesh_states_new.clear();
}

uint64_t MeshStorage::multimesh_get_instance_state_memory(uint32_t &r_held) const {
	uint64_t bytes = 0;
	r_held = 0;
	for (const RID &rid : multimesh_states_held) {
		const MultiMesh *multimesh = multimesh_owner.get_or_null(rid);
		if (multimesh != nullptr && multimesh->state_buffer.is_valid()) {
			bytes += uint64_t(_multimesh_state_vec4s(multimesh)) * sizeof(float) * 4;
			r_held++;
		}
	}
	return bytes;
}

void MeshStorage::multimesh_set_instance_state_written(RID p_multimesh, uint64_t p_frame) {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL(multimesh);
	multimesh->state_written_frame = p_frame;
}

bool MeshStorage::multimesh_has_instance_state(RID p_multimesh, uint64_t p_frame) const {
	const MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	return multimesh != nullptr && multimesh->state_written_frame == p_frame;
}

uint32_t MeshStorage::multimesh_get_instance_state_per(RID p_multimesh, uint64_t p_frame) const {
	const MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	return multimesh != nullptr && multimesh->state_written_frame == p_frame ? multimesh->state_per : 0;
}

bool MeshStorage::multimesh_get_instance_state_layout(RID p_multimesh, MultiMeshStateLayout &r_layout) {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	if (multimesh == nullptr || !multimesh->state_wanted || !multimesh->buffer.is_valid()) {
		return false;
	}
	r_layout.records = multimesh->buffer;
	r_layout.state = multimesh->state_buffer;
	r_layout.count = multimesh->instances;
	r_layout.stride = multimesh->stride_cache / 4;
	r_layout.format_2d = multimesh->xform_format == RSE::MULTIMESH_TRANSFORM_2D;
	r_layout.color_offset = multimesh->uses_colors ? multimesh->color_offset_cache / 4 : 0xFFFFFFFF;
	r_layout.custom_offset = multimesh->uses_custom_data ? multimesh->custom_data_offset_cache / 4 : 0xFFFFFFFF;
	// The motion vector halves, as the draw reads them (offsets in records, _multimesh_get_motion_vectors_offsets()):
	// the current half even once the MultiMesh stops moving, since the other half then holds stale records.
	const uint32_t current = multimesh->motion_vectors_current_offset;
	const uint32_t previous = _multimesh_uses_motion_vectors(multimesh) ? multimesh->motion_vectors_previous_offset : current;
	r_layout.current_base = current * r_layout.stride;
	r_layout.previous_base = previous * r_layout.stride;
	r_layout.per = multimesh->state_per;
	r_layout.cull_offset = _multimesh_state_cull_offset(multimesh);
	r_layout.previous = multimesh->state_previous;
	return true;
}

bool MeshStorage::multimesh_get_cull_layout(RID p_multimesh, MultiMeshCullLayout &r_layout) {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	if (multimesh == nullptr || !multimesh->buffer.is_valid() || multimesh->mesh.is_null()) {
		return false;
	}
	// Instance bones: the draw skins each instance against its bones' consecutive records (particle_trails, instance
	// index x bones), so a list entry must name an instance, never a bone. Per-record instance state has no per-instance
	// meaning there.
	const uint32_t bones = MAX(multimesh->bones_per_instance, 1u);
	if (bones > 1 && multimesh->state_wanted) {
		return false;
	}
	r_layout.records = multimesh->buffer;
	r_layout.mesh = multimesh->mesh;
	r_layout.count = (multimesh->visible_instances >= 0 ? uint32_t(multimesh->visible_instances) : uint32_t(multimesh->instances)) / bones;
	const uint32_t record_stride = multimesh->stride_cache / 4;
	r_layout.stride = record_stride * bones;
	r_layout.format_2d = multimesh->xform_format == RSE::MULTIMESH_TRANSFORM_2D;
	// The half the draw reads (_multimesh_get_motion_vectors_offsets()), in records.
	r_layout.base = multimesh->motion_vectors_current_offset * record_stride;
	// CULL flags (instance_state()): after the state's header and halves; ~0 with no state.
	r_layout.cull_flags = multimesh->state_buffer.is_valid() ? _multimesh_state_cull_offset(multimesh) : 0xFFFFFFFF;
	r_layout.shadow_thin_width = multimesh->shadow_thin_width;
	r_layout.shadow_thin_keep_min = multimesh->shadow_thin_keep_min;
	r_layout.motion_margin = 0.0f;
	if (multimesh->animation && bones > 1) {
		r_layout.motion_margin = MAX(multimesh->animation->cull_margin, 0.0f); // _update_animated_multimeshes()
	}
	return true;
}

void MeshStorage::multimesh_set_shadow_thinning(RID p_multimesh, float p_blade_width, float p_keep_min) {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL(multimesh);
	multimesh->shadow_thin_width = MAX(p_blade_width, 0.0f);
	multimesh->shadow_thin_keep_min = CLAMP(p_keep_min, 0.0f, 1.0f);
}

// Baked bone animation (docs/ideas/mobile-animated-crowds.md). The bones of every instance are MultiMesh instance bones
// (multimesh_set_bones_per_instance()); a compute pass writes them each frame from the baked skin matrices, so the
// renderers draw, cull, shade and trace them as any instance bones, and the CPU only touches what an instance changes.

void MeshStorage::_multimesh_free_animation(MultiMesh *multimesh) {
	if (multimesh->animation == nullptr) {
		return;
	}
	_multimesh_free_animation_cards(multimesh);
	MultiMesh::BakedAnimation *a = multimesh->animation;
	if (a->frames.is_valid()) {
		RD::get_singleton()->free_rid(a->frames); // Frees uniform_set with it.
	}
	if (a->clips.is_valid()) {
		RD::get_singleton()->free_rid(a->clips);
	}
	if (a->instances.is_valid()) {
		RD::get_singleton()->free_rid(a->instances);
	}
	if (a->previous_placements.is_valid()) {
		RD::get_singleton()->free_rid(a->previous_placements);
	}
	if (a->pose_list.is_valid()) {
		RD::get_singleton()->free_rid(a->pose_list);
	}
	memdelete(a);
	multimesh->animation = nullptr;
}

void MeshStorage::multimesh_set_baked_animation(RID p_multimesh, int p_bone_count, const Vector<float> &p_frames, const Vector<float> &p_clips, const AABB &p_bounds) {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL(multimesh);
	if (p_bone_count <= 0 || p_frames.is_empty() || p_clips.is_empty()) {
		// Cleared: the records keep the last pose until they are set again.
		_multimesh_free_animation(multimesh);
		animated_multimeshes.erase(p_multimesh);
		return;
	}
	ERR_FAIL_COND_MSG(p_bone_count > 255, "A MultiMesh instance takes 1 to 255 bones.");
	ERR_FAIL_COND_MSG(p_frames.size() % (p_bone_count * 12) != 0, "Baked frames hold 12 floats (three rows of a 3x4 skin matrix) per bone per frame.");
	ERR_FAIL_COND_MSG(p_clips.size() % 4 != 0, "Clips hold 4 floats each: first frame, frame count, frames per second, loop.");
	const int frame_count = p_frames.size() / (p_bone_count * 12);
	const int clip_count = p_clips.size() / 4;
	ERR_FAIL_COND_MSG(clip_count > 4096, "At most 4096 clips (two clip indices share a float in the playback data).");
	for (int i = 0; i < clip_count; i++) {
		const int first = int(p_clips[i * 4 + 0]);
		const int count = int(p_clips[i * 4 + 1]);
		ERR_FAIL_COND_MSG(first < 0 || count < 1 || first + count > frame_count, vformat("Clip %d reaches past the %d baked frames.", i, frame_count));
		ERR_FAIL_COND_MSG(!(p_clips[i * 4 + 2] > 0.0f), vformat("Clip %d needs a frame rate above 0.", i));
	}

	if (multimesh->animation == nullptr) {
		multimesh->animation = memnew(MultiMesh::BakedAnimation);
	}
	MultiMesh::BakedAnimation *a = multimesh->animation;
	if (a->frames.is_valid()) {
		RD::get_singleton()->free_rid(a->frames);
	}
	if (a->clips.is_valid()) {
		RD::get_singleton()->free_rid(a->clips);
	}
	a->frames = RD::get_singleton()->storage_buffer_create(p_frames.size() * sizeof(float), Span<uint8_t>((const uint8_t *)p_frames.ptr(), p_frames.size() * sizeof(float)));
	RD::get_singleton()->set_resource_name(a->frames, "MultiMesh baked animation frames");
	a->clips = RD::get_singleton()->storage_buffer_create(p_clips.size() * sizeof(float), Span<uint8_t>((const uint8_t *)p_clips.ptr(), p_clips.size() * sizeof(float)));
	RD::get_singleton()->set_resource_name(a->clips, "MultiMesh baked animation clips");
	a->bone_count = p_bone_count;
	a->clip_count = clip_count;
	a->bounds = p_bounds;
	a->root_frames.resize(frame_count);
	for (int f = 0; f < frame_count; f++) {
		const float *r = p_frames.ptr() + f * p_bone_count * 12;
		Transform3D &t = a->root_frames[f];
		t.basis.rows[0] = Vector3(r[0], r[1], r[2]);
		t.basis.rows[1] = Vector3(r[4], r[5], r[6]);
		t.basis.rows[2] = Vector3(r[8], r[9], r[10]);
		t.origin = Vector3(r[3], r[7], r[11]);
	}
	a->schedule.set_animation(p_bone_count, p_frames, p_clips, p_bounds);
	a->cull_margin = -1.0f;
	a->uniform_set = RID();
	a->cards_set = RID();
	a->written = false;
	a->cards_written = false;
	animated_multimeshes.insert(p_multimesh);
}

void MeshStorage::multimesh_set_animated_instances(RID p_multimesh, const Vector<float> &p_instances, const Vector<float> &p_previous_placements) {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL(multimesh);
	ERR_FAIL_NULL_MSG(multimesh->animation, "Set the MultiMesh's baked animation (multimesh_set_baked_animation()) first.");
	ERR_FAIL_COND_MSG(p_instances.size() % 24 != 0, "Animated instances hold 24 floats each: placement (12), colour (4), custom data (4), playback (4).");
	ERR_FAIL_COND_MSG(!p_previous_placements.is_empty() && p_previous_placements.size() != p_instances.size() / 2, "Previous placements hold 12 floats for each animated instance.");
	MultiMesh::BakedAnimation *a = multimesh->animation;
	const uint32_t count = p_instances.size() / 24;
	const uint32_t bytes = p_instances.size() * sizeof(float);
	if (count != a->instance_count || a->instances.is_null()) {
		if (a->instances.is_valid()) {
			RD::get_singleton()->free_rid(a->instances);
			a->instances = RID();
		}
		if (a->previous_placements.is_valid()) {
			RD::get_singleton()->free_rid(a->previous_placements);
			a->previous_placements = RID();
		}
		a->instance_count = count;
		if (count > 0) {
			a->instances = RD::get_singleton()->storage_buffer_create(bytes, Span<uint8_t>((const uint8_t *)p_instances.ptr(), bytes));
			RD::get_singleton()->set_resource_name(a->instances, "MultiMesh animated instances");
		}
		a->uniform_set = RID();
		a->cards_set = RID();
	} else if (count > 0) {
		RD::get_singleton()->buffer_update(a->instances, 0, bytes, p_instances.ptr());
	}
	a->interpolated = !p_previous_placements.is_empty();
	if (a->interpolated && a->previous_placements.is_null()) {
		a->previous_placements = RD::get_singleton()->storage_buffer_create(bytes / 2, p_previous_placements.span().reinterpret<uint8_t>());
		RD::get_singleton()->set_resource_name(a->previous_placements, "MultiMesh animated instances' previous placements");
		a->uniform_set = RID();
		a->cards_set = RID();
	} else if (a->interpolated) {
		RD::get_singleton()->buffer_update(a->previous_placements, 0, bytes / 2, p_previous_placements.ptr());
	}

	// Culling bounds: every instance's placement of every baked pose, all the way from its previous one.
	AABB aabb;
	const float *d = p_instances.ptr();
	for (uint32_t i = 0; i < count; i++) {
		const float *r = d + i * 24;
		const AABB box = MultiMeshPoseSchedule::blend_bounds(a->interpolated ? p_previous_placements.ptr() + i * 12 : r, r, a->bounds);
		if (i == 0) {
			aabb = box;
		} else {
			aabb.merge_with(box);
		}
	}
	a->aabb = aabb;
	a->schedule.set_instances(p_instances, p_previous_placements);
	if (multimesh->custom_aabb == AABB()) {
		multimesh->aabb = aabb;
		multimesh->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_AABB);
	}
	_multimesh_fit_animation_cards(multimesh);
	a->written = false;
	a->cards_written = false;
}

void MeshStorage::multimesh_set_animated_instances_fraction(RID p_multimesh, float p_fraction) {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL(multimesh);
	ERR_FAIL_NULL(multimesh->animation);
	MultiMesh::BakedAnimation *a = multimesh->animation;
	const float fraction = CLAMP(p_fraction, 0.0f, 1.0f);
	if (a->interpolated && a->fraction != fraction) {
		a->written = false;
		a->cards_written = false;
	}
	a->fraction = fraction;
	a->schedule.set_fraction(fraction);
}

void MeshStorage::multimesh_set_animation_time(RID p_multimesh, double p_time) {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL(multimesh);
	ERR_FAIL_NULL(multimesh->animation);
	multimesh->animation->time = p_time;
	multimesh->animation->written = false;
	multimesh->animation->cards_written = false;
}

double MeshStorage::multimesh_get_animation_time(RID p_multimesh) const {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL_V(multimesh, 0.0);
	return multimesh->animation ? multimesh->animation->time : 0.0;
}

void MeshStorage::multimesh_set_animation_speed(RID p_multimesh, float p_speed) {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL(multimesh);
	ERR_FAIL_NULL(multimesh->animation);
	multimesh->animation->speed = p_speed;
}

int MeshStorage::multimesh_get_animation_posed_count(RID p_multimesh) const {
	const MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL_V(multimesh, 0);
	return multimesh->animation ? multimesh->animation->posed_count : 0;
}

float MeshStorage::multimesh_get_animation_scale(RID p_multimesh) const {
	const MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	return multimesh && multimesh->animation ? multimesh->animation->schedule.get_largest_scale() : 1.0f;
}

void MeshStorage::_multimesh_free_animation_cards(MultiMesh *multimesh) {
	MultiMesh::BakedAnimation *a = multimesh->animation;
	if (MultiMesh *cards = multimesh_owner.get_or_null(a->cards)) {
		cards->cards_of = RID();
	}
	if (a->clip_poses_buffer.is_valid()) {
		RD::get_singleton()->free_rid(a->clip_poses_buffer); // Frees cards_set with it.
	}
	a->cards = RID();
	a->clip_poses.clear();
	a->clip_poses_buffer = RID();
	a->cards_set = RID();
	a->cards_written = false;
}

// The cards stand where the figures do: in the same frame, or a crowd that appears lacks them for one.
void MeshStorage::_multimesh_fit_animation_cards(MultiMesh *multimesh) {
	const MultiMesh::BakedAnimation *a = multimesh->animation;
	MultiMesh *cards = multimesh_owner.get_or_null(a->cards);
	if (cards && cards->custom_aabb == AABB() && cards->aabb != a->aabb) {
		cards->aabb = a->aabb;
		cards->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_AABB);
	}
}

RID MeshStorage::multimesh_get_animation_cards(RID p_multimesh) const {
	const MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	return multimesh && multimesh->animation && multimesh_owner.owns(multimesh->animation->cards) ? multimesh->animation->cards : RID();
}

void MeshStorage::multimesh_set_animation_cards(RID p_multimesh, RID p_cards, const Vector<int> &p_clip_poses) {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	if (multimesh == nullptr || multimesh->animation == nullptr) {
		return; // Nothing plays: no cards to take off, or to put on.
	}
	_multimesh_free_animation_cards(multimesh);
	MultiMesh *cards = multimesh_owner.get_or_null(p_cards);
	if (cards == nullptr) {
		return;
	}
	MultiMesh::BakedAnimation *a = multimesh->animation;
	ERR_FAIL_COND_MSG(p_clip_poses.size() != int(a->clip_count) * 2, vformat("The impostor holds poses of %d clips, the baked animation has %d: bake it again.", p_clip_poses.size() / 2, a->clip_count));
	for (uint32_t i = 0; i < a->clip_count; i++) {
		ERR_FAIL_COND(p_clip_poses[i * 2] < 0 || p_clip_poses[i * 2 + 1] < 1);
	}
	cards->cards_of = p_multimesh;
	a->cards = p_cards;
	a->clip_poses = p_clip_poses;
	a->clip_poses_buffer = RD::get_singleton()->storage_buffer_create(p_clip_poses.size() * sizeof(int), p_clip_poses.span().reinterpret<uint8_t>());
	RD::get_singleton()->set_resource_name(a->clip_poses_buffer, "MultiMesh impostor poses");
	_multimesh_fit_animation_cards(multimesh);
}

// Readies this frame's pass over the cards of a crowd's figures. False: nothing to write.
bool MeshStorage::_multimesh_animation_cards_pass(MultiMesh *multimesh, uint32_t p_figures, uint64_t p_frame, bool p_uses_motion_vectors, MultiMeshAnimationShader::PushConstant &r_push_constant) {
	MultiMesh::BakedAnimation *a = multimesh->animation;
	MultiMesh *cards = multimesh_owner.get_or_null(a->cards);
	const uint32_t figures = MIN(p_figures, a->instance_count);
	if (cards == nullptr || figures == 0 || cards->buffer.is_null() || uint32_t(cards->instances) < figures) {
		return false;
	}
	_multimesh_fit_animation_cards(multimesh); // Allocated again, or its custom box taken off.
	if (a->cards_written && a->cards_set_records == cards->buffer && a->cards_figures == figures) {
		return false;
	}
	ERR_FAIL_COND_V(cards->xform_format != RSE::MULTIMESH_TRANSFORM_3D || !cards->uses_colors || !cards->uses_custom_data, false);
	if (p_uses_motion_vectors) {
		_multimesh_enable_motion_vectors(cards);
	}
	if (cards->motion_vectors_enabled && cards->motion_vectors_last_change != p_frame) {
		cards->motion_vectors_previous_offset = cards->motion_vectors_current_offset;
		cards->motion_vectors_current_offset = cards->instances - cards->motion_vectors_current_offset;
		cards->motion_vectors_last_change = p_frame;
	}
	if (a->cards_set.is_null() || a->cards_set_records != cards->buffer || !RD::get_singleton()->uniform_set_is_valid(a->cards_set)) {
		Vector<RD::Uniform> uniforms;
		const RID ids[6] = { cards->buffer, a->frames, a->clips, a->instances, a->clip_poses_buffer, a->previous_placements.is_valid() ? a->previous_placements : a->instances };
		for (uint32_t i = 0; i < 6; i++) {
			if (i != 1) { // They have no bones.
				uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, i, ids[i]));
			}
		}
		a->cards_set = RD::get_singleton()->uniform_set_create(uniforms, multimesh_animation_shader.cards_shader, 0);
		a->cards_set_records = cards->buffer;
	}
	r_push_constant = {};
	r_push_constant.instance_count = figures;
	r_push_constant.bone_count = a->bone_count;
	r_push_constant.clip_count = a->clip_count;
	r_push_constant.record_base = cards->motion_vectors_current_offset;
	r_push_constant.time = float(a->time);
	r_push_constant.previous_base = cards->motion_vectors_previous_offset;
	r_push_constant.fraction = a->interpolated ? a->fraction : 1.0f;
	cards->buffer_set = true;
	cards->records_version++;
	cards->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_MULTIMESH_DATA);
	a->cards_written = true;
	a->cards_figures = figures;
	return true;
}

void MeshStorage::multimesh_set_animation_views(RID p_multimesh, const LocalVector<MultiMeshPoseSchedule::View> &p_views, float p_threshold) {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	if (multimesh && multimesh->animation) {
		multimesh->animation->schedule.set_views(p_views, p_threshold);
	}
}

// The box each bone skins in the mesh's space, over the surfaces. A negative size: none. Empty when no surface has them.
LocalVector<AABB> MeshStorage::_mesh_get_bone_aabbs(const Mesh *p_mesh) {
	LocalVector<AABB> boxes;
	for (uint32_t i = 0; p_mesh && i < p_mesh->surface_count; i++) {
		const Vector<AABB> &surface_boxes = p_mesh->surfaces[i]->bone_aabbs;
		while (boxes.size() < uint32_t(surface_boxes.size())) {
			boxes.push_back(AABB(Vector3(), Vector3(-1, -1, -1)));
		}
		for (int b = 0; b < surface_boxes.size(); b++) {
			if (surface_boxes[b].size.x >= 0.0f) {
				boxes[b] = boxes[b].size.x >= 0.0f ? boxes[b].merge(surface_boxes[b]) : surface_boxes[b];
			}
		}
	}
	return boxes;
}

void MeshStorage::_update_animated_multimeshes() {
	if (animated_multimeshes.is_empty()) {
		return;
	}
	const uint64_t frame = RSG::rasterizer->get_frame_number();
	if (animated_multimeshes_frame == frame) {
		return; // update_dirty_resources() runs for the scene and the canvas.
	}
	animated_multimeshes_frame = frame;
	const double delta = RSG::rasterizer->get_frame_delta_time();
	const bool uses_motion_vectors = (RSG::viewport->get_num_viewports_with_motion_vectors() > 0) || (RendererCompositorStorage::get_singleton()->get_num_compositor_effects_with_motion_vectors() > 0);

	RD *rd = RD::get_singleton();
	struct Pass {
		RID uniform_set;
		MultiMeshAnimationShader::PushConstant push_constant = {};
		bool cards = false; // Of their far figures, one record each.
	};
	LocalVector<Pass> passes; // Buffers are made and written before the compute list opens.
	for (const RID &rid : animated_multimeshes) {
		MultiMesh *multimesh = multimesh_owner.get_or_null(rid);
		if (multimesh == nullptr || multimesh->animation == nullptr) {
			continue;
		}
		MultiMesh::BakedAnimation *a = multimesh->animation;
		if (a->frame != UINT64_MAX && a->speed != 0.0f) {
			a->time += delta * double(a->speed);
			a->written = false;
			a->cards_written = false;
		}
		if (multimesh->mesh.is_valid()) {
			// The cull places the mesh's box with each instance's first bone record, which the animation moves with that
			// bone: grow it by the most any baked pose (the bake's bounds) reaches past that box, in that bone's space.
			// Measured here, on the render thread before culling, since the cull reads it from worker threads.
			const AABB mesh_aabb = mesh_get_aabb(multimesh->mesh, RID());
			if (a->cull_margin < 0.0f || a->margin_mesh_aabb != mesh_aabb) {
				float margin = 0.0f;
				for (const Transform3D &root : a->root_frames) {
					const AABB b = root.affine_inverse().xform(a->bounds);
					for (int axis = 0; axis < 3; axis++) {
						margin = MAX(margin, float(mesh_aabb.position[axis] - b.position[axis]));
						margin = MAX(margin, float((b.position[axis] + b.size[axis]) - (mesh_aabb.position[axis] + mesh_aabb.size[axis])));
					}
				}
				a->cull_margin = margin;
				a->margin_mesh_aabb = mesh_aabb;
				a->schedule.measure(_mesh_get_bone_aabbs(mesh_owner.get_or_null(multimesh->mesh)));
			}
		}
		a->posed_count = 0;
		const bool new_records = a->uniform_set_records != multimesh->buffer;
		const uint32_t figures = multimesh->visible_instances >= 0 ? MIN(a->instance_count, Math::division_round_up(uint32_t(multimesh->visible_instances), a->bone_count)) : a->instance_count;
		Pass cards;
		if (_multimesh_animation_cards_pass(multimesh, figures, frame, uses_motion_vectors, cards.push_constant)) {
			cards.uniform_set = a->cards_set;
			cards.cards = true;
			passes.push_back(cards);
		}
		if ((a->written && !new_records && a->figure_count == figures) || a->instance_count == 0 || a->clip_count == 0 || multimesh->buffer.is_null()) {
			continue;
		}
		if (multimesh->xform_format != RSE::MULTIMESH_TRANSFORM_3D || !multimesh->uses_colors || !multimesh->uses_custom_data || multimesh->bones_per_instance != a->bone_count || uint64_t(multimesh->instances) < uint64_t(a->instance_count) * a->bone_count) {
			ERR_PRINT_ONCE(vformat("Animated MultiMesh: needs TRANSFORM_3D with colors and custom data, bones_per_instance = %d and %d records.", a->bone_count, a->instance_count * a->bone_count));
			continue;
		}
		const uint32_t threads = a->instance_count * a->bone_count;
		ERR_CONTINUE_MSG(Math::division_round_up(threads, 64u) > 65535u, "Animated MultiMesh: too many bone records for one dispatch.");

		if (uses_motion_vectors) {
			_multimesh_enable_motion_vectors(multimesh);
		}
		if (new_records || a->uniform_set_records != multimesh->buffer) {
			a->schedule.invalidate();
		}
		// With two halves, a figure not posed again has its pose copied once to the half that is a frame behind.
		a->written = a->schedule.select(a->time, frame, multimesh->motion_vectors_enabled, figures, a->poses);
		a->figure_count = figures;
		a->frame = frame;
		if (multimesh->custom_aabb == AABB() && multimesh->aabb != a->aabb) {
			multimesh->aabb = a->aabb; // multimesh_allocate_data() after the instances were set.
			multimesh->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_AABB);
		}
		if (a->poses.is_empty()) {
			continue; // Both halves hold every figure's pose.
		}
		a->posed_count = a->poses.size();
		bool in_order = a->poses.size() == figures;
		bool new_poses = false;
		for (uint32_t i = 0; i < a->poses.size(); i++) {
			const bool copy = a->poses[i] & MultiMeshPoseSchedule::COPY_FLAG;
			new_poses = new_poses || !copy;
			in_order = in_order && !copy;
		}
		if (multimesh->motion_vectors_enabled && multimesh->motion_vectors_last_change != frame) {
			// The half written last becomes the previous frame, whenever that was (a paused crowd kept its pose there).
			multimesh->motion_vectors_previous_offset = multimesh->motion_vectors_current_offset;
			multimesh->motion_vectors_current_offset = multimesh->instances - multimesh->motion_vectors_current_offset;
			multimesh->motion_vectors_last_change = frame;
		}

		if (a->pose_list_capacity < a->instance_count) {
			if (a->pose_list.is_valid()) {
				rd->free_rid(a->pose_list); // Frees uniform_set with it.
			}
			a->pose_list = rd->storage_buffer_create(a->instance_count * sizeof(uint32_t));
			rd->set_resource_name(a->pose_list, "MultiMesh figures to pose");
			a->pose_list_capacity = a->instance_count;
			a->uniform_set = RID();
		}
		if (!in_order) {
			rd->buffer_update(a->pose_list, 0, a->poses.size() * sizeof(uint32_t), a->poses.ptr());
		}
		if (a->uniform_set.is_null() || a->uniform_set_records != multimesh->buffer || !rd->uniform_set_is_valid(a->uniform_set)) {
			Vector<RD::Uniform> uniforms;
			const RID ids[6] = { multimesh->buffer, a->frames, a->clips, a->instances, a->pose_list, a->previous_placements.is_valid() ? a->previous_placements : a->instances };
			for (uint32_t i = 0; i < 6; i++) {
				RD::Uniform u;
				u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
				u.binding = i;
				u.append_id(ids[i]);
				uniforms.push_back(u);
			}
			a->uniform_set = rd->uniform_set_create(uniforms, multimesh_animation_shader.version_shader, 0);
			a->uniform_set_records = multimesh->buffer;
		}

		Pass pass;
		pass.uniform_set = a->uniform_set;
		pass.push_constant.instance_count = a->instance_count;
		pass.push_constant.bone_count = a->bone_count;
		pass.push_constant.clip_count = a->clip_count;
		pass.push_constant.record_base = multimesh->motion_vectors_current_offset;
		pass.push_constant.time = float(a->time);
		pass.push_constant.previous_base = multimesh->motion_vectors_previous_offset;
		pass.push_constant.pose_count = a->poses.size();
		pass.push_constant.use_list = in_order ? 0 : 1;
		pass.push_constant.fraction = a->interpolated ? a->fraction : 1.0f;
		passes.push_back(pass);

		multimesh->buffer_set = true;
		if (new_poses) {
			multimesh->records_version++;
			multimesh->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_MULTIMESH_DATA);
		}
	}
	if (passes.is_empty()) {
		return;
	}
	RD::ComputeListID compute_list = rd->compute_list_begin();
	for (const Pass &pass : passes) {
		rd->compute_list_bind_compute_pipeline(compute_list, pass.cards ? multimesh_animation_shader.cards_pipeline : multimesh_animation_shader.pipeline);
		rd->compute_list_bind_uniform_set(compute_list, pass.uniform_set, 0);
		rd->compute_list_set_push_constant(compute_list, &pass.push_constant, sizeof(pass.push_constant));
		rd->compute_list_dispatch_threads(compute_list, pass.cards ? pass.push_constant.instance_count : pass.push_constant.pose_count * pass.push_constant.bone_count, 1, 1);
	}
	rd->compute_list_end();
}

RID MeshStorage::multimesh_get_cull_compute_set(RID p_multimesh, RID p_shader, uint32_t p_set) {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	if (multimesh == nullptr || !multimesh->buffer.is_valid()) {
		return RID();
	}
	if (multimesh->cull_compute_set.is_valid() && RD::get_singleton()->uniform_set_is_valid(multimesh->cull_compute_set)) {
		return multimesh->cull_compute_set;
	}
	Vector<RD::Uniform> uniforms;
	RD::Uniform u;
	u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
	u.binding = 0;
	u.append_id(multimesh->buffer);
	uniforms.push_back(u);
	RD::Uniform us;
	us.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
	us.binding = 1;
	us.append_id(multimesh->state_buffer.is_valid() ? multimesh->state_buffer : instance_state_dummy_buffer);
	uniforms.push_back(us);
	multimesh->cull_compute_set = RD::get_singleton()->uniform_set_create(uniforms, p_shader, p_set);
	return multimesh->cull_compute_set;
}

RID MeshStorage::multimesh_get_3d_assembly_uniform_set(RID p_multimesh, RID p_part, RID p_shader, uint32_t p_set) const {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	const MultiMesh *part = multimesh_owner.get_or_null(p_part);
	if (multimesh == nullptr || part == nullptr || !multimesh->buffer.is_valid() || !part->buffer.is_valid()) {
		return RID();
	}
	const RID *found = multimesh->assembly_uniform_sets.getptr(p_part);
	if (found && RD::get_singleton()->uniform_set_is_valid(*found)) {
		return *found;
	}
	Vector<RD::Uniform> uniforms;
	RD::Uniform u;
	u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
	u.binding = 0;
	u.append_id(multimesh->buffer);
	uniforms.push_back(u);
	RD::Uniform us;
	us.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
	us.binding = 1;
	us.append_id(multimesh->state_buffer.is_valid() ? multimesh->state_buffer : instance_state_dummy_buffer);
	uniforms.push_back(us);
	RD::Uniform ua;
	ua.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
	ua.binding = 2;
	ua.append_id(part->buffer);
	uniforms.push_back(ua);
	const RID set = RD::get_singleton()->uniform_set_create(uniforms, p_shader, p_set);
	multimesh->assembly_uniform_sets[p_part] = set;
	return set;
}

uint32_t MeshStorage::multimesh_get_assembly_word(RID p_part) const {
	const MultiMesh *part = multimesh_owner.get_or_null(p_part);
	if (part == nullptr || !part->buffer.is_valid() || part->xform_format != RSE::MULTIMESH_TRANSFORM_3D || part->indirect) {
		return 0;
	}
	// The shaders read the first half of the buffer (static records: a part MultiMesh with motion vectors holds the
	// same records in both halves once settled).
	const uint32_t records = multimesh_get_instances_to_draw(p_part);
	const uint32_t stride = part->stride_cache / 4;
	if (records == 0 || records >= (1u << 24) || stride > 7) {
		return 0;
	}
	return records | (stride << 24) | (part->uses_colors ? (1u << 27) : 0) | (part->uses_custom_data ? (1u << 28) : 0);
}

bool MeshStorage::multimesh_get_draw_buffers(RID p_multimesh, RID &r_records, RID &r_states) const {
	const MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	if (multimesh == nullptr || !multimesh->buffer.is_valid()) {
		return false;
	}
	r_records = multimesh->buffer;
	r_states = multimesh->state_buffer.is_valid() ? multimesh->state_buffer : instance_state_dummy_buffer;
	return true;
}

bool MeshStorage::multimesh_get_cull_buffers(RID p_multimesh, RID &r_records, RID &r_states, uint32_t &r_records_vec4s, uint32_t &r_states_vec4s) const {
	const MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	if (multimesh == nullptr || !multimesh->buffer.is_valid()) {
		return false;
	}
	r_records = multimesh->buffer;
	r_states = multimesh->state_buffer;
	const uint32_t instances = uint32_t(multimesh->instances);
	r_records_vec4s = instances * multimesh->stride_cache / 4 * (multimesh->motion_vectors_enabled ? 2 : 1);
	r_states_vec4s = multimesh->state_buffer.is_valid() ? _multimesh_state_vec4s(multimesh) : 0;
	return true;
}

RID MeshStorage::multimesh_get_instance_state_compute_set(RID p_multimesh, RID p_shader, uint32_t p_set) {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	if (multimesh == nullptr || !multimesh->state_buffer.is_valid() || !multimesh->buffer.is_valid()) {
		return RID();
	}
	if (multimesh->state_compute_set.is_valid() && RD::get_singleton()->uniform_set_is_valid(multimesh->state_compute_set)) {
		return multimesh->state_compute_set;
	}
	Vector<RD::Uniform> uniforms;
	RD::Uniform u;
	u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
	u.binding = 0;
	u.append_id(multimesh->buffer);
	uniforms.push_back(u);
	RD::Uniform us;
	us.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
	us.binding = 1;
	us.append_id(multimesh->state_buffer);
	uniforms.push_back(us);
	multimesh->state_compute_set = RD::get_singleton()->uniform_set_create(uniforms, p_shader, p_set);
	return multimesh->state_compute_set;
}

void MeshStorage::_multimesh_enable_motion_vectors(MultiMesh *multimesh) {
	if (multimesh->motion_vectors_enabled) {
		return;
	}

	multimesh->motion_vectors_enabled = true;

	multimesh->motion_vectors_current_offset = 0;
	multimesh->motion_vectors_previous_offset = 0;
	multimesh->motion_vectors_last_change = -1;

	if (!multimesh->data_cache.is_empty()) {
		multimesh->data_cache.append_array(multimesh->data_cache);
	}

	uint32_t buffer_size = multimesh->instances * multimesh->stride_cache * sizeof(float);
	uint32_t new_buffer_size = buffer_size * 2;
	BitField<RD::BufferCreationBits> mm_mv_flags = 0;
	if (RD::get_singleton()->has_feature(RD::SUPPORTS_BUFFER_DEVICE_ADDRESS)) {
		mm_mv_flags.set_flag(RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT);
	}
	RID new_buffer = RD::get_singleton()->storage_buffer_create(new_buffer_size, {}, 0, mm_mv_flags);
	RD::get_singleton()->set_resource_name(new_buffer, "MultiMesh records");
	if (multimesh->buffer_pending) {
		multimesh->buffer_pending = false;
		if (multimesh->data_cache.is_empty()) {
			RD::get_singleton()->buffer_clear(new_buffer, 0, new_buffer_size);
		}
		perf_feature_add(PERF_MULTIMESH_BUFFERS_MADE_ONCE, 1);
	}

	if (multimesh->buffer_set && multimesh->data_cache.is_empty()) {
		// If the buffer was set but there's no data cached in the CPU, we copy the buffer directly on the GPU.
		RD::get_singleton()->buffer_copy(multimesh->buffer, new_buffer, 0, 0, buffer_size);
		RD::get_singleton()->buffer_copy(multimesh->buffer, new_buffer, 0, buffer_size, buffer_size);
	} else if (!multimesh->data_cache.is_empty()) {
		// Simply upload the data cached in the CPU, which should already be doubled in size.
		ERR_FAIL_COND(multimesh->data_cache.size() * sizeof(float) != size_t(new_buffer_size));
		RD::get_singleton()->buffer_update(new_buffer, 0, new_buffer_size, multimesh->data_cache.ptr());
	}

	if (multimesh->buffer.is_valid()) {
		RD::get_singleton()->free_rid(multimesh->buffer);
	}

	multimesh->buffer = new_buffer;
	multimesh->uniform_set_3d = RID(); // Cleared by dependency.

	// Invalidate any references to the buffer that was released and the uniform set that was pointing to it.
	multimesh->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_MULTIMESH);
}

void MeshStorage::_multimesh_get_motion_vectors_offsets(RID p_multimesh, uint32_t &r_current_offset, uint32_t &r_prev_offset) {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL(multimesh);
	r_current_offset = multimesh->motion_vectors_current_offset;
	// Read-only, so render planning can call it from worker threads; the stored offset is reassigned before its next use.
	r_prev_offset = _multimesh_uses_motion_vectors(multimesh) ? multimesh->motion_vectors_previous_offset : multimesh->motion_vectors_current_offset;
}

bool MeshStorage::_multimesh_uses_motion_vectors_offsets(RID p_multimesh) {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL_V(multimesh, false);
	return _multimesh_uses_motion_vectors(multimesh);
}

int MeshStorage::_multimesh_get_instance_count(RID p_multimesh) const {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL_V(multimesh, 0);
	return multimesh->instances;
}

void MeshStorage::_multimesh_set_mesh(RID p_multimesh, RID p_mesh) {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL(multimesh);
	if (multimesh->mesh == p_mesh) {
		return;
	}
	multimesh->mesh = p_mesh;
	if (multimesh->animation) {
		multimesh->animation->cull_margin = -1.0f; // Of the last mesh, as its bones' boxes.
	}

	if (multimesh->indirect) {
		Mesh *mesh = mesh_owner.get_or_null(p_mesh);
		ERR_FAIL_NULL(mesh);
		if (mesh->surface_count > 0) {
			if (multimesh->command_buffer.is_valid()) {
				RD::get_singleton()->free_rid(multimesh->command_buffer);
			}

			Vector<uint8_t> newVector;
			newVector.resize_initialized(sizeof(uint32_t) * INDIRECT_MULTIMESH_COMMAND_STRIDE * mesh->surface_count);

			for (uint32_t i = 0; i < mesh->surface_count; i++) {
				// The commands count the full mesh's indices.
				uint32_t count = _levels_leave(mesh, i) ? mesh_surface_get_vertices_drawn_count(mesh->surfaces[i]) : 0;
				newVector.set(i * sizeof(uint32_t) * INDIRECT_MULTIMESH_COMMAND_STRIDE, static_cast<uint8_t>(count));
				newVector.set(i * sizeof(uint32_t) * INDIRECT_MULTIMESH_COMMAND_STRIDE + 1, static_cast<uint8_t>(count >> 8));
				newVector.set(i * sizeof(uint32_t) * INDIRECT_MULTIMESH_COMMAND_STRIDE + 2, static_cast<uint8_t>(count >> 16));
				newVector.set(i * sizeof(uint32_t) * INDIRECT_MULTIMESH_COMMAND_STRIDE + 3, static_cast<uint8_t>(count >> 24));
			}

			RID newBuffer = RD::get_singleton()->storage_buffer_create(sizeof(uint32_t) * INDIRECT_MULTIMESH_COMMAND_STRIDE * mesh->surface_count, newVector, RD::STORAGE_BUFFER_USAGE_DISPATCH_INDIRECT);
			multimesh->command_buffer = newBuffer;
			RD::get_singleton()->set_resource_name(newBuffer, "MultiMesh indirect commands");
		}
	}

	if (multimesh->instances == 0) {
		return;
	}

	if (multimesh->data_cache.size()) {
		//we have a data cache, just mark it dirt
		_multimesh_mark_all_dirty(multimesh, false, true);
	} else if (multimesh->instances) {
		//need to re-create AABB unfortunately, calling this has a penalty
		if (multimesh->buffer_set) {
			Vector<uint8_t> buffer = RD::get_singleton()->buffer_get_data(multimesh->buffer);
			const uint8_t *r = buffer.ptr() + multimesh->motion_vectors_current_offset * multimesh->stride_cache * sizeof(float);
			const float *data = reinterpret_cast<const float *>(r);
			_multimesh_re_create_aabb(multimesh, data, multimesh->instances);
		}
	}

	multimesh->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_MESH);
}

#define MULTIMESH_DIRTY_REGION_SIZE 512

void MeshStorage::_multimesh_make_local(MultiMesh *multimesh) const {
	if (multimesh->data_cache.size() > 0) {
		return; //already local
	}

	// this means that the user wants to load/save individual elements,
	// for this, the data must reside on CPU, so just copy it there.
	uint32_t buffer_size = multimesh->instances * multimesh->stride_cache;
	if (multimesh->motion_vectors_enabled) {
		buffer_size *= 2;
	}
	multimesh->data_cache.resize(buffer_size);
	{
		float *w = multimesh->data_cache.ptrw();

		if (multimesh->buffer_set) {
			Vector<uint8_t> buffer = RD::get_singleton()->buffer_get_data(multimesh->buffer);
			{
				const uint8_t *r = buffer.ptr();
				memcpy(w, r, buffer.size());
			}
		} else {
			multimesh->blank_frame = RSG::rasterizer->get_frame_number();
			memset(w, 0, buffer_size * sizeof(float));
		}
	}
	uint32_t data_cache_dirty_region_count = Math::division_round_up(multimesh->instances, MULTIMESH_DIRTY_REGION_SIZE);
	multimesh->data_cache_dirty_regions = memnew_arr(bool, data_cache_dirty_region_count);
	memset(multimesh->data_cache_dirty_regions, 0, data_cache_dirty_region_count * sizeof(bool));
	multimesh->data_cache_dirty_region_count = 0;

	multimesh->previous_data_cache_dirty_regions = memnew_arr(bool, data_cache_dirty_region_count);
	memset(multimesh->previous_data_cache_dirty_regions, 0, data_cache_dirty_region_count * sizeof(bool));
	multimesh->previous_data_cache_dirty_region_count = 0;
}

void MeshStorage::_multimesh_update_motion_vectors_data_cache(MultiMesh *multimesh) {
	ERR_FAIL_COND(multimesh->data_cache.is_empty());

	if (!multimesh->motion_vectors_enabled) {
		return;
	}

	uint32_t frame = RSG::rasterizer->get_frame_number();
	if (multimesh->blank_frame == frame) {
		return; // Its first records: a new grass tile has no place it comes from.
	}
	if (multimesh->motion_vectors_last_change != frame) {
		multimesh->motion_vectors_previous_offset = multimesh->motion_vectors_current_offset;
		multimesh->motion_vectors_current_offset = multimesh->instances - multimesh->motion_vectors_current_offset;
		multimesh->motion_vectors_last_change = frame;

		if (multimesh->previous_data_cache_dirty_region_count > 0) {
			uint8_t *data = (uint8_t *)multimesh->data_cache.ptrw();
			uint32_t current_ofs = multimesh->motion_vectors_current_offset * multimesh->stride_cache * sizeof(float);
			uint32_t previous_ofs = multimesh->motion_vectors_previous_offset * multimesh->stride_cache * sizeof(float);
			uint32_t visible_instances = multimesh->visible_instances >= 0 ? multimesh->visible_instances : multimesh->instances;
			uint32_t visible_region_count = visible_instances == 0 ? 0 : Math::division_round_up(visible_instances, (uint32_t)MULTIMESH_DIRTY_REGION_SIZE);
			uint32_t region_size = multimesh->stride_cache * MULTIMESH_DIRTY_REGION_SIZE * sizeof(float);
			uint32_t size = multimesh->stride_cache * (uint32_t)multimesh->instances * (uint32_t)sizeof(float);
			for (uint32_t i = 0; i < visible_region_count; i++) {
				if (multimesh->previous_data_cache_dirty_regions[i]) {
					uint32_t offset = i * region_size;
					memcpy(data + current_ofs + offset, data + previous_ofs + offset, MIN(region_size, size - offset));
				}
			}
		}
	}
}

bool MeshStorage::_multimesh_uses_motion_vectors(MultiMesh *multimesh) {
	return (RSG::rasterizer->get_frame_number() - multimesh->motion_vectors_last_change) < 2;
}

void MeshStorage::_multimesh_mark_dirty(MultiMesh *multimesh, int p_index, bool p_aabb) {
	uint32_t region_index = p_index / MULTIMESH_DIRTY_REGION_SIZE;
#ifdef DEBUG_ENABLED
	uint32_t data_cache_dirty_region_count = Math::division_round_up(multimesh->instances, MULTIMESH_DIRTY_REGION_SIZE);
	ERR_FAIL_UNSIGNED_INDEX(region_index, data_cache_dirty_region_count); //bug
#endif
	if (!multimesh->data_cache_dirty_regions[region_index]) {
		multimesh->data_cache_dirty_regions[region_index] = true;
		multimesh->data_cache_dirty_region_count++;
	}

	if (p_aabb) {
		multimesh->aabb_dirty = true;
	}

	if (!multimesh->dirty) {
		multimesh->dirty_list = multimesh_dirty_list;
		multimesh_dirty_list = multimesh;
		multimesh->dirty = true;
	}
}

void MeshStorage::_multimesh_mark_all_dirty(MultiMesh *multimesh, bool p_data, bool p_aabb) {
	if (p_data) {
		uint32_t data_cache_dirty_region_count = Math::division_round_up(multimesh->instances, MULTIMESH_DIRTY_REGION_SIZE);

		for (uint32_t i = 0; i < data_cache_dirty_region_count; i++) {
			if (!multimesh->data_cache_dirty_regions[i]) {
				multimesh->data_cache_dirty_regions[i] = true;
				multimesh->data_cache_dirty_region_count++;
			}
		}
	}

	if (p_aabb) {
		multimesh->aabb_dirty = true;
	}

	if (!multimesh->dirty) {
		multimesh->dirty_list = multimesh_dirty_list;
		multimesh_dirty_list = multimesh;
		multimesh->dirty = true;
	}
}

void MeshStorage::_multimesh_re_create_aabb(MultiMesh *multimesh, const float *p_data, int p_instances) {
	ERR_FAIL_COND(multimesh->mesh.is_null());
	const AABB mesh_aabb = mesh_get_aabb(multimesh->mesh);
	const bool boxed = multimesh->custom_aabb == AABB();
	if (multimesh->xform_format == RSE::MULTIMESH_TRANSFORM_3D) {
		// One pass with the box as its middle and half size: this runs every frame for each MultiMesh whose records move
		// (falling leaves: thousands of records).
		const Vector3 half = mesh_aabb.size * real_t(0.5);
		const Vector3 middle = mesh_aabb.position + half;
		real_t reach_sq = 0.0;
		real_t scale_sq = 0.0;
		bool used = false;
		Vector3 lo;
		Vector3 hi;
		for (int i = 0; i < p_instances; i++) {
			const float *d = p_data + multimesh->stride_cache * i;
			const Vector3 x(d[0], d[4], d[8]);
			const Vector3 y(d[1], d[5], d[9]);
			const Vector3 z(d[2], d[6], d[10]);
			scale_sq = MAX(scale_sq, MAX(x.length_squared(), MAX(y.length_squared(), z.length_squared())));
			if (!used && scale_sq > real_t(0.0)) {
				used = true;
				multimesh->used_origin = Vector3(d[3], d[7], d[11]);
			}
			const Vector3 m = x * middle.x + y * middle.y + z * middle.z;
			const Vector3 u = x * half.x;
			const Vector3 v = y * half.y;
			const Vector3 w = z * half.z;
			// No corner is farther than this, and for axes at right angles one is just as far. The corners themselves are
			// tried only when it passes the farthest so far (by more than rounding).
			const real_t bound_sq = m.length_squared() + u.length_squared() + v.length_squared() + w.length_squared() + real_t(2.0) * (Math::abs(m.dot(u)) + Math::abs(m.dot(v)) + Math::abs(m.dot(w)) + Math::abs(u.dot(v)) + Math::abs(u.dot(w)) + Math::abs(v.dot(w)));
			if (bound_sq > reach_sq * real_t(1.00001)) {
				for (int c = 0; c < 8; c++) {
					reach_sq = MAX(reach_sq, (m + ((c & 1) ? u : -u) + ((c & 2) ? v : -v) + ((c & 4) ? w : -w)).length_squared());
				}
			}
			if (boxed) {
				const Vector3 at = m + Vector3(d[3], d[7], d[11]);
				const Vector3 ext = u.abs() + v.abs() + w.abs();
				lo = i == 0 ? at - ext : lo.min(at - ext);
				hi = i == 0 ? at + ext : hi.max(at + ext);
			}
		}
		// The farthest a record's mesh reaches from its origin, also with a custom box (thinned mesh parts grow by it:
		// multimesh_get_thinned_aabb()).
		multimesh->reach = Math::sqrt(reach_sq);
		multimesh->record_scale = Math::sqrt(scale_sq);
		if (boxed) {
			multimesh->aabb = AABB(lo, hi - lo);
		}
		return;
	}
	multimesh->reach = 0.0f;
	multimesh->record_scale = 0.0f;
	if (!boxed) {
		return;
	}
	AABB aabb;
	for (int i = 0; i < p_instances; i++) {
		const float *data = p_data + multimesh->stride_cache * i;
		Transform3D t;
		t.basis.rows[0][0] = data[0];
		t.basis.rows[0][1] = data[1];
		t.origin.x = data[3];
		t.basis.rows[1][0] = data[4];
		t.basis.rows[1][1] = data[5];
		t.origin.y = data[7];
		if (i == 0) {
			aabb = t.xform(mesh_aabb);
		} else {
			aabb.merge_with(t.xform(mesh_aabb));
		}
	}
	multimesh->aabb = aabb;
}

void MeshStorage::_multimesh_instance_set_transform(RID p_multimesh, int p_index, const Transform3D &p_transform) {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL(multimesh);
	ERR_FAIL_INDEX(p_index, multimesh->instances);
	ERR_FAIL_COND(multimesh->xform_format != RSE::MULTIMESH_TRANSFORM_3D);

	_multimesh_make_local(multimesh);

	bool uses_motion_vectors = (RSG::viewport->get_num_viewports_with_motion_vectors() > 0) || (RendererCompositorStorage::get_singleton()->get_num_compositor_effects_with_motion_vectors() > 0);
	if (uses_motion_vectors) {
		_multimesh_enable_motion_vectors(multimesh);
	}

	_multimesh_update_motion_vectors_data_cache(multimesh);

	{
		float *w = multimesh->data_cache.ptrw();

		float *dataptr = w + (multimesh->motion_vectors_current_offset + p_index) * multimesh->stride_cache;

		dataptr[0] = p_transform.basis.rows[0][0];
		dataptr[1] = p_transform.basis.rows[0][1];
		dataptr[2] = p_transform.basis.rows[0][2];
		dataptr[3] = p_transform.origin.x;
		dataptr[4] = p_transform.basis.rows[1][0];
		dataptr[5] = p_transform.basis.rows[1][1];
		dataptr[6] = p_transform.basis.rows[1][2];
		dataptr[7] = p_transform.origin.y;
		dataptr[8] = p_transform.basis.rows[2][0];
		dataptr[9] = p_transform.basis.rows[2][1];
		dataptr[10] = p_transform.basis.rows[2][2];
		dataptr[11] = p_transform.origin.z;
	}

	_multimesh_mark_dirty(multimesh, p_index, true);
}

void MeshStorage::_multimesh_instance_set_transform_2d(RID p_multimesh, int p_index, const Transform2D &p_transform) {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL(multimesh);
	ERR_FAIL_INDEX(p_index, multimesh->instances);
	ERR_FAIL_COND(multimesh->xform_format != RSE::MULTIMESH_TRANSFORM_2D);

	_multimesh_make_local(multimesh);
	_multimesh_update_motion_vectors_data_cache(multimesh);

	{
		float *w = multimesh->data_cache.ptrw();

		float *dataptr = w + (multimesh->motion_vectors_current_offset + p_index) * multimesh->stride_cache;

		dataptr[0] = p_transform.columns[0][0];
		dataptr[1] = p_transform.columns[1][0];
		dataptr[2] = 0;
		dataptr[3] = p_transform.columns[2][0];
		dataptr[4] = p_transform.columns[0][1];
		dataptr[5] = p_transform.columns[1][1];
		dataptr[6] = 0;
		dataptr[7] = p_transform.columns[2][1];
	}

	_multimesh_mark_dirty(multimesh, p_index, true);
}

void MeshStorage::_multimesh_instance_set_color(RID p_multimesh, int p_index, const Color &p_color) {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL(multimesh);
	ERR_FAIL_INDEX(p_index, multimesh->instances);
	ERR_FAIL_COND(!multimesh->uses_colors);

	_multimesh_make_local(multimesh);
	_multimesh_update_motion_vectors_data_cache(multimesh);

	{
		float *w = multimesh->data_cache.ptrw();

		float *dataptr = w + (multimesh->motion_vectors_current_offset + p_index) * multimesh->stride_cache + multimesh->color_offset_cache;

		dataptr[0] = p_color.r;
		dataptr[1] = p_color.g;
		dataptr[2] = p_color.b;
		dataptr[3] = p_color.a;
	}

	_multimesh_mark_dirty(multimesh, p_index, false);
}

void MeshStorage::_multimesh_instance_set_custom_data(RID p_multimesh, int p_index, const Color &p_color) {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL(multimesh);
	ERR_FAIL_INDEX(p_index, multimesh->instances);
	ERR_FAIL_COND(!multimesh->uses_custom_data);

	_multimesh_make_local(multimesh);
	_multimesh_update_motion_vectors_data_cache(multimesh);

	{
		float *w = multimesh->data_cache.ptrw();

		float *dataptr = w + (multimesh->motion_vectors_current_offset + p_index) * multimesh->stride_cache + multimesh->custom_data_offset_cache;

		dataptr[0] = p_color.r;
		dataptr[1] = p_color.g;
		dataptr[2] = p_color.b;
		dataptr[3] = p_color.a;
	}

	_multimesh_mark_dirty(multimesh, p_index, false);
}

RID MeshStorage::_multimesh_get_mesh(RID p_multimesh) const {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL_V(multimesh, RID());

	return multimesh->mesh;
}

Dependency *MeshStorage::multimesh_get_dependency(RID p_multimesh) const {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL_V(multimesh, nullptr);

	return &multimesh->dependency;
}

Transform3D MeshStorage::_multimesh_instance_get_transform(RID p_multimesh, int p_index) const {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL_V(multimesh, Transform3D());
	ERR_FAIL_INDEX_V(p_index, multimesh->instances, Transform3D());
	ERR_FAIL_COND_V(multimesh->xform_format != RSE::MULTIMESH_TRANSFORM_3D, Transform3D());

	_multimesh_make_local(multimesh);

	Transform3D t;
	{
		const float *r = multimesh->data_cache.ptr();

		const float *dataptr = r + (multimesh->motion_vectors_current_offset + p_index) * multimesh->stride_cache;

		t.basis.rows[0][0] = dataptr[0];
		t.basis.rows[0][1] = dataptr[1];
		t.basis.rows[0][2] = dataptr[2];
		t.origin.x = dataptr[3];
		t.basis.rows[1][0] = dataptr[4];
		t.basis.rows[1][1] = dataptr[5];
		t.basis.rows[1][2] = dataptr[6];
		t.origin.y = dataptr[7];
		t.basis.rows[2][0] = dataptr[8];
		t.basis.rows[2][1] = dataptr[9];
		t.basis.rows[2][2] = dataptr[10];
		t.origin.z = dataptr[11];
	}

	return t;
}

Transform2D MeshStorage::_multimesh_instance_get_transform_2d(RID p_multimesh, int p_index) const {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL_V(multimesh, Transform2D());
	ERR_FAIL_INDEX_V(p_index, multimesh->instances, Transform2D());
	ERR_FAIL_COND_V(multimesh->xform_format != RSE::MULTIMESH_TRANSFORM_2D, Transform2D());

	_multimesh_make_local(multimesh);

	Transform2D t;
	{
		const float *r = multimesh->data_cache.ptr();

		const float *dataptr = r + (multimesh->motion_vectors_current_offset + p_index) * multimesh->stride_cache;

		t.columns[0][0] = dataptr[0];
		t.columns[1][0] = dataptr[1];
		t.columns[2][0] = dataptr[3];
		t.columns[0][1] = dataptr[4];
		t.columns[1][1] = dataptr[5];
		t.columns[2][1] = dataptr[7];
	}

	return t;
}

Color MeshStorage::_multimesh_instance_get_color(RID p_multimesh, int p_index) const {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL_V(multimesh, Color());
	ERR_FAIL_INDEX_V(p_index, multimesh->instances, Color());
	ERR_FAIL_COND_V(!multimesh->uses_colors, Color());

	_multimesh_make_local(multimesh);

	Color c;
	{
		const float *r = multimesh->data_cache.ptr();

		const float *dataptr = r + (multimesh->motion_vectors_current_offset + p_index) * multimesh->stride_cache + multimesh->color_offset_cache;

		c.r = dataptr[0];
		c.g = dataptr[1];
		c.b = dataptr[2];
		c.a = dataptr[3];
	}

	return c;
}

Color MeshStorage::_multimesh_instance_get_custom_data(RID p_multimesh, int p_index) const {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL_V(multimesh, Color());
	ERR_FAIL_INDEX_V(p_index, multimesh->instances, Color());
	ERR_FAIL_COND_V(!multimesh->uses_custom_data, Color());

	_multimesh_make_local(multimesh);

	Color c;
	{
		const float *r = multimesh->data_cache.ptr();

		const float *dataptr = r + (multimesh->motion_vectors_current_offset + p_index) * multimesh->stride_cache + multimesh->custom_data_offset_cache;

		c.r = dataptr[0];
		c.g = dataptr[1];
		c.b = dataptr[2];
		c.a = dataptr[3];
	}

	return c;
}

void MeshStorage::_multimesh_set_buffer(RID p_multimesh, const Vector<float> &p_buffer) {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL(multimesh);
	ERR_FAIL_COND(p_buffer.size() != (multimesh->instances * (int)multimesh->stride_cache));

	bool used_motion_vectors = multimesh->motion_vectors_enabled;
	bool uses_motion_vectors = (RSG::viewport->get_num_viewports_with_motion_vectors() > 0) || (RendererCompositorStorage::get_singleton()->get_num_compositor_effects_with_motion_vectors() > 0);
	if (uses_motion_vectors) {
		_multimesh_enable_motion_vectors(multimesh);
	}

	// Its first records did not move: turning to the other half would count as motion for two frames, in which the path
	// tracer keeps no slot for a new cell of plants and writes a row for each of its copies.
	const bool first_records = !multimesh->buffer_set && multimesh->data_cache.is_empty();
	if (multimesh->motion_vectors_enabled && !first_records) {
		uint32_t frame = RSG::rasterizer->get_frame_number();

		if (multimesh->motion_vectors_last_change != frame) {
			multimesh->motion_vectors_previous_offset = multimesh->motion_vectors_current_offset;
			multimesh->motion_vectors_current_offset = multimesh->instances - multimesh->motion_vectors_current_offset;
			multimesh->motion_vectors_last_change = frame;
		}
	}

	_multimesh_make_buffer(multimesh); // Unless motion vectors made one of twice the size.
	{
		const float *r = p_buffer.ptr();
		RD::get_singleton()->buffer_update(multimesh->buffer, multimesh->motion_vectors_current_offset * multimesh->stride_cache * sizeof(float), p_buffer.size() * sizeof(float), r);
		if (multimesh->motion_vectors_enabled && !used_motion_vectors) {
			// Motion vectors were just enabled, and the other half of the buffer will be empty.
			// Need to ensure that both halves are filled for correct operation.
			RD::get_singleton()->buffer_update(multimesh->buffer, (multimesh->instances - multimesh->motion_vectors_current_offset) * multimesh->stride_cache * sizeof(float), p_buffer.size() * sizeof(float), r);
		}
		multimesh->buffer_set = true;
	}

	// rendering/pathtracing/multimesh_cache_cpu_transforms: keep a CPU mirror of the
	// transform buffer so the path tracer never needs a GPU->CPU readback.
	// Trade-off: CPU memory usage doubles for every MultiMesh that calls set_buffer().
	// A MultiMesh expanded into one TLAS entry per record (multimesh_set_rt_instanced) is read on the CPU by the path
	// tracer every build, so it keeps the mirror too: never a readback (a stall, and one made in the frame the buffer
	// was set, before the upload ran, read stale records: those instances vanished from the path tracer).
	static const bool keep_cpu_cache = GLOBAL_GET("rendering/pathtracing/multimesh_cache_cpu_transforms");
	if ((keep_cpu_cache || multimesh->rt_instanced) && multimesh->data_cache.size() == 0) {
		// Initialize the data cache from the data we already have on CPU.
		uint32_t cache_size = multimesh->instances * multimesh->stride_cache;
		if (multimesh->motion_vectors_enabled) {
			cache_size *= 2;
		}
		multimesh->data_cache.resize(cache_size);
		// Both motion vector halves start as p_buffer, so the first frame reads as no motion.
		float *w = multimesh->data_cache.ptrw();
		for (uint32_t ofs = 0; ofs < cache_size; ofs += p_buffer.size()) {
			memcpy(w + ofs, p_buffer.ptr(), p_buffer.size() * sizeof(float));
		}
		uint32_t region_count = Math::division_round_up((uint32_t)multimesh->instances, (uint32_t)MULTIMESH_DIRTY_REGION_SIZE);
		multimesh->data_cache_dirty_regions = memnew_arr(bool, region_count);
		memset(multimesh->data_cache_dirty_regions, 0, region_count * sizeof(bool));
		multimesh->data_cache_dirty_region_count = 0;
		multimesh->previous_data_cache_dirty_regions = memnew_arr(bool, region_count);
		memset(multimesh->previous_data_cache_dirty_regions, 0, region_count * sizeof(bool));
		multimesh->previous_data_cache_dirty_region_count = 0;
	}

	if (multimesh->data_cache.size()) {
		float *cache_data = multimesh->data_cache.ptrw();
		memcpy(cache_data + (multimesh->motion_vectors_current_offset * multimesh->stride_cache), p_buffer.ptr(), p_buffer.size() * sizeof(float));
		_multimesh_mark_all_dirty(multimesh, true, true); //update AABB
	} else if (multimesh->mesh.is_valid()) {
		//if we have a mesh set, we need to re-generate the AABB from the new data
		const float *data = p_buffer.ptr();

		if (multimesh->custom_aabb == AABB()) {
			_multimesh_re_create_aabb(multimesh, data, multimesh->instances);
			multimesh->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_AABB);
		}
	}
	multimesh->records_version++;
	multimesh->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_MULTIMESH_DATA);
}

// A range of records rewritten (multimesh_set_buffer_range(): draw blocks give a streamed tile's slots to another
// tile's plants). Both motion vector halves take them: the records do not move, and a slot given to another plant must
// not read the old one's transform as its previous frame (the per-record instance state reads that half too).
void MeshStorage::_multimesh_set_buffer_range(RID p_multimesh, int p_first_instance, const Vector<float> &p_buffer) {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL(multimesh);
	ERR_FAIL_COND(multimesh->stride_cache == 0 || multimesh->buffer.is_null());
	const uint32_t stride = multimesh->stride_cache;
	ERR_FAIL_COND(p_buffer.size() % stride != 0);
	const int count = p_buffer.size() / stride;
	ERR_FAIL_COND(p_first_instance < 0 || p_first_instance + count > multimesh->instances);
	ERR_FAIL_COND_MSG(!multimesh->buffer_set, "Set the whole buffer (multimesh_set_buffer()) before a range.");
	if (count == 0) {
		return;
	}
	bool uses_motion_vectors = (RSG::viewport->get_num_viewports_with_motion_vectors() > 0) || (RendererCompositorStorage::get_singleton()->get_num_compositor_effects_with_motion_vectors() > 0);
	if (uses_motion_vectors) {
		_multimesh_enable_motion_vectors(multimesh);
	}
	const uint32_t halves = multimesh->motion_vectors_enabled ? 2 : 1;
	const uint32_t bytes = p_buffer.size() * sizeof(float);
	for (uint32_t h = 0; h < halves; h++) {
		const uint32_t first = h * multimesh->instances + p_first_instance;
		RD::get_singleton()->buffer_update(multimesh->buffer, first * stride * sizeof(float), bytes, p_buffer.ptr());
		if (multimesh->data_cache.size() >= int((first + count) * stride)) {
			memcpy(multimesh->data_cache.ptrw() + first * stride, p_buffer.ptr(), bytes);
		}
	}
	if (multimesh->mesh.is_valid() && multimesh->custom_aabb == AABB()) {
		// Grown to the new records (never shrunk: the old ones are not known here without the CPU copy).
		const AABB old_aabb = multimesh->aabb;
		_multimesh_re_create_aabb(multimesh, p_buffer.ptr(), count);
		if (old_aabb != AABB()) {
			multimesh->aabb.merge_with(old_aabb);
		}
		multimesh->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_AABB);
	}
	multimesh->records_version++;
	multimesh->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_MULTIMESH_DATA);
}

RID MeshStorage::_multimesh_get_command_buffer_rd_rid(RID p_multimesh) const {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL_V(multimesh, RID());
	return multimesh->command_buffer;
}

RID MeshStorage::_multimesh_get_buffer_rd_rid(RID p_multimesh) const {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL_V(multimesh, RID());
	const_cast<MeshStorage *>(this)->_multimesh_make_buffer(multimesh);
	return multimesh->buffer;
}

// Records written on the GPU (through multimesh_get_buffer_rd_rid) are invisible to everything that
// reads the CPU side: the AABB, the path tracer's TLAS records of an expanded MultiMesh and its
// change tracking. This call tells the engine the first instance block was rewritten.
// - The block is copied over the second half when motion vectors keep two, so raster reads the new
//   records whichever half is current, with no motion.
// - The change stamp and MULTIMESH_DATA dependency move now, so a merged path tracer BLAS, which
//   reads the GPU buffer itself, is rebaked this frame.
// - One asynchronous readback refreshes the CPU mirror (no stall). When it lands, the AABB is
//   rebuilt (unless a custom AABB is set) and the change is signalled again, so expanded TLAS
//   records follow, a frame or two later. Calls while a readback is in flight coalesce into one more.
void MeshStorage::_multimesh_mark_buffer_rd_changed(RID p_multimesh) {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL(multimesh);
	if (multimesh->instances == 0 || multimesh->buffer.is_null()) {
		return;
	}
	multimesh->buffer_set = true;

	const uint32_t block_bytes = multimesh->instances * multimesh->stride_cache * sizeof(float);
	if (multimesh->motion_vectors_enabled) {
		RD::get_singleton()->buffer_copy(multimesh->buffer, multimesh->buffer, 0, block_bytes, block_bytes);
		multimesh->motion_vectors_current_offset = 0;
		multimesh->motion_vectors_previous_offset = 0;
	}
	multimesh->records_version++;
	multimesh->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_MULTIMESH_DATA);

	// The path tracer reads the CPU mirror only for expanded MultiMeshes, and fills it on first use (a merged or
	// captured one reads the GPU buffer): a mirror is kept fresh once it exists, and made for the AABB when there is
	// no custom one, never only because the device can trace rays (GPU-filled grass rings would double their memory).
	const bool needs_cpu_copy = !multimesh->data_cache.is_empty() || multimesh->custom_aabb == AABB() || multimesh->rt_instanced;
	if (!needs_cpu_copy) {
		return;
	}
	if (multimesh->rd_readback_in_flight) {
		multimesh->rd_readback_again = true;
		return;
	}
	_multimesh_request_rd_readback(multimesh, p_multimesh);
}

void MeshStorage::_multimesh_set_bones_per_instance(RID p_multimesh, int p_bones) {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL(multimesh);
	ERR_FAIL_COND_MSG(p_bones < 1 || p_bones > 255, "A MultiMesh instance takes 1 to 255 bones.");
	if (multimesh->bones_per_instance == uint32_t(p_bones)) {
		return;
	}
	multimesh->bones_per_instance = p_bones;
	multimesh->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_MULTIMESH);
}

int MeshStorage::_multimesh_get_bones_per_instance(RID p_multimesh) const {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL_V(multimesh, 1);
	return multimesh->bones_per_instance;
}

void MeshStorage::_multimesh_set_rt_instanced(RID p_multimesh, bool p_instanced) {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL(multimesh);
	if (multimesh->rt_instanced == p_instanced) {
		return;
	}
	multimesh->rt_instanced = p_instanced;
	multimesh->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_MULTIMESH);
}

bool MeshStorage::_multimesh_is_rt_instanced(RID p_multimesh) const {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL_V(multimesh, false);
	return multimesh->rt_instanced;
}

void MeshStorage::_multimesh_set_rt_merged(RID p_multimesh, bool p_merged) {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL(multimesh);
	if (multimesh->rt_merged == p_merged) {
		return;
	}
	multimesh->rt_merged = p_merged;
	multimesh->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_MULTIMESH);
}

bool MeshStorage::_multimesh_is_rt_merged(RID p_multimesh) const {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL_V(multimesh, false);
	return multimesh->rt_merged;
}

void MeshStorage::multimesh_set_rt_bone_part_error(RID p_multimesh, float p_metres) {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL(multimesh);
	multimesh->rt_bone_part_error = p_metres < 0.0f ? -1.0f : p_metres;
}

void MeshStorage::multimesh_set_rt_bone_merges(RID p_multimesh, const PackedInt32Array &p_representatives, const PackedFloat32Array &p_errors) {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL(multimesh);
	multimesh->rt_bone_merge_reps.clear();
	multimesh->rt_bone_merge_errors.clear();
	const int levels = p_errors.size();
	if (levels == 0) {
		return;
	}
	ERR_FAIL_COND_MSG(p_representatives.size() % levels != 0, "Bone merge representatives must hold the same number of bones for every level.");
	const int bones = p_representatives.size() / levels;
	for (int i = 0; i < p_representatives.size(); i++) {
		ERR_FAIL_COND_MSG(p_representatives[i] < 0 || p_representatives[i] >= bones, "Bone merge representative out of range.");
	}
	multimesh->rt_bone_merge_reps.resize(p_representatives.size());
	memcpy(multimesh->rt_bone_merge_reps.ptr(), p_representatives.ptr(), sizeof(int32_t) * p_representatives.size());
	multimesh->rt_bone_merge_errors.resize(levels);
	for (int l = 0; l < levels; l++) {
		multimesh->rt_bone_merge_errors[l] = p_errors[l] < 0.0f ? Math::INF : p_errors[l];
	}
}

void MeshStorage::_multimesh_set_rt_offscreen_cull(RID p_multimesh, float p_min_degrees) {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL(multimesh);
	const float v = MAX(p_min_degrees, 0.0f);
	if (multimesh->rt_offscreen_cull == v) {
		return;
	}
	multimesh->rt_offscreen_cull = v;
	multimesh->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_MULTIMESH);
}

float MeshStorage::_multimesh_get_rt_offscreen_cull(RID p_multimesh) const {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL_V(multimesh, 0.0f);
	return multimesh->rt_offscreen_cull;
}

void MeshStorage::_multimesh_request_rd_readback(MultiMesh *multimesh, RID p_multimesh) {
	const uint32_t block_bytes = multimesh->instances * multimesh->stride_cache * sizeof(float);
	multimesh->rd_readback_ticket++;
	multimesh->rd_readback_in_flight = true;
	multimesh->rd_readback_again = false;
	const Error err = RD::get_singleton()->buffer_get_data_async(multimesh->buffer,
			callable_mp_static(&MeshStorage::_multimesh_on_rd_readback).bind(p_multimesh, multimesh->rd_readback_ticket), 0, block_bytes);
	if (err != OK) {
		multimesh->rd_readback_in_flight = false;
	}
}

void MeshStorage::_multimesh_on_rd_readback(const Vector<uint8_t> &p_data, RID p_multimesh, uint32_t p_ticket) {
	MeshStorage *storage = MeshStorage::get_singleton();
	MultiMesh *multimesh = storage ? storage->multimesh_owner.get_or_null(p_multimesh) : nullptr;
	if (!multimesh || multimesh->rd_readback_ticket != p_ticket) {
		return; // Freed or reallocated since: the data no longer describes it.
	}
	multimesh->rd_readback_in_flight = false;
	const uint32_t block_floats = multimesh->instances * multimesh->stride_cache;
	if (uint32_t(p_data.size()) != block_floats * sizeof(float)) {
		return;
	}

	// The CPU mirror: both halves when motion vectors keep two, so the records read as unmoved.
	const uint32_t halves = multimesh->motion_vectors_enabled ? 2 : 1;
	if (multimesh->data_cache.is_empty()) {
		multimesh->data_cache.resize(block_floats * halves);
		const uint32_t region_count = Math::division_round_up((uint32_t)multimesh->instances, (uint32_t)MULTIMESH_DIRTY_REGION_SIZE);
		multimesh->data_cache_dirty_regions = memnew_arr(bool, region_count);
		memset(multimesh->data_cache_dirty_regions, 0, region_count * sizeof(bool));
		multimesh->data_cache_dirty_region_count = 0;
		multimesh->previous_data_cache_dirty_regions = memnew_arr(bool, region_count);
		memset(multimesh->previous_data_cache_dirty_regions, 0, region_count * sizeof(bool));
		multimesh->previous_data_cache_dirty_region_count = 0;
	}
	if (uint32_t(multimesh->data_cache.size()) != block_floats * halves) {
		return;
	}
	float *w = multimesh->data_cache.ptrw();
	for (uint32_t h = 0; h < halves; h++) {
		memcpy(w + h * block_floats, p_data.ptr(), block_floats * sizeof(float));
	}

	if (multimesh->mesh.is_valid() && multimesh->custom_aabb == AABB() && multimesh->xform_format == RSE::MULTIMESH_TRANSFORM_3D) {
		storage->_multimesh_re_create_aabb(multimesh, w, multimesh->instances);
		multimesh->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_AABB);
	}
	multimesh->records_version++;
	multimesh->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_MULTIMESH_DATA);

	if (multimesh->rd_readback_again) {
		storage->_multimesh_request_rd_readback(multimesh, p_multimesh);
	}
}

Vector<float> MeshStorage::_multimesh_get_buffer(RID p_multimesh) const {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL_V(multimesh, Vector<float>());
	const_cast<MeshStorage *>(this)->_multimesh_make_buffer(multimesh);
	if (multimesh->buffer.is_null()) {
		return Vector<float>();
	} else {
		Vector<float> ret;
		ret.resize(multimesh->instances * multimesh->stride_cache);
		float *w = ret.ptrw();

		if (multimesh->data_cache.size()) {
			const uint8_t *r = (uint8_t *)multimesh->data_cache.ptr() + multimesh->motion_vectors_current_offset * multimesh->stride_cache * sizeof(float);
			memcpy(w, r, ret.size() * sizeof(float));
		} else {
			Vector<uint8_t> buffer = RD::get_singleton()->buffer_get_data(multimesh->buffer);
			const uint8_t *r = buffer.ptr() + multimesh->motion_vectors_current_offset * multimesh->stride_cache * sizeof(float);
			memcpy(w, r, ret.size() * sizeof(float));
		}
		return ret;
	}
}

void MeshStorage::_multimesh_set_visible_instances(RID p_multimesh, int p_visible) {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL(multimesh);
	ERR_FAIL_COND(p_visible < -1 || p_visible > multimesh->instances);
	if (multimesh->visible_instances == p_visible) {
		return;
	}

	if (multimesh->data_cache.size()) {
		// There is a data cache, but we may need to update some sections.
		_multimesh_mark_all_dirty(multimesh, false, true);
		int start = multimesh->visible_instances >= 0 ? multimesh->visible_instances : multimesh->instances;
		for (int i = start; i < p_visible; i++) {
			_multimesh_mark_dirty(multimesh, i, true);
		}
	}

	multimesh->visible_instances = p_visible;

	if (multimesh->indirect) { //we have to update the command buffer for the instance counts, in each stride this will be the second integer.
		Mesh *mesh = mesh_owner.get_or_null(multimesh->mesh);
		if (mesh != nullptr) {
			for (uint32_t i = 0; i < mesh->surface_count; i++) {
				RD::get_singleton()->buffer_update(multimesh->command_buffer, (i * sizeof(uint32_t) * INDIRECT_MULTIMESH_COMMAND_STRIDE) + sizeof(uint32_t), sizeof(uint32_t), &p_visible);
			}
		}
	}

	multimesh->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_MULTIMESH_VISIBLE_INSTANCES);
}

int MeshStorage::_multimesh_get_visible_instances(RID p_multimesh) const {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL_V(multimesh, 0);
	return multimesh->visible_instances;
}

void MeshStorage::_multimesh_set_custom_aabb(RID p_multimesh, const AABB &p_aabb) {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL(multimesh);
	multimesh->custom_aabb = p_aabb;
	multimesh->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_AABB);
}

AABB MeshStorage::_multimesh_get_custom_aabb(RID p_multimesh) const {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL_V(multimesh, AABB());
	return multimesh->custom_aabb;
}

// A place among the records that are drawn: the middle of the box set for them, else from the last time it was made.
Vector3 MeshStorage::multimesh_get_used_origin(RID p_multimesh) const {
	const MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	if (!multimesh) {
		return Vector3();
	}
	return multimesh->custom_aabb != AABB() ? multimesh->custom_aabb.get_center() : multimesh->used_origin; // The records aren't read for a custom box.
}

bool MeshStorage::multimesh_is_aabb_dirty(RID p_multimesh) const {
	const MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	return multimesh && multimesh->aabb_dirty && multimesh->custom_aabb == AABB();
}

AABB MeshStorage::_multimesh_get_aabb(RID p_multimesh) {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL_V(multimesh, AABB());
	if (multimesh->custom_aabb != AABB()) {
		return multimesh->custom_aabb;
	}

	if (multimesh->aabb_dirty) {
		_update_dirty_multimeshes();
	}
	return multimesh->aabb;
}

// How far past its base's own box (metres) an instance's box reaches: the room its node declares for vertices its material
// moves (GeometryInstance3D's extra_cull_margin and custom_aabb). The GPU culls test boxes and clusters of the base, so
// they grow those by it, or they would cut what the instance's own box kept.
float MeshStorage::instance_get_declared_reach(RID p_base, bool p_multimesh, const AABB &p_box, const Transform3D &p_transform) {
	const AABB rest = p_multimesh ? _multimesh_get_aabb(p_base) : mesh_get_aabb(p_base, RID());
	if (rest == AABB()) {
		return 0.0f; // Not known (a GPU-written MultiMesh): the instance's box says nothing about its material.
	}
	const Vector3 below = rest.position - p_box.position;
	const Vector3 above = p_box.get_end() - rest.get_end();
	const Vector3 scale = p_transform.basis.get_scale_abs();
	float reach = 0.0f;
	for (int i = 0; i < 3; i++) {
		reach = MAX(reach, float(MAX(below[i], above[i]) * scale[i]));
	}
	return reach;
}

MeshStorage::MultiMeshInterpolator *MeshStorage::_multimesh_get_interpolator(RID p_multimesh) const {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL_V_MSG(multimesh, nullptr, "Multimesh not found: " + itos(p_multimesh.get_id()));

	return &multimesh->interpolator;
}

void MeshStorage::_update_dirty_multimeshes() {
	while (multimesh_dirty_list) {
		MultiMesh *multimesh = multimesh_dirty_list;

		if (multimesh->data_cache.size()) { //may have been cleared, so only process if it exists

			uint32_t visible_instances = multimesh->visible_instances >= 0 ? multimesh->visible_instances : multimesh->instances;
			uint32_t buffer_offset = multimesh->motion_vectors_current_offset * multimesh->stride_cache;
			const float *data = multimesh->data_cache.ptr() + buffer_offset;

			uint32_t total_dirty_regions = multimesh->data_cache_dirty_region_count + multimesh->previous_data_cache_dirty_region_count;
			if (total_dirty_regions != 0) {
				_multimesh_make_buffer(multimesh);
				uint32_t data_cache_dirty_region_count = Math::division_round_up(multimesh->instances, (int)MULTIMESH_DIRTY_REGION_SIZE);
				uint32_t visible_region_count = visible_instances == 0 ? 0 : Math::division_round_up(visible_instances, (uint32_t)MULTIMESH_DIRTY_REGION_SIZE);

				uint32_t region_size = multimesh->stride_cache * MULTIMESH_DIRTY_REGION_SIZE * sizeof(float);
				FrameCpuStats::count(FrameCpuStats::MULTIMESHES_UPLOADED);
				if (total_dirty_regions > 32 || total_dirty_regions > visible_region_count / 2) {
					//if there too many dirty regions, or represent the majority of regions, just copy all, else transfer cost piles up too much
					RD::get_singleton()->buffer_update(multimesh->buffer, buffer_offset * sizeof(float), MIN(visible_region_count * region_size, multimesh->instances * (uint32_t)multimesh->stride_cache * (uint32_t)sizeof(float)), data);
					FrameCpuStats::count(FrameCpuStats::MULTIMESH_UPLOAD_KB, MIN(visible_region_count * region_size, multimesh->instances * (uint32_t)multimesh->stride_cache * (uint32_t)sizeof(float)) / 1024);
				} else {
					//not that many regions? update them all
					for (uint32_t i = 0; i < visible_region_count; i++) {
						if (multimesh->data_cache_dirty_regions[i] || multimesh->previous_data_cache_dirty_regions[i]) {
							uint32_t offset = i * region_size;
							uint32_t size = multimesh->stride_cache * (uint32_t)multimesh->instances * (uint32_t)sizeof(float);
							uint32_t region_start_index = multimesh->stride_cache * MULTIMESH_DIRTY_REGION_SIZE * i;
							RD::get_singleton()->buffer_update(multimesh->buffer, buffer_offset * sizeof(float) + offset, MIN(region_size, size - offset), &data[region_start_index]);
							FrameCpuStats::count(FrameCpuStats::MULTIMESH_UPLOAD_KB, MIN(region_size, size - offset) / 1024);
						}
					}
				}

				memcpy(multimesh->previous_data_cache_dirty_regions, multimesh->data_cache_dirty_regions, data_cache_dirty_region_count * sizeof(bool));
				memset(multimesh->data_cache_dirty_regions, 0, data_cache_dirty_region_count * sizeof(bool));

				multimesh->previous_data_cache_dirty_region_count = multimesh->data_cache_dirty_region_count;
				multimesh->data_cache_dirty_region_count = 0;
				multimesh->records_version++;
				multimesh->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_MULTIMESH_DATA);
			}

			if (multimesh->aabb_dirty) {
				//aabb is dirty..
				multimesh->aabb_dirty = false;
				if (multimesh->custom_aabb == AABB()) {
					FrameCpuStats::count(FrameCpuStats::MULTIMESH_AABB_REBUILDS);
					FrameCpuStats::count(FrameCpuStats::MULTIMESH_AABB_INSTANCES, visible_instances);
					_multimesh_re_create_aabb(multimesh, data, visible_instances);
					multimesh->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_AABB);
				}
			}
		}

		multimesh_dirty_list = multimesh->dirty_list;

		multimesh->dirty_list = nullptr;
		multimesh->dirty = false;
	}

	multimesh_dirty_list = nullptr;
}

/* SKELETON API */

RID MeshStorage::skeleton_allocate() {
	return skeleton_owner.allocate_rid();
}
void MeshStorage::skeleton_initialize(RID p_rid) {
	skeleton_owner.initialize_rid(p_rid, Skeleton());
}

void MeshStorage::skeleton_free(RID p_rid) {
	_update_dirty_skeletons();
	skeleton_allocate_data(p_rid, 0);
	Skeleton *skeleton = skeleton_owner.get_or_null(p_rid);
	skeleton->dependency.deleted_notify(p_rid);
	skeleton_owner.free(p_rid);
}

void MeshStorage::_skeleton_make_dirty(Skeleton *skeleton) {
	if (!skeleton->dirty) {
		skeleton->dirty = true;
		skeleton->dirty_list = skeleton_dirty_list;
		skeleton_dirty_list = skeleton;
	}
}

void MeshStorage::skeleton_allocate_data(RID p_skeleton, int p_bones, bool p_2d_skeleton) {
	Skeleton *skeleton = skeleton_owner.get_or_null(p_skeleton);
	ERR_FAIL_NULL(skeleton);
	ERR_FAIL_COND(p_bones < 0);

	if (skeleton->size == p_bones && skeleton->use_2d == p_2d_skeleton) {
		return;
	}

	skeleton->size = p_bones;
	skeleton->use_2d = p_2d_skeleton;
	skeleton->uniform_set_3d = RID();

	if (skeleton->buffer.is_valid()) {
		RD::get_singleton()->free_rid(skeleton->buffer);
		skeleton->buffer = RID();
		skeleton->data.clear();
		skeleton->uniform_set_mi = RID();
	}

	if (skeleton->size) {
		skeleton->data.resize(skeleton->size * (skeleton->use_2d ? 8 : 12));
		skeleton->buffer = RD::get_singleton()->storage_buffer_create(skeleton->data.size() * sizeof(float));
		RD::get_singleton()->set_resource_name(skeleton->buffer, "Skeleton bones");
		memset(skeleton->data.ptr(), 0, skeleton->data.size() * sizeof(float));

		_skeleton_make_dirty(skeleton);

		{
			Vector<RD::Uniform> uniforms;
			{
				RD::Uniform u;
				u.binding = 0;
				u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
				u.append_id(skeleton->buffer);
				uniforms.push_back(u);
			}
			skeleton->uniform_set_mi = RD::get_singleton()->uniform_set_create(uniforms, skeleton_shader.version_shader[0], SkeletonShader::UNIFORM_SET_SKELETON);
		}
	}

	skeleton->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_SKELETON_DATA);
}

int MeshStorage::skeleton_get_bone_count(RID p_skeleton) const {
	Skeleton *skeleton = skeleton_owner.get_or_null(p_skeleton);
	ERR_FAIL_NULL_V(skeleton, 0);

	return skeleton->size;
}

void MeshStorage::skeleton_bone_set_transform(RID p_skeleton, int p_bone, const Transform3D &p_transform) {
	Skeleton *skeleton = skeleton_owner.get_or_null(p_skeleton);

	ERR_FAIL_NULL(skeleton);
	ERR_FAIL_INDEX(p_bone, skeleton->size);
	ERR_FAIL_COND(skeleton->use_2d);

	float *dataptr = skeleton->data.ptr() + p_bone * 12;

	dataptr[0] = p_transform.basis.rows[0][0];
	dataptr[1] = p_transform.basis.rows[0][1];
	dataptr[2] = p_transform.basis.rows[0][2];
	dataptr[3] = p_transform.origin.x;
	dataptr[4] = p_transform.basis.rows[1][0];
	dataptr[5] = p_transform.basis.rows[1][1];
	dataptr[6] = p_transform.basis.rows[1][2];
	dataptr[7] = p_transform.origin.y;
	dataptr[8] = p_transform.basis.rows[2][0];
	dataptr[9] = p_transform.basis.rows[2][1];
	dataptr[10] = p_transform.basis.rows[2][2];
	dataptr[11] = p_transform.origin.z;

	_skeleton_make_dirty(skeleton);
}

void MeshStorage::skeleton_set_bone_transforms(RID p_skeleton, const Vector<float> &p_transforms) {
	Skeleton *skeleton = skeleton_owner.get_or_null(p_skeleton);

	ERR_FAIL_NULL(skeleton);
	ERR_FAIL_COND(skeleton->use_2d);
	ERR_FAIL_COND(p_transforms.size() != skeleton->size * 12);
	if (p_transforms.is_empty()) {
		return;
	}

	memcpy(skeleton->data.ptr(), p_transforms.ptr(), p_transforms.size() * sizeof(float));

	_skeleton_make_dirty(skeleton);
}

Transform3D MeshStorage::skeleton_bone_get_transform(RID p_skeleton, int p_bone) const {
	Skeleton *skeleton = skeleton_owner.get_or_null(p_skeleton);

	ERR_FAIL_NULL_V(skeleton, Transform3D());
	ERR_FAIL_INDEX_V(p_bone, skeleton->size, Transform3D());
	ERR_FAIL_COND_V(skeleton->use_2d, Transform3D());

	const float *dataptr = skeleton->data.ptr() + p_bone * 12;

	Transform3D t;

	t.basis.rows[0][0] = dataptr[0];
	t.basis.rows[0][1] = dataptr[1];
	t.basis.rows[0][2] = dataptr[2];
	t.origin.x = dataptr[3];
	t.basis.rows[1][0] = dataptr[4];
	t.basis.rows[1][1] = dataptr[5];
	t.basis.rows[1][2] = dataptr[6];
	t.origin.y = dataptr[7];
	t.basis.rows[2][0] = dataptr[8];
	t.basis.rows[2][1] = dataptr[9];
	t.basis.rows[2][2] = dataptr[10];
	t.origin.z = dataptr[11];

	return t;
}

void MeshStorage::skeleton_bone_set_transform_2d(RID p_skeleton, int p_bone, const Transform2D &p_transform) {
	Skeleton *skeleton = skeleton_owner.get_or_null(p_skeleton);

	ERR_FAIL_NULL(skeleton);
	ERR_FAIL_INDEX(p_bone, skeleton->size);
	ERR_FAIL_COND(!skeleton->use_2d);
	float *dataptr = skeleton->data.ptr() + p_bone * 8;

	dataptr[0] = p_transform.columns[0][0];
	dataptr[1] = p_transform.columns[1][0];
	dataptr[2] = 0;
	dataptr[3] = p_transform.columns[2][0];
	dataptr[4] = p_transform.columns[0][1];
	dataptr[5] = p_transform.columns[1][1];
	dataptr[6] = 0;
	dataptr[7] = p_transform.columns[2][1];

	_skeleton_make_dirty(skeleton);
}

Transform2D MeshStorage::skeleton_bone_get_transform_2d(RID p_skeleton, int p_bone) const {
	Skeleton *skeleton = skeleton_owner.get_or_null(p_skeleton);

	ERR_FAIL_NULL_V(skeleton, Transform2D());
	ERR_FAIL_INDEX_V(p_bone, skeleton->size, Transform2D());
	ERR_FAIL_COND_V(!skeleton->use_2d, Transform2D());

	const float *dataptr = skeleton->data.ptr() + p_bone * 8;

	Transform2D t;
	t.columns[0][0] = dataptr[0];
	t.columns[1][0] = dataptr[1];
	t.columns[2][0] = dataptr[3];
	t.columns[0][1] = dataptr[4];
	t.columns[1][1] = dataptr[5];
	t.columns[2][1] = dataptr[7];

	return t;
}

void MeshStorage::skeleton_set_base_transform_2d(RID p_skeleton, const Transform2D &p_base_transform) {
	Skeleton *skeleton = skeleton_owner.get_or_null(p_skeleton);

	ERR_FAIL_NULL(skeleton);
	ERR_FAIL_COND(!skeleton->use_2d);

	skeleton->base_transform_2d = p_base_transform;
}

void MeshStorage::_update_dirty_skeletons() {
	while (skeleton_dirty_list) {
		Skeleton *skeleton = skeleton_dirty_list;

		if (skeleton->size) {
			RD::get_singleton()->buffer_update(skeleton->buffer, 0, skeleton->data.size() * sizeof(float), skeleton->data.ptr());
		}

		skeleton_dirty_list = skeleton->dirty_list;

		skeleton->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_SKELETON_BONES);

		skeleton->version++;

		skeleton->dirty = false;
		skeleton->dirty_list = nullptr;
	}

	skeleton_dirty_list = nullptr;
}

void MeshStorage::skeleton_update_dependency(RID p_skeleton, DependencyTracker *p_instance) {
	Skeleton *skeleton = skeleton_owner.get_or_null(p_skeleton);
	ERR_FAIL_NULL(skeleton);

	p_instance->update_dependency(&skeleton->dependency);
}

/* GEOMETRY STREAMING (docs/ideas/geometry-streaming-pool.md) */

bool MeshStorage::mesh_surface_get_page_raster_table(void *p_surface, LocalVector<uint32_t> &r_words) const {
	const Mesh::Surface *s = reinterpret_cast<const Mesh::Surface *>(p_surface);
	const ClusterPages *pages = s->cluster_pages;
	if (!pages || s->streaming_surface == GeometryStreaming::INVALID) {
		return false;
	}
	const uint32_t count = pages->cluster_count;
	const uint32_t hierarchy_groups = pages->refined_group_offsets.size();
	if (count == 0 || hierarchy_groups < 2 || uint64_t(pages->table.size()) != uint64_t(count) * CLUSTER_ROW_SIZE || pages->cluster_group.size() != count ||
			pages->cluster_refined.size() != count || pages->cluster_source_group.size() != count) {
		return false;
	}
	const uint32_t groups_base = PAGE_RASTER_HEADER_WORDS + count * PAGE_RASTER_ROW_WORDS;
	// The refined group lists, the first leaf-card row (one word), then the bound sphere of every row's own sphere (4
	// words, last).
	r_words.resize(groups_base + pages->refined_groups.size() + 5);
	uint32_t *w = r_words.ptr();
	// Header: the surface's fetch layout as the meshlet path's, but positions are the page's float3 stream unless the
	// mesh is compressed (its own stream then, last); word 14 says which page stream holds what (0xFF: none).
	mesh_fetch_header(s->format, s->vertex_count, w);
	const RenderingServer *rs = RenderingServer::get_singleton();
	const bool compressed = s->format & RSE::ARRAY_FLAG_COMPRESS_ATTRIBUTES;
	uint32_t stream = 1;
	const uint32_t nt_stream = rs->mesh_surface_get_format_normal_tangent_stride(s->format, 1) > 0 ? stream++ : 0xFF;
	const uint32_t attribute_stream = rs->mesh_surface_get_format_attribute_stride(s->format, 1) > 0 ? stream++ : 0xFF;
	const uint32_t position_stream = compressed ? stream++ : 0;
	w[4] = compressed ? w[4] : 12;
	w[5] = 0;
	w[14] = nt_stream | (attribute_stream << 8) | (position_stream << 16);
	w[15] = count;
	// Rows by their own group's error, largest first (terminal groups first), so a MultiMesh copy walks only the
	// prefix that can still draw at its distance (geometry_page_traversal.glsl, MODE_RECORDS); the single-instance cut
	// tests every row and does not care. Leaf-card rows (own error below 0: minus the distance past which every card of
	// the group is gone, ClusterCards) follow, farthest first, so a copy walks their prefix too.
	LocalVector<uint64_t> order;
	LocalVector<uint64_t> card_order;
	order.reserve(count);
	for (uint32_t i = 0; i < count; i++) {
		float error;
		memcpy(&error, pages->table.ptr() + uint64_t(i) * CLUSTER_ROW_SIZE + 24 * sizeof(float), sizeof(float));
		uint32_t bits;
		const float key = (error < 1e30f) ? (error < 0.0f ? -error : error) : FLT_MAX;
		memcpy(&bits, &key, sizeof(bits)); // Non-negative floats order as their bits.
		(error < 0.0f ? card_order : order).push_back((uint64_t(~bits) << 32) | i); // Descending, then cluster order.
	}
	order.sort();
	card_order.sort();
	const uint32_t card_first = order.size();
	for (const uint64_t &o : card_order) {
		order.push_back(o);
	}
	for (uint32_t k = 0; k < count; k++) {
		const uint32_t i = uint32_t(order[k] & 0xFFFFFFFFu);
		float f[28];
		memcpy(f, pages->table.ptr() + uint64_t(i) * CLUSTER_ROW_SIZE, sizeof(f));
		uint32_t *row = w + PAGE_RASTER_HEADER_WORDS + k * PAGE_RASTER_ROW_WORDS;
		memcpy(row + 0, &f[16], sizeof(float) * 4); // The own group's simplified sphere,
		memcpy(row + 4, &f[24], sizeof(float)); // and its error;
		memcpy(row + 5, &f[20], sizeof(float) * 4); // the refined group's sphere,
		memcpy(row + 9, &f[25], sizeof(float)); // and its error (< 0: original geometry).
		const uint32_t own = pages->cluster_source_group[i];
		const int32_t refined = pages->cluster_refined[i];
		if (own + 1 >= hierarchy_groups || (refined >= 0 && uint32_t(refined) + 1 >= hierarchy_groups)) {
			return false;
		}
		row[10] = groups_base + pages->refined_group_offsets[own];
		row[11] = pages->refined_group_offsets[own + 1] - pages->refined_group_offsets[own];
		row[12] = refined >= 0 ? groups_base + pages->refined_group_offsets[refined] : 0;
		row[13] = refined >= 0 ? pages->refined_group_offsets[refined + 1] - pages->refined_group_offsets[refined] : 0;
		const uint32_t page_group = pages->cluster_group[i];
		if (page_group >= pages->groups.size() || i < pages->groups[page_group].first_cluster) {
			return false;
		}
		row[14] = page_group;
		row[15] = i - pages->groups[page_group].first_cluster; // A page group's clusters are consecutive.
	}
	if (!pages->refined_groups.is_empty()) {
		memcpy(w + groups_base, pages->refined_groups.ptr(), pages->refined_groups.size() * sizeof(uint32_t));
	}
	// A MultiMesh copy's nearest point (geometry_page_traversal.glsl, MODE_RECORDS) is taken from this sphere, so it
	// holds every row's own sphere.
	AABB box;
	for (uint32_t k = 0; k < count; k++) {
		float sphere[4];
		memcpy(sphere, w + PAGE_RASTER_HEADER_WORDS + k * PAGE_RASTER_ROW_WORDS, sizeof(sphere));
		const AABB b(Vector3(sphere[0], sphere[1], sphere[2]) - Vector3(sphere[3], sphere[3], sphere[3]), Vector3(2, 2, 2) * sphere[3]);
		box = k == 0 ? b : box.merge(b);
	}
	const Vector3 center = box.get_center();
	float radius = 0.0f;
	for (uint32_t k = 0; k < count; k++) {
		float sphere[4];
		memcpy(sphere, w + PAGE_RASTER_HEADER_WORDS + k * PAGE_RASTER_ROW_WORDS, sizeof(sphere));
		radius = MAX(radius, float(center.distance_to(Vector3(sphere[0], sphere[1], sphere[2]))) + sphere[3]);
	}
	const float bound[4] = { float(center.x), float(center.y), float(center.z), radius * 1.0001f };
	memcpy(w + r_words.size() - 4, bound, sizeof(bound));
	w[r_words.size() - 5] = card_first;
	return true;
}

void MeshStorage::_surface_attach_streaming(Mesh::Surface &r_surface, ClusterBuild *p_build) {
	if (!p_build->page_output && p_build->page_file.is_empty()) {
		return;
	}
	if (!geometry_streaming) {
		geometry_streaming = memnew(GeometryStreaming);
		if (!geometry_streaming->initialize(RD::get_singleton())) {
			memdelete(geometry_streaming);
			geometry_streaming = nullptr;
			return;
		}
	}
	if (!p_build->page_file.is_empty()) {
		r_surface.streaming_surface = geometry_streaming->add_surface_from_file(p_build->page_file);
		if (r_surface.streaming_surface == GeometryStreaming::INVALID) {
			WARN_PRINT_ONCE("Geometry streaming: unreadable page file " + p_build->page_file + "; the surface is not streamed.");
		}
		return;
	}
	r_surface.streaming_surface = geometry_streaming->add_surface(std::move(*p_build->page_output));
}

GeometryPageRaster *MeshStorage::get_geometry_page_raster() {
	if (!geometry_streaming || !GLOBAL_GET_CACHED(bool, "rendering/streaming/raster_pages")) {
		return nullptr;
	}
	if (!geometry_page_raster) {
		geometry_page_raster = memnew(GeometryPageRaster);
		if (!geometry_page_raster->initialize(RD::get_singleton())) {
			WARN_PRINT_ONCE("Geometry streaming: the raster can't read pages on this device (no buffer device addresses); streamed surfaces draw from their full buffers.");
		}
	}
	return geometry_page_raster->is_initialized() ? geometry_page_raster : nullptr;
}

void MeshStorage::_surface_drop_streaming(Mesh::Surface &r_surface) {
	if (geometry_streaming && r_surface.streaming_surface != GeometryStreaming::INVALID) {
		if (geometry_page_raster) {
			geometry_page_raster->remove_surface(r_surface.streaming_surface);
		}
		geometry_streaming->remove_surface(r_surface.streaming_surface);
	}
	r_surface.streaming_surface = GeometryStreaming::INVALID;
}

void MeshStorage::_geometry_streaming_update() {
	if (!geometry_streaming) {
		return;
	}
	// Last frame's requests and touches go in; then this frame's begin. BERLENGA_GEOMETRY_STREAMING_REQUEST_ALL=1
	// asks for every group of every streamed surface (a check of the pool on real meshes before any cut asks), and
	// BERLENGA_GEOMETRY_STREAMING_STATS=N prints the pool every N frames.
	static const bool request_all = OS::get_singleton()->get_environment("BERLENGA_GEOMETRY_STREAMING_REQUEST_ALL") == "1";
	static const int stats_every = OS::get_singleton()->get_environment("BERLENGA_GEOMETRY_STREAMING_STATS").to_int();
	if (geometry_streaming_frame > 0) {
		const GeometryPagePool::Frame frame = geometry_streaming->process();
		static uint64_t loads = 0;
		static uint64_t evictions = 0;
		static uint64_t uploaded = 0;
		loads += frame.plan.loads.size();
		evictions += frame.plan.evictions.size();
		uploaded += frame.uploaded_bytes;
		if (stats_every > 0 && geometry_streaming_frame % uint64_t(stats_every) == 0) {
			const GeometryPageResidency::Stats &st = geometry_streaming->get_pool().get_residency().get_stats();
			print_line(vformat("GEOMETRY_STREAMING frame=%d slots=%d resident=%d working_set=%d waiting=%d reads=%d loads=%d evictions=%d uploaded_mb=%.1f scale=%.8f pool_mb=%d",
					int64_t(geometry_streaming_frame), geometry_streaming->get_pool().get_residency().get_settings().slot_count, st.resident, st.working_set, frame.plan.waiting,
					geometry_streaming->get_pending_reads(), int64_t(loads), int64_t(evictions), double(uploaded) / (1024.0 * 1024.0), geometry_streaming->quality_scale(),
					int64_t(geometry_streaming->get_pool().get_size() / (1024 * 1024))));
		}
	}
	geometry_streaming->begin_frame(++geometry_streaming_frame);
	if (request_all) {
		for (const RID &rid : mesh_owner.get_owned_list()) {
			Mesh *mesh = mesh_owner.get_or_null(rid);
			for (uint32_t i = 0; mesh && i < mesh->surface_count; i++) {
				const Mesh::Surface *s = mesh->surfaces[i];
				if (s->streaming_surface == GeometryStreaming::INVALID || !s->cluster_pages) {
					continue;
				}
				for (uint32_t g = 0; g < s->cluster_pages->groups.size(); g++) {
					geometry_streaming->request_group(s->streaming_surface, g, float(s->cluster_pages->groups[g].depth + 1));
				}
			}
		}
	}
}

/* MESH BUFFER RESIDENCY (docs/ideas/geometry-streaming-pool.md "Step 5c") */

// Frames a surface's buffers stay after the last ask: past the frame ring (RD frees deferred by it too) and the
// readback delays of the page traversal's requests, so nothing still reading them meets a freed buffer.
static constexpr uint64_t BUFFER_RELEASE_FRAMES = 60;

void MeshStorage::_buffers_keep_host(Mesh::Surface *p_surface, const Vector<uint8_t> &p_vertex, const Vector<uint8_t> &p_attribute, const Vector<uint8_t> &p_index, const RenderingServerTypes::SurfaceData &p_data, BitField<RD::BufferCreationBits> p_vertex_flags, BitField<RD::BufferCreationBits> p_other_flags) {
	DEV_ASSERT(!p_surface->levels); // One scheme or the other.
	BufferHost *host = memnew(BufferHost);
	host->vertex = p_vertex;
	if (!(p_data.format & RSE::ARRAY_FLAG_COMPRESS_ATTRIBUTES) && (p_data.format & RSE::ARRAY_FORMAT_NORMAL) && !(p_data.format & RSE::ARRAY_FORMAT_TANGENT)) {
		host->vertex.resize_initialized(p_vertex.size() + sizeof(uint16_t) * 2); // The padding mesh_add_surface() uploads.
	}
	host->attribute = p_attribute;
	host->index = p_index;
	for (int i = 0; i < p_data.lods.size(); i++) {
		host->lods.push_back(p_data.lods[i].index_data);
		host->bytes += p_data.lods[i].index_data.size();
	}
	host->vertex_flags = p_vertex_flags;
	host->other_flags = p_other_flags;
	host->index_16 = p_data.vertex_count <= 65536 && p_data.vertex_count > 0;
	host->bytes += host->vertex.size() + host->attribute.size() + host->index.size();
	p_surface->buffer_host = host;
	p_surface->buffer_asked_frame = buffer_frame;
	buffer_surfaces.push_back(p_surface);
	_buffers_map_rids(p_surface, true);
}

void MeshStorage::_buffers_map_rids(Mesh::Surface *p_surface, bool p_add) {
	const RID own[3] = { p_surface->vertex_buffer, p_surface->attribute_buffer, p_surface->index_buffer };
	for (uint32_t i = 0; i < 3 + p_surface->lod_count; i++) {
		const RID rid = i < 3 ? own[i] : p_surface->lods[i - 3].index_buffer;
		if (rid.is_null()) {
			continue;
		}
		if (p_add) {
			buffer_rid_surfaces.insert(rid, p_surface);
		} else {
			buffer_rid_surfaces.erase(rid);
			// A holder that still names it drops nothing: the surface (or its buffers) went first.
			const uint32_t *holds = buffer_rid_holds.getptr(rid);
			if (holds) {
				p_surface->buffer_holds -= MIN(*holds, p_surface->buffer_holds);
				buffer_rid_holds.erase(rid);
			}
		}
	}
}

void MeshStorage::mesh_buffer_hold(RID p_buffer) {
	if (p_buffer.is_null()) {
		return;
	}
	Mesh::Surface **s = buffer_rid_surfaces.getptr(p_buffer);
	if (!s) {
		return;
	}
	_buffers_use(*s);
	(*s)->buffer_holds++;
	uint32_t *holds = buffer_rid_holds.getptr(p_buffer);
	if (holds) {
		(*holds)++;
	} else {
		buffer_rid_holds.insert(p_buffer, 1);
	}
}

void MeshStorage::mesh_buffer_drop_hold(RID p_buffer) {
	uint32_t *holds = p_buffer.is_valid() ? buffer_rid_holds.getptr(p_buffer) : nullptr;
	if (!holds) {
		return;
	}
	if (--(*holds) == 0) {
		buffer_rid_holds.erase(p_buffer);
	}
	Mesh::Surface **s = buffer_rid_surfaces.getptr(p_buffer);
	if (s) {
		ERR_FAIL_COND((*s)->buffer_holds == 0);
		(*s)->buffer_holds--;
		(*s)->buffer_asked_frame = buffer_frame; // The frames after the last holder count from now.
	}
}

void MeshStorage::_buffers_free_host(Mesh::Surface *p_surface) {
	if (!p_surface->buffer_host) {
		return;
	}
	if (p_surface->buffers_released) {
		_buffers_restore(p_surface);
	}
	_buffers_map_rids(p_surface, false);
	memdelete(p_surface->buffer_host);
	p_surface->buffer_host = nullptr;
	buffer_surfaces.erase(p_surface);
}

void MeshStorage::_buffers_release(Mesh::Surface *p_surface) {
	RD *rd = RD::get_singleton();
	// Freeing a buffer frees what depends on it (vertex arrays, index arrays, uniform sets made with it); RD defers
	// the frees past the frames in flight.
	p_surface->version_lock.lock();
	if (p_surface->versions) {
		memfree(p_surface->versions);
		p_surface->versions = nullptr;
	}
	p_surface->version_count = 0;
	p_surface->version_lock.unlock();
	_buffers_map_rids(p_surface, false); // No holds on them (update_buffer_residency() checked).
	rd->free_rid(p_surface->vertex_buffer);
	p_surface->vertex_buffer = RID();
	if (p_surface->attribute_buffer.is_valid()) {
		rd->free_rid(p_surface->attribute_buffer);
		p_surface->attribute_buffer = RID();
	}
	rd->free_rid(p_surface->index_buffer);
	p_surface->index_buffer = RID();
	p_surface->index_array = RID();
	for (uint32_t i = 0; i < p_surface->lod_count; i++) {
		if (p_surface->lods[i].index_buffer.is_valid()) {
			rd->free_rid(p_surface->lods[i].index_buffer);
		}
		p_surface->lods[i].index_buffer = RID();
		p_surface->lods[i].index_array = RID();
	}
	if (p_surface->joined_index_buffer.is_valid()) {
		rd->free_rid(p_surface->joined_index_buffer);
		p_surface->joined_index_buffer = RID();
		p_surface->joined_index_array = RID();
	}
	p_surface->buffers_released = true;
	buffer_stats.released++;
	buffer_stats.released_bytes += p_surface->buffer_host->bytes;
}

void MeshStorage::_buffers_restore(Mesh::Surface *p_surface) {
	BufferHost *host = p_surface->buffer_host;
	ERR_FAIL_NULL(host);
	const uint64_t start = OS::get_singleton()->get_ticks_usec();
	RD *rd = RD::get_singleton();
	// New RIDs (never the old ones): uniform sets and arrays made with the old buffers went with them, so every cache
	// that holds one finds it invalid by itself.
	p_surface->vertex_buffer = rd->vertex_buffer_create(host->vertex.size(), host->vertex, host->vertex_flags);
	if (host->attribute.size()) {
		p_surface->attribute_buffer = rd->vertex_buffer_create(host->attribute.size(), host->attribute, host->other_flags);
	}
	const RD::IndexBufferFormat format = host->index_16 ? RD::INDEX_BUFFER_FORMAT_UINT16 : RD::INDEX_BUFFER_FORMAT_UINT32;
	_surface_create_index_buffers(p_surface, format, host->index, host->lods, host->other_flags);
	// The meshlets' header holds the buffers' addresses (mesh_storage_meshlets.cpp).
	LocalVector<RID> meshlet_buffers;
	if (p_surface->meshlet_buffer.is_valid()) {
		meshlet_buffers.push_back(p_surface->meshlet_buffer);
	}
	for (uint32_t i = 0; i < p_surface->cluster_level_count; i++) {
		if (p_surface->cluster_levels[i].meshlets.is_valid()) {
			meshlet_buffers.push_back(p_surface->cluster_levels[i].meshlets);
		}
	}
	if (!meshlet_buffers.is_empty() && rd->has_feature(RD::SUPPORTS_BUFFER_DEVICE_ADDRESS)) {
		const uint64_t vertex_address = rd->buffer_get_device_address(p_surface->vertex_buffer);
		const uint64_t attribute_address = p_surface->attribute_buffer.is_valid() ? rd->buffer_get_device_address(p_surface->attribute_buffer) : 0;
		const uint32_t words[4] = { uint32_t(vertex_address), uint32_t(vertex_address >> 32), uint32_t(attribute_address), uint32_t(attribute_address >> 32) };
		for (const RID &buffer : meshlet_buffers) {
			rd->buffer_update(buffer, 0, sizeof(words), words);
		}
	}
	p_surface->buffers_released = false;
	_buffers_map_rids(p_surface, true);
	p_surface->buffer_generation++;
	// Path tracer caches keyed on the counter rebuild with the new addresses.
	_surface_rt_invalidate(p_surface);
	buffer_stats.released--;
	buffer_stats.released_bytes -= host->bytes;
	buffer_stats.restores++;
	buffer_stats.restore_usec += OS::get_singleton()->get_ticks_usec() - start;
}

void MeshStorage::mesh_surface_request_buffers(void *p_surface) {
	Mesh::Surface *s = reinterpret_cast<Mesh::Surface *>(p_surface);
	s->buffer_asked_frame = buffer_frame + 1; // update_buffer_residency() restores it before the next frame's lists.
}

void MeshStorage::mesh_surface_hold_buffers(void *p_surface) {
	Mesh::Surface *s = reinterpret_cast<Mesh::Surface *>(p_surface);
	_buffers_use(s);
	s->buffer_holds++;
}

void MeshStorage::mesh_surface_drop_buffers_hold(void *p_surface) {
	Mesh::Surface *s = reinterpret_cast<Mesh::Surface *>(p_surface);
	ERR_FAIL_COND(s->buffer_holds == 0);
	s->buffer_holds--;
	s->buffer_asked_frame = buffer_frame; // The frames after the last holder count from now.
}

void MeshStorage::update_buffer_residency(uint64_t p_frame) {
	if (p_frame == buffer_frame || buffer_surfaces.is_empty()) {
		buffer_frame = p_frame;
		return;
	}
	buffer_frame = p_frame;
	for (Mesh::Surface *s : buffer_surfaces) {
		if (s->buffers_released) {
			if (s->buffer_asked_frame >= p_frame) {
				_buffers_restore(s); // A draw asked last frame: back before this frame's lists.
			}
			continue;
		}
		// Only surfaces whose pages draw and trace them: streamed, no build still reading the surface, no holder.
		if (s->buffer_holds > 0 || s->streaming_surface == 0xFFFFFFFFu || s->meshlet_job || s->cluster_build || s->cluster_pages_build || p_frame - s->buffer_asked_frame <= BUFFER_RELEASE_FRAMES) {
			continue;
		}
		_buffers_release(s);
	}
	static const bool print_stats = OS::get_singleton()->has_environment("BERLENGA_GEOMETRY_STREAMING_STATS");
	if (print_stats && p_frame % 60 == 0) {
		print_line(vformat("MESH_BUFFER_STATS frame=%d kept_host=%d released=%d released_mb=%.1f restores=%d restore_ms=%.2f", p_frame, buffer_surfaces.size(), buffer_stats.released, double(buffer_stats.released_bytes) / (1024.0 * 1024.0), buffer_stats.restores, double(buffer_stats.restore_usec) / 1000.0));
		buffer_stats.restores = 0;
		buffer_stats.restore_usec = 0;
	}
}
