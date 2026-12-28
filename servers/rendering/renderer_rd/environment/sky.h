/**************************************************************************/
/*  sky.h                                                                 */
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

#include "core/object/worker_thread_pool.h"
#include "core/templates/rid_owner.h"
#include "servers/rendering/renderer_rd/pipeline_cache_rd.h"
#include "servers/rendering/renderer_rd/shaders/environment/sky.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/environment/sky_hidden_mask.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/environment/sky_reproject.glsl.gen.h"
#include "servers/rendering/renderer_rd/storage_rd/render_buffer_custom_data_rd.h"
#include "servers/rendering/renderer_rd/storage_rd/material_storage.h"
#include "servers/rendering/renderer_scene_render.h"
#include "servers/rendering/rendering_device.h"
#include "servers/rendering/rendering_server_types.h"
#include "servers/rendering/shader_compiler.h"

// Forward declare RendererSceneRenderRD so we can pass it into some of our methods, these classes are pretty tightly bound
class RendererSceneRenderRD;
class RenderDataRD;
class RenderSceneBuffersRD;

// The sky shader's fragment stage as a compute shader (docs/ideas/async-sky.md): made at start-up from SkyShaderRD's own
// fragment source, so it follows every change to sky.glsl. Quads of 2 x 2 invocations give derivatives
// (compute shader derivatives); gl_FragCoord comes from the invocation; outputs go through imageStore.
class SkyComputeShaderRD : public ShaderRD {
	CharString compute_code; // setup() keeps a pointer to it.

public:
	// False if the fragment source no longer has the shape the conversion expects (the sky then stays raster).
	bool setup_from_sky(const ShaderRD &p_sky_shader);
	// The same conversion for the generated user code and globals.
	static String convert_code(const String &p_code);
};

namespace RendererRD {

class SkyRD {
public:
	enum SkySet {
		SKY_SET_UNIFORMS,
		SKY_SET_MATERIAL,
		SKY_SET_TEXTURES,
		SKY_SET_FOG,
	};

	const int SAMPLERS_BINDING_FIRST_INDEX = 4;

	// Skys need less info from Directional Lights than the normal shaders
	struct SkyDirectionalLightData {
		float direction[3];
		float energy;
		float color[3];
		float size;
		uint32_t enabled;
		uint32_t pad[3];
	};

private:
	RD::DataFormat texture_format = RD::DATA_FORMAT_R16G16B16A16_SFLOAT; // The radiance map: light only, no alpha on Mobile.
	// What a sky shader draws at half or quarter resolution keeps its alpha: the opacity of clouds, which the full
	// resolution pass lays over the rest. The 32-bit formats have 2 bits for it, or none.
	static constexpr RD::DataFormat LAYER_FORMAT = RD::DATA_FORMAT_R16G16B16A16_SFLOAT;

	enum SkyTextureSetVersion {
		SKY_TEXTURE_SET_BACKGROUND,
		SKY_TEXTURE_SET_HALF_RES,
		SKY_TEXTURE_SET_QUARTER_RES,
		SKY_TEXTURE_SET_OCTMAP,
		SKY_TEXTURE_SET_OCTMAP_HALF_RES,
		SKY_TEXTURE_SET_OCTMAP_QUARTER_RES,
		SKY_TEXTURE_SET_PANORAMA, // The far panorama's own pass (it reads no panorama).
		SKY_TEXTURE_SET_MAX
	};

	enum SkyVersion {
		SKY_VERSION_BACKGROUND,
		SKY_VERSION_HALF_RES,
		SKY_VERSION_QUARTER_RES,
		SKY_VERSION_OCTMAP,
		SKY_VERSION_OCTMAP_HALF_RES,
		SKY_VERSION_OCTMAP_QUARTER_RES,

		SKY_VERSION_BACKGROUND_MULTIVIEW,
		SKY_VERSION_HALF_RES_MULTIVIEW,
		SKY_VERSION_QUARTER_RES_MULTIVIEW,

		SKY_VERSION_MAX
	};

	// The sky's compute variants (single view; of the radiance map passes, the time-sliced half resolution band).
	enum SkyComputeVersion {
		SKY_COMPUTE_VERSION_HALF_RES,
		SKY_COMPUTE_VERSION_QUARTER_RES,
		SKY_COMPUTE_VERSION_OCTMAP_HALF_RES, // A time-sliced band of the radiance map's half resolution pass.
		SKY_COMPUTE_VERSION_PANORAMA, // A band of columns of the far panorama (rendering/environment/sky/far_panorama).
		SKY_COMPUTE_VERSION_MAX
	};
	static constexpr uint32_t SKY_COMPUTE_SET_OUTPUT = 4; // The compute variants' storage images (after SKY_SET_FOG).

