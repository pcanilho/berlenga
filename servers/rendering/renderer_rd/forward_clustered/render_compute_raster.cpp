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
//
// The camera's depth prepass can go the same way (rendering/gpu_driven/prepass_compute_raster): the MultiMeshes the
// visibility resolve shades, each phase of the prepass into 64 bits a pixel, depth above the triangle's name, whose emit
// writes the visibility IDs the hardware would have (compute_raster_visibility_inc.glsl). Their normals and roughness,
// where a pass reads them, come from the resolve (_visibility_resolve_normal_roughness()).

#include "render_forward_clustered.h"

#include "core/config/project_settings.h"
#include "core/object/callable_mp.h"
#include "core/os/os.h"
#include "servers/rendering/renderer_rd/framebuffer_cache_rd.h"
#include "servers/rendering/renderer_rd/storage_rd/mesh_storage.h"
#include "servers/rendering/renderer_rd/uniform_set_cache_rd.h"
#include "servers/rendering/rendering_perf_features.h"
#include "servers/rendering/rendering_server_globals.h"

using namespace RendererSceneRenderImplementation;

// The depth buffers of one frame's passes together, at 4 bytes a texel; the passes past it stay with the hardware.
static constexpr uint64_t COMPUTE_RASTER_MAX_DEPTH_BYTES = 128ull * 1024 * 1024;
// A pass clears its depth buffer and lays it over the whole pass: not worth it for fewer triangles than this, counted
// before the cull.
static constexpr uint64_t COMPUTE_RASTER_MIN_TRIANGLES = 65536;
// Past this mean edge, in texels, a level's triangles are the hardware's (RASTER_SMALL_SPAN sends the single ones).
static constexpr float COMPUTE_RASTER_MAX_EDGE = 64.0f;
// The camera's nearest triangles are the large ones, but its elements reach away from it: their edges count from here.
static constexpr float COMPUTE_RASTER_NEAR_DISTANCE = 4.0f;
static constexpr uint32_t COMPUTE_RASTER_BIG_TRIANGLES = 32768;
static constexpr uint32_t COMPUTE_RASTER_CAMERA_BIG_TRIANGLES = 131072;
// Workgroups a visibility pixel can name (25 bits, 0 is none).
static constexpr uint64_t COMPUTE_RASTER_MAX_GROUPS = (1ull << 25) - 2;
static constexpr uint32_t COMPUTE_RASTER_BIG_HEADER = 32; // RasterBigList's fields before its triangles.
static constexpr uint32_t COMPUTE_RASTER_BIG_TRIANGLE = 64; // RasterBig
static constexpr uint32_t COMPUTE_RASTER_PASS_BYTES = 64; // RasterPass
static constexpr uint32_t COMPUTE_RASTER_DRAW_WORDS = 12; // software_raster.glsl, Draw
static constexpr uint32_t COMPUTE_RASTER_BLOCK_DRAWS = 64; // As software_raster.glsl's MODE_COMPUTE_RASTER_COUNT.

enum {
	RASTER_FLAG_CULL_BACK = 1,
	RASTER_FLAG_CULL_FRONT = 2,
	RASTER_FLAG_FRONT_COUNTER_CLOCKWISE = 4,
	RASTER_FLAG_THIN_CASTER = 8,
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
	modes.push_back("\n#define MODE_COMPUTE_RASTER_BASES\n");
	cr.args_shader.initialize(modes);
	cr.args_version = cr.args_shader.version_create();
	Vector<String> emit_modes;
	emit_modes.push_back("");
	emit_modes.push_back("\n#define MODE_BIG\n");
	if (RendererRD::MeshStorage::get_singleton()->compute_raster_draws_camera()) {
		emit_modes.push_back("\n#define MODE_VISIBILITY\n");
		emit_modes.push_back("\n#define MODE_BIG\n#define MODE_VISIBILITY\n");
	}
	cr.emit_shader.initialize(emit_modes);
	cr.emit_version = cr.emit_shader.version_create();
	cr.supported = true;
	for (int i = 0; i < 3; i++) {
		cr.supported = cr.supported && cr.args_shader.version_get_shader(cr.args_version, i).is_valid();
	}
	for (int i = 0; i < emit_modes.size(); i++) {
		cr.supported = cr.supported && cr.emit_shader.version_get_shader(cr.emit_version, i).is_valid();
	}
	if (!cr.supported) {
		ERR_PRINT("Compute raster: its shaders failed; shadows are drawn in hardware.");
		return false;
	}
	for (int i = 0; i < 3; i++) {
		cr.args_pipelines[i] = rd->compute_pipeline_create(cr.args_shader.version_get_shader(cr.args_version, i));
	}
	return true;
}

