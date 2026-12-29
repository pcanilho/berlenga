/**************************************************************************/
/*  scene_shader_raytracing.cpp                                           */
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

#include "scene_shader_raytracing.h"

#include "render_raytracing_volumes.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/error/error_macros.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/math/math_defs.h"
#include "core/os/os.h"
#include "core/os/thread.h"
#include "core/string/string_builder.h"
#include "core/templates/safe_refcount.h"
#include "core/version.h"
#include "servers/rendering/renderer_rd/forward_clustered/render_forward_clustered.h"
#include "servers/rendering/renderer_rd/forward_clustered/render_raytracing_clusters.h"
#include "servers/rendering/renderer_rd/renderer_compositor_rd.h"
#include "servers/rendering/renderer_rd/storage_rd/material_storage.h"
#include "servers/rendering/rendering_compile_counters.h"
#include "servers/rendering/rendering_perf_features.h"
#include "servers/rendering/rendering_rt_material_state.h"
#include "servers/rendering/rendering_server_globals.h"
#include "servers/rendering/shader_types.h"
#include "servers/rendering/storage/environment_storage.h"

#include <cstring>

// Set for a material that writes HAIR (usage define, kept in its render_mode_defines).
#define RT_HAIR_USED_DEFINE "#define HAIR_USED"
// Set for a material that reads RAY_CHEAP_HIT (usage define, kept in its render_mode_defines).
#define RT_CHEAP_HIT_USED_DEFINE "#define RAY_CHEAP_HIT_USED"
// The same for RAY_IS_DIFFUSE.
#define RT_DIFFUSE_HIT_USED_DEFINE "#define RAY_IS_DIFFUSE_USED"

using namespace RendererSceneRenderImplementation;

static void _dump_failed_shader(const String &p_source, const String &p_label, const String &p_error = String()) {
	String tmp_dir = OS::get_singleton()->get_temp_path();
	String path = tmp_dir.path_join("rt_shader_" + p_label + ".glsl");
	Ref<FileAccess> f = FileAccess::open(path, FileAccess::WRITE);
	if (f.is_valid()) {
		f->store_string(p_source);
		WARN_PRINT("Dumped failed shader to: " + path);
	}
	Ref<FileAccess> ef = FileAccess::open(path + ".err.txt", FileAccess::WRITE);
	if (ef.is_valid()) {
		ef->store_string(p_error.is_empty() ? String("(no error text reported)") : p_error);
	}
}

namespace {

struct RaygenShaderOption {
	uint32_t rt_flag_mask;
	const char *define_snippet;
};

// Variant index is a uint32 bitmask: bit i selects RAYGEN_SHADER_OPTIONS[i].
// Add entries here to grow the raygen permutation set (2^N variants).
static constexpr RaygenShaderOption RAYGEN_SHADER_OPTIONS[] = {
	{ SceneShaderRaytracing::RT_FLAG_DLSS_RR_ENABLED, "#define DLSS_RR_ENABLED\n" },
	{ SceneShaderRaytracing::RT_FLAG_SER_ENABLED, "#define USE_SER\n" },
	{ SceneShaderRaytracing::RT_FLAG_RAY_QUERY_SHADOWS_ENABLED, "#define USE_RAY_QUERY_SHADOWS\n" },

};

static constexpr uint32_t RAYGEN_SHADER_OPTION_COUNT = sizeof(RAYGEN_SHADER_OPTIONS) / sizeof(RAYGEN_SHADER_OPTIONS[0]);

static uint32_t _raygen_variant_from_rt_flags(uint32_t p_rt_flags) {
	uint32_t variant = 0;
	for (uint32_t i = 0; i < RAYGEN_SHADER_OPTION_COUNT; i++) {
		if (p_rt_flags & RAYGEN_SHADER_OPTIONS[i].rt_flag_mask) {
			variant |= (1u << i);
		}
	}
	return variant;
}

// Returns the GLSL preamble for the variant identified by p_variant_mask.
// Each set bit i activates RAYGEN_SHADER_OPTIONS[i].define_snippet.
static String _raygen_variant_preamble(uint32_t p_variant_mask) {
	String preamble = "\n";
	for (uint32_t opt = 0; opt < RAYGEN_SHADER_OPTION_COUNT; opt++) {
		if (p_variant_mask & (1u << opt)) {
			preamble += RAYGEN_SHADER_OPTIONS[opt].define_snippet;
		}
	}
	return preamble;
}

} // namespace

// Shadow rays as inline ray queries (rendering/pathtracing/inline_shadow_rays; use_simple_shadows is its older
// name). Read every frame, so a project or a bench can switch it while running.
// inline_shadow_rays_auto: also inline while no traced material needs its own any-hit for shadows (last frame's), no
// procedural instance and no swept spheres exist. The query then decides every candidate itself, with no callable
// and no pipeline fallback, which is where it beats the traced ray (no any-hit launch, no payload, no live state saved
// around a nested trace: NVIDIA RTX best practices; RTXPT traces visibility inline). A custom cut-out other than the
// albedo's (grass back lighting, fire) turns it back to traced rays the next frame. Either way the image is the same.
// inline_shadow_rays_auto_thin_casters: grass blades and leaves whose material tells the light they let through
// (thin_shadow_light_by_material) need no shader either, and do not count (RenderRaytracing::_refresh_custom_shader_slots()).
bool SceneShaderRaytracing::use_inline_shadow_rays() {
	if (bool(GLOBAL_GET_CACHED(bool, "rendering/pathtracing/inline_shadow_rays")) || bool(GLOBAL_GET_CACHED(bool, "rendering/pathtracing/use_simple_shadows"))) {
		return true;
	}
	if (!GLOBAL_GET_CACHED(bool, "rendering/pathtracing/inline_shadow_rays_auto") || procedural_instance_count.get() != 0 ||
			GLOBAL_GET_CACHED(bool, "rendering/pathtracing/linear_swept_spheres")) {
		return false;
	}
	// inline_shadow_rays_auto_batched (off until the 4090 says): materials that need their own shadow any-hit (grass
	// BACKLIGHT) no longer send the rays back to the pipeline when the query gathers their candidates and calls each
	// hit group's shadow callable once after the walk (inline_shadow_call_batch). Exact either way; only the cost moves.
	// UINT32_MAX (no traced frame yet) still waits for one.
	const uint32_t callable_materials = shadow_callable_materials.get();
	if (callable_materials != 0 && callable_materials != UINT32_MAX && GLOBAL_GET_CACHED(bool, "rendering/pathtracing/inline_shadow_rays_auto_batched") && _shadow_callables_enabled() && _shadow_call_batch() > 0) {
		return true;
	}
	return callable_materials == 0;
}

// rendering/pathtracing/inline_shadow_call_batch (restart), clamped as the shaders are built with it.
int SceneShaderRaytracing::_shadow_call_batch() {
	static const int batch = CLAMP(int(GLOBAL_GET("rendering/pathtracing/inline_shadow_call_batch")), 0, 4);
	return batch;
}

// Inline shadow rays hand custom hit groups' candidates to their shadow callables instead of tracing the ray again
// through the pipeline (rendering/pathtracing/inline_shadow_callables, read once: the pipelines are built with them).
bool SceneShaderRaytracing::_shadow_callables_enabled() {
	static const bool enabled = bool(GLOBAL_GET("rendering/pathtracing/inline_shadow_callables")) && RD::get_singleton()->has_feature(RD::SUPPORTS_RAYTRACING_PIPELINE);
	return enabled;
}

// Whether a variant's hit shaders hand shadow candidates to callables. None do where the scene has nothing to hand over: no
// callable is compiled then, nor counted into the pipeline's stack.
bool SceneShaderRaytracing::_variant_calls(uint32_t p_rt_flags) {
	return (p_rt_flags & RT_FLAG_RAY_QUERY_SHADOWS_ENABLED) && !(p_rt_flags & RT_FLAG_SCENE_NO_SHADOW_FALLBACK) && _shadow_callables_enabled();
}

// The rays that may be under way at once: a hit's shadow and sky rays trace from its shader, unless every one of them is a
// ray query there. The driver sizes the stack by it (NVIDIA's best practices: as low as possible).
uint32_t SceneShaderRaytracing::_recursion_depth(uint32_t p_rt_flags) {
	const uint32_t all_inline = RT_FLAG_RAY_QUERY_SHADOWS_ENABLED | RT_FLAG_SCENE_NO_SHADOW_FALLBACK;
	return (p_rt_flags & all_inline) == all_inline ? 1 : RT_MAX_RECURSION_DEPTH;
}

// Marks a custom shader that has no any-hit because of raster_only_discards_ignored(). For the PERF_FEATURES line:
// saved with the entry's defines, read by no shader.
static const char *RT_DISCARDS_IGNORED_DEFINE = "#define RT_DISCARDS_IGNORED";

// rendering/pathtracing/ignore_raster_only_discards (restart, on): see discards_only_raster_passes().
bool SceneShaderRaytracing::raster_only_discards_ignored() {
	static const bool on = bool(GLOBAL_GET("rendering/pathtracing/ignore_raster_only_discards"));
	return on;
}

// Whether every `discard` in a spatial shader sits under a condition the path tracer never meets, so its hit
// group needs no any-hit: inside an if whose condition is a conjunction with IN_BAKE_PASS (renamed false in the
// path tracer) or a camera cut-out (camera_cutout_discard(), which the raygen does by starting camera rays past
// the cut). TerrainMaterial3D guards its cut-out with !IN_BAKE_PASS too, which BaseMaterial3D's exact-text test
// (MaterialStorage::shader_discards_only_for_camera_cutout) misses, and discards side-page bake faces: so the
// ground, the most-hit surface, ran a 133k-instruction any-hit on every ray and its shadow callable on every
// shadow ray (tools/rt_shader_stats, RDNA3). Conservative: any other discard, an || in a guard, or a guard that
// cannot be read keeps the any-hit.
bool SceneShaderRaytracing::discards_only_raster_passes(const String &p_code) {
	// Comments blanked, same length.
	String code = p_code;
	{
		char32_t *c = code.ptrw();
		const int len = code.length();
		int comment = 0;
		for (int i = 0; i < len; i++) {
			if (comment == 1) {
				if (c[i] == '\n') {
					comment = 0;
				} else {
					c[i] = ' ';
				}
				continue;
			}
			if (comment == 2) {
				if (c[i] == '*' && i + 1 < len && c[i + 1] == '/') {
					c[i] = ' ';
					c[i + 1] = ' ';
					comment = 0;
					i++;
				} else if (c[i] != '\n') {
					c[i] = ' ';
				}
				continue;
			}
			if (c[i] == '/' && i + 1 < len && (c[i + 1] == '/' || c[i + 1] == '*')) {
				comment = c[i + 1] == '/' ? 1 : 2;
				c[i] = ' ';
				c[i + 1] = ' ';
				i++;
			}
		}
	}
	const char32_t *c = code.get_data();
	const int len = code.length();

	// An if header's condition guards code the path tracer never runs.
	auto raster_only_guard = [&](const String &p_header) -> bool {
		String h = p_header.strip_edges();
		if (h.begins_with("else")) {
			h = h.substr(4).strip_edges();
		}
		if (!h.begins_with("if")) {
			return false;
		}
		const int open = h.find_char('(');
		const int close = h.rfind_char(')');
		if (open < 0 || close <= open) {
			return false;
		}
		const String cond = h.substr(open + 1, close - open - 1);
		if (cond.contains("||")) {
			return false;
		}
		if (cond.contains("camera_cutout_discard(")) {
			return true;
		}
		const Vector<String> terms = cond.split("&&");
		for (const String &t : terms) {
			String term = t.strip_edges();
			while (term.begins_with("(") && term.ends_with(")")) {
				term = term.substr(1, term.length() - 2).strip_edges();
			}
			if (term == "IN_BAKE_PASS") {
				return true;
			}
		}
		return false;
	};
	// The statement text that ends at p_end (exclusive): back to the previous ';', '{' or '}'.
	auto header_before = [&](int p_end) -> String {
		int b = p_end - 1;
		int paren = 0;
		while (b >= 0) {
			if (c[b] == ')') {
				paren++;
			} else if (c[b] == '(') {
				paren--;
			} else if (paren == 0 && (c[b] == ';' || c[b] == '{' || c[b] == '}')) {
				break;
			}
			b--;
		}
		return code.substr(b + 1, p_end - b - 1);
	};

	int discards = 0;
	for (int i = 0; i < len; i++) {
		if (c[i] != 'd' || i + 7 > len || code.substr(i, 7) != "discard") {
			continue;
		}
		if ((i > 0 && is_ascii_identifier_char(c[i - 1])) || (i + 7 < len && is_ascii_identifier_char(c[i + 7]))) {
			continue;
		}
		discards++;
		bool guarded = false;
		// A braceless `if (...) discard;`.
		if (raster_only_guard(header_before(i))) {
			guarded = true;
		}
		// Every enclosing block's header.
		int depth = 0;
		for (int b = i - 1; b >= 0 && !guarded; b--) {
			if (c[b] == '}') {
				depth++;
			} else if (c[b] == '{') {
				if (depth > 0) {
					depth--;
				} else if (raster_only_guard(header_before(b))) {
					guarded = true;
				}
			}
		}
		if (!guarded) {
			return false;
		}
		i += 6;
	}
	return discards > 0;
}

bool SceneShaderRaytracing::opaque_shadow_traversal() {
	static const bool enabled = bool(GLOBAL_GET("rendering/pathtracing/opaque_shadow_traversal"));
	return enabled;
}

bool SceneShaderRaytracing::thin_casters_opaque() {
	static const bool enabled = opaque_shadow_traversal() && float(GLOBAL_GET("rendering/pathtracing/thin_shadow_ray_share")) > 0.0f;
	return enabled;
}

void SceneShaderRaytracing::ShaderData::set_code(const String &p_code) {
	code = p_code;

	if (raygen_version.is_null()) {
		MutexLock lock(SceneShaderRaytracing::singleton_mutex);
		raygen_version = SceneShaderRaytracing::singleton->raygen_shader.version_create();
	}

	blend_mode = BLEND_MODE_MIX;
	depth_draw = DEPTH_DRAW_OPAQUE;
	depth_test = DEPTH_TEST_ENABLED;
	cull_mode = CULL_BACK;
	alpha_antialiasing_mode = ALPHA_ANTIALIASING_OFF;

	uses_point_size = false;
	uses_alpha = false;
	uses_alpha_clip = false;
	uses_alpha_antialiasing = false;
	uses_blend_alpha = false;
	uses_depth_prepass_alpha = false;
	uses_discard = false;
	uses_roughness = false;
	uses_normal = false;
	uses_tangent = false;
	uses_normal_map = false;
	uses_vertex = false;
	uses_position = false;
	uses_sss = false;
	uses_transmittance = false;
	uses_time = false;
	uses_screen_texture = false;
	uses_screen_texture_mipmaps = false;
	uses_depth_texture = false;
	uses_normal_texture = false;
	uses_vertex_time = false;
	uses_fragment_time = false;
	writes_modelview_or_projection = false;
	uses_world_coordinates = false;
	uses_particle_trails = false;
	wireframe = false;
	unshaded = false;

	ubo_size = 0;
	uniforms.clear();
	ubo_offsets.clear();
	texture_uniforms.clear();
	_clear_vertex_input_mask_cache();
	pipeline_hash_map.clear_pipelines();
}

bool SceneShaderRaytracing::ShaderData::is_animated() const {
	return (uses_fragment_time && uses_discard) || (uses_vertex_time && uses_vertex);
}

bool SceneShaderRaytracing::ShaderData::casts_shadows() const {
	bool has_read_screen_alpha = uses_screen_texture || uses_depth_texture || uses_normal_texture;
	bool has_base_alpha = (uses_alpha && (!uses_alpha_clip || uses_alpha_antialiasing)) || has_read_screen_alpha;
	bool has_alpha = has_base_alpha || uses_blend_alpha;

	return !has_alpha || (uses_depth_prepass_alpha && !(depth_draw == DEPTH_DRAW_DISABLED || depth_test == DEPTH_TEST_DISABLED));
}

RenderingServerTypes::ShaderNativeSourceCode SceneShaderRaytracing::ShaderData::get_native_source_code() const {
	// For raytracing: return source code from raygen shader, not rasterization shader
	if (raygen_version.is_valid()) {
		MutexLock lock(SceneShaderRaytracing::singleton_mutex);
		return SceneShaderRaytracing::singleton->raygen_shader.version_get_native_source_code(raygen_version);
	} else {
		return RenderingServerTypes::ShaderNativeSourceCode();
	}
}

SceneShaderRaytracing::ShaderVersion SceneShaderRaytracing::ShaderData::_get_shader_version(PipelineVersion p_pipeline_version, uint32_t p_color_pass_flags, bool p_ubershader) const {
	// Simplified: we only have one shader version now (index 0)
	return ShaderVersion(0);
}

void SceneShaderRaytracing::ShaderData::_create_pipeline(PipelineKey p_pipeline_key) {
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

	// Simplified: just create a simple opaque color blend state
	RD::PipelineColorBlendState blend_state = RD::PipelineColorBlendState::create_disabled(1);

	RD::PipelineDepthStencilState depth_stencil_state;
	if (depth_test != DEPTH_TEST_DISABLED) {
		depth_stencil_state.enable_depth_test = true;
		depth_stencil_state.depth_compare_operator = RD::COMPARE_OP_GREATER_OR_EQUAL;
		depth_stencil_state.enable_depth_write = depth_draw != DEPTH_DRAW_DISABLED ? true : false;
	}

	RD::RenderPrimitive primitive_rd_table[RSE::PRIMITIVE_MAX] = {
		RD::RENDER_PRIMITIVE_POINTS,
		RD::RENDER_PRIMITIVE_LINES,
		RD::RENDER_PRIMITIVE_LINESTRIPS,
		RD::RENDER_PRIMITIVE_TRIANGLES,
		RD::RENDER_PRIMITIVE_TRIANGLE_STRIPS,
	};

	RD::RenderPrimitive primitive_rd = uses_point_size ? RD::RENDER_PRIMITIVE_POINTS : primitive_rd_table[p_pipeline_key.primitive_type];

	RD::PipelineRasterizationState raster_state;
	raster_state.cull_mode = p_pipeline_key.cull_mode;
	raster_state.wireframe = wireframe || p_pipeline_key.wireframe;

	RD::PipelineMultisampleState multisample_state;
	multisample_state.sample_count = RD::get_singleton()->framebuffer_format_get_texture_samples(p_pipeline_key.framebuffer_format_id, 0);

	// Simplified: no specialization constants
	Vector<RD::PipelineSpecializationConstant> specialization_constants;

	RID shader_rid = get_shader_variant(p_pipeline_key.version, p_pipeline_key.color_pass_flags, p_pipeline_key.ubershader);
	ERR_FAIL_COND(shader_rid.is_null());

	RID pipeline = RD::get_singleton()->render_pipeline_create(shader_rid, p_pipeline_key.framebuffer_format_id, p_pipeline_key.vertex_format_id, primitive_rd, raster_state, multisample_state, depth_stencil_state, blend_state, 0, 0, specialization_constants);
	ERR_FAIL_COND(pipeline.is_null());
	RD::get_singleton()->set_resource_name(pipeline, vformat("RT raster pipeline [version=%d, key=0x%x]", p_pipeline_key.version, p_pipeline_key.hash()));

	pipeline_hash_map.add_compiled_pipeline(p_pipeline_key.hash(), pipeline);
}

RD::PolygonCullMode SceneShaderRaytracing::ShaderData::get_cull_mode_from_cull_variant(CullVariant p_cull_variant) {
	const RD::PolygonCullMode cull_mode_rd_table[CULL_VARIANT_MAX][3] = {
		{ RD::POLYGON_CULL_DISABLED, RD::POLYGON_CULL_FRONT, RD::POLYGON_CULL_BACK },
		{ RD::POLYGON_CULL_DISABLED, RD::POLYGON_CULL_BACK, RD::POLYGON_CULL_FRONT },
		{ RD::POLYGON_CULL_DISABLED, RD::POLYGON_CULL_DISABLED, RD::POLYGON_CULL_DISABLED }
	};

	return cull_mode_rd_table[p_cull_variant][cull_mode];
}

RID SceneShaderRaytracing::ShaderData::_get_shader_variant(ShaderVersion p_shader_version) const {
	return RID();
}

void SceneShaderRaytracing::ShaderData::_clear_vertex_input_mask_cache() {
	for (uint32_t i = 0; i < VERTEX_INPUT_MASKS_SIZE; i++) {
		vertex_input_masks[i].store(0);
	}
}

RID SceneShaderRaytracing::ShaderData::get_shader_variant(PipelineVersion p_pipeline_version, uint32_t p_color_pass_flags, bool p_ubershader) const {
	return _get_shader_variant(_get_shader_version(p_pipeline_version, p_color_pass_flags, p_ubershader));
}

RID SceneShaderRaytracing::ShaderData::get_raygen_shader_variant() const {
	if (raygen_version.is_valid()) {
		MutexLock lock(SceneShaderRaytracing::singleton_mutex);
		ERR_FAIL_NULL_V(SceneShaderRaytracing::singleton, RID());
		return SceneShaderRaytracing::singleton->raygen_shader.version_get_shader(raygen_version, 0);
	} else {
		return RID();
	}
}

uint64_t SceneShaderRaytracing::ShaderData::get_vertex_input_mask(PipelineVersion p_pipeline_version, uint32_t p_color_pass_flags, bool p_ubershader) {
	// Vertex input masks require knowledge of the shader. Since querying the shader can be expensive due to high contention and the necessary mutex, we cache the result instead.
	ShaderVersion shader_version = _get_shader_version(p_pipeline_version, p_color_pass_flags, p_ubershader);
	uint64_t input_mask = vertex_input_masks[shader_version].load(std::memory_order_relaxed);
	if (input_mask == 0) {
		RID shader_rid = _get_shader_variant(shader_version);
		ERR_FAIL_COND_V(shader_rid.is_null(), 0);

		input_mask = RD::get_singleton()->shader_get_vertex_input_attribute_mask(shader_rid);
		vertex_input_masks[shader_version].store(input_mask, std::memory_order_relaxed);
	}

	return input_mask;
}

bool SceneShaderRaytracing::ShaderData::is_valid() const {
	// Validity follows raygen_version.
	if (raygen_version.is_valid()) {
		MutexLock lock(SceneShaderRaytracing::singleton_mutex);
		ERR_FAIL_NULL_V(SceneShaderRaytracing::singleton, false);
		return SceneShaderRaytracing::singleton->raygen_shader.version_is_valid(raygen_version);
	} else {
		return false;
	}
}

SceneShaderRaytracing::ShaderData::ShaderData() :
		shader_list_element(this) {
	pipeline_hash_map.set_creation_object_and_function(this, &ShaderData::_create_pipeline);
	pipeline_hash_map.set_compilations(SceneShaderRaytracing::singleton->pipeline_compilations, &SceneShaderRaytracing::singleton_mutex);
}

SceneShaderRaytracing::ShaderData::~ShaderData() {
	pipeline_hash_map.clear_pipelines();
	{
		// Loading threads add their shaders to the list meanwhile.
		MutexLock lock(SceneShaderRaytracing::singleton_mutex);
		shader_list_element.remove_from_list();
	}

	// Tear down raygen only (no raster shader RID).
	if (raygen_version.is_valid()) {
		MutexLock lock(SceneShaderRaytracing::singleton_mutex);
		ERR_FAIL_NULL(SceneShaderRaytracing::singleton);
		SceneShaderRaytracing::singleton->raygen_shader.version_free(raygen_version);
	}
}

Pair<ShaderRD *, RID> SceneShaderRaytracing::ShaderData::get_native_shader_and_version() const {
	MutexLock lock(SceneShaderRaytracing::singleton_mutex);
	if (SceneShaderRaytracing::singleton == nullptr) {
		return Pair<ShaderRD *, RID>(nullptr, RID());
	}
	return Pair<ShaderRD *, RID>(&SceneShaderRaytracing::singleton->raygen_shader, raygen_version); // Raygen pair for tooling.
}

RendererRD::MaterialStorage::ShaderData *SceneShaderRaytracing::_create_shader_func() {
	MutexLock lock(SceneShaderRaytracing::singleton_mutex);
	ShaderData *shader_data = memnew(ShaderData);
	singleton->shader_list.add(&shader_data->shader_list_element);
	return shader_data;
}

void SceneShaderRaytracing::MaterialData::set_render_priority(int p_priority) {
	priority = p_priority - RSE::MATERIAL_RENDER_PRIORITY_MIN; //8 bits
}

void SceneShaderRaytracing::MaterialData::set_next_pass(RID p_pass) {
	next_pass = p_pass;
}

bool SceneShaderRaytracing::MaterialData::update_parameters(const HashMap<StringName, Variant> &p_parameters, bool p_uniform_dirty, bool p_textures_dirty) {
	// RT path does not drive MaterialStorage uniform sets here.
	return true;
}

SceneShaderRaytracing::MaterialData::~MaterialData() {
	free_parameters_uniform_set(uniform_set);
}

RendererRD::MaterialStorage::MaterialData *SceneShaderRaytracing::_create_material_func(ShaderData *p_shader) {
	MaterialData *material_data = memnew(MaterialData);
	material_data->shader_data = p_shader;
	return material_data;
}

SceneShaderRaytracing *SceneShaderRaytracing::singleton = nullptr;
Mutex SceneShaderRaytracing::singleton_mutex;

SceneShaderRaytracing::SceneShaderRaytracing() {
	// There should be only one of these, contained within our RenderForwardClustered singleton.
	singleton = this;
}

SceneShaderRaytracing::~SceneShaderRaytracing() {
	for (KeyValue<SourceHash128, PreparedEntry *> &E : prepared_entries) {
		_wait_for_prepared_entry(E.value);
		memdelete(E.value);
	}
	prepared_entries.clear();
	if (slot_order_dirty) {
		_save_slot_order();
	}
	if (recorded_variants_dirty) {
		_save_recorded_variants();
	} else if (recording_list) {
		_save_pipeline_list(); // With the last frames counted.
	}
	// Variant builds in flight compiled against the state being dropped.
	_poll_variant_tasks(true);
	failed_async_variants.clear();
	_join_lane_for_shutdown();
	invalidate_pipeline_bundles();
	_free_all_wavefront_kernels();

	if (raygen_shader_version.is_valid()) {
		raygen_shader.version_free(raygen_shader_version);
	}

	singleton = nullptr;
}

void SceneShaderRaytracing::invalidate_pipeline_bundles() {
	// Bundles own HG + base_shader RIDs; free_rid is deferred-safe for in-flight frames.
	for (KeyValue<uint32_t, PipelineBundle> &kv : pipeline_bundles) {
		PipelineBundle &b = kv.value;
		if (b.hit_sbt.is_valid()) {
			RD::get_singleton()->free_rid(b.hit_sbt);
		}
		if (b.pipeline.is_valid()) {
			RD::get_singleton()->free_rid(b.pipeline);
		}
		for (const RID &rid : b.per_hg_shaders) {
			_shader_release(rid);
		}
		_shader_release(b.base_shader);
	}
	pipeline_bundles.clear();
	_free_all_wavefront_kernels();
	variant_compile_contexts.clear();
	ready_version++;
}

// Async bundle rebuild task (worker: SPIR-V + pipeline; main thread: SBT + swap). Single-lane globally.

// BERLENGA_PT_EXECUTE_AGAIN=lavapipe (environment, read at startup): the picture check of shared_hit_lighting without a device
// that has hit objects, on a software driver built with tools/lavapipe/execute-again.patch.
static bool _emulate_execute_again() {
	static const bool emulated = OS::get_singleton()->get_environment("BERLENGA_PT_EXECUTE_AGAIN").strip_edges() == "lavapipe";
	return emulated;
}

struct SceneShaderRaytracing::PipelineBuildTask {
	uint32_t rt_flags = 0;

	RID base_shader;
	Vector<RD::PipelineSpecializationConstant> spec_constants;
	Vector<RD::ShaderStageSPIRVData> base_non_hit_stages;
	RD::ShaderStageSPIRVData base_any_hit_stage;
	bool base_any_hit_valid = false;
	bool bounce_hit_groups = false; // rendering/pathtracing/bounce_hit_groups when the build started.
	bool cheap_camera_hits = false; // rendering/pathtracing/cheap_camera_hits when the build started.
	bool diffuse_hit_groups = false; // rendering/pathtracing/diffuse_hit_groups when the build started.
	bool shared_hit_lighting = false; // Two-step shading (rt_shared_hit_lighting()) in a variant that can run a hit again.
	LocalVector<uint32_t> step_hg; // Slot * RT_SBT_RAY_TYPES_WHOLE + ray type -> its hit group that ends with the material.
	LocalVector<uint32_t> light_hg; // Ray type -> the one lighting step's hit group.
	LocalVector<uint32_t> diffuse_hg; // As bounce_hg: its diffuse hit group (materials that read RAY_IS_DIFFUSE).
	LocalVector<uint32_t> cheap_hg; // As bounce_hg: its cheap hit group (materials that read RAY_CHEAP_HIT).
	LocalVector<uint32_t> bounce_hg; // Slot -> its bounce hit group in the pipeline, UINT32_MAX: none.
	bool has_callables = false; // Every hit group gets a shadow callable (VariantCompileContext::call_template).

	struct SlotInput {
		RID existing_per_hg_shader;
		bool needs_compile = false;
		bool uses_alpha_clip = false;
		bool has_custom_any_hit = false; // Module carries its own AH stage.
		bool reads_cheap_hit = false; // Reads RAY_CHEAP_HIT: gets a cheap hit group too.
		bool albedo_opacity = false; // Its any-hit tests the albedo's alpha alone (RT_ALBEDO_OPACITY).
		bool discard_solid = false; // No any-hit, by ignore_raster_only_discards.
		bool reads_ray_is_diffuse = false; // Reads RAY_IS_DIFFUSE: gets a diffuse hit group too.
		bool is_procedural = false;
		bool shades_whole = false; // The shared lighting has no words for its lobes: no material step (shared_hit_lighting).
		String ch_src;
		String ah_src;
		String is_src;
		String call_src; // Its own shadow callable: with its own any-hit, in variants that have callables.
	};
	LocalVector<SlotInput> slots;

	LocalVector<RID> new_per_hg_shaders;
	LocalVector<bool> new_ready_mask;
	RID new_pipeline;
	bool failed = false;
	String error;

	SafeFlag abort_requested;
	SafeFlag done;
	WorkerThreadPool::TaskID worker_id = WorkerThreadPool::INVALID_TASK_ID;
	uint64_t start_usec = 0;
	uint64_t worker_start_usec = 0; // The worker's three steps, for the PT_PIPELINE rebuilt line.
	uint64_t shaders_end_usec = 0;
	uint64_t pipeline_end_usec = 0;
	uint32_t compiled_count = 0; // Hit groups compiled by this build (the others were already built).
};

void SceneShaderRaytracing::_strip_texture_globals(String &r_globals, const String &p_tex_name) {
	const String decl_marker = " m_" + p_tex_name + ";";
	int pos = r_globals.find(decl_marker);
	if (pos < 0) {
		return;
	}
	int line_start = r_globals.rfind("\n", pos);
	line_start = (line_start < 0) ? 0 : line_start + 1;
	int line_end = r_globals.find("\n", pos);
	if (line_end < 0) {
		line_end = r_globals.length();
	} else {
		line_end += 1;
	}
	r_globals = r_globals.substr(0, line_start) + r_globals.substr(line_end);
}

void SceneShaderRaytracing::_finalize_uniforms_with_textures(
		CustomShaderEntry &r_entry,
		const ShaderCompiler::GeneratedCode &p_gen_code,
		const HashMap<StringName, ShaderLanguage::ShaderNode::Uniform> &p_uniforms,
		bool p_strip_intersection_globals) {
	// ShaderCompiler rounds uniform_total_size to 16 bytes for UBO requirements,
	// but our buffer_reference struct uses std140 member layout without UBO-level padding.
	// Recompute the raw (unrounded) end of the last uniform member.
	uint32_t raw_uniform_end = 0;
	for (const KeyValue<StringName, ShaderLanguage::ShaderNode::Uniform> &kv : p_uniforms) {
		const ShaderLanguage::ShaderNode::Uniform &uu = kv.value;
		if (!is_material_buffer_uniform(uu, p_gen_code.uniform_offsets)) {
			continue;
		}
		uint32_t end = p_gen_code.uniform_offsets[uu.order] + material_buffer_uniform_size(uu);
		if (end > raw_uniform_end) {
			raw_uniform_end = end;
		}
	}

	for (int ti = 0; ti < p_gen_code.texture_uniforms.size(); ti++) {
		const ShaderCompiler::GeneratedCode::Texture &tex = p_gen_code.texture_uniforms[ti];
		if (tex.name.is_empty()) {
			continue;
		}

		_strip_texture_globals(r_entry.fragment_globals, tex.name);
		if (p_strip_intersection_globals) {
			_strip_texture_globals(r_entry.intersection_globals, tex.name);
		}

		// Append a bindless-index uint member to the uniform buffer.
		uint32_t offset = raw_uniform_end;
		if (offset % 4 != 0) {
			offset += 4 - (offset % 4);
		}

		TextureUniformInfo tui;
		tui.name = tex.name;
		tui.hint = tex.hint;
		tui.use_color = tex.use_color;
		tui.is_global = tex.global;
		tui.buffer_offset = offset;
		r_entry.texture_uniforms.push_back(tui);

		if (tex.hint == ShaderLanguage::ShaderNode::Uniform::HINT_ALPHA) {
			if (r_entry.alpha_texture_buffer_offset != UINT32_MAX) {
				WARN_PRINT(vformat("Custom RT shader has multiple hint_alpha textures; '%s' will be ignored. Only one hint_alpha texture is supported for ray query alpha testing.", tex.name));
			} else {
				r_entry.alpha_texture_buffer_offset = offset;
			}
		}

		r_entry.uniform_members += "uint m_" + tex.name + ";\n";
		raw_uniform_end = offset + 4;
	}

	r_entry.uniform_total_size = raw_uniform_end;
	if (r_entry.uniform_total_size % 16 != 0) {
		r_entry.uniform_total_size += 16 - (r_entry.uniform_total_size % 16);
	}
}

// Slot table: append-only by 128-bit source hash (stable across reloads).

static SceneShaderRaytracing::SourceHash128 _material_source_hash(RID p_material) {
	const RendererRD::MaterialStorage *material_storage = RendererRD::MaterialStorage::get_singleton();
	SceneShaderRaytracing::SourceHash128 hash;
	hash.a = material_storage->material_get_shader_code_rt_hash(p_material);
	hash.b = material_storage->material_get_shader_code_rt_hash_b(p_material);
	return hash;
}

uint32_t SceneShaderRaytracing::register_custom_shader(uint32_t /*p_shader_id*/, RID p_material) {
	return _register_slot(_material_source_hash(p_material), RendererRD::MaterialStorage::get_singleton()->material_get_shader_code_rt(p_material), /*p_is_procedural=*/false);
}