	struct SkyPushConstant {
		float orientation[12]; // 48 - 48
		float projection[4]; // 16 - 64
		float position[3]; // 12 - 76
		float time; // 4 - 80
		float border_size[2]; // 8 - 88
		float luminance_multiplier; // 4 - 92
		float brightness_multiplier; // 4 - 96
		float res_luminance_multiplier; // 4 - 100, what the half and quarter resolution colors were stored with
		uint32_t float_color_dither; // 4 - 104, the target is B10G11R11
		float half_res_jitter[2]; // 8 - 112, uv: where to read the reprojected half resolution pass (SkyReprojectState::output_jitter)
		// 128 is the max size of a push constant.
	};

	struct SkyShaderData : public RendererRD::MaterialStorage::ShaderData {
		bool valid = false;
		RID version;

		PipelineCacheRD pipelines[SKY_VERSION_MAX];
		RID compute_version; // SkyComputeShaderRD's version of the same code, when the compute variants are on.
		RID compute_shaders[SKY_COMPUTE_VERSION_MAX];
		RID compute_pipelines[SKY_COMPUTE_VERSION_MAX];
		// The compute variants' source, kept to compile them again for another workgroup shape
		// (rendering/environment/sky/compute_group, switched per frame).
		HashMap<String, String> compute_code;
		String compute_uniforms;
		String compute_globals;
		Vector<String> compute_defines;
		int compute_group = -1; // The shape compiled (SkyRD::_compute_group()), -1 none.
		int compute_segments = 1; // The invocations per pixel compiled (SkyRD::_compute_segments()).
		bool compute_uses_segments = false; // The shader reads REPROJECTION_SEGMENT.
		void compile_compute(int p_group, int p_segments);
		// The compute pipelines are made on a worker as soon as their shaders exist (UE's PSO precaching: compile
		// ahead and skip the work until the PSO is ready, never wait for it): a pass stays raster until its bit is set
		// (rendering/environment/sky/async_compute_pipelines). One variant took about 50 s in the 4090's driver.
		std::atomic<uint32_t> compute_ready_mask{ 0 };
		WorkerThreadPool::GroupID compute_task = WorkerThreadPool::INVALID_TASK_ID;
		void _make_compute_pipeline(SkyComputeVersion p_version);
		void wait_compute_pipelines();
		bool is_compute_ready(SkyComputeVersion p_version) const;
		// The compute variants again with every hint_specialize uniform a constant, its default
		// (rendering/environment/sky/specialized_compute): the driver drops what those defaults switch off, so the code
		// is a fraction of the size. A material that has them all at their defaults is drawn by these, any other by the
		// general ones above, and so is every material until these are ready.
		struct SpecializedUniform {
			StringName name;
			Variant value; // Its default.
			String code_name;
			String constant;
		};
		Vector<SpecializedUniform> specialized_uniforms;
		RID specialized_version;
		RID specialized_shaders[SKY_COMPUTE_VERSION_MAX];
		RID specialized_pipelines[SKY_COMPUTE_VERSION_MAX];
		std::atomic<uint32_t> specialized_ready_mask{ 0 };
		WorkerThreadPool::GroupID specialized_task = WorkerThreadPool::INVALID_TASK_ID;
		bool specialized_compiled = false;
		void compile_specialized();
		void _make_specialized_pipeline(SkyComputeVersion p_version);
		String _specialize_code(const String &p_code, uint32_t p_mask = UINT32_MAX) const; // p_mask: which of specialized_uniforms
		Vector<String> _get_compute_defines(int p_group, int p_segments) const;
		// The Mobile renderer's lower resolution passes (rendering/environment/sky/mobile/specialized_passes): the raster shader
		// with the hint_specialize uniforms a material leaves at their defaults written in, one set of pipelines for each such
		// set of uniforms, made on a worker. The general code is not drawn there: a phone's GPU runs a shader from an
		// instruction cache of kilobytes, and a cloud march of megabytes takes it hundreds of times as long as its arithmetic.
		struct LayerVariant {
			struct Pass {
				enum State { NOT_ASKED,
					COMPILING,
					READY,
					FAILED };
				LayerVariant *variant = nullptr;
				SkyVersion version = SKY_VERSION_HALF_RES;
				RD::FramebufferFormatID format = RD::INVALID_FORMAT_ID;
				RID pipeline;
				std::atomic<uint32_t> state{ NOT_ASKED };
				WorkerThreadPool::TaskID task = WorkerThreadPool::INVALID_TASK_ID;
			};
			SkyShaderData *shader_data = nullptr;
			uint32_t mask = 0; // which of specialized_uniforms are constants
			Mutex mutex; // the passes' tasks share the version
			RID version;
			uint64_t last_use = 0; // the frame it last drew in, or was asked for
			Pass passes[SKY_VERSION_MAX];
		};
		// Each is several big pipelines, so only a few are kept. The longest unused goes for a new one; while all are in
		// use, one more without constants, right for any material, draws the rest.
		static constexpr uint32_t LAYER_VARIANTS_MAX = 4;
		static constexpr uint64_t LAYER_VARIANT_UNUSED_FRAMES = 120;
		LocalVector<LayerVariant *> layer_variants;
		ShaderCompiler::GeneratedCode layer_code; // kept to compile the variants from, on the Mobile renderer
		// The pass's pipeline: of the variant asked for, or, while that compiles, of the nearest finished one. Null if there is none.
		bool is_layer_settled(SkyVersion p_version, uint32_t p_mask) const; // compiled, or never going to be
		RID get_layer_pipeline(SkyVersion p_version, RD::FramebufferFormatID p_format, uint32_t p_mask);
		void _make_layer_pipeline(LayerVariant::Pass *p_pass);
		int _find_layer_variant(uint32_t p_mask) const;
		int _find_unused_layer_variant() const;
		uint32_t _get_layer_mask(uint32_t p_mask) const; // the one to draw with: the material's, or 0 while there is no room for it
		void _free_layer_variant(LayerVariant *p_variant);
		void clear_layer_variants();
		Vector<ShaderCompiler::GeneratedCode::Texture> texture_uniforms;

