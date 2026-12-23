/**************************************************************************/
/*  world_cell.cpp                                                        */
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

#include "world_cell.h"

#include "core/object/class_db.h"
#include "core/object/script_language.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/3d/multimesh_instance_3d.h"
#include "scene/3d/physics/collision_shape_3d.h"
#include "scene/3d/physics/static_body_3d.h"
#include "scene/resources/mesh.h"
#include "scene/resources/physics_material.h"
#include "servers/physics_3d/physics_server_3d.h"
#include "servers/rendering/rendering_server.h"

static int _index_of(HashMap<Resource *, int> &r_map, Array &r_table, const Ref<Resource> &p_res) {
	if (p_res.is_null()) {
		return -1;
	}
	const int *found = r_map.getptr(p_res.ptr());
	if (found) {
		return *found;
	}
	const int i = r_table.size();
	r_table.push_back(p_res);
	r_map.insert(p_res.ptr(), i);
	return i;
}

bool WorldCell::is_data_actor(Node *p_actor, Node *p_hlod_root, String *r_why) {
	LocalVector<Node *> stack;
	stack.push_back(p_actor);
	auto no = [&](const String &p_why) {
		if (r_why) {
			*r_why = p_why;
		}
		return false;
	};
	while (!stack.is_empty()) {
		Node *n = stack[stack.size() - 1];
		stack.resize(stack.size() - 1);
		const StringName cls = n->get_class_name();
		if (cls != SNAME("Node3D") && cls != SNAME("MeshInstance3D") && cls != SNAME("MultiMeshInstance3D") && cls != SNAME("StaticBody3D") && cls != SNAME("CollisionShape3D")) {
			return no(vformat("%s is a %s", n->get_name(), cls));
		}
		if (!n->get_script().is_null()) {
			return no(vformat("%s has a script", n->get_name()));
		}
		if (n->has_meta("fast_geometry") && !bool(n->get_meta("fast_geometry"))) {
			return no(vformat("%s has meta fast_geometry false", n->get_name()));
		}
		List<Node::GroupInfo> groups;
		n->get_groups(&groups);
		if (!groups.is_empty()) {
			return no(vformat("%s is in a group", n->get_name()));
		}
		List<Object::Connection> conns;
		n->get_all_signal_connections(&conns);
		for (const Object::Connection &c : conns) {
			if (c.flags & Object::CONNECT_PERSIST) {
				return no(vformat("%s has a saved signal connection", n->get_name()));
			}
		}
		Node3D *n3 = Object::cast_to<Node3D>(n);
		if (n3 && !n3->is_visible()) {
			return no(vformat("%s is hidden", n->get_name()));
		}
		GeometryInstance3D *gi = Object::cast_to<GeometryInstance3D>(n);
		if (gi) {
			if (!gi->get_visibility_parent().is_empty()) {
				Node *target = gi->get_node_or_null(gi->get_visibility_parent());
				if (!target || target->get_parent() != p_hlod_root || !Object::cast_to<GeometryInstance3D>(target)) {
					return no(vformat("%s hangs on something other than a stand-in", n->get_name()));
				}
			}
		}
		MeshInstance3D *mi = Object::cast_to<MeshInstance3D>(n);
		if (mi) {
			Ref<Mesh> mesh = mi->get_mesh();
			if (mesh.is_null()) {
				return no(vformat("%s has no mesh", n->get_name()));
			}
			if (mi->get_skin().is_valid()) {
				return no(vformat("%s is skinned", n->get_name()));
			}
			Ref<ArrayMesh> am = mesh;
			if (am.is_valid() && am->get_blend_shape_count() > 0) {
				return no(vformat("%s has blend shapes", n->get_name()));
			}
		}
		MultiMeshInstance3D *mmi = Object::cast_to<MultiMeshInstance3D>(n);
		if (mmi && mmi->get_multimesh().is_null()) {
			return no(vformat("%s has no multimesh", n->get_name()));
		}
		StaticBody3D *sb = Object::cast_to<StaticBody3D>(n);
		if (sb && (sb->get_constant_linear_velocity() != Vector3() || sb->get_constant_angular_velocity() != Vector3())) {
			return no(vformat("%s moves what touches it", n->get_name()));
		}
		CollisionShape3D *cs = Object::cast_to<CollisionShape3D>(n);
		if (cs && !Object::cast_to<StaticBody3D>(cs->get_parent())) {
			return no(vformat("%s is not on a static body", n->get_name()));
		}
		for (int i = 0; i < n->get_child_count(); i++) {
			stack.push_back(n->get_child(i));
		}
	}
	return true;
}

