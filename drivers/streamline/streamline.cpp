/**************************************************************************/
/*  streamline.cpp                                                        */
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

#include "streamline.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/math/math_funcs.h"
#include "core/object/object.h"
#ifdef STREAMLINE_ENABLED
#include "drivers/streamline/streamline_context.h"
#endif

#ifdef STREAMLINE_ENABLED
// "?" or empty (NVIDIA's per-mode default) or one letter of p_allowed, case-insensitive; 0 (and a warning) otherwise,
// so a typo in a game's options never reaches DLSS as a preset that falls back silently.
static char _dlss_preset_letter(const Variant &p_value, const char *p_allowed, const char *p_parameter) {
	const String preset = String(p_value).strip_edges().to_upper();
	if (preset.is_empty() || preset == "?") {
		return '?';
	}
	if (preset.length() == 1) {
		for (const char *c = p_allowed; *c; c++) {
			if (preset[0] == (char32_t)*c) {
				return *c;
			}
		}
	}
	WARN_PRINT(vformat("Streamline: %s \"%s\" is not a preset this DLSS runs; use \"?\" or one of %s. Keeping the current preset.", p_parameter, preset, String(p_allowed)));
	return 0;
}
#endif

Streamline *Streamline::singleton = nullptr;

void Streamline::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_parameter", "parameter_type", "value"), &Streamline::set_parameter);
	ClassDB::bind_method(D_METHOD("get_capability", "capability_type"), &Streamline::get_capability);
	ClassDB::bind_method(D_METHOD("get_frame_generation_state"), &Streamline::get_frame_generation_state);
	ClassDB::bind_method(D_METHOD("get_latency_report"), &Streamline::get_latency_report);
	ClassDB::bind_method(D_METHOD("get_super_resolution_modes", "target_size"), &Streamline::get_super_resolution_modes);
	ClassDB::bind_method(D_METHOD("get_super_resolution_state"), &Streamline::get_super_resolution_state);
	ClassDB::bind_method(D_METHOD("get_super_resolution_scale", "target_size", "mode"), &Streamline::get_super_resolution_scale);

	BIND_ENUM_CONSTANT(STREAMLINE_PARAM_REFLEX_MODE);
	BIND_ENUM_CONSTANT(STREAMLINE_PARAM_REFLEX_FRAME_LIMIT_US);
	BIND_ENUM_CONSTANT(STREAMLINE_PARAM_DLSS_PRESET);
	BIND_ENUM_CONSTANT(STREAMLINE_PARAM_DLSS_RR_PRESET);
	BIND_ENUM_CONSTANT(STREAMLINE_PARAM_DLSSG_MULTIPLIER);
	BIND_ENUM_CONSTANT(STREAMLINE_PARAM_DLSSG_UI);

	BIND_ENUM_CONSTANT(STREAMLINE_CAPABILITY_DLSS);
	BIND_ENUM_CONSTANT(STREAMLINE_CAPABILITY_DLSS_G);
	BIND_ENUM_CONSTANT(STREAMLINE_CAPABILITY_DLSS_RR);
	BIND_ENUM_CONSTANT(STREAMLINE_CAPABILITY_NIS);
	BIND_ENUM_CONSTANT(STREAMLINE_CAPABILITY_REFLEX);
	BIND_ENUM_CONSTANT(STREAMLINE_CAPABILITY_PCL);
}