		Vector<uint32_t> ubo_offsets;
		uint32_t ubo_size = 0;

		String code;

		bool uses_time = false;
		bool uses_position = false;
		bool uses_half_res = false;
		bool uses_half_res_reprojection = false;
		bool uses_quarter_res = false;
		bool uses_light = false;
		bool uses_radiance = false; // RADIANCE read: the lower resolution passes bind the radiance map only then.
		bool uses_quarter_res_table = false; // QUARTER_RES_TABLE read: the quarter resolution pass may be a table of directions.
		bool uses_panorama = false; // far_panorama() or AT_PANORAMA_PASS read: the sky draws a far panorama.

		virtual void set_code(const String &p_Code);
		virtual bool is_animated() const;
		virtual bool casts_shadows() const;
		virtual RenderingServerTypes::ShaderNativeSourceCode get_native_source_code() const;
		virtual Pair<ShaderRD *, RID> get_native_shader_and_version() const;

		SkyShaderData() {}
		virtual ~SkyShaderData();
	};

	void _render_sky(RD::DrawListID p_list, float p_time, RID p_pipeline, RID p_uniform_set, RID p_texture_set, const Projection &p_projection, const Basis &p_orientation, const Vector3 &p_position, float p_luminance_multiplier, float p_brightness_modifier, float p_border_size = 0.0, float p_res_luminance_multiplier = 0.0, bool p_float_color_dither = false, const Vector2 &p_half_res_jitter = Vector2());

public:
	struct SkySceneState {
		struct UBO {
			float combined_reprojection[RendererSceneRender::MAX_RENDER_VIEWS][16]; // 2 x 64 - 128
			float view_inv_projections[RendererSceneRender::MAX_RENDER_VIEWS][16]; // 2 x 64 - 256
			float view_eye_offsets[RendererSceneRender::MAX_RENDER_VIEWS][4]; // 2 x 16 - 288

			uint32_t volumetric_fog_enabled; // 4 - 292
			float volumetric_fog_inv_length; // 4 - 296
			float volumetric_fog_detail_spread; // 4 - 300
			float volumetric_fog_sky_affect; // 4 - 304

			uint32_t fog_enabled; // 4 - 308
			float fog_sky_affect; // 4 - 312
			float fog_density; // 4 - 316
			float fog_sun_scatter; // 4 - 320

			float fog_light_color[3]; // 12 - 332
			float fog_aerial_perspective; // 4 - 336

			float z_far; // 4 - 340
			uint32_t directional_light_count; // 4 - 344
			uint32_t fog_use_legacy_blending; // 4 - 348
			uint32_t volumetric_fog_sampling; // 4 - 352

			uint32_t frame_number; // 4 - 356
			uint32_t reprojection_block; // 4 - 360: the half-res pass's pixels are this many screen pixels apart
			uint32_t reprojection_period; // 4 - 364: frames between a pixel's samples (16, 64, or 256 settled)
			uint32_t reproject_tile; // 4 - 368: 16x16 settled: bits 0-3 the 4x4 tile whose turn it is, bit 4 on, bit 5 history valid; skip_hidden: bit 6 the half resolution pass, bit 7 the quarter one

