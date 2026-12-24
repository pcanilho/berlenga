/**************************************************************************/
/*  material_storage.h                                                    */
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

#include "core/templates/rid_owner.h"
#include "core/templates/self_list.h"
#include "servers/rendering/renderer_rd/pipeline_cache_rd.h"
#include "servers/rendering/renderer_rd/storage_rd/texture_storage.h"
#include "servers/rendering/rendering_server_types.h"
#include "servers/rendering/shader_compiler.h"
#include "servers/rendering/shader_language.h"
#include "servers/rendering/storage/material_storage.h"
#include "servers/rendering/storage/utilities.h"

struct Projection;

namespace RendererRD {

class MaterialStorage : public RendererMaterialStorage {
public:
	// One uniform's value in std140 layout, arrays included, as the material UBOs are filled (the path tracer's
	// material buffers use it for arrays).
	static void fill_std140_uniform(ShaderLanguage::DataType p_type, int p_array_size, const Variant &p_value, uint8_t *r_data, bool p_linear_color);

	enum ShaderType {
		SHADER_TYPE_2D,
		SHADER_TYPE_3D,
		SHADER_TYPE_PARTICLES,
		SHADER_TYPE_SKY,
		SHADER_TYPE_FOG,
		SHADER_TYPE_TEXTURE_BLIT,
		SHADER_TYPE_MAX
	};

	struct ShaderData {
		enum BlendMode {
			BLEND_MODE_MIX,
			BLEND_MODE_ADD,
			BLEND_MODE_SUB,
			BLEND_MODE_MUL,
			BLEND_MODE_ALPHA_TO_COVERAGE,
			BLEND_MODE_PREMULTIPLIED_ALPHA,
			BLEND_MODE_OIT,
			BLEND_MODE_DISABLED
		};

		String path;
		HashMap<StringName, ShaderLanguage::ShaderNode::Uniform> uniforms;
		HashMap<StringName, HashMap<int, RID>> default_texture_params;

		// Region gates (RenderingServer.shader_set_region_gate()): an effect whose regions, global shader parameters, do
		// not reach a draw is compiled out of its pipeline (REGION_REACHn false).
		enum RegionMode : uint8_t {
			REGION_RECT, // vec4: corner x and z, size x and z in metres; none at size 0
			REGION_SQUARE, // vec4: corner x and z, size in metres; none at size 0
			REGION_SET, // everywhere while the parameter is set: a vec4 with z above 0, a texture, a number other than 0
		};
		struct Region {
			StringName global;
			RegionMode mode = REGION_RECT;
			uint8_t gate = 0;
		};
		LocalVector<Region> regions;
		uint32_t region_gates = 0; // bit n: gate n has regions
		// This frame's: the gates open everywhere, and the rects of the others (region_off()).
		uint64_t regions_frame = UINT64_MAX;
		uint32_t regions_everywhere = 0;
		LocalVector<Pair<uint32_t, Rect2>> region_rects;

		void set_region_gate(int p_gate, const PackedStringArray &p_regions);
		// Bit n: no region of gate n reaches the box (world space). Render thread only.
		uint32_t region_off(const AABB &p_world_aabb);

		virtual void set_path_hint(const String &p_hint);
		virtual void set_default_texture_parameter(const StringName &p_name, RID p_texture, int p_index);
		virtual Variant get_default_parameter(const StringName &p_parameter) const;
		virtual void get_shader_uniform_list(List<PropertyInfo> *p_param_list) const;
		virtual void get_instance_param_list(List<RendererMaterialStorage::InstanceShaderParam> *p_param_list) const;
		virtual bool is_parameter_texture(const StringName &p_param) const;

		virtual void set_code(const String &p_Code) = 0;
		virtual bool requires_custom_rt_hit_group() const { return false; }
		// Optional follow-up to `set_code` carrying the RT-preprocessed source.
		// Default no-op; RT-aware subclasses override to extract RT-side
		// classification flags.
		virtual void set_code_rt(const String &p_code_rt) {}
		virtual bool is_animated() const = 0;
		virtual bool casts_shadows() const = 0;
		// Compiled as if the camera cut-out never opened (_open_camera_cutout()).
		virtual bool leaves_camera_cutout_out() const { return false; }
		// The uniforms that decide where a caster of this shader stands in a shadow map: those its vertex() reads if it
		// moves vertices, and all it reads if it cuts pixels out.
		HashSet<StringName> shadow_inputs;
		// A caster shaped by where the main camera stands (thinned or grown with distance) moves with it.
		bool shadow_follows_main_camera() const { return shadow_inputs.has(SNAME("MAIN_CAM_INV_VIEW_MATRIX")); }
		// p_cuts_out: in the shadow passes too, so not BaseMaterial3D's camera cut-out (shader_discards_only_for_camera_cutout()).
		void set_shadow_inputs(const ShaderCompiler::GeneratedCode &p_code, const String &p_source, bool p_moves_vertices, bool p_cuts_out);
		virtual RenderingServerTypes::ShaderNativeSourceCode get_native_source_code() const = 0;
		virtual Pair<ShaderRD *, RID> get_native_shader_and_version() const = 0;

