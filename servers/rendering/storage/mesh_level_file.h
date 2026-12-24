/**************************************************************************/
/*  mesh_level_file.h                                                     */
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

#include "core/io/file_access.h"
#include "core/templates/local_vector.h"
#include "core/templates/span.h"
#include "servers/rendering/rendering_server_types.h"

// A mesh surface cut by detail level, so each level can wait in a file until it is drawn
// (docs/ideas/mobile-mesh-streaming.md). Its vertices are put in the order the levels need them, the coarsest level's
// first (Sander and Mitchell, "Progressive Buffers", 2005): a level then reads only the front of the vertex buffers, and
// the finer levels' vertices are the end that can be left out. Triangles keep their order in every level.
//
// Levels go from 0 (the full mesh) to the surface's last LOD.
struct MeshLevels {
	static constexpr uint32_t VERSION = 1;

	// Bytes a vertex takes. The vertex buffer holds every position, then every normal and tangent.
	uint32_t position_stride = 0;
	uint32_t normal_stride = 0;
	uint32_t attribute_stride = 0;
	uint32_t index_stride = 0;
	uint32_t vertex_count = 0;

	uint32_t base = 0; // The finest level cut() reached.
	LocalVector<uint32_t> level_vertices; // Per level, how many vertices it and the coarser ones read. 0 before base.
	LocalVector<uint32_t> level_indices;

	Vector<uint32_t> order; // For each vertex here, the one it was.
	Vector<uint8_t> vertex_data; // As in SurfaceData, but level_vertices[base] of them.
	Vector<uint8_t> attribute_data;
	LocalVector<Vector<uint8_t>> index_data; // Per level.

	// What the graphics memory of a level and every coarser one comes to.
	uint64_t level_bytes(uint32_t p_level) const;

	// Whether the surface can be drawn from its first vertices alone: triangles with detail levels of their own, neither
	// skinned nor morphed, in the vertex layout read above.
	static bool can_cut(const RenderingServerTypes::SurfaceData &p_surface);
	// Cuts the coarsest levels, down to the finest camera level that takes p_max_bytes at most (the coarsest one
	// whatever it takes); every level with p_max_bytes UINT64_MAX. False where the surface's indices are broken.
	bool cut(const RenderingServerTypes::SurfaceData &p_surface, uint64_t p_max_bytes);
	// The surface's arrays as they were, byte for byte. Only with every level cut. The rest of r_surface is left alone.
	void restore(RenderingServerTypes::SurfaceData &r_surface) const;
};

// One surface's levels on disk, each compressed on its own.
class MeshLevelFile {
public:
	struct Chunk {
		uint64_t offset = 0;
		uint32_t size = 0;
		uint32_t raw_size = 0; // 0: stored as it is.

		uint32_t unpacked() const { return raw_size ? raw_size : size; }
	};

	// The new vertices and the triangles of one level.
	struct Tail {
		Vector<uint8_t> positions;
		Vector<uint8_t> normals;
		Vector<uint8_t> attributes;
		Vector<uint8_t> indices;
	};

	// The name the surface's file goes by in p_dir: made of what the file is made of.
	static String get_name(const RenderingServerTypes::SurfaceData &p_surface, const String &p_dir);

	// Gives a file today's date, which is what the folder is trimmed by. Any thread.
	static void mark_used(const String &p_path);
	// Writes every level, reads the file back and compares, then gives it its name: a file by that name is whole.
	static Error save(const String &p_path, const MeshLevels &p_levels);
	// Sizes only (no arrays), checked against the file's length.
	Error open(const String &p_path);
	const MeshLevels &get_levels() const { return levels; }
	const String &get_path() const { return path; }

	// p_level's own part, for a surface resident down to p_level + 1. Any thread.
	Error read_tail(uint32_t p_level, Tail &r_tail) const;
	// Every level, as MeshLevels::cut() made them. Any thread.
	Error read_all(MeshLevels &r_levels) const;

private:
	enum Part {
		PART_POSITIONS,
		PART_NORMALS,
		PART_ATTRIBUTES,
		PART_INDICES,
		PART_MAX,
	};

	String path;
	MeshLevels levels; // Counts and strides.
	LocalVector<Chunk> chunks; // PART_MAX per level, then the order.

	static uint64_t part_bytes(const MeshLevels &p_levels, uint32_t p_level, Part p_part);
	static Span<uint8_t> part_data(const MeshLevels &p_levels, uint32_t p_level, Part p_part);
	Error _open(const String &p_path);
	Error _read(const Ref<FileAccess> &p_file, uint32_t p_chunk, Vector<uint8_t> &r_bytes) const;
};

// Named blocks of bytes for a surface's levels: their clusters (ClusterPack), beside the levels' own file.
class MeshLevelPackFile {
public:
	struct Pack {
		uint32_t count = 0; // Clusters.
		uint32_t bytes = 0;
		MeshLevelFile::Chunk chunk;
	};

	static Error save(const String &p_path, bool p_hierarchy, const LocalVector<Vector<uint8_t>> &p_packs, const LocalVector<uint32_t> &p_counts);
	Error open(const String &p_path);
	bool is_hierarchy() const { return hierarchy; }
	const LocalVector<Pack> &get_packs() const { return packs; }
	const String &get_path() const { return path; }
	Error read(uint32_t p_level, Vector<uint8_t> &r_pack) const; // Any thread.

private:
	String path;
	bool hierarchy = false;
	LocalVector<Pack> packs;

	Error _open(const String &p_path);
};
