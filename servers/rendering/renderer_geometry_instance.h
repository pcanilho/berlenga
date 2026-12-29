/**************************************************************************/
/*  renderer_geometry_instance.h                                          */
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
#include "core/math/projection.h"
#include "core/math/rect2.h"
#include "core/math/transform_3d.h"
#include "core/templates/paged_array.h"
#include "core/templates/rid.h"
#include "core/templates/safe_refcount.h"
#include "servers/rendering/storage/utilities.h"

// API definition for our RenderGeometryInstance class so we can expose this through GDExtension in the near future
class RenderGeometryInstance {
public:
	virtual ~RenderGeometryInstance() {}

	virtual void _mark_dirty() = 0;

	virtual void set_skeleton(RID p_skeleton) = 0;
	virtual void set_material_override(RID p_override) = 0;
	virtual void set_material_overlay(RID p_overlay) = 0;
	virtual void set_color_material(RID p_material, RID p_pick_material) = 0;
	virtual void set_surface_materials(const Vector<RID> &p_materials) = 0;
	virtual void set_mesh_instance(RID p_mesh_instance) = 0;
	virtual void set_scenario(RID p_scenario) {} // Whose views draw it. RID(): none.
	virtual void set_transform(const Transform3D &p_transform, const AABB &p_aabb, const AABB &p_transformed_aabb) = 0;
	virtual void set_pivot_data(float p_sorting_offset, bool p_use_aabb_center) = 0;
	virtual void set_lod_bias(float p_lod_bias) = 0;
	virtual void set_lod_record_scale(float p_scale) = 0;
	// The most the material moves a vertex from rest, metres (vertex_motion_bound; negative: not declared).
	virtual void set_motion_bound(float p_metres) {}
	// Drawn wherever its bounds are (instance_set_ignore_culling()).
	virtual void set_ignore_culling(bool p_ignore) {}
	virtual void set_layer_mask(uint32_t p_layer_mask) = 0;
	virtual void set_fade_range(bool p_enable_near, float p_near_begin, float p_near_end, bool p_enable_far, float p_far_begin, float p_far_end) = 0;
	// The fade range is each record's own (a crowd and its cards, RenderingServer.multimesh_set_impostor()): it means nothing
	// where the renderer draws the MultiMesh whole.
	virtual void set_fade_records_only(bool p_enable) {}
	virtual void set_parent_fade_alpha(float p_alpha) = 0;
	virtual void set_transparency(float p_transparency) = 0;
	virtual void set_use_baked_light(bool p_enable) = 0;
	virtual void set_use_dynamic_gi(bool p_enable) = 0;
	virtual void set_use_lightmap(RID p_lightmap_instance, const Rect2 &p_lightmap_uv_scale, int p_lightmap_slice_index) = 0;
	virtual void set_lightmap_capture(const Color *p_sh9) = 0;
	virtual void set_instance_shader_uniforms_offset(int32_t p_offset) = 0;
	virtual void set_cast_double_sided_shadows(bool p_enable) = 0;

	virtual void reset_motion_vectors() = 0;

	virtual Transform3D get_transform() = 0;
	virtual AABB get_aabb() = 0;

	virtual void clear_light_instances() = 0;
	virtual void pair_light_instance(const RID p_light_instance, RSE::LightType light_type, uint32_t placement_idx) = 0;
	virtual void pair_reflection_probe_instances(const RID *p_reflection_probe_instances, uint32_t p_reflection_probe_instance_count) = 0;
	virtual void pair_decal_instances(const RID *p_decal_instances, uint32_t p_decal_instance_count) = 0;
	virtual void pair_voxel_gi_instances(const RID *p_voxel_gi_instances, uint32_t p_voxel_gi_instance_count) = 0;

	virtual void set_softshadow_projector_pairing(bool p_softshadow, bool p_projector) = 0;

