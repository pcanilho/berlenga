/**************************************************************************/
/*  boot_splash.cpp                                                       */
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

#include "boot_splash.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/input/input_event.h"
#include "core/io/resource_loader.h"
#include "core/os/os.h"
#include "scene/main/scene_tree.h"
#include "scene/main/viewport.h"
#include "scene/main/window.h"
#include "scene/resources/font.h"
#include "scene/resources/image_texture.h"
#include "scene/resources/packed_scene.h"
#include "scene/theme/theme_db.h"
#include "servers/display/display_server.h"
#include "servers/rendering/rendering_compile_counters.h"
#include "servers/rendering/rendering_server.h"
#include "servers/rendering/rendering_server_types.h"

#ifndef _3D_DISABLED
#include "scene/3d/camera_3d.h"
#include "scene/3d/light_3d.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/main/boot_splash_mark.inc"
#include "scene/resources/3d/primitive_meshes.h"
#include "scene/resources/environment.h"
#include "scene/resources/material.h"
#include "scene/resources/mesh.h"
#include "scene/resources/sky.h"
#endif

// The silver of the mark, so the line reads as part of the lockup.
static const Color LINE_FILL = Color(0.88, 0.88, 0.9);
static constexpr double FADE_SECONDS = 0.35;
static constexpr double LINE_DELAY = 0.6; // Seconds before the line shows.
static constexpr double SHADER_CAP = 0.98; // The shader segment stops short of the end until rendering is ready.
static constexpr double READY_SECONDS = 0.5; // Clear this long (and two frames) also counts as ready, for slow frames.
static constexpr float LINE_WIDTH = 440.0; // At scale 1: room for the longest step's name and the percentage.
static constexpr double SHEEN_PERIOD = 1.6; // Seconds for the sheen to cross the filled part.

// Where the mark sits on the default splash's 800 x 600 canvas: the centre and outer radius of its ring, in pixels.
static const Vector2 MARK_CENTER = Vector2(399.5, 254.5);
// The box that holds the mark and its lettering on the canvas, with room to spare.
static const Vector2 CONTENT_START = Vector2(280.0, 170.0);
static const Vector2 CONTENT_END = Vector2(520.0, 470.0);
static constexpr float MARK_RADIUS = 74.5;
static constexpr float MARK_MARGIN = 6.0; // Pixels round the ring inside the live view.
static constexpr float REFERENCE_HEIGHT = 1080.0; // The window's shorter side at which the splash draws at scale 1.
static constexpr float CAPTION_SIZE = 20.0; // Font size at scale 1.
static constexpr int INTRO_MAX_SIDE = 1024; // Pixels.
static constexpr float INTRO_FOV = 12.0; // Narrow, so the face is nearly flat on screen but its reflection still varies.

#ifndef _3D_DISABLED
// The studio look. The approved renders lit the silver with a gradient reflection card (bright above, dark below);
// here the card is the sky the metal reflects. A face toward the camera reflects directions behind the camera (+z)
// in a cone of about six degrees, and the realtime radiance blurs a sharp card edge across it into the renders'
// gradient: lit from the upper left, dark to the lower right. The sweep is a small light crossing in front of the
// mark, whose highlight runs over the face and catches the edges (a studio light sweep, the usual logo reveal).
static const char *INTRO_SKY_SHADER = R"(
shader_type sky;

void sky() {
	vec3 d = EYEDIR;
	COLOR = vec3(0.8 * step(0.0, dot(d.xy, vec2(-0.41, 0.91)) + 0.01));
}
)";

String BootSplash::get_intro_sky_code() {
	return INTRO_SKY_SHADER;
}
#endif

// The whole splash scales as one, by the window's shorter side as game interfaces do (Unreal's "Shortest Side" rule),
// so it covers the same share of a 1080p and a 4K screen. A phone packs as many pixels into a hand's width: there the
// display's own density sets a larger scale. Either way the canvas always fits the window.
// The page (misc/dist/html/full-size.html), BootSplashView.kt and the iOS launch screen repeat this rule.
float BootSplash::get_ui_scale(const Size2 &p_window_size) {
	if (p_window_size.x < 1 || p_window_size.y < 1) {
		return 1.0f;
	}
#ifdef ANDROID_ENABLED
	// Not screen_get_scale(): it is limited to what fits an 800 x 600 window, which differs between orientations.
	const float density = DisplayServer::get_singleton()->screen_get_dpi(DisplayServerEnums::SCREEN_OF_MAIN_WINDOW) / 160.0f;
#else
	const float density = DisplayServer::get_singleton()->screen_get_scale(DisplayServerEnums::SCREEN_OF_MAIN_WINDOW);
#endif
	const float wanted = MAX((float)MIN(p_window_size.x, p_window_size.y) / REFERENCE_HEIGHT, MAX(1.0f, density));
	return MIN(wanted, MIN((float)p_window_size.x / DEFAULT_IMAGE_WIDTH, (float)p_window_size.y / DEFAULT_IMAGE_HEIGHT));
}

