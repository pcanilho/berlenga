/**************************************************************************/
/*  shader_rd.cpp                                                         */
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

#include "shader_rd.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/object/worker_thread_pool.h"
#include "core/os/os.h"
#include "core/os/thread.h"
#include "core/string/string_builder.h"
#include "core/templates/hash_set.h"
#include "core/version.h"
#include "servers/rendering/rendering_perf_features.h"
#include "servers/rendering/rendering_shader_container.h"
#include "servers/rendering/shader_include_db.h"
#include "servers/rendering/shader_project_list.h"

#include <cstring>

#define ENABLE_SHADER_CACHE 1

void ShaderRD::_add_stage(const char *p_code, StageType p_stage_type) {
	setup_stage_sources[p_stage_type] = p_code;
	Vector<String> lines = String(p_code).split("\n");

	String text;

	int line_count = lines.size();
	for (int i = 0; i < line_count; i++) {
		const String &l = lines[i];
		bool push_chunk = false;

		StageTemplate::Chunk chunk;

		if (l.begins_with("#VERSION_DEFINES")) {
			chunk.type = StageTemplate::Chunk::TYPE_VERSION_DEFINES;
			push_chunk = true;
		} else if (l.begins_with("#GLOBALS")) {
			switch (p_stage_type) {
				case STAGE_TYPE_VERTEX:
					chunk.type = StageTemplate::Chunk::TYPE_VERTEX_GLOBALS;
					break;
				case STAGE_TYPE_FRAGMENT:
					chunk.type = StageTemplate::Chunk::TYPE_FRAGMENT_GLOBALS;
					break;
				case STAGE_TYPE_COMPUTE:
					chunk.type = StageTemplate::Chunk::TYPE_COMPUTE_GLOBALS;
					break;
				case STAGE_TYPE_RAYGEN:
					chunk.type = StageTemplate::Chunk::TYPE_RAYGEN_GLOBALS;
					break;
				case STAGE_TYPE_ANY_HIT:
					chunk.type = StageTemplate::Chunk::TYPE_ANY_HIT_GLOBALS;
					break;
				case STAGE_TYPE_CLOSEST_HIT:
					chunk.type = StageTemplate::Chunk::TYPE_CLOSEST_HIT_GLOBALS;
					break;
				case STAGE_TYPE_MISS:
					chunk.type = StageTemplate::Chunk::TYPE_MISS_GLOBALS;
					break;
				case STAGE_TYPE_INTERSECTION:
					chunk.type = StageTemplate::Chunk::TYPE_INTERSECTION_GLOBALS;
					break;
				default: {
				}
			}

			push_chunk = true;
		} else if (l.begins_with("#MATERIAL_UNIFORMS")) {
			chunk.type = StageTemplate::Chunk::TYPE_MATERIAL_UNIFORMS;
			push_chunk = true;
		} else if (l.begins_with("#CODE")) {
			chunk.type = StageTemplate::Chunk::TYPE_CODE;
			push_chunk = true;
			chunk.code = l.replace_first("#CODE", String()).remove_char(':').strip_edges().to_upper();
		} else if (l.begins_with("#include ")) {
			String include_file = l.replace("#include ", "").strip_edges();
			if (include_file[0] == '"') {
				int end_pos = include_file.find_char('"', 1);
				if (end_pos >= 0) {
					include_file = include_file.substr(1, end_pos - 1);

					String include_code = ShaderIncludeDB::get_built_in_include_file(include_file);
					if (!include_code.is_empty()) {
						// Add these lines into our parse list so we parse them as well.
						Vector<String> include_lines = include_code.split("\n");

						for (int j = include_lines.size() - 1; j >= 0; j--) {
							lines.insert(i + 1, include_lines[j]);
						}

						line_count = lines.size();
					} else {
						// Add it in as is.
						text += l + "\n";
					}
				} else {
					// Add it in as is.
					text += l + "\n";
				}
			} else {
				// Add it in as is.
				text += l + "\n";
			}
		} else {
			text += l + "\n";
		}

		if (push_chunk) {
			if (!text.is_empty()) {
				StageTemplate::Chunk text_chunk;
				text_chunk.type = StageTemplate::Chunk::TYPE_TEXT;
				text_chunk.text = text.utf8();
				stage_templates[p_stage_type].chunks.push_back(text_chunk);
				text = String();
			}
			stage_templates[p_stage_type].chunks.push_back(chunk);
		}
	}

	if (!text.is_empty()) {
		StageTemplate::Chunk text_chunk;
		text_chunk.type = StageTemplate::Chunk::TYPE_TEXT;
		text_chunk.text = text.utf8();
		stage_templates[p_stage_type].chunks.push_back(text_chunk);
		text = String();
	}
}

void ShaderRD::setup(const char *p_vertex_code, const char *p_fragment_code, const char *p_compute_code, const char *p_name) {
	name = p_name;

	if (p_compute_code) {
		_add_stage(p_compute_code, STAGE_TYPE_COMPUTE);
		pipeline_type = RD::PIPELINE_TYPE_COMPUTE;
	} else {
		pipeline_type = RD::PIPELINE_TYPE_RASTERIZATION;
		if (p_vertex_code) {
			_add_stage(p_vertex_code, STAGE_TYPE_VERTEX);
		}
		if (p_fragment_code) {
			_add_stage(p_fragment_code, STAGE_TYPE_FRAGMENT);
		}
	}

	StringBuilder tohash;
	tohash.append("[GodotVersionNumber]");
	tohash.append(GODOT_VERSION_NUMBER);
	tohash.append("[GodotVersionHash]");
	tohash.append(GODOT_VERSION_HASH);
	tohash.append("[ContainerVersion]");
	tohash.append(itos(RenderingShaderContainer::CONTAINER_VERSION));
	tohash.append("[Vertex]");
	tohash.append(p_vertex_code ? p_vertex_code : "");
	tohash.append("[Fragment]");
	tohash.append(p_fragment_code ? p_fragment_code : "");
	tohash.append("[Compute]");
	tohash.append(p_compute_code ? p_compute_code : "");
	tohash.append("[DebugInfo]");
	tohash.append(Engine::get_singleton()->is_generate_spirv_debug_info_enabled() ? "1" : "0");

	base_sha256 = tohash.as_string().sha256_text();
}

void ShaderRD::setup_raytracing(const char *p_raygen_code, const char *p_any_hit_code, const char *p_closest_hit_code, const char *p_miss_code, const char *p_intersection_code, const char *p_name, const char *p_callable_code) {
	name = p_name;

	pipeline_type = RD::PIPELINE_TYPE_RAYTRACING;
	if (p_raygen_code) {
		_add_stage(p_raygen_code, STAGE_TYPE_RAYGEN);
	}
	if (p_any_hit_code) {
		_add_stage(p_any_hit_code, STAGE_TYPE_ANY_HIT);
	}
	if (p_closest_hit_code) {
		_add_stage(p_closest_hit_code, STAGE_TYPE_CLOSEST_HIT);
	}
	if (p_miss_code) {
		_add_stage(p_miss_code, STAGE_TYPE_MISS);
	}
	if (p_intersection_code) {
		_add_stage(p_intersection_code, STAGE_TYPE_INTERSECTION);
	}
	if (p_callable_code) {
		_add_stage(p_callable_code, STAGE_TYPE_CALLABLE);
	}

	StringBuilder tohash;
	tohash.append("[GodotVersionNumber]");
	tohash.append(GODOT_VERSION_NUMBER);
	tohash.append("[GodotVersionHash]");
	tohash.append(GODOT_VERSION_HASH);
	tohash.append("[ContainerVersion]");
	tohash.append(itos(RenderingShaderContainer::CONTAINER_VERSION));
	tohash.append("[Raygen]");
	tohash.append(p_raygen_code ? p_raygen_code : "");
	tohash.append("[AnyHit]");
	tohash.append(p_any_hit_code ? p_any_hit_code : "");
	tohash.append("[ClosestHit]");
	tohash.append(p_closest_hit_code ? p_closest_hit_code : "");
	tohash.append("[Miss]");
	tohash.append(p_miss_code ? p_miss_code : "");
	tohash.append("[Intersection]");
	tohash.append(p_intersection_code ? p_intersection_code : "");
	if (p_callable_code) {
		// Only shaders that have one: the others' cache keys stay as they were.
		tohash.append("[Callable]");
		tohash.append(p_callable_code);
	}
	tohash.append("[DebugInfo]");
	tohash.append(Engine::get_singleton()->is_generate_spirv_debug_info_enabled() ? "1" : "0");

	base_sha256 = tohash.as_string().sha256_text();
}

RID ShaderRD::version_create(bool p_embedded) {
	//initialize() was never called
	ERR_FAIL_COND_V(group_to_variant_map.is_empty(), RID());

	Version version;
	version.dirty = true;
	version.valid = false;
	version.initialize_needed = true;
	version.embedded = p_embedded;
	version.variants.clear();
	version.variant_data.clear();

	version.mutex = memnew(Mutex);
	RID rid;
	{
		MutexLock lock(versions_mutex); // A walk over the versions never meets one half made.
		rid = version_owner.make_rid(version);
		version_mutexes.insert(rid, version.mutex);
	}

	if (p_embedded) {
		MutexLock lock(shader_versions_embedded_set_mutex);
		shader_versions_embedded_set.insert({ this, rid });
	}

	return rid;
}

void ShaderRD::_initialize_version(Version *p_version) {
	_clear_version(p_version);

	p_version->valid = false;
	p_version->dirty = false;

	p_version->variants.resize_initialized(variant_defines.size());
	p_version->variant_data.resize(variant_defines.size());
	p_version->variant_recompiled.resize_initialized(variant_defines.size());
	p_version->group_compilation_tasks.resize_initialized(group_enabled.size());
	p_version->group_loaded_from_cache.resize_initialized(group_enabled.size());
}

void ShaderRD::_clear_version(Version *p_version) {
	_compile_ensure_finished(p_version);

	// Clear versions if they exist.
	if (!p_version->variants.is_empty()) {
		for (int i = 0; i < variant_defines.size(); i++) {
			if (p_version->variants[i].is_valid()) {
				RD::get_singleton()->free_rid(p_version->variants[i]);
			}
		}

		p_version->variants.clear();
		p_version->variant_data.clear();
	}
}

