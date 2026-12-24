/**************************************************************************/
/*  mesh_level_file.cpp                                                   */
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

#include "mesh_level_file.h"

#include "core/crypto/crypto_core.h"
#include "core/io/compression.h"
#include "core/io/dir_access.h"
#include "core/os/os.h"

#define XXH_INLINE_ALL // As the world cache keys its large pieces, whichever zstd the engine links.
#include "thirdparty/zstd/common/xxhash.h"

namespace {

constexpr uint32_t LEVELS_MAGIC = 0x4C4D4542; // "BEML"
constexpr uint32_t PACKS_MAGIC = 0x504D4542; // "BEMP"
constexpr uint32_t MAX_LEVELS = 64;

struct LevelsHeader {
	uint32_t magic = LEVELS_MAGIC;
	uint32_t version = MeshLevels::VERSION;
	uint32_t vertex_count = 0;
	uint32_t level_count = 0;
	uint32_t position_stride = 0;
	uint32_t normal_stride = 0;
	uint32_t attribute_stride = 0;
	uint32_t index_stride = 0;
};
static_assert(sizeof(LevelsHeader) == 32);

struct PacksHeader {
	uint32_t magic = PACKS_MAGIC;
	uint32_t version = MeshLevels::VERSION;
	uint32_t level_count = 0;
	uint32_t hierarchy = 0;
};
static_assert(sizeof(PacksHeader) == 16);
static_assert(sizeof(MeshLevelFile::Chunk) == 16);

void pad(const Ref<FileAccess> &p_file) {
	static const uint8_t zeros[16] = {};
	const uint64_t past = p_file->get_position() & 15;
	if (past) {
		p_file->store_buffer(zeros, 16 - past);
	}
}

template <typename T>
void store_array(const Ref<FileAccess> &p_file, const LocalVector<T> &p_array) {
	p_file->store_buffer(reinterpret_cast<const uint8_t *>(p_array.ptr()), uint64_t(p_array.size()) * sizeof(T));
}

template <typename T>
bool load_array(const Ref<FileAccess> &p_file, uint32_t p_count, LocalVector<T> &r_array) {
	r_array.resize(p_count);
	const uint64_t bytes = uint64_t(p_count) * sizeof(T);
	return p_file->get_buffer(reinterpret_cast<uint8_t *>(r_array.ptr()), bytes) == bytes;
}

// Compressed where that saves space: read back it costs less than the disk time it saves.
MeshLevelFile::Chunk store_chunk(const Ref<FileAccess> &p_file, const Span<uint8_t> &p_bytes) {
	pad(p_file);
	MeshLevelFile::Chunk chunk;
	chunk.offset = p_file->get_position();
	chunk.size = p_bytes.size();
	if (p_bytes.size() >= 256) {
		Vector<uint8_t> packed;
		packed.resize(Compression::get_max_compressed_buffer_size(p_bytes.size(), Compression::MODE_ZSTD));
		const int64_t size = Compression::compress(packed.ptrw(), p_bytes.ptr(), p_bytes.size(), Compression::MODE_ZSTD);
		if (size > 0 && uint64_t(size) < p_bytes.size()) {
			chunk.raw_size = p_bytes.size();
			chunk.size = size;
			p_file->store_buffer(packed.ptr(), size);
			return chunk;
		}
	}
	p_file->store_buffer(p_bytes.ptr(), p_bytes.size());
	return chunk;
}

Error load_chunk(const Ref<FileAccess> &p_file, const MeshLevelFile::Chunk &p_chunk, Vector<uint8_t> &r_bytes) {
	r_bytes.resize(p_chunk.unpacked());
	if (p_chunk.unpacked() == 0) {
		return OK;
	}
	p_file->seek(p_chunk.offset);
	if (p_chunk.raw_size == 0) {
		return p_file->get_buffer(r_bytes.ptrw(), p_chunk.size) == p_chunk.size ? OK : ERR_FILE_CORRUPT;
	}
	Vector<uint8_t> packed;
	packed.resize(p_chunk.size);
	if (p_file->get_buffer(packed.ptrw(), p_chunk.size) != p_chunk.size) {
		return ERR_FILE_CORRUPT;
	}
	const int64_t size = Compression::decompress(r_bytes.ptrw(), r_bytes.size(), packed.ptr(), packed.size(), Compression::MODE_ZSTD);
	return size == int64_t(p_chunk.raw_size) ? OK : ERR_FILE_CORRUPT;
}

// A name of its own until the file is whole, so that neither a crash nor another build of the same surface leaves half a
// file under the final one.
String temporary_name(const String &p_path) {
	static SafeNumeric<uint32_t> number;
	return p_path + vformat(".%d-%d.tmp", OS::get_singleton()->get_process_id(), number.increment());
}

Error give_name(const String &p_from, const String &p_to) {
	Ref<DirAccess> dir = DirAccess::create_for_path(p_to);
	return dir.is_valid() ? dir->rename(p_from, p_to) : ERR_CANT_CREATE;
}

uint32_t read_index(const uint8_t *p_indices, uint32_t p_stride, uint32_t p_at) {
	return p_stride == 2 ? reinterpret_cast<const uint16_t *>(p_indices)[p_at] : reinterpret_cast<const uint32_t *>(p_indices)[p_at];
}

void write_index(uint8_t *p_indices, uint32_t p_stride, uint32_t p_at, uint32_t p_value) {
	if (p_stride == 2) {
		reinterpret_cast<uint16_t *>(p_indices)[p_at] = uint16_t(p_value);
	} else {
		reinterpret_cast<uint32_t *>(p_indices)[p_at] = p_value;
	}
}

// Element p_from[i] of p_in goes to i, or back.
void gather(uint8_t *p_out, const uint8_t *p_in, uint32_t p_stride, const uint32_t *p_from, uint32_t p_count) {
	for (uint32_t i = 0; i < p_count; i++) {
		memcpy(p_out + uint64_t(i) * p_stride, p_in + uint64_t(p_from[i]) * p_stride, p_stride);
	}
}

void scatter(uint8_t *p_out, const uint8_t *p_in, uint32_t p_stride, const uint32_t *p_to, uint32_t p_count) {
	for (uint32_t i = 0; i < p_count; i++) {
		memcpy(p_out + uint64_t(p_to[i]) * p_stride, p_in + uint64_t(i) * p_stride, p_stride);
	}
}

} // namespace

