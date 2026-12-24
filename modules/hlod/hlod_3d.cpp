/**************************************************************************/
/*  hlod_3d.cpp                                                           */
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

#include "hlod_3d.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/math/convex_hull.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "scene/3d/camera_3d.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/3d/multimesh_instance_3d.h"
#include "scene/3d/occluder_instance_3d.h"
#include "scene/main/scene_tree.h"
#include "scene/main/viewport.h"
#include "scene/resources/3d/world_3d.h"
#include "scene/resources/environment.h"
#include "scene/resources/image_texture.h"
#include "scene/resources/streamed_texture.h"
#include "scene/resources/surface_tool.h"
#include "servers/rendering/rendering_server.h"

#include "modules/modules_enabled.gen.h" // For vegetation.

#ifdef MODULE_VEGETATION_ENABLED
#include "modules/terrain_deform/scan_texture_bc7.h"
#include "modules/vegetation/plant_generator.h"
#include "modules/vegetation/vegetation_motion_bound.h"
#endif

static const char *HLOD_ROOT = "HLODCells";
static const char *HLOD_META = "_hlod_parented";

bool HLOD3D::_is_hung(const Node *p_node) {
	return p_node->has_meta(HLOD_META);
}

real_t HLOD3D::error_at(real_t p_distance) const {
	// One pixel of 2160 lines through a 60 degree view, error_pixels of them.
	return p_distance * 2.0 * Math::tan(Math::deg_to_rad(30.0)) / 2160.0 * error_pixels;
}

static bool _material_cutout(const Ref<Material> &p_material) {
	if (p_material.is_null()) {
		return false;
	}
	Ref<BaseMaterial3D> bm = p_material;
	if (bm.is_valid()) {
		return bm->get_transparency() != BaseMaterial3D::TRANSPARENCY_DISABLED;
	}
	return true; // a shader may discard or move vertices: kept with its own shadow, no hull
}

Ref<Material> HLOD3D::_surface_material(GeometryInstance3D *p_node, const Ref<Mesh> &p_mesh, int p_surface) {
	MeshInstance3D *mi = Object::cast_to<MeshInstance3D>(p_node);
	if (mi) {
		return mi->get_active_material(p_surface);
	}
	if (p_node->get_material_override().is_valid()) {
		return p_node->get_material_override();
	}
	return p_mesh->surface_get_material(p_surface);
}

void HLOD3D::_collect(Node *p_node, LocalVector<Source> &r_sources, int &r_skipped) {
	for (int i = 0; i < p_node->get_child_count(); i++) {
		Node *c = p_node->get_child(i);
		if (c == root) {
			continue;
		}
		_collect(c, r_sources, r_skipped);
		GeometryInstance3D *gi = Object::cast_to<GeometryInstance3D>(c);
		if (!gi || !gi->is_visible_in_tree() || gi->get_cast_shadows_setting() == GeometryInstance3D::SHADOW_CASTING_SETTING_SHADOWS_ONLY) {
			continue;
		}
		if (!gi->get_visibility_parent().is_empty() && !gi->has_meta(HLOD_META)) {
			continue; // already in a chain of its own
		}
		Source s;
		s.node = gi;
		s.casts = gi->get_cast_shadows_setting() != GeometryInstance3D::SHADOW_CASTING_SETTING_OFF;
		MeshInstance3D *mi = Object::cast_to<MeshInstance3D>(c);
		MultiMeshInstance3D *mmi = Object::cast_to<MultiMeshInstance3D>(c);
		if (mi) {
			if (mi->get_mesh().is_null() || mi->get_skin().is_valid() || mi->get_mesh()->get_blend_shape_count() > 0) {
				continue;
			}
			s.mesh = mi->get_mesh();
			s.xforms.push_back(mi->get_global_transform());
		} else if (mmi) {
			Ref<MultiMesh> mm = mmi->get_multimesh();
			if (mm.is_null() || mm->get_mesh().is_null() || mm->get_transform_format() != MultiMesh::TRANSFORM_3D) {
				continue;
			}
			s.mesh = mm->get_mesh();
			const int n = mm->get_visible_instance_count() < 0 ? mm->get_instance_count() : mm->get_visible_instance_count();
			const Transform3D g = mmi->get_global_transform();
			for (int k = 0; k < n; k++) {
				const Transform3D t = mm->get_instance_transform(k);
				if (t.basis.determinant() == 0) {
					continue; // No extent: an unused slot of a VegetationField3D draw block.
				}
				s.xforms.push_back(g * t);
				if (mm->is_using_colors()) {
					s.colors.push_back(mm->get_instance_color(k));
				}
			}
			if (s.xforms.is_empty()) {
				continue;
			}
		} else {
			continue;
		}
		bool triangles = true;
		for (int k = 0; k < s.mesh->get_surface_count(); k++) {
			triangles = triangles && s.mesh->surface_get_primitive_type(k) == Mesh::PRIMITIVE_TRIANGLES;
			s.cutout = s.cutout || _material_cutout(_surface_material(gi, s.mesh, k));
		}
		if (!triangles) {
			continue;
		}
		s.aabb = gi->get_global_transform().xform(gi->get_aabb());
		if (s.aabb.size.x > cell_size * 1.5 || s.aabb.size.z > cell_size * 1.5) {
			r_skipped++; // spans cells: its one parent could not stand for it
			continue;
		}
		r_sources.push_back(s);
	}
}

void HLOD3D::_append(Cell &r_cell, const Source &p_source, uint32_t p_instance, HashMap<Mesh *, LocalVector<Array>> &r_arrays) {
	const Transform3D xf = Transform3D(Basis(), -r_cell.origin) * p_source.xforms[p_instance];
	// The instance's colour, which the renderer multiplies into the vertex colour.
	const bool tinted = p_instance < p_source.colors.size();
	const Color tint = tinted ? p_source.colors[p_instance] : Color(1, 1, 1, 1);
	const Basis nb = xf.basis.inverse().transposed();
	const bool flip = xf.basis.determinant() < 0.0;
	// The mesh's surfaces as reduced for this level (_reduced_surfaces), once per mesh.
	const LocalVector<Array> *cached_arrays = r_arrays.getptr(p_source.mesh.ptr());
	ERR_FAIL_NULL(cached_arrays);
	for (int s = 0; s < p_source.mesh->get_surface_count() && s < int(cached_arrays->size()); s++) {
		const Array &arrays = (*cached_arrays)[s];
		const PackedVector3Array verts = arrays[Mesh::ARRAY_VERTEX];
		if (verts.is_empty()) {
			continue;
		}
		const Ref<Material> mat = _surface_material(p_source.node, p_source.mesh, s);
		Material *key = mat.ptr();
		const PartGroup group = _group_of(p_source);
		HashMap<Material *, int> &part_of = group == PART_UNSHADOWED ? r_cell.unshadowed_part_of : (group == PART_CUTOUT ? r_cell.cutout_part_of : r_cell.part_of);
		int pi;
		if (part_of.has(key)) {
			pi = part_of[key];
		} else {
			pi = r_cell.parts.size();
			part_of.insert(key, pi);
			r_cell.parts.push_back(Part());
			r_cell.parts[pi].material = mat;
			r_cell.parts[pi].group = group;
		}
		Part &p = r_cell.parts[pi];
		const int base = p.vertices.size();
		const PackedVector3Array normals = arrays[Mesh::ARRAY_NORMAL];
		const PackedFloat32Array tangents = arrays[Mesh::ARRAY_TANGENT];
		const PackedVector2Array uvs = arrays[Mesh::ARRAY_TEX_UV];
		const PackedVector2Array uv2s = arrays[Mesh::ARRAY_TEX_UV2];
		const PackedColorArray colors = arrays[Mesh::ARRAY_COLOR];
		PackedInt32Array idx = arrays[Mesh::ARRAY_INDEX];
		const int n = verts.size();
		p.has_tangents = p.has_tangents && tangents.size() == n * 4;
		p.has_uv2 = p.has_uv2 && uv2s.size() == n;
		if ((colors.size() == n || tinted) && !p.has_color) {
			p.has_color = true;
			for (int i = 0; i < base; i++) {
				p.colors.push_back(Color(1, 1, 1, 1));
			}
		}
		for (int i = 0; i < n; i++) {
			p.vertices.push_back(xf.xform(verts[i]));
			p.normals.push_back(normals.size() == n ? nb.xform(normals[i]).normalized() : Vector3(0, 1, 0));
			if (p.has_tangents) {
				const Vector3 t = xf.basis.xform(Vector3(tangents[i * 4], tangents[i * 4 + 1], tangents[i * 4 + 2])).normalized();
				p.tangents.push_back(t.x);
				p.tangents.push_back(t.y);
				p.tangents.push_back(t.z);
				p.tangents.push_back(flip ? -tangents[i * 4 + 3] : tangents[i * 4 + 3]);
			}
			p.uvs.push_back(uvs.size() == n ? uvs[i] : Vector2());
			if (p.has_uv2) {
				p.uv2s.push_back(uv2s[i]);
			}
			if (p.has_color) {
				p.colors.push_back((colors.size() == n ? colors[i] : Color(1, 1, 1, 1)) * tint);
			}
		}
		p.has_uv = p.has_uv && uvs.size() == n;
		if (idx.is_empty()) {
			idx.resize(n);
			for (int i = 0; i < n; i++) {
				idx.write[i] = i;
			}
		}
		for (int i = 0; i + 2 < idx.size(); i += 3) {
			p.indices.push_back(base + idx[i]);
			p.indices.push_back(base + idx[flip ? i + 2 : i + 1]);
			p.indices.push_back(base + idx[flip ? i + 1 : i + 2]);
		}
	}
	const AABB box = xf.xform(p_source.mesh->get_aabb());
	r_cell.aabb = r_cell.has_aabb ? r_cell.aabb.merge(box) : box;
	r_cell.has_aabb = true;
}