	virtual void set_rt_procedural(bool p_procedural, const AABB &p_aabb) {}
	virtual void set_rt_procedural_bounds(const Vector<float> &p_aabb_data, bool p_expose_bounds) {}
	virtual void set_rt_shadow_caster(bool p_casts) {}
	virtual void set_rt_shadows_only(bool p_shadows_only) {}
	virtual void set_rt_self_shadowing(bool p_self_shadowing) {}
	virtual void set_rt_blas_update(RSE::RTBlasUpdate p_update) {}
	virtual void set_rt_travel(double p_metres) {}
	virtual void set_rt_rest_variant_set(uint64_t p_set) {}
	virtual void set_rt_rest_variant_source(bool p_source) {}
	// Draw this part MultiMesh's mesh under each record of the base MultiMesh (RenderingServer.mesh_set_parts), each
	// record drawing every part record; RID(): draw the base. Only when the renderer supports it
	// (RendererSceneRender::geometry_instance_supports_assembly_parts()).
	virtual void set_assembly_part(RID p_part_multimesh) {}
	// A part of a single instance's mesh (RenderingServer.mesh_set_parts): the instance's transform is the assembly's
	// (the shaders' ASSEMBLY_MATRIX), not its records'.
	virtual void set_assembly_single_owner(bool p_enable) {}
	// Of such a part: the instance's mesh, whose parts it draws (its far planes and their error,
	// RenderingServer.mesh_set_parts_ray_planes, decide which of its parts the path tracer traces).
	virtual void set_assembly_owner_mesh(RID p_mesh) {}
	// Drawn by the path tracer only (a plant's far planes, RenderingServer.mesh_set_parts_ray_planes): raster skips it.
	virtual void set_ray_only(bool p_enable) {}
	// Nonzero: this instance and others with the same id are one assembly (a mesh and its parts), whose geometry
	// updates must not be split across frames (the path tracer's dynamic BLAS scheduler holds or updates them together).
	virtual void set_assembly_group(uint32_t p_group) {}
};

// Base implementation of RenderGeometryInstance shared by internal renderers.
class RenderGeometryInstanceBase : public RenderGeometryInstance {
public:
	// setup
	uint32_t base_flags = 0;
	uint32_t flags_cache = 0;

	// used during rendering
	float depth = 0;

	RID mesh_instance;

	Transform3D transform;
	bool mirror = false;
	AABB transformed_aabb;
	// Whether a lamp's shadow view has casters before the near plane it is drawn from, where that lies past the lamps' own
	// (RendererLightStorage::spot_shadow_near()). Its pipelines then clamp their depth, and drop by themselves what lies
	// closer than LAMP_SHADOW_NEAR, as the near plane drops it in every other view.
	static bool shadow_view_has_near_casters(const PagedArray<RenderGeometryInstance *> &p_instances, const Projection &p_projection, const Transform3D &p_transform);
	bool non_uniform_scale = false;
	float lod_model_scale = 1.0;
	float lod_bias = 0.0;
	// A MultiMesh's largest record scale. A level picked for the whole instance counts it (lod_instance_scale()); one
	// picked per record counts the record's own instead.
	float lod_record_scale = 1.0;
	_FORCE_INLINE_ float lod_instance_scale() const { return lod_model_scale * lod_bias * lod_record_scale; }
	// Where levels are picked per record: how many levels the records span is judged at the far end of the box for one
	// this much smaller than the mesh. Judged for the mesh at its built size, stones a fifth of it would all stay at the
	// nearest one's level.
	_FORCE_INLINE_ float lod_far_record_scale() const { return MIN(lod_record_scale, 1.0f); }
	float motion_bound = -1.0f;
	bool ignore_culling = false;
	float sorting_offset = 0.0;
	bool use_aabb_center = true;

	uint32_t layer_mask = 1;
	bool rt_shadow_caster = true; // RendererSceneCull::is_shadow_cast_by(..., SHADOW_RENDERER_PATH_TRACER).
	bool rt_shadows_only = false; // cast_shadows == SHADOW_CASTING_SETTING_SHADOWS_ONLY.
	bool rt_self_shadowing = false; // cast_shadows == SHADOW_CASTING_SETTING_SELF_SHADOWING.
	double rt_travel = -1.0; // RenderingServer::instance_geometry_set_rt_travel().
	RSE::RTBlasUpdate rt_blas_update = RSE::RT_BLAS_UPDATE_AUTO; // AUTO follows the shader's rt_blas render mode.
	// instance_set_rt_rest_variants(): its variant set's key (RendererSceneRender::RTCullData::rest_variant_sets), 0 for none.
	uint64_t rt_rest_variant_set = 0;
	bool rt_rest_variant_source = false; // A rest variant: captured once with IN_RT_REST, never traced on its own.

