/**************************************************************************/
/*  physx_water_bubbles_3d.cpp                                            */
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

#include "physx_water_bubbles_3d.h"

#include "physx_boat_3d.h"
#include "physx_buoyancy_3d.h"
#include "physx_water_surface_3d.h"
#include "water_body_contacts.h"
#include "water_sediment.h"

#include "core/config/engine.h"
#include "core/object/class_db.h"
#include "modules/world/world_contracts.h"
#include "scene/3d/camera_3d.h"
#include "scene/3d/gpu_particles_3d.h"
#include "scene/3d/physics/rigid_body_3d.h"
#include "scene/main/viewport.h"
#include "scene/main/window.h"
#include "scene/resources/3d/primitive_meshes.h"
#include "scene/resources/material.h"

namespace {

constexpr float GRAVITY = 9.81f;
constexpr float WATER_DENSITY = 999.1f; // kg/m3 at 15 C
constexpr float WATER_KINEMATIC_VISCOSITY = 1.139e-6f; // m2/s at 15 C
constexpr float SURFACE_TENSION = 0.0735f; // N/m, air-water at 15 C
constexpr float ATMOSPHERE = 101325.0f; // Pa
constexpr float HINZE_RADIUS = 0.001f; // m: the spectrum's break (Deane and Stokes 2002)
constexpr float EXHALE_SECONDS = 1.5f; // the out-breath's share of a 4 s breath (about 1:1.5 in to out)
constexpr int MAX_PER_TICK = 256;

// Each bubble's age, time to the surface, radius at the surface and rise speed ride in CUSTOM; it grows as it rises
// (Boyle) and is retired at the surface.
const char *PARTICLES_SHADER = R"(
shader_type particles;
render_mode disable_force;

void process() {
	CUSTOM.x += DELTA;
	if (CUSTOM.x >= CUSTOM.y) {
		ACTIVE = false;
	}
	float depth = max(CUSTOM.y - CUSTOM.x, 0.0) * CUSTOM.w;
	float r = CUSTOM.z * pow(101325.0 / (101325.0 + 9801.0 * depth), 1.0 / 3.0);
	TRANSFORM[0].xyz = vec3(r, 0.0, 0.0);
	TRANSFORM[1].xyz = vec3(0.0, r, 0.0);
	TRANSFORM[2].xyz = vec3(0.0, 0.0, r);
}
)";

// An air pocket seen from the water: Fresnel from the water side (relative index 1.333), so the rim past the critical
// angle (48.6 degrees) is a whole mirror, and the middle mostly lets the view through. The see-through share is
// hashed away (discard), as everywhere in the engine, and the reflection is a smooth mirror.
// rt_blas_rebuild: the bubbles' ray-traced structure is rebuilt, never only refitted. Dead particles sit as collapsed
// triangles, and a bubble born after a build stayed invisible to the path tracer through every refit that followed
// (with dynamic compaction on, refits run until the bounds grow 1.5x): it drew a quarter of the column raster drew.
// The path tracer traces the mirror through the water. Raster's mirror would reflect the radiance map of the sky above
// the water, about twice too bright, so raster reflects the water's own light field instead, in closed form from the
// same light and medium as the underwater pass (physx_water_surface_3d.cpp, uw_inscatter): along the reflected ray the
// water's single scattering up to the surface, and there, inside Snell's window, the sky through the surface (Fresnel
// from below, radiance raised n^2 by the narrower cone), and past it the surface's total internal reflection of the
// water below, and the sun as a glint filtered to the pixel. The underwater pass then dims what it fogs by the light lost on the way down (uw_light_at_depth), so
// the reflection is written undimmed by that share.
const char *BUBBLE_SHADER_HEAD = R"(
shader_type spatial;
#if defined(RT)
render_mode cull_back, shadows_disabled, rt_blas_rebuild;
#else
render_mode cull_back, shadows_disabled, rt_blas_rebuild, ambient_light_disabled, specular_disabled;
#endif

float bubble_fresnel(float c, float n) {
	float s2 = (1.0 - c * c) * n * n;
	if (s2 >= 1.0) {
		return 1.0;
	}
	float ct = sqrt(1.0 - s2);
	float rs = (n * c - ct) / (n * c + ct);
	float rp = (c - n * ct) / (c + n * ct);
	return 0.5 * (rs * rs + rp * rp);
}
)";

