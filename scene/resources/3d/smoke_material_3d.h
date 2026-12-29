/**************************************************************************/
/*  smoke_material_3d.h                                                   */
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

#pragma once

#include "core/os/mutex.h"
#include "scene/resources/material.h"
#include "scene/resources/texture.h"

// A six-way lit smoke and fire flipbook (docs/ideas/smoke-shadows-six-way.md): two lightmaps hold the light the smoke
// receives from right, top and back (A, with its opacity in alpha) and from left, bottom and front (B, with its
// emission in alpha), the layout EmberGen, Houdini and Unity's VFX Graph use. Lit by every light and the sky in their
// direction on the Forward+ and Mobile renderers; premultiplied, so fire adds and smoke covers in one sorted pass.
class SmokeMaterial3D : public Material {
	GDCLASS(SmokeMaterial3D, Material);

	Ref<Texture2D> lightmap_a;
	Ref<Texture2D> lightmap_b;
	Color albedo = Color(1, 1, 1, 1);
	Ref<Texture2D> emission_ramp;
	float emission_energy = 1.0f;
	int flipbook_h_frames = 1;
	int flipbook_v_frames = 1;
	bool flipbook_loop = false;
	bool frame_blending = true;
	bool billboard = true;
	bool half_resolution = false;
	float soft_particles_distance = 0.0f;

	// The shader per (billboard, soft particles).
	static Mutex shader_mutex;
	static RID shaders[8];
	int _shader_index() const { return (billboard ? 1 : 0) | (soft_particles_distance > 0.0f ? 2 : 0) | (half_resolution ? 4 : 0); }
	static void _update_shader(int p_index);
	mutable int shader_set = -1;
	void _set_param(const StringName &p_name, const Variant &p_value);
	void _shader_changed();

protected:
	static void _bind_methods();

public:
	void set_lightmap_a(const Ref<Texture2D> &p_texture);
	Ref<Texture2D> get_lightmap_a() const;
	void set_lightmap_b(const Ref<Texture2D> &p_texture);
	Ref<Texture2D> get_lightmap_b() const;
	void set_albedo(const Color &p_albedo);
	Color get_albedo() const;
	void set_emission_ramp(const Ref<Texture2D> &p_texture);
	Ref<Texture2D> get_emission_ramp() const;
	void set_emission_energy(float p_energy);
	float get_emission_energy() const;
	void set_flipbook_h_frames(int p_frames);
	int get_flipbook_h_frames() const;
	void set_flipbook_v_frames(int p_frames);
	int get_flipbook_v_frames() const;
	void set_flipbook_loop(bool p_loop);
	bool get_flipbook_loop() const;
	void set_frame_blending(bool p_enable);
	bool get_frame_blending() const;
	void set_billboard(bool p_enable);
	bool get_billboard() const;
	void set_half_resolution(bool p_enable);
	bool get_half_resolution() const;
	void set_soft_particles_distance(float p_distance);
	float get_soft_particles_distance() const;

	virtual Shader::Mode get_shader_mode() const override;
	virtual RID get_shader_rid() const override;
	virtual RID get_rid() const override;

	static void cleanup_shader();

	SmokeMaterial3D();
	virtual ~SmokeMaterial3D();
};
