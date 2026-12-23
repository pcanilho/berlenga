/**************************************************************************/
/*  dlss.cpp                                                              */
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

#include "dlss.h"

#ifdef STREAMLINE_ENABLED
#define ENABLE_DLSS 1
#endif

#ifdef ENABLE_DLSS
#include "core/os/os.h"
#include "drivers/streamline/streamline_context.h"
#include "servers/rendering/renderer_rd/storage_rd/material_storage.h"
#include "servers/rendering/renderer_rd/uniform_set_cache_rd.h"

#include <cstdio>
#endif

using namespace RendererRD;

#ifdef ENABLE_DLSS

// Texture layout/state constants (avoid including Vulkan/D3D12 headers here).
static constexpr uint64_t DLSS_VK_IMAGE_LAYOUT_SHADER_READ_ONLY = 5;
static constexpr uint64_t DLSS_D3D12_RESOURCE_STATE_NON_PIXEL_SR = 0x40;
static constexpr uint64_t DLSS_VK_IMAGE_LAYOUT_GENERAL = 1; // The layout of a read-write storage image.
static constexpr uint64_t DLSS_D3D12_RESOURCE_STATE_UNORDERED_ACCESS = 0x8;
static constexpr float DLSS_OPTIMAL_MODE_MAX_DISTANCE = 1000000.0f;
namespace RendererRD {
class DLSSContextInner : public DLSSContext {
public:
	sl::ViewportHandle viewport;
	sl::Constants constants;
	sl::DLSSOptions currentDlssOptions;
	sl::DLSSOptimalSettings currentOptimalSettings;
	sl::DLSSDOptions currentDlssDOptions; // DLSS Ray Reconstruction options
	// A driver DLSS override can pin Super Resolution's size but not Ray Reconstruction's.
	sl::DLSSMode rrMode = sl::DLSSMode::eOff;

	DLSSContextInner();
	virtual ~DLSSContextInner();

	sl::DLSSMode find_optimal_mode(uint32_t outputWidth, uint32_t outputHeight, uint32_t desiredWidth, uint32_t desiredHeight, sl::DLSSOptimalSettings &out_optimalSettings, bool use_dlss_rr = false, bool p_quiet = false) {
		// For DLSS-RR, use the DLSS-D API; for regular DLSS, use the standard DLSS API
		if (use_dlss_rr) {
			if (StreamlineContext::get().slDLSSDGetOptimalSettings == nullptr) {
				return sl::DLSSMode::eOff;
			}
		} else {
			if (StreamlineContext::get().slDLSSGetOptimalSettings == nullptr) {
				return sl::DLSSMode::eOff;
			}
		}

		sl::DLSSMode modes[] = { sl::DLSSMode::eDLAA, sl::DLSSMode::eMaxQuality, sl::DLSSMode::eBalanced, sl::DLSSMode::eMaxPerformance, sl::DLSSMode::eUltraPerformance };
		sl::DLSSOptimalSettings settings[sizeof(modes) / sizeof(modes[0])];
		bool validSettings[sizeof(modes) / sizeof(modes[0])];
		Vector2 distance[sizeof(modes) / sizeof(modes[0])];
		memset(validSettings, 0, sizeof(validSettings));

		for (size_t i = 0; i < sizeof(modes) / sizeof(modes[0]); i++) {
			sl::Result result;

			if (use_dlss_rr) {
				sl::DLSSDOptions dlssDOptions = {};
				dlssDOptions.outputWidth = outputWidth;
				dlssDOptions.outputHeight = outputHeight;
				dlssDOptions.mode = modes[i];
				sl::DLSSDOptimalSettings dlssDSettings;
				result = StreamlineContext::get().slDLSSDGetOptimalSettings(dlssDOptions, dlssDSettings);
				if (result == sl::Result::eOk) {
					// Copy to common settings struct
					settings[i].optimalRenderWidth = dlssDSettings.optimalRenderWidth;
					settings[i].optimalRenderHeight = dlssDSettings.optimalRenderHeight;
					settings[i].optimalSharpness = dlssDSettings.optimalSharpness;
					settings[i].renderWidthMin = dlssDSettings.renderWidthMin;
					settings[i].renderHeightMin = dlssDSettings.renderHeightMin;
					settings[i].renderWidthMax = dlssDSettings.renderWidthMax;
					settings[i].renderHeightMax = dlssDSettings.renderHeightMax;
				}
			} else {
				sl::DLSSOptions dlssOptions = {};
				dlssOptions.outputWidth = outputWidth;
				dlssOptions.outputHeight = outputHeight;
				dlssOptions.mode = modes[i];
				result = StreamlineContext::get().slDLSSGetOptimalSettings(dlssOptions, settings[i]);
			}

			if (result != sl::Result::eOk) {
				continue;
			}

			sl::DLSSOptimalSettings &optimalSettings = settings[i];
			if (desiredWidth >= optimalSettings.renderWidthMin &&
					desiredWidth <= optimalSettings.renderWidthMax &&
					desiredHeight >= optimalSettings.renderHeightMin &&
					desiredHeight <= optimalSettings.renderHeightMax) {
				validSettings[i] = true;
				distance[i] = Vector2(fabsf((float)optimalSettings.optimalRenderWidth - (float)desiredWidth), fabsf((float)optimalSettings.optimalRenderHeight - (float)desiredHeight));
			}
		}

		// now select the closest match
		Vector2 closestDistance(DLSS_OPTIMAL_MODE_MAX_DISTANCE, DLSS_OPTIMAL_MODE_MAX_DISTANCE);
		int closestDistanceMatch = -1;
		for (size_t i = 0; i < sizeof(modes) / sizeof(modes[0]); i++) {
			if (validSettings[i]) {
				if (distance[i].length_squared() < closestDistance.length_squared()) {
					closestDistanceMatch = i;
					closestDistance = distance[i];
				}
			}
		}

		if (closestDistanceMatch != -1) {
			out_optimalSettings = settings[closestDistanceMatch];
			return modes[closestDistanceMatch];
		}

		// Name what the modes do accept: a driver override (the NVIDIA app's) can pin them all to one size,
		// and the game must then render at it (Streamline.get_super_resolution_modes) or upscale otherwise.
		String accepted;
		for (size_t i = 0; i < sizeof(modes) / sizeof(modes[0]); i++) {
			if (settings[i].renderWidthMax > 0) {
				accepted += vformat(" %s %dx%d to %dx%d;", StreamlineContext::dlss_mode_name(modes[i]), settings[i].renderWidthMin, settings[i].renderHeightMin, settings[i].renderWidthMax, settings[i].renderHeightMax);
			}
		}
		if (p_quiet) {
			return sl::DLSSMode::eOff;
		}
		ERR_FAIL_V_MSG(sl::DLSSMode::eOff, vformat("Couldn't find an appropriate DLSS%s mode: no mode accepts a %dx%d render for a %dx%d output (accepted:%s).", use_dlss_rr ? " Ray Reconstruction" : " Super Resolution", desiredWidth, desiredHeight, outputWidth, outputHeight, accepted));
	}
}; // end class
}; // end namespace RendererRD