bool SceneShaderRaytracing::material_has_hit_group(RID p_material) {
	const RendererRD::MaterialStorage *material_storage = RendererRD::MaterialStorage::get_singleton();
	return !material_storage->material_is_builtin_standard_3d(p_material) || material_storage->material_requires_custom_rt_hit_group(p_material);
}

void SceneShaderRaytracing::note_surface_material(RID p_material) {
	if (singleton == nullptr || p_material.is_null() || !material_has_hit_group(p_material)) {
		return; // Without a path tracer there is no view to tell.
	}
	HashMap<SourceHash128, uint32_t, SourceHash128Hasher>::ConstIterator it = singleton->source_hash_to_slot.find(_material_source_hash(p_material));
	if (it == singleton->source_hash_to_slot.end() || singleton->hit_group_slots[it->value].reserved) {
		singleton->new_material_surfaces++;
	}
}

uint32_t SceneShaderRaytracing::register_procedural_shader(uint32_t /*p_shader_id*/, RID p_material) {
	return _register_slot(_material_source_hash(p_material), RendererRD::MaterialStorage::get_singleton()->material_get_shader_code_rt(p_material), /*p_is_procedural=*/true);
}

uint32_t SceneShaderRaytracing::_register_slot(const SourceHash128 &p_hash, const String &p_code, bool p_is_procedural) {
	const SourceHash128 &hash = p_hash;
	if (hash.is_zero()) {
		return 0;
	}

	HashMap<SourceHash128, uint32_t, SourceHash128Hasher>::Iterator it = source_hash_to_slot.find(hash);
	// A slot held for this material since start-up takes it now, at the index it had last launch.
	uint32_t reserved_index = UINT32_MAX;
	if (it != source_hash_to_slot.end()) {
		if (!hit_group_slots[it->value].reserved) {
			return it->value;
		}
		reserved_index = it->value;
	}

	// New slot: preprocess here; heavy compile is on worker.
	CustomShaderEntry entry;
	entry.is_procedural = p_is_procedural;
	bool preprocessed = false;
	HashMap<SourceHash128, PreparedEntry *, SourceHash128Hasher>::Iterator prepared = p_is_procedural ? prepared_entries.end() : prepared_entries.find(hash);
	if (prepared != prepared_entries.end()) {
		_wait_for_prepared_entry(prepared->value);
		preprocessed = prepared->value->valid;
		entry = prepared->value->entry;
		memdelete(prepared->value);
		prepared_entries.remove(prepared);
	} else {
		preprocessed = _preprocess_shader(p_code, p_is_procedural, entry);
	}
	if (recording_list && preprocessed && !(p_is_procedural ? entry.intersection_code.is_empty() : (entry.fragment_code.is_empty() && entry.vertex_code.is_empty()))) {
		ListedMaterial &listed = listed_materials[hash];
		listed.code = p_code;
		listed.procedural = p_is_procedural;
	}
	if (preprocessed && reserved_index != UINT32_MAX && hit_group_slots[reserved_index].preloaded) {
		HitGroupSlot &held = hit_group_slots[reserved_index];
		if (held.state == HGState::Ready && _entry_to_dict(held.entry) == _entry_to_dict(entry)) {
			// The hit group the pipelines were built with from the last launch's code is this material's: it takes
			// the slot with its uniform defaults, and nothing is rebuilt.
			held.entry = entry;
			held.reserved = false;
			held.preloaded = false;
			held.listed = false;
			slot_order_dirty = true;
			ready_version++;
			last_slot_fill_usec = OS::get_singleton()->get_ticks_usec();
			last_slot_fill_tick = bundle_tick;
			return reserved_index;
		}
		// The code differs (another engine build generates it differently): the material takes a new slot and the
		// preloaded one stays unused (dropped from the slot order on the next save).
		reserved_index = UINT32_MAX;
		source_hash_to_slot.erase(hash);
	}
	if (!preprocessed) {
		// Failed slot still occupies an index so hash lookups stay stable.
		HitGroupSlot failed_slot;
		failed_slot.source_hash = hash;
		failed_slot.state = HGState::Failed;
		uint32_t failed_index = reserved_index;
		if (failed_index == UINT32_MAX) {
			failed_index = (uint32_t)hit_group_slots.size();
			hit_group_slots.push_back(failed_slot);
			source_hash_to_slot.insert(hash, failed_index);
		} else {
			hit_group_slots[failed_index] = failed_slot;
		}
		slot_order_dirty = true;
		ready_version++;
		last_slot_fill_usec = OS::get_singleton()->get_ticks_usec();
		last_slot_fill_tick = bundle_tick;
		for (KeyValue<uint32_t, PipelineBundle> &kv : pipeline_bundles) {
			_bundle_resize_for_slots(kv.value);
			kv.value.per_hg_states[failed_index] = HGState::Failed;
		}
		return 0;
	}
	// Empty custom HG source uses slot 0 (default).
	if (!p_is_procedural && entry.fragment_code.is_empty() && entry.vertex_code.is_empty()) {
		return 0;
	}
	if (p_is_procedural && entry.intersection_code.is_empty()) {
		return 0;
	}

	HitGroupSlot slot;
	slot.source_hash = hash;
	slot.state = HGState::Ready;
	slot.entry = entry;
	uint32_t slot_index = reserved_index;
	if (slot_index == UINT32_MAX) {
		slot_index = (uint32_t)hit_group_slots.size();
		hit_group_slots.push_back(slot);
		source_hash_to_slot.insert(hash, slot_index);
	} else {
		hit_group_slots[slot_index] = slot;
	}
	slot_order_dirty = true;
	ready_version++;
	last_slot_fill_usec = OS::get_singleton()->get_ticks_usec();
	last_slot_fill_tick = bundle_tick;

	for (KeyValue<uint32_t, PipelineBundle> &kv : pipeline_bundles) {
		PipelineBundle &bundle = kv.value;
		_bundle_resize_for_slots(bundle);
		bundle.dirty = true;
	}

	return slot_index;
}

bool SceneShaderRaytracing::_has_filled_slots() const {
	for (uint32_t i = 1; i < hit_group_slots.size(); i++) {
		if (!hit_group_slots[i].reserved || hit_group_slots[i].preloaded) {
			return true;
		}
	}
	return false;
}

String SceneShaderRaytracing::_slot_order_path() const {
	const String &cache_dir = ShaderRD::get_shader_cache_user_dir();
	return cache_dir.is_empty() ? String() : cache_dir.path_join("RaytracingSPIRV").path_join("hit_group_slots.txt");
}

void SceneShaderRaytracing::_load_slot_order() {
	const String path = _slot_order_path();
	if (path.is_empty() || !FileAccess::exists(path)) {
		return;
	}
	Ref<FileAccess> f = FileAccess::open(path, FileAccess::READ);
	if (f.is_null() || f->get_line() != "berlenga-rt-hit-group-slots 1") {
		return;
	}
	while (!f->eof_reached() && hit_group_slots.size() < 4096) {
		const PackedStringArray parts = f->get_line().split(" ", false);
		if (parts.size() != 2 || parts[0].length() != 16 || parts[1].length() != 16 || !parts[0].is_valid_hex_number(false) || !parts[1].is_valid_hex_number(false)) {
			continue;
		}
		HitGroupSlot slot;
		// (in 32-bit halves: hex_to_int() stops at the signed 64-bit range)
		slot.source_hash.a = ((uint64_t)parts[0].substr(0, 8).hex_to_int() << 32) | (uint64_t)parts[0].substr(8).hex_to_int();
		slot.source_hash.b = ((uint64_t)parts[1].substr(0, 8).hex_to_int() << 32) | (uint64_t)parts[1].substr(8).hex_to_int();
		if (slot.source_hash.is_zero() || source_hash_to_slot.has(slot.source_hash)) {
			continue;
		}
		slot.reserved = true;
		source_hash_to_slot.insert(slot.source_hash, hit_group_slots.size());
		hit_group_slots.push_back(slot);
	}
}

void SceneShaderRaytracing::_save_slot_order() {
	slot_order_dirty = false;
	const String path = _slot_order_path();
	if (path.is_empty()) {
		return;
	}
	// This launch's materials in their slots' order (held slots none took are dropped): the next launch holds
	// them in this order from the start.
	String text = "berlenga-rt-hit-group-slots 1\n";
	for (uint32_t i = 1; i < hit_group_slots.size(); i++) {
		const HitGroupSlot &slot = hit_group_slots[i];
		if (!slot.reserved) {
			text += String::num_uint64(slot.source_hash.a, 16).lpad(16, "0") + " " + String::num_uint64(slot.source_hash.b, 16).lpad(16, "0") + "\n";
		}
	}
	DirAccess::make_dir_recursive_absolute(path.get_base_dir());
	const String tmp_path = path + ".tmp";
	Ref<FileAccess> f = FileAccess::open(tmp_path, FileAccess::WRITE);
	if (f.is_null()) {
		return;
	}
	f->store_string(text);
	f.unref();
	Ref<DirAccess> da = DirAccess::create_for_path(path);
	if (da.is_null() || da->rename(tmp_path, path) != OK) {
		DirAccess::remove_absolute(tmp_path);
	}
	_save_hit_group_entries();
}

String SceneShaderRaytracing::_hit_group_entries_path() const {
	const String &cache_dir = ShaderRD::get_shader_cache_user_dir();
	return cache_dir.is_empty() ? String() : cache_dir.path_join("RaytracingSPIRV").path_join("hit_group_entries.bin");
}

// Everything of an entry the hit group's code is made from (_make_pipeline_build_task); not the uniform defaults,
// which only the material's buffer reads.
Dictionary SceneShaderRaytracing::_entry_to_dict(const CustomShaderEntry &p_entry) {
	Dictionary d;
	d["vertex_code"] = p_entry.vertex_code;
	d["fragment_code"] = p_entry.fragment_code;
	d["fragment_globals"] = p_entry.fragment_globals;
	d["intersection_code"] = p_entry.intersection_code;
	d["intersection_globals"] = p_entry.intersection_globals;
	d["uniform_members"] = p_entry.uniform_members;
	d["uniform_total_size"] = p_entry.uniform_total_size;
	PackedInt64Array offsets;
	for (uint32_t o : p_entry.uniform_offsets) {
		offsets.push_back(o);
	}
	d["uniform_offsets"] = offsets;
	Array textures;
	for (const TextureUniformInfo &t : p_entry.texture_uniforms) {
		Array a;
		a.push_back(String(t.name));
		a.push_back((int)t.hint);
		a.push_back(t.use_color);
		a.push_back(t.is_global);
		a.push_back(t.buffer_offset);
		textures.push_back(a);
	}
	d["texture_uniforms"] = textures;
	uint32_t bits = 0;
	const bool flags[] = { p_entry.uses_alpha_clip, p_entry.needs_full_any_hit, p_entry.casts_transmitted_shadow, p_entry.bounds_medium, p_entry.may_refract, p_entry.uses_scene_depth, p_entry.uses_instance_custom, p_entry.uses_custom_attribs, p_entry.is_procedural, p_entry.rest_variants, p_entry.albedo_opacity, p_entry.thin_caster, p_entry.whole_surface };
	for (uint32_t i = 0; i < sizeof(flags) / sizeof(flags[0]); i++) {
		bits |= flags[i] ? (1u << i) : 0u;
	}
	d["flags"] = bits;
	d["render_mode_defines"] = p_entry.render_mode_defines;
	d["alpha_texture_buffer_offset"] = p_entry.alpha_texture_buffer_offset;
	return d;
}

bool SceneShaderRaytracing::_entry_from_dict(const Dictionary &p_dict, CustomShaderEntry &r_entry) {
	static const char *keys[] = { "vertex_code", "fragment_code", "fragment_globals", "intersection_code", "intersection_globals", "uniform_members", "uniform_total_size", "uniform_offsets", "texture_uniforms", "flags", "render_mode_defines", "alpha_texture_buffer_offset" };
	for (const char *k : keys) {
		if (!p_dict.has(k)) {
			return false;
		}
	}
	r_entry.vertex_code = p_dict["vertex_code"];
	r_entry.fragment_code = p_dict["fragment_code"];
	r_entry.fragment_globals = p_dict["fragment_globals"];
	r_entry.intersection_code = p_dict["intersection_code"];
	r_entry.intersection_globals = p_dict["intersection_globals"];
	r_entry.uniform_members = p_dict["uniform_members"];
	r_entry.uniform_total_size = (uint32_t)(int64_t)p_dict["uniform_total_size"];
	const PackedInt64Array offsets = p_dict["uniform_offsets"];
	r_entry.uniform_offsets.clear();
	for (int64_t o : offsets) {
		r_entry.uniform_offsets.push_back((uint32_t)o);
	}
	const Array textures = p_dict["texture_uniforms"];
	r_entry.texture_uniforms.clear();
	for (const Variant &v : textures) {
		const Array a = v;
		if (a.size() != 5) {
			return false;
		}
		TextureUniformInfo t;
		t.name = StringName(String(a[0]));
		t.hint = (ShaderLanguage::ShaderNode::Uniform::Hint)(int)a[1];
		t.use_color = a[2];
		t.is_global = a[3];
		t.buffer_offset = (uint32_t)(int64_t)a[4];
		r_entry.texture_uniforms.push_back(t);
	}
	const uint32_t bits = (uint32_t)(int64_t)p_dict["flags"];
	bool *flags[] = { &r_entry.uses_alpha_clip, &r_entry.needs_full_any_hit, &r_entry.casts_transmitted_shadow, &r_entry.bounds_medium, &r_entry.may_refract, &r_entry.uses_scene_depth, &r_entry.uses_instance_custom, &r_entry.uses_custom_attribs, &r_entry.is_procedural, &r_entry.rest_variants, &r_entry.albedo_opacity, &r_entry.thin_caster, &r_entry.whole_surface };
	for (uint32_t i = 0; i < sizeof(flags) / sizeof(flags[0]); i++) {
		*flags[i] = (bits & (1u << i)) != 0;
	}
	r_entry.uses_subsurface = r_entry.fragment_code.contains("sss_strength");
	r_entry.render_mode_defines = p_dict["render_mode_defines"];
	r_entry.alpha_texture_buffer_offset = (uint32_t)(int64_t)p_dict["alpha_texture_buffer_offset"];
	return true;
}

// The held slots whose material's hit group code the last launch saved become Ready at start-up: the first rebuild
// of each variant then links every material the scene used last time at once, instead of one link per material as
// they register (1, 10, 11, 13 groups on the 4090, 5-25 s a link). Vulkan has no incremental add to a ray tracing
// pipeline (D3D12's AddToStateObject), so gathering the known shaders and linking once is the established route, as
// Unreal's PSO precaching builds what the content will use before it is drawn.
void SceneShaderRaytracing::_load_hit_group_entries() {
	if (!GLOBAL_GET("rendering/pathtracing/precompile/recorded_hit_groups")) {
		return;
	}
	const String path = _hit_group_entries_path();
	if (path.is_empty() || !FileAccess::exists(path)) {
		return;
	}
	Ref<FileAccess> f = FileAccess::open(path, FileAccess::READ);
	// The code is the shader compiler's output against this build's includes: another build's (a shared user
	// folder, as on the PC's test worktrees) can call what this build doesn't have. A12 22 Dec: 11 bark and leaf hit
	// groups recorded by an older tree failed to compile on every variant ("RT_TEXTURE_DEBUG: no matching overloaded
	// function"), so each frame took ~9 s. Records are kept per engine build.
	if (f.is_null() || f->get_pascal_string() != "berlenga-rt-hit-group-entries 3" || f->get_pascal_string() != String(GODOT_VERSION_HASH)) {
		return;
	}
	const Variant v = f->get_var();
	if (v.get_type() != Variant::ARRAY) {
		return;
	}
	const Array entries = v;
	uint32_t loaded = 0;
	for (const Variant &ev : entries) {
		const Dictionary d = ev;
		if (!d.has("a") || !d.has("b")) {
			continue;
		}
		SourceHash128 hash;
		hash.a = (uint64_t)(int64_t)d["a"];
		hash.b = (uint64_t)(int64_t)d["b"];
		HashMap<SourceHash128, uint32_t, SourceHash128Hasher>::Iterator it = source_hash_to_slot.find(hash);
		if (it == source_hash_to_slot.end()) {
			continue;
		}
		HitGroupSlot &slot = hit_group_slots[it->value];
		if (!slot.reserved || slot.preloaded) {
			continue;
		}
		CustomShaderEntry entry;
		if (!_entry_from_dict(d, entry)) {
			continue;
		}
		slot.entry = entry;
		slot.state = HGState::Ready;
		slot.preloaded = true;
		loaded++;
	}
	if (loaded > 0) {
		print_line(vformat("PT_PIPELINE recorded hit groups: %d of the last launch's materials built at start-up", loaded));
	}
}

void SceneShaderRaytracing::_save_hit_group_entries() {
	const String path = _hit_group_entries_path();
	if (path.is_empty()) {
		return;
	}
	Array entries;
	for (uint32_t i = 1; i < hit_group_slots.size(); i++) {
		const HitGroupSlot &slot = hit_group_slots[i];
		if (slot.reserved || slot.state != HGState::Ready) {
			continue;
		}
		Dictionary d = _entry_to_dict(slot.entry);
		d["a"] = (int64_t)slot.source_hash.a;
		d["b"] = (int64_t)slot.source_hash.b;
		entries.push_back(d);
	}
	const String tmp_path = path + ".tmp";
	Ref<FileAccess> f = FileAccess::open(tmp_path, FileAccess::WRITE);
	if (f.is_null()) {
		return;
	}
	f->store_pascal_string("berlenga-rt-hit-group-entries 3");
	f->store_pascal_string(String(GODOT_VERSION_HASH));
	f->store_var(entries);
	f.unref();
	Ref<DirAccess> da = DirAccess::create_for_path(path);
	if (da.is_null() || da->rename(tmp_path, path) != OK) {
		DirAccess::remove_absolute(tmp_path);
	}
}

// Recorded variants (docs/ideas/pipeline-precompilation.md).

String SceneShaderRaytracing::_recorded_variants_path() const {
	const String &cache_dir = ShaderRD::get_shader_cache_user_dir();
	return cache_dir.is_empty() ? String() : cache_dir.path_join("RaytracingSPIRV").path_join("variants.txt");
}

String SceneShaderRaytracing::_recorded_variants_header() const {
	// Keyed by device: what it supports (SER, Ray Reconstruction) shapes the flags. Not by engine build, so a new
	// build still precompiles; a flag whose meaning changed since costs one unused build, freed after a while.
	return "berlenga-rt-variants 1 " + (RD::get_singleton()->get_device_name() + RD::get_singleton()->get_device_api_version()).sha256_text().substr(0, 16);
}

void SceneShaderRaytracing::_load_recorded_variants() {
	recorded_variants.clear();
	const String path = _recorded_variants_path();
	if (path.is_empty() || !FileAccess::exists(path)) {
		return;
	}
	Ref<FileAccess> f = FileAccess::open(path, FileAccess::READ);
	if (f.is_null() || f->get_line() != _recorded_variants_header()) {
		return;
	}
	while (!f->eof_reached() && recorded_variants.size() < RECORDED_VARIANTS_KEPT) {
		const String line = f->get_line().strip_edges();
		if (line.length() != 8 || !line.is_valid_hex_number(false)) {
			continue;
		}
		RecordedVariant rv;
		rv.rt_flags = (uint32_t)line.hex_to_int();
		bool seen = false;
		for (const RecordedVariant &other : recorded_variants) {
			seen = seen || other.rt_flags == rv.rt_flags;
		}
		if (!seen) {
			recorded_variants.push_back(rv);
		}
	}
}

void SceneShaderRaytracing::_save_recorded_variants() {
	recorded_variants_dirty = false;
	if (recording_list) {
		_save_pipeline_list();
	}
	const String path = _recorded_variants_path();
	if (path.is_empty()) {
		return;
	}
	// This launch's variants first, most traced first; then the earlier launches' in their order.
	LocalVector<RecordedVariant> order;
	for (const RecordedVariant &rv : recorded_variants) {
		if (rv.traced_frames >= RECORD_AFTER_TRACED_FRAMES) {
			uint32_t at = 0;
			while (at < order.size() && order[at].traced_frames >= rv.traced_frames) {
				at++;
			}
			order.insert(at, rv);
		}
	}
	for (const RecordedVariant &rv : recorded_variants) {
		if (rv.traced_frames == 0) {
			order.push_back(rv);
		}
	}
	String text = _recorded_variants_header() + "\n";
	for (uint32_t i = 0; i < order.size() && i < RECORDED_VARIANTS_KEPT; i++) {
		text += String::num_uint64(order[i].rt_flags, 16).lpad(8, "0") + "\n";
	}
	DirAccess::make_dir_recursive_absolute(path.get_base_dir());
	const String tmp_path = path + ".tmp";
	Ref<FileAccess> f = FileAccess::open(tmp_path, FileAccess::WRITE);
	if (f.is_null()) {
		return;
	}
	f->store_string(text);
	f.unref();
	Ref<DirAccess> da = DirAccess::create_for_path(path);
	if (da.is_null() || da->rename(tmp_path, path) != OK) {
		DirAccess::remove_absolute(tmp_path);
	}
}

void SceneShaderRaytracing::_count_traced_variant(uint32_t p_rt_flags) {
	for (RecordedVariant &rv : recorded_variants) {
		if (rv.rt_flags == p_rt_flags) {
			rv.traced_frames++;
			// Written once, when it has been traced long enough to be more than a scene loading in.
			recorded_variants_dirty = recorded_variants_dirty || rv.traced_frames == RECORD_AFTER_TRACED_FRAMES;
			return;
		}
	}
	RecordedVariant rv;
	rv.rt_flags = p_rt_flags;
	rv.traced_frames = 1;
	recorded_variants.push_back(rv);
}

bool SceneShaderRaytracing::_precompile_allowed_on_device() {
	// A CPU device (lavapipe) keeps each hit group's compiled code in system memory and needs gigabytes per link:
	// it compiles what a frame draws, when the frame draws it, unless asked otherwise.
	return RD::get_singleton()->get_device_type() != RenderingDeviceEnums::DEVICE_TYPE_CPU || GLOBAL_GET("rendering/pathtracing/precompile/on_cpu_device");
}

bool SceneShaderRaytracing::wants_startup_precompile() {
	if (!GLOBAL_GET("rendering/pathtracing/precompile/recorded_variants") || !GLOBAL_GET("rendering/pathtracing/async_shader_compilation") || (int)GLOBAL_GET("rendering/pathtracing/precompile/max_variants") <= 0) {
		return false;
	}
	if (!RD::get_singleton()->has_feature(RD::SUPPORTS_RAYTRACING_PIPELINE) || !_precompile_allowed_on_device()) {
		return false;
	}
	const String &cache_dir = ShaderRD::get_shader_cache_user_dir();
	if (cache_dir.is_empty()) {
		return false;
	}
	const String path = cache_dir.path_join("RaytracingSPIRV").path_join("variants.txt");
	if (!FileAccess::exists(path)) {
		return false;
	}
	Ref<FileAccess> f = FileAccess::open(path, FileAccess::READ);
	return f.is_valid() && f->get_line().begins_with("berlenga-rt-variants ") && !f->eof_reached() && f->get_line().strip_edges().length() == 8;
}

uint32_t SceneShaderRaytracing::_fit_recorded_variant(uint32_t p_rt_flags) const {
	if (p_rt_flags & (RT_FLAG_DEBUG_VIS_ENABLED | RT_FLAG_TIMING_ENABLED)) {
		return UINT32_MAX; // Tools, not play.
	}
	// What the settings and the device decide, as compute_rt_flags() reads them now: a list recorded with ray reordering
	// is for a device without it too, and a setting changed since the last launch no longer builds what nobody asks for.
	const uint32_t setup_mask = RT_FLAG_SER_ENABLED | RT_FLAG_DECALS_ENABLED | RT_FLAG_INDIRECT_REUSE_ENABLED | RT_FLAG_IR_ENHANCED | RT_FLAG_LIGHT_REUSE_ENABLED | RT_FLAG_SKY_NEE_ENABLED;
	uint32_t setup = compute_rt_flags(RID(), false, false) & setup_mask;
	if (p_rt_flags & RT_FLAG_HYBRID_GI) {
		if (!GLOBAL_GET("rendering/raytraced_gi/enabled")) {
			return UINT32_MAX;
		}
		setup &= ~uint32_t(RT_FLAG_INDIRECT_REUSE_ENABLED | RT_FLAG_IR_ENHANCED | RT_FLAG_LIGHT_REUSE_ENABLED); // (RenderForwardClusteredPT::_rt_gi_flags())
	}
	if ((p_rt_flags & RT_FLAG_IR_PASSES) && !(setup & RT_FLAG_INDIRECT_REUSE_ENABLED)) {
		return UINT32_MAX;
	}
	const uint32_t counts_kind = (p_rt_flags >> RT_SAMPLE_MODE_SHIFT) & RT_SAMPLE_MODE_MASK;
	if (p_rt_flags & RT_FLAG_PATH_CORE) { // (path_camera_flags(), light_grid_flags(), caustics_flags().)
		bool wanted = (int)GLOBAL_GET("rendering/pathtracing/path_core") != 0;
		if (counts_kind == 3) {
			wanted = (p_rt_flags & RT_FLAG_DEPTH_COMPOSITE_ENABLED) ? caustics_pass_wanted(p_rt_flags) : light_grid_wanted();
		}
		if (!wanted) {
			return UINT32_MAX;
		}
	}
	uint32_t flags = (p_rt_flags & ~setup_mask) | setup;
	if (!((p_rt_flags | setup) & RT_FLAG_INDIRECT_REUSE_ENABLED) && GLOBAL_GET("rendering/pathtracing/simulated_gas_elision")) {
		flags |= p_rt_flags & RT_FLAG_SCENE_NO_SIMULATED_GAS; // The scene's, not the setup's, without reuse.
	}

	if (GLOBAL_GET("rendering/pathtracing/inline_shadow_rays") || GLOBAL_GET("rendering/pathtracing/use_simple_shadows")) {
		flags |= RT_FLAG_RAY_QUERY_SHADOWS_ENABLED;
	} else if (!GLOBAL_GET("rendering/pathtracing/inline_shadow_rays_auto") || GLOBAL_GET("rendering/pathtracing/linear_swept_spheres")) {
		flags &= ~uint32_t(RT_FLAG_RAY_QUERY_SHADOWS_ENABLED); // (Auto follows the scene's materials: as recorded.)
	}
	if (!GLOBAL_GET("rendering/pathtracing/scene_feature_elision")) {
		flags &= ~scene_elision_mask(flags);
	} else if (!(flags & RT_FLAG_RAY_QUERY_SHADOWS_ENABLED) || !_shadow_fallback_unused()) {
		flags &= ~uint32_t(RT_FLAG_SCENE_NO_SHADOW_FALLBACK);
	}
	return flags;
}

void SceneShaderRaytracing::_precompile_recorded_variants() {
	if (!GLOBAL_GET("rendering/pathtracing/precompile/recorded_variants") || !_precompile_allowed_on_device()) {
		return;
	}
	const uint32_t max_variants = (uint32_t)MAX(0, (int)GLOBAL_GET("rendering/pathtracing/precompile/max_variants"));
	LocalVector<uint32_t> chosen;
	// A trace with indirect light reuse draws nothing without its passes' variant, so they are chosen together or not at
	// all, and a passes' variant is never chosen by itself.
	const auto choose = [&](uint32_t p_flags) {
		const uint32_t passes = _needs_passes(p_flags) ? ir_pass_flags(p_flags) : p_flags;
		const uint32_t added = (chosen.has(p_flags) ? 0 : 1) + (passes != p_flags && !chosen.has(passes) ? 1 : 0);
		if (chosen.size() + added > max_variants) {
			return false;
		}
		if (!chosen.has(p_flags)) {
			chosen.push_back(p_flags);
		}
		if (!chosen.has(passes)) {
			chosen.push_back(passes);
		}
		return true;
	};
	for (const RecordedVariant &rv : recorded_variants) {
		const uint32_t flags = _fit_recorded_variant(rv.rt_flags);
		if (flags != UINT32_MAX && !(flags & RT_FLAG_IR_PASSES)) {
			choose(flags);
		}
	}
	// Then from the project's list, the fewest that draw everything it traced: each time the one that stands in for the
	// most left, itself included. A first launch waits for those; the exact ones are built when frames ask for them,
	// and recorded for the next launch.
	LocalVector<uint32_t> left;
	for (const RecordedVariant &rv : listed_variants) {
		const uint32_t flags = _fit_recorded_variant(rv.rt_flags);
		if (flags != UINT32_MAX && !(flags & RT_FLAG_IR_PASSES) && !left.has(flags)) {
			left.push_back(flags);
		}
	}
	const auto covers = [](uint32_t p_flags, uint32_t p_wanted) {
		return p_flags == p_wanted || _stand_in_cost(p_flags, p_wanted, false, false) != UINT32_MAX;
	};
	const auto drop_covered = [&](uint32_t p_flags) {
		for (uint32_t i = 0; i < left.size();) {
			if (covers(p_flags, left[i])) {
				left.remove_at(i);
			} else {
				i++;
			}
		}
	};
	for (uint32_t flags : chosen) {
		drop_covered(flags);
	}
	while (!left.is_empty() && chosen.size() < max_variants) {
		uint32_t best = 0;
		uint32_t best_count = 0;
		for (uint32_t i = 0; i < left.size(); i++) {
			uint32_t count = 0;
			for (uint32_t wanted : left) {
				count += covers(left[i], wanted) ? 1 : 0;
			}
			if (count > best_count) {
				best = i;
				best_count = count;
			}
		}
		const uint32_t flags = left[best];
		if (choose(flags)) {
			drop_covered(flags);
		} else {
			left.remove_at(best); // One without passes may still fit.
		}
	}

	HashSet<uint32_t> context_keys;
	for (uint32_t i = 0; i < chosen.size(); i++) {
		const uint32_t flags = chosen[i];
		if (pipeline_bundles.has(flags)) {
			continue;
		}
		// Variants that differ only in specialization constants share one GLSL compile: the first builds the
		// context, the others start from it once it is there (poll_precompiles()).
		const uint32_t key = _compile_context_key(flags);
		if (context_keys.has(key) && !variant_compile_contexts.has(key)) {
			pending_precompiles.push_back(Pair<uint32_t, uint32_t>(flags, i + 1));
			rendering_rt_compiles_in_flight.increment(); // Waiting for its context; counts as queued.
			continue;
		}
		context_keys.insert(key);
		_start_variant_task(flags, false, i + 1);
		print_verbose(vformat("Path tracing: precompiling recorded pipeline variant 0x%x.", flags));
	}
}

// The project's pipeline list (docs/ideas/pipeline-precompilation.md, "A list shipped with the project").

static const char *PIPELINE_LIST_FORMAT = "berlenga-pathtracing-pipelines 1";

static const struct {
	const char *name;
	uint32_t flag;
} RT_VARIANT_FEATURE_NAMES[] = {
	{ "ray_reconstruction", SceneShaderRaytracing::RT_FLAG_DLSS_RR_ENABLED },
	{ "fog", SceneShaderRaytracing::RT_FLAG_FOG_ENABLED },
	{ "reordering", SceneShaderRaytracing::RT_FLAG_SER_ENABLED },
	{ "inline_shadows", SceneShaderRaytracing::RT_FLAG_RAY_QUERY_SHADOWS_ENABLED },
	{ "depth_composite", SceneShaderRaytracing::RT_FLAG_DEPTH_COMPOSITE_ENABLED },
	{ "volumetric_fog", SceneShaderRaytracing::RT_FLAG_VOLUMETRIC_FOG_ENABLED },
	{ "decals", SceneShaderRaytracing::RT_FLAG_DECALS_ENABLED },
	{ "indirect_reuse", SceneShaderRaytracing::RT_FLAG_INDIRECT_REUSE_ENABLED },
	{ "indirect_reuse_enhanced", SceneShaderRaytracing::RT_FLAG_IR_ENHANCED },
	{ "indirect_reuse_passes", SceneShaderRaytracing::RT_FLAG_IR_PASSES },
	{ "light_reuse", SceneShaderRaytracing::RT_FLAG_LIGHT_REUSE_ENABLED },
	{ "sky_light_sampling", SceneShaderRaytracing::RT_FLAG_SKY_NEE_ENABLED },
	{ "hybrid_gi", SceneShaderRaytracing::RT_FLAG_HYBRID_GI },
	{ "path_core", SceneShaderRaytracing::RT_FLAG_PATH_CORE },
	{ "no_snow", SceneShaderRaytracing::RT_FLAG_SCENE_NO_SNOW },
	{ "no_local_lights", SceneShaderRaytracing::RT_FLAG_SCENE_NO_LOCAL_LIGHTS },
	{ "no_ground", SceneShaderRaytracing::RT_FLAG_SCENE_NO_GROUND },
	{ "no_blended_layers", SceneShaderRaytracing::RT_FLAG_SCENE_NO_BLENDED_LAYERS },
	{ "no_canopy_wet", SceneShaderRaytracing::RT_FLAG_SCENE_NO_CANOPY_WET },
	{ "no_moving_wet", SceneShaderRaytracing::RT_FLAG_SCENE_NO_MOVING_WET },
	{ "no_hair", SceneShaderRaytracing::RT_FLAG_SCENE_NO_HAIR },
	{ "no_shadow_fallback", SceneShaderRaytracing::RT_FLAG_SCENE_NO_SHADOW_FALLBACK },
};

String SceneShaderRaytracing::_pipeline_list_path() {
	return GLOBAL_GET("rendering/pathtracing/precompile/project_list");
}

void SceneShaderRaytracing::_load_pipeline_list() {
	listed_variants.clear();
	listed_materials.clear();
	const String path = _pipeline_list_path();
	recording_list = Engine::get_singleton()->is_recording_pathtracing_pipelines();
	if (recording_list && path.is_empty()) {
		WARN_PRINT("--record-pathtracing-pipelines: rendering/pathtracing/precompile/project_list names no file, nothing is recorded.");
		recording_list = false;
	}
	if (path.is_empty() || !FileAccess::exists(path)) {
		return;
	}
	Ref<FileAccess> f = FileAccess::open_compressed(path, FileAccess::READ, FileAccess::COMPRESSION_ZSTD);
	const Variant v = f.is_valid() ? f->get_var() : Variant();
	const Dictionary list = v.get_type() == Variant::DICTIONARY ? Dictionary(v) : Dictionary();
	if (list.get("format", String()) != Variant(PIPELINE_LIST_FORMAT)) {
		WARN_PRINT(vformat("Path tracing: '%s' is not a pipeline list this engine reads; nothing is built from it.", path));
		return;
	}
	const Array variants = list.get("variants", Array());
	for (const Variant &vv : variants) {
		const Dictionary d = vv.get_type() == Variant::DICTIONARY ? Dictionary(vv) : Dictionary();
		uint32_t flags = 0;
		bool known = d.has("features");
		const PackedStringArray features = d.get("features", PackedStringArray());
		for (const String &name : features) {
			bool found = false;
			for (const auto &feature : RT_VARIANT_FEATURE_NAMES) {
				if (name == feature.name) {
					flags |= feature.flag;
					found = true;
				}
			}
			// One this engine no longer leaves out is compiled in: still the same picture.
			known = known && (found || name.begins_with("no_"));
		}
		if (!known) {
			continue;
		}
		RecordedVariant rv;
		rv.rt_flags = rt_flags_pack(flags, (uint32_t)MAX(1, int(d.get("samples", 1))), (uint32_t)MAX(0, int(d.get("bounces", 0))));
		rv.traced_frames = (uint64_t)(int64_t)d.get("frames", 0);
		listed_variants.push_back(rv);
	}
	const Array materials = list.get("materials", Array());
	for (const Variant &mv : materials) {
		const Dictionary d = mv;
		ListedMaterial material;
		material.code = d.get("code", String());
		material.procedural = d.get("procedural", false);
		if (material.code.is_empty()) {
			continue;
		}
		SourceHash128 hash;
		RendererRD::MaterialStorage::shader_code_rt_hash(material.code, hash.a, hash.b);
		listed_materials[hash] = material;
	}
	print_line(vformat("PT_PIPELINE project list: %d variants, %d materials (recorded with %s)", listed_variants.size(), listed_materials.size(), String(list.get("engine", "another engine"))));
}