/* LEVELS */

uint64_t MeshLevels::level_bytes(uint32_t p_level) const {
	uint64_t bytes = uint64_t(level_vertices[p_level]) * (position_stride + normal_stride + attribute_stride);
	for (uint32_t l = p_level; l < level_indices.size(); l++) {
		bytes += uint64_t(level_indices[l]) * index_stride;
	}
	return bytes;
}

bool MeshLevels::can_cut(const RenderingServerTypes::SurfaceData &p_surface) {
	const uint64_t kept_whole = RSE::ARRAY_FLAG_USE_2D_VERTICES | RSE::ARRAY_FLAG_USE_DYNAMIC_UPDATE | RSE::ARRAY_FLAG_USES_EMPTY_VERTEX_ARRAY | RSE::ARRAY_FLAG_USE_STORAGE_BUFFER | RSE::ARRAY_FORMAT_BONES | RSE::ARRAY_FORMAT_WEIGHTS;
	if (p_surface.primitive != RSE::PRIMITIVE_TRIANGLES || !(p_surface.format & RSE::ARRAY_FORMAT_VERTEX) || (p_surface.format & kept_whole)) {
		return false;
	}
	if (!p_surface.skin_data.is_empty() || !p_surface.blend_shape_data.is_empty() || p_surface.vertex_count == 0 || p_surface.index_count == 0) {
		return false;
	}
	if (p_surface.vertex_data.size() % p_surface.vertex_count != 0 || p_surface.attribute_data.size() % p_surface.vertex_count != 0) {
		return false;
	}
	const uint32_t index_bytes = p_surface.vertex_count <= 65536 ? 2 : 4;
	if (uint64_t(p_surface.index_data.size()) != uint64_t(p_surface.index_count) * index_bytes) {
		return false;
	}
	// The coarsest level never leaves, so it has to be one that cameras draw: a negative edge length is for shadows only.
	if (p_surface.lods.is_empty() || p_surface.lods.size() >= int(MAX_LEVELS) || p_surface.lods[p_surface.lods.size() - 1].edge_length <= 0.0f) {
		return false;
	}
	for (const RenderingServerTypes::SurfaceData::LOD &lod : p_surface.lods) {
		if (lod.index_data.is_empty() || lod.index_data.size() % index_bytes != 0) {
			return false;
		}
	}
	return true;
}