static Vector<unsigned int> g_dlss_freeViewportIndices;
static unsigned int g_dlss_viewportIndex = 1;

DLSSContextInner::~DLSSContextInner() {
	g_dlss_freeViewportIndices.push_back((unsigned int)viewport);
}

DLSSContextInner::DLSSContextInner() {
	if (g_dlss_freeViewportIndices.size() == 0) {
		g_dlss_freeViewportIndices.push_back(g_dlss_viewportIndex++);
	}
	viewport = g_dlss_freeViewportIndices[g_dlss_freeViewportIndices.size() - 1];
	g_dlss_freeViewportIndices.remove_at(g_dlss_freeViewportIndices.size() - 1);
}

DLSSEffect::DLSSEffect() {
	// Initialize motion vector decode shader
	Vector<String> modes;
	modes.push_back("\n");
	shaders.mvec_decode_shader.initialize(modes, "");
	shaders.mvec_decode_version = shaders.mvec_decode_shader.version_create();
	shaders.mvec_decode_pipeline = RD::get_singleton()->compute_pipeline_create(shaders.mvec_decode_shader.version_get_shader(shaders.mvec_decode_version, 0));
	RD::get_singleton()->set_resource_name(shaders.mvec_decode_pipeline, "DLSS Motion Vector Decode Pipeline");
}

DLSSEffect::~DLSSEffect() {
	// Deinitialize motion vector decode
	shaders.mvec_decode_shader.version_free(shaders.mvec_decode_version);
}

DLSSContext *DLSSEffect::create_context(Size2i p_internal_size, Size2i p_target_size) {
	DLSSContextInner *context = memnew(RendererRD::DLSSContextInner);

	// Ray Reconstruction first: when it takes the size, Super Resolution refusing it (a driver override
	// pins only Super Resolution's sizes) is no error, the path tracer's frames still reach the screen.
	{
		sl::DLSSOptimalSettings rr_settings;
		context->rrMode = context->find_optimal_mode(p_target_size.width, p_target_size.height, p_internal_size.width, p_internal_size.height, rr_settings, true, true);
	}
	context->currentDlssOptions.mode = context->find_optimal_mode(p_target_size.width, p_target_size.height, p_internal_size.width, p_internal_size.height, context->currentOptimalSettings, false, context->rrMode != sl::DLSSMode::eOff);
	if (context->currentDlssOptions.mode == sl::DLSSMode::eOff && context->rrMode != sl::DLSSMode::eOff) {
		// A path traced view sized for Ray Reconstruction (RendererViewport::_snap_dlss_render_size): fine there.
		print_verbose(vformat("DLSS Super Resolution accepts no %dx%d render for a %dx%d output; Ray Reconstruction does.", p_internal_size.width, p_internal_size.height, p_target_size.width, p_target_size.height));
	}
	context->currentDlssOptions.outputWidth = p_target_size.width;
	context->currentDlssOptions.outputHeight = p_target_size.height;
	// For scripts (Streamline.get_super_resolution_state): a game can fall back to another upscaler.
	StreamlineContext::get().sr_target = Vector2i(p_target_size.width, p_target_size.height);
	StreamlineContext::get().sr_render = Vector2i(p_internal_size.width, p_internal_size.height);
	StreamlineContext::get().sr_mode = context->currentDlssOptions.mode;
	StreamlineContext::get().rr_mode = context->rrMode;

	context->is_d3d12 = (RD::get_singleton()->get_device_api_name().to_lower() == "d3d12");

	return context;
}

// Vulkan or DXGI errors on frame generation's own present thread. It must not block
// that thread, so it writes a line and returns.
static void _dlssg_api_error(const sl::APIError &p_error) {
	fprintf(stderr, "[dlssg] present thread API error %d\n", (int)p_error.vkRes);
}

// Frames to generate per rendered frame for the requested multiplier, clamped to what the GPU and the DLSS-G
// plugin allow (DLSSGState::numFramesToGenerateMax: 1 means no multi frame generation, e.g. RTX 40).
static uint32_t _dlssg_frames_to_generate(const sl::ViewportHandle &p_viewport) {
	StreamlineContext &ctx = StreamlineContext::get();
	// The GPU's limit does not change while running: read it once it is known.
	static uint32_t known_max_frames = 0;
	if (known_max_frames == 0 && ctx.slDLSSGGetState != nullptr) {
		sl::DLSSGState state{};
		if (ctx.slDLSSGGetState(p_viewport, state, nullptr) == sl::Result::eOk && state.numFramesToGenerateMax > 0) {
			known_max_frames = state.numFramesToGenerateMax;
		}
	}
	const uint32_t max_frames = known_max_frames > 0 ? known_max_frames : 1;
	const uint32_t requested = ctx.dlssg_frames_requested == 0 ? max_frames : ctx.dlssg_frames_requested;
	if (requested > max_frames) {
		WARN_PRINT_ONCE(vformat("DLSS Frame Generation %dx was requested; this GPU allows up to %dx.", requested + 1, max_frames + 1));
	}
	return MIN(requested, max_frames);
}

// User interface recomposition (DLSSGOptions::enableUserInterfaceRecomposition, Streamline 2.11+) needs the HUD-less
// and UI buffers tagged every frame (DLSS-G guide 6.6), so it follows rendering/streamline/frame_generation_ui and
// drops out while the engine skips those tags (HDR 2D, 2D MSAA, a transparent window: steady conditions, so this
// does not flip each frame), and needs sl.dlss_g 2.11 or newer. BERLENGA_FG_UI_RECOMPOSITION=0 turns it off for A/B runs.
static bool _dlssg_ui_recomposition_wanted() {
	static const bool env_off = OS::get_singleton()->get_environment("BERLENGA_FG_UI_RECOMPOSITION") == "0";
	const StreamlineContext &ctx = StreamlineContext::get();
	// sl.dlss_g before 2.11 reads this field as a reserved one: leave it clear for older DLLs.
	const bool plugin_knows_it = ctx.dlssg_plugin_version.major > 2 || (ctx.dlssg_plugin_version.major == 2 && ctx.dlssg_plugin_version.minor >= 11);
	return !env_off && plugin_knows_it && ctx.dlssg_ui && ctx.dlssg_ui_skip[0] == '\0';
}

