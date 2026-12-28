/**************************************************************************/
/*  render_forward_mobile_occlusion.cpp                                   */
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

#include "core/config/project_settings.h"
#include "core/object/callable_mp.h"
#include "servers/rendering/renderer_rd/storage_rd/material_storage.h"
#include "servers/rendering/renderer_rd/storage_rd/texture_storage.h"
#include "servers/rendering/renderer_rd/uniform_set_cache_rd.h"
#include "servers/rendering/rendering_perf_features.h"
#include "servers/rendering/rendering_server_globals.h"

// Two-phase occlusion culling of the camera's plants on the Mobile renderer (docs/ideas/mobile-occlusion-culling.md):
// phase one draws the records the last depth pyramid does not hide, seen from the camera it was built for; its depth makes
// this frame's pyramid; phase two draws those of the rest that this one does not hide either. What is left out would have
// failed the depth test, so the picture is exact. Haar and Aaltonen, "GPU-Driven Rendering Pipelines" (SIGGRAPH 2015);
// Karis, "Nanite" (SIGGRAPH 2021). Forward+ does it in its depth prepass (docs/ideas/gpu-driven-plants.md, step 5e).
//
// Mobile has no prepass, so the opaque pass itself is split, and a tile based GPU pays for that by storing and loading the
// picture once more (over 0.5 ms on an Adreno: DevSH, "GPU driven rendering", Vulkanised 2026). So the GPU counts what it
// hid, and where that is too little the pass goes back to one piece, to be tried again after a rest.

using namespace RendererSceneRenderImplementation;

static const uint32_t OCCLUSION_STEADY = 4; // frames in a row before a view tries: a bake's views draw a few at most
static const uint32_t OCCLUSION_REST_FIRST = 120; // frames
static const uint32_t OCCLUSION_REST_MOST = 480;
static const uint32_t OCCLUSION_COUNT_EVERY = 16; // frames, once it pays
static const uint32_t OCCLUSION_TURNS = 8; // counted frames until every MultiMesh had its turn
static const uint64_t OCCLUSION_MIN_LISTED = 32768; // triangles: a lighter MultiMesh hides little
static const uint64_t OCCLUSION_MIN_PER_DRAW = 1000; // hidden triangles that are worth another indirect draw

static void _occlusion_uniforms(const Projection &p_view_projection, const Vector2 &p_screen_texels, float p_levels, RID p_buffer) {
	float data[20] = {};
	RendererRD::MaterialStorage::store_camera(p_view_projection, data);
	data[16] = p_screen_texels.x;
	data[17] = p_screen_texels.y;
	data[18] = p_levels;
	data[19] = CLAMP(GLOBAL_GET_CACHED(int, "rendering/gpu_driven/occlusion_footprint_texels"), 2, 16);
	RD::get_singleton()->buffer_update(p_buffer, 0, sizeof(data), data);
}

RID RenderForwardMobile::_mm_cull_occlusion_set(RID p_pyramid, RID p_uniform_buffer) {
	LocalVector<RD::Uniform> uniforms;
	uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_TEXTURE, 0, p_pyramid.is_valid() ? p_pyramid : RendererRD::TextureStorage::get_singleton()->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_BLACK)));
	uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_UNIFORM_BUFFER, 1, p_uniform_buffer));
	return UniformSetCacheRD::get_singleton()->get_cache_vec(mm_cull.shader.version_get_shader(mm_cull.shader_version, 0), 2, uniforms);
}

