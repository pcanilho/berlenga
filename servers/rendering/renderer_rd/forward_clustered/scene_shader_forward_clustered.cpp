/**************************************************************************/
/*  scene_shader_forward_clustered.cpp                                    */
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

#include "scene_shader_forward_clustered.h"

#include "core/config/project_settings.h"
#include "core/io/file_access.h"
#include "core/math/math_defs.h"
#include "core/os/os.h"
#include "servers/rendering/renderer_rd/forward_clustered/render_forward_clustered.h"
#include "servers/rendering/renderer_rd/forward_clustered/scene_shader_raytracing.h"
#include "servers/rendering/renderer_rd/renderer_compositor_rd.h"
#include "servers/rendering/renderer_rd/storage_rd/material_storage.h"
#include "servers/rendering/renderer_rd/storage_rd/mesh_storage.h"
#include "servers/rendering/shader_types.h"

using namespace RendererSceneRenderImplementation;

void SceneShaderForwardClustered::ShaderData::_add_displacement_defines(Vector<String> &r_defines) const {
	if (declares_displacement_max) {
		r_defines.push_back("#define DISPLACEMENT_MAX_USED\n");
	}
}

void SceneShaderForwardClustered::ShaderData::set_code(const String &p_code) {
	//compile

	// First: a pipeline of the old code may still be compiling in the background, from the version and the modes set below.
	pipeline_hash_map.clear_pipelines();
	_free_compute_raster(); // Its workers read the code; compiled again on the next draw that asks.

	code = p_code;
	ubo_size = 0;
	uniforms.clear();
	_clear_vertex_input_mask_cache();

	if (code.is_empty()) {
		return; //just invalid, but no error
	}

	ShaderCompiler::GeneratedCode gen_code;

	blend_mode = BLEND_MODE_MIX;
	depth_test_disabledi = 0;
	depth_test_invertedi = 0;
	alpha_antialiasing_mode = ALPHA_ANTIALIASING_OFF;
	int cull_modei = RSE::CULL_MODE_BACK;

	uses_point_size = false;
	uses_alpha = false;
	uses_alpha_clip = false;
	uses_alpha_antialiasing = false;
	uses_blend_alpha = false;
	uses_depth_prepass_alpha = false;
	uses_alpha_motion_vectors = false;
	rt_force_opaque = false;
	rt_force_transparent = false;
	hair_strands = false;
	rt_position_raster_only = false;
	uses_discard = false;
	rt_opacity_albedo = false;
	rt_thin_caster = false;
	thin_shadow_caster = false;
	uses_roughness = false;
	uses_normal = false;
	uses_tangent = false;
	writes_tangent = false;
	uses_normal_map = false;
	uses_bent_normal_map = false;
	uses_msdf = false;
	uses_vertex_color = false;
	uses_instance_custom = false;
	wireframe = false;

	unshaded = false;
	shadows_disabled = false;
	fog_disabled = false;
	uses_vertex = false;
	uses_position = false;
	uses_sss = false;
	uses_transmittance = false;
	uses_time = false;
	uses_previous_vertex = false;
	writes_modelview_or_projection = false;
	uses_world_coordinates = false;
	uses_particle_trails = false;
	uses_z_clip_scale = false;
	writes_depth = false;
	billboard = RenderingBillboard::Settings();
	rt_capture = RTVertexCapture::ShaderTraits();

	int depth_drawi = DEPTH_DRAW_OPAQUE;
	int diffuse_modei = DIFFUSE_LAMBERT;
	int specular_modei = SPECULAR_SCHLICK_GGX;
	int billboard_modei = RenderingBillboard::MODE_DISABLED;
	int rt_vertexi = RTVertexCapture::OVERRIDE_AUTO;
	int rt_blasi = RSE::RT_BLAS_UPDATE_AUTO;

	int stencil_readi = 0;
	int stencil_writei = 0;
	int stencil_write_depth_faili = 0;
	int stencil_comparei = STENCIL_COMPARE_ALWAYS;
	int stencil_referencei = -1;
	bool uses_scene_depth = false;

	ShaderCompiler::IdentifierActions actions;
	actions.entry_point_stages["vertex"] = ShaderCompiler::STAGE_VERTEX;
	actions.entry_point_stages["fragment"] = ShaderCompiler::STAGE_FRAGMENT;
	actions.entry_point_stages["light"] = ShaderCompiler::STAGE_FRAGMENT;

	actions.render_mode_values["blend_add"] = Pair<int *, int>(&blend_mode, BLEND_MODE_ADD);
	actions.render_mode_values["blend_mix"] = Pair<int *, int>(&blend_mode, BLEND_MODE_MIX);
	actions.render_mode_values["blend_sub"] = Pair<int *, int>(&blend_mode, BLEND_MODE_SUB);
	actions.render_mode_values["blend_mul"] = Pair<int *, int>(&blend_mode, BLEND_MODE_MUL);
	actions.render_mode_values["blend_premul_alpha"] = Pair<int *, int>(&blend_mode, BLEND_MODE_PREMULTIPLIED_ALPHA);
	actions.render_mode_values["blend_oit"] = Pair<int *, int>(&blend_mode, BLEND_MODE_OIT);

	actions.render_mode_values["alpha_to_coverage"] = Pair<int *, int>(&alpha_antialiasing_mode, ALPHA_ANTIALIASING_ALPHA_TO_COVERAGE);
	actions.render_mode_values["alpha_to_coverage_and_one"] = Pair<int *, int>(&alpha_antialiasing_mode, ALPHA_ANTIALIASING_ALPHA_TO_COVERAGE_AND_TO_ONE);

	actions.render_mode_values["depth_draw_never"] = Pair<int *, int>(&depth_drawi, DEPTH_DRAW_DISABLED);
	actions.render_mode_values["depth_draw_opaque"] = Pair<int *, int>(&depth_drawi, DEPTH_DRAW_OPAQUE);
	actions.render_mode_values["depth_draw_always"] = Pair<int *, int>(&depth_drawi, DEPTH_DRAW_ALWAYS);

	actions.render_mode_values["depth_test_disabled"] = Pair<int *, int>(&depth_test_disabledi, 1);
	actions.render_mode_values["depth_test_inverted"] = Pair<int *, int>(&depth_test_invertedi, 1);

	actions.render_mode_values["cull_disabled"] = Pair<int *, int>(&cull_modei, RSE::CULL_MODE_DISABLED);
	actions.render_mode_values["cull_front"] = Pair<int *, int>(&cull_modei, RSE::CULL_MODE_FRONT);
	actions.render_mode_values["cull_back"] = Pair<int *, int>(&cull_modei, RSE::CULL_MODE_BACK);

	actions.render_mode_values["diffuse_lambert"] = Pair<int *, int>(&diffuse_modei, DIFFUSE_LAMBERT);
	actions.render_mode_values["diffuse_burley"] = Pair<int *, int>(&diffuse_modei, DIFFUSE_BURLEY);
	actions.render_mode_values["diffuse_lambert_wrap"] = Pair<int *, int>(&diffuse_modei, DIFFUSE_LAMBERT_WRAP);
	actions.render_mode_values["diffuse_toon"] = Pair<int *, int>(&diffuse_modei, DIFFUSE_TOON);

	actions.render_mode_values["specular_schlick_ggx"] = Pair<int *, int>(&specular_modei, SPECULAR_SCHLICK_GGX);
	actions.render_mode_values["specular_toon"] = Pair<int *, int>(&specular_modei, SPECULAR_TOON);
	actions.render_mode_values["specular_disabled"] = Pair<int *, int>(&specular_modei, SPECULAR_DISABLED);

	actions.render_mode_flags["unshaded"] = &unshaded;
	actions.render_mode_flags["shadows_disabled"] = &shadows_disabled;
	actions.render_mode_flags["fog_disabled"] = &fog_disabled;
	actions.render_mode_flags["wireframe"] = &wireframe;
	actions.render_mode_flags["particle_trails"] = &uses_particle_trails;
	actions.render_mode_flags["world_vertex_coords"] = &uses_world_coordinates;

	actions.render_mode_values["billboard"] = Pair<int *, int>(&billboard_modei, RenderingBillboard::MODE_ENABLED);
	actions.render_mode_values["billboard_y"] = Pair<int *, int>(&billboard_modei, RenderingBillboard::MODE_FIXED_Y);
	actions.render_mode_values["billboard_particles"] = Pair<int *, int>(&billboard_modei, RenderingBillboard::MODE_PARTICLES);
	actions.render_mode_flags["billboard_keep_scale"] = &billboard.keep_scale;
	actions.render_mode_flags["fixed_size"] = &billboard.fixed_size;

	actions.render_mode_values["rt_vertex_auto"] = Pair<int *, int>(&rt_vertexi, RTVertexCapture::OVERRIDE_AUTO);
	actions.render_mode_values["rt_vertex_dynamic"] = Pair<int *, int>(&rt_vertexi, RTVertexCapture::OVERRIDE_DYNAMIC);
	actions.render_mode_values["rt_vertex_static"] = Pair<int *, int>(&rt_vertexi, RTVertexCapture::OVERRIDE_STATIC);
	actions.render_mode_values["rt_vertex_frozen"] = Pair<int *, int>(&rt_vertexi, RTVertexCapture::OVERRIDE_FROZEN);
	actions.render_mode_flags["rt_vertex_far_rest"] = &rt_capture.far_rest;
	actions.render_mode_flags["rt_vertex_far_rigid"] = &rt_capture.far_rigid;
	actions.render_mode_flags["rt_vertex_hit_no_inputs"] = &rt_capture.hit_no_inputs;
	actions.usage_flag_pointers["RT_KEEP_0"] = &rt_capture.keeps_values;
	actions.render_mode_flags["rt_vertex_rest_variants"] = &rt_capture.rest_variants;
	actions.render_mode_flags["rt_opacity_albedo"] = &rt_opacity_albedo;
	actions.render_mode_flags["rt_thin_caster"] = &rt_thin_caster;
	actions.render_mode_flags["thin_shadow_caster"] = &thin_shadow_caster;
	actions.render_mode_values["rt_blas_auto"] = Pair<int *, int>(&rt_blasi, RSE::RT_BLAS_UPDATE_AUTO);
	actions.render_mode_values["rt_blas_refit"] = Pair<int *, int>(&rt_blasi, RSE::RT_BLAS_UPDATE_REFIT);
	actions.render_mode_values["rt_blas_rebuild"] = Pair<int *, int>(&rt_blasi, RSE::RT_BLAS_UPDATE_REBUILD);

	actions.usage_flag_pointers["ALPHA"] = &uses_alpha;
	actions.usage_flag_pointers["ALPHA_SCISSOR_THRESHOLD"] = &uses_alpha_clip;
	actions.usage_flag_pointers["ALPHA_HASH_SCALE"] = &uses_alpha_clip;
	actions.usage_flag_pointers["ALPHA_ANTIALIASING_EDGE"] = &uses_alpha_antialiasing;
	actions.usage_flag_pointers["ALPHA_TEXTURE_COORDINATE"] = &uses_alpha_antialiasing;
	actions.render_mode_flags["depth_prepass_alpha"] = &uses_depth_prepass_alpha;
	actions.render_mode_flags["alpha_motion_vectors"] = &uses_alpha_motion_vectors;
	actions.render_mode_flags["rt_force_opaque"] = &rt_force_opaque;
	actions.render_mode_flags["rt_force_transparent"] = &rt_force_transparent;
	actions.render_mode_flags["hair_strands"] = &hair_strands;
	actions.render_mode_flags["rt_position_raster_only"] = &rt_position_raster_only;

	actions.usage_flag_pointers["SSS_STRENGTH"] = &uses_sss;
	actions.usage_flag_pointers["SSS_TRANSMITTANCE_DEPTH"] = &uses_transmittance;

	actions.usage_flag_pointers["DISCARD"] = &uses_discard;
	actions.usage_flag_pointers["SCENE_DEPTH"] = &uses_scene_depth;
	actions.usage_flag_pointers["TIME"] = &uses_time;
	actions.usage_flag_pointers["PREVIOUS_VERTEX"] = &uses_previous_vertex;
	actions.usage_flag_pointers["DEPTH"] = &writes_depth;
	actions.usage_flag_pointers["ROUGHNESS"] = &uses_roughness;
	actions.usage_flag_pointers["NORMAL"] = &uses_normal;
	actions.usage_flag_pointers["NORMAL_MAP"] = &uses_normal_map;
	actions.usage_flag_pointers["BENT_NORMAL_MAP"] = &uses_bent_normal_map;
	actions.usage_flag_pointers["msdf_pixel_range"] = &uses_msdf;
	actions.usage_flag_pointers["COLOR"] = &uses_vertex_color;
	actions.usage_flag_pointers["INSTANCE_CUSTOM"] = &uses_instance_custom;

	actions.usage_flag_pointers["POINT_SIZE"] = &uses_point_size;
	actions.usage_flag_pointers["POINT_COORD"] = &uses_point_size;

	actions.usage_flag_pointers["TANGENT"] = &uses_tangent;
	actions.usage_flag_pointers["BINORMAL"] = &uses_tangent;
	actions.usage_flag_pointers["ANISOTROPY"] = &uses_tangent;
	actions.usage_flag_pointers["ANISOTROPY_FLOW"] = &uses_tangent;

	bool writes_modelview = false;
	bool writes_projection = false;
	actions.write_flag_pointers["MODELVIEW_MATRIX"] = &writes_modelview;
	actions.write_flag_pointers["PROJECTION_MATRIX"] = &writes_projection;
	actions.write_flag_pointers["VERTEX"] = &uses_vertex;
	// A displacement moves the traced point as VERTEX does: the path tracer captures it.
	bool writes_displacement = false;
	actions.write_flag_pointers["DISPLACEMENT"] = &writes_displacement;
	actions.write_flag_pointers["POSITION"] = &uses_position;
	actions.write_flag_pointers["TANGENT"] = &writes_tangent;
	actions.write_flag_pointers["BINORMAL"] = &writes_tangent;
	actions.write_flag_pointers["Z_CLIP_SCALE"] = &uses_z_clip_scale;
	// Read-only outside vertex(), so any write is a vertex() output the path tracer's hit keeps.
	bool writes_vertex_attributes = false;
	actions.write_flag_pointers["UV"] = &writes_vertex_attributes;
	actions.write_flag_pointers["UV2"] = &writes_vertex_attributes;
	actions.write_flag_pointers["COLOR"] = &writes_vertex_attributes;

	actions.stencil_mode_values["read"] = Pair<int *, int>(&stencil_readi, STENCIL_FLAG_READ);
	actions.stencil_mode_values["write"] = Pair<int *, int>(&stencil_writei, STENCIL_FLAG_WRITE);
	actions.stencil_mode_values["write_depth_fail"] = Pair<int *, int>(&stencil_write_depth_faili, STENCIL_FLAG_WRITE_DEPTH_FAIL);

	actions.stencil_mode_values["compare_less"] = Pair<int *, int>(&stencil_comparei, STENCIL_COMPARE_LESS);
	actions.stencil_mode_values["compare_equal"] = Pair<int *, int>(&stencil_comparei, STENCIL_COMPARE_EQUAL);
	actions.stencil_mode_values["compare_less_or_equal"] = Pair<int *, int>(&stencil_comparei, STENCIL_COMPARE_LESS_OR_EQUAL);
	actions.stencil_mode_values["compare_greater"] = Pair<int *, int>(&stencil_comparei, STENCIL_COMPARE_GREATER);
	actions.stencil_mode_values["compare_not_equal"] = Pair<int *, int>(&stencil_comparei, STENCIL_COMPARE_NOT_EQUAL);
	actions.stencil_mode_values["compare_greater_or_equal"] = Pair<int *, int>(&stencil_comparei, STENCIL_COMPARE_GREATER_OR_EQUAL);
	actions.stencil_mode_values["compare_always"] = Pair<int *, int>(&stencil_comparei, STENCIL_COMPARE_ALWAYS);

	actions.stencil_reference = &stencil_referencei;

	actions.uniforms = &uniforms;

	Error err = OK;
	{
		MutexLock lock(SceneShaderForwardClustered::compiler_mutex);
		err = SceneShaderForwardClustered::singleton->compiler.compile(RSE::SHADER_SPATIAL, code, &actions, path, gen_code);
	}

	if (err != OK) {
		if (version.is_valid()) {
			SceneShaderForwardClustered::singleton->shader.version_free(version);
			version = RID();
		}
		ERR_FAIL_MSG("Shader compilation failed.");
	}

	discard_only_camera_cutout = uses_discard && RendererRD::MaterialStorage::shader_discards_only_for_camera_cutout(code);
	discard_only_bake_or_cutout = uses_discard && (discard_only_camera_cutout || SceneShaderRaytracing::discards_only_raster_passes(code));
	has_camera_cutout = code.contains("bool camera_cutout_discard(");
	has_water_light = code.contains("vec3 water_light(vec3 p_world");

	if (version.is_null()) {
		version = SceneShaderForwardClustered::singleton->shader.version_create(false);
	}

	depth_draw = DepthDraw(depth_drawi);
	diffuse_mode = DiffuseMode(diffuse_modei);
	if (diffuse_mode == DIFFUSE_BURLEY && bool(GLOBAL_GET("rendering/shading/overrides/force_lambert_over_burley"))) {
		diffuse_mode = DIFFUSE_LAMBERT;
	}
	specular_mode = SpecularMode(specular_modei);
	billboard.mode = RenderingBillboard::Mode(billboard_modei);
	rt_capture.override_mode = RTVertexCapture::ShaderOverride(rt_vertexi);
	rt_blas_update = RSE::RTBlasUpdate(rt_blasi);
	// A displacing shader moves vertices: depth and shadow passes must run it too.
	uses_vertex = uses_vertex || writes_displacement;
	rt_capture.writes_vertex = uses_vertex;
	rt_capture.displaces = writes_displacement;
	// A plain float uniform displacement_max: the material's bound on its DISPLACEMENT (fades and stops the dicing).
	const ShaderLanguage::ShaderNode::Uniform *displacement_bound = uniforms.getptr(SNAME("displacement_max"));
	declares_displacement_max = writes_displacement && displacement_bound && displacement_bound->type == ShaderLanguage::TYPE_FLOAT &&
			displacement_bound->array_size == 0 && displacement_bound->scope == ShaderLanguage::ShaderNode::Uniform::SCOPE_LOCAL;
	writes_modelview_or_projection = writes_modelview || writes_projection;
	mesh_bound_cull_safe = !uses_position && !writes_modelview_or_projection && !uses_particle_trails && !billboard.is_camera_dependent() && !uses_z_clip_scale;
	mesh_cull_safe = mesh_bound_cull_safe && !uses_vertex;
	rt_capture.writes_modelview = writes_modelview;
	rt_capture.particle_trails = uses_particle_trails;
	rt_capture.keeps_vertex_outputs = (gen_code.uses_vertex_varyings || writes_vertex_attributes) && !rt_capture.hit_no_inputs;
	rt_capture.far_rest = rt_capture.far_rest || rt_capture.far_rigid; // Rigid is a far rest without the cage.
	if (depth_test_disabledi) {
		depth_test = DEPTH_TEST_DISABLED;
	} else if (depth_test_invertedi) {
		depth_test = DEPTH_TEST_ENABLED_INVERTED;
	} else {
		depth_test = DEPTH_TEST_ENABLED;
	}
	cull_mode = RSE::CullMode(cull_modei);
	uses_screen_texture_mipmaps = gen_code.uses_screen_texture_mipmaps;
	uses_screen_texture = gen_code.uses_screen_texture;
	uses_bake_output = code.contains("BAKE_OUTPUT");
	uses_depth_texture = gen_code.uses_depth_texture || uses_scene_depth;
	uses_normal_texture = gen_code.uses_normal_roughness_texture;
	uses_vertex_time = gen_code.uses_vertex_time;
	uses_vertex_previous_frame = gen_code.uses_vertex_previous_frame;
	uses_fragment_time = gen_code.uses_fragment_time;
	set_shadow_inputs(gen_code, code, !mesh_cull_safe, (uses_discard && !discard_only_camera_cutout) || uses_alpha_clip || uses_alpha);
	if (declares_displacement_max) {
		// The vertex template lowers the relief near the main camera (displacement_fade()), whatever vertex() reads.
		shadow_inputs.insert(SNAME("MAIN_CAM_INV_VIEW_MATRIX"));
	}
	uses_normal |= uses_normal_map;
	uses_normal |= uses_bent_normal_map;
	uses_tangent |= uses_normal_map;
	uses_tangent |= uses_bent_normal_map;

	stencil_enabled = stencil_referencei != -1;
	stencil_flags = stencil_readi | stencil_writei | stencil_write_depth_faili;
	stencil_compare = StencilCompare(stencil_comparei);
	stencil_reference = stencil_referencei;
	mesh_bound_hiz_safe = mesh_bound_cull_safe && depth_test == DEPTH_TEST_ENABLED && !writes_depth && !stencil_enabled;
	mesh_hiz_safe = mesh_cull_safe && mesh_bound_hiz_safe;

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
	if (gen_code.uses_screen_texture) {
		// The two-layer peel passes keep only screen-reading surfaces (see SCENE_DATA_FLAGS_PEEL_*).
		gen_code.defines.push_back("#define SCREEN_TEXTURE_USED\n");
	}
	_add_displacement_defines(gen_code.defines);
	SceneShaderForwardClustered::singleton->shader.version_set_code(version, gen_code.code, gen_code.uniforms, gen_code.stage_globals[ShaderCompiler::STAGE_VERTEX], gen_code.stage_globals[ShaderCompiler::STAGE_FRAGMENT], gen_code.defines);

	ubo_size = gen_code.uniform_total_size;
	ubo_offsets = gen_code.uniform_offsets;
	texture_uniforms = gen_code.texture_uniforms;

	// If any form of Alpha Antialiasing is enabled, set the blend mode to alpha to coverage.
	if (alpha_antialiasing_mode != ALPHA_ANTIALIASING_OFF) {
		blend_mode = BLEND_MODE_ALPHA_TO_COVERAGE;
	}

	uses_blend_alpha = blend_mode_uses_blend_alpha(BlendMode(blend_mode));

	Vector<String> state_defines;
	_add_displacement_defines(state_defines);
	SceneShaderForwardClustered::singleton->instance_state_pass.compile(instance_state, code, path, ubo_size, texture_uniforms.size(), state_defines);
	_free_visibility_resolve(); // recompiled on the next resolve draw
}

