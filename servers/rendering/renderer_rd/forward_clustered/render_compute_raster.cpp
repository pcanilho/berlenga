/**************************************************************************/
/*  render_compute_raster.cpp                                             */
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

// The compute rasterizer of the sun's shadow maps (docs/ideas/software-raster.md, "Moving plants"). The hardware takes the
// millions of small triangles of a field of moving plants a few vertices at a time, each through a long vertex(); a
// compute pass fills the card with the same work (Nanite's programmable rasterizer; CuRast, EGSR 2026). Before the shadow
// passes are drawn, _compute_raster_shadows() picks the GPU-culled MultiMeshes it can take from each orthographic pass,
// turns their indirect draws into dispatches (software_raster.glsl, MODE_COMPUTE_RASTER_ARGS) and rasterizes them into a
// depth buffer per pass (scene_compute_raster.glsl). Each pass then draws its other elements as ever and lays that depth
// and the triangles too large for compute over them (_compute_raster_emit()).

#include "render_forward_clustered.h"

#include "core/config/project_settings.h"
#include "core/os/os.h"
#include "servers/rendering/renderer_rd/framebuffer_cache_rd.h"
#include "servers/rendering/renderer_rd/storage_rd/mesh_storage.h"
#include "servers/rendering/renderer_rd/uniform_set_cache_rd.h"
#include "servers/rendering/rendering_server_globals.h"

using namespace RendererSceneRenderImplementation;

// The depth buffers of one frame's passes together, at 4 bytes a texel; the passes past it stay with the hardware.
static constexpr uint64_t COMPUTE_RASTER_MAX_DEPTH_BYTES = 128ull * 1024 * 1024;
// A pass clears its depth buffer and lays it over the whole pass: not worth it for fewer triangles than this, counted
// before the cull.
static constexpr uint64_t COMPUTE_RASTER_MIN_TRIANGLES = 65536;
// Past this mean edge, in texels, a level's triangles are the hardware's (RASTER_SMALL_SPAN sends the single ones).
static constexpr float COMPUTE_RASTER_MAX_EDGE = 64.0f;
static constexpr uint32_t COMPUTE_RASTER_BIG_TRIANGLES = 32768;
static constexpr uint32_t COMPUTE_RASTER_BIG_HEADER = 32; // RasterBigList's fields before its triangles.
static constexpr uint32_t COMPUTE_RASTER_BIG_TRIANGLE = 64; // RasterBig
static constexpr uint32_t COMPUTE_RASTER_PASS_BYTES = 32; // RasterPass
static constexpr uint32_t COMPUTE_RASTER_BLOCK_DRAWS = 64; // As software_raster.glsl's MODE_COMPUTE_RASTER_COUNT.

enum {
	RASTER_FLAG_CULL_BACK = 1,
	RASTER_FLAG_CULL_FRONT = 2,
	RASTER_FLAG_FRONT_COUNTER_CLOCKWISE = 4,
};

bool RenderForwardClustered::_compute_raster_initialize() {
	ComputeRaster &cr = compute_raster;
	if (cr.initialized) {
		return cr.supported;
	}
	cr.initialized = true;
	if (!scene_shader.compute_raster_initialize()) {
		return false;
	}
	RD *rd = RD::get_singleton();
	Vector<String> modes;
	modes.push_back("\n#define MODE_COMPUTE_RASTER_COUNT\n");
	modes.push_back("\n#define MODE_COMPUTE_RASTER_ARGS\n");
	cr.args_shader.initialize(modes);
	cr.args_version = cr.args_shader.version_create();
	const RID args[2] = { cr.args_shader.version_get_shader(cr.args_version, 0), cr.args_shader.version_get_shader(cr.args_version, 1) };
	Vector<String> emit_modes;
	emit_modes.push_back("");
	emit_modes.push_back("\n#define MODE_BIG\n");
	cr.emit_shader.initialize(emit_modes);
	cr.emit_version = cr.emit_shader.version_create();
	cr.supported = args[0].is_valid() && args[1].is_valid() && cr.emit_shader.version_get_shader(cr.emit_version, 0).is_valid() && cr.emit_shader.version_get_shader(cr.emit_version, 1).is_valid();
	if (!cr.supported) {
		ERR_PRINT("Compute raster: its shaders failed; shadows are drawn in hardware.");
		return false;
	}
	for (int i = 0; i < 2; i++) {
		cr.args_pipelines[i] = rd->compute_pipeline_create(args[i]);
	}
	return true;
}