void Streamline::register_singleton() {
	GDREGISTER_CLASS(Streamline);
	Engine::get_singleton()->add_singleton(Engine::Singleton("Streamline", Streamline::get_singleton()));

	GLOBAL_DEF("rendering/streamline/streamline_log", false);
	GLOBAL_DEF("rendering/streamline/streamline_imgui", false);
	GLOBAL_DEF(PropertyInfo(Variant::INT, "rendering/streamline/reflex_mode", PROPERTY_HINT_RANGE, "0,2,1"), 0);
	GLOBAL_DEF(PropertyInfo(Variant::INT, "rendering/streamline/reflex_frame_limit_us", PROPERTY_HINT_RANGE, "0,1000000,1"), 0);
	// The presets the DLSS 310.5 runtime runs (DLSS Programming Guide 310.5.0, section 3.12): "?" is NVIDIA's own pick
	// per quality mode (K for DLAA, Quality and Balanced, M for Performance, L for Ultra Performance). G-I and N-O only
	// revert to it, so they are not offered. Ray Reconstruction runs D, E and, from Streamline 2.14, F (its default
	// transformer; on older runtimes F reverts to the default, sl_dlss_d.h).
	GLOBAL_DEF(PropertyInfo(Variant::STRING, "rendering/streamline/dlss_preset", PROPERTY_HINT_ENUM, "?,F,J,K,L,M"), "?");
	GLOBAL_DEF(PropertyInfo(Variant::STRING, "rendering/streamline/dlss_ray_reconstruction_preset", PROPERTY_HINT_ENUM, "?,D,E,F"), "?");
	// DLSS Frame Generation: off is upstream behaviour. Defined here, before the device exists, because Streamline
	// reads both right after device creation (defined with the rendering server's settings they read as missing,
	// and frame_generation_ui as false).
	GLOBAL_DEF(PropertyInfo(Variant::INT, "rendering/streamline/frame_generation", PROPERTY_HINT_ENUM, "Off,2x,3x,4x,Max"), 0);
	GLOBAL_DEF("rendering/streamline/frame_generation_ui", true);
	GLOBAL_DEF("rendering/streamline/frame_generation_driver_profile", true);
}

Streamline *Streamline::get_singleton() {
	return singleton;
}

Streamline::Streamline() {
	singleton = this;
}

Streamline::~Streamline() {
	singleton = nullptr;
}

void Streamline::update_project_settings() {
#ifdef STREAMLINE_ENABLED
	set_parameter(STREAMLINE_PARAM_REFLEX_MODE, (double)GLOBAL_GET("rendering/streamline/reflex_mode"));
	set_parameter(STREAMLINE_PARAM_REFLEX_FRAME_LIMIT_US, (double)GLOBAL_GET("rendering/streamline/reflex_frame_limit_us"));
	set_parameter(STREAMLINE_PARAM_DLSS_PRESET, GLOBAL_GET("rendering/streamline/dlss_preset"));
	set_parameter(STREAMLINE_PARAM_DLSS_RR_PRESET, GLOBAL_GET("rendering/streamline/dlss_ray_reconstruction_preset"));
	// rendering/streamline/frame_generation: 0 Off, 1 2x, 2 3x, 3 4x, 4 Max. Off leaves the multiplier at 2x for
	// a script that turns Viewport.frame_generation on itself.
	const int fg_setting = (int)GLOBAL_GET("rendering/streamline/frame_generation");
	set_parameter(STREAMLINE_PARAM_DLSSG_MULTIPLIER, fg_setting >= 4 ? 0 : MAX(2, fg_setting + 1));
	set_parameter(STREAMLINE_PARAM_DLSSG_UI, (bool)GLOBAL_GET("rendering/streamline/frame_generation_ui"));
#endif
}

