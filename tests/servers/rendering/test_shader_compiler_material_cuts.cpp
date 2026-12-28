/**************************************************************************/
/*  test_shader_compiler_material_cuts.cpp                                */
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

#include "tests/test_macros.h"

TEST_FORCE_LINK(test_shader_compiler_material_cuts)

#include "servers/rendering/shader_compiler.h"

namespace TestShaderCompilerMaterialCuts {

static String compile_fragment(const String &p_code) {
	ShaderCompiler::DefaultIdentifierActions defaults;
	defaults.base_uniform_string = "material.";
	defaults.renames["DEPTH"] = "gl_FragDepth";
	ShaderCompiler compiler;
	compiler.initialize(defaults);

	HashMap<StringName, ShaderLanguage::ShaderNode::Uniform> uniforms;
	ShaderCompiler::IdentifierActions actions;
	actions.entry_point_stages["vertex"] = ShaderCompiler::STAGE_VERTEX;
	actions.entry_point_stages["fragment"] = ShaderCompiler::STAGE_FRAGMENT;
	actions.uniforms = &uniforms;

	ShaderCompiler::GeneratedCode gen;
	if (compiler.compile(RSE::SHADER_SPATIAL, "shader_type spatial;\n" + p_code, &actions, String(), gen) != OK) {
		return String();
	}
	return gen.code["fragment"];
}

// What a depth-only pass compiles: the code without its guarded part.
static String cuts_only(const String &p_code) {
	const String begin = "#ifndef MATERIAL_ONLY_CUTS\n";
	const String end = "#endif // !MATERIAL_ONLY_CUTS\n";
	const int from = p_code.find(begin);
	const int to = p_code.find(end);
	if (from < 0 || to < from) {
		return p_code;
	}
	CHECK(p_code[from - 1] == '\n'); // Each directive on a line of its own.
	CHECK(p_code[to - 1] == '\n');
	return p_code.substr(0, from) + p_code.substr(to + end.length());
}

// ShaderCompiler reads ShaderTypes, which only a live RenderingServer keeps valid.
TEST_CASE("[SceneTree][ShaderCompiler] A depth-only pass keeps fragment() up to its last discard") {
	const String code = compile_fragment("void fragment() { float a = UV.x; if (a < 0.1) { discard; } float b = a * 2.0; if (b > 0.5) { if (b > 0.7) { discard; } } float c = b * 3.0; ALBEDO = vec3(c); }\n");
	REQUIRE_FALSE(code.is_empty());
	CHECK(code.contains("m_c"));
	const String depth = cuts_only(code);
	CHECK(depth.get_slice_count("discard;") == 3);
	CHECK(depth.contains("m_b"));
	CHECK_FALSE(depth.contains("m_c"));
	CHECK(depth.count("{") == depth.count("}"));
}

TEST_CASE("[SceneTree][ShaderCompiler] Without a discard a depth-only pass keeps nothing of fragment()") {
	const String depth = cuts_only(compile_fragment("void fragment() { float a = UV.x; for (int i = 0; i < 4; i++) { a += float(i); } ALBEDO = vec3(a); }\n"));
	CHECK_FALSE(depth.contains("m_a"));
	CHECK(depth.count("{") == depth.count("}"));
}

TEST_CASE("[SceneTree][ShaderCompiler] A discard in the last statement leaves nothing to guard") {
	CHECK_FALSE(compile_fragment("void fragment() { ALBEDO = vec3(UV.x); if (UV.x < 0.1) { discard; } }\n").contains("MATERIAL_ONLY_CUTS"));
}

TEST_CASE("[SceneTree][ShaderCompiler] A call that may discard is kept in a depth-only pass, through any number of functions") {
	const String helpers = "void cut(float x) { if (x < 0.1) { discard; } }\nfloat outer(float x) { cut(x); return x; }\nfloat plain(float x) { return x * 2.0; }\n";
	const String depth = cuts_only(compile_fragment(helpers + "void fragment() { float a = plain(UV.x); float b = outer(a); float c = plain(b); ALBEDO = vec3(c); }\n"));
	CHECK(depth.contains("m_b"));
	CHECK_FALSE(depth.contains("m_c"));
}

TEST_CASE("[SceneTree][ShaderCompiler] A write to DEPTH is kept in a depth-only pass, also as an out argument") {
	String depth = cuts_only(compile_fragment("void fragment() { float a = UV.x; DEPTH = a; float c = a * 3.0; ALBEDO = vec3(c); }\n"));
	CHECK(depth.contains("gl_FragDepth"));
	CHECK_FALSE(depth.contains("m_c"));
	depth = cuts_only(compile_fragment("void far(out float d) { d = 0.5; }\nvoid fragment() { far(DEPTH); float c = UV.x; ALBEDO = vec3(c); }\n"));
	CHECK(depth.contains("gl_FragDepth"));
	CHECK_FALSE(depth.contains("m_c"));
}

TEST_CASE("[SceneTree][ShaderCompiler] fragment() may end in a return") {
	const String depth = cuts_only(compile_fragment("void fragment() { if (UV.x < 0.1) { discard; } float c = UV.x; ALBEDO = vec3(c); return; }\n"));
	CHECK(depth.contains("discard;"));
	CHECK_FALSE(depth.contains("m_c"));
	CHECK(depth.count("{") == depth.count("}"));
}

} // namespace TestShaderCompilerMaterialCuts
