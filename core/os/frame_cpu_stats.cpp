/**************************************************************************/
/*  frame_cpu_stats.cpp                                                   */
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

#include "frame_cpu_stats.h"

#include "core/config/engine.h"
#include "core/os/mutex.h"
#include "core/os/os.h"
#include "core/string/print_string.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "core/templates/sort_array.h"

FrameCpuStats::Acc FrameCpuStats::parts[FrameCpuStats::PART_MAX];
std::atomic<uint64_t> FrameCpuStats::frame_counts[FrameCpuStats::COUNT_MAX];
uint64_t FrameCpuStats::count_sums[FrameCpuStats::COUNT_MAX] = {};
std::atomic<uint64_t> FrameCpuStats::type_usec[FrameCpuStats::BASE_TYPES];
std::atomic<uint64_t> FrameCpuStats::type_count[FrameCpuStats::BASE_TYPES];
int FrameCpuStats::frames = 0;

namespace {
struct OwnerCost {
	uint64_t usec = 0;
	uint64_t count = 0;
};
Mutex owner_mutex;
HashMap<ObjectID, OwnerCost> owner_costs;
HashMap<ObjectID, OwnerCost> node_process_costs; // Nodes' process steps.
HashMap<ObjectID, OwnerCost> node_physics_costs; // Nodes' physics steps.
HashMap<ObjectID, OwnerCost> frame_node_costs[2]; // Process, physics: the same for this frame only (BERLENGA_FRAME_CPU_LONG_MS).
HashMap<String, OwnerCost> shader_costs; // Material updates by shader.
HashMap<String, OwnerCost> param_costs; // material_set_param calls by parameter ("=" marks an unchanged value).

HashMap<String, OwnerCost> pass_costs; // Render thread CPU time by pass.
HashMap<String, OwnerCost> frame_pass_costs; // The same for this frame only (BERLENGA_FRAME_CPU_LONG_MS).
String pass_name;
uint64_t pass_begin = 0;
HashMap<String, OwnerCost> requeue_costs; // Materials queued by what is not a parameter of theirs.

// The dearest (then most frequent) entries of a map as " [name count/ms]" per frame; clears the map.
String take_top(HashMap<String, OwnerCost> &r_map, double p_frames, int p_top) {
	struct Entry {
		String name;
		OwnerCost cost;
		bool operator<(const Entry &p_other) const { return cost.usec != p_other.cost.usec ? cost.usec > p_other.cost.usec : cost.count > p_other.cost.count; }
	};
	LocalVector<Entry> entries;
	for (const KeyValue<String, OwnerCost> &E : r_map) {
		entries.push_back({ E.key, E.value });
	}
	r_map.clear();
	entries.sort();
	String s;
	for (uint32_t i = 0; i < MIN(entries.size(), (uint32_t)p_top); i++) {
		s += vformat(" [%s %.1f", entries[i].name, double(entries[i].cost.count) / p_frames);
		s += entries[i].cost.usec ? vformat("/%.3fms]", double(entries[i].cost.usec) / p_frames / 1000.0) : String("]");
	}
	return s;
}

const char *part_names[FrameCpuStats::PART_MAX] = {
	"physics",
	"process",
	"process_server_calls",
	"rs_sync",
	"rs_draw",
	"other",
	"begin_frame",
	"setup",
	"particles",
	"probes",
	"viewports",
	"canvas_render",
	"end_frame",
	"end_frame_wait",
	"notifiers",
	"post_steps",
	"queued_calls",
	"indexers",
	"scene_render",
	"dirty_instances",
	"pairing",
	"globals",
	"materials",
	"multimeshes",
	"skeletons",
	"atlases",
	"parts_refresh",
	"particle_colliders",
	"canvas",
	"list",
	"sort",
	"instances",
	"sets",
	"record",
};

const char *count_names[FrameCpuStats::COUNT_MAX] = {
	"instances",
	"pair_changes",
	"aabb",
	"dependencies",
	"set_transform",
	"set_transform_same",
	"dependency_notify",
	"materials",
	"material_sets_made",
	"material_param_set",
	"material_param_same",
	"multimeshes",
	"multimesh_kb",
	"multimesh_aabb",
	"multimesh_aabb_instances",
	"skeletons",
	"passes",
	"elements",
	"draws",
};
// The dearest nodes of a map, named, with the sum of all of them in front; clears the map. Main thread only.
String take_top_nodes(HashMap<ObjectID, OwnerCost> &r_map, double p_frames, int p_top) {
	HashMap<String, OwnerCost> named;
	OwnerCost all;
	{
		MutexLock lock(owner_mutex);
		for (const KeyValue<ObjectID, OwnerCost> &E : r_map) {
			all.usec += E.value.usec;
			all.count += E.value.count;
			OwnerCost &c = named[FrameCpuStats::owner_name ? FrameCpuStats::owner_name(E.key) : itos(uint64_t(E.key))];
			c.usec += E.value.usec; // Freed nodes share a name.
			c.count += E.value.count;
		}
		r_map.clear();
	}
	return vformat(" all %.1f/%.3fms", double(all.count) / p_frames, double(all.usec) / p_frames / 1000.0) + take_top(named, p_frames, p_top);
}
} // namespace

