/**************************************************************************/
/*  os_android.h                                                          */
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

#include "audio_driver_opensl.h"
#include "performance_hints_android.h"

#include "core/input/haptics.h"
#include "core/os/main_loop.h"
#include "core/os/mutex.h"
#include "drivers/unix/os_unix.h"

#include <atomic>

class GodotJavaWrapper;
class GodotIOJavaWrapper;

struct ANativeWindow;

class OS_Android : public OS_Unix {
private:
	Size2i display_size;

	bool use_apk_expansion;

#if defined(GLES3_ENABLED)
	const char *gl_extensions;
#endif

#if defined(VULKAN_ENABLED)
	ANativeWindow *native_window = nullptr;
#endif

	// The rate asked of the screen: again for a new surface and when what it follows changes.
	bool frame_rate_asked = false;
	int frame_rate_asked_max_fps = 0;
	bool frame_rate_asked_low_processor = false;
	bool frame_pacer_asks_frame_rate = false;
	void _update_preferred_frame_rate();

	PerformanceHintsAndroid performance_hints;
	bool performance_hints_wanted = false;

	mutable String data_dir_cache;
	mutable String cache_dir_cache;
	mutable String temp_dir_cache;
	mutable String remote_fs_dir;

	AudioDriverOpenSL audio_driver_android;
	// Output pause reasons: app focus (PiP keeps playing), audio focus loss, headphones pulled (AudioSession).
	bool audio_paused_by_app = false;
	bool audio_paused_by_focus_loss = false;
	bool audio_paused_by_route = false;
	void _update_audio_pause();

	// Haptics device info, read once from Java (core/input/haptics.h).
	mutable bool haptics_info_loaded = false;
	mutable Haptics::AndroidDeviceInfo haptics_info;
	const Haptics::AndroidDeviceInfo &_get_haptics_info() const;

	MainLoop *main_loop = nullptr;

	// The ADPF Thermal API (docs/ideas/mobile-thermal-scaling.md), loaded from libandroid.so when first asked for, so
	// the export's minimum SDK stays: the status from its listener (API 30), the headroom (API 31) polled at most once
	// a second, as the NDK reference asks, and cached.
	struct Thermal {
		bool loaded = false;
		void *library = nullptr;
		void *manager = nullptr;
		int (*get_current_status)(void *) = nullptr;
		float (*get_headroom)(void *, int) = nullptr;
		int (*register_listener)(void *, void (*)(void *, int), void *) = nullptr;
		int (*unregister_listener)(void *, void (*)(void *, int), void *) = nullptr;
		void (*release_manager)(void *) = nullptr;
		std::atomic<int> status{ -1 }; // AThermalStatus; -1 (ATHERMAL_STATUS_ERROR): unknown
		Mutex headroom_mutex;
		uint64_t headroom_msec = 0;
		float headroom = -1.0f;
	};
	mutable Thermal thermal;
	void _thermal_load() const;
	static void _thermal_status_changed(void *p_data, int p_status);

	struct FontInfo {
		String font_name;
		HashSet<String> lang;
		HashSet<String> script;
		int weight = 400;
		int stretch = 100;
		bool italic = false;
		int priority = 0;
		String filename;
	};

	mutable HashMap<String, String> font_aliases;
	mutable List<FontInfo> fonts;
	mutable HashSet<String> font_names;
	mutable bool font_config_loaded = false;

	GodotJavaWrapper *godot_java = nullptr;
	GodotIOJavaWrapper *godot_io_java = nullptr;

	void _load_system_font_config() const;
	String get_system_property(const char *key) const;

protected:
	virtual ThermalState _get_thermal_state() const override;
	virtual float _get_thermal_headroom(int p_forecast_seconds) const override;

public:
	static const char *ANDROID_EXEC_PATH;
	static const int DEFAULT_WINDOW_WIDTH = 800;
	static const int DEFAULT_WINDOW_HEIGHT = 600;

#ifdef TOOLS_ENABLED
	Error sign_apk(const String &p_input_path, const String &p_output_path, const String &p_keystore_path, const String &p_keystore_user, const String &p_keystore_password);
	Error verify_apk(const String &p_apk_path);
#endif

	virtual void initialize_core() override;
	virtual void initialize() override;

	virtual void initialize_joypads() override;

	virtual void set_main_loop(MainLoop *p_main_loop) override;
	virtual void delete_main_loop() override;

	virtual void finalize() override;

	static OS_Android *get_singleton();
	GodotJavaWrapper *get_godot_java();
	GodotIOJavaWrapper *get_godot_io_java();

	virtual bool request_permission(const String &p_name) override;
	virtual bool request_permissions() override;
	virtual Vector<String> get_granted_permissions() const override;

	virtual void alert(const String &p_alert, const String &p_title) override;

	virtual Error open_dynamic_library(const String &p_path, void *&p_library_handle, GDExtensionData *p_data = nullptr) override;

	virtual String get_name() const override;
	virtual String get_distribution_name() const override;
	virtual String get_version() const override;
	virtual String get_version_alias() const override;

	virtual MainLoop *get_main_loop() const override;

