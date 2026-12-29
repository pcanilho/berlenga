/**************************************************************************/
/*  instance_state_rd.cpp                                                 */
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

#include "instance_state_rd.h"

#include "core/config/project_settings.h"
#include "core/object/worker_thread_pool.h"
#include "core/os/os.h"
#include "servers/rendering/renderer_rd/storage_rd/mesh_storage.h"
#include "servers/rendering/rendering_perf_features.h"
#include "servers/rendering/rendering_server_globals.h"

using namespace RendererRD;

void InstanceStateRD::initialize(MaterialFunction p_material_function) {
	material_function = p_material_function;

	Vector<String> modes;
	modes.push_back("");
	modes.push_back("\n#define INSTANCE_STATE_BATCHED\n"); // One dispatch per material, MultiMeshes by device address.
	shader.initialize(modes, "#define SAMPLERS_BINDING_FIRST_INDEX " + itos(SAMPLERS_BINDING_FIRST_INDEX) + "\n");
	if (!RD::get_singleton()->has_feature(RD::SUPPORTS_BUFFER_DEVICE_ADDRESS)) {
		shader.set_variant_enabled(1, false);
		shader.set_variant_baked_if_disabled(1);
	}

	ShaderCompiler::DefaultIdentifierActions actions;
	actions.renames["INDEX"] = "state_index";
	actions.renames["MODEL_MATRIX"] = "state_model";
	actions.renames["INSTANCE_CUSTOM"] = "state_custom";
	actions.renames["INSTANCE_COLOR"] = "state_color";
	actions.renames["MAIN_CAM_INV_VIEW_MATRIX"] = "state_main_cam";
	for (int i = 0; i < 4; i++) {
		actions.renames["STATE_" + itos(i)] = "state_out[" + itos(i) + "]";
	}
	actions.renames["TIME"] = "state_time";
	actions.renames["PREV_TIME"] = "frame.prev_time";
	actions.renames["CULL"] = "state_cull";
	actions.renames["PREVIOUS_FRAME"] = "state_previous";
	actions.renames["EXPOSURE"] = "1.0";
	actions.renames["IN_SHADOW_PASS"] = "false";
	actions.renames["SHADOW_TEXEL"] = "0.0";
	actions.renames["IN_PATH_TRACER"] = "false";
	actions.renames["CAMERA_CUTOUT_REACH"] = "false";
	for (int i = 0; i < RSE::SHADER_REGION_GATE_MAX; i++) {
		actions.renames["REGION_REACH" + itos(i)] = "true";
	}
	actions.renames["IN_ANY_HIT"] = "false";
	actions.renames["IN_SHAPED_HIT"] = "false";
	actions.renames["IN_RT_CAGE"] = "false"; // Neither capture of the path tracer runs this pass.
	actions.renames["IN_RT_REST"] = "false"; // The path tracer's rest capture runs vertex() only, never this pass.
	actions.renames["STOCHASTIC_FILTERING"] = "false"; // No temporal resolve averages this pass.
	actions.renames["STOCHASTIC_RANDOM"] = "0.5";
	actions.renames["IN_CLUSTER_PAGES"] = "false"; // Instance state runs per record, never per page cluster.
	actions.renames["PI"] = String::num(Math::PI);
	actions.renames["TAU"] = String::num(Math::TAU);
	actions.renames["E"] = String::num(Math::E);
	actions.renames["OUTPUT_IS_SRGB"] = "false";
	actions.renames["CLIP_SPACE_FAR"] = "0.0";
	actions.renames["IS_MULTIVIEW"] = "false";

	// The renderers' raster compiles' layout, so the material's uniform buffer and textures are shared.
	actions.base_texture_binding_index = 1;
	actions.texture_layout_set = SET_MATERIAL;
	actions.base_uniform_string = "material.";
	actions.base_varying_index = 15;
	actions.default_filter = ShaderLanguage::FILTER_LINEAR_MIPMAP;
	actions.default_repeat = ShaderLanguage::REPEAT_ENABLE;
	actions.global_buffer_array_variable = "global_shader_uniforms.data";
	actions.instance_uniform_index_variable = "0u";
	compiler.initialize(actions);

	default_version = shader.version_create();
	HashMap<String, String> code_map;
	code_map["INSTANCE_STATE"] = "state_out[0] = vec4(0.0);\n";
	shader.version_set_compute_code(default_version, code_map, String(), String(), Vector<String>());
	default_shader_rd = shader.version_get_shader(default_version, 0);
}