void WorldCell::add_actor(Node3D *p_actor, const Transform3D &p_to_local, Node *p_hlod_root, Builder &r_builder) {
	LocalVector<Node *> order; // depth first, children in order: instances keep the nodes' creation order
	LocalVector<Node *> stack;
	stack.push_back(p_actor);
	while (!stack.is_empty()) {
		Node *n = stack[stack.size() - 1];
		stack.resize(stack.size() - 1);
		order.push_back(n);
		for (int i = n->get_child_count() - 1; i >= 0; i--) {
			stack.push_back(n->get_child(i));
		}
	}
	for (Node *n : order) {
		GeometryInstance3D *gi = Object::cast_to<GeometryInstance3D>(n);
		if (gi) {
			const int start = inst_ints.size();
			inst_ints.resize(start + I_COUNT);
			int *ii = inst_ints.ptrw() + start;
			MeshInstance3D *mi = Object::cast_to<MeshInstance3D>(n);
			MultiMeshInstance3D *mmi = Object::cast_to<MultiMeshInstance3D>(n);
			Ref<Resource> base = mi ? Ref<Resource>(mi->get_mesh()) : Ref<Resource>(mmi->get_multimesh());
			ii[I_BASE] = _index_of(r_builder.base_of, bases, base);
			ii[I_FADE_MODE] = gi->get_visibility_range_fade_mode();
			ii[I_CAST_SHADOW] = gi->get_cast_shadows_setting();
			ii[I_SHADOW_RENDERERS] = int(gi->get_shadow_renderers());
			ii[I_RT_BLAS_UPDATE] = gi->get_rt_blas_update();
			ii[I_GI_MODE] = gi->get_gi_mode();
			ii[I_IGNORE_OCCLUSION] = gi->is_ignoring_occlusion_culling() ? 1 : 0;
			ii[I_AABB_CENTER] = gi->is_sorting_use_aabb_center() ? 1 : 0;
			ii[I_LAYERS] = int(gi->get_layer_mask());
			ii[I_PARENT] = -1;
			if (!gi->get_visibility_parent().is_empty()) {
				Node *target = gi->get_node_or_null(gi->get_visibility_parent());
				ii[I_PARENT] = (target && target->get_parent() == p_hlod_root) ? target->get_index() : -1;
			}
			ii[I_MAT_OVERRIDE] = _index_of(r_builder.material_of, materials, gi->get_material_override());
			ii[I_MAT_OVERLAY] = _index_of(r_builder.material_of, materials, gi->get_material_overlay());
			ii[I_SURF_START] = surface_materials.size();
			ii[I_SURF_COUNT] = 0;
			if (mi) {
				const int sc = mi->get_surface_override_material_count();
				for (int s = 0; s < sc; s++) {
					surface_materials.push_back(_index_of(r_builder.material_of, materials, mi->get_surface_override_material(s)));
				}
				ii = inst_ints.ptrw() + start; // the table may have grown
				ii[I_SURF_COUNT] = sc;
			}
			const int fs = inst_floats.size();
			inst_floats.resize(fs + F_COUNT);
			float *ff = inst_floats.ptrw() + fs;
			ff[F_BEGIN] = gi->get_visibility_range_begin();
			ff[F_END] = gi->get_visibility_range_end();
			ff[F_BEGIN_MARGIN] = gi->get_visibility_range_begin_margin();
			ff[F_END_MARGIN] = gi->get_visibility_range_end_margin();
			ff[F_TRANSPARENCY] = gi->get_transparency();
			// The baked cell keeps one factor for both.
			const MultiMeshInstance3D *lod_mmi = Object::cast_to<MultiMeshInstance3D>(gi);
			ff[F_LOD_BIAS] = gi->get_lod_bias() * (lod_mmi ? lod_mmi->get_lod_record_scale() : 1.0f);
			ff[F_CULL_MARGIN] = gi->get_extra_cull_margin();
			ff[F_SORTING_OFFSET] = gi->get_sorting_offset();
			const int idx = inst_xforms.size();
			inst_xforms.push_back(p_to_local * gi->get_global_transform());
			if (gi->get_custom_aabb() != AABB()) {
				custom_aabbs[idx] = gi->get_custom_aabb();
			}
			List<PropertyInfo> plist;
			gi->get_property_list(&plist);
			Dictionary params;
			for (const PropertyInfo &pi : plist) {
				if (pi.name.begins_with("instance_shader_parameters/")) {
					const StringName pname = pi.name.get_slicec('/', 1);
					const Variant v = gi->get_instance_shader_parameter(pname);
					if (v.get_type() != Variant::NIL) {
						params[pname] = v;
					}
				}
			}
			if (!params.is_empty()) {
				shader_params[idx] = params;
			}
		}
		StaticBody3D *sb = Object::cast_to<StaticBody3D>(n);
		if (sb) {
			const int bs = body_ints.size();
			body_ints.resize(bs + B_COUNT);
			int *bi = body_ints.ptrw() + bs;
			bi[B_LAYER] = int(sb->get_collision_layer());
			bi[B_MASK] = int(sb->get_collision_mask());
			bi[B_SHAPE_START] = shape_index.size();
			int count = 0;
			List<uint32_t> owners;
			sb->get_shape_owners(&owners);
			for (uint32_t o : owners) {
				if (sb->is_shape_owner_disabled(o)) {
					continue;
				}
				const Transform3D ot = sb->shape_owner_get_transform(o);
				for (int s = 0; s < sb->shape_owner_get_shape_count(o); s++) {
					shape_index.push_back(_index_of(r_builder.shape_of, shapes, sb->shape_owner_get_shape(o, s)));
					shape_xforms.push_back(ot);
					count++;
				}
			}
			bi = body_ints.ptrw() + bs;
			bi[B_SHAPE_COUNT] = count;
			const int bf = body_floats.size();
			body_floats.resize(bf + BF_COUNT);
			float *f = body_floats.ptrw() + bf;
			f[BF_PRIORITY] = sb->get_collision_priority();
			Ref<PhysicsMaterial> pm = sb->get_physics_material_override();
			f[BF_FRICTION] = pm.is_valid() ? pm->computed_friction() : 1.0;
			f[BF_BOUNCE] = pm.is_valid() ? pm->computed_bounce() : 0.0;
			body_xforms.push_back(p_to_local * sb->get_global_transform());
			body_actors.push_back(String(p_actor->get_name()));
		}
	}
}

