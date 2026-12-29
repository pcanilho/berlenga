/**************************************************************************/
/*  render_forward_mobile_multimesh_cull.cpp                              */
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

#include "render_forward_mobile.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/object/callable_mp.h"
#include "core/os/os.h"
#include "servers/rendering/renderer_rd/storage_rd/mesh_storage.h"
#include "servers/rendering/renderer_rd/storage_rd/texture_storage.h"
#include "servers/rendering/renderer_rd/uniform_set_cache_rd.h"
#include "servers/rendering/rendering_perf_features.h"

// MultiMesh culling, LOD and range fades per record on the Mobile renderer (docs/ideas/mobile-multimesh-culling.md):
// Forward+'s cull (docs/ideas/gpu-driven-plants.md, steps 2a, 3b and 4) in the same shader, its two-phase occlusion in
// render_forward_mobile_occlusion.cpp, without the passes Mobile does not have (clusters of MultiMeshes, multi-view jobs, the visible-record filter). Heavy lone
// meshes are drawn by clusters: docs/ideas/mobile-cluster-culling.md, ClusterCompactRD.
// Haar and Aaltonen, "GPU-Driven Rendering Pipelines" (SIGGRAPH 2015); Wihlidal, "Optimizing the Graphics Pipeline
// with Compute" (GDC 2016).

using namespace RendererSceneRenderImplementation;

bool RenderForwardMobile::_mm_cull_enabled() const {
	return mm_cull.pipeline_cull.is_valid() && GLOBAL_GET_CACHED(bool, "rendering/gpu_driven/multimesh_culling_mobile");
}

void RenderForwardMobile::_mm_cull_init() {
	MultiMeshCull &c = mm_cull;
	RD *rd = RD::get_singleton();
	Vector<uint8_t> zero;
	zero.resize_initialized(80);
	c.no_list_buffer = rd->storage_buffer_create(64, zero.slice(0, 64));
	// Phones with Vulkan 1.0 drivers (Adreno 5xx, Mali-T8xx) allow 4 storage buffers a stage: there every record is
	// drawn, as with the setting off.
	const uint64_t storage_buffers = rd->limit_get(RD::LIMIT_MAX_STORAGE_BUFFERS_PER_SHADER_STAGE);
	if (storage_buffers < MM_CULL_STORAGE_BUFFERS) {
		print_verbose(vformat("MultiMesh culling is off: it needs %d storage buffers per shader stage, this GPU allows %d.", MM_CULL_STORAGE_BUFFERS, storage_buffers));
		return;
	}
	Vector<String> modes;
	modes.push_back("\n#define MODE_CULL\n");
	modes.push_back("\n#define MODE_FILL\n");
	modes.push_back("\n#define MODE_ORDER\n"); // Blended MultiMeshes' lists back in record order.
	c.shader.initialize(modes, "\n#define MM_CULL_BASIC\n"); // Set 0 holds only the buffers bound below.
	c.shader_version = c.shader.version_create();
	c.pipeline_cull = rd->compute_pipeline_create(c.shader.version_get_shader(c.shader_version, 0));
	c.pipeline_fill = rd->compute_pipeline_create(c.shader.version_get_shader(c.shader_version, 1));
	c.pipeline_order = rd->compute_pipeline_create(c.shader.version_get_shader(c.shader_version, 2));
	c.first_instance = rd->has_feature(RD::SUPPORTS_DRAW_INDIRECT_FIRST_INSTANCE);

	c.receiver_buffer = rd->storage_buffer_create(sizeof(MultiMeshCull::ReceiverMask) * MultiMeshCull::RECEIVER_MASK_MAX);
	rd->set_resource_name(c.receiver_buffer, "MM cull shadow receivers");

	// Set 2 (_mm_cull_dispatch()) where nothing is tested against a depth pyramid: the UBO's footprint 0.
	c.occlusion_buffer = rd->uniform_buffer_create(80, zero);

	c.occlusion_test_buffer = rd->uniform_buffer_create(80, zero);
	const bool parts_supported = rd->has_feature(RD::SUPPORTS_BUFFER_DEVICE_ADDRESS) && c.first_instance;
	// An editor whose GPU can't run them (MoltenVK on Intel Macs) still bakes them for the exported game's.
	if (parts_supported || Engine::get_singleton()->is_editor_hint()) {
		Vector<String> part_modes;
		part_modes.push_back("\n#define MODE_PART_SETUP\n");
		part_modes.push_back("\n#define MODE_PART_ARGS\n");
		part_modes.push_back("\n#define MODE_PART_CULL\n");
		part_modes.push_back("\n#define MODE_FILL\n");
		c.parts_shader.initialize(part_modes, "\n#define MM_CULL_BASIC\n#define MM_CULL_MOBILE_PARTS\n");
		c.parts_shader_version = c.parts_shader.version_create();
		RID *pipelines[4] = { &c.pipeline_part_setup, &c.pipeline_part_args, &c.pipeline_part_cull, &c.pipeline_part_fill };
		for (int i = 0; i < 4 && parts_supported; i++) {
			*pipelines[i] = rd->compute_pipeline_create(c.parts_shader.version_get_shader(c.parts_shader_version, i));
		}
	}
	Vector<String> pyramid_modes;
	pyramid_modes.push_back("\n#define MODE_FROM_DEPTH\n");
	pyramid_modes.push_back("\n#define MODE_FROM_LEVEL\n");
	c.pyramid_shader.initialize(pyramid_modes);
	c.pyramid_shader_version = c.pyramid_shader.version_create();
	c.pipeline_pyramid_from_depth = rd->compute_pipeline_create(c.pyramid_shader.version_get_shader(c.pyramid_shader_version, 0));
	c.pipeline_pyramid_from_level = rd->compute_pipeline_create(c.pyramid_shader.version_get_shader(c.pyramid_shader_version, 1));
}

void RenderForwardMobile::_mm_cull_free() {
	MultiMeshCull &c = mm_cull;
	RD *rd = RD::get_singleton();
	const RID owned[] = { c.job_buffer, c.list_buffer, c.counter_buffer, c.command_buffer, c.command_counter_buffer, c.receiver_buffer, c.occlusion_buffer, c.occlusion_test_buffer, c.no_list_buffer, c.part_job_buffer, c.part_range_buffer };
	for (const RID &r : owned) {
		if (r.is_valid()) {
			rd->free_rid(r);
		}
	}
	if (c.shader_version.is_valid()) {
		c.shader.version_free(c.shader_version); // Frees its pipelines and the sets made from it.
	}
	if (c.parts_shader_version.is_valid()) {
		c.parts_shader.version_free(c.parts_shader_version);
	}
	if (c.pyramid_shader_version.is_valid()) {
		c.pyramid_shader.version_free(c.pyramid_shader_version);
	}
}

