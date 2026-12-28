/**************************************************************************/
/*  cluster_compact_rd.h                                                  */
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

#include "core/math/projection.h"
#include "core/math/transform_3d.h"
#include "core/templates/local_vector.h"
#include "servers/rendering/renderer_rd/shaders/forward_mobile/cluster_compact.glsl.gen.h"

// Heavy meshes on the Mobile renderer (docs/ideas/mobile-cluster-culling.md): of a mesh with clusters (MeshStorage,
// docs/ideas/gpu-driven-plants.md, steps 5a and 5c) only those a view needs are drawn, gathered by a compute pass into one
// index buffer and drawn by one indirect draw per surface.
class ClusterCompactRD {
	// cluster_compact.glsl's Job.
	struct JobRD {
		float node[12];
		float planes[6][4];
		float eye[4];
		float lod_eye[4];
		uint32_t cluster_count;
		uint32_t visible_offset;
		uint32_t plane_count;
		uint32_t flags;
		float lod_threshold;
		float lod_floor;
		uint32_t pad[2];
	};
	static_assert(sizeof(JobRD) == 208);

	struct PushConstant {
		uint32_t job;
		uint32_t job_end;
		uint32_t capacity;
		uint32_t visible_offset;
	};

	enum Mode {
		MODE_CULL,
		MODE_ALLOCATE,
		MODE_COPY,
		MODE_MAX,
	};

	static constexpr uint32_t COMMAND_UINTS = 13; // the gathered draw, the whole mesh's, the copy's workgroups
	static constexpr uint32_t STATE_HEADER_UINTS = 4;
	static constexpr uint32_t STATE_JOB_UINTS = 4;
	static constexpr uint32_t VISIBLE_UINTS = 2;
	// The gathered indices of a frame: a third of a million triangles at first, then what the frames before needed, up to
	// eight million (32 MB). What does not fit is drawn whole. Halved or less when a period of viewports needed that little.
	static constexpr uint32_t INDICES_MIN = 1u << 20;
	static constexpr uint32_t INDICES_MAX = 1u << 23;
	static constexpr uint32_t SHRINK_PERIOD = 600;

	static ClusterCompactRD *singleton;

	ClusterCompactShaderRD shader;
	RID shader_version;
	RID pipelines[MODE_MAX];

	RID job_buffer;
	RID state_buffer;
	RID visible_buffer;
	RID command_buffer;
	RID gathered_buffer;
	RID gathered_array;
	RID frame_sets[MODE_MAX];

	uint32_t job_capacity = 0;
	uint32_t visible_capacity = 0;
	uint32_t index_capacity = 0;
	uint32_t job_needed = 0;
	uint32_t visible_needed = 0;
	uint32_t index_needed = 0; // the most any viewport took in this period, as the GPU counted it some frames later
	uint32_t index_period = 0; // viewports drawn in it

	struct Source {
		RID pack; // ClusterPack
		bool shadow = false;
		bool guessed = false; // nobody declared how far its material moves a vertex
	};
	LocalVector<JobRD> jobs;
	LocalVector<Source> sources;
	LocalVector<uint32_t> whole_indices;
	uint32_t visible_used = 0;
	uint32_t jobs_dispatched = 0;

	JobRD view = {};
	bool view_valid = false;
	bool view_shadow = false;
	bool view_cones = false;

	static void _state_read(const Vector<uint8_t> &p_data);
	void _print_stats();
	void _free_buffers();

public:
	// A frame's jobs start over, the buffers grown to what the last frames needed.
	void begin();
	// p_eye: the main camera, which details are measured from in every view; p_floor: a cascade's floor on that distance.
	void set_view(const Projection &p_projection, const Transform3D &p_transform, bool p_shadow, bool p_cones, const Vector3 &p_eye, float p_multiplier, float p_threshold, float p_floor);
	void clear_view() { view_valid = false; }
	bool has_view() const { return view_valid; }
	bool is_shadow_view() const { return view_shadow; }

	// p_surface: the MeshStorage surface the view draws, at p_lod_index where it is drawn whole. p_margin: how far its
	// material may move a vertex, in metres (guessed: for want of a declaration). Returns the job + 1, or 0: drawn as ever.
	uint32_t add(void *p_surface, uint32_t p_lod_index, const Transform3D &p_transform, float p_margin, bool p_margin_guessed, bool p_back_faces_culled, bool p_lod, float p_lod_bias);
	void dispatch();
	// Binds the gathered indices and draws them, then the mesh whole, at most one of which has an instance.
	void draw(RD::DrawListID p_list, uint32_t p_job, RID p_whole_index_array);

	ClusterCompactRD();
	~ClusterCompactRD();
};
