/**************************************************************************/
/*  shadow_view_slots.h                                                   */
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

#include "core/templates/rid.h"

// Which of the directional lights' shadow atlases a viewport draws into (docs/ideas/shadow-atlas-per-view.md). Each viewport
// that draws shadows holds one of its own while it goes on drawing, so what it keeps from one frame to the next stays there
// whatever the others draw. Slot 0 is shared: by what has no viewport (reflection probes), and by the viewports that come
// once every other slot is held.
class ShadowViewSlots {
public:
	static constexpr int MAX = 9;
	static constexpr int SHARED = 0;
	static constexpr uint64_t IDLE_FRAMES = 60; // Given back once its viewport has not drawn for so long.

private:
	struct Slot {
		RID viewport;
		uint64_t last_frame = 0;
		uint64_t draws = 0; // Views drawn into it, ever: what one left there holds while only it has drawn since.
		uint32_t holders = 0; // Counted up as one takes it anew.
		bool used = false;
	};
	Slot slots[MAX];
	int count = 1;

public:
	// How many the renderer has (1: only the shared one).
	void set_count(int p_count) { count = CLAMP(p_count, 1, MAX); }

	int find(RID p_viewport) const {
		for (int i = SHARED + 1; p_viewport.is_valid() && i < count; i++) {
			if (slots[i].used && slots[i].viewport == p_viewport) {
				return i;
			}
		}
		return SHARED;
	}

	// The slot p_viewport draws into in p_frame.
	int take(RID p_viewport, uint64_t p_frame) {
		int slot = find(p_viewport);
		for (int i = SHARED + 1; slot == SHARED && p_viewport.is_valid() && i < count; i++) {
			if (!slots[i].used) {
				slot = i;
			}
		}
		slots[slot].holders += slots[slot].used ? 0 : 1;
		slots[slot].viewport = slot == SHARED ? RID() : p_viewport;
		slots[slot].used = true;
		slots[slot].last_frame = p_frame;
		slots[slot].draws++;
		return slot;
	}

	uint64_t get_draws(int p_slot) const { return slots[p_slot].draws; }
	uint32_t get_holders(int p_slot) const { return slots[p_slot].holders; }

	// A slot nobody has drawn into for IDLE_FRAMES, now free again, or -1.
	int release_idle(uint64_t p_frame) {
		for (int i = 0; i < count; i++) {
			if (slots[i].used && p_frame > slots[i].last_frame + IDLE_FRAMES) {
				slots[i].used = false;
				slots[i].viewport = RID();
				slots[i].draws++; // Nothing drawn before holds.
				return i;
			}
		}
		return -1;
	}
};
