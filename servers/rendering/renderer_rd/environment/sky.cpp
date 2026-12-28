/**************************************************************************/
/*  sky.cpp                                                               */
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

#include "sky.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/math/math_defs.h"
#include "core/object/callable_mp.h"
#include "core/object/message_queue.h"
#include "core/os/os.h"
#include "servers/rendering/renderer_rd/effects/copy_effects.h"
#include "servers/rendering/renderer_rd/framebuffer_cache_rd.h"
#include "servers/rendering/renderer_rd/pipeline_hash_map_rd.h"
#include "servers/rendering/renderer_rd/renderer_compositor_rd.h"
#include "servers/rendering/renderer_rd/renderer_scene_render_rd.h"
#include "servers/rendering/renderer_rd/storage_rd/material_storage.h"
#include "servers/rendering/renderer_rd/storage_rd/render_data_rd.h"
#include "servers/rendering/renderer_rd/storage_rd/render_scene_buffers_rd.h"
#include "servers/rendering/renderer_rd/storage_rd/texture_storage.h"
#include "servers/rendering/renderer_rd/uniform_set_cache_rd.h"
#include "servers/rendering/rendering_perf_features.h"
#include "servers/rendering/rendering_server_default.h"
#include "servers/rendering/rendering_server_globals.h"

using namespace RendererRD;

#define RB_SCOPE_SKY SNAME("sky_buffers")
#define RB_HALF_TEXTURE SNAME("half_texture")
#define RB_HALF_DEPTH SNAME("half_reprojection_depth")
#define RB_QUARTER_TEXTURE SNAME("quarter_texture")
// render_mode half_res_reprojection: the pass drawn at a quarter of each axis, and the full resolution resolve that
// HALF_RES_COLOR then reads: two take turns, this frame's written from last frame's (SkyReprojectState::resolved).
#define RB_REPROJECT_NEW SNAME("reproject_new")
#define RB_REPROJECT_NEW_PAIR SNAME("reproject_new_pair")
#define RB_REPROJECT_OUT SNAME("reproject_out")
#define RB_REPROJECT_RESOLVE_0 SNAME("reproject_resolve_0")
#define RB_REPROJECT_RESOLVE_1 SNAME("reproject_resolve_1")
#define RB_REPROJECT_STATE SNAME("sky_reproject")
#define RB_TABLE_STATE SNAME("sky_table")
#define RB_REPROJECT_NEW_DEPTH SNAME("reproject_new_depth")
#define RB_REPROJECT_NEW_DEPTH_PAIR SNAME("reproject_new_depth_pair")
#define RB_REPROJECT_DEPTH_0 SNAME("reproject_depth_0")
#define RB_REPROJECT_DEPTH_1 SNAME("reproject_depth_1")
#define RB_HIDDEN_FIND SNAME("hidden_find")
#define RB_HIDDEN_MASK_0 SNAME("hidden_mask_0")
#define RB_HIDDEN_MASK_1 SNAME("hidden_mask_1")

////////////////////////////////////////////////////////////////////////////////
// SKY COMPUTE SHADER (docs/ideas/async-sky.md)

String SkyComputeShaderRD::convert_code(const String &p_code) {
	// gl_FragCoord cannot be defined as a macro (names starting gl_ are reserved), so it is renamed in the text.
	return p_code.replace("gl_FragCoord", "sky_frag_coord").replace("discard;", "{ sky_discarded = true; return; }");
}

bool SkyComputeShaderRD::setup_from_sky(const ShaderRD &p_sky_shader) {
	const char *fragment = p_sky_shader.get_fragment_source();
	ERR_FAIL_NULL_V(fragment, false);
	String code = String::utf8(fragment);

	// The fragment's inputs and outputs become globals the compute main() fills and stores.
	static const char *const replaced[][2] = {
		{ "layout(location = 0) in vec2 uv_interp;", "" },
		{ "layout(location = 0) out vec4 frag_color;", "vec4 frag_color;" },
		{ "layout(location = 1) out float frag_reprojection_depth;", "float frag_reprojection_depth;" },
		{ "void main() {", "void sky_main() {" },
	};
	for (const auto &pair : replaced) {
		if (!code.contains(pair[0])) {
			WARN_PRINT(vformat("Sky compute variant off: sky.glsl's fragment stage no longer has \"%s\".", pair[0]));
			return false;
		}
		code = code.replace(pair[0], pair[1]);
	}
	if (code.find("layout(location") >= 0) {
		WARN_PRINT("Sky compute variant off: sky.glsl's fragment stage has an input or output the compute variant does not write.");
		return false;
	}
	code = convert_code(code);

	// Derivatives over 2 x 2 quads of each 8 x 8 group, like a fragment shader's (VK_KHR/NV_compute_shader_derivatives;
	// the driver renames the extension for KHR-only devices). The extension directive goes before any code.
	const String prelude = String("#VERSION_DEFINES\n") +
			"#extension GL_NV_compute_shader_derivatives : require\n"
			"#ifndef SKY_SEGMENT_COUNT\n"
			"#define SKY_SEGMENT_COUNT 1\n"
			"#endif\n"
			// The workgroup's pixels (RD_SKY_GROUP): 8 x 8 by default; 8 x 4 or 4 x 4 make 2 or 4 times the groups of
			// the same pixels, so a small pass (a time-sliced band) reaches more SMs (docs/ideas/clouds.md, 8 Dec).
			"#ifndef SKY_GROUP_X\n"
			"#define SKY_GROUP_X 8\n"
			"#define SKY_GROUP_Y 8\n"
			"#endif\n"
			// The quads are 2 x 2 in x and y within each z: each segment (z) has its own derivatives.
			"layout(local_size_x = SKY_GROUP_X, local_size_y = SKY_GROUP_Y, local_size_z = SKY_SEGMENT_COUNT) in;\n"
			"layout(derivative_group_quadsNV) in;\n"
			"#define SKY_COMPUTE\n"
			"#define sky_segment_index gl_LocalInvocationID.z\n"
			"vec2 uv_interp;\n"
			"vec4 sky_frag_coord;\n"
			"bool sky_discarded = false;\n"
			"#ifdef SKY_SEGMENTED\n"
			// Each segment's premultiplied colour and alpha (1 - its transmittance), and REPROJECTION_DEPTH; what
			// sky_finish() needs besides, kept from segment 0.
			"shared vec4 sky_segment_color[SKY_SEGMENT_COUNT][SKY_GROUP_X * SKY_GROUP_Y];\n"
			"shared float sky_segment_depth[SKY_SEGMENT_COUNT][SKY_GROUP_X * SKY_GROUP_Y];\n"
			"bool sky_segment_written = false;\n"
			"vec3 sky_segment_cube_normal;\n"
			"vec2 sky_segment_uv;\n"
			"vec4 sky_segment_custom_fog;\n"
			"void sky_segment_out(vec3 p_color, float p_alpha, float p_depth, vec3 p_cube_normal, vec2 p_uv, vec4 p_custom_fog) {\n"
			"	uint lid = gl_LocalInvocationID.x + uint(SKY_GROUP_X) * gl_LocalInvocationID.y;\n"
			"	sky_segment_color[gl_LocalInvocationID.z][lid] = vec4(p_color, p_alpha);\n"
			"	sky_segment_depth[gl_LocalInvocationID.z][lid] = p_depth;\n"
			"	sky_segment_written = true;\n"
			"	sky_segment_cube_normal = p_cube_normal;\n"
			"	sky_segment_uv = p_uv;\n"
			"	sky_segment_custom_fog = p_custom_fog;\n"
			"}\n"
			"#ifdef SKY_SEGMENT_SHARE\n"
			// Each segment's running transmittance (float bits), read and written with atomics, without barriers:
			// a stale value is a larger one, so the product stays an upper bound (Moloney et al. 2011's occlusion
			// updates between chunks, made continuous).
			"shared uint sky_segment_share[SKY_SEGMENT_COUNT][SKY_GROUP_X * SKY_GROUP_Y];\n"
			"float sky_segment_front_transmittance(float p_segment_transmittance) {\n"
			"	uint lid = gl_LocalInvocationID.x + uint(SKY_GROUP_X) * gl_LocalInvocationID.y;\n"
			"	uint z = gl_LocalInvocationID.z;\n"
			"	if (z + 1u < uint(SKY_SEGMENT_COUNT)) {\n"
			"		atomicMin(sky_segment_share[z][lid], floatBitsToUint(clamp(p_segment_transmittance, 0.0, 1.0)));\n"
			"	}\n"
			"	float front = 1.0;\n"
			"	for (uint s = 0u; s < z; s++) {\n"
			"		front *= uintBitsToFloat(atomicOr(sky_segment_share[s][lid], 0u));\n"
			"	}\n"
			"	return front;\n"
			"}\n"
			"#endif\n"
			"#endif\n";
	if (!code.contains("#VERSION_DEFINES\n")) {
		return false;
	}
	code = code.replace_first("#VERSION_DEFINES\n", prelude);

	// The fragment's main() per pixel. The target's size comes in params.border_size, unused outside the radiance map
	// passes. Invocations past the edge still run (their quads need them for derivatives) but store nothing.
	code += R"(
layout(set = 4, binding = 0, rgba16f) uniform restrict writeonly image2D sky_out_color;
#if defined(USE_HALF_RES_PASS) && !defined(USE_CUBEMAP_PASS)
#define SKY_OUT_DEPTH
layout(set = 4, binding = 1, r32f) uniform restrict writeonly image2D sky_out_depth;
#endif

void main() {
#if defined(USE_PANORAMA_PASS)
	// A band of columns of the far panorama: params.projection holds its size and the band's first and last column;
	// the dispatch starts on an even column so the quads are whole.
	vec2 size = params.projection.xy;
	ivec2 pixel = ivec2(gl_GlobalInvocationID.xy) + ivec2(int(params.projection.z) & ~1, 0);
	bool store = pixel.x >= int(params.projection.z) && pixel.x < int(params.projection.w);
#elif defined(USE_CUBEMAP_PASS)
	// A band of rows of the radiance map (time slicing): params.projection holds the map's size and the band's first
	// and last row; the dispatch starts on an even row so the quads match the raster pass's.
	vec2 size = params.projection.xy;
	ivec2 pixel = ivec2(gl_GlobalInvocationID.xy) + ivec2(0, int(params.projection.z) & ~1);
	bool store = pixel.y >= int(params.projection.z) && pixel.y < int(params.projection.w);
#else
	vec2 size = params.border_size;
	ivec2 pixel = ivec2(gl_GlobalInvocationID.xy);
	bool store = true;
#endif
	sky_frag_coord = vec4(vec2(pixel) + 0.5, 0.0, 1.0);
	uv_interp = sky_frag_coord.xy / size * 2.0 - 1.0;
	frag_color = vec4(0.0);
#ifdef SKY_OUT_DEPTH
	frag_reprojection_depth = 0.0;
#endif
#ifdef SKY_SEGMENT_SHARE
	sky_segment_share[gl_LocalInvocationID.z][gl_LocalInvocationID.x + uint(SKY_GROUP_X) * gl_LocalInvocationID.y] = floatBitsToUint(1.0);
	memoryBarrierShared();
	barrier();
#endif
	sky_main();
#ifdef SKY_SEGMENTED
	// Segmented march: front to back over the segments (the "over" operator is associative, so each segment marched
	// from transmittance 1 composites exactly). A segment that discards adds nothing; segment 0 discarding drops the
	// pixel, as the 16x16 settled turn does for all of them. REPROJECTION_DEPTH: the nearest segment with alpha above
	// 1%, else the nearest that wrote one. Every invocation reaches the barrier: discard only returns from sky_main().
	uint lid = gl_LocalInvocationID.x + uint(SKY_GROUP_X) * gl_LocalInvocationID.y;
	if (!sky_segment_written) {
		sky_segment_color[gl_LocalInvocationID.z][lid] = vec4(0.0, 0.0, 0.0, -1.0);
		sky_segment_depth[gl_LocalInvocationID.z][lid] = 0.0;
	}
	memoryBarrierShared();
	barrier();
	if (gl_LocalInvocationID.z != 0u) {
		return;
	}
	if (!sky_discarded) {
		vec3 sum = vec3(0.0);
		float transmittance = 1.0;
		float depth = 0.0;
		float any_depth = 0.0;
		for (int s = 0; s < SKY_SEGMENT_COUNT; s++) {
			vec4 c = sky_segment_color[s][lid];
			if (c.a < 0.0) {
				continue;
			}
			float d = sky_segment_depth[s][lid];
			if (d > 0.0) {
				any_depth = any_depth > 0.0 ? any_depth : d;
				depth = (depth == 0.0 && c.a > 0.01) ? d : depth;
			}
			sum += transmittance * c.rgb;
			transmittance *= 1.0 - c.a;
		}
		sky_finish(sum, 1.0 - transmittance, depth > 0.0 ? depth : any_depth, sky_segment_cube_normal, sky_segment_uv, sky_segment_custom_fog);
	}
#endif
	if (!store || any(greaterThanEqual(vec2(pixel), size))) {
		return;
	}
	if (sky_discarded) {
#ifdef USE_QUARTER_RES_PASS
		return; // the target keeps what it held, as the raster pass's
#endif
		// What the raster pass's clear leaves there (alpha -1: not drawn this frame, for the resolve).
		frag_color = vec4(0.0, 0.0, 0.0, -1.0);
#ifdef SKY_OUT_DEPTH
		frag_reprojection_depth = 0.0;
#endif
	}
	imageStore(sky_out_color, pixel, frag_color);
#ifdef SKY_OUT_DEPTH
	imageStore(sky_out_depth, pixel, vec4(frag_reprojection_depth));
#endif
}
)";
	compute_code = code.utf8();
	setup(nullptr, nullptr, compute_code.get_data(), "SkyComputeShaderRD");
	return true;
}

////////////////////////////////////////////////////////////////////////////////
// SKY SHADER

void SkyRD::SkyShaderData::set_code(const String &p_code) {
	//compile

	code = p_code;
	valid = false;
	ubo_size = 0;
	uniforms.clear();

	if (code.is_empty()) {
		return; //just invalid, but no error
	}

	ShaderCompiler::GeneratedCode gen_code;
	ShaderCompiler::IdentifierActions actions;
	actions.entry_point_stages["sky"] = ShaderCompiler::STAGE_FRAGMENT;

	uses_time = false;
	uses_half_res = false;
	uses_half_res_reprojection = false;
	uses_quarter_res = false;
	uses_position = false;
	uses_light = false;
	uses_radiance = false;
	uses_panorama = false;
	uses_quarter_res_table = false;
	bool uses_segments = false;

	actions.render_mode_flags["use_half_res_pass"] = &uses_half_res;
	actions.render_mode_flags["half_res_reprojection"] = &uses_half_res_reprojection;
	actions.render_mode_flags["use_quarter_res_pass"] = &uses_quarter_res;

	actions.usage_flag_pointers["TIME"] = &uses_time;
	actions.usage_flag_pointers["RADIANCE"] = &uses_radiance;
	actions.usage_flag_pointers["REPROJECTION_SEGMENT"] = &uses_segments;
	actions.usage_flag_pointers["QUARTER_RES_TABLE"] = &uses_quarter_res_table;
	actions.usage_flag_pointers["AT_PANORAMA_PASS"] = &uses_panorama;
	actions.usage_flag_pointers["far_panorama"] = &uses_panorama;
	actions.usage_flag_pointers["POSITION"] = &uses_position;
	actions.usage_flag_pointers["LIGHT0_ENABLED"] = &uses_light;
	actions.usage_flag_pointers["LIGHT0_ENERGY"] = &uses_light;
	actions.usage_flag_pointers["LIGHT0_DIRECTION"] = &uses_light;
	actions.usage_flag_pointers["LIGHT0_COLOR"] = &uses_light;
	actions.usage_flag_pointers["LIGHT0_SIZE"] = &uses_light;
	actions.usage_flag_pointers["LIGHT1_ENABLED"] = &uses_light;
	actions.usage_flag_pointers["LIGHT1_ENERGY"] = &uses_light;
	actions.usage_flag_pointers["LIGHT1_DIRECTION"] = &uses_light;
	actions.usage_flag_pointers["LIGHT1_COLOR"] = &uses_light;
	actions.usage_flag_pointers["LIGHT1_SIZE"] = &uses_light;
	actions.usage_flag_pointers["LIGHT2_ENABLED"] = &uses_light;
	actions.usage_flag_pointers["LIGHT2_ENERGY"] = &uses_light;
	actions.usage_flag_pointers["LIGHT2_DIRECTION"] = &uses_light;
	actions.usage_flag_pointers["LIGHT2_COLOR"] = &uses_light;
	actions.usage_flag_pointers["LIGHT2_SIZE"] = &uses_light;
	actions.usage_flag_pointers["LIGHT3_ENABLED"] = &uses_light;
	actions.usage_flag_pointers["LIGHT3_ENERGY"] = &uses_light;
	actions.usage_flag_pointers["LIGHT3_DIRECTION"] = &uses_light;
	actions.usage_flag_pointers["LIGHT3_COLOR"] = &uses_light;
	actions.usage_flag_pointers["LIGHT3_SIZE"] = &uses_light;

	actions.uniforms = &uniforms;

	// !BAS! Contemplate making `SkyShader sky` accessible from this struct or even part of this struct.
	RendererSceneRenderRD *scene_singleton = static_cast<RendererSceneRenderRD *>(RendererSceneRenderRD::singleton);

	Error err;
	{
		MutexLock compiler_lock(scene_singleton->sky.sky_shader.compiler_mutex);
		err = scene_singleton->sky.sky_shader.compiler.compile(RSE::SHADER_SKY, code, &actions, path, gen_code);
	}
	ERR_FAIL_COND_MSG(err != OK, "Shader compilation failed.");

	if (version.is_null()) {
		version = scene_singleton->sky.sky_shader.shader.version_create();
	}

#if 0
	print_line("**compiling shader:");
	print_line("**defines:\n");
	for (int i = 0; i < gen_code.defines.size(); i++) {
		print_line(gen_code.defines[i]);
	}

	HashMap<String, String>::Iterator el = gen_code.code.begin();
	while (el) {
		print_line("\n**code " + el->key + ":\n" + el->value);
		++el;
	}

	print_line("\n**uniforms:\n" + gen_code.uniforms);
	print_line("\n**vertex_globals:\n" + gen_code.stage_globals[ShaderCompiler::STAGE_VERTEX]);
	print_line("\n**fragment_globals:\n" + gen_code.stage_globals[ShaderCompiler::STAGE_FRAGMENT]);
#endif

	scene_singleton->sky.sky_shader.shader.version_set_code(version, gen_code.code, gen_code.uniforms, gen_code.stage_globals[ShaderCompiler::STAGE_VERTEX], gen_code.stage_globals[ShaderCompiler::STAGE_FRAGMENT], gen_code.defines);
	ERR_FAIL_COND(!scene_singleton->sky.sky_shader.shader.version_is_valid(version));

	// The compute variants of the lower resolution passes (async-sky.md), single view only.
	wait_compute_pipelines();
	for (int i = 0; i < SKY_COMPUTE_VERSION_MAX; i++) {
		compute_shaders[i] = RID();
		compute_pipelines[i] = RID(); // Freed with their shader.
	}
	specialized_uniforms.clear();
	for (const KeyValue<StringName, ShaderLanguage::ShaderNode::Uniform> &E : uniforms) {
		const ShaderLanguage::ShaderNode::Uniform &u = E.value;
		if (u.specialize && !u.default_value.is_empty() && u.array_size == 0 && u.scope == ShaderLanguage::ShaderNode::Uniform::SCOPE_LOCAL) {
			specialized_uniforms.push_back({ E.key, ShaderLanguage::constant_value_to_variant(u.default_value, u.type, 0, u.hint), scene_singleton->sky.sky_shader.compiler.get_uniform_code_name(E.key), "(" + ShaderCompiler::get_constant_code(u.type, u.default_value) + ")" });
		}
	}
	clear_layer_variants();
	layer_code = scene_singleton->sky._layer_variants_enabled(this) ? gen_code : ShaderCompiler::GeneratedCode();

	compute_group = -1;
	compute_code.clear();
	compute_defines.clear();
	// A sky with the table (QUARTER_RES_TABLE) has no compute passes: they would draw its quarter resolution pass over the screen.
	const bool has_table = scene_singleton->sky.quarter_table_size.x > 0 && uses_quarter_res_table && uses_quarter_res;
	if (scene_singleton->sky.sky_compute.supported && !has_table && (uses_half_res || uses_quarter_res)) {
		for (const KeyValue<String, String> &E : gen_code.code) {
			compute_code[E.key] = SkyComputeShaderRD::convert_code(E.value);
		}
		compute_uniforms = gen_code.uniforms;
		compute_globals = SkyComputeShaderRD::convert_code(gen_code.stage_globals[ShaderCompiler::STAGE_FRAGMENT]);
		// A shader that marches by REPROJECTION_SEGMENT gets several invocations per pixel in its compute passes,
		// composited front to back (rendering/environment/sky/march_segments, compiled in compile_compute()).
		compute_defines = gen_code.defines;
		compute_uses_segments = uses_segments;
		compile_compute(scene_singleton->sky._compute_group(), scene_singleton->sky._compute_segments());
	}

	ubo_size = gen_code.uniform_total_size;
	ubo_offsets = gen_code.uniform_offsets;
	texture_uniforms = gen_code.texture_uniforms;

	//update pipelines

	for (int i = 0; i < SKY_VERSION_MAX; i++) {
		RD::PipelineDepthStencilState depth_stencil_state;
		depth_stencil_state.enable_depth_test = true;
		depth_stencil_state.depth_compare_operator = RD::COMPARE_OP_GREATER_OR_EQUAL;

		if (scene_singleton->sky.sky_shader.shader.is_variant_enabled(i)) {
			RID shader_variant = scene_singleton->sky.sky_shader.shader.version_get_shader(version, i);
			// The half-res variant writes REPROJECTION_DEPTH to a second target (sky.glsl).
			pipelines[i].setup(shader_variant, RD::RENDER_PRIMITIVE_TRIANGLES, RD::PipelineRasterizationState(), RD::PipelineMultisampleState(), depth_stencil_state, RD::PipelineColorBlendState::create_disabled(i == SKY_VERSION_HALF_RES ? 2 : 1), 0);
		} else {
			pipelines[i].clear();
		}
	}

	valid = true;
}

Vector<String> SkyRD::SkyShaderData::_get_compute_defines(int p_group, int p_segments) const {
	// The workgroup (rendering/environment/sky/compute_group): 8 x 8 by default; 8 x 4 or 4 x 4 make 2 or 4 times
	// the workgroups of the same pixels, so a small pass (the radiance map's band) reaches more SMs.
	Vector<String> defines = compute_defines;
	if (compute_uses_segments && p_segments > 1) {
		defines.push_back(vformat("\n#define SKY_SEGMENTED\n#define SKY_SEGMENT_COUNT %d\n", p_segments));
		if (static_cast<RendererSceneRenderRD *>(RendererSceneRenderRD::singleton)->sky.sky_compute.segment_share) {
			defines.push_back("\n#define SKY_SEGMENT_SHARE\n");
		}
	}
	if (p_group == 1) {
		defines.push_back("\n#define SKY_GROUP_X 8\n#define SKY_GROUP_Y 4\n");
	} else if (p_group == 2) {
		defines.push_back("\n#define SKY_GROUP_X 4\n#define SKY_GROUP_Y 4\n");
	}
	return defines;
}

void SkyRD::SkyShaderData::compile_compute(int p_group, int p_segments) {
	RendererSceneRenderRD *scene_singleton = static_cast<RendererSceneRenderRD *>(RendererSceneRenderRD::singleton);
	SkyComputeShaderRD &compute_shader = scene_singleton->sky.sky_compute.shader;
	wait_compute_pipelines(); // their shaders are about to be freed
	for (int i = 0; i < SKY_COMPUTE_VERSION_MAX; i++) {
		compute_shaders[i] = RID();
		compute_pipelines[i] = RID(); // Freed with their shader.
	}
	specialized_compiled = false; // Made again by _sync_compute_group().
	for (int i = 0; i < SKY_COMPUTE_VERSION_MAX; i++) {
		specialized_shaders[i] = RID();
		specialized_pipelines[i] = RID();
	}
	compute_group = p_group;
	compute_segments = p_segments;
	if (compute_code.is_empty()) {
		return;
	}
	if (compute_version.is_null()) {
		compute_version = compute_shader.version_create();
	}
	const Vector<String> defines = _get_compute_defines(p_group, p_segments);
	compute_shader.version_set_compute_code(compute_version, compute_code, compute_uniforms, compute_globals, defines);
	if (compute_shader.version_is_valid(compute_version)) {
		for (int i = 0; i < SKY_COMPUTE_VERSION_MAX; i++) {
			compute_shaders[i] = compute_shader.version_get_shader(compute_version, i);
		}
		// The pipelines are made on a worker now (is_compute_ready()), or on first use (SkyRD::_compute_sky) with
		// rendering/environment/sky/async_compute_pipelines off.
		if (GLOBAL_GET_CACHED(bool, "rendering/environment/sky/async_compute_pipelines")) {
			// One per variant, side by side (each is a whole driver compile); reported meanwhile by
			// get_rendering_not_ready_reasons() as a pipeline compilation.
			for (int i = 0; i < SKY_COMPUTE_VERSION_MAX; i++) {
				pipeline_hash_map_rd_compilations_in_flight.increment();
			}
			compute_task = WorkerThreadPool::get_singleton()->add_native_group_task(
					[](void *p_data, uint32_t p_index) { static_cast<SkyShaderData *>(p_data)->_make_compute_pipeline(SkyComputeVersion(p_index)); },
					this, SKY_COMPUTE_VERSION_MAX, -1, true, "Sky compute pipelines");
		}
	} else {
		WARN_PRINT_ONCE("A sky shader's compute variant failed to compile: its lower resolution passes stay raster.");
	}
}

void SkyRD::SkyShaderData::_make_compute_pipeline(SkyComputeVersion p_version) {
	if (compute_shaders[p_version].is_valid()) {
		const uint64_t start = OS::get_singleton()->get_ticks_usec();
		compute_pipelines[p_version] = RD::get_singleton()->compute_pipeline_create(compute_shaders[p_version]);
		if (compute_pipelines[p_version].is_valid()) {
			compute_ready_mask.fetch_or(1u << p_version, std::memory_order_release);
		}
		print_verbose(vformat("Sky: compute pipeline %d made on a worker in %d ms.", p_version, int((OS::get_singleton()->get_ticks_usec() - start) / 1000)));
	}
	pipeline_hash_map_rd_compilations_in_flight.decrement();
}

String SkyRD::SkyShaderData::_specialize_code(const String &p_code, uint32_t p_mask) const {
	String code_out = p_code;
	for (int i = 0; i < specialized_uniforms.size(); i++) {
		if (i < 32 && !(p_mask & (1u << i))) {
			continue;
		}
		const SpecializedUniform &u = specialized_uniforms[i];
		String out;
		int from = 0;
		int at = code_out.find(u.code_name);
		while (at >= 0) {
			const int end = at + u.code_name.length();
			const bool whole = end >= code_out.length() || !is_ascii_identifier_char(code_out[end]); // not another's prefix
			out += code_out.substr(from, at - from) + (whole ? u.constant : u.code_name);
			from = end;
			at = code_out.find(u.code_name, end);
		}
		code_out = out + code_out.substr(from);
	}
	return code_out;
}

