/**************************************************************************/
/*  shader_rd.h                                                           */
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

#pragma once

#include "core/os/condition_variable.h"
#include "core/os/mutex.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "core/templates/rid_owner.h"
#include "servers/rendering/rendering_device.h"
#include "servers/rendering/rendering_server_types.h"

class StringBuilder;

class ShaderRD {
public:
	typedef String (*SettingDefineFunc)(const Variant &p_value);

	struct VariantDefine {
		int group = 0;
		CharString text;
		bool default_enabled = true;
		VariantDefine() {}
		VariantDefine(int p_group, const String &p_text, bool p_default_enabled) {
			group = p_group;
			default_enabled = p_default_enabled;
			text = p_text.utf8();
		}
	};

	typedef Pair<ShaderRD *, RID> ShaderVersionPair;
	typedef HashSet<ShaderVersionPair> ShaderVersionPairSet;

private:
	//versions
	CharString general_defines;
	Vector<VariantDefine> variant_defines;
	Vector<bool> variants_enabled;
	Vector<uint32_t> variant_to_group;
	HashMap<int, LocalVector<int>> group_to_variant_map;
	Vector<bool> group_enabled;
	HashSet<int> groups_left_out_of_bakes;
	HashSet<int> disabled_variants_baked;

	Vector<RD::PipelineImmutableSampler> immutable_samplers;
	Vector<uint64_t> dynamic_buffers;
	bool raster_set_layouts = false;

	struct Version {
		Mutex *mutex = nullptr;
		CharString uniforms;
		CharString vertex_globals;
		CharString compute_globals;
		CharString fragment_globals;
		CharString raygen_globals;
		CharString any_hit_globals;
		CharString closest_hit_globals;
		CharString miss_globals;
		CharString intersection_globals;
		HashMap<StringName, CharString> code_sections;
		Vector<CharString> custom_defines;
		Vector<WorkerThreadPool::GroupID> group_compilation_tasks;
		Vector<bool> group_loaded_from_cache;

		Vector<Vector<uint8_t>> variant_data;
		Vector<uint8_t> variant_recompiled; // The cache had it, but not in a form this device can use.
		Vector<RID> variants;

		bool valid;
		bool dirty;
		bool initialize_needed;
		bool embedded;
	};

	struct CompileData {
		Version *version;
		int group = 0;
		String sha1; // Set when identical code may share compiled variants.
	};

	// Identical code shares its compiled variants while a burst of compiles is in flight
	// (for example, enabling a variant group recompiles every material at once, and many
	// materials carry the same code). Keyed by version sha1 and variant index.
	struct SharedVariant {
		Vector<uint8_t> bytes;
		bool done = false;
	};
	BinaryMutex shared_variants_mutex;
	ConditionVariable shared_variants_cond;
	HashMap<String, SharedVariant> shared_variants;
	uint32_t shared_variants_in_flight = 0;
	bool _compile_variant_shared(uint32_t p_variant, const CompileData &p_data, const String &p_key, Vector<uint8_t> &r_bytes);
	void _compile_variant_publish(const String &p_key, const Vector<uint8_t> &p_bytes);

	// Vector will have the size of SHADER_STAGE_MAX and unused stages will have empty strings.
	void _compile_variant(uint32_t p_variant, CompileData p_data);

	void _initialize_version(Version *p_version);
	void _clear_version(Version *p_version);
	void _compile_version_start(Version *p_version, int p_group);
	void _compile_version_end(Version *p_version, int p_group);
	void _compile_ensure_finished(Version *p_version);
	void _allocate_placeholders(Version *p_version, int p_group);

	RID_Owner<Version, true> version_owner;
	Mutex versions_mutex;
	HashMap<RID, Mutex *> version_mutexes;

	struct StageTemplate {
		struct Chunk {
			enum Type {
				TYPE_VERSION_DEFINES,
				TYPE_MATERIAL_UNIFORMS,
				TYPE_VERTEX_GLOBALS,
				TYPE_FRAGMENT_GLOBALS,
				TYPE_COMPUTE_GLOBALS,
				TYPE_RAYGEN_GLOBALS,
				TYPE_ANY_HIT_GLOBALS,
				TYPE_CLOSEST_HIT_GLOBALS,
				TYPE_MISS_GLOBALS,
				TYPE_INTERSECTION_GLOBALS,
				TYPE_CODE,
				TYPE_TEXT
			};