		virtual ~ShaderData() {}

		static RD::PipelineColorBlendState::Attachment blend_mode_to_blend_attachment(BlendMode p_mode);
		static bool blend_mode_uses_blend_alpha(BlendMode p_mode);
	};

	struct MaterialData {
		Vector<RendererRD::TextureStorage::RenderTarget *> render_target_cache;
		void update_uniform_buffer(const HashMap<StringName, ShaderLanguage::ShaderNode::Uniform> &p_uniforms, const uint32_t *p_uniform_offsets, const HashMap<StringName, Variant> &p_parameters, uint8_t *p_buffer, uint32_t p_buffer_size, bool p_use_linear_color);
		void update_textures(const HashMap<StringName, Variant> &p_parameters, const HashMap<StringName, HashMap<int, RID>> &p_default_textures, const Vector<ShaderCompiler::GeneratedCode::Texture> &p_texture_uniforms, RID *p_textures, bool p_use_linear_color, bool p_3d_material);
		void set_as_used();
		RID get_default_texture_id(ShaderLanguage::DataType p_type, ShaderLanguage::ShaderNode::Uniform::Hint p_hint);

		virtual void set_render_priority(int p_priority) = 0;
		virtual void set_next_pass(RID p_pass) = 0;
		virtual bool update_parameters(const HashMap<StringName, Variant> &p_parameters, bool p_uniform_dirty, bool p_textures_dirty) = 0;
		virtual ~MaterialData();

		//to be used internally by update_parameters, in the most common configuration of material parameters
		bool update_parameters_uniform_set(const HashMap<StringName, Variant> &p_parameters, bool p_uniform_dirty, bool p_textures_dirty, const HashMap<StringName, ShaderLanguage::ShaderNode::Uniform> &p_uniforms, const uint32_t *p_uniform_offsets, const Vector<ShaderCompiler::GeneratedCode::Texture> &p_texture_uniforms, const HashMap<StringName, HashMap<int, RID>> &p_default_texture_params, uint32_t p_ubo_size, RID &r_uniform_set, RID p_shader, uint32_t p_shader_uniform_set, bool p_use_linear_color, bool p_3d_material);
		void free_parameters_uniform_set(RID p_uniform_set);
		// The same parameters as a cached uniform set made for another shader with the same set (the sky's compute
		// variant: Vulkan set layouts carry their stages, so a raster set does not bind to a compute pipeline). Call
		// after update_parameters_uniform_set; an invalid RID when the material has no parameters set.
		RID get_parameters_uniform_set_for_shader(RID p_shader, uint32_t p_shader_uniform_set, const Vector<ShaderCompiler::GeneratedCode::Texture> &p_texture_uniforms, uint32_t p_ubo_size, bool p_use_linear_color);
		// Another uniform set over the same uniform buffer and textures update_parameters_uniform_set() keeps, for a second
		// shader compiled from the same code with the same layout (a compute pass running one of its functions).
		RID create_sibling_uniform_set(const Vector<ShaderCompiler::GeneratedCode::Texture> &p_texture_uniforms, uint32_t p_ubo_size, RID p_shader, uint32_t p_shader_uniform_set, bool p_use_linear_color);
		RID material_feedback_rid;

	private:
		friend class MaterialStorage;

		RID self;
		List<RID>::Element *global_buffer_E = nullptr;
		List<RID>::Element *global_texture_E = nullptr;
		uint64_t global_textures_pass = 0;
		HashMap<StringName, uint64_t> used_global_textures;

		//internally by update_parameters_uniform_set
		Vector<uint8_t> ubo_data[2]; // 0: linear buffer; 1: sRGB buffer.
		RID uniform_buffer[2]; // 0: linear buffer; 1: sRGB buffer.
		Vector<RID> texture_cache;

		Vector<RD::Uniform> _get_parameters_uniforms(const Vector<ShaderCompiler::GeneratedCode::Texture> &p_texture_uniforms, uint32_t p_ubo_size, bool p_use_linear_color);
	};

