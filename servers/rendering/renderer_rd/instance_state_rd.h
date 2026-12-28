/**************************************************************************/
/*  instance_state_rd.h                                                   */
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

#pragma once

#include "servers/rendering/renderer_rd/shaders/forward_clustered/instance_state.glsl.gen.h"
#include "servers/rendering/renderer_rd/storage_rd/material_storage.h"
#include "servers/rendering/renderer_rd/storage_rd/render_data_rd.h"
#include "servers/rendering/renderer_scene_render.h"
#include "servers/rendering/shader_compiler.h"

#include <atomic>

namespace RendererRD {

// The instance state pass (docs/ideas/gpu-driven-plants.md), shared by Forward+ and Mobile: a spatial shader's
// instance_state(), compiled a second time into the compute template instance_state.glsl and run once per MultiMesh
// record per frame, for this frame and the previous one. Every pass's vertex() reads what it wrote.
class InstanceStateRD {
public:
	static constexpr uint32_t MAX_PER = 4; // STATE_0 to STATE_3.

	// A shader's instance_state(). Not valid when it has none.
	struct Program {
		bool valid = false;
		RID version;
		RID pipeline;
		RID pipeline_batched; // INSTANCE_STATE_BATCHED: every MultiMesh of the material in one dispatch.
		uint32_t per = 0; // STATE_n written: vec4s per record, at most MAX_PER
		bool cull = false; // writes CULL
		uint32_t ubo_size = 0;
		Vector<ShaderCompiler::GeneratedCode::Texture> texture_uniforms;
	};

	// A material as the pass runs it. The material keeps the uniform set (made on first use) and frees it when its
	// parameters change (free_material_set()).
	struct Material {
		MaterialStorage::MaterialData *data = nullptr;
		const Program *program = nullptr; // null: its shader has no instance_state()
		RID *uniform_set = nullptr;
	};
	typedef Material (*MaterialFunction)(RID p_material); // the renderer's material types

	// Which material runs its instance_state() for a MultiMesh, and what its buffer has to hold: the first material with
	// one, and the most vec4s any of them reads.
	struct Choice {
		RID material;
		uint32_t per = 0;
		bool cull = false;
		bool refused = false; // choose_from_parts(): parts of two shaders
	};

private:
	enum {
		SET_BASE = 0, // samplers, global shader uniforms
		SET_MULTIMESH = 1, // records, state
		SET_FRAME = 2, // dispatch parameters, frame
		SET_MATERIAL = 3,
		SAMPLERS_BINDING_FIRST_INDEX = 3,
	};

	// DispatchParams in instance_state.glsl.
	struct Params {
		float model[12];
		float prev_model[12];
		uint32_t count;
		uint32_t stride;
		uint32_t color_offset;
		uint32_t custom_offset;
		uint32_t current_base;
		uint32_t previous_base;
		uint32_t per;
		uint32_t format_2d;
		uint32_t records_address[2]; // Batched only (rendering/gpu_driven/instance_state_batched).
		uint32_t states_address[2];
		uint32_t first_group; // The job's first workgroup in its batch.
		uint32_t cull_offset; // vec4 where the CULL flags start in the states
		uint32_t previous; // 1: the previous frame's half is written too
		uint32_t pad;
	};
	static_assert(sizeof(Params) == 160);
	struct Dispatch {
		RID multimesh;
		RID material;
		Material material_data;
		RID records;
		RID states;
		uint32_t count = 0;
		uint32_t order = 0; // Gather order: ties in the batched sort.
		bool batched = false;
		Params params;
	};

	MaterialFunction material_function = nullptr;
	Mutex compiler_mutex;
	ShaderCompiler compiler;
	InstanceStateShaderRD shader;
	RID default_version; // For the layouts of the sets shared by every version.
	RID default_shader_rd;
	RID base_uniform_set;

	LocalVector<Dispatch> dispatches;
	// The instances whose state may be needed, and the dispatches a worker found in each run of them.
	LocalVector<const RenderGeometryInstance *> candidates;
	LocalVector<LocalVector<Dispatch>> runs;
	std::atomic<uint64_t> records_left{ 0 }; // PERF_STATE_RECORDS_LEFT: records whose state does not run this frame.
	LocalVector<uint8_t> params_data;
	RID params_buffer;
	uint32_t params_capacity = 0;
	RID frame_buffer;
	RID frame_set;