// Grows a buffer's capacity to what the last render needed, with room (buffers never shrink).
static bool _mm_grow(uint32_t p_needed, uint32_t p_floor, uint32_t &r_capacity) {
	if (p_needed <= r_capacity && r_capacity > 0) {
		return false;
	}
	r_capacity = MAX(p_floor, uint32_t(MIN(uint64_t(p_needed) * 5 / 4 + 1, uint64_t(UINT32_MAX / 8))));
	return true;
}

void RenderForwardMobile::_mm_cull_begin() {
	MultiMeshCull &c = mm_cull;
	c.view_valid = false;
	// BERLENGA_MM_CULL_STATS=1: what the last render's jobs kept (reads the counters back, so it stalls: benches only),
	// as Forward+ prints it.
	static const bool stats = OS::get_singleton()->get_environment("BERLENGA_MM_CULL_STATS") == "1";
	if (stats && c.jobs_dispatched > 0) {
		const Vector<uint8_t> counts = RD::get_singleton()->buffer_get_data(c.counter_buffer, 0, c.jobs_dispatched * MM_CULL_MAX_BANDS * sizeof(uint32_t));
		const uint32_t *kept = reinterpret_cast<const uint32_t *>(counts.ptr());
		uint64_t total = 0;
		uint64_t drawn = 0;
		uint64_t per_band[MM_CULL_MAX_BANDS] = {};
		for (uint32_t i = 0; i < c.jobs_dispatched; i++) {
			total += c.jobs[i].count;
			for (uint32_t b = 0; b < MM_CULL_MAX_BANDS; b++) {
				drawn += kept[c.jobs[i].counter + b];
				per_band[b] += kept[c.jobs[i].counter + b];
			}
		}
		String bands;
		for (uint32_t b = 0; b < MM_CULL_MAX_BANDS; b++) {
			bands += (b ? "," : "") + itos(per_band[b]);
		}
		uint64_t triangles[2] = {}; // the camera's, the shadow views'
		LocalVector<uint64_t> view_triangles;
		view_triangles.resize_initialized(c.stat_views.size() + 1);
		for (uint32_t i = 0; i < c.commands_dispatched; i++) {
			const uint64_t count = uint64_t(c.commands[i * 5] / 3) * kept[c.command_counters[i]] * c.command_parts[i];
			triangles[c.command_shadow[i] ? 1 : 0] += count;
			view_triangles[c.command_shadow[i]] += count;
		}
		String views;
		for (uint32_t v = 0; v < c.stat_views.size(); v++) {
			views += vformat("%s%s%s:%d", v ? "," : "", c.stat_views[v].x > 0.0 ? vformat("%.0fm", c.stat_views[v].x) : String("lamp"), c.stat_views[v].y > 0.0 ? "/kept" : "", view_triangles[v + 1]);
		}
		print_line(vformat("MM_CULL mobile jobs=%d commands=%d instances=%d drawn=%d bands=%s camera_triangles=%d shadow_triangles=%d shadow_views=%s", c.jobs_dispatched, c.commands_dispatched, total, drawn, bands, triangles[0], triangles[1], views));
		uint64_t hidden_part_triangles = 0;
		if (c.two_phase_ran) {
			const uint32_t part = c.job_capacity * MM_CULL_MAX_BANDS;
			const Vector<uint8_t> all = RD::get_singleton()->buffer_get_data(c.counter_buffer);
			const uint32_t *counters = reinterpret_cast<const uint32_t *>(all.ptr());
			uint64_t records[4] = {}; // the camera's: kept, by phase one, hidden, rejected by phase one
			for (uint32_t i = 0; i < c.camera_jobs * MM_CULL_MAX_BANDS; i++) {
				for (uint32_t p = 0; p < 4; p++) {
					records[p] += counters[p * part + i];
				}
			}
			uint32_t taking_part = 0;
			for (uint32_t i = 0; i < c.camera_jobs; i++) {
				taking_part += c.jobs[i].reject_offset != 0xFFFFFFFF;
			}
			uint64_t hidden_triangles = 0;
			uint64_t phase_two_triangles = 0;
			LocalVector<uint32_t> surfaces; // that share a counter: each counted the same hidden parts
			surfaces.resize_initialized(c.camera_jobs * MM_CULL_MAX_BANDS);
			for (uint32_t i = 0; i < c.camera_commands; i++) {
				surfaces[c.command_counters[i]]++;
			}
			for (uint32_t i = 0; i < c.camera_commands; i++) {
				const uint32_t k = c.command_counters[i];
				const uint64_t each = uint64_t(c.commands[i * 5] / 3) * c.command_parts[i];
				hidden_triangles += each * counters[MM_CULL_HIDDEN_PART * part + k];
				hidden_part_triangles += uint64_t(c.commands[i * 5] / 3) * counters[MM_CULL_HIDDEN_PARTS_PART * part + k] / surfaces[k];
				phase_two_triangles += each * (counters[k] - counters[part + k]);
			}
			print_line(vformat("OCCLUSION mobile tested=%d jobs=%d of %d phase_one=%d rejected=%d phase_two=%d hidden=%d phase_two_triangles=%d hidden_triangles=%d", int(c.two_phase_tested), taking_part, c.camera_jobs, records[1], records[3], records[0] - records[1], records[2], phase_two_triangles, hidden_triangles));
		} else {
			print_line("OCCLUSION mobile off");
		}
		if (!c.part_jobs.is_empty()) {
			// Tested, kept and past the lists' room, in both phases if there are two, and what the camera's draws come to with them.
			const Vector<uint8_t> range_bytes = RD::get_singleton()->buffer_get_data(c.part_range_buffer);
			const uint32_t *header = reinterpret_cast<const uint32_t *>(range_bytes.ptr());
			const uint32_t *ranges = header + MULTIMESH_CULL_PART_HEADER_UINTS;
			uint64_t whole[2] = {}; // the camera's, the shadow views'
			uint64_t listed[2] = {};
			for (uint32_t i = 0; i < c.commands_dispatched; i++) {
				const uint32_t shadow = c.command_shadow[i] ? 1 : 0;
				const uint32_t k = c.command_counters[i];
				if ((c.jobs[k / MM_CULL_MAX_BANDS].assembly[3] >> 8) == 0) {
					continue;
				}
				whole[shadow] += uint64_t(c.commands[i * 5] / 3) * c.command_parts[i] * kept[k];
				for (uint32_t p = 0; p < (c.two_phase_ran && !shadow ? 2 : 1); p++) {
					const uint32_t *r = ranges + (p * c.command_capacity + i) * MULTIMESH_CULL_PART_RANGE_UINTS;
					listed[shadow] += uint64_t(c.commands[i * 5] / 3) * (r[0] == 0xFFFFFFFF ? r[1] : r[4]);
				}
			}
			print_line(vformat("OCCLUSION mobile parts jobs=%d tested=%d kept=%d uncut=%d groups=%d of %d triangles=%d of %d hidden_triangles=%d shadow_triangles=%d of %d", c.part_jobs.size(), header[9], header[10], header[11], header[3], c.part_group_capacity + c.shadow_part_group_capacity, listed[0], whole[0], hidden_part_triangles, listed[1], whole[1]));
		}
	}
	if (c.perf_counted) {
		multimesh_cull_jobs_perf_features(c.jobs.ptr(), c.jobs_dispatched, c.counter_buffer, MM_CULL_MAX_BANDS, c.uncut_draws, c.empty_draws);
	}
	c.perf_counted = perf_render_counted();
	c.jobs.clear();
	c.jobs_dispatched = 0;
	c.commands_dispatched = 0;
	c.uncut_draws = 0;
	c.empty_draws = 0;
	c.two_phase = false;
	c.two_phase_ran = false;
	c.two_phase_tested = false;
	c.occlusion_data = nullptr;
	c.camera_jobs = 0;
	c.camera_commands = 0;
	if (!_mm_cull_enabled()) {
		return;
	}
	RD *rd = RD::get_singleton();
	bool remade = false;
	// Room from the start for a planted scene (half a megabyte): what does not fit is drawn uncut, whole forests of it.
	if (_mm_grow(c.job_needed, 1024, c.job_capacity)) {
		if (c.job_buffer.is_valid()) {
			rd->free_rid(c.job_buffer);
			rd->free_rid(c.counter_buffer);
		}
		c.job_buffer = rd->storage_buffer_create(c.job_capacity * sizeof(MultiMeshCullJobRD));
		rd->set_resource_name(c.job_buffer, "MM cull jobs");
		c.counter_buffer = rd->storage_buffer_create(c.job_capacity * MM_CULL_MAX_BANDS * MM_CULL_COUNTER_PARTS * sizeof(uint32_t));
		rd->set_resource_name(c.counter_buffer, "MM cull counters");
		remade = true;
	}
	// The parts' lists follow the records', so the vertex stage reads both from one binding.
	const uint32_t part_groups = uint32_t(MIN(c.part_groups_needed, uint64_t(MULTIMESH_CULL_PART_GROUPS_MAX)));
	const bool parts_grew = part_groups > c.part_group_capacity;
	if (parts_grew) {
		c.part_group_capacity = MIN(part_groups + part_groups / 4, MULTIMESH_CULL_PART_GROUPS_MAX);
	}
	const bool shadow_parts_grew = c.shadow_part_groups_wanted > c.shadow_part_group_capacity && c.shadow_part_group_capacity < MULTIMESH_CULL_SHADOW_PART_GROUPS_MAX;
	if (shadow_parts_grew) {
		c.shadow_part_group_capacity = MIN(c.shadow_part_groups_wanted + c.shadow_part_groups_wanted / 4, MULTIMESH_CULL_SHADOW_PART_GROUPS_MAX);
	}
	const uint32_t all_part_groups = c.part_group_capacity + c.shadow_part_group_capacity;
	if (_mm_grow(c.list_needed, 1 << 16, c.list_capacity) || parts_grew || shadow_parts_grew) {
		if (c.list_buffer.is_valid()) {
			rd->free_rid(c.list_buffer);
		}
		c.list_buffer = rd->storage_buffer_create((c.list_capacity + all_part_groups * MULTIMESH_CULL_PART_GROUP_UINTS) * sizeof(uint32_t));
		rd->set_resource_name(c.list_buffer, "MM cull record lists");
		remade = true;
	}
	if (_mm_grow(c.command_needed, 4096, c.command_capacity)) {
		c.command_capacity = MIN(c.command_capacity, MM_CULL_MAX_COMMANDS);
		if (c.command_buffer.is_valid()) {
			rd->free_rid(c.command_buffer);
			rd->free_rid(c.command_counter_buffer);
		}
		// Twice: phase two's copies of the commands follow them.
		c.command_buffer = rd->storage_buffer_create(c.command_capacity * 2 * 5 * sizeof(uint32_t), Vector<uint8_t>(), RD::STORAGE_BUFFER_USAGE_DISPATCH_INDIRECT);
		rd->set_resource_name(c.command_buffer, "MM cull commands");
		c.command_counter_buffer = rd->storage_buffer_create(c.command_capacity * sizeof(uint32_t));
		rd->set_resource_name(c.command_counter_buffer, "MM cull command counters");
		remade = true;
	}
	if (remade || c.frame_set.is_null() || !rd->uniform_set_is_valid(c.frame_set)) {
		Vector<RD::Uniform> uniforms;
		const RID own[5] = { c.job_buffer, c.list_buffer, c.counter_buffer, c.command_buffer, c.command_counter_buffer };
		for (int i = 0; i < 5; i++) {
			RD::Uniform u;
			u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
			u.binding = i;
			u.append_id(own[i]);
			uniforms.push_back(u);
		}
		uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 8, c.receiver_buffer));
		c.frame_set = rd->uniform_set_create(uniforms, c.shader.version_get_shader(c.shader_version, 0), 0);
	}
	_mm_parts_begin(remade);
	c.job_needed = 0;
	c.list_needed = 0;
	c.command_needed = 0;
	c.job_spill = 0;
	c.list_spill = 0;
	c.command_spill = 0;
	c.job_multimesh.clear();
	c.job_occlusion_key.clear();
	c.commands.clear();
	c.command_counters.clear();
	c.command_shadow.clear();
	c.stat_views.clear();
	c.command_parts.clear();
	c.job_of.clear();
	c.list_used = 0;
}