			Type type;
			StringName code;
			CharString text;
		};
		LocalVector<Chunk> chunks;
	};

	RD::PipelineType pipeline_type = RD::PIPELINE_TYPE_RASTERIZATION;

	String name;

	CharString base_compute_defines;

	String base_sha256;
	LocalVector<String> group_sha256;

	static inline ShaderVersionPairSet shader_versions_embedded_set;
	static inline Mutex shader_versions_embedded_set_mutex;

	bool checked_by_provider = false;
	bool compute_derivatives_needed = false;
	// Every live ShaderRD, for the offline variant check (check_all_variants()).
	static inline LocalVector<ShaderRD *> all_shaders;
	static inline Mutex all_shaders_mutex;

	static String shader_cache_user_dir;
	static String shader_cache_res_dir;
	static bool shader_cache_cleanup_on_start;
	static bool shader_cache_save_compressed;
	static bool shader_cache_save_compressed_zstd;
	static bool shader_cache_save_debug;
	static bool share_identical_compiles;
	bool shader_cache_user_dir_valid = false;
	bool shader_cache_res_dir_valid = false;

	enum StageType {
		STAGE_TYPE_VERTEX,
		STAGE_TYPE_FRAGMENT,
		STAGE_TYPE_COMPUTE,
		STAGE_TYPE_RAYGEN,
		STAGE_TYPE_ANY_HIT,
		STAGE_TYPE_CLOSEST_HIT,
		STAGE_TYPE_MISS,
		STAGE_TYPE_INTERSECTION,
		STAGE_TYPE_CALLABLE,
		STAGE_TYPE_MAX,
	};

	StageTemplate stage_templates[STAGE_TYPE_MAX];
	// The stage sources as given to setup() (the generated classes' static arrays, so they live as long as the
	// program): a shader made from another one's stage reads them (SkyRD's compute variant of the sky shader).
	const char *setup_stage_sources[STAGE_TYPE_MAX] = {};

	void _build_variant_code(StringBuilder &p_builder, uint32_t p_variant, const Version *p_version, const StageTemplate &p_template, const char *p_stage_defines = nullptr);
	bool _is_mesh_variant(uint32_t p_variant) const;
	static String _mesh_stage_from_vertex(const String &p_vertex_source);
	Vector<String> _build_variant_stage_sources(uint32_t p_variant, CompileData p_data, bool p_even_if_disabled = false);

	void _add_stage(const char *p_code, StageType p_stage_type);

	String _version_get_sha1(Version *p_version, bool p_for_export = false) const;
	String _get_cache_file_relative_path(Version *p_version, int p_group, const String &p_api_name, bool p_for_export = false);

	struct SettingDefine {
		String setting;
		SettingDefineFunc define = nullptr;
		String line; // As this launch compiles it.
		String export_line;
	};
	static inline LocalVector<String> device_defines;
	static inline LocalVector<SettingDefine> setting_defines;
	static inline String export_driver; // Empty: this launch's own.
	static String _driver_define(const String &p_driver);
	static String _setting_define_line(const SettingDefine &p_define, const Variant &p_value);
	static String _for_export(const String &p_text);
	String _build_group_sha256(int p_group, const String &p_general_defines) const;
	String _get_cache_file_path(Version *p_version, int p_group, const String &p_api_name, bool p_user_dir);
	void _load_variant_from_cache(uint32_t p_variant, CompileData p_data);
	bool _load_from_cache(Version *p_version, int p_group);
	void _save_to_cache(Version *p_version, int p_group);
	void _initialize_cache();
	void _version_set(Version *p_version, const HashMap<String, String> &p_code, const Vector<String> &p_custom_defines);

protected:
	ShaderRD();
	void setup(const char *p_vertex_code, const char *p_fragment_code, const char *p_compute_code, const char *p_name);
	void setup_raytracing(const char *p_raygen_code, const char *p_any_hit_code, const char *p_closest_hit_code, const char *p_miss_code, const char *p_intersection_code, const char *p_name, const char *p_callable_code = nullptr);

public:
	// The fragment stage source as given to setup() (SkyRD makes its compute variant from it).
	const char *get_fragment_source() const { return setup_stage_sources[STAGE_TYPE_FRAGMENT]; }

