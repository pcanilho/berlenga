/**************************************************************************/
/*  test_geometry_page_builder.cpp                                        */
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

#include "tests/test_macros.h"

TEST_FORCE_LINK(test_geometry_page_builder)

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/os/os.h"
#include "core/math/random_pcg.h"
#include "servers/rendering/storage/geometry_page_builder.h"
#include "servers/rendering/storage/geometry_page_file.h"

namespace TestGeometryPageBuilder {

using B = GeometryPageBuilder;

// A strip of quads: vertex i has a float3 position and a 4-byte attribute; cluster c holds quad c (two triangles).
struct Mesh {
	LocalVector<float> positions;
	LocalVector<uint32_t> attributes;
	LocalVector<uint32_t> indices;
};

static Mesh make_strip(uint32_t p_quads) {
	Mesh mesh;
	for (uint32_t i = 0; i <= p_quads; i++) {
		for (uint32_t j = 0; j < 2; j++) {
			mesh.positions.push_back(float(i));
			mesh.positions.push_back(float(j));
			mesh.positions.push_back(0.5f * float(i * j));
			mesh.attributes.push_back(0xA0000000u + i * 2 + j);
		}
	}
	for (uint32_t q = 0; q < p_quads; q++) {
		const uint32_t a = q * 2, b = q * 2 + 1, c = q * 2 + 2, d = q * 2 + 3;
		const uint32_t tris[6] = { a, c, b, b, c, d };
		for (uint32_t t : tris) {
			mesh.indices.push_back(t);
		}
	}
	return mesh;
}

static B::Input make_input(const Mesh &p_mesh, uint32_t p_quads, uint32_t p_clusters_per_group, uint32_t p_root_groups, uint32_t p_page_size) {
	B::Input input;
	input.page_size = p_page_size;
	input.vertex_count = p_mesh.positions.size() / 3;
	input.streams.push_back({ reinterpret_cast<const uint8_t *>(p_mesh.positions.ptr()), 12 });
	input.streams.push_back({ reinterpret_cast<const uint8_t *>(p_mesh.attributes.ptr()), 4 });
	input.indices = p_mesh.indices.ptr();
	for (uint32_t q = 0; q < p_quads; q++) {
		input.cluster_first_index.push_back(q * 6);
		input.cluster_index_count.push_back(6);
	}
	const uint32_t groups = p_quads / p_clusters_per_group;
	input.group_parent_offsets.push_back(0);
	for (uint32_t g = 0; g < groups; g++) {
		input.group_first_cluster.push_back(g * p_clusters_per_group);
		input.group_cluster_count.push_back(p_clusters_per_group);
		if (g >= p_root_groups) {
			input.group_parents.push_back((g - 1) / 2); // A binary tree over the groups, coarse first.
		}
		input.group_parent_offsets.push_back(input.group_parents.size());
	}
	return input;
}

TEST_CASE("[GeometryPageBuilder] Pages give back every cluster's triangles byte for byte") {
	const uint32_t quads = 512;
	const Mesh mesh = make_strip(quads);
	const B::Input input = make_input(mesh, quads, 8, 1, 4096);
	B::Output output;
	REQUIRE(B::build(input, output) == OK);
	CHECK(output.root_pages.size() == 1);
	CHECK(output.pages.size() > 4);

	LocalVector<uint32_t> seen;
	seen.resize_initialized(quads);
	auto check_page = [&](const Vector<uint8_t> &p_page) {
		CHECK(uint32_t(p_page.size()) <= input.page_size);
		B::PageHeader header;
		memcpy(&header, p_page.ptr(), sizeof(header));
		REQUIRE(header.stream_count == 2);
		LocalVector<uint32_t> tri;
		for (uint32_t c = 0; c < header.cluster_count; c++) {
			B::PageCluster cluster;
			memcpy(&cluster, p_page.ptr() + header.clusters_offset + c * sizeof(cluster), sizeof(cluster));
			REQUIRE(B::read_cluster(p_page.ptr(), p_page.size(), c, tri));
			const uint32_t source = cluster.source_cluster;
			REQUIRE(tri.size() == input.cluster_index_count[source]);
			seen[source]++;
			// Bounds (version 2): a sphere round every vertex the cluster draws, and a normal cone (when stored) holding
			// every triangle's normal: dot(n, axis) >= sqrt(1 - cutoff^2).
			CHECK(cluster.radius >= 0.0f);
			if (cluster.cone_cutoff < 127) {
				const Vector3 axis = Vector3(cluster.cone_axis[0], cluster.cone_axis[1], cluster.cone_axis[2]).normalized();
				const float c = cluster.cone_cutoff / 127.0f;
				for (uint32_t i = 0; i + 2 < tri.size(); i += 3) {
					Vector3 v[3];
					for (int k = 0; k < 3; k++) {
						float f[3];
						memcpy(f, p_page.ptr() + header.stream_offsets[0] + tri[i + k] * 12, 12);
						v[k] = Vector3(f[0], f[1], f[2]);
					}
					const Vector3 n = (v[1] - v[0]).cross(v[2] - v[0]);
					if (n.length() > 0) {
						CHECK(n.normalized().dot(axis) >= Math::sqrt(1.0f - c * c) - 1e-5f);
					}
				}
			}
			for (uint32_t i = 0; i < tri.size(); i++) {
				const uint32_t original = input.indices[input.cluster_first_index[source] + i];
				const float dx = mesh.positions[original * 3 + 0] - cluster.center[0];
				const float dy = mesh.positions[original * 3 + 1] - cluster.center[1];
				const float dz = mesh.positions[original * 3 + 2] - cluster.center[2];
				CHECK(dx * dx + dy * dy + dz * dz <= cluster.radius * cluster.radius * 1.0001f + 1e-6f);
				CHECK(memcmp(p_page.ptr() + header.stream_offsets[0] + tri[i] * 12, &mesh.positions[original * 3], 12) == 0);
				CHECK(memcmp(p_page.ptr() + header.stream_offsets[1] + tri[i] * 4, &mesh.attributes[original], 4) == 0);
			}
		}
	};
	for (const Vector<uint8_t> &page : output.root_pages) {
		check_page(page);
	}
	for (const Vector<uint8_t> &page : output.pages) {
		check_page(page);
	}
	for (uint32_t q = 0; q < quads; q++) {
		CHECK(seen[q] == 1);
	}
}

TEST_CASE("[GeometryPageBuilder] Quantized positions read back on one grid, within half a step, smaller pages") {
	const uint32_t quads = 512;
	Mesh mesh = make_strip(quads);
	RandomPCG rng(5);
	for (uint32_t i = 0; i < mesh.positions.size(); i++) {
		// Off the grid; flat in z (the strip's ramp would make clusters tens of metres tall, which lowers the
		// precision to fit 21 bits: checked below).
		float &f = mesh.positions[i];
		f = (i % 3 == 2 ? 0.0f : f * 0.37f) + rng.randf() * 0.01f;
	}
	B::Input input = make_input(mesh, quads, 8, 1, 4096);
	B::Output plain;
	REQUIRE(B::build(input, plain) == OK);
	input.quantize_positions = true;
	B::Output output;
	REQUIRE(B::build(input, output) == OK);
	REQUIRE(output.quantized);
	CHECK(output.position_precision >= 15);
	const double step = Math::pow(2.0, -double(output.position_precision));

	uint64_t plain_bytes = 0;
	uint64_t quantized_bytes = 0;
	for (const Vector<uint8_t> &page : plain.pages) {
		plain_bytes += page.size();
	}
	LocalVector<uint32_t> tri;
	LocalVector<float> xyz;
	auto check_page = [&](const Vector<uint8_t> &p_page) {
		B::PageHeader header;
		memcpy(&header, p_page.ptr(), sizeof(header));
		CHECK(header.quantized == 1);
		CHECK(header.stream_strides[0] == 0);
		for (uint32_t c = 0; c < header.cluster_count; c++) {
			B::PageCluster cluster;
			memcpy(&cluster, p_page.ptr() + header.clusters_offset + c * sizeof(cluster), sizeof(cluster));
			REQUIRE(B::read_cluster(p_page.ptr(), p_page.size(), c, tri));
			REQUIRE(B::read_quantized_positions(p_page.ptr(), p_page.size(), c, xyz));
			REQUIRE(xyz.size() == cluster.vertex_count() * 3);
			for (uint32_t i = 0; i < tri.size(); i++) {
				const uint32_t original = input.indices[input.cluster_first_index[cluster.source_cluster] + i];
				const uint32_t local = tri[i] - cluster.first_vertex;
				for (int k = 0; k < 3; k++) {
					const double o = mesh.positions[original * 3 + k];
					const double q = xyz[local * 3 + k];
					CHECK(Math::abs(q - o) <= step * 0.5 + 1e-9);
					// The surface's one grid: a vertex shared by clusters reads back the same everywhere.
					CHECK(q == Math::round(o / step) * step);
				}
				const float dx = xyz[local * 3 + 0] - cluster.center[0];
				const float dy = xyz[local * 3 + 1] - cluster.center[1];
				const float dz = xyz[local * 3 + 2] - cluster.center[2];
				CHECK(dx * dx + dy * dy + dz * dz <= cluster.radius * cluster.radius * 1.0001f + 1e-6f);
				CHECK(memcmp(p_page.ptr() + header.stream_offsets[1] + tri[i] * 4, &mesh.attributes[original], 4) == 0);
			}
		}
	};
	for (const Vector<uint8_t> &page : output.root_pages) {
		check_page(page);
	}
	for (const Vector<uint8_t> &page : output.pages) {
		check_page(page);
		quantized_bytes += page.size();
	}
	// A quad cluster (4 vertices) costs the same either way (16-byte block header, table word, spare word); real
	// clusters (up to 256 vertices) save most of their 12 bytes a vertex. Never more, though.
	CHECK(quantized_bytes <= plain_bytes);

	// Clusters too tall for 21 bits at 2^-15 lower the surface's precision until they fit.
	Mesh tall = make_strip(64);
	for (uint32_t i = 2; i < tall.positions.size(); i += 3) {
		tall.positions[i] *= 400.0f; // Quads up to 12800 m tall.
	}
	B::Input tall_input = make_input(tall, 64, 8, 1, 4096);
	tall_input.quantize_positions = true;
	B::Output tall_output;
	REQUIRE(B::build(tall_input, tall_output) == OK);
	CHECK(tall_output.position_precision < 15);
	CHECK(12800.0 * Math::pow(2.0, double(tall_output.position_precision)) < double(1 << B::QUANTIZED_MAX_BITS));
}

TEST_CASE("[GeometryPageBuilder] Page parents come before their pages, root pages are left out") {
	const uint32_t quads = 512;
	const Mesh mesh = make_strip(quads);
	const B::Input input = make_input(mesh, quads, 4, 1, 4096);
	B::Output output;
	REQUIRE(B::build(input, output) == OK);
	REQUIRE(output.page_parent_offsets.size() == output.pages.size() + 1);
	for (uint32_t p = 0; p < output.pages.size(); p++) {
		for (uint32_t j = output.page_parent_offsets[p]; j < output.page_parent_offsets[p + 1]; j++) {
			CHECK(output.page_parents[j] < p);
		}
	}
	// Every group's page holds it.
	for (uint32_t g = 0; g < input.group_first_cluster.size(); g++) {
		const Vector<uint8_t> &page = output.group_is_root[g] ? output.root_pages[output.group_page[g]] : output.pages[output.group_page[g]];
		B::PageHeader header;
		memcpy(&header, page.ptr(), sizeof(header));
		bool found = false;
		for (uint32_t i = 0; i < header.group_count; i++) {
			B::PageGroup group;
			memcpy(&group, page.ptr() + header.groups_offset + i * sizeof(group), sizeof(group));
			found = found || group.group == g;
		}
		CHECK(found);
	}
}

TEST_CASE("[GeometryPageBuilder] A group larger than a page is refused") {
	const uint32_t quads = 512;
	const Mesh mesh = make_strip(quads);
	const B::Input input = make_input(mesh, quads, 256, 1, 4096);
	B::Output output;
	ERR_PRINT_OFF;
	CHECK(B::build(input, output) == ERR_INVALID_DATA);
	ERR_PRINT_ON;
}

TEST_CASE("[GeometryPageBuilder] Per-cluster positions (dilated borders) replace the shared ones, other streams stay shared") {
	const uint32_t quads = 64;
	const Mesh mesh = make_strip(quads);
	B::Input input = make_input(mesh, quads, 4, 1, 4096);
	// Every odd cluster carries its own positions: the shared ones pushed out by 0.125 on z.
	LocalVector<float> own;
	LocalVector<uint32_t> first;
	for (uint32_t c = 0; c < quads; c++) {
		if (c % 2 == 0) {
			first.push_back(B::Input::INVALID_POSITIONS);
			continue;
		}
		first.push_back(own.size() / 3);
		LocalVector<uint32_t> seen_vertices;
		for (uint32_t i = 0; i < 6; i++) {
			const uint32_t v = mesh.indices[c * 6 + i];
			if (seen_vertices.has(v)) {
				continue;
			}
			seen_vertices.push_back(v);
			own.push_back(mesh.positions[v * 3 + 0]);
			own.push_back(mesh.positions[v * 3 + 1]);
			own.push_back(mesh.positions[v * 3 + 2] + 0.125f);
		}
	}
	input.cluster_position_first = first;
	input.override_positions = own.ptr();
	input.override_position_count = own.size() / 3;
	B::Output output;
	REQUIRE(B::build(input, output) == OK);

	auto check_page = [&](const Vector<uint8_t> &p_page) {
		B::PageHeader header;
		memcpy(&header, p_page.ptr(), sizeof(header));
		LocalVector<uint32_t> tri;
		for (uint32_t c = 0; c < header.cluster_count; c++) {
			B::PageCluster cluster;
			memcpy(&cluster, p_page.ptr() + header.clusters_offset + c * sizeof(cluster), sizeof(cluster));
			REQUIRE(B::read_cluster(p_page.ptr(), p_page.size(), c, tri));
			for (uint32_t i = 0; i < tri.size(); i++) {
				const uint32_t original = mesh.indices[cluster.source_cluster * 6 + i];
				float p[3];
				memcpy(p, p_page.ptr() + header.stream_offsets[0] + tri[i] * 12, 12);
				const float dz = cluster.source_cluster % 2 ? 0.125f : 0.0f;
				CHECK(p[0] == mesh.positions[original * 3 + 0]);
				CHECK(p[2] == mesh.positions[original * 3 + 2] + dz);
				CHECK(memcmp(p_page.ptr() + header.stream_offsets[1] + tri[i] * 4, &mesh.attributes[original], 4) == 0);
			}
		}
	};
	for (const Vector<uint8_t> &page : output.root_pages) {
		check_page(page);
	}
	for (const Vector<uint8_t> &page : output.pages) {
		check_page(page);
	}

	// Positions that run short are refused.
	input.override_position_count -= 1;
	ERR_PRINT_OFF;
	CHECK(B::build(input, output) == ERR_INVALID_DATA);
	ERR_PRINT_ON;
}

TEST_CASE("[GeometryPageFile] A page file gives back the tables, root pages and every page") {
	const uint32_t quads = 512;
	const Mesh mesh = make_strip(quads);
	const B::Input input = make_input(mesh, quads, 4, 1, 4096);
	B::Output output;
	REQUIRE(B::build(input, output) == OK);
	const String path = OS::get_singleton()->get_cache_path().path_join("berlenga_test_pages.begp");
	REQUIRE(GeometryPageFile::save(path, output) == OK);

	B::Output loaded;
	LocalVector<GeometryPageFile::PageEntry> entries;
	REQUIRE(GeometryPageFile::load_tables(path, loaded, entries) == OK);
	auto same = [](const auto &a, const auto &b) {
		return a.size() == b.size() && (a.size() == 0 || memcmp(a.ptr(), b.ptr(), a.size() * sizeof(a[0])) == 0);
	};
	CHECK(same(loaded.page_parent_offsets, output.page_parent_offsets));
	CHECK(same(loaded.page_parents, output.page_parents));
	CHECK(same(loaded.group_page, output.group_page));
	CHECK(same(loaded.group_is_root, output.group_is_root));
	REQUIRE(loaded.root_pages.size() == output.root_pages.size());
	for (uint32_t i = 0; i < output.root_pages.size(); i++) {
		CHECK(loaded.root_pages[i] == output.root_pages[i]);
	}
	REQUIRE(entries.size() == output.pages.size());
	uint32_t packed = 0;
	for (uint32_t i = 0; i < output.pages.size(); i++) {
		CHECK(loaded.pages[i].is_empty()); // Streamed pages stay on disk.
		CHECK(entries[i].offset % 16 == 0);
		// Stored compressed only when smaller; either way the page reads back as built.
		CHECK((entries[i].raw_size == 0 ? int64_t(entries[i].size) == output.pages[i].size() : (int64_t(entries[i].raw_size) == output.pages[i].size() && entries[i].size < entries[i].raw_size)));
		packed += entries[i].raw_size != 0 ? 1 : 0;
		Vector<uint8_t> page;
		REQUIRE(GeometryPageFile::read_page(path, entries[i], page) == OK);
		CHECK(page == output.pages[i]);
	}
	CHECK(packed > 0); // A strip's pages have runs of zeros: zstd shrinks them.

	// A cut-short file is refused, not read past its end.
	{
		Ref<FileAccess> f = FileAccess::open(path, FileAccess::READ);
		Vector<uint8_t> bytes = f->get_buffer(f->get_length() / 2);
		f.unref();
		Ref<FileAccess> w = FileAccess::open(path, FileAccess::WRITE);
		w->store_buffer(bytes);
	}
	ERR_PRINT_OFF;
	CHECK(GeometryPageFile::load_tables(path, loaded, entries) != OK);
	ERR_PRINT_ON;
	DirAccess::remove_absolute(path);
}

} // namespace TestGeometryPageBuilder
