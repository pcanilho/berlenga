/**************************************************************************/
/*  multimesh.cpp                                                         */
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

#include "multimesh.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "servers/rendering/rendering_server.h"
#include "servers/rendering/storage/multimesh_pose_schedule.h"

#ifndef _3D_DISABLED
#include "scene/resources/3d/animated_impostor.h"
#endif

#ifndef DISABLE_DEPRECATED
// Kept for compatibility from 3.x to 4.0.

void MultiMesh::_set_transform_array(const Vector<Vector3> &p_array) {
	if (transform_format != TRANSFORM_3D) {
		return;
	}

	const Vector<Vector3> &xforms = p_array;
	int len = xforms.size();
	ERR_FAIL_COND((len / 4) != instance_count);
	if (len == 0) {
		return;
	}

	const Vector3 *r = xforms.ptr();

	for (int i = 0; i < len / 4; i++) {
		Transform3D t;
		t.basis[0] = r[i * 4 + 0];
		t.basis[1] = r[i * 4 + 1];
		t.basis[2] = r[i * 4 + 2];
		t.origin = r[i * 4 + 3];

		set_instance_transform(i, t);
	}
}

Vector<Vector3> MultiMesh::_get_transform_array() const {
	if (transform_format != TRANSFORM_3D) {
		return Vector<Vector3>();
	}

	if (instance_count == 0) {
		return Vector<Vector3>();
	}

	Vector<Vector3> xforms;
	xforms.resize(instance_count * 4);

	Vector3 *w = xforms.ptrw();

	for (int i = 0; i < instance_count; i++) {
		Transform3D t = get_instance_transform(i);
		w[i * 4 + 0] = t.basis[0];
		w[i * 4 + 1] = t.basis[1];
		w[i * 4 + 2] = t.basis[2];
		w[i * 4 + 3] = t.origin;
	}

	return xforms;
}

void MultiMesh::_set_transform_2d_array(const Vector<Vector2> &p_array) {
	if (transform_format != TRANSFORM_2D) {
		return;
	}

	const Vector<Vector2> &xforms = p_array;
	int len = xforms.size();
	ERR_FAIL_COND((len / 3) != instance_count);
	if (len == 0) {
		return;
	}

	const Vector2 *r = xforms.ptr();

	for (int i = 0; i < len / 3; i++) {
		Transform2D t;
		t.columns[0] = r[i * 3 + 0];
		t.columns[1] = r[i * 3 + 1];
		t.columns[2] = r[i * 3 + 2];

		set_instance_transform_2d(i, t);
	}
}

Vector<Vector2> MultiMesh::_get_transform_2d_array() const {
	if (transform_format != TRANSFORM_2D) {
		return Vector<Vector2>();
	}

	if (instance_count == 0) {
		return Vector<Vector2>();
	}

	Vector<Vector2> xforms;
	xforms.resize(instance_count * 3);

	Vector2 *w = xforms.ptrw();

	for (int i = 0; i < instance_count; i++) {
		Transform2D t = get_instance_transform_2d(i);
		w[i * 3 + 0] = t.columns[0];
		w[i * 3 + 1] = t.columns[1];
		w[i * 3 + 2] = t.columns[2];
	}

	return xforms;
}

void MultiMesh::_set_color_array(const Vector<Color> &p_array) {
	const Vector<Color> &colors = p_array;
	int len = colors.size();
	if (len == 0) {
		return;
	}
	ERR_FAIL_COND(len != instance_count);

	const Color *r = colors.ptr();

	for (int i = 0; i < len; i++) {
		set_instance_color(i, r[i]);
	}
}

Vector<Color> MultiMesh::_get_color_array() const {
	if (instance_count == 0 || !use_colors) {
		return Vector<Color>();
	}

	Vector<Color> colors;
	colors.resize(instance_count);

	for (int i = 0; i < instance_count; i++) {
		colors.set(i, get_instance_color(i));
	}

	return colors;
}

void MultiMesh::_set_custom_data_array(const Vector<Color> &p_array) {
	const Vector<Color> &custom_datas = p_array;
	int len = custom_datas.size();
	if (len == 0) {
		return;
	}
	ERR_FAIL_COND(len != instance_count);

	const Color *r = custom_datas.ptr();

	for (int i = 0; i < len; i++) {
		set_instance_custom_data(i, r[i]);
	}
}

Vector<Color> MultiMesh::_get_custom_data_array() const {
	if (instance_count == 0 || !use_custom_data) {
		return Vector<Color>();
	}

	Vector<Color> custom_datas;
	custom_datas.resize(instance_count);

	for (int i = 0; i < instance_count; i++) {
		custom_datas.set(i, get_instance_custom_data(i));
	}

	return custom_datas;
}
#endif // DISABLE_DEPRECATED

void MultiMesh::set_buffer(const Vector<float> &p_buffer) {
	if (instance_count == 0) {
		return;
	}

	uint32_t stride = transform_format == TRANSFORM_2D ? 8 : 12;
	stride += use_colors ? 4 : 0;
	stride += use_custom_data ? 4 : 0;
	ERR_FAIL_COND_MSG(stride * instance_count != p_buffer.size(), "Cannot set a buffer on a Multimesh that is a different size from the Multimesh's existing buffer.");

	records_version++;
	RS::get_singleton()->multimesh_set_buffer(multimesh, p_buffer);
}

Vector<float> MultiMesh::get_buffer() const {
	return RS::get_singleton()->multimesh_get_buffer(multimesh);
}