void HLOD3D::_append_hull(Cell &r_cell, const Source &p_source, const Transform3D &p_xform, HashMap<Mesh *, Geometry3D::MeshData> &r_hulls) {
	Mesh *key = p_source.mesh.ptr();
	if (!r_hulls.has(key)) {
		Vector<Vector3> points;
		for (int s = 0; s < p_source.mesh->get_surface_count(); s++) {
			const Array arrays = p_source.mesh->surface_get_arrays(s);
			const PackedVector3Array verts = arrays[Mesh::ARRAY_VERTEX];
			points.append_array(verts);
		}
		Geometry3D::MeshData md;
		if (points.size() < 4 || ConvexHullComputer::convex_hull(points, md) != OK) {
			md = Geometry3D::MeshData();
		}
		r_hulls.insert(key, md);
	}
	const Geometry3D::MeshData &md = r_hulls[key];
	if (md.vertices.is_empty()) {
		return;
	}
	const Transform3D xf = Transform3D(Basis(), -r_cell.origin) * p_xform;
	const bool flip = xf.basis.determinant() < 0.0;
	const int base = r_cell.hull_vertices.size();
	for (const Vector3 &v : md.vertices) {
		r_cell.hull_vertices.push_back(xf.xform(v));
	}
	for (const Geometry3D::MeshData::Face &f : md.faces) {
		for (uint32_t k = 1; k + 1 < f.indices.size(); k++) {
			int a = f.indices[0], b = f.indices[k], c = f.indices[k + 1];
			// Wound so the triangle faces out along the face's plane (Godot's front faces are clockwise).
			const Vector3 n = (md.vertices[c] - md.vertices[a]).cross(md.vertices[b] - md.vertices[a]);
			if (n.dot(f.plane.normal) < 0.0) {
				SWAP(b, c);
			}
			if (flip) {
				SWAP(b, c);
			}
			r_cell.hull_indices.push_back(base + a);
			r_cell.hull_indices.push_back(base + b);
			r_cell.hull_indices.push_back(base + c);
		}
	}
}

// A mesh's surfaces reduced to p_error in its own units, as a merged HLOD takes a reduced LOD of each source
// (Unreal's merged HLOD layers, Simplygon) instead of its full mesh: a dense mesh placed many times (a forest merged
// without impostors) would otherwise bring every source triangle into its cell.
LocalVector<Array> HLOD3D::_reduced_surfaces(const Ref<Mesh> &p_mesh, real_t p_error) {
	LocalVector<Array> out;
	for (int s = 0; s < p_mesh->get_surface_count(); s++) {
		const Array a = p_mesh->surface_get_arrays(s);
		Part p;
		p.vertices = a[Mesh::ARRAY_VERTEX];
		const int n = p.vertices.size();
		if (n == 0 || p_mesh->surface_get_primitive_type(s) != Mesh::PRIMITIVE_TRIANGLES) {
			out.push_back(a);
			continue;
		}
		p.normals = a[Mesh::ARRAY_NORMAL];
		if (p.normals.size() != n) {
			p.normals.resize(n);
			p.normals.fill(Vector3(0, 1, 0));
		}
		p.tangents = a[Mesh::ARRAY_TANGENT];
		p.has_tangents = p.tangents.size() == n * 4;
		p.uvs = a[Mesh::ARRAY_TEX_UV];
		p.has_uv = p.uvs.size() == n;
		if (!p.has_uv) {
			p.uvs.resize(n);
			p.uvs.fill(Vector2());
		}
		p.uv2s = a[Mesh::ARRAY_TEX_UV2];
		p.has_uv2 = p.uv2s.size() == n;
		p.colors = a[Mesh::ARRAY_COLOR];
		p.has_color = p.colors.size() == n;
		p.indices = a[Mesh::ARRAY_INDEX];
		if (p.indices.is_empty()) {
			p.indices.resize(n);
			for (int i = 0; i < n; i++) {
				p.indices.write[i] = i;
			}
		}
		Array r = _simplify_part(p, p_error, false);
		if (r.is_empty()) {
			// Nothing left at this error: an empty surface keeps the surface indices (materials) in step.
			r.resize(Mesh::ARRAY_MAX);
			r[Mesh::ARRAY_VERTEX] = PackedVector3Array();
		}
		out.push_back(r);
	}
	return out;
}

// Reduces one part (meshoptimizer, attribute-aware: normals 1, UVs 10, as its guide gives) to an absolute error and
// returns its arrays with only the vertices left; empty when nothing is left. Tangents for normal maps from the UVs
// when the part has none and p_tangents asks.
Array HLOD3D::_simplify_part(const Part &p, real_t p_error, bool p_tangents) {
	const int n = p.vertices.size();
	LocalVector<float> pos;
	LocalVector<float> attr;
	pos.resize(n * 3);
	attr.resize(n * 5);
	for (int i = 0; i < n; i++) {
		pos[i * 3] = p.vertices[i].x;
		pos[i * 3 + 1] = p.vertices[i].y;
		pos[i * 3 + 2] = p.vertices[i].z;
		attr[i * 5] = p.normals[i].x;
		attr[i * 5 + 1] = p.normals[i].y;
		attr[i * 5 + 2] = p.normals[i].z;
		attr[i * 5 + 3] = p.uvs[i].x;
		attr[i * 5 + 4] = p.uvs[i].y;
	}
	const float weights[5] = { 1.0f, 1.0f, 1.0f, 10.0f, 10.0f };
	PackedInt32Array simplified;
	simplified.resize(p.indices.size());
	float got_error = 0.0f;
	size_t count = p.indices.size();
	if (SurfaceTool::simplify_with_attrib_func) {
		count = SurfaceTool::simplify_with_attrib_func((unsigned int *)simplified.ptrw(), (const unsigned int *)p.indices.ptr(), p.indices.size(), pos.ptr(), n, sizeof(float) * 3, attr.ptr(), sizeof(float) * 5, weights, 5, nullptr, 0, p_error, SurfaceTool::SIMPLIFY_ERROR_ABSOLUTE | SurfaceTool::SIMPLIFY_PRUNE, &got_error);
	} else {
		simplified = p.indices;
	}
	simplified.resize(count);
	pos.reset();
	attr.reset();
	if (count == 0) {
		return Array();
	}
	// Only the vertices left.
	LocalVector<int> remap;
	remap.resize(n);
	for (int i = 0; i < n; i++) {
		remap[i] = -1;
	}
	PackedVector3Array v, nn;
	PackedFloat32Array t;
	PackedVector2Array uv, uv2;
	PackedColorArray col;
	PackedInt32Array idx;
	idx.resize(count);
	for (size_t i = 0; i < count; i++) {
		const int o = simplified[i];
		if (remap[o] < 0) {
			remap[o] = v.size();
			v.push_back(p.vertices[o]);
			nn.push_back(p.normals[o]);
			if (p.has_tangents) {
				for (int k = 0; k < 4; k++) {
					t.push_back(p.tangents[o * 4 + k]);
				}
			}
			uv.push_back(p.uvs[o]);
			if (p.has_uv2) {
				uv2.push_back(p.uv2s[o]);
			}
			if (p.has_color) {
				col.push_back(p.colors[o]);
			}
		}
		idx.write[i] = remap[o];
	}
	Array arrays;
	arrays.resize(Mesh::ARRAY_MAX);
	arrays[Mesh::ARRAY_VERTEX] = v;
	arrays[Mesh::ARRAY_NORMAL] = nn;
	if (p.has_tangents) {
		arrays[Mesh::ARRAY_TANGENT] = t;
	}
	if (p.has_uv || p_tangents) {
		arrays[Mesh::ARRAY_TEX_UV] = uv; // a stand-in always has UVs (zero where its part had none)
	}
	if (p.has_uv2) {
		arrays[Mesh::ARRAY_TEX_UV2] = uv2;
	}
	if (p.has_color) {
		arrays[Mesh::ARRAY_COLOR] = col;
	}
	arrays[Mesh::ARRAY_INDEX] = idx;
	if (p_tangents && !p.has_tangents && p.has_uv) {
		Ref<SurfaceTool> st;
		st.instantiate();
		st->create_from_arrays(arrays);
		st->generate_tangents();
		arrays = st->commit_to_arrays();
	}
	return arrays;
}

Ref<ArrayMesh> HLOD3D::_build(Cell &r_cell, PartGroup p_group, real_t p_error, int64_t &r_triangles_in, int64_t &r_triangles_out, LocalVector<int> *r_made) {
	Ref<ArrayMesh> out;
	for (uint32_t pi = 0; pi < r_cell.parts.size(); pi++) {
		Part &p = r_cell.parts[pi];
		if (p.group != p_group || p.indices.is_empty()) {
			continue;
		}
		r_triangles_in += p.indices.size() / 3;
		Array arrays = _simplify_part(p, p_error, true);
		if (arrays.is_empty()) {
			continue;
		}
		r_triangles_out += PackedInt32Array(arrays[Mesh::ARRAY_INDEX]).size() / 3;
		if (out.is_null()) {
			out.instantiate();
		}
		out->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays);
		out->surface_set_material(out->get_surface_count() - 1, p.material);
		if (r_made) {
			r_made->push_back(pi);
		}
	}
	return out;
}