static String _dlss_texture_desc(RID p_texture) {
	if (!p_texture.is_valid()) {
		return "none";
	}
	const RD::TextureFormat format = RD::get_singleton()->texture_get_format(p_texture);
	return vformat("%dx%d", format.width, format.height);
}

static sl::float4x4 sl_make_identity_matrix() {
	sl::float4x4 ret;
	ret.setRow(0, sl::float4(1.0f, 0.0f, 0.0f, 0.0f));
	ret.setRow(1, sl::float4(0.0f, 1.0f, 0.0f, 0.0f));
	ret.setRow(2, sl::float4(0.0f, 0.0f, 1.0f, 0.0f));
	ret.setRow(3, sl::float4(0.0f, 0.0f, 0.0f, 1.0f));
	return ret;
}

static sl::float4x4 sl_convert_matrix(const Projection &mtx) {
	sl::float4x4 ret;
	ret.setRow(0, sl::float4(mtx.columns[0].x, mtx.columns[1].x, mtx.columns[2].x, mtx.columns[3].x));
	ret.setRow(1, sl::float4(mtx.columns[0].y, mtx.columns[1].y, mtx.columns[2].y, mtx.columns[3].y));
	ret.setRow(2, sl::float4(mtx.columns[0].z, mtx.columns[1].z, mtx.columns[2].z, mtx.columns[3].z));
	ret.setRow(3, sl::float4(mtx.columns[0].w, mtx.columns[1].w, mtx.columns[2].w, mtx.columns[3].w));
	return ret;
}

static sl::float3 sl_convert_vector(const Vector3 &vec) {
	return sl::float3(vec.x, vec.y, vec.z);
}

void DLSSEffect::upscale(const DLSSContext::Parameters &p_params) {
	DLSSContextInner *context = (DLSSContextInner *)p_params.context;

	// Delay enablement
	if (context->delay > 0) {
		--context->delay;
		return;
	}

	// If DLSS is not loaded, escape early
	if (StreamlineContext::get().slDLSSSetOptions == nullptr) {
		return;
	}

	// No frame token yet (first draw before the main loop started).
	if (StreamlineContext::get().render_token == nullptr) {
		return;
	}

	context->last_parameters = p_params;
	context->last_effect = this;

	// Decode mvecs
	{
		RD::get_singleton()->draw_command_begin_label("Decode Invalid Motion Vectors");
		UniformSetCacheRD *uniform_set_cache = UniformSetCacheRD::get_singleton();
		ERR_FAIL_NULL(uniform_set_cache);
		MaterialStorage *material_storage = MaterialStorage::get_singleton();
		ERR_FAIL_NULL(material_storage);

		// setup our uniforms
		RD::Uniform u_velocity_image(RD::UNIFORM_TYPE_IMAGE, 0, p_params.velocity);
		RD::Uniform u_depth_texture(RD::UNIFORM_TYPE_TEXTURE, 0, p_params.depth);

		RD::ComputeListID compute_list = RD::get_singleton()->compute_list_begin();

		RID shader = shaders.mvec_decode_shader.version_get_shader(shaders.mvec_decode_version, 0);
		ERR_FAIL_COND(shader.is_null());

		RD::get_singleton()->compute_list_bind_compute_pipeline(compute_list, shaders.mvec_decode_pipeline);
		RD::get_singleton()->compute_list_bind_uniform_set(compute_list, uniform_set_cache->get_cache(shader, 0, u_velocity_image), 0);
		RD::get_singleton()->compute_list_bind_uniform_set(compute_list, uniform_set_cache->get_cache(shader, 1, u_depth_texture), 1);

		auto texture_format = RD::get_singleton()->texture_get_format(p_params.velocity);
		if (p_params.render_size.x > 0 && p_params.render_size.y > 0) {
			// Only the part rendered this frame holds this frame's vectors.
			texture_format.width = MIN(texture_format.width, uint32_t(p_params.render_size.x));
			texture_format.height = MIN(texture_format.height, uint32_t(p_params.render_size.y));
		}

		float push_constants[20];
		push_constants[0] = texture_format.width;
		push_constants[1] = texture_format.height;
		push_constants[2] = 0.0f;
		push_constants[3] = 0.0f;
		memcpy(push_constants + 4, &p_params.reprojection.columns[0].x, sizeof(float) * 16);
		RD::get_singleton()->compute_list_set_push_constant(compute_list, push_constants, sizeof(push_constants));

		RD::get_singleton()->compute_list_dispatch_threads(compute_list, texture_format.width, texture_format.height, 1);
		RD::get_singleton()->compute_list_add_barrier(compute_list);

		RD::get_singleton()->compute_list_end();
		RD::get_singleton()->draw_command_end_label();
	}

	// Inject DLSS into the render graph
	RD::CallbackResource res[8]; // Increased for DLSS-RR buffers
	int num_resources = 0;
	res[num_resources++].rid = p_params.color;
	res[num_resources++].rid = p_params.output;
	res[num_resources++].rid = p_params.depth;
	res[num_resources++].rid = p_params.velocity;

	// Add DLSS-RR buffers if provided
	if (p_params.dlss_rr) {
		if (p_params.dlss_rr_diffuse_albedo.is_valid()) {
			res[num_resources++].rid = p_params.dlss_rr_diffuse_albedo;
		}
		if (p_params.dlss_rr_specular_albedo.is_valid()) {
			res[num_resources++].rid = p_params.dlss_rr_specular_albedo;
		}
		if (p_params.dlss_rr_normal_roughness.is_valid()) {
			res[num_resources++].rid = p_params.dlss_rr_normal_roughness;
		}
		if (p_params.dlss_rr_specular_motion_vectors.is_valid()) {
			res[num_resources++].rid = p_params.dlss_rr_specular_motion_vectors;
		}
	}

	for (int i = 0; i < num_resources; i++) {
		res[i].usage = RD::CALLBACK_RESOURCE_USAGE_TEXTURE_SAMPLE;
	}
	// res[1] is the output, which DLSS writes. Declared as sampled, the render graph would not order later reads of it (the tonemap) after this callback.
	res[1].usage = RD::CALLBACK_RESOURCE_USAGE_STORAGE_IMAGE_READ_WRITE;
	// Under frame generation the callback runs after all the frame's work recorded before it. Ordered
	// by its resources alone it can be scheduled ahead of work it does not read, and frame generation
	// then presented no generated frame, status Ok (2026-10-20: a GPU timestamp before the upscale,
	// which orders the graph the same way, was enough to make it present them).
	RD::get_singleton()->driver_callback_add((RDD::DriverCallback)DLSSEffect::_upscale_internal_graph_callback, p_params.context, VectorView<RD::CallbackResource>(res, num_resources), p_params.dlss_g);
}

