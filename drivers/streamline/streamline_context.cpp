/**************************************************************************/
/*  streamline_context.cpp                                                */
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

#include "streamline_context.h"

#ifdef STREAMLINE_ENABLED
#ifdef _WIN32
#include <windows.h>
#endif

#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wnon-virtual-dtor"
#pragma clang diagnostic ignored "-Wshadow"
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wnon-virtual-dtor"
#pragma GCC diagnostic ignored "-Wshadow"
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#endif

#if STREAMLINE_ENABLED_VULKAN
#include <vulkan/vulkan.h>
#endif

#if STREAMLINE_ENABLED_D3D12
#include <d3d12.h>
#endif

#if defined(__clang__)
#pragma clang diagnostic pop
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/io/file_access.h"
#include "core/os/os.h"
#include "core/version.h"

#include <cstdio>

StreamlineContext &StreamlineContext::get() {
	static StreamlineContext _context;
	return _context;
}

void StreamlineContext::load_functions(bool d3d12) {
#ifdef _WIN32
	HMODULE streamline = LoadLibraryA("sl.interposer.dll");
	if (streamline == nullptr) {
		const DWORD error = GetLastError();
		if (error == ERROR_MOD_NOT_FOUND) {
			print_verbose("Streamline: sl.interposer.dll not found, DLSS/Reflex disabled.");
		} else {
			WARN_PRINT(vformat("Streamline: failed to load sl.interposer.dll (error %d), DLSS/Reflex disabled.", (int64_t)error));
		}
		return;
	}
#define SL_GETPROC(type, name) (type *)(void *)GetProcAddress(streamline, name)
	this->slInit = SL_GETPROC(PFun_slInit, "slInit");
	this->slShutdown = SL_GETPROC(PFun_slShutdown, "slShutdown");
	this->slIsFeatureSupported = SL_GETPROC(PFun_slIsFeatureSupported, "slIsFeatureSupported");
	this->slGetFeatureFunction = SL_GETPROC(PFun_slGetFeatureFunction, "slGetFeatureFunction");
	this->slGetFeatureVersion = SL_GETPROC(PFun_slGetFeatureVersion, "slGetFeatureVersion");
	this->slGetNewFrameToken = SL_GETPROC(PFun_slGetNewFrameToken, "slGetNewFrameToken");
	this->slSetFeatureLoaded = SL_GETPROC(PFun_slSetFeatureLoaded, "slSetFeatureLoaded");
	this->slSetD3DDevice = SL_GETPROC(PFun_slSetD3DDevice, "slSetD3DDevice");

	this->slAllocateResources = SL_GETPROC(PFun_slAllocateResources, "slAllocateResources");
	this->slFreeResources = SL_GETPROC(PFun_slFreeResources, "slFreeResources");
	this->slEvaluateFeature = SL_GETPROC(PFun_slEvaluateFeature, "slEvaluateFeature");
	this->slSetTag = SL_GETPROC(PFun_slSetTag, "slSetTag");
	this->slSetTagForFrame = SL_GETPROC(PFun_slSetTagForFrame, "slSetTagForFrame");
	this->slSetConstants = SL_GETPROC(PFun_slSetConstants, "slSetConstants");
#undef SL_GETPROC

#if STREAMLINE_ENABLED_D3D12
	if (d3d12) {
		this->func_CreateDXGIFactory = (void *)GetProcAddress(streamline, "CreateDXGIFactory");
		this->func_CreateDXGIFactory1 = (void *)GetProcAddress(streamline, "CreateDXGIFactory1");
		this->func_CreateDXGIFactory2 = (void *)GetProcAddress(streamline, "CreateDXGIFactory2");
		this->func_D3D12CreateDevice = (void *)GetProcAddress(streamline, "D3D12CreateDevice");
		this->func_D3D12GetInterface = (void *)GetProcAddress(streamline, "D3D12GetInterface");
		this->func_DXGIGetDebugInterface1 = (void *)GetProcAddress(streamline, "DXGIGetDebugInterface1");
	}
#endif
#endif
}

