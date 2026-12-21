/**************************************************************************/
/*  geometry_page_file.cpp                                                */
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

#include "geometry_page_file.h"

#include "core/io/compression.h"
#include "core/io/file_access.h"

namespace {

uint64_t align16(uint64_t p_value) {
	return (p_value + 15) & ~uint64_t(15);
}

void pad_to(const Ref<FileAccess> &p_file, uint64_t p_position) {
	static const uint8_t zeros[16] = {};
	const uint64_t at = p_file->get_position();
	if (p_position > at) {
		p_file->store_buffer(zeros, p_position - at);
	}
}

// Pages are stored zstd-compressed (lossless) when that saves space, as Unreal's pak files compress Nanite's
// streaming pages with the platform codec; decoded on the streaming worker that reads them
// (docs/ideas/geometry-streaming-pool.md "Page files compressed").
Vector<uint8_t> pack(const Vector<uint8_t> &p_blob, uint32_t &r_raw_size) {
	r_raw_size = 0;
	if (p_blob.size() < 256) {
		return p_blob;
	}
	Vector<uint8_t> packed;
	packed.resize(Compression::get_max_compressed_buffer_size(p_blob.size(), Compression::MODE_ZSTD));
	const int64_t size = Compression::compress(packed.ptrw(), p_blob.ptr(), p_blob.size(), Compression::MODE_ZSTD);
	if (size <= 0 || size >= p_blob.size()) {
		return p_blob;
	}
	packed.resize(size);
	r_raw_size = p_blob.size();
	return packed;
}

Error unpack(const GeometryPageFile::PageEntry &p_entry, Vector<uint8_t> &r_bytes) {
	if (p_entry.raw_size == 0) {
		return OK;
	}
	Vector<uint8_t> raw;
	raw.resize(p_entry.raw_size);
	const int64_t size = Compression::decompress(raw.ptrw(), raw.size(), r_bytes.ptr(), r_bytes.size(), Compression::MODE_ZSTD);
	ERR_FAIL_COND_V(size != int64_t(p_entry.raw_size), ERR_FILE_CORRUPT);
	r_bytes = raw;
	return OK;
}

} // namespace

Error GeometryPageFile::save(const String &p_path, const GeometryPageBuilder::Output &p_pages) {
	Error err = OK;
	Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::WRITE, &err);
	ERR_FAIL_COND_V_MSG(f.is_null(), err, vformat("Can't write the geometry page file '%s'.", p_path));

	FileHeader header;
	header.root_count = p_pages.root_pages.size();
	header.page_count = p_pages.pages.size();
	header.group_count = p_pages.group_page.size();
	header.parent_count = p_pages.page_parents.size();
	ERR_FAIL_COND_V(p_pages.page_parent_offsets.size() != header.page_count + 1, ERR_INVALID_DATA);
	f->store_buffer(reinterpret_cast<const uint8_t *>(&header), sizeof(header));
	f->store_buffer(reinterpret_cast<const uint8_t *>(p_pages.page_parent_offsets.ptr()), p_pages.page_parent_offsets.size() * 4);
	f->store_buffer(reinterpret_cast<const uint8_t *>(p_pages.page_parents.ptr()), p_pages.page_parents.size() * 4);
	f->store_buffer(reinterpret_cast<const uint8_t *>(p_pages.group_page.ptr()), p_pages.group_page.size() * 4);
	f->store_buffer(p_pages.group_is_root.ptr(), p_pages.group_is_root.size());
	pad_to(f, (f->get_position() + 3) & ~uint64_t(3));

	const uint64_t table_at = f->get_position();
	LocalVector<PageEntry> entries;
	entries.resize(header.root_count + header.page_count);
	uint64_t at = align16(table_at + entries.size() * sizeof(PageEntry));
	LocalVector<Vector<uint8_t>> stored;
	stored.resize(entries.size());
	for (uint32_t i = 0; i < entries.size(); i++) {
		const Vector<uint8_t> &blob = i < header.root_count ? p_pages.root_pages[i] : p_pages.pages[i - header.root_count];
		stored[i] = pack(blob, entries[i].raw_size);
		entries[i].offset = at;
		entries[i].size = stored[i].size();
		at = align16(at + stored[i].size());
	}
	f->store_buffer(reinterpret_cast<const uint8_t *>(entries.ptr()), entries.size() * sizeof(PageEntry));
	for (uint32_t i = 0; i < entries.size(); i++) {
		pad_to(f, entries[i].offset);
		f->store_buffer(stored[i].ptr(), stored[i].size());
	}
	return f->get_error() == OK || f->get_error() == ERR_FILE_EOF ? OK : ERR_FILE_CANT_WRITE;
}