// The general compute variants serve every material; a specialized set beside them is swapped in while it applies, as a
// renderer's ubershader stands in for its specialized pipelines until those have compiled, and as games compile a shader
// for the uniform values it mostly runs with (Crawford and O'Boyle, "Specialization Opportunities in Graphical
// Workloads", PACT 2019). What it buys here is code size: a march that spans more code than an SM's instruction cache
// (128 KB, 16 bytes an instruction) waits on instruction fetches (docs/ideas/clouds.md).
void SkyRD::SkyShaderData::compile_specialized() {
	specialized_compiled = true;
	if (specialized_uniforms.is_empty() || compute_code.is_empty() || compute_group < 0) {
		return;
	}
	SkyComputeShaderRD &compute_shader = static_cast<RendererSceneRenderRD *>(RendererSceneRenderRD::singleton)->sky.sky_compute.shader;
	if (specialized_version.is_null()) {
		specialized_version = compute_shader.version_create();
	}
	HashMap<String, String> code_s;
	for (const KeyValue<String, String> &E : compute_code) {
		code_s[E.key] = _specialize_code(E.value);
	}
	compute_shader.version_set_compute_code(specialized_version, code_s, compute_uniforms, _specialize_code(compute_globals), _get_compute_defines(compute_group, compute_segments));
	if (!compute_shader.version_is_valid(specialized_version)) {
		WARN_PRINT_ONCE("A sky shader's specialized compute variant failed to compile: its general one is used.");
		return;
	}
	for (int i = 0; i < SKY_COMPUTE_VERSION_MAX; i++) {
		specialized_shaders[i] = compute_shader.version_get_shader(specialized_version, i);
		pipeline_hash_map_rd_compilations_in_flight.increment();
	}
	specialized_task = WorkerThreadPool::get_singleton()->add_native_group_task(
			[](void *p_data, uint32_t p_index) { static_cast<SkyShaderData *>(p_data)->_make_specialized_pipeline(SkyComputeVersion(p_index)); },
			this, SKY_COMPUTE_VERSION_MAX, -1, true, "Sky specialized compute pipelines");
}

void SkyRD::SkyShaderData::_make_specialized_pipeline(SkyComputeVersion p_version) {
	if (specialized_shaders[p_version].is_valid()) {
		const uint64_t start = OS::get_singleton()->get_ticks_usec();
		specialized_pipelines[p_version] = RD::get_singleton()->compute_pipeline_create(specialized_shaders[p_version]);
		if (specialized_pipelines[p_version].is_valid()) {
			specialized_ready_mask.fetch_or(1u << p_version, std::memory_order_release);
		}
		print_verbose(vformat("Sky: specialized compute pipeline %d made on a worker in %d ms.", p_version, int((OS::get_singleton()->get_ticks_usec() - start) / 1000)));
	}
	pipeline_hash_map_rd_compilations_in_flight.decrement();
}

static int count_bits(uint32_t p_bits) {
	int count = 0;
	for (; p_bits; p_bits &= p_bits - 1) {
		count++;
	}
	return count;
}

int SkyRD::SkyShaderData::_find_layer_variant(uint32_t p_mask) const {
	for (uint32_t i = 0; i < layer_variants.size(); i++) {
		if (layer_variants[i]->mask == p_mask) {
			return i;
		}
	}
	return -1;
}

int SkyRD::SkyShaderData::_find_unused_layer_variant() const {
	const uint64_t frame = Engine::get_singleton()->get_frames_drawn();
	int oldest = -1;
	for (uint32_t i = 0; i < layer_variants.size(); i++) {
		const LayerVariant *v = layer_variants[i];
		bool in_use = v->last_use + LAYER_VARIANT_UNUSED_FRAMES > frame;
		for (const LayerVariant::Pass &pass : v->passes) {
			in_use = in_use || pass.state.load(std::memory_order_acquire) == LayerVariant::Pass::COMPILING;
		}
		if (!in_use && (oldest < 0 || v->last_use < layer_variants[oldest]->last_use)) {
			oldest = i;
		}
	}
	return oldest;
}

uint32_t SkyRD::SkyShaderData::_get_layer_mask(uint32_t p_mask) const {
	if (layer_variants.size() < LAYER_VARIANTS_MAX || _find_layer_variant(p_mask) >= 0 || _find_unused_layer_variant() >= 0) {
		return p_mask;
	}
	return 0;
}

bool SkyRD::SkyShaderData::is_layer_settled(SkyVersion p_version, uint32_t p_mask) const {
	if (layer_code.code.is_empty()) {
		return true; // The general version draws them.
	}
	const int index = _find_layer_variant(_get_layer_mask(p_mask));
	return index >= 0 && layer_variants[index]->passes[p_version].state.load(std::memory_order_acquire) >= LayerVariant::Pass::READY;
}

RID SkyRD::SkyShaderData::get_layer_pipeline(SkyVersion p_version, RD::FramebufferFormatID p_format, uint32_t p_mask) {
	using Pass = LayerVariant::Pass;
	const uint64_t frame = Engine::get_singleton()->get_frames_drawn();
	p_mask = _get_layer_mask(p_mask);
	const int index = _find_layer_variant(p_mask);
	LayerVariant *variant = index >= 0 ? layer_variants[index] : nullptr;
	if (!variant) {
		while (layer_variants.size() >= LAYER_VARIANTS_MAX) {
			const int unused = _find_unused_layer_variant();
			if (unused < 0) {
				break; // The one without constants, on top.
			}
			print_verbose(vformat("Sky: the layer pipelines with %d uniforms as constants freed, unused.", count_bits(layer_variants[unused]->mask)));
			_free_layer_variant(layer_variants[unused]);
			layer_variants.remove_at(unused);
		}
		variant = memnew(LayerVariant);
		variant->shader_data = this;
		variant->mask = p_mask;
		for (int i = 0; i < SKY_VERSION_MAX; i++) {
			variant->passes[i].variant = variant;
			variant->passes[i].version = SkyVersion(i);
		}
		layer_variants.push_back(variant);
	}
	variant->last_use = frame;
	Pass &pass = variant->passes[p_version];
	uint32_t state = pass.state.load(std::memory_order_acquire);
	if (state != Pass::COMPILING && (state == Pass::NOT_ASKED || pass.format != p_format)) {
		if (pass.task != WorkerThreadPool::INVALID_TASK_ID) {
			WorkerThreadPool::get_singleton()->wait_for_task_completion(pass.task);
			pass.task = WorkerThreadPool::INVALID_TASK_ID;
		}
		if (pass.pipeline.is_valid()) {
			RD::get_singleton()->free_rid(pass.pipeline);
			pass.pipeline = RID();
		}
		pass.format = p_format;
		pass.state.store(Pass::COMPILING, std::memory_order_relaxed);
		pipeline_hash_map_rd_compilations_in_flight.increment();
		if (GLOBAL_GET_CACHED(bool, "rendering/environment/sky/async_compute_pipelines")) {
			pass.task = WorkerThreadPool::get_singleton()->add_native_task([](void *p_pass) { static_cast<Pass *>(p_pass)->variant->shader_data->_make_layer_pipeline(static_cast<Pass *>(p_pass)); }, &pass, false, "Sky layer pipeline");
		} else {
			_make_layer_pipeline(&pass);
		}
		state = pass.state.load(std::memory_order_acquire);
	}
	if (state == Pass::READY) {
		return pass.pipeline;
	}
	// Another one stands in: the closest, by how many of the uniforms it takes for constants wrongly, then by its size.
	LayerVariant *stand_in = nullptr;
	int least = INT32_MAX;
	for (LayerVariant *v : layer_variants) {
		const Pass &other = v->passes[p_version];
		if (other.state.load(std::memory_order_acquire) == Pass::READY && other.format == p_format) {
			const int off = 64 * count_bits(v->mask & ~p_mask) + count_bits(p_mask & ~v->mask);
			if (off < least) {
				least = off;
				stand_in = v;
			}
		}
	}
	if (!stand_in) {
		return RID();
	}
	stand_in->last_use = frame;
	return stand_in->passes[p_version].pipeline;
}

void SkyRD::SkyShaderData::_make_layer_pipeline(LayerVariant::Pass *p_pass) {
	LayerVariant &variant = *p_pass->variant;
	SkyShaderRD &shader = static_cast<RendererSceneRenderRD *>(RendererSceneRenderRD::singleton)->sky.sky_shader.layer_shader;
	const uint64_t start = OS::get_singleton()->get_ticks_usec();
	RID shader_rd;
	{
		MutexLock lock(variant.mutex);
		if (variant.version.is_null()) {
			variant.version = shader.version_create();
			HashMap<String, String> code_s;
			for (const KeyValue<String, String> &E : layer_code.code) {
				code_s[E.key] = _specialize_code(E.value, variant.mask);
			}
			shader.version_set_code(variant.version, code_s, layer_code.uniforms, layer_code.stage_globals[ShaderCompiler::STAGE_VERTEX], _specialize_code(layer_code.stage_globals[ShaderCompiler::STAGE_FRAGMENT], variant.mask), layer_code.defines);
		}
		shader_rd = shader.version_get_shader(variant.version, p_pass->version);
	}
	const uint64_t compiled = OS::get_singleton()->get_ticks_usec();
	if (shader_rd.is_valid()) {
		const bool two_targets = p_pass->version == SKY_VERSION_HALF_RES; // REPROJECTION_DEPTH's
		RD::PipelineDepthStencilState depth_stencil_state;
		depth_stencil_state.enable_depth_test = true;
		depth_stencil_state.depth_compare_operator = RD::COMPARE_OP_GREATER_OR_EQUAL;
		p_pass->pipeline = RD::get_singleton()->render_pipeline_create(shader_rd, p_pass->format, RD::INVALID_ID, RD::RENDER_PRIMITIVE_TRIANGLES, RD::PipelineRasterizationState(), RD::PipelineMultisampleState(), depth_stencil_state, RD::PipelineColorBlendState::create_disabled(two_targets ? 2 : 1));
	}
	const bool made = shader_rd.is_valid() && p_pass->pipeline.is_valid();
	print_verbose(vformat("Sky: layer pipeline %d with %d of %d uniforms as constants %s, %d ms for the shader and %d ms for the pipeline.", p_pass->version, count_bits(variant.mask), specialized_uniforms.size(), made ? "made" : "failed", int((compiled - start) / 1000), int((OS::get_singleton()->get_ticks_usec() - compiled) / 1000)));
	p_pass->state.store(made ? LayerVariant::Pass::READY : LayerVariant::Pass::FAILED, std::memory_order_release);
	pipeline_hash_map_rd_compilations_in_flight.decrement();
}

void SkyRD::SkyShaderData::_free_layer_variant(LayerVariant *p_variant) {
	for (LayerVariant::Pass &pass : p_variant->passes) {
		if (pass.task != WorkerThreadPool::INVALID_TASK_ID) {
			WorkerThreadPool::get_singleton()->wait_for_task_completion(pass.task);
		}
	}
	if (p_variant->version.is_valid()) {
		static_cast<RendererSceneRenderRD *>(RendererSceneRenderRD::singleton)->sky.sky_shader.layer_shader.version_free(p_variant->version); // Its pipelines go with it.
	}
	memdelete(p_variant);
}

void SkyRD::SkyShaderData::clear_layer_variants() {
	for (LayerVariant *v : layer_variants) {
		_free_layer_variant(v);
	}
	layer_variants.clear();
}

void SkyRD::SkyShaderData::wait_compute_pipelines() {
	if (specialized_task != WorkerThreadPool::INVALID_TASK_ID) {
		WorkerThreadPool::get_singleton()->wait_for_group_task_completion(specialized_task);
		specialized_task = WorkerThreadPool::INVALID_TASK_ID;
	}
	specialized_ready_mask.store(0, std::memory_order_relaxed);
	if (compute_task != WorkerThreadPool::INVALID_TASK_ID) {
		WorkerThreadPool::get_singleton()->wait_for_group_task_completion(compute_task);
		compute_task = WorkerThreadPool::INVALID_TASK_ID;
	}
	compute_ready_mask.store(0, std::memory_order_relaxed);
}

bool SkyRD::SkyShaderData::is_compute_ready(SkyComputeVersion p_version) const {
	if (!GLOBAL_GET_CACHED(bool, "rendering/environment/sky/async_compute_pipelines")) {
		return true; // made on first use
	}
	return compute_ready_mask.load(std::memory_order_acquire) & (1u << p_version);
}

int SkyRD::_compute_group() const {
	if (sky_compute.group_env >= 0) {
		return sky_compute.group_env;
	}
	return CLAMP(GLOBAL_GET_CACHED(int, "rendering/environment/sky/compute_group"), 0, 2); // 4x4 by default: on the 4090, 3.6 ms off the reprojected pass and 1.6 ms off the radiance band (8 Dec)
}

int SkyRD::_compute_segments() const {
	if (sky_compute.segments_env > 0) {
		return sky_compute.segments_env;
	}
	return CLAMP(GLOBAL_GET_CACHED(int, "rendering/environment/sky/march_segments"), 1, 8);
}

bool SkyRD::_specialized_compute_enabled() const {
	static const String env = OS::get_singleton()->get_environment("RD_SKY_SPECIALIZE");
	return env.is_empty() ? GLOBAL_GET_CACHED(bool, "rendering/environment/sky/specialized_compute") : env.to_int() != 0;
}

bool SkyRD::_layer_variants_enabled(const SkyShaderData *p_shader_data) const {
	// Followed when a sky shader is compiled: a shader that has no uniform to write in keeps its one general version.
	static const String env = OS::get_singleton()->get_environment("BERLENGA_SKY_LAYER_VARIANTS");
	static const bool mobile = OS::get_singleton()->get_current_rendering_method() == "mobile";
	const bool enabled = env.is_empty() ? GLOBAL_GET_CACHED(bool, "rendering/environment/sky/mobile/specialized_passes") : env.to_int() != 0;
	return enabled && mobile && !p_shader_data->specialized_uniforms.is_empty() && (p_shader_data->uses_half_res || p_shader_data->uses_quarter_res);
}

void SkyRD::_sync_compute_group(SkyShaderData *p_shader_data) {
	if (p_shader_data && !p_shader_data->compute_code.is_empty()) {
		const int group = _compute_group();
		const int segments = p_shader_data->compute_uses_segments ? _compute_segments() : p_shader_data->compute_segments;
		if (group != p_shader_data->compute_group) {
			static const char *names[3] = { "8x8", "8x4", "4x4" };
			print_line(vformat("Sky: the compute passes' workgroup is now %s (rendering/environment/sky/compute_group).", names[group]));
		}
		if (segments != p_shader_data->compute_segments) {
			print_line(vformat("Sky: the compute passes now march each pixel with %d invocations (rendering/environment/sky/march_segments).", segments));
		}
		if (group != p_shader_data->compute_group || segments != p_shader_data->compute_segments) {
			p_shader_data->compile_compute(group, segments);
		}
		if (!p_shader_data->specialized_compiled && _specialized_compute_enabled()) {
			p_shader_data->compile_specialized();
		}
	}
}

bool SkyRD::SkyShaderData::is_animated() const {
	return false;
}

bool SkyRD::SkyShaderData::casts_shadows() const {
	return false;
}

RenderingServerTypes::ShaderNativeSourceCode SkyRD::SkyShaderData::get_native_source_code() const {
	RendererSceneRenderRD *scene_singleton = static_cast<RendererSceneRenderRD *>(RendererSceneRenderRD::singleton);

	return scene_singleton->sky.sky_shader.shader.version_get_native_source_code(version);
}

Pair<ShaderRD *, RID> SkyRD::SkyShaderData::get_native_shader_and_version() const {
	RendererSceneRenderRD *scene_singleton = static_cast<RendererSceneRenderRD *>(RendererSceneRenderRD::singleton);
	return { &scene_singleton->sky.sky_shader.shader, version };
}

SkyRD::SkyShaderData::~SkyShaderData() {
	wait_compute_pipelines(); // the worker writes into this
	clear_layer_variants();
	RendererSceneRenderRD *scene_singleton = static_cast<RendererSceneRenderRD *>(RendererSceneRenderRD::singleton);
	ERR_FAIL_NULL(scene_singleton);
	//pipeline variants will clear themselves if shader is gone
	if (version.is_valid()) {
		scene_singleton->sky.sky_shader.shader.version_free(version);
	}
	if (compute_version.is_valid()) {
		scene_singleton->sky.sky_compute.shader.version_free(compute_version);
	}
	if (specialized_version.is_valid()) {
		scene_singleton->sky.sky_compute.shader.version_free(specialized_version);
	}
}

////////////////////////////////////////////////////////////////////////////////
// Sky material

bool SkyRD::SkyMaterialData::update_parameters(const HashMap<StringName, Variant> &p_parameters, bool p_uniform_dirty, bool p_textures_dirty) {
	RendererSceneRenderRD *scene_singleton = static_cast<RendererSceneRenderRD *>(RendererSceneRenderRD::singleton);

	uniform_set_updated = true;

	specialized = !shader_data->specialized_uniforms.is_empty();
	specialized_mask = 0;
	for (int i = 0; i < shader_data->specialized_uniforms.size(); i++) {
		const SkyShaderData::SpecializedUniform &u = shader_data->specialized_uniforms[i];
		const Variant *v = p_parameters.getptr(u.name);
		if (v && v->get_type() != Variant::NIL && *v != u.value) {
			specialized = false;
		} else if (i < 32) {
			specialized_mask |= 1u << i;
		}
	}

	return update_parameters_uniform_set(p_parameters, p_uniform_dirty, p_textures_dirty, shader_data->uniforms, shader_data->ubo_offsets.ptr(), shader_data->texture_uniforms, shader_data->default_texture_params, shader_data->ubo_size, uniform_set, scene_singleton->sky.sky_shader.shader.version_get_shader(shader_data->version, 0), SKY_SET_MATERIAL, true, true);
}

SkyRD::SkyMaterialData::~SkyMaterialData() {
	free_parameters_uniform_set(uniform_set);
}

////////////////////////////////////////////////////////////////////////////////
// Render sky

static _FORCE_INLINE_ void store_transform_3x3(const Basis &p_basis, float *p_array) {
	p_array[0] = p_basis.rows[0][0];
	p_array[1] = p_basis.rows[1][0];
	p_array[2] = p_basis.rows[2][0];
	p_array[3] = 0;
	p_array[4] = p_basis.rows[0][1];
	p_array[5] = p_basis.rows[1][1];
	p_array[6] = p_basis.rows[2][1];
	p_array[7] = 0;
	p_array[8] = p_basis.rows[0][2];
	p_array[9] = p_basis.rows[1][2];
	p_array[10] = p_basis.rows[2][2];
	p_array[11] = 0;
}

void SkyRD::_render_sky(RD::DrawListID p_list, float p_time, RID p_pipeline, RID p_uniform_set, RID p_texture_set, const Projection &p_projection, const Basis &p_orientation, const Vector3 &p_position, float p_luminance_multiplier, float p_brightness_multiplier, float p_border_size, float p_res_luminance_multiplier, bool p_float_color_dither, const Vector2 &p_half_res_jitter) {
	SkyPushConstant sky_push_constant;

	memset(&sky_push_constant, 0, sizeof(SkyPushConstant));

	// We only need key components of our projection matrix
	sky_push_constant.projection[0] = p_projection.columns[2][0];
	sky_push_constant.projection[1] = p_projection.columns[0][0];
	sky_push_constant.projection[2] = p_projection.columns[2][1];
	sky_push_constant.projection[3] = p_projection.columns[1][1];

	sky_push_constant.position[0] = p_position.x;
	sky_push_constant.position[1] = p_position.y;
	sky_push_constant.position[2] = p_position.z;
	sky_push_constant.time = p_time;
	sky_push_constant.border_size[0] = p_border_size;
	sky_push_constant.border_size[1] = 1.0f - p_border_size * 2.0;
	sky_push_constant.luminance_multiplier = p_luminance_multiplier;
	sky_push_constant.brightness_multiplier = p_brightness_multiplier;
	sky_push_constant.res_luminance_multiplier = p_res_luminance_multiplier > 0.0f ? p_res_luminance_multiplier : p_luminance_multiplier;
	sky_push_constant.float_color_dither = p_float_color_dither;
	sky_push_constant.half_res_jitter[0] = p_half_res_jitter.x;
	sky_push_constant.half_res_jitter[1] = p_half_res_jitter.y;
	store_transform_3x3(p_orientation, sky_push_constant.orientation);

	RD::DrawListID draw_list = p_list;

	RD::get_singleton()->draw_list_bind_render_pipeline(draw_list, p_pipeline);

	// Update uniform sets.
	{
		RD::get_singleton()->draw_list_bind_uniform_set(draw_list, sky_scene_state.uniform_set, SKY_SET_UNIFORMS);
		if (p_uniform_set.is_valid() && RD::get_singleton()->uniform_set_is_valid(p_uniform_set)) { // Material may not have a uniform set.
			RD::get_singleton()->draw_list_bind_uniform_set(draw_list, p_uniform_set, SKY_SET_MATERIAL);
		}
		RD::get_singleton()->draw_list_bind_uniform_set(draw_list, p_texture_set, SKY_SET_TEXTURES);
		// Fog uniform set can be invalidated before drawing, so validate at draw time
		if (sky_scene_state.fog_uniform_set.is_valid() && RD::get_singleton()->uniform_set_is_valid(sky_scene_state.fog_uniform_set)) {
			RD::get_singleton()->draw_list_bind_uniform_set(draw_list, sky_scene_state.fog_uniform_set, SKY_SET_FOG);
		} else {
			RD::get_singleton()->draw_list_bind_uniform_set(draw_list, sky_scene_state.default_fog_uniform_set, SKY_SET_FOG);
		}
	}

	RD::get_singleton()->draw_list_set_push_constant(draw_list, &sky_push_constant, sizeof(SkyPushConstant));

	RD::get_singleton()->draw_list_draw(draw_list, false, 1u, 3u);
}

bool SkyRD::_render_layer(SkyShaderData *p_shader_data, SkyMaterialData *p_material, SkyVersion p_version, RID p_fb, BitField<RD::DrawFlags> p_flags, const Vector<Color> &p_clear_colors, const Rect2i &p_band, const Size2i &p_size, float p_time, RID p_texture_set, const Projection &p_projection, const Basis &p_orientation, const Vector3 &p_position, float p_luminance_multiplier, float p_brightness_multiplier, float p_border_size) {
	RD *rd = RD::get_singleton();
	const RD::FramebufferFormatID format = rd->framebuffer_get_format(p_fb);
	bool variants = !p_shader_data->layer_code.code.is_empty() && sky_scene_state.view_count == 1;
	RID pipeline;
	if (variants) {
		pipeline = p_shader_data->get_layer_pipeline(p_version, format, p_material->specialized_mask);
		if (pipeline.is_null() && p_shader_data->is_layer_settled(p_version, p_material->specialized_mask)) {
			variants = false; // It failed to compile: the general version.
		} else if (pipeline.is_null()) {
			const bool two_targets = p_version == SKY_VERSION_HALF_RES;
			Vector<Color> nothing;
			nothing.push_back(Color(0.0f, 0.0f, 0.0f, 0.0f));
			if (two_targets) {
				nothing.push_back(Color(0.0f, 0.0f, 0.0f, 0.0f));
			}
			rd->draw_list_begin(p_fb, two_targets ? (RD::DRAW_CLEAR_COLOR_0 | RD::DRAW_CLEAR_COLOR_1) : RD::DRAW_CLEAR_COLOR_0, nothing);
			rd->draw_list_end();
			return false;
		}
	}
	if (p_version == SKY_VERSION_HALF_RES || p_version == SKY_VERSION_QUARTER_RES) {
		perf_feature_set(PERF_SKY_SPECIALIZED, variants && p_material->specialized_mask != 0);
	}
	// The render area is the band; the viewport stays the whole target so the directions are unchanged.
	RD::DrawListID draw_list = rd->draw_list_begin(p_fb, p_flags, p_clear_colors, 1.0f, 0, Rect2(p_band));
	if (p_band.has_area()) {
		rd->draw_list_set_viewport(draw_list, Rect2(Vector2(), p_size));
		rd->draw_list_enable_scissor(draw_list, Rect2(p_band));
	}
	if (!variants) {
		pipeline = p_shader_data->pipelines[p_version].get_render_pipeline(RD::INVALID_ID, format, false, rd->draw_list_get_current_pass());
	}
	_render_sky(draw_list, p_time, pipeline, p_material->uniform_set, p_texture_set, p_projection, p_orientation, p_position, p_luminance_multiplier, p_brightness_multiplier, p_border_size);
	rd->draw_list_end();
	return true;
}

////////////////////////////////////////////////////////////////////////////////
// ReflectionData

void SkyRD::ReflectionData::clear_reflection_data() {
	layers.clear();
	radiance_base_octmap = RID();
	if (downsampled_radiance_octmap.is_valid()) {
		RD::get_singleton()->free_rid(downsampled_radiance_octmap);
	}
	downsampled_radiance_octmap = RID();
	downsampled_layer.mipmaps.clear();
	coefficient_buffer = RID();
}

void SkyRD::ReflectionData::update_reflection_data(int p_size, int p_mipmaps, bool p_use_array, RID p_base_cube, int p_base_layer, bool p_low_quality, int p_roughness_layers, RD::DataFormat p_texture_format, float p_border_size) {
	//recreate radiance and all data

	int mipmaps = p_mipmaps;
	uint32_t w = p_size, h = p_size;

	bool use_raster_effect = RendererRD::CopyEffects::get_singleton()->get_raster_effects().has_flag(RendererRD::CopyEffects::RASTER_EFFECT_OCTMAP);
	uv_border_size = p_border_size;

	if (p_use_array) {
		int num_layers = p_low_quality ? Sky::REAL_TIME_ROUGHNESS_LAYERS : p_roughness_layers;
		for (int i = 0; i < num_layers; i++) {
			ReflectionData::Layer layer;
			uint32_t mmw = w;
			uint32_t mmh = h;
			layer.mipmaps.resize(mipmaps);
			for (int j = 0; j < mipmaps; j++) {
				ReflectionData::Layer::Mipmap &mm = layer.mipmaps[j];
				mm.size.width = mmw;
				mm.size.height = mmh;

				mm.view = RD::get_singleton()->texture_create_shared_from_slice(RD::TextureView(), p_base_cube, p_base_layer + i, j);

				Vector<RID> fbtex;
				fbtex.append(mm.view);
				mm.framebuffer = RD::get_singleton()->framebuffer_create(fbtex);

				mmw = MAX(1u, mmw >> 1);
				mmh = MAX(1u, mmh >> 1);
			}

			layers.push_back(layer);
		}
	} else {
		mipmaps = p_low_quality ? Sky::REAL_TIME_ROUGHNESS_LAYERS : mipmaps;

		ReflectionData::Layer layer;
		uint32_t mmw = w;
		uint32_t mmh = h;
		layer.mipmaps.resize(mipmaps);
		for (int j = 0; j < mipmaps; j++) {
			ReflectionData::Layer::Mipmap &mm = layer.mipmaps[j];
			mm.size.width = mmw;
			mm.size.height = mmh;
			mm.view = RD::get_singleton()->texture_create_shared_from_slice(RD::TextureView(), p_base_cube, p_base_layer, j);

			Vector<RID> fbtex;
			fbtex.push_back(mm.view);
			mm.framebuffer = RD::get_singleton()->framebuffer_create(fbtex);

			mmw = MAX(1u, mmw >> 1);
			mmh = MAX(1u, mmh >> 1);
		}

		layers.push_back(layer);
	}

	radiance_base_octmap = RD::get_singleton()->texture_create_shared_from_slice(RD::TextureView(), p_base_cube, p_base_layer, 0);
	RD::get_singleton()->set_resource_name(radiance_base_octmap, "Radiance Base Octmap");

	RD::TextureFormat tf;
	tf.format = p_texture_format;
	tf.width = p_low_quality ? 160 : p_size >> 1; // Always 160x160 when using REALTIME.
	tf.height = p_low_quality ? 160 : p_size >> 1;
	tf.mipmaps = p_low_quality ? 5 : mipmaps - 1;
	tf.usage_bits = RD::TEXTURE_USAGE_SAMPLING_BIT | RD::TEXTURE_USAGE_COLOR_ATTACHMENT_BIT;
	if (!use_raster_effect) {
		tf.usage_bits |= RD::TEXTURE_USAGE_STORAGE_BIT;
	}

	downsampled_radiance_octmap = RD::get_singleton()->texture_create(tf, RD::TextureView());
	RD::get_singleton()->set_resource_name(downsampled_radiance_octmap, "Downsampled Radiance Octmap");
	{
		uint32_t mmw = tf.width;
		uint32_t mmh = tf.height;
		downsampled_layer.mipmaps.resize(tf.mipmaps);
		for (uint32_t j = 0; j < downsampled_layer.mipmaps.size(); j++) {
			ReflectionData::DownsampleLayer::Mipmap &mm = downsampled_layer.mipmaps[j];
			mm.size.width = mmw;
			mm.size.height = mmh;
			mm.view = RD::get_singleton()->texture_create_shared_from_slice(RD::TextureView(), downsampled_radiance_octmap, 0, j);
			RD::get_singleton()->set_resource_name(mm.view, "Downsampled Radiance Octmap Mip " + itos(j) + " ");
			if (use_raster_effect) {
				// We need a framebuffer for the octmap.
				Vector<RID> fbtex;
				fbtex.push_back(mm.view);
				mm.framebuffer = RD::get_singleton()->framebuffer_create(fbtex);
			}

			mmw = MAX(1u, mmw >> 1);
			mmh = MAX(1u, mmh >> 1);
		}
	}
}