void MultiMesh::set_buffer_interpolated(const Vector<float> &p_buffer_curr, const Vector<float> &p_buffer_prev) {
	records_version++;
	RS::get_singleton()->multimesh_set_buffer_interpolated(multimesh, p_buffer_curr, p_buffer_prev);
}

void MultiMesh::set_mesh(const Ref<Mesh> &p_mesh) {
	mesh = p_mesh;
	if (mesh.is_valid()) {
		RenderingServer::get_singleton()->multimesh_set_mesh(multimesh, mesh->get_rid());
	} else {
		RenderingServer::get_singleton()->multimesh_set_mesh(multimesh, RID());
	}
	_update_impostor(); // The baked animation's own is of one mesh.
}

Ref<Mesh> MultiMesh::get_mesh() const {
	return mesh;
}

void MultiMesh::set_instance_count(int p_count) {
	ERR_FAIL_COND(p_count < 0);
	RenderingServer::get_singleton()->multimesh_allocate_data(multimesh, p_count, RSE::MultimeshTransformFormat(transform_format), use_colors, use_custom_data);
	records_version++;
	instance_count = p_count;
}

int MultiMesh::get_instance_count() const {
	return instance_count;
}

void MultiMesh::set_visible_instance_count(int p_count) {
	ERR_FAIL_COND(p_count < -1);
	ERR_FAIL_COND(p_count > instance_count);
	RenderingServer::get_singleton()->multimesh_set_visible_instances(multimesh, p_count);
	visible_instance_count = p_count;
	if (impostor_cards.is_valid()) {
		RenderingServer::get_singleton()->multimesh_set_visible_instances(impostor_cards, p_count < 0 ? -1 : MIN(Math::division_round_up(p_count, bones_per_instance), impostor_cards_count));
	}
}

int MultiMesh::get_visible_instance_count() const {
	return visible_instance_count;
}

void MultiMesh::set_bones_per_instance(int p_bones) {
	ERR_FAIL_COND_MSG(p_bones < 1 || p_bones > 255, "A MultiMesh instance takes 1 to 255 bones.");
	RenderingServer::get_singleton()->multimesh_set_bones_per_instance(multimesh, p_bones);
	bones_per_instance = p_bones;
}

int MultiMesh::get_bones_per_instance() const {
	return bones_per_instance;
}

void MultiMesh::set_physics_interpolation_quality(PhysicsInterpolationQuality p_quality) {
	_physics_interpolation_quality = p_quality;
	RenderingServer::get_singleton()->multimesh_set_physics_interpolation_quality(multimesh, (RSE::MultimeshPhysicsInterpolationQuality)p_quality);
}

void MultiMesh::set_instance_transform(int p_instance, const Transform3D &p_transform) {
	ERR_FAIL_INDEX_MSG(p_instance, instance_count, "Instance index out of bounds. Instance index must be less than `instance_count` and greater than or equal to zero.");
	ERR_FAIL_COND_MSG(transform_format == TRANSFORM_2D, "Can't set Transform3D on a Multimesh configured to use Transform2D. Ensure that you have set the `transform_format` to `TRANSFORM_3D`.");
	records_version++;
	RenderingServer::get_singleton()->multimesh_instance_set_transform(multimesh, p_instance, p_transform);
}

void MultiMesh::set_instance_transform_2d(int p_instance, const Transform2D &p_transform) {
	ERR_FAIL_INDEX_MSG(p_instance, instance_count, "Instance index out of bounds. Instance index must be less than `instance_count` and greater than or equal to zero.");
	ERR_FAIL_COND_MSG(transform_format == TRANSFORM_3D, "Can't set Transform2D on a Multimesh configured to use Transform3D. Ensure that you have set the `transform_format` to `TRANSFORM_2D`.");
	records_version++;
	RenderingServer::get_singleton()->multimesh_instance_set_transform_2d(multimesh, p_instance, p_transform);
	emit_changed();
}

Transform3D MultiMesh::get_instance_transform(int p_instance) const {
	ERR_FAIL_INDEX_V_MSG(p_instance, instance_count, Transform3D(), "Instance index out of bounds. Instance index must be less than `instance_count` and greater than or equal to zero.");
	ERR_FAIL_COND_V_MSG(transform_format == TRANSFORM_2D, Transform3D(), "Can't get Transform3D on a Multimesh configured to use Transform2D. Ensure that you have set the `transform_format` to `TRANSFORM_3D`.");
	return RenderingServer::get_singleton()->multimesh_instance_get_transform(multimesh, p_instance);
}

Transform2D MultiMesh::get_instance_transform_2d(int p_instance) const {
	ERR_FAIL_INDEX_V_MSG(p_instance, instance_count, Transform2D(), "Instance index out of bounds. Instance index must be less than `instance_count` and greater than or equal to zero.");
	ERR_FAIL_COND_V_MSG(transform_format == TRANSFORM_3D, Transform2D(), "Can't get Transform2D on a Multimesh configured to use Transform3D. Ensure that you have set the `transform_format` to `TRANSFORM_2D`.");
	return RenderingServer::get_singleton()->multimesh_instance_get_transform_2d(multimesh, p_instance);
}

void MultiMesh::set_instance_color(int p_instance, const Color &p_color) {
	ERR_FAIL_INDEX_MSG(p_instance, instance_count, "Instance index out of bounds. Instance index must be less than `instance_count` and greater than or equal to zero.");
	ERR_FAIL_COND_MSG(!use_colors, "Can't set instance color on a Multimesh that isn't using colors. Ensure that you have `use_colors` property of this Multimesh set to `true`.");
	RenderingServer::get_singleton()->multimesh_instance_set_color(multimesh, p_instance, p_color);
}