	void main_loop_begin();
	bool main_loop_iterate(bool *r_should_swap_buffers = nullptr);
	void main_loop_end();
	void main_loop_focusout();
	void main_loop_focusin();

	void set_display_size(const Size2i &p_size);
	Size2i get_display_size() const;

	void set_opengl_extensions(const char *p_gl_extensions);

	void set_native_window(ANativeWindow *p_native_window);
	ANativeWindow *get_native_window() const;

	// The frames a second worth drawing: the screen's fastest rate, under Engine.max_fps. 0 where the system should
	// choose (the editor, low processor mode).
	float get_preferred_frame_rate() const;
	// Swappy asks the system for the rate itself, and lowers it when the game can't hold it.
	void set_frame_pacer_asks_frame_rate(bool p_asks) {
		if (frame_pacer_asks_frame_rate != p_asks) {
			frame_pacer_asks_frame_rate = p_asks;
			frame_rate_asked = false;
		}
	}

	virtual void add_frame_delay(bool p_can_draw, bool p_wake_for_events) override;
	virtual bool wants_frame_gpu_time() const override { return performance_hints_wanted; }
	virtual void add_frame_gpu_time(uint64_t p_nsec) override { performance_hints.add_gpu_time(p_nsec); }
	virtual void add_frame_wait(uint64_t p_usec) override { performance_hints.add_wait(p_usec); }

	virtual Error shell_open(const String &p_uri) override;
	virtual Error shell_share_file(const String &p_path) override;

	virtual Vector<String> get_system_fonts() const override;
	virtual String get_system_font_path(const String &p_font_name, int p_weight = 400, int p_stretch = 100, bool p_italic = false) const override;
	virtual Vector<String> get_system_font_path_for_text(const String &p_font_name, const String &p_text, const String &p_locale = String(), const String &p_script = String(), int p_weight = 400, int p_stretch = 100, bool p_italic = false) const override;
	virtual String get_executable_path() const override;
	virtual String get_user_data_dir(const String &p_user_dir) const override;
	virtual String get_data_path() const override;
	virtual String get_cache_path() const override;
	virtual String get_temp_path() const override;
	virtual String get_resource_dir() const override;
	virtual String get_locale() const override;
	virtual String get_model_name() const override;

	virtual String get_unique_id() const override;

	virtual String get_system_dir(SystemDir p_dir, bool p_shared_storage = true) const override;

	virtual Error move_to_trash(const String &p_path) override;

	void vibrate_handheld(int p_duration_ms, float p_amplitude = -1.0) override;

	virtual uint32_t get_haptics_capabilities() const override;
	virtual bool haptics_is_primitive_supported(int p_primitive) const override;
	virtual bool haptics_is_low_power_mode() const override;
	virtual bool haptics_play_preset(int p_preset, float p_scale) override;
	virtual bool haptics_play_pattern(int p_id, const HapticPattern &p_pattern, float p_scale) override;
	virtual void haptics_stop(int p_id) override;
	virtual void haptics_stop_all() override;

	virtual bool audio_session_is_supported() const override { return true; }
	virtual void audio_session_set_category(int p_category, uint32_t p_options) override;
	virtual bool audio_session_is_other_audio_playing() const override;
	virtual int audio_session_get_output_route() const override;
	virtual void audio_session_set_output_paused(bool p_paused) override;
	void on_audio_session_interruption(bool p_began, bool p_should_resume);

	virtual String get_config_path() const override;

	virtual Error execute(const String &p_path, const List<String> &p_arguments, String *r_pipe = nullptr, int *r_exitcode = nullptr, bool read_stderr = false, Mutex *p_pipe_mutex = nullptr, bool p_open_console = false) override;
	virtual Error create_process(const String &p_path, const List<String> &p_arguments, ProcessID *r_child_id = nullptr, bool p_open_console = false) override;
	virtual Error create_instance(const List<String> &p_arguments, ProcessID *r_child_id = nullptr) override;
	virtual Error kill(const ProcessID &p_pid) override;
	virtual String get_system_ca_certificates() override;

	virtual Error setup_remote_filesystem(const String &p_server_host, int p_port, const String &p_password, String &r_project_path) override;

	virtual void benchmark_begin_measure(const String &p_context, const String &p_what) override;
	virtual void benchmark_end_measure(const String &p_context, const String &p_what) override;
	virtual void benchmark_dump() override;

	virtual void load_platform_gdextensions() const override;

	virtual bool _check_internal_feature_support(const String &p_feature) override;
	OS_Android(GodotJavaWrapper *p_godot_java, GodotIOJavaWrapper *p_godot_io_java, bool p_use_apk_expansion);
	~OS_Android();

private:
	// Location where we relocate external dynamic libraries to make them accessible.
	String get_dynamic_libraries_path() const;
	// Copy a dynamic library to the given location to make it accessible for loading.
	bool copy_dynamic_library(const String &p_library_path, const String &p_target_dir, String *r_copy_path = nullptr);

#ifdef TOOLS_ENABLED
	static void _on_main_screen_changed(const String &p_screen_name);
	static void _on_distraction_free_mode_changed(bool p_enable);
#endif
};
