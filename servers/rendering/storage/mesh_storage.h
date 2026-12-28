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

#include "core/math/color.h"
#include "core/math/transform_2d.h"
#include "core/templates/hash_set.h"
#include "core/templates/local_vector.h"
#include "servers/rendering/rendering_server_enums.h"
#include "servers/rendering/rendering_server_types.h"
#include "servers/rendering/storage/multimesh_pose_schedule.h"
#include "servers/rendering/storage/utilities.h"

class RendererMeshStorage {
protected:
	HashSet<RID> animated_multimeshes; // With a baked animation.

public:
	// Meshlet building for the mesh shading raster path, filled in by the meshoptimizer module
	// (null when it is disabled). The structs mirror meshopt_Meshlet and meshopt_Bounds.
	struct MeshletDesc {
		uint32_t vertex_offset;
		uint32_t triangle_offset;
		uint32_t vertex_count;
		uint32_t triangle_count;
	};
	struct MeshletBounds {
		float center[3];
		float radius;
		float cone_apex[3];
		float cone_axis[3];
		float cone_cutoff;
		int8_t cone_axis_s8[3];
		int8_t cone_cutoff_s8;
	};
	struct MeshletFuncs {
		size_t (*build_bound)(size_t p_index_count, size_t p_max_vertices, size_t p_max_triangles) = nullptr;
		size_t (*build)(MeshletDesc *r_meshlets, uint32_t *r_meshlet_vertices, uint8_t *r_meshlet_triangles, const uint32_t *p_indices, size_t p_index_count, const float *p_positions, size_t p_vertex_count, size_t p_stride, size_t p_max_vertices, size_t p_max_triangles, float p_cone_weight) = nullptr;
		void (*optimize)(uint32_t *p_meshlet_vertices, uint8_t *p_meshlet_triangles, size_t p_triangle_count, size_t p_vertex_count) = nullptr;
		MeshletBounds (*bounds)(const uint32_t *p_meshlet_vertices, const uint8_t *p_meshlet_triangles, size_t p_triangle_count, const float *p_positions, size_t p_vertex_count, size_t p_stride) = nullptr;
	};
	static MeshletFuncs meshlet_funcs;

	virtual ~RendererMeshStorage() {}

	/* MESH API */

	virtual RID mesh_allocate() = 0;
	virtual void mesh_initialize(RID p_rid) = 0;
	virtual void mesh_free(RID p_rid) = 0;

	virtual void mesh_set_blend_shape_count(RID p_mesh, int p_blend_shape_count) = 0;

	/// Returns stride
	virtual void mesh_add_surface(RID p_mesh, const RenderingServerTypes::SurfaceData &p_surface) = 0;
	// Render thread: starts the background builds of surfaces mesh_add_surface() made on another thread.
	virtual void mesh_start_builds(RID p_mesh) {}

	virtual int mesh_get_blend_shape_count(RID p_mesh) const = 0;

	virtual void mesh_set_blend_shape_mode(RID p_mesh, RSE::BlendShapeMode p_mode) = 0;
	virtual RSE::BlendShapeMode mesh_get_blend_shape_mode(RID p_mesh) const = 0;

	virtual void mesh_surface_update_vertex_region(RID p_mesh, int p_surface, int p_offset, const Vector<uint8_t> &p_data) = 0;
	virtual void mesh_surface_update_attribute_region(RID p_mesh, int p_surface, int p_offset, const Vector<uint8_t> &p_data) = 0;
	virtual void mesh_surface_update_skin_region(RID p_mesh, int p_surface, int p_offset, const Vector<uint8_t> &p_data) = 0;
	virtual void mesh_surface_update_index_region(RID p_mesh, int p_surface, int p_offset, const Vector<uint8_t> &p_data) = 0;
	virtual void mesh_surface_set_index_count(RID p_mesh, int p_surface, int p_count) = 0;

	virtual void mesh_surface_set_material(RID p_mesh, int p_surface, RID p_material) = 0;
	virtual RID mesh_surface_get_material(RID p_mesh, int p_surface) const = 0;

	virtual RenderingServerTypes::SurfaceData mesh_get_surface(RID p_mesh, int p_surface) const = 0;

	virtual RID mesh_surface_get_vertex_buffer_rd_rid(RID p_mesh, int p_surface) const = 0;
	virtual RID mesh_surface_get_attribute_buffer_rd_rid(RID p_mesh, int p_surface) const = 0;
	virtual RID mesh_surface_get_skin_buffer_rd_rid(RID p_mesh, int p_surface) const = 0;
	virtual RID mesh_surface_get_index_buffer_rd_rid(RID p_mesh, int p_surface) const = 0;