void DLSSEffect::_upscale_internal(RDD::CommandBufferID cmdid, const DLSSContext::Parameters &p_params) {
	DLSSContextInner *context = (DLSSContextInner *)p_params.context;

	void *nativeCmdlist = RD::get_singleton()->get_device_driver()->command_buffer_get_native_handle(cmdid);

	// Dynamic resolution: every input is read from its top-left render_size part (sl::Extent, copied into the tag).
	sl::Extent input_extent{};
	if (p_params.render_size.x > 0 && p_params.render_size.y > 0 && p_params.render_size != p_params.internal_size) {
		input_extent = sl::Extent{ 0, 0, uint32_t(p_params.render_size.x), uint32_t(p_params.render_size.y) };
	}

	// Helper function for tagging resources.
	auto assignResource = [context, &input_extent](sl::Resource *resources, sl::ResourceTag *resourceTags, int &numResources, RID textureRID, sl::BufferType bufferType, sl::ResourceLifecycle lifecycle) {
		if (!textureRID.is_valid() || textureRID.is_null()) {
			return;
		}

		RD::TextureFormat texture_format = RD::get_singleton()->texture_get_format(textureRID);
		uint64_t texture_image = RD::get_singleton()->get_driver_resource(RD::DriverResource::DRIVER_RESOURCE_TEXTURE, textureRID);
		uint64_t texture_view = RD::get_singleton()->get_driver_resource(RD::DriverResource::DRIVER_RESOURCE_TEXTURE_VIEW, textureRID);
		uint64_t texture_device_memory = RD::get_singleton()->get_driver_resource(RD::DriverResource::DRIVER_RESOURCE_TEXTURE_DEVICE_MEMORY, textureRID);
		uint64_t texture_state = DLSS_VK_IMAGE_LAYOUT_SHADER_READ_ONLY;
		if (context->is_d3d12) {
			texture_state = DLSS_D3D12_RESOURCE_STATE_NON_PIXEL_SR;
		}
		if (bufferType == sl::kBufferTypeScalingOutputColor) {
			// The graph hands the output over as a read-write storage image (see upscale()).
			texture_state = context->is_d3d12 ? DLSS_D3D12_RESOURCE_STATE_UNORDERED_ACCESS : DLSS_VK_IMAGE_LAYOUT_GENERAL;
		}
		uint64_t texture_vkformat = RD::get_singleton()->get_driver_resource(RD::DriverResource::DRIVER_RESOURCE_TEXTURE_DATA_FORMAT, textureRID);
		uint64_t texture_usage_flags = RD::get_singleton()->get_driver_resource(RD::DriverResource::DRIVER_RESOURCE_TEXTURE_USAGE_FLAGS, textureRID);
		auto &destinationResource = resources[numResources];
		if (context->is_d3d12) {
			destinationResource = sl::Resource(sl::ResourceType::eTex2d,
					(void *)texture_view, texture_state);
		} else {
			destinationResource = sl::Resource(sl::ResourceType::eTex2d,
					(void *)texture_image, (void *)texture_device_memory, (void *)texture_view, texture_state);
		}
		destinationResource.width = texture_format.width;
		destinationResource.height = texture_format.height;
		destinationResource.nativeFormat = texture_vkformat;
		destinationResource.arrayLayers = texture_format.array_layers;
		destinationResource.flags = 0;
		destinationResource.mipLevels = texture_format.mipmaps;
		destinationResource.usage = texture_usage_flags;

		const bool is_input = bufferType != sl::kBufferTypeScalingOutputColor;
		resourceTags[numResources] = sl::ResourceTag(resources + numResources, bufferType, lifecycle, (is_input && input_extent) ? &input_extent : nullptr);
		++numResources;
	};

	// Set DLSS or DLSS-RR options depending on mode
	bool use_dlss_rr = p_params.dlss_rr && StreamlineContext::get().slDLSSDSetOptions != nullptr && StreamlineContext::get().streamline_capabilities.dlss_rr_available;
	if (p_params.dlss_rr && !use_dlss_rr) {
		WARN_PRINT_ONCE("DLSS Ray Reconstruction is not supported by Streamline on this device; falling back to DLSS without denoising.");
	}

	if (use_dlss_rr) {
		// Set DLSS-RR (Ray Reconstruction) options
		context->currentDlssDOptions.mode = context->rrMode != sl::DLSSMode::eOff ? context->rrMode : context->currentDlssOptions.mode;
		context->currentDlssDOptions.outputWidth = context->currentDlssOptions.outputWidth;
		context->currentDlssDOptions.outputHeight = context->currentDlssOptions.outputHeight;
		context->currentDlssDOptions.colorBuffersHDR = sl::Boolean::eTrue;
		context->currentDlssDOptions.alphaUpscalingEnabled = p_params.dlss_rr_alpha_upscaling ? sl::Boolean::eTrue : sl::Boolean::eFalse;
		context->currentDlssDOptions.normalRoughnessMode = sl::DLSSDNormalRoughnessMode::ePacked; // Normal XYZ + Roughness W

		// Set world-to-camera and camera-to-world matrices for DLSS-RR
		// worldToCameraView = view matrix (world-to-camera transformation)
		// cameraViewToWorld = inverse view matrix (camera-to-world transformation)
		Transform3D view_matrix = p_params.cam_transform.affine_inverse();
		context->currentDlssDOptions.worldToCameraView = sl_convert_matrix(Projection(view_matrix)); //
		context->currentDlssDOptions.cameraViewToWorld = sl_convert_matrix(Projection(view_matrix).inverse());
		char dlssPreset = p_params.preset;
		if (dlssPreset == '?') {
			dlssPreset = StreamlineContext::get().dlss_rr_default_preset;
		}

		if (dlssPreset == '?') {
			context->currentDlssDOptions.dlaaPreset = sl::DLSSDPreset::eDefault;
			context->currentDlssDOptions.qualityPreset = sl::DLSSDPreset::eDefault;
			context->currentDlssDOptions.balancedPreset = sl::DLSSDPreset::eDefault;
			context->currentDlssDOptions.performancePreset = sl::DLSSDPreset::eDefault;
			context->currentDlssDOptions.ultraPerformancePreset = sl::DLSSDPreset::eDefault;
		} else {
			int presetNo = ((int)dlssPreset - (int)'D');
			sl::DLSSDPreset preset = (sl::DLSSDPreset)((int)sl::DLSSDPreset::ePresetD + presetNo);
			context->currentDlssDOptions.dlaaPreset = preset;
			context->currentDlssDOptions.qualityPreset = preset;
			context->currentDlssDOptions.balancedPreset = preset;
			context->currentDlssDOptions.performancePreset = preset;
			context->currentDlssDOptions.ultraPerformancePreset = preset;
		}

		sl::Result result = StreamlineContext::get().slDLSSDSetOptions(context->viewport, context->currentDlssDOptions);
		if (result != sl::Result::eOk) {
			ERR_FAIL_MSG("Failed to call streamline slDLSSDSetOptions. Result: " + String(StreamlineContext::result_to_string(result)));
		}
	} else if (StreamlineContext::get().slDLSSSetOptions != nullptr && StreamlineContext::get().streamline_capabilities.dlss_available) {
		// Set regular DLSS options
		if (p_params.exposure.is_null() || !p_params.exposure.is_valid()) {
			context->currentDlssOptions.useAutoExposure = sl::Boolean::eTrue;
		} else {
			context->currentDlssOptions.useAutoExposure = sl::Boolean::eFalse;
		}

		context->currentDlssOptions.colorBuffersHDR = sl::Boolean::eTrue;
		char dlssPreset = p_params.preset;
		if (dlssPreset == '?') {
			dlssPreset = StreamlineContext::get().dlss_default_preset;
		}

		if (dlssPreset == '?') {
			context->currentDlssOptions.dlaaPreset = sl::DLSSPreset::eDefault;
			context->currentDlssOptions.qualityPreset = sl::DLSSPreset::eDefault;
			context->currentDlssOptions.balancedPreset = sl::DLSSPreset::eDefault;
			context->currentDlssOptions.performancePreset = sl::DLSSPreset::eDefault;
			context->currentDlssOptions.ultraPerformancePreset = sl::DLSSPreset::eDefault;
		} else {
			int presetNo = ((int)dlssPreset - (int)'F');
			sl::DLSSPreset preset = (sl::DLSSPreset)((int)sl::DLSSPreset::ePresetF + presetNo);
			context->currentDlssOptions.dlaaPreset = preset;
			context->currentDlssOptions.qualityPreset = preset;
			context->currentDlssOptions.balancedPreset = preset;
			context->currentDlssOptions.performancePreset = preset;
			context->currentDlssOptions.ultraPerformancePreset = preset;
		}

		sl::Result result = StreamlineContext::get().slDLSSSetOptions(context->viewport, context->currentDlssOptions);
		if (result != sl::Result::eOk) {
			ERR_FAIL_MSG("Failed to call streamline slDLSSSetOptions. Result: " + String(StreamlineContext::result_to_string(result)));
		}
	}

	// Set SL Options
	if (StreamlineContext::get().slSetConstants != nullptr) {
		sl::float4x4 mtxIdentity = sl_make_identity_matrix();
		context->constants.cameraViewToClip = sl_convert_matrix(p_params.cam_projection); // projection mtx (unjittered)
		context->constants.clipToCameraView = sl_convert_matrix(p_params.cam_projection.inverse()); // projection mtx (unjittered, inverted)
		context->constants.clipToLensClip = mtxIdentity; // keep identity unless some lens distortion is applied
		context->constants.clipToPrevClip = sl_convert_matrix(p_params.reprojection); // reprojection matrix
		context->constants.prevClipToClip = sl_convert_matrix(p_params.reprojection.inverse()); // inverted reprojection matrix

		context->constants.cameraPos = sl_convert_vector(p_params.cam_transform.get_origin());
		context->constants.cameraFwd = sl_convert_vector(-p_params.cam_transform.get_basis().rows[2]);
		context->constants.cameraUp = sl_convert_vector(p_params.cam_transform.get_basis().rows[1]);
		context->constants.cameraRight = sl_convert_vector(p_params.cam_transform.get_basis().rows[0]);

		context->constants.cameraNear = p_params.z_near;
		context->constants.cameraFar = p_params.z_far;
		context->constants.cameraFOV = Math::deg_to_rad(p_params.fovy);
		context->constants.cameraMotionIncluded = sl::Boolean::eTrue;
		context->constants.cameraAspectRatio = static_cast<float>(context->currentDlssOptions.outputWidth) / static_cast<float>(context->currentDlssOptions.outputHeight);
		context->constants.cameraPinholeOffset = sl::float2(0.0f, 0.0f);
		context->constants.depthInverted = p_params.reverse_depth ? sl::Boolean::eTrue : sl::Boolean::eFalse;
		context->constants.motionVectors3D = sl::Boolean::eFalse;
		context->constants.motionVectorsDilated = sl::Boolean::eFalse;
		context->constants.motionVectorsJittered = sl::Boolean::eFalse;
		context->constants.jitterOffset = sl::float2(p_params.jitter.x, p_params.jitter.y);
		context->constants.mvecScale = sl::float2(1.0f, 1.0f);
		context->constants.orthographicProjection = sl::Boolean::eFalse;
		context->constants.reset = p_params.reset_accumulation ? sl::Boolean::eTrue : sl::Boolean::eFalse;
		sl::Result result = StreamlineContext::get().slSetConstants(context->constants, *StreamlineContext::get().render_token, context->viewport);
		if (result == sl::Result::eErrorDuplicatedConstants) {
			// Viewport drawn twice in one frame (e.g. editor preview redraws); SL keeps the first constants.
			WARN_PRINT_ONCE("DLSS viewport drawn more than once per frame token; reusing first constants.");
		} else if (result != sl::Result::eOk) {
			ERR_FAIL_MSG("Failed to call streamline slSetConstants. Result: " + String(StreamlineContext::result_to_string(result)));
		}
	}

	// Tag resources
	if (StreamlineContext::get().slSetTag != nullptr) {
		sl::Resource resources[10];
		sl::ResourceTag resourceTags[10];
		int numResources = 0;

		assignResource(resources, resourceTags, numResources, p_params.color, sl::kBufferTypeScalingInputColor, sl::ResourceLifecycle::eValidUntilPresent);
		assignResource(resources, resourceTags, numResources, p_params.output, sl::kBufferTypeScalingOutputColor, sl::ResourceLifecycle::eValidUntilPresent);
		assignResource(resources, resourceTags, numResources, p_params.depth, sl::kBufferTypeDepth, sl::ResourceLifecycle::eValidUntilPresent);
		assignResource(resources, resourceTags, numResources, p_params.velocity, sl::kBufferTypeMotionVectors, sl::ResourceLifecycle::eValidUntilPresent);

		// Tag DLSS-RR specific buffers if enabled
		if (use_dlss_rr) {
			// kBufferTypeAlbedo is used for diffuse albedo
			assignResource(resources, resourceTags, numResources, p_params.dlss_rr_diffuse_albedo, sl::kBufferTypeAlbedo, sl::ResourceLifecycle::eValidUntilPresent);
			assignResource(resources, resourceTags, numResources, p_params.dlss_rr_specular_albedo, sl::kBufferTypeSpecularAlbedo, sl::ResourceLifecycle::eValidUntilPresent);
			// kBufferTypeNormalRoughness for packed normal+roughness (XYZ=normal, W=roughness)
			assignResource(resources, resourceTags, numResources, p_params.dlss_rr_normal_roughness, sl::kBufferTypeNormalRoughness, sl::ResourceLifecycle::eValidUntilPresent);
			assignResource(resources, resourceTags, numResources, p_params.dlss_rr_specular_motion_vectors, sl::kBufferTypeSpecularMotionVectors, sl::ResourceLifecycle::eValidUntilPresent);
		}

		sl::Result result = StreamlineContext::get().set_tags(context->viewport, resourceTags, numResources, nativeCmdlist);
		if (result != sl::Result::eOk) {
			ERR_FAIL_MSG("Failed to call streamline slSetTag. Result: " + String(StreamlineContext::result_to_string(result)));
		}
	}

	// Toggle DLSS Frame Generation (only enabled in game mode)
	if (StreamlineContext::get().slDLSSGSetOptions != nullptr && StreamlineContext::get().is_game && StreamlineContext::get().streamline_capabilities.dlss_g_available) {
		sl::DLSSGOptions dlssGOptions{};
		bool wantActivateDLSSG = p_params.dlss_g;
		bool canActivateDLSSG = StreamlineContext::get().dlssg_delay == 0;

		// DLSS-G presents magenta frames unless Reflex is running alongside it, so it needs both
		// Reflex and PCL (which provides the latency markers Reflex consumes) to be available.
		if (wantActivateDLSSG && !(StreamlineContext::get().streamline_capabilities.reflex_available && StreamlineContext::get().streamline_capabilities.pcl_available)) {
			WARN_PRINT_ONCE("DLSS Frame Generation was requested but Reflex is not available on this system. Frame generation requires Reflex and has been disabled.");
			wantActivateDLSSG = false;
		}

		// Reflex has to be turned on before frame generation starts, and stays on for as long as it runs.
		StreamlineContext::get().reflex_set_required_by_dlssg(wantActivateDLSSG);

		// Disable previous DLSS-G context if needed
		if (StreamlineContext::get().dlssg_viewport != sl::ViewportHandle(-1) && ((!wantActivateDLSSG && StreamlineContext::get().dlssg_viewport == context->viewport) || (wantActivateDLSSG && StreamlineContext::get().dlssg_viewport != context->viewport))) {
			WARN_PRINT("Disabling DLSS-G on viewport: " + itos((unsigned int)StreamlineContext::get().dlssg_viewport));
			dlssGOptions.mode = sl::DLSSGMode::eOff;
			if (!wantActivateDLSSG) {
				// Turned off on the same viewport (a menu, a pause): keep the resources for turning it back on.
				dlssGOptions.flags = sl::DLSSGFlags::eRetainResourcesWhenOff;
			}
			sl::Result result = StreamlineContext::get().slDLSSGSetOptions(StreamlineContext::get().dlssg_viewport, dlssGOptions);
			if (result != sl::Result::eOk) {
				ERR_FAIL_MSG("Failed to call streamline slDLSSGSetOptions. Result: " + String(StreamlineContext::result_to_string(result)));
			}

			StreamlineContext::get().dlssg_viewport = sl::ViewportHandle(-1);
			StreamlineContext::get().dlssg_last_status = 0;
			StreamlineContext::get().dlssg_frames_active = 0;
			StreamlineContext::get().dlssg_ui_recomposition = false;
		}

		// Wait for Reflex to be running before starting frame generation, otherwise the first
		// frames are presented as magenta. This costs at most one frame.
		canActivateDLSSG = canActivateDLSSG && StreamlineContext::get().reflex_is_running();

		// Enable a new DLSS-G context if needed, or follow a change of multiplier on the running one
		// (Streamline DLSS-G programming guide: options take effect at the next present).
		const uint32_t frames_wanted = wantActivateDLSSG ? _dlssg_frames_to_generate(context->viewport) : 0;
		const bool recompose_wanted = _dlssg_ui_recomposition_wanted();
		const bool start = canActivateDLSSG && wantActivateDLSSG && StreamlineContext::get().dlssg_viewport != context->viewport;
		const bool change = wantActivateDLSSG && StreamlineContext::get().dlssg_viewport == context->viewport && (frames_wanted != StreamlineContext::get().dlssg_frames_active || recompose_wanted != StreamlineContext::get().dlssg_ui_recomposition);
		if (start || change) {
			WARN_PRINT(vformat("%s DLSS-G on viewport %d: %dx (%d generated per rendered frame), UI recomposition %s.", start ? "Enabling" : "Changing", (unsigned int)context->viewport, frames_wanted + 1, frames_wanted, recompose_wanted ? "on" : "off"));

			dlssGOptions.mode = sl::DLSSGMode::eOn;
			dlssGOptions.numFramesToGenerate = frames_wanted;
			// Streamline 2.11+ (DLSS-G guide 6.6): with the HUD-less and UI buffers tagged, the scene and the UI are
			// interpolated separately and composited after, instead of the UI being warped with the scene.
			dlssGOptions.enableUserInterfaceRecomposition = recompose_wanted ? sl::Boolean::eTrue : sl::Boolean::eFalse;
			// Strongly recommended by the guide: turning frame generation off (a menu, a pause) keeps its
			// resources, so turning it back on does not stall to reallocate them.
			dlssGOptions.flags = sl::DLSSGFlags::eRetainResourcesWhenOff;
			dlssGOptions.onErrorCallback = _dlssg_api_error;
			sl::Result result = StreamlineContext::get().slDLSSGSetOptions(context->viewport, dlssGOptions);
			if (result != sl::Result::eOk) {
				ERR_FAIL_MSG("Failed to call streamline slDLSSGSetOptions. Result: " + String(StreamlineContext::result_to_string(result)));
			}

			StreamlineContext::get().dlssg_viewport = context->viewport;
			StreamlineContext::get().dlssg_frames_active = frames_wanted;
			StreamlineContext::get().dlssg_window_presented = 0;
			StreamlineContext::get().dlssg_window_rendered = 0;
			StreamlineContext::get().dlssg_frames_missing = false;
			StreamlineContext::get().dlssg_ui_recomposition = recompose_wanted;
		}

		// Report why frame generation is failing instead of silently presenting magenta frames.
		if (StreamlineContext::get().dlssg_viewport == context->viewport) {
			StreamlineContext::get().dlssg_report_status(context->viewport);
		}
	}

	// For scripts (Streamline.get_super_resolution_state): the sizes and modes of the
	// frame upscaled last, not only of the context made first, so the state follows a
	// resize (a new context per size) and a mode that fails to evaluate reads as off.
	StreamlineContext &sl_state = StreamlineContext::get();
	// The sizes are the frame's own textures', whatever the context was made for.
	{
		RD::TextureFormat out_format = RD::get_singleton()->texture_get_format(p_params.output);
		RD::TextureFormat in_format = RD::get_singleton()->texture_get_format(p_params.color);
		sl_state.sr_target = Vector2i(out_format.width, out_format.height);
		sl_state.sr_render = Vector2i(in_format.width, in_format.height);
	}
	sl_state.sr_mode = context->currentDlssOptions.mode;
	sl_state.rr_mode = context->rrMode;

	// Evaluate DLSS Super Resolution or DLSS Ray Reconstruction
	if ((use_dlss_rr ? context->currentDlssDOptions.mode : context->currentDlssOptions.mode) != sl::DLSSMode::eOff) {
		const sl::BaseStructure *inputs[] = { &context->viewport };
		sl::Result result;

		if (use_dlss_rr && StreamlineContext::get().streamline_capabilities.dlss_rr_available) {
			// Use DLSS Ray Reconstruction
			result = StreamlineContext::get().slEvaluateFeature(sl::kFeatureDLSS_RR, *StreamlineContext::get().render_token, inputs, 1, nativeCmdlist);
			if (result != sl::Result::eOk) {
				sl_state.rr_mode = sl::DLSSMode::eOff;
				// Name what was handed over, so a missing or mismatched input can be told apart.
				String inputs_desc = vformat(" (mode %s, output %dx%d, color %s, depth %s, motion %s, albedo %s, specular %s, normals %s, specular motion %s)",
						StreamlineContext::dlss_mode_name(context->currentDlssDOptions.mode), context->currentDlssDOptions.outputWidth, context->currentDlssDOptions.outputHeight,
						_dlss_texture_desc(p_params.color), _dlss_texture_desc(p_params.depth), _dlss_texture_desc(p_params.velocity),
						_dlss_texture_desc(p_params.dlss_rr_diffuse_albedo), _dlss_texture_desc(p_params.dlss_rr_specular_albedo),
						_dlss_texture_desc(p_params.dlss_rr_normal_roughness), _dlss_texture_desc(p_params.dlss_rr_specular_motion_vectors));
				ERR_FAIL_MSG("Failed to call streamline slEvaluateFeature for DLSS Ray Reconstruction. Result: " + String(StreamlineContext::result_to_string(result)) + inputs_desc);
			}
		} else if (StreamlineContext::get().streamline_capabilities.dlss_available) {
			// Use regular DLSS
			result = StreamlineContext::get().slEvaluateFeature(sl::kFeatureDLSS, *StreamlineContext::get().render_token, inputs, 1, nativeCmdlist);
			if (result != sl::Result::eOk) {
				sl_state.sr_mode = sl::DLSSMode::eOff;
				ERR_FAIL_MSG("Failed to call streamline slEvaluateFeature for DLSS Super Resolution. Result: " + String(StreamlineContext::result_to_string(result)));
			}
		}
	}

	// NIS support
	// **********
	if (p_params.sharpness > 0.0f && StreamlineContext::get().slNISSetOptions != nullptr && StreamlineContext::get().streamline_capabilities.nis_available) {
		{ // Set NIS settings
			sl::NISOptions options;
			options.hdrMode = sl::NISHDR::eNone;
			options.mode = sl::NISMode::eSharpen;
			options.sharpness = p_params.sharpness;
			StreamlineContext::get().slNISSetOptions(context->viewport, options);
		}

		{ // Tag NIS buffers
			sl::Resource resources[3];
			sl::ResourceTag resourceTags[3];
			int numResources = 0;

			assignResource(resources, resourceTags, numResources, p_params.output, sl::kBufferTypeScalingInputColor, sl::ResourceLifecycle::eOnlyValidNow);
			assignResource(resources, resourceTags, numResources, p_params.output, sl::kBufferTypeScalingOutputColor, sl::ResourceLifecycle::eValidUntilPresent);

			sl::Result result = StreamlineContext::get().set_tags(context->viewport, resourceTags, numResources, nativeCmdlist);
			if (result != sl::Result::eOk) {
				ERR_FAIL_MSG("Failed to call streamline slSetTag for NIS. Result: " + String(StreamlineContext::result_to_string(result)));
			}
		}

		{ // Evaluate NIS
			const sl::BaseStructure *inputs[] = { &context->viewport };
			sl::Result result = StreamlineContext::get().slEvaluateFeature(sl::kFeatureNIS, *StreamlineContext::get().render_token, inputs, 1, nativeCmdlist);
			if (result != sl::Result::eOk) {
				ERR_FAIL_MSG("Failed to call streamline slEvaluateFeature for NIS. Result: " + String(StreamlineContext::result_to_string(result)));
			}
		}
	}
}