void FrameCpuStats::init_from_environment() {
	if (initialized) {
		return;
	}
	initialized = true;
	interval = MAX(OS::get_singleton()->get_environment("BERLENGA_FRAME_CPU_STATS").to_int(), 0);
	long_usec = (uint64_t)(MAX(OS::get_singleton()->get_environment("BERLENGA_FRAME_CPU_LONG_MS").to_float(), 0.0) * 1000.0);
	active = interval > 0 || long_usec > 0;
	for (int i = 0; i < COUNT_MAX; i++) {
		frame_counts[i].store(0);
	}
	for (int i = 0; i < BASE_TYPES; i++) {
		type_usec[i].store(0);
		type_count[i].store(0);
	}
}

void FrameCpuStats::add(Part p_part, uint64_t p_usec) {
	parts[p_part].frame_usec.fetch_add(p_usec, std::memory_order_relaxed);
}

void FrameCpuStats::queue_run(uint64_t p_usec) {
	const uint64_t draw = draw_usec.exchange(0, std::memory_order_relaxed);
	add(RENDER_QUEUE, p_usec > draw ? p_usec - draw : 0);
}

void FrameCpuStats::count(Count p_count, uint64_t p_n) {
	if (!enabled()) {
		return;
	}
	frame_counts[p_count].fetch_add(p_n, std::memory_order_relaxed);
}

void FrameCpuStats::dirty_instance(int p_base_type, uint64_t p_usec, ObjectID p_owner) {
	const int t = CLAMP(p_base_type, 0, BASE_TYPES - 1);
	type_usec[t].fetch_add(p_usec, std::memory_order_relaxed);
	type_count[t].fetch_add(1, std::memory_order_relaxed);
	MutexLock lock(owner_mutex);
	OwnerCost &c = owner_costs[p_owner];
	c.usec += p_usec;
	c.count++;
}

void FrameCpuStats::node_step(ObjectID p_node, bool p_physics, uint64_t p_usec) {
	MutexLock lock(owner_mutex);
	OwnerCost &c = (p_physics ? node_physics_costs : node_process_costs)[p_node];
	c.usec += p_usec;
	c.count++;
	if (long_usec) {
		OwnerCost &f = frame_node_costs[p_physics][p_node];
		f.usec += p_usec;
		f.count++;
	}
}

void FrameCpuStats::material_update(const String &p_shader, uint64_t p_usec) {
	MutexLock lock(owner_mutex);
	OwnerCost &c = shader_costs[p_shader];
	c.usec += p_usec;
	c.count++;
}

void FrameCpuStats::material_param(const String &p_param, bool p_same) {
	count(p_same ? MATERIAL_PARAM_SAME : MATERIAL_PARAM_SET);
	MutexLock lock(owner_mutex);
	param_costs[p_same ? "=" + p_param : p_param].count++;
}

void FrameCpuStats::material_requeue(const String &p_cause, uint32_t p_materials) {
	MutexLock lock(owner_mutex);
	requeue_costs[p_cause].count += p_materials;
}