Ref<Image> BootSplash::make_default_image(const Ref<Image> &p_source, const Size2 &p_window_size) {
	const float scale = get_ui_scale(p_window_size);
	const int width = MAX(1, (int)Math::round(DEFAULT_IMAGE_WIDTH * scale));
	const int height = MAX(1, (int)Math::round(DEFAULT_IMAGE_HEIGHT * scale));
	if (p_source->get_size() == Size2i(width, height)) {
		return p_source;
	}
	// Only the lockup is resized, a seventh of the canvas; the rest is transparent.
	const Vector2 to_source = Vector2(p_source->get_size()) / Vector2(DEFAULT_IMAGE_WIDTH, DEFAULT_IMAGE_HEIGHT);
	const Rect2i from = Rect2i((CONTENT_START * to_source).round(), ((CONTENT_END - CONTENT_START) * to_source).round());
	const Vector2i to_start = (CONTENT_START * scale).round();
	const Vector2i to_size = Vector2i((CONTENT_END * scale).round()) - to_start;
	Ref<Image> image = Image::create_empty(width, height, false, p_source->get_format());
	if (to_size.x > 0 && to_size.y > 0) {
		Ref<Image> content = p_source->get_region(from);
		content->resize(to_size.x, to_size.y, Image::INTERPOLATE_LANCZOS);
		image->blit_rect(content, Rect2i(Vector2i(), to_size), to_start);
	}
	return image;
}

void BootSplash::setup(const Ref<Image> &p_image, const Color &p_bg_color, RSE::SplashStretchMode p_stretch_mode, bool p_use_filter, bool p_default_image, uint64_t p_minimum_display_msec) {
	bg_color = p_bg_color;
	stretch_mode = p_stretch_mode;
	use_filter = p_use_filter;
	default_image = p_default_image;
	minimum_usec = p_minimum_display_msec * 1000;
	if (p_image.is_valid() && !p_image->is_empty()) {
		if (default_image) {
			default_source = p_image; // _update_viewport() makes the texture, once the window's size is known.
			image_texture.instantiate();
			image_size = Size2(DEFAULT_IMAGE_WIDTH, DEFAULT_IMAGE_HEIGHT);
		} else {
			image_texture = ImageTexture::create_from_image(p_image);
			image_size = p_image->get_size();
		}
	}
	wait_until_ready = GLOBAL_GET("application/boot_splash/wait_until_ready");
	for (const String &arg : OS::get_singleton()->get_cmdline_args()) {
		if (arg.begins_with("--boot-splash-from=")) {
			page_share = CLAMP(arg.get_slicec('=', 1).to_float(), 0.0, 0.99);
			carried_on = true;
			shown = page_share;
			target = page_share;
			phase_time = 1.0;
		}
	}
#ifndef _3D_DISABLED
	// Not with the Compatibility renderer: its sky radiance does not blur the reflection card into the approved
	// gradient (the silver renders dark), so the still mark shows from the start there.
	intro = default_image && image_texture.is_valid() && (bool)GLOBAL_GET("application/boot_splash/intro") &&
			OS::get_singleton()->get_current_rendering_method() != "gl_compatibility";
#endif
	ready_timeout = GLOBAL_GET("application/boot_splash/ready_timeout");
	ready_frames = MAX(1, (int)GLOBAL_GET("application/boot_splash/ready_frames"));
}

Error BootSplash::start_scene_load(const String &p_path) {
	scene_path = p_path;
	state = STATE_LOADING;
	_set_phase("Loading scene");
	// The Compatibility renderer compiles material shaders without stalling frames while the splash is up.
	rendering_defer_compiles.set();
	finished_base = RenderingServer::get_singleton()->get_rendering_info(RSE::RENDERING_INFO_PIPELINE_COMPILES_FINISHED);
	return ResourceLoader::load_threaded_request(p_path, "PackedScene");
}

void BootSplash::release(bool p_fade) {
	released = true;
	if (!p_fade) {
		fade_out = false;
		_intro_free();
	}
}

void BootSplash::set_game_progress(double p_fraction, const String &p_text) {
	game_progress = CLAMP(p_fraction, 0.0, 1.0);
	game_text = p_text;
}

