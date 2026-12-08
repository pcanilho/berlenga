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

// Steel accent of the default editor theme, so the line reads as the engine's.
static const Color HAIRLINE_FILL = Color(0.56, 0.71, 0.85);
static constexpr double FADE_SECONDS = 0.35;
static constexpr double LINE_DELAY = 0.6; // Seconds before the line shows.
static constexpr double WARM_CAP = 0.97; // The line stops short of the end until the scene is ready.
static constexpr double COMPILES_SCALE = 48.0; // Compiles that bring the warm-up share most of the way.

// Where the mark sits in main/splash.png (800 x 600): the centre and outer radius of its ring, in pixels.
static const Vector2 MARK_CENTER = Vector2(399.5, 254.5);
static constexpr float MARK_RADIUS = 74.5;
static constexpr float MARK_MARGIN = 6.0; // Pixels round the ring inside the live view.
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
#endif

void BootSplash::setup(const Ref<Image> &p_image, const Color &p_bg_color, RSE::SplashStretchMode p_stretch_mode, bool p_use_filter, bool p_default_image, uint64_t p_minimum_display_msec) {
	bg_color = p_bg_color;
	stretch_mode = p_stretch_mode;
	use_filter = p_use_filter;
	default_image = p_default_image;
	minimum_usec = p_minimum_display_msec * 1000;
	if (p_image.is_valid() && !p_image->is_empty()) {
		image_texture = ImageTexture::create_from_image(p_image);
		image_size = p_image->get_size();
	}
	wait_until_ready = GLOBAL_GET("application/boot_splash/wait_until_ready");
#ifndef _3D_DISABLED
	intro = default_image && image_texture.is_valid() && (bool)GLOBAL_GET("application/boot_splash/intro");
#endif
	ready_timeout = GLOBAL_GET("application/boot_splash/ready_timeout");
	ready_frames = MAX(1, (int)GLOBAL_GET("application/boot_splash/ready_frames"));
}

Error BootSplash::start_scene_load(const String &p_path) {
	scene_path = p_path;
	state = STATE_LOADING;
	phase = "Loading";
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

uint64_t BootSplash::_pipeline_compilations() {
	RenderingServer *rs = RenderingServer::get_singleton();
	return rs->get_rendering_info(RSE::RENDERING_INFO_PIPELINE_COMPILATIONS_CANVAS) +
			rs->get_rendering_info(RSE::RENDERING_INFO_PIPELINE_COMPILATIONS_MESH) +
			rs->get_rendering_info(RSE::RENDERING_INFO_PIPELINE_COMPILATIONS_SURFACE) +
			rs->get_rendering_info(RSE::RENDERING_INFO_PIPELINE_COMPILATIONS_DRAW) +
			rs->get_rendering_info(RSE::RENDERING_INFO_PIPELINE_COMPILATIONS_SPECIALIZATION);
}

void BootSplash::_intro_build() {
#ifndef _3D_DISABLED
	const int side = (int)Math::ceil(2.0f * (MARK_RADIUS + MARK_MARGIN)) * 2; // Drawn at half size: 2x supersampled.

	intro_viewport = memnew(SubViewport);
	intro_viewport->set_size(Size2i(side, side));
	intro_viewport->set_use_own_world_3d(true);
	intro_viewport->set_transparent_background(true);
	intro_viewport->set_msaa_3d(Viewport::MSAA_4X);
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
	target = MAX(target, LOAD_END);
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
			if (status == ResourceLoader::THREAD_LOAD_IN_PROGRESS) {
				target = MAX(target, LOAD_END * progress);
			} else if (status == ResourceLoader::THREAD_LOAD_LOADED) {
				_scene_loaded();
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
				target = MAX(target, LOAD_END + (GAME_END - LOAD_END) * game_progress);
				phase = game_text.is_empty() ? String("Loading") : game_text;
			} else if (wait_until_ready) {
				state = STATE_WARMING;
				target = MAX(target, GAME_END);
				compiles_base = _pipeline_compilations();
				warm_time = 0.0;
				clear_frames = 0;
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
			BitField<RSE::RenderingNotReadyReason> reasons = RenderingServer::get_singleton()->get_rendering_not_ready_reasons();
			// Animated scenes keep stale geometry set for as long as they move; it is not a warm-up.
			reasons.clear_flag(RSE::RENDERING_NOT_READY_RT_STALE_GEOMETRY);
			if (reasons.has_flag(RSE::RENDERING_NOT_READY_RT_SHADER_COMPILATION) || reasons.has_flag(RSE::RENDERING_NOT_READY_RT_PENDING_SURFACES)) {
				phase = "Preparing path tracing";
			} else if (reasons.has_flag(RSE::RENDERING_NOT_READY_PIPELINE_COMPILATION)) {
				phase = "Compiling pipelines";
			}
			// The path tracer's reasons flip before they settle, so one clear frame is not enough.
			clear_frames = (uint32_t)reasons == 0 ? clear_frames + 1 : 0;

			const double compiles = (double)(_pipeline_compilations() - compiles_base);
			target = MAX(target, GAME_END + (WARM_CAP - GAME_END) * (1.0 - Math::exp(-compiles / COMPILES_SCALE)));
			if (clear_frames >= ready_frames || warm_time >= ready_timeout) {
				if (warm_time >= ready_timeout && clear_frames < ready_frames) {
					print_verbose(vformat("Boot splash: released after %.0f s with rendering still not ready.", warm_time));
				}
				target = 1.0;
				if (shown > 0.995 && minimum_shown && !_intro_running()) {
					state = STATE_FADING;
				}
			}
		} break;
		case STATE_FADING: {
			if (_intro_running() || (!minimum_shown && !released)) {
				break;
			}
			target = 1.0;
			fade = fade_out ? fade - p_delta / FADE_SECONDS : 0.0;
			if (fade <= 0.0) {
				fade = 0.0;
				set_process_internal(false);
				SceneTree *tree = get_tree();
				tree->_boot_splash_finished(this);
				queue_free();
				return;
			}
		} break;
	}

	// Ease toward the target; never move back.
	shown = MAX(shown, shown + (target - shown) * MIN(1.0, p_delta * 6.0));
}