void SceneShaderForwardClustered::ShaderData::set_code_rt(const String &p_code_rt) {
	// No `#if defined(RT)` divergence
	if (p_code_rt.is_empty() || p_code_rt == code) {
		if (rt) {
			memdelete(rt);
			rt = nullptr;
		}
		return;
	}

	// Flag-extraction-only pass; raster pipeline state is untouched.
	int blend_modei = BLEND_MODE_MIX;
	int depth_drawi = DEPTH_DRAW_OPAQUE;
	int depth_test_disabledi_local = 0;
	int depth_test_invertedi_local = 0;
	int alpha_antialiasing_modei = ALPHA_ANTIALIASING_OFF;
	int cull_modei = RSE::CULL_MODE_BACK;

	bool local_uses_alpha = false;
	bool local_uses_alpha_clip = false;
	bool local_uses_alpha_antialiasing = false;
	bool local_uses_depth_prepass_alpha = false;
	bool local_rt_force_opaque = false;
	bool local_rt_force_transparent = false;

	ShaderCompiler::IdentifierActions actions;
	actions.entry_point_stages["vertex"] = ShaderCompiler::STAGE_VERTEX;
	actions.entry_point_stages["fragment"] = ShaderCompiler::STAGE_FRAGMENT;
	actions.entry_point_stages["light"] = ShaderCompiler::STAGE_FRAGMENT;

	// Only the inputs that influence `rt_uses_alpha_pass` / `rt_uses_depth_in_alpha_pass`.
	actions.render_mode_values["blend_add"] = Pair<int *, int>(&blend_modei, BLEND_MODE_ADD);
	actions.render_mode_values["blend_mix"] = Pair<int *, int>(&blend_modei, BLEND_MODE_MIX);
	actions.render_mode_values["blend_sub"] = Pair<int *, int>(&blend_modei, BLEND_MODE_SUB);
	actions.render_mode_values["blend_mul"] = Pair<int *, int>(&blend_modei, BLEND_MODE_MUL);
	actions.render_mode_values["blend_premul_alpha"] = Pair<int *, int>(&blend_modei, BLEND_MODE_PREMULTIPLIED_ALPHA);
	actions.render_mode_values["blend_oit"] = Pair<int *, int>(&blend_modei, BLEND_MODE_OIT);

	actions.render_mode_flags["rt_force_opaque"] = &local_rt_force_opaque;
	actions.render_mode_flags["rt_force_transparent"] = &local_rt_force_transparent;

	actions.render_mode_values["alpha_to_coverage"] = Pair<int *, int>(&alpha_antialiasing_modei, ALPHA_ANTIALIASING_ALPHA_TO_COVERAGE);
	actions.render_mode_values["alpha_to_coverage_and_one"] = Pair<int *, int>(&alpha_antialiasing_modei, ALPHA_ANTIALIASING_ALPHA_TO_COVERAGE_AND_TO_ONE);

	actions.render_mode_values["depth_draw_never"] = Pair<int *, int>(&depth_drawi, DEPTH_DRAW_DISABLED);
	actions.render_mode_values["depth_draw_opaque"] = Pair<int *, int>(&depth_drawi, DEPTH_DRAW_OPAQUE);
	actions.render_mode_values["depth_draw_always"] = Pair<int *, int>(&depth_drawi, DEPTH_DRAW_ALWAYS);

	actions.render_mode_values["depth_test_disabled"] = Pair<int *, int>(&depth_test_disabledi_local, 1);
	actions.render_mode_values["depth_test_inverted"] = Pair<int *, int>(&depth_test_invertedi_local, 1);

	actions.render_mode_values["cull_disabled"] = Pair<int *, int>(&cull_modei, RSE::CULL_MODE_DISABLED);
	actions.render_mode_values["cull_front"] = Pair<int *, int>(&cull_modei, RSE::CULL_MODE_FRONT);
	actions.render_mode_values["cull_back"] = Pair<int *, int>(&cull_modei, RSE::CULL_MODE_BACK);

	actions.render_mode_flags["depth_prepass_alpha"] = &local_uses_depth_prepass_alpha;

	// Shading mode flags the path tracer's per-instance material copy reads (render_raytracing.cpp).
	bool local_unshaded = false;
	bool local_fog_disabled = false;
	actions.render_mode_flags["unshaded"] = &local_unshaded;
	actions.render_mode_flags["fog_disabled"] = &local_fog_disabled;

	actions.usage_flag_pointers["ALPHA"] = &local_uses_alpha;
	actions.usage_flag_pointers["ALPHA_SCISSOR_THRESHOLD"] = &local_uses_alpha_clip;
	actions.usage_flag_pointers["ALPHA_HASH_SCALE"] = &local_uses_alpha_clip;
	actions.usage_flag_pointers["ALPHA_ANTIALIASING_EDGE"] = &local_uses_alpha_antialiasing;
	actions.usage_flag_pointers["ALPHA_TEXTURE_COORDINATE"] = &local_uses_alpha_antialiasing;

	bool local_uses_scene_depth = false;
	actions.usage_flag_pointers["SCENE_DEPTH"] = &local_uses_scene_depth;

	HashMap<StringName, ShaderLanguage::ShaderNode::Uniform> rt_uniform_sink;
	actions.uniforms = &rt_uniform_sink;

	ShaderCompiler::GeneratedCode rt_gen_code;
	Error err = OK;
	{
		MutexLock lock(SceneShaderForwardClustered::compiler_mutex);
		err = SceneShaderForwardClustered::singleton->compiler.compile(RSE::SHADER_SPATIAL, p_code_rt, &actions, path, rt_gen_code);
	}

	if (err != OK) {
		// RT compile failed: drop any prior divergence -> fall back to raster.
		if (rt) {
			memdelete(rt);
			rt = nullptr;
		}
		WARN_PRINT(vformat("Forward Clustered: RT-variant classification compile failed for shader %s. Falling back to raster-side flags for ray-tracing routing.", path.is_empty() ? String("<inline>") : path));
		return;
	}

	if (alpha_antialiasing_modei != ALPHA_ANTIALIASING_OFF) {
		blend_modei = BLEND_MODE_ALPHA_TO_COVERAGE;
	}

	if (!rt) {
		rt = memnew(RTClassification);
	}
	rt->code = p_code_rt;
	rt->blend_mode = blend_modei;
	rt->alpha_antialiasing_mode = alpha_antialiasing_modei;
	rt->depth_draw = DepthDraw(depth_drawi);
	rt->cull_mode = RSE::CullMode(cull_modei);
	if (depth_test_disabledi_local) {
		rt->depth_test = DEPTH_TEST_DISABLED;
	} else if (depth_test_invertedi_local) {
		rt->depth_test = DEPTH_TEST_ENABLED_INVERTED;
	} else {
		rt->depth_test = DEPTH_TEST_ENABLED;
	}

	rt->uses_alpha = local_uses_alpha;
	rt->unshaded = local_unshaded;
	rt->fog_disabled = local_fog_disabled;
	rt->uses_alpha_clip = local_uses_alpha_clip;
	rt->uses_alpha_antialiasing = local_uses_alpha_antialiasing;
	rt->uses_depth_prepass_alpha = local_uses_depth_prepass_alpha;
	rt->uses_blend_alpha = blend_mode_uses_blend_alpha(BlendMode(rt->blend_mode));
	rt->force_opaque = local_rt_force_opaque;
	rt->force_transparent = local_rt_force_transparent;

	rt->uses_screen_texture = rt_gen_code.uses_screen_texture;
	rt->uses_depth_texture = rt_gen_code.uses_depth_texture || local_uses_scene_depth;
	rt->uses_normal_texture = rt_gen_code.uses_normal_roughness_texture;
}

bool SceneShaderForwardClustered::ShaderData::requires_custom_rt_hit_group() const {
	return uses_msdf || uses_vertex_color || uses_instance_custom || has_water_light;
}

bool SceneShaderForwardClustered::ShaderData::is_animated() const {
	// instance_state() (docs/ideas/gpu-driven-plants.md) writes a state the vertex() reads every frame, from TIME or
	// not: such a material moves its vertices like one using TIME in vertex() (cached shadows redraw it).
	// A cut-out moves with TIME read in vertex() too, through a varying. The camera cut-out cuts no shadow.
	return ((uses_fragment_time || uses_vertex_time) && ((uses_discard && !discard_only_camera_cutout) || uses_alpha_clip)) || (uses_vertex_time && (uses_vertex || uses_position || writes_modelview_or_projection)) || shadow_follows_main_camera() || instance_state.valid;
}

bool SceneShaderForwardClustered::ShaderData::casts_shadows() const {
	// What the shadow passes draw: the surfaces _geometry_instance_add_surface_with_material() gives FLAG_PASS_SHADOW.
	return !uses_alpha_pass() || uses_depth_in_alpha_pass();
}

RenderingServerTypes::ShaderNativeSourceCode SceneShaderForwardClustered::ShaderData::get_native_source_code() const {
	if (version.is_valid()) {
		return SceneShaderForwardClustered::singleton->shader.version_get_native_source_code(version);
	} else {
		return RenderingServerTypes::ShaderNativeSourceCode();
	}
}

Pair<ShaderRD *, RID> SceneShaderForwardClustered::ShaderData::get_native_shader_and_version() const {
	if (version.is_valid()) {
		return { &SceneShaderForwardClustered::singleton->shader, version };
	} else {
		return {};
	}
}

uint16_t SceneShaderForwardClustered::ShaderData::_get_shader_version(PipelineVersion p_pipeline_version, uint32_t p_color_pass_flags, bool p_ubershader) const {
	uint32_t ubershader_base = p_ubershader ? ShaderVersion::SHADER_VERSION_COLOR_PASS : 0;
	switch (p_pipeline_version) {
		case PIPELINE_VERSION_DEPTH_PASS:
			if (p_color_pass_flags & PIPELINE_COLOR_PASS_FLAG_MOTION_VECTORS) {
				return SHADER_VERSION_DEPTH_PASS_MOTION + (p_ubershader ? 1 : 0);
			}
			return ShaderVersion::SHADER_VERSION_DEPTH_PASS + ubershader_base;
		case PIPELINE_VERSION_DEPTH_PASS_DP:
			return ShaderVersion::SHADER_VERSION_DEPTH_PASS_DP + ubershader_base;
		case PIPELINE_VERSION_DEPTH_PASS_WITH_NORMAL_AND_ROUGHNESS:
			if (p_color_pass_flags & PIPELINE_COLOR_PASS_FLAG_MOTION_VECTORS) {
				return SHADER_VERSION_DEPTH_PASS_WITH_NORMAL_AND_ROUGHNESS_MOTION + (p_ubershader ? 1 : 0);
			}
			return ShaderVersion::SHADER_VERSION_DEPTH_PASS_WITH_NORMAL_AND_ROUGHNESS + ubershader_base;
		case PIPELINE_VERSION_DEPTH_PASS_WITH_NORMAL_AND_ROUGHNESS_AND_VOXEL_GI:
			return ShaderVersion::SHADER_VERSION_DEPTH_PASS_WITH_NORMAL_AND_ROUGHNESS_AND_VOXEL_GI + ubershader_base;
		case PIPELINE_VERSION_DEPTH_PASS_MULTIVIEW:
			return ShaderVersion::SHADER_VERSION_DEPTH_PASS_MULTIVIEW + ubershader_base;
		case PIPELINE_VERSION_DEPTH_PASS_WITH_NORMAL_AND_ROUGHNESS_MULTIVIEW:
			return ShaderVersion::SHADER_VERSION_DEPTH_PASS_WITH_NORMAL_AND_ROUGHNESS_MULTIVIEW + ubershader_base;
		case PIPELINE_VERSION_DEPTH_PASS_WITH_NORMAL_AND_ROUGHNESS_AND_VOXEL_GI_MULTIVIEW:
			return ShaderVersion::SHADER_VERSION_DEPTH_PASS_WITH_NORMAL_AND_ROUGHNESS_AND_VOXEL_GI_MULTIVIEW + ubershader_base;
		case PIPELINE_VERSION_DEPTH_PASS_WITH_MATERIAL:
			return ShaderVersion::SHADER_VERSION_DEPTH_PASS_WITH_MATERIAL + ubershader_base;
		case PIPELINE_VERSION_DEPTH_PASS_WITH_SDF:
			return ShaderVersion::SHADER_VERSION_DEPTH_PASS_WITH_SDF + ubershader_base;
		case PIPELINE_VERSION_COLOR_PASS: {
			int shader_flags = 0;

			if (p_ubershader) {
				shader_flags |= SHADER_COLOR_PASS_FLAG_UBERSHADER;
			}

			if (p_color_pass_flags & PIPELINE_COLOR_PASS_FLAG_SEPARATE_SPECULAR) {
				shader_flags |= SHADER_COLOR_PASS_FLAG_SEPARATE_SPECULAR;
			}

			if (p_color_pass_flags & PIPELINE_COLOR_PASS_FLAG_MOTION_VECTORS) {
				shader_flags |= SHADER_COLOR_PASS_FLAG_MOTION_VECTORS;
			}

			if (p_color_pass_flags & PIPELINE_COLOR_PASS_FLAG_LIGHTMAP) {
				shader_flags |= SHADER_COLOR_PASS_FLAG_LIGHTMAP;
			}

			if (p_color_pass_flags & PIPELINE_COLOR_PASS_FLAG_MULTIVIEW) {
				shader_flags |= SHADER_COLOR_PASS_FLAG_MULTIVIEW;
			}

			if (p_color_pass_flags & PIPELINE_COLOR_PASS_FLAG_OIT) {
				shader_flags |= SHADER_COLOR_PASS_FLAG_OIT;
			}

			return ShaderVersion::SHADER_VERSION_COLOR_PASS * 2 + shader_flags;
		} break;
		case PIPELINE_VERSION_RT_CAPTURE:
			return SHADER_VERSION_RT_CAPTURE;
		case PIPELINE_VERSION_DEPTH_PASS_WITH_NORMAL_AND_ROUGHNESS_AND_VISIBILITY_IDS:
			if (p_color_pass_flags & PIPELINE_COLOR_PASS_FLAG_MOTION_VECTORS) {
				return SHADER_VERSION_DEPTH_PASS_WITH_NORMAL_AND_ROUGHNESS_AND_VISIBILITY_IDS_MOTION + (p_ubershader ? 1 : 0);
			}
			return p_ubershader ? SHADER_VERSION_DEPTH_PASS_WITH_NORMAL_AND_ROUGHNESS_AND_VISIBILITY_IDS_UBERSHADER : SHADER_VERSION_DEPTH_PASS_WITH_NORMAL_AND_ROUGHNESS_AND_VISIBILITY_IDS;
		case PIPELINE_VERSION_DEPTH_PASS_WITH_VISIBILITY_IDS:
			return ((p_color_pass_flags & PIPELINE_COLOR_PASS_FLAG_MOTION_VECTORS) ? SHADER_VERSION_DEPTH_PASS_WITH_VISIBILITY_IDS_MOTION : SHADER_VERSION_DEPTH_PASS_WITH_VISIBILITY_IDS) + (p_ubershader ? 1 : 0);
		default: {
			DEV_ASSERT(false && "Unknown pipeline version.");
			return 0;
		} break;
	}
}