void RendererRD::DLSSEffect::_upscale_internal_graph_callback(RenderingDeviceDriver *p_driver, RDD::CommandBufferID p_command_buffer, void *p_userdata) {
	DLSSContextInner *self = (DLSSContextInner *)p_userdata;
	self->last_effect->_upscale_internal(p_command_buffer, self->last_parameters);
}

bool DLSSEffect::is_ready(DLSSContext *p_context, bool p_ray_reconstruction) {
	DLSSContextInner *context = (DLSSContextInner *)p_context;
	// Each path has its own mode: a raster frame whose Super Resolution has none (a driver override
	// pins it to another size) was declared ready by Ray Reconstruction's, so its output, never
	// written, was presented as a corrupt frame.
	sl::DLSSMode mode = p_ray_reconstruction ? (context->rrMode != sl::DLSSMode::eOff ? context->rrMode : context->currentDlssOptions.mode) : context->currentDlssOptions.mode;
	if (mode == sl::DLSSMode::eOff) {
		return false; // unsupported mode.
	}
	if (context->delay > 0) {
		return false; // still in delay mode
	}
	return true;
}

namespace {
struct FrameGenerationUITags {
	RID hudless;
	RID ui;
};
FrameGenerationUITags fg_ui_tags; // One swap chain carries frame generation, so one pair a frame.
} // namespace

