/**************************************************************************/
/*  boot_splash.h                                                         */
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

// The boot splash drawn every frame until the game takes over (docs/ideas/boot-splash-progress.md). Main::start()
// adds it to the root window when application/boot_splash/show_progress is on. It loads the main scene on a thread,
// draws the boot image the same way the one-shot boot blit did, and a progress line with a phase label under it.
// After the scene is in, it holds until the game releases it, or until pipelines and path tracing are ready.
//
// It draws into a viewport of its own that composites onto the window after the root viewport: the root viewport's
// texture (screenshots, stills, Movie Maker) never holds it.

#pragma once

#include "scene/main/node.h"
#include "servers/rendering/rendering_server_enums.h"

class ImageTexture;
class Image;
class InputEvent;
class ShaderMaterial;
class SubViewport;
class OmniLight3D;

class BootSplash : public Node {
	GDCLASS(BootSplash, Node);

public:
	enum State {
		STATE_LOADING, // Main scene loading on a thread.
		STATE_SCENE, // Scene added; the game may report its own progress.
		STATE_WARMING, // Waiting for pipelines and path tracing to be ready.
		STATE_FADING,
	};

private:
	State state = STATE_LOADING;
	String scene_path;

	Ref<Image> default_source; // The default splash at its full size, resized to the pixels it covers in the window.
	Ref<ImageTexture> image_texture;
	Size2 image_size; // The default splash: DEFAULT_IMAGE_SIZE, whatever its file holds.
	Color bg_color;
	RSE::SplashStretchMode stretch_mode = RSE::SPLASH_STRETCH_MODE_DISABLED;
	bool use_filter = true;
	bool default_image = false;

	RID splash_viewport;
	RID splash_canvas;
	Size2i splash_size;
	float ui_scale = 1.0f; // get_ui_scale() of splash_size.
	RID canvas_item;

	// Each segment's fraction drawn (only moves forward) and the fraction it eases toward.
	double shown = 0.0;
	double target = 0.0;
	double shader_shown = 0.0;
	double shader_target = 0.0;
	String phase;

	double game_progress = -1.0; // < 0: the game never reported.
	String game_text;
	bool released = false;
	bool fade_out = true;

	bool wait_until_ready = true;
	double ready_timeout = 120.0;
	int ready_frames = 30;
	int clear_frames = 0;
	double clear_time = 0.0;
	double warm_time = 0.0;
	uint64_t finished_base = 0;
	bool shaders_seen = false; // A compile was queued during the warm-up.
	double phase_time = 0.0; // Since the label last changed, for its fade-in.
	// Share of the loading segment already shown by the page before the engine ran (the Web export's HTML splash,
	// passed as --boot-splash-from=<fraction>). The splash then carries on from there, with no fade-in.
	double page_share = 0.0;
	// Something drew this splash before the engine ran (the Web page, or Android's native splash view with
	// --boot-splash-from=0), so the line is already showing and must not fade in again.
	bool carried_on = false;
	double _after_page(double p_fraction) const { return page_share + (1.0 - page_share) * p_fraction; }

	// --fixed-fps: the frame that adds the scene waits for its load, so every launch draws as many frames before the
	// scene's first one, and TIME, physics and the frame count stand alike there however fast it loaded.
	bool fixed_rate = false;

	uint64_t start_usec = 0;
	uint64_t last_step_usec = 0;
	uint64_t minimum_usec = 0;
	double fade = 1.0;

	// The live mark (default splash only): the silver mark drawn by the engine, a studio light sweep across its
	// reflection, then a crossfade into the still lockup.
	bool intro = false;
	bool intro_skip = false;
	double intro_time = 0.0;
	int intro_frames = 0;
	SubViewport *intro_viewport = nullptr;
	OmniLight3D *intro_light = nullptr;
	Ref<ShaderMaterial> intro_sky;
	void _intro_build();
	void _intro_free();
	bool _intro_running() const;
	double _intro_alpha() const;

	void _scene_loaded();
	void _step(double p_delta);
	void _redraw();
	void _set_phase(const String &p_phase);
	void _draw_segment(const Rect2 &p_rect, double p_fraction, float p_gap, float p_alpha, double p_time);
	void _update_viewport();
	void _update_intro_size();
	void _free_rids();

protected:
	void _notification(int p_what);
	virtual void input(const Ref<InputEvent> &p_event) override;

public:
#ifndef _3D_DISABLED
	static String get_intro_sky_code(); // For the shader baker: no resource of the project holds it.
#endif

	// The line has two segments: loading (the scene, then the game's own progress) and shaders.
	static constexpr double GAME_START = 0.7; // Share of the loading segment for the scene load.
	// The live mark: the sweep, then the crossfade into the still lockup (seconds from its first drawn frame).
	static constexpr double INTRO_SETTLE = 1.7;
	static constexpr double INTRO_LENGTH = 2.3;

	// The default splash is laid out on a canvas of this size (main/splash.png holds it at a multiple, to stay sharp).
	static constexpr float DEFAULT_IMAGE_WIDTH = 800.0f;
	static constexpr float DEFAULT_IMAGE_HEIGHT = 600.0f;
	// Window pixels per canvas pixel, for the default splash, its ring, the progress line and the captions.
	static float get_ui_scale(const Size2 &p_window_size);
	// The default splash in the size it is drawn at in a window, unscaled when p_window_size is empty.
	static Ref<Image> make_default_image(const Ref<Image> &p_source, const Size2 &p_window_size);

	void setup(const Ref<Image> &p_image, const Color &p_bg_color, RSE::SplashStretchMode p_stretch_mode, bool p_use_filter, bool p_default_image, uint64_t p_minimum_display_msec);
	void set_fixed_rate(bool p_fixed) { fixed_rate = p_fixed; } // Before start_scene_load().
	Error start_scene_load(const String &p_path);

	void release(bool p_fade = true);
	void set_game_progress(double p_fraction, const String &p_text);
	State get_state() const { return state; }

	BootSplash();
	~BootSplash();
};