void RenderForwardMobile::_occlusion_begin(const RenderDataRD *p_render_data, Ref<RenderSceneBuffersRD> p_render_buffers, Ref<RenderBufferDataForwardMobile> p_data) {
	MultiMeshCull &c = mm_cull;
	if (!c.view_valid || p_data.is_null() || p_render_data->reflection_probe.is_valid()) {
		return;
	}
	RenderBufferDataForwardMobile::Occlusion &o = p_data->occlusion;
	const uint64_t frame = RSG::rasterizer->get_frame_number();
	const Size2i size = p_render_buffers->get_internal_size();
	const uint64_t enough = uint64_t(double(size.x) * size.y * MAX(GLOBAL_GET_CACHED(float, "rendering/gpu_driven/occlusion_culling_mobile_min_hidden"), 0.0f));
	o.frames_in_a_row = frame == o.last_frame + 1 ? o.frames_in_a_row + 1 : (frame == o.last_frame ? o.frames_in_a_row : 1);
	o.last_frame = frame;
	// A part of the picture leaves the depth outside it stale. (Dynamic resolution's region, set later, is all of it.)
	// A headset's motion vectors are drawn before the opaque pass, and an image with fewer texels than pixels can't be loaded again.
	c.two_phase = GLOBAL_GET_CACHED(bool, "rendering/gpu_driven/occlusion_culling_mobile") &&
			p_render_data->scene_data->view_count == 1 && p_render_buffers->get_msaa_3d() == RSE::VIEWPORT_MSAA_DISABLED &&
			p_render_data->render_region == Rect2i() && !scene_state.used_opaque_stencil &&
			!_headset_motion_vectors(p_render_buffers) &&
			!RendererRD::TextureStorage::get_singleton()->render_target_is_subsampled_enabled(p_render_buffers->get_render_target()) &&
			(enough == 0 || (o.frames_in_a_row >= OCCLUSION_STEADY && o.listed_triangles >= enough && frame >= o.rest_until));
	if (!c.two_phase) {
		o.built = false; // Older than a frame: it would hide little of what this one's camera sees.
		return;
	}
	c.occlusion_data = p_data.ptr();
	o.counted = o.built && (!o.paying || frame >= o.read_frame + OCCLUSION_COUNT_EVERY);
	if (o.counted) {
		o.read_frame = frame;
		o.count_turn++;
	}
	c.two_phase_tested = o.built;
	if (o.built) {
		_occlusion_uniforms(o.view_projection, o.screen_texels, o.levels, c.occlusion_test_buffer);
		c.occlusion_set = _mm_cull_occlusion_set(p_render_buffers->get_texture(RB_SCOPE_MOBILE, SNAME("plant_depth_pyramid")), c.occlusion_test_buffer);
	}
}

void RenderForwardMobile::_mm_parts_begin(bool p_remade) {
	MultiMeshCull &c = mm_cull;
	RD *rd = RD::get_singleton();
	if (c.pipeline_part_cull.is_valid() && c.part_job_needed > 0) {
		if (c.part_job_needed > c.part_job_capacity) {
			if (c.part_job_buffer.is_valid()) {
				rd->free_rid(c.part_job_buffer);
			}
			c.part_job_capacity = MAX(64u, c.part_job_needed * 5 / 4);
			c.part_job_buffer = rd->storage_buffer_create(c.part_job_capacity * sizeof(MultiMeshCullPartJobRD));
			rd->set_resource_name(c.part_job_buffer, "MM cull part jobs");
			p_remade = true;
		}
		if (c.part_range_commands < c.command_capacity) {
			if (c.part_range_buffer.is_valid()) {
				rd->free_rid(c.part_range_buffer);
			}
			c.part_range_commands = c.command_capacity;
			c.part_range_buffer = rd->storage_buffer_create((MULTIMESH_CULL_PART_HEADER_UINTS + 2 * c.part_range_commands * MULTIMESH_CULL_PART_RANGE_UINTS) * sizeof(uint32_t), Vector<uint8_t>(), RD::STORAGE_BUFFER_USAGE_DISPATCH_INDIRECT);
			rd->buffer_clear(c.part_range_buffer, 0, MULTIMESH_CULL_PART_HEADER_UINTS * sizeof(uint32_t));
			rd->set_resource_name(c.part_range_buffer, "MM cull part ranges");
			p_remade = true;
		}
	}
	if (c.part_job_buffer.is_valid() && c.part_range_buffer.is_valid() && (p_remade || !rd->uniform_set_is_valid(c.parts_set))) {
		Vector<RD::Uniform> uniforms;
		const RID own[5] = { c.job_buffer, c.list_buffer, c.counter_buffer, c.command_buffer, c.command_counter_buffer };
		for (int i = 0; i < 5; i++) {
			uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, i, own[i]));
		}
		uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 8, c.receiver_buffer));
		uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 16, c.part_job_buffer));
		uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 17, c.part_range_buffer));
		c.parts_set = rd->uniform_set_create(uniforms, c.parts_shader.version_get_shader(c.parts_shader_version, 0), 0);
	}
	c.part_jobs.clear();
	c.part_jobs_dispatched = 0;
	c.part_buffers.clear();
	c.part_job_needed = 0;
	c.part_groups_needed = 0;
}