void WorldCell::create_instances(const Spawn &p_spawn, LocalVector<RID> &r_instances) const {
	RenderingServer *rs = RenderingServer::get_singleton();
	static const StringName set_cell = "instance_set_streaming_cell";
	static const StringName set_prewarm = "instance_set_rt_prewarm";
	const bool has_cell = p_spawn.rt_hooks && ClassDB::has_method("RenderingServer", set_cell);
	const bool has_prewarm = p_spawn.rt_hooks && ClassDB::has_method("RenderingServer", set_prewarm);
	const int count = get_instance_count();
	r_instances.reserve(r_instances.size() + count);
	const int *ii_all = inst_ints.ptr();
	const float *ff_all = inst_floats.ptr();
	const int *surf = surface_materials.ptr();
	auto mat = [&](int p_i) -> RID {
		if (p_i < 0) {
			return RID();
		}
		Ref<Material> m = materials[p_i];
		return m.is_valid() ? m->get_rid() : RID();
	};
	for (int i = 0; i < count; i++) {
		const int *ii = ii_all + i * I_COUNT;
		const float *ff = ff_all + i * F_COUNT;
		// The order a GeometryInstance3D sends them in: made, owner, base and properties, then world, place, parent.
		const RID inst = rs->instance_create();
		rs->instance_attach_object_instance_id(inst, p_spawn.owner);
		Ref<Resource> base = bases[ii[I_BASE]];
		rs->instance_set_base(inst, base.is_valid() ? base->get_rid() : RID());
		rs->instance_set_layer_mask(inst, uint32_t(ii[I_LAYERS]));
		rs->instance_set_pivot_data(inst, ff[F_SORTING_OFFSET], ii[I_AABB_CENTER] != 0);
		rs->instance_geometry_set_cast_shadows_setting(inst, RSE::ShadowCastingSetting(ii[I_CAST_SHADOW]));
		rs->instance_geometry_set_shadow_renderers(inst, BitField<RSE::ShadowRenderer>(ii[I_SHADOW_RENDERERS]));
		rs->instance_geometry_set_rt_blas_update(inst, RSE::RTBlasUpdate(ii[I_RT_BLAS_UPDATE]));
		rs->instance_geometry_set_transparency(inst, ff[F_TRANSPARENCY]);
		rs->instance_geometry_set_visibility_range(inst, ff[F_BEGIN], ff[F_END], ff[F_BEGIN_MARGIN], ff[F_END_MARGIN], RSE::VisibilityRangeFadeMode(ii[I_FADE_MODE]));
		rs->instance_geometry_set_lod_bias(inst, ff[F_LOD_BIAS]);
		rs->instance_set_extra_visibility_margin(inst, ff[F_CULL_MARGIN]);
		const int gi_mode = ii[I_GI_MODE]; // GeometryInstance3D::GIMode: 0 disabled, 1 static, 2 dynamic
		rs->instance_geometry_set_flag(inst, RSE::INSTANCE_FLAG_USE_BAKED_LIGHT, gi_mode == 1);
		rs->instance_geometry_set_flag(inst, RSE::INSTANCE_FLAG_USE_DYNAMIC_GI, gi_mode == 2);
		rs->instance_geometry_set_flag(inst, RSE::INSTANCE_FLAG_IGNORE_OCCLUSION_CULLING, ii[I_IGNORE_OCCLUSION] != 0);
		if (ii[I_MAT_OVERRIDE] >= 0) {
			rs->instance_geometry_set_material_override(inst, mat(ii[I_MAT_OVERRIDE]));
		}
		if (ii[I_MAT_OVERLAY] >= 0) {
			rs->instance_geometry_set_material_overlay(inst, mat(ii[I_MAT_OVERLAY]));
		}
		for (int s = 0; s < ii[I_SURF_COUNT]; s++) {
			const int m = surf[ii[I_SURF_START] + s];
			if (m >= 0) {
				rs->instance_set_surface_override_material(inst, s, mat(m));
			}
		}
		if (custom_aabbs.has(i)) {
			rs->instance_set_custom_aabb(inst, custom_aabbs[i]);
		}
		if (shader_params.has(i)) {
			const Dictionary params = shader_params[i];
			for (const KeyValue<Variant, Variant> &kv : params) {
				rs->instance_geometry_set_shader_parameter(inst, kv.key, kv.value);
			}
		}
		rs->instance_set_scenario(inst, p_spawn.scenario);
		rs->instance_set_visible(inst, p_spawn.visible);
		rs->instance_set_transform(inst, p_spawn.xform * Transform3D(inst_xforms[i]));
		if (ii[I_PARENT] >= 0) {
			const RID *parent = p_spawn.parents.getptr(ii[I_PARENT]);
			rs->instance_set_visibility_parent(inst, parent ? *parent : RID());
		}
		if (has_cell) {
			rs->call(set_cell, inst, p_spawn.rt_cell);
		}
		if (has_prewarm) {
			rs->call(set_prewarm, inst, true);
		}
		r_instances.push_back(inst);
	}
}