	virtual int mesh_get_surface_count(RID p_mesh) const = 0;

	virtual void mesh_set_custom_aabb(RID p_mesh, const AABB &p_aabb) = 0;
	virtual void mesh_set_cluster_lod(RID p_mesh, bool p_enable) {} // GPU-driven cluster LOD hierarchy (Forward+ only).
	virtual void mesh_set_cluster_foliage(RID p_mesh, bool p_enable) {} // Foliage hierarchy for geometry pages (Forward+ only).
	virtual void mesh_set_cluster_foliage_cards(RID p_mesh, float p_reach, float p_min_rank) {} // Its leaf cards (Forward+ only).
	virtual void mesh_set_motion_bounds(RID p_mesh, const AABB &p_near_aabb, float p_near_distance, float p_displacement, const Vector2 &p_lift) {} // Forward+ and Mobile.
	virtual void mesh_set_part_lean(RID p_mesh, float p_max_angle, float p_card_length) {} // Forward+.
	virtual void mesh_set_lod_aabb(RID p_mesh, const AABB &p_aabb) {} // Forward+ and Mobile.
	virtual void mesh_surface_set_lod_drop_distances(RID p_mesh, int p_surface, const Vector<Vector3> &p_levels) {} // What its shader stops drawing by distance (Forward+ only).
	// Where an exported game finds the page files its export packed (GeometryPagesExportPlugin); the editor writes there.
	static constexpr const char *GEOMETRY_PAGES_SHIPPED_DIR = "res://.godot/geometry_pages";
	// Writes the geometry page files the mesh's streamed surfaces would use into p_dir (built now where missing) and
	// returns their paths; none when geometry streaming is off or the renderer has none (Forward+ only).
	virtual PackedStringArray mesh_bake_geometry_pages(RID p_mesh, const String &p_dir) { return PackedStringArray(); }
	virtual AABB mesh_get_custom_aabb(RID p_mesh) const = 0;
	virtual AABB mesh_get_aabb(RID p_mesh, RID p_skeleton = RID()) = 0;
	// The mesh's parts (RenderingServer.mesh_set_parts), whose box in mesh space mesh_get_aabb() includes, grown by
	// what their thinning can scale them to (mesh_set_parts_thinning()).
	virtual void mesh_set_parts_bounds(RID p_mesh, const Vector<RID> &p_multimeshes) {}
	// The share of its parts' instances kept per level of detail (RenderingServer.mesh_set_parts_thinning).
	virtual void mesh_set_parts_thinning(RID p_mesh, float p_keep_per_level) {}
	// As a part: its levels under this error thin nothing (RenderingServer.mesh_set_part_thinning_error).
	virtual void mesh_set_part_thinning_error(RID p_mesh, float p_error) {}
	// The MultiMesh of its parts' far planes and their error (RenderingServer.mesh_set_parts_ray_planes); RID() for none.
	virtual void mesh_set_parts_ray_planes(RID p_mesh, RID p_planes, float p_error) {}
	// The same for its parts' cards, the level before the planes (RenderingServer.mesh_set_parts_ray_cards).
	virtual void mesh_set_parts_ray_cards(RID p_mesh, RID p_cards, float p_error) {}
	// The path tracer may trace its skinned surfaces as rigid bone parts (RenderingServer.mesh_set_rt_bone_parts).
	virtual void mesh_set_rt_bone_parts(RID p_mesh, bool p_enable) {}

	virtual void mesh_set_path(RID p_mesh, const String &p_path) = 0;
	virtual String mesh_get_path(RID p_mesh) const = 0;

	virtual void mesh_set_shadow_mesh(RID p_mesh, RID p_shadow_mesh) = 0;

	virtual void mesh_surface_remove(RID p_mesh, int p_surface) = 0;
	virtual void mesh_clear(RID p_mesh) = 0;

	virtual void mesh_debug_usage(List<RenderingServerTypes::MeshInfo> *r_info) = 0;

	virtual bool mesh_needs_instance(RID p_mesh, bool p_has_skeleton) = 0;

	/* MESH INSTANCE */