void BootSplash::_intro_build() {
#ifndef _3D_DISABLED
	intro_viewport = memnew(SubViewport);
	_update_intro_size();
	intro_viewport->set_use_own_world_3d(true);
	intro_viewport->set_transparent_background(true);
	intro_viewport->set_msaa_3d(Viewport::MSAA_4X);
	intro_viewport->set_use_pathtracing(false);
	intro_viewport->set_update_mode(SubViewport::UPDATE_ALWAYS);
	add_child(intro_viewport, false, INTERNAL_MODE_FRONT);

	Ref<Shader> sky_shader;
	sky_shader.instantiate();
	sky_shader->set_code(INTRO_SKY_SHADER);
	intro_sky.instantiate();
	intro_sky->set_shader(sky_shader);
	Ref<Sky> sky;
	sky.instantiate();
	sky->set_material(intro_sky);
	sky->set_radiance_size(Sky::RADIANCE_SIZE_256); // The largest a realtime sky takes.
	sky->set_process_mode(Sky::PROCESS_MODE_REALTIME);
	Ref<Environment> env;
	env.instantiate();
	env->set_background(Environment::BG_SKY);
	env->set_sky(sky);
	env->set_ambient_source(Environment::AMBIENT_SOURCE_SKY);
	env->set_reflection_source(Environment::REFLECTION_SOURCE_SKY);
	env->set_tonemapper(Environment::TONE_MAPPER_LINEAR);

	// Frame the ring exactly where the still image has it: the face plane (z = 0) spans the view's half height.
	const float half = (MARK_RADIUS + MARK_MARGIN) / MARK_RADIUS;
	const float dist = half / Math::tan(Math::deg_to_rad(INTRO_FOV * 0.5f));
	Camera3D *camera = memnew(Camera3D);
	camera->set_perspective(INTRO_FOV, 0.05, dist + 10.0);
	camera->set_environment(env);
	camera->set_position(Vector3(0, 0, dist));
	intro_viewport->add_child(camera);
	camera->make_current();

	PackedVector3Array vertices;
	PackedVector3Array normals;
	vertices.resize(boot_splash_mark_vertex_count);
	normals.resize(boot_splash_mark_vertex_count);
	for (int i = 0; i < boot_splash_mark_vertex_count; i++) {
		const float *v = &boot_splash_mark_vertices[i * 6];
		vertices.set(i, Vector3(v[0], v[1], v[2]));
		normals.set(i, Vector3(v[3], v[4], v[5]));
	}
	PackedInt32Array indices;
	indices.resize(boot_splash_mark_index_count);
	for (int i = 0; i < boot_splash_mark_index_count; i++) {
		indices.set(i, boot_splash_mark_indices[i]);
	}
	Array arrays;
	arrays.resize(Mesh::ARRAY_MAX);
	arrays[Mesh::ARRAY_VERTEX] = vertices;
	arrays[Mesh::ARRAY_NORMAL] = normals;
	arrays[Mesh::ARRAY_INDEX] = indices;
	Ref<ArrayMesh> mark_mesh;
	mark_mesh.instantiate();
	mark_mesh->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays);

	// Silver: measured F0 in sRGB (Real-Time Rendering 4th ed., table 9.2), lightly polished.
	Ref<StandardMaterial3D> silver;
	silver.instantiate();
	silver->set_albedo(Color(0.98, 0.97, 0.95));
	silver->set_metallic(1.0);
	silver->set_roughness(0.08);
	MeshInstance3D *mark = memnew(MeshInstance3D);
	mark->set_mesh(mark_mesh);
	mark->set_material_override(silver);
	intro_viewport->add_child(mark);

	intro_light = memnew(OmniLight3D);
	intro_light->set_param(Light3D::PARAM_RANGE, 8.0);
	intro_light->set_param(Light3D::PARAM_ENERGY, 0.0);
	intro_viewport->add_child(intro_light);

	// The black plate inside the ring.
	Ref<CylinderMesh> plate_mesh;
	plate_mesh.instantiate();
	plate_mesh->set_top_radius(0.935);
	plate_mesh->set_bottom_radius(0.935);
	plate_mesh->set_height(0.01);
	plate_mesh->set_radial_segments(128);
	plate_mesh->set_rings(1);
	Ref<StandardMaterial3D> plate_material;
	plate_material.instantiate();
	plate_material->set_albedo(Color(0.0, 0.0, 0.0));
	plate_material->set_specular(0.05); // Black lacquer: the still image shows no reflection on it.
	plate_material->set_roughness(0.4);
	MeshInstance3D *plate = memnew(MeshInstance3D);
	plate->set_mesh(plate_mesh);
	plate->set_material_override(plate_material);
	plate->set_rotation_degrees(Vector3(90, 0, 0));
	plate->set_position(Vector3(0, 0, -0.04));
	intro_viewport->add_child(plate);

	intro_frames = 0;
	intro_time = 0.0;
#endif
}

void BootSplash::_update_intro_size() {
#ifndef _3D_DISABLED
	// Drawn at half size (2x supersampled), as far as the limit lets it.
	const int side = CLAMP((int)Math::ceil(2.0f * (MARK_RADIUS + MARK_MARGIN) * ui_scale) * 2, 16, INTRO_MAX_SIDE);
	if (intro_viewport->get_size() == Size2i(side, side)) {
		return;
	}
	intro_viewport->set_size(Size2i(side, side));
	if (intro_viewport->get_update_mode() != SubViewport::UPDATE_ALWAYS) {
		intro_viewport->set_update_mode(SubViewport::UPDATE_ONCE); // The kept frame went with the old size.
	}
#endif
}

