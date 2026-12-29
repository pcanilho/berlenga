/**************************************************************************/
/*  mesh_storage.h                                                        */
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

#pragma once

#include "geometry_streaming.h"

#include "core/object/worker_thread_pool.h"
#include "core/templates/local_vector.h"
#include "core/templates/rid_owner.h"
#include "core/templates/safe_refcount.h"
#include "core/templates/self_list.h"
#include "servers/rendering/renderer_compositor.h"
#include "servers/rendering/renderer_rd/shaders/multimesh_animation.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/skeleton.glsl.gen.h"
#include "servers/rendering/rendering_server_globals.h"
#include "servers/rendering/storage/mesh_level_file.h"
#include "servers/rendering/storage/mesh_level_residency.h"
#include "servers/rendering/storage/mesh_storage.h"
#include "servers/rendering/storage/utilities.h"

#include <atomic>

namespace RendererRD {

struct MeshletJob;
struct ClusterMeshletJob;

class GeometryPageRaster;

class MeshStorage : public RendererMeshStorage {
public:
	// Bumped when the cluster hierarchy build changes its output (page file names include it).
	// 2: compressed meshes' pages also hold the mesh's own position stream (raster page reads), groups sized for it.
	static constexpr uint32_t CLUSTER_DAG_VERSION = 3;
	// A run of a hierarchy's clusters (first_cluster .. + cluster_count, contiguous in the table and the index
	// buffer) that clodBuild made as one group, or part of one split to fit a page. center/radius/error: the
	// group's simplified bounds (the clusters' own error in the table rows); depth: the DAG level.
	struct ClusterGroup {
		uint32_t first_cluster = 0;
		uint32_t cluster_count = 0;
		uint32_t first_index = 0;
		uint32_t index_count = 0;
		uint32_t bytes = 0; // As a page counts them.
		int32_t depth = 0;
		float center[3] = {};
		float radius = 0.0f;
		float error = 0.0f;
	};

	// A cluster LOD hierarchy as the geometry page format takes it (GeometryPageBuilder::Input, docs/ideas/
	// geometry-streaming-pool.md); host only. Clusters in table order (the rows' first index and count, also below),
	// indices into the mesh's vertices in its own index format. Groups in packing order: coarse to fine, then by
	// position (Morton order of their centers); group g's parents (the coarser groups holding clusters simplified from
	// it, which a pager keeps resident before g) are group_parents[group_parent_offsets[g] .. [g + 1]), none for a root.
	// Foliage hierarchies dilate open cluster borders as they simplify (meshoptimizer clodConfig::
	// simplify_dilate_borders, Nanite-style area preservation), so a cluster's positions may differ from the mesh's:
	// cluster c's are override_positions[3 * (cluster_position_first[c] + i)] for its i-th local vertex, numbered in
	// first use by its indices, unless cluster_position_first[c] is INVALID_POSITIONS (or the vector is empty), when it
	// reads the mesh's positions.
	// What a mesh declares its shader's motion by (mesh_set_motion_bounds()): its custom AABB then holds every pose at any
	// distance, so a cull adds no margin of its own.
	struct MotionBounds {
		AABB near_aabb; // Every pose nearer than near_distance to the main camera, where nothing has grown yet.
		float near_distance = 0.0f;
		float displacement = -1.0f; // The most one vertex moves, in the mesh's units. Negative: not declared.
		Vector2 lift; // How far a whole copy may sit above and below where it is placed, in world units along Y.
		float lean_max = 0.0f; // mesh_set_part_lean(): the most a part turns about its plant's foot; 0: it does not.
		float lean_card = 0.0f; // and its longest leaf card, which turns about its own base
	};

	// Leaf cards a mesh's shader shrinks out with distance (mesh_set_cluster_foliage_cards()): card triangles carry
	// CUSTOM0 = (pivot, card length in mm + rank in [0, 1)), and a card is gone where its length x reach / rank is
	// nearer than the camera; cards of rank min_rank or less never go. reach 0: no cards.
	struct ClusterCards {
		float reach = 0.0f;
		float min_rank = 0.0f;
	};

	struct ClusterPages {
		static constexpr uint32_t INVALID_POSITIONS = 0xFFFFFFFFu;
		Vector<uint8_t> table; // CLUSTER_ROW_SIZE bytes a cluster.
		Vector<uint8_t> indices;
		bool index_16 = false;
		uint32_t cluster_count = 0;
		LocalVector<uint32_t> cluster_first_index;
		LocalVector<uint32_t> cluster_index_count;
		LocalVector<ClusterGroup> groups;
		LocalVector<uint32_t> group_parent_offsets; // groups.size() + 1 entries.
		LocalVector<uint32_t> group_parents;
		// For a cut that keeps to resident groups (rt_cluster_cut.h): per cluster, the group holding it, its
		// hierarchy group (clodBuild's, before page splits) and the one it was simplified from (< 0: original
		// geometry). Hierarchy group h is groups refined_groups[refined_group_offsets[h] .. [h + 1]); it is swapped
		// whole, so it counts as resident only when every part is.
		LocalVector<uint32_t> cluster_group;
		LocalVector<uint32_t> cluster_source_group;
		LocalVector<int32_t> cluster_refined;
		LocalVector<uint32_t> refined_group_offsets;
		LocalVector<uint32_t> refined_groups;
		LocalVector<uint32_t> cluster_position_first;
		LocalVector<float> override_positions;
		uint32_t vertex_bytes = 0; // Bytes a page stores per cluster vertex (the surface's vertex streams), as groups were sized.
		bool foliage = false; // Built for pages only (mesh_set_cluster_foliage()); the resident draw does not use it.
		// Card rows (mesh_set_cluster_foliage_cards()): clusters of leaf cards whose own error is minus the distance at
		// which the shader has shrunk every card in them to nothing; no coarser group stands in for them.
		uint32_t card_clusters = 0;
	};

	enum DefaultRDBuffer {
		DEFAULT_RD_BUFFER_VERTEX,
		DEFAULT_RD_BUFFER_NORMAL,
		DEFAULT_RD_BUFFER_TANGENT,
		DEFAULT_RD_BUFFER_COLOR,
		DEFAULT_RD_BUFFER_TEX_UV,
		DEFAULT_RD_BUFFER_TEX_UV2,
		DEFAULT_RD_BUFFER_CUSTOM0,
		DEFAULT_RD_BUFFER_CUSTOM1,
		DEFAULT_RD_BUFFER_CUSTOM2,
		DEFAULT_RD_BUFFER_CUSTOM3,
		DEFAULT_RD_BUFFER_BONES,
		DEFAULT_RD_BUFFER_WEIGHTS,
		DEFAULT_RD_BUFFER_MAX,
	};

	enum IndirectMultiMesh : uint32_t {
		INDIRECT_MULTIMESH_COMMAND_STRIDE = 5
	};

	struct ClusterBuild;

private:
	static MeshStorage *singleton;

	RID default_rd_storage_buffer;

	/* Mesh */

	RID mesh_default_rd_buffers[DEFAULT_RD_BUFFER_MAX];

	struct MeshInstance;

	// The bytes a released surface's buffers are made again from (mesh buffer residency, step 5c), as uploaded.
	struct BufferHost {
		Vector<uint8_t> vertex; // With the uncompressed normal padding, as the vertex buffer holds it.
		Vector<uint8_t> attribute;
		Vector<uint8_t> index;
		LocalVector<Vector<uint8_t>> lods;
		BitField<RD::BufferCreationBits> vertex_flags = {};
		BitField<RD::BufferCreationBits> other_flags = {};
		bool index_16 = false;
		uint64_t bytes = 0;
	};

	// A heavy surface on Mobile (docs/ideas/mobile-mesh-streaming.md): its far detail levels stay in graphics memory, its near
	// ones come from a file as views ask for them. Between frames only: within one, what is resident does not change, so
	// every pass that clamps a level by _levels_clamp() draws the same one.
	struct SurfaceLevels {
		static constexpr uint32_t NONE = 0xFFFFFFFF;

		uint64_t id = 0; // In level_surfaces; the jobs name their surface by it.
		RID mesh;
		uint32_t resident = 0; // The finest level there is.
		uint32_t vertices = 0; // How many of the vertices.
		uint32_t vertex_padding = 0; // Bytes past the last normal (mesh_add_surface()).
		// What this frame's passes asked for, some of them on threads of their own.
		std::atomic<uint32_t> asked = NONE;
		std::atomic<float> zoom = 0.0f;

		RenderingServerTypes::SurfaceData source; // The surface as it was added, until its file is there.
		MeshLevelFile file;
		bool ready = false; // The file is there.
		bool failed = false; // The file could not be read back: the surface stays at what it has.
		bool frozen = false; // The file went (_levels_freeze()): reported once, and not looked for again.
		uint32_t residency = NONE; // In level_residency, once ready.
		bool loading = false;
		uint32_t reads = 0; // Whole surfaces read back from the file.

		MeshLevelPackFile packs; // Its clusters, once built.
		uint32_t packs_generation = 0; // They went, or others came.
	};

	struct Mesh {
		struct Surface {
			RSE::PrimitiveType primitive = RSE::PRIMITIVE_POINTS;
			uint64_t format = 0;

			uint32_t vertex_count = 0;
			RID vertex_buffer;
			uint32_t vertex_buffer_size = 0;

			RID attribute_buffer;
			uint32_t attribute_buffer_size = 0;

			RID skin_buffer;
			uint32_t skin_buffer_size = 0;

			// A different pipeline needs to be allocated
			// depending on the inputs available in the
			// material.
			// There are never that many geometry/material
			// combinations, so a simple array is the most
			// cache-efficient structure.

			struct Version {
				uint64_t input_mask = 0;
				uint32_t current_buffer = 0;
				uint32_t previous_buffer = 0;
				bool input_motion_vectors = false;
				bool point_size_emulated = false;
				RD::VertexFormatID vertex_format = 0;
				RID vertex_array;
			};

			SpinLock version_lock; //needed to access versions
			Version *versions = nullptr; //allocated on demand
			uint32_t version_count = 0;

			RID index_buffer;
			uint32_t index_buffer_size = 0;
			RID index_array;
			uint32_t index_count = 0;
			// The indices of the full mesh and of every level, one after another, of which index_buffer and lods[].index_buffer
			// are parts: one indirect call draws several levels from it (docs/ideas/gpu-driven-plants.md, "One call for all
			// levels"). None without levels, or on a device without SUPPORTS_BUFFER_RANGES.
			RID joined_index_buffer;
			RID joined_index_array;
			bool joined_index_edited = false; // The full mesh's part can change by itself: levels are drawn one by one.
			float part_thinning_error = 0.0f; // Its mesh's (mesh_set_part_thinning_error()).

			// mesh_set_rt_bone_parts(): the surface's triangles grouped by the bone that carries most of their weight,
			// for the path tracer's rigid bone parts (docs/ideas/rigid-part-trees.md). The index buffer holds the same
			// indices, in the index buffer's format, reordered part by part; each part is (bone, first index, count).
			RID rt_bone_part_index_buffer;
			LocalVector<Vector3i> rt_bone_parts;

			struct LOD {
				float edge_length = 0.0;
				// From this distance the mesh's shader has shrunk to nothing every triangle this level drops, and
				// what is left lies within drop_error of the full mesh (mesh_surface_set_lod_drop_distances()). 0: none.
				float drop_distance = 0.0;
				float drop_error = 0.0;
				uint32_t index_count = 0;
				uint32_t joined_first_index = 0; // Where the level starts in joined_index_buffer.
				RID index_buffer;
				uint32_t index_buffer_size = 0;
				RID index_array;
				// The level's indices are the full mesh's, in order (a plant part's leaves, which thin by record instead): what
				// is made per triangle of the full mesh (an opacity micromap) serves it too.
				bool matches_base = false;
				// Every triangle has two corners in one vertex: a generator's stand-in for "nothing from here on", as a level
				// can't have no indices (a tree's twigs past the distance where they are too thin to show).
				bool draws_nothing = false;
			};

			LOD *lods = nullptr;
			uint32_t lod_count = 0;

			// Clusters (docs/ideas/gpu-driven-plants.md, step 5): per level (0 the full mesh, then each LOD, while they
			// stay big), the level's triangles in cluster order in a second index buffer, and a table of the clusters
			// for culling per cluster on the GPU. Only for big triangle meshes.
			struct ClusterLevel {
				RID index_buffer;
				RID index_array;
				RID table; // ClusterPack::encode_rows(): the clusters' rows and groups
				RID pack; // ClusterPack, in place of the two above where only the Mobile renderer reads the clusters
				// The software rasterizer's per-cluster vertex lists (_mesh_cluster_local_data()), device addressable;
				// only built while software rasterization is on (none: it transforms each triangle's corners).
				RID local_buffer;
				uint32_t local_triangles = 0;
				RID meshlets; // cluster_meshlets(), for the compute rasterizer.
				uint32_t meshlets_table = 0; // Its word where the clusters' table starts.
				uint32_t count = 0;
				// Host copy of the table, for the path tracer's cluster LOD cut (docs/ideas/cluster-lod-streaming.md).
				Vector<uint8_t> table_host;
				uint32_t index_count = 0;
				bool index_16 = false;
				// The level's own indices are in cluster order (ClusterOrder): the clusters draw from them, and
				// index_buffer and index_array stay empty.
				bool own_indices = false;
			};
			ClusterLevel *cluster_levels = nullptr;
			uint32_t cluster_level_count = 0;
			struct ClusterMeshletJob *cluster_meshlet_job = nullptr;
			bool cluster_meshlets_off = false; // These clusters can have none.
			bool cluster_lod_asked = false; // Mesh::cluster_lod_asked.
			bool cluster_dag = false; // level 0 is a cluster LOD hierarchy (step 5c), standing for every LOD
			bool cluster_index_16 = false; // the cluster index buffers' format
			uint64_t cluster_build = 0; // the worker build whose result this surface waits for (0: none)
			// The hierarchy as pages take it: the resident one's (cluster_dag), or a foliage one built for pages only.
			ClusterPages *cluster_pages = nullptr;
			uint32_t streaming_surface = 0xFFFFFFFFu; // GeometryStreaming id of its pages (docs/ideas/geometry-streaming-pool.md).
			// Mesh buffer residency (docs/ideas/geometry-streaming-pool.md "Step 5c"): with
			// rendering/streaming/release_mesh_buffers, a streamed static surface keeps its buffers' bytes on the host
			// and drops the GPU buffers while nothing asks for them (everything drew and traced from pages); the
			// accessors below bring them back (new RIDs, buffer_generation + 1). Holds keep them (the path tracer's).
			BufferHost *buffer_host = nullptr;
			uint32_t buffer_holds = 0;
			uint32_t buffer_generation = 0;
			uint64_t buffer_asked_frame = 0;
			bool buffers_released = false;
			uint64_t cluster_pages_build = 0; // the pages-only build this surface waits for (0: none)
			// Its finer detail levels wait in a file (mesh_storage_levels.cpp); never together with buffer_host.
			SurfaceLevels *levels = nullptr;

			AABB aabb;

			Vector<AABB> bone_aabbs;

			// Transform used in runtime bone AABBs compute.
			// As bone AABBs are saved in Mesh space, but bones animation is in Skeleton space.
			Transform3D mesh_to_skeleton_xform;

			Vector4 uv_scale;

			RID blend_shape_buffer;
			uint32_t blend_shape_buffer_size = 0;

			RID material;

			uint32_t rt_invalidation_counter = 0; // Bump on geometry changes for RT cache invalidation.
			uint32_t rt_content_counter = 0; // rt_invalidation_counter at the last change other than moved vertices.

			// Meshlets for the mesh shading raster path, built on a worker after the surface is added
			// (docs/ideas/raster-mesh-shader-clusters.md). meshlet_lods[0] is the full index buffer, then one
			// range per LOD. Empty until built, and dropped for good when the geometry is edited in place.
			struct MeshletRange {
				uint32_t offset = 0; // First meshlet record.
				uint32_t count = 0;
				uint32_t vertices = 0; // Of the first meshlet: the compute rasterizer packs copies of a level of one.
				uint32_t triangles = 0;
				float edge = 0.0f; // The mean over the triangles of their longest edge, in mesh units.
			};
			RID meshlet_buffer;
			uint64_t meshlet_address = 0;
			LocalVector<MeshletRange> meshlet_lods;
			struct MeshletJob *meshlet_job = nullptr;
			bool meshlets_off = false; // Edited in place, or not a mesh meshlets are built for (mesh_surface_want_meshlets()).

