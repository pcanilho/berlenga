/**************************************************************************/
/*  geometry_streaming.h                                                  */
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

#include "geometry_page_pool.h"
#include "core/object/worker_thread_pool.h"
#include "servers/rendering/storage/geometry_page_builder.h"
#include "servers/rendering/storage/geometry_page_file.h"

// Geometry streaming (docs/ideas/geometry-streaming-pool.md, steps 2 and 3): surfaces with a cluster LOD hierarchy
// hand over their pages (GeometryPageBuilder); root pages go to a small buffer of the surface's own, always resident,
// the rest stream through the fixed GeometryPagePool. Stage A (add_surface): every page stays in system memory here.
// Stage B (add_surface_from_file): only root pages and tables do; a page the pool loads is read from its page file on
// a low priority worker task and uploaded when the read lands, its slot held (and kept from eviction) meanwhile.
// A group's word turns resident only once its page is on the device and every page it depends on is too, so the
// cut never finds a finer group whose coarser data is still missing.
//
// Users of the hierarchy (the path tracer's cut, later the raster traversal) work per group, as agreed with the
// cluster BLAS step (docs/ideas/cluster-blas-main.md). Each group has a 64-bit residency word, as in nvpro
// vk_lod_clusters:
//   resident: the page's base (device address, or byte offset when the device has no buffer device addresses) with
//             the group's index in the page in the low bits (pages are PAGE_BYTES aligned), WORD_ROOT when the page is
//             a root page (a root page's base is its offset in the surface's root buffer, 16-byte aligned, so root
//             words keep the local index beside the base instead: see get_group_location())
//   missing:  WORD_MISSING | the frame it was last requested, so a group is requested once a frame.
// The words of every surface are mirrored to one storage buffer, each surface at its own offset (get_words_offset()),
// which the raster traversal binds (step 4): a bound buffer orders the traversal after this frame's word uploads in
// the RenderingDevice graph, which device address reads would not.
class GeometryStreaming {
public:
	static constexpr uint64_t WORD_MISSING = uint64_t(1) << 63;
	static constexpr uint64_t WORD_ROOT = uint64_t(1) << 62;
	static constexpr uint32_t INVALID = 0xFFFFFFFFu;

	struct GroupLocation {
		bool resident = false;
		bool root = false;
		uint32_t slot_or_root_page = INVALID; // Pool slot, or root page index.
		uint32_t page_group = 0; // Index of the group in its page's group table.
	};

private:
	struct Surface {
		bool used = false;
		uint32_t residency = INVALID;
		GeometryPageBuilder::Output pages;
		LocalVector<uint32_t> group_in_page; // Group's index in its page's group table.
		LocalVector<LocalVector<uint32_t>> page_groups; // Streamed page -> groups.
		LocalVector<uint32_t> root_page_offsets; // In root_buffer.
		// Each page's header, group table and cluster table (get_group_clusters()), kept on the host once the page's
		// bytes were seen: at add for root pages and stage A, when the read lands for stage B.
		LocalVector<Vector<uint8_t>> directories;
		LocalVector<Vector<uint8_t>> root_directories;
		RID root_buffer;
		uint64_t root_address = 0;
		LocalVector<uint64_t> words;
		// Hit-based streaming (hit_group()): per group, the narrowest object-space ray cone width a ray hit it with,
		// and the frame of that hit.
		LocalVector<float> demand;
		LocalVector<uint64_t> demand_frame;
		uint32_t words_offset = INVALID; // In the shared words buffer (64-bit words), set by _layout_words().
		bool words_dirty = true;
		// Stage B.
		String file_path;
		LocalVector<GeometryPageFile::PageEntry> entries;
		LocalVector<uint8_t> live; // Per streamed page: on the device and its words resident.
		LocalVector<uint32_t> awaiting_live; // Uploaded pages waiting for their parents to be live.
	};

	struct PendingRead {
		uint32_t surface = INVALID;
		uint32_t page = INVALID;
		uint32_t slot = INVALID;
		String path;
		GeometryPageFile::PageEntry entry;
		Vector<uint8_t> bytes;
		Error error = OK;
		WorkerThreadPool::TaskID task = WorkerThreadPool::INVALID_TASK_ID;
	};
	LocalVector<PendingRead *> pending_reads;
	static void _read_task(void *p_read);
	void _start_read(PendingRead *p_read);
	void _settle_live(Surface &r_surface);
	uint32_t _add(GeometryPageBuilder::Output &&p_pages, const String &p_file_path, LocalVector<GeometryPageFile::PageEntry> &&p_entries);

	RenderingDevice *rd = nullptr;
	GeometryPagePool pool;
	LocalVector<Surface> surfaces;
	LocalVector<uint32_t> free_surfaces;
	LocalVector<uint32_t> residency_owner; // Residency surface id -> this class's surface id.
	uint64_t frame = 1;