uint16_t SceneShaderForwardClustered::ShaderData::get_mesh_shader_version(PipelineVersion p_pipeline_version, uint32_t p_color_pass_flags, bool p_pages) {
	if (!p_pages) {
		return _get_mesh_shader_version(p_pipeline_version, p_color_pass_flags); // No dual paraboloid or multiview.
	}
	// Page draws also cover the omni lights' dual paraboloid halves and multiview (XR) passes.
	if (p_pipeline_version == PIPELINE_VERSION_DEPTH_PASS_DP) {
		return SHADER_VERSION_MESH_PAGES_DEPTH_PASS_DP;
	}
	// A prepass that writes triangle IDs or motion vectors (one view only).
	if (p_pipeline_version != PIPELINE_VERSION_COLOR_PASS) {
		const bool ids = p_pipeline_version == PIPELINE_VERSION_DEPTH_PASS_WITH_VISIBILITY_IDS || p_pipeline_version == PIPELINE_VERSION_DEPTH_PASS_WITH_NORMAL_AND_ROUGHNESS_AND_VISIBILITY_IDS;
		const bool motion = p_color_pass_flags & PIPELINE_COLOR_PASS_FLAG_MOTION_VECTORS;
		if (ids || motion) {
			const bool normals = p_pipeline_version == PIPELINE_VERSION_DEPTH_PASS_WITH_NORMAL_AND_ROUGHNESS || p_pipeline_version == PIPELINE_VERSION_DEPTH_PASS_WITH_NORMAL_AND_ROUGHNESS_AND_VISIBILITY_IDS;
			if (!ids && !normals && p_pipeline_version != PIPELINE_VERSION_DEPTH_PASS) {
				return 0;
			}
			return SHADER_VERSION_MESH_PAGES_PREPASS + (ids ? (motion ? 4 : 0) : 2) + (normals ? 1 : 0);
		}
	}
	PipelineVersion base = p_pipeline_version;
	uint32_t flags = p_color_pass_flags;
	bool multiview = false;
	switch (p_pipeline_version) {
		case PIPELINE_VERSION_DEPTH_PASS_MULTIVIEW:
			base = PIPELINE_VERSION_DEPTH_PASS;
			multiview = true;
			break;
		case PIPELINE_VERSION_DEPTH_PASS_WITH_NORMAL_AND_ROUGHNESS_MULTIVIEW:
			base = PIPELINE_VERSION_DEPTH_PASS_WITH_NORMAL_AND_ROUGHNESS;
			multiview = true;
			break;
		case PIPELINE_VERSION_DEPTH_PASS_WITH_NORMAL_AND_ROUGHNESS_AND_VOXEL_GI_MULTIVIEW:
			base = PIPELINE_VERSION_DEPTH_PASS_WITH_NORMAL_AND_ROUGHNESS_AND_VOXEL_GI;
			multiview = true;
			break;
		case PIPELINE_VERSION_COLOR_PASS:
			multiview = (flags & PIPELINE_COLOR_PASS_FLAG_MULTIVIEW) != 0;
			flags &= ~uint32_t(PIPELINE_COLOR_PASS_FLAG_MULTIVIEW);
			break;
		default:
			break;
	}
	const uint16_t version = _get_mesh_shader_version(base, flags);
	if (version == 0) {
		return 0;
	}
	return version - SHADER_VERSION_MESH_DEPTH_PASS + (multiview ? SHADER_VERSION_MESH_PAGES_MULTIVIEW_DEPTH_PASS : SHADER_VERSION_MESH_PAGES_DEPTH_PASS);
}

SceneShaderForwardClustered::ShaderGroup SceneShaderForwardClustered::ShaderData::get_mesh_shader_group(uint16_t p_mesh_shader_version) {
	if (p_mesh_shader_version < SHADER_VERSION_MESH_PAGES_DEPTH_PASS) {
		return SHADER_GROUP_MESH;
	}
	if (p_mesh_shader_version < SHADER_VERSION_MESH_PAGES_MULTIVIEW_DEPTH_PASS) {
		return SHADER_GROUP_MESH_PAGES;
	}
	if (p_mesh_shader_version < SHADER_VERSION_MESH_PAGES_PREPASS) {
		return SHADER_GROUP_MESH_PAGES_MULTIVIEW;
	}
	return ShaderGroup(SHADER_GROUP_MESH_PAGES_IDS + (p_mesh_shader_version - SHADER_VERSION_MESH_PAGES_PREPASS) / 2);
}

uint16_t SceneShaderForwardClustered::ShaderData::_get_mesh_shader_version(PipelineVersion p_pipeline_version, uint32_t p_color_pass_flags) {
	if (p_pipeline_version != PIPELINE_VERSION_COLOR_PASS && (p_color_pass_flags & PIPELINE_COLOR_PASS_FLAG_MOTION_VECTORS)) {
		// A prepass that writes motion vectors (PR 441 step 3h) has no meshlet variant (its pages do): vertex path.
		return 0;
	}
	switch (p_pipeline_version) {
		case PIPELINE_VERSION_DEPTH_PASS:
			return SHADER_VERSION_MESH_DEPTH_PASS;
		case PIPELINE_VERSION_DEPTH_PASS_WITH_NORMAL_AND_ROUGHNESS:
			return SHADER_VERSION_MESH_DEPTH_PASS_WITH_NORMAL_AND_ROUGHNESS;
		case PIPELINE_VERSION_DEPTH_PASS_WITH_NORMAL_AND_ROUGHNESS_AND_VOXEL_GI:
			return SHADER_VERSION_MESH_DEPTH_PASS_WITH_NORMAL_AND_ROUGHNESS_AND_VOXEL_GI;
		case PIPELINE_VERSION_COLOR_PASS:
			if (p_color_pass_flags & ~MESH_COLOR_PASS_FLAGS) {
				return 0;
			}
			return SHADER_VERSION_MESH_COLOR_PASS + ((p_color_pass_flags & PIPELINE_COLOR_PASS_FLAG_SEPARATE_SPECULAR) ? 1 : 0) + ((p_color_pass_flags & PIPELINE_COLOR_PASS_FLAG_MOTION_VECTORS) ? 2 : 0);
		default:
			return 0;
	}
}

void SceneShaderForwardClustered::ShaderData::_create_pipeline(PipelineKey p_pipeline_key) {
#if PRINT_PIPELINE_COMPILATION_KEYS
	print_line(
			"HASH:", p_pipeline_key.hash(),
			"VERSION:", version,
			"VERTEX:", p_pipeline_key.vertex_format_id,
			"FRAMEBUFFER:", p_pipeline_key.framebuffer_format_id,
			"CULL:", p_pipeline_key.cull_mode,
			"PRIMITIVE:", p_pipeline_key.primitive_type,
			"VERSION:", p_pipeline_key.version,
			"PASS FLAGS:", p_pipeline_key.color_pass_flags,
			"SPEC PACKED #0:", p_pipeline_key.shader_specialization.packed_0,
			"WIREFRAME:", p_pipeline_key.wireframe);
#endif

	// Color pass -> attachment 0: Color/Diffuse, attachment 1: Separate Specular, attachment 2: Motion Vectors
	RD::PipelineColorBlendState::Attachment blend_attachment = blend_mode_to_blend_attachment(BlendMode(blend_mode));
	if ((p_pipeline_key.color_pass_flags & PIPELINE_COLOR_PASS_FLAG_TRANSPARENCY_LAYER) && (blend_mode == BLEND_MODE_ADD || blend_mode == BLEND_MODE_SUB)) {
		// The layer's alpha is the coverage the composite hides the traced frame by.
		// Light added (or taken) covers nothing: an additive rim with ALPHA 1 would
		// otherwise black out the surface under it wherever it drew.
		blend_attachment.src_alpha_blend_factor = RD::BLEND_FACTOR_ZERO;
		blend_attachment.dst_alpha_blend_factor = RD::BLEND_FACTOR_ONE;
		blend_attachment.alpha_blend_op = RD::BLEND_OP_ADD;
	}
	RD::PipelineColorBlendState blend_state_color_blend;
	blend_state_color_blend.attachments = { blend_attachment, RD::PipelineColorBlendState::Attachment(), RD::PipelineColorBlendState::Attachment() };
	RD::PipelineColorBlendState blend_state_color_opaque = RD::PipelineColorBlendState::create_disabled(3);
	RD::PipelineColorBlendState blend_state_depth_normal_roughness = RD::PipelineColorBlendState::create_disabled(1);
	RD::PipelineColorBlendState blend_state_depth_normal_roughness_giprobe = RD::PipelineColorBlendState::create_disabled(2);

	RD::PipelineDepthStencilState depth_stencil_state;

	if (depth_test != DEPTH_TEST_DISABLED) {
		depth_stencil_state.enable_depth_test = true;
		depth_stencil_state.enable_depth_write = depth_draw != DEPTH_DRAW_DISABLED ? true : false;
		depth_stencil_state.depth_compare_operator = RD::COMPARE_OP_GREATER_OR_EQUAL;

		if (depth_test == DEPTH_TEST_ENABLED_INVERTED) {
			depth_stencil_state.depth_compare_operator = RD::COMPARE_OP_LESS;
		}
	}

	bool use_stencil = stencil_enabled && p_pipeline_key.version == PIPELINE_VERSION_COLOR_PASS;
	depth_stencil_state.enable_stencil = use_stencil;
	if (use_stencil) {
		static const RD::CompareOperator stencil_compare_rd_table[STENCIL_COMPARE_MAX] = {
			RD::COMPARE_OP_LESS,
			RD::COMPARE_OP_EQUAL,
			RD::COMPARE_OP_LESS_OR_EQUAL,
			RD::COMPARE_OP_GREATER,
			RD::COMPARE_OP_NOT_EQUAL,
			RD::COMPARE_OP_GREATER_OR_EQUAL,
			RD::COMPARE_OP_ALWAYS,
		};

		uint32_t stencil_mask = 255;

		RD::PipelineDepthStencilState::StencilOperationState op;
		op.fail = RD::STENCIL_OP_KEEP;
		op.pass = RD::STENCIL_OP_KEEP;
		op.depth_fail = RD::STENCIL_OP_KEEP;
		op.compare = stencil_compare_rd_table[stencil_compare];
		op.compare_mask = 0;
		op.write_mask = 0;
		op.reference = stencil_reference;

		if (stencil_flags & STENCIL_FLAG_READ) {
			op.compare_mask = stencil_mask;
		}

		if (stencil_flags & STENCIL_FLAG_WRITE) {
			op.pass = RD::STENCIL_OP_REPLACE;
			op.write_mask = stencil_mask;
		}

		if (stencil_flags & STENCIL_FLAG_WRITE_DEPTH_FAIL) {
			op.depth_fail = RD::STENCIL_OP_REPLACE;
			op.write_mask = stencil_mask;
		}

		depth_stencil_state.front_op = op;
		depth_stencil_state.back_op = op;
	}

	if (p_pipeline_key.color_split != COLOR_SPLIT_NONE) {
		// Kept out of the views whose materials use the stencil (SceneState::used_stencil).
		RD::PipelineDepthStencilState::StencilOperationState op;
		op.fail = RD::STENCIL_OP_KEEP;
		op.depth_fail = RD::STENCIL_OP_KEEP;
		op.pass = p_pipeline_key.color_split == COLOR_SPLIT_PICK ? RD::STENCIL_OP_REPLACE : RD::STENCIL_OP_KEEP;
		op.compare = p_pipeline_key.color_split == COLOR_SPLIT_PICK ? RD::COMPARE_OP_ALWAYS : (p_pipeline_key.color_split == COLOR_SPLIT_PICKED ? RD::COMPARE_OP_EQUAL : RD::COMPARE_OP_NOT_EQUAL);
		op.compare_mask = COLOR_SPLIT_STENCIL;
		op.write_mask = p_pipeline_key.color_split == COLOR_SPLIT_PICK ? COLOR_SPLIT_STENCIL : 0;
		op.reference = COLOR_SPLIT_STENCIL;
		depth_stencil_state.enable_stencil = true;
		depth_stencil_state.front_op = op;
		depth_stencil_state.back_op = op;
	}

	if (p_pipeline_key.color_split == COLOR_SPLIT_NONE && (p_pipeline_key.version == PIPELINE_VERSION_DEPTH_PASS || p_pipeline_key.version == PIPELINE_VERSION_DEPTH_PASS_WITH_NORMAL_AND_ROUGHNESS || p_pipeline_key.version == PIPELINE_VERSION_DEPTH_PASS_WITH_NORMAL_AND_ROUGHNESS_AND_VISIBILITY_IDS || p_pipeline_key.version == PIPELINE_VERSION_DEPTH_PASS_WITH_NORMAL_AND_ROUGHNESS_AND_VOXEL_GI)) {
		RendererRD::ScreenSpaceShadows::mark_thin_caster(p_pipeline_key.framebuffer_format_id, thin_shadow_caster, depth_stencil_state);
	}

	const bool depth_pre_pass_enabled = SceneShaderForwardClustered::singleton->depth_prepass_enabled;

	RD::RenderPrimitive primitive_rd_table[RSE::PRIMITIVE_MAX] = {
		RD::RENDER_PRIMITIVE_POINTS,
		RD::RENDER_PRIMITIVE_LINES,
		RD::RENDER_PRIMITIVE_LINESTRIPS,
		RD::RENDER_PRIMITIVE_TRIANGLES,
		RD::RENDER_PRIMITIVE_TRIANGLE_STRIPS,
	};

	bool emulate_point_size_flag = uses_point_size && SceneShaderForwardClustered::singleton->emulate_point_size;

	RD::RenderPrimitive primitive_rd;
	if (uses_point_size) {
		primitive_rd = emulate_point_size_flag ? RD::RENDER_PRIMITIVE_TRIANGLES : RD::RENDER_PRIMITIVE_POINTS;
	} else {
		primitive_rd = primitive_rd_table[p_pipeline_key.primitive_type];
	}

	RD::PipelineRasterizationState raster_state;
	raster_state.cull_mode = p_pipeline_key.cull_mode;
	raster_state.front_face = p_pipeline_key.front_face;
	raster_state.wireframe = wireframe || p_pipeline_key.wireframe;
	raster_state.enable_depth_clamp = p_pipeline_key.clamp_depth;
	// Berlenga: a draw that can discard shades at 1x1 under adaptive VRS (World of Warcraft 2024, NVIDIA Adaptive
	// Shading 2019: a coarse pixel's discard drops all its pixels, and its coarser derivatives pick blurrier mips). The
	// camera cut-out's discard compiles out where the cut cannot reach (CAMERA_CUTOUT_REACH false), and a page bake's
	// (IN_BAKE_PASS: the terrain's side pages) outside the bake, so those keep VRS: the ground is most of a landscape.
	const bool cutout_discard_compiled_out = discard_only_bake_or_cutout && p_pipeline_key.shader_specialization.camera_cutout_off;
	// The dithered visibility-range fade discards per pixel in the colour pass too (sc_dither_fade, not gated by
	// color_after_prepass): a coarse discard there would drop pixels the prepass kept, leaving holes. The MultiMesh
	// record crossfade skips its colour-pass discard after the prepass, so it keeps VRS. Screen-reading surfaces
	// (water, glass) are peeled per pixel against the front layer's depth (SCENE_DATA_FLAGS_PEEL_BEHIND) and refract
	// the screen copy pixel by pixel, so they stay 1x1 too. So do shaders that write DEPTH: the prepass wrote it per pixel,
	// and one depth for a whole coarse pixel would fail the test in part of it.
	raster_state.full_rate_shading = uses_alpha_clip || alpha_antialiasing_mode != ALPHA_ANTIALIASING_OFF || (uses_discard && !cutout_discard_compiled_out) || p_pipeline_key.shader_specialization.dither_fade || uses_screen_texture || writes_depth;

	if (p_pipeline_key.version == PIPELINE_VERSION_RT_CAPTURE) {
		// One point per vertex; the vertex stage stores its output and nothing is rasterized.
		primitive_rd = RD::RENDER_PRIMITIVE_POINTS;
		emulate_point_size_flag = false;
		raster_state.discard_primitives = true;
		depth_stencil_state = RD::PipelineDepthStencilState();
	}

	RD::PipelineMultisampleState multisample_state;
	multisample_state.sample_count = RD::get_singleton()->framebuffer_format_get_texture_samples(p_pipeline_key.framebuffer_format_id, 0);

	RD::PipelineColorBlendState blend_state;
	if (p_pipeline_key.version == PIPELINE_VERSION_COLOR_PASS) {
		if (p_pipeline_key.color_pass_flags & PIPELINE_COLOR_PASS_FLAG_TRANSPARENT) {
			if (alpha_antialiasing_mode == ALPHA_ANTIALIASING_ALPHA_TO_COVERAGE) {
				multisample_state.enable_alpha_to_coverage = true;
			} else if (alpha_antialiasing_mode == ALPHA_ANTIALIASING_ALPHA_TO_COVERAGE_AND_TO_ONE) {
				multisample_state.enable_alpha_to_coverage = true;
				multisample_state.enable_alpha_to_one = true;
			}

			blend_state = blend_state_color_blend;
			if (p_pipeline_key.color_pass_flags & PIPELINE_COLOR_PASS_FLAG_MOTION_VECTORS) {
				// alpha_motion_vectors: the motion vector blends over what lies behind by the
				// surface's alpha (the shader writes it in the vector's w), so thin blended surfaces
				// such as hair strands take over a pixel's motion as they take over its colour.
				RD::PipelineColorBlendState::Attachment &mv = blend_state.attachments.write[2];
				mv.enable_blend = true;
				mv.color_blend_op = RD::BLEND_OP_ADD;
				mv.src_color_blend_factor = RD::BLEND_FACTOR_SRC_ALPHA;
				mv.dst_color_blend_factor = RD::BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
				mv.alpha_blend_op = RD::BLEND_OP_ADD;
				mv.src_alpha_blend_factor = RD::BLEND_FACTOR_ZERO;
				mv.dst_alpha_blend_factor = RD::BLEND_FACTOR_ONE;
			} else {
				// An alpha pass that writes motion vectors for alpha_motion_vectors surfaces leaves
				// them untouched for every other blended surface.
				RD::PipelineColorBlendState::Attachment &mv = blend_state.attachments.write[2];
				mv.write_r = false;
				mv.write_g = false;
				mv.write_b = false;
				mv.write_a = false;
			}

			if (p_pipeline_key.color_pass_flags & PIPELINE_COLOR_PASS_FLAG_OIT) {
				// WBOIT MRT: accum (ONE/ONE) + revealage (ZERO/ONE_MINUS_SRC_COLOR), or with
				// oit_extinction_revealage() optical depth summed (ONE/ONE), as the accumulation is.
				RD::PipelineColorBlendState::Attachment accum_attachment;
				accum_attachment.enable_blend = true;
				accum_attachment.color_blend_op = RD::BLEND_OP_ADD;
				accum_attachment.alpha_blend_op = RD::BLEND_OP_ADD;
				accum_attachment.src_color_blend_factor = RD::BLEND_FACTOR_ONE;
				accum_attachment.dst_color_blend_factor = RD::BLEND_FACTOR_ONE;
				accum_attachment.src_alpha_blend_factor = RD::BLEND_FACTOR_ONE;
				accum_attachment.dst_alpha_blend_factor = RD::BLEND_FACTOR_ONE;

				RD::PipelineColorBlendState::Attachment reveal_attachment;
				reveal_attachment.enable_blend = true;
				reveal_attachment.color_blend_op = RD::BLEND_OP_ADD;
				reveal_attachment.alpha_blend_op = RD::BLEND_OP_ADD;
				reveal_attachment.src_color_blend_factor = RD::BLEND_FACTOR_ZERO;
				reveal_attachment.dst_color_blend_factor = RD::BLEND_FACTOR_ONE_MINUS_SRC_COLOR;
				reveal_attachment.src_alpha_blend_factor = RD::BLEND_FACTOR_ZERO;
				reveal_attachment.dst_alpha_blend_factor = RD::BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
				if (oit_extinction_revealage()) {
					reveal_attachment = accum_attachment;
				}

				blend_state.attachments = { accum_attachment, reveal_attachment };
				depth_stencil_state.enable_depth_write = false; // OIT never writes depth.
			}

			if (depth_draw == DEPTH_DRAW_OPAQUE) {
				depth_stencil_state.enable_depth_write = false; //alpha does not draw depth
			}
		} else {
			blend_state = blend_state_color_opaque;

			if (depth_pre_pass_enabled && !p_pipeline_key.own_depth) {
				// We already have a depth from the depth pre-pass, there is no need to write it again.
				// In addition we can use COMPARE_OP_EQUAL instead of COMPARE_OP_LESS_OR_EQUAL.
				// This way we can use the early depth test to discard transparent fragments before the fragment shader even starts.
				depth_stencil_state.depth_compare_operator = RD::COMPARE_OP_EQUAL;
				depth_stencil_state.enable_depth_write = false;
			}
		}
	} else if (p_pipeline_key.color_pass_flags & PIPELINE_COLOR_PASS_FLAG_MOTION_VECTORS) {
		// Prepass with motion vectors (step 3h): the velocity attachment after the version's own outputs.
		switch (p_pipeline_key.version) {
			case PIPELINE_VERSION_DEPTH_PASS_WITH_NORMAL_AND_ROUGHNESS:
			case PIPELINE_VERSION_DEPTH_PASS_WITH_VISIBILITY_IDS:
				blend_state = RD::PipelineColorBlendState::create_disabled(2);
				break;
			case PIPELINE_VERSION_DEPTH_PASS_WITH_NORMAL_AND_ROUGHNESS_AND_VISIBILITY_IDS:
				blend_state = RD::PipelineColorBlendState::create_disabled(3);
				break;
			default:
				blend_state = RD::PipelineColorBlendState::create_disabled(1);
				break;
		}
	} else {
		switch (p_pipeline_key.version) {
			case PIPELINE_VERSION_DEPTH_PASS_WITH_NORMAL_AND_ROUGHNESS:
			case PIPELINE_VERSION_DEPTH_PASS_WITH_NORMAL_AND_ROUGHNESS_MULTIVIEW:
				blend_state = blend_state_depth_normal_roughness;
				break;
			case PIPELINE_VERSION_DEPTH_PASS_WITH_NORMAL_AND_ROUGHNESS_AND_VISIBILITY_IDS:
				// A second attachment holds triangle IDs (docs/ideas/visibility-buffer.md).
				blend_state = RD::PipelineColorBlendState::create_disabled(2);
				break;
			case PIPELINE_VERSION_DEPTH_PASS_WITH_VISIBILITY_IDS:
				blend_state = RD::PipelineColorBlendState::create_disabled(1);
				break;
			case PIPELINE_VERSION_DEPTH_PASS_WITH_NORMAL_AND_ROUGHNESS_AND_VOXEL_GI:
			case PIPELINE_VERSION_DEPTH_PASS_WITH_NORMAL_AND_ROUGHNESS_AND_VOXEL_GI_MULTIVIEW:
				blend_state = blend_state_depth_normal_roughness_giprobe;
				break;
			case PIPELINE_VERSION_DEPTH_PASS_WITH_MATERIAL:
				// Writes to normal and roughness in opaque way.
				blend_state = RD::PipelineColorBlendState::create_disabled(5);
				break;
			case PIPELINE_VERSION_DEPTH_PASS:
			case PIPELINE_VERSION_DEPTH_PASS_DP:
			case PIPELINE_VERSION_DEPTH_PASS_MULTIVIEW:
			case PIPELINE_VERSION_DEPTH_PASS_WITH_SDF:
			default:
				break;
		}
	}

	if (p_pipeline_key.after_depth) {
		// As the opaque colour pass: the depth is there already.
		depth_stencil_state.depth_compare_operator = RD::COMPARE_OP_EQUAL;
		depth_stencil_state.enable_depth_write = false;
	}

	if (p_pipeline_key.color_split == COLOR_SPLIT_PICK) {
		// A depth-only version in the colour pass's framebuffer: after the prepass, no colour written.
		blend_state = blend_state_color_opaque;
		depth_stencil_state.depth_compare_operator = RD::COMPARE_OP_EQUAL;
		depth_stencil_state.enable_depth_write = false;
	}

	// Convert the specialization from the key to pipeline specialization constants.
	Vector<RD::PipelineSpecializationConstant> specialization_constants;
	RD::PipelineSpecializationConstant sc;
	sc.constant_id = 0;
	sc.int_value = p_pipeline_key.shader_specialization.packed_0;
	sc.type = RD::PIPELINE_SPECIALIZATION_CONSTANT_TYPE_INT;
	specialization_constants.push_back(sc);

	sc.constant_id = 1;
	sc.int_value = p_pipeline_key.shader_specialization.packed_1;
	sc.type = RD::PIPELINE_SPECIALIZATION_CONSTANT_TYPE_INT;
	specialization_constants.push_back(sc);

	sc = {}; // Sanitize value bits. "bool_value" only assigns 8 bits and keeps the remaining bits intact.
	sc.constant_id = 2;
	sc.bool_value = emulate_point_size_flag;
	sc.type = RD::PIPELINE_SPECIALIZATION_CONSTANT_TYPE_BOOL;
	specialization_constants.push_back(sc);

	RID shader_rid = p_pipeline_key.mesh_shading ? _get_shader_variant(get_mesh_shader_version(p_pipeline_key.version, p_pipeline_key.color_pass_flags, p_pipeline_key.mesh_shading == 2)) : get_shader_variant(p_pipeline_key.version, p_pipeline_key.color_pass_flags, p_pipeline_key.ubershader);
	ERR_FAIL_COND(shader_rid.is_null());

	// PIPELINE_MEM_LOG=1 in the environment: one line per pipeline compiled, with its time, the process's resident
	// memory round it and the head of its shader (which material's pipelines cost a CPU driver what).
	static const bool pipe_log = OS::get_singleton()->has_environment("PIPELINE_MEM_LOG");
	auto rss_mb = []() -> int64_t {
		Ref<FileAccess> f = FileAccess::open("/proc/self/statm", FileAccess::READ);
		return f.is_valid() ? f->get_line().get_slicec(' ', 1).to_int() * 4 / 1024 : 0;
	};
	const uint64_t pl_t0 = OS::get_singleton()->get_ticks_msec();
	const int64_t pl_m0 = pipe_log ? rss_mb() : 0;
	RID pipeline = RD::get_singleton()->render_pipeline_create(shader_rid, p_pipeline_key.framebuffer_format_id, p_pipeline_key.vertex_format_id, primitive_rd, raster_state, multisample_state, depth_stencil_state, blend_state, 0, 0, specialization_constants);
	// Environment BERLENGA_SLOW_PIPELINE_MS=N (or BERLENGA_SLOW_POOL_MS, whose "SLOW POOL TASK ... PipelineCompilation"
	// lines it names): one line for each pipeline that took longer than N ms to create, with its pass, the material
	// shader's path, length and head, so a cold launch's long compiles can be put down to a material and pass.
	static const int64_t slow_pipe_ms = []() -> int64_t {
		for (const char *name : { "BERLENGA_SLOW_PIPELINE_MS", "BERLENGA_SLOW_POOL_MS" }) {
			if (OS::get_singleton()->has_environment(name)) {
				return MAX(OS::get_singleton()->get_environment(name).to_int(), int64_t(0));
			}
		}
		return -1;
	}();
	const int64_t pl_ms = int64_t(OS::get_singleton()->get_ticks_msec() - pl_t0);
	if (slow_pipe_ms >= 0 && pl_ms > slow_pipe_ms) {
		static const char *version_names[PIPELINE_VERSION_MAX] = { "depth", "depth_dp", "depth_normal_roughness", "depth_normal_roughness_voxel_gi", "depth_material", "depth_sdf", "depth_multiview", "depth_normal_roughness_multiview", "depth_normal_roughness_voxel_gi_multiview", "color", "rt_capture", "depth_normal_roughness_visibility_ids", "depth_visibility_ids" };
		const int v = int(p_pipeline_key.version);
		print_line(vformat("SLOW PIPELINE %d ms: %s pass, color flags %d, ubershader %d, shader '%s' (%d chars) '%s'", pl_ms, v >= 0 && v < PIPELINE_VERSION_MAX && version_names[v] ? version_names[v] : "?", int(p_pipeline_key.color_pass_flags), int(p_pipeline_key.ubershader), path.is_empty() ? String("<generated>") : path, code.length(), code.substr(0, 120).replace("\n", " ").replace("\t", " ")));
	}
	if (pipe_log) {
		print_line(vformat("PIPE %d ms rss %d -> %d MB uber %d ver %d flags %d code %d path '%s' head '%s'", int64_t(OS::get_singleton()->get_ticks_msec() - pl_t0), pl_m0, rss_mb(), int(p_pipeline_key.ubershader), int(p_pipeline_key.version), int(p_pipeline_key.color_pass_flags), code.length(), path, code.substr(0, 160).replace("\n", " ").replace("\t", " ")));
		// The rest of the key, to tell why an already compiled shader needs another pipeline.
		print_line(vformat("PIPEKEY vf %d fb %d cull %d front %d prim %d wire %d spec %x %x %x", int64_t(p_pipeline_key.vertex_format_id), int64_t(p_pipeline_key.framebuffer_format_id), int(p_pipeline_key.cull_mode), int(p_pipeline_key.front_face), int(p_pipeline_key.primitive_type), int(p_pipeline_key.wireframe), int64_t(p_pipeline_key.shader_specialization.packed_0), int64_t(p_pipeline_key.shader_specialization.packed_1), int64_t(p_pipeline_key.shader_specialization.packed_2)));
	}
	ERR_FAIL_COND(pipeline.is_null());

	pipeline_hash_map.add_compiled_pipeline(p_pipeline_key.hash(), pipeline);
}