uint64_t HLOD3D::_parts_hash(const Cell &p_cell, PartGroup p_group, real_t p_error) {
	// The geometry and the error only: materials are set again on a loaded stand-in.
	uint32_t h = hash_murmur3_one_float(p_error);
	h = hash_murmur3_one_32(p_group, h);
	h = hash_murmur3_one_32(2, h); // the stand-in builder's version: bump when its output changes
	for (const Part &p : p_cell.parts) {
		if (p.group != p_group || p.indices.is_empty()) {
			continue;
		}
		h = hash_murmur3_buffer(p.vertices.ptr(), p.vertices.size() * sizeof(Vector3), h);
		h = hash_murmur3_buffer(p.normals.ptr(), p.normals.size() * sizeof(Vector3), h);
		h = hash_murmur3_buffer(p.uvs.ptr(), p.uvs.size() * sizeof(Vector2), h);
		h = hash_murmur3_buffer(p.uv2s.ptr(), p.uv2s.size() * sizeof(Vector2), h);
		h = hash_murmur3_buffer(p.colors.ptr(), p.colors.size() * sizeof(Color), h);
		h = hash_murmur3_buffer(p.tangents.ptr(), p.tangents.size() * sizeof(float), h);
		h = hash_murmur3_buffer(p.indices.ptr(), p.indices.size() * sizeof(int32_t), h);
	}
	return (uint64_t(h) << 32) | uint64_t(hash_murmur3_one_32(h, 0x9E3779B9u));
}

void HLOD3D::_save(const Ref<Resource> &p_res, const String &p_file, uint64_t p_hash) {
	if (bake_path.is_empty() || p_res.is_null()) {
		return;
	}
	const String path = bake_path.path_join(p_file + ".res");
	DirAccess::make_dir_recursive_absolute(ProjectSettings::get_singleton()->globalize_path(bake_path));
	p_res->set_meta(SNAME("hlod_hash"), int64_t(p_hash));
	ResourceSaver::save(p_res, path, ResourceSaver::FLAG_CHANGE_PATH | ResourceSaver::FLAG_COMPRESS);
}

Ref<Resource> HLOD3D::_load(const String &p_file, uint64_t p_hash) {
	if (bake_path.is_empty()) {
		return Ref<Resource>();
	}
	const String path = bake_path.path_join(p_file + ".res");
	if (!FileAccess::exists(path)) {
		return Ref<Resource>();
	}
	Ref<Resource> r = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_REPLACE);
	if (r.is_null() || int64_t(r->get_meta(SNAME("hlod_hash"), int64_t(0))) != int64_t(p_hash)) {
		return Ref<Resource>();
	}
	return r;
}

Ref<ArrayMesh> HLOD3D::_stand_in(Cell &r_cell, PartGroup p_group, real_t p_error, const String &p_file, int64_t &r_triangles_in, int64_t &r_triangles_out, int &r_cached) {
	if (bake_path.is_empty()) {
		return _build(r_cell, p_group, p_error, r_triangles_in, r_triangles_out);
	}
	const uint64_t h = _parts_hash(r_cell, p_group, p_error);
	Ref<ArrayMesh> m = _load(p_file, h);
	if (m.is_valid()) {
		// Saved: the parts that made its surfaces, in order; their materials as they are now.
		const PackedInt32Array made = m->get_meta(SNAME("hlod_parts"), PackedInt32Array());
		bool ok = made.size() == m->get_surface_count();
		for (int i = 0; ok && i < made.size(); i++) {
			ok = made[i] >= 0 && made[i] < int(r_cell.parts.size());
		}
		if (ok) {
			for (int i = 0; i < made.size(); i++) {
				m->surface_set_material(i, r_cell.parts[made[i]].material);
				r_triangles_out += m->surface_get_array_index_len(i) / 3;
			}
			for (const Part &p : r_cell.parts) {
				if (p.group == p_group) {
					r_triangles_in += p.indices.size() / 3;
				}
			}
			r_cached++;
			return m;
		}
	}
	LocalVector<int> made;
	m = _build(r_cell, p_group, p_error, r_triangles_in, r_triangles_out, &made);
	if (m.is_valid()) {
		PackedInt32Array mp;
		for (const int i : made) {
			mp.push_back(i);
		}
		m->set_meta(SNAME("hlod_parts"), mp);
		_save(m, p_file, h);
	}
	return m;
}

int HLOD3D::_bake_occluders(const LocalVector<Source> &p_sources, Node *p_owner) {
	struct OccCell {
		Vector3 origin;
		PackedVector3Array vertices;
		PackedInt32Array indices;
	};
	HashMap<Vector2i, OccCell> cells;
	HashMap<Mesh *, Pair<PackedVector3Array, PackedInt32Array>> shapes; // per mesh, simplified once
	for (const Source &s : p_sources) {
		if (Object::cast_to<MultiMeshInstance3D>(s.node)) {
			continue; // scatters are small things in many places
		}
		const Vector3 size = s.aabb.size;
		if (MAX(MAX(size.x, size.y), size.z) < occluder_min_size) {
			continue;
		}
		Mesh *key = s.mesh.ptr();
		if (!shapes.has(key)) {
			PackedVector3Array v;
			PackedInt32Array idx;
			for (int k = 0; k < s.mesh->get_surface_count(); k++) {
				if (_material_cutout(_surface_material(s.node, s.mesh, k))) {
					continue;
				}
				const Array arrays = s.mesh->surface_get_arrays(k);
				const PackedVector3Array sv = arrays[Mesh::ARRAY_VERTEX];
				PackedInt32Array si = arrays[Mesh::ARRAY_INDEX];
				if (si.is_empty()) {
					si.resize(sv.size());
					for (int i = 0; i < sv.size(); i++) {
						si.write[i] = i;
					}
				}
				const int base = v.size();
				v.append_array(sv);
				for (int i = 0; i < si.size(); i++) {
					idx.push_back(base + si[i]);
				}
			}
			if (!idx.is_empty() && SurfaceTool::simplify_func && occluder_error > 0.0) {
				// Godot's occluder bake: geometry only, borders locked; small loose parts (window panes) pruned.
				Vector<float> vf;
				vf.resize(v.size() * 3);
				for (int i = 0; i < v.size(); i++) {
					vf.write[i * 3] = v[i].x;
					vf.write[i * 3 + 1] = v[i].y;
					vf.write[i * 3 + 2] = v[i].z;
				}
				PackedInt32Array out;
				out.resize(idx.size());
				float err = 0.0f;
				const size_t n = SurfaceTool::simplify_func((unsigned int *)out.ptrw(), (const unsigned int *)idx.ptr(), idx.size(), vf.ptr(), v.size(), sizeof(float) * 3, 0, occluder_error, SurfaceTool::SIMPLIFY_LOCK_BORDER | SurfaceTool::SIMPLIFY_ERROR_ABSOLUTE | SurfaceTool::SIMPLIFY_PRUNE, &err);
				out.resize(n);
				idx = out;
			}
			SurfaceTool::strip_mesh_arrays(v, idx);
			shapes.insert(key, Pair<PackedVector3Array, PackedInt32Array>(v, idx));
		}
		const Pair<PackedVector3Array, PackedInt32Array> &shape = shapes[key];
		if (shape.second.is_empty()) {
			continue;
		}
		const Vector3 c = s.aabb.get_center();
		const Vector2i ck(int(Math::floor(c.x / cell_size)), int(Math::floor(c.z / cell_size)));
		if (!cells.has(ck)) {
			OccCell oc;
			oc.origin = Vector3((ck.x + 0.5) * cell_size, 0.0, (ck.y + 0.5) * cell_size);
			cells.insert(ck, oc);
		}
		OccCell &oc = cells[ck];
		for (const Transform3D &x : s.xforms) {
			const Transform3D xf = Transform3D(Basis(), -oc.origin) * x;
			const int base = oc.vertices.size();
			for (const Vector3 &pv : shape.first) {
				oc.vertices.push_back(xf.xform(pv));
			}
			for (int i = 0; i < shape.second.size(); i++) {
				oc.indices.push_back(base + shape.second[i]);
			}
		}
	}
	int triangles = 0;
	for (KeyValue<Vector2i, OccCell> &kv : cells) {
		const String file = vformat("O_%d_%d", kv.key.x, kv.key.y);
		uint32_t h = hash_murmur3_buffer(kv.value.vertices.ptr(), kv.value.vertices.size() * sizeof(Vector3));
		h = hash_murmur3_buffer(kv.value.indices.ptr(), kv.value.indices.size() * sizeof(int32_t), h);
		Ref<ArrayOccluder3D> occ = _load(file, h);
		if (occ.is_null()) {
			occ.instantiate();
			occ->set_arrays(kv.value.vertices, kv.value.indices);
			_save(occ, file, h);
		}
		OccluderInstance3D *oi = memnew(OccluderInstance3D);
		oi->set_name(file);
		oi->set_occluder(occ);
		root->add_child(oi);
		if (p_owner) {
			oi->set_owner(p_owner);
		}
		oi->set_global_transform(Transform3D(Basis(), kv.value.origin));
		triangles += kv.value.indices.size() / 3;
	}
	return triangles;
}

void HLOD3D::clear() {
	// Unhang what bake() hung, then drop the cells.
	LocalVector<Node *> stack;
	stack.push_back(this);
	while (!stack.is_empty()) {
		Node *n = stack[stack.size() - 1];
		stack.resize(stack.size() - 1);
		for (int i = 0; i < n->get_child_count(); i++) {
			Node *c = n->get_child(i);
			if (c == root) {
				continue;
			}
			stack.push_back(c);
			Node3D *n3 = Object::cast_to<Node3D>(c);
			if (n3 && n3->has_meta(HLOD_META)) {
				n3->set_visibility_parent(NodePath());
				n3->remove_meta(HLOD_META);
			}
		}
	}
	impostor_nodes.clear();
	impostors_traced = false;
	if (root) {
		root->queue_free();
		remove_child(root);
		root = nullptr;
	}
	Node *old = get_node_or_null(NodePath(HLOD_ROOT));
	if (old) {
		remove_child(old);
		old->queue_free();
	}
	stats = Dictionary();
}

// ---------------------------------------------------------------------------------------------------------------
// Impostor kinds (docs/ideas/impostors-hlod.md).

