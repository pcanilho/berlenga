/**************************************************************************/
/*  geometry_page_file.h                                                  */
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

#include "core/string/ustring.h"
#include "geometry_page_builder.h"

// Page files of geometry streaming, stage B (docs/ideas/geometry-streaming-pool.md): one file per surface hierarchy,
// written next to the imported resource, so system memory holds only root pages and tables and every other page is
// read when the pool loads it (Nanite reads streaming pages from disk the same way).
//
// Layout, little endian, blobs 16-byte aligned:
//   FileHeader
//   u32 page_parent_offsets[page_count + 1], u32 page_parents[parent_count]
//   u32 group_page[group_count], u8 group_is_root[group_count] (padded to 4)
//   PageEntry roots[root_count], PageEntry pages[page_count]
//   blobs
class GeometryPageFile {
public:
	static constexpr uint32_t MAGIC = 0x46474542; // "BEGF"
	static constexpr uint32_t VERSION = 2; // 2: pages zstd-compressed when that makes them smaller.

	struct FileHeader {
		uint32_t magic = MAGIC;
		uint32_t version = VERSION;
		uint32_t root_count = 0;
		uint32_t page_count = 0;
		uint32_t group_count = 0;
		uint32_t parent_count = 0;
		uint32_t pad[2] = {};
	};
	static_assert(sizeof(FileHeader) == 32);

	struct PageEntry {
		uint64_t offset = 0;
		uint32_t size = 0; // Bytes in the file.
		uint32_t raw_size = 0; // The page's own size when stored zstd-compressed; 0: stored as it is.
	};
	static_assert(sizeof(PageEntry) == 16);

	static Error save(const String &p_path, const GeometryPageBuilder::Output &p_pages);
	// Everything but the streamed pages' bytes: r_pages.pages gets one empty entry per page; r_entries says where each
	// page is in the file.
	static Error load_tables(const String &p_path, GeometryPageBuilder::Output &r_pages, LocalVector<PageEntry> &r_entries);
	// One page; safe from any thread (each call opens the file).
	static Error read_page(const String &p_path, const PageEntry &p_entry, Vector<uint8_t> &r_bytes);
};