bool MeshLevels::cut(const RenderingServerTypes::SurfaceData &p_surface, uint64_t p_max_bytes) {
	ERR_FAIL_COND_V(!can_cut(p_surface), false);
	const uint32_t levels = p_surface.lods.size() + 1;
	vertex_count = p_surface.vertex_count;
	position_stride = (p_surface.format & RSE::ARRAY_FLAG_COMPRESS_ATTRIBUTES) ? sizeof(uint16_t) * 4 : sizeof(float) * 3;
	const uint32_t vertex_stride = p_surface.vertex_data.size() / vertex_count;
	ERR_FAIL_COND_V(vertex_stride < position_stride, false);
	normal_stride = vertex_stride - position_stride;
	attribute_stride = p_surface.attribute_data.size() / vertex_count;
	index_stride = vertex_count <= 65536 ? 2 : 4;
	const auto level_data = [&](uint32_t p_level) -> const Vector<uint8_t> & {
		return p_level == 0 ? p_surface.index_data : p_surface.lods[p_level - 1].index_data;
	};

	level_vertices.clear();
	level_vertices.resize_initialized(levels);
	level_indices.clear();
	level_indices.resize_initialized(levels);
	for (uint32_t l = 0; l < levels; l++) {
		level_indices[l] = level_data(l).size() / index_stride;
	}

	constexpr uint32_t UNSEEN = 0xFFFFFFFF;
	LocalVector<uint32_t> now; // Where a vertex went.
	now.resize(vertex_count);
	memset(now.ptr(), 0xFF, uint64_t(vertex_count) * sizeof(uint32_t));
	LocalVector<uint32_t> was;
	base = levels - 1;
	uint32_t kept = 0;
	for (uint32_t l = levels; l-- > 0;) {
		const Vector<uint8_t> &indices = level_data(l);
		const uint8_t *r = indices.ptr();
		for (uint32_t i = 0; i < level_indices[l]; i++) {
			const uint32_t v = read_index(r, index_stride, i);
			if (unlikely(v >= vertex_count)) {
				return false;
			}
			if (now[v] == UNSEEN) {
				now[v] = was.size();
				was.push_back(v);
			}
		}
		level_vertices[l] = was.size();
		if (l == levels - 1 || p_max_bytes == UINT64_MAX) {
			base = l;
			kept = was.size();
			continue;
		}
		if (level_bytes(l) > p_max_bytes) {
			break;
		}
		if (l > 0 && p_surface.lods[l - 1].edge_length > 0.0f) {
			base = l;
			kept = was.size();
		}
	}
	if (base == 0) {
		// Vertices no triangle uses are kept, at the end, so that the surface can be given back as it was.
		for (uint32_t v = 0; v < vertex_count; v++) {
			if (now[v] == UNSEEN) {
				now[v] = was.size();
				was.push_back(v);
			}
		}
		kept = vertex_count;
		level_vertices[0] = vertex_count;
	}
	for (uint32_t l = 0; l < base; l++) {
		level_vertices[l] = 0;
	}
	order.resize(kept);
	memcpy(order.ptrw(), was.ptr(), uint64_t(kept) * sizeof(uint32_t));

	vertex_data.resize(uint64_t(kept) * vertex_stride);
	gather(vertex_data.ptrw(), p_surface.vertex_data.ptr(), position_stride, order.ptr(), kept);
	if (normal_stride) {
		gather(vertex_data.ptrw() + uint64_t(kept) * position_stride, p_surface.vertex_data.ptr() + uint64_t(vertex_count) * position_stride, normal_stride, order.ptr(), kept);
	}
	attribute_data.resize(uint64_t(kept) * attribute_stride);
	if (attribute_stride) {
		gather(attribute_data.ptrw(), p_surface.attribute_data.ptr(), attribute_stride, order.ptr(), kept);
	}
	index_data.clear();
	index_data.resize(levels);
	for (uint32_t l = base; l < levels; l++) {
		const uint8_t *r = level_data(l).ptr();
		index_data[l].resize(level_data(l).size());
		uint8_t *w = index_data[l].ptrw();
		for (uint32_t i = 0; i < level_indices[l]; i++) {
			write_index(w, index_stride, i, now[read_index(r, index_stride, i)]);
		}
	}
	return true;
}