void BootSplash::_intro_free() {
	if (intro_viewport) {
		intro_viewport->queue_free();
		intro_viewport = nullptr;
		intro_light = nullptr;
	}
	intro_sky.unref();
}

bool BootSplash::_intro_running() const {
	return intro_viewport != nullptr;
}

double BootSplash::_intro_alpha() const {
	if (!intro_viewport || intro_frames < 2) {
		return 0.0; // Not drawn yet: the still mark shows.
	}
	const double in = CLAMP(intro_time / 0.25, 0.0, 1.0);
	const double out = 1.0 - CLAMP((intro_time - INTRO_SETTLE) / (INTRO_LENGTH - INTRO_SETTLE), 0.0, 1.0);
	return MIN(in, out);
}

void BootSplash::input(const Ref<InputEvent> &p_event) {
	if (_intro_running() && p_event.is_valid() && p_event->is_pressed() && !p_event->is_echo()) {
		intro_skip = true;
		Node::get_viewport()->set_input_as_handled();
	}
}

void BootSplash::_scene_loaded() {
	Error err = OK;
	Ref<PackedScene> packed = ResourceLoader::load_threaded_get(scene_path, &err);
	Node *scene = packed.is_valid() ? packed->instantiate() : nullptr;
	if (!scene) {
		ERR_PRINT("Failed loading scene: " + scene_path + ".");
		get_tree()->quit(EXIT_FAILURE);
		state = STATE_FADING;
		return;
	}
	state = STATE_SCENE;
	target = MAX(target, _after_page(GAME_START));
	// Runs the scene's _ready(). Work done there blocks the main thread, and the line waits for it.
	get_tree()->add_current_scene(scene);
}