void SceneShaderRaytracing::_save_pipeline_list() {
	// What the list held at start-up plus this launch: each launch with the option adds what it traced.
	LocalVector<RecordedVariant> all(listed_variants);
	for (const RecordedVariant &rv : recorded_variants) {
		if (rv.traced_frames < RECORD_AFTER_TRACED_FRAMES || (rv.rt_flags & (RT_FLAG_DEBUG_VIS_ENABLED | RT_FLAG_TIMING_ENABLED))) {
			continue;
		}
		bool found = false;
		for (RecordedVariant &other : all) {
			if (other.rt_flags == rv.rt_flags) {
				other.traced_frames += rv.traced_frames;
				found = true;
			}
		}
		if (!found) {
			all.push_back(rv);
		}
	}
	struct MostTracedFirst {
		bool operator()(const RecordedVariant &p_a, const RecordedVariant &p_b) const {
			return p_a.traced_frames != p_b.traced_frames ? p_a.traced_frames > p_b.traced_frames : p_a.rt_flags < p_b.rt_flags;
		}
	};
	all.sort_custom<MostTracedFirst>();

	Array variants;
	for (const RecordedVariant &rv : all) {
		PackedStringArray features;
		for (const auto &feature : RT_VARIANT_FEATURE_NAMES) {
			if (rv.rt_flags & feature.flag) {
				features.push_back(feature.name);
			}
		}
		// The count rt_flags_pack() makes this mode from (dynamic: any count without a mode of its own).
		static const int mode_samples[] = { 1, 2, 4, 3 };
		Dictionary d;
		d["features"] = features;
		d["samples"] = mode_samples[(rv.rt_flags >> RT_SAMPLE_MODE_SHIFT) & RT_SAMPLE_MODE_MASK];
		d["bounces"] = (rv.rt_flags >> RT_MAX_BOUNCES_SHIFT) & RT_MAX_BOUNCES_MASK;
		d["frames"] = rv.traced_frames;
		variants.push_back(d);
	}
	Array materials;
	for (const KeyValue<SourceHash128, ListedMaterial> &kv : listed_materials) {
		Dictionary d;
		d["code"] = kv.value.code;
		d["procedural"] = kv.value.procedural;
		materials.push_back(d);
	}
	Dictionary list;
	list["format"] = PIPELINE_LIST_FORMAT;
	list["engine"] = String(GODOT_VERSION_FULL_BUILD) + " " + String(GODOT_VERSION_HASH).substr(0, 10);
	list["variants"] = variants;
	list["materials"] = materials;

	const String path = _pipeline_list_path();
	const String tmp_path = path + ".tmp";
	{
		Ref<FileAccess> f = FileAccess::open_compressed(tmp_path, FileAccess::WRITE, FileAccess::COMPRESSION_ZSTD);
		ERR_FAIL_COND_MSG(f.is_null(), vformat("--record-pathtracing-pipelines: can't write '%s'.", path));
		f->store_var(list);
	}
	{
		// Read back first: a full disk cuts the file without an error, and the list it replaces is still good.
		Ref<FileAccess> f = FileAccess::open_compressed(tmp_path, FileAccess::READ, FileAccess::COMPRESSION_ZSTD);
		if (f.is_null() || f->get_var() != Variant(list)) {
			f.unref();
			DirAccess::remove_absolute(tmp_path);
			ERR_FAIL_MSG(vformat("--record-pathtracing-pipelines: '%s' could not be written in full; the list there is kept.", path));
		}
	}
	Ref<DirAccess> da = DirAccess::create_for_path(path);
	if (da.is_null() || da->rename(tmp_path, path) != OK) {
		DirAccess::remove_absolute(tmp_path);
		ERR_FAIL_MSG(vformat("--record-pathtracing-pipelines: can't write '%s'.", path));
	}
	print_line(vformat("PT_PIPELINE recorded to '%s': %d variants, %d materials", path, variants.size(), materials.size()));
}

// The list's materials take slots before any of them loads, Ready like the last launch's (_load_hit_group_entries), so
// the first link of each variant holds them. Their hit groups are made from the source by this engine build.
void SceneShaderRaytracing::_add_listed_materials() {
	if (!GLOBAL_GET("rendering/pathtracing/precompile/recorded_hit_groups") || !async_compilation_enabled || !_precompile_allowed_on_device()) {
		return;
	}
	uint32_t added = 0;
	uint32_t stale = 0;
	for (const KeyValue<SourceHash128, ListedMaterial> &kv : listed_materials) {
		HashMap<SourceHash128, uint32_t, SourceHash128Hasher>::Iterator it = source_hash_to_slot.find(kv.key);
		if (it != source_hash_to_slot.end() && (!hit_group_slots[it->value].reserved || hit_group_slots[it->value].preloaded)) {
			continue; // The last launch's own record of it.
		}
		// Asked first, without a word: a shader edited since may use what this engine no longer has.
		CustomShaderEntry entry;
		if (!ShaderCompiler::is_code_valid(RSE::SHADER_SPATIAL, kv.value.code) || !_preprocess_shader(kv.value.code, kv.value.procedural, entry)) {
			stale++;
			continue;
		}
		HitGroupSlot slot;
		slot.source_hash = kv.key;
		slot.state = HGState::Ready;
		slot.entry = entry;
		slot.reserved = true;
		slot.preloaded = true;
		slot.listed = true;
		if (it != source_hash_to_slot.end()) {
			hit_group_slots[it->value] = slot;
		} else {
			source_hash_to_slot.insert(kv.key, hit_group_slots.size());
			hit_group_slots.push_back(slot);
		}
		added++;
	}
	if (added > 0 || stale > 0) {
		print_line(vformat("PT_PIPELINE project list: %d materials built at start-up, %d no longer compile", added, stale));
	}
}

void SceneShaderRaytracing::poll_precompiles() {
	bool startup_left = false;
	for (const KeyValue<uint32_t, PipelineBundle> &kv : pipeline_bundles) {
		startup_left = startup_left || kv.value.startup != 0;
	}
	if (startup_left) {
		// Nothing may be traced yet (a loading screen): the start-up variants are linked with their materials here.
		_drain_finished_builds();
		_start_next_build_if_idle();
	}
	if (variant_tasks.is_empty() && pending_precompiles.is_empty()) {
		return;
	}
	_poll_variant_tasks(false);
	for (uint32_t i = 0; i < pending_precompiles.size();) {
		const uint32_t flags = pending_precompiles[i].first;
		const uint32_t startup = pending_precompiles[i].second;
		const uint32_t key = _compile_context_key(flags);
		bool context_building = false;
		for (const VariantBuildTask *task : variant_tasks) {
			context_building = context_building || (task->need_ctx && _compile_context_key(task->rt_flags) == key);
		}
		if (context_building) {
			i++;
			continue;
		}
		pending_precompiles.remove_at(i);
		if (rendering_rt_compiles_in_flight.get() > 0) {
			rendering_rt_compiles_in_flight.decrement(); // Its own task, if any, counts from its start.
		}
		bool asked = pipeline_bundles.has(flags);
		for (const VariantBuildTask *task : variant_tasks) {
			asked = asked || (task->rt_flags == flags && !task->ctx_only);
		}
		if (!asked && !failed_async_variants.has(flags)) {
			_start_variant_task(flags, false, startup);
			print_verbose(vformat("Path tracing: precompiling recorded pipeline variant 0x%x.", flags));
		}
	}
}

void SceneShaderRaytracing::_prepare_entry(PreparedEntry *p_prepared) {
	p_prepared->valid = _preprocess_shader(p_prepared->code, /*p_is_procedural=*/false, p_prepared->entry);
	p_prepared->done.set();
}

void SceneShaderRaytracing::_wait_for_prepared_entry(PreparedEntry *p_prepared) {
	WorkerThreadPool::get_singleton()->wait_for_task_completion(p_prepared->task);
}

bool SceneShaderRaytracing::prepare_hit_group(RID p_shader) {
	HashMap<uint32_t, PipelineBundle>::ConstIterator bundle = pipeline_bundles.find(traced_rt_flags);
	if (bundle == pipeline_bundles.end() || bundle->value.last_used_frame + 2 < RSG::rasterizer->get_frame_number()) {
		return true;
	}
	SourceHash128 hash;
	const String code = RendererRD::MaterialStorage::get_singleton()->shader_get_code_rt(p_shader, hash.a, hash.b);
	if (hash.is_zero()) {
		return true;
	}
	HashMap<SourceHash128, uint32_t, SourceHash128Hasher>::ConstIterator it = source_hash_to_slot.find(hash);
	if (it == source_hash_to_slot.end() || hit_group_slots[it->value].reserved) {
		PreparedEntry **prepared = prepared_entries.getptr(hash);
		if (!prepared) {
			PreparedEntry *p = memnew(PreparedEntry);
			p->code = code;
			prepared_entries.insert(hash, p);
			p->task = WorkerThreadPool::get_singleton()->add_template_task(this, &SceneShaderRaytracing::_prepare_entry, p, false, "RTHitGroupPrepare");
			return false;
		}
		if (!(*prepared)->done.is_set()) {
			return false;
		}
		if (_register_slot(hash, code, /*p_is_procedural=*/false) == 0) {
			return true; // It draws with the standard hit group.
		}
		it = source_hash_to_slot.find(hash);
		ERR_FAIL_COND_V(it == source_hash_to_slot.end(), true);
	}
	const uint32_t slot = it->value;
	if (hit_group_slots[slot].state == HGState::Failed || (slot < bundle->value.per_hg_states.size() && bundle->value.per_hg_states[slot] == HGState::Failed)) {
		return true;
	}
	return is_hg_ready_in_bundle(slot, traced_rt_flags);
}

bool SceneShaderRaytracing::_preprocess_shader(const String &p_code, bool p_is_procedural, CustomShaderEntry &r_entry) {
	if (p_code.is_empty()) {
		return false;
	}

	ShaderCompiler::IdentifierActions actions;
	actions.entry_point_stages["vertex"] = ShaderCompiler::STAGE_VERTEX;
	actions.entry_point_stages["fragment"] = ShaderCompiler::STAGE_FRAGMENT;
	if (p_is_procedural) {
		actions.entry_point_stages["light"] = ShaderCompiler::STAGE_FRAGMENT;
		actions.entry_point_stages["intersection"] = ShaderCompiler::STAGE_INTERSECTION;
	}

	bool detected_alpha_clip = false;
	actions.usage_flag_pointers["ALPHA_SCISSOR_THRESHOLD"] = &detected_alpha_clip;
	actions.usage_flag_pointers["ALPHA_HASH_SCALE"] = &detected_alpha_clip;
	bool detected_discard = false;
	actions.usage_flag_pointers["DISCARD"] = &detected_discard;
	// The factor too: a premultiplied layer adds its light whatever its alpha.
	actions.discard_replacement = "{ alpha = 0.0; premul_alpha = 0.0; return; }";

	// Blend transparents need the per-HG any-hit for exact peel/accumulation.
	bool detected_alpha = false;
	actions.usage_flag_pointers["ALPHA"] = &detected_alpha;

	bool uses_scene_depth = false;
	actions.usage_flag_pointers["SCENE_DEPTH"] = &uses_scene_depth;
	bool uses_instance_custom = false;
	actions.usage_flag_pointers["INSTANCE_CUSTOM"] = &uses_instance_custom;
	actions.usage_flag_pointers["ASSEMBLY_CUSTOM"] = &uses_instance_custom; // The owner record's, read the same way.
	bool rest_variants = false;
	actions.render_mode_flags["rt_vertex_rest_variants"] = &rest_variants;
	bool opacity_albedo = false;
	actions.render_mode_flags["rt_opacity_albedo"] = &opacity_albedo;
	bool thin_caster = false;
	actions.render_mode_flags["rt_thin_caster"] = &thin_caster;
	bool hair_strands = false;
	actions.render_mode_flags["hair_strands"] = &hair_strands;
	bool uses_custom_attribs = false;
	actions.usage_flag_pointers["CUSTOM0"] = &uses_custom_attribs;
	actions.usage_flag_pointers["CUSTOM1"] = &uses_custom_attribs;
	actions.usage_flag_pointers["CUSTOM2"] = &uses_custom_attribs;
	actions.usage_flag_pointers["CUSTOM3"] = &uses_custom_attribs;
	// Light through the surface: shadow rays evaluate the fragment in the per-HG any-hit.
	bool uses_transmission = false;
	bool uses_backlight = false;
	actions.usage_flag_pointers["TRANSMISSION"] = &uses_transmission;
	actions.usage_flag_pointers["BACKLIGHT"] = &uses_backlight;
	// A medium behind the surface: traced from both sides.
	bool uses_ior = false;
	actions.usage_flag_pointers["IOR"] = &uses_ior;
	// vertex() raises the surface: tessellated displacement dices it.
	bool uses_displacement = false;
	actions.usage_flag_pointers["DISPLACEMENT"] = &uses_displacement;
	actions.function_renames["fwidth"] = "rt_fwidth";
	actions.function_renames["fwidthCoarse"] = "rt_fwidth";
	actions.function_renames["fwidthFine"] = "rt_fwidth";
	// No screen derivatives in a hit shader: a material that takes its own (a texture's mip from coordinates it
	// computes) compiles instead of falling back to the default material.
	actions.function_renames["dFdx"] = "rt_dfd";
	actions.function_renames["dFdy"] = "rt_dfd";
	actions.function_renames["dFdxCoarse"] = "rt_dfd";
	actions.function_renames["dFdxFine"] = "rt_dfd";
	actions.function_renames["dFdyCoarse"] = "rt_dfd";
	actions.function_renames["dFdyFine"] = "rt_dfd";
	// Texture level of detail by ray cones (raytracing_custom_texture_inc.glsl): texture() becomes textureGrad() with
	// the hit's mesh UV footprint, scaled through the coordinate math (NVIDIA's ShaderCompiler texture footprints).
	if (GLOBAL_GET_CACHED(bool, "rendering/pathtracing/custom_shader_texture_lod")) {
		actions.texture_gradients = { { "UV", "rt_uv_ddx", "rt_uv_ddy" }, { "UV2", "rt_uv2_ddx", "rt_uv2_ddy" } };
		actions.texture_explicit_gradients = true;
		actions.texture_gradients_pre_vertex = true; // UV is the mesh UV; vertex() reruns per hit.
		// Coordinates that are not a known affine function of UV keep the base level: never blurrier than today.
		actions.texture_unknown_base_level = true;
		actions.texture_debug_macro = "RT_TEXTURE_DEBUG";
	}
	int blend_modei = RendererRD::MaterialStorage::ShaderData::BLEND_MODE_MIX;
	actions.render_mode_values["blend_add"] = Pair<int *, int>(&blend_modei, RendererRD::MaterialStorage::ShaderData::BLEND_MODE_ADD);
	actions.render_mode_values["blend_mix"] = Pair<int *, int>(&blend_modei, RendererRD::MaterialStorage::ShaderData::BLEND_MODE_MIX);
	actions.render_mode_values["blend_sub"] = Pair<int *, int>(&blend_modei, RendererRD::MaterialStorage::ShaderData::BLEND_MODE_SUB);
	actions.render_mode_values["blend_mul"] = Pair<int *, int>(&blend_modei, RendererRD::MaterialStorage::ShaderData::BLEND_MODE_MUL);
	actions.render_mode_values["blend_premul_alpha"] = Pair<int *, int>(&blend_modei, RendererRD::MaterialStorage::ShaderData::BLEND_MODE_PREMULTIPLIED_ALPHA);
	actions.render_mode_values["blend_oit"] = Pair<int *, int>(&blend_modei, RendererRD::MaterialStorage::ShaderData::BLEND_MODE_OIT);

	HashMap<StringName, ShaderLanguage::ShaderNode::Uniform> uniform_sink;
	actions.uniforms = &uniform_sink;

	ShaderCompiler::GeneratedCode gen_code;
	Error err;
	{
		MutexLock lock(compiler_mutex);
		err = compiler.compile(RSE::SHADER_SPATIAL, p_code, &actions, String(), gen_code);
	}
	if (err != OK) {
		WARN_PRINT(vformat("RT: Failed to preprocess %s shader; falling back to default material.",
				p_is_procedural ? String("procedural") : String("custom")));
		return false;
	}

	r_entry.is_procedural = p_is_procedural;
	// The camera cut-out's discard is raygen's to do (camera rays start past the cut, rt_cutout_tmin()): a shader whose
	// only discards are that cut-out stays opaque, with no any-hit, as its shadow maps keep the shared material.
	const bool may_cut = detected_discard && !RendererRD::MaterialStorage::shader_discards_only_for_camera_cutout(p_code);
	const bool discards_ignored = may_cut && raster_only_discards_ignored() && discards_only_raster_passes(p_code);
	r_entry.uses_alpha_clip = detected_alpha_clip || (may_cut && !discards_ignored);
	r_entry.casts_transmitted_shadow = !p_is_procedural && (uses_transmission || uses_backlight);
	r_entry.bounds_medium = !p_is_procedural && uses_transmission && uses_ior;
	r_entry.albedo_opacity = opacity_albedo && detected_alpha_clip && !r_entry.bounds_medium && !p_is_procedural && !hair_strands &&
			(!detected_discard || RendererRD::MaterialStorage::shader_discards_only_for_camera_cutout(p_code));
	r_entry.whole_surface = !r_entry.uses_alpha_clip && !r_entry.bounds_medium && !detected_alpha &&
			blend_modei == RendererRD::MaterialStorage::ShaderData::BLEND_MODE_MIX;
	r_entry.thin_caster = thin_caster && r_entry.casts_transmitted_shadow && r_entry.whole_surface;
	r_entry.may_refract = uses_transmission && uses_ior;
	r_entry.displaces = !p_is_procedural && uses_displacement;
	r_entry.needs_full_any_hit = detected_alpha || blend_modei != RendererRD::MaterialStorage::ShaderData::BLEND_MODE_MIX || r_entry.casts_transmitted_shadow;
	r_entry.uses_scene_depth = uses_scene_depth;
	r_entry.uses_instance_custom = uses_instance_custom;
	r_entry.uses_custom_attribs = uses_custom_attribs;
	r_entry.rest_variants = rest_variants;
	r_entry.vertex_code = gen_code.code.has("vertex") ? gen_code.code["vertex"] : String();
	r_entry.fragment_code = gen_code.code.has("fragment") ? gen_code.code["fragment"] : String();
	r_entry.uses_subsurface = r_entry.fragment_code.contains("sss_strength");
	r_entry.fragment_globals = gen_code.stage_globals[ShaderCompiler::STAGE_FRAGMENT];
	if (p_is_procedural) {
		r_entry.intersection_code = gen_code.code.has("intersection") ? gen_code.code["intersection"] : String();
		r_entry.intersection_globals = gen_code.stage_globals[ShaderCompiler::STAGE_INTERSECTION];
	}
	// Render modes and usages the raygen's custom path tests with #ifdef; the rest are raster-only.
	static const char *rt_render_mode_defines[] = { "#define HAIR_CARDS", "#define HAIR_STRANDS", "#define SSS_MODE_SKIN", RT_HAIR_USED_DEFINE, "#define PAGE_FEEDBACK_USED", "#define RT_KEEP_USED", "#define TRANSMISSION_USED", RT_CHEAP_HIT_USED_DEFINE, RT_DIFFUSE_HIT_USED_DEFINE };
	if (discards_ignored && !detected_alpha_clip) {
		r_entry.render_mode_defines += String(RT_DISCARDS_IGNORED_DEFINE) + "\n";
	}
	for (const String &define : gen_code.defines) {
		for (const char *rt_define : rt_render_mode_defines) {
			if (define.strip_edges() == rt_define) {
				r_entry.render_mode_defines += String(rt_define) + "\n";
			}
		}
	}
	r_entry.uniform_members = gen_code.uniforms;
	r_entry.uniform_total_size = gen_code.uniform_total_size;
	r_entry.uniform_offsets = gen_code.uniform_offsets;
	r_entry.uniforms = uniform_sink;
	_finalize_uniforms_with_textures(r_entry, gen_code, uniform_sink, /*strip_intersection_globals=*/p_is_procedural);
	return true;
}

void SceneShaderRaytracing::finalize_custom_shaders() {
	async_compilation_enabled = GLOBAL_GET_CACHED(bool, "rendering/pathtracing/async_shader_compilation");

	_start_next_build_if_idle(); // Async dispatch only; sync drains below.

	if (!async_compilation_enabled) {
		_drain_lane_inline_main_thread();
	}
}

const SceneShaderRaytracing::CustomShaderEntry *SceneShaderRaytracing::get_custom_shader_entry(uint32_t p_slot_index) const {
	if (p_slot_index == 0 || p_slot_index >= hit_group_slots.size()) {
		return nullptr;
	}
	const HitGroupSlot &slot = hit_group_slots[p_slot_index];
	if (slot.state == HGState::Failed) {
		return nullptr;
	}
	return &slot.entry;
}

bool SceneShaderRaytracing::is_hg_ready_in_bundle(uint32_t p_slot_index, uint32_t p_rt_flags) const {
	if (p_slot_index == 0) {
		return true;
	}
	if (p_slot_index >= hit_group_slots.size() || p_slot_index >= RT_SBT_SLOTS) {
		return false;
	}
	HashMap<uint32_t, PipelineBundle>::ConstIterator it = pipeline_bundles.find(p_rt_flags);
	if (it == pipeline_bundles.end()) {
		return false;
	}
	const PipelineBundle &b = it->value;
	if (p_slot_index >= b.live_hg_count) {
		return false;
	}
	if (p_slot_index >= b.live_ready_mask.size()) {
		return false;
	}
	return b.live_ready_mask[p_slot_index];
}

bool SceneShaderRaytracing::is_hit_group_awaited(uint32_t p_slot_index, uint32_t p_rt_flags) const {
	if (p_slot_index == 0 || p_slot_index >= hit_group_slots.size() || p_slot_index >= RT_SBT_SLOTS || hit_group_slots[p_slot_index].state == HGState::Failed) {
		return false;
	}
	if (_needs_passes(p_rt_flags) && is_hit_group_awaited(p_slot_index, ir_pass_flags(p_rt_flags))) {
		return true;
	}
	HashMap<uint32_t, PipelineBundle>::ConstIterator it = pipeline_bundles.find(p_rt_flags);
	if (it == pipeline_bundles.end()) {
		return !failed_async_variants.has(p_rt_flags);
	}
	const PipelineBundle &bundle = it->value;
	if (bundle.link_failed || (p_slot_index < bundle.per_hg_states.size() && bundle.per_hg_states[p_slot_index] == HGState::Failed)) {
		return false;
	}
	return !is_hg_ready_in_bundle(p_slot_index, p_rt_flags);
}

bool SceneShaderRaytracing::traces_before_linked() const {
	return async_compilation_enabled && !_waits_for_links();
}

void SceneShaderRaytracing::poll_builds() {
	_drain_finished_builds();
	_start_next_build_if_idle();
}

void SceneShaderRaytracing::get_ready_hit_groups(uint32_t p_rt_flags, LocalVector<uint8_t> &r_ready) const {
	r_ready.resize(MAX(hit_group_slots.size(), 1u));
	for (uint32_t i = 0; i < r_ready.size(); i++) {
		r_ready[i] = is_hg_ready_in_bundle(i, p_rt_flags);
	}
}

bool SceneShaderRaytracing::is_compiling() {
	for (const VariantBuildTask *task : variant_tasks) {
		// A recorded variant no view has asked for yet is a precompile (is_precompiling()), not a wait of this view.
		if (!task->ctx_only && !task->speculative) {
			return true;
		}
	}
	{
		MutexLock lock(compile_lane.mutex);
		if (compile_lane.to_be_built != nullptr) {
			return true;
		}
	}
	for (const KeyValue<uint32_t, WavefrontKernels *> &kv : wavefront_kernels) {
		if (!kv.value->done.is_set()) {
			return true; // rendering/pathtracing/path_core 2's shade kernels
		}
	}
	// A variant nobody traces any more stays dirty until it is freed: it is not being built, so it is not waited for.
	// Traced lately counts traced frames (bundle_tick) and frames: in a raster-only run nothing traces, the tick stands
	// still, and a start-up variant left dirty by later materials would otherwise hold the view not ready for good.
	const uint64_t frame = RSG::rasterizer->get_frame_number();
	for (const KeyValue<uint32_t, PipelineBundle> &kv : pipeline_bundles) {
		if (kv.value.initial_pipeline_built && (kv.value.dirty || holds_first_trace(kv.key)) && kv.value.last_used_tick + 1 >= bundle_tick && kv.value.last_used_frame + 2 >= frame) {
			return true;
		}
	}
	return false;
}

bool SceneShaderRaytracing::is_precompiling() const {
	if (!pending_precompiles.is_empty()) {
		return true;
	}
	for (const VariantBuildTask *task : variant_tasks) {
		if (task->speculative && !_is_covered(task->rt_flags)) {
			return true;
		}
	}
	for (const KeyValue<uint32_t, PipelineBundle> &kv : pipeline_bundles) {
		if (kv.value.startup != 0 && !_is_covered(kv.key)) {
			return true;
		}
	}
	return false;
}

bool SceneShaderRaytracing::is_pipeline_bundle_settled(uint32_t p_rt_flags) const {
	HashMap<uint32_t, PipelineBundle>::ConstIterator it = pipeline_bundles.find(p_rt_flags);
	if (it == pipeline_bundles.end() || !it->value.initial_pipeline_built || it->value.dirty) {
		return false;
	}
	MutexLock lock(compile_lane.mutex);
	return compile_lane.to_be_built == nullptr || compile_lane.to_be_built->rt_flags != p_rt_flags;
}

bool SceneShaderRaytracing::is_linking_done(uint32_t p_rt_flags) const {
	if (_needs_passes(p_rt_flags) && !is_linking_done(ir_pass_flags(p_rt_flags))) {
		return false;
	}
	HashMap<uint32_t, PipelineBundle>::ConstIterator it = pipeline_bundles.find(p_rt_flags);
	if (it == pipeline_bundles.end()) {
		return failed_async_variants.has(p_rt_flags);
	}
	if (!it->value.initial_pipeline_built || it->value.dirty) {
		return false;
	}
	MutexLock lock(compile_lane.mutex);
	return compile_lane.to_be_built == nullptr || compile_lane.to_be_built->rt_flags != p_rt_flags;
}

bool SceneShaderRaytracing::holds_first_trace(uint32_t p_rt_flags) const {
	if (!_before_first_cpu_trace()) {
		return false;
	}
	HashMap<uint32_t, PipelineBundle>::ConstIterator it = pipeline_bundles.find(p_rt_flags);
	if (it == pipeline_bundles.end()) {
		return false;
	}
	// Nor before the materials have settled: the scene's surfaces reach the first pipeline a few frames after it is built.
	if (it->value.dirty || bundle_tick < MAX(last_slot_fill_tick, it->value.built_tick) + CPU_SETTLE_TICKS) {
		return true;
	}
	MutexLock lock(compile_lane.mutex);
	return compile_lane.to_be_built != nullptr && compile_lane.to_be_built->rt_flags == p_rt_flags;
}

bool SceneShaderRaytracing::_before_first_cpu_trace() const {
	return _waits_for_links() && async_compilation_enabled && !traced_once;
}

// A CPU device takes minutes for what a GPU's driver compiles in the background, and its raster pipelines take as long.
// BERLENGA_PT_ASYNC_ON_CPU=1 (environment) treats it as a GPU, to test what a player sees meanwhile.
bool SceneShaderRaytracing::_waits_for_links() {
	static const bool waits = RD::get_singleton()->get_device_type() == RenderingDeviceEnums::DEVICE_TYPE_CPU && OS::get_singleton()->get_environment("BERLENGA_PT_ASYNC_ON_CPU") != "1";
	return waits;
}

bool SceneShaderRaytracing::is_pipeline_bundle_complete(uint32_t p_rt_flags) const {
	return is_pipeline_bundle_settled(p_rt_flags) && !pipeline_bundles.find(p_rt_flags)->value.link_failed;
}

static uint32_t _bit_count(uint32_t p_bits) {
	uint32_t count = 0;
	for (; p_bits != 0; p_bits &= p_bits - 1) {
		count++;
	}
	return count;
}

uint32_t SceneShaderRaytracing::_stand_in_cost(uint32_t p_flags, uint32_t p_rt_flags, bool p_last, bool p_this_frame) {
	const uint32_t elision_mask = scene_elision_mask(p_flags | p_rt_flags);
	const uint32_t feature_mask = ((1u << RT_SAMPLE_MODE_SHIFT) - 1u) & ~elision_mask;
	const uint32_t fog_mask = RT_FLAG_FOG_ENABLED | RT_FLAG_VOLUMETRIC_FOG_ENABLED;
	// Compiled in or not, these leave the picture and need nothing of their own, so a variant that has one more than this
	// frame stands in for it. Fog switched off reads as none: the scene data then holds a fog of zero density and a froxel
	// length of 0, so a cut from a foggy street to a room keeps tracing. Shadow rays find the same casters inline and
	// traced.
	const uint32_t harmless = fog_mask | RT_FLAG_RAY_QUERY_SHADOWS_ENABLED;
	// Set = left out. A variant may leave out what this scene lacks. The traced shadow ray behind the inline ones is only
	// counted as left out while shadows go inline, but what makes it needless holds either way.
	const uint32_t left_out = (p_rt_flags & elision_mask) | (p_this_frame && _shadow_fallback_unused() ? uint32_t(RT_FLAG_SCENE_NO_SHADOW_FALLBACK) : 0u);
	// Any other feature switched off since has had its resources released this frame (light reuse's reservoirs, the
	// timing image, ...; render_raytracing.cpp frees them as the setting turns off), and tracing a variant that still
	// reads them crashed the device.
	if ((p_flags & feature_mask & ~(p_rt_flags | harmless)) != 0 || (p_flags & elision_mask & ~left_out) != 0) {
		return UINT32_MAX;
	}
	// The variant traced last may go on without a feature just switched on (its resources are made and simply not
	// read), and with its own sample and bounce counts. Another must draw what this frame asks for, but for its fog,
	// which may come a little later: a cut that changes the fog and brings in a feature the last variant left out.
	const uint32_t missing = p_rt_flags & feature_mask & ~p_flags & ~uint32_t(RT_FLAG_RAY_QUERY_SHADOWS_ENABLED);
	const uint32_t counts = ~((1u << RT_SAMPLE_MODE_SHIFT) - 1u);
	const bool other_counts = ((p_flags ^ p_rt_flags) & counts) != 0;
	if (!p_last && ((missing & ~(p_this_frame ? fog_mask : 0u)) != 0 || other_counts)) {
		return UINT32_MAX;
	}
	// The fewest features missing, then the least compiled in for nothing.
	return 64 * (_bit_count(missing) + (other_counts ? 1 : 0)) + _bit_count((p_flags ^ p_rt_flags) & (feature_mask | elision_mask));
}

bool SceneShaderRaytracing::_needs_passes(uint32_t p_rt_flags) {
	return (p_rt_flags & RT_FLAG_INDIRECT_REUSE_ENABLED) && !(p_rt_flags & (RT_FLAG_IR_PASSES | RT_FLAG_PATH_CORE));
}

uint32_t SceneShaderRaytracing::_ready_materials(uint32_t p_rt_flags) const {
	uint32_t count = UINT32_MAX;
	if (!is_pipeline_bundle_complete(p_rt_flags)) {
		count = 0;
		HashMap<uint32_t, PipelineBundle>::ConstIterator it = pipeline_bundles.find(p_rt_flags);
		if (it != pipeline_bundles.end()) {
			for (bool ready : it->value.live_ready_mask) {
				count += ready ? 1 : 0;
			}
		}
	}
	// Reused light is shaded by the passes: a material they lack is missing as much as one the trace lacks.
	return _needs_passes(p_rt_flags) ? MIN(count, _ready_materials(ir_pass_flags(p_rt_flags))) : count;
}

uint32_t SceneShaderRaytracing::find_variant_to_trace(uint32_t p_rt_flags, uint32_t p_last_flags, bool p_own_ready, bool p_last_leaves_out) const {
	if (p_own_ready && _ready_materials(p_rt_flags) == UINT32_MAX) {
		return p_rt_flags;
	}
	// Those that hold every material first, the best stand-in among them. While none does (a material has just arrived, or
	// the scene is loading), the one that holds the most, this frame's own among them: a variant just built holds none.
	uint32_t best = UINT32_MAX;
	uint32_t best_cost = UINT32_MAX;
	uint32_t best_materials = 0;
	for (const KeyValue<uint32_t, PipelineBundle> &kv : pipeline_bundles) {
		const uint32_t flags = kv.key;
		uint32_t cost = 0;
		if (flags == p_rt_flags) {
			if (!p_own_ready) {
				continue;
			}
		} else {
			const bool last = flags == p_last_flags;
			// What it leaves out it only doesn't read, so nothing but the picture depends on it.
			const uint32_t back = last && p_last_leaves_out ? flags & scene_elision_mask(flags) & ~p_rt_flags : 0u;
			cost = kv.value.initial_pipeline_built ? _stand_in_cost(flags & ~back, p_rt_flags, last, true) : UINT32_MAX;
			if (cost != UINT32_MAX) {
				cost += 64 * _bit_count(back);
			}
			// Traced with reuse, it needs the passes' variant beside it.
			if (cost == UINT32_MAX || (_needs_passes(flags) && !is_pipeline_bundle_ready(ir_pass_flags(flags)))) {
				continue;
			}
		}
		const uint32_t materials = _ready_materials(flags);
		if (best == UINT32_MAX || materials > best_materials || (materials == best_materials && (cost < best_cost || (cost == best_cost && flags < best)))) {
			best = flags;
			best_cost = cost;
			best_materials = materials;
		}
	}
	return best;
}

uint32_t SceneShaderRaytracing::find_standby_variant(uint32_t p_full_flags) const {
	if (is_pipeline_bundle_ready(p_full_flags)) {
		return p_full_flags;
	}
	for (const KeyValue<uint32_t, PipelineBundle> &kv : pipeline_bundles) {
		if (kv.value.initial_pipeline_built && _stand_in_cost(kv.key, p_full_flags, false, false) != UINT32_MAX) {
			return kv.key;
		}
	}
	return p_full_flags;
}