	// Every surface's words, packed (_layout_words() reassigns the offsets when a new surface does not fit or holes from
	// removed ones pile up, and uploads them all).
	RID words_buffer;
	uint32_t words_capacity = 0; // 64-bit words.
	uint32_t words_end = 0; // First free word after the last surface.
	uint32_t words_holes = 0; // Words of removed surfaces below words_end.
	bool words_layout_dirty = false;
	uint32_t words_serial = 0; // Counts the relayouts: word indices from before one name other groups.
	void _layout_words();

	static const uint8_t *_page_source(void *p_self, uint32_t p_surface, uint32_t p_page, uint32_t &r_size);
	uint64_t _resident_word(const Surface &p_surface, uint32_t p_group) const;
	_FORCE_INLINE_ Surface *_surface(uint32_t p_surface) {
		return p_surface < surfaces.size() && surfaces[p_surface].used ? &surfaces[p_surface] : nullptr;
	}
	_FORCE_INLINE_ const Surface *_surface(uint32_t p_surface) const {
		return p_surface < surfaces.size() && surfaces[p_surface].used ? &surfaces[p_surface] : nullptr;
	}

public:
	bool initialize(RenderingDevice *p_rd, uint64_t p_pool_bytes = 0); // 0: from the settings.
	static void self_test(RenderingDevice *p_rd);
	void finalize();
	bool is_initialized() const { return pool.is_initialized(); }
	GeometryPagePool &get_pool() { return pool; }

	// Takes the surface's pages; returns its id (INVALID on failure).
	uint32_t add_surface(GeometryPageBuilder::Output &&p_pages);
	// Stage B: the surface's page file (GeometryPageFile::save); INVALID when it can't be read.
	uint32_t add_surface_from_file(const String &p_path);
	uint32_t get_pending_reads() const { return pending_reads.size(); }
	void remove_surface(uint32_t p_surface);

	void begin_frame(uint64_t p_frame);
	// The cut found a group missing; p_priority = projected error / threshold of what it draws instead.
	void request_group(uint32_t p_surface, uint32_t p_group, float p_priority);
	// The cut drew, or a ray hit, a resident group (hit-based ageing).
	void touch_group(uint32_t p_surface, uint32_t p_group);
	// A ray hit a resident group with a cone p_width wide (object space) at the hit: touches it (hit-based ageing,
	// nvpro vk_lod_clusters hit streaming) and records the demand get_group_demand() reports.
	void hit_group(uint32_t p_surface, uint32_t p_group, float p_width);
	// The detail rays asked of the group lately: the narrowest cone width that hit it, relaxed by about one level (x2) every
	// DEMAND_RELAX_FRAMES frames since, INF once DEMAND_FRAMES pass without a hit.
	float get_group_demand(uint32_t p_surface, uint32_t p_group) const;
	static constexpr uint32_t DEMAND_RELAX_FRAMES = 16;
	static constexpr uint32_t DEMAND_FRAMES = 48; // nvpro: the age threshold (16) plus 32.
	// Uploads this frame's pages and the changed residency words.
	GeometryPagePool::Frame process();

	bool has_surface(uint32_t p_surface) const { return _surface(p_surface) != nullptr; }
	uint32_t get_group_count(uint32_t p_surface) const {
		const Surface *s = _surface(p_surface);
		return s != nullptr ? s->words.size() : 0;
	}
	uint64_t get_group_word(uint32_t p_surface, uint32_t p_group) const;
	bool is_group_resident(uint32_t p_surface, uint32_t p_group) const { return (get_group_word(p_surface, p_group) & WORD_MISSING) == 0; }
	GroupLocation get_group_location(uint32_t p_surface, uint32_t p_group) const;
	// A resident group's clusters as its page holds them: the page's device address and the page's own tables (the
	// cluster rows of the group are clusters[0 .. cluster_count - 1]). False when the group is not resident, or its
	// page's tables were never seen (a device without buffer device addresses).
	struct GroupClusters {
		uint64_t page_address = 0;
		const GeometryPageBuilder::PageHeader *header = nullptr;
		const GeometryPageBuilder::PageCluster *clusters = nullptr;
		uint32_t cluster_count = 0;
	};
	bool get_group_clusters(uint32_t p_surface, uint32_t p_group, GroupClusters &r_clusters) const;
	RID get_root_buffer(uint32_t p_surface) const;
	// The shared words buffer (64-bit words; valid after process()) and the surface's first word in it (INVALID until
	// the process() after add_surface()). The buffer is replaced when it grows: fetch it every frame.
	RID get_words_buffer() const { return words_buffer; }
	uint32_t get_words_capacity() const { return words_capacity; }
	uint32_t get_words_offset(uint32_t p_surface) const;
	uint32_t get_words_serial() const { return words_serial; }
	uint64_t get_root_address(uint32_t p_surface) const;
	uint64_t get_frame() const { return frame; }
	// Error threshold multiplier for the users (>= 1): the pool is short of room for what they ask.
	float quality_scale() const { return pool.is_initialized() ? pool.get_residency().quality_scale() : 1.0f; }

	~GeometryStreaming() { finalize(); }
};