			float reproject_to_prev[12]; // 48 - 416: this frame's view space to last frame's (columns)
			float reproject_prev_projection[4]; // 16 - 432: last frame's projection (as sky.glsl's projection)

			float far_panorama_origin[4]; // 16 - 448: where the far panorama the passes read was drawn from; w 1 if there is one
			float far_panorama_band[4]; // 16 - 464: its lowest and highest elevation (radians), height and width (texels)
			float hidden_mask_scale[2]; // 8 - 472: the screen's size over the hidden mask's block
			uint32_t reprojection_block_height; // 4 - 476: as reprojection_block, between the pass's rows (alternate_frames: half)
			float pad_hidden_mask; // 4 - 480
			float reproject_uv[4]; // 16 - 496: the half resolution pass's uv to the screen's: scale, offset
		};

		UBO ubo;

		uint32_t view_count = 1;
		Transform3D cam_transform;
		Projection cam_projection;
		Vector2 taa_jitter; // in cam_projection (its NDC offset), taken back out for the reprojection's accumulation

		SkyDirectionalLightData *directional_lights = nullptr;
		SkyDirectionalLightData *last_frame_directional_lights = nullptr;
		uint32_t max_directional_lights;
		uint32_t last_frame_directional_light_count;
		RID directional_light_buffer;
		RID uniform_set;
		LocalVector<RD::Uniform> uniforms; // uniform_set's, for the compute variants' own copy.
		RID uniform_buffer;
		// Two of each, a pair per setup_sky in turn (the four above are the current pair's), so a frame's sky passes
		// still running beside the next frame's start (async-frame-overlap.md) never see that frame's uniforms written.
		RID ring_directional_light_buffer[2];
		RID ring_uniform_set[2];
		LocalVector<RD::Uniform> ring_uniforms[2];
		RID ring_uniform_buffer[2];
		uint32_t ring_index = 0;
		// The reprojected screen passes' own set and copy of the UBO, a pair per ring entry: they need values the frame's other
		// sky passes do not. Written into the shared buffer, those values had to wait for the radiance map's band, which
		// reads it on another async queue, and the frame graph took the screen passes off theirs.
		RID ring_screen_uniform_set[2];
		LocalVector<RD::Uniform> ring_screen_uniforms[2];
		RID ring_screen_uniform_buffer[2];
		RID fog_uniform_set;
		RID fog_texture; // fog_uniform_set's texture (or the default one), for the compute variants.
		RID default_fog_uniform_set;

		RID fog_shader;
		RID fog_material;
		RID fog_only_texture_uniform_set;
	} sky_scene_state;

	struct ReflectionData {
		struct Layer {
			struct Mipmap {
				RID framebuffer;
				RID view;
				Size2i size;
			};
			LocalVector<Mipmap> mipmaps;
		};

		struct DownsampleLayer {
			struct Mipmap {
				RID view;
				Size2i size;

				// Used only for the raster version.
				RID octmap_view;
				RID framebuffer;
			};
			LocalVector<Mipmap> mipmaps;
		};

		RID radiance_base_octmap;
		RID downsampled_radiance_octmap;
		DownsampleLayer downsampled_layer;
		RID coefficient_buffer;

		bool dirty = true;
		float uv_border_size = 0.0; // Border size in UV space.

		LocalVector<Layer> layers;

		void clear_reflection_data();
		void update_reflection_data(int p_size, int p_mipmaps, bool p_use_array, RID p_base_oct, int p_base_layer, bool p_low_quality, int p_roughness_layers, RD::DataFormat p_texture_format, float p_border_size);
		void create_reflection_fast_filter(bool p_use_arrays);
		void create_reflection_importance_sample(bool p_use_arrays, int p_base_layer, uint32_t p_sky_ggx_samples_quality);
		void update_reflection_mipmaps(int p_start, int p_end);
	};

	/* Half resolution pass reprojection (render_mode half_res_reprojection) */

	struct SkyReproject {
		SkyReprojectShaderRD shader;
		RID version;
		RID shader_rd;
		RID pipeline;
	} sky_reproject;

	// Which blocks of the screen show no sky (update_hidden_mask()).
	struct SkyHiddenMask {
		SkyHiddenMaskShaderRD shader;
		RID version;
		RID shader_rd;
		RID pipeline;
	} sky_hidden_mask;

	struct HiddenMaskPushConstant {
		float to_prev_view[12];
		float projection[4];
		float prev_projection[4];
		int32_t size[2];
		int32_t mask_size[2];
		uint32_t spread;
		uint32_t history_valid;
		int32_t source_size[2];
	};
	static_assert(sizeof(HiddenMaskPushConstant) == 112);