// One element of a shadow pass or of the camera's prepass, drawn as _render_list_template() draws it there: appends a draw
// per LOD band and returns true, or leaves it to the hardware.
bool RenderForwardClustered::_compute_raster_element(ComputeRaster::Work &r_work, const ComputeRaster::View &p_view, uint32_t p_element) {
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	const RenderListType list = p_view.visibility ? RENDER_LIST_OPAQUE : RENDER_LIST_SECONDARY;
	const GeometryInstanceSurfaceDataCache *surf = render_list[list].elements[p_element];
	const RenderElementInfo &info = render_list[list].element_info[p_element];
	const GeometryInstanceForwardClustered *inst = surf->owner;
	uint8_t &left = r_work.left[p_element];
	left = info.page_job != 0 ? ComputeRaster::LEFT_PAGES : (info.cull_command == 0 ? ComputeRaster::LEFT_UNCUT : ComputeRaster::LEFT_OTHER);
	if (info.cull_command == 0 || info.page_job != 0 || inst->instance_count == 0) {
		return false;
	}
	SceneShaderForwardClustered::ShaderData *shader = p_view.visibility ? surf->shader : surf->shader_shadow;
	if (p_view.visibility && surf->one_of_passes) {
		r_work.stat_refused[0]++;
		left = ComputeRaster::LEFT_MATERIAL;
		return false; // The hardware draws the other passes, against its own depth to the last bit.
	}
	if (p_view.visibility && (info.resolve_bits == 0 || surf->prepass_motion || (shader && shader->has_camera_cutout && inst->in_camera_cutout))) {
		left = ComputeRaster::LEFT_FORWARD;
		return false; // Drawn forward, with its motion vectors, or cut per pixel.
	}
	if (!shader || !shader->compute_raster_ok() || surf->is_raster_diced() || surf->has_raster_dice_copies() || surf->primitive != RSE::PRIMITIVE_TRIANGLES || inst->mesh_instance.is_valid() || (inst->base_flags & (INSTANCE_DATA_FLAG_PARTICLES | INSTANCE_DATA_FLAG_MULTIMESH_INDIRECT)) || !(inst->base_flags & INSTANCE_DATA_FLAG_MULTIMESH)) {
		r_work.stat_refused[0]++;
		left = ComputeRaster::LEFT_MATERIAL;
		return false;
	}
	void *mesh_surface = p_view.visibility ? surf->surface : (surf->surface_shadow_only ? surf->surface_shadow_only : surf->surface_shadow);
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
	for (uint32_t b = 0; b < MIN(bands, uint32_t(info.cluster_bands)); b++) {
		if (mm_cull.cluster_job_group[info.cluster_job - 1 + b] != 1 || !mesh_storage->mesh_surface_get_cluster_meshlets(surf->surface, _mm_band_lod(info.lod_index, info.cull_band_levels, b), levels[b])) {
			mesh_storage->mesh_surface_want_cluster_meshlets(surf->surface);
			r_work.stat_refused[3]++;
			left = ComputeRaster::LEFT_CLUSTERS;
			return false;
		}
	}
	const MultiMeshCull::Job &job = mm_cull.jobs[mm_cull.command_counters[info.cull_command - 1] / MM_CULL_MAX_BANDS];
	for (uint32_t b = info.cluster_bands; b < bands; b++) {
		if (!mesh_storage->mesh_surface_get_meshlet_level(mesh_surface, _mm_band_lod(info.lod_index, info.cull_band_levels, b), levels[b]) || levels[b].count == 0 || levels[b].vertices == 0 || levels[b].triangles == 0) {
			mesh_storage->mesh_surface_want_meshlets(mesh_surface);
			r_work.stat_refused[1]++;
			left = levels[b].address != 0 ? ComputeRaster::LEFT_HEAVY : ComputeRaster::LEFT_MESH;
			return false;
		}
		float texel = p_view.texel;
		if (p_view.distance > 0.0f) {
			// A coarse level's copies are not where the element is nearest, but from where its band starts.
			const float from = b > 0 && job.lod_eye[3] > 0.0f ? job.lod_edge[b - 1] / job.lod_eye[3] : 0.0f;
			texel *= MAX(p_view.distance, from);
		}
		if (levels[b].edge > COMPUTE_RASTER_MAX_EDGE * texel) {
			r_work.stat_refused[2]++;
			left = ComputeRaster::LEFT_LARGE;
			return false;
		}
	}

	SceneShaderForwardClustered::ShaderData::ComputeRasterKey key;
	key.visibility = p_view.visibility;
	key.specialization.shadow_views = p_view.shadow_views;
	key.specialization.region_off = p_view.visibility ? surf->region_off : 0;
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
		r_work.stat_waiting++;
		left = ComputeRaster::LEFT_WAITING;
		return false;
	}

	const bool mirror = inst->mirror != p_view.flip_cull;
	const bool flip_front_face = mirror && preserve_front_facing_when_mirrored;
	SceneShaderForwardClustered::ShaderData::CullVariant cull_variant = (mirror && !flip_front_face) ? SceneShaderForwardClustered::ShaderData::CULL_VARIANT_REVERSED : SceneShaderForwardClustered::ShaderData::CULL_VARIANT_NORMAL;
	if (!p_view.visibility && (surf->flags & GeometryInstanceSurfaceDataCache::FLAG_USES_DOUBLE_SIDED_SHADOWS)) {
		cull_variant = SceneShaderForwardClustered::ShaderData::CULL_VARIANT_DOUBLE_SIDED;
	}
	const RD::PolygonCullMode cull_mode = shader->get_cull_mode_from_cull_variant(cull_variant);

	SceneState::PushConstant push = {};
	push.base_index = p_element;
	push.assembly = inst->assembly;
	mesh_storage->_multimesh_get_motion_vectors_offsets(inst->data->base, push.multimesh_motion_vectors_current_offset, push.multimesh_motion_vectors_previous_offset);
	const uint64_t records_address = rd->buffer_get_device_address(records_buffer);
	const uint64_t states_address = rd->buffer_get_device_address(states_buffer);
	// No part: its records, not 0, since a driver may move a guarded read above its guard and an address has no bounds.
	const uint64_t parts_address = parts_buffer.is_valid() ? rd->buffer_get_device_address(parts_buffer) : records_address;
	if (records_address == 0 || states_address == 0 || parts_address == 0) {
		return false;
	}
	uint32_t packs[MM_CULL_MAX_BANDS]; // Copies of a level of one meshlet that share a workgroup.
	uint64_t most_groups = 0; // Each record is in one band.
	for (uint32_t b = 0; b < bands; b++) {
		const bool clusters = b < info.cluster_bands;
		packs[b] = !clusters && levels[b].count == 1 ? MAX(1u, MIN(COMPUTE_RASTER_PACK_MAX, MIN(64u / levels[b].vertices, 124u / levels[b].triangles))) : 1u;
		const uint64_t copies = uint64_t(inst->instance_count) * MAX(inst->assembly & ASSEMBLY_PART_COUNT_MASK, 1u);
		// A cluster of 128 vertices splits in a few meshlets of 64.
		most_groups = MAX(most_groups, copies * (clusters ? uint64_t(mm_cull.cluster_jobs[info.cluster_job - 1 + b].cluster_count) * 4 : levels[b].count) / packs[b]);
	}
	most_groups += bands; // Each band's last pack may be part full.
	if (p_view.visibility && r_work.groups + most_groups > COMPUTE_RASTER_MAX_GROUPS) {
		r_work.stat_over_limit++;
		left = ComputeRaster::LEFT_LIMIT;
		return false;
	}
	r_work.groups += most_groups;
	for (uint32_t b = 0; b < bands; b++) {
		const bool clusters = b < info.cluster_bands;
		if (p_view.visibility) {
			push.uv_offset = _visibility_resolve_push(info.resolve_bits, b);
			push.assembly_band_base = _mm_job_band_start(job, b);
			push.assembly_band_parts = inst->instance_count;
		}
		if (clusters) {
			const MultiMeshCull::ClusterJob &cj = mm_cull.cluster_jobs[info.cluster_job - 1 + b];
			push.assembly_band_base = cj.cluster_list - job.list_offset;
			push.assembly_band_parts = cj.record_count;
		} else if (inst->assembly & ASSEMBLY_PART_COUNT_MASK) {
			push.assembly_band_base = _mm_job_band_start(job, b);
			push.assembly_band_parts = assembly_thin_parts(job.assembly[0], _mm_band_lod(job.assembly[1], job.assembly[2], b), job.assembly[3] & 0xFF);
		}
		ComputeRaster::Draw draw = {};
		draw.pipeline = pipeline;
		draw.material_uniform_set = p_view.visibility ? surf->material_uniform_set : surf->material_uniform_set_shadow;
		draw.meshlet_buffer = levels[b].buffer;
		draw.records_buffer = records_buffer;
		draw.states_buffer = states_buffer;
		draw.parts_buffer = parts_buffer;
		if (clusters) {
			const MultiMeshCull::ClusterJob &cj = mm_cull.cluster_jobs[info.cluster_job - 1 + b];
			draw.command = cj.command_offset / 5;
			draw.clusters = cj.cluster_count;
			draw.count_slot = cj.count_slot;
			draw.triangles = uint64_t(inst->instance_count) * mesh_storage->mesh_surface_get_index_count(mesh_surface, info.lod_index) / 3;
		} else {
			draw.command = info.cull_command - 1 + b;
			draw.triangles = uint64_t(inst->instance_count) * ((inst->assembly & ASSEMBLY_PART_COUNT_MASK) ? MAX(push.assembly_band_parts, 1u) : 1u) * mm_cull.commands[draw.command * 5] / 3;
		}
		static_assert(sizeof(SceneState::PushConstant) - sizeof(SceneState::PushConstantUbershader) == 7 * sizeof(uint32_t));
		memcpy(draw.call, &push, 7 * sizeof(uint32_t));
		draw.call[7] = (cull_mode == RD::POLYGON_CULL_BACK ? RASTER_FLAG_CULL_BACK : 0) | (cull_mode == RD::POLYGON_CULL_FRONT ? RASTER_FLAG_CULL_FRONT : 0) | (flip_front_face ? RASTER_FLAG_FRONT_COUNTER_CLOCKWISE : 0) | (p_view.visibility && shader->thin_shadow_caster ? RASTER_FLAG_THIN_CASTER : 0);
		r_work.thin_casters = r_work.thin_casters || (p_view.visibility && shader->thin_shadow_caster);
		draw.call[10] = levels[b].first;
		draw.call[11] = levels[b].count;
		const uint64_t addresses[4] = { levels[b].address, records_address, states_address, parts_address };
		for (uint32_t a = 0; a < 4; a++) {
			const uint32_t at = a == 0 ? 8 : 10 + a * 2;
			draw.call[at] = uint32_t(addresses[a]);
			draw.call[at + 1] = uint32_t(addresses[a] >> 32);
		}
		draw.call[18] = packs[b];
		draw.call[19] = job.list_offset + 1;
		if (clusters) {
			draw.call[20] = draw.command + 1;
			draw.call[21] = r_work.cluster_sums;
			draw.call[22] = levels[b].clusters_at;
			r_work.cluster_sums += draw.clusters;
		}
		r_work.draws.push_back(draw);
	}
	left = ComputeRaster::LEFT_NOTHING;
	return true;
}