void BootSplash::_step(double p_delta) {
	const bool minimum_shown = OS::get_singleton()->get_ticks_usec() - start_usec >= minimum_usec;

	if (intro_viewport) {
		if (intro_frames < 2) {
			intro_frames++; // Wait for the view's first drawn frames before showing it.
		} else {
			// A long frame (a scene's _ready) must not skip the sweep.
			intro_time += MIN(p_delta, 1.0 / 20.0);
			if (intro_skip) {
				intro_time = MAX(intro_time, INTRO_SETTLE + (INTRO_LENGTH - INTRO_SETTLE) * 0.6);
			}
		}
#ifndef _3D_DISABLED
		if (intro_light) {
			// Lower left to upper right, eased; its highlight lands about midway between it and the camera's axis.
			const double u = CLAMP((intro_time - 0.2) / 1.4, 0.0, 1.0);
			const real_t along = Math::lerp(-1.7, 1.7, u * u * (3.0 - 2.0 * u));
			intro_light->set_position(Vector3(0.574 * along, 0.819 * along, 1.2));
			intro_light->set_param(Light3D::PARAM_ENERGY, 4.0 * Math::sin(Math::PI * u));
			if (u >= 1.0 && intro_viewport->get_update_mode() == SubViewport::UPDATE_ALWAYS) {
				// The sweep is over and nothing in the view moves (the sky reads no TIME): draw it once more with the
				// light out, then keep that frame for the crossfade instead of rendering a 3D frame every frame.
				intro_viewport->set_update_mode(SubViewport::UPDATE_ONCE);
			}
		}
#endif
		if (intro_time >= INTRO_LENGTH) {
			_intro_free();
		}
	}

	switch (state) {
		case STATE_LOADING: {
			float progress = 0.0;
			ResourceLoader::ThreadLoadStatus status = ResourceLoader::load_threaded_get_status(scene_path, &progress);
			if (status == ResourceLoader::THREAD_LOAD_IN_PROGRESS && !fixed_rate) {
				target = MAX(target, _after_page(GAME_START * progress));
			} else if (status == ResourceLoader::THREAD_LOAD_LOADED || status == ResourceLoader::THREAD_LOAD_IN_PROGRESS) {
				// Adding the scene runs its _ready(), which blocks the main thread: draw a frame naming the step first, so
				// a long start reads as "Starting scene", not as a stuck load. On the Web the page still covers it.
				// At a fixed rate _scene_loaded() also waits for the load.
				if (page_share > 0.0 || phase == "Starting scene") {
					_scene_loaded();
				} else {
					target = MAX(target, _after_page(GAME_START));
					_set_phase("Starting scene");
				}
			} else {
				ERR_PRINT("Failed loading scene: " + scene_path + ".");
				get_tree()->quit(EXIT_FAILURE);
				state = STATE_FADING;
			}
		} break;
		case STATE_SCENE: {
			if (released) {
				state = STATE_FADING;
			} else if (game_progress >= 0.0 && game_progress < 1.0) {
				target = MAX(target, _after_page(GAME_START + (1.0 - GAME_START) * game_progress));
				_set_phase(game_text.is_empty() ? String("Starting scene") : game_text);
			} else if (wait_until_ready) {
				state = STATE_WARMING;
				target = 1.0;
				warm_time = 0.0;
				clear_frames = 0;
				clear_time = 0.0;
			} else {
				state = STATE_FADING;
			}
		} break;
		case STATE_WARMING: {
			if (released) {
				state = STATE_FADING;
				break;
			}
			warm_time += p_delta;
			RenderingServer *rs = RenderingServer::get_singleton();
			BitField<RSE::RenderingNotReadyReason> reasons = rs->get_rendering_not_ready_reasons();
			// Animated scenes keep stale geometry set for as long as they move; it is not a warm-up.
			reasons.clear_flag(RSE::RENDERING_NOT_READY_RT_STALE_GEOMETRY);
			if (shown > 0.995) {
				// Name the step: compiles (raster, Compatibility, path tracing, a recorded precompile), then the path
				// tracer's first build of the scene.
				if (reasons.has_flag(RSE::RENDERING_NOT_READY_PIPELINE_COMPILATION) || reasons.has_flag(RSE::RENDERING_NOT_READY_RT_SHADER_COMPILATION) || reasons.has_flag(RSE::RENDERING_NOT_READY_PIPELINE_PRECOMPILE)) {
					_set_phase("Compiling shaders");
				} else if (reasons.has_flag(RSE::RENDERING_NOT_READY_RT_PENDING_SURFACES)) {
					_set_phase("Preparing path tracing");
				} else if (phase != "Compiling shaders" && phase != "Preparing path tracing") {
					_set_phase("Compiling shaders");
				}
			}
			// The path tracer's reasons flip before they settle, so one clear frame is not enough.
			if ((uint32_t)reasons == 0) {
				clear_frames++;
				clear_time += p_delta;
			} else {
				clear_frames = 0;
				clear_time = 0.0;
			}

			// Compiles since the splash started, finished against all queued: the share of the known work done.
			const uint64_t in_flight = rs->get_rendering_info(RSE::RENDERING_INFO_PIPELINE_COMPILES_IN_FLIGHT);
			const uint64_t finished = rs->get_rendering_info(RSE::RENDERING_INFO_PIPELINE_COMPILES_FINISHED) - finished_base;
			if (in_flight > 0 || (uint32_t)reasons != 0) {
				shaders_seen = shaders_seen || in_flight > 0;
				if (finished + in_flight > 0) {
					shader_target = MAX(shader_target, SHADER_CAP * (double)finished / (double)(finished + in_flight));
				}
			}
			const bool ready = clear_frames >= ready_frames || (clear_frames >= 2 && clear_time >= READY_SECONDS);
			if (ready || warm_time >= ready_timeout) {
				if (!ready) {
					print_verbose(vformat("Boot splash: released after %.0f s with rendering still not ready.", warm_time));
				}
				shader_target = 1.0;
				if (shown > 0.995 && shader_shown > 0.995 && minimum_shown && !_intro_running()) {
					state = STATE_FADING;
				}
			}
		} break;
		case STATE_FADING: {
			if (_intro_running() || (!minimum_shown && !released)) {
				break;
			}
			target = 1.0;
			shader_target = 1.0;
			fade = fade_out ? fade - p_delta / FADE_SECONDS : 0.0;
			if (fade <= 0.0) {
				fade = 0.0;
				set_process_internal(false);
				rendering_defer_compiles.clear();
				SceneTree *tree = get_tree();
				// Batch runners tell from this line whether a timed window overlapped the splash.
				print_line(vformat("BOOT_SPLASH finished frame %d after %.1f s", (int64_t)Engine::get_singleton()->get_frames_drawn(), (OS::get_singleton()->get_ticks_usec() - start_usec) / 1000000.0));
				tree->_boot_splash_finished(this);
				queue_free();
				return;
			}
		} break;
	}

	// Ease toward the targets; never move back. The shader segment fills after the loading one.
	// A long blocked frame (a scene's _ready, or the Web page's hand-over after the engine started) still eases over
	// a few frames instead of jumping, so the line carries on from where it was.
	const double ease = MIN(1.0, MIN(p_delta, 1.0 / 20.0) * 6.0);
	shown = MAX(shown, shown + (target - shown) * ease);
	if (shown > 0.995) {
		shader_shown = MAX(shader_shown, shader_shown + (shader_target - shader_shown) * ease);
	}
	phase_time += p_delta;
}

void BootSplash::_set_phase(const String &p_phase) {
	if (p_phase != phase) {
		phase = p_phase;
		phase_time = 0.0;
	}
}

void BootSplash::_update_viewport() {
	const Size2i size = DisplayServer::get_singleton()->window_get_size(DisplayServerEnums::MAIN_WINDOW_ID);
	if (size == splash_size || size.x < 1 || size.y < 1) {
		return;
	}
	splash_size = size;
	ui_scale = get_ui_scale(size);
	if (default_source.is_valid()) {
		image_texture->set_image(make_default_image(default_source, size));
	}
	if (intro_viewport) {
		_update_intro_size();
	}
	RenderingServer *rs = RenderingServer::get_singleton();
	rs->viewport_set_size(splash_viewport, size.x, size.y);
	rs->viewport_attach_to_screen(splash_viewport, Rect2(Vector2(), size), DisplayServerEnums::MAIN_WINDOW_ID);
}