	// Last frame's camera and the Bayer step, per render buffers.
	class SkyReprojectState : public RenderBufferCustomDataRD {
		GDSOFTCLASS(SkyReprojectState, RenderBufferCustomDataRD);

	public:
		Basis prev_orientation;
		Projection prev_projection;
		Size2i size;
		uint32_t frame = 0;
		uint32_t since_reset = 0; // frames drawn since the history was last invalid
		int block = 4; // rendering/environment/sky/reprojection_block's
		uint32_t last_frame_number = 0; // the last frame it was resolved in (alternate_frames)
		Vector3 prev_origin; // last frame's camera position (world), for the layer's parallax
		Vector3 prev_drift; // the layer's drift at last frame
		float prev_luminance = 1.0f; // last frame's luminance multiplier (the pre-exposure the history holds)
		bool valid = false;
		uint32_t resolved = 0; // which of the two resolves (and of their distances) is the newest
		Vector2 output_jitter; // the TAA jitter the sky draw reads it at (uv)
		bool resampled = false; // read at the jitter by a pass of its own instead (a resolve at half the screen's resolution)

		// The hidden mask (update_hidden_mask()): two take turns, last frame's read while this frame's is written.
		HiddenMaskPushConstant mask_view; // this frame's cameras, for the mask written after the opaque pass
		uint32_t mask_index = 0; // the newest
		uint32_t mask_frame = 0; // the frame it was written in (0: none)
		uint32_t mask_wanted = 0; // the frame whose reprojection asked for one
		uint32_t mask_spread = 4; // how near the sky must be to count, in blocks
		float quarter_luminance = 0.0f; // the luminance multiplier of the last whole quarter resolution pass

		RID layer_buffer; // sky_reproject.glsl's Layer block
		virtual void configure(RenderSceneBuffersRD *p_render_buffers) override { valid = false; }
		virtual void free_data() override {
			if (layer_buffer.is_valid()) {
				RD::get_singleton()->free_rid(layer_buffer);
				layer_buffer = RID();
			}
		}
		~SkyReprojectState() { free_data(); }
	};

	// The quarter resolution pass as a table of directions (rendering/environment/sky/mobile/quarter_res_table): the rows
	// drawn in turn, per render buffers.
	class SkyTableState : public RenderBufferCustomDataRD {
		GDSOFTCLASS(SkyTableState, RenderBufferCustomDataRD);

	public:
		const void *material = nullptr; // only compared
		RID shader_version; // the code it was drawn with, only compared
		Vector3 position; // the camera's last frame
		int row = 0; // the next to draw
		Vector3 light_direction; // the first directional light's last frame
		float light_energy = 0.0f;
		int hurried_rows = 0; // rows still to draw in bands eight times as high: the light jumped
		bool valid = false; // drawn whole at least once
		virtual void configure(RenderSceneBuffersRD *p_render_buffers) override { valid = false; }
		virtual void free_data() override {}
	};

	/* Sky shader */

	struct SkyShader {
		SkyShaderRD shader;
		ShaderCompiler compiler;
		Mutex compiler_mutex; // SkyShaderData::set_code can run on more than one thread.

		SkyShaderRD layer_shader; // SkyShaderData::LayerVariant's versions, the lower resolution passes alone.
		RID default_shader;
		RID default_material;
		RID default_shader_rd;
	} sky_shader;

	struct SkyMaterialData : public RendererRD::MaterialStorage::MaterialData {
		SkyShaderData *shader_data = nullptr;
		RID uniform_set;
		bool uniform_set_updated;
		bool specialized = false; // Every hint_specialize uniform is at its default.
		uint32_t specialized_mask = 0; // Which of them are.
		uint32_t specialized_drawn = 0; // The compute variants last drawn by their specialized pipeline.

		virtual void set_render_priority(int p_priority) {}
		virtual void set_next_pass(RID p_pass) {}
		virtual bool update_parameters(const HashMap<StringName, Variant> &p_parameters, bool p_uniform_dirty, bool p_textures_dirty);
		virtual ~SkyMaterialData();
	};

	struct SkyCompute {
		SkyComputeShaderRD shader;
		bool supported = false; // The device and the sky's format allow the compute variants.
		bool main_queue = false; // RD_SKY_ASYNC=compute: the compute variants on the main queue (to prove the images).
		bool segment_share = true; // Early termination across segments (march_segments_share, RD_SKY_SEGMENT_SHARE).
		int group_env = -1; // RD_SKY_GROUP=8x8|8x4|4x4 at launch, over rendering/environment/sky/compute_group.
		int segments_env = 0; // RD_SKY_SEGMENTS at launch (1 to 8), over rendering/environment/sky/march_segments; 0 none.
	} sky_compute;