// The draws from p_draw_from on into batches, a dispatch each: one pass's.
void RenderForwardClustered::_compute_raster_pass_batches(ComputeRaster::Work &r_work, uint32_t p_draw_from, ComputeRaster::Pass &r_pass) {
	struct ByMaterial {
		_FORCE_INLINE_ bool operator()(const ComputeRaster::Draw &a, const ComputeRaster::Draw &b) const {
			return a.pipeline != b.pipeline ? a.pipeline.get_id() < b.pipeline.get_id() : a.material_uniform_set.get_id() < b.material_uniform_set.get_id();
		}
	};
	SortArray<ComputeRaster::Draw, ByMaterial> sorter;
	sorter.sort(r_work.draws.ptr() + p_draw_from, r_work.draws.size() - p_draw_from);
	r_pass.batch_from = r_work.batches.size();
	for (uint32_t d = p_draw_from; d < r_work.draws.size(); d++) {
		const ComputeRaster::Draw &draw = r_work.draws[d];
		if (d == p_draw_from || draw.pipeline != r_work.batches[r_work.batches.size() - 1].pipeline || draw.material_uniform_set != r_work.batches[r_work.batches.size() - 1].material_uniform_set) {
			ComputeRaster::Batch batch;
			batch.pipeline = draw.pipeline;
			batch.material_uniform_set = draw.material_uniform_set;
			batch.draw_from = d;
			batch.first_block = r_work.block_count;
			r_work.batches.push_back(batch);
		}
		ComputeRaster::Batch &batch = r_work.batches[r_work.batches.size() - 1];
		if (batch.draw_count++ % COMPUTE_RASTER_BLOCK_DRAWS == 0) {
			batch.block_count++;
			r_work.block_count++;
		}
	}
	r_pass.batch_count = r_work.batches.size() - r_pass.batch_from;
}

void RenderForwardClustered::_compute_raster_shadows() {
	ComputeRaster::Work &work = compute_raster.shadows;
	compute_raster.pass_of.clear();
	// Off at run time: the hardware again, for comparisons in one launch (turning it on needs the meshlets built at load).
	const bool enabled = RendererRD::MeshStorage::get_singleton()->compute_raster_is_enabled() && GLOBAL_GET_CACHED(bool, "rendering/gpu_driven/shadow_compute_raster") && _compute_raster_initialize();
	if (!enabled && !compute_raster.tally_wanted) {
		return;
	}
	work.begin(render_list[RENDER_LIST_SECONDARY].elements.size());
	if (!enabled) {
		if (work.left.size() > 0) {
			memset(work.left.ptr(), ComputeRaster::LEFT_OFF, work.left.size());
		}
		_compute_raster_tally_shadows();
		return;
	}
	const RenderList &list_elements = render_list[RENDER_LIST_SECONDARY];
	compute_raster.pass_of.resize(scene_state.shadow_passes.size());
	for (uint32_t i = 0; i < scene_state.shadow_passes.size(); i++) {
		const SceneState::ShadowPass &pass = scene_state.shadow_passes[i];
		compute_raster.pass_of[i] = -1;
		if (pass.copy_only || pass.element_count == 0 || pass.pass_mode != PASS_MODE_SHADOW || pass.texel <= 0.0f || pass.shadow_records || pass.rect.size.x <= 0 || pass.rect.size.y <= 0) {
			continue;
		}
		const uint64_t bytes = uint64_t(pass.rect.size.x) * pass.rect.size.y * sizeof(uint32_t);
		if (work.depth_bytes + bytes > COMPUTE_RASTER_MAX_DEPTH_BYTES) {
			work.stat_over_limit++;
			memset(work.left.ptr() + pass.element_from, ComputeRaster::LEFT_LIMIT, pass.element_count);
			continue;
		}
		ComputeRaster::View view;
		view.flip_cull = pass.flip_cull;
		view.shadow_views = pass.shadow_views >= 0;
		view.texel = pass.texel;
		const uint32_t draw_from = work.draws.size();
		uint64_t triangles = 0;
		for (uint32_t e = pass.element_from; e < pass.element_from + pass.element_count; e += list_elements.element_info[e].repeat) {
			const uint32_t before = work.draws.size();
			if (_compute_raster_element(work, view, e)) {
				work.drawn[e] = 1;
				triangles += work.draws[before].triangles; // The first band's copies, as if every record were in it.
			}
		}
		if (triangles < COMPUTE_RASTER_MIN_TRIANGLES) {
			memset(work.drawn.ptr() + pass.element_from, 0, pass.element_count);
			for (uint32_t e = pass.element_from; e < pass.element_from + pass.element_count; e++) {
				work.left[e] = work.left[e] == ComputeRaster::LEFT_NOTHING ? ComputeRaster::LEFT_FEW : work.left[e];
			}
			work.draws.resize(draw_from);
			continue;
		}
		ComputeRaster::Pass p;
		_compute_raster_pass_batches(work, draw_from, p);
		p.rect = pass.rect;
		p.rp_uniform_set = pass.rp_uniform_set;
		p.views_buffer = pass.shadow_views >= 0 ? scene_state.shadow_views_buffers[pass.shadow_views] : RID();
		p.depth_offset = uint32_t(work.depth_bytes / sizeof(uint32_t));
		compute_raster.pass_of[i] = work.passes.size();
		work.passes.push_back(p);
		work.depth_bytes += bytes;
	}
	_compute_raster_print("COMPUTE_RASTER", work);
	if (compute_raster.tally_wanted) {
		_compute_raster_tally_shadows();
	}
	if (work.passes.is_empty()) {
		return;
	}
	RENDER_TIMESTAMP("Compute Raster Shadows");
	RD::get_singleton()->draw_command_begin_label("Compute Raster Shadows");
	_compute_raster_upload(work, COMPUTE_RASTER_BIG_TRIANGLES);
	_compute_raster_dispatch(work, 0);
	RD::get_singleton()->draw_command_end_label();
}