	struct Samplers {
		RID rids[RSE::CANVAS_ITEM_TEXTURE_FILTER_MAX][RSE::CANVAS_ITEM_TEXTURE_REPEAT_MAX];
		float mipmap_bias = 0.0f;
		bool use_nearest_mipmap_filter = false;
		int anisotropic_filtering_level = 2;

		_FORCE_INLINE_ RID get_sampler(RSE::CanvasItemTextureFilter p_filter, RSE::CanvasItemTextureRepeat p_repeat) const {
			return rids[p_filter][p_repeat];
		}

		template <typename Collection>
		void append_uniforms(Collection &p_uniforms, int p_first_index) const;
		bool is_valid() const;
		bool is_null() const;
	};

	/* Texture Blit Shader */

	struct TexBlitShaderData : public ShaderData {
		bool valid;
		RID version;

		PipelineCacheRD pipelines[4];
		Vector<ShaderCompiler::GeneratedCode::Texture> texture_uniforms;

		Vector<uint32_t> ubo_offsets;
		uint32_t ubo_size;

		String code;

		BlendMode blend_mode;

		virtual void set_code(const String &p_Code);
		virtual bool is_animated() const;
		virtual bool casts_shadows() const;
		virtual RenderingServerTypes::ShaderNativeSourceCode get_native_source_code() const;
		virtual Pair<ShaderRD *, RID> get_native_shader_and_version() const;

		TexBlitShaderData();
		virtual ~TexBlitShaderData();
	};

	ShaderData *_create_tex_blit_shader_func();
	static MaterialStorage::ShaderData *_create_tex_blit_shader_funcs() {
		return get_singleton()->_create_tex_blit_shader_func();
	}

	struct TexBlitMaterialData : public MaterialData {
		TexBlitShaderData *shader_data = nullptr;
		RID uniform_set;
		bool uniform_set_updated;

		virtual void set_render_priority(int p_priority) {}
		virtual void set_next_pass(RID p_pass) {}
		virtual bool update_parameters(const HashMap<StringName, Variant> &p_parameters, bool p_uniform_dirty, bool p_textures_dirty);
		virtual ~TexBlitMaterialData();
	};

	MaterialData *_create_tex_blit_material_func(ShaderData *p_shader);
	static MaterialStorage::MaterialData *_create_tex_blit_material_funcs(MaterialStorage::ShaderData *p_shader) {
		return get_singleton()->_create_tex_blit_material_func(static_cast<TexBlitShaderData *>(p_shader));
	}

private:
	static MaterialStorage *singleton;

	/* Samplers */

	Samplers default_samplers;

	/* Buffers */

	RID quad_index_buffer;
	RID quad_index_array;

	/* GLOBAL SHADER UNIFORM API */

	struct GlobalShaderUniforms {
		enum {
			BUFFER_DIRTY_REGION_SIZE = 1024
		};
		struct Variable {
			HashSet<RID> texture_materials; // materials using this

			RSE::GlobalShaderParameterType type;
			Variant value;
			Variant override;
			int32_t buffer_index; //for vectors
			int32_t buffer_elements; //for vectors
			// Textures: the one materials are built with. value and override may change any number of times in a
			// frame; _apply_global_textures() settles them once and only requeues materials if this one changed.
			RID applied_texture;
			bool texture_dirty = false;
			// global_shader_parameter_set_region(): the world's XZ rectangle vertex() results depend on it in.
			bool has_region = false;
			Rect2 region;

			RID get_texture() const {
				const RID override_rid = override;
				return override_rid.is_valid() ? override_rid : RID(value);
			}
		};

		HashMap<StringName, Variable> variables;

		struct Value {
			float x;
			float y;
			float z;
			float w;
		};

		struct ValueInt {
			int32_t x;
			int32_t y;
			int32_t z;
			int32_t w;
		};

		struct ValueUInt {
			uint32_t x;
			uint32_t y;
			uint32_t z;
			uint32_t w;
		};

		struct ValueUsage {
			uint32_t elements = 0;
		};

		List<RID> materials_using_buffer;
		List<RID> materials_using_texture;
		LocalVector<StringName> dirty_textures; // Variables whose texture was set since _apply_global_textures().

		RID buffer;
		Value *buffer_values = nullptr;
		ValueUsage *buffer_usage = nullptr;
		bool *buffer_dirty_regions = nullptr;
		uint32_t buffer_dirty_region_count = 0;

		uint32_t buffer_size;

		bool must_update_texture_materials = false;
		bool must_update_buffer_materials = false;

		HashMap<RID, int32_t> instance_buffer_pos;
		uint64_t instance_version = 0;
	} global_shader_uniforms;