void BootSplash::_redraw() {
	RenderingServer *rs = RenderingServer::get_singleton();
	rs->canvas_item_clear(canvas_item);

	Viewport *vp = Node::get_viewport();
	if (!vp) {
		return;
	}
	// Draw in render pixels, the space of the boot blit.
	const Transform2D final_xform = vp->get_final_transform();
	set_transform(final_xform.affine_inverse());
	const Size2 size = final_xform.basis_xform(vp->get_visible_rect().size).abs();
	if (size.x < 1 || size.y < 1) {
		return;
	}

	const float alpha = fade;
	Color bg = bg_color;
	bg.a *= alpha;
	rs->canvas_item_add_rect(canvas_item, Rect2(Point2(), size), bg);

	Rect2 image_rect;
	if (image_texture.is_valid()) {
		image_rect = RenderingServerTypes::get_splash_stretched_screen_rect(image_size, size, stretch_mode);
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

	const float scale = MAX(1.0f, Math::round(size.y / 1080.0f * 2.0f) * 0.5f);
	const float line_w = Math::round(CLAMP(size.x * 0.16f, 160.0f * scale, 320.0f * scale));
	const float line_h = MAX(1.0f, Math::round(scale));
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
	const float line_alpha = alpha * (float)CLAMP((elapsed - LINE_DELAY) / 0.3, 0.0, 1.0);
	if (line_alpha <= 0.0f) {
		return;
	}

	Color track = bg_color.lerp(Color(1, 1, 1), 0.14);
	track.a = line_alpha;
	rs->canvas_item_add_rect(canvas_item, Rect2(line_x, line_y, line_w, line_h), track);
	const float fill_w = Math::round(line_w * (float)CLAMP(shown, 0.0, 1.0));
	if (fill_w > 0) {
		Color fill = HAIRLINE_FILL;
		fill.a = line_alpha;
		rs->canvas_item_add_rect(canvas_item, Rect2(line_x, line_y, fill_w, line_h), fill);
		// A soft tip, so the front of the line reads as moving.
		Color glow = HAIRLINE_FILL;
		glow.a = 0.35 * line_alpha;
		rs->canvas_item_add_rect(canvas_item, Rect2(line_x + fill_w - 6.0f * scale, line_y - line_h, 6.0f * scale, line_h * 3.0f), glow);
	}

	Ref<Font> font = ThemeDB::get_singleton()->get_fallback_font();
	if (font.is_valid() && !phase.is_empty()) {
		const int font_size = (int)Math::round(13.0f * scale);
		Color text = bg_color.lerp(Color(1, 1, 1), 0.55);
		text.a = line_alpha;
		const float ascent = font->get_ascent(font_size);
		font->draw_string(canvas_item, Point2(line_x, line_y + line_h + 8.0f * scale + ascent), phase, HORIZONTAL_ALIGNMENT_CENTER, line_w, font_size, text);
	}
}

void BootSplash::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			canvas_item = RenderingServer::get_singleton()->canvas_item_create();
			RenderingServer::get_singleton()->canvas_item_set_parent(canvas_item, get_canvas());
			if (image_texture.is_valid()) {
				RenderingServer::get_singleton()->canvas_item_set_default_texture_filter(canvas_item, use_filter ? RSE::CANVAS_ITEM_TEXTURE_FILTER_LINEAR : RSE::CANVAS_ITEM_TEXTURE_FILTER_NEAREST);
			}
			start_usec = OS::get_singleton()->get_ticks_usec();
			set_process_internal(true);
			if (intro) {
				_intro_build();
				set_process_input(true);
			}
			_redraw();
		} break;
		case NOTIFICATION_EXIT_TREE: {
			_intro_free();
			if (canvas_item.is_valid()) {
				RenderingServer::get_singleton()->free_rid(canvas_item);
				canvas_item = RID();
			}
		} break;
		case NOTIFICATION_INTERNAL_PROCESS: {
			_step(get_process_delta_time());
			if (is_inside_tree()) {
				_redraw();
			}
		} break;
	}
}

BootSplash::BootSplash() {
	set_layer(1 << 20); // Above every layer a game uses.
	set_process_mode(PROCESS_MODE_ALWAYS);
}

BootSplash::~BootSplash() {
	if (canvas_item.is_valid()) {
		RenderingServer::get_singleton()->free_rid(canvas_item);
	}
}