// One element of a shadow pass, drawn as _render_list_template<PASS_MODE_SHADOW> draws it: appends a draw per LOD band
// and returns true, or leaves it to the hardware.
bool RenderForwardClustered::_compute_raster_element(const SceneState::ShadowPass &p_pass, uint32_t p_element) {
	ComputeRaster &cr = compute_raster;
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	const GeometryInstanceSurfaceDataCache *surf = render_list[RENDER_LIST_SECONDARY].elements[p_element];
	const RenderElementInfo &info = render_list[RENDER_LIST_SECONDARY].element_info[p_element];
	const GeometryInstanceForwardClustered *inst = surf->owner;
	if (info.cull_command == 0 || info.page_job != 0 || inst->instance_count == 0) {
		return false;
	}
	if (info.cluster_bands != 0) {
		cr.stat_refused[3]++;
		return false;
	}
	SceneShaderForwardClustered::ShaderData *shader = surf->shader_shadow;
	if (!shader || !shader->compute_raster_ok() || surf->is_raster_diced() || surf->has_raster_dice_copies() || surf->primitive != RSE::PRIMITIVE_TRIANGLES || inst->mesh_instance.is_valid() || (inst->base_flags & (INSTANCE_DATA_FLAG_PARTICLES | INSTANCE_DATA_FLAG_MULTIMESH_INDIRECT)) || !(inst->base_flags & INSTANCE_DATA_FLAG_MULTIMESH)) {
		cr.stat_refused[0]++;
		return false;
	}
	void *mesh_surface = surf->surface_shadow_only ? surf->surface_shadow_only : surf->surface_shadow;
	if (!mesh_surface) {
		return false;
	}
	RD *rd = RD::get_singleton();
	RID records_buffer;
	RID states_buffer;
	RID parts_buffer;
	RID parts_states;
	if (!mesh_storage->multimesh_get_draw_buffers(inst->data->base, records_buffer, states_buffer) || ((inst->assembly & ASSEMBLY_PART_COUNT_MASK) && !mesh_storage->multimesh_get_draw_buffers(inst->assembly_part, parts_buffer, parts_states))) {
		return false;
	}
	const uint32_t bands = info.cull_bands;
	RendererRD::MeshStorage::MeshletLevel levels[MM_CULL_MAX_BANDS];
	for (uint32_t b = 0; b < bands; b++) {
		if (!mesh_storage->mesh_surface_get_meshlet_level(mesh_surface, _mm_band_lod(info.lod_index, info.cull_band_skip, b), levels[b]) || levels[b].count == 0 || levels[b].vertices == 0 || levels[b].triangles == 0) {
			mesh_storage->mesh_surface_want_meshlets(mesh_surface);
			cr.stat_refused[1]++;
			return false;
		}
		if (levels[b].edge > COMPUTE_RASTER_MAX_EDGE * p_pass.texel) {
			cr.stat_refused[2]++;
			return false;
		}
	}

	SceneShaderForwardClustered::ShaderData::ComputeRasterKey key;
	key.specialization.shadow_views = p_pass.shadow_views >= 0;
	key.specialization.multimesh = true;
	key.specialization.multimesh_format_2d = bool(inst->base_flags & INSTANCE_DATA_FLAG_MULTIMESH_FORMAT_2D);
	key.specialization.multimesh_has_color = bool(inst->base_flags & INSTANCE_DATA_FLAG_MULTIMESH_HAS_COLOR);
	key.specialization.multimesh_has_custom_data = bool(inst->base_flags & INSTANCE_DATA_FLAG_MULTIMESH_HAS_CUSTOM_DATA);
	key.specialization.camera_cutout_off = shader->has_camera_cutout;
	if (shader->instance_state.valid && inst->data->base_type == RSE::INSTANCE_MULTIMESH) {
		key.specialization.instance_state_valid = GLOBAL_GET_CACHED(bool, "rendering/gpu_driven/instance_state_specialization") && mesh_storage->multimesh_has_instance_state(inst->data->base, RSG::rasterizer->get_frame_number());
	}
	// On a CPU device draws wait for their pipelines everywhere (_ubershaders_skipped()), so its pictures don't depend on
	// how fast it compiles.
	const bool wait = rd->get_device_type() == RenderingDeviceEnums::DEVICE_TYPE_CPU;
	const RID pipeline = shader->compute_raster_pipelines.get_pipeline(key, key.hash(), wait, RSE::PIPELINE_SOURCE_SPECIALIZATION);
	if (pipeline.is_null()) {
		cr.stat_waiting++;
		return false;
	}

	const bool mirror = inst->mirror != p_pass.flip_cull;
	const bool flip_front_face = mirror && preserve_front_facing_when_mirrored;
	SceneShaderForwardClustered::ShaderData::CullVariant cull_variant = (mirror && !flip_front_face) ? SceneShaderForwardClustered::ShaderData::CULL_VARIANT_REVERSED : SceneShaderForwardClustered::ShaderData::CULL_VARIANT_NORMAL;
	if (surf->flags & GeometryInstanceSurfaceDataCache::FLAG_USES_DOUBLE_SIDED_SHADOWS) {
		cull_variant = SceneShaderForwardClustered::ShaderData::CULL_VARIANT_DOUBLE_SIDED;
	}
	const RD::PolygonCullMode cull_mode = shader->get_cull_mode_from_cull_variant(cull_variant);

	SceneState::PushConstant push = {};
	push.base_index = p_element;
	push.assembly = inst->assembly;
	mesh_storage->_multimesh_get_motion_vectors_offsets(inst->data->base, push.multimesh_motion_vectors_current_offset, push.multimesh_motion_vectors_previous_offset);
	const MultiMeshCull::Job &job = mm_cull.jobs[mm_cull.command_counters[info.cull_command - 1] / MM_CULL_MAX_BANDS];
	const uint64_t records_address = rd->buffer_get_device_address(records_buffer);
	const uint64_t states_address = rd->buffer_get_device_address(states_buffer);
	// No part: its records, not 0, since a driver may move a guarded read above its guard and an address has no bounds.
	const uint64_t parts_address = parts_buffer.is_valid() ? rd->buffer_get_device_address(parts_buffer) : records_address;
	if (records_address == 0 || states_address == 0 || parts_address == 0) {
		return false;
	}
	for (uint32_t b = 0; b < bands; b++) {
		if (inst->assembly & ASSEMBLY_PART_COUNT_MASK) {
			push.assembly_band_base = _mm_job_band_start(job, b);
			push.assembly_band_parts = assembly_thin_parts(job.assembly[0], _mm_band_lod(job.assembly[1], job.assembly[2], b), job.assembly[3] & 0xFF);
		}
		ComputeRaster::Draw draw = {};
		draw.pipeline = pipeline;
		draw.material_uniform_set = surf->material_uniform_set_shadow;
		draw.meshlet_buffer = levels[b].buffer;
		draw.records_buffer = records_buffer;
		draw.states_buffer = states_buffer;
		draw.parts_buffer = parts_buffer;
		draw.command = info.cull_command - 1 + b;
		static_assert(sizeof(SceneState::PushConstant) - sizeof(SceneState::PushConstantUbershader) == 7 * sizeof(uint32_t));
		memcpy(draw.call, &push, 7 * sizeof(uint32_t));
		draw.call[7] = (cull_mode == RD::POLYGON_CULL_BACK ? RASTER_FLAG_CULL_BACK : 0) | (cull_mode == RD::POLYGON_CULL_FRONT ? RASTER_FLAG_CULL_FRONT : 0) | (flip_front_face ? RASTER_FLAG_FRONT_COUNTER_CLOCKWISE : 0);
		draw.call[10] = levels[b].first;
		draw.call[11] = levels[b].count;
		const uint64_t addresses[4] = { levels[b].address, records_address, states_address, parts_address };
		for (uint32_t a = 0; a < 4; a++) {
			const uint32_t at = a == 0 ? 8 : 10 + a * 2;
			draw.call[at] = uint32_t(addresses[a]);
			draw.call[at + 1] = uint32_t(addresses[a] >> 32);
		}
		draw.call[18] = levels[b].count == 1 ? MAX(1u, MIN(COMPUTE_RASTER_PACK_MAX, MIN(64u / levels[b].vertices, 124u / levels[b].triangles))) : 1u;
		cr.draws.push_back(draw);
	}
	return true;
}