void RenderForwardMobile::_mm_cull_set_view(const Projection &p_projection, const Transform3D &p_transform, bool p_shadow, const RenderSceneDataRD *p_scene_data) {
	MultiMeshCull &c = mm_cull;
	c.view_valid = false;
	if (c.job_buffer.is_null() || !_mm_cull_enabled()) {
		return;
	}
	const Vector<Plane> planes = p_projection.get_projection_planes(p_transform);
	ERR_FAIL_COND(planes.size() != 6);
	c.view_plane_count = 0;
	for (int i = 0; i < 6; i++) {
		// A shadow keeps what lies between the light and its near plane: those casters still shade the view.
		if (p_shadow && i == Projection::PLANE_NEAR) {
			continue;
		}
		c.view_planes[c.view_plane_count++] = planes[i];
	}
	// The LOD test _fill_render_list() runs per instance (distance from the main camera to the box, times the
	// multiplier), run per record. Off when LODs are off or the view is orthographic: every record takes the
	// instance's LOD. A cascade's texel floor too (shadow_lod_floor, set only with cached shadows,
	// docs/ideas/mobile-shadow-caching.md), as _fill_render_list() takes it.
	c.view_eye = p_scene_data ? p_scene_data->main_cam_transform.origin : p_transform.origin;
	// A cached shadow layer, as in Forward+ (_mm_cull_view()): the ranges go by the held eye the casters' page
	// signatures count (RendererSceneCull::_shadow_record_signature()), not by the camera of the frame that drew it. A
	// lamp's kept layer does the same (_lamp_record_signature()); its moving casters, drawn again each frame, go by the
	// camera.
	const bool orthogonal = p_projection.is_orthogonal();
	c.view_camera_free = p_shadow && p_scene_data && (orthogonal ? p_scene_data->lod_distance_multiplier == 0.0f : !c.lamp_moving_casters);
	if (c.view_camera_free) {
		c.view_eye = c.shadow_record_eye; // A cascade's LODs go by the floor alone, wherever it is.
	}
	c.view_lod_threshold = 0.0f;
	if (GLOBAL_GET_CACHED(bool, "rendering/gpu_driven/multimesh_lod") && p_scene_data && !p_scene_data->cam_orthogonal && p_scene_data->screen_mesh_lod_threshold > 0.0f) {
		c.view_lod_multiplier = p_scene_data->lod_distance_multiplier;
		c.view_lod_threshold = p_scene_data->screen_mesh_lod_threshold;
	}
	c.view_lod_floor = (p_scene_data && c.view_lod_threshold > 0.0f) ? p_scene_data->shadow_lod_floor : 0.0f;
	c.view_shadow = p_shadow;
	// Shadow-only LOD levels as _fill_render_list() picks them (mesh_surface_get_lod()'s shadow pass).
	static const bool shadow_levels = GLOBAL_GET("rendering/mesh_lod/lod_change/shadow_only_meshes");
	c.view_shadow_lod = p_shadow && shadow_levels;
	// Shadow thinning (Job.shadow_thin.z): the cascade's texel, as SHADOW_TEXEL gives the blade material.
	c.view_shadow_texel = (p_shadow && p_scene_data) ? p_scene_data->shadow_texel : 0.0f;
	c.view_id++;
	c.view_valid = true;
	if (p_shadow) {
		c.stat_views.push_back(Vector2(orthogonal ? 2.0 / p_projection.columns[0][0] : 0.0, c.view_camera_free ? 1.0 : 0.0));
	}
}

