/**************************************************************************/
/*  geometry_pages_export_plugin.h                                        */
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

#include "core/templates/hash_set.h"
#include "editor/export/editor_export_plugin.h"

// Packs the geometry page files of every exported mesh that streams (docs/ideas/geometry-streaming-pool.md, stage B)
// under res://.godot/geometry_pages, building any the editor has not written yet, so a shipped game reads its pages
// from its own package and never writes page files on its first run. Nanite does the same: the streaming data is built
// when a mesh is imported and cooked into the package's bulk data.
class GeometryPagesExportPlugin : public EditorExportPlugin {
	GDSOFTCLASS(GeometryPagesExportPlugin, EditorExportPlugin);

	bool enabled = false;
	String bake_dir;
	HashSet<String> packed; // File names added this export.
	HashSet<RID> baked; // Meshes already handled this export.

	void _collect_meshes(const Variant &p_value, HashSet<uint64_t> &r_seen, int p_depth);
	void _pack_mesh(const Ref<Resource> &p_mesh);

protected:
	String get_name() const override { return "GeometryPages"; }

	void _export_begin(const HashSet<String> &p_features, bool p_debug, const String &p_path, int p_flags) override;
	void _export_file(const String &p_path, const String &p_type, const HashSet<String> &p_features) override;
	void _export_end() override;
};