void InstanceStateRD::free() {
	RD *rd = RD::get_singleton();
	if (default_version.is_valid()) {
		shader.version_free(default_version);
		default_version = RID();
		default_shader_rd = RID();
	}
	if (params_buffer.is_valid()) {
		rd->free_rid(params_buffer);
		params_buffer = RID();
	}
	if (frame_buffer.is_valid()) {
		rd->free_rid(frame_buffer);
		frame_buffer = RID();
	}
}

void InstanceStateRD::free_program(Program &r_program) {
	if (r_program.pipeline.is_valid()) {
		RD::get_singleton()->free_rid(r_program.pipeline);
	}
	if (r_program.pipeline_batched.is_valid()) {
		RD::get_singleton()->free_rid(r_program.pipeline_batched);
	}
	if (r_program.version.is_valid()) {
		shader.version_free(r_program.version);
	}
	r_program = Program();
}

void InstanceStateRD::compile(Program &r_program, const String &p_code, const String &p_path, uint32_t p_ubo_size, int p_texture_count, const Vector<String> &p_defines) {
	free_program(r_program);
	if (!is_initialized() || p_code.is_empty() || !p_code.contains("instance_state")) {
		return;
	}

	ShaderCompiler::GeneratedCode gen;
	ShaderCompiler::IdentifierActions actions;
	actions.entry_point_stages["instance_state"] = ShaderCompiler::STAGE_COMPUTE;
	bool writes[MAX_PER] = {};
	for (int i = 0; i < 4; i++) {
		actions.usage_flag_pointers["STATE_" + itos(i)] = &writes[i];
	}
	bool writes_cull = false;
	actions.usage_flag_pointers["CULL"] = &writes_cull;
	HashMap<StringName, ShaderLanguage::ShaderNode::Uniform> state_uniforms;
	actions.uniforms = &state_uniforms;

	Error err;
	{
		MutexLock lock(compiler_mutex);
		err = compiler.compile(RSE::SHADER_SPATIAL, p_code, &actions, p_path, gen);
	}
	if (err != OK || !gen.code.has("instance_state")) {
		return; // No instance_state() (the word appears elsewhere), or it failed: vertex() works the values out itself.
	}
	uint32_t per = 0;
	for (uint32_t i = 0; i < MAX_PER; i++) {
		if (writes[i]) {
			per = i + 1;
		}
	}
	if (per == 0 && !writes_cull) {
		return;
	}
	if (gen.uniform_total_size != p_ubo_size || gen.texture_uniforms.size() != p_texture_count) {
		ERR_PRINT("instance_state(): the compute compile's uniform layout differs from the raster one; not used.");
		return;
	}

	HashMap<String, String> code_map;
	code_map["INSTANCE_STATE"] = gen.code["instance_state"];
	r_program.version = shader.version_create();
	gen.defines.append_array(p_defines);
	shader.version_set_compute_code(r_program.version, code_map, gen.uniforms, gen.stage_globals[ShaderCompiler::STAGE_COMPUTE], gen.defines);
	if (!shader.version_is_valid(r_program.version)) {
		free_program(r_program);
		return;
	}
	RID shader_rd = shader.version_get_shader(r_program.version, 0);
	if (shader_rd.is_null()) {
		free_program(r_program);
		return;
	}
	r_program.pipeline = RD::get_singleton()->compute_pipeline_create(shader_rd);
	if (shader.is_variant_enabled(1)) {
		RID batched_rd = shader.version_get_shader(r_program.version, 1);
		if (batched_rd.is_valid()) {
			r_program.pipeline_batched = RD::get_singleton()->compute_pipeline_create(batched_rd);
		}
	}
	r_program.per = per;
	r_program.cull = writes_cull;
	r_program.ubo_size = gen.uniform_total_size;
	r_program.texture_uniforms = gen.texture_uniforms;
	r_program.valid = r_program.pipeline.is_valid();
}

void InstanceStateRD::free_material_set(RID &r_uniform_set) {
	if (r_uniform_set.is_valid() && RD::get_singleton()->uniform_set_is_valid(r_uniform_set)) {
		RD::get_singleton()->free_rid(r_uniform_set);
	}
	r_uniform_set = RID();
}