	// How the lower resolution passes run this frame: raster draws, the compute variant on the main queue, or the
	// compute variant on the async compute queue (rendering/environment/sky/async_compute, env RD_SKY_ASYNC).
	enum SkyResMode {
		SKY_RES_RASTER,
		SKY_RES_COMPUTE,
		SKY_RES_COMPUTE_ASYNC,
	};
	SkyResMode _res_mode(const SkyShaderData *p_shader_data) const;
	// The compute passes' workgroup shape this frame (0 8x8, 1 8x4, 2 4x4); a sky shader compiled for another is
	// compiled again before it is used (an A/B switch per frame, issue 435).
	int _compute_group() const;
	int _compute_segments() const;
	bool _specialized_compute_enabled() const;
	bool _layer_variants_enabled(const SkyShaderData *p_shader_data) const;
	// One of the lower resolution passes into p_fb. On the Mobile renderer with the shader's variant for this material; while that
	// is compiling the target is cleared instead (no clouds yet: transparent black) and false returned.
	bool _render_layer(SkyShaderData *p_shader_data, SkyMaterialData *p_material, SkyVersion p_version, RID p_fb, BitField<RD::DrawFlags> p_flags, const Vector<Color> &p_clear_colors, const Rect2i &p_band, const Size2i &p_size, float p_time, RID p_texture_set, const Projection &p_projection, const Basis &p_orientation, const Vector3 &p_position, float p_luminance_multiplier, float p_brightness_multiplier, float p_border_size);
	void _sync_compute_group(SkyShaderData *p_shader_data);
	RD::AsyncComputeScope res_async_scope = RD::ASYNC_COMPUTE_SCOPE_SKY;
	SkyResMode _octmap_band_mode(const SkyShaderData *p_shader_data) const;
	// p_band: for the radiance map's band, the rows drawn of the p_size map (the whole target otherwise).
	void _compute_sky(SkyShaderData *p_shader_data, SkyMaterialData *p_material, SkyComputeVersion p_version, RID p_texture_set, RID p_color, RID p_depth, const Size2i &p_size, float p_time, const Projection &p_projection, const Basis &p_orientation, const Vector3 &p_position, float p_luminance_multiplier, float p_brightness_multiplier, const Rect2i &p_band = Rect2i(), float p_border_size = 0.0f);

	struct Sky {
		static inline const int REAL_TIME_SIZE = 256;
		static inline const int REAL_TIME_ROUGHNESS_LAYERS = 7;

		RID radiance;
		RID radiance_first_layer_slice;
		RID quarter_res_pass;
		RID quarter_res_framebuffer;
		Size2i screen_size;

		RID uniform_set;

		RID material;
		RID uniform_buffer;

		int radiance_size = REAL_TIME_SIZE;
		float uv_border_size = 0.0; // Border size in UV space.

		RSE::SkyMode mode = RSE::SKY_MODE_AUTOMATIC;
		RSE::SkyMode internal_mode = RSE::SKY_MODE_INCREMENTAL; // When using SKY_MODE_AUTOMATIC, this is the mode used internally.

		ReflectionData reflection;
		bool dirty = false;
		int processing_layer = 0;
		Sky *dirty_list = nullptr;
		float baked_exposure = 1.0;
		float radiance_scale = 1.0; // What a texel is multiplied by for the sky's radiance: 2 on Mobile, whose map holds half.
		// The layer the half-res reprojection follows (sky_set_reprojection_layer): how far what the sky draws has drifted
		// in all (m, world; the reprojection takes its change between frames) and its height (m, world); height 0: none,
		// the sky at infinity.
		Vector3 reprojection_drift;
		float reprojection_height = 0.0f;

		// Time slicing of the half-resolution octmap pass in real-time mode (rendering/reflections/sky_reflections/
		// realtime_time_slices): its own texture, kept between frames, drawn one band of rows a frame.
		RID octmap_half;
		RID octmap_half_fb;
		// Time-sliced maps: the quarter resolution pass drawn into its own texture, read by the band and the
		// composition, instead of the radiance map's third mip (a slice: reading it next to the trace's read of the
		// whole map tied the band to the trace; and between compositions it overwrote a level the trace samples).
		RID octmap_quarter;
		RID octmap_quarter_fb;
		Size2i octmap_quarter_size;
		Size2i octmap_half_size;
		int octmap_slice = 0;
		uint32_t octmap_last_frame = 0; // the last frame a band could be drawn in (alternate_frames)
		bool octmap_half_filled = false;
		bool octmap_layers_missing = false; // The map was drawn without its lower resolution passes, or by another version of them: theirs were compiling.
		bool octmap_half_storage = false; // Made for the compute variant's band (storage) rather than as a draw target.
		float octmap_full_multiplier = 0.0f; // the luminance x brightness multiplier at the last whole redraw
		Vector3 octmap_full_position;
		Vector3 octmap_full_sun;
		SkyMaterialData *octmap_full_material = nullptr;