Color MultiMesh::get_instance_color(int p_instance) const {
	ERR_FAIL_INDEX_V_MSG(p_instance, instance_count, Color(), "Instance index out of bounds. Instance index must be less than `instance_count` and greater than or equal to zero.");
	ERR_FAIL_COND_V_MSG(!use_colors, Color(), "Can't get instance color on a Multimesh that isn't using colors. Ensure that you have `use_colors` property of this Multimesh set to `true`.");
	return RenderingServer::get_singleton()->multimesh_instance_get_color(multimesh, p_instance);
}

void MultiMesh::set_instance_custom_data(int p_instance, const Color &p_custom_data) {
	ERR_FAIL_INDEX_MSG(p_instance, instance_count, "Instance index out of bounds. Instance index must be less than `instance_count` and greater than or equal to zero.");
	ERR_FAIL_COND_MSG(!use_custom_data, "Can't get instance custom data on a Multimesh that isn't using custom data. Ensure that you have `use_custom_data` property of this Multimesh set to `true`.");
	records_version++;
	RenderingServer::get_singleton()->multimesh_instance_set_custom_data(multimesh, p_instance, p_custom_data);
}

Color MultiMesh::get_instance_custom_data(int p_instance) const {
	ERR_FAIL_INDEX_V_MSG(p_instance, instance_count, Color(), "Instance index out of bounds. Instance index must be less than `instance_count` and greater than or equal to zero.");
	ERR_FAIL_COND_V_MSG(!use_custom_data, Color(), "Can't get instance custom data on a Multimesh that isn't using custom data. Ensure that you have `use_custom_data` property of this Multimesh set to `true`.");
	return RenderingServer::get_singleton()->multimesh_instance_get_custom_data(multimesh, p_instance);
}

void MultiMesh::reset_instance_physics_interpolation(int p_instance) {
	ERR_FAIL_INDEX_MSG(p_instance, instance_count, "Instance index out of bounds. Instance index must be less than `instance_count` and greater than or equal to zero.");
	RenderingServer::get_singleton()->multimesh_instance_reset_physics_interpolation(multimesh, p_instance);
}

void MultiMesh::reset_instances_physics_interpolation() {
	RenderingServer::get_singleton()->multimesh_instances_reset_physics_interpolation(multimesh);
}

void MultiMesh::set_physics_interpolated(bool p_interpolated) {
	RenderingServer::get_singleton()->multimesh_set_physics_interpolated(multimesh, p_interpolated);
}

void MultiMesh::set_custom_aabb(const AABB &p_custom) {
	custom_aabb = p_custom;
	RS::get_singleton()->multimesh_set_custom_aabb(multimesh, custom_aabb);
	emit_changed();
}

AABB MultiMesh::get_custom_aabb() const {
	return custom_aabb;
}

AABB MultiMesh::get_aabb() const {
	return RenderingServer::get_singleton()->multimesh_get_aabb(multimesh);
}

/* Animated crowds (docs/ideas/mobile-animated-crowds.md) */

void MultiMesh::set_baked_animation(const Ref<BakedBoneAnimation> &p_animation) {
	if (baked_animation == p_animation) {
		return;
	}
	if (baked_animation.is_valid()) {
		baked_animation->disconnect_changed(callable_mp(this, &MultiMesh::_baked_animation_changed));
	}
	baked_animation = p_animation;
	if (baked_animation.is_valid()) {
		baked_animation->connect_changed(callable_mp(this, &MultiMesh::_baked_animation_changed));
	}
	_baked_animation_changed();
}

void MultiMesh::_baked_animation_changed() {
	RenderingServer *rs = RenderingServer::get_singleton();
	if (baked_animation.is_null() || baked_animation->get_bone_count() == 0) {
		rs->multimesh_set_baked_animation(multimesh, 0, Vector<float>(), Vector<float>(), AABB());
		_update_impostor();
		return;
	}
	rs->multimesh_set_baked_animation(multimesh, baked_animation->get_bone_count(), baked_animation->get_frames(), baked_animation->get_clips(), baked_animation->get_bounds());
	rs->multimesh_set_animation_speed(multimesh, animation_speed);
	rs->multimesh_set_animated_instances_fraction(multimesh, animated_fraction);
	if (get_animated_instance_count() > 0) {
		// The records follow the skeleton's bone count.
		set_animated_instance_count(get_animated_instance_count());
	}
	_update_impostor();
}

/* Far figures as cards (docs/ideas/crowd-impostors.md) */

void MultiMesh::_impostor_changed() {
	_update_impostor();
}

void MultiMesh::set_impostor(const Ref<Resource> &p_impostor) {
	if (impostor == p_impostor) {
		return;
	}
	if (impostor.is_valid()) {
		impostor->disconnect_changed(callable_mp(this, &MultiMesh::_impostor_changed));
	}
	impostor = p_impostor;
	if (impostor.is_valid()) {
		impostor->connect_changed(callable_mp(this, &MultiMesh::_impostor_changed));
	}
	_update_impostor();
}

void MultiMesh::set_impostor_pixels(float p_pixels) {
	impostor_pixels = p_pixels < 0.0f ? -1.0f : p_pixels;
	_update_impostor();
}

void MultiMesh::set_impostor_fade(bool p_enable) {
	impostor_fade = p_enable;
	_update_impostor();
}

float MultiMesh::get_impostor_distance() const {
	return impostor_cards.is_valid() ? RenderingServer::get_singleton()->multimesh_get_impostor_distance(multimesh) : -1.0f;
}