void SkyRD::ReflectionData::create_reflection_fast_filter(bool p_use_arrays) {
	RendererRD::CopyEffects *copy_effects = RendererRD::CopyEffects::get_singleton();
	ERR_FAIL_NULL_MSG(copy_effects, "Effects haven't been initialized");
	bool use_raster_effect = copy_effects->get_raster_effects().has_flag(RendererRD::CopyEffects::RASTER_EFFECT_OCTMAP);

	if (use_raster_effect) {
		RD::get_singleton()->draw_command_begin_label("Downsample Radiance Map");
		copy_effects->octmap_downsample_raster(radiance_base_octmap, downsampled_layer.mipmaps[0].framebuffer, downsampled_layer.mipmaps[0].size, uv_border_size);

		for (uint32_t i = 1; i < downsampled_layer.mipmaps.size(); i++) {
			copy_effects->octmap_downsample_raster(downsampled_layer.mipmaps[i - 1].view, downsampled_layer.mipmaps[i].framebuffer, downsampled_layer.mipmaps[i].size, uv_border_size);
		}
		RD::get_singleton()->draw_command_end_label(); // Downsample Radiance

		if (p_use_arrays) {
			RD::get_singleton()->draw_command_begin_label("Filter Radiance Map into Array Heads");
			for (uint32_t i = 0; i < layers.size(); i++) {
				copy_effects->octmap_filter_raster(downsampled_radiance_octmap, layers[i].mipmaps[0].framebuffer, i, uv_border_size);
			}
		} else {
			RD::get_singleton()->draw_command_begin_label("Filter Radiance Map into Mipmaps Directly");
			for (uint32_t j = 0; j < layers[0].mipmaps.size(); j++) {
				copy_effects->octmap_filter_raster(downsampled_radiance_octmap, layers[0].mipmaps[j].framebuffer, j, uv_border_size);
			}
		}
		RD::get_singleton()->draw_command_end_label(); // Filter radiance
	} else {
		RD::get_singleton()->draw_command_begin_label("Downsample Radiance Map");
		copy_effects->octmap_downsample(radiance_base_octmap, downsampled_layer.mipmaps[0].view, downsampled_layer.mipmaps[0].size, uv_border_size);

		for (uint32_t i = 1; i < downsampled_layer.mipmaps.size(); i++) {
			copy_effects->octmap_downsample(downsampled_layer.mipmaps[i - 1].view, downsampled_layer.mipmaps[i].view, downsampled_layer.mipmaps[i].size, uv_border_size);
		}
		RD::get_singleton()->draw_command_end_label(); // Downsample Radiance
		Vector<RID> views;
		if (p_use_arrays) {
			for (uint32_t i = 1; i < layers.size(); i++) {
				views.push_back(layers[i].mipmaps[0].view);
			}
		} else {
			for (uint32_t i = 1; i < layers[0].mipmaps.size(); i++) {
				views.push_back(layers[0].mipmaps[i].view);
			}
		}
		RD::get_singleton()->draw_command_begin_label("Fast Filter Radiance");
		copy_effects->octmap_filter(downsampled_radiance_octmap, views, p_use_arrays, uv_border_size);
		RD::get_singleton()->draw_command_end_label(); // Filter radiance
	}
}

void SkyRD::ReflectionData::create_reflection_importance_sample(bool p_use_arrays, int p_base_layer, uint32_t p_sky_ggx_samples_quality) {
	RendererRD::CopyEffects *copy_effects = RendererRD::CopyEffects::get_singleton();
	ERR_FAIL_NULL_MSG(copy_effects, "Effects haven't been initialized");
	bool use_raster_effect = copy_effects->get_raster_effects().has_flag(RendererRD::CopyEffects::RASTER_EFFECT_OCTMAP);

	if (use_raster_effect) {
		if (p_base_layer == 1) {
			RD::get_singleton()->draw_command_begin_label("Downsample Radiance Map");
			copy_effects->octmap_downsample_raster(radiance_base_octmap, downsampled_layer.mipmaps[0].framebuffer, downsampled_layer.mipmaps[0].size, uv_border_size);

			for (uint32_t i = 1; i < downsampled_layer.mipmaps.size(); i++) {
				copy_effects->octmap_downsample_raster(downsampled_layer.mipmaps[i - 1].view, downsampled_layer.mipmaps[i].framebuffer, downsampled_layer.mipmaps[i].size, uv_border_size);
			}
			RD::get_singleton()->draw_command_end_label(); // Downsample Radiance
		}

		RD::get_singleton()->draw_command_begin_label("High Quality Filter Radiance");
		if (p_use_arrays) {
			copy_effects->octmap_roughness_raster(
					downsampled_radiance_octmap,
					layers[p_base_layer].mipmaps[0].framebuffer,
					p_sky_ggx_samples_quality,
					float(p_base_layer) / (layers.size() - 1.0),
					downsampled_layer.mipmaps[0].size.x,
					layers[p_base_layer].mipmaps[0].size.x,
					uv_border_size);
		} else {
			copy_effects->octmap_roughness_raster(
					downsampled_radiance_octmap,
					layers[0].mipmaps[p_base_layer].framebuffer,
					p_sky_ggx_samples_quality,
					float(p_base_layer) / (layers[0].mipmaps.size() - 1.0),
					downsampled_layer.mipmaps[0].size.x,
					layers[0].mipmaps[p_base_layer].size.x,
					uv_border_size);
		}
	} else {
		if (p_base_layer == 1) {
			RD::get_singleton()->draw_command_begin_label("Downsample Radiance Map");
			copy_effects->octmap_downsample(radiance_base_octmap, downsampled_layer.mipmaps[0].view, downsampled_layer.mipmaps[0].size, uv_border_size);

			for (uint32_t i = 1; i < downsampled_layer.mipmaps.size(); i++) {
				copy_effects->octmap_downsample(downsampled_layer.mipmaps[i - 1].view, downsampled_layer.mipmaps[i].view, downsampled_layer.mipmaps[i].size, uv_border_size);
			}
			RD::get_singleton()->draw_command_end_label(); // Downsample Radiance
		}

		RD::get_singleton()->draw_command_begin_label("High Quality Filter Radiance");
		if (p_use_arrays) {
			copy_effects->octmap_roughness(downsampled_radiance_octmap, layers[p_base_layer].mipmaps[0].view, p_sky_ggx_samples_quality, float(p_base_layer) / (layers.size() - 1.0), downsampled_layer.mipmaps[0].size.x, layers[p_base_layer].mipmaps[0].size.x, uv_border_size);
		} else {
			copy_effects->octmap_roughness(downsampled_radiance_octmap, layers[0].mipmaps[p_base_layer].view, p_sky_ggx_samples_quality, float(p_base_layer) / (layers[0].mipmaps.size() - 1.0), downsampled_layer.mipmaps[0].size.x, layers[0].mipmaps[p_base_layer].size.x, uv_border_size);
		}
	}
	RD::get_singleton()->draw_command_end_label(); // Filter radiance
}

void SkyRD::ReflectionData::update_reflection_mipmaps(int p_start, int p_end) {
	RendererRD::CopyEffects *copy_effects = RendererRD::CopyEffects::get_singleton();
	ERR_FAIL_NULL_MSG(copy_effects, "Effects haven't been initialized");
	bool use_raster_effect = copy_effects->get_raster_effects().has_flag(RendererRD::CopyEffects::RASTER_EFFECT_OCTMAP);

	RD::get_singleton()->draw_command_begin_label("Update Radiance Octmap Array Mipmaps");
	for (int i = p_start; i < p_end; i++) {
		for (uint32_t j = 0; j < layers[i].mipmaps.size() - 1; j++) {
			RID view = layers[i].mipmaps[j].view;
			Size2i size = layers[i].mipmaps[j + 1].size;
			if (use_raster_effect) {
				RID framebuffer = layers[i].mipmaps[j + 1].framebuffer;
				copy_effects->octmap_downsample_raster(view, framebuffer, size, uv_border_size);
			} else {
				RID texture = layers[i].mipmaps[j + 1].view;
				copy_effects->octmap_downsample(view, texture, size, uv_border_size);
			}
		}
	}
	RD::get_singleton()->draw_command_end_label();
}

////////////////////////////////////////////////////////////////////////////////
// SkyRD::Sky

void SkyRD::Sky::free_radiance() {
	octmap_half_filled = false;
	if (radiance.is_valid()) {
		RD::get_singleton()->free_rid(radiance);
		radiance = RID();
	}
	if (radiance_first_layer_slice.is_valid()) {
		if (RD::get_singleton()->texture_is_valid(radiance_first_layer_slice)) {
			RD::get_singleton()->free_rid(radiance_first_layer_slice);
		}
		radiance_first_layer_slice = RID();
	}
}

void SkyRD::Sky::free_octmap_half() {
	if (octmap_half.is_valid()) {
		RD::get_singleton()->free_rid(octmap_half); // frees its framebuffer too (dependency)
		octmap_half = RID();
	}
	octmap_half_fb = RID();
	octmap_half_size = Size2i();
	octmap_half_filled = false;
	octmap_half_storage = false;
}

void SkyRD::Sky::free_octmap_quarter() {
	if (octmap_quarter.is_valid()) {
		RD::get_singleton()->free_rid(octmap_quarter); // frees its framebuffer too (dependency)
		octmap_quarter = RID();
	}
	octmap_quarter_fb = RID();
	octmap_quarter_size = Size2i();
}

void SkyRD::Sky::free_panorama() {
	for (int i = 0; i < 2; i++) {
		if (panorama_color[i].is_valid()) {
			RD::get_singleton()->free_rid(panorama_color[i]);
			panorama_color[i] = RID();
		}
		if (panorama_depth[i].is_valid()) {
			RD::get_singleton()->free_rid(panorama_depth[i]);
			panorama_depth[i] = RID();
		}
	}
	panorama_size = Size2i();
	panorama_read = -1;
	panorama_build = 0;
	panorama_column = 0;
	panorama_finished = false;
	panorama_material = nullptr;
}

void SkyRD::Sky::free() {
	free_radiance();
	free_octmap_half();
	free_octmap_quarter();
	free_panorama();
	reflection.clear_reflection_data();

	if (uniform_buffer.is_valid()) {
		RD::get_singleton()->free_rid(uniform_buffer);
		uniform_buffer = RID();
	}

	if (material.is_valid()) {
		material = RID();
	}
}

RID SkyRD::Sky::get_textures(SkyTextureSetVersion p_version, RID p_default_shader_rd, Ref<RenderSceneBuffersRD> p_render_buffers, bool p_radiance) {
	RendererRD::TextureStorage *texture_storage = RendererRD::TextureStorage::get_singleton();

	thread_local LocalVector<RD::Uniform> uniforms;
	uniforms.clear();

	{
		RD::Uniform u;
		u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
		u.binding = 0;
		if (radiance.is_valid() && p_version <= SKY_TEXTURE_SET_QUARTER_RES && p_radiance) {
			u.append_id(radiance_first_layer_slice.is_valid() ? radiance_first_layer_slice : radiance);
		} else {
			u.append_id(texture_storage->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_BLACK));
		}
		uniforms.push_back(u);
	}
	{
		RD::Uniform u;
		u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
		u.binding = 1; // half res
		if (p_version == SKY_TEXTURE_SET_PANORAMA) {
			u.append_id(texture_storage->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_BLACK));
		} else if (p_version >= SKY_TEXTURE_SET_OCTMAP) {
			if (octmap_half.is_valid() && p_version != SKY_TEXTURE_SET_OCTMAP_HALF_RES) {
				u.append_id(octmap_half); // time-sliced or without alpha in the map: the half-resolution pass in its own texture
			} else if (reflection.layers.size() && reflection.layers[0].mipmaps.size() >= 2 && reflection.layers[0].mipmaps[1].view.is_valid() && p_version != SKY_TEXTURE_SET_OCTMAP_HALF_RES) {
				u.append_id(reflection.layers[0].mipmaps[1].view);
			} else {
				u.append_id(texture_storage->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_BLACK));
			}
		} else {
			StringName half_name = RB_HALF_TEXTURE;
			if (p_render_buffers->has_texture(RB_SCOPE_SKY, RB_REPROJECT_RESOLVE_0) && p_render_buffers->has_custom_data(RB_REPROJECT_STATE)) {
				const Ref<SkyReprojectState> state = p_render_buffers->get_custom_data(RB_REPROJECT_STATE);
				half_name = state->resampled ? RB_REPROJECT_OUT : (state->resolved ? RB_REPROJECT_RESOLVE_1 : RB_REPROJECT_RESOLVE_0);
			}
			RID half_texture = p_render_buffers->has_texture(RB_SCOPE_SKY, half_name) ? p_render_buffers->get_texture(RB_SCOPE_SKY, half_name) : RID();
			if (half_texture.is_valid() && p_version != SKY_TEXTURE_SET_HALF_RES) {
				u.append_id(half_texture);
			} else {
				u.append_id(texture_storage->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_WHITE));
			}
		}
		uniforms.push_back(u);
	}
	{
		RD::Uniform u;
		u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
		u.binding = 2; // quarter res
		if (p_version == SKY_TEXTURE_SET_PANORAMA) {
			u.append_id(texture_storage->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_BLACK));
		} else if (p_version >= SKY_TEXTURE_SET_OCTMAP) {
			if (octmap_quarter.is_valid() && p_version != SKY_TEXTURE_SET_OCTMAP_QUARTER_RES) {
				u.append_id(octmap_quarter); // the same for the quarter resolution pass
			} else if (reflection.layers.size() && reflection.layers[0].mipmaps.size() >= 3 && reflection.layers[0].mipmaps[2].view.is_valid() && p_version != SKY_TEXTURE_SET_OCTMAP_QUARTER_RES) {
				u.append_id(reflection.layers[0].mipmaps[2].view);
			} else {
				u.append_id(texture_storage->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_BLACK));
			}
		} else {
			RID quarter_texture = p_render_buffers->has_texture(RB_SCOPE_SKY, RB_QUARTER_TEXTURE) ? p_render_buffers->get_texture(RB_SCOPE_SKY, RB_QUARTER_TEXTURE) : RID();
			if (quarter_texture.is_valid() && p_version != SKY_TEXTURE_SET_QUARTER_RES) {
				u.append_id(quarter_texture);
			} else {
				u.append_id(texture_storage->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_WHITE));
			}
		}
		uniforms.push_back(u);
	}
	{
		// The far panorama the passes read (rendering/environment/sky/far_panorama); black in its own pass and when
		// there is none (the scene data's far_panorama_origin.w then says so).
		const bool read = panorama_read >= 0 && p_version != SKY_TEXTURE_SET_PANORAMA && panorama_color[panorama_read].is_valid();
		RD::Uniform u;
		u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
		u.binding = 3;
		u.append_id(read ? panorama_color[panorama_read] : texture_storage->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_BLACK));
		uniforms.push_back(u);
		RD::Uniform d;
		d.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
		d.binding = 4;
		d.append_id(read ? panorama_depth[panorama_read] : texture_storage->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_BLACK));
		uniforms.push_back(d);
	}
	{
		// The hidden mask last frame left (update_hidden_mask()), read by the reprojected half resolution pass.
		RID mask;
		if ((p_version == SKY_TEXTURE_SET_HALF_RES || p_version == SKY_TEXTURE_SET_QUARTER_RES) && p_render_buffers->has_custom_data(RB_REPROJECT_STATE)) {
			const Ref<SkyReprojectState> state = p_render_buffers->get_custom_data(RB_REPROJECT_STATE);
			const StringName name = state->mask_index ? RB_HIDDEN_MASK_1 : RB_HIDDEN_MASK_0;
			if (p_render_buffers->has_texture(RB_SCOPE_SKY, name)) {
				mask = p_render_buffers->get_texture(RB_SCOPE_SKY, name);
			}
		}
		RD::Uniform u;
		u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
		u.binding = 5;
		u.append_id(mask.is_valid() ? mask : texture_storage->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_BLACK));
		uniforms.push_back(u);
	}

	return UniformSetCacheRD::get_singleton()->get_cache_vec(p_default_shader_rd, SKY_SET_TEXTURES, uniforms);
}

bool SkyRD::Sky::set_radiance_size(int p_radiance_size) {
	ERR_FAIL_COND_V(p_radiance_size < 32 || p_radiance_size > 2048, false);
	if (radiance_size == p_radiance_size) {
		return false;
	}
	radiance_size = p_radiance_size;

	if (mode == RSE::SKY_MODE_REALTIME && radiance_size != REAL_TIME_SIZE) {
		WARN_PRINT(vformat("Realtime Skies can only use a radiance size of %d. Radiance size will be set to %d internally.", REAL_TIME_SIZE, REAL_TIME_SIZE));
		radiance_size = REAL_TIME_SIZE;
	}

	free_radiance();
	reflection.clear_reflection_data();

	return true;
}

int SkyRD::Sky::get_radiance_size() const {
	return radiance_size;
}

bool SkyRD::Sky::set_mode(RSE::SkyMode p_mode) {
	if (mode == p_mode) {
		return false;
	}

	mode = p_mode;

	if (mode == RSE::SKY_MODE_REALTIME && radiance_size != REAL_TIME_SIZE) {
		WARN_PRINT(vformat("Realtime Skies can only use a radiance size of %d. Radiance size will be set to %d internally.", REAL_TIME_SIZE, REAL_TIME_SIZE));
		set_radiance_size(REAL_TIME_SIZE);
	}

	free_radiance();
	reflection.clear_reflection_data();

	return true;
}

bool SkyRD::Sky::set_material(RID p_material) {
	if (material == p_material) {
		return false;
	}

	material = p_material;
	return true;
}

RID SkyRD::Sky::_panorama_texture(int p_roughness_layers, const Size2i &p_size) {
	RendererRD::CopyEffects *copy_effects = RendererRD::CopyEffects::get_singleton();

	RD::TextureFormat tf;
	tf.format = RD::DATA_FORMAT_R16G16B16A16_SFLOAT; // As copy.glsl declares it: writes to any other format are undefined.
	tf.width = p_size.width;
	tf.height = p_size.height;
	tf.usage_bits = RD::TEXTURE_USAGE_STORAGE_BIT | RD::TEXTURE_USAGE_CAN_COPY_FROM_BIT;

	RID rad_tex = RD::get_singleton()->texture_create(tf, RD::TextureView());
	copy_effects->copy_octmap_to_panorama(radiance, rad_tex, p_size, p_roughness_layers, reflection.layers.size() > 1, Size2(uv_border_size, 1.0f - uv_border_size * 2.0));
	return rad_tex;
}

Ref<Image> SkyRD::Sky::_panorama_image(const Vector<uint8_t> &p_data, const Size2i &p_size, float p_energy) {
	if (p_data.size() != p_size.width * p_size.height * int(4 * sizeof(uint16_t))) {
		return Ref<Image>();
	}
	Ref<Image> img = Image::create_from_data(p_size.width, p_size.height, false, Image::FORMAT_RGBAH, p_data);
	img->convert(Image::FORMAT_RGBAF); // The energy can take a bright sun past the half float range.
	for (int i = 0; i < p_size.width; i++) {
		for (int j = 0; j < p_size.height; j++) {
			Color c = img->get_pixel(i, j);
			c.r *= p_energy;
			c.g *= p_energy;
			c.b *= p_energy;
			img->set_pixel(i, j, c);
		}
	}
	return img;
}

Ref<Image> SkyRD::Sky::bake_panorama(float p_energy, int p_roughness_layers, const Size2i &p_size) {
	if (radiance.is_valid()) {
		RID rad_tex = _panorama_texture(p_roughness_layers, p_size);
		Vector<uint8_t> data = RD::get_singleton()->texture_get_data(rad_tex, 0);
		RD::get_singleton()->free_rid(rad_tex);
		return _panorama_image(data, p_size, p_energy);
	}

	return Ref<Image>();
}

void SkyRD::Sky::_panorama_ready(const Vector<uint8_t> &p_data, RID p_texture, Size2i p_size, float p_energy, const Callable &p_callback) {
	RD::get_singleton()->free_rid(p_texture);
	MessageQueue::get_main_singleton()->push_callable(p_callback, _panorama_image(p_data, p_size, p_energy));
}

void SkyRD::Sky::bake_panorama_async(float p_energy, int p_roughness_layers, const Size2i &p_size, const Callable &p_callback) {
	if (radiance.is_null()) {
		MessageQueue::get_main_singleton()->push_callable(p_callback, Ref<Image>());
		return;
	}
	RID rad_tex = _panorama_texture(p_roughness_layers, p_size);
	RD::get_singleton()->texture_get_data_async(rad_tex, 0, callable_mp_static(&SkyRD::Sky::_panorama_ready).bind(rad_tex, p_size, p_energy, p_callback));
}

////////////////////////////////////////////////////////////////////////////////
// SkyRD

RendererRD::MaterialStorage::ShaderData *SkyRD::_create_sky_shader_func() {
	SkyShaderData *shader_data = memnew(SkyShaderData);
	return shader_data;
}

RendererRD::MaterialStorage::ShaderData *SkyRD::_create_sky_shader_funcs() {
	// !BAS! Why isn't _create_sky_shader_func not just static too?
	return static_cast<RendererSceneRenderRD *>(RendererSceneRenderRD::singleton)->sky._create_sky_shader_func();
}

RendererRD::MaterialStorage::MaterialData *SkyRD::_create_sky_material_func(SkyShaderData *p_shader) {
	SkyMaterialData *material_data = memnew(SkyMaterialData);
	material_data->shader_data = p_shader;
	//update will happen later anyway so do nothing.
	return material_data;
}

RendererRD::MaterialStorage::MaterialData *SkyRD::_create_sky_material_funcs(RendererRD::MaterialStorage::ShaderData *p_shader) {
	// !BAS! same here, we could just make _create_sky_material_func static?
	return static_cast<RendererSceneRenderRD *>(RendererSceneRenderRD::singleton)->sky._create_sky_material_func(static_cast<SkyShaderData *>(p_shader));
}

SkyRD::SkyRD() {
	roughness_layers = GLOBAL_GET("rendering/reflections/sky_reflections/roughness_layers");
	sky_ggx_samples_quality = GLOBAL_GET("rendering/reflections/sky_reflections/ggx_samples");
	sky_use_octmap_array = GLOBAL_GET("rendering/reflections/sky_reflections/texture_array_reflections");
	realtime_time_slices = CLAMP(int(GLOBAL_GET("rendering/reflections/sky_reflections/realtime_time_slices")), 1, 16);
	realtime_filter_per_cycle = GLOBAL_GET("rendering/reflections/sky_reflections/realtime_filter_per_cycle");
}

