/**************************************************************************/
/*  test_flow_loader.h                                                    */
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

#ifdef GODOT_PHYSX_FLOW

#include "../flow/flow_backend.h"

#include "tests/test_macros.h"

namespace TestFlowLoader {

// A build or release without the Flow runtime libraries must fail softly: Flow's own loader closed
// both handles unconditionally, and dlclose(NULL) crashed the engine.
TEST_CASE("[Modules][PhysX] Missing Flow libraries fail softly") {
	char err[512] = {};
	CHECK_FALSE(FlowBackend::acquire_library_named("nvflow_missing.dll", "nvflowext_missing.dll", err, sizeof(err)));
	CHECK(err[0] != '\0');
}

TEST_CASE("[Modules][PhysX] One of two Flow libraries missing fails softly") {
	char err[512] = {};
	// libc loads fine and has none of Flow's entry points.
#ifdef _WIN32
	CHECK_FALSE(FlowBackend::acquire_library_named("kernel32.dll", "nvflowext_missing.dll", err, sizeof(err)));
	CHECK_FALSE(FlowBackend::acquire_library_named("kernel32.dll", "kernel32.dll", err, sizeof(err)));
#else
	CHECK_FALSE(FlowBackend::acquire_library_named("libc.so.6", "libnvflowext_missing.so", err, sizeof(err)));
	CHECK_FALSE(FlowBackend::acquire_library_named("libc.so.6", "libc.so.6", err, sizeof(err)));
#endif
	CHECK(err[0] != '\0');
}

} // namespace TestFlowLoader

#endif // GODOT_PHYSX_FLOW