	RID version_create(bool p_embedded = true);

	void version_set_code(RID p_version, const HashMap<String, String> &p_code, const String &p_uniforms, const String &p_vertex_globals, const String &p_fragment_globals, const Vector<String> &p_custom_defines);
	void version_set_compute_code(RID p_version, const HashMap<String, String> &p_code, const String &p_uniforms, const String &p_compute_globals, const Vector<String> &p_custom_defines);
	void version_set_raytracing_code(RID p_version, const HashMap<String, String> &p_code, const String &p_uniforms, const String &p_raygen_globals, const String &p_any_hit_globals, const String &p_closest_hit_globals, const String &p_miss_globals, const String &p_intersection_globals, const Vector<String> &p_custom_defines);

	_FORCE_INLINE_ RID version_get_shader(RID p_version, int p_variant) {
		ERR_FAIL_INDEX_V(p_variant, variant_defines.size(), RID());
		ERR_FAIL_COND_V(!variants_enabled[p_variant], RID());

		Version *version = version_owner.get_or_null(p_version);
		ERR_FAIL_NULL_V(version, RID());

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

		uint32_t group = variant_to_group[p_variant];
		if (version->group_compilation_tasks[group] != 0) {
			_compile_version_end(version, group);
		}

		if (!version->valid) {
			return RID();
		}

		return version->variants[p_variant];
	}

	bool version_is_valid(RID p_version);
	bool version_is_group_compiled(RID p_version, int p_group);
	// Whether every enabled group's compiles are over (well or not), so nothing waits for them any more. Never waits.
	bool version_is_compile_finished(RID p_version);

	bool version_free(RID p_version);

	// Enable/disable variants for things that you know won't be used at engine initialization time .
	void set_variant_enabled(int p_variant, bool p_enabled);
	bool is_variant_enabled(int p_variant) const;
	// The shader baker takes a variant that is off because this editor's GPU can't run it: an exported game's GPU may.
	void set_variant_baked_if_disabled(int p_variant);
	bool is_variant_baked(int p_variant) const { return is_variant_enabled(p_variant) || disabled_variants_baked.has(p_variant); }
	int64_t get_variant_count() const;
	int get_variant_to_group(int p_variant) const;

	// Enable/disable groups for things that might be enabled at run time.
	void enable_group(int p_group);
	bool is_group_enabled(int p_group) const;
	// Whether the shader baker takes a group that is enabled. An exported game may never ask for one this editor uses.
	void set_group_baked(int p_group, bool p_baked);
	bool is_group_baked(int p_group) const { return group_enabled[p_group] && !groups_left_out_of_bakes.has(p_group); }
	int64_t get_group_count() const;
	const LocalVector<int> &get_group_to_variants(int p_group) const;

	const String &get_name() const;

	const Vector<uint64_t> &get_dynamic_buffers() const;
	// Compute shaders that bind a raster shader's uniform sets (RD::ShaderStageSPIRVData): call before initialize().
	void set_raster_set_layouts(bool p_enable) { raster_set_layouts = p_enable; }
	bool has_raster_set_layouts() const { return raster_set_layouts; }

	static void shaders_embedded_set_lock();
	static const ShaderVersionPairSet &shaders_embedded_set_get();
	static void shaders_embedded_set_unlock();

	static void set_shader_cache_user_dir(const String &p_dir);
	static const String &get_shader_cache_user_dir();
	static void set_shader_cache_res_dir(const String &p_dir);
	static const String &get_shader_cache_res_dir();
	static void set_shader_cache_save_compressed(bool p_enable);
	static void set_shader_cache_save_compressed_zstd(bool p_enable);
	static void set_shader_cache_save_debug(bool p_enable);
	static void set_share_identical_compiles(bool p_enable);