void ShaderRD::_build_variant_code(StringBuilder &builder, uint32_t p_variant, const Version *p_version, const StageTemplate &p_template, const char *p_stage_defines) {
	for (const StageTemplate::Chunk &chunk : p_template.chunks) {
		switch (chunk.type) {
			case StageTemplate::Chunk::TYPE_VERSION_DEFINES: {
				builder.append("\n"); //make sure defines begin at newline
				if (p_stage_defines) {
					builder.append(p_stage_defines);
				}
				builder.append(general_defines.get_data());
				builder.append(variant_defines[p_variant].text.get_data());
				for (int j = 0; j < p_version->custom_defines.size(); j++) {
					builder.append(p_version->custom_defines[j].get_data());
				}
				builder.append("\n"); //make sure defines begin at newline
				if (p_version->uniforms.size()) {
					builder.append("#define MATERIAL_UNIFORMS_USED\n");
				}
				for (const KeyValue<StringName, CharString> &E : p_version->code_sections) {
					builder.append(String("#define ") + String(E.key) + "_CODE_USED\n");
				}
				builder.append(_driver_define(OS::get_singleton()->get_current_rendering_driver_name()));
				builder.append("#define samplerExternalOES sampler2D\n");
				builder.append("#define textureExternalOES texture2D\n");
			} break;
			case StageTemplate::Chunk::TYPE_MATERIAL_UNIFORMS: {
				builder.append(p_version->uniforms.get_data()); //uniforms (same for vertex and fragment)
			} break;
			case StageTemplate::Chunk::TYPE_VERTEX_GLOBALS: {
				builder.append(p_version->vertex_globals.get_data()); // vertex globals
			} break;
			case StageTemplate::Chunk::TYPE_FRAGMENT_GLOBALS: {
				builder.append(p_version->fragment_globals.get_data()); // fragment globals
			} break;
			case StageTemplate::Chunk::TYPE_COMPUTE_GLOBALS: {
				builder.append(p_version->compute_globals.get_data()); // compute globals
			} break;
			case StageTemplate::Chunk::TYPE_RAYGEN_GLOBALS: {
				builder.append(p_version->raygen_globals.get_data()); // raygen globals
			} break;
			case StageTemplate::Chunk::TYPE_ANY_HIT_GLOBALS: {
				builder.append(p_version->any_hit_globals.get_data()); // any_hit globals
			} break;
			case StageTemplate::Chunk::TYPE_CLOSEST_HIT_GLOBALS: {
				builder.append(p_version->closest_hit_globals.get_data()); // closest_hit globals
			} break;
			case StageTemplate::Chunk::TYPE_MISS_GLOBALS: {
				builder.append(p_version->miss_globals.get_data()); // miss globals
			} break;
			case StageTemplate::Chunk::TYPE_INTERSECTION_GLOBALS: {
				builder.append(p_version->intersection_globals.get_data()); // intersection globals
			} break;
			case StageTemplate::Chunk::TYPE_CODE: {
				if (p_version->code_sections.has(chunk.code)) {
					builder.append(p_version->code_sections[chunk.code].get_data());
				}
			} break;
			case StageTemplate::Chunk::TYPE_TEXT: {
				builder.append(chunk.text.get_data());
			} break;
		}
	}
}

Vector<String> ShaderRD::_build_variant_stage_sources(uint32_t p_variant, CompileData p_data, bool p_even_if_disabled) {
	if (!variants_enabled[p_variant] && !p_even_if_disabled) {
		return Vector<String>(); // Variant is disabled, return.
	}

	Vector<String> stage_sources;
	stage_sources.resize(RD::SHADER_STAGE_MAX);

	if (pipeline_type == RD::PIPELINE_TYPE_COMPUTE) {
		// Compute stage.
		StringBuilder builder;
		_build_variant_code(builder, p_variant, p_data.version, stage_templates[STAGE_TYPE_COMPUTE]);
		stage_sources.write[RD::SHADER_STAGE_COMPUTE] = builder.as_string();
	} else if (pipeline_type == RD::PIPELINE_TYPE_RAYTRACING) {
		if (!stage_templates[STAGE_TYPE_RAYGEN].chunks.is_empty()) {
			// Raygen stage.
			StringBuilder builder;
			_build_variant_code(builder, p_variant, p_data.version, stage_templates[STAGE_TYPE_RAYGEN]);
			stage_sources.write[RD::SHADER_STAGE_RAYGEN] = builder.as_string();
		}

		if (!stage_templates[STAGE_TYPE_ANY_HIT].chunks.is_empty()) {
			// Any hit stage.
			StringBuilder builder;
			_build_variant_code(builder, p_variant, p_data.version, stage_templates[STAGE_TYPE_ANY_HIT]);
			stage_sources.write[RD::SHADER_STAGE_ANY_HIT] = builder.as_string();
		}

		if (!stage_templates[STAGE_TYPE_CLOSEST_HIT].chunks.is_empty()) {
			// Closest hit stage.
			StringBuilder builder;
			_build_variant_code(builder, p_variant, p_data.version, stage_templates[STAGE_TYPE_CLOSEST_HIT]);
			stage_sources.write[RD::SHADER_STAGE_CLOSEST_HIT] = builder.as_string();
		}

		if (!stage_templates[STAGE_TYPE_MISS].chunks.is_empty()) {
			// Miss stage.
			StringBuilder builder;
			_build_variant_code(builder, p_variant, p_data.version, stage_templates[STAGE_TYPE_MISS]);
			stage_sources.write[RD::SHADER_STAGE_MISS] = builder.as_string();
		}

		if (!stage_templates[STAGE_TYPE_INTERSECTION].chunks.is_empty()) {
			// Intersection stage.
			StringBuilder builder;
			_build_variant_code(builder, p_variant, p_data.version, stage_templates[STAGE_TYPE_INTERSECTION]);
			stage_sources.write[RD::SHADER_STAGE_INTERSECTION] = builder.as_string();
		}

		if (!stage_templates[STAGE_TYPE_CALLABLE].chunks.is_empty()) {
			// Callable stage.
			StringBuilder builder;
			_build_variant_code(builder, p_variant, p_data.version, stage_templates[STAGE_TYPE_CALLABLE]);
			stage_sources.write[RD::SHADER_STAGE_CALLABLE] = builder.as_string();
		}
	} else if (_is_mesh_variant(p_variant)) {
		// Mesh shading variant: the task and mesh stages are both built from the vertex template, which selects its
		// part with MESH_SHADING_TASK or MESH_SHADING_MESH (docs/ideas/raster-mesh-shader-clusters.md).
		{
			StringBuilder builder;
			_build_variant_code(builder, p_variant, p_data.version, stage_templates[STAGE_TYPE_VERTEX], "#extension GL_EXT_mesh_shader : require\n#define MESH_SHADING_TASK\n");
			stage_sources.write[RD::SHADER_STAGE_TASK] = builder.as_string();
		}
		{
			StringBuilder builder;
			_build_variant_code(builder, p_variant, p_data.version, stage_templates[STAGE_TYPE_VERTEX], "#extension GL_EXT_mesh_shader : require\n#define MESH_SHADING_MESH\n");
			stage_sources.write[RD::SHADER_STAGE_MESH] = _mesh_stage_from_vertex(builder.as_string());
		}
		{
			StringBuilder builder;
			_build_variant_code(builder, p_variant, p_data.version, stage_templates[STAGE_TYPE_FRAGMENT]);
			stage_sources.write[RD::SHADER_STAGE_FRAGMENT] = builder.as_string();
		}
	} else {
		{
			// Vertex stage.
			StringBuilder builder;
			_build_variant_code(builder, p_variant, p_data.version, stage_templates[STAGE_TYPE_VERTEX]);
			stage_sources.write[RD::SHADER_STAGE_VERTEX] = builder.as_string();
		}

		{
			// Fragment stage.
			StringBuilder builder;
			_build_variant_code(builder, p_variant, p_data.version, stage_templates[STAGE_TYPE_FRAGMENT]);
			stage_sources.write[RD::SHADER_STAGE_FRAGMENT] = builder.as_string();
		}
	}

	return stage_sources;
}

bool ShaderRD::_is_mesh_variant(uint32_t p_variant) const {
	return pipeline_type == RD::PIPELINE_TYPE_RASTERIZATION && strstr(variant_defines[p_variant].text.get_data(), "#define USE_MESH_SHADING") != nullptr;
}