// Before the camera's prepass: which elements of the opaque list go to compute in both its phases (compute_raster.camera's
// drawn). p_wanted: the colour pass resolves with last frame's pipelines. p_normal_roughness: a later pass reads the
// normals, so the resolve must have a pipeline for them.
void RenderForwardClustered::_compute_raster_camera_begin(const RenderDataRD *p_render_data, bool p_wanted, const Size2i &p_size, RID p_rp_uniform_set, const SceneShaderForwardClustered::ShaderSpecialization &p_base_specialization, RID p_normal_roughness) {
	ComputeRaster::Work &work = compute_raster.camera;
	const RenderList &opaque = render_list[RENDER_LIST_OPAQUE];
	work.begin(opaque.elements.size());
	compute_raster.camera_normals = p_normal_roughness.is_valid();
	const bool enabled = RendererRD::MeshStorage::get_singleton()->compute_raster_draws_camera() && GLOBAL_GET_CACHED(bool, "rendering/gpu_driven/prepass_compute_raster");
	if (compute_raster.tally_wanted && opaque.elements.size() > 0) {
		memset(work.left.ptr(), enabled ? ComputeRaster::LEFT_FORWARD : ComputeRaster::LEFT_OFF, opaque.elements.size());
	}
	if (!p_wanted || !enabled || !visibility_resolve.multimeshes || !_compute_raster_initialize()) {
		if (compute_raster.tally_wanted) {
			_compute_raster_tally(work, RENDER_LIST_OPAQUE, 0, opaque.elements.size(), true);
		}
		return;
	}
	const RD::FramebufferFormatID normals_format = p_normal_roughness.is_valid() ? RD::get_singleton()->framebuffer_get_format(FramebufferCacheRD::get_singleton()->get_cache(p_normal_roughness)) : RD::INVALID_ID;
	visibility_resolve.prepass_specialization.resize(opaque.elements.size());
	const Projection &projection = p_render_data->scene_data->cam_projection;
	// World units a pixel covers at a distance of 1, or anywhere in an orthographic view.
	const float pixel = 2.0f / (Math::abs(float(projection.columns[1][1])) * float(p_size.y));
	const Vector3 eye = p_render_data->scene_data->cam_transform.origin;
	ComputeRaster::View view;
	view.visibility = true;
	uint64_t triangles = 0;
	for (uint32_t e = 0; e < opaque.elements.size(); e += MAX(opaque.element_info[e].repeat, 1u)) {
		if (opaque.element_info[e].resolve_bits == 0) {
			continue;
		}
		const GeometryInstanceSurfaceDataCache *surf = opaque.elements[e];
		if (p_normal_roughness.is_valid()) {
			// Both resolves shade by the colour pass's material, its batches by what that compiles out.
			if (surf->get_color_shader() != surf->shader || surf->get_color_uniform_set() != surf->material_uniform_set || surf->color_region_off != surf->region_off) {
				work.stat_refused[4]++;
				work.left[e] = ComputeRaster::LEFT_NORMALS;
				continue;
			}
			const uint32_t flags = surf->owner->base_flags;
			SceneShaderForwardClustered::ShaderSpecialization specialization = p_base_specialization;
			specialization.multimesh = true;
			specialization.multimesh_format_2d = bool(flags & INSTANCE_DATA_FLAG_MULTIMESH_FORMAT_2D);
			specialization.multimesh_has_color = bool(flags & INSTANCE_DATA_FLAG_MULTIMESH_HAS_COLOR);
			specialization.multimesh_has_custom_data = bool(flags & INSTANCE_DATA_FLAG_MULTIMESH_HAS_CUSTOM_DATA);
			if (surf->shader->instance_state.valid && surf->owner->data->base_type == RSE::INSTANCE_MULTIMESH) {
				specialization.instance_state_valid = GLOBAL_GET_CACHED(bool, "rendering/gpu_driven/instance_state_specialization") && RendererRD::MeshStorage::get_singleton()->multimesh_has_instance_state(surf->owner->data->base, RSG::rasterizer->get_frame_number());
			}
			specialization.camera_cutout_off = surf->shader->has_camera_cutout && !surf->owner->in_camera_cutout;
			specialization.region_off = surf->region_off;
			if (!surf->shader->visibility_resolve_normal_roughness_request(normals_format, specialization)) {
				work.stat_waiting++;
				work.left[e] = ComputeRaster::LEFT_WAITING;
				continue;
			}
			visibility_resolve.prepass_specialization[e] = specialization;
		}
		view.texel = pixel;
		if (!projection.is_orthogonal()) {
			const AABB &aabb = surf->owner->transformed_aabb;
			view.distance = MAX(float(eye.distance_to(eye.clamp(aabb.position, aabb.get_end()))), COMPUTE_RASTER_NEAR_DISTANCE);
		}
		const uint32_t before = work.draws.size();
		if (_compute_raster_element(work, view, e)) {
			work.drawn[e] = 1;
			triangles += work.draws[before].triangles;
		}
	}
	if (triangles < COMPUTE_RASTER_MIN_TRIANGLES) {
		for (uint32_t e = 0; e < work.drawn.size(); e++) {
			work.left[e] = work.drawn[e] ? ComputeRaster::LEFT_FEW : work.left[e];
			work.drawn[e] = 0;
		}
		work.draws.clear();
	} else {
		ComputeRaster::Pass pass;
		_compute_raster_pass_batches(work, 0, pass);
		pass.rect = Rect2i(Point2i(), p_size);
		pass.rp_uniform_set = p_rp_uniform_set;
		work.passes.push_back(pass);
		work.depth_bytes = uint64_t(p_size.x) * p_size.y * sizeof(uint64_t);
	}
	_compute_raster_print("COMPUTE_RASTER_CAMERA", work);
	if (compute_raster.tally_wanted) {
		_compute_raster_tally(work, RENDER_LIST_OPAQUE, 0, opaque.elements.size(), true);
	}
	if (!work.passes.is_empty()) {
		_compute_raster_upload(work, COMPUTE_RASTER_CAMERA_BIG_TRIANGLES);
	}
}

