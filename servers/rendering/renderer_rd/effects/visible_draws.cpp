/**************************************************************************/
/*  visible_draws.cpp                                                     */
/**************************************************************************/
/*                         This file is part of:                          */
/*                                BERLENGA                                */
/*                          https://berlenga.dev                          */
/**************************************************************************/
/* Copyright (c) 2026-present Paulo Canilho and Berlenga contributors.    */
/*                                                                        */
/* This Source Code Form is subject to the terms of the Mozilla Public    */
/* License, v. 2.0. If a copy of the MPL was not distributed with this    */
/* file, You can obtain one at https://mozilla.org/MPL/2.0/.              */
/*                                                                        */
/* Portions Copyright (c) 2014-present Godot Engine contributors (see     */
/* AUTHORS.md) and (c) 2007-2014 Juan Linietsky, Ariel Manzur, under the  */
/* MIT license in LICENSE.txt.                                            */
/**************************************************************************/

#include "visible_draws.h"

#include "servers/rendering/renderer_rd/storage_rd/material_storage.h"
#include "servers/rendering/renderer_rd/uniform_set_cache_rd.h"
#include "servers/rendering/rendering_server.h"
#include "servers/rendering/rendering_server_globals.h"

using namespace RendererRD;

VisibleDraws *VisibleDraws::singleton = nullptr;

VisibleDraws::VisibleDraws() {
	singleton = this;
	Vector<String> modes;
	modes.push_back("\n#define MODE_TEST\n");
	modes.push_back("\n#define MODE_ARGS\n");
	shader.initialize(modes);
	shader_version = shader.version_create();
	for (int i = 0; i < MODE_MAX; i++) {
		pipelines[i].create_compute_pipeline(shader.version_get_shader(shader_version, i));
	}
}

VisibleDraws::~VisibleDraws() {
	for (PipelineDeferredRD &pipeline : pipelines) {
		pipeline.free();
	}
	if (state_buffer.is_valid()) {
		RD::get_singleton()->free_rid(state_buffer);
		RD::get_singleton()->free_rid(items_buffer);
	}
	shader.version_free(shader_version);
	singleton = nullptr;
}

bool VisibleDraws::request(const void *p_owner, const Callable &p_draw, RID p_scenario, const AABB &p_box, uint32_t p_index_count, uint32_t p_instance_count) {
	Item *item = nullptr;
	for (Item &it : items) {
		if (it.owner == p_owner) {
			item = &it;
			break;
		}
		if (it.owner == nullptr && item == nullptr) {
			item = &it;
		}
	}
	if (item == nullptr) {
		return false;
	}
	if (item->owner == nullptr) {
		item_count++;
	}
	item->owner = p_owner;
	item->draw = p_draw;
	item->scenario = p_scenario;
	item->box = p_box;
	// Never reused, so what a slot's last owner drew can't pass for the new one's.
	item->serial = ++last_serial;
	item->index_count = p_index_count;
	item->instance_count = p_instance_count;
	return true;
}

void VisibleDraws::remove(const void *p_owner) {
	for (Item &it : items) {
		if (it.owner == p_owner) {
			it = Item();
			item_count--;
			return;
		}
	}
}

bool VisibleDraws::has_requests(RID p_scenario) const {
	if (item_count == 0) {
		return false;
	}
	for (const Item &it : items) {
		if (it.owner != nullptr && it.scenario == p_scenario) {
			return true;
		}
	}
	return false;
}

