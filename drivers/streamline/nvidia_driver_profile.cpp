/**************************************************************************/
/*  nvidia_driver_profile.cpp                                             */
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

#include "nvidia_driver_profile.h"

#include <thirdparty/misc/nvapi_minimal.h>

#include <cstring>

#if defined(_WIN32) && !defined(_WIN64)
#define NVAPI_CALL __cdecl
#else
#define NVAPI_CALL
#endif

namespace {

// NvAPI_Status values (nvapi_lite_common.h, R620).
constexpr int NVAPI_STATUS_OK = 0;
constexpr int NVAPI_STATUS_INVALID_USER_PRIVILEGE = -137;
constexpr int NVAPI_STATUS_SETTING_NOT_FOUND = -160;
constexpr int NVAPI_STATUS_EXECUTABLE_NOT_FOUND = -166;
constexpr int NVAPI_STATUS_ACCESS_DENIED = -175;

// EValues_NGX_DLSSG_MODE (NvApiDriverSettings.h, R620).
constexpr uint32_t DLSSG_MODE_OFF = 1;
constexpr uint32_t DLSSG_MODE_DYNAMIC = 4;

// Setting ids: NvApiDriverSettings.h, but for Smooth Motion, which NVIDIA does not document (the id is NVIDIA Profile
// Inspector's, "Smooth Motion - Enable", driver 571.86 and newer).
constexpr struct {
	uint32_t id;
	const char *name;
} settings[NvidiaDriverProfile::SETTING_MAX] = {
	{ 0xB0D384C0, "Smooth Motion" },
	{ 0x10308298, "DLSS frame generation mode" },
	{ 0x104D6667, "DLSS multi-frame count" },
	{ 0x10562D0F, "DLSS dynamic multi-frame count" },
	{ 0x10CF4125, "DLSS dynamic target frame rate" },
};

// The structures' sizes are part of NVAPI's versioned ABI.
static_assert(sizeof(NVDRS_SETTING) == 12320);
static_assert(sizeof(NVDRS_APPLICATION) == 20492);
static_assert(sizeof(NVDRS_PROFILE) == 4116);

struct Nvapi {
	int(NVAPI_CALL *initialize)();
	int(NVAPI_CALL *unload)();
	int(NVAPI_CALL *create_session)(NvDRSSessionHandle *);
	int(NVAPI_CALL *destroy_session)(NvDRSSessionHandle);
	int(NVAPI_CALL *load_settings)(NvDRSSessionHandle);
	int(NVAPI_CALL *save_settings)(NvDRSSessionHandle);
	int(NVAPI_CALL *find_application)(NvDRSSessionHandle, NvU16 *, NvDRSProfileHandle *, NVDRS_APPLICATION *);
	int(NVAPI_CALL *find_profile)(NvDRSSessionHandle, NvU16 *, NvDRSProfileHandle *);
	int(NVAPI_CALL *get_global_profile)(NvDRSSessionHandle, NvDRSProfileHandle *);
	int(NVAPI_CALL *create_profile)(NvDRSSessionHandle, NVDRS_PROFILE *, NvDRSProfileHandle *);
	int(NVAPI_CALL *create_application)(NvDRSSessionHandle, NvDRSProfileHandle, NVDRS_APPLICATION *);
	int(NVAPI_CALL *get_setting)(NvDRSSessionHandle, NvDRSProfileHandle, NvU32, NVDRS_SETTING *);
	int(NVAPI_CALL *set_setting)(NvDRSSessionHandle, NvDRSProfileHandle, NVDRS_SETTING *);
	int(NVAPI_CALL *delete_setting)(NvDRSSessionHandle, NvDRSProfileHandle, NvU32);

	template <typename T>
	static bool get(NvidiaDriverProfile::QueryInterfaceFunc p_query, uint32_t p_id, T &r_func) {
		r_func = reinterpret_cast<T>(p_query(p_id));
		return r_func != nullptr;
	}

