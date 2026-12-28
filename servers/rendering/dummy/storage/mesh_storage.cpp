/**************************************************************************/
/*  mesh_storage.cpp                                                      */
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

#include "mesh_storage.h"

using namespace RendererDummy;

MeshStorage *MeshStorage::singleton = nullptr;

MeshStorage::MeshStorage() {
	singleton = this;
}

MeshStorage::~MeshStorage() {
	singleton = nullptr;
}

RID MeshStorage::mesh_allocate() {
	return mesh_owner.allocate_rid();
}

void MeshStorage::mesh_initialize(RID p_rid) {
	mesh_owner.initialize_rid(p_rid, DummyMesh());
}

void MeshStorage::mesh_free(RID p_rid) {
	DummyMesh *mesh = mesh_owner.get_or_null(p_rid);
	ERR_FAIL_NULL(mesh);
	mesh->dependency.deleted_notify(p_rid);
	mesh_owner.free(p_rid);
}

void MeshStorage::mesh_surface_remove(RID p_mesh, int p_surface) {
	DummyMesh *m = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL(m);
	m->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_MESH);
	m->surfaces.remove_at(p_surface);
}

// The surface's own bytes are written, so reading the mesh back gives what was set, as with the real servers.
void MeshStorage::_surface_update_region(RID p_mesh, int p_surface, Vector<uint8_t> RenderingServerTypes::SurfaceData::*p_member, int p_offset, const Vector<uint8_t> &p_data) {
	ERR_FAIL_COND(p_data.is_empty());
	DummyMesh *m = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL(m);
	ERR_FAIL_INDEX(p_surface, m->surfaces.size());
	Vector<uint8_t> &bytes = m->surfaces.write[p_surface].*p_member;
	ERR_FAIL_COND(p_offset < 0 || p_offset + p_data.size() > bytes.size());
	memcpy(bytes.ptrw() + p_offset, p_data.ptr(), p_data.size());
}

void MeshStorage::mesh_surface_update_vertex_region(RID p_mesh, int p_surface, int p_offset, const Vector<uint8_t> &p_data) {
	_surface_update_region(p_mesh, p_surface, &RenderingServerTypes::SurfaceData::vertex_data, p_offset, p_data);
}

void MeshStorage::mesh_surface_update_attribute_region(RID p_mesh, int p_surface, int p_offset, const Vector<uint8_t> &p_data) {
	_surface_update_region(p_mesh, p_surface, &RenderingServerTypes::SurfaceData::attribute_data, p_offset, p_data);
}

void MeshStorage::mesh_surface_update_skin_region(RID p_mesh, int p_surface, int p_offset, const Vector<uint8_t> &p_data) {
	_surface_update_region(p_mesh, p_surface, &RenderingServerTypes::SurfaceData::skin_data, p_offset, p_data);
}

void MeshStorage::mesh_surface_update_index_region(RID p_mesh, int p_surface, int p_offset, const Vector<uint8_t> &p_data) {
	_surface_update_region(p_mesh, p_surface, &RenderingServerTypes::SurfaceData::index_data, p_offset, p_data);
}

void MeshStorage::mesh_surface_set_index_count(RID p_mesh, int p_surface, int p_count) {
	DummyMesh *m = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL(m);
	ERR_FAIL_INDEX(p_surface, m->surfaces.size());
	const RenderingServerTypes::SurfaceData &s = m->surfaces[p_surface];
	const bool index_16 = s.vertex_count <= 65536 && s.vertex_count > 0;
	ERR_FAIL_COND_MSG(p_count < 1 || p_count > s.index_data.size() / (index_16 ? 2 : 4), "The index count is outside the surface's index buffer.");
	m->surfaces.write[p_surface].index_count = p_count;
}

void MeshStorage::mesh_clear(RID p_mesh) {
	DummyMesh *m = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL(m);

	m->surfaces.clear();
}

RID MeshStorage::_multimesh_allocate() {
	return multimesh_owner.allocate_rid();
}

void MeshStorage::_multimesh_initialize(RID p_rid) {
	multimesh_owner.initialize_rid(p_rid, DummyMultiMesh());
}