bool SceneShaderRaytracing::_is_covered(uint32_t p_rt_flags) const {
	if (p_rt_flags & RT_FLAG_IR_PASSES) {
		// Wanted for as long as a trace that runs with them is, also one still on its way.
		const auto runs_with = [&](uint32_t p_trace) {
			return _needs_passes(p_trace) && ir_pass_flags(p_trace) == p_rt_flags;
		};
		for (const KeyValue<uint32_t, PipelineBundle> &kv : pipeline_bundles) {
			if (runs_with(kv.key) && !_is_covered(kv.key)) {
				return false;
			}
		}
		for (const VariantBuildTask *task : variant_tasks) {
			if (!task->ctx_only && runs_with(task->rt_flags)) {
				return false;
			}
		}
		for (const Pair<uint32_t, uint32_t> &pending : pending_precompiles) {
			if (runs_with(pending.first)) {
				return false;
			}
		}
	}
	for (const KeyValue<uint32_t, PipelineBundle> &kv : pipeline_bundles) {
		if (kv.key != p_rt_flags && _stand_in_cost(kv.key, p_rt_flags, false, false) != UINT32_MAX && _ready_materials(kv.key) == UINT32_MAX) {
			return true;
		}
	}
	return false;
}

uint32_t SceneShaderRaytracing::ir_pass_flags(uint32_t p_rt_flags) {
	// The passes read no sample count; hybrids follow RT_FLAG_IR_ENHANCED, which p_rt_flags already carries.
	return (p_rt_flags & ~(RT_SAMPLE_MODE_MASK << RT_SAMPLE_MODE_SHIFT)) | RT_FLAG_IR_PASSES;
}

uint32_t SceneShaderRaytracing::path_camera_flags(uint32_t p_rt_flags) {
	return (p_rt_flags & ~(RT_SAMPLE_MODE_MASK << RT_SAMPLE_MODE_SHIFT)) | RT_FLAG_PATH_CORE;
}

uint32_t SceneShaderRaytracing::path_bounce_flags(uint32_t p_rt_flags) {
	return path_camera_flags(p_rt_flags) | (1u << RT_SAMPLE_MODE_SHIFT);
}

uint32_t SceneShaderRaytracing::path_wavefront_flags(uint32_t p_rt_flags) {
	return path_camera_flags(p_rt_flags) | (2u << RT_SAMPLE_MODE_SHIFT);
}

bool SceneShaderRaytracing::emissive_pool_enabled() {
	static const bool enabled = bool(GLOBAL_GET("rendering/pathtracing/emissive_light_pool")); // Read once.
	return enabled;
}

uint32_t SceneShaderRaytracing::light_grid_flags(uint32_t p_rt_flags) {
	return (path_camera_flags(p_rt_flags) | (3u << RT_SAMPLE_MODE_SHIFT)) & ~uint32_t(RT_FLAG_DEPTH_COMPOSITE_ENABLED);
}

uint32_t SceneShaderRaytracing::caustics_flags(uint32_t p_rt_flags) {
	return light_grid_flags(p_rt_flags) | RT_FLAG_DEPTH_COMPOSITE_ENABLED;
}

bool SceneShaderRaytracing::caustics_own_pass() {
	static const bool own_pass = bool(GLOBAL_GET("rendering/pathtracing/caustics_own_pass"));
	return own_pass;
}

bool SceneShaderRaytracing::caustics_pass_wanted(uint32_t p_rt_flags) {
	return caustics_own_pass() && !(p_rt_flags & (RT_FLAG_SCENE_NO_MEDIA | RT_FLAG_HYBRID_GI)) &&
			GLOBAL_GET_CACHED(bool, "rendering/pathtracing/caustics") && GLOBAL_GET_CACHED(bool, "rendering/pathtracing/refraction");
}

bool SceneShaderRaytracing::light_grid_wanted() {
	return GLOBAL_GET_CACHED(bool, "rendering/pathtracing/transparent_lighting/enabled") &&
			GLOBAL_GET_CACHED(int, "rendering/pathtracing/max_transparency_layers") == 0;
}

// Scene-feature prediction (docs/ideas/pipeline-precompilation.md, "Cold start: link once").

static void _pt_pipeline_log(const char *p_what, uint32_t p_rt_flags, const String &p_rest);

static const struct {
	const char *name;
	uint32_t flag;
} RT_SCENE_FEATURE_NAMES[] = {
	{ "snow", SceneShaderRaytracing::RT_FLAG_SCENE_NO_SNOW },
	{ "local_lights", SceneShaderRaytracing::RT_FLAG_SCENE_NO_LOCAL_LIGHTS },
	{ "ground", SceneShaderRaytracing::RT_FLAG_SCENE_NO_GROUND },
	{ "blended_layers", SceneShaderRaytracing::RT_FLAG_SCENE_NO_BLENDED_LAYERS },
	{ "canopy_wet", SceneShaderRaytracing::RT_FLAG_SCENE_NO_CANOPY_WET },
	{ "moving_wet", SceneShaderRaytracing::RT_FLAG_SCENE_NO_MOVING_WET },
	{ "hair", SceneShaderRaytracing::RT_FLAG_SCENE_NO_HAIR },
	{ "volume", SceneShaderRaytracing::RT_FLAG_SCENE_NO_VOLUME },
	{ "simulated_gas", SceneShaderRaytracing::RT_FLAG_SCENE_NO_SIMULATED_GAS },
	{ "media", SceneShaderRaytracing::RT_FLAG_SCENE_NO_MEDIA },
};

String SceneShaderRaytracing::_scene_features_path() const {
	const String &cache_dir = ShaderRD::get_shader_cache_user_dir();
	return cache_dir.is_empty() ? String() : cache_dir.path_join("RaytracingSPIRV").path_join("scene_features.txt");
}

void SceneShaderRaytracing::_load_scene_features() {
	predicted_present_features = 0;
	const String path = _scene_features_path();
	if (path.is_empty() || !FileAccess::exists(path)) {
		return;
	}
	Ref<FileAccess> f = FileAccess::open(path, FileAccess::READ);
	if (f.is_null() || f->get_line() != "berlenga-rt-scene-features 1") {
		return;
	}
	while (!f->eof_reached()) {
		const String name = f->get_line().strip_edges();
		for (const auto &feature : RT_SCENE_FEATURE_NAMES) {
			if (name == feature.name) {
				predicted_present_features |= feature.flag;
			}
		}
	}
	saved_present_features = predicted_present_features;
}

void SceneShaderRaytracing::_save_scene_features() {
	saved_present_features = seen_present_features;
	const String path = _scene_features_path();
	if (path.is_empty()) {
		return;
	}
	String text = "berlenga-rt-scene-features 1\n";
	for (const auto &feature : RT_SCENE_FEATURE_NAMES) {
		if (seen_present_features & feature.flag) {
			text += String(feature.name) + "\n";
		}
	}
	DirAccess::make_dir_recursive_absolute(path.get_base_dir());
	const String tmp_path = path + ".tmp";
	Ref<FileAccess> f = FileAccess::open(tmp_path, FileAccess::WRITE);
	if (f.is_null()) {
		return;
	}
	f->store_string(text);
	f.unref();
	Ref<DirAccess> da = DirAccess::create_for_path(path);
	if (da.is_null() || da->rename(tmp_path, path) != OK) {
		DirAccess::remove_absolute(tmp_path);
	}
}

uint32_t SceneShaderRaytracing::predict_loading_variant(uint32_t p_rt_flags) {
	if (!GLOBAL_GET_CACHED(bool, "rendering/pathtracing/precompile/predict_scene_features")) {
		return p_rt_flags;
	}
	const uint64_t now = OS::get_singleton()->get_ticks_usec();
	if (prediction_start_usec == 0) {
		prediction_start_usec = now;
	}
	// A feature counts as used once a frame has held it (its elision bit clear while elision is on).
	if (GLOBAL_GET_CACHED(bool, "rendering/pathtracing/scene_feature_elision")) {
		seen_present_features |= scene_elision_mask(p_rt_flags) & ~p_rt_flags;
	}
	// Frames since a material last arrived: with builds on the render thread a frame can take seconds, so the
	// quiet period counts frames as well as time.
	if (last_slot_fill_usec != frames_quiet_since_fill) {
		frames_quiet_since_fill = last_slot_fill_usec;
		frames_since_slot_fill = 0;
	}
	frames_since_slot_fill++;
	const uint32_t predicted = p_rt_flags & ~(predicted_present_features & scene_elision_mask(p_rt_flags));
	if (!scene_features_settled && predicted != p_rt_flags) {
		// A predicted feature has not arrived: settled once the materials the last launch held have all arrived
		// (no slot held for one is left), none came for a few seconds and the predicted variant holds them all.
		bool held_slot_left = false;
		for (uint32_t i = 1; i < hit_group_slots.size() && !held_slot_left; i++) {
			held_slot_left = hit_group_slots[i].reserved && !hit_group_slots[i].listed;
		}
		const bool quiet = !held_slot_left && now - MAX(last_slot_fill_usec, prediction_start_usec) >= SCENE_FEATURES_SETTLE_USEC && frames_since_slot_fill >= SCENE_FEATURES_SETTLE_FRAMES && is_pipeline_bundle_complete(predicted);
		if (quiet || now - prediction_start_usec >= SCENE_FEATURES_GIVE_UP_USEC) {
			scene_features_settled = true;
			_pt_pipeline_log("settled", p_rt_flags, vformat("predicted 0x%x", predicted));
		}
	} else if (!scene_features_settled && (seen_present_features & predicted_present_features) == predicted_present_features) {
		// Every predicted feature has arrived: the prediction is the scene.
		scene_features_settled = true;
	}
	// Written once the scene has loaded, and again when a feature arrives later (snow streamed in): the next launch
	// keeps compiled in what this one ended up using.
	if (scene_features_settled && seen_present_features != saved_present_features) {
		_save_scene_features();
	}
	return scene_features_settled ? p_rt_flags : predicted;
}

void SceneShaderRaytracing::set_traced_variant(uint32_t p_rt_flags) {
	traced_rt_flags = p_rt_flags;
	_count_traced_variant(p_rt_flags);
	if (p_rt_flags & RT_FLAG_INDIRECT_REUSE_ENABLED) {
		// The reuse passes' own variant runs with it every frame (render_forward_clustered_pt.cpp): precompiled with it.
		_count_traced_variant(ir_pass_flags(p_rt_flags));
	}
	if (light_grid_wanted()) {
		_count_traced_variant(light_grid_flags(p_rt_flags)); // so does the transparents' light grid's
	}
	if (caustics_pass_wanted(p_rt_flags)) {
		_count_traced_variant(caustics_flags(p_rt_flags)); // and the caustics' photons'
	}
}

RSE::PathtracingDenoiser SceneShaderRaytracing::get_effective_denoiser(RID p_environment) {
	if (p_environment.is_null()) {
		return RSE::PT_DENOISER_NONE;
	}
	const RendererEnvironmentStorage *env_storage = RendererEnvironmentStorage::get_singleton();
	if (is_debug_vis_mode(env_storage->environment_get_pathtracing_debug_mode(p_environment))) {
		return RSE::PT_DENOISER_NONE;
	}
	return env_storage->environment_get_pathtracing_denoiser(p_environment);
}

uint32_t SceneShaderRaytracing::compute_rt_flags(RID p_environment, bool p_fog_enabled, bool p_volumetric_fog_enabled) {
	uint32_t flags = RT_FLAG_NONE;
	uint32_t sample_count = 1;
	uint32_t max_bounces = 3;

	if (p_environment.is_valid()) {
		RendererEnvironmentStorage *env_storage = RendererEnvironmentStorage::get_singleton();

		const int debug_mode = env_storage->environment_get_pathtracing_debug_mode(p_environment);
		if (debug_mode == RT_DEBUG_TIMING_HEATMAP) {
			if (RD::get_singleton()->has_feature(RD::SUPPORTS_SHADER_DEVICE_CLOCK)) {
				flags |= RT_FLAG_TIMING_ENABLED;
			} else {
				WARN_PRINT_ONCE("PT Timing Heatmap requires VK_KHR_shader_clock with shaderDeviceClock support. Rendering normal path tracing.");
			}
		} else if (is_debug_vis_mode(debug_mode)) {
			flags |= RT_FLAG_DEBUG_VIS_ENABLED;
		}

		if (use_inline_shadow_rays()) {
			flags |= RT_FLAG_RAY_QUERY_SHADOWS_ENABLED;
		}

		sample_count = MAX(1, env_storage->environment_get_pathtracing_samples_per_pixel(p_environment));
		max_bounces = MAX(0, env_storage->environment_get_pathtracing_max_bounces(p_environment));
		if (get_effective_denoiser(p_environment) == RSE::PT_DENOISER_DLSS_RAY_RECONSTRUCTION) {
			flags |= RT_FLAG_DLSS_RR_ENABLED;
		}
	}

	if (p_fog_enabled) {
		flags |= RT_FLAG_FOG_ENABLED;
	}
	if (p_volumetric_fog_enabled) {
		flags |= RT_FLAG_VOLUMETRIC_FOG_ENABLED;
	}
	// Keyed on the budget rather than scene content, so decals never trigger a recompile mid-game.
	if (GLOBAL_GET_CACHED(int, "rendering/pathtracing/max_decals") > 0) {
		flags |= RT_FLAG_DECALS_ENABLED;
	}
	// Reuse passes are settings, not scene content: compiled in only while on (a toggle recompiles once).
	if (GLOBAL_GET_CACHED(bool, "rendering/pathtracing/indirect_reuse")) {
		flags |= RT_FLAG_INDIRECT_REUSE_ENABLED;
		if (GLOBAL_GET_CACHED(bool, "rendering/pathtracing/indirect_reuse_enhanced")) {
			flags |= RT_FLAG_IR_ENHANCED;
		}
	}
	if (GLOBAL_GET_CACHED(bool, "rendering/pathtracing/light_reuse")) {
		flags |= RT_FLAG_LIGHT_REUSE_ENABLED;
	}
	if (GLOBAL_GET_CACHED(bool, "rendering/pathtracing/sky_light_sampling")) {
		flags |= RT_FLAG_SKY_NEE_ENABLED;
	}

	// Only where the device has shader execution reordering: the SER pipeline does not build on one that
	// lacks it (e.g. Mesa's CPU driver), and the frame then falls back to an untraced image.
	if (GLOBAL_GET("rendering/pathtracing/use_shader_execution_reordering") && RD::get_singleton()->has_feature(RD::SUPPORTS_RAYTRACING_INVOCATION_REORDER)) {
		flags |= RT_FLAG_SER_ENABLED;
	}
	perf_feature_set(PERF_RT_REORDERING, !(flags & RT_FLAG_SER_ENABLED) ? 0 : (RD::get_singleton()->has_feature(RD::SUPPORTS_RAYTRACING_INVOCATION_REORDER_NV) ? 2 : 1));

	return rt_flags_pack(flags, sample_count, max_bounces);
}

// Scene-feature elision (docs/ideas/optimisation.md, "Scene-feature elision"): a branch the scene never takes still
// reserves its registers in every hit shader, so a BaseMaterial3D feature no material holds is compiled out through
// the RT_FLAGS specialization constant. The material storage counts its materials' feature bits, so a material
// loaded this frame is counted before the frame picks its variant; the variant switch keeps the image (see
// render_forward_clustered_pt.cpp).
// Nothing in the scene needs a pipeline shader for its shadow: no procedural primitive, no swept sphere and no material
// that only its own shader can answer for.
bool SceneShaderRaytracing::_shadow_fallback_unused() {
	return GLOBAL_GET_CACHED(bool, "rendering/pathtracing/shadow_fallback_elision") && shadow_callable_materials.get() == 0 &&
			!GLOBAL_GET_CACHED(bool, "rendering/pathtracing/linear_swept_spheres") && procedural_instance_count.get() == 0;
}

uint32_t SceneShaderRaytracing::compute_scene_elision_flags(bool p_indirect_reuse) {
	if (!GLOBAL_GET_CACHED(bool, "rendering/pathtracing/scene_feature_elision")) {
		return 0;
	}
	const RTBaseMaterialState used = RTBaseMaterialState::decode(RendererRD::MaterialStorage::get_singleton()->material_get_rt_state_bits_in_use());
	uint32_t flags = 0;
	if (!used.snow && !used.glaze) { // Both are winter's: they share a bit.
		flags |= RT_FLAG_SCENE_NO_SNOW;
	}
	if (!used.ground_deform_patch && !used.ground_deform_terrain) {
		flags |= RT_FLAG_SCENE_NO_GROUND;
	}
	if (!used.wetness_canopy) {
		flags |= RT_FLAG_SCENE_NO_CANOPY_WET;
	}
	if (!used.wetness_moving && !used.wetness_body && !used.mud) { // All on what moves: they share a bit.
		flags |= RT_FLAG_SCENE_NO_MOVING_WET;
	}
	if (!used.hair) {
		flags |= RT_FLAG_SCENE_NO_HAIR;
	}
	// The inline shadow ray needs the pipeline only for procedural primitives, swept spheres and custom shaders that alone
	// know their shadow. With none of them in the scene the closest hit leaves out its traced shadow rays and its calls,
	// which shrinks every hit shader. A procedural instance turns them back on in the frame it is created, a material the
	// frame after it is first traced. Only while shadow rays go inline: traced variants would otherwise rebuild for a flag
	// they never read.
	if (use_inline_shadow_rays() && _shadow_fallback_unused()) {
		flags |= RT_FLAG_SCENE_NO_SHADOW_FALLBACK;
	}
	// No gas volume lately: the raygen leaves out delta tracking, the volume's lights and shimmer (60% of its
	// instructions with caustics). The variant that leaves nothing out stands by, so a fire that starts traces with it
	// from its second frame.
	if (!RTVolumes::seen_recently()) {
		flags |= RT_FLAG_SCENE_NO_VOLUME;
	}
	// Mist alone, a waterfall's: the raygen leaves out the simulated smoke's sparse atlas, its glow and its heat shimmer.
	// Set without any gas too, so that a flag that is clear always means a feature the scene has.
	if (!p_indirect_reuse && GLOBAL_GET_CACHED(bool, "rendering/pathtracing/simulated_gas_elision") && !RTVolumes::simulated_seen_recently()) {
		flags |= RT_FLAG_SCENE_NO_SIMULATED_GAS;
	}
	return flags;
}

namespace {

using SL = ShaderLanguage;

struct VertexBuiltinDependency {
	const char *name;
	uint32_t mask;
};

// Spatial built-ins readable in vertex() whose value changes between captures.
const VertexBuiltinDependency vertex_builtin_dependencies[] = {
	{ "TIME", RTVertexCapture::DEP_TIME },
	{ "PREV_TIME", RTVertexCapture::DEP_TIME },
	{ "EXPOSURE", RTVertexCapture::DEP_CAMERA },
	{ "VIEW_MATRIX", RTVertexCapture::DEP_CAMERA },
	{ "INV_VIEW_MATRIX", RTVertexCapture::DEP_CAMERA },
	{ "MAIN_CAM_INV_VIEW_MATRIX", RTVertexCapture::DEP_CAMERA },
	{ "PROJECTION_MATRIX", RTVertexCapture::DEP_CAMERA },
	{ "INV_PROJECTION_MATRIX", RTVertexCapture::DEP_CAMERA },
	{ "VIEWPORT_SIZE", RTVertexCapture::DEP_CAMERA },
	{ "CAMERA_POSITION_WORLD", RTVertexCapture::DEP_CAMERA },
	{ "CAMERA_DIRECTION_WORLD", RTVertexCapture::DEP_CAMERA },
	{ "CAMERA_VISIBLE_LAYERS", RTVertexCapture::DEP_CAMERA },
	{ "EYE_OFFSET", RTVertexCapture::DEP_CAMERA },
	{ "VIEW_INDEX", RTVertexCapture::DEP_CAMERA },
	{ "MODEL_MATRIX", RTVertexCapture::DEP_MODEL_TRANSFORM },
	{ "ASSEMBLY_MATRIX", RTVertexCapture::DEP_MODEL_TRANSFORM },
	{ "MODEL_NORMAL_MATRIX", RTVertexCapture::DEP_MODEL_TRANSFORM },
	{ "NODE_POSITION_WORLD", RTVertexCapture::DEP_MODEL_TRANSFORM },
	{ "NODE_POSITION_VIEW", RTVertexCapture::DEP_CAMERA | RTVertexCapture::DEP_MODEL_TRANSFORM },
	{ "MODELVIEW_MATRIX", RTVertexCapture::DEP_CAMERA | RTVertexCapture::DEP_MODEL_TRANSFORM },
	{ "MODELVIEW_NORMAL_MATRIX", RTVertexCapture::DEP_CAMERA | RTVertexCapture::DEP_MODEL_TRANSFORM },
};

uint32_t uniform_scope_dependency(SL::ShaderNode::Uniform::Scope p_scope) {
	switch (p_scope) {
		case SL::ShaderNode::Uniform::SCOPE_INSTANCE:
			return RTVertexCapture::DEP_INSTANCE_UNIFORMS;
		case SL::ShaderNode::Uniform::SCOPE_GLOBAL:
			return RTVertexCapture::DEP_GLOBAL_UNIFORMS;
		default:
			return RTVertexCapture::DEP_MATERIAL_UNIFORMS;
	}
}

// Global uniforms are only type-checked in the editor; unknown ones fail the parse there.
SL::DataType global_shader_uniform_type(const StringName &p_name) {
	if (!RSG::material_storage) {
		return SL::TYPE_MAX;
	}
	return SL::DataType(RS::global_shader_uniform_type_get_shader_datatype(RSG::material_storage->global_shader_parameter_get_type(p_name)));
}

// Accumulates the dependencies of everything reachable from one entry point of a parsed shader.
class VertexDependencyCollector {
	const SL::ShaderNode *shader = nullptr;
	HashSet<StringName> visited_functions;
	RTVertexCapture::VertexDependencies dependencies;

	void visit_identifier(const StringName &p_name) {
		const HashMap<StringName, SL::ShaderNode::Uniform>::ConstIterator uniform = shader->uniforms.find(p_name);
		if (uniform) {
			dependencies.mask |= uniform_scope_dependency(uniform->value.scope);
			if (uniform->value.scope == SL::ShaderNode::Uniform::SCOPE_GLOBAL && !dependencies.global_uniforms.has(p_name)) {
				dependencies.global_uniforms.push_back(p_name);
			}
			if (uniform->value.scope != SL::ShaderNode::Uniform::SCOPE_GLOBAL && uniform->value.scope != SL::ShaderNode::Uniform::SCOPE_INSTANCE &&
					SL::is_sampler_type(uniform->value.type) && !dependencies.material_textures.has(p_name)) {
				dependencies.material_textures.push_back(p_name);
			}
			return;
		}
		const String name = p_name;
		for (const VertexBuiltinDependency &builtin : vertex_builtin_dependencies) {
			if (name == builtin.name) {
				dependencies.mask |= builtin.mask;
				return;
			}
		}
	}

	void visit_nodes(const Vector<SL::Node *> &p_nodes) {
		for (const SL::Node *node : p_nodes) {
			visit(node);
		}
	}

	void visit(const SL::Node *p_node) {
		if (!p_node) {
			return;
		}
		switch (p_node->type) {
			case SL::Node::NODE_TYPE_BLOCK: {
				for (const SL::Node *statement : static_cast<const SL::BlockNode *>(p_node)->statements) {
					visit(statement);
				}
			} break;
			case SL::Node::NODE_TYPE_VARIABLE: {
				const SL::VariableNode *variable = static_cast<const SL::VariableNode *>(p_node);
				if (!variable->is_local) {
					visit_identifier(variable->name);
				}
			} break;
			case SL::Node::NODE_TYPE_VARIABLE_DECLARATION: {
				for (const SL::VariableDeclarationNode::Declaration &declaration : static_cast<const SL::VariableDeclarationNode *>(p_node)->declarations) {
					visit(declaration.size_expression);
					visit_nodes(declaration.initializer);
				}
			} break;
			case SL::Node::NODE_TYPE_CONSTANT: {
				for (const SL::VariableDeclarationNode::Declaration &declaration : static_cast<const SL::ConstantNode *>(p_node)->array_declarations) {
					visit_nodes(declaration.initializer);
				}
			} break;
			case SL::Node::NODE_TYPE_OPERATOR: {
				visit_nodes(static_cast<const SL::OperatorNode *>(p_node)->arguments);
			} break;
			case SL::Node::NODE_TYPE_CONTROL_FLOW: {
				const SL::ControlFlowNode *flow = static_cast<const SL::ControlFlowNode *>(p_node);
				visit_nodes(flow->expressions);
				for (const SL::BlockNode *block : flow->blocks) {
					visit(block);
				}
			} break;
			case SL::Node::NODE_TYPE_MEMBER: {
				const SL::MemberNode *member = static_cast<const SL::MemberNode *>(p_node);
				visit(member->owner);
				visit(member->index_expression);
				visit(member->assign_expression);
				visit(member->call_expression);
			} break;
			case SL::Node::NODE_TYPE_ARRAY: {
				const SL::ArrayNode *array = static_cast<const SL::ArrayNode *>(p_node);
				if (!array->is_local) {
					visit_identifier(array->name);
				}
				visit(array->index_expression);
				visit(array->call_expression);
				visit(array->assign_expression);
			} break;
			case SL::Node::NODE_TYPE_ARRAY_CONSTRUCT: {
				visit_nodes(static_cast<const SL::ArrayConstructNode *>(p_node)->initializer);
			} break;
			default:
				break;
		}
	}

	void visit_function(const StringName &p_name) {
		if (visited_functions.has(p_name)) {
			return;
		}
		visited_functions.insert(p_name);
		// vfunctions, not the functions map, holds the call graph (uses_function).
		for (const SL::ShaderNode::Function &function : shader->vfunctions) {
			if (function.name != p_name) {
				continue;
			}
			if (function.function) {
				visit(function.function->body);
			}
			for (const StringName &callee : function.uses_function) {
				visit_function(callee);
			}
			return;
		}
	}

public:
	RTVertexCapture::VertexDependencies collect(const SL::ShaderNode *p_shader, const StringName &p_entry_point) {
		shader = p_shader;
		visited_functions.clear();
		dependencies = RTVertexCapture::VertexDependencies();
		dependencies.mask = 0;
		visit_function(p_entry_point);
		return dependencies;
	}
};

RTVertexCapture::VertexDependencies unparsed_vertex_dependencies() {
	RTVertexCapture::VertexDependencies dependencies;
	dependencies.mask = RTVertexCapture::DEP_ALL;
	return dependencies;
}

} // namespace

RTVertexCapture::VertexDependencies SceneShaderRaytracing::compute_vertex_capture_dependencies(const String &p_code) {
	const ShaderTypes *types = ShaderTypes::get_singleton();
	ERR_FAIL_NULL_V(types, unparsed_vertex_dependencies());

	ShaderLanguage::ShaderCompileInfo info;
	info.functions = types->get_functions(RSE::SHADER_SPATIAL);
	info.render_modes = types->get_modes(RSE::SHADER_SPATIAL);
	info.stencil_modes = types->get_stencil_modes(RSE::SHADER_SPATIAL);
	info.shader_types = types->get_types();
	info.global_shader_uniform_type_func = global_shader_uniform_type;

	ShaderLanguage parser;
	if (parser.compile(p_code, info) != OK) {
		return unparsed_vertex_dependencies();
	}
	VertexDependencyCollector collector;
	RTVertexCapture::VertexDependencies dependencies = collector.collect(parser.get_shader(), SNAME("vertex"));
	// World-space VERTEX is mapped back through the model transform after vertex().
	if (parser.get_shader()->render_modes.has(SNAME("world_vertex_coords"))) {
		dependencies.mask |= RTVertexCapture::DEP_MODEL_TRANSFORM;
	}
	return dependencies;
}

SceneShaderRaytracing *SceneShaderRaytracing::get_singleton() {
	if (singleton == nullptr) {
		MutexLock lock(SceneShaderRaytracing::singleton_mutex);
		if (singleton == nullptr) {
			memnew(SceneShaderRaytracing);
		}
	}
	return singleton;
}

// Per-rt_flags base SPIR-V + HG templates (immutable cache for worker tasks).

// The wavefront's variant (path_wavefront_flags()): the only one whose hits are recorded for a shade kernel.
bool SceneShaderRaytracing::_records_hits(uint32_t p_rt_flags) {
	return (p_rt_flags & RT_FLAG_PATH_CORE) && ((p_rt_flags >> RT_SAMPLE_MODE_SHIFT) & RT_SAMPLE_MODE_MASK) == 2u;
}

uint32_t SceneShaderRaytracing::_compile_context_key(uint32_t p_rt_flags) {
	// What changes the GLSL source: the raygen variant and the injected defines below. Everything else in rt_flags
	// (sample count, bounces, denoiser) is a specialization constant, so those bundles share the compiled stages.
	uint32_t key = _raygen_variant_from_rt_flags(p_rt_flags);
	if (p_rt_flags & RT_FLAG_DEBUG_VIS_ENABLED) {
		key |= 1u << 31;
	}
	if (p_rt_flags & RT_FLAG_TIMING_ENABLED) {
		key |= 1u << 30;
	}
	if (p_rt_flags & RT_FLAG_DECALS_ENABLED) {
		key |= 1u << 29;
	}
	if (p_rt_flags & RT_FLAG_HYBRID_GI) {
		key |= 1u << 28;
	}
	if (_records_hits(p_rt_flags)) {
		key |= 1u << 27;
	}
	return key;
}

// Shared hit group and base shaders (see shared_shaders in the header).
uint64_t SceneShaderRaytracing::_shader_key(const Vector<RD::ShaderStageSPIRVData> &p_stages) {
	uint32_t a = 0x9e3779b9u;
	uint32_t b = 0x85ebca6bu;
	uint64_t size = 0;
	for (const RD::ShaderStageSPIRVData &stage : p_stages) {
		a = hash_murmur3_one_32(uint32_t(stage.shader_stage), a);
		b = hash_murmur3_one_32(uint32_t(stage.shader_stage), b);
		a = hash_murmur3_buffer(stage.spirv.ptr(), stage.spirv.size(), a);
		b = hash_murmur3_buffer(stage.spirv.ptr(), stage.spirv.size(), b);
		size += stage.spirv.size();
	}
	return ((uint64_t(a) << 32) | b) ^ (size * 0x9e3779b97f4a7c15ull);
}

uint64_t SceneShaderRaytracing::_shader_key(const Vector<uint8_t> &p_binary) {
	const uint32_t a = hash_murmur3_buffer(p_binary.ptr(), p_binary.size(), 0x27d4eb2fu);
	const uint32_t b = hash_murmur3_buffer(p_binary.ptr(), p_binary.size(), 0x165667b1u);
	// The top bit tells binaries from stage sets.
	return (((uint64_t(a) << 32) | b) ^ (uint64_t(p_binary.size()) * 0x9e3779b97f4a7c15ull)) | (1ull << 63);
}

RID SceneShaderRaytracing::_shader_acquire(uint64_t p_key) {
	MutexLock lock(shared_shaders_mutex);
	SharedShader *shared = shared_shaders.getptr(p_key);
	if (!shared) {
		return RID();
	}
	shared->refs++;
	return shared->rid;
}

// Registers a shader just made from p_key's code. Another thread may have made the same one meanwhile: then that one
// is used and this one freed.
RID SceneShaderRaytracing::_shader_share(uint64_t p_key, RID p_new) {
	MutexLock lock(shared_shaders_mutex);
	SharedShader *shared = shared_shaders.getptr(p_key);
	if (shared) {
		shared->refs++;
		RD::get_singleton()->free_rid(p_new);
		return shared->rid;
	}
	SharedShader entry;
	entry.rid = p_new;
	entry.refs = 1;
	shared_shaders.insert(p_key, entry);
	shared_shader_keys.insert(p_new, p_key);
	return p_new;
}

RID SceneShaderRaytracing::_shader_from_bytecode_shared(const Vector<uint8_t> &p_binary) {
	const uint64_t key = _shader_key(p_binary);
	RID rid = _shader_acquire(key);
	if (rid.is_valid()) {
		return rid;
	}
	rid = RD::get_singleton()->shader_create_from_bytecode(p_binary);
	if (rid.is_null()) {
		return RID();
	}
	return _shader_share(key, rid);
}

void SceneShaderRaytracing::_shader_release(RID p_shader) {
	if (p_shader.is_null()) {
		return;
	}
	{
		MutexLock lock(shared_shaders_mutex);
		HashMap<RID, uint64_t>::Iterator kit = shared_shader_keys.find(p_shader);
		if (kit != shared_shader_keys.end()) {
			SharedShader *shared = shared_shaders.getptr(kit->value);
			if (shared && --shared->refs > 0) {
				return;
			}
			shared_shaders.erase(kit->value);
			shared_shader_keys.remove(kit);
		}
	}
	RD::get_singleton()->free_rid(p_shader);
}

Vector<RD::PipelineSpecializationConstant> SceneShaderRaytracing::_hit_stage_spec_constants(uint32_t p_rt_flags) {
	Vector<RD::PipelineSpecializationConstant> spec_constants;
	RD::PipelineSpecializationConstant sc;
	sc.constant_id = 0;
	sc.type = RD::PIPELINE_SPECIALIZATION_CONSTANT_TYPE_INT;
	sc.int_value = (int)(p_rt_flags & RT_HIT_STAGE_FLAGS_MASK);
	spec_constants.push_back(sc);
	return spec_constants;
}

Vector<uint8_t> SceneShaderRaytracing::_compile_spirv_cached(RD::ShaderStage p_stage, const String &p_source, String *r_error, bool p_serialize) {
	// Keyed like ShaderRD's cache: the engine build, the graphics API and device (the SPIR-V target follows its
	// API version) and debug info all change the SPIR-V.
	String path;
	const String &cache_dir = ShaderRD::get_shader_cache_user_dir();
	if (!cache_dir.is_empty()) {
		StringBuilder key;
		key.append("[GodotVersionHash]");
		key.append(GODOT_VERSION_HASH);
		key.append("[Device]");
		key.append(RD::get_singleton()->get_device_api_name());
		key.append(RD::get_singleton()->get_device_api_version());
		key.append(RD::get_singleton()->get_device_name());
		key.append("[DebugInfo]");
		key.append(Engine::get_singleton()->is_generate_spirv_debug_info_enabled() ? "1" : "0");
		key.append("[Stage]");
		key.append(itos(p_stage));
		key.append("[Source]");
		key.append(p_source);
		path = cache_dir.path_join("RaytracingSPIRV").path_join(key.as_string().sha256_text() + ".spv");

		Ref<FileAccess> f = FileAccess::open(path, FileAccess::READ);
		if (f.is_valid()) {
			Vector<uint8_t> spirv = f->get_buffer(f->get_length());
			// A SPIR-V module starts with its magic number; anything else is a torn write.
			if (spirv.size() >= 20 && (spirv.size() % 4) == 0 && spirv[0] == 0x03 && spirv[1] == 0x02 && spirv[2] == 0x23 && spirv[3] == 0x07) {
				return spirv;
			}
		}
	}

	Vector<uint8_t> spirv;
	if (p_serialize) {
		MutexLock lock(spirv_compile_mutex);
		spirv = RD::get_singleton()->shader_compile_spirv_from_source(p_stage, p_source, RD::SHADER_LANGUAGE_GLSL, r_error);
	} else {
		spirv = RD::get_singleton()->shader_compile_spirv_from_source(p_stage, p_source, RD::SHADER_LANGUAGE_GLSL, r_error);
	}

	if (!path.is_empty() && !spirv.is_empty()) {
		DirAccess::make_dir_recursive_absolute(path.get_base_dir());
		// Written to a temporary name and renamed, so a reader never sees half a file.
		const String tmp_path = path + vformat(".%d.tmp", Thread::get_caller_id());
		Ref<FileAccess> f = FileAccess::open(tmp_path, FileAccess::WRITE);
		if (f.is_valid()) {
			f->store_buffer(spirv);
			f.unref();
			Ref<DirAccess> da = DirAccess::create_for_path(path);
			if (da.is_null() || da->rename(tmp_path, path) != OK) {
				DirAccess::remove_absolute(tmp_path);
			}
		}
	}
	return spirv;
}