Error GeometryPageFile::load_tables(const String &p_path, GeometryPageBuilder::Output &r_pages, LocalVector<PageEntry> &r_entries) {
	Error err = OK;
	Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::READ, &err);
	ERR_FAIL_COND_V_MSG(f.is_null(), err, vformat("Can't open the geometry page file '%s'.", p_path));
	FileHeader header;
	ERR_FAIL_COND_V(f->get_buffer(reinterpret_cast<uint8_t *>(&header), sizeof(header)) != sizeof(header), ERR_FILE_CORRUPT);
	ERR_FAIL_COND_V_MSG(header.magic != MAGIC || header.version != VERSION, ERR_FILE_UNRECOGNIZED, vformat("'%s' is not a geometry page file of this version.", p_path));
	const uint64_t length = f->get_length();
	// Every table must fit in the file before anything is sized from the header.
	const uint64_t tables = uint64_t(header.page_count + 1) * 4 + uint64_t(header.parent_count) * 4 + uint64_t(header.group_count) * 5 + 3 +
			uint64_t(header.root_count + header.page_count) * sizeof(PageEntry);
	ERR_FAIL_COND_V(sizeof(header) + tables > length, ERR_FILE_CORRUPT);

	r_pages = GeometryPageBuilder::Output();
	r_pages.page_parent_offsets.resize(header.page_count + 1);
	r_pages.page_parents.resize(header.parent_count);
	r_pages.group_page.resize(header.group_count);
	r_pages.group_is_root.resize(header.group_count);
	f->get_buffer(reinterpret_cast<uint8_t *>(r_pages.page_parent_offsets.ptr()), r_pages.page_parent_offsets.size() * 4);
	f->get_buffer(reinterpret_cast<uint8_t *>(r_pages.page_parents.ptr()), r_pages.page_parents.size() * 4);
	f->get_buffer(reinterpret_cast<uint8_t *>(r_pages.group_page.ptr()), r_pages.group_page.size() * 4);
	f->get_buffer(r_pages.group_is_root.ptr(), r_pages.group_is_root.size());
	f->seek((f->get_position() + 3) & ~uint64_t(3));
	LocalVector<PageEntry> all;
	all.resize(header.root_count + header.page_count);
	f->get_buffer(reinterpret_cast<uint8_t *>(all.ptr()), all.size() * sizeof(PageEntry));
	for (const PageEntry &e : all) {
		ERR_FAIL_COND_V(e.offset + e.size > length || e.raw_size > (64u << 20), ERR_FILE_CORRUPT);
	}
	for (uint32_t i = 0; i < header.page_count; i++) {
		ERR_FAIL_COND_V(r_pages.page_parent_offsets[i] > r_pages.page_parent_offsets[i + 1] || r_pages.page_parent_offsets[i + 1] > header.parent_count, ERR_FILE_CORRUPT);
	}
	for (uint32_t i = 0; i < header.parent_count; i++) {
		ERR_FAIL_COND_V(r_pages.page_parents[i] >= header.page_count, ERR_FILE_CORRUPT);
	}
	for (uint32_t g = 0; g < header.group_count; g++) {
		ERR_FAIL_COND_V(r_pages.group_page[g] >= (r_pages.group_is_root[g] ? header.root_count : header.page_count), ERR_FILE_CORRUPT);
	}
	for (uint32_t i = 0; i < header.root_count; i++) {
		Vector<uint8_t> blob;
		blob.resize(all[i].size);
		f->seek(all[i].offset);
		ERR_FAIL_COND_V(f->get_buffer(blob.ptrw(), blob.size()) != uint64_t(blob.size()), ERR_FILE_CORRUPT);
		const Error unpacked = unpack(all[i], blob);
		ERR_FAIL_COND_V(unpacked != OK, unpacked);
		r_pages.root_pages.push_back(blob);
	}
	r_pages.pages.resize(header.page_count);
	r_entries.clear();
	for (uint32_t i = 0; i < header.page_count; i++) {
		r_entries.push_back(all[header.root_count + i]);
	}
	return OK;
}

Error GeometryPageFile::read_page(const String &p_path, const PageEntry &p_entry, Vector<uint8_t> &r_bytes) {
	Error err = OK;
	Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::READ, &err);
	ERR_FAIL_COND_V(f.is_null(), err);
	ERR_FAIL_COND_V(p_entry.offset + p_entry.size > f->get_length(), ERR_FILE_CORRUPT);
	r_bytes.resize(p_entry.size);
	f->seek(p_entry.offset);
	ERR_FAIL_COND_V(f->get_buffer(r_bytes.ptrw(), r_bytes.size()) != uint64_t(p_entry.size), ERR_FILE_CORRUPT);
	return unpack(p_entry, r_bytes);
}