static const char *IMPOSTOR_META = "_hlod_impostor"; // on an impostor node: its impostor mesh
static const char *TRACED_META = "_hlod_traced"; // on an impostor node: the original, drawn while path traced

int HLOD3D::_triangle_count(const Ref<Mesh> &p_mesh) {
	int n = 0;
	for (int i = 0; i < p_mesh->get_surface_count(); i++) {
		const int idx = p_mesh->surface_get_array_index_len(i);
		n += (idx > 0 ? idx : p_mesh->surface_get_array_len(i)) / 3;
	}
	return n;
}

bool HLOD3D::_impostor_candidate(const Source &p_source) const {
#ifdef MODULE_VEGETATION_ENABLED
	if (!p_source.original || p_source.mesh.is_null() || p_source.xforms.is_empty()) {
		return false;
	}
	if (p_source.mesh->has_meta(SNAME("hlod_impostor")) && !bool(p_source.mesh->get_meta(SNAME("hlod_impostor")))) {
		return false; // the mesh opts out
	}
	if (p_source.node->get_material_override().is_valid()) {
		return false; // the impostor bakes the mesh's own materials
	}
	MeshInstance3D *mi = Object::cast_to<MeshInstance3D>(p_source.node);
	if (mi) {
		for (int i = 0; i < mi->get_surface_override_material_count(); i++) {
			if (mi->get_surface_override_material(i).is_valid()) {
				return false;
			}
		}
	}
	if (_triangle_count(p_source.mesh) < impostor_min_triangles) {
		return false; // cheap enough to merge
	}
	if (!PlantGenerator::can_make_impostor(p_source.mesh)) {
		return false; // a custom shader (a rock's): its look is not the baker's to rebuild, so it merges
	}
	// Compact: no bigger than impostor_max_size at its largest instance (a tree or a boulder, not a street).
	const real_t extent = p_source.mesh->get_aabb().get_longest_axis_size();
	for (const Transform3D &x : p_source.xforms) {
		const Vector3 sc = x.basis.get_scale_abs();
		if (extent * MAX(sc.x, MAX(sc.y, sc.z)) > impostor_max_size) {
			return false;
		}
	}
	return true;
#else
	return false;
#endif
}

uint64_t HLOD3D::_mesh_hash(const Ref<Mesh> &p_mesh, int p_frames, int p_size) {
	uint32_t h = hash_murmur3_one_32(uint32_t(p_frames));
	h = hash_murmur3_one_32(uint32_t(p_size), h);
	h = hash_murmur3_one_32(scan_texture_have_bc7() ? 28 : 27, h); // the impostor baker's version here: bump when its output changes
	h = hash_murmur3_one_32(bool(GLOBAL_GET("rendering/textures/streaming/enabled")) ? 1 : 0, h); // streamed or resident atlases
	for (int s = 0; s < p_mesh->get_surface_count(); s++) {
		const Array a = p_mesh->surface_get_arrays(s);
		const PackedVector3Array v = a[Mesh::ARRAY_VERTEX];
		const PackedVector3Array n = a[Mesh::ARRAY_NORMAL];
		const PackedVector2Array uv = a[Mesh::ARRAY_TEX_UV];
		const PackedColorArray c = a[Mesh::ARRAY_COLOR];
		const PackedInt32Array idx = a[Mesh::ARRAY_INDEX];
		h = hash_murmur3_buffer(v.ptr(), v.size() * sizeof(Vector3), h);
		h = hash_murmur3_buffer(n.ptr(), n.size() * sizeof(Vector3), h);
		h = hash_murmur3_buffer(uv.ptr(), uv.size() * sizeof(Vector2), h);
		h = hash_murmur3_buffer(c.ptr(), c.size() * sizeof(Color), h);
		h = hash_murmur3_buffer(idx.ptr(), idx.size() * sizeof(int32_t), h);
		// CUSTOM0 (a tree's crown occlusion, which the bake keeps), as stored.
		const Variant c0 = a[Mesh::ARRAY_CUSTOM0];
		if (c0.get_type() == Variant::PACKED_BYTE_ARRAY) {
			const PackedByteArray b = c0;
			h = hash_murmur3_buffer(b.ptr(), b.size(), h);
		} else if (c0.get_type() == Variant::PACKED_FLOAT32_ARRAY) {
			const PackedFloat32Array f = c0;
			h = hash_murmur3_buffer(f.ptr(), f.size() * sizeof(float), h);
		}
		// The material as stored: its values, and its textures by path and size (what the bake reads of them).
		const Ref<Material> m = p_mesh->surface_get_material(s);
		if (m.is_null()) {
			continue;
		}
		const Ref<ShaderMaterial> sm = m;
		if (sm.is_valid() && sm->get_shader().is_valid()) {
			h = hash_murmur3_one_32(sm->get_shader()->get_code().hash(), h);
		}
		List<PropertyInfo> props;
		m->get_property_list(&props);
		for (const PropertyInfo &pi : props) {
			if (!(pi.usage & PROPERTY_USAGE_STORAGE)) {
				continue;
			}
			const Variant val = m->get(pi.name);
			h = hash_murmur3_one_32(pi.name.hash(), h);
			if (val.get_type() == Variant::OBJECT) {
				const Ref<Texture2D> tex = val;
				if (tex.is_valid()) {
					h = hash_murmur3_one_32(tex->get_path().hash(), h);
					h = hash_murmur3_one_32(uint32_t(tex->get_width()), h);
					h = hash_murmur3_one_32(uint32_t(tex->get_height()), h);
				}
			} else {
				h = hash_murmur3_one_32(val.hash(), h);
			}
		}
	}
	// Its instanced parts (a tree's shoots): their mesh, and their records with their custom data.
	const Ref<ArrayMesh> am = p_mesh;
	const TypedArray<MultiMesh> parts = am.is_valid() ? am->get_parts() : TypedArray<MultiMesh>();
	for (int i = 0; i < parts.size(); i++) {
		const Ref<MultiMesh> part = parts[i];
		if (part.is_null() || part->get_mesh().is_null()) {
			continue;
		}
		const uint64_t ph = _mesh_hash(part->get_mesh(), p_frames, p_size);
		h = hash_murmur3_one_32(uint32_t(ph >> 32), h);
		const PackedFloat32Array records = RenderingServer::get_singleton()->multimesh_get_buffer(part->get_rid());
		h = hash_murmur3_buffer(records.ptr(), records.size() * sizeof(float), h);
	}
	return (uint64_t(h) << 32) | uint64_t(hash_murmur3_one_32(h, 0x85EBCA6Bu));
}

Ref<Mesh> HLOD3D::_impostor_for(const Ref<Mesh> &p_mesh, int p_size, int &r_cached) {
#ifdef MODULE_VEGETATION_ENABLED
	const uint64_t h = bake_path.is_empty() ? 0 : _mesh_hash(p_mesh, impostor_frames, p_size);
	const String file = vformat("impostor_%016x", h);
	if (!bake_path.is_empty()) {
		const Ref<Mesh> m = _load(file, h);
		if (m.is_valid()) {
			r_cached++;
			return m;
		}
	}
	Ref<ArrayMesh> m = PlantGenerator::make_impostor_filtered(p_mesh, impostor_frames, p_size, true);
	if (m.is_null()) {
		return m;
	}
	// A mesh with no wind response of its own (a rock, a standard material) stands still.
	bool sways = false;
	for (int i = 0; i < p_mesh->get_surface_count() && !sways; i++) {
		const Ref<ShaderMaterial> sm = p_mesh->surface_get_material(i);
		sways = sm.is_valid() && sm->get_shader_parameter(SNAME("stiffness")).get_type() == Variant::FLOAT;
	}
	const Ref<ShaderMaterial> im = m->surface_get_material(0);
	if (!sways && im.is_valid()) {
		im->set_shader_parameter(SNAME("wind_bend"), 0.0f); // plant_impostor.cpp's lean: no bend, no wind.
		im->set_shader_parameter(SNAME("wind_lin"), 0.0f);
	}
	// Block compression where this build has an encoder (BC7, on computers): a quarter of RGBA8's memory.
	// The atlases already carry their mips (the albedo's keep their coverage), which compress() keeps.
	if (im.is_valid() && scan_texture_have_bc7()) {
		static const char *atlases[] = { "impostor_albedo", "impostor_normal", "impostor_shade", "impostor_sun", "impostor_sun_facing" };
		for (const char *name : atlases) {
			const Ref<Texture2D> tex = im->get_shader_parameter(StringName(name));
			Ref<Image> img = tex.is_valid() ? tex->get_image() : Ref<Image>();
			if (img.is_null() || img->is_compressed()) {
				continue;
			}
			img = img->duplicate();
			if (scan_image_compress_bc7(img)) {
				im->set_shader_parameter(StringName(name), ImageTexture::create_from_image(img));
			}
		}
	}
	// Baked atlases stream (texture streaming, GPU mip feedback through the shader's STREAMING_UV): far or unseen
	// kinds keep only the mips they draw, so many species cost what the screen shows, not 16 MB each.
	// The .stex holds the same mips and blocks, so a settled frame matches the resident one.
	if (im.is_valid() && !bake_path.is_empty() && bool(GLOBAL_GET("rendering/textures/streaming/enabled"))) {
		static const char *atlases[] = { "impostor_albedo", "impostor_normal", "impostor_shade", "impostor_sun", "impostor_sun_facing" };
		DirAccess::make_dir_recursive_absolute(ProjectSettings::get_singleton()->globalize_path(bake_path));
		for (const char *name : atlases) {
			const Ref<Texture2D> tex = im->get_shader_parameter(StringName(name));
			const Ref<Image> img = tex.is_valid() ? tex->get_image() : Ref<Image>();
			if (img.is_null()) {
				continue;
			}
			const String tex_path = bake_path.path_join(file + "_" + String(name).trim_prefix("impostor_") + ".stex");
			if (StreamedTexture2D::save_image_to_file(tex_path, img) != OK) {
				continue;
			}
			const Ref<Texture2D> streamed = ResourceLoader::load(tex_path, "", ResourceFormatLoader::CACHE_MODE_REPLACE);
			if (streamed.is_valid()) {
				im->set_shader_parameter(StringName(name), streamed);
			}
		}
	}
	// The original rides on the node (TRACED_META), not in the saved impostor.
	m->remove_meta(SNAME("impostor_of"));
	_save(m, file, h);
	return m;
#else
	return Ref<Mesh>();
#endif
}