void RenderForwardClustered::_compute_raster_shadows() {
	ComputeRaster &cr = compute_raster;
	cr.pass_of.clear();
	// Off at run time: the hardware again, for comparisons in one launch (turning it on needs the meshlets built at load).
	if (!RendererRD::MeshStorage::get_singleton()->compute_raster_is_enabled() || !GLOBAL_GET_CACHED(bool, "rendering/gpu_driven/shadow_compute_raster") || !_compute_raster_initialize()) {
		return;
	}
	RD *rd = RD::get_singleton();
	cr.passes.clear();
	cr.draws.clear();
	cr.batches.clear();
	cr.stat_waiting = 0;
	memset(cr.stat_refused, 0, sizeof(cr.stat_refused));
	cr.stat_over_limit = 0;
	const RenderList &list_elements = render_list[RENDER_LIST_SECONDARY];
	cr.drawn.resize(list_elements.elements.size());
	memset(cr.drawn.ptr(), 0, cr.drawn.size());
	cr.pass_of.resize(scene_state.shadow_passes.size());
	uint64_t depth_bytes = 0;
	uint32_t block_count = 0;
	for (uint32_t i = 0; i < scene_state.shadow_passes.size(); i++) {
		const SceneState::ShadowPass &pass = scene_state.shadow_passes[i];
		cr.pass_of[i] = -1;
		if (pass.copy_only || pass.element_count == 0 || pass.pass_mode != PASS_MODE_SHADOW || pass.texel <= 0.0f || pass.shadow_records || pass.rect.size.x <= 0 || pass.rect.size.y <= 0) {
			continue;
		}
		const uint64_t bytes = uint64_t(pass.rect.size.x) * pass.rect.size.y * sizeof(uint32_t);
		if (depth_bytes + bytes > COMPUTE_RASTER_MAX_DEPTH_BYTES) {
			cr.stat_over_limit++;
			continue;
		}
		const uint32_t draw_from = cr.draws.size();
		uint64_t triangles = 0;
		for (uint32_t e = pass.element_from; e < pass.element_from + pass.element_count; e += list_elements.element_info[e].repeat) {
			const uint32_t before = cr.draws.size();
			if (!_compute_raster_element(pass, e)) {
				continue;
			}
			cr.drawn[e] = 1;
			const GeometryInstanceForwardClustered *inst = list_elements.elements[e]->owner;
			// The first band's copies, as if every record were in it.
			triangles += uint64_t(inst->instance_count) * MAX(cr.draws[before].call[6], 1u) * mm_cull.commands[cr.draws[before].command * 5] / 3;
		}
		if (triangles < COMPUTE_RASTER_MIN_TRIANGLES) {
			memset(cr.drawn.ptr() + pass.element_from, 0, pass.element_count);
			cr.draws.resize(draw_from);
			continue;
		}
		struct ByMaterial {
			_FORCE_INLINE_ bool operator()(const ComputeRaster::Draw &a, const ComputeRaster::Draw &b) const {
				return a.pipeline != b.pipeline ? a.pipeline.get_id() < b.pipeline.get_id() : a.material_uniform_set.get_id() < b.material_uniform_set.get_id();
			}
		};
		SortArray<ComputeRaster::Draw, ByMaterial> sorter;
		sorter.sort(cr.draws.ptr() + draw_from, cr.draws.size() - draw_from);
		ComputeRaster::Pass p;
		p.batch_from = cr.batches.size();
		for (uint32_t d = draw_from; d < cr.draws.size(); d++) {
			const ComputeRaster::Draw &draw = cr.draws[d];
			if (d == draw_from || draw.pipeline != cr.batches[cr.batches.size() - 1].pipeline || draw.material_uniform_set != cr.batches[cr.batches.size() - 1].material_uniform_set) {
				ComputeRaster::Batch batch;
				batch.pipeline = draw.pipeline;
				batch.material_uniform_set = draw.material_uniform_set;
				batch.draw_from = d;
				batch.first_block = block_count;
				cr.batches.push_back(batch);
			}
			ComputeRaster::Batch &batch = cr.batches[cr.batches.size() - 1];
			if (batch.draw_count++ % COMPUTE_RASTER_BLOCK_DRAWS == 0) {
				batch.block_count++;
				block_count++;
			}
		}
		p.batch_count = cr.batches.size() - p.batch_from;
		p.draw_from = draw_from;
		p.draw_count = cr.draws.size() - draw_from;
		p.rect = pass.rect;
		p.rp_uniform_set = pass.rp_uniform_set;
		p.views_buffer = pass.shadow_views >= 0 ? scene_state.shadow_views_buffers[pass.shadow_views] : RID();
		p.depth_offset = uint32_t(depth_bytes / sizeof(uint32_t));
		cr.pass_of[i] = cr.passes.size();
		cr.passes.push_back(p);
		depth_bytes += bytes;
	}
	if (unlikely(_mm_cull_stats_enabled())) {
		print_line(vformat("COMPUTE_RASTER passes=%d batches=%d draws=%d depth_mb=%.1f waiting=%d refused material=%d mesh=%d large=%d clusters=%d over_limit=%d", cr.passes.size(), cr.batches.size(), cr.draws.size(), double(depth_bytes) / 1048576.0, cr.stat_waiting, cr.stat_refused[0], cr.stat_refused[1], cr.stat_refused[2], cr.stat_refused[3], cr.stat_over_limit));
	}
	if (cr.passes.is_empty()) {
		return;
	}

	RENDER_TIMESTAMP("Compute Raster Shadows");
	rd->draw_command_begin_label("Compute Raster Shadows");

	BitField<RD::BufferCreationBits> addressed = 0;
	addressed.set_flag(RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT);
	const uint32_t slots = block_count * COMPUTE_RASTER_BLOCK_DRAWS;
	if (cr.block_capacity < block_count) {
		for (RID *buffer : { &cr.draw_buffer, &cr.call_buffer, &cr.count_buffer, &cr.block_buffer }) {
			if (buffer->is_valid()) {
				rd->free_rid(*buffer);
			}
		}
		cr.block_capacity = Math::next_power_of_2(MAX(block_count, 16u));
		const uint32_t capacity = cr.block_capacity * COMPUTE_RASTER_BLOCK_DRAWS;
		cr.draw_buffer = rd->storage_buffer_create(capacity * 4 * sizeof(uint32_t));
		cr.call_buffer = rd->storage_buffer_create(capacity * sizeof(ComputeRaster::Draw::call), {}, 0, addressed);
		cr.count_buffer = rd->storage_buffer_create(capacity * 3 * sizeof(uint32_t), {}, 0, addressed);
		cr.block_buffer = rd->storage_buffer_create(cr.block_capacity * sizeof(uint32_t), {}, 0, addressed);
	}
	if (cr.batch_capacity < cr.batches.size()) {
		for (RID *buffer : { &cr.batch_buffer, &cr.args_buffer }) {
			if (buffer->is_valid()) {
				rd->free_rid(*buffer);
			}
		}
		cr.batch_capacity = Math::next_power_of_2(MAX(uint32_t(cr.batches.size()), 64u));
		cr.batch_buffer = rd->storage_buffer_create(cr.batch_capacity * 2 * sizeof(uint32_t));
		cr.args_buffer = rd->storage_buffer_create(cr.batch_capacity * 3 * sizeof(uint32_t), {}, RD::STORAGE_BUFFER_USAGE_DISPATCH_INDIRECT);
	}
	if (cr.pass_capacity < cr.passes.size()) {
		if (cr.pass_buffer.is_valid()) {
			rd->free_rid(cr.pass_buffer);
		}
		cr.pass_capacity = Math::next_power_of_2(MAX(uint32_t(cr.passes.size()), 8u));
		cr.pass_buffer = rd->storage_buffer_create(cr.pass_capacity * COMPUTE_RASTER_PASS_BYTES, {}, 0, addressed);
	}
	while (cr.targets.size() < cr.passes.size()) {
		ComputeRaster::Target target;
		target.big_buffer = rd->storage_buffer_create(COMPUTE_RASTER_BIG_HEADER + COMPUTE_RASTER_BIG_TRIANGLES * COMPUTE_RASTER_BIG_TRIANGLE, {}, RD::STORAGE_BUFFER_USAGE_DISPATCH_INDIRECT, addressed);
		rd->set_resource_name(target.big_buffer, "Compute Raster Triangles");
		cr.targets.push_back(target);
	}
	if (cr.depth_capacity < depth_bytes) {
		if (cr.depth_buffer.is_valid()) {
			rd->free_rid(cr.depth_buffer);
		}
		cr.depth_buffer = rd->storage_buffer_create(uint32_t(depth_bytes), {}, 0, addressed);
		rd->set_resource_name(cr.depth_buffer, "Compute Raster Depth");
		cr.depth_capacity = uint32_t(depth_bytes);
	}
	rd->buffer_clear(cr.depth_buffer, 0, uint32_t(depth_bytes));
	constexpr uint32_t CALL_WORDS = sizeof(ComputeRaster::Draw::call) / sizeof(uint32_t);
	cr.draw_data.resize(slots * 4);
	memset(cr.draw_data.ptr(), 0, cr.draw_data.size() * sizeof(uint32_t)); // No command where a block has no draw.
	cr.call_data.resize(slots * CALL_WORDS);
	cr.batch_data.resize(cr.batches.size() * 2);
	for (uint32_t b = 0; b < cr.batches.size(); b++) {
		const ComputeRaster::Batch &batch = cr.batches[b];
		for (uint32_t d = 0; d < batch.draw_count; d++) {
			const ComputeRaster::Draw &draw = cr.draws[batch.draw_from + d];
			const uint32_t slot = batch.first_block * COMPUTE_RASTER_BLOCK_DRAWS + d;
			cr.draw_data[slot * 4 + 0] = draw.command + 1;
			cr.draw_data[slot * 4 + 1] = draw.call[11];
			cr.draw_data[slot * 4 + 2] = draw.call[18];
			memcpy(&cr.call_data[slot * CALL_WORDS], draw.call, sizeof(draw.call));
		}
		cr.batch_data[b * 2 + 0] = batch.first_block;
		cr.batch_data[b * 2 + 1] = batch.block_count;
	}
	rd->buffer_update(cr.draw_buffer, 0, cr.draw_data.size() * sizeof(uint32_t), cr.draw_data.ptr());
	rd->buffer_update(cr.call_buffer, 0, cr.call_data.size() * sizeof(uint32_t), cr.call_data.ptr());
	rd->buffer_update(cr.batch_buffer, 0, cr.batch_data.size() * sizeof(uint32_t), cr.batch_data.ptr());

	const uint64_t pass_address = rd->buffer_get_device_address(cr.pass_buffer);
	const uint64_t depth_base = rd->buffer_get_device_address(cr.depth_buffer);
	LocalVector<uint32_t> pass_data;
	for (uint32_t p = 0; p < cr.passes.size(); p++) {
		const ComputeRaster::Pass &pass = cr.passes[p];
		ComputeRaster::Target &target = cr.targets[p];
		const uint32_t big_header[8] = { 0, 1, 0, 0, COMPUTE_RASTER_BIG_TRIANGLES, 0, 0, 0 };
		rd->buffer_update(target.big_buffer, 0, sizeof(big_header), big_header);
		const uint64_t depth_address = depth_base + uint64_t(pass.depth_offset) * sizeof(uint32_t);
		const uint64_t big_address = rd->buffer_get_device_address(target.big_buffer);
		for (uint64_t address : { depth_address, big_address }) {
			pass_data.push_back(uint32_t(address));
			pass_data.push_back(uint32_t(address >> 32));
		}
		for (int32_t v : { pass.rect.size.x, pass.rect.size.y, pass.rect.position.x, pass.rect.position.y }) {
			pass_data.push_back(uint32_t(v));
		}
	}
	DEV_ASSERT(pass_data.size() * sizeof(uint32_t) == cr.passes.size() * COMPUTE_RASTER_PASS_BYTES);
	rd->buffer_update(cr.pass_buffer, 0, pass_data.size() * sizeof(uint32_t), pass_data.ptr());

	RD::ComputeListID list = rd->compute_list_begin();
	{
		RD::Uniform u_commands(RD::UNIFORM_TYPE_STORAGE_BUFFER, 0, mm_cull.command_buffer);
		RD::Uniform u_draws(RD::UNIFORM_TYPE_STORAGE_BUFFER, 1, cr.draw_buffer);
		RD::Uniform u_counts(RD::UNIFORM_TYPE_STORAGE_BUFFER, 2, cr.count_buffer);
		RD::Uniform u_blocks(RD::UNIFORM_TYPE_STORAGE_BUFFER, 3, cr.block_buffer);
		const uint32_t push[4] = { block_count, 0, 0, 0 };
		rd->compute_list_bind_compute_pipeline(list, cr.args_pipelines[0]);
		rd->compute_list_bind_uniform_set(list, UniformSetCacheRD::get_singleton()->get_cache(cr.args_shader.version_get_shader(cr.args_version, 0), 0, u_commands, u_draws, u_counts, u_blocks), 0);
		rd->compute_list_set_push_constant(list, push, sizeof(push));
		rd->compute_list_dispatch(list, block_count, 1, 1);
	}
	rd->compute_list_add_barrier(list);
	{
		RD::Uniform u_batches(RD::UNIFORM_TYPE_STORAGE_BUFFER, 0, cr.batch_buffer);
		RD::Uniform u_blocks(RD::UNIFORM_TYPE_STORAGE_BUFFER, 1, cr.block_buffer);
		RD::Uniform u_args(RD::UNIFORM_TYPE_STORAGE_BUFFER, 2, cr.args_buffer);
		const uint32_t push[4] = { cr.batches.size(), 0, 0, 0 };
		rd->compute_list_bind_compute_pipeline(list, cr.args_pipelines[1]);
		rd->compute_list_bind_uniform_set(list, UniformSetCacheRD::get_singleton()->get_cache(cr.args_shader.version_get_shader(cr.args_version, 1), 0, u_batches, u_blocks, u_args), 0);
		rd->compute_list_set_push_constant(list, push, sizeof(push));
		rd->compute_list_dispatch_threads(list, cr.batches.size(), 1, 1);
	}
	rd->compute_list_end();

	// Every pass in one list, without barriers between them: each has its own part of the depth buffer, and atomics order
	// the draws.
	list = rd->compute_list_begin();
	rd->compute_list_add_buffer_usage(list, cr.pass_buffer, false);
	for (RID buffer : { cr.call_buffer, cr.count_buffer, cr.block_buffer }) {
		rd->compute_list_add_buffer_usage(list, buffer, false);
	}
	const uint64_t call_address = rd->buffer_get_device_address(cr.call_buffer);
	const uint64_t count_address = rd->buffer_get_device_address(cr.count_buffer);
	const uint64_t block_address = rd->buffer_get_device_address(cr.block_buffer);
	rd->compute_list_add_buffer_usage(list, cr.depth_buffer, true);
	const RID base_set = render_base_uniform_set_depth.is_valid() ? render_base_uniform_set_depth : render_base_uniform_set;
	for (uint32_t p = 0; p < cr.passes.size(); p++) {
		const ComputeRaster::Pass &pass = cr.passes[p];
		rd->compute_list_add_buffer_usage(list, cr.targets[p].big_buffer, true);
		const uint64_t address = pass_address + p * COMPUTE_RASTER_PASS_BYTES;
		for (uint32_t b = pass.batch_from; b < pass.batch_from + pass.batch_count; b++) {
			const ComputeRaster::Batch &batch = cr.batches[b];
			if (b == pass.batch_from || batch.pipeline != cr.batches[b - 1].pipeline) {
				rd->compute_list_bind_compute_pipeline(list, batch.pipeline);
			}
			if (b == pass.batch_from) {
				rd->compute_list_bind_uniform_set(list, base_set, SCENE_UNIFORM_SET);
				rd->compute_list_bind_uniform_set(list, pass.rp_uniform_set, RENDER_PASS_UNIFORM_SET);
			}
			if (batch.material_uniform_set.is_valid() && rd->uniform_set_is_valid(batch.material_uniform_set)) {
				rd->compute_list_bind_uniform_set(list, batch.material_uniform_set, MATERIAL_UNIFORM_SET);
			}
			const ComputeRaster::Draw *last = nullptr;
			for (uint32_t d = batch.draw_from; d < batch.draw_from + batch.draw_count; d++) {
				const ComputeRaster::Draw &draw = cr.draws[d];
				if (!last || draw.meshlet_buffer != last->meshlet_buffer) {
					rd->compute_list_add_buffer_usage(list, draw.meshlet_buffer, false);
				}
				if (!last || draw.records_buffer != last->records_buffer) {
					rd->compute_list_add_buffer_usage(list, draw.records_buffer, false);
					rd->compute_list_add_buffer_usage(list, draw.states_buffer, false);
				}
				if (draw.parts_buffer.is_valid() && (!last || draw.parts_buffer != last->parts_buffer)) {
					rd->compute_list_add_buffer_usage(list, draw.parts_buffer, false);
				}
				last = &draw;
			}
			uint32_t push[12] = {};
			const uint64_t addresses[4] = { address, call_address, count_address, block_address };
			for (uint32_t a = 0; a < 4; a++) {
				push[a * 2] = uint32_t(addresses[a]);
				push[a * 2 + 1] = uint32_t(addresses[a] >> 32);
			}
			push[8] = batch.first_block;
			push[9] = batch.block_count;
			push[10] = batch.draw_count;
			rd->compute_list_set_push_constant(list, push, sizeof(push));
			rd->compute_list_dispatch_indirect(list, cr.args_buffer, b * 3 * sizeof(uint32_t));
		}
	}
	rd->compute_list_end();
	rd->draw_command_end_label();
}