RD::PolygonCullMode SceneShaderForwardClustered::ShaderData::get_cull_mode_from_cull_variant(CullVariant p_cull_variant) {
	const RD::PolygonCullMode cull_mode_rd_table[CULL_VARIANT_MAX][3] = {
		{ RD::POLYGON_CULL_DISABLED, RD::POLYGON_CULL_FRONT, RD::POLYGON_CULL_BACK },
		{ RD::POLYGON_CULL_DISABLED, RD::POLYGON_CULL_BACK, RD::POLYGON_CULL_FRONT },
		{ RD::POLYGON_CULL_DISABLED, RD::POLYGON_CULL_DISABLED, RD::POLYGON_CULL_DISABLED }
	};

	return cull_mode_rd_table[p_cull_variant][cull_mode];
}

RID SceneShaderForwardClustered::ShaderData::_get_shader_variant(uint16_t p_shader_version) const {
	if (version.is_valid()) {
		ERR_FAIL_NULL_V(SceneShaderForwardClustered::singleton, RID());
		return SceneShaderForwardClustered::singleton->shader.version_get_shader(version, p_shader_version);
	} else {
		return RID();
	}
}

void SceneShaderForwardClustered::ShaderData::_clear_vertex_input_mask_cache() {
	for (uint32_t i = 0; i < VERTEX_INPUT_MASKS_SIZE; i++) {
		vertex_input_masks[i].store(0);
	}
}

void SceneShaderForwardClustered::ShaderData::log_color_ready(bool p_ready, bool p_split) {
	if (color_ready_logged) {
		return;
	}
	const uint64_t now = OS::get_singleton()->get_ticks_msec();
	if (color_wait_from == 0) {
		color_wait_from = now;
	}
	if (p_ready) {
		color_ready_logged = true;
		print_line(vformat("Colour pass shader ready%s: drawn from %.1f s after launch, %.1f s after the first surface asked for it.", p_split ? " (split per pixel)" : "", now / 1000.0, (now - color_wait_from) / 1000.0));
	}
}

RID SceneShaderForwardClustered::ShaderData::get_shader_variant(PipelineVersion p_pipeline_version, uint32_t p_color_pass_flags, bool p_ubershader) const {
	return _get_shader_variant(_get_shader_version(p_pipeline_version, p_color_pass_flags, p_ubershader));
}

uint64_t SceneShaderForwardClustered::ShaderData::get_vertex_input_mask(PipelineVersion p_pipeline_version, uint32_t p_color_pass_flags, bool p_ubershader) {
	// Vertex input masks require knowledge of the shader. Since querying the shader can be expensive due to high contention and the necessary mutex, we cache the result instead.
	uint16_t shader_version = _get_shader_version(p_pipeline_version, p_color_pass_flags, p_ubershader);
	uint64_t input_mask = vertex_input_masks[shader_version].load(std::memory_order_relaxed);
	if (input_mask == 0) {
		RID shader_rid = _get_shader_variant(shader_version);
		ERR_FAIL_COND_V(shader_rid.is_null(), 0);

		input_mask = RD::get_singleton()->shader_get_vertex_input_attribute_mask(shader_rid);
		vertex_input_masks[shader_version].store(input_mask, std::memory_order_relaxed);
	}

	return input_mask;
}

bool SceneShaderForwardClustered::ShaderData::is_valid() const {
	if (version.is_valid()) {
		ERR_FAIL_NULL_V(SceneShaderForwardClustered::singleton, false);
		return SceneShaderForwardClustered::singleton->shader.version_is_valid(version);
	} else {
		return false;
	}
}

SceneShaderForwardClustered::ShaderData::ShaderData() :
		shader_list_element(this) {
	pipeline_hash_map.set_creation_object_and_function(this, &ShaderData::_create_pipeline);
	pipeline_hash_map.set_compilations(SceneShaderForwardClustered::singleton->pipeline_compilations, &SceneShaderForwardClustered::singleton_mutex);
	compute_raster_pipelines.set_creation_object_and_function(this, &ShaderData::_create_compute_raster_pipeline);
}

SceneShaderForwardClustered::ShaderData::~ShaderData() {
	pipeline_hash_map.clear_pipelines();
	{
		// Loading threads add their shaders to the list meanwhile.
		MutexLock lock(SceneShaderForwardClustered::singleton_mutex);
		shader_list_element.remove_from_list();
	}
	if (SceneShaderForwardClustered::singleton) {
		SceneShaderForwardClustered::singleton->instance_state_pass.free_program(instance_state);
	}
	_free_visibility_resolve();
	_free_compute_raster();

	if (version.is_valid()) {
		ERR_FAIL_NULL(SceneShaderForwardClustered::singleton);
		SceneShaderForwardClustered::singleton->shader.version_free(version);
	}

	if (rt) {
		memdelete(rt);
		rt = nullptr;
	}
}

void SceneShaderForwardClustered::ShaderData::_free_compute_raster() {
	compute_raster_pipelines.clear_pipelines();
	if (compute_raster.version.is_valid() && SceneShaderForwardClustered::singleton) {
		SceneShaderForwardClustered::singleton->compute_raster_shader.version_free(compute_raster.version);
	}
	compute_raster.version = RID();
	compute_raster.tried = false;
}

// On a worker. The uniforms keep the order and offsets of the raster compile, so the material's own set is bound.
RID SceneShaderForwardClustered::ShaderData::_compute_raster_compile(bool p_visibility) {
	MutexLock compile_lock(compute_raster.mutex);
	SceneShaderForwardClustered *ss = SceneShaderForwardClustered::singleton;
	ERR_FAIL_NULL_V(ss, RID());
	if (!compute_raster.tried) {
		compute_raster.tried = true;
		ShaderCompiler::GeneratedCode gen;
		ShaderCompiler::IdentifierActions actions;
		actions.entry_point_stages["vertex"] = ShaderCompiler::STAGE_VERTEX;
		HashMap<StringName, ShaderLanguage::ShaderNode::Uniform> raster_uniforms;
		actions.uniforms = &raster_uniforms;
		Error err;
		{
			MutexLock lock(SceneShaderForwardClustered::compiler_mutex);
			err = ss->compute_raster_compiler.compile(RSE::SHADER_SPATIAL, code, &actions, path, gen);
		}
		if (err != OK) {
			return RID();
		}
		if (gen.uniform_total_size != ubo_size || gen.texture_uniforms.size() != texture_uniforms.size()) {
			ERR_PRINT("Compute raster: the compute compile's uniform layout differs from the raster one; drawn in hardware.");
			return RID();
		}
		if (gen.uses_screen_texture) {
			gen.defines.push_back("#define SCREEN_TEXTURE_USED\n");
		}
		_add_displacement_defines(gen.defines);
		HashMap<String, String> code_map;
		code_map["VERTEX"] = gen.code["vertex"];
		// The compiler puts a vertex function without varying outputs in the fragment stage's globals.
		const RID raster_version = ss->compute_raster_shader.version_create(false);
		ss->compute_raster_shader.version_set_compute_code(raster_version, code_map, gen.uniforms, gen.stage_globals[ShaderCompiler::STAGE_FRAGMENT], gen.defines);
		if (!ss->compute_raster_shader.version_is_valid(raster_version)) {
			ss->compute_raster_shader.version_free(raster_version);
			return RID();
		}
		compute_raster.version = raster_version;
	}
	return compute_raster.version.is_valid() ? ss->compute_raster_shader.version_get_shader(compute_raster.version, p_visibility ? 1 : 0) : RID();
}

void SceneShaderForwardClustered::ShaderData::_create_compute_raster_pipeline(ComputeRasterKey p_key) {
	RID pipeline;
	const RID shader_rid = _compute_raster_compile(p_key.visibility);
	if (shader_rid.is_valid()) {
		Vector<RD::PipelineSpecializationConstant> specialization_constants;
		RD::PipelineSpecializationConstant sc;
		sc.constant_id = 0;
		sc.int_value = p_key.specialization.packed_0;
		sc.type = RD::PIPELINE_SPECIALIZATION_CONSTANT_TYPE_INT;
		specialization_constants.push_back(sc);
		sc.constant_id = 1;
		sc.int_value = p_key.specialization.packed_1;
		specialization_constants.push_back(sc);
		sc = {};
		sc.constant_id = 2;
		sc.bool_value = false;
		sc.type = RD::PIPELINE_SPECIALIZATION_CONSTANT_TYPE_BOOL;
		specialization_constants.push_back(sc);
		pipeline = RD::get_singleton()->compute_pipeline_create(shader_rid, specialization_constants);
	}
	compute_raster_pipelines.add_compiled_pipeline(p_key.hash(), pipeline); // Null when it failed: not asked for again.
}