void SkyRD::init() {
	RendererRD::TextureStorage *texture_storage = RendererRD::TextureStorage::get_singleton();
	RendererRD::MaterialStorage *material_storage = RendererRD::MaterialStorage::get_singleton();

	{
		// Start with the directional lights for the sky
		sky_scene_state.max_directional_lights = 4;
		uint32_t directional_light_buffer_size = sky_scene_state.max_directional_lights * sizeof(SkyDirectionalLightData);
		sky_scene_state.directional_lights = memnew_arr(SkyDirectionalLightData, sky_scene_state.max_directional_lights);
		sky_scene_state.last_frame_directional_lights = memnew_arr(SkyDirectionalLightData, sky_scene_state.max_directional_lights);
		sky_scene_state.last_frame_directional_light_count = sky_scene_state.max_directional_lights + 1;
		for (uint32_t r = 0; r < 2; r++) {
			sky_scene_state.ring_directional_light_buffer[r] = RD::get_singleton()->uniform_buffer_create(directional_light_buffer_size);
		}

		String defines = "\n#define MAX_DIRECTIONAL_LIGHT_DATA_STRUCTS " + itos(sky_scene_state.max_directional_lights) + "\n";
		defines += "\n#define SAMPLERS_BINDING_FIRST_INDEX " + itos(SAMPLERS_BINDING_FIRST_INDEX) + "\n";

		// Initialize sky
		Vector<String> sky_modes;
		sky_modes.push_back(""); // Full size
		sky_modes.push_back("\n#define USE_HALF_RES_PASS\n"); // Half Res
		sky_modes.push_back("\n#define USE_QUARTER_RES_PASS\n"); // Quarter res
		sky_modes.push_back("\n#define USE_CUBEMAP_PASS\n"); // Cubemap
		sky_modes.push_back("\n#define USE_CUBEMAP_PASS\n#define USE_HALF_RES_PASS\n"); // Half Res Cubemap
		sky_modes.push_back("\n#define USE_CUBEMAP_PASS\n#define USE_QUARTER_RES_PASS\n"); // Quarter res Cubemap

		sky_modes.push_back("\n#define USE_MULTIVIEW\n"); // Full size multiview
		sky_modes.push_back("\n#define USE_HALF_RES_PASS\n#define USE_MULTIVIEW\n"); // Half Res multiview
		sky_modes.push_back("\n#define USE_QUARTER_RES_PASS\n#define USE_MULTIVIEW\n"); // Quarter res multiview

		// The Mobile renderer's quarter resolution pass as a table of directions, for the sky shaders that read
		// QUARTER_RES_TABLE. The same on every GPU: the define is in the shaders' keys, and an export bakes them for another.
		String raster_defines = defines;
		{
			const String env = OS::get_singleton()->get_environment("BERLENGA_SKY_TABLE");
			const bool wanted = env.is_empty() ? bool(GLOBAL_GET("rendering/environment/sky/mobile/quarter_res_table")) : env.to_int() != 0;
			if (wanted && OS::get_singleton()->get_environment("RD_SKY_ASYNC").is_empty() && OS::get_singleton()->get_current_rendering_method() == "mobile") {
				quarter_table_size = Size2i(Vector2i(GLOBAL_GET("rendering/environment/sky/mobile/quarter_res_table_size"))).clampi(32, 2048);
				raster_defines += vformat("\n#define SKY_QUARTER_RES_TABLE vec2(%d.0, %d.0)\n", quarter_table_size.x, quarter_table_size.y);
			}
		}
		sky_shader.shader.initialize(sky_modes, raster_defines);
		sky_shader.layer_shader.initialize(sky_modes, raster_defines);
		for (SkyVersion v : { SKY_VERSION_BACKGROUND, SKY_VERSION_OCTMAP, SKY_VERSION_BACKGROUND_MULTIVIEW, SKY_VERSION_HALF_RES_MULTIVIEW, SKY_VERSION_QUARTER_RES_MULTIVIEW }) {
			sky_shader.layer_shader.set_variant_enabled(v, false);
		}

		{
			// The compute variants of the quarter and half resolution passes (async-sky.md): need derivatives in
			// compute and a fifth uniform set. Off with rendering/environment/sky/async_compute or RD_SKY_ASYNC=0.
			RD *rd = RD::get_singleton();
			bool enabled = GLOBAL_GET("rendering/environment/sky/async_compute");
			const String env = OS::get_singleton()->get_environment("RD_SKY_ASYNC");
			if (!env.is_empty()) {
				enabled = env == "compute" || env.to_int() != 0;
			}
			if (enabled && rd->has_feature(RD::SUPPORTS_COMPUTE_SHADER_DERIVATIVES) && rd->limit_get(RD::LIMIT_MAX_BOUND_UNIFORM_SETS) > SKY_COMPUTE_SET_OUTPUT && sky_compute.shader.setup_from_sky(sky_shader.shader)) {
				Vector<String> compute_modes;
				compute_modes.push_back("\n#define USE_HALF_RES_PASS\n"); // SKY_COMPUTE_VERSION_HALF_RES
				compute_modes.push_back("\n#define USE_QUARTER_RES_PASS\n"); // SKY_COMPUTE_VERSION_QUARTER_RES
				compute_modes.push_back("\n#define USE_CUBEMAP_PASS\n#define USE_HALF_RES_PASS\n"); // SKY_COMPUTE_VERSION_OCTMAP_HALF_RES
				compute_modes.push_back("\n#define USE_PANORAMA_PASS\n#define USE_HALF_RES_PASS\n"); // SKY_COMPUTE_VERSION_PANORAMA
				sky_compute.shader.set_needs_compute_derivatives(true);
				sky_compute.shader.initialize(compute_modes, defines);
				sky_compute.supported = true;
				sky_compute.main_queue = env == "compute";
				const String env_segments = OS::get_singleton()->get_environment("RD_SKY_SEGMENTS");
				sky_compute.segments_env = env_segments.is_empty() ? 0 : CLAMP(env_segments.to_int(), 1, 8);
				// RD_SKY_GROUP=8x8|8x4|4x4: the compute passes' workgroup for the whole run, over the per-frame
				// rendering/environment/sky/compute_group (an A/B switch, issue 435).
				const String env_group = OS::get_singleton()->get_environment("RD_SKY_GROUP");
				sky_compute.group_env = env_group == "8x8" ? 0 : (env_group == "8x4" ? 1 : (env_group == "4x4" ? 2 : -1));
				sky_compute.segment_share = GLOBAL_GET("rendering/environment/sky/march_segments_share");
				const String env_share = OS::get_singleton()->get_environment("RD_SKY_SEGMENT_SHARE");
				if (!env_share.is_empty()) {
					sky_compute.segment_share = env_share.to_int() != 0;
				}
			}
			print_verbose(vformat("Sky: compute variants of the lower resolution passes %s.", sky_compute.supported ? "on" : "off"));
		}

		{
			Vector<String> reproject_modes;
			reproject_modes.push_back("");
			sky_reproject.shader.initialize(reproject_modes);
			sky_reproject.version = sky_reproject.shader.version_create();
			sky_reproject.shader_rd = sky_reproject.shader.version_get_shader(sky_reproject.version, 0);
			if (sky_reproject.shader_rd.is_valid()) {
				sky_reproject.pipeline = RD::get_singleton()->compute_pipeline_create(sky_reproject.shader_rd);
			}
			Vector<String> mask_modes;
			mask_modes.push_back("");
			sky_hidden_mask.shader.initialize(mask_modes);
			sky_hidden_mask.version = sky_hidden_mask.shader.version_create();
			sky_hidden_mask.shader_rd = sky_hidden_mask.shader.version_get_shader(sky_hidden_mask.version, 0);
			if (sky_hidden_mask.shader_rd.is_valid()) {
				sky_hidden_mask.pipeline = RD::get_singleton()->compute_pipeline_create(sky_hidden_mask.shader_rd);
			}
		}

		if (!RendererCompositorRD::get_singleton()->is_xr_enabled()) {
			sky_shader.shader.set_variant_enabled(SKY_VERSION_BACKGROUND_MULTIVIEW, false);
			sky_shader.shader.set_variant_enabled(SKY_VERSION_HALF_RES_MULTIVIEW, false);
			sky_shader.shader.set_variant_enabled(SKY_VERSION_QUARTER_RES_MULTIVIEW, false);
		}
	}

	// register our shader funds
	material_storage->shader_set_data_request_function(RendererRD::MaterialStorage::SHADER_TYPE_SKY, _create_sky_shader_funcs);
	material_storage->material_set_data_request_function(RendererRD::MaterialStorage::SHADER_TYPE_SKY, _create_sky_material_funcs);

	{
		ShaderCompiler::DefaultIdentifierActions actions;

		actions.renames["COLOR"] = "color";
		actions.renames["ALPHA"] = "alpha";
		actions.renames["REPROJECTION_DEPTH"] = "reprojection_depth";
		actions.renames["EYEDIR"] = "cube_normal";
		actions.renames["POSITION"] = "params.position";
		actions.renames["SKY_COORDS"] = "panorama_coords";
		actions.renames["SCREEN_UV"] = "uv";
		actions.renames["FRAGCOORD"] = "gl_FragCoord";
		actions.renames["TIME"] = "params.time";
		actions.loop_attributes = true; // SHADER_LOOP_DONT_UNROLL: sky.glsl
		actions.renames["PI"] = String::num(Math::PI);
		actions.renames["TAU"] = String::num(Math::TAU);
		actions.renames["E"] = String::num(Math::E);
		actions.renames["HALF_RES_COLOR"] = "half_res_color";
		actions.renames["QUARTER_RES_COLOR"] = "quarter_res_color";
		actions.renames["RADIANCE"] = "radiance";
		actions.renames["FOG"] = "custom_fog";
		actions.renames["LIGHT0_ENABLED"] = "directional_lights.data[0].enabled";
		actions.renames["LIGHT0_DIRECTION"] = "directional_lights.data[0].direction_energy.xyz";
		actions.renames["LIGHT0_ENERGY"] = "directional_lights.data[0].direction_energy.w";
		actions.renames["LIGHT0_COLOR"] = "directional_lights.data[0].color_size.xyz";
		actions.renames["LIGHT0_SIZE"] = "directional_lights.data[0].color_size.w";
		actions.renames["LIGHT1_ENABLED"] = "directional_lights.data[1].enabled";
		actions.renames["LIGHT1_DIRECTION"] = "directional_lights.data[1].direction_energy.xyz";
		actions.renames["LIGHT1_ENERGY"] = "directional_lights.data[1].direction_energy.w";
		actions.renames["LIGHT1_COLOR"] = "directional_lights.data[1].color_size.xyz";
		actions.renames["LIGHT1_SIZE"] = "directional_lights.data[1].color_size.w";
		actions.renames["LIGHT2_ENABLED"] = "directional_lights.data[2].enabled";
		actions.renames["LIGHT2_DIRECTION"] = "directional_lights.data[2].direction_energy.xyz";
		actions.renames["LIGHT2_ENERGY"] = "directional_lights.data[2].direction_energy.w";
		actions.renames["LIGHT2_COLOR"] = "directional_lights.data[2].color_size.xyz";
		actions.renames["LIGHT2_SIZE"] = "directional_lights.data[2].color_size.w";
		actions.renames["LIGHT3_ENABLED"] = "directional_lights.data[3].enabled";
		actions.renames["LIGHT3_DIRECTION"] = "directional_lights.data[3].direction_energy.xyz";
		actions.renames["LIGHT3_ENERGY"] = "directional_lights.data[3].direction_energy.w";
		actions.renames["LIGHT3_COLOR"] = "directional_lights.data[3].color_size.xyz";
		actions.renames["LIGHT3_SIZE"] = "directional_lights.data[3].color_size.w";
		actions.renames["AT_CUBEMAP_PASS"] = "AT_CUBEMAP_PASS";
		actions.renames["AT_HALF_RES_PASS"] = "AT_HALF_RES_PASS";
		actions.renames["REPROJECTION_FRAME"] = "sky_scene_data.frame_number";
		actions.renames["REPROJECTION_BLOCK"] = "sky_scene_data.reprojection_block";
		actions.renames["REPROJECTION_BLOCK_HEIGHT"] = "sky_scene_data.reprojection_block_height";
		actions.renames["REPROJECTION_PERIOD"] = "sky_scene_data.reprojection_period";
		// The segmented march (async-sky.md): 0 and 1 in raster passes, the invocation's segment in a compute pass.
		actions.renames["REPROJECTION_SEGMENT"] = "sky_segment_index";
		actions.renames["REPROJECTION_SEGMENTS"] = "uint(SKY_SEGMENT_COUNT)";
		actions.renames["segment_front_transmittance"] = "sky_segment_front_transmittance";
		actions.renames["AT_QUARTER_RES_PASS"] = "AT_QUARTER_RES_PASS";
		// The far panorama (rendering/environment/sky/far_panorama, sky.glsl).
		actions.renames["AT_PANORAMA_PASS"] = "AT_PANORAMA_PASS";
		actions.renames["PANORAMA_ORIGIN"] = "sky_scene_data.far_panorama_origin";
		actions.renames["far_panorama"] = "sky_far_panorama";
		actions.renames["far_panorama_depth"] = "sky_far_panorama_depth";
		// The quarter resolution pass as a table (rendering/environment/sky/mobile/quarter_res_table, sky.glsl).
		actions.renames["QUARTER_RES_TABLE"] = "QUARTER_RES_TABLE_SIZE";
		actions.renames["quarter_res_table"] = "sky_quarter_res_table";
		actions.usage_defines["QUARTER_RES_TABLE"] = "\n#define USES_QUARTER_RES_TABLE\n";
		actions.custom_samplers["RADIANCE"] = "SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP";
		actions.usage_defines["HALF_RES_COLOR"] = "\n#define USES_HALF_RES_COLOR\n";
		actions.usage_defines["QUARTER_RES_COLOR"] = "\n#define USES_QUARTER_RES_COLOR\n";
		actions.render_mode_defines["disable_fog"] = "#define DISABLE_FOG\n";
		actions.render_mode_defines["use_debanding"] = "#define USE_DEBANDING\n";

		actions.base_texture_binding_index = 1;
		actions.texture_layout_set = 1;
		actions.base_uniform_string = "material.";
		actions.base_varying_index = 10;

		actions.default_filter = ShaderLanguage::FILTER_LINEAR_MIPMAP;
		actions.default_repeat = ShaderLanguage::REPEAT_ENABLE;
		actions.global_buffer_array_variable = "global_shader_uniforms.data";

		sky_shader.compiler.initialize(actions);
	}

	{
		// default material and shader for sky shader
		sky_shader.default_shader = material_storage->shader_allocate();
		material_storage->shader_initialize(sky_shader.default_shader);

		material_storage->shader_set_code(sky_shader.default_shader, R"(
// Default sky shader.

shader_type sky;

void sky() {
	COLOR = vec3(0.0);
}
)");

		sky_shader.default_material = material_storage->material_allocate();
		material_storage->material_initialize(sky_shader.default_material);

		material_storage->material_set_shader(sky_shader.default_material, sky_shader.default_shader);

		SkyMaterialData *md = static_cast<SkyMaterialData *>(material_storage->material_get_data(sky_shader.default_material, RendererRD::MaterialStorage::SHADER_TYPE_SKY));
		sky_shader.default_shader_rd = sky_shader.shader.version_get_shader(md->shader_data->version, SKY_VERSION_BACKGROUND);

		for (uint32_t r = 0; r < 2; r++) {
			sky_scene_state.ring_uniform_buffer[r] = RD::get_singleton()->uniform_buffer_create(sizeof(SkySceneState::UBO));

			Vector<RD::Uniform> uniforms;

			{
				RD::Uniform u;
				u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
				u.binding = 0;
				u.append_id(RendererSceneRenderRD::get_singleton()->volumetric_fog_noise_get_texture());
				uniforms.push_back(u);
			}

			{
				RD::Uniform u;
				u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
				u.binding = 1;
				u.append_id(RendererRD::MaterialStorage::get_singleton()->global_shader_uniforms_get_storage_buffer());
				uniforms.push_back(u);
			}

			{
				RD::Uniform u;
				u.binding = 2;
				u.uniform_type = RD::UNIFORM_TYPE_UNIFORM_BUFFER;
				u.append_id(sky_scene_state.ring_uniform_buffer[r]);
				uniforms.push_back(u);
			}

			{
				RD::Uniform u;
				u.binding = 3;
				u.uniform_type = RD::UNIFORM_TYPE_UNIFORM_BUFFER;
				u.append_id(sky_scene_state.ring_directional_light_buffer[r]);
				uniforms.push_back(u);
			}

			material_storage->samplers_rd_get_default().append_uniforms(uniforms, SAMPLERS_BINDING_FIRST_INDEX);

			sky_scene_state.ring_uniform_set[r] = RD::get_singleton()->uniform_set_create(uniforms, sky_shader.default_shader_rd, SKY_SET_UNIFORMS);
			sky_scene_state.ring_uniforms[r].clear();
			for (const RD::Uniform &u : uniforms) {
				sky_scene_state.ring_uniforms[r].push_back(u);
			}

			// The same with a scene buffer of its own, for the reprojected screen passes.
			sky_scene_state.ring_screen_uniform_buffer[r] = RD::get_singleton()->uniform_buffer_create(sizeof(SkySceneState::UBO));
			uniforms.write[2].clear_ids();
			uniforms.write[2].append_id(sky_scene_state.ring_screen_uniform_buffer[r]);
			sky_scene_state.ring_screen_uniform_set[r] = RD::get_singleton()->uniform_set_create(uniforms, sky_shader.default_shader_rd, SKY_SET_UNIFORMS);
			sky_scene_state.ring_screen_uniforms[r].clear();
			for (const RD::Uniform &u : uniforms) {
				sky_scene_state.ring_screen_uniforms[r].push_back(u);
			}
		}
		sky_scene_state.uniform_buffer = sky_scene_state.ring_uniform_buffer[0];
		sky_scene_state.directional_light_buffer = sky_scene_state.ring_directional_light_buffer[0];
		sky_scene_state.uniform_set = sky_scene_state.ring_uniform_set[0];
		sky_scene_state.uniforms = sky_scene_state.ring_uniforms[0];
	}

	{
		Vector<RD::Uniform> uniforms;
		{
			RD::Uniform u;
			u.binding = 0;
			u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
			RID vfog = texture_storage->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_3D_WHITE);
			u.append_id(vfog);
			uniforms.push_back(u);
		}

		sky_scene_state.default_fog_uniform_set = RD::get_singleton()->uniform_set_create(uniforms, sky_shader.default_shader_rd, SKY_SET_FOG);
	}

	{
		// Need defaults for using fog with clear color
		sky_scene_state.fog_shader = material_storage->shader_allocate();
		material_storage->shader_initialize(sky_scene_state.fog_shader);

		material_storage->shader_set_code(sky_scene_state.fog_shader, R"(
// Default clear color sky shader.

shader_type sky;

uniform vec4 clear_color;

void sky() {
	COLOR = clear_color.rgb;
}
)");
		sky_scene_state.fog_material = material_storage->material_allocate();
		material_storage->material_initialize(sky_scene_state.fog_material);

		material_storage->material_set_shader(sky_scene_state.fog_material, sky_scene_state.fog_shader);

		Vector<RD::Uniform> uniforms;
		{
			RD::Uniform u;
			u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
			u.binding = 0;
			u.append_id(texture_storage->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_BLACK));
			uniforms.push_back(u);
		}
		{
			RD::Uniform u;
			u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
			u.binding = 1;
			u.append_id(texture_storage->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_WHITE));
			uniforms.push_back(u);
		}
		{
			RD::Uniform u;
			u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
			u.binding = 2;
			u.append_id(texture_storage->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_WHITE));
			uniforms.push_back(u);
		}
		for (int binding = 3; binding <= 5; binding++) { // no far panorama, no hidden mask
			RD::Uniform u;
			u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
			u.binding = binding;
			u.append_id(texture_storage->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_BLACK));
			uniforms.push_back(u);
		}

		sky_scene_state.fog_only_texture_uniform_set = RD::get_singleton()->uniform_set_create(uniforms, sky_shader.default_shader_rd, SKY_SET_TEXTURES);
	}
}

void SkyRD::set_texture_format(RD::DataFormat p_texture_format) {
	texture_format = p_texture_format;
}

SkyRD::~SkyRD() {
	// cleanup anything created in init...
	RendererRD::MaterialStorage *material_storage = RendererRD::MaterialStorage::get_singleton();

	SkyMaterialData *md = static_cast<SkyMaterialData *>(material_storage->material_get_data(sky_shader.default_material, RendererRD::MaterialStorage::SHADER_TYPE_SKY));
	sky_shader.shader.version_free(md->shader_data->version);
	if (sky_reproject.version.is_valid()) {
		// The pipeline goes with its shader.
		sky_reproject.shader.version_free(sky_reproject.version);
	}
	if (sky_hidden_mask.version.is_valid()) {
		sky_hidden_mask.shader.version_free(sky_hidden_mask.version);
	}
	for (uint32_t r = 0; r < 2; r++) {
		if (RD::get_singleton()->uniform_set_is_valid(sky_scene_state.ring_uniform_set[r])) {
			RD::get_singleton()->free_rid(sky_scene_state.ring_uniform_set[r]);
		}
		if (RD::get_singleton()->uniform_set_is_valid(sky_scene_state.ring_screen_uniform_set[r])) {
			RD::get_singleton()->free_rid(sky_scene_state.ring_screen_uniform_set[r]);
		}
		RD::get_singleton()->free_rid(sky_scene_state.ring_screen_uniform_buffer[r]);
		RD::get_singleton()->free_rid(sky_scene_state.ring_directional_light_buffer[r]);
		RD::get_singleton()->free_rid(sky_scene_state.ring_uniform_buffer[r]);
	}
	sky_scene_state.uniform_set = RID();
	memdelete_arr(sky_scene_state.directional_lights);
	memdelete_arr(sky_scene_state.last_frame_directional_lights);
	material_storage->shader_free(sky_shader.default_shader);
	material_storage->material_free(sky_shader.default_material);
	material_storage->shader_free(sky_scene_state.fog_shader);
	material_storage->material_free(sky_scene_state.fog_material);

	if (RD::get_singleton()->uniform_set_is_valid(sky_scene_state.uniform_set)) {
		RD::get_singleton()->free_rid(sky_scene_state.uniform_set);
	}

	if (RD::get_singleton()->uniform_set_is_valid(sky_scene_state.default_fog_uniform_set)) {
		RD::get_singleton()->free_rid(sky_scene_state.default_fog_uniform_set);
	}

	if (RD::get_singleton()->uniform_set_is_valid(sky_scene_state.fog_only_texture_uniform_set)) {
		RD::get_singleton()->free_rid(sky_scene_state.fog_only_texture_uniform_set);
	}
}

void SkyRD::setup_sky(const RenderDataRD *p_render_data, const Size2i p_screen_size) {
	RendererRD::LightStorage *light_storage = RendererRD::LightStorage::get_singleton();
	RendererRD::MaterialStorage *material_storage = RendererRD::MaterialStorage::get_singleton();
	ERR_FAIL_COND(p_render_data->environment.is_null());

	ERR_FAIL_COND(p_render_data->render_buffers.is_null());

	// The other pair of the ring: the previous setup's passes may still read theirs.
	sky_scene_state.ring_index ^= 1;
	sky_scene_state.uniform_buffer = sky_scene_state.ring_uniform_buffer[sky_scene_state.ring_index];
	sky_scene_state.directional_light_buffer = sky_scene_state.ring_directional_light_buffer[sky_scene_state.ring_index];
	sky_scene_state.uniform_set = sky_scene_state.ring_uniform_set[sky_scene_state.ring_index];
	sky_scene_state.uniforms = sky_scene_state.ring_uniforms[sky_scene_state.ring_index];

	// make sure we support our view count
	ERR_FAIL_COND(p_render_data->scene_data->view_count == 0);
	ERR_FAIL_COND(p_render_data->scene_data->view_count > RendererSceneRender::MAX_RENDER_VIEWS);

	SkyMaterialData *material = nullptr;
	Sky *sky = get_sky(RendererSceneRenderRD::get_singleton()->environment_get_sky(p_render_data->environment));

	RID sky_material;

	SkyShaderData *shader_data = nullptr;

	if (sky) {
		sky_material = sky_get_material(RendererSceneRenderRD::get_singleton()->environment_get_sky(p_render_data->environment));

		if (sky_material.is_valid()) {
			material = static_cast<SkyMaterialData *>(material_storage->material_get_data(sky_material, RendererRD::MaterialStorage::SHADER_TYPE_SKY));
			if (!material || !material->shader_data->valid) {
				material = nullptr;
			}
		}
	}

	if (!material) {
		sky_material = sky_shader.default_material;
		material = static_cast<SkyMaterialData *>(material_storage->material_get_data(sky_material, RendererRD::MaterialStorage::SHADER_TYPE_SKY));
	}

	ERR_FAIL_NULL(material);

	shader_data = material->shader_data;

	ERR_FAIL_NULL(shader_data);

	material->set_as_used();

	if (sky) {
		// Save our screen size; our buffers will already have been cleared.
		sky->screen_size.x = p_screen_size.x < 4 ? 4 : p_screen_size.x;
		sky->screen_size.y = p_screen_size.y < 4 ? 4 : p_screen_size.y;

		RSE::SkyMode sky_mode = sky->mode;

		if (sky_mode == RSE::SKY_MODE_AUTOMATIC) {
			bool sun_scatter_enabled = RendererSceneRenderRD::get_singleton()->environment_get_fog_enabled(p_render_data->environment) && RendererSceneRenderRD::get_singleton()->environment_get_fog_sun_scatter(p_render_data->environment) > 0.001;

			if ((shader_data->uses_time || shader_data->uses_position) && sky->radiance_size == Sky::REAL_TIME_SIZE) {
				sky_mode = RSE::SKY_MODE_REALTIME;
			} else if (shader_data->uses_light || sun_scatter_enabled || shader_data->ubo_size > 0) {
				sky_mode = RSE::SKY_MODE_INCREMENTAL;
			} else {
				sky_mode = RSE::SKY_MODE_QUALITY;
			}

			if (sky_mode != sky->internal_mode) {
				sky->internal_mode = sky_mode;

				sky->free_radiance();
				sky->reflection.clear_reflection_data();
			}
		} else {
			sky->internal_mode = sky_mode;
		}

		// Trigger updating radiance buffers.
		if (sky->radiance.is_null()) {
			invalidate_sky(sky);
			update_dirty_skys();
		}

		if (shader_data->uses_time && p_render_data->scene_data->time - sky->prev_time > 0.00001) {
			sky->prev_time = p_render_data->scene_data->time;
			sky->reflection.dirty = true;
			RenderingServerDefault::redraw_request();
		}

		if (material != sky->prev_material) {
			sky->prev_material = material;
			sky->reflection.dirty = true;
		}

		if (material->uniform_set_updated) {
			material->uniform_set_updated = false;
			sky->reflection.dirty = true;
		}

		if (!p_render_data->scene_data->cam_transform.origin.is_equal_approx(sky->prev_position) && shader_data->uses_position) {
			sky->prev_position = p_render_data->scene_data->cam_transform.origin;
			sky->reflection.dirty = true;
		}
	}

	bool sun_scatter_enabled = RendererSceneRenderRD::get_singleton()->environment_get_fog_enabled(p_render_data->environment) && RendererSceneRenderRD::get_singleton()->environment_get_fog_sun_scatter(p_render_data->environment) > 0.001;
	sky_scene_state.ubo.directional_light_count = 0;
	if (shader_data->uses_light || sun_scatter_enabled) {
		const PagedArray<RID> &lights = *p_render_data->lights;
		// Run through the list of lights in the scene and pick out the Directional Lights.
		// This can't be done in RenderSceneRenderRD::_setup lights because that needs to be called
		// after the depth prepass, but this runs before the depth prepass.
		for (int i = 0; i < (int)lights.size(); i++) {
			if (!light_storage->owns_light_instance(lights[i])) {
				continue;
			}
			RID base = light_storage->light_instance_get_base_light(lights[i]);

			ERR_CONTINUE(base.is_null());

			RSE::LightType type = light_storage->light_get_type(base);
			if (type == RSE::LIGHT_DIRECTIONAL && light_storage->light_directional_get_sky_mode(base) != RSE::LIGHT_DIRECTIONAL_SKY_MODE_LIGHT_ONLY) {
				SkyDirectionalLightData &sky_light_data = sky_scene_state.directional_lights[sky_scene_state.ubo.directional_light_count];
				Transform3D light_transform = light_storage->light_instance_get_base_transform(lights[i]);
				Vector3 world_direction = light_transform.basis.xform(Vector3(0, 0, 1)).normalized();

				sky_light_data.direction[0] = world_direction.x;
				sky_light_data.direction[1] = world_direction.y;
				sky_light_data.direction[2] = world_direction.z;

				float sign = light_storage->light_is_negative(base) ? -1 : 1;
				sky_light_data.energy = sign * light_storage->light_get_param(base, RSE::LIGHT_PARAM_ENERGY);

				if (RendererSceneRenderRD::get_singleton()->is_using_physical_light_units()) {
					sky_light_data.energy *= light_storage->light_get_param(base, RSE::LIGHT_PARAM_INTENSITY);
				}

				if (p_render_data->camera_attributes.is_valid()) {
					sky_light_data.energy *= RSG::camera_attributes->camera_attributes_get_exposure_normalization_factor(p_render_data->camera_attributes);
				}

				Color linear_col = light_storage->light_get_color(base).srgb_to_linear();
				sky_light_data.color[0] = linear_col.r;
				sky_light_data.color[1] = linear_col.g;
				sky_light_data.color[2] = linear_col.b;

				sky_light_data.enabled = true;

				float angular_diameter = light_storage->light_get_param(base, RSE::LIGHT_PARAM_SIZE);
				sky_light_data.size = Math::deg_to_rad(angular_diameter);
				sky_scene_state.ubo.directional_light_count++;
				if (sky_scene_state.ubo.directional_light_count >= sky_scene_state.max_directional_lights) {
					break;
				}
			}
		}
		// Check whether the directional_light_buffer changes.
		bool light_data_dirty = false;

		// Light buffer is dirty if we have fewer or more lights.
		// If we have fewer lights, make sure that old lights are disabled.
		if (sky_scene_state.ubo.directional_light_count != sky_scene_state.last_frame_directional_light_count) {
			light_data_dirty = true;
			for (uint32_t i = sky_scene_state.ubo.directional_light_count; i < sky_scene_state.max_directional_lights; i++) {
				sky_scene_state.directional_lights[i] = {};
				sky_scene_state.directional_lights[i].enabled = false;
				sky_scene_state.last_frame_directional_lights[i] = {};
				sky_scene_state.last_frame_directional_lights[i].enabled = false;
			}
		}

		if (!light_data_dirty) {
			for (uint32_t i = 0; i < sky_scene_state.ubo.directional_light_count; i++) {
				if (sky_scene_state.directional_lights[i].direction[0] != sky_scene_state.last_frame_directional_lights[i].direction[0] ||
						sky_scene_state.directional_lights[i].direction[1] != sky_scene_state.last_frame_directional_lights[i].direction[1] ||
						sky_scene_state.directional_lights[i].direction[2] != sky_scene_state.last_frame_directional_lights[i].direction[2] ||
						sky_scene_state.directional_lights[i].energy != sky_scene_state.last_frame_directional_lights[i].energy ||
						sky_scene_state.directional_lights[i].color[0] != sky_scene_state.last_frame_directional_lights[i].color[0] ||
						sky_scene_state.directional_lights[i].color[1] != sky_scene_state.last_frame_directional_lights[i].color[1] ||
						sky_scene_state.directional_lights[i].color[2] != sky_scene_state.last_frame_directional_lights[i].color[2] ||
						sky_scene_state.directional_lights[i].enabled != sky_scene_state.last_frame_directional_lights[i].enabled ||
						sky_scene_state.directional_lights[i].size != sky_scene_state.last_frame_directional_lights[i].size) {
					light_data_dirty = true;
					break;
				}
			}
		}

		// Each setup writes its own buffer of the ring: a few hundred bytes. Written only when the lights changed (and
		// once more for the other buffer), one buffer of the two could keep another viewport's lights (the boot splash's
		// world draws none): once that viewport was gone, every other frame's sky drew no clouds.
		RD::get_singleton()->buffer_update(sky_scene_state.directional_light_buffer, 0, sizeof(SkyDirectionalLightData) * sky_scene_state.max_directional_lights, sky_scene_state.directional_lights);
		if (light_data_dirty) {
			SkyDirectionalLightData *temp = sky_scene_state.last_frame_directional_lights;
			sky_scene_state.last_frame_directional_lights = sky_scene_state.directional_lights;
			sky_scene_state.directional_lights = temp;
			sky_scene_state.last_frame_directional_light_count = sky_scene_state.ubo.directional_light_count;
			if (sky) {
				sky->reflection.dirty = true;
			}
		}
	}

	// Setup fog variables.
	sky_scene_state.ubo.volumetric_fog_enabled = false;
	sky_scene_state.fog_uniform_set = RID();
	sky_scene_state.fog_texture = RendererRD::TextureStorage::get_singleton()->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_3D_WHITE);
	Ref<RendererRD::Fog::VolumetricFog> fog = RendererRD::Fog::get_active(p_render_data->render_buffers.ptr(), p_render_data->environment);
	if (fog.is_valid()) {
		sky_scene_state.ubo.volumetric_fog_enabled = true;

		float fog_end = fog->length;
		if (fog_end > 0.0) {
			sky_scene_state.ubo.volumetric_fog_inv_length = 1.0 / fog_end;
		} else {
			sky_scene_state.ubo.volumetric_fog_inv_length = 1.0;
		}

		float fog_detail_spread = fog->spread; // Reverse lookup.
		if (fog_detail_spread > 0.0) {
			sky_scene_state.ubo.volumetric_fog_detail_spread = 1.0 / fog_detail_spread;
		} else {
			sky_scene_state.ubo.volumetric_fog_detail_spread = 1.0;
		}

		sky_scene_state.fog_uniform_set = fog->sky_uniform_set;
		if (fog->fog_map.is_valid()) {
			sky_scene_state.fog_texture = fog->fog_map;
		}
	}

	sky_scene_state.view_count = p_render_data->scene_data->view_count;
	sky_scene_state.cam_transform = p_render_data->scene_data->cam_transform;

	Projection correction;
	correction.set_depth_correction(p_render_data->scene_data->flip_y, true);
	correction.add_jitter_offset(p_render_data->scene_data->taa_jitter);
	sky_scene_state.taa_jitter = p_render_data->scene_data->taa_jitter;

	Projection projection = p_render_data->scene_data->cam_projection;

	float custom_fov = RendererSceneRenderRD::get_singleton()->environment_get_sky_custom_fov(p_render_data->environment);

	if (custom_fov && sky_scene_state.view_count == 1) {
		// With custom fov we don't support stereo...
		float near_plane = projection.get_z_near();
		float far_plane = projection.get_z_far();
		float aspect = projection.get_aspect();

		projection.set_perspective(custom_fov, aspect, near_plane, far_plane);
	}

	sky_scene_state.cam_projection = correction * projection;

	// Our info in our UBO is only used if we're rendering stereo.
	for (uint32_t i = 0; i < p_render_data->scene_data->view_count; i++) {
		Projection view_inv_projection = (correction * p_render_data->scene_data->view_projection[i]).inverse();
		if (p_render_data->scene_data->view_count > 1) {
			// Reprojection is used when we need to have things in combined space.
			RendererRD::MaterialStorage::store_camera(sky_scene_state.cam_projection * view_inv_projection, sky_scene_state.ubo.combined_reprojection[i]);
		} else {
			// This is unused so just reset to identity.
			Projection ident;
			RendererRD::MaterialStorage::store_camera(ident, sky_scene_state.ubo.combined_reprojection[i]);
		}

		RendererRD::MaterialStorage::store_camera(view_inv_projection, sky_scene_state.ubo.view_inv_projections[i]);
		sky_scene_state.ubo.view_eye_offsets[i][0] = p_render_data->scene_data->view_eye_offset[i].x;
		sky_scene_state.ubo.view_eye_offsets[i][1] = p_render_data->scene_data->view_eye_offset[i].y;
		sky_scene_state.ubo.view_eye_offsets[i][2] = p_render_data->scene_data->view_eye_offset[i].z;
		sky_scene_state.ubo.view_eye_offsets[i][3] = 0.0;
	}

	sky_scene_state.ubo.z_far = p_render_data->scene_data->view_projection[0].get_z_far(); // Should be the same for all projection.
	sky_scene_state.ubo.fog_enabled = RendererSceneRenderRD::get_singleton()->environment_get_fog_enabled(p_render_data->environment);
	sky_scene_state.ubo.fog_density = RendererSceneRenderRD::get_singleton()->environment_get_fog_density(p_render_data->environment);
	sky_scene_state.ubo.fog_aerial_perspective = RendererSceneRenderRD::get_singleton()->environment_get_fog_aerial_perspective(p_render_data->environment);
	Color fog_color = RendererSceneRenderRD::get_singleton()->environment_get_fog_light_color(p_render_data->environment).srgb_to_linear();
	float fog_energy = RendererSceneRenderRD::get_singleton()->environment_get_fog_light_energy(p_render_data->environment);
	sky_scene_state.ubo.fog_light_color[0] = fog_color.r * fog_energy;
	sky_scene_state.ubo.fog_light_color[1] = fog_color.g * fog_energy;
	sky_scene_state.ubo.fog_light_color[2] = fog_color.b * fog_energy;
	sky_scene_state.ubo.fog_sun_scatter = RendererSceneRenderRD::get_singleton()->environment_get_fog_sun_scatter(p_render_data->environment);

	sky_scene_state.ubo.fog_sky_affect = RendererSceneRenderRD::get_singleton()->environment_get_fog_sky_affect(p_render_data->environment);
	sky_scene_state.ubo.volumetric_fog_sky_affect = RendererSceneRenderRD::get_singleton()->environment_get_volumetric_fog_sky_affect(p_render_data->environment);
	sky_scene_state.ubo.fog_use_legacy_blending = RendererSceneRenderRD::get_singleton()->fog_use_legacy_blending_get();
	sky_scene_state.ubo.volumetric_fog_sampling = RendererSceneRenderRD::get_singleton()->volumetric_fog_sampling_get();
	sky_scene_state.ubo.frame_number = p_render_data->scene_data->frame_number;
	const int reprojection_mode = _reprojection_mode();
	sky_scene_state.ubo.reprojection_block = reprojection_mode == 1 ? 8 : 4;
	sky_scene_state.ubo.reprojection_block_height = sky_scene_state.ubo.reprojection_block; // _reproject_half_res halves it for a pair of rays
	sky_scene_state.ubo.reprojection_period = reprojection_mode == 1 ? 64 : (reprojection_mode == 2 ? 256 : 16);
	sky_scene_state.ubo.reproject_tile = 0; // set by _reproject_half_res for its own pass
	sky_scene_state.ubo.reproject_uv[0] = 1.0f; // the same
	sky_scene_state.ubo.reproject_uv[1] = 1.0f;
	sky_scene_state.ubo.reproject_uv[2] = 0.0f;
	sky_scene_state.ubo.reproject_uv[3] = 0.0f;

	_far_panorama_setup(sky, shader_data, material, p_render_data->scene_data->cam_transform.origin);

	RD::get_singleton()->buffer_update(sky_scene_state.uniform_buffer, 0, sizeof(SkySceneState::UBO), &sky_scene_state.ubo);
}