// In the pass's draw list, after its hardware draws.
void RenderForwardClustered::_compute_raster_emit(RD::DrawListID p_draw_list, RD::FramebufferFormatID p_framebuffer_format, int p_pass) {
	ComputeRaster &cr = compute_raster;
	RD *rd = RD::get_singleton();
	const ComputeRaster::Pass &pass = cr.passes[p_pass];
	const ComputeRaster::Target &target = cr.targets[p_pass];
	struct {
		int32_t origin[2];
		int32_t size[2];
		uint32_t view_records;
		uint32_t depth_offset;
		uint32_t pad[2];
	} push = { { pass.rect.position.x, pass.rect.position.y }, { pass.rect.size.x, pass.rect.size.y }, pass.views_buffer.is_valid() ? 1u : 0u, pass.depth_offset, {} };
	for (int mode = 0; mode < 2; mode++) {
		const RID shader = cr.emit_shader.version_get_shader(cr.emit_version, mode);
		RID *pipeline = cr.emit_pipelines[mode].getptr(p_framebuffer_format);
		if (!pipeline) {
			RD::PipelineRasterizationState raster_state;
			raster_state.cull_mode = RD::POLYGON_CULL_DISABLED;
			RD::PipelineDepthStencilState depth_state;
			depth_state.enable_depth_test = true;
			depth_state.enable_depth_write = true;
			depth_state.depth_compare_operator = RD::COMPARE_OP_GREATER_OR_EQUAL;
			cr.emit_pipelines[mode][p_framebuffer_format] = rd->render_pipeline_create(shader, p_framebuffer_format, RD::INVALID_ID, RD::RENDER_PRIMITIVE_TRIANGLES, raster_state, RD::PipelineMultisampleState(), depth_state, RD::PipelineColorBlendState());
			pipeline = cr.emit_pipelines[mode].getptr(p_framebuffer_format);
		}
		rd->draw_list_bind_render_pipeline(p_draw_list, *pipeline);
		if (mode == 0) {
			RD::Uniform u_depth(RD::UNIFORM_TYPE_STORAGE_BUFFER, 0, cr.depth_buffer);
			rd->draw_list_bind_uniform_set(p_draw_list, UniformSetCacheRD::get_singleton()->get_cache(shader, 0, u_depth), 0);
		} else {
			RD::Uniform u_big(RD::UNIFORM_TYPE_STORAGE_BUFFER, 0, target.big_buffer);
			// Any buffer as large as its header where the pass has no views: view_records says not to read it.
			RD::Uniform u_views(RD::UNIFORM_TYPE_STORAGE_BUFFER, 1, pass.views_buffer.is_valid() ? pass.views_buffer : target.big_buffer);
			rd->draw_list_bind_uniform_set(p_draw_list, UniformSetCacheRD::get_singleton()->get_cache(shader, 0, u_big, u_views), 0);
		}
		rd->draw_list_set_push_constant(p_draw_list, &push, sizeof(push));
		if (mode == 0) {
			rd->draw_list_draw(p_draw_list, false, 1, 3);
		} else {
			rd->draw_list_draw_indirect(p_draw_list, false, target.big_buffer, 0, 1, 0);
		}
	}
}

void RenderForwardClustered::_compute_raster_free() {
	ComputeRaster &cr = compute_raster;
	RD *rd = RD::get_singleton();
	for (const RID &buffer : { cr.draw_buffer, cr.call_buffer, cr.count_buffer, cr.block_buffer, cr.batch_buffer, cr.args_buffer, cr.pass_buffer, cr.depth_buffer }) {
		if (buffer.is_valid()) {
			rd->free_rid(buffer);
		}
	}
	for (const ComputeRaster::Target &target : cr.targets) {
		rd->free_rid(target.big_buffer);
	}
	cr.targets.clear();
	if (cr.args_version.is_valid()) {
		cr.args_shader.version_free(cr.args_version); // Frees its pipelines.
	}
	if (cr.emit_version.is_valid()) {
		cr.emit_shader.version_free(cr.emit_version);
	}
}
