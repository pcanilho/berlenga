/**************************************************************************/
/*  geometry_page_pool.cpp                                                */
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

#include "geometry_page_pool.h"

#include "core/config/project_settings.h"

uint64_t GeometryPagePool::pool_size_from_settings(uint64_t p_video_memory_budget) {
	const uint64_t mb = 1024 * 1024;
	const int64_t setting = GLOBAL_GET("rendering/streaming/geometry_pool_mb");
	uint64_t size = setting > 0 ? uint64_t(MIN(setting, int64_t(2048))) * mb : CLAMP(p_video_memory_budget / 48, 256 * mb, 2048 * mb);
	return MAX(size / PAGE_BYTES, uint64_t(1)) * PAGE_BYTES;
}

bool GeometryPagePool::initialize(RenderingDevice *p_rd, PageSource p_source, void *p_userdata, uint64_t p_pool_bytes) {
	ERR_FAIL_COND_V(buffer.is_valid(), false);
	ERR_FAIL_NULL_V(p_rd, false);
	ERR_FAIL_NULL_V(p_source, false);
	rd = p_rd;
	source = p_source;
	source_userdata = p_userdata;
	buffer_size = p_pool_bytes > 0 ? MAX(p_pool_bytes / PAGE_BYTES, uint64_t(1)) * PAGE_BYTES : pool_size_from_settings(rd->get_video_memory_budget());
	// Hit shading and the mesh stage read pages by device address; cluster acceleration structures build from them.
	BitField<RenderingDevice::BufferCreationBits> creation_bits = 0;
	if (rd->has_feature(RenderingDevice::SUPPORTS_BUFFER_DEVICE_ADDRESS)) {
		creation_bits.set_flag(RenderingDevice::BUFFER_CREATION_DEVICE_ADDRESS_BIT);
		creation_bits.set_flag(RenderingDevice::BUFFER_CREATION_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT);
	}
	const bool device_address = creation_bits.has_flag(RenderingDevice::BUFFER_CREATION_DEVICE_ADDRESS_BIT);
	// Room to align slot 0 (see slot_base): a dedicated allocation is aligned already, a suballocated one is not.
	const uint64_t allocation_size = buffer_size + (device_address ? PAGE_BYTES : 0);
	buffer = rd->storage_buffer_create(uint32_t(allocation_size), {}, 0, creation_bits);
	ERR_FAIL_COND_V_MSG(buffer.is_null(), false, vformat("Could not create the %d MB geometry pool.", int64_t(buffer_size / (1024 * 1024))));
	rd->set_resource_name(buffer, "Geometry pool"); // RD memory categories: geometry_pool.
	address = device_address ? rd->buffer_get_device_address(buffer) : 0;
	slot_base = address != 0 ? ((address + PAGE_BYTES - 1) & ~uint64_t(PAGE_BYTES - 1)) - address : 0;

	GeometryPageResidency::Settings settings;
	settings.slot_count = uint32_t(buffer_size / PAGE_BYTES);
	settings.max_loads_per_frame = MAX(int(GLOBAL_GET("rendering/streaming/max_page_uploads")), 1);
	settings.min_age_frames = MAX(int(GLOBAL_GET("rendering/streaming/min_page_age_frames")), 1);
	residency.configure(settings);
	return true;
}

void GeometryPagePool::finalize() {
	if (buffer.is_valid() && rd != nullptr) {
		rd->free_rid(buffer);
	}
	buffer = RID();
	buffer_size = 0;
	address = 0;
	slot_base = 0;
}

GeometryPagePool::Frame GeometryPagePool::process() {
	Frame frame;
	ERR_FAIL_COND_V(buffer.is_null(), frame);
	frame.plan = residency.plan();
	for (const GeometryPageResidency::Load &load : frame.plan.loads) {
		uint32_t size = 0;
		const uint8_t *data = source(source_userdata, load.surface, load.page, size);
		if (data == nullptr && size == 0) {
			frame.deferred.push_back(load);
			continue;
		}
		ERR_CONTINUE(data == nullptr || size > PAGE_BYTES);
		upload(load.slot, data, size);
		frame.uploaded_bytes += size;
	}
	return frame;
}

void GeometryPagePool::upload(uint32_t p_slot, const uint8_t *p_data, uint32_t p_size) {
	ERR_FAIL_COND(buffer.is_null() || p_size == 0 || p_size > PAGE_BYTES);
	ERR_FAIL_COND((uint64_t(p_slot) + 1) * PAGE_BYTES > buffer_size);
	rd->buffer_update(buffer, uint32_t(get_slot_offset(p_slot)), p_size, p_data);
}