void SkyRD::update_radiance_buffers(Ref<RenderSceneBuffersRD> p_render_buffers, RID p_env, const Vector3 &p_global_pos, double p_time, float p_luminance_multiplier, float p_brightness_multiplier) {
	ERR_FAIL_COND(p_render_buffers.is_null());
	RendererRD::MaterialStorage *material_storage = RendererRD::MaterialStorage::get_singleton();
	ERR_FAIL_COND(p_env.is_null());

	Sky *sky = get_sky(RendererSceneRenderRD::get_singleton()->environment_get_sky(p_env));
	ERR_FAIL_NULL(sky);

	RID sky_material = sky_get_material(RendererSceneRenderRD::get_singleton()->environment_get_sky(p_env));

	SkyMaterialData *material = nullptr;

	if (sky_material.is_valid()) {
		material = static_cast<SkyMaterialData *>(material_storage->material_get_data(sky_material, RendererRD::MaterialStorage::SHADER_TYPE_SKY));
		if (!material || !material->shader_data->valid) {
			material = nullptr;
		}
	}

	if (!material) {
		sky_material = sky_shader.default_material;
		material = static_cast<SkyMaterialData *>(material_storage->material_get_data(sky_material, RendererRD::MaterialStorage::SHADER_TYPE_SKY));
	}

	ERR_FAIL_NULL(material);

	SkyShaderData *shader_data = material->shader_data;

	ERR_FAIL_NULL(shader_data);

	_far_panorama_draw(sky, shader_data, material, p_time, p_luminance_multiplier, p_brightness_multiplier);

	RSE::SkyMode sky_mode = sky->internal_mode;
	bool update_single_frame = sky_mode == RSE::SKY_MODE_REALTIME || sky_mode == RSE::SKY_MODE_QUALITY;

	if (sky->processing_layer == 0 && sky_mode == RSE::SKY_MODE_INCREMENTAL) {
		// On the first frame after creating sky, rebuild in single frame
		update_single_frame = true;
		sky_mode = RSE::SKY_MODE_QUALITY;
	}

	int max_processing_layer = sky_use_octmap_array ? sky->reflection.layers.size() : sky->reflection.layers[0].mipmaps.size();

	// The map is drawn pre-exposed (the brightness multiplier holds the camera's exposure), so its texels hold the sky
	// at the exposure it was baked with. When the exposure moves a long way (an eye adapting to the night, x1e5 and
	// more), the old map's values are what half floats hold at the old exposure: a night sky baked before the
	// camera's multiplier was set is zero there, and IBL_exposure_normalization cannot scale zero back up (the ground
	// went black under a lit overcast, raster and the path tracer's secondary rays both). Bake again past a stop.
	{
		const float bg_energy = RendererSceneRenderRD::get_singleton()->environment_get_bg_energy_multiplier(p_env);
		const float exposure_now = p_luminance_multiplier * (bg_energy > 0.0f ? p_brightness_multiplier / bg_energy : 1.0f);
		if (sky->baked_exposure > 0.0f && exposure_now > 0.0f && (exposure_now > 2.0f * sky->baked_exposure || exposure_now < 0.5f * sky->baked_exposure)) {
			sky->reflection.dirty = true;
		}
	}

	// Drawn while its lower resolution passes were still compiling: again now that they are there.
	if (sky->octmap_layers_missing && (!shader_data->uses_quarter_res || shader_data->is_layer_settled(SKY_VERSION_OCTMAP_QUARTER_RES, material->specialized_mask)) && (!shader_data->uses_half_res || shader_data->is_layer_settled(SKY_VERSION_OCTMAP_HALF_RES, material->specialized_mask))) {
		sky->octmap_layers_missing = false;
		sky->reflection.dirty = true;
	}

	// Update radiance octmap
	if (sky->reflection.dirty && (sky->processing_layer >= max_processing_layer || update_single_frame)) {
		// Time-sliced real-time maps (below): the full-resolution pass and the filtering only when the last band of a
		// cycle has been drawn (rendering/reflections/sky_reflections/realtime_filter_per_cycle). In between, the
		// half-resolution map is a mix of bands drawn on different frames anyway, so composing and filtering it every
		// frame bought nothing but cost: on the CPU renderer the two were a third of the radiance update.
		bool compose_radiance = true;
		Projection cm;
		cm.set_perspective(90, 1, 0.01, 10.0);
		Projection correction;
		correction.set_depth_correction(false);
		cm = correction * cm;

		// Note, we ignore environment_get_sky_orientation here as this is applied when we do our lookup in our scene shader.

		if (shader_data->uses_quarter_res && roughness_layers >= 3) {
			RENDER_TIMESTAMP("Sky Octmap Quarter Res");
			RD::get_singleton()->draw_command_begin_label("Render Sky to Quarter-Resolution Cubemap");
			// A time-sliced map (below), or one without alpha, draws its quarter resolution pass into a texture of its own.
			const Size2i quarter_size = sky->reflection.layers[0].mipmaps[2].size;
			const Size2i half_size_q = sky->reflection.layers[0].mipmaps.size() >= 2 ? sky->reflection.layers[0].mipmaps[1].size : Size2i();
			const bool quarter_sliced = realtime_time_slices > 1 && sky_mode == RSE::SKY_MODE_REALTIME && shader_data->uses_half_res && roughness_layers >= 2 &&
					half_size_q.x > 0 && half_size_q.y >= realtime_time_slices && quarter_size.x > 0 && quarter_size.y > 0;
			const bool quarter_own = quarter_sliced || texture_format != LAYER_FORMAT; // The map's own levels can't hold its alpha.
			if (!quarter_own) {
				sky->free_octmap_quarter();
			} else if (sky->octmap_quarter_size != quarter_size || sky->octmap_quarter.is_null()) {
				sky->free_octmap_quarter();
				RD::TextureFormat tf;
				tf.format = LAYER_FORMAT;
				tf.width = quarter_size.x;
				tf.height = quarter_size.y;
				tf.usage_bits = RD::TEXTURE_USAGE_COLOR_ATTACHMENT_BIT | RD::TEXTURE_USAGE_SAMPLING_BIT;
				sky->octmap_quarter = RD::get_singleton()->texture_create(tf, RD::TextureView());
				RD::get_singleton()->set_resource_name(sky->octmap_quarter, "Sky Octmap Quarter-Resolution");
				Vector<RID> fb_textures;
				fb_textures.push_back(sky->octmap_quarter);
				sky->octmap_quarter_fb = RD::get_singleton()->framebuffer_create(fb_textures);
				sky->octmap_quarter_size = quarter_size;
			}
			const RID quarter_fb = quarter_own ? sky->octmap_quarter_fb : sky->reflection.layers[0].mipmaps[2].framebuffer;

			RID texture_uniform_set = sky->get_textures(SKY_TEXTURE_SET_OCTMAP_QUARTER_RES, sky_shader.default_shader_rd, p_render_buffers);

			_render_layer(shader_data, material, SKY_VERSION_OCTMAP_QUARTER_RES, quarter_fb, RD::DRAW_IGNORE_COLOR_ALL, Vector<Color>(), Rect2i(), quarter_size, p_time, texture_uniform_set, cm, Basis(), p_global_pos, p_luminance_multiplier, p_brightness_multiplier, sky->uv_border_size);
			sky->octmap_layers_missing = sky->octmap_layers_missing || !shader_data->is_layer_settled(SKY_VERSION_OCTMAP_QUARTER_RES, material->specialized_mask);

			RD::get_singleton()->draw_command_end_label();
		} else if (shader_data->uses_quarter_res && roughness_layers < 3) {
			ERR_PRINT_ED("Cannot use quarter res buffer in sky shader when roughness layers is less than 3. Please increase rendering/reflections/sky_reflections/roughness_layers.");
		}

		if (shader_data->uses_half_res && roughness_layers >= 2) {
			RENDER_TIMESTAMP("Sky Octmap Half Res");
			RD::get_singleton()->draw_command_begin_label("Render Sky to Half-Resolution Cubemap");
			RID texture_uniform_set = sky->get_textures(SKY_TEXTURE_SET_OCTMAP_HALF_RES, sky_shader.default_shader_rd, p_render_buffers);

			// Time slicing (as real-time sky captures are spread over frames, e.g. Unreal's sky light real-time capture):
			// in real-time mode the half-resolution pass, where an expensive sky (volumetric clouds) does its work, is
			// drawn into its own texture kept between frames, one band of rows each frame; the full-resolution pass and
			// the filtering still run every frame. The whole map is drawn again at once when what it sees jumps: the
			// sky's material, the exposure baked into it, the camera's position or the sun.
			const Size2i half_size = sky->reflection.layers[0].mipmaps[1].size;
			const bool sliced = realtime_time_slices > 1 && sky_mode == RSE::SKY_MODE_REALTIME && half_size.x > 0 && half_size.y >= realtime_time_slices;
			// The band of a time-sliced map can be the compute variant, on the async compute queue (async-sky.md): no
			// pass reads the band in the frames between the cycle's compositions, so it runs beside the whole frame.
			if (sliced) {
				_sync_compute_group(shader_data);
			}
			const SkyResMode band_mode = sliced ? _octmap_band_mode(shader_data) : SKY_RES_RASTER;
			const bool band_compute = band_mode != SKY_RES_RASTER;
			// Without slices the pass goes into the map's own second level, if that can hold its alpha.
			const bool half_own = sliced || texture_format != LAYER_FORMAT;
			if (!half_own) {
				sky->free_octmap_half();
			} else if (sky->octmap_half_size != half_size || sky->octmap_half.is_null() || sky->octmap_half_storage != band_compute) {
				sky->free_octmap_half();
				RD::TextureFormat tf;
				tf.format = LAYER_FORMAT;
				tf.width = half_size.x;
				tf.height = half_size.y;
				tf.usage_bits = (band_compute ? RD::TEXTURE_USAGE_STORAGE_BIT : RD::TEXTURE_USAGE_COLOR_ATTACHMENT_BIT) | RD::TEXTURE_USAGE_SAMPLING_BIT;
				sky->octmap_half = RD::get_singleton()->texture_create(tf, RD::TextureView());
				RD::get_singleton()->set_resource_name(sky->octmap_half, "Sky Octmap Half-Resolution");
				if (!band_compute) {
					Vector<RID> fb_textures;
					fb_textures.push_back(sky->octmap_half);
					sky->octmap_half_fb = RD::get_singleton()->framebuffer_create(fb_textures);
				}
				sky->octmap_half_size = half_size;
				sky->octmap_half_storage = band_compute;
			}
			if (sliced) {
				const float multiplier = p_luminance_multiplier * p_brightness_multiplier;
				Vector3 sun;
				if (sky_scene_state.ubo.directional_light_count > 0) {
					sun = Vector3(sky_scene_state.directional_lights[0].direction[0], sky_scene_state.directional_lights[0].direction[1], sky_scene_state.directional_lights[0].direction[2]);
				}
				const bool whole = !sky->octmap_half_filled || sky->octmap_full_material != material ||
						Math::abs(multiplier - sky->octmap_full_multiplier) > 0.02f * MAX(Math::abs(sky->octmap_full_multiplier), 1e-12f) ||
						p_global_pos.distance_to(sky->octmap_full_position) > 50.0f ||
						sun.dot(sky->octmap_full_sun) < 0.99996f * sun.length() * sky->octmap_full_sun.length() || (sun.is_zero_approx() != sky->octmap_full_sun.is_zero_approx());
				Rect2i band(Point2i(), half_size);
				bool band_drawn = true;
				const uint32_t frame_number = sky_scene_state.ubo.frame_number;
				const bool band_follows = frame_number - sky->octmap_last_frame <= 1; // 0: another view of the same frame
				sky->octmap_last_frame = frame_number;
				if (whole) {
					sky->octmap_half_filled = true;
					sky->octmap_full_material = material;
					sky->octmap_full_multiplier = multiplier;
					sky->octmap_full_position = p_global_pos;
					sky->octmap_full_sun = sun;
					sky->octmap_slice = 0;
				} else {
					// rendering/environment/sky/alternate_frames: two bands every even frame, none in the odd ones, which
					// draw the screen's clouds (_reproject_half_res()). A sky not drawn last frame does not wait for its turn.
					const bool alternate = _alternate_frames_enabled();
					band_drawn = !alternate || (frame_number & 1) == 0 || !band_follows;
					const int k = sky->octmap_slice % realtime_time_slices;
					const int k_end = band_drawn ? MIN(k + (alternate ? 2 : 1), realtime_time_slices) : k;
					const int y0 = half_size.y * k / realtime_time_slices;
					const int y1 = half_size.y * k_end / realtime_time_slices;
					band = Rect2i(0, y0, half_size.x, y1 - y0);
					sky->octmap_slice = k_end % realtime_time_slices;
					compose_radiance = band_drawn && (!realtime_filter_per_cycle || sky->octmap_slice == 0);
				}
				if (!band_drawn) {
					// Not this frame's turn.
				} else if (band_compute) {
					const bool band_async = band_mode == SKY_RES_COMPUTE_ASYNC;
					if (band_async) {
						RD::get_singleton()->set_async_compute_scope(true);
					}
					RID compute_texture_set = sky->get_textures(SKY_TEXTURE_SET_OCTMAP_HALF_RES, shader_data->compute_shaders[SKY_COMPUTE_VERSION_OCTMAP_HALF_RES], p_render_buffers);
					_compute_sky(shader_data, material, SKY_COMPUTE_VERSION_OCTMAP_HALF_RES, compute_texture_set, sky->octmap_half, RID(), half_size, p_time, cm, Basis(), p_global_pos, p_luminance_multiplier, p_brightness_multiplier, band, sky->uv_border_size);
					if (band_async) {
						RD::get_singleton()->set_async_compute_scope(false);
					}
				} else {
					if (!_render_layer(shader_data, material, SKY_VERSION_OCTMAP_HALF_RES, sky->octmap_half_fb, RD::DRAW_IGNORE_COLOR_ALL, Vector<Color>(), band, half_size, p_time, texture_uniform_set, cm, Basis(), p_global_pos, p_luminance_multiplier, p_brightness_multiplier, sky->uv_border_size)) {
						sky->octmap_half_filled = false; // The whole map once the pipeline is there.
					}
				}
			} else {
				const RID half_fb = half_own ? sky->octmap_half_fb : sky->reflection.layers[0].mipmaps[1].framebuffer;
				_render_layer(shader_data, material, SKY_VERSION_OCTMAP_HALF_RES, half_fb, RD::DRAW_IGNORE_COLOR_ALL, Vector<Color>(), Rect2i(), half_size, p_time, texture_uniform_set, cm, Basis(), p_global_pos, p_luminance_multiplier, p_brightness_multiplier, sky->uv_border_size);
				sky->octmap_layers_missing = sky->octmap_layers_missing || !shader_data->is_layer_settled(SKY_VERSION_OCTMAP_HALF_RES, material->specialized_mask);
			}

			RD::get_singleton()->draw_command_end_label();
		} else if (shader_data->uses_half_res && roughness_layers < 2) {
			ERR_PRINT_ED("Cannot use half res buffer in sky shader when roughness layers is less than 2. Please increase rendering/reflections/sky_reflections/roughness_layers.");
		}

		if (!compose_radiance) {
			return; // the map stays dirty, so the next frame draws its next band
		}

		RD::DrawListID octmap_draw_list;
		PipelineCacheRD *pipeline = &shader_data->pipelines[SKY_VERSION_OCTMAP];

		RENDER_TIMESTAMP("Sky Octmap");
		RD::get_singleton()->draw_command_begin_label("Render Sky Octmap");

		RID texture_uniform_set = sky->get_textures(SKY_TEXTURE_SET_OCTMAP, sky_shader.default_shader_rd, p_render_buffers);

		octmap_draw_list = RD::get_singleton()->draw_list_begin(sky->reflection.layers[0].mipmaps[0].framebuffer, RD::DRAW_IGNORE_COLOR_ALL, Vector<Color>(), 1.0f, 0, Rect2(), RDD::BreadcrumbMarker::SKY_PASS);
		_render_sky(octmap_draw_list, p_time, pipeline->get_render_pipeline(RD::INVALID_ID, RD::get_singleton()->framebuffer_get_format(sky->reflection.layers[0].mipmaps[0].framebuffer), false, RD::get_singleton()->draw_list_get_current_pass()), material->uniform_set, texture_uniform_set, cm, Basis(), p_global_pos, p_luminance_multiplier, p_brightness_multiplier, sky->uv_border_size, 0.0f, texture_format == RD::DATA_FORMAT_B10G11R11_UFLOAT_PACK32);
		RD::get_singleton()->draw_list_end();

		RD::get_singleton()->draw_command_end_label();

		if (sky_mode == RSE::SKY_MODE_REALTIME) {
			RENDER_TIMESTAMP("Sky Radiance Filter");
			// On the lighting async queue (async-sky.md, "Radiance filter on async compute"): the filter reads the
			// octmap just composed and writes the map's levels, which the opaque pass and the trace read; it runs beside
			// the depth pre-pass and the shadows (raster) or the acceleration structure builds (path tracer). Kept on
			// the main queue when the sky's own screen passes read RADIANCE (they would wait for it there).
			const bool filter_async = radiance_filter_async_available() && !shader_data->uses_radiance;
			if (filter_async) {
				RD::get_singleton()->set_async_compute_scope(true, RD::ASYNC_COMPUTE_SCOPE_FOG);
			}
			sky->reflection.create_reflection_fast_filter(sky_use_octmap_array);
			if (sky_use_octmap_array) {
				sky->reflection.update_reflection_mipmaps(0, sky->reflection.layers.size());
			}
			if (filter_async) {
				RD::get_singleton()->set_async_compute_scope(false, RD::ASYNC_COMPUTE_SCOPE_FOG);
			}
		} else {
			if (update_single_frame) {
				for (int i = 1; i < max_processing_layer; i++) {
					sky->reflection.create_reflection_importance_sample(sky_use_octmap_array, i, sky_ggx_samples_quality);
				}
				if (sky_use_octmap_array) {
					sky->reflection.update_reflection_mipmaps(0, sky->reflection.layers.size());
				}
			} else {
				if (sky_use_octmap_array) {
					// Multi-Frame so just update the first array level
					sky->reflection.update_reflection_mipmaps(0, 1);
				}
			}
			sky->processing_layer = 1;
		}
		// The map was drawn with the brightness multiplier, which holds the camera's exposure (its pre-exposure, and
		// the physical units' normalization) as well as the background's energy: the exposure goes into the baked
		// value, so that IBL_exposure_normalization (current over baked) does not apply it a second time. Without
		// this, ambient and reflected sky light took the pre-exposure squared (white at night under x4e4).
		const float bg_energy = RendererSceneRenderRD::get_singleton()->environment_get_bg_energy_multiplier(p_env);
		sky->radiance_scale = 1.0f / p_luminance_multiplier;
		sky->baked_exposure = p_luminance_multiplier * (bg_energy > 0.0f ? p_brightness_multiplier / bg_energy : 1.0f);
		sky->reflection.dirty = false;

	} else {
		if (sky_mode == RSE::SKY_MODE_INCREMENTAL && sky->processing_layer < max_processing_layer) {
			sky->reflection.create_reflection_importance_sample(sky_use_octmap_array, sky->processing_layer, sky_ggx_samples_quality);

			if (sky_use_octmap_array) {
				sky->reflection.update_reflection_mipmaps(sky->processing_layer, sky->processing_layer + 1);
			}

			sky->processing_layer++;
		}
	}
}