// One segment of the line, in the current style of linear progress (Material 3, 2024): rounded ends, a gap between
// the filled part and the rest of the track, and a sheen running backwards over the filled part while it works,
// which makes the wait feel shorter (Harrison et al., "Faster Progress Bars", CHI 2010).
void BootSplash::_draw_segment(const Rect2 &p_rect, double p_fraction, float p_gap, float p_alpha, double p_time) {
	RenderingServer *rs = RenderingServer::get_singleton();
	const float h = p_rect.size.y;
	const float r = h * 0.5f;
	Color track = bg_color.lerp(Color(1, 1, 1), 0.16);
	track.a = p_alpha;
	Color fill = LINE_FILL;
	fill.a = p_alpha;

	auto pill = [&](float p_x0, float p_x1, const Color &p_color) {
		if (p_x1 - p_x0 < h) {
			p_x1 = p_x0 + MIN(h, p_rect.size.x);
		}
		rs->canvas_item_add_rect(canvas_item, Rect2(p_x0 + r, p_rect.position.y, p_x1 - p_x0 - h, h), p_color);
		rs->canvas_item_add_circle(canvas_item, Vector2(p_x0 + r, p_rect.position.y + r), r, p_color, true);
		rs->canvas_item_add_circle(canvas_item, Vector2(p_x1 - r, p_rect.position.y + r), r, p_color, true);
	};

	const float x0 = p_rect.position.x;
	const float x1 = p_rect.position.x + p_rect.size.x;
	const float fill_x = Math::round(x0 + p_rect.size.x * (float)CLAMP(p_fraction, 0.0, 1.0));
	if (p_fraction >= 0.999) {
		pill(x0, x1, fill);
		return;
	}
	if (fill_x - x0 >= 1.0f) {
		pill(x0, fill_x, fill);
		// The sheen: a soft band of light crossing the filled part from its front back to its start.
		const float w = fill_x - x0;
		const float band = MIN(w, h * 24.0f);
		const float u = 1.0f - (float)Math::fmod(p_time / SHEEN_PERIOD, 1.0);
		const float cx = x0 - band + (w + band * 2.0f) * u;
		Color hi = Color(1, 1, 1, 0.55f * p_alpha);
		Color lo = Color(1, 1, 1, 0.0f);
		const float a = MAX(x0 + r, cx - band), b = MIN(fill_x - r, cx), c = MIN(fill_x - r, cx + band);
		const float y0 = p_rect.position.y, y1 = p_rect.position.y + h;
		auto quad = [&](float p_l, float p_r, const Color &p_cl, const Color &p_cr) {
			if (p_r - p_l < 0.5f) {
				return;
			}
			Vector<Point2> points = { Point2(p_l, y0), Point2(p_r, y0), Point2(p_r, y1), Point2(p_l, y1) };
			Vector<Color> colors = { p_cl, p_cr, p_cr, p_cl };
			rs->canvas_item_add_polygon(canvas_item, points, colors);
		};
		const float span = MAX(band, 1.0f);
		quad(a, b, lo.lerp(hi, CLAMP(1.0f - (cx - a) / span, 0.0f, 1.0f)), lo.lerp(hi, CLAMP(1.0f - (cx - b) / span, 0.0f, 1.0f)));
		quad(MAX(b, x0 + r), c, lo.lerp(hi, CLAMP(1.0f - (MAX(b, x0 + r) - cx) / span, 0.0f, 1.0f)), lo.lerp(hi, CLAMP(1.0f - (c - cx) / span, 0.0f, 1.0f)));
	}
	const float rest_x = fill_x - x0 >= 1.0f ? fill_x + p_gap : x0;
	if (x1 - rest_x >= h) {
		pill(rest_x, x1, track);
	}
}

