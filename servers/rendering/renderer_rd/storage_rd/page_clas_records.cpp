/**************************************************************************/
/*  page_clas_records.cpp                                                 */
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

#include "page_clas_records.h"

#include "core/os/os.h"
#include "servers/rendering/storage/geometry_page_builder.h"

#include <cstring>

bool PageClasRecords::initialize(RenderingDevice *p_rd) {
	ERR_FAIL_NULL_V(p_rd, false);
	finalize();
	const RD::ClusterTriangleRecordLayout l = p_rd->cluster_get_triangle_record_layout();
	if (l.size == 0 || l.size > 64 || l.size % 4 != 0 || !p_rd->has_feature(RD::SUPPORTS_BUFFER_DEVICE_ADDRESS)) {
		return false;
	}
	rd = p_rd;
	layout = l;
	// The prototype: everything a page record has in common (8-bit indices, float3 positions 12 bytes apart, one
	// any-hit per triangle as the template loads); cluster ID, counts and addresses 0, patched per cluster.
	RD::ClusterTriangleRecord record;
	record.index_size = 1;
	record.vertex_stride = 12;
	record.geometry_flags.set_flag(RD::ACCELERATION_STRUCTURE_GEOMETRY_NO_DUPLICATE_ANY_HIT_INVOCATION_BIT);
	uint8_t bytes[64] = {};
	rd->cluster_encode_triangles(record, bytes);
	prototype = rd->storage_buffer_create(64, Span<uint8_t>(bytes, 64));
	rd->set_resource_name(prototype, "Page CLAS record prototype");
	no_positions = rd->storage_buffer_create(16);
	rd->set_resource_name(no_positions, "Page CLAS record positions (none)");

	Vector<String> modes;
	modes.push_back("");
	shader.initialize(modes);
	shader_version = shader.version_create();
	shader_rid = shader.version_get_shader(shader_version, 0);
	pipeline = rd->compute_pipeline_create(shader_rid);
	return pipeline.is_valid();
}

void PageClasRecords::finalize() {
	if (rd == nullptr) {
		return;
	}
	if (uniform_set.is_valid() && rd->uniform_set_is_valid(uniform_set)) {
		rd->free_rid(uniform_set);
	}
	for (RID *rid : { &jobs_buffer, &prototype, &no_positions }) {
		if (rid->is_valid()) {
			rd->free_rid(*rid);
		}
		*rid = RID();
	}
	if (shader_version.is_valid()) {
		shader.version_free(shader_version); // Frees the pipeline with the shader.
	}
	uniform_set = RID();
	uniform_set_records = RID();
	uniform_set_positions = RID();
	shader_version = RID();
	shader_rid = RID();
	pipeline = RID();
	jobs_capacity = 0;
	rd = nullptr;
}