void MeshLevels::restore(RenderingServerTypes::SurfaceData &r_surface) const {
	ERR_FAIL_COND(base != 0 || uint32_t(order.size()) != vertex_count);
	r_surface.vertex_data.resize(vertex_data.size());
	scatter(r_surface.vertex_data.ptrw(), vertex_data.ptr(), position_stride, order.ptr(), vertex_count);
	if (normal_stride) {
		const uint64_t normals = uint64_t(vertex_count) * position_stride;
		scatter(r_surface.vertex_data.ptrw() + normals, vertex_data.ptr() + normals, normal_stride, order.ptr(), vertex_count);
	}
	r_surface.attribute_data.resize(attribute_data.size());
	if (attribute_stride) {
		scatter(r_surface.attribute_data.ptrw(), attribute_data.ptr(), attribute_stride, order.ptr(), vertex_count);
	}
	r_surface.lods.resize(index_data.size() - 1);
	const uint32_t *was = order.ptr();
	for (uint32_t l = 0; l < index_data.size(); l++) {
		Vector<uint8_t> &out = l == 0 ? r_surface.index_data : r_surface.lods.write[l - 1].index_data;
		out.resize(index_data[l].size());
		uint8_t *w = out.ptrw();
		const uint8_t *r = index_data[l].ptr();
		for (uint32_t i = 0; i < level_indices[l]; i++) {
			const uint32_t v = read_index(r, index_stride, i);
			write_index(w, index_stride, i, likely(v < vertex_count) ? was[v] : 0);
		}
	}
}

/* THE LEVELS' FILE */

String MeshLevelFile::get_name(const RenderingServerTypes::SurfaceData &p_surface, const String &p_dir) {
	CryptoCore::SHA256Context context;
	context.start();
	// Each array by its length and two fast digests, 128 bits in all: every launch names every heavy mesh, and SHA-256
	// over their arrays takes a second a tree. Only accidental collisions matter here.
	const auto add = [&](const Vector<uint8_t> &p_bytes) {
		const uint64_t size = p_bytes.size();
		const uint64_t digest[3] = { size, uint64_t(XXH64(p_bytes.ptr(), size, 0x9E3779B97F4A7C15ull)), uint64_t(XXH64(p_bytes.ptr(), size, 0xC2B2AE3D27D4EB4Full)) };
		context.update(reinterpret_cast<const uint8_t *>(digest), sizeof(digest));
	};
	const uint32_t head[5] = { MeshLevels::VERSION, uint32_t(p_surface.format), uint32_t(p_surface.format >> 32), p_surface.vertex_count, uint32_t(p_surface.lods.size()) };
	context.update(reinterpret_cast<const uint8_t *>(head), sizeof(head));
	add(p_surface.vertex_data);
	add(p_surface.attribute_data);
	add(p_surface.index_data);
	for (const RenderingServerTypes::SurfaceData::LOD &lod : p_surface.lods) {
		add(lod.index_data);
	}
	uint8_t digest[32];
	context.finish(digest);
	return p_dir.path_join(String::hex_encode_buffer(digest, 16) + ".beml");
}