// Its own impostor, or its animation's where that one shows this mesh. The cards are a MultiMesh of a record a figure,
// which the server fills from the animated instances.
void MultiMesh::_update_impostor() {
#ifndef _3D_DISABLED
	RenderingServer *rs = RenderingServer::get_singleton();
	Ref<AnimatedImpostor> used = impostor;
	if (baked_animation.is_null() || baked_animation->get_bone_count() == 0) {
		used.unref();
	} else if (impostor.is_null()) {
		used = baked_animation->get_impostor();
		if (used.is_valid() && !used->is_made_for(mesh)) {
			used.unref();
		}
	}
	const int count = get_animated_instance_count();
	if (used.is_valid() && used->is_baked() && used->get_clip_poses().size() != baked_animation->get_clip_count() * 2) {
		WARN_PRINT(vformat("The impostor holds poses of %d clips and the baked animation has %d: bake it again. Until then far figures stay meshes.", used->get_clip_poses().size() / 2, baked_animation->get_clip_count()));
		used.unref();
	}
	if (used.is_null() || !used->is_baked() || impostor_pixels == 0.0f || count == 0) {
		if (impostor_cards.is_valid()) {
			rs->multimesh_set_impostor(multimesh, RID(), PackedInt32Array(), 0.0f, 0.0f, false);
			rs->free_rid(impostor_cards);
			impostor_cards = RID();
			impostor_cards_count = 0;
		}
		return;
	}
	if (impostor_cards.is_null()) {
		impostor_cards = rs->multimesh_create();
	}
	if (impostor_cards_count != count) {
		rs->multimesh_allocate_data(impostor_cards, count, RSE::MULTIMESH_TRANSFORM_3D, true, true);
		impostor_cards_count = count;
		set_visible_instance_count(visible_instance_count);
	}
	rs->multimesh_set_mesh(impostor_cards, used->get_card_mesh()->get_rid());
	rs->multimesh_set_impostor(multimesh, impostor_cards, used->get_clip_poses(), impostor_pixels, MAX(float(used->get_bounds().size.y), 1e-3f), impostor_fade);
#endif // _3D_DISABLED
}

// One record per bone per instance (instance bones), in the format the GPU pass writes.
void MultiMesh::set_animated_instance_count(int p_count) {
	ERR_FAIL_COND(p_count < 0);
	ERR_FAIL_COND_MSG(baked_animation.is_null() || baked_animation->get_bone_count() == 0, "Set a baked animation first.");
	const int bones = baked_animation->get_bone_count();
	const int old = get_animated_instance_count();
	animated_instances.resize(p_count * 24);
	float *w = animated_instances.ptrw();
	for (int i = old; i < p_count; i++) {
		float *r = w + i * 24;
		const float init[24] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 1, 0 };
		memcpy(r, init, sizeof(init));
	}
	if (!animated_previous.is_empty()) {
		animated_previous.resize_initialized(p_count * 12); // New ones come from nowhere: they jump to where they start.
	}
	if (instance_count != p_count * bones || transform_format != TRANSFORM_3D || !use_colors || !use_custom_data || bones_per_instance != bones) {
		set_instance_count(0);
		set_transform_format(TRANSFORM_3D);
		set_use_colors(true);
		set_use_custom_data(true);
		set_bones_per_instance(bones);
		set_instance_count(p_count * bones);
	}
	_update_impostor();
	_queue_animated_instances();
}

void MultiMesh::set_animated_instance(int p_instance, const Transform3D &p_transform, int p_clip, float p_offset, float p_rate, int p_blend_clip, float p_blend) {
	ERR_FAIL_INDEX(p_instance, get_animated_instance_count());
	const int clips = baked_animation.is_valid() ? baked_animation->get_clip_count() : 0;
	ERR_FAIL_INDEX(p_clip, clips);
	const int blend_clip = p_blend_clip < 0 ? p_clip : p_blend_clip;
	ERR_FAIL_INDEX(blend_clip, clips);
	set_animated_instance_transform(p_instance, p_transform);
	float *r = animated_instances.ptrw() + p_instance * 24 + 20;
	r[0] = float(p_clip + 4096 * blend_clip);
	r[1] = CLAMP(p_blend, 0.0f, 1.0f);
	r[2] = p_rate;
	r[3] = p_offset;
	_queue_animated_instances();
}

void MultiMesh::set_animated_instance_transform(int p_instance, const Transform3D &p_transform) {
	ERR_FAIL_INDEX(p_instance, get_animated_instance_count());
	float *r = animated_instances.ptrw() + p_instance * 24;
	for (int row = 0; row < 3; row++) {
		r[row * 4 + 0] = p_transform.basis.rows[row].x;
		r[row * 4 + 1] = p_transform.basis.rows[row].y;
		r[row * 4 + 2] = p_transform.basis.rows[row].z;
		r[row * 4 + 3] = p_transform.origin[row];
	}
	_queue_animated_instances();
}

static Transform3D _rows_to_transform(const float *p_rows) {
	Transform3D t;
	for (int row = 0; row < 3; row++) {
		t.basis.rows[row] = Vector3(p_rows[row * 4 + 0], p_rows[row * 4 + 1], p_rows[row * 4 + 2]);
		t.origin[row] = p_rows[row * 4 + 3];
	}
	return t;
}

Transform3D MultiMesh::get_animated_instance_transform(int p_instance) const {
	ERR_FAIL_INDEX_V(p_instance, get_animated_instance_count(), Transform3D());
	return _rows_to_transform(animated_instances.ptr() + p_instance * 24);
}