Vector<RD::ShaderStageSPIRVData> SceneShaderRaytracing::_compile_stages_cached(const Vector<String> &p_stage_sources) {
	// ShaderRD::compile_stages() through the disk cache.
	Vector<RD::ShaderStageSPIRVData> stages;
	for (int i = 0; i < p_stage_sources.size(); i++) {
		if (p_stage_sources[i].strip_edges().is_empty()) {
			continue;
		}
		String error;
		RD::ShaderStageSPIRVData stage;
		stage.shader_stage = RD::ShaderStage(i);
		stage.spirv = _compile_spirv_cached(stage.shader_stage, p_stage_sources[i], &error);
		if (stage.spirv.is_empty()) {
			ERR_PRINT("Error compiling " + String(RD::SHADER_STAGE_NAMES[i]) + " shader.");
			ERR_PRINT(error);
			return Vector<RD::ShaderStageSPIRVData>();
		}
		stages.push_back(stage);
	}
	return stages;
}

bool SceneShaderRaytracing::_ensure_variant_compile_context(uint32_t p_rt_flags) {
	const uint32_t ctx_key = _compile_context_key(p_rt_flags);
	if (!variant_compile_contexts.has(ctx_key)) {
		if (!_build_variant_compile_context(p_rt_flags)) {
			return false;
		}
	}
	const VariantCompileContext &shared = variant_compile_contexts[ctx_key];

	// The layout-defining base_shader RID for uniform sets, one per bundle, from the shared binary.
	HashMap<uint32_t, PipelineBundle>::Iterator bit = pipeline_bundles.find(p_rt_flags);
	if (bit != pipeline_bundles.end() && bit->value.base_shader.is_valid()) {
		return true;
	}
	RID base_shader_rd = _shader_from_bytecode_shared(shared.base_binary);
	ERR_FAIL_COND_V(!base_shader_rd.is_valid(), false);
	RD::get_singleton()->set_resource_name(base_shader_rd, vformat("RT base shader [flags=0x%x]", p_rt_flags));

	PipelineBundle &bundle = pipeline_bundles[p_rt_flags];
	bundle.base_shader = base_shader_rd;
	_bundle_resize_for_slots(bundle);
	if (!bundle.per_hg_states.is_empty()) {
		bundle.per_hg_states[0] = HGState::Ready;
	}
	return true;
}

bool SceneShaderRaytracing::_build_variant_compile_context(uint32_t p_rt_flags) {
	VariantCompileContext ctx;
	Vector<String> sources;
	if (!_prepare_variant_sources(p_rt_flags, ctx, sources)) {
		return false;
	}
	if (!_compile_variant_context(sources, ctx)) {
		return false;
	}
	variant_compile_contexts.insert(_compile_context_key(p_rt_flags), ctx);
	return true;
}

// Render thread: ShaderRD may (re)initialize the version while building the sources.
bool SceneShaderRaytracing::_prepare_variant_sources(uint32_t p_rt_flags, VariantCompileContext &r_ctx, Vector<String> &r_sources) {
	ERR_FAIL_COND_V(!raygen_shader_version.is_valid(), false);

	int variant = (int)_raygen_variant_from_rt_flags(p_rt_flags);

	Vector<String> sources = raygen_shader.version_build_variant_stage_sources(raygen_shader_version, variant);
	ERR_FAIL_COND_V(sources.is_empty(), false);

	auto inject_define = [](Vector<String> &p_sources, const String &p_define) {
		for (int i = 0; i < p_sources.size(); i++) {
			if (p_sources[i].is_empty()) {
				continue;
			}
			int ver_pos = p_sources[i].find("#version");
			if (ver_pos >= 0) {
				int nl = p_sources[i].find("\n", ver_pos);
				if (nl >= 0) {
					p_sources.write[i] = p_sources[i].insert(nl + 1, p_define);
				}
			}
		}
	};

	// Fixed intersection hit-attribute layout for all variants (keeps base_shader layout stable).
	inject_define(sources, "#define ENABLE_INTERSECTION_SHADERS\n");

	if (p_rt_flags & RT_FLAG_DEBUG_VIS_ENABLED) {
		inject_define(sources, "#define RT_DEBUG_ENABLED\n");
	}
	if (p_rt_flags & RT_FLAG_TIMING_ENABLED) {
		inject_define(sources, "#define RT_TIMING_ENABLED\n");
	}
	if (p_rt_flags & RT_FLAG_DECALS_ENABLED) {
		inject_define(sources, "#define RT_DECALS_ENABLED\n");
	}
	if (p_rt_flags & RT_FLAG_HYBRID_GI) {
		inject_define(sources, "#define RT_HYBRID_GI\n");
	}
	if (_records_hits(p_rt_flags)) {
		inject_define(sources, "#define RT_WF_HITS\n");
	}
	if (opaque_shadow_traversal()) {
		inject_define(sources, "#define RT_OPAQUE_SHADOW_TRAVERSAL\n");
	}
	// rendering/pathtracing/shadow_ray_skip_unlit, read once like the setting above.
	static const bool shadow_skip_unlit = bool(GLOBAL_GET("rendering/pathtracing/shadow_ray_skip_unlit"));
	if (shadow_skip_unlit) {
		inject_define(sources, "#define RT_SHADOW_SKIP_UNLIT\n");
	}
	// rendering/pathtracing/hit_motion_once: a hit finds where its point was last frame once, for all that ask.
	static const bool hit_motion_once = bool(GLOBAL_GET("rendering/pathtracing/hit_motion_once"));
	if (hit_motion_once) {
		inject_define(sources, "#define RT_HIT_MOTION_ONCE\n");
	}
	// rendering/pathtracing/shadow_single_site: the closest hit traces its light samples' shadow rays from one place.
	static const bool shadow_single_site = bool(GLOBAL_GET("rendering/pathtracing/shadow_single_site"));
	if (shadow_single_site) {
		inject_define(sources, "#define RT_SHADOW_SINGLE_SITE\n");
	}
	if (emissive_pool_enabled()) {
		inject_define(sources, "#define RT_EMISSIVE_POOL\n");
	}
	// Env BERLENGA_RT_COHERENT_TABLES=1: the tables hits read are coherent again (raytracing_inc.glsl), for A/B launches.
	static const bool coherent_tables = OS::get_singleton()->get_environment("BERLENGA_RT_COHERENT_TABLES") == "1";
	if (coherent_tables) {
		inject_define(sources, "#define RT_COHERENT_TABLES\n");
	}
	// rendering/pathtracing/shading_normal_adaptation: Iray's shading normal adaption in place of the grazing-angle lerp
	// (brdf_inc.glsl clampShadingNormal()). Env BERLENGA_PT_SHADING_NORMAL_ADAPT=0/1 overrides it for A/B launches.
	static const bool shading_normal_adapt = []() {
		const String env = OS::get_singleton()->get_environment("BERLENGA_PT_SHADING_NORMAL_ADAPT");
		return env.is_empty() ? bool(GLOBAL_GET("rendering/pathtracing/shading_normal_adaptation")) : env == "1";
	}();
	if (shading_normal_adapt) {
		inject_define(sources, "#define RT_SHADING_NORMAL_ADAPT\n");
	}
	// rendering/pathtracing/shadow_resolve_at_end: with the single site, the shadow rays go at the end of the hit.
	static const bool shadow_resolve_at_end = bool(GLOBAL_GET("rendering/pathtracing/shadow_resolve_at_end"));
	if (shadow_resolve_at_end) {
		inject_define(sources, "#define RT_SHADOW_RESOLVE_LATE\n");
	}
	// rendering/pathtracing/sky_ray_at_end: with the shadow rays at the end of the hit, the sky's visibility ray as well.
	static const bool sky_ray_at_end = bool(GLOBAL_GET("rendering/pathtracing/sky_ray_at_end"));
	if (sky_ray_at_end) {
		inject_define(sources, "#define RT_SKY_RESOLVE_LATE\n");
	}
	// rendering/pathtracing/caustics_own_pass: the photons run in their own variant (caustics_flags()), not in the trace.
	if (caustics_own_pass()) {
		inject_define(sources, "#define RT_CAUSTICS_OWN_PASS\n");
	}
	// rendering/pathtracing/shadow_call_compact: the shadow callable's data without the inverse transform (112 B).
	static const bool shadow_call_compact = bool(GLOBAL_GET("rendering/pathtracing/shadow_call_compact"));
	if (shadow_call_compact) {
		inject_define(sources, "#define RT_SHADOW_CALL_COMPACT\n");
	}
	// rendering/pathtracing/inline_shadow_call_batch: custom candidates gathered during the query, one callable call per
	// hit group after it (raytracing_inc.glsl, RTShadowCallData).
	const int shadow_call_batch = _shadow_call_batch();
	if (shadow_call_batch > 0) {
		inject_define(sources, vformat("#define RT_SHADOW_CALL_BATCH\n#define RT_SHADOW_CALL_BATCH_MAX %du\n", shadow_call_batch));
	}
	// rendering/pathtracing/raygen_inline_shadows: the raygen's own shadow rays (media, light cache) inline as well.
	static const bool raygen_inline_shadows = bool(GLOBAL_GET("rendering/pathtracing/raygen_inline_shadows"));
	if (raygen_inline_shadows) {
		inject_define(sources, "#define RT_RAYGEN_INLINE_SHADOWS\n");
	}

	// The shadow callable, for inline shadow rays' custom hit group candidates (raytracing_shadow_inline_inc.glsl):
	// only variants that trace them inline have it; the others drop the stage.
	const bool has_callables = (p_rt_flags & RT_FLAG_RAY_QUERY_SHADOWS_ENABLED) && _shadow_callables_enabled() &&
			sources.size() > RD::SHADER_STAGE_CALLABLE && !sources[RD::SHADER_STAGE_CALLABLE].is_empty();
	if (has_callables) {
		inject_define(sources, "#define RT_INLINE_SHADOW_CALLABLES\n");
	} else if (sources.size() > RD::SHADER_STAGE_CALLABLE) {
		sources.write[RD::SHADER_STAGE_CALLABLE] = String();
	}

	// Procedural templates come from intersection stage; strip from base HG0 path.
	String intersection_source_template;
	if (sources.size() > RD::SHADER_STAGE_INTERSECTION) {
		intersection_source_template = sources[RD::SHADER_STAGE_INTERSECTION];
		sources.write[RD::SHADER_STAGE_INTERSECTION] = String();
	}

	String base_ch_src = sources[RD::SHADER_STAGE_CLOSEST_HIT];
	String base_ah_src = sources[RD::SHADER_STAGE_ANY_HIT];
	ERR_FAIL_COND_V(base_ch_src.is_empty(), false);
	ERR_FAIL_COND_V(base_ah_src.is_empty(), false);

	static const String custom_hg_define = "#define RT_CUSTOM_HIT_GROUP\n";
	int base_ch_ver = base_ch_src.find("#version");
	int base_ah_ver = base_ah_src.find("#version");
	ERR_FAIL_COND_V(base_ch_ver < 0 || base_ah_ver < 0, false);

	VariantCompileContext &ctx = r_ctx;
	ctx.ch_template = base_ch_src.insert(base_ch_src.find("\n", base_ch_ver) + 1, custom_hg_define);
	ctx.ch_base = base_ch_src;
	ctx.ah_template = base_ah_src.insert(base_ah_src.find("\n", base_ah_ver) + 1, custom_hg_define);
	ctx.has_callables = has_callables;
	if (has_callables) {
		const String &base_call_src = sources[RD::SHADER_STAGE_CALLABLE];
		const int base_call_ver = base_call_src.find("#version");
		ERR_FAIL_COND_V(base_call_ver < 0, false);
		ctx.call_template = base_call_src.insert(base_call_src.find("\n", base_call_ver) + 1, custom_hg_define);
	}
	if (!intersection_source_template.is_empty()) {
		int base_is_ver = intersection_source_template.find("#version");
		if (base_is_ver >= 0) {
			ctx.is_template = intersection_source_template.insert(intersection_source_template.find("\n", base_is_ver) + 1, custom_hg_define);
		}
	}

	r_sources = sources;
	return true;
}

// Any thread: GLSL to SPIR-V (through the disk cache) and the base binary.
bool SceneShaderRaytracing::_compile_variant_context(const Vector<String> &p_sources, VariantCompileContext &r_ctx) {
	VariantCompileContext &ctx = r_ctx;

	// Full base stages; CH/AH SPIR-V is HG0 default; RG+miss duplicated into each HG bytecode.
	Vector<RD::ShaderStageSPIRVData> base_stages = _compile_stages_cached(p_sources);
	ERR_FAIL_COND_V(base_stages.is_empty(), false);

	for (const RD::ShaderStageSPIRVData &sd : base_stages) {
		if (sd.shader_stage == RD::SHADER_STAGE_RAYGEN || sd.shader_stage == RD::SHADER_STAGE_MISS) {
			ctx.base_non_hit_stages.push_back(sd);
		} else if (sd.shader_stage == RD::SHADER_STAGE_ANY_HIT) {
			ctx.base_any_hit_stage = sd;
			ctx.base_any_hit_valid = true;
		}
	}

	{
		MutexLock lock(spirv_compile_mutex);
		ctx.base_binary = RD::get_singleton()->shader_compile_binary_from_spirv(base_stages, "RT_base");
	}
	ERR_FAIL_COND_V(ctx.base_binary.is_empty(), false);
	return true;
}

// ---------------------------------------------------------------------------
// Asynchronous first build of a pipeline variant.

// Progress for long runs (batch runners tell a long compile from a hang by these): one PT_PIPELINE line when a
// variant starts compiling or rebuilding and one when it lands, always printed. Format:
//   PT_PIPELINE compiling variant 0x<flags> <where>      where: worker | worker precompile | worker shaders | render_thread
//   PT_PIPELINE rebuilding variant 0x<flags> slots <n>
//   PT_PIPELINE built|rebuilt|failed variant 0x<flags> <ms> ms [shaders]
static void _pt_pipeline_log(const char *p_what, uint32_t p_rt_flags, const String &p_rest) {
	print_line(vformat("PT_PIPELINE %s variant 0x%x %s", p_what, p_rt_flags, p_rest));
	// The same start and landing points feed the warm-up progress (rendering_compile_counters.h).
	if (strcmp(p_what, "compiling") == 0 || strcmp(p_what, "rebuilding") == 0) {
		rendering_rt_compiles_in_flight.increment();
	} else if (rendering_rt_compiles_in_flight.get() > 0) {
		rendering_rt_compiles_in_flight.decrement(); // built, rebuilt, failed
		rendering_compiles_finished.increment();
	}
}

void SceneShaderRaytracing::_variant_build_worker_static(void *p_userdata) {
	VariantBuildTask *task = static_cast<VariantBuildTask *>(p_userdata);
	SceneShaderRaytracing::get_singleton()->_variant_build_worker(task);
}

void SceneShaderRaytracing::_variant_build_worker(VariantBuildTask *p_task) {
	if (p_task->need_ctx) {
		if (!_compile_variant_context(p_task->sources, p_task->ctx)) {
			return;
		}
		p_task->base_binary = p_task->ctx.base_binary;
	}
	p_task->shaders_usec = OS::get_singleton()->get_ticks_usec();
	if (p_task->ctx_only) {
		p_task->ok = true;
		return;
	}
	p_task->base_shader = _shader_from_bytecode_shared(p_task->base_binary);
	if (p_task->base_shader.is_null()) {
		return;
	}
	p_task->pipeline = _create_initial_pipeline(p_task->rt_flags, p_task->base_shader);
	p_task->end_usec = OS::get_singleton()->get_ticks_usec();
	p_task->ok = p_task->pipeline.is_valid();
}

void SceneShaderRaytracing::_start_variant_task(uint32_t p_rt_flags, bool p_ctx_only, uint32_t p_startup) {
	const uint32_t key = _compile_context_key(p_rt_flags);
	HashMap<uint32_t, VariantCompileContext>::ConstIterator cit = variant_compile_contexts.find(key);
	if (p_ctx_only && cit != variant_compile_contexts.end()) {
		return;
	}
	VariantBuildTask *task = memnew(VariantBuildTask);
	task->rt_flags = p_rt_flags;
	task->ctx_only = p_ctx_only;
	task->speculative = p_startup != 0;
	task->startup = p_startup;
	task->start_usec = OS::get_singleton()->get_ticks_usec();

	if (cit != variant_compile_contexts.end()) {
		task->base_binary = cit->value.base_binary;
	} else {
		task->need_ctx = true;
		if (!_prepare_variant_sources(p_rt_flags, task->ctx, task->sources)) {
			memdelete(task);
			failed_async_variants.insert(p_rt_flags);
			return;
		}
	}

	variant_tasks.push_back(task);
	_pt_pipeline_log("compiling", p_rt_flags, p_ctx_only ? "worker shaders" : (task->speculative ? "worker precompile" : "worker"));
	task->worker_id = WorkerThreadPool::get_singleton()->add_native_task(
			&SceneShaderRaytracing::_variant_build_worker_static, task, /*high_priority=*/!task->speculative,
			task->speculative ? "RT Variant Precompile" : "RT Variant Build");
}

void SceneShaderRaytracing::_poll_variant_tasks(bool p_wait) {
	for (uint32_t i = 0; i < variant_tasks.size();) {
		VariantBuildTask *task = variant_tasks[i];
		if (!p_wait && !WorkerThreadPool::get_singleton()->is_task_completed(task->worker_id)) {
			i++;
			continue;
		}
		WorkerThreadPool::get_singleton()->wait_for_task_completion(task->worker_id);
		variant_tasks.remove_at(i);
		if (task->ctx_only) {
			_pt_pipeline_log(task->ok ? "built" : "failed", task->rt_flags, vformat("%.1f ms shaders", (OS::get_singleton()->get_ticks_usec() - task->start_usec) / 1000.0));
		}

		const uint32_t key = _compile_context_key(task->rt_flags);
		if (task->ok && task->need_ctx && !p_wait && !variant_compile_contexts.has(key)) {
			variant_compile_contexts.insert(key, task->ctx);
		}

		bool used = false;
		if (task->ok && !task->ctx_only && !p_wait) {
			HashMap<uint32_t, PipelineBundle>::Iterator it = pipeline_bundles.find(task->rt_flags);
			if (it == pipeline_bundles.end() || !it->value.initial_pipeline_built) {
				PipelineBundle &bundle = pipeline_bundles[task->rt_flags];
				_shader_release(bundle.base_shader);
				bundle.base_shader = task->base_shader;
				_bundle_resize_for_slots(bundle);
				if (!bundle.per_hg_states.is_empty()) {
					bundle.per_hg_states[0] = HGState::Ready;
				}
				used = true;
				if (_finish_initial_bundle(task->rt_flags, bundle, task->pipeline)) {
					if (_has_filled_slots()) {
						bundle.dirty = true;
						bundle.startup = task->startup;
					}
					bundle.initial_pipeline_built = true;
					_mark_bundle_used(bundle);
					_pt_pipeline_log("built", task->rt_flags, vformat("%.1f ms", (task->end_usec - task->start_usec) / 1000.0));
					print_verbose(vformat("Path tracing: built pipeline variant 0x%x on a worker thread%s in %.1f ms (shaders %.1f ms, pipeline %.1f ms).",
							task->rt_flags, task->speculative ? " (precompiled)" : "", (task->end_usec - task->start_usec) / 1000.0, (task->shaders_usec - task->start_usec) / 1000.0, (task->end_usec - task->shaders_usec) / 1000.0));
				} else {
					// _finish_initial_bundle frees the pipeline on failure; the base shader stays with the bundle.
					_pt_pipeline_log("failed", task->rt_flags, vformat("%.1f ms", (OS::get_singleton()->get_ticks_usec() - task->start_usec) / 1000.0));
					failed_async_variants.insert(task->rt_flags);
				}
			}
		} else if (!task->ok && !task->ctx_only) {
			_pt_pipeline_log("failed", task->rt_flags, vformat("%.1f ms", (OS::get_singleton()->get_ticks_usec() - task->start_usec) / 1000.0));
			failed_async_variants.insert(task->rt_flags);
		}

		if (!used) {
			if (task->pipeline.is_valid()) {
				RD::get_singleton()->free_rid(task->pipeline);
			}
			_shader_release(task->base_shader);
		}
		memdelete(task);
	}
}

bool SceneShaderRaytracing::is_pipeline_bundle_ready(uint32_t p_rt_flags) const {
	HashMap<uint32_t, PipelineBundle>::ConstIterator it = pipeline_bundles.find(p_rt_flags);
	return it != pipeline_bundles.end() && it->value.initial_pipeline_built;
}

bool SceneShaderRaytracing::request_pipeline_bundle(uint32_t p_rt_flags) {
	_poll_variant_tasks(false);
	if (is_pipeline_bundle_ready(p_rt_flags)) {
		_mark_bundle_used(pipeline_bundles[p_rt_flags]);
		return true;
	}
	if (!async_compilation_enabled || failed_async_variants.has(p_rt_flags) || _before_first_cpu_trace()) {
		// Synchronous path, which also reports the errors. Also for the first frames on a CPU device: drawn raster
		// meanwhile, they would compile every material's raster pipelines too, for minutes and never to be seen again.
		return ensure_pipeline_bundle(p_rt_flags).initial_pipeline_built;
	}
	for (VariantBuildTask *task : variant_tasks) {
		if (task->rt_flags == p_rt_flags && !task->ctx_only) {
			task->speculative = false; // A precompile a view now waits for.
			return false;
		}
	}
	_start_variant_task(p_rt_flags, false);
	return false;
}

void SceneShaderRaytracing::_bundle_resize_for_slots(PipelineBundle &r_bundle) {
	uint32_t n = (uint32_t)hit_group_slots.size();
	uint32_t old = (uint32_t)r_bundle.per_hg_states.size();
	if (old == n) {
		return;
	}
	r_bundle.per_hg_states.resize(n);
	r_bundle.per_hg_shaders.resize(n);
	for (uint32_t i = old; i < n; i++) {
		r_bundle.per_hg_states[i] = HGState::Empty;
		r_bundle.per_hg_shaders[i] = RID();
	}
	if (n > 0 && r_bundle.base_shader.is_valid()) {
		r_bundle.per_hg_states[0] = HGState::Ready;
	}
}

const SceneShaderRaytracing::PipelineBundle &SceneShaderRaytracing::ensure_pipeline_bundle(uint32_t p_rt_flags) {
	static PipelineBundle EMPTY_BUNDLE;

	HashMap<uint32_t, PipelineBundle>::Iterator it = pipeline_bundles.find(p_rt_flags);
	if (it != pipeline_bundles.end() && it->value.initial_pipeline_built) {
		_mark_bundle_used(it->value);
		return it->value;
	}

	const uint64_t sync_t0 = OS::get_singleton()->get_ticks_usec();
	_pt_pipeline_log("compiling", p_rt_flags, "render_thread");
	if (!_ensure_variant_compile_context(p_rt_flags)) {
		_pt_pipeline_log("failed", p_rt_flags, vformat("%.1f ms", (OS::get_singleton()->get_ticks_usec() - sync_t0) / 1000.0));
		WARN_PRINT(vformat("RT: Failed to build base compile context for variant 0x%x.", p_rt_flags));
		return EMPTY_BUNDLE;
	}

	PipelineBundle &bundle = pipeline_bundles[p_rt_flags];
	_bundle_resize_for_slots(bundle);

	// Sync bootstrap: HG0-only pipeline + SBT on render thread; dirty if extra slots exist.
	if (!_build_initial_bundle(p_rt_flags, bundle)) {
		_pt_pipeline_log("failed", p_rt_flags, vformat("%.1f ms", (OS::get_singleton()->get_ticks_usec() - sync_t0) / 1000.0));
		return EMPTY_BUNDLE;
	}
	if (_has_filled_slots()) {
		bundle.dirty = true;
	}
	bundle.initial_pipeline_built = true;
	_mark_bundle_used(bundle);
	_pt_pipeline_log("built", p_rt_flags, vformat("%.1f ms", (OS::get_singleton()->get_ticks_usec() - sync_t0) / 1000.0));
	print_verbose(vformat("Path tracing: built pipeline variant 0x%x on the render thread.", p_rt_flags));
	return bundle;
}

void SceneShaderRaytracing::_mark_bundle_used(PipelineBundle &r_bundle) {
	r_bundle.last_used_tick = bundle_tick;
	r_bundle.last_used_usec = OS::get_singleton()->get_ticks_usec();
	r_bundle.last_used_frame = RSG::rasterizer->get_frame_number();
}

void SceneShaderRaytracing::_evict_unused_bundles() {
	// Unused for a few traced frames and some seconds, so toggling between two variants in the
	// editor does not recompile, while a variant left behind stops holding memory.
	static constexpr uint64_t EVICT_AFTER_TICKS = 8;
	static constexpr uint64_t EVICT_AFTER_USEC = 20000000;
	const uint64_t now = OS::get_singleton()->get_ticks_usec();
	uint32_t building = UINT32_MAX;
	{
		MutexLock lock(compile_lane.mutex);
		if (compile_lane.to_be_built) {
			building = compile_lane.to_be_built->rt_flags;
		}
	}
	LocalVector<uint32_t> evict;
	for (const KeyValue<uint32_t, PipelineBundle> &kv : pipeline_bundles) {
		const PipelineBundle &b = kv.value;
		if (kv.key != building && b.startup == 0 && b.last_used_tick + EVICT_AFTER_TICKS < bundle_tick && now - b.last_used_usec > EVICT_AFTER_USEC) {
			evict.push_back(kv.key);
		}
	}
	for (uint32_t flags : evict) {
		PipelineBundle &b = pipeline_bundles[flags];
		if (b.hit_sbt.is_valid()) {
			RD::get_singleton()->free_rid(b.hit_sbt);
		}
		if (b.pipeline.is_valid()) {
			RD::get_singleton()->free_rid(b.pipeline);
		}
		for (const RID &rid : b.per_hg_shaders) {
			_shader_release(rid);
		}
		_shader_release(b.base_shader);
		print_verbose(vformat("Path tracing: freed pipeline variant 0x%x, unused for %d traced frames.", flags, int(bundle_tick - b.last_used_tick)));
		pipeline_bundles.erase(flags);
		ready_version++;
	}
}

// Minimal HG0 + empty sentinel pipeline/SBT for first use of a variant.

bool SceneShaderRaytracing::_build_initial_bundle(uint32_t p_rt_flags, PipelineBundle &r_bundle) {
	if (!r_bundle.base_shader.is_valid()) {
		return false;
	}
	RID new_pipeline = _create_initial_pipeline(p_rt_flags, r_bundle.base_shader);
	if (new_pipeline.is_null()) {
		return false;
	}
	return _finish_initial_bundle(p_rt_flags, r_bundle, new_pipeline);
}

// Any thread (RD synchronizes pipeline creation internally).
RID SceneShaderRaytracing::_create_initial_pipeline(uint32_t p_rt_flags, RID p_base_shader) {
	Vector<RD::PipelineSpecializationConstant> spec_constants;
	{
		RD::PipelineSpecializationConstant sc;
		sc.constant_id = 0;
		sc.type = RD::PIPELINE_SPECIALIZATION_CONSTANT_TYPE_INT;
		sc.int_value = (int)p_rt_flags;
		spec_constants.push_back(sc);
	}

	RD::PipelineShader base_ps = { p_base_shader, spec_constants };
	const RD::PipelineShader base_hit_ps = { p_base_shader, _hit_stage_spec_constants(p_rt_flags) };
	RD::HitGroup hg0_default;
	hg0_default.closest_hit_shader = base_hit_ps;
	hg0_default.any_hit_shader = base_hit_ps;
	RD::HitGroup empty_hg;
	if (_variant_calls(p_rt_flags)) {
		// The base shader has the shadow callable (_prepare_variant_sources()): every hit record gets a callable record.
		hg0_default.callable_shader = base_hit_ps;
		empty_hg.callable_shader = base_hit_ps;
	}

	// HG[0]=default, HG[1]=empty until rebuild maps custom slots.
	LocalVector<RD::HitGroup> hit_groups;
	hit_groups.push_back(hg0_default);
	hit_groups.push_back(empty_hg);

	RID new_pipeline = RD::get_singleton()->raytracing_pipeline_create(
			{ &base_ps, 1 }, { &base_ps, 1 },
			{ hit_groups.ptr(), (uint64_t)hit_groups.size() },
			_recursion_depth(p_rt_flags));
	if (new_pipeline.is_null()) {
		WARN_PRINT(vformat("RT: initial raytracing_pipeline_create failed for variant 0x%x.", p_rt_flags));
		return RID();
	}
	RD::get_singleton()->set_resource_name(new_pipeline, String("RT Pipeline initial [flags=") + itos(p_rt_flags) + "]");
	return new_pipeline;
}

// The hit groups of the records of p_count slots from the p_first-th on, in the table's order (RT_SBT_DEFAULT_RUN). A slot
// the pipeline does not have yet maps to its sentinel, hit group live_hg_count.
void SceneShaderRaytracing::_fill_sbt_records(const PipelineBundle &p_bundle, uint32_t p_first, uint32_t p_count, LocalVector<uint32_t> &r_hit_groups) const {
	r_hit_groups.resize(p_count * rt_sbt_ray_types);
	for (uint32_t i = 0; i < p_count; i++) {
		if (p_first + i == RT_SBT_LIGHT_SLOT) {
			for (uint32_t t = 0; t < rt_sbt_ray_types; t++) {
				r_hit_groups[i * rt_sbt_ray_types + t] = t < p_bundle.light_hit_groups.size() ? p_bundle.light_hit_groups[t] : p_bundle.live_hg_count;
			}
			continue;
		}
		uint32_t slot = rt_sbt_slot((p_first + i) * rt_sbt_ray_types);
		if (slot >= RT_SBT_SLOTS) {
			const uint32_t run_slot = slot - RT_SBT_SLOTS;
			slot = run_slot < sbt_run_slots.size() ? sbt_run_slots[run_slot] : UINT32_MAX;
		}
		for (uint32_t t = 0; t < rt_sbt_ray_types; t++) {
			r_hit_groups[i * rt_sbt_ray_types + t] = slot < p_bundle.live_hg_count ? p_bundle.slot_hit_groups[slot * rt_sbt_ray_types + t] : p_bundle.live_hg_count;
		}
	}
}

uint32_t SceneShaderRaytracing::get_sbt_run(Span<uint32_t> p_slots) {
	ERR_FAIL_COND_V(p_slots.is_empty(), UINT32_MAX);
	uint32_t count = p_slots.size();
	if (count == 1) {
		return p_slots[0];
	}
	bool same = true;
	for (uint32_t slot : p_slots) {
		same = same && slot == p_slots[0];
	}
	if (same) {
		if (p_slots[0] == 0 && count <= RT_SBT_DEFAULT_RUN) {
			return 0;
		}
		count = Math::next_power_of_2(count); // One run serves shorter lists of the slot too.
	}
	const auto slot_at = [&](uint32_t p_index) { return same ? p_slots[0] : p_slots[p_index]; };
	uint32_t hash = hash_murmur3_one_32(count);
	uint32_t check = hash_djb2_one_32(count);
	for (uint32_t i = 0; i < count; i++) {
		hash = hash_murmur3_one_32(slot_at(i), hash);
		check = hash_djb2_one_32(slot_at(i), check);
	}
	const uint64_t key = (uint64_t(hash) << 32) | check;
	if (const SBTRun *found = sbt_runs.getptr(key)) {
		bool equal = found->count == count;
		for (uint32_t i = 0; equal && i < count; i++) {
			equal = sbt_run_slots[found->begin + i] == slot_at(i);
		}
		return equal ? RT_SBT_SLOTS + found->begin : UINT32_MAX;
	}
	if (sbt_run_slots.size() + count > RT_SBT_RUN_SLOTS) {
		WARN_PRINT_ONCE(vformat("Path tracing: the hit table has no room for more mixes of materials in one object (%d lists). New ones are traced as an object a part, which is slower.", sbt_runs.size()));
		return UINT32_MAX;
	}
	SBTRun run;
	run.begin = sbt_run_slots.size();
	run.count = count;
	for (uint32_t i = 0; i < count; i++) {
		sbt_run_slots.push_back(slot_at(i));
	}
	sbt_runs.insert(key, run);
	const uint32_t record = rt_sbt_record(RT_SBT_SLOTS + run.begin);
	LocalVector<uint32_t> hit_groups_of_run;
	for (KeyValue<uint32_t, PipelineBundle> &kv : pipeline_bundles) {
		if (kv.value.hit_sbt.is_valid()) {
			_fill_sbt_records(kv.value, record / rt_sbt_ray_types, count, hit_groups_of_run);
			RD::get_singleton()->hit_sbt_range_update(kv.value.hit_sbt, kv.value.hit_sbt_range, record, hit_groups_of_run);
		}
	}
	return RT_SBT_SLOTS + run.begin;
}

uint32_t SceneShaderRaytracing::get_sbt_run(uint32_t p_slot, uint32_t p_count) {
	if (p_count == 1 || (p_slot == 0 && p_count <= RT_SBT_DEFAULT_RUN)) {
		return p_slot;
	}
	LocalVector<uint32_t> slots;
	slots.resize(p_count);
	for (uint32_t &slot : slots) {
		slot = p_slot;
	}
	return get_sbt_run(slots);
}