void PageClasRecords::write(const LocalVector<Job> &p_jobs, RID p_records, uint64_t p_records_offset, RID p_positions) {
	ERR_FAIL_NULL(rd);
	ERR_FAIL_COND(p_records_offset % 4 != 0 || p_records_offset / 4 > UINT32_MAX);
	if (p_jobs.is_empty()) {
		return;
	}
	const uint64_t bytes = uint64_t(p_jobs.size()) * sizeof(Job);
	if (jobs_buffer.is_null() || jobs_capacity < bytes) {
		if (uniform_set.is_valid() && rd->uniform_set_is_valid(uniform_set)) {
			rd->free_rid(uniform_set);
		}
		uniform_set = RID();
		if (jobs_buffer.is_valid()) {
			rd->free_rid(jobs_buffer);
		}
		jobs_capacity = MAX(bytes + bytes / 2, uint64_t(sizeof(Job) * 64));
		jobs_buffer = rd->storage_buffer_create(uint32_t(jobs_capacity));
		rd->set_resource_name(jobs_buffer, "Page CLAS record jobs");
	}
	rd->buffer_update(jobs_buffer, 0, uint32_t(bytes), p_jobs.ptr());
	const RID positions = p_positions.is_valid() ? p_positions : no_positions;
	if (uniform_set.is_null() || !rd->uniform_set_is_valid(uniform_set) || uniform_set_records != p_records || uniform_set_positions != positions) {
		if (uniform_set.is_valid() && rd->uniform_set_is_valid(uniform_set)) {
			rd->free_rid(uniform_set);
		}
		LocalVector<RD::Uniform> uniforms;
		const RID buffers[] = { jobs_buffer, p_records, prototype, positions };
		for (uint32_t i = 0; i < 4; i++) {
			RD::Uniform u;
			u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
			u.binding = i;
			u.append_id(buffers[i]);
			uniforms.push_back(u);
		}
		uniform_set = rd->uniform_set_create(uniforms, shader_rid, 0);
		uniform_set_records = p_records;
		uniform_set_positions = positions;
	}
	PushConstant push = {};
	push.job_count = p_jobs.size();
	push.record_words = layout.size / 4;
	push.cluster_id_word = layout.cluster_id_offset / 4;
	push.counts_word = layout.counts_offset / 4;
	push.triangle_count_shift = layout.triangle_count_shift;
	push.vertex_count_shift = layout.vertex_count_shift;
	push.index_address_word = layout.index_address_offset / 4;
	push.vertex_address_word = layout.vertex_address_offset / 4;
	push.records_first_word = uint32_t(p_records_offset / 4);
	push.omm_address_word = layout.opacity_micromap_address_offset / 4;
	push.omm_index_address_word = layout.opacity_micromap_index_address_offset / 4;
	RD::ComputeListID list = rd->compute_list_begin();
	rd->compute_list_bind_compute_pipeline(list, pipeline);
	rd->compute_list_bind_uniform_set(list, uniform_set, 0);
	rd->compute_list_set_push_constant(list, &push, sizeof(push));
	rd->compute_list_dispatch(list, p_jobs.size(), 1, 1);
	rd->compute_list_end();
}