void FrameCpuStats::pass(const String &p_name) {
	if (!enabled()) {
		return;
	}
	const uint64_t now = OS::get_singleton()->get_ticks_usec();
	MutexLock lock(owner_mutex);
	if (!pass_name.is_empty()) {
		OwnerCost &c = pass_costs[pass_name];
		c.usec += now - pass_begin;
		c.count++;
		if (long_usec) {
			OwnerCost &f = frame_pass_costs[pass_name];
			f.usec += now - pass_begin;
			f.count++;
		}
	}
	// A closing mark ("< X") times what runs after X, up to the next mark: commands and passes without a name of their own.
	pass_name = p_name.begins_with("< ") ? "(after " + p_name.substr(2) + ")" : p_name;
	pass_begin = now;
}

// One frame's parts from 1 ms up, its counts and its costliest nodes and passes: a mean over many frames hides them. The parts
// of the main loop add up to the frame; the others lie inside them (or on the render thread).
void FrameCpuStats::report_long_frame(const uint64_t *p_usec, const uint64_t *p_counts) {
	uint64_t total = 0;
	for (int i : { MAIN_PHYSICS, MAIN_PROCESS, MAIN_RS_SYNC, MAIN_RS_DRAW, MAIN_OTHER }) {
		total += p_usec[i];
	}
	String passes;
	{
		MutexLock lock(owner_mutex);
		if (total >= long_usec) {
			passes = take_top(frame_pass_costs, 1.0, TOP_OBJECTS);
		}
		frame_pass_costs.clear();
		if (total < long_usec) {
			frame_node_costs[0].clear();
			frame_node_costs[1].clear();
		}
	}
	if (total < long_usec) {
		return;
	}
	String s;
	for (int i = 0; i < PART_MAX; i++) {
		if (p_usec[i] >= 1000) {
			s += vformat(" %s=%.1f", part_names[i], double(p_usec[i]) / 1000.0);
		}
	}
	String c;
	for (int i = 0; i < COUNT_MAX; i++) {
		if (p_counts[i]) {
			c += vformat(" %s=%d", count_names[i], p_counts[i]);
		}
	}
	print_line(vformat("FRAME_CPU_LONG frame=%d %.1f ms:%s | nodes (steps/ms) process:%s | physics:%s | counts:%s | render thread by pass (count/ms):%s", Engine::get_singleton()->get_process_frames(), double(total) / 1000.0, s, take_top_nodes(frame_node_costs[0], 1.0, TOP_OBJECTS / 2), take_top_nodes(frame_node_costs[1], 1.0, TOP_OBJECTS / 2), c, passes));
}