		// The far panorama (rendering/environment/sky/far_panorama): two take turns, the passes reading the last
		// finished (panorama_read, -1 none) while the other is drawn a band of columns a frame from panorama_origin[].
		RID panorama_color[2];
		RID panorama_depth[2];
		Size2i panorama_size;
		int panorama_read = -1;
		int panorama_build = 0;
		int panorama_column = 0; // the next column of the one being drawn
		Vector3 panorama_origin[2];
		Vector3 panorama_sun[2];
		SkyMaterialData *panorama_material = nullptr;
		bool panorama_finished = false; // the last band of the one being drawn went out: it is read from the next frame
		void free_panorama();

		void free_octmap_half();
		void free_octmap_quarter();

		// State to track when radiance octmap needs updating.
		SkyMaterialData *prev_material = nullptr;
		Vector3 prev_position;
		float prev_time;

		void free_radiance();

		void free();

		// p_radiance false: the shader doesn't read RADIANCE, so the radiance map isn't bound (no false ordering against
		// the passes that write it; pt-sky-after-trace.md).
		RID get_textures(SkyTextureSetVersion p_version, RID p_default_shader_rd, Ref<RenderSceneBuffersRD> p_render_buffers, bool p_radiance = true);
		bool set_radiance_size(int p_radiance_size);
		int get_radiance_size() const;
		bool set_mode(RSE::SkyMode p_mode);
		bool set_material(RID p_material);
		Ref<Image> bake_panorama(float p_energy, int p_roughness_layers, const Size2i &p_size);
		void bake_panorama_async(float p_energy, int p_roughness_layers, const Size2i &p_size, const Callable &p_callback);
		RID _panorama_texture(int p_roughness_layers, const Size2i &p_size); // The panorama copied out, for the readback.
		static Ref<Image> _panorama_image(const Vector<uint8_t> &p_data, const Size2i &p_size, float p_energy);
		static void _panorama_ready(const Vector<uint8_t> &p_data, RID p_texture, Size2i p_size, float p_energy, const Callable &p_callback);
	};

	// rendering/environment/sky/reprojection_block: 0 4x4, 1 8x8, 2 16x16 settled (4x4 where the format cannot carry
	// the resolve's "not drawn" marker, a negative alpha).
	int _reprojection_mode() const;
	Size2i quarter_table_size; // empty: off (init())
	bool _quarter_res_is_table(const SkyShaderData *p_shader_data) const;
	void _draw_quarter_res_table(Ref<RenderSceneBuffersRD> p_render_buffers, Sky *p_sky, SkyShaderData *p_shader_data, SkyMaterialData *p_material, double p_time, const Projection &p_projection, const Basis &p_orientation, float p_luminance_multiplier, float p_brightness_multiplier);
	static constexpr int HIDDEN_MASK_BLOCK = 8; // sky_hidden_mask.glsl's BLOCK, screen pixels
	bool _skip_hidden_enabled() const;
	bool _alternate_frames_enabled() const;
	void _draw_quarter_res(Ref<RenderSceneBuffersRD> p_render_buffers, Sky *p_sky, SkyShaderData *p_shader_data, SkyMaterialData *p_material, double p_time, const Projection &p_projection, const Basis &p_orientation, float p_luminance_multiplier, float p_brightness_multiplier, SkyResMode p_mode, bool p_keep_hidden);
	void _reproject_half_res(Ref<RenderSceneBuffersRD> p_render_buffers, Sky *p_sky, SkyShaderData *p_shader_data, SkyMaterialData *p_material, double p_time, const Projection &p_projection, const Basis &p_orientation, float p_luminance_multiplier, float p_brightness_multiplier, SkyResMode p_mode);

	// The far panorama: _far_panorama_setup() picks this frame's (in setup_sky, so the scene data carries its origin),
	// _far_panorama_draw() draws the next band of the other (in update_radiance_buffers, before the passes that read it).
	bool _far_panorama_enabled(const SkyShaderData *p_shader_data) const;
	void _far_panorama_setup(Sky *p_sky, SkyShaderData *p_shader_data, SkyMaterialData *p_material, const Vector3 &p_position);
	void _far_panorama_draw(Sky *p_sky, SkyShaderData *p_shader_data, SkyMaterialData *p_material, float p_time, float p_luminance_multiplier, float p_brightness_multiplier);