	virtual RID mesh_instance_create(RID p_base) = 0;
	virtual void mesh_instance_free(RID p_rid) = 0;
	virtual void mesh_instance_set_skeleton(RID p_mesh_instance, RID p_skeleton) = 0;
	virtual void mesh_instance_set_blend_shape_weight(RID p_mesh_instance, int p_shape, float p_weight) = 0;
	virtual void mesh_instance_check_for_update(RID p_mesh_instance) = 0;
	virtual void mesh_instance_set_canvas_item_transform(RID p_mesh_instance, const Transform2D &p_transform) = 0;
	virtual void update_mesh_instances() = 0;

	/* MULTIMESH API */
	struct MultiMeshInterpolator {
		RSE::MultimeshTransformFormat _transform_format = RSE::MULTIMESH_TRANSFORM_3D;
		bool _use_colors = false;
		bool _use_custom_data = false;

		// The stride of the buffer in floats.
		int _stride = 0;

		// Vertex format sizes in floats.
		int _vf_size_xform = 0;
		int _vf_size_color = 0;
		int _vf_size_data = 0;

		// Set by allocate, can be used to prevent indexing out of range.
		int _num_instances = 0;

		// Quality determines whether to use lerp or slerp etc.
		int quality = 0;
		bool interpolated = false;
		bool on_interpolate_update_list = false;
		bool on_transform_update_list = false;

		Vector<float> _data_prev;
		Vector<float> _data_curr;
		Vector<float> _data_interpolated;
	};

	virtual RID multimesh_allocate();
	virtual void multimesh_initialize(RID p_rid);
	virtual void multimesh_free(RID p_rid);

	virtual void multimesh_allocate_data(RID p_multimesh, int p_instances, RSE::MultimeshTransformFormat p_transform_format, bool p_use_colors = false, bool p_use_custom_data = false, bool p_use_indirect = false);

	virtual int multimesh_get_instance_count(RID p_multimesh) const;

	virtual void multimesh_set_mesh(RID p_multimesh, RID p_mesh);
	virtual void multimesh_instance_set_transform(RID p_multimesh, int p_index, const Transform3D &p_transform);
	virtual void multimesh_instance_set_transform_2d(RID p_multimesh, int p_index, const Transform2D &p_transform);
	virtual void multimesh_instance_set_color(RID p_multimesh, int p_index, const Color &p_color);
	virtual void multimesh_instance_set_custom_data(RID p_multimesh, int p_index, const Color &p_color);

	virtual void multimesh_set_custom_aabb(RID p_multimesh, const AABB &p_aabb);
	virtual AABB multimesh_get_custom_aabb(RID p_multimesh) const;

	virtual RID multimesh_get_mesh(RID p_multimesh) const;

	virtual Transform3D multimesh_instance_get_transform(RID p_multimesh, int p_index) const;
	virtual Transform2D multimesh_instance_get_transform_2d(RID p_multimesh, int p_index) const;
	virtual Color multimesh_instance_get_color(RID p_multimesh, int p_index) const;
	virtual Color multimesh_instance_get_custom_data(RID p_multimesh, int p_index) const;

