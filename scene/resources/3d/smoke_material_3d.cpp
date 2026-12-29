/**************************************************************************/
/*  smoke_material_3d.cpp                                                 */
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

#include "smoke_material_3d.h"

#include "core/object/class_db.h"
#include "core/version.h"
#include "servers/rendering/rendering_server.h"

Mutex SmokeMaterial3D::shader_mutex;
RID SmokeMaterial3D::shaders[8];

void SmokeMaterial3D::_update_shader(int p_index) {
	MutexLock shader_lock(shader_mutex);
	if (shaders[p_index].is_valid()) {
		return;
	}
	const bool billboard = p_index & 1;
	const bool soft = p_index & 2;
	String code = "// NOTE: Shader automatically converted from " GODOT_VERSION_NAME " " GODOT_VERSION_FULL_CONFIG "'s SmokeMaterial3D.\n\n";
	code += "shader_type spatial;\n";
	code += "render_mode blend_premul_alpha, depth_draw_never, cull_disabled, specular_disabled";
	if (billboard) {
		code += ", billboard_particles, billboard_keep_scale";
	}
	if (p_index & 4) {
		code += ", half_resolution";
	}
	code += ";\n";
	code += R"(
// Six-way lightmaps (linear data): A = light from right, top, back + opacity; B = light from left, bottom, front + emission.
uniform sampler2D lightmap_a : hint_default_black, filter_linear_mipmap, repeat_disable;
uniform sampler2D lightmap_b : hint_default_black, filter_linear_mipmap, repeat_disable;
uniform vec4 albedo : source_color = vec4(1.0);
uniform sampler2D emission_ramp : source_color, hint_default_black, filter_linear, repeat_disable;
uniform float emission_energy : hint_range(0.0, 64.0, 0.01) = 1.0;
uniform int flipbook_h_frames : hint_range(1, 128) = 1;
uniform int flipbook_v_frames : hint_range(1, 128) = 1;
uniform bool flipbook_loop = false;
uniform bool frame_blending = true;
)";
	if (soft) {
		code += "uniform float soft_particles_distance : hint_range(0.0, 64.0, 0.01) = 1.0;\n";
	}
	code += R"(
varying vec4 frame_uvs; // this frame's UV, the next frame's
varying float frame_mix;

void vertex() {
	// Flipbook frame from the particle's animation phase (INSTANCE_CUSTOM.z), as BaseMaterial3D's particle billboards.
	float h = float(max(flipbook_h_frames, 1));
	float v = float(max(flipbook_v_frames, 1));
	float total = h * v;
	float frame = INSTANCE_CUSTOM.z * total;
	float f0 = floor(frame);
	float f1 = f0 + 1.0;
	frame_mix = frame_blending ? frame - f0 : 0.0;
	if (flipbook_loop) {
		f0 = mod(f0, total);
		f1 = mod(f1, total);
	} else {
		f0 = clamp(f0, 0.0, total - 1.0);
		f1 = clamp(f1, 0.0, total - 1.0);
	}
	vec2 uv = UV / vec2(h, v);
	frame_uvs.xy = uv + vec2(mod(f0, h) / h, floor((f0 + 0.5) / h) / v);
	frame_uvs.zw = uv + vec2(mod(f1, h) / h, floor((f1 + 0.5) / h) / v);
}