uint32_t RenderForwardMobile::_mm_cull_part_job(const GeometryInstanceForwardMobile *p_instance, const MultiMeshCullJobRD &p_job, float p_motion_margin, float p_room) {
	MultiMeshCull &c = mm_cull;
	if (c.pipeline_part_cull.is_null() || p_job.format_2d || p_instance->data->material_override.is_valid() || p_instance->data->material_overlay.is_valid() || !GLOBAL_GET_CACHED(bool, "rendering/gpu_driven/part_culling") || !multimesh_cull_parts_testable(p_job, p_instance->data->base, p_instance->assembly_part, MM_CULL_MAX_BANDS)) {
		return 0;
	}
	c.part_job_needed++;
	if (c.part_jobs.size() >= c.part_job_capacity || c.part_range_commands < c.command_capacity || c.part_group_capacity == 0) {
		// Nothing to test with yet: whole records this frame. Its commands ask for nothing then, so this does.
		c.part_groups_needed += (uint64_t(p_job.count) * p_instance->get_part_count() + 63) / 64 + p_job.lod_bands;
		return 0;
	}
	MultiMeshCullPartJobRD part;
	if (!multimesh_cull_part_job(part, p_instance->data->base, p_instance->assembly_part, p_motion_margin, p_room, c.part_buffers)) {
		return 0;
	}
	part.lean[2] = c.view_shadow ? 1.0f : 0.0f; // A cascade kept from earlier frames is drawn for no one camera.
	c.part_jobs.push_back(part);
	return c.part_jobs.size();
}

// The shadow views' room grows to what they asked for once some of it did not fit. Far cascades take turns, so the frame
// read may be a light one: the header keeps the most of the frames between.
void RenderForwardMobile::_mm_shadow_parts_read(const Vector<uint8_t> &p_header) {
	if (!singleton || p_header.size() < int64_t(MULTIMESH_CULL_PART_HEADER_UINTS * sizeof(uint32_t))) {
		return;
	}
	const uint32_t *header = reinterpret_cast<const uint32_t *>(p_header.ptr()); // multimesh_cull.glsl's PartRanges
	singleton->mm_cull.shadow_part_groups_wanted = MAX(singleton->mm_cull.shadow_part_groups_wanted, header[MULTIMESH_CULL_PART_HEADER_UINTS - 1]);
}

// Whether some of a box may be out of the view: parts are worth a test of their own there even if nothing hides them.
bool RenderForwardMobile::_mm_cull_view_cuts(const AABB &p_box) const {
	for (uint32_t i = 0; i < mm_cull.view_plane_count; i++) {
		if (mm_cull.view_planes[i].distance_to(p_box.get_support(mm_cull.view_planes[i].normal)) > 0.0) {
			return true;
		}
	}
	return false;
}