void VisibleDraws::process(RID p_scenario, const Transform3D &p_camera, const Projection &p_cull_projection, const Projection &p_projection, RID p_depth, const Rect2i &p_region) {
	const Vector<Plane> planes = p_cull_projection.get_projection_planes(p_camera);
	GPUItem gpu_items[MAX_ITEMS] = {};
	uint32_t count = 0;
	for (uint32_t i = 0; i < MAX_ITEMS; i++) {
		const Item &it = items[i];
		if (it.owner == nullptr || it.scenario != p_scenario) {
			continue;
		}
		bool in_view = true;
		for (const Plane &plane : planes) {
			if (plane.is_point_over(it.box.get_support(-plane.normal))) {
				in_view = false;
				break;
			}
		}
		if (!in_view) {
			continue;
		}
		GPUItem &g = gpu_items[count++];
		const Vector3 box_min = it.box.position - p_camera.origin;
		const Vector3 box_max = box_min + it.box.size;
		for (int a = 0; a < 3; a++) {
			g.box_min[a] = box_min[a];
			g.box_max[a] = box_max[a];
		}
		g.slot = i;
		g.serial = it.serial;
		g.index_count = it.index_count;
		g.instance_count = it.instance_count;
	}
	if (count == 0) {
		return;
	}

	RD *rd = RD::get_singleton();
	RENDER_TIMESTAMP("Visible Draws Test");
	if (state_buffer.is_null()) {
		Vector<uint8_t> zero;
		zero.resize_initialized(MAX_ITEMS * sizeof(GPUSlot));
		state_buffer = rd->storage_buffer_create(zero.size(), zero, RD::STORAGE_BUFFER_USAGE_DISPATCH_INDIRECT);
		items_buffer = rd->storage_buffer_create(MAX_ITEMS * sizeof(GPUItem));
	}
	rd->buffer_update(items_buffer, 0, count * sizeof(GPUItem), gpu_items);

	PushConstant push = {};
	MaterialStorage::store_camera(Projection(Transform3D(p_camera.basis, Vector3())) * p_projection.inverse(), push.inv_projection);
	push.origin[0] = p_region.position.x;
	push.origin[1] = p_region.position.y;
	push.size[0] = p_region.size.x;
	push.size[1] = p_region.size.y;
	push.item_count = count;
	push.flags = p_depth.is_null() ? FLAG_ASSUME_VISIBLE : 0;

	UniformSetCacheRD *uniform_set_cache = UniformSetCacheRD::get_singleton();
	const RD::Uniform u_state(RD::UNIFORM_TYPE_STORAGE_BUFFER, 0, state_buffer);
	const RD::Uniform u_items(RD::UNIFORM_TYPE_STORAGE_BUFFER, 1, items_buffer);

	RD::ComputeListID compute_list = rd->compute_list_begin();
	if (p_depth.is_valid()) {
		const RID nearest = MaterialStorage::get_singleton()->sampler_rd_get_default(RSE::CANVAS_ITEM_TEXTURE_FILTER_NEAREST, RSE::CANVAS_ITEM_TEXTURE_REPEAT_DISABLED);
		const RD::Uniform u_depth(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 2, Vector<RID>({ nearest, p_depth }));
		const RID test_shader = shader.version_get_shader(shader_version, MODE_TEST);
		rd->compute_list_bind_compute_pipeline(compute_list, pipelines[MODE_TEST].get_rid());
		rd->compute_list_bind_uniform_set(compute_list, uniform_set_cache->get_cache(test_shader, 0, u_state, u_items, u_depth), 0);
		rd->compute_list_set_push_constant(compute_list, &push, sizeof(PushConstant));
		rd->compute_list_dispatch_threads(compute_list, p_region.size.x, p_region.size.y, 1);
		rd->compute_list_add_barrier(compute_list);
	}
	const RID args_shader = shader.version_get_shader(shader_version, MODE_ARGS);
	rd->compute_list_bind_compute_pipeline(compute_list, pipelines[MODE_ARGS].get_rid());
	rd->compute_list_bind_uniform_set(compute_list, uniform_set_cache->get_cache(args_shader, 0, u_state, u_items), 0);
	rd->compute_list_set_push_constant(compute_list, &push, sizeof(PushConstant));
	rd->compute_list_dispatch_threads(compute_list, count, 1, 1);
	rd->compute_list_end();

	for (uint32_t i = 0; i < count; i++) {
		const uint32_t slot_offset = gpu_items[i].slot * sizeof(GPUSlot);
		items[gpu_items[i].slot].draw.call(state_buffer, slot_offset + offsetof(GPUSlot, clear_args), slot_offset + offsetof(GPUSlot, draw_args));
	}
}