uint64_t MeshLevelFile::part_bytes(const MeshLevels &p_levels, uint32_t p_level, Part p_part) {
	const uint32_t first = p_level + 1 < p_levels.level_vertices.size() ? p_levels.level_vertices[p_level + 1] : 0;
	const uint64_t count = p_levels.level_vertices[p_level] - first;
	switch (p_part) {
		case PART_POSITIONS:
			return count * p_levels.position_stride;
		case PART_NORMALS:
			return count * p_levels.normal_stride;
		case PART_ATTRIBUTES:
			return count * p_levels.attribute_stride;
		default:
			return uint64_t(p_levels.level_indices[p_level]) * p_levels.index_stride;
	}
}

Span<uint8_t> MeshLevelFile::part_data(const MeshLevels &p_levels, uint32_t p_level, Part p_part) {
	const uint64_t bytes = part_bytes(p_levels, p_level, p_part);
	if (bytes == 0) {
		return Span<uint8_t>();
	}
	const uint64_t first = p_level + 1 < p_levels.level_vertices.size() ? p_levels.level_vertices[p_level + 1] : 0;
	switch (p_part) {
		case PART_POSITIONS:
			return Span<uint8_t>(p_levels.vertex_data.ptr() + first * p_levels.position_stride, bytes);
		case PART_NORMALS:
			return Span<uint8_t>(p_levels.vertex_data.ptr() + uint64_t(p_levels.vertex_count) * p_levels.position_stride + first * p_levels.normal_stride, bytes);
		case PART_ATTRIBUTES:
			return Span<uint8_t>(p_levels.attribute_data.ptr() + first * p_levels.attribute_stride, bytes);
		default:
			return Span<uint8_t>(p_levels.index_data[p_level].ptr(), bytes);
	}
}

void MeshLevelFile::mark_used(const String &p_path) {
	const uint64_t day = 24 * 60 * 60;
	const uint64_t now = uint64_t(OS::get_singleton()->get_unix_time());
	const uint64_t then = FileAccess::get_modified_time(p_path);
	if (then <= now && now - then < day) {
		return;
	}
	// The file's own first bytes, written over themselves: a reader sees no other.
	Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::READ_WRITE);
	if (f.is_null()) {
		return; // A folder that can only be read is not trimmed either.
	}
	const uint32_t first = f->get_32();
	if (f->get_error() == OK) {
		f->seek(0);
		f->store_32(first);
	}
}