void Streamline::emit_marker(StreamlineMarkerType marker) {
#ifdef STREAMLINE_ENABLED
	StreamlineContext &sl_context = StreamlineContext::get();

	switch (marker) {
		case StreamlineMarkerType::STREAMLINE_MARKER_INITIALIZE_VULKAN:
		case StreamlineMarkerType::STREAMLINE_MARKER_INITIALIZE_D3D12:
			sl_context.initialize(marker == StreamlineMarkerType::STREAMLINE_MARKER_INITIALIZE_D3D12);
			return;
		case StreamlineMarkerType::STREAMLINE_MARKER_AFTER_DEVICE_CREATION:
			sl_context.load_functions_post_init();

			if (sl_context.streamline_capabilities.pcl_available) {
				sl::PCLOptions pcl_options = {};
				pcl_options.virtualKey = sl::PCLHotKey::eVK_F13;
				pcl_options.idThread = 0;
				sl_context.pcl_set_options(pcl_options);
			}

			if (sl_context.streamline_capabilities.reflex_available) {
				sl::ReflexOptions reflex_options = {};
				reflex_options.frameLimitUs = 0;
				reflex_options.virtualKey = (uint16_t)sl::PCLHotKey::eVK_F13;
				reflex_options.mode = sl::ReflexMode::eOff;
				reflex_options.useMarkersToOptimize = false;
				reflex_options.idThread = 0;
				sl_context.reflex_set_options(reflex_options);
			}

			// load initial project settings
			update_project_settings();
			return;
		case StreamlineMarkerType::STREAMLINE_MARKER_BEFORE_DEVICE_DESTROY:
			if (sl_context.slShutdown) {
				sl_context.slShutdown();
				sl_context.slShutdown = nullptr;
			}
			return;
		default:
			break;
	}

	if (!sl_context.is_game || !sl_context.streamline_capabilities.reflex_available) {
		// Make sure we still get frame tokens, needed for DLSS.
		if (marker == StreamlineMarkerType::STREAMLINE_MARKER_BEFORE_MESSAGE_LOOP) {
			sl_context.get_new_frame_token();
		}
		return;
	}

	sl::PCLMarker sl_marker = sl::PCLMarker::eMaximum;
	switch (marker) {
		case StreamlineMarkerType::STREAMLINE_MARKER_MODIFY_SWAPCHAIN:
			sl_context.dlssg_disable();
			return;
		case StreamlineMarkerType::STREAMLINE_MARKER_BEFORE_MESSAGE_LOOP:
			if (sl_context.dlssg_delay > 0) {
				--sl_context.dlssg_delay;
			}
			if (sl_context.pcl_options_dirty) {
				sl_context.pcl_set_options(sl_context.pcl_options);
			}
			if (sl_context.reflex_options_dirty) {
				sl_context.reflex_set_options(sl_context.reflex_options);
			}

			sl_context.get_new_frame_token();
			// DLSS-G requires slReflexSleep to be called every frame while it is active.
			if (sl_context.reflex_is_active() || sl_context.reflex_options.frameLimitUs > 0 || sl_context.dlssg_active()) {
				sl_context.reflex_sleep(sl_context.last_token);
			}
			break;
		case StreamlineMarkerType::STREAMLINE_MARKER_BEGIN_RENDER:
			sl_marker = sl::PCLMarker::eRenderSubmitStart;
			break;
		case StreamlineMarkerType::STREAMLINE_MARKER_END_RENDER:
			sl_marker = sl::PCLMarker::eRenderSubmitEnd;
			break;
		case StreamlineMarkerType::STREAMLINE_MARKER_BEGIN_SIMULATION:
			sl_marker = sl::PCLMarker::eSimulationStart;
			break;
		case StreamlineMarkerType::STREAMLINE_MARKER_END_SIMULATION:
			sl_marker = sl::PCLMarker::eSimulationEnd;
			break;
		case StreamlineMarkerType::STREAMLINE_MARKER_BEGIN_PRESENT:
			sl_marker = sl::PCLMarker::ePresentStart;
			break;
		case StreamlineMarkerType::STREAMLINE_MARKER_END_PRESENT:
			sl_marker = sl::PCLMarker::ePresentEnd;
			break;
		case StreamlineMarkerType::STREAMLINE_MARKER_PC_PING:
			sl_marker = sl::PCLMarker::ePCLatencyPing;
			break;
		default:
			return;
	}

	// The render and present markers must name the frame whose constants and tags were set (DLSS-G guide 8.0). With a
	// separate render thread the main thread's token is already the next frame's.
	const bool from_render = marker == STREAMLINE_MARKER_BEGIN_RENDER || marker == STREAMLINE_MARKER_END_RENDER || marker == STREAMLINE_MARKER_BEGIN_PRESENT || marker == STREAMLINE_MARKER_END_PRESENT;
	sl::FrameToken *token = from_render && sl_context.render_token ? sl_context.render_token : sl_context.last_token;
	if (token && sl_marker != sl::PCLMarker::eMaximum) {
		sl_context.pcl_marker(token, sl_marker);
	}
#endif
}
void Streamline::set_parameter(StreamlineParameterType p_parameter_type, const Variant &p_value) {
	_THREAD_SAFE_METHOD_
	switch (p_parameter_type) {
#ifdef STREAMLINE_ENABLED
		case StreamlineParameterType::STREAMLINE_PARAM_REFLEX_MODE: {
			double val = p_value;
			sl::ReflexMode newMode;
			if (val > 1.0) {
				newMode = sl::ReflexMode::eLowLatencyWithBoost;
			} else if (val > 0.0) {
				newMode = sl::ReflexMode::eLowLatency;
			} else {
				newMode = sl::ReflexMode::eOff;
			}

			StreamlineContext::get().reflex_request_mode(newMode);
			break;
		}
		case StreamlineParameterType::STREAMLINE_PARAM_REFLEX_FRAME_LIMIT_US: {
			double val = p_value;
			bool updated = StreamlineContext::get().reflex_options.frameLimitUs != (unsigned int)val;
			StreamlineContext::get().reflex_options.frameLimitUs = (unsigned int)val;
			if (updated) {
				StreamlineContext::get().reflex_options_dirty = true;
			}
			break;
		}
		case StreamlineParameterType::STREAMLINE_PARAM_DLSSG_MULTIPLIER: {
			// Frames to generate per rendered frame is the multiplier less one; 0 asks for the most the GPU allows
			// (DLSSGState::numFramesToGenerateMax: 1 on RTX 40; up to 5, i.e. 6x, on RTX 50 with Streamline 2.14 and
			// a DLSS 4.5 frame generation DLL). Anything above the GPU's limit is clamped to it when applied.
			const int multiplier = (int)p_value;
			StreamlineContext::get().dlssg_frames_requested = multiplier <= 0 ? 0 : CLAMP(multiplier - 1, 1, 5);
			break;
		}
		case StreamlineParameterType::STREAMLINE_PARAM_DLSSG_UI: {
			StreamlineContext::get().dlssg_ui = (bool)p_value;
			break;
		}
		// A player's choice, any time: Streamline recreates the DLSS feature on the next frame when a preset changes
		// (sl.dlss dlssBeginEvent compares every preset of DLSSOptions), so the history restarts once.
		case StreamlineParameterType::STREAMLINE_PARAM_DLSS_PRESET: {
			const char preset = _dlss_preset_letter(p_value, "FJKLM", "STREAMLINE_PARAM_DLSS_PRESET");
			if (preset != 0) {
				StreamlineContext::get().dlss_default_preset = preset;
			}
			break;
		}
		case StreamlineParameterType::STREAMLINE_PARAM_DLSS_RR_PRESET: {
			const char preset = _dlss_preset_letter(p_value, "DEF", "STREAMLINE_PARAM_DLSS_RR_PRESET");
			if (preset != 0) {
				StreamlineContext::get().dlss_rr_default_preset = preset;
			}
			break;
		}
#endif
		default:
			break;
	}
}