RID InstanceStateRD::_get_material_set(const Material &p_material) {
	RID &uniform_set = *p_material.uniform_set;
	if (uniform_set.is_null() || !RD::get_singleton()->uniform_set_is_valid(uniform_set)) {
		RID shader_rd = shader.version_get_shader(p_material.program->version, 0);
		uniform_set = p_material.data->create_sibling_uniform_set(p_material.program->texture_uniforms, p_material.program->ubo_size, shader_rd, SET_MATERIAL, true);
	}
	return uniform_set;
}

RID InstanceStateRD::_get_base_uniform_set() {
	if (base_uniform_set.is_valid() && RD::get_singleton()->uniform_set_is_valid(base_uniform_set)) {
		return base_uniform_set;
	}
	MaterialStorage *material_storage = MaterialStorage::get_singleton();
	Vector<RD::Uniform> uniforms;
	RD::Uniform u;
	u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
	u.binding = 2;
	u.append_id(material_storage->global_shader_uniforms_get_storage_buffer());
	uniforms.push_back(u);
	material_storage->samplers_rd_get_default().append_uniforms(uniforms, SAMPLERS_BINDING_FIRST_INDEX);
	base_uniform_set = RD::get_singleton()->uniform_set_create(uniforms, default_shader_rd, SET_BASE);
	return base_uniform_set;
}

void InstanceStateRD::choose(Choice &r_choice, RID p_material) const {
	if (!is_initialized() || p_material.is_null()) {
		return;
	}
	const Material md = material_function(p_material);
	if (md.program == nullptr) {
		return;
	}
	if (r_choice.material.is_null()) {
		r_choice.material = p_material;
	}
	r_choice.per = MAX(r_choice.per, md.program->per);
	r_choice.cull = r_choice.cull || md.program->cull;
}

void InstanceStateRD::choose_from_parts(Choice &r_choice, RID p_mesh) const {
	if (!is_initialized() || r_choice.material.is_valid()) {
		return;
	}
	MeshStorage *mesh_storage = MeshStorage::get_singleton();
	const Program *program = nullptr;
	RID material;
	for (const RID &part : mesh_storage->mesh_get_parts(p_mesh)) {
		const RID part_mesh = mesh_storage->multimesh_get_mesh(part);
		uint32_t surface_count = 0;
		const RID *materials = part_mesh.is_valid() ? mesh_storage->mesh_get_surface_count_and_materials(part_mesh, surface_count) : nullptr;
		for (uint32_t i = 0; materials && i < surface_count; i++) {
			const Program *found = materials[i].is_valid() ? material_function(materials[i]).program : nullptr;
			if (found == nullptr) {
				continue;
			}
			if (program == nullptr) {
				program = found;
				material = materials[i];
			} else if (program != found) {
				r_choice.refused = true;
				return;
			}
		}
	}
	if (program) {
		r_choice.material = material;
		r_choice.per = program->per;
	}
}

bool InstanceStateRD::_begin(const RenderDataRD *p_render_data) {
	dispatches.clear();
	candidates.clear();
	records_left = 0;
	// Off: no state is written, so every vertex() works the values out itself (the A/B baseline).
	const bool on = is_initialized() && p_render_data != nullptr && p_render_data->scene_data != nullptr && GLOBAL_GET_CACHED(bool, "rendering/gpu_driven/instance_state");
	if (!on) {
		perf_feature_add_render(PERF_STATE_RECORDS, 0, RSG::rasterizer->get_frame_number());
		perf_feature_add_render(PERF_STATE_RECORDS_WHOLE, 0, RSG::rasterizer->get_frame_number());
		perf_feature_add_render(PERF_STATE_RECORDS_LEFT, 0, RSG::rasterizer->get_frame_number());
	}
	return on;
}

void InstanceStateRD::_add_candidates(const PagedArray<RenderGeometryInstance *> &p_instances) {
	for (uint32_t i = 0; i < p_instances.size(); i++) {
		candidates.push_back(p_instances[i]);
	}
}