bool RenderForwardMobile::shadow_receiver_masks_used(const Ref<RenderSceneBuffers> &p_render_buffers) const {
	return _mm_cull_enabled() && GLOBAL_GET_CACHED(bool, "rendering/gpu_driven/shadow_receiver_mask");
}

// The sun cascades' receiver grids for this frame's shadow views: a record whose shadow lands on nothing the camera sees
// is not drawn (Bittner et al. 2011). Forward+ marks its grids from the depth prepass (_mm_receiver_masks_build()); here the
// culling marks them from the boxes of what it kept (RendererSceneCull::_cull_hidden_shadow_casters()).
void RenderForwardMobile::_mm_receiver_masks_upload(const RenderDataRD *p_render_data) {
	MultiMeshCull &c = mm_cull;
	c.receiver_mask_owner.clear();
	if (c.receiver_buffer.is_null()) {
		return;
	}
	RendererRD::LightStorage *light_storage = RendererRD::LightStorage::get_singleton();
	for (const int &index : p_render_data->directional_shadows) {
		const RenderShadowData &rsd = p_render_data->render_shadows[index];
		if (!rsd.receiver_masked || rsd.receiver_grid == nullptr || c.receiver_mask_owner.size() == MultiMeshCull::RECEIVER_MASK_MAX) {
			continue;
		}
		const Projection projection = light_storage->light_instance_get_shadow_camera(rsd.light, rsd.pass);
		MultiMeshCull::ReceiverMask mask;
		RendererRD::MaterialStorage::store_transform_transposed_3x4(light_storage->light_instance_get_shadow_transform(rsd.light, rsd.pass).affine_inverse(), mask.to_light);
		mask.extent[0] = 1.0 / projection.columns[0][0];
		mask.extent[1] = 1.0 / projection.columns[1][1];
		mask.extent[2] = 0.0f; // (The receivers are grown already.)
		mask.extent[3] = 0.0f;
		memcpy(mask.grid, rsd.receiver_grid, sizeof(mask.grid));
		RD::get_singleton()->buffer_update(c.receiver_buffer, c.receiver_mask_owner.size() * sizeof(mask), sizeof(mask), &mask);
		c.receiver_mask_owner.push_back(&rsd);
	}
}

uint32_t RenderForwardMobile::_mm_receiver_mask_of(const RenderShadowData *p_shadow_data) const {
	const int64_t mask = p_shadow_data ? mm_cull.receiver_mask_owner.find(p_shadow_data) : -1;
	return mask < 0 ? 0xFFFFFFFF : uint32_t(mask);
}

bool RenderForwardMobile::_mm_cull_record_ranges(const GeometryInstanceForwardMobile *p_instance) const {
	return mm_cull.record_ranges && (p_instance->fade_near || p_instance->fade_far) && (p_instance->base_flags & INSTANCE_DATA_FLAG_MULTIMESH) && !(p_instance->base_flags & (INSTANCE_DATA_FLAG_PARTICLES | INSTANCE_DATA_FLAG_MULTIMESH_INDIRECT)) && p_instance->mesh_instance.is_null() && p_instance->instance_count >= MM_CULL_MIN_INSTANCES;
}

// The LOD a culled draw's band b draws: band 0 the instance's own, then the levels its job chose (_mm_cull_element()).
uint32_t RenderForwardMobile::_mm_band_lod(uint32_t p_lod_index, uint32_t p_levels, uint32_t p_band) {
	return multimesh_band_lod(p_lod_index, p_levels, p_band);
}

// A job and its indirect draws cost about the same whatever they draw: many records are worth one, or a few with many
// triangles (trees and their instanced shoots), as in Forward+.
bool RenderForwardMobile::_mm_cull_worth_job(const GeometryInstanceForwardMobile *p_instance, uint32_t p_index_count) const {
	if (p_instance->instance_count >= MM_CULL_MIN_INSTANCES) {
		return true;
	}
	const uint64_t triangles = uint64_t(p_index_count / 3) * p_instance->instance_count * MAX(p_instance->get_part_count(), 1u);
	return triangles >= uint64_t(MAX(GLOBAL_GET_CACHED(int, "rendering/gpu_driven/multimesh_culling_min_triangles"), 1));
}

// The surface whose levels a culled draw's commands count: a shadow view has its own.
void *RenderForwardMobile::_mm_cull_drawn_surface(const GeometryInstanceSurfaceDataCache *p_surface) const {
	return mm_cull.view_shadow && p_surface->surface_shadow ? p_surface->surface_shadow : p_surface->surface;
}

// Whether the surface's commands name their levels in its joined index array.
bool RenderForwardMobile::_mm_cull_joins_levels(const GeometryInstanceSurfaceDataCache *p_surface) const {
	return RendererRD::MeshStorage::get_singleton()->mesh_surface_has_joined_levels(_mm_cull_drawn_surface(p_surface)) && GLOBAL_GET_CACHED(bool, "rendering/gpu_driven/multimesh_joined_draws");
}