void fragment() {
	vec4 a = texture(lightmap_a, frame_uvs.xy);
	vec4 b = texture(lightmap_b, frame_uvs.xy);
	if (frame_mix > 0.0) {
		a = mix(a, texture(lightmap_a, frame_uvs.zw), frame_mix);
		b = mix(b, texture(lightmap_b, frame_uvs.zw), frame_mix);
	}
	float alpha = clamp(a.a * albedo.a * COLOR.a, 0.0, 1.0);
)";
	if (soft) {
		code += R"(
	// Soft particles: fade out near the surfaces behind.
	vec4 ndc = OUTPUT_IS_SRGB ? vec4(vec3(SCREEN_UV, SCENE_DEPTH) * 2.0 - 1.0, 1.0) : vec4(SCREEN_UV * 2.0 - 1.0, SCENE_DEPTH, 1.0);
	vec4 behind = INV_PROJECTION_MATRIX * ndc;
	behind.xyz /= behind.w;
	alpha *= clamp(1.0 - smoothstep(behind.z + soft_particles_distance, behind.z, VERTEX.z), 0.0, 1.0);
)";
	}
	code += R"(
	SIX_WAY_RTB = a.rgb;
	SIX_WAY_LBF = b.rgb;
	// Premultiplied: the smoke covers what is behind by its opacity, its glow adds on top. The factor is applied after the
	// fog, which would otherwise be added whole over the clear part of every card.
	float cover = max(alpha, 0.001);
	ALBEDO = albedo.rgb * COLOR.rgb;
	ALPHA = alpha;
	PREMUL_ALPHA_FACTOR = cover;
	EMISSION = texture(emission_ramp, vec2(b.a, 0.5)).rgb * emission_energy * COLOR.a / cover;
	SPECULAR = 0.0; // fully diffuse: no sky mirrored in it
}
)";
	shaders[p_index] = RS::get_singleton()->shader_create();
	RS::get_singleton()->shader_set_code(shaders[p_index], code);
}

void SmokeMaterial3D::cleanup_shader() {
	for (RID &shader : shaders) {
		if (shader.is_valid()) {
			ERR_FAIL_NULL(RenderingServer::get_singleton());
			RS::get_singleton()->free_rid(shader);
			shader = RID();
		}
	}
}

void SmokeMaterial3D::_set_param(const StringName &p_name, const Variant &p_value) {
	RS::get_singleton()->material_set_param(_get_material(), p_name, p_value);
}

void SmokeMaterial3D::_shader_changed() {
	if (shader_set != -1 && shader_set != _shader_index()) {
		shader_set = -1;
		get_rid();
		notify_property_list_changed();
		emit_changed();
	}
}

static Variant _texture_rid(const Ref<Texture2D> &p_texture) {
	return p_texture.is_valid() ? Variant(p_texture->get_rid()) : Variant();
}

void SmokeMaterial3D::set_lightmap_a(const Ref<Texture2D> &p_texture) {
	lightmap_a = p_texture;
	_set_param("lightmap_a", _texture_rid(p_texture));
}

Ref<Texture2D> SmokeMaterial3D::get_lightmap_a() const {
	return lightmap_a;
}

void SmokeMaterial3D::set_lightmap_b(const Ref<Texture2D> &p_texture) {
	lightmap_b = p_texture;
	_set_param("lightmap_b", _texture_rid(p_texture));
}

Ref<Texture2D> SmokeMaterial3D::get_lightmap_b() const {
	return lightmap_b;
}

void SmokeMaterial3D::set_albedo(const Color &p_albedo) {
	albedo = p_albedo;
	_set_param("albedo", albedo);
}

Color SmokeMaterial3D::get_albedo() const {
	return albedo;
}

void SmokeMaterial3D::set_emission_ramp(const Ref<Texture2D> &p_texture) {
	emission_ramp = p_texture;
	_set_param("emission_ramp", _texture_rid(p_texture));
}

Ref<Texture2D> SmokeMaterial3D::get_emission_ramp() const {
	return emission_ramp;
}

void SmokeMaterial3D::set_emission_energy(float p_energy) {
	emission_energy = MAX(p_energy, 0.0f);
	_set_param("emission_energy", emission_energy);
}

float SmokeMaterial3D::get_emission_energy() const {
	return emission_energy;
}

void SmokeMaterial3D::set_flipbook_h_frames(int p_frames) {
	flipbook_h_frames = MAX(p_frames, 1);
	_set_param("flipbook_h_frames", flipbook_h_frames);
}