void MeshStorage::_multimesh_free(RID p_rid) {
	DummyMultiMesh *multimesh = multimesh_owner.get_or_null(p_rid);
	ERR_FAIL_NULL(multimesh);
	// As the real servers do: the instances drawing it let go of it, instead of asking for a freed multimesh on every update.
	multimesh->dependency.deleted_notify(p_rid);
	multimesh_owner.free(p_rid);
}

Dependency *MeshStorage::multimesh_get_dependency(RID p_multimesh) const {
	DummyMultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL_V(multimesh, nullptr);
	return &multimesh->dependency;
}

void MeshStorage::_multimesh_allocate_data(RID p_multimesh, int p_instances, RSE::MultimeshTransformFormat p_transform_format, bool p_use_colors, bool p_use_custom_data, bool p_use_indirect) {
	DummyMultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL(multimesh);
	multimesh->instances = MAX(p_instances, 0);
	multimesh->xform_2d = p_transform_format == RSE::MULTIMESH_TRANSFORM_2D;
	const int xform = multimesh->xform_2d ? 8 : 12;
	multimesh->color_offset = p_use_colors ? xform : -1;
	multimesh->custom_offset = p_use_custom_data ? xform + (p_use_colors ? 4 : 0) : -1;
	multimesh->stride = xform + (p_use_colors ? 4 : 0) + (p_use_custom_data ? 4 : 0);
	multimesh->visible = -1;
	// Records start as the real servers' do: identity transforms, white, zero custom data.
	multimesh->buffer.resize(multimesh->instances * multimesh->stride);
	float *w = multimesh->buffer.ptrw();
	for (int i = 0; i < multimesh->instances; i++) {
		float *r = w + i * multimesh->stride;
		memset(r, 0, sizeof(float) * multimesh->stride);
		r[0] = 1.0f;
		if (multimesh->xform_2d) {
			r[5] = 1.0f;
		} else {
			r[5] = 1.0f;
			r[10] = 1.0f;
		}
		if (p_use_colors) {
			r[xform] = r[xform + 1] = r[xform + 2] = r[xform + 3] = 1.0f;
		}
	}
	multimesh->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_MULTIMESH);
}

int MeshStorage::_multimesh_get_instance_count(RID p_multimesh) const {
	const DummyMultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL_V(multimesh, 0);
	return multimesh->instances;
}

float *MeshStorage::_multimesh_record(RID p_multimesh, int p_index, int p_offset) {
	DummyMultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL_V(multimesh, nullptr);
	ERR_FAIL_INDEX_V(p_index, multimesh->instances, nullptr);
	if (p_offset < 0 || (p_index + 1) * multimesh->stride > multimesh->buffer.size()) {
		return nullptr;
	}
	return multimesh->buffer.ptrw() + p_index * multimesh->stride + p_offset;
}

const float *MeshStorage::_multimesh_record(RID p_multimesh, int p_index, int p_offset) const {
	const DummyMultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL_V(multimesh, nullptr);
	ERR_FAIL_INDEX_V(p_index, multimesh->instances, nullptr);
	if (p_offset < 0 || (p_index + 1) * multimesh->stride > multimesh->buffer.size()) {
		return nullptr;
	}
	return multimesh->buffer.ptr() + p_index * multimesh->stride + p_offset;
}

void MeshStorage::_multimesh_set_mesh(RID p_multimesh, RID p_mesh) {
	DummyMultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL(multimesh);
	if (multimesh->mesh == p_mesh) {
		return;
	}
	multimesh->mesh = p_mesh;
	multimesh->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_MESH);
}

RID MeshStorage::_multimesh_get_mesh(RID p_multimesh) const {
	const DummyMultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL_V(multimesh, RID());
	return multimesh->mesh;
}

void MeshStorage::_multimesh_instance_set_transform(RID p_multimesh, int p_index, const Transform3D &p_transform) {
	float *d = _multimesh_record(p_multimesh, p_index, 0);
	if (!d) {
		return;
	}
	for (int r = 0; r < 3; r++) {
		d[r * 4 + 0] = p_transform.basis.rows[r][0];
		d[r * 4 + 1] = p_transform.basis.rows[r][1];
		d[r * 4 + 2] = p_transform.basis.rows[r][2];
		d[r * 4 + 3] = p_transform.origin[r];
	}
}