SkyRD::SkyResMode SkyRD::_res_mode(const SkyShaderData *p_shader_data) const {
	if (!sky_compute.supported || texture_format != RD::DATA_FORMAT_R16G16B16A16_SFLOAT || sky_scene_state.view_count != 1) {
		return SKY_RES_RASTER;
	}
	if ((p_shader_data->uses_half_res && p_shader_data->compute_shaders[SKY_COMPUTE_VERSION_HALF_RES].is_null()) || (p_shader_data->uses_quarter_res && p_shader_data->compute_shaders[SKY_COMPUTE_VERSION_QUARTER_RES].is_null())) {
		return SKY_RES_RASTER;
	}
	// Raster until the worker has made the compute pipelines (the same image; the sky's textures start again once).
	if ((p_shader_data->uses_half_res && !p_shader_data->is_compute_ready(SKY_COMPUTE_VERSION_HALF_RES)) || (p_shader_data->uses_quarter_res && !p_shader_data->is_compute_ready(SKY_COMPUTE_VERSION_QUARTER_RES))) {
		return SKY_RES_RASTER;
	}
	if (sky_compute.main_queue) {
		return SKY_RES_COMPUTE;
	}
	// Compute on the main queue would only trade raster for compute: the variants are for the async queue.
	return RD::get_singleton()->has_async_compute_for_images(res_async_scope) ? SKY_RES_COMPUTE_ASYNC : SKY_RES_RASTER;
}

bool SkyRD::radiance_filter_async_available() {
	static const String env = OS::get_singleton()->get_environment("RD_SKY_FILTER_ASYNC");
	const bool enabled = env.is_empty() ? GLOBAL_GET_CACHED(bool, "rendering/environment/sky/async_radiance_filter") : env.to_int() != 0;
	RendererRD::CopyEffects *copy_effects = RendererRD::CopyEffects::get_singleton();
	return enabled && copy_effects && !copy_effects->get_raster_effects().has_flag(RendererRD::CopyEffects::RASTER_EFFECT_OCTMAP) &&
			RD::get_singleton()->has_async_compute_for_images(RD::ASYNC_COMPUTE_SCOPE_FOG);
}

bool SkyRD::screen_scope_available() {
	static const String env = OS::get_singleton()->get_environment("RD_SKY_SCREEN_ASYNC");
	const bool enabled = env.is_empty() ? GLOBAL_GET_CACHED(bool, "rendering/rendering_device/async_compute_sky_screen") : env.to_int() != 0;
	return enabled && RD::get_singleton()->has_async_compute_for_images(RD::ASYNC_COMPUTE_SCOPE_SKY_SCREEN);
}

SkyRD::SkyResMode SkyRD::_octmap_band_mode(const SkyShaderData *p_shader_data) const {
	if (!sky_compute.supported || texture_format != RD::DATA_FORMAT_R16G16B16A16_SFLOAT || p_shader_data->compute_shaders[SKY_COMPUTE_VERSION_OCTMAP_HALF_RES].is_null() || !p_shader_data->is_compute_ready(SKY_COMPUTE_VERSION_OCTMAP_HALF_RES)) {
		return SKY_RES_RASTER;
	}
	if (sky_compute.main_queue) {
		return SKY_RES_COMPUTE;
	}
	return RD::get_singleton()->has_async_compute_for_images() ? SKY_RES_COMPUTE_ASYNC : SKY_RES_RASTER;
}

void SkyRD::_compute_sky(SkyShaderData *p_shader_data, SkyMaterialData *p_material, SkyComputeVersion p_version, RID p_texture_set, RID p_color, RID p_depth, const Size2i &p_size, float p_time, const Projection &p_projection, const Basis &p_orientation, const Vector3 &p_position, float p_luminance_multiplier, float p_brightness_multiplier, const Rect2i &p_band, float p_border_size) {
	RD *rd = RD::get_singleton();
	const RID shader = p_shader_data->compute_shaders[p_version];
	if (p_shader_data->compute_pipelines[p_version].is_null() || !rd->compute_pipeline_is_valid(p_shader_data->compute_pipelines[p_version])) {
		p_shader_data->compute_pipelines[p_version] = rd->compute_pipeline_create(shader);
		ERR_FAIL_COND(p_shader_data->compute_pipelines[p_version].is_null());
	}
	RID pipeline = p_shader_data->compute_pipelines[p_version];
	const bool specialized = p_material->specialized && _specialized_compute_enabled() && (p_shader_data->specialized_ready_mask.load(std::memory_order_acquire) & (1u << p_version));
	if (p_version == SKY_COMPUTE_VERSION_HALF_RES || p_version == SKY_COMPUTE_VERSION_QUARTER_RES) {
		perf_feature_set(PERF_SKY_SPECIALIZED, specialized);
	}
	if (specialized) {
		pipeline = p_shader_data->specialized_pipelines[p_version]; // The same bindings, less code.
	}
	if (specialized != bool(p_material->specialized_drawn & (1u << p_version))) {
		p_material->specialized_drawn ^= 1u << p_version;
		print_verbose(vformat("Sky: compute pass %d now drawn by the %s pipeline.", p_version, specialized ? "specialized" : "general"));
	}

	// The raster pass's push constant; border_size carries the target's size (unused outside the radiance map passes).
	SkyPushConstant push_constant;
	memset(&push_constant, 0, sizeof(SkyPushConstant));
	push_constant.projection[0] = p_projection.columns[2][0];
	push_constant.projection[1] = p_projection.columns[0][0];
	push_constant.projection[2] = p_projection.columns[2][1];
	push_constant.projection[3] = p_projection.columns[1][1];
	push_constant.position[0] = p_position.x;
	push_constant.position[1] = p_position.y;
	push_constant.position[2] = p_position.z;
	push_constant.time = p_time;
	push_constant.border_size[0] = p_size.x;
	push_constant.border_size[1] = p_size.y;
	const bool octmap = p_version == SKY_COMPUTE_VERSION_OCTMAP_HALF_RES;
	Size2i dispatch_size = p_size;
	if (p_version == SKY_COMPUTE_VERSION_PANORAMA) {
		// The far panorama's band of columns (p_band.x, its width): the size and the band, as the radiance map's rows.
		push_constant.projection[0] = p_size.x;
		push_constant.projection[1] = p_size.y;
		push_constant.projection[2] = p_band.position.x;
		push_constant.projection[3] = p_band.position.x + p_band.size.x;
		const int first_column = p_band.position.x & ~1;
		dispatch_size = Size2i(p_band.position.x + p_band.size.x - first_column, p_size.y);
	} else if (octmap) {
		// The radiance map pass has no projection: it carries the map's size and the band; border_size is the map's.
		push_constant.projection[0] = p_size.x;
		push_constant.projection[1] = p_size.y;
		push_constant.projection[2] = p_band.position.y;
		push_constant.projection[3] = p_band.position.y + p_band.size.y;
		push_constant.border_size[0] = p_border_size;
		push_constant.border_size[1] = 1.0f - p_border_size * 2.0f;
		const int first_row = p_band.position.y & ~1;
		dispatch_size = Size2i(p_size.x, p_band.position.y + p_band.size.y - first_row);
	}
	push_constant.luminance_multiplier = p_luminance_multiplier;
	push_constant.res_luminance_multiplier = p_luminance_multiplier;
	push_constant.brightness_multiplier = p_brightness_multiplier;
	store_transform_3x3(p_orientation, push_constant.orientation);

	// The raster sets' resources in sets made for the compute shader (set layouts carry their stages).
	UniformSetCacheRD *cache = UniformSetCacheRD::get_singleton();
	const RID scene_set = cache->get_cache_vec(shader, SKY_SET_UNIFORMS, sky_scene_state.uniforms);
	const RID material_set = p_material->get_parameters_uniform_set_for_shader(shader, SKY_SET_MATERIAL, p_shader_data->texture_uniforms, p_shader_data->ubo_size, true);
	const RID fog_set = cache->get_cache(shader, SKY_SET_FOG, RD::Uniform(RD::UNIFORM_TYPE_TEXTURE, 0, sky_scene_state.fog_texture));
	RID output_set;
	if (p_version == SKY_COMPUTE_VERSION_HALF_RES || p_version == SKY_COMPUTE_VERSION_PANORAMA) { // The variants with REPROJECTION_DEPTH's target.
		output_set = cache->get_cache(shader, SKY_COMPUTE_SET_OUTPUT, RD::Uniform(RD::UNIFORM_TYPE_IMAGE, 0, p_color), RD::Uniform(RD::UNIFORM_TYPE_IMAGE, 1, p_depth));
	} else {
		output_set = cache->get_cache(shader, SKY_COMPUTE_SET_OUTPUT, RD::Uniform(RD::UNIFORM_TYPE_IMAGE, 0, p_color));
	}

	RD::ComputeListID compute_list = rd->compute_list_begin();
	rd->compute_list_bind_compute_pipeline(compute_list, pipeline);
	rd->compute_list_bind_uniform_set(compute_list, scene_set, SKY_SET_UNIFORMS);
	if (material_set.is_valid()) {
		rd->compute_list_bind_uniform_set(compute_list, material_set, SKY_SET_MATERIAL);
	}
	rd->compute_list_bind_uniform_set(compute_list, p_texture_set, SKY_SET_TEXTURES);
	rd->compute_list_bind_uniform_set(compute_list, fog_set, SKY_SET_FOG);
	rd->compute_list_bind_uniform_set(compute_list, output_set, SKY_COMPUTE_SET_OUTPUT);
	rd->compute_list_set_push_constant(compute_list, &push_constant, sizeof(SkyPushConstant));
	// Whole 2 x 2 quads, as a fragment shader's (the extra invocations store nothing).
	rd->compute_list_dispatch_threads(compute_list, (dispatch_size.x + 1) & ~1, (dispatch_size.y + 1) & ~1, 1);
	rd->compute_list_end();
}

bool SkyRD::_far_panorama_enabled(const SkyShaderData *p_shader_data) const {
	static const String env = OS::get_singleton()->get_environment("RD_SKY_PANORAMA");
	const bool on = env.is_empty() ? GLOBAL_GET_CACHED(bool, "rendering/environment/sky/far_panorama") : env.to_int() != 0;
	// The panorama pass is the compute variant alone, one invocation a pixel (a segmented march composites its segments
	// for a screen's pixels; the panorama keeps what the shader wrote as it is).
	return on && p_shader_data && p_shader_data->uses_panorama && p_shader_data->uses_half_res && sky_compute.supported && sky_scene_state.view_count == 1 &&
			_compute_segments() == 1 && p_shader_data->compute_segments <= 1 && p_shader_data->compute_shaders[SKY_COMPUTE_VERSION_PANORAMA].is_valid() &&
			p_shader_data->is_compute_ready(SKY_COMPUTE_VERSION_PANORAMA);
}

void SkyRD::_far_panorama_setup(Sky *p_sky, SkyShaderData *p_shader_data, SkyMaterialData *p_material, const Vector3 &p_position) {
	// Far panorama (rendering/environment/sky/far_panorama): a band of directions round the horizon, drawn by the sky's
	// own half resolution pass (AT_PANORAMA_PASS) from the camera, a band of columns a frame, as Unreal's real-time sky
	// light capture is spread over frames and Nubis' (Schneider 2015, 2023) and Frostbite's (Hillaire 2016) skies keep
	// their far clouds for many frames. The screen's and the radiance map's passes read what lies past a distance of
	// the shader's choosing from it instead of marching it, so their longest rays (the grazing ones over the horizon)
	// end there. Two take turns: the passes read the last finished one while the next is drawn.
	SkySceneState::UBO &u = sky_scene_state.ubo;
	u.far_panorama_origin[0] = u.far_panorama_origin[1] = u.far_panorama_origin[2] = u.far_panorama_origin[3] = 0.0f;
	u.far_panorama_band[0] = u.far_panorama_band[1] = u.far_panorama_band[2] = u.far_panorama_band[3] = 0.0f;
	if (!p_sky) {
		return;
	}
	if (!_far_panorama_enabled(p_shader_data) || texture_format != RD::DATA_FORMAT_R16G16B16A16_SFLOAT) {
		if (p_sky->panorama_size != Size2i()) {
			p_sky->free_panorama();
		}
		return;
	}
	const Vector2i size_setting = GLOBAL_GET_CACHED(Vector2i, "rendering/environment/sky/far_panorama_size");
	const Size2i size(CLAMP(size_setting.x, 64, 16384) & ~1, CLAMP(size_setting.y, 8, 4096));
	Vector2 elevation = GLOBAL_GET_CACHED(Vector2, "rendering/environment/sky/far_panorama_elevation");
	elevation.x = CLAMP(elevation.x, -90.0f, 89.0f);
	elevation.y = CLAMP(elevation.y, elevation.x + 1.0f, 90.0f);
	Vector3 sun;
	if (sky_scene_state.ubo.directional_light_count > 0) {
		sun = Vector3(sky_scene_state.directional_lights[0].direction[0], sky_scene_state.directional_lights[0].direction[1], sky_scene_state.directional_lights[0].direction[2]);
	}
	if (p_sky->panorama_size != size) {
		p_sky->free_panorama();
		RD::TextureFormat tf;
		tf.width = size.x;
		tf.height = size.y;
		tf.usage_bits = RD::TEXTURE_USAGE_STORAGE_BIT | RD::TEXTURE_USAGE_SAMPLING_BIT;
		for (int i = 0; i < 2; i++) {
			tf.format = RD::DATA_FORMAT_R16G16B16A16_SFLOAT;
			p_sky->panorama_color[i] = RD::get_singleton()->texture_create(tf, RD::TextureView());
			RD::get_singleton()->set_resource_name(p_sky->panorama_color[i], vformat("Sky Far Panorama %d", i));
			tf.format = RD::DATA_FORMAT_R32_SFLOAT;
			p_sky->panorama_depth[i] = RD::get_singleton()->texture_create(tf, RD::TextureView());
			RD::get_singleton()->set_resource_name(p_sky->panorama_depth[i], vformat("Sky Far Panorama Depth %d", i));
		}
		p_sky->panorama_size = size;
	}
	// What it sees jumps (another sky, the sun more than a degree from where the one being read was drawn with): the one
	// being read goes, and the next is drawn from the start. The sun's slow travel is followed by the turns.
	const float jump = Math::cos(Math::deg_to_rad(1.0f));
	const bool sun_jump = p_sky->panorama_read >= 0 && (sun.is_zero_approx() != p_sky->panorama_sun[p_sky->panorama_read].is_zero_approx() || (!sun.is_zero_approx() && sun.normalized().dot(p_sky->panorama_sun[p_sky->panorama_read].normalized()) < jump));
	if (p_sky->panorama_material != p_material || sun_jump) {
		p_sky->panorama_material = p_material;
		p_sky->panorama_read = -1;
		p_sky->panorama_column = 0;
		p_sky->panorama_finished = false;
	}
	if (p_sky->panorama_finished) {
		p_sky->panorama_read = p_sky->panorama_build;
		p_sky->panorama_build ^= 1;
		p_sky->panorama_column = 0;
		p_sky->panorama_finished = false;
	}
	if (p_sky->panorama_column == 0) {
		p_sky->panorama_origin[p_sky->panorama_build] = p_position;
		p_sky->panorama_sun[p_sky->panorama_build] = sun;
	}
	if (p_sky->panorama_read >= 0) {
		const Vector3 &o = p_sky->panorama_origin[p_sky->panorama_read];
		u.far_panorama_origin[0] = o.x;
		u.far_panorama_origin[1] = o.y;
		u.far_panorama_origin[2] = o.z;
		u.far_panorama_origin[3] = 1.0f;
	}
	u.far_panorama_band[0] = Math::deg_to_rad(elevation.x);
	u.far_panorama_band[1] = Math::deg_to_rad(elevation.y);
	u.far_panorama_band[2] = size.y;
	u.far_panorama_band[3] = size.x;
}

void SkyRD::_far_panorama_draw(Sky *p_sky, SkyShaderData *p_shader_data, SkyMaterialData *p_material, float p_time, float p_luminance_multiplier, float p_brightness_multiplier) {
	if (!p_sky || p_sky->panorama_size == Size2i() || p_sky->panorama_finished || p_sky->panorama_material != p_material || !_far_panorama_enabled(p_shader_data)) {
		return;
	}
	const Size2i size = p_sky->panorama_size;
	const int frames = CLAMP(GLOBAL_GET_CACHED(int, "rendering/environment/sky/far_panorama_frames"), 1, 1024);
	// Whole pairs of columns a frame, so each band's quads are whole.
	const int per = MIN(((size.x + frames - 1) / frames + 1) & ~1, size.x);
	const int x0 = p_sky->panorama_column;
	const int x1 = MIN(x0 + per, size.x);
	const int b = p_sky->panorama_build;

	RENDER_TIMESTAMP("Sky Far Panorama");
	RD::get_singleton()->draw_command_begin_label("Sky Far Panorama");
	// Nothing reads the panorama being drawn until it is finished, so its bands run beside the whole frame on the async
	// compute queue, as the radiance map's band.
	const bool async = !sky_compute.main_queue && RD::get_singleton()->has_async_compute_for_images();
	if (async) {
		RD::get_singleton()->set_async_compute_scope(true);
	}
	RID texture_set = p_sky->get_textures(SKY_TEXTURE_SET_PANORAMA, p_shader_data->compute_shaders[SKY_COMPUTE_VERSION_PANORAMA], Ref<RenderSceneBuffersRD>(), false);
	_compute_sky(p_shader_data, p_material, SKY_COMPUTE_VERSION_PANORAMA, texture_set, p_sky->panorama_color[b], p_sky->panorama_depth[b], size, p_time, Projection(), Basis(), p_sky->panorama_origin[b], p_luminance_multiplier, p_brightness_multiplier, Rect2i(x0, 0, x1 - x0, size.y));
	if (async) {
		RD::get_singleton()->set_async_compute_scope(false);
	}
	RD::get_singleton()->draw_command_end_label();

	p_sky->panorama_column = x1;
	p_sky->panorama_finished = x1 >= size.x;
}

int SkyRD::_reprojection_mode() const {
	const int mode = CLAMP(GLOBAL_GET_CACHED(int, "rendering/environment/sky/reprojection_block"), 0, 2);
	if (mode == 2 && texture_format != RD::DATA_FORMAT_R16G16B16A16_SFLOAT && texture_format != RD::DATA_FORMAT_R32G32B32A32_SFLOAT) {
		return 0;
	}
	return mode;
}

bool SkyRD::_quarter_res_is_table(const SkyShaderData *p_shader_data) const {
	return quarter_table_size.x > 0 && p_shader_data->uses_quarter_res_table && p_shader_data->uses_quarter_res && sky_scene_state.view_count == 1;
}

// Hillaire's sky-view table (EGSR 2020, section 5.3): the air drawn once per direction instead of once per pixel, in as
// many texels as its own detail needs. What is drawn does not depend on where the camera looks, so a few rows a frame keep
// it up to date (rendering/environment/sky/mobile/quarter_res_table_frames), as Unreal's real-time sky capture is sliced.
void SkyRD::_draw_quarter_res_table(Ref<RenderSceneBuffersRD> p_render_buffers, Sky *p_sky, SkyShaderData *p_shader_data, SkyMaterialData *p_material, double p_time, const Projection &p_projection, const Basis &p_orientation, float p_luminance_multiplier, float p_brightness_multiplier) {
	RENDER_TIMESTAMP("Sky Quarter Res Table");
	Ref<SkyTableState> state;
	if (p_render_buffers->has_custom_data(RB_TABLE_STATE)) {
		state = p_render_buffers->get_custom_data(RB_TABLE_STATE);
	} else {
		state.instantiate();
		p_render_buffers->set_custom_data(RB_TABLE_STATE, state);
	}
	const Vector3 position = sky_scene_state.cam_transform.origin;
	// A cut to a place far off, another sky, new code, or textures made again (_reproject_half_res() may clear them).
	if (!p_render_buffers->has_texture(RB_SCOPE_SKY, RB_QUARTER_TEXTURE) || state->material != p_material || state->shader_version != p_shader_data->version || position.distance_to(state->position) > 500.0) {
		state->valid = false;
	}
	state->material = p_material;
	state->shader_version = p_shader_data->version;
	state->position = position;

	const uint32_t usage = RD::TEXTURE_USAGE_SAMPLING_BIT | RD::TEXTURE_USAGE_COLOR_ATTACHMENT_BIT;
	const RID texture = p_render_buffers->create_texture(RB_SCOPE_SKY, RB_QUARTER_TEXTURE, LAYER_FORMAT, usage, RD::TEXTURE_SAMPLES_1, quarter_table_size);
	const RID framebuffer = FramebufferCacheRD::get_singleton()->get_cache_multiview(1, texture);
	const RID texture_uniform_set = p_sky->get_textures(SKY_TEXTURE_SET_QUARTER_RES, sky_shader.default_shader_rd, p_render_buffers, p_shader_data->uses_radiance);

	const int frames = CLAMP(GLOBAL_GET_CACHED(int, "rendering/environment/sky/mobile/quarter_res_table_frames"), 1, 64);
	const bool whole = !state->valid || frames == 1;
	// The light jumped (a cut to another hour, not a clock's steady turn): one round in an eighth of the frames, so the
	// clouds do not gather the old air behind their edges. Not whole in one frame, which takes a phone half a second.
	const SkyDirectionalLightData &light = sky_scene_state.directional_lights[0];
	const Vector3 light_direction = sky_scene_state.ubo.directional_light_count > 0 ? Vector3(light.direction[0], light.direction[1], light.direction[2]) : Vector3();
	const float light_energy = sky_scene_state.ubo.directional_light_count > 0 ? light.energy : 0.0f;
	if (light_direction.distance_to(state->light_direction) > 0.02 || light_energy > state->light_energy * 1.25f || light_energy < state->light_energy * 0.8f) {
		state->hurried_rows = quarter_table_size.y;
	}
	state->light_direction = light_direction;
	state->light_energy = light_energy;
	Rect2i band;
	if (!whole) {
		const int rows = Math::division_round_up(quarter_table_size.y, state->hurried_rows > 0 ? MAX(frames / 8, 1) : frames);
		if (state->row >= quarter_table_size.y) {
			state->row = 0;
		}
		band = Rect2i(0, state->row, quarter_table_size.x, MIN(rows, quarter_table_size.y - state->row));
		state->row += band.size.y;
		state->hurried_rows = MAX(state->hurried_rows - band.size.y, 0);
	}
	const bool drawn = _render_layer(p_shader_data, p_material, SKY_VERSION_QUARTER_RES, framebuffer, whole ? RD::DRAW_IGNORE_COLOR_ALL : RD::DRAW_DEFAULT_ALL, Vector<Color>(), band, quarter_table_size, p_time, texture_uniform_set, p_projection, p_orientation, position, p_luminance_multiplier, p_brightness_multiplier, p_sky->uv_border_size);
	state->valid = drawn; // Not drawn: its pipeline is still compiling, and the table was cleared.
	if (whole) {
		state->row = 0;
		state->hurried_rows = 0;
	}
	perf_feature_set(PERF_SKY_TABLE_TEXELS, !drawn ? 0 : (whole ? quarter_table_size.x * quarter_table_size.y : band.get_area()));
}

void SkyRD::_draw_quarter_res(Ref<RenderSceneBuffersRD> p_render_buffers, Sky *p_sky, SkyShaderData *p_shader_data, SkyMaterialData *p_material, double p_time, const Projection &p_projection, const Basis &p_orientation, float p_luminance_multiplier, float p_brightness_multiplier, SkyResMode p_mode, bool p_keep_hidden) {
	if (p_mode == SKY_RES_RASTER && _quarter_res_is_table(p_shader_data)) {
		_draw_quarter_res_table(p_render_buffers, p_sky, p_shader_data, p_material, p_time, p_projection, p_orientation, p_luminance_multiplier, p_brightness_multiplier);
		return;
	}
	const uint32_t usage = RD::TEXTURE_USAGE_SAMPLING_BIT | (p_mode == SKY_RES_RASTER ? RD::TEXTURE_USAGE_COLOR_ATTACHMENT_BIT : RD::TEXTURE_USAGE_STORAGE_BIT);
	// Each pass under its own timestamp: the label's one figure could not tell the quarter resolution pass (a
	// weather sky's air) from the half resolution one (its clouds).
	RENDER_TIMESTAMP("Sky Quarter Res");

	// Grab texture and framebuffer from cache, create if needed...
	Size2i quarter_size = p_sky->screen_size / 4;
	RID texture = p_render_buffers->create_texture(RB_SCOPE_SKY, RB_QUARTER_TEXTURE, LAYER_FORMAT, usage, RD::TEXTURE_SAMPLES_1, quarter_size);

	if (p_mode != SKY_RES_RASTER) {
		RID texture_uniform_set = p_sky->get_textures(SKY_TEXTURE_SET_QUARTER_RES, p_shader_data->compute_shaders[SKY_COMPUTE_VERSION_QUARTER_RES], p_render_buffers, p_shader_data->uses_radiance);
		_compute_sky(p_shader_data, p_material, SKY_COMPUTE_VERSION_QUARTER_RES, texture_uniform_set, texture, RID(), quarter_size, p_time, p_projection, p_orientation, sky_scene_state.cam_transform.origin, p_luminance_multiplier, p_brightness_multiplier);
	} else {
		RID framebuffer = FramebufferCacheRD::get_singleton()->get_cache_multiview(sky_scene_state.view_count, texture);

		RID texture_uniform_set = p_sky->get_textures(SKY_TEXTURE_SET_QUARTER_RES, sky_shader.default_shader_rd, p_render_buffers, p_shader_data->uses_radiance);

		_render_layer(p_shader_data, p_material, sky_scene_state.view_count > 1 ? SKY_VERSION_QUARTER_RES_MULTIVIEW : SKY_VERSION_QUARTER_RES, framebuffer, p_keep_hidden ? RD::DRAW_DEFAULT_ALL : RD::DRAW_IGNORE_COLOR_ALL, Vector<Color>(), Rect2i(), quarter_size, p_time, texture_uniform_set, p_projection, p_orientation, sky_scene_state.cam_transform.origin, p_luminance_multiplier, p_brightness_multiplier, p_sky->uv_border_size);
	}
}

