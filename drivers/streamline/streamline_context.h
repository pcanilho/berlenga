/**************************************************************************/
/*  streamline_context.h                                                  */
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

#pragma once

#ifdef STREAMLINE_ENABLED
#include "core/math/vector2i.h"
#include "core/string/ustring.h"
#include "drivers/streamline/nvidia_driver_profile.h"
#include "drivers/streamline/streamline_data.h"
#include "drivers/streamline/streamline_headers.h"

class StreamlineContext {
public:
	// Interposer
	PFun_slInit *slInit = nullptr;
	PFun_slShutdown *slShutdown = nullptr;
	PFun_slIsFeatureSupported *slIsFeatureSupported = nullptr;
	PFun_slGetFeatureFunction *slGetFeatureFunction = nullptr;
	PFun_slGetFeatureVersion *slGetFeatureVersion = nullptr;
	// Versions of the user's Streamline plugin DLLs, read after device creation (0.0.0 when not loaded). The headers
	// may be newer than the DLLs: options added after a plugin's version are only set when the plugin knows them.
	sl::Version dlssg_plugin_version;
	String plugin_versions; // "dlss 2.14.16 (ngx 310.5.0), ..." for logs and Streamline.get_frame_generation_state.

	PFun_slGetNewFrameToken *slGetNewFrameToken = nullptr;
	PFun_slAllocateResources *slAllocateResources = nullptr;
	PFun_slFreeResources *slFreeResources = nullptr;
	PFun_slEvaluateFeature *slEvaluateFeature = nullptr;
	PFun_slSetTag *slSetTag = nullptr;
	PFun_slSetTagForFrame *slSetTagForFrame = nullptr;
	PFun_slSetConstants *slSetConstants = nullptr;
	PFun_slSetFeatureLoaded *slSetFeatureLoaded = nullptr;
	PFun_slSetD3DDevice *slSetD3DDevice = nullptr;

	// Reflex
	sl::ReflexOptions reflex_options;
	bool reflex_options_dirty = true;
	sl::ReflexMode reflex_requested_mode = sl::ReflexMode::eOff;
	bool reflex_required_by_dlssg = false;
	PFun_slReflexGetState *slReflexGetState = nullptr;
	PFun_slReflexSetOptions *slReflexSetOptions = nullptr;
	PFun_slReflexSleep *slReflexSleep = nullptr;

	// PCL
	sl::PCLOptions pcl_options;
	bool pcl_options_dirty = true;
	PFun_slPCLSetMarker *slPCLSetMarker = nullptr;
	PFun_slPCLSetOptions *slPCLSetOptions = nullptr;

	// DLSS Super Resolution
	PFun_slDLSSGetOptimalSettings *slDLSSGetOptimalSettings = nullptr;
	PFun_slDLSSGetState *slDLSSGetState = nullptr;
	PFun_slDLSSSetOptions *slDLSSSetOptions = nullptr;
	char dlss_default_preset = '?';
	char dlss_rr_default_preset = '?';

	// DLSS only accepts render sizes within the ranges its quality modes report, and those ranges
	// have gaps between them, so a size derived from an arbitrary resolution scale often matches no
	// mode at all and makes DLSS drop upscaling entirely. Rounds r_render_* down to the exact size
	// of the nearest mode that is not larger than requested, and returns true if it changed them.
	// Sizes a mode already accepts are left untouched. Queries the Super Resolution table, matching
	// DLSSEffect::create_context.
	bool dlss_clamp_render_size(int p_target_width, int p_target_height, int &r_render_width, int &r_render_height, bool p_path_traced);
	// The smallest render size the mode DLSSEffect::create_context picks for this render size accepts (Ray
	// Reconstruction's for a path traced view), for dynamic resolution; (0, 0) when none is known.
	Vector2i dlss_min_render_size(int p_target_width, int p_target_height, int p_render_width, int p_render_height, bool p_path_traced);

	// DLSS Ray Reconstruction (DLSS-D / DLSS-RR)
	PFun_slDLSSDGetOptimalSettings *slDLSSDGetOptimalSettings = nullptr;
	PFun_slDLSSDGetState *slDLSSDGetState = nullptr;
	PFun_slDLSSDSetOptions *slDLSSDSetOptions = nullptr;

	// DLSS Frame Generation
	PFun_slDLSSGGetState *slDLSSGGetState = nullptr;
	PFun_slDLSSGSetOptions *slDLSSGSetOptions = nullptr;

	// NIS
	PFun_slNISSetOptions *slNISSetOptions = nullptr;

	// D3D12
	void *func_D3D12GetInterface = nullptr;
	void *func_D3D12CreateDevice = nullptr;
	void *func_DXGIGetDebugInterface1 = nullptr;
	void *func_CreateDXGIFactory = nullptr;
	void *func_CreateDXGIFactory1 = nullptr;
	void *func_CreateDXGIFactory2 = nullptr;

	void load_functions(bool d3d12);
	void load_functions_post_init();
	static const char *result_to_string(sl::Result result);

