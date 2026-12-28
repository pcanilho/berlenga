/**************************************************************************/
/*  water_raster_reflections.cpp                                          */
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

#include "water_raster_reflections.h"

#include "core/config/engine.h"
#include "core/object/callable_mp.h"
#include "scene/3d/camera_3d.h"
#include "scene/3d/light_3d.h"
#include "scene/main/scene_tree.h"
#include "scene/main/viewport.h"
#include "scene/main/window.h"
#include "scene/resources/environment.h"
#include "scene/resources/image_texture.h"
#include "scene/resources/material.h"
#include "scene/resources/sky.h"
#include "servers/rendering/rendering_perf_features.h"
#include "servers/rendering/rendering_server.h"

void WaterSkyReadback::request(RID p_sky, bool p_bake_irradiance, const Size2i &p_size) {
	pending = true;
	RS::get_singleton()->sky_bake_panorama_async(p_sky, 1.0, p_bake_irradiance, p_size, callable_mp(this, &WaterSkyReadback::_ready));
}

void WaterSkyReadback::_ready(const Ref<Image> &p_image) {
	pending = false;
	landed = true;
	image = p_image;
}

bool WaterSkyReadback::take(Ref<Image> &r_image) {
	if (!landed) {
		return false;
	}
	landed = false;
	r_image = image;
	image.unref();
	return true;
}

// Every directional, omni and spot light in the tree (the group Light3D adds itself to), listed for all water nodes
// at once at most every 15 process frames. This was a walk of the whole tree: in the valley, with dozens of waters,
// still about a tenth of the main thread's time on foot, in single frames 60 ms longer than the rest. A light
// added since the last list is seen at the next one, within a quarter second.
static struct {
	SceneTree *tree = nullptr;
	uint64_t frame = 0;
	bool valid = false;
	LocalVector<ObjectID> directional;
	LocalVector<ObjectID> local; // omni and spot
} shared_lights;

static void _shared_lights_refresh(Node *p_node) {
	SceneTree *tree = p_node->get_tree();
	const uint64_t frame = Engine::get_singleton()->get_process_frames();
	if (shared_lights.valid && shared_lights.tree == tree && frame - shared_lights.frame < 15) {
		return;
	}
	shared_lights.tree = tree;
	shared_lights.frame = frame;
	shared_lights.valid = true;
	shared_lights.directional.clear();
	shared_lights.local.clear();
	const Vector<Node *> lights = tree->get_nodes_in_group(SNAME("_lights_3d"));
	for (Node *o : lights) {
		if (Object::cast_to<DirectionalLight3D>(o) != nullptr) {
			shared_lights.directional.push_back(o->get_instance_id());
		} else if (Object::cast_to<OmniLight3D>(o) != nullptr || Object::cast_to<SpotLight3D>(o) != nullptr) {
			shared_lights.local.push_back(o->get_instance_id());
		}
	}
}

// The brightest shown directional light: the sun by day, the moon at night (a sky clock hides the body below the
// horizon, so the first light found, the sun, stayed chosen all night and the water lost the moon's glitter path and
// its light in the water). Searched again every second, and four times as often while the chosen one is hidden.
DirectionalLight3D *WaterRasterReflections::find_sun(Node3D *p_node) {
	DirectionalLight3D *s = ObjectDB::get_instance<DirectionalLight3D>(sun);
	const bool stale = s == nullptr || !s->is_inside_tree() || !s->is_visible_in_tree();
	if (sun_search-- <= 0) {
		sun_search = stale ? 15 : 60;
		sun = ObjectID();
		s = nullptr;
		float best = -1.0f;
		_shared_lights_refresh(p_node);
		for (const ObjectID &id : shared_lights.directional) {
			DirectionalLight3D *l = ObjectDB::get_instance<DirectionalLight3D>(id);
			if (l == nullptr || !l->is_inside_tree() || !l->is_visible_in_tree() || l->get_sky_mode() == DirectionalLight3D::SKY_MODE_SKY_ONLY) {
				continue;
			}
			const Color c = l->get_color().srgb_to_linear();
			const float e = l->get_param(Light3D::PARAM_ENERGY) * MAX(MAX(c.r, c.g), c.b);
			if (e > best) {
				best = e;
				sun = l->get_instance_id();
				s = l;
			}
		}
	}
	return s != nullptr && s->is_inside_tree() ? s : nullptr;
}

