/**************************************************************************/
/*  server_sync_stats.cpp                                                 */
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

#include "server_sync_stats.h"

#include "core/object/script_language.h"
#include "core/os/os.h"
#include "core/string/print_string.h"
#include "core/string/ustring.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"

#ifdef __GLIBC__
#include <dlfcn.h>
#include <execinfo.h>
#endif

namespace {
// Main thread only.
HashMap<String, uint64_t> by_function;
HashMap<String, uint64_t> by_caller;
uint64_t calls = 0;
int frames = 0;

struct Count {
	String name;
	uint64_t count = 0;
	bool operator<(const Count &p_other) const { return count > p_other.count; }
};

LocalVector<Count> sorted(const HashMap<String, uint64_t> &p_map) {
	LocalVector<Count> list;
	for (const KeyValue<String, uint64_t> &kv : p_map) {
		list.push_back({ kv.key, kv.value });
	}
	list.sort();
	return list;
}

// The script line that made the call, and the engine's own frames as offsets for addr2line.
String caller() {
	String text;
	for (const Ref<ScriptBacktrace> &trace : ScriptServer::capture_script_backtraces()) {
		if (trace.is_valid() && trace->get_frame_count() > 0) {
			text += vformat("%s:%d (%s) ", trace->get_frame_file(0), trace->get_frame_line(0), trace->get_frame_function(0));
		}
	}
#ifdef __GLIBC__
	void *addresses[9];
	const int count = backtrace(addresses, 9);
	for (int i = 2; i < count; i++) {
		Dl_info info;
		if (dladdr(addresses[i], &info) && info.dli_fbase) {
			text += "+0x" + String::num_uint64(uint64_t(addresses[i]) - uint64_t(info.dli_fbase), 16) + " ";
		}
	}
#endif
	return text.strip_edges();
}
} // namespace

void ServerSyncStats::init_from_environment() {
	interval = MAX(0, OS::get_singleton()->get_environment("BERLENGA_SERVER_SYNC_STATS").to_int());
}

void ServerSyncStats::note(const char *p_function) {
	const String name = String(p_function).get_slice("::", String(p_function).get_slice_count("::") - 1);
	calls++;
	by_function[name]++;
	by_caller[name + " " + caller()]++;
}

void ServerSyncStats::end_frame() {
	if (++frames < interval) {
		return;
	}
	String line = vformat("SERVER_SYNC frames=%d calls=%d per_frame=%.2f", frames, calls, double(calls) / frames);
	for (const Count &c : sorted(by_function)) {
		line += vformat(" [%s %.2f]", c.name, double(c.count) / frames);
	}
	print_line(line);
	int shown = 0;
	for (const Count &c : sorted(by_caller)) {
		print_line(vformat("SERVER_SYNC_AT %.2f %s", double(c.count) / frames, c.name));
		if (++shown == 20) {
			break;
		}
	}
	by_function.clear();
	by_caller.clear();
	calls = 0;
	frames = 0;
}