const char *BUBBLE_SHADER_TAIL = R"(
#if !defined(RT)
uniform vec3 underwater_sun_direction = vec3(0.0, -1.0, 0.0);
uniform vec3 underwater_sun_irradiance = vec3(0.0);
uniform vec3 underwater_sky_radiance = vec3(0.0);
uniform vec3 pathtraced_absorption = vec3(0.202, 0.058, 0.026);
uniform vec3 sediment_absorption = vec3(0.0);
uniform vec3 pathtraced_scattering = vec3(0.092, 0.102, 0.124);
uniform vec3 sediment_scattering = vec3(0.0);
uniform float pathtraced_scattering_anisotropy = 0.9;
uniform float water_level_world = 0.0;

vec3 bubble_sigma_t() {
	return max(pathtraced_absorption + sediment_absorption, vec3(0.0)) + max(water_medium_scattering(pathtraced_scattering, sediment_scattering, pathtraced_scattering_anisotropy), vec3(0.0));
}

vec3 bubble_segment(vec3 b, float len) {
	vec3 r;
	for (int i = 0; i < 3; i++) {
		r[i] = abs(b[i] * len) < 1e-4 ? len : (1.0 - exp(-b[i] * len)) / b[i];
	}
	return r;
}

// uw_inscatter of the underwater pass: single scattering seen along d over len metres from z0 metres down.
vec3 bubble_inscatter(float z0, vec3 d, float len) {
	vec3 st = bubble_sigma_t();
	vec3 ss = max(water_medium_scattering(pathtraced_scattering, sediment_scattering, pathtraced_scattering_anisotropy), vec3(0.0));
	float g = water_medium_g(pathtraced_scattering, sediment_scattering, pathtraced_scattering_anisotropy);
	float mu = max(-underwater_sun_direction.y, 0.05);
	vec3 a = st / mu;
	float ct = dot(underwater_sun_direction, -d);
	float hg = (1.0 - g * g) / (4.0 * PI * pow(max(1.0 + g * g - 2.0 * g * ct, 1e-4), 1.5));
	vec3 sun = underwater_sun_irradiance * hg * exp(-a * z0) * bubble_segment(st - a * d.y, len);
	vec3 k = st * 1.2;
	vec3 sky = underwater_sky_radiance * 0.5 * exp(-k * z0) * bubble_segment(st - k * d.y, len);
	return ss * (sun + sky);
}

// The radiance the water sends along d to a point z0 metres down.
vec3 bubble_environment(float z0, vec3 d) {
	if (d.y <= 1e-3) {
		return bubble_inscatter(z0, d, 1e4);
	}
	float len = z0 / d.y;
	float f = bubble_fresnel(d.y, 1.333);
	vec3 through = underwater_sky_radiance * (1.333 * 1.333) * (1.0 - f);
	vec3 mirrored = bubble_inscatter(0.0, vec3(d.x, -d.y, d.z), 1e4);
	return bubble_inscatter(z0, d, len) + exp(-bubble_sigma_t() * len) * (through + f * mirrored);
}

// uw_light_at_depth of the underwater pass.
vec3 bubble_light_at_depth(float z) {
	vec3 st = bubble_sigma_t();
	float mu = max(-underwater_sun_direction.y, 0.05);
	float w_sun = dot(underwater_sun_irradiance, vec3(1.0 / 3.0)) * mu / PI;
	float w_sky = dot(underwater_sky_radiance, vec3(1.0 / 3.0));
	if (w_sun + w_sky <= 0.0) {
		return exp(-st * z);
	}
	return (w_sun * exp(-st * z / mu) + w_sky * exp(-st * 1.2 * z)) / (w_sun + w_sky);
}
#endif