	// Function ids: nvapi_interface.h.
	bool load(NvidiaDriverProfile::QueryInterfaceFunc p_query) {
		return get(p_query, 0x0150E828, initialize) &&
				get(p_query, 0xD22BDD7E, unload) &&
				get(p_query, 0x0694D52E, create_session) &&
				get(p_query, 0xDAD9CFF8, destroy_session) &&
				get(p_query, 0x375DBD6B, load_settings) &&
				get(p_query, 0xFCBC7E14, save_settings) &&
				get(p_query, 0xEEE566B2, find_application) &&
				get(p_query, 0x7E4A9A0B, find_profile) &&
				get(p_query, 0x617BFF9F, get_global_profile) &&
				get(p_query, 0xCC176068, create_profile) &&
				get(p_query, 0x4347A9DE, create_application) &&
				get(p_query, 0x73BF8338, get_setting) &&
				get(p_query, 0x577DD202, set_setting) &&
				get(p_query, 0xE4A26362, delete_setting);
	}
};

// False when p_from does not fit NVAPI's fixed string: a cut path would name another executable.
bool copy_string(NvAPI_UnicodeString &r_to, const char16_t *p_from) {
	for (int i = 0; i < NVAPI_UNICODE_STRING_MAX; i++) {
		r_to[i] = p_from[i];
		if (p_from[i] == 0) {
			return i > 0;
		}
	}
	return false;
}

struct Session {
	Nvapi &nvapi;
	NvidiaDriverProfile::Report &report;
	NvDRSSessionHandle handle = nullptr;
	NvDRSProfileHandle application = nullptr;
	NvDRSProfileHandle global = nullptr;

	Session(Nvapi &p_nvapi, NvidiaDriverProfile::Report &p_report) :
			nvapi(p_nvapi), report(p_report) {}

	~Session() {
		if (handle) {
			nvapi.destroy_session(handle);
		}
		nvapi.unload();
	}

	bool check(const char *p_call, int p_status) {
		if (p_status == NVAPI_STATUS_OK) {
			return true;
		}
		const bool denied = p_status == NVAPI_STATUS_INVALID_USER_PRIVILEGE || p_status == NVAPI_STATUS_ACCESS_DENIED;
		report.status = denied ? NvidiaDriverProfile::STATUS_ACCESS_DENIED : NvidiaDriverProfile::STATUS_FAILED;
		report.failed_call = p_call;
		report.error = p_status;
		return false;
	}

	// A value the profile holds itself; NVAPI also answers with inherited ones, marked by their location.
	bool read_own(NvDRSProfileHandle p_profile, uint32_t p_id, uint32_t &r_value) {
		if (p_profile == nullptr) {
			return false;
		}
		NVDRS_SETTING setting = {};
		setting.version = NVDRS_SETTING_VER;
		if (nvapi.get_setting(handle, p_profile, p_id, &setting) != NVAPI_STATUS_OK || setting.settingType != NVDRS_DWORD_TYPE || setting.settingLocation != NVDRS_CURRENT_PROFILE_LOCATION) {
			return false;
		}
		r_value = setting.u32CurrentValue;
		return true;
	}

	void read(NvidiaDriverProfile::Value (&r_values)[NvidiaDriverProfile::SETTING_MAX]) {
		for (int i = 0; i < NvidiaDriverProfile::SETTING_MAX; i++) {
			NvidiaDriverProfile::Value v;
			if (read_own(application, settings[i].id, v.value)) {
				v.source = NvidiaDriverProfile::SOURCE_APPLICATION;
			} else if (read_own(global, settings[i].id, v.value)) {
				v.source = NvidiaDriverProfile::SOURCE_GLOBAL;
			}
			r_values[i] = v;
		}
	}
};

} // namespace

bool NvidiaDriverProfile::blocks_frame_generation(const Value (&p_values)[SETTING_MAX], bool p_dynamic_supported) {
	const uint32_t mode = p_values[SETTING_DLSSG_MODE].value;
	return p_values[SETTING_SMOOTH_MOTION].value != 0 || mode == DLSSG_MODE_OFF || (mode == DLSSG_MODE_DYNAMIC && !p_dynamic_supported);
}

const char *NvidiaDriverProfile::setting_name(Setting p_setting) {
	return settings[p_setting].name;
}