void InstanceStateRD::_gather(GatherRun p_gather_run, uint64_t p_frame) {
	// Thousands of instances, each a few cache misses away: split over the workers.
	const uint32_t run_count = (candidates.size() + RUN - 1) / RUN;
	if (runs.size() < run_count) {
		runs.resize(run_count);
	}
	if (run_count > 1) {
		WorkerThreadPool *pool = WorkerThreadPool::get_singleton();
		pool->wait_for_group_task_completion(pool->add_native_group_task(p_gather_run, this, int(run_count), -1, true));
	} else if (run_count == 1) {
		p_gather_run(this, 0);
	}
	// Once a frame per MultiMesh: a second instance drawing the same MultiMesh elsewhere reads the first one's state.
	MeshStorage *mesh_storage = MeshStorage::get_singleton();
	for (uint32_t run = 0; run < run_count; run++) {
		for (Dispatch &d : runs[run]) {
			d.states = mesh_storage->multimesh_claim_instance_state(d.multimesh, p_frame);
			if (d.states.is_valid()) {
				d.order = dispatches.size();
				dispatches.push_back(d);
			}
		}
	}
}

void InstanceStateRD::_gather_multimesh(RID p_multimesh, RID p_material, const Transform3D &p_transform, const Transform3D &p_prev_transform, LocalVector<Dispatch> &r_dispatches) {
	MeshStorage *mesh_storage = MeshStorage::get_singleton();
	const Material md = material_function(p_material);
	if (md.program == nullptr) {
		return;
	}
	MeshStorage::MultiMeshStateLayout layout;
	if (!mesh_storage->multimesh_get_instance_state_layout(p_multimesh, layout) || layout.count == 0 || layout.per < md.program->per) {
		records_left += MAX(mesh_storage->multimesh_get_instances_to_draw(p_multimesh), 0);
		return;
	}

	Dispatch d;
	Params &p = d.params;
	memset(&p, 0, sizeof(p));
	MaterialStorage::store_transform_transposed_3x4(p_transform, p.model);
	MaterialStorage::store_transform_transposed_3x4(p_prev_transform, p.prev_model);
	p.count = layout.count;
	p.stride = layout.stride;
	p.color_offset = layout.color_offset;
	p.custom_offset = layout.custom_offset;
	p.current_base = layout.current_base;
	p.previous_base = layout.previous_base;
	p.per = layout.per;
	p.cull_offset = layout.cull_offset;
	p.previous = layout.previous ? 1 : 0;
	p.format_2d = layout.format_2d ? 1 : 0;

	d.multimesh = p_multimesh;
	d.material = p_material;
	d.material_data = md;
	d.records = layout.records;
	d.count = layout.count;
	r_dispatches.push_back(d);
}