// The parts of the records a view's jobs kept, each on its own, after a record cull of p_run and before its fill.
// p_from, p_commands: the first of them and one past the last. Shadow views leave room for the camera's phase two in the
// camera's share of the lists.
void RenderForwardMobile::_mm_parts_dispatch(RD::ComputeListID p_list, uint32_t p_run, uint32_t p_from, uint32_t p_commands, RID p_occlusion_set, bool p_shadows) {
	const MultiMeshCull &c = mm_cull;
	if (c.part_jobs.is_empty()) {
		return;
	}
	RD *rd = RD::get_singleton();
	const uint32_t push[8] = { p_from, p_commands, p_run, c.command_capacity, 0, c.job_capacity * MM_CULL_MAX_BANDS, 0, !p_shadows ? 0u : (c.two_phase_ran ? c.part_group_capacity : 1u) };
	const RID pipelines[3] = { c.pipeline_part_setup, c.pipeline_part_args, c.pipeline_part_cull };
	for (int i = 0; i < 3; i++) {
		rd->compute_list_add_barrier(p_list);
		rd->compute_list_bind_compute_pipeline(p_list, pipelines[i]);
		rd->compute_list_bind_uniform_set(p_list, c.parts_set, 0);
		if (i == 2) {
			rd->compute_list_bind_uniform_set(p_list, p_occlusion_set, 2);
			for (const RID &b : c.part_buffers) {
				rd->compute_list_add_buffer_usage(p_list, b, false); // Reached by address.
			}
		}
		rd->compute_list_set_push_constant(p_list, push, sizeof(push));
		if (i == 0) {
			rd->compute_list_dispatch_threads(p_list, p_commands - p_from, 1, 1);
		} else if (i == 1) {
			rd->compute_list_dispatch(p_list, 1, 1, 1);
		} else {
			rd->compute_list_dispatch_indirect(p_list, c.part_range_buffer, 0);
		}
	}
	rd->compute_list_add_barrier(p_list);
}

bool RenderForwardMobile::_occlusion_takes(uint64_t p_key, uint64_t p_triangles) const {
	if (p_triangles < OCCLUSION_MIN_LISTED) {
		return false;
	}
	const RenderBufferDataForwardMobile::Occlusion &o = mm_cull.occlusion_data->occlusion;
	if (!o.paying) {
		return true; // A trial: all of them.
	}
	const RenderBufferDataForwardMobile::Occlusion::Member *member = o.members.getptr(p_key);
	return (member && member->in) || (o.counted && (hash_one_uint64(p_key) + o.count_turn) % OCCLUSION_TURNS == 0);
}

// The most this render's jobs could draw, for whether the next one tries: every record at its nearest level.
void RenderForwardMobile::_occlusion_listed(Ref<RenderBufferDataForwardMobile> p_data) {
	const MultiMeshCull &c = mm_cull;
	if (p_data.is_null()) {
		return;
	}
	uint64_t triangles = 0;
	for (uint32_t i = 0; i < c.commands_dispatched; i++) {
		if (c.command_counters[i] % MM_CULL_MAX_BANDS == 0) {
			triangles += uint64_t(c.commands[i * 5] / 3) * c.command_parts[i] * c.jobs[c.command_counters[i] / MM_CULL_MAX_BANDS].count;
		}
	}
	p_data->occlusion.listed_triangles = triangles;
	const uint64_t frame = RSG::rasterizer->get_frame_number();
	if (!c.part_jobs.is_empty() && !c.two_phase_ran && frame >= p_data->occlusion.parts_read_frame + OCCLUSION_COUNT_EVERY) {
		p_data->occlusion.parts_read_frame = frame; // (In two phases the second one asks.)
		RD::get_singleton()->buffer_get_data_async(c.part_range_buffer, callable_mp(p_data.ptr(), &RenderBufferDataForwardMobile::parts_read), 0, MULTIMESH_CULL_PART_HEADER_UINTS * sizeof(uint32_t));
	}
	if (perf_render_counted()) {
		perf_feature_set(PERF_MOBILE_OCCLUSION, c.two_phase_ran);
		if (c.part_jobs.is_empty()) { // Else parts_read() says.
			for (const RenderingPerfFeature f : { PERF_PARTS_TESTED, PERF_PARTS_DRAWN, PERF_PARTS_UNCUT }) {
				perf_feature_set(f, 0);
			}
		}
	}
}

