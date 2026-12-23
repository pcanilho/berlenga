/**************************************************************************/
/*  server_sync_stats.h                                                   */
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

#include "core/typedefs.h"

#include <cstdint>

// Server read-backs (BERLENGA_SERVER_SYNC_STATS=N): every N drawn frames one SERVER_SYNC line with the calls of the
// main thread that waited for a server running on its own thread (--render-thread separate), by function, and one
// SERVER_SYNC_AT line per caller. Such a call stops the main thread until the server has run everything queued before
// it, so a settled frame should make none: tools/server_sync_check.py fails on one. Debug builds only; off (the
// default) costs one branch per waiting call.
class ServerSyncStats {
public:
	static inline int interval = 0; // frames per report, 0 = off
	static _FORCE_INLINE_ bool enabled() { return interval > 0; }

	static void init_from_environment();
	// A call on the main thread waited for its server.
	static void note(const char *p_function);
	// End of a main loop iteration (main thread).
	static void end_frame();
};