// After the hardware draws of the prepass's phase (0: its only or first, 1: its second) and before the cull that follows,
// which writes the lists again: the elements _compute_raster_camera_begin() took, into the depth and the visibility IDs.
void RenderForwardClustered::_compute_raster_camera(const RenderDataRD *p_render_data, const Ref<RenderSceneBuffersRD> &p_render_buffers, uint32_t p_phase) {
	ComputeRaster::Work &work = compute_raster.camera;
	if (work.passes.is_empty()) {
		return;
	}
	RD *rd = RD::get_singleton();
	RENDER_TIMESTAMP("Compute Raster Prepass");
	rd->draw_command_begin_label("Compute Raster Prepass");
	_compute_raster_dispatch(work, p_phase == 0 ? 0 : mm_cull.command_capacity);
	const RID ids = p_render_buffers->get_texture(RB_SCOPE_FORWARD_CLUSTERED, SNAME("visibility_ids"));
	const RID framebuffer = FramebufferCacheRD::get_singleton()->get_cache(ids, p_render_buffers->get_depth_texture());
	RD::DrawListID draw_list = rd->draw_list_begin(framebuffer, RD::DRAW_DEFAULT_ALL, Vector<Color>(), 0.0f, 0u, p_render_data->render_region);
	_compute_raster_emit(draw_list, rd->framebuffer_get_format(framebuffer), work, 0, true);
	rd->draw_list_end();
	rd->draw_command_end_label();
}

// What compute drew of a pass's elements and what it left to the hardware, for PERF_FEATURES. A MultiMesh's triangles
// are known only with the GPU's counts, a frame later.
void RenderForwardClustered::_compute_raster_tally(const ComputeRaster::Work &p_work, RenderListType p_list, uint32_t p_from, uint32_t p_count, bool p_camera) {
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	const RenderList &list = render_list[p_list];
	PackedInt32Array &rows = compute_raster.tally_rows[p_camera];
	compute_raster.tally_sums[p_camera].resize_initialized(ComputeRaster::LEFT_MAX);
	int64_t *sums = compute_raster.tally_sums[p_camera].ptrw();
	for (uint32_t e = p_from; e < p_from + p_count; e += MAX(list.element_info[e].repeat, 1u)) {
		const RenderElementInfo &info = list.element_info[e];
		const GeometryInstanceSurfaceDataCache *surf = list.elements[e];
		if (info.cull_command == 0) {
			// Not culled, so it has no place in a list compute could read.
			const uint8_t left = p_work.left[e] == ComputeRaster::LEFT_PAGES || info.page_job != 0 ? ComputeRaster::LEFT_PAGES : ComputeRaster::LEFT_UNCUT;
			void *drawn = p_camera ? surf->surface : (surf->surface_shadow_only ? surf->surface_shadow_only : surf->surface_shadow); // Whose levels lod_index counts.
			sums[left] += int64_t(mesh_storage->mesh_surface_get_index_count(drawn, info.lod_index) / 3) * MAX(surf->owner->instance_count, 1u) * MAX(info.repeat, 1u);
			continue;
		}
		const MultiMeshCull::Job &job = mm_cull.jobs[mm_cull.command_counters[info.cull_command - 1] / MM_CULL_MAX_BANDS];
		for (uint32_t b = 0; b < info.cull_bands; b++) {
			const uint32_t command = info.cull_command - 1 + b;
			const uint32_t parts = (job.assembly[0] & ASSEMBLY_PART_COUNT_MASK) ? assembly_thin_parts(job.assembly[0], _mm_band_lod(job.assembly[1], job.assembly[2], b), job.assembly[3] & 0xFF) : 1;
			rows.push_back(mm_cull.command_counters[command]);
			rows.push_back(mm_cull.commands[command * 5] / 3 * parts);
			rows.push_back(p_work.left[e]);
		}
	}
}

// The sun's cascades drawn this frame, without the layers only copied.
void RenderForwardClustered::_compute_raster_tally_shadows() {
	for (const SceneState::ShadowPass &pass : scene_state.shadow_passes) {
		if (!pass.copy_only && pass.pass_mode == PASS_MODE_SHADOW && pass.texel > 0.0f) {
			_compute_raster_tally(compute_raster.shadows, RENDER_LIST_SECONDARY, pass.element_from, pass.element_count, false);
		}
	}
}

// Asks for the counts of the tallied draws as the GPU has them at this point, without a stall: the camera's before the
// colour pass's re-cull starts them over, the rest before the next render's culls do.
bool RenderForwardClustered::_compute_raster_tally_read_back(bool p_camera) {
	PackedInt32Array &rows = compute_raster.tally_rows[p_camera];
	PackedInt64Array &sums = compute_raster.tally_sums[p_camera];
	const bool counted = !sums.is_empty() && mm_cull.jobs_dispatched > 0;
	if (counted) {
		RD::get_singleton()->buffer_get_data_async(mm_cull.counter_buffer, callable_mp_static(&RenderForwardClustered::_compute_raster_tally_read).bind(rows, sums, p_camera), 0, mm_cull.jobs_dispatched * MM_CULL_MAX_BANDS * sizeof(uint32_t));
	}
	rows.clear();
	sums.clear();
	return counted;
}

void RenderForwardClustered::_compute_raster_tally_read(const Vector<uint8_t> &p_data, const PackedInt32Array &p_rows, const PackedInt64Array &p_sums, bool p_camera) {
	const uint32_t *counts = reinterpret_cast<const uint32_t *>(p_data.ptr());
	const uint32_t count = p_data.size() / sizeof(uint32_t);
	int64_t triangles[ComputeRaster::LEFT_MAX];
	for (uint32_t i = 0; i < ComputeRaster::LEFT_MAX; i++) {
		triangles[i] = p_sums[i];
	}
	for (int64_t i = 0; i + 2 < p_rows.size(); i += 3) {
		if (uint32_t(p_rows[i]) < count) {
			triangles[p_rows[i + 2]] += int64_t(counts[p_rows[i]]) * p_rows[i + 1];
		}
	}
	static const char *reasons[ComputeRaster::LEFT_MAX] = { "compute", "other", "uncut", "pages", "forward", "material", "mesh", "heavy", "large", "clusters", "normals", "waiting", "limit", "few", "off" };
	int64_t all = 0;
	String line = p_camera ? "COMPUTE_RASTER_REACH camera ktris:" : "COMPUTE_RASTER_REACH shadows ktris:";
	for (uint32_t i = 0; i < ComputeRaster::LEFT_MAX; i++) {
		all += triangles[i];
		line += vformat(" %s=%d", reasons[i], triangles[i] / 1000);
	}
	perf_feature_set(p_camera ? PERF_COMPUTE_CAMERA_KTRIS : PERF_COMPUTE_SHADOW_KTRIS, triangles[ComputeRaster::LEFT_NOTHING] / 1000);
	perf_feature_set(p_camera ? PERF_COMPUTE_CAMERA_ALL_KTRIS : PERF_COMPUTE_SHADOW_ALL_KTRIS, all / 1000);
	print_verbose(line);
}

