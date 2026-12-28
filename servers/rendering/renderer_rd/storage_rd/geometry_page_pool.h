/**************************************************************************/
/*  geometry_page_pool.h                                                  */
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

#include "servers/rendering/rendering_device.h"
#include "servers/rendering/storage/geometry_page_residency.h"

// The fixed video memory pool of streamed geometry pages (docs/ideas/geometry-streaming-pool.md): one storage buffer
// of PAGE_BYTES slots, created once at its full size (the fork's Vulkan driver keeps sparse binding off, so the pool
// never grows; when it is full, detail drops through quality_scale() instead). The residency decides what goes where;
// this class owns the buffer and uploads the pages a plan loads.
//
// Size: rendering/streaming/geometry_pool_mb, 0 = auto (video memory budget / 24, 256 MB to 2 GB: about 970 MB on a
// 24 GB card, where the river valley needs 813 MB at full detail; RTX Mega Geometry 2.0 defaults to 2 GB). Uploads a frame:
// rendering/streaming/max_page_uploads (64 = 8 MB).
class GeometryPagePool {
public:
	static constexpr uint32_t PAGE_BYTES = 128 * 1024; // Nanite's streaming page. Not PAGE_SIZE: Android and Emscripten define that macro.

	// Bytes of a page (at most PAGE_BYTES), valid until the call returns. Stage A: pages kept in system memory. nullptr
	// with r_size 0: not in memory yet (stage B, read from disk); the load is listed in Frame::deferred and the caller
	// uploads it with upload() when the read lands (its slot is already taken).
	typedef const uint8_t *(*PageSource)(void *p_userdata, uint32_t p_surface, uint32_t p_page, uint32_t &r_size);

	struct Frame {
		GeometryPageResidency::Plan plan;
		LocalVector<GeometryPageResidency::Load> deferred;
		uint64_t uploaded_bytes = 0;
	};

private:
	RenderingDevice *rd = nullptr;
	RID buffer;
	uint64_t buffer_size = 0; // Bytes of the slots (the buffer holds up to PAGE_BYTES more, see slot_base).
	uint64_t address = 0; // Device address of the buffer, 0 without buffer device addresses.
	// Offset of slot 0 in the buffer: residency words keep a group's index in the low bits of its page's address, so
	// every slot's address must be PAGE_BYTES aligned. A small pool may be suballocated at any 256 byte offset.
	uint64_t slot_base = 0;
	GeometryPageResidency residency;
	PageSource source = nullptr;
	void *source_userdata = nullptr;

public:
	static uint64_t pool_size_from_settings(uint64_t p_video_memory_budget);

	bool initialize(RenderingDevice *p_rd, PageSource p_source, void *p_userdata, uint64_t p_pool_bytes = 0); // 0: from the settings.
	void finalize();
	bool is_initialized() const { return buffer.is_valid(); }

	GeometryPageResidency &get_residency() { return residency; }
	const GeometryPageResidency &get_residency() const { return residency; }
	RID get_buffer() const { return buffer; }
	uint64_t get_slot_offset(uint32_t p_slot) const { return slot_base + uint64_t(p_slot) * PAGE_BYTES; } // In the buffer.
	uint64_t get_slot_address(uint32_t p_slot) const { return address != 0 ? address + get_slot_offset(p_slot) : 0; }
	uint64_t get_size() const { return buffer_size; }
	uint64_t get_address() const { return address; } // Of the buffer (not slot 0); 0 without buffer device addresses.

	// Plans this frame's loads and evictions after the requests and touches, and uploads the loaded pages into their
	// slots (RD orders the uploads before the frame's draws). The caller patches its residency table from the plan.
	Frame process(); // After get_residency().begin_frame() and this frame's requests and touches.

	void upload(uint32_t p_slot, const uint8_t *p_data, uint32_t p_size);

	~GeometryPagePool() { finalize(); }
};