// Render thread: the hit SBT for a pipeline from _create_initial_pipeline().
bool SceneShaderRaytracing::_finish_initial_bundle(uint32_t p_rt_flags, PipelineBundle &r_bundle, RID p_pipeline) {
	RID new_pipeline = p_pipeline;

	const uint32_t sbt_size = rt_sbt_records();

	RID new_sbt = RD::get_singleton()->hit_sbt_create(new_pipeline, sbt_size);
	if (new_sbt.is_null()) {
		RD::get_singleton()->free_rid(new_pipeline);
		return false;
	}
	RD::get_singleton()->set_resource_name(new_sbt, String("RT Hit SBT initial [flags=") + itos(p_rt_flags) + "]");

	RD::HitShaderBindingTableRange sbt_range = RD::get_singleton()->hit_sbt_range_alloc(new_sbt, sbt_size);
	if (!sbt_range) {
		RD::get_singleton()->free_rid(new_sbt);
		RD::get_singleton()->free_rid(new_pipeline);
		return false;
	}

	// Slot i maps to HG min(i,1) until full rebuild (custom TLAS-skipped meanwhile), for every ray type.
	r_bundle.slot_hit_groups.resize(rt_sbt_ray_types);
	for (uint32_t &hit_group : r_bundle.slot_hit_groups) {
		hit_group = 0;
	}
	r_bundle.live_hg_count = 1;
	LocalVector<uint32_t> indices;
	_fill_sbt_records(r_bundle, 0, sbt_size / rt_sbt_ray_types, indices);
	RD::get_singleton()->hit_sbt_range_update(new_sbt, sbt_range, 0, indices);

	r_bundle.pipeline = new_pipeline;
	r_bundle.built_tick = bundle_tick;
	r_bundle.hit_sbt = new_sbt;
	r_bundle.hit_sbt_range = sbt_range;
	r_bundle.live_ready_mask.clear();
	r_bundle.live_ready_mask.push_back(true);
	ready_version++;
	return true;
}

// Whether a material's fragment code writes a lobe the shared lighting step has no words for (raytracing_hit_surface_inc.glsl):
// a medium, light let straight through or hair. The rarer writes (subsurface, anisotropy) are met at the hit instead.
static bool _writes_rare_lobe(const String &p_fragment_code) {
	static const char *outputs[] = { "ior", "transmission", "hair" };
	for (const char *output : outputs) {
		const int length = String(output).length();
		for (int from = p_fragment_code.find(output); from >= 0; from = p_fragment_code.find(output, from + length)) {
			const bool begins = from == 0 || !is_ascii_identifier_char(p_fragment_code[from - 1]);
			int end = from + length;
			if (!begins || (end < p_fragment_code.length() && is_ascii_identifier_char(p_fragment_code[end]))) {
				continue;
			}
			while (end < p_fragment_code.length() && p_fragment_code[end] == ' ') {
				end++;
			}
			if (end + 1 < p_fragment_code.length() && p_fragment_code[end] == '=' && p_fragment_code[end + 1] != '=') {
				return true;
			}
		}
	}
	return false;
}

SceneShaderRaytracing::PipelineBuildTask *SceneShaderRaytracing::_make_pipeline_build_task(uint32_t p_rt_flags, PipelineBundle &p_bundle) {
	if (!_ensure_variant_compile_context(p_rt_flags)) {
		return nullptr;
	}
	HashMap<uint32_t, VariantCompileContext>::ConstIterator cit = variant_compile_contexts.find(_compile_context_key(p_rt_flags));
	if (cit == variant_compile_contexts.end()) {
		return nullptr;
	}
	const VariantCompileContext &ctx = cit->value;

	PipelineBuildTask *task = memnew(PipelineBuildTask);
	task->rt_flags = p_rt_flags;
	task->base_shader = p_bundle.base_shader;
	task->base_non_hit_stages = ctx.base_non_hit_stages;
	task->base_any_hit_stage = ctx.base_any_hit_stage;
	task->base_any_hit_valid = ctx.base_any_hit_valid;
	task->bounce_hit_groups = GLOBAL_GET("rendering/pathtracing/bounce_hit_groups");
	task->cheap_camera_hits = GLOBAL_GET("rendering/pathtracing/cheap_camera_hits");
	task->diffuse_hit_groups = GLOBAL_GET("rendering/pathtracing/diffuse_hit_groups");
	task->shared_hit_lighting = rt_shared_hit_lighting() && ((p_rt_flags & RT_FLAG_SER_ENABLED) || _emulate_execute_again());
	task->has_callables = ctx.has_callables && _variant_calls(p_rt_flags); // The context serves variants with and without.
	{
		RD::PipelineSpecializationConstant sc;
		sc.constant_id = 0;
		sc.type = RD::PIPELINE_SPECIALIZATION_CONSTANT_TYPE_INT;
		sc.int_value = (int)p_rt_flags;
		task->spec_constants.push_back(sc);
	}

	uint32_t slot_count = (uint32_t)hit_group_slots.size();
	task->slots.resize(slot_count);

	task->slots[0].existing_per_hg_shader = RID();
	task->slots[0].needs_compile = false;

	for (uint32_t i = 1; i < slot_count; i++) {
		const HitGroupSlot &slot = hit_group_slots[i];
		PipelineBuildTask::SlotInput &si = task->slots[i];

		si.uses_alpha_clip = slot.entry.uses_alpha_clip;
		si.albedo_opacity = slot.entry.albedo_opacity && GLOBAL_GET("rendering/pathtracing/albedo_opacity_any_hit");
		si.discard_solid = slot.entry.render_mode_defines.contains(RT_DISCARDS_IGNORED_DEFINE);
		si.reads_cheap_hit = slot.entry.render_mode_defines.contains(RT_CHEAP_HIT_USED_DEFINE);
		si.reads_ray_is_diffuse = slot.entry.render_mode_defines.contains(RT_DIFFUSE_HIT_USED_DEFINE);
		si.is_procedural = slot.entry.is_procedural;
		si.shades_whole = slot.entry.is_procedural || _writes_rare_lobe(slot.entry.fragment_code);
		si.has_custom_any_hit = slot.entry.uses_alpha_clip ||
				(slot.entry.needs_full_any_hit && !slot.entry.is_procedural && !slot.entry.fragment_code.is_empty());

		if (slot.state != HGState::Ready) {
			si.needs_compile = false;
			si.existing_per_hg_shader = RID();
			continue;
		}

		if (i < p_bundle.per_hg_shaders.size() && p_bundle.per_hg_shaders[i].is_valid() &&
				i < p_bundle.per_hg_states.size() && p_bundle.per_hg_states[i] == HGState::Ready) {
			si.existing_per_hg_shader = p_bundle.per_hg_shaders[i];
			si.needs_compile = false;
			continue;
		}
		if (i < p_bundle.per_hg_states.size() && p_bundle.per_hg_states[i] == HGState::Failed) {
			si.needs_compile = false;
			continue;
		}

		const CustomShaderEntry &entry = slot.entry;
		si.needs_compile = true;

		String tex_defines;
		for (int ti = 0; ti < entry.texture_uniforms.size(); ti++) {
			const TextureUniformInfo &tui = entry.texture_uniforms[ti];
			tex_defines += "#define m_" + tui.name + " bindless_textures[nonuniformEXT(material.m_" + tui.name + ")]\n";
		}
		String uniform_members = entry.uniform_members.is_empty() ? String("float _rt_pad;") : entry.uniform_members;
		if (entry.uses_scene_depth) {
			tex_defines += "#define RT_USES_SCENE_DEPTH\n";
		}
		if (entry.uses_instance_custom) {
			tex_defines += "#define RT_USES_INSTANCE_CUSTOM\n";
		}
		if (entry.uses_custom_attribs) {
			tex_defines += "#define RT_USES_CUSTOM_ATTRIBS\n";
		}
		tex_defines += entry.render_mode_defines;
		if (entry.albedo_opacity && GLOBAL_GET("rendering/pathtracing/albedo_opacity_any_hit")) {
			tex_defines += "#define RT_ALBEDO_OPACITY\n";
		}
		// Read by the includes, so they go right after the stage's #version. A material with rest variants (render_mode
		// rt_vertex_rest_variants) reads a rested copy's hit; every other hit group leaves that code out.
		// So does a shader's writing HAIR (RT_HIT_HAIR, raytracing_closest_hit_common_inc.glsl).
		String stage_defines = entry.rest_variants ? String("#define RT_REST_VARIANTS\n") : String();
		if (entry.render_mode_defines.contains(RT_HAIR_USED_DEFINE)) {
			stage_defines += String(RT_HAIR_USED_DEFINE) + "\n";
		}
		const auto insert_defines = [](const String &p_source, const String &p_defines) {
			return p_defines.is_empty() ? p_source : p_source.insert(p_source.find("\n", p_source.find("#version")) + 1, p_defines);
		};

		String vertex_function;
		String vertex_call;
		if (!entry.vertex_code.is_empty()) {
			vertex_function = "void rt_run_vertex_shader() {\n" + entry.vertex_code + "\n}\n";
			vertex_call = "rt_run_vertex_shader();";
		}

		// Procedural with no fragment stage: default material shading.
		String fragment_code = entry.fragment_code;
		if (fragment_code.is_empty() && entry.is_procedural) {
			fragment_code =
					"vec2 mat_uv = uv_interp * rt_mat.uv1_scale.xy + rt_mat.uv1_offset.xy;\n"
					"vec4 albedo_tex = sample_material_texture(rt_mat.albedo_texture, mat_uv, rt_mat.flags);\n"
					"albedo = albedo_tex.rgb * rt_mat.albedo_color.rgb;\n"
					"alpha = albedo_tex.a * rt_mat.albedo_color.a;\n"
					"vec2 roughness_metallic = material_roughness_metallic_from_texels(rt_mat,\n"
					"        sample_material_texture(rt_mat.roughness_texture, mat_uv, rt_mat.flags),\n"
					"        sample_material_texture(rt_mat.metallic_texture, mat_uv, rt_mat.flags));\n"
					"roughness = roughness_metallic.x;\n"
					"metallic = roughness_metallic.y;\n"
					"if ((rt_mat.flags & 1u) != 0u) {\n"
					"    normal_map = sample_material_texture(rt_mat.normal_texture, mat_uv, rt_mat.flags).rgb;\n"
					"    normal_map_depth = rt_mat.normal_map_depth;\n"
					"}\n"
					"if ((rt_mat.flags & 2u) != 0u) {\n"
					"    emission = sample_material_texture(rt_mat.emission_texture, mat_uv, rt_mat.flags).rgb\n"
					"             * rt_mat.emission_color * rt_mat.emission_strength;\n"
					"}\n";
		}

		// `alpha`/`return` here are ShaderCompiler::IdentifierActions::discard_replacement
		// (see below): glslang only permits `discard` in EShLangFragment, so it's a hard
		// parse error in every RT stage. rt_run_fragment_shader() is a real function (see
		// raytracing_custom_globals_inc.glsl), so `return` only exits the material shading;
		// the any-hit shader already turns the resulting zero alpha into ignoreIntersectionEXT.
		String fragment_function = "void rt_run_fragment_shader() {\n" + fragment_code + "\n}\n";

		{
			String s = ctx.ch_template;
			s = s.replace("/* RT_CUSTOM_FRAGMENT_GLOBALS */", entry.fragment_globals);
			s = s.replace("/* RT_CUSTOM_FRAGMENT_FUNCTION */", fragment_function);
			s = s.replace("/* RT_CUSTOM_UNIFORM_MEMBERS */", uniform_members);
			s = s.replace("/* RT_CUSTOM_TEXTURE_DEFINES */", tex_defines);
			s = s.replace("/* RT_CUSTOM_VERTEX_FUNCTION */", vertex_function);
			s = s.replace("/* RT_CUSTOM_VERTEX_CALL */", vertex_call);
			// The hit group's slot, which its hits record for their shade kernel (rendering/pathtracing/path_core 2). Only
			// there: materials get their slots in the order they are met, so a shader that holds its slot is another one in
			// the next launch, and the pipeline cache has nothing for it.
			s = insert_defines(s, (_records_hits(p_rt_flags) ? vformat("#define RT_WF_SLOT %du\n", i) : String()) + stage_defines);
			si.ch_src = s;
		}
		// Per-HG any-hit: alpha-clip materials need it for scissor, blend
		// transparents need it for exact peel/accumulation evaluation.
		if (si.has_custom_any_hit) {
			String s = ctx.ah_template;
			s = s.replace("/* RT_CUSTOM_FRAGMENT_GLOBALS */", entry.fragment_globals);
			s = s.replace("/* RT_CUSTOM_FRAGMENT_FUNCTION */", fragment_function);
			s = s.replace("/* RT_CUSTOM_UNIFORM_MEMBERS */", uniform_members);
			s = s.replace("/* RT_CUSTOM_TEXTURE_DEFINES */", tex_defines);
			s = s.replace("/* RT_CUSTOM_VERTEX_FUNCTION */", vertex_function);
			s = s.replace("/* RT_CUSTOM_VERTEX_CALL */", vertex_call);
			si.ah_src = insert_defines(s, stage_defines);
			if (ctx.has_callables && !entry.is_procedural) {
				// Its any-hit's code again, for inline shadow rays (scene_raytracing_raygen.glsl #[callable]).
				String c = ctx.call_template;
				c = c.replace("/* RT_CUSTOM_FRAGMENT_GLOBALS */", entry.fragment_globals);
				c = c.replace("/* RT_CUSTOM_FRAGMENT_FUNCTION */", fragment_function);
				c = c.replace("/* RT_CUSTOM_UNIFORM_MEMBERS */", uniform_members);
				c = c.replace("/* RT_CUSTOM_TEXTURE_DEFINES */", tex_defines);
				c = c.replace("/* RT_CUSTOM_VERTEX_FUNCTION */", vertex_function);
				c = c.replace("/* RT_CUSTOM_VERTEX_CALL */", vertex_call);
				si.call_src = insert_defines(c, stage_defines);
			}
		}
		if (entry.is_procedural && !ctx.is_template.is_empty()) {
			String s = ctx.is_template;
			s = s.replace("/* RT_CUSTOM_INTERSECTION_GLOBALS */", entry.intersection_globals);
			s = s.replace("/* RT_CUSTOM_INTERSECTION_CODE */", entry.intersection_code);
			s = s.replace("/* RT_CUSTOM_UNIFORM_MEMBERS */", uniform_members);
			s = s.replace("/* RT_CUSTOM_TEXTURE_DEFINES */", tex_defines);
			si.is_src = s;
		}
	}

	return task;
}

// BERLENGA_SHADER_CHECK (tools/precheck.sh): the path tracer builds its pipelines lazily, per variant the scene
// traces, so most of its GLSL is only compiled where a scene happens to need it. This adds the base stages of every
// combination of the rt_flags bits that change the GLSL (found by asking _compile_context_key(), so a new bit is
// covered without touching this: the raygen variants, debug view, timing, decals, the GI tier's gather, ...), the
// same with the defines only some devices get (RT_LSS: linear swept spheres, RT_CLUSTERS with hit streaming: on the
// 4090 but not on lavapipe), and
// every live hit group (material) against the plain and the all-on contexts, assembled by
// _make_pipeline_build_task() exactly as a real build assembles them.
namespace {
// A slot's own shadow callable, where the build task has one (inline shadow callables).
template <typename T>
auto rt_check_call_src(const T &p_slot, int) -> decltype(p_slot.call_src, String()) {
	return p_slot.call_src;
}
template <typename T>
String rt_check_call_src(const T &, long) {
	return String();
}
// The callable stage's index, on trees that have one (looked up by name, so this compiles without it).
int rt_check_callable_stage() {
	for (int i = 0; i < RD::SHADER_STAGE_MAX; i++) {
		if (strcmp(RD::SHADER_STAGE_NAMES[i], "Callable") == 0) {
			return i;
		}
	}
	return -1;
}
} // namespace

void SceneShaderRaytracing::_add_check_jobs(LocalVector<ShaderRD::CheckJob> &r_jobs) {
	SceneShaderRaytracing *self = singleton;
	if (self == nullptr || !self->raygen_shader_version.is_valid()) {
		return;
	}
	auto inject = [](String &r_source, const String &p_defines) {
		if (p_defines.is_empty() || r_source.is_empty() || r_source.contains(p_defines)) {
			return;
		}
		const int ver = r_source.find("#version");
		const int nl = ver >= 0 ? r_source.find("\n", ver) : -1;
		if (nl >= 0) {
			r_source = r_source.insert(nl + 1, p_defines);
		}
	};

	LocalVector<uint32_t> code_bits;
	uint32_t all = 0;
	for (uint32_t b = 0; b < 32; b++) {
		if (self->_compile_context_key(1u << b) != self->_compile_context_key(0)) {
			code_bits.push_back(1u << b);
			all |= 1u << b;
		}
	}
	struct Context {
		uint32_t flags;
		String defines;
		bool hit_groups;
	};
	LocalVector<Context> contexts;
	if (code_bits.size() <= 7) {
		for (uint32_t combo = 0; combo < (1u << code_bits.size()); combo++) {
			uint32_t flags = 0;
			for (uint32_t i = 0; i < code_bits.size(); i++) {
				if (combo & (1u << i)) {
					flags |= code_bits[i];
				}
			}
			contexts.push_back({ flags, String(), flags == 0 || flags == all });
		}
	} else {
		// Too many for every combination: none, each alone, all.
		contexts.push_back({ 0, String(), true });
		for (uint32_t bit : code_bits) {
			contexts.push_back({ bit, String(), false });
		}
		contexts.push_back({ all, String(), true });
	}
	// Hits recorded for shade kernels, and the kernels (rendering/pathtracing/path_core 2).
	contexts.push_back({ path_wavefront_flags(0), String(), true });
	contexts.push_back({ path_wavefront_flags(all), "#define RT_LSS\n#define RT_CLUSTERS\n#define RT_GEOMETRY_HIT_STREAMING\n#define RT_STREAMED_CLUSTERS\n", true });
	contexts.push_back({ 0, "#define RT_LSS\n", false });
	contexts.push_back({ all, "#define RT_LSS\n", true });
	// Cluster BLASes and hit-based geometry streaming (RTClusters::shader_defines()): devices with
	// VK_NV_cluster_acceleration_structure only.
	contexts.push_back({ 0, "#define RT_CLUSTERS\n#define RT_GEOMETRY_HIT_STREAMING\n#define RT_STREAMED_CLUSTERS\n", false });
	contexts.push_back({ all, "#define RT_CLUSTERS\n#define RT_GEOMETRY_HIT_STREAMING\n#define RT_STREAMED_CLUSTERS\n", true });

	for (const Context &c : contexts) {
		const String context = vformat("PT context 0x%x%s", c.flags, c.defines.is_empty() ? String() : " +" + c.defines.strip_edges().replace("#define ", ""));
		VariantCompileContext ctx;
		Vector<String> sources;
		ShaderRD::CheckJob base;
		base.label = context + " base stages";
		if (!self->_prepare_variant_sources(c.flags, ctx, sources)) {
			// Reported as a failed compile, so the check counts it.
			base.sources.resize(RD::SHADER_STAGE_MAX);
			base.sources.write[RD::SHADER_STAGE_RAYGEN] = "#version 460\n#error the variant's sources could not be built (_prepare_variant_sources)\nvoid main() {}\n";
			base.container = false;
			r_jobs.push_back(base);
			continue;
		}
		for (int s = 0; s < sources.size(); s++) {
			inject(sources.write[s], c.defines);
		}
		base.sources = sources;
		r_jobs.push_back(base);
		// rendering/pathtracing/path_core 2: a hit group's closest hit compiled as its shade kernel (RT_STAGE_SHADE).
		auto add_shade_job = [&](const String &p_label, const String &p_ch_src) {
			ShaderRD::CheckJob shade;
			shade.label = p_label;
			shade.sources.resize(RD::SHADER_STAGE_MAX);
			String src = p_ch_src;
			inject(src, "#define RT_STAGE_SHADE 1\n");
			inject(src, c.defines);
			shade.sources.write[RD::SHADER_STAGE_COMPUTE] = src;
			r_jobs.push_back(shade);
		};
		if (_records_hits(c.flags)) {
			add_shade_job(context + " shade kernel", ctx.ch_base);
		}
		if (!c.hit_groups || self->hit_group_slots.size() <= 1) {
			continue;
		}
		PipelineBundle scratch;
		PipelineBuildTask *task = self->_make_pipeline_build_task(c.flags, scratch);
		if (task == nullptr) {
			continue; // The base stages failed: reported above.
		}
		for (uint32_t i = 1; i < task->slots.size(); i++) {
			const PipelineBuildTask::SlotInput &si = task->slots[i];
			if (!si.needs_compile) {
				continue;
			}
			ShaderRD::CheckJob hg;
			hg.label = vformat("%s hit group %d%s%s", context, i, si.is_procedural ? " (procedural)" : "", si.has_custom_any_hit ? " (own any-hit)" : "");
			hg.sources.resize(RD::SHADER_STAGE_MAX);
			hg.sources.write[RD::SHADER_STAGE_RAYGEN] = sources[RD::SHADER_STAGE_RAYGEN];
			hg.sources.write[RD::SHADER_STAGE_MISS] = sources[RD::SHADER_STAGE_MISS];
			hg.sources.write[RD::SHADER_STAGE_CLOSEST_HIT] = si.ch_src;
			hg.sources.write[RD::SHADER_STAGE_ANY_HIT] = si.has_custom_any_hit ? si.ah_src : sources[RD::SHADER_STAGE_ANY_HIT];
			const int callable = rt_check_callable_stage();
			if (callable >= 0 && callable < sources.size()) {
				const String call_src = rt_check_call_src(si, 0);
				hg.sources.write[callable] = call_src.is_empty() ? sources[callable] : call_src;
			}
			hg.sources.write[RD::SHADER_STAGE_INTERSECTION] = si.is_src;
			for (int s = 0; s < hg.sources.size(); s++) {
				inject(hg.sources.write[s], c.defines);
			}
			r_jobs.push_back(hg);
			if (_records_hits(c.flags)) {
				add_shade_job(vformat("%s hit group %d shade kernel", context, i), si.ch_src);
			}
		}
		memdelete(task);
	}
}

namespace {

// Runs p_fn(0..p_count-1) on the calling thread and up to p_threads - 1 threads of its own, each taking the next
// index. Plain threads rather than the worker pool: the caller is itself a pool task, and a pool task that blocks
// on more pool tasks can starve the pool; here the caller works through the indices too, so it always finishes.
template <typename F>
void rt_parallel_for(uint32_t p_count, uint32_t p_threads, F &p_fn) {
	const uint32_t helpers = MIN(p_threads, p_count) > 1 ? MIN(p_threads, p_count) - 1 : 0;
	if (helpers == 0) {
		for (uint32_t i = 0; i < p_count; i++) {
			p_fn(i);
		}
		return;
	}
	struct Shared {
		SafeNumeric<uint32_t> next;
		uint32_t count = 0;
		F *fn = nullptr;
		static void run(void *p_userdata) {
			Shared *shared = static_cast<Shared *>(p_userdata);
			for (uint32_t i = shared->next.postincrement(); i < shared->count; i = shared->next.postincrement()) {
				(*shared->fn)(i);
			}
		}
	} shared;
	shared.count = p_count;
	shared.fn = &p_fn;
	Thread *threads = memnew_arr(Thread, helpers);
	// Low priority: the game's own threads come first, so a build in the background cannot slow a frame.
	Thread::Settings low_priority;
	low_priority.priority = Thread::PRIORITY_LOW;
	for (uint32_t t = 0; t < helpers; t++) {
		threads[t].start(&Shared::run, &shared, low_priority);
	}
	Shared::run(&shared);
	for (uint32_t t = 0; t < helpers; t++) {
		threads[t].wait_to_finish();
	}
	memdelete_arr(threads);
}

// Half the hardware threads, at most 8: Unreal's precompile pool takes three quarters
// (r.pso.PrecompileThreadPoolPercentOfHardwareThreads) while a loading screen is up, but these builds also run during
// play, beside the game's own threads.
uint32_t rt_parallel_build_threads() {
	return (uint32_t)CLAMP(OS::get_singleton()->get_processor_count() / 2, 1, 8);
}

} // namespace

void SceneShaderRaytracing::_build_pipeline_worker_static(void *p_userdata) {
	PipelineBuildTask *t = static_cast<PipelineBuildTask *>(p_userdata);
	if (singleton) {
		singleton->_build_pipeline_worker(t);
	} else {
		t->done.set();
	}
}

void SceneShaderRaytracing::_build_pipeline_worker(PipelineBuildTask *p_task) {
	auto check_abort = [p_task]() {
		return p_task->abort_requested.is_set();
	};
	auto finish = [p_task]() {
		p_task->done.set();
	};

	p_task->worker_start_usec = OS::get_singleton()->get_ticks_usec();
	uint32_t n = (uint32_t)p_task->slots.size();
	p_task->new_per_hg_shaders.resize(n);
	p_task->new_ready_mask.resize(n);

	LocalVector<RID> created_here;
	auto cleanup_created = [&]() {
		for (const RID &r : created_here) {
			_shader_release(r);
		}
		created_here.clear();
		for (uint32_t i = 0; i < n; i++) {
			if (p_task->slots[i].existing_per_hg_shader.is_null()) {
				p_task->new_per_hg_shaders[i] = RID();
			}
		}
	};

	if (n > 0) {
		p_task->new_per_hg_shaders[0] = RID();
		p_task->new_ready_mask[0] = true;
	}

	// Each new hit group's SPIR-V and shader object on its own thread (docs/ideas/pipeline-precompilation.md): the
	// same calls as one after another, so the same shaders. glslang and the SPIR-V reflection are thread safe, as
	// ShaderRD's parallel variant compiles rely on; serialised where parallel builds are off.
	const bool parallel = parallel_builds;
	const bool serialize = !parallel;
	auto build_slot = [&](uint32_t i) {
		if (i == 0 || check_abort()) {
			return;
		}
		String error;
		const PipelineBuildTask::SlotInput &si = p_task->slots[i];

		if (si.existing_per_hg_shader.is_valid()) {
			p_task->new_per_hg_shaders[i] = si.existing_per_hg_shader;
			p_task->new_ready_mask[i] = true;
			return;
		}
		if (!si.needs_compile) {
			p_task->new_per_hg_shaders[i] = RID();
			p_task->new_ready_mask[i] = false;
			return;
		}

		Vector<RD::ShaderStageSPIRVData> custom_stages = p_task->base_non_hit_stages;

		Vector<uint8_t> ch_spirv;
		{
			ch_spirv = _compile_spirv_cached(RD::SHADER_STAGE_CLOSEST_HIT, si.ch_src, &error, serialize);
		}
		if (ch_spirv.is_empty()) {
			_dump_failed_shader(si.ch_src, vformat("hg%d_v%x_closest_hit", i, p_task->rt_flags), error);
			p_task->new_per_hg_shaders[i] = RID();
			p_task->new_ready_mask[i] = false;
			return;
		}
		{
			RD::ShaderStageSPIRVData sd;
			sd.shader_stage = RD::SHADER_STAGE_CLOSEST_HIT;
			sd.spirv = ch_spirv;
			custom_stages.push_back(sd);
		}

		if (!si.ah_src.is_empty()) {
			Vector<uint8_t> ah_spirv;
			{
				ah_spirv = _compile_spirv_cached(RD::SHADER_STAGE_ANY_HIT, si.ah_src, &error, serialize);
			}
			if (ah_spirv.is_empty()) {
				_dump_failed_shader(si.ah_src, vformat("hg%d_v%x_any_hit", i, p_task->rt_flags), error);
				p_task->new_per_hg_shaders[i] = RID();
				p_task->new_ready_mask[i] = false;
				return;
			}
			RD::ShaderStageSPIRVData sd;
			sd.shader_stage = RD::SHADER_STAGE_ANY_HIT;
			sd.spirv = ah_spirv;
			custom_stages.push_back(sd);
			if (!si.call_src.is_empty()) {
				Vector<uint8_t> call_spirv = _compile_spirv_cached(RD::SHADER_STAGE_CALLABLE, si.call_src, &error, serialize);
				if (call_spirv.is_empty()) {
					_dump_failed_shader(si.call_src, vformat("hg%d_v%x_callable", i, p_task->rt_flags), error);
					p_task->new_per_hg_shaders[i] = RID();
					p_task->new_ready_mask[i] = false;
					return;
				}
				RD::ShaderStageSPIRVData call_sd;
				call_sd.shader_stage = RD::SHADER_STAGE_CALLABLE;
				call_sd.spirv = call_spirv;
				custom_stages.push_back(call_sd);
			}
		} else if (p_task->base_any_hit_valid) {
			custom_stages.push_back(p_task->base_any_hit_stage);
		}

		if (si.is_procedural && !si.is_src.is_empty()) {
			Vector<uint8_t> is_spirv;
			{
				is_spirv = _compile_spirv_cached(RD::SHADER_STAGE_INTERSECTION, si.is_src, &error, serialize);
			}
			if (is_spirv.is_empty()) {
				_dump_failed_shader(si.is_src, vformat("hg%d_v%x_intersection", i, p_task->rt_flags), error);
				p_task->new_per_hg_shaders[i] = RID();
				p_task->new_ready_mask[i] = false;
				return;
			}
			RD::ShaderStageSPIRVData sd;
			sd.shader_stage = RD::SHADER_STAGE_INTERSECTION;
			sd.spirv = is_spirv;
			custom_stages.push_back(sd);
		}

		// The same SPIR-V as a hit group another variant holds (variants that differ only in specialization
		// constants): share its shader, so the driver reuses that hit group's library.
		const uint64_t shared_key = _shader_key(custom_stages);
		{
			const RID shared_rid = _shader_acquire(shared_key);
			if (shared_rid.is_valid()) {
				p_task->new_per_hg_shaders[i] = shared_rid;
				p_task->new_ready_mask[i] = true;
				return;
			}
		}

		Vector<uint8_t> binary;
		if (serialize) {
			MutexLock lock(spirv_compile_mutex);
			binary = RD::get_singleton()->shader_compile_binary_from_spirv(
					custom_stages, vformat("RT_hg%d_v%x", i, p_task->rt_flags));
		} else {
			binary = RD::get_singleton()->shader_compile_binary_from_spirv(
					custom_stages, vformat("RT_hg%d_v%x", i, p_task->rt_flags));
		}
		if (binary.is_empty()) {
			p_task->new_per_hg_shaders[i] = RID();
			p_task->new_ready_mask[i] = false;
			return;
		}

		RID rid = RD::get_singleton()->shader_create_from_bytecode(binary);
		if (!rid.is_valid()) {
			p_task->new_per_hg_shaders[i] = RID();
			p_task->new_ready_mask[i] = false;
			return;
		}
		RD::get_singleton()->set_resource_name(rid, vformat("RT hit group shader [hg=%d, flags=0x%x]", i, p_task->rt_flags));
		p_task->new_per_hg_shaders[i] = _shader_share(shared_key, rid);
		p_task->new_ready_mask[i] = true;
	};
	rt_parallel_for(n, parallel ? rt_parallel_build_threads() : 1, build_slot);
	p_task->shaders_end_usec = OS::get_singleton()->get_ticks_usec();
	for (uint32_t i = 1; i < n; i++) {
		if (p_task->slots[i].existing_per_hg_shader.is_null() && p_task->new_per_hg_shaders[i].is_valid()) {
			p_task->compiled_count++;
			created_here.push_back(p_task->new_per_hg_shaders[i]);
		}
	}

	if (check_abort()) {
		cleanup_created();
		p_task->failed = true;
		finish();
		return;
	}

	// raytracing_pipeline_create() internally caches per-hit-group library pipelines by content
	// (shader identity), so an unchanged hit group here is a cheap cache hit, not a recompile.
	RD::PipelineShader base_ps = { p_task->base_shader, p_task->spec_constants };
	// Hit stages leave out the bits they don't read (RT_HIT_STAGE_FLAGS_MASK): variants that differ only there share
	// their hit group libraries.
	const RD::PipelineShader base_hit_ps = { p_task->base_shader, _hit_stage_spec_constants(p_task->rt_flags) };
	RD::HitGroup hg0_default;
	hg0_default.closest_hit_shader = base_hit_ps;
	hg0_default.any_hit_shader = base_hit_ps;
	if (p_task->has_callables) {
		hg0_default.callable_shader = base_hit_ps;
	}

	// No-op HG: failed / pending slots + trailing SBT sentinel (never default material). Its shadow callable is the
	// base one, so every callable record is valid.
	RD::HitGroup empty_hg;
	if (p_task->has_callables) {
		empty_hg.callable_shader = base_hit_ps;
	}

	// Layout: [0] default [1..n-1] custom or empty [n] sentinel.
	LocalVector<RD::HitGroup> hit_groups;
	hit_groups.resize(n + 1);
	hit_groups[0] = hg0_default;
	for (uint32_t i = 1; i < n; i++) {
		if (!p_task->new_ready_mask[i] || p_task->new_per_hg_shaders[i].is_null()) {
			hit_groups[i] = empty_hg;
			continue;
		}
		RD::PipelineShader custom_ps = { p_task->new_per_hg_shaders[i], base_hit_ps.specialization_constants };
		RD::HitGroup hg;
		hg.closest_hit_shader = custom_ps;
		hg.any_hit_shader = p_task->slots[i].has_custom_any_hit ? custom_ps : base_hit_ps;
		if (p_task->slots[i].is_procedural) {
			hg.intersection_shader = custom_ps;
		}
		if (p_task->has_callables) {
			// The any-hit's code as a callable: its own beside its own any-hit, else the base one, as hg.any_hit_shader.
			const bool own_callable = p_task->slots[i].has_custom_any_hit && !p_task->slots[i].is_procedural;
			hg.callable_shader = own_callable ? custom_ps : base_hit_ps;
		}
		hit_groups[i] = hg;
	}
	hit_groups[n] = empty_hg;

	// Bounce hit groups (rendering/pathtracing/bounce_hit_groups): each hit group again, built with
	// RT_BOUNCE_HIT_GROUP true, after the sentinel. Rays past the camera's hit take them (the raygen's
	// rt_sbt_ray_type()), so the driver compiles out every path for the camera's hit (RAY_IS_PRIMARY, the
	// first-hit guide, depth and light reuse writes) and the bounce shader allocates for what bounces run.
	// The camera's hits keep the full shader. The SBT interleaves the two: record 2 i + ray type.
	LocalVector<uint32_t> &bounce_hg = p_task->bounce_hg;
	bounce_hg.resize(n);
	for (uint32_t i = 0; i < n; i++) {
		bounce_hg[i] = UINT32_MAX;
	}
	if (p_task->bounce_hit_groups) {
		// The hit stages' bits only, as the camera's records: the path core's variants and the sample counts (ray
		// generation only) share these libraries too. With the whole flags each path core switch built every bounce
		// hit group again (minutes of driver compiles a variant on a busy scene).
		Vector<RD::PipelineSpecializationConstant> bounce_spec = _hit_stage_spec_constants(p_task->rt_flags);
		RD::PipelineSpecializationConstant sc;
		sc.constant_id = RT_BOUNCE_HIT_GROUP_CONSTANT_ID;
		sc.type = RD::PIPELINE_SPECIALIZATION_CONSTANT_TYPE_BOOL;
		sc.bool_value = true;
		bounce_spec.push_back(sc);
		for (uint32_t i = 0; i < n; i++) {
			const RD::HitGroup &primary = hit_groups[i];
			if (!primary.closest_hit_shader.is_valid()) {
				continue;
			}
			RD::HitGroup hg;
			hg.closest_hit_shader = { primary.closest_hit_shader.shader, bounce_spec };
			if (primary.any_hit_shader.is_valid()) {
				hg.any_hit_shader = { primary.any_hit_shader.shader, bounce_spec };
			}
			if (primary.intersection_shader.is_valid()) {
				hg.intersection_shader = { primary.intersection_shader.shader, bounce_spec };
			}
			bounce_hg[i] = hit_groups.size();
			hit_groups.push_back(hg);
		}
	}

	// Diffuse hit groups (rendering/pathtracing/diffuse_hit_groups): the bounce group of a material that reads
	// RAY_IS_DIFFUSE again, its closest hit built with RT_DIFFUSE_HIT_GROUP true, so the detail the material leaves out
	// after a diffuse scatter leaves its code and registers too. Mirror and glossy rays keep the bounce group.
	LocalVector<uint32_t> &diffuse_hg = p_task->diffuse_hg;
	diffuse_hg.resize(n);
	for (uint32_t i = 0; i < n; i++) {
		diffuse_hg[i] = bounce_hg[i];
		if (!p_task->diffuse_hit_groups || !p_task->slots[i].reads_ray_is_diffuse || bounce_hg[i] == UINT32_MAX) {
			continue;
		}
		RD::HitGroup hg = hit_groups[bounce_hg[i]];
		RD::PipelineSpecializationConstant sc;
		sc.constant_id = RT_DIFFUSE_HIT_GROUP_CONSTANT_ID;
		sc.type = RD::PIPELINE_SPECIALIZATION_CONSTANT_TYPE_BOOL;
		sc.bool_value = true;
		hg.closest_hit_shader.specialization_constants.push_back(sc);
		diffuse_hg[i] = hit_groups.size();
		hit_groups.push_back(hg);
	}

	// Cheap hit groups (rendering/pathtracing/cheap_camera_hits): a material that reads RAY_CHEAP_HIT again, its closest
	// hit built with RT_CHEAP_HIT_GROUP true. The camera segment tries these first, record rt_sbt_ray_types * i + RT_SBT_RAY_TYPE_CHEAP.
	LocalVector<uint32_t> &cheap_hg = p_task->cheap_hg;
	cheap_hg.resize(n);
	for (uint32_t i = 0; i < n; i++) {
		cheap_hg[i] = UINT32_MAX;
		if (!p_task->cheap_camera_hits || !p_task->slots[i].reads_cheap_hit || !hit_groups[i].closest_hit_shader.is_valid()) {
			continue;
		}
		RD::HitGroup hg = hit_groups[i];
		hg.callable_shader = RD::PipelineShader(); // shadow callables are looked up by slot, in the camera's records
		RD::PipelineSpecializationConstant sc;
		sc.constant_id = RT_CHEAP_HIT_GROUP_CONSTANT_ID;
		sc.type = RD::PIPELINE_SPECIALIZATION_CONSTANT_TYPE_BOOL;
		sc.bool_value = true;
		hg.closest_hit_shader.specialization_constants.push_back(sc);
		cheap_hg[i] = hit_groups.size();
		hit_groups.push_back(hg);
	}

	// Two-step shading (rendering/pathtracing/shared_hit_lighting, raytracing_hit_surface_inc.glsl): every hit group above
	// again, its closest hit ending with the material (RT_HIT_STEP 1), then one lighting step for all of them (2), for the
	// camera's hits and for later ones. The raygen's path segments run these; every other ray keeps the whole groups.
	LocalVector<uint32_t> &step_hg = p_task->step_hg;
	if (p_task->shared_hit_lighting) {
		const auto with_step = [&](RD::HitGroup p_hit_group, int p_step) {
			p_hit_group.callable_shader = RD::PipelineShader(); // looked up by slot, in the camera's records
			RD::PipelineSpecializationConstant sc;
			sc.constant_id = RT_HIT_STEP_CONSTANT_ID;
			sc.type = RD::PIPELINE_SPECIALIZATION_CONSTANT_TYPE_INT;
			sc.int_value = p_step;
			p_hit_group.closest_hit_shader.specialization_constants.push_back(sc);
			hit_groups.push_back(p_hit_group);
			return uint32_t(hit_groups.size() - 1);
		};
		step_hg.resize(n * RT_SBT_RAY_TYPES_WHOLE);
		uint32_t stepped = 0;
		uint32_t whole = 0;
		for (uint32_t i = 0; i < n; i++) {
			const uint32_t of_type[RT_SBT_RAY_TYPES_WHOLE] = { i, bounce_hg[i], cheap_hg[i], diffuse_hg[i] };
			const bool built = hit_groups[i].closest_hit_shader.is_valid();
			const bool steps = built && !p_task->slots[i].shades_whole;
			stepped += steps ? 1 : 0;
			whole += built && !steps ? 1 : 0;
			for (uint32_t t = 0; t < RT_SBT_RAY_TYPES_WHOLE; t++) {
				uint32_t &step = step_hg[i * RT_SBT_RAY_TYPES_WHOLE + t];
				if (of_type[t] == UINT32_MAX) {
					step = step_hg[i * RT_SBT_RAY_TYPES_WHOLE]; // as the whole records: the camera's stands in
				} else if (t == RT_SBT_RAY_TYPE_DIFFUSE && of_type[t] == bounce_hg[i]) {
					step = step_hg[i * RT_SBT_RAY_TYPES_WHOLE + RT_SBT_RAY_TYPE_BOUNCE];
				} else {
					step = steps ? with_step(hit_groups[of_type[t]], 1) : of_type[t];
				}
			}
		}
		const uint32_t light_camera = with_step(hit_groups[0], 2);
		const uint32_t light_bounce = bounce_hg[0] != UINT32_MAX ? with_step(hit_groups[bounce_hg[0]], 2) : light_camera;
		p_task->light_hg.resize(RT_SBT_RAY_TYPES_WHOLE);
		p_task->light_hg[0] = light_camera;
		p_task->light_hg[RT_SBT_RAY_TYPE_BOUNCE] = light_bounce;
		p_task->light_hg[RT_SBT_RAY_TYPE_CHEAP] = light_camera;
		p_task->light_hg[RT_SBT_RAY_TYPE_DIFFUSE] = light_bounce;
		perf_feature_set(PERF_RT_SHARED_LIGHT_GROUPS, stepped);
		print_line(vformat("Path tracing: %d of %d material hit groups hand their surface to one lighting shader (shared_hit_lighting); %d shade it themselves.", stepped, stepped + whole, whole));
	}

	RID new_pipeline = RD::get_singleton()->raytracing_pipeline_create(
			{ &base_ps, 1 }, { &base_ps, 1 },
			{ hit_groups.ptr(), (uint64_t)hit_groups.size() },
			_recursion_depth(p_task->rt_flags));
	p_task->pipeline_end_usec = OS::get_singleton()->get_ticks_usec();
	if (new_pipeline.is_null()) {
		cleanup_created();
		p_task->failed = true;
		p_task->error = "raytracing_pipeline_create returned null";
		finish();
		return;
	}
	p_task->new_pipeline = new_pipeline;
	finish();
}