void BootSplash::_redraw() {
	RenderingServer *rs = RenderingServer::get_singleton();
	rs->canvas_item_clear(canvas_item);
	_update_viewport();
	const Size2 size = splash_size;
	if (size.x < 1 || size.y < 1) {
		return;
	}

	const float alpha = fade;
	Color bg = bg_color;
	bg.a *= alpha;
	rs->canvas_item_add_rect(canvas_item, Rect2(Point2(), size), bg);

	Rect2 image_rect;
	if (image_texture.is_valid()) {
		// The default splash's texture already has the size it is drawn at.
		image_rect = RenderingServerTypes::get_splash_stretched_screen_rect(default_image ? image_texture->get_size() : image_size, size, stretch_mode);
		rs->canvas_item_add_texture_rect(canvas_item, image_rect, image_texture->get_rid(), false, Color(1, 1, 1, alpha));
	}

	const double intro_alpha = _intro_alpha() * alpha;
	if (intro_alpha > 0.0 && image_rect.size.y > 0) {
		const Vector2 k = image_rect.size / image_size;
		const Vector2 center = image_rect.position + MARK_CENTER * k;
		const float r = (MARK_RADIUS + MARK_MARGIN) * k.y;
		Color cover = bg_color;
		cover.a = intro_alpha;
		rs->canvas_item_add_circle(canvas_item, center, (MARK_RADIUS + 1.5f) * k.y, cover);
		rs->canvas_item_add_texture_rect(canvas_item, Rect2(center - Vector2(r, r), Vector2(r, r) * 2.0f), intro_viewport->get_texture()->get_rid(), false, Color(1, 1, 1, intro_alpha));
	}

	const float scale = ui_scale;
	const float line_w = Math::round(LINE_WIDTH * scale);
	const float line_h = MAX(2.0f, Math::round(3.0f * scale));
	float line_y;
	if (default_image && image_rect.size.y > 0) {
		// Under the lockup of the default splash (its lettering ends at 77% of the image).
		line_y = image_rect.position.y + image_rect.size.y * 0.86f;
	} else {
		line_y = size.y * 0.88f;
	}
	line_y = Math::round(line_y);
	const float line_x = Math::round((size.x - line_w) * 0.5f);

	// No line for short waits: a progress indicator under a second reads as a flicker (Nielsen, "Response Times:
	// The 3 Important Limits"). It fades in after LINE_DELAY.
	const double elapsed = (OS::get_singleton()->get_ticks_usec() - start_usec) / 1000000.0;
	const float line_alpha = carried_on ? alpha : alpha * (float)CLAMP((elapsed - LINE_DELAY) / 0.3, 0.0, 1.0);
	if (line_alpha <= 0.0f) {
		return;
	}

	Ref<Font> font = ThemeDB::get_singleton()->get_fallback_font();
	const int font_size = (int)MAX(1.0f, Math::round(CAPTION_SIZE * scale));
	const float tracking = 0.14f * font_size;
	Color text = bg_color.lerp(Color(1, 1, 1), 0.6);
	text.a = line_alpha * (float)CLAMP(phase_time / 0.25, 0.0, 1.0);

	if (default_image && image_rect.size.y > 0) {
		// The default mark is a lighthouse in a ring: the progress runs round a second, thin ring outside it, from the
		// top clockwise, and its head is a lamp whose glow breathes while work goes on (the beam turning). Loading
		// takes the first half of the turn, shader and pipeline compiles the second.
		const Vector2 k = image_rect.size / image_size;
		const Vector2 center = (image_rect.position + MARK_CENTER * k).round() + Vector2(0.5, 0.5);
		const float radius = (MARK_RADIUS + 13.5f) * k.y;
		const float width = MAX(1.5f, 2.0f * scale);
		const double fraction = CLAMP(0.5 * shown + 0.5 * shader_shown, 0.0, 1.0);
		const int steps = 128;
		Color track = bg_color.lerp(Color(1, 1, 1), 0.16);
		track.a = line_alpha;
		Vector<Point2> circle;
		for (int i = 0; i <= steps; i++) {
			const float a = Math::TAU * i / steps;
			circle.push_back(center + Vector2(Math::cos(a), Math::sin(a)) * radius);
		}
		rs->canvas_item_add_polyline(canvas_item, circle, { track }, width, true);
		const float end = -Math::PI * 0.5f + Math::TAU * (float)fraction;
		if (fraction > 0.002) {
			Vector<Point2> arc;
			const int n = MAX(2, (int)Math::ceil(steps * fraction));
			for (int i = 0; i <= n; i++) {
				const float a = -Math::PI * 0.5f + Math::TAU * (float)fraction * i / n;
				arc.push_back(center + Vector2(Math::cos(a), Math::sin(a)) * radius);
			}
			Color fill = LINE_FILL;
			fill.a = line_alpha;
			rs->canvas_item_add_polyline(canvas_item, arc, { fill }, width, true);
		}
		if (fraction < 0.999) {
			const Vector2 head = center + Vector2(Math::cos(end), Math::sin(end)) * radius;
			const float breath = 0.75f + 0.25f * Math::sin((float)elapsed * Math::TAU / (float)SHEEN_PERIOD);
			for (int i = 0; i < 4; i++) {
				// A soft glow from stacked discs, widest and faintest first.
				const float gr = (11.0f - i * 2.5f) * scale;
				rs->canvas_item_add_circle(canvas_item, head, gr, Color(1, 1, 1, 0.09f * breath * line_alpha), true);
			}
			rs->canvas_item_add_circle(canvas_item, head, 2.2f * scale, Color(1, 1, 1, line_alpha), true);
		}

		// The caption, centred under the lockup: the phase in spaced capitals and the share of the whole turn.
		if (font.is_valid() && !phase.is_empty()) {
			const String label = phase.to_upper();
			const String percent = itos((int)Math::floor(fraction * 100.0)) + "%";
			const float gap = Math::round(18.0f * scale);
			float label_w = 0.0f;
			for (int i = 0; i < label.length(); i++) {
				label_w += font->get_char_size(label[i], font_size).x + (i + 1 < label.length() ? tracking : 0.0f);
			}
			const float percent_w = font->get_string_size(percent, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size).x;
			float x = Math::round((size.x - label_w - gap - percent_w) * 0.5f);
			const float baseline = line_y + font->get_ascent(font_size);
			for (int i = 0; i < label.length(); i++) {
				x += font->draw_char(canvas_item, Point2(x, baseline), label[i], font_size, text) + tracking;
			}
			Color num = text;
			num.a = line_alpha;
			font->draw_string(canvas_item, Point2(x - tracking + gap, baseline), percent, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size, num);
		}
		return;
	}

	// Two segments, loading then shaders, split by the same gap that parts the filled part from the track.
	const float gap = Math::round(4.0f * scale);
	const float seg_w = Math::round((line_w - gap) * 0.5f);
	_draw_segment(Rect2(line_x, line_y, seg_w, line_h), shown, gap, line_alpha, elapsed);
	_draw_segment(Rect2(line_x + line_w - seg_w, line_y, seg_w, line_h), shader_shown, gap, line_alpha, elapsed);

	// The caption: what is happening on the left, in spaced capitals, and how far along on the right.
	if (font.is_null() || phase.is_empty()) {
		return;
	}
	const float baseline = line_y + line_h + Math::round(10.0f * scale) + font->get_ascent(font_size);
	const String label = phase.to_upper();
	float x = line_x;
	for (int i = 0; i < label.length(); i++) {
		x += font->draw_char(canvas_item, Point2(x, baseline), label[i], font_size, text) + tracking;
	}

	// Percent only for work it can measure: the load, and shader compiles once one was queued.
	const bool in_shaders = shown > 0.995 && state != STATE_LOADING && state != STATE_SCENE;
	if (!in_shaders || shaders_seen) {
		const double fraction = in_shaders ? shader_shown : shown;
		const String percent = itos((int)Math::floor(CLAMP(fraction, 0.0, 1.0) * 100.0)) + "%";
		Color num = bg_color.lerp(Color(1, 1, 1), 0.6);
		num.a = line_alpha;
		const float w = font->get_string_size(percent, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size).x;
		font->draw_string(canvas_item, Point2(line_x + line_w - w, baseline), percent, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size, num);
	}
}