/* A crowd that moves in steps, drawn between them (docs/ideas/crowd-interpolation.md) */

void MultiMesh::advance_animated_instances() {
	const int count = get_animated_instance_count();
	animated_previous.resize(count * 12);
	float *w = animated_previous.ptrw();
	const float *r = animated_instances.ptr();
	for (int i = 0; i < count; i++) {
		memcpy(w + i * 12, r + i * 24, 12 * sizeof(float));
	}
	_queue_animated_instances();
}

void MultiMesh::reset_animated_instance_interpolation(int p_instance) {
	ERR_FAIL_INDEX(p_instance, get_animated_instance_count());
	if (animated_previous.is_empty()) {
		return;
	}
	memset(animated_previous.ptrw() + p_instance * 12, 0, 12 * sizeof(float)); // Without a size, it isn't blended from.
	_queue_animated_instances();
}

void MultiMesh::reset_animated_instances_interpolation() {
	if (!animated_previous.is_empty()) {
		animated_previous.clear();
		_queue_animated_instances();
	}
}

void MultiMesh::set_animated_instances_fraction(float p_fraction) {
	animated_fraction = CLAMP(p_fraction, 0.0f, 1.0f);
	if (baked_animation.is_valid() && baked_animation->get_bone_count() > 0) {
		RenderingServer::get_singleton()->multimesh_set_animated_instances_fraction(multimesh, animated_fraction);
	}
}

Transform3D MultiMesh::get_animated_instance_drawn_transform(int p_instance) const {
	if (animated_previous.is_empty()) {
		return get_animated_instance_transform(p_instance);
	}
	ERR_FAIL_INDEX_V(p_instance, get_animated_instance_count(), Transform3D());
	float rows[12];
	MultiMeshPoseSchedule::blend_placement(animated_previous.ptr() + p_instance * 12, animated_instances.ptr() + p_instance * 24, animated_fraction, rows);
	return _rows_to_transform(rows);
}

void MultiMesh::set_animated_instance_color(int p_instance, const Color &p_color) {
	ERR_FAIL_INDEX(p_instance, get_animated_instance_count());
	float *r = animated_instances.ptrw() + p_instance * 24 + 12;
	r[0] = p_color.r;
	r[1] = p_color.g;
	r[2] = p_color.b;
	r[3] = p_color.a;
	_queue_animated_instances();
}

void MultiMesh::set_animated_instance_custom_data(int p_instance, const Color &p_custom_data) {
	ERR_FAIL_INDEX(p_instance, get_animated_instance_count());
	float *r = animated_instances.ptrw() + p_instance * 24 + 16;
	r[0] = p_custom_data.r;
	r[1] = p_custom_data.g;
	r[2] = p_custom_data.b;
	r[3] = p_custom_data.a;
	_queue_animated_instances();
}

int MultiMesh::get_animated_instance_clip(int p_instance) const {
	ERR_FAIL_INDEX_V(p_instance, get_animated_instance_count(), -1);
	return int(animated_instances[p_instance * 24 + 20]) & 4095;
}

// Seconds into the instance's clip now, as the GPU pass samples it: play that clip there on a live skeleton to take
// the instance over without a pop.
float MultiMesh::get_animated_instance_clip_time(int p_instance) const {
	ERR_FAIL_INDEX_V(p_instance, get_animated_instance_count(), 0.0f);
	ERR_FAIL_COND_V(baked_animation.is_null(), 0.0f);
	const float *r = animated_instances.ptr() + p_instance * 24 + 20;
	return baked_animation->get_clip_time(int(r[0]) & 4095, float(get_animation_time()) * r[2] + r[3]);
}

// How the instance's root moves while animation_time goes between two times: its clips' root motion, blended by the
// weight and on the phase of the pose.
Transform3D MultiMesh::get_animated_instance_root_motion(int p_instance, double p_from, double p_to) const {
	ERR_FAIL_INDEX_V(p_instance, get_animated_instance_count(), Transform3D());
	ERR_FAIL_COND_V(baked_animation.is_null() || baked_animation->get_clip_count() == 0, Transform3D());
	const float *r = animated_instances.ptr() + p_instance * 24 + 20;
	const int last_clip = baked_animation->get_clip_count() - 1;
	const int clip = MIN(int(r[0]) & 4095, last_clip);
	const int blend_clip = MIN(int(r[0]) >> 12, last_clip);
	const double length = baked_animation->get_clip_length(clip);
	const double from = (p_from * r[2] + r[3]) / length;
	const double to = (p_to * r[2] + r[3]) / length;
	const Transform3D motion = baked_animation->get_root_motion_phase_delta(clip, from, to);
	if (r[1] <= 0.0f || blend_clip == clip) {
		return motion;
	}
	return motion.interpolate_with(baked_animation->get_root_motion_phase_delta(blend_clip, from, to), r[1]);
}

void MultiMesh::apply_root_motion(double p_from, double p_to) {
	ERR_FAIL_COND_MSG(baked_animation.is_null() || !baked_animation->has_root_motion(), "The baked animation has no root motion.");
	const int count = get_animated_instance_count();
	for (int i = 0; i < count; i++) {
		set_animated_instance_transform(i, get_animated_instance_transform(i) * get_animated_instance_root_motion(i, p_from, p_to));
	}
}

void MultiMesh::_validate_property(PropertyInfo &p_property) const {
	if (p_property.name == "buffer" && baked_animation.is_valid()) {
		p_property.usage &= ~PROPERTY_USAGE_STORAGE; // The animation pass writes the records: animated_instances_buffer is what counts.
	}
}

