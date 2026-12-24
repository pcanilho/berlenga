/**************************************************************************/
/*  test_shadow_view_slots.cpp                                            */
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

#include "tests/test_macros.h"

TEST_FORCE_LINK(test_shadow_view_slots)

#include "servers/rendering/storage/shadow_view_slots.h"

namespace TestShadowViewSlots {

TEST_CASE("[ShadowViewSlots] A viewport keeps its slot while another draws in turn with it") {
	ShadowViewSlots slots;
	slots.set_count(ShadowViewSlots::MAX);
	const RID a = RID::from_uint64(1);
	const RID b = RID::from_uint64(2);
	const int slot_a = slots.take(a, 1);
	const int slot_b = slots.take(b, 1);
	CHECK(slot_a != ShadowViewSlots::SHARED);
	CHECK(slot_b != ShadowViewSlots::SHARED);
	CHECK(slot_a != slot_b);
	const uint64_t drawn = slots.get_draws(slot_a);
	slots.take(b, 2);
	CHECK(slots.take(a, 2) == slot_a);
	CHECK(slots.get_draws(slot_a) == drawn + 1); // Only its own draw since.
}

TEST_CASE("[ShadowViewSlots] What has no viewport, and viewports past the last slot, share one") {
	ShadowViewSlots slots;
	slots.set_count(3);
	CHECK(slots.take(RID(), 1) == ShadowViewSlots::SHARED);
	const int first = slots.take(RID::from_uint64(1), 1);
	const int second = slots.take(RID::from_uint64(2), 1);
	CHECK(first != ShadowViewSlots::SHARED);
	CHECK(second != ShadowViewSlots::SHARED);
	const uint64_t shared = slots.get_draws(ShadowViewSlots::SHARED);
	CHECK(slots.take(RID::from_uint64(3), 1) == ShadowViewSlots::SHARED);
	CHECK(slots.take(RID::from_uint64(4), 1) == ShadowViewSlots::SHARED);
	CHECK(slots.get_draws(ShadowViewSlots::SHARED) == shared + 2); // Neither finds there what it drew.

	ShadowViewSlots one; // A renderer with one atlas.
	CHECK(one.take(RID::from_uint64(1), 1) == ShadowViewSlots::SHARED);
	CHECK(one.find(RID::from_uint64(1)) == ShadowViewSlots::SHARED);
}

TEST_CASE("[ShadowViewSlots] A viewport that stops drawing gives its slot back") {
	ShadowViewSlots slots;
	slots.set_count(2);
	const RID a = RID::from_uint64(1);
	const RID b = RID::from_uint64(2);
	const int slot = slots.take(a, 10);
	const uint64_t drawn = slots.get_draws(slot);
	const uint32_t holders = slots.get_holders(slot);
	CHECK(slots.release_idle(10 + ShadowViewSlots::IDLE_FRAMES) == -1);
	CHECK(slots.take(b, 11) == ShadowViewSlots::SHARED);
	CHECK(slots.release_idle(11 + ShadowViewSlots::IDLE_FRAMES) == slot);
	CHECK(slots.release_idle(11 + ShadowViewSlots::IDLE_FRAMES) == -1);
	CHECK(slots.take(b, 72) == slot);
	CHECK(slots.find(a) == ShadowViewSlots::SHARED);
	CHECK(slots.get_draws(slot) > drawn + 1); // Whoever comes next does not take the old picture for its own.
	CHECK(slots.get_holders(slot) == holders + 1);
}

} // namespace TestShadowViewSlots
