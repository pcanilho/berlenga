/**************************************************************************/
/*  page_feedback_rd.cpp                                                  */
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

#include "page_feedback_rd.h"

#include "core/object/callable_mp.h"
#include "core/os/os.h"
#include "core/templates/hash_map.h"
#include "servers/rendering/rendering_device.h"

PageFeedbackRD *PageFeedbackRD::singleton = nullptr;

void PageFeedbackRD::_create(int p_index) {
	RD *rd = RD::get_singleton();
	buffers[p_index] = rd->storage_buffer_create(_get_size());
	rd->set_resource_name(buffers[p_index], "PageFeedback_" + itos(p_index));
	rd->buffer_clear(buffers[p_index], 0, _get_size());
}

RID PageFeedbackRD::get_uniform_rid() {
	if (current < 0) {
		current = 0;
		_create(0);
	}
	return buffers[current];
}

RID PageFeedbackRD::get_unused_uniform_rid() {
	if (unused_buffer.is_null()) {
		RD *rd = RD::get_singleton();
		unused_buffer = rd->storage_buffer_create(8); // one uvec2: nothing writes it
		rd->set_resource_name(unused_buffer, "PageFeedback_unused");
		rd->storage_buffer_set_stand_in(unused_buffer);
	}
	return unused_buffer;
}

void PageFeedbackRD::swap() {
	RD *rd = RD::get_singleton();
	if (current < 0) {
		get_uniform_rid();
		return;
	}
	int next = -1;
	for (int i = 1; i < BUFFERS; i++) {
		const int j = (current + i) % BUFFERS;
		if (!in_flight[j]) {
			next = j;
			break;
		}
	}
	if (next < 0) {
		return; // every other buffer still on its way back: keep writing this one
	}
	in_flight[current] = true;
	rd->buffer_get_data_async(buffers[current], callable_mp_static(&PageFeedbackRD::_handle_data).bind(current), 0, CELLS * 8);
	if (buffers[next].is_null()) {
		_create(next);
	} else {
		rd->buffer_clear(buffers[next], 0, _get_size());
	}
	current = next;
}

void PageFeedbackRD::_handle_data(const Vector<uint8_t> &p_data, int p_index) {
	PageFeedbackRD *self = singleton;
	if (!self) {
		return;
	}
	self->in_flight[p_index] = false;
	const uint32_t *w = reinterpret_cast<const uint32_t *>(p_data.ptr());
	const uint32_t n = uint32_t(p_data.size()) / 8;
	LocalVector<uint64_t> keys;
	for (uint32_t i = 0; i < n; i++) {
		if (w[i * 2] != 0 || w[i * 2 + 1] != 0) {
			keys.push_back((uint64_t(w[i * 2]) << 32) | uint64_t(w[i * 2 + 1]));
		}
	}
	if (OS::get_singleton()->has_environment("PAGE_FEEDBACK_DEBUG")) {
		HashMap<uint64_t, int> distinct;
		for (uint64_t k : keys) {
			distinct[k]++;
		}
		String t;
		int shown = 0;
		for (const KeyValue<uint64_t, int> &kv : distinct) {
			if (shown++ < 6) {
				t += vformat(" %x:%d", kv.key, kv.value);
			}
		}
		print_line(vformat("PageFeedbackRD: buffer %d read back, %d bytes, %d requests, %d distinct:", p_index, p_data.size(), keys.size(), distinct.size()) + t);
	}
	MutexLock lock(self->mutex);
	self->latest = keys;
	self->serial++;
}

void PageFeedbackRD::request() {
	requested_msec.set(OS::get_singleton()->get_ticks_msec());
}

void PageFeedbackRD::begin_scene(uint64_t p_frame) {
	if (p_frame == swapped_frame) {
		return;
	}
	const uint64_t asked = requested_msec.get();
	if (asked == 0 || OS::get_singleton()->get_ticks_msec() - asked > 1000) {
		return;
	}
	if (swapped_frame != UINT64_MAX && p_frame - swapped_frame < turns) {
		return; // some draws have not had their turn yet (counted from the last swap: a view may be drawn in odd frames only)
	}
	swapped_frame = p_frame;
	swap();
}

uint64_t PageFeedbackRD::take(uint64_t p_since, LocalVector<uint64_t> &r_keys) {
	MutexLock lock(mutex);
	if (serial != p_since) {
		r_keys = latest;
	}
	return serial;
}

PageFeedbackRD::PageFeedbackRD(uint32_t p_turns) :
		turns(p_turns) {
	singleton = this;
}

PageFeedbackRD::~PageFeedbackRD() {
	RD *rd = RD::get_singleton();
	for (int i = 0; i < BUFFERS; i++) {
		if (buffers[i].is_valid() && rd) {
			rd->free_rid(buffers[i]);
		}
	}
	if (unused_buffer.is_valid() && rd) {
		rd->free_rid(unused_buffer);
	}
	// Another renderer may have been made meanwhile (the path tracer's replaces the plain one): it stays.
	if (singleton == this) {
		singleton = nullptr;
	}
}