bool SceneShaderForwardClustered::compute_raster_initialize() {
	if (compute_raster_initialized) {
		return compute_raster_supported;
	}
	compute_raster_initialized = true;
	RD *rd = RD::get_singleton();
	// 64-bit integers (SUPPORTS_BUFFER_INT64_ATOMICS holds them) for the triangles past 32-bit edge functions.
	if (!rd->has_feature(RD::SUPPORTS_BUFFER_DEVICE_ADDRESS) || !rd->has_feature(RD::SUPPORTS_BUFFER_INT64_ATOMICS) || !rd->has_feature(RD::SUPPORTS_RASTER_SETS_IN_COMPUTE)) {
		return false;
	}
	Vector<String> versions;
	versions.push_back("\n#define MODE_RENDER_DEPTH\n");
	if (RendererRD::MeshStorage::get_singleton()->compute_raster_draws_camera()) {
		versions.push_back("\n#define MODE_RENDER_DEPTH\n#define MODE_RASTER_VISIBILITY\n");
	}
	Vector<uint64_t> dynamic_buffers;
	dynamic_buffers.push_back(ShaderRD::DynamicBuffer::encode(RenderForwardClustered::RENDER_PASS_UNIFORM_SET, 2));
	compute_raster_shader.set_raster_set_layouts(true);
	compute_raster_shader.initialize(versions, visibility_resolve_defines, Vector<RD::PipelineImmutableSampler>(), dynamic_buffers);
	compute_raster_supported = true;
	return true;
}

void SceneShaderForwardClustered::ShaderData::_free_visibility_resolve() {
	for (const KeyValue<uint64_t, VisibilityResolve::Request *> &E : visibility_resolve.requests) {
		WorkerThreadPool::get_singleton()->wait_for_task_completion(E.value->task);
		if (E.value->pipeline.is_valid()) {
			RD::get_singleton()->free_rid(E.value->pipeline);
		}
		memdelete(E.value);
	}
	for (const KeyValue<uint64_t, RID> &E : visibility_resolve.pipelines) {
		if (E.value.is_valid()) {
			RD::get_singleton()->free_rid(E.value);
		}
	}
	if (visibility_resolve.version.is_valid() && SceneShaderForwardClustered::singleton) {
		SceneShaderForwardClustered::singleton->visibility_resolve_shader.version_free(visibility_resolve.version);
	}
	visibility_resolve = VisibilityResolve();
}

// The resolve compile (docs/ideas/visibility-buffer.md, phase 2): vertex() and fragment() into the one fragment stage of
// visibility_resolve_inc.glsl, the varyings as globals the resolve interpolates (suppress_varying_io, as the path
// tracer's hit shaders compile vertex()). Uniforms keep the raster compile's order and offsets, so the material's
// uniform set is shared.
bool SceneShaderForwardClustered::ShaderData::visibility_resolve_compile(bool p_wait) {
	if (visibility_resolve.tried) {
		return visibility_resolve.version.is_valid() && (p_wait || SceneShaderForwardClustered::singleton->visibility_resolve_shader.version_is_group_compiled(visibility_resolve.version, VISIBILITY_RESOLVE_VARIANT_COLOR));
	}
	visibility_resolve.tried = true;
	SceneShaderForwardClustered *ss = SceneShaderForwardClustered::singleton;
	ERR_FAIL_NULL_V(ss, false);
	if (code.is_empty() || version.is_null()) {
		return false;
	}

	ShaderCompiler::GeneratedCode gen;
	ShaderCompiler::IdentifierActions actions;
	actions.entry_point_stages["vertex"] = ShaderCompiler::STAGE_VERTEX;
	actions.entry_point_stages["fragment"] = ShaderCompiler::STAGE_FRAGMENT;
	actions.entry_point_stages["light"] = ShaderCompiler::STAGE_FRAGMENT;
	HashMap<StringName, ShaderLanguage::ShaderNode::Uniform> resolve_uniforms;
	actions.uniforms = &resolve_uniforms;

	Error err;
	{
		MutexLock lock(SceneShaderForwardClustered::compiler_mutex);
		err = ss->visibility_resolve_compiler.compile(RSE::SHADER_SPATIAL, code, &actions, path, gen);
	}
	if (err != OK) {
		return false;
	}
	if (gen.uniform_total_size != ubo_size || gen.texture_uniforms.size() != texture_uniforms.size()) {
		ERR_PRINT("Visibility resolve: the resolve compile's uniform layout differs from the raster one; drawn forward.");
		return false;
	}
	for (const String &define : gen.defines) {
		if (define == "#define DEPTH_USED\n" || define.contains("USE_VERTEX_LIGHTING")) {
			return false; // writes DEPTH, or lights per vertex: drawn forward
		}
	}
	if (gen.uses_screen_texture) {
		gen.defines.push_back("#define SCREEN_TEXTURE_USED\n");
	}
	visibility_resolve.version = ss->visibility_resolve_shader.version_create(false);
	_add_displacement_defines(gen.defines);
	ss->visibility_resolve_shader.version_set_code(visibility_resolve.version, gen.code, gen.uniforms, gen.stage_globals[ShaderCompiler::STAGE_VERTEX], gen.stage_globals[ShaderCompiler::STAGE_FRAGMENT], gen.defines);
	if (!p_wait) {
		return ss->visibility_resolve_shader.version_is_group_compiled(visibility_resolve.version, VISIBILITY_RESOLVE_VARIANT_COLOR); // Starts it.
	}
	if (!ss->visibility_resolve_shader.version_is_valid(visibility_resolve.version)) {
		ss->visibility_resolve_shader.version_free(visibility_resolve.version);
		visibility_resolve.version = RID();
		return false;
	}
	return true;
}

// A square point per screen tile, no vertex input, no depth test (the resolve reads the prepass's IDs), blending off.
RID SceneShaderForwardClustered::ShaderData::_visibility_resolve_pipeline_create(RD::FramebufferFormatID p_framebuffer_format, int p_variant, const ShaderSpecialization &p_specialization) const {
	RID shader_rid = SceneShaderForwardClustered::singleton->visibility_resolve_shader.version_get_shader(visibility_resolve.version, p_variant);
	if (shader_rid.is_null()) {
		return RID();
	}
	Vector<RD::PipelineSpecializationConstant> specialization_constants;
	RD::PipelineSpecializationConstant sc;
	sc.constant_id = 0;
	sc.int_value = p_specialization.packed_0;
	sc.type = RD::PIPELINE_SPECIALIZATION_CONSTANT_TYPE_INT;
	specialization_constants.push_back(sc);
	sc.constant_id = 1;
	sc.int_value = p_specialization.packed_1;
	specialization_constants.push_back(sc);
	sc = {};
	sc.constant_id = 2;
	sc.bool_value = false;
	sc.type = RD::PIPELINE_SPECIALIZATION_CONSTANT_TYPE_BOOL;
	specialization_constants.push_back(sc);

	RD::PipelineRasterizationState raster_state;
	raster_state.full_rate_shading = true; // Berlenga: adaptive VRS. The resolve picks each pixel's own triangle and builds 2x2 quads per pixel.
	raster_state.cull_mode = RD::POLYGON_CULL_DISABLED;
	RD::PipelineDepthStencilState depth_stencil_state; // no test, no write
	RD::PipelineColorBlendState blend_state = RD::PipelineColorBlendState::create_disabled(p_variant == VISIBILITY_RESOLVE_VARIANT_NORMAL_ROUGHNESS ? 1 : 3); // as the opaque colour pipelines (_create_pipeline)
	return RD::get_singleton()->render_pipeline_create(shader_rid, p_framebuffer_format, RD::INVALID_ID, RD::RENDER_PRIMITIVE_POINTS, raster_state, RD::PipelineMultisampleState(), depth_stencil_state, blend_state, 0, 0, specialization_constants);
}

static uint64_t _visibility_resolve_pipeline_key(RD::FramebufferFormatID p_framebuffer_format, bool p_separate_specular, bool p_motion_vectors, const SceneShaderForwardClustered::ShaderSpecialization &p_specialization) {
	return (uint64_t(p_framebuffer_format) * 2654435761u) ^ (uint64_t(p_specialization.packed_0) << 1) ^ (uint64_t(p_specialization.packed_1) << 33) ^ (p_separate_specular ? 1u : 0u) ^ (p_motion_vectors ? 0x8000000000000000ull : 0u);
}

static int _visibility_resolve_variant(bool p_separate_specular, bool p_motion_vectors) {
	return (p_separate_specular ? SceneShaderForwardClustered::VISIBILITY_RESOLVE_VARIANT_SEPARATE_SPECULAR : SceneShaderForwardClustered::VISIBILITY_RESOLVE_VARIANT_COLOR) + (p_motion_vectors ? SceneShaderForwardClustered::VISIBILITY_RESOLVE_VARIANT_MOTION_VECTORS : 0);
}

RID SceneShaderForwardClustered::ShaderData::get_visibility_resolve_pipeline(RD::FramebufferFormatID p_framebuffer_format, bool p_separate_specular, bool p_motion_vectors, const ShaderSpecialization &p_specialization) {
	if (!visibility_resolve_compile()) {
		return RID();
	}
	const uint64_t key = _visibility_resolve_pipeline_key(p_framebuffer_format, p_separate_specular, p_motion_vectors, p_specialization);
	if (RID *pipeline = visibility_resolve.pipelines.getptr(key)) {
		return *pipeline;
	}
	SceneShaderForwardClustered *ss = SceneShaderForwardClustered::singleton;
	const int variant = _visibility_resolve_variant(p_separate_specular, p_motion_vectors);
	if (!ss->visibility_resolve_shader.is_group_enabled(variant)) {
		ss->visibility_resolve_shader.enable_group(variant); // group = variant
	}
	const RID pipeline = _visibility_resolve_pipeline_create(p_framebuffer_format, variant, p_specialization);
	visibility_resolve.pipelines[key] = pipeline;
	return pipeline;
}

void SceneShaderForwardClustered::ShaderData::_visibility_resolve_request_task(void *p_request) {
	VisibilityResolve::Request *request = static_cast<VisibilityResolve::Request *>(p_request);
	request->pipeline = request->shader->_visibility_resolve_pipeline_create(request->framebuffer_format, request->variant, request->specialization);
	pipeline_hash_map_rd_compilations_in_flight.decrement();
}

bool SceneShaderForwardClustered::ShaderData::_visibility_resolve_pipeline_request(uint64_t p_key, RD::FramebufferFormatID p_framebuffer_format, int p_variant, const ShaderSpecialization &p_specialization, RID &r_pipeline) {
	if (const RID *pipeline = visibility_resolve.pipelines.getptr(p_key)) {
		r_pipeline = *pipeline;
		return true;
	}
	if (VisibilityResolve::Request **found = visibility_resolve.requests.getptr(p_key)) {
		VisibilityResolve::Request *request = *found;
		if (!WorkerThreadPool::get_singleton()->is_task_completed(request->task)) {
			return false;
		}
		WorkerThreadPool::get_singleton()->wait_for_task_completion(request->task);
		r_pipeline = request->pipeline;
		visibility_resolve.pipelines[p_key] = request->pipeline;
		visibility_resolve.requests.erase(p_key);
		memdelete(request);
		return true;
	}
	SceneShaderForwardClustered *ss = SceneShaderForwardClustered::singleton;
	if (!ss->visibility_resolve_shader.is_group_enabled(p_variant)) {
		ss->visibility_resolve_shader.enable_group(p_variant);
	}
	VisibilityResolve::Request *request = memnew(VisibilityResolve::Request);
	request->shader = this;
	request->framebuffer_format = p_framebuffer_format;
	request->variant = p_variant;
	request->specialization = p_specialization;
	pipeline_hash_map_rd_compilations_in_flight.increment();
	request->task = WorkerThreadPool::get_singleton()->add_native_task(&ShaderData::_visibility_resolve_request_task, request, false, SNAME("VisibilityResolvePipeline"));
	visibility_resolve.requests.insert(p_key, request);
	return false;
}

void SceneShaderForwardClustered::ShaderData::visibility_resolve_request(uint64_t p_ready_key, RD::FramebufferFormatID p_framebuffer_format, bool p_separate_specular, bool p_motion_vectors, const ShaderSpecialization &p_specialization) {
	static Mutex request_mutex; // Draw lists are recorded on several threads.
	MutexLock lock(request_mutex);
	if (visibility_resolve.ready.has(p_ready_key)) {
		return;
	}
	RID pipeline;
	if (_visibility_resolve_pipeline_request(_visibility_resolve_pipeline_key(p_framebuffer_format, p_separate_specular, p_motion_vectors, p_specialization), p_framebuffer_format, _visibility_resolve_variant(p_separate_specular, p_motion_vectors), p_specialization, pipeline) && pipeline.is_valid()) {
		visibility_resolve.ready.insert(p_ready_key);
	}
}

// Apart from the colour keys: bit 62 (the colour key's motion bit is 63, separate specular bit 0).
static uint64_t _visibility_resolve_normal_roughness_key(RD::FramebufferFormatID p_framebuffer_format, const SceneShaderForwardClustered::ShaderSpecialization &p_specialization) {
	return _visibility_resolve_pipeline_key(p_framebuffer_format, false, false, p_specialization) | 0x4000000000000000ull;
}

bool SceneShaderForwardClustered::ShaderData::visibility_resolve_normal_roughness_request(RD::FramebufferFormatID p_framebuffer_format, const ShaderSpecialization &p_specialization) {
	RID pipeline;
	return visibility_resolve_compile(false) && _visibility_resolve_pipeline_request(_visibility_resolve_normal_roughness_key(p_framebuffer_format, p_specialization), p_framebuffer_format, VISIBILITY_RESOLVE_VARIANT_NORMAL_ROUGHNESS, p_specialization, pipeline) && pipeline.is_valid();
}

RID SceneShaderForwardClustered::ShaderData::get_visibility_resolve_normal_roughness_pipeline(RD::FramebufferFormatID p_framebuffer_format, const ShaderSpecialization &p_specialization) {
	if (!visibility_resolve_compile()) {
		return RID();
	}
	const uint64_t key = _visibility_resolve_normal_roughness_key(p_framebuffer_format, p_specialization);
	if (RID *pipeline = visibility_resolve.pipelines.getptr(key)) {
		return *pipeline;
	}
	SceneShaderForwardClustered *ss = SceneShaderForwardClustered::singleton;
	const int variant = VISIBILITY_RESOLVE_VARIANT_NORMAL_ROUGHNESS;
	if (!ss->visibility_resolve_shader.is_group_enabled(variant)) {
		ss->visibility_resolve_shader.enable_group(variant);
	}
	const RID pipeline = _visibility_resolve_pipeline_create(p_framebuffer_format, variant, p_specialization);
	visibility_resolve.pipelines[key] = pipeline;
	return pipeline;
}

bool SceneShaderForwardClustered::visibility_resolve_supported() const {
	RD *rd = RD::get_singleton();
	return rd->has_feature(RD::SUPPORTS_BUFFER_DEVICE_ADDRESS) &&
			(rd->limit_get(RD::LIMIT_SUBGROUP_OPERATIONS) & RD::SUBGROUP_QUAD_BIT) &&
			(rd->limit_get(RD::LIMIT_SUBGROUP_IN_SHADERS) & RD::SHADER_STAGE_FRAGMENT_BIT);
}

bool SceneShaderForwardClustered::visibility_resolve_initialize() {
	if (visibility_resolve_initialized) {
		return visibility_resolve_default_shader_rd.is_valid();
	}
	visibility_resolve_initialized = true;
	if (!visibility_resolve_supported()) {
		print_line("Visibility resolve: needs buffer device addresses and quad subgroup operations in fragment shaders; drawn forward.");
		return false;
	}
	// One shader group per variant, each compiled on first use (the COLOR group always: it gives the pass set's
	// layout), so a material's resolve version compiles only what the views actually draw.
	Vector<ShaderRD::VariantDefine> versions;
	versions.push_back(ShaderRD::VariantDefine(VISIBILITY_RESOLVE_VARIANT_COLOR, "\n#define MODE_VISIBILITY_RESOLVE\n", true));
	versions.push_back(ShaderRD::VariantDefine(VISIBILITY_RESOLVE_VARIANT_SEPARATE_SPECULAR, "\n#define MODE_VISIBILITY_RESOLVE\n#define MODE_SEPARATE_SPECULAR\n", false));
	versions.push_back(ShaderRD::VariantDefine(VISIBILITY_RESOLVE_VARIANT_MOTION_VECTORS, "\n#define MODE_VISIBILITY_RESOLVE\n#define MOTION_VECTORS\n", false));
	versions.push_back(ShaderRD::VariantDefine(VISIBILITY_RESOLVE_VARIANT_SEPARATE_SPECULAR_MOTION_VECTORS, "\n#define MODE_VISIBILITY_RESOLVE\n#define MODE_SEPARATE_SPECULAR\n#define MOTION_VECTORS\n", false));
	versions.push_back(ShaderRD::VariantDefine(VISIBILITY_RESOLVE_VARIANT_NORMAL_ROUGHNESS, "\n#define MODE_VISIBILITY_RESOLVE\n#define MODE_RENDER_DEPTH\n#define MODE_RENDER_NORMAL_ROUGHNESS\n", false));
	Vector<uint64_t> dynamic_buffers;
	dynamic_buffers.push_back(ShaderRD::DynamicBuffer::encode(RenderForwardClustered::RENDER_PASS_UNIFORM_SET, 2));
	visibility_resolve_shader.initialize(versions, visibility_resolve_defines, Vector<RD::PipelineImmutableSampler>(), dynamic_buffers);
	if (default_material_shader_ptr && default_material_shader_ptr->visibility_resolve_compile()) {
		visibility_resolve_default_shader_rd = visibility_resolve_shader.version_get_shader(default_material_shader_ptr->visibility_resolve.version, VISIBILITY_RESOLVE_VARIANT_COLOR);
	}
	if (visibility_resolve_default_shader_rd.is_null()) {
		ERR_PRINT("Visibility resolve: the default material's resolve shader failed; drawn forward.");
		return false;
	}
	return true;
}

RendererRD::MaterialStorage::ShaderData *SceneShaderForwardClustered::_create_shader_func() {
	MutexLock lock(SceneShaderForwardClustered::singleton_mutex);
	ShaderData *shader_data = memnew(ShaderData);
	singleton->shader_list.add(&shader_data->shader_list_element);
	return shader_data;
}

void SceneShaderForwardClustered::MaterialData::set_render_priority(int p_priority) {
	priority = p_priority - RSE::MATERIAL_RENDER_PRIORITY_MIN; //8 bits
}

void SceneShaderForwardClustered::MaterialData::set_next_pass(RID p_pass) {
	next_pass = p_pass;
}