bool DLSSEffect::frame_generation_ui_wanted() {
	StreamlineContext &ctx = StreamlineContext::get();
	const bool wanted = ctx.is_game && ctx.dlssg_ui && ctx.dlssg_active() && ctx.slSetTag != nullptr && ctx.render_token != nullptr;
	if (!wanted) {
		ctx.dlssg_ui_tagged = false;
	}
	return wanted;
}

void DLSSEffect::frame_generation_ui_skipped(const char *p_reason) {
	StreamlineContext &ctx = StreamlineContext::get();
	ctx.dlssg_ui_tagged = false;
	if (strcmp(ctx.dlssg_ui_skip, p_reason) != 0) {
		print_line(vformat("DLSS Frame Generation UI inputs not taken: %s.", p_reason));
	}
	ctx.dlssg_ui_skip = p_reason;
}

void DLSSEffect::tag_frame_generation_ui(RID p_hudless, RID p_ui) {
	StreamlineContext::get().dlssg_ui_skip = "";
	ERR_FAIL_COND(!p_hudless.is_valid() || !p_ui.is_valid());
	fg_ui_tags.hudless = p_hudless;
	fg_ui_tags.ui = p_ui;
	// Declared as sampled, so the graph leaves both in the shader read layout/state the tags name, after the
	// passes that wrote them.
	RD::CallbackResource res[2];
	res[0].rid = p_hudless;
	res[0].usage = RD::CALLBACK_RESOURCE_USAGE_TEXTURE_SAMPLE;
	res[1].rid = p_ui;
	res[1].usage = RD::CALLBACK_RESOURCE_USAGE_TEXTURE_SAMPLE;
	RD::get_singleton()->driver_callback_add((RDD::DriverCallback)DLSSEffect::_tag_frame_generation_ui_graph_callback, &fg_ui_tags, VectorView<RD::CallbackResource>(res, 2));
}