int SmokeMaterial3D::get_flipbook_h_frames() const {
	return flipbook_h_frames;
}

void SmokeMaterial3D::set_flipbook_v_frames(int p_frames) {
	flipbook_v_frames = MAX(p_frames, 1);
	_set_param("flipbook_v_frames", flipbook_v_frames);
}

int SmokeMaterial3D::get_flipbook_v_frames() const {
	return flipbook_v_frames;
}

void SmokeMaterial3D::set_flipbook_loop(bool p_loop) {
	flipbook_loop = p_loop;
	_set_param("flipbook_loop", flipbook_loop);
}

bool SmokeMaterial3D::get_flipbook_loop() const {
	return flipbook_loop;
}

void SmokeMaterial3D::set_frame_blending(bool p_enable) {
	frame_blending = p_enable;
	_set_param("frame_blending", frame_blending);
}

bool SmokeMaterial3D::get_frame_blending() const {
	return frame_blending;
}

void SmokeMaterial3D::set_billboard(bool p_enable) {
	billboard = p_enable;
	_shader_changed();
}

bool SmokeMaterial3D::get_billboard() const {
	return billboard;
}

void SmokeMaterial3D::set_half_resolution(bool p_enable) {
	half_resolution = p_enable;
	_shader_changed();
}

bool SmokeMaterial3D::get_half_resolution() const {
	return half_resolution;
}

void SmokeMaterial3D::set_soft_particles_distance(float p_distance) {
	soft_particles_distance = MAX(p_distance, 0.0f);
	_set_param("soft_particles_distance", soft_particles_distance);
	_shader_changed();
}

float SmokeMaterial3D::get_soft_particles_distance() const {
	return soft_particles_distance;
}

Shader::Mode SmokeMaterial3D::get_shader_mode() const {
	return Shader::MODE_SPATIAL;
}

RID SmokeMaterial3D::get_shader_rid() const {
	const int index = _shader_index();
	_update_shader(index);
	return shaders[index];
}

RID SmokeMaterial3D::get_rid() const {
	const int index = _shader_index();
	_update_shader(index);
	if (shader_set != index) {
		RS::get_singleton()->material_set_shader(_get_material(), shaders[index]);
		shader_set = index;
	}
	return _get_material();
}