void StreamlineContext::load_functions_post_init() {
	if (slGetFeatureFunction) {
		slGetFeatureFunction(sl::kFeatureReflex, "slReflexSetOptions", (void *&)this->slReflexSetOptions);
		slGetFeatureFunction(sl::kFeatureReflex, "slReflexSleep", (void *&)this->slReflexSleep);
		slGetFeatureFunction(sl::kFeatureReflex, "slReflexGetState", (void *&)this->slReflexGetState);
		slGetFeatureFunction(sl::kFeaturePCL, "slPCLSetMarker", (void *&)this->slPCLSetMarker);
		slGetFeatureFunction(sl::kFeaturePCL, "slPCLSetOptions", (void *&)this->slPCLSetOptions);

		slGetFeatureFunction(sl::kFeatureDLSS, "slDLSSGetOptimalSettings", (void *&)this->slDLSSGetOptimalSettings);
		slGetFeatureFunction(sl::kFeatureDLSS, "slDLSSGetState", (void *&)this->slDLSSGetState);
		slGetFeatureFunction(sl::kFeatureDLSS, "slDLSSSetOptions", (void *&)this->slDLSSSetOptions);

		slGetFeatureFunction(sl::kFeatureDLSS_G, "slDLSSGGetState", (void *&)this->slDLSSGGetState);
		slGetFeatureFunction(sl::kFeatureDLSS_G, "slDLSSGSetOptions", (void *&)this->slDLSSGSetOptions);

		// DLSS Ray Reconstruction (DLSS-RR)
		slGetFeatureFunction(sl::kFeatureDLSS_RR, "slDLSSDGetOptimalSettings", (void *&)this->slDLSSDGetOptimalSettings);
		slGetFeatureFunction(sl::kFeatureDLSS_RR, "slDLSSDGetState", (void *&)this->slDLSSDGetState);
		slGetFeatureFunction(sl::kFeatureDLSS_RR, "slDLSSDSetOptions", (void *&)this->slDLSSDSetOptions);

		slGetFeatureFunction(sl::kFeatureNIS, "slNISSetOptions", (void *&)this->slNISSetOptions);
	}

	// The DLLs are the user's own: report which versions loaded, so a run shows whether they match the headers
	// (SL_VERSION_*). Streamline structs are versioned, so older DLLs keep working with newer headers.
	if (slGetFeatureVersion) {
		static const struct {
			sl::Feature feature;
			const char *name;
		} features[] = {
			{ sl::kFeatureDLSS, "dlss" },
			{ sl::kFeatureDLSS_RR, "dlss_rr" },
			{ sl::kFeatureDLSS_G, "dlss_g" },
			{ sl::kFeatureReflex, "reflex" },
			{ sl::kFeaturePCL, "pcl" },
		};
		plugin_versions = "";
		for (const auto &f : features) {
			sl::FeatureVersion version;
			if (slGetFeatureVersion(f.feature, version) != sl::Result::eOk) {
				continue;
			}
			if (f.feature == sl::kFeatureDLSS_G) {
				dlssg_plugin_version = version.versionSL;
			}
			String line = vformat("%s %d.%d.%d", f.name, version.versionSL.major, version.versionSL.minor, version.versionSL.build);
			if (version.versionNGX) {
				line += vformat(" (ngx %d.%d.%d)", version.versionNGX.major, version.versionNGX.minor, version.versionNGX.build);
			}
			plugin_versions += (plugin_versions.is_empty() ? "" : ", ") + line;
		}
		if (!plugin_versions.is_empty()) {
			print_line(vformat("Streamline headers %d.%d.%d, plugins: %s.", SL_VERSION_MAJOR, SL_VERSION_MINOR, SL_VERSION_PATCH, plugin_versions));
		}
	}
}

static bool _is_feature_supported(StreamlineContext *self, sl::Feature feature, const char *name, sl::AdapterInfo &adapterInfo) {
	const sl::Result result = self->slIsFeatureSupported(feature, adapterInfo);
	print_verbose(vformat("Streamline: %s %s.", name, result == sl::Result::eOk ? "supported" : StreamlineContext::result_to_string(result)));
	return result == sl::Result::eOk;
}

static void _enumerate_support(StreamlineContext *self, sl::AdapterInfo &adapterInfo, StreamlineCapabilities &outSupport) {
	if (self->slIsFeatureSupported) {
		outSupport.dlss_available = _is_feature_supported(self, sl::kFeatureDLSS, "DLSS", adapterInfo);
		outSupport.dlss_g_available = _is_feature_supported(self, sl::kFeatureDLSS_G, "DLSS-G", adapterInfo);
		outSupport.dlss_rr_available = _is_feature_supported(self, sl::kFeatureDLSS_RR, "DLSS-RR", adapterInfo);
		outSupport.reflex_available = _is_feature_supported(self, sl::kFeatureReflex, "Reflex", adapterInfo);
		outSupport.pcl_available = _is_feature_supported(self, sl::kFeaturePCL, "PCL", adapterInfo);
		outSupport.nis_available = _is_feature_supported(self, sl::kFeatureNIS, "NIS", adapterInfo);
	}
}

#if STREAMLINE_ENABLED_VULKAN
StreamlineCapabilities StreamlineContext::enumerate_support_vulkan(void *vk_physical_device) {
	VkPhysicalDevice device = (VkPhysicalDevice)vk_physical_device;
	StreamlineCapabilities support;
	sl::AdapterInfo adapterInfo;
	adapterInfo.vkPhysicalDevice = device;
	_enumerate_support(this, adapterInfo, support);
	return support;
}
#endif

#if STREAMLINE_ENABLED_D3D12
StreamlineCapabilities StreamlineContext::enumerate_support_d3d12(void *d3d_adapter_luid) {
	StreamlineCapabilities support;
	sl::AdapterInfo adapterInfo;
	adapterInfo.deviceLUID = (uint8_t *)d3d_adapter_luid;
	adapterInfo.deviceLUIDSizeInBytes = sizeof(LUID);
	_enumerate_support(this, adapterInfo, support);
	return support;
}

void StreamlineContext::init_device_d3d12(void *d3d12_device) {
	if (this->slSetD3DDevice) {
		sl::Result result = this->slSetD3DDevice(d3d12_device);
		ERR_FAIL_COND_MSG(result != sl::Result::eOk, StreamlineContext::result_to_string(result));
	}
}
#endif