// Turns a vertex stage into the body of a mesh stage. Every stage input declaration
// "layout(location = N) in T name;" becomes the plain global "T name;", which the mesh stage fills per vertex; every
// output "layout(location = N) [flat] out T name[K];" becomes the per-vertex array "name_mesh_out[]" next to a global
// "T name[K];" the vertex code keeps writing. mesh_store_varyings(v), declared by the template and defined here, copies
// the globals declared in this variant (declarations sit inside #ifdefs) into slot v.
String ShaderRD::_mesh_stage_from_vertex(const String &p_vertex_source) {
	Vector<String> lines = p_vertex_source.split("\n");
	LocalVector<int> locations;
	// Declarations behind the Forward+ vertex macros (scene_forward_clustered.glsl: VS_IN(location, type, name),
	// VS_OUT(...), VS_OUT_FLAT(...)) are spelled out first, so the loop below treats them like written ones.
	for (int i = 0; i < lines.size(); i++) {
		const String l = lines[i].strip_edges();
		const char *macros[3][2] = { { "VS_IN(", "in" }, { "VS_OUT(", "out" }, { "VS_OUT_FLAT(", "flat out" } };
		for (const auto &m : macros) {
			if (!l.begins_with(m[0]) || !l.ends_with(")")) {
				continue;
			}
			const String args = l.substr(strlen(m[0]), l.length() - strlen(m[0]) - 1);
			const Vector<String> parts = args.split(",");
			if (parts.size() == 3) {
				lines.write[i] = "layout(location = " + parts[0].strip_edges() + ") " + m[1] + " " + parts[1].strip_edges() + " " + parts[2].strip_edges() + ";";
			}
			break;
		}
	}
	for (int i = 0; i < lines.size(); i++) {
		const String l = lines[i].strip_edges();
		if (!l.begins_with("layout(location") || !l.ends_with(";")) {
			continue;
		}
		const int close = l.find_char(')');
		const int eq = l.find_char('=');
		if (close < 0 || eq < 0 || eq > close) {
			continue;
		}
		const int location = l.substr(eq + 1, close - eq - 1).strip_edges().to_int();
		Vector<String> tokens = l.substr(close + 1, l.length() - close - 2).split(" ", false);
		bool is_in = false;
		bool is_out = false;
		String qualifiers;
		Vector<String> rest;
		for (const String &t : tokens) {
			if (t == "in") {
				is_in = true;
			} else if (t == "out") {
				is_out = true;
			} else if (t == "flat" || t == "smooth" || t == "noperspective" || t == "centroid") {
				qualifiers += t + " ";
			} else {
				rest.push_back(t);
			}
		}
		if ((!is_in && !is_out) || rest.size() < 2) {
			continue;
		}
		String name = rest[rest.size() - 1];
		String array;
		const int bracket = name.find_char('[');
		if (bracket >= 0) {
			array = name.substr(bracket);
			name = name.substr(0, bracket);
		}
		String type;
		for (int j = 0; j < rest.size() - 1; j++) {
			type += rest[j] + " ";
		}
		if (is_in) {
			lines.write[i] = type + name + array + ";";
			continue;
		}
		lines.write[i] = "layout(location = " + itos(location) + ") " + qualifiers + "out " + type + name + "_mesh_out[]" + array + ";\n" + type + name + array + ";\n#define MESH_STORE_VARYING_" + itos(location) + "(v) " + name + "_mesh_out[v] = " + name + ";";
		if (!locations.has(location)) {
			locations.push_back(location);
		}
	}
	// Clip distances (single-pass shadow cascades clip each cascade to its atlas rectangle): the vertex stage's
	// "out float gl_ClipDistance[N];" becomes a global the vertex code writes and defines MESH_CLIP_DISTANCES, which
	// gives the mesh stage's per-vertex block (scene_forward_clustered_mesh_fetch_inc.glsl) the member; mesh_store_varyings()
	// copies it.
	int clip_distances = 0;
	for (int i = 0; i < lines.size(); i++) {
		const String l = lines[i].strip_edges();
		if (l.begins_with("out float gl_ClipDistance[") && l.ends_with("];")) {
			clip_distances = l.get_slicec('[', 1).get_slicec(']', 0).to_int();
			// Where the declaration survives the preprocessor, MESH_CLIP_DISTANCES sizes the block member too.
			lines.write[i] = "float mesh_gl_clip_distance[" + itos(clip_distances) + "];\n#define MESH_CLIP_DISTANCES " + itos(clip_distances);
		}
	}
	// Vertex built-ins the mesh stage lacks become globals (a #define cannot do it: it would also rename the
	// gl_MeshVerticesEXT[v].gl_Position member the mesh stage writes).
	static const char *builtins[][2] = {
		{ "gl_ClipDistance", "mesh_gl_clip_distance" },
		{ "gl_Position", "mesh_gl_position" },
		{ "gl_PointSize", "mesh_gl_point_size" },
		{ "gl_VertexIndex", "int(mesh_vertex_index)" },
		{ "gl_InstanceIndex", "int(mesh_instance_offset)" },
	};
	for (int i = 0; i < lines.size(); i++) {
		String l = lines[i];
		if (l.find("gl_") < 0) {
			continue;
		}
		for (const auto &b : builtins) {
			const String from = b[0];
			int at = l.find(from);
			while (at >= 0) {
				const int end = at + from.length();
				// A member access, or the declaration of a built-in block's member (gl_MeshPerVertexEXT).
				const bool member = (at > 0 && l[at - 1] == '.') || l.substr(0, at).strip_edges().ends_with("vec4") || l.substr(0, at).strip_edges().ends_with("float");
				const bool longer = end < l.length() && (is_ascii_identifier_char(l[end]));
				if (member || longer) {
					at = l.find(from, end);
					continue;
				}
				l = l.substr(0, at) + b[1] + l.substr(end);
				at = l.find(from, at + String(b[1]).length());
			}
		}
		lines.write[i] = l;
	}

	String store = "\nvoid mesh_store_varyings(uint v) {\n";
	for (int location : locations) {
		store += "#ifdef MESH_STORE_VARYING_" + itos(location) + "\n\tMESH_STORE_VARYING_" + itos(location) + "(v);\n#endif\n";
	}
	if (clip_distances > 0) {
		store += "#ifdef MESH_CLIP_DISTANCES\n\tfor (int c = 0; c < MESH_CLIP_DISTANCES; c++) {\n\t\tgl_MeshVerticesEXT[v].gl_ClipDistance[c] = mesh_gl_clip_distance[c];\n\t}\n#endif\n";
	}
	store += "}\n";
	return String("\n").join(lines) + store;
}

void ShaderRD::_compile_variant(uint32_t p_variant, CompileData p_data) {
	uint32_t variant = group_to_variant_map[p_data.group][p_variant];
	if (!variants_enabled[variant]) {
		return; // Variant is disabled, return.
	}

	Vector<uint8_t> shader_data;
	String shared_key;
	if (!p_data.sha1.is_empty()) {
		shared_key = p_data.sha1 + ":" + itos(variant);
		if (!_compile_variant_shared(variant, p_data, shared_key, shader_data)) {
			shader_data.clear();
		}
	}

	if (shader_data.is_empty()) {
		// SHADER_COMPILE_LOG=1 in the environment: one line per variant compiled from source, with the time glslang took
		// (GLSL to SPIR-V), the source and SPIR-V sizes, and the time to make the driver's binary from it.
		static const bool compile_log = OS::get_singleton()->has_environment("SHADER_COMPILE_LOG");
		const uint64_t log_t0 = compile_log ? OS::get_singleton()->get_ticks_usec() : 0;
		perf_feature_add(PERF_SHADER_VARIANTS_COMPILED, 1);
		{
			// Its own code, without the shader file's: what tells a sea from a wall in a list of scene shaders.
			const Version *version = p_data.version;
			int64_t code_size = version->uniforms.length() + version->vertex_globals.length() + version->fragment_globals.length() + version->compute_globals.length();
			for (const KeyValue<StringName, CharString> &E : version->code_sections) {
				code_size += E.value.length();
			}
			ShaderProjectList::add_compiled(name, p_data.group, p_data.sha1, code_size);
		}
		Vector<String> variant_stage_sources = _build_variant_stage_sources(variant, p_data);
		Vector<RD::ShaderStageSPIRVData> variant_stages = compile_stages(variant_stage_sources, dynamic_buffers, raster_set_layouts);
		const uint64_t log_t1 = compile_log ? OS::get_singleton()->get_ticks_usec() : 0;
		if (!variant_stages.is_empty()) {
			shader_data = RD::get_singleton()->shader_compile_binary_from_spirv(variant_stages, name + ":" + itos(variant));
		}
		if (compile_log) {
			int64_t source_bytes = 0;
			for (const String &source : variant_stage_sources) {
				source_bytes += source.length();
			}
			int64_t spirv_bytes = 0;
			for (const RD::ShaderStageSPIRVData &stage : variant_stages) {
				spirv_bytes += stage.spirv.size();
			}
			print_line(vformat("SHADER_COMPILE %s variant %d group %d glslang_ms %.1f binary_ms %.1f source_kb %d spirv_kb %d", name, int(variant), int(p_data.group), (log_t1 - log_t0) / 1000.0, (OS::get_singleton()->get_ticks_usec() - log_t1) / 1000.0, source_bytes / 1024, spirv_bytes / 1024));
		}
		if (!shared_key.is_empty()) {
			// Publish even on failure, so other versions waiting on this key compile on their own.
			_compile_variant_publish(shared_key, shader_data);
		}
		ERR_FAIL_COND(variant_stages.is_empty());
		ERR_FAIL_COND(shader_data.is_empty());
	}

	{
		p_data.version->variants.write[variant] = RD::get_singleton()->shader_create_from_bytecode_with_samplers(shader_data, p_data.version->variants[variant], immutable_samplers);
		p_data.version->variant_data.write[variant] = shader_data;
		if (p_data.version->variants[variant].is_valid()) {
			RD::get_singleton()->set_resource_name(p_data.version->variants[variant], name + ":" + itos(variant));
		}
	}
}

// Returns true with the bytes when another version with identical code already compiled this
// variant. Returns false when the caller must compile it (and then publish the result). A caller
// only waits on a variant whose compile is already running on another thread, and that compile
// waits on nothing, so the wait cannot deadlock the worker pool.
bool ShaderRD::_compile_variant_shared(uint32_t p_variant, const CompileData &p_data, const String &p_key, Vector<uint8_t> &r_bytes) {
	MutexLock lock(shared_variants_mutex);
	SharedVariant *shared = shared_variants.getptr(p_key);
	if (shared == nullptr) {
		shared_variants.insert(p_key, SharedVariant());
		return false;
	}
	while (!shared->done) {
		shared_variants_cond.wait(lock);
		shared = shared_variants.getptr(p_key);
		if (shared == nullptr) {
			return false;
		}
	}
	r_bytes = shared->bytes;
	return !r_bytes.is_empty();
}

void ShaderRD::_compile_variant_publish(const String &p_key, const Vector<uint8_t> &p_bytes) {
	{
		MutexLock lock(shared_variants_mutex);
		SharedVariant &shared = shared_variants[p_key];
		shared.bytes = p_bytes;
		shared.done = true;
	}
	shared_variants_cond.notify_all();
}

String ShaderRD::_setting_define_line(const SettingDefine &p_define, const Variant &p_value) {
	// The setting's name makes the line one of a kind, so _for_export() finds it in a whole source.
	return "\n" + p_define.define(p_value) + " // " + p_define.setting + "\n";
}

String ShaderRD::setting_define(const String &p_setting, SettingDefineFunc p_define) {
	SettingDefine setting_define;
	setting_define.setting = p_setting;
	setting_define.define = p_define;
	setting_define.line = _setting_define_line(setting_define, GLOBAL_GET(p_setting));
	setting_define.export_line = setting_define.line;
	for (const SettingDefine &E : setting_defines) {
		if (E.line == setting_define.line) {
			// Another shader's. One setting can't switch two different defines off: their lines would read the same.
			ERR_FAIL_COND_V(E.define != p_define, E.line);
			return E.line;
		}
	}
	setting_defines.push_back(setting_define);
	return setting_define.line;
}

