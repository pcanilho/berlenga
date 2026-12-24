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

#include "core/object/callable_mp.h"
#include "core/os/os.h"
#include "servers/rendering/renderer_rd/storage_rd/material_storage.h"
#include "servers/rendering/renderer_rd/uniform_set_cache_rd.h"
#include "servers/rendering/rendering_perf_features.h"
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

VisibleDraws::Item *VisibleDraws::_request(const void *p_owner, Kind p_kind, RID p_scenario, const AABB &p_box, const Callable &p_work, const Callable &p_seen) {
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
		return nullptr;
	}
	// Never reused, so what a slot's last owner drew can't pass for the new one's.
	item->serial = ++last_serial;
	if (item->owner == nullptr) {
		item_count++;
		item->first_serial = item->serial;
		item->reported_serial = 0;
	}
	item->owner = p_owner;
	item->kind = p_kind;
	item->work = p_work;
	item->seen = p_seen;
	item->scenario = p_scenario;
	item->box = p_box;
	memset(item->args, 0, sizeof(item->args));
	return item;
}

bool VisibleDraws::request(const void *p_owner, const Callable &p_draw, RID p_scenario, const AABB &p_box, uint32_t p_index_count, uint32_t p_instance_count) {
	Item *item = _request(p_owner, KIND_DRAW, p_scenario, p_box, p_draw, Callable());
	if (item == nullptr) {
		return false;
	}
	item->args[0] = 3; // vertices, instances, first vertex, first instance
	item->args[1] = 1;
	item->args[ARGS_SPLIT] = p_index_count; // indices, instances, first index, vertex offset, first instance
	item->args[ARGS_SPLIT + 1] = p_instance_count;
	return true;
}

bool VisibleDraws::request_dispatch(const void *p_owner, const Callable &p_dispatch, RID p_scenario, const AABB &p_box, const Vector3i &p_first, const Vector3i &p_second, const Callable &p_seen) {
	Item *item = _request(p_owner, KIND_DISPATCH, p_scenario, p_box, p_dispatch, p_seen);
	if (item == nullptr) {
		return false;
	}
	for (int i = 0; i < 3; i++) {
		item->args[i] = p_first[i];
		item->args[ARGS_SPLIT + i] = p_second[i];
	}
	return true;
}

bool VisibleDraws::watch(const void *p_owner, RID p_scenario, const AABB &p_box, const Callable &p_seen) {
	return _request(p_owner, KIND_WATCH, p_scenario, p_box, Callable(), p_seen) != nullptr;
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

uint32_t VisibleDraws::add_surface(const AABB &p_box, uint32_t p_count, bool p_indexed) {
	if (surfaces.size() >= MAX_SURFACES || p_count == 0) {
		return 0;
	}
	const uint32_t slot = MAX_ITEMS + surfaces.size();
	Surface surface;
	surface.box = p_box;
	surface.count = p_count;
	surface.indexed = p_indexed;
	surfaces.push_back(surface);
	return slot * sizeof(GPUSlot) + offsetof(GPUSlot, args);
}

RID VisibleDraws::get_args_buffer() {
	_create_buffers();
	return state_buffer;
}

bool VisibleDraws::has_requests(RID p_scenario) const {
	if (!surfaces.is_empty()) {
		return true;
	}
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
	GPUItem gpu_items[MAX_SLOTS] = {};
	uint32_t count = 0;
	auto place = [&](GPUItem &r_item, const AABB &p_box) {
		const Vector3 box_min = p_box.position - p_camera.origin;
		const Vector3 box_max = box_min + p_box.size;
		for (int a = 0; a < 3; a++) {
			r_item.box_min[a] = box_min[a];
			r_item.box_max[a] = box_max[a];
		}
	};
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
		place(g, it.box);
		g.slot = i;
		g.serial = it.serial;
		memcpy(g.args, it.args, sizeof(g.args));
	}
	// (Culled to the view already, as every surface in its lists is.)
	const uint32_t surface_count = surfaces.size();
	uint64_t asked = 0;
	// BERLENGA_HIDDEN_DRAWS_STATS=N prints every N frames how many of the surfaces were left out, and the box of each.
	static const int64_t stats_every = OS::get_singleton()->get_environment("BERLENGA_HIDDEN_DRAWS_STATS").to_int();
	const bool print = stats_every > 0 && surface_count > 0 && surfaces_frame++ % uint64_t(stats_every) == 0;
	PackedStringArray boxes;
	for (uint32_t i = 0; i < surface_count; i++) {
		GPUItem &g = gpu_items[count++];
		place(g, surfaces[i].box);
		g.slot = MAX_ITEMS + i;
		g.serial = ++last_serial; // a new draw every time
		g.args[0] = surfaces[i].count; // indices, instances, first index, vertex offset, first instance; or vertices, instances, ...
		g.args[1] = 1;
		asked += surfaces[i].count;
		if (print) {
			boxes.push_back(vformat("%d triangles in %s", surfaces[i].count / 3, surfaces[i].box));
		}
	}
	surfaces.clear();
	if (count == 0) {
		return;
	}

	PushConstant push = {};
	MaterialStorage::store_camera(Projection(Transform3D(p_camera.basis, Vector3())) * p_projection.inverse(), push.inv_projection);
	push.origin[0] = p_region.position.x;
	push.origin[1] = p_region.position.y;
	push.size[0] = p_region.size.x;
	push.size[1] = p_region.size.y;
	_run(gpu_items, count, push, p_depth);

	// How many of the surfaces' draws were left out, for the counters (PERF_FEATURES) when they were asked for.
	if (surface_count > 0 && (perf_feature_take_readback(PERF_READBACK_SCREEN_READERS) || print)) {
		RD::get_singleton()->buffer_get_data_async(state_buffer, callable_mp_static(&VisibleDraws::_surfaces_read).bind(surface_count, asked, boxes), MAX_ITEMS * sizeof(GPUSlot), surface_count * sizeof(GPUSlot));
	}
}