			// What the background builds need, from mesh_add_surface() until the render thread starts them.
			struct BuildRequest {
				RenderingServerTypes::SurfaceData data;
				BitField<RD::BufferCreationBits> storage_flags = 0;
				BitField<RD::BufferCreationBits> other_flags = 0;
			};
			BuildRequest *build_request = nullptr;

			uint32_t render_index = 0;
			uint64_t render_pass = 0;

			uint32_t multimesh_render_index = 0;
			uint64_t multimesh_render_pass = 0;

			uint32_t particles_render_index = 0;
			uint64_t particles_render_pass = 0;

			RID uniform_set;
		};

		uint32_t blend_shape_count = 0;
		RSE::BlendShapeMode blend_shape_mode = RSE::BLEND_SHAPE_MODE_NORMALIZED;

		Surface **surfaces = nullptr;
		uint32_t surface_count = 0;

		bool has_bone_weights = false;
		bool has_moving_vertices = false; // Any surface _surface_moves().

		AABB aabb;
		AABB custom_aabb;
		AABB lod_aabb; // mesh_set_lod_aabb(); no size: not set.
		LocalVector<RID> parts; // mesh_set_parts_bounds(): the part MultiMeshes, whose box mesh_get_aabb() adds
		float part_thinning_error = 0.0f; // mesh_set_part_thinning_error()
		uint32_t parts_thin_step = 0; // mesh_set_parts_thinning(): 0 none, 1-3 keep 3/4, 1/2, 3/8 per level
		RID ray_planes; // mesh_set_parts_ray_planes(): the part MultiMesh the path tracer draws in place of far parts
		float ray_planes_error = 0.0f; // Its error in mesh units, tested as a level's edge length is (ray_planes_take())
		RID ray_cards; // mesh_set_parts_ray_cards(): the part MultiMesh the path tracer draws in place of parts nearer the planes
		float ray_cards_error = 0.0f; // Its error, tested alike
		// No cluster LOD hierarchy (step 5c) for this mesh's surfaces (mesh_set_cluster_lod()).
		bool cluster_lod_off = false;
		// No clusters at all for surfaces added from now on (mesh_set_no_clusters()).
		bool clusters_off = false;
		// Bone parts for the path tracer on every skinned surface (mesh_set_rt_bone_parts()).
		bool rt_bone_parts = false;
		// mesh_set_cluster_lod(true) was called: the hierarchy holds for materials that move the vertices too
		// (mesh_surface_cluster_lod_holds()).
		bool cluster_lod_asked = false;
		// Foliage hierarchies for the geometry pages only (mesh_set_cluster_foliage()).
		bool cluster_foliage = false;
		ClusterCards cluster_cards; // mesh_set_cluster_foliage_cards()
		MotionBounds motion_bounds; // mesh_set_motion_bounds()
		uint64_t skeleton_aabb_version = 0;
		RID skeleton_aabb_rid;

		Vector<RID> material_cache;

		List<MeshInstance *> instances;

		RID shadow_mesh;
		HashSet<Mesh *> shadow_owners;

		String path;

		Dependency dependency;
	};

	mutable RID_Owner<Mesh, true> mesh_owner;

	SafeNumeric<uint64_t> rt_invalidation_version; // Meshes are created on loading threads too.

	/* MESH BUFFER RESIDENCY (docs/ideas/geometry-streaming-pool.md "Step 5c") */

	bool stream_geometry = false; // rendering/streaming/geometry_streaming (restart), where something can read the pages.
	bool release_mesh_buffers = false; // rendering/streaming/release_mesh_buffers (restart).
	// The arrays of surfaces made in the last few frames, as they were given (shared, not copied). Reading a mesh back
	// waits for the graphics card, and code that makes a mesh and then hands it on (a soft body, a cloth) reads it at once.
	struct RecentSurface {
		const Mesh::Surface *surface = nullptr;
		RenderingServerTypes::SurfaceData data;
		uint64_t bytes = 0;
		uint64_t frame = 0;
	};
	static constexpr uint64_t RECENT_FRAMES = 4;
	static constexpr uint64_t RECENT_BYTES = 4 * 1024 * 1024; // all of them; a larger surface is not kept
	LocalVector<RecentSurface> recent_surfaces; // oldest first
	uint64_t recent_bytes = 0;
	Mutex recent_mutex; // Loading threads add surfaces too (mesh_create_from_surfaces()).
	mutable SafeNumeric<int> read_stats_recent; // surfaces read from the list above
	mutable SafeNumeric<int> read_stats_waited; // surfaces read back from the graphics card
	void _recent_add(const Mesh::Surface *p_surface, const RenderingServerTypes::SurfaceData &p_data);
	void _recent_drop(const Mesh::Surface *p_surface);
	void _recent_expire();
	bool _recent_get(const Mesh::Surface *p_surface, RenderingServerTypes::SurfaceData &r_data) const;
	void _recent_expire_locked();
	uint64_t buffer_frame = 0; // update_buffer_residency()'s frame.
	LocalVector<Mesh::Surface *> buffer_surfaces; // Surfaces with a host copy.
	// The GPU buffers of those surfaces, by RID, and holds taken by RID (mesh_buffer_hold()): a holder that keeps only a
	// buffer's address (a path tracer geometry row, a cluster build's source) finds its surface, or nothing once the
	// surface or that buffer is gone, without keeping a pointer to it.
	HashMap<RID, Mesh::Surface *> buffer_rid_surfaces;
	HashMap<RID, uint32_t> buffer_rid_holds;
	void _buffers_map_rids(Mesh::Surface *p_surface, bool p_add);
	static void _surface_create_index_buffers(Mesh::Surface *p_surface, RD::IndexBufferFormat p_format, const Vector<uint8_t> &p_indices, const LocalVector<Vector<uint8_t>> &p_lod_indices, BitField<RD::BufferCreationBits> p_flags);
	struct BufferStats {
		uint32_t released = 0; // Surfaces whose buffers are gone now.
		uint64_t released_bytes = 0;
		uint32_t restores = 0; // Since the last stats line.
		uint64_t restore_usec = 0;
	} buffer_stats;
	void _buffers_keep_host(Mesh::Surface *p_surface, const Vector<uint8_t> &p_vertex, const Vector<uint8_t> &p_attribute, const Vector<uint8_t> &p_index, const RenderingServerTypes::SurfaceData &p_data, BitField<RD::BufferCreationBits> p_vertex_flags, BitField<RD::BufferCreationBits> p_other_flags);
	void _buffers_free_host(Mesh::Surface *p_surface);
	void _buffers_release(Mesh::Surface *p_surface);
	void _buffers_restore(Mesh::Surface *p_surface);
	_FORCE_INLINE_ void _buffers_use(Mesh::Surface *p_surface) {
		p_surface->buffer_asked_frame = buffer_frame;
		if (unlikely(p_surface->buffers_released)) {
			_buffers_restore(p_surface);
		}
	}
	// The path tracer's accessors restore and stamp only: what keeps the addresses (geometry rows, cluster build
	// sources) holds the buffers by RID (mesh_buffer_hold()) or marks them each frame it writes them (mesh_buffer_use()).
	_FORCE_INLINE_ void _buffers_hold_for_raytracing(Mesh::Surface *p_surface) {
		_buffers_use(p_surface);
	}

	/* MESH LEVELS (docs/ideas/mobile-mesh-streaming.md, mesh_storage_levels.cpp) */

	bool mesh_levels_enabled = false; // Mobile, with rendering/streaming/mesh_levels.
	String mesh_level_dir; // rendering/streaming/mesh_level_cache.
	uint64_t mesh_level_next = 1;
	HashMap<uint64_t, Mesh::Surface *> level_surfaces; // Render thread only.
	MeshLevelResidency level_residency;
	HashMap<uint32_t, uint64_t> level_residency_ids; // Its meshes, as level_surfaces' ids.

	// Cuts a surface and writes its file, on a worker (or on the loading thread that adds it).
	struct LevelPrepare {
		uint64_t id = 0;
		uint64_t bytes = 0; // of the source
		RenderingServerTypes::SurfaceData source;
		String dir;
		MeshLevelFile file;
		Error error = OK;
		WorkerThreadPool::TaskID task = WorkerThreadPool::INVALID_TASK_ID;
	};
	LocalVector<LevelPrepare *> level_prepares;
	static constexpr uint64_t LEVELS_WAITING_BYTES = 32 << 20; // Of sources in line for each further task that writes them.

	// Brings levels in: read on a worker, uploaded a few megabytes a frame, then swapped in between two frames.
	struct LevelLoad {
		uint64_t id = 0;
		MeshLevelFile file;
		MeshLevelPackFile packs;
		uint32_t packs_generation = 0;
		uint32_t from = 0; // The level the surface is resident down to.
		uint32_t to = 0; // The level it will be; the same where only clusters are missing.
		LocalVector<MeshLevelFile::Tail> tails; // Levels to..from - 1.
		LocalVector<uint32_t> pack_levels;
		LocalVector<Vector<uint8_t>> pack_bytes;
		Error error = OK; // Of the levels.
		Error pack_error = OK; // Of the clusters: without them the levels are drawn whole.
		WorkerThreadPool::TaskID task = WorkerThreadPool::INVALID_TASK_ID;

		struct Piece {
			RID buffer;
			uint32_t offset = 0;
			Vector<uint8_t> bytes;
		};
		bool reading = true;
		RID vertex_buffer;
		RID attribute_buffer;
		LocalVector<RID> index_buffers;
		LocalVector<RID> pack_buffers;
		LocalVector<Piece> pieces; // Uploaded from the last one.
		uint32_t piece_done = 0; // Bytes of it.
	};
	LocalVector<LevelLoad *> level_loads;

	struct LevelStats {
		uint32_t loads = 0; // Since the last stats line.
		uint32_t drops = 0;
		uint64_t uploaded = 0;
	} level_stats;

	SurfaceLevels *_levels_start(const Mesh *p_mesh, RID p_mesh_rid, Mesh::Surface *p_surface, const RenderingServerTypes::SurfaceData &p_data);
	static void _levels_prepare(void *p_prepare);
	void _levels_register(Mesh::Surface *p_surface);
	void _levels_submit_prepares();
	void _levels_collect_prepares(bool p_wait);
	void _levels_ready(Mesh *p_mesh, Mesh::Surface *p_surface, const MeshLevelFile &p_file);
	bool _levels_source(const Mesh::Surface *p_surface, RenderingServerTypes::SurfaceData &r_data) const;
	String _levels_pack_name(const Mesh *p_mesh, const Mesh::Surface *p_surface) const;
	void _levels_start_clusters(Mesh *p_mesh, Mesh::Surface *p_surface);
	void _levels_clusters_built(Mesh::Surface *p_surface, const ClusterBuild *p_build);
	void _levels_attach_packs(Mesh::Surface *p_surface);
	void _levels_detach_packs(Mesh::Surface *p_surface);
	void _levels_update_bytes(Mesh::Surface *p_surface);
	static void _levels_read(void *p_load);
	void _levels_start_load(Mesh::Surface *p_surface, uint32_t p_level);
	void _levels_begin_upload(LevelLoad *p_load, uint32_t p_vertex_padding);
	uint64_t _levels_upload(LevelLoad *p_load, uint64_t p_max_bytes);
	void _levels_finish_load(LevelLoad *p_load);
	void _levels_free_load(LevelLoad *p_load);
	void _levels_drop(Mesh::Surface *p_surface, uint32_t p_level);
	void _levels_resize(Mesh::Surface *p_surface, uint32_t p_level, RID p_vertex_buffer, RID p_attribute_buffer);
	void _levels_free(Mesh::Surface *p_surface);
	void _levels_free_all();
	// Makes the surface an ordinary one: whole, its vertices in the order they were given in.
	bool _levels_keep_whole(Mesh *p_mesh, uint32_t p_surface);
	void _levels_freeze(Mesh::Surface *p_surface);
	// False where the rest of the surface can't be read any more: its buffers then hold the far levels only, for good.
	_FORCE_INLINE_ bool _levels_leave(Mesh *p_mesh, uint32_t p_surface) {
		return likely(!p_mesh->surfaces[p_surface]->levels) || _levels_keep_whole(p_mesh, p_surface);
	}
	_FORCE_INLINE_ static uint32_t _levels_clamp(const Mesh::Surface *p_surface, uint32_t p_lod) {
		return likely(!p_surface->levels) ? p_lod : MAX(p_lod, p_surface->levels->resident);
	}
	_FORCE_INLINE_ static void _levels_ask(const Mesh::Surface *p_surface, uint32_t p_lod) {
		uint32_t was = p_surface->levels->asked.load(std::memory_order_relaxed);
		while (p_lod < was && !p_surface->levels->asked.compare_exchange_weak(was, p_lod, std::memory_order_relaxed)) {
		}
	}
	_FORCE_INLINE_ static void _levels_see(const Mesh::Surface *p_surface, float p_scale, float p_distance) {
		const float zoom = p_scale / MAX(p_distance, 1e-3f);
		float was = p_surface->levels->zoom.load(std::memory_order_relaxed);
		while (zoom > was && !p_surface->levels->zoom.compare_exchange_weak(was, zoom, std::memory_order_relaxed)) {
		}
	}

	/* MESHLETS */

	bool meshlets_enabled = false; // The mesh shading path draws them.
	bool compute_raster_enabled = false; // The compute rasterizer does (render_compute_raster.cpp).
	bool compute_raster_camera = false; // In the camera's depth prepass too, not in shadow maps alone.
	// A surface's build starts after it has lived this many frames (surfaces replaced sooner never build).
	static constexpr uint32_t MESHLET_SETTLE_FRAMES = 8;
	LocalVector<Mesh::Surface *> meshlet_queue; // Not started, oldest first.
	LocalVector<Mesh::Surface *> meshlet_pending; // Running.
	HashMap<uint64_t, MeshletJob *> meshlet_reads; // By id: asked for by the compute rasterizer, geometry on its way from the GPU.
	uint64_t meshlet_read_id = 0;
	LocalVector<MeshletJob *> meshlet_orphans; // Running, surface dropped: freed when done.
	void _meshlets_request(Mesh::Surface *p_surface, const RenderingServerTypes::SurfaceData &p_data);
	void _meshlets_drop(Mesh::Surface *p_surface);
	void _meshlets_free_all();
	static void _meshlets_build_job(void *p_job);
	bool _meshlets_read(Mesh::Surface *p_surface);
	static void _on_meshlets_read(const Vector<uint8_t> &p_data, uint64_t p_id, int p_part);
	LocalVector<ClusterMeshletJob *> cluster_meshlet_jobs; // Oldest first; those whose surface dropped them too, until done.
	uint64_t cluster_meshlet_id = 0;
	void _cluster_meshlets_process();
	void _cluster_meshlets_drop(Mesh::Surface *p_surface);
	bool _cluster_meshlets_read(ClusterMeshletJob *p_job);
	static void _cluster_meshlets_build_job(void *p_job);
	static void _on_cluster_meshlets_read(const Vector<uint8_t> &p_data, uint64_t p_id, int p_level, bool p_rows);

	uint32_t _next_rt_invalidation_counter() { return uint32_t(rt_invalidation_version.increment()); }
	void _surface_rt_invalidate(Mesh::Surface *p_surface, bool p_moved_only = false) {
		p_surface->rt_invalidation_counter = _next_rt_invalidation_counter();
		if (!p_moved_only) {
			p_surface->rt_content_counter = p_surface->rt_invalidation_counter;
		}
	}

	// A surface whose vertices the CPU moves (cloth, soft bodies: ARRAY_FLAG_USE_DYNAMIC_UPDATE). Its instances get
	// vertex buffers of their own, as skinned ones do, which keep the positions drawn before: motion vectors in both
	// renderers, and an acceleration structure that is refitted instead of built anew.
	static bool _surface_moves(uint64_t p_format) {
		return (p_format & RSE::ARRAY_FLAG_USE_DYNAMIC_UPDATE) && (p_format & RSE::ARRAY_FORMAT_VERTEX) && !(p_format & (RSE::ARRAY_FLAG_USE_2D_VERTICES | RSE::ARRAY_FLAG_COMPRESS_ATTRIBUTES));
	}

	/* Mesh Instance API */

	struct MeshInstance {
		Mesh *mesh = nullptr;
		RID skeleton;
		struct Surface {
			RID vertex_buffer[2];
			RID uniform_set[2];
			uint32_t current_buffer = 0;
			uint32_t previous_buffer = 0;
			uint64_t last_change = 0;