	int32_t _global_shader_uniform_allocate(uint32_t p_elements);
	void _global_shader_uniform_store_in_buffer(int32_t p_index, RSE::GlobalShaderParameterType p_type, const Variant &p_value);
	void _global_shader_uniform_mark_buffer_dirty(int32_t p_index, int32_t p_elements);

	/* SHADER API */

	struct Material;

	struct Shader {
		Mutex *mutex = nullptr;
		ShaderData *data = nullptr;
		String code;
		// Same source preprocessed with `RT=1`. Set by `shader_set_code_rt`.
		String code_rt;
		// 128-bit identity of the source RT hit groups are built from: code_rt, or code when there is none.
		// Zero when both are empty. Kept current by update_rt_hashes.
		uint64_t code_rt_hash = 0;
		uint64_t code_rt_hash_b = 0;
		bool builtin_standard_3d = false; // Generated by BaseMaterial3D.
		uint32_t rt_named_features = 0; // RTNamedFeature bits of the same source. Kept current by update_rt_hashes.
		uint32_t owner_count = 0; // owners.size(), under rt_named_shaders_mutex.
		String path_hint;
		ShaderType type;
		HashMap<StringName, HashMap<int, RID>> default_texture_parameter;
		HashMap<int, PackedStringArray> region_gates;
		HashSet<Material *> owners;
		bool embedded = false;

		// Call whenever code or code_rt changes.
		void update_rt_hashes();
	};

	HashSet<Shader *> rt_named_shaders; // Shaders with rt_named_features.
	mutable BinaryMutex rt_named_shaders_mutex; // Taken after a shader's own mutex.
	void _shader_update_rt_named(Shader *p_shader); // After its code or its owners change.

	typedef ShaderData *(*ShaderDataRequestFunction)();
	ShaderDataRequestFunction shader_data_request_func[SHADER_TYPE_MAX];

	mutable RID_Owner<Shader, true> shader_owner;
	HashSet<RID> embedded_set;
	Mutex embedded_set_mutex;
	Shader *get_shader(RID p_rid) { return shader_owner.get_or_null(p_rid); }

	/* MATERIAL API */

	typedef MaterialData *(*MaterialDataRequestFunction)(ShaderData *);

	struct Material {
		RID self;
		MaterialData *data = nullptr;
		Shader *shader = nullptr;
		//shortcut to shader data and type
		ShaderType shader_type = SHADER_TYPE_MAX;
		uint32_t shader_id = 0;
		bool uniform_dirty = false;
		bool texture_dirty = false;
		HashMap<StringName, Variant> params;
		int32_t priority = 0;
		RID next_pass;
		SelfList<Material> update_element;

		uint16_t rt_invalidation_counter = 0; // Bump on param changes for RT cache invalidation.
		int64_t rt_state_bits = 0; // Its RTBaseMaterialState parameter, counted in rt_state_bit_users.

		Dependency dependency;

		Material() :
				update_element(this) {}
	};

	MaterialDataRequestFunction material_data_request_func[SHADER_TYPE_MAX];
	mutable RID_Owner<Material, true> material_owner;
	Material *get_material(RID p_rid) { return material_owner.get_or_null(p_rid); }

	SelfList<Material>::List material_update_list;
	Mutex material_update_list_mutex;

	SafeNumeric<uint64_t> material_rt_version; // Materials are created on loading threads too.
	void _material_rt_invalidate(Material *p_material);
	// How many materials hold each bit of RTBaseMaterialState (BaseMaterial3D's packed switches), and the bits
	// at least one holds: the path tracer compiles out the features none holds.
	uint32_t rt_state_bit_users[64] = {};
	uint64_t rt_state_bits_in_use = 0;
	void _material_set_rt_state_bits(Material *p_material, int64_t p_bits);

	static void _material_uniform_set_erased(void *p_material);

public:
	static MaterialStorage *get_singleton();

	MaterialStorage();
	virtual ~MaterialStorage();

	bool free(RID p_rid);

	/* Helpers */

	static _FORCE_INLINE_ void store_transform(const Transform3D &p_mtx, float *p_array) {
		p_array[0] = p_mtx.basis.rows[0][0];
		p_array[1] = p_mtx.basis.rows[1][0];
		p_array[2] = p_mtx.basis.rows[2][0];
		p_array[3] = 0;
		p_array[4] = p_mtx.basis.rows[0][1];
		p_array[5] = p_mtx.basis.rows[1][1];
		p_array[6] = p_mtx.basis.rows[2][1];
		p_array[7] = 0;
		p_array[8] = p_mtx.basis.rows[0][2];
		p_array[9] = p_mtx.basis.rows[1][2];
		p_array[10] = p_mtx.basis.rows[2][2];
		p_array[11] = 0;
		p_array[12] = p_mtx.origin.x;
		p_array[13] = p_mtx.origin.y;
		p_array[14] = p_mtx.origin.z;
		p_array[15] = 1;
	}