String ShaderRD::device_define(const String &p_define) {
	const String line = "\n#define " + p_define + "\n";
	if (!device_defines.has(line)) {
		device_defines.push_back(line);
	}
	return line;
}

Vector<String> ShaderRD::get_define_settings() {
	Vector<String> settings;
	for (const SettingDefine &E : setting_defines) {
		if (!settings.has(E.setting)) {
			settings.push_back(E.setting);
		}
	}
	return settings;
}

String ShaderRD::_driver_define(const String &p_driver) {
	return "#define RENDER_DRIVER_" + p_driver.to_upper() + "\n";
}

void ShaderRD::set_export_settings(const HashMap<String, Variant> &p_values, const String &p_driver) {
	export_driver = p_driver;
	for (SettingDefine &E : setting_defines) {
		const Variant *value = p_values.getptr(E.setting);
		E.export_line = value ? _setting_define_line(E, *value) : E.line;
	}
}

String ShaderRD::_for_export(const String &p_text) {
	String text = p_text;
	for (const SettingDefine &E : setting_defines) {
		if (E.export_line != E.line) {
			text = text.replace(E.line, E.export_line);
		}
	}
	for (const String &line : device_defines) {
		text = text.replace(line, String());
	}
	return text;
}

Vector<String> ShaderRD::version_build_variant_stage_sources(RID p_version, int p_variant, bool p_for_export) {
	Version *version = version_owner.get_or_null(p_version);
	ERR_FAIL_NULL_V(version, Vector<String>());

	// A version not compiled yet stays so (dirty): marked as compiled here, it would never compile for this launch.
	CompileData compile_data;
	compile_data.version = version;
	compile_data.group = variant_to_group[p_variant];
	Vector<String> sources = _build_variant_stage_sources(p_variant, compile_data, p_for_export); // The baker also takes some that are disabled here.
	if (p_for_export) {
		for (String &source : sources) {
			source = _for_export(source);
			if (!export_driver.is_empty()) {
				source = source.replace(_driver_define(OS::get_singleton()->get_current_rendering_driver_name()), _driver_define(export_driver));
			}
		}
	}
	return sources;
}

RenderingServerTypes::ShaderNativeSourceCode ShaderRD::version_get_native_source_code(RID p_version) {
	Version *version = version_owner.get_or_null(p_version);
	RenderingServerTypes::ShaderNativeSourceCode source_code;
	ERR_FAIL_NULL_V(version, source_code);

	MutexLock lock(*version->mutex);

	source_code.versions.resize(variant_defines.size());

	for (int i = 0; i < source_code.versions.size(); i++) {
		if (pipeline_type == RD::PIPELINE_TYPE_RASTERIZATION) {
			// Vertex stage.

			StringBuilder builder;
			_build_variant_code(builder, i, version, stage_templates[STAGE_TYPE_VERTEX]);

			RenderingServerTypes::ShaderNativeSourceCode::Version::Stage stage;
			stage.name = "vertex";
			stage.code = builder.as_string();

			source_code.versions.write[i].stages.push_back(stage);
		}

		if (pipeline_type == RD::PIPELINE_TYPE_RASTERIZATION) {
			// Fragment stage.

			StringBuilder builder;
			_build_variant_code(builder, i, version, stage_templates[STAGE_TYPE_FRAGMENT]);

			RenderingServerTypes::ShaderNativeSourceCode::Version::Stage stage;
			stage.name = "fragment";
			stage.code = builder.as_string();

			source_code.versions.write[i].stages.push_back(stage);
		}

		if (pipeline_type == RD::PIPELINE_TYPE_COMPUTE) {
			// Compute stage.

			StringBuilder builder;
			_build_variant_code(builder, i, version, stage_templates[STAGE_TYPE_COMPUTE]);

			RenderingServerTypes::ShaderNativeSourceCode::Version::Stage stage;
			stage.name = "compute";
			stage.code = builder.as_string();

			source_code.versions.write[i].stages.push_back(stage);
		}

		if (pipeline_type == RD::PIPELINE_TYPE_RAYTRACING) {
			// Raygen stage.

			StringBuilder builder;
			_build_variant_code(builder, i, version, stage_templates[STAGE_TYPE_RAYGEN]);

			RenderingServerTypes::ShaderNativeSourceCode::Version::Stage stage;
			stage.name = "raygen";
			stage.code = builder.as_string();

			source_code.versions.write[i].stages.push_back(stage);
		}
		if (pipeline_type == RD::PIPELINE_TYPE_RAYTRACING) {
			// Any hit stage.

			StringBuilder builder;
			_build_variant_code(builder, i, version, stage_templates[STAGE_TYPE_ANY_HIT]);

			RenderingServerTypes::ShaderNativeSourceCode::Version::Stage stage;
			stage.name = "any_hit";
			stage.code = builder.as_string();

			source_code.versions.write[i].stages.push_back(stage);
		}
		if (pipeline_type == RD::PIPELINE_TYPE_RAYTRACING) {
			// Closest hit stage.

			StringBuilder builder;
			_build_variant_code(builder, i, version, stage_templates[STAGE_TYPE_CLOSEST_HIT]);

			RenderingServerTypes::ShaderNativeSourceCode::Version::Stage stage;
			stage.name = "closest_hit";
			stage.code = builder.as_string();

			source_code.versions.write[i].stages.push_back(stage);
		}
		if (pipeline_type == RD::PIPELINE_TYPE_RAYTRACING) {
			// Miss stage.

			StringBuilder builder;
			_build_variant_code(builder, i, version, stage_templates[STAGE_TYPE_MISS]);

			RenderingServerTypes::ShaderNativeSourceCode::Version::Stage stage;
			stage.name = "miss";
			stage.code = builder.as_string();

			source_code.versions.write[i].stages.push_back(stage);
		}
		if (pipeline_type == RD::PIPELINE_TYPE_RAYTRACING) {
			// Intersection stage.

			StringBuilder builder;
			_build_variant_code(builder, i, version, stage_templates[STAGE_TYPE_INTERSECTION]);

			RenderingServerTypes::ShaderNativeSourceCode::Version::Stage stage;
			stage.name = "intersection";
			stage.code = builder.as_string();

			source_code.versions.write[i].stages.push_back(stage);
		}
		if (pipeline_type == RD::PIPELINE_TYPE_RAYTRACING && !stage_templates[STAGE_TYPE_CALLABLE].chunks.is_empty()) {
			// Callable stage.

			StringBuilder builder;
			_build_variant_code(builder, i, version, stage_templates[STAGE_TYPE_CALLABLE]);

			RenderingServerTypes::ShaderNativeSourceCode::Version::Stage stage;
			stage.name = "callable";
			stage.code = builder.as_string();

			source_code.versions.write[i].stages.push_back(stage);
		}
	}

	return source_code;
}

String ShaderRD::version_get_cache_file_relative_path(RID p_version, int p_group, const String &p_api_name, bool p_for_export) {
	Version *version = version_owner.get_or_null(p_version);
	ERR_FAIL_NULL_V(version, String());

	return _get_cache_file_relative_path(version, p_group, p_api_name, p_for_export);
}

String ShaderRD::_version_get_sha1(Version *p_version, bool p_for_export) const {
	StringBuilder hash_build;

	hash_build.append("[uniforms]");
	hash_build.append(p_version->uniforms.get_data());
	hash_build.append("[vertex_globals]");
	hash_build.append(p_version->vertex_globals.get_data());
	hash_build.append("[fragment_globals]");
	hash_build.append(p_version->fragment_globals.get_data());
	hash_build.append("[compute_globals]");
	hash_build.append(p_version->compute_globals.get_data());
	hash_build.append("[raygen_globals]");
	hash_build.append(p_version->raygen_globals.get_data());
	hash_build.append("[any_hit_globals]");
	hash_build.append(p_version->any_hit_globals.get_data());
	hash_build.append("[closest_hit_globals]");
	hash_build.append(p_version->closest_hit_globals.get_data());
	hash_build.append("[miss_globals]");
	hash_build.append(p_version->miss_globals.get_data());
	hash_build.append("[intersection_globals]");
	hash_build.append(p_version->intersection_globals.get_data());

	Vector<StringName> code_sections;
	for (const KeyValue<StringName, CharString> &E : p_version->code_sections) {
		code_sections.push_back(E.key);
	}
	code_sections.sort_custom<StringName::AlphCompare>();

	for (int i = 0; i < code_sections.size(); i++) {
		hash_build.append(String("[code:") + String(code_sections[i]) + "]");
		hash_build.append(p_version->code_sections[code_sections[i]].get_data());
	}
	for (int i = 0; i < p_version->custom_defines.size(); i++) {
		hash_build.append("[custom_defines:" + itos(i) + "]");
		if (p_for_export) {
			hash_build.append(_for_export(String::utf8(p_version->custom_defines[i].get_data())));
		} else {
			hash_build.append(p_version->custom_defines[i].get_data());
		}
	}

	return hash_build.as_string().sha1_text();
}

static const char *shader_file_header = "GDSC";
static const uint32_t cache_file_version = 4;

String ShaderRD::_get_cache_file_relative_path(Version *p_version, int p_group, const String &p_api_name, bool p_for_export) {
	String sha1 = _version_get_sha1(p_version, p_for_export);
	const String group_hash = p_for_export ? _build_group_sha256(p_group, _for_export(String::utf8(general_defines.get_data()))) : group_sha256[p_group];
	return name.path_join(group_hash).path_join(sha1) + "." + p_api_name + ".cache";
}

String ShaderRD::_get_cache_file_path(Version *p_version, int p_group, const String &p_api_name, bool p_user_dir) {
	const String &shader_cache_dir = p_user_dir ? shader_cache_user_dir : shader_cache_res_dir;
	String relative_path = _get_cache_file_relative_path(p_version, p_group, p_api_name);
	return shader_cache_dir.path_join(relative_path);
}

void ShaderRD::_load_variant_from_cache(uint32_t p_variant, CompileData p_data) {
	uint32_t variant = group_to_variant_map[p_data.group][p_variant];
	if (!variants_enabled[variant]) {
		p_data.version->variants.write[variant] = RID();
		return; // Variant is disabled, return.
	}

	const RID shader = RD::get_singleton()->shader_create_from_bytecode_with_samplers(p_data.version->variant_data[variant], p_data.version->variants[variant], immutable_samplers);
	if (shader.is_null()) {
		// Baked for newer devices than this one, for example. The placeholder, if any, stays for the compiled shader.
		p_data.version->variant_recompiled.write[variant] = 1;
		_compile_variant(p_variant, p_data);
		return;
	}
	p_data.version->variants.write[variant] = shader;
	RD::get_singleton()->set_resource_name(shader, name + ":" + itos(variant));
}