// Each sky the water mirrors, baked once for all the water nodes under it (docs/ideas/valley-main-thread-cpu.md, "One sky
// for all the water"): a valley's rivers, lakes and sea baked and read back a copy each, all in the same frame. Held, not
// weakly: the editor frees and rebuilds every generated water node when it re-solves the water, and with the last node went
// the bake, so the new sea drew without a sky (black) for the frames its own readback took. Freed at module exit
// (free_shared()).
struct WaterSkyBake {
	RID sky;
	uint64_t used = 0; // the process frame a water node last asked for it
	uint64_t due = 0; // the process frame it is baked again
	int black_reads = 0; // readbacks in a row that came back black
	Ref<WaterSkyReadback> readback;
	Ref<ImageTexture> texture; // updated in place, so the materials that hold it follow
	Vector3 irradiance; // on a level surface
};
static LocalVector<WaterSkyBake> sky_bakes;
static constexpr uint64_t SKY_BAKE_FRAMES = 240; // A lit sky again: it changes with the time of day.
static constexpr uint64_t SKY_BAKE_BLACK_FRAMES = 10;
static constexpr uint64_t SKY_BAKE_KEEP_FRAMES = 3600; // A sky no water mirrors any more goes after so long.

// The last one that landed: what water under a sky with no bake yet takes meanwhile.
static struct {
	Ref<ImageTexture> texture;
	Vector3 irradiance;
	Color radiance;
	bool has_radiance = false;
} shared_sky_bake;

static void _sky_bake_land(WaterSkyBake &r_bake, const Ref<Image> &p_pano, uint64_t p_frame) {
	// A black readback (a sky the renderer has not drawn yet: the editor makes a new preview sky when its
	// environment changes, as when the generated water is re-solved) keeps the last bake: dropping it drew
	// the sea black, standing in for the sky behind the hills, until the new sky's readback landed.
	const bool valid = p_pano.is_valid() && !p_pano->is_empty();
	const bool lit = valid && p_pano->get_pixel(p_pano->get_width() / 2, p_pano->get_height() / 4).get_luminance() > 0.0f;
	// But a sky still black after three readbacks (30 frames apart) is a dark sky, not an undrawn one: a
	// night sky reads exactly 0 there. Left unbaked, the water drew its own colour as emission, which the
	// night's exposure (x136,000 under starlight) blew out to pure white.
	r_bake.black_reads = lit ? 0 : r_bake.black_reads + 1;
	if (valid && (lit || r_bake.black_reads >= 3)) {
		if (r_bake.texture.is_valid() && r_bake.texture->get_size() == p_pano->get_size() && r_bake.texture->get_format() == p_pano->get_format()) {
			r_bake.texture->update(p_pano);
		} else {
			r_bake.texture = ImageTexture::create_from_image(p_pano);
		}
		// Irradiance on a level surface: the upper half of the panorama (rows from the zenith),
		// each texel's radiance times cos(theta) and its solid angle.
		const int w = p_pano->get_width();
		const int h = p_pano->get_height();
		const double d_theta = Math::PI / h;
		const double d_phi = Math::TAU / w;
		Vector3 e;
		for (int j = 0; j < h / 2; j++) {
			const double theta = (j + 0.5) * d_theta;
			const double weight = Math::cos(theta) * Math::sin(theta) * d_theta * d_phi;
			Color row;
			for (int i = 0; i < w; i++) {
				row += p_pano->get_pixel(i, j);
			}
			e += Vector3(row.r, row.g, row.b) * weight;
		}
		// A black night sky bakes to tiny negative texels (the radiance filter rings round zero), and a negative
		// irradiance under the night's exposure drew the water green and magenta.
		r_bake.irradiance = Vector3(MAX(e.x, 0.0), MAX(e.y, 0.0), MAX(e.z, 0.0));
		shared_sky_bake.texture = r_bake.texture;
		shared_sky_bake.irradiance = r_bake.irradiance;
	}
	// A black bake is read again soon, taken or not: a sky that was only not drawn yet (the first frames of a
	// slow start) lights up on the next read, where waiting the lit sky's 240 frames left the day's sea black.
	r_bake.due = p_frame + (lit ? SKY_BAKE_FRAMES : SKY_BAKE_BLACK_FRAMES);
}

// The bake of a sky, asked for again when it is due. Call it every frame the sky is mirrored.
static const WaterSkyBake &_sky_bake(RID p_sky) {
	const uint64_t frame = Engine::get_singleton()->get_process_frames();
	WaterSkyBake *bake = nullptr;
	for (WaterSkyBake &b : sky_bakes) {
		if (b.sky == p_sky) {
			bake = &b;
			break;
		}
	}
	if (!bake) {
		for (uint32_t i = 0; i < sky_bakes.size();) {
			if (frame - sky_bakes[i].used > SKY_BAKE_KEEP_FRAMES) {
				sky_bakes.remove_at_unordered(i);
			} else {
				i++;
			}
		}
		WaterSkyBake fresh;
		fresh.sky = p_sky;
		fresh.due = frame;
		fresh.readback.instantiate();
		sky_bakes.push_back(fresh);
		bake = &sky_bakes[sky_bakes.size() - 1];
	}
	bake->used = frame;
	Ref<Image> pano;
	if (bake->readback->take(pano)) {
		_sky_bake_land(*bake, pano, frame);
	}
	if (frame >= bake->due && !bake->readback->pending) {
		bake->due = frame + SKY_BAKE_FRAMES; // Set again as it lands.
		bake->readback->request(p_sky, false, Size2i(128, 64));
		perf_feature_add(PERF_WATER_SKY_BAKES, 1);
	}
	return *bake;
}