bool PageClasRecords::self_test(RenderingDevice *p_rd) {
	ERR_FAIL_NULL_V(p_rd, false);
	PageClasRecords writer;
	if (!writer.initialize(p_rd)) {
		print_line("PAGE_CLAS_RECORDS_SELFTEST skipped: no triangle record layout or no device addresses.");
		return true;
	}
	const uint32_t record_size = writer.get_record_size();
	// One fake page: a header area, 40 PageClusters (two groups: 33 and 7, so a workgroup loops), positions after.
	const uint32_t page_bytes = 128 * 1024;
	const uint32_t clusters_offset = 80;
	const uint32_t positions_offset = 4096;
	const uint32_t cluster_count = 40;
	LocalVector<uint32_t> page;
	page.resize(page_bytes / 4);
	memset(page.ptr(), 0, page_bytes);
	uint32_t vertex_at = 0;
	for (uint32_t c = 0; c < cluster_count; c++) {
		uint32_t *pc = page.ptr() + (clusters_offset + c * 32) / 4;
		const uint32_t vertices = 1 + (c * 37) % 128;
		const uint32_t triangles = 1 + (c * 53) % 128;
		pc[0] = (c * 7) % cluster_count; // Source cluster.
		pc[1] = 64 * 1024 + c * 384; // Index offset.
		pc[2] = vertex_at | ((vertices - 1) << 16) | ((triangles - 1) << 24);
		vertex_at += vertices;
	}
	// The hit table: row 0 the count, row 1 + k: first triangle of cluster k.
	LocalVector<uint32_t> table;
	table.resize(4 + cluster_count * 4);
	memset(table.ptr(), 0, table.size() * 4);
	table[0] = cluster_count;
	for (uint32_t k = 0; k < cluster_count; k++) {
		table[4 + k * 4] = 1000 + k * 129;
	}
	auto make = [&](const void *p_data, uint32_t p_bytes) {
		return p_rd->storage_buffer_create(p_bytes, Span<uint8_t>(static_cast<const uint8_t *>(p_data), p_bytes), 0, RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT);
	};
	const RID page_buffer = make(page.ptr(), page_bytes);
	const RID table_buffer = make(table.ptr(), table.size() * 4);
	const uint64_t page_address = p_rd->buffer_get_device_address(page_buffer);
	const uint64_t table_address = p_rd->buffer_get_device_address(table_buffer);
	const uint32_t records_offset = 256;
	const RID records = p_rd->storage_buffer_create(records_offset + cluster_count * record_size);

	LocalVector<Job> jobs;
	Job a;
	a.page_address = page_address;
	a.cluster_count = 33;
	a.first_record = 0;
	a.table_address = table_address;
	a.first_cluster_offset = clusters_offset;
	a.positions_offset = positions_offset;
	jobs.push_back(a);
	Job b = a;
	b.cluster_count = 7;
	b.first_record = 33;
	b.first_cluster_offset = clusters_offset + 33 * 32;
	// A surface with a micromap over its hierarchy (fake addresses: only the records are compared).
	b.opacity_micromap_address = 0x0000123456789A00ull;
	b.opacity_micromap_index_address = 0x00000020FFFFFF00ull; // Low word carries into the high one.
	jobs.push_back(b);
	writer.write(jobs, records, records_offset);
	const Vector<uint8_t> got = p_rd->buffer_get_data(records);

	uint32_t errors = 0;
	for (uint32_t c = 0; c < cluster_count; c++) {
		const uint32_t *pc = page.ptr() + (clusters_offset + c * 32) / 4;
		RD::ClusterTriangleRecord record;
		record.cluster_id = table[4 + pc[0] * 4];
		record.triangle_count = (pc[2] >> 24) + 1;
		record.vertex_count = ((pc[2] >> 16) & 0xFF) + 1;
		record.index_size = 1;
		record.index_address = page_address + pc[1];
		record.vertex_address = page_address + positions_offset + uint64_t(pc[2] & 0xFFFF) * 12;
		record.vertex_stride = 12;
		record.geometry_flags.set_flag(RD::ACCELERATION_STRUCTURE_GEOMETRY_NO_DUPLICATE_ANY_HIT_INVOCATION_BIT);
		if (c >= 33 && writer.layout.opacity_micromap_address_offset != 0) {
			record.opacity_micromap_address = b.opacity_micromap_address;
			record.opacity_micromap_index_address = b.opacity_micromap_index_address + uint64_t(record.cluster_id) * 4;
		}
		uint8_t want[64] = {};
		p_rd->cluster_encode_triangles(record, want);
		if (memcmp(want, got.ptr() + records_offset + c * record_size, record_size) != 0) {
			errors++;
		}
	}

	// A quantized page (format 3): 6 clusters, blocks with mixed widths (0 and 21 bits included), decoded on the GPU
	// into a positions buffer; compared with GeometryPageBuilder::read_quantized_positions() and the records'
	// vertex addresses with each cluster's place there.
	const uint32_t q_clusters = 6;
	LocalVector<uint32_t> qpage;
	qpage.resize(page_bytes / 4);
	memset(qpage.ptr(), 0, page_bytes);
	GeometryPageBuilder::PageHeader header;
	header.cluster_count = q_clusters;
	header.stream_count = 1;
	header.clusters_offset = clusters_offset;
	header.stream_offsets[0] = positions_offset;
	header.stream_strides[0] = 0;
	header.size = page_bytes;
	header.quantized = 1;
	header.position_precision = 15;
	memcpy(qpage.ptr(), &header, sizeof(header));
	const uint32_t widths[q_clusters][3] = { { 5, 7, 9 }, { 0, 3, 0 }, { 21, 21, 21 }, { 1, 1, 1 }, { 12, 0, 17 }, { 8, 8, 8 } };
	uint32_t block_at = 8192;
	uint32_t seed = 12345;
	for (uint32_t c = 0; c < q_clusters; c++) {
		uint32_t *pc = qpage.ptr() + (clusters_offset + c * 32) / 4;
		const uint32_t vertices = 1 + (c * 91 + 17) % 256;
		pc[0] = c; // Source cluster.
		pc[1] = 64 * 1024 + c * 384;
		pc[2] = ((vertices - 1) << 16) | ((c % 4) << 24);
		qpage[positions_offset / 4 + c] = block_at;
		uint32_t *block = qpage.ptr() + block_at / 4;
		block[0] = uint32_t(-int32_t(1000 + c * 77));
		block[1] = 5000 + c;
		block[2] = uint32_t(-int32_t(1 << 20));
		block[3] = widths[c][0] | (widths[c][1] << 5) | (widths[c][2] << 10);
		const uint32_t words = (vertices * (widths[c][0] + widths[c][1] + widths[c][2]) + 31) / 32 + 1;
		for (uint32_t w = 0; w < words; w++) {
			seed = seed * 1664525u + 1013904223u;
			block[4 + w] = seed;
		}
		block_at += (4 + words) * 4;
	}
	const RID qpage_buffer = make(qpage.ptr(), page_bytes);
	const uint64_t qpage_address = p_rd->buffer_get_device_address(qpage_buffer);
	const uint32_t first_vertex = 3; // The job's place in the positions buffer.
	const uint32_t positions_bytes = (first_vertex + q_clusters * 256) * 12;
	const RID positions = p_rd->storage_buffer_create(positions_bytes, Span<uint8_t>(), 0, RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT);
	const uint64_t positions_address = p_rd->buffer_get_device_address(positions);
	const RID qrecords = p_rd->storage_buffer_create(q_clusters * record_size);
	LocalVector<Job> qjobs;
	Job qj;
	qj.page_address = qpage_address;
	qj.cluster_count = q_clusters;
	qj.table_address = table_address;
	qj.first_cluster_offset = clusters_offset;
	qj.positions_offset = positions_offset;
	qj.positions_address = positions_address;
	qj.first_position_vertex = first_vertex;
	qj.quantized = 1;
	qjobs.push_back(qj);
	writer.write(qjobs, qrecords, 0, positions);
	const Vector<uint8_t> qgot = p_rd->buffer_get_data(qrecords);
	const Vector<uint8_t> qpos = p_rd->buffer_get_data(positions);
	uint32_t q_errors = 0;
	uint32_t base = first_vertex;
	LocalVector<float> want_xyz;
	for (uint32_t c = 0; c < q_clusters; c++) {
		const uint32_t *pc = qpage.ptr() + (clusters_offset + c * 32) / 4;
		if (!GeometryPageBuilder::read_quantized_positions(reinterpret_cast<const uint8_t *>(qpage.ptr()), page_bytes, c, want_xyz) || memcmp(want_xyz.ptr(), qpos.ptr() + uint64_t(base) * 12, want_xyz.size() * 4) != 0) {
			q_errors++;
		}
		RD::ClusterTriangleRecord record;
		record.cluster_id = table[4 + pc[0] * 4];
		record.triangle_count = (pc[2] >> 24) + 1;
		record.vertex_count = ((pc[2] >> 16) & 0xFF) + 1;
		record.index_size = 1;
		record.index_address = qpage_address + pc[1];
		record.vertex_address = positions_address + uint64_t(base) * 12;
		record.vertex_stride = 12;
		record.geometry_flags.set_flag(RD::ACCELERATION_STRUCTURE_GEOMETRY_NO_DUPLICATE_ANY_HIT_INVOCATION_BIT);
		uint8_t want[64] = {};
		p_rd->cluster_encode_triangles(record, want);
		if (memcmp(want, qgot.ptr() + c * record_size, record_size) != 0) {
			q_errors++;
		}
		base += record.vertex_count;
	}
	p_rd->free_rid(qrecords);
	p_rd->free_rid(positions);
	p_rd->free_rid(qpage_buffer);
	p_rd->free_rid(records);
	p_rd->free_rid(table_buffer);
	p_rd->free_rid(page_buffer);
	print_line(vformat("PAGE_CLAS_RECORDS_SELFTEST records=%d record_size=%d errors=%d quantized_clusters=%d quantized_vertices=%d quantized_errors=%d", int(cluster_count), int(record_size), int(errors), int(q_clusters), int(base - first_vertex), int(q_errors)));
	return errors == 0 && q_errors == 0;
}
