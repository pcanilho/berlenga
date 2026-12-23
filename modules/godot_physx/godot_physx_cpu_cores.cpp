/**************************************************************************/
/*  godot_physx_cpu_cores.cpp                                             */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

#include "godot_physx_cpu_cores.h"

#include "core/os/os.h"

#if defined(__ANDROID__)
#include <cstdio>
#elif defined(__APPLE__)
#include <TargetConditionals.h>
#include <sys/sysctl.h>
#endif

#if defined(__ANDROID__)
// One integer from a sysfs file, or -1.
static long _read_sysfs_long(const char *p_path) {
	FILE *f = fopen(p_path, "r");
	if (f == nullptr) {
		return -1;
	}
	long value = -1;
	if (fscanf(f, "%ld", &value) != 1) {
		value = -1;
	}
	fclose(f);
	return value;
}
#endif

int godot_physx_performance_core_count() {
#if defined(__ANDROID__)
	// The kernel's per-core capacity (arm64 energy model, 0..1024) where present,
	// otherwise each core's top frequency, which ranks the same cores on the
	// same chip.
	const int count = OS::get_singleton()->get_processor_count();
	if (count <= 0 || count > 256) {
		return -1;
	}
	long values[256];
	for (const char *pattern : { "/sys/devices/system/cpu/cpu%d/cpu_capacity", "/sys/devices/system/cpu/cpu%d/cpufreq/cpuinfo_max_freq" }) {
		long slowest = -1;
		bool all = true;
		for (int i = 0; i < count; i++) {
			char path[96];
			snprintf(path, sizeof(path), pattern, i);
			values[i] = _read_sysfs_long(path);
			if (values[i] <= 0) {
				all = false;
				break;
			}
			slowest = slowest < 0 ? values[i] : MIN(slowest, values[i]);
		}
		if (!all) {
			continue;
		}
		int big = 0;
		for (int i = 0; i < count; i++) {
			big += values[i] >= 2 * slowest ? 1 : 0;
		}
		// No core twice as fast as the slowest: one class of core, all fast.
		return big > 0 ? big : count;
	}
	return -1;
#elif defined(__APPLE__) && TARGET_OS_IPHONE
	int value = 0;
	size_t size = sizeof(value);
	if (sysctlbyname("hw.perflevel0.logicalcpu", &value, &size, nullptr, 0) == 0 && value > 0) {
		return value;
	}
	return -1;
#else
	return -1;
#endif
}