void fragment() {
	float c = clamp(dot(NORMAL, VIEW), 0.0, 1.0);
	float fresnel = bubble_fresnel(c, 1.333);
	ALPHA = fresnel;
	ALPHA_HASH_SCALE = 1.0;
#if defined(RT)
	ALBEDO = vec3(1.0);
	METALLIC = 1.0;
	ROUGHNESS = 0.03;
#else
	vec3 p = (INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xyz;
	vec3 n = normalize((INV_VIEW_MATRIX * vec4(NORMAL, 0.0)).xyz);
	vec3 v = normalize((INV_VIEW_MATRIX * vec4(VIEW, 0.0)).xyz);
	float z0 = max(water_level_world - p.y, 0.0);
	ALBEDO = vec3(0.0);
	METALLIC = 0.0;
	ROUGHNESS = 1.0;
	vec3 r = reflect(-v, n);
	// The sun in the mirror: a normalised spherical Gaussian around the refracted sun, as wide as its disc (0.27
	// degrees) widened by the normal's spread over the pixel (Kaplanyan et al. 2016, filtering normal distributions
	// for shading antialiasing). A bubble smaller than a pixel then shows its average: a mirror sphere sends a
	// directional light's irradiance E back as E F(h) / 4 pi over its disc, F taken where the normal is the half
	// vector h of the view and the light, not at this fragment, whose own Fresnel only decides (through the hash)
	// how often it is kept. A resolved bubble has h = n at its glint, where the two agree.
	vec3 l = -underwater_sun_direction;
	vec3 dn = max(abs(dFdx(n)), abs(dFdy(n)));
	float var = 2.2e-5 + min(2.0 * dot(dn, dn), 2.0);
	float lambda = 1.0 / var;
	float mu = max(l.y, 0.05);
	float f_h = bubble_fresnel(clamp(dot(normalize(v + l), v), 0.0, 1.0), 1.333);
	vec3 sun = underwater_sun_irradiance * exp(-bubble_sigma_t() * z0 / mu) * (f_h / max(fresnel, 0.02)) *
			exp(lambda * (dot(r, l) - 1.0)) * lambda / (2.0 * PI * (1.0 - exp(-2.0 * lambda)));
	EMISSION = (bubble_environment(z0, r) + sun) / max(bubble_light_at_depth(z0), vec3(1e-4));
#endif
}
)";

} // namespace

float PhysXWaterBubbles3D::rise_speed(float p_radius) {
	const float d = 2.0f * MAX(p_radius, 1e-5f);
	// A solid sphere (surfactant-covered bubble): U^2 Cd(Re) = 4/3 g d, Cd from Schiller and Naumann (Re < 800, then
	// Newton's 0.44). The left side grows with U, so bisect.
	float lo = 0.0f;
	float hi = 3.0f;
	for (int i = 0; i < 40; i++) {
		const float u = 0.5f * (lo + hi);
		const float re = MAX(u * d / WATER_KINEMATIC_VISCOSITY, 1e-6f);
		const float cd = re < 800.0f ? 24.0f / re * (1.0f + 0.15f * Math::pow(re, 0.687f)) : 0.44f;
		if (u * u * cd < 4.0f / 3.0f * GRAVITY * d) {
			lo = u;
		} else {
			hi = u;
		}
	}
	const float solid = 0.5f * (lo + hi);
	// Deformed and spherical-cap bubbles: Mendelson's wave analogy, which tends to 0.707 sqrt(g d) (Davies and Taylor).
	const float wave = Math::sqrt(2.0f * SURFACE_TENSION / (WATER_DENSITY * d) + GRAVITY * d * 0.5f);
	return MIN(solid, wave);
}

float PhysXWaterBubbles3D::radius_at_depth(float p_radius, float p_depth) {
	return p_radius * Math::pow(ATMOSPHERE / (ATMOSPHERE + WATER_DENSITY * GRAVITY * MAX(p_depth, 0.0f)), 1.0f / 3.0f);
}

PhysXWaterSurface3D *PhysXWaterBubbles3D::_water() const {
	PhysXWaterSurface3D *w = Object::cast_to<PhysXWaterSurface3D>(ObjectDB::get_instance(water_id));
	if (w == nullptr && is_inside_tree() && !water_surface_path.is_empty()) {
		w = Object::cast_to<PhysXWaterSurface3D>(get_node_or_null(water_surface_path));
	}
	return w;
}