void FrameCpuStats::end_frame() {
	if (!enabled()) {
		return;
	}
	uint64_t part_usec[PART_MAX];
	uint64_t part_counts[COUNT_MAX];
	for (int i = 0; i < PART_MAX; i++) {
		const uint64_t u = part_usec[i] = parts[i].frame_usec.exchange(0, std::memory_order_relaxed);
		parts[i].sum += u;
		parts[i].max = MAX(parts[i].max, u);
	}
	for (int i = 0; i < COUNT_MAX; i++) {
		part_counts[i] = frame_counts[i].exchange(0, std::memory_order_relaxed);
		count_sums[i] += part_counts[i];
	}
	if (long_usec) {
		report_long_frame(part_usec, part_counts);
	}
	if (interval == 0) {
		// Long frames only: nothing takes these, so they must not grow.
		MutexLock lock(owner_mutex);
		owner_costs.clear();
		node_process_costs.clear();
		node_physics_costs.clear();
		shader_costs.clear();
		param_costs.clear();
		pass_costs.clear();
		requeue_costs.clear();
		return;
	}
	frames++;
	if (frames < interval) {
		return;
	}

	const double n = double(frames);
	auto part_text = [&](int p_first, int p_end) {
		String s;
		for (int i = p_first; i < p_end; i++) {
			s += vformat(" %s=%.3f/%.3f", part_names[i], double(parts[i].sum) / n / 1000.0, double(parts[i].max) / 1000.0);
		}
		return s;
	};
	print_line(vformat("FRAME_CPU frames=%d (mean/max ms per frame)%s", frames, part_text(MAIN_PHYSICS, DRAW_BEGIN_FRAME) + part_text(DRAW_BEGIN_FRAME, SETUP_INDEXERS)));
	String counts;
	for (int i = 0; i < SHADOW_PASSES; i++) {
		counts += vformat(" %s=%.1f", count_names[i], double(count_sums[i]) / n);
	}
	print_line(vformat("FRAME_CPU_SETUP frames=%d%s | per frame:%s", frames, part_text(SETUP_INDEXERS, SHADOW_LIST), counts));
	String shadow_counts;
	for (int i = SHADOW_PASSES; i < COUNT_MAX; i++) {
		shadow_counts += vformat(" %s=%.1f", count_names[i], double(count_sums[i]) / n);
	}
	print_line(vformat("FRAME_CPU_SHADOWS frames=%d%s | per frame:%s", frames, part_text(SHADOW_LIST, PART_MAX), shadow_counts));

	// Dirty instance cost by base type and by owner (the node that made the instance dirty most).
	String types;
	for (int i = 0; i < BASE_TYPES; i++) {
		const uint64_t c = type_count[i].exchange(0, std::memory_order_relaxed);
		const uint64_t u = type_usec[i].exchange(0, std::memory_order_relaxed);
		if (c == 0) {
			continue;
		}
		const String type_name = base_type_name ? String(base_type_name(i)) : itos(i);
		types += vformat(" %s=%.1f/%.3fms", type_name, double(c) / n, double(u) / n / 1000.0);
	}
	struct Top {
		ObjectID id;
		OwnerCost cost;
		bool operator<(const Top &p_other) const { return cost.usec > p_other.cost.usec; }
	};
	LocalVector<Top> top;
	{
		MutexLock lock(owner_mutex);
		for (const KeyValue<ObjectID, OwnerCost> &E : owner_costs) {
			top.push_back({ E.key, E.value });
		}
		owner_costs.clear();
	}
	if (top.size() > 1) {
		SortArray<Top> sorter;
		sorter.sort(top.ptr(), top.size());
	}
	String owners;
	for (uint32_t i = 0; i < MIN(top.size(), (uint32_t)TOP_OBJECTS); i++) {
		const String name = top[i].id.is_null() ? String("<no node>") : (owner_name ? owner_name(top[i].id) : itos(uint64_t(top[i].id)));
		owners += vformat(" [%s %.1f/%.3fms]", name, double(top[i].cost.count) / n, double(top[i].cost.usec) / n / 1000.0);
	}
	const String nodes_process = take_top_nodes(node_process_costs, n, TOP_OBJECTS * 3);
	const String nodes_physics = take_top_nodes(node_physics_costs, n, TOP_OBJECTS * 3);
	print_line(vformat("FRAME_CPU_NODES frames=%d (steps/ms per frame) process:%s | physics:%s", frames, nodes_process, nodes_physics));

	print_line(vformat("FRAME_CPU_DIRTY frames=%d by type (count/ms per frame):%s | by owner:%s", frames, types, owners));

	String shaders;
	String params;
	String requeues;
	String passes;
	{
		MutexLock lock(owner_mutex);
		passes = take_top(pass_costs, n, TOP_OBJECTS * 3);
		shaders = take_top(shader_costs, n, TOP_OBJECTS);
		params = take_top(param_costs, n, TOP_OBJECTS * 5);
		requeues = take_top(requeue_costs, n, TOP_OBJECTS);
	}
	print_line(vformat("FRAME_CPU_PASSES frames=%d render thread by pass (count/ms per frame):%s", frames, passes));
	print_line(vformat("FRAME_CPU_MATERIALS frames=%d by shader (count/ms per frame):%s | requeued by (materials per frame):%s | parameters set (count per frame, = unchanged):%s", frames, shaders, requeues, params));

	for (int i = 0; i < PART_MAX; i++) {
		parts[i].sum = 0;
		parts[i].max = 0;
	}
	for (int i = 0; i < COUNT_MAX; i++) {
		count_sums[i] = 0;
	}
	frames = 0;
}

FrameCpuScope::FrameCpuScope(FrameCpuStats::Part p_part) :
		part(p_part) {
	if (FrameCpuStats::enabled()) {
		begin = OS::get_singleton()->get_ticks_usec();
	}
}

FrameCpuScope::~FrameCpuScope() {
	if (begin) {
		FrameCpuStats::add(part, OS::get_singleton()->get_ticks_usec() - begin);
	}
}