bool HLOD3D::_path_traced() const {
	Viewport *vp = get_viewport();
	if (!vp || !vp->is_using_pathtracing()) {
		return false;
	}
	// The environment the view renders with (WeatherSkyMaterial::find_environment's order).
	Ref<Environment> env;
	Camera3D *cam = vp->get_camera_3d();
	if (cam && cam->get_environment().is_valid()) {
		env = cam->get_environment();
	}
	const Ref<World3D> world = vp->find_world_3d();
	if (env.is_null() && world.is_valid()) {
		env = world->get_environment().is_valid() ? world->get_environment() : world->get_fallback_environment();
	}
	return env.is_valid() && env->is_pathtracing_enabled();
}

void HLOD3D::_find_impostor_nodes() {
	impostor_nodes.clear();
	motion_nodes_found = false;
	impostors_found = true;
	Node *r = root ? root : get_node_or_null(NodePath(HLOD_ROOT));
	if (!r) {
		return;
	}
	for (int i = 0; i < r->get_child_count(); i++) {
		MultiMeshInstance3D *mmi = Object::cast_to<MultiMeshInstance3D>(r->get_child(i));
		if (mmi && mmi->has_meta(IMPOSTOR_META)) {
			impostor_nodes.push_back(mmi->get_instance_id());
		}
	}
}

// Raster draws the impostors; the path tracer gets the meshes themselves, at the same places and switch, so it
// traces what it would without HLOD (VegetationField3D's impostor cells do the same).
void HLOD3D::_show_impostors(bool p_traced) {
	impostors_traced = p_traced;
	for (const ObjectID &id : impostor_nodes) {
		MultiMeshInstance3D *mmi = Object::cast_to<MultiMeshInstance3D>(ObjectDB::get_instance(id));
		if (!mmi || mmi->get_multimesh().is_null()) {
			continue;
		}
		const Ref<Mesh> m = mmi->get_meta(p_traced ? TRACED_META : IMPOSTOR_META, Ref<Mesh>());
		if (m.is_valid() && mmi->get_multimesh()->get_mesh() != m) {
			mmi->get_multimesh()->set_mesh(m);
		}
	}
}

void HLOD3D::_motion_bound_step(double p_delta) {
#ifdef MODULE_VEGETATION_ENABLED
	if (Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	motion_bound_clock -= p_delta;
	if (motion_bound_clock > 0.0) {
		return;
	}
	motion_bound_clock = 0.5;
	const float speed = VegetationMotionBound::wind_speed_bound();
	if (speed != motion_bound_speed || VegetationMotionBound::wind_response() != motion_bound_response) {
		motion_bound_speed = speed;
		motion_bound_response = VegetationMotionBound::wind_response();
		motion_offsets.clear();
	}
	if (!motion_nodes_found) {
		// The originals hung on impostor nodes: plants (the kinds PlantGenerator can make an impostor of). Only those
		// whose bound nobody declared; this node sets them from now on.
		motion_nodes_found = true;
		motion_originals.clear();
		motion_node_scales.clear();
		HashSet<ObjectID> nodes;
		for (const ObjectID &id : impostor_nodes) {
			nodes.insert(id);
		}
		LocalVector<Node *> stack;
		stack.push_back(this);
		while (!stack.is_empty()) {
			Node *n = stack[stack.size() - 1];
			stack.resize(stack.size() - 1);
			for (int i = 0; i < n->get_child_count(); i++) {
				stack.push_back(n->get_child(i));
			}
			GeometryInstance3D *gi = Object::cast_to<GeometryInstance3D>(n);
			if (!gi || !gi->has_meta(HLOD_META) || gi->get_visibility_parent().is_empty() || gi->get_vertex_motion_bound() >= 0.0f) {
				continue;
			}
			const Node *parent = gi->get_node_or_null(gi->get_visibility_parent());
			if (parent && nodes.has(parent->get_instance_id())) {
				motion_originals.push_back(gi->get_instance_id());
			}
		}
	}
	const auto offset_of = [&](const Ref<Mesh> &p_mesh, bool p_impostor) {
		const float *found = motion_offsets.getptr(p_mesh->get_instance_id());
		if (found) {
			return *found;
		}
		return motion_offsets.insert(p_mesh->get_instance_id(), VegetationMotionBound::mesh_offset(p_mesh, speed, p_impostor))->value;
	};
	for (const ObjectID &id : impostor_nodes) {
		MultiMeshInstance3D *mmi = Object::cast_to<MultiMeshInstance3D>(ObjectDB::get_instance(id));
		const Ref<MultiMesh> mm = mmi ? mmi->get_multimesh() : Ref<MultiMesh>();
		const Ref<Mesh> mesh = mm.is_valid() ? mm->get_mesh() : Ref<Mesh>();
		if (mesh.is_null()) {
			continue;
		}
		const float *scale = motion_node_scales.getptr(id);
		if (!scale) {
			float s = 0.0f;
			for (int i = 0; i < mm->get_instance_count(); i++) {
				const Basis b = mm->get_instance_transform(i).basis;
				s = MAX(s, MAX(b.get_column(0).length(), MAX(b.get_column(1).length(), b.get_column(2).length())));
			}
			scale = &motion_node_scales.insert(id, s)->value;
		}
		const bool impostor = mesh == Ref<Mesh>(mmi->get_meta(IMPOSTOR_META, Ref<Mesh>()));
		VegetationMotionBound::set_bound(mmi, VegetationMotionBound::settle(mmi->get_vertex_motion_bound(), offset_of(mesh, impostor) * *scale));
	}
	for (const ObjectID &id : motion_originals) {
		GeometryInstance3D *gi = Object::cast_to<GeometryInstance3D>(ObjectDB::get_instance(id));
		Ref<Mesh> mesh;
		if (MeshInstance3D *mi = Object::cast_to<MeshInstance3D>(gi)) {
			if (mi->get_skin().is_valid() || !mi->get_skeleton_path().is_empty()) {
				continue; // Rigged: TreeWind3D bounds them from their poses.
			}
			mesh = mi->get_mesh();
			for (int i = 0; i < mi->get_surface_override_material_count(); i++) {
				if (mi->get_surface_override_material(i).is_valid()) {
					mesh = Ref<Mesh>(); // An override's shader may move vertices: left unknown.
					break;
				}
			}
		} else if (MultiMeshInstance3D *mmi = Object::cast_to<MultiMeshInstance3D>(gi)) {
			const Ref<MultiMesh> mm = mmi->get_multimesh();
			if (mm.is_null() || mm->get_bones_per_instance() > 1) {
				continue;
			}
			mesh = mm->get_mesh();
		}
		if (mesh.is_null() || gi->get_material_override().is_valid() || gi->get_material_overlay().is_valid()) {
			continue; // An override's shader may move vertices: left unknown.
		}
		const Basis b = gi->get_global_basis();
		const float scale = MAX(b.get_column(0).length(), MAX(b.get_column(1).length(), b.get_column(2).length()));
		VegetationMotionBound::set_bound(gi, VegetationMotionBound::settle(gi->get_vertex_motion_bound(), offset_of(mesh, false) * scale));
	}
#endif
}

void HLOD3D::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_READY: {
			// A saved scene's cells: find their impostor nodes and draw what the view needs.
			_find_impostor_nodes();
			if (!impostor_nodes.is_empty()) {
				_show_impostors(_path_traced());
				set_process_internal(true);
			}
		} break;
		case NOTIFICATION_INTERNAL_PROCESS: {
			if (impostor_nodes.is_empty()) {
				break;
			}
			impostor_check += get_process_delta_time();
			if (impostor_check >= 0.25) {
				impostor_check = 0.0;
				const bool traced = _path_traced();
				if (traced != impostors_traced) {
					_show_impostors(traced);
				}
			}
			_motion_bound_step(get_process_delta_time());
		} break;
		case NOTIFICATION_EDITOR_PRE_SAVE: {
			// The scene keeps the impostors; the meshes come back after the save.
			if (impostors_traced) {
				_show_impostors(false);
				impostors_traced = true;
			}
		} break;
		case NOTIFICATION_EDITOR_POST_SAVE: {
			if (impostors_traced) {
				_show_impostors(true);
			}
		} break;
	}
}