void PhysXWaterBubbles3D::_build() {
	if (particles != nullptr) {
		return;
	}
	Ref<Shader> process_shader;
	process_shader.instantiate();
	process_shader->set_code(PARTICLES_SHADER);
	Ref<ShaderMaterial> process_material;
	process_material.instantiate();
	process_material->set_shader(process_shader);

	Ref<Shader> draw_shader;
	draw_shader.instantiate();
	draw_shader->set_code(String(BUBBLE_SHADER_HEAD) + WATER_SEDIMENT_GLSL + BUBBLE_SHADER_TAIL);
	draw_material.instantiate();
	draw_material->set_shader(draw_shader);

	Ref<SphereMesh> sphere;
	sphere.instantiate();
	sphere->set_radius(1.0f);
	sphere->set_height(2.0f);
	sphere->set_radial_segments(10);
	sphere->set_rings(5);
	sphere->set_material(draw_material);

	particles = memnew(GPUParticles3D);
	particles->set_name("Bubbles");
	particles->set_amount(max_bubbles);
	particles->set_lifetime(600.0); // retired by the shader at the surface
	particles->set_emitting(false);
	particles->set_use_local_coordinates(false);
	particles->set_process_material(process_material);
	particles->set_draw_pass_mesh(0, sphere);
	particles->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	particles->set_visibility_aabb(AABB(Vector3(-64.0f, -48.0f, -64.0f), Vector3(128.0f, 56.0f, 128.0f)));
	add_child(particles, false, INTERNAL_MODE_FRONT);
}

float PhysXWaterBubbles3D::_sample_radius(bool p_breath) {
	if (p_breath) {
		// A breath is metered by its volume, so its bubbles are drawn by the volume they carry: the spectrum above the
		// Hinze scale times a^3, a^-1/3, inverted (cumulative a^2/3). Most of the air goes up in the larger ones.
		const float lo = MAX(min_radius, HINZE_RADIUS);
		const float hi = max_radius * 4.0f;
		const float l = Math::pow(lo, 2.0f / 3.0f);
		const float h = Math::pow(hi, 2.0f / 3.0f);
		return Math::pow(l + float(rng->randf()) * (h - l), 1.5f);
	}
	// Inverse of the piecewise power-law spectrum's cumulative count between lo and hi.
	const float lo = min_radius;
	const float hi = max_radius;
	const float a = HINZE_RADIUS;
	const float m1 = lo < a ? 2.0f * (1.0f / Math::sqrt(lo) - 1.0f / Math::sqrt(MIN(hi, a))) : 0.0f;
	const float l2 = MAX(lo, a);
	const float k2 = Math::pow(a, 11.0f / 6.0f) * 3.0f / 7.0f; // continuity at the break
	const float m2 = hi > a ? k2 * (Math::pow(l2, -7.0f / 3.0f) - Math::pow(hi, -7.0f / 3.0f)) : 0.0f;
	float u = rng->randf() * (m1 + m2);
	if (u < m1) {
		const float inv = 1.0f / Math::sqrt(lo) - 0.5f * u;
		return 1.0f / (inv * inv);
	}
	u -= m1;
	return Math::pow(Math::pow(l2, -7.0f / 3.0f) - u / k2, -3.0f / 7.0f);
}

void PhysXWaterBubbles3D::_emit(PhysXWaterSurface3D *p_water, const Vector3 &p_pos, float p_radius, const Vector3 &p_drift) {
	if (particles == nullptr) {
		return;
	}
	const float surface = p_water->sample_height(p_pos);
	if (!Math::is_finite(surface) || p_pos.y >= surface) {
		return;
	}
	const float depth = surface - p_pos.y;
	const float u = rise_speed(p_radius);
	const float r = radius_at_depth(p_radius, depth);
	Transform3D xf;
	xf.basis = Basis().scaled(Vector3(r, r, r));
	xf.origin = p_pos;
	particles->emit_particle(xf, Vector3(p_drift.x, u, p_drift.z), Color(1, 1, 1, 1), Color(0.0f, depth / u, p_radius, u),
			GPUParticles3D::EMIT_FLAG_POSITION | GPUParticles3D::EMIT_FLAG_ROTATION_SCALE | GPUParticles3D::EMIT_FLAG_VELOCITY | GPUParticles3D::EMIT_FLAG_CUSTOM);
	emitted_total++;
}