NvidiaDriverProfile::Report NvidiaDriverProfile::apply(QueryInterfaceFunc p_query, const char16_t *p_executable, const char16_t *p_profile_name, Mode p_mode, bool p_dynamic_supported) {
	Report report;
	Nvapi nvapi = {};
	if (p_query == nullptr || !nvapi.load(p_query) || nvapi.initialize() != NVAPI_STATUS_OK) {
		return report;
	}

	Session session(nvapi, report);
	if (!session.check("NvAPI_DRS_CreateSession", nvapi.create_session(&session.handle)) || !session.check("NvAPI_DRS_LoadSettings", nvapi.load_settings(session.handle))) {
		return report;
	}

	NVDRS_APPLICATION application = {};
	application.version = NVDRS_APPLICATION_VER;
	NvAPI_UnicodeString executable = {};
	if (!copy_string(executable, p_executable)) {
		report.status = STATUS_FAILED;
		report.failed_call = "executable path";
		return report;
	}
	// With a full path this is the profile the driver applies to this executable, whoever made it.
	const int found = nvapi.find_application(session.handle, executable, &session.application, &application);
	if (found == NVAPI_STATUS_EXECUTABLE_NOT_FOUND) {
		session.application = nullptr;
	} else if (!session.check("NvAPI_DRS_FindApplicationByName", found)) {
		return report;
	}
	report.application_found = session.application != nullptr;
	if (nvapi.get_global_profile(session.handle, &session.global) != NVAPI_STATUS_OK) {
		session.global = nullptr;
	}

	session.read(report.before);
	memcpy(report.after, report.before, sizeof(report.after));
	report.status = STATUS_UNCHANGED;

	uint32_t change = 0;
	for (int i = 0; i < SETTING_MAX; i++) {
		const Value &v = report.before[i];
		bool wanted = false;
		if (p_mode == MODE_RESTORE) {
			// Only what apply() writes: a value of 0. Anything else is the user's.
			wanted = v.source == SOURCE_APPLICATION && v.value == 0;
		} else if (p_mode != MODE_OFF && v.source != SOURCE_APPLICATION) {
			switch (i) {
				case SETTING_SMOOTH_MOTION:
					// Pinned even when it is off now, so that turning it on for all programs later does not break this one.
					wanted = true;
					break;
				case SETTING_DLSSG_MODE:
					wanted = v.value == DLSSG_MODE_OFF || (v.value == DLSSG_MODE_DYNAMIC && !p_dynamic_supported) || (p_mode == MODE_STRICT && v.source == SOURCE_GLOBAL);
					break;
				default:
					// A player's own multiplier for all games is theirs to keep.
					wanted = p_mode == MODE_STRICT && v.source == SOURCE_GLOBAL;
					break;
			}
		}
		if (wanted) {
			change |= 1u << i;
		}
	}
	if (change == 0) {
		return report;
	}

	if (session.application == nullptr) {
		NVDRS_PROFILE profile = {};
		profile.version = NVDRS_PROFILE_VER;
		if (!copy_string(profile.profileName, p_profile_name)) {
			report.status = STATUS_FAILED;
			report.failed_call = "profile name";
			return report;
		}
		NvDRSProfileHandle handle = nullptr;
		if (nvapi.find_profile(session.handle, profile.profileName, &handle) != NVAPI_STATUS_OK && !session.check("NvAPI_DRS_CreateProfile", nvapi.create_profile(session.handle, &profile, &handle))) {
			return report;
		}
		application = {};
		application.version = NVDRS_APPLICATION_VER;
		memcpy(application.appName, executable, sizeof(executable));
		if (!session.check("NvAPI_DRS_CreateApplication", nvapi.create_application(session.handle, handle, &application))) {
			return report;
		}
		session.application = handle;
	}

	for (int i = 0; i < SETTING_MAX; i++) {
		if (!(change & (1u << i))) {
			continue;
		}
		if (p_mode == MODE_RESTORE) {
			const int status = nvapi.delete_setting(session.handle, session.application, settings[i].id);
			if (status != NVAPI_STATUS_SETTING_NOT_FOUND && !session.check("NvAPI_DRS_DeleteProfileSetting", status)) {
				return report;
			}
			continue;
		}
		NVDRS_SETTING setting = {};
		setting.version = NVDRS_SETTING_VER;
		setting.settingId = settings[i].id;
		setting.settingType = NVDRS_DWORD_TYPE;
		setting.settingLocation = NVDRS_CURRENT_PROFILE_LOCATION;
		setting.u32CurrentValue = 0;
		if (!session.check("NvAPI_DRS_SetSetting", nvapi.set_setting(session.handle, session.application, &setting))) {
			return report;
		}
	}
	if (!session.check("NvAPI_DRS_SaveSettings", nvapi.save_settings(session.handle))) {
		return report;
	}

	// Read back what the driver kept, from its store rather than this session.
	if (!session.check("NvAPI_DRS_LoadSettings", nvapi.load_settings(session.handle))) {
		return report;
	}
	session.application = nullptr;
	session.global = nullptr;
	application = {};
	application.version = NVDRS_APPLICATION_VER;
	if (!session.check("NvAPI_DRS_FindApplicationByName", nvapi.find_application(session.handle, executable, &session.application, &application))) {
		return report;
	}
	if (nvapi.get_global_profile(session.handle, &session.global) != NVAPI_STATUS_OK) {
		session.global = nullptr;
	}
	session.read(report.after);
	report.changed = change;
	report.status = STATUS_WRITTEN;
	for (int i = 0; i < SETTING_MAX; i++) {
		const bool kept = report.after[i].source == SOURCE_APPLICATION;
		if ((change & (1u << i)) && kept == (p_mode == MODE_RESTORE)) {
			report.status = STATUS_FAILED;
			report.failed_call = "read back";
		}
	}
	return report;
}