bool SceneShaderForwardClustered::MaterialData::update_parameters(const HashMap<StringName, Variant> &p_parameters, bool p_uniform_dirty, bool p_textures_dirty) {
	displacement_max = -1.0f;
	if (shader_data->declares_displacement_max) {
		const Variant *bound = p_parameters.getptr(SNAME("displacement_max"));
		displacement_max = MAX(float(bound && bound->get_type() != Variant::NIL ? *bound : shader_data->get_default_parameter(SNAME("displacement_max"))), 0.0f);
	}
	if (shader_data->version.is_valid()) {
		RID shader_rid = SceneShaderForwardClustered::singleton->shader.version_get_shader(shader_data->version, 0);

		MutexLock lock(SceneShaderForwardClustered::singleton_mutex);
		const RID old_set = uniform_set;
		const bool changed = update_parameters_uniform_set(p_parameters, p_uniform_dirty, p_textures_dirty, shader_data->uniforms, shader_data->ubo_offsets.ptr(), shader_data->texture_uniforms, shader_data->default_texture_params, shader_data->ubo_size, uniform_set, shader_rid, RenderForwardClustered::MATERIAL_UNIFORM_SET, true, true);
		if (changed || uniform_set != old_set) {
			RendererRD::InstanceStateRD::free_material_set(instance_state_uniform_set); // Made again from the new textures on next use.
		}
		if ((changed || uniform_set != old_set) && visibility_resolve_uniform_set.is_valid()) {
			if (RD::get_singleton()->uniform_set_is_valid(visibility_resolve_uniform_set)) {
				RD::get_singleton()->free_rid(visibility_resolve_uniform_set);
			}
			visibility_resolve_uniform_set = RID();
		}
		return changed;
	} else {
		return false;
	}
}

RID SceneShaderForwardClustered::MaterialData::get_visibility_resolve_uniform_set() {
	if (!shader_data || shader_data->visibility_resolve.version.is_null()) {
		return RID();
	}
	if (visibility_resolve_uniform_set.is_valid() && RD::get_singleton()->uniform_set_is_valid(visibility_resolve_uniform_set)) {
		return visibility_resolve_uniform_set;
	}
	RID shader_rd = SceneShaderForwardClustered::singleton->visibility_resolve_shader.version_get_shader(shader_data->visibility_resolve.version, 0);
	visibility_resolve_uniform_set = create_sibling_uniform_set(shader_data->texture_uniforms, shader_data->ubo_size, shader_rd, RenderForwardClustered::MATERIAL_UNIFORM_SET, true);
	return visibility_resolve_uniform_set;
}

RendererRD::InstanceStateRD::Material SceneShaderForwardClustered::_instance_state_material(RID p_material) {
	RendererRD::InstanceStateRD::Material r;
	MaterialData *md = static_cast<MaterialData *>(RendererRD::MaterialStorage::get_singleton()->material_get_data(p_material, RendererRD::MaterialStorage::SHADER_TYPE_3D));
	if (md && md->shader_data && md->shader_data->instance_state.valid) {
		r.data = md;
		r.program = &md->shader_data->instance_state;
		r.uniform_set = &md->instance_state_uniform_set;
	}
	return r;
}

SceneShaderForwardClustered::MaterialData::~MaterialData() {
	free_parameters_uniform_set(uniform_set);
	RendererRD::InstanceStateRD::free_material_set(instance_state_uniform_set);
	if (visibility_resolve_uniform_set.is_valid() && RD::get_singleton()->uniform_set_is_valid(visibility_resolve_uniform_set)) {
		RD::get_singleton()->free_rid(visibility_resolve_uniform_set);
	}
}

RendererRD::MaterialStorage::MaterialData *SceneShaderForwardClustered::_create_material_func(ShaderData *p_shader) {
	MaterialData *material_data = memnew(MaterialData);
	material_data->shader_data = p_shader;
	//update will happen later anyway so do nothing.
	return material_data;
}

SceneShaderForwardClustered *SceneShaderForwardClustered::singleton = nullptr;
Mutex SceneShaderForwardClustered::singleton_mutex;
Mutex SceneShaderForwardClustered::compiler_mutex;

uint32_t SceneShaderForwardClustered::material_debug_mode_from_environment(int p_pathtracing_debug_mode) {
	// Must match material_debug_is_material_mode() in material_inputs_inc.glsl.
	constexpr int GEOMETRY_NORMALS = 2;
	constexpr int NORMAL_ROUGHNESS = 12;
	constexpr int METALNESS = 14;
	constexpr int EMISSIVE = 21;
	const bool is_material_mode = (p_pathtracing_debug_mode >= GEOMETRY_NORMALS && p_pathtracing_debug_mode <= NORMAL_ROUGHNESS) ||
			(p_pathtracing_debug_mode >= METALNESS && p_pathtracing_debug_mode <= EMISSIVE);
	return is_material_mode ? uint32_t(p_pathtracing_debug_mode) : 0u;
}

SceneShaderForwardClustered::SceneShaderForwardClustered() {
	// there should be only one of these, contained within our RenderFM singleton.
	singleton = this;
}

SceneShaderForwardClustered::~SceneShaderForwardClustered() {
	RendererRD::MaterialStorage *material_storage = RendererRD::MaterialStorage::get_singleton();

	RD::get_singleton()->free_rid(default_vec4_xform_buffer);
	RD::get_singleton()->free_rid(shadow_sampler);
	instance_state_pass.free();
	RD::get_singleton()->free_rid(default_material_feedback_buffer);
	RD::get_singleton()->free_rid(depth_prepass_material_feedback_buffer);

	material_storage->shader_free(overdraw_material_shader);
	material_storage->shader_free(default_shader);
	material_storage->shader_free(debug_shadow_splits_material_shader);

	material_storage->material_free(overdraw_material);
	material_storage->material_free(default_material);
	material_storage->material_free(debug_shadow_splits_material);
}