void SkyRD::_reproject_half_res(Ref<RenderSceneBuffersRD> p_render_buffers, Sky *p_sky, SkyShaderData *p_shader_data, SkyMaterialData *p_material, double p_time, const Projection &p_projection, const Basis &p_orientation, float p_luminance_multiplier, float p_brightness_multiplier, SkyResMode p_mode) {
	// Nubis (Schneider, SIGGRAPH 2015 and 2017): one pixel of each 4x4 block is drawn a frame, in
	// a Bayer order, and sky_reproject.glsl keeps the rest from last frame at full resolution.
	// rendering/environment/sky/reprojection_block 8x8: one of each 8x8 block, a quarter of the rays, each pixel
	// drawn every 64 frames; meant with a reprojection layer (sky_set_reprojection_layer) so the pixels between keep
	// up with the clouds' drift and parallax.
	static const uint8_t bayer[16] = { 0, 10, 2, 8, 5, 15, 7, 13, 1, 11, 3, 9, 4, 14, 6, 12 };
	static const uint8_t bayer8[64] = { 0, 36, 4, 32, 18, 54, 22, 50, 2, 38, 6, 34, 16, 52, 20, 48, 9, 45, 13, 41, 27, 63, 31, 59, 11, 47, 15, 43, 25, 61, 29, 57,
		1, 37, 5, 33, 19, 55, 23, 51, 3, 39, 7, 35, 17, 53, 21, 49, 8, 44, 12, 40, 26, 62, 30, 58, 10, 46, 14, 42, 24, 60, 28, 56 };
	// 16x16 settled (mode 2): the pass keeps the 4x4 grid, and one 4x4 tile in 16 takes its turn a frame (sky.glsl
	// discards the others unless last frame did not see them), so a settled pixel is drawn every 256 frames.
	const int mode = _reprojection_mode();
	const bool tiled = mode == 2;
	const int block = mode == 1 ? 8 : 4;
	const int period = mode == 1 ? 64 : (tiled ? 256 : 16);

	// rendering/environment/sky/reprojection_resolution: the accumulation at the screen's resolution or half of it (the
	// pass then draws a sixteenth of a quarter of the pixels a frame; HALF_RES_COLOR reads it filtered either way).
	const int divisor = GLOBAL_GET_CACHED(int, "rendering/environment/sky/reprojection_resolution") == 1 ? 2 : 1;
	const Size2i size = p_sky->screen_size / divisor;
	if (size.x < 4 || size.y < 4) {
		if (p_shader_data->uses_quarter_res) {
			_draw_quarter_res(p_render_buffers, p_sky, p_shader_data, p_material, p_time, p_projection, p_orientation, p_luminance_multiplier, p_brightness_multiplier, p_mode, false);
		}
		return;
	}
	// The TAA jitter taken out (it is in P[2][0] and P[2][1] as minus its NDC offset): the accumulation is kept in the
	// unjittered view and resampled at the jitter once, on output (sky_reproject.glsl, its resample pass).
	const Vector2 jitter = sky_scene_state.taa_jitter;
	Projection unjittered = p_projection;
	unjittered.columns[2][0] += jitter.x;
	unjittered.columns[2][1] += jitter.y;

	Ref<SkyReprojectState> state;
	if (p_render_buffers->has_custom_data(RB_REPROJECT_STATE)) {
		state = p_render_buffers->get_custom_data(RB_REPROJECT_STATE);
	} else {
		state.instantiate();
		p_render_buffers->set_custom_data(RB_REPROJECT_STATE, state);
	}
	if (state->size != size || state->block != mode) {
		if (state->size != Size2i()) {
			p_render_buffers->clear_context(RB_SCOPE_SKY); // Kept textures have the old setting's size: a ghost of the old sky stood in a corner.
		}
		state->valid = false;
		state->size = size;
		state->block = mode;
	}
	// How far, in screen pixels, the layer at its nearest, straight up or down, moved by the camera's move and the drift.
	real_t moved = 0.0;
	if (state->valid) {
		const Vector3 move = (sky_scene_state.cam_transform.origin - state->prev_origin) - (p_sky->reprojection_drift - state->prev_drift);
		const bool jump = move.length() > 50.0; // m, as for the radiance map
		if (p_sky->reprojection_height != 0.0f) {
			const real_t layer_distance = MAX(Math::abs(p_sky->reprojection_height - sky_scene_state.cam_transform.origin.y), real_t(1.0));
			moved = move.length() / layer_distance * Math::abs(unjittered.columns[1][1]) * 0.5 * size.y;
		} else if (jump) {
			moved = size.x; // no layer to measure by
		}
		// A cut or a respawn: last frame's clouds are another place's, and bent to this one's view they would stand in it for a
		// second with torn edges. Not a fast flight's slow frame, whose clouds the reprojection follows.
		// The clouds' own drift counts too: carried 200 m a frame by a fast weather clock, a history that followed them was torn
		// (29 dB from the settled sky), and one frame's pixels, interpolated, are soft but right (39 dB).
		if (jump && moved > size.y / 16) {
			state->valid = false;
		}
	}

	// The pass's targets: drawn into, or stored into by the compute variant.
	const uint32_t pass_target_usage = RD::TEXTURE_USAGE_SAMPLING_BIT | (p_mode == SKY_RES_RASTER ? RD::TEXTURE_USAGE_COLOR_ATTACHMENT_BIT : RD::TEXTURE_USAGE_STORAGE_BIT);
	// This frame's resolve and last frame's, which change places every frame.
	const uint32_t resolve_usage = RD::TEXTURE_USAGE_SAMPLING_BIT | RD::TEXTURE_USAGE_STORAGE_BIT;
	const RID resolve_tex[2] = {
		p_render_buffers->create_texture(RB_SCOPE_SKY, RB_REPROJECT_RESOLVE_0, RD::DATA_FORMAT_R16G16B16A16_SFLOAT, resolve_usage, RD::TEXTURE_SAMPLES_1, size),
		p_render_buffers->create_texture(RB_SCOPE_SKY, RB_REPROJECT_RESOLVE_1, RD::DATA_FORMAT_R16G16B16A16_SFLOAT, resolve_usage, RD::TEXTURE_SAMPLES_1, size)
	};
	// Each pixel's distance to what it shows (REPROJECTION_DEPTH), drawn beside the colour, carried with
	// the history, and used to reproject the pixel itself (Unreal's volumetric render target keeps its tracing depth
	// for the same reason): one plane for the layer was right only for clouds lying on it.
	const RID resolve_depth_tex[2] = {
		p_render_buffers->create_texture(RB_SCOPE_SKY, RB_REPROJECT_DEPTH_0, RD::DATA_FORMAT_R32_SFLOAT, resolve_usage, RD::TEXTURE_SAMPLES_1, size),
		p_render_buffers->create_texture(RB_SCOPE_SKY, RB_REPROJECT_DEPTH_1, RD::DATA_FORMAT_R32_SFLOAT, resolve_usage, RD::TEXTURE_SAMPLES_1, size)
	};
	const RID history_tex = resolve_tex[state->resolved];
	const RID depth_history_tex = resolve_depth_tex[state->resolved];
	state->resolved ^= 1;
	const RID acc_tex = resolve_tex[state->resolved];
	const RID depth_acc_tex = resolve_depth_tex[state->resolved];

	// The frame number the sky shader reads as REPROJECTION_FRAME, so a shader knows which of its pixels it draws
	// (the low four bits) and how many times it has drawn it (the rest): its samples per pixel can be stratified.
	uint32_t step = block == 8 ? bayer8[sky_scene_state.ubo.frame_number & 63] : bayer[sky_scene_state.ubo.frame_number & 15];
	const uint32_t tile_turn = bayer[(sky_scene_state.ubo.frame_number >> 4) & 15];
	state->frame++;
	if (!state->valid) {
		state->since_reset = 0;
	}
	// Each block's pixel is drawn once every block x block frames, so this is how many samples it has had since the
	// history was last reset, this one included.
	// The running mean's window, in revisits: about 12 at 4x4 (192 frames). With longer periods the same 12 revisits
	// reach back 13 s (8x8) or 51 s (16x16), while the clouds light and grow differently: the window is held to the
	// same time instead (3 revisits at 8x8, 1 at 16x16, which then takes each new sample whole).
	const uint32_t window = uint32_t(MAX(1, 192 / period));
	const uint32_t drawn = MIN(state->since_reset / uint32_t(period) + 1, window);
	state->since_reset++;

	// How far the view turned since last frame, in screen pixels.
	real_t turned = 0.0;
	real_t turned_edge = 0.0; // at the screen's edge, which moves the fastest
	bool same_projection = false;
	if (state->valid) {
		const Basis turn = state->prev_orientation.inverse() * p_orientation;
		const real_t pixels = turn.get_column(2).distance_to(Vector3(0, 0, 1)) * p_projection.columns[1][1] * 0.5 * size.y;
		const real_t roll = turn.get_column(0).distance_to(Vector3(1, 0, 0)) * 0.5 * size.x;
		turned = MAX(Math::abs(pixels), roll);
		const real_t edge = MAX(1.0 / Math::abs(unjittered.columns[0][0]), 1.0 / Math::abs(unjittered.columns[1][1]));
		turned_edge = turned * (1.0 + edge * edge);
		// Not bit for bit: taking the jitter back out leaves its rounding.
		same_projection = true;
		for (const Vector2i &e : { Vector2i(0, 0), Vector2i(1, 1), Vector2i(2, 0), Vector2i(2, 1) }) {
			same_projection = same_projection && Math::abs(unjittered.columns[e.x][e.y] - state->prev_projection.columns[e.x][e.y]) < 1e-5;
		}
	}

	// rendering/environment/sky/alternate_frames: the rays of two frames together every second frame, the radiance map's
	// bands in the frames between (update_radiance_buffers()). The pass lasts as long as its longest ray (docs/ideas/
	// clouds.md, "what bounds the 4090 passes"), so two frames' rays cost little more than one's. The two pixels of a
	// block lie four rows apart, which makes one regular grid of 8 x 4 blocks; each pixel is still drawn every 64 frames.
	// A view that turns, or moves under the layer, by more than a block a frame reveals sky that needs samples at once: it
	// draws every frame, as does a new projection. The odd frames, as the even ones draw the first far shadow cascade
	// (far_cascades_every_other_frame, by the same counter).
	const uint32_t frame_number = sky_scene_state.ubo.frame_number;
	const bool alternate = mode == 1 && _alternate_frames_enabled() && (!state->valid || (same_projection && turned_edge + moved <= block));
	const bool draws = !alternate || !state->valid || (frame_number & 1) != 0 || frame_number != state->last_frame_number + 1;
	state->last_frame_number = frame_number;
	perf_feature_add(PERF_SKY_FRAMES_TOTAL, 1);
	perf_feature_add(PERF_SKY_FRAMES_RESTED, !draws);
	Vector2i grid(block, block);
	if (alternate) {
		// Every second entry of the 8 x 8 order lies in the block's upper half.
		step = bayer8[(frame_number & 63) & ~1u];
		grid.y = block / 2;
	}
	const Vector2i offset(step % block, step / block);
	const Size2i low_size((size.x + grid.x - 1) / grid.x, (size.y + grid.y - 1) / grid.y);
	RID new_tex = p_render_buffers->create_texture(RB_SCOPE_SKY, alternate ? RB_REPROJECT_NEW_PAIR : RB_REPROJECT_NEW, LAYER_FORMAT, pass_target_usage, RD::TEXTURE_SAMPLES_1, low_size);
	// The pass's second target, written always (sky.glsl).
	RID new_depth_tex = p_render_buffers->create_texture(RB_SCOPE_SKY, alternate ? RB_REPROJECT_NEW_DEPTH_PAIR : RB_REPROJECT_NEW_DEPTH, RD::DATA_FORMAT_R32_SFLOAT, pass_target_usage, RD::TEXTURE_SAMPLES_1, low_size);

	// The pass's pixel (i, j) draws full resolution pixel (grid.x i + offset.x, grid.y j + offset.y): its
	// direction comes from the projection, so the projection takes the scale and shift.
	// sky.glsl: view.x = (ndc.x + P[2][0]) / P[0][0], same in y.
	Projection jittered = unjittered;
	{
		const float sx = float(grid.x) * low_size.x / size.x;
		const float tx = -1.0f + sx + (2.0f * offset.x - float(grid.x - 1)) / size.x;
		const float sy = float(grid.y) * low_size.y / size.y;
		const float ty = -1.0f + sy + (2.0f * offset.y - float(grid.y - 1)) / size.y;
		jittered.columns[2][0] = (tx + unjittered.columns[2][0]) / sx;
		jittered.columns[0][0] = unjittered.columns[0][0] / sx;
		jittered.columns[2][1] = (ty + unjittered.columns[2][1]) / sy;
		jittered.columns[1][1] = unjittered.columns[1][1] / sy;
	}

	// rendering/environment/sky/skip_hidden: what last frame's opaque surfaces hid is drawn for 64 frames in a row, once each
	// of the 8x8 block's pixels, then kept for 256. In a row, so that neighbouring pixels are always of one age: drawn in single
	// frames far apart, they showed the clouds of moments up to 22 s apart, and an uncovered cloud had a jagged edge
	// (docs/ideas/clouds.md, "Hidden sky"). All of it together, not a share each frame: the pass lasts as long as its longest
	// ray, so a few hidden rays would cost as much as all. Counted in this view's own frames: one drawn every third frame must not
	// miss its turns. 16x16 settled has turns of its own.
	constexpr uint32_t HIDDEN_DRAWN = 64;
	constexpr uint32_t HIDDEN_KEPT = 256;
	const bool hidden_drawn = state->frame % (HIDDEN_DRAWN + HIDDEN_KEPT) < HIDDEN_DRAWN;
	const bool turning = turned > 0.1;
	const bool mask_on = !tiled && _skip_hidden_enabled() && sky_hidden_mask.pipeline.is_valid();
	// The mask is read where the pixel's direction was, the history where its cloud was (sky_reproject.glsl). They part by what the
	// layer moved: past a block of the mask, a pixel left out could have its history off the screen, and nothing to show.
	const bool skip_hidden = mask_on && !hidden_drawn && state->valid && moved * divisor <= HIDDEN_MASK_BLOCK && state->mask_frame != 0 && state->mask_frame + 1 == state->frame && p_render_buffers->has_texture(RB_SCOPE_SKY, state->mask_index ? RB_HIDDEN_MASK_1 : RB_HIDDEN_MASK_0);
	perf_feature_add(PERF_SKY_FRAMES_HIDDEN_DUE, draws && !tiled && !hidden_drawn);
	perf_feature_add(PERF_SKY_FRAMES_HIDDEN_SKIPPED, draws && skip_hidden);
	const bool gaps = tiled || skip_hidden; // some of the pass's pixels are not drawn
	// The quarter resolution pass has no history to follow a turn or to rescale to this frame's pre-exposure. It is drawn whole
	// every 21st frame, every 5th in a turn, and while auto exposure moves (by 0.5%, under one 8 bit step), or a part just
	// revealed would show the air of an old view or brightness.
	const bool skip_hidden_quarter = skip_hidden && state->frame % (turning ? 5 : 21) != 0 && Math::abs(p_luminance_multiplier - state->quarter_luminance) <= 0.005f * state->quarter_luminance;
	if (!skip_hidden_quarter) {
		state->quarter_luminance = p_luminance_multiplier;
	}
	{
		// Where on the screen the pass's pixels lie, as the projection above, and what sky.glsl's discard reads: whose
		// turn it is, and last frame's view to tell the tiles it saw.
		SkySceneState::UBO &u = sky_scene_state.ubo;
		u.reproject_uv[0] = float(grid.x) * low_size.x / size.x;
		u.reproject_uv[1] = float(grid.y) * low_size.y / size.y;
		u.reproject_uv[2] = (offset.x - 0.5f * (grid.x - 1)) / size.x;
		u.reproject_uv[3] = (offset.y - 0.5f * (grid.y - 1)) / size.y;
		u.reproject_tile = tiled ? (tile_turn | 16u | (state->valid ? 32u : 0u)) : ((skip_hidden ? 64u : 0u) | (skip_hidden_quarter ? 128u : 0u));
		u.reprojection_block_height = uint32_t(grid.y);
		u.hidden_mask_scale[0] = float(p_sky->screen_size.x) / HIDDEN_MASK_BLOCK;
		u.hidden_mask_scale[1] = float(p_sky->screen_size.y) / HIDDEN_MASK_BLOCK;
		const Basis to_prev = state->valid ? state->prev_orientation.inverse() * p_orientation : Basis();
		for (int c = 0; c < 3; c++) {
			const Vector3 col = to_prev.get_column(c);
			u.reproject_to_prev[c * 4 + 0] = col.x;
			u.reproject_to_prev[c * 4 + 1] = col.y;
			u.reproject_to_prev[c * 4 + 2] = col.z;
			u.reproject_to_prev[c * 4 + 3] = 0.0f;
		}
		const Projection &pp = state->valid ? state->prev_projection : unjittered;
		u.reproject_prev_projection[0] = pp.columns[2][0];
		u.reproject_prev_projection[1] = pp.columns[0][0];
		u.reproject_prev_projection[2] = pp.columns[2][1];
		u.reproject_prev_projection[3] = pp.columns[1][1];
	}

	// The frame's scene data with the values above, in the screen passes' own buffer (SkySceneState::ring_screen_uniform_buffer).
	RD::get_singleton()->buffer_update(sky_scene_state.ring_screen_uniform_buffer[sky_scene_state.ring_index], 0, sizeof(SkySceneState::UBO), &sky_scene_state.ubo);
	sky_scene_state.uniform_set = sky_scene_state.ring_screen_uniform_set[sky_scene_state.ring_index];
	sky_scene_state.uniforms = sky_scene_state.ring_screen_uniforms[sky_scene_state.ring_index];

	if (p_shader_data->uses_quarter_res) {
		// It has no history: what it leaves out keeps the last full frame's colour, at most 20 frames old (4 in a turn).
		_draw_quarter_res(p_render_buffers, p_sky, p_shader_data, p_material, p_time, p_projection, p_orientation, p_luminance_multiplier, p_brightness_multiplier, p_mode, skip_hidden_quarter);
	}
	RENDER_TIMESTAMP("Sky Half Res (Reprojected)");

	bool drawn_empty = false; // The pass's pipeline is still compiling.
	if (!draws) {
		// Not this frame's turn: the resolve moves the history along and nothing else.
	} else if (p_mode != SKY_RES_RASTER) {
		// The compute variant writes every pixel, the cleared values where one is skipped (16x16 settled, hidden).
		RID texture_uniform_set = p_sky->get_textures(SKY_TEXTURE_SET_HALF_RES, p_shader_data->compute_shaders[SKY_COMPUTE_VERSION_HALF_RES], p_render_buffers, p_shader_data->uses_radiance);
		_compute_sky(p_shader_data, p_material, SKY_COMPUTE_VERSION_HALF_RES, texture_uniform_set, new_tex, new_depth_tex, low_size, p_time, jittered, p_orientation, sky_scene_state.cam_transform.origin, p_luminance_multiplier, p_brightness_multiplier);
	} else {
		RID framebuffer = FramebufferCacheRD::get_singleton()->get_cache_multiview(1, new_tex, new_depth_tex);
		RID texture_uniform_set = p_sky->get_textures(SKY_TEXTURE_SET_HALF_RES, sky_shader.default_shader_rd, p_render_buffers, p_shader_data->uses_radiance);
		// 16x16 settled, hidden blocks: what is not drawn keeps alpha -1 (the resolve's marker) and depth 0.
		BitField<RD::DrawFlags> flags = RD::DRAW_IGNORE_COLOR_ALL;
		Vector<Color> cleared;
		if (gaps) {
			flags = RD::DRAW_CLEAR_COLOR_0 | RD::DRAW_CLEAR_COLOR_1;
			cleared = { Color(0.0f, 0.0f, 0.0f, -1.0f), Color(0.0f, 0.0f, 0.0f, 0.0f) };
		}
		drawn_empty = !_render_layer(p_shader_data, p_material, SKY_VERSION_HALF_RES, framebuffer, flags, cleared, Rect2i(), low_size, p_time, texture_uniform_set, jittered, p_orientation, sky_scene_state.cam_transform.origin, p_luminance_multiplier, p_brightness_multiplier, p_sky->uv_border_size);
	}
	// The sky draw reads the shared one.
	sky_scene_state.uniform_set = sky_scene_state.ring_uniform_set[sky_scene_state.ring_index];
	sky_scene_state.uniforms = sky_scene_state.ring_uniforms[sky_scene_state.ring_index];

	struct PushConstant {
		float to_prev_view[12];
		float projection[4];
		float prev_projection[4];
		int32_t size[2];
		int32_t offset[2];
		int32_t low_size[2];
		uint32_t history_valid;
		uint32_t drawn;
		float history_scale; // this frame's pre-exposure over the history's
		float resample;
		float jitter_uv[2];
	} pc;
	static_assert(sizeof(PushConstant) == 128);
	auto store_columns = [](const Basis &p_basis, float *r_dst) {
		for (int c = 0; c < 3; c++) {
			const Vector3 col = p_basis.get_column(c);
			r_dst[c * 4 + 0] = col.x;
			r_dst[c * 4 + 1] = col.y;
			r_dst[c * 4 + 2] = col.z;
			r_dst[c * 4 + 3] = 0.0f;
		}
	};
	auto store_projection = [](const Projection &p_projection, float *r_dst) {
		r_dst[0] = p_projection.columns[2][0];
		r_dst[1] = p_projection.columns[0][0];
		r_dst[2] = p_projection.columns[2][1];
		r_dst[3] = p_projection.columns[1][1];
	};
	// The sky is at infinity: last frame's view of a direction is its rotation alone.
	store_columns(state->valid ? state->prev_orientation.inverse() * p_orientation : Basis(), pc.to_prev_view);
	store_projection(unjittered, pc.projection);
	store_projection(state->valid ? state->prev_projection : unjittered, pc.prev_projection);
	if (mask_on) {
		HiddenMaskPushConstant &mask = state->mask_view;
		memset(&mask, 0, sizeof(HiddenMaskPushConstant));
		memcpy(mask.to_prev_view, pc.to_prev_view, sizeof(mask.to_prev_view));
		memcpy(mask.projection, pc.projection, sizeof(mask.projection));
		memcpy(mask.prev_projection, pc.prev_projection, sizeof(mask.prev_projection));
		mask.size[0] = p_sky->screen_size.x;
		mask.size[1] = p_sky->screen_size.y;
		mask.history_valid = state->valid ? 1u : 0u;
		state->mask_spread = 4 * divisor; // the reach of the resolve's clamp, in the mask's blocks
		state->mask_wanted = state->frame;
	}
	pc.size[0] = size.x;
	pc.size[1] = size.y;
	pc.offset[0] = offset.x;
	pc.offset[1] = offset.y;
	pc.low_size[0] = draws ? low_size.x : 0; // 0: nothing drawn this frame
	pc.low_size[1] = draws ? low_size.y : 0;
	pc.history_valid = state->valid ? 1u : 0u;
	pc.drawn = drawn;
	// The pass's colour carries the luminance multiplier (the camera's pre-exposure), which auto exposure
	// changes every frame while it adapts: the history is rescaled to this frame's, or the pixels drawn
	// this frame stand apart from the rest as a 4x4 lattice.
	pc.history_scale = (state->valid && state->prev_luminance > 0.0f) ? p_luminance_multiplier / state->prev_luminance : 1.0f;
	pc.resample = 0.0f;
	pc.jitter_uv[0] = pc.jitter_uv[1] = 0.0f;

	RendererRD::MaterialStorage *material_storage = RendererRD::MaterialStorage::get_singleton();
	RID sampler = material_storage->sampler_rd_get_default(RSE::CANVAS_ITEM_TEXTURE_FILTER_LINEAR, RSE::CANVAS_ITEM_TEXTURE_REPEAT_DISABLED);
	RD::Uniform u_new(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 0, Vector<RID>({ sampler, new_tex }));
	RD::Uniform u_history(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 1, Vector<RID>({ sampler, history_tex }));
	RD::Uniform u_dest(RD::UNIFORM_TYPE_IMAGE, 2, acc_tex);

	// The layer (sky_set_reprojection_layer): what a pixel shows at its own distance D drifted by the layer's drift since
	// last frame and the camera moved, so last frame saw it along (D v + camera move - drift), in this frame's view
	// space, turned into last frame's. Clear sky (no distance) is at infinity: rotation alone.
	{
		const Vector3 origin = sky_scene_state.cam_transform.origin;
		const Basis to_view = p_orientation.inverse();
		const Vector3 drifted = p_sky->reprojection_height != 0.0f ? p_sky->reprojection_drift - state->prev_drift : Vector3();
		const Vector3 c = to_view.xform((origin - state->prev_origin) - drifted);
		float data[8] = {
			float(c.x), float(c.y), float(c.z), 0.0f,
			float(block), gaps ? 1.0f : 0.0f, mode != 0 ? 1.0f : 0.0f, float(grid.y)
		};
		if (state->layer_buffer.is_null()) {
			state->layer_buffer = RD::get_singleton()->uniform_buffer_create(sizeof(data), Span<uint8_t>((const uint8_t *)data, sizeof(data)));
		} else {
			RD::get_singleton()->buffer_update(state->layer_buffer, 0, sizeof(data), data);
		}
		state->prev_origin = origin;
		state->prev_drift = p_sky->reprojection_drift;
	}
	RD::Uniform u_layer(RD::UNIFORM_TYPE_UNIFORM_BUFFER, 3, state->layer_buffer);
	RID nearest = material_storage->sampler_rd_get_default(RSE::CANVAS_ITEM_TEXTURE_FILTER_NEAREST, RSE::CANVAS_ITEM_TEXTURE_REPEAT_DISABLED);
	RD::Uniform u_new_depth(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 4, Vector<RID>({ nearest, new_depth_tex }));
	RD::Uniform u_depth_history(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 5, Vector<RID>({ nearest, depth_history_tex }));
	RD::Uniform u_depth_dest(RD::UNIFORM_TYPE_IMAGE, 6, depth_acc_tex);
	RID uniform_set = UniformSetCacheRD::get_singleton()->get_cache(sky_reproject.shader_rd, 0, u_new, u_history, u_dest, u_layer, u_new_depth, u_depth_history, u_depth_dest);

	RENDER_TIMESTAMP("Sky Half Res Resolve");
	RD::ComputeListID compute_list = RD::get_singleton()->compute_list_begin();
	RD::get_singleton()->compute_list_bind_compute_pipeline(compute_list, sky_reproject.pipeline);
	RD::get_singleton()->compute_list_bind_uniform_set(compute_list, uniform_set, 0);
	RD::get_singleton()->compute_list_set_push_constant(compute_list, &pc, sizeof(PushConstant));
	RD::get_singleton()->compute_list_dispatch_threads(compute_list, size.x, size.y, 1);
	RD::get_singleton()->compute_list_end();

	// The output. A temporal upscaler (FSR2, MetalFX temporal, DLSS) is told the jitter and takes its input as
	// jittered, so for it the accumulation is read at this frame's jitter: the jittered view sees at NDC x what the
	// unjittered one sees at x - jitter.x (sky.glsl: view.x = (ndc.x + P[2][0]) / P[0][0]), half that in uv; y
	// likewise. The TAA resolve (taa_resolve.glsl) keeps jittered frames as they are, so under it the sky goes out
	// unjittered: the same image every frame, as sharp as without TAA (read at the jitter, TAA averaged the shifts
	// into a blur of its own).
	const RSE::ViewportScaling3DMode scaling = p_render_buffers->get_scaling_3d_mode();
	const bool upscaler = RSE::scaling_3d_mode_type(scaling) == RSE::VIEWPORT_SCALING_3D_TYPE_TEMPORAL;
	// The sky draw reads it so itself, where the sky shows (sky.glsl, half_res_jitter): a pass over the whole screen would
	// filter the hidden sky too. Kept at half the screen's resolution, it is filtered at its own size here first.
	state->output_jitter = upscaler ? Vector2(-0.5f * jitter.x, -0.5f * jitter.y) : Vector2();
	state->resampled = divisor > 1 && state->output_jitter != Vector2();
	if (state->resampled) {
		pc.resample = 1.0f;
		pc.jitter_uv[0] = state->output_jitter.x;
		pc.jitter_uv[1] = state->output_jitter.y;
		state->output_jitter = Vector2();
		RID out_tex = p_render_buffers->create_texture(RB_SCOPE_SKY, RB_REPROJECT_OUT, RD::DATA_FORMAT_R16G16B16A16_SFLOAT, resolve_usage, RD::TEXTURE_SAMPLES_1, size);
		RD::Uniform u_acc(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 1, Vector<RID>({ sampler, acc_tex }));
		RD::Uniform u_out(RD::UNIFORM_TYPE_IMAGE, 2, out_tex);
		RID resample_set = UniformSetCacheRD::get_singleton()->get_cache(sky_reproject.shader_rd, 0, u_new, u_acc, u_out, u_layer, u_new_depth, u_depth_history, u_depth_dest);
		RD::ComputeListID resample_list = RD::get_singleton()->compute_list_begin();
		RD::get_singleton()->compute_list_bind_compute_pipeline(resample_list, sky_reproject.pipeline);
		RD::get_singleton()->compute_list_bind_uniform_set(resample_list, resample_set, 0);
		RD::get_singleton()->compute_list_set_push_constant(resample_list, &pc, sizeof(PushConstant));
		RD::get_singleton()->compute_list_dispatch_threads(resample_list, size.x, size.y, 1);
		RD::get_singleton()->compute_list_end();
	}

	state->prev_orientation = p_orientation;
	state->prev_projection = unjittered;
	state->prev_luminance = p_luminance_multiplier;
	state->valid = !drawn_empty; // The first clouds start a history of their own.
}