	uint32_t sky_ggx_samples_quality;
	bool sky_use_octmap_array;
	int realtime_time_slices = 16; // rendering/reflections/sky_reflections/realtime_time_slices
	bool realtime_filter_per_cycle = true; // rendering/reflections/sky_reflections/realtime_filter_per_cycle

	Sky *dirty_sky_list = nullptr;
	mutable RID_Owner<Sky, true> sky_owner;
	int roughness_layers;

	RendererRD::MaterialStorage::ShaderData *_create_sky_shader_func();
	static RendererRD::MaterialStorage::ShaderData *_create_sky_shader_funcs();

	RendererRD::MaterialStorage::MaterialData *_create_sky_material_func(SkyShaderData *p_shader);
	static RendererRD::MaterialStorage::MaterialData *_create_sky_material_funcs(RendererRD::MaterialStorage::ShaderData *p_shader);

	SkyRD();
	void init();
	void set_texture_format(RD::DataFormat p_texture_format);
	~SkyRD();

	void setup_sky(const RenderDataRD *p_render_data, const Size2i p_screen_size);
	void update_radiance_buffers(Ref<RenderSceneBuffersRD> p_render_buffers, RID p_env, const Vector3 &p_global_pos, double p_time, float p_luminance_multiplier = 1.0, float p_brightness_multiplier = 1.0);
	// rendering/environment/sky/skip_hidden: finds, once the frame's opaque depth is done, the parts of the screen with
	// no sky near them; the next frame's reprojected half resolution pass keeps those, drawing them every 21st frame only (every 5th in a turn). p_depth's
	// red is 0 where the sky shows. Call after the sky draw; without a call for a frame, the next one draws everything.
	void update_hidden_mask(Ref<RenderSceneBuffersRD> p_render_buffers, RID p_depth);
	void update_res_buffers(Ref<RenderSceneBuffersRD> p_render_buffers, RID p_env, double p_time, float p_luminance_multiplier = 1.0, float p_brightness_multiplier = 1.0);
	// The async scope the lower resolution passes record in: the sky's, or the screen sky's when the path tracer draws
	// it after its trace (pt-sky-after-trace.md). Set before update_res_buffers().
	void set_res_buffers_async_scope(RD::AsyncComputeScope p_scope) { res_async_scope = p_scope; }
	// The screen sky's scope is on and the device has a queue for it: rendering/rendering_device/async_compute_sky_screen,
	// RD_SKY_SCREEN_ASYNC=0/1 overrides it.
	static bool screen_scope_available();
	// The real-time radiance filter goes on the lighting async queue: rendering/environment/sky/async_radiance_filter,
	// RD_SKY_FILTER_ASYNC=0/1 overrides it; needs compute filtering and the lighting lanes.
	static bool radiance_filter_async_available();
	void draw_sky(RD::DrawListID p_draw_list, Ref<RenderSceneBuffersRD> p_render_buffers, RID p_env, RID p_fb, double p_time, float p_luminance_multiplier = 1.0, float p_brightness_multiplier = 1.0, float p_res_luminance_multiplier = 0.0);

	void invalidate_sky(Sky *p_sky);
	void update_dirty_skys();

	RID sky_get_material(RID p_sky) const;
	RID sky_get_radiance_texture_rd(RID p_sky) const;
	// Returns a TEXTURE_TYPE_2D view of the radiance octahedral map (layer 0 slice
	// when the radiance is stored as a 2D array), for shaders that bind it as texture2D.
	RID sky_get_radiance_2d_texture_rd(RID p_sky) const;
	float sky_get_baked_exposure(RID p_sky) const;
	float sky_get_radiance_scale(RID p_sky) const;

	RID allocate_sky_rid();
	void initialize_sky_rid(RID p_rid);
	Sky *get_sky(RID p_sky) const;
	void free_sky(RID p_sky);
	void sky_set_radiance_size(RID p_sky, int p_radiance_size);
	int sky_get_radiance_size(RID p_sky) const;
	void sky_set_mode(RID p_sky, RSE::SkyMode p_mode);
	void sky_set_material(RID p_sky, RID p_material);
	void sky_set_reprojection_layer(RID p_sky, const Vector3 &p_drift, float p_height);
	Ref<Image> sky_bake_panorama(RID p_sky, float p_energy, bool p_bake_irradiance, const Size2i &p_size);
	void sky_bake_panorama_async(RID p_sky, float p_energy, bool p_bake_irradiance, const Size2i &p_size, const Callable &p_callback);
	float sky_get_uv_border_size(RID p_sky);
};

} // namespace RendererRD