bool ShaderRD::_load_from_cache(Version *p_version, int p_group) {
	String api_safe_name = String(RD::get_singleton()->get_device_api_name()).validate_filename().to_lower();
	Ref<FileAccess> f;
	if (shader_cache_user_dir_valid) {
		f = FileAccess::open(_get_cache_file_path(p_version, p_group, api_safe_name, true), FileAccess::READ);
	}

	if (f.is_null() && shader_cache_res_dir_valid) {
		f = FileAccess::open(_get_cache_file_path(p_version, p_group, api_safe_name, false), FileAccess::READ);
	}

	if (f.is_null()) {
		const String &sha1 = _version_get_sha1(p_version);
		print_verbose(vformat("Shader cache miss for %s", name.path_join(group_sha256[p_group]).path_join(sha1)));
		// Not when a project runs from its sources, where the folder can be left from an export.
		if (shader_cache_res_dir_valid && FileAccess::exists("res://project.binary")) {
			// The first says that the export is incomplete. SHADER_COMPILE_LOG=1 lists every one.
			WARN_PRINT_ONCE(vformat("This export has baked shaders, but not all that it uses (first one: %s). The device compiles them, which makes the first launch slower. Run the project with --record-shaders again, then export: shaders that the engine writes change with it, and a list from before misses them.", name));
		}
		return false;
	}

	char header[5] = { 0, 0, 0, 0, 0 };
	f->get_buffer((uint8_t *)header, 4);
	ERR_FAIL_COND_V(header != String(shader_file_header), false);

	uint32_t file_version = f->get_32();
	if (file_version != cache_file_version) {
		return false; // wrong version
	}

	uint32_t variant_count = f->get_32();

	ERR_FAIL_COND_V(variant_count != (uint32_t)group_to_variant_map[p_group].size(), false); //should not happen but check

	for (uint32_t i = 0; i < variant_count; i++) {
		int variant_id = group_to_variant_map[p_group][i];
		uint32_t variant_size = f->get_32();
		if (!variants_enabled[variant_id]) {
			f->seek(f->get_position() + variant_size);
			continue;
		}
		if (variant_size == 0) {
			// A new variant has been requested, failing the entire load will generate it
			print_verbose(vformat("Shader cache miss for %s due to missing variant %d", name.path_join(group_sha256[p_group]).path_join(_version_get_sha1(p_version)), variant_id));
			return false;
		}
		Vector<uint8_t> variant_bytes;
		variant_bytes.resize(variant_size);

		uint32_t br = f->get_buffer(variant_bytes.ptrw(), variant_size);

		ERR_FAIL_COND_V(br != variant_size, false);

		p_version->variant_data.write[variant_id] = variant_bytes;
	}

	CompileData compile_data;
	compile_data.version = p_version;
	compile_data.group = p_group;

	WorkerThreadPool::GroupID group_task = WorkerThreadPool::get_singleton()->add_template_group_task(this, &ShaderRD::_load_variant_from_cache, compile_data, variant_count, -1, true, "LoadVariantFromCache");
	p_version->group_compilation_tasks.write[p_group] = group_task;
	p_version->group_loaded_from_cache.write[p_group] = true;

	return true;
}

void ShaderRD::_save_to_cache(Version *p_version, int p_group) {
	ERR_FAIL_COND(!shader_cache_user_dir_valid);
	String api_safe_name = String(RD::get_singleton()->get_device_api_name()).validate_filename().to_lower();
	const String path = _get_cache_file_path(p_version, p_group, api_safe_name, true);
	// Written under a name of its own, then renamed: another instance that shares the cache reads a whole file or none.
	const String temp_path = vformat("%s.%d.%d.tmp", path, OS::get_singleton()->get_process_id(), Thread::get_caller_id());
	Ref<FileAccess> f = FileAccess::open(temp_path, FileAccess::WRITE);
	ERR_FAIL_COND(f.is_null());

	PackedByteArray shader_cache_bytes = ShaderRD::save_shader_cache_bytes(group_to_variant_map[p_group], p_version->variant_data);
	const bool stored = f->store_buffer(shader_cache_bytes);
	f->close();
	// The rename fails where the other instance has the file open or made it first: it holds the same shader.
	if (!stored || DirAccess::rename_absolute(temp_path, path) != OK) {
		DirAccess::remove_absolute(temp_path);
	}
}

void ShaderRD::_allocate_placeholders(Version *p_version, int p_group) {
	ERR_FAIL_COND(p_version->variants.is_empty());

	for (uint32_t i = 0; i < group_to_variant_map[p_group].size(); i++) {
		int variant_id = group_to_variant_map[p_group][i];
		RID shader = RD::get_singleton()->shader_create_placeholder();
		{
			p_version->variants.write[variant_id] = shader;
		}
	}
}

// Try to compile all variants for a given group.
// Will skip variants that are disabled.
void ShaderRD::_compile_version_start(Version *p_version, int p_group) {
	if (!group_enabled[p_group]) {
		return;
	}

	p_version->dirty = false;

#if ENABLE_SHADER_CACHE
	if (shader_cache_user_dir_valid || shader_cache_res_dir_valid) {
		if (_load_from_cache(p_version, p_group)) {
			return;
		}
	}
#endif

	CompileData compile_data;
	compile_data.version = p_version;
	compile_data.group = p_group;
	if (share_identical_compiles) {
		compile_data.sha1 = _version_get_sha1(p_version);
		MutexLock lock(shared_variants_mutex);
		shared_variants_in_flight++;
	}

	WorkerThreadPool::GroupID group_task = WorkerThreadPool::get_singleton()->add_template_group_task(this, &ShaderRD::_compile_variant, compile_data, group_to_variant_map[p_group].size(), -1, true, SNAME("ShaderCompilation"));
	p_version->group_compilation_tasks.write[p_group] = group_task;
	p_version->group_loaded_from_cache.write[p_group] = false;
}

void ShaderRD::_compile_version_end(Version *p_version, int p_group) {
	if (p_version->group_compilation_tasks.size() <= p_group || p_version->group_compilation_tasks[p_group] == 0) {
		return;
	}
	WorkerThreadPool::GroupID group_task = p_version->group_compilation_tasks[p_group];
	WorkerThreadPool::get_singleton()->wait_for_group_task_completion(group_task);
	p_version->group_compilation_tasks.write[p_group] = 0;

	if (share_identical_compiles && !p_version->group_loaded_from_cache[p_group]) {
		// Once no compile is in flight, drop the shared bytes: the disk cache serves later loads.
		MutexLock lock(shared_variants_mutex);
		if (shared_variants_in_flight > 0 && --shared_variants_in_flight == 0) {
			shared_variants.clear();
		}
	}

	bool all_valid = true;
	bool recompiled = false;

	for (uint32_t i = 0; i < group_to_variant_map[p_group].size(); i++) {
		int variant_id = group_to_variant_map[p_group][i];
		if (!variants_enabled[variant_id]) {
			continue; // Disabled.
		}
		recompiled = recompiled || p_version->variant_recompiled[variant_id];
		if (p_version->variants[variant_id].is_null()) {
			all_valid = false;
			break;
		}
	}

	if (!all_valid) {
		// Only this group's variants go: the version's other groups compiled, and clearing the whole variant list
		// while a group that finished first had already marked the version valid left version_get_shader() indexing
		// an empty list (a FATAL out-of-bounds crash on every material of a scene, from one failed optional group
		// such as the mesh shading variants). Their RIDs stay null, so version_get_shader() returns an invalid RID
		// for them and the caller reports it.
		ERR_PRINT(vformat("Shader '%s': variant group %d failed to compile; its variants are unavailable for this shader version.", name, p_group));
		for (uint32_t i = 0; i < group_to_variant_map[p_group].size(); i++) {
			int variant_id = group_to_variant_map[p_group][i];
			if (p_version->variants[variant_id].is_valid()) {
				RD::get_singleton()->free_rid(p_version->variants[variant_id]);
			}
			p_version->variants.write[variant_id] = RID();
			if (variant_id < p_version->variant_data.size()) {
				p_version->variant_data.write[variant_id] = Vector<uint8_t>();
			}
		}
		return;
	}
#if ENABLE_SHADER_CACHE
	else if (shader_cache_user_dir_valid && (recompiled || !p_version->group_loaded_from_cache[p_group])) {
		_save_to_cache(p_version, p_group);
	}
#endif

	p_version->valid = true;
}

void ShaderRD::_compile_ensure_finished(Version *p_version) {
	// Wait for compilation of existing groups if necessary.
	for (int i = 0; i < group_enabled.size(); i++) {
		_compile_version_end(p_version, i);
	}
}

void ShaderRD::_version_set(Version *p_version, const HashMap<String, String> &p_code, const Vector<String> &p_custom_defines) {
	p_version->code_sections.clear();
	for (const KeyValue<String, String> &E : p_code) {
		p_version->code_sections[StringName(E.key.to_upper())] = E.value.utf8();
	}

	p_version->custom_defines.clear();
	for (const String &custom_define : p_custom_defines) {
		p_version->custom_defines.push_back(custom_define.utf8());
	}

	p_version->dirty = true;
	if (p_version->initialize_needed) {
		_initialize_version(p_version);
		for (int i = 0; i < group_enabled.size(); i++) {
			if (!group_enabled[i]) {
				_allocate_placeholders(p_version, i);
				continue;
			}
			_compile_version_start(p_version, i);
		}
		p_version->initialize_needed = false;
	}
}

void ShaderRD::version_set_code(RID p_version, const HashMap<String, String> &p_code, const String &p_uniforms, const String &p_vertex_globals, const String &p_fragment_globals, const Vector<String> &p_custom_defines) {
	ERR_FAIL_COND(pipeline_type != RD::PIPELINE_TYPE_RASTERIZATION);

	Version *version = version_owner.get_or_null(p_version);
	ERR_FAIL_NULL(version);

	MutexLock lock(*version->mutex);

	_compile_ensure_finished(version);

	version->vertex_globals = p_vertex_globals.utf8();
	version->fragment_globals = p_fragment_globals.utf8();
	version->uniforms = p_uniforms.utf8();

	_version_set(version, p_code, p_custom_defines);
}