void InstanceStateRD::_dispatch(const RenderSceneDataRD *p_scene_data, uint64_t p_frame) {
	static const bool stats = OS::get_singleton()->get_environment("BERLENGA_INSTANCE_STATE_STATS") == "1";
	const auto print_held = [&](const String &p_jobs) {
		uint32_t held = 0;
		const uint64_t held_bytes = MeshStorage::get_singleton()->multimesh_get_instance_state_memory(held);
		print_line(vformat("INSTANCE_STATE %s held=%d held_kb=%d", p_jobs, held, held_bytes / 1024));
	};
	if (dispatches.is_empty()) {
		perf_feature_add_render(PERF_STATE_RECORDS, 0, p_frame);
		perf_feature_add_render(PERF_STATE_RECORDS_WHOLE, 0, p_frame);
		perf_feature_add_render(PERF_STATE_RECORDS_LEFT, records_left, p_frame);
		perf_feature_add_render(PERF_STATE_JOBS, 0, p_frame);
		perf_feature_add_render(PERF_STATE_JOBS_BATCHED, 0, p_frame);
		if (stats) {
			print_held("jobs=0");
		}
		return;
	}

	RD *rd = RD::get_singleton();
	MeshStorage *mesh_storage = MeshStorage::get_singleton();

	// Batched (Vulkanised 2026, "GPU driven rendering"): one dispatch per material over a job table instead of one per
	// MultiMesh, which left the GPU idle between ~2 us dispatches of a few hundred records each. Every job starts on a
	// workgroup of its own; a workgroup finds its job by a binary search over the jobs' first workgroups and reaches
	// the MultiMesh's records and states by device address. Off: one dispatch per MultiMesh (the A/B baseline).
	const bool batched = rd->has_feature(RD::SUPPORTS_BUFFER_DEVICE_ADDRESS) && GLOBAL_GET_CACHED(bool, "rendering/gpu_driven/instance_state_batched");
	if (batched) {
		for (Dispatch &d : dispatches) {
			if (!d.material_data.program->pipeline_batched.is_valid()) {
				continue;
			}
			const uint64_t records = rd->buffer_get_device_address(d.records);
			const uint64_t states = rd->buffer_get_device_address(d.states);
			if (records == 0 || states == 0) {
				continue;
			}
			d.params.records_address[0] = uint32_t(records);
			d.params.records_address[1] = uint32_t(records >> 32);
			d.params.states_address[0] = uint32_t(states);
			d.params.states_address[1] = uint32_t(states >> 32);
			d.batched = true;
		}
		struct Sort {
			_FORCE_INLINE_ bool operator()(const Dispatch &a, const Dispatch &b) const {
				if (a.batched != b.batched) {
					return b.batched;
				}
				if (a.material != b.material) {
					return a.material.get_id() < b.material.get_id();
				}
				return a.order < b.order;
			}
		};
		dispatches.sort_custom<Sort>();
		uint32_t group = 0;
		for (uint32_t i = 0; i < dispatches.size(); i++) {
			Dispatch &d = dispatches[i];
			if (!d.batched) {
				continue;
			}
			if (i == 0 || !dispatches[i - 1].batched || dispatches[i - 1].material != d.material) {
				group = 0;
			}
			d.params.first_group = group;
			group += (d.count + 63) / 64;
		}
	}

	const uint32_t needed = dispatches.size();
	if (needed > params_capacity) {
		if (params_buffer.is_valid()) {
			rd->free_rid(params_buffer); // Its uniform set goes with it.
		}
		params_capacity = MAX(needed, params_capacity * 2);
		params_buffer = rd->storage_buffer_create(params_capacity * sizeof(Params));
		rd->set_resource_name(params_buffer, "Instance state params");
		frame_set = RID();
	}
	if (frame_buffer.is_null()) {
		frame_buffer = rd->uniform_buffer_create(sizeof(float) * 36);
		frame_set = RID();
	}
	params_data.resize(needed * sizeof(Params));
	for (uint32_t i = 0; i < needed; i++) {
		memcpy(params_data.ptr() + i * sizeof(Params), &dispatches[i].params, sizeof(Params));
	}
	rd->buffer_update(params_buffer, 0, params_data.size(), params_data.ptr());

	// The times the scene's UBO holds (RenderSceneDataRD::update_ubo()), to the bit: vertex() compares them.
	float frame_data[36] = {};
	MaterialStorage::store_transform(p_scene_data->main_cam_transform, frame_data);
	MaterialStorage::store_transform(p_scene_data->main_cam_transform, frame_data + 16); // The scene's previous main camera is this one.
	float frame_time = p_scene_data->time;
	float prev_time = p_scene_data->time;
	prev_time -= p_scene_data->time_step;
	frame_data[32] = frame_time;
	frame_data[33] = prev_time;
	rd->buffer_update(frame_buffer, 0, sizeof(frame_data), frame_data);

	if (frame_set.is_null() || !rd->uniform_set_is_valid(frame_set)) {
		Vector<RD::Uniform> uniforms;
		RD::Uniform u;
		u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
		u.binding = 0;
		u.append_id(params_buffer);
		uniforms.push_back(u);
		RD::Uniform uf;
		uf.uniform_type = RD::UNIFORM_TYPE_UNIFORM_BUFFER;
		uf.binding = 1;
		uf.append_id(frame_buffer);
		uniforms.push_back(uf);
		frame_set = rd->uniform_set_create(uniforms, default_shader_rd, SET_FRAME);
	}
	RID base_set = _get_base_uniform_set();

	RENDER_TIMESTAMP("Instance State"); // Ends at the next timestamp (Prepare 3D Scene): its GPU cost in --gpu-profile.
	rd->draw_command_begin_label("Instance State");
	RD::ComputeListID compute_list = rd->compute_list_begin();
	RID bound_pipeline;
	const bool states_grouped = mesh_storage->are_instance_states_grouped();
	const auto bind_pipeline = [&](RID p_pipeline) {
		if (p_pipeline != bound_pipeline) {
			rd->compute_list_bind_compute_pipeline(compute_list, p_pipeline);
			bound_pipeline = p_pipeline;
			rd->compute_list_bind_uniform_set(compute_list, base_set, SET_BASE);
			rd->compute_list_bind_uniform_set(compute_list, frame_set, SET_FRAME);
		}
	};
	// For tests: every job is skipped as if its material's uniforms were not uploaded yet. The pictures must not change.
	static const bool skip_all = OS::get_singleton()->get_environment("BERLENGA_INSTANCE_STATE_SKIP") == "1";
	uint32_t stat_dispatches = 0;
	uint32_t stat_batched = 0;
	uint32_t stat_alone = 0;
	uint64_t records = 0;
	uint64_t records_whole = 0; // Those with every vec4 in use: a grass blade keeps its pose and its colour's inputs.
	for (const Dispatch &d : dispatches) {
		records_left += d.count;
	}
	uint32_t i = 0;
	while (i < dispatches.size()) {
		const Dispatch &d = dispatches[i];
		uint32_t end = i + 1;
		if (d.batched) {
			while (end < dispatches.size() && dispatches[end].batched && dispatches[end].material == d.material) {
				end++;
			}
		}
		const Program &program = *d.material_data.program;
		const bool has_material_set = program.ubo_size > 0 || !program.texture_uniforms.is_empty();
		RID material_set = has_material_set ? _get_material_set(d.material_data) : RID();
		if (skip_all || (has_material_set && material_set.is_null())) {
			i = end; // Its uniforms are not uploaded yet: vertex() works the values out this frame.
			continue;
		}

		if (d.batched) {
			bind_pipeline(program.pipeline_batched);
			if (material_set.is_valid()) {
				rd->compute_list_bind_uniform_set(compute_list, material_set, SET_MATERIAL);
			}
			for (uint32_t k = i; k < end; k++) {
				// Reached by address: declared so the frame graph orders the records' upload before and the passes'
				// state reads after.
				rd->compute_list_add_buffer_usage(compute_list, dispatches[k].records, false);
				if (k == i || !states_grouped) {
					rd->compute_list_add_buffer_usage(compute_list, dispatches[k].states, true);
				}
			}
			const Dispatch &last = dispatches[end - 1];
			const uint32_t groups = last.params.first_group + (last.count + 63) / 64;
			static constexpr uint32_t MAX_GROUPS = 65535; // The guaranteed maxComputeWorkGroupCount.
			for (uint32_t base = 0; base < groups; base += MAX_GROUPS) {
				uint32_t push[4] = { i, end - i, base, 0 };
				rd->compute_list_set_push_constant(compute_list, push, sizeof(push));
				rd->compute_list_dispatch(compute_list, MIN(MAX_GROUPS, groups - base), 1, 1);
				stat_dispatches++;
			}
			for (uint32_t k = i; k < end; k++) {
				mesh_storage->multimesh_set_instance_state_written(dispatches[k].multimesh, p_frame);
				records += dispatches[k].count;
				records_whole += program.per == MAX_PER ? dispatches[k].count : 0;
			}
			stat_batched += end - i;
			i = end;
			continue;
		}

		RID mm_set = mesh_storage->multimesh_get_instance_state_compute_set(d.multimesh, default_shader_rd, SET_MULTIMESH);
		if (mm_set.is_null()) {
			i = end;
			continue;
		}
		bind_pipeline(program.pipeline);
		rd->compute_list_bind_uniform_set(compute_list, mm_set, SET_MULTIMESH);
		if (material_set.is_valid()) {
			rd->compute_list_bind_uniform_set(compute_list, material_set, SET_MATERIAL);
		}
		uint32_t push[4] = { i, 0, 0, 0 };
		rd->compute_list_set_push_constant(compute_list, push, sizeof(push));
		rd->compute_list_dispatch_threads(compute_list, d.count, 1, 1);
		mesh_storage->multimesh_set_instance_state_written(d.multimesh, p_frame);
		records += d.count;
		records_whole += program.per == MAX_PER ? d.count : 0;
		stat_dispatches++;
		stat_alone++;
		i = end;
	}
	rd->compute_list_end();
	mesh_storage->multimesh_clear_unwritten_states();
	perf_feature_add_render(PERF_STATE_RECORDS, records, p_frame);
	perf_feature_add_render(PERF_STATE_RECORDS_WHOLE, records_whole, p_frame);
	perf_feature_add_render(PERF_STATE_RECORDS_LEFT, records_left - records, p_frame);
	perf_feature_add_render(PERF_STATE_JOBS, stat_batched + stat_alone, p_frame);
	perf_feature_add_render(PERF_STATE_JOBS_BATCHED, stat_batched, p_frame);
	if (stats) {
		print_held(vformat("jobs=%d batched=%d dispatches=%d records=%d left=%d", dispatches.size(), stat_batched, stat_dispatches, records, uint64_t(records_left) - records));
	}
	rd->draw_command_end_label();
}