	bool fade_near = false;
	float fade_near_begin = 0;
	float fade_near_end = 0;
	bool fade_far = false;
	float fade_far_begin = 0;
	float fade_far_end = 0;
	bool fade_records_only = false;

	float parent_fade_alpha = 1.0;
	float force_alpha = 1.0;

	int32_t shader_uniforms_offset = -1;

	// Renewed by every change the path tracer's TLAS reads from this instance; never repeats across instances or
	// over time, so persistent RT instance slots skip instances whose generation is unchanged.
	uint64_t rt_generation = 0;
	// Its value at the last of those changes that wasn't only a new transform: an instance that just moved keeps its slot
	// and has it moved in place.
	uint64_t rt_state_generation = 0;
	static SafeNumeric<uint64_t> rt_generation_counter;
	void bump_rt_generation() {
		rt_generation = rt_generation_counter.increment();
		rt_state_generation = rt_generation;
	}
	void bump_rt_transform_generation() { rt_generation = rt_generation_counter.increment(); }

	struct Data {
		//data used less often goes into regular heap
		RID base;
		RSE::InstanceType base_type;

		RID skeleton;
		Vector<RID> surface_materials;
		RID material_override;
		RID material_overlay;
		RID color_material; // the camera's opaque colour pass only (Forward+)
		RID pick_material; // picks the pixels color_material draws, by what it does not discard; null: all of them
		AABB aabb;

		bool use_baked_light = false;
		bool use_dynamic_gi = false;
		bool cast_double_sided_shadows = false;
		bool dirty_dependencies = false;

		DependencyTracker dependency_tracker;
	};

	Data *data = nullptr;

	virtual void set_skeleton(RID p_skeleton) override;
	virtual void set_material_override(RID p_override) override;
	virtual void set_material_overlay(RID p_overlay) override;
	virtual void set_color_material(RID p_material, RID p_pick_material) override;
	virtual void set_surface_materials(const Vector<RID> &p_materials) override;
	virtual void set_mesh_instance(RID p_mesh_instance) override;
	virtual void set_transform(const Transform3D &p_transform, const AABB &p_aabb, const AABB &p_transformed_aabb) override;
	virtual void set_pivot_data(float p_sorting_offset, bool p_use_aabb_center) override;
	virtual void set_lod_bias(float p_lod_bias) override;
	virtual void set_lod_record_scale(float p_scale) override;
	virtual void set_motion_bound(float p_metres) override { motion_bound = p_metres; }
	virtual void set_ignore_culling(bool p_ignore) override { ignore_culling = p_ignore; }
	virtual void set_layer_mask(uint32_t p_layer_mask) override;
	virtual void set_fade_range(bool p_enable_near, float p_near_begin, float p_near_end, bool p_enable_far, float p_far_begin, float p_far_end) override;
	virtual void set_fade_records_only(bool p_enable) override { fade_records_only = p_enable; }
	virtual void set_parent_fade_alpha(float p_alpha) override;
	virtual void set_transparency(float p_transparency) override;
	virtual void set_use_baked_light(bool p_enable) override;
	virtual void set_use_dynamic_gi(bool p_enable) override;
	virtual void set_instance_shader_uniforms_offset(int32_t p_offset) override;
	virtual void set_cast_double_sided_shadows(bool p_enable) override;
	virtual void set_rt_shadow_caster(bool p_casts) override;
	virtual void set_rt_shadows_only(bool p_shadows_only) override;
	virtual void set_rt_self_shadowing(bool p_self_shadowing) override;
	virtual void set_rt_blas_update(RSE::RTBlasUpdate p_update) override;
	virtual void set_rt_travel(double p_metres) override;
	virtual void set_rt_rest_variant_set(uint64_t p_set) override;
	virtual void set_rt_rest_variant_source(bool p_source) override;

	virtual void reset_motion_vectors() override;

	virtual Transform3D get_transform() override;
	virtual AABB get_aabb() override;
};
