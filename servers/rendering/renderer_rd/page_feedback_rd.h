/**************************************************************************/
/*  page_feedback_rd.h                                                    */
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

#include "core/os/mutex.h"
#include "core/templates/hashfuncs.h"
#include "core/templates/local_vector.h"
#include "core/templates/rid.h"
#include "core/templates/safe_refcount.h"

// Page feedback for virtual textures (id Tech 5, van Waveren 2009; Call of Duty's terrain, Etienne, Advances 2023;
// Unreal's virtual texture feedback): a material writes PAGE_FEEDBACK, the page it wants at a pixel, and the colour
// pass stores one pixel of each 8 x 8 cell (another each frame) in a storage buffer. The consumer reads the requests
// a few frames later: the pages the view really shows, occluded and back-facing ones never asked for.
// Forward+ writes it in every draw. On Mobile a pixel shader that writes a buffer costs a phone its hidden surface removal,
// so a draw writes in one frame of TURNS (sc_page_feedback()) for one pixel of each 4 x 4 cell, and the buffer goes to
// the consumer once each draw has had its turn. Such a draw is depth tested late, so the nearest pixel keeps the cell. The
// renderers own it; null on the others and where the device has no buffer writes in fragment shaders.
class PageFeedbackRD {
public:
	static constexpr uint32_t CELLS = 480 * 270; // PAGE_FEEDBACK_CELLS: 8 x 8 cells up to 3840 x 2160
	static constexpr int BUFFERS = 3;
	static constexpr uint32_t TURNS = 8; // PAGE_FEEDBACK_TURNS, Mobile

private:
	static PageFeedbackRD *singleton;
	RID buffers[BUFFERS];
	RID unused_buffer; // get_unused_uniform_rid()
	bool in_flight[BUFFERS] = {};
	int current = -1;

	Mutex mutex;
	LocalVector<uint64_t> latest; // the last readback's requests (non-zero cells)
	uint64_t serial = 0;
	SafeNumeric<uint64_t> requested_msec; // the last time a consumer asked (request())
	uint64_t swapped_frame = UINT64_MAX;
	uint32_t turns = 1;

	// The requests; where the draws take turns also each cell's nearest depth, which is not read back.
	uint32_t _get_size() const { return CELLS * (turns > 1 ? 12 : 8); }
	void _create(int p_index);
	static void _handle_data(const Vector<uint8_t> &p_data, int p_index);

public:
	static PageFeedbackRD *get_singleton() { return singleton; }

	// Frames a readback covers: 1, or TURNS where the draws take turns.
	uint32_t get_turns() const { return turns; }
	// Whether a draw's turn is this frame (p_id: anything of its own that keeps).
	static bool is_turn(uint64_t p_id, uint64_t p_frame) { return (hash_one_uint64(p_id) + p_frame) % TURNS == 0; }

	// Render thread: the buffer the colour pass writes this frame (set 1, binding 47).
	RID get_uniform_rid();
	// Render thread: a buffer for the passes whose shaders never write the feedback (every depth-only pass: depth
	// pre-pass, shadows, SDFGI voxelisation, material and UV2 bakes; the write compiles out under MODE_RENDER_DEPTH). Their
	// sets must still provide binding 47, and binding the colour pass's buffer would order them after it in the frame
	// graph (a writeonly storage buffer counts as a write).
	RID get_unused_uniform_rid();
	// Render thread: reads back what the last frame wrote and gives the colour pass a cleared buffer.
	void swap();
	// Render thread, at the start of each scene render: swap() once a frame while a consumer asked within the last
	// second, so nothing is read back while no one asks.
	void begin_scene(uint64_t p_frame);
	// Any thread, each frame a consumer wants requests.
	void request();
	// Any thread: the latest readback's requests (raw 64-bit values, high word first; 0 cells left out) and its serial
	// (r_keys untouched when p_since is current).
	uint64_t take(uint64_t p_since, LocalVector<uint64_t> &r_keys);

	PageFeedbackRD(uint32_t p_turns = 1);
	~PageFeedbackRD();
};