	// Offline variant check (BERLENGA_SHADER_CHECK, tools/precheck.sh). Compiles every variant of every live version,
	// groups and variants the device left disabled included (mesh shading on a device without it, for example), plus
	// the jobs the registered providers add (the path tracer's variant contexts and hit groups), to SPIR-V and on to
	// the driver's binary container (reflection). Nothing is drawn (the path tracer's
	// provider may build and keep its base RT shaders). Prints one SHADER_CHECK line per
	// failure and returns the failure count. p_dump_dir: when set, each distinct stage's SPIR-V is written there
	// (<hash>.<stage>.spv, index.tsv) for spirv-val, and the sources of failed builds under failed/.
	struct CheckJob {
		String label; // Shader, variant and defines, for the report.
		Vector<String> sources; // Indexed by RD::ShaderStage; empty strings for absent stages.
		Vector<uint64_t> dynamic_buffers;
		bool raster_set_layouts = false;
		bool container = true; // Also build the driver container (all stages of one pipeline together).
	};
	typedef void (*CheckJobProvider)(LocalVector<CheckJob> &r_jobs);
	static void add_check_job_provider(CheckJobProvider p_provider);
	// A shader whose stage sources are only templates until its owner fills them in (the path tracer's raygen
	// shader): the check leaves its raw variants to the owner's provider.
	void set_checked_by_provider(bool p_enable) { checked_by_provider = p_enable; }
	// Metal has no derivatives in compute shaders: the shader baker leaves such a shader out for it.
	void set_needs_compute_derivatives(bool p_enable) { compute_derivatives_needed = p_enable; }
	bool needs_compute_derivatives() const { return compute_derivatives_needed; }
	static int check_all_variants(const String &p_dump_dir = String());

	static Vector<RD::ShaderStageSPIRVData> compile_stages(const Vector<String> &p_stage_sources, const Vector<uint64_t> &p_dynamic_buffers, bool p_raster_set_layouts = false, const RenderingShaderContainerFormat *p_target_format = nullptr);
	static PackedByteArray save_shader_cache_bytes(const LocalVector<int> &p_variants, const Vector<Vector<uint8_t>> &p_variant_data);

	// A line of general defines that follows a project setting: p_define gives the define for a value, or nothing. The
	// shader baker compiles with the values of the platform it exports to, which can differ from the editor's: phones have
	// their own for some, and a project can override any.
	static String setting_define(const String &p_setting, SettingDefineFunc p_define);
	// A line of general defines for a GPU that lacks something nearly every target has. Baked shaders are made without it.
	static String device_define(const String &p_define);
	static Vector<String> get_define_settings();
	static void set_export_settings(const HashMap<String, Variant> &p_values, const String &p_driver);

	// p_for_export: with the values given to set_export_settings(), as the exported project will ask for it.
	Vector<String> version_build_variant_stage_sources(RID p_version, int p_variant, bool p_for_export = false);
	RenderingServerTypes::ShaderNativeSourceCode version_get_native_source_code(RID p_version);
	String version_get_cache_file_relative_path(RID p_version, int p_group, const String &p_api_name, bool p_for_export = false);

	struct DynamicBuffer {
		static uint64_t encode(uint32_t p_set_id, uint32_t p_binding) {
			return uint64_t(p_set_id) << 32ul | uint64_t(p_binding);
		}
	};

	// Dynamic Buffers specifies Which buffers will be persistent/dynamic when used.
	// See DynamicBuffer::encode. We need this argument because SPIR-V does not distinguish between a
	// uniform buffer and a dynamic uniform buffer. At shader level they're the same thing, but the PSO
	// is created slightly differently and they're bound differently.
	// On D3D12 the Root Layout is also different.
	void initialize(const Vector<String> &p_variant_defines, const String &p_general_defines = "", const Vector<RD::PipelineImmutableSampler> &p_immutable_samplers = Vector<RD::PipelineImmutableSampler>(), const Vector<uint64_t> &p_dynamic_buffers = Vector<uint64_t>());
	void initialize(const Vector<VariantDefine> &p_variant_defines, const String &p_general_defines = "", const Vector<RD::PipelineImmutableSampler> &p_immutable_samplers = Vector<RD::PipelineImmutableSampler>(), const Vector<uint64_t> &p_dynamic_buffers = Vector<uint64_t>());

	virtual ~ShaderRD();
};