void ShaderRD::version_set_compute_code(RID p_version, const HashMap<String, String> &p_code, const String &p_uniforms, const String &p_compute_globals, const Vector<String> &p_custom_defines) {
	ERR_FAIL_COND(pipeline_type != RD::PIPELINE_TYPE_COMPUTE);

	Version *version = version_owner.get_or_null(p_version);
	ERR_FAIL_NULL(version);

	MutexLock lock(*version->mutex);

	_compile_ensure_finished(version);

	version->compute_globals = p_compute_globals.utf8();
	version->uniforms = p_uniforms.utf8();

	_version_set(version, p_code, p_custom_defines);
}

void ShaderRD::version_set_raytracing_code(RID p_version, const HashMap<String, String> &p_code, const String &p_uniforms, const String &p_raygen_globals, const String &p_any_hit_globals, const String &p_closest_hit_globals, const String &p_miss_globals, const String &p_intersection_globals, const Vector<String> &p_custom_defines) {
	ERR_FAIL_COND(pipeline_type != RD::PIPELINE_TYPE_RAYTRACING);

	Version *version = version_owner.get_or_null(p_version);
	ERR_FAIL_NULL(version);

	version->raygen_globals = p_raygen_globals.utf8();
	version->any_hit_globals = p_any_hit_globals.utf8();
	version->closest_hit_globals = p_closest_hit_globals.utf8();
	version->miss_globals = p_miss_globals.utf8();
	version->intersection_globals = p_intersection_globals.utf8();
	version->uniforms = p_uniforms.utf8();

	_version_set(version, p_code, p_custom_defines);
}

bool ShaderRD::version_is_valid(RID p_version) {
	Version *version = version_owner.get_or_null(p_version);
	ERR_FAIL_NULL_V(version, false);

	MutexLock lock(*version->mutex);

	if (version->dirty) {
		_initialize_version(version);
		for (int i = 0; i < group_enabled.size(); i++) {
			if (!group_enabled[i]) {
				_allocate_placeholders(version, i);
				continue;
			}
			_compile_version_start(version, i);
		}
	}

	_compile_ensure_finished(version);

	return version->valid;
}

bool ShaderRD::version_is_group_compiled(RID p_version, int p_group) {
	ERR_FAIL_INDEX_V(p_group, group_enabled.size(), false);
	if (!group_enabled[p_group]) {
		return false;
	}
	Version *version = version_owner.get_or_null(p_version);
	ERR_FAIL_NULL_V(version, false);

	MutexLock lock(*version->mutex);

	if (version->dirty) {
		_initialize_version(version);
		for (int i = 0; i < group_enabled.size(); i++) {
			if (!group_enabled[i]) {
				_allocate_placeholders(version, i);
				continue;
			}
			_compile_version_start(version, i);
		}
	}

	const WorkerThreadPool::GroupID task = version->group_compilation_tasks[p_group];
	if (task != 0) {
		if (!WorkerThreadPool::get_singleton()->is_group_task_completed(task)) {
			return false;
		}
		_compile_version_end(version, p_group);
	}
	return version->valid;
}

bool ShaderRD::version_is_compile_finished(RID p_version) {
	Version *version = version_owner.get_or_null(p_version);
	ERR_FAIL_NULL_V(version, true);

	MutexLock lock(*version->mutex);
	for (int i = 0; i < version->group_compilation_tasks.size(); i++) {
		const WorkerThreadPool::GroupID task = version->group_compilation_tasks[i];
		if (task != 0 && !WorkerThreadPool::get_singleton()->is_group_task_completed(task)) {
			return false;
		}
	}
	return true;
}

bool ShaderRD::version_free(RID p_version) {
	if (version_owner.owns(p_version)) {
		Version *version = version_owner.get_or_null(p_version);
		if (version->embedded) {
			MutexLock lock(shader_versions_embedded_set_mutex);
			shader_versions_embedded_set.erase({ this, p_version });
		}

		// Kept here: once the version is freed, a loading thread can make another in its slot.
		Mutex *version_mutex = version->mutex;
		{
			// Wait for its compiles before taking the lock below, which loading threads need to make versions.
			MutexLock version_lock(*version_mutex);
			_compile_ensure_finished(version);
		}

		// Held until the mutex is gone: enable_group() can be walking the versions on a loading thread.
		MutexLock lock(versions_mutex);
		version_mutexes.erase(p_version);
		version_mutex->lock();
		_clear_version(version);
		version_owner.free(p_version);
		version_mutex->unlock();
		memdelete(version_mutex);
	} else {
		return false;
	}

	return true;
}

void ShaderRD::set_variant_enabled(int p_variant, bool p_enabled) {
	ERR_FAIL_COND(version_owner.get_rid_count() > 0); //versions exist
	ERR_FAIL_INDEX(p_variant, variants_enabled.size());
	variants_enabled.write[p_variant] = p_enabled;
}

bool ShaderRD::is_variant_enabled(int p_variant) const {
	ERR_FAIL_INDEX_V(p_variant, variants_enabled.size(), false);
	return variants_enabled[p_variant];
}

void ShaderRD::set_variant_baked_if_disabled(int p_variant) {
	ERR_FAIL_INDEX(p_variant, variants_enabled.size());
	disabled_variants_baked.insert(p_variant);
}

int64_t ShaderRD::get_variant_count() const {
	return variants_enabled.size();
}

int ShaderRD::get_variant_to_group(int p_variant) const {
	return variant_to_group[p_variant];
}

void ShaderRD::enable_group(int p_group) {
	ERR_FAIL_INDEX(p_group, group_enabled.size());

	static Mutex enable_mutex; // A mesh made on a loading thread can ask for a group too.
	MutexLock lock(enable_mutex);

	if (group_enabled[p_group]) {
		// Group already enabled, do nothing.
		return;
	}

	group_enabled.write[p_group] = true;

	// Compile all versions again to include the new group. The lock keeps them from being freed meanwhile. Waiting here
	// for a version whose owner waits for its compiles is safe, as that thread runs the compiles nobody took.
	MutexLock versions_lock(versions_mutex);
	for (const RID &version_rid : version_owner.get_owned_list()) {
		Version *version = version_owner.get_or_null(version_rid);
		version->mutex->lock();
		// A version whose code changed since its last compile (dirty), or that has none yet, compiles every enabled
		// group, this one included, when a variant is next asked for. Starting only this group here would clear dirty
		// and leave the other groups' variants on the old code, while the material's uniform layout follows the new.
		if (!version->dirty && !version->variants.is_empty()) {
			_compile_version_start(version, p_group);
		}
		version->mutex->unlock();
	}
}

bool ShaderRD::is_group_enabled(int p_group) const {
	return group_enabled[p_group];
}

void ShaderRD::set_group_baked(int p_group, bool p_baked) {
	ERR_FAIL_INDEX(p_group, group_enabled.size());
	if (p_baked) {
		groups_left_out_of_bakes.erase(p_group);
	} else {
		groups_left_out_of_bakes.insert(p_group);
	}
}

int64_t ShaderRD::get_group_count() const {
	return group_enabled.size();
}

const LocalVector<int> &ShaderRD::get_group_to_variants(int p_group) const {
	return group_to_variant_map[p_group];
}

const String &ShaderRD::get_name() const {
	return name;
}

const Vector<uint64_t> &ShaderRD::get_dynamic_buffers() const {
	return dynamic_buffers;
}

bool ShaderRD::shader_cache_cleanup_on_start = false;
bool ShaderRD::share_identical_compiles = true;

ShaderRD::ShaderRD() {
	// Do not feel forced to use this, in most cases it makes little to no difference.
	bool use_32_threads = false;
	if (RD::get_singleton()->get_device_vendor_name() == "NVIDIA") {
		use_32_threads = true;
	}
	String base_compute_define_text;
	if (use_32_threads) {
		base_compute_define_text = "\n#define NATIVE_LOCAL_GROUP_SIZE 32\n#define NATIVE_LOCAL_SIZE_2D_X 8\n#define NATIVE_LOCAL_SIZE_2D_Y 4\n";
	} else {
		base_compute_define_text = "\n#define NATIVE_LOCAL_GROUP_SIZE 64\n#define NATIVE_LOCAL_SIZE_2D_X 8\n#define NATIVE_LOCAL_SIZE_2D_Y 8\n";
	}

	base_compute_defines = base_compute_define_text.ascii();

	MutexLock lock(all_shaders_mutex);
	all_shaders.push_back(this);
}

// Environment BERLENGA_SHADER_SALT=N (1 to 1000000): the scene's and the canvas's fragment shaders differ by one constant,
// so that neither the engine's cache nor the driver's holds them. For timing a truly cold first start.
static String _get_shader_salt() {
	const int64_t salt = OS::get_singleton()->get_environment("BERLENGA_SHADER_SALT").to_int();
	return salt > 0 ? vformat("\n#define SHADER_SALT %d.0\n", MIN(salt, int64_t(1000000))) : String();
}

void ShaderRD::initialize(const Vector<String> &p_variant_defines, const String &p_general_defines, const Vector<RD::PipelineImmutableSampler> &p_immutable_samplers, const Vector<uint64_t> &p_dynamic_buffers) {
	ERR_FAIL_COND(variant_defines.size());
	ERR_FAIL_COND(p_variant_defines.is_empty());

	general_defines = (p_general_defines + _get_shader_salt()).utf8();
	immutable_samplers = p_immutable_samplers;
	dynamic_buffers = p_dynamic_buffers;

	// When initialized this way, there is just one group and its always enabled.
	group_to_variant_map.insert(0, LocalVector<int>{});
	group_enabled.push_back(true);

	for (int i = 0; i < p_variant_defines.size(); i++) {
		variant_defines.push_back(VariantDefine(0, p_variant_defines[i], true));
		variants_enabled.push_back(true);
		variant_to_group.push_back(0);
		group_to_variant_map[0].push_back(i);
	}

	if (!shader_cache_user_dir.is_empty() || !shader_cache_res_dir.is_empty()) {
		group_sha256.resize(1);
		_initialize_cache();
	}
}