bool WaterRasterReflections::get_shared_sky_radiance(Color &r_radiance) {
	if (!shared_sky_bake.has_radiance) {
		return false;
	}
	r_radiance = shared_sky_bake.radiance;
	return true;
}

void WaterRasterReflections::set_shared_sky_radiance(const Color &p_radiance) {
	shared_sky_bake.radiance = p_radiance;
	shared_sky_bake.has_radiance = true;
}

void WaterRasterReflections::free_shared() {
	sky_bakes.reset();
	shared_sky_bake.texture.unref();
	shared_sky_bake.has_radiance = false;
	shared_lights.valid = false;
	shared_lights.tree = nullptr;
	shared_lights.directional.reset();
	shared_lights.local.reset();
}

// Sets one of the values below on the material, unless it holds it already: a valley's rivers and lakes set all of them
// every frame, and nearly none change.
template <typename T>
void WaterRasterReflections::_send(const Ref<ShaderMaterial> &p_material, const StringName &p_name, const T &p_value, Sent::Value<T> &r_sent) {
	if (r_sent.known && r_sent.value == p_value) {
		perf_feature_add(PERF_WATER_LIGHT_KEPT, 1);
		return;
	}
	r_sent.known = true;
	r_sent.value = p_value;
	perf_feature_add(PERF_WATER_LIGHT_SENT, 1);
	p_material->set_shader_parameter(p_name, p_value);
}

void WaterRasterReflections::update(Node3D *p_node, const Ref<ShaderMaterial> &p_material, bool p_enabled, const Camera3D *p_camera) {
	if (p_material.is_null() || p_node == nullptr || !p_node->is_inside_tree()) {
		return;
	}
	const bool other_material = sent.material != p_material->get_instance_id();
	if (other_material) {
		sent = Sent();
		sent.material = p_material->get_instance_id();
	}
	p_material->set_shader_parameter(SNAME("raster_reflections"), p_enabled); // the node sets it too
	if (!p_enabled) {
		_send(p_material, SNAME("raster_lamp_count"), 0, sent.lamp_count);
		return;
	}
	DirectionalLight3D *s = find_sun(p_node);
	Vector3 travel(0, -1, 0);
	Vector3 irradiance;
	if (s != nullptr && s->is_visible_in_tree()) {
		travel = -s->get_global_transform().basis.get_column(2).normalized();
		// Raster lights are pi x energy in irradiance.
		const Color c = s->get_color().srgb_to_linear() * s->get_param(Light3D::PARAM_ENERGY) * Math::PI;
		irradiance = Vector3(c.r, c.g, c.b);
	}
	_send(p_material, SNAME("raster_sun_travel"), travel, sent.sun_travel);
	_send(p_material, SNAME("raster_sun_irradiance"), irradiance, sent.sun_irradiance);

	const Viewport *vp = p_node->get_viewport();
	const Camera3D *cam = p_camera != nullptr ? p_camera : (vp != nullptr ? vp->get_camera_3d() : nullptr);
	Ref<Environment> env = cam != nullptr ? cam->get_environment() : Ref<Environment>();
	if (env.is_null() && p_node->get_world_3d().is_valid()) {
		env = p_node->get_world_3d()->get_environment();
	}
	if (other_material && sky_texture.is_valid()) {
		p_material->set_shader_parameter(SNAME("raster_sky_panorama"), sky_texture);
	}
	float energy = 0.0f;
	if (env.is_valid() && env->get_background() == Environment::BG_SKY && env->get_sky().is_valid()) {
		const RID sky_rid = env->get_sky()->get_rid();
		// Baked again every few seconds (a sky that changes with the time of day), and until the sky has been drawn once
		// (before that the bake comes back black). A new water node, or one under a new sky, takes the last bake there is
		// until its own sky's lands, so it never mirrors a black sky.
		const WaterSkyBake &bake = _sky_bake(sky_rid);
		const bool own = bake.texture.is_valid();
		const Ref<ImageTexture> &texture = own ? bake.texture : (sky_texture.is_valid() ? sky_texture : shared_sky_bake.texture);
		if (texture.is_valid()) {
			if (own || sky_energy <= 0.0f) {
				sky_irradiance = own ? bake.irradiance : shared_sky_bake.irradiance;
			}
			if (texture != sky_texture) {
				sky_texture = texture;
				p_material->set_shader_parameter("raster_sky_panorama", sky_texture);
			}
			sky_energy = 1.0f;
		}
		// None baked yet (the sky not drawn yet): no mirror until it lands. The water draws its own colour then,
		// as with raster_reflections off, not a black mirror of the missing sky.
		if (sky_energy <= 0.0f) {
			p_material->set_shader_parameter("raster_reflections", false);
		}
		energy = sky_energy * env->get_bg_energy_multiplier();
	}
	_send(p_material, SNAME("raster_sky_energy"), energy, sent.sky_energy);
	_send(p_material, SNAME("raster_sky_irradiance"), sky_irradiance, sent.sky_irradiance);
	_update_lamps(p_node, cam, p_material);
}