bool Streamline::get_capability(StreamlineCapabilityType p_capability_type) {
#ifdef STREAMLINE_ENABLED
	_THREAD_SAFE_METHOD_
	switch (p_capability_type) {
		case STREAMLINE_CAPABILITY_DLSS:
			return StreamlineContext::get().streamline_capabilities.dlss_available;
		case STREAMLINE_CAPABILITY_DLSS_G:
			return StreamlineContext::get().streamline_capabilities.dlss_g_available;
		case STREAMLINE_CAPABILITY_DLSS_RR:
			return StreamlineContext::get().streamline_capabilities.dlss_rr_available;
		case STREAMLINE_CAPABILITY_NIS:
			return StreamlineContext::get().streamline_capabilities.nis_available;
		case STREAMLINE_CAPABILITY_REFLEX:
			return StreamlineContext::get().streamline_capabilities.reflex_available;
		case STREAMLINE_CAPABILITY_PCL:
			return StreamlineContext::get().streamline_capabilities.pcl_available;
	}
#endif
	return false;
}
Dictionary Streamline::get_frame_generation_state() {
	Dictionary state;
	state["active"] = false;
#ifdef STREAMLINE_ENABLED
	_THREAD_SAFE_METHOD_
	StreamlineContext &ctx = StreamlineContext::get();
	static const char *profile_states[] = { "unavailable", "unchanged", "written", "access_denied", "failed" };
	state["driver_profile"] = profile_states[ctx.driver_profile.status];
	state["driver_blocks"] = ctx.driver_profile_blocks;
	state["smooth_motion"] = ctx.driver_profile.after[NvidiaDriverProfile::SETTING_SMOOTH_MOTION].value != 0;
	state["smooth_motion_loaded"] = StreamlineContext::smooth_motion_loaded();
	state["frames_missing"] = ctx.dlssg_frames_missing;
	state["window_in_front"] = StreamlineContext::window_in_front();
	if (ctx.slDLSSGGetState == nullptr || ctx.dlssg_viewport == sl::ViewportHandle(-1)) {
		return state;
	}
	sl::DLSSGState sl_state{};
	if (ctx.slDLSSGGetState(ctx.dlssg_viewport, sl_state, nullptr) != sl::Result::eOk) {
		return state;
	}
	state["active"] = true;
	state["status"] = (int)sl_state.status;
	state["presented"] = (int)sl_state.numFramesActuallyPresented;
	state["generate_max"] = (int)sl_state.numFramesToGenerateMax;
	state["min_size"] = (int)sl_state.minWidthOrHeight;
	state["vram_mb"] = (int)(sl_state.estimatedVRAMUsageInBytes / (1024 * 1024));
	// Frames generated per rendered frame as set, and the multiplier that gives (frames shown per rendered frame).
	state["generated"] = (int)ctx.dlssg_frames_active;
	state["multiplier"] = (int)ctx.dlssg_frames_active + 1;
	state["ui_tagged"] = ctx.dlssg_ui_tagged;
	state["ui_skip"] = String(ctx.dlssg_ui_skip);
	state["ui_recomposition"] = ctx.dlssg_ui_recomposition;
	state["plugin_versions"] = ctx.plugin_versions;
	// For an options menu (DLSS-G guide 14.2, 22.1): both are D3D12 only in Streamline 2.14, so false on Vulkan.
	state["dynamic_supported"] = sl_state.bIsDynamicMFGSupported == sl::Boolean::eTrue;
	state["vsync_supported"] = sl_state.bIsVsyncSupportAvailable == sl::Boolean::eTrue;
	// Running totals (frames presented by DLSS-G, rendered frames): the difference of two reads over a span gives
	// shown frames per rendered frame, which "presented" (since the previous poll) cannot.
	state["presented_total"] = (int64_t)ctx.dlssg_presented_total;
	state["rendered_total"] = (int64_t)ctx.dlssg_polled_total;
#endif
	return state;
}