// One MultiMesh of impostors per cell and kind (bake()); the originals hang on it.
Dictionary HLOD3D::_make_impostor_nodes(Node3D *p_root, Node *p_owner, LocalVector<ImpostorKind> &r_kinds, HashMap<Vector3i, ImpostorCell> &r_cells) {
	Dictionary st;
	if (r_cells.is_empty()) {
		return st;
	}
	const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
	const bool traced = is_inside_tree() && _path_traced();
	int cached = 0;
	int made_kinds = 0;
	int64_t texels = 0;
	Array per_kind;
	for (uint32_t k = 0; k < r_kinds.size(); k++) {
		ImpostorKind &kind = r_kinds[k];
		bool used = false;
		for (const KeyValue<Vector3i, ImpostorCell> &kv : r_cells) {
			used = used || kv.value.kind == int(k);
		}
		if (!used) {
			continue;
		}
		kind.impostor = _impostor_for(kind.mesh, kind.frame_size, cached);
		if (kind.impostor.is_null()) {
			continue;
		}
		made_kinds++;
		const int atlas = kind.frame_size * impostor_frames;
		const Ref<ShaderMaterial> impostor_material = kind.impostor->surface_get_material(0);
		const bool has_sun = impostor_material.is_valid() && Object::cast_to<Texture2D>(impostor_material->get_shader_parameter("impostor_sun")) != nullptr;
		texels += int64_t(atlas) * atlas * (has_sun ? 5 : 3); // RGBA8 atlases: albedo, normal, shade and, for leaves, the sun's two
		Dictionary d;
		d["triangles"] = _triangle_count(kind.mesh);
		d["radius"] = kind.radius * kind.scale_max;
		d["frame_size"] = kind.frame_size;
		d["begin"] = kind.begin;
		per_kind.push_back(d);
	}
	int nodes = 0;
	int instances = 0;
	int unhung = 0;
	for (KeyValue<Vector3i, ImpostorCell> &kv : r_cells) {
		ImpostorCell &ic = kv.value;
		const ImpostorKind &kind = r_kinds[ic.kind];
		if (kind.impostor.is_null()) {
			unhung += ic.children.size(); // no impostor: the originals stay as they are
			continue;
		}
		Ref<MultiMesh> mm;
		mm.instantiate();
		mm->set_transform_format(MultiMesh::TRANSFORM_3D);
		mm->set_use_colors(!ic.colors.is_empty());
		mm->set_mesh(traced ? kind.mesh : kind.impostor);
		mm->set_instance_count(ic.xforms.size());
		const Transform3D to_cell(Basis(), -ic.origin);
		// The node's box: every instance's bounding sphere's box, so it does not change when the mesh is swapped.
		const AABB unit(kind.mesh->get_aabb().get_center() - Vector3(kind.radius, kind.radius, kind.radius), Vector3(kind.radius, kind.radius, kind.radius) * 2.0);
		AABB box;
		for (uint32_t i = 0; i < ic.xforms.size(); i++) {
			const Transform3D x = to_cell * ic.xforms[i];
			mm->set_instance_transform(i, x);
			if (!ic.colors.is_empty()) {
				mm->set_instance_color(i, ic.colors[i]);
			}
			box = i == 0 ? x.xform(unit) : box.merge(x.xform(unit));
		}
		MultiMeshInstance3D *mmi = memnew(MultiMeshInstance3D);
		mmi->set_name(vformat("L0_%d_%d_imp%d", kv.key.x, kv.key.y, ic.kind) + (ic.casts ? "" : "_unshadowed"));
		mmi->set_multimesh(mm);
		p_root->add_child(mmi);
		if (p_owner) {
			mmi->set_owner(p_owner);
		}
		mmi->set_global_transform(Transform3D(Basis(), ic.origin));
		mmi->set_custom_aabb(box);
		mmi->set_cast_shadows_setting(ic.casts ? GeometryInstance3D::SHADOW_CASTING_SETTING_ON : GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
		// Godot measures the switch to the box's centre: every instance is past the kind's begin when it switches.
		const real_t begin = kind.begin + box.size.length() * 0.5;
		mmi->set_visibility_range_begin(begin);
		mmi->set_visibility_range_begin_margin(begin * margin);
		mmi->set_visibility_range_end(kind.end + box.size.length() * 0.5);
		// The originals fade out over the impostor (dithered in the opaque passes where the project's
		// rendering/visibility_range/dithered_fade is on): no pop at the switch.
		mmi->set_visibility_range_fade_mode(impostor_fade ? GeometryInstance3D::VISIBILITY_RANGE_FADE_DEPENDENCIES : GeometryInstance3D::VISIBILITY_RANGE_FADE_DISABLED);
		mmi->set_meta(IMPOSTOR_META, kind.impostor);
		mmi->set_meta(TRACED_META, kind.mesh);
		for (GeometryInstance3D *child : ic.children) {
			child->set_visibility_parent(child->get_path_to(mmi));
			child->set_meta(HLOD_META, true);
		}
		impostor_nodes.push_back(mmi->get_instance_id());
		nodes++;
		instances += ic.xforms.size();
	}
	impostors_traced = traced;
	impostors_found = true;
	motion_nodes_found = false;
	if (!impostor_nodes.is_empty()) {
		set_process_internal(true);
	}
	st["kinds"] = made_kinds;
	st["kinds_loaded"] = cached;
	st["nodes"] = nodes;
	st["instances"] = instances;
	st["unhung"] = unhung;
	st["texture_mb"] = double(texels) * (scan_texture_have_bc7() ? 1.0 : 4.0) * 4.0 / 3.0 / (1024.0 * 1024.0); // with mips
	st["per_kind"] = per_kind;
	st["bake_msec"] = (OS::get_singleton()->get_ticks_usec() - t0) / 1000.0;
	return st;
}

static MeshInstance3D *_cell_node(Node3D *p_root, Node *p_owner, const String &p_name, const Ref<Mesh> &p_mesh, const Vector3 &p_origin, const AABB &p_aabb, real_t p_begin, real_t p_margin, GeometryInstance3D::ShadowCastingSetting p_shadow) {
	MeshInstance3D *mi = memnew(MeshInstance3D);
	mi->set_name(p_name);
	mi->set_mesh(p_mesh);
	p_root->add_child(mi);
	if (p_owner) {
		mi->set_owner(p_owner);
	}
	mi->set_global_transform(Transform3D(Basis(), p_origin));
	// One box for every node of a cell, so they switch on the same distance (Godot measures to the box's centre).
	mi->set_custom_aabb(p_aabb);
	mi->set_cast_shadows_setting(p_shadow);
	mi->set_visibility_range_begin(p_begin);
	mi->set_visibility_range_begin_margin(p_begin * p_margin);
	mi->set_visibility_range_fade_mode(GeometryInstance3D::VISIBILITY_RANGE_FADE_DISABLED);
	return mi;
}

Dictionary HLOD3D::bake() {
	ERR_FAIL_COND_V_MSG(!is_inside_tree(), Dictionary(), "HLOD3D: bake() needs the node in the tree.");
	const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
	clear();
	LocalVector<Source> sources;
	int skipped = 0;
	_collect(this, sources, skipped);
	// Impostor kinds: compact, heavy meshes (trees, dense rocks) are drawn at level 0 as octahedral impostors per cell
	// (Unreal's Instancing HLOD with an impostor mesh; Simplygon: never merge or remesh foliage), not merged.
	LocalVector<ImpostorKind> kinds;
	if (impostors) {
		HashMap<Mesh *, int> kind_of;
		for (Source &s : sources) {
			if (!_impostor_candidate(s)) {
				continue;
			}
			if (!kind_of.has(s.mesh.ptr())) {
				ImpostorKind k;
				k.mesh = s.mesh;
				k.radius = MAX(s.mesh->get_aabb().size.length() * 0.5, (real_t)0.01);
				k.scale_min = 1e30;
				k.scale_max = 0.0;
				kind_of.insert(s.mesh.ptr(), kinds.size());
				kinds.push_back(k);
			}
			s.kind = kind_of[s.mesh.ptr()];
			ImpostorKind &k = kinds[s.kind];
			for (const Transform3D &x : s.xforms) {
				const Vector3 sc = x.basis.get_scale_abs();
				k.scale_min = MIN(k.scale_min, MIN(sc.x, MIN(sc.y, sc.z)));
				k.scale_max = MAX(k.scale_max, MAX(sc.x, MAX(sc.y, sc.z)));
			}
		}
		// The pixel rule: a frame texel (the view's 2 r over frame_size texels) at most the error at the switch, so the
		// impostor is never blurrier than a pixel where it starts. Past 256 texels a view, it starts later instead.
		const real_t px1 = 2.0 * Math::tan(Math::deg_to_rad(30.0)) / 2160.0; // a pixel per metre of distance
		for (ImpostorKind &k : kinds) {
			const real_t width = 2.0 * k.radius * k.scale_max;
			k.begin = MAX(distance, (real_t)1.0);
			// Where it starts: the switch less its margin (the impostor shows from there, fading the originals out
			// over the margin each side of the switch, or as hysteresis when approaching).
			const real_t err = MAX(error_at(k.begin * (1.0 - margin)), (real_t)1e-6);
			k.frame_size = CLAMP((int)Math::next_power_of_2((uint32_t)Math::ceil(width / err)), 32, 256);
			if (width / k.frame_size > err) {
				k.begin *= (width / k.frame_size) / err;
			}
			k.end = 2.0 * k.radius * k.scale_min / (0.5 * px1); // under half a pixel
		}
	}
	// A mesh placed many times already draws as one instanced call per material; merging it per cell would trade
	// that one call for one per cell. It joins from level 1, where its cells hold far more than they cost.
	int kept = 0;
	if (keep_instanced > 0 && levels > 1) {
		HashMap<Mesh *, int> uses;
		for (const Source &s : sources) {
			if (Object::cast_to<MeshInstance3D>(s.node)) {
				uses[s.mesh.ptr()] = (uses.has(s.mesh.ptr()) ? uses[s.mesh.ptr()] : 0) + 1;
			}
		}
		for (Source &s : sources) {
			s.shared = s.kind < 0 && Object::cast_to<MeshInstance3D>(s.node) && uses[s.mesh.ptr()] >= keep_instanced;
			kept += s.shared ? 1 : 0;
		}
	}

	Node *owner = nullptr;
	if (Engine::get_singleton()->is_editor_hint()) {
		owner = get_owner() ? get_owner() : this;
	}
	Node3D *r = memnew(Node3D);
	r->set_name(HLOD_ROOT);
	add_child(r);
	if (owner) {
		r->set_owner(owner);
	}
	r->set_as_top_level(true);
	r->set_global_transform(Transform3D());
	root = r;

	Array per_level;
	// Level 0 from the originals; each next level from the one before (meshoptimizer's guide: simplify each level
	// from the previous), its cells twice as wide.
	LocalVector<Source> level_sources(sources);
	HashMap<Mesh *, Geometry3D::MeshData> hulls;
	HashMap<Vector3i, ImpostorCell> impostor_cells; // (cell x, cell z, kind x 2, + 1 without a shadow)
	for (int level = 0; level < levels; level++) {
		const real_t size = cell_size * Math::pow(2.0, (double)level);
		const real_t begin = distance * Math::pow((double)level_scale, (double)level);
		const real_t error = error_at(begin);
		const bool hull_level = hull_shadows && begin >= shadow_hull_distance;
		HashMap<Vector2i, Cell> cells;
		LocalVector<Source> next_sources;
		// Per merged mesh: its largest instance scale (its reduction's error is in its own units) and its triangles.
		HashMap<Mesh *, real_t> mesh_scale;
		HashMap<Mesh *, int64_t> mesh_triangles;
		int64_t tris_source = 0;
		for (const Source &s : level_sources) {
			const Vector3 c = s.aabb.get_center();
			const Vector2i key(int(Math::floor(c.x / size)), int(Math::floor(c.z / size)));
			if (level == 0 && s.kind >= 0) {
				// Its kind's impostors in this cell: the whole source hangs on one node, as a merged source on its cell.
				const Vector3i ik(key.x, key.y, s.kind * 2 + (s.casts ? 0 : 1));
				if (!impostor_cells.has(ik)) {
					ImpostorCell ic;
					ic.kind = s.kind;
					ic.casts = s.casts;
					ic.origin = Vector3((key.x + 0.5) * size, 0.0, (key.y + 0.5) * size);
					impostor_cells.insert(ik, ic);
				}
				ImpostorCell &ic = impostor_cells[ik];
				if (!s.colors.is_empty()) {
					while (ic.colors.size() < ic.xforms.size()) {
						ic.colors.push_back(Color(1, 1, 1, 1)); // instances of sources without colours
					}
				}
				const bool colored = !s.colors.is_empty() || !ic.colors.is_empty();
				for (uint32_t i = 0; i < s.xforms.size(); i++) {
					ic.xforms.push_back(s.xforms[i]);
					if (colored) {
						ic.colors.push_back(i < s.colors.size() ? s.colors[i] : Color(1, 1, 1, 1));
					}
				}
				ic.children.push_back(s.node);
				continue; // impostors are two triangles: they join no coarser level
			}
			if (level == 0 && s.shared) {
				next_sources.push_back(s); // joins at level 1
				continue;
			}
			if (!cells.has(key)) {
				Cell cell;
				cell.origin = Vector3((key.x + 0.5) * size, 0.0, (key.y + 0.5) * size);
				cells.insert(key, cell);
			}
			Cell &cell = cells[key];
			cell.children.push_back(s.node);
			if (s.hull_only) {
				continue;
			}
			if (!mesh_triangles.has(s.mesh.ptr())) {
				int64_t t = 0;
				for (int si = 0; si < s.mesh->get_surface_count(); si++) {
					const int il = s.mesh->surface_get_array_index_len(si);
					t += (il > 0 ? il : s.mesh->surface_get_array_len(si)) / 3;
				}
				mesh_triangles.insert(s.mesh.ptr(), t);
				mesh_scale.insert(s.mesh.ptr(), 0.0);
			}
			tris_source += mesh_triangles[s.mesh.ptr()] * int64_t(s.xforms.size());
			for (uint32_t i = 0; i < s.xforms.size(); i++) {
				const Transform3D &x = s.xforms[i];
				const Vector3 sc = x.basis.get_scale_abs();
				real_t &ms = mesh_scale[s.mesh.ptr()];
				ms = MAX(ms, MAX(sc.x, MAX(sc.y, sc.z)));
				cell.pending.push_back(Pair<const Source *, uint32_t>(&s, i));
				if (s.original && hull_shadows && _group_of(s) == PART_OPAQUE) {
					_append_hull(cell, s, x, hulls);
				}
			}
			// A finer cell's hulls, as they are.
			const int base = cell.hull_vertices.size();
			for (const Vector3 &v : s.hull_vertices) {
				cell.hull_vertices.push_back(v - cell.origin);
			}
			for (int i = 0; i < s.hull_indices.size(); i++) {
				cell.hull_indices.push_back(base + s.hull_indices[i]);
			}
		}
		int64_t tris_in = 0, tris_out = 0;
		int hull_tris = 0, made = 0, cached = 0;
		// The level's error, half spent reducing each mesh before the merge, half on the merged cell.
		HashMap<Mesh *, LocalVector<Array>> reduced;
		for (KeyValue<Vector2i, Cell> &kv : cells) {
			Cell &cell = kv.value;
			const String name = vformat("L%d_%d_%d", level, kv.key.x, kv.key.y);
			for (const Pair<const Source *, uint32_t> &e : cell.pending) {
				Mesh *mk = e.first->mesh.ptr();
				if (!reduced.has(mk)) {
					reduced.insert(mk, _reduced_surfaces(e.first->mesh, 0.5 * error / MAX(mesh_scale[mk], (real_t)1e-6)));
				}
				_append(cell, *e.first, e.second, reduced);
			}
			cell.pending.reset();
			const Ref<ArrayMesh> opaque = _stand_in(cell, PART_OPAQUE, 0.5 * error, name, tris_in, tris_out, cached);
			const Ref<ArrayMesh> cutout = _stand_in(cell, PART_CUTOUT, 0.5 * error, name + "_cutout", tris_in, tris_out, cached);
			const Ref<ArrayMesh> unshadowed = _stand_in(cell, PART_UNSHADOWED, 0.5 * error, name + "_unshadowed", tris_in, tris_out, cached);
			// This cell's merged geometry is in its stand-ins now: free it before the next cell is appended.
			cell.parts.reset();
			cell.part_of.clear();
			cell.cutout_part_of.clear();
			cell.unshadowed_part_of.clear();
			const bool hull = hull_level && !cell.hull_indices.is_empty();
			// Hulls from inside this level (its successor starts past shadow_hull_distance): the stand-in casts until
			// that distance through a shadow-only copy, the hulls after it, as the cell's own switch does.
			const bool last = level + 1 >= levels;
			const bool mid_hull = hull_shadows && !hull_level && opaque.is_valid() && !cell.hull_indices.is_empty() && (last || shadow_hull_distance < begin * level_scale);
			MeshInstance3D *hull_node = nullptr;
			MeshInstance3D *shadow_node = nullptr;
			LocalVector<MeshInstance3D *> nodes;
			MeshInstance3D *primary = nullptr;
			if (opaque.is_valid()) {
				primary = _cell_node(r, owner, name, opaque, cell.origin, cell.aabb, begin, margin, (hull || mid_hull) ? GeometryInstance3D::SHADOW_CASTING_SETTING_OFF : GeometryInstance3D::SHADOW_CASTING_SETTING_ON);
				nodes.push_back(primary);
				if (mid_hull) {
					shadow_node = _cell_node(r, owner, name + "_shadow", opaque, cell.origin, cell.aabb, begin, margin, GeometryInstance3D::SHADOW_CASTING_SETTING_SHADOWS_ONLY);
					shadow_node->set_visibility_range_end(shadow_hull_distance);
					shadow_node->set_visibility_range_end_margin(shadow_hull_distance * margin);
					nodes.push_back(shadow_node);
				}
			}
			if (cutout.is_valid()) {
				MeshInstance3D *mi = _cell_node(r, owner, name + "_cutout", cutout, cell.origin, cell.aabb, begin, margin, GeometryInstance3D::SHADOW_CASTING_SETTING_ON);
				nodes.push_back(mi);
				if (!primary) {
					primary = mi;
				}
			}
			if (unshadowed.is_valid()) {
				MeshInstance3D *mi = _cell_node(r, owner, name + "_unshadowed", unshadowed, cell.origin, cell.aabb, begin, margin, GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
				nodes.push_back(mi);
				if (!primary) {
					primary = mi;
				}
			}
			if (!primary) {
				continue;
			}
			made++;
			if (hull || mid_hull) {
				uint32_t hh = hash_murmur3_buffer(cell.hull_vertices.ptr(), cell.hull_vertices.size() * sizeof(Vector3));
				hh = hash_murmur3_buffer(cell.hull_indices.ptr(), cell.hull_indices.size() * sizeof(int32_t), hh);
				Ref<ArrayMesh> hm = _load(name + "_hull", hh);
				if (hm.is_null()) {
					hm.instantiate();
					Array arrays;
					arrays.resize(Mesh::ARRAY_MAX);
					arrays[Mesh::ARRAY_VERTEX] = cell.hull_vertices;
					arrays[Mesh::ARRAY_INDEX] = cell.hull_indices;
					hm->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays);
					_save(hm, name + "_hull", hh);
				}
				const real_t from = mid_hull ? shadow_hull_distance : begin;
				hull_node = _cell_node(r, owner, name + "_hull", hm, cell.origin, cell.aabb, from, margin, GeometryInstance3D::SHADOW_CASTING_SETTING_SHADOWS_ONLY);
				nodes.push_back(hull_node);
				hull_tris += cell.hull_indices.size() / 3;
			}
			// The cell's other nodes follow its primary's parent too, so the whole cell switches as one.
			for (GeometryInstance3D *child : cell.children) {
				child->set_visibility_parent(child->get_path_to(primary));
				child->set_meta(HLOD_META, true);
			}
			// The next level takes every node of this cell: the stand-ins to merge, the hull node only to hang it.
			for (MeshInstance3D *mi : nodes) {
				Source s;
				s.original = false;
				s.node = mi;
				s.mesh = mi->get_mesh();
				s.xforms.push_back(mi->get_global_transform());
				s.aabb = mi->get_global_transform().xform(cell.aabb);
				s.cutout = cutout.is_valid() && mi->get_mesh() == cutout;
				s.casts = unshadowed.is_null() || mi->get_mesh() != unshadowed; // the opaque one's node may leave its shadow to the hulls
				s.hull_only = mi == hull_node || mi == shadow_node; // hung only
				if (mi == primary) {
					for (const Vector3 &v : cell.hull_vertices) {
						s.hull_vertices.push_back(v + cell.origin);
					}
					s.hull_indices = cell.hull_indices;
				}
				next_sources.push_back(s);
			}
		}
		Dictionary d;
		d["cell_size"] = size;
		d["distance"] = begin;
		d["error"] = error;
		d["cells"] = made;
		d["triangles_source"] = tris_source; // the merged sources' own triangles
		d["triangles_in"] = tris_in; // after each mesh's reduction, into the cells' merge
		d["triangles_out"] = tris_out;
		d["hull_triangles"] = hull_tris;
		d["cells_loaded"] = cached;
		per_level.push_back(d);
		if (level == 0 && !impostor_cells.is_empty()) {
			d["impostor_cells"] = (int)impostor_cells.size();
		}
		level_sources = next_sources;
		if (level_sources.is_empty()) {
			break;
		}
	}
	const Dictionary impostor_stats = _make_impostor_nodes(r, owner, kinds, impostor_cells);
	const int occluder_triangles = occluders ? _bake_occluders(sources, owner) : 0;
	stats = Dictionary();
	stats["occluder_triangles"] = occluder_triangles;
	stats["sources"] = (int)sources.size();
	stats["skipped"] = skipped;
	stats["kept_instanced"] = kept;
	stats["levels"] = per_level;
	stats["impostors"] = impostor_stats;
	stats["bake_msec"] = (OS::get_singleton()->get_ticks_usec() - t0) / 1000.0;
	return stats;
}

void HLOD3D::set_cell_size(real_t p_size) {
	cell_size = MAX(p_size, (real_t)1.0);
}

void HLOD3D::set_distance(real_t p_distance) {
	distance = MAX(p_distance, (real_t)0.0);
}

void HLOD3D::set_levels(int p_levels) {
	levels = CLAMP(p_levels, 1, 8);
}

void HLOD3D::set_level_scale(real_t p_scale) {
	level_scale = MAX(p_scale, (real_t)1.0);
}

void HLOD3D::set_error_pixels(real_t p_pixels) {
	error_pixels = MAX(p_pixels, (real_t)0.0);
}

void HLOD3D::set_hull_shadows(bool p_enable) {
	hull_shadows = p_enable;
}

void HLOD3D::set_shadow_hull_distance(real_t p_distance) {
	shadow_hull_distance = MAX(p_distance, (real_t)0.0);
}

void HLOD3D::set_keep_instanced(int p_count) {
	keep_instanced = MAX(p_count, 0);
}

void HLOD3D::set_margin(real_t p_margin) {
	margin = CLAMP(p_margin, (real_t)0.0, (real_t)1.0);
}

void HLOD3D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_cell_size", "size"), &HLOD3D::set_cell_size);
	ClassDB::bind_method(D_METHOD("get_cell_size"), &HLOD3D::get_cell_size);
	ClassDB::bind_method(D_METHOD("set_distance", "distance"), &HLOD3D::set_distance);
	ClassDB::bind_method(D_METHOD("get_distance"), &HLOD3D::get_distance);
	ClassDB::bind_method(D_METHOD("set_levels", "levels"), &HLOD3D::set_levels);
	ClassDB::bind_method(D_METHOD("get_levels"), &HLOD3D::get_levels);
	ClassDB::bind_method(D_METHOD("set_level_scale", "scale"), &HLOD3D::set_level_scale);
	ClassDB::bind_method(D_METHOD("get_level_scale"), &HLOD3D::get_level_scale);
	ClassDB::bind_method(D_METHOD("set_error_pixels", "pixels"), &HLOD3D::set_error_pixels);
	ClassDB::bind_method(D_METHOD("get_error_pixels"), &HLOD3D::get_error_pixels);
	ClassDB::bind_method(D_METHOD("set_hull_shadows", "enable"), &HLOD3D::set_hull_shadows);
	ClassDB::bind_method(D_METHOD("is_hull_shadows"), &HLOD3D::is_hull_shadows);
	ClassDB::bind_method(D_METHOD("set_shadow_hull_distance", "distance"), &HLOD3D::set_shadow_hull_distance);
	ClassDB::bind_method(D_METHOD("get_shadow_hull_distance"), &HLOD3D::get_shadow_hull_distance);
	ClassDB::bind_method(D_METHOD("set_margin", "margin"), &HLOD3D::set_margin);
	ClassDB::bind_method(D_METHOD("get_margin"), &HLOD3D::get_margin);
	ClassDB::bind_method(D_METHOD("set_occluders", "enable"), &HLOD3D::set_occluders);
	ClassDB::bind_method(D_METHOD("is_occluders"), &HLOD3D::is_occluders);
	ClassDB::bind_method(D_METHOD("set_occluder_min_size", "size"), &HLOD3D::set_occluder_min_size);
	ClassDB::bind_method(D_METHOD("get_occluder_min_size"), &HLOD3D::get_occluder_min_size);
	ClassDB::bind_method(D_METHOD("set_occluder_error", "error"), &HLOD3D::set_occluder_error);
	ClassDB::bind_method(D_METHOD("get_occluder_error"), &HLOD3D::get_occluder_error);
	ClassDB::bind_method(D_METHOD("set_bake_path", "path"), &HLOD3D::set_bake_path);
	ClassDB::bind_method(D_METHOD("get_bake_path"), &HLOD3D::get_bake_path);
	ClassDB::bind_method(D_METHOD("set_keep_instanced", "count"), &HLOD3D::set_keep_instanced);
	ClassDB::bind_method(D_METHOD("get_keep_instanced"), &HLOD3D::get_keep_instanced);
	ClassDB::bind_method(D_METHOD("set_impostors", "enable"), &HLOD3D::set_impostors);
	ClassDB::bind_method(D_METHOD("is_impostors"), &HLOD3D::is_impostors);
	ClassDB::bind_method(D_METHOD("set_impostor_max_size", "size"), &HLOD3D::set_impostor_max_size);
	ClassDB::bind_method(D_METHOD("get_impostor_max_size"), &HLOD3D::get_impostor_max_size);
	ClassDB::bind_method(D_METHOD("set_impostor_min_triangles", "count"), &HLOD3D::set_impostor_min_triangles);
	ClassDB::bind_method(D_METHOD("get_impostor_min_triangles"), &HLOD3D::get_impostor_min_triangles);
	ClassDB::bind_method(D_METHOD("set_impostor_frames", "frames"), &HLOD3D::set_impostor_frames);
	ClassDB::bind_method(D_METHOD("set_impostor_fade", "enable"), &HLOD3D::set_impostor_fade);
	ClassDB::bind_method(D_METHOD("is_impostor_fade"), &HLOD3D::is_impostor_fade);
	ClassDB::bind_method(D_METHOD("get_impostor_frames"), &HLOD3D::get_impostor_frames);
	ClassDB::bind_method(D_METHOD("is_impostors_traced"), &HLOD3D::is_impostors_traced);
	ClassDB::bind_method(D_METHOD("error_at", "distance"), &HLOD3D::error_at);
	ClassDB::bind_method(D_METHOD("bake"), &HLOD3D::bake);
	ClassDB::bind_method(D_METHOD("clear"), &HLOD3D::clear);
	ClassDB::bind_method(D_METHOD("get_stats"), &HLOD3D::get_stats);

	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "cell_size", PROPERTY_HINT_RANGE, "1,4096,1,or_greater,suffix:m"), "set_cell_size", "get_cell_size");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "distance", PROPERTY_HINT_RANGE, "0,10000,1,or_greater,suffix:m"), "set_distance", "get_distance");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "levels", PROPERTY_HINT_RANGE, "1,8,1"), "set_levels", "get_levels");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "level_scale", PROPERTY_HINT_RANGE, "1,16,0.1"), "set_level_scale", "get_level_scale");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "error_pixels", PROPERTY_HINT_RANGE, "0,8,0.05"), "set_error_pixels", "get_error_pixels");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "hull_shadows"), "set_hull_shadows", "is_hull_shadows");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "shadow_hull_distance", PROPERTY_HINT_RANGE, "0,20000,1,or_greater,suffix:m"), "set_shadow_hull_distance", "get_shadow_hull_distance");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "occluders"), "set_occluders", "is_occluders");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "occluder_min_size", PROPERTY_HINT_RANGE, "0,64,0.1,or_greater,suffix:m"), "set_occluder_min_size", "get_occluder_min_size");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "occluder_error", PROPERTY_HINT_RANGE, "0,2,0.01,suffix:m"), "set_occluder_error", "get_occluder_error");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "bake_path", PROPERTY_HINT_DIR), "set_bake_path", "get_bake_path");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "keep_instanced", PROPERTY_HINT_RANGE, "0,1024,1,or_greater"), "set_keep_instanced", "get_keep_instanced");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "margin", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_margin", "get_margin");
	ADD_GROUP("Impostors", "");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "impostors"), "set_impostors", "is_impostors");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "impostor_max_size", PROPERTY_HINT_RANGE, "0,256,0.1,or_greater,suffix:m"), "set_impostor_max_size", "get_impostor_max_size");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "impostor_min_triangles", PROPERTY_HINT_RANGE, "0,100000,1,or_greater"), "set_impostor_min_triangles", "get_impostor_min_triangles");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "impostor_frames", PROPERTY_HINT_RANGE, "2,32,1"), "set_impostor_frames", "get_impostor_frames");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "impostor_fade"), "set_impostor_fade", "is_impostor_fade");
}