uint32_t RenderForwardMobile::_mm_cull_element(GeometryInstanceSurfaceDataCache *p_surface, uint32_t p_lod_index, uint32_t &r_list_offset, uint32_t &r_bands, uint32_t &r_band_levels, bool &r_joined_levels) {
	MultiMeshCull &c = mm_cull;
	if (!c.view_valid) {
		return 0;
	}
	GeometryInstanceForwardMobile *inst = p_surface->owner;
	if (!(inst->base_flags & INSTANCE_DATA_FLAG_MULTIMESH) || (inst->base_flags & (INSTANCE_DATA_FLAG_PARTICLES | INSTANCE_DATA_FLAG_MULTIMESH_INDIRECT)) || inst->mesh_instance.is_valid()) {
		return 0;
	}
	if (p_surface->shader && p_surface->shader->uses_point_size) {
		return 0;
	}
	// A particle_trails surface of a MultiMesh skins instance bones (animated crowds, rigged plants): the cull layout
	// lists instances, never bones (MeshStorage::multimesh_get_cull_layout()), and the vertex stage reads the instance's
	// consecutive bone records from the entry. Particle systems' trails were left out above.
	if ((p_surface->flags & GeometryInstanceSurfaceDataCache::FLAG_USES_PARTICLE_TRAILS) && inst->trail_steps < 2) {
		return 0;
	}
	const bool ranges = _mm_cull_record_ranges(inst);
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	// A shadow view draws the shadow mesh, with its own LODs (_fill_render_list(), _render_list_template()).
	void *draw_surface = _mm_cull_drawn_surface(p_surface);
	const uint32_t index_count = mesh_storage->mesh_surface_get_index_count(draw_surface, p_lod_index);
	if (index_count == 0) {
		return 0; // Not indexed.
	}
	if (!_mm_cull_worth_job(inst, index_count)) {
		c.uncut_draws++;
		return 0;
	}

	// Per-record LOD (step 3b): _fill_render_list() gave the instance the LOD of its box's nearest point; the records
	// span the LODs up to that of its farthest point. Each record goes to the band of its own distance. A band past
	// the first starts past instance 0 of its indirect draw, which some drivers cannot do (Adreno 5xx).
	uint32_t bands = 1;
	uint32_t band_levels = 0; // The levels of the bands after the first (MultiMeshBandLevels).
	float band_edge[MM_CULL_MAX_BANDS - 1] = {};
	if (c.first_instance && c.view_lod_threshold > 0.0f && mesh_storage->mesh_surface_has_lod(draw_surface)) {
		const AABB &box = inst->transformed_aabb;
		Vector3 far_point;
		for (int a = 0; a < 3; a++) {
			const real_t lo = box.position[a];
			const real_t hi = box.position[a] + box.size[a];
			far_point[a] = Math::abs(c.view_eye[a] - lo) > Math::abs(c.view_eye[a] - hi) ? lo : hi;
		}
		const float scale = inst->lod_model_scale * inst->lod_bias;
		const float drop_scale = _lod_drop_scale(inst);
		const float record_scale = inst->lod_far_record_scale();
		// mesh_surface_get_lod()'s pick at the farthest point. A level with a negative edge length is shadow-only:
		// shadow views take it, camera views skip it, as _fill_render_list() does.
		const float far_distance = MAX(float(c.view_eye.distance_to(far_point)) * c.view_lod_multiplier, c.view_lod_floor);
		const uint32_t lod_count = mesh_storage->mesh_surface_get_lod_count(draw_surface);
		uint32_t far_lod = 0;
		for (uint32_t l = 1; l <= lod_count; l++) {
			const float edge = mesh_storage->mesh_surface_get_lod_edge_length(draw_surface, l);
			if (edge < 0.0f && !c.view_shadow_lod) {
				continue;
			}
			if (mesh_storage->mesh_surface_get_lod_start(draw_surface, l, scale * record_scale, c.view_lod_threshold, drop_scale * record_scale, c.view_lod_multiplier, c.view_lod_floor) > far_distance) {
				break;
			}
			far_lod = l;
		}
		uint32_t band_skip = 0;
		if (!c.view_shadow_lod && p_lod_index == 0) {
			while (band_skip < lod_count && mesh_storage->mesh_surface_get_lod_edge_length(draw_surface, band_skip + 1) < 0.0f) {
				band_skip++;
			}
		}
		far_lod = MIN(far_lod, MultiMeshBandLevels::MAX_LEVEL);
		if (far_lod > p_lod_index + band_skip) {
			MultiMeshBandLevels levels;
			levels.first = p_lod_index;
			levels.last = far_lod;
			levels.triangles[p_lod_index] = mesh_storage->mesh_surface_get_drawn_index_count(draw_surface, p_lod_index, inst->assembly);
			for (uint32_t l = p_lod_index + band_skip + 1; l <= levels.last; l++) {
				levels.usable[l] = true;
				levels.triangles[l] = mesh_storage->mesh_surface_get_drawn_index_count(draw_surface, l, inst->assembly);
			}
			// LOD l is taken when |edge_length| x scale / distance <= threshold.
			// Or where the shader draws none of what the level drops, if that is nearer.
			auto level_start = [&](uint32_t p_level) {
				return mesh_storage->mesh_surface_get_lod_start(draw_surface, p_level, scale, c.view_lod_threshold, drop_scale, c.view_lod_multiplier, c.view_lod_floor);
			};
			levels.add_view(p_lod_index, levels.last, far_distance, level_start);
			band_levels = levels.pick(MM_CULL_MAX_BANDS);
			bands = multimesh_band_count(band_levels);
			for (uint32_t b = 1; b < bands; b++) {
				band_edge[b - 1] = level_start(_mm_band_lod(p_lod_index, band_levels, b));
			}
		}
	}

	// A surface drawn in the blended pass keeps its records' order (Job flag 16, multimesh_cull.glsl MODE_ORDER), in a
	// job of its own (keyed apart by a constant over all 64 bits), as on Forward+.
	const bool ordered = p_surface->flags & GeometryInstanceSurfaceDataCache::FLAG_PASS_ALPHA;
	// Surfaces sorted per LOD keep their own job: their bands start at their own distances.
	const uint64_t key = (uint64_t(uintptr_t(inst)) << 16) ^ uint64_t(c.view_id & 0xFFFF) ^ (bands > 1 ? (uint64_t(p_surface->surface_index + 1) << 56) : 0) ^ (ordered ? uint64_t(0x9E3779B97F4A7C15) : 0);
	uint32_t job_index;
	const uint32_t *found = c.job_of.getptr(key);
	if (found) {
		job_index = *found;
	} else {
		RendererRD::MeshStorage::MultiMeshCullLayout layout;
		if (!mesh_storage->multimesh_get_cull_layout(inst->data->base, layout) || layout.count == 0) {
			return 0;
		}
		const uint32_t count = MIN(layout.count, inst->instance_count);
		if (count >= (1u << 24)) {
			return 0; // The record and its fade share a list entry.
		}
		// A mesh part under the records: each kept record draws every part record, so instance indices run to
		// bands x count x parts (multimesh_cull.glsl's fill, the scene shader's draw_call.assembly).
		const uint32_t parts = inst->get_part_count();
		if (parts && uint64_t(count) * MM_CULL_MAX_BANDS * parts >= (uint64_t(1) << 32)) {
			return 0;
		}
		// Room past the bands' lists for the records phase one leaves to phase two. (Not a blended surface's: phase two
		// appends past phase one's records, out of record order.)
		const uint64_t occlusion_key = (uint64_t(uintptr_t(inst)) << 8) ^ (bands > 1 ? p_surface->surface_index + 1 : 0);
		const bool rejects = c.two_phase && !c.view_shadow && !ordered && _occlusion_takes(occlusion_key, uint64_t(index_count / 3) * count * MAX(parts, 1u));
		const uint64_t entries = uint64_t(count) * (bands + (rejects ? 1 : 0));
		// What did not fit counts too: the next render has room for all of it, not for a quarter more each time.
		c.job_needed = uint32_t(MIN(MAX(uint64_t(c.job_needed), uint64_t(c.jobs.size()) + c.job_spill + 1), uint64_t(UINT32_MAX)));
		c.list_needed = uint32_t(MIN(MAX(uint64_t(c.list_needed), c.list_used + c.list_spill + entries), uint64_t(UINT32_MAX)));
		if (c.jobs.size() + 1 > c.job_capacity || c.list_used + entries > c.list_capacity) {
			c.job_spill++;
			c.list_spill += entries;
			c.command_spill += bands;
			c.command_needed = uint32_t(MIN(MAX(uint64_t(c.command_needed), uint64_t(c.commands.size() / 5) + c.command_spill), uint64_t(UINT32_MAX)));
			c.uncut_draws++;
			return 0; // Drawn uncut this render; the buffers grow for the next.
		}
		MultiMeshCullJobRD job = {};
		RendererRD::MaterialStorage::store_transform_transposed_3x4(inst->transform, job.node);
		// The room its node leaves past the MultiMesh's box, where a material moves its vertices.
		float room = 0.0f;
		for (const GeometryInstanceSurfaceDataCache *s = inst->surface_caches; s; s = s->next) {
			if (s->shader && (s->shader->uses_vertex || s->shader->writes_modelview_or_projection)) {
				room = mesh_storage->instance_get_declared_reach(inst->data->base, true, inst->data->aabb, inst->transform);
				break;
			}
		}
		const uint32_t whole_levels = mesh_storage->mesh_surface_get_whole_lod_count(draw_surface);
		if (parts) {
			const bool poses_declared = inst->data->material_override.is_null() && inst->data->material_overlay.is_null();
			multimesh_cull_job_part_boxes(job, layout.mesh, inst->assembly_part, inst->assembly, _mm_band_lod(p_lod_index, band_levels, bands - 1), whole_levels, poses_declared, MAX(inst->motion_bound, room), room, layout.motion_margin, false);
		} else {
			multimesh_cull_job_boxes(job, layout.mesh, nullptr, MAX(inst->motion_bound, room), room, layout.motion_margin, false);
		}
		for (uint32_t i = 0; i < c.view_plane_count; i++) {
			job.planes[i][0] = c.view_planes[i].normal.x;
			job.planes[i][1] = c.view_planes[i].normal.y;
			job.planes[i][2] = c.view_planes[i].normal.z;
			job.planes[i][3] = c.view_planes[i].d;
		}
		job.plane_count = c.view_plane_count;
		job.count = count;
		job.stride = layout.stride;
		job.base = layout.base;
		job.format_2d = layout.format_2d ? 1 : 0;
		job.list_offset = c.list_used;
		job.counter = c.jobs.size() * MM_CULL_MAX_BANDS;
		job.flags = (ranges && inst->fade_near ? 2 : 0) | (ranges && inst->fade_far ? 4 : 0) | (rejects ? 8 : 0) | (ordered ? 16 : 0) | (c.view_shadow ? 32 : 0);
		job.range[0] = inst->fade_near_begin;
		job.range[1] = inst->fade_near_end;
		job.range[2] = inst->fade_far_begin;
		job.range[3] = inst->fade_far_end;
		job.cull_flags = c.view_camera_free ? 0xFFFFFFFF : layout.cull_flags;
		job.state_time = c.frame_time;
		job.lod_bands = bands;
		job.lod_first = p_lod_index;
		job.lod_eye[0] = c.view_eye.x;
		job.lod_eye[1] = c.view_eye.y;
		job.lod_eye[2] = c.view_eye.z;
		job.lod_eye[3] = c.view_lod_multiplier;
		for (uint32_t b = 0; b < MM_CULL_MAX_BANDS - 1; b++) {
			job.lod_edge[b] = band_edge[b];
		}
		job.lod_edge[MM_CULL_MAX_BANDS - 1] = c.view_lod_floor;
		job.reject_offset = rejects ? c.list_used + count * bands : 0xFFFFFFFF;
		c.two_phase_ran = c.two_phase_ran || rejects;
		job.receiver_mask = c.view_shadow ? c.view_receiver_mask : 0xFFFFFFFF;
		job.visible_base = 0xFFFFFFFF;
		job.views = 0;
		if (c.view_shadow_texel > 0.0f && layout.shadow_thin_width > 0.0f) {
			job.shadow_thin[0] = layout.shadow_thin_width;
			job.shadow_thin[1] = layout.shadow_thin_keep_min;
			job.shadow_thin[2] = c.view_shadow_texel;
		}
		job.assembly[0] = parts ? inst->assembly : 0;
		job.assembly[1] = p_lod_index;
		job.assembly[2] = band_levels;
		job.assembly[3] = parts ? whole_levels : 0;
		// (Not a blended surface's: the kept parts' list is in no order.)
		if (parts && !ordered && (rejects || job.receiver_mask != 0xFFFFFFFF || _mm_cull_view_cuts(inst->transformed_aabb))) {
			job.assembly[3] |= _mm_cull_part_job(inst, job, layout.motion_margin, room) << 8;
		}
		c.list_used += uint32_t(entries);
		job_index = c.jobs.size();
		c.empty_draws += multimesh_cull_job_skip_empty_levels(job, draw_surface, p_lod_index);
		c.jobs.push_back(job);
		c.job_multimesh.push_back(inst->data->base);
		c.job_occlusion_key.push_back(occlusion_key);
		c.job_of.insert(key, job_index);
	}

	const MultiMeshCullJobRD &job = c.jobs[job_index];
	bands = multimesh_cull_job_drawn_bands(job);
	const uint32_t command = c.commands.size() / 5;
	c.command_needed = uint32_t(MIN(MAX(uint64_t(c.command_needed), uint64_t(command) + c.command_spill + bands), uint64_t(UINT32_MAX)));
	if (command + bands > c.command_capacity) {
		c.command_spill += bands;
		c.uncut_draws++;
		return 0;
	}
	const uint32_t part_count = inst->get_part_count();
	if (job.assembly[3] >> 8) {
		c.part_groups_needed += (uint64_t(job.count) * part_count + 63) / 64 + bands;
	}
	r_joined_levels = _mm_cull_joins_levels(p_surface);
	for (uint32_t b = 0; b < bands; b++) {
		const uint32_t level = _mm_band_lod(p_lod_index, job.assembly[2], b);
		c.commands.push_back(b == 0 ? index_count : mesh_storage->mesh_surface_get_index_count(draw_surface, level));
		c.commands.push_back(0); // instance count, from the band's counter (MODE_FILL)
		c.commands.push_back(r_joined_levels ? mesh_storage->mesh_surface_get_joined_first_index(draw_surface, level) : 0);
		c.commands.push_back(0);
		c.commands.push_back(b * job.count * MAX(part_count, 1u)); // first instance: the band's list follows the one before
		c.command_counters.push_back(job.counter + b);
		c.command_shadow.push_back(c.view_shadow ? c.stat_views.size() : 0);
		c.command_parts.push_back(part_count ? RendererRD::MeshStorage::assembly_thin_parts(job.assembly[0], _mm_band_lod(job.assembly[1], job.assembly[2], b), job.assembly[3] & 0xFF) : 1);
	}
	r_list_offset = job.list_offset;
	r_bands = bands;
	r_band_levels = job.assembly[2];
	return command + 1;
}