Dictionary Streamline::get_latency_report() {
	// Reflex latency report (sl::ReflexState::frameReport, the last 64 rendered frames; NVAPI
	// NV_LATENCY_RESULT_PARAMS). Times are microseconds. "sim_to_render_end" is the Reflex SDK's game-to-render
	// latency (simulation start to the GPU finishing the frame); "sim_to_present_end" stops at the present
	// call's return. Neither includes the display: PC latency proper comes from FrameView (PCL markers).
	Dictionary report;
	report["valid"] = false;
#ifdef STREAMLINE_ENABLED
	_THREAD_SAFE_METHOD_
	StreamlineContext &ctx = StreamlineContext::get();
	if (!ctx.is_game || ctx.slReflexGetState == nullptr || !ctx.streamline_capabilities.reflex_available) {
		return report;
	}
	sl::ReflexState reflex_state{};
	if (ctx.slReflexGetState(reflex_state) != sl::Result::eOk || !reflex_state.latencyReportAvailable) {
		return report;
	}
	double sum_render = 0.0;
	double sum_present = 0.0;
	double sum_gpu_frame = 0.0;
	double sum_gpu_active = 0.0;
	int count = 0;
	for (int i = 0; i < sl::kReflexFrameReportCount; i++) {
		const sl::ReflexReport &r = reflex_state.frameReport[i];
		if (r.frameID == 0 || r.simStartTime == 0 || r.gpuRenderEndTime < r.simStartTime || r.presentEndTime < r.simStartTime) {
			continue;
		}
		sum_render += (double)(r.gpuRenderEndTime - r.simStartTime);
		sum_present += (double)(r.presentEndTime - r.simStartTime);
		sum_gpu_frame += (double)r.gpuFrameTimeUs;
		sum_gpu_active += (double)r.gpuActiveRenderTimeUs;
		count++;
	}
	if (count == 0) {
		return report;
	}
	report["valid"] = true;
	report["frames"] = count;
	report["sim_to_render_end_us"] = sum_render / count;
	report["sim_to_present_end_us"] = sum_present / count;
	report["gpu_frame_us"] = sum_gpu_frame / count;
	report["gpu_active_render_us"] = sum_gpu_active / count;
#endif
	return report;
}