Error MeshLevelFile::save(const String &p_path, const MeshLevels &p_levels) {
	ERR_FAIL_COND_V(p_levels.base != 0, ERR_INVALID_PARAMETER);
	const uint32_t level_count = p_levels.level_vertices.size();
	Error err = DirAccess::make_dir_recursive_absolute(p_path.get_base_dir());
	if (err != OK && err != ERR_ALREADY_EXISTS) {
		return err;
	}
	const String temporary = temporary_name(p_path);
	{
		Ref<FileAccess> f = FileAccess::open(temporary, FileAccess::WRITE, &err);
		if (f.is_null()) {
			return err;
		}
		LevelsHeader header;
		header.vertex_count = p_levels.vertex_count;
		header.level_count = level_count;
		header.position_stride = p_levels.position_stride;
		header.normal_stride = p_levels.normal_stride;
		header.attribute_stride = p_levels.attribute_stride;
		header.index_stride = p_levels.index_stride;
		f->store_buffer(reinterpret_cast<const uint8_t *>(&header), sizeof(header));
		store_array(f, p_levels.level_vertices);
		store_array(f, p_levels.level_indices);
		const uint64_t table = f->get_position();
		LocalVector<Chunk> chunks;
		chunks.resize_initialized(level_count * PART_MAX + 1);
		store_array(f, chunks);
		for (uint32_t l = 0; l < level_count; l++) {
			for (uint32_t p = 0; p < PART_MAX; p++) {
				chunks[l * PART_MAX + p] = store_chunk(f, part_data(p_levels, l, Part(p)));
			}
		}
		chunks[level_count * PART_MAX] = store_chunk(f, Span<uint8_t>(reinterpret_cast<const uint8_t *>(p_levels.order.ptr()), uint64_t(p_levels.order.size()) * sizeof(uint32_t)));
		f->seek(table);
		store_array(f, chunks);
		err = f->get_error();
	}
	if (err == OK || err == ERR_FILE_EOF) {
		// The arrays leave memory once this returns, so what is on disk has to be them.
		MeshLevelFile check;
		err = check._open(temporary);
		Ref<FileAccess> f = err == OK ? FileAccess::open(temporary, FileAccess::READ, &err) : Ref<FileAccess>();
		for (uint32_t i = 0; err == OK && i < check.chunks.size(); i++) {
			Vector<uint8_t> bytes;
			err = check._read(f, i, bytes);
			const Span<uint8_t> wrote = i < level_count * PART_MAX ? part_data(p_levels, i / PART_MAX, Part(i % PART_MAX)) : Span<uint8_t>(reinterpret_cast<const uint8_t *>(p_levels.order.ptr()), uint64_t(p_levels.order.size()) * sizeof(uint32_t));
			if (err == OK && (uint64_t(bytes.size()) != wrote.size() || (wrote.size() && memcmp(bytes.ptr(), wrote.ptr(), wrote.size()) != 0))) {
				err = ERR_FILE_CORRUPT;
			}
		}
	}
	if (err == OK) {
		err = give_name(temporary, p_path);
	}
	if (err != OK) {
		DirAccess::remove_absolute(temporary);
	}
	return err;
}

Error MeshLevelFile::_open(const String &p_path) {
	Error err = OK;
	Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::READ, &err);
	if (f.is_null()) {
		return err;
	}
	LevelsHeader header;
	if (f->get_buffer(reinterpret_cast<uint8_t *>(&header), sizeof(header)) != sizeof(header) || header.magic != LEVELS_MAGIC || header.version != MeshLevels::VERSION) {
		return ERR_FILE_UNRECOGNIZED;
	}
	// Every size is checked before anything is made of it.
	if (header.level_count < 2 || header.level_count > MAX_LEVELS || header.vertex_count == 0 || header.position_stride == 0 || header.position_stride > 256 || header.normal_stride > 256 || header.attribute_stride > 256 || header.index_stride != (header.vertex_count <= 65536 ? 2u : 4u)) {
		return ERR_FILE_CORRUPT;
	}
	levels = MeshLevels();
	levels.vertex_count = header.vertex_count;
	levels.position_stride = header.position_stride;
	levels.normal_stride = header.normal_stride;
	levels.attribute_stride = header.attribute_stride;
	levels.index_stride = header.index_stride;
	if (!load_array(f, header.level_count, levels.level_vertices) || !load_array(f, header.level_count, levels.level_indices) || !load_array(f, header.level_count * PART_MAX + 1, chunks)) {
		return ERR_FILE_CORRUPT;
	}
	if (levels.level_vertices[0] != header.vertex_count) {
		return ERR_FILE_CORRUPT;
	}
	for (uint32_t l = 1; l < header.level_count; l++) {
		if (levels.level_vertices[l] > levels.level_vertices[l - 1]) {
			return ERR_FILE_CORRUPT;
		}
	}
	const uint64_t length = f->get_length();
	for (uint32_t i = 0; i < chunks.size(); i++) {
		const uint64_t bytes = i < header.level_count * PART_MAX ? part_bytes(levels, i / PART_MAX, Part(i % PART_MAX)) : uint64_t(header.vertex_count) * sizeof(uint32_t);
		if (chunks[i].offset > length || chunks[i].size > length - chunks[i].offset || chunks[i].unpacked() != bytes) {
			return ERR_FILE_CORRUPT;
		}
	}
	path = p_path;
	return OK;
}

