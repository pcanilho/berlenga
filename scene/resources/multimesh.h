/**************************************************************************/
/*  multimesh.h                                                           */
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

#include "scene/resources/baked_bone_animation.h"
#include "scene/resources/mesh.h"
#include "servers/rendering/rendering_server_enums.h"

class MultiMesh : public Resource {
	GDCLASS(MultiMesh, Resource);
	RES_BASE_EXTENSION("multimesh");

public:
	enum TransformFormat {
		TRANSFORM_2D = RSE::MULTIMESH_TRANSFORM_2D,
		TRANSFORM_3D = RSE::MULTIMESH_TRANSFORM_3D
	};

	enum PhysicsInterpolationQuality {
		INTERP_QUALITY_FAST,
		INTERP_QUALITY_HIGH,
	};

private:
	Ref<Mesh> mesh;
	RID multimesh;
	TransformFormat transform_format = TRANSFORM_2D;
	AABB custom_aabb;
	bool use_colors = false;
	bool use_custom_data = false;
	bool rt_merged = false; // RenderingServer.multimesh_set_rt_merged, kept with the resource.
	int instance_count = 0;
	int visible_instance_count = -1;
	int bones_per_instance = 1;
	uint32_t records_version = 0; // get_records_version().
	PhysicsInterpolationQuality _physics_interpolation_quality = INTERP_QUALITY_FAST;

	// Animated crowds (docs/ideas/mobile-animated-crowds.md): each animated instance is bone_count records, written
	// on the GPU every frame from its clip, rate, offset and blend.
	Ref<BakedBoneAnimation> baked_animation;
	PackedFloat32Array animated_instances; // 24 floats per instance, as RenderingServer.multimesh_set_animated_instances().
	PackedFloat32Array animated_previous; // Placements of the step before, 12 floats each. Empty until advance_animated_instances().
	float animated_fraction = 1.0;
	float animation_speed = 1.0;
	bool animated_instances_dirty = false;
	void _baked_animation_changed();
	// Cards for its far figures (docs/ideas/crowd-impostors.md), in a MultiMesh of its own that the server fills.
	Ref<Resource> impostor;
	float impostor_pixels = -1.0; // The project's.
	bool impostor_fade = true;
	RID impostor_cards;
	int impostor_cards_count = 0;
	void _update_impostor();
	void _impostor_changed();
	void _queue_animated_instances();
	void _flush_animated_instances();

protected:
	static void _bind_methods();
	void _validate_property(PropertyInfo &p_property) const;

#ifndef DISABLE_DEPRECATED
	// Kept for compatibility from 3.x to 4.0.
	void _set_transform_array(const Vector<Vector3> &p_array);
	Vector<Vector3> _get_transform_array() const;

	void _set_transform_2d_array(const Vector<Vector2> &p_array);
	Vector<Vector2> _get_transform_2d_array() const;

	void _set_color_array(const Vector<Color> &p_array);
	Vector<Color> _get_color_array() const;

	void _set_custom_data_array(const Vector<Color> &p_array);
	Vector<Color> _get_custom_data_array() const;
#endif
	void set_buffer(const Vector<float> &p_buffer);
	Vector<float> get_buffer() const;

	void set_buffer_interpolated(const Vector<float> &p_buffer_curr, const Vector<float> &p_buffer_prev);

public:
	void set_mesh(const Ref<Mesh> &p_mesh);
	Ref<Mesh> get_mesh() const;

	void set_use_colors(bool p_enable);
	bool is_using_colors() const;

	void set_use_custom_data(bool p_enable);
	bool is_using_custom_data() const;
	void set_rt_merged(bool p_enable);
	bool is_rt_merged() const { return rt_merged; }

	void set_transform_format(TransformFormat p_transform_format);
	TransformFormat get_transform_format() const;

	void set_instance_count(int p_count);
	int get_instance_count() const;

	void set_visible_instance_count(int p_count);
	int get_visible_instance_count() const;

	void set_bones_per_instance(int p_bones);
	int get_bones_per_instance() const;

	// Changes whenever an instance's transform or custom data is set through this resource. Reading one back waits for the
	// render thread, so whoever keeps a copy compares this instead.
	uint32_t get_records_version() const { return records_version; }

	void set_physics_interpolation_quality(PhysicsInterpolationQuality p_quality);
	PhysicsInterpolationQuality get_physics_interpolation_quality() const { return _physics_interpolation_quality; }

	void set_instance_transform(int p_instance, const Transform3D &p_transform);
	void set_instance_transform_2d(int p_instance, const Transform2D &p_transform);
	Transform3D get_instance_transform(int p_instance) const;
	Transform2D get_instance_transform_2d(int p_instance) const;

	void set_instance_color(int p_instance, const Color &p_color);
	Color get_instance_color(int p_instance) const;

	void set_instance_custom_data(int p_instance, const Color &p_custom_data);
	Color get_instance_custom_data(int p_instance) const;

	void reset_instance_physics_interpolation(int p_instance);
	void reset_instances_physics_interpolation();

	void set_physics_interpolated(bool p_interpolated);

	void set_baked_animation(const Ref<BakedBoneAnimation> &p_animation);
	Ref<BakedBoneAnimation> get_baked_animation() const { return baked_animation; }
	void set_animated_instance_count(int p_count);
	int get_animated_instance_count() const { return animated_instances.size() / 24; }
	void set_animated_instance(int p_instance, const Transform3D &p_transform, int p_clip, float p_offset = 0.0, float p_rate = 1.0, int p_blend_clip = -1, float p_blend = 0.0);
	void set_animated_instance_transform(int p_instance, const Transform3D &p_transform);
	Transform3D get_animated_instance_transform(int p_instance) const;
	void advance_animated_instances();
	void reset_animated_instance_interpolation(int p_instance);
	void reset_animated_instances_interpolation();
	void set_animated_instances_fraction(float p_fraction);
	float get_animated_instances_fraction() const { return animated_fraction; }
	Transform3D get_animated_instance_drawn_transform(int p_instance) const;
	void set_animated_instance_color(int p_instance, const Color &p_color);
	void set_animated_instance_custom_data(int p_instance, const Color &p_custom_data);
	float get_animated_instance_clip_time(int p_instance) const;
	int get_animated_instance_clip(int p_instance) const;
	Transform3D get_animated_instance_root_motion(int p_instance, double p_from, double p_to) const;
	void apply_root_motion(double p_from, double p_to);
	void set_animated_instances_buffer(const PackedFloat32Array &p_buffer);
	PackedFloat32Array get_animated_instances_buffer() const { return animated_instances; }
	void set_animation_time(double p_time);
	double get_animation_time() const;
	void set_animation_speed(float p_speed);
	float get_animation_speed() const { return animation_speed; }

	void set_impostor(const Ref<Resource> &p_impostor);
	Ref<Resource> get_impostor() const { return impostor; }
	void set_impostor_pixels(float p_pixels);
	float get_impostor_pixels() const { return impostor_pixels; }
	void set_impostor_fade(bool p_enable);
	bool is_impostor_fade() const { return impostor_fade; }
	float get_impostor_distance() const;

	void set_custom_aabb(const AABB &p_custom);
	AABB get_custom_aabb() const;

	virtual AABB get_aabb() const;

	virtual RID get_rid() const override;

	MultiMesh();
	~MultiMesh();
};

VARIANT_ENUM_CAST(MultiMesh::TransformFormat);
VARIANT_ENUM_CAST(MultiMesh::PhysicsInterpolationQuality);