int PhysXWaterBubbles3D::_take(Tracked &r_t, float p_count) {
	r_t.carry += MAX(p_count, 0.0f);
	const int n = MIN(int(r_t.carry), MAX_PER_TICK);
	r_t.carry -= float(int(r_t.carry));
	return n;
}

void PhysXWaterBubbles3D::emit_bubble(const Vector3 &p_position, float p_radius) {
	PhysXWaterSurface3D *w = _water();
	ERR_FAIL_NULL(w);
	_build();
	_emit(w, p_position, CLAMP(p_radius, 1e-5f, 0.1f), w->sample_flow(p_position));
}

void PhysXWaterBubbles3D::_physics_step(double p_delta) {
	PhysXWaterSurface3D *w = _water();
	if (w == nullptr || p_delta <= 0.0) {
		return;
	}
	water_id = w->get_instance_id();
	_build();
	const float dt = float(p_delta);

	// Raster's reflection reads the water's light and medium (see BUBBLE_SHADER_HEAD).
	if (Ref<ShaderMaterial> wm = w->get_water_material(); wm.is_valid()) {
		static const char *shared[] = { "underwater_sun_direction", "underwater_sun_irradiance", "underwater_sky_radiance",
			"pathtraced_absorption", "sediment_absorption", "pathtraced_scattering", "sediment_scattering",
			"pathtraced_scattering_anisotropy" };
		for (const char *name : shared) {
			const Variant value = wm->get_shader_parameter(name);
			if (value.get_type() != Variant::NIL) {
				draw_material->set_shader_parameter(name, value);
			}
		}
	}
	draw_material->set_shader_parameter(SNAME("water_level_world"), w->get_global_position().y + w->get_water_level());

	// Keep the particles' (world-space) draw bounds around the camera.
	if (Viewport *vp = get_viewport()) {
		if (Camera3D *cam = vp->get_camera_3d()) {
			const Vector3 cp = cam->get_global_position();
			particles->set_global_position(Vector3(cp.x, w->get_global_position().y + w->get_water_level(), cp.z));
		}
	}

	// The bodies: world_contact nodes, and the bodies PhysXBuoyancy3D floats.
	LocalVector<Node3D *> bodies;
	for (Node *n : get_tree()->get_nodes_in_group(SNAME("world_contact"))) {
		if (Node3D *n3 = Object::cast_to<Node3D>(n)) {
			bodies.push_back(n3);
		}
	}
	// The floating bodies and boats, found again about once a second (not every tick: a walk of the whole tree).
	scan_clock -= dt;
	if (scan_clock <= 0.0f) {
		scan_clock = 1.0f;
		floaters.clear();
		boats.clear();
		const TypedArray<Node> fl = get_tree()->get_root()->find_children("*", "PhysXBuoyancy3D", true, false);
		for (int i = 0; i < fl.size(); i++) {
			floaters.push_back(Object::cast_to<Node>(fl[i])->get_instance_id());
		}
		const TypedArray<Node> bt = get_tree()->get_root()->find_children("*", "PhysXBoat3D", true, false);
		for (int i = 0; i < bt.size(); i++) {
			boats.push_back(Object::cast_to<Node>(bt[i])->get_instance_id());
		}
	}
	for (const ObjectID &fid : floaters) {
		PhysXBuoyancy3D *b = Object::cast_to<PhysXBuoyancy3D>(ObjectDB::get_instance(fid));
		RigidBody3D *body = b ? b->get_body() : nullptr;
		if (body && !bodies.has(body)) {
			bodies.push_back(body);
		}
	}

	HashMap<ObjectID, Tracked> next;
	for (Node3D *n3 : bodies) {
		if (!n3->is_visible_in_tree()) {
			continue;
		}
		const ObjectID id = n3->get_instance_id();
		Tracked t;
		if (const Tracked *last = tracked.getptr(id)) {
			t = *last;
		}
		const Vector3 pos = n3->get_global_position();
		Vector3 vel;
		if (RigidBody3D *rb = Object::cast_to<RigidBody3D>(n3)) {
			vel = rb->get_linear_velocity();
		} else if (t.had_position) {
			vel = (pos - t.position) / dt;
			if (vel.length_squared() > 30.0f * 30.0f) {
				vel = Vector3(); // teleported
			}
		}
		const Vector2 ext = WorldContracts::body_extent(n3, 0.3f);
		const float surface = w->sample_height(pos);
		if (!Math::is_finite(surface)) {
			t.position = pos;
			t.had_position = true;
			t.in_water = false;
			next.insert(id, t);
			continue;
		}
		const Vector3 flow = w->sample_flow(pos);
		const float bottom = pos.y - ext.y;
		const float top = pos.y + ext.y;
		const bool across = bottom < surface && top > surface;
		const bool under = top <= surface;

		// Falling in: its underside crossed the surface going down this tick.
		if (t.had_position && !t.in_water && bottom <= surface && t.position.y - ext.y > surface && vel.y < -1.0f) {
			t.entry_time = 0.0f;
			t.entry_speed = -vel.y;
			const float scale = (ext.x / 0.3f) * (ext.x / 0.3f) * CLAMP(t.entry_speed / 5.0f, 0.0f, 2.0f);
			const int burst = MIN(int(float(entry_bubbles) * scale), MAX_PER_TICK);
			for (int i = 0; i < burst; i++) {
				// The cavity it opens behind it, from the surface down about its own height.
				const float draw_1 = rng->randf_range(-1.0f, 1.0f);
				const float draw_2 = rng->randf();
				const float draw_3 = rng->randf_range(-1.0f, 1.0f);
				const Vector3 p(pos.x + draw_3 * ext.x, surface - draw_2 * 2.0f * ext.y, pos.z + draw_1 * ext.x);
				_emit(w, p, _sample_radius(false), flow);
			}
		}
		if (t.entry_time >= 0.0f) {
			t.entry_time += dt;
			// The cavity's air along its path while it still sinks fast (pinch-off within about a second).
			if (t.entry_time < 1.0f && vel.y < -0.5f && pos.y < surface) {
				const float scale = (ext.x / 0.3f) * (ext.x / 0.3f) * CLAMP(t.entry_speed / 5.0f, 0.0f, 2.0f);
				const int n = _take(t, float(entry_bubbles) * scale * dt * (1.0f - t.entry_time));
				for (int i = 0; i < n; i++) {
					const float draw_4 = rng->randf_range(-0.7f, 0.7f);
					const float draw_5 = rng->randf_range(0.5f, 1.0f);
					const float draw_6 = rng->randf_range(-0.7f, 0.7f);
					const Vector3 o(draw_6 * ext.x, ext.y * draw_5, draw_4 * ext.x);
					_emit(w, pos + o, _sample_radius(false), flow);
				}
			} else if (t.entry_time >= 1.0f) {
				t.entry_time = -1.0f;
			}
		}

		// Breaking the surface: air trapped in the bow wave and the cavity behind, once past the Froude onset.
		if (across) {
			const Vector3 rel = vel - flow;
			const float rise = w->sample_vertical_speed(pos);
			const float speed = Math::sqrt(rel.x * rel.x + rel.z * rel.z + (vel.y - rise) * (vel.y - rise));
			const float churn = WaterBodyContacts::foam_for(speed, ext.x, GRAVITY, 1.0f).x;
			if (churn > 0.0f) {
				const float area = float(Math::PI) * ext.x * ext.x;
				const int n = _take(t, entrainment_rate * area * churn * dt);
				const Vector3 back = Vector3(-rel.x, 0.0f, -rel.z).normalized();
				const float reach = MIN(ext.x, surface - bottom);
				for (int i = 0; i < n; i++) {
					const float ang = rng->randf() * float(Math::TAU);
					const float rr = Math::sqrt(rng->randf()) * ext.x;
					Vector3 p(pos.x + Math::cos(ang) * rr, surface - rng->randf() * reach, pos.z + Math::sin(ang) * rr);
					p += back * ext.x * rng->randf();
					_emit(w, p, _sample_radius(false), flow);
				}
			}
		}

		// Breathing out, wholly under: the tidal volume at that depth's pressure, over the out-breath, at its top.
		if (under && breath_volume > 0.0f && bool(n3->get_meta(SNAME("bubble_breath"), false))) {
			t.breath_clock = Math::fmod(t.breath_clock + dt, breath_period);
			if (t.breath_clock < EXHALE_SECONDS) {
				const float depth = surface - top;
				float volume = breath_volume * 1e-3f * ATMOSPHERE / (ATMOSPHERE + WATER_DENSITY * GRAVITY * depth) * MIN(dt, EXHALE_SECONDS - t.breath_clock) / EXHALE_SECONDS;
				int count = 0;
				while (volume > 0.0f && count < MAX_PER_TICK / 4) {
					const float r0 = _sample_radius(true);
					const float r = radius_at_depth(r0, depth);
					volume -= 4.0f / 3.0f * float(Math::PI) * r * r * r;
					const float draw_7 = rng->randf_range(-0.05f, 0.05f);
					const float draw_8 = rng->randf_range(-0.05f, 0.05f);
					const Vector3 o(draw_8, 0.0f, draw_7);
					_emit(w, Vector3(pos.x, top, pos.z) + o, r0, flow);
					count++;
				}
			}
		} else {
			t.breath_clock = 0.0f;
		}

		t.position = pos;
		t.had_position = true;
		t.in_water = bottom <= surface;
		next.insert(id, t);
	}

	// Propellers: their wash carries air down from the surface and out of the blades' low-pressure side.
	for (const ObjectID &bid : boats) {
		PhysXBoat3D *boat = Object::cast_to<PhysXBoat3D>(ObjectDB::get_instance(bid));
		RigidBody3D *body = boat ? boat->get_body() : nullptr;
		if (!body || boat->get_max_thrust() <= 0.0f) {
			continue;
		}
		const float frac = Math::abs(boat->get_applied_thrust()) / boat->get_max_thrust();
		if (frac <= 0.0f) {
			continue;
		}
		const Transform3D bx = body->get_global_transform();
		const Vector3 prop = bx.xform(boat->get_propeller_position());
		Tracked &t = next[boat->get_instance_id()];
		const int n_prop = _take(t, propeller_rate * frac * dt);
		const Vector3 aft = -bx.basis.get_column(2).normalized() * (boat->get_applied_thrust() >= 0.0f ? 1.0f : -1.0f);
		const Vector3 flow = w->sample_flow(prop);
		for (int i = 0; i < n_prop; i++) {
			const float draw_9 = rng->randf_range(-0.15f, 0.15f);
			const float draw_10 = rng->randf_range(-0.15f, 0.15f);
			const float draw_11 = rng->randf_range(-0.15f, 0.15f);
			const Vector3 o(draw_11, draw_10, draw_9);
			const float draw_12 = _sample_radius(false);
			const float draw_13 = rng->randf();
			_emit(w, prop + aft * draw_13 * 2.0f + o, draw_12, flow);
		}
	}
	tracked = next;
}