	static _FORCE_INLINE_ void store_basis_3x4(const Basis &p_mtx, float *p_array) {
		p_array[0] = p_mtx.rows[0][0];
		p_array[1] = p_mtx.rows[1][0];
		p_array[2] = p_mtx.rows[2][0];
		p_array[3] = 0;
		p_array[4] = p_mtx.rows[0][1];
		p_array[5] = p_mtx.rows[1][1];
		p_array[6] = p_mtx.rows[2][1];
		p_array[7] = 0;
		p_array[8] = p_mtx.rows[0][2];
		p_array[9] = p_mtx.rows[1][2];
		p_array[10] = p_mtx.rows[2][2];
		p_array[11] = 0;
	}

	static _FORCE_INLINE_ void store_transform_3x3(const Basis &p_mtx, float *p_array) {
		p_array[0] = p_mtx.rows[0][0];
		p_array[1] = p_mtx.rows[1][0];
		p_array[2] = p_mtx.rows[2][0];
		p_array[3] = 0;
		p_array[4] = p_mtx.rows[0][1];
		p_array[5] = p_mtx.rows[1][1];
		p_array[6] = p_mtx.rows[2][1];
		p_array[7] = 0;
		p_array[8] = p_mtx.rows[0][2];
		p_array[9] = p_mtx.rows[1][2];
		p_array[10] = p_mtx.rows[2][2];
		p_array[11] = 0;
	}

	static _FORCE_INLINE_ void store_transform_transposed_3x4(const Transform3D &p_mtx, float *p_array) {
		p_array[0] = p_mtx.basis.rows[0][0];
		p_array[1] = p_mtx.basis.rows[0][1];
		p_array[2] = p_mtx.basis.rows[0][2];
		p_array[3] = p_mtx.origin.x;
		p_array[4] = p_mtx.basis.rows[1][0];
		p_array[5] = p_mtx.basis.rows[1][1];
		p_array[6] = p_mtx.basis.rows[1][2];
		p_array[7] = p_mtx.origin.y;
		p_array[8] = p_mtx.basis.rows[2][0];
		p_array[9] = p_mtx.basis.rows[2][1];
		p_array[10] = p_mtx.basis.rows[2][2];
		p_array[11] = p_mtx.origin.z;
	}

	static _FORCE_INLINE_ void store_camera(const Projection &p_mtx, float *p_array) {
		for (int i = 0; i < 4; i++) {
			for (int j = 0; j < 4; j++) {
				p_array[i * 4 + j] = p_mtx.columns[i][j];
			}
		}
	}

	static _FORCE_INLINE_ void store_soft_shadow_kernel(const float *p_kernel, float *p_array) {
		for (int i = 0; i < 128; i++) {
			p_array[i] = p_kernel[i];
		}
	}

	// http://andrewthall.org/papers/df64_qf128.pdf
#ifdef REAL_T_IS_DOUBLE
	static _FORCE_INLINE_ void split_double(double a, float *a_hi, float *a_lo) {
		const double SPLITTER = (1 << 29) + 1;
		double t = a * SPLITTER;
		double t_hi = t - (t - a);
		double t_lo = a - t_hi;
		*a_hi = (float)t_hi;
		*a_lo = (float)t_lo;
	}
#endif

	/* Samplers */

	Samplers samplers_rd_allocate(float p_mipmap_bias = 0.0f, RSE::ViewportAnisotropicFiltering anisotropic_filtering_level = RSE::ViewportAnisotropicFiltering::VIEWPORT_ANISOTROPY_4X) const;
	void samplers_rd_free(Samplers &p_samplers) const;

	_FORCE_INLINE_ RID sampler_rd_get_default(RSE::CanvasItemTextureFilter p_filter, RSE::CanvasItemTextureRepeat p_repeat) {
		return default_samplers.get_sampler(p_filter, p_repeat);
	}

	_FORCE_INLINE_ const Samplers &samplers_rd_get_default() const {
		return default_samplers;
	}

	/* Buffers */

	RID get_quad_index_array() { return quad_index_array; }

	/* GLOBAL SHADER UNIFORM API */

	void _update_global_shader_uniforms();