void VisibleDraws::_surfaces_read(const PackedByteArray &p_state, uint32_t p_count, uint64_t p_asked, const PackedStringArray &p_boxes) {
	if (p_state.size() < int64_t(p_count * sizeof(GPUSlot))) {
		return;
	}
	const GPUSlot *slots = (const GPUSlot *)p_state.ptr();
	uint32_t drawn = 0;
	uint64_t indices = 0;
	for (uint32_t i = 0; i < p_count; i++) {
		drawn += slots[i].args[1];
		indices += slots[i].args[0];
	}
	perf_feature_set(PERF_SCREEN_READERS, p_count);
	perf_feature_set(PERF_SCREEN_READERS_DRAWN, drawn);
	if (p_boxes.size() == int64_t(p_count)) {
		print_line(vformat("HIDDEN_DRAWS surfaces that read the screen: %d of %d drawn, %d of %d triangles", drawn, p_count, indices / 3, p_asked / 3));
		for (uint32_t i = 0; i < p_count; i++) {
			print_line(vformat("HIDDEN_DRAWS   %s: %s", slots[i].args[1] > 0 ? "drawn" : "hidden", p_boxes[i]));
		}
	}
}

void VisibleDraws::process_traced(RID p_scenario) {
	if (item_count == 0) {
		return;
	}
	GPUItem gpu_items[MAX_ITEMS] = {};
	uint32_t count = 0;
	for (uint32_t i = 0; i < MAX_ITEMS; i++) {
		const Item &it = items[i];
		if (it.owner == nullptr || it.scenario != p_scenario || it.kind == KIND_DRAW) {
			continue;
		}
		GPUItem &g = gpu_items[count++];
		g.slot = i;
		g.serial = it.serial;
		memcpy(g.args, it.args, sizeof(g.args));
	}
	if (count > 0) {
		PushConstant push = {};
		_run(gpu_items, count, push, RID());
	}
}

void VisibleDraws::_create_buffers() {
	if (state_buffer.is_valid()) {
		return;
	}
	Vector<uint8_t> zero;
	zero.resize_initialized(MAX_SLOTS * sizeof(GPUSlot));
	state_buffer = RD::get_singleton()->storage_buffer_create(zero.size(), zero, RD::STORAGE_BUFFER_USAGE_DISPATCH_INDIRECT);
	items_buffer = RD::get_singleton()->storage_buffer_create(MAX_SLOTS * sizeof(GPUItem));
}

// Marks what is seen (p_depth: every item without it), writes the arguments and does the work.
void VisibleDraws::_run(GPUItem *p_items, uint32_t p_count, PushConstant &r_push, RID p_depth) {
	RD *rd = RD::get_singleton();
	RENDER_TIMESTAMP("Visible Draws Test");
	_create_buffers();
	rd->buffer_update(items_buffer, 0, p_count * sizeof(GPUItem), p_items);

	r_push.item_count = p_count;
	r_push.flags = p_depth.is_null() ? FLAG_ASSUME_VISIBLE : 0;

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
		rd->compute_list_set_push_constant(compute_list, &r_push, sizeof(PushConstant));
		rd->compute_list_dispatch_threads(compute_list, r_push.size[0], r_push.size[1], 1);
		rd->compute_list_add_barrier(compute_list);
	}
	const RID args_shader = shader.version_get_shader(shader_version, MODE_ARGS);
	rd->compute_list_bind_compute_pipeline(compute_list, pipelines[MODE_ARGS].get_rid());
	rd->compute_list_bind_uniform_set(compute_list, uniform_set_cache->get_cache(args_shader, 0, u_state, u_items), 0);
	rd->compute_list_set_push_constant(compute_list, &r_push, sizeof(PushConstant));
	rd->compute_list_dispatch_threads(compute_list, p_count, 1, 1);
	rd->compute_list_end();

	bool tell = false;
	for (const Kind kind : { KIND_DISPATCH, KIND_DRAW }) {
		for (uint32_t i = 0; i < p_count; i++) {
			const uint32_t slot = p_items[i].slot;
			if (slot >= MAX_ITEMS) {
				break; // the surfaces, last: the view's own passes draw them
			}
			tell = tell || items[slot].seen.is_valid();
			if (items[slot].kind == kind) {
				const uint32_t args_offset = slot * sizeof(GPUSlot) + offsetof(GPUSlot, args);
				items[slot].work.call(state_buffer, args_offset, uint32_t(args_offset + ARGS_SPLIT * sizeof(uint32_t)));
			}
		}
	}
	if (tell) {
		rd->buffer_get_data_async(state_buffer, callable_mp_static(&VisibleDraws::_state_read), 0, MAX_ITEMS * sizeof(GPUSlot));
	}
}

void VisibleDraws::_state_read(const PackedByteArray &p_state) {
	if (singleton == nullptr || p_state.size() < int(MAX_ITEMS * sizeof(GPUSlot))) {
		return;
	}
	const GPUSlot *slots = (const GPUSlot *)p_state.ptr();
	for (uint32_t i = 0; i < MAX_ITEMS; i++) {
		Item &it = singleton->items[i];
		// Below first_serial it is the slot's last owner's.
		if (it.owner != nullptr && it.seen.is_valid() && slots[i].seen_serial >= it.first_serial && slots[i].seen_serial > it.reported_serial) {
			it.reported_serial = slots[i].seen_serial;
			it.seen.call();
		}
	}
}
