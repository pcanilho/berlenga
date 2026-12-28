/**************************************************************************/
/*  test_mesh_level_file.cpp                                              */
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

TEST_FORCE_LINK(test_mesh_level_file)

#include "core/io/dir_access.h"
#include "core/math/random_pcg.h"
#include "servers/rendering/storage/mesh_level_file.h"
#include "tests/test_utils.h"

namespace TestMeshLevelFile {

// Random triangles over p_vertices vertices, in levels that each use fewer of them. The first p_vertices / 10 vertices
// belong to no triangle.
static RenderingServerTypes::SurfaceData make_surface(uint32_t p_vertices, bool p_compressed, bool p_attributes) {
	RandomPCG random(p_vertices);
	RenderingServerTypes::SurfaceData surface;
	surface.primitive = RSE::PRIMITIVE_TRIANGLES;
	surface.format |= RSE::ARRAY_FORMAT_VERTEX | RSE::ARRAY_FORMAT_NORMAL | RSE::ARRAY_FORMAT_TANGENT | RSE::ARRAY_FORMAT_INDEX;
	if (p_compressed) {
		surface.format |= RSE::ARRAY_FLAG_COMPRESS_ATTRIBUTES;
	}
	surface.vertex_count = p_vertices;
	const auto fill = [&](Vector<uint8_t> &r_bytes, uint64_t p_size) {
		r_bytes.resize(p_size);
		uint8_t *w = r_bytes.ptrw();
		for (uint64_t i = 0; i < p_size; i++) {
			w[i] = random.rand() & 0xFF;
		}
	};
	fill(surface.vertex_data, uint64_t(p_vertices) * (p_compressed ? 12 : 20));
	if (p_attributes) {
		surface.format |= RSE::ARRAY_FORMAT_TEX_UV;
		fill(surface.attribute_data, uint64_t(p_vertices) * (p_compressed ? 4 : 8));
	}
	const uint32_t stride = p_vertices <= 65536 ? 2 : 4;
	const auto indices = [&](uint32_t p_count, uint32_t p_step) {
		Vector<uint8_t> bytes;
		bytes.resize(uint64_t(p_count) * stride);
		uint8_t *w = bytes.ptrw();
		const uint32_t first = p_vertices / 10;
		for (uint32_t i = 0; i < p_count; i++) {
			const uint32_t v = first + (random.rand() % ((p_vertices - first) / p_step)) * p_step;
			if (stride == 2) {
				reinterpret_cast<uint16_t *>(w)[i] = v;
			} else {
				reinterpret_cast<uint32_t *>(w)[i] = v;
			}
		}
		return bytes;
	};
	surface.index_count = p_vertices * 3;
	surface.index_data = indices(surface.index_count, 1);
	const float edges[3] = { -0.01f, 0.05f, 0.4f };
	const uint32_t steps[3] = { 2, 8, 64 };
	for (int i = 0; i < 3; i++) {
		RenderingServerTypes::SurfaceData::LOD lod;
		lod.edge_length = edges[i];
		lod.index_data = indices(p_vertices * 3 / steps[i] / 3 * 3, steps[i]);
		surface.lods.push_back(lod);
	}
	return surface;
}

static bool same_arrays(const RenderingServerTypes::SurfaceData &p_a, const RenderingServerTypes::SurfaceData &p_b) {
	if (p_a.vertex_data != p_b.vertex_data || p_a.attribute_data != p_b.attribute_data || p_a.index_data != p_b.index_data || p_a.lods.size() != p_b.lods.size()) {
		return false;
	}
	for (int i = 0; i < p_a.lods.size(); i++) {
		if (p_a.lods[i].index_data != p_b.lods[i].index_data) {
			return false;
		}
	}
	return true;
}

static uint32_t max_index(const Vector<uint8_t> &p_indices, uint32_t p_stride) {
	uint32_t largest = 0;
	for (int64_t i = 0; i < p_indices.size() / p_stride; i++) {
		largest = MAX(largest, p_stride == 2 ? reinterpret_cast<const uint16_t *>(p_indices.ptr())[i] : reinterpret_cast<const uint32_t *>(p_indices.ptr())[i]);
	}
	return largest;
}

TEST_CASE("[MeshLevelFile] A cut surface comes back byte for byte") {
	for (const uint32_t vertices : { 1000u, 70000u }) {
		for (int kind = 0; kind < 4; kind++) {
			const RenderingServerTypes::SurfaceData surface = make_surface(vertices, kind & 1, kind & 2);
			REQUIRE(MeshLevels::can_cut(surface));
			MeshLevels levels;
			REQUIRE(levels.cut(surface, UINT64_MAX));
			CHECK(levels.base == 0);
			CHECK(levels.level_vertices[0] == vertices);
			bool front = true;
			for (uint32_t l = 1; l < levels.level_vertices.size(); l++) {
				front = front && levels.level_vertices[l] <= levels.level_vertices[l - 1] && max_index(levels.index_data[l], levels.index_stride) < levels.level_vertices[l];
			}
			CHECK_MESSAGE(front, "Every level reads only its first vertices.");
			RenderingServerTypes::SurfaceData back;
			levels.restore(back);
			CHECK(same_arrays(surface, back));
		}
	}
}

TEST_CASE("[MeshLevelFile] The coarse levels cut alone are the front of the whole cut") {
	const RenderingServerTypes::SurfaceData surface = make_surface(20000, true, true);
	MeshLevels whole;
	REQUIRE(whole.cut(surface, UINT64_MAX));
	MeshLevels front;
	REQUIRE(front.cut(surface, 1)); // Nothing fits: the coarsest level is there all the same.
	CHECK(front.base == 3);
	REQUIRE(front.cut(surface, whole.level_bytes(2)));
	CHECK(front.base == 2);
	CHECK(front.level_vertices[2] == whole.level_vertices[2]);
	CHECK(front.index_data[2] == whole.index_data[2]);
	CHECK(front.index_data[3] == whole.index_data[3]);
	const uint64_t kept = front.level_vertices[2];
	CHECK(memcmp(front.vertex_data.ptr(), whole.vertex_data.ptr(), kept * whole.position_stride) == 0);
	CHECK(memcmp(front.vertex_data.ptr() + kept * whole.position_stride, whole.vertex_data.ptr() + uint64_t(whole.vertex_count) * whole.position_stride, kept * whole.normal_stride) == 0);
	// Level 1 is for shadows only, so a cut that has room for it stays at the camera's.
	REQUIRE(front.cut(surface, whole.level_bytes(1)));
	CHECK(front.base == 2);
}

TEST_CASE("[MeshLevelFile] What can not be cut is left whole") {
	RenderingServerTypes::SurfaceData surface = make_surface(1000, false, true);
	RenderingServerTypes::SurfaceData other = surface;
	other.lods.clear();
	CHECK_FALSE(MeshLevels::can_cut(other));
	other = surface;
	other.primitive = RSE::PRIMITIVE_LINES;
	CHECK_FALSE(MeshLevels::can_cut(other));
	other = surface;
	other.format |= RSE::ARRAY_FLAG_USE_DYNAMIC_UPDATE;
	CHECK_FALSE(MeshLevels::can_cut(other));
	other = surface;
	other.lods.write[2].edge_length = -1.0f;
	CHECK_FALSE(MeshLevels::can_cut(other));
	other = surface;
	reinterpret_cast<uint16_t *>(other.index_data.ptrw())[5] = 1000;
	MeshLevels levels;
	CHECK_FALSE(levels.cut(other, UINT64_MAX));
}

TEST_CASE("[MeshLevelFile] A file holds every level and gives back the surface") {
	const RenderingServerTypes::SurfaceData surface = make_surface(70000, true, true);
	MeshLevels levels;
	REQUIRE(levels.cut(surface, UINT64_MAX));
	const String path = TestUtils::get_temp_path("mesh_levels").path_join("a.beml");
	REQUIRE(MeshLevelFile::save(path, levels) == OK);
	MeshLevelFile file;
	REQUIRE(file.open(path) == OK);
	CHECK(file.get_levels().level_bytes(1) == levels.level_bytes(1));
	MeshLevelFile::Tail tail;
	REQUIRE(file.read_tail(1, tail) == OK);
	const uint32_t first = levels.level_vertices[2];
	CHECK(uint64_t(tail.positions.size()) == uint64_t(levels.level_vertices[1] - first) * levels.position_stride);
	CHECK(memcmp(tail.positions.ptr(), levels.vertex_data.ptr() + uint64_t(first) * levels.position_stride, tail.positions.size()) == 0);
	CHECK(tail.indices == levels.index_data[1]);
	MeshLevels read;
	REQUIRE(file.read_all(read) == OK);
	RenderingServerTypes::SurfaceData back;
	read.restore(back);
	CHECK(same_arrays(surface, back));
	Ref<DirAccess> dir = DirAccess::open(path.get_base_dir());
	CHECK_MESSAGE(dir->get_files().size() == 1, "No temporary file is left behind.");

	Vector<uint8_t> bytes = FileAccess::get_file_as_bytes(path);
	ERR_PRINT_OFF;
	for (const int64_t length : { int64_t(0), int64_t(20), int64_t(100), bytes.size() / 2, bytes.size() - 1 }) {
		Ref<FileAccess> f = FileAccess::open(path, FileAccess::WRITE);
		f->store_buffer(bytes.ptr(), length);
		f.unref();
		CHECK_MESSAGE(MeshLevelFile().open(path) != OK, "A file cut short is refused.");
	}
	ERR_PRINT_ON;
	DirAccess::remove_absolute(path);
}

TEST_CASE("[MeshLevelFile] The name follows the arrays") {
	const RenderingServerTypes::SurfaceData surface = make_surface(1000, true, true);
	const String name = MeshLevelFile::get_name(surface, "user://x");
	CHECK(name == MeshLevelFile::get_name(make_surface(1000, true, true), "user://x"));
	RenderingServerTypes::SurfaceData other = surface;
	other.lods.write[1].index_data.write[0] ^= 1;
	CHECK(name != MeshLevelFile::get_name(other, "user://x"));
	other = surface;
	other.attribute_data.write[3] ^= 1;
	CHECK(name != MeshLevelFile::get_name(other, "user://x"));
}

TEST_CASE("[MeshLevelFile] Clusters keep a file of their own") {
	LocalVector<Vector<uint8_t>> packs;
	LocalVector<uint32_t> counts;
	for (int i = 0; i < 3; i++) {
		Vector<uint8_t> pack;
		pack.resize(4000 * (i + 1));
		pack.fill(i + 1);
		packs.push_back(pack);
		counts.push_back(10 * (i + 1));
	}
	const String path = TestUtils::get_temp_path("mesh_packs").path_join("a.bemp");
	REQUIRE(MeshLevelPackFile::save(path, true, packs, counts) == OK);
	MeshLevelPackFile file;
	REQUIRE(file.open(path) == OK);
	CHECK(file.is_hierarchy());
	REQUIRE(file.get_packs().size() == 3);
	CHECK(file.get_packs()[2].count == 30);
	CHECK(file.get_packs()[2].bytes == 12000);
	Vector<uint8_t> pack;
	REQUIRE(file.read(1, pack) == OK);
	CHECK(pack == packs[1]);
	DirAccess::remove_absolute(path);
}

} // namespace TestMeshLevelFile