	virtual void global_shader_parameter_add(const StringName &p_name, RSE::GlobalShaderParameterType p_type, const Variant &p_value) override;
	virtual void global_shader_parameter_remove(const StringName &p_name) override;
	virtual Vector<StringName> global_shader_parameter_get_list() const override;

	virtual void global_shader_parameter_set(const StringName &p_name, const Variant &p_value) override;
	virtual void global_shader_parameter_set_override(const StringName &p_name, const Variant &p_value) override;
	virtual void global_shader_parameter_set_region(const StringName &p_name, const Rect2 &p_region) override;
	virtual Variant global_shader_parameter_get(const StringName &p_name) const override;
	virtual RSE::GlobalShaderParameterType global_shader_parameter_get_type(const StringName &p_name) const override;
	RSE::GlobalShaderParameterType global_shader_parameter_get_type_internal(const StringName &p_name) const;
	// Render-thread read without the editor-only guard (the path tracer reads WeatherMap3D globals).
	Variant global_shader_parameter_get_internal(const StringName &p_name) const;

	virtual void global_shader_parameters_load_settings(bool p_load_textures = true) override;
	virtual void global_shader_parameters_clear() override;

	virtual int32_t global_shader_parameters_instance_allocate(RID p_instance, int p_count) override;
	virtual void global_shader_parameters_instance_free(RID p_instance) override;
	virtual void global_shader_parameters_instance_update(RID p_instance, int p_index, const Variant &p_value, int p_flags_count = 0) override;
	// Advances whenever any instance's slice of the global uniform buffer is allocated, freed or written.
	uint64_t global_shader_parameters_instance_get_version() const { return global_shader_uniforms.instance_version; }

	RID global_shader_uniforms_get_storage_buffer() const;
	// Returns the override (or value) RID for a global texture parameter, or RID() if not found.
	RID global_shader_uniform_get_texture(const StringName &p_name) const;
	// Null: no region set, the uniform reaches everything.
	const Rect2 *global_shader_uniform_get_region(const StringName &p_name) const;
	// Returns the buffer index for a scalar/vector global shader parameter, or -1 if not found.
	int32_t global_shader_uniform_get_buffer_index(const StringName &p_name) const;

	/* SHADER API */

	bool owns_shader(RID p_rid) { return shader_owner.owns(p_rid); }

	virtual RID shader_allocate() override;
	virtual void shader_initialize(RID p_shader, bool p_embedded = true) override;
	virtual void shader_free(RID p_rid) override;

	virtual void shader_set_code(RID p_shader, const String &p_code) override;
	virtual void shader_set_code_rt(RID p_shader, const String &p_code_rt) override;
	virtual void shader_set_builtin_standard_3d(RID p_shader, bool p_enabled) override;
	virtual void shader_set_path_hint(RID p_shader, const String &p_path) override;
	virtual void shader_set_region_gate(RID p_shader, int p_gate, const PackedStringArray &p_regions) override;
	virtual String shader_get_code(RID p_shader) const override;
	virtual void get_shader_parameter_list(RID p_shader, List<PropertyInfo> *p_param_list) const override;

	virtual void shader_set_default_texture_parameter(RID p_shader, const StringName &p_name, RID p_texture, int p_index) override;
	virtual RID shader_get_default_texture_parameter(RID p_shader, const StringName &p_name, int p_index) const override;
	virtual Variant shader_get_parameter_default(RID p_shader, const StringName &p_param) const override;
	void shader_set_data_request_function(ShaderType p_shader_type, ShaderDataRequestFunction p_function);
	ShaderData *shader_get_data(RID p_shader) const;

	virtual RenderingServerTypes::ShaderNativeSourceCode shader_get_native_source_code(RID p_shader) const override;
	virtual void shader_embedded_set_lock() override;
	virtual const HashSet<RID> &shader_embedded_set_get() const override;
	virtual void shader_embedded_set_unlock() override;

	/* MATERIAL API */

	bool owns_material(RID p_rid) { return material_owner.owns(p_rid); }

	void _material_queue_update(Material *material, bool p_uniform, bool p_texture);
	void _update_queued_materials();

	// The camera cut-out (global camera_cutout) has been open at some time. Until then a renderer without a depth prepass
	// may compile a shader without the cut-out's discard, for the early depth test; at the first opening those are
	// compiled again, before anything is drawn.
	SafeFlag camera_cutout_opened;
	SafeFlag camera_cutout_left_out; // some shader was compiled so
	void _open_camera_cutout();

