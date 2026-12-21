/**************************************************************************/
/*  page_clas_records.h                                                   */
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

#include "core/templates/local_vector.h"
#include "servers/rendering/renderer_rd/shaders/page_clas_records.glsl.gen.h"
#include "servers/rendering/rendering_device.h"

// Triangle cluster build records of streamed groups written on the GPU from their resident pages
// (docs/ideas/geometry-streaming-pool.md "Step 5d"; vk_lod_clusters writes its CLAS build infos the same way in
// stream_update_scene.comp.glsl). The host sends one 64-byte job per loaded group instead of a driver record per
// cluster; page_clas_records.glsl copies the driver's prototype record and patches the cluster ID (from the surface's
// hit table), the counts and the page addresses (RD::ClusterTriangleRecordLayout says where they sit).
class PageClasRecords {
public:
	struct Job {
		uint64_t page_address = 0;
		uint32_t cluster_count = 0; // At most 32 a workgroup loops over; any count works.
		uint32_t first_record = 0; // In this write's records.
		uint64_t table_address = 0; // The surface's hit table: row 1 + source cluster, x = its first triangle.
		uint32_t first_cluster_offset = 0; // Bytes from the page start to the group's first PageCluster.
		uint32_t positions_offset = 0; // Bytes from the page start to its position stream (float3, or the block table).
		// Quantized pages: the positions buffer's device address and the job's first vertex there; the clusters'
		// positions are decoded into it (vertex counts summed in cluster order) and the records point there.
		uint64_t positions_address = 0;
		uint32_t first_position_vertex = 0;
		uint32_t quantized = 0;
		// The surface's opacity micromap over its hierarchy's triangles (docs/ideas/cluster-opacity-micromaps.md), 0
		// for none, and its index buffer's address: a cluster's indices start at its first triangle (its cluster ID).
		uint64_t opacity_micromap_address = 0;
		uint64_t opacity_micromap_index_address = 0;
	};
	static_assert(sizeof(Job) == 64);

	bool initialize(RenderingDevice *p_rd);
	void finalize();
	bool is_initialized() const { return rd != nullptr; }
	uint32_t get_record_size() const { return layout.size; }
	// Writes the jobs' records at p_records + p_records_offset (a multiple of 4), job.first_record records in, and the
	// decoded positions of quantized jobs into p_positions (whose address the jobs hold; may be null without them).
	// The RenderingDevice graph orders it before builds that read p_records.
	void write(const LocalVector<Job> &p_jobs, RID p_records, uint64_t p_records_offset, RID p_positions = RID());

	// BERLENGA_PAGE_CLAS_RECORDS_SELFTEST=1: fake pages in a real buffer, records from the GPU compared byte for byte
	// with cluster_encode_triangles() on the host. Runs without cluster acceleration structures (lavapipe).
	static bool self_test(RenderingDevice *p_rd);

	~PageClasRecords() { finalize(); }

private:
	struct PushConstant {
		uint32_t job_count;
		uint32_t record_words;
		uint32_t cluster_id_word;
		uint32_t counts_word;
		uint32_t triangle_count_shift;
		uint32_t vertex_count_shift;
		uint32_t index_address_word;
		uint32_t vertex_address_word;
		uint32_t records_first_word;
		uint32_t omm_address_word; // 0: the layout has no micromap fields.
		uint32_t omm_index_address_word;
		uint32_t pad;
	};
	static_assert(sizeof(PushConstant) == 48);

	RenderingDevice *rd = nullptr;
	RD::ClusterTriangleRecordLayout layout;
	PageClasRecordsShaderRD shader;
	RID shader_version;
	RID shader_rid;
	RID pipeline;
	RID prototype;
	RID jobs_buffer;
	uint64_t jobs_capacity = 0;
	RID uniform_set;
	RID uniform_set_records;
	RID uniform_set_positions;
	RID no_positions; // Bound when a write has no quantized jobs.
};
