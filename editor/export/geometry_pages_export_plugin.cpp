/**************************************************************************/
/*  geometry_pages_export_plugin.cpp                                      */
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

#include "geometry_pages_export_plugin.h"

#include "core/config/project_settings.h"
#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/object/class_db.h"
#include "scene/resources/mesh.h"
#include "scene/resources/packed_scene.h"
#include "servers/rendering/rendering_server.h"
#include "servers/rendering/storage/mesh_storage.h"

void GeometryPagesExportPlugin::_export_begin(const HashSet<String> &p_features, bool p_debug, const String &p_path, int p_flags) {
	enabled = GLOBAL_GET("rendering/streaming/geometry_streaming");
	bake_dir = ProjectSettings::get_singleton()->globalize_path(RendererMeshStorage::GEOMETRY_PAGES_SHIPPED_DIR);
	packed.clear();
	baked.clear();
}

void GeometryPagesExportPlugin::_export_end() {
	packed.clear();
	baked.clear();
}

void GeometryPagesExportPlugin::_pack_mesh(const Ref<Resource> &p_mesh) {
	const RID rid = p_mesh->get_rid();
	if (!rid.is_valid() || baked.has(rid)) {
		return;
	}
	baked.insert(rid);
	const PackedStringArray paths = RenderingServer::get_singleton()->mesh_bake_geometry_pages(rid, bake_dir);
	for (const String &path : paths) {
		const String file = path.get_file();
		if (packed.has(file)) {
			continue;
		}
		const Vector<uint8_t> bytes = FileAccess::get_file_as_bytes(path);
		ERR_CONTINUE_MSG(bytes.is_empty(), vformat("Geometry pages: can't read %s for the export.", path));
		packed.insert(file);
		add_file(String(RendererMeshStorage::GEOMETRY_PAGES_SHIPPED_DIR).path_join(file), bytes, false);
	}
}

// Meshes reachable from an exported resource: its own properties, and a scene's node properties, a few levels deep
// (a MultiMesh's mesh, a MeshLibrary's items).
void GeometryPagesExportPlugin::_collect_meshes(const Variant &p_value, HashSet<uint64_t> &r_seen, int p_depth) {
	if (p_depth > 4) {
		return;
	}
	if (p_value.get_type() == Variant::ARRAY) {
		const Array a = p_value;
		for (int i = 0; i < a.size(); i++) {
			_collect_meshes(a[i], r_seen, p_depth + 1);
		}
		return;
	}
	if (p_value.get_type() == Variant::DICTIONARY) {
		const Dictionary d = p_value;
		for (const KeyValue<Variant, Variant> &kv : d) {
			_collect_meshes(kv.value, r_seen, p_depth + 1);
		}
		return;
	}
	if (p_value.get_type() != Variant::OBJECT) {
		return;
	}
	Ref<Resource> res = p_value;
	if (res.is_null() || r_seen.has(res->get_instance_id())) {
		return;
	}
	r_seen.insert(res->get_instance_id());
	if (Object::cast_to<Mesh>(res.ptr())) {
		_pack_mesh(res);
	}
	Ref<PackedScene> scene = res;
	if (scene.is_valid()) {
		const Ref<SceneState> state = scene->get_state();
		for (int n = 0; n < state->get_node_count(); n++) {
			for (int p = 0; p < state->get_node_property_count(n); p++) {
				_collect_meshes(state->get_node_property_value(n, p), r_seen, p_depth + 1);
			}
		}
		return;
	}
	List<PropertyInfo> props;
	res->get_property_list(&props);
	for (const PropertyInfo &pi : props) {
		if ((pi.usage & PROPERTY_USAGE_STORAGE) && (pi.type == Variant::OBJECT || pi.type == Variant::ARRAY || pi.type == Variant::DICTIONARY)) {
			_collect_meshes(res->get(pi.name), r_seen, p_depth + 1);
		}
	}
}

void GeometryPagesExportPlugin::_export_file(const String &p_path, const String &p_type, const HashSet<String> &p_features) {
	if (!enabled || !(ClassDB::is_parent_class(p_type, "Mesh") || ClassDB::is_parent_class(p_type, "PackedScene") || ClassDB::is_parent_class(p_type, "MeshLibrary"))) {
		return;
	}
	const Ref<Resource> res = ResourceLoader::load(p_path);
	if (res.is_null()) {
		return;
	}
	HashSet<uint64_t> seen;
	_collect_meshes(res, seen, 0);
}