			Mesh::Surface::Version *versions = nullptr; //allocated on demand
			uint32_t version_count = 0;
		};
		LocalVector<Surface> surfaces;
		LocalVector<float> blend_weights;

		RID blend_weights_buffer;
		List<MeshInstance *>::Element *I = nullptr; //used to erase itself
		uint64_t skeleton_version = 0;
		bool dirty = false;
		bool weights_dirty = false;
		SelfList<MeshInstance> weight_update_list;
		SelfList<MeshInstance> array_update_list;
		Transform2D canvas_item_transform_2d;
		MeshInstance() :
				weight_update_list(this), array_update_list(this) {}
	};

	// LOD::draws_nothing.
	static bool _lod_draws_nothing(const Vector<uint8_t> &p_index_data, bool p_index_16);
	Vector<RD::VertexAttribute> _mesh_surface_vertex_attributes(uint64_t p_surface_format, uint64_t p_input_mask, bool p_instanced_surface, bool p_input_motion_vectors, bool p_point_size_emulated, uint32_t &r_position_stride);
	RD::VertexFormatID _mesh_surface_generate_vertex_format(uint64_t p_surface_format, uint64_t p_input_mask, bool p_instanced_surface, bool p_input_motion_vectors, bool p_point_size_emulated, uint32_t &r_position_stride);
	void _mesh_surface_generate_version_for_input_mask(Mesh::Surface::Version &v, Mesh::Surface *s, uint64_t p_input_mask, bool p_input_motion_vectors, bool p_point_size_emulated, MeshInstance::Surface *mis = nullptr, uint32_t p_current_buffer = 0, uint32_t p_previous_buffer = 0);
	void _mesh_surface_clear(Mesh *p_mesh, int p_surface);

	void _mesh_instance_clear(MeshInstance *mi);
	void _mesh_instance_add_surface(MeshInstance *mi, Mesh *mesh, uint32_t p_surface);
	void _mesh_instance_add_surface_buffer(MeshInstance *mi, Mesh *mesh, MeshInstance::Surface *s, uint32_t p_surface, uint32_t p_buffer_index);
	void _mesh_name_buffers(Mesh *p_mesh, uint32_t p_surface);
	void _mesh_instance_remove_surface(MeshInstance *mi, int p_surface);

	mutable RID_Owner<MeshInstance> mesh_instance_owner;

	SelfList<MeshInstance>::List dirty_mesh_instance_weights;
	SelfList<MeshInstance>::List dirty_mesh_instance_arrays;

	/* MultiMesh */

	struct MultiMesh {
		RID mesh;
		float shadow_thin_width = 0.0f; // multimesh_set_shadow_thinning(): 0 none
		float shadow_thin_keep_min = 1.0f;
		int instances = 0;
		RSE::MultimeshTransformFormat xform_format = RSE::MULTIMESH_TRANSFORM_3D;
		bool uses_colors = false;
		bool uses_custom_data = false;
		int visible_instances = -1;
		AABB aabb;
		// The farthest any record's mesh reaches from the record's origin (its basis applied to the mesh's box corners).
		float reach = 0.0f;
		float record_scale = 1.0f; // The longest axis of any record's basis.
		Vector3 used_origin; // Of the first record that has an extent (a pool hides the copies it doesn't use without one).
		AABB custom_aabb;
		bool aabb_dirty = false;
		bool buffer_set = false;
		uint64_t blank_frame = UINT64_MAX; // When its records began blank, set one by one: no motion from those.
		bool indirect = false;
		bool motion_vectors_enabled = false;
		uint32_t motion_vectors_current_offset = 0;
		uint32_t motion_vectors_previous_offset = 0;
		uint64_t motion_vectors_last_change = -1;
		uint32_t bones_per_instance = 1; // Records per drawn instance for particle_trails materials (instance bones).
		bool rt_instanced = false; // Path tracing: one TLAS entry per record even under the merged BLAS triangle cap.
		bool rt_merged = false; // Path tracing: one merged BLAS of all records even over the cap (multimesh_set_rt_merged).
		float rt_offscreen_cull = 0.0f; // Path tracing, rt_instanced: records outside the view under this angle (degrees) are left out; 0 off.
		float rt_bone_part_error = -1.0f; // multimesh_set_rt_bone_part_error(): metres, -1 unknown.
		// multimesh_set_rt_bone_merges(): per merge level, each bone's representative (levels x bones), and per level the
		// most any plant's vertex moves off its own pose there (metres). Empty: no merges.
		LocalVector<int32_t> rt_bone_merge_reps;
		LocalVector<float> rt_bone_merge_errors;
		uint64_t records_version = 0; // Bumped with every DEPENDENCY_CHANGED_MULTIMESH_DATA, motion vectors or not.
		// multimesh_mark_buffer_rd_changed(): one GPU->CPU copy of the records in flight at a time.
		uint32_t rd_readback_ticket = 0; // Bumped by every allocation and every readback issued.
		bool rd_readback_in_flight = false;
		bool rd_readback_again = false;
		bool buffer_pending = false; // Has records, and no buffer yet (_multimesh_make_buffer()).
		uint32_t stride_cache = 0;
		uint32_t color_offset_cache = 0;
		uint32_t custom_data_offset_cache = 0;

		Vector<float> data_cache; //used if individual setting is used
		bool *data_cache_dirty_regions = nullptr;
		uint32_t data_cache_dirty_region_count = 0;
		bool *previous_data_cache_dirty_regions = nullptr;
		uint32_t previous_data_cache_dirty_region_count = 0;

		RID buffer; //storage buffer
		RID uniform_set_3d;
		// Mesh parts drawn under these records (RenderingServer.mesh_set_parts): per part MultiMesh, the set 2 of its
		// draws, these records and state beside the part's records (binding 2). Freed with either buffer by RD.
		HashMap<RID, RID> assembly_uniform_sets;
		RID uniform_set_2d;
		RID command_buffer; //used if indirect setting is used
		// Instance state (docs/ideas/gpu-driven-plants.md): what a material's instance_state() writes in compute each
		// frame, bound beside the records (set 2, binding 1). Header vec4, then this frame's half, then the previous one's
		// (state_previous), then the CULL flags. Held only while a frame draws the MultiMesh (_multimesh_release_states()).
		RID state_buffer;
		bool state_wanted = false; // A material of its mesh has an instance_state().
		bool state_previous = false; // The renderer's motion pass reads the previous frame's half.
		bool state_listed = false; // In multimesh_states_held.
		uint32_t state_per = 0; // vec4s per record
		uint64_t state_frame = UINT64_MAX; // Frame the state was last claimed in (one job a frame).
		uint64_t state_written_frame = UINT64_MAX; // Frame a dispatch that writes the state was last recorded in: a claimed job may still be skipped.
		RID state_compute_set; // The records and the state, for the compute pass (uniform set of its set 1).
		RID cull_compute_set; // The records alone, for the culling pass (docs/ideas/gpu-driven-plants.md, step 2).

		// Baked bone animation (multimesh_set_baked_animation(), docs/ideas/mobile-animated-crowds.md): a compute pass
		// writes every animated instance's bone records each frame from its clip, time and blend.
		struct BakedAnimation {
			uint32_t bone_count = 0;
			uint32_t clip_count = 0;
			AABB bounds; // Every baked pose of the mesh, in its own space.
			RID frames; // Skin matrix rows per frame and bone.
			RID clips; // vec4 per clip.
			RID instances; // 6 vec4 per animated instance.
			RID previous_placements; // 3 vec4 each, once they have been given.
			bool interpolated = false; // They are drawn on their way from those.
			float fraction = 1.0f; // How far along.
			uint32_t instance_count = 0;
			AABB aabb; // The instances' placements of bounds.
			double time = 0.0;
			float speed = 1.0f;
			uint64_t frame = UINT64_MAX; // Frame the records were last written in.
			bool written = false; // Every record matches the current inputs (a paused animation needs no pass).
			MultiMeshPoseSchedule schedule;
			LocalVector<uint32_t> poses; // This frame's, from the schedule.
			uint32_t posed_count = 0; // Figures written in the last frame.
			uint32_t figure_count = 0; // Drawn, when last written.
			RID pose_list; // The same on the GPU, when it is not every figure in order.
			uint32_t pose_list_capacity = 0;
			RID uniform_set;
			RID uniform_set_records; // The records buffer uniform_set was made for.
			// The cards of its far figures (multimesh_set_animation_cards()), a record each.
			RID cards;
			Vector<int> clip_poses; // Per clip: the first pose the cards hold, how many.
			RID clip_poses_buffer;
			RID cards_set;
			RID cards_set_records;
			uint32_t cards_figures = 0; // When last written.
			bool cards_written = false; // They match the current inputs.
			LocalVector<Transform3D> root_frames; // Bone 0's skin matrix per frame, for the cull margin.
			AABB margin_mesh_aabb; // Mesh box cull_margin was measured against.
			float cull_margin = -1.0f; // < 0: not measured yet.
		};
		BakedAnimation *animation = nullptr;
		RID cards_of; // This MultiMesh holds that one's cards.

		bool dirty = false;
		MultiMesh *dirty_list = nullptr;

		RendererMeshStorage::MultiMeshInterpolator interpolator;

		Dependency dependency;
	};

	mutable RID_Owner<MultiMesh, true> multimesh_owner;

	MultiMesh *multimesh_dirty_list = nullptr;

	// MultiMeshes with an instance state buffer. A state is read only in the frame that writes it, so one no frame has
	// drawn for STATE_KEEP_FRAMES gives its buffer back; the next frame that draws it makes it again.
	static constexpr uint64_t STATE_KEEP_FRAMES = 240;
	LocalVector<RID> multimesh_states_held;
	LocalVector<RID> multimesh_states_new; // Made since the last multimesh_clear_unwritten_states().
	uint32_t instance_state_group = UINT32_MAX; // RD::buffer_group_create().
	uint64_t multimesh_states_released_frame = UINT64_MAX;
	static uint32_t _multimesh_state_cull_offset(const MultiMesh *p_multimesh) { // vec4 where the CULL flags start.
		return 1 + (p_multimesh->state_previous ? 2 : 1) * uint32_t(p_multimesh->instances) * p_multimesh->state_per;
	}
	static uint32_t _multimesh_state_vec4s(const MultiMesh *p_multimesh) {
		return _multimesh_state_cull_offset(p_multimesh) + (uint32_t(p_multimesh->instances) + 3) / 4;
	}
	void _multimesh_create_state(RID p_rid, MultiMesh *p_multimesh);
	void _multimesh_free_state(MultiMesh *p_multimesh);
	void _multimesh_state_sets_changed(MultiMesh *p_multimesh);

	struct MultiMeshAnimationShader {
		struct PushConstant {
			uint32_t instance_count;
			uint32_t bone_count;
			uint32_t clip_count;
			uint32_t record_base;

			float time;
			uint32_t previous_base;
			uint32_t pose_count;
			uint32_t use_list;

			float fraction;
			uint32_t pad[3];
		};

		MultimeshAnimationShaderRD shader;
		RID version;
		RID version_shader;
		RID pipeline;
		RID cards_shader;
		RID cards_pipeline;
	} multimesh_animation_shader;

	uint64_t animated_multimeshes_frame = UINT64_MAX;
	void _multimesh_free_animation(MultiMesh *multimesh);
	void _multimesh_free_animation_cards(MultiMesh *multimesh);
	void _multimesh_fit_animation_cards(MultiMesh *multimesh);
	bool _multimesh_animation_cards_pass(MultiMesh *multimesh, uint32_t p_figures, uint64_t p_frame, bool p_uses_motion_vectors, MultiMeshAnimationShader::PushConstant &r_push_constant);
	static LocalVector<AABB> _mesh_get_bone_aabbs(const Mesh *p_mesh);

	void _multimesh_make_local(MultiMesh *multimesh) const;
	void _multimesh_enable_motion_vectors(MultiMesh *multimesh);
	void _multimesh_update_motion_vectors_data_cache(MultiMesh *multimesh);
	bool _multimesh_uses_motion_vectors(MultiMesh *multimesh);
	void _multimesh_mark_dirty(MultiMesh *multimesh, int p_index, bool p_aabb);
	void _multimesh_mark_all_dirty(MultiMesh *multimesh, bool p_data, bool p_aabb);
	void _multimesh_re_create_aabb(MultiMesh *multimesh, const float *p_data, int p_instances);
	void _multimesh_request_rd_readback(MultiMesh *multimesh, RID p_multimesh);
	static void _multimesh_on_rd_readback(const Vector<uint8_t> &p_data, RID p_multimesh, uint32_t p_ticket);

	/* Skeleton */

	struct SkeletonShader {
		struct PushConstant {
			uint32_t has_normal;
			uint32_t has_tangent;
			uint32_t has_skeleton;
			uint32_t has_blend_shape;

			uint32_t vertex_count;
			uint32_t vertex_stride;
			uint32_t skin_stride;
			uint32_t skin_weight_offset;

			uint32_t blend_shape_count;
			uint32_t normalized_blend_shapes;
			uint32_t normal_tangent_stride;
			uint32_t pad1;
			float skeleton_transform_x[2];
			float skeleton_transform_y[2];

			float skeleton_transform_offset[2];
			float inverse_transform_x[2];

			float inverse_transform_y[2];
			float inverse_transform_offset[2];
		};

		enum {
			UNIFORM_SET_INSTANCE = 0,
			UNIFORM_SET_SURFACE = 1,
			UNIFORM_SET_SKELETON = 2,
		};
		enum {
			SHADER_MODE_2D,
			SHADER_MODE_3D,
			SHADER_MODE_MAX
		};

		SkeletonShaderRD shader;
		RID version;
		RID version_shader[SHADER_MODE_MAX];
		RID pipeline[SHADER_MODE_MAX];

		RID default_skeleton_uniform_set;
	} skeleton_shader;

	struct Skeleton {
		bool use_2d = false;
		int size = 0;
		LocalVector<float> data;
		RID buffer;

		bool dirty = false;
		Skeleton *dirty_list = nullptr;
		Transform2D base_transform_2d;

		RID uniform_set_3d;
		RID uniform_set_mi;

		uint64_t version = 1;

		Dependency dependency;
	};

	mutable RID_Owner<Skeleton, true> skeleton_owner;

	_FORCE_INLINE_ void _skeleton_make_dirty(Skeleton *skeleton);

	Skeleton *skeleton_dirty_list = nullptr;

	enum AttributeLocation {
		ATTRIBUTE_LOCATION_PREV_VERTEX = 12,
		ATTRIBUTE_LOCATION_PREV_NORMAL = 13,
		ATTRIBUTE_LOCATION_PREV_TANGENT = 14
	};

public:
	static MeshStorage *get_singleton();

	MeshStorage();
	virtual ~MeshStorage();

	bool free(RID p_rid);

	RID get_default_rd_storage_buffer() const { return default_rd_storage_buffer; }

	/* MESH API */

	bool owns_mesh(RID p_rid) { return mesh_owner.owns(p_rid); }

	virtual RID mesh_allocate() override;
	virtual void mesh_initialize(RID p_mesh) override;
	virtual void mesh_free(RID p_rid) override;

	virtual void mesh_set_blend_shape_count(RID p_mesh, int p_blend_shape_count) override;

	/// Return stride
	virtual void mesh_add_surface(RID p_mesh, const RenderingServerTypes::SurfaceData &p_surface) override;
	virtual void mesh_start_builds(RID p_mesh) override;

	virtual int mesh_get_blend_shape_count(RID p_mesh) const override;

	virtual void mesh_set_blend_shape_mode(RID p_mesh, RSE::BlendShapeMode p_mode) override;
	virtual RSE::BlendShapeMode mesh_get_blend_shape_mode(RID p_mesh) const override;

	virtual void mesh_surface_update_vertex_region(RID p_mesh, int p_surface, int p_offset, const Vector<uint8_t> &p_data) override;
	virtual void mesh_surface_update_attribute_region(RID p_mesh, int p_surface, int p_offset, const Vector<uint8_t> &p_data) override;
	virtual void mesh_surface_update_skin_region(RID p_mesh, int p_surface, int p_offset, const Vector<uint8_t> &p_data) override;
	virtual void mesh_surface_update_index_region(RID p_mesh, int p_surface, int p_offset, const Vector<uint8_t> &p_data) override;
	virtual void mesh_surface_set_index_count(RID p_mesh, int p_surface, int p_count) override;

