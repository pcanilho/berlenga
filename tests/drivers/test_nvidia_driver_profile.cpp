/**************************************************************************/
/*  test_nvidia_driver_profile.cpp                                        */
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

TEST_FORCE_LINK(test_nvidia_driver_profile)

#include "drivers/streamline/nvidia_driver_profile.h"

#include <thirdparty/misc/nvapi_minimal.h>

#include <cstring>
#include <map>
#include <string>

namespace TestNvidiaDriverProfile {

// A driver settings store behind the NVAPI entry points the engine uses: sessions work on a copy until they save,
// a profile answers with the global profile's value (marked so) when it has none, and an application is found by its
// full path first, then by its file name.
struct FakeDriver {
	struct Profile {
		std::map<uint32_t, uint32_t> settings;
	};
	struct Store {
		std::map<std::u16string, Profile> profiles;
		std::map<std::u16string, std::u16string> applications;
	};

	Store saved;
	Store session;
	int save_status = 0;
	int saves = 0;
	int initialized = 0;
	int sessions = 0;
	bool drop_writes = false;
	uint32_t missing_function = 0;
};

static FakeDriver driver;
static const std::u16string GLOBAL = u"Base Profile";

static constexpr uint32_t SMOOTH_MOTION = 0xB0D384C0;
static constexpr uint32_t DLSSG_MODE = 0x10308298;
static constexpr uint32_t MULTI_FRAME_COUNT = 0x104D6667;

static const char16_t *EXE = u"C:/Games/Demo/demo.exe";

// Handles point at the profile names, which stay put in the session's map.
static NvDRSProfileHandle _handle(const std::u16string &p_name) {
	return (NvDRSProfileHandle)(void *)&driver.session.profiles.find(p_name)->first;
}

static FakeDriver::Profile &_profile(NvDRSProfileHandle p_handle) {
	return driver.session.profiles[*(const std::u16string *)(void *)p_handle];
}

static std::u16string _string(const NvU16 *p_string) {
	std::u16string s;
	while (*p_string) {
		s += (char16_t)*p_string++;
	}
	return s;
}

static int _initialize() {
	driver.initialized++;
	return 0;
}

static int _unload() {
	driver.initialized--;
	return 0;
}

static int _create_session(NvDRSSessionHandle *r_session) {
	driver.sessions++;
	*r_session = (NvDRSSessionHandle)(void *)&driver;
	return 0;
}

static int _destroy_session(NvDRSSessionHandle) {
	driver.sessions--;
	return 0;
}

static int _load(NvDRSSessionHandle) {
	driver.session = driver.saved;
	return 0;
}

static int _save(NvDRSSessionHandle) {
	if (driver.save_status != 0) {
		return driver.save_status;
	}
	driver.saves++;
	driver.saved = driver.session;
	return 0;
}

static int _find_application(NvDRSSessionHandle, NvU16 *p_name, NvDRSProfileHandle *r_profile, NVDRS_APPLICATION *r_application) {
	if (r_application->version != NVDRS_APPLICATION_VER) {
		return -9; // NVAPI_INCOMPATIBLE_STRUCT_VERSION
	}
	const std::u16string path = _string(p_name);
	auto it = driver.session.applications.find(path);
	if (it == driver.session.applications.end()) {
		it = driver.session.applications.find(path.substr(path.rfind(u'/') + 1));
	}
	if (it == driver.session.applications.end()) {
		return -166;
	}
	*r_profile = _handle(it->second);
	return 0;
}

static int _find_profile(NvDRSSessionHandle, NvU16 *p_name, NvDRSProfileHandle *r_profile) {
	const std::u16string name = _string(p_name);
	if (!driver.session.profiles.count(name)) {
		return -163;
	}
	*r_profile = _handle(name);
	return 0;
}

static int _global_profile(NvDRSSessionHandle, NvDRSProfileHandle *r_profile) {
	*r_profile = _handle(GLOBAL);
	return 0;
}

static int _create_profile(NvDRSSessionHandle, NVDRS_PROFILE *p_profile, NvDRSProfileHandle *r_profile) {
	const std::u16string name = _string(p_profile->profileName);
	if (p_profile->version != NVDRS_PROFILE_VER || driver.session.profiles.count(name)) {
		return -164;
	}
	driver.session.profiles[name];
	*r_profile = _handle(name);
	return 0;
}

static int _create_application(NvDRSSessionHandle, NvDRSProfileHandle p_profile, NVDRS_APPLICATION *p_application) {
	if (p_application->version != NVDRS_APPLICATION_VER) {
		return -9;
	}
	driver.session.applications[_string(p_application->appName)] = *(const std::u16string *)(void *)p_profile;
	return 0;
}

static int _get_setting(NvDRSSessionHandle, NvDRSProfileHandle p_profile, NvU32 p_id, NVDRS_SETTING *r_setting) {
	if (r_setting->version != NVDRS_SETTING_VER) {
		return -9;
	}
	const std::map<uint32_t, uint32_t> &own = _profile(p_profile).settings;
	const std::map<uint32_t, uint32_t> &global = driver.session.profiles[GLOBAL].settings;
	r_setting->settingType = NVDRS_DWORD_TYPE;
	if (own.count(p_id)) {
		r_setting->settingLocation = NVDRS_CURRENT_PROFILE_LOCATION;
		r_setting->u32CurrentValue = own.at(p_id);
		return 0;
	}
	if (global.count(p_id)) {
		r_setting->settingLocation = NVDRS_GLOBAL_PROFILE_LOCATION;
		r_setting->u32CurrentValue = global.at(p_id);
		return 0;
	}
	return -160;
}

static int _set_setting(NvDRSSessionHandle, NvDRSProfileHandle p_profile, NVDRS_SETTING *p_setting) {
	if (p_setting->version != NVDRS_SETTING_VER || p_setting->settingType != NVDRS_DWORD_TYPE) {
		return -9;
	}
	if (!driver.drop_writes) {
		_profile(p_profile).settings[p_setting->settingId] = p_setting->u32CurrentValue;
	}
	return 0;
}

static int _delete_setting(NvDRSSessionHandle, NvDRSProfileHandle p_profile, NvU32 p_id) {
	return _profile(p_profile).settings.erase(p_id) ? 0 : -160;
}

static void *_query(uint32_t p_id) {
	if (p_id == driver.missing_function) {
		return nullptr;
	}
	switch (p_id) {
		case 0x0150E828:
			return (void *)&_initialize;
		case 0xD22BDD7E:
			return (void *)&_unload;
		case 0x0694D52E:
			return (void *)&_create_session;
		case 0xDAD9CFF8:
			return (void *)&_destroy_session;
		case 0x375DBD6B:
			return (void *)&_load;
		case 0xFCBC7E14:
			return (void *)&_save;
		case 0xEEE566B2:
			return (void *)&_find_application;
		case 0x7E4A9A0B:
			return (void *)&_find_profile;
		case 0x617BFF9F:
			return (void *)&_global_profile;
		case 0xCC176068:
			return (void *)&_create_profile;
		case 0x4347A9DE:
			return (void *)&_create_application;
		case 0x73BF8338:
			return (void *)&_get_setting;
		case 0x577DD202:
			return (void *)&_set_setting;
		case 0xE4A26362:
			return (void *)&_delete_setting;
	}
	return nullptr;
}

static void _reset() {
	driver = FakeDriver();
	driver.saved.profiles[GLOBAL];
}

static NvidiaDriverProfile::Report _apply(NvidiaDriverProfile::Mode p_mode = NvidiaDriverProfile::MODE_ON, bool p_dynamic = false) {
	NvidiaDriverProfile::Report report = NvidiaDriverProfile::apply(&_query, EXE, u"Demo", p_mode, p_dynamic);
	// No session or NVAPI reference may outlive the call, whatever its result.
	CHECK(driver.sessions == 0);
	CHECK(driver.initialized == 0);
	return report;
}

TEST_CASE("[NvidiaDriverProfile] Global Smooth Motion no longer reaches the executable, and stays on for the others") {
	_reset();
	driver.saved.profiles[GLOBAL].settings[SMOOTH_MOTION] = 1;

	NvidiaDriverProfile::Report report = _apply();
	CHECK(report.status == NvidiaDriverProfile::STATUS_WRITTEN);
	CHECK_FALSE(report.application_found);
	CHECK(NvidiaDriverProfile::blocks_frame_generation(report.before, false));
	CHECK_FALSE(NvidiaDriverProfile::blocks_frame_generation(report.after, false));
	CHECK(driver.saved.applications.at(EXE) == u"Demo");
	CHECK(driver.saved.profiles[u"Demo"].settings.at(SMOOTH_MOTION) == 0);
	CHECK(driver.saved.profiles[GLOBAL].settings.at(SMOOTH_MOTION) == 1);

	// The next start has nothing to write.
	report = _apply();
	CHECK(report.status == NvidiaDriverProfile::STATUS_UNCHANGED);
	CHECK(report.application_found);
	CHECK(driver.saves == 1);
}

TEST_CASE("[NvidiaDriverProfile] Settings the user made for the executable are kept") {
	_reset();
	driver.saved.profiles[u"Mine"].settings[SMOOTH_MOTION] = 1;
	driver.saved.applications[u"demo.exe"] = u"Mine";

	const NvidiaDriverProfile::Report report = _apply();
	CHECK(report.status == NvidiaDriverProfile::STATUS_UNCHANGED);
	CHECK(report.after[NvidiaDriverProfile::SETTING_SMOOTH_MOTION].source == NvidiaDriverProfile::SOURCE_APPLICATION);
	CHECK(NvidiaDriverProfile::blocks_frame_generation(report.after, false));
	CHECK(driver.saves == 0);
}

TEST_CASE("[NvidiaDriverProfile] An existing profile of the executable is used, not a second one") {
	_reset();
	driver.saved.profiles[GLOBAL].settings[SMOOTH_MOTION] = 1;
	driver.saved.profiles[u"Mine"];
	driver.saved.applications[u"demo.exe"] = u"Mine";

	CHECK(_apply().status == NvidiaDriverProfile::STATUS_WRITTEN);
	CHECK(driver.saved.profiles[u"Mine"].settings.at(SMOOTH_MOTION) == 0);
	CHECK(driver.saved.profiles.count(u"Demo") == 0);
}

TEST_CASE("[NvidiaDriverProfile] Global frame generation overrides") {
	_reset();
	driver.saved.profiles[GLOBAL].settings[MULTI_FRAME_COUNT] = 3;

	SUBCASE("Off is pinned, the multiplier is the player's") {
		driver.saved.profiles[GLOBAL].settings[DLSSG_MODE] = 1;
		CHECK(_apply().status == NvidiaDriverProfile::STATUS_WRITTEN);
		CHECK(driver.saved.profiles[u"Demo"].settings.at(DLSSG_MODE) == 0);
		CHECK(driver.saved.profiles[u"Demo"].settings.count(MULTI_FRAME_COUNT) == 0);
	}

	SUBCASE("Dynamic is pinned only where the graphics API cannot run it") {
		driver.saved.profiles[GLOBAL].settings[DLSSG_MODE] = 4;
		_apply(NvidiaDriverProfile::MODE_ON, true);
		CHECK(driver.saved.profiles[u"Demo"].settings.count(DLSSG_MODE) == 0);
		_apply(NvidiaDriverProfile::MODE_ON, false);
		CHECK(driver.saved.profiles[u"Demo"].settings.at(DLSSG_MODE) == 0);
	}

	SUBCASE("Strict pins the multiplier too") {
		_apply(NvidiaDriverProfile::MODE_STRICT);
		CHECK(driver.saved.profiles[u"Demo"].settings.at(MULTI_FRAME_COUNT) == 0);
	}
}

TEST_CASE("[NvidiaDriverProfile] Off only reads, restore takes the pins out") {
	_reset();
	driver.saved.profiles[GLOBAL].settings[SMOOTH_MOTION] = 1;

	NvidiaDriverProfile::Report report = _apply(NvidiaDriverProfile::MODE_OFF);
	CHECK(report.status == NvidiaDriverProfile::STATUS_UNCHANGED);
	CHECK(NvidiaDriverProfile::blocks_frame_generation(report.after, false));
	CHECK(driver.saves == 0);

	_apply();
	report = _apply(NvidiaDriverProfile::MODE_RESTORE);
	CHECK(report.status == NvidiaDriverProfile::STATUS_WRITTEN);
	CHECK(driver.saved.profiles[u"Demo"].settings.empty());
	CHECK(report.after[NvidiaDriverProfile::SETTING_SMOOTH_MOTION].source == NvidiaDriverProfile::SOURCE_GLOBAL);
	CHECK(report.after[NvidiaDriverProfile::SETTING_SMOOTH_MOTION].value == 1);
}

TEST_CASE("[NvidiaDriverProfile] Failures are reported with what stays in force") {
	_reset();
	driver.saved.profiles[GLOBAL].settings[SMOOTH_MOTION] = 1;

	SUBCASE("The driver wants an administrator") {
		driver.save_status = -137;
		const NvidiaDriverProfile::Report report = _apply();
		CHECK(report.status == NvidiaDriverProfile::STATUS_ACCESS_DENIED);
		CHECK(report.error == -137);
		CHECK(NvidiaDriverProfile::blocks_frame_generation(report.after, false));
	}

	SUBCASE("The driver drops the value") {
		driver.drop_writes = true;
		const NvidiaDriverProfile::Report report = _apply();
		CHECK(report.status == NvidiaDriverProfile::STATUS_FAILED);
		CHECK(NvidiaDriverProfile::blocks_frame_generation(report.after, false));
	}

	SUBCASE("A driver without one of the functions, or no driver") {
		driver.missing_function = 0xEEE566B2;
		CHECK(_apply().status == NvidiaDriverProfile::STATUS_UNAVAILABLE);
		CHECK(NvidiaDriverProfile::apply(nullptr, EXE, u"Demo", NvidiaDriverProfile::MODE_ON, false).status == NvidiaDriverProfile::STATUS_UNAVAILABLE);
	}

	SUBCASE("A path NVAPI cannot hold is refused, not cut") {
		const std::u16string path = u"C:/" + std::u16string(3000, u'a') + u"/demo.exe";
		CHECK(NvidiaDriverProfile::apply(&_query, path.c_str(), u"Demo", NvidiaDriverProfile::MODE_ON, false).status == NvidiaDriverProfile::STATUS_FAILED);
		CHECK(driver.saves == 0);
	}
}

} // namespace TestNvidiaDriverProfile