void BootSplash::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			RenderingServer *rs = RenderingServer::get_singleton();
			// A viewport of its own, drawn after the root viewport and composited over it on the window.
			splash_canvas = rs->canvas_create();
			splash_viewport = rs->viewport_create();
			rs->viewport_set_disable_3d(splash_viewport, true);
			rs->viewport_set_transparent_background(splash_viewport, true);
			rs->viewport_attach_canvas(splash_viewport, splash_canvas);
			rs->viewport_set_update_mode(splash_viewport, RSE::VIEWPORT_UPDATE_ALWAYS);
			rs->viewport_set_active(splash_viewport, true);
			splash_size = Size2i();
			canvas_item = rs->canvas_item_create();
			rs->canvas_item_set_parent(canvas_item, splash_canvas);
			if (image_texture.is_valid()) {
				rs->canvas_item_set_default_texture_filter(canvas_item, use_filter ? RSE::CANVAS_ITEM_TEXTURE_FILTER_LINEAR : RSE::CANVAS_ITEM_TEXTURE_FILTER_NEAREST);
			}
			start_usec = OS::get_singleton()->get_ticks_usec();
			set_process_internal(true);
			_update_viewport();
			if (intro) {
				_intro_build();
				set_process_input(true);
			}
			_redraw();
		} break;
		case NOTIFICATION_EXIT_TREE: {
			rendering_defer_compiles.clear();
			_intro_free();
			_free_rids();
		} break;
		case NOTIFICATION_INTERNAL_PROCESS: {
			// Wall-clock time, not the process delta: a scene may set Engine.time_scale to 0 (benches freeze time), and
			// the splash, its intro and its fade must still run out.
			const uint64_t now = OS::get_singleton()->get_ticks_usec();
			const double delta = last_step_usec ? (now - last_step_usec) / 1000000.0 : 0.0;
			last_step_usec = now;
			_step(delta);
			if (is_inside_tree()) {
				_redraw();
			}
		} break;
	}
}

void BootSplash::_free_rids() {
	RenderingServer *rs = RenderingServer::get_singleton();
	if (canvas_item.is_valid()) {
		rs->free_rid(canvas_item);
		canvas_item = RID();
	}
	if (splash_viewport.is_valid()) {
		rs->viewport_set_active(splash_viewport, false);
		rs->free_rid(splash_viewport);
		splash_viewport = RID();
	}
	if (splash_canvas.is_valid()) {
		rs->free_rid(splash_canvas);
		splash_canvas = RID();
	}
}

BootSplash::BootSplash() {
	set_process_mode(PROCESS_MODE_ALWAYS);
}

BootSplash::~BootSplash() {
	_free_rids();
}