	// Parameters set since the last notify_shadow_shapes() that shape a caster (ShaderData::shadow_inputs), and the
	// shaders reading each global one.
	Mutex shadow_shape_mutex;
	HashSet<RID> shadow_shape_materials;
	HashSet<StringName> shadow_shape_globals;
	HashMap<StringName, HashSet<RID>> shadow_global_shaders;
	void _shadow_globals_update(RID p_shader, const ShaderData *p_data);
	void _global_shadow_shape_changed(const StringName &p_name);
	void _global_texture_mark_dirty(const StringName &p_name, GlobalShaderUniforms::Variable &r_variable);
	void _apply_global_textures();

	virtual RID material_allocate() override;
	virtual void material_initialize(RID p_material) override;
	virtual void material_free(RID p_rid) override;

	virtual void material_set_shader(RID p_material, RID p_shader) override;
	ShaderData *material_get_shader_data(RID p_material);

	String material_get_shader_code(RID p_material) const;
	// Falls back to raster code when no RT variant is set.
	String material_get_shader_code_rt(RID p_material) const;
	// Halves of the cached 128-bit identity of the material's RT shader source (see Shader::code_rt_hash).
	uint64_t material_get_shader_code_rt_hash(RID p_material) const;
	uint64_t material_get_shader_code_rt_hash_b(RID p_material) const;
	// Both, for code that no material holds.
	static void shader_code_rt_hash(const String &p_code, uint64_t &r_a, uint64_t &r_b);

	virtual void material_set_param(RID p_material, const StringName &p_param, const Variant &p_value) override;
	virtual Variant material_get_param(RID p_material, const StringName &p_param) const override;

	virtual void material_set_next_pass(RID p_material, RID p_next_material) override;
	virtual void material_set_render_priority(RID p_material, int priority) override;

	virtual bool material_is_animated(RID p_material) override;
	virtual bool material_shadow_follows_camera(RID p_material) override;
	virtual void notify_shadow_shapes() override;
	virtual bool material_casts_shadows(RID p_material) override;
	virtual RSE::CullMode material_get_cull_mode(RID p_material) const override;

	virtual void material_get_instance_shader_parameters(RID p_material, List<InstanceShaderParam> *r_parameters) override;

	virtual void material_update_dependency(RID p_material, DependencyTracker *p_instance) override;

	void material_set_data_request_function(ShaderType p_shader_type, MaterialDataRequestFunction p_function);
	MaterialDataRequestFunction material_get_data_request_function(ShaderType p_shader_type);

	_FORCE_INLINE_ uint32_t material_get_shader_id(RID p_material) {
		Material *material = material_owner.get_or_null(p_material);
		return material->shader_id;
	}

	_FORCE_INLINE_ MaterialData *material_get_data(RID p_material, ShaderType p_shader_type) {
		Material *material = material_owner.get_or_null(p_material);
		if (!material || material->shader_type != p_shader_type) {
			return nullptr;
		} else {
			return material->data;
		}
	}

	_FORCE_INLINE_ uint32_t num_materials() const {
		return material_owner.get_rid_count();
	}

	_FORCE_INLINE_ uint16_t material_get_rt_invalidation_counter(RID p_material) const {
		Material *material = material_owner.get_or_null(p_material);
		if (!material) {
			return 0;
		}
		return material->rt_invalidation_counter;
	}

	// Advances whenever any material's rt_invalidation_counter changes.
	uint64_t material_get_rt_version() const { return material_rt_version.get(); }
	uint64_t material_get_rt_state_bits_in_use() const { return rt_state_bits_in_use; }
	// Path tracer features a custom shader's text names, before any of its materials is traced (and its shader parsed for
	// the hit group). BaseMaterial3D's are counted in the state bits above.
	enum RTNamedFeature : uint32_t {
		RT_NAMED_MEDIUM = 1, // TRANSMISSION and IOR: can bound a medium.
		RT_NAMED_SUBSURFACE = 2, // SSS_STRENGTH.
	};
	// The features named by the custom shaders at least one material uses.
	uint32_t material_get_rt_named_features_in_use() const;

	// CPU copy of the global uniform buffer, four floats per element; instance uniforms start at their shader_uniforms_offset.
	_FORCE_INLINE_ Span<const float> global_shader_uniforms_get_values() const {
		return Span<const float>(&global_shader_uniforms.buffer_values->x, global_shader_uniforms.buffer_size * 4);
	}

	// CPU copy of one scalar/vector global shader parameter, four floats per element; empty if not found or a texture.
	_FORCE_INLINE_ Span<const float> global_shader_uniform_get_values(const StringName &p_name) const {
		const GlobalShaderUniforms::Variable *variable = global_shader_uniforms.variables.getptr(p_name);
		if (!variable || variable->buffer_index < 0) {
			return Span<const float>();
		}
		return Span<const float>(&global_shader_uniforms.buffer_values[variable->buffer_index].x, variable->buffer_elements * 4);
	}