void RenderForwardMobile::_mm_cull_dispatch(bool p_shadows) {
	MultiMeshCull &c = mm_cull;
	const uint32_t job_count = c.jobs.size();
	const uint32_t command_count = c.commands.size() / 5;
	if (job_count == c.jobs_dispatched && command_count == c.commands_dispatched) {
		return;
	}
	RD *rd = RD::get_singleton();
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	const uint32_t j0 = c.jobs_dispatched;
	const uint32_t c0 = c.commands_dispatched;
	if (job_count > j0) {
		rd->buffer_update(c.job_buffer, j0 * sizeof(MultiMeshCullJobRD), (job_count - j0) * sizeof(MultiMeshCullJobRD), c.jobs.ptr() + j0);
		rd->buffer_clear(c.counter_buffer, j0 * MM_CULL_MAX_BANDS * sizeof(uint32_t), (job_count - j0) * MM_CULL_MAX_BANDS * sizeof(uint32_t));
	}
	const bool two_phase = c.two_phase_ran && !p_shadows;
	const uint32_t counter_part = c.job_capacity * MM_CULL_MAX_BANDS;
	if (!p_shadows) {
		c.camera_jobs = job_count;
		c.camera_commands = command_count;
	}
	if (two_phase) {
		for (uint32_t p = 1; p < MM_CULL_COUNTER_PARTS; p++) {
			rd->buffer_clear(c.counter_buffer, p * counter_part * sizeof(uint32_t), job_count * MM_CULL_MAX_BANDS * sizeof(uint32_t));
		}
	}
	const uint32_t p0 = c.part_jobs_dispatched;
	const bool part_lists = c.part_jobs.size() > p0;
	if (part_lists) { // The shadow views' ranges carry on where the camera's end, into room of their own.
		const uint32_t all_part_groups = c.part_group_capacity + c.shadow_part_group_capacity;
		const uint32_t header[MULTIMESH_CULL_PART_HEADER_UINTS] = { 0, 1, 1, 0, 0, 0, p_shadows ? all_part_groups : c.part_group_capacity, c.list_capacity, c.list_capacity + all_part_groups, 0, 0, 0, 0 };
		if (p0 == 0) {
			rd->buffer_update(c.part_range_buffer, 0, sizeof(header) - sizeof(uint32_t), header); // shadow_groups_most stays.
		} else if (p_shadows) {
			rd->buffer_update(c.part_range_buffer, 6 * sizeof(uint32_t), sizeof(uint32_t), &header[6]);
		}
	}
	if (part_lists) {
		rd->buffer_update(c.part_job_buffer, p0 * sizeof(MultiMeshCullPartJobRD), (c.part_jobs.size() - p0) * sizeof(MultiMeshCullPartJobRD), c.part_jobs.ptr() + p0);
		c.part_jobs_dispatched = c.part_jobs.size();
	}
	const uint32_t run = two_phase ? 3 : 0; // RUN_PHASE_1 : RUN_FIRST (multimesh_cull.glsl)
	if (command_count > c0) {
		rd->buffer_update(c.command_buffer, c0 * 5 * sizeof(uint32_t), (command_count - c0) * 5 * sizeof(uint32_t), c.commands.ptr() + c0 * 5);
		rd->buffer_update(c.command_counter_buffer, c0 * sizeof(uint32_t), (command_count - c0) * sizeof(uint32_t), c.command_counters.ptr() + c0);
	}
	if (!two_phase || !c.two_phase_tested) { // (Else _occlusion_begin() made it.)
		c.occlusion_set = _mm_cull_occlusion_set(RID(), c.occlusion_buffer);
	}
	if (p_shadows) {
		rd->draw_command_begin_label("MultiMesh Cull (Shadows)");
	} else {
		rd->draw_command_begin_label("MultiMesh Cull");
	}
	RD::ComputeListID list = rd->compute_list_begin();
	if (job_count > j0) {
		rd->compute_list_bind_compute_pipeline(list, c.pipeline_cull);
		rd->compute_list_bind_uniform_set(list, c.frame_set, 0);
		rd->compute_list_bind_uniform_set(list, c.occlusion_set, 2);
		const RID shader = c.shader.version_get_shader(c.shader_version, 0);
		for (uint32_t i = j0; i < job_count; i++) {
			RID set = mesh_storage->multimesh_get_cull_compute_set(c.job_multimesh[i], shader, 1);
			if (set.is_null()) {
				continue; // Its counters stay 0: its draws draw nothing, as the MultiMesh has no records.
			}
			rd->compute_list_bind_uniform_set(list, set, 1);
			uint32_t push[8] = { i, 0, run, 0, 0, counter_part, 0, 0 }; // no visible filter
			rd->compute_list_set_push_constant(list, push, sizeof(push));
			rd->compute_list_dispatch_threads(list, c.jobs[i].count, 1, 1);
		}
		rd->compute_list_add_barrier(list);
		// Blended MultiMeshes' lists in record order: one workgroup per job closes the holes its cull left.
		bool ordered_bound = false;
		for (uint32_t i = j0; i < job_count; i++) {
			if (!(c.jobs[i].flags & 16)) {
				continue;
			}
			if (!ordered_bound) {
				rd->compute_list_bind_compute_pipeline(list, c.pipeline_order);
				rd->compute_list_bind_uniform_set(list, c.frame_set, 0);
				ordered_bound = true;
			}
			uint32_t push[8] = { i, 0, 0, 0, 0, 0, 0, 0 };
			rd->compute_list_set_push_constant(list, push, sizeof(push));
			rd->compute_list_dispatch(list, 1, 1, 1);
		}
		if (ordered_bound) {
			rd->compute_list_add_barrier(list);
		}
	}
	if (command_count > c0) {
		if (part_lists) {
			_mm_parts_dispatch(list, run, c0, command_count, c.occlusion_set, p_shadows);
		}
		rd->compute_list_bind_compute_pipeline(list, part_lists ? c.pipeline_part_fill : c.pipeline_fill);
		rd->compute_list_bind_uniform_set(list, part_lists ? c.parts_set : c.frame_set, 0);
		uint32_t push[8] = { c0, command_count, run, 0, 0, counter_part, 0, 0 };
		rd->compute_list_set_push_constant(list, push, sizeof(push));
		rd->compute_list_dispatch_threads(list, command_count - c0, 1, 1);
	}
	rd->compute_list_end();
	rd->draw_command_end_label();
	const uint64_t frame = RSG::rasterizer->get_frame_number();
	if (p_shadows && part_lists && frame >= c.shadow_parts_read_frame) { // How much room they ask for, a few times a second.
		c.shadow_parts_read_frame = frame + 16;
		rd->buffer_get_data_async(c.part_range_buffer, callable_mp_static(&RenderForwardMobile::_mm_shadow_parts_read), 0, MULTIMESH_CULL_PART_HEADER_UINTS * sizeof(uint32_t));
	}
	c.jobs_dispatched = job_count;
	c.commands_dispatched = command_count;
}