void MeshStorage::_multimesh_instance_set_transform_2d(RID p_multimesh, int p_index, const Transform2D &p_transform) {
	float *d = _multimesh_record(p_multimesh, p_index, 0);
	if (!d) {
		return;
	}
	d[0] = p_transform.columns[0][0];
	d[1] = p_transform.columns[1][0];
	d[2] = 0;
	d[3] = p_transform.columns[2][0];
	d[4] = p_transform.columns[0][1];
	d[5] = p_transform.columns[1][1];
	d[6] = 0;
	d[7] = p_transform.columns[2][1];
}

void MeshStorage::_multimesh_instance_set_color(RID p_multimesh, int p_index, const Color &p_color) {
	const DummyMultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL(multimesh);
	float *d = _multimesh_record(p_multimesh, p_index, multimesh->color_offset);
	if (d) {
		memcpy(d, p_color.components, sizeof(float) * 4);
	}
}

void MeshStorage::_multimesh_instance_set_custom_data(RID p_multimesh, int p_index, const Color &p_color) {
	const DummyMultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL(multimesh);
	float *d = _multimesh_record(p_multimesh, p_index, multimesh->custom_offset);
	if (d) {
		memcpy(d, p_color.components, sizeof(float) * 4);
	}
}

Transform3D MeshStorage::_multimesh_instance_get_transform(RID p_multimesh, int p_index) const {
	const float *d = _multimesh_record(p_multimesh, p_index, 0);
	Transform3D t;
	const DummyMultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	if (!d || !multimesh || multimesh->xform_2d) {
		return t;
	}
	for (int r = 0; r < 3; r++) {
		t.basis.rows[r] = Vector3(d[r * 4 + 0], d[r * 4 + 1], d[r * 4 + 2]);
		t.origin[r] = d[r * 4 + 3];
	}
	return t;
}

Transform2D MeshStorage::_multimesh_instance_get_transform_2d(RID p_multimesh, int p_index) const {
	const float *d = _multimesh_record(p_multimesh, p_index, 0);
	Transform2D t;
	const DummyMultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	if (!d || !multimesh || !multimesh->xform_2d) {
		return t;
	}
	t.columns[0] = Vector2(d[0], d[4]);
	t.columns[1] = Vector2(d[1], d[5]);
	t.columns[2] = Vector2(d[3], d[7]);
	return t;
}

Color MeshStorage::_multimesh_instance_get_color(RID p_multimesh, int p_index) const {
	const DummyMultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL_V(multimesh, Color());
	const float *d = _multimesh_record(p_multimesh, p_index, multimesh->color_offset);
	return d ? Color(d[0], d[1], d[2], d[3]) : Color();
}

Color MeshStorage::_multimesh_instance_get_custom_data(RID p_multimesh, int p_index) const {
	const DummyMultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL_V(multimesh, Color());
	const float *d = _multimesh_record(p_multimesh, p_index, multimesh->custom_offset);
	return d ? Color(d[0], d[1], d[2], d[3]) : Color();
}

void MeshStorage::_multimesh_set_custom_aabb(RID p_multimesh, const AABB &p_aabb) {
	DummyMultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL(multimesh);
	multimesh->custom_aabb = p_aabb;
}

AABB MeshStorage::_multimesh_get_custom_aabb(RID p_multimesh) const {
	const DummyMultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL_V(multimesh, AABB());
	return multimesh->custom_aabb;
}

void MeshStorage::_multimesh_set_visible_instances(RID p_multimesh, int p_visible) {
	DummyMultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL(multimesh);
	multimesh->visible = p_visible;
}

int MeshStorage::_multimesh_get_visible_instances(RID p_multimesh) const {
	const DummyMultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL_V(multimesh, 0);
	return multimesh->visible;
}

void MeshStorage::_multimesh_set_buffer(RID p_multimesh, const Vector<float> &p_buffer) {
	DummyMultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL(multimesh);
	multimesh->buffer.resize(p_buffer.size());
	float *cache_data = multimesh->buffer.ptrw();
	memcpy(cache_data, p_buffer.ptr(), p_buffer.size() * sizeof(float));
}

Vector<float> MeshStorage::_multimesh_get_buffer(RID p_multimesh) const {
	DummyMultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL_V(multimesh, Vector<float>());

	return multimesh->buffer;
}
