/**************************************************************************/
/*  nvidia_driver_profile.h                                               */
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

#include <cstdint>

// Keeps a machine-wide NVIDIA driver setting from stopping DLSS Frame Generation: gives the running executable its own
// application profile in the driver (NVAPI DRS), whose settings win over the global profile's. Never writes to the
// global profile, and never changes a setting the user made for this executable (docs/ideas/frame-generation-profile.md).
//
// Plain C++ on a table of NVAPI entry points, so that the tests run it against a fake driver on any platform.
class NvidiaDriverProfile {
public:
	// nvapi64.dll's one export, nvapi_QueryInterface.
	typedef void *(*QueryInterfaceFunc)(uint32_t p_id);

	enum Mode {
		MODE_OFF, // Read and report only.
		MODE_ON, // Pin what stops frame generation.
		MODE_STRICT, // Also pin the global frame generation multiplier overrides.
		MODE_RESTORE, // Remove the pinned settings from the executable's profile.
	};

	enum Status {
		STATUS_UNAVAILABLE, // No NVIDIA driver, or no driver settings.
		STATUS_UNCHANGED, // Nothing had to be written.
		STATUS_WRITTEN,
		STATUS_ACCESS_DENIED, // The driver only takes the change from an administrator.
		STATUS_FAILED,
	};

	enum Source {
		SOURCE_NONE, // Set nowhere: the driver's default.
		SOURCE_GLOBAL,
		SOURCE_APPLICATION,
	};

	struct Value {
		Source source = SOURCE_NONE;
		uint32_t value = 0;
	};

	enum Setting {
		SETTING_SMOOTH_MOTION,
		SETTING_DLSSG_MODE,
		SETTING_DLSSG_MULTI_FRAME_COUNT,
		SETTING_DLSSG_DYNAMIC_COUNT_MAX,
		SETTING_DLSSG_DYNAMIC_TARGET_FPS,
		SETTING_MAX,
	};

	struct Report {
		Status status = STATUS_UNAVAILABLE;
		bool application_found = false; // The executable had a profile before this run.
		Value before[SETTING_MAX];
		Value after[SETTING_MAX];
		uint32_t changed = 0; // Bit per Setting.
		const char *failed_call = ""; // With status FAILED or ACCESS_DENIED.
		int error = 0; // Its NvAPI_Status.
	};

	// p_executable: the full path with forward slashes; p_profile_name: used only when the executable has no profile yet.
	// p_dynamic_supported: whether the graphics API can run Dynamic Multi Frame Generation (Direct3D 12 only).
	static Report apply(QueryInterfaceFunc p_query, const char16_t *p_executable, const char16_t *p_profile_name, Mode p_mode, bool p_dynamic_supported);

	// Whether the settings in force can keep generated frames from showing.
	static bool blocks_frame_generation(const Value (&p_values)[SETTING_MAX], bool p_dynamic_supported);
	static const char *setting_name(Setting p_setting);
};