bool SkyRD::_alternate_frames_enabled() const {
	static const String env = OS::get_singleton()->get_environment("RD_SKY_ALTERNATE");
	return env.is_empty() ? GLOBAL_GET_CACHED(bool, "rendering/environment/sky/alternate_frames") : env.to_int() != 0;
}

bool SkyRD::_skip_hidden_enabled() const {
	static const String env = OS::get_singleton()->get_environment("RD_SKY_SKIP_HIDDEN");
	const bool on = env.is_empty() ? GLOBAL_GET_CACHED(bool, "rendering/environment/sky/skip_hidden") : env.to_int() != 0;
	// What is not drawn is marked by a negative alpha, which only a float format holds.
	return on && (texture_format == RD::DATA_FORMAT_R16G16B16A16_SFLOAT || texture_format == RD::DATA_FORMAT_R32G32B32A32_SFLOAT);
}

void SkyRD::update_hidden_mask(Ref<RenderSceneBuffersRD> p_render_buffers, RID p_depth) {
	// Unreal's volumetric cloud and Smolder (Mueller, SIGGRAPH Advances 2026) end each ray at the opaque depth, in a
	// pass after it. The sky's passes here run beside the opaque pass on the async compute queue, before the frame's
	// depth is known, and keep their pixels for many frames: so they use last frame's depth, through last frame's
	// camera, and hidden parts are drawn rarely instead of never (docs/ideas/clouds.md, "Hidden sky").
	if (p_render_buffers.is_null() || p_depth.is_null() || !p_render_buffers->has_custom_data(RB_REPROJECT_STATE)) {
		return;
	}
	Ref<SkyReprojectState> state = p_render_buffers->get_custom_data(RB_REPROJECT_STATE);
	if (state->mask_wanted == 0 || state->mask_wanted != state->frame || state->mask_frame == state->frame) {
		return;
	}
	HiddenMaskPushConstant pc = state->mask_view;
	const Size2i mask_size(Math::division_round_up(pc.size[0], HIDDEN_MASK_BLOCK), Math::division_round_up(pc.size[1], HIDDEN_MASK_BLOCK));
	const StringName names[2] = { RB_HIDDEN_MASK_0, RB_HIDDEN_MASK_1 };
	for (const StringName &name : { RB_HIDDEN_FIND, names[0], names[1] }) {
		if (p_render_buffers->has_texture(RB_SCOPE_SKY, name)) {
			const RD::TextureFormat tf = p_render_buffers->get_texture_format(RB_SCOPE_SKY, name);
			if (Size2i(tf.width, tf.height) != mask_size) {
				p_render_buffers->clear_context(RB_SCOPE_SKY); // resized: the sky's textures start again
				state->valid = false;
				return;
			}
		} else {
			state->mask_frame = 0;
		}
	}
	const uint32_t usage = RD::TEXTURE_USAGE_SAMPLING_BIT | RD::TEXTURE_USAGE_STORAGE_BIT;
	const RID find = p_render_buffers->create_texture(RB_SCOPE_SKY, RB_HIDDEN_FIND, RD::DATA_FORMAT_R8G8B8A8_UNORM, usage, RD::TEXTURE_SAMPLES_1, mask_size);
	const RID masks[2] = {
		p_render_buffers->create_texture(RB_SCOPE_SKY, names[0], RD::DATA_FORMAT_R8G8B8A8_UNORM, usage, RD::TEXTURE_SAMPLES_1, mask_size),
		p_render_buffers->create_texture(RB_SCOPE_SKY, names[1], RD::DATA_FORMAT_R8G8B8A8_UNORM, usage, RD::TEXTURE_SAMPLES_1, mask_size)
	};
	const uint32_t next = state->mask_index ^ 1;

	pc.mask_size[0] = mask_size.x;
	pc.mask_size[1] = mask_size.y;
	// The mask is laid over the screen, as the sky's own passes are. Under dynamic resolution the frame fills only the
	// top left render size of the depth.
	const Size2i source_size = p_render_buffers->get_render_size().min(Size2i(pc.size[0], pc.size[1])).maxi(1);
	pc.source_size[0] = source_size.x;
	pc.source_size[1] = source_size.y;
	if (state->mask_frame == 0 || state->mask_frame + 1 != state->frame) {
		pc.history_valid = 0;
	}

	RENDER_TIMESTAMP("Sky Hidden Mask");
	RD *rd = RD::get_singleton();
	rd->draw_command_begin_label("Sky Hidden Mask");
	const RID nearest = RendererRD::MaterialStorage::get_singleton()->sampler_rd_get_default(RSE::CANVAS_ITEM_TEXTURE_FILTER_NEAREST, RSE::CANVAS_ITEM_TEXTURE_REPEAT_DISABLED);
	const RD::Uniform u_prev(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 1, Vector<RID>({ nearest, masks[state->mask_index] }));
	UniformSetCacheRD *cache = UniformSetCacheRD::get_singleton();
	for (uint32_t step = 0; step < 2; step++) {
		const RD::Uniform u_source(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 0, Vector<RID>({ nearest, step == 0 ? p_depth : find }));
		const RD::Uniform u_dest(RD::UNIFORM_TYPE_IMAGE, 2, step == 0 ? find : masks[next]);
		pc.spread = step * state->mask_spread;
		RD::ComputeListID list = rd->compute_list_begin();
		rd->compute_list_bind_compute_pipeline(list, sky_hidden_mask.pipeline);
		rd->compute_list_bind_uniform_set(list, cache->get_cache(sky_hidden_mask.shader_rd, 0, u_source, u_prev, u_dest), 0);
		rd->compute_list_set_push_constant(list, &pc, sizeof(HiddenMaskPushConstant));
		rd->compute_list_dispatch_threads(list, mask_size.x, mask_size.y, 1);
		rd->compute_list_end();
	}
	rd->draw_command_end_label();

	state->mask_index = next;
	state->mask_frame = state->frame;
}

void SkyRD::update_res_buffers(Ref<RenderSceneBuffersRD> p_render_buffers, RID p_env, double p_time, float p_luminance_multiplier, float p_brightness_multiplier) {
	ERR_FAIL_COND(p_render_buffers.is_null());
	RendererRD::MaterialStorage *material_storage = RendererRD::MaterialStorage::get_singleton();
	ERR_FAIL_COND(p_env.is_null());

	Sky *sky = get_sky(RendererSceneRenderRD::get_singleton()->environment_get_sky(p_env));

	SkyMaterialData *material = nullptr;
	RID sky_material;

	RSE::EnvironmentBG background = RendererSceneRenderRD::get_singleton()->environment_get_background(p_env);

	if (!(background == RSE::ENV_BG_CLEAR_COLOR || background == RSE::ENV_BG_COLOR) || sky) {
		ERR_FAIL_NULL(sky);
		sky_material = sky_get_material(RendererSceneRenderRD::get_singleton()->environment_get_sky(p_env));

		if (sky_material.is_valid()) {
			material = static_cast<SkyMaterialData *>(material_storage->material_get_data(sky_material, RendererRD::MaterialStorage::SHADER_TYPE_SKY));
			if (!material || !material->shader_data->valid) {
				material = nullptr;
			}
		}

		if (!material) {
			sky_material = sky_shader.default_material;
			material = static_cast<SkyMaterialData *>(material_storage->material_get_data(sky_material, RendererRD::MaterialStorage::SHADER_TYPE_SKY));
		}
	}

	if (background == RSE::ENV_BG_CLEAR_COLOR || background == RSE::ENV_BG_COLOR) {
		sky_material = sky_scene_state.fog_material;
		material = static_cast<SkyMaterialData *>(material_storage->material_get_data(sky_material, RendererRD::MaterialStorage::SHADER_TYPE_SKY));
	}

	ERR_FAIL_NULL(material);

	SkyShaderData *shader_data = material->shader_data;
	ERR_FAIL_NULL(shader_data);

	if (!shader_data->uses_quarter_res && !shader_data->uses_half_res) {
		return;
	}

	material->set_as_used();

	const bool reproject = shader_data->uses_half_res && shader_data->uses_half_res_reprojection && sky_scene_state.view_count == 1 && sky_reproject.pipeline.is_valid();
	if (p_render_buffers->has_texture(RB_SCOPE_SKY, RB_REPROJECT_RESOLVE_0) != reproject && (reproject || shader_data->uses_half_res)) {
		// Switching between plain and reprojected half resolution: HALF_RES_COLOR reads a
		// different texture in each, so the sky's textures start again.
		p_render_buffers->clear_context(RB_SCOPE_SKY);
	}

	// Raster draws or the compute variant (async-sky.md). Their targets differ in usage (attachment or storage), so
	// the sky's textures start again when a sky switches between them.
	_sync_compute_group(shader_data);
	const SkyResMode res_mode = _res_mode(shader_data);
	perf_feature_set(PERF_SKY_COMPUTE, res_mode == SKY_RES_COMPUTE_ASYNC ? 1 : (res_mode == SKY_RES_COMPUTE ? 2 : 0));
	if (res_mode == SKY_RES_RASTER) {
		perf_feature_set(PERF_SKY_SPECIALIZED, 0);
	}
	{
		const StringName target = reproject ? (p_render_buffers->has_texture(RB_SCOPE_SKY, RB_REPROJECT_NEW_PAIR) ? RB_REPROJECT_NEW_PAIR : RB_REPROJECT_NEW) : (shader_data->uses_half_res ? RB_HALF_TEXTURE : RB_QUARTER_TEXTURE);
		if (p_render_buffers->has_texture(RB_SCOPE_SKY, target) && bool(p_render_buffers->get_texture_format(RB_SCOPE_SKY, target).usage_bits & RD::TEXTURE_USAGE_STORAGE_BIT) != (res_mode != SKY_RES_RASTER)) {
			p_render_buffers->clear_context(RB_SCOPE_SKY);
		}
	}
	const uint32_t pass_target_usage = RD::TEXTURE_USAGE_SAMPLING_BIT | (res_mode == SKY_RES_RASTER ? RD::TEXTURE_USAGE_COLOR_ATTACHMENT_BIT : RD::TEXTURE_USAGE_STORAGE_BIT);

	RENDER_TIMESTAMP("Setup Sky Resolution Buffers");
	RD::get_singleton()->draw_command_begin_label("Setup Sky Resolution Buffers");
	// On the async compute queue, everything up to the end of this function: the passes, the reprojection's resolve,
	// its copies and resample. The graph forks after their inputs and joins before the sky draw that reads them.
	if (res_mode == SKY_RES_COMPUTE_ASYNC) {
		RD::get_singleton()->set_async_compute_scope(true, res_async_scope);
	}

	Basis sky_transform = RendererSceneRenderRD::get_singleton()->environment_get_sky_orientation(p_env);
	sky_transform.invert();

	// Camera
	Projection projection = sky_scene_state.cam_projection;

	sky_transform = sky_transform * sky_scene_state.cam_transform.basis;

	if (shader_data->uses_quarter_res && !reproject) {
		_draw_quarter_res(p_render_buffers, sky, shader_data, material, p_time, projection, sky_transform, p_luminance_multiplier, p_brightness_multiplier, res_mode, false);
	}

	if (reproject) {
		// The quarter resolution pass too: it leaves out the same hidden parts.
		_reproject_half_res(p_render_buffers, sky, shader_data, material, p_time, projection, sky_transform, p_luminance_multiplier, p_brightness_multiplier, res_mode);
	} else if (shader_data->uses_half_res) {
		RENDER_TIMESTAMP("Sky Half Res");

		// Grab texture and framebuffer from cache, create if needed...
		uint32_t usage_bits = pass_target_usage;
		Size2i half_size = sky->screen_size / 2;
		RID texture = p_render_buffers->create_texture(RB_SCOPE_SKY, RB_HALF_TEXTURE, LAYER_FORMAT, usage_bits, RD::TEXTURE_SAMPLES_1, half_size);
		if (res_mode != SKY_RES_RASTER) {
			RID depth_target = p_render_buffers->create_texture(RB_SCOPE_SKY, RB_HALF_DEPTH, RD::DATA_FORMAT_R32_SFLOAT, usage_bits, RD::TEXTURE_SAMPLES_1, half_size);
			RID texture_uniform_set = sky->get_textures(SKY_TEXTURE_SET_HALF_RES, shader_data->compute_shaders[SKY_COMPUTE_VERSION_HALF_RES], p_render_buffers, shader_data->uses_radiance);
			_compute_sky(shader_data, material, SKY_COMPUTE_VERSION_HALF_RES, texture_uniform_set, texture, depth_target, half_size, p_time, projection, sky_transform, sky_scene_state.cam_transform.origin, p_luminance_multiplier, p_brightness_multiplier);
			if (res_mode == SKY_RES_COMPUTE_ASYNC) {
				RD::get_singleton()->set_async_compute_scope(false, res_async_scope);
			}
			RD::get_singleton()->draw_command_end_label();
			return;
		}
		RID framebuffer;
		if (sky_scene_state.view_count > 1) {
			framebuffer = FramebufferCacheRD::get_singleton()->get_cache_multiview(sky_scene_state.view_count, texture);
		} else {
			// The half-res variant also writes REPROJECTION_DEPTH (sky.glsl), unused here: a target for it all the same.
			RID depth_target = p_render_buffers->create_texture(RB_SCOPE_SKY, RB_HALF_DEPTH, RD::DATA_FORMAT_R32_SFLOAT, usage_bits, RD::TEXTURE_SAMPLES_1, half_size);
			framebuffer = FramebufferCacheRD::get_singleton()->get_cache_multiview(1, texture, depth_target);
		}

		RID texture_uniform_set = sky->get_textures(SKY_TEXTURE_SET_HALF_RES, sky_shader.default_shader_rd, p_render_buffers, shader_data->uses_radiance);

		_render_layer(shader_data, material, sky_scene_state.view_count > 1 ? SKY_VERSION_HALF_RES_MULTIVIEW : SKY_VERSION_HALF_RES, framebuffer, RD::DRAW_IGNORE_COLOR_ALL, Vector<Color>(), Rect2i(), half_size, p_time, texture_uniform_set, projection, sky_transform, sky_scene_state.cam_transform.origin, p_luminance_multiplier, p_brightness_multiplier, sky->uv_border_size);
	}

	if (res_mode == SKY_RES_COMPUTE_ASYNC) {
		RD::get_singleton()->set_async_compute_scope(false, res_async_scope);
	}
	RD::get_singleton()->draw_command_end_label(); // Setup Sky resolution buffers
}

void SkyRD::draw_sky(RD::DrawListID p_draw_list, Ref<RenderSceneBuffersRD> p_render_buffers, RID p_env, RID p_fb, double p_time, float p_luminance_multiplier, float p_brightness_multiplier, float p_res_luminance_multiplier) {
	ERR_FAIL_COND(p_render_buffers.is_null());
	RendererRD::MaterialStorage *material_storage = RendererRD::MaterialStorage::get_singleton();
	ERR_FAIL_COND(p_env.is_null());

	Sky *sky = get_sky(RendererSceneRenderRD::get_singleton()->environment_get_sky(p_env));

	SkyMaterialData *material = nullptr;
	RID sky_material;

	RSE::EnvironmentBG background = RendererSceneRenderRD::get_singleton()->environment_get_background(p_env);

	if (!(background == RSE::ENV_BG_CLEAR_COLOR || background == RSE::ENV_BG_COLOR) || sky) {
		ERR_FAIL_NULL(sky);
		sky_material = sky_get_material(RendererSceneRenderRD::get_singleton()->environment_get_sky(p_env));

		if (sky_material.is_valid()) {
			material = static_cast<SkyMaterialData *>(material_storage->material_get_data(sky_material, RendererRD::MaterialStorage::SHADER_TYPE_SKY));
			if (!material || !material->shader_data->valid) {
				material = nullptr;
			}
		}

		if (!material) {
			sky_material = sky_shader.default_material;
			material = static_cast<SkyMaterialData *>(material_storage->material_get_data(sky_material, RendererRD::MaterialStorage::SHADER_TYPE_SKY));
		}
	}

	if (background == RSE::ENV_BG_CLEAR_COLOR || background == RSE::ENV_BG_COLOR) {
		sky_material = sky_scene_state.fog_material;
		material = static_cast<SkyMaterialData *>(material_storage->material_get_data(sky_material, RendererRD::MaterialStorage::SHADER_TYPE_SKY));
	}

	ERR_FAIL_NULL(material);

	SkyShaderData *shader_data = material->shader_data;
	ERR_FAIL_NULL(shader_data);

	material->set_as_used();

	Basis sky_transform = RendererSceneRenderRD::get_singleton()->environment_get_sky_orientation(p_env);
	sky_transform.invert();

	// Camera
	Projection projection = sky_scene_state.cam_projection;

	sky_transform = sky_transform * sky_scene_state.cam_transform.basis;

	PipelineCacheRD *pipeline = &shader_data->pipelines[sky_scene_state.view_count > 1 ? SKY_VERSION_BACKGROUND_MULTIVIEW : SKY_VERSION_BACKGROUND];

	RID texture_uniform_set;
	float border_size = 0.0;
	if (sky) {
		texture_uniform_set = sky->get_textures(SKY_TEXTURE_SET_BACKGROUND, sky_shader.default_shader_rd, p_render_buffers);
		border_size = sky->uv_border_size;
	} else {
		texture_uniform_set = sky_scene_state.fog_only_texture_uniform_set;
	}

	// Under a temporal upscaler the reprojected clouds are read at this frame's jitter (_reproject_half_res()).
	Vector2 half_res_jitter;
	if (p_render_buffers->has_texture(RB_SCOPE_SKY, RB_REPROJECT_RESOLVE_0) && p_render_buffers->has_custom_data(RB_REPROJECT_STATE)) {
		const Ref<SkyReprojectState> state = p_render_buffers->get_custom_data(RB_REPROJECT_STATE);
		half_res_jitter = state->output_jitter;
	}

	_render_sky(p_draw_list, p_time, pipeline->get_render_pipeline(RD::INVALID_ID, RD::get_singleton()->framebuffer_get_format(p_fb), false, RD::get_singleton()->draw_list_get_current_pass()), material->uniform_set, texture_uniform_set, projection, sky_transform, sky_scene_state.cam_transform.origin, p_luminance_multiplier, p_brightness_multiplier, border_size, p_res_luminance_multiplier, p_render_buffers->get_base_data_format() == RD::DATA_FORMAT_B10G11R11_UFLOAT_PACK32, half_res_jitter);
}

void SkyRD::invalidate_sky(Sky *p_sky) {
	if (!p_sky->dirty) {
		p_sky->dirty = true;
		p_sky->dirty_list = dirty_sky_list;
		dirty_sky_list = p_sky;
	}
}

void SkyRD::update_dirty_skys() {
	bool use_raster_effect = RendererRD::CopyEffects::get_singleton()->get_raster_effects().has_flag(RendererRD::CopyEffects::RASTER_EFFECT_OCTMAP);
	Sky *sky = dirty_sky_list;

	while (sky) {
		//update sky configuration if texture is missing

		// TODO See if we can move this into `update_radiance_buffers` and remove our dirty_sky logic.
		// As this is basically a duplicate of the logic in reflection probes we could move this logic
		// into RenderSceneBuffersRD and use that from both places.
		if (sky->radiance.is_null()) {
			int mipmaps = Image::get_image_required_mipmaps(sky->radiance_size, sky->radiance_size, Image::FORMAT_RGBAH) + 1;

			int layers = roughness_layers;
			bool use_realtime = sky->mode == RSE::SKY_MODE_REALTIME || sky->internal_mode == RSE::SKY_MODE_REALTIME;
			if (use_realtime) {
				layers = Sky::REAL_TIME_ROUGHNESS_LAYERS;
			}

			if (sky_use_octmap_array) {
				mipmaps -= 2; //  reduce the number of mipmaps to keep the border size reasonable.
				// Double size to approximate texel density of cubemaps + add border for proper filtering/mipmapping.
				uint32_t padding_pixels = (1 << (mipmaps - 1));
				uint32_t w = sky->radiance_size * 2 + padding_pixels * 2;
				uint32_t h = w;
				sky->uv_border_size = float(padding_pixels) / float(w);

				// Array (higher quality, more memory).
				RD::TextureFormat tf;
				tf.array_layers = layers;
				tf.format = texture_format;
				tf.texture_type = RD::TEXTURE_TYPE_2D_ARRAY;
				tf.mipmaps = mipmaps;
				tf.width = w;
				tf.height = h;
				tf.usage_bits = RD::TEXTURE_USAGE_COLOR_ATTACHMENT_BIT | RD::TEXTURE_USAGE_SAMPLING_BIT;
				if (!use_raster_effect) {
					tf.usage_bits |= RD::TEXTURE_USAGE_STORAGE_BIT;
				}

				sky->radiance = RD::get_singleton()->texture_create(tf, RD::TextureView());

				// Create view into the first layer slice for user shaders.
				sky->radiance_first_layer_slice = RD::get_singleton()->texture_create_shared_from_slice(RD::TextureView(), sky->radiance, 0, 0, mipmaps, RD::TEXTURE_SLICE_2D, 1);
				RD::get_singleton()->set_resource_name(sky->radiance_first_layer_slice, "Sky Radiance First Layer Slice");

				sky->reflection.update_reflection_data(w, mipmaps, true, sky->radiance, 0, use_realtime, roughness_layers, texture_format, sky->uv_border_size);
			} else {
				// Double size to approximate texel density of cubemaps + add border for proper filtering/mipmapping.
				uint32_t padding_pixels = (1 << (MIN(mipmaps, layers) - 1));
				uint32_t w = sky->radiance_size * 2 + padding_pixels * 2;
				uint32_t h = w;
				sky->uv_border_size = float(padding_pixels) / float(w);

				// Single texture (lower quality, less memory).
				RD::TextureFormat tf;
				tf.format = texture_format;
				tf.mipmaps = MIN(mipmaps, layers);
				tf.width = w;
				tf.height = h;
				tf.usage_bits = RD::TEXTURE_USAGE_COLOR_ATTACHMENT_BIT | RD::TEXTURE_USAGE_SAMPLING_BIT;
				if (!use_raster_effect) {
					tf.usage_bits |= RD::TEXTURE_USAGE_STORAGE_BIT;
				}

				sky->radiance = RD::get_singleton()->texture_create(tf, RD::TextureView());

				DEV_ASSERT(sky->radiance_first_layer_slice.is_null());

				sky->reflection.update_reflection_data(w, MIN(mipmaps, layers), false, sky->radiance, 0, use_realtime, roughness_layers, texture_format, sky->uv_border_size);
			}
		}

		sky->reflection.dirty = true;
		sky->processing_layer = 0;

		Sky *next = sky->dirty_list;
		sky->dirty_list = nullptr;
		sky->dirty = false;
		sky = next;
	}

	dirty_sky_list = nullptr;
}

RID SkyRD::sky_get_material(RID p_sky) const {
	Sky *sky = get_sky(p_sky);
	ERR_FAIL_NULL_V(sky, RID());

	return sky->material;
}

float SkyRD::sky_get_radiance_scale(RID p_sky) const {
	Sky *sky = get_sky(p_sky);
	ERR_FAIL_NULL_V(sky, 1.0);

	return sky->radiance_scale;
}

float SkyRD::sky_get_baked_exposure(RID p_sky) const {
	Sky *sky = get_sky(p_sky);
	ERR_FAIL_NULL_V(sky, 1.0);

	return sky->baked_exposure;
}

RID SkyRD::allocate_sky_rid() {
	return sky_owner.allocate_rid();
}

void SkyRD::initialize_sky_rid(RID p_rid) {
	sky_owner.initialize_rid(p_rid, Sky());
}

SkyRD::Sky *SkyRD::get_sky(RID p_sky) const {
	return sky_owner.get_or_null(p_sky);
}

void SkyRD::free_sky(RID p_sky) {
	Sky *sky = get_sky(p_sky);
	ERR_FAIL_NULL(sky);

	sky->free();
	sky_owner.free(p_sky);
}

void SkyRD::sky_set_radiance_size(RID p_sky, int p_radiance_size) {
	Sky *sky = get_sky(p_sky);
	ERR_FAIL_NULL(sky);

	if (sky->set_radiance_size(p_radiance_size)) {
		invalidate_sky(sky);
	}
}

int SkyRD::sky_get_radiance_size(RID p_sky) const {
	Sky *sky = get_sky(p_sky);
	ERR_FAIL_NULL_V(sky, 0);

	return sky->get_radiance_size();
}

void SkyRD::sky_set_reprojection_layer(RID p_sky, const Vector3 &p_drift, float p_height) {
	Sky *sky = get_sky(p_sky);
	ERR_FAIL_NULL(sky);
	sky->reprojection_drift = p_drift;
	sky->reprojection_height = p_height;
}

void SkyRD::sky_set_mode(RID p_sky, RSE::SkyMode p_mode) {
	Sky *sky = get_sky(p_sky);
	ERR_FAIL_NULL(sky);

	if (sky->set_mode(p_mode)) {
		invalidate_sky(sky);
	}
}

void SkyRD::sky_set_material(RID p_sky, RID p_material) {
	Sky *sky = get_sky(p_sky);
	ERR_FAIL_NULL(sky);

	if (sky->set_material(p_material)) {
		invalidate_sky(sky);
	}
}

Ref<Image> SkyRD::sky_bake_panorama(RID p_sky, float p_energy, bool p_bake_irradiance, const Size2i &p_size) {
	Sky *sky = get_sky(p_sky);
	ERR_FAIL_NULL_V(sky, Ref<Image>());

	update_dirty_skys();

	// The map holds the sky times the exposure it was drawn under (baked_exposure, see update_radiance_buffers()):
	// the panorama is the sky's own radiance, so the exposure is taken back out. At 1 (no physical units, no
	// exposure multiplier) nothing changes; under a night's x1e5 exposure the map's values were that much too bright
	// for anything reading them as radiance (water lit by its sky, the lightmapper's environment).
	return sky->bake_panorama(p_energy / MAX(sky->baked_exposure, 1e-30f), p_bake_irradiance ? roughness_layers : 0, p_size);
}

void SkyRD::sky_bake_panorama_async(RID p_sky, float p_energy, bool p_bake_irradiance, const Size2i &p_size, const Callable &p_callback) {
	Sky *sky = get_sky(p_sky);
	if (!sky) {
		MessageQueue::get_main_singleton()->push_callable(p_callback, Ref<Image>());
		ERR_FAIL_MSG("Invalid sky.");
	}

	update_dirty_skys();

	sky->bake_panorama_async(p_energy / MAX(sky->baked_exposure, 1e-30f), p_bake_irradiance ? roughness_layers : 0, p_size, p_callback); // (as sky_bake_panorama())
}

RID SkyRD::sky_get_radiance_texture_rd(RID p_sky) const {
	Sky *sky = get_sky(p_sky);
	ERR_FAIL_NULL_V(sky, RID());

	return sky->radiance;
}

RID SkyRD::sky_get_radiance_2d_texture_rd(RID p_sky) const {
	Sky *sky = get_sky(p_sky);
	ERR_FAIL_NULL_V(sky, RID());

	// High-quality skies store radiance as a 2D array; expose the layer-0 slice
	// so consumers binding a texture2D get a matching texture type. Low-quality
	// skies already use a plain 2D texture.
	return sky->radiance_first_layer_slice.is_valid() ? sky->radiance_first_layer_slice : sky->radiance;
}

float SkyRD::sky_get_uv_border_size(RID p_sky) {
	Sky *sky = get_sky(p_sky);
	ERR_FAIL_NULL_V(sky, 1.0);

	return sky->uv_border_size;
}