void MultiMesh::set_animated_instances_buffer(const PackedFloat32Array &p_buffer) {
	ERR_FAIL_COND_MSG(p_buffer.size() % 24 != 0, "Animated instances hold 24 floats each.");
	animated_instances = p_buffer;
	if (!animated_previous.is_empty()) {
		animated_previous.resize_initialized(p_buffer.size() / 2);
	}
	if (baked_animation.is_valid() && baked_animation->get_bone_count() > 0) {
		set_animated_instance_count(p_buffer.size() / 24);
	}
	_queue_animated_instances();
}

void MultiMesh::_queue_animated_instances() {
	if (animated_instances_dirty) {
		return;
	}
	animated_instances_dirty = true;
	callable_mp(this, &MultiMesh::_flush_animated_instances).call_deferred();
}

void MultiMesh::_flush_animated_instances() {
	animated_instances_dirty = false;
	if (baked_animation.is_null() || baked_animation->get_bone_count() == 0) {
		return;
	}
	RenderingServer::get_singleton()->multimesh_set_animated_instances(multimesh, animated_instances, animated_previous);
}

void MultiMesh::set_animation_time(double p_time) {
	RenderingServer::get_singleton()->multimesh_set_animation_time(multimesh, p_time);
}

double MultiMesh::get_animation_time() const {
	return RenderingServer::get_singleton()->multimesh_get_animation_time(multimesh);
}

void MultiMesh::set_animation_speed(float p_speed) {
	animation_speed = p_speed;
	if (baked_animation.is_valid() && baked_animation->get_bone_count() > 0) {
		RenderingServer::get_singleton()->multimesh_set_animation_speed(multimesh, p_speed);
	}
}

RID MultiMesh::get_rid() const {
	return multimesh;
}

void MultiMesh::set_use_colors(bool p_enable) {
	ERR_FAIL_COND_MSG(instance_count > 0, "Instance count must be 0 to toggle whether colors are used.");
	use_colors = p_enable;
}

bool MultiMesh::is_using_colors() const {
	return use_colors;
}

void MultiMesh::set_rt_merged(bool p_enable) {
	rt_merged = p_enable;
	RS::get_singleton()->multimesh_set_rt_merged(multimesh, p_enable);
}

void MultiMesh::set_use_custom_data(bool p_enable) {
	ERR_FAIL_COND_MSG(instance_count > 0, "Instance count must be 0 to toggle whether custom data is used.");
	use_custom_data = p_enable;
}

bool MultiMesh::is_using_custom_data() const {
	return use_custom_data;
}

void MultiMesh::set_transform_format(TransformFormat p_transform_format) {
	ERR_FAIL_COND_MSG(instance_count > 0, "Instance count must be 0 to change the transform format.");
	transform_format = p_transform_format;
}

MultiMesh::TransformFormat MultiMesh::get_transform_format() const {
	return transform_format;
}