void DLSSEffect::_tag_frame_generation_ui_graph_callback(RenderingDeviceDriver *p_driver, RDD::CommandBufferID p_command_buffer, void *p_userdata) {
	FrameGenerationUITags *tags = (FrameGenerationUITags *)p_userdata;
	StreamlineContext &ctx = StreamlineContext::get();
	if (!ctx.dlssg_active()) {
		return;
	}
	const bool is_d3d12 = RD::get_singleton()->get_device_api_name().to_lower() == "d3d12";
	void *native_cmdlist = p_driver->command_buffer_get_native_handle(p_command_buffer);

	sl::Resource resources[2];
	sl::ResourceTag resource_tags[2];
	const RID rids[2] = { tags->hudless, tags->ui };
	const sl::BufferType types[2] = { sl::kBufferTypeHUDLessColor, sl::kBufferTypeUIColorAndAlpha };
	for (int i = 0; i < 2; i++) {
		RD::TextureFormat format = RD::get_singleton()->texture_get_format(rids[i]);
		uint64_t image = RD::get_singleton()->get_driver_resource(RD::DriverResource::DRIVER_RESOURCE_TEXTURE, rids[i]);
		uint64_t view = RD::get_singleton()->get_driver_resource(RD::DriverResource::DRIVER_RESOURCE_TEXTURE_VIEW, rids[i]);
		uint64_t memory = RD::get_singleton()->get_driver_resource(RD::DriverResource::DRIVER_RESOURCE_TEXTURE_DEVICE_MEMORY, rids[i]);
		uint64_t native_format = RD::get_singleton()->get_driver_resource(RD::DriverResource::DRIVER_RESOURCE_TEXTURE_DATA_FORMAT, rids[i]);
		uint64_t usage = RD::get_singleton()->get_driver_resource(RD::DriverResource::DRIVER_RESOURCE_TEXTURE_USAGE_FLAGS, rids[i]);
		if (is_d3d12) {
			resources[i] = sl::Resource(sl::ResourceType::eTex2d, (void *)view, DLSS_D3D12_RESOURCE_STATE_NON_PIXEL_SR);
		} else {
			resources[i] = sl::Resource(sl::ResourceType::eTex2d, (void *)image, (void *)memory, (void *)view, DLSS_VK_IMAGE_LAYOUT_SHADER_READ_ONLY);
		}
		resources[i].width = format.width;
		resources[i].height = format.height;
		resources[i].nativeFormat = native_format;
		resources[i].arrayLayers = format.array_layers;
		resources[i].flags = 0;
		resources[i].mipLevels = format.mipmaps;
		resources[i].usage = usage;
		resource_tags[i] = sl::ResourceTag(resources + i, types[i], sl::ResourceLifecycle::eValidUntilPresent, nullptr);
	}
	sl::Result result = ctx.set_tags(ctx.dlssg_viewport, resource_tags, 2, native_cmdlist);
	ctx.dlssg_ui_tagged = result == sl::Result::eOk;
	if (result != sl::Result::eOk) {
		ERR_PRINT_ONCE("Failed to tag DLSS Frame Generation HUD-less and UI buffers. Result: " + String(StreamlineContext::result_to_string(result)));
	}
}
#else
DLSSEffect::DLSSEffect() {}
DLSSEffect::~DLSSEffect() {}
DLSSContext *DLSSEffect::create_context(Size2i p_internal_size, Size2i p_target_size) {
	return nullptr;
}
void DLSSEffect::upscale(const DLSSContext::Parameters &p_params) {}
bool DLSSEffect::is_ready(DLSSContext *p_context, bool p_ray_reconstruction) {
	return false;
}
void DLSSEffect::_upscale_internal(RDD::CommandBufferID cmdid, const DLSSContext::Parameters &p_params) {}
void DLSSEffect::_upscale_internal_graph_callback(RenderingDeviceDriver *p_driver, RDD::CommandBufferID p_command_buffer, void *p_userdata) {}
bool DLSSEffect::frame_generation_ui_wanted() {
	return false;
}
void DLSSEffect::tag_frame_generation_ui(RID p_hudless, RID p_ui) {}
void DLSSEffect::frame_generation_ui_skipped(const char *p_reason) {}
void DLSSEffect::_tag_frame_generation_ui_graph_callback(RenderingDeviceDriver *p_driver, RDD::CommandBufferID p_command_buffer, void *p_userdata) {}
#endif