#define STREAMLINE_GAME_ONLY \
	if (!is_game) \
		return;

Vector2i StreamlineContext::dlss_min_render_size(int p_target_width, int p_target_height, int p_render_width, int p_render_height, bool p_path_traced) {
	// The query is cheap but runs per frame under dynamic resolution: keep the last answer.
	static Vector4i last_key;
	static bool last_pt = false;
	static Vector2i last_min;
	const Vector4i key(p_target_width, p_target_height, p_render_width, p_render_height);
	if (key == last_key && p_path_traced == last_pt) {
		return last_min;
	}
	const sl::DLSSMode modes[] = { sl::DLSSMode::eDLAA, sl::DLSSMode::eMaxQuality, sl::DLSSMode::eBalanced, sl::DLSSMode::eMaxPerformance, sl::DLSSMode::eUltraPerformance };
	const bool rr = p_path_traced && slDLSSDGetOptimalSettings != nullptr && streamline_capabilities.dlss_rr_available;
	if (!rr && (slDLSSGetOptimalSettings == nullptr || !streamline_capabilities.dlss_available)) {
		return Vector2i();
	}
	// As DLSSContextInner::find_optimal_mode: of the modes whose range holds the size, the one whose optimal size is
	// nearest.
	Vector2i best;
	float best_distance = 1e30f;
	for (sl::DLSSMode mode : modes) {
		uint32_t min_w = 0, min_h = 0, max_w = 0, max_h = 0, opt_w = 0, opt_h = 0;
		if (rr) {
			sl::DLSSDOptions options = {};
			options.outputWidth = p_target_width;
			options.outputHeight = p_target_height;
			options.mode = mode;
			sl::DLSSDOptimalSettings s;
			if (slDLSSDGetOptimalSettings(options, s) != sl::Result::eOk) {
				continue;
			}
			min_w = s.renderWidthMin, min_h = s.renderHeightMin, max_w = s.renderWidthMax, max_h = s.renderHeightMax;
			opt_w = s.optimalRenderWidth, opt_h = s.optimalRenderHeight;
		} else {
			sl::DLSSOptions options = {};
			options.outputWidth = p_target_width;
			options.outputHeight = p_target_height;
			options.mode = mode;
			sl::DLSSOptimalSettings s;
			if (slDLSSGetOptimalSettings(options, s) != sl::Result::eOk) {
				continue;
			}
			min_w = s.renderWidthMin, min_h = s.renderHeightMin, max_w = s.renderWidthMax, max_h = s.renderHeightMax;
			opt_w = s.optimalRenderWidth, opt_h = s.optimalRenderHeight;
		}
		if (uint32_t(p_render_width) < min_w || uint32_t(p_render_width) > max_w || uint32_t(p_render_height) < min_h || uint32_t(p_render_height) > max_h) {
			continue;
		}
		const float dx = float(opt_w) - float(p_render_width);
		const float dy = float(opt_h) - float(p_render_height);
		const float distance = dx * dx + dy * dy;
		if (distance < best_distance) {
			best_distance = distance;
			best = Vector2i(min_w, min_h);
		}
	}
	last_key = key;
	last_pt = p_path_traced;
	last_min = best;
	return best;
}

bool StreamlineContext::dlss_clamp_render_size(int p_target_width, int p_target_height, int &r_render_width, int &r_render_height, bool p_path_traced) {
	if (slDLSSGetOptimalSettings == nullptr || !streamline_capabilities.dlss_available) {
		return false;
	}

	// Ordered from the highest render resolution to the lowest.
	const sl::DLSSMode modes[] = { sl::DLSSMode::eDLAA, sl::DLSSMode::eMaxQuality, sl::DLSSMode::eBalanced, sl::DLSSMode::eMaxPerformance, sl::DLSSMode::eUltraPerformance };
	constexpr int mode_count = sizeof(modes) / sizeof(modes[0]);

	sl::DLSSOptimalSettings settings[mode_count] = {};
	bool valid[mode_count] = {};

	// A driver override (the NVIDIA app's) can pin Super Resolution's sizes but not Ray
	// Reconstruction's, and a path-traced view upscales with Ray Reconstruction: there a size a
	// Ray Reconstruction mode accepts is left alone, as DLSSEffect::create_context picks it. A
	// raster view upscales with Super Resolution, so it must render at a size Super Resolution takes.
	if (p_path_traced && slDLSSDGetOptimalSettings != nullptr && streamline_capabilities.dlss_rr_available) {
		for (int i = 0; i < mode_count; i++) {
			sl::DLSSDOptions rr_options = {};
			rr_options.outputWidth = p_target_width;
			rr_options.outputHeight = p_target_height;
			rr_options.mode = modes[i];
			sl::DLSSDOptimalSettings rr_settings;
			if (slDLSSDGetOptimalSettings(rr_options, rr_settings) == sl::Result::eOk &&
					r_render_width >= (int)rr_settings.renderWidthMin && r_render_width <= (int)rr_settings.renderWidthMax &&
					r_render_height >= (int)rr_settings.renderHeightMin && r_render_height <= (int)rr_settings.renderHeightMax) {
				return false;
			}
		}
	}

	for (int i = 0; i < mode_count; i++) {
		sl::DLSSOptions options = {};
		options.outputWidth = p_target_width;
		options.outputHeight = p_target_height;
		options.mode = modes[i];
		valid[i] = slDLSSGetOptimalSettings(options, settings[i]) == sl::Result::eOk;

		if (valid[i] &&
				r_render_width >= (int)settings[i].renderWidthMin && r_render_width <= (int)settings[i].renderWidthMax &&
				r_render_height >= (int)settings[i].renderHeightMin && r_render_height <= (int)settings[i].renderHeightMax) {
			return false; // A mode already accepts this size; leave it alone.
		}
	}

	// The requested size falls in a gap between two modes, or below the lowest one. Round down to
	// the exact size of the nearest mode that does not render more pixels than were asked for, so
	// lowering the resolution scale never makes the frame more expensive.
	int chosen = -1;
	for (int i = 0; i < mode_count; i++) {
		if (valid[i] && (int)settings[i].optimalRenderWidth <= r_render_width) {
			chosen = i;
			break;
		}
	}

	if (chosen == -1) {
		// Below even Ultra Performance: use the lowest mode that is available.
		for (int i = mode_count - 1; i >= 0; i--) {
			if (valid[i]) {
				chosen = i;
				break;
			}
		}
	}

	if (chosen == -1) {
		return false;
	}

	r_render_width = (int)settings[chosen].optimalRenderWidth;
	r_render_height = (int)settings[chosen].optimalRenderHeight;
	return true;
}