RID RenderForwardMobile::_mm_cull_list_buffer() const {
	return mm_cull.list_buffer.is_valid() ? mm_cull.list_buffer : mm_cull.no_list_buffer;
}

bool RenderForwardMobile::_clusters_enabled() const {
	return cluster_compact && GLOBAL_GET_CACHED(bool, "rendering/gpu_driven/cluster_culling");
}

void RenderForwardMobile::_clusters_set_view(const Projection &p_projection, const Transform3D &p_transform, bool p_shadow, const RenderSceneDataRD &p_scene_data) {
	if (!_clusters_enabled()) {
		return;
	}
	// As Forward+'s view_dag_threshold: the hierarchy's error against a share of the viewport's mesh LOD threshold, 0 (the
	// original triangles) where LODs are off or the view is orthographic. Shadow views measure from the main camera; a
	// kept layer (lod_distance_multiplier 0) by its texel alone.
	const bool lod = !p_scene_data.cam_orthogonal && p_scene_data.screen_mesh_lod_threshold > 0.0f;
	const float threshold = lod ? p_scene_data.screen_mesh_lod_threshold * float(GLOBAL_GET_CACHED(float, "rendering/gpu_driven/cluster_lod_threshold_scale")) : 0.0f;
	// A shadow's edge is softened over texels wider than the camera's pixels: its casters are cut at half a pixel of error
	// at least, not at the quarter High takes for what is seen itself. Coarser settings are past that already.
	const float quality = GLOBAL_GET_CACHED(float, "rendering/mesh_lod/lod_change/quality_scale");
	const float shadow_scale = p_shadow && quality > 0.0f ? CLAMP(2.0f / quality, 1.0f, 2.0f) : 1.0f;
	// Two eyes have no one point to face away from, and a shadow's casters face the light.
	const bool cones = !p_shadow && !p_projection.is_orthogonal() && p_scene_data.view_count <= 1;
	cluster_compact->set_view(p_projection, p_transform, p_shadow, cones, p_scene_data.main_cam_transform.origin, p_scene_data.lod_distance_multiplier, threshold * shadow_scale, p_scene_data.shadow_lod_floor);
}