	virtual void mesh_surface_set_material(RID p_mesh, int p_surface, RID p_material) override;
	virtual RID mesh_surface_get_material(RID p_mesh, int p_surface) const override;

	virtual RenderingServerTypes::SurfaceData mesh_get_surface(RID p_mesh, int p_surface) const override;
	// The same surface without waiting for the GPU, without its LOD indices and blend shapes: r_data gets everything
	// but the arrays, and p_callback(data, part) one of them in a later frame, for each part returned (a bit per
	// SurfaceReadPart; 0: not possible, use mesh_get_surface()). mesh_surface_read_part() puts it in r_data.
	enum SurfaceReadPart {
		SURFACE_READ_VERTEX,
		SURFACE_READ_ATTRIBUTE,
		SURFACE_READ_SKIN,
		SURFACE_READ_INDEX,
	};
	uint32_t mesh_surface_read_async(RID p_mesh, int p_surface, RenderingServerTypes::SurfaceData &r_data, const Callable &p_callback) const;
	static void mesh_surface_read_part(RenderingServerTypes::SurfaceData &r_data, SurfaceReadPart p_part, const PackedByteArray &p_bytes);

	virtual RID mesh_surface_get_vertex_buffer_rd_rid(RID p_mesh, int p_surface) const override;
	virtual RID mesh_surface_get_attribute_buffer_rd_rid(RID p_mesh, int p_surface) const override;
	virtual RID mesh_surface_get_skin_buffer_rd_rid(RID p_mesh, int p_surface) const override;
	virtual RID mesh_surface_get_index_buffer_rd_rid(RID p_mesh, int p_surface) const override;

	virtual int mesh_get_surface_count(RID p_mesh) const override;

	virtual void mesh_set_custom_aabb(RID p_mesh, const AABB &p_aabb) override;
	virtual AABB mesh_get_custom_aabb(RID p_mesh) const override;
	virtual void mesh_set_cluster_lod(RID p_mesh, bool p_enable) override;
	// Renderer-internal meshes the GPU writes (a path tracer dice mesh): their arrays are zeros when added, so a
	// cluster build would cluster nothing, and on a small CPU it holds the low-priority workers pipeline compiles wait on.
	void mesh_set_no_clusters(RID p_mesh);
	// The path tracer may trace this mesh's skinned surfaces as rigid bone parts, one shared BLAS per part posed by its
	// bone (docs/ideas/rigid-part-trees.md): each triangle goes to the bone with the largest summed weight over its
	// vertices. Existing surfaces are grouped from a read-back of their buffers, surfaces added later as they come.
	virtual void mesh_set_rt_bone_parts(RID p_mesh, bool p_enable) override;
	// The surface's bone parts (mesh_set_rt_bone_parts()): the reordered index buffer and its parts (bone, first
	// index, index count); RID() and no parts when it has none.
	_FORCE_INLINE_ RID mesh_surface_get_rt_bone_parts(void *p_surface, const Vector3i *&r_parts, uint32_t &r_count) const {
		const Mesh::Surface *s = reinterpret_cast<const Mesh::Surface *>(p_surface);
		r_parts = s->rt_bone_parts.ptr();
		r_count = s->rt_bone_parts.size();
		return s->rt_bone_part_index_buffer;
	}
	static void group_rt_bone_parts(const uint8_t *p_skin, uint32_t p_skin_stride, bool p_eight_weights, const uint8_t *p_indices, uint32_t p_index_count, bool p_index_16, Vector<uint8_t> &r_indices, LocalVector<Vector3i> &r_parts);
	virtual void mesh_set_cluster_foliage(RID p_mesh, bool p_enable) override;
	virtual void mesh_set_cluster_foliage_cards(RID p_mesh, float p_reach, float p_min_rank) override;
	virtual void mesh_set_motion_bounds(RID p_mesh, const AABB &p_near_aabb, float p_near_distance, float p_displacement, const Vector2 &p_lift) override;
	virtual void mesh_set_part_lean(RID p_mesh, float p_max_angle, float p_card_length) override;
	virtual void mesh_set_lod_aabb(RID p_mesh, const AABB &p_aabb) override;
	// Null: the mesh declares none, and its custom AABB may leave some of its shader's motion out.
	const MotionBounds *mesh_get_motion_bounds(RID p_mesh) const;
	// The same of a part's mesh (mesh_set_parts()), which needs no custom AABB: its rest box grown by the displacement
	// holds its poses.
	const MotionBounds *mesh_get_part_motion_bounds(RID p_mesh) const;
	virtual void mesh_surface_set_lod_drop_distances(RID p_mesh, int p_surface, const Vector<Vector3> &p_levels) override;
	virtual PackedStringArray mesh_bake_geometry_pages(RID p_mesh, const String &p_dir) override;

	virtual AABB mesh_get_aabb(RID p_mesh, RID p_skeleton = RID()) override;
	// Its parts' box (RenderingServer.mesh_set_parts) in mesh space, merged into mesh_get_aabb().
	virtual void mesh_set_parts_bounds(RID p_mesh, const Vector<RID> &p_multimeshes) override;
	// Stochastic simplification of mesh parts (Cook, Halstead, Planck and Ryu 2007): of p_parts part records, those
	// kept at level of detail p_level, the count times 3/4, 1/2 or 3/8 per level from level 1 (step 1-3), rounded up,
	// at least 1. Integer, so the cull fill (multimesh_cull.glsl), the scene shaders and the bounds agree. The kept
	// records grow by sqrt(parts / kept) about their origin to keep the parts' area. p_level counts past a
	// part mesh's levels that thin nothing (parts_thin_level(), mesh_surface_get_whole_lod_count()).
	static _FORCE_INLINE_ uint32_t parts_thin_level(uint32_t p_lod, uint32_t p_whole_levels) {
		return p_lod > p_whole_levels ? p_lod - p_whole_levels : 0u;
	}
	static _FORCE_INLINE_ uint32_t parts_thinned(uint32_t p_parts, uint32_t p_step, uint32_t p_level) {
		if (p_step == 0 || p_parts == 0) {
			return p_parts;
		}
		const uint32_t mul = p_step == 1 ? 192u : (p_step == 2 ? 128u : 96u);
		uint32_t parts = p_parts;
		for (uint32_t i = 0; i < p_level && parts > 1; i++) {
			parts = (parts * mul + 255u) >> 8u;
		}
		return parts;
	}
	// A part MultiMesh's box grown by what its records reach past it when thinning at p_level (or any level, -1) scales
	// them about their origin (parts_thinned()).
	AABB multimesh_get_thinned_aabb(RID p_multimesh, uint32_t p_step, int p_level);
	virtual void mesh_set_parts_thinning(RID p_mesh, float p_keep_per_level) override;
	virtual void mesh_set_part_thinning_error(RID p_mesh, float p_error) override;
	// Its parts' thinning step (assembly word bits 30-31): 0 none, 1-3 keep 3/4, 1/2, 3/8 of the part instances per level.
	uint32_t mesh_get_parts_thin_step(RID p_mesh) const;
	// The part MultiMeshes drawn under the mesh (mesh_set_parts_bounds()).
	const LocalVector<RID> &mesh_get_parts(RID p_mesh) const;
	virtual void mesh_set_parts_ray_planes(RID p_mesh, RID p_planes, float p_error) override;
	// The MultiMesh of the mesh's parts' far planes, and in r_error their error (mesh_set_parts_ray_planes()); RID() for none.
	RID mesh_get_parts_ray_planes(RID p_mesh, float &r_error) const;
	virtual void mesh_set_parts_ray_cards(RID p_mesh, RID p_cards, float p_error) override;
	// The same for the cards (mesh_set_parts_ray_cards()), the level before the planes.
	RID mesh_get_parts_ray_cards(RID p_mesh, float &r_error) const;
	// Whether a record of a mesh whose parts have far planes takes the planes in place of its parts: the planes' error,
	// scaled by the record as a level's edge length is (mesh_surface_get_lod()), against the screen-space threshold times
	// RAY_PLANES_PIXELS. The record's parts and its planes test it alike, so exactly one of them traces it.
	static constexpr float RAY_PLANES_PIXELS = 4.0f;
	static _FORCE_INLINE_ bool ray_planes_take(float p_error, float p_model_scale, float p_distance_threshold, float p_mesh_lod_threshold) {
		return p_error > 0.0f && p_mesh_lod_threshold > 0.0f && p_error * p_model_scale <= p_distance_threshold * p_mesh_lod_threshold * RAY_PLANES_PIXELS;
	}
	// Whether a record whose material moves a vertex at most p_bound metres (vertex_motion_bound) is traced rigid, its
	// motion under RAY_PLANES_PIXELS on screen (plant-assemblies.md step 7c): the same screen-space test, at the same
	// tolerance, as the far planes and the paper's instance merging (NVIDIA, massive dynamic foliage, HPG 2026).
	static _FORCE_INLINE_ bool motion_rests(float p_bound, float p_lod_bias, float p_distance_threshold, float p_mesh_lod_threshold) {
		return p_bound >= 0.0f && p_mesh_lod_threshold > 0.0f && p_bound * p_lod_bias <= p_distance_threshold * p_mesh_lod_threshold * RAY_PLANES_PIXELS;
	}
	// Whether a plant whose joints open at most p_error metres as rigid bone parts (multimesh_set_rt_bone_part_error())
	// is posed as parts rather than captured: the opening under half a pixel, the motion test's screen model
	// (docs/ideas/rigid-part-trees.md).
	static constexpr float BONE_PARTS_PIXELS = 0.5f;
	static _FORCE_INLINE_ bool bone_parts_take(float p_error, float p_lod_bias, float p_distance_threshold, float p_mesh_lod_threshold) {
		return p_error >= 0.0f && p_mesh_lod_threshold > 0.0f && p_error * p_lod_bias <= p_distance_threshold * p_mesh_lod_threshold * BONE_PARTS_PIXELS;
	}
	AABB _mesh_get_own_aabb(RID p_mesh, RID p_skeleton);
	// The rest pose's box, without the custom AABB a vertex-moving shader's owner declares (mesh_get_aabb() returns that
	// one when set). The GPU-driven cull grows each cluster's sphere by how far the custom box reaches past this.
	AABB mesh_get_rest_aabb(RID p_mesh) const;
	AABB mesh_get_lod_aabb(RID p_mesh) const;
	virtual void mesh_set_shadow_mesh(RID p_mesh, RID p_shadow_mesh) override;

	virtual void mesh_set_path(RID p_mesh, const String &p_path) override;
	virtual String mesh_get_path(RID p_mesh) const override;

	virtual void mesh_clear(RID p_mesh) override;
	virtual void mesh_surface_remove(RID p_mesh, int p_surface) override;

	virtual void mesh_debug_usage(List<RenderingServerTypes::MeshInfo> *r_info) override;

	virtual bool mesh_needs_instance(RID p_mesh, bool p_has_skeleton) override;

	_FORCE_INLINE_ const RID *mesh_get_surface_count_and_materials(RID p_mesh, uint32_t &r_surface_count) {
		Mesh *mesh = mesh_owner.get_or_null(p_mesh);
		ERR_FAIL_NULL_V(mesh, nullptr);
		r_surface_count = mesh->surface_count;
		if (r_surface_count == 0) {
			return nullptr;
		}
		if (mesh->material_cache.is_empty()) {
			mesh->material_cache.resize(mesh->surface_count);
			for (uint32_t i = 0; i < r_surface_count; i++) {
				mesh->material_cache.write[i] = mesh->surfaces[i]->material;
			}
		}

		return mesh->material_cache.ptr();
	}

	_FORCE_INLINE_ void *mesh_get_surface(RID p_mesh, uint32_t p_surface_index) {
		Mesh *mesh = mesh_owner.get_or_null(p_mesh);
		ERR_FAIL_NULL_V(mesh, nullptr);
		ERR_FAIL_UNSIGNED_INDEX_V(p_surface_index, mesh->surface_count, nullptr);

		return mesh->surfaces[p_surface_index];
	}

	_FORCE_INLINE_ RID mesh_get_shadow_mesh(RID p_mesh) {
		Mesh *mesh = mesh_owner.get_or_null(p_mesh);
		ERR_FAIL_NULL_V(mesh, RID());

		return mesh->shadow_mesh;
	}

	_FORCE_INLINE_ RSE::PrimitiveType mesh_surface_get_primitive(void *p_surface) {
		Mesh::Surface *surface = reinterpret_cast<Mesh::Surface *>(p_surface);
		return surface->primitive;
	}

	_FORCE_INLINE_ uint32_t mesh_surface_get_vertex_count(void *p_surface) {
		Mesh::Surface *surface = reinterpret_cast<Mesh::Surface *>(p_surface);
		return surface->vertex_count;
	}

	_FORCE_INLINE_ bool mesh_surface_has_cluster_dag(void *p_surface) const {
		return reinterpret_cast<Mesh::Surface *>(p_surface)->cluster_dag;
	}

	// A cluster's row as it is built and as the path tracer reads it on the host; the GPU gets ClusterPack's smaller ones.
	static constexpr uint32_t CLUSTER_ROW_SIZE = 112;
	// Cluster LOD hierarchy groups, the unit a geometry pager moves (docs/ideas/cluster-blas-main.md, nvpro
	// vk_lod_clusters): each fits one CLUSTER_PAGE_SIZE page as GeometryPageBuilder lays it out: a header, per group
	// a 16-byte record and per cluster a 32-byte one (GeometryPageBuilder::PageGroup, PageCluster; asserted in
	// mesh_storage.cpp), each cluster's own vertices (the surface's vertex streams) and 3 bytes per triangle (local
	// indices, counted 4-aligned here), the records, every stream and the indices each starting 16-aligned.
	static constexpr uint32_t CLUSTER_PAGE_SIZE = 128 * 1024;
	static constexpr uint32_t CLUSTER_PAGE_HEADER_BYTES = 80;
	static constexpr uint32_t CLUSTER_PAGE_GROUP_BYTES = 16;
	static constexpr uint32_t CLUSTER_PAGE_CLUSTER_BYTES = 32;
	static constexpr uint32_t CLUSTER_PAGE_ALIGN_SLACK = (4 + 2) * 15; // Up to 4 streams (MAX_STREAMS), records, indices.

	// Step 5's clusters of a level (0 the full mesh, i + 1 LOD i), if it has them (index array of the reordered
	// triangles, table, count).
	_FORCE_INLINE_ uint32_t mesh_surface_get_clusters(void *p_surface, uint32_t p_lod, RID &r_index_array, RID &r_table) const {
		Mesh::Surface *s = reinterpret_cast<Mesh::Surface *>(p_surface);
		if (s->cluster_dag) {
			p_lod = 0; // The hierarchy picks its own detail per cluster.
		}
		if (p_lod >= s->cluster_level_count) {
			return 0;
		}
		r_index_array = s->cluster_levels[p_lod].own_indices ? mesh_surface_get_index_array(p_surface, p_lod) : s->cluster_levels[p_lod].index_array;
		r_table = s->cluster_levels[p_lod].table;
		return s->cluster_levels[p_lod].count;
	}

	// The surface's clusters as one small buffer (ClusterPack), at the level mesh_surface_get_clusters() would take.
	// Returns their count; 0 where it has none.
	_FORCE_INLINE_ uint32_t mesh_surface_get_cluster_pack(void *p_surface, uint32_t p_lod, RID &r_pack) const {
		const Mesh::Surface *s = reinterpret_cast<const Mesh::Surface *>(p_surface);
		const uint32_t level = s->cluster_dag ? 0 : _levels_clamp(s, p_lod);
		if (level >= s->cluster_level_count || !s->cluster_levels[level].pack.is_valid()) {
			return 0;
		}
		r_pack = s->cluster_levels[level].pack;
		return s->cluster_levels[level].count;
	}

	// The index buffer behind mesh_surface_get_clusters()'s index array (device addressable where ray tracing is), and
	// whether its indices are 16 bit.
	_FORCE_INLINE_ RID mesh_surface_get_cluster_index_buffer(void *p_surface, uint32_t p_lod, bool &r_index_16) const {
		Mesh::Surface *s = reinterpret_cast<Mesh::Surface *>(p_surface);
		if (s->cluster_dag) {
			p_lod = 0;
		}
		if (p_lod >= s->cluster_level_count) {
			return RID();
		}
		r_index_16 = s->cluster_index_16;
		if (s->cluster_levels[p_lod].own_indices) {
			const_cast<MeshStorage *>(this)->_buffers_use(s);
			return p_lod == 0 ? s->index_buffer : s->lods[p_lod - 1].index_buffer;
		}
		return s->cluster_levels[p_lod].index_buffer;
	}