void StreamlineContext::dlssg_disable() {
	STREAMLINE_GAME_ONLY; // Disable DLSS-G for editor or project settings.

	dlssg_delay = 10;
	dlssg_last_status = 0;
	reflex_set_required_by_dlssg(false);

	if (slDLSSGSetOptions && (uint32_t)dlssg_viewport != UINT_MAX) {
		WARN_PRINT("Force disabling DLSS-G on viewport: " + itos((unsigned int)StreamlineContext::get().dlssg_viewport));

		sl::DLSSGOptions dlssGOptions{};
		dlssGOptions.mode = sl::DLSSGMode::eOff;
		slDLSSGSetOptions(dlssg_viewport, dlssGOptions);

		dlssg_viewport = sl::ViewportHandle(-1);
		dlssg_frames_active = 0;
	}
}

void StreamlineContext::reflex_set_options(const sl::ReflexOptions &opts) {
	STREAMLINE_GAME_ONLY; // Disable reflex for editor or project settings.

	reflex_options = opts;
	reflex_options_dirty = false;
	sl::Result result = this->slReflexSetOptions ? this->slReflexSetOptions(opts) : sl::Result::eOk;
	ERR_FAIL_COND_MSG(result != sl::Result::eOk, StreamlineContext::result_to_string(result));
}

// Recomputes the Reflex mode that is actually applied. DLSS-G only works while Reflex is
// running, so frame generation promotes an "off" request to low latency instead.
static sl::ReflexMode _effective_reflex_mode(sl::ReflexMode p_requested, bool p_required_by_dlssg) {
	if (p_required_by_dlssg && p_requested == sl::ReflexMode::eOff) {
		return sl::ReflexMode::eLowLatency;
	}
	return p_requested;
}

void StreamlineContext::reflex_request_mode(sl::ReflexMode p_mode) {
	reflex_requested_mode = p_mode;

	sl::ReflexMode effective = _effective_reflex_mode(reflex_requested_mode, reflex_required_by_dlssg);
	if (reflex_options.mode != effective) {
		reflex_options.mode = effective;
		reflex_options_dirty = true;
	}
}

void StreamlineContext::reflex_set_required_by_dlssg(bool p_required) {
	if (reflex_required_by_dlssg == p_required) {
		return;
	}
	reflex_required_by_dlssg = p_required;

	sl::ReflexMode effective = _effective_reflex_mode(reflex_requested_mode, reflex_required_by_dlssg);
	if (reflex_options.mode != effective) {
		if (p_required) {
			print_verbose("Streamline: enabling Reflex low latency mode, required by DLSS Frame Generation.");
		}
		reflex_options.mode = effective;
		// The options are applied on the main thread in STREAMLINE_MARKER_BEFORE_MESSAGE_LOOP,
		// since this can be called from the rendering thread.
		reflex_options_dirty = true;
	}
}

sl::Result StreamlineContext::set_tags(const sl::ViewportHandle &p_viewport, const sl::ResourceTag *p_tags, uint32_t p_count, sl::CommandBuffer *p_cmd) {
	// Tags go to the frame being rendered, the token slSetConstants and slEvaluateFeature use.
	// With a separate rendering thread the main thread's last_token is already the next frame's.
	if (slSetTagForFrame != nullptr && render_token != nullptr) {
		return slSetTagForFrame(*render_token, p_viewport, p_tags, p_count, p_cmd);
	}
	return slSetTag ? slSetTag(p_viewport, p_tags, p_count, p_cmd) : sl::Result::eErrorMissingInputParameter;
}

bool StreamlineContext::smooth_motion_loaded() {
#ifdef _WIN64
	return GetModuleHandleA("NvPresent64.dll") != nullptr;
#else
	return false;
#endif
}