// 1 + the job that draws the clusters of a heavy lone mesh, 0 where it is drawn whole: MultiMeshes (the meshes they repeat
// are light on a phone), skinned meshes (their clusters' bounds are the rest pose's), blended ones (drawn in their
// triangles' order), and any whose detail level at this distance is light already.
uint32_t RenderForwardMobile::_cluster_element(const GeometryInstanceSurfaceDataCache *p_surface, uint32_t p_lod_index) {
	if (!cluster_compact || !cluster_compact->has_view()) {
		return 0;
	}
	const GeometryInstanceForwardMobile *inst = p_surface->owner;
	if ((inst->base_flags & (INSTANCE_DATA_FLAG_MULTIMESH | INSTANCE_DATA_FLAG_PARTICLES)) || inst->mesh_instance.is_valid() || (p_surface->flags & GeometryInstanceSurfaceDataCache::FLAG_PASS_ALPHA)) {
		return 0;
	}
	const bool shadow = cluster_compact->is_shadow_view();
	const SceneShaderForwardMobile::ShaderData *shader = shadow ? p_surface->shader_shadow : p_surface->shader;
	void *drawn = shadow ? p_surface->surface_shadow : p_surface->surface;
	if (!drawn || !shader || shader->uses_point_size) {
		return 0;
	}
	static const uint32_t min_triangles = uint32_t(MAX(int(GLOBAL_GET("rendering/gpu_driven/cluster_culling_min_triangles")), 1));
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	if (mesh_storage->mesh_surface_get_index_count(drawn, p_lod_index) / 3 < min_triangles) {
		return 0;
	}
	if (mesh_storage->mesh_surface_has_cluster_dag(drawn) && !GLOBAL_GET_CACHED(bool, "rendering/gpu_driven/cluster_lod")) {
		return 0;
	}
	// How far vertex() may carry a vertex past its cluster's rest bounds: as the MultiMesh cull grows its boxes.
	const bool moves = shader->uses_vertex || shader->writes_modelview_or_projection;
	float margin = 0.0f;
	bool guessed = false;
	if (moves) {
		const RID mesh = inst->data->base;
		const RendererRD::MeshStorage::MotionBounds *declared = inst->motion_bound >= 0.0f ? mesh_storage->mesh_get_motion_bounds(mesh) : nullptr; // By the mesh and for this instance's materials.
		margin = (declared ? declared->displacement : 0.33f * float(mesh_storage->mesh_get_aabb(mesh, RID()).get_longest_axis_size())) * inst->lod_model_scale;
		margin = MAX(margin, MAX(inst->motion_bound, mesh_storage->instance_get_declared_reach(mesh, false, inst->data->aabb, inst->transform)));
		margin += declared ? MAX(declared->lift.x, declared->lift.y) : 0.0f;
		guessed = !declared;
	}
	const bool lod = !moves || mesh_storage->mesh_surface_cluster_lod_holds(drawn);
	return cluster_compact->add(drawn, p_lod_index, inst->transform, margin, guessed, shader->cull_mode == RSE::CULL_MODE_BACK && !inst->mirror, lod, inst->lod_bias);
}
