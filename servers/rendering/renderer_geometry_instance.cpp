/**************************************************************************/
/*  renderer_geometry_instance.cpp                                        */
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

#include "servers/rendering/renderer_geometry_instance.h"

#include "servers/rendering/storage/light_storage.h"

SafeNumeric<uint64_t> RenderGeometryInstanceBase::rt_generation_counter;

void RenderGeometryInstanceBase::set_skeleton(RID p_skeleton) {
	bump_rt_generation();
	data->skeleton = p_skeleton;

	_mark_dirty();
	data->dirty_dependencies = true;
}

void RenderGeometryInstanceBase::set_material_override(RID p_override) {
	bump_rt_generation();
	data->material_override = p_override;

	_mark_dirty();
	data->dirty_dependencies = true;
}

void RenderGeometryInstanceBase::set_material_overlay(RID p_overlay) {
	bump_rt_generation();
	data->material_overlay = p_overlay;

	_mark_dirty();
	data->dirty_dependencies = true;
}

void RenderGeometryInstanceBase::set_color_material(RID p_material, RID p_pick_material) {
	data->color_material = p_material;
	data->pick_material = p_pick_material;

	_mark_dirty();
	data->dirty_dependencies = true;
}

void RenderGeometryInstanceBase::set_surface_materials(const Vector<RID> &p_materials) {
	bump_rt_generation();
	data->surface_materials = p_materials;

	_mark_dirty();
	data->dirty_dependencies = true;
}

void RenderGeometryInstanceBase::set_mesh_instance(RID p_mesh_instance) {
	bump_rt_generation();
	mesh_instance = p_mesh_instance;

	_mark_dirty();
}

void RenderGeometryInstanceBase::set_transform(const Transform3D &p_transform, const AABB &p_aabb, const AABB &p_transformed_aabb) {
	bump_rt_transform_generation();
	transform = p_transform;
	mirror = p_transform.basis.determinant() < 0;
	data->aabb = p_aabb;
	transformed_aabb = p_transformed_aabb;

	Vector3 model_scale_vec = p_transform.basis.get_scale_abs();
	// handle non uniform scale here

	float max_scale = MAX(model_scale_vec.x, MAX(model_scale_vec.y, model_scale_vec.z));
	float min_scale = MIN(model_scale_vec.x, MIN(model_scale_vec.y, model_scale_vec.z));
	non_uniform_scale = max_scale >= 0.0 && (min_scale / max_scale) < 0.999;

	lod_model_scale = max_scale;
}

void RenderGeometryInstanceBase::set_pivot_data(float p_sorting_offset, bool p_use_aabb_center) {
	sorting_offset = p_sorting_offset;
	use_aabb_center = p_use_aabb_center;
}

void RenderGeometryInstanceBase::set_lod_bias(float p_lod_bias) {
	bump_rt_generation();
	lod_bias = p_lod_bias;
}

void RenderGeometryInstanceBase::set_lod_record_scale(float p_scale) {
	bump_rt_generation();
	lod_record_scale = p_scale;
}

void RenderGeometryInstanceBase::set_layer_mask(uint32_t p_layer_mask) {
	bump_rt_generation();
	layer_mask = p_layer_mask;
}

void RenderGeometryInstanceBase::set_rt_shadows_only(bool p_shadows_only) {
	bump_rt_generation();
	rt_shadows_only = p_shadows_only;
}

void RenderGeometryInstanceBase::set_rt_self_shadowing(bool p_self_shadowing) {
	bump_rt_generation();
	rt_self_shadowing = p_self_shadowing;
}

void RenderGeometryInstanceBase::set_rt_shadow_caster(bool p_casts) {
	bump_rt_generation();
	rt_shadow_caster = p_casts;
}

void RenderGeometryInstanceBase::set_rt_rest_variant_set(uint64_t p_set) {
	bump_rt_generation();
	rt_rest_variant_set = p_set;
}

void RenderGeometryInstanceBase::set_rt_rest_variant_source(bool p_source) {
	bump_rt_generation();
	rt_rest_variant_source = p_source;
}

// Only read when the instance's captures are scheduled, each frame: nothing cached depends on it.
void RenderGeometryInstanceBase::set_rt_travel(double p_metres) {
	rt_travel = p_metres;
}

void RenderGeometryInstanceBase::set_rt_blas_update(RSE::RTBlasUpdate p_update) {
	bump_rt_generation();
	rt_blas_update = p_update;
}

void RenderGeometryInstanceBase::set_fade_range(bool p_enable_near, float p_near_begin, float p_near_end, bool p_enable_far, float p_far_begin, float p_far_end) {
	bump_rt_generation();
	fade_near = p_enable_near;
	fade_near_begin = p_near_begin;
	fade_near_end = p_near_end;
	fade_far = p_enable_far;
	fade_far_begin = p_far_begin;
	fade_far_end = p_far_end;
}

void RenderGeometryInstanceBase::set_parent_fade_alpha(float p_alpha) {
	bump_rt_generation();
	parent_fade_alpha = p_alpha;
}

void RenderGeometryInstanceBase::set_transparency(float p_transparency) {
	bump_rt_generation();
	force_alpha = CLAMP(1.0 - p_transparency, 0, 1);
}

void RenderGeometryInstanceBase::set_use_baked_light(bool p_enable) {
	bump_rt_generation();
	data->use_baked_light = p_enable;

	_mark_dirty();
}

void RenderGeometryInstanceBase::set_use_dynamic_gi(bool p_enable) {
	bump_rt_generation();
	data->use_dynamic_gi = p_enable;

	_mark_dirty();
}

void RenderGeometryInstanceBase::set_instance_shader_uniforms_offset(int32_t p_offset) {
	bump_rt_generation();
	shader_uniforms_offset = p_offset;

	_mark_dirty();
}

void RenderGeometryInstanceBase::set_cast_double_sided_shadows(bool p_enable) {
	bump_rt_generation();
	data->cast_double_sided_shadows = p_enable;

	_mark_dirty();
}

void RenderGeometryInstanceBase::reset_motion_vectors() {
}

Transform3D RenderGeometryInstanceBase::get_transform() {
	return transform;
}

AABB RenderGeometryInstanceBase::get_aabb() {
	return data->aabb;
}

bool RenderGeometryInstanceBase::shadow_view_has_near_casters(const PagedArray<RenderGeometryInstance *> &p_instances, const Projection &p_projection, const Transform3D &p_transform) {
	if (p_projection.is_orthogonal()) {
		return false;
	}
	const real_t z_near = p_projection.get_z_near();
	if (z_near <= RendererLightStorage::LAMP_SHADOW_NEAR * 1.001f) {
		return false;
	}
	const Vector3 forward = -p_transform.basis.get_column(2).normalized();
	for (uint64_t i = 0; i < p_instances.size(); i++) {
		const AABB &aabb = static_cast<const RenderGeometryInstanceBase *>(p_instances[i])->transformed_aabb;
		const Vector3 half = aabb.size * 0.5f;
		const real_t middle = forward.dot(aabb.position + half - p_transform.origin);
		const real_t reach = forward.abs().dot(half);
		if (middle - reach < z_near * 1.001f && middle + reach > RendererLightStorage::LAMP_SHADOW_NEAR) {
			return true;
		}
	}
	return false;
}