void StreamlineContext::apply_driver_profile(bool p_d3d12) {
#ifdef _WIN64
	// Only where frame generation can run at all: the DLL is the user's own, next to the executable.
	const String executable = OS::get_singleton()->get_executable_path().replace_char('\\', '/');
	if (!FileAccess::exists(executable.get_base_dir().path_join("sl.dlss_g.dll"))) {
		return;
	}

	NvidiaDriverProfile::Mode mode = GLOBAL_GET("rendering/streamline/frame_generation_driver_profile") ? NvidiaDriverProfile::MODE_ON : NvidiaDriverProfile::MODE_OFF;
	// BERLENGA_DRIVER_PROFILE=off|on|strict|restore, for tests: strict also pins the global multiplier overrides,
	// restore takes this executable's pins out again.
	const String env = OS::get_singleton()->get_environment("BERLENGA_DRIVER_PROFILE");
	if (env == "off") {
		mode = NvidiaDriverProfile::MODE_OFF;
	} else if (env == "on") {
		mode = NvidiaDriverProfile::MODE_ON;
	} else if (env == "strict") {
		mode = NvidiaDriverProfile::MODE_STRICT;
	} else if (env == "restore") {
		mode = NvidiaDriverProfile::MODE_RESTORE;
	} else if (!env.is_empty()) {
		WARN_PRINT(vformat("BERLENGA_DRIVER_PROFILE=%s is not one of off, on, strict, restore: ignored.", env));
	}

	const uint64_t begin = OS::get_singleton()->get_ticks_usec();
	HMODULE nvapi = LoadLibraryExA("nvapi64.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
	if (nvapi == nullptr) {
		return; // Not an NVIDIA driver.
	}
#ifdef TOOLS_ENABLED
	// The editor's executable runs every project.
	String profile_name = GODOT_VERSION_NAME;
#else
	String profile_name = GLOBAL_GET("application/config/name");
	if (profile_name.is_empty()) {
		profile_name = GODOT_VERSION_NAME;
	}
#endif
	NvidiaDriverProfile::QueryInterfaceFunc query = (NvidiaDriverProfile::QueryInterfaceFunc)(void *)GetProcAddress(nvapi, "nvapi_QueryInterface");
	driver_profile = NvidiaDriverProfile::apply(query, executable.utf16().get_data(), profile_name.utf16().get_data(), mode, p_d3d12);
	FreeLibrary(nvapi);
	driver_profile_blocks = NvidiaDriverProfile::blocks_frame_generation(driver_profile.after, p_d3d12);

	static const char *source_names[] = { "not set", "global", "this program" };
	String values;
	String changed;
	for (int i = 0; i < NvidiaDriverProfile::SETTING_MAX; i++) {
		const char *name = NvidiaDriverProfile::setting_name((NvidiaDriverProfile::Setting)i);
		const NvidiaDriverProfile::Value &before = driver_profile.before[i];
		const NvidiaDriverProfile::Value &after = driver_profile.after[i];
		values += vformat("\n  %s: %d (%s), was %d (%s)", name, after.value, source_names[after.source], before.value, source_names[before.source]);
		if (driver_profile.changed & (1u << i)) {
			changed += (changed.is_empty() ? "" : ", ") + String(name);
		}
	}
	const String details = vformat("NVIDIA driver profile for %s (%s, %.1f ms):%s", executable, driver_profile.application_found ? "found" : "none before this run", (OS::get_singleton()->get_ticks_usec() - begin) / 1000.0, values);
	if (env.is_empty()) {
		print_verbose(details);
	} else {
		print_line(details);
	}

	switch (driver_profile.status) {
		case NvidiaDriverProfile::STATUS_WRITTEN: {
			if (mode == NvidiaDriverProfile::MODE_RESTORE) {
				print_line(vformat("NVIDIA driver profile: this program follows the global settings again (%s).", changed));
			} else {
				print_line(vformat("NVIDIA driver profile: %s set to off / application-controlled for this program only, so that DLSS Frame Generation works. The global settings are unchanged.", changed));
			}
		} break;
		case NvidiaDriverProfile::STATUS_ACCESS_DENIED:
		case NvidiaDriverProfile::STATUS_FAILED: {
			const String reason = driver_profile.status == NvidiaDriverProfile::STATUS_ACCESS_DENIED ? String("Start it once as administrator, or turn Smooth Motion off for it in the NVIDIA app (Graphics > Program Settings).") : String("Turn Smooth Motion off for it in the NVIDIA app (Graphics > Program Settings).");
			const String message = vformat("NVIDIA driver profile: could not give this program its own frame generation settings (%s, NVAPI error %d). %s", driver_profile.failed_call, driver_profile.error, reason);
			if (driver_profile_blocks) {
				WARN_PRINT(message);
			} else {
				print_verbose(message);
			}
		} break;
		case NvidiaDriverProfile::STATUS_UNCHANGED:
		case NvidiaDriverProfile::STATUS_UNAVAILABLE:
			break;
	}
#endif
}

bool StreamlineContext::window_in_front() {
#ifdef _WIN32
	const HWND front = GetForegroundWindow();
	DWORD process = 0;
	return front != nullptr && GetWindowThreadProcessId(front, &process) != 0 && process == GetCurrentProcessId();
#else
	return true;
#endif
}

void StreamlineContext::dlssg_check_frames_shown(uint32_t p_presented) {
	static constexpr uint32_t WINDOW = 240;
	// sl.dlss_g stops interpolating while the presenting window is not the foreground window, and still reports the
	// status eOk ("DLSS-G disabled: window not focused" in its own log, 2.14). That is no fault: judge only frames
	// drawn in front.
	const bool in_front = window_in_front();
	if (in_front != dlssg_in_front) {
		dlssg_in_front = in_front;
		dlssg_window_presented = 0;
		dlssg_window_rendered = 0;
		dlssg_behind_frames = 0;
	}
	if (!in_front) {
		dlssg_frames_missing = false;
		dlssg_behind_presented = dlssg_behind_frames == 0 ? 0 : dlssg_behind_presented + p_presented;
		if (++dlssg_behind_frames == WINDOW && !dlssg_behind_told && dlssg_behind_presented * 10 < WINDOW * 11) {
			dlssg_behind_told = true;
			print_line("DLSS Frame Generation is on, but this window is not in front: NVIDIA Streamline shows generated frames only in the window in front. They come back when it is.");
		}
		return;
	}

	// The present count reaches the engine a few frames late: judge a window of frames, and keep judging.
	dlssg_window_presented += p_presented;
	if (++dlssg_window_rendered < WINDOW) {
		return;
	}
	dlssg_frames_missing = dlssg_window_presented * 10 < dlssg_window_rendered * 11; // Under 1.1 a rendered frame.
	dlssg_window_presented = 0;
	dlssg_window_rendered = 0;
	if (!dlssg_frames_missing || dlssg_frames_missing_warned) {
		return;
	}
	dlssg_frames_missing_warned = true;

	const NvidiaDriverProfile::Value &smooth_motion = driver_profile.after[NvidiaDriverProfile::SETTING_SMOOTH_MOTION];
	String reason;
	if (smooth_motion.value != 0) {
		reason = vformat("NVIDIA Smooth Motion is on %s and takes over the presents. Turn it off for this program in the NVIDIA app (Graphics > Program Settings).", smooth_motion.source == NvidiaDriverProfile::SOURCE_APPLICATION ? "for this program" : "for all programs");
	} else if (driver_profile_blocks) {
		reason = "The NVIDIA driver overrides the frame generation mode. Set it to follow the application for this program in the NVIDIA app (Graphics > Program Settings).";
	} else if (driver_profile.status == NvidiaDriverProfile::STATUS_WRITTEN) {
		reason = "This program's NVIDIA driver profile was changed in this run; restart it for the driver to use it.";
	} else if (smooth_motion_loaded()) {
		reason = "NVIDIA's Smooth Motion library (NvPresent64.dll) is loaded in this process, though no driver setting read here turns it on.";
	} else {
		reason = "No driver setting read here explains it. The window is in front. Another overlay or present hook can.";
	}
	WARN_PRINT("DLSS Frame Generation is on, but its generated frames are not shown (one present per rendered frame). " + reason);
}

void StreamlineContext::dlssg_report_status(const sl::ViewportHandle &p_viewport) {
	if (slDLSSGGetState == nullptr) {
		return;
	}

	sl::DLSSGState state{};
	if (slDLSSGGetState(p_viewport, state, nullptr) != sl::Result::eOk) {
		return;
	}
	// numFramesActuallyPresented counts presents since the previous call (2.10 to 2.14 headers), and this runs once a
	// rendered frame: the running totals give shown frames per rendered frame over any span.
	dlssg_presented_total += state.numFramesActuallyPresented;
	dlssg_polled_total++;

	uint32_t status = (uint32_t)state.status;
	if (status == (uint32_t)sl::DLSSGStatus::eOk) {
		dlssg_check_frames_shown(state.numFramesActuallyPresented);
	}
	if (status == dlssg_last_status) {
		return; // Only report changes, this is polled every frame.
	}
	dlssg_last_status = status;

	if (status == (uint32_t)sl::DLSSGStatus::eOk) {
		return;
	}

	// DLSS-G presents magenta frames when any of these are set, so make the reason visible.
	String reasons;
	if (status & (uint32_t)sl::DLSSGStatus::eFailResolutionTooLow) {
		reasons += "\n- Output resolution is too low (minimum " + itos(state.minWidthOrHeight) + " px).";
	}
	if (status & (uint32_t)sl::DLSSGStatus::eFailReflexNotDetectedAtRuntime) {
		reasons += "\n- Reflex is not running. Reflex must be active while DLSS Frame Generation is on.";
	}
	if (status & (uint32_t)sl::DLSSGStatus::eFailHDRFormatNotSupported) {
		reasons += "\n- The swap chain back buffer format is not supported.";
	}
	if (status & (uint32_t)sl::DLSSGStatus::eFailCommonConstantsInvalid) {
		reasons += "\n- Invalid common constants were provided (camera matrices, jitter or motion vectors).";
	}
	if (status & (uint32_t)sl::DLSSGStatus::eFailGetCurrentBackBufferIndexNotCalled) {
		reasons += "\n- IDXGISwapChain3::GetCurrentBackBufferIndex was not called before presenting.";
	}
	if (reasons.is_empty()) {
		reasons = "\n- Unknown status: " + itos(status) + ".";
	}

	ERR_PRINT("DLSS Frame Generation is not working and will present corrupted (magenta) frames:" + reasons);
}

void StreamlineContext::pcl_set_options(const sl::PCLOptions &opts) {
	STREAMLINE_GAME_ONLY; // Disable PCL for editor or project settings.

	pcl_options = opts;
	pcl_options_dirty = false;
	sl::Result result = this->slPCLSetOptions ? this->slPCLSetOptions(opts) : sl::Result::eOk;
	ERR_FAIL_COND_MSG(result != sl::Result::eOk, StreamlineContext::result_to_string(result));
}

void StreamlineContext::pcl_marker(sl::FrameToken *frameToken, sl::PCLMarker marker) {
	STREAMLINE_GAME_ONLY; // Disable PCL for editor or project settings.

	sl::Result result = this->slPCLSetMarker ? this->slPCLSetMarker(marker, *frameToken) : sl::Result::eOk;
	ERR_FAIL_COND_MSG(result != sl::Result::eOk, StreamlineContext::result_to_string(result));
}

void StreamlineContext::reflex_sleep(sl::FrameToken *frameToken) {
	STREAMLINE_GAME_ONLY; // Disable reflex for editor or project settings.

	if (frameToken == nullptr) {
		return;
	}

	sl::Result result = this->slReflexSleep ? this->slReflexSleep(*frameToken) : sl::Result::eOk;
	ERR_FAIL_COND_MSG(result != sl::Result::eOk, StreamlineContext::result_to_string(result));
}

void StreamlineContext::reflex_get_state(sl::ReflexState &reflexState) {
	STREAMLINE_GAME_ONLY; // Disable reflex for editor or project settings.

	sl::Result result = this->slReflexGetState ? this->slReflexGetState(reflexState) : sl::Result::eOk;
	ERR_FAIL_COND_MSG(result != sl::Result::eOk, StreamlineContext::result_to_string(result));
}

sl::FrameToken *StreamlineContext::get_new_frame_token() {
	sl::Result result = this->slGetNewFrameToken ? this->slGetNewFrameToken(last_token, nullptr) : sl::Result::eOk;
	ERR_FAIL_COND_V_MSG(result != sl::Result::eOk, nullptr, StreamlineContext::result_to_string(result));
	return last_token;
}

const char *StreamlineContext::dlss_mode_name(sl::DLSSMode p_mode) {
	switch (p_mode) {
		case sl::DLSSMode::eDLAA:
			return "dlaa";
		case sl::DLSSMode::eUltraQuality:
			return "ultra_quality";
		case sl::DLSSMode::eMaxQuality:
			return "quality";
		case sl::DLSSMode::eBalanced:
			return "balanced";
		case sl::DLSSMode::eMaxPerformance:
			return "performance";
		case sl::DLSSMode::eUltraPerformance:
			return "ultra_performance";
		default:
			return "";
	}
}

const char *StreamlineContext::result_to_string(sl::Result result) {
	switch (result) {
		case sl::Result::eOk:
			return "sl::eOk";
		case sl::Result::eErrorIO:
			return "sl::eErrorIO";
		case sl::Result::eErrorDriverOutOfDate:
			return "sl::eErrorDriverOutOfDate";
		case sl::Result::eErrorOSOutOfDate:
			return "sl::eErrorOSOutOfDate";
		case sl::Result::eErrorOSDisabledHWS:
			return "sl::eErrorOSDisabledHWS";
		case sl::Result::eErrorDeviceNotCreated:
			return "sl::eErrorDeviceNotCreated";
		case sl::Result::eErrorNoSupportedAdapterFound:
			return "sl::eErrorNoSupportedAdapterFound";
		case sl::Result::eErrorAdapterNotSupported:
			return "sl::eErrorAdapterNotSupported";
		case sl::Result::eErrorNoPlugins:
			return "sl::eErrorNoPlugins";
		case sl::Result::eErrorVulkanAPI:
			return "sl::eErrorVulkanAPI";
		case sl::Result::eErrorDXGIAPI:
			return "sl::eErrorDXGIAPI";
		case sl::Result::eErrorD3DAPI:
			return "sl::eErrorD3DAPI";
		case sl::Result::eErrorNRDAPI:
			return "sl::eErrorNRDAPI";
		case sl::Result::eErrorNVAPI:
			return "sl::eErrorNVAPI";
		case sl::Result::eErrorReflexAPI:
			return "sl::eErrorReflexAPI";
		case sl::Result::eErrorNGXFailed:
			return "sl::eErrorNGXFailed";
		case sl::Result::eErrorJSONParsing:
			return "sl::eErrorJSONParsing";
		case sl::Result::eErrorMissingProxy:
			return "sl::eErrorMissingProxy";
		case sl::Result::eErrorMissingResourceState:
			return "sl::eErrorMissingResourceState";
		case sl::Result::eErrorInvalidIntegration:
			return "sl::eErrorInvalidIntegration";
		case sl::Result::eErrorMissingInputParameter:
			return "sl::eErrorMissingInputParameter";
		case sl::Result::eErrorNotInitialized:
			return "sl::eErrorNotInitialized";
		case sl::Result::eErrorComputeFailed:
			return "sl::eErrorComputeFailed";
		case sl::Result::eErrorInitNotCalled:
			return "sl::eErrorInitNotCalled";
		case sl::Result::eErrorExceptionHandler:
			return "sl::eErrorExceptionHandler";
		case sl::Result::eErrorInvalidParameter:
			return "sl::eErrorInvalidParameter";
		case sl::Result::eErrorMissingConstants:
			return "sl::eErrorMissingConstants";
		case sl::Result::eErrorDuplicatedConstants:
			return "sl::eErrorDuplicatedConstants";
		case sl::Result::eErrorMissingOrInvalidAPI:
			return "sl::eErrorMissingOrInvalidAPI";
		case sl::Result::eErrorCommonConstantsMissing:
			return "sl::eErrorCommonConstantsMissing";
		case sl::Result::eErrorUnsupportedInterface:
			return "sl::eErrorUnsupportedInterface";
		case sl::Result::eErrorFeatureMissing:
			return "sl::eErrorFeatureMissing";
		case sl::Result::eErrorFeatureNotSupported:
			return "sl::eErrorFeatureNotSupported";
		case sl::Result::eErrorFeatureMissingHooks:
			return "sl::eErrorFeatureMissingHooks";
		case sl::Result::eErrorFeatureFailedToLoad:
			return "sl::eErrorFeatureFailedToLoad";
		case sl::Result::eErrorFeatureWrongPriority:
			return "sl::eErrorFeatureWrongPriority";
		case sl::Result::eErrorFeatureMissingDependency:
			return "sl::eErrorFeatureMissingDependency";
		case sl::Result::eErrorFeatureManagerInvalidState:
			return "sl::eErrorFeatureManagerInvalidState";
		case sl::Result::eErrorInvalidState:
			return "sl::eErrorInvalidState";
		case sl::Result::eWarnOutOfVRAM:
			return "sl::eWarnOutOfVRAM";
		default:
			return "sl::eUnknown";
	}
}

void StreamlineContext::initialize(bool d3d12) {
	StreamlineContext::get().is_game = true;
	if (Engine::get_singleton()->is_editor_hint() || Engine::get_singleton()->is_project_manager_hint()) {
		StreamlineContext::get().is_game = false;
	}

	if (StreamlineContext::get().slInit != nullptr) {
		return; // already initialized.
	}

	// Before Streamline, NGX and the graphics driver load: each reads the driver's profile when it starts.
	StreamlineContext::get().apply_driver_profile(d3d12);

	StreamlineContext::get().load_functions(d3d12);
	if (StreamlineContext::get().slInit == nullptr) {
		return;
	}

	sl::Preferences pref;

	Vector<sl::Feature> featuresToLoad;

	if (StreamlineContext::get().is_game) {
		featuresToLoad.push_back(sl::kFeaturePCL);
		featuresToLoad.push_back(sl::kFeatureReflex);
		featuresToLoad.push_back(sl::kFeatureDLSS_G);

		if (bool(GLOBAL_GET("rendering/streamline/streamline_imgui"))) {
			featuresToLoad.push_back(sl::kFeatureImGUI);
		}
	}
	featuresToLoad.push_back(sl::kFeatureDLSS);
	featuresToLoad.push_back(sl::kFeatureDLSS_RR); // DLSS Ray Reconstruction
	featuresToLoad.push_back(sl::kFeatureNIS);

	pref.featuresToLoad = featuresToLoad.ptr();
	pref.numFeaturesToLoad = featuresToLoad.size();

	pref.renderAPI = d3d12 ? sl::RenderAPI::eD3D12 : sl::RenderAPI::eVulkan;
	pref.applicationId = 0x90d07004;
	// Bundled plugins only: OTA plugins can mismatch the interposer.
	pref.flags = sl::PreferenceFlags::eDisableCLStateTracking | sl::PreferenceFlags::eUseFrameBasedResourceTagging;

	// BERLENGA_SL_LOG=1 logs Streamline's info, warnings and errors without the project setting (PC runs of a bench);
	// 2 is verbose, as the setting.
	const String sl_log_env = OS::get_singleton()->get_environment("BERLENGA_SL_LOG");
	if (bool(GLOBAL_GET("rendering/streamline/streamline_log")) || sl_log_env.to_int() > 0) {
		pref.logLevel = sl_log_env.to_int() == 1 ? sl::LogLevel::eDefault : sl::LogLevel::eVerbose;
		pref.showConsole = false;
		pref.logMessageCallback = [](sl::LogType type, const char *msg) { fprintf(stderr, "[sl] %s", msg); };
	} else {
		pref.logLevel = sl::LogLevel::eOff;
		pref.showConsole = false;
	}
	sl::Result result = StreamlineContext::get().slInit(pref, sl::kSDKVersion);
	ERR_FAIL_COND_MSG(result != sl::Result::eOk, StreamlineContext::result_to_string(result));
}

#endif