void WorldCell::create_bodies(int p_from, int p_to, RID p_space, const Transform3D &p_xform, ObjectID p_owner, LocalVector<RID> &r_bodies) const {
	PhysicsServer3D *ps = PhysicsServer3D::get_singleton();
	const int *bi_all = body_ints.ptr();
	const float *bf_all = body_floats.ptr();
	for (int b = p_from; b < p_to; b++) {
		const int *bi = bi_all + b * B_COUNT;
		const float *bf = bf_all + b * BF_COUNT;
		const RID body = ps->body_create();
		ps->body_attach_object_instance_id(body, p_owner);
		ps->body_set_mode(body, PhysicsServer3D::BODY_MODE_STATIC);
		ps->body_set_collision_layer(body, uint32_t(bi[B_LAYER]));
		ps->body_set_collision_mask(body, uint32_t(bi[B_MASK]));
		ps->body_set_collision_priority(body, bf[BF_PRIORITY]);
		ps->body_set_param(body, PhysicsServer3D::BODY_PARAM_BOUNCE, bf[BF_BOUNCE]);
		ps->body_set_param(body, PhysicsServer3D::BODY_PARAM_FRICTION, bf[BF_FRICTION]);
		for (int s = 0; s < bi[B_SHAPE_COUNT]; s++) {
			const int k = bi[B_SHAPE_START] + s;
			Ref<Shape3D> shape = shapes[shape_index[k]];
			if (shape.is_valid()) {
				ps->body_add_shape(body, shape->get_rid(), Transform3D(shape_xforms[k]));
			}
		}
		ps->body_set_state(body, PhysicsServer3D::BODY_STATE_TRANSFORM, p_xform * Transform3D(body_xforms[b]));
		if (p_space.is_valid()) {
			ps->body_set_space(body, p_space);
		}
		r_bodies.push_back(body);
	}
}