void SmokeMaterial3D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_lightmap_a", "texture"), &SmokeMaterial3D::set_lightmap_a);
	ClassDB::bind_method(D_METHOD("get_lightmap_a"), &SmokeMaterial3D::get_lightmap_a);
	ClassDB::bind_method(D_METHOD("set_lightmap_b", "texture"), &SmokeMaterial3D::set_lightmap_b);
	ClassDB::bind_method(D_METHOD("get_lightmap_b"), &SmokeMaterial3D::get_lightmap_b);
	ClassDB::bind_method(D_METHOD("set_albedo", "albedo"), &SmokeMaterial3D::set_albedo);
	ClassDB::bind_method(D_METHOD("get_albedo"), &SmokeMaterial3D::get_albedo);
	ClassDB::bind_method(D_METHOD("set_emission_ramp", "texture"), &SmokeMaterial3D::set_emission_ramp);
	ClassDB::bind_method(D_METHOD("get_emission_ramp"), &SmokeMaterial3D::get_emission_ramp);
	ClassDB::bind_method(D_METHOD("set_emission_energy", "energy"), &SmokeMaterial3D::set_emission_energy);
	ClassDB::bind_method(D_METHOD("get_emission_energy"), &SmokeMaterial3D::get_emission_energy);
	ClassDB::bind_method(D_METHOD("set_flipbook_h_frames", "frames"), &SmokeMaterial3D::set_flipbook_h_frames);
	ClassDB::bind_method(D_METHOD("get_flipbook_h_frames"), &SmokeMaterial3D::get_flipbook_h_frames);
	ClassDB::bind_method(D_METHOD("set_flipbook_v_frames", "frames"), &SmokeMaterial3D::set_flipbook_v_frames);
	ClassDB::bind_method(D_METHOD("get_flipbook_v_frames"), &SmokeMaterial3D::get_flipbook_v_frames);
	ClassDB::bind_method(D_METHOD("set_flipbook_loop", "loop"), &SmokeMaterial3D::set_flipbook_loop);
	ClassDB::bind_method(D_METHOD("get_flipbook_loop"), &SmokeMaterial3D::get_flipbook_loop);
	ClassDB::bind_method(D_METHOD("set_frame_blending", "enable"), &SmokeMaterial3D::set_frame_blending);
	ClassDB::bind_method(D_METHOD("get_frame_blending"), &SmokeMaterial3D::get_frame_blending);
	ClassDB::bind_method(D_METHOD("set_billboard", "enable"), &SmokeMaterial3D::set_billboard);
	ClassDB::bind_method(D_METHOD("get_billboard"), &SmokeMaterial3D::get_billboard);
	ClassDB::bind_method(D_METHOD("set_half_resolution", "enable"), &SmokeMaterial3D::set_half_resolution);
	ClassDB::bind_method(D_METHOD("get_half_resolution"), &SmokeMaterial3D::get_half_resolution);
	ClassDB::bind_method(D_METHOD("set_soft_particles_distance", "distance"), &SmokeMaterial3D::set_soft_particles_distance);
	ClassDB::bind_method(D_METHOD("get_soft_particles_distance"), &SmokeMaterial3D::get_soft_particles_distance);

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "lightmap_a", PROPERTY_HINT_RESOURCE_TYPE, Texture2D::get_class_static()), "set_lightmap_a", "get_lightmap_a");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "lightmap_b", PROPERTY_HINT_RESOURCE_TYPE, Texture2D::get_class_static()), "set_lightmap_b", "get_lightmap_b");
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "albedo"), "set_albedo", "get_albedo");
	ADD_GROUP("Emission", "emission_");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "emission_ramp", PROPERTY_HINT_RESOURCE_TYPE, Texture2D::get_class_static()), "set_emission_ramp", "get_emission_ramp");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "emission_energy", PROPERTY_HINT_RANGE, "0,64,0.01,or_greater"), "set_emission_energy", "get_emission_energy");
	ADD_GROUP("Flipbook", "");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "flipbook_h_frames", PROPERTY_HINT_RANGE, "1,128,1"), "set_flipbook_h_frames", "get_flipbook_h_frames");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "flipbook_v_frames", PROPERTY_HINT_RANGE, "1,128,1"), "set_flipbook_v_frames", "get_flipbook_v_frames");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "flipbook_loop"), "set_flipbook_loop", "get_flipbook_loop");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "frame_blending"), "set_frame_blending", "get_frame_blending");
	ADD_GROUP("", "");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "billboard"), "set_billboard", "get_billboard");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "half_resolution"), "set_half_resolution", "get_half_resolution");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "soft_particles_distance", PROPERTY_HINT_RANGE, "0,64,0.01,or_greater,suffix:m"), "set_soft_particles_distance", "get_soft_particles_distance");
}

SmokeMaterial3D::SmokeMaterial3D() {
	_set_material(RS::get_singleton()->material_create());
	set_albedo(albedo);
	set_emission_energy(emission_energy);
	set_flipbook_h_frames(flipbook_h_frames);
	set_flipbook_v_frames(flipbook_v_frames);
	set_flipbook_loop(flipbook_loop);
	set_frame_blending(frame_blending);
	_set_param("soft_particles_distance", soft_particles_distance);
}

SmokeMaterial3D::~SmokeMaterial3D() {
	if (RenderingServer::get_singleton()) {
		RS::get_singleton()->material_set_shader(_get_material(), RID());
	}
}
