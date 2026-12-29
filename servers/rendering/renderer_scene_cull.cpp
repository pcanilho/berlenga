/**************************************************************************/
/*  renderer_scene_cull.cpp                                               */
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

#include "renderer_scene_cull.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/math/geometry_3d.h"
#include "core/object/callable_mp.h"
#include "core/object/worker_thread_pool.h"
#include "core/os/frame_cpu_stats.h"
#include "core/os/os.h"
#include "servers/rendering/rendering_light_culler.h"
#include "servers/rendering/rendering_perf_features.h"
#include "servers/rendering/rendering_server.h"
#include "servers/rendering/rendering_server_default.h"

#ifndef XR_DISABLED
#include "servers/xr/xr_interface.h"
#include "servers/xr/xr_server.h"
#endif

//#define DEBUG_CULL_TIME
#ifdef DEBUG_CULL_TIME
#include "core/os/os.h"
#endif

/* HALTON SEQUENCE */

#ifndef _3D_DISABLED
static float get_halton_value(int p_index, int p_base) {
	float f = 1;
	float r = 0;
	while (p_index > 0) {
		f = f / static_cast<float>(p_base);
		r = r + f * (p_index % p_base);
		p_index = p_index / p_base;
	}
	return r * 2.0f - 1.0f;
}
#endif // _3D_DISABLED

static void _geometry_instance_set_shadow_casting(RenderGeometryInstance *p_geometry_instance, const RendererSceneCull::Instance *p_instance) {
	const RSE::ShadowCastingSetting setting = p_instance->cast_shadows;
	p_geometry_instance->set_cast_double_sided_shadows(setting == RSE::SHADOW_CASTING_SETTING_DOUBLE_SIDED);
	p_geometry_instance->set_rt_shadow_caster(p_instance->casts_shadow_in(RSE::SHADOW_RENDERER_PATH_TRACER));
	p_geometry_instance->set_rt_shadows_only(setting == RSE::SHADOW_CASTING_SETTING_SHADOWS_ONLY);
	p_geometry_instance->set_rt_self_shadowing(setting == RSE::SHADOW_CASTING_SETTING_SELF_SHADOWING);
}

/* EVENT QUEUING */

void RendererSceneCull::tick() {
	if (_interpolation_data.interpolation_enabled) {
		update_interpolation_tick(true);
	}
}

void RendererSceneCull::pre_draw(bool p_will_draw) {
	if (_interpolation_data.interpolation_enabled) {
		update_interpolation_frame(p_will_draw);
	}
}

/* CAMERA API */

RID RendererSceneCull::camera_allocate() {
	return camera_owner.allocate_rid();
}
void RendererSceneCull::camera_initialize(RID p_rid) {
	camera_owner.initialize_rid(p_rid);
}

void RendererSceneCull::camera_set_perspective(RID p_camera, float p_fovy_degrees, float p_z_near, float p_z_far) {
	Camera *camera = camera_owner.get_or_null(p_camera);
	ERR_FAIL_NULL(camera);
	camera->type = Camera::PERSPECTIVE;
	camera->fov = p_fovy_degrees;
	camera->znear = p_z_near;
	camera->zfar = p_z_far;
}

void RendererSceneCull::camera_set_orthogonal(RID p_camera, float p_size, float p_z_near, float p_z_far) {
	Camera *camera = camera_owner.get_or_null(p_camera);
	ERR_FAIL_NULL(camera);
	camera->type = Camera::ORTHOGONAL;
	camera->size = p_size;
	camera->znear = p_z_near;
	camera->zfar = p_z_far;
}

void RendererSceneCull::camera_set_frustum(RID p_camera, float p_size, Vector2 p_offset, float p_z_near, float p_z_far) {
	Camera *camera = camera_owner.get_or_null(p_camera);
	ERR_FAIL_NULL(camera);
	camera->type = Camera::FRUSTUM;
	camera->size = p_size;
	camera->offset = p_offset;
	camera->znear = p_z_near;
	camera->zfar = p_z_far;
}

void RendererSceneCull::camera_set_transform(RID p_camera, const Transform3D &p_transform) {
	Camera *camera = camera_owner.get_or_null(p_camera);
	ERR_FAIL_NULL(camera);

	camera->transform = p_transform.orthonormalized();
}

void RendererSceneCull::camera_set_cull_mask(RID p_camera, uint32_t p_layers) {
	Camera *camera = camera_owner.get_or_null(p_camera);
	ERR_FAIL_NULL(camera);

	camera->visible_layers = p_layers;
}

void RendererSceneCull::camera_set_environment(RID p_camera, RID p_env) {
	Camera *camera = camera_owner.get_or_null(p_camera);
	ERR_FAIL_NULL(camera);
	camera->env = p_env;
}

void RendererSceneCull::camera_set_camera_attributes(RID p_camera, RID p_attributes) {
	Camera *camera = camera_owner.get_or_null(p_camera);
	ERR_FAIL_NULL(camera);
	camera->attributes = p_attributes;
}

void RendererSceneCull::camera_set_compositor(RID p_camera, RID p_compositor) {
	Camera *camera = camera_owner.get_or_null(p_camera);
	ERR_FAIL_NULL(camera);
	camera->compositor = p_compositor;
}

void RendererSceneCull::camera_set_use_vertical_aspect(RID p_camera, bool p_enable) {
	Camera *camera = camera_owner.get_or_null(p_camera);
	ERR_FAIL_NULL(camera);
	camera->vaspect = p_enable;
}

bool RendererSceneCull::is_camera(RID p_camera) const {
	return camera_owner.owns(p_camera);
}

/* OCCLUDER API */

RID RendererSceneCull::occluder_allocate() {
	return RendererSceneOcclusionCull::get_singleton()->occluder_allocate();
}

void RendererSceneCull::occluder_initialize(RID p_rid) {
	RendererSceneOcclusionCull::get_singleton()->occluder_initialize(p_rid);
}

void RendererSceneCull::occluder_set_mesh(RID p_occluder, const PackedVector3Array &p_vertices, const PackedInt32Array &p_indices) {
	RendererSceneOcclusionCull::get_singleton()->occluder_set_mesh(p_occluder, p_vertices, p_indices);
}

/* SCENARIO API */

// Whether a geometry instance is drawn into a light's shadow: only then does a change to it
// make the light's shadow stale. A lamp's cube was redrawn for every moving instance in its
// range, its shadow_caster_mask notwithstanding.
static _FORCE_INLINE_ bool _casts_into(RID p_light_base, uint32_t p_layer_mask) {
	return (p_layer_mask & RSG::light_storage->light_get_shadow_caster_mask(p_light_base)) != 0;
}

void RendererSceneCull::_instance_pair(Instance *p_A, Instance *p_B) {
	RendererSceneCull *self = (RendererSceneCull *)singleton;
	Instance *A = p_A;
	Instance *B = p_B;

	//instance indices are designed so greater always contains lesser
	if (A->base_type > B->base_type) {
		SWAP(A, B); //lesser always first
	}

	if (B->base_type == RSE::INSTANCE_LIGHT && ((1 << A->base_type) & RSE::INSTANCE_GEOMETRY_MASK)) {
		InstanceLightData *light = static_cast<InstanceLightData *>(B->base_data);
		InstanceGeometryData *geom = static_cast<InstanceGeometryData *>(A->base_data);

		if (!(light->cull_mask & A->layer_mask)) {
			// Early return if the object's layer mask doesn't match the light's cull mask.
			return;
		}

		geom->lights.insert(B);
		light->geometries.insert(A);

		if (geom->can_cast_shadows && _casts_into(B->base, A->layer_mask)) {
			if (_rigid_reuse_enabled() && RSG::light_storage->light_get_type(B->base) != RSE::LIGHT_DIRECTIONAL) {
				// Whether it joins the still casters' part is seen by their signature when drawn: a caster passing
				// through the light's range (the train under a sliding lamp) only redraws the moving part.
				light->make_shadow_dirty_moving();
			} else {
				light->make_shadow_dirty();
			}
		}

		if (A->scenario && A->array_index >= 0) {
			InstanceData &idata = A->scenario->instance_data[A->array_index];
			idata.flags |= InstanceData::FLAG_GEOM_LIGHTING_DIRTY;
		}

		if (light->uses_projector) {
			geom->projector_count++;
			if (geom->projector_count == 1) {
				InstanceData &idata = A->scenario->instance_data[A->array_index];
				idata.flags |= InstanceData::FLAG_GEOM_PROJECTOR_SOFTSHADOW_DIRTY;
			}
		}

		if (light->uses_softshadow) {
			geom->softshadow_count++;
			if (geom->softshadow_count == 1) {
				InstanceData &idata = A->scenario->instance_data[A->array_index];
				idata.flags |= InstanceData::FLAG_GEOM_PROJECTOR_SOFTSHADOW_DIRTY;
			}
		}

	} else if (self->geometry_instance_pair_mask & (1 << RSE::INSTANCE_REFLECTION_PROBE) && B->base_type == RSE::INSTANCE_REFLECTION_PROBE && ((1 << A->base_type) & RSE::INSTANCE_GEOMETRY_MASK)) {
		if (!(A->layer_mask & RSG::light_storage->reflection_probe_get_reflection_mask(B->base))) {
			// Early return if the object's layer mask doesn't match the reflection mask.
			return;
		}

		InstanceReflectionProbeData *reflection_probe = static_cast<InstanceReflectionProbeData *>(B->base_data);
		InstanceGeometryData *geom = static_cast<InstanceGeometryData *>(A->base_data);

		geom->reflection_probes.insert(B);
		reflection_probe->geometries.insert(A);

		if (A->scenario && A->array_index >= 0) {
			InstanceData &idata = A->scenario->instance_data[A->array_index];
			idata.flags |= InstanceData::FLAG_GEOM_REFLECTION_DIRTY;
		}

	} else if (self->geometry_instance_pair_mask & (1 << RSE::INSTANCE_DECAL) && B->base_type == RSE::INSTANCE_DECAL && ((1 << A->base_type) & RSE::INSTANCE_GEOMETRY_MASK)) {
		InstanceDecalData *decal = static_cast<InstanceDecalData *>(B->base_data);
		InstanceGeometryData *geom = static_cast<InstanceGeometryData *>(A->base_data);

		if (!(decal->cull_mask & A->layer_mask)) {
			// Early return if the object's layer mask doesn't match the decal's cull mask.
			return;
		}

		geom->decals.insert(B);
		decal->geometries.insert(A);

		if (A->scenario && A->array_index >= 0) {
			InstanceData &idata = A->scenario->instance_data[A->array_index];
			idata.flags |= InstanceData::FLAG_GEOM_DECAL_DIRTY;
		}

	} else if (B->base_type == RSE::INSTANCE_LIGHTMAP && ((1 << A->base_type) & RSE::INSTANCE_GEOMETRY_MASK)) {
		InstanceLightmapData *lightmap_data = static_cast<InstanceLightmapData *>(B->base_data);
		InstanceGeometryData *geom = static_cast<InstanceGeometryData *>(A->base_data);

		if (A->dynamic_gi) {
			geom->lightmap_captures.insert(B);
			lightmap_data->geometries.insert(A);

			if (A->scenario && A->array_index >= 0) {
				InstanceData &idata = A->scenario->instance_data[A->array_index];
				idata.flags |= InstanceData::FLAG_LIGHTMAP_CAPTURE;
			}
			((RendererSceneCull *)self)->_instance_queue_update(A, false, false); //need to update capture
		}

	} else if (self->geometry_instance_pair_mask & (1 << RSE::INSTANCE_VOXEL_GI) && B->base_type == RSE::INSTANCE_VOXEL_GI && ((1 << A->base_type) & RSE::INSTANCE_GEOMETRY_MASK)) {
		InstanceVoxelGIData *voxel_gi = static_cast<InstanceVoxelGIData *>(B->base_data);
		InstanceGeometryData *geom = static_cast<InstanceGeometryData *>(A->base_data);

		geom->voxel_gi_instances.insert(B);

		if (A->dynamic_gi) {
			voxel_gi->dynamic_geometries.insert(A);
		} else {
			voxel_gi->geometries.insert(A);
		}

		if (A->scenario && A->array_index >= 0) {
			InstanceData &idata = A->scenario->instance_data[A->array_index];
			idata.flags |= InstanceData::FLAG_GEOM_VOXEL_GI_DIRTY;
		}

	} else if (B->base_type == RSE::INSTANCE_VOXEL_GI && A->base_type == RSE::INSTANCE_LIGHT) {
		InstanceVoxelGIData *voxel_gi = static_cast<InstanceVoxelGIData *>(B->base_data);
		voxel_gi->lights.insert(A);
	} else if (B->base_type == RSE::INSTANCE_PARTICLES_COLLISION && A->base_type == RSE::INSTANCE_PARTICLES) {
		InstanceParticlesCollisionData *collision = static_cast<InstanceParticlesCollisionData *>(B->base_data);

		if ((collision->cull_mask & A->layer_mask)) {
			RSG::particles_storage->particles_add_collision(A->base, collision->instance);
		}
	}
}

void RendererSceneCull::_instance_unpair(Instance *p_A, Instance *p_B) {
	RendererSceneCull *self = singleton;
	Instance *A = p_A;
	Instance *B = p_B;

	//instance indices are designed so greater always contains lesser
	if (A->base_type > B->base_type) {
		SWAP(A, B); //lesser always first
	}

	if (B->base_type == RSE::INSTANCE_LIGHT && ((1 << A->base_type) & RSE::INSTANCE_GEOMETRY_MASK)) {
		InstanceLightData *light = static_cast<InstanceLightData *>(B->base_data);
		InstanceGeometryData *geom = static_cast<InstanceGeometryData *>(A->base_data);

		if (!(light->cull_mask & A->layer_mask)) {
			// Early return if the object's layer mask doesn't match the light's cull mask.
			return;
		}

		geom->lights.erase(B);
		light->geometries.erase(A);
		light->rigid_relations.erase(A);

		if (geom->can_cast_shadows && _casts_into(B->base, A->layer_mask)) {
			if (_rigid_reuse_enabled() && RSG::light_storage->light_get_type(B->base) != RSE::LIGHT_DIRECTIONAL) {
				light->make_shadow_dirty_moving(); // (as when paired)
			} else {
				light->make_shadow_dirty();
			}
		}

		if (A->scenario && A->array_index >= 0) {
			InstanceData &idata = A->scenario->instance_data[A->array_index];
			idata.flags |= InstanceData::FLAG_GEOM_LIGHTING_DIRTY;
		}

		if (light->uses_projector) {
#ifdef DEBUG_ENABLED
			if (geom->projector_count == 0) {
				ERR_PRINT("geom->projector_count==0 - BUG!");
			}
#endif
			geom->projector_count--;
			if (geom->projector_count == 0) {
				InstanceData &idata = A->scenario->instance_data[A->array_index];
				idata.flags |= InstanceData::FLAG_GEOM_PROJECTOR_SOFTSHADOW_DIRTY;
			}
		}

		if (light->uses_softshadow) {
#ifdef DEBUG_ENABLED
			if (geom->softshadow_count == 0) {
				ERR_PRINT("geom->softshadow_count==0 - BUG!");
			}
#endif
			geom->softshadow_count--;
			if (geom->softshadow_count == 0) {
				InstanceData &idata = A->scenario->instance_data[A->array_index];
				idata.flags |= InstanceData::FLAG_GEOM_PROJECTOR_SOFTSHADOW_DIRTY;
			}
		}

	} else if (self->geometry_instance_pair_mask & (1 << RSE::INSTANCE_REFLECTION_PROBE) && B->base_type == RSE::INSTANCE_REFLECTION_PROBE && ((1 << A->base_type) & RSE::INSTANCE_GEOMETRY_MASK)) {
		InstanceReflectionProbeData *reflection_probe = static_cast<InstanceReflectionProbeData *>(B->base_data);
		InstanceGeometryData *geom = static_cast<InstanceGeometryData *>(A->base_data);

		geom->reflection_probes.erase(B);
		reflection_probe->geometries.erase(A);

		if (A->scenario && A->array_index >= 0) {
			InstanceData &idata = A->scenario->instance_data[A->array_index];
			idata.flags |= InstanceData::FLAG_GEOM_REFLECTION_DIRTY;
		}

	} else if (self->geometry_instance_pair_mask & (1 << RSE::INSTANCE_DECAL) && B->base_type == RSE::INSTANCE_DECAL && ((1 << A->base_type) & RSE::INSTANCE_GEOMETRY_MASK)) {
		InstanceDecalData *decal = static_cast<InstanceDecalData *>(B->base_data);
		InstanceGeometryData *geom = static_cast<InstanceGeometryData *>(A->base_data);

		if (!(decal->cull_mask & A->layer_mask)) {
			// Early return if the object's layer mask doesn't match the decal's cull mask.
			return;
		}

		geom->decals.erase(B);
		decal->geometries.erase(A);

		if (A->scenario && A->array_index >= 0) {
			InstanceData &idata = A->scenario->instance_data[A->array_index];
			idata.flags |= InstanceData::FLAG_GEOM_DECAL_DIRTY;
		}

	} else if (B->base_type == RSE::INSTANCE_LIGHTMAP && ((1 << A->base_type) & RSE::INSTANCE_GEOMETRY_MASK)) {
		InstanceLightmapData *lightmap_data = static_cast<InstanceLightmapData *>(B->base_data);
		InstanceGeometryData *geom = static_cast<InstanceGeometryData *>(A->base_data);
		if (A->dynamic_gi) {
			geom->lightmap_captures.erase(B);

			if (geom->lightmap_captures.is_empty() && A->scenario && A->array_index >= 0) {
				InstanceData &idata = A->scenario->instance_data[A->array_index];
				idata.flags &= ~InstanceData::FLAG_LIGHTMAP_CAPTURE;
			}

			lightmap_data->geometries.erase(A);
			self->_instance_queue_update(A, false, false); //need to update capture
		}

	} else if (self->geometry_instance_pair_mask & (1 << RSE::INSTANCE_VOXEL_GI) && B->base_type == RSE::INSTANCE_VOXEL_GI && ((1 << A->base_type) & RSE::INSTANCE_GEOMETRY_MASK)) {
		InstanceVoxelGIData *voxel_gi = static_cast<InstanceVoxelGIData *>(B->base_data);
		InstanceGeometryData *geom = static_cast<InstanceGeometryData *>(A->base_data);

		geom->voxel_gi_instances.erase(B);
		if (A->dynamic_gi) {
			voxel_gi->dynamic_geometries.erase(A);
		} else {
			voxel_gi->geometries.erase(A);
		}

		if (A->scenario && A->array_index >= 0) {
			InstanceData &idata = A->scenario->instance_data[A->array_index];
			idata.flags |= InstanceData::FLAG_GEOM_VOXEL_GI_DIRTY;
		}

	} else if (B->base_type == RSE::INSTANCE_VOXEL_GI && A->base_type == RSE::INSTANCE_LIGHT) {
		InstanceVoxelGIData *voxel_gi = static_cast<InstanceVoxelGIData *>(B->base_data);
		voxel_gi->lights.erase(A);
	} else if (B->base_type == RSE::INSTANCE_PARTICLES_COLLISION && A->base_type == RSE::INSTANCE_PARTICLES) {
		InstanceParticlesCollisionData *collision = static_cast<InstanceParticlesCollisionData *>(B->base_data);

		if ((collision->cull_mask & A->layer_mask)) {
			RSG::particles_storage->particles_remove_collision(A->base, collision->instance);
		}
	}
}

RID RendererSceneCull::scenario_allocate() {
	return scenario_owner.allocate_rid();
}
void RendererSceneCull::scenario_initialize(RID p_rid) {
	scenario_owner.initialize_rid(p_rid);

	Scenario *scenario = scenario_owner.get_or_null(p_rid);
	scenario->self = p_rid;

	scenario->reflection_probe_shadow_atlas = RSG::light_storage->shadow_atlas_create();
	RSG::light_storage->shadow_atlas_set_size(scenario->reflection_probe_shadow_atlas, 1024); //make enough shadows for close distance, don't bother with rest
	RSG::light_storage->shadow_atlas_set_quadrant_subdivision(scenario->reflection_probe_shadow_atlas, 0, 4);
	RSG::light_storage->shadow_atlas_set_quadrant_subdivision(scenario->reflection_probe_shadow_atlas, 1, 4);
	RSG::light_storage->shadow_atlas_set_quadrant_subdivision(scenario->reflection_probe_shadow_atlas, 2, 4);
	RSG::light_storage->shadow_atlas_set_quadrant_subdivision(scenario->reflection_probe_shadow_atlas, 3, 8);

	scenario->reflection_atlas = RSG::light_storage->reflection_atlas_create();

	scenario->instance_aabbs.set_page_pool(&instance_aabb_page_pool);
	scenario->instance_data.set_page_pool(&instance_data_page_pool);
	scenario->instance_visibility.set_page_pool(&instance_visibility_data_page_pool);

	RendererSceneOcclusionCull::get_singleton()->add_scenario(p_rid);
}

void RendererSceneCull::scenario_set_environment(RID p_scenario, RID p_environment) {
	Scenario *scenario = scenario_owner.get_or_null(p_scenario);
	ERR_FAIL_NULL(scenario);
	scenario->environment = p_environment;
}

void RendererSceneCull::scenario_set_camera_attributes(RID p_scenario, RID p_camera_attributes) {
	Scenario *scenario = scenario_owner.get_or_null(p_scenario);
	ERR_FAIL_NULL(scenario);
	scenario->camera_attributes = p_camera_attributes;
}

void RendererSceneCull::scenario_set_compositor(RID p_scenario, RID p_compositor) {
	Scenario *scenario = scenario_owner.get_or_null(p_scenario);
	ERR_FAIL_NULL(scenario);
	scenario->compositor = p_compositor;
}

void RendererSceneCull::_bake_material_cull(Scenario *p_scenario, RID p_material, const AABB &p_aabb, PagedArray<RenderGeometryInstance *> &r_instances) {
	struct CullBake {
		RID material;
		PagedArray<RenderGeometryInstance *> *instances = nullptr;
		_FORCE_INLINE_ bool operator()(void *p_data) {
			Instance *instance = (Instance *)p_data;
			if (!instance->visible || !((1 << instance->base_type) & RSE::INSTANCE_GEOMETRY_MASK) || !instance->base_data) {
				return false;
			}
			if (material.is_valid() && instance->material_override != material) {
				return false;
			}
			InstanceGeometryData *geom = static_cast<InstanceGeometryData *>(instance->base_data);
			if (geom->geometry_instance) {
				instances->push_back(geom->geometry_instance);
			}
			return false;
		}
	};

	CullBake cull;
	cull.material = p_material;
	cull.instances = &r_instances;
	p_scenario->indexers[Scenario::INDEXER_GEOMETRY].aabb_query(p_aabb, cull);
}

Vector3 RendererSceneCull::scenario_get_sun_direction(RID p_scenario) {
	Scenario *scenario = scenario_owner.get_or_null(p_scenario);
	ERR_FAIL_NULL_V(scenario, Vector3());
	for (const Instance *E : scenario->directional_lights) {
		if (E->visible && RSG::light_storage->light_directional_get_sky_mode(E->base) != RSE::LIGHT_DIRECTIONAL_SKY_MODE_SKY_ONLY) {
			return E->transform.basis.get_column(Vector3::AXIS_Z).normalized();
		}
	}
	return Vector3();
}

void RendererSceneCull::scenario_bake_material(RID p_scenario, RID p_material, const AABB &p_aabb, const Transform3D &p_camera, const Projection &p_projection, RID p_framebuffer, const Rect2i &p_region) {
	Scenario *scenario = scenario_owner.get_or_null(p_scenario);
	ERR_FAIL_NULL(scenario);
	ERR_FAIL_COND(p_framebuffer.is_null());

	update_dirty_instances();

	PagedArray<RenderGeometryInstance *> instances;
	instances.set_page_pool(&geometry_instance_cull_page_pool);
	_bake_material_cull(scenario, p_material, p_aabb, instances);
	// Drawn even with nothing in it: the pass clears the region.
	scene_render->render_material(p_camera, p_projection, true, instances, p_framebuffer, p_region, true);
	instances.reset();
}

bool RendererSceneCull::scenario_bake_material_is_ready(RID p_scenario, RID p_material, const AABB &p_aabb) {
	Scenario *scenario = scenario_owner.get_or_null(p_scenario);
	ERR_FAIL_NULL_V(scenario, false);

	update_dirty_instances();

	PagedArray<RenderGeometryInstance *> instances;
	instances.set_page_pool(&geometry_instance_cull_page_pool);
	_bake_material_cull(scenario, p_material, p_aabb, instances);
	const bool ready = scene_render->material_bake_is_ready(instances);
	instances.reset();
	return ready;
}

void RendererSceneCull::scenario_bake_material_prepare(RID p_framebuffer) {
	ERR_FAIL_COND(p_framebuffer.is_null());
	scene_render->material_bake_prepare(p_framebuffer);
}

void RendererSceneCull::scenario_set_fallback_environment(RID p_scenario, RID p_environment) {
	Scenario *scenario = scenario_owner.get_or_null(p_scenario);
	ERR_FAIL_NULL(scenario);
	scenario->fallback_environment = p_environment;
}

void RendererSceneCull::scenario_set_reflection_atlas_size(RID p_scenario, int p_reflection_size, int p_reflection_count) {
	Scenario *scenario = scenario_owner.get_or_null(p_scenario);
	ERR_FAIL_NULL(scenario);
	RSG::light_storage->reflection_atlas_set_size(scenario->reflection_atlas, p_reflection_size, p_reflection_count);
}

bool RendererSceneCull::is_scenario(RID p_scenario) const {
	return scenario_owner.owns(p_scenario);
}

RID RendererSceneCull::scenario_get_environment(RID p_scenario) {
	Scenario *scenario = scenario_owner.get_or_null(p_scenario);
	ERR_FAIL_NULL_V(scenario, RID());
	return scenario->environment;
}

void RendererSceneCull::scenario_remove_viewport_visibility_mask(RID p_scenario, RID p_viewport) {
	Scenario *scenario = scenario_owner.get_or_null(p_scenario);
	ERR_FAIL_NULL(scenario);
	scenario->viewport_shadow_record_eyes.erase(p_viewport);
	if (!scenario->viewport_visibility_masks.has(p_viewport)) {
		return;
	}

	uint64_t mask = scenario->viewport_visibility_masks[p_viewport];
	scenario->used_viewport_visibility_bits &= ~mask;
	scenario->viewport_visibility_masks.erase(p_viewport);
}

void RendererSceneCull::scenario_add_viewport_visibility_mask(RID p_scenario, RID p_viewport) {
	Scenario *scenario = scenario_owner.get_or_null(p_scenario);
	ERR_FAIL_NULL(scenario);
	ERR_FAIL_COND(scenario->viewport_visibility_masks.has(p_viewport));

	uint64_t new_mask = 1;
	while (new_mask & scenario->used_viewport_visibility_bits) {
		new_mask <<= 1;
	}

	if (new_mask == 0) {
		ERR_PRINT("Only 64 viewports per scenario allowed when using visibility ranges.");
		new_mask = ((uint64_t)1) << 63;
	}

	scenario->viewport_visibility_masks[p_viewport] = new_mask;
	scenario->used_viewport_visibility_bits |= new_mask;
}

/* INSTANCING API */

void RendererSceneCull::_instance_queue_update(Instance *p_instance, bool p_update_aabb, bool p_update_dependencies, UpdateCause p_cause) const {
	// Pose writes (bones within the motion bound) and the colour pass's own material leave cached shadows be; anything
	// else queued with them does not.
	p_instance->update_causes |= p_cause;
	p_instance->update_moved_only = false; // instance_set_transform() says so after this.
	if (p_update_aabb) {
		p_instance->update_aabb = true;
	}
	if (p_update_dependencies) {
		p_instance->update_dependencies = true;
	}

	if (p_instance->update_item.in_list()) {
		return;
	}

	_instance_update_list.add(&p_instance->update_item);
}

RID RendererSceneCull::instance_allocate() {
	return instance_owner.allocate_rid();
}
void RendererSceneCull::instance_initialize(RID p_rid) {
	instance_owner.initialize_rid(p_rid);
	Instance *instance = instance_owner.get_or_null(p_rid);
	instance->self = p_rid;
}

void RendererSceneCull::_instance_update_mesh_instance(Instance *p_instance) const {
	bool needs_instance = RSG::mesh_storage->mesh_needs_instance(p_instance->base, p_instance->skeleton.is_valid());
	if (needs_instance != p_instance->mesh_instance.is_valid()) {
		if (needs_instance) {
			p_instance->mesh_instance = RSG::mesh_storage->mesh_instance_create(p_instance->base);

		} else {
			RSG::mesh_storage->mesh_instance_free(p_instance->mesh_instance);
			p_instance->mesh_instance = RID();
		}

		InstanceGeometryData *geom = static_cast<InstanceGeometryData *>(p_instance->base_data);
		geom->geometry_instance->set_mesh_instance(p_instance->mesh_instance);

		if (p_instance->scenario && p_instance->array_index >= 0) {
			InstanceData &idata = p_instance->scenario->instance_data[p_instance->array_index];
			if (p_instance->mesh_instance.is_valid()) {
				idata.flags |= InstanceData::FLAG_USES_MESH_INSTANCE;
			} else {
				idata.flags &= ~InstanceData::FLAG_USES_MESH_INSTANCE;
			}
		}
	}

	if (p_instance->mesh_instance.is_valid()) {
		RSG::mesh_storage->mesh_instance_set_skeleton(p_instance->mesh_instance, p_instance->skeleton);
	}
}

void RendererSceneCull::instance_set_base(RID p_instance, RID p_base) {
	Instance *instance = instance_owner.get_or_null(p_instance);
	ERR_FAIL_NULL(instance);

	Scenario *scenario = instance->scenario;

	if (instance->base_type != RSE::INSTANCE_NONE) {
		//free anything related to that base

		if (scenario && instance->indexer_id.is_valid()) {
			_unpair_instance(instance);
		}

		if (instance->mesh_instance.is_valid()) {
			RSG::mesh_storage->mesh_instance_free(instance->mesh_instance);
			instance->mesh_instance = RID();
			// no need to set instance data flag here, as it was freed above
		}

		switch (instance->base_type) {
			case RSE::INSTANCE_MESH:
			case RSE::INSTANCE_MULTIMESH:
			case RSE::INSTANCE_PARTICLES: {
				InstanceGeometryData *geom = static_cast<InstanceGeometryData *>(instance->base_data);
				scene_render->geometry_instance_free(geom->geometry_instance);
			} break;
			case RSE::INSTANCE_LIGHT: {
				InstanceLightData *light = static_cast<InstanceLightData *>(instance->base_data);

				if (scenario && instance->visible && RSG::light_storage->light_get_type(instance->base) != RSE::LIGHT_DIRECTIONAL && light->bake_mode == RSE::LIGHT_BAKE_DYNAMIC) {
					scenario->dynamic_lights.erase(light->instance);
				}

#ifdef DEBUG_ENABLED
				if (light->geometries.size()) {
					ERR_PRINT("BUG, indexing did not unpair geometries from light.");
				}
#endif
				if (scenario && light->D) {
					scenario->directional_lights.erase(light->D);
					light->D = nullptr;
				}
				RSG::light_storage->light_instance_free(light->instance);
			} break;
			case RSE::INSTANCE_PARTICLES_COLLISION: {
				InstanceParticlesCollisionData *collision = static_cast<InstanceParticlesCollisionData *>(instance->base_data);
				RSG::utilities->free(collision->instance);
			} break;
			case RSE::INSTANCE_FOG_VOLUME: {
				InstanceFogVolumeData *volume = static_cast<InstanceFogVolumeData *>(instance->base_data);
				scene_render->free(volume->instance);
			} break;
			case RSE::INSTANCE_VISIBLITY_NOTIFIER: {
				//none
			} break;
			case RSE::INSTANCE_REFLECTION_PROBE: {
				InstanceReflectionProbeData *reflection_probe = static_cast<InstanceReflectionProbeData *>(instance->base_data);
				RSG::light_storage->reflection_probe_instance_free(reflection_probe->instance);
				if (reflection_probe->update_list.in_list()) {
					reflection_probe_render_list.remove(&reflection_probe->update_list);
				}
			} break;
			case RSE::INSTANCE_DECAL: {
				InstanceDecalData *decal = static_cast<InstanceDecalData *>(instance->base_data);
				RSG::texture_storage->decal_instance_free(decal->instance);

			} break;
			case RSE::INSTANCE_LIGHTMAP: {
				InstanceLightmapData *lightmap_data = static_cast<InstanceLightmapData *>(instance->base_data);
				//erase dependencies, since no longer a lightmap
				while (lightmap_data->users.begin()) {
					instance_geometry_set_lightmap((*lightmap_data->users.begin())->self, RID(), Rect2(), 0);
				}
				RSG::light_storage->lightmap_instance_free(lightmap_data->instance);
			} break;
			case RSE::INSTANCE_VOXEL_GI: {
				InstanceVoxelGIData *voxel_gi = static_cast<InstanceVoxelGIData *>(instance->base_data);
#ifdef DEBUG_ENABLED
				if (voxel_gi->geometries.size()) {
					ERR_PRINT("BUG, indexing did not unpair geometries from VoxelGI.");
				}
#endif
#ifdef DEBUG_ENABLED
				if (voxel_gi->lights.size()) {
					ERR_PRINT("BUG, indexing did not unpair lights from VoxelGI.");
				}
#endif
				if (voxel_gi->update_element.in_list()) {
					voxel_gi_update_list.remove(&voxel_gi->update_element);
				}

				scene_render->free(voxel_gi->probe_instance);

			} break;
			case RSE::INSTANCE_OCCLUDER: {
				if (scenario && instance->visible) {
					RendererSceneOcclusionCull::get_singleton()->scenario_remove_instance(instance->scenario->self, p_instance);
				}
			} break;
			default: {
			}
		}

		if (instance->base_data) {
			memdelete(instance->base_data);
			instance->base_data = nullptr;
		}

		if (instance->base_type == RSE::INSTANCE_MULTIMESH) {
			HashMap<RID, HashSet<Instance *>>::Iterator drawn = multimesh_instances.find(instance->base);
			if (drawn) {
				drawn->value.erase(instance);
				if (drawn->value.is_empty()) {
					multimesh_instances.remove(drawn);
				}
			}
		}

		instance->materials.clear();
	}

	instance->base_type = RSE::INSTANCE_NONE;
	instance->base = RID();

	if (p_base.is_valid()) {
		instance->base_type = RSG::utilities->get_base_type(p_base);

		// fix up a specific malfunctioning case before the switch, so it can be handled
		if (instance->base_type == RSE::INSTANCE_NONE && RendererSceneOcclusionCull::get_singleton()->is_occluder(p_base)) {
			instance->base_type = RSE::INSTANCE_OCCLUDER;
		}

		switch (instance->base_type) {
			case RSE::INSTANCE_NONE: {
				ERR_PRINT_ONCE("unimplemented base type encountered in renderer scene cull");
				return;
			}
			case RSE::INSTANCE_LIGHT: {
				InstanceLightData *light = memnew(InstanceLightData);

				if (scenario && RSG::light_storage->light_get_type(p_base) == RSE::LIGHT_DIRECTIONAL) {
					light->D = scenario->directional_lights.push_back(instance);
				}

				light->instance = RSG::light_storage->light_instance_create(p_base);

				instance->base_data = light;
			} break;
			case RSE::INSTANCE_MESH:
			case RSE::INSTANCE_MULTIMESH:
			case RSE::INSTANCE_PARTICLES: {
				InstanceGeometryData *geom = memnew(InstanceGeometryData);
				instance->base_data = geom;
				geom->geometry_instance = scene_render->geometry_instance_create(p_base);

				ERR_FAIL_NULL(geom->geometry_instance);

				geom->geometry_instance->set_scenario(scenario ? scenario->self : RID());
				geom->geometry_instance->set_skeleton(instance->skeleton);
				geom->geometry_instance->set_material_override(instance->material_override);
				geom->geometry_instance->set_material_overlay(instance->material_overlay);
				geom->geometry_instance->set_color_material(instance->color_material, instance->pick_material);
				geom->geometry_instance->set_surface_materials(instance->materials);
				geom->geometry_instance->set_transform(instance->transform, instance->aabb, instance->transformed_aabb);
				geom->geometry_instance->set_layer_mask(instance->layer_mask);
				geom->geometry_instance->set_pivot_data(instance->sorting_offset, instance->use_aabb_center);
				geom->geometry_instance->set_lod_bias(instance->lod_bias);
				geom->geometry_instance->set_lod_record_scale(instance->lod_record_scale);
				geom->geometry_instance->set_motion_bound(instance->vertex_motion_bound);
				geom->geometry_instance->set_ignore_culling(instance->ignore_all_culling);
				geom->geometry_instance->set_transparency(instance->transparency);
				geom->geometry_instance->set_use_baked_light(instance->baked_light);
				geom->geometry_instance->set_use_dynamic_gi(instance->dynamic_gi);
				geom->geometry_instance->set_use_lightmap(RID(), instance->lightmap_uv_scale, instance->lightmap_slice_index);
				geom->geometry_instance->set_instance_shader_uniforms_offset(instance->instance_uniforms.location());
				_geometry_instance_set_shadow_casting(geom->geometry_instance, instance);
				geom->geometry_instance->set_rt_blas_update(instance->rt_blas_update);
				geom->geometry_instance->set_rt_travel(instance->rt_travel);
				geom->geometry_instance->set_rt_rest_variant_set(instance->rt_rest_variant_set);
				geom->geometry_instance->set_rt_rest_variant_source(instance->rt_rest_variant_source);
				geom->geometry_instance->set_assembly_part(instance->assembly_part);
				geom->geometry_instance->set_assembly_single_owner(instance->assembly_single_owner);
				geom->geometry_instance->set_assembly_owner_mesh(instance->assembly_owner_mesh);
				geom->geometry_instance->set_ray_only(instance->ray_only);
				geom->geometry_instance->set_assembly_group(instance->assembly_group);
				if (instance->lightmap_sh.size() == 9) {
					geom->geometry_instance->set_lightmap_capture(instance->lightmap_sh.ptr());
				}

				for (Instance *E : instance->visibility_dependencies) {
					Instance *dep_instance = E;
					if (dep_instance->array_index == -1) {
						continue; // not indexed (hidden, out of a world, or its own update pending): linked when it is
					}
					ERR_CONTINUE(dep_instance->scenario->instance_data[dep_instance->array_index].parent_array_index != -1);
					dep_instance->scenario->instance_data[dep_instance->array_index].parent_array_index = instance->array_index;
				}
			} break;
			case RSE::INSTANCE_PARTICLES_COLLISION: {
				InstanceParticlesCollisionData *collision = memnew(InstanceParticlesCollisionData);
				collision->instance = RSG::particles_storage->particles_collision_instance_create(p_base);
				RSG::particles_storage->particles_collision_instance_set_active(collision->instance, instance->visible);
				instance->base_data = collision;
			} break;
			case RSE::INSTANCE_FOG_VOLUME: {
				InstanceFogVolumeData *volume = memnew(InstanceFogVolumeData);
				volume->instance = scene_render->fog_volume_instance_create(p_base);
				scene_render->fog_volume_instance_set_active(volume->instance, instance->visible);
				instance->base_data = volume;
			} break;
			case RSE::INSTANCE_VISIBLITY_NOTIFIER: {
				InstanceVisibilityNotifierData *vnd = memnew(InstanceVisibilityNotifierData);
				vnd->base = p_base;
				instance->base_data = vnd;
			} break;
			case RSE::INSTANCE_REFLECTION_PROBE: {
				InstanceReflectionProbeData *reflection_probe = memnew(InstanceReflectionProbeData);
				reflection_probe->owner = instance;
				instance->base_data = reflection_probe;

				reflection_probe->instance = RSG::light_storage->reflection_probe_instance_create(p_base);
			} break;
			case RSE::INSTANCE_DECAL: {
				InstanceDecalData *decal = memnew(InstanceDecalData);
				decal->owner = instance;
				instance->base_data = decal;

				decal->instance = RSG::texture_storage->decal_instance_create(p_base);
				RSG::texture_storage->decal_instance_set_sorting_offset(decal->instance, instance->sorting_offset);
			} break;
			case RSE::INSTANCE_LIGHTMAP: {
				InstanceLightmapData *lightmap_data = memnew(InstanceLightmapData);
				instance->base_data = lightmap_data;
				lightmap_data->instance = RSG::light_storage->lightmap_instance_create(p_base);
			} break;
			case RSE::INSTANCE_VOXEL_GI: {
				InstanceVoxelGIData *voxel_gi = memnew(InstanceVoxelGIData);
				instance->base_data = voxel_gi;
				voxel_gi->owner = instance;

				if (scenario && !voxel_gi->update_element.in_list()) {
					voxel_gi_update_list.add(&voxel_gi->update_element);
				}

				voxel_gi->probe_instance = scene_render->voxel_gi_instance_create(p_base);

			} break;
			case RSE::INSTANCE_OCCLUDER: {
				if (scenario) {
					RendererSceneOcclusionCull::get_singleton()->scenario_set_instance(scenario->self, p_instance, p_base, instance->transform, instance->visible);
				}
			} break;
			default: {
			}
		}

		instance->base = p_base;

		if (instance->base_type == RSE::INSTANCE_MESH) {
			_instance_update_mesh_instance(instance);
		}
		if (instance->base_type == RSE::INSTANCE_MULTIMESH) {
			multimesh_instances[p_base].insert(instance);
		}

		//forcefully update the dependency now, so if for some reason it gets removed, we can immediately clear it
		RSG::utilities->base_update_dependency(p_base, &instance->dependency_tracker);
	}

	_instance_update_parts(instance);
	_instance_queue_update(instance, true, true);
}

/* MESH PARTS */

// A mesh's parts (plant assemblies, docs/ideas/plant-assemblies.md): MultiMeshes in mesh space that every instance of the
// mesh draws with its own state. Each part is an internal instance: of the part MultiMesh for a single instance of the
// mesh (a part MultiMesh set rt_merged is one BLAS shared by every instance of the mesh), or of the owner's MultiMesh
// with the part set on it (RenderGeometryInstance::set_assembly_part()) for a MultiMesh of the mesh, where each record
// draws every part record (one draw per part, GPU-culled by record). Shaders read the owner's frame and custom data as
// ASSEMBLY_MATRIX and ASSEMBLY_CUSTOM: a part's MODEL_MATRIX includes its part record's transform.
void RendererSceneCull::_instance_update_parts(Instance *p_instance) {
	for (const RID &part : p_instance->part_instances) {
		free(part);
	}
	p_instance->part_instances.clear();
	p_instance->parts_mesh = RID();
	if (p_instance->assembly_part.is_valid() || p_instance->assembly_single_owner || p_instance->crowd_cards == Instance::CROWD_CARDS_CARD) {
		return; // A part has no parts of its own.
	}
	_instance_set_assembly_group(p_instance, 0);
	const bool had_cards = p_instance->crowd_cards != Instance::CROWD_CARDS_NONE;
	p_instance->crowd_cards = Instance::CROWD_CARDS_NONE;
	p_instance->crowd_cards_distance = Instance::CROWD_CARDS_NEVER;
	p_instance->crowd_cards_margin = 0.0f;
	const CrowdImpostor *impostor = p_instance->base_type == RSE::INSTANCE_MULTIMESH ? crowd_impostors.getptr(p_instance->base) : nullptr;
	// A material of its own isn't what the cards show.
	if (impostor && !p_instance->material_override.is_valid()) {
		p_instance->crowd_cards = Instance::CROWD_CARDS_MESH;
		const RID part = instance_allocate();
		instance_initialize(part);
		instance_owner.get_or_null(part)->crowd_cards = Instance::CROWD_CARDS_CARD;
		_instance_part_follow(p_instance, part, impostor->cards);
		_update_instance_visibility_dependencies(p_instance);
		return;
	}
	if (had_cards) {
		_update_instance_visibility_dependencies(p_instance);
	}
	RID mesh;
	if (p_instance->base_type == RSE::INSTANCE_MESH) {
		mesh = p_instance->base;
	} else if (p_instance->base_type == RSE::INSTANCE_MULTIMESH && scene_render->geometry_instance_supports_assembly_parts()) {
		mesh = RSG::mesh_storage->multimesh_get_mesh(p_instance->base);
	}
	p_instance->parts_mesh = mesh;
	const Vector<RID> *parts = mesh.is_valid() ? mesh_parts.getptr(mesh) : nullptr;
	if (!parts) {
		return;
	}
	const bool under_records = p_instance->base_type == RSE::INSTANCE_MULTIMESH;
	const uint32_t group = MAX(uint32_t(p_instance->self.get_id()), 1u);
	_instance_set_assembly_group(p_instance, group);
	// The parts' cards and far planes (mesh_set_parts_ray_cards(), mesh_set_parts_ray_planes()) are more parts, drawn
	// by the path tracer only: under records it picks planes or parts per record, for a single instance per instance
	// (a placed tree under HLOD3D, say). Cards come under records only.
	Vector<RID> drawn = *parts;
	const int drawn_parts = drawn.size();
	// Only where the renderer keeps ray-only parts out of raster (the one that path traces).
	const bool ray_parts = scene_render->geometry_instance_supports_ray_only();
	const RID *cards = ray_parts && under_records ? mesh_ray_cards.getptr(mesh) : nullptr;
	if (cards) {
		drawn.push_back(*cards);
	}
	const RID *planes = ray_parts ? mesh_ray_planes.getptr(mesh) : nullptr;
	if (planes) {
		drawn.push_back(*planes);
	}
	for (int i = 0; i < drawn.size(); i++) {
		const RID mm = drawn[i];
		if (RSG::utilities->get_base_type(mm) != RSE::INSTANCE_MULTIMESH) {
			continue;
		}
		const RID part = instance_allocate();
		instance_initialize(part);
		Instance *part_instance = instance_owner.get_or_null(part);
		// Before the base: the geometry instance takes them when created.
		part_instance->assembly_part = under_records ? mm : RID();
		part_instance->assembly_single_owner = !under_records;
		part_instance->assembly_owner_mesh = under_records ? RID() : mesh;
		part_instance->ray_only = i >= drawn_parts;
		part_instance->assembly_group = group;
		_instance_part_follow(p_instance, part, under_records ? p_instance->base : mm);
	}
}

// Gives a part of an instance its base and everything it takes from the instance, which keeps it in step from then on.
void RendererSceneCull::_instance_part_follow(Instance *p_instance, RID p_part, RID p_base) {
	instance_set_base(p_part, p_base);
	instance_set_layer_mask(p_part, p_instance->layer_mask);
	instance_set_pivot_data(p_part, p_instance->sorting_offset, p_instance->use_aabb_center);
	instance_geometry_set_transparency(p_part, p_instance->transparency);
	instance_set_transform(p_part, p_instance->transform);
	for (const KeyValue<StringName, Variant> &kv : p_instance->part_shader_parameters) {
		instance_geometry_set_shader_parameter(p_part, kv.key, kv.value);
	}
	instance_set_visible(p_part, p_instance->visible);
	instance_set_extra_visibility_margin(p_part, p_instance->extra_margin);
	instance_set_ignore_culling(p_part, p_instance->ignore_all_culling);
	instance_geometry_set_flag(p_part, RSE::INSTANCE_FLAG_IGNORE_OCCLUSION_CULLING, p_instance->ignore_occlusion_culling);
	instance_geometry_set_cast_shadows_setting(p_part, p_instance->cast_shadows);
	instance_geometry_set_shadow_renderers(p_part, p_instance->shadow_renderers);
	instance_geometry_set_visibility_range(p_part, p_instance->visibility_range_begin, p_instance->visibility_range_end, p_instance->visibility_range_begin_margin, p_instance->visibility_range_end_margin, p_instance->visibility_range_fade_mode);
	if (p_instance->visibility_parent) {
		instance_set_visibility_parent(p_part, p_instance->visibility_parent->self);
	}
	instance_geometry_set_lod_bias(p_part, p_instance->lod_bias);
	instance_geometry_set_lod_record_scale(p_part, p_instance->lod_record_scale);
	if (p_instance->transmittance_shadow_density > 0.0f) {
		instance_geometry_set_transmittance_shadow_density(p_part, p_instance->transmittance_shadow_density);
	}
	instance_attach_object_instance_id(p_part, p_instance->object_id);
	if (p_instance->vertex_motion_bound >= 0.0f) {
		instance_geometry_set_motion_bound(p_part, p_instance->vertex_motion_bound);
	}
	instance_set_scenario(p_part, p_instance->scenario ? p_instance->scenario->self : RID());
	p_instance->part_instances.push_back(p_part);
}

void RendererSceneCull::_instance_set_assembly_group(Instance *p_instance, uint32_t p_group) {
	p_instance->assembly_group = p_group;
	if ((1 << p_instance->base_type) & RSE::INSTANCE_GEOMETRY_MASK && p_instance->base_data) {
		InstanceGeometryData *geom = static_cast<InstanceGeometryData *>(p_instance->base_data);
		if (geom->geometry_instance) {
			geom->geometry_instance->set_assembly_group(p_group);
		}
	}
}

void RendererSceneCull::mesh_set_parts(RID p_mesh, const TypedArray<RID> &p_multimeshes) {
	Vector<RID> parts;
	Vector<RID> bounds;
	for (int i = 0; i < p_multimeshes.size(); i++) {
		const RID mm = p_multimeshes[i];
		parts.push_back(mm);
		if (RSG::utilities->get_base_type(mm) == RSE::INSTANCE_MULTIMESH) {
			bounds.push_back(mm);
		}
	}
	if (parts.is_empty()) {
		mesh_parts.erase(p_mesh);
	} else {
		mesh_parts[p_mesh] = parts;
	}
	// The mesh's bounds hold its parts, so a MultiMesh of it culls (and its parts with it) by the whole plant.
	RSG::mesh_storage->mesh_set_parts_bounds(p_mesh, bounds);
	_mesh_parts_changed(p_mesh);
}

// Crowd cards (docs/ideas/crowd-impostors.md): a crowd's far figures are records of a second MultiMesh, drawn by an
// internal instance beside each instance of the crowd. Every figure is in one or the other by its own distance, as any
// MultiMesh with a visibility range picks its records.
void RendererSceneCull::multimesh_set_impostor(RID p_multimesh, RID p_cards, const PackedInt32Array &p_clip_poses, float p_pixels, float p_height, bool p_fade) {
	const bool valid = p_cards.is_valid() && p_pixels != 0.0f && p_height > 0.0f;
	if (!valid && !crowd_impostors.has(p_multimesh)) {
		return;
	}
	const RID before = valid && crowd_impostors.has(p_multimesh) ? crowd_impostors[p_multimesh].cards : RID();
	RSG::mesh_storage->multimesh_set_animation_cards(p_multimesh, valid ? p_cards : RID(), p_clip_poses);
	if (valid) {
		CrowdImpostor &impostor = crowd_impostors[p_multimesh];
		impostor.cards = p_cards;
		impostor.pixels = p_pixels;
		impostor.height = p_height;
		impostor.fade = p_fade;
	} else {
		crowd_impostors.erase(p_multimesh);
	}
	if (valid && before == p_cards) {
		return; // The next _update_crowd_cards() moves the switch.
	}
	if (const HashSet<Instance *> *drawn = multimesh_instances.getptr(p_multimesh)) {
		LocalVector<Instance *> instances; // Their parts come and go among the MultiMeshes' instances.
		for (Instance *instance : *drawn) {
			instances.push_back(instance);
		}
		for (Instance *instance : instances) {
			_instance_update_parts(instance);
		}
	}
}

float RendererSceneCull::multimesh_get_impostor_distance(RID p_multimesh) const {
	const CrowdImpostor *impostor = crowd_impostors.getptr(p_multimesh);
	return impostor ? impostor->distance : -1.0f;
}

void RendererSceneCull::multimesh_impostor_free(RID p_multimesh) {
	crowd_impostors.erase(p_multimesh);
}

// Whether this renderer draws a crowd's figures each in its own form.
bool RendererSceneCull::_crowd_cards_used() const {
	return scene_render->lists_crowd_cards() || (scene_render->supports_multimesh_record_ranges() && GLOBAL_GET_CACHED(bool, "rendering/gpu_driven/multimesh_visibility_range"));
}

// Where each crowd's figures become cards this frame: as far off as a metre of the largest of them covers the asked-for
// pixels, in the view that shows them largest.
void RendererSceneCull::_update_crowd_cards() {
	if (crowd_impostors.is_empty()) {
		return;
	}
	const bool used = _crowd_cards_used();
	const float project_pixels = GLOBAL_GET_CACHED(float, "rendering/mesh_lod/lod_change/crowd_impostor_pixels");
	LocalVector<RendererViewport::View3D> viewports;
	RSG::viewport->get_3d_views(viewports);
	for (KeyValue<RID, CrowdImpostor> &E : crowd_impostors) {
		E.value.distance = -1.0f;
		const HashSet<Instance *> *drawn = multimesh_instances.getptr(E.key);
		if (!drawn) {
			continue;
		}
		// Cards that the crowd refused, or that were freed, draw nothing: its figures stay meshes.
		const bool taken = E.value.cards == RSG::mesh_storage->multimesh_get_animation_cards(E.key);
		const int figures = taken ? RSG::mesh_storage->multimesh_get_instance_count(E.value.cards) : 0; // A record a figure.
		// Fewer are drawn whole (_visibility_record_slack()), where one distance would have to do for all.
		const float figure_pixels = E.value.pixels < 0.0f ? project_pixels : E.value.pixels;
		const bool enough = used && figures >= 64 && figure_pixels > 0.0f;
		const float scale = RSG::mesh_storage->multimesh_get_animation_scale(E.key);
		for (Instance *instance : *drawn) {
			if (instance->crowd_cards != Instance::CROWD_CARDS_MESH || instance->part_instances.is_empty()) {
				continue;
			}
			float distance = -1.0f;
			for (const RendererViewport::View3D &viewport : viewports) {
				const Camera *camera = enough ? camera_owner.get_or_null(viewport.camera) : nullptr;
				if (camera == nullptr || instance->scenario == nullptr || viewport.scenario != instance->scenario->self || viewport.size.height <= 0) {
					continue;
				}
				const float pixels = Math::abs(_get_camera_projection(camera, viewport.size).columns[1][1]) * viewport.size.height * 0.5f; // A metre's, a metre off.
				const Basis &basis = instance->transform.basis;
				const float largest = scale * Math::sqrt(MAX(basis.get_column(0).length_squared(), MAX(basis.get_column(1).length_squared(), basis.get_column(2).length_squared())));
				const float metre = largest * pixels * instance->lod_bias * E.value.height / figure_pixels;
				if (camera->type == Camera::ORTHOGONAL) {
					distance = metre < 1.0f ? MAX(distance, 1e-3f) : float(Instance::CROWD_CARDS_NEVER);
				} else {
					distance = MAX(distance, MAX(metre, 1e-3f)); // 0 would be no range at all.
				}
			}
			E.value.distance = MAX(E.value.distance, distance < Instance::CROWD_CARDS_NEVER ? distance : -1.0f);
			distance = distance < 0.0f ? float(Instance::CROWD_CARDS_NEVER) : distance;
			// A twentieth of the way each side: a figure walks it in a second or two.
			const float margin = E.value.fade && distance < Instance::CROWD_CARDS_NEVER ? distance * 0.05f : 0.0f;
			if (Math::abs(distance - instance->crowd_cards_distance) <= 0.005f * instance->crowd_cards_distance && (margin > 0.0f) == (instance->crowd_cards_margin > 0.0f)) {
				continue; // A slow zoom moves it in steps.
			}
			Instance *both[2] = { instance, instance_owner.get_or_null(instance->part_instances[0]) };
			for (Instance *one : both) {
				one->crowd_cards_distance = distance;
				one->crowd_cards_margin = margin;
				_update_instance_visibility_dependencies(one);
				if (one->scenario && one->visibility_index != -1) {
					_set_visibility_ranges(one, one->scenario->instance_visibility[one->visibility_index]);
				}
				one->version++; // Kept shadows hold its records as they were picked.
			}
		}
	}
}

// The range an instance is drawn in, by its own and, for a crowd with cards, by where its figures change.
void RendererSceneCull::_set_visibility_ranges(const Instance *p_instance, InstanceVisibilityData &r_data) {
	r_data.range_begin = p_instance->visibility_range_begin;
	r_data.range_end = p_instance->visibility_range_end;
	r_data.range_begin_margin = p_instance->visibility_range_begin_margin;
	r_data.range_end_margin = p_instance->visibility_range_end_margin;
	r_data.fade_mode = p_instance->visibility_range_fade_mode;
	r_data.crowd_cards = p_instance->crowd_cards;
	r_data.own_begin = r_data.range_begin;
	r_data.own_end = r_data.range_end;
	if (p_instance->crowd_cards == Instance::CROWD_CARDS_NONE) {
		return;
	}
	if (r_data.fade_mode != RSE::VISIBILITY_RANGE_FADE_SELF) {
		r_data.range_begin_margin = 0.0f; // Hysteresis, or its dependents' fade: neither is a figure's.
		r_data.range_end_margin = 0.0f;
	}
	r_data.fade_mode = RSE::VISIBILITY_RANGE_FADE_SELF;
	const float distance = p_instance->crowd_cards_distance;
	if (p_instance->crowd_cards == Instance::CROWD_CARDS_MESH) {
		if (r_data.range_end <= 0.0f || distance < r_data.range_end) {
			r_data.range_end = distance;
			r_data.range_end_margin = p_instance->crowd_cards_margin;
		}
	} else if (distance > r_data.range_begin) {
		// A mesh's figure is measured from where its first bone puts it, a card from its place: a hand's breadth both draw
		// rather than one neither does.
		r_data.range_begin = MAX(distance - 0.25f, 1e-3f);
		r_data.range_begin_margin = p_instance->crowd_cards_margin;
	}
}

void RendererSceneCull::mesh_set_parts_thinning(RID p_mesh, float p_keep_per_level) {
	RSG::mesh_storage->mesh_set_parts_thinning(p_mesh, p_keep_per_level);
	if (mesh_parts.has(p_mesh)) {
		_mesh_parts_changed(p_mesh);
	}
}

void RendererSceneCull::mesh_set_part_thinning_error(RID p_mesh, float p_error) {
	RSG::mesh_storage->mesh_set_part_thinning_error(p_mesh, p_error);
}

void RendererSceneCull::mesh_set_parts_ray_planes(RID p_mesh, RID p_planes, float p_error) {
	const bool valid = p_planes.is_valid() && p_error > 0.0f && RSG::utilities->get_base_type(p_planes) == RSE::INSTANCE_MULTIMESH;
	if (valid) {
		mesh_ray_planes[p_mesh] = p_planes;
	} else {
		mesh_ray_planes.erase(p_mesh);
	}
	RSG::mesh_storage->mesh_set_parts_ray_planes(p_mesh, valid ? p_planes : RID(), valid ? p_error : 0.0f);
	if (mesh_parts.has(p_mesh)) {
		_mesh_parts_changed(p_mesh);
	}
}

void RendererSceneCull::mesh_set_parts_ray_cards(RID p_mesh, RID p_cards, float p_error) {
	const bool valid = p_cards.is_valid() && p_error > 0.0f && RSG::utilities->get_base_type(p_cards) == RSE::INSTANCE_MULTIMESH;
	if (valid) {
		mesh_ray_cards[p_mesh] = p_cards;
	} else {
		mesh_ray_cards.erase(p_mesh);
	}
	RSG::mesh_storage->mesh_set_parts_ray_cards(p_mesh, valid ? p_cards : RID(), valid ? p_error : 0.0f);
	if (mesh_parts.has(p_mesh)) {
		_mesh_parts_changed(p_mesh);
	}
}

void RendererSceneCull::_mesh_parts_changed(RID p_mesh) {
	// Instances already drawing the mesh take the new parts.
	const LocalVector<RID> owned = instance_owner.get_owned_list();
	for (const RID &rid : owned) {
		Instance *instance = instance_owner.get_or_null(rid);
		if (instance && instance->parts_mesh == p_mesh) {
			_instance_update_parts(instance);
		} else if (instance && instance->base_type == RSE::INSTANCE_MESH && instance->base == p_mesh) {
			_instance_update_parts(instance);
		} else if (instance && instance->base_type == RSE::INSTANCE_MULTIMESH && !instance->assembly_part.is_valid() && !instance->assembly_single_owner && RSG::mesh_storage->multimesh_get_mesh(instance->base) == p_mesh) {
			_instance_update_parts(instance);
		}
	}
}

TypedArray<RID> RendererSceneCull::mesh_get_parts(RID p_mesh) const {
	TypedArray<RID> out;
	const Vector<RID> *parts = mesh_parts.getptr(p_mesh);
	if (parts) {
		for (const RID &mm : *parts) {
			out.push_back(mm);
		}
	}
	return out;
}

void RendererSceneCull::mesh_parts_free(RID p_mesh) {
	mesh_parts.erase(p_mesh);
	mesh_ray_planes.erase(p_mesh);
	mesh_ray_cards.erase(p_mesh);
}

void RendererSceneCull::instance_set_scenario(RID p_instance, RID p_scenario) {
	Instance *instance = instance_owner.get_or_null(p_instance);
	ERR_FAIL_NULL(instance);
	for (const RID &part : instance->part_instances) { // Mesh parts follow their instance (mesh_set_parts).
		instance_set_scenario(part, p_scenario);
	}
	instance->placed_frame = Engine::get_singleton()->get_frames_drawn();

	if (instance->scenario) {
		instance->scenario->instances.remove(&instance->scenario_item);

		if (instance->indexer_id.is_valid()) {
			_unpair_instance(instance);
		}

		switch (instance->base_type) {
			case RSE::INSTANCE_LIGHT: {
				InstanceLightData *light = static_cast<InstanceLightData *>(instance->base_data);
				if (instance->visible && RSG::light_storage->light_get_type(instance->base) != RSE::LIGHT_DIRECTIONAL && light->bake_mode == RSE::LIGHT_BAKE_DYNAMIC) {
					instance->scenario->dynamic_lights.erase(light->instance);
				}

#ifdef DEBUG_ENABLED
				if (light->geometries.size()) {
					ERR_PRINT("BUG, indexing did not unpair geometries from light.");
				}
#endif
				if (light->D) {
					instance->scenario->directional_lights.erase(light->D);
					light->D = nullptr;
				}
			} break;
			case RSE::INSTANCE_REFLECTION_PROBE: {
				InstanceReflectionProbeData *reflection_probe = static_cast<InstanceReflectionProbeData *>(instance->base_data);
				RSG::light_storage->reflection_probe_release_atlas_index(reflection_probe->instance);

			} break;
			case RSE::INSTANCE_PARTICLES_COLLISION: {
				heightfield_particle_colliders_update_list.erase(instance);
			} break;
			case RSE::INSTANCE_VOXEL_GI: {
				InstanceVoxelGIData *voxel_gi = static_cast<InstanceVoxelGIData *>(instance->base_data);

#ifdef DEBUG_ENABLED
				if (voxel_gi->geometries.size()) {
					ERR_PRINT("BUG, indexing did not unpair geometries from VoxelGI.");
				}
#endif
#ifdef DEBUG_ENABLED
				if (voxel_gi->lights.size()) {
					ERR_PRINT("BUG, indexing did not unpair lights from VoxelGI.");
				}
#endif

				if (voxel_gi->update_element.in_list()) {
					voxel_gi_update_list.remove(&voxel_gi->update_element);
				}
			} break;
			case RSE::INSTANCE_OCCLUDER: {
				if (instance->visible) {
					RendererSceneOcclusionCull::get_singleton()->scenario_remove_instance(instance->scenario->self, p_instance);
				}
			} break;
			default: {
			}
		}

		instance->scenario = nullptr;
	}

	if (((1 << instance->base_type) & RSE::INSTANCE_GEOMETRY_MASK) && instance->base_data) {
		RenderGeometryInstance *geometry_instance = static_cast<InstanceGeometryData *>(instance->base_data)->geometry_instance;
		if (geometry_instance) {
			geometry_instance->set_scenario(p_scenario);
		}
	}

	if (p_scenario.is_valid()) {
		Scenario *scenario = scenario_owner.get_or_null(p_scenario);
		ERR_FAIL_NULL(scenario);

		instance->scenario = scenario;

		scenario->instances.add(&instance->scenario_item);

		switch (instance->base_type) {
			case RSE::INSTANCE_LIGHT: {
				InstanceLightData *light = static_cast<InstanceLightData *>(instance->base_data);

				if (RSG::light_storage->light_get_type(instance->base) == RSE::LIGHT_DIRECTIONAL) {
					light->D = scenario->directional_lights.push_back(instance);
				}
			} break;
			case RSE::INSTANCE_VOXEL_GI: {
				InstanceVoxelGIData *voxel_gi = static_cast<InstanceVoxelGIData *>(instance->base_data);
				if (!voxel_gi->update_element.in_list()) {
					voxel_gi_update_list.add(&voxel_gi->update_element);
				}
			} break;
			case RSE::INSTANCE_OCCLUDER: {
				RendererSceneOcclusionCull::get_singleton()->scenario_set_instance(scenario->self, p_instance, instance->base, instance->transform, instance->visible);
			} break;
			default: {
			}
		}

		_instance_queue_update(instance, true, true);
	}
}

void RendererSceneCull::instance_set_layer_mask(RID p_instance, uint32_t p_mask) {
	Instance *instance = instance_owner.get_or_null(p_instance);
	ERR_FAIL_NULL(instance);
	for (const RID &part : instance->part_instances) { // Mesh parts follow their instance (mesh_set_parts).
		instance_set_layer_mask(part, p_mask);
	}

	if (instance->layer_mask == p_mask) {
		return;
	}

	// Needs to happen before layer mask changes so we can avoid attempting to unpair something that was never paired:
	// lights and decals pair by layer whatever the renderer uses pairs for. Kept pairs stayed with the old layers', and a
	// light freed later was still listed by the geometry it had been paired with. Unpairing and pairing again redraw the
	// shadows it leaves and joins.
	if ((1 << instance->base_type) & RSE::INSTANCE_GEOMETRY_MASK) {
		_unpair_instance(instance);
		singleton->_instance_queue_update(instance, false, false);
	}

	instance->layer_mask = p_mask;
	if (instance->scenario && instance->array_index >= 0) {
		instance->scenario->instance_data[instance->array_index].layer_mask = p_mask;
	}

	if ((1 << instance->base_type) & RSE::INSTANCE_GEOMETRY_MASK && instance->base_data) {
		InstanceGeometryData *geom = static_cast<InstanceGeometryData *>(instance->base_data);
		ERR_FAIL_NULL(geom->geometry_instance);
		geom->geometry_instance->set_layer_mask(p_mask);
	}
}

void RendererSceneCull::instance_set_pivot_data(RID p_instance, float p_sorting_offset, bool p_use_aabb_center) {
	Instance *instance = instance_owner.get_or_null(p_instance);
	ERR_FAIL_NULL(instance);
	for (const RID &part : instance->part_instances) { // Mesh parts follow their instance (mesh_set_parts).
		instance_set_pivot_data(part, p_sorting_offset, p_use_aabb_center);
	}

	instance->sorting_offset = p_sorting_offset;
	instance->use_aabb_center = p_use_aabb_center;

	if ((1 << instance->base_type) & RSE::INSTANCE_GEOMETRY_MASK && instance->base_data) {
		InstanceGeometryData *geom = static_cast<InstanceGeometryData *>(instance->base_data);
		ERR_FAIL_NULL(geom->geometry_instance);
		geom->geometry_instance->set_pivot_data(p_sorting_offset, p_use_aabb_center);
	} else if (instance->base_type == RSE::INSTANCE_DECAL && instance->base_data) {
		InstanceDecalData *decal = static_cast<InstanceDecalData *>(instance->base_data);
		RSG::texture_storage->decal_instance_set_sorting_offset(decal->instance, instance->sorting_offset);
	}
}

void RendererSceneCull::instance_geometry_set_transparency(RID p_instance, float p_transparency) {
	Instance *instance = instance_owner.get_or_null(p_instance);
	ERR_FAIL_NULL(instance);
	for (const RID &part : instance->part_instances) { // Mesh parts follow their instance (mesh_set_parts).
		instance_geometry_set_transparency(part, p_transparency);
	}

	if (instance->transparency == p_transparency) {
		return;
	}
	instance->transparency = p_transparency;

	if ((1 << instance->base_type) & RSE::INSTANCE_GEOMETRY_MASK && instance->base_data) {
		InstanceGeometryData *geom = static_cast<InstanceGeometryData *>(instance->base_data);
		ERR_FAIL_NULL(geom->geometry_instance);
		geom->geometry_instance->set_transparency(p_transparency);
	}
}

void RendererSceneCull::instance_set_transform(RID p_instance, const Transform3D &p_transform) {
	Instance *instance = instance_owner.get_or_null(p_instance);
	ERR_FAIL_NULL(instance);
	for (const RID &part : instance->part_instances) { // Mesh parts follow their instance (mesh_set_parts).
		instance_set_transform(part, p_transform);
	}

	if (instance->transform == p_transform) {
		FrameCpuStats::count(FrameCpuStats::DIRTY_SET_TRANSFORM_SAME);
		return; // Must be checked to avoid worst evil.
	}
	FrameCpuStats::count(FrameCpuStats::DIRTY_SET_TRANSFORM);

#ifdef DEBUG_ENABLED

	for (int i = 0; i < 4; i++) {
		const Vector3 &v = i < 3 ? p_transform.basis.rows[i] : p_transform.origin;
		ERR_FAIL_COND(!v.is_finite());
	}

#endif
	instance->transform = p_transform;
	const bool moved_only = !instance->update_item.in_list() || instance->update_moved_only;
	_instance_queue_update(instance, true);
	instance->update_moved_only = moved_only;
}

void RendererSceneCull::instance_attach_object_instance_id(RID p_instance, ObjectID p_id) {
	Instance *instance = instance_owner.get_or_null(p_instance);
	ERR_FAIL_NULL(instance);
	for (const RID &part : instance->part_instances) { // Mesh parts follow their instance (mesh_set_parts).
		instance_attach_object_instance_id(part, p_id);
	}

	instance->object_id = p_id;
}

void RendererSceneCull::instance_set_blend_shape_weight(RID p_instance, int p_shape, float p_weight) {
	Instance *instance = instance_owner.get_or_null(p_instance);
	ERR_FAIL_NULL(instance);

	if (instance->update_item.in_list()) {
		_update_dirty_instance(instance);
	}

	if (instance->mesh_instance.is_valid()) {
		RSG::mesh_storage->mesh_instance_set_blend_shape_weight(instance->mesh_instance, p_shape, p_weight);
	}

	_instance_queue_update(instance, false, false);
}

void RendererSceneCull::instance_set_surface_override_material(RID p_instance, int p_surface, RID p_material) {
	Instance *instance = instance_owner.get_or_null(p_instance);
	ERR_FAIL_NULL(instance);

	const int surfaces = instance->materials.size();
	if (instance->base_type == RSE::INSTANCE_MESH) {
		//may not have been updated yet, may also have not been set yet. When updated will be correcte, worst case
		instance->materials.resize(MAX(p_surface + 1, RSG::mesh_storage->mesh_get_surface_count(instance->base)));
	}

	ERR_FAIL_INDEX(p_surface, instance->materials.size());

	if (surfaces == instance->materials.size() && instance->materials[p_surface] == p_material) {
		return;
	}
	instance->materials.write[p_surface] = p_material;

	_instance_queue_update(instance, false, true);
}

void RendererSceneCull::instance_set_visible(RID p_instance, bool p_visible) {
	Instance *instance = instance_owner.get_or_null(p_instance);
	ERR_FAIL_NULL(instance);
	for (const RID &part : instance->part_instances) { // Mesh parts follow their instance (mesh_set_parts).
		instance_set_visible(part, p_visible);
	}

	if (instance->visible == p_visible) {
		return;
	}

	instance->visible = p_visible;

	if (p_visible) {
		if (instance->scenario != nullptr) {
			_instance_queue_update(instance, true, false);
		}
	} else if (instance->indexer_id.is_valid()) {
		_unpair_instance(instance);
	}

	if (instance->base_type == RSE::INSTANCE_LIGHT) {
		InstanceLightData *light = static_cast<InstanceLightData *>(instance->base_data);
		if (instance->scenario && RSG::light_storage->light_get_type(instance->base) != RSE::LIGHT_DIRECTIONAL && light->bake_mode == RSE::LIGHT_BAKE_DYNAMIC) {
			if (p_visible) {
				instance->scenario->dynamic_lights.push_back(light->instance);
			} else {
				instance->scenario->dynamic_lights.erase(light->instance);
			}
		}
	}

	if (instance->base_type == RSE::INSTANCE_PARTICLES_COLLISION) {
		InstanceParticlesCollisionData *collision = static_cast<InstanceParticlesCollisionData *>(instance->base_data);
		RSG::particles_storage->particles_collision_instance_set_active(collision->instance, p_visible);
	}

	if (instance->base_type == RSE::INSTANCE_FOG_VOLUME) {
		InstanceFogVolumeData *volume = static_cast<InstanceFogVolumeData *>(instance->base_data);
		scene_render->fog_volume_instance_set_active(volume->instance, p_visible);
	}

	if (instance->base_type == RSE::INSTANCE_OCCLUDER) {
		if (instance->scenario) {
			RendererSceneOcclusionCull::get_singleton()->scenario_set_instance(instance->scenario->self, p_instance, instance->base, instance->transform, p_visible);
		}
	}
}

void RendererSceneCull::instance_teleport(RID p_instance) {
	Instance *instance = instance_owner.get_or_null(p_instance);
	ERR_FAIL_NULL(instance);
	for (const RID &part : instance->part_instances) { // Mesh parts follow their instance (mesh_set_parts).
		instance_teleport(part);
	}
	instance->teleported = true;
}

void RendererSceneCull::instance_set_custom_aabb(RID p_instance, AABB p_aabb) {
	Instance *instance = instance_owner.get_or_null(p_instance);
	ERR_FAIL_NULL(instance);

	if (p_aabb != AABB()) {
		// Set custom AABB
		if (instance->custom_aabb == nullptr) {
			instance->custom_aabb = memnew(AABB);
		}
		*instance->custom_aabb = p_aabb;

	} else {
		// Clear custom AABB
		if (instance->custom_aabb != nullptr) {
			memdelete(instance->custom_aabb);
			instance->custom_aabb = nullptr;
		}
	}

	if (instance->scenario) {
		_instance_queue_update(instance, true, false);
	}
}

void RendererSceneCull::instance_set_rt_procedural(RID p_instance, bool p_procedural, AABB p_aabb) {
	Instance *instance = instance_owner.get_or_null(p_instance);
	ERR_FAIL_NULL(instance);

	if (instance->base_type == RSE::INSTANCE_MESH && instance->base_data) {
		InstanceGeometryData *geom = static_cast<InstanceGeometryData *>(instance->base_data);
		if (geom->geometry_instance) {
			geom->geometry_instance->set_rt_procedural(p_procedural, p_aabb);
		}
	}
}

void RendererSceneCull::instance_set_rt_procedural_bounds(RID p_instance, const PackedFloat32Array &p_aabb_data, bool p_expose_bounds) {
	Instance *instance = instance_owner.get_or_null(p_instance);
	ERR_FAIL_NULL(instance);

	if (instance->base_type == RSE::INSTANCE_MESH && instance->base_data) {
		InstanceGeometryData *geom = static_cast<InstanceGeometryData *>(instance->base_data);
		if (geom->geometry_instance) {
			geom->geometry_instance->set_rt_procedural_bounds(p_aabb_data, p_expose_bounds);
		}
	}
}

void RendererSceneCull::instance_attach_skeleton(RID p_instance, RID p_skeleton) {
	Instance *instance = instance_owner.get_or_null(p_instance);
	ERR_FAIL_NULL(instance);

	if (instance->skeleton == p_skeleton) {
		return;
	}

	instance->skeleton = p_skeleton;

	if (p_skeleton.is_valid()) {
		//update the dependency now, so if cleared, we remove it
		RSG::mesh_storage->skeleton_update_dependency(p_skeleton, &instance->dependency_tracker);
	}

	_instance_queue_update(instance, true, true);

	if ((1 << instance->base_type) & RSE::INSTANCE_GEOMETRY_MASK && instance->base_data) {
		_instance_update_mesh_instance(instance);

		InstanceGeometryData *geom = static_cast<InstanceGeometryData *>(instance->base_data);
		ERR_FAIL_NULL(geom->geometry_instance);
		geom->geometry_instance->set_skeleton(p_skeleton);
	}
}

void RendererSceneCull::instance_set_extra_visibility_margin(RID p_instance, real_t p_margin) {
	Instance *instance = instance_owner.get_or_null(p_instance);
	ERR_FAIL_NULL(instance);
	for (const RID &part : instance->part_instances) { // Mesh parts follow their instance (mesh_set_parts).
		instance_set_extra_visibility_margin(part, p_margin);
	}

	if (instance->extra_margin == p_margin) {
		return;
	}
	instance->extra_margin = p_margin;
	_instance_queue_update(instance, true, false);
}

void RendererSceneCull::instance_set_ignore_culling(RID p_instance, bool p_enabled) {
	Instance *instance = instance_owner.get_or_null(p_instance);
	ERR_FAIL_NULL(instance);
	for (const RID &part : instance->part_instances) { // Mesh parts follow their instance (mesh_set_parts).
		instance_set_ignore_culling(part, p_enabled);
	}
	instance->ignore_all_culling = p_enabled;
	if (((1 << instance->base_type) & RSE::INSTANCE_GEOMETRY_MASK) && instance->base_data) {
		static_cast<InstanceGeometryData *>(instance->base_data)->geometry_instance->set_ignore_culling(p_enabled);
	}

	if (instance->scenario && instance->array_index >= 0) {
		InstanceData &idata = instance->scenario->instance_data[instance->array_index];
		if (instance->ignore_all_culling) {
			idata.flags |= InstanceData::FLAG_IGNORE_ALL_CULLING;
		} else {
			idata.flags &= ~InstanceData::FLAG_IGNORE_ALL_CULLING;
		}
	}
}

Vector<ObjectID> RendererSceneCull::instances_cull_aabb(const AABB &p_aabb, RID p_scenario) const {
	Vector<ObjectID> instances;
	Scenario *scenario = scenario_owner.get_or_null(p_scenario);
	ERR_FAIL_NULL_V(scenario, instances);

	update_dirty_instances(); // check dirty instances before culling

	struct CullAABB {
		Vector<ObjectID> instances;
		_FORCE_INLINE_ bool operator()(void *p_data) {
			Instance *p_instance = (Instance *)p_data;
			if (!p_instance->object_id.is_null()) {
				instances.push_back(p_instance->object_id);
			}
			return false;
		}
	};

	CullAABB cull_aabb;
	scenario->indexers[Scenario::INDEXER_GEOMETRY].aabb_query(p_aabb, cull_aabb);
	scenario->indexers[Scenario::INDEXER_VOLUMES].aabb_query(p_aabb, cull_aabb);
	return cull_aabb.instances;
}

Vector<ObjectID> RendererSceneCull::instances_cull_ray(const Vector3 &p_from, const Vector3 &p_to, RID p_scenario) const {
	Vector<ObjectID> instances;
	Scenario *scenario = scenario_owner.get_or_null(p_scenario);
	ERR_FAIL_NULL_V(scenario, instances);
	update_dirty_instances(); // check dirty instances before culling

	struct CullRay {
		Vector<ObjectID> instances;
		_FORCE_INLINE_ bool operator()(void *p_data) {
			Instance *p_instance = (Instance *)p_data;
			if (!p_instance->object_id.is_null()) {
				instances.push_back(p_instance->object_id);
			}
			return false;
		}
	};

	CullRay cull_ray;
	scenario->indexers[Scenario::INDEXER_GEOMETRY].ray_query(p_from, p_to, cull_ray);
	scenario->indexers[Scenario::INDEXER_VOLUMES].ray_query(p_from, p_to, cull_ray);
	return cull_ray.instances;
}

Vector<ObjectID> RendererSceneCull::instances_cull_convex(const Vector<Plane> &p_convex, RID p_scenario) const {
	Vector<ObjectID> instances;
	Scenario *scenario = scenario_owner.get_or_null(p_scenario);
	ERR_FAIL_NULL_V(scenario, instances);
	update_dirty_instances(); // check dirty instances before culling

	Vector<Vector3> points = Geometry3D::compute_convex_mesh_points(&p_convex[0], p_convex.size());

	struct CullConvex {
		Vector<ObjectID> instances;
		_FORCE_INLINE_ bool operator()(void *p_data) {
			Instance *p_instance = (Instance *)p_data;
			if (!p_instance->object_id.is_null()) {
				instances.push_back(p_instance->object_id);
			}
			return false;
		}
	};

	CullConvex cull_convex;
	scenario->indexers[Scenario::INDEXER_GEOMETRY].convex_query(p_convex.ptr(), p_convex.size(), points.ptr(), points.size(), cull_convex);
	scenario->indexers[Scenario::INDEXER_VOLUMES].convex_query(p_convex.ptr(), p_convex.size(), points.ptr(), points.size(), cull_convex);
	return cull_convex.instances;
}

void RendererSceneCull::instance_geometry_set_flag(RID p_instance, RSE::InstanceFlags p_flags, bool p_enabled) {
	Instance *instance = instance_owner.get_or_null(p_instance);
	ERR_FAIL_NULL(instance);
	for (const RID &part : instance->part_instances) { // Mesh parts follow their instance (mesh_set_parts).
		instance_geometry_set_flag(part, p_flags, p_enabled);
	}

	//ERR_FAIL_COND(((1 << instance->base_type) & RSE::INSTANCE_GEOMETRY_MASK));

	switch (p_flags) {
		case RSE::INSTANCE_FLAG_USE_BAKED_LIGHT: {
			if (p_enabled == instance->baked_light) {
				return;
			}
			instance->baked_light = p_enabled;

			if (instance->scenario && instance->array_index >= 0) {
				InstanceData &idata = instance->scenario->instance_data[instance->array_index];
				if (instance->baked_light) {
					idata.flags |= InstanceData::FLAG_USES_BAKED_LIGHT;
				} else {
					idata.flags &= ~InstanceData::FLAG_USES_BAKED_LIGHT;
				}
			}

			if ((1 << instance->base_type) & RSE::INSTANCE_GEOMETRY_MASK && instance->base_data) {
				InstanceGeometryData *geom = static_cast<InstanceGeometryData *>(instance->base_data);
				ERR_FAIL_NULL(geom->geometry_instance);
				geom->geometry_instance->set_use_baked_light(p_enabled);
			}

		} break;
		case RSE::INSTANCE_FLAG_USE_DYNAMIC_GI: {
			if (p_enabled == instance->dynamic_gi) {
				//bye, redundant
				return;
			}

			if (instance->indexer_id.is_valid()) {
				_unpair_instance(instance);
				_instance_queue_update(instance, true, true);
			}

			//once out of octree, can be changed
			instance->dynamic_gi = p_enabled;

			if ((1 << instance->base_type) & RSE::INSTANCE_GEOMETRY_MASK && instance->base_data) {
				InstanceGeometryData *geom = static_cast<InstanceGeometryData *>(instance->base_data);
				ERR_FAIL_NULL(geom->geometry_instance);
				geom->geometry_instance->set_use_dynamic_gi(p_enabled);
			}

		} break;
		case RSE::INSTANCE_FLAG_DRAW_NEXT_FRAME_IF_VISIBLE: {
			instance->redraw_if_visible = p_enabled;

			if (instance->scenario && instance->array_index >= 0) {
				InstanceData &idata = instance->scenario->instance_data[instance->array_index];
				if (instance->redraw_if_visible) {
					idata.flags |= InstanceData::FLAG_REDRAW_IF_VISIBLE;
				} else {
					idata.flags &= ~InstanceData::FLAG_REDRAW_IF_VISIBLE;
				}
			}

		} break;
		case RSE::INSTANCE_FLAG_IGNORE_OCCLUSION_CULLING: {
			instance->ignore_occlusion_culling = p_enabled;

			if (instance->scenario && instance->array_index >= 0) {
				InstanceData &idata = instance->scenario->instance_data[instance->array_index];
				if (instance->ignore_occlusion_culling) {
					idata.flags |= InstanceData::FLAG_IGNORE_OCCLUSION_CULLING;
				} else {
					idata.flags &= ~InstanceData::FLAG_IGNORE_OCCLUSION_CULLING;
				}
			}
		} break;
		default: {
		}
	}
}

void RendererSceneCull::instance_geometry_set_cast_shadows_setting(RID p_instance, RSE::ShadowCastingSetting p_shadow_casting_setting) {
	Instance *instance = instance_owner.get_or_null(p_instance);
	ERR_FAIL_NULL(instance);
	for (const RID &part : instance->part_instances) { // Mesh parts follow their instance (mesh_set_parts).
		instance_geometry_set_cast_shadows_setting(part, p_shadow_casting_setting);
	}

	// The same again changes nothing: an update would redraw every shadow the instance is in (as below).
	if (instance->cast_shadows == p_shadow_casting_setting) {
		return;
	}
	instance->cast_shadows = p_shadow_casting_setting;
	_instance_update_shadow_casting(instance);
}

void RendererSceneCull::instance_geometry_set_shadow_renderers(RID p_instance, BitField<RSE::ShadowRenderer> p_renderers) {
	Instance *instance = instance_owner.get_or_null(p_instance);
	ERR_FAIL_NULL(instance);
	for (const RID &part : instance->part_instances) { // Mesh parts follow their instance (mesh_set_parts).
		instance_geometry_set_shadow_renderers(part, p_renderers);
	}

	const uint32_t renderers = uint32_t(p_renderers) & RSE::SHADOW_RENDERER_ALL;
	if (instance->shadow_renderers == renderers) {
		return;
	}
	instance->shadow_renderers = renderers;
	_instance_update_shadow_casting(instance);
}

// Whether the shadow passes draw the instance: its own setting, and a material that casts. A see-through one casts nothing,
// so it has no place in a shadow map's list, and moving it is no reason to draw the map again.
bool RendererSceneCull::_instance_casts_raster_shadow(const Instance *p_instance) {
	if (!p_instance->casts_shadow_in(RSE::SHADOW_RENDERER_RASTERIZER)) {
		return false;
	}
	if (((1 << p_instance->base_type) & RSE::INSTANCE_GEOMETRY_MASK) && p_instance->base_data) {
		return static_cast<const InstanceGeometryData *>(p_instance->base_data)->can_cast_shadows;
	}
	return true;
}

void RendererSceneCull::_instance_update_shadow_casting(Instance *p_instance) {
	if (p_instance->scenario && p_instance->array_index >= 0) {
		InstanceData &idata = p_instance->scenario->instance_data[p_instance->array_index];

		if (_instance_casts_raster_shadow(p_instance)) {
			idata.flags |= InstanceData::FLAG_CAST_SHADOWS;
		} else {
			idata.flags &= ~InstanceData::FLAG_CAST_SHADOWS;
		}

		if (p_instance->cast_shadows == RSE::SHADOW_CASTING_SETTING_SHADOWS_ONLY) {
			idata.flags |= InstanceData::FLAG_CAST_SHADOWS_ONLY;
		} else {
			idata.flags &= ~InstanceData::FLAG_CAST_SHADOWS_ONLY;
		}
	}

	if ((1 << p_instance->base_type) & RSE::INSTANCE_GEOMETRY_MASK && p_instance->base_data) {
		InstanceGeometryData *geom = static_cast<InstanceGeometryData *>(p_instance->base_data);
		ERR_FAIL_NULL(geom->geometry_instance);

		_geometry_instance_set_shadow_casting(geom->geometry_instance, p_instance);
	}

	_instance_queue_update(p_instance, false, true);
}

void RendererSceneCull::instance_set_rt_rest_variants(RID p_instance, const TypedArray<RID> &p_variants) {
	Instance *instance = instance_owner.get_or_null(p_instance);
	ERR_FAIL_NULL(instance);
	Vector<RID> variants;
	variants.resize(p_variants.size());
	uint64_t key = 0;
	for (int i = 0; i < p_variants.size(); i++) {
		const RID rid = p_variants[i];
		ERR_FAIL_COND_MSG(!instance_owner.owns(rid), "Rest variants must be instance RIDs.");
		variants.write[i] = rid;
		key = hash_murmur3_one_64(rid.get_id(), key);
	}
	key = variants.is_empty() ? 0 : MAX(key, uint64_t(1));
	_rt_rest_variant_set_unref(instance->rt_rest_variant_set);
	if (key != 0) {
		RTRestVariantSet &set = rt_rest_variant_sets[key];
		if (set.refs++ == 0) {
			set.variants = variants;
		}
		// Each variant's own geometry is captured once with IN_RT_REST and traced only through the linked copies.
		for (const RID &rid : variants) {
			Instance *variant = instance_owner.get_or_null(rid);
			variant->rt_rest_variant_source = true;
			if ((1 << variant->base_type) & RSE::INSTANCE_GEOMETRY_MASK && variant->base_data) {
				static_cast<InstanceGeometryData *>(variant->base_data)->geometry_instance->set_rt_rest_variant_source(true);
			}
		}
	}
	instance->rt_rest_variant_set = key;
	if ((1 << instance->base_type) & RSE::INSTANCE_GEOMETRY_MASK && instance->base_data) {
		static_cast<InstanceGeometryData *>(instance->base_data)->geometry_instance->set_rt_rest_variant_set(key);
	}
}

void RendererSceneCull::_rt_rest_variant_set_unref(uint64_t p_key) {
	if (p_key == 0) {
		return;
	}
	RTRestVariantSet *set = rt_rest_variant_sets.getptr(p_key);
	ERR_FAIL_NULL(set);
	if (--set->refs == 0) {
		rt_rest_variant_sets.erase(p_key);
	}
}

// The geometry instances of every linked variant set, in order (null where a variant was freed): the path tracer
// captures them with IN_RT_REST and traces the linked copies over them. Hidden, so the cull never lists them itself.
void RendererSceneCull::_rt_resolve_rest_variant_sets(PagedArray<RenderGeometryInstance *> &r_rt_instances) {
	// Kept from frame to frame with their storage: only sets that are gone leave.
	if (rt_rest_variant_frame_sets.size() > 0) {
		LocalVector<uint64_t> gone;
		for (const KeyValue<uint64_t, LocalVector<RenderGeometryInstance *>> &E : rt_rest_variant_frame_sets) {
			if (!rt_rest_variant_sets.has(E.key)) {
				gone.push_back(E.key);
			}
		}
		for (uint64_t key : gone) {
			rt_rest_variant_frame_sets.erase(key);
		}
	}
	for (const KeyValue<uint64_t, RTRestVariantSet> &E : rt_rest_variant_sets) {
		LocalVector<RenderGeometryInstance *> &resolved = rt_rest_variant_frame_sets[E.key];
		resolved.resize(E.value.variants.size());
		for (int i = 0; i < E.value.variants.size(); i++) {
			const Instance *variant = instance_owner.get_or_null(E.value.variants[i]);
			RenderGeometryInstance *geometry = nullptr;
			if (variant && variant->base_type == RSE::INSTANCE_MULTIMESH && variant->base_data) {
				geometry = static_cast<const InstanceGeometryData *>(variant->base_data)->geometry_instance;
			}
			resolved[i] = geometry;
			if (geometry) {
				r_rt_instances.push_back(geometry);
			}
		}
	}
}

void RendererSceneCull::instance_geometry_set_rt_blas_update(RID p_instance, RSE::RTBlasUpdate p_update) {
	Instance *instance = instance_owner.get_or_null(p_instance);
	ERR_FAIL_NULL(instance);
	ERR_FAIL_INDEX(p_update, RSE::RT_BLAS_UPDATE_REBUILD + 1);

	instance->rt_blas_update = p_update;
	if ((1 << instance->base_type) & RSE::INSTANCE_GEOMETRY_MASK && instance->base_data) {
		static_cast<InstanceGeometryData *>(instance->base_data)->geometry_instance->set_rt_blas_update(p_update);
	}
}

void RendererSceneCull::instance_geometry_set_rt_travel(RID p_instance, double p_metres) {
	Instance *instance = instance_owner.get_or_null(p_instance);
	ERR_FAIL_NULL(instance);

	instance->rt_travel = p_metres;
	if ((1 << instance->base_type) & RSE::INSTANCE_GEOMETRY_MASK && instance->base_data) {
		static_cast<InstanceGeometryData *>(instance->base_data)->geometry_instance->set_rt_travel(p_metres);
	}
}

void RendererSceneCull::instance_geometry_set_material_override(RID p_instance, RID p_material) {
	Instance *instance = instance_owner.get_or_null(p_instance);
	ERR_FAIL_NULL(instance);

	if (instance->material_override == p_material) {
		return;
	}
	const bool parts_change = instance->material_override.is_valid() != p_material.is_valid() && crowd_impostors.has(instance->base);
	instance->material_override = p_material;
	_instance_queue_update(instance, false, true);
	if (parts_change) {
		_instance_update_parts(instance); // Its cards show the mesh's own materials.
	}

	if ((1 << instance->base_type) & RSE::INSTANCE_GEOMETRY_MASK && instance->base_data) {
		InstanceGeometryData *geom = static_cast<InstanceGeometryData *>(instance->base_data);
		ERR_FAIL_NULL(geom->geometry_instance);
		geom->geometry_instance->set_material_override(p_material);
	}
}

void RendererSceneCull::instance_geometry_set_color_material(RID p_instance, RID p_material, RID p_pick_material) {
	Instance *instance = instance_owner.get_or_null(p_instance);
	ERR_FAIL_NULL(instance);

	if (instance->color_material == p_material && instance->pick_material == p_pick_material) {
		return;
	}
	instance->color_material = p_material;
	instance->pick_material = p_pick_material;
	_instance_queue_update(instance, false, true, UPDATE_CAUSE_COLOR_MATERIAL);

	if ((1 << instance->base_type) & RSE::INSTANCE_GEOMETRY_MASK && instance->base_data) {
		InstanceGeometryData *geom = static_cast<InstanceGeometryData *>(instance->base_data);
		ERR_FAIL_NULL(geom->geometry_instance);
		geom->geometry_instance->set_color_material(p_material, p_pick_material);
	}
}

void RendererSceneCull::instance_geometry_set_material_overlay(RID p_instance, RID p_material) {
	Instance *instance = instance_owner.get_or_null(p_instance);
	ERR_FAIL_NULL(instance);

	if (instance->material_overlay == p_material) {
		return;
	}
	instance->material_overlay = p_material;
	_instance_queue_update(instance, false, true);

	if ((1 << instance->base_type) & RSE::INSTANCE_GEOMETRY_MASK && instance->base_data) {
		InstanceGeometryData *geom = static_cast<InstanceGeometryData *>(instance->base_data);
		ERR_FAIL_NULL(geom->geometry_instance);
		geom->geometry_instance->set_material_overlay(p_material);
	}
}

void RendererSceneCull::instance_geometry_set_visibility_range(RID p_instance, float p_min, float p_max, float p_min_margin, float p_max_margin, RSE::VisibilityRangeFadeMode p_fade_mode) {
	Instance *instance = instance_owner.get_or_null(p_instance);
	ERR_FAIL_NULL(instance);
	for (const RID &part : instance->part_instances) { // Mesh parts follow their instance (mesh_set_parts).
		instance_geometry_set_visibility_range(part, p_min, p_max, p_min_margin, p_max_margin, p_fade_mode);
	}

	instance->visibility_range_begin = p_min;
	instance->visibility_range_end = p_max;
	instance->visibility_range_begin_margin = p_min_margin;
	instance->visibility_range_end_margin = p_max_margin;
	instance->visibility_range_fade_mode = p_fade_mode;

	_update_instance_visibility_dependencies(instance);

	if (instance->scenario && instance->visibility_index != -1) {
		_set_visibility_ranges(instance, instance->scenario->instance_visibility[instance->visibility_index]);
	}
}

void RendererSceneCull::instance_set_visibility_parent(RID p_instance, RID p_parent_instance) {
	Instance *instance = instance_owner.get_or_null(p_instance);
	ERR_FAIL_NULL(instance);
	for (const RID &part : instance->part_instances) { // Mesh parts follow their instance (mesh_set_parts).
		instance_set_visibility_parent(part, p_parent_instance);
	}

	Instance *old_parent = instance->visibility_parent;
	if (old_parent) {
		old_parent->visibility_dependencies.erase(instance);
		instance->visibility_parent = nullptr;
		_update_instance_visibility_depth(old_parent);
		// Its last dependency gone, the parent is checked inline again (depth 0): refresh its flags too.
		_update_instance_visibility_dependencies(old_parent);
	}

	Instance *parent = instance_owner.get_or_null(p_parent_instance);
	ERR_FAIL_COND(p_parent_instance.is_valid() && !parent);

	if (parent) {
		parent->visibility_dependencies.insert(instance);
		instance->visibility_parent = parent;

		bool cycle_detected = _update_instance_visibility_depth(parent);
		if (cycle_detected) {
			ERR_PRINT("Cycle detected in the visibility dependencies tree. The latest change to visibility_parent will have no effect.");
			parent->visibility_dependencies.erase(instance);
			instance->visibility_parent = nullptr;
			_update_instance_visibility_depth(parent);
		}
		_update_instance_visibility_dependencies(parent); // its depth may have changed from 0
	}

	_update_instance_visibility_dependencies(instance);
}

bool RendererSceneCull::_update_instance_visibility_depth(Instance *p_instance) {
	bool cycle_detected = false;
	HashSet<Instance *> traversed_nodes;

	{
		Instance *instance = p_instance;
		while (instance) {
			if (!instance->visibility_dependencies.is_empty()) {
				uint32_t depth = 0;
				for (const Instance *E : instance->visibility_dependencies) {
					depth = MAX(depth, E->visibility_dependencies_depth);
				}
				instance->visibility_dependencies_depth = depth + 1;
			} else {
				instance->visibility_dependencies_depth = 0;
			}

			if (instance->scenario && instance->visibility_index != -1) {
				instance->scenario->instance_visibility.move(instance->visibility_index, instance->visibility_dependencies_depth);
			}

			traversed_nodes.insert(instance);

			instance = instance->visibility_parent;
			if (traversed_nodes.has(instance)) {
				cycle_detected = true;
				break;
			}
		}
	}

	return cycle_detected;
}

void RendererSceneCull::_update_instance_visibility_dependencies(Instance *p_instance) const {
	bool is_geometry_instance = ((1 << p_instance->base_type) & RSE::INSTANCE_GEOMETRY_MASK) && p_instance->base_data;
	InstanceVisibilityData ranges;
	_set_visibility_ranges(p_instance, ranges);
	bool has_visibility_range = ranges.range_begin > 0.0 || ranges.range_end > 0.0;
	bool needs_visibility_cull = has_visibility_range && is_geometry_instance && p_instance->array_index != -1;

	if (!needs_visibility_cull && p_instance->visibility_index != -1) {
		p_instance->scenario->instance_visibility.remove_at(p_instance->visibility_index);
		p_instance->visibility_index = -1;
	} else if (needs_visibility_cull && p_instance->visibility_index == -1) {
		InstanceVisibilityData vd;
		vd.instance = p_instance;
		_set_visibility_ranges(p_instance, vd);
		vd.position = p_instance->transformed_aabb.get_center();
		vd.array_index = p_instance->array_index;
		vd.record_slack = _visibility_record_slack(p_instance);

		p_instance->scenario->instance_visibility.insert(vd, p_instance->visibility_dependencies_depth);
	}

	if (p_instance->scenario && p_instance->array_index != -1) {
		InstanceData &idata = p_instance->scenario->instance_data[p_instance->array_index];
		idata.visibility_index = p_instance->visibility_index;

		if (is_geometry_instance) {
			idata.instance_geometry->set_fade_records_only(p_instance->crowd_cards != Instance::CROWD_CARDS_NONE);
			if (has_visibility_range && ranges.fade_mode == RSE::VISIBILITY_RANGE_FADE_SELF) {
				bool begin_enabled = ranges.range_begin > 0.0f;
				float begin_min = ranges.range_begin - ranges.range_begin_margin;
				float begin_max = ranges.range_begin + ranges.range_begin_margin;
				bool end_enabled = ranges.range_end > 0.0f;
				float end_min = ranges.range_end - ranges.range_end_margin;
				float end_max = ranges.range_end + ranges.range_end_margin;
				idata.instance_geometry->set_fade_range(begin_enabled, begin_min, begin_max, end_enabled, end_min, end_max);
			} else {
				idata.instance_geometry->set_fade_range(false, 0.0f, 0.0f, false, 0.0f, 0.0f);
			}
		}

		if ((has_visibility_range || p_instance->visibility_parent) && (p_instance->visibility_index == -1 || p_instance->visibility_dependencies_depth == 0)) {
			idata.flags |= InstanceData::FLAG_VISIBILITY_DEPENDENCY_NEEDS_CHECK;
		} else {
			idata.flags &= ~InstanceData::FLAG_VISIBILITY_DEPENDENCY_NEEDS_CHECK;
		}

		if (p_instance->visibility_parent) {
			idata.parent_array_index = p_instance->visibility_parent->array_index;
		} else {
			idata.parent_array_index = -1;
			if (is_geometry_instance) {
				idata.instance_geometry->set_parent_fade_alpha(1.0f);
			}
		}
	}
}

void RendererSceneCull::instance_geometry_set_lightmap(RID p_instance, RID p_lightmap, const Rect2 &p_lightmap_uv_scale, int p_slice_index) {
	Instance *instance = instance_owner.get_or_null(p_instance);
	ERR_FAIL_NULL(instance);

	if (instance->lightmap) {
		InstanceLightmapData *lightmap_data = static_cast<InstanceLightmapData *>(((Instance *)instance->lightmap)->base_data);
		lightmap_data->users.erase(instance);
		instance->lightmap = nullptr;
	}

	Instance *lightmap_instance = instance_owner.get_or_null(p_lightmap);

	instance->lightmap = lightmap_instance;
	instance->lightmap_uv_scale = p_lightmap_uv_scale;
	instance->lightmap_slice_index = p_slice_index;

	RID lightmap_instance_rid;

	if (lightmap_instance) {
		InstanceLightmapData *lightmap_data = static_cast<InstanceLightmapData *>(lightmap_instance->base_data);
		lightmap_data->users.insert(instance);
		lightmap_instance_rid = lightmap_data->instance;
	}

	if ((1 << instance->base_type) & RSE::INSTANCE_GEOMETRY_MASK && instance->base_data) {
		InstanceGeometryData *geom = static_cast<InstanceGeometryData *>(instance->base_data);
		ERR_FAIL_NULL(geom->geometry_instance);
		geom->geometry_instance->set_use_lightmap(lightmap_instance_rid, p_lightmap_uv_scale, p_slice_index);
	}
}

// A new bound, or a change the caster's own version does not see (a state texture its material reads rewritten),
// redraws the cached shadow pages it covers.
void RendererSceneCull::instance_geometry_set_motion_bound(RID p_instance, float p_metres) {
	Instance *instance = instance_owner.get_or_null(p_instance);
	ERR_FAIL_NULL(instance);
	for (const RID &part : instance->part_instances) { // Mesh parts follow their instance (mesh_set_parts).
		instance_geometry_set_motion_bound(part, p_metres);
	}
	if (instance->vertex_motion_bound == p_metres) {
		return;
	}
	instance->vertex_motion_bound = p_metres;
	instance->version++;
	if ((1 << instance->base_type) & RSE::INSTANCE_GEOMETRY_MASK && instance->base_data) {
		InstanceGeometryData *geom = static_cast<InstanceGeometryData *>(instance->base_data);
		if (geom->geometry_instance) {
			geom->geometry_instance->set_motion_bound(p_metres);
		}
	}
}

void RendererSceneCull::instance_geometry_bump_motion_version(RID p_instance) {
	Instance *instance = instance_owner.get_or_null(p_instance);
	ERR_FAIL_NULL(instance);
	instance->version++;
}

void RendererSceneCull::instance_geometry_set_transmittance_shadow_density(RID p_instance, float p_density) {
	Instance *instance = instance_owner.get_or_null(p_instance);
	ERR_FAIL_NULL(instance);
	for (const RID &part : instance->part_instances) { // Mesh parts follow their instance (mesh_set_parts).
		instance_geometry_set_transmittance_shadow_density(part, p_density);
	}
	instance->transmittance_shadow_density = MAX(p_density, 0.0f);
	if (instance->transmittance_shadow_density > 0.0f) {
		smoke_shadow_instances.insert(instance);
	} else {
		smoke_shadow_instances.erase(instance);
	}
}

// The smoke casters of p_scenario this render (docs/ideas/smoke-shadows-six-way.md): visible particles, MultiMeshes
// and meshes with a transmittance shadow density. The renderer keeps those its smoke shadow map reaches.
void RendererSceneCull::_gather_smoke_casters(Scenario *p_scenario, uint32_t p_visible_layers) {
	smoke_shadow_casters.clear();
	for (Instance *instance : smoke_shadow_instances) {
		if (instance->scenario != p_scenario || !instance->visible || !(instance->layer_mask & p_visible_layers) || !instance->base.is_valid()) {
			continue;
		}
		if (instance->base_type != RSE::INSTANCE_PARTICLES && instance->base_type != RSE::INSTANCE_MULTIMESH && instance->base_type != RSE::INSTANCE_MESH) {
			continue;
		}
		RendererSceneRender::SmokeShadowCaster caster;
		caster.base = instance->base;
		caster.type = instance->base_type;
		caster.transform = instance->transform;
		caster.aabb = instance->transformed_aabb;
		caster.density = instance->transmittance_shadow_density;
		smoke_shadow_casters.push_back(caster);
	}
}

void RendererSceneCull::instance_geometry_set_lod_bias(RID p_instance, float p_lod_bias) {
	Instance *instance = instance_owner.get_or_null(p_instance);
	ERR_FAIL_NULL(instance);
	for (const RID &part : instance->part_instances) { // Mesh parts follow their instance (mesh_set_parts).
		instance_geometry_set_lod_bias(part, p_lod_bias);
	}

	if (instance->lod_bias == p_lod_bias) {
		return;
	}
	instance->lod_bias = p_lod_bias;

	if ((1 << instance->base_type) & RSE::INSTANCE_GEOMETRY_MASK && instance->base_data) {
		InstanceGeometryData *geom = static_cast<InstanceGeometryData *>(instance->base_data);
		ERR_FAIL_NULL(geom->geometry_instance);
		geom->geometry_instance->set_lod_bias(p_lod_bias);
	}
}

void RendererSceneCull::instance_geometry_set_lod_record_scale(RID p_instance, float p_scale) {
	Instance *instance = instance_owner.get_or_null(p_instance);
	ERR_FAIL_NULL(instance);
	for (const RID &part : instance->part_instances) { // Mesh parts hang under the same records.
		instance_geometry_set_lod_record_scale(part, p_scale);
	}

	if (instance->lod_record_scale == p_scale) {
		return;
	}
	instance->lod_record_scale = p_scale;

	if ((1 << instance->base_type) & RSE::INSTANCE_GEOMETRY_MASK && instance->base_data) {
		InstanceGeometryData *geom = static_cast<InstanceGeometryData *>(instance->base_data);
		ERR_FAIL_NULL(geom->geometry_instance);
		geom->geometry_instance->set_lod_record_scale(p_scale);
	}
}

void RendererSceneCull::instance_geometry_set_shader_parameter(RID p_instance, const StringName &p_parameter, const Variant &p_value) {
	Instance *instance = instance_owner.get_or_null(p_instance);
	ERR_FAIL_NULL(instance);
	const Variant *was = instance->part_shader_parameters.getptr(p_parameter);
	const bool unchanged = was && was->get_type() == p_value.get_type() && *was == p_value;
	instance->part_shader_parameters[p_parameter] = p_value;
	for (const RID &part : instance->part_instances) { // Mesh parts follow their instance (mesh_set_parts).
		instance_geometry_set_shader_parameter(part, p_parameter, p_value);
	}

	// A parameter may shape the caster (vertex code reads it): its cached shadows redraw, the lamps' and the sun's pages.
	// The same value again leaves them be. As a material's own parameter (DEPENDENCY_CHANGED_SHADOW_SHAPE).
	const bool shapes_shadow = instance->instance_uniforms.set(instance->self, p_parameter, p_value);
	if (!unchanged) {
		instance->version++;
	}
	if (shapes_shadow && instance->vertex_motion_bound < 0.0f) {
		_instance_queue_update(instance, false, false);
	}
}

Variant RendererSceneCull::instance_geometry_get_shader_parameter(RID p_instance, const StringName &p_parameter) const {
	const Instance *instance = instance_owner.get_or_null(p_instance);
	ERR_FAIL_NULL_V(instance, Variant());

	return instance->instance_uniforms.get(p_parameter);
}

Variant RendererSceneCull::instance_geometry_get_shader_parameter_default_value(RID p_instance, const StringName &p_parameter) const {
	const Instance *instance = instance_owner.get_or_null(p_instance);
	ERR_FAIL_NULL_V(instance, Variant());

	return instance->instance_uniforms.get_default(p_parameter);
}

void RendererSceneCull::mesh_generate_pipelines(RID p_mesh, bool p_background_compilation) {
	scene_render->mesh_generate_pipelines(p_mesh, p_background_compilation);
}

uint32_t RendererSceneCull::get_pipeline_compilations(RSE::PipelineSource p_source) {
	return scene_render->get_pipeline_compilations(p_source);
}

void RendererSceneCull::_set_undrawn_views() {
	LocalVector<RendererSceneRender::UndrawnView> views;
	RSG::viewport->get_undrawn_views(views);
	for (RendererSceneRender::UndrawnView &view : views) {
		view.environment = _render_get_environment(view.camera, view.scenario);
	}
	scene_render->set_undrawn_views(views);
}

BitField<RSE::RenderingNotReadyReason> RendererSceneCull::get_not_ready_reasons() {
	// What changed since the last frame asks for its pipelines first. Else a project that asks right after it made its
	// scene, or turned 3D off, would hear "ready" before anything was asked for.
	update_dirty_instances();
	_set_undrawn_views();
	scene_render->geometry_instances_prepare(false);
	return scene_render->get_not_ready_reasons();
}

void RendererSceneCull::instance_geometry_get_shader_parameter_list(RID p_instance, List<PropertyInfo> *p_parameters) const {
	ERR_FAIL_NULL(p_parameters);
	const Instance *instance = instance_owner.get_or_null(p_instance);
	ERR_FAIL_NULL(instance);

	update_dirty_instances();

	instance->instance_uniforms.get_property_list(*p_parameters);
}

// The box the instance is found by: a moving one's is wider, so that it stays in its leaf for a while.
AABB RendererSceneCull::_instance_bvh_aabb(const Instance *p_instance) {
	//quantize to improve moving object performance
	AABB bvh_aabb = p_instance->transformed_aabb;

	if (p_instance->indexer_id.is_valid() && bvh_aabb != p_instance->prev_transformed_aabb) {
		//assume motion, see if bounds need to be quantized
		AABB motion_aabb = bvh_aabb.merge(p_instance->prev_transformed_aabb);
		float motion_longest_axis = motion_aabb.get_longest_axis_size();
		float longest_axis = p_instance->transformed_aabb.get_longest_axis_size();

		if (motion_longest_axis < longest_axis * 2) {
			//moved but not a lot, use motion aabb quantizing
			float quantize_size = Math::pow(2.0, Math::ceil(Math::log(motion_longest_axis) / Math::log(2.0))) * 0.5; //one fifth
			bvh_aabb.quantize(quantize_size);
		}
	}
	return bvh_aabb;
}

void RendererSceneCull::_update_instance(Instance *p_instance) const {
	// A new pose within the motion bound is sway, as a swaying material's: the caster's version (its cached pages'
	// signature) and its moved frame stay (_shadow_caster_moving() then decides by the bound and the texel).
	// The colour pass's own material changes no shadow at all.
	const uint32_t causes = p_instance->update_causes;
	const bool shadow_kept = causes != 0 && !(causes & UPDATE_CAUSE_ANY) && (!(causes & UPDATE_CAUSE_POSE) || _pose_sway(p_instance));
	if (!shadow_kept) {
		p_instance->version++;
	}

	// When not using interpolation the transform is used straight.
	const Transform3D *instance_xform = &p_instance->transform;

	// Can possibly use the most up to date current transform here when using physics interpolation ...
	// uncomment the next line for this..
	//if (_interpolation_data.interpolation_enabled && p_instance->interpolated) {
	//    instance_xform = &p_instance->transform_curr;
	//}
	// However it does seem that using the interpolated transform (transform) works for keeping AABBs
	// up to date to avoid culling errors.

	if (p_instance->base_type == RSE::INSTANCE_LIGHT) {
		InstanceLightData *light = static_cast<InstanceLightData *>(p_instance->base_data);

		RSG::light_storage->light_instance_set_transform(light->instance, *instance_xform);
		RSG::light_storage->light_instance_set_aabb(light->instance, instance_xform->xform(p_instance->aabb));
		if (RSG::light_storage->light_get_type(p_instance->base) == RSE::LIGHT_DIRECTIONAL) {
			// A directional light's cached cascades key on what they were drawn with (its axes, held while it turns
			// under half a texel, its size, depth range and face culling), not on every update.
			light->make_shadow_dirty_moving();
		} else if (!p_instance->update_dependencies && _rigid_reuse_enabled()) {
			// Moved (its base, range or angle, is unchanged): redrawn, but whether its still casters' part holds is
			// for its casters' transforms relative to it to say (those that slid along with it are where they were
			// drawn). The frame lets a caster first met next to it tell whether it may have moved relative to it.
			light->make_shadow_dirty_moving();
			light->moved_since_drawn = true;
			p_instance->shadow_moved_frame = Engine::get_singleton()->get_frames_drawn();
		} else {
			light->make_shadow_dirty();
		}

		RSE::LightBakeMode bake_mode = RSG::light_storage->light_get_bake_mode(p_instance->base);
		if (RSG::light_storage->light_get_type(p_instance->base) != RSE::LIGHT_DIRECTIONAL && bake_mode != light->bake_mode) {
			if (p_instance->visible && p_instance->scenario && light->bake_mode == RSE::LIGHT_BAKE_DYNAMIC) {
				p_instance->scenario->dynamic_lights.erase(light->instance);
			}

			light->bake_mode = bake_mode;

			if (p_instance->visible && p_instance->scenario && light->bake_mode == RSE::LIGHT_BAKE_DYNAMIC) {
				p_instance->scenario->dynamic_lights.push_back(light->instance);
			}
		}

		uint32_t max_sdfgi_cascade = RSG::light_storage->light_get_max_sdfgi_cascade(p_instance->base);
		if (light->max_sdfgi_cascade != max_sdfgi_cascade) {
			light->max_sdfgi_cascade = max_sdfgi_cascade; //should most likely make sdfgi dirty in scenario
		}
		light->cull_mask = RSG::light_storage->light_get_cull_mask(p_instance->base);
	} else if (p_instance->base_type == RSE::INSTANCE_REFLECTION_PROBE) {
		InstanceReflectionProbeData *reflection_probe = static_cast<InstanceReflectionProbeData *>(p_instance->base_data);

		RSG::light_storage->reflection_probe_instance_set_transform(reflection_probe->instance, *instance_xform);

		if (p_instance->scenario && p_instance->array_index >= 0) {
			InstanceData &idata = p_instance->scenario->instance_data[p_instance->array_index];
			idata.flags |= InstanceData::FLAG_REFLECTION_PROBE_DIRTY;
		}
	} else if (p_instance->base_type == RSE::INSTANCE_DECAL) {
		InstanceDecalData *decal = static_cast<InstanceDecalData *>(p_instance->base_data);

		RSG::texture_storage->decal_instance_set_transform(decal->instance, *instance_xform);
		decal->cull_mask = RSG::texture_storage->decal_get_cull_mask(p_instance->base);
	} else if (p_instance->base_type == RSE::INSTANCE_LIGHTMAP) {
		InstanceLightmapData *lightmap = static_cast<InstanceLightmapData *>(p_instance->base_data);

		RSG::light_storage->lightmap_instance_set_transform(lightmap->instance, *instance_xform);
	} else if (p_instance->base_type == RSE::INSTANCE_VOXEL_GI) {
		InstanceVoxelGIData *voxel_gi = static_cast<InstanceVoxelGIData *>(p_instance->base_data);

		scene_render->voxel_gi_instance_set_transform_to_data(voxel_gi->probe_instance, *instance_xform);
	} else if (p_instance->base_type == RSE::INSTANCE_PARTICLES) {
		RSG::particles_storage->particles_set_emission_transform(p_instance->base, *instance_xform);
	} else if (p_instance->base_type == RSE::INSTANCE_PARTICLES_COLLISION) {
		InstanceParticlesCollisionData *collision = static_cast<InstanceParticlesCollisionData *>(p_instance->base_data);

		//remove materials no longer used and un-own them
		if (RSG::particles_storage->particles_collision_is_heightfield(p_instance->base)) {
			heightfield_particle_colliders_update_list.insert(p_instance);
		}
		RSG::particles_storage->particles_collision_instance_set_transform(collision->instance, *instance_xform);
		collision->cull_mask = RSG::particles_storage->particles_collision_get_cull_mask(p_instance->base);
	} else if (p_instance->base_type == RSE::INSTANCE_FOG_VOLUME) {
		InstanceFogVolumeData *volume = static_cast<InstanceFogVolumeData *>(p_instance->base_data);
		scene_render->fog_volume_instance_set_transform(volume->instance, *instance_xform);
	} else if (p_instance->base_type == RSE::INSTANCE_OCCLUDER) {
		if (p_instance->scenario) {
			RendererSceneOcclusionCull::get_singleton()->scenario_set_instance(p_instance->scenario->self, p_instance->self, p_instance->base, *instance_xform, p_instance->visible);
		}
	} else if (p_instance->base_type == RSE::INSTANCE_NONE) {
		return;
	}

	if (!p_instance->aabb.has_surface()) {
		return;
	}

	if (p_instance->base_type == RSE::INSTANCE_LIGHTMAP) {
		//if this moved, update the captured objects
		InstanceLightmapData *lightmap_data = static_cast<InstanceLightmapData *>(p_instance->base_data);
		//erase dependencies, since no longer a lightmap

		for (Instance *E : lightmap_data->geometries) {
			Instance *geom = E;
			_instance_queue_update(geom, true, false);
		}
	}

	AABB new_aabb;
	new_aabb = instance_xform->xform(p_instance->aabb);
	p_instance->transformed_aabb = new_aabb;

	if ((1 << p_instance->base_type) & RSE::INSTANCE_GEOMETRY_MASK) {
		InstanceGeometryData *geom = static_cast<InstanceGeometryData *>(p_instance->base_data);

		// Placed, not moved: the first updates after an instance enters the scene redraw the
		// still casters' part, which it stays among.
		const uint64_t frame = Engine::get_singleton()->get_frames_drawn();
		const bool placing = frame - p_instance->placed_frame <= SHADOW_PLACED_FRAMES;
		if (!placing && !shadow_kept) {
			p_instance->shadow_changed(frame); // Without a shadow too: a particle height field draws it.
		}

		//make sure lights are updated if it casts shadow
		if (geom->can_cast_shadows) {
			// Its mesh, materials or visibility changed, not (only) its transform: its shadow is not what was drawn,
			// wherever it stands relative to a light.
			const bool changed_not_moved = !shadow_kept && (p_instance->update_dependencies || !p_instance->update_aabb);
			for (const Instance *E : geom->lights) {
				if (!_casts_into(E->base, p_instance->layer_mask)) {
					continue;
				}
				InstanceLightData *light = static_cast<InstanceLightData *>(E->base_data);
				if (placing) {
					light->make_shadow_dirty();
				} else {
					light->make_shadow_dirty_moving();
				}
				if (changed_not_moved) {
					// Rigid reuse: met again as new, so among the moving casters while it settles (as without it).
					light->rigid_relations.erase(p_instance);
				}
			}
		}

		if (!p_instance->lightmap && geom->lightmap_captures.size()) {
			//affected by lightmap captures, must update capture info!
			_update_instance_lightmap_captures(p_instance);
		} else {
			if (!p_instance->lightmap_sh.is_empty()) {
				p_instance->lightmap_sh.clear(); //don't need SH
				p_instance->lightmap_target_sh.clear(); //don't need SH
				ERR_FAIL_NULL(geom->geometry_instance);
				geom->geometry_instance->set_lightmap_capture(nullptr);
			}
		}

		ERR_FAIL_NULL(geom->geometry_instance);

		geom->geometry_instance->set_transform(*instance_xform, p_instance->aabb, p_instance->transformed_aabb);
		if (p_instance->teleported) {
			geom->geometry_instance->reset_motion_vectors();
		}
	}

	// note: we had to remove is equal approx check here, it meant that det == 0.000004 won't work, which is the case for some of our scenes.
	if (p_instance->scenario == nullptr || !p_instance->visible || instance_xform->basis.determinant() == 0) {
		p_instance->prev_transformed_aabb = p_instance->transformed_aabb;
		return;
	}

	const AABB bvh_aabb = _instance_bvh_aabb(p_instance);

	if (!p_instance->indexer_id.is_valid()) {
		if ((1 << p_instance->base_type) & RSE::INSTANCE_GEOMETRY_MASK) {
			p_instance->indexer_id = p_instance->scenario->indexers[Scenario::INDEXER_GEOMETRY].insert(bvh_aabb, p_instance);
		} else {
			p_instance->indexer_id = p_instance->scenario->indexers[Scenario::INDEXER_VOLUMES].insert(bvh_aabb, p_instance);
		}

		p_instance->array_index = p_instance->scenario->instance_data.size();
		InstanceData idata;
		idata.instance = p_instance;
		idata.layer_mask = p_instance->layer_mask;
		idata.flags = p_instance->base_type; //changing it means de-indexing, so this never needs to be changed later
		idata.base_rid = p_instance->base;
		idata.parent_array_index = p_instance->visibility_parent ? p_instance->visibility_parent->array_index : -1;
		idata.visibility_index = p_instance->visibility_index;
		idata.occlusion_timeout = 0;

		for (Instance *E : p_instance->visibility_dependencies) {
			Instance *dep_instance = E;
			if (dep_instance->array_index != -1) {
				dep_instance->scenario->instance_data[dep_instance->array_index].parent_array_index = p_instance->array_index;
			}
		}

		switch (p_instance->base_type) {
			case RSE::INSTANCE_MESH:
			case RSE::INSTANCE_MULTIMESH:
			case RSE::INSTANCE_PARTICLES: {
				InstanceGeometryData *geom = static_cast<InstanceGeometryData *>(p_instance->base_data);
				idata.instance_geometry = geom->geometry_instance;
			} break;
			case RSE::INSTANCE_LIGHT: {
				InstanceLightData *light_data = static_cast<InstanceLightData *>(p_instance->base_data);
				idata.instance_data_rid = light_data->instance.get_id();
				light_data->uses_projector = RSG::light_storage->light_has_projector(p_instance->base);
				light_data->uses_softshadow = RSG::light_storage->light_get_type(p_instance->base) == RSE::LIGHT_AREA || RSG::light_storage->light_get_param(p_instance->base, RSE::LIGHT_PARAM_SIZE) > CMP_EPSILON;
			} break;
			case RSE::INSTANCE_REFLECTION_PROBE: {
				idata.instance_data_rid = static_cast<InstanceReflectionProbeData *>(p_instance->base_data)->instance.get_id();
			} break;
			case RSE::INSTANCE_DECAL: {
				idata.instance_data_rid = static_cast<InstanceDecalData *>(p_instance->base_data)->instance.get_id();
			} break;
			case RSE::INSTANCE_LIGHTMAP: {
				idata.instance_data_rid = static_cast<InstanceLightmapData *>(p_instance->base_data)->instance.get_id();
			} break;
			case RSE::INSTANCE_VOXEL_GI: {
				idata.instance_data_rid = static_cast<InstanceVoxelGIData *>(p_instance->base_data)->probe_instance.get_id();
			} break;
			case RSE::INSTANCE_FOG_VOLUME: {
				idata.instance_data_rid = static_cast<InstanceFogVolumeData *>(p_instance->base_data)->instance.get_id();
			} break;
			case RSE::INSTANCE_VISIBLITY_NOTIFIER: {
				idata.visibility_notifier = static_cast<InstanceVisibilityNotifierData *>(p_instance->base_data);
			} break;
			default: {
			}
		}

		if (p_instance->base_type == RSE::INSTANCE_REFLECTION_PROBE) {
			//always dirty when added
			idata.flags |= InstanceData::FLAG_REFLECTION_PROBE_DIRTY;
		}
		if (_instance_casts_raster_shadow(p_instance)) {
			idata.flags |= InstanceData::FLAG_CAST_SHADOWS;
		}
		if (p_instance->cast_shadows == RSE::SHADOW_CASTING_SETTING_SHADOWS_ONLY) {
			idata.flags |= InstanceData::FLAG_CAST_SHADOWS_ONLY;
		}
		if (p_instance->redraw_if_visible) {
			idata.flags |= InstanceData::FLAG_REDRAW_IF_VISIBLE;
		}
		// dirty flags should not be set here, since no pairing has happened
		if (p_instance->baked_light) {
			idata.flags |= InstanceData::FLAG_USES_BAKED_LIGHT;
		}
		if (p_instance->mesh_instance.is_valid()) {
			idata.flags |= InstanceData::FLAG_USES_MESH_INSTANCE;
		}
		if (p_instance->ignore_occlusion_culling) {
			idata.flags |= InstanceData::FLAG_IGNORE_OCCLUSION_CULLING;
		}
		if (p_instance->ignore_all_culling) {
			idata.flags |= InstanceData::FLAG_IGNORE_ALL_CULLING;
		}

		p_instance->scenario->instance_data.push_back(idata);
		p_instance->scenario->instance_aabbs.push_back(InstanceBounds(p_instance->transformed_aabb));
		_update_instance_visibility_dependencies(p_instance);
	} else {
		if ((1 << p_instance->base_type) & RSE::INSTANCE_GEOMETRY_MASK) {
			p_instance->scenario->indexers[Scenario::INDEXER_GEOMETRY].update(p_instance->indexer_id, bvh_aabb);
		} else {
			p_instance->scenario->indexers[Scenario::INDEXER_VOLUMES].update(p_instance->indexer_id, bvh_aabb);
		}
		p_instance->scenario->instance_aabbs[p_instance->array_index] = InstanceBounds(p_instance->transformed_aabb);
	}

	if (p_instance->visibility_index != -1) {
		InstanceVisibilityData &vd = p_instance->scenario->instance_visibility[p_instance->visibility_index];
		vd.position = p_instance->transformed_aabb.get_center();
		vd.record_slack = _visibility_record_slack(p_instance);
	}

	// Whether it is a base type a batch pairs: one whose partners find it as it finds them.
	const uint32_t batched_types = RSE::INSTANCE_GEOMETRY_MASK | (1 << RSE::INSTANCE_LIGHT) | (1 << RSE::INSTANCE_REFLECTION_PROBE) | (1 << RSE::INSTANCE_DECAL);
	if (pair_batching && (batched_types & (1 << p_instance->base_type))) {
		if (!p_instance->pair_batched) {
			p_instance->pair_batched = true;
			pair_pending.push_back(p_instance);
		}
	} else {
		pair_changes.clear();
		_find_pair_changes(p_instance, pair_marks[pair_marks.size() - 1], pair_changes);
		_apply_pair_changes(pair_changes);
	}

	p_instance->prev_transformed_aabb = p_instance->transformed_aabb;
}

void RendererSceneCull::_find_pair_changes(Instance *p_instance, PairMarks &r_marks, LocalVector<PairChange> &r_changes) const {
	PairQuery query;
	query.instance = p_instance;
	query.marks = &r_marks;
	query.changes = &r_changes;

	if ((1 << p_instance->base_type) & RSE::INSTANCE_GEOMETRY_MASK) {
		query.mask |= 1 << RSE::INSTANCE_LIGHT;
		query.mask |= 1 << RSE::INSTANCE_VOXEL_GI;
		query.mask |= 1 << RSE::INSTANCE_LIGHTMAP;
		if (p_instance->base_type == RSE::INSTANCE_PARTICLES) {
			query.mask |= 1 << RSE::INSTANCE_PARTICLES_COLLISION;
		}

		query.mask |= geometry_instance_pair_mask;

		query.bvh2 = &p_instance->scenario->indexers[Scenario::INDEXER_VOLUMES];
	} else if (p_instance->base_type == RSE::INSTANCE_LIGHT) {
		query.mask |= RSE::INSTANCE_GEOMETRY_MASK;
		query.bvh = &p_instance->scenario->indexers[Scenario::INDEXER_GEOMETRY];

		RSE::LightBakeMode bake_mode = RSG::light_storage->light_get_bake_mode(p_instance->base);
		if (bake_mode == RSE::LIGHT_BAKE_STATIC || bake_mode == RSE::LIGHT_BAKE_DYNAMIC) {
			query.mask |= (1 << RSE::INSTANCE_VOXEL_GI);
			query.bvh2 = &p_instance->scenario->indexers[Scenario::INDEXER_VOLUMES];
		}
	} else if (p_instance->base_type == RSE::INSTANCE_LIGHTMAP) {
		query.mask = RSE::INSTANCE_GEOMETRY_MASK;
		query.bvh = &p_instance->scenario->indexers[Scenario::INDEXER_GEOMETRY];
	} else if (geometry_instance_pair_mask & (1 << RSE::INSTANCE_REFLECTION_PROBE) && (p_instance->base_type == RSE::INSTANCE_REFLECTION_PROBE)) {
		query.mask = RSE::INSTANCE_GEOMETRY_MASK;
		query.bvh = &p_instance->scenario->indexers[Scenario::INDEXER_GEOMETRY];
	} else if (geometry_instance_pair_mask & (1 << RSE::INSTANCE_DECAL) && (p_instance->base_type == RSE::INSTANCE_DECAL)) {
		query.mask = RSE::INSTANCE_GEOMETRY_MASK;
		query.bvh = &p_instance->scenario->indexers[Scenario::INDEXER_GEOMETRY];
	} else if (p_instance->base_type == RSE::INSTANCE_PARTICLES_COLLISION) {
		query.mask = (1 << RSE::INSTANCE_PARTICLES);
		query.bvh = &p_instance->scenario->indexers[Scenario::INDEXER_GEOMETRY];
	} else if (p_instance->base_type == RSE::INSTANCE_VOXEL_GI) {
		//lights and geometries
		query.mask = RSE::INSTANCE_GEOMETRY_MASK | (1 << RSE::INSTANCE_LIGHT);
		query.bvh = &p_instance->scenario->indexers[Scenario::INDEXER_GEOMETRY];
		query.bvh2 = &p_instance->scenario->indexers[Scenario::INDEXER_VOLUMES];
	}

	if (r_marks.marks.size() < p_instance->scenario->instance_data.size()) {
		r_marks.marks.resize_initialized(p_instance->scenario->instance_data.size());
	}
	r_marks.epoch++;
	if (unlikely(r_marks.epoch == 0)) { // Wrapped: marks of the last round would count again.
		memset(r_marks.marks.ptr(), 0, r_marks.marks.size() * sizeof(uint32_t));
		r_marks.epoch = 1;
	}

	for (SelfList<InstancePair> *E = p_instance->pairs.first(); E; E = E->next()) {
		InstancePair *pair = E->self();
		Instance *other = pair->a == p_instance ? pair->b : pair->a;
		if (query.left_to_other(other)) {
			continue;
		}
		if (query.meets(other)) {
			r_marks.marks[other->array_index] = r_marks.epoch;
		} else {
			r_changes.push_back({ p_instance, other, pair });
		}
	}

	if (query.bvh) {
		query.bvh->aabb_query(p_instance->transformed_aabb, query);
	}
	if (query.bvh2) {
		query.bvh2->aabb_query(p_instance->transformed_aabb, query);
	}
}

void RendererSceneCull::_apply_pair_changes(const LocalVector<PairChange> &p_changes) const {
	for (const PairChange &change : p_changes) {
		if (change.lost) {
			_instance_unpair(change.instance, change.other);
			pair_allocator.free(change.lost); // Leaves both lists.
		} else {
			InstancePair *pair = pair_allocator.alloc();
			pair->a = change.instance;
			pair->b = change.other;
			change.instance->pairs.add(&pair->list_a);
			change.other->pairs.add(&pair->list_b);
			_instance_pair(change.instance, change.other);
		}
	}
}

void RendererSceneCull::_find_pair_changes_threaded(uint32_t p_chunk, void *p_userdata) {
	const int thread = WorkerThreadPool::get_singleton()->get_thread_index();
	PairMarks &marks = pair_marks[thread < 0 ? pair_marks.size() - 1 : uint32_t(thread)];
	PairChunk &chunk = pair_chunks[p_chunk];
	for (uint32_t i = chunk.from; i < chunk.to; i++) {
		Instance *instance = pair_pending[i];
		if (instance->indexer_id.is_valid()) { // Not taken out again since it was queued.
			_find_pair_changes(instance, marks, chunk.changes);
		}
	}
}

// Pairs the instances update_dirty_instances() updated, once every one of them is where it belongs in the trees.
void RendererSceneCull::_pair_pending() const {
	if (pair_pending.is_empty()) {
		return;
	}
	FRAME_CPU_SCOPE(SETUP_PAIRING);
	// A light looks through many times what a mesh does.
	constexpr uint32_t CHUNK_WEIGHT = 48;
	constexpr uint32_t VOLUME_WEIGHT = 16;
	// Fewer take less time than waking the threads.
	constexpr uint32_t THREADED_MINIMUM_WEIGHT = CHUNK_WEIGHT * 8;
	uint32_t chunk_count = 0;
	uint32_t weight = CHUNK_WEIGHT;
	uint32_t total_weight = 0;
	for (uint32_t i = 0; i < pair_pending.size(); i++) {
		if (weight >= CHUNK_WEIGHT) {
			if (pair_chunks.size() == chunk_count) {
				pair_chunks.push_back(PairChunk());
			}
			pair_chunks[chunk_count].from = i;
			pair_chunks[chunk_count].changes.clear();
			chunk_count++;
			weight = 0;
		}
		const uint32_t w = ((1 << pair_pending[i]->base_type) & RSE::INSTANCE_GEOMETRY_MASK) ? 1 : VOLUME_WEIGHT;
		weight += w;
		total_weight += w;
		pair_chunks[chunk_count - 1].to = i + 1;
	}

	RendererSceneCull *self = const_cast<RendererSceneCull *>(this);
	if (total_weight >= THREADED_MINIMUM_WEIGHT) {
		WorkerThreadPool::GroupID group_task = WorkerThreadPool::get_singleton()->add_template_group_task(self, &RendererSceneCull::_find_pair_changes_threaded, (void *)nullptr, chunk_count, -1, true, SNAME("PairInstances"));
		WorkerThreadPool::get_singleton()->wait_for_group_task_completion(group_task);
	} else {
		for (uint32_t i = 0; i < chunk_count; i++) {
			self->_find_pair_changes_threaded(i, nullptr);
		}
	}

	for (uint32_t i = 0; i < chunk_count; i++) {
		FrameCpuStats::count(FrameCpuStats::DIRTY_PAIR_CHANGES, pair_chunks[i].changes.size());
		_apply_pair_changes(pair_chunks[i].changes);
	}
	for (Instance *instance : pair_pending) {
		instance->pair_batched = false;
	}

	// BERLENGA_PAIR_VALIDATE=1: every pair of the instances just paired is held against all instances of the scenario.
	static const bool validate = OS::get_singleton()->get_environment("BERLENGA_PAIR_VALIDATE").to_int() != 0;
	if (unlikely(validate)) {
		for (const Instance *instance : pair_pending) {
			if (instance->indexer_id.is_valid()) {
				_validate_pairs(instance);
			}
		}
		static uint64_t validated = 0;
		validated += pair_pending.size();
		if (validated >= 10000) {
			print_line(vformat("PAIR_VALIDATE %d instances checked", validated));
			validated = 0;
		}
	}
	pair_pending.clear();
}

void RendererSceneCull::_validate_pairs(const Instance *p_instance) const {
	const bool geometry = (1 << p_instance->base_type) & RSE::INSTANCE_GEOMETRY_MASK;
	HashSet<const Instance *> held;
	uint32_t lights = 0;
	for (const SelfList<InstancePair> *E = p_instance->pairs.first(); E; E = E->next()) {
		const Instance *other = E->self()->a == p_instance ? E->self()->b : E->self()->a;
		if (held.has(other)) {
			ERR_PRINT(vformat("PAIR_MISMATCH: instance %d is paired twice with instance %d.", p_instance->array_index, other->array_index));
		}
		held.insert(other);
		if (geometry && other->base_type == RSE::INSTANCE_LIGHT && (static_cast<const InstanceLightData *>(other->base_data)->cull_mask & p_instance->layer_mask)) {
			lights++;
			if (!static_cast<const InstanceGeometryData *>(p_instance->base_data)->lights.has(const_cast<Instance *>(other))) {
				ERR_PRINT(vformat("PAIR_MISMATCH: instance %d does not list light %d.", p_instance->array_index, other->array_index));
			}
		}
	}
	if (geometry && static_cast<const InstanceGeometryData *>(p_instance->base_data)->lights.size() != lights) {
		ERR_PRINT(vformat("PAIR_MISMATCH: instance %d lists %d lights, %d light it.", p_instance->array_index, static_cast<const InstanceGeometryData *>(p_instance->base_data)->lights.size(), lights));
	}
	const uint32_t volumes = (1 << RSE::INSTANCE_LIGHT) | (geometry_instance_pair_mask & ((1 << RSE::INSTANCE_REFLECTION_PROBE) | (1 << RSE::INSTANCE_DECAL)));
	const uint32_t mask = geometry ? volumes : ((1 << p_instance->base_type) & volumes ? uint32_t(RSE::INSTANCE_GEOMETRY_MASK) : 0u);
	for (uint64_t i = 0; i < p_instance->scenario->instance_data.size(); i++) {
		const Instance *other = p_instance->scenario->instance_data[i].instance;
		if (other == p_instance || !(mask & (1 << other->base_type))) {
			continue; // The other kinds (voxel GI, lightmaps, particle colliders) are not held against anything.
		}
		if (p_instance->transformed_aabb.intersects(other->transformed_aabb) != held.has(other)) {
			ERR_PRINT(vformat("PAIR_MISMATCH: instance %d %s instance %d.", p_instance->array_index, held.has(other) ? "is still paired with" : "misses", other->array_index));
		}
	}
}

void RendererSceneCull::_unpair_instance(Instance *p_instance) {
	if (!p_instance->indexer_id.is_valid()) {
		return; //nothing to do
	}

	while (p_instance->pairs.first()) {
		InstancePair *pair = p_instance->pairs.first()->self();
		Instance *other_instance = p_instance == pair->a ? pair->b : pair->a;
		_instance_unpair(p_instance, other_instance);
		pair_allocator.free(pair);
	}

	if ((1 << p_instance->base_type) & RSE::INSTANCE_GEOMETRY_MASK) {
		p_instance->scenario->indexers[Scenario::INDEXER_GEOMETRY].remove(p_instance->indexer_id);
	} else {
		p_instance->scenario->indexers[Scenario::INDEXER_VOLUMES].remove(p_instance->indexer_id);
	}

	p_instance->indexer_id = DynamicBVH::ID();

	//replace this by last
	int32_t swap_with_index = p_instance->scenario->instance_data.size() - 1;
	if (swap_with_index != p_instance->array_index) {
		Instance *swapped_instance = p_instance->scenario->instance_data[swap_with_index].instance;
		swapped_instance->array_index = p_instance->array_index; //swap
		p_instance->scenario->instance_data[p_instance->array_index] = p_instance->scenario->instance_data[swap_with_index];
		p_instance->scenario->instance_aabbs[p_instance->array_index] = p_instance->scenario->instance_aabbs[swap_with_index];

		if (swapped_instance->visibility_index != -1) {
			swapped_instance->scenario->instance_visibility[swapped_instance->visibility_index].array_index = swapped_instance->array_index;
		}

		for (Instance *E : swapped_instance->visibility_dependencies) {
			Instance *dep_instance = E;
			if (dep_instance != p_instance && dep_instance->array_index != -1) {
				dep_instance->scenario->instance_data[dep_instance->array_index].parent_array_index = swapped_instance->array_index;
			}
		}
	}

	// pop last
	p_instance->scenario->instance_data.pop_back();
	p_instance->scenario->instance_aabbs.pop_back();

	//uninitialize
	p_instance->array_index = -1;
	if ((1 << p_instance->base_type) & RSE::INSTANCE_GEOMETRY_MASK) {
		// Clear these now because the InstanceData containing the dirty flags is gone
		InstanceGeometryData *geom = static_cast<InstanceGeometryData *>(p_instance->base_data);
		ERR_FAIL_NULL(geom->geometry_instance);

		geom->geometry_instance->clear_light_instances();
		geom->geometry_instance->pair_reflection_probe_instances(nullptr, 0);
		geom->geometry_instance->pair_decal_instances(nullptr, 0);
		geom->geometry_instance->pair_voxel_gi_instances(nullptr, 0);
	}

	for (Instance *E : p_instance->visibility_dependencies) {
		Instance *dep_instance = E;
		if (dep_instance->array_index != -1) {
			dep_instance->scenario->instance_data[dep_instance->array_index].parent_array_index = -1;
			if ((1 << dep_instance->base_type) & RSE::INSTANCE_GEOMETRY_MASK) {
				dep_instance->scenario->instance_data[dep_instance->array_index].instance_geometry->set_parent_fade_alpha(1.0f);
			}
		}
	}

	_update_instance_visibility_dependencies(p_instance);
}

void RendererSceneCull::_update_instance_aabb(Instance *p_instance) const {
	AABB new_aabb;

	ERR_FAIL_COND(p_instance->base_type != RSE::INSTANCE_NONE && !p_instance->base.is_valid());

	switch (p_instance->base_type) {
		case RSE::INSTANCE_NONE: {
			// do nothing
		} break;
		case RSE::INSTANCE_MESH: {
			if (p_instance->custom_aabb) {
				new_aabb = *p_instance->custom_aabb;
			} else {
				new_aabb = RSG::mesh_storage->mesh_get_aabb(p_instance->base, p_instance->skeleton);
			}

		} break;

		case RSE::INSTANCE_MULTIMESH: {
			if (p_instance->custom_aabb) {
				new_aabb = *p_instance->custom_aabb;
			} else {
				new_aabb = RSG::mesh_storage->multimesh_get_aabb(p_instance->base);
			}

		} break;
		case RSE::INSTANCE_PARTICLES: {
			if (p_instance->custom_aabb) {
				new_aabb = *p_instance->custom_aabb;
			} else {
				new_aabb = RSG::particles_storage->particles_get_aabb(p_instance->base);
			}

		} break;
		case RSE::INSTANCE_PARTICLES_COLLISION: {
			new_aabb = RSG::particles_storage->particles_collision_get_aabb(p_instance->base);

		} break;
		case RSE::INSTANCE_FOG_VOLUME: {
			new_aabb = RSG::fog->fog_volume_get_aabb(p_instance->base);
		} break;
		case RSE::INSTANCE_VISIBLITY_NOTIFIER: {
			new_aabb = RSG::utilities->visibility_notifier_get_aabb(p_instance->base);
		} break;
		case RSE::INSTANCE_LIGHT: {
			new_aabb = RSG::light_storage->light_get_aabb(p_instance->base);

		} break;
		case RSE::INSTANCE_REFLECTION_PROBE: {
			new_aabb = RSG::light_storage->reflection_probe_get_aabb(p_instance->base);

		} break;
		case RSE::INSTANCE_DECAL: {
			new_aabb = RSG::texture_storage->decal_get_aabb(p_instance->base);

		} break;
		case RSE::INSTANCE_VOXEL_GI: {
			new_aabb = RSG::gi->voxel_gi_get_bounds(p_instance->base);

		} break;
		case RSE::INSTANCE_LIGHTMAP: {
			new_aabb = RSG::light_storage->lightmap_get_aabb(p_instance->base);

		} break;
		default: {
		}
	}

	if (p_instance->extra_margin) {
		new_aabb.grow_by(p_instance->extra_margin);
	}

	p_instance->aabb = new_aabb;
}

void RendererSceneCull::_update_instance_lightmap_captures(Instance *p_instance) const {
	bool first_set = p_instance->lightmap_sh.is_empty();
	p_instance->lightmap_sh.resize(9); //using SH
	p_instance->lightmap_target_sh.resize(9); //using SH
	Color *instance_sh = p_instance->lightmap_target_sh.ptrw();
	bool inside = false;
	Color accum_sh[9];
	float accum_blend = 0.0;

	InstanceGeometryData *geom = static_cast<InstanceGeometryData *>(p_instance->base_data);
	// Don't blend if only one lightmap affects the dynamic object.
	// This prevents ambient light from being pure black until the object has fully entered the LightmapGI's AABB.
	const bool use_blending = geom->lightmap_captures.size() >= 2;

	for (Instance *E : geom->lightmap_captures) {
		Instance *lightmap = E;

		bool interior = RSG::light_storage->lightmap_is_interior(lightmap->base);

		if (inside && !interior) {
			continue; //we are inside, ignore exteriors
		}

		Transform3D to_bounds = lightmap->transform.affine_inverse();
		Vector3 center = p_instance->transform.xform(p_instance->aabb.get_center()); //use aabb center

		Vector3 lm_pos = to_bounds.xform(center);

		AABB bounds = RSG::light_storage->lightmap_get_aabb(lightmap->base);

		Color sh[9];
		RSG::light_storage->lightmap_tap_sh_light(lightmap->base, lm_pos, sh);

		//rotate it
		Basis rot = lightmap->transform.basis.orthonormalized();
		for (int i = 0; i < 3; i++) {
			real_t csh[9];
			for (int j = 0; j < 9; j++) {
				csh[j] = sh[j][i];
			}
			rot.rotate_sh(csh);
			for (int j = 0; j < 9; j++) {
				sh[j][i] = csh[j];
			}
		}

		Vector3 inner_pos = ((lm_pos - bounds.position) / bounds.size) * 2.0 - Vector3(1.0, 1.0, 1.0);

		real_t blend = 1.0;
		if (use_blending) {
			blend = MAX(Math::abs(inner_pos.x), MAX(Math::abs(inner_pos.y), Math::abs(inner_pos.z)));
			// Make blend more rounded.
			blend = Math::lerp(inner_pos.length(), blend, blend);
			blend *= blend;
			blend = MAX(0.0, 1.0 - blend);
		}

		if (interior && !inside) {
			//do not blend, just replace
			for (int j = 0; j < 9; j++) {
				accum_sh[j] = sh[j] * blend;
			}
			accum_blend = blend;
			inside = true;
		} else {
			for (int j = 0; j < 9; j++) {
				accum_sh[j] += sh[j] * blend;
			}
			accum_blend += blend;
		}
	}

	if (accum_blend > 0.0) {
		for (int j = 0; j < 9; j++) {
			instance_sh[j] = accum_sh[j] / accum_blend;
			if (first_set) {
				p_instance->lightmap_sh.write[j] = instance_sh[j];
			}
		}
	}

	ERR_FAIL_NULL(geom->geometry_instance);
	geom->geometry_instance->set_lightmap_capture(p_instance->lightmap_sh.ptr());
}

void RendererSceneCull::_release_idle_shadow_views() {
	shadow_view_slots.set_count(RSG::light_storage->get_directional_shadow_view_count());
	const uint64_t frame = RSG::rasterizer->get_frame_number();
	for (int slot = shadow_view_slots.release_idle(frame); slot >= 0; slot = shadow_view_slots.release_idle(frame)) {
		RSG::light_storage->free_directional_shadow_view(slot);
		measured_turns[slot] = MeasuredTurns();
	}
}

bool RendererSceneCull::_shadow_turns_measured() const {
	// A CPU device's times say nothing, and what it draws is compared between launches.
	static const String env = OS::get_singleton()->get_environment("BERLENGA_SHADOW_TURNS");
	static const bool cpu_device = RSG::utilities->get_video_adapter_type() == RenderingDeviceEnums::DEVICE_TYPE_CPU;
	return env.is_empty() ? !cpu_device && GLOBAL_GET_CACHED(bool, "rendering/lights_and_shadows/directional_shadow/far_cascades_measured_turns") : env.to_int() != 0;
}

bool RendererSceneCull::viewport_wants_gpu_time(RID p_viewport) const {
	const MeasuredTurns &m = measured_turns[shadow_view_slots.find(p_viewport)];
	return m.on && m.viewport == p_viewport && RSG::rasterizer->get_frame_number() - m.frame <= 2;
}

void RendererSceneCull::viewport_set_gpu_time(RID p_viewport, uint64_t p_frame, float p_msec) {
	MeasuredTurns &m = measured_turns[shadow_view_slots.find(p_viewport)];
	if (!m.on || m.viewport != p_viewport) {
		return;
	}
	const bool tried = m.turns.is_trying();
	m.turns.frame_timed(p_frame, p_msec);
	if (tried && !m.turns.is_trying() && m.turns.is_measured()) {
		const ShadowTurns &t = m.turns;
		print_verbose(vformat("Kept shadow cascades: %.2f %.2f %.2f ms, drawn from frame %d, %d and %d on; the rest of four frames in a row %.2f %.2f %.2f %.2f ms.",
				t.get_cascade_msec(0), t.get_cascade_msec(1), t.get_cascade_msec(2), t.get_turn(0), t.get_turn(1), t.get_turn(2), t.get_slot_msec(0), t.get_slot_msec(1), t.get_slot_msec(2), t.get_slot_msec(3)));
	}
}

// The window a cached cascade takes for these light axes: the same arithmetic as the cached path of
// _light_instance_setup_directional_shadow, for a layer made ahead from a light that has turned.
struct CachedCascadeWindow {
	double unit = 0.0;
	int64_t units = 0;
	int64_t origin_x = 0;
	int64_t origin_y = 0;
	int64_t depth_step = 0;
	Projection projection;
	Transform3D transform;
};

static CachedCascadeWindow _cached_cascade_window(const Basis &p_basis, const Vector3 &p_center, real_t p_radius, real_t p_soft_angle, real_t p_pancake_size, real_t p_texture_size, int p_depth_slack) {
	CachedCascadeWindow w;
	const Vector3 x_vec = p_basis.get_column(Vector3::AXIS_X).normalized();
	const Vector3 y_vec = p_basis.get_column(Vector3::AXIS_Y).normalized();
	const Vector3 z_vec = p_basis.get_column(Vector3::AXIS_Z).normalized();
	const real_t z_min_cam = z_vec.dot(p_center) - p_radius;
	real_t expand = 0.0;
	if (p_soft_angle > 0.0) {
		const float z_range = (z_vec.dot(p_center) + p_radius + p_pancake_size) - z_min_cam;
		expand = Math::tan(Math::deg_to_rad(p_soft_angle * real_t(0.5))) * z_range; // The sun's angular radius.
	}
	const double r = double(p_radius) + double(expand);
	const double u = r * 4.0 / p_texture_size;
	const double cx = double(x_vec.x) * double(p_center.x) + double(x_vec.y) * double(p_center.y) + double(x_vec.z) * double(p_center.z);
	const double cy = double(y_vec.x) * double(p_center.x) + double(y_vec.y) * double(p_center.y) + double(y_vec.z) * double(p_center.z);
	w.unit = u;
	w.units = int64_t(Math::round(r * 2.0 / u));
	w.origin_x = int64_t(Math::floor((cx - r) / u + 0.5));
	w.origin_y = int64_t(Math::floor((cy - r) / u + 0.5));
	const real_t z_max = z_vec.dot(p_center) + p_radius + p_pancake_size;
	const real_t bias_range = z_max - z_min_cam;
	const double step = double(bias_range) * 0.25;
	const double cz = double(z_vec.x) * double(p_center.x) + double(z_vec.y) * double(p_center.y) + double(z_vec.z) * double(p_center.z);
	w.depth_step = int64_t(Math::ceil((cz + double(p_radius) + double(p_pancake_size)) / step)) + (p_depth_slack - 1) / 2;
	const double zm = double(w.depth_step) * step;
	const real_t z_range = real_t(double(bias_range) + double(p_depth_slack) * step);
	const double ox = (double(w.origin_x) + double(w.units) * 0.5) * w.unit;
	const double oy = (double(w.origin_y) + double(w.units) * 0.5) * w.unit;
	const real_t half = real_t(double(w.units) * w.unit * 0.5);
	w.projection.set_orthogonal(-half, half, -half, half, 0, z_range);
	w.transform.basis = p_basis;
	w.transform.origin = Vector3(real_t(double(x_vec.x) * ox + double(y_vec.x) * oy + double(z_vec.x) * zm),
			real_t(double(x_vec.y) * ox + double(y_vec.y) * oy + double(z_vec.y) * zm),
			real_t(double(x_vec.z) * ox + double(y_vec.z) * oy + double(z_vec.z) * zm));
	return w;
}

void RendererSceneCull::_light_instance_setup_directional_shadow(int p_shadow_index, uint32_t p_shadow_count, RID p_viewport, Instance *p_instance, const Transform3D p_cam_transform, const Projection &p_cam_projection, bool p_cam_orthogonal, bool p_cam_vaspect) {
	// For later tight culling, the light culler needs to know the details of the directional light.
	light_culler->prepare_directional_light(p_instance, p_shadow_index);

	InstanceLightData *light = static_cast<InstanceLightData *>(p_instance->base_data);
	if (!light->shadow_views[shadow_view_slot]) {
		light->shadow_views[shadow_view_slot] = memnew(InstanceLightData::ShadowView);
	}
	InstanceLightData::ShadowView *view = light->shadow_views[shadow_view_slot];
	if (view->holder != shadow_view_slots.get_holders(shadow_view_slot)) {
		// The slot was given back since, and its atlas and layers with it.
		*view = InstanceLightData::ShadowView();
		view->holder = shadow_view_slots.get_holders(shadow_view_slot);
	}

	Transform3D light_transform = p_instance->transform;
	light_transform.orthonormalize(); //scale does not count on lights

	real_t max_distance = p_cam_projection.get_z_far();
	real_t shadow_max = RSG::light_storage->light_get_param(p_instance->base, RSE::LIGHT_PARAM_SHADOW_MAX_DISTANCE);
	if (shadow_max > 0 && !p_cam_orthogonal) { //its impractical (and leads to unwanted behaviors) to set max distance in orthogonal camera
		max_distance = MIN(shadow_max, max_distance);
	}
	max_distance = MAX(max_distance, p_cam_projection.get_z_near() + 0.001);
	real_t min_distance = MIN(p_cam_projection.get_z_near(), max_distance);

	real_t pancake_size = RSG::light_storage->light_get_param(p_instance->base, RSE::LIGHT_PARAM_SHADOW_PANCAKE_SIZE);

	real_t range = max_distance - min_distance;

	int splits = 0;
	switch (RSG::light_storage->light_directional_get_shadow_mode(p_instance->base)) {
		case RSE::LIGHT_DIRECTIONAL_SHADOW_ORTHOGONAL:
			splits = 1;
			break;
		case RSE::LIGHT_DIRECTIONAL_SHADOW_PARALLEL_2_SPLITS:
			splits = 2;
			break;
		case RSE::LIGHT_DIRECTIONAL_SHADOW_PARALLEL_4_SPLITS:
			splits = 4;
			break;
	}

	real_t distances[5];

	distances[0] = min_distance;
	for (int i = 0; i < splits; i++) {
		distances[i + 1] = min_distance + RSG::light_storage->light_get_param(p_instance->base, RSE::LightParam(RSE::LIGHT_PARAM_SHADOW_SPLIT_1_OFFSET + i)) * range;
	};

	distances[splits] = max_distance;

	real_t texture_size = RSG::light_storage->get_directional_light_shadow_size(light->instance);

	bool overlap = RSG::light_storage->light_directional_get_blend_splits(p_instance->base);

	cull.shadow_count = p_shadow_index + 1;
	cull.shadows[p_shadow_index].cascade_count = splits;
	cull.shadows[p_shadow_index].drawn_cascades = (1u << splits) - 1;
	cull.shadows[p_shadow_index].light_instance = light->instance;
	cull.shadows[p_shadow_index].light_data = light;
	cull.shadows[p_shadow_index].view = view;
	cull.shadows[p_shadow_index].light_base = p_instance->base;
	cull.shadows[p_shadow_index].caster_mask = RSG::light_storage->light_get_shadow_caster_mask(p_instance->base);
	for (int i = 0; i < RendererSceneRender::MAX_DIRECTIONAL_LIGHT_CASCADES; i++) {
		cull.shadows[p_shadow_index].cascades[i].cached = false;
	}

	// The cascades kept in two parts (docs/ideas/shadow-caching.md): the near ones (near_cascades_cached) and those
	// from far_cascades_from on (far_cascades_cached).
	const int from = GLOBAL_GET_CACHED(int, "rendering/lights_and_shadows/directional_shadow/far_cascades_from");
	// Not for a reflection probe: each of its faces looks another way, so none would find a layer it can use.
	const bool can_cache = scene_render->supports_cached_shadows() && p_viewport.is_valid();
	const bool far_cached = from > 0 && can_cache && GLOBAL_GET_CACHED(bool, "rendering/lights_and_shadows/directional_shadow/far_cascades_cached");
	const bool near_cached = can_cache && GLOBAL_GET_CACHED(bool, "rendering/lights_and_shadows/directional_shadow/near_cascades_cached");
	const real_t turn_texels = GLOBAL_GET_CACHED(real_t, "rendering/lights_and_shadows/directional_shadow/cached_sun_turn_texels");
	const int depth_slack = MAX(1, GLOBAL_GET_CACHED(int, "rendering/lights_and_shadows/directional_shadow/cached_depth_slack_steps"));

	// The far cascades not on every frame: the last ones drawn kept, their matrices with them, while the
	// light has not turned, the camera is near where they were drawn from and nothing else drew into the atlas since (each
	// viewport has one of its own, ShadowViewSlots). They take turns, so no frame draws them all and the frame time stays level.
	// Where the renderer can draw what goes places (people, cars) into a kept cascade each frame, only what sways waits:
	// the first kept cascade (from swaying_casters_kept_from) is drawn on even frames and those after it on odd ones,
	// each on every second odd frame while four frames are short enough (far_cascades_kept_frames, KEPT_CASCADE_TIME).
	// Elsewhere the first, third.. on even frames and the second, fourth.. on odd ones. That is where they start: the
	// turns then go by the GPU's times (far_cascades_measured_turns).
	const uint64_t frame = Engine::get_singleton()->get_frames_drawn(); // As the casters' shadow_moved_frame.
	// Whose turn it is goes by the renderer's own counter, as the sky's alternate_frames: the engine's stands still over an
	// extra draw.
	const uint64_t drawn_frame = RSG::rasterizer->get_frame_number();
	const bool movers_apart = from > 0 && far_cached && near_cached && scene_render->supports_kept_cascade_movers() && GLOBAL_GET_CACHED(bool, "rendering/lights_and_shadows/directional_shadow/kept_cascades_draw_movers");
	const int kept_from = movers_apart ? MIN(from, MAX(GLOBAL_GET_CACHED(int, "rendering/lights_and_shadows/directional_shadow/swaying_casters_kept_from"), 1)) : from;
	const int far_frames = movers_apart && GLOBAL_GET_CACHED(int, "rendering/lights_and_shadows/directional_shadow/far_cascades_kept_frames") >= 4 && Engine::get_singleton()->get_process_step() * 4.0 <= KEPT_CASCADE_TIME ? 4 : 2;
	const bool every_other = GLOBAL_GET_CACHED(bool, "rendering/lights_and_shadows/directional_shadow/far_cascades_every_other_frame") && kept_from > 0;
	// The frames between two draws of a cascade.
	const auto draw_interval = [&](int p_cascade) {
		return !every_other || p_cascade < kept_from ? 1 : (p_cascade == kept_from ? 2 : far_frames);
	};

	// Staggered (cached_sun_turn_staggered): every cascade's hold is about the same angle, so a turning light would
	// redraw them all in one frame. Instead, while no cascade has to follow the light this frame, the one that has
	// turned furthest past half its hold follows it now, so the redraws spread over frames.
	// Spread (cached_sun_turn_spread_frames, more than 1): rather than drawn whole, the layer for the light's axes is
	// made a band of rows a frame into a spare layer while the old one is held (as Indiana Jones and the Great
	// Circle spreads its static shadow cache updates over frames, REAC 2025). The light's turn per frame is measured,
	// a build starts so it is done about when the old layer's hold runs out, and it is made for the axes the light
	// will have half a hold after that, so it lasts one and a half holds. One build starts per frame.
	int early_cascade = -1;
	int spread_cascade = -1;
	Basis spread_basis;
	const int spread_frames = GLOBAL_GET_CACHED(int, "rendering/lights_and_shadows/directional_shadow/cached_sun_turn_spread_frames");
	const Vector3 light_z = light_transform.basis.get_column(2).normalized();
	// The light's turn over the last frame (its sine, and the axis it turned about).
	const uint64_t turn_frame = Engine::get_singleton()->get_frames_drawn();
	if (light->turn_frame != turn_frame) {
		light->turn_rate = 0.0;
		if (light->turn_frame + 1 == turn_frame && light->turn_prev_z.dot(light_z) > 0.0) {
			const Vector3 c = light->turn_prev_z.cross(light_z);
			light->turn_rate = c.length();
			light->turn_axis = light->turn_rate > 0.0 ? c / light->turn_rate : Vector3();
		}
		light->turn_prev_z = light_z;
		light->turn_frame = turn_frame;
	}
	if (turn_texels > 0.0 && GLOBAL_GET_CACHED(bool, "rendering/lights_and_shadows/directional_shadow/cached_sun_turn_staggered")) {
		const bool spread = spread_frames > 1;
		real_t best = 1.0;
		bool forced = false;
		for (int i = 0; i < splits; i++) {
			const InstanceLightData::ShadowView::CachedCascade &cc = view->cached_cascades[i];
			if (!(i >= from ? far_cached : near_cached) || !cc.valid || cc.hold <= 0.0 || cc.build_layer >= 0) {
				continue;
			}
			const Vector3 held_z = cc.basis.get_column(2);
			const real_t ratio = held_z.dot(light_z) > 0.0 ? held_z.cross(light_z).length() / cc.hold : 2.0;
			// Spread, a band each time the cascade is drawn: start when the build would end as the hold runs out (or past half the hold if the light
			// is not turning steadily); else past half the hold.
			// A layer made ahead leads the light at first: the light has that much more to turn.
			const real_t behind = spread && held_z.cross(light_z).dot(light->turn_axis) < 0.0 ? -ratio : ratio;
			const real_t due = spread && light->turn_rate > 0.0 ? behind + real_t((spread_frames + 1) * draw_interval(i)) * light->turn_rate / cc.hold : ratio + 0.5;
			if (ratio > 1.0) {
				forced = true;
			} else if (due >= best) {
				best = due;
				early_cascade = i;
			}
		}
		if (spread && early_cascade >= 0) {
			spread_cascade = early_cascade;
			early_cascade = -1;
			const InstanceLightData::ShadowView::CachedCascade &cc = view->cached_cascades[spread_cascade];
			real_t ahead = 0.0;
			if (light->turn_rate > 0.0) {
				ahead = MIN(real_t((spread_frames + 1) * draw_interval(spread_cascade)) * light->turn_rate + cc.hold * 0.5, cc.hold * 2.0);
			}
			spread_basis = ahead > 0.0 ? Basis(light->turn_axis, Math::asin(MIN(ahead, real_t(1.0)))) * light_transform.basis : light_transform.basis;
		} else if (forced) {
			early_cascade = -1;
		}
	}

	for (int i = 0; i < splits; i++) {
		RENDER_TIMESTAMP("Cull DirectionalLight3D, Split " + itos(i));
		const bool cached = i >= from ? far_cached : near_cached;

		// setup a camera matrix for that range!
		Projection camera_matrix;

		real_t aspect = p_cam_projection.get_aspect();

		if (p_cam_orthogonal) {
			Vector2 vp_he = p_cam_projection.get_viewport_half_extents();

			camera_matrix.set_orthogonal(vp_he.y * 2.0, aspect, distances[(i == 0 || !overlap) ? i : i - 1], distances[i + 1], false);
		} else {
			real_t fov = p_cam_projection.get_fov(); //this is actually yfov, because set aspect tries to keep it
			camera_matrix.set_perspective(fov, aspect, distances[(i == 0 || !overlap) ? i : i - 1], distances[i + 1], true);
		}

		//obtain the frustum endpoints

		Vector3 endpoints[8]; // frustum plane endpoints
		bool res = camera_matrix.get_endpoints(p_cam_transform, endpoints);
		ERR_CONTINUE(!res);

		// obtain the light frustum ranges (given endpoints)

		Transform3D transform = light_transform; //discard scale and stabilize light

		real_t cached_radius = 0.0;
		bool start_build = false;
		if (cached) {
			// The window's size, rounded up to a 1/16384 step of its power of two (under a 1/8 texel across it), so the rounding of the endpoints
			// cannot change it from one frame to the next: a cached layer stays valid only at the same size.
			Vector3 c;
			for (int j = 0; j < 8; j++) {
				c += endpoints[j];
			}
			c /= 8.0;
			for (int j = 0; j < 8; j++) {
				cached_radius = MAX(cached_radius, c.distance_to(endpoints[j]));
			}
			cached_radius *= texture_size / (texture_size - 2.0);
			const double quantum = Math::pow(2.0, Math::floor(Math::log2(double(MAX(cached_radius, real_t(1e-6))))) - 14.0);
			cached_radius = real_t(Math::ceil(double(cached_radius) / quantum) * quantum);
			// The light's axes the layer was drawn with, held while the light has turned so little that a shadow
			// across the cascade's whole depth range moves under cached_sun_turn_texels of a texel (Unity HDRP's
			// cached shadow angle threshold, sized so it cannot show). Shading takes the light's true direction.
			const InstanceLightData::ShadowView::CachedCascade &cc = view->cached_cascades[i];
			const real_t soft_angle = RSG::light_storage->light_get_param(p_instance->base, RSE::LIGHT_PARAM_SIZE);
			const real_t expand = soft_angle > 0.0 ? Math::tan(Math::deg_to_rad(soft_angle * real_t(0.5))) * (cached_radius * 2.0 + pancake_size) : 0.0;
			const real_t texel = (cached_radius + expand) * 2.0 / texture_size;
			const real_t depth_range = (cached_radius * 2.0 + pancake_size) * 1.25;
			const real_t hold = turn_texels * texel / depth_range;
			// The angle from the sine (the cross product's length): a cosine this close to 1 is lost to float rounding.
			const Vector3 held_z = cc.basis.get_column(2);
			const Vector3 now_z = transform.basis.get_column(2);
			InstanceLightData::ShadowView::CachedCascade &ccw = view->cached_cascades[i];
			ccw.hold = hold;
			// A layer made ahead and finished takes over this frame (the plan swaps it in): its axes are the held ones.
			// While it is being made the old layer is held up to twice as long; past that it is dropped.
			const bool in_build = ccw.build_layer >= 0;
			const bool built = in_build && ccw.build_band >= ccw.build_bands;
			const Vector3 kept_z = built ? ccw.build_basis.get_column(2) : held_z;
			const real_t turned = kept_z.dot(now_z) > 0.0 ? kept_z.cross(now_z).length() : Math::PI;
			if (cc.valid && hold > 0.0 && i != early_cascade && (turned <= hold || (in_build && !built && turned <= hold * 2.0))) {
				transform.basis = built ? ccw.build_basis : cc.basis;
				start_build = i == spread_cascade;
			} else if (in_build) {
				ccw.build_layer = -1;
			}
		}

		Vector3 x_vec = transform.basis.get_column(Vector3::AXIS_X).normalized();
		Vector3 y_vec = transform.basis.get_column(Vector3::AXIS_Y).normalized();
		Vector3 z_vec = transform.basis.get_column(Vector3::AXIS_Z).normalized();
		//z_vec points against the camera, like in default opengl

		real_t x_min = 0.f, x_max = 0.f;
		real_t y_min = 0.f, y_max = 0.f;
		real_t z_min = 0.f, z_max = 0.f;

		// FIXME: z_max_cam is defined, computed, but not used below when setting up
		// ortho_camera. Commented out for now to fix warnings but should be investigated.
		real_t x_min_cam = 0.f, x_max_cam = 0.f;
		real_t y_min_cam = 0.f, y_max_cam = 0.f;
		real_t z_min_cam = 0.f;
		//real_t z_max_cam = 0.f;

		//real_t bias_scale = 1.0;
		//real_t aspect_bias_scale = 1.0;

		//used for culling

		for (int j = 0; j < 8; j++) {
			real_t d_x = x_vec.dot(endpoints[j]);
			real_t d_y = y_vec.dot(endpoints[j]);
			real_t d_z = z_vec.dot(endpoints[j]);

			if (j == 0 || d_x < x_min) {
				x_min = d_x;
			}
			if (j == 0 || d_x > x_max) {
				x_max = d_x;
			}

			if (j == 0 || d_y < y_min) {
				y_min = d_y;
			}
			if (j == 0 || d_y > y_max) {
				y_max = d_y;
			}

			if (j == 0 || d_z < z_min) {
				z_min = d_z;
			}
			if (j == 0 || d_z > z_max) {
				z_max = d_z;
			}
		}

		real_t radius = 0;
		real_t soft_shadow_expand = 0;
		Vector3 center;

		{
			//camera viewport stuff

			for (int j = 0; j < 8; j++) {
				center += endpoints[j];
			}
			center /= 8.0;

			//center=x_vec*(x_max-x_min)*0.5 + y_vec*(y_max-y_min)*0.5 + z_vec*(z_max-z_min)*0.5;

			for (int j = 0; j < 8; j++) {
				real_t d = center.distance_to(endpoints[j]);
				if (d > radius) {
					radius = d;
				}
			}

			radius *= texture_size / (texture_size - 2.0); //add a texel by each side
			if (cached) {
				radius = cached_radius;
			}

			z_min_cam = z_vec.dot(center) - radius;

			{
				float soft_shadow_angle = RSG::light_storage->light_get_param(p_instance->base, RSE::LIGHT_PARAM_SIZE);

				if (soft_shadow_angle > 0.0) {
					float z_range = (z_vec.dot(center) + radius + pancake_size) - z_min_cam;
					soft_shadow_expand = Math::tan(Math::deg_to_rad(soft_shadow_angle * 0.5f)) * z_range;

					x_max += soft_shadow_expand;
					y_max += soft_shadow_expand;

					x_min -= soft_shadow_expand;
					y_min -= soft_shadow_expand;
				}
			}

			// This trick here is what stabilizes the shadow (make potential jaggies to not move)
			// at the cost of some wasted resolution. Still, the quality increase is very well worth it.
			const real_t unit = (radius + soft_shadow_expand) * 4.0 / texture_size;
			x_max_cam = Math::snapped(x_vec.dot(center) + radius + soft_shadow_expand, unit);
			x_min_cam = Math::snapped(x_vec.dot(center) - radius - soft_shadow_expand, unit);
			y_max_cam = Math::snapped(y_vec.dot(center) + radius + soft_shadow_expand, unit);
			y_min_cam = Math::snapped(y_vec.dot(center) - radius - soft_shadow_expand, unit);
			if (cached) {
				// The same snapping in whole units counted in double, the window exactly `units` wide, so a move
				// of the camera moves it by whole texels and the cached layer can scroll with it.
				Cull::Shadow::Cascade &cascade = cull.shadows[p_shadow_index].cascades[i];
				const double r = double(radius) + double(soft_shadow_expand);
				const double u = r * 4.0 / texture_size;
				const double cx = double(x_vec.x) * double(center.x) + double(x_vec.y) * double(center.y) + double(x_vec.z) * double(center.z);
				const double cy = double(y_vec.x) * double(center.x) + double(y_vec.y) * double(center.y) + double(y_vec.z) * double(center.z);
				cascade.unit = u;
				cascade.units = int64_t(Math::round(r * 2.0 / u));
				cascade.origin_x = int64_t(Math::floor((cx - r) / u + 0.5));
				cascade.origin_y = int64_t(Math::floor((cy - r) / u + 0.5));
				x_min_cam = real_t(double(cascade.origin_x) * u);
				x_max_cam = real_t(double(cascade.origin_x + cascade.units) * u);
				y_min_cam = real_t(double(cascade.origin_y) * u);
				y_max_cam = real_t(double(cascade.origin_y + cascade.units) * u);
			}
		}

		//now that we know all ranges, we can proceed to make the light frustum planes, for culling octree

		Vector<Plane> light_frustum_planes;
		light_frustum_planes.resize(6);

		//right/left
		light_frustum_planes.write[0] = Plane(x_vec, x_max);
		light_frustum_planes.write[1] = Plane(-x_vec, -x_min);
		//top/bottom
		light_frustum_planes.write[2] = Plane(y_vec, y_max);
		light_frustum_planes.write[3] = Plane(-y_vec, -y_min);
		//near/far
		light_frustum_planes.write[4] = Plane(z_vec, z_max + 1e6);
		light_frustum_planes.write[5] = Plane(-z_vec, -z_min); // z_min is ok, since casters further than far-light plane are not needed

		// a pre pass will need to be needed to determine the actual z-near to be used

		z_max = z_vec.dot(center) + radius + pancake_size;
		// The depth range the depths are stored over, and the one the bias is sized by (the same unless cached).
		real_t z_range = z_max - z_min_cam;
		const real_t bias_range = z_range;
		Vector3 window_origin;
		if (cached) {
			// The near plane on a grid of quarter ranges along the light, the range cached_depth_slack_steps steps
			// longer than the receivers need: the near plane last used is kept while it still holds them (ahead of
			// the casters' pancake margin, its far end past the deepest receiver), so the stored depths hold while
			// the camera moves along the light by up to that many steps, not one.
			Cull::Shadow::Cascade &cascade = cull.shadows[p_shadow_index].cascades[i];
			const InstanceLightData::ShadowView::CachedCascade &ccd = view->cached_cascades[i];
			const double step = double(bias_range) * 0.25;
			const double cz = double(z_vec.x) * double(center.x) + double(z_vec.y) * double(center.y) + double(z_vec.z) * double(center.z);
			const double needed = cz + double(radius) + double(pancake_size);
			// A new near plane is set mid-slack, so the camera can move either way along the light before it changes.
			cascade.depth_step = int64_t(Math::ceil(needed / step));
			const int64_t first = cascade.depth_step;
			cascade.depth_step += (depth_slack - 1) / 2;
			const bool built = ccd.build_layer >= 0 && ccd.build_band >= ccd.build_bands;
			const int64_t last = built ? ccd.build_depth_step : ccd.depth_step;
			if ((built || ccd.valid) && transform.basis == (built ? ccd.build_basis : ccd.basis) && last >= first && double(last) * step <= needed + double(depth_slack) * step) {
				cascade.depth_step = last;
			}
			const double zm = double(cascade.depth_step) * step;
			z_max = real_t(zm);
			z_range = real_t(double(bias_range) + double(depth_slack) * step);
			const double ox = (double(cascade.origin_x) + double(cascade.units) * 0.5) * cascade.unit;
			const double oy = (double(cascade.origin_y) + double(cascade.units) * 0.5) * cascade.unit;
			window_origin = Vector3(real_t(double(x_vec.x) * ox + double(y_vec.x) * oy + double(z_vec.x) * zm),
					real_t(double(x_vec.y) * ox + double(y_vec.y) * oy + double(z_vec.y) * zm),
					real_t(double(x_vec.z) * ox + double(y_vec.z) * oy + double(z_vec.z) * zm));
		}

		{
			Projection ortho_camera;
			real_t half_x = (x_max_cam - x_min_cam) * 0.5;
			real_t half_y = (y_max_cam - y_min_cam) * 0.5;
			if (cached) {
				// From the window's width, not the difference of its far-off edges, so it is the same every frame.
				const Cull::Shadow::Cascade &cascade = cull.shadows[p_shadow_index].cascades[i];
				half_x = half_y = real_t(double(cascade.units) * cascade.unit * 0.5);
			}

			ortho_camera.set_orthogonal(-half_x, half_x, -half_y, half_y, 0, z_range);

			Vector2 uv_scale(1.0 / (half_x * 2.0), 1.0 / (half_y * 2.0));

			Transform3D ortho_transform;
			ortho_transform.basis = transform.basis;
			ortho_transform.origin = cached ? window_origin : x_vec * (x_min_cam + half_x) + y_vec * (y_min_cam + half_y) + z_vec * z_max;

			cull.shadows[p_shadow_index].cascades[i].frustum = Frustum(light_frustum_planes);
			cull.shadows[p_shadow_index].cascades[i].projection = ortho_camera;
			cull.shadows[p_shadow_index].cascades[i].transform = ortho_transform;
			cull.shadows[p_shadow_index].cascades[i].zfar = z_range;
			cull.shadows[p_shadow_index].cascades[i].split = distances[i + 1];
			cull.shadows[p_shadow_index].cascades[i].shadow_texel_size = radius * 2.0 / texture_size;
			cull.shadows[p_shadow_index].cascades[i].bias_scale = bias_range;
			cull.shadows[p_shadow_index].cascades[i].range_begin = z_max;
			cull.shadows[p_shadow_index].cascades[i].uv_scale = uv_scale;
			// What samples this cascade: the view depths it covers, and those of the cascade before it that blend into
			// it. The soft shadows (a light with a size) blend over the whole cascade before (smoothstep from its near
			// split); the hard filter (and the mobile renderer) over its last tenth; without blend_splits none.
			cull.shadows[p_shadow_index].cascades[i].receiver_near = i == 0 ? 0.0 : (!overlap ? distances[i] : (RSG::light_storage->light_get_param(p_instance->base, RSE::LIGHT_PARAM_SIZE) > 0.0f ? distances[i - 1] : distances[i] * real_t(0.9)));
			cull.shadows[p_shadow_index].cascades[i].receiver_far = distances[i + 1];
			cull.shadows[p_shadow_index].cascades[i].soft_expand = soft_shadow_expand;
		}

		if (start_build) {
			// The layer for the light's present axes, made a band a frame into a texture of the light's pool that no
			// cascade holds or makes (the plan draws the bands).
			InstanceLightData::ShadowView::CachedCascade &ccw = view->cached_cascades[i];
			const CachedCascadeWindow w = _cached_cascade_window(spread_basis, center, radius, RSG::light_storage->light_get_param(p_instance->base, RSE::LIGHT_PARAM_SIZE), pancake_size, texture_size, depth_slack);
			ccw.build_layer = _cached_cascade_free_layer(view, -1);
			ccw.build_band = 0;
			ccw.build_bands = spread_frames;
			ccw.build_basis = spread_basis;
			ccw.build_projection = w.projection;
			ccw.build_transform = w.transform;
			ccw.build_depth_step = w.depth_step;
			ccw.build_unit_x = w.origin_x;
			ccw.build_unit_y = w.origin_y;
			ccw.build_units = w.units;
			ccw.build_unit = w.unit;
			ccw.build_size = Size2i();
			ccw.build_pages.clear();
		}
	}

	const Vector3 direction = light_transform.basis.get_column(2);
	const bool kept_masked = cull.receiver_mask_gpu && GLOBAL_GET_CACHED(bool, "rendering/lights_and_shadows/directional_shadow/cull_hidden_casters_kept_cascades");
	// How far the camera has turned since, in radians: two rotation matrices are 2 sqrt(2) sin(angle / 2) apart.
	const auto view_turn = [&p_cam_transform](const Basis &p_since) {
		real_t apart = 0.0;
		for (int r = 0; r < 3; r++) {
			apart += (p_since.rows[r] - p_cam_transform.basis.rows[r]).length_squared();
		}
		return real_t(2.0) * Math::asin(MIN(Math::sqrt(apart * real_t(0.125)), real_t(1.0)));
	};
	// A camera that turns goes on turning about as fast: the cascades drawn now allow for that.
	const real_t last_turn = frame - view->kept_view_frame == 1 ? view_turn(view->kept_view_basis) : real_t(0.0);
	const real_t kept_turn = CLAMP(last_turn * KEPT_CASCADE_TURN_AHEAD, KEPT_CASCADE_TURN, KEPT_CASCADE_TURN_MAX);
	// One that travels likewise, where the masks are the culling's own: a depth prepass shows too little of what a longer
	// move uncovers, and there a cascade the camera has moved past is drawn again.
	const real_t last_move = cull.receiver_mask_boxes && frame - view->kept_view_frame == 1 ? view->kept_view_origin.distance_to(p_cam_transform.origin) : real_t(0.0);
	view->kept_view_frame = frame;
	view->kept_view_basis = p_cam_transform.basis;
	view->kept_view_origin = p_cam_transform.origin;
	// What is kept holds only while each draw into the atlas since was this light's, for this viewport: in the shared one
	// (ShadowViewSlots::SHARED) others may have drawn over it, and a viewport may have drawn another world in between.
	const uint64_t atlas_draws = shadow_view_slots.get_draws(shadow_view_slot);
	if (view->atlas_draw + 1 != atlas_draws || view->atlas_viewport != p_viewport || p_viewport.is_null()) {
		for (InstanceLightData::ShadowView::KeptCascade &k : view->kept_cascades) {
			k.light_count = 0;
		}
	}
	view->atlas_draw = atlas_draws;
	view->atlas_viewport = p_viewport;
	MeasuredTurns &measured_view = measured_turns[shadow_view_slot];
	// Which turn each takes, counted in frames: by what it costs (ShadowTurns), or as said above.
	int turn_frames[RendererSceneRender::MAX_DIRECTIONAL_LIGHT_CASCADES] = {};
	int turn_first[RendererSceneRender::MAX_DIRECTIONAL_LIGHT_CASCADES] = {};
	const int kept_count = every_other ? MAX(splits - kept_from, 0) : 0;
	for (int turn = 0; turn < kept_count; turn++) {
		turn_frames[turn] = draw_interval(kept_from + turn);
		turn_first[turn] = !movers_apart ? (turn & 1) : (turn == 0 ? 0 : (turn_frames[turn] == 4 ? (turn * 2 - 1) & 3 : 1));
	}
	const bool measured = p_shadow_index == 0 && kept_count > 0 && kept_count <= ShadowTurns::MAX_CASCADES && p_viewport.is_valid() && !cull.rt_enabled && _shadow_turns_measured();
	if (measured) {
		if (measured_view.viewport != p_viewport || measured_view.light != light->instance) {
			measured_view = MeasuredTurns();
			measured_view.viewport = p_viewport;
			measured_view.light = light->instance;
		}
		measured_view.on = true;
		measured_view.frame = drawn_frame;
		measured_view.turns.set_cascades(kept_count, turn_frames, turn_first);
	} else if (p_shadow_index == 0 && measured_view.viewport == p_viewport) {
		measured_view = MeasuredTurns();
	}
	for (int i = kept_from; i < kept_from + kept_count; i++) {
		const int turn = i - kept_from;
		const int frames = turn_frames[turn];
		if (measured ? measured_view.turns.is_due(turn, drawn_frame) : int(drawn_frame % frames) == turn_first[turn]) {
			continue;
		}
		const InstanceLightData::ShadowView::KeptCascade &k = view->kept_cascades[i];
		// Its casters were culled to what the camera saw then, grown by k.move and k.turn: a camera that moved,
		// turned or zoomed out past them may see a point whose casters were left out.
		const bool looks_past = k.masked && (k.camera.distance_to(p_cam_transform.origin) > k.move || view_turn(k.camera_basis) > k.turn || k.camera_projection != p_cam_projection);
		// In the same rectangle of the atlas.
		const bool same_rect = k.light_count == p_shadow_count && k.light_index == p_shadow_index && k.splits == splits && k.texture_size == texture_size;
		const uint64_t age = frame - k.frame;
		if (age >= 1 && age < uint64_t(frames) && !k.redraw && same_rect && k.camera.distance_to(p_cam_transform.origin) <= KEPT_CASCADE_MOVE_MAX && k.direction.dot(direction) >= 0.99999985 && !looks_past) { // 0.03 degrees
			cull.shadows[p_shadow_index].drawn_cascades &= ~(1u << i);
		}
	}
	if (measured) {
		measured_view.turns.frame_drawn(drawn_frame, cull.shadows[p_shadow_index].drawn_cascades >> kept_from);
	}
	// The cascades kept in two parts (docs/ideas/shadow-caching.md): their still casters drawn into a layer of their
	// own only where those change or the window uncovers, what moves drawn over a copy of it each frame.
	// The distance of the view's corner over its depth: how far a turn moves what is seen there.
	const Vector2 view_slope = p_cam_orthogonal ? Vector2() : p_cam_projection.get_viewport_half_extents() / p_cam_projection.get_z_near();
	const real_t kept_reach = Math::sqrt(real_t(1.0) + view_slope.length_squared());
	for (int i = 0; i < splits; i++) {
		InstanceLightData::ShadowView::KeptCascade &k = view->kept_cascades[i];
		Cull::Shadow::Cascade &cascade = cull.shadows[p_shadow_index].cascades[i];
		cascade.cached_far = i >= from;
		cascade.cached = cascade.cached_far ? far_cached : near_cached;
		// A cascade kept for the next frame serves receivers that frame's camera may not see: only what is drawn
		// for this frame alone is culled to its receivers (a cached cascade's moving casters, not its still layer).
		cascade.masked = cull.receiver_mask && !(every_other && i >= kept_from);
		// The nearest cascade unmasked on the GPU by default: in the meadow it still lost a few lit blade tips
		// (docs/ideas/shadow-receiver-cull-fog.md, results), for a tenth of the cut.
		// A kept cascade's mask is grown by the camera's allowed move and turn until the next frame, at the far end of what
		// it covers, and marks what the nearer surfaces may uncover (shadow_receiver_mask.glsl); past them it is not kept
		// (above).
		const bool kept_next = every_other && i >= kept_from;
		// The turn it allows for: over the frames until it is drawn again.
		const real_t cascade_turn = MIN(kept_turn * real_t(MAX(draw_interval(i) - 1, 1)), KEPT_CASCADE_TURN_MAX);
		const real_t cascade_move = CLAMP(last_move * KEPT_CASCADE_TURN_AHEAD * real_t(MAX(draw_interval(i) - 1, 1)), KEPT_CASCADE_MOVE, KEPT_CASCADE_MOVE_MAX);
		cascade.in_turns = kept_next;
		cascade.receiver_grow = kept_next ? cascade_move + cascade_turn * cascade.receiver_far * kept_reach : real_t(0.0);
		cascade.receiver_move = kept_next ? cascade_move : real_t(0.0);
		if (kept_next) {
			// Nor may a point it covers then lie outside the view depths marked now.
			cascade.receiver_near = MAX(cascade.receiver_near - cascade.receiver_grow, real_t(0.0));
			cascade.receiver_far += cascade.receiver_grow;
		}
		if (cull.receiver_mask_boxes) {
			// The culling's own grids: whole instances and records alike, in every cascade (a box holds its blades' tips).
			cascade.masked = cull.receiver_mask_gpu && (!kept_next || kept_masked);
			if (kept_next && cascade.masked && (cull.shadows[p_shadow_index].drawn_cascades & (1u << i))) {
				cull.kept_receiver_grow = MAX(cull.kept_receiver_grow, cascade.receiver_grow);
			}
		}
		cascade.gpu_masked = cull.receiver_mask_boxes ? cascade.masked : cull.receiver_mask_gpu && (!kept_next || kept_masked) && i >= GLOBAL_GET_CACHED(int, "rendering/lights_and_shadows/directional_shadow/cull_hidden_casters_gpu_first_cascade");
		// PR 443's masked already covers a cached cascade's moving casters (its candidates); no separate pass.
		cascade.moving_masked = false;
		if (cull.shadows[p_shadow_index].drawn_cascades & (1u << i)) {
			k.projection = cascade.projection;
			k.transform = cascade.transform;
			k.zfar = cascade.zfar;
			k.split = cascade.split;
			k.shadow_texel_size = cascade.shadow_texel_size;
			k.bias_scale = cascade.bias_scale;
			k.range_begin = cascade.range_begin;
			k.uv_scale = cascade.uv_scale;
			k.frame = frame;
			k.texture_size = texture_size;
			k.light_count = cull.rt_enabled ? 0 : p_shadow_count; // Path tracing draws none.
			k.light_index = p_shadow_index;
			k.splits = splits;
			k.redraw = false;
			k.movers_saved = false;
			k.movers_drawn = false;
			k.camera = p_cam_transform.origin;
			k.camera_basis = p_cam_transform.basis;
			k.camera_projection = p_cam_projection;
			k.turn = cascade_turn;
			k.move = cascade_move;
			k.masked = cascade.gpu_masked;
			k.direction = direction;
		} else {
			cascade.projection = k.projection;
			cascade.transform = k.transform;
			cascade.zfar = k.zfar;
			cascade.split = k.split;
			cascade.shadow_texel_size = k.shadow_texel_size;
			cascade.bias_scale = k.bias_scale;
			cascade.range_begin = k.range_begin;
			cascade.uv_scale = k.uv_scale;
		}
		cascade.movers_apart = movers_apart && kept_next && cascade.cached;
		cascade.movers_since = MAX(k.frame, SHADOW_MOVER_FRAMES) - SHADOW_MOVER_FRAMES;
		cascade.movers_drawn_frame = k.frame;
	}
}

// A caster into a cached positional shadow: among the moving ones if it changed lately, is
// skinned or morphed, is particles or has an animated material; else among the still ones.
// The moving set's signature tells when one starts or stops moving.
// With a texel size (a cached cascade), a caster animated by its material alone (or by bone poses, _pose_sway()) whose vertices stay within
// vertex_motion_bound of rest counts as still when the most it can move between two frames (twice the bound)
// stays under half a texel: its cached shadow then differs from a redrawn one by less than the map resolves.
bool RendererSceneCull::_shadow_caster_moving(const Instance *p_instance, uint64_t p_frame, real_t p_texel_size) {
	const InstanceGeometryData *geom = static_cast<const InstanceGeometryData *>(p_instance->base_data);
	if (p_frame - p_instance->shadow_moved_frame < SHADOW_MOVING_FRAMES || p_instance->base_type == RSE::INSTANCE_PARTICLES || p_instance->mesh_instance.is_valid()) {
		return true;
	}
	if (!geom->material_is_animated && !_pose_sway(p_instance)) {
		return false;
	}
	return !(p_instance->vertex_motion_bound >= 0.0f && p_texel_size > 0.0 && 4.0 * p_instance->vertex_motion_bound < p_texel_size);
}

// A caster that goes places (it moved since that frame, is skinned, or is particles or a crowd), not one that sways where
// it stands: a cascade kept for some frames draws it on each of them.
bool RendererSceneCull::_shadow_caster_goes_places(const Instance *p_instance, uint64_t p_since) {
	return p_instance->shadow_moved_frame > p_since || p_instance->base_type == RSE::INSTANCE_PARTICLES || p_instance->mesh_instance.is_valid() || (p_instance->base_type == RSE::INSTANCE_MULTIMESH && RSG::mesh_storage->multimesh_is_animation_playing(p_instance->base));
}

void RendererSceneCull::_shadow_caster_push(RendererSceneRender::RenderShadowData &p_shadow_data, Instance *p_instance, InstanceLightData *r_light, uint64_t &r_moving_signature, RigidShadowPass *p_rigid) {
	const InstanceGeometryData *geom = static_cast<InstanceGeometryData *>(p_instance->base_data);
	// A MultiMesh whose records pick their own form by range: what the lamp's kept shadow holds of it follows the camera.
	const InstanceVisibilityData *records = nullptr;
	if (p_instance->visibility_index >= 0 && p_instance->scenario) {
		const InstanceVisibilityData &vd = p_instance->scenario->instance_visibility[p_instance->visibility_index];
		records = vd.record_slack > 0.0f ? &vd : nullptr;
	}
	// A renderer that draws no cached shadow gets every caster as one set.
	if (!positional_shadows_cached) {
		p_shadow_data.instances.push_back(geom->geometry_instance);
		if (records) {
			r_light->record_casters.insert(p_instance, *records);
		}
		return;
	}
	bool first_in_pass = true;
	const bool moving = p_rigid ? _rigid_caster_moving(*p_rigid, p_instance, first_in_pass) : _shadow_caster_moving(p_instance, Engine::get_singleton()->get_frames_drawn());
	if (moving) {
		// a sum, so the order the culling meets them in (it changes as they move) does not count
		r_moving_signature += hash_murmur3_one_64(p_instance->self.get_id());
		if (!_small_moving_caster(p_instance)) {
			p_shadow_data.dynamic_instances.push_back(geom->geometry_instance);
		}
	} else {
		p_shadow_data.instances.push_back(geom->geometry_instance);
		if (records) {
			r_light->record_casters.insert(p_instance, *records);
		}
		// Once per update: which of a cube's faces a still caster falls in can flicker with rounding where its box
		// touches a face's edge (where it adds nothing to that face), so the set of still casters is the light's.
		if (p_rigid && first_in_pass) {
			p_rigid->still_signature += hash_murmur3_one_64(p_instance->self.get_id());
		}
	}
}

// A moving caster too small on screen to matter in a lamp's shadow is left out of it, as Unreal culls shadow casters
// under r.Shadow.RadiusThreshold (the bounding sphere's screen radius, its ComputeBoundsScreenRadiusSquared; 0.01 at
// Epic scalability, 0.04-0.06 below). Only the moving casters, redrawn each update for this camera: the cached still
// part outlives the camera it was drawn for, so it keeps every caster. Off (0) by default: it drops small shadows.
bool RendererSceneCull::_small_moving_caster(const Instance *p_instance) const {
	const SmallCasterCull &c = small_caster_cull;
	if (c.min_radius <= 0.0 || c.screen_multiple <= 0.0) {
		return false;
	}
	const real_t radius = p_instance->transformed_aabb.size.length() * 0.5;
	const real_t screen = c.orthogonal ? c.screen_multiple * radius : c.screen_multiple * radius / MAX(c.eye.distance_to(p_instance->transformed_aabb.get_center()), (real_t)1.0);
	return screen < c.min_radius;
}

// Rigid shadow reuse (docs/ideas/rigid-shadow-reuse.md). A positional shadow map is drawn in the light's own space (a
// spot light's frustum, an omni light's cube faces turn with it): a still caster's part of it depends only on the
// caster's transform relative to the light. When the light and its casters move together (a level slid under a still
// camera, a vehicle carrying its lamps, an origin shift), that part is the same and is kept, where Unreal's and HDRP's
// shadow caches drop it on any light move.
bool RendererSceneCull::_rigid_reuse_enabled() {
	return GLOBAL_GET_CACHED(bool, "rendering/lights_and_shadows/positional_shadow/rigid_motion_reuse");
}

// p_texel_per_uv: a texel's size per metre from the light, over the texel's size in the atlas' UV (a spot light's
// frustum, twice the tangent of its half angle; an omni light's cube, drawn at half the atlas slot, 4).
bool RendererSceneCull::_rigid_shadow_pass_begin(RigidShadowPass &r_pass, Instance *p_light_instance, const Transform3D &p_light_transform, RID p_shadow_atlas, real_t p_texel_per_uv, real_t p_z_near) {
	if (!scene_render->supports_cached_shadows() || !_rigid_reuse_enabled()) {
		return false;
	}
	InstanceLightData *light = static_cast<InstanceLightData *>(p_light_instance->base_data);
	const real_t texel_uv = RSG::light_storage->shadow_atlas_get_light_texel_size(p_shadow_atlas, light->instance);
	if (texel_uv <= 0.0) {
		return false; // no slot to size the tolerance by: the casters' own moves decide, as without the setting
	}
	r_pass.light = light;
	r_pass.to_light = p_light_transform.affine_inverse();
	r_pass.light_origin = p_light_transform.origin;
	r_pass.texel_per_m = texel_uv * p_texel_per_uv;
	r_pass.z_near = p_z_near;
	r_pass.frame = Engine::get_singleton()->get_frames_drawn();
	r_pass.light_moved_frame = p_light_instance->shadow_moved_frame;
	r_pass.pass = ++rigid_shadow_passes;
	r_pass.still_signature = 0;
	return true;
}

// Among this light's moving casters: animated (particles, skinned or morphed, an animated material), or moved relative
// to the light lately. Moved relative to it: some point of the caster is further than a quarter texel (at the caster's
// nearest distance from the light) from where it was drawn into the still casters' part, or from where it was at its
// last such move. Its world motion does not count: sliding along with the light is no move.
bool RendererSceneCull::_rigid_caster_moving(RigidShadowPass &p_pass, Instance *p_instance, bool &r_first_in_pass) {
	const InstanceGeometryData *geom = static_cast<const InstanceGeometryData *>(p_instance->base_data);
	r_first_in_pass = true;
	if (p_instance->base_type == RSE::INSTANCE_PARTICLES || p_instance->mesh_instance.is_valid() || geom->material_is_animated) {
		return true;
	}
	const uint64_t frame = p_pass.frame;
	bool inserted = false;
	InstanceLightData::RigidRelation *e = p_pass.light->rigid_relations.getptr(p_instance);
	if (!e) {
		e = &p_pass.light->rigid_relations.insert(p_instance, InstanceLightData::RigidRelation())->value;
		inserted = true;
	}
	r_first_in_pass = e->seen_pass != p_pass.pass;
	e->seen_pass = p_pass.pass;
	if (e->seen_frame == frame) {
		return e->seen_moving;
	}
	const Transform3D rel = p_pass.to_light * p_instance->transform;
	if (inserted) {
		// First met: if either moved in the world lately, how they moved relative to each other is not known.
		e->relation = rel;
		const bool recent = frame - p_instance->shadow_moved_frame < SHADOW_MOVING_FRAMES || frame - p_pass.light_moved_frame < SHADOW_MOVING_FRAMES;
		e->moved_frame = recent ? frame : UINT64_MAX;
	} else {
		// The most a point of it moved: the origin's move, plus the axes' change times the furthest local corner.
		real_t axes = 0.0;
		for (int i = 0; i < 3; i++) {
			axes += (rel.basis.rows[i] - e->relation.basis.rows[i]).length_squared();
		}
		const AABB &local = p_instance->aabb;
		const real_t reach = (local.position.abs().max(local.get_end().abs())).length();
		const real_t moved = (rel.origin - e->relation.origin).length() + Math::sqrt(axes) * reach;
		// nearest distance from the light: its texels are smallest there
		const Vector3 nearest = p_pass.light_origin.clamp(p_instance->transformed_aabb.position, p_instance->transformed_aabb.get_end());
		const real_t distance = MAX(nearest.distance_to(p_pass.light_origin), p_pass.z_near);
		// Below what the transforms themselves resolve, a change is their rounding, not a move: the relation comes from
		// two world transforms, each rounded to a few units in the last place of its own size (it matters for a caster
		// right at the light, a lamp's housing, where a quarter texel is a few hundredths of a millimetre).
		const real_t rounding = 8.0 * std::numeric_limits<real_t>::epsilon() * (p_pass.light_origin.length() + p_instance->transform.origin.length() + reach);
		if (moved > MAX(0.25 * p_pass.texel_per_m * distance, rounding)) {
			e->relation = rel;
			e->moved_frame = frame;
		}
	}
	e->seen = rel;
	e->seen_frame = frame;
	e->seen_moving = e->moved_frame != UINT64_MAX && frame - e->moved_frame < SHADOW_MOVING_FRAMES;
	return e->seen_moving;
}

// A redrawn still casters' part holds its casters as they are this frame: their relations are measured from there on.
void RendererSceneCull::_rigid_shadow_pass_end(RigidShadowPass &p_pass, bool p_static_redraw) {
	if (!p_static_redraw) {
		return;
	}
	for (KeyValue<Instance *, InstanceLightData::RigidRelation> &kv : p_pass.light->rigid_relations) {
		InstanceLightData::RigidRelation &e = kv.value;
		if (e.seen_frame == p_pass.frame && !e.seen_moving) {
			e.relation = e.seen;
		}
	}
}

// Whether a cached positional shadow's still casters' part must be drawn again. With rigid reuse, by the set of still
// casters itself (a moving caster entering or leaving the light leaves it as it was); else by the set of moving ones.
bool RendererSceneCull::_static_shadow_changed(InstanceLightData *p_light, uint64_t p_moving_signature, const RigidShadowPass *p_rigid) const {
	// The light keeps one still part for every viewport: another's eye may have picked other forms for it.
	const uint32_t record_signature = _lamp_record_signature(p_light);
	bool changed = p_light->static_shadow_dirty || record_signature != p_light->record_signature;
	p_light->record_signature = record_signature;
	if (p_rigid) {
		changed = changed || p_rigid->still_signature != p_light->still_signature;
		p_light->still_signature = p_rigid->still_signature;
	} else {
		changed = changed || p_moving_signature != p_light->moving_signature;
		p_light->still_signature = 0;
	}
	return changed;
}

// The first texture of a light's pool (LightStorage SHADOW_CACHE_POOL) that no cascade holds (but p_cascade, which is
// about to take one) and no layer being made ahead uses. One per cached cascade and one per layer being made, so the
// pool holds as many textures as the light's cascades use, instead of a fixed set per cascade.
int RendererSceneCull::_cached_cascade_free_layer(const InstanceLightData::ShadowView *p_view, int p_cascade) {
	uint32_t used = 0;
	for (int i = 0; i < 4; i++) {
		const InstanceLightData::ShadowView::CachedCascade &cc = p_view->cached_cascades[i];
		if (i != p_cascade && cc.valid) {
			used |= 1u << cc.layer;
		}
		if (cc.build_layer >= 0) {
			used |= 1u << cc.build_layer;
		}
	}
	for (int l = 0; l < 8; l++) {
		if (!(used & (1u << l))) {
			return l;
		}
	}
	return 0;
}

// A cached cascade's still layer this frame (docs/ideas/shadow-caching.md). The window moves by whole texels, so
// the layer last drawn scrolls across with it (Insomniac's CSM scrolling, Acton 2012) and, as Unreal's virtual shadow
// map pages, only the 128-texel pages newly uncovered or whose still casters changed are drawn again: each page keeps a
// signature of the still casters over it (instance and update version, summed). The whole layer is drawn when it is
// first made, its size, depth range, depth step, light axes or face culling changed, the window jumped past itself,
// or more than half the pages (or more than MAX_REDRAW_RECTS rectangles of them) need drawing.
void RendererSceneCull::_plan_cached_cascade(InstanceLightData::ShadowView *p_view, int p_cascade, const Cull::Shadow::Cascade &p_cascade_data, RID p_light_instance, RID p_light_base, const LocalVector<ShadowStillCaster> &p_still, RendererSceneRender::RenderShadowData &r_shadow_data) {
	static constexpr int64_t PAGE = 128;
	InstanceLightData::ShadowView::CachedCascade &cc = p_view->cached_cascades[p_cascade];
	if (!cc.valid) {
		// Drawn whole below: into a texture of the light's pool no other cascade holds or makes.
		cc.layer = _cached_cascade_free_layer(p_view, p_cascade);
	}
	r_shadow_data.cached = true;
	r_shadow_data.static_redraw = false;
	r_shadow_data.scroll = false;
	r_shadow_data.redraw_rect_count = 0;
	// Every still caster, for a layer drawn whole (here, or by the renderer when it has to make the layer).
	for (const ShadowStillCaster &sc : p_still) {
		r_shadow_data.instances.push_back(sc.geometry);
	}

	const Size2i size = RSG::light_storage->get_directional_light_cascade_size(p_light_instance);
	const bool reverse_cull = RSG::light_storage->light_get_reverse_cull_face_mode(p_light_base);
	const auto floor_div = [](int64_t a, int64_t b) -> int64_t { return a >= 0 ? a / b : -((-a + b - 1) / b); };

	// A layer made ahead for a turned light: dropped if what it was made for changed, else, once every band is
	// drawn, it takes over as the layer last drawn (its window, depth step and page signatures with it).
	if (cc.build_layer >= 0 && (!cc.valid || p_view->static_dirty || cc.size != size || cc.reverse_cull != reverse_cull || (cc.build_size != Size2i() && cc.build_size != size))) {
		cc.build_layer = -1;
	}
	if (cc.build_layer >= 0 && cc.build_band >= cc.build_bands) {
		const int64_t bpu_x = cc.build_units > 0 ? size.x / cc.build_units : 0;
		const int64_t bpu_y = cc.build_units > 0 ? size.y / cc.build_units : 0;
		cc.basis = cc.build_basis;
		cc.projection = cc.build_projection;
		cc.depth_step = cc.build_depth_step;
		cc.origin_x = cc.build_unit_x * bpu_x;
		cc.origin_y = cc.build_unit_y * bpu_y;
		cc.layer = cc.build_layer;
		cc.page_x = floor_div(cc.origin_x, PAGE);
		cc.page_y = floor_div(cc.origin_y, PAGE);
		cc.page_w = int(floor_div(cc.origin_x + size.x - 1, PAGE) - cc.page_x + 1);
		cc.page_h = int(floor_div(cc.origin_y + size.y - 1, PAGE) - cc.page_y + 1);
		cc.pages.resize(cc.build_pages.size());
		for (uint32_t n = 0; n < cc.build_pages.size(); n++) {
			cc.pages[n] = cc.build_pages[n];
		}
		if (cc.pages.size() != uint32_t(cc.page_w * cc.page_h)) {
			cc.valid = false;
		}
		cc.build_layer = -1;
	}
	r_shadow_data.copy_layer = cc.layer;
	r_shadow_data.build_layer = -1;

	const int64_t units = p_cascade_data.units;
	const int64_t per_unit_x = units > 0 ? size.x / units : 0;
	const int64_t per_unit_y = units > 0 ? size.y / units : 0;
	const bool pageable = per_unit_x > 0 && per_unit_y > 0 && per_unit_x * units == size.x && per_unit_y * units == size.y;
	const int64_t origin_x = p_cascade_data.origin_x * per_unit_x;
	const int64_t origin_y = p_cascade_data.origin_y * per_unit_y;
	const int64_t page_x = floor_div(origin_x, PAGE);
	const int64_t page_y = floor_div(origin_y, PAGE);
	const int page_w = pageable ? int(floor_div(origin_x + size.x - 1, PAGE) - page_x + 1) : 1;
	const int page_h = pageable ? int(floor_div(origin_y + size.y - 1, PAGE) - page_y + 1) : 1;

	// The still casters' signatures per page, and the pages each caster covers.
	thread_local LocalVector<uint64_t> pages;
	thread_local LocalVector<Rect2i> covers;
	pages.resize(page_w * page_h);
	for (uint64_t &pg : pages) {
		pg = 0;
	}
	covers.resize(p_still.size());
	const Basis &basis = p_cascade_data.transform.basis;
	const Vector3 x_vec = basis.get_column(0).normalized();
	const Vector3 y_vec = basis.get_column(1).normalized();
	const double texel_x = pageable ? p_cascade_data.unit / double(per_unit_x) : 1.0;
	const double texel_y = pageable ? p_cascade_data.unit / double(per_unit_y) : 1.0;
	for (uint32_t n = 0; n < p_still.size(); n++) {
		const ShadowStillCaster &sc = p_still[n];
		if (!pageable) {
			pages[0] += sc.signature;
			covers[n] = Rect2i(0, 0, 1, 1);
			continue;
		}
		const Vector3 center = sc.aabb.get_center();
		const Vector3 extent = sc.aabb.size * 0.5;
		const double lx = double(x_vec.x) * double(center.x) + double(x_vec.y) * double(center.y) + double(x_vec.z) * double(center.z);
		const double ly = double(y_vec.x) * double(center.x) + double(y_vec.y) * double(center.y) + double(y_vec.z) * double(center.z);
		const double ex = double(x_vec.abs().dot(extent));
		const double ey = double(y_vec.abs().dot(extent));
		// In texels of the light's plane, a texel wider either way for the rasteriser's rounding.
		const int64_t tx0 = MAX(int64_t(Math::floor((lx - ex) / texel_x)) - 1, origin_x);
		const int64_t tx1 = MIN(int64_t(Math::floor((lx + ex) / texel_x)) + 1, origin_x + size.x - 1);
		const int64_t ty0 = MAX(int64_t(Math::floor((ly - ey) / texel_y)) - 1, origin_y);
		const int64_t ty1 = MIN(int64_t(Math::floor((ly + ey) / texel_y)) + 1, origin_y + size.y - 1);
		if (tx0 > tx1 || ty0 > ty1) {
			covers[n] = Rect2i();
			continue;
		}
		const int px0 = int(floor_div(tx0, PAGE) - page_x);
		const int px1 = int(floor_div(tx1, PAGE) - page_x);
		const int py0 = int(floor_div(ty0, PAGE) - page_y);
		const int py1 = int(floor_div(ty1, PAGE) - page_y);
		covers[n] = Rect2i(px0, py0, px1 - px0 + 1, py1 - py0 + 1);
		for (int py = py0; py <= py1; py++) {
			for (int px = px0; px <= px1; px++) {
				pages[py * page_w + px] += sc.signature;
			}
		}
	}

	bool whole = !cc.valid || p_view->static_dirty || cc.size != size || cc.projection != p_cascade_data.projection ||
			cc.basis != basis || cc.depth_step != p_cascade_data.depth_step || cc.reverse_cull != reverse_cull ||
			MAX(origin_x - cc.origin_x, cc.origin_x - origin_x) >= size.x || MAX(origin_y - cc.origin_y, cc.origin_y - origin_y) >= size.y;
	const bool moved = origin_x != cc.origin_x || origin_y != cc.origin_y;

	// A page is drawn again when some of its texels in the window were outside the window last drawn, or its
	// still casters' signature changed.
	thread_local LocalVector<uint8_t> dirty;
	dirty.resize(page_w * page_h);
	int dirty_count = 0;
	if (!whole) {
		for (int py = 0; py < page_h; py++) {
			for (int px = 0; px < page_w; px++) {
				const int64_t gx = page_x + px;
				const int64_t gy = page_y + py;
				bool d = true;
				if (pageable) {
					const int64_t ax = MAX(gx * PAGE, origin_x);
					const int64_t bx = MIN((gx + 1) * PAGE, origin_x + size.x);
					const int64_t ay = MAX(gy * PAGE, origin_y);
					const int64_t by = MIN((gy + 1) * PAGE, origin_y + size.y);
					const bool inside = ax >= cc.origin_x && bx <= cc.origin_x + size.x && ay >= cc.origin_y && by <= cc.origin_y + size.y;
					const int64_t ox = gx - cc.page_x;
					const int64_t oy = gy - cc.page_y;
					if (inside && ox >= 0 && oy >= 0 && ox < cc.page_w && oy < cc.page_h) {
						d = cc.pages[oy * cc.page_w + ox] != pages[py * page_w + px];
					}
				} else {
					d = moved || cc.pages.size() != 1 || cc.pages[0] != pages[0];
				}
				dirty[py * page_w + px] = d;
				dirty_count += d ? 1 : 0;
			}
		}
		if (!pageable && dirty_count > 0) {
			whole = true;
		}
	}

	// The dirty pages as rectangles: runs along each row, a run joined to the rectangle above it when they match.
	int rect_count = 0;
	Rect2i rects[RendererSceneRender::RenderShadowData::MAX_REDRAW_RECTS];
	if (!whole && dirty_count > 0 && dirty_count * 2 <= page_w * page_h) {
		for (int py = 0; py < page_h && !whole; py++) {
			for (int px = 0; px < page_w; px++) {
				if (!dirty[py * page_w + px]) {
					continue;
				}
				int run = px;
				while (run + 1 < page_w && dirty[py * page_w + run + 1]) {
					run++;
				}
				bool joined = false;
				for (int r = 0; r < rect_count; r++) {
					if (rects[r].position.x == px && rects[r].size.x == run - px + 1 && rects[r].position.y + rects[r].size.y == py) {
						rects[r].size.y++;
						joined = true;
						break;
					}
				}
				if (!joined) {
					if (rect_count == RendererSceneRender::RenderShadowData::MAX_REDRAW_RECTS) {
						whole = true;
						break;
					}
					rects[rect_count++] = Rect2i(px, py, run - px + 1, 1);
				}
				px = run;
			}
		}
	} else if (dirty_count > 0) {
		whole = true;
	}

	if (whole) {
		r_shadow_data.static_redraw = true;
		r_shadow_data.cache_layer = cc.layer;
	} else if (moved || rect_count > 0) {
		// Scrolled within its own layer: what both windows share moved by the window's move (the renderer goes through
		// a scratch texture), so a cascade holds one texture, not two it flips between.
		r_shadow_data.cache_layer = cc.layer;
		if (moved) {
			const int64_t ax = MAX(origin_x, cc.origin_x);
			const int64_t ay = MAX(origin_y, cc.origin_y);
			const int64_t bx = MIN(origin_x, cc.origin_x) + size.x;
			const int64_t by = MIN(origin_y, cc.origin_y) + size.y;
			r_shadow_data.scroll = true;
			r_shadow_data.copy_from = Point2i(int(ax - cc.origin_x), int(ay - cc.origin_y));
			r_shadow_data.copy_to = Point2i(int(ax - origin_x), int(ay - origin_y));
			r_shadow_data.copy_size = Size2i(int(bx - ax), int(by - ay));
		}
		for (int r = 0; r < rect_count; r++) {
			// In texels of the layer, cut to the window.
			const int64_t x0 = MAX((page_x + rects[r].position.x) * PAGE, origin_x) - origin_x;
			const int64_t x1 = MIN((page_x + rects[r].position.x + rects[r].size.x) * PAGE, origin_x + size.x) - origin_x;
			const int64_t y0 = MAX((page_y + rects[r].position.y) * PAGE, origin_y) - origin_y;
			const int64_t y1 = MIN((page_y + rects[r].position.y + rects[r].size.y) * PAGE, origin_y + size.y) - origin_y;
			r_shadow_data.redraw_rects[r] = Rect2i(int(x0), int(y0), int(x1 - x0), int(y1 - y0));
			PagedArray<RenderGeometryInstance *> &out = r_shadow_data.redraw_instances[r];
			for (uint32_t n = 0; n < p_still.size(); n++) {
				if (covers[n].size.x > 0 && covers[n].intersects(rects[r])) {
					out.push_back(p_still[n].geometry);
				}
			}
		}
		r_shadow_data.redraw_rect_count = rect_count;
	} else {
		r_shadow_data.cache_layer = cc.layer;
	}

	if (cc.build_layer >= 0 && cc.build_band < cc.build_bands && cc.build_units > 0) {
		// One band of page rows of the layer being made, drawn from the light's new axes with the still casters
		// over it; each of its pages keeps the signature it was drawn with, so a page that changes before the
		// layer takes over is drawn again then.
		const int64_t bpu_x = size.x / cc.build_units;
		const int64_t bpu_y = size.y / cc.build_units;
		const int64_t bx = cc.build_unit_x * bpu_x;
		const int64_t by = cc.build_unit_y * bpu_y;
		const int64_t bpx = floor_div(bx, PAGE);
		const int64_t bpy = floor_div(by, PAGE);
		const int bpw = int(floor_div(bx + size.x - 1, PAGE) - bpx + 1);
		const int bph = int(floor_div(by + size.y - 1, PAGE) - bpy + 1);
		if (cc.build_band == 0) {
			cc.build_size = size;
			cc.build_row = 0;
			cc.build_pages.resize(bpw * bph);
			for (uint64_t &pg : cc.build_pages) {
				pg = 0;
			}
		}
		// The still casters' pages in the layer being made.
		thread_local LocalVector<Rect2i> build_covers;
		thread_local LocalVector<uint32_t> row_casters;
		build_covers.resize(p_still.size());
		row_casters.resize(bph);
		for (uint32_t &n : row_casters) {
			n = 0;
		}
		const Vector3 bx_vec = cc.build_basis.get_column(0).normalized();
		const Vector3 by_vec = cc.build_basis.get_column(1).normalized();
		const double btexel_x = cc.build_unit / double(bpu_x);
		const double btexel_y = cc.build_unit / double(bpu_y);
		for (uint32_t n = 0; n < p_still.size(); n++) {
			const ShadowStillCaster &sc = p_still[n];
			const Vector3 center = sc.aabb.get_center();
			const Vector3 extent = sc.aabb.size * 0.5;
			const double lx = double(bx_vec.x) * double(center.x) + double(bx_vec.y) * double(center.y) + double(bx_vec.z) * double(center.z);
			const double ly = double(by_vec.x) * double(center.x) + double(by_vec.y) * double(center.y) + double(by_vec.z) * double(center.z);
			const double ex = double(bx_vec.abs().dot(extent));
			const double ey = double(by_vec.abs().dot(extent));
			const int64_t tx0 = MAX(int64_t(Math::floor((lx - ex) / btexel_x)) - 1, bx);
			const int64_t tx1 = MIN(int64_t(Math::floor((lx + ex) / btexel_x)) + 1, bx + size.x - 1);
			const int64_t ty0 = MAX(int64_t(Math::floor((ly - ey) / btexel_y)) - 1, by);
			const int64_t ty1 = MIN(int64_t(Math::floor((ly + ey) / btexel_y)) + 1, by + size.y - 1);
			if (tx0 > tx1 || ty0 > ty1) {
				build_covers[n] = Rect2i();
				continue;
			}
			const int px0 = int(floor_div(tx0, PAGE) - bpx);
			const int px1 = int(floor_div(tx1, PAGE) - bpx);
			const int py0 = int(floor_div(ty0, PAGE) - bpy);
			const int py1 = int(floor_div(ty1, PAGE) - bpy);
			build_covers[n] = Rect2i(px0, py0, px1 - px0 + 1, py1 - py0 + 1);
			for (int py = py0; py <= py1; py++) {
				row_casters[py]++;
			}
		}
		// The band: the page rows from where the last one ended holding about an even share of what is left to
		// draw (casters over several rows count in each), so each frame draws about as much.
		const int r0 = MIN(cc.build_row, bph);
		int r1 = bph;
		const int left = cc.build_bands - cc.build_band;
		if (left > 1) {
			uint64_t remaining = 0;
			for (int py = r0; py < bph; py++) {
				remaining += row_casters[py];
			}
			const uint64_t share = (remaining + left - 1) / left;
			uint64_t sum = 0;
			r1 = r0;
			while (r1 < bph && (sum < share || r1 == r0)) {
				sum += row_casters[r1];
				r1++;
			}
			// Leave a row for each band still to come where there are rows enough.
			r1 = MIN(r1, MAX(r0 + 1, bph - (left - 1)));
		}
		cc.build_row = r1;
		const int64_t y0 = MAX((bpy + r0) * PAGE, by) - by;
		const int64_t y1 = MIN((bpy + r1) * PAGE, by + size.y) - by;
		if (y1 > y0 && cc.build_pages.size() == uint32_t(bpw * bph)) {
			for (uint32_t n = 0; n < p_still.size(); n++) {
				const Rect2i &cover = build_covers[n];
				const int py0 = MAX(cover.position.y, r0);
				const int py1 = MIN(cover.position.y + cover.size.y - 1, r1 - 1);
				if (cover.size.x <= 0 || py0 > py1) {
					continue;
				}
				r_shadow_data.build_instances.push_back(p_still[n].geometry);
				for (int py = py0; py <= py1; py++) {
					for (int px = cover.position.x; px < cover.position.x + cover.size.x; px++) {
						cc.build_pages[py * bpw + px] += p_still[n].signature;
					}
				}
			}
			r_shadow_data.build_layer = cc.build_layer;
			r_shadow_data.build_rect = Rect2i(0, int(y0), size.x, int(y1 - y0));
			r_shadow_data.build_projection = cc.build_projection;
			r_shadow_data.build_transform = cc.build_transform;
		}
		cc.build_band++;
		if (cc.build_row >= bph) {
			cc.build_band = cc.build_bands;
		}
	}

	cc.valid = true;
	cc.projection = p_cascade_data.projection;
	cc.basis = basis;
	cc.depth_step = p_cascade_data.depth_step;
	cc.size = size;
	cc.reverse_cull = reverse_cull;
	cc.origin_x = origin_x;
	cc.origin_y = origin_y;
	cc.layer = r_shadow_data.cache_layer;
	cc.page_x = page_x;
	cc.page_y = page_y;
	cc.page_w = page_w;
	cc.page_h = page_h;
	cc.pages.resize(pages.size());
	for (uint32_t n = 0; n < pages.size(); n++) {
		cc.pages[n] = pages[n];
	}
}

// The lamps whose shadow maps are drawn from a cube of faces (omni lights) or from one frustum (spot lights) look for their
// casters on every core, a lamp a job, as Unreal gathers shadow primitives (r.ParallelGatherShadowPrimitives): this
// reserves the lamp's shadow passes, on the render thread and in the lamps' order; _find_lamp_casters() fills them.
// False for the other lights, which _light_instance_update_shadow() looks through, and for a lamp with no pass left
// (r_full), which is tried again next frame.
bool RendererSceneCull::_lamp_shadow_begin(Instance *p_instance, RID p_shadow_atlas, bool &r_full) {
	r_full = false;
	const RSE::LightType type = RSG::light_storage->light_get_type(p_instance->base);
	const bool cube = type == RSE::LIGHT_OMNI && RSG::light_storage->light_omni_get_shadow_mode(p_instance->base) != RSE::LIGHT_OMNI_SHADOW_DUAL_PARABOLOID && RSG::light_storage->light_instances_can_render_shadow_cube();
	if (!cube && type != RSE::LIGHT_SPOT) {
		return false;
	}
	InstanceLightData *light = static_cast<InstanceLightData *>(p_instance->base_data);
	light->record_casters.clear();
	const uint32_t faces = cube ? 6 : 1;
	if (max_shadows_used + faces > MAX_UPDATE_SHADOWS) {
		r_full = true;
		return false;
	}

	if (lamp_shadow_jobs.size() == lamp_shadow_job_count) {
		lamp_shadow_jobs.push_back(LampShadowJob());
	}
	LampShadowJob &job = lamp_shadow_jobs[lamp_shadow_job_count++];
	job.instance = p_instance;
	job.transform = p_instance->transform;
	job.transform.orthonormalize(); //scale does not count on lights
	job.caster_mask = RSG::light_storage->light_get_shadow_caster_mask(p_instance->base);
	job.radius = RSG::light_storage->light_get_param(p_instance->base, RSE::LIGHT_PARAM_RANGE);
	job.faces = faces;
	job.first_pass = max_shadows_used;
	job.moving_signature = 0;
	job.animated_material_found = false;
	job.mesh_instances.clear();
	const real_t z_near = MIN(RendererLightStorage::LAMP_SHADOW_NEAR, job.radius);
	real_t texel_per_uv;
	if (cube) {
		job.projection.set_perspective(90, 1, z_near, job.radius);
		job.shadow_projection = job.projection;
		texel_per_uv = 4.0; // The cube is drawn at half the atlas slot: a face's 2 tangent units over half as many texels.
	} else {
		const real_t angle = RSG::light_storage->light_get_param(p_instance->base, RSE::LIGHT_PARAM_SPOT_ANGLE);
		job.projection.set_perspective(angle * 2.0, 1.0, z_near, job.radius);
		job.shadow_projection.set_perspective(angle * 2.0, 1.0, RSG::light_storage->shadow_atlas_get_spot_near(p_shadow_atlas, job.radius), job.radius);
		texel_per_uv = 2.0 * Math::tan(Math::deg_to_rad(angle));
	}
	job.rigid = _rigid_shadow_pass_begin(job.rigid_pass, p_instance, job.transform, p_shadow_atlas, texel_per_uv, z_near);
	max_shadows_used += faces;
	return true;
}

Transform3D RendererSceneCull::_lamp_face_transform(const LampShadowJob &p_job, uint32_t p_face) {
	if (p_job.faces == 1) {
		return p_job.transform;
	}
	static const Vector3 view_normals[6] = {
		Vector3(+1, 0, 0),
		Vector3(-1, 0, 0),
		Vector3(0, -1, 0),
		Vector3(0, +1, 0),
		Vector3(0, 0, +1),
		Vector3(0, 0, -1)
	};
	static const Vector3 view_up[6] = {
		Vector3(0, -1, 0),
		Vector3(0, -1, 0),
		Vector3(0, 0, -1),
		Vector3(0, 0, +1),
		Vector3(0, -1, 0),
		Vector3(0, -1, 0)
	};
	return p_job.transform * Transform3D().looking_at(view_normals[p_face], view_up[p_face]);
}

// One lamp's casters, on any thread: it writes the lamp's own data, job and shadow passes only. All of its casters, not
// only those the camera can see the shadow of: the still ones are kept drawn, and a tighter culling would leave them short.
void RendererSceneCull::_find_lamp_casters(uint32_t p_job, const LampCasterQuery *p_query) {
	LampShadowJob &job = lamp_shadow_jobs[p_job];

	struct CullCasters {
		RendererSceneCull *self;
		LampShadowJob &job;
		RendererSceneRender::RenderShadowData &shadow_data;
		uint32_t visible_layers;

		_FORCE_INLINE_ bool operator()(void *p_data) {
			Instance *instance = (Instance *)p_data;
			if (!instance->visible || !((1 << instance->base_type) & RSE::INSTANCE_GEOMETRY_MASK) || !(visible_layers & instance->layer_mask & job.caster_mask)) {
				return false;
			}
			const InstanceGeometryData *geom = static_cast<const InstanceGeometryData *>(instance->base_data);
			if (!geom->can_cast_shadows || (instance->base_type == RSE::INSTANCE_PARTICLES && RSG::particles_storage->particles_is_inactive(instance->base))) {
				return false;
			}
			if (geom->material_is_animated) {
				job.animated_material_found = true;
			}
			if (instance->mesh_instance.is_valid()) {
				job.mesh_instances.push_back(instance->mesh_instance);
			}
			self->_shadow_caster_push(shadow_data, instance, static_cast<InstanceLightData *>(job.instance->base_data), job.moving_signature, job.rigid ? &job.rigid_pass : nullptr);
			return false;
		}
	};

	for (uint32_t i = 0; i < job.faces; i++) {
		const Vector<Plane> planes = job.projection.get_projection_planes(_lamp_face_transform(job, i));
		const Vector<Vector3> points = Geometry3D::compute_convex_mesh_points(planes.ptr(), planes.size());
		CullCasters cull_casters = { this, job, render_shadow_data[job.first_pass + i], p_query->visible_layers };
		p_query->scenario->indexers[Scenario::INDEXER_GEOMETRY].convex_query(planes.ptr(), planes.size(), points.ptr(), points.size(), cull_casters);
	}
}

// Finds the casters of every lamp _lamp_shadow_begin() took, then ends their shadow passes in the lamps' order.
void RendererSceneCull::_update_lamp_shadows(Scenario *p_scenario, uint32_t p_visible_layers, RID p_viewport) {
	if (lamp_shadow_job_count == 0) {
		return;
	}
	RENDER_TIMESTAMP("Cull Lamp Shadows");
	LampCasterQuery query;
	query.scenario = p_scenario;
	query.visible_layers = p_visible_layers;
	if (lamp_shadow_job_count > 1 && p_scenario->instance_data.size() > thread_cull_threshold) {
		WorkerThreadPool::GroupID group_task = WorkerThreadPool::get_singleton()->add_template_group_task(this, &RendererSceneCull::_find_lamp_casters, (const LampCasterQuery *)&query, lamp_shadow_job_count, -1, true, SNAME("CullLampShadows"));
		WorkerThreadPool::get_singleton()->wait_for_group_task_completion(group_task);
	} else {
		for (uint32_t i = 0; i < lamp_shadow_job_count; i++) {
			_find_lamp_casters(i, &query);
		}
	}

	for (uint32_t i = 0; i < lamp_shadow_job_count; i++) {
		LampShadowJob &job = lamp_shadow_jobs[i];
		InstanceLightData *light = static_cast<InstanceLightData *>(job.instance->base_data);
		for (const RID &mesh_instance : job.mesh_instances) {
			RSG::mesh_storage->mesh_instance_check_for_update(mesh_instance);
		}
		const RigidShadowPass *rigid = job.rigid ? &job.rigid_pass : nullptr;
		const bool static_redraw = _static_shadow_changed(light, job.moving_signature, rigid);
		if (rigid) {
			_rigid_shadow_pass_end(job.rigid_pass, static_redraw);
		}
		light->static_shadow_dirty = false;
		light->moving_signature = job.moving_signature;
		perf_feature_add(PERF_LAMP_LAYERS_TOTAL, job.faces);
		perf_feature_add(PERF_LAMP_LAYERS_KEPT_TOTAL, static_redraw ? 0 : job.faces);
		for (uint32_t j = 0; j < job.faces; j++) {
			RSG::light_storage->light_instance_set_shadow_transform(light->instance, job.shadow_projection, _lamp_face_transform(job, j), job.radius, 0, j, 0);
			RendererSceneRender::RenderShadowData &shadow_data = render_shadow_data[job.first_pass + j];
			shadow_data.light = light->instance;
			shadow_data.pass = j;
			shadow_data.cached = true;
			shadow_data.static_redraw = static_redraw;
		}
		if (job.animated_material_found) {
			light->make_shadow_dirty_moving();
		}
		_lamp_records_drawn(light, p_viewport);
	}
	RSG::mesh_storage->update_mesh_instances();
	lamp_shadow_job_count = 0;
}

bool RendererSceneCull::_light_instance_update_shadow(Instance *p_instance, Scenario *p_scenario, uint32_t p_visible_layers) {
	InstanceLightData *light = static_cast<InstanceLightData *>(p_instance->base_data);

	Transform3D light_transform = p_instance->transform;
	light_transform.orthonormalize(); //scale does not count on lights

	bool animated_material_found = false;
	light->record_casters.clear();

	switch (RSG::light_storage->light_get_type(p_instance->base)) {
		case RSE::LIGHT_DIRECTIONAL: {
		} break;
		case RSE::LIGHT_OMNI: {
			RSE::LightOmniShadowMode shadow_mode = RSG::light_storage->light_omni_get_shadow_mode(p_instance->base);

			if (shadow_mode == RSE::LIGHT_OMNI_SHADOW_DUAL_PARABOLOID || !RSG::light_storage->light_instances_can_render_shadow_cube()) {
				if (max_shadows_used + 2 > MAX_UPDATE_SHADOWS) {
					return true;
				}
				for (int i = 0; i < 2; i++) {
					//using this one ensures that raster deferred will have it
					RENDER_TIMESTAMP("Cull OmniLight3D Shadow Paraboloid, Half " + itos(i));

					real_t radius = RSG::light_storage->light_get_param(p_instance->base, RSE::LIGHT_PARAM_RANGE);

					real_t z = i == 0 ? -1 : 1;
					Vector<Plane> planes;
					planes.resize(6);
					planes.write[0] = light_transform.xform(Plane(Vector3(0, 0, z), radius));
					planes.write[1] = light_transform.xform(Plane(Vector3(1, 0, z).normalized(), radius));
					planes.write[2] = light_transform.xform(Plane(Vector3(-1, 0, z).normalized(), radius));
					planes.write[3] = light_transform.xform(Plane(Vector3(0, 1, z).normalized(), radius));
					planes.write[4] = light_transform.xform(Plane(Vector3(0, -1, z).normalized(), radius));
					planes.write[5] = light_transform.xform(Plane(Vector3(0, 0, -z), 0));

					instance_shadow_cull_result.clear();

					Vector<Vector3> points = Geometry3D::compute_convex_mesh_points(&planes[0], planes.size());

					struct CullConvex {
						PagedArray<Instance *> *result;
						_FORCE_INLINE_ bool operator()(void *p_data) {
							Instance *p_instance = (Instance *)p_data;
							result->push_back(p_instance);
							return false;
						}
					};

					CullConvex cull_convex;
					cull_convex.result = &instance_shadow_cull_result;

					p_scenario->indexers[Scenario::INDEXER_GEOMETRY].convex_query(planes.ptr(), planes.size(), points.ptr(), points.size(), cull_convex);

					RendererSceneRender::RenderShadowData &shadow_data = render_shadow_data[max_shadows_used++];

					if (!light->is_shadow_update_full()) {
						light_culler->cull_regular_light(instance_shadow_cull_result);
					}

					for (int j = 0; j < (int)instance_shadow_cull_result.size(); j++) {
						Instance *instance = instance_shadow_cull_result[j];
						const bool is_inactive_particle = (instance->base_type == RSE::INSTANCE_PARTICLES) && RSG::particles_storage->particles_is_inactive(instance->base);
						if (!instance->visible || !((1 << instance->base_type) & RSE::INSTANCE_GEOMETRY_MASK) || !static_cast<InstanceGeometryData *>(instance->base_data)->can_cast_shadows || !(p_visible_layers & instance->layer_mask & RSG::light_storage->light_get_shadow_caster_mask(p_instance->base)) || is_inactive_particle) {
							continue;
						} else {
							if (static_cast<InstanceGeometryData *>(instance->base_data)->material_is_animated) {
								animated_material_found = true;
							}

							if (instance->mesh_instance.is_valid()) {
								RSG::mesh_storage->mesh_instance_check_for_update(instance->mesh_instance);
							}
						}

						shadow_data.instances.push_back(static_cast<InstanceGeometryData *>(instance->base_data)->geometry_instance);
					}

					RSG::mesh_storage->update_mesh_instances();

					RSG::light_storage->light_instance_set_shadow_transform(light->instance, Projection(), light_transform, radius, 0, i, 0);
					shadow_data.light = light->instance;
					shadow_data.pass = i;
				}
			}
		} break;
		case RSE::LIGHT_SPOT: {
			// _lamp_shadow_begin()
		} break;
		case RSE::LIGHT_AREA: {
			if (max_shadows_used + 1 > MAX_UPDATE_SHADOWS) {
				return true;
			}
			RENDER_TIMESTAMP("Cull AreaLight3D Shadow Paraboloid");

			real_t radius = RSG::light_storage->light_get_param(p_instance->base, RSE::LIGHT_PARAM_RANGE);
			Vector2 half_size = RSG::light_storage->light_area_get_size(p_instance->base) / 2.0;

			real_t z = -1;
			Vector<Plane> planes;
			planes.resize(6);
			planes.write[0] = light_transform.xform(Plane(Vector3(0, 0, z), radius));
			planes.write[1] = light_transform.xform(Plane(Vector3(1, 0, 0).normalized(), radius + half_size.x));
			planes.write[2] = light_transform.xform(Plane(Vector3(-1, 0, 0).normalized(), radius + half_size.x));
			planes.write[3] = light_transform.xform(Plane(Vector3(0, 1, 0).normalized(), radius + half_size.y));
			planes.write[4] = light_transform.xform(Plane(Vector3(0, -1, 0).normalized(), radius + half_size.y));
			planes.write[5] = light_transform.xform(Plane(Vector3(0, 0, -z), 0));

			instance_shadow_cull_result.clear();

			Vector<Vector3> points = Geometry3D::compute_convex_mesh_points(&planes[0], planes.size());

			struct CullConvex {
				PagedArray<Instance *> *result;
				_FORCE_INLINE_ bool operator()(void *p_data) {
					Instance *p_instance = (Instance *)p_data;
					result->push_back(p_instance);
					return false;
				}
			};

			CullConvex cull_convex;
			cull_convex.result = &instance_shadow_cull_result;

			p_scenario->indexers[Scenario::INDEXER_GEOMETRY].convex_query(planes.ptr(), planes.size(), points.ptr(), points.size(), cull_convex);

			RendererSceneRender::RenderShadowData &shadow_data = render_shadow_data[max_shadows_used++];

			if (!light->is_shadow_update_full()) {
				light_culler->cull_regular_light(instance_shadow_cull_result);
			}

			for (int j = 0; j < (int)instance_shadow_cull_result.size(); j++) {
				Instance *instance = instance_shadow_cull_result[j];
				const bool is_inactive_particle = (instance->base_type == RSE::INSTANCE_PARTICLES) && RSG::particles_storage->particles_is_inactive(instance->base);
				if (!instance->visible || !((1 << instance->base_type) & RSE::INSTANCE_GEOMETRY_MASK) || !static_cast<InstanceGeometryData *>(instance->base_data)->can_cast_shadows || !(p_visible_layers & instance->layer_mask & RSG::light_storage->light_get_shadow_caster_mask(p_instance->base)) || is_inactive_particle) {
					continue;
				} else {
					if (static_cast<InstanceGeometryData *>(instance->base_data)->material_is_animated) {
						animated_material_found = true;
					}

					if (instance->mesh_instance.is_valid()) {
						RSG::mesh_storage->mesh_instance_check_for_update(instance->mesh_instance);
					}
				}

				shadow_data.instances.push_back(static_cast<InstanceGeometryData *>(instance->base_data)->geometry_instance);
			}

			RSG::mesh_storage->update_mesh_instances();

			RSG::light_storage->light_instance_set_shadow_transform(light->instance, Projection(), light_transform, radius, 0, 0, 0);
			shadow_data.light = light->instance;
			shadow_data.pass = 0;
		}
	}

	return animated_material_found;
}

Projection RendererSceneCull::_get_camera_projection(const Camera *p_camera, const Size2 &p_viewport_size) {
	Projection projection;
	switch (p_camera->type) {
		case Camera::ORTHOGONAL: {
			projection.set_orthogonal(
					p_camera->size,
					p_viewport_size.width / (float)p_viewport_size.height,
					p_camera->znear,
					p_camera->zfar,
					p_camera->vaspect);
		} break;
		case Camera::PERSPECTIVE: {
			projection.set_perspective(
					p_camera->fov,
					p_viewport_size.width / (float)p_viewport_size.height,
					p_camera->znear,
					p_camera->zfar,
					p_camera->vaspect);

		} break;
		case Camera::FRUSTUM: {
			projection.set_frustum(
					p_camera->size,
					p_viewport_size.width / (float)p_viewport_size.height,
					p_camera->offset,
					p_camera->znear,
					p_camera->zfar,
					p_camera->vaspect);
		} break;
	}
	return projection;
}

void RendererSceneCull::render_camera(const Ref<RenderSceneBuffers> &p_render_buffers, RID p_camera, RID p_scenario, RID p_viewport, Size2 p_viewport_size, uint32_t p_jitter_phase_count, float p_screen_mesh_lod_threshold, RID p_shadow_atlas, Ref<XRInterface> &p_xr_interface, float p_window_output_max_value, RenderingServerTypes::RenderInfo *r_render_info) {
#ifndef _3D_DISABLED

	Camera *camera = camera_owner.get_or_null(p_camera);
	ERR_FAIL_NULL(camera);

	Vector2 jitter;
	float taa_frame_count = 0.0f;
	if (p_jitter_phase_count > 0) {
		uint32_t current_jitter_count = camera_jitter_array.size();
		if (p_jitter_phase_count != current_jitter_count) {
			// Resize the jitter array and fill it with the pre-computed Halton sequence.
			camera_jitter_array.resize(p_jitter_phase_count);

			for (uint32_t i = current_jitter_count; i < p_jitter_phase_count; i++) {
				camera_jitter_array[i].x = get_halton_value(i, 2);
				camera_jitter_array[i].y = get_halton_value(i, 3);
			}
		}

		// In pixels of the size rendered this frame (dynamic resolution renders part of the buffers).
		Size2 jitter_size = p_viewport_size;
		if (p_render_buffers.is_valid() && p_render_buffers->get_render_size().x > 0) {
			jitter_size = Size2(p_render_buffers->get_render_size());
		}
		jitter = camera_jitter_array[RSG::rasterizer->get_frame_number() % p_jitter_phase_count] / jitter_size;
		taa_frame_count = float(RSG::rasterizer->get_frame_number() % p_jitter_phase_count);
	}

	RendererSceneRender::CameraData camera_data;

	// Setup Camera(s)
	if (p_xr_interface.is_null()) {
		// Normal camera
		Transform3D transform = camera->transform;
		Projection projection = _get_camera_projection(camera, p_viewport_size);
		bool vaspect = camera->vaspect;
		bool is_orthogonal = camera->type == Camera::ORTHOGONAL;

		camera_data.set_camera(transform, projection, is_orthogonal, vaspect, jitter, taa_frame_count, camera->visible_layers);
#ifndef XR_DISABLED
	} else {
		XRServer *xr_server = XRServer::get_singleton();

		// Setup our camera for our XR interface.
		// We can support multiple views here each with their own camera
		Transform3D transforms[RendererSceneRender::MAX_RENDER_VIEWS];
		Projection projections[RendererSceneRender::MAX_RENDER_VIEWS];

		uint32_t view_count = p_xr_interface->get_view_count();
		ERR_FAIL_COND_MSG(view_count == 0 || view_count > RendererSceneRender::MAX_RENDER_VIEWS, "Requested view count is not supported");

		float aspect = p_viewport_size.width / (float)p_viewport_size.height;

		Transform3D world_origin = xr_server->get_world_origin();

		// We ignore our camera position, it will have been positioned with a slightly old tracking position.
		// Instead we take our origin point and have our XR interface add fresh tracking data! Whoohoo!
		for (uint32_t v = 0; v < view_count; v++) {
			transforms[v] = p_xr_interface->get_transform_for_view(v, world_origin);
			projections[v] = p_xr_interface->get_projection_for_view(v, aspect, camera->znear, camera->zfar);
		}

		// If requested, we move the views to be rendered as if the HMD is at the XROrigin.
		if (unlikely(xr_server->is_camera_locked_to_origin())) {
			Transform3D camera_reset = p_xr_interface->get_camera_transform().affine_inverse() * xr_server->get_reference_frame().affine_inverse();
			for (uint32_t v = 0; v < view_count; v++) {
				transforms[v] *= camera_reset;
			}
		}

		if (view_count == 1) {
			camera_data.set_camera(transforms[0], projections[0], false, camera->vaspect, jitter, p_jitter_phase_count, camera->visible_layers);
		} else if (view_count == 2) {
			camera_data.set_multiview_camera(view_count, transforms, projections, false, camera->vaspect, camera->visible_layers);
		} else {
			// this won't be called (see fail check above) but keeping this comment to indicate we may support more then 2 views in the future...
		}
#endif // XR_DISABLED
	}

	RID environment = _render_get_environment(p_camera, p_scenario);
	RID compositor = _render_get_compositor(p_camera, p_scenario);

	RENDER_TIMESTAMP("Update Occlusion Buffer")
	// For now just cull on the first camera
	if (_occlusion_culling_is_used(environment, p_viewport)) {
		RendererSceneOcclusionCull::get_singleton()->buffer_update(p_viewport, camera_data.main_transform, camera_data.main_projection, camera_data.is_orthogonal);
	}

	_render_scene(&camera_data, p_render_buffers, environment, camera->attributes, compositor, camera->visible_layers, p_scenario, p_viewport, p_shadow_atlas, RID(), -1, p_screen_mesh_lod_threshold, p_window_output_max_value, true, r_render_info);
#endif
}

void RendererSceneCull::_visibility_cull_threaded(uint32_t p_thread, VisibilityCullData *cull_data) {
	uint32_t total_threads = WorkerThreadPool::get_singleton()->get_thread_count();
	uint32_t bin_from = p_thread * cull_data->cull_count / total_threads;
	uint32_t bin_to = (p_thread + 1 == total_threads) ? cull_data->cull_count : ((p_thread + 1) * cull_data->cull_count / total_threads);

	_visibility_cull(*cull_data, cull_data->cull_offset + bin_from, cull_data->cull_offset + bin_to);
}

void RendererSceneCull::_visibility_cull(const VisibilityCullData &cull_data, uint64_t p_from, uint64_t p_to) {
	Scenario *scenario = cull_data.scenario;
	for (unsigned int i = p_from; i < p_to; i++) {
		InstanceVisibilityData &vd = scenario->instance_visibility[i];
		InstanceData &idata = scenario->instance_data[vd.array_index];

		const uint32_t hidden_mask = InstanceData::FLAG_VISIBILITY_DEPENDENCY_HIDDEN | InstanceData::FLAG_VISIBILITY_DEPENDENCY_HIDDEN_CLOSE_RANGE;
		const bool was_hidden = (idata.flags & hidden_mask) != 0;

		if (idata.parent_array_index >= 0) {
			uint32_t parent_flags = scenario->instance_data[idata.parent_array_index].flags;

			if ((parent_flags & InstanceData::FLAG_VISIBILITY_DEPENDENCY_HIDDEN) || !(parent_flags & (InstanceData::FLAG_VISIBILITY_DEPENDENCY_HIDDEN_CLOSE_RANGE | InstanceData::FLAG_VISIBILITY_DEPENDENCY_FADE_CHILDREN))) {
				idata.flags |= InstanceData::FLAG_VISIBILITY_DEPENDENCY_HIDDEN;
				idata.flags &= ~InstanceData::FLAG_VISIBILITY_DEPENDENCY_HIDDEN_CLOSE_RANGE;
				idata.flags &= ~InstanceData::FLAG_VISIBILITY_DEPENDENCY_FADE_CHILDREN;
				continue;
			}
		}

		int range_check = _visibility_range_check<true>(vd, cull_data.camera_position, cull_data.viewport_mask);

		if (range_check == -1) {
			idata.flags |= InstanceData::FLAG_VISIBILITY_DEPENDENCY_HIDDEN;
			idata.flags &= ~InstanceData::FLAG_VISIBILITY_DEPENDENCY_HIDDEN_CLOSE_RANGE;
			idata.flags &= ~InstanceData::FLAG_VISIBILITY_DEPENDENCY_FADE_CHILDREN;
		} else if (range_check == 1) {
			idata.flags &= ~InstanceData::FLAG_VISIBILITY_DEPENDENCY_HIDDEN;
			idata.flags |= InstanceData::FLAG_VISIBILITY_DEPENDENCY_HIDDEN_CLOSE_RANGE;
			idata.flags &= ~InstanceData::FLAG_VISIBILITY_DEPENDENCY_FADE_CHILDREN;
		} else {
			idata.flags &= ~InstanceData::FLAG_VISIBILITY_DEPENDENCY_HIDDEN;
			idata.flags &= ~InstanceData::FLAG_VISIBILITY_DEPENDENCY_HIDDEN_CLOSE_RANGE;
			if (range_check == 2) {
				idata.flags |= InstanceData::FLAG_VISIBILITY_DEPENDENCY_FADE_CHILDREN;
			} else {
				idata.flags &= ~InstanceData::FLAG_VISIBILITY_DEPENDENCY_FADE_CHILDREN;
			}

			if (was_hidden) {
				const uint32_t base_type = idata.flags & InstanceData::FLAG_BASE_TYPE_MASK;
				if ((1u << base_type) & RSE::INSTANCE_GEOMETRY_MASK) {
					idata.instance_geometry->reset_motion_vectors();
				}
			}
		}
	}
}

float RendererSceneCull::_visibility_record_slack(const Instance *p_instance) const {
	// Below 64 records the renderer fades the whole MultiMesh as before (RenderForwardClustered::_mm_cull_record_ranges()).
	if (p_instance->crowd_cards != Instance::CROWD_CARDS_NONE) {
		return float(p_instance->transformed_aabb.size.length()) * 0.5f; // Where they are drawn whole, their own range counts.
	}
	if (p_instance->base_type != RSE::INSTANCE_MULTIMESH || p_instance->visibility_range_fade_mode != RSE::VISIBILITY_RANGE_FADE_SELF || p_instance->base.is_null() || RSG::mesh_storage->multimesh_get_instance_count(p_instance->base) < 64) {
		return 0.0f;
	}
	return float(p_instance->transformed_aabb.size.length()) * 0.5f;
}

// What raster draws and rays gather from (ray traced GI), for something that fades itself. Rays take a MultiMesh whole: no
// record of it picks its own form as raster's do (visibility_record_ranges). So the range is tested at its centre, as for
// a path traced view, without the slack that keeps both forms while any record may need one: every plant would be traced
// twice, and at full detail up to half a MultiMesh past its range. Without the margins too: both forms draw there,
// dithered against each other, which rays don't do.
bool RendererSceneCull::_visibility_rays_in_range(const InstanceVisibilityData &p_vis_data, const Vector3 &p_camera_pos) const {
	const float dist = p_camera_pos.distance_to(p_vis_data.position);
	if (p_vis_data.crowd_cards != 0) {
		// Rays meet a crowd's mesh wherever it is: a card faces the camera alone.
		return p_vis_data.crowd_cards == Instance::CROWD_CARDS_MESH && (p_vis_data.own_end <= 0.0f || dist <= p_vis_data.own_end) && dist >= p_vis_data.own_begin;
	}
	if (p_vis_data.fade_mode != RSE::VISIBILITY_RANGE_FADE_SELF) {
		return true;
	}
	return (p_vis_data.range_end <= 0.0f || dist <= p_vis_data.range_end) && (p_vis_data.range_begin <= 0.0f || dist >= p_vis_data.range_begin);
}

// What a kept shadow layer's pages count of a caster besides its version: the eye its records are measured from, while
// a range's edge may lie among them (elsewhere they are all in, or all out, from any eye near).
uint32_t RendererSceneCull::_shadow_record_signature(const InstanceVisibilityData &p_vis_data) const {
	if (!visibility_record_ranges || p_vis_data.record_slack <= 0.0f) {
		return 0;
	}
	const float d = shadow_record_eye.distance_to(p_vis_data.position);
	const bool begin = p_vis_data.range_begin > 0.0f && Math::abs(d - p_vis_data.range_begin) <= p_vis_data.range_begin_margin + p_vis_data.record_slack;
	const bool end = p_vis_data.range_end > 0.0f && Math::abs(d - p_vis_data.range_end) <= p_vis_data.range_end_margin + p_vis_data.record_slack;
	if (!begin && !end) {
		return 0;
	}
	uint32_t h = hash_murmur3_one_real(shadow_record_eye.x, 1);
	h = hash_murmur3_one_real(shadow_record_eye.y, h);
	return hash_murmur3_one_real(shadow_record_eye.z, h);
}

// What a lamp's still casters' part holds of its MultiMeshes whose records pick their own form: each all in range, all
// out, or, with a range's edge among its records, the eye they are measured from. A lamp's casters are not range tested
// (as a sun's are), so in and out count here.
uint32_t RendererSceneCull::_lamp_record_signature(const InstanceLightData *p_light) const {
	if (!visibility_record_ranges) {
		return 0;
	}
	uint32_t signature = 0;
	for (const KeyValue<const Instance *, InstanceVisibilityData> &E : p_light->record_casters) {
		const InstanceVisibilityData &vd = E.value;
		uint32_t state = _shadow_record_signature(vd);
		if (state == 0) {
			const float d = shadow_record_eye.distance_to(vd.position);
			state = (vd.range_begin > 0.0f && d < vd.range_begin) || (vd.range_end > 0.0f && d > vd.range_end) ? 1 : 2;
		}
		signature += hash_murmur3_one_32(state, hash_murmur3_one_64(E.key->self.get_id())); // A sum: in any order.
	}
	return signature;
}

bool RendererSceneCull::_lamp_records_changed(const InstanceLightData *p_light, RID p_viewport) const {
	if (p_light->record_casters.is_empty()) {
		return false;
	}
	const InstanceLightData::RecordView *view = p_light->record_views.getptr(p_viewport);
	if (!view) {
		return true;
	}
	if (view->eye == shadow_record_eye && view->ranges == visibility_record_ranges) {
		return false;
	}
	return view->signature != _lamp_record_signature(p_light);
}

void RendererSceneCull::_lamp_records_drawn(InstanceLightData *p_light, RID p_viewport) const {
	if (p_light->record_casters.is_empty()) {
		p_light->record_views.clear();
		return;
	}
	const uint64_t frame = Engine::get_singleton()->get_frames_drawn();
	if (!p_light->record_views.has(p_viewport)) {
		// A new viewport: forget those that are gone.
		LocalVector<RID> gone;
		for (const KeyValue<RID, InstanceLightData::RecordView> &E : p_light->record_views) {
			if (frame - E.value.frame > 600) {
				gone.push_back(E.key);
			}
		}
		for (const RID &rid : gone) {
			p_light->record_views.erase(rid);
		}
	}
	p_light->record_views[p_viewport] = { shadow_record_eye, visibility_record_ranges, _lamp_record_signature(p_light), frame };
}

// And where the main camera stands, for a caster its material shapes by the distance to it (a far plant shrinks and
// drops out, the ones kept grow): its vertex_motion_bound tells the sway, not this. The held eye, in cells of at most a
// tenth of the distance to the caster's box, for its parts lie at distances of their own (a block of plants the camera
// stands in, or walks along). A bound of 0 says that nothing of the caster moves, whatever its material reads.
uint32_t RendererSceneCull::_shadow_camera_signature(const Instance *p_instance, const AABB &p_aabb) const {
	if (p_instance->vertex_motion_bound <= 0.0f || !static_cast<const InstanceGeometryData *>(p_instance->base_data)->shadow_follows_camera) {
		return 0;
	}
	const real_t distance = shadow_record_eye.distance_to(shadow_record_eye.clamp(p_aabb.position, p_aabb.get_end()));
	Vector3 eye = shadow_record_eye;
	const real_t tenth = distance * real_t(0.1);
	if (tenth > SHADOW_RECORD_EYE_STEP) {
		real_t cell = SHADOW_RECORD_EYE_STEP;
		while (cell * 2 <= tenth) {
			cell *= 2;
		}
		eye = (eye / cell).floor() * cell;
	}
	uint32_t h = hash_murmur3_one_real(eye.x, 7);
	h = hash_murmur3_one_real(eye.y, h);
	return hash_murmur3_one_real(eye.z, h);
}

template <bool p_fade_check>
int RendererSceneCull::_visibility_range_check(InstanceVisibilityData &r_vis_data, const Vector3 &p_camera_pos, uint64_t p_viewport_mask) {
	float dist = p_camera_pos.distance_to(r_vis_data.position);
	if (r_vis_data.crowd_cards != 0 && !visibility_record_ranges) {
		// Path traced, a reflection probe, or a renderer that picks the figures as it lists them (lists_crowd_cards()).
		if (r_vis_data.crowd_cards == Instance::CROWD_CARDS_CARD && !scene_render->lists_crowd_cards()) {
			return -1;
		}
		return r_vis_data.own_end > 0.0f && dist > r_vis_data.own_end ? -1 : (dist < r_vis_data.own_begin ? 1 : 0);
	}
	const RSE::VisibilityRangeFadeMode &fade_mode = r_vis_data.fade_mode;

	float begin_offset = -r_vis_data.range_begin_margin;
	float end_offset = r_vis_data.range_end_margin;

	if (fade_mode == RSE::VISIBILITY_RANGE_FADE_DISABLED && !(p_viewport_mask & r_vis_data.viewport_state)) {
		begin_offset = -begin_offset;
		end_offset = -end_offset;
	}
	if (visibility_record_ranges) {
		// Its records pick their own form on the GPU: keep the cell while any record may be in range.
		// Kept shadow layers measure the records from an eye up to a step behind.
		const float slack = r_vis_data.record_slack > 0.0f ? r_vis_data.record_slack + SHADOW_RECORD_EYE_STEP : 0.0f;
		begin_offset -= slack;
		end_offset += slack;
	}

	if (r_vis_data.range_end > 0.0f && dist > r_vis_data.range_end + end_offset) {
		r_vis_data.viewport_state &= ~p_viewport_mask;
		return -1;
	} else if (r_vis_data.range_begin > 0.0f && dist < r_vis_data.range_begin + begin_offset) {
		r_vis_data.viewport_state &= ~p_viewport_mask;
		return 1;
	} else {
		r_vis_data.viewport_state |= p_viewport_mask;
		if (p_fade_check) {
			if (fade_mode != RSE::VISIBILITY_RANGE_FADE_DISABLED) {
				r_vis_data.children_fade_alpha = 1.0f;
				if (r_vis_data.range_end > 0.0f && dist > r_vis_data.range_end - end_offset) {
					if (fade_mode == RSE::VISIBILITY_RANGE_FADE_DEPENDENCIES) {
						r_vis_data.children_fade_alpha = MIN(1.0f, (dist - (r_vis_data.range_end - end_offset)) / (2.0f * r_vis_data.range_end_margin));
					}
					return 2;
				} else if (r_vis_data.range_begin > 0.0f && dist < r_vis_data.range_begin - begin_offset) {
					if (fade_mode == RSE::VISIBILITY_RANGE_FADE_DEPENDENCIES) {
						r_vis_data.children_fade_alpha = MIN(1.0f, 1.0 - (dist - (r_vis_data.range_begin + begin_offset)) / (2.0f * r_vis_data.range_begin_margin));
					}
					return 2;
				}
			}
		}
		return 0;
	}
}

bool RendererSceneCull::_visibility_parent_check(const CullData &p_cull_data, const InstanceData &p_instance_data) {
	if (p_instance_data.parent_array_index == -1) {
		return true;
	}
	const uint32_t &parent_flags = p_cull_data.scenario->instance_data[p_instance_data.parent_array_index].flags;
	return ((parent_flags & InstanceData::FLAG_VISIBILITY_DEPENDENCY_NEEDS_CHECK) == InstanceData::FLAG_VISIBILITY_DEPENDENCY_HIDDEN_CLOSE_RANGE) || (parent_flags & InstanceData::FLAG_VISIBILITY_DEPENDENCY_FADE_CHILDREN);
}

void RendererSceneCull::_scene_cull_threaded(uint32_t p_thread, CullData *cull_data) {
	uint32_t cull_total = cull_data->scenario->instance_data.size();
	uint32_t total_threads = WorkerThreadPool::get_singleton()->get_thread_count();
	uint32_t cull_from = p_thread * cull_total / total_threads;
	uint32_t cull_to = (p_thread + 1 == total_threads) ? cull_total : ((p_thread + 1) * cull_total / total_threads);

	_scene_cull(*cull_data, scene_cull_result_threads[p_thread], cull_from, cull_to);
}

// Receivers about as wide in about the same place become one box: a planted cell holds several fields of plants, each in
// several forms, and a view holds hundreds of such.
static void _join_shadow_receivers(LocalVector<AABB> &r_receivers) {
	thread_local HashMap<uint64_t, uint32_t> joined;
	joined.clear();
	uint32_t count = 0;
	for (uint32_t i = 0; i < r_receivers.size(); i++) {
		const AABB box = r_receivers[i];
		// To a quarter of its width.
		const int level = int(Math::ceil(Math::log2(MAX(MAX(box.size.x, box.size.z), real_t(1.0))))) - 2;
		const real_t unit = Math::pow(real_t(2.0), real_t(level));
		const Vector3 end = box.get_end();
		uint64_t key = uint64_t(level + 2);
		for (const real_t side : { box.position.x, box.position.z, end.x, end.z }) {
			key = hash_djb2_one_64(uint64_t(int64_t(Math::floor(side / unit))), key);
		}
		HashMap<uint64_t, uint32_t>::Iterator found = joined.find(key);
		if (found) {
			r_receivers[found->value].merge_with(box);
		} else {
			joined.insert(key, count);
			r_receivers[count++] = box;
		}
	}
	r_receivers.resize(count);
}

// Shadow caster culling (Bittner, Mattausch, Silvennoinen and Wimmer 2011, "Shadow Caster Culling for Efficient
// Shadow Mapping", the receiver bounding volumes variant): a caster is drawn into a directional cascade only if
// its shadow can land on something the camera sees. The receivers (the instances the camera culling kept, after
// the occlusion culling) are drawn into a coarse grid over the cascade's light view, each texel keeping the
// deepest receiver point from the light; a caster stays if, somewhere under its light-space rectangle, a receiver
// lies deeper than its nearest point. The receivers count only for the cascades whose view depths they reach,
// and grow by the soft shadows' blocker search and a texel, so the frame is the same with it on or off.
// The part of the view a cascade serves is cut into cells, and a receiver marks only its share of each: a box far
// larger than the view (terrain, a field of plants, a weather volume) marks what the camera sees of it. A renderer
// without a depth prepass culls the records of its MultiMeshes by the same grids (docs/ideas/mobile-shadow-receivers.md).
void RendererSceneCull::_cull_hidden_shadow_casters(const Transform3D &p_cam_transform, const Projection &p_cam_projection) {
	static constexpr int GRID = RendererSceneRender::RenderShadowData::RECEIVER_GRID;
	static constexpr int SLICES = 8;
	static constexpr int COLUMNS = 8;
	static constexpr int ROWS = 4;
	struct Cell {
		AABB box; // what it holds of the view, in the world
		Vector3 light_min; // the same in the light's view, tighter than its box there
		Vector3 light_max;
		Vector3 held_min; // of the receivers in it
		Vector3 held_max;
		bool full = false; // They fill it.
	};
	const bool orthogonal = p_cam_projection.is_orthogonal();
	const real_t z_near = p_cam_projection.get_z_near();
	const Vector3 cam_origin = p_cam_transform.origin;
	const Vector3 forward = -p_cam_transform.basis.get_column(2).normalized();
	const Vector3 forward_abs = forward.abs();
	const Vector3 right = p_cam_transform.basis.get_column(0).normalized();
	const Vector3 up = p_cam_transform.basis.get_column(1).normalized();
	const Vector3 right_abs = right.abs();
	const Vector3 up_abs = up.abs();
	// The view-space x and y of clip-space x and y at view depth p_d (an off-centre projection too), and back. The fog's
	// frustum starts at the near plane's size at the camera: p_d + z_near covers it.
	const Vector2 scale(p_cam_projection.columns[0][0], p_cam_projection.columns[1][1]);
	const Vector2 shift = orthogonal ? Vector2(-p_cam_projection.columns[3][0], -p_cam_projection.columns[3][1]) : Vector2(p_cam_projection.columns[2][0], p_cam_projection.columns[2][1]);
	const auto width_at = [&](real_t p_d) -> real_t { return orthogonal ? real_t(1.0) : p_d + z_near; };
	_join_shadow_receivers(scene_cull_result.shadow_receivers);
	_join_shadow_receivers(scene_cull_result.kept_shadow_receivers);
	const uint32_t shadow_count = cull.shadow_count;
	shadow_receiver_grids.resize(shadow_count * RendererSceneRender::MAX_DIRECTIONAL_LIGHT_CASCADES * GRID * GRID);
	thread_local LocalVector<Cell> cells;
	cells.resize(SLICES * ROWS * COLUMNS);
	for (uint32_t j = 0; j < shadow_count; j++) {
		for (uint32_t k = 0; k < cull.shadows[j].cascade_count; k++) {
			const Cull::Shadow::Cascade &c = cull.shadows[j].cascades[k];
			LocalVector<ShadowCasterCandidate> &candidates = scene_cull_result.directional_shadows[j].cascade_candidates[k];
			const LocalVector<ShadowCasterCandidate> &movers = scene_cull_result.directional_shadows[j].cascade_mover_candidates[k];
			const bool masked = (cull.shadows[j].drawn_cascades & (1u << k)) && c.masked && !candidates.is_empty();
			if (!masked && movers.is_empty()) {
				continue;
			}
			// The light view: x and y across the light, depth along it (larger is farther from the light).
			const Transform3D to_light = c.transform.affine_inverse();
			Basis to_light_abs = to_light.basis;
			for (int a = 0; a < 3; a++) {
				to_light_abs.rows[a] = to_light_abs.rows[a].abs();
			}
			const real_t half_x = 1.0 / c.projection.columns[0][0];
			const real_t half_y = 1.0 / c.projection.columns[1][1];
			const real_t texel_x = half_x * 2.0 / GRID;
			const real_t texel_y = half_y * 2.0 / GRID;
			// Each receiver grows by the soft shadows' widest blocker search and a texel either way (the filter, the
			// normal offset and the caster's own rounding to texels).
			const real_t grow_x = c.soft_expand + texel_x;
			const real_t grow_y = c.soft_expand + texel_y;
			float *grid = shadow_receiver_grids.ptr() + (j * RendererSceneRender::MAX_DIRECTIONAL_LIGHT_CASCADES + k) * GRID * GRID;
			for (int i = 0; i < GRID * GRID; i++) {
				grid[i] = -Math::INF;
			}
			// The cells: slices of the view depths the cascade serves, each as wide as it is far where they reach the
			// camera, and tiles of the screen. A cascade kept for later frames has them grown by what the camera may move and
			// turn until then. What goes places alone is drawn for this frame's camera, kept or not.
			const real_t reach = masked ? c.receiver_grow : real_t(0.0);
			const real_t first = MAX(c.receiver_near, c.receiver_far * real_t(0.02));
			real_t slice_from[SLICES + 1];
			slice_from[0] = c.receiver_near;
			for (int s = 1; s <= SLICES; s++) {
				slice_from[s] = first * Math::pow(c.receiver_far / first, real_t(s) / SLICES);
			}
			// Their corners, which neighbours share, in the world and in the light's view.
			Vector3 corners[SLICES + 1][ROWS + 1][COLUMNS + 1];
			Vector3 light_corners[SLICES + 1][ROWS + 1][COLUMNS + 1];
			for (int s = 0; s <= SLICES; s++) {
				const real_t w = width_at(slice_from[s]);
				for (int ty = 0; ty <= ROWS; ty++) {
					const Vector3 left = cam_origin + forward * slice_from[s] + up * ((real_t(ty) * real_t(2.0 / ROWS) - real_t(1.0) + shift.y) * w / scale.y);
					for (int tx = 0; tx <= COLUMNS; tx++) {
						corners[s][ty][tx] = left + right * ((real_t(tx) * real_t(2.0 / COLUMNS) - real_t(1.0) + shift.x) * w / scale.x);
						light_corners[s][ty][tx] = to_light.xform(corners[s][ty][tx]);
					}
				}
			}
			for (int s = 0; s < SLICES; s++) {
				for (int ty = 0; ty < ROWS; ty++) {
					for (int tx = 0; tx < COLUMNS; tx++) {
						Cell &cell = cells[(s * ROWS + ty) * COLUMNS + tx];
						Vector3 world_min = corners[s][ty][tx];
						Vector3 world_max = world_min;
						cell.light_min = light_corners[s][ty][tx];
						cell.light_max = cell.light_min;
						for (int corner = 1; corner < 8; corner++) {
							const Vector3 &p = corners[s + (corner >> 2)][ty + ((corner >> 1) & 1)][tx + (corner & 1)];
							const Vector3 &lp = light_corners[s + (corner >> 2)][ty + ((corner >> 1) & 1)][tx + (corner & 1)];
							world_min = world_min.min(p);
							world_max = world_max.max(p);
							cell.light_min = cell.light_min.min(lp);
							cell.light_max = cell.light_max.max(lp);
						}
						cell.box = AABB(world_min, world_max - world_min);
						if (reach > 0.0) {
							cell.box.grow_by(reach);
							cell.light_min -= Vector3(reach, reach, reach);
							cell.light_max += Vector3(reach, reach, reach);
						}
						cell.full = slice_from[s] < cull.receiver_fog_length;
						if (cell.full) {
							// Volumetric fog reads the cascade in the air: all of the cell receives.
							cell.held_min = cell.box.position;
							cell.held_max = cell.box.get_end();
						} else {
							cell.held_min = Vector3(Math::INF, Math::INF, Math::INF);
							cell.held_max = -cell.held_min;
						}
					}
				}
			}
			for (const AABB &r : reach > 0.0 ? scene_cull_result.kept_shadow_receivers : scene_cull_result.shadow_receivers) {
				const Vector3 rel = r.get_center() - cam_origin;
				const Vector3 extent = r.size * 0.5;
				const Vector3 cv(right.dot(rel), up.dot(rel), forward.dot(rel));
				const Vector3 ev(right_abs.dot(extent) + reach, up_abs.dot(extent) + reach, forward_abs.dot(extent) + reach);
				if (cv.z + ev.z < c.receiver_near || cv.z - ev.z > c.receiver_far) {
					continue;
				}
				const Vector3 end = r.get_end();
				for (int s = 0; s < SLICES; s++) {
					if (cv.z + ev.z < slice_from[s] || cv.z - ev.z > slice_from[s + 1]) {
						continue;
					}
					// The tiles its view-space bounds reach at either end of the slice, in tiles from the left and the bottom.
					const real_t w0 = width_at(slice_from[s]);
					const real_t w1 = width_at(slice_from[s + 1]);
					const auto tiles = [&](real_t p_centre, real_t p_extent, real_t p_scale, real_t p_shift, int p_count, int &r_from, int &r_to) {
						const real_t lo = p_centre - p_extent;
						const real_t hi = p_centre + p_extent;
						const real_t from = lo * p_scale / (lo < 0.0 ? w0 : w1) - p_shift;
						const real_t to = hi * p_scale / (hi > 0.0 ? w0 : w1) - p_shift;
						const real_t count = p_count;
						r_from = int(CLAMP(Math::floor((from + real_t(1.0)) * real_t(0.5) * count), real_t(0.0), count));
						r_to = int(CLAMP(Math::floor((to + real_t(1.0)) * real_t(0.5) * count), real_t(-1.0), count - real_t(1.0)));
					};
					int tx0, tx1, ty0, ty1;
					tiles(cv.x, ev.x, scale.x, shift.x, COLUMNS, tx0, tx1);
					tiles(cv.y, ev.y, scale.y, shift.y, ROWS, ty0, ty1);
					for (int ty = ty0; ty <= ty1; ty++) {
						for (int tx = tx0; tx <= tx1; tx++) {
							Cell &cell = cells[(s * ROWS + ty) * COLUMNS + tx];
							if (cell.full) {
								continue;
							}
							const Vector3 lo = cell.box.position.max(r.position);
							const Vector3 hi = cell.box.get_end().min(end);
							if (lo.x <= hi.x && lo.y <= hi.y && lo.z <= hi.z) {
								cell.held_min = cell.held_min.min(lo);
								cell.held_max = cell.held_max.max(hi);
								cell.full = cell.held_min == cell.box.position && cell.held_max == cell.box.get_end();
							}
						}
					}
				}
			}
			bool any = false;
			for (const Cell &cell : cells) {
				if (cell.held_min.x > cell.held_max.x) {
					continue;
				}
				const Vector3 lc = to_light.xform((cell.held_min + cell.held_max) * 0.5);
				const Vector3 le = to_light_abs.xform((cell.held_max - cell.held_min) * 0.5);
				const Vector3 lo = cell.light_min.max(lc - le);
				const Vector3 hi = cell.light_max.min(lc + le);
				const int x0 = MAX(int(Math::floor((lo.x - grow_x + half_x) / texel_x)), 0);
				const int x1 = MIN(int(Math::floor((hi.x + grow_x + half_x) / texel_x)), GRID - 1);
				const int y0 = MAX(int(Math::floor((lo.y - grow_y + half_y) / texel_y)), 0);
				const int y1 = MIN(int(Math::floor((hi.y + grow_y + half_y) / texel_y)), GRID - 1);
				const float deepest = -lo.z; // the light looks down its -z
				for (int y = y0; y <= y1; y++) {
					float *row = grid + y * GRID;
					for (int x = x0; x <= x1; x++) {
						row[x] = MAX(row[x], deepest);
						any = true;
					}
				}
			}
			// A cached cascade's candidates are its moving casters; its still layer is drawn whole.
			PagedArray<RenderGeometryInstance *> &out = c.cached ? scene_cull_result.directional_shadows[j].cascade_dynamic_instances[k] : scene_cull_result.directional_shadows[j].cascade_geometry_instances[k];
			if (!any) {
				continue; // nothing the camera sees samples this cascade
			}
			const auto lands = [&](const ShadowCasterCandidate &p_candidate) {
				const Vector3 lc = to_light.xform(p_candidate.aabb.get_center());
				const Vector3 le = to_light_abs.xform(p_candidate.aabb.size * 0.5);
				const int x0 = CLAMP(int(Math::floor((lc.x - le.x + half_x) / texel_x)), 0, GRID - 1);
				const int x1 = CLAMP(int(Math::floor((lc.x + le.x + half_x) / texel_x)), 0, GRID - 1);
				const int y0 = CLAMP(int(Math::floor((lc.y - le.y + half_y) / texel_y)), 0, GRID - 1);
				const int y1 = CLAMP(int(Math::floor((lc.y + le.y + half_y) / texel_y)), 0, GRID - 1);
				const float nearest = -(lc.z + le.z);
				for (int y = y0; y <= y1; y++) {
					const float *row = grid + y * GRID;
					for (int x = x0; x <= x1; x++) {
						if (row[x] >= nearest) {
							return true;
						}
					}
				}
				return false;
			};
			if (masked) {
				for (const ShadowCasterCandidate &candidate : candidates) {
					if (lands(candidate)) {
						out.push_back(candidate.geometry);
					}
				}
			}
			for (const ShadowCasterCandidate &mover : movers) {
				if (lands(mover)) {
					scene_cull_result.directional_shadows[j].cascade_mover_instances[k].push_back(mover.geometry);
				}
			}
		}
	}
}

void RendererSceneCull::_scene_cull(CullData &cull_data, InstanceCullResult &cull_result, uint64_t p_from, uint64_t p_to) {
	uint64_t frame_number = RSG::rasterizer->get_frame_number();
	const uint64_t frames_drawn = Engine::get_singleton()->get_frames_drawn(); // as Instance::shadow_moved_frame counts
	float lightmap_probe_update_speed = RSG::light_storage->lightmap_get_probe_capture_update_speed() * RSG::rasterizer->get_frame_delta_time();

	uint32_t sdfgi_last_light_index = 0xFFFFFFFF;
	uint32_t sdfgi_last_light_cascade = 0xFFFFFFFF;

	RID instance_pair_buffer[MAX_INSTANCE_PAIRS];

	// Minimize allocations when picking the most relevant lights per mesh.
	// We need to track the score and current index of the best N lights.
	thread_local LocalVector<Pair<float, uint32_t>> omni_score_idx, spot_score_idx, area_score_idx;
	omni_score_idx.clear();
	spot_score_idx.clear();
	area_score_idx.clear();
	uint32_t max_lights_per_mesh = scene_render->get_max_lights_per_mesh();
	uint32_t max_lights_total = scene_render->get_max_lights_total();

	Transform3D inv_cam_transform = cull_data.cam_transform.inverse();
	float z_near = cull_data.camera_matrix->get_z_near();
	bool is_orthogonal = cull_data.camera_matrix->is_orthogonal();

	for (uint64_t i = p_from; i < p_to; i++) {
		bool mesh_visible = false;
		bool in_frustum = false;
		bool particles_requested = false;

		InstanceData &idata = cull_data.scenario->instance_data[i];
		uint32_t visibility_flags = idata.flags & (InstanceData::FLAG_VISIBILITY_DEPENDENCY_HIDDEN_CLOSE_RANGE | InstanceData::FLAG_VISIBILITY_DEPENDENCY_HIDDEN | InstanceData::FLAG_VISIBILITY_DEPENDENCY_FADE_CHILDREN);
		int32_t visibility_check = -1;

#define HIDDEN_BY_VISIBILITY_CHECKS (visibility_flags == InstanceData::FLAG_VISIBILITY_DEPENDENCY_HIDDEN_CLOSE_RANGE || visibility_flags == InstanceData::FLAG_VISIBILITY_DEPENDENCY_HIDDEN)
#define LAYER_CHECK (cull_data.visible_layers & idata.layer_mask)
#define IN_FRUSTUM(f) (cull_data.scenario->instance_aabbs[i].in_frustum(f))
#define VIS_RANGE_CHECK ((idata.visibility_index == -1) || _visibility_range_check<false>(cull_data.scenario->instance_visibility[idata.visibility_index], cull_data.cam_transform.origin, cull_data.visibility_viewport_mask) == 0)
#define VIS_PARENT_CHECK (_visibility_parent_check(cull_data, idata))
#define VIS_CHECK (visibility_check < 0 ? (visibility_check = (visibility_flags != InstanceData::FLAG_VISIBILITY_DEPENDENCY_NEEDS_CHECK || (VIS_RANGE_CHECK && VIS_PARENT_CHECK))) : visibility_check)
#define OCCLUSION_CULLED (cull_data.occlusion_buffer != nullptr && (cull_data.scenario->instance_data[i].flags & InstanceData::FLAG_IGNORE_OCCLUSION_CULLING) == 0 && cull_data.occlusion_buffer->is_occluded(cull_data.scenario->instance_aabbs[i].bounds, cull_data.cam_transform.origin, inv_cam_transform, *cull_data.camera_matrix, z_near, is_orthogonal, cull_data.scenario->instance_data[i].occlusion_timeout))

		if (!HIDDEN_BY_VISIBILITY_CHECKS) {
			if ((LAYER_CHECK && IN_FRUSTUM(cull_data.cull->frustum) && VIS_CHECK && !OCCLUSION_CULLED) || (cull_data.scenario->instance_data[i].flags & InstanceData::FLAG_IGNORE_ALL_CULLING)) {
				in_frustum = true;
				uint32_t base_type = idata.flags & InstanceData::FLAG_BASE_TYPE_MASK;
				if (base_type == RSE::INSTANCE_LIGHT) {
					cull_result.lights.push_back(idata.instance);
					cull_result.light_instances.push_back(RID::from_uint64(idata.instance_data_rid));
					if (cull_data.shadow_atlas.is_valid() && RSG::light_storage->light_has_shadow(idata.base_rid)) {
						RSG::light_storage->light_instance_mark_visible(RID::from_uint64(idata.instance_data_rid)); //mark it visible for shadow allocation later
					}

				} else if (base_type == RSE::INSTANCE_REFLECTION_PROBE) {
					if (cull_data.render_reflection_probe != idata.instance) {
						//avoid entering The Matrix

						if ((idata.flags & InstanceData::FLAG_REFLECTION_PROBE_DIRTY) || RSG::light_storage->reflection_probe_instance_needs_redraw(RID::from_uint64(idata.instance_data_rid))) {
							InstanceReflectionProbeData *reflection_probe = static_cast<InstanceReflectionProbeData *>(idata.instance->base_data);
							cull_data.cull->lock.lock();
							if (!reflection_probe->update_list.in_list()) {
								reflection_probe->render_step = 0;
								reflection_probe_render_list.add_last(&reflection_probe->update_list);
							}
							cull_data.cull->lock.unlock();

							idata.flags &= ~InstanceData::FLAG_REFLECTION_PROBE_DIRTY;
						}

						if (RSG::light_storage->reflection_probe_instance_has_reflection(RID::from_uint64(idata.instance_data_rid))) {
							cull_result.reflections.push_back(RID::from_uint64(idata.instance_data_rid));
						}
					}
				} else if (base_type == RSE::INSTANCE_DECAL) {
					cull_result.decals.push_back(RID::from_uint64(idata.instance_data_rid));

				} else if (base_type == RSE::INSTANCE_VOXEL_GI) {
					InstanceVoxelGIData *voxel_gi = static_cast<InstanceVoxelGIData *>(idata.instance->base_data);
					cull_data.cull->lock.lock();
					if (!voxel_gi->update_element.in_list()) {
						voxel_gi_update_list.add(&voxel_gi->update_element);
					}
					cull_data.cull->lock.unlock();
					cull_result.voxel_gi_instances.push_back(RID::from_uint64(idata.instance_data_rid));

				} else if (base_type == RSE::INSTANCE_LIGHTMAP) {
					cull_result.lightmaps.push_back(RID::from_uint64(idata.instance_data_rid));
				} else if (base_type == RSE::INSTANCE_FOG_VOLUME) {
					cull_result.fog_volumes.push_back(RID::from_uint64(idata.instance_data_rid));
				} else if (base_type == RSE::INSTANCE_VISIBLITY_NOTIFIER) {
					InstanceVisibilityNotifierData *vnd = idata.visibility_notifier;
					if (!vnd->list_element.in_list()) {
						visible_notifier_list_lock.lock();
						visible_notifier_list.add(&vnd->list_element);
						visible_notifier_list_lock.unlock();
						vnd->just_visible = true;
					}
					vnd->visible_in_frame = RSG::rasterizer->get_frame_number();
				} else if (((1 << base_type) & RSE::INSTANCE_GEOMETRY_MASK) && !(idata.flags & InstanceData::FLAG_CAST_SHADOWS_ONLY)) {
					bool keep = true;

					if (idata.flags & InstanceData::FLAG_REDRAW_IF_VISIBLE) {
						RenderingServerDefault::redraw_request();
					}

					if (base_type == RSE::INSTANCE_MESH) {
						mesh_visible = true;
					} else if (base_type == RSE::INSTANCE_PARTICLES) {
						keep = _scene_particles_request_process(cull_data, idata.base_rid);
						particles_requested = true;
					}

					if (idata.parent_array_index != -1) {
						float fade = 1.0f;
						const uint32_t &parent_flags = cull_data.scenario->instance_data[idata.parent_array_index].flags;
						if (parent_flags & InstanceData::FLAG_VISIBILITY_DEPENDENCY_FADE_CHILDREN) {
							const int32_t &parent_idx = cull_data.scenario->instance_data[idata.parent_array_index].visibility_index;
							fade = cull_data.scenario->instance_visibility[parent_idx].children_fade_alpha;
						}
						idata.instance_geometry->set_parent_fade_alpha(fade);
					}

					// Only the raster draw reads the pairings; under traced transparency they wait (dirty flags kept) for its return.
					const bool raster_pairing = cull_data.cull->raster_list_used;
					if (raster_pairing && geometry_instance_pair_mask & (1 << RSE::INSTANCE_LIGHT) && (idata.flags & InstanceData::FLAG_GEOM_LIGHTING_DIRTY)) {
						InstanceGeometryData *geom = static_cast<InstanceGeometryData *>(idata.instance->base_data);
						ERR_FAIL_NULL(geom->geometry_instance);
						// Clear any existing light instances for this mesh and find the max count per-mesh, and total (per-scene).
						geom->geometry_instance->clear_light_instances();
						if ((max_lights_per_mesh > 0) && (max_lights_total > 0)) {
							// For the top N lights, track the score and the index into the internal light storage array.
							uint32_t total_omni_count = 0, total_spot_count = 0, total_area_count = 0;
							bool omni_needs_heap = true, spot_needs_heap = true, area_needs_heap = true;
							uint32_t omni_count = 0, spot_count = 0, area_count = 0;
							omni_score_idx.clear();
							spot_score_idx.clear();
							area_score_idx.clear();
							SortArray<Pair<float, uint32_t>> heapify; // SortArray has heap functions, but no local storage.
							// Iterate over the lights (possibly > max_renderable_lights), keeping the closest to the mesh center.
							Vector3 mesh_center = idata.instance->transformed_aabb.get_center();
							for (const Instance *E : geom->lights) {
								RSE::LightType light_type = RSG::light_storage->light_get_type(E->base);
								if (((RSE::LIGHT_OMNI == light_type) && (total_omni_count++ < max_lights_total)) ||
										((RSE::LIGHT_SPOT == light_type) && (total_spot_count++ < max_lights_total)) ||
										((RSE::LIGHT_AREA == light_type) && (total_area_count++ < max_lights_total))) {
									// Perform culling.
									if (!(RSG::light_storage->light_get_cull_mask(E->base) & idata.layer_mask)) {
										continue;
									}
									if ((RSG::light_storage->light_get_bake_mode(E->base) == RSE::LIGHT_BAKE_STATIC) && idata.instance->lightmap) {
										continue;
									}

									InstanceLightData *light = static_cast<InstanceLightData *>(E->base_data);
									// Large scores are worse, so linear with distance, inverse with energy and range.
									Vector3 light_center = E->transformed_aabb.get_center();
									float light_range_energy =
											RSG::light_storage->light_get_param(E->base, RSE::LightParam::LIGHT_PARAM_RANGE) *
											RSG::light_storage->light_get_param(E->base, RSE::LightParam::LIGHT_PARAM_ENERGY);
									float light_inst_score = mesh_center.distance_to(light_center) / MAX(0.01f, light_range_energy);
									// Of the N lights (on a per-light-type basis, Omni or Spot) keep only the M "best" lights.
									// If N <= M, we can simply store the lights, but once we exceed M, we need check each new
									// light and see if it's score is better than the worst light stored to date.  If the new
									// light is better, we can replace the current worst light with the new one.  In order to
									// efficiently track our currently worst light we use a "max heap".  This loosely orders
									// the elements in an array as a binary-tree structure, and has the properties that finding
									// the worst score element is O(1) (it will always be stored in element [0]), and removing
									// the old max and inserting a new value is O(log M).
#define VERIFY_RELEVANT_LIGHT_HEAP 0
#if VERIFY_RELEVANT_LIGHT_HEAP
									WARN_PRINT_ONCE("VERIFY_RELEVANT_LIGHT_HEAP is True");
#endif
									switch (light_type) {
										case RSE::LIGHT_OMNI: {
											if (omni_count < max_lights_per_mesh) {
												// We have room to just add it, and track the score and where it goes.
												omni_score_idx.push_back(Pair(light_inst_score, omni_count));
												geom->geometry_instance->pair_light_instance(light->instance, light_type, omni_count++);
											} else {
												if (omni_needs_heap) {
													// We need to make this a heap one time.
													heapify.make_heap(0, omni_count, &omni_score_idx[0]);
													omni_needs_heap = false;
												}
												if (light_inst_score < omni_score_idx[0].first) {
#if VERIFY_RELEVANT_LIGHT_HEAP
													// The [0] element should have the max score.
													for (uint32_t vi = 1; vi < max_lights_per_mesh; ++vi) {
														if (omni_score_idx[vi].first > omni_score_idx[0].first) {
															ERR_PRINT_ONCE("Relevant Omni Light Heap Error");
														}
													}
#endif
													uint32_t replace_index = omni_score_idx[0].second;
													geom->geometry_instance->pair_light_instance(light->instance, light_type, replace_index);
													heapify.adjust_heap(0, 0, omni_count, Pair(light_inst_score, replace_index), &omni_score_idx[0]);
												}
											}
										} break;
										case RSE::LIGHT_SPOT: {
											if (spot_count < max_lights_per_mesh) {
												// We have room to just add it, and track the score and where it goes.
												spot_score_idx.push_back(Pair(light_inst_score, spot_count));
												geom->geometry_instance->pair_light_instance(light->instance, light_type, spot_count++);
											} else {
												if (spot_needs_heap) {
													// We need to make this a heap one time.
													heapify.make_heap(0, spot_count, &spot_score_idx[0]);
													spot_needs_heap = false;
												}
												if (light_inst_score < spot_score_idx[0].first) {
#if VERIFY_RELEVANT_LIGHT_HEAP
													// The [0] element should have the max score.
													for (uint32_t vi = 1; vi < max_lights_per_mesh; ++vi) {
														if (spot_score_idx[vi].first > spot_score_idx[0].first) {
															ERR_PRINT_ONCE("Relevant Spot Light Heap Error");
														}
													}
#endif
													uint32_t replace_index = spot_score_idx[0].second;
													geom->geometry_instance->pair_light_instance(light->instance, light_type, replace_index);
													heapify.adjust_heap(0, 0, spot_count, Pair(light_inst_score, replace_index), &spot_score_idx[0]);
												}
											}
										} break;
										case RSE::LIGHT_AREA: {
											if (area_count < max_lights_per_mesh) {
												// We have room to just add it, and track the score and where it goes.
												area_score_idx.push_back(Pair(light_inst_score, area_count));
												geom->geometry_instance->pair_light_instance(light->instance, light_type, area_count++);
											} else {
												if (area_needs_heap) {
													// We need to make this a heap one time.
													heapify.make_heap(0, area_count, &area_score_idx[0]);
													area_needs_heap = false;
												}
												if (light_inst_score < area_score_idx[0].first) {
#if VERIFY_RELEVANT_LIGHT_HEAP
													// The [0] element should have the max score.
													for (uint32_t vi = 1; vi < max_lights_per_mesh; ++vi) {
														if (area_score_idx[vi].first > area_score_idx[0].first) {
															ERR_PRINT_ONCE("Relevant Area Light Heap Error");
														}
													}
#endif
													uint32_t replace_index = area_score_idx[0].second;
													geom->geometry_instance->pair_light_instance(light->instance, light_type, replace_index);
													heapify.adjust_heap(0, 0, area_count, Pair(light_inst_score, replace_index), &area_score_idx[0]);
												}
											}
										} break;
										default:
											break;
									}
								}
							}
						}
						idata.flags &= ~InstanceData::FLAG_GEOM_LIGHTING_DIRTY;
					}

					if (raster_pairing && (idata.flags & InstanceData::FLAG_GEOM_PROJECTOR_SOFTSHADOW_DIRTY)) {
						InstanceGeometryData *geom = static_cast<InstanceGeometryData *>(idata.instance->base_data);

						ERR_FAIL_NULL(geom->geometry_instance);
						cull_data.cull->lock.lock();
						geom->geometry_instance->set_softshadow_projector_pairing(geom->softshadow_count > 0, geom->projector_count > 0);
						cull_data.cull->lock.unlock();
						idata.flags &= ~InstanceData::FLAG_GEOM_PROJECTOR_SOFTSHADOW_DIRTY;
					}

					if (raster_pairing && geometry_instance_pair_mask & (1 << RSE::INSTANCE_REFLECTION_PROBE) && (idata.flags & InstanceData::FLAG_GEOM_REFLECTION_DIRTY)) {
						InstanceGeometryData *geom = static_cast<InstanceGeometryData *>(idata.instance->base_data);
						uint32_t idx = 0;

						for (const Instance *E : geom->reflection_probes) {
							InstanceReflectionProbeData *reflection_probe = static_cast<InstanceReflectionProbeData *>(E->base_data);

							instance_pair_buffer[idx++] = reflection_probe->instance;
							if (idx == MAX_INSTANCE_PAIRS) {
								break;
							}
						}

						ERR_FAIL_NULL(geom->geometry_instance);
						geom->geometry_instance->pair_reflection_probe_instances(instance_pair_buffer, idx);
						idata.flags &= ~InstanceData::FLAG_GEOM_REFLECTION_DIRTY;
					}

					if (raster_pairing && geometry_instance_pair_mask & (1 << RSE::INSTANCE_DECAL) && (idata.flags & InstanceData::FLAG_GEOM_DECAL_DIRTY)) {
						InstanceGeometryData *geom = static_cast<InstanceGeometryData *>(idata.instance->base_data);
						uint32_t idx = 0;

						for (const Instance *E : geom->decals) {
							InstanceDecalData *decal = static_cast<InstanceDecalData *>(E->base_data);

							instance_pair_buffer[idx++] = decal->instance;
							if (idx == MAX_INSTANCE_PAIRS) {
								break;
							}
						}

						ERR_FAIL_NULL(geom->geometry_instance);
						geom->geometry_instance->pair_decal_instances(instance_pair_buffer, idx);

						idata.flags &= ~InstanceData::FLAG_GEOM_DECAL_DIRTY;
					}

					if (raster_pairing && (idata.flags & InstanceData::FLAG_GEOM_VOXEL_GI_DIRTY)) {
						InstanceGeometryData *geom = static_cast<InstanceGeometryData *>(idata.instance->base_data);
						uint32_t idx = 0;
						for (const Instance *E : geom->voxel_gi_instances) {
							InstanceVoxelGIData *voxel_gi = static_cast<InstanceVoxelGIData *>(E->base_data);

							instance_pair_buffer[idx++] = voxel_gi->probe_instance;
							if (idx == MAX_INSTANCE_PAIRS) {
								break;
							}
						}

						ERR_FAIL_NULL(geom->geometry_instance);
						geom->geometry_instance->pair_voxel_gi_instances(instance_pair_buffer, idx);

						idata.flags &= ~InstanceData::FLAG_GEOM_VOXEL_GI_DIRTY;
					}

					if (raster_pairing && (idata.flags & InstanceData::FLAG_LIGHTMAP_CAPTURE) && idata.instance->last_frame_pass != frame_number && !idata.instance->lightmap_target_sh.is_empty() && !idata.instance->lightmap_sh.is_empty()) {
						InstanceGeometryData *geom = static_cast<InstanceGeometryData *>(idata.instance->base_data);
						Color *sh = idata.instance->lightmap_sh.ptrw();
						const Color *target_sh = idata.instance->lightmap_target_sh.ptr();
						for (uint32_t j = 0; j < 9; j++) {
							sh[j] = sh[j].lerp(target_sh[j], MIN(1.0, lightmap_probe_update_speed));
						}
						ERR_FAIL_NULL(geom->geometry_instance);
						cull_data.cull->lock.lock();
						geom->geometry_instance->set_lightmap_capture(sh);
						cull_data.cull->lock.unlock();
						idata.instance->last_frame_pass = frame_number;
					}

					if (keep) {
						cull_result.geometry_instances.push_back(idata.instance_geometry);
						if (cull_data.cull->receiver_mask) {
							cull_result.shadow_receivers.push_back(_instance_bounds_aabb(cull_data.scenario->instance_aabbs[i]));
						}
					}
				}
			}

			if (cull_data.cull->kept_receiver_grow > 0.0 && ((1 << (idata.flags & InstanceData::FLAG_BASE_TYPE_MASK)) & RSE::INSTANCE_GEOMETRY_MASK) && !(idata.flags & InstanceData::FLAG_CAST_SHADOWS_ONLY) && (((LAYER_CHECK) && IN_FRUSTUM(cull_data.cull->kept_receiver_frustum)) || (idata.flags & InstanceData::FLAG_IGNORE_ALL_CULLING))) {
				// Whatever the camera may see until a kept cascade is drawn again: also what hides behind an occluder now, or
				// is a step out of its visibility range.
				cull_result.kept_shadow_receivers.push_back(_instance_bounds_aabb(cull_data.scenario->instance_aabbs[i]));
			}

			// Path tracing never draws the shadow maps (as for positional shadows below), so their casters aren't gathered.
			const uint32_t directional_shadow_count = cull_data.cull->rt_enabled ? 0 : cull_data.cull->shadow_count;
			for (uint32_t j = 0; j < directional_shadow_count; j++) {
				for (uint32_t k = 0; k < cull_data.cull->shadows[j].cascade_count; k++) {
					const Cull::Shadow::Cascade &cascade = cull_data.cull->shadows[j].cascades[k];
					const bool drawn = cull_data.cull->shadows[j].drawn_cascades & (1u << k);
					if ((!drawn && !cascade.movers_apart) || !light_culler->cull_directional_light(cull_data.scenario->instance_aabbs[i], j, k)) { // pass the cascade index
						continue;
					}
					if (IN_FRUSTUM(cull_data.cull->shadows[j].cascades[k].frustum) && VIS_CHECK) {
						uint32_t base_type = idata.flags & InstanceData::FLAG_BASE_TYPE_MASK;

						const bool is_inactive_particle = (base_type == RSE::INSTANCE_PARTICLES) && RSG::particles_storage->particles_is_inactive(idata.base_rid);
						if (((1 << base_type) & RSE::INSTANCE_GEOMETRY_MASK) && idata.flags & InstanceData::FLAG_CAST_SHADOWS && (LAYER_CHECK & cull_data.cull->shadows[j].caster_mask) && !is_inactive_particle) {
							if (cascade.movers_apart && _shadow_caster_goes_places(idata.instance, cascade.movers_since)) {
								if (cull_data.cull->receiver_mask) {
									cull_result.directional_shadows[j].cascade_mover_candidates[k].push_back({ idata.instance_geometry, _instance_bounds_aabb(cull_data.scenario->instance_aabbs[i]) });
								} else {
									cull_result.directional_shadows[j].cascade_mover_instances[k].push_back(idata.instance_geometry);
								}
								if (idata.instance->shadow_started_frame > cascade.movers_drawn_frame) {
									cull_result.directional_shadows[j].cascade_mover_started[k] = true;
								}
							} else if (!drawn) {
								continue;
							} else if (cull_data.cull->shadows[j].cascades[k].cached) {
								if (_shadow_caster_moving(idata.instance, frames_drawn, cull_data.cull->motion_bound_still ? cull_data.cull->shadows[j].cascades[k].shadow_texel_size : 0.0)) {
									if (cull_data.cull->shadows[j].cascades[k].masked) {
										cull_result.directional_shadows[j].cascade_candidates[k].push_back({ idata.instance_geometry, _instance_bounds_aabb(cull_data.scenario->instance_aabbs[i]) });
									} else {
										cull_result.directional_shadows[j].cascade_dynamic_instances[k].push_back(idata.instance_geometry);
									}
								} else {
									// The instance and its update version (it counts every change to it or its base),
									// so a page redraws when a still caster over it comes, goes or changes.
									// By its RID, not its address: one freed and another placed in the same frame can share that.
									const uint32_t id_hash = hash_murmur3_one_64(idata.instance->self.get_id());
									const uint32_t record_eye = idata.visibility_index == -1 ? 0 : _shadow_record_signature(cull_data.scenario->instance_visibility[idata.visibility_index]);
									const AABB bounds = _instance_bounds_aabb(cull_data.scenario->instance_aabbs[i]);
									const uint32_t camera = _shadow_camera_signature(idata.instance, bounds);
									const uint64_t signature = (uint64_t(id_hash) << 32) | hash_murmur3_one_64(idata.instance->version, id_hash ^ record_eye ^ camera ^ cull_data.cull->relief_signature);
									cull_result.directional_shadows[j].cascade_still_casters[k].push_back({ idata.instance_geometry, bounds, signature });
								}
							} else if (cull_data.cull->shadows[j].cascades[k].masked) {
								cull_result.directional_shadows[j].cascade_candidates[k].push_back({ idata.instance_geometry, _instance_bounds_aabb(cull_data.scenario->instance_aabbs[i]) });
							} else {
								cull_result.directional_shadows[j].cascade_geometry_instances[k].push_back(idata.instance_geometry);
							}
							mesh_visible = true;
						}
					}
				}
			}

			// RT: collect ALL instances inside the camera AABB for TLAS and light gathering.
			// Frustum-visible instances are guaranteed to be inside the AABB (superset),
			// so skip the AABB test for them. Only test AABB for non-frustum instances.
			// Mask out editor-only layers (20+) so gizmos/grid don't enter the TLAS.
			//
			// Visibility-range parity: instances that failed VIS_CHECK for raster (i.e. they
			// have NEEDS_CHECK flags and are off-frustum) must be re-checked here, otherwise
			// out-of-range distant meshes can still enter the TLAS.
			//
			// Visibility-parent binary fix: when a parent mesh is in the FADE_CHILDREN band
			// (cross-fading with its LOD child in raster), we have no alpha blending in PT.
			// Prefer the parent: exclude the child from RT until the parent becomes
			// HIDDEN_CLOSE_RANGE (fully faded out), matching the point where raster
			// switches over. In-frustum children are subject to the same rule.
			if (cull_data.cull->rt_gather && (idata.layer_mask & ((1 << 20) - 1))) {
				// For off-frustum instances, also run LAYER_CHECK and VIS_CHECK to match raster gating.
				bool rt_in_range = in_frustum || (LAYER_CHECK && cull_data.scenario->instance_aabbs[i].in_aabb(cull_data.cull->rt_aabb) && VIS_CHECK);
				if (rt_in_range && !cull_data.cull->rt_enabled && idata.visibility_index != -1) {
					rt_in_range = _visibility_rays_in_range(cull_data.scenario->instance_visibility[idata.visibility_index], cull_data.cam_transform.origin);
				}
				if (rt_in_range && !in_frustum && cull_data.cull->rt_min_size_ratio > 0.0) {
					// Solid-angle culling of what the camera can't see: small far objects add little to
					// shadows and reflections but cost TLAS instances (as Assassin's Creed Shadows' RT).
					const real_t *b = cull_data.scenario->instance_aabbs[i].bounds;
					const Vector3 lo(b[0], b[1], b[2]);
					const Vector3 hi(b[3], b[4], b[5]);
					const real_t radius = (hi - lo).length() * 0.5;
					const real_t distance = ((lo + hi) * 0.5).distance_to(cull_data.cull->rt_cam_origin);
					rt_in_range = radius >= distance * cull_data.cull->rt_min_size_ratio;
				}
				if (rt_in_range) {
					// Exclude visibility-parent children while their parent is in the
					// FADE_CHILDREN cross-fade band. PT is binary: only one LOD at a time.
					bool excluded_by_parent_fade = false;
					if (idata.parent_array_index >= 0) {
						const uint32_t parent_flags = cull_data.scenario->instance_data[idata.parent_array_index].flags;
						// FADE_CHILDREN set means the parent is still visible but fading out.
						// Keep the parent in PT and suppress the child until parent is gone.
						if (parent_flags & InstanceData::FLAG_VISIBILITY_DEPENDENCY_FADE_CHILDREN) {
							excluded_by_parent_fade = true;
						}
					}

					if (!excluded_by_parent_fade) {
						uint32_t base_type = idata.flags & InstanceData::FLAG_BASE_TYPE_MASK;
						if (base_type == RSE::INSTANCE_LIGHT) {
							cull_result.rt_light_instances.push_back(RID::from_uint64(idata.instance_data_rid));
						} else if (base_type == RSE::INSTANCE_DECAL) {
							cull_result.rt_decal_instances.push_back(RID::from_uint64(idata.instance_data_rid));
						} else if (base_type == RSE::INSTANCE_MESH || base_type == RSE::INSTANCE_MULTIMESH) {
							cull_result.rt_geometry_instances.push_back(idata.instance_geometry);
							mesh_visible = true; // For skinned/deformed meshes..
						} else if (base_type == RSE::INSTANCE_PARTICLES) {
							if (particles_requested ? !RSG::particles_storage->particles_is_inactive(idata.base_rid) : _scene_particles_request_process(cull_data, idata.base_rid)) {
								cull_result.rt_geometry_instances.push_back(idata.instance_geometry);
							}
						}
					}
				}
			}
		}

#undef HIDDEN_BY_VISIBILITY_CHECKS
#undef LAYER_CHECK
#undef IN_FRUSTUM
#undef VIS_RANGE_CHECK
#undef VIS_PARENT_CHECK
#undef VIS_CHECK
#undef OCCLUSION_CULLED

		for (uint32_t j = 0; j < cull_data.cull->sdfgi.region_count; j++) {
			if (cull_data.scenario->instance_aabbs[i].in_aabb(cull_data.cull->sdfgi.region_aabb[j])) {
				uint32_t base_type = idata.flags & InstanceData::FLAG_BASE_TYPE_MASK;

				if (base_type == RSE::INSTANCE_LIGHT) {
					InstanceLightData *instance_light = (InstanceLightData *)idata.instance->base_data;
					if (instance_light->bake_mode == RSE::LIGHT_BAKE_STATIC && cull_data.cull->sdfgi.region_cascade[j] <= instance_light->max_sdfgi_cascade) {
						if (sdfgi_last_light_index != i || sdfgi_last_light_cascade != cull_data.cull->sdfgi.region_cascade[j]) {
							sdfgi_last_light_index = i;
							sdfgi_last_light_cascade = cull_data.cull->sdfgi.region_cascade[j];
							cull_result.sdfgi_cascade_lights[sdfgi_last_light_cascade].push_back(instance_light->instance);
						}
					}
				} else if ((1 << base_type) & RSE::INSTANCE_GEOMETRY_MASK) {
					if ((idata.flags & InstanceData::FLAG_USES_BAKED_LIGHT) && (cull_data.visible_layers & idata.layer_mask)) {
						cull_result.sdfgi_region_geometry_instances[j].push_back(idata.instance_geometry);
						mesh_visible = true;
					}
				}
			}
		}

		if (mesh_visible && cull_data.scenario->instance_data[i].flags & InstanceData::FLAG_USES_MESH_INSTANCE) {
			cull_result.mesh_instances.push_back(cull_data.scenario->instance_data[i].instance->mesh_instance);
		}
	}
}

bool RendererSceneCull::_scene_particles_request_process(CullData &p_cull_data, RID p_particles) {
	if (RSG::particles_storage->particles_is_inactive(p_particles)) {
		return false;
	}
	p_cull_data.cull->lock.lock();
	RSG::particles_storage->particles_request_process(p_particles);
	p_cull_data.cull->lock.unlock();

	RS::get_singleton()->call_on_render_thread(callable_mp_static(&RendererSceneCull::_scene_particles_set_view_axis).bind(p_particles, -p_cull_data.cam_transform.basis.get_column(2).normalized(), p_cull_data.cam_transform.basis.get_column(1).normalized()));
	RenderingServerDefault::redraw_request();
	return true;
}

void RendererSceneCull::_scene_particles_set_view_axis(RID p_particles, const Vector3 &p_axis, const Vector3 &p_up_axis) {
	RSG::particles_storage->particles_set_view_axis(p_particles, p_axis, p_up_axis);
}

// A positional light's size on screen (its range's diameter over the viewport's): what the shadow atlas sizes its
// shadow by, and part of its importance for the shadow budget.
float RendererSceneCull::_light_screen_coverage(Instance *ins, const RendererSceneRender::CameraData *p_camera_data) {
	float coverage = 0.f;

	Transform3D cam_xf = p_camera_data->main_transform;
	float zn = p_camera_data->main_projection.get_z_near();
	Plane p(-cam_xf.basis.get_column(2), cam_xf.origin + cam_xf.basis.get_column(2) * -zn); //camera near plane

	// near plane half width and height
	Vector2 vp_half_extents = p_camera_data->main_projection.get_viewport_half_extents();

	switch (RSG::light_storage->light_get_type(ins->base)) {
		case RSE::LIGHT_OMNI: {
			float radius = RSG::light_storage->light_get_param(ins->base, RSE::LIGHT_PARAM_RANGE);

			//get two points parallel to near plane
			Vector3 points[2] = {
				ins->transform.origin,
				ins->transform.origin + cam_xf.basis.get_column(0) * radius
			};

			if (!p_camera_data->is_orthogonal) {
				//if using perspetive, map them to near plane
				for (int j = 0; j < 2; j++) {
					if (p.distance_to(points[j]) < 0) {
						points[j].z = -zn; //small hack to keep size constant when hitting the screen
					}

					p.intersects_segment(cam_xf.origin, points[j], &points[j]); //map to plane
				}
			}

			float screen_diameter = points[0].distance_to(points[1]) * 2;
			coverage = screen_diameter / (vp_half_extents.x + vp_half_extents.y);
		} break;
		case RSE::LIGHT_SPOT: {
			float radius = RSG::light_storage->light_get_param(ins->base, RSE::LIGHT_PARAM_RANGE);
			float angle = RSG::light_storage->light_get_param(ins->base, RSE::LIGHT_PARAM_SPOT_ANGLE);

			float w = radius * Math::sin(Math::deg_to_rad(angle));
			float d = radius * Math::cos(Math::deg_to_rad(angle));

			Vector3 base = ins->transform.origin - ins->transform.basis.get_column(2).normalized() * d;

			Vector3 points[2] = {
				base,
				base + cam_xf.basis.get_column(0) * w
			};

			if (!p_camera_data->is_orthogonal) {
				//if using perspetive, map them to near plane
				for (int j = 0; j < 2; j++) {
					if (p.distance_to(points[j]) < 0) {
						points[j].z = -zn; //small hack to keep size constant when hitting the screen
					}

					p.intersects_segment(cam_xf.origin, points[j], &points[j]); //map to plane
				}
			}

			float screen_diameter = points[0].distance_to(points[1]) * 2;
			coverage = screen_diameter / (vp_half_extents.x + vp_half_extents.y);

		} break;
		case RSE::LIGHT_AREA: {
			float diagonal = RSG::light_storage->light_area_get_size(ins->base).length();
			float radius = RSG::light_storage->light_get_param(ins->base, RSE::LIGHT_PARAM_RANGE) + diagonal;

			//get two points parallel to near plane
			Vector3 points[2] = {
				ins->transform.origin,
				ins->transform.origin + cam_xf.basis.get_column(0) * radius
			};

			if (!p_camera_data->is_orthogonal) {
				//if using perspetive, map them to near plane
				for (int j = 0; j < 2; j++) {
					if (p.distance_to(points[j]) < 0) {
						points[j].z = -zn; //small hack to keep size constant when hitting the screen
					}

					p.intersects_segment(cam_xf.origin, points[j], &points[j]); //map to plane
				}
			}

			float screen_diameter = points[0].distance_to(points[1]) * 2;
			coverage = screen_diameter / (vp_half_extents.x + vp_half_extents.y);
		} break;
		default: {
			ERR_PRINT("Invalid Light Type");
		}
	}
	return coverage;
}

void RendererSceneCull::_render_scene(const RendererSceneRender::CameraData *p_camera_data, const Ref<RenderSceneBuffers> &p_render_buffers, RID p_environment, RID p_force_camera_attributes, RID p_compositor, uint32_t p_visible_layers, RID p_scenario, RID p_viewport, RID p_shadow_atlas, RID p_reflection_probe, int p_reflection_probe_pass, float p_screen_mesh_lod_threshold, float p_window_output_max_value, bool p_using_shadows, RenderingServerTypes::RenderInfo *r_render_info) {
	Instance *render_reflection_probe = instance_owner.get_or_null(p_reflection_probe); //if null, not rendering to it

	// Prepare the light - camera volume culling system.
	light_culler->prepare_camera(p_camera_data->main_transform, p_camera_data->main_projection);

	Scenario *scenario = scenario_owner.get_or_null(p_scenario);
	Vector3 camera_position = p_camera_data->main_transform.origin;

	ERR_FAIL_COND(p_render_buffers.is_null());

	if (p_reflection_probe.is_null()) {
		const Size2i perf_size = p_render_buffers->get_render_size();
		perf_render_begin(RSG::rasterizer->get_frame_number(), int64_t(perf_size.x) * perf_size.y * int64_t(scenario->instance_data.size()));
	} else {
		perf_render_skip();
	}

	render_pass++;

	scene_render->set_scene_pass(render_pass);

	if (p_reflection_probe.is_null()) {
		//no rendering code here, this is only to set up what needs to be done, request regions, etc.
		scene_render->sdfgi_update(p_render_buffers, p_environment, camera_position); //update conditions for SDFGI (whether its used or not)
	}

	// MultiMeshes fading themselves pick each record's form on the GPU (RenderForwardClustered::_mm_cull_element(), the
	// same conditions): the camera's raster views, not path traced, not reflection probes; under multiview on Mobile alone.
	visibility_record_ranges = scene_render->supports_multimesh_record_ranges(p_camera_data->view_count) && GLOBAL_GET_CACHED(bool, "rendering/gpu_driven/multimesh_visibility_range") && p_reflection_probe.is_null() && !scene_render->pathtracing_is_used(p_environment, p_viewport);

	{
		Vector3 *held = scenario->viewport_shadow_record_eyes.getptr(p_viewport);
		if (!held) {
			held = &scenario->viewport_shadow_record_eyes.insert(p_viewport, camera_position)->value;
		} else if (held->distance_to(camera_position) > SHADOW_RECORD_EYE_STEP) {
			*held = camera_position;
		}
		shadow_record_eye = *held;
		scene_render->set_shadow_record_eye(shadow_record_eye);
	}

	RENDER_TIMESTAMP("Update Visibility Dependencies");

	if (scenario->instance_visibility.get_bin_count() > 0) {
		if (!scenario->viewport_visibility_masks.has(p_viewport)) {
			scenario_add_viewport_visibility_mask(scenario->self, p_viewport);
		}

		VisibilityCullData visibility_cull_data;
		visibility_cull_data.scenario = scenario;
		visibility_cull_data.viewport_mask = scenario->viewport_visibility_masks[p_viewport];
		visibility_cull_data.camera_position = camera_position;

		for (int i = scenario->instance_visibility.get_bin_count() - 1; i > 0; i--) { // We skip bin 0
			visibility_cull_data.cull_offset = scenario->instance_visibility.get_bin_start(i);
			visibility_cull_data.cull_count = scenario->instance_visibility.get_bin_size(i);

			if (visibility_cull_data.cull_count == 0) {
				continue;
			}

			if (visibility_cull_data.cull_count > thread_cull_threshold) {
				WorkerThreadPool::GroupID group_task = WorkerThreadPool::get_singleton()->add_template_group_task(this, &RendererSceneCull::_visibility_cull_threaded, &visibility_cull_data, WorkerThreadPool::get_singleton()->get_thread_count(), -1, true, SNAME("VisibilityCullInstances"));
				WorkerThreadPool::get_singleton()->wait_for_group_task_completion(group_task);
			} else {
				_visibility_cull(visibility_cull_data, visibility_cull_data.cull_offset, visibility_cull_data.cull_offset + visibility_cull_data.cull_count);
			}
		}
	}

	RENDER_TIMESTAMP("Cull 3D Scene");

	//rasterizer->set_camera(p_camera_data->main_transform, p_camera_data.main_projection, p_camera_data.is_orthogonal);

	/* STEP 2 - CULL */

	Vector<Plane> planes = p_camera_data->main_projection.get_projection_planes(p_camera_data->main_transform);
	cull.frustum = Frustum(planes);

	// RT: build wider AABB cull volume for TLAS and light gathering.
	cull.rt_enabled = p_reflection_probe.is_null() && scene_render->pathtracing_is_used(p_environment, p_viewport);
	cull.raster_list_used = !cull.rt_enabled || scene_render->pathtracing_uses_raster_list();
	cull.relief_signature = hash_murmur3_one_float(GLOBAL_GET_CACHED(float, "rendering/pathtracing/displacement_fade_start_pixels"), hash_murmur3_one_float(GLOBAL_GET_CACHED(float, "rendering/pathtracing/displacement_fade_end_pixels")));
	cull.motion_bound_still = GLOBAL_GET_CACHED(bool, "rendering/lights_and_shadows/directional_shadow/cached_motion_bound");
	cull.rt_gather = cull.rt_enabled || (p_reflection_probe.is_null() && scene_render->raytraced_gi_is_used(p_environment, p_viewport) && scene_render->raytraced_gi_fits(p_render_buffers));
	if (cull.rt_gather) {
		float z_far = p_camera_data->main_projection.get_z_far();
		// Off-screen geometry farther than this stays out of the trace (shadows, reflections, bounce).
		const float rt_max_distance = GLOBAL_GET_CACHED(float, "rendering/pathtracing/cull_max_distance");
		if (rt_max_distance > 0.0f) {
			z_far = MIN(z_far, rt_max_distance);
		}
		Vector3 cam_origin = p_camera_data->main_transform.origin;
		cull.rt_aabb = AABB(cam_origin - Vector3(z_far, z_far, z_far), Vector3(z_far, z_far, z_far) * 2.0);
		cull.rt_cam_origin = cam_origin;
		// Degrees of angular radius under which an off-screen instance is left out.
		const float rt_min_size = GLOBAL_GET_CACHED(float, "rendering/pathtracing/cull_min_size");
		cull.rt_min_size_ratio = rt_min_size > 0.0f ? Math::tan(Math::deg_to_rad(rt_min_size)) : 0.0;
	}

	// The directional casters whose shadows fall only where the camera sees nothing are left out
	// (_cull_hidden_shadow_casters). Volumetric fog reads the shadows along the view rays, in front of the depth
	// (docs/ideas/shadow-receiver-cull-fog.md): the CPU's mask counts all the camera's air up to the fog's length, the
	// GPU's (per MultiMesh record) the froxels the screen reads. Neither with cull_hidden_casters_in_fog off.
	const bool fog = scene_render->is_environment(p_environment) && scene_render->environment_get_volumetric_fog_enabled(p_environment);
	const bool hidden_casters = !cull.rt_enabled && GLOBAL_GET_CACHED(bool, "rendering/lights_and_shadows/directional_shadow/cull_hidden_casters");
	const bool in_fog = !fog || (GLOBAL_GET_CACHED(bool, "rendering/lights_and_shadows/directional_shadow/cull_hidden_casters_in_fog") && !p_camera_data->main_projection.is_orthogonal());
	cull.receiver_mask = hidden_casters && in_fog;
	cull.receiver_mask_gpu = hidden_casters && in_fog && p_reflection_probe.is_null() && p_camera_data->view_count == 1 && scene_render->shadow_receiver_masks_used(p_render_buffers);
	cull.receiver_mask_boxes = cull.receiver_mask_gpu && scene_render->shadow_receiver_masks_from_culling();
	cull.kept_receiver_grow = 0.0;
	cull.receiver_fog_length = fog ? real_t(scene_render->environment_get_volumetric_fog_length(p_environment)) : 0.0;

	Vector<RID> directional_lights;
	// directional lights
	{
		cull.shadow_count = 0;

		Vector<Instance *> lights_with_shadow;

		for (Instance *E : scenario->directional_lights) {
			if (!E->visible || !(E->layer_mask & p_visible_layers)) {
				continue;
			}

			if (directional_lights.size() >= RendererSceneRender::MAX_DIRECTIONAL_LIGHTS) {
				break;
			}

			InstanceLightData *light = static_cast<InstanceLightData *>(E->base_data);

			//check shadow..

			if (light) {
				if (p_using_shadows && p_shadow_atlas.is_valid() && RSG::light_storage->light_has_shadow(E->base) && !(RSG::light_storage->light_get_type(E->base) == RSE::LIGHT_DIRECTIONAL && RSG::light_storage->light_directional_get_sky_mode(E->base) == RSE::LIGHT_DIRECTIONAL_SKY_MODE_SKY_ONLY)) {
					lights_with_shadow.push_back(E);
				}
				//add to list
				directional_lights.push_back(light->instance);
			}
		}

		_release_idle_shadow_views();
		if (!lights_with_shadow.is_empty()) {
			shadow_view_slot = shadow_view_slots.take(p_viewport, RSG::rasterizer->get_frame_number());
			RSG::light_storage->set_directional_shadow_view(shadow_view_slot);
		}
		RSG::light_storage->set_directional_shadow_count(lights_with_shadow.size());

		for (int i = 0; i < lights_with_shadow.size(); i++) {
			_light_instance_setup_directional_shadow(i, lights_with_shadow.size(), p_viewport, lights_with_shadow[i], p_camera_data->main_transform, p_camera_data->main_projection, p_camera_data->is_orthogonal, p_camera_data->vaspect);
		}
	}

	{ //sdfgi
		cull.sdfgi.region_count = 0;

		if (p_reflection_probe.is_null()) {
			cull.sdfgi.cascade_light_count = 0;

			uint32_t prev_cascade = 0xFFFFFFFF;
			uint32_t pending_region_count = scene_render->sdfgi_get_pending_region_count(p_render_buffers);

			for (uint32_t i = 0; i < pending_region_count; i++) {
				cull.sdfgi.region_aabb[i] = scene_render->sdfgi_get_pending_region_bounds(p_render_buffers, i);
				uint32_t region_cascade = scene_render->sdfgi_get_pending_region_cascade(p_render_buffers, i);
				cull.sdfgi.region_cascade[i] = region_cascade;

				if (region_cascade != prev_cascade) {
					cull.sdfgi.cascade_light_index[cull.sdfgi.cascade_light_count] = region_cascade;
					cull.sdfgi.cascade_light_count++;
					prev_cascade = region_cascade;
				}
			}

			cull.sdfgi.region_count = pending_region_count;
		}
	}

	scene_cull_result.clear();

	{
		uint64_t cull_from = 0;
		uint64_t cull_to = scenario->instance_data.size();

		CullData cull_data;

		//prepare for eventual thread usage
		cull_data.cull = &cull;
		cull_data.scenario = scenario;
		cull_data.shadow_atlas = p_shadow_atlas;
		cull_data.cam_transform = p_camera_data->main_transform;
		cull_data.visible_layers = p_visible_layers;
		cull_data.render_reflection_probe = render_reflection_probe;
		// Without the raster draw the buffer isn't updated (render_camera): the frustum alone decides what is on screen.
		cull_data.occlusion_buffer = cull.raster_list_used ? RendererSceneOcclusionCull::get_singleton()->buffer_get_ptr(p_viewport) : nullptr;
		cull_data.camera_matrix = &p_camera_data->main_projection;
		cull_data.visibility_viewport_mask = scenario->viewport_visibility_masks.has(p_viewport) ? scenario->viewport_visibility_masks[p_viewport] : 0;
		if (cull.kept_receiver_grow > 0.0) {
			Vector<Plane> grown = cull.frustum.planes;
			for (Plane &plane : grown) {
				plane.d += cull.kept_receiver_grow; // (They face outward.)
			}
			cull.kept_receiver_frustum = Frustum(grown);
		}
#ifdef DEBUG_CULL_TIME
		uint64_t time_from = OS::get_singleton()->get_ticks_usec();
#endif

		if (cull_to > thread_cull_threshold) {
			//multiple threads
			for (InstanceCullResult &thread : scene_cull_result_threads) {
				thread.clear();
			}

			WorkerThreadPool::GroupID group_task = WorkerThreadPool::get_singleton()->add_template_group_task(this, &RendererSceneCull::_scene_cull_threaded, &cull_data, scene_cull_result_threads.size(), -1, true, SNAME("RenderCullInstances"));
			WorkerThreadPool::get_singleton()->wait_for_group_task_completion(group_task);

			for (InstanceCullResult &thread : scene_cull_result_threads) {
				scene_cull_result.append_from(thread);
			}

		} else {
			//single threaded
			_scene_cull(cull_data, scene_cull_result, cull_from, cull_to);
		}
		if (cull.receiver_mask) {
			_cull_hidden_shadow_casters(p_camera_data->main_transform, p_camera_data->main_projection);
		}

#ifdef DEBUG_CULL_TIME
		static float time_avg = 0;
		static uint32_t time_count = 0;
		time_avg += double(OS::get_singleton()->get_ticks_usec() - time_from) / 1000.0;
		time_count++;
		print_line("time taken: " + rtos(time_avg / time_count));
#endif

		if (scene_cull_result.mesh_instances.size()) {
			for (uint64_t i = 0; i < scene_cull_result.mesh_instances.size(); i++) {
				RSG::mesh_storage->mesh_instance_check_for_update(scene_cull_result.mesh_instances[i]);
			}
			RSG::mesh_storage->update_mesh_instances();
		}
	}

	//render shadows

	max_shadows_used = 0;

	if (p_using_shadows) { //setup shadow maps

		// Directional Shadows

		uint32_t shadow_views = 0;
		uint32_t shadow_views_masked = 0;
		uint32_t shadow_cascades = 0;
		uint32_t shadow_layers[2] = {}; // Near and far ones.
		uint32_t shadow_layers_kept[2] = {};
		uint32_t shadow_kept_movers = 0;
		uint32_t shadow_turns = 0;
		uint32_t shadow_turns_masked = 0;
		for (uint32_t i = 0; i < cull.shadow_count; i++) {
			InstanceLightData::ShadowView *view = cull.shadows[i].view;
			bool cached_drawn = false;
			for (uint32_t j = 0; j < cull.shadows[i].cascade_count; j++) {
				const Cull::Shadow::Cascade &c = cull.shadows[i].cascades[j];
				shadow_cascades++;
				//			print_line("shadow " + itos(i) + " cascade " + itos(j) + " elements: " + itos(c.cull_result.size()));
				RSG::light_storage->light_instance_set_shadow_transform(cull.shadows[i].light_instance, c.projection, c.transform, c.zfar, c.split, j, c.shadow_texel_size, c.bias_scale, c.range_begin, c.uv_scale);
				const bool movers_apart = c.movers_apart && view && !cull.rt_enabled;
				PagedArray<RenderGeometryInstance *> &movers = scene_cull_result.directional_shadows[i].cascade_mover_instances[j];
				if (max_shadows_used == MAX_UPDATE_SHADOWS || !(cull.shadows[i].drawn_cascades & (1u << j))) {
					if (movers_apart && max_shadows_used < MAX_UPDATE_SHADOWS) {
						// Kept: only what goes places is drawn into it, or cleared out of it once nothing does.
						InstanceLightData::ShadowView::KeptCascade &k = view->kept_cascades[j];
						k.redraw = k.redraw || scene_cull_result.directional_shadows[i].cascade_mover_started[j];
						if (movers.size() > 0 || k.movers_drawn) {
							RendererSceneRender::RenderShadowData &rsd = render_shadow_data[max_shadows_used++];
							rsd.light = cull.shadows[i].light_instance;
							rsd.pass = j;
							rsd.cached = true;
							rsd.static_redraw = false;
							rsd.movers_only = true;
							shadow_kept_movers++;
							rsd.mover_save = !k.movers_saved;
							rsd.mover_restore = k.movers_drawn;
							k.movers_saved = true;
							k.movers_drawn = movers.size() > 0;
							rsd.mover_instances.merge_unordered(movers);
						}
					}
					if (c.cached && view && view->static_dirty) {
						// The change that asks for new layers is met by the cascades drawn now: this one starts over at its turn.
						view->cached_cascades[j].valid = false;
					}
					continue;
				}
				RendererSceneRender::RenderShadowData &rsd = render_shadow_data[max_shadows_used];
				rsd.light = cull.shadows[i].light_instance;
				rsd.pass = j;
				rsd.receiver_masked = c.gpu_masked || c.moving_masked;
				shadow_views++;
				shadow_views_masked += rsd.receiver_masked || c.masked;
				shadow_turns += c.in_turns;
				shadow_turns_masked += c.in_turns && (rsd.receiver_masked || c.masked);
				rsd.receiver_grid = cull.receiver_mask_boxes && c.masked && !scene_cull_result.directional_shadows[i].cascade_candidates[j].is_empty() ? shadow_receiver_grids.ptr() + (i * RendererSceneRender::MAX_DIRECTIONAL_LIGHT_CASCADES + j) * RendererSceneRender::RenderShadowData::RECEIVER_GRID * RendererSceneRender::RenderShadowData::RECEIVER_GRID : nullptr;
				rsd.receiver_near = c.receiver_near;
				rsd.receiver_far = c.receiver_far;
				rsd.soft_expand = c.soft_expand;
				rsd.receiver_grow = c.receiver_grow;
				rsd.receiver_move = c.receiver_move;
				rsd.caster_planes.clear();
				for (const Plane &plane : c.frustum.planes) {
					rsd.caster_planes.push_back(plane);
				}
				light_culler->get_directional_cull_planes(i, j, rsd.caster_planes);
				rsd.instances.merge_unordered(scene_cull_result.directional_shadows[i].cascade_geometry_instances[j]);
				if (c.cached && view && cull.rt_enabled) {
					// Path tracing draws no shadow map: the layer is not kept up to date, so it starts over after.
					view->cached_cascades[j].valid = false;
				} else if (c.cached && view) {
					_plan_cached_cascade(view, j, c, cull.shadows[i].light_instance, cull.shadows[i].light_base, scene_cull_result.directional_shadows[i].cascade_still_casters[j], rsd);
					rsd.dynamic_instances.merge_unordered(scene_cull_result.directional_shadows[i].cascade_dynamic_instances[j]);
					cached_drawn = true;
					shadow_layers[c.cached_far]++;
					shadow_layers_kept[c.cached_far] += !rsd.static_redraw;
					if (movers_apart && movers.size() > 0) {
						InstanceLightData::ShadowView::KeptCascade &k = view->kept_cascades[j];
						rsd.mover_save = true;
						k.movers_saved = true;
						k.movers_drawn = true;
						rsd.mover_instances.merge_unordered(movers);
					}
				}
				max_shadows_used++;
			}
			if (cached_drawn && view) {
				view->static_dirty = false;
			}
		}
		if (perf_render_counted()) {
			// Path tracing plans the cascades but gathers no caster and draws none.
			perf_feature_set(PERF_SHADOW_VIEWS, cull.rt_enabled ? 0 : shadow_views);
			perf_feature_set(PERF_SHADOW_VIEWS_MASKED, cull.rt_enabled ? 0 : shadow_views_masked);
			perf_feature_set(PERF_SHADOW_CASCADES, cull.rt_enabled ? 0 : shadow_cascades);
			if (!cull.rt_enabled) {
				perf_feature_add(PERF_SHADOW_VIEWS_TOTAL, shadow_views);
				perf_feature_add(PERF_SHADOW_CASCADES_TOTAL, shadow_cascades);
				perf_feature_add(PERF_SHADOW_NEAR_LAYERS_TOTAL, shadow_layers[0]);
				perf_feature_add(PERF_SHADOW_NEAR_LAYERS_KEPT_TOTAL, shadow_layers_kept[0]);
				perf_feature_add(PERF_SHADOW_FAR_LAYERS_TOTAL, shadow_layers[1]);
				perf_feature_add(PERF_SHADOW_FAR_LAYERS_KEPT_TOTAL, shadow_layers_kept[1]);
				perf_feature_add(PERF_SHADOW_KEPT_MOVERS_TOTAL, shadow_kept_movers);
				perf_feature_add(PERF_SHADOW_TURNS_TOTAL, shadow_turns);
				perf_feature_add(PERF_SHADOW_TURNS_MASKED_TOTAL, shadow_turns_masked);
			}
		}

		// Positional Shadows, by importance (docs/ideas/engine-gaps-from-game.md, E): as Unreal's per-light shadow
		// priority and HDRP's "max shadows on screen", the lights are taken brightest-and-largest first (energy times
		// their size on screen), so when the atlas fills it is the least important that go without, not whichever
		// came last; and with rendering/lights_and_shadows/positional_shadow/max_shadowed_lights above 0 only that many
		// keep a shadow (the rest give their atlas space back). Far lamps already redraw moving casters less often.
		// Path tracing never draws the atlas, so don't let it record shadows as up to date.
		LocalVector<PositionalShadowOrder> positional_shadow_order;
		if (p_shadow_atlas.is_valid() && !cull.rt_enabled) {
			for (uint32_t i = 0; i < (uint32_t)scene_cull_result.lights.size(); i++) {
				Instance *ins = scene_cull_result.lights[i];
				InstanceLightData *light = static_cast<InstanceLightData *>(ins->base_data);
				if (!RSG::light_storage->light_instance_is_shadow_visible_at_position(light->instance, camera_position)) {
					continue;
				}
				const float coverage = _light_screen_coverage(ins, p_camera_data);
				// A light that held its shadow last frame counts as half again as important, so two lights near the
				// budget's edge, or a flickering one, don't trade the shadow back and forth each frame.
				const float importance = coverage * MAX(RSG::light_storage->light_get_param(ins->base, RSE::LIGHT_PARAM_ENERGY), 0.0f) * (light->shadow_budget_kept ? 1.5f : 1.0f);
				positional_shadow_order.push_back({ importance, coverage, i });
			}
			positional_shadow_order.sort_custom<PositionalShadowOrder>();
		}
		if (!positional_shadow_order.is_empty()) {
			// (Unreal's screen multiple: half the larger projection scale, so a radius is a share of the screen)
			positional_shadows_cached = scene_render->supports_cached_shadows();
			small_caster_cull.min_radius = positional_shadows_cached ? GLOBAL_GET_CACHED(float, "rendering/lights_and_shadows/positional_shadow/moving_caster_min_screen_radius") : 0.0f;
			small_caster_cull.eye = p_camera_data->main_transform.origin;
			small_caster_cull.screen_multiple = 0.5 * MAX(Math::abs(p_camera_data->main_projection.columns[0][0]), Math::abs(p_camera_data->main_projection.columns[1][1]));
			small_caster_cull.orthogonal = p_camera_data->is_orthogonal;
		}
		const int max_shadowed = GLOBAL_GET_CACHED(int, "rendering/lights_and_shadows/positional_shadow/max_shadowed_lights");
		for (uint32_t k = 0; k < positional_shadow_order.size(); k++) {
			const uint32_t i = positional_shadow_order[k].index;
			const float coverage = positional_shadow_order[k].coverage;
			Instance *ins = scene_cull_result.lights[i];
			InstanceLightData *light = static_cast<InstanceLightData *>(ins->base_data);
			light->shadow_budget_kept = max_shadowed <= 0 || k < uint32_t(max_shadowed);
			if (!light->shadow_budget_kept) {
				RSG::light_storage->shadow_atlas_release_light(p_shadow_atlas, light->instance);
				continue;
			}

			// We can detect whether multiple cameras are hitting this light, whether or not the shadow is dirty,
			// so that we can turn off tighter caster culling.
			light->detect_light_intersects_multiple_cameras(Engine::get_singleton()->get_frames_drawn());

			// Its kept part holds the forms (near, far, hull) in range from an eye this camera has left.
			if (_lamp_records_changed(light, p_viewport)) {
				light->make_shadow_dirty();
			}

			if (light->is_shadow_dirty()) {
				// Dirty shadows have no need to be drawn if
				// the light volume doesn't intersect the camera frustum.

				// Returns false if the entire light can be culled.
				bool allow_redraw = light_culler->prepare_regular_light(*ins);

				// Directional lights aren't handled here, _light_instance_update_shadow is called from elsewhere.
				// Checking for this in case this changes, as this is assumed.
				DEV_CHECK_ONCE(RSG::light_storage->light_get_type(ins->base) != RSE::LIGHT_DIRECTIONAL);

				// Tighter caster culling to the camera frustum should work correctly with multiple viewports + cameras.
				// The first camera will cull tightly, but if the light is present on more than 1 camera, the second will
				// do a full render, and mark the light as non-dirty.
				// There is however a cost to tighter shadow culling in this situation (2 shadow updates in 1 frame),
				// so we should detect this and switch off tighter caster culling automatically.
				// This is done in the logic for `decrement_shadow_dirty()`.
				// Only movers changed: a lamp small on screen redraws them every 2nd to 4th frame, its frames spread
				// over the lamps by a phase of its own; a change to its still casters or to itself redraws at once.
				// By its size on screen (the coverage that sizes its atlas slot), as Unreal's virtual shadow maps
				// and HDRP's dynamic rescale pick a local light's shadow detail: a telephoto camera 90 m off sees
				// the lamp over its subject as large as a wide one at 30 m, and it updates every frame. Each halving
				// of the size below moving_caster_full_rate_coverage adds a frame (rendering/lights_and_shadows/
				// positional_shadow/moving_caster_update: 0 every frame, 1 by distance as before, 2 by screen size).
				// (a light that moved, still casters' part kept or not, redraws at once: its matrices changed)
				if (allow_redraw && !light->static_shadow_dirty && !light->moved_since_drawn) {
					const int mode = GLOBAL_GET_CACHED(int, "rendering/lights_and_shadows/positional_shadow/moving_caster_update");
					uint32_t every = 1;
					if (mode == 1) {
						const real_t d = p_camera_data->main_transform.origin.distance_to(ins->transform.origin);
						every = d < SHADOW_NEAR_M ? 1 : (d < SHADOW_NEAR_M * 2 ? 2 : (d < SHADOW_NEAR_M * 3 ? 3 : 4));
					} else if (mode == 2) {
						const float full = GLOBAL_GET_CACHED(float, "rendering/lights_and_shadows/positional_shadow/moving_caster_full_rate_coverage");
						every = coverage >= full ? 1 : (coverage >= full * 0.5f ? 2 : (coverage >= full * 0.25f ? 3 : 4));
					}
					if (every > 1 && (Engine::get_singleton()->get_frames_drawn() + (uint64_t(ins->base.get_id()) * 2654435761u >> 8)) % every != 0) {
						allow_redraw = false;
					}
				}
				if (allow_redraw) {
					light->last_version++;
					light->decrement_shadow_dirty();
					light->moved_since_drawn = false;
				}
			}

			bool redraw = RSG::light_storage->shadow_atlas_update_light(p_shadow_atlas, light->instance, coverage, light->last_version);

			if (redraw && max_shadows_used < MAX_UPDATE_SHADOWS) {
				//must redraw!
				bool full = false;
				if (!_lamp_shadow_begin(ins, p_shadow_atlas, full)) {
					RENDER_TIMESTAMP("> Render Light3D " + itos(i));
					if (full || _light_instance_update_shadow(ins, scenario, p_visible_layers)) {
						light->make_shadow_dirty_moving();
					}
					_lamp_records_drawn(light, p_viewport);
					RENDER_TIMESTAMP("< Render Light3D " + itos(i));
				}
			} else {
				if (redraw) {
					light->make_shadow_dirty();
				}
			}
		}
		_update_lamp_shadows(scenario, p_visible_layers, p_viewport);
	}

	//render SDFGI

	{
		// Q: Should this whole block be skipped if we're rendering our reflection probe?

		sdfgi_update_data.update_static = false;

		if (cull.sdfgi.region_count > 0) {
			//update regions
			for (uint32_t i = 0; i < cull.sdfgi.region_count; i++) {
				render_sdfgi_data[i].instances.merge_unordered(scene_cull_result.sdfgi_region_geometry_instances[i]);
				render_sdfgi_data[i].region = i;
			}
			//check if static lights were culled
			bool static_lights_culled = false;
			for (uint32_t i = 0; i < cull.sdfgi.cascade_light_count; i++) {
				if (scene_cull_result.sdfgi_cascade_lights[i].size()) {
					static_lights_culled = true;
					break;
				}
			}

			if (static_lights_culled) {
				sdfgi_update_data.static_cascade_count = cull.sdfgi.cascade_light_count;
				sdfgi_update_data.static_cascade_indices = cull.sdfgi.cascade_light_index;
				sdfgi_update_data.static_positional_lights = scene_cull_result.sdfgi_cascade_lights;
				sdfgi_update_data.update_static = true;
			}
		}

		if (p_reflection_probe.is_null()) {
			sdfgi_update_data.directional_lights = &directional_lights;
			sdfgi_update_data.positional_light_instances = scenario->dynamic_lights.ptr();
			sdfgi_update_data.positional_light_count = scenario->dynamic_lights.size();
		}
	}

	//append the directional lights to the lights culled
	for (int i = 0; i < directional_lights.size(); i++) {
		scene_cull_result.light_instances.push_back(directional_lights[i]);
	}

	RID camera_attributes;
	if (p_force_camera_attributes.is_valid()) {
		camera_attributes = p_force_camera_attributes;
	} else {
		camera_attributes = scenario->camera_attributes;
	}

	/* PROCESS GEOMETRY AND DRAW SCENE */

	RID occluders_tex;
	const RendererSceneRender::CameraData *prev_camera_data = p_camera_data;
	if (p_viewport.is_valid()) {
		occluders_tex = RSG::viewport->viewport_get_occluder_debug_texture(p_viewport);
		prev_camera_data = RSG::viewport->viewport_get_prev_camera_data(p_viewport);
	}

	RendererSceneRender::RTCullData rt_cull;
	rt_cull.instances = &scene_cull_result.rt_geometry_instances;
	rt_cull.lights = &scene_cull_result.rt_light_instances;
	rt_cull.decals = &scene_cull_result.rt_decal_instances;
	if (!rt_rest_variant_sets.is_empty() && scene_cull_result.rt_geometry_instances.size() > 0) {
		_rt_resolve_rest_variant_sets(scene_cull_result.rt_geometry_instances);
		rt_cull.rest_variant_sets = &rt_rest_variant_frame_sets;
	}

	if (!smoke_shadow_instances.is_empty() && p_reflection_probe.is_null()) {
		_gather_smoke_casters(scenario, p_visible_layers);
		scene_render->set_smoke_shadow_casters(smoke_shadow_casters.ptr(), smoke_shadow_casters.size());
	} else {
		scene_render->set_smoke_shadow_casters(nullptr, 0);
	}

	RENDER_TIMESTAMP("Render 3D Scene");
	scene_render->set_render_scenario(p_scenario);
	scene_render->render_scene(p_render_buffers, p_camera_data, prev_camera_data, scene_cull_result.geometry_instances, scene_cull_result.light_instances, scene_cull_result.reflections, scene_cull_result.voxel_gi_instances, scene_cull_result.decals, scene_cull_result.lightmaps, scene_cull_result.fog_volumes, p_environment, camera_attributes, p_compositor, p_shadow_atlas, occluders_tex, p_reflection_probe.is_valid() ? RID() : scenario->reflection_atlas, p_reflection_probe, p_reflection_probe_pass, p_screen_mesh_lod_threshold, render_shadow_data, max_shadows_used, render_sdfgi_data, cull.sdfgi.region_count, p_window_output_max_value, &sdfgi_update_data, r_render_info, &rt_cull, p_viewport);

	if (p_viewport.is_valid()) {
		RSG::viewport->viewport_set_prev_camera_data(p_viewport, p_camera_data);
	}

	for (uint32_t i = 0; i < max_shadows_used; i++) {
		render_shadow_data[i].instances.clear();
		render_shadow_data[i].dynamic_instances.clear();
		render_shadow_data[i].mover_instances.clear();
		render_shadow_data[i].movers_only = false;
		render_shadow_data[i].mover_save = false;
		render_shadow_data[i].mover_restore = false;
		for (int r = 0; r < render_shadow_data[i].redraw_rect_count; r++) {
			render_shadow_data[i].redraw_instances[r].clear();
		}
		render_shadow_data[i].redraw_rect_count = 0;
		render_shadow_data[i].scroll = false;
		render_shadow_data[i].build_instances.clear();
		render_shadow_data[i].build_layer = -1;
		render_shadow_data[i].cached = false;
		render_shadow_data[i].static_redraw = true;
		render_shadow_data[i].receiver_masked = false;
		render_shadow_data[i].receiver_grid = nullptr;
	}
	max_shadows_used = 0;

	for (uint32_t i = 0; i < cull.sdfgi.region_count; i++) {
		render_sdfgi_data[i].instances.clear();
	}
}

RID RendererSceneCull::_render_get_environment(RID p_camera, RID p_scenario) {
	Camera *camera = camera_owner.get_or_null(p_camera);
	if (camera && scene_render->is_environment(camera->env)) {
		return camera->env;
	}

	Scenario *scenario = scenario_owner.get_or_null(p_scenario);
	if (!scenario) {
		return RID();
	}
	if (scene_render->is_environment(scenario->environment)) {
		return scenario->environment;
	}

	if (scene_render->is_environment(scenario->fallback_environment)) {
		return scenario->fallback_environment;
	}

	return RID();
}

RID RendererSceneCull::_render_get_compositor(RID p_camera, RID p_scenario) {
	Camera *camera = camera_owner.get_or_null(p_camera);
	if (camera && scene_render->is_compositor(camera->compositor)) {
		return camera->compositor;
	}

	Scenario *scenario = scenario_owner.get_or_null(p_scenario);
	if (scenario && scene_render->is_compositor(scenario->compositor)) {
		return scenario->compositor;
	}

	return RID();
}

void RendererSceneCull::render_empty_scene(const Ref<RenderSceneBuffers> &p_render_buffers, RID p_scenario, RID p_shadow_atlas, float p_window_output_max_value) {
#ifndef _3D_DISABLED
	Scenario *scenario = scenario_owner.get_or_null(p_scenario);

	RID environment;
	if (scenario->environment.is_valid()) {
		environment = scenario->environment;
	} else {
		environment = scenario->fallback_environment;
	}
	RID compositor = scenario->compositor;
	RENDER_TIMESTAMP("Render Empty 3D Scene");

	RendererSceneRender::CameraData camera_data;
	camera_data.set_camera(Transform3D(), Projection(), true, false);

	scene_render->set_render_scenario(RID()); // Nothing of a scenario is drawn.
	scene_render->render_scene(p_render_buffers, &camera_data, &camera_data, PagedArray<RenderGeometryInstance *>(), PagedArray<RID>(), PagedArray<RID>(), PagedArray<RID>(), PagedArray<RID>(), PagedArray<RID>(), PagedArray<RID>(), environment, RID(), compositor, p_shadow_atlas, RID(), scenario->reflection_atlas, RID(), 0, 0, nullptr, 0, nullptr, 0, p_window_output_max_value, nullptr);
#endif
}

bool RendererSceneCull::_render_reflection_probe_step(Instance *p_instance, int p_step, uint32_t p_faces) {
	InstanceReflectionProbeData *reflection_probe = static_cast<InstanceReflectionProbeData *>(p_instance->base_data);
	Scenario *scenario = p_instance->scenario;
	ERR_FAIL_NULL_V(scenario, true);

	RenderingServerDefault::redraw_request(); //update, so it updates in editor

	if (p_step == 0) {
		if (!RSG::light_storage->reflection_probe_instance_begin_render(reflection_probe->instance, scenario->reflection_atlas)) {
			return true; // All full, no atlas entry to render to.
		}
	} else if (!RSG::light_storage->reflection_probe_has_atlas_index(reflection_probe->instance)) {
		// We don't have an atlas to render to, just round off.
		// This is likely due to the atlas being reset.
		// If so the probe will be marked as dirty and start over.
		return true;
	}

	if (p_step == 0) {
		static const Vector3 view_normals[6] = {
			Vector3(+1, 0, 0),
			Vector3(-1, 0, 0),
			Vector3(0, +1, 0),
			Vector3(0, -1, 0),
			Vector3(0, 0, +1),
			Vector3(0, 0, -1)
		};
		static const Vector3 view_up[6] = {
			Vector3(0, -1, 0),
			Vector3(0, -1, 0),
			Vector3(0, 0, +1),
			Vector3(0, 0, -1),
			Vector3(0, -1, 0),
			Vector3(0, -1, 0)
		};

		Vector3 probe_size = RSG::light_storage->reflection_probe_get_size(p_instance->base);
		Vector3 origin_offset = RSG::light_storage->reflection_probe_get_origin_offset(p_instance->base);
		float max_distance = RSG::light_storage->reflection_probe_get_origin_max_distance(p_instance->base);
		float atlas_size = RSG::light_storage->reflection_atlas_get_size(scenario->reflection_atlas);
		float mesh_lod_threshold = RSG::light_storage->reflection_probe_get_mesh_lod_threshold(p_instance->base) / atlas_size;
		bool use_shadows = RSG::light_storage->reflection_probe_renders_shadows(p_instance->base);
		RID shadow_atlas = use_shadows ? scenario->reflection_probe_shadow_atlas : RID();
		RID environment = scenario->environment.is_valid() ? scenario->environment : scenario->fallback_environment;
		Ref<RenderSceneBuffers> render_buffers = RSG::light_storage->reflection_probe_atlas_get_render_buffers(scenario->reflection_atlas);
		for (uint32_t face = 0; face < 6; face++) {
			// Compute distance from origin offset to the actual view distance limit.
			Vector3 edge = view_normals[face] * probe_size / 2;
			float distance = Math::abs(view_normals[face].dot(edge) - view_normals[face].dot(origin_offset));
			max_distance = MAX(max_distance, distance);
			if (!(p_faces & (1u << face))) {
				continue; // Time-sliced: this face keeps what it last rendered (the far plane is as unsliced).
			}

			// Render cubemap side.
			Projection cm;
			cm.set_perspective(90, 1, 0.01, max_distance);

			Transform3D local_view;
			local_view.set_look_at(origin_offset, origin_offset + view_normals[face], view_up[face]);

			RendererSceneRender::CameraData camera_data;
			Transform3D xform = p_instance->transform * local_view;
			camera_data.set_camera(xform, cm, false, false);

			RENDER_TIMESTAMP("Render ReflectionProbe, Face " + itos(face));
			_render_scene(&camera_data, render_buffers, environment, RID(), RID(), RSG::light_storage->reflection_probe_get_cull_mask(p_instance->base), p_instance->scenario->self, RID(), shadow_atlas, reflection_probe->instance, face, mesh_lod_threshold, use_shadows);
			reflection_probe->face_objects[face] = scene_cull_result.geometry_instances.size();
		}

		RSG::light_storage->reflection_probe_instance_end_render(reflection_probe->instance, scenario->reflection_atlas);
	} else {
		// Do roughness postprocess step until it believes it's done.
		RENDER_TIMESTAMP("Post-Process ReflectionProbe, Step " + itos(p_step));
		return RSG::light_storage->reflection_probe_instance_postprocess_step(reflection_probe->instance);
	}

	return false;
}

// Splits a time-sliced probe's faces into turns that draw about as many objects each: the fullest face first, to the turn
// with the least so far that has room (Graham's longest processing time rule). In fixed order opposite faces share a
// turn, and along a street both of those are full, so one frame in three costs twice the others. A split stays until
// another would make its fullest turn a tenth lighter, so that each face is mostly drawn at even intervals.
void RendererSceneCull::_share_probe_faces(InstanceReflectionProbeData &r_probe, uint32_t p_faces_per_turn) {
	const uint32_t turns = 6 / p_faces_per_turn;
	uint32_t split[6] = {};
	uint32_t objects[6] = {};
	uint32_t faces[6] = {};
	uint32_t left = 0x3F;
	while (left != 0) {
		int fullest = -1;
		for (int face = 0; face < 6; face++) {
			if ((left & (1u << face)) && (fullest < 0 || r_probe.face_objects[face] > r_probe.face_objects[fullest])) {
				fullest = face;
			}
		}
		left &= ~(1u << fullest);
		int turn = -1;
		for (uint32_t i = 0; i < turns; i++) {
			if (faces[i] < p_faces_per_turn && (turn < 0 || objects[i] < objects[turn])) {
				turn = i;
			}
		}
		split[turn] |= 1u << fullest;
		objects[turn] += r_probe.face_objects[fullest];
		faces[turn]++;
	}

	bool usable = true; // The split in use, unless the setting changed.
	uint32_t in_use = 0;
	uint32_t wanted = 0;
	for (uint32_t i = 0; i < turns; i++) {
		uint32_t turn_objects = 0;
		uint32_t turn_faces = 0;
		for (int face = 0; face < 6; face++) {
			if (r_probe.slice_faces[i] & (1u << face)) {
				turn_objects += r_probe.face_objects[face];
				turn_faces++;
			}
		}
		usable = usable && turn_faces == p_faces_per_turn;
		in_use = MAX(in_use, turn_objects);
		wanted = MAX(wanted, objects[i]);
	}
	if (!usable || in_use * 9 > wanted * 10) {
		memcpy(r_probe.slice_faces, split, sizeof(split));
	}
}

void RendererSceneCull::render_probes() {
	/* REFLECTION PROBES */

	SelfList<InstanceReflectionProbeData> *ref_probe = reflection_probe_render_list.first();
	Vector<SelfList<InstanceReflectionProbeData> *> done_list;

	bool busy = false;

	if (ref_probe) {
		RENDER_TIMESTAMP("Render ReflectionProbes");

		// UPDATE_ALWAYS time-slicing (see below): 1, 2 or 3 faces a frame, 6 = off.
		int faces_per_frame = GLOBAL_GET_CACHED(int, "rendering/reflections/reflection_probes/update_always_faces_per_frame");
		faces_per_frame = faces_per_frame >= 3 ? (faces_per_frame >= 6 ? 6 : 3) : MAX(faces_per_frame, 1);
		probe_pass++;
		int probe_count = 0;
		for (SelfList<InstanceReflectionProbeData> *rp = ref_probe; rp; rp = rp->next()) {
			probe_count++;
		}

		while (ref_probe) {
			SelfList<InstanceReflectionProbeData> *next = ref_probe->next();
			RID base = ref_probe->self()->owner->base;

			switch (RSG::light_storage->reflection_probe_get_update_mode(base)) {
				case RSE::REFLECTION_PROBE_UPDATE_ONCE: {
					if (busy) { // Already rendering something.
						break;
					}

					bool done = _render_reflection_probe_step(ref_probe->self()->owner, ref_probe->self()->render_step);
					if (done) {
						done_list.push_back(ref_probe);
					} else {
						ref_probe->self()->render_step++;
					}

					busy = true; // Do not render another one of this kind.
				} break;
				case RSE::REFLECTION_PROBE_UPDATE_ALWAYS: {
					// Time-sliced (rendering/reflections/reflection_probes/update_always_faces_per_frame < 6):
					// only some of the cubemap's faces are re-rendered each frame, in turns, and the
					// whole cube is converted and filtered every frame, as Unity's "individual faces"
					// time-slicing does. Only for a lone real-time probe: real-time probes share the
					// atlas's cube render target, so another would overwrite the faces kept.
					InstanceReflectionProbeData *rp = ref_probe->self();
					if (faces_per_frame < 6 && probe_count == 1) {
						// first time, a pass missed (hidden, other probes) or its atlas slot lost: all six
						bool whole = rp->slice_atlas_index == -1 || rp->slice_pass + 1 != probe_pass || !RSG::light_storage->reflection_probe_has_atlas_index(rp->instance);
						if (whole || rp->slice_turn * faces_per_frame >= 6) {
							rp->slice_turn = 0;
						}
						if (!whole && rp->slice_turn == 0) {
							_share_probe_faces(*rp, faces_per_frame);
						}
						bool done = _render_reflection_probe_step(rp->owner, 0, whole ? 0x3F : rp->slice_faces[rp->slice_turn]);
						int step = 1;
						while (!done) {
							done = _render_reflection_probe_step(rp->owner, step);
							step++;
						}
						rp->slice_turn += whole ? 0 : 1;
						rp->slice_pass = probe_pass;
						rp->slice_atlas_index = RSG::light_storage->reflection_probe_has_atlas_index(rp->instance) ? 0 : -1;
						done_list.push_back(ref_probe);
						break;
					}
					rp->slice_atlas_index = -1;
					int step = 0;
					bool done = false;
					while (!done) {
						done = _render_reflection_probe_step(ref_probe->self()->owner, step);
						step++;
					}

					done_list.push_back(ref_probe);
				} break;
			}

			ref_probe = next;
		}

		// Now remove from our list
		for (SelfList<InstanceReflectionProbeData> *rp : done_list) {
			reflection_probe_render_list.remove(rp);
		}
	}

	/* VOXEL GIS */

	SelfList<InstanceVoxelGIData> *voxel_gi = voxel_gi_update_list.first();

	if (voxel_gi) {
		RENDER_TIMESTAMP("Render VoxelGI");
	}

	while (voxel_gi) {
		SelfList<InstanceVoxelGIData> *next = voxel_gi->next();

		InstanceVoxelGIData *probe = voxel_gi->self();
		//Instance *instance_probe = probe->owner;

		//check if probe must be setup, but don't do if on the lighting thread

		bool cache_dirty = false;
		int cache_count = 0;
		{
			int light_cache_size = probe->light_cache.size();
			const InstanceVoxelGIData::LightCache *caches = probe->light_cache.ptr();
			const RID *instance_caches = probe->light_instances.ptr();

			int idx = 0; //must count visible lights
			for (Instance *E : probe->lights) {
				Instance *instance = E;
				InstanceLightData *instance_light = (InstanceLightData *)instance->base_data;
				if (!instance->visible) {
					continue;
				}
				if (cache_dirty) {
					//do nothing, since idx must count all visible lights anyway
				} else if (idx >= light_cache_size) {
					cache_dirty = true;
				} else {
					const InstanceVoxelGIData::LightCache *cache = &caches[idx];

					if (
							instance_caches[idx] != instance_light->instance ||
							cache->has_shadow != RSG::light_storage->light_has_shadow(instance->base) ||
							cache->type != RSG::light_storage->light_get_type(instance->base) ||
							cache->transform != instance->transform ||
							cache->color != RSG::light_storage->light_get_color(instance->base) ||
							cache->energy != RSG::light_storage->light_get_param(instance->base, RSE::LIGHT_PARAM_ENERGY) ||
							cache->intensity != RSG::light_storage->light_get_param(instance->base, RSE::LIGHT_PARAM_INTENSITY) ||
							cache->bake_energy != RSG::light_storage->light_get_param(instance->base, RSE::LIGHT_PARAM_INDIRECT_ENERGY) ||
							cache->radius != RSG::light_storage->light_get_param(instance->base, RSE::LIGHT_PARAM_RANGE) ||
							cache->attenuation != RSG::light_storage->light_get_param(instance->base, RSE::LIGHT_PARAM_ATTENUATION) ||
							cache->spot_angle != RSG::light_storage->light_get_param(instance->base, RSE::LIGHT_PARAM_SPOT_ANGLE) ||
							cache->spot_attenuation != RSG::light_storage->light_get_param(instance->base, RSE::LIGHT_PARAM_SPOT_ATTENUATION) ||
							cache->area_size != RSG::light_storage->light_area_get_size(instance->base) ||
							cache->area_normalize_energy != RSG::light_storage->light_area_get_normalize_energy(instance->base) ||
							cache->area_texture != RSG::light_storage->light_area_get_texture(instance->base)) {
						cache_dirty = true;
					}
				}

				idx++;
			}

			for (const Instance *instance : probe->owner->scenario->directional_lights) {
				InstanceLightData *instance_light = (InstanceLightData *)instance->base_data;
				if (!instance->visible) {
					continue;
				}
				if (cache_dirty) {
					//do nothing, since idx must count all visible lights anyway
				} else if (idx >= light_cache_size) {
					cache_dirty = true;
				} else {
					const InstanceVoxelGIData::LightCache *cache = &caches[idx];

					if (
							instance_caches[idx] != instance_light->instance ||
							cache->has_shadow != RSG::light_storage->light_has_shadow(instance->base) ||
							cache->type != RSG::light_storage->light_get_type(instance->base) ||
							cache->transform != instance->transform ||
							cache->color != RSG::light_storage->light_get_color(instance->base) ||
							cache->energy != RSG::light_storage->light_get_param(instance->base, RSE::LIGHT_PARAM_ENERGY) ||
							cache->intensity != RSG::light_storage->light_get_param(instance->base, RSE::LIGHT_PARAM_INTENSITY) ||
							cache->bake_energy != RSG::light_storage->light_get_param(instance->base, RSE::LIGHT_PARAM_INDIRECT_ENERGY) ||
							cache->radius != RSG::light_storage->light_get_param(instance->base, RSE::LIGHT_PARAM_RANGE) ||
							cache->attenuation != RSG::light_storage->light_get_param(instance->base, RSE::LIGHT_PARAM_ATTENUATION) ||
							cache->spot_angle != RSG::light_storage->light_get_param(instance->base, RSE::LIGHT_PARAM_SPOT_ANGLE) ||
							cache->spot_attenuation != RSG::light_storage->light_get_param(instance->base, RSE::LIGHT_PARAM_SPOT_ATTENUATION) ||
							cache->sky_mode != RSG::light_storage->light_directional_get_sky_mode(instance->base)) {
						cache_dirty = true;
					}
				}

				idx++;
			}

			if (idx != light_cache_size) {
				cache_dirty = true;
			}

			cache_count = idx;
		}

		bool update_lights = scene_render->voxel_gi_needs_update(probe->probe_instance);

		if (cache_dirty) {
			probe->light_cache.resize(cache_count);
			probe->light_instances.resize(cache_count);

			if (cache_count) {
				InstanceVoxelGIData::LightCache *caches = probe->light_cache.ptrw();
				RID *instance_caches = probe->light_instances.ptrw();

				int idx = 0; //must count visible lights
				for (Instance *E : probe->lights) {
					Instance *instance = E;
					InstanceLightData *instance_light = (InstanceLightData *)instance->base_data;
					if (!instance->visible) {
						continue;
					}

					InstanceVoxelGIData::LightCache *cache = &caches[idx];

					instance_caches[idx] = instance_light->instance;
					cache->has_shadow = RSG::light_storage->light_has_shadow(instance->base);
					cache->type = RSG::light_storage->light_get_type(instance->base);
					cache->transform = instance->transform;
					cache->color = RSG::light_storage->light_get_color(instance->base);
					cache->energy = RSG::light_storage->light_get_param(instance->base, RSE::LIGHT_PARAM_ENERGY);
					cache->intensity = RSG::light_storage->light_get_param(instance->base, RSE::LIGHT_PARAM_INTENSITY);
					cache->bake_energy = RSG::light_storage->light_get_param(instance->base, RSE::LIGHT_PARAM_INDIRECT_ENERGY);
					cache->radius = RSG::light_storage->light_get_param(instance->base, RSE::LIGHT_PARAM_RANGE);
					cache->attenuation = RSG::light_storage->light_get_param(instance->base, RSE::LIGHT_PARAM_ATTENUATION);
					cache->spot_angle = RSG::light_storage->light_get_param(instance->base, RSE::LIGHT_PARAM_SPOT_ANGLE);
					cache->spot_attenuation = RSG::light_storage->light_get_param(instance->base, RSE::LIGHT_PARAM_SPOT_ATTENUATION);
					cache->area_size = RSG::light_storage->light_area_get_size(instance->base);
					cache->area_normalize_energy = RSG::light_storage->light_area_get_normalize_energy(instance->base);
					cache->area_texture = RSG::light_storage->light_area_get_texture(instance->base);
					idx++;
				}
				for (const Instance *instance : probe->owner->scenario->directional_lights) {
					InstanceLightData *instance_light = (InstanceLightData *)instance->base_data;
					if (!instance->visible) {
						continue;
					}

					InstanceVoxelGIData::LightCache *cache = &caches[idx];

					instance_caches[idx] = instance_light->instance;
					cache->has_shadow = RSG::light_storage->light_has_shadow(instance->base);
					cache->type = RSG::light_storage->light_get_type(instance->base);
					cache->transform = instance->transform;
					cache->color = RSG::light_storage->light_get_color(instance->base);
					cache->energy = RSG::light_storage->light_get_param(instance->base, RSE::LIGHT_PARAM_ENERGY);
					cache->intensity = RSG::light_storage->light_get_param(instance->base, RSE::LIGHT_PARAM_INTENSITY);
					cache->bake_energy = RSG::light_storage->light_get_param(instance->base, RSE::LIGHT_PARAM_INDIRECT_ENERGY);
					cache->radius = RSG::light_storage->light_get_param(instance->base, RSE::LIGHT_PARAM_RANGE);
					cache->attenuation = RSG::light_storage->light_get_param(instance->base, RSE::LIGHT_PARAM_ATTENUATION);
					cache->spot_angle = RSG::light_storage->light_get_param(instance->base, RSE::LIGHT_PARAM_SPOT_ANGLE);
					cache->spot_attenuation = RSG::light_storage->light_get_param(instance->base, RSE::LIGHT_PARAM_SPOT_ATTENUATION);
					cache->sky_mode = RSG::light_storage->light_directional_get_sky_mode(instance->base);

					idx++;
				}
			}

			update_lights = true;
		}

		scene_cull_result.geometry_instances.clear();

		RID instance_pair_buffer[MAX_INSTANCE_PAIRS];

		for (Instance *E : probe->dynamic_geometries) {
			Instance *ins = E;
			if (!ins->visible) {
				continue;
			}
			InstanceGeometryData *geom = (InstanceGeometryData *)ins->base_data;

			if (ins->scenario && ins->array_index >= 0 && (ins->scenario->instance_data[ins->array_index].flags & InstanceData::FLAG_GEOM_VOXEL_GI_DIRTY)) {
				uint32_t idx = 0;
				for (const Instance *F : geom->voxel_gi_instances) {
					InstanceVoxelGIData *voxel_gi2 = static_cast<InstanceVoxelGIData *>(F->base_data);

					instance_pair_buffer[idx++] = voxel_gi2->probe_instance;
					if (idx == MAX_INSTANCE_PAIRS) {
						break;
					}
				}

				ERR_FAIL_NULL(geom->geometry_instance);
				geom->geometry_instance->pair_voxel_gi_instances(instance_pair_buffer, idx);

				ins->scenario->instance_data[ins->array_index].flags &= ~InstanceData::FLAG_GEOM_VOXEL_GI_DIRTY;
			}

			ERR_FAIL_NULL(geom->geometry_instance);
			scene_cull_result.geometry_instances.push_back(geom->geometry_instance);
		}

		scene_render->voxel_gi_update(probe->probe_instance, update_lights, probe->light_instances, scene_cull_result.geometry_instances);

		voxel_gi_update_list.remove(voxel_gi);

		voxel_gi = next;
	}
}

// Whether a height field draws the caster anew on each update, over its kept layer: it goes places, or its material moves
// its vertices by nobody knows how much. One that sways where it stands, by a declared vertex_motion_bound, is kept as it
// stood when the layer was drawn: particles stop on it, nobody sees its pose there, and in a meadow under wind the kept
// layer would hold nothing but the ground. A MultiMesh written once in a while (a tile of plants joins it) is among the
// moving ones for a few frames only: the layer takes tiles in again no more often than every HEIGHTFIELD_LAYER_FRAMES. One
// written again and again stays among them, since the layer would never hold it as it is.
bool RendererSceneCull::_heightfield_caster_moving(const Instance *p_instance, uint64_t p_frame) const {
	const bool once = p_instance->base_type == RSE::INSTANCE_MULTIMESH && p_instance->shadow_started_frame - p_instance->shadow_rested_frame >= SHADOW_MOVING_FRAMES;
	const uint64_t moving_frames = once ? SHADOW_MOVER_FRAMES : SHADOW_MOVING_FRAMES;
	if (p_frame - p_instance->shadow_moved_frame < moving_frames || _shadow_caster_goes_places(p_instance, p_frame)) {
		return true;
	}
	return static_cast<const InstanceGeometryData *>(p_instance->base_data)->material_is_animated && p_instance->vertex_motion_bound < 0.0f;
}

// Whether the still layer can serve this update, with what came or changed since it was drawn (new to the height field's
// moving list here) drawn over it. The layer is drawn again at once when something it holds is gone or was changed, but for
// MultiMeshes: a walk brings and drops a hundred tiles of grass a second, and those wait until the layer is
// HEIGHTFIELD_LAYER_FRAMES old.
bool RendererSceneCull::_heightfield_layer_serves(InstanceParticlesCollisionData *p_collision, const InstanceParticlesCollisionData::HeightfieldView &p_view, const LocalVector<const Instance *> &p_still, uint64_t p_frame) {
	if (p_view.transform != p_collision->heightfield_view.transform || p_view.aabb != p_collision->heightfield_view.aabb) {
		return false;
	}
	const uint64_t update = ++p_collision->heightfield_updates;
	const uint32_t moving = heightfield_moving_instances.size();
	uint32_t held = 0;
	for (const Instance *instance : p_still) {
		InstanceParticlesCollisionData::HeightfieldHeld *entry = p_collision->heightfield_held.getptr(instance->self);
		if (entry && entry->version == instance->version) {
			entry->seen = update;
			held++;
		} else {
			heightfield_moving_instances.push_back(static_cast<const InstanceGeometryData *>(instance->base_data)->geometry_instance);
		}
	}
	bool serves = true;
	if (held < p_collision->heightfield_held.size() || heightfield_moving_instances.size() > moving) {
		serves = p_frame - p_collision->heightfield_layer_frame < HEIGHTFIELD_LAYER_FRAMES;
		if (serves && held < p_collision->heightfield_held.size()) {
			for (const KeyValue<RID, InstanceParticlesCollisionData::HeightfieldHeld> &kv : p_collision->heightfield_held) {
				if (kv.value.seen != update && !kv.value.tile) {
					serves = false;
					break;
				}
			}
		}
	}
	while (!serves && heightfield_moving_instances.size() > moving) {
		heightfield_moving_instances.pop_back();
	}
	return serves;
}

void RendererSceneCull::render_particle_colliders() {
	// A heightfield collider is a render of the geometry under it, read by the particles it stops. While no viewport
	// draws its world in 3D no particle there is seen, so the render waits (the collider stays in the list) and runs
	// on the first frame that draws it, before the particles update.
	LocalVector<Instance *> waiting;
	// What stands still is kept in a layer of its own and only what moves is drawn over a copy of it, as the cached
	// shadows do (docs/ideas/shadow-caching.md): a field updated every frame redrew all of its geometry.
	const bool cached = GLOBAL_GET_CACHED(bool, "rendering/particles/cache_heightfield_colliders");
	const uint64_t frame = Engine::get_singleton()->get_frames_drawn();
	LocalVector<const Instance *> still;
	while (heightfield_particle_colliders_update_list.begin()) {
		Instance *hfpc = *heightfield_particle_colliders_update_list.begin();
		if (hfpc->scenario && !RSG::viewport->has_3d_viewport(hfpc->scenario->self)) {
			waiting.push_back(hfpc);
			heightfield_particle_colliders_update_list.remove(heightfield_particle_colliders_update_list.begin());
			continue;
		}

		if (hfpc->scenario && hfpc->base_type == RSE::INSTANCE_PARTICLES_COLLISION && RSG::particles_storage->particles_collision_is_heightfield(hfpc->base)) {
			//update heightfield
			instance_cull_result.clear();
			scene_cull_result.geometry_instances.clear();
			heightfield_moving_instances.clear();

			struct CullAABB {
				PagedArray<Instance *> *result;
				uint32_t heightfield_mask;
				_FORCE_INLINE_ bool operator()(void *p_data) {
					Instance *p_instance = (Instance *)p_data;
					if (p_instance->layer_mask & heightfield_mask) {
						result->push_back(p_instance);
					}
					return false;
				}
			};

			CullAABB cull_aabb;
			InstanceParticlesCollisionData *collision = static_cast<InstanceParticlesCollisionData *>(hfpc->base_data);
			InstanceParticlesCollisionData::HeightfieldView view;
			view.transform = hfpc->transform;
			view.aabb = hfpc->transformed_aabb;
			still.clear();

			cull_aabb.result = &instance_cull_result;
			cull_aabb.heightfield_mask = RSG::particles_storage->particles_collision_get_height_field_mask(hfpc->base);
			hfpc->scenario->indexers[Scenario::INDEXER_GEOMETRY].aabb_query(hfpc->transformed_aabb, cull_aabb);
			hfpc->scenario->indexers[Scenario::INDEXER_VOLUMES].aabb_query(hfpc->transformed_aabb, cull_aabb);

			for (int i = 0; i < (int)instance_cull_result.size(); i++) {
				Instance *instance = instance_cull_result[i];
				if (!instance || !((1 << instance->base_type) & (RSE::INSTANCE_GEOMETRY_MASK & (~(1 << RSE::INSTANCE_PARTICLES))))) { //all but particles to avoid self collision
					continue;
				}
				InstanceGeometryData *geom = static_cast<InstanceGeometryData *>(instance->base_data);
				ERR_FAIL_NULL(geom->geometry_instance);
				if (cached && _heightfield_caster_moving(instance, frame)) {
					heightfield_moving_instances.push_back(geom->geometry_instance);
				} else {
					scene_cull_result.geometry_instances.push_back(geom->geometry_instance);
					still.push_back(instance);
					// A sum: the order the culling meets them in does not count.
					view.still_signature += hash_murmur3_one_64(instance->version, hash_murmur3_one_64(instance->self.get_id()));
				}
			}

			// The still part is drawn into its layer once a second update in a row sees the same: a field that moves every
			// frame, or is drawn once, is drawn whole and pays for no layer. One whose last layer was of use gets the next
			// at once: it follows the camera in steps (rain and snow do), and stands again after this one.
			const bool same = view == collision->heightfield_view;
			const bool had_moving = collision->heightfield_had_moving;
			const bool still_valid = collision->heightfield_still_valid && _heightfield_layer_serves(collision, view, still, frame);
			const bool stood = collision->heightfield_stood;
			collision->heightfield_stood = still_valid;
			collision->heightfield_view = view;
			collision->heightfield_still_valid = false;
			collision->heightfield_had_moving = heightfield_moving_instances.size() > 0;
			if (cached && (same || stood || still_valid) && still.size() > 0) {
				collision->heightfield_still_valid = scene_render->render_particle_collider_heightfield_cached(hfpc->base, hfpc->transform, scene_cull_result.geometry_instances, !still_valid, heightfield_moving_instances, had_moving);
				if (!still_valid && collision->heightfield_still_valid) {
					collision->heightfield_layer_frame = frame;
					collision->heightfield_held.clear();
					for (const Instance *instance : still) {
						collision->heightfield_held.insert(instance->self, { instance->version, collision->heightfield_updates, instance->base_type == RSE::INSTANCE_MULTIMESH });
					}
				}
			}
			if (!collision->heightfield_still_valid) {
				for (uint64_t i = 0; i < heightfield_moving_instances.size(); i++) {
					scene_cull_result.geometry_instances.push_back(heightfield_moving_instances[i]);
				}
				if (!scene_render->render_particle_collider_heightfield(hfpc->base, hfpc->transform, scene_cull_result.geometry_instances)) {
					// A mesh in it was still loading. A collider that updates only when it moves would keep the hole.
					waiting.push_back(hfpc);
				}
			}
		}
		heightfield_particle_colliders_update_list.remove(heightfield_particle_colliders_update_list.begin());
	}
	for (Instance *hfpc : waiting) {
		heightfield_particle_colliders_update_list.insert(hfpc);
	}
}

void RendererSceneCull::_update_dirty_instance(Instance *p_instance) const {
	if (p_instance->update_aabb) {
		_update_instance_aabb(p_instance);
	}

	if (p_instance->update_dependencies) {
		// A MultiMesh given another mesh draws that mesh's parts (mesh_set_parts), made in update().
		if (p_instance->base_type == RSE::INSTANCE_MULTIMESH && !p_instance->assembly_part.is_valid() && !p_instance->assembly_single_owner && p_instance->crowd_cards == Instance::CROWD_CARDS_NONE && scene_render->geometry_instance_supports_assembly_parts() && RSG::mesh_storage->multimesh_get_mesh(p_instance->base) != p_instance->parts_mesh) {
			parts_refresh.push_back(p_instance->self);
		}
		p_instance->dependency_tracker.update_begin();

		if (p_instance->base.is_valid()) {
			RSG::utilities->base_update_dependency(p_instance->base, &p_instance->dependency_tracker);
		}

		if (p_instance->material_override.is_valid()) {
			RSG::material_storage->material_update_dependency(p_instance->material_override, &p_instance->dependency_tracker);
		}

		if (p_instance->material_overlay.is_valid()) {
			RSG::material_storage->material_update_dependency(p_instance->material_overlay, &p_instance->dependency_tracker);
		}

		if (p_instance->color_material.is_valid()) {
			RSG::material_storage->material_update_dependency(p_instance->color_material, &p_instance->dependency_tracker);
		}

		if (p_instance->pick_material.is_valid()) {
			RSG::material_storage->material_update_dependency(p_instance->pick_material, &p_instance->dependency_tracker);
		}

		if (p_instance->base_type == RSE::INSTANCE_MESH) {
			//remove materials no longer used and un-own them

			int new_mat_count = RSG::mesh_storage->mesh_get_surface_count(p_instance->base);
			p_instance->materials.resize(new_mat_count);

			_instance_update_mesh_instance(p_instance);
		}

		if (p_instance->base_type == RSE::INSTANCE_PARTICLES) {
			// update the process material dependency

			RID particle_material = RSG::particles_storage->particles_get_process_material(p_instance->base);
			if (particle_material.is_valid()) {
				RSG::material_storage->material_update_dependency(particle_material, &p_instance->dependency_tracker);
			}
		}

		if ((1 << p_instance->base_type) & RSE::INSTANCE_GEOMETRY_MASK) {
			InstanceGeometryData *geom = static_cast<InstanceGeometryData *>(p_instance->base_data);

			bool can_cast_shadows = true;
			bool is_animated = false;
			bool follows_camera = false;

			p_instance->instance_uniforms.materials_start();

			if (!p_instance->casts_shadow_in(RSE::SHADOW_RENDERER_RASTERIZER)) {
				can_cast_shadows = false;
			}

			if (p_instance->material_override.is_valid()) {
				if (!RSG::material_storage->material_casts_shadows(p_instance->material_override)) {
					can_cast_shadows = false;
				}
				is_animated = RSG::material_storage->material_is_animated(p_instance->material_override);
				follows_camera = RSG::material_storage->material_shadow_follows_camera(p_instance->material_override);
				p_instance->instance_uniforms.materials_append(p_instance->material_override);
			} else {
				if (p_instance->base_type == RSE::INSTANCE_MESH) {
					RID mesh = p_instance->base;

					if (mesh.is_valid()) {
						bool cast_shadows = false;

						for (int i = 0; i < p_instance->materials.size(); i++) {
							RID mat = p_instance->materials[i].is_valid() ? p_instance->materials[i] : RSG::mesh_storage->mesh_surface_get_material(mesh, i);

							if (!mat.is_valid()) {
								cast_shadows = true;
							} else {
								if (RSG::material_storage->material_casts_shadows(mat)) {
									cast_shadows = true;
								}

								if (RSG::material_storage->material_is_animated(mat)) {
									is_animated = true;
									follows_camera = follows_camera || RSG::material_storage->material_shadow_follows_camera(mat);
								}

								p_instance->instance_uniforms.materials_append(mat);

								RSG::material_storage->material_update_dependency(mat, &p_instance->dependency_tracker);
							}
						}

						if (!cast_shadows) {
							can_cast_shadows = false;
						}
					}

				} else if (p_instance->base_type == RSE::INSTANCE_MULTIMESH) {
					RID mesh = RSG::mesh_storage->multimesh_get_mesh(p_instance->base);
					if (mesh.is_valid()) {
						bool cast_shadows = false;

						int sc = RSG::mesh_storage->mesh_get_surface_count(mesh);
						for (int i = 0; i < sc; i++) {
							RID mat = RSG::mesh_storage->mesh_surface_get_material(mesh, i);

							if (!mat.is_valid()) {
								cast_shadows = true;

							} else {
								if (RSG::material_storage->material_casts_shadows(mat)) {
									cast_shadows = true;
								}
								if (RSG::material_storage->material_is_animated(mat)) {
									is_animated = true;
									follows_camera = follows_camera || RSG::material_storage->material_shadow_follows_camera(mat);
								}

								p_instance->instance_uniforms.materials_append(mat);

								RSG::material_storage->material_update_dependency(mat, &p_instance->dependency_tracker);
							}
						}

						if (!cast_shadows) {
							can_cast_shadows = false;
						}

						RSG::utilities->base_update_dependency(mesh, &p_instance->dependency_tracker);
					}
				} else if (p_instance->base_type == RSE::INSTANCE_PARTICLES) {
					bool cast_shadows = false;

					int dp = RSG::particles_storage->particles_get_draw_passes(p_instance->base);

					for (int i = 0; i < dp; i++) {
						RID mesh = RSG::particles_storage->particles_get_draw_pass_mesh(p_instance->base, i);
						if (!mesh.is_valid()) {
							continue;
						}

						RSG::utilities->base_update_dependency(mesh, &p_instance->dependency_tracker);

						int sc = RSG::mesh_storage->mesh_get_surface_count(mesh);
						for (int j = 0; j < sc; j++) {
							RID mat = RSG::mesh_storage->mesh_surface_get_material(mesh, j);

							if (!mat.is_valid()) {
								cast_shadows = true;
							} else {
								if (RSG::material_storage->material_casts_shadows(mat)) {
									cast_shadows = true;
								}

								if (RSG::material_storage->material_is_animated(mat)) {
									is_animated = true;
									follows_camera = follows_camera || RSG::material_storage->material_shadow_follows_camera(mat);
								}

								p_instance->instance_uniforms.materials_append(mat);

								RSG::material_storage->material_update_dependency(mat, &p_instance->dependency_tracker);
							}
						}
					}

					if (!cast_shadows) {
						can_cast_shadows = false;
					}
				}
			}

			if (p_instance->material_overlay.is_valid()) {
				// Drawn as one more surface: a see-through one leaves the shadow of what it lies over.
				can_cast_shadows = can_cast_shadows || (p_instance->casts_shadow_in(RSE::SHADOW_RENDERER_RASTERIZER) && RSG::material_storage->material_casts_shadows(p_instance->material_overlay));
				is_animated = is_animated || RSG::material_storage->material_is_animated(p_instance->material_overlay);
				follows_camera = follows_camera || RSG::material_storage->material_shadow_follows_camera(p_instance->material_overlay);
				p_instance->instance_uniforms.materials_append(p_instance->material_overlay);
			}

			if (can_cast_shadows != geom->can_cast_shadows) {
				//ability to cast shadows change, let lights now
				for (const Instance *E : geom->lights) {
					if (!_casts_into(E->base, p_instance->layer_mask)) {
						continue;
					}
					InstanceLightData *light = static_cast<InstanceLightData *>(E->base_data);
					light->make_shadow_dirty();
				}

				geom->can_cast_shadows = can_cast_shadows;
				if (p_instance->scenario && p_instance->array_index >= 0) {
					InstanceData &idata = p_instance->scenario->instance_data[p_instance->array_index];
					if (_instance_casts_raster_shadow(p_instance)) {
						idata.flags |= InstanceData::FLAG_CAST_SHADOWS;
					} else {
						idata.flags &= ~InstanceData::FLAG_CAST_SHADOWS;
					}
				}
			}

			geom->material_is_animated = is_animated;
			geom->shadow_follows_camera = follows_camera;
			p_instance->pose_records = p_instance->base_type == RSE::INSTANCE_MULTIMESH && RSG::mesh_storage->multimesh_get_bones_per_instance(p_instance->base) > 1;

			if (p_instance->instance_uniforms.materials_finish(p_instance->self)) {
				geom->geometry_instance->set_instance_shader_uniforms_offset(p_instance->instance_uniforms.location());
			}
		}

		if (p_instance->skeleton.is_valid()) {
			RSG::mesh_storage->skeleton_update_dependency(p_instance->skeleton, &p_instance->dependency_tracker);
		}

		p_instance->dependency_tracker.update_end();

		if ((1 << p_instance->base_type) & RSE::INSTANCE_GEOMETRY_MASK) {
			InstanceGeometryData *geom = static_cast<InstanceGeometryData *>(p_instance->base_data);
			ERR_FAIL_NULL(geom->geometry_instance);
			geom->geometry_instance->set_surface_materials(p_instance->materials);
		}
	}

	if (p_instance->update_item.in_list()) {
		_instance_update_list.remove(&p_instance->update_item);
	}

	_update_instance(p_instance);

	p_instance->teleported = false;
	p_instance->update_aabb = false;
	p_instance->update_dependencies = false;
	p_instance->update_causes = 0;
}

static const char *_frame_cpu_instance_type_name(int p_type) {
	static const char *names[RSE::INSTANCE_MAX] = { "none", "mesh", "multimesh", "particles", "particles_collision", "light", "reflection_probe", "decal", "voxel_gi", "lightmap", "occluder", "visibility_notifier", "fog_volume" };
	return p_type >= 0 && p_type < RSE::INSTANCE_MAX ? names[p_type] : "other";
}

// Animated MultiMeshes pose only the figures whose lag would show (MultiMeshPoseSchedule): tells each where this frame's
// cameras look at it from, and which shadow lights could throw a figure out of sight into view.
void RendererSceneCull::_update_crowd_views() const {
	const HashSet<RID> &crowds = RSG::mesh_storage->get_animated_multimeshes();
	if (crowds.is_empty()) {
		return;
	}
	// The mesh LOD's quality scale at 0 asks for no approximation; above 1 it would let the lag show.
	float threshold = MAX(0.0f, GLOBAL_GET_CACHED(float, "rendering/mesh_lod/lod_change/crowd_pose_threshold_pixels")) * CLAMP(GLOBAL_GET_CACHED(float, "rendering/mesh_lod/lod_change/quality_scale"), 0.0f, 1.0f);
	LocalVector<RendererViewport::View3D> viewports;
	RSG::viewport->get_3d_views(viewports);
	for (const RendererViewport::View3D &viewport : viewports) {
		if (viewport.use_xr) {
			threshold = 0.0f; // Seen by two eyes, which the headset places later.
		}
	}

	LocalVector<MultiMeshPoseSchedule::View> views;
	for (const RID &crowd : crowds) {
		views.clear();
		const HashMap<RID, HashSet<Instance *>>::ConstIterator drawn = multimesh_instances.find(crowd);
		if (threshold > 0.0f && drawn) {
			for (const Instance *instance : drawn->value) {
				if (!instance->visible || instance->scenario == nullptr) {
					continue;
				}
				MultiMeshPoseSchedule::View view;
				view.transform = instance->transform;
				auto add_light = [&](const Instance *p_light) {
					if (!p_light->visible || !RSG::light_storage->light_has_shadow(p_light->base)) {
						return;
					}
					MultiMeshPoseSchedule::Light light;
					light.directional = RSG::light_storage->light_get_type(p_light->base) == RSE::LIGHT_DIRECTIONAL;
					light.vector = light.directional ? -p_light->transform.basis.get_column(Vector3::AXIS_Z).normalized() : p_light->transform.origin;
					light.range = RSG::light_storage->light_get_param(p_light->base, RSE::LIGHT_PARAM_RANGE);
					light.size = RSG::light_storage->light_get_param(p_light->base, RSE::LIGHT_PARAM_SIZE);
					if (light.directional) {
						light.size = Math::tan(Math::deg_to_rad(light.size * 0.5f)); // Degrees across.
					}
					view.lights.push_back(light);
				};
				if (instance->cast_shadows != RSE::SHADOW_CASTING_SETTING_OFF) {
					for (const Instance *light : instance->scenario->directional_lights) {
						add_light(light);
					}
					for (const Instance *light : static_cast<const InstanceGeometryData *>(instance->base_data)->lights) {
						add_light(light);
					}
				}
				// A probe about to be rendered draws every figure's mesh, from anywhere.
				bool in_probe = false;
				for (const SelfList<InstanceReflectionProbeData> *probe = reflection_probe_render_list.first(); probe && !in_probe; probe = probe->next()) {
					const Instance *owner = probe->self()->owner;
					in_probe = owner->scenario == instance->scenario && (RSG::light_storage->reflection_probe_get_cull_mask(owner->base) & instance->layer_mask);
				}
				for (const RendererViewport::View3D &viewport : viewports) {
					const Camera *camera = camera_owner.get_or_null(viewport.camera);
					if (camera == nullptr || viewport.scenario != instance->scenario->self || viewport.size.height <= 0) {
						continue;
					}
					const Projection projection = _get_camera_projection(camera, viewport.size);
					view.eye = camera->transform.origin;
					view.orthogonal = camera->type == Camera::ORTHOGONAL;
					view.pixels = Math::abs(projection.columns[1][1]) * viewport.size.height * 0.5f;
					view.forward = -camera->transform.basis.get_column(Vector3::AXIS_Z).normalized();
					view.corner = Vector2((1.0f + Math::abs(projection.columns[2][0])) / projection.columns[0][0], (1.0f + Math::abs(projection.columns[2][1])) / projection.columns[1][1]).length();
					view.planes.clear();
					for (const Plane &plane : projection.get_projection_planes(camera->transform)) {
						view.planes.push_back(plane);
					}
					view.sees_around = const_cast<RendererSceneCull *>(this)->camera_is_path_traced(viewport.camera, viewport.scenario);
					view.cards_from = view.sees_around || in_probe ? float(Instance::CROWD_CARDS_NEVER) : instance->crowd_cards_distance + instance->crowd_cards_margin;
					views.push_back(view);
				}
			}
		}
		RSG::mesh_storage->multimesh_set_animation_views(crowd, views, threshold);
	}
}

// The part of _update_instance() for a mesh or MultiMesh that only moved, on any thread: it writes the instance's own data
// and leaves what is shared (the tree, the lights, the pairing's list) to the calling thread. Box2D 3 splits its moved
// bodies' update the same way: each thread works out new bounds, one then moves the few that left their leaf's margin.
void RendererSceneCull::_update_moved_instances(uint32_t p_chunk, void *) const {
	MovedChunk &chunk = moved_chunks[p_chunk];
	chunk.lights.clear();
	constexpr uint32_t SEEN_LIGHTS = 32;
	const InstanceLightData *seen_lights[SEEN_LIGHTS] = {}; // Most of a chunk's instances are lit by the same few.
	const uint64_t frame = Engine::get_singleton()->get_frames_drawn();
	const uint32_t to = MIN((p_chunk + 1) * MOVED_CHUNK, moved_instances.size());
	for (uint32_t i = p_chunk * MOVED_CHUNK; i < to; i++) {
		MovedInstance &moved = moved_instances[i];
		Instance *instance = moved.instance;
		moved.whole = true;
		moved.leaf = false;
		moved.pair = false;
		if (!instance->update_moved_only || instance->update_dependencies || instance->teleported || (instance->base_type != RSE::INSTANCE_MESH && instance->base_type != RSE::INSTANCE_MULTIMESH) || frame - instance->placed_frame <= SHADOW_PLACED_FRAMES) {
			continue;
		}
		InstanceGeometryData *geom = static_cast<InstanceGeometryData *>(instance->base_data);
		if (!geom || !geom->geometry_instance || geom->lightmap_captures.size() || !instance->lightmap_sh.is_empty()) {
			continue;
		}
		// A pose or records written this frame tell the instance only after the updates: its own box is read again.
		if (!instance->aabb.has_surface() || instance->skeleton.is_valid() || !instance->part_instances.is_empty() || (instance->base_type == RSE::INSTANCE_MULTIMESH && RSG::mesh_storage->multimesh_is_aabb_dirty(instance->base))) {
			continue;
		}
		const bool indexed = instance->scenario && instance->visible && instance->transform.basis.determinant() != 0;
		if (indexed && !instance->indexer_id.is_valid()) {
			continue;
		}
		moved.whole = false;

		instance->version++;
		instance->transformed_aabb = instance->transform.xform(instance->aabb);
		instance->shadow_changed(frame); // Without a shadow too: a particle height field draws it.
		if (geom->can_cast_shadows) {
			for (const Instance *E : geom->lights) {
				InstanceLightData *light = static_cast<InstanceLightData *>(E->base_data);
				const InstanceLightData *&seen = seen_lights[hash_murmur3_one_64(uint64_t(light)) % SEEN_LIGHTS];
				if (seen != light && _casts_into(E->base, instance->layer_mask)) {
					seen = light;
					chunk.lights.push_back(light);
				}
			}
		}
		geom->geometry_instance->set_transform(instance->transform, instance->aabb, instance->transformed_aabb);

		if (indexed) {
			moved.bvh_aabb = _instance_bvh_aabb(instance);
			moved.leaf = instance->scenario->indexers[Scenario::INDEXER_GEOMETRY].needs_update(instance->indexer_id, moved.bvh_aabb);
			instance->scenario->instance_aabbs[instance->array_index] = InstanceBounds(instance->transformed_aabb);
			if (instance->visibility_index != -1) {
				InstanceVisibilityData &vd = instance->scenario->instance_visibility[instance->visibility_index];
				vd.position = instance->transformed_aabb.get_center();
				vd.record_slack = _visibility_record_slack(instance);
			}
			moved.pair = !instance->pair_batched;
			instance->pair_batched = true;
		}
		instance->prev_transformed_aabb = instance->transformed_aabb;
		instance->update_aabb = false;
		instance->update_causes = 0;
	}
}

void RendererSceneCull::_update_dirty_instance_list() const {
	const bool stats = unlikely(FrameCpuStats::enabled());
	const uint64_t begin = stats ? OS::get_singleton()->get_ticks_usec() : 0;
	moved_instances.clear();
	while (_instance_update_list.first()) {
		Instance *instance = _instance_update_list.first()->self();
		_instance_update_list.remove(&instance->update_item);
		MovedInstance moved;
		moved.instance = instance;
		moved_instances.push_back(moved);
	}
	if (stats) {
		// Frame CPU split (BERLENGA_FRAME_CPU_STATS), before the updates clear what queued them.
		FrameCpuStats::base_type_name = &_frame_cpu_instance_type_name;
		for (const MovedInstance &moved : moved_instances) {
			FrameCpuStats::count(FrameCpuStats::DIRTY_INSTANCES);
			if (moved.instance->update_aabb) {
				FrameCpuStats::count(FrameCpuStats::DIRTY_AABB);
			}
			if (moved.instance->update_dependencies) {
				FrameCpuStats::count(FrameCpuStats::DIRTY_DEPENDENCIES);
			}
		}
	}

	// Fewer take less time than waking the threads.
	constexpr uint32_t THREADED_MINIMUM = MOVED_CHUNK * 4;
	const bool threaded = moved_instances.size() >= THREADED_MINIMUM;
	if (threaded) {
		const uint32_t chunk_count = Math::division_round_up(moved_instances.size(), MOVED_CHUNK);
		if (moved_chunks.size() < chunk_count) {
			moved_chunks.resize(chunk_count);
		}
		WorkerThreadPool::GroupID group_task = WorkerThreadPool::get_singleton()->add_template_group_task(this, &RendererSceneCull::_update_moved_instances, (void *)nullptr, chunk_count, -1, true, SNAME("MoveInstances"));
		WorkerThreadPool::get_singleton()->wait_for_group_task_completion(group_task);
		for (uint32_t i = 0; i < chunk_count; i++) {
			for (InstanceLightData *light : moved_chunks[i].lights) {
				light->make_shadow_dirty_moving();
			}
		}
	}

	// In the order they were queued: the trees come out the same.
	uint64_t t = stats ? OS::get_singleton()->get_ticks_usec() : 0;
	for (const MovedInstance &moved : moved_instances) {
		Instance *instance = moved.instance;
		const int base_type = stats ? instance->base_type : 0;
		if (!threaded || moved.whole) {
			_update_dirty_instance(instance);
		} else {
			if (moved.leaf) {
				instance->scenario->indexers[Scenario::INDEXER_GEOMETRY].update(instance->indexer_id, moved.bvh_aabb);
			}
			if (moved.pair) {
				pair_pending.push_back(instance);
			}
		}
		if (stats) {
			// (without the threads' part, which is in dirty_instances only)
			const uint64_t now = OS::get_singleton()->get_ticks_usec();
			FrameCpuStats::dirty_instance(base_type, now - t, instance->object_id);
			t = now;
		}
	}
	if (stats) {
		FrameCpuStats::add(FrameCpuStats::SETUP_DIRTY_INSTANCES, t - begin);
	}
}

void RendererSceneCull::update_dirty_instances() const {
	RSG::material_storage->notify_shadow_shapes();
	// Pairing may queue instances again (lightmap captures).
	while (_instance_update_list.first()) {
		pair_batching = true;
		_update_dirty_instance_list();
		pair_batching = false;
		_pair_pending();
	}

	_update_crowd_views();

	// Update dirty resources after dirty instances as instance updates may affect resources.
	RSG::utilities->update_dirty_resources();
}

void RendererSceneCull::update() {
	//optimize bvhs

	{
		FRAME_CPU_SCOPE(SETUP_INDEXERS);
		uint32_t rid_count = scenario_owner.get_rid_count();
		RID *rids = (RID *)alloca(sizeof(RID) * rid_count);
		rid_count = scenario_owner.fill_owned_buffer(rids, rid_count);
		for (uint32_t i = 0; i < rid_count; i++) {
			Scenario *s = scenario_owner.get_or_null(rids[i]);
			s->indexers[Scenario::INDEXER_GEOMETRY].optimize_incremental(indexer_update_iterations);
			s->indexers[Scenario::INDEXER_VOLUMES].optimize_incremental(indexer_update_iterations);
		}
	}
	{
		FRAME_CPU_SCOPE(SETUP_SCENE_RENDER);
		scene_render->update();
	}
	_update_crowd_cards();
	update_dirty_instances();
	if (!parts_refresh.is_empty()) {
		FRAME_CPU_SCOPE(SETUP_PARTS_REFRESH);
		LocalVector<RID> refresh;
		refresh.resize(parts_refresh.size());
		for (uint32_t i = 0; i < parts_refresh.size(); i++) {
			refresh[i] = parts_refresh[i];
		}
		parts_refresh.clear();
		for (const RID &rid : refresh) {
			Instance *instance = instance_owner.get_or_null(rid);
			if (instance && instance->base_type == RSE::INSTANCE_MULTIMESH && RSG::mesh_storage->multimesh_get_mesh(instance->base) != instance->parts_mesh) {
				_instance_update_parts(instance);
			}
		}
		update_dirty_instances();
	}
	FRAME_CPU_SCOPE(SETUP_PARTICLE_COLLIDERS);
	_set_undrawn_views();
	scene_render->geometry_instances_prepare(true);
	render_particle_colliders();
}

bool RendererSceneCull::free(RID p_rid) {
	if (p_rid.is_null()) {
		return true;
	}

	if (scene_render->free(p_rid)) {
		return true;
	}

	if (camera_owner.owns(p_rid)) {
		camera_owner.free(p_rid);

	} else if (scenario_owner.owns(p_rid)) {
		Scenario *scenario = scenario_owner.get_or_null(p_rid);

		while (scenario->instances.first()) {
			instance_set_scenario(scenario->instances.first()->self()->self, RID());
		}
		scenario->instance_aabbs.reset();
		scenario->instance_data.reset();
		scenario->instance_visibility.reset();

		RSG::light_storage->shadow_atlas_free(scenario->reflection_probe_shadow_atlas);
		RSG::light_storage->reflection_atlas_free(scenario->reflection_atlas);
		scenario_owner.free(p_rid);
		scene_render->scenario_freed(p_rid);
		RendererSceneOcclusionCull::get_singleton()->remove_scenario(p_rid);

	} else if (RendererSceneOcclusionCull::get_singleton() && RendererSceneOcclusionCull::get_singleton()->is_occluder(p_rid)) {
		RendererSceneOcclusionCull::get_singleton()->free_occluder(p_rid);
	} else if (instance_owner.owns(p_rid)) {
		// delete the instance

		Instance *instance = instance_owner.get_or_null(p_rid);

		// Only this instance is settled here, not every dirty instance, material and MultiMesh: with many instances
		// freed in a frame (streamed tiles), what several systems publish in turn (a global texture) was applied after
		// each of them and rebuilt every material that reads it. The rest is updated once, before it is drawn.
		auto settle = [&]() {
			while (instance->update_item.in_list()) {
				_update_dirty_instance(instance);
			}
		};
		if (instance->update_item.in_list()) {
			// A node's own materials are freed before its instance, and one that was never drawn since they were set does
			// not track them yet, so nothing cleared them here.
			instance->materials.fill(RID());
		}
		settle();

		// Out of the visibility tree both ways: a parent keeps raw pointers to its dependencies, so an instance freed
		// while hung on one (or with instances hung on it) would leave a dangling pointer the next base change reads.
		if (instance->visibility_parent) {
			instance_set_visibility_parent(p_rid, RID());
		}
		while (!instance->visibility_dependencies.is_empty()) {
			instance_set_visibility_parent((*instance->visibility_dependencies.begin())->self, RID());
		}

		instance_geometry_set_lightmap(p_rid, RID(), Rect2(), 0);
		_rt_rest_variant_set_unref(instance->rt_rest_variant_set);
		instance->rt_rest_variant_set = 0;
		instance_set_scenario(p_rid, RID());
		instance_set_base(p_rid, RID());
		instance_geometry_set_material_override(p_rid, RID());
		instance_geometry_set_material_overlay(p_rid, RID());
		instance_geometry_set_color_material(p_rid, RID());
		instance_attach_skeleton(p_rid, RID());

		instance->instance_uniforms.free(instance->self);
		smoke_shadow_instances.erase(instance);
		settle(); //in case something changed this

		instance_owner.free(p_rid);
	} else {
		return false;
	}

	return true;
}

TypedArray<Image> RendererSceneCull::bake_render_uv2(RID p_base, const TypedArray<RID> &p_material_overrides, const Size2i &p_image_size) {
	return scene_render->bake_render_uv2(p_base, p_material_overrides, p_image_size);
}

PackedByteArray RendererSceneCull::bake_render_area_light_atlas(const TypedArray<RID> &p_area_light_textures, const TypedArray<Rect2> &p_area_light_atlas_texture_rects, const Size2i &p_size, int p_mipmaps) {
	return scene_render->bake_render_area_light_atlas(p_area_light_textures, p_area_light_atlas_texture_rects, p_size, p_mipmaps);
}

void RendererSceneCull::update_visibility_notifiers() {
	SelfList<InstanceVisibilityNotifierData> *E = visible_notifier_list.first();
	while (E) {
		SelfList<InstanceVisibilityNotifierData> *N = E->next();

		InstanceVisibilityNotifierData *visibility_notifier = E->self();
		if (visibility_notifier->just_visible) {
			visibility_notifier->just_visible = false;

			RSG::utilities->visibility_notifier_call(visibility_notifier->base, true, RSG::threaded);
		} else {
			if (visibility_notifier->visible_in_frame != RSG::rasterizer->get_frame_number()) {
				visible_notifier_list.remove(E);

				RSG::utilities->visibility_notifier_call(visibility_notifier->base, false, RSG::threaded);
			}
		}

		E = N;
	}
}

/*******************************/
/* Passthrough to Scene Render */
/*******************************/

/* ENVIRONMENT API */

RendererSceneCull *RendererSceneCull::singleton = nullptr;

void RendererSceneCull::set_scene_render(RendererSceneRender *p_scene_render) {
	scene_render = p_scene_render;
	geometry_instance_pair_mask = scene_render->geometry_instance_get_pair_mask();
}

/* INTERPOLATION API */

void RendererSceneCull::update_interpolation_tick(bool p_process) {
	// MultiMesh: Update interpolation in storage.
	RSG::mesh_storage->update_interpolation_tick(p_process);
}

void RendererSceneCull::update_interpolation_frame(bool p_process) {
	// MultiMesh: Update interpolation in storage.
	RSG::mesh_storage->update_interpolation_frame(p_process);
}

void RendererSceneCull::set_physics_interpolation_enabled(bool p_enabled) {
	_interpolation_data.interpolation_enabled = p_enabled;
}

RendererSceneCull::RendererSceneCull() {
	render_pass = 1;
	singleton = this;

	instance_cull_result.set_page_pool(&instance_cull_page_pool);
	instance_shadow_cull_result.set_page_pool(&instance_cull_page_pool);
	heightfield_moving_instances.set_page_pool(&geometry_instance_cull_page_pool);

	for (uint32_t i = 0; i < MAX_UPDATE_SHADOWS; i++) {
		render_shadow_data[i].instances.set_page_pool(&geometry_instance_cull_page_pool);
		render_shadow_data[i].dynamic_instances.set_page_pool(&geometry_instance_cull_page_pool);
		render_shadow_data[i].mover_instances.set_page_pool(&geometry_instance_cull_page_pool);
		for (int r = 0; r < RendererSceneRender::RenderShadowData::MAX_REDRAW_RECTS; r++) {
			render_shadow_data[i].redraw_instances[r].set_page_pool(&geometry_instance_cull_page_pool);
		}
		render_shadow_data[i].build_instances.set_page_pool(&geometry_instance_cull_page_pool);
	}
	for (uint32_t i = 0; i < SDFGI_MAX_CASCADES * SDFGI_MAX_REGIONS_PER_CASCADE; i++) {
		render_sdfgi_data[i].instances.set_page_pool(&geometry_instance_cull_page_pool);
	}

	scene_cull_result.init(&rid_cull_page_pool, &geometry_instance_cull_page_pool, &instance_cull_page_pool);
	scene_cull_result_threads.resize(WorkerThreadPool::get_singleton()->get_thread_count());
	pair_marks.resize(WorkerThreadPool::get_singleton()->get_thread_count() + 1);
	for (InstanceCullResult &thread : scene_cull_result_threads) {
		thread.init(&rid_cull_page_pool, &geometry_instance_cull_page_pool, &instance_cull_page_pool);
	}

	indexer_update_iterations = GLOBAL_GET("rendering/limits/spatial_indexer/update_iterations_per_frame");
	thread_cull_threshold = GLOBAL_GET("rendering/limits/spatial_indexer/threaded_cull_minimum_instances");
	thread_cull_threshold = MAX(thread_cull_threshold, (uint32_t)WorkerThreadPool::get_singleton()->get_thread_count()); //make sure there is at least one thread per CPU
	RendererSceneOcclusionCull::HZBuffer::occlusion_jitter_enabled = GLOBAL_GET("rendering/occlusion_culling/jitter_projection");

	dummy_occlusion_culling = memnew(RendererSceneOcclusionCull);

	light_culler = memnew(RenderingLightCuller);

	bool tighter_caster_culling = GLOBAL_DEF("rendering/lights_and_shadows/tighter_shadow_caster_culling", true);
	light_culler->set_caster_culling_active(tighter_caster_culling);
	light_culler->set_light_culling_active(tighter_caster_culling);
}

RendererSceneCull::~RendererSceneCull() {
	instance_cull_result.reset();
	instance_shadow_cull_result.reset();
	heightfield_moving_instances.reset();

	for (uint32_t i = 0; i < MAX_UPDATE_SHADOWS; i++) {
		render_shadow_data[i].instances.reset();
		render_shadow_data[i].dynamic_instances.reset();
		render_shadow_data[i].mover_instances.reset();
		for (int r = 0; r < RendererSceneRender::RenderShadowData::MAX_REDRAW_RECTS; r++) {
			render_shadow_data[i].redraw_instances[r].reset();
		}
		render_shadow_data[i].build_instances.reset();
	}
	for (uint32_t i = 0; i < SDFGI_MAX_CASCADES * SDFGI_MAX_REGIONS_PER_CASCADE; i++) {
		render_sdfgi_data[i].instances.reset();
	}

	scene_cull_result.reset();
	for (InstanceCullResult &thread : scene_cull_result_threads) {
		thread.reset();
	}
	scene_cull_result_threads.clear();

	if (dummy_occlusion_culling) {
		memdelete(dummy_occlusion_culling);
	}

	if (light_culler) {
		memdelete(light_culler);
		light_culler = nullptr;
	}
}