void WorldCell::_bind_methods() {
#define WORLD_CELL_BIND(m_vtype, m_name, m_hint, m_hint_string) \
	ClassDB::bind_method(D_METHOD("set_" #m_name, "value"), &WorldCell::set_##m_name); \
	ClassDB::bind_method(D_METHOD("get_" #m_name), &WorldCell::get_##m_name); \
	ADD_PROPERTY(PropertyInfo(m_vtype, #m_name, m_hint, m_hint_string, PROPERTY_USAGE_STORAGE), "set_" #m_name, "get_" #m_name);
	WORLD_CELL_BIND(Variant::OBJECT, nodes, PROPERTY_HINT_RESOURCE_TYPE, "PackedScene")
	WORLD_CELL_BIND(Variant::OBJECT, restore_scene, PROPERTY_HINT_RESOURCE_TYPE, "PackedScene")
	WORLD_CELL_BIND(Variant::ARRAY, bases, PROPERTY_HINT_NONE, "")
	WORLD_CELL_BIND(Variant::ARRAY, materials, PROPERTY_HINT_NONE, "")
	WORLD_CELL_BIND(Variant::ARRAY, shapes, PROPERTY_HINT_NONE, "")
	WORLD_CELL_BIND(Variant::PACKED_INT32_ARRAY, inst_ints, PROPERTY_HINT_NONE, "")
	WORLD_CELL_BIND(Variant::PACKED_FLOAT32_ARRAY, inst_floats, PROPERTY_HINT_NONE, "")
	WORLD_CELL_BIND(Variant::ARRAY, inst_xforms, PROPERTY_HINT_NONE, "")
	WORLD_CELL_BIND(Variant::PACKED_INT32_ARRAY, surface_materials, PROPERTY_HINT_NONE, "")
	WORLD_CELL_BIND(Variant::DICTIONARY, custom_aabbs, PROPERTY_HINT_NONE, "")
	WORLD_CELL_BIND(Variant::DICTIONARY, shader_params, PROPERTY_HINT_NONE, "")
	WORLD_CELL_BIND(Variant::PACKED_INT32_ARRAY, body_ints, PROPERTY_HINT_NONE, "")
	WORLD_CELL_BIND(Variant::PACKED_FLOAT32_ARRAY, body_floats, PROPERTY_HINT_NONE, "")
	WORLD_CELL_BIND(Variant::ARRAY, body_xforms, PROPERTY_HINT_NONE, "")
	WORLD_CELL_BIND(Variant::PACKED_INT32_ARRAY, shape_index, PROPERTY_HINT_NONE, "")
	WORLD_CELL_BIND(Variant::ARRAY, shape_xforms, PROPERTY_HINT_NONE, "")
	WORLD_CELL_BIND(Variant::PACKED_STRING_ARRAY, body_actors, PROPERTY_HINT_NONE, "")
	WORLD_CELL_BIND(Variant::PACKED_INT32_ARRAY, stand_in_nodes, PROPERTY_HINT_NONE, "")
	WORLD_CELL_BIND(Variant::ARRAY, stand_in_meshes, PROPERTY_HINT_NONE, "")
#undef WORLD_CELL_BIND
	ClassDB::bind_method(D_METHOD("get_instance_count"), &WorldCell::get_instance_count);
	ClassDB::bind_method(D_METHOD("get_body_count"), &WorldCell::get_body_count);
}
