/**************************************************************************/
/*  test_shader_language.cpp                                              */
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

#include "tests/test_macros.h"

TEST_FORCE_LINK(test_shader_language)

#include "servers/rendering/shader_language.h"

namespace TestShaderLanguage {

static String tokens(const String &p_code) {
	ShaderLanguage language;
	return language.token_debug(p_code);
}

static int error_line(const String &p_code, String *r_text = nullptr) {
	ShaderLanguage language;
	ShaderLanguage::ShaderCompileInfo info;
	info.shader_types.insert("spatial");
	info.functions["fragment"].built_ins["COLOR"] = ShaderLanguage::TYPE_VEC4;
	info.functions["fragment"].main_function = true;
	const Error err = language.compile("shader_type spatial;\n" + p_code, info);
	if (r_text) {
		*r_text = language.get_error_text();
	}
	return err == OK ? 0 : language.get_error_line();
}

TEST_CASE("[ShaderLanguage] Keywords are whole words") {
	CHECK(tokens("vec4").contains("TYPE_VEC4"));
	for (const char *name : { "vec", "vec44", "Vec4", "_vec4", "discar", "discards", "i", "a_much_longer_name_than_any_keyword_of_the_language" }) {
		CHECK_MESSAGE(tokens(name).contains("IDENTIFIER"), name);
	}
	CHECK(tokens("a\nvec2 b").contains("2: "));
}

TEST_CASE("[SceneTree][ShaderLanguage] Built-in functions, their overloads and the shader's own functions") {
	CHECK(error_line("void fragment() { COLOR = vec4(mix(vec3(0.0), vec3(1.0), 0.5), max(0.1, 0.2)); }\n") == 0);
	CHECK(error_line("float own(float a) { return a; }\nvoid fragment() { COLOR = vec4(own(1.0)); }\n") == 0);
	CHECK(error_line("void fragment() { ivec2 i = min(ivec2(1), 2); COLOR.x = float(i.x); }\n") == 0);

	String text;
	CHECK(error_line("void fragment() {\n\n\tCOLOR = vec4(mix(vec3(0.0), 1.0));\n}\n", &text) == 4);
	CHECK(text.contains("mix(vec3,float)"));
	CHECK(error_line("void fragment() {\n\tCOLOR = vec4(nothing(1.0));\n}\n", &text) == 3);
	CHECK(text.contains("nothing"));
}

TEST_CASE("[SceneTree][ShaderLanguage] A compiler used again reads the new text") {
	ShaderLanguage language;
	ShaderLanguage::ShaderCompileInfo info;
	info.shader_types.insert("spatial");
	CHECK(language.compile("shader_type spatial;\nuniform float a;\n", info) == OK);
	CHECK(language.compile("shader_type spatial;\nuniform vec4  b;\n", info) == OK);
	CHECK(language.get_shader()->uniforms.has("b"));
	CHECK_FALSE(language.get_shader()->uniforms.has("a"));
	CHECK(language.get_shader()->uniforms["b"].type == ShaderLanguage::TYPE_VEC4);
}

} // namespace TestShaderLanguage