	void reflex_set_options(const sl::ReflexOptions &opts);
	void reflex_request_mode(sl::ReflexMode p_mode);
	// DLSS-G renders magenta frames when Reflex is not running (DLSSGStatus::eFailReflexNotDetectedAtRuntime),
	// so Reflex is forced on for as long as frame generation is active.
	void reflex_set_required_by_dlssg(bool p_required);
	bool reflex_is_active() const { return reflex_options.mode != sl::ReflexMode::eOff; }
	// True once the active Reflex options have actually been submitted to Streamline, which
	// happens on the main thread. DLSS-G must not be enabled before that.
	bool reflex_is_running() const { return reflex_is_active() && !reflex_options_dirty; }
	void reflex_sleep(sl::FrameToken *frameToken);
	void reflex_get_state(sl::ReflexState &reflexState);
	void pcl_set_options(const sl::PCLOptions &opts);
	void pcl_marker(sl::FrameToken *frameToken, sl::PCLMarker marker);
	sl::FrameToken *get_new_frame_token();

	void dlssg_disable();

	static void initialize(bool d3d12);

	static StreamlineContext &get();

	sl::FrameToken *last_token = nullptr; // Main thread only.
	sl::FrameToken *render_token = nullptr; // Token of the draw being rendered; render thread only.
	bool is_game = false;

	// Super Resolution as the last DLSS context chose it: the output, the render size asked for and
	// the mode taken (eOff when none accepts that size, as under a driver override that pins it).
	Vector2i sr_target;
	Vector2i sr_render;
	sl::DLSSMode sr_mode = sl::DLSSMode::eOff;
	// Ray Reconstruction's mode for the same sizes: an override that pins Super Resolution leaves it free.
	sl::DLSSMode rr_mode = sl::DLSSMode::eOff;
	static const char *dlss_mode_name(sl::DLSSMode p_mode);

	sl::ViewportHandle dlssg_viewport;
	int dlssg_delay = 0;
	// Frames to generate per rendered frame (multiplier - 1); 0 = numFramesToGenerateMax. Set by
	// rendering/streamline/frame_generation or Streamline.set_parameter(STREAMLINE_PARAM_DLSSG_MULTIPLIER).
	uint32_t dlssg_frames_requested = 1;
	// Frames to generate that the active DLSS-G context was given (0 while off).
	uint32_t dlssg_frames_active = 0;
	// Tag HUD-less colour and UI colour + alpha (rendering/streamline/frame_generation_ui).
	bool dlssg_ui = true;
	// Whether the last frame tagged them, and if not, why (a short name; empty when tagged or not wanted).
	bool dlssg_ui_tagged = false;
	// Whether the active DLSS-G context was set up with user interface recomposition (Streamline 2.11+).
	bool dlssg_ui_recomposition = false;
	const char *dlssg_ui_skip = "";
	// Running totals from dlssg_report_status: frames DLSS-G presented, and rendered frames polled.
	uint64_t dlssg_presented_total = 0;
	uint64_t dlssg_polled_total = 0;
	bool dlssg_active() const { return (uint32_t)dlssg_viewport != UINT_MAX; }
	// Last reported DLSSGStatus bitmask, used to only log status changes.
	uint32_t dlssg_last_status = 0;
	void dlssg_report_status(const sl::ViewportHandle &p_viewport);

	// The executable's own profile in the NVIDIA driver (rendering/streamline/frame_generation_driver_profile): a
	// driver setting for all programs, Smooth Motion above all, otherwise keeps generated frames from showing.
	NvidiaDriverProfile::Report driver_profile;
	bool driver_profile_blocks = false; // What is in force after it can still do so.
	void apply_driver_profile(bool p_d3d12);
	static bool smooth_motion_loaded(); // The driver's Smooth Motion library is in this process.
	// Whether frame generation runs without its frames being shown, judged over windows of rendered frames.
	bool dlssg_frames_missing = false;
	bool dlssg_frames_missing_warned = false;
	uint32_t dlssg_window_presented = 0;
	uint32_t dlssg_window_rendered = 0;
	// Frame generation shows nothing while the window is behind another program's: counted apart, told once.
	static bool window_in_front(); // The foreground window is this process's.
	bool dlssg_in_front = true;
	bool dlssg_behind_told = false;
	uint32_t dlssg_behind_frames = 0;
	uint32_t dlssg_behind_presented = 0;
	void dlssg_check_frames_shown(uint32_t p_presented);
	// Tags for this frame's token: the deprecated slSetTag ties a tag to Streamline's own
	// frame count, which frame generation, reading the tags at present, may not match.
	sl::Result set_tags(const sl::ViewportHandle &p_viewport, const sl::ResourceTag *p_tags, uint32_t p_count, sl::CommandBuffer *p_cmd);

#if STREAMLINE_ENABLED_VULKAN
	StreamlineCapabilities enumerate_support_vulkan(void *vk_physical_device);
#endif
#if STREAMLINE_ENABLED_D3D12
	void init_device_d3d12(void *d3d_device);
	StreamlineCapabilities enumerate_support_d3d12(void *d3d_adapter_luid);
#endif

	StreamlineCapabilities streamline_capabilities;
};
#endif