Error MeshLevelFile::open(const String &p_path) {
	return FileAccess::exists(p_path) ? _open(p_path) : ERR_FILE_NOT_FOUND;
}

Error MeshLevelFile::_read(const Ref<FileAccess> &p_file, uint32_t p_chunk, Vector<uint8_t> &r_bytes) const {
	return load_chunk(p_file, chunks[p_chunk], r_bytes);
}

Error MeshLevelFile::read_tail(uint32_t p_level, Tail &r_tail) const {
	ERR_FAIL_UNSIGNED_INDEX_V(p_level, levels.level_vertices.size(), ERR_INVALID_PARAMETER);
	Error err = OK;
	Ref<FileAccess> f = FileAccess::open(path, FileAccess::READ, &err);
	if (f.is_null()) {
		return err;
	}
	Vector<uint8_t> *parts[PART_MAX] = { &r_tail.positions, &r_tail.normals, &r_tail.attributes, &r_tail.indices };
	for (uint32_t p = 0; err == OK && p < PART_MAX; p++) {
		err = _read(f, p_level * PART_MAX + p, *parts[p]);
	}
	return err;
}

Error MeshLevelFile::read_all(MeshLevels &r_levels) const {
	Error err = OK;
	Ref<FileAccess> f = FileAccess::open(path, FileAccess::READ, &err);
	if (f.is_null()) {
		return err;
	}
	r_levels = levels;
	const uint32_t level_count = levels.level_vertices.size();
	const uint64_t positions = uint64_t(levels.vertex_count) * levels.position_stride;
	r_levels.vertex_data.resize(positions + uint64_t(levels.vertex_count) * levels.normal_stride);
	r_levels.attribute_data.resize(uint64_t(levels.vertex_count) * levels.attribute_stride);
	r_levels.index_data.resize(level_count);
	Vector<uint8_t> bytes;
	for (uint32_t l = 0; l < level_count; l++) {
		const uint64_t first = l + 1 < level_count ? levels.level_vertices[l + 1] : 0;
		uint8_t *to[PART_INDICES] = {
			r_levels.vertex_data.ptrw() + first * levels.position_stride,
			r_levels.vertex_data.ptrw() + positions + first * levels.normal_stride,
			r_levels.attribute_data.ptrw() + first * levels.attribute_stride,
		};
		for (uint32_t p = 0; p < PART_INDICES; p++) {
			err = _read(f, l * PART_MAX + p, bytes);
			if (err != OK) {
				return err;
			}
			if (!bytes.is_empty()) {
				memcpy(to[p], bytes.ptr(), bytes.size());
			}
		}
		err = _read(f, l * PART_MAX + PART_INDICES, r_levels.index_data[l]);
		if (err != OK) {
			return err;
		}
	}
	err = _read(f, level_count * PART_MAX, bytes);
	if (err != OK) {
		return err;
	}
	r_levels.order.resize(levels.vertex_count);
	uint32_t *order = r_levels.order.ptrw();
	memcpy(order, bytes.ptr(), bytes.size());
	for (uint32_t i = 0; i < levels.vertex_count; i++) {
		if (order[i] >= levels.vertex_count) {
			return ERR_FILE_CORRUPT; // restore() writes by it.
		}
	}
	return OK;
}

/* THE CLUSTERS' FILE */