void RenderForwardClustered::_compute_raster_print(const char *p_name, const ComputeRaster::Work &p_work) {
	if (unlikely(_mm_cull_stats_enabled())) {
		uint32_t clusters = 0;
		for (const ComputeRaster::Draw &draw : p_work.draws) {
			clusters += draw.clusters > 0;
		}
		print_line(vformat("%s passes=%d batches=%d draws=%d by_clusters=%d depth_mb=%.1f waiting=%d refused material=%d mesh=%d large=%d clusters=%d over_limit=%d normals=%d", p_name, p_work.passes.size(), p_work.batches.size(), p_work.draws.size(), clusters, double(p_work.depth_bytes) / 1048576.0, p_work.stat_waiting, p_work.stat_refused[0], p_work.stat_refused[1], p_work.stat_refused[2], p_work.stat_refused[3], p_work.stat_over_limit, p_work.stat_refused[4]));
	}
}

// The passes' buffers, grown to them, and what the processor writes there.
void RenderForwardClustered::_compute_raster_upload(ComputeRaster::Work &r_work, uint32_t p_big_triangles) {
	RD *rd = RD::get_singleton();
	BitField<RD::BufferCreationBits> addressed = 0;
	addressed.set_flag(RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT);
	const uint32_t slots = r_work.block_count * COMPUTE_RASTER_BLOCK_DRAWS;
	if (r_work.block_capacity < r_work.block_count) {
		for (RID *buffer : { &r_work.draw_buffer, &r_work.call_buffer, &r_work.count_buffer, &r_work.block_buffer }) {
			if (buffer->is_valid()) {
				rd->free_rid(*buffer);
			}
		}
		r_work.block_capacity = Math::next_power_of_2(MAX(r_work.block_count, 16u));
		const uint32_t capacity = r_work.block_capacity * COMPUTE_RASTER_BLOCK_DRAWS;
		r_work.draw_buffer = rd->storage_buffer_create(capacity * COMPUTE_RASTER_DRAW_WORDS * sizeof(uint32_t));
		r_work.call_buffer = rd->storage_buffer_create(capacity * sizeof(ComputeRaster::Draw::call), {}, 0, addressed);
		r_work.count_buffer = rd->storage_buffer_create(capacity * 3 * sizeof(uint32_t), {}, 0, addressed);
		r_work.block_buffer = rd->storage_buffer_create(r_work.block_capacity * sizeof(uint32_t), {}, 0, addressed);
	}
	if (r_work.batch_capacity < r_work.batches.size()) {
		for (RID *buffer : { &r_work.batch_buffer, &r_work.args_buffer }) {
			if (buffer->is_valid()) {
				rd->free_rid(*buffer);
			}
		}
		r_work.batch_capacity = Math::next_power_of_2(MAX(uint32_t(r_work.batches.size()), 64u));
		r_work.batch_buffer = rd->storage_buffer_create(r_work.batch_capacity * 4 * sizeof(uint32_t), {}, 0, addressed);
		r_work.args_buffer = rd->storage_buffer_create(r_work.batch_capacity * 3 * sizeof(uint32_t), {}, RD::STORAGE_BUFFER_USAGE_DISPATCH_INDIRECT);
	}
	if (r_work.cluster_sum_capacity < MAX(r_work.cluster_sums, 1u)) {
		if (r_work.cluster_sum_buffer.is_valid()) {
			rd->free_rid(r_work.cluster_sum_buffer);
		}
		r_work.cluster_sum_capacity = Math::next_power_of_2(MAX(r_work.cluster_sums, 1024u));
		r_work.cluster_sum_buffer = rd->storage_buffer_create(r_work.cluster_sum_capacity * sizeof(uint32_t), {}, 0, addressed);
	}
	if (r_work.pass_capacity < r_work.passes.size()) {
		if (r_work.pass_buffer.is_valid()) {
			rd->free_rid(r_work.pass_buffer);
		}
		r_work.pass_capacity = Math::next_power_of_2(MAX(uint32_t(r_work.passes.size()), 8u));
		r_work.pass_buffer = rd->storage_buffer_create(r_work.pass_capacity * COMPUTE_RASTER_PASS_BYTES, {}, 0, addressed);
	}
	while (r_work.big_buffers.size() < r_work.passes.size()) {
		const RID buffer = rd->storage_buffer_create(COMPUTE_RASTER_BIG_HEADER + p_big_triangles * COMPUTE_RASTER_BIG_TRIANGLE, {}, RD::STORAGE_BUFFER_USAGE_DISPATCH_INDIRECT, addressed);
		rd->set_resource_name(buffer, "Compute Raster Triangles");
		r_work.big_buffers.push_back(buffer);
	}
	r_work.big_triangles = p_big_triangles;
	if (r_work.depth_capacity < r_work.depth_bytes) {
		if (r_work.depth_buffer.is_valid()) {
			rd->free_rid(r_work.depth_buffer);
		}
		r_work.depth_buffer = rd->storage_buffer_create(uint32_t(r_work.depth_bytes), {}, 0, addressed);
		rd->set_resource_name(r_work.depth_buffer, "Compute Raster Depth");
		r_work.depth_capacity = uint32_t(r_work.depth_bytes);
	}
	constexpr uint32_t CALL_WORDS = sizeof(ComputeRaster::Draw::call) / sizeof(uint32_t);
	r_work.draw_data.resize(slots * COMPUTE_RASTER_DRAW_WORDS);
	memset(r_work.draw_data.ptr(), 0, r_work.draw_data.size() * sizeof(uint32_t)); // No command where a block has no draw.
	r_work.call_data.resize(slots * CALL_WORDS);
	r_work.batch_data.resize(r_work.batches.size() * 4);
	for (uint32_t b = 0; b < r_work.batches.size(); b++) {
		const ComputeRaster::Batch &batch = r_work.batches[b];
		for (uint32_t d = 0; d < batch.draw_count; d++) {
			const ComputeRaster::Draw &draw = r_work.draws[batch.draw_from + d];
			const uint32_t slot = batch.first_block * COMPUTE_RASTER_BLOCK_DRAWS + d;
			uint32_t *w = r_work.draw_data.ptr() + slot * COMPUTE_RASTER_DRAW_WORDS;
			w[0] = draw.command + 1;
			w[1] = draw.call[11];
			w[2] = draw.call[18];
			if (draw.clusters > 0) {
				w[3] = draw.clusters;
				w[4] = draw.count_slot;
				w[5] = draw.call[21];
				w[6] = draw.call[5];
				w[7] = draw.call[6];
				const uint64_t table = (uint64_t(draw.call[9]) << 32 | draw.call[8]) + draw.call[22] * sizeof(uint32_t);
				w[8] = uint32_t(table);
				w[9] = uint32_t(table >> 32);
			}
			memcpy(&r_work.call_data[slot * CALL_WORDS], draw.call, sizeof(draw.call));
		}
		const uint32_t data[4] = { batch.first_block, batch.draw_count, 0, 0 };
		memcpy(&r_work.batch_data[b * 4], data, sizeof(data));
	}
	rd->buffer_update(r_work.draw_buffer, 0, r_work.draw_data.size() * sizeof(uint32_t), r_work.draw_data.ptr());
	rd->buffer_update(r_work.call_buffer, 0, r_work.call_data.size() * sizeof(uint32_t), r_work.call_data.ptr());
	rd->buffer_update(r_work.batch_buffer, 0, r_work.batch_data.size() * sizeof(uint32_t), r_work.batch_data.ptr());

	const uint64_t depth_base = rd->buffer_get_device_address(r_work.depth_buffer);
	const uint64_t commands_address = mm_cull.cluster_command_buffer.is_valid() ? rd->buffer_get_device_address(mm_cull.cluster_command_buffer) : 0;
	LocalVector<uint32_t> pass_data;
	for (uint32_t p = 0; p < r_work.passes.size(); p++) {
		const ComputeRaster::Pass &pass = r_work.passes[p];
		const auto push_address = [&](uint64_t p_address) {
			pass_data.push_back(uint32_t(p_address));
			pass_data.push_back(uint32_t(p_address >> 32));
		};
		push_address(depth_base + uint64_t(pass.depth_offset) * sizeof(uint32_t));
		push_address(rd->buffer_get_device_address(r_work.big_buffers[p]));
		for (int32_t v : { pass.rect.size.x, pass.rect.size.y, pass.rect.position.x, pass.rect.position.y }) {
			pass_data.push_back(uint32_t(v));
		}
		const uint64_t sums_address = rd->buffer_get_device_address(r_work.cluster_sum_buffer);
		push_address(commands_address != 0 ? commands_address : sums_address); // Always one that can be read: addresses have no bounds.
		push_address(sums_address);
		push_address(rd->buffer_get_device_address(r_work.batch_buffer));
		push_address(0);
	}
	DEV_ASSERT(pass_data.size() * sizeof(uint32_t) == r_work.passes.size() * COMPUTE_RASTER_PASS_BYTES);
	rd->buffer_update(r_work.pass_buffer, 0, pass_data.size() * sizeof(uint32_t), pass_data.ptr());
}