	// The software rasterizer's vertex lists for mesh_surface_get_clusters()'s level (_mesh_cluster_local_data()), and
	// the level's triangle count (where the lists start). RID() when the level has none.
	_FORCE_INLINE_ RID mesh_surface_get_cluster_local_buffer(void *p_surface, uint32_t p_lod, uint32_t &r_triangles) const {
		Mesh::Surface *s = reinterpret_cast<Mesh::Surface *>(p_surface);
		if (s->cluster_dag) {
			p_lod = 0;
		}
		if (p_lod >= s->cluster_level_count) {
			return RID();
		}
		r_triangles = s->cluster_levels[p_lod].local_triangles;
		return s->cluster_levels[p_lod].local_buffer;
	}

	// Whether the surface has a hierarchy that is only there with its full mesh (_levels_attach_packs()): from afar it is
	// drawn by its levels instead, and those have to be as fine as the hierarchy would be.
	_FORCE_INLINE_ bool mesh_surface_cluster_dag_streams(void *p_surface) const {
		const Mesh::Surface *s = reinterpret_cast<const Mesh::Surface *>(p_surface);
		return s->levels && s->cluster_dag;
	}

	_FORCE_INLINE_ bool mesh_surface_has_lod(void *p_surface) const {
		Mesh::Surface *s = reinterpret_cast<Mesh::Surface *>(p_surface);
		return s->lod_count > 0;
	}

	// Whether the surface's cluster hierarchy may stand in for it under a material that moves its vertices. The errors are
	// measured on the rest shape, which says nothing of a surface the shader builds (a flat grid raised to a heightfield, a
	// water surface, a cloth read from a texture): simplified there, it draws another shape. It holds where the mesh brings
	// LODs of its own (made on the rest shape as well), where its owner asked for it (mesh_set_cluster_lod()), and for the
	// foliage hierarchies, whose errors are measured with their shader in mind.
	_FORCE_INLINE_ bool mesh_surface_cluster_lod_holds(void *p_surface) const {
		const Mesh::Surface *s = reinterpret_cast<const Mesh::Surface *>(p_surface);
		return s->lod_count > 0 || s->cluster_lod_asked || (s->cluster_pages && s->cluster_pages->foliage);
	}

	// The cluster LOD hierarchy (level 0 when cluster_dag), for the path tracer: its cluster-ordered index buffer and the
	// host copy of its table (CLUSTER_ROW_SIZE bytes a row). 0 when the surface has none.
	_FORCE_INLINE_ uint32_t mesh_surface_get_cluster_dag(void *p_surface, RID &r_index_buffer, uint32_t &r_index_count, bool &r_index_16, Vector<uint8_t> &r_table) const {
		Mesh::Surface *s = reinterpret_cast<Mesh::Surface *>(p_surface);
		if (!s->cluster_dag || s->cluster_level_count == 0) {
			return 0;
		}
		const Mesh::Surface::ClusterLevel &l = s->cluster_levels[0];
		r_index_buffer = l.index_buffer;
		r_index_count = l.index_count;
		r_index_16 = l.index_16;
		r_table = l.table_host;
		return l.count;
	}

	// The cluster LOD hierarchy as the geometry pages take it (ClusterPages), or nullptr when the surface has none yet.
	_FORCE_INLINE_ const ClusterPages *mesh_surface_get_cluster_pages(void *p_surface) const {
		return reinterpret_cast<Mesh::Surface *>(p_surface)->cluster_pages;
	}

	_FORCE_INLINE_ uint32_t mesh_surface_get_lod_count(void *p_surface) const {
		return reinterpret_cast<Mesh::Surface *>(p_surface)->lod_count;
	}

	// The error (edge length) a LOD level was made at, as mesh_surface_get_lod() tests it; 0 for the full mesh.
	_FORCE_INLINE_ float mesh_surface_get_lod_edge_length(void *p_surface, uint32_t p_lod) const {
		Mesh::Surface *s = reinterpret_cast<Mesh::Surface *>(p_surface);
		if (p_lod == 0 || p_lod > s->lod_count) {
			return 0.0f;
		}
		return s->lods[p_lod - 1].edge_length;
	}
	// Where a level starts, in mesh_surface_get_lod()'s units (distance times the LOD multiplier): where its error falls
	// under the threshold, or earlier, where the shader draws none of the triangles it drops
	// (mesh_surface_set_lod_drop_distances()). That is a true distance, so a level that p_floor (a shadow view's texel
	// floor) would reach on its own keeps to its error. p_drop_scale: the instance's scale without the LOD bias's
	// coarsening, 0 to use the error only.
	_FORCE_INLINE_ float mesh_surface_get_lod_start(void *p_surface, uint32_t p_lod, float p_model_scale, float p_mesh_lod_threshold, float p_drop_scale, float p_distance_multiplier, float p_floor) const {
		Mesh::Surface *s = reinterpret_cast<Mesh::Surface *>(p_surface);
		if (p_lod == 0 || p_lod > s->lod_count) {
			return 0.0f;
		}
		const Mesh::Surface::LOD &lod = s->lods[p_lod - 1];
		const float start = Math::abs(lod.edge_length) * p_model_scale / p_mesh_lod_threshold;
		if (lod.drop_distance <= 0.0f || p_drop_scale <= 0.0f) {
			return start;
		}
		const float drop = MAX(lod.drop_distance * p_drop_scale * p_distance_multiplier, lod.drop_error * p_model_scale / p_mesh_lod_threshold);
		return drop > p_floor ? MIN(start, drop) : start;
	}
	// Whether any level may start at a drop distance (mesh_surface_get_lod_start()), a distance from the camera.
	_FORCE_INLINE_ bool mesh_surface_has_lod_drops(void *p_surface) const {
		const Mesh::Surface *s = reinterpret_cast<const Mesh::Surface *>(p_surface);
		for (uint32_t i = 0; i < s->lod_count; i++) {
			if (s->lods[i].drop_distance > 0.0f) {
				return true;
			}
		}
		return false;
	}
	// How many of a part's levels thin nothing: the shadow-only ones (negative edge lengths; finer than every camera level,
	// so the first in the list), and those under its mesh's part thinning error, which only change the part's shape.
	_FORCE_INLINE_ uint32_t mesh_surface_get_whole_lod_count(void *p_surface) const {
		const Mesh::Surface *s = reinterpret_cast<const Mesh::Surface *>(p_surface);
		uint32_t count = 0;
		while (count < s->lod_count && s->lods[count].edge_length < s->part_thinning_error) {
			count++;
		}
		return count;
	}

	// Whether LOD level p_lod draws the full mesh's triangles in order (level 0 always does): what is made per triangle
	// of the full mesh (an opacity micromap) serves the level too.
	_FORCE_INLINE_ bool mesh_surface_lod_matches_base(void *p_surface, uint32_t p_lod) const {
		Mesh::Surface *s = reinterpret_cast<Mesh::Surface *>(p_surface);
		return p_lod == 0 || p_lod > s->lod_count || s->lods[p_lod - 1].matches_base;
	}

	// Whether level p_lod of one surface is level p_lod of the other for every p_lod: a shadow mesh with levels of its own
	// (shadow-only ones come first) counts them differently.
	bool mesh_surface_same_levels(const void *p_surface, const void *p_other) const {
		const Mesh::Surface *a = reinterpret_cast<const Mesh::Surface *>(p_surface);
		const Mesh::Surface *b = reinterpret_cast<const Mesh::Surface *>(p_other);
		bool same = a == b || (a->index_count == b->index_count && a->lod_count == b->lod_count);
		for (uint32_t i = 0; a != b && same && i < a->lod_count; i++) {
			same = a->lods[i].edge_length == b->lods[i].edge_length && a->lods[i].index_count == b->lods[i].index_count;
		}
		return same;
	}

	// Whether LOD level p_lod has no triangle that could cover a pixel: its draws are left out.
	_FORCE_INLINE_ bool mesh_surface_lod_draws_nothing(void *p_surface, uint32_t p_lod) const {
		Mesh::Surface *s = reinterpret_cast<Mesh::Surface *>(p_surface);
		return p_lod > 0 && p_lod <= s->lod_count && s->lods[p_lod - 1].draws_nothing;
	}

	// Indices of LOD level p_lod (1 and up; 0 is the full mesh).
	_FORCE_INLINE_ uint32_t mesh_surface_get_lod_index_count(void *p_surface, uint32_t p_lod) const {
		Mesh::Surface *s = reinterpret_cast<Mesh::Surface *>(p_surface);
		return p_lod == 0 || p_lod > s->lod_count ? s->index_count : s->lods[p_lod - 1].index_count;
	}

	_FORCE_INLINE_ uint32_t mesh_surface_get_vertices_drawn_count(void *p_surface) const {
		Mesh::Surface *s = reinterpret_cast<Mesh::Surface *>(p_surface);
		return s->index_count ? s->index_count : s->vertex_count;
	}

	_FORCE_INLINE_ AABB mesh_surface_get_aabb(void *p_surface) {
		Mesh::Surface *s = reinterpret_cast<Mesh::Surface *>(p_surface);
		return s->aabb;
	}

	struct VertexFetch {
		RID buffer; // Invalid: the location's default buffer.
		uint32_t offset = 0; // Bytes to the first vertex's value.
		uint32_t stride = 0;
		RD::DataFormat format = RD::DATA_FORMAT_MAX;
	};
	void mesh_surface_get_vertex_fetch(void *p_surface, VertexFetch r_fetch[RSE::ARRAY_CUSTOM3 + 1]);
	// Mesh buffer residency (step 5c): once a frame before any list is filled, releases the buffers of surfaces nothing
	// asked for lately and restores those draws asked for (mesh_surface_request_buffers()).
	void update_buffer_residency(uint64_t p_frame);
	// Whether the surface's GPU buffers are there now. A draw that finds them gone falls back (skips the vertex path)
	// and asks for them with mesh_surface_request_buffers(): no buffer is made inside a draw list.
	_FORCE_INLINE_ bool mesh_surface_buffers_resident(void *p_surface) const { return !reinterpret_cast<const Mesh::Surface *>(p_surface)->buffers_released; }
	void mesh_surface_request_buffers(void *p_surface);
	// Restores the buffers now when they are gone (fill/prepare time) and marks them asked for this frame.
	_FORCE_INLINE_ void mesh_surface_use_buffers(void *p_surface) { _buffers_use(reinterpret_cast<Mesh::Surface *>(p_surface)); }
	// Holds: caches that keep the buffers' RIDs or addresses without asking through the accessors every frame.
	void mesh_surface_hold_buffers(void *p_surface);
	void mesh_surface_drop_buffers_hold(void *p_surface);
	// The same by one of the surface's buffers, for holders that keep only its address: a hold on a buffer that is no
	// mesh surface's releasable buffer (a capture buffer, a pool page) does nothing, and a drop after the surface or
	// the buffer went does nothing. Every hold is dropped once.
	void mesh_buffer_hold(RID p_buffer);
	void mesh_buffer_drop_hold(RID p_buffer);
	// Marks the buffer's surface asked for this frame (a geometry row written this frame points into it).
	_FORCE_INLINE_ void mesh_buffer_use(RID p_buffer) {
		if (buffer_rid_surfaces.is_empty() || p_buffer.is_null()) {
			return;
		}
		Mesh::Surface **s = buffer_rid_surfaces.getptr(p_buffer);
		if (s) {
			(*s)->buffer_asked_frame = buffer_frame;
		}
	}
	_FORCE_INLINE_ bool mesh_buffer_residency_active() const { return !buffer_rid_surfaces.is_empty(); }
	_FORCE_INLINE_ uint32_t mesh_surface_get_buffer_generation(void *p_surface) const { return reinterpret_cast<const Mesh::Surface *>(p_surface)->buffer_generation; }
	const BufferStats &get_buffer_stats() const { return buffer_stats; }

	_FORCE_INLINE_ uint64_t mesh_surface_get_format(void *p_surface) {
		Mesh::Surface *s = reinterpret_cast<Mesh::Surface *>(p_surface);
		return s->format;
	}

	_FORCE_INLINE_ Vector4 mesh_surface_get_uv_scale(void *p_surface) {
		Mesh::Surface *s = reinterpret_cast<Mesh::Surface *>(p_surface);
		return s->uv_scale;
	}

	// Get the vertex buffer RID for raytracing device address access.
	_FORCE_INLINE_ RID mesh_surface_get_vertex_buffer(void *p_surface) {
		Mesh::Surface *s = reinterpret_cast<Mesh::Surface *>(p_surface);
		_buffers_hold_for_raytracing(s);
		return s->vertex_buffer;
	}

	_FORCE_INLINE_ uint32_t mesh_surface_get_position_stride(void *p_surface) const {
		Mesh::Surface *s = reinterpret_cast<Mesh::Surface *>(p_surface);
		if (s->format & RSE::ARRAY_FLAG_USE_2D_VERTICES) {
			return sizeof(float) * 2;
		} else if (s->format & RSE::ARRAY_FLAG_COMPRESS_ATTRIBUTES) {
			return sizeof(uint16_t) * 4;
		} else {
			return sizeof(float) * 3;
		}
	}

	// Get the per-mesh-instance skinned/blend-shape vertex buffer for the current frame.
	// Returns RID() when this surface is not deformed (caller should fall back to mesh_surface_get_vertex_buffer).
	_FORCE_INLINE_ RID mesh_instance_get_vertex_buffer(RID p_mesh_instance, uint32_t p_surface_index) {
		MeshInstance *mi = mesh_instance_owner.get_or_null(p_mesh_instance);
		if (!mi || p_surface_index >= mi->surfaces.size()) {
			return RID();
		}
		const MeshInstance::Surface &mis = mi->surfaces[p_surface_index];
		return mis.vertex_buffer[mis.current_buffer];
	}

	// Get the previous-frame skinned vertex buffer (for motion vector reconstruction).
	// Returns the current buffer when the surface was not updated this frame, or when
	// update_mesh_instances() did not double-buffer this surface.
	_FORCE_INLINE_ RID mesh_instance_get_prev_vertex_buffer(RID p_mesh_instance, uint32_t p_surface_index) {
		MeshInstance *mi = mesh_instance_owner.get_or_null(p_mesh_instance);
		if (!mi || p_surface_index >= mi->surfaces.size()) {
			return RID();
		}
		const MeshInstance::Surface &mis = mi->surfaces[p_surface_index];
		uint32_t previous_buffer = RSG::rasterizer->get_frame_number() == mis.last_change ? mis.previous_buffer : mis.current_buffer;
		return mis.vertex_buffer[previous_buffer];
	}

	// Frame number on which this mesh-instance surface was last skinned (0 if never deformed).
	_FORCE_INLINE_ uint64_t mesh_instance_get_last_change(RID p_mesh_instance, uint32_t p_surface_index) {
		MeshInstance *mi = mesh_instance_owner.get_or_null(p_mesh_instance);
		if (!mi || p_surface_index >= mi->surfaces.size()) {
			return 0;
		}
		return mi->surfaces[p_surface_index].last_change;
	}

	// Get the attribute buffer RID for raytracing device address access.
	_FORCE_INLINE_ RID mesh_surface_get_attribute_buffer(void *p_surface) {
		Mesh::Surface *s = reinterpret_cast<Mesh::Surface *>(p_surface);
		_buffers_hold_for_raytracing(s);
		return s->attribute_buffer;
	}

	// Index buffer for raytracing device address access. p_lod is 0 for the base mesh, else LOD index + 1.
	_FORCE_INLINE_ RID mesh_surface_get_index_buffer(void *p_surface, uint32_t p_lod = 0) {
		Mesh::Surface *s = reinterpret_cast<Mesh::Surface *>(p_surface);
		_buffers_use(s);
		if (p_lod == 0) {
			return s->index_buffer;
		} else {
			ERR_FAIL_UNSIGNED_INDEX_V(p_lod - 1, s->lod_count, RID());
			return s->lods[p_lod - 1].index_buffer;
		}
	}

	// Index count for raytracing. p_lod is 0 for the base mesh, else LOD index + 1.
	_FORCE_INLINE_ uint32_t mesh_surface_get_index_count(void *p_surface, uint32_t p_lod = 0) {
		Mesh::Surface *s = reinterpret_cast<Mesh::Surface *>(p_surface);
		p_lod = _levels_clamp(s, p_lod);
		if (p_lod == 0) {
			return s->index_count;
		} else {
			ERR_FAIL_UNSIGNED_INDEX_V(p_lod - 1, s->lod_count, 0);
			return s->lods[p_lod - 1].index_count;
		}
	}