	virtual void multimesh_set_buffer(RID p_multimesh, const Vector<float> &p_buffer);
	virtual RID multimesh_get_command_buffer_rd_rid(RID p_multimesh) const;
	virtual RID multimesh_get_buffer_rd_rid(RID p_multimesh) const;
	virtual void multimesh_mark_buffer_rd_changed(RID p_multimesh);
	virtual void multimesh_set_buffer_range(RID p_multimesh, int p_first_instance, const Vector<float> &p_buffer);
	virtual void multimesh_set_shadow_thinning(RID p_multimesh, float p_blade_width, float p_keep_min) {} // GPU-driven cull only (RD)
	// Baked bone animation for crowds (docs/ideas/mobile-animated-crowds.md): RenderingDevice renderers only.
	virtual void multimesh_set_baked_animation(RID p_multimesh, int p_bone_count, const Vector<float> &p_frames, const Vector<float> &p_clips, const AABB &p_bounds) {}
	virtual void multimesh_set_animated_instances(RID p_multimesh, const Vector<float> &p_instances, const Vector<float> &p_previous_placements) {}
	virtual void multimesh_set_animated_instances_fraction(RID p_multimesh, float p_fraction) {}
	virtual void multimesh_set_animation_time(RID p_multimesh, double p_time) {}
	virtual double multimesh_get_animation_time(RID p_multimesh) const { return 0.0; }
	virtual void multimesh_set_animation_speed(RID p_multimesh, float p_speed) {}
	virtual int multimesh_get_animation_posed_count(RID p_multimesh) const { return 0; }
	// The cards its far figures are drawn as (RenderingServer.multimesh_set_impostor()), RID() for none, and per clip of its
	// animation the first pose the cards hold of it and how many.
	virtual void multimesh_set_animation_cards(RID p_multimesh, RID p_cards, const Vector<int> &p_clip_poses) {}
	virtual RID multimesh_get_animation_cards(RID p_multimesh) const { return RID(); } // Those it took, while they exist.
	virtual float multimesh_get_animation_scale(RID p_multimesh) const { return 1.0f; } // Of its largest figure.
	const HashSet<RID> &get_animated_multimeshes() const { return animated_multimeshes; }
	// Where the MultiMesh is drawn this frame, and the pixels a figure's pose may lag by: before the poses are written.
	virtual void multimesh_set_animation_views(RID p_multimesh, const LocalVector<MultiMeshPoseSchedule::View> &p_views, float p_threshold) {}
	virtual void multimesh_set_bones_per_instance(RID p_multimesh, int p_bones);
	virtual int multimesh_get_bones_per_instance(RID p_multimesh) const;
	virtual void multimesh_set_rt_instanced(RID p_multimesh, bool p_instanced);
	virtual bool multimesh_is_rt_instanced(RID p_multimesh) const;
	virtual void multimesh_set_rt_merged(RID p_multimesh, bool p_merged);
	virtual bool multimesh_is_rt_merged(RID p_multimesh) const;
	virtual void multimesh_set_rt_offscreen_cull(RID p_multimesh, float p_min_degrees);
	// The widest a joint of its plants opens traced as rigid bone parts (RenderingServer.multimesh_set_rt_bone_part_error).
	virtual void multimesh_set_rt_bone_part_error(RID p_multimesh, float p_metres) {}
	// Its plants' bone merge levels for the path tracer's bone parts (RenderingServer.multimesh_set_rt_bone_merges).
	virtual void multimesh_set_rt_bone_merges(RID p_multimesh, const PackedInt32Array &p_representatives, const PackedFloat32Array &p_errors) {}
	virtual float multimesh_get_rt_offscreen_cull(RID p_multimesh) const;
	virtual Vector<float> multimesh_get_buffer(RID p_multimesh) const;

	virtual void multimesh_set_buffer_interpolated(RID p_multimesh, const Vector<float> &p_buffer, const Vector<float> &p_buffer_prev);
	virtual void multimesh_set_physics_interpolated(RID p_multimesh, bool p_interpolated);
	virtual void multimesh_set_physics_interpolation_quality(RID p_multimesh, RSE::MultimeshPhysicsInterpolationQuality p_quality);
	virtual void multimesh_instance_reset_physics_interpolation(RID p_multimesh, int p_index);
	virtual void multimesh_instances_reset_physics_interpolation(RID p_multimesh);

	virtual void multimesh_set_visible_instances(RID p_multimesh, int p_visible);
	virtual int multimesh_get_visible_instances(RID p_multimesh) const;
	virtual bool multimesh_is_animation_playing(RID p_multimesh) const { return false; } // Baked bone animation (crowds).

	virtual AABB multimesh_get_aabb(RID p_multimesh);
	// Whether multimesh_get_aabb() would have to work it out again: only reads, on any thread.
	virtual bool multimesh_is_aabb_dirty(RID p_multimesh) const { return false; }

	virtual RID _multimesh_allocate() = 0;
	virtual void _multimesh_initialize(RID p_rid) = 0;
	virtual void _multimesh_free(RID p_rid) = 0;

	virtual void _multimesh_allocate_data(RID p_multimesh, int p_instances, RSE::MultimeshTransformFormat p_transform_format, bool p_use_colors = false, bool p_use_custom_data = false, bool p_use_indirect = false) = 0;

	virtual int _multimesh_get_instance_count(RID p_multimesh) const = 0;

	virtual void _multimesh_set_mesh(RID p_multimesh, RID p_mesh) = 0;
	virtual void _multimesh_instance_set_transform(RID p_multimesh, int p_index, const Transform3D &p_transform) = 0;
	virtual void _multimesh_instance_set_transform_2d(RID p_multimesh, int p_index, const Transform2D &p_transform) = 0;
	virtual void _multimesh_instance_set_color(RID p_multimesh, int p_index, const Color &p_color) = 0;
	virtual void _multimesh_instance_set_custom_data(RID p_multimesh, int p_index, const Color &p_color) = 0;

	virtual void _multimesh_set_custom_aabb(RID p_multimesh, const AABB &p_aabb) = 0;
	virtual AABB _multimesh_get_custom_aabb(RID p_multimesh) const = 0;