void SceneShaderRaytracing::_release_build_shaders(PipelineBuildTask *p_task) {
	for (uint32_t i = 0; i < p_task->slots.size(); i++) {
		if (p_task->slots[i].existing_per_hg_shader.is_null() &&
				i < p_task->new_per_hg_shaders.size() &&
				p_task->new_per_hg_shaders[i].is_valid()) {
			_shader_release(p_task->new_per_hg_shaders[i]);
		}
	}
}

void SceneShaderRaytracing::_finalize_pipeline_build(PipelineBuildTask *p_task) {
	HashMap<uint32_t, PipelineBundle>::Iterator bit = pipeline_bundles.find(p_task->rt_flags);
	if (bit == pipeline_bundles.end()) {
		_release_build_shaders(p_task);
		if (p_task->new_pipeline.is_valid()) {
			RD::get_singleton()->free_rid(p_task->new_pipeline);
		}
		return;
	}
	PipelineBundle &bundle = bit->value;
	_bundle_resize_for_slots(bundle);

	if (p_task->failed) {
		_pt_pipeline_log("failed", p_task->rt_flags, vformat("%.1f ms", (OS::get_singleton()->get_ticks_usec() - p_task->start_usec) / 1000.0));
		WARN_PRINT(vformat("RT: pipeline rebuild failed for variant 0x%x: %s",
				p_task->rt_flags, p_task->error));
		_release_build_shaders(p_task);
		bundle.link_failed = true;
		return;
	}

	// Install worker outputs into bundle arrays.
	uint32_t n = (uint32_t)p_task->slots.size();
	for (uint32_t i = 1; i < n; i++) {
		const PipelineBuildTask::SlotInput &si = p_task->slots[i];
		if (i >= bundle.per_hg_shaders.size()) {
			break;
		}
		if (si.existing_per_hg_shader.is_valid()) {
			continue;
		}
		if (si.needs_compile && i < p_task->new_per_hg_shaders.size() && p_task->new_per_hg_shaders[i].is_valid()) {
			bundle.per_hg_shaders[i] = p_task->new_per_hg_shaders[i];
			bundle.per_hg_states[i] = HGState::Ready;
		} else if (si.needs_compile) {
			bundle.per_hg_states[i] = HGState::Failed;
		}
	}

	const uint32_t sbt_size = rt_sbt_records();

	RID new_sbt = RD::get_singleton()->hit_sbt_create(p_task->new_pipeline, sbt_size);
	if (new_sbt.is_null()) {
		WARN_PRINT(vformat("RT: hit_sbt_create failed for variant 0x%x.", p_task->rt_flags));
		RD::get_singleton()->free_rid(p_task->new_pipeline);
		bundle.link_failed = true;
		return;
	}
	RD::get_singleton()->set_resource_name(new_sbt, String("RT Hit SBT [flags=") + itos(p_task->rt_flags) + "]");

	RD::HitShaderBindingTableRange sbt_range = RD::get_singleton()->hit_sbt_range_alloc(new_sbt, sbt_size);
	if (!sbt_range) {
		WARN_PRINT(vformat("RT: hit_sbt_range_alloc failed for variant 0x%x.", p_task->rt_flags));
		RD::get_singleton()->free_rid(new_sbt);
		RD::get_singleton()->free_rid(p_task->new_pipeline);
		bundle.link_failed = true;
		return;
	}

	// A slot without a bounce hit group (the setting off, or not built) answers bounces with its camera one, which is still
	// exact; the same without a cheap one.
	bundle.slot_hit_groups.resize(n * rt_sbt_ray_types);
	for (uint32_t i = 0; i < bundle.slot_hit_groups.size(); i++) {
		const uint32_t slot = i / rt_sbt_ray_types;
		const LocalVector<uint32_t> *own = nullptr;
		switch (i % rt_sbt_ray_types) {
			case RT_SBT_RAY_TYPE_BOUNCE: {
				own = &p_task->bounce_hg;
			} break;
			case RT_SBT_RAY_TYPE_CHEAP: {
				own = &p_task->cheap_hg;
			} break;
			case RT_SBT_RAY_TYPE_DIFFUSE: {
				own = &p_task->diffuse_hg; // the bounce group where the material has none of its own
			} break;
		}
		bundle.slot_hit_groups[i] = own && slot < own->size() && (*own)[slot] != UINT32_MAX ? (*own)[slot] : slot;
	}
	// The second four records of a slot: its material steps, or the same whole groups in a variant that has none.
	bundle.light_hit_groups.clear();
	if (rt_shared_hit_lighting()) {
		for (uint32_t slot = 0; slot < n; slot++) {
			for (uint32_t t = 0; t < RT_SBT_RAY_TYPES_WHOLE; t++) {
				const uint32_t whole = bundle.slot_hit_groups[slot * rt_sbt_ray_types + t];
				bundle.slot_hit_groups[slot * rt_sbt_ray_types + RT_SBT_RAY_TYPES_WHOLE + t] = p_task->step_hg.is_empty() ? whole : p_task->step_hg[slot * RT_SBT_RAY_TYPES_WHOLE + t];
			}
		}
		for (uint32_t t = 0; t < rt_sbt_ray_types; t++) {
			bundle.light_hit_groups.push_back(p_task->light_hg.is_empty() ? 0 : p_task->light_hg[t % RT_SBT_RAY_TYPES_WHOLE]);
		}
	}
	bundle.live_hg_count = n;
	LocalVector<uint32_t> indices;
	_fill_sbt_records(bundle, 0, sbt_size / rt_sbt_ray_types, indices);
	RD::get_singleton()->hit_sbt_range_update(new_sbt, sbt_range, 0, indices);

	if (bundle.hit_sbt.is_valid()) {
		RD::get_singleton()->free_rid(bundle.hit_sbt);
	}
	if (bundle.pipeline.is_valid()) {
		RD::get_singleton()->free_rid(bundle.pipeline);
	}
	RD::get_singleton()->set_resource_name(p_task->new_pipeline, String("RT Pipeline [flags=") + itos(p_task->rt_flags) + "]");
	bundle.pipeline = p_task->new_pipeline;
	uint32_t cheap = 0;
	uint32_t diffuse = 0;
	uint32_t cutout = 0;
	uint32_t cutout_albedo = 0;
	uint32_t discard_solid = 0;
	for (uint32_t i = 0; i < p_task->cheap_hg.size(); i++) {
		cheap += p_task->cheap_hg[i] != UINT32_MAX;
		diffuse += p_task->diffuse_hg[i] != p_task->bounce_hg[i];
		cutout += p_task->slots[i].uses_alpha_clip;
		cutout_albedo += p_task->slots[i].uses_alpha_clip && p_task->slots[i].albedo_opacity;
		discard_solid += p_task->slots[i].discard_solid;
	}
	perf_feature_set(PERF_RT_MATERIALS, p_task->cheap_hg.size());
	perf_feature_set(PERF_RT_MATERIALS_CHEAP, cheap);
	perf_feature_set(PERF_RT_MATERIALS_DIFFUSE, diffuse);
	perf_feature_set(PERF_RT_MATERIALS_CUTOUT, cutout);
	perf_feature_set(PERF_RT_MATERIALS_CUTOUT_ALBEDO, cutout_albedo);
	perf_feature_set(PERF_RT_MATERIALS_DISCARD_SOLID, discard_solid);
	bundle.hit_sbt = new_sbt;
	bundle.hit_sbt_range = sbt_range;
	bundle.live_ready_mask = p_task->new_ready_mask;
	ready_version++;

	// Said when it took long: until a variant's build lands, the surfaces of its new materials are not traced.
	const double seconds = (OS::get_singleton()->get_ticks_usec() - p_task->start_usec) / 1000000.0;
	uint32_t ready = 0;
	uint32_t failed = 0;
	for (uint32_t i = 1; i < n; i++) {
		ready += p_task->new_ready_mask[i] ? 1 : 0;
		const bool slot_failed = p_task->slots[i].needs_compile && !p_task->new_ready_mask[i];
		failed += slot_failed ? 1 : 0;
		// A recorded hit group whose code no longer compiles is dropped, not retried by every variant: its material
		// takes a fresh slot when it registers (register_custom_shader: a held slot that isn't Ready isn't reused).
		if (slot_failed && i < hit_group_slots.size() && hit_group_slots[i].preloaded && hit_group_slots[i].reserved && !p_task->abort_requested.is_set()) {
			hit_group_slots[i].state = HGState::Failed;
			hit_group_slots[i].preloaded = false;
			slot_order_dirty = true;
		}
	}
	// Where the time went: waiting for the lane, the hit groups' SPIR-V and shader objects, then the driver (the
	// hit group libraries not built yet, the raygen/miss library, the link).
	_pt_pipeline_log("rebuilt", p_task->rt_flags, vformat("%.1f ms groups %d compiled %d queued %.1f ms shaders %.1f ms pipeline %.1f ms", seconds * 1000.0, ready, p_task->compiled_count, p_task->worker_start_usec > p_task->start_usec ? (p_task->worker_start_usec - p_task->start_usec) / 1000.0 : 0.0, p_task->shaders_end_usec > p_task->worker_start_usec ? (p_task->shaders_end_usec - p_task->worker_start_usec) / 1000.0 : 0.0, p_task->pipeline_end_usec > p_task->shaders_end_usec ? (p_task->pipeline_end_usec - p_task->shaders_end_usec) / 1000.0 : 0.0));
	const String line = vformat("Path tracing: pipeline variant 0x%x rebuilt with %d material hit groups (%d compiled, %d failed) in %.1f s.", p_task->rt_flags, ready, p_task->compiled_count, failed, seconds);
	if (failed > 0) {
		// Always said: a hit group that doesn't compile is a bug (tools/precheck.sh fails any launch that prints it).
		WARN_PRINT(line + " The failed sources are dumped to the temp folder (rt_shader_hg*.glsl, .err.txt).");
	} else if (seconds >= 2.0) {
		print_line(line);
	} else {
		print_verbose(line);
	}
}

// Single-lane rebuild dispatcher. No queue: the next dirty bundle IS the target, re-read fresh
// every time the lane has capacity (lane just finished, or a new frame polls in) — never a stale
// pre-built task waiting in line behind others.

void SceneShaderRaytracing::_start_next_build_if_idle() {
	// A CPU device's driver links every hit group into one program (minutes and gigabytes for a landscape), and frames
	// are held until it is linked (holds_first_trace()): it waits until no material has arrived for a few traced frames.
	if (_before_first_cpu_trace() && bundle_tick < last_slot_fill_tick + CPU_SETTLE_TICKS) {
		return;
	}
	MutexLock lock(compile_lane.mutex);
	if (compile_lane.to_be_built != nullptr) {
		return;
	}
	// The variant the frames are traced with goes first: until its build lands, its materials' surfaces stay out of the
	// scene. A variant that only stands by (the one that leaves no feature out) waits for it, as does the start-up guess.
	// Without async compilation every build holds the frame (minutes for a landscape), so only what this frame uses is
	// built: a variant the last frame used and this one replaced would be rebuilt for nothing.
	const uint64_t frame = RSG::rasterizer->get_frame_number();
	const auto in_use = [&](const PipelineBundle &p_bundle) {
		return p_bundle.last_used_tick + 1 >= bundle_tick && (async_compilation_enabled || p_bundle.last_used_frame == frame);
	};
	HashMap<uint32_t, PipelineBundle>::Iterator target = pipeline_bundles.find(traced_rt_flags);
	if (target != pipeline_bundles.end() && !(target->value.dirty && target->value.initial_pipeline_built && in_use(target->value))) {
		target = pipeline_bundles.end();
	}
	if (target == pipeline_bundles.end()) {
		for (HashMap<uint32_t, PipelineBundle>::Iterator it = pipeline_bundles.begin(); it != pipeline_bundles.end(); ++it) {
			if (!it->value.dirty || !it->value.initial_pipeline_built) {
				continue;
			}
			if (!in_use(it->value)) {
				continue; // Not traced lately: stays dirty, rebuilt if it is asked for again.
			}
			target = it;
			break;
		}
	}
	if (target == pipeline_bundles.end()) {
		// Then the start-up variants, in their order, while no built one already draws what they would.
		for (HashMap<uint32_t, PipelineBundle>::Iterator it = pipeline_bundles.begin(); it != pipeline_bundles.end(); ++it) {
			if (it->value.startup == 0 || !it->value.initial_pipeline_built) {
				continue;
			}
			if (!it->value.dirty || _is_covered(it->key)) {
				it->value.startup = 0; // Linked, or left until a frame asks for it.
				_mark_bundle_used(it->value);
			} else if (target == pipeline_bundles.end() || it->value.startup < target->value.startup) {
				target = it;
			}
		}
	}
	if (target != pipeline_bundles.end()) {
		KeyValue<uint32_t, PipelineBundle> &kv = *target;
		PipelineBuildTask *task = _make_pipeline_build_task(kv.key, kv.value);
		if (task) {
			task->start_usec = OS::get_singleton()->get_ticks_usec();
			_pt_pipeline_log("rebuilding", kv.key, vformat("slots %d", (int)task->slots.size()));
			kv.value.dirty = false;
			kv.value.link_failed = false;
			compile_lane.to_be_built = task;
			if (async_compilation_enabled) {
				task->worker_id = WorkerThreadPool::get_singleton()->add_native_task(
						&SceneShaderRaytracing::_build_pipeline_worker_static, task, /*high_priority=*/false,
						"RT Pipeline Build");
			}
			// If async is disabled, the task is parked here unstarted; _drain_lane_inline_main_thread() runs it.
		} else {
			// Its base stages don't compile, and asking again each frame won't change that.
			kv.value.dirty = false;
			kv.value.link_failed = true;
		}
	}
}

void SceneShaderRaytracing::drain_completed_compiles() {
	bundle_tick++;
	_evict_unused_bundles();
	_drain_finished_builds();
	// The slot order goes to disk once the materials have settled (nothing building), not on every arrival.
	if (slot_order_dirty) {
		bool idle;
		{
			MutexLock lock(compile_lane.mutex);
			idle = compile_lane.to_be_built == nullptr;
		}
		if (idle) {
			_save_slot_order();
			if (recording_list) {
				_save_pipeline_list();
			}
		}
	}
	if (recorded_variants_dirty) {
		_save_recorded_variants();
	}
}

void SceneShaderRaytracing::_drain_finished_builds() {
	while (true) {
		PipelineBuildTask *finished = nullptr;
		{
			MutexLock lock(compile_lane.mutex);
			if (compile_lane.to_be_built && compile_lane.to_be_built->done.is_set()) {
				finished = compile_lane.to_be_built;
				compile_lane.to_be_built = nullptr;
			}
		}
		if (!finished) {
			break;
		}
		if (finished->worker_id != WorkerThreadPool::INVALID_TASK_ID) {
			WorkerThreadPool::get_singleton()->wait_for_task_completion(finished->worker_id);
		}
		_finalize_pipeline_build(finished);
		memdelete(finished);

		// Immediately pick up whatever's dirty now, rather than waiting for next frame's poll.
		_start_next_build_if_idle();
	}
}

void SceneShaderRaytracing::_drain_lane_inline_main_thread() {
	while (true) {
		PipelineBuildTask *t = nullptr;
		{
			MutexLock lock(compile_lane.mutex);
			if (compile_lane.to_be_built && compile_lane.to_be_built->worker_id == WorkerThreadPool::INVALID_TASK_ID) {
				t = compile_lane.to_be_built;
			}
		}
		if (!t) {
			break;
		}
		_build_pipeline_worker(t);
		_finalize_pipeline_build(t);
		memdelete(t);
		{
			MutexLock lock(compile_lane.mutex);
			compile_lane.to_be_built = nullptr;
		}
		_start_next_build_if_idle();
	}
}

void SceneShaderRaytracing::_join_lane_for_shutdown() {
	PipelineBuildTask *to_be_built = nullptr;
	{
		MutexLock lock(compile_lane.mutex);
		to_be_built = compile_lane.to_be_built;
		compile_lane.to_be_built = nullptr;
	}

	if (to_be_built) {
		to_be_built->abort_requested.set();
		if (to_be_built->worker_id != WorkerThreadPool::INVALID_TASK_ID && WorkerThreadPool::get_singleton()) {
			WorkerThreadPool::get_singleton()->wait_for_task_completion(to_be_built->worker_id);
		}
		if (to_be_built->new_pipeline.is_valid()) {
			RD::get_singleton()->free_rid(to_be_built->new_pipeline);
		}
		_release_build_shaders(to_be_built);
		memdelete(to_be_built);
	}
}