void RenderForwardMobile::_occlusion_phase_two(const RenderDataRD *p_render_data, Ref<RenderSceneBuffersRD> p_render_buffers, Ref<RenderBufferDataForwardMobile> p_data) {
	MultiMeshCull &c = mm_cull;
	RenderBufferDataForwardMobile::Occlusion &o = p_data->occlusion;
	RD *rd = RD::get_singleton();
	static const StringName name = SNAME("plant_depth_pyramid");

	// The pyramid, as Forward+'s: level 0 a power of two each way, at least half the internal size (depth_pyramid.glsl).
	const Size2i internal_size = p_render_buffers->get_internal_size();
	const Size2i depth_size = p_render_data->render_region != Rect2i() ? Size2i(p_render_data->render_region.size) : internal_size;
	const Size2i size0 = Size2i(Math::next_power_of_2(uint32_t(MAX((internal_size.x + 1) / 2, 1))), Math::next_power_of_2(uint32_t(MAX((internal_size.y + 1) / 2, 1))));
	const uint32_t levels = Image::get_image_required_mipmaps(size0.x, size0.y, Image::FORMAT_RF) + 1;
	if (!p_render_buffers->has_texture(RB_SCOPE_MOBILE, name)) {
		p_render_buffers->create_texture(RB_SCOPE_MOBILE, name, RD::DATA_FORMAT_R32_SFLOAT, RD::TEXTURE_USAGE_SAMPLING_BIT | RD::TEXTURE_USAGE_STORAGE_BIT, RD::TEXTURE_SAMPLES_1, size0, 1, levels);
	}
	RENDER_TIMESTAMP("Depth Pyramid");
	rd->draw_command_begin_label("Depth Pyramid");
	RD::ComputeListID list = rd->compute_list_begin();
	Size2i source_size = depth_size;
	for (uint32_t level = 0; level < levels; level++) {
		const Size2i dest_size = p_render_buffers->get_texture_slice_size(RB_SCOPE_MOBILE, name, level);
		LocalVector<RD::Uniform> uniforms;
		if (level == 0) {
			uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_TEXTURE, 0, p_render_buffers->get_depth_texture()));
		} else {
			uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_IMAGE, 0, p_render_buffers->get_texture_slice(RB_SCOPE_MOBILE, name, 0, level - 1)));
		}
		uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_IMAGE, 1, p_render_buffers->get_texture_slice(RB_SCOPE_MOBILE, name, 0, level)));
		const RID shader = c.pyramid_shader.version_get_shader(c.pyramid_shader_version, level == 0 ? 0 : 1);
		rd->compute_list_bind_compute_pipeline(list, level == 0 ? c.pipeline_pyramid_from_depth : c.pipeline_pyramid_from_level);
		rd->compute_list_bind_uniform_set(list, UniformSetCacheRD::get_singleton()->get_cache_vec(shader, 0, uniforms), 0);
		const int32_t push[4] = { source_size.x, source_size.y, dest_size.x, dest_size.y };
		rd->compute_list_set_push_constant(list, push, sizeof(push));
		rd->compute_list_dispatch_threads(list, dest_size.x, dest_size.y, 1);
		rd->compute_list_add_barrier(list);
		source_size = dest_size;
	}
	rd->compute_list_end();
	rd->draw_command_end_label();

	// The view projection the opaque pass drew with (RenderSceneDataRD::update_ubo()), so clip z / w is the depth it wrote.
	const RenderSceneDataRD *sd = p_render_data->scene_data;
	Projection correction;
	correction.set_depth_correction(sd->flip_y);
	correction.add_jitter_offset(sd->taa_jitter);
	o.view_projection = correction * sd->cam_projection * Projection(sd->cam_transform.affine_inverse());
	o.screen_texels = Vector2(depth_size) * 0.5;
	o.levels = levels;
	o.built = true;
	_occlusion_uniforms(o.view_projection, o.screen_texels, o.levels, c.occlusion_test_buffer);
	const RID set = _mm_cull_occlusion_set(p_render_buffers->get_texture(RB_SCOPE_MOBILE, name), c.occlusion_test_buffer);

	RENDER_TIMESTAMP("MultiMesh Cull (Phase Two)");
	rd->draw_command_begin_label("MultiMesh Cull (Phase Two)");
	const uint32_t part = c.job_capacity * MM_CULL_MAX_BANDS;
	const uint32_t run = 2; // RUN_PHASE_2 (multimesh_cull.glsl)
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	const RID cull_shader = c.shader.version_get_shader(c.shader_version, 0);
	list = rd->compute_list_begin();
	rd->compute_list_bind_compute_pipeline(list, c.pipeline_cull);
	rd->compute_list_bind_uniform_set(list, c.frame_set, 0);
	rd->compute_list_bind_uniform_set(list, set, 2);
	for (uint32_t i = 0; i < c.camera_jobs; i++) {
		if (c.jobs[i].reject_offset == 0xFFFFFFFF) {
			continue;
		}
		const RID records = mesh_storage->multimesh_get_cull_compute_set(c.job_multimesh[i], cull_shader, 1);
		if (records.is_null()) {
			continue;
		}
		rd->compute_list_bind_uniform_set(list, records, 1);
		const uint32_t push[8] = { i, 0, run, 0, 0, part, 0, 0 };
		rd->compute_list_set_push_constant(list, push, sizeof(push));
		rd->compute_list_dispatch_threads(list, c.jobs[i].count, 1, 1);
	}
	rd->compute_list_add_barrier(list);
	_mm_parts_dispatch(list, run, 0, c.camera_commands, set, false);
	const bool part_lists = !c.part_jobs.is_empty();
	rd->compute_list_bind_compute_pipeline(list, part_lists ? c.pipeline_part_fill : c.pipeline_fill);
	rd->compute_list_bind_uniform_set(list, part_lists ? c.parts_set : c.frame_set, 0);
	const uint32_t push[8] = { 0, c.camera_commands, run, c.command_capacity, 0, part, 0, 0 };
	rd->compute_list_set_push_constant(list, push, sizeof(push));
	rd->compute_list_dispatch_threads(list, c.camera_commands, 1, 1);
	rd->compute_list_end();
	rd->draw_command_end_label();

	// Did it pay, and which of them? The records both pyramids hid, by the level each would have drawn.
	if (o.counted) {
		RenderBufferDataForwardMobile::Occlusion::Read read;
		read.enough = uint64_t(double(internal_size.x) * internal_size.y * MAX(GLOBAL_GET_CACHED(float, "rendering/gpu_driven/occlusion_culling_mobile_min_hidden"), 0.0f));
		read.every = !o.paying;
		read.triangles.resize_initialized(c.camera_jobs * MM_CULL_MAX_BANDS);
		read.part_triangles.resize_initialized(c.camera_jobs * MM_CULL_MAX_BANDS);
		read.part_counts.resize_initialized(c.camera_jobs * MM_CULL_MAX_BANDS);
		LocalVector<uint32_t> commands;
		commands.resize_initialized(c.camera_jobs);
		for (uint32_t i = 0; i < c.camera_commands; i++) {
			read.triangles[c.command_counters[i]] += c.commands[i * 5] / 3 * c.command_parts[i];
			read.part_triangles[c.command_counters[i]] += c.commands[i * 5] / 3;
			read.part_counts[c.command_counters[i]]++;
			commands[c.command_counters[i] / MM_CULL_MAX_BANDS]++;
		}
		for (uint32_t i = 0; i < c.camera_jobs; i++) {
			if (c.jobs[i].reject_offset != 0xFFFFFFFF) {
				read.jobs.push_back({ c.job_occlusion_key[i], i * MM_CULL_MAX_BANDS, commands[i] });
			}
		}
		const uint32_t id = o.next_read++;
		// From the hidden records' counters to the end of the hidden parts'.
		read.parts_from = (MM_CULL_HIDDEN_PARTS_PART - MM_CULL_HIDDEN_PART) * part;
		const uint32_t bytes = (read.parts_from + read.triangles.size()) * sizeof(uint32_t);
		o.reads.insert(id, read);
		if (rd->buffer_get_data_async(c.counter_buffer, callable_mp(p_data.ptr(), &RenderBufferDataForwardMobile::occlusion_read).bind(id), MM_CULL_HIDDEN_PART * part * sizeof(uint32_t), bytes) != OK) {
			o.reads.erase(id);
		}
		if (!c.part_jobs.is_empty()) {
			rd->buffer_get_data_async(c.part_range_buffer, callable_mp(p_data.ptr(), &RenderBufferDataForwardMobile::parts_read), 0, MULTIMESH_CULL_PART_HEADER_UINTS * sizeof(uint32_t));
		}
	}
}