	// A level with a negative edge length is shadow-only (RenderingServer::mesh_create_surface_data_from_arrays()):
	// shadow passes (p_shadow) take it at its absolute error, every other pass skips it.
	_FORCE_INLINE_ uint32_t mesh_surface_get_lod(void *p_surface, float p_model_scale, float p_distance_threshold, float p_mesh_lod_threshold, uint32_t &r_index_count, bool p_shadow = false, float p_drop_scale = 0.0f, float p_distance_multiplier = 1.0f, float p_floor = 0.0f) const {
		Mesh::Surface *s = reinterpret_cast<Mesh::Surface *>(p_surface);

		if (unlikely(s->levels)) {
			_levels_see(s, p_model_scale, p_distance_threshold);
		}

		int32_t current_lod = -1;
		r_index_count = s->index_count;
		for (uint32_t i = 0; i < s->lod_count; i++) {
			if (s->lods[i].edge_length < 0.0f && !p_shadow) {
				continue;
			}
			float screen_size = Math::abs(s->lods[i].edge_length) * p_model_scale / p_distance_threshold;
			if (screen_size > p_mesh_lod_threshold && (p_drop_scale <= 0.0f || s->lods[i].drop_distance <= 0.0f || p_distance_threshold < mesh_surface_get_lod_start(p_surface, i + 1, p_model_scale, p_mesh_lod_threshold, p_drop_scale, p_distance_multiplier, p_floor))) {
				break;
			}
			current_lod = i;
		}
		if (current_lod == -1) {
			return 0;
		} else {
			r_index_count = s->lods[current_lod].index_count;
			return current_lod + 1;
		}
	}

	_FORCE_INLINE_ RID mesh_surface_get_index_array(void *p_surface, uint32_t p_lod) const {
		Mesh::Surface *s = reinterpret_cast<Mesh::Surface *>(p_surface);
		const_cast<MeshStorage *>(this)->_buffers_use(s);
		if (unlikely(s->levels)) {
			// Drawn from what is there; the level asked for comes with a later frame (update_mesh_levels()).
			_levels_ask(s, p_lod);
			p_lod = _levels_clamp(s, p_lod);
		}

		if (p_lod == 0) {
			return s->index_array;
		} else {
			return s->lods[p_lod - 1].index_array;
		}
	}

	// Whether indirect commands can name the surface's levels by their place in one index array.
	_FORCE_INLINE_ bool mesh_surface_has_joined_levels(void *p_surface) const {
		const Mesh::Surface *s = reinterpret_cast<const Mesh::Surface *>(p_surface);
		return s->joined_index_array.is_valid() && !s->joined_index_edited;
	}

	_FORCE_INLINE_ RID mesh_surface_get_joined_index_array(void *p_surface) const {
		Mesh::Surface *s = reinterpret_cast<Mesh::Surface *>(p_surface);
		const_cast<MeshStorage *>(this)->_buffers_use(s);
		return s->joined_index_array;
	}

	// p_lod is 0 for the full mesh, else level index + 1.
	_FORCE_INLINE_ uint32_t mesh_surface_get_joined_first_index(void *p_surface, uint32_t p_lod) const {
		const Mesh::Surface *s = reinterpret_cast<const Mesh::Surface *>(p_surface);
		return p_lod == 0 ? 0 : s->lods[p_lod - 1].joined_first_index;
	}

	_FORCE_INLINE_ uint32_t mesh_surface_get_rt_invalidation_counter(void *p_surface) const {
		Mesh::Surface *s = reinterpret_cast<Mesh::Surface *>(p_surface);
		return s->rt_invalidation_counter;
	}

	// The same without moved vertices, for what reads them from a mesh instance's own buffers.
	_FORCE_INLINE_ uint32_t mesh_surface_get_rt_content_counter(void *p_surface) const {
		Mesh::Surface *s = reinterpret_cast<Mesh::Surface *>(p_surface);
		return s->rt_content_counter;
	}

	// Advances whenever any mesh surface's rt_invalidation_counter is assigned.
	uint64_t mesh_get_rt_invalidation_version() const { return rt_invalidation_version.get(); }

	_FORCE_INLINE_ void mesh_surface_get_vertex_arrays_and_format(void *p_surface, uint64_t p_input_mask, bool p_input_motion_vectors, bool p_point_size_emulated, RID &r_vertex_array_rd, RD::VertexFormatID &r_vertex_format) {
		Mesh::Surface *s = reinterpret_cast<Mesh::Surface *>(p_surface);
		_buffers_use(s);

		s->version_lock.lock();

		//there will never be more than, at much, 3 or 4 versions, so iterating is the fastest way

		for (uint32_t i = 0; i < s->version_count; i++) {
			if (s->versions[i].input_mask != p_input_mask || s->versions[i].input_motion_vectors != p_input_motion_vectors || s->versions[i].point_size_emulated != p_point_size_emulated) {
				// Find the version that matches the inputs required.
				continue;
			}

			//we have this version, hooray
			r_vertex_format = s->versions[i].vertex_format;
			r_vertex_array_rd = s->versions[i].vertex_array;
			s->version_lock.unlock();
			return;
		}

		uint32_t version = s->version_count;
		s->version_count++;
		s->versions = (Mesh::Surface::Version *)memrealloc(s->versions, sizeof(Mesh::Surface::Version) * s->version_count);

		_mesh_surface_generate_version_for_input_mask(s->versions[version], s, p_input_mask, p_input_motion_vectors, p_point_size_emulated);

		r_vertex_format = s->versions[version].vertex_format;
		r_vertex_array_rd = s->versions[version].vertex_array;

		s->version_lock.unlock();
	}

	// Whether its vertices were written this frame over others of the last, which motion vectors can tell apart.
	_FORCE_INLINE_ bool mesh_instance_surface_moved(RID p_mesh_instance, uint64_t p_surface_index) const {
		const MeshInstance *mi = mesh_instance_owner.get_or_null(p_mesh_instance);
		ERR_FAIL_NULL_V(mi, false);
		ERR_FAIL_UNSIGNED_INDEX_V(p_surface_index, mi->surfaces.size(), false);
		const MeshInstance::Surface &mis = mi->surfaces[p_surface_index];
		return mis.last_change == RSG::rasterizer->get_frame_number() && mis.previous_buffer != mis.current_buffer;
	}

	_FORCE_INLINE_ void mesh_instance_surface_get_vertex_arrays_and_format(RID p_mesh_instance, uint64_t p_surface_index, uint64_t p_input_mask, bool p_input_motion_vectors, bool p_point_size_emulated, RID &r_vertex_array_rd, RD::VertexFormatID &r_vertex_format) {
		MeshInstance *mi = mesh_instance_owner.get_or_null(p_mesh_instance);
		ERR_FAIL_NULL(mi);
		Mesh *mesh = mi->mesh;
		ERR_FAIL_UNSIGNED_INDEX(p_surface_index, mesh->surface_count);

		MeshInstance::Surface *mis = &mi->surfaces[p_surface_index];
		Mesh::Surface *s = mesh->surfaces[p_surface_index];
		uint32_t current_buffer = mis->current_buffer;

		// Using the previous buffer is only allowed if the surface was updated this frame and motion vectors are required.
		uint32_t previous_buffer = p_input_motion_vectors && (RSG::rasterizer->get_frame_number() == mis->last_change) ? mis->previous_buffer : current_buffer;

		s->version_lock.lock();

		//there will never be more than, at much, 3 or 4 versions, so iterating is the fastest way

		for (uint32_t i = 0; i < mis->version_count; i++) {
			if (mis->versions[i].input_mask != p_input_mask || mis->versions[i].input_motion_vectors != p_input_motion_vectors) {
				// Find the version that matches the inputs required.
				continue;
			}

			if (mis->versions[i].current_buffer != current_buffer || mis->versions[i].previous_buffer != previous_buffer) {
				// Find the version that corresponds to the correct buffers that should be used.
				continue;
			}

			//we have this version, hooray
			r_vertex_format = mis->versions[i].vertex_format;
			r_vertex_array_rd = mis->versions[i].vertex_array;
			s->version_lock.unlock();
			return;
		}

		uint32_t version = mis->version_count;
		mis->version_count++;
		mis->versions = (Mesh::Surface::Version *)memrealloc(mis->versions, sizeof(Mesh::Surface::Version) * mis->version_count);

		_mesh_surface_generate_version_for_input_mask(mis->versions[version], s, p_input_mask, p_input_motion_vectors, p_point_size_emulated, mis, current_buffer, previous_buffer);

		r_vertex_format = mis->versions[version].vertex_format;
		r_vertex_array_rd = mis->versions[version].vertex_array;

		s->version_lock.unlock();
	}

	_FORCE_INLINE_ RID mesh_get_default_rd_buffer(DefaultRDBuffer p_buffer) {
		ERR_FAIL_INDEX_V(p_buffer, DEFAULT_RD_BUFFER_MAX, RID());
		return mesh_default_rd_buffers[p_buffer];
	}

	_FORCE_INLINE_ uint32_t mesh_surface_get_render_pass_index(RID p_mesh, uint32_t p_surface_index, uint64_t p_render_pass, uint32_t *r_index) {
		Mesh *mesh = mesh_owner.get_or_null(p_mesh);
		Mesh::Surface *s = mesh->surfaces[p_surface_index];

		if (s->render_pass != p_render_pass) {
			(*r_index)++;
			s->render_pass = p_render_pass;
			s->render_index = *r_index;
		}

		return s->render_index;
	}

	_FORCE_INLINE_ uint32_t mesh_surface_get_multimesh_render_pass_index(RID p_mesh, uint32_t p_surface_index, uint64_t p_render_pass, uint32_t *r_index) {
		Mesh *mesh = mesh_owner.get_or_null(p_mesh);
		Mesh::Surface *s = mesh->surfaces[p_surface_index];

		if (s->multimesh_render_pass != p_render_pass) {
			(*r_index)++;
			s->multimesh_render_pass = p_render_pass;
			s->multimesh_render_index = *r_index;
		}

		return s->multimesh_render_index;
	}

	_FORCE_INLINE_ uint32_t mesh_surface_get_particles_render_pass_index(RID p_mesh, uint32_t p_surface_index, uint64_t p_render_pass, uint32_t *r_index) {
		Mesh *mesh = mesh_owner.get_or_null(p_mesh);
		Mesh::Surface *s = mesh->surfaces[p_surface_index];

		if (s->particles_render_pass != p_render_pass) {
			(*r_index)++;
			s->particles_render_pass = p_render_pass;
			s->particles_render_index = *r_index;
		}

		return s->particles_render_index;
	}

	_FORCE_INLINE_ RD::VertexFormatID mesh_surface_get_vertex_format(void *p_surface, uint64_t p_input_mask, bool p_instanced_surface, bool p_input_motion_vectors, bool p_point_size_emulated) {
		Mesh::Surface *s = reinterpret_cast<Mesh::Surface *>(p_surface);
		uint32_t position_stride = 0;
		return _mesh_surface_generate_vertex_format(s->format, p_input_mask, p_instanced_surface, p_input_motion_vectors, p_point_size_emulated, position_stride);
	}

	Dependency *mesh_get_dependency(RID p_mesh) const;

	/* MESH INSTANCE API */

	bool owns_mesh_instance(RID p_rid) const { return mesh_instance_owner.owns(p_rid); }

	virtual RID mesh_instance_create(RID p_base) override;
	virtual void mesh_instance_free(RID p_rid) override;
	virtual void mesh_instance_set_skeleton(RID p_mesh_instance, RID p_skeleton) override;
	virtual void mesh_instance_set_blend_shape_weight(RID p_mesh_instance, int p_shape, float p_weight) override;
	virtual void mesh_instance_check_for_update(RID p_mesh_instance) override;
	virtual void mesh_instance_set_canvas_item_transform(RID p_mesh_instance, const Transform2D &p_transform) override;
	virtual void update_mesh_instances() override;

	/* CLUSTERS (docs/ideas/gpu-driven-plants.md, step 5): built on a worker, attached on the render thread */

	struct ClusterBuildLevel {
		Vector<uint8_t> indices;
		Vector<uint8_t> table;
		Vector<uint8_t> local; // _mesh_cluster_local_data(), when ClusterBuild::local
		Vector<uint8_t> pack; // ClusterPack: its rows, or with ClusterBuild::pack the triangles too, in place of the indices
		uint32_t count = 0;
		bool own_indices = false; // `indices` is the level's own index data, already in cluster order
	};
	struct ClusterBuild {
		RID mesh;
		uint32_t surface = 0;
		uint64_t id = 0;
		RenderingServerTypes::SurfaceData data; // copy-on-write copies of the surface's arrays
		// A surface whose levels wait in a file: read from it when the build starts, its packs written beside it.
		bool from_file = false;
		MeshLevelFile level_file;
		String pack_file;
		Error pack_error = OK;
		bool index_16 = false;
		uint32_t min_triangles = 0;
		bool lod = false;
		bool local = false; // also the software rasterizer's vertex lists
		bool pack = false; // ClusterPack alone: only the Mobile renderer reads them
		bool pages_only = false; // A foliage hierarchy for the pages (mesh_set_cluster_foliage()), no GPU buffers.
		float foliage_coverage_error = 0.0f; // rendering/gpu_driven/cluster_foliage_coverage_error when it started.
		ClusterCards cards; // The mesh's leaf cards (foliage only).
		uint32_t vertex_bytes = 0;
		WorkerThreadPool::TaskID task = WorkerThreadPool::INVALID_TASK_ID;
		SafeFlag cancelled; // Its surface went, or the server is closing: the build stops at its next check.
		// Where the surface's arrays are while the build waits (Mobile, _cluster_builds_read()).
		enum Arrays {
			ARRAYS_HELD, // in data
			ARRAYS_ON_DEVICE, // dropped: the surface's buffers have them
			ARRAYS_READING, // on their way back
		};
		Arrays arrays = ARRAYS_HELD;
		uint32_t reads_pending = 0;
		uint64_t array_bytes = 0;
		// Results.
		bool dag = false;
		LocalVector<ClusterBuildLevel> levels;
		ClusterPages *pages = nullptr; // The hierarchy's, when dag; handed to the surface or freed with the build.
		bool stream = false; // rendering/streaming/geometry_streaming when the build started: also build the pages.
		GeometryPageBuilder::Output *page_output = nullptr; // Its geometry pages, when stream (and no page file).
		// rendering/streaming/geometry_page_cache when the build started (empty: pages stay in system memory).
		String page_cache;
		String page_file; // The pages on disk (stage B), when the cache had or took them; page_output then is gone.
		~ClusterBuild() {
			if (pages) {
				memdelete(pages);
			}
			if (page_output) {
				memdelete(page_output);
			}
		}
	};
	// Builds wait here (main thread only) until a worker slot frees: at most _cluster_builds_running_max() run at
	// once, so a scene that makes and frees meshes faster than the workers finish holds only the arrays of meshes
	// still alive (a waiting build of a freed surface is dropped at once, its arrays with it).
	LocalVector<ClusterBuild *> cluster_build_queue;
	LocalVector<ClusterBuild *> cluster_builds; // submitted to the worker pool
	uint64_t cluster_build_next = 1;
	// mesh_set_cluster_foliage() on a mesh that already has surfaces reads their buffers back without stalling (the
	// RD's asynchronous downloads), then starts the foliage build; keyed by the id the surface waits for
	// (cluster_pages_build), so a surface freed or switched again meanwhile drops it.
	struct FoliageReadback {
		RID mesh;
		uint32_t surface = 0;
		RenderingServerTypes::SurfaceData data;
		uint32_t pending = 0;
		bool pages_only = true; // false: plain culling clusters, for a surface whose hierarchy was turned off.
	};
	HashMap<uint64_t, FoliageReadback> foliage_readbacks;
	void _foliage_readback_start(Mesh *p_mesh, RID p_mesh_rid, uint32_t p_surface, bool p_pages_only = true);
	static void _foliage_readback_landed(const Vector<uint8_t> &p_data, uint64_t p_id, int p_part);
	static void _cluster_build_task(void *p_build);
	static void _cluster_build_run(ClusterBuild *p_build);
	static void _cluster_build_levels(ClusterBuild *p_build);
	void _cluster_builds_submit();
	// On Mobile the waiting builds hold at most this much of their surfaces' arrays; the others' stay in the surfaces'
	// buffers alone and are read back, a step a frame, as the line moves on (docs/ideas/mobile-cluster-culling.md).
	static constexpr uint64_t CLUSTER_QUEUE_BYTES = 32 << 20;
	static constexpr uint64_t CLUSTER_QUEUE_READ_BYTES = 4 << 20; // a frame
	struct ClusterQueueStats {
		uint32_t builds = 0;
		uint32_t read_back = 0;
		uint64_t bytes = 0; // of all builds
		uint64_t held_peak = 0;
	} cluster_queue_stats; // since the line was last empty
	uint64_t _cluster_builds_held_bytes() const;
	void _cluster_builds_read();
	bool _cluster_build_read(ClusterBuild *p_build);
	static void _cluster_build_read_landed(const Vector<uint8_t> &p_data, uint64_t p_id, int p_part);
	static void _surface_read_trim(uint64_t p_format, Vector<uint8_t> &r_vertex_data);
	// p_keep_foliage_pages: the resident hierarchy goes, a foliage one built for pages stays (its mesh's opt-out).
	void _surface_free_clusters(Mesh::Surface &r_surface, bool p_keep_foliage_pages = false);
	void _surface_start_builds(Mesh *p_mesh, RID p_mesh_rid, uint32_t p_surface);
	void _surface_start_cluster_build(Mesh *p_mesh, Mesh::Surface *p_surface_data, RID p_mesh_rid, uint32_t p_surface, const RenderingServerTypes::SurfaceData &p_data, bool p_pages_only, bool p_plain = false, const String &p_pack_file = String());
	// Whether the renderer has a cluster path and collects builds with process_cluster_builds() (Forward+ turns it on at
	// start, Mobile with cluster_culling_mobile). Off, no surface queues a cluster build: each would keep its copy of the
	// arrays for the life of the mesh and never use it. p_draw_only (Mobile): a compute pass reads the clusters' indices,
	// and nothing streams or ray traces them, so no pages, host copies or vertex lists are kept.
	bool cluster_builds_enabled = false;
	bool cluster_builds_draw_only = false;
	// Whether this device can draw streamed geometry from its pages (rendering/streaming/raster_pages).
	static bool geometry_pages_drawable();
	void set_cluster_builds_enabled(bool p_enabled, bool p_draw_only = false) {
		cluster_builds_enabled = p_enabled;
		cluster_builds_draw_only = p_draw_only;
	}
	// Attaches the builds the workers finished and starts the next (RendererCompositorRD::begin_frame(), once a frame,
	// whether or not any viewport draws 3D: a build waiting on a drawn frame held the queue through a loading screen).
	void process_cluster_builds(); // Also pumps geometry streaming once a frame.
	// Whether heavy meshes added from now on keep their finer levels in a file (the Mobile renderer, at start).
	void set_mesh_levels_enabled(bool p_enabled);
	// Once a frame before any list is filled: brings in the levels the last frame asked for, drops what the budget has no
	// room for.
	void update_mesh_levels(uint64_t p_frame);
	// For what reads a mesh's vertices by number, or draws it by counts of its own: whole from now on, as it was added.
	void mesh_surface_keep_whole(RID p_mesh, uint32_t p_surface);
	void mesh_keep_whole(RID p_mesh); // Every surface, where the mesh is there.
	// Surfaces whose clusters are still building or queued (RenderingServer.RENDERING_NOT_READY_MESH_CLUSTER_BUILDS):
	// until they attach, those surfaces draw without their clusters and their cluster buffers are still to come.
	uint32_t get_cluster_builds_pending() const { return cluster_builds.size() + cluster_build_queue.size(); }