bool WaterRasterReflections::has_lamps(Node *p_node) {
	if (!p_node->is_inside_tree()) {
		return false;
	}
	_shared_lights_refresh(p_node);
	return !shared_lights.local.is_empty();
}

// The omni and spot lights whose light reaches nearest the camera (at most four, looked up again about twice a
// second), for the clear water's lamp beams and bed (water_lamp_beams, water_lamp_bed). Their values every frame,
// so a moving torch or a swinging spot follows at once.
void WaterRasterReflections::_update_lamps(Node3D *p_node, const Camera3D *p_camera, const Ref<ShaderMaterial> &p_material) {
	if (p_camera == nullptr) {
		_send(p_material, SNAME("raster_lamp_count"), 0, sent.lamp_count);
		return;
	}
	const Vector3 cp = p_camera->get_global_position();
	if (lamp_scan-- <= 0) {
		lamp_scan = 30;
		lamps.clear();
		struct Found {
			ObjectID id;
			float dist;
			bool operator<(const Found &p_other) const { return dist < p_other.dist; }
		};
		LocalVector<Found> found;
		_shared_lights_refresh(p_node);
		for (const ObjectID &id : shared_lights.local) {
			Light3D *l = ObjectDB::get_instance<Light3D>(id);
			if (l == nullptr || !l->is_inside_tree() || !l->is_visible_in_tree() || l->get_param(Light3D::PARAM_ENERGY) <= 0.0f) {
				continue;
			}
			// How near the camera its lit sphere comes; a lamp far beyond the water seen nearby is left out.
			const float reach = l->get_global_position().distance_to(cp) - l->get_param(Light3D::PARAM_RANGE);
			if (reach < 150.0f) {
				found.push_back({ l->get_instance_id(), reach });
			}
		}
		found.sort();
		for (uint32_t i = 0; i < MIN(found.size(), uint32_t(MAX_LAMPS)); i++) {
			lamps.push_back(found[i].id);
		}
	}
	LampValues<Vector4> pos;
	LampValues<Vector4> dir;
	LampValues<Vector4> color;
	LampValues<float> rim;
	int count = 0;
	for (const ObjectID &id : lamps) {
		Light3D *light = ObjectDB::get_instance<Light3D>(id);
		if (light == nullptr || !light->is_inside_tree() || !light->is_visible_in_tree() || count >= MAX_LAMPS) {
			continue;
		}
		const Transform3D xf = light->get_global_transform();
		pos.v[count] = Vector4(xf.origin.x, xf.origin.y, xf.origin.z, MAX(light->get_param(Light3D::PARAM_RANGE), 1e-3f));
		const Vector3 travel = -xf.basis.get_column(2).normalized();
		const bool spot = Object::cast_to<SpotLight3D>(light) != nullptr;
		const float cutoff = spot ? Math::cos(Math::deg_to_rad(light->get_param(Light3D::PARAM_SPOT_ANGLE))) : -2.0f;
		dir.v[count] = Vector4(travel.x, travel.y, travel.z, cutoff);
		// Raster lights are pi x energy in irradiance at unit distance.
		const Color c = light->get_color().srgb_to_linear() * light->get_param(Light3D::PARAM_ENERGY) * Math::PI;
		color.v[count] = Vector4(c.r, c.g, c.b, light->get_param(Light3D::PARAM_ATTENUATION));
		rim.v[count] = spot ? light->get_param(Light3D::PARAM_SPOT_ATTENUATION) : 1.0f;
		count++;
	}
	_send(p_material, SNAME("raster_lamp_count"), count, sent.lamp_count);
	_send(p_material, SNAME("raster_lamp_pos"), pos, sent.lamp_pos);
	_send(p_material, SNAME("raster_lamp_dir"), dir, sent.lamp_dir);
	_send(p_material, SNAME("raster_lamp_color"), color, sent.lamp_color);
	_send(p_material, SNAME("raster_lamp_rim"), rim, sent.lamp_rim);
}