void RenderForwardMobile::RenderBufferDataForwardMobile::parts_read(const Vector<uint8_t> &p_header) {
	if (p_header.size() < int64_t(MULTIMESH_CULL_PART_HEADER_UINTS * sizeof(uint32_t))) {
		return;
	}
	const uint32_t *header = reinterpret_cast<const uint32_t *>(p_header.ptr());
	perf_feature_set(PERF_PARTS_TESTED, header[9]); // multimesh_cull.glsl's PartRanges
	perf_feature_set(PERF_PARTS_DRAWN, header[10]);
	perf_feature_set(PERF_PARTS_UNCUT, header[11]);
}

void RenderForwardMobile::RenderBufferDataForwardMobile::occlusion_read(const Vector<uint8_t> &p_counts, uint32_t p_read) {
	Occlusion &o = occlusion;
	const Occlusion::Read *read = o.reads.getptr(p_read);
	if (!read) {
		return; // Asked for before the render buffers were made anew.
	}
	const uint64_t frame = RSG::rasterizer->get_frame_number();
	uint64_t hidden = 0; // by those that take part from here on: a scene where many hide a little each doesn't pay
	if (p_counts.size() >= int64_t((read->parts_from + read->triangles.size()) * sizeof(uint32_t))) {
		const uint32_t *counts = reinterpret_cast<const uint32_t *>(p_counts.ptr());
		for (const Occlusion::Read::Job &job : read->jobs) {
			uint64_t job_hidden = 0;
			for (uint32_t k = job.first_counter; k < job.first_counter + MM_CULL_MAX_BANDS; k++) {
				job_hidden += uint64_t(read->triangles[k]) * counts[k] + uint64_t(read->part_triangles[k]) * counts[read->parts_from + k] / MAX(read->part_counts[k], 1u);
			}
			Occlusion::Member &member = o.members[job.key];
			// One that is in stays in down to half, here and for the whole below: no going back and forth at the line.
			member.in = job_hidden >= OCCLUSION_MIN_PER_DRAW * job.commands / (member.in ? 2 : 1);
			member.frame = frame;
			hidden += member.in ? job_hidden : 0;
		}
	}
	perf_feature_set(PERF_MOBILE_OCCLUSION_HIDDEN_KTRIS, hidden / 1000);
	const bool every = read->every;
	const bool pays = hidden >= (o.paying ? read->enough / 2 : read->enough);
	o.reads.erase(p_read);
	if (every == o.paying) {
		return; // Asked for before the last change.
	}
	if (pays) {
		o.rest = 0;
	} else if (every && frame >= o.rest_until) { // (Else another count of the same trial.)
		o.rest = CLAMP(o.rest * 2, OCCLUSION_REST_FIRST, OCCLUSION_REST_MOST);
		o.rest_until = frame + o.rest;
	} // Else the view may only have moved on to other plants: all of them take part again before a rest.
	o.paying = pays;
	if (o.count_turn % (OCCLUSION_TURNS * 4) == 0) {
		LocalVector<uint64_t> gone;
		for (const KeyValue<uint64_t, Occlusion::Member> &E : o.members) {
			if (E.value.frame + 1200 < frame) {
				gone.push_back(E.key);
			}
		}
		for (const uint64_t &key : gone) {
			o.members.erase(key);
		}
	}
}