Array Streamline::get_super_resolution_modes(const Vector2i &p_target) {
	Array modes;
#ifdef STREAMLINE_ENABLED
	_THREAD_SAFE_METHOD_
	StreamlineContext &ctx = StreamlineContext::get();
	if (ctx.slDLSSGetOptimalSettings == nullptr || !ctx.streamline_capabilities.dlss_available || p_target.x <= 0 || p_target.y <= 0) {
		return modes;
	}
	const sl::DLSSMode list[] = { sl::DLSSMode::eDLAA, sl::DLSSMode::eMaxQuality, sl::DLSSMode::eBalanced, sl::DLSSMode::eMaxPerformance, sl::DLSSMode::eUltraPerformance };
	for (sl::DLSSMode mode : list) {
		sl::DLSSOptions options{};
		options.mode = mode;
		options.outputWidth = p_target.x;
		options.outputHeight = p_target.y;
		sl::DLSSOptimalSettings settings{};
		if (ctx.slDLSSGetOptimalSettings(options, settings) != sl::Result::eOk) {
			continue;
		}
		Dictionary d;
		d["mode"] = StreamlineContext::dlss_mode_name(mode);
		d["optimal"] = Vector2i(settings.optimalRenderWidth, settings.optimalRenderHeight);
		d["min"] = Vector2i(settings.renderWidthMin, settings.renderHeightMin);
		d["max"] = Vector2i(settings.renderWidthMax, settings.renderHeightMax);
		modes.push_back(d);
	}
#endif
	return modes;
}

float Streamline::get_super_resolution_scale(const Vector2i &p_target, const String &p_mode) {
	// The viewport renders at ceil(output * scale) on each axis: a scale that lands on the mode's
	// optimal size exactly, both axes, where a plain ratio can round one axis a pixel over (240 * 3
	// lines into 720 gave 241 at 0.3334, and no mode took it).
	Array modes = get_super_resolution_modes(p_target);
	for (int i = 0; i < modes.size(); i++) {
		Dictionary m = modes[i];
		if (String(m["mode"]) != p_mode) {
			continue;
		}
		Vector2i optimal = m["optimal"];
		if (optimal.x <= 0 || optimal.y <= 0) {
			return 0.0;
		}
		float hi = MIN(float(optimal.x) / float(p_target.x), float(optimal.y) / float(p_target.y));
		float lo = MAX(float(optimal.x - 1) / float(p_target.x), float(optimal.y - 1) / float(p_target.y));
		for (int step = 1; step < 64; step++) {
			float scale = hi - (hi - lo) * float(step) / 64.0f;
			if (Math::ceil(float(p_target.x) * scale) == float(optimal.x) && Math::ceil(float(p_target.y) * scale) == float(optimal.y)) {
				return scale;
			}
		}
		return 0.0;
	}
	return 0.0;
}