Error MeshLevelPackFile::save(const String &p_path, bool p_hierarchy, const LocalVector<Vector<uint8_t>> &p_packs, const LocalVector<uint32_t> &p_counts) {
	ERR_FAIL_COND_V(p_packs.size() != p_counts.size() || p_packs.size() > MAX_LEVELS, ERR_INVALID_PARAMETER);
	Error err = DirAccess::make_dir_recursive_absolute(p_path.get_base_dir());
	if (err != OK && err != ERR_ALREADY_EXISTS) {
		return err;
	}
	const String temporary = temporary_name(p_path);
	{
		Ref<FileAccess> f = FileAccess::open(temporary, FileAccess::WRITE, &err);
		if (f.is_null()) {
			return err;
		}
		PacksHeader header;
		header.level_count = p_packs.size();
		header.hierarchy = p_hierarchy ? 1 : 0;
		f->store_buffer(reinterpret_cast<const uint8_t *>(&header), sizeof(header));
		store_array(f, p_counts);
		const uint64_t table = f->get_position();
		LocalVector<MeshLevelFile::Chunk> chunks;
		chunks.resize_initialized(p_packs.size());
		store_array(f, chunks);
		for (uint32_t i = 0; i < p_packs.size(); i++) {
			chunks[i] = store_chunk(f, p_packs[i].span());
		}
		f->seek(table);
		store_array(f, chunks);
		err = f->get_error();
	}
	if (err == OK || err == ERR_FILE_EOF) {
		MeshLevelPackFile check;
		err = check._open(temporary);
		for (uint32_t i = 0; err == OK && i < p_packs.size(); i++) {
			Vector<uint8_t> bytes;
			err = check.read(i, bytes);
			if (err == OK && bytes != p_packs[i]) {
				err = ERR_FILE_CORRUPT;
			}
		}
	}
	if (err == OK) {
		err = give_name(temporary, p_path);
	}
	if (err != OK) {
		DirAccess::remove_absolute(temporary);
	}
	return err;
}

Error MeshLevelPackFile::_open(const String &p_path) {
	Error err = OK;
	Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::READ, &err);
	if (f.is_null()) {
		return err;
	}
	PacksHeader header;
	if (f->get_buffer(reinterpret_cast<uint8_t *>(&header), sizeof(header)) != sizeof(header) || header.magic != PACKS_MAGIC || header.version != MeshLevels::VERSION) {
		return ERR_FILE_UNRECOGNIZED;
	}
	if (header.level_count > MAX_LEVELS) {
		return ERR_FILE_CORRUPT;
	}
	LocalVector<uint32_t> counts;
	LocalVector<MeshLevelFile::Chunk> chunks;
	if (!load_array(f, header.level_count, counts) || !load_array(f, header.level_count, chunks)) {
		return ERR_FILE_CORRUPT;
	}
	const uint64_t length = f->get_length();
	packs.clear();
	for (uint32_t i = 0; i < header.level_count; i++) {
		if (chunks[i].offset > length || chunks[i].size > length - chunks[i].offset || chunks[i].unpacked() == 0 || chunks[i].unpacked() % 4 != 0 || counts[i] == 0) {
			return ERR_FILE_CORRUPT;
		}
		Pack pack;
		pack.count = counts[i];
		pack.bytes = chunks[i].unpacked();
		pack.chunk = chunks[i];
		packs.push_back(pack);
	}
	hierarchy = header.hierarchy != 0;
	path = p_path;
	return OK;
}

Error MeshLevelPackFile::open(const String &p_path) {
	return FileAccess::exists(p_path) ? _open(p_path) : ERR_FILE_NOT_FOUND;
}

Error MeshLevelPackFile::read(uint32_t p_level, Vector<uint8_t> &r_pack) const {
	ERR_FAIL_UNSIGNED_INDEX_V(p_level, packs.size(), ERR_INVALID_PARAMETER);
	Error err = OK;
	Ref<FileAccess> f = FileAccess::open(path, FileAccess::READ, &err);
	return f.is_valid() ? load_chunk(f, packs[p_level].chunk, r_pack) : err;
}