	virtual RID _multimesh_get_mesh(RID p_multimesh) const = 0;

	virtual Transform3D _multimesh_instance_get_transform(RID p_multimesh, int p_index) const = 0;
	virtual Transform2D _multimesh_instance_get_transform_2d(RID p_multimesh, int p_index) const = 0;
	virtual Color _multimesh_instance_get_color(RID p_multimesh, int p_index) const = 0;
	virtual Color _multimesh_instance_get_custom_data(RID p_multimesh, int p_index) const = 0;

	virtual void _multimesh_set_buffer(RID p_multimesh, const Vector<float> &p_buffer) = 0;
	virtual RID _multimesh_get_command_buffer_rd_rid(RID p_multimesh) const = 0;
	virtual RID _multimesh_get_buffer_rd_rid(RID p_multimesh) const = 0;
	virtual void _multimesh_mark_buffer_rd_changed(RID p_multimesh) = 0;
	virtual void _multimesh_set_buffer_range(RID p_multimesh, int p_first_instance, const Vector<float> &p_buffer) = 0;
	virtual void _multimesh_set_bones_per_instance(RID p_multimesh, int p_bones) = 0;
	virtual int _multimesh_get_bones_per_instance(RID p_multimesh) const = 0;
	virtual void _multimesh_set_rt_instanced(RID p_multimesh, bool p_instanced) = 0;
	virtual bool _multimesh_is_rt_instanced(RID p_multimesh) const = 0;
	virtual void _multimesh_set_rt_merged(RID p_multimesh, bool p_merged) = 0;
	virtual bool _multimesh_is_rt_merged(RID p_multimesh) const = 0;
	virtual void _multimesh_set_rt_offscreen_cull(RID p_multimesh, float p_min_degrees) = 0;
	virtual float _multimesh_get_rt_offscreen_cull(RID p_multimesh) const = 0;
	virtual Vector<float> _multimesh_get_buffer(RID p_multimesh) const = 0;

	virtual void _multimesh_set_visible_instances(RID p_multimesh, int p_visible) = 0;
	virtual int _multimesh_get_visible_instances(RID p_multimesh) const = 0;

	virtual AABB _multimesh_get_aabb(RID p_multimesh) = 0;

	// Multimesh is responsible for allocating / destroying a MultiMeshInterpolator object.
	// This allows shared functionality for interpolation across backends.
	virtual MultiMeshInterpolator *_multimesh_get_interpolator(RID p_multimesh) const = 0;

private:
	void _multimesh_add_to_interpolation_lists(RID p_multimesh, MultiMeshInterpolator &r_mmi);

public:
	/* SKELETON API */

	virtual RID skeleton_allocate() = 0;
	virtual void skeleton_initialize(RID p_rid) = 0;
	virtual void skeleton_free(RID p_rid) = 0;

	virtual void skeleton_allocate_data(RID p_skeleton, int p_bones, bool p_2d_skeleton = false) = 0;
	virtual int skeleton_get_bone_count(RID p_skeleton) const = 0;
	virtual void skeleton_bone_set_transform(RID p_skeleton, int p_bone, const Transform3D &p_transform) = 0;
	virtual void skeleton_set_bone_transforms(RID p_skeleton, const Vector<float> &p_transforms) = 0;
	virtual Transform3D skeleton_bone_get_transform(RID p_skeleton, int p_bone) const = 0;
	virtual void skeleton_bone_set_transform_2d(RID p_skeleton, int p_bone, const Transform2D &p_transform) = 0;
	virtual Transform2D skeleton_bone_get_transform_2d(RID p_skeleton, int p_bone) const = 0;
	virtual void skeleton_set_base_transform_2d(RID p_skeleton, const Transform2D &p_base_transform) = 0;

	virtual void skeleton_update_dependency(RID p_base, DependencyTracker *p_instance) = 0;

	/* INTERPOLATION */

	struct InterpolationData {
		void notify_free_multimesh(RID p_rid);
		LocalVector<RID> multimesh_interpolate_update_list;
		LocalVector<RID> multimesh_transform_update_lists[2];
		LocalVector<RID> *multimesh_transform_update_list_curr = &multimesh_transform_update_lists[0];
		LocalVector<RID> *multimesh_transform_update_list_prev = &multimesh_transform_update_lists[1];
	} _interpolation_data;

	void update_interpolation_tick(bool p_process = true);
	void update_interpolation_frame(bool p_process = true);
};