Dictionary Streamline::get_super_resolution_state() {
	Dictionary state;
	state["working"] = false;
	state["ray_reconstruction_working"] = false;
	state["preset"] = "?";
	state["ray_reconstruction_preset"] = "?";
#ifdef STREAMLINE_ENABLED
	_THREAD_SAFE_METHOD_
	StreamlineContext &ctx = StreamlineContext::get();
	state["target"] = ctx.sr_target;
	state["render"] = ctx.sr_render;
	state["mode"] = StreamlineContext::dlss_mode_name(ctx.sr_mode);
	state["working"] = ctx.sr_mode != sl::DLSSMode::eOff;
	state["ray_reconstruction_mode"] = StreamlineContext::dlss_mode_name(ctx.rr_mode);
	state["ray_reconstruction_working"] = ctx.rr_mode != sl::DLSSMode::eOff;
	state["preset"] = String::chr(ctx.dlss_default_preset);
	state["ray_reconstruction_preset"] = String::chr(ctx.dlss_rr_default_preset);
#endif
	return state;
}

void Streamline::set_internal_parameter(const char *key, void *value) {
#ifdef STREAMLINE_ENABLED
	_THREAD_SAFE_METHOD_
#if STREAMLINE_ENABLED_VULKAN
	if (strcmp(key, "vulkan_physical_device") == 0) {
		void *phys_device = (void *)value;
		StreamlineContext::get().streamline_capabilities = StreamlineContext::get().enumerate_support_vulkan(phys_device);
	}
#endif
#if STREAMLINE_ENABLED_D3D12
	if (strcmp(key, "d3d12_adapter_luid") == 0) {
		void *adapter_luid = (void *)value;
		StreamlineContext::get().streamline_capabilities = StreamlineContext::get().enumerate_support_d3d12(adapter_luid);
	}
	if (strcmp(key, "d3d12_device") == 0) {
		void *d3d_device = (void *)value;
		StreamlineContext::get().init_device_d3d12(d3d_device);
	}
#endif
#endif
}

void *Streamline::get_internal_parameter(StreamlineInternalParameterType p_internal_parameter_type) {
#ifdef STREAMLINE_ENABLED
#if STREAMLINE_ENABLED_D3D12
	switch (p_internal_parameter_type) {
		case STREAMLINE_INTERNAL_PARAMETER_FUNC_D3D12GetInterface:
			return StreamlineContext::get().func_D3D12GetInterface;
		case STREAMLINE_INTERNAL_PARAMETER_FUNC_D3D12CreateDevice:
			return StreamlineContext::get().func_D3D12CreateDevice;
		case STREAMLINE_INTERNAL_PARAMETER_FUNC_DXGIGetDebugInterface1:
			return StreamlineContext::get().func_DXGIGetDebugInterface1;
		case STREAMLINE_INTERNAL_PARAMETER_FUNC_CreateDXGIFactory:
			return StreamlineContext::get().func_CreateDXGIFactory;
		case STREAMLINE_INTERNAL_PARAMETER_FUNC_CreateDXGIFactory1:
			return StreamlineContext::get().func_CreateDXGIFactory1;
		case STREAMLINE_INTERNAL_PARAMETER_FUNC_CreateDXGIFactory2:
			return StreamlineContext::get().func_CreateDXGIFactory2;
	}
#endif
#endif
	return nullptr;
}
