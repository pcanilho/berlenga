/**************************************************************************/
/*  test_rendering_device_graph_usages.cpp                                */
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

TEST_FORCE_LINK(test_rendering_device_graph_usages)

#include "servers/rendering/rendering_device_graph.h"

namespace TestRenderingDeviceGraphUsages {

using RDG = RenderingDeviceGraph;
using RDD = RenderingDeviceDriver;

TEST_CASE("[RenderingDeviceGraph] Indirect arguments in a buffer the same list writes stay visible to the dispatch") {
	RDG::ResourceUsage usage = RDG::RESOURCE_USAGE_NONE;
	BitField<RDD::BarrierAccessBits> second = {};
	CHECK_FALSE(RDG::join_buffer_usages(RDG::RESOURCE_USAGE_STORAGE_BUFFER_READ_WRITE, RDG::RESOURCE_USAGE_INDIRECT_BUFFER_READ, usage, second));
	CHECK(usage == RDG::RESOURCE_USAGE_STORAGE_BUFFER_READ_WRITE);
	CHECK(second.has_flag(RDD::BARRIER_ACCESS_INDIRECT_COMMAND_READ_BIT));
}

TEST_CASE("[RenderingDeviceGraph] A write after a read of the same buffer in one list becomes the tracked usage") {
	RDG::ResourceUsage usage = RDG::RESOURCE_USAGE_NONE;
	BitField<RDD::BarrierAccessBits> second = {};
	CHECK(RDG::join_buffer_usages(RDG::RESOURCE_USAGE_INDIRECT_BUFFER_READ, RDG::RESOURCE_USAGE_STORAGE_BUFFER_READ_WRITE, usage, second));
	CHECK(usage == RDG::RESOURCE_USAGE_STORAGE_BUFFER_READ_WRITE);
	CHECK(second.has_flag(RDD::BARRIER_ACCESS_INDIRECT_COMMAND_READ_BIT));
}

TEST_CASE("[RenderingDeviceGraph] Two reads of a buffer in one list keep the first and add the second's access") {
	RDG::ResourceUsage usage = RDG::RESOURCE_USAGE_NONE;
	BitField<RDD::BarrierAccessBits> second = {};
	CHECK_FALSE(RDG::join_buffer_usages(RDG::RESOURCE_USAGE_STORAGE_BUFFER_READ, RDG::RESOURCE_USAGE_VERTEX_BUFFER_READ, usage, second));
	CHECK(usage == RDG::RESOURCE_USAGE_STORAGE_BUFFER_READ);
	CHECK(int64_t(second) == int64_t(RDD::BARRIER_ACCESS_VERTEX_ATTRIBUTE_READ_BIT));
}

TEST_CASE("[RenderingDeviceGraph] The same usage again adds nothing") {
	RDG::ResourceUsage usage = RDG::RESOURCE_USAGE_NONE;
	BitField<RDD::BarrierAccessBits> second = {};
	CHECK_FALSE(RDG::join_buffer_usages(RDG::RESOURCE_USAGE_STORAGE_BUFFER_READ, RDG::RESOURCE_USAGE_STORAGE_BUFFER_READ, usage, second));
	CHECK(usage == RDG::RESOURCE_USAGE_STORAGE_BUFFER_READ);
	CHECK(second.is_empty());
}

} // namespace TestRenderingDeviceGraphUsages