void SceneShaderRaytracing::init(const String p_defines) {
	async_compilation_enabled = (bool)GLOBAL_GET("rendering/pathtracing/async_shader_compilation");
	parallel_builds = (bool)GLOBAL_GET("rendering/pathtracing/precompile/parallel_hit_groups") && _precompile_allowed_on_device();

	// Raygen: one mode per bitmask of RAYGEN_SHADER_OPTIONS.
	const uint32_t variant_count = 1u << RAYGEN_SHADER_OPTION_COUNT;
	Vector<String> modes;
	modes.resize((int)variant_count);
	String *modes_ptr = modes.ptrw();
	for (uint32_t mask = 0; mask < variant_count; mask++) {
		modes_ptr[mask] = _raygen_variant_preamble(mask);
	}
	// Strand hair as linear swept spheres, on devices that have them (render_raytracing.cpp builds them).
	String defines = p_defines;
	// BERLENGA_RT_INLINE_SHADOWS_ONLY=1 (environment, read at startup), a debug aid for isolating hangs in nested
	// traces: with inline_shadow_rays on, no hit shader traces a shadow ray. Rays the inline path hands to the
	// pipeline (custom hit groups, procedural primitives) take the approximate ray query instead, so the image changes.
	if (OS::get_singleton()->get_environment("BERLENGA_RT_INLINE_SHADOWS_ONLY").strip_edges() == "1") {
		defines += "\n#define RT_INLINE_SHADOWS_ONLY\n";
		WARN_PRINT("BERLENGA_RT_INLINE_SHADOWS_ONLY=1: shadow rays never use the pipeline; custom shaders' shadows are approximate.");
	}
	// BERLENGA_RT_RADIANCE_OPAQUE=1 (environment, read at startup), timing only: camera and bounce rays take every
	// candidate as opaque (no any-hit for them; cut-outs drawn solid), shadow rays unchanged. Measures what an opaque
	// open sea for those rays could save (docs/ideas/water.md, "An opaque open sea per ray type").
	if (OS::get_singleton()->get_environment("BERLENGA_RT_RADIANCE_OPAQUE").strip_edges() == "1") {
		defines += "\n#define RT_RADIANCE_OPAQUE\n";
		WARN_PRINT("BERLENGA_RT_RADIANCE_OPAQUE=1: camera and bounce rays run no any-hit; cut-outs are drawn solid (timing only).");
	}
	// BERLENGA_PT_LEAF_COUNT=N (environment, read at startup), for proof and not for times: counts the shaders the hits' light
	// rays run at leaves, blades and cut-outs (raytracing_leaf_count_inc.glsl), printed every N frames.
	if (OS::get_singleton()->get_environment("BERLENGA_PT_LEAF_COUNT").strip_edges().to_int() > 0) {
		defines += "\n#define RT_LEAF_COUNT\n";
	}
	// BERLENGA_PT_HIT_WORK=1 to 4 (environment, read at startup), timing only: how much of a surface's work the closest
	// hit does, to split its cost (docs/ideas/pt-ray-cost.md, raytracing_closest_hit_common_inc.glsl).
	if (const int64_t hit_work = OS::get_singleton()->get_environment("BERLENGA_PT_HIT_WORK").strip_edges().to_int(); hit_work >= 1 && hit_work <= 4) {
		defines += vformat("\n#define RT_HIT_WORK %d\n", hit_work);
		WARN_PRINT(vformat("BERLENGA_PT_HIT_WORK=%d: surfaces are shaded in part only (timing only).", hit_work));
	}
	// Two-step shading: the material's closest hit hands its surface to one lighting shader, which the raygen runs on the same
	// hit object. Only where a hit can be run again: a device with reordering, or the emulation the picture check uses.
	if (GLOBAL_GET("rendering/pathtracing/shared_hit_lighting") &&
			((GLOBAL_GET("rendering/pathtracing/use_shader_execution_reordering") && RD::get_singleton()->has_feature(RD::SUPPORTS_RAYTRACING_INVOCATION_REORDER)) || _emulate_execute_again() || !OS::get_singleton()->get_environment("BERLENGA_SHADER_CHECK").is_empty())) {
		rt_sbt_ray_types = 2 * RT_SBT_RAY_TYPES_WHOLE;
		defines += vformat("\n#define RT_SHARED_HIT_LIGHTING\n#define RT_SBT_LIGHT_RECORD %du\n", RT_SBT_LIGHT_SLOT * rt_sbt_ray_types);
		if (_emulate_execute_again()) {
			defines += "#define RT_EXECUTE_AGAIN_EMULATED\n";
			WARN_PRINT("BERLENGA_PT_EXECUTE_AGAIN=lavapipe: hits run twice through tools/lavapipe/execute-again.patch; any other driver draws a wrong picture.");
		}
	}
	// Shader execution reordering through NVIDIA's extension where the device has it (the SER variants only read it).
	// The 4090 (driver 621.47) lost the device on the EXT path with rays hitting dense strand hair; NV is the path
	// NVIDIA's titles ship on. BERLENGA_PT_SER_EXTENSION=ext keeps the EXT one for an A/B.
	// The offline shader check (BERLENGA_SHADER_CHECK) compiles the NV spelling on any device with BERLENGA_PT_SER_EXTENSION=nv.
	const bool ser_nv_check = !OS::get_singleton()->get_environment("BERLENGA_SHADER_CHECK").is_empty() && OS::get_singleton()->get_environment("BERLENGA_PT_SER_EXTENSION").strip_edges().to_lower() == "nv";
	if (RD::get_singleton()->has_feature(RD::SUPPORTS_RAYTRACING_INVOCATION_REORDER_NV) || ser_nv_check) {
		defines += "\n#define RT_SER_NV\n";
		print_line("Path tracing: shader execution reordering through VK_NV_ray_tracing_invocation_reorder where the device has SER.");
	}
	if (GLOBAL_GET("rendering/pathtracing/linear_swept_spheres") && RD::get_singleton()->has_feature(RD::SUPPORTS_RAYTRACING_LINEAR_SWEPT_SPHERES)) {
		defines += "\n#define RT_LSS\n";
	}
	// Probes for the water's surface over a point in it (in-water sky light, lamps bent at the surface, the medium gap)
	// run the custom material's light IN_ANY_HIT path, and the sky light's air leg is a visibility ray.
	if (GLOBAL_GET("rendering/pathtracing/medium_probe_light_path")) {
		defines += "\n#define RT_MEDIUM_PROBE_LIGHT\n";
	}
	// In a scattering medium the free flight is drawn before the trace, which stops there.
	if (GLOBAL_GET("rendering/pathtracing/medium_free_flight_first")) {
		defines += "\n#define RT_MEDIUM_FREE_FLIGHT_FIRST\n";
	}
	// Raygen looks for blended surfaces with an inline query before it walks through them (rt_layer_on_segment()).
	if (RD::get_singleton()->has_feature(RD::SUPPORTS_RAY_QUERY)) {
		defines += "\n#define RT_LAYER_PROBE\n";
	}
	// Raygen looks up how a sharp reflection moves, once the pixel's paths are traced, not every closest hit. The
	// environment variable BERLENGA_PT_REFLECTION_MOTION_LATE=0/1 overrides it for A/B launches.
	const String reflection_motion_late = OS::get_singleton()->get_environment("BERLENGA_PT_REFLECTION_MOTION_LATE");
	const bool motion_after_paths = reflection_motion_late.is_empty() ? bool(GLOBAL_GET("rendering/pathtracing/reflection_motion_after_paths")) : reflection_motion_late == "1";
	print_line(vformat("Path tracing: a sharp reflection's motion is looked up %s.", motion_after_paths ? "after the paths" : "in the closest hit"));
	if (motion_after_paths) {
		defines += "\n#define RT_REFLECTION_MOTION_LATE\n";
	}
	// At most this many scattering events in water a path with its own phase function (-1: no limit); past them the
	// path walks the similar medium (scene_raytracing_raygen.glsl rt_medium_similar()).
	// The environment variable BERLENGA_MEDIUM_MAX_SCATTER overrides it, for A/B launches that cannot rely on an
	// override.cfg being read (9 Dec: a batch runner's launch traced the setting's default).
	int medium_max_scatter = GLOBAL_GET("rendering/pathtracing/medium_max_scatter_events");
	if (OS::get_singleton()->has_environment("BERLENGA_MEDIUM_MAX_SCATTER")) {
		medium_max_scatter = OS::get_singleton()->get_environment("BERLENGA_MEDIUM_MAX_SCATTER").to_int();
	}
	print_line(vformat("Path tracing: at most %d scattering events in a medium a path, then its similar medium (-1: no limit).", medium_max_scatter));
	if (medium_max_scatter >= 0) {
		defines += "\n#define RT_MEDIUM_MAX_SCATTER " + itos(medium_max_scatter) + "\n";
	}
	// Indirect rays read opacity micromaps two-state (RT_INDIRECT_RAY_FLAGS in raytracing_common_inc.glsl).
	if (GLOBAL_GET("rendering/pathtracing/opacity_micromaps") && GLOBAL_GET("rendering/pathtracing/opacity_micromap_2state_indirect") &&
			RD::get_singleton()->get_opacity_micromap_capabilities().supported) {
		defines += "\n#define RT_OMM_2STATE_INDIRECT\n";
		perf_feature_set(PERF_RT_OMM_TWO_STATE, 1);
	} else if (OS::get_singleton()->has_environment("BERLENGA_RT_OMM_2STATE_EMULATE")) {
		// Debug: a device without micromaps draws what the two-state form would (raytracing_any_hit_body_inc.glsl), at the
		// micro-triangle size the bake would take. Pictures only; it costs time rather than saving it.
		defines += vformat("\n#define RT_OMM_2STATE_EMULATE %f\n", CLAMP(float(GLOBAL_GET("rendering/pathtracing/opacity_micromap_scale")), 0.25f, 64.0f));
	}
	// Cluster BLASes (render_raytracing_clusters.cpp): hits add the cluster's first triangle.
	defines += RTClusters::shader_defines();
	// Texture streaming: closest hits report the mip they sample (rt_streaming_report()).
	if (GLOBAL_GET("rendering/textures/streaming/enabled")) {
		defines += "\n#define RT_TEXTURE_STREAMING\n";
	}
	raygen_shader.initialize(modes, defines);

	// Slot 0: default HG (source_hash stays zero).
	{
		HitGroupSlot default_slot;
		default_slot.state = HGState::Ready;
		hit_group_slots.push_back(default_slot);
	}
	_load_slot_order();
	_load_hit_group_entries();
	_load_recorded_variants();
	_load_scene_features();
	_load_pipeline_list();

	// Now create a version to access the embedded raytracing shader
	raygen_shader_version = raygen_shader.version_create();
	raygen_shader.set_checked_by_provider(true);
	ShaderRD::add_check_job_provider(&SceneShaderRaytracing::_add_check_jobs);
	if (raygen_shader_version.is_valid()) {
		if (async_compilation_enabled) {
			_precompile_recorded_variants();
		}
		if (async_compilation_enabled && !is_precompiling()) {
			// Warm the GLSL of the variants a scene will most likely use (the project's
			// SER and shadow settings, with and without Ray Reconstruction) on worker
			// threads, so the first traced frame only has to create its pipeline.
			uint32_t predicted = RT_FLAG_NONE;
			if (GLOBAL_GET("rendering/pathtracing/use_shader_execution_reordering") && RD::get_singleton()->has_feature(RD::SUPPORTS_RAYTRACING_INVOCATION_REORDER)) {
				predicted |= RT_FLAG_SER_ENABLED;
			}
			if (use_inline_shadow_rays()) {
				predicted |= RT_FLAG_RAY_QUERY_SHADOWS_ENABLED;
			}
			if ((int)GLOBAL_GET("rendering/pathtracing/max_decals") > 0) {
				predicted |= RT_FLAG_DECALS_ENABLED;
			}
			if (bool(GLOBAL_GET("rendering/pathtracing/indirect_reuse"))) {
				predicted |= RT_FLAG_INDIRECT_REUSE_ENABLED;
				if (bool(GLOBAL_GET("rendering/pathtracing/indirect_reuse_enhanced"))) {
					predicted |= RT_FLAG_IR_ENHANCED;
				}
			}
			if (bool(GLOBAL_GET("rendering/pathtracing/light_reuse"))) {
				predicted |= RT_FLAG_LIGHT_REUSE_ENABLED;
			}
			if (bool(GLOBAL_GET("rendering/pathtracing/sky_light_sampling"))) {
				predicted |= RT_FLAG_SKY_NEE_ENABLED;
			}
			_start_variant_task(predicted, true);
			_start_variant_task(predicted | RT_FLAG_DLSS_RR_ENABLED, true);
			if (predicted & RT_FLAG_INDIRECT_REUSE_ENABLED) {
				// The reuse passes' own variant, which every frame traced with reuse also uses.
				_start_variant_task(ir_pass_flags(predicted), true);
				_start_variant_task(ir_pass_flags(predicted | RT_FLAG_DLSS_RR_ENABLED), true);
			}
			if (light_grid_wanted()) {
				_start_variant_task(light_grid_flags(predicted), true);
				_start_variant_task(light_grid_flags(predicted | RT_FLAG_DLSS_RR_ENABLED), true);
			}
		} else if (!async_compilation_enabled) {
			// Built here, on the render thread, before the first frame. The variant the last launch traced most when
			// there is one (it is the one the frames will ask for, on the 4090 an 18 s build each way); else a guess.
			const bool recorded = !recorded_variants.is_empty() && GLOBAL_GET("rendering/pathtracing/precompile/recorded_variants");
			uint32_t startup_flags = recorded ? recorded_variants[0].rt_flags : uint32_t(RT_FLAG_NONE);
			if (recorded && GLOBAL_GET("rendering/pathtracing/precompile/predict_scene_features")) {
				// As predict_loading_variant() will ask for it: the features the scene ended up using stay in.
				startup_flags &= ~(predicted_present_features & scene_elision_mask(startup_flags));
			}
			const PipelineBundle &b = ensure_pipeline_bundle(startup_flags);
			if (!b.pipeline.is_valid()) {
				WARN_PRINT("Failed to create default raytracing pipeline bundle");
			}
			// A start-up guess, not a use: frames usually trace another variant (their sample
			// count and bounces are part of the flags), so this one must not be kept rebuilding.
			HashMap<uint32_t, PipelineBundle>::Iterator guess = pipeline_bundles.find(startup_flags);
			if (!recorded && guess != pipeline_bundles.end()) {
				guess->value.last_used_tick = 0;
				guess->value.last_used_usec = 0;
			}
		}
	} else {
		WARN_PRINT("Failed to create raytracing shader version");
	}

	{
		// Shader compiler (not used for RT, but needed for compatibility).
		ShaderCompiler::DefaultIdentifierActions actions;

		actions.renames["MODEL_MATRIX"] = "read_model_matrix";
		actions.renames["MODEL_NORMAL_MATRIX"] = "model_normal_matrix";
		// A part's TLAS entry is its owner (or the owner's record) over the part's merged records
		// (RenderingServer.mesh_set_parts): its object-to-world, before a merged record's own transform is folded in.
		actions.renames["ASSEMBLY_MATRIX"] = "assembly_matrix";
		actions.renames["ASSEMBLY_PART_MATRIX"] = "assembly_part_matrix";
		actions.renames["ASSEMBLY_CUSTOM"] = "assembly_custom";
		actions.renames["VIEW_MATRIX"] = "read_view_matrix";
		actions.renames["INV_VIEW_MATRIX"] = "inv_view_matrix";
		actions.renames["PROJECTION_MATRIX"] = "projection_matrix";
		actions.renames["INV_PROJECTION_MATRIX"] = "inv_projection_matrix";
		actions.renames["MODELVIEW_MATRIX"] = "rt_modelview_matrix";
		actions.renames["MODELVIEW_NORMAL_MATRIX"] = "rt_modelview_normal_matrix";
		actions.renames["MAIN_CAM_INV_VIEW_MATRIX"] = "inv_view_matrix";

		actions.renames["VERTEX"] = "vertex";
		actions.renames["NORMAL"] = "normal";
		actions.renames["TANGENT"] = "tangent";
		actions.renames["BINORMAL"] = "binormal";
		actions.renames["POSITION"] = "position";
		actions.renames["UV"] = "uv_interp";
		actions.renames["UV2"] = "uv2_interp";
		actions.renames["COLOR"] = "color_interp";
		actions.renames["POINT_SIZE"] = "rt_point_size";
		actions.renames["RT_REST_VARIANT"] = "rt_rest_variant"; // raytracing_custom_globals_inc.glsl
		actions.renames["RT_REST_TRANSFORM"] = "rt_rest_transform";
		actions.renames["RT_KEEP_0"] = "rt_keep_0";
		actions.renames["RT_KEEP_1"] = "rt_keep_1";
		actions.renames["RT_KEEP_2"] = "rt_keep_2";
		actions.usage_defines["RT_KEEP_0"] = "#define RT_KEEP_USED\n";
		actions.usage_defines["TRANSMISSION"] = "#define TRANSMISSION_USED\n";
		actions.usage_defines["RT_KEEP_1"] = "@RT_KEEP_0";
		actions.usage_defines["RT_KEEP_2"] = "@RT_KEEP_0";
		actions.renames["DISPLACEMENT"] = "rt_displacement";
		actions.renames["DISPLACEMENT_SPACING"] = "0.0"; // Hits re-run vertex() for varyings only; the capture displaced the point.
		actions.renames["INSTANCE_ID"] = "rt_instance_id";
		actions.renames["VERTEX_ID"] = "rt_vertex_id";

		actions.renames["ALPHA_SCISSOR_THRESHOLD"] = "alpha_scissor_threshold";
		actions.renames["ALPHA_HASH_SCALE"] = "alpha_hash_scale";
		actions.renames["OPAQUE_PREPASS_THRESHOLD"] = "opaque_prepass_threshold_out";
		actions.renames["SCENE_DEPTH"] = "rt_scene_depth";
		actions.renames["ALPHA_ANTIALIASING_EDGE"] = "alpha_antialiasing_edge";
		actions.renames["ALPHA_TEXTURE_COORDINATE"] = "alpha_texture_coordinate";

		// Builtins.

		actions.loop_attributes = true; // SHADER_LOOP_DONT_UNROLL: scene_raytracing_raygen.glsl
		actions.renames["TIME"] = "global_time";
		actions.renames["PREV_TIME"] = "global_prev_time";
		actions.renames["EXPOSURE"] = "(1.0 / scene_data_block.data.emissive_exposure_normalization)";
		actions.renames["PI"] = String::num(Math::PI);
		actions.renames["TAU"] = String::num(Math::TAU);
		actions.renames["E"] = String::num(Math::E);
		actions.renames["OUTPUT_IS_SRGB"] = "SHADER_IS_SRGB";
		actions.renames["CLIP_SPACE_FAR"] = "SHADER_SPACE_FAR";
		actions.renames["VIEWPORT_SIZE"] = "read_viewport_size";

		actions.renames["FRAGCOORD"] = "rt_frag_coord";
		actions.renames["DITHER_COORD"] = "rt_frag_coord.xy";
		// The path tracer's shadow pass: every ray but the camera's (shadow rays and bounces). Geometry a
		// shader hides from the camera with it (discard or ALPHA unless IN_SHADOW_PASS) still shadows and
		// bounces light, as it still casts into the shadow maps in raster.
		actions.renames["IN_SHADOW_PASS"] = "rt_in_shadow_pass";
		actions.renames["SHADOW_TEXEL"] = "0.0"; // Traced shadows need no per-texel caster thinning.
		actions.renames["PREVIOUS_FRAME"] = "false";
		// No instance state here (docs/ideas/gpu-driven-plants.md): vertex() works the values out itself.
		for (int i = 0; i < 4; i++) {
			actions.renames["INSTANCE_STATE_" + itos(i)] = "vec4(0.0)";
		}
		actions.renames["INSTANCE_STATE_VALID"] = "false";
		// No one-call motion vectors here (step 3g): PREVIOUS_VERTEX goes to a dummy.
		actions.renames["PREVIOUS_VERTEX"] = "rt_previous_vertex";
		actions.renames["PREVIOUS_VERTEX_WANTED"] = "false";
		actions.renames["PREVIOUS_MAIN_CAM_INV_VIEW_MATRIX"] = "inv_view_matrix";
		for (int i = 0; i < 4; i++) {
			actions.renames["INSTANCE_STATE_PREVIOUS_" + itos(i)] = "vec4(0.0)";
		}
		actions.renames["INSTANCE_STATE_PREVIOUS_VALID"] = "false";
		actions.renames["IN_PATH_TRACER"] = "true";
		actions.renames["IN_BAKE_PASS"] = "false";
		actions.renames["IN_RAY_TRACING"] = "true";
		actions.renames["IN_DEPTH_ONLY_PASS"] = "false";
		actions.renames["BAKE_OUTPUT0"] = "bake_output_unused";
		actions.renames["BAKE_OUTPUT1"] = "bake_output_unused";
		actions.renames["BAKE_OUTPUT2"] = "bake_output_unused";
		actions.renames["BAKE_OUTPUT3"] = "bake_output_unused";
		actions.renames["BAKE_OUTPUT4"] = "bake_output_unused.x";
		actions.renames["PAGE_FEEDBACK"] = "page_feedback";
		actions.renames["NEEDS_FULL_HIT"] = "needs_full_hit";
		actions.renames["CAMERA_CUTOUT_REACH"] = "false";
		for (int i = 0; i < RSE::SHADER_REGION_GATE_MAX; i++) {
			actions.renames["REGION_REACH" + itos(i)] = "true";
		}
		actions.renames["IN_ANY_HIT"] = "rt_in_any_hit"; // raytracing_custom_globals_inc.glsl
		// Every path tracer sample is already a random estimate averaged by the sample count and the denoiser, so a
		// texture choice is one more dimension of it. Read once, when the shaders are built.
		actions.renames["STOCHASTIC_FILTERING"] = bool(GLOBAL_GET("rendering/textures/stochastic_filtering")) ? "true" : "false";
		actions.renames["STOCHASTIC_RANDOM"] = "rt_stochastic_random"; // raytracing_custom_globals_inc.glsl
		actions.renames["IN_SHAPED_HIT"] = "rt_shaped_hit"; // A captured surface's hit: vertex() only fills the varyings.
		actions.renames["IN_RT_CAGE"] = "false"; // A hit is on the mesh, never on a cage corner.
		actions.renames["IN_RT_REST"] = "rt_in_rest"; // A rested copy's hit runs vertex() on its own record at rest.
		actions.renames["IN_CLUSTER_PAGES"] = "false"; // Until the cluster page fetch draws (geometry streaming step 4).
		actions.renames["FRONT_FACING"] = "rt_front_facing";
		actions.renames["RAY_IS_PRIMARY"] = "rt_ray_is_primary(payload.packed_bounces_flags)";
		actions.renames["RAY_IS_SHADOW"] = "is_shadow_ray(payload.packed_bounces_flags)";
		actions.renames["RAY_IS_DIFFUSE"] = "rt_hit_ray_is_diffuse(payload.packed_bounces_flags)";
		actions.renames["RAY_IS_SPECULAR"] = "rt_ray_is_specular(payload.packed_bounces_flags)";
		actions.renames["RAY_IS_SINGULAR"] = "rt_ray_is_singular(payload.packed_bounces_flags)";
		actions.renames["RAY_BOUNCES"] = "int(get_total_bounces(payload.packed_bounces_flags))";
		actions.renames["RAY_DIFFUSE_BOUNCES"] = "int(get_diffuse_bounces(payload.packed_bounces_flags))";
		actions.renames["RAY_FOOTPRINT"] = "(rt_cone_footprint_log2 > -1e29 ? exp2(rt_cone_footprint_log2) : 0.0)";
		actions.renames["RAY_PATH_FOOTPRINT"] = "rt_path_footprint()"; // raytracing_material_eval_inc.glsl
		actions.renames["RAY_CHEAP_HIT"] = "RT_CHEAP_HIT_GROUP"; // raytracing_inc.glsl
		actions.renames["NORMAL_MAP"] = "normal_map";
		actions.renames["BENT_NORMAL_MAP"] = "bent_normal_map"; // raster ambient only; the path tracer traces the real light
		actions.renames["NORMAL_MAP_DEPTH"] = "normal_map_depth";
		actions.renames["ALBEDO"] = "albedo";
		actions.renames["ALPHA"] = "alpha";
		actions.renames["PREMUL_ALPHA_FACTOR"] = "premul_alpha";
		actions.renames["METALLIC"] = "metallic";
		actions.renames["SPECULAR"] = "specular";
		actions.renames["ROUGHNESS"] = "roughness";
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
		actions.renames["POINT_COORD"] = "rt_point_coord";
		actions.renames["INSTANCE_CUSTOM"] = "instance_custom";
		actions.renames["SCREEN_UV"] = "rt_screen_uv";
		actions.renames["DEPTH"] = "rt_depth";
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
		actions.renames["STREAMING_UV"] = "streaming_uv";
		actions.renames["POSITIONAL_SHADOW_OFFSET"] = "positional_shadow_offset";
		actions.renames["SUN_SHADOW"] = "sun_shadow";
		actions.renames["GROUND_BOUNCE"] = "ground_bounce";
		actions.renames["GROUND_SUN"] = "ground_sun";
		actions.renames["SKY_VISIBILITY"] = "sky_visibility";
		actions.renames["sun_direction"] = "sun_direction";
		actions.renames["sun_visibility"] = "sun_visibility";
		actions.renames["sun_visibility_off_screen"] = "sun_visibility_off_screen";
		actions.renames["relief_sun_direction"] = "relief_sun_direction";
		actions.renames["vertex_sun_direction"] = "vertex_sun_direction";
		actions.renames["vertex_sun_light"] = "vertex_sun_light";
		actions.renames["vertex_sky_light"] = "vertex_sky_light";
		actions.renames["vertex_sky_reflection"] = "vertex_sky_reflection";

		actions.renames["NODE_POSITION_WORLD"] = "read_model_matrix[3].xyz";
		actions.renames["CAMERA_POSITION_WORLD"] = "inv_view_matrix[3].xyz";
		actions.renames["CAMERA_DIRECTION_WORLD"] = "inv_view_matrix[2].xyz";
		actions.renames["CAMERA_VISIBLE_LAYERS"] = "scene_data_block.data.camera_visible_layers";
		actions.renames["NODE_POSITION_VIEW"] = "(read_view_matrix * read_model_matrix)[3].xyz";

		actions.renames["VIEW_INDEX"] = "ViewIndex";
		actions.renames["VIEW_MONO_LEFT"] = "0";
		actions.renames["VIEW_RIGHT"] = "1";
		actions.renames["EYE_OFFSET"] = "eye_offset";

		// For light.
		actions.renames["VIEW"] = "view";
		actions.renames["SPECULAR_AMOUNT"] = "specular_amount";
		actions.renames["LIGHT_COLOR"] = "light_color";
		actions.renames["LIGHT_IS_DIRECTIONAL"] = "is_directional";
		actions.renames["LIGHT"] = "light";
		actions.renames["ATTENUATION"] = "attenuation";
		actions.renames["DIFFUSE_LIGHT"] = "diffuse_light";
		actions.renames["SPECULAR_LIGHT"] = "specular_light";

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
		actions.usage_defines["UV"] = "#define UV_USED\n";
		actions.usage_defines["UV2"] = "#define UV2_USED\n";
		actions.usage_defines["BONE_INDICES"] = "#define BONES_USED\n";
		actions.usage_defines["BONE_WEIGHTS"] = "#define WEIGHTS_USED\n";
		actions.usage_defines["CUSTOM0"] = "#define CUSTOM0_USED\n";
		actions.usage_defines["CUSTOM1"] = "#define CUSTOM1_USED\n";
		actions.usage_defines["CUSTOM2"] = "#define CUSTOM2_USED\n";
		actions.usage_defines["CUSTOM3"] = "#define CUSTOM3_USED\n";
		actions.usage_defines["NORMAL_MAP"] = "#define NORMAL_MAP_USED\n";
		actions.usage_defines["NORMAL_MAP_DEPTH"] = "@NORMAL_MAP";
		actions.usage_defines["COLOR"] = "#define COLOR_USED\n";
		actions.usage_defines["INSTANCE_CUSTOM"] = "#define ENABLE_INSTANCE_CUSTOM\n";
		actions.usage_defines["POSITION"] = "#define OVERRIDE_POSITION\n";
		actions.usage_defines["LIGHT_VERTEX"] = "#define LIGHT_VERTEX_USED\n";
		actions.usage_defines["PREMUL_ALPHA_FACTOR"] = "#define PREMUL_ALPHA_USED\n";

		actions.usage_defines["ALPHA_SCISSOR_THRESHOLD"] = "#define ALPHA_SCISSOR_USED\n";
		actions.usage_defines["ALPHA_HASH_SCALE"] = "#define ALPHA_HASH_USED\n";
		actions.usage_defines["ALPHA_ANTIALIASING_EDGE"] = "#define ALPHA_ANTIALIASING_EDGE_USED\n";
		actions.usage_defines["ALPHA_TEXTURE_COORDINATE"] = "@ALPHA_ANTIALIASING_EDGE";

		actions.usage_defines["SSS_STRENGTH"] = "#define ENABLE_SSS\n";
		actions.usage_defines["HAIR"] = String(RT_HAIR_USED_DEFINE) + "\n"; // Its hit shaders keep the fibre scattering.
		actions.usage_defines["SSS_TRANSMITTANCE_DEPTH"] = "#define ENABLE_TRANSMITTANCE\n";
		actions.usage_defines["BACKLIGHT"] = "#define LIGHT_BACKLIGHT_USED\n";
		actions.usage_defines["SCREEN_UV"] = "#define SCREEN_UV_USED\n";

		actions.usage_defines["FOG"] = "#define CUSTOM_FOG_USED\n";
		actions.usage_defines["RADIANCE"] = "#define CUSTOM_RADIANCE_USED\n";
		actions.usage_defines["IRRADIANCE"] = "#define CUSTOM_IRRADIANCE_USED\n";

		actions.usage_defines["MODEL_MATRIX"] = "#define MODEL_MATRIX_USED\n";
		actions.usage_defines["RAY_IS_DIFFUSE"] = String(RT_DIFFUSE_HIT_USED_DEFINE) + "\n"; // Gets a diffuse hit group.
		actions.usage_defines["RAY_CHEAP_HIT"] = String(RT_CHEAP_HIT_USED_DEFINE) + "\n"; // Gets a cheap hit group.
		actions.usage_defines["PAGE_FEEDBACK"] = "#define PAGE_FEEDBACK_USED\n"; // Virtual textures: the camera's hits ask for pages.

		actions.render_mode_defines["skip_vertex_transform"] = "#define SKIP_TRANSFORM_USED\n";
		actions.render_mode_defines["world_vertex_coords"] = "#define VERTEX_WORLD_COORDS_USED\n";
		actions.render_mode_defines["ensure_correct_normals"] = "#define ENSURE_CORRECT_NORMALS\n";
		actions.render_mode_defines["cull_front"] = "#define DO_SIDE_CHECK\n";
		actions.render_mode_defines["cull_disabled"] = "#define DO_SIDE_CHECK\n";
		actions.render_mode_defines["particle_trails"] = "#define USE_PARTICLE_TRAILS\n";
		actions.render_mode_defines["depth_prepass_alpha"] = "#define USE_OPAQUE_PREPASS\n";

		bool force_lambert = GLOBAL_GET("rendering/shading/overrides/force_lambert_over_burley");

		if (!force_lambert) {
			actions.render_mode_defines["diffuse_burley"] = "#define DIFFUSE_BURLEY\n";
		}

		actions.render_mode_defines["diffuse_lambert_wrap"] = "#define DIFFUSE_LAMBERT_WRAP\n";
		actions.render_mode_defines["diffuse_toon"] = "#define DIFFUSE_TOON\n";

		actions.render_mode_defines["sss_mode_skin"] = "#define SSS_MODE_SKIN\n";
		actions.render_mode_defines["hair_cards"] = "#define HAIR_CARDS\n";
		actions.render_mode_defines["hair_strands"] = "#define HAIR_STRANDS\n";

		actions.render_mode_defines["specular_schlick_ggx"] = "#define SPECULAR_SCHLICK_GGX\n";

		actions.render_mode_defines["specular_toon"] = "#define SPECULAR_TOON\n";
		actions.render_mode_defines["specular_disabled"] = "#define SPECULAR_DISABLED\n";
		actions.render_mode_defines["shadows_disabled"] = "#define SHADOWS_DISABLED\n";
		actions.render_mode_defines["ambient_light_disabled"] = "#define AMBIENT_LIGHT_DISABLED\n";
		actions.render_mode_defines["shadow_to_opacity"] = "#define USE_SHADOW_TO_OPACITY\n";
		actions.render_mode_defines["unshaded"] = "#define MODE_UNSHADED\n";

		bool force_vertex_shading = GLOBAL_GET("rendering/shading/overrides/force_vertex_shading");
		if (!force_vertex_shading) {
			// If forcing vertex shading, this will be defined already.
			actions.render_mode_defines["vertex_lighting"] = "#define USE_VERTEX_LIGHTING\n";
		}

		actions.render_mode_defines["debug_shadow_splits"] = "#define DEBUG_DRAW_PSSM_SPLITS\n";
		actions.render_mode_defines["fog_disabled"] = "#define FOG_DISABLED\n";

		actions.base_texture_binding_index = 1;
		actions.texture_layout_set = RenderForwardClustered::MATERIAL_UNIFORM_SET;
		actions.base_uniform_string = "material.";
		actions.base_varying_index = 14;
		actions.suppress_varying_io = true;

		actions.default_filter = ShaderLanguage::FILTER_LINEAR_MIPMAP;
		actions.default_repeat = ShaderLanguage::REPEAT_ENABLE;
		actions.global_buffer_array_variable = "global_shader_uniforms.data";
		// No raster instance SSBO in RT stages; the offset rides GeometryData.
		actions.instance_uniform_index_variable = "geometries[RT_HIT_GEOMETRY_IDX].instance_uniforms_ofs";

		// Screen and depth textures are plain stand-ins in ray tracing stages (raytracing_custom_globals_inc.glsl), with XR too.
		actions.check_multiview_samplers = false;

		// Intersection stage built-in renames (must match locals in the GLSL template).
		actions.renames["ORIGIN"] = "m_ORIGIN";
		actions.renames["DIRECTION"] = "m_DIRECTION";
		actions.renames["WORLD_ORIGIN"] = "m_WORLD_ORIGIN";
		actions.renames["WORLD_DIRECTION"] = "m_WORLD_DIRECTION";
		actions.renames["T_MIN"] = "m_T_MIN";
		actions.renames["T_MAX"] = "m_T_MAX";
		actions.renames["HIT_UV"] = "m_HIT_UV";
		actions.renames["HIT_NORMAL"] = "m_HIT_NORMAL";
		actions.renames["HIT_TANGENT"] = "m_HIT_TANGENT";
		actions.renames["PREV_POSITION"] = "m_PREV_POSITION";
		actions.renames["AABB_MIN"] = "m_AABB_MIN";
		actions.renames["AABB_MAX"] = "m_AABB_MAX";

		// Stage function rename: bypass _mkid prefix to match the GLSL macro.
		actions.renames["report_intersection"] = "report_intersection";

		compiler.initialize(actions);
	}
	// (No variant is linked yet: the start-up builds hand over in poll_precompiles().)
	_add_listed_materials();

	// Raster shader/material/sampler defaults unused on RT path.
	default_shader = RID();
	default_material = RID();
	default_shader_rd = RID();
	default_shader_sdfgi_rd = RID();
	default_material_shader_ptr = nullptr;
	default_material_uniform_set = RID();

	overdraw_material_shader = RID();
	overdraw_material = RID();
	overdraw_material_shader_ptr = nullptr;
	overdraw_material_uniform_set = RID();

	debug_shadow_splits_material_shader = RID();
	debug_shadow_splits_material = RID();
	debug_shadow_splits_material_shader_ptr = nullptr;
	debug_shadow_splits_material_uniform_set = RID();

	default_vec4_xform_buffer = RID();
	default_vec4_xform_uniform_set = RID();
	shadow_sampler = RID();
}

void SceneShaderRaytracing::set_default_specialization(const ShaderSpecialization &p_specialization) {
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

void SceneShaderRaytracing::enable_advanced_shader_group(bool p_needs_multiview) {
}

bool SceneShaderRaytracing::is_multiview_shader_group_enabled() const {
	return false;
}

bool SceneShaderRaytracing::is_advanced_shader_group_enabled(bool p_multiview) const {
	return false;
}

uint32_t SceneShaderRaytracing::get_pipeline_compilations(RSE::PipelineSource p_source) {
	MutexLock lock(SceneShaderRaytracing::singleton_mutex);
	return pipeline_compilations[p_source];
}

// rendering/pathtracing/path_core 2 (docs/ideas/pt-core-occupancy.md, Form B): the shade kernels. Each hit group the
// wavefront variant's pipeline holds has its closest hit compiled once more, as a compute shader (RT_STAGE_SHADE: the
// hit's built-ins read from the record its extend pass wrote), and two pipelines of it, with the specialization
// constants the raytracing pipeline gives the hit group's camera and bounce records (_build_pipeline_worker()).
bool SceneShaderRaytracing::request_wavefront_kernels(uint32_t p_wf_flags) {
	HashMap<uint32_t, PipelineBundle>::ConstIterator bit = pipeline_bundles.find(p_wf_flags);
	if (bit == pipeline_bundles.end() || !bit->value.pipeline.is_valid() || !bit->value.initial_pipeline_built) {
		return false;
	}
	const PipelineBundle &bundle = bit->value;
	WavefrontKernels **found = wavefront_kernels.getptr(p_wf_flags);
	WavefrontKernels *kernels = found ? *found : nullptr;
	if (kernels != nullptr) {
		if (!kernels->done.is_set()) {
			return false; // Building (for this pipeline or the one before it, which finishes first).
		}
		if (kernels->worker_id != WorkerThreadPool::INVALID_TASK_ID) {
			WorkerThreadPool::get_singleton()->wait_for_task_completion(kernels->worker_id);
			kernels->worker_id = WorkerThreadPool::INVALID_TASK_ID;
			uint32_t built = 0;
			for (const RID &rid : kernels->shaders) {
				built += rid.is_valid() ? 1 : 0;
			}
			print_line(vformat("PT_PIPELINE wavefront kernels variant 0x%x %s: %d hit groups, %d ms", p_wf_flags, kernels->failed ? "failed" : "built", built,
					(int64_t)((OS::get_singleton()->get_ticks_usec() - kernels->start_usec) / 1000)));
		}
		if (kernels->for_pipeline == bundle.pipeline) {
			return !kernels->failed;
		}
		// The variant's pipeline changed (a material's hit group arrived): kernels for its hit groups now.
		_free_wavefront_kernels(kernels);
		wavefront_kernels.erase(p_wf_flags);
	}

	HashMap<uint32_t, VariantCompileContext>::ConstIterator cit = variant_compile_contexts.find(_compile_context_key(p_wf_flags));
	if (cit == variant_compile_contexts.end() || cit->value.ch_base.is_empty()) {
		return false;
	}
	PipelineBundle scratch;
	PipelineBuildTask *task = _make_pipeline_build_task(p_wf_flags, scratch);
	if (task == nullptr) {
		return false;
	}
	kernels = memnew(WavefrontKernels);
	kernels->rt_flags = p_wf_flags;
	kernels->for_pipeline = bundle.pipeline;
	const uint32_t n = task->slots.size();
	kernels->sources.resize(n);
	for (uint32_t i = 0; i < n; i++) {
		const bool in_pipeline = i == 0 || (i < bundle.live_ready_mask.size() && bundle.live_ready_mask[i]);
		if (!in_pipeline) {
			continue;
		}
		String src = i == 0 ? cit->value.ch_base : task->slots[i].ch_src;
		if (src.is_empty()) {
			kernels->failed = true; // In the pipeline but not compilable now: no wavefront for this pipeline.
			continue;
		}
		const int ver = src.find("#version");
		kernels->sources[i] = src.insert(src.find("\n", ver) + 1, "#define RT_STAGE_SHADE 1\n");
	}
	memdelete(task);
	kernels->start_usec = OS::get_singleton()->get_ticks_usec();
	wavefront_kernels.insert(p_wf_flags, kernels);
	if (kernels->failed) {
		kernels->done.set();
		print_line(vformat("PT_PIPELINE wavefront kernels variant 0x%x failed: a hit group of its pipeline has no source", p_wf_flags));
		return false;
	}
	print_line(vformat("PT_PIPELINE wavefront kernels variant 0x%x compiling: %d slots", p_wf_flags, n));
	if (async_compilation_enabled) {
		kernels->worker_id = WorkerThreadPool::get_singleton()->add_native_task(&SceneShaderRaytracing::_build_wavefront_kernels_static, kernels,
				/*high_priority=*/false, "RT Wavefront Kernels");
		return false;
	}
	_build_wavefront_kernels(kernels);
	print_line(vformat("PT_PIPELINE wavefront kernels variant 0x%x %s: %d ms", p_wf_flags, kernels->failed ? "failed" : "built",
			(int64_t)((OS::get_singleton()->get_ticks_usec() - kernels->start_usec) / 1000)));
	return !kernels->failed;
}

void SceneShaderRaytracing::_build_wavefront_kernels_static(void *p_userdata) {
	WavefrontKernels *kernels = static_cast<WavefrontKernels *>(p_userdata);
	if (singleton) {
		singleton->_build_wavefront_kernels(kernels);
	} else {
		kernels->failed = true;
		kernels->done.set();
	}
}

void SceneShaderRaytracing::_build_wavefront_kernels(WavefrontKernels *p_kernels) {
	const uint32_t n = p_kernels->sources.size();
	p_kernels->shaders.resize(n);
	p_kernels->pipelines.resize(n * 2);
	// As the raytracing pipeline's hit groups: the camera's record with the hit stages' bits only, the bounce record
	// with the variant's whole flags and RT_BOUNCE_HIT_GROUP.
	const Vector<RD::PipelineSpecializationConstant> camera_spec = _hit_stage_spec_constants(p_kernels->rt_flags);
	Vector<RD::PipelineSpecializationConstant> bounce_spec;
	{
		RD::PipelineSpecializationConstant sc;
		sc.constant_id = 0;
		sc.type = RD::PIPELINE_SPECIALIZATION_CONSTANT_TYPE_INT;
		sc.int_value = (int)p_kernels->rt_flags;
		bounce_spec.push_back(sc);
		sc = RD::PipelineSpecializationConstant();
		sc.constant_id = RT_BOUNCE_HIT_GROUP_CONSTANT_ID;
		sc.type = RD::PIPELINE_SPECIALIZATION_CONSTANT_TYPE_BOOL;
		sc.bool_value = true;
		bounce_spec.push_back(sc);
	}
	const bool serialize = !parallel_builds;
	SafeFlag failed;
	auto build_slot = [&](uint32_t i) {
		const String &src = p_kernels->sources[i];
		if (src.is_empty() || failed.is_set()) {
			return;
		}
		String error;
		Vector<uint8_t> spirv = _compile_spirv_cached(RD::SHADER_STAGE_COMPUTE, src, &error, serialize);
		if (spirv.is_empty()) {
			_dump_failed_shader(src, vformat("hg%d_v%x_shade", i, p_kernels->rt_flags), error);
			failed.set();
			return;
		}
		Vector<RD::ShaderStageSPIRVData> stages;
		RD::ShaderStageSPIRVData sd;
		sd.shader_stage = RD::SHADER_STAGE_COMPUTE;
		sd.spirv = spirv;
		stages.push_back(sd);
		Vector<uint8_t> binary;
		if (serialize) {
			MutexLock lock(spirv_compile_mutex);
			binary = RD::get_singleton()->shader_compile_binary_from_spirv(stages, vformat("RT_shade_hg%d_v%x", i, p_kernels->rt_flags));
		} else {
			binary = RD::get_singleton()->shader_compile_binary_from_spirv(stages, vformat("RT_shade_hg%d_v%x", i, p_kernels->rt_flags));
		}
		const RID shader = binary.is_empty() ? RID() : RD::get_singleton()->shader_create_from_bytecode(binary);
		if (!shader.is_valid()) {
			failed.set();
			return;
		}
		RD::get_singleton()->set_resource_name(shader, vformat("RT shade kernel [hg=%d, flags=0x%x]", i, p_kernels->rt_flags));
		p_kernels->shaders[i] = shader;
		p_kernels->pipelines[i * 2] = RD::get_singleton()->compute_pipeline_create(shader, camera_spec);
		p_kernels->pipelines[i * 2 + 1] = RD::get_singleton()->compute_pipeline_create(shader, bounce_spec);
		if (!p_kernels->pipelines[i * 2].is_valid() || !p_kernels->pipelines[i * 2 + 1].is_valid()) {
			failed.set();
		}
	};
	rt_parallel_for(n, parallel_builds ? rt_parallel_build_threads() : 1, build_slot);
	p_kernels->failed = failed.is_set();
	p_kernels->done.set();
}

void SceneShaderRaytracing::_free_wavefront_kernels(WavefrontKernels *p_kernels) {
	if (p_kernels->worker_id != WorkerThreadPool::INVALID_TASK_ID) {
		WorkerThreadPool::get_singleton()->wait_for_task_completion(p_kernels->worker_id);
	}
	for (const RID &rid : p_kernels->pipelines) {
		if (rid.is_valid()) {
			RD::get_singleton()->free_rid(rid);
		}
	}
	for (const RID &rid : p_kernels->shaders) {
		if (rid.is_valid()) {
			RD::get_singleton()->free_rid(rid);
		}
	}
	memdelete(p_kernels);
}

void SceneShaderRaytracing::_free_all_wavefront_kernels() {
	for (KeyValue<uint32_t, WavefrontKernels *> &kv : wavefront_kernels) {
		_free_wavefront_kernels(kv.value);
	}
	wavefront_kernels.clear();
}

RID SceneShaderRaytracing::get_wavefront_kernel(uint32_t p_wf_flags, uint32_t p_key) const {
	WavefrontKernels *const *found = wavefront_kernels.getptr(p_wf_flags);
	if (found == nullptr || !(*found)->done.is_set() || (*found)->failed || p_key >= (*found)->pipelines.size()) {
		return RID();
	}
	return (*found)->pipelines[p_key];
}

RID SceneShaderRaytracing::get_wavefront_kernel_shader(uint32_t p_wf_flags, uint32_t p_slot) const {
	WavefrontKernels *const *found = wavefront_kernels.getptr(p_wf_flags);
	if (found == nullptr || !(*found)->done.is_set() || (*found)->failed || p_slot >= (*found)->shaders.size()) {
		return RID();
	}
	return (*found)->shaders[p_slot];
}

uint32_t SceneShaderRaytracing::get_wavefront_kernel_slots(uint32_t p_wf_flags) const {
	WavefrontKernels *const *found = wavefront_kernels.getptr(p_wf_flags);
	return found == nullptr || !(*found)->done.is_set() || (*found)->failed ? 0 : (*found)->shaders.size();
}