void SceneShaderForwardClustered::init(const String p_defines) {
	RendererRD::MaterialStorage *material_storage = RendererRD::MaterialStorage::get_singleton();

	emulate_point_size = !RD::get_singleton()->has_feature(RD::SUPPORTS_POINT_SIZE);

	depth_prepass_enabled = GLOBAL_GET("rendering/driver/depth_prepass/enable");

	{
		Vector<ShaderRD::VariantDefine> shader_versions;
		for (uint32_t ubershader = 0; ubershader < 2; ubershader++) {
			const String base_define = ubershader ? "\n#define UBERSHADER\n" : "";
			shader_versions.push_back(ShaderRD::VariantDefine(SHADER_GROUP_BASE, base_define + "\n#define MODE_RENDER_DEPTH\n", true)); // SHADER_VERSION_DEPTH_PASS
			shader_versions.push_back(ShaderRD::VariantDefine(SHADER_GROUP_BASE, base_define + "\n#define MODE_RENDER_DEPTH\n#define MODE_DUAL_PARABOLOID\n", true)); // SHADER_VERSION_DEPTH_PASS_DP
			shader_versions.push_back(ShaderRD::VariantDefine(SHADER_GROUP_BASE, base_define + "\n#define MODE_RENDER_DEPTH\n#define MODE_RENDER_NORMAL_ROUGHNESS\n", true)); // SHADER_VERSION_DEPTH_PASS_WITH_NORMAL_AND_ROUGHNESS
			shader_versions.push_back(ShaderRD::VariantDefine(SHADER_GROUP_ADVANCED, base_define + "\n#define MODE_RENDER_DEPTH\n#define MODE_RENDER_NORMAL_ROUGHNESS\n#define MODE_RENDER_VOXEL_GI\n", false)); // SHADER_VERSION_DEPTH_PASS_WITH_NORMAL_AND_ROUGHNESS_AND_VOXEL_GI
			shader_versions.push_back(ShaderRD::VariantDefine(SHADER_GROUP_MULTIVIEW, base_define + "\n#define USE_MULTIVIEW\n#define MODE_RENDER_DEPTH\n", false)); // SHADER_VERSION_DEPTH_PASS_MULTIVIEW
			shader_versions.push_back(ShaderRD::VariantDefine(SHADER_GROUP_MULTIVIEW, base_define + "\n#define USE_MULTIVIEW\n#define MODE_RENDER_DEPTH\n#define MODE_RENDER_NORMAL_ROUGHNESS\n", false)); // SHADER_VERSION_DEPTH_PASS_WITH_NORMAL_AND_ROUGHNESS_MULTIVIEW
			shader_versions.push_back(ShaderRD::VariantDefine(SHADER_GROUP_ADVANCED_MULTIVIEW, base_define + "\n#define USE_MULTIVIEW\n#define MODE_RENDER_DEPTH\n#define MODE_RENDER_NORMAL_ROUGHNESS\n#define MODE_RENDER_VOXEL_GI\n", false)); // SHADER_VERSION_DEPTH_PASS_WITH_NORMAL_AND_ROUGHNESS_AND_VOXEL_GI_MULTIVIEW
			shader_versions.push_back(ShaderRD::VariantDefine(SHADER_GROUP_ADVANCED, base_define + "\n#define MODE_RENDER_DEPTH\n#define MODE_RENDER_MATERIAL\n", false)); // SHADER_VERSION_DEPTH_PASS_WITH_MATERIAL
			shader_versions.push_back(ShaderRD::VariantDefine(SHADER_GROUP_ADVANCED, base_define + "\n#define MODE_RENDER_DEPTH\n#define MODE_RENDER_SDF\n", false)); // SHADER_VERSION_DEPTH_PASS_WITH_SDF
		}

		Vector<String> color_pass_flags = {
			"\n#define UBERSHADER\n", // SHADER_COLOR_PASS_FLAG_UBERSHADER
			"\n#define MODE_SEPARATE_SPECULAR\n", // SHADER_COLOR_PASS_FLAG_SEPARATE_SPECULAR
			"\n#define USE_LIGHTMAP\n", // SHADER_COLOR_PASS_FLAG_LIGHTMAP
			"\n#define USE_MULTIVIEW\n", // SHADER_COLOR_PASS_FLAG_MULTIVIEW
			"\n#define MOTION_VECTORS\n", // SHADER_COLOR_PASS_FLAG_MOTION_VECTORS
			oit_extinction_revealage() ? "\n#define MODE_OIT\n#define OIT_EXTINCTION\n" : "\n#define MODE_OIT\n", // SHADER_COLOR_PASS_FLAG_OIT
		};

		for (int i = 0; i < SHADER_COLOR_PASS_FLAG_COUNT; i++) {
			String version = "";
			for (int j = 0; (1 << j) < SHADER_COLOR_PASS_FLAG_COUNT; j += 1) {
				if ((1 << j) & i) {
					version += color_pass_flags[j];
				}
			}

			// Assign a group based on what features this pass contains.
			ShaderGroup group = SHADER_GROUP_BASE;
			bool advanced_group = (i & SHADER_COLOR_PASS_FLAG_SEPARATE_SPECULAR) || (i & SHADER_COLOR_PASS_FLAG_LIGHTMAP) || (i & SHADER_COLOR_PASS_FLAG_MOTION_VECTORS);
			bool multiview_group = i & SHADER_COLOR_PASS_FLAG_MULTIVIEW;
			bool oit_group = i & SHADER_COLOR_PASS_FLAG_OIT;
			if (oit_group) {
				// OIT never combines with the specular/motion MRT passes.
				bool oit_valid = !((i & SHADER_COLOR_PASS_FLAG_SEPARATE_SPECULAR) || (i & SHADER_COLOR_PASS_FLAG_MOTION_VECTORS));
				group = !oit_valid ? SHADER_GROUP_OIT_UNUSED : (multiview_group ? SHADER_GROUP_OIT_MULTIVIEW : SHADER_GROUP_OIT);
			} else if (advanced_group && multiview_group) {
				group = SHADER_GROUP_ADVANCED_MULTIVIEW;
			} else if (advanced_group) {
				group = SHADER_GROUP_ADVANCED;
			} else if (multiview_group) {
				group = SHADER_GROUP_MULTIVIEW;
			}

			shader_versions.push_back(ShaderRD::VariantDefine(group, version, false));
		}

		// SHADER_VERSION_RT_CAPTURE. Always reads normals and tangents so every mesh format captures a full TBN.
		shader_versions.push_back(ShaderRD::VariantDefine(SHADER_GROUP_RT_CAPTURE, "\n#define MODE_RENDER_DEPTH\n#define MODE_RT_CAPTURE\n#define NORMAL_USED\n#define TANGENT_USED\n", false));
		// SHADER_VERSION_DEPTH_PASS_WITH_NORMAL_AND_ROUGHNESS_AND_VISIBILITY_IDS and its ubershader.
		shader_versions.push_back(ShaderRD::VariantDefine(SHADER_GROUP_VISIBILITY_IDS, "\n#define MODE_RENDER_DEPTH\n#define MODE_RENDER_NORMAL_ROUGHNESS\n#define MODE_VISIBILITY_IDS\n", false));
		shader_versions.push_back(ShaderRD::VariantDefine(SHADER_GROUP_VISIBILITY_IDS, "\n#define UBERSHADER\n\n#define MODE_RENDER_DEPTH\n#define MODE_RENDER_NORMAL_ROUGHNESS\n#define MODE_VISIBILITY_IDS\n", false));
		// SHADER_VERSION_DEPTH_PASS_MOTION and the other prepass versions with motion vectors (step 3h), each then its ubershader.
		{
			const char *modes[3] = {
				"\n#define MODE_RENDER_DEPTH\n#define MOTION_VECTORS\n#define MOTION_VECTOR_LOCATION 0\n",
				"\n#define MODE_RENDER_DEPTH\n#define MODE_RENDER_NORMAL_ROUGHNESS\n#define MOTION_VECTORS\n#define MOTION_VECTOR_LOCATION 1\n",
				"\n#define MODE_RENDER_DEPTH\n#define MODE_RENDER_NORMAL_ROUGHNESS\n#define MODE_VISIBILITY_IDS\n#define MOTION_VECTORS\n#define MOTION_VECTOR_LOCATION 2\n",
			};
			for (int m = 0; m < 3; m++) {
				shader_versions.push_back(ShaderRD::VariantDefine(SHADER_GROUP_PREPASS_MOTION, modes[m], false));
				shader_versions.push_back(ShaderRD::VariantDefine(SHADER_GROUP_PREPASS_MOTION, String("\n#define UBERSHADER\n") + modes[m], false));
			}
		}
		// SHADER_VERSION_DEPTH_PASS_WITH_VISIBILITY_IDS and SHADER_VERSION_DEPTH_PASS_WITH_VISIBILITY_IDS_MOTION, each then its ubershader.
		DEV_ASSERT(shader_versions.size() == SHADER_VERSION_DEPTH_PASS_WITH_VISIBILITY_IDS);
		for (int m = 0; m < 2; m++) {
			const ShaderGroup group = m ? SHADER_GROUP_DEPTH_VISIBILITY_IDS_MOTION : SHADER_GROUP_DEPTH_VISIBILITY_IDS;
			const String mode = String("\n#define MODE_RENDER_DEPTH\n#define MODE_VISIBILITY_IDS\n") + (m ? "#define MOTION_VECTORS\n#define MOTION_VECTOR_LOCATION 1\n" : "");
			shader_versions.push_back(ShaderRD::VariantDefine(group, mode, false));
			shader_versions.push_back(ShaderRD::VariantDefine(group, "\n#define UBERSHADER\n" + mode, false));
		}
		// SHADER_VERSION_MESH_DEPTH_PASS to SHADER_VERSION_MESH_MAX.
		const String mesh_define = "\n#define USE_MESH_SHADING\n";
		shader_versions.push_back(ShaderRD::VariantDefine(SHADER_GROUP_MESH, mesh_define + "#define MODE_RENDER_DEPTH\n", false));
		shader_versions.push_back(ShaderRD::VariantDefine(SHADER_GROUP_MESH, mesh_define + "#define MODE_RENDER_DEPTH\n#define MODE_RENDER_NORMAL_ROUGHNESS\n", false));
		shader_versions.push_back(ShaderRD::VariantDefine(SHADER_GROUP_MESH, mesh_define + "#define MODE_RENDER_DEPTH\n#define MODE_RENDER_NORMAL_ROUGHNESS\n#define MODE_RENDER_VOXEL_GI\n", false));
		for (int i = 0; i < 4; i++) {
			String version = mesh_define;
			if (i & 1) {
				version += color_pass_flags[1]; // SHADER_COLOR_PASS_FLAG_SEPARATE_SPECULAR
			}
			if (i & 2) {
				version += color_pass_flags[4]; // SHADER_COLOR_PASS_FLAG_MOTION_VECTORS
			}
			shader_versions.push_back(ShaderRD::VariantDefine(SHADER_GROUP_MESH, version, false));
		}
		// SHADER_VERSION_MESH_PAGES_DEPTH_PASS to SHADER_VERSION_MESH_PAGES_SEVEN_MAX: the same, reading streamed pages.
		DEV_ASSERT(shader_versions.size() == SHADER_VERSION_MESH_MAX);
		for (int i = SHADER_VERSION_MESH_DEPTH_PASS; i < SHADER_VERSION_MESH_MAX; i++) {
			const String text = String::utf8(shader_versions[i].text.get_data()) + "#define MESH_PAGES\n";
			shader_versions.push_back(ShaderRD::VariantDefine(SHADER_GROUP_MESH_PAGES, text, false));
		}
		// SHADER_VERSION_MESH_PAGES_DEPTH_PASS_DP, then the seven page versions in multiview.
		shader_versions.push_back(ShaderRD::VariantDefine(SHADER_GROUP_MESH_PAGES, mesh_define + "#define MODE_RENDER_DEPTH\n#define MODE_DUAL_PARABOLOID\n#define MESH_PAGES\n", false));
		DEV_ASSERT(shader_versions.size() == SHADER_VERSION_MESH_PAGES_MULTIVIEW_DEPTH_PASS);
		for (int i = SHADER_VERSION_MESH_DEPTH_PASS; i < SHADER_VERSION_MESH_MAX; i++) {
			const String text = String::utf8(shader_versions[i].text.get_data()) + "#define USE_MULTIVIEW\n#define MESH_PAGES\n";
			shader_versions.push_back(ShaderRD::VariantDefine(SHADER_GROUP_MESH_PAGES_MULTIVIEW, text, false));
		}
		DEV_ASSERT(shader_versions.size() == SHADER_VERSION_MESH_PAGES_MAX);
		// SHADER_VERSION_MESH_PAGES_PREPASS to SHADER_VERSION_MESH_PAGES_PREPASS_MAX.
		for (int i = 0; i < 6; i++) {
			const bool normals = i & 1;
			const bool ids = i / 2 != 1;
			const bool motion = i / 2 != 0;
			String text = mesh_define + "#define MODE_RENDER_DEPTH\n#define MESH_PAGES\n";
			text += normals ? "#define MODE_RENDER_NORMAL_ROUGHNESS\n" : "";
			text += ids ? "#define MODE_VISIBILITY_IDS\n" : "";
			text += motion ? "#define MOTION_VECTORS\n#define MOTION_VECTOR_LOCATION " + itos(int(normals) + int(ids)) + "\n" : String();
			shader_versions.push_back(ShaderRD::VariantDefine(SHADER_GROUP_MESH_PAGES_IDS + i / 2, text, false));
		}
		DEV_ASSERT(shader_versions.size() == SHADER_VERSION_MESH_PAGES_PREPASS_MAX);

		Vector<uint64_t> dynamic_buffers;
		dynamic_buffers.push_back(ShaderRD::DynamicBuffer::encode(RenderForwardClustered::RENDER_PASS_UNIFORM_SET, 2));
		shader.initialize(shader_versions, p_defines, Vector<RD::PipelineImmutableSampler>(), dynamic_buffers);
		visibility_resolve_defines = p_defines;

		if (RD::get_singleton()->get_device_type() == RenderingDeviceEnums::DEVICE_TYPE_CPU && !OS::get_singleton()->has_environment("PIPELINE_CPU_UBERSHADERS")) {
			// On a CPU device draws never use an ubershader (RenderForwardClustered: each waits for its specialised
			// pipeline), so its ubershader variants are not compiled: half of every group a material compiles. The
			// advanced group (enabled with TAA's motion vectors) compiles 20 variants for each of a landscape's 200
			// or so materials on its first drawn frame; skipping the unused half saves about 0.5 GB there.
			// The default material's SDF depth ubershader stays: SDFGI asks for it by name.
			// The shader baker still takes them: an exported game runs on a GPU.
			auto leave_out = [this](int p_variant) {
				shader.set_variant_enabled(p_variant, false);
				shader.set_variant_baked_if_disabled(p_variant);
			};
			for (int i = 0; i < ShaderVersion::SHADER_VERSION_COLOR_PASS; i++) {
				if (i != ShaderVersion::SHADER_VERSION_DEPTH_PASS_WITH_SDF) {
					leave_out(ShaderVersion::SHADER_VERSION_COLOR_PASS + i);
				}
			}
			for (int i = 0; i < SHADER_COLOR_PASS_FLAG_COUNT; i++) {
				if (i & SHADER_COLOR_PASS_FLAG_UBERSHADER) {
					leave_out(ShaderVersion::SHADER_VERSION_COLOR_PASS * 2 + i);
				}
			}
			leave_out(SHADER_VERSION_DEPTH_PASS_WITH_NORMAL_AND_ROUGHNESS_AND_VISIBILITY_IDS_UBERSHADER);
			for (int m = 0; m < 3; m++) {
				leave_out(SHADER_VERSION_DEPTH_PASS_MOTION + m * 2 + 1);
			}
			leave_out(SHADER_VERSION_DEPTH_PASS_WITH_VISIBILITY_IDS + 1);
			leave_out(SHADER_VERSION_DEPTH_PASS_WITH_VISIBILITY_IDS_MOTION + 1);
		}

		if (RendererCompositorRD::get_singleton()->is_xr_enabled()) {
			shader.enable_group(SHADER_GROUP_MULTIVIEW);
		}
	}

	material_storage->shader_set_data_request_function(RendererRD::MaterialStorage::SHADER_TYPE_3D, _create_shader_funcs);
	material_storage->material_set_data_request_function(RendererRD::MaterialStorage::SHADER_TYPE_3D, _create_material_funcs);

	{
		//shader compiler
		ShaderCompiler::DefaultIdentifierActions actions;

		actions.renames["MODEL_MATRIX"] = "read_model_matrix";
		actions.renames["MODEL_NORMAL_MATRIX"] = "model_normal_matrix";
		actions.renames["VIEW_MATRIX"] = "read_view_matrix";
		actions.renames["INV_VIEW_MATRIX"] = "inv_view_matrix";
		actions.renames["PROJECTION_MATRIX"] = "projection_matrix";
		actions.renames["INV_PROJECTION_MATRIX"] = "inv_projection_matrix";
		actions.renames["MODELVIEW_MATRIX"] = "modelview";
		actions.renames["MODELVIEW_NORMAL_MATRIX"] = "modelview_normal";
		actions.renames["MAIN_CAM_INV_VIEW_MATRIX"] = "scene_data.main_cam_inv_view_matrix";

		actions.renames["VERTEX"] = "vertex";
		actions.renames["NORMAL"] = "normal_highp";
		actions.renames["TANGENT"] = "tangent";
		actions.renames["BINORMAL"] = "binormal";
		actions.renames["POSITION"] = "position";
		actions.renames["UV"] = "uv_interp";
		actions.renames["STREAMING_UV"] = "streaming_uv";
		actions.renames["UV2"] = "uv2_interp";
		actions.renames["COLOR"] = "color_interp";
		actions.renames["POINT_SIZE"] = "point_size";
		actions.renames["DISPLACEMENT"] = "displacement";
		actions.renames["DISPLACEMENT_SPACING"] = "displacement_spacing";
		actions.renames["INSTANCE_ID"] = "INSTANCE_INDEX";
		actions.renames["VERTEX_ID"] = "VERTEX_INDEX";
		actions.renames["Z_CLIP_SCALE"] = "z_clip_scale";
		actions.renames["RT_REST_VARIANT"] = "rt_rest_variant";
		actions.renames["RT_REST_TRANSFORM"] = "rt_rest_transform";
		actions.renames["RT_KEEP_0"] = "rt_keep_0";
		actions.renames["RT_KEEP_1"] = "rt_keep_1";
		actions.renames["RT_KEEP_2"] = "rt_keep_2";

		actions.renames["ALPHA_SCISSOR_THRESHOLD"] = "alpha_scissor_threshold";
		actions.renames["ALPHA_HASH_SCALE"] = "alpha_hash_scale";
		actions.renames["OPAQUE_PREPASS_THRESHOLD"] = "opaque_prepass_threshold_out";
		actions.renames["ALPHA_ANTIALIASING_EDGE"] = "alpha_antialiasing_edge";
		actions.renames["ALPHA_TEXTURE_COORDINATE"] = "alpha_texture_coordinate";

		//builtins

		actions.renames["TIME"] = "global_time";
		actions.renames["PREV_TIME"] = "global_prev_time";
		actions.renames["EXPOSURE"] = "(1.0 / scene_data_block.data.emissive_exposure_normalization)";
		actions.renames["PI"] = String::num(Math::PI);
		actions.renames["TAU"] = String::num(Math::TAU);
		actions.renames["E"] = String::num(Math::E);
		actions.renames["OUTPUT_IS_SRGB"] = "SHADER_IS_SRGB";
		actions.renames["CLIP_SPACE_FAR"] = "SHADER_SPACE_FAR";
		actions.renames["IN_SHADOW_PASS"] = "bool(scene_data_block.data.flags & SCENE_DATA_FLAGS_IN_SHADOW_PASS)";
		actions.loop_attributes = true; // SHADER_LOOP_DONT_UNROLL: scene_forward_clustered_inc.glsl
		actions.renames["SHADOW_TEXEL"] = "global_shadow_texel"; // The drawn view's (single-pass cascades: per view).
		actions.renames["PREVIOUS_FRAME"] = "global_previous_frame";
		// Instance state (scene_forward_clustered.glsl, instance_state_read()).
		for (int i = 0; i < 4; i++) {
			actions.renames["INSTANCE_STATE_" + itos(i)] = "instance_state_read(" + itos(i) + "u)";
		}
		actions.renames["INSTANCE_STATE_VALID"] = "instance_state_valid()";
		// One-call motion vectors (step 3g): last frame's half of the state, camera and position.
		for (int i = 0; i < 4; i++) {
			actions.renames["INSTANCE_STATE_PREVIOUS_" + itos(i)] = "instance_state_read_half(" + itos(i) + "u, true)";
		}
		actions.renames["INSTANCE_STATE_PREVIOUS_VALID"] = "instance_state_valid_half(true, global_prev_time)";
		actions.renames["PREVIOUS_VERTEX"] = "global_previous_vertex";
		actions.renames["PREVIOUS_VERTEX_WANTED"] = "global_previous_vertex_wanted";
		actions.renames["PREVIOUS_MAIN_CAM_INV_VIEW_MATRIX"] = "scene_data_block.prev_data.main_cam_inv_view_matrix";
		// True while the path tracer captures the geometry (vertex() run for its BLAS).
		actions.renames["IN_PATH_TRACER"] = "SHADER_IN_PATH_TRACER";
		actions.renames["IN_BAKE_PASS"] = "SHADER_IN_BAKE_PASS";
		actions.renames["IN_RAY_TRACING"] = "false";
		actions.renames["IN_DEPTH_ONLY_PASS"] = "SHADER_IN_DEPTH_ONLY_PASS";
		actions.loop_attributes = true; // SHADER_LOOP_DONT_UNROLL: scene_forward_clustered_inc.glsl
		actions.renames["BAKE_OUTPUT0"] = "bake_output0";
		actions.renames["BAKE_OUTPUT1"] = "bake_output1";
		actions.renames["BAKE_OUTPUT2"] = "bake_output2";
		actions.renames["BAKE_OUTPUT3"] = "bake_output3";
		actions.renames["BAKE_OUTPUT4"] = "bake_output4";
		actions.renames["PAGE_FEEDBACK"] = "page_feedback";
		actions.renames["NEEDS_FULL_HIT"] = "needs_full_hit_unused";
		actions.renames["CAMERA_CUTOUT_REACH"] = "(!sc_camera_cutout_off())";
		for (int i = 0; i < RSE::SHADER_REGION_GATE_MAX; i++) {
			actions.renames["REGION_REACH" + itos(i)] = "(!sc_region_off(" + itos(i) + "u))";
		}
		actions.renames["IN_ANY_HIT"] = "false";
		actions.renames["IN_SHAPED_HIT"] = "false";
		actions.renames["STOCHASTIC_FILTERING"] = "bool(scene_data_block.data.flags & SCENE_DATA_FLAGS_STOCHASTIC_FILTERING)";
		actions.renames["STOCHASTIC_RANDOM"] = "stochastic_random()";
		actions.renames["IN_RT_CAGE"] = "SHADER_IN_RT_CAGE"; // True only in the path tracer's cage corner captures (rt_capture_inc.glsl).
		actions.renames["IN_RT_REST"] = "SHADER_IN_RT_REST"; // True only in the path tracer's rest captures (rt_capture_inc.glsl).
		actions.renames["IN_CLUSTER_PAGES"] = "in_cluster_pages"; // True in the paged mesh variants (scene_forward_clustered_inc.glsl).
		actions.renames["VIEWPORT_SIZE"] = "read_viewport_size";

		actions.renames["FRAGCOORD"] = "FS_FRAG_COORD";
		actions.renames["DITHER_COORD"] = "dither_coord(FS_FRAG_COORD.xy, scene_data.dither_origin)"; // The drawn view's (single-pass cascades).
		actions.renames["FRONT_FACING"] = "gl_FrontFacing";
		actions.renames["NORMAL_MAP"] = "normal_map";
		actions.renames["NORMAL_MAP_DEPTH"] = "normal_map_depth";
		actions.renames["BENT_NORMAL_MAP"] = "bent_normal_map";
		actions.renames["ALBEDO"] = "albedo_highp";
		actions.renames["ALPHA"] = "alpha_highp";
		actions.renames["PREMUL_ALPHA_FACTOR"] = "premul_alpha";
		actions.renames["METALLIC"] = "metallic_highp";
		actions.renames["SPECULAR"] = "specular";
		actions.renames["ROUGHNESS"] = "roughness_highp";
		actions.renames["RIM"] = "rim";
		actions.renames["RIM_TINT"] = "rim_tint";
		actions.renames["CLEARCOAT"] = "clearcoat";
		actions.renames["CLEARCOAT_ROUGHNESS"] = "clearcoat_roughness";
		actions.renames["SPECULAR_NORMAL"] = "specular_normal";
		actions.renames["ANISOTROPY"] = "anisotropy";
		actions.renames["ANISOTROPY_FLOW"] = "anisotropy_flow";
		actions.renames["SSS_STRENGTH"] = "sss_strength";
		actions.renames["SSS_TRANSMITTANCE_COLOR"] = "transmittance_color";
		actions.renames["SSS_TRANSMITTANCE_DEPTH"] = "transmittance_depth";
		actions.renames["SSS_TRANSMITTANCE_BOOST"] = "transmittance_boost";
		actions.renames["BACKLIGHT"] = "backlight";
		actions.renames["AO"] = "ao";
		actions.renames["AO_LIGHT_AFFECT"] = "ao_light_affect";
		actions.renames["EMISSION"] = "emission";
		actions.renames["EMISSION_INDIRECT"] = "emission_indirect";
		actions.renames["TRANSMISSION"] = "transmission";
		actions.renames["IOR"] = "ior";
		actions.renames["ABSORPTION"] = "absorption";
		actions.renames["SCATTERING"] = "scattering";
		actions.renames["SCATTERING_ANISOTROPY"] = "scattering_anisotropy";
		actions.renames["HAIR"] = "hair";
		actions.renames["HAIR_ABSORPTION"] = "hair_absorption";
		actions.renames["HAIR_ROUGHNESS"] = "hair_roughness";
		actions.renames["POINT_COORD"] = "point_coord";
		actions.renames["INSTANCE_CUSTOM"] = "instance_custom";
		actions.renames["ASSEMBLY_MATRIX"] = "assembly_matrix";
		actions.renames["ASSEMBLY_PART_MATRIX"] = "assembly_part_matrix";
		actions.renames["ASSEMBLY_CUSTOM"] = "assembly_custom";
		actions.renames["SCREEN_UV"] = "screen_uv";
		actions.renames["SCENE_DEPTH"] = "scene_depth_fetch()";
		actions.renames["DEPTH"] = "gl_FragDepth";
		actions.renames["FOG"] = "fog";
		actions.renames["RADIANCE"] = "custom_radiance";
		actions.renames["IRRADIANCE"] = "custom_irradiance";
		actions.renames["SIX_WAY_RTB"] = "six_way_rtb";
		actions.renames["SIX_WAY_LBF"] = "six_way_lbf";
		actions.renames["BONE_INDICES"] = "bone_attrib";
		actions.renames["BONE_WEIGHTS"] = "weight_attrib";
		actions.renames["CUSTOM0"] = "custom0_attrib";
		actions.renames["CUSTOM1"] = "custom1_attrib";
		actions.renames["CUSTOM2"] = "custom2_attrib";
		actions.renames["CUSTOM3"] = "custom3_attrib";
		actions.renames["LIGHT_VERTEX"] = "light_vertex";
		actions.renames["DIRECTIONAL_SHADOW_OFFSET"] = "directional_shadow_offset";
		actions.renames["sun_visibility"] = "sun_visibility";
		actions.renames["sun_visibility_off_screen"] = "sun_visibility_off_screen";
		actions.renames["sun_direction"] = "sun_direction";
		actions.renames["relief_sun_direction"] = "relief_sun_direction";
		actions.renames["vertex_sun_direction"] = "vertex_sun_direction";
		actions.renames["vertex_sun_light"] = "vertex_sun_light";
		actions.renames["vertex_sky_light"] = "vertex_sky_light";
		actions.renames["vertex_sky_reflection"] = "vertex_sky_reflection";
		actions.renames["SUN_SHADOW"] = "sun_shadow";
		actions.renames["GROUND_BOUNCE"] = "ground_bounce";
		actions.renames["GROUND_SUN"] = "ground_sun";
		actions.renames["SKY_VISIBILITY"] = "sky_visibility";
		actions.renames["POSITIONAL_SHADOW_OFFSET"] = "positional_shadow_offset";

		actions.renames["NODE_POSITION_WORLD"] = "read_model_matrix[3].xyz";
		actions.renames["CAMERA_POSITION_WORLD"] = "inv_view_matrix[3].xyz";
		actions.renames["CAMERA_DIRECTION_WORLD"] = "inv_view_matrix[2].xyz";
		actions.renames["CAMERA_VISIBLE_LAYERS"] = "scene_data.camera_visible_layers";
		actions.renames["NODE_POSITION_VIEW"] = "(read_view_matrix * read_model_matrix)[3].xyz";

		actions.renames["IS_MULTIVIEW"] = "OUTPUT_IS_MULTIVIEW";
		actions.renames["VIEW_INDEX"] = "ViewIndex";
		actions.renames["VIEW_MONO_LEFT"] = "0";
		actions.renames["VIEW_RIGHT"] = "1";
		actions.renames["EYE_OFFSET"] = "eye_offset";

		//for light
		actions.renames["VIEW"] = "view_highp";
		actions.renames["SPECULAR_AMOUNT"] = "specular_amount_highp";
		actions.renames["LIGHT_COLOR"] = "light_color_highp";
		actions.renames["LIGHT_IS_DIRECTIONAL"] = "is_directional";
		actions.renames["LIGHT_IS_AREA"] = "is_area";
		actions.renames["LIGHT_AREA_DIFFUSE_MULTIPLIER"] = "area_diffuse";
		actions.renames["LIGHT_AREA_SPECULAR_MULTIPLIER"] = "area_specular";
		actions.renames["LIGHT"] = "light_highp";
		actions.renames["ATTENUATION"] = "attenuation_highp";
		actions.renames["DIFFUSE_LIGHT"] = "diffuse_light_highp";
		actions.renames["SPECULAR_LIGHT"] = "specular_light_highp";

		ShaderTypes::add_raster_ray_renames(actions.renames);

		actions.usage_defines["NORMAL"] = "#define NORMAL_USED\n";
		actions.usage_defines["TANGENT"] = "#define TANGENT_USED\n";
		actions.usage_defines["BINORMAL"] = "@TANGENT";
		actions.usage_defines["RIM"] = "#define LIGHT_RIM_USED\n";
		actions.usage_defines["RIM_TINT"] = "@RIM";
		actions.usage_defines["CLEARCOAT"] = "#define LIGHT_CLEARCOAT_USED\n";
		actions.usage_defines["CLEARCOAT_ROUGHNESS"] = "@CLEARCOAT";
		actions.usage_defines["ANISOTROPY"] = "#define LIGHT_ANISOTROPY_USED\n";
		actions.usage_defines["ANISOTROPY_FLOW"] = "@ANISOTROPY";
		actions.usage_defines["AO"] = "#define AO_USED\n";
		actions.usage_defines["AO_LIGHT_AFFECT"] = "#define AO_USED\n";
		actions.usage_defines["GROUND_BOUNCE"] = "#define GROUND_BOUNCE_USED\n";
		actions.usage_defines["GROUND_SUN"] = "@GROUND_BOUNCE";
		actions.usage_defines["SKY_VISIBILITY"] = "@GROUND_BOUNCE";
		actions.usage_defines["UV"] = "#define UV_USED\n";
		actions.usage_defines["STREAMING_UV"] = "#define STREAMING_UV_USED\n";
		actions.usage_defines["PAGE_FEEDBACK"] = "#define PAGE_FEEDBACK_USED\n";
		actions.usage_defines["UV2"] = "#define UV2_USED\n";
		actions.usage_defines["BONE_INDICES"] = "#define BONES_USED\n";
		actions.usage_defines["BONE_WEIGHTS"] = "#define WEIGHTS_USED\n";
		actions.usage_defines["CUSTOM0"] = "#define CUSTOM0_USED\n";
		actions.usage_defines["CUSTOM1"] = "#define CUSTOM1_USED\n";
		actions.usage_defines["CUSTOM2"] = "#define CUSTOM2_USED\n";
		actions.usage_defines["CUSTOM3"] = "#define CUSTOM3_USED\n";
		actions.usage_defines["NORMAL_MAP"] = "#define NORMAL_MAP_USED\n";
		actions.usage_defines["NORMAL_MAP_DEPTH"] = "@NORMAL_MAP";
		actions.usage_defines["BENT_NORMAL_MAP"] = "#define BENT_NORMAL_MAP_USED\n";
		actions.usage_defines["COLOR"] = "#define COLOR_USED\n";
		actions.usage_defines["INSTANCE_CUSTOM"] = "#define ENABLE_INSTANCE_CUSTOM\n";
		actions.usage_defines["POSITION"] = "#define OVERRIDE_POSITION\n";
		actions.usage_defines["LIGHT_VERTEX"] = "#define LIGHT_VERTEX_USED\n";
		actions.usage_defines["Z_CLIP_SCALE"] = "#define Z_CLIP_SCALE_USED\n";
		actions.usage_defines["PREVIOUS_VERTEX"] = "#define PREVIOUS_VERTEX_USED\n";
		actions.usage_defines["RT_REST_VARIANT"] = "#define RT_REST_VARIANT_USED\n";
		actions.usage_defines["RT_REST_TRANSFORM"] = "#define RT_REST_TRANSFORM_USED\n";
		actions.usage_defines["RT_KEEP_0"] = "#define RT_KEEP_USED\n";
		actions.usage_defines["RT_KEEP_1"] = "@RT_KEEP_0";
		actions.usage_defines["RT_KEEP_2"] = "@RT_KEEP_0";
		actions.usage_defines["LIGHT_AREA_DIFFUSE_MULTIPLIER"] = "#define AREA_LIGHT_CODE_USED\n";
		actions.usage_defines["LIGHT_AREA_SPECULAR_MULTIPLIER"] = "@LIGHT_AREA_DIFFUSE_MULTIPLIER";
		actions.usage_defines["LIGHT_IS_AREA"] = "@LIGHT_AREA_DIFFUSE_MULTIPLIER";

		actions.usage_defines["ALPHA_SCISSOR_THRESHOLD"] = "#define ALPHA_SCISSOR_USED\n";
		actions.usage_defines["ALPHA_HASH_SCALE"] = "#define ALPHA_HASH_USED\n";
		actions.usage_defines["OPAQUE_PREPASS_THRESHOLD"] = "#define OPAQUE_PREPASS_THRESHOLD_USED\n";
		actions.usage_defines["ALPHA_ANTIALIASING_EDGE"] = "#define ALPHA_ANTIALIASING_EDGE_USED\n";
		actions.usage_defines["ALPHA_TEXTURE_COORDINATE"] = "@ALPHA_ANTIALIASING_EDGE";
		actions.usage_defines["PREMUL_ALPHA_FACTOR"] = "#define PREMUL_ALPHA_USED\n";

		actions.usage_defines["SSS_STRENGTH"] = "#define ENABLE_SSS\n";
		actions.usage_defines["SSS_TRANSMITTANCE_DEPTH"] = "#define ENABLE_TRANSMITTANCE\n";
		actions.usage_defines["BACKLIGHT"] = "#define LIGHT_BACKLIGHT_USED\n";
		actions.usage_defines["SCREEN_UV"] = "#define SCREEN_UV_USED\n";

		actions.usage_defines["FOG"] = "#define CUSTOM_FOG_USED\n";
		actions.usage_defines["RADIANCE"] = "#define CUSTOM_RADIANCE_USED\n";
		actions.usage_defines["IRRADIANCE"] = "#define CUSTOM_IRRADIANCE_USED\n";
		actions.usage_defines["SIX_WAY_RTB"] = "#define SIX_WAY_USED\n#define TANGENT_USED\n#define NORMAL_USED\n";
		actions.usage_defines["SIX_WAY_LBF"] = "@SIX_WAY_RTB";

		actions.usage_defines["MODEL_MATRIX"] = "#define MODEL_MATRIX_USED\n";

		actions.usage_defines["POINT_SIZE"] = "#define POINT_SIZE_USED\n";
		actions.usage_defines["DISPLACEMENT_SPACING"] = "#define DISPLACEMENT_SPACING_USED\n";
		actions.usage_defines["DISPLACEMENT"] = "#define DISPLACEMENT_USED\n#ifndef NORMAL_USED\n#define NORMAL_USED\n#endif\n"; // It moves the point along NORMAL.
		actions.usage_defines["POINT_COORD"] = "#define POINT_COORD_USED\n";

		actions.usage_defines["DISCARD"] = "#define DISCARD_USED\n";
		actions.usage_defines["DEPTH"] = "#define DEPTH_USED\n";

		actions.render_mode_defines["skip_vertex_transform"] = "#define SKIP_TRANSFORM_USED\n";
		actions.render_mode_defines["world_vertex_coords"] = "#define VERTEX_WORLD_COORDS_USED\n";
		actions.render_mode_defines["ensure_correct_normals"] = "#define ENSURE_CORRECT_NORMALS\n";
		actions.render_mode_defines["cull_front"] = "#define DO_SIDE_CHECK\n";
		actions.render_mode_defines["cull_disabled"] = "#define DO_SIDE_CHECK\n";
		actions.render_mode_defines["particle_trails"] = "#define USE_PARTICLE_TRAILS\n";
		actions.render_mode_defines["thin_shadow_caster"] = "#define THIN_SHADOW_CASTER\n";
		actions.render_mode_defines["depth_prepass_alpha"] = "#define USE_OPAQUE_PREPASS\n";

		actions.render_mode_defines["depth_draw_never"] = "#define DEPTH_DRAW_NEVER_USED\n";
		actions.render_mode_defines["depth_draw_always"] = "#define DEPTH_DRAW_ALWAYS_USED\n";
		actions.render_mode_defines["depth_test_disabled"] = "#define DEPTH_TEST_DISABLED_USED\n";
		actions.stencil_mode_defines["write"] = "#define STENCIL_WRITE_USED\n";
		actions.stencil_mode_defines["write_depth_fail"] = "#define STENCIL_WRITE_USED\n";
		actions.render_mode_defines["billboard"] = "#define BILLBOARD_ENABLED\n";
		actions.render_mode_defines["billboard_y"] = "#define BILLBOARD_FIXED_Y\n";
		actions.render_mode_defines["billboard_particles"] = "#define BILLBOARD_PARTICLES\n";
		actions.render_mode_defines["billboard_keep_scale"] = "#define BILLBOARD_KEEP_SCALE\n";
		actions.render_mode_defines["fixed_size"] = "#define FIXED_SIZE_USED\n";

		actions.render_mode_defines["diffuse_burley"] = ShaderRD::setting_define("rendering/shading/overrides/force_lambert_over_burley", [](const Variant &p_value) {
			return bool(p_value) ? String() : String("#define DIFFUSE_BURLEY");
		});

		actions.render_mode_defines["diffuse_lambert_wrap"] = "#define DIFFUSE_LAMBERT_WRAP\n";
		actions.render_mode_defines["diffuse_toon"] = "#define DIFFUSE_TOON\n";

		actions.render_mode_defines["sss_mode_skin"] = "#define SSS_MODE_SKIN\n";

		actions.render_mode_defines["specular_schlick_ggx"] = "#define SPECULAR_SCHLICK_GGX\n";

		actions.render_mode_defines["specular_toon"] = "#define SPECULAR_TOON\n";
		actions.render_mode_defines["specular_disabled"] = "#define SPECULAR_DISABLED\n";
		actions.render_mode_defines["shadows_disabled"] = "#define SHADOWS_DISABLED\n";
		actions.render_mode_defines["screen_space_shadows_disabled"] = "#define SCREEN_SPACE_SHADOWS_DISABLED\n";
		actions.render_mode_defines["ambient_light_disabled"] = "#define AMBIENT_LIGHT_DISABLED\n";
		actions.render_mode_defines["shadow_to_opacity"] = "#define USE_SHADOW_TO_OPACITY\n";
		actions.render_mode_defines["unshaded"] = "#define MODE_UNSHADED\n";

		// Forcing vertex shading defines it for every shader; the same define again is fine.
		actions.render_mode_defines["vertex_lighting"] = "#define USE_VERTEX_LIGHTING\n";

		actions.render_mode_defines["debug_shadow_splits"] = "#define DEBUG_DRAW_PSSM_SPLITS\n";
		actions.render_mode_defines["fog_disabled"] = "#define FOG_DISABLED\n";

		actions.render_mode_defines["specular_occlusion_disabled"] = "#define SPECULAR_OCCLUSION_DISABLED\n";

		actions.base_texture_binding_index = 1;
		actions.texture_layout_set = RenderForwardClustered::MATERIAL_UNIFORM_SET;
		actions.base_uniform_string = "material.";
		actions.base_varying_index = 15;

		actions.default_filter = ShaderLanguage::FILTER_LINEAR_MIPMAP;
		actions.default_repeat = ShaderLanguage::REPEAT_ENABLE;
		actions.global_buffer_array_variable = "global_shader_uniforms.data";
		// instance_index_interp carries a GPU-culled MultiMesh record's visibility fade in its top byte (step 4).
		actions.instance_uniform_index_variable = "instances.data[instance_index_interp & 0xFFFFFFu].instance_uniforms_ofs";

		actions.check_multiview_samplers = true;
		actions.screen_texture_second_layer = true;

		compiler.initialize(actions);

		// The visibility resolve's compile (docs/ideas/visibility-buffer.md, phase 2): vertex() runs in the fragment stage.
		ShaderCompiler::DefaultIdentifierActions resolve_actions = actions;
		resolve_actions.suppress_varying_io = true;
		resolve_actions.emit_varying_resolve_macros = true;
		resolve_actions.renames["FRAGCOORD"] = "vs_frag_coord";
		resolve_actions.renames["DITHER_COORD"] = "vs_frag_coord.xy";
		resolve_actions.renames["FRONT_FACING"] = "vs_front_facing";
		visibility_resolve_compiler.initialize(resolve_actions);

		// The compute rasterizer's: vertex() alone, its outputs plain globals.
		ShaderCompiler::DefaultIdentifierActions raster_actions = actions;
		raster_actions.suppress_varying_io = true;
		compute_raster_compiler.initialize(raster_actions);
	}

	instance_state_pass.initialize(_instance_state_material);

	{
		//default material and shader
		default_shader = material_storage->shader_allocate();
		material_storage->shader_initialize(default_shader);
		material_storage->shader_set_code(default_shader, R"(
// Default 3D material shader (Forward+).

shader_type spatial;

void vertex() {
	ROUGHNESS = 0.8;
}

void fragment() {
	ALBEDO = vec3(0.6);
	ROUGHNESS = 0.8;
	METALLIC = 0.2;
}
)");
		default_material = material_storage->material_allocate();
		material_storage->material_initialize(default_material);
		material_storage->material_set_shader(default_material, default_shader);

		MaterialData *md = static_cast<MaterialData *>(material_storage->material_get_data(default_material, RendererRD::MaterialStorage::SHADER_TYPE_3D));
		default_shader_rd = md->shader_data->get_shader_variant(PIPELINE_VERSION_COLOR_PASS, 0, false);

		default_material_shader_ptr = md->shader_data;
		default_material_uniform_set = md->uniform_set;
	}

	{
		overdraw_material_shader = material_storage->shader_allocate();
		material_storage->shader_initialize(overdraw_material_shader);
		// Use relatively low opacity so that more "layers" of overlapping objects can be distinguished.
		material_storage->shader_set_code(overdraw_material_shader, R"(
// 3D editor Overdraw debug draw mode shader (Forward+).

shader_type spatial;

render_mode blend_add, unshaded, fog_disabled;

void fragment() {
	ALBEDO = vec3(0.4, 0.8, 0.8);
	ALPHA = 0.1;
}
)");
		overdraw_material = material_storage->material_allocate();
		material_storage->material_initialize(overdraw_material);
		material_storage->material_set_shader(overdraw_material, overdraw_material_shader);

		MaterialData *md = static_cast<MaterialData *>(material_storage->material_get_data(overdraw_material, RendererRD::MaterialStorage::SHADER_TYPE_3D));
		overdraw_material_shader_ptr = md->shader_data;
		overdraw_material_uniform_set = md->uniform_set;
	}

	{
		debug_shadow_splits_material_shader = material_storage->shader_allocate();
		material_storage->shader_initialize(debug_shadow_splits_material_shader);
		material_storage->shader_set_code(debug_shadow_splits_material_shader, R"(
// 3D debug shadow splits mode shader (Forward+).

shader_type spatial;

render_mode debug_shadow_splits, fog_disabled;

void fragment() {
	ALBEDO = vec3(1.0, 1.0, 1.0);
}
)");
		debug_shadow_splits_material = material_storage->material_allocate();
		material_storage->material_initialize(debug_shadow_splits_material);
		material_storage->material_set_shader(debug_shadow_splits_material, debug_shadow_splits_material_shader);

		MaterialData *md = static_cast<MaterialData *>(material_storage->material_get_data(debug_shadow_splits_material, RendererRD::MaterialStorage::SHADER_TYPE_3D));
		debug_shadow_splits_material_shader_ptr = md->shader_data;
		debug_shadow_splits_material_uniform_set = md->uniform_set;
	}

	{
		BitField<RD::BufferCreationBits> xform_flags = 0;
		if (RD::get_singleton()->has_feature(RD::SUPPORTS_BUFFER_DEVICE_ADDRESS)) {
			xform_flags.set_flag(RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT); // Captures without records name it.
		}
		default_vec4_xform_buffer = RD::get_singleton()->storage_buffer_create(256, Span<uint8_t>(), 0, xform_flags);
		default_material_feedback_buffer = RD::get_singleton()->storage_buffer_create(256);
		depth_prepass_material_feedback_buffer = RD::get_singleton()->storage_buffer_create(256);
		RD::get_singleton()->storage_buffer_set_stand_in(default_material_feedback_buffer);
		RD::get_singleton()->storage_buffer_set_stand_in(depth_prepass_material_feedback_buffer);
		Vector<RD::Uniform> uniforms;
		RD::Uniform u;
		u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
		u.append_id(default_vec4_xform_buffer);
		u.binding = 0;
		uniforms.push_back(u);
		RD::Uniform us;
		us.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
		us.binding = 1;
		us.append_id(RendererRD::MeshStorage::get_singleton()->get_instance_state_dummy_buffer());
		uniforms.push_back(us);
		RD::Uniform ua;
		ua.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
		ua.binding = 2; // No mesh parts' records.
		ua.append_id(RendererRD::MeshStorage::get_singleton()->get_instance_state_dummy_buffer());
		uniforms.push_back(ua);

		default_vec4_xform_uniform_set = RD::get_singleton()->uniform_set_create(uniforms, default_shader_rd, RenderForwardClustered::TRANSFORMS_UNIFORM_SET);
	}
	{
		RD::SamplerState sampler;
		sampler.mag_filter = RD::SAMPLER_FILTER_LINEAR;
		sampler.min_filter = RD::SAMPLER_FILTER_LINEAR;
		sampler.enable_compare = true;
		sampler.compare_op = RD::COMPARE_OP_GREATER;
		shadow_sampler = RD::get_singleton()->sampler_create(sampler);
	}
}