void PhysXWaterBubbles3D::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			emitted_total = 0;
			tracked.clear();
			scan_clock = 0.0f;
			if (!Engine::get_singleton()->is_editor_hint()) {
				set_physics_process_internal(true);
			}
		} break;
		case NOTIFICATION_EXIT_TREE: {
			set_physics_process_internal(false);
			water_id = ObjectID();
		} break;
		case NOTIFICATION_INTERNAL_PHYSICS_PROCESS: {
			_physics_step(get_physics_process_delta_time());
		} break;
	}
}

void PhysXWaterBubbles3D::set_water_surface_path(const NodePath &p_path) {
	water_surface_path = p_path;
	water_id = ObjectID();
}

void PhysXWaterBubbles3D::set_max_bubbles(int p_count) {
	max_bubbles = CLAMP(p_count, 1, 65536);
	if (particles != nullptr) {
		particles->set_amount(max_bubbles);
	}
}

void PhysXWaterBubbles3D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_water_surface_path", "path"), &PhysXWaterBubbles3D::set_water_surface_path);
	ClassDB::bind_method(D_METHOD("get_water_surface_path"), &PhysXWaterBubbles3D::get_water_surface_path);
	ClassDB::bind_method(D_METHOD("set_max_bubbles", "count"), &PhysXWaterBubbles3D::set_max_bubbles);
	ClassDB::bind_method(D_METHOD("get_max_bubbles"), &PhysXWaterBubbles3D::get_max_bubbles);
	ClassDB::bind_method(D_METHOD("set_entrainment_rate", "rate"), &PhysXWaterBubbles3D::set_entrainment_rate);
	ClassDB::bind_method(D_METHOD("get_entrainment_rate"), &PhysXWaterBubbles3D::get_entrainment_rate);
	ClassDB::bind_method(D_METHOD("set_entry_bubbles", "count"), &PhysXWaterBubbles3D::set_entry_bubbles);
	ClassDB::bind_method(D_METHOD("get_entry_bubbles"), &PhysXWaterBubbles3D::get_entry_bubbles);
	ClassDB::bind_method(D_METHOD("set_propeller_rate", "rate"), &PhysXWaterBubbles3D::set_propeller_rate);
	ClassDB::bind_method(D_METHOD("get_propeller_rate"), &PhysXWaterBubbles3D::get_propeller_rate);
	ClassDB::bind_method(D_METHOD("set_breath_period", "seconds"), &PhysXWaterBubbles3D::set_breath_period);
	ClassDB::bind_method(D_METHOD("get_breath_period"), &PhysXWaterBubbles3D::get_breath_period);
	ClassDB::bind_method(D_METHOD("set_breath_volume", "litres"), &PhysXWaterBubbles3D::set_breath_volume);
	ClassDB::bind_method(D_METHOD("get_breath_volume"), &PhysXWaterBubbles3D::get_breath_volume);
	ClassDB::bind_method(D_METHOD("set_min_radius", "radius"), &PhysXWaterBubbles3D::set_min_radius);
	ClassDB::bind_method(D_METHOD("get_min_radius"), &PhysXWaterBubbles3D::get_min_radius);
	ClassDB::bind_method(D_METHOD("set_max_radius", "radius"), &PhysXWaterBubbles3D::set_max_radius);
	ClassDB::bind_method(D_METHOD("get_max_radius"), &PhysXWaterBubbles3D::get_max_radius);
	ClassDB::bind_method(D_METHOD("get_emitted_count"), &PhysXWaterBubbles3D::get_emitted_count);
	ClassDB::bind_method(D_METHOD("emit_bubble", "position", "radius"), &PhysXWaterBubbles3D::emit_bubble);
	ClassDB::bind_static_method("PhysXWaterBubbles3D", D_METHOD("rise_speed", "radius"), &PhysXWaterBubbles3D::rise_speed);
	ClassDB::bind_static_method("PhysXWaterBubbles3D", D_METHOD("radius_at_depth", "radius", "depth"), &PhysXWaterBubbles3D::radius_at_depth);

	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "water_surface_path", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "PhysXWaterSurface3D"), "set_water_surface_path", "get_water_surface_path");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "max_bubbles", PROPERTY_HINT_RANGE, "1,65536,1"), "set_max_bubbles", "get_max_bubbles");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "entrainment_rate", PROPERTY_HINT_RANGE, "0,5000,1,or_greater"), "set_entrainment_rate", "get_entrainment_rate");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "entry_bubbles", PROPERTY_HINT_RANGE, "0,2000,1,or_greater"), "set_entry_bubbles", "get_entry_bubbles");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "propeller_rate", PROPERTY_HINT_RANGE, "0,5000,1,or_greater"), "set_propeller_rate", "get_propeller_rate");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "breath_period", PROPERTY_HINT_RANGE, "0.5,20,0.1,suffix:s"), "set_breath_period", "get_breath_period");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "breath_volume", PROPERTY_HINT_RANGE, "0,3,0.01,suffix:L"), "set_breath_volume", "get_breath_volume");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "min_radius", PROPERTY_HINT_RANGE, "0.0001,0.01,0.0001,suffix:m"), "set_min_radius", "get_min_radius");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "max_radius", PROPERTY_HINT_RANGE, "0.0005,0.05,0.0001,suffix:m"), "set_max_radius", "get_max_radius");
}

PhysXWaterBubbles3D::PhysXWaterBubbles3D() {
	rng.instantiate();
	rng->set_seed(0x6275626cULL);
}