void MultiMesh::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_mesh", "mesh"), &MultiMesh::set_mesh);
	ClassDB::bind_method(D_METHOD("get_mesh"), &MultiMesh::get_mesh);
	ClassDB::bind_method(D_METHOD("set_use_colors", "enable"), &MultiMesh::set_use_colors);
	ClassDB::bind_method(D_METHOD("is_using_colors"), &MultiMesh::is_using_colors);
	ClassDB::bind_method(D_METHOD("set_use_custom_data", "enable"), &MultiMesh::set_use_custom_data);
	ClassDB::bind_method(D_METHOD("set_rt_merged", "enable"), &MultiMesh::set_rt_merged);
	ClassDB::bind_method(D_METHOD("is_rt_merged"), &MultiMesh::is_rt_merged);
	ClassDB::bind_method(D_METHOD("is_using_custom_data"), &MultiMesh::is_using_custom_data);
	ClassDB::bind_method(D_METHOD("set_transform_format", "format"), &MultiMesh::set_transform_format);
	ClassDB::bind_method(D_METHOD("get_transform_format"), &MultiMesh::get_transform_format);

	ClassDB::bind_method(D_METHOD("set_instance_count", "count"), &MultiMesh::set_instance_count);
	ClassDB::bind_method(D_METHOD("get_instance_count"), &MultiMesh::get_instance_count);
	ClassDB::bind_method(D_METHOD("set_visible_instance_count", "count"), &MultiMesh::set_visible_instance_count);
	ClassDB::bind_method(D_METHOD("get_visible_instance_count"), &MultiMesh::get_visible_instance_count);
	ClassDB::bind_method(D_METHOD("set_bones_per_instance", "bones"), &MultiMesh::set_bones_per_instance);
	ClassDB::bind_method(D_METHOD("get_bones_per_instance"), &MultiMesh::get_bones_per_instance);
	ClassDB::bind_method(D_METHOD("set_physics_interpolation_quality", "quality"), &MultiMesh::set_physics_interpolation_quality);
	ClassDB::bind_method(D_METHOD("get_physics_interpolation_quality"), &MultiMesh::get_physics_interpolation_quality);
	ClassDB::bind_method(D_METHOD("set_instance_transform", "instance", "transform"), &MultiMesh::set_instance_transform);
	ClassDB::bind_method(D_METHOD("set_instance_transform_2d", "instance", "transform"), &MultiMesh::set_instance_transform_2d);
	ClassDB::bind_method(D_METHOD("get_instance_transform", "instance"), &MultiMesh::get_instance_transform);
	ClassDB::bind_method(D_METHOD("get_instance_transform_2d", "instance"), &MultiMesh::get_instance_transform_2d);
	ClassDB::bind_method(D_METHOD("set_instance_color", "instance", "color"), &MultiMesh::set_instance_color);
	ClassDB::bind_method(D_METHOD("get_instance_color", "instance"), &MultiMesh::get_instance_color);
	ClassDB::bind_method(D_METHOD("set_instance_custom_data", "instance", "custom_data"), &MultiMesh::set_instance_custom_data);
	ClassDB::bind_method(D_METHOD("get_instance_custom_data", "instance"), &MultiMesh::get_instance_custom_data);
	ClassDB::bind_method(D_METHOD("reset_instance_physics_interpolation", "instance"), &MultiMesh::reset_instance_physics_interpolation);
	ClassDB::bind_method(D_METHOD("reset_instances_physics_interpolation"), &MultiMesh::reset_instances_physics_interpolation);
	ClassDB::bind_method(D_METHOD("set_custom_aabb", "aabb"), &MultiMesh::set_custom_aabb);
	ClassDB::bind_method(D_METHOD("get_custom_aabb"), &MultiMesh::get_custom_aabb);
	ClassDB::bind_method(D_METHOD("get_aabb"), &MultiMesh::get_aabb);

	ClassDB::bind_method(D_METHOD("get_buffer"), &MultiMesh::get_buffer);
	ClassDB::bind_method(D_METHOD("set_buffer", "buffer"), &MultiMesh::set_buffer);

	ClassDB::bind_method(D_METHOD("set_buffer_interpolated", "buffer_curr", "buffer_prev"), &MultiMesh::set_buffer_interpolated);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "transform_format", PROPERTY_HINT_ENUM, "2D,3D"), "set_transform_format", "get_transform_format");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "use_colors"), "set_use_colors", "is_using_colors");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "use_custom_data"), "set_use_custom_data", "is_using_custom_data");
	ADD_PROPERTY(PropertyInfo(Variant::AABB, "custom_aabb", PROPERTY_HINT_NONE, "suffix:m"), "set_custom_aabb", "get_custom_aabb");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "instance_count", PROPERTY_HINT_RANGE, "0,16384,1,or_greater"), "set_instance_count", "get_instance_count");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "visible_instance_count", PROPERTY_HINT_RANGE, "-1,16384,1,or_greater"), "set_visible_instance_count", "get_visible_instance_count");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "bones_per_instance", PROPERTY_HINT_RANGE, "1,255,1"), "set_bones_per_instance", "get_bones_per_instance");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "mesh", PROPERTY_HINT_RESOURCE_TYPE, Mesh::get_class_static()), "set_mesh", "get_mesh");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_FLOAT32_ARRAY, "buffer", PROPERTY_HINT_NONE), "set_buffer", "get_buffer");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "rt_merged"), "set_rt_merged", "is_rt_merged");

	ClassDB::bind_method(D_METHOD("set_baked_animation", "animation"), &MultiMesh::set_baked_animation);
	ClassDB::bind_method(D_METHOD("get_baked_animation"), &MultiMesh::get_baked_animation);
	ClassDB::bind_method(D_METHOD("set_animated_instance_count", "count"), &MultiMesh::set_animated_instance_count);
	ClassDB::bind_method(D_METHOD("get_animated_instance_count"), &MultiMesh::get_animated_instance_count);
	ClassDB::bind_method(D_METHOD("set_animated_instance", "instance", "transform", "clip", "offset", "rate", "blend_clip", "blend"), &MultiMesh::set_animated_instance, DEFVAL(0.0), DEFVAL(1.0), DEFVAL(-1), DEFVAL(0.0));
	ClassDB::bind_method(D_METHOD("set_animated_instance_transform", "instance", "transform"), &MultiMesh::set_animated_instance_transform);
	ClassDB::bind_method(D_METHOD("get_animated_instance_transform", "instance"), &MultiMesh::get_animated_instance_transform);
	ClassDB::bind_method(D_METHOD("advance_animated_instances"), &MultiMesh::advance_animated_instances);
	ClassDB::bind_method(D_METHOD("reset_animated_instance_interpolation", "instance"), &MultiMesh::reset_animated_instance_interpolation);
	ClassDB::bind_method(D_METHOD("reset_animated_instances_interpolation"), &MultiMesh::reset_animated_instances_interpolation);
	ClassDB::bind_method(D_METHOD("set_animated_instances_fraction", "fraction"), &MultiMesh::set_animated_instances_fraction);
	ClassDB::bind_method(D_METHOD("get_animated_instances_fraction"), &MultiMesh::get_animated_instances_fraction);
	ClassDB::bind_method(D_METHOD("get_animated_instance_drawn_transform", "instance"), &MultiMesh::get_animated_instance_drawn_transform);
	ClassDB::bind_method(D_METHOD("set_animated_instance_color", "instance", "color"), &MultiMesh::set_animated_instance_color);
	ClassDB::bind_method(D_METHOD("set_animated_instance_custom_data", "instance", "custom_data"), &MultiMesh::set_animated_instance_custom_data);
	ClassDB::bind_method(D_METHOD("get_animated_instance_clip", "instance"), &MultiMesh::get_animated_instance_clip);
	ClassDB::bind_method(D_METHOD("get_animated_instance_clip_time", "instance"), &MultiMesh::get_animated_instance_clip_time);
	ClassDB::bind_method(D_METHOD("get_animated_instance_root_motion", "instance", "from", "to"), &MultiMesh::get_animated_instance_root_motion);
	ClassDB::bind_method(D_METHOD("apply_root_motion", "from", "to"), &MultiMesh::apply_root_motion);
	ClassDB::bind_method(D_METHOD("set_animated_instances_buffer", "buffer"), &MultiMesh::set_animated_instances_buffer);
	ClassDB::bind_method(D_METHOD("get_animated_instances_buffer"), &MultiMesh::get_animated_instances_buffer);
	ClassDB::bind_method(D_METHOD("set_animation_time", "time"), &MultiMesh::set_animation_time);
	ClassDB::bind_method(D_METHOD("get_animation_time"), &MultiMesh::get_animation_time);
	ClassDB::bind_method(D_METHOD("set_animation_speed", "speed"), &MultiMesh::set_animation_speed);
	ClassDB::bind_method(D_METHOD("get_animation_speed"), &MultiMesh::get_animation_speed);
	ClassDB::bind_method(D_METHOD("set_impostor", "impostor"), &MultiMesh::set_impostor);
	ClassDB::bind_method(D_METHOD("get_impostor"), &MultiMesh::get_impostor);
	ClassDB::bind_method(D_METHOD("set_impostor_pixels", "pixels"), &MultiMesh::set_impostor_pixels);
	ClassDB::bind_method(D_METHOD("get_impostor_pixels"), &MultiMesh::get_impostor_pixels);
	ClassDB::bind_method(D_METHOD("set_impostor_fade", "enable"), &MultiMesh::set_impostor_fade);
	ClassDB::bind_method(D_METHOD("is_impostor_fade"), &MultiMesh::is_impostor_fade);
	ClassDB::bind_method(D_METHOD("get_impostor_distance"), &MultiMesh::get_impostor_distance);

	ADD_GROUP("Animation", "");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "baked_animation", PROPERTY_HINT_RESOURCE_TYPE, BakedBoneAnimation::get_class_static()), "set_baked_animation", "get_baked_animation");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "animation_time", PROPERTY_HINT_NONE, "suffix:s", PROPERTY_USAGE_EDITOR), "set_animation_time", "get_animation_time");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "animation_speed", PROPERTY_HINT_RANGE, "-4,4,0.01,or_greater,or_less"), "set_animation_speed", "get_animation_speed");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "animated_instances_fraction", PROPERTY_HINT_RANGE, "0,1,0.001", PROPERTY_USAGE_NONE), "set_animated_instances_fraction", "get_animated_instances_fraction");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "impostor", PROPERTY_HINT_RESOURCE_TYPE, "AnimatedImpostor"), "set_impostor", "get_impostor");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "impostor_pixels", PROPERTY_HINT_RANGE, "-1,256,0.5,or_greater,suffix:px"), "set_impostor_pixels", "get_impostor_pixels");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "impostor_fade"), "set_impostor_fade", "is_impostor_fade");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_FLOAT32_ARRAY, "animated_instances_buffer", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_STORAGE), "set_animated_instances_buffer", "get_animated_instances_buffer");
	ADD_GROUP("", "");