String ShaderRD::_build_group_sha256(int p_group, const String &p_general_defines) const {
	const LocalVector<int> &variants = group_to_variant_map[p_group];
	StringBuilder hash_build;

	hash_build.append("[base_hash]");
	hash_build.append(base_sha256);
	hash_build.append("[general_defines]");
	hash_build.append(p_general_defines);
	hash_build.append("[group_id]");
	hash_build.append(itos(p_group));
	for (uint32_t i = 0; i < variants.size(); i++) {
		hash_build.append("[variant_defines:" + itos(variants[i]) + "]");
		hash_build.append(variant_defines[variants[i]].text.get_data());
	}

	for (const uint64_t dyn_buffer : dynamic_buffers) {
		hash_build.append("[dynamic_buffer]");
		hash_build.append(uitos(dyn_buffer));
	}
	if (raster_set_layouts) {
		hash_build.append("[raster_set_layouts]");
	}

	return hash_build.as_string().sha256_text();
}

void ShaderRD::_initialize_cache() {
	shader_cache_user_dir_valid = !shader_cache_user_dir.is_empty();
	shader_cache_res_dir_valid = !shader_cache_res_dir.is_empty();
	if (!shader_cache_user_dir_valid) {
		return;
	}

	for (const KeyValue<int, LocalVector<int>> &E : group_to_variant_map) {
		group_sha256[E.key] = _build_group_sha256(E.key, String::utf8(general_defines.get_data()));

		if (!shader_cache_user_dir.is_empty()) {
			// Validate if it's possible to write to all the directories required by in the user directory.
			Ref<DirAccess> d = DirAccess::open(shader_cache_user_dir);
			if (d.is_null()) {
				shader_cache_user_dir_valid = false;
				ERR_FAIL_MSG(vformat("Unable to open shader cache directory at %s.", shader_cache_user_dir));
			}

			if (d->change_dir(name) != OK) {
				Error err = d->make_dir(name);
				if (err != OK && err != ERR_ALREADY_EXISTS) { // Another instance sharing the cache made it first.
					shader_cache_user_dir_valid = false;
					ERR_FAIL_MSG(vformat("Unable to create shader cache directory %s at %s.", name, shader_cache_user_dir));
				}

				d->change_dir(name);
			}

			if (d->change_dir(group_sha256[E.key]) != OK) {
				Error err = d->make_dir(group_sha256[E.key]);
				if (err != OK && err != ERR_ALREADY_EXISTS) { // Another instance sharing the cache made it first.
					shader_cache_user_dir_valid = false;
					ERR_FAIL_MSG(vformat("Unable to create shader cache directory %s/%s at %s.", name, group_sha256[E.key], shader_cache_user_dir));
				}
			}
		}

		print_verbose("Shader '" + name + "' (group " + itos(E.key) + ") SHA256: " + group_sha256[E.key]);
	}
}

// Same as above, but allows specifying shader compilation groups.
void ShaderRD::initialize(const Vector<VariantDefine> &p_variant_defines, const String &p_general_defines, const Vector<RD::PipelineImmutableSampler> &p_immutable_samplers, const Vector<uint64_t> &p_dynamic_buffers) {
	ERR_FAIL_COND(variant_defines.size());
	ERR_FAIL_COND(p_variant_defines.is_empty());

	general_defines = (p_general_defines + _get_shader_salt()).utf8();
	immutable_samplers = p_immutable_samplers;
	dynamic_buffers = p_dynamic_buffers;

	int max_group_id = 0;

	for (int i = 0; i < p_variant_defines.size(); i++) {
		// Fill variant array.
		variant_defines.push_back(p_variant_defines[i]);
		variants_enabled.push_back(true);
		variant_to_group.push_back(p_variant_defines[i].group);

		// Map variant array index to group id, so we can iterate over groups later.
		if (!group_to_variant_map.has(p_variant_defines[i].group)) {
			group_to_variant_map.insert(p_variant_defines[i].group, LocalVector<int>{});
		}
		group_to_variant_map[p_variant_defines[i].group].push_back(i);

		// Track max size.
		if (p_variant_defines[i].group > max_group_id) {
			max_group_id = p_variant_defines[i].group;
		}
	}

	// Set all to groups to false, then enable those that should be default.
	group_enabled.resize_initialized(max_group_id + 1);
	bool *enabled_ptr = group_enabled.ptrw();
	for (int i = 0; i < p_variant_defines.size(); i++) {
		if (p_variant_defines[i].default_enabled) {
			enabled_ptr[p_variant_defines[i].group] = true;
		}
	}

	if (!shader_cache_user_dir.is_empty()) {
		group_sha256.resize(max_group_id + 1);
		_initialize_cache();
	}
}

void ShaderRD::shaders_embedded_set_lock() {
	shader_versions_embedded_set_mutex.lock();
}

const ShaderRD::ShaderVersionPairSet &ShaderRD::shaders_embedded_set_get() {
	return shader_versions_embedded_set;
}

void ShaderRD::shaders_embedded_set_unlock() {
	shader_versions_embedded_set_mutex.unlock();
}

void ShaderRD::set_shader_cache_user_dir(const String &p_dir) {
	shader_cache_user_dir = p_dir;
}

const String &ShaderRD::get_shader_cache_user_dir() {
	return shader_cache_user_dir;
}

void ShaderRD::set_shader_cache_res_dir(const String &p_dir) {
	shader_cache_res_dir = p_dir;
}

const String &ShaderRD::get_shader_cache_res_dir() {
	return shader_cache_res_dir;
}

void ShaderRD::set_shader_cache_save_compressed(bool p_enable) {
	shader_cache_save_compressed = p_enable;
}

void ShaderRD::set_shader_cache_save_compressed_zstd(bool p_enable) {
	shader_cache_save_compressed_zstd = p_enable;
}

// Offline variant check (tools/precheck.sh, docs/ideas/precheck.md). Cloud devices draw only what a scene needs and
// compile only the groups they enable, so a variant only the PC's GPU builds (mesh shading, a ray tracing variant
// the scene does not trace, ...) used to fail first on the PC. This builds the stage sources of every variant of every
// live version exactly as _compile_variant() does, adds the providers' jobs, compiles each distinct stage source once
// with glslang, then each distinct pipeline through the driver's container (SPIR-V reflection: set and binding
// layout, push constants, stage interfaces). Nothing is drawn; the path tracer's provider may
// build (and keep) the base ray tracing shaders of the contexts it checks.
static LocalVector<ShaderRD::CheckJobProvider> check_job_providers;

void ShaderRD::add_check_job_provider(CheckJobProvider p_provider) {
	if (!check_job_providers.has(p_provider)) {
		check_job_providers.push_back(p_provider);
	}
}

