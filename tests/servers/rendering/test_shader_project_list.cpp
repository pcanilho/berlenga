/**************************************************************************/
/*  test_shader_project_list.cpp                                          */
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

#include "tests/test_macros.h"

TEST_FORCE_LINK(test_shader_project_list)

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "servers/rendering/shader_project_list.h"
#include "tests/test_utils.h"

namespace TestShaderProjectList {

static const char *SETTING = "rendering/shader_compiler/shader_cache/project_list";

TEST_CASE("[ShaderProjectList] Launches add to the list; a damaged list is ignored and replaced") {
	const String path = TestUtils::get_temp_path("shader_project_list.bin");
	DirAccess::remove_absolute(path);
	const Variant before = ProjectSettings::get_singleton()->get_setting(SETTING);
	ProjectSettings::get_singleton()->set_setting(SETTING, path);

	ShaderProjectList::record("shader_type spatial; // not recording");
	ShaderProjectList::save();
	CHECK_FALSE(FileAccess::exists(path));

	ShaderProjectList::set_recording(true);
	ShaderProjectList::record("shader_type spatial; // b");
	ShaderProjectList::record("shader_type spatial; // b");
	ShaderProjectList::record("");
	ShaderProjectList::save();
	CHECK(ShaderProjectList::load() == Vector<String>({ "shader_type spatial; // b" }));

	ShaderProjectList::record("shader_type spatial; // a");
	ShaderProjectList::record("shader_type spatial; // b");
	ShaderProjectList::save();
	CHECK(ShaderProjectList::load() == Vector<String>({ "shader_type spatial; // a", "shader_type spatial; // b" }));

	{
		// Not a list at all.
		Ref<FileAccess> f = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(f.is_valid());
		f->store_string("damaged");
	}
	ERR_PRINT_OFF;
	CHECK(ShaderProjectList::load().is_empty());
	ShaderProjectList::record("shader_type sky; // c");
	ShaderProjectList::save();
	ERR_PRINT_ON;
	CHECK(ShaderProjectList::load() == Vector<String>({ "shader_type sky; // c" }));

	ShaderProjectList::set_recording(false);
	DirAccess::remove_absolute(path);
	ProjectSettings::get_singleton()->set_setting(SETTING, before);
}

TEST_CASE("[ShaderProjectList] What was compiled is listed by version, with its variants counted") {
	const int before = ShaderProjectList::get_compiled().size(); // Tests that draw compile shaders too.
	ShaderProjectList::add_compiled("TestShaderRD", 2, "a", 100);
	ShaderProjectList::add_compiled("TestShaderRD", 2, "b", 200);
	ShaderProjectList::add_compiled("TestShaderRD", 2, "a", 100);
	const TypedArray<Dictionary> list = ShaderProjectList::get_compiled();
	REQUIRE(list.size() == before + 2);
	const Dictionary first = list[before];
	CHECK(first["shader"] == Variant("TestShaderRD"));
	CHECK(first["group"] == Variant(2));
	CHECK(first["id"] == Variant("a"));
	CHECK(first["code_size"] == Variant(100));
	CHECK(first["variants"] == Variant(2));
	CHECK(Dictionary(list[before + 1])["variants"] == Variant(1));
}

} // namespace TestShaderProjectList