// p_command_offset: added to the commands of what is not drawn by clusters (the prepass's second phase has its own).
void RenderForwardClustered::_compute_raster_dispatch(ComputeRaster::Work &r_work, uint32_t p_command_offset) {
	ComputeRaster &cr = compute_raster;
	RD *rd = RD::get_singleton();
	UniformSetCacheRD *cache = UniformSetCacheRD::get_singleton();
	rd->buffer_clear(r_work.depth_buffer, 0, uint32_t(r_work.depth_bytes));
	for (uint32_t p = 0; p < r_work.passes.size(); p++) {
		const uint32_t big_header[8] = { 0, 1, 0, 0, r_work.big_triangles, 0, 0, 0 };
		rd->buffer_update(r_work.big_buffers[p], 0, sizeof(big_header), big_header);
	}
	const RID cluster_commands = mm_cull.cluster_command_buffer.is_valid() ? mm_cull.cluster_command_buffer : r_work.draw_buffer;
	const RID cluster_counts = mm_cull.cluster_count_buffer.is_valid() ? mm_cull.cluster_count_buffer : r_work.draw_buffer;
	RD::ComputeListID list = rd->compute_list_begin();
	{
		RD::Uniform u_commands(RD::UNIFORM_TYPE_STORAGE_BUFFER, 0, mm_cull.command_buffer);
		RD::Uniform u_draws(RD::UNIFORM_TYPE_STORAGE_BUFFER, 1, r_work.draw_buffer);
		RD::Uniform u_counts(RD::UNIFORM_TYPE_STORAGE_BUFFER, 2, r_work.count_buffer);
		RD::Uniform u_blocks(RD::UNIFORM_TYPE_STORAGE_BUFFER, 3, r_work.block_buffer);
		RD::Uniform u_cluster_commands(RD::UNIFORM_TYPE_STORAGE_BUFFER, 4, cluster_commands);
		RD::Uniform u_cluster_counts(RD::UNIFORM_TYPE_STORAGE_BUFFER, 5, cluster_counts);
		RD::Uniform u_cluster_sums(RD::UNIFORM_TYPE_STORAGE_BUFFER, 6, r_work.cluster_sum_buffer);
		const uint32_t push[4] = { r_work.block_count, p_command_offset, 0, 0 };
		rd->compute_list_bind_compute_pipeline(list, cr.args_pipelines[0]);
		rd->compute_list_bind_uniform_set(list, cache->get_cache(cr.args_shader.version_get_shader(cr.args_version, 0), 0, u_commands, u_draws, u_counts, u_blocks, u_cluster_commands, u_cluster_counts, u_cluster_sums), 0);
		for (const ComputeRaster::Draw &draw : r_work.draws) {
			if (draw.clusters > 0) {
				rd->compute_list_add_buffer_usage(list, draw.meshlet_buffer, false); // Its table of clusters.
			}
		}
		rd->compute_list_set_push_constant(list, push, sizeof(push));
		rd->compute_list_dispatch(list, r_work.block_count, 1, 1);
	}
	rd->compute_list_add_barrier(list);
	RD::Uniform u_batches(RD::UNIFORM_TYPE_STORAGE_BUFFER, 0, r_work.batch_buffer);
	const uint32_t batches_push[4] = { uint32_t(r_work.batches.size()), 0, 0, 0 };
	{
		RD::Uniform u_blocks(RD::UNIFORM_TYPE_STORAGE_BUFFER, 1, r_work.block_buffer);
		RD::Uniform u_args(RD::UNIFORM_TYPE_STORAGE_BUFFER, 2, r_work.args_buffer);
		rd->compute_list_bind_compute_pipeline(list, cr.args_pipelines[1]);
		rd->compute_list_bind_uniform_set(list, cache->get_cache(cr.args_shader.version_get_shader(cr.args_version, 1), 0, u_batches, u_blocks, u_args), 0);
		rd->compute_list_set_push_constant(list, batches_push, sizeof(batches_push));
		rd->compute_list_dispatch_threads(list, r_work.batches.size(), 1, 1);
	}
	if (&r_work == &cr.camera) {
		rd->compute_list_add_barrier(list);
		rd->compute_list_bind_compute_pipeline(list, cr.args_pipelines[2]);
		rd->compute_list_bind_uniform_set(list, cache->get_cache(cr.args_shader.version_get_shader(cr.args_version, 2), 0, u_batches), 0);
		rd->compute_list_set_push_constant(list, batches_push, sizeof(batches_push));
		rd->compute_list_dispatch(list, 1, 1, 1);
	}
	rd->compute_list_end();

	// Every pass in one list, without barriers between them: each has its own part of the depth buffer, and atomics order
	// the draws.
	list = rd->compute_list_begin();
	for (RID buffer : { r_work.pass_buffer, r_work.call_buffer, r_work.count_buffer, r_work.block_buffer, r_work.batch_buffer, r_work.cluster_sum_buffer, cluster_commands }) {
		rd->compute_list_add_buffer_usage(list, buffer, false);
	}
	const uint64_t pass_address = rd->buffer_get_device_address(r_work.pass_buffer);
	const uint64_t call_address = rd->buffer_get_device_address(r_work.call_buffer);
	const uint64_t count_address = rd->buffer_get_device_address(r_work.count_buffer);
	const uint64_t block_address = rd->buffer_get_device_address(r_work.block_buffer);
	rd->compute_list_add_buffer_usage(list, r_work.depth_buffer, true);
	const RID base_set = render_base_uniform_set_depth.is_valid() ? render_base_uniform_set_depth : render_base_uniform_set;
	for (uint32_t p = 0; p < r_work.passes.size(); p++) {
		const ComputeRaster::Pass &pass = r_work.passes[p];
		rd->compute_list_add_buffer_usage(list, r_work.big_buffers[p], true);
		const uint64_t address = pass_address + p * COMPUTE_RASTER_PASS_BYTES;
		for (uint32_t b = pass.batch_from; b < pass.batch_from + pass.batch_count; b++) {
			const ComputeRaster::Batch &batch = r_work.batches[b];
			if (b == pass.batch_from || batch.pipeline != r_work.batches[b - 1].pipeline) {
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
				const ComputeRaster::Draw &draw = r_work.draws[d];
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
			push[11] = b;
			rd->compute_list_set_push_constant(list, push, sizeof(push));
			rd->compute_list_dispatch_indirect(list, r_work.args_buffer, b * 3 * sizeof(uint32_t));
		}
	}
	rd->compute_list_end();
}

// In the pass's draw list, after its hardware draws. p_visibility: with the IDs.
void RenderForwardClustered::_compute_raster_emit(RD::DrawListID p_draw_list, RD::FramebufferFormatID p_framebuffer_format, const ComputeRaster::Work &p_work, uint32_t p_pass, bool p_visibility) {
	ComputeRaster &cr = compute_raster;
	RD *rd = RD::get_singleton();
	const ComputeRaster::Pass &pass = p_work.passes[p_pass];
	const RID big_buffer = p_work.big_buffers[p_pass];
	struct {
		int32_t origin[2];
		int32_t size[2];
		uint32_t view_records;
		uint32_t depth_offset;
		uint32_t batches;
		uint32_t thin_casters;
	} push = { { pass.rect.position.x, pass.rect.position.y }, { pass.rect.size.x, pass.rect.size.y }, pass.views_buffer.is_valid() ? 1u : 0u, pass.depth_offset, uint32_t(p_work.batches.size()), 0 };
	// With thin casters (ScreenSpaceShadows::mark_thin_caster()) twice: the other surfaces' pixels, then theirs with the mark.
	for (int draw = 0; draw < (p_visibility && p_work.thin_casters ? 4 : 2); draw++) {
		const int big = draw & 1;
		const bool thin = draw >= 2;
		push.thin_casters = p_visibility && p_work.thin_casters ? (thin ? 2 : 1) : 0;
		const int mode = big + (p_visibility ? 2 : 0);
		const RID shader = cr.emit_shader.version_get_shader(cr.emit_version, mode);
		HashMap<RD::FramebufferFormatID, RID> &pipelines = cr.emit_pipelines[mode + (thin ? 2 : 0)];
		RID *pipeline = pipelines.getptr(p_framebuffer_format);
		if (!pipeline) {
			RD::PipelineRasterizationState raster_state;
			raster_state.full_rate_shading = p_visibility; // Berlenga: adaptive VRS. One visibility ID per pixel.
			raster_state.cull_mode = RD::POLYGON_CULL_DISABLED;
			RD::PipelineDepthStencilState depth_state;
			depth_state.enable_depth_test = true;
			depth_state.enable_depth_write = true;
			depth_state.depth_compare_operator = RD::COMPARE_OP_GREATER_OR_EQUAL;
			if (p_visibility) {
				RendererRD::ScreenSpaceShadows::mark_thin_caster(p_framebuffer_format, thin, depth_state);
			}
			pipelines[p_framebuffer_format] = rd->render_pipeline_create(shader, p_framebuffer_format, RD::INVALID_ID, RD::RENDER_PRIMITIVE_TRIANGLES, raster_state, RD::PipelineMultisampleState(), depth_state, p_visibility ? RD::PipelineColorBlendState::create_disabled(1) : RD::PipelineColorBlendState());
			pipeline = pipelines.getptr(p_framebuffer_format);
		}
		rd->draw_list_bind_render_pipeline(p_draw_list, *pipeline);
		thread_local LocalVector<RD::Uniform> uniforms;
		uniforms.clear();
		uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 0, big ? big_buffer : p_work.depth_buffer));
		if (big) {
			// Any buffer as large as its header where the pass has no views: view_records says not to read it.
			uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 1, pass.views_buffer.is_valid() ? pass.views_buffer : big_buffer));
		}
		if (p_visibility) {
			// compute_raster_visibility_inc.glsl
			const RID cluster_commands = mm_cull.cluster_command_buffer.is_valid() ? mm_cull.cluster_command_buffer : p_work.draw_buffer;
			uint32_t binding = 2;
			for (const RID &buffer : { p_work.batch_buffer, p_work.block_buffer, p_work.count_buffer, p_work.call_buffer, p_work.cluster_sum_buffer, cluster_commands, _mm_cull_list_buffer() }) {
				uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, binding++, buffer));
			}
		}
		rd->draw_list_bind_uniform_set(p_draw_list, UniformSetCacheRD::get_singleton()->get_cache_vec(shader, 0, uniforms), 0);
		rd->draw_list_set_push_constant(p_draw_list, &push, sizeof(push));
		if (big) {
			rd->draw_list_draw_indirect(p_draw_list, false, big_buffer, 0, 1, 0);
		} else {
			rd->draw_list_draw(p_draw_list, false, 1, 3);
		}
	}
}

void RenderForwardClustered::_compute_raster_free() {
	ComputeRaster &cr = compute_raster;
	RD *rd = RD::get_singleton();
	for (ComputeRaster::Work *work : { &cr.shadows, &cr.camera }) {
		for (const RID &buffer : { work->draw_buffer, work->call_buffer, work->count_buffer, work->block_buffer, work->batch_buffer, work->args_buffer, work->cluster_sum_buffer, work->pass_buffer, work->depth_buffer }) {
			if (buffer.is_valid()) {
				rd->free_rid(buffer);
			}
		}
		for (const RID &buffer : work->big_buffers) {
			rd->free_rid(buffer);
		}
		work->big_buffers.clear();
	}
	if (cr.args_version.is_valid()) {
		cr.args_shader.version_free(cr.args_version); // Frees its pipelines.
	}
	if (cr.emit_version.is_valid()) {
		cr.emit_shader.version_free(cr.emit_version);
	}
}