	/* GEOMETRY STREAMING (docs/ideas/geometry-streaming-pool.md): surfaces whose hierarchy has pages */
	GeometryStreaming *geometry_streaming = nullptr; // Created with the first streamed surface.
	GeometryPageRaster *geometry_page_raster = nullptr; // get_geometry_page_raster().
	uint64_t geometry_streaming_frame = 0;
	void _surface_attach_streaming(Mesh::Surface &r_surface, ClusterBuild *p_build);
	void _surface_drop_streaming(Mesh::Surface &r_surface);
	void _geometry_streaming_update();

	GeometryStreaming *get_geometry_streaming() const { return geometry_streaming; }
	// The raster's page traversal (step 4), when rendering/streaming/raster_pages is on and the device can read pages;
	// created on first use.
	GeometryPageRaster *get_geometry_page_raster();
	// The vertex fetch layout the mesh shading path reads (16 words, scene_forward_clustered_mesh_inc.glsl): words 0-3
	// (buffer addresses) zero, 4-14 strides, attribute offsets, arrays and custom formats of p_format, vertex count.
	static void mesh_fetch_header(uint64_t p_format, uint32_t p_vertex_count, uint32_t *r_words);
	// The raster traversal's table of a streamed surface (GeometryPageRaster, docs/ideas/geometry-streaming-pool.md
	// step 4), PAGE_RASTER_* words: the page fetch header, then one row per hierarchy cluster (the cut's bounds and
	// errors, its groups, the page group holding it and its index there), sorted by the own group's error, largest
	// first, then the hierarchy-group table the rows point into, then a sphere holding every row's own sphere (4 words).
	// False when the surface has no pages or its hierarchy can't be cut by groups.
	enum {
		PAGE_RASTER_HEADER_WORDS = 16,
		PAGE_RASTER_ROW_WORDS = 16,
	};
	bool mesh_surface_get_page_raster_table(void *p_surface, LocalVector<uint32_t> &r_words) const;
	// The surface's GeometryStreaming id (group = its ClusterPages group index), 0xFFFFFFFF when it has no pages.
	_FORCE_INLINE_ uint32_t mesh_surface_get_streaming(void *p_surface) const {
		return reinterpret_cast<Mesh::Surface *>(p_surface)->streaming_surface;
	}

	// Uploads finished meshlet builds. Called once a frame.
	void meshlets_process();
	bool meshlets_is_enabled() const { return meshlets_enabled; }
	// The compute rasterizer draws this surface: its meshlets are built, if it can have any. Without the mesh shading path
	// no other surface gets them, so they take memory only where they are used.
	void mesh_surface_want_meshlets(void *p_surface);
	void mesh_surface_want_cluster_meshlets(void *p_surface); // Of its cluster levels.
	bool compute_raster_is_enabled() const { return compute_raster_enabled; }
	bool compute_raster_draws_camera() const { return compute_raster_camera; }
	static uint32_t cluster_meshlets(uint64_t p_format, uint32_t p_vertex_count, const Vector<uint8_t> &p_indices, bool p_index_16, const Vector<uint8_t> &p_rows, uint32_t p_count, LocalVector<uint32_t> &r_words);
	// Meshlets of a surface at a LOD (0 = full detail, 1.. = the surface LODs). False while not built.
	_FORCE_INLINE_ bool mesh_surface_get_meshlets(void *p_surface, uint32_t p_lod, uint64_t &r_address, uint32_t &r_offset, uint32_t &r_count) const {
		const Mesh::Surface *s = reinterpret_cast<const Mesh::Surface *>(p_surface);
		const_cast<MeshStorage *>(this)->_buffers_use(const_cast<Mesh::Surface *>(s)); // The meshlets' header holds the buffers' addresses.
		if (s->meshlet_address == 0 || p_lod >= s->meshlet_lods.size()) {
			return false;
		}
		r_address = s->meshlet_address;
		r_offset = s->meshlet_lods[p_lod].offset;
		r_count = s->meshlet_lods[p_lod].count;
		return true;
	}
	struct MeshletLevel {
		RID buffer;
		uint64_t address = 0;
		uint32_t first = 0;
		uint32_t count = 0;
		uint32_t vertices = 0; // Of its first meshlet.
		uint32_t triangles = 0;
		float edge = 0.0f; // Mean longest edge of its triangles, in mesh units.
		uint32_t clusters_at = 0; // A cluster level's: the word its table of clusters starts at.
	};
	// The meshlets of mesh_surface_get_clusters()'s level.
	_FORCE_INLINE_ bool mesh_surface_get_cluster_meshlets(void *p_surface, uint32_t p_lod, MeshletLevel &r_level) const {
		Mesh::Surface *s = reinterpret_cast<Mesh::Surface *>(p_surface);
		const uint32_t level = s->cluster_dag ? 0 : p_lod;
		if (level >= s->cluster_level_count || !s->cluster_levels[level].meshlets.is_valid()) {
			return false;
		}
		const_cast<MeshStorage *>(this)->_buffers_use(s); // Their header holds the buffers' addresses.
		r_level.buffer = s->cluster_levels[level].meshlets;
		r_level.address = RD::get_singleton()->buffer_get_device_address(r_level.buffer);
		r_level.clusters_at = s->cluster_levels[level].meshlets_table;
		return true;
	}
	_FORCE_INLINE_ bool mesh_surface_get_meshlet_level(void *p_surface, uint32_t p_lod, MeshletLevel &r_level) const {
		if (!mesh_surface_get_meshlets(p_surface, p_lod, r_level.address, r_level.first, r_level.count)) {
			return false;
		}
		const Mesh::Surface *s = reinterpret_cast<const Mesh::Surface *>(p_surface);
		r_level.buffer = s->meshlet_buffer;
		r_level.vertices = s->meshlet_lods[p_lod].vertices;
		r_level.triangles = s->meshlet_lods[p_lod].triangles;
		r_level.edge = s->meshlet_lods[p_lod].edge;
		return true;
	}

	/* MULTIMESH API */

	bool owns_multimesh(RID p_rid) { return multimesh_owner.owns(p_rid); }

	virtual RID _multimesh_allocate() override;
	virtual void _multimesh_initialize(RID p_multimesh) override;
	virtual void _multimesh_free(RID p_rid) override;

	virtual void _multimesh_allocate_data(RID p_multimesh, int p_instances, RSE::MultimeshTransformFormat p_transform_format, bool p_use_colors = false, bool p_use_custom_data = false, bool p_use_indirect = false) override;
	virtual int _multimesh_get_instance_count(RID p_multimesh) const override;

	virtual void _multimesh_set_mesh(RID p_multimesh, RID p_mesh) override;
	virtual void _multimesh_instance_set_transform(RID p_multimesh, int p_index, const Transform3D &p_transform) override;
	virtual void _multimesh_instance_set_transform_2d(RID p_multimesh, int p_index, const Transform2D &p_transform) override;
	virtual void _multimesh_instance_set_color(RID p_multimesh, int p_index, const Color &p_color) override;
	virtual void _multimesh_instance_set_custom_data(RID p_multimesh, int p_index, const Color &p_color) override;

	virtual RID _multimesh_get_mesh(RID p_multimesh) const override;

	virtual Transform3D _multimesh_instance_get_transform(RID p_multimesh, int p_index) const override;
	virtual Transform2D _multimesh_instance_get_transform_2d(RID p_multimesh, int p_index) const override;
	virtual Color _multimesh_instance_get_color(RID p_multimesh, int p_index) const override;
	virtual Color _multimesh_instance_get_custom_data(RID p_multimesh, int p_index) const override;

	virtual void _multimesh_set_buffer(RID p_multimesh, const Vector<float> &p_buffer) override;
	virtual RID _multimesh_get_command_buffer_rd_rid(RID p_multimesh) const override;
	virtual RID _multimesh_get_buffer_rd_rid(RID p_multimesh) const override;
	virtual void _multimesh_mark_buffer_rd_changed(RID p_multimesh) override;
	virtual void _multimesh_set_buffer_range(RID p_multimesh, int p_first_instance, const Vector<float> &p_buffer) override;
	virtual void multimesh_set_shadow_thinning(RID p_multimesh, float p_blade_width, float p_keep_min) override;
	virtual void multimesh_set_baked_animation(RID p_multimesh, int p_bone_count, const Vector<float> &p_frames, const Vector<float> &p_clips, const AABB &p_bounds) override;
	virtual void multimesh_set_animated_instances(RID p_multimesh, const Vector<float> &p_instances, const Vector<float> &p_previous_placements) override;
	virtual void multimesh_set_animated_instances_fraction(RID p_multimesh, float p_fraction) override;
	virtual void multimesh_set_animation_time(RID p_multimesh, double p_time) override;
	virtual double multimesh_get_animation_time(RID p_multimesh) const override;
	virtual void multimesh_set_animation_speed(RID p_multimesh, float p_speed) override;
	virtual int multimesh_get_animation_posed_count(RID p_multimesh) const override;
	virtual void multimesh_set_animation_cards(RID p_multimesh, RID p_cards, const Vector<int> &p_clip_poses) override;
	virtual RID multimesh_get_animation_cards(RID p_multimesh) const override;
	virtual float multimesh_get_animation_scale(RID p_multimesh) const override;
	virtual void multimesh_set_animation_views(RID p_multimesh, const LocalVector<MultiMeshPoseSchedule::View> &p_views, float p_threshold) override;
	// Once per frame, before culling: advance and write the records of every animated MultiMesh.
	void _update_animated_multimeshes();
	virtual void _multimesh_set_bones_per_instance(RID p_multimesh, int p_bones) override;
	virtual int _multimesh_get_bones_per_instance(RID p_multimesh) const override;
	virtual void _multimesh_set_rt_instanced(RID p_multimesh, bool p_instanced) override;
	virtual bool _multimesh_is_rt_instanced(RID p_multimesh) const override;
	virtual void _multimesh_set_rt_merged(RID p_multimesh, bool p_merged) override;
	virtual bool _multimesh_is_rt_merged(RID p_multimesh) const override;
	virtual void _multimesh_set_rt_offscreen_cull(RID p_multimesh, float p_min_degrees) override;
	virtual float _multimesh_get_rt_offscreen_cull(RID p_multimesh) const override;
	virtual Vector<float> _multimesh_get_buffer(RID p_multimesh) const override;

	virtual void _multimesh_set_visible_instances(RID p_multimesh, int p_visible) override;
	virtual int _multimesh_get_visible_instances(RID p_multimesh) const override;

	virtual void _multimesh_set_custom_aabb(RID p_multimesh, const AABB &p_aabb) override;
	virtual AABB _multimesh_get_custom_aabb(RID p_multimesh) const override;

	virtual AABB _multimesh_get_aabb(RID p_multimesh) override;
	float instance_get_declared_reach(RID p_base, bool p_multimesh, const AABB &p_box, const Transform3D &p_transform);
	virtual bool multimesh_is_aabb_dirty(RID p_multimesh) const override;
	Vector3 multimesh_get_used_origin(RID p_multimesh) const;

	virtual MultiMeshInterpolator *_multimesh_get_interpolator(RID p_multimesh) const override;

	void _update_dirty_multimeshes();
	LocalVector<RID> multimesh_pending_buffers;
	void _multimesh_make_buffer(MultiMesh *multimesh);
	void _multimesh_make_pending_buffers();
	void _multimesh_get_motion_vectors_offsets(RID p_multimesh, uint32_t &r_current_offset, uint32_t &r_prev_offset);
	bool _multimesh_uses_motion_vectors_offsets(RID p_multimesh);
	bool _multimesh_uses_motion_vectors(RID p_multimesh);

	_FORCE_INLINE_ bool multimesh_uses_indirect(RID p_multimesh) const {
		MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
		ERR_FAIL_NULL_V(multimesh, false);
		return multimesh->indirect;
	}

	_FORCE_INLINE_ RSE::MultimeshTransformFormat multimesh_get_transform_format(RID p_multimesh) const {
		MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
		ERR_FAIL_NULL_V(multimesh, RSE::MULTIMESH_TRANSFORM_3D);
		return multimesh->xform_format;
	}

	_FORCE_INLINE_ bool multimesh_uses_colors(RID p_multimesh) const {
		MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
		ERR_FAIL_NULL_V(multimesh, false);
		return multimesh->uses_colors;
	}

	_FORCE_INLINE_ bool multimesh_uses_custom_data(RID p_multimesh) const {
		MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
		ERR_FAIL_NULL_V(multimesh, false);
		return multimesh->uses_custom_data;
	}

	_FORCE_INLINE_ uint32_t multimesh_get_instances_to_draw(RID p_multimesh) const {
		MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
		ERR_FAIL_NULL_V(multimesh, 0);
		if (multimesh->visible_instances >= 0) {
			return multimesh->visible_instances;
		}
		return multimesh->instances;
	}