int ShaderRD::check_all_variants(const String &p_dump_dir) {
	LocalVector<CheckJob> jobs;
	int shaders = 0;
	int versions = 0;
	{
		MutexLock lock(all_shaders_mutex);
		for (ShaderRD *shader : all_shaders) {
			if (shader->variant_defines.is_empty() || shader->checked_by_provider) {
				continue; // initialize() never ran, or the owner's provider builds its real sources.
			}
			shaders++;
			MutexLock versions_lock(shader->versions_mutex);
			for (const RID &version_rid : shader->version_owner.get_owned_list()) {
				Version *version = shader->version_owner.get_or_null(version_rid);
				if (version == nullptr) {
					continue;
				}
				versions++;
				MutexLock version_lock(*version->mutex);
				CompileData data;
				data.version = version;
				for (int i = 0; i < shader->variant_defines.size(); i++) {
					CheckJob job;
					const bool enabled = shader->variants_enabled[i] && shader->group_enabled[shader->variant_defines[i].group];
					job.sources = shader->_build_variant_stage_sources(i, data, true);
					job.dynamic_buffers = shader->dynamic_buffers;
					job.raster_set_layouts = shader->raster_set_layouts;
					String defines = String::utf8(shader->variant_defines[i].text.get_data()).strip_edges().replace("\n", " ").replace("#define ", "");
					job.label = vformat("%s variant %d group %d%s [%s]", shader->name, i, shader->variant_defines[i].group, enabled ? "" : " (off on this device)", defines.left(160));
					jobs.push_back(job);
				}
			}
		}
	}
	const uint32_t shader_rd_jobs = jobs.size();
	for (CheckJobProvider provider : check_job_providers) {
		provider(jobs);
	}

	// Distinct stage sources, compiled once each.
	struct StageSource {
		RD::ShaderStage stage = RD::SHADER_STAGE_VERTEX;
		String source;
		String hash;
		int first_job = -1;
		int job_count = 0;
		Vector<uint8_t> spirv;
		String error;
	};
	LocalVector<StageSource> stage_sources;
	HashMap<String, int> stage_index;
	LocalVector<LocalVector<int>> job_stages; // Per job: indices into stage_sources.
	job_stages.resize(jobs.size());
	for (uint32_t j = 0; j < jobs.size(); j++) {
		for (int s = 0; s < jobs[j].sources.size(); s++) {
			const String &src = jobs[j].sources[s];
			if (src.strip_edges().is_empty()) {
				continue;
			}
			const String hash = (itos(s) + ":" + src).sha256_text();
			HashMap<String, int>::Iterator it = stage_index.find(hash);
			int index;
			if (it == stage_index.end()) {
				StageSource ss;
				ss.stage = RD::ShaderStage(s);
				ss.source = src;
				ss.hash = hash;
				ss.first_job = j;
				index = stage_sources.size();
				stage_sources.push_back(ss);
				stage_index.insert(hash, index);
			} else {
				index = it->value;
			}
			stage_sources[index].job_count++;
			job_stages[j].push_back(index);
		}
	}

	// Distinct pipelines (the same stage set), each through the container once.
	LocalVector<int> container_jobs;
	{
		HashSet<String> seen;
		for (uint32_t j = 0; j < jobs.size(); j++) {
			if (!jobs[j].container || job_stages[j].is_empty()) {
				continue;
			}
			String key;
			for (int index : job_stages[j]) {
				key += stage_sources[index].hash.left(16);
			}
			if (!seen.has(key)) {
				seen.insert(key);
				container_jobs.push_back(j);
			}
		}
	}
	print_line(vformat("SHADER_CHECK: %d shaders, %d versions, %d variants, %d more from the path tracer; %d distinct stage sources, %d distinct pipelines (groups and variants this device leaves off included)", shaders, versions, int(shader_rd_jobs), int(jobs.size() - shader_rd_jobs), int(stage_sources.size()), int(container_jobs.size())));
	const uint64_t t0 = OS::get_singleton()->get_ticks_usec();

	struct Work {
		LocalVector<CheckJob> *jobs;
		LocalVector<StageSource> *stages;
		LocalVector<LocalVector<int>> *job_stages;
		LocalVector<int> *container_jobs;
		LocalVector<String> container_errors;
		void compile_stage(uint32_t p_index, int /*p_unused*/) {
			StageSource &ss = (*stages)[p_index];
			String error;
			ss.spirv = RD::get_singleton()->shader_compile_spirv_from_source(ss.stage, ss.source, RD::SHADER_LANGUAGE_GLSL, &error);
			if (ss.spirv.is_empty()) {
				ss.error = error.strip_edges().is_empty() ? String("glslang gave no SPIR-V and no message") : error.strip_edges();
			}
		}
		void build_container(uint32_t p_index, int /*p_unused*/) {
			const int j = (*container_jobs)[p_index];
			Vector<RD::ShaderStageSPIRVData> spirv;
			for (int index : (*job_stages)[j]) {
				const StageSource &ss = (*stages)[index];
				if (ss.spirv.is_empty()) {
					return; // Reported as a stage failure.
				}
				RD::ShaderStageSPIRVData data;
				data.shader_stage = ss.stage;
				data.spirv = ss.spirv;
				data.dynamic_buffers = (*jobs)[j].dynamic_buffers;
				data.raster_set_layouts = (*jobs)[j].raster_set_layouts;
				spirv.push_back(data);
			}
			if (RD::get_singleton()->shader_compile_binary_from_spirv(spirv, "shader_check").is_empty()) {
				container_errors[p_index] = "SPIR-V reflection / driver container failed (a set, binding or push constant that differs between stages?)";
			}
		}
	} work;
	work.jobs = &jobs;
	work.stages = &stage_sources;
	work.job_stages = &job_stages;
	work.container_jobs = &container_jobs;
	work.container_errors.resize(container_jobs.size());
	WorkerThreadPool *pool = WorkerThreadPool::get_singleton();
	pool->wait_for_group_task_completion(pool->add_template_group_task(&work, &Work::compile_stage, 0, stage_sources.size(), -1, true, SNAME("ShaderCheckStages")));
	pool->wait_for_group_task_completion(pool->add_template_group_task(&work, &Work::build_container, 0, container_jobs.size(), -1, true, SNAME("ShaderCheckContainers")));

	auto dump_failed = [&](const String &p_name, RD::ShaderStage p_stage, const String &p_source) {
		if (p_dump_dir.is_empty()) {
			return;
		}
		DirAccess::make_dir_recursive_absolute(p_dump_dir.path_join("failed"));
		Ref<FileAccess> fa = FileAccess::open(p_dump_dir.path_join("failed").path_join(vformat("%s.%s.glsl", p_name.validate_filename().replace(" ", "_"), RD::SHADER_STAGE_NAMES[p_stage])), FileAccess::WRITE);
		if (fa.is_valid()) {
			fa->store_string(p_source);
		}
	};

	int failures = 0;
	for (const StageSource &ss : stage_sources) {
		if (ss.error.is_empty()) {
			continue;
		}
		failures++;
		const CheckJob &job = jobs[ss.first_job];
		print_line(vformat("SHADER_CHECK FAIL %s stage of %s%s", RD::SHADER_STAGE_NAMES[ss.stage], job.label, ss.job_count > 1 ? vformat(" (and %d more variants with this stage source)", ss.job_count - 1) : String()));
		int printed = 0;
		for (const String &line : ss.error.split("\n")) {
			if (!line.strip_edges().is_empty() && printed++ < 12) {
				print_line("SHADER_CHECK   " + line.strip_edges());
			}
		}
		dump_failed(ss.hash.left(12) + "_" + job.label.get_slicec(' ', 0), ss.stage, ss.source);
	}
	for (uint32_t i = 0; i < container_jobs.size(); i++) {
		if (work.container_errors[i].is_empty()) {
			continue;
		}
		failures++;
		const CheckJob &job = jobs[container_jobs[i]];
		print_line(vformat("SHADER_CHECK FAIL %s: %s", job.label, work.container_errors[i]));
	}

	if (!p_dump_dir.is_empty()) {
		DirAccess::make_dir_recursive_absolute(p_dump_dir);
		Ref<FileAccess> index = FileAccess::open(p_dump_dir.path_join("index.tsv"), FileAccess::WRITE);
		for (const StageSource &ss : stage_sources) {
			if (ss.spirv.is_empty()) {
				continue;
			}
			const String file = vformat("%s.%s.spv", ss.hash.left(16), RD::SHADER_STAGE_NAMES[ss.stage]);
			Ref<FileAccess> fa = FileAccess::open(p_dump_dir.path_join(file), FileAccess::WRITE);
			if (fa.is_valid()) {
				fa->store_buffer(ss.spirv);
			}
			if (index.is_valid()) {
				// What a module does not say about the draws it serves (tools/early_depth_gate.py): the material's own depth
				// and stencil writes in the colour pass.
				String writes;
				if (ss.source.contains("#define DEPTH_DRAW_ALWAYS_USED\n")) {
					writes += " depth_draw_always";
				}
				if (ss.source.contains("#define STENCIL_WRITE_USED\n")) {
					writes += " stencil_write";
				}
				if (ss.source.contains("#define DEPTH_TEST_DISABLED_USED\n") || ss.source.contains("#define DEPTH_DRAW_NEVER_USED\n")) {
					writes += " no_depth_write";
				}
				index->store_line(file + "\t" + jobs[ss.first_job].label + "\t" + writes.strip_edges());
			}
		}
	}

	print_line(vformat("SHADER_CHECK: %d failure(s), %d stage compiles and %d pipelines in %.1f s", failures, int(stage_sources.size()), int(container_jobs.size()), (OS::get_singleton()->get_ticks_usec() - t0) / 1000000.0));
	return failures;
}

void ShaderRD::set_share_identical_compiles(bool p_enable) {
	share_identical_compiles = p_enable;
}

void ShaderRD::set_shader_cache_save_debug(bool p_enable) {
	shader_cache_save_debug = p_enable;
}

Vector<RD::ShaderStageSPIRVData> ShaderRD::compile_stages(const Vector<String> &p_stage_sources, const Vector<uint64_t> &p_dynamic_buffers, bool p_raster_set_layouts, const RenderingShaderContainerFormat *p_target_format) {
	RD::ShaderStageSPIRVData stage;
	Vector<RD::ShaderStageSPIRVData> stages;
	String error;
	RD::ShaderStage compilation_failed_stage = RD::SHADER_STAGE_MAX;
	bool compilation_failed = false;
	for (int64_t i = 0; i < p_stage_sources.size() && !compilation_failed; i++) {
		if (p_stage_sources[i].is_empty() || p_stage_sources[i].strip_edges().is_empty()) {
			continue;
		}

		stage.spirv = RD::get_singleton()->shader_compile_spirv_from_source(RD::ShaderStage(i), p_stage_sources[i], RD::SHADER_LANGUAGE_GLSL, &error, true, p_target_format);
		stage.dynamic_buffers = p_dynamic_buffers;
		stage.raster_set_layouts = p_raster_set_layouts;
		stage.shader_stage = RD::ShaderStage(i);
		if (!stage.spirv.is_empty()) {
			stages.push_back(stage);

		} else {
			compilation_failed_stage = RD::ShaderStage(i);
			compilation_failed = true;
		}
	}

	if (compilation_failed) {
		ERR_PRINT("Error compiling " + String(RD::SHADER_STAGE_NAMES[compilation_failed_stage]) + " shader.");
		ERR_PRINT(error);

#ifdef DEBUG_ENABLED
		ERR_PRINT("code:\n" + p_stage_sources[compilation_failed_stage].get_with_code_lines());
#endif

		return Vector<RD::ShaderStageSPIRVData>();
	} else {
		return stages;
	}
}

PackedByteArray ShaderRD::save_shader_cache_bytes(const LocalVector<int> &p_variants, const Vector<Vector<uint8_t>> &p_variant_data) {
	uint32_t variant_count = p_variants.size();
	PackedByteArray bytes;
	int64_t total_size = 0;
	total_size += 4 + sizeof(uint32_t) * 2;
	for (uint32_t i = 0; i < variant_count; i++) {
		total_size += sizeof(uint32_t) + p_variant_data[p_variants[i]].size();
	}

	bytes.resize(total_size);

	uint8_t *bytes_ptr = bytes.ptrw();
	memcpy(bytes_ptr, shader_file_header, 4);
	bytes_ptr += 4;

	*(uint32_t *)(bytes_ptr) = cache_file_version;
	bytes_ptr += sizeof(uint32_t);

	*(uint32_t *)(bytes_ptr) = variant_count;
	bytes_ptr += sizeof(uint32_t);

	for (uint32_t i = 0; i < variant_count; i++) {
		int variant_id = p_variants[i];
		*(uint32_t *)(bytes_ptr) = uint32_t(p_variant_data[variant_id].size());
		bytes_ptr += sizeof(uint32_t);

		memcpy(bytes_ptr, p_variant_data[variant_id].ptr(), p_variant_data[variant_id].size());
		bytes_ptr += p_variant_data[variant_id].size();
	}

	DEV_ASSERT((bytes.ptrw() + bytes.size()) == bytes_ptr);
	return bytes;
}

String ShaderRD::shader_cache_user_dir;
String ShaderRD::shader_cache_res_dir;
bool ShaderRD::shader_cache_save_compressed = true;
bool ShaderRD::shader_cache_save_compressed_zstd = true;
bool ShaderRD::shader_cache_save_debug = true;

ShaderRD::~ShaderRD() {
	{
		MutexLock lock(all_shaders_mutex);
		all_shaders.erase(this);
	}
	LocalVector<RID> remaining = version_owner.get_owned_list();
	if (remaining.size()) {
		ERR_PRINT(itos(remaining.size()) + " shaders of type " + name + " were never freed");
		for (const RID &version_rid : remaining) {
			version_free(version_rid);
		}
	}
}
