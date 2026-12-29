/**************************************************************************/
/*  shader_project_list.cpp                                               */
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

#include "shader_project_list.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/resource_uid.h"
#include "core/os/os.h"

static constexpr const char *LIST_FORMAT = "shader_list_1";

String ShaderProjectList::_get_path() {
	return ResourceUID::ensure_path(GLOBAL_GET("rendering/shader_compiler/shader_cache/project_list"));
}

bool ShaderProjectList::_read(const String &p_path, Vector<String> &r_codes) {
	Ref<FileAccess> f = FileAccess::open_compressed(p_path, FileAccess::READ, FileAccess::COMPRESSION_ZSTD);
	const Variant v = f.is_valid() ? f->get_var() : Variant();
	const Dictionary list = v.get_type() == Variant::DICTIONARY ? Dictionary(v) : Dictionary();
	if (list.get("format", String()) != Variant(LIST_FORMAT)) {
		return false;
	}
	r_codes = list.get("shaders", PackedStringArray());
	return true;
}

void ShaderProjectList::record(const String &p_code) {
	if (!recording || p_code.is_empty() || Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	MutexLock lock(mutex);
	recorded.insert(p_code);
}

void ShaderProjectList::save() {
	MutexLock lock(mutex);
	if (recorded.is_empty()) {
		return;
	}
	const String path = _get_path();
	ERR_FAIL_COND_MSG(path.is_empty(), "--record-shaders: rendering/shader_compiler/shader_cache/project_list names no file, nothing is recorded.");
	Vector<String> codes = load();
	for (const String &code : codes) {
		recorded.erase(code);
	}
	const int added = recorded.size();
	for (const String &code : recorded) {
		codes.push_back(code);
	}
	recorded.clear();
	codes.sort(); // The same launches give the same file.

	if (added > 0) {
		Dictionary list;
		list["format"] = LIST_FORMAT;
		list["shaders"] = PackedStringArray(codes);
		const String tmp_path = path + ".tmp";
		{
			Ref<FileAccess> f = FileAccess::open_compressed(tmp_path, FileAccess::WRITE, FileAccess::COMPRESSION_ZSTD);
			ERR_FAIL_COND_MSG(f.is_null(), vformat("--record-shaders: can't write '%s'.", path));
			f->store_var(list);
		}
		// Read back first: a full disk cuts the file without an error, and the list it replaces is still good.
		Vector<String> written;
		Ref<DirAccess> da = DirAccess::create_for_path(path);
		if (!_read(tmp_path, written) || written != codes || da.is_null() || da->rename(tmp_path, path) != OK) {
			DirAccess::remove_absolute(tmp_path);
			ERR_FAIL_MSG(vformat("--record-shaders: can't write '%s'; a list already there is kept.", path));
		}
	}
	if (OS::get_singleton()->get_current_rendering_method() == "mobile" && !OS::get_singleton()->has_feature("mobile")) {
		WARN_PRINT("These shaders are for this computer's project settings. A phone's own values (\".mobile\", \".ios\", \".android\") can change them: record with --record-shaders-for ios or --record-shaders-for android.");
	}
	print_line(vformat("Recorded %d new shaders to '%s' (%d in the list).", added, path, codes.size()));
}

Vector<String> ShaderProjectList::load() {
	Vector<String> codes;
	const String path = _get_path();
	if (path.is_empty() || !FileAccess::exists(path)) {
		return codes;
	}
	if (!_read(path, codes)) {
		WARN_PRINT(vformat("'%s' is not a shader list this engine reads; it is ignored.", path));
	}
	return codes;
}

void ShaderProjectList::add_compiled(const String &p_shader, int p_group, const String &p_id, int64_t p_code_size) {
	MutexLock lock(mutex);
	Compiled &entry = compiled[vformat("%s:%d:%s", p_shader, p_group, p_id)];
	entry.shader = p_shader;
	entry.group = p_group;
	entry.id = p_id;
	entry.code_size = p_code_size;
	entry.variants++;
}

TypedArray<Dictionary> ShaderProjectList::get_compiled() {
	MutexLock lock(mutex);
	TypedArray<Dictionary> list;
	for (const KeyValue<String, Compiled> &E : compiled) {
		Dictionary entry;
		entry["shader"] = E.value.shader;
		entry["group"] = E.value.group;
		entry["id"] = E.value.id;
		entry["code_size"] = E.value.code_size;
		entry["variants"] = E.value.variants;
		list.push_back(entry);
	}
	return list;
}
