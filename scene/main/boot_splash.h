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
// draws the boot image the same way the one-shot boot blit did, and a progress hairline with a phase label under it.
// After the scene is in, it holds until the game releases it, or until pipelines and path tracing are ready.

#pragma once

#include "scene/main/canvas_layer.h"
#include "servers/rendering/rendering_server_enums.h"

class ImageTexture;
class Image;
class InputEvent;
class ShaderMaterial;
class SubViewport;
class OmniLight3D;

class BootSplash : public CanvasLayer {
	GDCLASS(BootSplash, CanvasLayer);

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

	Ref<ImageTexture> image_texture;
	Size2 image_size;
	Color bg_color;
	RSE::SplashStretchMode stretch_mode = RSE::SPLASH_STRETCH_MODE_DISABLED;
	bool use_filter = true;
	bool default_image = false;

	RID canvas_item;

	double shown = 0.0; // Fraction drawn, only moves forward.
	double target = 0.0;
	String phase;

	double game_progress = -1.0; // < 0: the game never reported.
	String game_text;
	bool released = false;
	bool fade_out = true;

	bool wait_until_ready = true;
	double ready_timeout = 120.0;
	int ready_frames = 30;
	int clear_frames = 0;
	double warm_time = 0.0;
	uint64_t compiles_base = 0;

	uint64_t start_usec = 0;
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
	static uint64_t _pipeline_compilations();

protected:
	void _notification(int p_what);
	virtual void input(const Ref<InputEvent> &p_event) override;

public:
	// Shares of the hairline per phase.
	static constexpr double LOAD_END = 0.55;
	static constexpr double GAME_END = 0.8;
	// The live mark: the sweep, then the crossfade into the still lockup (seconds from its first drawn frame).
	static constexpr double INTRO_SETTLE = 1.7;
	static constexpr double INTRO_LENGTH = 2.3;

	void setup(const Ref<Image> &p_image, const Color &p_bg_color, RSE::SplashStretchMode p_stretch_mode, bool p_use_filter, bool p_default_image, uint64_t p_minimum_display_msec);
	Error start_scene_load(const String &p_path);

	void release(bool p_fade = true);
	void set_game_progress(double p_fraction, const String &p_text);
	State get_state() const { return state; }

	BootSplash();
	~BootSplash();
};
