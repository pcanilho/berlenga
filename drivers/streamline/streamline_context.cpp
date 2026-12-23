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

#include <cstdio>

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/os/os.h"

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