	RID _get_base_uniform_set();
	RID _get_material_set(const Material &p_material);
	bool _begin(const RenderDataRD *p_render_data);
	static constexpr uint32_t RUN = 512;
	typedef void (*GatherRun)(void *p_self, uint32_t p_run);
	void _add_candidates(const PagedArray<RenderGeometryInstance *> &p_instances);
	void _gather(GatherRun p_gather_run, uint64_t p_frame);
	// Adds the dispatch a MultiMesh would need. Run by several workers at once: it writes to r_dispatches only.
	void _gather_multimesh(RID p_multimesh, RID p_material, const Transform3D &p_transform, const Transform3D &p_prev_transform, LocalVector<Dispatch> &r_dispatches);
	void _dispatch(const RenderSceneDataRD *p_scene_data, uint64_t p_frame);

	template <typename GeometryInstance>
	static void _gather_run(void *p_self, uint32_t p_run) {
		InstanceStateRD *self = static_cast<InstanceStateRD *>(p_self);
		LocalVector<Dispatch> &found = self->runs[p_run];
		found.clear();
		const uint32_t end = MIN((p_run + 1) * RUN, self->candidates.size());
		for (uint32_t i = p_run * RUN; i < end; i++) {
			const GeometryInstance *instance = static_cast<const GeometryInstance *>(self->candidates[i]);
			if (instance->data->base_type != RSE::INSTANCE_MULTIMESH) {
				continue;
			}
			if (instance->instance_state_refused) {
				self->records_left += instance->instance_count;
			} else if (instance->instance_state_material.is_valid()) {
				self->_gather_multimesh(instance->data->base, instance->instance_state_material, instance->transform, instance->prev_transform, found);
			}
		}
	}

public:
	void initialize(MaterialFunction p_material_function);
	bool is_initialized() const { return default_shader_rd.is_valid(); }
	void free();

	// Compiles p_code's instance_state() into r_program. Uniforms keep the order and offsets of the raster compile, whose
	// uniform buffer size and texture count these are, so the material's uniform buffer and textures are shared.
	void compile(Program &r_program, const String &p_code, const String &p_path, uint32_t p_ubo_size, int p_texture_count, const Vector<String> &p_defines = Vector<String>());
	void free_program(Program &r_program);
	static void free_material_set(RID &r_uniform_set);

	void choose(Choice &r_choice, RID p_material) const;
	// For a mesh none of whose own materials has a state (a tree's wood under instanced shoots): its parts' material runs
	// it for the record, if they all share one shader, as a state means what its own shader wrote. Its CULL flags are about
	// the part, not the record, and stay unused.
	void choose_from_parts(Choice &r_choice, RID p_mesh) const;

	// Runs instance_state() for every MultiMesh this frame's raster passes draw that has one, once a frame each. Called
	// before the first pass of each view's render.
	template <typename GeometryInstance>
	void update(const RenderDataRD *p_render_data, uint64_t p_frame) {
		if (!_begin(p_render_data)) {
			return;
		}
		if (p_render_data->instances) {
			_add_candidates(*p_render_data->instances);
		}
		for (int s = 0; s < p_render_data->render_shadow_count; s++) {
			_add_candidates(p_render_data->render_shadows[s].instances);
			_add_candidates(p_render_data->render_shadows[s].dynamic_instances);
			_add_candidates(p_render_data->render_shadows[s].mover_instances);
		}
		_gather(_gather_run<GeometryInstance>, p_frame);
		_dispatch(p_render_data->scene_data, p_frame);
	}

	// The same for p_instances alone, whatever this frame has not written yet: those a traced frame runs vertex() on.
	template <typename GeometryInstance>
	void update(const RenderDataRD *p_render_data, const LocalVector<const RenderGeometryInstance *> &p_instances, uint64_t p_frame) {
		if (!_begin(p_render_data)) {
			return;
		}
		candidates = p_instances;
		_gather(_gather_run<GeometryInstance>, p_frame);
		_dispatch(p_render_data->scene_data, p_frame);
	}
};

} // namespace RendererRD