	_FORCE_INLINE_ bool material_is_builtin_standard_3d(RID p_material) const {
		Material *material = material_owner.get_or_null(p_material);
		return material && material->shader && material->shader->builtin_standard_3d;
	}

	// Whether no pixel of an ordinary frame is discarded while the camera cut-out is shut: every discard stands in an if of
	// its own whose condition is the cut-out's or starts with IN_BAKE_PASS.
	static bool shader_discards_only_for_camera_cutout_or_bake(const String &p_code);

	// Whether every discard in a spatial shader is BaseMaterial3D's camera cut-out, which it guards with
	// !IN_SHADOW_PASS. Such a shader still discards in the camera's colour and depth passes, but its shadow maps can
	// use the shared shadow material, as before the cut-out. A `discard` anywhere else in the code says no.
	static bool shader_discards_only_for_camera_cutout(const String &p_code) {
		// Only BaseMaterial3D's own guarded form counts: a cut-out that skips shadow passes.
		static const char *guarded = "if (!IN_SHADOW_PASS && camera_cutout.w > 0.0 && camera_cutout_discard(";
		int calls = 0;
		for (int i = p_code.find(guarded); i >= 0; i = p_code.find(guarded, i + 1)) {
			calls++;
		}
		if (calls == 0) {
			return false;
		}
		int discards = 0;
		const char32_t *c = p_code.get_data();
		const int len = p_code.length();
		// Statements only: the word in a comment (BaseMaterial3D's own cut-out code explains its discard in one) is not
		// one, and counting it made every shader built from a BaseMaterial3D's code alpha-tested in the path tracer.
		int comment = 0; // 1: to the line's end, 2: to */.
		for (int i = 0; i < len; i++) {
			if (comment == 1) {
				comment = c[i] == '\n' ? 0 : 1;
				continue;
			}
			if (comment == 2) {
				if (c[i] == '*' && i + 1 < len && c[i + 1] == '/') {
					comment = 0;
					i++;
				}
				continue;
			}
			if (c[i] == '/' && i + 1 < len && (c[i + 1] == '/' || c[i + 1] == '*')) {
				comment = c[i + 1] == '/' ? 1 : 2;
				i++;
				continue;
			}
			if (c[i] == 'd' && i + 7 <= len && p_code.substr(i, 7) == "discard") {
				const bool word_start = i == 0 || !is_ascii_identifier_char(c[i - 1]);
				const bool word_end = i + 7 >= len || !is_ascii_identifier_char(c[i + 7]);
				if (word_start && word_end) {
					discards++;
				}
				i += 6;
			}
		}
		return discards <= calls;
	}

	// Whether the camera cut-out leaves this shader's shadow alone, whatever else it cuts: every call of
	// camera_cutout_discard() stands behind a !IN_SHADOW_PASS on its own line.
	static bool shader_camera_cutout_skips_shadows(const String &p_code) {
		static const char *call = "camera_cutout_discard(";
		bool any = false;
		for (int i = p_code.find(call); i >= 0; i = p_code.find(call, i + 1)) {
			const int line = p_code.rfind_char('\n', i) + 1;
			const String before = p_code.substr(line, i - line);
			if (before.strip_edges() == "bool") {
				continue; // Its definition.
			}
			if (!before.contains("if (!IN_SHADOW_PASS && ")) {
				return false;
			}
			any = true;
		}
		return any;
	}

	// Whether the material's shader cuts itself round the player (BaseMaterial3D camera_cutout, or a shader that
	// calls camera_cutout_discard()): the path tracer's camera rays pass it in the cut-out as raster discards it.
	_FORCE_INLINE_ bool material_uses_camera_cutout(RID p_material) const {
		Material *material = material_owner.get_or_null(p_material);
		if (!material || !material->shader) {
			return false;
		}
		const String &code = material->shader->code;
		const int first = code.find("camera_cutout_discard(");
		return first >= 0 && code.find("camera_cutout_discard(", first + 1) >= 0;
	}

	// Returns whether the material needs its generated shader evaluated outside HG0.
	_FORCE_INLINE_ bool material_requires_custom_rt_hit_group(RID p_material) const {
		Material *material = material_owner.get_or_null(p_material);
		return material && material->shader && material->shader->data &&
				material->shader->data->requires_custom_rt_hit_group();
	}
};

} // namespace RendererRD