	// Returns a pointer to the CPU-side transform buffer, syncing from GPU once if needed.
	// Safe to call every frame; the readback only happens on the first call when data_cache is empty.
	// Note: for MultiMeshes updated every frame via set_buffer(), data_cache may be stale after init.
	_FORCE_INLINE_ const float *multimesh_get_local_data_ptr(RID p_multimesh) const {
		MultiMesh *mm = multimesh_owner.get_or_null(p_multimesh);
		if (!mm) {
			return nullptr;
		}
		if (mm->data_cache.is_empty() && mm->rd_readback_in_flight) {
			return nullptr; // GPU-written records arrive through multimesh_mark_buffer_rd_changed()'s readback, without a stall.
		}
		_multimesh_make_local(mm);
		return mm->data_cache.is_empty() ? nullptr : mm->data_cache.ptr();
	}

	_FORCE_INLINE_ bool multimesh_is_animated(RID p_multimesh) const {
		const MultiMesh *mm = multimesh_owner.get_or_null(p_multimesh);
		return mm && mm->animation;
	}

	// Baked bone animation whose clock runs: every frame differs, as with a shader that uses TIME.
	virtual bool multimesh_is_animation_playing(RID p_multimesh) const override {
		const MultiMesh *mm = multimesh_owner.get_or_null(p_multimesh);
		if (mm && mm->cards_of.is_valid()) {
			mm = multimesh_owner.get_or_null(mm->cards_of);
		}
		return mm && mm->animation && mm->animation->speed != 0.0f && mm->animation->instance_count > 0;
	}

	_FORCE_INLINE_ uint32_t multimesh_bones_per_instance(RID p_multimesh) const {
		MultiMesh *mm = multimesh_owner.get_or_null(p_multimesh);
		return mm ? mm->bones_per_instance : 1;
	}

	virtual void multimesh_set_rt_bone_part_error(RID p_multimesh, float p_metres) override;
	// The widest a joint of its plants opens when traced as rigid bone parts (multimesh_set_rt_bone_part_error()); -1
	// unknown.
	_FORCE_INLINE_ float multimesh_rt_bone_part_error(RID p_multimesh) const {
		MultiMesh *mm = multimesh_owner.get_or_null(p_multimesh);
		return mm ? mm->rt_bone_part_error : -1.0f;
	}
	virtual void multimesh_set_rt_bone_merges(RID p_multimesh, const PackedInt32Array &p_representatives, const PackedFloat32Array &p_errors) override;
	// Its plants' bone merge levels (multimesh_set_rt_bone_merges()): the level count, the bones a level, each level's
	// representatives (levels x bones, level-major) and errors (metres). 0 levels when there are none.
	_FORCE_INLINE_ uint32_t multimesh_rt_bone_merges(RID p_multimesh, const int32_t *&r_representatives, const float *&r_errors, uint32_t &r_bones) const {
		MultiMesh *mm = multimesh_owner.get_or_null(p_multimesh);
		if (!mm || mm->rt_bone_merge_errors.is_empty()) {
			return 0;
		}
		const uint32_t levels = mm->rt_bone_merge_errors.size();
		r_bones = mm->rt_bone_merge_reps.size() / levels;
		r_representatives = mm->rt_bone_merge_reps.ptr();
		r_errors = mm->rt_bone_merge_errors.ptr();
		return r_bones > 0 ? levels : 0;
	}

	_FORCE_INLINE_ float multimesh_rt_offscreen_cull(RID p_multimesh) const {
		MultiMesh *mm = multimesh_owner.get_or_null(p_multimesh);
		return mm && mm->rt_instanced ? mm->rt_offscreen_cull : 0.0f;
	}

	_FORCE_INLINE_ bool multimesh_rt_instanced(RID p_multimesh) const {
		MultiMesh *mm = multimesh_owner.get_or_null(p_multimesh);
		return mm && mm->rt_instanced;
	}

	_FORCE_INLINE_ bool multimesh_rt_merged(RID p_multimesh) const {
		MultiMesh *mm = multimesh_owner.get_or_null(p_multimesh);
		return mm && mm->rt_merged;
	}

	_FORCE_INLINE_ uint32_t multimesh_get_stride(RID p_multimesh) const {
		MultiMesh *mm = multimesh_owner.get_or_null(p_multimesh);
		return mm ? mm->stride_cache : 0;
	}

	_FORCE_INLINE_ uint32_t multimesh_get_current_instance_offset(RID p_multimesh) const {
		MultiMesh *mm = multimesh_owner.get_or_null(p_multimesh);
		return mm ? mm->motion_vectors_current_offset : 0;
	}

	_FORCE_INLINE_ uint32_t multimesh_get_color_offset(RID p_multimesh) const {
		MultiMesh *mm = multimesh_owner.get_or_null(p_multimesh);
		return mm ? mm->color_offset_cache : 0;
	}

	_FORCE_INLINE_ uint32_t multimesh_get_custom_data_offset(RID p_multimesh) const {
		MultiMesh *mm = multimesh_owner.get_or_null(p_multimesh);
		return mm ? mm->custom_data_offset_cache : 0;
	}

	_FORCE_INLINE_ uint64_t multimesh_get_last_change(RID p_multimesh) const {
		MultiMesh *mm = multimesh_owner.get_or_null(p_multimesh);
		return mm ? mm->records_version : (uint64_t)-1;
	}

	_FORCE_INLINE_ RID multimesh_get_gpu_buffer(RID p_multimesh) const {
		MultiMesh *mm = multimesh_owner.get_or_null(p_multimesh);
		return mm ? mm->buffer : RID();
	}

	// Instance state (docs/ideas/gpu-driven-plants.md). A zeroed header: no state, vertex() works its values out itself.
	RID instance_state_dummy_buffer;
	_FORCE_INLINE_ RID get_instance_state_dummy_buffer() const { return instance_state_dummy_buffer; }

	struct MultiMeshStateLayout {
		RID records;
		RID state;
		uint32_t count = 0;
		uint32_t stride = 0; // vec4s per record
		uint32_t color_offset = 0xFFFFFFFF; // vec4 within a record
		uint32_t custom_offset = 0xFFFFFFFF;
		uint32_t current_base = 0; // vec4 where this frame's records start
		uint32_t previous_base = 0;
		uint32_t per = 0;
		uint32_t cull_offset = 0; // vec4 where the CULL flags start
		bool previous = false; // The previous frame's half is written too.
		bool format_2d = false;
	};
	// What the MultiMesh's materials write in instance_state(): p_per vec4s per record and the CULL flags (0 and false:
	// nothing). p_previous: the renderer reads the previous frame's values too. The buffer is made by the first claim.
	void multimesh_set_instance_state(RID p_multimesh, uint32_t p_per, bool p_cull, bool p_previous);
	// The buffer to write once per frame: the caller writes the state for p_frame. Null when it was claimed already.
	RID multimesh_claim_instance_state(RID p_multimesh, uint64_t p_frame);
	// Gives back the states of MultiMeshes that nothing has drawn for a while.
	void multimesh_release_instance_states(uint64_t p_frame);
	// After the instance state pass: a new state whose job was skipped gets the zero header that reads as no state.
	void multimesh_clear_unwritten_states();
	// Every state buffer is in one group (RD::buffer_join_group()): naming one of them to the frame graph names them all.
	bool are_instance_states_grouped() const { return instance_state_group != UINT32_MAX && RD::get_singleton()->are_buffers_grouped(); }
	uint64_t multimesh_get_instance_state_memory(uint32_t &r_held) const; // Bytes, and the MultiMeshes that hold them.
	// The state of every record is written this frame, before anything draws them.
	void multimesh_set_instance_state_written(RID p_multimesh, uint64_t p_frame);
	bool multimesh_has_instance_state(RID p_multimesh, uint64_t p_frame) const;
	uint32_t multimesh_get_instance_state_per(RID p_multimesh, uint64_t p_frame) const; // vec4s per record; 0: none written this frame
	bool multimesh_get_instance_state_layout(RID p_multimesh, MultiMeshStateLayout &r_layout);
	RID multimesh_get_instance_state_compute_set(RID p_multimesh, RID p_shader, uint32_t p_set);

	// MultiMesh culling (docs/ideas/gpu-driven-plants.md, step 2): where the drawn half of the records sits.
	struct MultiMeshCullLayout {
		RID records;
		RID mesh;
		// A MultiMesh with instance bones (multimesh_set_bones_per_instance(), rigged trees) culls per drawn instance:
		// count those, stride over each one's bone records, and test its first (root) record, which places it.
		uint32_t count = 0; // visible instances
		uint32_t stride = 0; // vec4s per drawn instance (one record, or its bones' records)
		uint32_t base = 0; // vec4 where the records the draw reads start
		uint32_t cull_flags = 0xFFFFFFFF; // vec4 where the state's CULL flags start
		bool format_2d = false;
		float shadow_thin_width = 0.0f; // multimesh_set_shadow_thinning()
		float shadow_thin_keep_min = 1.0f;
		// Animated crowds: how far a baked pose reaches past the mesh's box placed by the first (root) bone record;
		// the cull grows the box by this in the records' space.
		float motion_margin = 0.0f;
	};
	// How far a part MultiMesh's records can move a vertex, in their owner's space, by what their mesh declares
	// (mesh_get_part_motion_bounds()) and with the scale thinning may give them; negative: not declared.
	float multimesh_get_part_displacement(RID p_multimesh) const;
	uint32_t multimesh_get_custom_vec4(RID p_multimesh) const; // vec4s into a record; 0xFFFFFFFF: none
	bool multimesh_get_cull_layout(RID p_multimesh, MultiMeshCullLayout &r_layout);
	RID multimesh_get_cull_compute_set(RID p_multimesh, RID p_shader, uint32_t p_set);
	// The buffers that set binds (the batched cull reaches them by address, bounded by their sizes in vec4s: device
	// addresses have no robust access); r_states invalid when it has none.
	// The buffers of the transforms uniform set, for shaders that reach them by address; r_states holds none written where
	// the MultiMesh has no state.
	bool multimesh_get_draw_buffers(RID p_multimesh, RID &r_records, RID &r_states) const;
	bool multimesh_get_cull_buffers(RID p_multimesh, RID &r_records, RID &r_states, uint32_t &r_records_vec4s, uint32_t &r_states_vec4s) const;

	_FORCE_INLINE_ RID multimesh_get_3d_uniform_set(RID p_multimesh, RID p_shader, uint32_t p_set) const {
		MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
		if (multimesh == nullptr) {
			return RID();
		}
		if (!multimesh->uniform_set_3d.is_valid()) {
			if (!multimesh->buffer.is_valid()) {
				return RID();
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
			ua.append_id(instance_state_dummy_buffer);
			uniforms.push_back(ua);
			multimesh->uniform_set_3d = RD::get_singleton()->uniform_set_create(uniforms, p_shader, p_set);
		}

		return multimesh->uniform_set_3d;
	}

	// The set 2 of a mesh part drawn under p_multimesh's records (RenderingServer.mesh_set_parts): the records and their
	// state as multimesh_get_3d_uniform_set(), the part MultiMesh's records at binding 2.
	RID multimesh_get_3d_assembly_uniform_set(RID p_multimesh, RID p_part, RID p_shader, uint32_t p_set) const;
	// How a part MultiMesh's records read under another's (the scene shaders' draw_call.assembly word): its records,
	// vec4s per record, colour and custom data bits. 0 when it can't be drawn as parts (not 3D, no records, too many).
	uint32_t multimesh_get_assembly_word(RID p_part) const;
	static constexpr uint32_t ASSEMBLY_PART_COUNT_MASK = 0xFFFFFF;
	static constexpr uint32_t ASSEMBLY_SINGLE_OWNER = 1u << 29; // a part of a single instance's mesh
	static constexpr uint32_t ASSEMBLY_THIN_SHIFT = 30; // bits 30-31: the parts' thinning step (mesh_set_parts_thinning())
	// The part records kept at level of detail p_lod (parts_thinned(), from the word's part count and thinning step;
	// multimesh_cull.glsl copies it bit for bit). p_lod is a level of the part mesh surface whose first
	// p_whole_levels levels are shadow-only or only change its shape (mesh_surface_get_whole_lod_count()): they don't
	// thin.
	static _FORCE_INLINE_ uint32_t assembly_thin_parts(uint32_t p_assembly, uint32_t p_lod, uint32_t p_whole_levels) {
		return parts_thinned(p_assembly & ASSEMBLY_PART_COUNT_MASK, p_assembly >> ASSEMBLY_THIN_SHIFT, parts_thin_level(p_lod, p_whole_levels));
	}

	// The indices one record draws at a level: a mesh part's (p_assembly, its owner's word; 0 for none) once per part record
	// the level keeps.
	_FORCE_INLINE_ double mesh_surface_get_drawn_index_count(void *p_surface, uint32_t p_lod, uint32_t p_assembly) {
		const double count = mesh_surface_lod_draws_nothing(p_surface, p_lod) ? 0 : mesh_surface_get_index_count(p_surface, p_lod);
		return (p_assembly & ASSEMBLY_PART_COUNT_MASK) ? count * assembly_thin_parts(p_assembly, p_lod, mesh_surface_get_whole_lod_count(p_surface)) : count;
	}

	_FORCE_INLINE_ RID multimesh_get_2d_uniform_set(RID p_multimesh, RID p_shader, uint32_t p_set) const {
		MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
		if (multimesh == nullptr) {
			return RID();
		}
		if (!multimesh->uniform_set_2d.is_valid()) {
			if (!multimesh->buffer.is_valid()) {
				return RID();
			}
			Vector<RD::Uniform> uniforms;
			RD::Uniform u;
			u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
			u.binding = 0;
			u.append_id(multimesh->buffer);
			uniforms.push_back(u);
			multimesh->uniform_set_2d = RD::get_singleton()->uniform_set_create(uniforms, p_shader, p_set);
		}

		return multimesh->uniform_set_2d;
	}

	Dependency *multimesh_get_dependency(RID p_multimesh) const;

	/* SKELETON API */

	bool owns_skeleton(RID p_rid) const { return skeleton_owner.owns(p_rid); }

	virtual RID skeleton_allocate() override;
	virtual void skeleton_initialize(RID p_skeleton) override;
	virtual void skeleton_free(RID p_rid) override;

	virtual void skeleton_allocate_data(RID p_skeleton, int p_bones, bool p_2d_skeleton = false) override;
	virtual void skeleton_set_base_transform_2d(RID p_skeleton, const Transform2D &p_base_transform) override;
	virtual int skeleton_get_bone_count(RID p_skeleton) const override;
	virtual void skeleton_bone_set_transform(RID p_skeleton, int p_bone, const Transform3D &p_transform) override;
	virtual void skeleton_set_bone_transforms(RID p_skeleton, const Vector<float> &p_transforms) override;
	virtual Transform3D skeleton_bone_get_transform(RID p_skeleton, int p_bone) const override;
	virtual void skeleton_bone_set_transform_2d(RID p_skeleton, int p_bone, const Transform2D &p_transform) override;
	virtual Transform2D skeleton_bone_get_transform_2d(RID p_skeleton, int p_bone) const override;

	virtual void skeleton_update_dependency(RID p_skeleton, DependencyTracker *p_instance) override;

	void _update_dirty_skeletons();

	_FORCE_INLINE_ bool skeleton_is_valid(RID p_skeleton) {
		return skeleton_owner.get_or_null(p_skeleton) != nullptr;
	}

	_FORCE_INLINE_ RID skeleton_get_3d_uniform_set(RID p_skeleton, RID p_shader, uint32_t p_set) const {
		Skeleton *skeleton = skeleton_owner.get_or_null(p_skeleton);
		ERR_FAIL_NULL_V(skeleton, RID());
		if (skeleton->size == 0) {
			return RID();
		}
		if (skeleton->use_2d) {
			return RID();
		}
		if (!skeleton->uniform_set_3d.is_valid()) {
			Vector<RD::Uniform> uniforms;
			RD::Uniform u;
			u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
			u.binding = 0;
			u.append_id(skeleton->buffer);
			uniforms.push_back(u);
			RD::Uniform us;
			us.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
			us.binding = 1;
			us.append_id(instance_state_dummy_buffer);
			uniforms.push_back(us);
			RD::Uniform ua;
			ua.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
			ua.binding = 2; // Mesh parts' records (multimesh_get_3d_assembly_uniform_set()).
			ua.append_id(instance_state_dummy_buffer);
			uniforms.push_back(ua);
			skeleton->uniform_set_3d = RD::get_singleton()->uniform_set_create(uniforms, p_shader, p_set);
		}

		return skeleton->uniform_set_3d;
	}
};

} // namespace RendererRD