#ifndef DISABLE_DEPRECATED
	// Kept for compatibility from 3.x to 4.0.
	ClassDB::bind_method(D_METHOD("_set_transform_array", "array"), &MultiMesh::_set_transform_array);
	ClassDB::bind_method(D_METHOD("_get_transform_array"), &MultiMesh::_get_transform_array);
	ClassDB::bind_method(D_METHOD("_set_transform_2d_array", "array"), &MultiMesh::_set_transform_2d_array);
	ClassDB::bind_method(D_METHOD("_get_transform_2d_array"), &MultiMesh::_get_transform_2d_array);
	ClassDB::bind_method(D_METHOD("_set_color_array", "array"), &MultiMesh::_set_color_array);
	ClassDB::bind_method(D_METHOD("_get_color_array"), &MultiMesh::_get_color_array);
	ClassDB::bind_method(D_METHOD("_set_custom_data_array", "array"), &MultiMesh::_set_custom_data_array);
	ClassDB::bind_method(D_METHOD("_get_custom_data_array"), &MultiMesh::_get_custom_data_array);

	ADD_PROPERTY(PropertyInfo(Variant::PACKED_VECTOR3_ARRAY, "transform_array", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "_set_transform_array", "_get_transform_array");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_VECTOR2_ARRAY, "transform_2d_array", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "_set_transform_2d_array", "_get_transform_2d_array");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_COLOR_ARRAY, "color_array", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "_set_color_array", "_get_color_array");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_COLOR_ARRAY, "custom_data_array", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "_set_custom_data_array", "_get_custom_data_array");
#endif

	ADD_GROUP("Physics Interpolation", "physics_interpolation");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "physics_interpolation_quality", PROPERTY_HINT_ENUM, "Fast,High"), "set_physics_interpolation_quality", "get_physics_interpolation_quality");

	BIND_ENUM_CONSTANT(TRANSFORM_2D);
	BIND_ENUM_CONSTANT(TRANSFORM_3D);

	BIND_ENUM_CONSTANT(INTERP_QUALITY_FAST);
	BIND_ENUM_CONSTANT(INTERP_QUALITY_HIGH);
}

MultiMesh::MultiMesh() {
	multimesh = RenderingServer::get_singleton()->multimesh_create();
}

MultiMesh::~MultiMesh() {
	ERR_FAIL_NULL(RenderingServer::get_singleton());
	if (impostor_cards.is_valid()) {
		RenderingServer::get_singleton()->multimesh_set_impostor(multimesh, RID(), PackedInt32Array(), 0.0f, 0.0f, false);
		RenderingServer::get_singleton()->free_rid(impostor_cards);
	}
	RenderingServer::get_singleton()->free_rid(multimesh);
}