void SceneShaderForwardClustered::set_default_specialization(const ShaderSpecialization &p_specialization) {
	default_specialization = p_specialization;

	// Loading threads add shaders meanwhile. Cleared outside the lock, as clearing waits for pipeline compiles that take
	// it; shaders are freed on this thread, but for one whose code changes its type.
	LocalVector<ShaderData *> shaders;
	{
		MutexLock lock(singleton_mutex);
		for (SelfList<ShaderData> *E = shader_list.first(); E; E = E->next()) {
			shaders.push_back(E->self());
		}
	}
	for (ShaderData *shader_data : shaders) {
		shader_data->pipeline_hash_map.clear_pipelines();
	}
}

void SceneShaderForwardClustered::enable_multiview_shader_group() {
	shader.enable_group(SHADER_GROUP_MULTIVIEW);
}

// Weighted blended OIT's revealage as summed optical depth (extinction): Activision, "Adaptive Voxel-Based
// Order-Independent Transparency" (SIGGRAPH 2025 Advances) keeps -log(1 - alpha) in an additive target and resolves
// exp(-sum), as moment-based OIT's zeroth moment does (Muenstermann et al., I3D 2018). The product of (1 - alpha) is
// the same number; both targets then blend alike (ONE/ONE), and the sum needs no multiply blend.
bool SceneShaderForwardClustered::oit_extinction_revealage() {
	static const bool enabled = bool(GLOBAL_GET("rendering/oit/extinction_revealage"));
	return enabled;
}

void SceneShaderForwardClustered::enable_oit_shader_group(bool p_needs_multiview) {
	if (p_needs_multiview || RendererCompositorRD::get_singleton()->is_xr_enabled()) {
		shader.enable_group(SHADER_GROUP_OIT_MULTIVIEW);
	}
	shader.enable_group(SHADER_GROUP_OIT);
}

void SceneShaderForwardClustered::enable_visibility_ids_shader_group() {
	shader.enable_group(SHADER_GROUP_VISIBILITY_IDS);
}

void SceneShaderForwardClustered::enable_depth_visibility_ids_shader_group(bool p_motion) {
	shader.enable_group(SHADER_GROUP_DEPTH_VISIBILITY_IDS);
	if (p_motion) {
		shader.enable_group(SHADER_GROUP_DEPTH_VISIBILITY_IDS_MOTION);
	}
}

void SceneShaderForwardClustered::enable_prepass_motion_shader_group() {
	shader.enable_group(SHADER_GROUP_PREPASS_MOTION);
}

void SceneShaderForwardClustered::enable_advanced_shader_group(bool p_needs_multiview) {
	if (p_needs_multiview || RendererCompositorRD::get_singleton()->is_xr_enabled()) {
		shader.enable_group(SHADER_GROUP_ADVANCED_MULTIVIEW);
	}
	shader.enable_group(SHADER_GROUP_ADVANCED);
}

bool SceneShaderForwardClustered::is_multiview_shader_group_enabled() const {
	return shader.is_group_enabled(SHADER_GROUP_MULTIVIEW);
}

RID SceneShaderForwardClustered::get_default_shader_rd(bool p_is_multiview) {
	if (!p_is_multiview) {
		return default_shader_rd;
	}
	if (default_multiview_shader_rd.is_null()) {
		RendererRD::MaterialStorage *material_storage = RendererRD::MaterialStorage::get_singleton();
		ERR_FAIL_NULL_V(material_storage, RID());
		ERR_FAIL_COND_V(default_material.is_null(), RID());
		MaterialData *md = static_cast<MaterialData *>(material_storage->material_get_data(default_material, RendererRD::MaterialStorage::SHADER_TYPE_3D));
		ERR_FAIL_NULL_V(md, RID());
		default_multiview_shader_rd = md->shader_data->get_shader_variant(PIPELINE_VERSION_COLOR_PASS, PIPELINE_COLOR_PASS_FLAG_MULTIVIEW, false);
	}
	return default_multiview_shader_rd;
}

bool SceneShaderForwardClustered::is_advanced_shader_group_enabled(bool p_multiview) const {
	if (p_multiview) {
		return shader.is_group_enabled(SHADER_GROUP_ADVANCED_MULTIVIEW);
	} else {
		return shader.is_group_enabled(SHADER_GROUP_ADVANCED);
	}
}

bool SceneShaderForwardClustered::is_oit_shader_group_enabled() const {
	return shader.is_group_enabled(SHADER_GROUP_OIT);
}

uint32_t SceneShaderForwardClustered::get_pipeline_compilations(RSE::PipelineSource p_source) {
	MutexLock lock(SceneShaderForwardClustered::singleton_mutex);
	return pipeline_compilations[p_source];
}
