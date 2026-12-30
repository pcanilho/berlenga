/**************************************************************************/
/*  rendering_device_driver_vulkan.cpp                                    */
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

#include "rendering_device_driver_vulkan.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/error/error_backtrace.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/os/os.h"
#include "core/os/slow_call_trace.h"
#include "core/os/thread.h"
#include "core/templates/fixed_vector.h"
#include "core/templates/safe_refcount.h"
#include "drivers/metal/spirv_relaxed_to_half.h"
#include "drivers/vulkan/vulkan_hooks.h"
#include "servers/rendering/rendering_server_enums.h"

#include <thirdparty/misc/smolv.h>

#include <atomic>
#include <memory>

#if defined(STREAMLINE_ENABLED)
#include "drivers/streamline/streamline.h"
#endif

#include "drivers/aftermath/aftermath.h"

#if defined(SWAPPY_FRAME_PACING_ENABLED)
#include "platform/android/java_godot_wrapper.h"
#include "platform/android/os_android.h"
#include "platform/android/thread_jandroid.h"

#include <thirdparty/swappy-frame-pacing/swappyVk.h>
#endif

#define ARRAY_SIZE(a) std_size(a)

// Disable raytracing support on macOS and iOS due to MoltenVK limitations.
#if !(defined(MACOS_ENABLED) || defined(IOS_ENABLED))
#define VULKAN_RAYTRACING_ENABLED 1
#else
#define VULKAN_RAYTRACING_ENABLED 0
#endif

#define PRINT_NATIVE_COMMANDS 0

// Enable the use of re-spirv for optimizing shaders after applying specialization constants.
#define RESPV_ENABLED 1

// Only enable function inlining for re-spirv when dealing with a shader that uses specialization constants.
#define RESPV_ONLY_INLINE_SHADERS_WITH_SPEC_CONSTANTS 1

// Print additional information about every shader optimized with re-spirv.
#define RESPV_VERBOSE 0

// Disable dead code elimination when using re-spirv.
#define RESPV_DONT_REMOVE_DEAD_CODE 0

// Record numerous statistics about pipeline creation such as time and shader sizes. When combined with enabling
// and disabling re-spirv, this can be used to measure its effects.
#define RECORD_PIPELINE_STATISTICS 0

#if RECORD_PIPELINE_STATISTICS
#include "core/io/file_access.h"
#define RECORD_PIPELINE_STATISTICS_PATH "./pipelines.csv"
#endif

/*****************/
/**** GENERIC ****/
/*****************/

#if defined(DEBUG_ENABLED) || defined(DEV_ENABLED)
static const uint32_t BREADCRUMB_BUFFER_ENTRIES = 512u;
#endif

static const uint32_t MAX_DYNAMIC_BUFFERS = 8u; // Minimum guaranteed by Vulkan.

static const VkFormat RD_TO_VK_FORMAT[RDD::DATA_FORMAT_MAX] = {
	VK_FORMAT_R4G4_UNORM_PACK8,
	VK_FORMAT_R4G4B4A4_UNORM_PACK16,
	VK_FORMAT_B4G4R4A4_UNORM_PACK16,
	VK_FORMAT_R5G6B5_UNORM_PACK16,
	VK_FORMAT_B5G6R5_UNORM_PACK16,
	VK_FORMAT_R5G5B5A1_UNORM_PACK16,
	VK_FORMAT_B5G5R5A1_UNORM_PACK16,
	VK_FORMAT_A1R5G5B5_UNORM_PACK16,
	VK_FORMAT_R8_UNORM,
	VK_FORMAT_R8_SNORM,
	VK_FORMAT_R8_USCALED,
	VK_FORMAT_R8_SSCALED,
	VK_FORMAT_R8_UINT,
	VK_FORMAT_R8_SINT,
	VK_FORMAT_R8_SRGB,
	VK_FORMAT_R8G8_UNORM,
	VK_FORMAT_R8G8_SNORM,
	VK_FORMAT_R8G8_USCALED,
	VK_FORMAT_R8G8_SSCALED,
	VK_FORMAT_R8G8_UINT,
	VK_FORMAT_R8G8_SINT,
	VK_FORMAT_R8G8_SRGB,
	VK_FORMAT_R8G8B8_UNORM,
	VK_FORMAT_R8G8B8_SNORM,
	VK_FORMAT_R8G8B8_USCALED,
	VK_FORMAT_R8G8B8_SSCALED,
	VK_FORMAT_R8G8B8_UINT,
	VK_FORMAT_R8G8B8_SINT,
	VK_FORMAT_R8G8B8_SRGB,
	VK_FORMAT_B8G8R8_UNORM,
	VK_FORMAT_B8G8R8_SNORM,
	VK_FORMAT_B8G8R8_USCALED,
	VK_FORMAT_B8G8R8_SSCALED,
	VK_FORMAT_B8G8R8_UINT,
	VK_FORMAT_B8G8R8_SINT,
	VK_FORMAT_B8G8R8_SRGB,
	VK_FORMAT_R8G8B8A8_UNORM,
	VK_FORMAT_R8G8B8A8_SNORM,
	VK_FORMAT_R8G8B8A8_USCALED,
	VK_FORMAT_R8G8B8A8_SSCALED,
	VK_FORMAT_R8G8B8A8_UINT,
	VK_FORMAT_R8G8B8A8_SINT,
	VK_FORMAT_R8G8B8A8_SRGB,
	VK_FORMAT_B8G8R8A8_UNORM,
	VK_FORMAT_B8G8R8A8_SNORM,
	VK_FORMAT_B8G8R8A8_USCALED,
	VK_FORMAT_B8G8R8A8_SSCALED,
	VK_FORMAT_B8G8R8A8_UINT,
	VK_FORMAT_B8G8R8A8_SINT,
	VK_FORMAT_B8G8R8A8_SRGB,
	VK_FORMAT_A8B8G8R8_UNORM_PACK32,
	VK_FORMAT_A8B8G8R8_SNORM_PACK32,
	VK_FORMAT_A8B8G8R8_USCALED_PACK32,
	VK_FORMAT_A8B8G8R8_SSCALED_PACK32,
	VK_FORMAT_A8B8G8R8_UINT_PACK32,
	VK_FORMAT_A8B8G8R8_SINT_PACK32,
	VK_FORMAT_A8B8G8R8_SRGB_PACK32,
	VK_FORMAT_A2R10G10B10_UNORM_PACK32,
	VK_FORMAT_A2R10G10B10_SNORM_PACK32,
	VK_FORMAT_A2R10G10B10_USCALED_PACK32,
	VK_FORMAT_A2R10G10B10_SSCALED_PACK32,
	VK_FORMAT_A2R10G10B10_UINT_PACK32,
	VK_FORMAT_A2R10G10B10_SINT_PACK32,
	VK_FORMAT_A2B10G10R10_UNORM_PACK32,
	VK_FORMAT_A2B10G10R10_SNORM_PACK32,
	VK_FORMAT_A2B10G10R10_USCALED_PACK32,
	VK_FORMAT_A2B10G10R10_SSCALED_PACK32,
	VK_FORMAT_A2B10G10R10_UINT_PACK32,
	VK_FORMAT_A2B10G10R10_SINT_PACK32,
	VK_FORMAT_R16_UNORM,
	VK_FORMAT_R16_SNORM,
	VK_FORMAT_R16_USCALED,
	VK_FORMAT_R16_SSCALED,
	VK_FORMAT_R16_UINT,
	VK_FORMAT_R16_SINT,
	VK_FORMAT_R16_SFLOAT,
	VK_FORMAT_R16G16_UNORM,
	VK_FORMAT_R16G16_SNORM,
	VK_FORMAT_R16G16_USCALED,
	VK_FORMAT_R16G16_SSCALED,
	VK_FORMAT_R16G16_UINT,
	VK_FORMAT_R16G16_SINT,
	VK_FORMAT_R16G16_SFLOAT,
	VK_FORMAT_R16G16B16_UNORM,
	VK_FORMAT_R16G16B16_SNORM,
	VK_FORMAT_R16G16B16_USCALED,
	VK_FORMAT_R16G16B16_SSCALED,
	VK_FORMAT_R16G16B16_UINT,
	VK_FORMAT_R16G16B16_SINT,
	VK_FORMAT_R16G16B16_SFLOAT,
	VK_FORMAT_R16G16B16A16_UNORM,
	VK_FORMAT_R16G16B16A16_SNORM,
	VK_FORMAT_R16G16B16A16_USCALED,
	VK_FORMAT_R16G16B16A16_SSCALED,
	VK_FORMAT_R16G16B16A16_UINT,
	VK_FORMAT_R16G16B16A16_SINT,
	VK_FORMAT_R16G16B16A16_SFLOAT,
	VK_FORMAT_R32_UINT,
	VK_FORMAT_R32_SINT,
	VK_FORMAT_R32_SFLOAT,
	VK_FORMAT_R32G32_UINT,
	VK_FORMAT_R32G32_SINT,
	VK_FORMAT_R32G32_SFLOAT,
	VK_FORMAT_R32G32B32_UINT,
	VK_FORMAT_R32G32B32_SINT,
	VK_FORMAT_R32G32B32_SFLOAT,
	VK_FORMAT_R32G32B32A32_UINT,
	VK_FORMAT_R32G32B32A32_SINT,
	VK_FORMAT_R32G32B32A32_SFLOAT,
	VK_FORMAT_R64_UINT,
	VK_FORMAT_R64_SINT,
	VK_FORMAT_R64_SFLOAT,
	VK_FORMAT_R64G64_UINT,
	VK_FORMAT_R64G64_SINT,
	VK_FORMAT_R64G64_SFLOAT,
	VK_FORMAT_R64G64B64_UINT,
	VK_FORMAT_R64G64B64_SINT,
	VK_FORMAT_R64G64B64_SFLOAT,
	VK_FORMAT_R64G64B64A64_UINT,
	VK_FORMAT_R64G64B64A64_SINT,
	VK_FORMAT_R64G64B64A64_SFLOAT,
	VK_FORMAT_B10G11R11_UFLOAT_PACK32,
	VK_FORMAT_E5B9G9R9_UFLOAT_PACK32,
	VK_FORMAT_D16_UNORM,
	VK_FORMAT_X8_D24_UNORM_PACK32,
	VK_FORMAT_D32_SFLOAT,
	VK_FORMAT_S8_UINT,
	VK_FORMAT_D16_UNORM_S8_UINT,
	VK_FORMAT_D24_UNORM_S8_UINT,
	VK_FORMAT_D32_SFLOAT_S8_UINT,
	VK_FORMAT_BC1_RGB_UNORM_BLOCK,
	VK_FORMAT_BC1_RGB_SRGB_BLOCK,
	VK_FORMAT_BC1_RGBA_UNORM_BLOCK,
	VK_FORMAT_BC1_RGBA_SRGB_BLOCK,
	VK_FORMAT_BC2_UNORM_BLOCK,
	VK_FORMAT_BC2_SRGB_BLOCK,
	VK_FORMAT_BC3_UNORM_BLOCK,
	VK_FORMAT_BC3_SRGB_BLOCK,
	VK_FORMAT_BC4_UNORM_BLOCK,
	VK_FORMAT_BC4_SNORM_BLOCK,
	VK_FORMAT_BC5_UNORM_BLOCK,
	VK_FORMAT_BC5_SNORM_BLOCK,
	VK_FORMAT_BC6H_UFLOAT_BLOCK,
	VK_FORMAT_BC6H_SFLOAT_BLOCK,
	VK_FORMAT_BC7_UNORM_BLOCK,
	VK_FORMAT_BC7_SRGB_BLOCK,
	VK_FORMAT_ETC2_R8G8B8_UNORM_BLOCK,
	VK_FORMAT_ETC2_R8G8B8_SRGB_BLOCK,
	VK_FORMAT_ETC2_R8G8B8A1_UNORM_BLOCK,
	VK_FORMAT_ETC2_R8G8B8A1_SRGB_BLOCK,
	VK_FORMAT_ETC2_R8G8B8A8_UNORM_BLOCK,
	VK_FORMAT_ETC2_R8G8B8A8_SRGB_BLOCK,
	VK_FORMAT_EAC_R11_UNORM_BLOCK,
	VK_FORMAT_EAC_R11_SNORM_BLOCK,
	VK_FORMAT_EAC_R11G11_UNORM_BLOCK,
	VK_FORMAT_EAC_R11G11_SNORM_BLOCK,
	VK_FORMAT_ASTC_4x4_UNORM_BLOCK,
	VK_FORMAT_ASTC_4x4_SRGB_BLOCK,
	VK_FORMAT_ASTC_5x4_UNORM_BLOCK,
	VK_FORMAT_ASTC_5x4_SRGB_BLOCK,
	VK_FORMAT_ASTC_5x5_UNORM_BLOCK,
	VK_FORMAT_ASTC_5x5_SRGB_BLOCK,
	VK_FORMAT_ASTC_6x5_UNORM_BLOCK,
	VK_FORMAT_ASTC_6x5_SRGB_BLOCK,
	VK_FORMAT_ASTC_6x6_UNORM_BLOCK,
	VK_FORMAT_ASTC_6x6_SRGB_BLOCK,
	VK_FORMAT_ASTC_8x5_UNORM_BLOCK,
	VK_FORMAT_ASTC_8x5_SRGB_BLOCK,
	VK_FORMAT_ASTC_8x6_UNORM_BLOCK,
	VK_FORMAT_ASTC_8x6_SRGB_BLOCK,
	VK_FORMAT_ASTC_8x8_UNORM_BLOCK,
	VK_FORMAT_ASTC_8x8_SRGB_BLOCK,
	VK_FORMAT_ASTC_10x5_UNORM_BLOCK,
	VK_FORMAT_ASTC_10x5_SRGB_BLOCK,
	VK_FORMAT_ASTC_10x6_UNORM_BLOCK,
	VK_FORMAT_ASTC_10x6_SRGB_BLOCK,
	VK_FORMAT_ASTC_10x8_UNORM_BLOCK,
	VK_FORMAT_ASTC_10x8_SRGB_BLOCK,
	VK_FORMAT_ASTC_10x10_UNORM_BLOCK,
	VK_FORMAT_ASTC_10x10_SRGB_BLOCK,
	VK_FORMAT_ASTC_12x10_UNORM_BLOCK,
	VK_FORMAT_ASTC_12x10_SRGB_BLOCK,
	VK_FORMAT_ASTC_12x12_UNORM_BLOCK,
	VK_FORMAT_ASTC_12x12_SRGB_BLOCK,
	VK_FORMAT_G8B8G8R8_422_UNORM,
	VK_FORMAT_B8G8R8G8_422_UNORM,
	VK_FORMAT_G8_B8_R8_3PLANE_420_UNORM,
	VK_FORMAT_G8_B8R8_2PLANE_420_UNORM,
	VK_FORMAT_G8_B8_R8_3PLANE_422_UNORM,
	VK_FORMAT_G8_B8R8_2PLANE_422_UNORM,
	VK_FORMAT_G8_B8_R8_3PLANE_444_UNORM,
	VK_FORMAT_R10X6_UNORM_PACK16,
	VK_FORMAT_R10X6G10X6_UNORM_2PACK16,
	VK_FORMAT_R10X6G10X6B10X6A10X6_UNORM_4PACK16,
	VK_FORMAT_G10X6B10X6G10X6R10X6_422_UNORM_4PACK16,
	VK_FORMAT_B10X6G10X6R10X6G10X6_422_UNORM_4PACK16,
	VK_FORMAT_G10X6_B10X6_R10X6_3PLANE_420_UNORM_3PACK16,
	VK_FORMAT_G10X6_B10X6R10X6_2PLANE_420_UNORM_3PACK16,
	VK_FORMAT_G10X6_B10X6_R10X6_3PLANE_422_UNORM_3PACK16,
	VK_FORMAT_G10X6_B10X6R10X6_2PLANE_422_UNORM_3PACK16,
	VK_FORMAT_G10X6_B10X6_R10X6_3PLANE_444_UNORM_3PACK16,
	VK_FORMAT_R12X4_UNORM_PACK16,
	VK_FORMAT_R12X4G12X4_UNORM_2PACK16,
	VK_FORMAT_R12X4G12X4B12X4A12X4_UNORM_4PACK16,
	VK_FORMAT_G12X4B12X4G12X4R12X4_422_UNORM_4PACK16,
	VK_FORMAT_B12X4G12X4R12X4G12X4_422_UNORM_4PACK16,
	VK_FORMAT_G12X4_B12X4_R12X4_3PLANE_420_UNORM_3PACK16,
	VK_FORMAT_G12X4_B12X4R12X4_2PLANE_420_UNORM_3PACK16,
	VK_FORMAT_G12X4_B12X4_R12X4_3PLANE_422_UNORM_3PACK16,
	VK_FORMAT_G12X4_B12X4R12X4_2PLANE_422_UNORM_3PACK16,
	VK_FORMAT_G12X4_B12X4_R12X4_3PLANE_444_UNORM_3PACK16,
	VK_FORMAT_G16B16G16R16_422_UNORM,
	VK_FORMAT_B16G16R16G16_422_UNORM,
	VK_FORMAT_G16_B16_R16_3PLANE_420_UNORM,
	VK_FORMAT_G16_B16R16_2PLANE_420_UNORM,
	VK_FORMAT_G16_B16_R16_3PLANE_422_UNORM,
	VK_FORMAT_G16_B16R16_2PLANE_422_UNORM,
	VK_FORMAT_G16_B16_R16_3PLANE_444_UNORM,
	VK_FORMAT_ASTC_4x4_SFLOAT_BLOCK,
	VK_FORMAT_ASTC_5x4_SFLOAT_BLOCK,
	VK_FORMAT_ASTC_5x5_SFLOAT_BLOCK,
	VK_FORMAT_ASTC_6x5_SFLOAT_BLOCK,
	VK_FORMAT_ASTC_6x6_SFLOAT_BLOCK,
	VK_FORMAT_ASTC_8x5_SFLOAT_BLOCK,
	VK_FORMAT_ASTC_8x6_SFLOAT_BLOCK,
	VK_FORMAT_ASTC_8x8_SFLOAT_BLOCK,
	VK_FORMAT_ASTC_10x5_SFLOAT_BLOCK,
	VK_FORMAT_ASTC_10x6_SFLOAT_BLOCK,
	VK_FORMAT_ASTC_10x8_SFLOAT_BLOCK,
	VK_FORMAT_ASTC_10x10_SFLOAT_BLOCK,
	VK_FORMAT_ASTC_12x10_SFLOAT_BLOCK,
	VK_FORMAT_ASTC_12x12_SFLOAT_BLOCK,
};

static VkImageLayout RD_TO_VK_LAYOUT[RDD::TEXTURE_LAYOUT_MAX] = {
	VK_IMAGE_LAYOUT_UNDEFINED, // TEXTURE_LAYOUT_UNDEFINED
	VK_IMAGE_LAYOUT_GENERAL, // TEXTURE_LAYOUT_GENERAL
	VK_IMAGE_LAYOUT_GENERAL, // TEXTURE_LAYOUT_STORAGE_OPTIMAL
	VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, // TEXTURE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL
	VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, // TEXTURE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL
	VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL, // TEXTURE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL
	VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, // TEXTURE_LAYOUT_SHADER_READ_ONLY_OPTIMAL
	VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, // TEXTURE_LAYOUT_COPY_SRC_OPTIMAL
	VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, // TEXTURE_LAYOUT_COPY_DST_OPTIMAL
	VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, // TEXTURE_LAYOUT_RESOLVE_SRC_OPTIMAL
	VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, // TEXTURE_LAYOUT_RESOLVE_DST_OPTIMAL
	VK_IMAGE_LAYOUT_FRAGMENT_SHADING_RATE_ATTACHMENT_OPTIMAL_KHR, // TEXTURE_LAYOUT_FRAGMENT_SHADING_RATE_ATTACHMENT_OPTIMAL
	VK_IMAGE_LAYOUT_FRAGMENT_DENSITY_MAP_OPTIMAL_EXT, // TEXTURE_LAYOUT_FRAGMENT_DENSITY_MAP_ATTACHMENT_OPTIMAL
};

static VkPipelineStageFlags _rd_to_vk_pipeline_stages(BitField<RDD::PipelineStageBits> p_stages) {
	VkPipelineStageFlags vk_flags = 0;
	if (p_stages.has_flag(RDD::PIPELINE_STAGE_COPY_BIT) || p_stages.has_flag(RDD::PIPELINE_STAGE_RESOLVE_BIT)) {
		// Transfer has been split into copy and resolve bits. Clear them and merge them into one bit.
		vk_flags |= VK_PIPELINE_STAGE_TRANSFER_BIT;
		p_stages.clear_flag(RDD::PIPELINE_STAGE_COPY_BIT);
		p_stages.clear_flag(RDD::PIPELINE_STAGE_RESOLVE_BIT);
	}

	if (p_stages.has_flag(RDD::PIPELINE_STAGE_CLEAR_STORAGE_BIT)) {
		// Vulkan should never use this as API_TRAIT_CLEAR_RESOURCES_WITH_VIEWS is not specified.
		// Therefore, storage is never cleared with an explicit command.
		p_stages.clear_flag(RDD::PIPELINE_STAGE_CLEAR_STORAGE_BIT);
	}

	// The rest of the flags have compatible numeric values with Vulkan.
	return VkPipelineStageFlags(p_stages) | vk_flags;
}

static VkAccessFlags _rd_to_vk_access_flags(BitField<RDD::BarrierAccessBits> p_access) {
	VkAccessFlags vk_flags = 0;
	if (p_access.has_flag(RDD::BARRIER_ACCESS_COPY_READ_BIT) || p_access.has_flag(RDD::BARRIER_ACCESS_RESOLVE_READ_BIT)) {
		vk_flags |= VK_ACCESS_TRANSFER_READ_BIT;
		p_access.clear_flag(RDD::BARRIER_ACCESS_COPY_READ_BIT);
		p_access.clear_flag(RDD::BARRIER_ACCESS_RESOLVE_READ_BIT);
	}

	if (p_access.has_flag(RDD::BARRIER_ACCESS_COPY_WRITE_BIT) || p_access.has_flag(RDD::BARRIER_ACCESS_RESOLVE_WRITE_BIT)) {
		vk_flags |= VK_ACCESS_TRANSFER_WRITE_BIT;
		p_access.clear_flag(RDD::BARRIER_ACCESS_COPY_WRITE_BIT);
		p_access.clear_flag(RDD::BARRIER_ACCESS_RESOLVE_WRITE_BIT);
	}

	if (p_access.has_flag(RDD::BARRIER_ACCESS_STORAGE_CLEAR_BIT)) {
		// Vulkan should never use this as API_TRAIT_CLEAR_RESOURCES_WITH_VIEWS is not specified.
		// Therefore, storage is never cleared with an explicit command.
		p_access.clear_flag(RDD::BARRIER_ACCESS_STORAGE_CLEAR_BIT);
	}

	// The rest of the flags have compatible numeric values with Vulkan.
	return VkAccessFlags(p_access) | vk_flags;
}

// RDD::CompareOperator == VkCompareOp.
static_assert(ENUM_MEMBERS_EQUAL(RDD::COMPARE_OP_NEVER, VK_COMPARE_OP_NEVER));
static_assert(ENUM_MEMBERS_EQUAL(RDD::COMPARE_OP_LESS, VK_COMPARE_OP_LESS));
static_assert(ENUM_MEMBERS_EQUAL(RDD::COMPARE_OP_EQUAL, VK_COMPARE_OP_EQUAL));
static_assert(ENUM_MEMBERS_EQUAL(RDD::COMPARE_OP_LESS_OR_EQUAL, VK_COMPARE_OP_LESS_OR_EQUAL));
static_assert(ENUM_MEMBERS_EQUAL(RDD::COMPARE_OP_GREATER, VK_COMPARE_OP_GREATER));
static_assert(ENUM_MEMBERS_EQUAL(RDD::COMPARE_OP_NOT_EQUAL, VK_COMPARE_OP_NOT_EQUAL));
static_assert(ENUM_MEMBERS_EQUAL(RDD::COMPARE_OP_GREATER_OR_EQUAL, VK_COMPARE_OP_GREATER_OR_EQUAL));
static_assert(ENUM_MEMBERS_EQUAL(RDD::COMPARE_OP_ALWAYS, VK_COMPARE_OP_ALWAYS));

static_assert(ARRAYS_COMPATIBLE_FIELDWISE(Rect2i, VkRect2D));

uint32_t RenderingDeviceDriverVulkan::SubgroupCapabilities::supported_stages_flags_rd() const {
	uint32_t flags = 0;

	if (supported_stages & VK_SHADER_STAGE_VERTEX_BIT) {
		flags += SHADER_STAGE_VERTEX_BIT;
	}
	if (supported_stages & VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT) {
		flags += SHADER_STAGE_TESSELATION_CONTROL_BIT;
	}
	if (supported_stages & VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT) {
		flags += SHADER_STAGE_TESSELATION_EVALUATION_BIT;
	}
	if (supported_stages & VK_SHADER_STAGE_GEOMETRY_BIT) {
		// FIXME: Add shader stage geometry bit.
	}
	if (supported_stages & VK_SHADER_STAGE_FRAGMENT_BIT) {
		flags += SHADER_STAGE_FRAGMENT_BIT;
	}
	if (supported_stages & VK_SHADER_STAGE_COMPUTE_BIT) {
		flags += SHADER_STAGE_COMPUTE_BIT;
	}
	if (supported_stages & VK_SHADER_STAGE_RAYGEN_BIT_KHR) {
		flags += SHADER_STAGE_RAYGEN_BIT;
	}
	if (supported_stages & VK_SHADER_STAGE_ANY_HIT_BIT_KHR) {
		flags += SHADER_STAGE_ANY_HIT_BIT;
	}
	if (supported_stages & VK_SHADER_STAGE_CLOSEST_HIT_BIT_KHR) {
		flags += SHADER_STAGE_CLOSEST_HIT_BIT;
	}
	if (supported_stages & VK_SHADER_STAGE_MISS_BIT_KHR) {
		flags += SHADER_STAGE_MISS_BIT;
	}
	if (supported_stages & VK_SHADER_STAGE_INTERSECTION_BIT_KHR) {
		flags += SHADER_STAGE_INTERSECTION_BIT;
	}
	if (supported_stages & VK_SHADER_STAGE_CALLABLE_BIT_KHR) {
		flags += SHADER_STAGE_CALLABLE_BIT;
	}
	if (supported_stages & VK_SHADER_STAGE_TASK_BIT_EXT) {
		flags += SHADER_STAGE_TASK_BIT;
	}
	if (supported_stages & VK_SHADER_STAGE_MESH_BIT_EXT) {
		flags += SHADER_STAGE_MESH_BIT;
	}

	return flags;
}

String RenderingDeviceDriverVulkan::SubgroupCapabilities::supported_stages_desc() const {
	String res;

	if (supported_stages & VK_SHADER_STAGE_VERTEX_BIT) {
		res += ", STAGE_VERTEX";
	}
	if (supported_stages & VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT) {
		res += ", STAGE_TESSELLATION_CONTROL";
	}
	if (supported_stages & VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT) {
		res += ", STAGE_TESSELLATION_EVALUATION";
	}
	if (supported_stages & VK_SHADER_STAGE_GEOMETRY_BIT) {
		res += ", STAGE_GEOMETRY";
	}
	if (supported_stages & VK_SHADER_STAGE_FRAGMENT_BIT) {
		res += ", STAGE_FRAGMENT";
	}
	if (supported_stages & VK_SHADER_STAGE_COMPUTE_BIT) {
		res += ", STAGE_COMPUTE";
	}

	// These are not defined on Android GRMBL.
	if (supported_stages & 0x00000100 /* VK_SHADER_STAGE_RAYGEN_BIT_KHR */) {
		res += ", STAGE_RAYGEN_KHR";
	}
	if (supported_stages & 0x00000200 /* VK_SHADER_STAGE_ANY_HIT_BIT_KHR */) {
		res += ", STAGE_ANY_HIT_KHR";
	}
	if (supported_stages & 0x00000400 /* VK_SHADER_STAGE_CLOSEST_HIT_BIT_KHR */) {
		res += ", STAGE_CLOSEST_HIT_KHR";
	}
	if (supported_stages & 0x00000800 /* VK_SHADER_STAGE_MISS_BIT_KHR */) {
		res += ", STAGE_MISS_KHR";
	}
	if (supported_stages & 0x00001000 /* VK_SHADER_STAGE_INTERSECTION_BIT_KHR */) {
		res += ", STAGE_INTERSECTION_KHR";
	}
	if (supported_stages & 0x00002000 /* VK_SHADER_STAGE_CALLABLE_BIT_KHR */) {
		res += ", STAGE_CALLABLE_KHR";
	}
	if (supported_stages & 0x00000040 /* VK_SHADER_STAGE_TASK_BIT_NV */) {
		res += ", STAGE_TASK_NV";
	}
	if (supported_stages & 0x00000080 /* VK_SHADER_STAGE_MESH_BIT_NV */) {
		res += ", STAGE_MESH_NV";
	}

	return res.substr(2); // Remove first ", ".
}

uint32_t RenderingDeviceDriverVulkan::SubgroupCapabilities::supported_operations_flags_rd() const {
	uint32_t flags = 0;

	if (supported_operations & VK_SUBGROUP_FEATURE_BASIC_BIT) {
		flags += SUBGROUP_BASIC_BIT;
	}
	if (supported_operations & VK_SUBGROUP_FEATURE_VOTE_BIT) {
		flags += SUBGROUP_VOTE_BIT;
	}
	if (supported_operations & VK_SUBGROUP_FEATURE_ARITHMETIC_BIT) {
		flags += SUBGROUP_ARITHMETIC_BIT;
	}
	if (supported_operations & VK_SUBGROUP_FEATURE_BALLOT_BIT) {
		flags += SUBGROUP_BALLOT_BIT;
	}
	if (supported_operations & VK_SUBGROUP_FEATURE_SHUFFLE_BIT) {
		flags += SUBGROUP_SHUFFLE_BIT;
	}
	if (supported_operations & VK_SUBGROUP_FEATURE_SHUFFLE_RELATIVE_BIT) {
		flags += SUBGROUP_SHUFFLE_RELATIVE_BIT;
	}
	if (supported_operations & VK_SUBGROUP_FEATURE_CLUSTERED_BIT) {
		flags += SUBGROUP_CLUSTERED_BIT;
	}
	if (supported_operations & VK_SUBGROUP_FEATURE_QUAD_BIT) {
		flags += SUBGROUP_QUAD_BIT;
	}

	return flags;
}

String RenderingDeviceDriverVulkan::SubgroupCapabilities::supported_operations_desc() const {
	String res;

	if (supported_operations & VK_SUBGROUP_FEATURE_BASIC_BIT) {
		res += ", FEATURE_BASIC";
	}
	if (supported_operations & VK_SUBGROUP_FEATURE_VOTE_BIT) {
		res += ", FEATURE_VOTE";
	}
	if (supported_operations & VK_SUBGROUP_FEATURE_ARITHMETIC_BIT) {
		res += ", FEATURE_ARITHMETIC";
	}
	if (supported_operations & VK_SUBGROUP_FEATURE_BALLOT_BIT) {
		res += ", FEATURE_BALLOT";
	}
	if (supported_operations & VK_SUBGROUP_FEATURE_SHUFFLE_BIT) {
		res += ", FEATURE_SHUFFLE";
	}
	if (supported_operations & VK_SUBGROUP_FEATURE_SHUFFLE_RELATIVE_BIT) {
		res += ", FEATURE_SHUFFLE_RELATIVE";
	}
	if (supported_operations & VK_SUBGROUP_FEATURE_CLUSTERED_BIT) {
		res += ", FEATURE_CLUSTERED";
	}
	if (supported_operations & VK_SUBGROUP_FEATURE_QUAD_BIT) {
		res += ", FEATURE_QUAD";
	}
	if (supported_operations & VK_SUBGROUP_FEATURE_PARTITIONED_BIT_NV) {
		res += ", FEATURE_PARTITIONED_NV";
	}

	return res.substr(2); // Remove first ", ".
}

/*****************/
/**** GENERIC ****/
/*****************/

void RenderingDeviceDriverVulkan::_register_requested_device_extension(const CharString &p_extension_name, bool p_required) {
	ERR_FAIL_COND(requested_device_extensions.has(p_extension_name));
	requested_device_extensions[p_extension_name] = p_required;
}

Error RenderingDeviceDriverVulkan::_initialize_device_extensions() {
	enabled_device_extension_names.clear();

	_register_requested_device_extension(VK_KHR_SWAPCHAIN_EXTENSION_NAME, true);
	_register_requested_device_extension(VK_KHR_MULTIVIEW_EXTENSION_NAME, false);
	_register_requested_device_extension(VK_KHR_FRAGMENT_SHADING_RATE_EXTENSION_NAME, false);
	_register_requested_device_extension(VK_EXT_FRAGMENT_DENSITY_MAP_EXTENSION_NAME, false);
	_register_requested_device_extension(VK_EXT_FRAGMENT_DENSITY_MAP_2_EXTENSION_NAME, false);
	_register_requested_device_extension(VK_QCOM_FRAGMENT_DENSITY_MAP_OFFSET_EXTENSION_NAME, false);
	_register_requested_device_extension(VK_KHR_CREATE_RENDERPASS_2_EXTENSION_NAME, false);
	_register_requested_device_extension(VK_KHR_SHADER_FLOAT16_INT8_EXTENSION_NAME, false);
	_register_requested_device_extension(VK_KHR_STORAGE_BUFFER_STORAGE_CLASS_EXTENSION_NAME, false);
	_register_requested_device_extension(VK_KHR_16BIT_STORAGE_EXTENSION_NAME, false);
	_register_requested_device_extension(VK_KHR_IMAGE_FORMAT_LIST_EXTENSION_NAME, false);
	_register_requested_device_extension(VK_KHR_MAINTENANCE_2_EXTENSION_NAME, false);
	_register_requested_device_extension(VK_EXT_PIPELINE_CREATION_CACHE_CONTROL_EXTENSION_NAME, false);
	_register_requested_device_extension(VK_EXT_SUBGROUP_SIZE_CONTROL_EXTENSION_NAME, false);
	_register_requested_device_extension(VK_EXT_ASTC_DECODE_MODE_EXTENSION_NAME, false);
	_register_requested_device_extension(VK_KHR_BUFFER_DEVICE_ADDRESS_EXTENSION_NAME, false);
	_register_requested_device_extension(VK_KHR_VULKAN_MEMORY_MODEL_EXTENSION_NAME, false);
	_register_requested_device_extension(VK_EXT_TEXTURE_COMPRESSION_ASTC_HDR_EXTENSION_NAME, false);
	_register_requested_device_extension(VK_KHR_DEPTH_STENCIL_RESOLVE_EXTENSION_NAME, false);
	_register_requested_device_extension(VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME, false);
	_register_requested_device_extension(VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME, false);
	_register_requested_device_extension(VK_KHR_RAY_TRACING_PIPELINE_EXTENSION_NAME, false);
	_register_requested_device_extension(VK_KHR_SHADER_CLOCK_EXTENSION_NAME, false);
	// Derivatives in compute (2 x 2 quads): the sky's compute variant (async-sky.md). Either spelling.
	_register_requested_device_extension(VK_KHR_COMPUTE_SHADER_DERIVATIVES_EXTENSION_NAME, false);
	_register_requested_device_extension(VK_NV_COMPUTE_SHADER_DERIVATIVES_EXTENSION_NAME, false);
	_register_requested_device_extension(VK_KHR_PIPELINE_LIBRARY_EXTENSION_NAME, false); // Required by VK_KHR_ray_tracing_pipeline when using pipeline libraries.
	_register_requested_device_extension(VK_KHR_RAY_QUERY_EXTENSION_NAME, false);
	_register_requested_device_extension(VK_EXT_RAY_TRACING_INVOCATION_REORDER_EXTENSION_NAME, false);
	// Properties only: the device's multiprocessors and the subgroups each keeps resident (LIMIT_CONCURRENT_INVOCATIONS),
	// which size the path tracer's dispatches (render_forward_clustered_pt.cpp). No feature of either is turned on.
	_register_requested_device_extension(VK_NV_SHADER_SM_BUILTINS_EXTENSION_NAME, false);
	_register_requested_device_extension(VK_AMD_SHADER_CORE_PROPERTIES_EXTENSION_NAME, false);
	// NVIDIA's own spelling of shader execution reordering (2022): the path NVIDIA's titles and samples ship on (Indiana
	// Jones, RTXPT). The path tracer prefers it where both are exposed (RenderingDeviceDriverVulkan::_ser_prefer_nv()).
	_register_requested_device_extension(VK_NV_RAY_TRACING_INVOCATION_REORDER_EXTENSION_NAME, false);
	pipeline_stats_enabled = OS::get_singleton()->has_environment("BERLENGA_PIPELINE_STATS");
	rt_library_log_enabled = OS::get_singleton()->has_environment("BERLENGA_RT_LIBRARY_LOG");
	if (pipeline_stats_enabled) {
		_register_requested_device_extension(VK_KHR_PIPELINE_EXECUTABLE_PROPERTIES_EXTENSION_NAME, false);
	}
	if (Engine::get_singleton()->is_raytracing_validation_enabled()) {
		_register_requested_device_extension(VK_NV_RAY_TRACING_VALIDATION_EXTENSION_NAME, false);
	}
	// Off, nothing asks for it: no BLAS carries a micromap and no pipeline opts into them.
	if (GLOBAL_GET("rendering/pathtracing/opacity_micromaps")) {
		_register_requested_device_extension(VK_EXT_OPACITY_MICROMAP_EXTENSION_NAME, false);
	}
	// Mesh shading: the raster's cluster path (docs/ideas/raster-mesh-shader-clusters.md).
	_register_requested_device_extension(VK_EXT_MESH_SHADER_EXTENSION_NAME, false);
	// RTX Mega Geometry's cluster acceleration structures: animated geometry rebuilt from clusters every frame.
	// Always where the device has it: rendering/pathtracing/cluster_acceleration_structures switches its use at run time.
	_register_requested_device_extension(VK_NV_CLUSTER_ACCELERATION_STRUCTURE_EXTENSION_NAME, false);
	// Partitioned TLASes change every acceleration structure descriptor's type, so the choice is made at startup.
	if (GLOBAL_GET("rendering/pathtracing/partitioned_tlas")) {
		_register_requested_device_extension(VK_NV_PARTITIONED_ACCELERATION_STRUCTURE_EXTENSION_NAME, false);
	}
	// Strand hair as linear swept spheres (hardware hair primitives). Their pipeline flag is a 64-bit
	// VkPipelineCreateFlags2 bit, set through VK_KHR_maintenance5; both are dropped below unless the device
	// has the swept spheres, so other devices enable exactly what they did before.
	if (GLOBAL_GET("rendering/pathtracing/linear_swept_spheres")) {
		_register_requested_device_extension(VK_NV_RAY_TRACING_LINEAR_SWEPT_SPHERES_EXTENSION_NAME, false);
		_register_requested_device_extension(VK_KHR_MAINTENANCE_5_EXTENSION_NAME, false);
		_register_requested_device_extension(VK_KHR_DYNAMIC_RENDERING_EXTENSION_NAME, false); // Required by VK_KHR_maintenance5 below Vulkan 1.3.
	}
	_register_requested_device_extension(VK_KHR_SYNCHRONIZATION_2_EXTENSION_NAME, false);

	// We don't actually use this extension, but some runtime components on some platforms
	// can and will fill the validation layers with useless info otherwise if not enabled.
	_register_requested_device_extension(VK_KHR_EXTERNAL_MEMORY_FD_EXTENSION_NAME, false);

	if (Engine::get_singleton()->is_generate_spirv_debug_info_enabled()) {
		_register_requested_device_extension(VK_KHR_SHADER_NON_SEMANTIC_INFO_EXTENSION_NAME, true);
		_register_requested_device_extension(VK_KHR_SHADER_RELAXED_EXTENDED_INSTRUCTION_EXTENSION_NAME, false);
	}

	// Aftermath requires these two NV extensions when active.
	if (Aftermath::get_singleton()->is_active()) {
		_register_requested_device_extension(VK_NV_DEVICE_DIAGNOSTICS_CONFIG_EXTENSION_NAME, false);
		_register_requested_device_extension(VK_NV_DEVICE_DIAGNOSTIC_CHECKPOINTS_EXTENSION_NAME, false);
	}

#if defined(VK_TRACK_DEVICE_MEMORY)
	if (Engine::get_singleton()->is_extra_gpu_memory_tracking_enabled()) {
		_register_requested_device_extension(VK_EXT_DEVICE_MEMORY_REPORT_EXTENSION_NAME, false);
	}
#endif
	_register_requested_device_extension(VK_EXT_DEVICE_FAULT_EXTENSION_NAME, false);
	// The driver's per-heap budget and the whole process's usage (VMA reads them).
	_register_requested_device_extension(VK_EXT_MEMORY_BUDGET_EXTENSION_NAME, false);
	if (GLOBAL_GET("rendering/rendering_device/vulkan/memory_priorities")) {
		// Which memory the system moves out of video memory first when it runs short (MEMORY_POOL_KEEP_RESIDENT).
		_register_requested_device_extension(VK_EXT_MEMORY_PRIORITY_EXTENSION_NAME, false);
		_register_requested_device_extension(VK_EXT_PAGEABLE_DEVICE_LOCAL_MEMORY_EXTENSION_NAME, false);
	}

	{
		// Debug marker extensions.
		// Should be last element in the array.
#ifdef DEV_ENABLED
		bool want_debug_markers = true;
#else
		bool want_debug_markers = OS::get_singleton()->is_stdout_verbose();
#endif
		if (want_debug_markers) {
			_register_requested_device_extension(VK_EXT_DEBUG_MARKER_EXTENSION_NAME, false);
		}
	}

	_register_requested_device_extension(VK_KHR_DRIVER_PROPERTIES_EXTENSION_NAME, false);

	uint32_t device_extension_count = 0;
	VkResult err = vkEnumerateDeviceExtensionProperties(physical_device, nullptr, &device_extension_count, nullptr);
	ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, ERR_CANT_CREATE, vformat("Couldn't get Vulkan device extension count (VkResult error %d).", err));
	ERR_FAIL_COND_V_MSG(device_extension_count == 0, ERR_CANT_CREATE, "Couldn't find any Vulkan device extensions. Do you have a compatible Vulkan installable client driver (ICD) installed?");

	TightLocalVector<VkExtensionProperties> device_extensions;
	device_extensions.resize(device_extension_count);
	err = vkEnumerateDeviceExtensionProperties(physical_device, nullptr, &device_extension_count, device_extensions.ptr());
	ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, ERR_CANT_CREATE, vformat("Couldn't get Vulkan device extension properties (VkResult error %d).", err));

#if defined(SWAPPY_FRAME_PACING_ENABLED)
	if (swappy_frame_pacer_enable) {
		char **swappy_required_extensions;
		uint32_t swappy_required_extensions_count = 0;
		// Determine number of extensions required by Swappy frame pacer.
		SwappyVk_determineDeviceExtensions(physical_device, device_extension_count, device_extensions.ptr(), &swappy_required_extensions_count, nullptr);

		if (swappy_required_extensions_count < device_extension_count) {
			// Determine the actual extensions.
			swappy_required_extensions = (char **)malloc(swappy_required_extensions_count * sizeof(char *));
			char *pRequiredExtensionsData = (char *)malloc(swappy_required_extensions_count * (VK_MAX_EXTENSION_NAME_SIZE + 1));
			for (uint32_t i = 0; i < swappy_required_extensions_count; i++) {
				swappy_required_extensions[i] = &pRequiredExtensionsData[i * (VK_MAX_EXTENSION_NAME_SIZE + 1)];
			}
			SwappyVk_determineDeviceExtensions(physical_device, device_extension_count,
					device_extensions.ptr(), &swappy_required_extensions_count, swappy_required_extensions);

			// Enable extensions requested by Swappy.
			for (uint32_t i = 0; i < swappy_required_extensions_count; i++) {
				CharString extension_name(swappy_required_extensions[i]);
				if (requested_device_extensions.has(extension_name)) {
					enabled_device_extension_names.insert(extension_name);
				}
			}

			free(pRequiredExtensionsData);
			free(swappy_required_extensions);
		}
	}
#endif

#ifdef DEV_ENABLED
	for (uint32_t i = 0; i < device_extension_count; i++) {
		print_verbose(String("Vulkan: Found device extension ") + String::utf8(device_extensions[i].extensionName));
	}
#endif

	// Enable all extensions that are supported and requested.
	for (uint32_t i = 0; i < device_extension_count; i++) {
		CharString extension_name(device_extensions[i].extensionName);
		if (requested_device_extensions.has(extension_name)) {
			enabled_device_extension_names.insert(extension_name);
		}
	}

	// The device is created for Vulkan 1.2, so VK_KHR_maintenance5 also needs VK_KHR_dynamic_rendering enabled.
	if (!enabled_device_extension_names.has(VK_NV_RAY_TRACING_LINEAR_SWEPT_SPHERES_EXTENSION_NAME) || !enabled_device_extension_names.has(VK_KHR_MAINTENANCE_5_EXTENSION_NAME) ||
			!enabled_device_extension_names.has(VK_KHR_DYNAMIC_RENDERING_EXTENSION_NAME)) {
		for (const char *name : { VK_NV_RAY_TRACING_LINEAR_SWEPT_SPHERES_EXTENSION_NAME, VK_KHR_MAINTENANCE_5_EXTENSION_NAME, VK_KHR_DYNAMIC_RENDERING_EXTENSION_NAME }) {
			if (requested_device_extensions.has(name)) {
				enabled_device_extension_names.erase(name);
			}
		}
	}

	// Now check our requested extensions.
	for (KeyValue<CharString, bool> &requested_extension : requested_device_extensions) {
		if (!enabled_device_extension_names.has(requested_extension.key)) {
			if (requested_extension.value) {
				ERR_FAIL_V_MSG(ERR_BUG, String("Required Vulkan device extension ") + String::utf8(requested_extension.key) + String(" not found."));
			} else {
				print_verbose(String("Optional Vulkan device extension ") + String::utf8(requested_extension.key) + String(" not found"));
			}
		}
	}

	return OK;
}

void RenderingDeviceDriverVulkan::_check_driver_workarounds(const VkPhysicalDeviceProperties &p_device_properties, const VkPhysicalDeviceDriverPropertiesKHR *p_driver_properties) {
	// Workaround a driver bug on Adreno 5XX GPUs that causes a crash when
	// there are empty descriptor set layouts placed between non-empty ones.
	adreno_5xx_empty_descriptor_set_layout_workaround =
			p_device_properties.vendorID == RenderingContextDriver::Vendor::VENDOR_QUALCOMM &&
			p_device_properties.deviceID >= 0x5000000 &&
			p_device_properties.deviceID < 0x6000000;

	// Workaround for the Adreno 6XX family of devices.
	//
	// There's a known issue with the Vulkan driver in this family of devices where it'll crash if a dynamic state for drawing is
	// used in a command buffer before a dispatch call is issued. As both dynamic scissor and viewport are basic requirements for
	// the engine to not bake this state into the PSO, the only known way to fix this issue is to reset the command buffer entirely.
	//
	// As the render graph has no built in limitations of whether it'll issue compute work before anything needs to draw on the
	// frame, and there's no guarantee that compute work will never be dependent on rasterization in the future, this workaround
	// will end recording on the current command buffer any time a compute list is encountered after a draw list was executed.
	// A new command buffer will be created afterwards and the appropriate synchronization primitives will be inserted.
	//
	// Executing this workaround has the added cost of synchronization between all the command buffers that are created as well as
	// all the individual submissions. This performance hit is accepted for the sake of being able to support these devices without
	// limiting the design of the renderer.
	//
	// This bug was fixed in driver version 512.503.0, so we only enabled it on devices older than this.
	//
	driver_workarounds.avoid_compute_after_draw =
			p_device_properties.vendorID == RenderingContextDriver::Vendor::VENDOR_QUALCOMM &&
			p_device_properties.deviceID >= 0x6000000 && // Adreno 6xx
			p_device_properties.driverVersion < VK_MAKE_VERSION(512, 503, 0) &&
			strstr(p_device_properties.deviceName, "Turnip") == nullptr;

	// Don't print pipeline compilation errors on Adreno 660, as they are expected to happen on this device with ubershaders.
	// Unhandled error cases will still pop up elsewhere in RD. (eg. when attempting to bind an invalid pipeline.)
	driver_workarounds.dont_print_on_render_pipeline_creation_failure =
			p_device_properties.vendorID == RenderingContextDriver::Vendor::VENDOR_QUALCOMM &&
			p_device_properties.deviceID == 0x6060001 && // Adreno 660
			strstr(p_device_properties.deviceName, "Turnip") == nullptr;

	// Workaround a driver bug on Adreno 730 GPUs that keeps leaking memory on each call to vkResetDescriptorPool.
	// Which eventually run out of memory. In such case we should not be using linear allocated pools
	// Bug introduced in driver 512.597.0 and fixed in 512.671.0.
	// Confirmed by Qualcomm.
	if (linear_descriptor_pools_enabled) {
		const uint32_t reset_descriptor_pool_broken_driver_begin = VK_MAKE_VERSION(512u, 597u, 0u);
		const uint32_t reset_descriptor_pool_fixed_driver_begin = VK_MAKE_VERSION(512u, 671u, 0u);

		linear_descriptor_pools_enabled =
				p_device_properties.vendorID == RenderingContextDriver::Vendor::VENDOR_QUALCOMM &&
				(p_device_properties.driverVersion < reset_descriptor_pool_broken_driver_begin || p_device_properties.driverVersion > reset_descriptor_pool_fixed_driver_begin);
	}

	// MoltenVK is the only Vulkan driver on macOS and iOS, so without driver properties the platform names it.
#if defined(MACOS_ENABLED) || defined(APPLE_EMBEDDED_ENABLED)
	bool moltenvk = true;
#else
	bool moltenvk = false;
#endif
	if (p_driver_properties != nullptr) {
		moltenvk = p_driver_properties->driverID == VK_DRIVER_ID_MOLTENVK;
	}
	// A macOS virtual machine's graphics card gives Apple as its vendor whatever GPU the host has. The older forms are right on
	// every GPU, so it gets them too.
	const bool paravirtual = String::utf8(p_device_properties.deviceName).contains("Paravirtual");
	moltenvk_msl32_fences_unsupported = moltenvk && (p_device_properties.vendorID != RenderingContextDriver::Vendor::VENDOR_APPLE || paravirtual) && !OS::get_singleton()->has_environment("BERLENGA_MVK_KEEP_MSL32_FENCES");
	if (moltenvk_msl32_fences_unsupported) {
		print_verbose("Vulkan: MoltenVK on a GPU that may not be Apple silicon; memory barriers and coherent variables lowered to pre-MSL 3.2 forms.");
	}

	if (p_driver_properties != nullptr) {
		lavapipe_stale_indirect_count = p_driver_properties->driverID == VK_DRIVER_ID_MESA_LLVMPIPE;
		lavapipe_fp16_miscompile = p_driver_properties->driverID == VK_DRIVER_ID_MESA_LLVMPIPE && !OS::get_singleton()->has_environment("BERLENGA_LAVAPIPE_FP16");

		// Lavapipe up to Mesa 26.2 copies only the first N leaves into a finished structure, N being its active primitives
		// (lvp_encode_as(), lvp_acceleration_structure.c). Leaves keep their primitive's place, so every active one past
		// place N is traced from whatever the memory held. Mesa's main branch for 27.0 copies them all.
		// BERLENGA_LAVAPIPE_INACTIVE=1 leaves inactive primitives in, to recheck a Mesa.
		driver_workarounds.avoid_inactive_primitives =
				p_driver_properties->driverID == VK_DRIVER_ID_MESA_LLVMPIPE &&
				p_device_properties.driverVersion < VK_MAKE_VERSION(27, 0, 0) &&
				!OS::get_singleton()->has_environment("BERLENGA_LAVAPIPE_INACTIVE");

		// Workaround for Adreno drivers where ubershaders with a lot of constant literals crash the compiler.
		driver_workarounds.disable_ubershaders =
				p_device_properties.vendorID == RenderingContextDriver::Vendor::VENDOR_QUALCOMM &&
				strstr(p_driver_properties->driverInfo, "Compiler Version: EV031.32.02.") != nullptr;
	}
}

void RenderingDeviceDriverVulkan::_get_device_properties() {
	const RenderingContextDriverVulkan::Functions &functions = context_driver->functions_get();

	if (functions.GetPhysicalDeviceProperties2 != nullptr && enabled_device_extension_names.has(VK_KHR_DRIVER_PROPERTIES_EXTENSION_NAME)) {
		VkPhysicalDeviceProperties2KHR device_props = {};
		device_props.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2_KHR;

		VkPhysicalDeviceDriverPropertiesKHR driver_props = {};
		driver_props.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES_KHR;
		device_props.pNext = &driver_props;

		functions.GetPhysicalDeviceProperties2(physical_device, &device_props);
		physical_device_properties = device_props.properties;

		_check_driver_workarounds(physical_device_properties, &driver_props);

	} else {
		vkGetPhysicalDeviceProperties(physical_device, &physical_device_properties);

		_check_driver_workarounds(physical_device_properties, nullptr);
	}
}

Error RenderingDeviceDriverVulkan::_check_device_features() {
	vkGetPhysicalDeviceFeatures(physical_device, &physical_device_features);

	// Check for required features.
	if (!physical_device_features.imageCubeArray || !physical_device_features.independentBlend) {
		String error_string = vformat("Your GPU (%s) does not support the following features which are required to use Vulkan-based renderers in Berlenga:\n\n", context_device.name);
		if (!physical_device_features.imageCubeArray) {
			error_string += "- No support for image cube arrays.\n";
		}
		if (!physical_device_features.independentBlend) {
			error_string += "- No support for independentBlend.\n";
		}
		error_string += "\nThis is usually a hardware limitation, so updating graphics drivers won't help in most cases.";

#if defined(ANDROID_ENABLED) || defined(IOS_ENABLED)
		// Android/iOS platform ports currently don't exit themselves when this method returns `ERR_CANT_CREATE`.
		OS::get_singleton()->alert(error_string + "\nClick OK to exit (black screen will be visible).");
#else
		OS::get_singleton()->alert(error_string + "\nClick OK to exit.");
#endif

		return ERR_CANT_CREATE;
	}

	// Opt-in to the features we actually need/use. These can be changed in the future.
	// We do this for multiple reasons:
	//
	//	1. Certain features (like sparse* stuff) cause unnecessary internal driver allocations.
	//	2. Others like shaderStorageImageMultisample are a huge red flag
	//	   (MSAA + Storage is rarely needed).
	//	3. Most features when turned off aren't actually off (we just promise the driver not to use them)
	//	   and it is validation what will complain. This allows us to target a minimum baseline.
	//
	// TODO: Allow the user to override these settings (i.e. turn off more stuff) using profiles
	// so they can target a broad range of HW. For example Mali HW does not have
	// shaderClipDistance/shaderCullDistance; thus validation would complain if such feature is used;
	// allowing them to fix the problem without even owning Mali HW to test on.
	//
	// The excluded features are:
	// - robustBufferAccess (can hamper performance on some hardware)
	// - occlusionQueryPrecise
	// - pipelineStatisticsQuery
	// - shaderStorageImageMultisample (unsupported by Intel Arc, prevents from using MSAA storage accidentally)
	// - shaderResourceResidency
	// - sparseBinding (we don't use sparse features and enabling them cause extra internal allocations inside the Vulkan driver we don't need)
	// - sparseResidencyBuffer
	// - sparseResidencyImage2D
	// - sparseResidencyImage3D
	// - sparseResidency2Samples
	// - sparseResidency4Samples
	// - sparseResidency8Samples
	// - sparseResidency16Samples
	// - sparseResidencyAliased
	// - inheritedQueries

#define VK_DEVICEFEATURE_ENABLE_IF(x) \
	if (physical_device_features.x) { \
		requested_device_features.x = physical_device_features.x; \
	} else \
		((void)0)

	requested_device_features = {};
	VK_DEVICEFEATURE_ENABLE_IF(fullDrawIndexUint32);
	VK_DEVICEFEATURE_ENABLE_IF(imageCubeArray);
	VK_DEVICEFEATURE_ENABLE_IF(independentBlend);
	VK_DEVICEFEATURE_ENABLE_IF(geometryShader);
	VK_DEVICEFEATURE_ENABLE_IF(tessellationShader);
	VK_DEVICEFEATURE_ENABLE_IF(sampleRateShading);
	VK_DEVICEFEATURE_ENABLE_IF(dualSrcBlend);
	VK_DEVICEFEATURE_ENABLE_IF(logicOp);
	VK_DEVICEFEATURE_ENABLE_IF(multiDrawIndirect);
	VK_DEVICEFEATURE_ENABLE_IF(drawIndirectFirstInstance);
	VK_DEVICEFEATURE_ENABLE_IF(depthClamp);
	VK_DEVICEFEATURE_ENABLE_IF(depthBiasClamp);
	VK_DEVICEFEATURE_ENABLE_IF(fillModeNonSolid);
	VK_DEVICEFEATURE_ENABLE_IF(depthBounds);
	VK_DEVICEFEATURE_ENABLE_IF(wideLines);
	VK_DEVICEFEATURE_ENABLE_IF(largePoints);
	VK_DEVICEFEATURE_ENABLE_IF(alphaToOne);
	VK_DEVICEFEATURE_ENABLE_IF(multiViewport);
	VK_DEVICEFEATURE_ENABLE_IF(samplerAnisotropy);
	VK_DEVICEFEATURE_ENABLE_IF(textureCompressionETC2);
	VK_DEVICEFEATURE_ENABLE_IF(textureCompressionASTC_LDR);
	VK_DEVICEFEATURE_ENABLE_IF(textureCompressionBC);
	VK_DEVICEFEATURE_ENABLE_IF(vertexPipelineStoresAndAtomics);
	VK_DEVICEFEATURE_ENABLE_IF(fragmentStoresAndAtomics);
	VK_DEVICEFEATURE_ENABLE_IF(shaderTessellationAndGeometryPointSize);
	VK_DEVICEFEATURE_ENABLE_IF(shaderImageGatherExtended);
	VK_DEVICEFEATURE_ENABLE_IF(shaderStorageImageExtendedFormats);
	VK_DEVICEFEATURE_ENABLE_IF(shaderStorageImageReadWithoutFormat);
	VK_DEVICEFEATURE_ENABLE_IF(shaderStorageImageWriteWithoutFormat);
	VK_DEVICEFEATURE_ENABLE_IF(shaderUniformBufferArrayDynamicIndexing);
	VK_DEVICEFEATURE_ENABLE_IF(shaderSampledImageArrayDynamicIndexing);
	// Pipeline statistics queries only for RD_PIPELINE_STATS (a profiling run), so normal runs create the same device.
	if (!OS::get_singleton()->get_environment("RD_PIPELINE_STATS").is_empty() && OS::get_singleton()->get_environment("RD_PIPELINE_STATS") != "0") {
		VK_DEVICEFEATURE_ENABLE_IF(pipelineStatisticsQuery);
	}
	VK_DEVICEFEATURE_ENABLE_IF(shaderStorageBufferArrayDynamicIndexing);
	VK_DEVICEFEATURE_ENABLE_IF(shaderStorageImageArrayDynamicIndexing);
	VK_DEVICEFEATURE_ENABLE_IF(shaderClipDistance);
	VK_DEVICEFEATURE_ENABLE_IF(shaderCullDistance);
	VK_DEVICEFEATURE_ENABLE_IF(shaderFloat64);
	VK_DEVICEFEATURE_ENABLE_IF(shaderInt64);
	VK_DEVICEFEATURE_ENABLE_IF(shaderInt16);
	VK_DEVICEFEATURE_ENABLE_IF(shaderResourceMinLod);
	VK_DEVICEFEATURE_ENABLE_IF(variableMultisampleRate);

	return OK;
}

// 64 bits: two parts of the pipeline cache may never share a key, and a project has thousands of shaders.
static uint64_t _pipeline_cache_key_add(uint64_t p_key, const void *p_data, uint32_t p_size) {
	const uint32_t low = hash_murmur3_buffer(p_data, p_size, uint32_t(p_key) ^ HASH_MURMUR3_SEED);
	const uint32_t high = hash_murmur3_buffer(p_data, p_size, uint32_t(p_key >> 32) ^ 0x9e3779b9);
	return uint64_t(high) << 32 | low;
}

static uint32_t _align_up(uint32_t size, uint32_t alignment) {
	return (size + (alignment - 1)) & ~(alignment - 1);
}

Error RenderingDeviceDriverVulkan::_check_device_capabilities() {
	// Fill device family and version.
	device_capabilities.device_family = DEVICE_VULKAN;
	device_capabilities.version_major = VK_API_VERSION_MAJOR(physical_device_properties.apiVersion);
	device_capabilities.version_minor = VK_API_VERSION_MINOR(physical_device_properties.apiVersion);

	// Cache extension availability we query often.
	framebuffer_depth_resolve = enabled_device_extension_names.has(VK_KHR_DEPTH_STENCIL_RESOLVE_EXTENSION_NAME);

	bool use_fdm_offsets = false;
	if (VulkanHooks::get_singleton() != nullptr) {
		use_fdm_offsets = VulkanHooks::get_singleton()->use_fragment_density_offsets();
	}

	// References:
	// https://www.khronos.org/registry/vulkan/specs/1.2-extensions/man/html/VK_KHR_multiview.html
	// https://www.khronos.org/blog/vulkan-subgroup-tutorial
	const RenderingContextDriverVulkan::Functions &functions = context_driver->functions_get();
	if (functions.GetPhysicalDeviceFeatures2 != nullptr) {
		// We must check that the corresponding extension is present before assuming a feature as enabled.
		// See also: https://github.com/godotengine/godot/issues/65409

		void *next_features = nullptr;
		VkPhysicalDeviceVulkan12Features device_features_vk_1_2 = {};
		VkPhysicalDeviceShaderFloat16Int8FeaturesKHR shader_features = {};
		VkPhysicalDeviceShaderClockFeaturesKHR shader_clock_features = {};
		VkPhysicalDeviceComputeShaderDerivativesFeaturesKHR compute_derivatives_features = {};
		VkPhysicalDeviceBufferDeviceAddressFeaturesKHR buffer_device_address_features = {};
		VkPhysicalDeviceVulkanMemoryModelFeaturesKHR vulkan_memory_model_features = {};
		VkPhysicalDeviceFragmentShadingRateFeaturesKHR fsr_features = {};
		VkPhysicalDeviceFragmentDensityMapFeaturesEXT fdm_features = {};
		VkPhysicalDeviceFragmentDensityMapOffsetFeaturesQCOM fdmo_features_qcom = {};
		VkPhysicalDevice16BitStorageFeaturesKHR storage_feature = {};
		VkPhysicalDeviceMultiviewFeatures multiview_features = {};
		VkPhysicalDevicePipelineCreationCacheControlFeatures pipeline_cache_control_features = {};
		VkPhysicalDeviceVulkanMemoryModelFeatures memory_model_features = {};
		VkPhysicalDeviceAccelerationStructureFeaturesKHR acceleration_structure_features = {};
		VkPhysicalDeviceRayTracingInvocationReorderFeaturesEXT raytracing_invocation_reorder_features = {};
		VkPhysicalDeviceRayTracingInvocationReorderFeaturesNV raytracing_invocation_reorder_nv_features = {};
		VkPhysicalDeviceRayTracingPipelineFeaturesKHR raytracing_pipeline_features = {};
		VkPhysicalDeviceRayQueryFeaturesKHR ray_query_features = {};
		VkPhysicalDeviceSynchronization2FeaturesKHR sync_2_features = {};
		VkPhysicalDeviceRayTracingValidationFeaturesNV raytracing_validation_features = {};
		VkPhysicalDeviceFaultFeaturesEXT device_fault_features = {};
		VkPhysicalDeviceMemoryPriorityFeaturesEXT memory_priority_features = {};
		VkPhysicalDevicePageableDeviceLocalMemoryFeaturesEXT pageable_memory_features = {};
		VkPhysicalDeviceOpacityMicromapFeaturesEXT opacity_micromap_features = {};
		VkPhysicalDeviceRayTracingLinearSweptSpheresFeaturesNV lss_features = {};
		VkPhysicalDeviceMaintenance5FeaturesKHR maintenance5_features = {};
		VkPhysicalDeviceClusterAccelerationStructureFeaturesNV cluster_features = {};
		VkPhysicalDeviceMeshShaderFeaturesEXT mesh_shader_features = {};
		VkPhysicalDevicePartitionedAccelerationStructureFeaturesNV ptlas_features = {};

		const bool use_1_2_features = physical_device_properties.apiVersion >= VK_API_VERSION_1_2;
		if (use_1_2_features) {
			device_features_vk_1_2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
			device_features_vk_1_2.pNext = next_features;
			next_features = &device_features_vk_1_2;
		} else {
			if (enabled_device_extension_names.has(VK_KHR_SHADER_FLOAT16_INT8_EXTENSION_NAME)) {
				shader_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_FLOAT16_INT8_FEATURES_KHR;
				shader_features.pNext = next_features;
				next_features = &shader_features;
			}
			if (enabled_device_extension_names.has(VK_KHR_BUFFER_DEVICE_ADDRESS_EXTENSION_NAME)) {
				buffer_device_address_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_BUFFER_DEVICE_ADDRESS_FEATURES_KHR;
				buffer_device_address_features.pNext = next_features;
				next_features = &buffer_device_address_features;
			}
			if (enabled_device_extension_names.has(VK_KHR_VULKAN_MEMORY_MODEL_EXTENSION_NAME)) {
				vulkan_memory_model_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_MEMORY_MODEL_FEATURES_KHR;
				vulkan_memory_model_features.pNext = next_features;
				next_features = &vulkan_memory_model_features;
			}
		}

		if (enabled_device_extension_names.has(VK_KHR_FRAGMENT_SHADING_RATE_EXTENSION_NAME)) {
			fsr_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_SHADING_RATE_FEATURES_KHR;
			fsr_features.pNext = next_features;
			next_features = &fsr_features;
		}

		if (enabled_device_extension_names.has(VK_EXT_FRAGMENT_DENSITY_MAP_EXTENSION_NAME)) {
			fdm_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_DENSITY_MAP_FEATURES_EXT;
			fdm_features.pNext = next_features;
			next_features = &fdm_features;
		}

		if (use_fdm_offsets && enabled_device_extension_names.has(VK_QCOM_FRAGMENT_DENSITY_MAP_OFFSET_EXTENSION_NAME)) {
			fdmo_features_qcom.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_DENSITY_MAP_OFFSET_FEATURES_QCOM;
			fdmo_features_qcom.pNext = next_features;
			next_features = &fdmo_features_qcom;
		}

		if (enabled_device_extension_names.has(VK_KHR_16BIT_STORAGE_EXTENSION_NAME)) {
			storage_feature.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_16BIT_STORAGE_FEATURES_KHR;
			storage_feature.pNext = next_features;
			next_features = &storage_feature;
		}

		if (enabled_device_extension_names.has(VK_KHR_MULTIVIEW_EXTENSION_NAME)) {
			multiview_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MULTIVIEW_FEATURES;
			multiview_features.pNext = next_features;
			next_features = &multiview_features;
		}

		if (enabled_device_extension_names.has(VK_EXT_PIPELINE_CREATION_CACHE_CONTROL_EXTENSION_NAME)) {
			pipeline_cache_control_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PIPELINE_CREATION_CACHE_CONTROL_FEATURES;
			pipeline_cache_control_features.pNext = next_features;
			next_features = &pipeline_cache_control_features;
		}

		if (enabled_device_extension_names.has(VK_KHR_BUFFER_DEVICE_ADDRESS_EXTENSION_NAME)) {
			memory_model_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_MEMORY_MODEL_FEATURES;
			memory_model_features.pNext = next_features;
			next_features = &memory_model_features;
		}

		if (enabled_device_extension_names.has(VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME)) {
			acceleration_structure_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR;
			acceleration_structure_features.pNext = next_features;
			next_features = &acceleration_structure_features;
		}

		if (enabled_device_extension_names.has(VK_KHR_RAY_TRACING_PIPELINE_EXTENSION_NAME)) {
			raytracing_pipeline_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_TRACING_PIPELINE_FEATURES_KHR;
			raytracing_pipeline_features.pNext = next_features;
			next_features = &raytracing_pipeline_features;
		}

		if (enabled_device_extension_names.has(VK_KHR_SHADER_CLOCK_EXTENSION_NAME)) {
			shader_clock_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_CLOCK_FEATURES_KHR;
			shader_clock_features.pNext = next_features;
			next_features = &shader_clock_features;
		}

		if (enabled_device_extension_names.has(VK_KHR_COMPUTE_SHADER_DERIVATIVES_EXTENSION_NAME) || enabled_device_extension_names.has(VK_NV_COMPUTE_SHADER_DERIVATIVES_EXTENSION_NAME)) {
			// The NV and KHR feature structures have the same members.
			compute_derivatives_features.sType = enabled_device_extension_names.has(VK_KHR_COMPUTE_SHADER_DERIVATIVES_EXTENSION_NAME) ? VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_COMPUTE_SHADER_DERIVATIVES_FEATURES_KHR : VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_COMPUTE_SHADER_DERIVATIVES_FEATURES_NV;
			compute_derivatives_features.pNext = next_features;
			next_features = &compute_derivatives_features;
		}

		if (enabled_device_extension_names.has(VK_KHR_RAY_QUERY_EXTENSION_NAME)) {
			ray_query_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR;
			ray_query_features.pNext = next_features;
			next_features = &ray_query_features;
		}

		if (enabled_device_extension_names.has(VK_EXT_RAY_TRACING_INVOCATION_REORDER_EXTENSION_NAME)) {
			raytracing_invocation_reorder_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_TRACING_INVOCATION_REORDER_FEATURES_EXT;
			raytracing_invocation_reorder_features.pNext = next_features;
			next_features = &raytracing_invocation_reorder_features;
		}

		if (enabled_device_extension_names.has(VK_NV_RAY_TRACING_INVOCATION_REORDER_EXTENSION_NAME)) {
			raytracing_invocation_reorder_nv_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_TRACING_INVOCATION_REORDER_FEATURES_NV;
			raytracing_invocation_reorder_nv_features.pNext = next_features;
			next_features = &raytracing_invocation_reorder_nv_features;
		}

		if (enabled_device_extension_names.has(VK_NV_RAY_TRACING_VALIDATION_EXTENSION_NAME)) {
			raytracing_validation_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_TRACING_VALIDATION_FEATURES_NV;
			raytracing_validation_features.pNext = next_features;
			next_features = &raytracing_validation_features;
		}

		if (enabled_device_extension_names.has(VK_EXT_OPACITY_MICROMAP_EXTENSION_NAME)) {
			opacity_micromap_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_OPACITY_MICROMAP_FEATURES_EXT;
			opacity_micromap_features.pNext = next_features;
			next_features = &opacity_micromap_features;
		}

		if (enabled_device_extension_names.has(VK_EXT_MESH_SHADER_EXTENSION_NAME)) {
			mesh_shader_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MESH_SHADER_FEATURES_EXT;
			mesh_shader_features.pNext = next_features;
			next_features = &mesh_shader_features;
		}

		if (enabled_device_extension_names.has(VK_NV_CLUSTER_ACCELERATION_STRUCTURE_EXTENSION_NAME)) {
			cluster_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_CLUSTER_ACCELERATION_STRUCTURE_FEATURES_NV;
			cluster_features.pNext = next_features;
			next_features = &cluster_features;
		}

		if (enabled_device_extension_names.has(VK_NV_PARTITIONED_ACCELERATION_STRUCTURE_EXTENSION_NAME)) {
			ptlas_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PARTITIONED_ACCELERATION_STRUCTURE_FEATURES_NV;
			ptlas_features.pNext = next_features;
			next_features = &ptlas_features;
		}

		if (enabled_device_extension_names.has(VK_NV_RAY_TRACING_LINEAR_SWEPT_SPHERES_EXTENSION_NAME)) {
			lss_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_TRACING_LINEAR_SWEPT_SPHERES_FEATURES_NV;
			lss_features.pNext = next_features;
			next_features = &lss_features;
			maintenance5_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MAINTENANCE_5_FEATURES_KHR;
			maintenance5_features.pNext = next_features;
			next_features = &maintenance5_features;
		}

		if (enabled_device_extension_names.has(VK_KHR_SYNCHRONIZATION_2_EXTENSION_NAME)) {
			sync_2_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SYNCHRONIZATION_2_FEATURES;
			sync_2_features.pNext = next_features;
			next_features = &sync_2_features;
		}

		if (enabled_device_extension_names.has(VK_EXT_DEVICE_FAULT_EXTENSION_NAME)) {
			device_fault_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FAULT_FEATURES_EXT;
			device_fault_features.pNext = next_features;
			next_features = &device_fault_features;
		}

		if (enabled_device_extension_names.has(VK_EXT_MEMORY_PRIORITY_EXTENSION_NAME)) {
			memory_priority_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PRIORITY_FEATURES_EXT;
			memory_priority_features.pNext = next_features;
			next_features = &memory_priority_features;
		}

		if (enabled_device_extension_names.has(VK_EXT_PAGEABLE_DEVICE_LOCAL_MEMORY_EXTENSION_NAME)) {
			pageable_memory_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PAGEABLE_DEVICE_LOCAL_MEMORY_FEATURES_EXT;
			pageable_memory_features.pNext = next_features;
			next_features = &pageable_memory_features;
		}

		VkPhysicalDeviceFeatures2 device_features_2 = {};
		device_features_2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
		device_features_2.pNext = next_features;
		functions.GetPhysicalDeviceFeatures2(physical_device, &device_features_2);

		if (use_1_2_features) {
#ifdef MACOS_ENABLED
			ERR_FAIL_COND_V_MSG(!device_features_vk_1_2.shaderSampledImageArrayNonUniformIndexing, ERR_CANT_CREATE, "Your GPU doesn't support shaderSampledImageArrayNonUniformIndexing which is required to use the Vulkan-based renderers in Berlenga.");
#endif
			if (enabled_device_extension_names.has(VK_KHR_SHADER_FLOAT16_INT8_EXTENSION_NAME)) {
				shader_capabilities.shader_float16_is_supported = device_features_vk_1_2.shaderFloat16;
				shader_capabilities.shader_int8_is_supported = device_features_vk_1_2.shaderInt8;
			}
			if (enabled_device_extension_names.has(VK_KHR_BUFFER_DEVICE_ADDRESS_EXTENSION_NAME)) {
				buffer_device_address_support = device_features_vk_1_2.bufferDeviceAddress;
			}
			draw_indirect_count_support = device_features_vk_1_2.drawIndirectCount;
			buffer_int64_atomics_support = device_features_vk_1_2.shaderBufferInt64Atomics && physical_device_features.shaderInt64;
			if (enabled_device_extension_names.has(VK_KHR_VULKAN_MEMORY_MODEL_EXTENSION_NAME)) {
				vulkan_memory_model_support = device_features_vk_1_2.vulkanMemoryModel;
				vulkan_memory_model_device_scope_support = device_features_vk_1_2.vulkanMemoryModelDeviceScope;
			}
			// Descriptor indexing features (core in Vulkan 1.2).
			descriptor_indexing_capabilities.shader_sampled_image_array_non_uniform_indexing = device_features_vk_1_2.shaderSampledImageArrayNonUniformIndexing;
			descriptor_indexing_capabilities.descriptor_binding_partially_bound = device_features_vk_1_2.descriptorBindingPartiallyBound;
			descriptor_indexing_capabilities.descriptor_binding_variable_descriptor_count = device_features_vk_1_2.descriptorBindingVariableDescriptorCount;
			descriptor_indexing_capabilities.runtime_descriptor_array = device_features_vk_1_2.runtimeDescriptorArray;
		} else {
			if (enabled_device_extension_names.has(VK_KHR_SHADER_FLOAT16_INT8_EXTENSION_NAME)) {
				shader_capabilities.shader_float16_is_supported = shader_features.shaderFloat16;
				shader_capabilities.shader_int8_is_supported = shader_features.shaderInt8;
			}
			if (enabled_device_extension_names.has(VK_KHR_BUFFER_DEVICE_ADDRESS_EXTENSION_NAME)) {
				buffer_device_address_support = buffer_device_address_features.bufferDeviceAddress;
			}
			if (enabled_device_extension_names.has(VK_KHR_VULKAN_MEMORY_MODEL_EXTENSION_NAME)) {
				vulkan_memory_model_support = vulkan_memory_model_features.vulkanMemoryModel;
				vulkan_memory_model_device_scope_support = vulkan_memory_model_features.vulkanMemoryModelDeviceScope;
			}
		}

		if (enabled_device_extension_names.has(VK_KHR_FRAGMENT_SHADING_RATE_EXTENSION_NAME)) {
			fsr_capabilities.pipeline_supported = fsr_features.pipelineFragmentShadingRate;
			fsr_capabilities.primitive_supported = fsr_features.primitiveFragmentShadingRate;
			fsr_capabilities.attachment_supported = fsr_features.attachmentFragmentShadingRate;
		}

		if (enabled_device_extension_names.has(VK_EXT_FRAGMENT_DENSITY_MAP_EXTENSION_NAME)) {
			fdm_capabilities.attachment_supported = fdm_features.fragmentDensityMap;
			fdm_capabilities.dynamic_attachment_supported = fdm_features.fragmentDensityMapDynamic;
			fdm_capabilities.non_subsampled_images_supported = fdm_features.fragmentDensityMapNonSubsampledImages;
		}

		if (enabled_device_extension_names.has(VK_QCOM_FRAGMENT_DENSITY_MAP_OFFSET_EXTENSION_NAME)) {
			fdm_capabilities.offset_supported = fdmo_features_qcom.fragmentDensityMapOffset;
		}

		// Multiple VRS techniques can't co-exist during the existence of one device, so we must
		// choose one at creation time and only report one of them as available.
		_choose_vrs_capabilities();

		if (enabled_device_extension_names.has(VK_KHR_MULTIVIEW_EXTENSION_NAME)) {
			multiview_capabilities.is_supported = multiview_features.multiview;
			multiview_capabilities.geometry_shader_is_supported = multiview_features.multiviewGeometryShader;
			multiview_capabilities.tessellation_shader_is_supported = multiview_features.multiviewTessellationShader;
		}

		if (enabled_device_extension_names.has(VK_KHR_16BIT_STORAGE_EXTENSION_NAME)) {
			storage_buffer_capabilities.storage_buffer_16_bit_access_is_supported = storage_feature.storageBuffer16BitAccess;
			storage_buffer_capabilities.uniform_and_storage_buffer_16_bit_access_is_supported = storage_feature.uniformAndStorageBuffer16BitAccess;
			storage_buffer_capabilities.storage_push_constant_16_is_supported = storage_feature.storagePushConstant16;
			storage_buffer_capabilities.storage_input_output_16 = storage_feature.storageInputOutput16;
		}

		if (enabled_device_extension_names.has(VK_EXT_PIPELINE_CREATION_CACHE_CONTROL_EXTENSION_NAME)) {
			pipeline_cache_control_support = pipeline_cache_control_features.pipelineCreationCacheControl;
		}

		if (enabled_device_extension_names.has(VK_EXT_DEVICE_FAULT_EXTENSION_NAME)) {
			// vkGetDeviceFaultInfoEXT is only valid with the deviceFault feature enabled; drivers crash without it.
			device_fault_support = device_fault_features.deviceFault;
			// The vendor's binary crash dump is opt-in (GODOT_VULKAN_FAULT_DUMP=1): the spec says nothing
			// about what collecting it costs while the game runs.
			device_fault_vendor_binary_support = device_fault_support && device_fault_features.deviceFaultVendorBinary &&
					OS::get_singleton()->get_environment("GODOT_VULKAN_FAULT_DUMP") == "1";
		}
		if (enabled_device_extension_names.has(VK_EXT_MEMORY_PRIORITY_EXTENSION_NAME)) {
			memory_priority_support = memory_priority_features.memoryPriority;
		}
		if (memory_priority_support && enabled_device_extension_names.has(VK_EXT_PAGEABLE_DEVICE_LOCAL_MEMORY_EXTENSION_NAME)) {
			pageable_memory_support = pageable_memory_features.pageableDeviceLocalMemory;
		}
#if defined(VK_TRACK_DEVICE_MEMORY)
		if (enabled_device_extension_names.has(VK_EXT_DEVICE_MEMORY_REPORT_EXTENSION_NAME)) {
			device_memory_report_support = true;
		}
#endif

		if (enabled_device_extension_names.has(VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME)) {
			acceleration_structure_capabilities.acceleration_structure_support = acceleration_structure_features.accelerationStructure;
		}

		if (enabled_device_extension_names.has(VK_KHR_RAY_TRACING_PIPELINE_EXTENSION_NAME)) {
			raytracing_capabilities.raytracing_pipeline_support = raytracing_pipeline_features.rayTracingPipeline;
			raytracing_capabilities.validation = raytracing_validation_features.rayTracingValidation;
		}

		if (enabled_device_extension_names.has(VK_EXT_RAY_TRACING_INVOCATION_REORDER_EXTENSION_NAME)) {
			raytracing_capabilities.invocation_reorder_support = raytracing_invocation_reorder_features.rayTracingInvocationReorder;
		}

		if (enabled_device_extension_names.has(VK_NV_RAY_TRACING_INVOCATION_REORDER_EXTENSION_NAME)) {
			raytracing_capabilities.invocation_reorder_nv_support = raytracing_invocation_reorder_nv_features.rayTracingInvocationReorder;
		}

		if (enabled_device_extension_names.has(VK_KHR_RAY_QUERY_EXTENSION_NAME)) {
			ray_query_support = ray_query_features.rayQuery;
		}

		if (enabled_device_extension_names.has(VK_NV_RAY_TRACING_LINEAR_SWEPT_SPHERES_EXTENSION_NAME)) {
			raytracing_capabilities.linear_swept_spheres_support = raytracing_capabilities.raytracing_pipeline_support && ray_query_support &&
					lss_features.linearSweptSpheres && maintenance5_features.maintenance5;
		}

		if (enabled_device_extension_names.has(VK_EXT_OPACITY_MICROMAP_EXTENSION_NAME)) {
			opacity_micromap_capabilities.supported = acceleration_structure_features.accelerationStructure && opacity_micromap_features.micromap;
		}
		if (enabled_device_extension_names.has(VK_EXT_MESH_SHADER_EXTENSION_NAME)) {
			mesh_shader_capabilities.supported = mesh_shader_features.meshShader;
			mesh_shader_capabilities.task_supported = mesh_shader_features.meshShader && mesh_shader_features.taskShader;
			mesh_shader_capabilities.multiview_supported = mesh_shader_features.meshShader && mesh_shader_features.multiviewMeshShader && multiview_capabilities.is_supported;
		}
		if (enabled_device_extension_names.has(VK_NV_CLUSTER_ACCELERATION_STRUCTURE_EXTENSION_NAME)) {
			cluster_capabilities.supported = acceleration_structure_features.accelerationStructure && raytracing_capabilities.raytracing_pipeline_support &&
					cluster_features.clusterAccelerationStructure;
		}
		if (enabled_device_extension_names.has(VK_NV_PARTITIONED_ACCELERATION_STRUCTURE_EXTENSION_NAME)) {
			ptlas_capabilities.supported = acceleration_structure_features.accelerationStructure && raytracing_capabilities.raytracing_pipeline_support &&
					ptlas_features.partitionedAccelerationStructure;
		}
		if (GLOBAL_GET("rendering/pathtracing/opacity_micromaps") && !opacity_micromap_capabilities.supported) {
			// On by default, so a device without them is ordinary: verbose only.
			print_verbose("rendering/pathtracing/opacity_micromaps is set, but this device has no opacity micromaps (VK_EXT_opacity_micromap). Alpha-tested surfaces keep the any-hit test alone.");
		}
		shader_capabilities.shader_device_clock_is_supported = shader_clock_features.shaderDeviceClock;
		shader_capabilities.compute_derivative_quads_is_supported = compute_derivatives_features.computeDerivativeGroupQuads;
		shader_capabilities.compute_derivatives_khr = enabled_device_extension_names.has(VK_KHR_COMPUTE_SHADER_DERIVATIVES_EXTENSION_NAME);
	}

	if (functions.GetPhysicalDeviceProperties2 != nullptr) {
		void *next_properties = nullptr;
		VkPhysicalDeviceFragmentShadingRatePropertiesKHR fsr_properties = {};
		VkPhysicalDeviceFragmentDensityMapPropertiesEXT fdm_properties = {};
		VkPhysicalDeviceFragmentDensityMapOffsetPropertiesQCOM fdmo_properties = {};
		VkPhysicalDeviceMultiviewProperties multiview_properties = {};
		VkPhysicalDeviceDepthStencilResolveProperties depth_resolve_properties = {};
		VkPhysicalDeviceSubgroupProperties subgroup_properties = {};
		VkPhysicalDeviceSubgroupSizeControlProperties subgroup_size_control_properties = {};
		VkPhysicalDeviceAccelerationStructurePropertiesKHR acceleration_structure_properties = {};
		VkPhysicalDeviceRayTracingPipelinePropertiesKHR raytracing_properties = {};
		VkPhysicalDeviceOpacityMicromapPropertiesEXT opacity_micromap_properties = {};
		VkPhysicalDeviceClusterAccelerationStructurePropertiesNV cluster_properties = {};
		VkPhysicalDeviceMeshShaderPropertiesEXT mesh_shader_properties = {};
		VkPhysicalDevicePartitionedAccelerationStructurePropertiesNV ptlas_properties = {};
		VkPhysicalDeviceShaderSMBuiltinsPropertiesNV sm_builtins_properties = {};
		VkPhysicalDeviceShaderCorePropertiesAMD shader_core_properties = {};
		VkPhysicalDeviceProperties2 physical_device_properties_2 = {};

		const bool use_1_1_properties = physical_device_properties.apiVersion >= VK_API_VERSION_1_1;
		if (use_1_1_properties) {
			subgroup_properties.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SUBGROUP_PROPERTIES;
			subgroup_properties.pNext = next_properties;
			next_properties = &subgroup_properties;

			subgroup_capabilities.size_control_is_supported = enabled_device_extension_names.has(VK_EXT_SUBGROUP_SIZE_CONTROL_EXTENSION_NAME);
			if (subgroup_capabilities.size_control_is_supported) {
				subgroup_size_control_properties.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SUBGROUP_SIZE_CONTROL_PROPERTIES;
				subgroup_size_control_properties.pNext = next_properties;
				next_properties = &subgroup_size_control_properties;
			}
		}

		if (multiview_capabilities.is_supported) {
			multiview_properties.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MULTIVIEW_PROPERTIES;
			multiview_properties.pNext = next_properties;
			next_properties = &multiview_properties;
		}

		if (framebuffer_depth_resolve) {
			depth_resolve_properties.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DEPTH_STENCIL_RESOLVE_PROPERTIES;
			depth_resolve_properties.pNext = next_properties;
			next_properties = &depth_resolve_properties;
		}

		if (fsr_capabilities.attachment_supported) {
			fsr_properties.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_SHADING_RATE_PROPERTIES_KHR;
			fsr_properties.pNext = next_properties;
			next_properties = &fsr_properties;
		}

		if (fdm_capabilities.attachment_supported) {
			fdm_properties.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_DENSITY_MAP_PROPERTIES_EXT;
			fdm_properties.pNext = next_properties;
			next_properties = &fdm_properties;
		}

		if (fdm_capabilities.offset_supported) {
			fdmo_properties.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_DENSITY_MAP_OFFSET_PROPERTIES_QCOM;
			fdmo_properties.pNext = next_properties;
			next_properties = &fdmo_properties;
		}

		if (acceleration_structure_capabilities.acceleration_structure_support) {
			acceleration_structure_properties.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_PROPERTIES_KHR;
			acceleration_structure_properties.pNext = next_properties;
			next_properties = &acceleration_structure_properties;
		}

		if (raytracing_capabilities.raytracing_pipeline_support) {
			raytracing_properties.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_TRACING_PIPELINE_PROPERTIES_KHR;
			raytracing_properties.pNext = next_properties;
			next_properties = &raytracing_properties;
		}

		if (opacity_micromap_capabilities.supported) {
			opacity_micromap_properties.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_OPACITY_MICROMAP_PROPERTIES_EXT;
			opacity_micromap_properties.pNext = next_properties;
			next_properties = &opacity_micromap_properties;
		}

		if (cluster_capabilities.supported) {
			cluster_properties.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_CLUSTER_ACCELERATION_STRUCTURE_PROPERTIES_NV;
			cluster_properties.pNext = next_properties;
			next_properties = &cluster_properties;
		}

		if (mesh_shader_capabilities.supported) {
			mesh_shader_properties.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MESH_SHADER_PROPERTIES_EXT;
			mesh_shader_properties.pNext = next_properties;
			next_properties = &mesh_shader_properties;
		}

		if (ptlas_capabilities.supported) {
			ptlas_properties.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PARTITIONED_ACCELERATION_STRUCTURE_PROPERTIES_NV;
			ptlas_properties.pNext = next_properties;
			next_properties = &ptlas_properties;
		}
		const bool sm_builtins = enabled_device_extension_names.has(VK_NV_SHADER_SM_BUILTINS_EXTENSION_NAME);
		if (sm_builtins) {
			sm_builtins_properties.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_SM_BUILTINS_PROPERTIES_NV;
			sm_builtins_properties.pNext = next_properties;
			next_properties = &sm_builtins_properties;
		}
		const bool shader_core = enabled_device_extension_names.has(VK_AMD_SHADER_CORE_PROPERTIES_EXTENSION_NAME);
		if (shader_core) {
			shader_core_properties.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_CORE_PROPERTIES_AMD;
			shader_core_properties.pNext = next_properties;
			next_properties = &shader_core_properties;
		}

		physical_device_properties_2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
		physical_device_properties_2.pNext = next_properties;
		functions.GetPhysicalDeviceProperties2(physical_device, &physical_device_properties_2);

		// Invocations resident at once: NVIDIA reports its SMs and the warps each holds (an RTX 4090: 128 x 48 x 32 =
		// 196608), AMD its compute units (engines x arrays x units a array), SIMDs a unit and wavefronts a SIMD.
		if (sm_builtins && sm_builtins_properties.shaderSMCount > 0 && sm_builtins_properties.shaderWarpsPerSM > 0 && subgroup_properties.subgroupSize > 0) {
			concurrent_invocations = uint64_t(sm_builtins_properties.shaderSMCount) * sm_builtins_properties.shaderWarpsPerSM * subgroup_properties.subgroupSize;
		} else if (shader_core && shader_core_properties.computeUnitsPerShaderArray > 0) {
			concurrent_invocations = uint64_t(shader_core_properties.shaderEngineCount) * shader_core_properties.shaderArraysPerEngineCount *
					shader_core_properties.computeUnitsPerShaderArray * shader_core_properties.simdPerComputeUnit *
					shader_core_properties.wavefrontsPerSimd * shader_core_properties.wavefrontSize;
		}
		print_verbose("- Vulkan concurrent invocations: " + (concurrent_invocations > 0 ? itos(concurrent_invocations) : String("not reported")));

		subgroup_capabilities.size = subgroup_properties.subgroupSize;
		subgroup_capabilities.min_size = subgroup_properties.subgroupSize;
		subgroup_capabilities.max_size = subgroup_properties.subgroupSize;
		subgroup_capabilities.supported_stages = subgroup_properties.supportedStages;
		subgroup_capabilities.supported_operations = subgroup_properties.supportedOperations;

		// Note: quadOperationsInAllStages will be true if:
		// - supportedStages has VK_SHADER_STAGE_ALL_GRAPHICS + VK_SHADER_STAGE_COMPUTE_BIT.
		// - supportedOperations has VK_SUBGROUP_FEATURE_QUAD_BIT.
		subgroup_capabilities.quad_operations_in_all_stages = subgroup_properties.quadOperationsInAllStages;

		if (subgroup_capabilities.size_control_is_supported && (subgroup_size_control_properties.requiredSubgroupSizeStages & VK_SHADER_STAGE_COMPUTE_BIT)) {
			subgroup_capabilities.min_size = subgroup_size_control_properties.minSubgroupSize;
			subgroup_capabilities.max_size = subgroup_size_control_properties.maxSubgroupSize;
		}

		if (fsr_capabilities.pipeline_supported || fsr_capabilities.primitive_supported || fsr_capabilities.attachment_supported) {
			print_verbose("- Vulkan Fragment Shading Rate supported:");
			if (fsr_capabilities.pipeline_supported) {
				print_verbose("  Pipeline fragment shading rate");
			}
			if (fsr_capabilities.primitive_supported) {
				print_verbose("  Primitive fragment shading rate");
			}
			if (fsr_capabilities.attachment_supported) {
				// TODO: Expose these somehow to the end user.
				fsr_capabilities.min_texel_size.x = fsr_properties.minFragmentShadingRateAttachmentTexelSize.width;
				fsr_capabilities.min_texel_size.y = fsr_properties.minFragmentShadingRateAttachmentTexelSize.height;
				fsr_capabilities.max_texel_size.x = fsr_properties.maxFragmentShadingRateAttachmentTexelSize.width;
				fsr_capabilities.max_texel_size.y = fsr_properties.maxFragmentShadingRateAttachmentTexelSize.height;
				fsr_capabilities.max_fragment_size.x = fsr_properties.maxFragmentSize.width; // either 4 or 8
				fsr_capabilities.max_fragment_size.y = fsr_properties.maxFragmentSize.height; // generally the same as width

				print_verbose(String("  Attachment fragment shading rate") +
						String(", min texel size: (") + itos(fsr_capabilities.min_texel_size.x) + String(", ") + itos(fsr_capabilities.min_texel_size.y) + String(")") +
						String(", max texel size: (") + itos(fsr_capabilities.max_texel_size.x) + String(", ") + itos(fsr_capabilities.max_texel_size.y) + String(")") +
						String(", max fragment size: (") + itos(fsr_capabilities.max_fragment_size.x) + String(", ") + itos(fsr_capabilities.max_fragment_size.y) + String(")"));
			}

		} else {
			print_verbose("- Vulkan Variable Rate Shading not supported");
		}

		if (fdm_capabilities.attachment_supported || fdm_capabilities.dynamic_attachment_supported || fdm_capabilities.non_subsampled_images_supported) {
			fdm_capabilities.min_texel_size.x = fdm_properties.minFragmentDensityTexelSize.width;
			fdm_capabilities.min_texel_size.y = fdm_properties.minFragmentDensityTexelSize.height;
			fdm_capabilities.max_texel_size.x = fdm_properties.maxFragmentDensityTexelSize.width;
			fdm_capabilities.max_texel_size.y = fdm_properties.maxFragmentDensityTexelSize.height;
			fdm_capabilities.invocations_supported = fdm_properties.fragmentDensityInvocations;

			print_verbose(String("- Vulkan Fragment Density Map supported") +
					String(", min texel size: (") + itos(fdm_capabilities.min_texel_size.x) + String(", ") + itos(fdm_capabilities.min_texel_size.y) + String(")") +
					String(", max texel size: (") + itos(fdm_capabilities.max_texel_size.x) + String(", ") + itos(fdm_capabilities.max_texel_size.y) + String(")"));

			if (fdm_capabilities.dynamic_attachment_supported) {
				print_verbose("  - dynamic fragment density map supported");
			}

			if (fdm_capabilities.non_subsampled_images_supported) {
				print_verbose("  - non-subsampled images supported");
			}
		} else {
			print_verbose("- Vulkan Fragment Density Map not supported");
		}

		if (fdm_capabilities.offset_supported) {
			print_verbose("- Vulkan Fragment Density Map Offset supported");

			fdm_capabilities.offset_granularity.x = fdmo_properties.fragmentDensityOffsetGranularity.width;
			fdm_capabilities.offset_granularity.y = fdmo_properties.fragmentDensityOffsetGranularity.height;

			print_verbose(vformat("  Offset granularity: (%d, %d)", fdm_capabilities.offset_granularity.x, fdm_capabilities.offset_granularity.y));
		} else if (use_fdm_offsets) {
			print_verbose("- Vulkan Fragment Density Map Offset not supported");
		}

		if (framebuffer_depth_resolve) {
			// The nearest of the samples (depth is reversed) where the GPU can, else the first, which every GPU can.
			depth_resolve_mode = (depth_resolve_properties.supportedDepthResolveModes & VK_RESOLVE_MODE_MAX_BIT) ? VK_RESOLVE_MODE_MAX_BIT : VK_RESOLVE_MODE_SAMPLE_ZERO_BIT;
			// Nothing reads the resolved stencil, but a GPU without independent modes wants the depth's.
			depth_resolve_stencil_mode = VK_RESOLVE_MODE_NONE;
			if (!depth_resolve_properties.independentResolveNone && !depth_resolve_properties.independentResolve) {
				if (!(depth_resolve_properties.supportedStencilResolveModes & depth_resolve_mode)) {
					depth_resolve_mode = VK_RESOLVE_MODE_SAMPLE_ZERO_BIT;
				}
				depth_resolve_stencil_mode = depth_resolve_mode;
			}
			print_verbose(vformat("- Vulkan depth resolve mode: %s", depth_resolve_mode == VK_RESOLVE_MODE_MAX_BIT ? "max" : "sample zero"));
		}

		if (multiview_capabilities.is_supported) {
			multiview_capabilities.max_view_count = multiview_properties.maxMultiviewViewCount;
			multiview_capabilities.max_instance_count = multiview_properties.maxMultiviewInstanceIndex;

			print_verbose("- Vulkan multiview supported:");
			print_verbose("  max view count: " + itos(multiview_capabilities.max_view_count));
			print_verbose("  max instances: " + itos(multiview_capabilities.max_instance_count));
		} else {
			print_verbose("- Vulkan multiview not supported");
		}

		print_verbose("- Vulkan subgroup:");
		print_verbose("  size: " + itos(subgroup_capabilities.size));
		print_verbose("  min size: " + itos(subgroup_capabilities.min_size));
		print_verbose("  max size: " + itos(subgroup_capabilities.max_size));
		print_verbose("  stages: " + subgroup_capabilities.supported_stages_desc());
		print_verbose("  supported ops: " + subgroup_capabilities.supported_operations_desc());
		if (subgroup_capabilities.quad_operations_in_all_stages) {
			print_verbose("  quad operations in all stages");
		}

		if (acceleration_structure_capabilities.acceleration_structure_support) {
			print_verbose("- Vulkan Acceleration Structure supported");
			acceleration_structure_capabilities.min_acceleration_structure_scratch_offset_alignment = acceleration_structure_properties.minAccelerationStructureScratchOffsetAlignment;
			print_verbose("  min acceleration structure scratch offset alignment: " + itos(acceleration_structure_capabilities.min_acceleration_structure_scratch_offset_alignment));
		} else {
			print_verbose("- Vulkan Acceleration Structure not supported");
		}

		if (raytracing_capabilities.raytracing_pipeline_support) {
			raytracing_capabilities.shader_group_handle_size = raytracing_properties.shaderGroupHandleSize;
			raytracing_capabilities.shader_group_handle_alignment = raytracing_properties.shaderGroupHandleAlignment;
			raytracing_capabilities.shader_group_handle_size_aligned = _align_up(raytracing_capabilities.shader_group_handle_size, raytracing_capabilities.shader_group_handle_alignment);
			raytracing_capabilities.shader_group_base_alignment = raytracing_properties.shaderGroupBaseAlignment;

			print_verbose("- Vulkan Raytracing supported");
			print_verbose("  shader group handle size: " + itos(raytracing_capabilities.shader_group_handle_size));
			print_verbose("  shader group handle alignment: " + itos(raytracing_capabilities.shader_group_handle_alignment));
			print_verbose("  shader group handle size aligned: " + itos(raytracing_capabilities.shader_group_handle_size_aligned));
			print_verbose("  shader group base alignment: " + itos(raytracing_capabilities.shader_group_base_alignment));
		} else {
			print_verbose("- Vulkan Raytracing not supported");
		}

		if (opacity_micromap_capabilities.supported) {
			opacity_micromap_capabilities.max_2_state_subdivision_level = opacity_micromap_properties.maxOpacity2StateSubdivisionLevel;
			opacity_micromap_capabilities.max_4_state_subdivision_level = opacity_micromap_properties.maxOpacity4StateSubdivisionLevel;
			opacity_micromap_capabilities.triangle_entry_size = sizeof(VkMicromapTriangleEXT);
			print_verbose("- Vulkan Opacity Micromap supported");
			print_verbose("  max subdivision level: " + itos(opacity_micromap_capabilities.max_4_state_subdivision_level) + " (4-state), " + itos(opacity_micromap_capabilities.max_2_state_subdivision_level) + " (2-state)");
		}

		if (cluster_capabilities.supported) {
			cluster_capabilities.max_vertices_per_cluster = cluster_properties.maxVerticesPerCluster;
			cluster_capabilities.max_triangles_per_cluster = cluster_properties.maxTrianglesPerCluster;
			cluster_capabilities.max_geometry_index = cluster_properties.maxClusterGeometryIndex;
			cluster_capabilities.scratch_alignment = MAX(cluster_properties.clusterScratchByteAlignment, 1u);
			cluster_capabilities.cluster_alignment = MAX(cluster_properties.clusterByteAlignment, 1u);
			cluster_capabilities.template_alignment = MAX(cluster_properties.clusterTemplateByteAlignment, 1u);
			cluster_capabilities.bottom_level_alignment = MAX(cluster_properties.clusterBottomLevelByteAlignment, 1u);
			cluster_capabilities.template_record_size = sizeof(VkClusterAccelerationStructureBuildTriangleClusterTemplateInfoNV);
			cluster_capabilities.instantiate_record_size = sizeof(VkClusterAccelerationStructureInstantiateClusterInfoNV);
			cluster_capabilities.bottom_level_record_size = sizeof(VkClusterAccelerationStructureBuildClustersBottomLevelInfoNV);
			cluster_capabilities.move_record_size = sizeof(VkClusterAccelerationStructureMoveObjectsInfoNV);
			cluster_capabilities.triangle_record_size = sizeof(VkClusterAccelerationStructureBuildTriangleClusterInfoNV);
			// A cluster of zero means the device can't build any.
			if (cluster_capabilities.max_triangles_per_cluster == 0 || cluster_capabilities.max_vertices_per_cluster < 3) {
				cluster_capabilities.supported = false;
			}
			print_verbose("- Vulkan Cluster Acceleration Structures supported");
			print_verbose("  max per cluster: " + itos(cluster_capabilities.max_triangles_per_cluster) + " triangles, " + itos(cluster_capabilities.max_vertices_per_cluster) + " vertices");
		}
		if (!cluster_capabilities.supported && acceleration_structure_capabilities.acceleration_structure_support && raytracing_capabilities.raytracing_pipeline_support && OS::get_singleton()->get_environment("BERLENGA_CLUSTER_DRY_RUN") == "1") {
			ClusterAccelerationStructureCapabilities &c = cluster_capabilities;
			c.supported = true;
			c.dry_run = true;
			c.max_vertices_per_cluster = 256; // The limits of the RTX devices.
			c.max_triangles_per_cluster = 256;
			c.max_geometry_index = (1u << 24) - 1;
			c.scratch_alignment = 256;
			c.cluster_alignment = 128;
			c.template_alignment = 32;
			c.bottom_level_alignment = 256;
			c.template_record_size = sizeof(VkClusterAccelerationStructureBuildTriangleClusterTemplateInfoNV);
			c.instantiate_record_size = sizeof(VkClusterAccelerationStructureInstantiateClusterInfoNV);
			c.bottom_level_record_size = sizeof(VkClusterAccelerationStructureBuildClustersBottomLevelInfoNV);
			c.move_record_size = sizeof(VkClusterAccelerationStructureMoveObjectsInfoNV);
			c.triangle_record_size = sizeof(VkClusterAccelerationStructureBuildTriangleClusterInfoNV);
			WARN_PRINT("BERLENGA_CLUSTER_DRY_RUN: cluster acceleration structures are planned but never built; what they would trace is missing from the image.");
		}
		if (mesh_shader_capabilities.supported) {
			MeshShaderCapabilities &mesh = mesh_shader_capabilities;
			mesh.max_output_vertices = mesh_shader_properties.maxMeshOutputVertices;
			mesh.max_output_primitives = mesh_shader_properties.maxMeshOutputPrimitives;
			mesh.max_mesh_work_group_invocations = mesh_shader_properties.maxMeshWorkGroupInvocations;
			mesh.max_task_work_group_invocations = mesh_shader_properties.maxTaskWorkGroupInvocations;
			mesh.max_task_payload_size = mesh_shader_properties.maxTaskPayloadSize;
			mesh.max_mesh_work_group_total_count = mesh_shader_properties.maxMeshWorkGroupTotalCount;
			mesh.max_task_work_group_total_count = mesh_shader_properties.maxTaskWorkGroupTotalCount;
			for (int i = 0; i < 3; i++) {
				mesh.max_mesh_work_group_count[i] = mesh_shader_properties.maxMeshWorkGroupCount[i];
				mesh.max_task_work_group_count[i] = mesh_shader_properties.maxTaskWorkGroupCount[i];
			}
			mesh.preferred_mesh_work_group_invocations = mesh_shader_properties.maxPreferredMeshWorkGroupInvocations;
			mesh.preferred_task_work_group_invocations = mesh_shader_properties.maxPreferredTaskWorkGroupInvocations;
			print_verbose(vformat("- Vulkan mesh shading supported: up to %d vertices and %d primitives a mesh workgroup, task stage %s, multiview %s.", mesh.max_output_vertices, mesh.max_output_primitives, mesh.task_supported ? "yes" : "no", mesh.multiview_supported ? "yes" : "no"));
		}

		if (ptlas_capabilities.supported) {
			ptlas_capabilities.max_partition_count = ptlas_properties.maxPartitionCount;
			ptlas_capabilities.write_record_size = sizeof(VkPartitionedAccelerationStructureWriteInstanceDataNV);
			ptlas_capabilities.update_record_size = sizeof(VkPartitionedAccelerationStructureUpdateInstanceDataNV);
			ptlas_capabilities.translation_record_size = sizeof(VkPartitionedAccelerationStructureWritePartitionTranslationDataNV);
			// Up to three operations (writes, updates, partition translations) and their count.
			ptlas_capabilities.header_size = 3 * sizeof(VkBuildPartitionedAccelerationStructureIndirectCommandNV) + 16;
			ptlas_capabilities.record_alignment = 16;
			if (ptlas_capabilities.max_partition_count == 0) {
				ptlas_capabilities.supported = false;
			}
			// The setting asked for the extension; enabled is the mode every TLAS follows from now on.
			ptlas_capabilities.enabled = ptlas_capabilities.supported;
			print_verbose("- Vulkan Partitioned Acceleration Structures supported");
			print_verbose("  max partitions: " + itos(ptlas_capabilities.max_partition_count));
		}
	}

	return OK;
}

void RenderingDeviceDriverVulkan::_choose_vrs_capabilities() {
	// Adaptive rates (Viewport.VRS_ADAPTIVE) go by tile, as the shading rate attachment does; the density map is read
	// per bin. So outside OpenXR (its hooks are set by now) a project in that mode takes the attachment on Qualcomm too.
	const bool adaptive = VulkanHooks::get_singleton() == nullptr && int(GLOBAL_GET("rendering/vrs/mode")) == RSE::VIEWPORT_VRS_ADAPTIVE;
	bool prefer_fdm_on_qualcomm = physical_device_properties.vendorID == RenderingContextDriver::Vendor::VENDOR_QUALCOMM && !adaptive;
	// Without fragmentDensityMapNonSubsampledImages, a pass with a density map may only draw into subsampled images
	// (VUID-VkFramebufferCreateInfo-renderPass-02553), which only a headset's passes do: post effects, water and glass
	// sample the frame with ordinary samplers. Mali-G68's driver crashes on ordinary ones.
	if (fdm_capabilities.attachment_supported && !fdm_capabilities.non_subsampled_images_supported && VulkanHooks::get_singleton() == nullptr) {
		print_verbose("- Vulkan Fragment Density Map not used: the device takes it with subsampled images only");
		fdm_capabilities = FragmentDensityMapCapabilities();
	}
	if (fdm_capabilities.attachment_supported && (!fsr_capabilities.attachment_supported || prefer_fdm_on_qualcomm)) {
		// If available, we prefer using fragment density maps on Qualcomm as they adjust tile distribution when using
		// this technique. Performance as a result is higher than when using fragment shading rate.
		fsr_capabilities = FragmentShadingRateCapabilities();
	} else if (fsr_capabilities.attachment_supported) {
		// Disable any possibility of fragment density maps being used.
		fdm_capabilities = FragmentDensityMapCapabilities();
	} else {
		// Do not report or enable any VRS capabilities if attachment is not supported.
		fsr_capabilities = FragmentShadingRateCapabilities();
		fdm_capabilities = FragmentDensityMapCapabilities();
	}
}

Error RenderingDeviceDriverVulkan::_add_queue_create_info(LocalVector<VkDeviceQueueCreateInfo> &r_queue_create_info) {
	uint32_t queue_family_count = queue_family_properties.size();
	queue_families.resize(queue_family_count);

	VkQueueFlags queue_flags_mask = VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT | VK_QUEUE_TRANSFER_BIT;
	const uint32_t max_queue_count_per_family = 1;
	// Compute-only families get several queues: each async compute group of a frame runs on its own, so a long group
	// (the sky's march) does not hold up a short one that the main queue waits for soon (async-lighting.md).
	const uint32_t max_queue_count_per_compute_family = 4;
	static const float queue_priorities[max_queue_count_per_compute_family] = {};
	for (uint32_t i = 0; i < queue_family_count; i++) {
#ifdef STREAMLINE_ENABLED
		if (queue_family_properties[i].queueCount == 1 &&
				(queue_family_properties[i].queueFlags & VK_QUEUE_OPTICAL_FLOW_BIT_NV) != 0 &&
				(queue_family_properties[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) == 0) {
			// This queue is required by Streamline. Don't allocate it or Streamline 2.4.10 will fail in combination with DLSS-FG.
			continue;
		}
#endif
		if ((queue_family_properties[i].queueFlags & queue_flags_mask) == 0) {
			// We ignore creating queues in families that don't support any of the operations we require.
			continue;
		}

		VkDeviceQueueCreateInfo create_info = {};
		create_info.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
		create_info.queueFamilyIndex = i;
		const bool compute_only = (queue_family_properties[i].queueFlags & VK_QUEUE_COMPUTE_BIT) && !(queue_family_properties[i].queueFlags & VK_QUEUE_GRAPHICS_BIT);
		create_info.queueCount = MIN(queue_family_properties[i].queueCount, compute_only ? max_queue_count_per_compute_family : max_queue_count_per_family);
		create_info.pQueuePriorities = queue_priorities;
		r_queue_create_info.push_back(create_info);

		// Prepare the vectors where the queues will be filled out.
		queue_families[i].resize(create_info.queueCount);
	}

	return OK;
}

Error RenderingDeviceDriverVulkan::_initialize_device(const LocalVector<VkDeviceQueueCreateInfo> &p_queue_create_info) {
	TightLocalVector<const char *> enabled_extension_names;
	enabled_extension_names.reserve(enabled_device_extension_names.size());
	for (const CharString &extension_name : enabled_device_extension_names) {
		enabled_extension_names.push_back(extension_name.ptr());
	}

	void *create_info_next = nullptr;
	// From Vulkan 1.2 these features go in VkPhysicalDeviceVulkan12Features (below), and the spec forbids chaining
	// their own structs beside it (VUID-VkDeviceCreateInfo-pNext-02830). Streamline's device hook reports the clash
	// as an error and then adds its own features to both, so only one of them may be chained.
	const bool enable_1_2_features = physical_device_properties.apiVersion >= VK_API_VERSION_1_2;
	VkPhysicalDeviceShaderFloat16Int8FeaturesKHR shader_features = {};
	if (!enable_1_2_features) {
		shader_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_FLOAT16_INT8_FEATURES_KHR;
		shader_features.pNext = create_info_next;
		shader_features.shaderFloat16 = shader_capabilities.shader_float16_is_supported;
		shader_features.shaderInt8 = shader_capabilities.shader_int8_is_supported;
		create_info_next = &shader_features;
	}

	VkPhysicalDeviceBufferDeviceAddressFeaturesKHR buffer_device_address_features = {};
	if (buffer_device_address_support && !enable_1_2_features) {
		buffer_device_address_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_BUFFER_DEVICE_ADDRESS_FEATURES_KHR;
		buffer_device_address_features.pNext = create_info_next;
		buffer_device_address_features.bufferDeviceAddress = buffer_device_address_support;
		create_info_next = &buffer_device_address_features;
	}

	VkPhysicalDeviceVulkanMemoryModelFeaturesKHR vulkan_memory_model_features = {};
	if (vulkan_memory_model_support && vulkan_memory_model_device_scope_support && !enable_1_2_features) {
		vulkan_memory_model_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_MEMORY_MODEL_FEATURES_KHR;
		vulkan_memory_model_features.pNext = create_info_next;
		vulkan_memory_model_features.vulkanMemoryModel = vulkan_memory_model_support;
		vulkan_memory_model_features.vulkanMemoryModelDeviceScope = vulkan_memory_model_device_scope_support;
		create_info_next = &vulkan_memory_model_features;
	}

	VkPhysicalDeviceFragmentShadingRateFeaturesKHR fsr_features = {};
	if (fsr_capabilities.pipeline_supported || fsr_capabilities.primitive_supported || fsr_capabilities.attachment_supported) {
		fsr_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_SHADING_RATE_FEATURES_KHR;
		fsr_features.pNext = create_info_next;
		fsr_features.pipelineFragmentShadingRate = fsr_capabilities.pipeline_supported;
		fsr_features.primitiveFragmentShadingRate = fsr_capabilities.primitive_supported;
		fsr_features.attachmentFragmentShadingRate = fsr_capabilities.attachment_supported;
		create_info_next = &fsr_features;
	}

	VkPhysicalDeviceFragmentDensityMapFeaturesEXT fdm_features = {};
	if (fdm_capabilities.attachment_supported || fdm_capabilities.dynamic_attachment_supported || fdm_capabilities.non_subsampled_images_supported) {
		fdm_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_DENSITY_MAP_FEATURES_EXT;
		fdm_features.pNext = create_info_next;
		fdm_features.fragmentDensityMap = fdm_capabilities.attachment_supported;
		fdm_features.fragmentDensityMapDynamic = fdm_capabilities.dynamic_attachment_supported;
		fdm_features.fragmentDensityMapNonSubsampledImages = fdm_capabilities.non_subsampled_images_supported;
		create_info_next = &fdm_features;
	}

	VkPhysicalDeviceFragmentDensityMapOffsetFeaturesQCOM fdm_offset_features = {};
	if (fdm_capabilities.offset_supported) {
		fdm_offset_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_DENSITY_MAP_OFFSET_FEATURES_QCOM;
		fdm_offset_features.pNext = create_info_next;
		fdm_offset_features.fragmentDensityMapOffset = VK_TRUE;
		create_info_next = &fdm_offset_features;
	}

	VkPhysicalDevicePipelineCreationCacheControlFeatures pipeline_cache_control_features = {};
	if (pipeline_cache_control_support) {
		pipeline_cache_control_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PIPELINE_CREATION_CACHE_CONTROL_FEATURES;
		pipeline_cache_control_features.pNext = create_info_next;
		pipeline_cache_control_features.pipelineCreationCacheControl = pipeline_cache_control_support;
		create_info_next = &pipeline_cache_control_features;
	}

	VkPhysicalDeviceMemoryPriorityFeaturesEXT memory_priority_features = {};
	if (memory_priority_support) {
		memory_priority_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PRIORITY_FEATURES_EXT;
		memory_priority_features.pNext = create_info_next;
		memory_priority_features.memoryPriority = VK_TRUE;
		create_info_next = &memory_priority_features;
	}

	VkPhysicalDevicePageableDeviceLocalMemoryFeaturesEXT pageable_memory_features = {};
	if (pageable_memory_support) {
		pageable_memory_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PAGEABLE_DEVICE_LOCAL_MEMORY_FEATURES_EXT;
		pageable_memory_features.pNext = create_info_next;
		pageable_memory_features.pageableDeviceLocalMemory = VK_TRUE;
		create_info_next = &pageable_memory_features;
	}

	VkPhysicalDeviceFaultFeaturesEXT device_fault_features = {};
	if (device_fault_support) {
		device_fault_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FAULT_FEATURES_EXT;
		device_fault_features.pNext = create_info_next;
		device_fault_features.deviceFault = VK_TRUE;
		// Lets the driver hand over its own binary crash dump, for vendor tools.
		device_fault_features.deviceFaultVendorBinary = device_fault_vendor_binary_support ? VK_TRUE : VK_FALSE;
		create_info_next = &device_fault_features;
	}

#if defined(VK_TRACK_DEVICE_MEMORY)
	VkDeviceDeviceMemoryReportCreateInfoEXT memory_report_info = {};
	if (device_memory_report_support) {
		memory_report_info.sType = VK_STRUCTURE_TYPE_DEVICE_DEVICE_MEMORY_REPORT_CREATE_INFO_EXT;
		memory_report_info.pfnUserCallback = RenderingContextDriverVulkan::memory_report_callback;
		memory_report_info.pNext = create_info_next;
		memory_report_info.flags = 0;
		memory_report_info.pUserData = this;

		create_info_next = &memory_report_info;
	}
#endif

	VkPhysicalDeviceAccelerationStructureFeaturesKHR acceleration_structure_features = {};
	if (acceleration_structure_capabilities.acceleration_structure_support) {
		acceleration_structure_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR;
		acceleration_structure_features.pNext = create_info_next;
		acceleration_structure_features.accelerationStructure = acceleration_structure_capabilities.acceleration_structure_support;
		create_info_next = &acceleration_structure_features;
	}

	VkPhysicalDeviceOpacityMicromapFeaturesEXT opacity_micromap_features = {};
	if (opacity_micromap_capabilities.supported) {
		opacity_micromap_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_OPACITY_MICROMAP_FEATURES_EXT;
		opacity_micromap_features.pNext = create_info_next;
		opacity_micromap_features.micromap = VK_TRUE;
		create_info_next = &opacity_micromap_features;
	}

	// The extension's one feature; a driver that exposes the extension supports it.
	VkPhysicalDevicePipelineExecutablePropertiesFeaturesKHR pipeline_executable_features = {};
	if (enabled_device_extension_names.has(VK_KHR_PIPELINE_EXECUTABLE_PROPERTIES_EXTENSION_NAME)) {
		pipeline_executable_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PIPELINE_EXECUTABLE_PROPERTIES_FEATURES_KHR;
		pipeline_executable_features.pNext = create_info_next;
		pipeline_executable_features.pipelineExecutableInfo = VK_TRUE;
		create_info_next = &pipeline_executable_features;
	}

	VkPhysicalDeviceRayTracingPipelineFeaturesKHR raytracing_pipeline_features = {};
	if (raytracing_capabilities.raytracing_pipeline_support) {
		raytracing_pipeline_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_TRACING_PIPELINE_FEATURES_KHR;
		raytracing_pipeline_features.pNext = create_info_next;
		raytracing_pipeline_features.rayTracingPipeline = raytracing_capabilities.raytracing_pipeline_support;
		create_info_next = &raytracing_pipeline_features;
	}

	VkPhysicalDeviceShaderClockFeaturesKHR shader_clock_features = {};
	if (shader_capabilities.shader_device_clock_is_supported) {
		shader_clock_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_CLOCK_FEATURES_KHR;
		shader_clock_features.pNext = create_info_next;
		shader_clock_features.shaderDeviceClock = VK_TRUE;
		create_info_next = &shader_clock_features;
	}

	VkPhysicalDeviceComputeShaderDerivativesFeaturesKHR compute_derivatives_features = {};
	if (shader_capabilities.compute_derivative_quads_is_supported) {
		compute_derivatives_features.sType = shader_capabilities.compute_derivatives_khr ? VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_COMPUTE_SHADER_DERIVATIVES_FEATURES_KHR : VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_COMPUTE_SHADER_DERIVATIVES_FEATURES_NV;
		compute_derivatives_features.pNext = create_info_next;
		compute_derivatives_features.computeDerivativeGroupQuads = VK_TRUE;
		create_info_next = &compute_derivatives_features;
	}

	VkPhysicalDeviceRayQueryFeaturesKHR ray_query_features = {};
	if (ray_query_support) {
		ray_query_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR;
		ray_query_features.pNext = create_info_next;
		ray_query_features.rayQuery = ray_query_support;
		create_info_next = &ray_query_features;
	}

	VkPhysicalDeviceRayTracingInvocationReorderFeaturesEXT raytracing_invocation_reorder_features = {};
	if (raytracing_capabilities.raytracing_pipeline_support && enabled_device_extension_names.has(VK_EXT_RAY_TRACING_INVOCATION_REORDER_EXTENSION_NAME)) {
		raytracing_invocation_reorder_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_TRACING_INVOCATION_REORDER_FEATURES_EXT;
		raytracing_invocation_reorder_features.pNext = create_info_next;
		raytracing_invocation_reorder_features.rayTracingInvocationReorder = VK_TRUE;
		create_info_next = &raytracing_invocation_reorder_features;
	}

	VkPhysicalDeviceMeshShaderFeaturesEXT mesh_shader_features = {};
	if (mesh_shader_capabilities.supported) {
		mesh_shader_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MESH_SHADER_FEATURES_EXT;
		mesh_shader_features.pNext = create_info_next;
		mesh_shader_features.meshShader = VK_TRUE;
		mesh_shader_features.taskShader = mesh_shader_capabilities.task_supported;
		mesh_shader_features.multiviewMeshShader = mesh_shader_capabilities.multiview_supported;
		create_info_next = &mesh_shader_features;
	}

	VkPhysicalDeviceClusterAccelerationStructureFeaturesNV cluster_features = {};
	if (cluster_capabilities.supported && !cluster_capabilities.dry_run) {
		cluster_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_CLUSTER_ACCELERATION_STRUCTURE_FEATURES_NV;
		cluster_features.pNext = create_info_next;
		cluster_features.clusterAccelerationStructure = VK_TRUE;
		create_info_next = &cluster_features;
	}

	VkPhysicalDevicePartitionedAccelerationStructureFeaturesNV ptlas_features = {};
	if (ptlas_capabilities.supported) {
		ptlas_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PARTITIONED_ACCELERATION_STRUCTURE_FEATURES_NV;
		ptlas_features.pNext = create_info_next;
		ptlas_features.partitionedAccelerationStructure = VK_TRUE;
		create_info_next = &ptlas_features;
	}

	VkPhysicalDeviceRayTracingInvocationReorderFeaturesNV raytracing_invocation_reorder_nv_features = {};
	if (raytracing_capabilities.raytracing_pipeline_support && raytracing_capabilities.invocation_reorder_nv_support) {
		raytracing_invocation_reorder_nv_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_TRACING_INVOCATION_REORDER_FEATURES_NV;
		raytracing_invocation_reorder_nv_features.pNext = create_info_next;
		raytracing_invocation_reorder_nv_features.rayTracingInvocationReorder = VK_TRUE;
		create_info_next = &raytracing_invocation_reorder_nv_features;
	}

	VkPhysicalDeviceRayTracingLinearSweptSpheresFeaturesNV lss_features = {};
	VkPhysicalDeviceMaintenance5FeaturesKHR maintenance5_features = {};
	if (raytracing_capabilities.linear_swept_spheres_support) {
		lss_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_TRACING_LINEAR_SWEPT_SPHERES_FEATURES_NV;
		lss_features.pNext = create_info_next;
		lss_features.linearSweptSpheres = VK_TRUE;
		create_info_next = &lss_features;
		maintenance5_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MAINTENANCE_5_FEATURES_KHR;
		maintenance5_features.pNext = create_info_next;
		maintenance5_features.maintenance5 = VK_TRUE;
		create_info_next = &maintenance5_features;
	}

	VkPhysicalDeviceRayTracingValidationFeaturesNV raytracing_validation_features = {};
	if (raytracing_capabilities.validation) {
		raytracing_validation_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_TRACING_VALIDATION_FEATURES_NV;
		raytracing_validation_features.pNext = create_info_next;
		raytracing_validation_features.rayTracingValidation = raytracing_capabilities.validation;
		create_info_next = &raytracing_validation_features;
		rt_validation_tracker = &context_driver->rt_validation_tracker_get();
		print_line("Vulkan: NVIDIA ray tracing validation enabled; messages are printed as Vulkan validation errors, annotated with the acceleration structures they reference.");
	} else if (Engine::get_singleton()->is_raytracing_validation_enabled()) {
		WARN_PRINT("Vulkan: --raytracing-validation was requested, but the driver doesn't expose VK_NV_ray_tracing_validation.");
	}

	VkPhysicalDeviceVulkan11Features vulkan_1_1_features = {};
	VkPhysicalDeviceVulkan12Features vulkan_1_2_features = {};
	VkPhysicalDevice16BitStorageFeaturesKHR storage_features = {};
	VkPhysicalDeviceMultiviewFeatures multiview_features = {};
	if (enable_1_2_features) {
		// In Vulkan 1.2 and newer we use a newer struct to enable various features.
		// Enable Vulkan 1.2 features (descriptor indexing, buffer device address, etc.).
		vulkan_1_2_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
		vulkan_1_2_features.pNext = create_info_next;
		vulkan_1_2_features.bufferDeviceAddress = buffer_device_address_support;
		vulkan_1_2_features.drawIndirectCount = draw_indirect_count_support;
		vulkan_1_2_features.shaderBufferInt64Atomics = buffer_int64_atomics_support;
		vulkan_1_2_features.vulkanMemoryModel = vulkan_memory_model_support;
		vulkan_1_2_features.vulkanMemoryModelDeviceScope = vulkan_memory_model_device_scope_support;
		vulkan_1_2_features.shaderFloat16 = shader_capabilities.shader_float16_is_supported;
		vulkan_1_2_features.shaderInt8 = shader_capabilities.shader_int8_is_supported;
		// Descriptor indexing features for bindless textures.
		vulkan_1_2_features.shaderSampledImageArrayNonUniformIndexing = descriptor_indexing_capabilities.shader_sampled_image_array_non_uniform_indexing;
		vulkan_1_2_features.descriptorBindingPartiallyBound = descriptor_indexing_capabilities.descriptor_binding_partially_bound;
		vulkan_1_2_features.descriptorBindingVariableDescriptorCount = descriptor_indexing_capabilities.descriptor_binding_variable_descriptor_count;
		vulkan_1_2_features.runtimeDescriptorArray = descriptor_indexing_capabilities.runtime_descriptor_array;
		create_info_next = &vulkan_1_2_features;

		vulkan_1_1_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES;
		vulkan_1_1_features.pNext = create_info_next;
		vulkan_1_1_features.storageBuffer16BitAccess = storage_buffer_capabilities.storage_buffer_16_bit_access_is_supported;
		vulkan_1_1_features.uniformAndStorageBuffer16BitAccess = storage_buffer_capabilities.uniform_and_storage_buffer_16_bit_access_is_supported;
		vulkan_1_1_features.storagePushConstant16 = storage_buffer_capabilities.storage_push_constant_16_is_supported;
		vulkan_1_1_features.storageInputOutput16 = storage_buffer_capabilities.storage_input_output_16;
		vulkan_1_1_features.multiview = multiview_capabilities.is_supported;
		vulkan_1_1_features.multiviewGeometryShader = multiview_capabilities.geometry_shader_is_supported;
		vulkan_1_1_features.multiviewTessellationShader = multiview_capabilities.tessellation_shader_is_supported;
		vulkan_1_1_features.variablePointersStorageBuffer = 0;
		vulkan_1_1_features.variablePointers = 0;
		vulkan_1_1_features.protectedMemory = 0;
		vulkan_1_1_features.samplerYcbcrConversion = 0;
		vulkan_1_1_features.shaderDrawParameters = 0;
		create_info_next = &vulkan_1_1_features;
	} else {
		// On Vulkan 1.0 and 1.1 we use our older structs to initialize these features.
		storage_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_16BIT_STORAGE_FEATURES_KHR;
		storage_features.pNext = create_info_next;
		storage_features.storageBuffer16BitAccess = storage_buffer_capabilities.storage_buffer_16_bit_access_is_supported;
		storage_features.uniformAndStorageBuffer16BitAccess = storage_buffer_capabilities.uniform_and_storage_buffer_16_bit_access_is_supported;
		storage_features.storagePushConstant16 = storage_buffer_capabilities.storage_push_constant_16_is_supported;
		storage_features.storageInputOutput16 = storage_buffer_capabilities.storage_input_output_16;
		create_info_next = &storage_features;

		const bool enable_1_1_features = physical_device_properties.apiVersion >= VK_API_VERSION_1_1;
		if (enable_1_1_features) {
			multiview_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MULTIVIEW_FEATURES;
			multiview_features.pNext = create_info_next;
			multiview_features.multiview = multiview_capabilities.is_supported;
			multiview_features.multiviewGeometryShader = multiview_capabilities.geometry_shader_is_supported;
			multiview_features.multiviewTessellationShader = multiview_capabilities.tessellation_shader_is_supported;
			create_info_next = &multiview_features;
		}
	}

	if (Aftermath::get_singleton()->is_active() &&
			enabled_device_extension_names.has(VK_NV_DEVICE_DIAGNOSTICS_CONFIG_EXTENSION_NAME)) {
		void *diag_config = Aftermath::get_singleton()->get_internal_parameter(AFTERMATH_INTERNAL_PARAM_VK_DEVICE_DIAGNOSTICS_CONFIG);
		if (diag_config) {
			static_cast<VkBaseOutStructure *>(diag_config)->pNext = static_cast<VkBaseOutStructure *>(create_info_next);
			create_info_next = diag_config;
		}
	}

	VkDeviceCreateInfo create_info = {};
	create_info.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
	create_info.pNext = create_info_next;
	create_info.queueCreateInfoCount = p_queue_create_info.size();
	create_info.pQueueCreateInfos = p_queue_create_info.ptr();
	create_info.enabledExtensionCount = enabled_extension_names.size();
	create_info.ppEnabledExtensionNames = enabled_extension_names.ptr();
	create_info.pEnabledFeatures = &requested_device_features;

	if (VulkanHooks::get_singleton() != nullptr) {
		bool device_created = VulkanHooks::get_singleton()->create_vulkan_device(&create_info, &vk_device);
		ERR_FAIL_COND_V_MSG(!device_created, ERR_CANT_CREATE, "Couldn't create a Vulkan device through the VulkanHooks singleton.");
	} else {
		VkResult err = vkCreateDevice(physical_device, &create_info, VKC::get_allocation_callbacks(VK_OBJECT_TYPE_DEVICE), &vk_device);
		ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, ERR_CANT_CREATE, vformat("Couldn't create Vulkan device (VkResult error %d).", err));
	}

	for (uint32_t i = 0; i < queue_families.size(); i++) {
		for (uint32_t j = 0; j < queue_families[i].size(); j++) {
			vkGetDeviceQueue(vk_device, i, j, &queue_families[i][j].queue);
		}
	}

	const RenderingContextDriverVulkan::Functions &functions = context_driver->functions_get();
	if (functions.GetDeviceProcAddr != nullptr) {
		device_functions.CreateSwapchainKHR = PFN_vkCreateSwapchainKHR(functions.GetDeviceProcAddr(vk_device, "vkCreateSwapchainKHR"));
		device_functions.DestroySwapchainKHR = PFN_vkDestroySwapchainKHR(functions.GetDeviceProcAddr(vk_device, "vkDestroySwapchainKHR"));
		device_functions.GetSwapchainImagesKHR = PFN_vkGetSwapchainImagesKHR(functions.GetDeviceProcAddr(vk_device, "vkGetSwapchainImagesKHR"));
		device_functions.AcquireNextImageKHR = PFN_vkAcquireNextImageKHR(functions.GetDeviceProcAddr(vk_device, "vkAcquireNextImageKHR"));
		device_functions.QueuePresentKHR = PFN_vkQueuePresentKHR(functions.GetDeviceProcAddr(vk_device, "vkQueuePresentKHR"));

		if (enabled_device_extension_names.has(VK_KHR_CREATE_RENDERPASS_2_EXTENSION_NAME)) {
			device_functions.CreateRenderPass2KHR = PFN_vkCreateRenderPass2KHR(functions.GetDeviceProcAddr(vk_device, "vkCreateRenderPass2KHR"));
			device_functions.EndRenderPass2KHR = PFN_vkCmdEndRenderPass2KHR(functions.GetDeviceProcAddr(vk_device, "vkCmdEndRenderPass2KHR"));
		}

		// Debug marker extensions.
		if (enabled_device_extension_names.has(VK_EXT_DEBUG_MARKER_EXTENSION_NAME)) {
			device_functions.CmdDebugMarkerBeginEXT = (PFN_vkCmdDebugMarkerBeginEXT)functions.GetDeviceProcAddr(vk_device, "vkCmdDebugMarkerBeginEXT");
			device_functions.CmdDebugMarkerEndEXT = (PFN_vkCmdDebugMarkerEndEXT)functions.GetDeviceProcAddr(vk_device, "vkCmdDebugMarkerEndEXT");
			device_functions.CmdDebugMarkerInsertEXT = (PFN_vkCmdDebugMarkerInsertEXT)functions.GetDeviceProcAddr(vk_device, "vkCmdDebugMarkerInsertEXT");
			device_functions.DebugMarkerSetObjectNameEXT = (PFN_vkDebugMarkerSetObjectNameEXT)functions.GetDeviceProcAddr(vk_device, "vkDebugMarkerSetObjectNameEXT");
		}

		// Debug device fault extension.
		if (device_fault_support) {
			device_functions.GetDeviceFaultInfoEXT = (PFN_vkGetDeviceFaultInfoEXT)functions.GetDeviceProcAddr(vk_device, "vkGetDeviceFaultInfoEXT");
		}

		// Device raytracing extensions.
		if (enabled_device_extension_names.has(VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME)) {
			device_functions.CreateAccelerationStructureKHR = PFN_vkCreateAccelerationStructureKHR(functions.GetDeviceProcAddr(vk_device, "vkCreateAccelerationStructureKHR"));
			device_functions.DestroyAccelerationStructureKHR = PFN_vkDestroyAccelerationStructureKHR(functions.GetDeviceProcAddr(vk_device, "vkDestroyAccelerationStructureKHR"));
			device_functions.GetAccelerationStructureBuildSizesKHR = PFN_vkGetAccelerationStructureBuildSizesKHR(functions.GetDeviceProcAddr(vk_device, "vkGetAccelerationStructureBuildSizesKHR"));
			device_functions.CmdBuildAccelerationStructuresKHR = PFN_vkCmdBuildAccelerationStructuresKHR(functions.GetDeviceProcAddr(vk_device, "vkCmdBuildAccelerationStructuresKHR"));
			device_functions.CmdCopyAccelerationStructureKHR = PFN_vkCmdCopyAccelerationStructureKHR(functions.GetDeviceProcAddr(vk_device, "vkCmdCopyAccelerationStructureKHR"));
			device_functions.CmdWriteAccelerationStructuresPropertiesKHR = PFN_vkCmdWriteAccelerationStructuresPropertiesKHR(functions.GetDeviceProcAddr(vk_device, "vkCmdWriteAccelerationStructuresPropertiesKHR"));
		}

		if (enabled_device_extension_names.has(VK_KHR_RAY_TRACING_PIPELINE_EXTENSION_NAME)) {
			device_functions.CreateRaytracingPipelinesKHR = PFN_vkCreateRayTracingPipelinesKHR(functions.GetDeviceProcAddr(vk_device, "vkCreateRayTracingPipelinesKHR"));
			device_functions.GetRayTracingShaderGroupHandlesKHR = PFN_vkGetRayTracingShaderGroupHandlesKHR(functions.GetDeviceProcAddr(vk_device, "vkGetRayTracingShaderGroupHandlesKHR"));
			device_functions.CmdTraceRaysKHR = PFN_vkCmdTraceRaysKHR(functions.GetDeviceProcAddr(vk_device, "vkCmdTraceRaysKHR"));
			device_functions.GetRayTracingShaderGroupStackSizeKHR = PFN_vkGetRayTracingShaderGroupStackSizeKHR(functions.GetDeviceProcAddr(vk_device, "vkGetRayTracingShaderGroupStackSizeKHR"));
		}

		if (enabled_device_extension_names.has(VK_EXT_MESH_SHADER_EXTENSION_NAME)) {
			device_functions.CmdDrawMeshTasksEXT = PFN_vkCmdDrawMeshTasksEXT(functions.GetDeviceProcAddr(vk_device, "vkCmdDrawMeshTasksEXT"));
			device_functions.CmdDrawMeshTasksIndirectEXT = PFN_vkCmdDrawMeshTasksIndirectEXT(functions.GetDeviceProcAddr(vk_device, "vkCmdDrawMeshTasksIndirectEXT"));
			device_functions.CmdDrawMeshTasksIndirectCountEXT = PFN_vkCmdDrawMeshTasksIndirectCountEXT(functions.GetDeviceProcAddr(vk_device, "vkCmdDrawMeshTasksIndirectCountEXT"));
		}

		if (enabled_device_extension_names.has(VK_KHR_PIPELINE_EXECUTABLE_PROPERTIES_EXTENSION_NAME)) {
			device_functions.GetPipelineExecutablePropertiesKHR = PFN_vkGetPipelineExecutablePropertiesKHR(functions.GetDeviceProcAddr(vk_device, "vkGetPipelineExecutablePropertiesKHR"));
			device_functions.GetPipelineExecutableStatisticsKHR = PFN_vkGetPipelineExecutableStatisticsKHR(functions.GetDeviceProcAddr(vk_device, "vkGetPipelineExecutableStatisticsKHR"));
		}
	}

	return OK;
}

// VMA's own is 256 MB. For what no pool of _find_or_create_memory_pool() takes.
static const uint64_t DEFAULT_BLOCK_SIZE = 32 * 1024 * 1024;

// The allocator's own calls while SlowCallTrace is on: the driver can hold either until the card is done with other work.
static VKAPI_ATTR VkResult VKAPI_CALL _traced_allocate_memory(VkDevice p_device, const VkMemoryAllocateInfo *p_info, const VkAllocationCallbacks *p_callbacks, VkDeviceMemory *r_memory) {
	SlowGpuWait wait("driver allocating a block of memory", p_info->allocationSize);
	return vkAllocateMemory(p_device, p_info, p_callbacks, r_memory);
}

static VKAPI_ATTR void VKAPI_CALL _traced_free_memory(VkDevice p_device, VkDeviceMemory p_memory, const VkAllocationCallbacks *p_callbacks) {
	SlowGpuWait wait("driver freeing a block of memory");
	vkFreeMemory(p_device, p_memory, p_callbacks);
}

Error RenderingDeviceDriverVulkan::_initialize_allocator() {
	VmaAllocatorCreateInfo allocator_info = {};
	allocator_info.physicalDevice = physical_device;
	allocator_info.device = vk_device;
	allocator_info.instance = context_driver->instance_get();
	memory_by_size = GLOBAL_GET("rendering/rendering_device/vulkan/memory_by_size");
	allocator_info.preferredLargeHeapBlockSize = memory_by_size ? DEFAULT_BLOCK_SIZE : 0;
	const bool use_1_3_features = physical_device_properties.apiVersion >= VK_API_VERSION_1_3;
	if (use_1_3_features) {
		allocator_info.flags |= VMA_ALLOCATOR_CREATE_KHR_MAINTENANCE5_BIT;
	}
	if (buffer_device_address_support) {
		allocator_info.flags |= VMA_ALLOCATOR_CREATE_BUFFER_DEVICE_ADDRESS_BIT;
	}

	// VK_EXT_memory_budget: VMA queries it through vkGetPhysicalDeviceMemoryProperties2(KHR),
	// which it only imports by itself when told the API version is 1.1 or higher, so hand it over.
	VmaVulkanFunctions vma_functions = {};
	SlowCallTrace::enable_from_environment(); // The scene tree, which also calls it, comes after this.
	if (SlowCallTrace::enabled) {
		vma_functions.vkAllocateMemory = &_traced_allocate_memory;
		vma_functions.vkFreeMemory = &_traced_free_memory;
		allocator_info.pVulkanFunctions = &vma_functions;
	}
	memory_budget_support = false;
	if (enabled_device_extension_names.has(VK_EXT_MEMORY_BUDGET_EXTENSION_NAME)) {
		PFN_vkGetPhysicalDeviceMemoryProperties2KHR get_memory_properties_2 = vkGetPhysicalDeviceMemoryProperties2 ? vkGetPhysicalDeviceMemoryProperties2 : vkGetPhysicalDeviceMemoryProperties2KHR;
		if (get_memory_properties_2 != nullptr) {
			vma_functions.vkGetPhysicalDeviceMemoryProperties2KHR = get_memory_properties_2;
			allocator_info.pVulkanFunctions = &vma_functions;
			allocator_info.flags |= VMA_ALLOCATOR_CREATE_EXT_MEMORY_BUDGET_BIT;
			memory_budget_support = true;
		}
	}
	if (memory_priority_support) {
		allocator_info.flags |= VMA_ALLOCATOR_CREATE_EXT_MEMORY_PRIORITY_BIT;
	}
	print_verbose(vformat("- Vulkan memory priorities %s", !memory_priority_support ? "not used" : (pageable_memory_support ? "used, with pageable video memory" : "used")));
	VkResult err = vmaCreateAllocator(&allocator_info, &allocator);
	ERR_FAIL_COND_V_MSG(err, ERR_CANT_CREATE, vformat("Couldn't create Vulkan memory allocator (VkResult error %d).", err));

	return OK;
}

Error RenderingDeviceDriverVulkan::_initialize_pipeline_cache() {
	pipeline_cache_id = String::hex_encode_buffer(physical_device_properties.pipelineCacheUUID, VK_UUID_SIZE);
	pipeline_cache_id += "-driver-" + itos(physical_device_properties.driverVersion);

	return OK;
}

static void _convert_subpass_attachments(const VkAttachmentReference2 *p_attachment_references_2, uint32_t p_attachment_references_count, TightLocalVector<VkAttachmentReference> &r_attachment_references) {
	r_attachment_references.resize(p_attachment_references_count);
	for (uint32_t i = 0; i < p_attachment_references_count; i++) {
		// Ignore sType, pNext and aspectMask (which is currently unused).
		r_attachment_references[i].attachment = p_attachment_references_2[i].attachment;
		r_attachment_references[i].layout = p_attachment_references_2[i].layout;
	}
}

VkResult RenderingDeviceDriverVulkan::_create_render_pass(VkDevice p_device, const VkRenderPassCreateInfo2 *p_create_info, const VkAllocationCallbacks *p_allocator, VkRenderPass *p_render_pass) {
	if (device_functions.CreateRenderPass2KHR != nullptr) {
		return device_functions.CreateRenderPass2KHR(p_device, p_create_info, p_allocator, p_render_pass);
	} else {
		// Compatibility fallback with regular create render pass but by converting the inputs from the newer version to the older one.
		TightLocalVector<VkAttachmentDescription> attachments;
		attachments.resize(p_create_info->attachmentCount);
		for (uint32_t i = 0; i < p_create_info->attachmentCount; i++) {
			// Ignores sType and pNext from the attachment.
			const VkAttachmentDescription2 &src = p_create_info->pAttachments[i];
			VkAttachmentDescription &dst = attachments[i];
			dst.flags = src.flags;
			dst.format = src.format;
			dst.samples = src.samples;
			dst.loadOp = src.loadOp;
			dst.storeOp = src.storeOp;
			dst.stencilLoadOp = src.stencilLoadOp;
			dst.stencilStoreOp = src.stencilStoreOp;
			dst.initialLayout = src.initialLayout;
			dst.finalLayout = src.finalLayout;
		}

		const uint32_t attachment_vectors_per_subpass = 4;
		TightLocalVector<TightLocalVector<VkAttachmentReference>> subpasses_attachments;
		TightLocalVector<VkSubpassDescription> subpasses;
		subpasses_attachments.resize(p_create_info->subpassCount * attachment_vectors_per_subpass);
		subpasses.resize(p_create_info->subpassCount);

		for (uint32_t i = 0; i < p_create_info->subpassCount; i++) {
			const uint32_t vector_base_index = i * attachment_vectors_per_subpass;
			const uint32_t input_attachments_index = vector_base_index + 0;
			const uint32_t color_attachments_index = vector_base_index + 1;
			const uint32_t resolve_attachments_index = vector_base_index + 2;
			const uint32_t depth_attachment_index = vector_base_index + 3;
			_convert_subpass_attachments(p_create_info->pSubpasses[i].pInputAttachments, p_create_info->pSubpasses[i].inputAttachmentCount, subpasses_attachments[input_attachments_index]);
			_convert_subpass_attachments(p_create_info->pSubpasses[i].pColorAttachments, p_create_info->pSubpasses[i].colorAttachmentCount, subpasses_attachments[color_attachments_index]);
			_convert_subpass_attachments(p_create_info->pSubpasses[i].pResolveAttachments, (p_create_info->pSubpasses[i].pResolveAttachments != nullptr) ? p_create_info->pSubpasses[i].colorAttachmentCount : 0, subpasses_attachments[resolve_attachments_index]);
			_convert_subpass_attachments(p_create_info->pSubpasses[i].pDepthStencilAttachment, (p_create_info->pSubpasses[i].pDepthStencilAttachment != nullptr) ? 1 : 0, subpasses_attachments[depth_attachment_index]);

			// Ignores sType and pNext from the subpass.
			const VkSubpassDescription2 &src_subpass = p_create_info->pSubpasses[i];
			VkSubpassDescription &dst_subpass = subpasses[i];
			dst_subpass.flags = src_subpass.flags;
			dst_subpass.pipelineBindPoint = src_subpass.pipelineBindPoint;
			dst_subpass.inputAttachmentCount = src_subpass.inputAttachmentCount;
			dst_subpass.pInputAttachments = subpasses_attachments[input_attachments_index].ptr();
			dst_subpass.colorAttachmentCount = src_subpass.colorAttachmentCount;
			dst_subpass.pColorAttachments = subpasses_attachments[color_attachments_index].ptr();
			dst_subpass.pResolveAttachments = subpasses_attachments[resolve_attachments_index].ptr();
			dst_subpass.pDepthStencilAttachment = subpasses_attachments[depth_attachment_index].ptr();
			dst_subpass.preserveAttachmentCount = src_subpass.preserveAttachmentCount;
			dst_subpass.pPreserveAttachments = src_subpass.pPreserveAttachments;
		}

		TightLocalVector<VkSubpassDependency> dependencies;
		dependencies.resize(p_create_info->dependencyCount);

		for (uint32_t i = 0; i < p_create_info->dependencyCount; i++) {
			// Ignores sType and pNext from the dependency, and viewMask which is currently unused.
			const VkSubpassDependency2 &src_dependency = p_create_info->pDependencies[i];
			VkSubpassDependency &dst_dependency = dependencies[i];
			dst_dependency.srcSubpass = src_dependency.srcSubpass;
			dst_dependency.dstSubpass = src_dependency.dstSubpass;
			dst_dependency.srcStageMask = src_dependency.srcStageMask;
			dst_dependency.dstStageMask = src_dependency.dstStageMask;
			dst_dependency.srcAccessMask = src_dependency.srcAccessMask;
			dst_dependency.dstAccessMask = src_dependency.dstAccessMask;
			dst_dependency.dependencyFlags = src_dependency.dependencyFlags;
		}

		VkRenderPassCreateInfo create_info = {};
		create_info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
		create_info.pNext = p_create_info->pNext;
		create_info.flags = p_create_info->flags;
		create_info.attachmentCount = attachments.size();
		create_info.pAttachments = attachments.ptr();
		create_info.subpassCount = subpasses.size();
		create_info.pSubpasses = subpasses.ptr();
		create_info.dependencyCount = dependencies.size();
		create_info.pDependencies = dependencies.ptr();
		return vkCreateRenderPass(vk_device, &create_info, p_allocator, p_render_pass);
	}
}

bool RenderingDeviceDriverVulkan::_release_image_semaphore(CommandQueue *p_command_queue, uint32_t p_semaphore_index, bool p_release_on_swap_chain) {
	SwapChain *swap_chain = p_command_queue->image_semaphores_swap_chains[p_semaphore_index];
	if (swap_chain != nullptr) {
		// Clear the swap chain from the command queue's vector.
		p_command_queue->image_semaphores_swap_chains[p_semaphore_index] = nullptr;

		if (p_release_on_swap_chain) {
			// Remove the acquired semaphore from the swap chain's vectors.
			for (uint32_t i = 0; i < swap_chain->command_queues_acquired.size(); i++) {
				if (swap_chain->command_queues_acquired[i] == p_command_queue && swap_chain->command_queues_acquired_semaphores[i] == p_semaphore_index) {
					swap_chain->command_queues_acquired.remove_at(i);
					swap_chain->command_queues_acquired_semaphores.remove_at(i);
					break;
				}
			}
		}

		return true;
	}

	return false;
}

bool RenderingDeviceDriverVulkan::_recreate_image_semaphore(CommandQueue *p_command_queue, uint32_t p_semaphore_index, bool p_release_on_swap_chain) {
	_release_image_semaphore(p_command_queue, p_semaphore_index, p_release_on_swap_chain);

	VkSemaphore semaphore;
	VkSemaphoreCreateInfo create_info = {};
	create_info.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
	VkResult err = vkCreateSemaphore(vk_device, &create_info, VKC::get_allocation_callbacks(VK_OBJECT_TYPE_SEMAPHORE), &semaphore);
	ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, false, vformat("Couldn't create Vulkan semaphore (VkResult error %d).", err));

	// Indicate the semaphore is free again and destroy the previous one before storing the new one.
	vkDestroySemaphore(vk_device, p_command_queue->image_semaphores[p_semaphore_index], VKC::get_allocation_callbacks(VK_OBJECT_TYPE_SEMAPHORE));

	p_command_queue->image_semaphores[p_semaphore_index] = semaphore;
	p_command_queue->free_image_semaphores.push_back(p_semaphore_index);

	return true;
}
// Debug marker extensions.
VkDebugReportObjectTypeEXT RenderingDeviceDriverVulkan::_convert_to_debug_report_objectType(VkObjectType p_object_type) {
	switch (p_object_type) {
		case VK_OBJECT_TYPE_UNKNOWN:
			return VK_DEBUG_REPORT_OBJECT_TYPE_UNKNOWN_EXT;
		case VK_OBJECT_TYPE_INSTANCE:
			return VK_DEBUG_REPORT_OBJECT_TYPE_INSTANCE_EXT;
		case VK_OBJECT_TYPE_PHYSICAL_DEVICE:
			return VK_DEBUG_REPORT_OBJECT_TYPE_PHYSICAL_DEVICE_EXT;
		case VK_OBJECT_TYPE_DEVICE:
			return VK_DEBUG_REPORT_OBJECT_TYPE_DEVICE_EXT;
		case VK_OBJECT_TYPE_QUEUE:
			return VK_DEBUG_REPORT_OBJECT_TYPE_QUEUE_EXT;
		case VK_OBJECT_TYPE_SEMAPHORE:
			return VK_DEBUG_REPORT_OBJECT_TYPE_SEMAPHORE_EXT;
		case VK_OBJECT_TYPE_COMMAND_BUFFER:
			return VK_DEBUG_REPORT_OBJECT_TYPE_COMMAND_BUFFER_EXT;
		case VK_OBJECT_TYPE_FENCE:
			return VK_DEBUG_REPORT_OBJECT_TYPE_FENCE_EXT;
		case VK_OBJECT_TYPE_DEVICE_MEMORY:
			return VK_DEBUG_REPORT_OBJECT_TYPE_DEVICE_MEMORY_EXT;
		case VK_OBJECT_TYPE_BUFFER:
			return VK_DEBUG_REPORT_OBJECT_TYPE_BUFFER_EXT;
		case VK_OBJECT_TYPE_IMAGE:
			return VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_EXT;
		case VK_OBJECT_TYPE_EVENT:
			return VK_DEBUG_REPORT_OBJECT_TYPE_EVENT_EXT;
		case VK_OBJECT_TYPE_QUERY_POOL:
			return VK_DEBUG_REPORT_OBJECT_TYPE_QUERY_POOL_EXT;
		case VK_OBJECT_TYPE_BUFFER_VIEW:
			return VK_DEBUG_REPORT_OBJECT_TYPE_BUFFER_VIEW_EXT;
		case VK_OBJECT_TYPE_IMAGE_VIEW:
			return VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_VIEW_EXT;
		case VK_OBJECT_TYPE_SHADER_MODULE:
			return VK_DEBUG_REPORT_OBJECT_TYPE_SHADER_MODULE_EXT;
		case VK_OBJECT_TYPE_PIPELINE_CACHE:
			return VK_DEBUG_REPORT_OBJECT_TYPE_PIPELINE_CACHE_EXT;
		case VK_OBJECT_TYPE_PIPELINE_LAYOUT:
			return VK_DEBUG_REPORT_OBJECT_TYPE_PIPELINE_LAYOUT_EXT;
		case VK_OBJECT_TYPE_RENDER_PASS:
			return VK_DEBUG_REPORT_OBJECT_TYPE_RENDER_PASS_EXT;
		case VK_OBJECT_TYPE_PIPELINE:
			return VK_DEBUG_REPORT_OBJECT_TYPE_PIPELINE_EXT;
		case VK_OBJECT_TYPE_DESCRIPTOR_SET_LAYOUT:
			return VK_DEBUG_REPORT_OBJECT_TYPE_DESCRIPTOR_SET_LAYOUT_EXT;
		case VK_OBJECT_TYPE_SAMPLER:
			return VK_DEBUG_REPORT_OBJECT_TYPE_SAMPLER_EXT;
		case VK_OBJECT_TYPE_DESCRIPTOR_POOL:
			return VK_DEBUG_REPORT_OBJECT_TYPE_DESCRIPTOR_POOL_EXT;
		case VK_OBJECT_TYPE_DESCRIPTOR_SET:
			return VK_DEBUG_REPORT_OBJECT_TYPE_DESCRIPTOR_SET_EXT;
		case VK_OBJECT_TYPE_FRAMEBUFFER:
			return VK_DEBUG_REPORT_OBJECT_TYPE_FRAMEBUFFER_EXT;
		case VK_OBJECT_TYPE_COMMAND_POOL:
			return VK_DEBUG_REPORT_OBJECT_TYPE_COMMAND_POOL_EXT;
		case VK_OBJECT_TYPE_SAMPLER_YCBCR_CONVERSION:
			return VK_DEBUG_REPORT_OBJECT_TYPE_SAMPLER_YCBCR_CONVERSION_EXT;
		case VK_OBJECT_TYPE_DESCRIPTOR_UPDATE_TEMPLATE:
			return VK_DEBUG_REPORT_OBJECT_TYPE_DESCRIPTOR_UPDATE_TEMPLATE_EXT;
		case VK_OBJECT_TYPE_SURFACE_KHR:
			return VK_DEBUG_REPORT_OBJECT_TYPE_SURFACE_KHR_EXT;
		case VK_OBJECT_TYPE_SWAPCHAIN_KHR:
			return VK_DEBUG_REPORT_OBJECT_TYPE_SWAPCHAIN_KHR_EXT;
		case VK_OBJECT_TYPE_DISPLAY_KHR:
			return VK_DEBUG_REPORT_OBJECT_TYPE_DISPLAY_KHR_EXT;
		case VK_OBJECT_TYPE_DISPLAY_MODE_KHR:
			return VK_DEBUG_REPORT_OBJECT_TYPE_DISPLAY_MODE_KHR_EXT;
		case VK_OBJECT_TYPE_DEBUG_REPORT_CALLBACK_EXT:
			return VK_DEBUG_REPORT_OBJECT_TYPE_DEBUG_REPORT_CALLBACK_EXT_EXT;
		case VK_OBJECT_TYPE_CU_MODULE_NVX:
			return VK_DEBUG_REPORT_OBJECT_TYPE_CU_MODULE_NVX_EXT;
		case VK_OBJECT_TYPE_CU_FUNCTION_NVX:
			return VK_DEBUG_REPORT_OBJECT_TYPE_CU_FUNCTION_NVX_EXT;
		case VK_OBJECT_TYPE_ACCELERATION_STRUCTURE_KHR:
			return VK_DEBUG_REPORT_OBJECT_TYPE_ACCELERATION_STRUCTURE_KHR_EXT;
		case VK_OBJECT_TYPE_VALIDATION_CACHE_EXT:
			return VK_DEBUG_REPORT_OBJECT_TYPE_VALIDATION_CACHE_EXT_EXT;
		case VK_OBJECT_TYPE_ACCELERATION_STRUCTURE_NV:
			return VK_DEBUG_REPORT_OBJECT_TYPE_ACCELERATION_STRUCTURE_NV_EXT;
		default:
			break;
	}

	return VK_DEBUG_REPORT_OBJECT_TYPE_UNKNOWN_EXT;
}

void RenderingDeviceDriverVulkan::_set_object_name(VkObjectType p_object_type, uint64_t p_object_handle, String p_object_name) {
	const RenderingContextDriverVulkan::Functions &functions = context_driver->functions_get();
	if (functions.SetDebugUtilsObjectNameEXT != nullptr) {
		CharString obj_data = p_object_name.utf8();
		VkDebugUtilsObjectNameInfoEXT name_info;
		name_info.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_OBJECT_NAME_INFO_EXT;
		name_info.pNext = nullptr;
		name_info.objectType = p_object_type;
		name_info.objectHandle = p_object_handle;
		name_info.pObjectName = obj_data.get_data();
		functions.SetDebugUtilsObjectNameEXT(vk_device, &name_info);
	} else if (functions.DebugMarkerSetObjectNameEXT != nullptr) {
		// Debug marker extensions.
		CharString obj_data = p_object_name.utf8();
		VkDebugMarkerObjectNameInfoEXT name_info;
		name_info.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_OBJECT_NAME_INFO_EXT;
		name_info.pNext = nullptr;
		name_info.objectType = _convert_to_debug_report_objectType(p_object_type);
		name_info.object = p_object_handle;
		name_info.pObjectName = obj_data.get_data();
		functions.DebugMarkerSetObjectNameEXT(vk_device, &name_info);
	}
}

Error RenderingDeviceDriverVulkan::initialize(uint32_t p_device_index, uint32_t p_frame_count) {
	context_device = context_driver->device_get(p_device_index);
	physical_device = context_driver->physical_device_get(p_device_index);
	frame_count = p_frame_count;

	// Copy the queue family properties the context already retrieved.
	uint32_t queue_family_count = context_driver->queue_family_get_count(p_device_index);
	queue_family_properties.resize(queue_family_count);
	for (uint32_t i = 0; i < queue_family_count; i++) {
		queue_family_properties[i] = context_driver->queue_family_get(p_device_index, i);
	}

	Error err = _initialize_device_extensions();
	ERR_FAIL_COND_V_MSG(err != OK, err, "Couldn't initialize Vulkan device extensions. This may be caused by an incompatible or outdated graphics driver.");

	_get_device_properties();

	err = _check_device_features();
	ERR_FAIL_COND_V_MSG(err != OK, err, "Couldn't initialize Vulkan device features. This may be caused by an incompatible or outdated graphics driver.");

	err = _check_device_capabilities();
	ERR_FAIL_COND_V_MSG(err != OK, err, "Couldn't initialize Vulkan device capabilities. This may be caused by an incompatible or outdated graphics driver.");

#ifdef STREAMLINE_ENABLED
	if (Streamline::get_singleton()) {
		Streamline::get_singleton()->set_internal_parameter("vulkan_physical_device", (void *)physical_device);
	}
#endif

	LocalVector<VkDeviceQueueCreateInfo> queue_create_info;
	err = _add_queue_create_info(queue_create_info);
	ERR_FAIL_COND_V_MSG(err != OK, err, "Couldn't initialize Vulkan device queue. This may be caused by an incompatible or outdated graphics driver.");

	err = _initialize_device(queue_create_info);
	ERR_FAIL_COND_V_MSG(err != OK, err, "Couldn't initialize Vulkan device. This may be caused by an incompatible or outdated graphics driver.");

	err = _initialize_allocator();
	ERR_FAIL_COND_V_MSG(err != OK, err, "Couldn't initialize Vulkan memory allocator. This may be caused by an incompatible or outdated graphics driver.");

	err = _initialize_pipeline_cache();
	ERR_FAIL_COND_V_MSG(err != OK, err, "Couldn't initialize Vulkan pipeline cache. This may be caused by an incompatible or outdated graphics driver.");

	max_descriptor_sets_per_pool = GLOBAL_GET("rendering/rendering_device/vulkan/max_descriptors_per_pool");

#if defined(DEBUG_ENABLED) || defined(DEV_ENABLED)
	breadcrumb_buffer = buffer_create(2u * sizeof(uint32_t) * BREADCRUMB_BUFFER_ENTRIES, BufferUsageBits::BUFFER_USAGE_TRANSFER_TO_BIT, MemoryAllocationType::MEMORY_ALLOCATION_TYPE_CPU, UINT64_MAX);
	breadcrumb_labels.resize(BREADCRUMB_BUFFER_ENTRIES);
#endif

	if (lavapipe_stale_indirect_count && draw_indirect_count_support) {
		lavapipe_count_ones = buffer_create(sizeof(uint32_t), BUFFER_USAGE_INDIRECT_BIT, MEMORY_ALLOCATION_TYPE_CPU, UINT64_MAX);
		uint8_t *ones = lavapipe_count_ones ? buffer_map(lavapipe_count_ones) : nullptr;
		if (ones != nullptr) {
			const uint32_t all_draws = UINT32_MAX;
			memcpy(ones, &all_draws, sizeof(all_draws));
			buffer_unmap(lavapipe_count_ones);
		}
		print_verbose("Vulkan: lavapipe draws plain indirect draws through the count path (stale indirect count workaround).");
	}

#if defined(SWAPPY_FRAME_PACING_ENABLED)
	swappy_frame_pacer_enable = GLOBAL_GET("display/window/frame_pacing/android/enable_frame_pacing");
	swappy_mode = GLOBAL_GET("display/window/frame_pacing/android/swappy_mode");

	if (VulkanHooks::get_singleton() != nullptr) {
		// Hooks control device creation & possibly presentation
		// (e.g. OpenXR) thus it's too risky to use Swappy.
		swappy_frame_pacer_enable = false;
		OS::get_singleton()->print("VulkanHooks detected (e.g. OpenXR): Force-disabling Swappy Frame Pacing.\n");
	}
#endif

	shader_container_format.set_debug_info_enabled(Engine::get_singleton()->is_generate_spirv_debug_info_enabled());

#if RECORD_PIPELINE_STATISTICS
	pipeline_statistics.file_access = FileAccess::open(RECORD_PIPELINE_STATISTICS_PATH, FileAccess::WRITE);
	ERR_FAIL_NULL_V_MSG(pipeline_statistics.file_access, ERR_CANT_CREATE, "Couldn't write Vulkan pipeline statistics file.");

	pipeline_statistics.file_access->store_csv_line({ "name", "hash", "stage", "spec", "glslang", "re-spirv", "time" });
	pipeline_statistics.file_access->flush();
#endif

#if defined(STREAMLINE_ENABLED)
	if (is_main_device && Streamline::get_singleton()) {
		Streamline::get_singleton()->emit_marker(STREAMLINE_MARKER_AFTER_DEVICE_CREATION);
	}
#endif

	return OK;
}

/****************/
/**** MEMORY ****/
/****************/

// Where a device-local resource's memory comes from, by its size (docs/ideas/gpu-memory-holes.md). In a streamed world
// resources of every size and lifetime come and go. Mixed in 256 MB blocks, one small resource that stays keeps a whole
// block, so the holes left by the large ones only grow. Hence segregated fits, as in jemalloc and Unreal's buffer pools:
// - over OWN_MEMORY_MIN_SIZE: memory of its own, given back when the resource goes. Few resources hold most of the memory.
// - the rest in small blocks, the smallest apart, so that a block empties soon.
static const uint64_t SMALL_ALLOCATION_MAX_SIZE = 64 * 1024;
static const uint64_t OWN_MEMORY_MIN_SIZE = 2 * 1024 * 1024;
static const uint64_t POOL_BLOCK_SIZE = 16 * 1024 * 1024;

VmaPool RenderingDeviceDriverVulkan::_find_or_create_memory_pool(MemoryPool p_pool, uint32_t p_mem_type_index) {
	static BinaryMutex pools_mutex; // Buffers are created on loading threads too.
	MutexLock lock(pools_mutex);

	HashMap<uint32_t, VmaPool> &pools = memory_pools[p_pool];
	if (pools.has(p_mem_type_index)) {
		return pools[p_mem_type_index];
	}

	VmaPoolCreateInfo pci = {};
	pci.memoryTypeIndex = p_mem_type_index;
	pci.blockSize = p_pool == MEMORY_POOL_AS_BUILD || !memory_by_size ? 0 : POOL_BLOCK_SIZE; // 0: VMA's default, which starts small and takes any size.
	pci.maxBlockCount = SIZE_MAX;
	pci.priority = p_pool == MEMORY_POOL_AS_BUILD || p_pool == MEMORY_POOL_KEEP_RESIDENT ? 1.0f : 0.5f; // Ignored without memory_priority_support.
	VmaPool pool = VK_NULL_HANDLE;
	VkResult res = vmaCreatePool(allocator, &pci, &pool);
	pools[p_mem_type_index] = pool; // Don't try to create it again if failed the first time.
	ERR_FAIL_COND_V_MSG(res, pool, vformat("Couldn't create Vulkan memory allocator pool (VkResult error %d)", res));
	return pool;
}

bool RenderingDeviceDriverVulkan::_can_have_own_memory() {
	if (!memory_by_size) {
		return false;
	}
	// NVIDIA's drivers allow 4,096 memory objects. Half is for resources; blocks, imports and other libraries have the rest.
	const VkPhysicalDeviceMemoryProperties *memory_properties = nullptr;
	vmaGetMemoryProperties(allocator, &memory_properties);
	VmaBudget budgets[VK_MAX_MEMORY_HEAPS];
	vmaGetHeapBudgets(allocator, budgets);
	uint32_t count = 0;
	for (uint32_t i = 0; i < memory_properties->memoryHeapCount; i++) {
		count += budgets[i].statistics.blockCount;
	}
	return count < MIN(physical_device_properties.limits.maxMemoryAllocationCount, 4096u) / 2;
}

// A pool holds one type of memory, and memory of its own must be new: neither falls back on what else there is, as VMA
// does by itself (system memory when video memory is full, a block when there are too many memory objects). True after a
// failure that is worth another try without them.
static bool _allocate_anywhere(VkResult p_err, VmaAllocationCreateInfo &r_info) {
	if (p_err == VK_SUCCESS || (r_info.pool == VK_NULL_HANDLE && !(r_info.flags & VMA_ALLOCATION_CREATE_DEDICATED_MEMORY_BIT))) {
		return false;
	}
	r_info.pool = VK_NULL_HANDLE;
	r_info.flags &= ~VMA_ALLOCATION_CREATE_DEDICATED_MEMORY_BIT;
	return true;
}

/*****************/
/**** BUFFERS ****/
/*****************/

// RDD::BufferUsageBits == VkBufferUsageFlagBits.
static_assert(ENUM_MEMBERS_EQUAL(RDD::BUFFER_USAGE_TRANSFER_FROM_BIT, VK_BUFFER_USAGE_TRANSFER_SRC_BIT));
static_assert(ENUM_MEMBERS_EQUAL(RDD::BUFFER_USAGE_TRANSFER_TO_BIT, VK_BUFFER_USAGE_TRANSFER_DST_BIT));
static_assert(ENUM_MEMBERS_EQUAL(RDD::BUFFER_USAGE_TEXEL_BIT, VK_BUFFER_USAGE_UNIFORM_TEXEL_BUFFER_BIT));
static_assert(ENUM_MEMBERS_EQUAL(RDD::BUFFER_USAGE_UNIFORM_BIT, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT));
static_assert(ENUM_MEMBERS_EQUAL(RDD::BUFFER_USAGE_STORAGE_BIT, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT));
static_assert(ENUM_MEMBERS_EQUAL(RDD::BUFFER_USAGE_INDEX_BIT, VK_BUFFER_USAGE_INDEX_BUFFER_BIT));
static_assert(ENUM_MEMBERS_EQUAL(RDD::BUFFER_USAGE_VERTEX_BIT, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT));
static_assert(ENUM_MEMBERS_EQUAL(RDD::BUFFER_USAGE_INDIRECT_BIT, VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT));
static_assert(ENUM_MEMBERS_EQUAL(RDD::BUFFER_USAGE_SHADER_BINDING_TABLE_BIT, VK_BUFFER_USAGE_SHADER_BINDING_TABLE_BIT_KHR));
static_assert(ENUM_MEMBERS_EQUAL(RDD::BUFFER_USAGE_DEVICE_ADDRESS_BIT, VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT));
static_assert(ENUM_MEMBERS_EQUAL(RDD::BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT, VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR));
static_assert(ENUM_MEMBERS_EQUAL(RDD::BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT, VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR));

void RenderingDeviceDriverVulkan::buffer_set_sharing_queue_families(VectorView<CommandQueueFamilyID> p_families) {
	buffer_sharing_queue_family_indices.clear();
	for (uint32_t i = 0; i < p_families.size(); i++) {
		ERR_CONTINUE(!p_families[i]);
		const uint32_t index = p_families[i].id - 1;
		if (!buffer_sharing_queue_family_indices.has(index)) {
			buffer_sharing_queue_family_indices.push_back(index);
		}
	}
}

void RenderingDeviceDriverVulkan::texture_set_sharing_queue_families(VectorView<CommandQueueFamilyID> p_families) {
	texture_sharing_queue_family_indices.clear();
	for (uint32_t i = 0; i < p_families.size(); i++) {
		ERR_CONTINUE(!p_families[i]);
		const uint32_t index = p_families[i].id - 1;
		if (!texture_sharing_queue_family_indices.has(index)) {
			texture_sharing_queue_family_indices.push_back(index);
		}
	}
}

bool RenderingDeviceDriverVulkan::_buffer_can_share(uint64_t p_size, BitField<BufferUsageBits> p_usage, MemoryAllocationType p_allocation_type) {
	if (p_size == 0 || p_size > SHARED_BUFFER_RANGE_MAX_SIZE || p_allocation_type != MEMORY_ALLOCATION_TYPE_GPU) {
		return false;
	}
	if (Engine::get_singleton()->is_extra_gpu_memory_tracking_enabled()) {
		return false; // Every buffer is tracked by its own handle.
	}
	// Mapped, viewed by format, or aligned by rules of their own.
	return (uint64_t(p_usage) & (BUFFER_USAGE_DYNAMIC_PERSISTENT_BIT | BUFFER_USAGE_TEXEL_BIT | BUFFER_USAGE_SHADER_BINDING_TABLE_BIT | BUFFER_USAGE_MICROMAP_BUILD_INPUT_READ_ONLY_BIT | BUFFER_USAGE_MICROMAP_STORAGE_BIT)) == 0;
}

#ifdef DEBUG_ENABLED
void RenderingDeviceDriverVulkan::_addressed_buffer_add(uint64_t p_address, uint64_t p_size) {
	MutexLock lock(addressed_buffers_mutex);
	AddressedBuffer &addressed = addressed_buffers[p_address];
	addressed = AddressedBuffer();
	addressed.address = p_address;
	addressed.size = p_size;
	addressed.created_frame = addressed_buffers_frame;
}
#endif

RDD::BufferID RenderingDeviceDriverVulkan::_shared_buffer_range_create(uint64_t p_size, BitField<BufferUsageBits> p_usage, uint64_t p_alignment) {
	if (p_usage.has_flag(BUFFER_USAGE_DEVICE_ADDRESS_BIT)) {
		// Acceleration structures live at multiples of 256, and what reads a buffer by address can ask as much of it.
		p_alignment = MAX(p_alignment, uint64_t(256));
	}

	MutexLock lock(shared_buffers_mutex);
	SharedBufferPool *&pool = shared_buffer_pools[uint32_t(p_usage)];
	if (pool == nullptr) {
		pool = memnew(SharedBufferPool);
	}

	VmaVirtualAllocationCreateInfo range_info = {};
	range_info.size = p_size;
	range_info.alignment = p_alignment;
	VmaVirtualAllocation range = VK_NULL_HANDLE;
	VkDeviceSize offset = 0;
	SharedBuffer *shared = nullptr;
	for (SharedBuffer *candidate : pool->buffers) {
		if (p_size >= candidate->refused_size || candidate->used + p_size > candidate->buffer->size) {
			continue;
		}
		if (vmaVirtualAllocate(candidate->ranges, &range_info, &range, &offset) == VK_SUCCESS) {
			shared = candidate;
			break;
		}
		candidate->refused_size = p_size;
	}

	if (shared == nullptr) {
		// As large as the pool so far: a few hundred KB where little is made, and few buffers where much is.
		const uint64_t shared_size = CLAMP(pool->size, SHARED_BUFFER_MIN_SIZE, SHARED_BUFFER_MAX_SIZE);
		const BufferID buffer = _buffer_create(shared_size, p_usage, MEMORY_ALLOCATION_TYPE_GPU, UINT64_MAX, false);
		if (!buffer) {
			return BufferID(); // The caller tries an allocation of just its size.
		}
		VmaVirtualBlockCreateInfo block_info = {};
		block_info.size = shared_size;
		VmaVirtualBlock ranges = VK_NULL_HANDLE;
		VkResult err = vmaCreateVirtualBlock(&block_info, &ranges);
		if (err == VK_SUCCESS) {
			err = vmaVirtualAllocate(ranges, &range_info, &range, &offset);
		}
		if (err != VK_SUCCESS) {
			if (ranges != VK_NULL_HANDLE) {
				vmaDestroyVirtualBlock(ranges);
			}
			buffer_free(buffer);
			ERR_FAIL_V_MSG(BufferID(), vformat("Can't divide a shared buffer (VkResult error %d).", err));
		}
		shared = memnew(SharedBuffer);
#ifdef DEBUG_ENABLED
		if (((const BufferInfo *)buffer.id)->device_address != 0) {
			// An address names the range it falls in, not the shared buffer.
			MutexLock addressed_lock(addressed_buffers_mutex);
			addressed_buffers.erase(((const BufferInfo *)buffer.id)->device_address);
		}
#endif
		shared->pool = pool;
		shared->buffer = (BufferInfo *)buffer.id;
		shared->ranges = ranges;
		pool->buffers.push_back(shared);
		pool->size += shared_size;
		shared_buffers_size += shared_size;
		shared_buffers_count++;
#if defined(DEBUG_ENABLED) || defined(DEV_ENABLED)
		_set_object_name(VK_OBJECT_TYPE_BUFFER, (uint64_t)shared->buffer->vk_buffer, vformat("Shared small buffers (usage 0x%x)", uint32_t(p_usage)));
#endif
	}
	shared->used += p_size;
	shared_buffers_used += p_size;
	shared_buffers_range_count++;

	BufferInfo *buf_info = VersatileResource::allocate<BufferInfo>(resources_allocator);
	buf_info->vk_buffer = shared->buffer->vk_buffer;
	buf_info->offset = offset;
	buf_info->allocation.size = p_size;
	buf_info->size = p_size;
	if (p_usage.has_flag(BUFFER_USAGE_DEVICE_ADDRESS_BIT)) {
		buf_info->device_address = shared->buffer->device_address + offset;
#ifdef DEBUG_ENABLED
		_addressed_buffer_add(buf_info->device_address, p_size);
#endif
	}
	buf_info->shared = shared;
	buf_info->shared_range = range;
	return BufferID(buf_info);
}

void RenderingDeviceDriverVulkan::_shared_buffer_range_free(BufferInfo *p_buf_info) {
	MutexLock lock(shared_buffers_mutex);
	SharedBuffer *shared = p_buf_info->shared;
	vmaVirtualFree(shared->ranges, p_buf_info->shared_range);
	shared->used -= p_buf_info->size;
	shared->refused_size = UINT64_MAX;
	shared_buffers_used -= p_buf_info->size;
	shared_buffers_range_count--;
	if (shared->used > 0) {
		return;
	}
	// One empty buffer stays per pool, for what comes next.
	for (SharedBuffer *other : shared->pool->buffers) {
		if (other != shared && other->used == 0) {
			shared->pool->buffers.erase(shared);
			_shared_buffer_destroy(shared);
			break;
		}
	}
}

void RenderingDeviceDriverVulkan::_shared_buffer_destroy(SharedBuffer *p_shared) {
	p_shared->pool->size -= p_shared->buffer->size;
	shared_buffers_size -= p_shared->buffer->size;
	shared_buffers_count--;
	vmaDestroyVirtualBlock(p_shared->ranges);
	buffer_free(BufferID(p_shared->buffer));
	memdelete(p_shared);
}

void RenderingDeviceDriverVulkan::_shared_buffer_pools_finalize() {
	for (const KeyValue<uint32_t, SharedBufferPool *> &E : shared_buffer_pools) {
		for (SharedBuffer *shared : E.value->buffers) {
			vmaClearVirtualBlock(shared->ranges); // Of buffers never freed.
			_shared_buffer_destroy(shared);
		}
		memdelete(E.value);
	}
	shared_buffer_pools.clear();
}

RDD::BufferID RenderingDeviceDriverVulkan::buffer_create(uint64_t p_size, BitField<BufferUsageBits> p_usage, MemoryAllocationType p_allocation_type, uint64_t p_frames_drawn) {
	return _buffer_create(p_size, p_usage, p_allocation_type, p_frames_drawn, false);
}

RDD::BufferID RenderingDeviceDriverVulkan::_buffer_create(uint64_t p_size, BitField<BufferUsageBits> p_usage, MemoryAllocationType p_allocation_type, uint64_t p_frames_drawn, bool p_as_build_pool) {
	uint32_t alignment = 16u; // 16 bytes is reasonable.
	if (p_usage.has_flag(BUFFER_USAGE_UNIFORM_BIT)) {
		// Some GPUs (e.g. NVIDIA) have absurdly high alignments, like 256 bytes.
		alignment = MAX(alignment, physical_device_properties.limits.minUniformBufferOffsetAlignment);
	}
	if (p_usage.has_flag(BUFFER_USAGE_STORAGE_BIT)) {
		// This shouldn't be a problem since it's often <= 16 bytes. But do it just in case.
		alignment = MAX(alignment, physical_device_properties.limits.minStorageBufferOffsetAlignment);
	}
	// Align the size. This is specially important for BUFFER_USAGE_DYNAMIC_PERSISTENT_BIT buffers.
	// For the rest, it should work thanks to VMA taking care of the details. But still align just in case.
	p_size = STEPIFY(p_size, alignment);
	// A micromap build reads its states and triangle array at device addresses that are multiples of 256
	// (VUID-vkCmdBuildMicromapsEXT-pInfos-07515), which the memory requirements don't carry.
	const VkDeviceSize min_address_alignment = p_usage.has_flag(BUFFER_USAGE_MICROMAP_BUILD_INPUT_READ_ONLY_BIT) ? 256 : 0;

	if (!p_as_build_pool && _buffer_can_share(p_size, p_usage, p_allocation_type)) {
		const BufferID range = _shared_buffer_range_create(p_size, p_usage, alignment);
		if (range) {
			return range;
		}
	}

	const size_t original_size = p_size;
	if (p_usage.has_flag(BUFFER_USAGE_DYNAMIC_PERSISTENT_BIT)) {
		p_size = p_size * frame_count;
	}
	VkBufferCreateInfo create_info = {};
	create_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
	create_info.size = p_size;
	create_info.usage = p_usage & ~(uint64_t(BUFFER_USAGE_DYNAMIC_PERSISTENT_BIT) | uint64_t(BUFFER_USAGE_KEEP_RESIDENT_BIT));
	if (buffer_sharing_queue_family_indices.size() > 1) {
		// Used by the transfer and async compute queues' families as well (RenderingDevice::initialize()).
		create_info.sharingMode = VK_SHARING_MODE_CONCURRENT;
		create_info.queueFamilyIndexCount = buffer_sharing_queue_family_indices.size();
		create_info.pQueueFamilyIndices = buffer_sharing_queue_family_indices.ptr();
	} else {
		create_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
	}

	VmaMemoryUsage vma_usage = VMA_MEMORY_USAGE_UNKNOWN;
	uint32_t vma_flags_to_remove = 0;

	VmaAllocationCreateInfo alloc_create_info = {};
	alloc_create_info.priority = 0.5f; // Of a dedicated allocation; the shared blocks have VMA's default, the same.
	switch (p_allocation_type) {
		case MEMORY_ALLOCATION_TYPE_CPU: {
			bool is_src = p_usage.has_flag(BUFFER_USAGE_TRANSFER_FROM_BIT);
			bool is_dst = p_usage.has_flag(BUFFER_USAGE_TRANSFER_TO_BIT);
			if (is_src && !is_dst) {
				// Looks like a staging buffer: CPU maps, writes sequentially, then GPU copies to VRAM.
				alloc_create_info.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT;
				alloc_create_info.preferredFlags |= VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
				vma_flags_to_remove |= VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
			}
			if (is_dst && !is_src) {
				// Looks like a readback buffer: GPU copies from VRAM, then CPU maps and reads.
				alloc_create_info.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT;
				alloc_create_info.preferredFlags |= VK_MEMORY_PROPERTY_HOST_CACHED_BIT;
				vma_flags_to_remove |= VK_MEMORY_PROPERTY_HOST_CACHED_BIT;
			}
			vma_usage = VMA_MEMORY_USAGE_AUTO_PREFER_HOST;
			alloc_create_info.requiredFlags = (VK_MEMORY_PROPERTY_HOST_COHERENT_BIT | VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT);
		} break;
		case MEMORY_ALLOCATION_TYPE_GPU: {
			vma_usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
			if (!Engine::get_singleton()->is_extra_gpu_memory_tracking_enabled()) {
				// We must set it right now or else vmaFindMemoryTypeIndexForBufferInfo will use wrong parameters.
				alloc_create_info.usage = vma_usage;
			}
			if (p_usage.has_flag(BUFFER_USAGE_DYNAMIC_PERSISTENT_BIT)) {
				alloc_create_info.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT;
			}
			alloc_create_info.preferredFlags = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
			const bool own_memory = !p_as_build_pool && p_size > OWN_MEMORY_MIN_SIZE && _can_have_own_memory();
			const bool keep_resident = memory_priority_support && (p_usage.has_flag(BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT) || p_usage.has_flag(BUFFER_USAGE_MICROMAP_STORAGE_BIT) || p_usage.has_flag(BUFFER_USAGE_KEEP_RESIDENT_BIT));
			alloc_create_info.priority = keep_resident ? 1.0f : 0.5f; // In a pool, its blocks' priority counts instead.
			if (own_memory) {
				alloc_create_info.flags |= VMA_ALLOCATION_CREATE_DEDICATED_MEMORY_BIT;
			} else if (p_as_build_pool || keep_resident || p_size <= OWN_MEMORY_MIN_SIZE) {
				uint32_t mem_type_index = 0;
				vmaFindMemoryTypeIndexForBufferInfo(allocator, &create_info, &alloc_create_info, &mem_type_index);
				MemoryPool pool = p_size <= SMALL_ALLOCATION_MAX_SIZE ? MEMORY_POOL_SMALL : MEMORY_POOL_MEDIUM;
				if (p_as_build_pool) {
					pool = MEMORY_POOL_AS_BUILD;
				} else if (keep_resident) {
					// One too large for the small blocks that couldn't have memory of its own goes where any size fits.
					pool = memory_by_size && p_size > OWN_MEMORY_MIN_SIZE ? MEMORY_POOL_AS_BUILD : MEMORY_POOL_KEEP_RESIDENT;
				}
				alloc_create_info.pool = _find_or_create_memory_pool(pool, mem_type_index);
			}
		} break;
	}

	VkBuffer vk_buffer = VK_NULL_HANDLE;
	VmaAllocation allocation = nullptr;
	VmaAllocationInfo alloc_info = {};

	if (!Engine::get_singleton()->is_extra_gpu_memory_tracking_enabled()) {
		alloc_create_info.preferredFlags &= ~vma_flags_to_remove;
		alloc_create_info.usage = vma_usage;
		VkResult err = VK_SUCCESS;
		do {
			err = min_address_alignment ? vmaCreateBufferWithAlignment(allocator, &create_info, &alloc_create_info, min_address_alignment, &vk_buffer, &allocation, &alloc_info) : vmaCreateBuffer(allocator, &create_info, &alloc_create_info, &vk_buffer, &allocation, &alloc_info);
		} while (_allocate_anywhere(err, alloc_create_info));
		ERR_FAIL_COND_V_MSG(err, BufferID(), vformat("Can't create buffer of size: %d (VkResult error %d).", p_size, err));
	} else {
		VkResult err = vkCreateBuffer(vk_device, &create_info, VKC::get_allocation_callbacks(VK_OBJECT_TYPE_BUFFER), &vk_buffer);
		ERR_FAIL_COND_V_MSG(err, BufferID(), vformat("Can't create buffer of size: %d (VkResult error %d).", p_size, err));
		if (min_address_alignment) {
			VkMemoryRequirements requirements = {};
			vkGetBufferMemoryRequirements(vk_device, vk_buffer, &requirements);
			requirements.alignment = MAX(requirements.alignment, min_address_alignment);
			do {
				err = vmaAllocateMemory(allocator, &requirements, &alloc_create_info, &allocation, &alloc_info);
			} while (_allocate_anywhere(err, alloc_create_info));
		} else {
			do {
				err = vmaAllocateMemoryForBuffer(allocator, vk_buffer, &alloc_create_info, &allocation, &alloc_info);
			} while (_allocate_anywhere(err, alloc_create_info));
		}
		ERR_FAIL_COND_V_MSG(err, BufferID(), vformat("Can't allocate memory for buffer of size: %d (VkResult error %d).", p_size, err));
		err = vmaBindBufferMemory2(allocator, allocation, 0, vk_buffer, nullptr);
		ERR_FAIL_COND_V_MSG(err, BufferID(), vformat("Can't bind memory to buffer of size: %d (VkResult error %d).", p_size, err));
	}

	// Bookkeep.
	BufferInfo *buf_info;
	if (p_usage.has_flag(BUFFER_USAGE_DYNAMIC_PERSISTENT_BIT)) {
		void *persistent_ptr = nullptr;
		VkResult err = vmaMapMemory(allocator, allocation, &persistent_ptr);
		ERR_FAIL_COND_V_MSG(err, BufferID(), vformat("Couldn't map Vulkan buffer memory (VkResult error %d).", err));

		BufferDynamicInfo *dyn_buffer = VersatileResource::allocate<BufferDynamicInfo>(resources_allocator);
		buf_info = dyn_buffer;
#ifdef DEBUG_ENABLED
		dyn_buffer->last_frame_mapped = p_frames_drawn - 1ul;
#endif
		dyn_buffer->frame_idx = 0u;
		dyn_buffer->persistent_ptr = (uint8_t *)persistent_ptr;
	} else {
		buf_info = VersatileResource::allocate<BufferInfo>(resources_allocator);
	}
	buf_info->vk_buffer = vk_buffer;
	buf_info->allocation.handle = allocation;
	buf_info->allocation.size = alloc_info.size;
	buf_info->size = original_size;
	if (p_usage.has_flag(BUFFER_USAGE_DEVICE_ADDRESS_BIT)) {
		// Memory is bound once at creation, so the address never changes.
		VkBufferDeviceAddressInfo address_info = {};
		address_info.sType = VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO;
		address_info.buffer = vk_buffer;
		buf_info->device_address = vkGetBufferDeviceAddress(vk_device, &address_info);
#ifdef DEBUG_ENABLED
		_addressed_buffer_add(buf_info->device_address, p_size);
#endif
	}

	return BufferID(buf_info);
}

bool RenderingDeviceDriverVulkan::buffer_set_texel_format(BufferID p_buffer, DataFormat p_format) {
	BufferInfo *buf_info = (BufferInfo *)p_buffer.id;

	DEV_ASSERT(!buf_info->vk_view);
	DEV_ASSERT(buf_info->shared == nullptr && !buf_info->part); // Texel buffers are never ranges of another.

	VkBufferViewCreateInfo view_create_info = {};
	view_create_info.sType = VK_STRUCTURE_TYPE_BUFFER_VIEW_CREATE_INFO;
	view_create_info.buffer = buf_info->vk_buffer;
	view_create_info.format = RD_TO_VK_FORMAT[p_format];
	view_create_info.range = buf_info->allocation.size;

	VkResult res = vkCreateBufferView(vk_device, &view_create_info, VKC::get_allocation_callbacks(VK_OBJECT_TYPE_BUFFER_VIEW), &buf_info->vk_view);
	ERR_FAIL_COND_V_MSG(res, false, vformat("Couldn't create Vulkan buffer view (VkResult error %d).", res));

	return true;
}

void RenderingDeviceDriverVulkan::buffer_free(BufferID p_buffer) {
	BufferInfo *buf_info = (BufferInfo *)p_buffer.id;
#ifdef DEBUG_ENABLED
	if (buf_info->device_address != 0) {
		MutexLock lock(addressed_buffers_mutex);
		RBMap<uint64_t, AddressedBuffer>::Element *E = addressed_buffers.find(buf_info->device_address);
		if (E) {
			E->value().freed_frame = addressed_buffers_frame;
			if (freed_buffers.size() < FREED_BUFFERS_KEPT) {
				freed_buffers.push_back(E->value());
			} else {
				freed_buffers[freed_buffer_count % FREED_BUFFERS_KEPT] = E->value();
			}
			freed_buffer_count++;
			addressed_buffers.erase(E);
		}
	}
#endif
	if (buf_info->part) {
		VersatileResource::free(resources_allocator, buf_info);
		return;
	}
	if (buf_info->shared != nullptr) {
		_shared_buffer_range_free(buf_info);
		VersatileResource::free(resources_allocator, buf_info);
		return;
	}
	if (buf_info->vk_view) {
		vkDestroyBufferView(vk_device, buf_info->vk_view, VKC::get_allocation_callbacks(VK_OBJECT_TYPE_BUFFER_VIEW));
	}

	if (buf_info->is_dynamic()) {
		vmaUnmapMemory(allocator, buf_info->allocation.handle);
	}

	if (!Engine::get_singleton()->is_extra_gpu_memory_tracking_enabled()) {
		vmaDestroyBuffer(allocator, buf_info->vk_buffer, buf_info->allocation.handle);
	} else {
		vkDestroyBuffer(vk_device, buf_info->vk_buffer, VKC::get_allocation_callbacks(VK_OBJECT_TYPE_BUFFER));
		vmaFreeMemory(allocator, buf_info->allocation.handle);
	}

	if (buf_info->is_dynamic()) {
		VersatileResource::free(resources_allocator, (BufferDynamicInfo *)buf_info);
	} else {
		VersatileResource::free(resources_allocator, buf_info);
	}
}

String RenderingDeviceDriverVulkan::buffer_describe_device_address(uint64_t p_address) const {
#ifdef DEBUG_ENABLED
	MutexLock lock(addressed_buffers_mutex);
	const auto label = [](const AddressedBuffer &p_buffer) {
		return vformat("\"%s\" (0x%s, %d bytes, made in frame %d)", p_buffer.name.is_empty() ? String("unnamed") : p_buffer.name, String::num_uint64(p_buffer.address, 16), p_buffer.size, p_buffer.created_frame);
	};
	String text = vformat("frame %d: ", addressed_buffers_frame);
	const RBMap<uint64_t, AddressedBuffer>::Element *below = addressed_buffers.find_closest(p_address);
	const bool live = below && p_address - below->key() < below->value().size;
	if (live) {
		text += vformat("byte %d of the live buffer ", p_address - below->key()) + label(below->value());
	}
	// Newest first: the memory may have been used again since.
	uint32_t listed = 0;
	for (uint64_t i = freed_buffer_count; i > 0 && freed_buffer_count - i < freed_buffers.size() && listed < 4; i--) {
		const AddressedBuffer &freed = freed_buffers[(i - 1) % FREED_BUFFERS_KEPT];
		if (p_address >= freed.address && p_address - freed.address < freed.size) {
			text += vformat("%sbyte %d of ", live || listed > 0 ? "; " : "", p_address - freed.address) + label(freed) + vformat(", freed in frame %d", freed.freed_frame);
			listed++;
		}
	}
	if (!live && listed == 0) {
		text += vformat("in none of the %d live buffers nor of the last %d freed", addressed_buffers.size(), freed_buffers.size());
		if (below) {
			text += vformat("; %d bytes past the end of ", p_address - below->key() - below->value().size) + label(below->value());
		}
		const RBMap<uint64_t, AddressedBuffer>::Element *above = below ? below->next() : addressed_buffers.front();
		if (above) {
			text += vformat("; %d bytes before ", above->key() - p_address) + label(above->value());
		}
		if (!addressed_buffers.is_empty()) {
			text += vformat("; live buffers span 0x%s to 0x%s", String::num_uint64(addressed_buffers.front()->key(), 16), String::num_uint64(addressed_buffers.back()->key() + addressed_buffers.back()->value().size, 16));
		}
	}
	return text;
#else
	return String();
#endif
}

RDD::BufferID RenderingDeviceDriverVulkan::buffer_create_range(BufferID p_buffer, uint64_t p_offset, uint64_t p_size) {
	const BufferInfo *whole = (const BufferInfo *)p_buffer.id;
	ERR_FAIL_COND_V(whole->is_dynamic() || whole->part, BufferID());
	ERR_FAIL_COND_V(p_offset % BUFFER_RANGE_ALIGNMENT != 0 || p_size == 0 || p_offset + p_size > whole->size, BufferID());

	BufferInfo *buf_info = VersatileResource::allocate<BufferInfo>(resources_allocator);
	buf_info->vk_buffer = whole->vk_buffer;
	buf_info->offset = whole->offset + p_offset;
	// As _buffer_create() rounds a size up: a shader reading 16-bit indices in pairs reads the last one's whole word.
	buf_info->size = MIN(STEPIFY(p_size, uint64_t(16)), whole->size - p_offset);
	buf_info->allocation.size = buf_info->size;
	buf_info->part = true;
	if (whole->device_address != 0) {
		buf_info->device_address = whole->device_address + p_offset;
#ifdef DEBUG_ENABLED
		// The part at offset 0 takes the whole buffer's entry: an address names the part it falls in.
		_addressed_buffer_add(buf_info->device_address, buf_info->size);
#endif
	}
	return BufferID(buf_info);
}

uint64_t RenderingDeviceDriverVulkan::buffer_get_allocation_size(BufferID p_buffer) {
	const BufferInfo *buf_info = (const BufferInfo *)p_buffer.id;
	return buf_info->allocation.size;
}

uint8_t *RenderingDeviceDriverVulkan::buffer_map(BufferID p_buffer) {
	const BufferInfo *buf_info = (const BufferInfo *)p_buffer.id;
	ERR_FAIL_COND_V_MSG(buf_info->is_dynamic(), nullptr, "Buffer must NOT have BUFFER_USAGE_DYNAMIC_PERSISTENT_BIT. Use buffer_persistent_map_advance() instead.");
	void *data_ptr = nullptr;
	VkResult err = vmaMapMemory(allocator, buf_info->allocation.handle, &data_ptr);
	ERR_FAIL_COND_V_MSG(err, nullptr, vformat("Couldn't map buffer memory (VkResult error %d).", err));
	return (uint8_t *)data_ptr;
}

void RenderingDeviceDriverVulkan::buffer_unmap(BufferID p_buffer) {
	const BufferInfo *buf_info = (const BufferInfo *)p_buffer.id;
	vmaUnmapMemory(allocator, buf_info->allocation.handle);
}

uint8_t *RenderingDeviceDriverVulkan::buffer_persistent_map_advance(BufferID p_buffer, uint64_t p_frames_drawn) {
	BufferDynamicInfo *buf_info = (BufferDynamicInfo *)p_buffer.id;
	ERR_FAIL_COND_V_MSG(!buf_info->is_dynamic(), nullptr, "Buffer must have BUFFER_USAGE_DYNAMIC_PERSISTENT_BIT. Use buffer_map() instead.");
#ifdef DEBUG_ENABLED
	ERR_FAIL_COND_V_MSG(buf_info->last_frame_mapped == p_frames_drawn, nullptr, "Buffers with BUFFER_USAGE_DYNAMIC_PERSISTENT_BIT must only be mapped once per frame. Otherwise there could be race conditions with the GPU. Amalgamate all data uploading into one map(), use an extra buffer, or remove the bit.");
	buf_info->last_frame_mapped = p_frames_drawn;
#endif
	buf_info->frame_idx = (buf_info->frame_idx + 1u) % frame_count;
	return buf_info->persistent_ptr + buf_info->frame_idx * buf_info->size;
}

uint64_t RenderingDeviceDriverVulkan::buffer_get_dynamic_offsets(Span<BufferID> p_buffers) {
	uint64_t mask = 0u;
	uint64_t shift = 0u;

	for (const BufferID &buf : p_buffers) {
		const BufferInfo *buf_info = (const BufferInfo *)buf.id;
		if (!buf_info->is_dynamic()) {
			continue;
		}
		mask |= buf_info->frame_idx << shift;
		// We can encode the frame index in 2 bits since frame_count won't be > 4.
		shift += 2UL;
	}

	return mask;
}

void RenderingDeviceDriverVulkan::buffer_flush(BufferID p_buffer) {
	BufferDynamicInfo *buf_info = (BufferDynamicInfo *)p_buffer.id;

	VkMemoryPropertyFlags mem_props_flags;
	vmaGetAllocationMemoryProperties(allocator, buf_info->allocation.handle, &mem_props_flags);

	const bool needs_flushing = !(mem_props_flags & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);

	if (needs_flushing) {
		if (buf_info->is_dynamic()) {
			pending_flushes.allocations.push_back(buf_info->allocation.handle);
			pending_flushes.offsets.push_back(buf_info->frame_idx * buf_info->size);
			pending_flushes.sizes.push_back(buf_info->size);
		} else {
			pending_flushes.allocations.push_back(buf_info->allocation.handle);
			pending_flushes.offsets.push_back(0u);
			pending_flushes.sizes.push_back(VK_WHOLE_SIZE);
		}
	}
}

uint64_t RenderingDeviceDriverVulkan::buffer_get_device_address(BufferID p_buffer) {
	const BufferInfo *buf_info = (const BufferInfo *)p_buffer.id;
	DEV_ASSERT(buf_info->device_address != 0 && "Buffer was not created with BUFFER_USAGE_DEVICE_ADDRESS_BIT.");
	return buf_info->device_address;
}

/*****************/
/**** TEXTURE ****/
/*****************/

static const VkImageType RD_TEX_TYPE_TO_VK_IMG_TYPE[RDD::TEXTURE_TYPE_MAX] = {
	VK_IMAGE_TYPE_1D,
	VK_IMAGE_TYPE_2D,
	VK_IMAGE_TYPE_3D,
	VK_IMAGE_TYPE_2D,
	VK_IMAGE_TYPE_1D,
	VK_IMAGE_TYPE_2D,
	VK_IMAGE_TYPE_2D,
};

static const VkSampleCountFlagBits RD_TO_VK_SAMPLE_COUNT[RDD::TEXTURE_SAMPLES_MAX] = {
	VK_SAMPLE_COUNT_1_BIT,
	VK_SAMPLE_COUNT_2_BIT,
	VK_SAMPLE_COUNT_4_BIT,
	VK_SAMPLE_COUNT_8_BIT,
	VK_SAMPLE_COUNT_16_BIT,
	VK_SAMPLE_COUNT_32_BIT,
	VK_SAMPLE_COUNT_64_BIT,
};

// RDD::TextureType == VkImageViewType.
static_assert(ENUM_MEMBERS_EQUAL(RDD::TEXTURE_TYPE_1D, VK_IMAGE_VIEW_TYPE_1D));
static_assert(ENUM_MEMBERS_EQUAL(RDD::TEXTURE_TYPE_2D, VK_IMAGE_VIEW_TYPE_2D));
static_assert(ENUM_MEMBERS_EQUAL(RDD::TEXTURE_TYPE_3D, VK_IMAGE_VIEW_TYPE_3D));
static_assert(ENUM_MEMBERS_EQUAL(RDD::TEXTURE_TYPE_CUBE, VK_IMAGE_VIEW_TYPE_CUBE));
static_assert(ENUM_MEMBERS_EQUAL(RDD::TEXTURE_TYPE_1D_ARRAY, VK_IMAGE_VIEW_TYPE_1D_ARRAY));
static_assert(ENUM_MEMBERS_EQUAL(RDD::TEXTURE_TYPE_2D_ARRAY, VK_IMAGE_VIEW_TYPE_2D_ARRAY));
static_assert(ENUM_MEMBERS_EQUAL(RDD::TEXTURE_TYPE_CUBE_ARRAY, VK_IMAGE_VIEW_TYPE_CUBE_ARRAY));

// RDD::TextureSwizzle == VkComponentSwizzle.
static_assert(ENUM_MEMBERS_EQUAL(RDD::TEXTURE_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY));
static_assert(ENUM_MEMBERS_EQUAL(RDD::TEXTURE_SWIZZLE_ZERO, VK_COMPONENT_SWIZZLE_ZERO));
static_assert(ENUM_MEMBERS_EQUAL(RDD::TEXTURE_SWIZZLE_ONE, VK_COMPONENT_SWIZZLE_ONE));
static_assert(ENUM_MEMBERS_EQUAL(RDD::TEXTURE_SWIZZLE_R, VK_COMPONENT_SWIZZLE_R));
static_assert(ENUM_MEMBERS_EQUAL(RDD::TEXTURE_SWIZZLE_G, VK_COMPONENT_SWIZZLE_G));
static_assert(ENUM_MEMBERS_EQUAL(RDD::TEXTURE_SWIZZLE_B, VK_COMPONENT_SWIZZLE_B));
static_assert(ENUM_MEMBERS_EQUAL(RDD::TEXTURE_SWIZZLE_A, VK_COMPONENT_SWIZZLE_A));

// RDD::TextureAspectBits == VkImageAspectFlagBits.
static_assert(ENUM_MEMBERS_EQUAL(RDD::TEXTURE_ASPECT_COLOR_BIT, VK_IMAGE_ASPECT_COLOR_BIT));
static_assert(ENUM_MEMBERS_EQUAL(RDD::TEXTURE_ASPECT_DEPTH_BIT, VK_IMAGE_ASPECT_DEPTH_BIT));
static_assert(ENUM_MEMBERS_EQUAL(RDD::TEXTURE_ASPECT_STENCIL_BIT, VK_IMAGE_ASPECT_STENCIL_BIT));

VkSampleCountFlagBits RenderingDeviceDriverVulkan::_ensure_supported_sample_count(TextureSamples p_requested_sample_count) {
	VkSampleCountFlags sample_count_flags = (physical_device_properties.limits.framebufferColorSampleCounts & physical_device_properties.limits.framebufferDepthSampleCounts);

	if ((sample_count_flags & RD_TO_VK_SAMPLE_COUNT[p_requested_sample_count])) {
		// The requested sample count is supported.
		return RD_TO_VK_SAMPLE_COUNT[p_requested_sample_count];
	} else {
		// Find the closest lower supported sample count.
		VkSampleCountFlagBits sample_count = RD_TO_VK_SAMPLE_COUNT[p_requested_sample_count];
		while (sample_count > VK_SAMPLE_COUNT_1_BIT) {
			if (sample_count_flags & sample_count) {
				return sample_count;
			}
			sample_count = (VkSampleCountFlagBits)(sample_count >> 1);
		}
	}
	return VK_SAMPLE_COUNT_1_BIT;
}

RDD::TextureID RenderingDeviceDriverVulkan::texture_create(const TextureFormat &p_format, const TextureView &p_view) {
	VkImageCreateInfo create_info = {};
	create_info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;

	if (p_format.shareable_formats.size()) {
		create_info.flags |= VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT;

		if (enabled_device_extension_names.has(VK_KHR_IMAGE_FORMAT_LIST_EXTENSION_NAME)) {
			VkFormat *vk_allowed_formats = ALLOCA_ARRAY(VkFormat, p_format.shareable_formats.size());
			for (int i = 0; i < p_format.shareable_formats.size(); i++) {
				vk_allowed_formats[i] = RD_TO_VK_FORMAT[p_format.shareable_formats[i]];
			}

			VkImageFormatListCreateInfoKHR *format_list_create_info = ALLOCA_SINGLE(VkImageFormatListCreateInfoKHR);
			*format_list_create_info = {};
			format_list_create_info->sType = VK_STRUCTURE_TYPE_IMAGE_FORMAT_LIST_CREATE_INFO_KHR;
			format_list_create_info->viewFormatCount = p_format.shareable_formats.size();
			format_list_create_info->pViewFormats = vk_allowed_formats;

			create_info.pNext = format_list_create_info;
		}
	}

	if (p_format.texture_type == TEXTURE_TYPE_CUBE || p_format.texture_type == TEXTURE_TYPE_CUBE_ARRAY) {
		create_info.flags |= VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT;
	}
	/*if (p_format.texture_type == TEXTURE_TYPE_2D || p_format.texture_type == TEXTURE_TYPE_2D_ARRAY) {
		create_info.flags |= VK_IMAGE_CREATE_2D_ARRAY_COMPATIBLE_BIT;
	}*/

	bool use_subsampled_images = VulkanHooks::get_singleton() && VulkanHooks::get_singleton()->use_subsampled_images();
	if (fdm_capabilities.attachment_supported && use_subsampled_images && p_format.is_subsampled && (p_format.usage_bits & (TEXTURE_USAGE_COLOR_ATTACHMENT_BIT | TEXTURE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | TEXTURE_USAGE_INPUT_ATTACHMENT_BIT | TEXTURE_USAGE_DEPTH_RESOLVE_ATTACHMENT_BIT))) {
		create_info.flags |= VK_IMAGE_CREATE_SUBSAMPLED_BIT_EXT;
	}

	if (fdm_capabilities.offset_supported && (p_format.usage_bits & (TEXTURE_USAGE_COLOR_ATTACHMENT_BIT | TEXTURE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | TEXTURE_USAGE_INPUT_ATTACHMENT_BIT | TEXTURE_USAGE_DEPTH_RESOLVE_ATTACHMENT_BIT | TEXTURE_USAGE_VRS_ATTACHMENT_BIT))) {
		create_info.flags |= VK_IMAGE_CREATE_FRAGMENT_DENSITY_MAP_OFFSET_BIT_QCOM;
	}

	create_info.imageType = RD_TEX_TYPE_TO_VK_IMG_TYPE[p_format.texture_type];

	create_info.format = RD_TO_VK_FORMAT[p_format.format];

	create_info.extent.width = p_format.width;
	create_info.extent.height = p_format.height;
	create_info.extent.depth = p_format.depth;

	create_info.mipLevels = p_format.mipmaps;
	create_info.arrayLayers = p_format.array_layers;

	create_info.samples = _ensure_supported_sample_count(p_format.samples);
	create_info.tiling = (p_format.usage_bits & TEXTURE_USAGE_CPU_READ_BIT) ? VK_IMAGE_TILING_LINEAR : VK_IMAGE_TILING_OPTIMAL;

	// Usage.
	if ((p_format.usage_bits & TEXTURE_USAGE_SAMPLING_BIT)) {
		create_info.usage |= VK_IMAGE_USAGE_SAMPLED_BIT;
	}
	if ((p_format.usage_bits & TEXTURE_USAGE_STORAGE_BIT)) {
		create_info.usage |= VK_IMAGE_USAGE_STORAGE_BIT;
	}
	if ((p_format.usage_bits & TEXTURE_USAGE_COLOR_ATTACHMENT_BIT)) {
		create_info.usage |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
	}
	if ((p_format.usage_bits & (TEXTURE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | TEXTURE_USAGE_DEPTH_RESOLVE_ATTACHMENT_BIT))) {
		create_info.usage |= VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
	}
	if ((p_format.usage_bits & TEXTURE_USAGE_INPUT_ATTACHMENT_BIT)) {
		create_info.usage |= VK_IMAGE_USAGE_INPUT_ATTACHMENT_BIT;
	}
	if ((p_format.usage_bits & TEXTURE_USAGE_VRS_ATTACHMENT_BIT) && (p_format.usage_bits & TEXTURE_USAGE_VRS_FRAGMENT_SHADING_RATE_BIT)) {
		create_info.usage |= VK_IMAGE_USAGE_FRAGMENT_SHADING_RATE_ATTACHMENT_BIT_KHR;
	}
	if ((p_format.usage_bits & TEXTURE_USAGE_VRS_ATTACHMENT_BIT) && (p_format.usage_bits & TEXTURE_USAGE_VRS_FRAGMENT_DENSITY_MAP_BIT)) {
		create_info.usage |= VK_IMAGE_USAGE_FRAGMENT_DENSITY_MAP_BIT_EXT;
	}
	if ((p_format.usage_bits & TEXTURE_USAGE_CAN_UPDATE_BIT)) {
		create_info.usage |= VK_IMAGE_USAGE_TRANSFER_DST_BIT;
	}
	if ((p_format.usage_bits & TEXTURE_USAGE_CAN_COPY_FROM_BIT)) {
		create_info.usage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
	}
	if ((p_format.usage_bits & TEXTURE_USAGE_CAN_COPY_TO_BIT)) {
		create_info.usage |= VK_IMAGE_USAGE_TRANSFER_DST_BIT;
	}

	if (texture_sharing_queue_family_indices.size() > 1) {
		// Used by the async compute queue's family as well (RenderingDevice async compute, async-sky.md).
		create_info.sharingMode = VK_SHARING_MODE_CONCURRENT;
		create_info.queueFamilyIndexCount = texture_sharing_queue_family_indices.size();
		create_info.pQueueFamilyIndices = texture_sharing_queue_family_indices.ptr();
	} else {
		create_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
	}
	create_info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;

	// Allocate memory.

	uint32_t width = 0, height = 0;
	uint32_t image_size = get_image_format_required_size(p_format.format, p_format.width, p_format.height, p_format.depth, p_format.mipmaps, &width, &height);

	VmaAllocationCreateInfo alloc_create_info = {};
	alloc_create_info.flags = (p_format.usage_bits & TEXTURE_USAGE_CPU_READ_BIT) ? VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT : 0;
	// Of a dedicated allocation, which drivers ask for with render targets: the frame writes those, so they stay longest.
	alloc_create_info.priority = (p_format.usage_bits & (TEXTURE_USAGE_COLOR_ATTACHMENT_BIT | TEXTURE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | TEXTURE_USAGE_STORAGE_BIT)) ? 1.0f : 0.5f;

	if (p_format.usage_bits & TEXTURE_USAGE_TRANSIENT_BIT) {
		uint32_t memory_type_index = 0;
		VmaAllocationCreateInfo lazy_memory_requirements = alloc_create_info;
		lazy_memory_requirements.usage = VMA_MEMORY_USAGE_GPU_LAZILY_ALLOCATED;
		VkResult result = vmaFindMemoryTypeIndex(allocator, UINT32_MAX, &lazy_memory_requirements, &memory_type_index);
		if (VK_SUCCESS == result) {
			alloc_create_info = lazy_memory_requirements;
			create_info.usage |= VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT;
			// VUID-VkImageCreateInfo-usage-00963 :
			// If usage includes VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT,
			// then bits other than VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,
			// and VK_IMAGE_USAGE_INPUT_ATTACHMENT_BIT must not be set.
			create_info.usage &= (VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_INPUT_ATTACHMENT_BIT);
		} else {
			alloc_create_info.preferredFlags = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
		}
	} else if (p_format.usage_bits & TEXTURE_USAGE_CPU_READ_BIT) {
		alloc_create_info.preferredFlags = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT;
	} else {
		alloc_create_info.preferredFlags = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
	}

	const uint64_t memory_size = uint64_t(image_size) * create_info.arrayLayers * create_info.samples;
	if (p_format.usage_bits & TEXTURE_USAGE_TRANSIENT_BIT) {
		// Often no memory at all: left to the allocator.
	} else if (memory_size <= OWN_MEMORY_MIN_SIZE && (create_info.usage & (VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_STORAGE_BIT))) {
		// Left to the allocator too: drivers ask for memory of its own for what the GPU draws or writes to, which VMA
		// passes over in a pool of fixed blocks. These images are few, and don't come and go with the camera.
	} else if (memory_size <= OWN_MEMORY_MIN_SIZE) {
		uint32_t mem_type_index = 0;
		vmaFindMemoryTypeIndexForImageInfo(allocator, &create_info, &alloc_create_info, &mem_type_index);
		alloc_create_info.pool = _find_or_create_memory_pool(memory_size <= SMALL_ALLOCATION_MAX_SIZE ? MEMORY_POOL_SMALL : MEMORY_POOL_MEDIUM, mem_type_index);
	} else if (_can_have_own_memory()) {
		alloc_create_info.flags |= VMA_ALLOCATION_CREATE_DEDICATED_MEMORY_BIT;
	}

	// Create.

	VkImage vk_image = VK_NULL_HANDLE;
	VmaAllocation allocation = nullptr;
	VmaAllocationInfo alloc_info = {};

	if (!Engine::get_singleton()->is_extra_gpu_memory_tracking_enabled()) {
		alloc_create_info.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
		VkResult err = VK_SUCCESS;
		do {
			err = vmaCreateImage(allocator, &create_info, &alloc_create_info, &vk_image, &allocation, &alloc_info);
		} while (_allocate_anywhere(err, alloc_create_info));
		ERR_FAIL_COND_V_MSG(err, TextureID(), vformat("Couldn't create Vulkan image in memory for use with extra GPU memory tracking (VkResult error %d).", err));
	} else {
		VkResult err = vkCreateImage(vk_device, &create_info, VKC::get_allocation_callbacks(VK_OBJECT_TYPE_IMAGE), &vk_image);
		ERR_FAIL_COND_V_MSG(err, TextureID(), vformat("Couldn't create Vulkan image (VkResult error %d).", err));
		do {
			err = vmaAllocateMemoryForImage(allocator, vk_image, &alloc_create_info, &allocation, &alloc_info);
		} while (_allocate_anywhere(err, alloc_create_info));
		ERR_FAIL_COND_V_MSG(err, TextureID(), vformat("Couldn't allocate memory for Vulkan image (VkResult error %d).", err));
		err = vmaBindImageMemory2(allocator, allocation, 0, vk_image, nullptr);
		ERR_FAIL_COND_V_MSG(err, TextureID(), vformat("Couldn't bind memory to Vulkan image (VkResult error %d).", err));
	}

	// Create view.

	VkImageViewCreateInfo image_view_create_info = {};
	image_view_create_info.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
	image_view_create_info.image = vk_image;
	image_view_create_info.viewType = (VkImageViewType)p_format.texture_type;
	image_view_create_info.format = RD_TO_VK_FORMAT[p_view.format];
	image_view_create_info.components.r = (VkComponentSwizzle)p_view.swizzle_r;
	image_view_create_info.components.g = (VkComponentSwizzle)p_view.swizzle_g;
	image_view_create_info.components.b = (VkComponentSwizzle)p_view.swizzle_b;
	image_view_create_info.components.a = (VkComponentSwizzle)p_view.swizzle_a;
	image_view_create_info.subresourceRange.levelCount = create_info.mipLevels;
	image_view_create_info.subresourceRange.layerCount = create_info.arrayLayers;
	if ((p_format.usage_bits & (TEXTURE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | TEXTURE_USAGE_DEPTH_RESOLVE_ATTACHMENT_BIT))) {
		image_view_create_info.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
	} else {
		image_view_create_info.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
	}

	VkImageViewASTCDecodeModeEXT decode_mode;
	if (enabled_device_extension_names.has(VK_EXT_ASTC_DECODE_MODE_EXTENSION_NAME)) {
		if (image_view_create_info.format >= VK_FORMAT_ASTC_4x4_UNORM_BLOCK && image_view_create_info.format <= VK_FORMAT_ASTC_12x12_SRGB_BLOCK) {
			decode_mode.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_ASTC_DECODE_MODE_EXT;
			decode_mode.pNext = nullptr;
			decode_mode.decodeMode = VK_FORMAT_R8G8B8A8_UNORM;
			image_view_create_info.pNext = &decode_mode;
		}
	}

	VkImageView vk_image_view = VK_NULL_HANDLE;
	VkResult err = vkCreateImageView(vk_device, &image_view_create_info, VKC::get_allocation_callbacks(VK_OBJECT_TYPE_IMAGE_VIEW), &vk_image_view);
	if (err) {
		if (!Engine::get_singleton()->is_extra_gpu_memory_tracking_enabled()) {
			vmaDestroyImage(allocator, vk_image, allocation);
		} else {
			vkDestroyImage(vk_device, vk_image, VKC::get_allocation_callbacks(VK_OBJECT_TYPE_IMAGE));
			vmaFreeMemory(allocator, allocation);
		}

		ERR_FAIL_COND_V_MSG(err, TextureID(), vformat("Couldn't create Vulkan image view (VkResult error %d).", err));
	}

	// Bookkeep.

	TextureInfo *tex_info = VersatileResource::allocate<TextureInfo>(resources_allocator);
	tex_info->vk_image = vk_image;
	tex_info->vk_view = vk_image_view;
	tex_info->rd_format = p_format.format;
	tex_info->vk_create_info = create_info;
	tex_info->vk_view_create_info = image_view_create_info;
	tex_info->allocation.handle = allocation;
	tex_info->is_subsampled = (create_info.flags & VK_IMAGE_CREATE_SUBSAMPLED_BIT_EXT) != 0;
#ifdef DEBUG_ENABLED
	tex_info->transient = (p_format.usage_bits & TEXTURE_USAGE_TRANSIENT_BIT) != 0;
#endif
	vmaGetAllocationInfo(allocator, tex_info->allocation.handle, &tex_info->allocation.info);

#if PRINT_NATIVE_COMMANDS
	print_line(vformat("vkCreateImageView: 0x%uX for 0x%uX", uint64_t(vk_image_view), uint64_t(vk_image)));
#endif

	return TextureID(tex_info);
}

RDD::TextureID RenderingDeviceDriverVulkan::texture_create_from_extension(uint64_t p_native_texture, TextureType p_type, DataFormat p_format, uint32_t p_array_layers, bool p_depth_stencil, uint32_t p_mipmaps) {
	VkImage vk_image = (VkImage)p_native_texture;

	// We only need to create a view into the already existing natively-provided texture.

	VkImageViewCreateInfo image_view_create_info = {};
	image_view_create_info.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
	image_view_create_info.image = vk_image;
	image_view_create_info.viewType = (VkImageViewType)p_type;
	image_view_create_info.format = RD_TO_VK_FORMAT[p_format];
	image_view_create_info.components.r = VK_COMPONENT_SWIZZLE_R;
	image_view_create_info.components.g = VK_COMPONENT_SWIZZLE_G;
	image_view_create_info.components.b = VK_COMPONENT_SWIZZLE_B;
	image_view_create_info.components.a = VK_COMPONENT_SWIZZLE_A;
	image_view_create_info.subresourceRange.baseMipLevel = 0;
	image_view_create_info.subresourceRange.levelCount = p_mipmaps;
	image_view_create_info.subresourceRange.layerCount = p_array_layers;
	image_view_create_info.subresourceRange.aspectMask = p_depth_stencil ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT;

	VkImageView vk_image_view = VK_NULL_HANDLE;
	VkResult err = vkCreateImageView(vk_device, &image_view_create_info, VKC::get_allocation_callbacks(VK_OBJECT_TYPE_IMAGE_VIEW), &vk_image_view);
	if (err) {
		ERR_FAIL_COND_V_MSG(err, TextureID(), vformat("Couldn't create Vulkan image view for extension texture (VkResult error %d).", err));
	}

	// Bookkeep.

	TextureInfo *tex_info = VersatileResource::allocate<TextureInfo>(resources_allocator);
	tex_info->vk_view = vk_image_view;
	tex_info->rd_format = p_format;
	tex_info->vk_view_create_info = image_view_create_info;
#ifdef DEBUG_ENABLED
	tex_info->created_from_extension = true;
#endif
	return TextureID(tex_info);
}

RDD::TextureID RenderingDeviceDriverVulkan::texture_create_shared(TextureID p_original_texture, const TextureView &p_view) {
	const TextureInfo *owner_tex_info = (const TextureInfo *)p_original_texture.id;
#ifdef DEBUG_ENABLED
	ERR_FAIL_COND_V(!owner_tex_info->allocation.handle && !owner_tex_info->created_from_extension, TextureID());
#endif
	VkImageViewCreateInfo image_view_create_info = owner_tex_info->vk_view_create_info;
	image_view_create_info.format = RD_TO_VK_FORMAT[p_view.format];
	image_view_create_info.components.r = (VkComponentSwizzle)p_view.swizzle_r;
	image_view_create_info.components.g = (VkComponentSwizzle)p_view.swizzle_g;
	image_view_create_info.components.b = (VkComponentSwizzle)p_view.swizzle_b;
	image_view_create_info.components.a = (VkComponentSwizzle)p_view.swizzle_a;

	if (enabled_device_extension_names.has(VK_KHR_MAINTENANCE_2_EXTENSION_NAME)) {
		// May need to make VK_KHR_maintenance2 mandatory and thus has Vulkan 1.1 be our minimum supported version
		// if we require setting this information. Vulkan 1.0 may simply not care.
		if (image_view_create_info.format != owner_tex_info->vk_view_create_info.format) {
			VkImageViewUsageCreateInfo *usage_info = ALLOCA_SINGLE(VkImageViewUsageCreateInfo);
			*usage_info = {};
			usage_info->sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_USAGE_CREATE_INFO;
			usage_info->usage = owner_tex_info->vk_create_info.usage;

			// Certain features may not be available for the format of the view.
			{
				VkFormatProperties properties = {};
				vkGetPhysicalDeviceFormatProperties(physical_device, RD_TO_VK_FORMAT[p_view.format], &properties);
				const VkFormatFeatureFlags &supported_flags = owner_tex_info->vk_create_info.tiling == VK_IMAGE_TILING_LINEAR ? properties.linearTilingFeatures : properties.optimalTilingFeatures;
				if ((usage_info->usage & VK_IMAGE_USAGE_STORAGE_BIT) && !(supported_flags & VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT)) {
					usage_info->usage &= ~uint32_t(VK_IMAGE_USAGE_STORAGE_BIT);
				}
				if ((usage_info->usage & VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT) && !(supported_flags & VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT)) {
					usage_info->usage &= ~uint32_t(VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT);
				}
			}

			image_view_create_info.pNext = usage_info;
		}
	}

	VkImageView new_vk_image_view = VK_NULL_HANDLE;
	VkResult err = vkCreateImageView(vk_device, &image_view_create_info, VKC::get_allocation_callbacks(VK_OBJECT_TYPE_IMAGE_VIEW), &new_vk_image_view);
	ERR_FAIL_COND_V_MSG(err, TextureID(), vformat("Couldn't create Vulkan image view for shared texture (VkResult error %d).", err));

	// Bookkeep.

	TextureInfo *tex_info = VersatileResource::allocate<TextureInfo>(resources_allocator);
	*tex_info = *owner_tex_info;
	tex_info->vk_view = new_vk_image_view;
	tex_info->vk_view_create_info = image_view_create_info;
	tex_info->allocation = {};

#if PRINT_NATIVE_COMMANDS
	print_line(vformat("vkCreateImageView: 0x%uX for 0x%uX", uint64_t(new_vk_image_view), uint64_t(owner_tex_info->vk_view_create_info.image)));
#endif

	return TextureID(tex_info);
}

RDD::TextureID RenderingDeviceDriverVulkan::texture_create_shared_from_slice(TextureID p_original_texture, const TextureView &p_view, TextureSliceType p_slice_type, uint32_t p_layer, uint32_t p_layers, uint32_t p_mipmap, uint32_t p_mipmaps) {
	const TextureInfo *owner_tex_info = (const TextureInfo *)p_original_texture.id;
#ifdef DEBUG_ENABLED
	ERR_FAIL_COND_V(!owner_tex_info->allocation.handle && !owner_tex_info->created_from_extension, TextureID());
#endif

	VkImageViewCreateInfo image_view_create_info = owner_tex_info->vk_view_create_info;
	switch (p_slice_type) {
		case TEXTURE_SLICE_2D: {
			image_view_create_info.viewType = VK_IMAGE_VIEW_TYPE_2D;
		} break;
		case TEXTURE_SLICE_3D: {
			image_view_create_info.viewType = VK_IMAGE_VIEW_TYPE_3D;
		} break;
		case TEXTURE_SLICE_CUBEMAP: {
			image_view_create_info.viewType = VK_IMAGE_VIEW_TYPE_CUBE;
		} break;
		case TEXTURE_SLICE_2D_ARRAY: {
			image_view_create_info.viewType = VK_IMAGE_VIEW_TYPE_2D_ARRAY;
		} break;
		default: {
			return TextureID(nullptr);
		}
	}
	image_view_create_info.format = RD_TO_VK_FORMAT[p_view.format];
	image_view_create_info.components.r = (VkComponentSwizzle)p_view.swizzle_r;
	image_view_create_info.components.g = (VkComponentSwizzle)p_view.swizzle_g;
	image_view_create_info.components.b = (VkComponentSwizzle)p_view.swizzle_b;
	image_view_create_info.components.a = (VkComponentSwizzle)p_view.swizzle_a;
	image_view_create_info.subresourceRange.baseMipLevel = p_mipmap;
	image_view_create_info.subresourceRange.levelCount = p_mipmaps;
	image_view_create_info.subresourceRange.baseArrayLayer = p_layer;
	image_view_create_info.subresourceRange.layerCount = p_layers;

	VkImageView new_vk_image_view = VK_NULL_HANDLE;
	VkResult err = vkCreateImageView(vk_device, &image_view_create_info, VKC::get_allocation_callbacks(VK_OBJECT_TYPE_IMAGE_VIEW), &new_vk_image_view);
	ERR_FAIL_COND_V_MSG(err, TextureID(), vformat("Couldn't create Vulkan image view for shared texture from slice (VkResult error %d).", err));

	// Bookkeep.

	TextureInfo *tex_info = VersatileResource::allocate<TextureInfo>(resources_allocator);
	*tex_info = *owner_tex_info;
	tex_info->vk_view = new_vk_image_view;
	tex_info->vk_view_create_info = image_view_create_info;
	tex_info->allocation = {};

#if PRINT_NATIVE_COMMANDS
	print_line(vformat("vkCreateImageView: 0x%uX for 0x%uX (%d %d %d %d)", uint64_t(new_vk_image_view), uint64_t(owner_tex_info->vk_view_create_info.image), p_mipmap, p_mipmaps, p_layer, p_layers));
#endif

	return TextureID(tex_info);
}

void RenderingDeviceDriverVulkan::texture_free(TextureID p_texture) {
	TextureInfo *tex_info = (TextureInfo *)p_texture.id;
	vkDestroyImageView(vk_device, tex_info->vk_view, VKC::get_allocation_callbacks(VK_OBJECT_TYPE_IMAGE_VIEW));
	if (tex_info->allocation.handle) {
		if (!Engine::get_singleton()->is_extra_gpu_memory_tracking_enabled()) {
			vmaDestroyImage(allocator, tex_info->vk_view_create_info.image, tex_info->allocation.handle);
		} else {
			vkDestroyImage(vk_device, tex_info->vk_image, VKC::get_allocation_callbacks(VK_OBJECT_TYPE_BUFFER));
			vmaFreeMemory(allocator, tex_info->allocation.handle);
		}
	}
	VersatileResource::free(resources_allocator, tex_info);
}

uint64_t RenderingDeviceDriverVulkan::texture_get_allocation_size(TextureID p_texture) {
	const TextureInfo *tex_info = (const TextureInfo *)p_texture.id;
	return tex_info->allocation.info.size;
}

void RenderingDeviceDriverVulkan::texture_get_copyable_layout(TextureID p_texture, const TextureSubresource &p_subresource, TextureCopyableLayout *r_layout) {
	const TextureInfo *tex_info = (const TextureInfo *)p_texture.id;

	uint32_t w = MAX(1u, tex_info->vk_create_info.extent.width >> p_subresource.mipmap);
	uint32_t h = MAX(1u, tex_info->vk_create_info.extent.height >> p_subresource.mipmap);
	uint32_t d = MAX(1u, tex_info->vk_create_info.extent.depth >> p_subresource.mipmap);

	uint32_t bw = 0, bh = 0;
	get_compressed_image_format_block_dimensions(tex_info->rd_format, bw, bh);

	uint32_t sbw = 0, sbh = 0;
	*r_layout = {};
	r_layout->size = get_image_format_required_size(tex_info->rd_format, w, h, d, 1, &sbw, &sbh);
	r_layout->row_pitch = r_layout->size / ((sbh / bh) * d);
}

Vector<uint8_t> RenderingDeviceDriverVulkan::texture_get_data(TextureID p_texture, uint32_t p_layer) {
	const TextureInfo *tex = (const TextureInfo *)p_texture.id;

	DataFormat tex_format = tex->rd_format;
	uint32_t tex_width = tex->vk_create_info.extent.width;
	uint32_t tex_height = tex->vk_create_info.extent.height;
	uint32_t tex_depth = tex->vk_create_info.extent.depth;
	uint32_t tex_mipmaps = tex->vk_create_info.mipLevels;

	uint32_t width, height, depth;
	uint32_t tight_mip_size = get_image_format_required_size(tex_format, tex_width, tex_height, tex_depth, tex_mipmaps, &width, &height, &depth);

	Vector<uint8_t> image_data;
	image_data.resize(tight_mip_size);

	uint32_t blockw, blockh;
	get_compressed_image_format_block_dimensions(tex_format, blockw, blockh);
	uint32_t block_size = get_compressed_image_format_block_byte_size(tex_format);
	uint32_t pixel_size = get_image_format_pixel_size(tex_format);

	void *data_ptr = nullptr;
	VkResult err = vmaMapMemory(allocator, tex->allocation.handle, &data_ptr);
	ERR_FAIL_COND_V_MSG(err, Vector<uint8_t>(), vformat("Couldn't map Vulkan memory for texture (VkResult error %d).", err));

	{
		uint8_t *w = image_data.ptrw();

		uint32_t mipmap_offset = 0;
		for (uint32_t mm_i = 0; mm_i < tex_mipmaps; mm_i++) {
			uint32_t image_total = get_image_format_required_size(tex_format, tex_width, tex_height, tex_depth, mm_i + 1, &width, &height, &depth);

			uint8_t *write_ptr_mipmap = w + mipmap_offset;
			tight_mip_size = image_total - mipmap_offset;

			VkImageSubresource vk_subres = {};
			vk_subres.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
			vk_subres.arrayLayer = p_layer;
			vk_subres.mipLevel = mm_i;

			VkSubresourceLayout vk_layout = {};
			vkGetImageSubresourceLayout(vk_device, tex->vk_view_create_info.image, &vk_subres, &vk_layout);

			for (uint32_t z = 0; z < depth; z++) {
				uint8_t *write_ptr = write_ptr_mipmap + z * tight_mip_size / depth;
				const uint8_t *slice_read_ptr = (uint8_t *)data_ptr + vk_layout.offset + z * vk_layout.depthPitch;

				if (block_size > 1) {
					// Compressed.
					uint32_t line_width = (block_size * (width / blockw));
					for (uint32_t y = 0; y < height / blockh; y++) {
						const uint8_t *rptr = slice_read_ptr + y * vk_layout.rowPitch;
						uint8_t *wptr = write_ptr + y * line_width;

						memcpy(wptr, rptr, line_width);
					}
				} else {
					// Uncompressed.
					for (uint32_t y = 0; y < height; y++) {
						const uint8_t *rptr = slice_read_ptr + y * vk_layout.rowPitch;
						uint8_t *wptr = write_ptr + y * pixel_size * width;
						memcpy(wptr, rptr, (uint64_t)pixel_size * width);
					}
				}
			}

			mipmap_offset = image_total;
		}
	}

	vmaUnmapMemory(allocator, tex->allocation.handle);

	return image_data;
}

BitField<RDD::TextureUsageBits> RenderingDeviceDriverVulkan::texture_get_usages_supported_by_format(DataFormat p_format, bool p_cpu_readable) {
	if (p_format >= DATA_FORMAT_ASTC_4x4_SFLOAT_BLOCK && p_format <= DATA_FORMAT_ASTC_12x12_SFLOAT_BLOCK && !enabled_device_extension_names.has(VK_EXT_TEXTURE_COMPRESSION_ASTC_HDR_EXTENSION_NAME)) {
		// Formats that were introduced later with extensions must not reach vkGetPhysicalDeviceFormatProperties if the extension isn't available. This means it's not supported.
		return 0;
	}
	VkFormatProperties properties = {};
	vkGetPhysicalDeviceFormatProperties(physical_device, RD_TO_VK_FORMAT[p_format], &properties);

	const VkFormatFeatureFlags &flags = p_cpu_readable ? properties.linearTilingFeatures : properties.optimalTilingFeatures;

	// Everything supported by default makes an all-or-nothing check easier for the caller.
	BitField<RDD::TextureUsageBits> supported = INT64_MAX;

	if (!(flags & VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT)) {
		supported.clear_flag(TEXTURE_USAGE_SAMPLING_BIT);
	}
	if (!(flags & VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT)) {
		supported.clear_flag(TEXTURE_USAGE_COLOR_ATTACHMENT_BIT);
	}
	if (!(flags & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT)) {
		supported.clear_flag(TEXTURE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT);
		supported.clear_flag(TEXTURE_USAGE_DEPTH_RESOLVE_ATTACHMENT_BIT);
	}
	if (!(flags & VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT)) {
		supported.clear_flag(TEXTURE_USAGE_STORAGE_BIT);
	}
	if (!(flags & VK_FORMAT_FEATURE_STORAGE_IMAGE_ATOMIC_BIT)) {
		supported.clear_flag(TEXTURE_USAGE_STORAGE_ATOMIC_BIT);
	}
	if (p_format != DATA_FORMAT_R8_UINT && p_format != DATA_FORMAT_R8G8_UNORM) {
		supported.clear_flag(TEXTURE_USAGE_VRS_ATTACHMENT_BIT);
	}

	return supported;
}

bool RenderingDeviceDriverVulkan::texture_can_make_shared_with_format(TextureID p_texture, DataFormat p_format, bool &r_raw_reinterpretation) {
	r_raw_reinterpretation = false;
	return true;
}

/*****************/
/**** SAMPLER ****/
/*****************/

// RDD::SamplerRepeatMode == VkSamplerAddressMode.
static_assert(ENUM_MEMBERS_EQUAL(RDD::SAMPLER_REPEAT_MODE_REPEAT, VK_SAMPLER_ADDRESS_MODE_REPEAT));
static_assert(ENUM_MEMBERS_EQUAL(RDD::SAMPLER_REPEAT_MODE_MIRRORED_REPEAT, VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT));
static_assert(ENUM_MEMBERS_EQUAL(RDD::SAMPLER_REPEAT_MODE_CLAMP_TO_EDGE, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE));
static_assert(ENUM_MEMBERS_EQUAL(RDD::SAMPLER_REPEAT_MODE_CLAMP_TO_BORDER, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER));
static_assert(ENUM_MEMBERS_EQUAL(RDD::SAMPLER_REPEAT_MODE_MIRROR_CLAMP_TO_EDGE, VK_SAMPLER_ADDRESS_MODE_MIRROR_CLAMP_TO_EDGE));

// RDD::SamplerBorderColor == VkBorderColor.
static_assert(ENUM_MEMBERS_EQUAL(RDD::SAMPLER_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK, VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK));
static_assert(ENUM_MEMBERS_EQUAL(RDD::SAMPLER_BORDER_COLOR_INT_TRANSPARENT_BLACK, VK_BORDER_COLOR_INT_TRANSPARENT_BLACK));
static_assert(ENUM_MEMBERS_EQUAL(RDD::SAMPLER_BORDER_COLOR_FLOAT_OPAQUE_BLACK, VK_BORDER_COLOR_FLOAT_OPAQUE_BLACK));
static_assert(ENUM_MEMBERS_EQUAL(RDD::SAMPLER_BORDER_COLOR_INT_OPAQUE_BLACK, VK_BORDER_COLOR_INT_OPAQUE_BLACK));
static_assert(ENUM_MEMBERS_EQUAL(RDD::SAMPLER_BORDER_COLOR_FLOAT_OPAQUE_WHITE, VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE));
static_assert(ENUM_MEMBERS_EQUAL(RDD::SAMPLER_BORDER_COLOR_INT_OPAQUE_WHITE, VK_BORDER_COLOR_INT_OPAQUE_WHITE));

RDD::SamplerID RenderingDeviceDriverVulkan::sampler_create(const SamplerState &p_state) {
	VkSamplerCreateInfo sampler_create_info = {};
	sampler_create_info.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
	sampler_create_info.pNext = nullptr;
	sampler_create_info.flags = 0;
	sampler_create_info.magFilter = p_state.mag_filter == SAMPLER_FILTER_LINEAR ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
	sampler_create_info.minFilter = p_state.min_filter == SAMPLER_FILTER_LINEAR ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
	sampler_create_info.mipmapMode = p_state.mip_filter == SAMPLER_FILTER_LINEAR ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
	sampler_create_info.addressModeU = (VkSamplerAddressMode)p_state.repeat_u;
	sampler_create_info.addressModeV = (VkSamplerAddressMode)p_state.repeat_v;
	sampler_create_info.addressModeW = (VkSamplerAddressMode)p_state.repeat_w;
	sampler_create_info.mipLodBias = p_state.lod_bias;
	sampler_create_info.anisotropyEnable = p_state.use_anisotropy && (physical_device_features.samplerAnisotropy == VK_TRUE);
	sampler_create_info.maxAnisotropy = p_state.anisotropy_max;
	sampler_create_info.compareEnable = p_state.enable_compare;
	sampler_create_info.compareOp = (VkCompareOp)p_state.compare_op;
	sampler_create_info.minLod = p_state.min_lod;
	sampler_create_info.maxLod = p_state.max_lod;
	sampler_create_info.borderColor = (VkBorderColor)p_state.border_color;
	sampler_create_info.unnormalizedCoordinates = p_state.unnormalized_uvw;

	VkSampler vk_sampler = VK_NULL_HANDLE;
	VkResult res = vkCreateSampler(vk_device, &sampler_create_info, VKC::get_allocation_callbacks(VK_OBJECT_TYPE_SAMPLER), &vk_sampler);
	ERR_FAIL_COND_V_MSG(res, SamplerID(), vformat("Couldn't create Vulkan sampler (VkResult error %d).", res));

	return SamplerID(vk_sampler);
}

void RenderingDeviceDriverVulkan::sampler_free(SamplerID p_sampler) {
	vkDestroySampler(vk_device, (VkSampler)p_sampler.id, VKC::get_allocation_callbacks(VK_OBJECT_TYPE_SAMPLER));
}

bool RenderingDeviceDriverVulkan::sampler_is_format_supported_for_filter(DataFormat p_format, SamplerFilter p_filter) {
	switch (p_filter) {
		case SAMPLER_FILTER_NEAREST: {
			return true;
		}
		case SAMPLER_FILTER_LINEAR: {
			VkFormatProperties properties = {};
			vkGetPhysicalDeviceFormatProperties(physical_device, RD_TO_VK_FORMAT[p_format], &properties);
			return (properties.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT);
		}
	}
	return false;
}

/**********************/
/**** VERTEX ARRAY ****/
/**********************/

RDD::VertexFormatID RenderingDeviceDriverVulkan::vertex_format_create(Span<VertexAttribute> p_vertex_attribs, const VertexAttributeBindingsMap &p_vertex_bindings) {
	// Pre-bookkeep.
	VertexFormatInfo *vf_info = VersatileResource::allocate<VertexFormatInfo>(resources_allocator);

	vf_info->vk_bindings.reserve(p_vertex_bindings.size());
	for (const VertexAttributeBindingsMap::KV &E : p_vertex_bindings) {
		const VertexAttributeBinding &binding = E.value;
		VkVertexInputBindingDescription vk_binding = {};
		vk_binding.binding = E.key;
		vk_binding.stride = binding.stride;
		vk_binding.inputRate = binding.frequency == VERTEX_FREQUENCY_INSTANCE ? VK_VERTEX_INPUT_RATE_INSTANCE : VK_VERTEX_INPUT_RATE_VERTEX;
		vf_info->vk_bindings.push_back(vk_binding);
	}
	vf_info->vk_attributes.resize(p_vertex_attribs.size());
	for (uint32_t i = 0; i < p_vertex_attribs.size(); i++) {
		vf_info->vk_attributes[i] = {};
		vf_info->vk_attributes[i].binding = p_vertex_attribs[i].binding;
		vf_info->vk_attributes[i].location = p_vertex_attribs[i].location;
		vf_info->vk_attributes[i].format = RD_TO_VK_FORMAT[p_vertex_attribs[i].format];
		vf_info->vk_attributes[i].offset = p_vertex_attribs[i].offset;
	}

	vf_info->vk_create_info = {};
	vf_info->vk_create_info.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
	vf_info->vk_create_info.vertexBindingDescriptionCount = vf_info->vk_bindings.size();
	vf_info->vk_create_info.pVertexBindingDescriptions = vf_info->vk_bindings.ptr();
	vf_info->vk_create_info.vertexAttributeDescriptionCount = vf_info->vk_attributes.size();
	vf_info->vk_create_info.pVertexAttributeDescriptions = vf_info->vk_attributes.ptr();

	return VertexFormatID(vf_info);
}

void RenderingDeviceDriverVulkan::vertex_format_free(VertexFormatID p_vertex_format) {
	VertexFormatInfo *vf_info = (VertexFormatInfo *)p_vertex_format.id;
	VersatileResource::free(resources_allocator, vf_info);
}

/******************/
/**** BARRIERS ****/
/******************/

// RDD::PipelineStageBits == VkPipelineStageFlagBits.
static_assert(ENUM_MEMBERS_EQUAL(RDD::PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT));
static_assert(ENUM_MEMBERS_EQUAL(RDD::PIPELINE_STAGE_DRAW_INDIRECT_BIT, VK_PIPELINE_STAGE_DRAW_INDIRECT_BIT));
static_assert(ENUM_MEMBERS_EQUAL(RDD::PIPELINE_STAGE_VERTEX_INPUT_BIT, VK_PIPELINE_STAGE_VERTEX_INPUT_BIT));
static_assert(ENUM_MEMBERS_EQUAL(RDD::PIPELINE_STAGE_VERTEX_SHADER_BIT, VK_PIPELINE_STAGE_VERTEX_SHADER_BIT));
static_assert(ENUM_MEMBERS_EQUAL(RDD::PIPELINE_STAGE_TESSELLATION_CONTROL_SHADER_BIT, VK_PIPELINE_STAGE_TESSELLATION_CONTROL_SHADER_BIT));
static_assert(ENUM_MEMBERS_EQUAL(RDD::PIPELINE_STAGE_TESSELLATION_EVALUATION_SHADER_BIT, VK_PIPELINE_STAGE_TESSELLATION_EVALUATION_SHADER_BIT));
static_assert(ENUM_MEMBERS_EQUAL(RDD::PIPELINE_STAGE_GEOMETRY_SHADER_BIT, VK_PIPELINE_STAGE_GEOMETRY_SHADER_BIT));
static_assert(ENUM_MEMBERS_EQUAL(RDD::PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT));
static_assert(ENUM_MEMBERS_EQUAL(RDD::PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT, VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT));
static_assert(ENUM_MEMBERS_EQUAL(RDD::PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT, VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT));
static_assert(ENUM_MEMBERS_EQUAL(RDD::PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT));
static_assert(ENUM_MEMBERS_EQUAL(RDD::PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT));
static_assert(ENUM_MEMBERS_EQUAL(RDD::PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT));
static_assert(ENUM_MEMBERS_EQUAL(RDD::PIPELINE_STAGE_ALL_GRAPHICS_BIT, VK_PIPELINE_STAGE_ALL_GRAPHICS_BIT));
static_assert(ENUM_MEMBERS_EQUAL(RDD::PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT));
static_assert(ENUM_MEMBERS_EQUAL(RDD::PIPELINE_STAGE_FRAGMENT_SHADING_RATE_ATTACHMENT_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADING_RATE_ATTACHMENT_BIT_KHR));
static_assert(ENUM_MEMBERS_EQUAL(RDD::PIPELINE_STAGE_FRAGMENT_DENSITY_PROCESS_BIT, VK_PIPELINE_STAGE_FRAGMENT_DENSITY_PROCESS_BIT_EXT));
static_assert(ENUM_MEMBERS_EQUAL(RDD::PIPELINE_STAGE_RAY_TRACING_SHADER_BIT, VK_PIPELINE_STAGE_RAY_TRACING_SHADER_BIT_KHR));
static_assert(ENUM_MEMBERS_EQUAL(RDD::PIPELINE_STAGE_TASK_SHADER_BIT, VK_PIPELINE_STAGE_TASK_SHADER_BIT_EXT));
static_assert(ENUM_MEMBERS_EQUAL(RDD::PIPELINE_STAGE_MESH_SHADER_BIT, VK_PIPELINE_STAGE_MESH_SHADER_BIT_EXT));
static_assert(ENUM_MEMBERS_EQUAL(RDD::PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT, VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR));

// RDD::BarrierAccessBits == VkAccessFlagBits.
static_assert(ENUM_MEMBERS_EQUAL(RDD::BARRIER_ACCESS_INDIRECT_COMMAND_READ_BIT, VK_ACCESS_INDIRECT_COMMAND_READ_BIT));
static_assert(ENUM_MEMBERS_EQUAL(RDD::BARRIER_ACCESS_INDEX_READ_BIT, VK_ACCESS_INDEX_READ_BIT));
static_assert(ENUM_MEMBERS_EQUAL(RDD::BARRIER_ACCESS_VERTEX_ATTRIBUTE_READ_BIT, VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT));
static_assert(ENUM_MEMBERS_EQUAL(RDD::BARRIER_ACCESS_UNIFORM_READ_BIT, VK_ACCESS_UNIFORM_READ_BIT));
static_assert(ENUM_MEMBERS_EQUAL(RDD::BARRIER_ACCESS_INPUT_ATTACHMENT_READ_BIT, VK_ACCESS_INPUT_ATTACHMENT_READ_BIT));
static_assert(ENUM_MEMBERS_EQUAL(RDD::BARRIER_ACCESS_SHADER_READ_BIT, VK_ACCESS_SHADER_READ_BIT));
static_assert(ENUM_MEMBERS_EQUAL(RDD::BARRIER_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_SHADER_WRITE_BIT));
static_assert(ENUM_MEMBERS_EQUAL(RDD::BARRIER_ACCESS_COLOR_ATTACHMENT_READ_BIT, VK_ACCESS_COLOR_ATTACHMENT_READ_BIT));
static_assert(ENUM_MEMBERS_EQUAL(RDD::BARRIER_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT));
static_assert(ENUM_MEMBERS_EQUAL(RDD::BARRIER_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT, VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT));
static_assert(ENUM_MEMBERS_EQUAL(RDD::BARRIER_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT));
static_assert(ENUM_MEMBERS_EQUAL(RDD::BARRIER_ACCESS_HOST_READ_BIT, VK_ACCESS_HOST_READ_BIT));
static_assert(ENUM_MEMBERS_EQUAL(RDD::BARRIER_ACCESS_HOST_WRITE_BIT, VK_ACCESS_HOST_WRITE_BIT));
static_assert(ENUM_MEMBERS_EQUAL(RDD::BARRIER_ACCESS_MEMORY_READ_BIT, VK_ACCESS_MEMORY_READ_BIT));
static_assert(ENUM_MEMBERS_EQUAL(RDD::BARRIER_ACCESS_MEMORY_WRITE_BIT, VK_ACCESS_MEMORY_WRITE_BIT));
static_assert(ENUM_MEMBERS_EQUAL(RDD::BARRIER_ACCESS_FRAGMENT_SHADING_RATE_ATTACHMENT_READ_BIT, VK_ACCESS_FRAGMENT_SHADING_RATE_ATTACHMENT_READ_BIT_KHR));
static_assert(ENUM_MEMBERS_EQUAL(RDD::BARRIER_ACCESS_FRAGMENT_DENSITY_MAP_ATTACHMENT_READ_BIT, VK_ACCESS_FRAGMENT_DENSITY_MAP_READ_BIT_EXT));
static_assert(ENUM_MEMBERS_EQUAL(RDD::BARRIER_ACCESS_ACCELERATION_STRUCTURE_READ_BIT, VK_ACCESS_ACCELERATION_STRUCTURE_READ_BIT_KHR));
static_assert(ENUM_MEMBERS_EQUAL(RDD::BARRIER_ACCESS_ACCELERATION_STRUCTURE_WRITE_BIT, VK_ACCESS_ACCELERATION_STRUCTURE_WRITE_BIT_KHR));

static VkPipelineStageFlags _remove_pipeline_stage_shader_bits(VkPipelineStageFlags p_flags) {
	p_flags &= ~(VK_PIPELINE_STAGE_VERTEX_SHADER_BIT |
			VK_PIPELINE_STAGE_TESSELLATION_CONTROL_SHADER_BIT |
			VK_PIPELINE_STAGE_TESSELLATION_EVALUATION_SHADER_BIT |
			VK_PIPELINE_STAGE_GEOMETRY_SHADER_BIT |
			VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT |
			VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT |
			VK_PIPELINE_STAGE_TASK_SHADER_BIT_EXT |
			VK_PIPELINE_STAGE_MESH_SHADER_BIT_EXT);
	return p_flags;
}

void RenderingDeviceDriverVulkan::command_pipeline_barrier(
		CommandBufferID p_cmd_buffer,
		BitField<PipelineStageBits> p_src_stages,
		BitField<PipelineStageBits> p_dst_stages,
		VectorView<MemoryAccessBarrier> p_memory_barriers,
		VectorView<BufferBarrier> p_buffer_barriers,
		VectorView<TextureBarrier> p_texture_barriers,
		VectorView<AccelerationStructureBarrier> p_acceleration_structure_barriers) {
	VkMemoryBarrier *vk_memory_barriers = ALLOCA_ARRAY(VkMemoryBarrier, p_memory_barriers.size());
	for (uint32_t i = 0; i < p_memory_barriers.size(); i++) {
		vk_memory_barriers[i] = {};
		vk_memory_barriers[i].sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
		vk_memory_barriers[i].srcAccessMask = _rd_to_vk_access_flags(p_memory_barriers[i].src_access) & ~VK_ACCESS_ACCELERATION_STRUCTURE_READ_BIT_KHR;
		vk_memory_barriers[i].dstAccessMask = _rd_to_vk_access_flags(p_memory_barriers[i].dst_access) & ~VK_ACCESS_ACCELERATION_STRUCTURE_READ_BIT_KHR;
	}

	VkBufferMemoryBarrier *vk_buffer_barriers = ALLOCA_ARRAY(VkBufferMemoryBarrier, p_buffer_barriers.size());
	for (uint32_t i = 0; i < p_buffer_barriers.size(); i++) {
		vk_buffer_barriers[i] = {};
		vk_buffer_barriers[i].sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER;
		vk_buffer_barriers[i].srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
		vk_buffer_barriers[i].dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
		vk_buffer_barriers[i].srcAccessMask = _rd_to_vk_access_flags(p_buffer_barriers[i].src_access) & ~VK_ACCESS_ACCELERATION_STRUCTURE_READ_BIT_KHR;
		vk_buffer_barriers[i].dstAccessMask = _rd_to_vk_access_flags(p_buffer_barriers[i].dst_access) & ~VK_ACCESS_ACCELERATION_STRUCTURE_READ_BIT_KHR;
		const BufferInfo *buf_info = (const BufferInfo *)p_buffer_barriers[i].buffer.id;
		vk_buffer_barriers[i].buffer = buf_info->vk_buffer;
		vk_buffer_barriers[i].offset = buf_info->offset + p_buffer_barriers[i].offset;
		vk_buffer_barriers[i].size = _buffer_range_size(buf_info, p_buffer_barriers[i].offset, p_buffer_barriers[i].size);
	}

	VkImageMemoryBarrier *vk_image_barriers = ALLOCA_ARRAY(VkImageMemoryBarrier, p_texture_barriers.size());
	for (uint32_t i = 0; i < p_texture_barriers.size(); i++) {
		const TextureInfo *tex_info = (const TextureInfo *)p_texture_barriers[i].texture.id;
		vk_image_barriers[i] = {};
		vk_image_barriers[i].sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
		vk_image_barriers[i].srcAccessMask = _rd_to_vk_access_flags(p_texture_barriers[i].src_access);
		vk_image_barriers[i].dstAccessMask = _rd_to_vk_access_flags(p_texture_barriers[i].dst_access);
		vk_image_barriers[i].oldLayout = RD_TO_VK_LAYOUT[p_texture_barriers[i].prev_layout];
		vk_image_barriers[i].newLayout = RD_TO_VK_LAYOUT[p_texture_barriers[i].next_layout];
		vk_image_barriers[i].srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
		vk_image_barriers[i].dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
		vk_image_barriers[i].image = tex_info->vk_view_create_info.image;
		vk_image_barriers[i].subresourceRange.aspectMask = (VkImageAspectFlags)p_texture_barriers[i].subresources.aspect;
		vk_image_barriers[i].subresourceRange.baseMipLevel = p_texture_barriers[i].subresources.base_mipmap;
		vk_image_barriers[i].subresourceRange.levelCount = p_texture_barriers[i].subresources.mipmap_count;
		vk_image_barriers[i].subresourceRange.baseArrayLayer = p_texture_barriers[i].subresources.base_layer;
		vk_image_barriers[i].subresourceRange.layerCount = p_texture_barriers[i].subresources.layer_count;
	}

	VkPipelineStageFlags src_stage_flags = _rd_to_vk_pipeline_stages(p_src_stages);
	VkPipelineStageFlags dst_stage_flags = _rd_to_vk_pipeline_stages(p_dst_stages);
	VkPipelineStageFlags accel_src_stages = src_stage_flags;
	VkPipelineStageFlags accel_dst_stages = dst_stage_flags;

	VkBufferMemoryBarrier *vk_accel_barriers = ALLOCA_ARRAY(VkBufferMemoryBarrier, p_acceleration_structure_barriers.size());
	for (uint32_t i = 0; i < p_acceleration_structure_barriers.size(); i++) {
		VkAccessFlags src_access = _rd_to_vk_access_flags(p_acceleration_structure_barriers[i].src_access);
		VkAccessFlags dst_access = _rd_to_vk_access_flags(p_acceleration_structure_barriers[i].dst_access);

		if (!ray_query_support) {
			// If the rayQuery feature is not enabled and a memory barrier srcAccessMask includes
			// VK_ACCESS_ACCELERATION_STRUCTURE_READ_BIT_KHR, srcStageMask must not include any of the
			// VK_PIPELINE_STAGE_*_SHADER_BIT stages except VK_PIPELINE_STAGE_RAY_TRACING_SHADER_BIT_KHR
			if ((src_access & VK_ACCESS_ACCELERATION_STRUCTURE_READ_BIT_KHR) != 0) {
				accel_src_stages &= _remove_pipeline_stage_shader_bits(accel_src_stages);
			}

			// If the rayQuery feature is not enabled and a memory barrier dstAccessMask includes
			// VK_ACCESS_ACCELERATION_STRUCTURE_READ_BIT_KHR, dstStageMask must not include any of the
			// VK_PIPELINE_STAGE_*_SHADER_BIT stages except VK_PIPELINE_STAGE_RAY_TRACING_SHADER_BIT_KHR
			if ((dst_access & VK_ACCESS_ACCELERATION_STRUCTURE_READ_BIT_KHR) != 0) {
				accel_dst_stages = _remove_pipeline_stage_shader_bits(accel_dst_stages);
			}
		}

		const AccelerationStructureInfo *accel_info = (const AccelerationStructureInfo *)p_acceleration_structure_barriers[i].acceleration_structure.id;
		vk_accel_barriers[i] = {};
		vk_accel_barriers[i].sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER;
		vk_accel_barriers[i].srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
		vk_accel_barriers[i].dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
		vk_accel_barriers[i].srcAccessMask = src_access;
		vk_accel_barriers[i].dstAccessMask = dst_access;
		const BufferInfo *buf_info = (const BufferInfo *)accel_info->buffer.id;
		vk_accel_barriers[i].buffer = buf_info->vk_buffer;
		vk_accel_barriers[i].offset = buf_info->offset + p_acceleration_structure_barriers[i].offset;
		vk_accel_barriers[i].size = _buffer_range_size(buf_info, p_acceleration_structure_barriers[i].offset, p_acceleration_structure_barriers[i].size);
	}

#if PRINT_NATIVE_COMMANDS
	print_line(vformat("vkCmdPipelineBarrier MEMORY %d BUFFER %d TEXTURE %d ACCELERATION STRUCTURE %d", p_memory_barriers.size(), p_buffer_barriers.size(), p_texture_barriers.size(), p_acceleration_structure_barriers.size()));
	for (uint32_t i = 0; i < p_memory_barriers.size(); i++) {
		print_line(vformat("  VkMemoryBarrier #%d src 0x%uX dst 0x%uX", i, vk_memory_barriers[i].srcAccessMask, vk_memory_barriers[i].dstAccessMask));
	}

	for (uint32_t i = 0; i < p_buffer_barriers.size(); i++) {
		print_line(vformat("  VkBufferMemoryBarrier #%d src 0x%uX dst 0x%uX buffer 0x%ux", i, vk_buffer_barriers[i].srcAccessMask, vk_buffer_barriers[i].dstAccessMask, uint64_t(vk_buffer_barriers[i].buffer)));
	}

	for (uint32_t i = 0; i < p_texture_barriers.size(); i++) {
		print_line(vformat("  VkImageMemoryBarrier #%d src 0x%uX dst 0x%uX image 0x%ux old %d new %d (%d %d %d %d)", i, vk_image_barriers[i].srcAccessMask, vk_image_barriers[i].dstAccessMask,
				uint64_t(vk_image_barriers[i].image), vk_image_barriers[i].oldLayout, vk_image_barriers[i].newLayout, vk_image_barriers[i].subresourceRange.baseMipLevel, vk_image_barriers[i].subresourceRange.levelCount,
				vk_image_barriers[i].subresourceRange.baseArrayLayer, vk_image_barriers[i].subresourceRange.layerCount));
	}

	for (uint32_t i = 0; i < p_acceleration_structure_barriers.size(); i++) {
		print_line(vformat("  VkBufferMemoryBarrier #%d src 0x%uX dst 0x%uX acceleration structure buffer 0x%ux", i, vk_accel_barriers[i].srcAccessMask, vk_accel_barriers[i].dstAccessMask, uint64_t(vk_accel_barriers[i].buffer)));
	}
#endif

	const CommandBufferInfo *command_buffer = (const CommandBufferInfo *)p_cmd_buffer.id;
	vkCmdPipelineBarrier(
			command_buffer->vk_command_buffer,
			src_stage_flags,
			dst_stage_flags,
			0,
			p_memory_barriers.size(), vk_memory_barriers,
			p_buffer_barriers.size(), vk_buffer_barriers,
			p_texture_barriers.size(), vk_image_barriers);

	if (p_acceleration_structure_barriers.size() > 0) {
		vkCmdPipelineBarrier(
				command_buffer->vk_command_buffer,
				accel_src_stages,
				accel_dst_stages,
				0,
				0, nullptr,
				p_acceleration_structure_barriers.size(), vk_accel_barriers,
				0, nullptr);
	}
}

/****************/
/**** FENCES ****/
/****************/

RDD::FenceID RenderingDeviceDriverVulkan::fence_create() {
	VkFence vk_fence = VK_NULL_HANDLE;
	VkFenceCreateInfo create_info = {};
	create_info.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
	VkResult err = vkCreateFence(vk_device, &create_info, VKC::get_allocation_callbacks(VK_OBJECT_TYPE_FENCE), &vk_fence);
	ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, FenceID(), vformat("Couldn't create Vulkan fence (VkResult error %d).", err));

	Fence *fence = memnew(Fence);
	fence->vk_fence = vk_fence;
	fence->queue_signaled_from = nullptr;
	return FenceID(fence);
}

Error RenderingDeviceDriverVulkan::fence_wait(FenceID p_fence) {
	Fence *fence = (Fence *)(p_fence.id);
	VkResult fence_status = vkGetFenceStatus(vk_device, fence->vk_fence);
	if (fence_status == VK_NOT_READY) {
		// A queue that waits on a signal that never comes is not running work, so the system's watchdog (TDR) never
		// resets the device and the wait would be silent forever. Past BERLENGA_GPU_WAIT_REPORT_S seconds (default 10,
		// 0 waits without reports) the wait says so, with the GPU's breadcrumbs, then once a minute; it keeps waiting.
		static const uint64_t report_s = []() {
			const String v = OS::get_singleton()->get_environment("BERLENGA_GPU_WAIT_REPORT_S");
			return v.is_empty() ? uint64_t(10) : uint64_t(MAX(v.to_int(), (int64_t)0));
		}();
		VkResult err = VK_TIMEOUT;
		if (report_s == 0) {
			err = vkWaitForFences(vk_device, 1, &fence->vk_fence, VK_TRUE, UINT64_MAX);
		} else {
			const uint64_t start_usec = OS::get_singleton()->get_ticks_usec();
			uint64_t next_report_s = report_s;
			while (true) {
				err = vkWaitForFences(vk_device, 1, &fence->vk_fence, VK_TRUE, 1000000000ull);
				if (err != VK_TIMEOUT) {
					break;
				}
				const uint64_t waited_s = (OS::get_singleton()->get_ticks_usec() - start_usec) / 1000000u;
				if (waited_s >= next_report_s) {
					_err_print_error_asap(vformat("GPU wait: the GPU has not finished a submission after %d s, and the device was not lost (a queue waiting on a signal that never comes, or work the system does not reset). Still waiting.", waited_s));
					_print_breadcrumbs();
					next_report_s = waited_s + 60u;
				}
			}
		}
		ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, FAILED, vformat("Couldn't wait for Vulkan fence (VkResult error %d).", err));
	}

	VkResult err = vkResetFences(vk_device, 1, &fence->vk_fence);
	ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, FAILED, vformat("Couldn't reset Vulkan fence (VkResult error %d).", err));

	if (fence->queue_signaled_from != nullptr) {
		// Release all semaphores that the command queue associated to the fence waited on the last time it was submitted.
		LocalVector<Pair<Fence *, uint32_t>> &pairs = fence->queue_signaled_from->image_semaphores_for_fences;
		uint32_t i = 0;
		while (i < pairs.size()) {
			if (pairs[i].first == fence) {
				_release_image_semaphore(fence->queue_signaled_from, pairs[i].second, true);
				fence->queue_signaled_from->free_image_semaphores.push_back(pairs[i].second);
				pairs.remove_at(i);
			} else {
				i++;
			}
		}

		fence->queue_signaled_from = nullptr;
	}

	return OK;
}

void RenderingDeviceDriverVulkan::fence_free(FenceID p_fence) {
	Fence *fence = (Fence *)(p_fence.id);
	vkDestroyFence(vk_device, fence->vk_fence, VKC::get_allocation_callbacks(VK_OBJECT_TYPE_FENCE));
	memdelete(fence);
}

/********************/
/**** SEMAPHORES ****/
/********************/

RDD::SemaphoreID RenderingDeviceDriverVulkan::semaphore_create() {
	VkSemaphore semaphore = VK_NULL_HANDLE;
	VkSemaphoreCreateInfo create_info = {};
	create_info.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
	VkResult err = vkCreateSemaphore(vk_device, &create_info, VKC::get_allocation_callbacks(VK_OBJECT_TYPE_SEMAPHORE), &semaphore);
	ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, SemaphoreID(), vformat("Couldn't create Vulkan semaphore (VkResult error %d).", err));

	return SemaphoreID(semaphore);
}

void RenderingDeviceDriverVulkan::semaphore_free(SemaphoreID p_semaphore) {
	vkDestroySemaphore(vk_device, VkSemaphore(p_semaphore.id), VKC::get_allocation_callbacks(VK_OBJECT_TYPE_SEMAPHORE));
}

/******************/
/**** COMMANDS ****/
/******************/

// ----- QUEUE FAMILY -----

RDD::CommandQueueFamilyID RenderingDeviceDriverVulkan::command_queue_family_get(BitField<CommandQueueFamilyBits> p_cmd_queue_family_bits, RenderingContextDriver::SurfaceID p_surface) {
	// Pick the queue with the least amount of bits that can fulfill the requirements.
	VkQueueFlags picked_queue_flags = VK_QUEUE_FLAG_BITS_MAX_ENUM;
	uint32_t picked_family_index = UINT_MAX;
	for (uint32_t i = 0; i < queue_family_properties.size(); i++) {
		if (queue_families[i].is_empty()) {
			// Ignore empty queue families.
			continue;
		}

		if (p_surface != 0 && !context_driver->queue_family_supports_present(physical_device, i, p_surface)) {
			// Present is not an actual bit but something that must be queried manually.
			continue;
		}

		// Preferring a queue with less bits will get us closer to getting a queue that performs better for our requirements.
		// For example, dedicated compute and transfer queues are usually indicated as such.
		const VkQueueFlags option_queue_flags = queue_family_properties[i].queueFlags;
		const bool includes_all_bits = p_cmd_queue_family_bits.get_shared(option_queue_flags) == p_cmd_queue_family_bits;
		const bool prefer_less_bits = option_queue_flags < picked_queue_flags;
		if (includes_all_bits && prefer_less_bits) {
			picked_family_index = i;
			picked_queue_flags = option_queue_flags;
		}
	}

	if (picked_family_index >= queue_family_properties.size()) {
		return CommandQueueFamilyID();
	}

	// Since 0 is a valid index and we use 0 as the error case, we make the index start from 1 instead.
	return CommandQueueFamilyID(picked_family_index + 1);
}

// ----- QUEUE -----

RDD::CommandQueueID RenderingDeviceDriverVulkan::command_queue_create(CommandQueueFamilyID p_cmd_queue_family, bool p_identify_as_main_queue) {
	DEV_ASSERT(p_cmd_queue_family.id != 0);

	// Make a virtual queue on top of a real queue. Use the queue from the family with the least amount of virtual queues created.
	uint32_t family_index = p_cmd_queue_family.id - 1;
	TightLocalVector<Queue> &queue_family = queue_families[family_index];
	uint32_t picked_queue_index = UINT_MAX;
	uint32_t picked_virtual_count = UINT_MAX;
	for (uint32_t i = 0; i < queue_family.size(); i++) {
		if (queue_family[i].virtual_count < picked_virtual_count) {
			picked_queue_index = i;
			picked_virtual_count = queue_family[i].virtual_count;
		}
	}

	ERR_FAIL_COND_V_MSG(picked_queue_index >= queue_family.size(), CommandQueueID(), "Couldn't find a Vulkan command queue in the picked family.");

#if defined(SWAPPY_FRAME_PACING_ENABLED)
	if (swappy_frame_pacer_enable) {
		// The very handle the frames are presented with, not one asked for again: the Android emulator's driver gives a new
		// one each time, and Swappy presents nothing on a queue it doesn't know.
		SwappyVk_setQueueFamilyIndex(vk_device, queue_family[picked_queue_index].queue, family_index);
	}
#endif

	// Create the virtual queue.
	CommandQueue *command_queue = memnew(CommandQueue);
	command_queue->queue_family = family_index;
	command_queue->queue_index = picked_queue_index;
	queue_family[picked_queue_index].virtual_count++;

	// If is was identified as the main queue and a hook is active, indicate it as such to the hook.
	if (p_identify_as_main_queue && (VulkanHooks::get_singleton() != nullptr)) {
		VulkanHooks::get_singleton()->set_direct_queue_family_and_index(family_index, picked_queue_index);
	}

	return CommandQueueID(command_queue);
}

uint32_t RenderingDeviceDriverVulkan::command_queue_family_get_hardware_queue_count(CommandQueueFamilyID p_cmd_queue_family) {
	ERR_FAIL_COND_V(p_cmd_queue_family.id == 0, 0);
	return queue_families[p_cmd_queue_family.id - 1].size();
}

Error RenderingDeviceDriverVulkan::command_queue_execute_and_present(CommandQueueID p_cmd_queue, VectorView<SemaphoreID> p_wait_semaphores, VectorView<CommandBufferID> p_cmd_buffers, VectorView<SemaphoreID> p_cmd_semaphores, FenceID p_cmd_fence, VectorView<SwapChainID> p_swap_chains) {
	DEV_ASSERT(p_cmd_queue.id != 0);

	VkResult err;
	CommandQueue *command_queue = (CommandQueue *)(p_cmd_queue.id);
	Queue &device_queue = queue_families[command_queue->queue_family][command_queue->queue_index];
	Fence *fence = (Fence *)(p_cmd_fence.id);
	VkFence vk_fence = (fence != nullptr) ? fence->vk_fence : VK_NULL_HANDLE;

	thread_local LocalVector<VkSemaphore> wait_semaphores;
	thread_local LocalVector<VkPipelineStageFlags> wait_semaphores_stages;
	wait_semaphores.clear();
	wait_semaphores_stages.clear();

	if (!command_queue->pending_semaphores_for_execute.is_empty()) {
		for (uint32_t i = 0; i < command_queue->pending_semaphores_for_execute.size(); i++) {
			VkSemaphore wait_semaphore = command_queue->image_semaphores[command_queue->pending_semaphores_for_execute[i]];
			wait_semaphores.push_back(wait_semaphore);
			wait_semaphores_stages.push_back(VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
		}

		command_queue->pending_semaphores_for_execute.clear();
	}

	for (uint32_t i = 0; i < p_wait_semaphores.size(); i++) {
		// FIXME: Allow specifying the stage mask in more detail.
		wait_semaphores.push_back(VkSemaphore(p_wait_semaphores[i].id));
		wait_semaphores_stages.push_back(VK_PIPELINE_STAGE_ALL_COMMANDS_BIT);
	}

	if (!pending_flushes.allocations.is_empty()) {
		// We must do this now, even if p_cmd_buffers is empty; because afterwards pending_flushes.allocations
		// could become dangling. We cannot delay this call for the next frame(s).
		err = vmaFlushAllocations(allocator, pending_flushes.allocations.size(),
				pending_flushes.allocations.ptr(), pending_flushes.offsets.ptr(),
				pending_flushes.sizes.ptr());
		pending_flushes.allocations.clear();
		pending_flushes.offsets.clear();
		pending_flushes.sizes.clear();
		ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, FAILED, vformat("Couldn't flush Vulkan memory allocations (VkResult error %d).", err));
	}

	if (p_cmd_buffers.size() > 0) {
		thread_local LocalVector<VkCommandBuffer> command_buffers;
		thread_local LocalVector<VkSemaphore> present_semaphores;
		thread_local LocalVector<VkSemaphore> signal_semaphores;
		command_buffers.clear();
		present_semaphores.clear();
		signal_semaphores.clear();

		for (uint32_t i = 0; i < p_cmd_buffers.size(); i++) {
			const CommandBufferInfo *command_buffer = (const CommandBufferInfo *)(p_cmd_buffers[i].id);
			command_buffers.push_back(command_buffer->vk_command_buffer);
		}

		for (uint32_t i = 0; i < p_cmd_semaphores.size(); i++) {
			signal_semaphores.push_back(VkSemaphore(p_cmd_semaphores[i].id));
		}

		for (uint32_t i = 0; i < p_swap_chains.size(); i++) {
			const SwapChain *swap_chain = (const SwapChain *)(p_swap_chains[i].id);
			VkSemaphore semaphore = swap_chain->present_semaphores[swap_chain->image_index];
			present_semaphores.push_back(semaphore);
			signal_semaphores.push_back(semaphore);
		}

		VkSubmitInfo submit_info = {};
		submit_info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
		submit_info.waitSemaphoreCount = wait_semaphores.size();
		submit_info.pWaitSemaphores = wait_semaphores.ptr();
		submit_info.pWaitDstStageMask = wait_semaphores_stages.ptr();
		submit_info.commandBufferCount = command_buffers.size();
		submit_info.pCommandBuffers = command_buffers.ptr();
		submit_info.signalSemaphoreCount = signal_semaphores.size();
		submit_info.pSignalSemaphores = signal_semaphores.ptr();

		{
			SlowGpuWait wait("driver taking a submission");
			device_queue.submit_mutex.lock();
			err = vkQueueSubmit(device_queue.queue, 1, &submit_info, vk_fence);
		}
		device_queue.submit_mutex.unlock();

		if (err == VK_ERROR_DEVICE_LOST) {
			print_lost_device_info();
			CRASH_NOW_MSG("Vulkan device was lost. This could be due to a driver issue, a hardware issue, or the driver resetting itself because it was unresponsive for too long (TDR).");
		}
		ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, FAILED, vformat("Couldn't submit to Vulkan queue (VkResult error %d).", err));

		if (fence != nullptr && !command_queue->pending_semaphores_for_fence.is_empty()) {
			fence->queue_signaled_from = command_queue;

			// Indicate to the fence that it should release the semaphores that were waited on this submission the next time the fence is waited on.
			for (uint32_t i = 0; i < command_queue->pending_semaphores_for_fence.size(); i++) {
				command_queue->image_semaphores_for_fences.push_back({ fence, command_queue->pending_semaphores_for_fence[i] });
			}

			command_queue->pending_semaphores_for_fence.clear();
		}

		if (!present_semaphores.is_empty()) {
			// If command buffers were executed, swap chains must wait on the present semaphore used by the command queue.
			wait_semaphores = present_semaphores;
		}
	}

	if (p_swap_chains.size() > 0) {
		thread_local LocalVector<VkSwapchainKHR> swapchains;
		thread_local LocalVector<uint32_t> image_indices;
		thread_local LocalVector<VkResult> results;
		swapchains.clear();
		image_indices.clear();

#if defined(SWAPPY_FRAME_PACING_ENABLED)
		bool swappy_paced = true; // Swappy knows only the swap chains it paces.
#endif

		for (uint32_t i = 0; i < p_swap_chains.size(); i++) {
			SwapChain *swap_chain = (SwapChain *)(p_swap_chains[i].id);
			swapchains.push_back(swap_chain->vk_swapchain);
#if defined(SWAPPY_FRAME_PACING_ENABLED)
			swappy_paced = swappy_paced && swap_chain->swappy_paced;
#endif
			DEV_ASSERT(swap_chain->image_index < swap_chain->images.size());
			image_indices.push_back(swap_chain->image_index);
		}

		results.resize(swapchains.size());

		VkPresentInfoKHR present_info = {};
		present_info.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
		present_info.waitSemaphoreCount = wait_semaphores.size();
		present_info.pWaitSemaphores = wait_semaphores.ptr();
		present_info.swapchainCount = swapchains.size();
		present_info.pSwapchains = swapchains.ptr();
		present_info.pImageIndices = image_indices.ptr();
		present_info.pResults = results.ptr();

#ifdef STREAMLINE_ENABLED
		if (Streamline::get_singleton()) {
			Streamline::get_singleton()->emit_marker(STREAMLINE_MARKER_BEGIN_PRESENT);
		}
#endif

		device_queue.submit_mutex.lock();
		const uint64_t wait_start = OS::get_singleton()->get_ticks_usec();
#if defined(SWAPPY_FRAME_PACING_ENABLED)
		if (swappy_paced) {
			err = SwappyVk_queuePresent(device_queue.queue, &present_info);
		} else {
			err = device_functions.QueuePresentKHR(device_queue.queue, &present_info);
		}
#else
		err = device_functions.QueuePresentKHR(device_queue.queue, &present_info);
#endif
		OS::get_singleton()->add_frame_wait(OS::get_singleton()->get_ticks_usec() - wait_start); // Swappy waits for the frame's turn, a driver may too.

		device_queue.submit_mutex.unlock();

#ifdef STREAMLINE_ENABLED
		Streamline::get_singleton()->emit_marker(STREAMLINE_MARKER_END_PRESENT);
#endif

		// Set the index to an invalid value. If any of the swap chains returned out of date, indicate it should be resized the next time it's acquired.
		bool any_result_is_out_of_date = false;
		for (uint32_t i = 0; i < p_swap_chains.size(); i++) {
			SwapChain *swap_chain = (SwapChain *)(p_swap_chains[i].id);
			swap_chain->image_index = UINT_MAX;
			if (results[i] == VK_ERROR_OUT_OF_DATE_KHR) {
				context_driver->surface_set_needs_resize(swap_chain->surface, true);
				any_result_is_out_of_date = true;
			}
		}

		if (any_result_is_out_of_date || err == VK_ERROR_OUT_OF_DATE_KHR) {
			// It is possible for presentation to fail with out of date while acquire might've succeeded previously. This case
			// will be considered a silent failure as it can be triggered easily by resizing a window in the OS natively.
			return FAILED;
		}

		// Handling VK_SUBOPTIMAL_KHR the same as VK_SUCCESS is completely intentional.
		//
		// Godot does not currently support native rotation in Android when creating the swap chain. It intentionally uses
		// VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR instead of the current transform bits available in the surface capabilities.
		// Choosing the transform that leads to optimal presentation leads to distortion that makes the application unusable,
		// as the rotation of all the content is not handled at the moment.
		//
		// VK_SUBOPTIMAL_KHR is accepted as a successful case even if it's not the most efficient solution to work around this
		// problem. This behavior should not be changed unless the swap chain recreation uses the current transform bits, as
		// it'll lead to very low performance in Android by entering an endless loop where it'll always resize the swap chain
		// every frame.

		ERR_FAIL_COND_V_MSG(
				err != VK_SUCCESS && err != VK_SUBOPTIMAL_KHR,
				FAILED,
				"Couldn't present to Vulkan queue (VkResult error " + get_vulkan_result(err) + ").");
	}

	return OK;
}

void RenderingDeviceDriverVulkan::command_queue_free(CommandQueueID p_cmd_queue) {
	DEV_ASSERT(p_cmd_queue);

	CommandQueue *command_queue = (CommandQueue *)(p_cmd_queue.id);

	// Erase all the semaphores used for image acquisition.
	for (VkSemaphore semaphore : command_queue->image_semaphores) {
		vkDestroySemaphore(vk_device, semaphore, VKC::get_allocation_callbacks(VK_OBJECT_TYPE_SEMAPHORE));
	}

	// Retrieve the queue family corresponding to the virtual queue.
	DEV_ASSERT(command_queue->queue_family < queue_families.size());
	TightLocalVector<Queue> &queue_family = queue_families[command_queue->queue_family];

	// Decrease the virtual queue count.
	DEV_ASSERT(command_queue->queue_index < queue_family.size());
	DEV_ASSERT(queue_family[command_queue->queue_index].virtual_count > 0);
	queue_family[command_queue->queue_index].virtual_count--;

	// Destroy the virtual queue structure.
	memdelete(command_queue);
}

// ----- POOL -----

RDD::CommandPoolID RenderingDeviceDriverVulkan::command_pool_create(CommandQueueFamilyID p_cmd_queue_family, CommandBufferType p_cmd_buffer_type) {
	DEV_ASSERT(p_cmd_queue_family.id != 0);

	uint32_t family_index = p_cmd_queue_family.id - 1;
	VkCommandPoolCreateInfo cmd_pool_info = {};
	cmd_pool_info.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
	cmd_pool_info.queueFamilyIndex = family_index;

	if (!command_pool_reset_enabled) {
		cmd_pool_info.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
	}

	VkCommandPool vk_command_pool = VK_NULL_HANDLE;
	VkResult res = vkCreateCommandPool(vk_device, &cmd_pool_info, VKC::get_allocation_callbacks(VK_OBJECT_TYPE_COMMAND_POOL), &vk_command_pool);
	ERR_FAIL_COND_V_MSG(res, CommandPoolID(), vformat("Couldn't create Vulkan command pool (VkResult error %d).", res));

	CommandPool *command_pool = memnew(CommandPool);
	command_pool->vk_command_pool = vk_command_pool;
	command_pool->buffer_type = p_cmd_buffer_type;
	return CommandPoolID(command_pool);
}

bool RenderingDeviceDriverVulkan::command_pool_reset(CommandPoolID p_cmd_pool) {
	DEV_ASSERT(p_cmd_pool);

	CommandPool *command_pool = (CommandPool *)(p_cmd_pool.id);
	VkResult err = vkResetCommandPool(vk_device, command_pool->vk_command_pool, 0);
	ERR_FAIL_COND_V_MSG(err, false, vformat("Couldn't reset Vulkan command pool (VkResult error %d).", err));

	return true;
}

void RenderingDeviceDriverVulkan::command_pool_free(CommandPoolID p_cmd_pool) {
	DEV_ASSERT(p_cmd_pool);

	CommandPool *command_pool = (CommandPool *)(p_cmd_pool.id);
	for (CommandBufferInfo *command_buffer : command_pool->command_buffers_created) {
		VersatileResource::free(resources_allocator, command_buffer);
	}

	vkDestroyCommandPool(vk_device, command_pool->vk_command_pool, VKC::get_allocation_callbacks(VK_OBJECT_TYPE_COMMAND_POOL));
	memdelete(command_pool);
}

// ----- BUFFER -----

RDD::CommandBufferID RenderingDeviceDriverVulkan::command_buffer_create(CommandPoolID p_cmd_pool) {
	DEV_ASSERT(p_cmd_pool);

	CommandPool *command_pool = (CommandPool *)(p_cmd_pool.id);
	VkCommandBufferAllocateInfo cmd_buf_info = {};
	cmd_buf_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
	cmd_buf_info.commandPool = command_pool->vk_command_pool;
	cmd_buf_info.commandBufferCount = 1;

	if (command_pool->buffer_type == COMMAND_BUFFER_TYPE_SECONDARY) {
		cmd_buf_info.level = VK_COMMAND_BUFFER_LEVEL_SECONDARY;
	} else {
		cmd_buf_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
	}

	VkCommandBuffer vk_command_buffer = VK_NULL_HANDLE;
	VkResult err = vkAllocateCommandBuffers(vk_device, &cmd_buf_info, &vk_command_buffer);
	ERR_FAIL_COND_V_MSG(err, CommandBufferID(), vformat("Couldn't allocate Vulkan command buffer (VkResult error %d).", err));

	CommandBufferInfo *command_buffer = VersatileResource::allocate<CommandBufferInfo>(resources_allocator);
	command_buffer->vk_command_buffer = vk_command_buffer;
	command_pool->command_buffers_created.push_back(command_buffer);
	return CommandBufferID(command_buffer);
}

bool RenderingDeviceDriverVulkan::command_buffer_begin(CommandBufferID p_cmd_buffer) {
	CommandBufferInfo *command_buffer = (CommandBufferInfo *)(p_cmd_buffer.id);

	VkCommandBufferBeginInfo cmd_buf_begin_info = {};
	cmd_buf_begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
	cmd_buf_begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;

	VkResult err = vkBeginCommandBuffer(command_buffer->vk_command_buffer, &cmd_buf_begin_info);
	ERR_FAIL_COND_V_MSG(err, false, vformat("Couldn't begin Vulkan command buffer (VkResult error %d).", err));

	return true;
}

bool RenderingDeviceDriverVulkan::command_buffer_begin_secondary(CommandBufferID p_cmd_buffer, RenderPassID p_render_pass, uint32_t p_subpass, FramebufferID p_framebuffer) {
	Framebuffer *framebuffer = (Framebuffer *)(p_framebuffer.id);
	RenderPassInfo *render_pass = (RenderPassInfo *)(p_render_pass.id);
	CommandBufferInfo *command_buffer = (CommandBufferInfo *)(p_cmd_buffer.id);

	VkCommandBufferInheritanceInfo inheritance_info = {};
	inheritance_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_INHERITANCE_INFO;
	inheritance_info.renderPass = render_pass->vk_render_pass;
	inheritance_info.subpass = p_subpass;
	inheritance_info.framebuffer = framebuffer->vk_framebuffer;

	VkCommandBufferBeginInfo cmd_buf_begin_info = {};
	cmd_buf_begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
	cmd_buf_begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT | VK_COMMAND_BUFFER_USAGE_RENDER_PASS_CONTINUE_BIT;
	cmd_buf_begin_info.pInheritanceInfo = &inheritance_info;

	VkResult err = vkBeginCommandBuffer(command_buffer->vk_command_buffer, &cmd_buf_begin_info);
	ERR_FAIL_COND_V_MSG(err, false, vformat("Couldn't begin Vulkan command buffer (VkResult error %d).", err));

	return true;
}

void RenderingDeviceDriverVulkan::command_buffer_end(CommandBufferID p_cmd_buffer) {
	CommandBufferInfo *command_buffer = (CommandBufferInfo *)(p_cmd_buffer.id);
	vkEndCommandBuffer(command_buffer->vk_command_buffer);
}

void RenderingDeviceDriverVulkan::command_buffer_execute_secondary(CommandBufferID p_cmd_buffer, VectorView<CommandBufferID> p_secondary_cmd_buffers) {
	thread_local LocalVector<VkCommandBuffer> secondary_command_buffers;
	CommandBufferInfo *command_buffer = (CommandBufferInfo *)(p_cmd_buffer.id);
	secondary_command_buffers.resize(p_secondary_cmd_buffers.size());
	for (uint32_t i = 0; i < p_secondary_cmd_buffers.size(); i++) {
		CommandBufferInfo *secondary_command_buffer = (CommandBufferInfo *)(p_secondary_cmd_buffers[i].id);
		secondary_command_buffers[i] = secondary_command_buffer->vk_command_buffer;
	}

	vkCmdExecuteCommands(command_buffer->vk_command_buffer, p_secondary_cmd_buffers.size(), secondary_command_buffers.ptr());
}

/********************/
/**** SWAP CHAIN ****/
/********************/

struct FormatCandidate {
	VkFormat format;
	VkColorSpaceKHR colorspace;
	RDD::ColorSpace rdd_colorspace;
};

// HDR10 (BT.2100 PQ, Rec. 2020, 10-bit) swap chain candidates. Both packings are listed because drivers expose
// one or the other (NVIDIA on Windows: A2B10G10R10; Android: A2B10G10R10; some AMD/Mesa: A2R10G10B10).
static void _push_hdr10_candidates(FixedVector<FormatCandidate, 8> &r_candidates) {
	r_candidates.push_back({ VK_FORMAT_A2B10G10R10_UNORM_PACK32, VK_COLOR_SPACE_HDR10_ST2084_EXT, RDD::COLOR_SPACE_REC2020_NONLINEAR_ST2084 });
	r_candidates.push_back({ VK_FORMAT_A2R10G10B10_UNORM_PACK32, VK_COLOR_SPACE_HDR10_ST2084_EXT, RDD::COLOR_SPACE_REC2020_NONLINEAR_ST2084 });
}

// Which HDR encoding the swap chain asks for first (display/window/hdr/output_encoding). Auto picks HDR10 when
// DLSS Frame Generation can run on this device, since DLSS-G does not take scRGB FP16 back buffers (Streamline
// DLSS-G programming guide, section 11.0), and on Android, whose HDR surfaces offer no linear Rec. 709.
// Otherwise scRGB FP16 stays first: it keeps more precision and is what the Windows compositor blends in.
static bool _hdr_output_prefers_hdr10() {
	const int encoding = GLOBAL_GET_CACHED(int, "display/window/hdr/output_encoding");
	if (encoding == 1) {
		return false;
	}
	if (encoding == 2) {
		return true;
	}
#ifdef ANDROID_ENABLED
	return true;
#elif defined(STREAMLINE_ENABLED)
	return !Engine::get_singleton()->is_editor_hint() && Streamline::get_singleton() && Streamline::get_singleton()->get_capability(STREAMLINE_CAPABILITY_DLSS_G);
#else
	return false;
#endif
}

bool RenderingDeviceDriverVulkan::_determine_swap_chain_format(RenderingContextDriver::SurfaceID p_surface, VkFormat &r_format, VkColorSpaceKHR &r_color_space, RDD::ColorSpace &r_rdd_color_space) {
	DEV_ASSERT(p_surface != 0);

	RenderingContextDriverVulkan::Surface *surface = (RenderingContextDriverVulkan::Surface *)(p_surface);
	const RenderingContextDriverVulkan::Functions &functions = context_driver->functions_get();

	// Retrieve the formats supported by the surface.
	uint32_t format_count = 0;
	TightLocalVector<VkSurfaceFormatKHR> formats;
	// Loop until we get the full format list. This shouldn't have to loop more than twice on most systems.
	while (true) {
		VkResult err = functions.GetPhysicalDeviceSurfaceFormatsKHR(physical_device, surface->vk_surface, &format_count, nullptr);
		ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, false, vformat("Couldn't retrieve Vulkan surface formats (VkResult error %d).", err));

		formats.resize(format_count);
		err = functions.GetPhysicalDeviceSurfaceFormatsKHR(physical_device, surface->vk_surface, &format_count, formats.ptr());
		if (err == VK_SUCCESS) {
			break;
		}

		ERR_FAIL_COND_V_MSG(err != VK_INCOMPLETE, false, vformat("Couldn't retrieve Vulkan surface formats (VkResult error %d).", err));
	}
	formats.resize(format_count);

	// If the format list includes just one entry of VK_FORMAT_UNDEFINED, the surface has no preferred format.
	if (format_count == 1 && formats[0].format == VK_FORMAT_UNDEFINED) {
		r_format = VK_FORMAT_B8G8R8A8_UNORM;
		r_color_space = formats[0].colorSpace;
		return true;
	}

	bool colorspace_supported = context_driver->is_colorspace_supported();
	bool hdr_output_requested = context_driver->surface_get_hdr_output_enabled(p_surface);

	// Determine which formats to prefer based on the requested capabilities.
	FixedVector<FormatCandidate, 8> preferred_formats;
	if (hdr_output_requested) {
		// Not where the window system manages the colour space (Wayland): it is told scRGB, not PQ.
		const bool prefer_hdr10 = colorspace_supported && !context_driver->is_colorspace_externally_managed() && _hdr_output_prefers_hdr10();
		if (prefer_hdr10) {
			_push_hdr10_candidates(preferred_formats);
		}
		// Our preferred HDR format is 16-bit float + extended linear.
		if (context_driver->is_colorspace_externally_managed()) {
			// When the colorspace is managed externally to the driver we need to disable its color management.
			// The colorspace which disables color management is VK_COLOR_SPACE_PASS_THROUGH_EXT.
			preferred_formats.push_back({ VK_FORMAT_R16G16B16A16_SFLOAT, VK_COLOR_SPACE_PASS_THROUGH_EXT, COLOR_SPACE_REC709_LINEAR });

			// SRGB_NONLINEAR_KHR is required for some NVIDIA drivers that support HDR output but do not support PASS_THROUGH_EXT.
			preferred_formats.push_back({ VK_FORMAT_R16G16B16A16_SFLOAT, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR, COLOR_SPACE_REC709_LINEAR });
		} else if (colorspace_supported) {
			preferred_formats.push_back({ VK_FORMAT_R16G16B16A16_SFLOAT, VK_COLOR_SPACE_EXTENDED_SRGB_LINEAR_EXT, COLOR_SPACE_REC709_LINEAR });
		}
	}

	// Some drivers may use wp-color-management even when performing SDR.
	// https://github.com/godotengine/godot/pull/102987#discussion_r2913373482
	if (context_driver->is_colorspace_externally_managed()) {
		preferred_formats.push_back({ VK_FORMAT_B8G8R8A8_UNORM, VK_COLOR_SPACE_PASS_THROUGH_EXT, COLOR_SPACE_REC709_NONLINEAR_SRGB });
		preferred_formats.push_back({ VK_FORMAT_R8G8B8A8_UNORM, VK_COLOR_SPACE_PASS_THROUGH_EXT, COLOR_SPACE_REC709_NONLINEAR_SRGB });
	}

	// These formats are always considered for SDR.
	preferred_formats.push_back({ VK_FORMAT_B8G8R8A8_UNORM, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR, COLOR_SPACE_REC709_NONLINEAR_SRGB });
	preferred_formats.push_back({ VK_FORMAT_R8G8B8A8_UNORM, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR, COLOR_SPACE_REC709_NONLINEAR_SRGB });

	bool found = false;
	for (const FormatCandidate &candidate : preferred_formats) {
		for (uint32_t i = 0; i < format_count; i++) {
			if (formats[i].format == candidate.format && formats[i].colorSpace == candidate.colorspace) {
				r_format = formats[i].format;
				r_color_space = formats[i].colorSpace;
				r_rdd_color_space = candidate.rdd_colorspace;
				found = true;
				break;
			}
		}

		if (found) {
			break;
		}
	}

	// Warnings for when HDR capabilities are requested but not found.
	if (hdr_output_requested) {
		if (!colorspace_supported && !context_driver->is_colorspace_externally_managed()) {
			WARN_PRINT("HDR output requested but the vulkan driver does not support VK_EXT_swapchain_colorspace, falling back to SDR.");
		}

		if (r_rdd_color_space == COLOR_SPACE_REC709_NONLINEAR_SRGB) {
			WARN_PRINT("HDR output requested but no HDR compatible format was found, falling back to SDR.");
		}
	}

	return found;
}

void RenderingDeviceDriverVulkan::_swap_chain_release(SwapChain *swap_chain) {
	// Destroy views and framebuffers associated to the swapchain's images.
	for (FramebufferID framebuffer : swap_chain->framebuffers) {
		framebuffer_free(framebuffer);
	}

	for (VkImageView view : swap_chain->image_views) {
		vkDestroyImageView(vk_device, view, VKC::get_allocation_callbacks(VK_OBJECT_TYPE_IMAGE_VIEW));
	}

	swap_chain->image_index = UINT_MAX;
	swap_chain->images.clear();
	swap_chain->image_views.clear();
	swap_chain->framebuffers.clear();
	swap_chain->extent = Size2i();

	if (swap_chain->vk_swapchain != VK_NULL_HANDLE) {
#if defined(SWAPPY_FRAME_PACING_ENABLED)
		if (swap_chain->swappy_paced) {
			// Swappy has a bug where the ANativeWindow will be leaked if we call
			// SwappyVk_destroySwapchain, so we must release it by hand.
			SwappyVk_setWindow(vk_device, swap_chain->vk_swapchain, nullptr);
			SwappyVk_destroySwapchain(vk_device, swap_chain->vk_swapchain);
			swap_chain->swappy_paced = false;
		}
#endif
		device_functions.DestroySwapchainKHR(vk_device, swap_chain->vk_swapchain, VKC::get_allocation_callbacks(VK_OBJECT_TYPE_SWAPCHAIN_KHR));
		swap_chain->vk_swapchain = VK_NULL_HANDLE;
	}

	if (swap_chain->render_pass.id != 0) {
		render_pass_free(swap_chain->render_pass);
		swap_chain->render_pass = RenderPassID();
	}

	for (uint32_t i = 0; i < swap_chain->command_queues_acquired.size(); i++) {
		_recreate_image_semaphore(swap_chain->command_queues_acquired[i], swap_chain->command_queues_acquired_semaphores[i], false);
	}

	swap_chain->command_queues_acquired.clear();
	swap_chain->command_queues_acquired_semaphores.clear();

	for (VkSemaphore semaphore : swap_chain->present_semaphores) {
		vkDestroySemaphore(vk_device, semaphore, VKC::get_allocation_callbacks(VK_OBJECT_TYPE_SEMAPHORE));
	}

	swap_chain->present_semaphores.clear();
}

RenderingDeviceDriver::SwapChainID RenderingDeviceDriverVulkan::swap_chain_create(RenderingContextDriver::SurfaceID p_surface) {
	DEV_ASSERT(p_surface != 0);

	// Create an empty swap chain until it is resized.
	SwapChain *swap_chain = memnew(SwapChain);
	swap_chain->surface = p_surface;
	return SwapChainID(swap_chain);
}

Error RenderingDeviceDriverVulkan::swap_chain_resize(CommandQueueID p_cmd_queue, SwapChainID p_swap_chain, uint32_t p_desired_framebuffer_count) {
	DEV_ASSERT(p_cmd_queue.id != 0);
	DEV_ASSERT(p_swap_chain.id != 0);

	CommandQueue *command_queue = (CommandQueue *)(p_cmd_queue.id);
	SwapChain *swap_chain = (SwapChain *)(p_swap_chain.id);

#ifdef STREAMLINE_ENABLED
	// Emit streamline event
	Streamline::get_singleton()->emit_marker(STREAMLINE_MARKER_MODIFY_SWAPCHAIN);
#endif

	// Release all current contents of the swap chain.
	_swap_chain_release(swap_chain);

	// Validate if the command queue being used supports creating the swap chain for this surface.
	const RenderingContextDriverVulkan::Functions &functions = context_driver->functions_get();
	if (!context_driver->queue_family_supports_present(physical_device, command_queue->queue_family, swap_chain->surface)) {
		ERR_FAIL_V_MSG(ERR_CANT_CREATE, "Surface is not supported by device. Did the GPU go offline? Was the window created on another monitor? Check"
										"previous errors and try launching with --gpu-validation.");
	}

	// Retrieve the surface's capabilities.
	RenderingContextDriverVulkan::Surface *surface = (RenderingContextDriverVulkan::Surface *)(swap_chain->surface);
	VkSurfaceCapabilitiesKHR surface_capabilities = {};
	VkResult err = functions.GetPhysicalDeviceSurfaceCapabilitiesKHR(physical_device, surface->vk_surface, &surface_capabilities);
	ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, ERR_CANT_CREATE, vformat("Couldn't get Vulkan surface capabilities (VkResult error %d).", err));

	// No swapchain yet, this is the first time we're creating it.
	if (!swap_chain->vk_swapchain) {
		if (surface_capabilities.currentExtent.width == 0xFFFFFFFF) {
			// The current extent is currently undefined, so the current surface width and height will be clamped to the surface's capabilities.
			// We make sure to overwrite surface_capabilities.currentExtent.width so that the same check further below
			// does not set extent.width = CLAMP( surface->width, ... ) on the first run of this function, because
			// that'd be potentially unswapped.
			surface_capabilities.currentExtent.width = CLAMP(surface->width, surface_capabilities.minImageExtent.width, surface_capabilities.maxImageExtent.width);
			surface_capabilities.currentExtent.height = CLAMP(surface->height, surface_capabilities.minImageExtent.height, surface_capabilities.maxImageExtent.height);
		}

		// We must SWAP() only once otherwise we'll keep ping-ponging between
		// the right and wrong resolutions after multiple calls to swap_chain_resize().
		if (surface_capabilities.currentTransform & VK_SURFACE_TRANSFORM_ROTATE_90_BIT_KHR ||
				surface_capabilities.currentTransform & VK_SURFACE_TRANSFORM_ROTATE_270_BIT_KHR) {
			// Swap to get identity width and height.
			SWAP(surface_capabilities.currentExtent.width, surface_capabilities.currentExtent.height);
		}
	}

	VkExtent2D extent;
	if (surface_capabilities.currentExtent.width == 0xFFFFFFFF) {
		// The current extent is currently undefined, so the current surface width and height will be clamped to the surface's capabilities.
		// We can only be here on the second call to swap_chain_resize(), by which time surface->width & surface->height should already be swapped if needed.
		extent.width = CLAMP(surface->width, surface_capabilities.minImageExtent.width, surface_capabilities.maxImageExtent.width);
		extent.height = CLAMP(surface->height, surface_capabilities.minImageExtent.height, surface_capabilities.maxImageExtent.height);
	} else {
		// Grab the dimensions from the current extent.
		extent = surface_capabilities.currentExtent;
		surface->width = extent.width;
		surface->height = extent.height;
	}

	if (surface->width == 0 || surface->height == 0) {
		// The surface doesn't have valid dimensions, so we can't create a swap chain.
		return ERR_SKIP;
	}

	// Find what present modes are supported.
	TightLocalVector<VkPresentModeKHR> present_modes;
	uint32_t present_modes_count = 0;
	err = functions.GetPhysicalDeviceSurfacePresentModesKHR(physical_device, surface->vk_surface, &present_modes_count, nullptr);
	ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, ERR_CANT_CREATE, vformat("Couldn't get Vulkan surface present modes (VkResult error %d).", err));

	present_modes.resize(present_modes_count);
	err = functions.GetPhysicalDeviceSurfacePresentModesKHR(physical_device, surface->vk_surface, &present_modes_count, present_modes.ptr());
	ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, ERR_CANT_CREATE, vformat("Couldn't get Vulkan surface present modes (VkResult error %d).", err));

	// Choose the present mode based on the display server setting.
	VkPresentModeKHR present_mode = VkPresentModeKHR::VK_PRESENT_MODE_FIFO_KHR;
	String present_mode_name = "Enabled";
	switch (surface->vsync_mode) {
		case DisplayServerEnums::VSYNC_MAILBOX:
			present_mode = VK_PRESENT_MODE_MAILBOX_KHR;
			present_mode_name = "Mailbox";
			break;
		case DisplayServerEnums::VSYNC_ADAPTIVE:
			present_mode = VK_PRESENT_MODE_FIFO_RELAXED_KHR;
			present_mode_name = "Adaptive";
			break;
		case DisplayServerEnums::VSYNC_ENABLED:
			present_mode = VK_PRESENT_MODE_FIFO_KHR;
			present_mode_name = "Enabled";
			break;
		case DisplayServerEnums::VSYNC_DISABLED:
			present_mode = VK_PRESENT_MODE_IMMEDIATE_KHR;
			present_mode_name = "Disabled";
			break;
	}

	bool present_mode_available = present_modes.has(present_mode);
	if (!present_mode_available) {
		// Present mode is not available, fall back to FIFO which is guaranteed to be supported.
		WARN_PRINT(vformat("The requested V-Sync mode %s is not available. Falling back to V-Sync mode Enabled.", present_mode_name));
		surface->vsync_mode = DisplayServerEnums::VSYNC_ENABLED;
		present_mode = VkPresentModeKHR::VK_PRESENT_MODE_FIFO_KHR;
	}

	// Clamp the desired image count to the surface's capabilities.
	uint32_t desired_swapchain_images = MAX(p_desired_framebuffer_count, surface_capabilities.minImageCount);
	if (surface_capabilities.maxImageCount > 0) {
		// Only clamp to the max image count if it's defined. A max image count of 0 means there's no upper limit to the amount of images.
		desired_swapchain_images = MIN(desired_swapchain_images, surface_capabilities.maxImageCount);
	}

	// Refer to the comment in command_queue_present() for more details.
	VkSurfaceTransformFlagBitsKHR surface_transform_bits = surface_capabilities.currentTransform;

	VkCompositeAlphaFlagBitsKHR composite_alpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
	if (OS::get_singleton()->is_layered_allowed() || !(surface_capabilities.supportedCompositeAlpha & composite_alpha)) {
		// Find a supported composite alpha mode - one of these is guaranteed to be set.
		VkCompositeAlphaFlagBitsKHR composite_alpha_flags[4] = {
			VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR,
			VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR,
			VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR,
			VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR
		};

		for (uint32_t i = 0; i < ARRAY_SIZE(composite_alpha_flags); i++) {
			if (surface_capabilities.supportedCompositeAlpha & composite_alpha_flags[i]) {
				composite_alpha = composite_alpha_flags[i];
				break;
			}
		}
		has_comp_alpha[(uint64_t)p_cmd_queue.id] = (composite_alpha != VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR);
	}

	// Determine the format and color space for the swap chain.
	VkFormat format = VK_FORMAT_UNDEFINED;
	VkColorSpaceKHR color_space = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
	RDD::ColorSpace rdd_color_space = COLOR_SPACE_REC709_NONLINEAR_SRGB;
	if (!_determine_swap_chain_format(swap_chain->surface, format, color_space, rdd_color_space)) {
		ERR_FAIL_V_MSG(ERR_CANT_CREATE, "Vulkan surface did not return any valid formats.");
	} else {
		swap_chain->format = format;
		swap_chain->color_space = color_space;
		swap_chain->rdd_color_space = rdd_color_space;
	}

	VkSwapchainCreateInfoKHR swap_create_info = {};
	swap_create_info.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
	swap_create_info.surface = surface->vk_surface;
	swap_create_info.minImageCount = desired_swapchain_images;
	swap_create_info.imageFormat = swap_chain->format;
	swap_create_info.imageColorSpace = swap_chain->color_space;
	swap_create_info.imageExtent = extent;
	swap_create_info.imageArrayLayers = 1;
	swap_create_info.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
	swap_create_info.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
	swap_create_info.preTransform = surface_transform_bits;
	switch (swap_create_info.preTransform) {
		case VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR:
			swap_chain->pre_transform_rotation_degrees = 0;
			break;
		case VK_SURFACE_TRANSFORM_ROTATE_90_BIT_KHR:
			swap_chain->pre_transform_rotation_degrees = 90;
			break;
		case VK_SURFACE_TRANSFORM_ROTATE_180_BIT_KHR:
			swap_chain->pre_transform_rotation_degrees = 180;
			break;
		case VK_SURFACE_TRANSFORM_ROTATE_270_BIT_KHR:
			swap_chain->pre_transform_rotation_degrees = 270;
			break;
		default:
			WARN_PRINT("Unexpected swap_create_info.preTransform = " + itos(swap_create_info.preTransform) + ".");
			swap_chain->pre_transform_rotation_degrees = 0;
			break;
	}
	swap_create_info.compositeAlpha = composite_alpha;
	swap_create_info.presentMode = present_mode;
	swap_create_info.clipped = true;
	err = device_functions.CreateSwapchainKHR(vk_device, &swap_create_info, VKC::get_allocation_callbacks(VK_OBJECT_TYPE_SWAPCHAIN_KHR), &swap_chain->vk_swapchain);
	ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, ERR_CANT_CREATE, vformat("Couldn't create Vulkan swapchain (VkResult error %d).", err));
	swap_chain->extent = Size2i(extent.width, extent.height);

#if defined(SWAPPY_FRAME_PACING_ENABLED)
	// V-Sync off: frames as fast as they come, which is also how a benchmark sees what one takes. Swappy stays out of it:
	// one that only holds nothing back still asks the screen for a rate, the one it started with.
	swap_chain->swappy_paced = swappy_frame_pacer_enable && present_mode != VK_PRESENT_MODE_IMMEDIATE_KHR;
	bool swappy_asks_frame_rate = false;
	if (swap_chain->swappy_paced) {
		SwappyVk_initAndGetRefreshCycleDuration(get_jni_env(), static_cast<OS_Android *>(OS::get_singleton())->get_godot_java()->get_activity(), physical_device,
				vk_device, swap_chain->vk_swapchain, &swap_chain->refresh_duration);
		SwappyVk_setWindow(vk_device, swap_chain->vk_swapchain, static_cast<OS_Android *>(OS::get_singleton())->get_native_window());
		_swappy_update_rate(swap_chain);
		SwappyVk_isEnabled(swap_chain->vk_swapchain, &swappy_asks_frame_rate);
	}
	static_cast<OS_Android *>(OS::get_singleton())->set_frame_pacer_asks_frame_rate(swappy_asks_frame_rate);
#endif

	uint32_t image_count = 0;
	err = device_functions.GetSwapchainImagesKHR(vk_device, swap_chain->vk_swapchain, &image_count, nullptr);
	ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, ERR_CANT_CREATE, vformat("Couldn't get Vulkan swapchain images (VkResult error %d).", err));

	swap_chain->images.resize(image_count);
	err = device_functions.GetSwapchainImagesKHR(vk_device, swap_chain->vk_swapchain, &image_count, swap_chain->images.ptr());
	ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, ERR_CANT_CREATE, vformat("Couldn't get Vulkan swapchain images (VkResult error %d).", err));

	VkImageViewCreateInfo view_create_info = {};
	view_create_info.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
	view_create_info.viewType = VK_IMAGE_VIEW_TYPE_2D;
	view_create_info.format = swap_chain->format;
	view_create_info.components.r = VK_COMPONENT_SWIZZLE_R;
	view_create_info.components.g = VK_COMPONENT_SWIZZLE_G;
	view_create_info.components.b = VK_COMPONENT_SWIZZLE_B;
	view_create_info.components.a = VK_COMPONENT_SWIZZLE_A;
	view_create_info.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
	view_create_info.subresourceRange.levelCount = 1;
	view_create_info.subresourceRange.layerCount = 1;

	swap_chain->image_views.reserve(image_count);

	VkImageView image_view;
	for (uint32_t i = 0; i < image_count; i++) {
		view_create_info.image = swap_chain->images[i];
		err = vkCreateImageView(vk_device, &view_create_info, VKC::get_allocation_callbacks(VK_OBJECT_TYPE_IMAGE_VIEW), &image_view);
		ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, ERR_CANT_CREATE, vformat("Couldn't create Vulkan image view for swapchain image (VkResult error %d).", err));

		swap_chain->image_views.push_back(image_view);
	}

	swap_chain->framebuffers.reserve(image_count);

	// Create the render pass for the chosen format.
	VkAttachmentDescription2KHR attachment = {};
	attachment.sType = VK_STRUCTURE_TYPE_ATTACHMENT_DESCRIPTION_2_KHR;
	attachment.format = format;
	attachment.samples = VK_SAMPLE_COUNT_1_BIT;
	attachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
	attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
	attachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
	attachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
	attachment.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
	attachment.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;

	VkAttachmentReference2KHR color_reference = {};
	color_reference.sType = VK_STRUCTURE_TYPE_ATTACHMENT_REFERENCE_2_KHR;
	color_reference.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

	VkSubpassDescription2KHR subpass = {};
	subpass.sType = VK_STRUCTURE_TYPE_SUBPASS_DESCRIPTION_2_KHR;
	subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
	subpass.colorAttachmentCount = 1;
	subpass.pColorAttachments = &color_reference;

	VkRenderPassCreateInfo2KHR pass_info = {};
	pass_info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO_2_KHR;
	pass_info.attachmentCount = 1;
	pass_info.pAttachments = &attachment;
	pass_info.subpassCount = 1;
	pass_info.pSubpasses = &subpass;

	VkRenderPass vk_render_pass = VK_NULL_HANDLE;
	err = _create_render_pass(vk_device, &pass_info, VKC::get_allocation_callbacks(VK_OBJECT_TYPE_RENDER_PASS), &vk_render_pass);
	ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, ERR_CANT_CREATE, vformat("Couldn't create Vulkan render pass for swapchain (VkResult error %d).", err));

	RenderPassInfo *render_pass_info = VersatileResource::allocate<RenderPassInfo>(resources_allocator);
	render_pass_info->vk_render_pass = vk_render_pass;

	DEV_ASSERT(swap_chain->render_pass.id == 0);
	swap_chain->render_pass = RenderPassID(render_pass_info);

	VkFramebufferCreateInfo fb_create_info = {};
	fb_create_info.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
	fb_create_info.renderPass = vk_render_pass;
	fb_create_info.attachmentCount = 1;
	fb_create_info.width = surface->width;
	fb_create_info.height = surface->height;
	fb_create_info.layers = 1;

	VkFramebuffer vk_framebuffer;
	for (uint32_t i = 0; i < image_count; i++) {
		fb_create_info.pAttachments = &swap_chain->image_views[i];
		err = vkCreateFramebuffer(vk_device, &fb_create_info, VKC::get_allocation_callbacks(VK_OBJECT_TYPE_FRAMEBUFFER), &vk_framebuffer);
		ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, ERR_CANT_CREATE, vformat("Couldn't create Vulkan framebuffer for swapchain image (VkResult error %d).", err));

		Framebuffer *framebuffer = memnew(Framebuffer);
		framebuffer->vk_framebuffer = vk_framebuffer;
		framebuffer->swap_chain_image = swap_chain->images[i];
		framebuffer->swap_chain_image_subresource_range = view_create_info.subresourceRange;
		swap_chain->framebuffers.push_back(RDD::FramebufferID(framebuffer));
	}

	VkSemaphore vk_semaphore = VK_NULL_HANDLE;
	for (uint32_t i = 0; i < image_count; i++) {
		VkSemaphoreCreateInfo create_info = {};
		create_info.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;

		err = vkCreateSemaphore(vk_device, &create_info, VKC::get_allocation_callbacks(VK_OBJECT_TYPE_SEMAPHORE), &vk_semaphore);
		ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, FAILED, vformat("Couldn't create Vulkan semaphore for swapchain image (VkResult error %d).", err));

		swap_chain->present_semaphores.push_back(vk_semaphore);
	}

	// Once everything's been created correctly, indicate the surface no longer needs to be resized.
	context_driver->surface_set_needs_resize(swap_chain->surface, false);

	return OK;
}

RDD::FramebufferID RenderingDeviceDriverVulkan::swap_chain_acquire_framebuffer(CommandQueueID p_cmd_queue, SwapChainID p_swap_chain, bool &r_resize_required) {
	DEV_ASSERT(p_cmd_queue);
	DEV_ASSERT(p_swap_chain);

	CommandQueue *command_queue = (CommandQueue *)(p_cmd_queue.id);
	SwapChain *swap_chain = (SwapChain *)(p_swap_chain.id);
	if ((swap_chain->vk_swapchain == VK_NULL_HANDLE) || context_driver->surface_get_needs_resize(swap_chain->surface)) {
		// The surface does not have a valid swap chain or it indicates it requires a resize.
		r_resize_required = true;
		return FramebufferID();
	}

	VkResult err;
	VkSemaphore semaphore = VK_NULL_HANDLE;
	uint32_t semaphore_index = 0;
	if (command_queue->free_image_semaphores.is_empty()) {
		// Add a new semaphore if none are free.
		VkSemaphoreCreateInfo create_info = {};
		create_info.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
		err = vkCreateSemaphore(vk_device, &create_info, VKC::get_allocation_callbacks(VK_OBJECT_TYPE_SEMAPHORE), &semaphore);
		ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, FramebufferID(), vformat("Couldn't create Vulkan semaphore for acquiring swapchain image (VkResult error %d).", err));

		semaphore_index = command_queue->image_semaphores.size();
		command_queue->image_semaphores.push_back(semaphore);
		command_queue->image_semaphores_swap_chains.push_back(swap_chain);
	} else {
		// Pick a free semaphore.
		uint32_t free_index = command_queue->free_image_semaphores.size() - 1;
		semaphore_index = command_queue->free_image_semaphores[free_index];
		command_queue->image_semaphores_swap_chains[semaphore_index] = swap_chain;
		command_queue->free_image_semaphores.remove_at(free_index);
		semaphore = command_queue->image_semaphores[semaphore_index];
	}

	// Store in the swap chain the acquired semaphore.
	swap_chain->command_queues_acquired.push_back(command_queue);
	swap_chain->command_queues_acquired_semaphores.push_back(semaphore_index);

	const uint64_t wait_start = OS::get_singleton()->get_ticks_usec();
	err = device_functions.AcquireNextImageKHR(vk_device, swap_chain->vk_swapchain, UINT64_MAX, semaphore, VK_NULL_HANDLE, &swap_chain->image_index);
	OS::get_singleton()->add_frame_wait(OS::get_singleton()->get_ticks_usec() - wait_start);
	if (err == VK_ERROR_OUT_OF_DATE_KHR) {
		// Out of date leaves the semaphore in a signaled state that will never finish, so it's necessary to recreate it.
		bool semaphore_recreated = _recreate_image_semaphore(command_queue, semaphore_index, true);
		ERR_FAIL_COND_V_MSG(!semaphore_recreated, FramebufferID(), "Couldn't recreate Vulkan semaphore after swapchain becoming out of date.");

		// Swap chain is out of date and must be recreated.
		r_resize_required = true;
		return FramebufferID();
	} else if (err != VK_SUCCESS && err != VK_SUBOPTIMAL_KHR) {
		// Swap chain failed to present but the reason is unknown.
		// Refer to the comment in command_queue_present() as to why VK_SUBOPTIMAL_KHR is handled the same as VK_SUCCESS.
		return FramebufferID();
	}

	// Indicate the command queue should wait on these semaphores on the next submission and that it should
	// indicate they're free again on the next fence.
	command_queue->pending_semaphores_for_execute.push_back(semaphore_index);
	command_queue->pending_semaphores_for_fence.push_back(semaphore_index);

	// Return the corresponding framebuffer to the new current image.
	FramebufferID framebuffer_id = swap_chain->framebuffers[swap_chain->image_index];
	Framebuffer *framebuffer = (Framebuffer *)(framebuffer_id.id);
	framebuffer->swap_chain_acquired = true;
	return framebuffer_id;
}

RDD::RenderPassID RenderingDeviceDriverVulkan::swap_chain_get_render_pass(SwapChainID p_swap_chain) {
	DEV_ASSERT(p_swap_chain.id != 0);

	SwapChain *swap_chain = (SwapChain *)(p_swap_chain.id);
	return swap_chain->render_pass;
}

Size2i RenderingDeviceDriverVulkan::swap_chain_get_extent(SwapChainID p_swap_chain) {
	DEV_ASSERT(p_swap_chain.id != 0);

	SwapChain *swap_chain = (SwapChain *)(p_swap_chain.id);
	return swap_chain->extent;
}

int RenderingDeviceDriverVulkan::swap_chain_get_pre_rotation_degrees(SwapChainID p_swap_chain) {
	DEV_ASSERT(p_swap_chain.id != 0);

	SwapChain *swap_chain = (SwapChain *)(p_swap_chain.id);
	return swap_chain->pre_transform_rotation_degrees;
}

RDD::DataFormat RenderingDeviceDriverVulkan::swap_chain_get_format(SwapChainID p_swap_chain) {
	DEV_ASSERT(p_swap_chain.id != 0);

	SwapChain *swap_chain = (SwapChain *)(p_swap_chain.id);
	switch (swap_chain->format) {
		case VK_FORMAT_B8G8R8A8_UNORM:
			return DATA_FORMAT_B8G8R8A8_UNORM;
		case VK_FORMAT_R8G8B8A8_UNORM:
			return DATA_FORMAT_R8G8B8A8_UNORM;
		case VK_FORMAT_R16G16B16A16_SFLOAT:
			return DATA_FORMAT_R16G16B16A16_SFLOAT;
		case VK_FORMAT_A2R10G10B10_UNORM_PACK32:
			return DATA_FORMAT_A2R10G10B10_UNORM_PACK32;
		case VK_FORMAT_A2B10G10R10_UNORM_PACK32:
			return DATA_FORMAT_A2B10G10R10_UNORM_PACK32;
		default:
			DEV_ASSERT(false && "Unknown swap chain format.");
			return DATA_FORMAT_MAX;
	}
}

RDD::ColorSpace RenderingDeviceDriverVulkan::swap_chain_get_color_space(SwapChainID p_swap_chain) {
	DEV_ASSERT(p_swap_chain.id != 0);

	SwapChain *swap_chain = (SwapChain *)(p_swap_chain.id);
	return swap_chain->rdd_color_space;
}

bool RenderingDeviceDriverVulkan::swap_chain_get_hdr_output_supported(SwapChainID p_swap_chain) {
	DEV_ASSERT(p_swap_chain.id != 0);

	SwapChain *swap_chain = (SwapChain *)(p_swap_chain.id);
	RenderingContextDriverVulkan::Surface *surface = (RenderingContextDriverVulkan::Surface *)(swap_chain->surface);
	const RenderingContextDriverVulkan::Functions &functions = context_driver->functions_get();

	// Retrieve the formats supported by the surface.
	uint32_t format_count = 0;
	TightLocalVector<VkSurfaceFormatKHR> formats;
	while (true) {
		VkResult err = functions.GetPhysicalDeviceSurfaceFormatsKHR(physical_device, surface->vk_surface, &format_count, nullptr);
		ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, false, vformat("Couldn't retrieve Vulkan surface formats (VkResult error %d).", err));

		formats.resize(format_count);
		err = functions.GetPhysicalDeviceSurfaceFormatsKHR(physical_device, surface->vk_surface, &format_count, formats.ptr());
		if (err == VK_SUCCESS) {
			break;
		}

		ERR_FAIL_COND_V_MSG(err != VK_INCOMPLETE, false, vformat("Couldn't retrieve Vulkan surface formats (VkResult error %d).", err));
	}
	formats.resize(format_count);

	// If the format list includes just one entry of VK_FORMAT_UNDEFINED, the surface has no preferred format.
	// Just to be safe, we assume this means HDR will not be supported.
	if (format_count == 1 && formats[0].format == VK_FORMAT_UNDEFINED) {
		return false;
	}

	bool colorspace_supported = context_driver->is_colorspace_supported();

	// Determine which formats to prefer based on the requested capabilities.
	// Our preferred HDR format is 16-bit float + extended linear; HDR10 counts too (frame generation, Android).
	FixedVector<FormatCandidate, 8> hdr_formats;
	// Not where the window system manages the colour space (Wayland): it is told scRGB, not PQ.
	if (colorspace_supported && !context_driver->is_colorspace_externally_managed()) {
		_push_hdr10_candidates(hdr_formats);
	}
	if (context_driver->is_colorspace_externally_managed()) {
		// When the colorspace is managed externally to the driver we need to disable its color management.
		// The colorspace which disables color management is VK_COLOR_SPACE_PASS_THROUGH_EXT.
		hdr_formats.push_back({ VK_FORMAT_R16G16B16A16_SFLOAT, VK_COLOR_SPACE_PASS_THROUGH_EXT, COLOR_SPACE_REC709_LINEAR });

		// SRGB_NONLINEAR_KHR is required for some NVIDIA drivers that support HDR output but do not support PASS_THROUGH_EXT.
		hdr_formats.push_back({ VK_FORMAT_R16G16B16A16_SFLOAT, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR, COLOR_SPACE_REC709_LINEAR });
	} else if (colorspace_supported) {
		hdr_formats.push_back({ VK_FORMAT_R16G16B16A16_SFLOAT, VK_COLOR_SPACE_EXTENDED_SRGB_LINEAR_EXT, COLOR_SPACE_REC709_LINEAR });
	} else {
		return false;
	}

	for (const FormatCandidate &candidate : hdr_formats) {
		for (uint32_t i = 0; i < format_count; i++) {
			if (formats[i].format == candidate.format && formats[i].colorSpace == candidate.colorspace) {
				return true;
			}
		}
	}

	return false;
}

#ifdef SWAPPY_FRAME_PACING_ENABLED
void RenderingDeviceDriverVulkan::_swappy_update_rate(const SwapChain *p_swap_chain) {
	enum SwappyModes {
		PIPELINE_FORCED_ON,
		AUTO_FPS_PIPELINE_FORCED_ON,
		AUTO_FPS_AUTO_PIPELINE,
	};

	// Not from the refresh rate the screen has now: Swappy asks the screen for the rate this gives, so a phone that
	// starts at 60 Hz would never leave it.
	const float frame_rate = static_cast<OS_Android *>(OS::get_singleton())->get_preferred_frame_rate();
	SwappyVk_setSwapIntervalNS(vk_device, p_swap_chain->vk_swapchain, frame_rate > 0.0f ? uint64_t(1000000000.0 / frame_rate) : p_swap_chain->refresh_duration);

	// Swappy counts the time between two frames as work. Where frames are drawn only when something changes (the editor,
	// low processor mode: no rate preferred), it would take the pauses for a slow project and lower the rate.
	switch (frame_rate > 0.0f ? swappy_mode : uint8_t(PIPELINE_FORCED_ON)) {
		case PIPELINE_FORCED_ON:
			SwappyVk_setAutoSwapInterval(false);
			SwappyVk_setAutoPipelineMode(false);
			break;
		case AUTO_FPS_PIPELINE_FORCED_ON:
			SwappyVk_setAutoSwapInterval(true);
			SwappyVk_setAutoPipelineMode(false);
			break;
		case AUTO_FPS_AUTO_PIPELINE:
			SwappyVk_setAutoSwapInterval(true);
			SwappyVk_setAutoPipelineMode(true);
			break;
	}
}
#endif

void RenderingDeviceDriverVulkan::swap_chain_set_max_fps(SwapChainID p_swap_chain, int p_max_fps) {
	DEV_ASSERT(p_swap_chain.id != 0);

#ifdef SWAPPY_FRAME_PACING_ENABLED
	const SwapChain *swap_chain = (const SwapChain *)(p_swap_chain.id);
	if (swap_chain->swappy_paced) {
		_swappy_update_rate(swap_chain);
	}
#endif
}

void RenderingDeviceDriverVulkan::swap_chain_free(SwapChainID p_swap_chain) {
	DEV_ASSERT(p_swap_chain.id != 0);

	SwapChain *swap_chain = (SwapChain *)(p_swap_chain.id);
	_swap_chain_release(swap_chain);

	memdelete(swap_chain);
}

/*********************/
/**** FRAMEBUFFER ****/
/*********************/

RDD::FramebufferID RenderingDeviceDriverVulkan::framebuffer_create(RenderPassID p_render_pass, VectorView<TextureID> p_attachments, uint32_t p_width, uint32_t p_height) {
	RenderPassInfo *render_pass = (RenderPassInfo *)(p_render_pass.id);

	uint32_t fragment_density_map_offsets_layers = 0;
	VkImageView *vk_img_views = ALLOCA_ARRAY(VkImageView, p_attachments.size());
	for (uint32_t i = 0; i < p_attachments.size(); i++) {
		const TextureInfo *texture = (const TextureInfo *)p_attachments[i].id;
		vk_img_views[i] = texture->vk_view;
	}

	VkFramebufferCreateInfo framebuffer_create_info = {};
	framebuffer_create_info.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
	framebuffer_create_info.renderPass = render_pass->vk_render_pass;
	framebuffer_create_info.attachmentCount = p_attachments.size();
	framebuffer_create_info.pAttachments = vk_img_views;
	framebuffer_create_info.width = p_width;
	framebuffer_create_info.height = p_height;
	framebuffer_create_info.layers = 1;

	VkFramebuffer vk_framebuffer = VK_NULL_HANDLE;
	VkResult err = vkCreateFramebuffer(vk_device, &framebuffer_create_info, VKC::get_allocation_callbacks(VK_OBJECT_TYPE_FRAMEBUFFER), &vk_framebuffer);
	ERR_FAIL_COND_V_MSG(err, FramebufferID(), vformat("Couldn't create Vulkan framebuffer (VkResult error %d).", err));

#if PRINT_NATIVE_COMMANDS
	print_line(vformat("vkCreateFramebuffer 0x%uX with %d attachments", uint64_t(vk_framebuffer), p_attachments.size()));
	for (uint32_t i = 0; i < p_attachments.size(); i++) {
		const TextureInfo *attachment_info = (const TextureInfo *)p_attachments[i].id;
		print_line(vformat("  Attachment #%d: IMAGE 0x%uX VIEW 0x%uX", i, uint64_t(attachment_info->vk_view_create_info.image), uint64_t(attachment_info->vk_view)));
	}
#endif

	Framebuffer *framebuffer = memnew(Framebuffer);
	framebuffer->vk_framebuffer = vk_framebuffer;
	framebuffer->fragment_density_map_offsets_layers = fragment_density_map_offsets_layers;
	return FramebufferID(framebuffer);
}

void RenderingDeviceDriverVulkan::framebuffer_free(FramebufferID p_framebuffer) {
	Framebuffer *framebuffer = (Framebuffer *)(p_framebuffer.id);
	vkDestroyFramebuffer(vk_device, framebuffer->vk_framebuffer, VKC::get_allocation_callbacks(VK_OBJECT_TYPE_FRAMEBUFFER));
	memdelete(framebuffer);
}

/****************/
/**** SHADER ****/
/****************/

static VkShaderStageFlagBits RD_STAGE_TO_VK_SHADER_STAGE_BITS[RDD::SHADER_STAGE_MAX] = {
	VK_SHADER_STAGE_VERTEX_BIT,
	VK_SHADER_STAGE_FRAGMENT_BIT,
	VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT,
	VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT,
	VK_SHADER_STAGE_COMPUTE_BIT,
	VK_SHADER_STAGE_RAYGEN_BIT_KHR,
	VK_SHADER_STAGE_ANY_HIT_BIT_KHR,
	VK_SHADER_STAGE_CLOSEST_HIT_BIT_KHR,
	VK_SHADER_STAGE_MISS_BIT_KHR,
	VK_SHADER_STAGE_INTERSECTION_BIT_KHR,
	VK_SHADER_STAGE_TASK_BIT_EXT,
	VK_SHADER_STAGE_MESH_BIT_EXT,
	VK_SHADER_STAGE_CALLABLE_BIT_KHR,
};

// Our glslang knows GL_NV_compute_shader_derivatives only and writes OpExtension "SPV_NV_compute_shader_derivatives".
// VK_KHR_compute_shader_derivatives takes the same capabilities (ComputeDerivativeGroupQuadsKHR is the NV value) under
// SPV_KHR_compute_shader_derivatives, so with only the KHR extension enabled the string is renamed in place: both
// strings take 9 words with their terminator.
void RenderingDeviceDriverVulkan::_spirv_rename_compute_derivatives_extension(Vector<uint8_t> &r_spirv) {
	static const char nv_name[] = "SPV_NV_compute_shader_derivatives";
	static const char khr_name[] = "SPV_KHR_compute_shader_derivatives";
	static_assert((sizeof(nv_name) + 3) / 4 == (sizeof(khr_name) + 3) / 4);
	const uint32_t word_count = r_spirv.size() / 4;
	if (word_count < 5) {
		return;
	}
	uint32_t *words = reinterpret_cast<uint32_t *>(r_spirv.ptrw());
	uint32_t w = 5; // After the header.
	while (w < word_count) {
		const uint32_t opcode = words[w] & 0xffff;
		const uint32_t length = words[w] >> 16;
		if (length == 0 || w + length > word_count) {
			return;
		}
		if (opcode == 10 /* OpExtension */ && (length - 1) * 4 >= sizeof(khr_name) && strcmp(reinterpret_cast<const char *>(&words[w + 1]), nv_name) == 0) {
			char *dst = reinterpret_cast<char *>(&words[w + 1]);
			memset(dst, 0, (length - 1) * 4);
			memcpy(dst, khr_name, sizeof(khr_name));
			return;
		}
		if (opcode == 54 /* OpFunction */) {
			return; // Extensions come before any function.
		}
		w += length;
	}
}

// See moltenvk_msl32_fences_unsupported. SPIRV-Cross before MSL 3.2 wrote OpMemoryBarrier in a compute shader as
// threadgroup_barrier() (simdgroup_barrier() below workgroup scope) with the barrier's memory flags, and a Coherent
// variable as volatile: what MoltenVK produced up to 1.3, and what Metal takes on Intel and AMD GPUs. Here:
// - OpMemoryBarrier S M right before OpControlBarrier E S2 M2, where M holds every storage class of M2 (the GLSL pairs
//   groupMemoryBarrier(); barrier(); and memoryBarrierShared(); barrier();): the memory barrier is dropped and the
//   control barrier takes M and the wider of S and S2, one threadgroup_barrier() with all the flags. Other pairs keep
//   two barriers, as below.
// - any other OpMemoryBarrier S M becomes OpControlBarrier S S M. SPIRV-Cross uses the wider of the execution and
//   memory scopes and writes no fence once an execution scope is given, so this is the pre-3.2 barrier exactly. Vulkan
//   would refuse a Device execution scope, but this SPIR-V only goes to SPIRV-Cross.
// - Coherent decorations become Volatile, the pre-3.2 reading of Coherent.
// Other stages keep their memory barriers: SPIRV-Cross writes nothing for them outside compute and tessellation.
void RenderingDeviceDriverVulkan::_spirv_lower_msl32_memory_ops(Vector<uint8_t> &r_spirv, bool p_compute) {
	const uint32_t word_count = r_spirv.size() / 4;
	if (word_count < 5) {
		return;
	}
	const uint32_t *words = reinterpret_cast<const uint32_t *>(r_spirv.ptr());

	constexpr uint32_t OP_CONSTANT = 43;
	constexpr uint32_t OP_DECORATE = 71;
	constexpr uint32_t OP_MEMBER_DECORATE = 72;
	constexpr uint32_t OP_CONTROL_BARRIER = 224;
	constexpr uint32_t OP_MEMORY_BARRIER = 225;
	constexpr uint32_t DECORATION_VOLATILE = 21;
	constexpr uint32_t DECORATION_COHERENT = 23;
	// Storage class bits of a memory semantics mask (Uniform, Subgroup, Workgroup, CrossWorkgroup, AtomicCounter, Image,
	// Output); the low bits are the ordering.
	constexpr uint32_t STORAGE_CLASS_SEMANTICS = 0x40 | 0x80 | 0x100 | 0x200 | 0x400 | 0x800 | 0x1000;

	// First pass: anything to do, and the 32-bit constants that scopes and semantics name.
	HashMap<uint32_t, uint32_t> constants;
	bool found = false;
	for (uint32_t w = 5; w < word_count;) {
		const uint32_t opcode = words[w] & 0xffff;
		const uint32_t length = words[w] >> 16;
		if (length == 0 || w + length > word_count) {
			return; // Malformed: left to the driver to report.
		}
		if (opcode == OP_CONSTANT && length == 4) {
			constants[words[w + 2]] = words[w + 3];
		} else if ((opcode == OP_DECORATE && length >= 3 && words[w + 2] == DECORATION_COHERENT) ||
				(opcode == OP_MEMBER_DECORATE && length >= 4 && words[w + 3] == DECORATION_COHERENT) ||
				(p_compute && opcode == OP_MEMORY_BARRIER && length == 3)) {
			found = true;
		}
		w += length;
	}
	if (!found) {
		return;
	}

	LocalVector<uint32_t> out;
	out.reserve(word_count + 16);
	for (uint32_t w = 0; w < 5; w++) {
		out.push_back(words[w]);
	}
	for (uint32_t w = 5; w < word_count;) {
		const uint32_t opcode = words[w] & 0xffff;
		const uint32_t length = words[w] >> 16;
		if (opcode == OP_DECORATE && length >= 3 && words[w + 2] == DECORATION_COHERENT) {
			out.push_back(words[w]);
			out.push_back(words[w + 1]);
			out.push_back(DECORATION_VOLATILE);
			for (uint32_t k = 3; k < length; k++) {
				out.push_back(words[w + k]);
			}
		} else if (opcode == OP_MEMBER_DECORATE && length >= 4 && words[w + 3] == DECORATION_COHERENT) {
			out.push_back(words[w]);
			out.push_back(words[w + 1]);
			out.push_back(words[w + 2]);
			out.push_back(DECORATION_VOLATILE);
			for (uint32_t k = 4; k < length; k++) {
				out.push_back(words[w + k]);
			}
		} else if (p_compute && opcode == OP_MEMORY_BARRIER && length == 3) {
			const uint32_t scope_id = words[w + 1];
			const uint32_t semantics_id = words[w + 2];
			const uint32_t next = w + length;
			if (next + 4 <= word_count && words[next] == ((4u << 16) | OP_CONTROL_BARRIER)) {
				const uint32_t *scope = constants.getptr(scope_id);
				const uint32_t *semantics = constants.getptr(semantics_id);
				const uint32_t *next_scope = constants.getptr(words[next + 2]);
				const uint32_t *next_semantics = constants.getptr(words[next + 3]);
				if (scope && semantics && next_scope && next_semantics && (*next_semantics & STORAGE_CLASS_SEMANTICS & ~*semantics) == 0) {
					out.push_back(words[next]);
					out.push_back(words[next + 1]);
					out.push_back(*scope < *next_scope ? scope_id : words[next + 2]); // Smaller value: wider scope.
					out.push_back(semantics_id);
					w = next + 4;
					continue;
				}
			}
			out.push_back((4u << 16) | OP_CONTROL_BARRIER);
			out.push_back(scope_id);
			out.push_back(scope_id);
			out.push_back(semantics_id);
		} else {
			for (uint32_t k = 0; k < length; k++) {
				out.push_back(words[w + k]);
			}
		}
		w += length;
	}

	r_spirv.resize(out.size() * 4);
	memcpy(r_spirv.ptrw(), out.ptr(), out.size() * 4);
}

RDD::ShaderID RenderingDeviceDriverVulkan::shader_create_from_container(const Ref<RenderingShaderContainer> &p_shader_container, const Vector<ImmutableSampler> &p_immutable_samplers) {
	ShaderReflection shader_refl = p_shader_container->get_shader_reflection();
	ShaderInfo shader_info;
	shader_info.name = p_shader_container->shader_name.get_data();

	// Raster visibility is reflected as vertex + fragment for every raster stage (rendering_shader_container.cpp), so
	// the vertex and mesh shading variants of a shader share set layouts; vertex visibility covers task and mesh, and in
	// uniform sets compute too (SUPPORTS_RASTER_SETS_IN_COMPUTE).
	VkShaderStageFlags vertex_visibility = VK_SHADER_STAGE_VERTEX_BIT;
	if (mesh_shader_capabilities.supported) {
		vertex_visibility |= VK_SHADER_STAGE_MESH_BIT_EXT;
		if (mesh_shader_capabilities.task_supported) {
			vertex_visibility |= VK_SHADER_STAGE_TASK_BIT_EXT;
		}
	}

	for (uint32_t i = 0; i < SHADER_STAGE_MAX; i++) {
		if (shader_refl.push_constant_stages.has_flag((ShaderStage)(1 << i))) {
			shader_info.vk_push_constant_stages |= i == SHADER_STAGE_VERTEX ? vertex_visibility : RD_STAGE_TO_VK_SHADER_STAGE_BITS[i];
		}
	}

	const uint32_t layout_key[] = { uint32_t(shader_refl.uniform_sets.size()), shader_refl.push_constant_size, uint32_t(shader_info.vk_push_constant_stages) };
	shader_info.layout_hash = _pipeline_cache_key_add(0, layout_key, sizeof(layout_key));

	// Set bindings.
	static constexpr uint32_t VK_UNBOUNDED_DESCRIPTOR_COUNT = 128000;
	Vector<Vector<VkDescriptorSetLayoutBinding>> vk_set_bindings;
	vk_set_bindings.resize(shader_refl.uniform_sets.size());
	for (uint32_t i = 0; i < shader_refl.uniform_sets.size(); i++) {
		for (uint32_t j = 0; j < shader_refl.uniform_sets[i].size(); j++) {
			const ShaderUniform &uniform = shader_refl.uniform_sets[i][j];
			VkDescriptorSetLayoutBinding layout_binding = {};
			layout_binding.binding = uniform.binding;
			layout_binding.descriptorCount = 1;
			for (uint32_t k = 0; k < SHADER_STAGE_MAX; k++) {
				if ((uniform.stages.has_flag(ShaderStage(1U << k)))) {
					layout_binding.stageFlags |= k == SHADER_STAGE_VERTEX ? (vertex_visibility | VK_SHADER_STAGE_COMPUTE_BIT) : RD_STAGE_TO_VK_SHADER_STAGE_BITS[k];
				}
			}

			switch (uniform.type) {
				case UNIFORM_TYPE_SAMPLER: {
					layout_binding.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER;
					layout_binding.descriptorCount = uniform.length;
					// Immutable samplers: here they get set in the layoutbinding, given that they will not be changed later.
					int immutable_bind_index = -1;
					if (immutable_samplers_enabled && p_immutable_samplers.size() > 0) {
						for (int k = 0; k < p_immutable_samplers.size(); k++) {
							if (p_immutable_samplers[k].binding == layout_binding.binding) {
								immutable_bind_index = k;
								break;
							}
						}
						if (immutable_bind_index >= 0) {
							layout_binding.pImmutableSamplers = (VkSampler *)&p_immutable_samplers[immutable_bind_index].ids[0].id;
						}
					}
				} break;
				case UNIFORM_TYPE_SAMPLER_WITH_TEXTURE: {
					layout_binding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
					// For unbounded arrays (bindless), use a large max count.
					layout_binding.descriptorCount = uniform.unbounded ? VK_UNBOUNDED_DESCRIPTOR_COUNT : uniform.length;
				} break;
				case UNIFORM_TYPE_TEXTURE: {
					layout_binding.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
					layout_binding.descriptorCount = uniform.unbounded ? VK_UNBOUNDED_DESCRIPTOR_COUNT : uniform.length;
				} break;
				case UNIFORM_TYPE_IMAGE: {
					layout_binding.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
					layout_binding.descriptorCount = uniform.length;
				} break;
				case UNIFORM_TYPE_TEXTURE_BUFFER: {
					layout_binding.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER;
					layout_binding.descriptorCount = uniform.length;
				} break;
				case UNIFORM_TYPE_IMAGE_BUFFER: {
					layout_binding.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER;
				} break;
				case UNIFORM_TYPE_UNIFORM_BUFFER: {
					layout_binding.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
				} break;
				case UNIFORM_TYPE_UNIFORM_BUFFER_DYNAMIC: {
					layout_binding.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
				} break;
				case UNIFORM_TYPE_STORAGE_BUFFER: {
					layout_binding.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
				} break;
				case UNIFORM_TYPE_STORAGE_BUFFER_DYNAMIC: {
					layout_binding.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC;
				} break;
				case UNIFORM_TYPE_INPUT_ATTACHMENT: {
					layout_binding.descriptorType = VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT;
					layout_binding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT; // The only stage that may read one, whatever the set shares.
				} break;
				case UNIFORM_TYPE_ACCELERATION_STRUCTURE: {
					// Every TLAS is partitioned in that mode, and its descriptor type differs (shaders don't).
					layout_binding.descriptorType = ptlas_capabilities.enabled ? VK_DESCRIPTOR_TYPE_PARTITIONED_ACCELERATION_STRUCTURE_NV : VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR;
				} break;
				default: {
					DEV_ASSERT(false);
				}
			}

			vk_set_bindings.write[i].push_back(layout_binding);
			const uint32_t binding_key[] = { i, layout_binding.binding, uint32_t(layout_binding.descriptorType), layout_binding.descriptorCount, uint32_t(layout_binding.stageFlags), uint32_t(uniform.unbounded) };
			shader_info.layout_hash = _pipeline_cache_key_add(shader_info.layout_hash, binding_key, sizeof(binding_key));
			if (layout_binding.pImmutableSamplers != nullptr) {
				shader_info.layout_hash = _pipeline_cache_key_add(shader_info.layout_hash, layout_binding.pImmutableSamplers, sizeof(VkSampler));
			}
		}
	}

	// Modules.
	VkResult res;
	String error_text;
	VkShaderModule vk_module;
	PackedByteArray decoded_spirv;

	// Check if any stage is a raytracing stage (RESPV is not compatible with raytracing shaders)
	bool has_raytracing_stages = false;
	for (int stage_idx = 0; stage_idx < shader_refl.stages_vector.size(); stage_idx++) {
		ShaderStage stage = shader_refl.stages_vector[stage_idx];
		if (stage == ShaderStage::SHADER_STAGE_RAYGEN ||
				stage == ShaderStage::SHADER_STAGE_ANY_HIT ||
				stage == ShaderStage::SHADER_STAGE_CLOSEST_HIT ||
				stage == ShaderStage::SHADER_STAGE_MISS ||
				stage == ShaderStage::SHADER_STAGE_INTERSECTION ||
				stage == ShaderStage::SHADER_STAGE_CALLABLE) {
			has_raytracing_stages = true;
			break;
		}
	}

	const bool use_respv = (RESPV_ENABLED == 1) && !shader_container_format.get_debug_info_enabled() && !has_raytracing_stages;
	const bool store_respv = use_respv && !shader_refl.specialization_constants.is_empty();
	const int64_t stage_count = shader_refl.stages_vector.size();
	shader_info.vk_stages_create_info.reserve(stage_count);
	shader_info.original_stage_size.reserve(stage_count);

#if RECORD_PIPELINE_STATISTICS
	shader_info.spirv_stage_bytes.reserve(stage_count);
#endif

	if (store_respv) {
		static SafeNumeric<uint64_t> respv_serials;
		shader_info.respv_stages.resize(stage_count);
		shader_info.respv_serial = respv_serials.increment();
	}

	for (int i = 0; i < stage_count; i++) {
		const RenderingShaderContainer::Shader &shader = p_shader_container->shaders[i];
		const PackedStage packed = { shader.code_compressed_bytes, shader.code_compression_flags, shader.code_decompressed_size };
		if (!_unpack_stage(packed, decoded_spirv)) {
			error_text = vformat("Malformed code on shader stage %s.", String(SHADER_STAGE_NAMES[shader_refl.stages_vector[i]]));
			break;
		}

		shader_info.original_stage_size.push_back(decoded_spirv.size());
		shader_info.spirv_hash = _pipeline_cache_key_add(shader_info.spirv_hash, decoded_spirv.ptr(), decoded_spirv.size());

		switch (shader_refl.stages_vector[i]) {
			case SHADER_STAGE_RAYGEN:
			case SHADER_STAGE_ANY_HIT:
			case SHADER_STAGE_CLOSEST_HIT:
			case SHADER_STAGE_MISS:
			case SHADER_STAGE_INTERSECTION:
			case SHADER_STAGE_CALLABLE: {
				SPIRVConstantBits constant_bits;
				if (!constant_bits.parse((const uint32_t *)decoded_spirv.ptr(), decoded_spirv.size() / sizeof(uint32_t))) {
					shader_info.stage_constant_bits.clear(); // Every bit counts, in every stage.
				} else if (shader_info.stage_constant_bits.size() == uint32_t(i)) {
					shader_info.stage_constant_bits.push_back(constant_bits);
				}
			} break;
			default:
				break;
		}

		const ShaderStage rd_stage = shader_refl.stages_vector[i];
		const bool raster_stage = rd_stage == SHADER_STAGE_VERTEX || rd_stage == SHADER_STAGE_FRAGMENT || rd_stage == SHADER_STAGE_TESSELATION_CONTROL || rd_stage == SHADER_STAGE_TESSELATION_EVALUATION;

		if (moltenvk_msl32_fences_unsupported) {
			_spirv_lower_msl32_memory_ops(decoded_spirv, rd_stage == SHADER_STAGE_COMPUTE);
		}

		if (use_respv && (rd_stage != SHADER_STAGE_COMPUTE || !store_respv)) { // (A compute stage with constants is built from its plain module.)
			const bool inline_data = store_respv || (RESPV_ONLY_INLINE_SHADERS_WITH_SPEC_CONSTANTS == 0);
			respv::Shader respv_shader(decoded_spirv.ptr(), decoded_spirv.size(), inline_data);
			if (respv_shader.empty()) {
#if RESPV_VERBOSE
				print_line("re-spirv failed to parse the shader, skipping optimization.");
#endif
			} else if (store_respv) {
				shader_info.respv_stages[i] = packed;
			} else {
				std::vector<uint8_t> respv_optimized_data;
				if (respv::Optimizer::run(respv_shader, nullptr, 0, respv_optimized_data)) {
#if RESPV_VERBOSE
					print_line(vformat("re-spirv transformed the shader from %d bytes to %d bytes.", decoded_spirv.size(), respv_optimized_data.size()));
#endif
					decoded_spirv.resize(respv_optimized_data.size());
					memcpy(decoded_spirv.ptrw(), respv_optimized_data.data(), respv_optimized_data.size());
				} else {
#if RESPV_VERBOSE
					print_line("re-spirv failed to optimize the shader.");
#endif
				}
			}
		}

#if RECORD_PIPELINE_STATISTICS
		shader_info.spirv_stage_bytes.push_back(decoded_spirv);
#endif

		if (shader_capabilities.compute_derivatives_khr && shader_refl.stages_vector[i] == SHADER_STAGE_COMPUTE) {
			_spirv_rename_compute_derivatives_extension(decoded_spirv);
		}

		Aftermath::get_singleton()->register_shader(AFTERMATH_SHADER_SPIRV, decoded_spirv.ptr(), decoded_spirv.size());

		// A raster stage that re-spirv specializes never builds a pipeline from this module: every pipeline gets a
		// module of its own specialized SPIR-V (render_pipeline_create()), which makes one from respv_stages in
		// the rare case re-spirv fails. The module only held the driver's copy of the SPIR-V, for every material
		// variant loaded (about 180 MB on a CPU device in the landscape bench), so it is not made. Compute and ray
		// tracing stages (raygen, hit, miss, intersection) are built from this module directly, so they keep it: a
		// ray tracing pipeline given a null module traced garbage or hung the GPU.
		const bool module_deferred = store_respv && raster_stage && !shader_info.respv_stages[i].code.is_empty();
		vk_module = VK_NULL_HANDLE;
		if (!module_deferred) {
			VkShaderModuleCreateInfo shader_module_create_info = {};
			shader_module_create_info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
			shader_module_create_info.codeSize = decoded_spirv.size();
			shader_module_create_info.pCode = (const uint32_t *)(decoded_spirv.ptr());

			res = vkCreateShaderModule(vk_device, &shader_module_create_info, VKC::get_allocation_callbacks(VK_OBJECT_TYPE_SHADER_MODULE), &vk_module);
			if (res != VK_SUCCESS) {
				error_text = vformat("Error (%d) creating module for shader stage %s.", res, String(SHADER_STAGE_NAMES[shader_refl.stages_vector[i]]));
				break;
			}
		}

		VkPipelineShaderStageCreateInfo create_info = {};
		create_info.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
		create_info.stage = RD_STAGE_TO_VK_SHADER_STAGE_BITS[shader_refl.stages_vector[i]];
		create_info.module = vk_module;
		create_info.pName = "main";
		shader_info.vk_stages_create_info.push_back(create_info);
	}

	// Descriptor sets.
	if (error_text.is_empty()) {
		// For Adreno 5XX driver bug.
		VkDescriptorSetLayoutBinding placeholder_binding = {};
		placeholder_binding.binding = 0;
		placeholder_binding.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
		placeholder_binding.descriptorCount = 1;
		placeholder_binding.stageFlags = VK_SHADER_STAGE_ALL;

		for (uint32_t i = 0; i < shader_refl.uniform_sets.size(); i++) {
			// Check if any binding in this set is unbounded.
			bool has_unbounded = false;
			for (uint32_t j = 0; j < shader_refl.uniform_sets[i].size(); j++) {
				if (shader_refl.uniform_sets[i][j].unbounded) {
					has_unbounded = true;
					break;
				}
			}

			// Create binding flags for unbounded descriptors.
			Vector<VkDescriptorBindingFlags> binding_flags;
			VkDescriptorSetLayoutBindingFlagsCreateInfo binding_flags_info = {};
			if (has_unbounded && descriptor_indexing_capabilities.descriptor_binding_partially_bound) {
				binding_flags.resize(vk_set_bindings[i].size());
				for (uint32_t j = 0; j < shader_refl.uniform_sets[i].size(); j++) {
					if (shader_refl.uniform_sets[i][j].unbounded) {
						binding_flags.write[j] = VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT |
								VK_DESCRIPTOR_BINDING_VARIABLE_DESCRIPTOR_COUNT_BIT;
					} else {
						binding_flags.write[j] = 0;
					}
				}
				binding_flags_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO;
				binding_flags_info.bindingCount = binding_flags.size();
				binding_flags_info.pBindingFlags = binding_flags.ptr();
			}

			// Empty ones are fine if they were not used according to spec (binding count will be 0).
			VkDescriptorSetLayoutCreateInfo layout_create_info = {};
			layout_create_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
			layout_create_info.bindingCount = vk_set_bindings[i].size();
			layout_create_info.pBindings = vk_set_bindings[i].ptr();
			if (has_unbounded && descriptor_indexing_capabilities.descriptor_binding_partially_bound) {
				layout_create_info.pNext = &binding_flags_info;
			}

			// ...not so fine on Adreno 5XX.
			if (adreno_5xx_empty_descriptor_set_layout_workaround && layout_create_info.bindingCount == 0) {
				layout_create_info.bindingCount = 1;
				layout_create_info.pBindings = &placeholder_binding;
			}

			VkDescriptorSetLayout layout = VK_NULL_HANDLE;
			res = vkCreateDescriptorSetLayout(vk_device, &layout_create_info, VKC::get_allocation_callbacks(VK_OBJECT_TYPE_DESCRIPTOR_SET_LAYOUT), &layout);
			if (res) {
				error_text = vformat("Error (%d) creating descriptor set layout for set %d.", res, i);
				break;
			}

			shader_info.vk_descriptor_set_layouts.push_back(layout);
		}
	}

	if (error_text.is_empty()) {
		// Pipeline layout.
		VkPipelineLayoutCreateInfo pipeline_layout_create_info = {};
		pipeline_layout_create_info.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
		pipeline_layout_create_info.setLayoutCount = shader_info.vk_descriptor_set_layouts.size();
		pipeline_layout_create_info.pSetLayouts = shader_info.vk_descriptor_set_layouts.ptr();

		if (shader_refl.push_constant_size > 0) {
			VkPushConstantRange *push_constant_range = ALLOCA_SINGLE(VkPushConstantRange);
			*push_constant_range = {};
			push_constant_range->stageFlags = shader_info.vk_push_constant_stages;
			push_constant_range->size = shader_refl.push_constant_size;
			pipeline_layout_create_info.pushConstantRangeCount = 1;
			pipeline_layout_create_info.pPushConstantRanges = push_constant_range;
		}

		res = vkCreatePipelineLayout(vk_device, &pipeline_layout_create_info, VKC::get_allocation_callbacks(VK_OBJECT_TYPE_PIPELINE_LAYOUT), &shader_info.vk_pipeline_layout);
		if (res != VK_SUCCESS) {
			error_text = vformat("Couldn't create Vulkan pipeline layout (VkResult error %d).", res);
		}
	}

	if (!error_text.is_empty()) {
		// Clean up if failed.
		for (uint32_t i = 0; i < shader_info.vk_stages_create_info.size(); i++) {
			vkDestroyShaderModule(vk_device, shader_info.vk_stages_create_info[i].module, VKC::get_allocation_callbacks(VK_OBJECT_TYPE_SHADER_MODULE));
		}
		for (uint32_t i = 0; i < shader_info.vk_descriptor_set_layouts.size(); i++) {
			vkDestroyDescriptorSetLayout(vk_device, shader_info.vk_descriptor_set_layouts[i], VKC::get_allocation_callbacks(VK_OBJECT_TYPE_DESCRIPTOR_SET_LAYOUT));
		}

		ERR_FAIL_V_MSG(ShaderID(), error_text);
	}

	// Bookkeep.
	ShaderInfo *shader_info_ptr = VersatileResource::allocate<ShaderInfo>(resources_allocator);
	*shader_info_ptr = shader_info;
	return ShaderID(shader_info_ptr);
}

void RenderingDeviceDriverVulkan::shader_free(ShaderID p_shader) {
	ShaderInfo *shader_info = (ShaderInfo *)p_shader.id;

#if VULKAN_RAYTRACING_ENABLED
	{
		// Hit-group libraries are cached by shader identity: drop the ones built from this shader,
		// or they stay in memory for the whole run (a CPU driver keeps every one in system memory),
		// and a later shader allocated at the same address would be handed this one's library.
		MutexLock lock(rt_hit_group_library_cache_mutex);
		LocalVector<RTHitGroupLibraryKey> stale;
		for (const KeyValue<RTHitGroupLibraryKey, RaytracingPipelineID> &kv : rt_hit_group_library_cache) {
			if (kv.key.closest_hit.shader_id == p_shader.id || kv.key.any_hit.shader_id == p_shader.id || kv.key.intersection.shader_id == p_shader.id || kv.key.callable.shader_id == p_shader.id) {
				stale.push_back(kv.key);
				// Out of the cache; the library itself lives on while a linked pipeline holds it (another variant's,
				// or the one this shader's frames are still tracing with).
				_rt_library_unref_locked(kv.value);
			}
		}
		for (const RTHitGroupLibraryKey &key : stale) {
			rt_hit_group_library_cache.erase(key);
		}
		LocalVector<RTGeneralLibraryKey> stale_general;
		for (const KeyValue<RTGeneralLibraryKey, RaytracingPipelineID> &kv : rt_general_library_cache) {
			for (const RTHitGroupLibraryKey::Sub &sub : kv.key.shaders) {
				if (sub.shader_id == p_shader.id) {
					stale_general.push_back(kv.key);
					_rt_library_unref_locked(kv.value);
					break;
				}
			}
		}
		for (const RTGeneralLibraryKey &key : stale_general) {
			rt_general_library_cache.erase(key);
		}
	}
#endif

	for (uint32_t i = 0; i < shader_info->vk_descriptor_set_layouts.size(); i++) {
		vkDestroyDescriptorSetLayout(vk_device, shader_info->vk_descriptor_set_layouts[i], VKC::get_allocation_callbacks(VK_OBJECT_TYPE_DESCRIPTOR_SET_LAYOUT));
	}

	vkDestroyPipelineLayout(vk_device, shader_info->vk_pipeline_layout, VKC::get_allocation_callbacks(VK_OBJECT_TYPE_PIPELINE_LAYOUT));

	shader_destroy_modules(p_shader);

	VersatileResource::free(resources_allocator, shader_info);
}

void RenderingDeviceDriverVulkan::shader_destroy_modules(ShaderID p_shader) {
	ShaderInfo *si = (ShaderInfo *)p_shader.id;

	for (uint32_t i = 0; i < si->vk_stages_create_info.size(); i++) {
		if (si->vk_stages_create_info[i].module) {
			vkDestroyShaderModule(vk_device, si->vk_stages_create_info[i].module,
					VKC::get_allocation_callbacks(VK_OBJECT_TYPE_SHADER_MODULE));
			si->vk_stages_create_info[i].module = VK_NULL_HANDLE;
		}
	}
	si->vk_stages_create_info.clear();
}

/*********************/
/**** UNIFORM SET ****/
/*********************/
VkDescriptorPool RenderingDeviceDriverVulkan::_descriptor_set_pool_create(const DescriptorSetPoolKey &p_key, bool p_linear_pool) {
	// Here comes more vulkan API strangeness.
	VkDescriptorPoolSize *vk_sizes = ALLOCA_ARRAY(VkDescriptorPoolSize, UNIFORM_TYPE_MAX);
	uint32_t vk_sizes_count = 0;
	{
		VkDescriptorPoolSize *curr_vk_size = vk_sizes;
		if (p_key.uniform_type[UNIFORM_TYPE_SAMPLER]) {
			*curr_vk_size = {};
			curr_vk_size->type = VK_DESCRIPTOR_TYPE_SAMPLER;
			curr_vk_size->descriptorCount = p_key.uniform_type[UNIFORM_TYPE_SAMPLER] * max_descriptor_sets_per_pool;
			curr_vk_size++;
			vk_sizes_count++;
		}
		if (p_key.uniform_type[UNIFORM_TYPE_SAMPLER_WITH_TEXTURE]) {
			*curr_vk_size = {};
			curr_vk_size->type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
			curr_vk_size->descriptorCount = p_key.uniform_type[UNIFORM_TYPE_SAMPLER_WITH_TEXTURE] * max_descriptor_sets_per_pool;
			curr_vk_size++;
			vk_sizes_count++;
		}
		if (p_key.uniform_type[UNIFORM_TYPE_TEXTURE]) {
			*curr_vk_size = {};
			curr_vk_size->type = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
			curr_vk_size->descriptorCount = p_key.uniform_type[UNIFORM_TYPE_TEXTURE] * max_descriptor_sets_per_pool;
			curr_vk_size++;
			vk_sizes_count++;
		}
		if (p_key.uniform_type[UNIFORM_TYPE_IMAGE]) {
			*curr_vk_size = {};
			curr_vk_size->type = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
			curr_vk_size->descriptorCount = p_key.uniform_type[UNIFORM_TYPE_IMAGE] * max_descriptor_sets_per_pool;
			curr_vk_size++;
			vk_sizes_count++;
		}
		if (p_key.uniform_type[UNIFORM_TYPE_TEXTURE_BUFFER] || p_key.uniform_type[UNIFORM_TYPE_SAMPLER_WITH_TEXTURE_BUFFER]) {
			*curr_vk_size = {};
			curr_vk_size->type = VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER;
			curr_vk_size->descriptorCount = (p_key.uniform_type[UNIFORM_TYPE_TEXTURE_BUFFER] + p_key.uniform_type[UNIFORM_TYPE_SAMPLER_WITH_TEXTURE_BUFFER]) * max_descriptor_sets_per_pool;
			curr_vk_size++;
			vk_sizes_count++;
		}
		if (p_key.uniform_type[UNIFORM_TYPE_IMAGE_BUFFER]) {
			*curr_vk_size = {};
			curr_vk_size->type = VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER;
			curr_vk_size->descriptorCount = p_key.uniform_type[UNIFORM_TYPE_IMAGE_BUFFER] * max_descriptor_sets_per_pool;
			curr_vk_size++;
			vk_sizes_count++;
		}
		if (p_key.uniform_type[UNIFORM_TYPE_UNIFORM_BUFFER]) {
			*curr_vk_size = {};
			curr_vk_size->type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
			curr_vk_size->descriptorCount = p_key.uniform_type[UNIFORM_TYPE_UNIFORM_BUFFER] * max_descriptor_sets_per_pool;
			curr_vk_size++;
			vk_sizes_count++;
		}
		if (p_key.uniform_type[UNIFORM_TYPE_UNIFORM_BUFFER_DYNAMIC]) {
			*curr_vk_size = {};
			curr_vk_size->type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
			curr_vk_size->descriptorCount = p_key.uniform_type[UNIFORM_TYPE_UNIFORM_BUFFER_DYNAMIC] * max_descriptor_sets_per_pool;
			curr_vk_size++;
			vk_sizes_count++;
		}
		if (p_key.uniform_type[UNIFORM_TYPE_STORAGE_BUFFER]) {
			*curr_vk_size = {};
			curr_vk_size->type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
			curr_vk_size->descriptorCount = p_key.uniform_type[UNIFORM_TYPE_STORAGE_BUFFER] * max_descriptor_sets_per_pool;
			curr_vk_size++;
			vk_sizes_count++;
		}
		if (p_key.uniform_type[UNIFORM_TYPE_STORAGE_BUFFER_DYNAMIC]) {
			*curr_vk_size = {};
			curr_vk_size->type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC;
			curr_vk_size->descriptorCount = p_key.uniform_type[UNIFORM_TYPE_STORAGE_BUFFER_DYNAMIC] * max_descriptor_sets_per_pool;
			curr_vk_size++;
			vk_sizes_count++;
		}
		if (p_key.uniform_type[UNIFORM_TYPE_INPUT_ATTACHMENT]) {
			*curr_vk_size = {};
			curr_vk_size->type = VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT;
			curr_vk_size->descriptorCount = p_key.uniform_type[UNIFORM_TYPE_INPUT_ATTACHMENT] * max_descriptor_sets_per_pool;
			curr_vk_size++;
			vk_sizes_count++;
		}
		if (p_key.uniform_type[UNIFORM_TYPE_ACCELERATION_STRUCTURE]) {
			*curr_vk_size = {};
			curr_vk_size->type = ptlas_capabilities.enabled ? VK_DESCRIPTOR_TYPE_PARTITIONED_ACCELERATION_STRUCTURE_NV : VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR;
			curr_vk_size->descriptorCount = p_key.uniform_type[UNIFORM_TYPE_ACCELERATION_STRUCTURE] * max_descriptor_sets_per_pool;
			curr_vk_size++;
			vk_sizes_count++;
		}
		DEV_ASSERT(vk_sizes_count <= UNIFORM_TYPE_MAX);
	}

	VkDescriptorPoolCreateInfo descriptor_set_pool_create_info = {};
	descriptor_set_pool_create_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
	if (linear_descriptor_pools_enabled && p_linear_pool) {
		descriptor_set_pool_create_info.flags = 0;
	} else {
		descriptor_set_pool_create_info.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT; // Can't think how somebody may NOT need this flag.
	}
	descriptor_set_pool_create_info.maxSets = max_descriptor_sets_per_pool;
	descriptor_set_pool_create_info.poolSizeCount = vk_sizes_count;
	descriptor_set_pool_create_info.pPoolSizes = vk_sizes;

	VkDescriptorPool vk_pool = VK_NULL_HANDLE;
	VkResult res = vkCreateDescriptorPool(vk_device, &descriptor_set_pool_create_info, VKC::get_allocation_callbacks(VK_OBJECT_TYPE_DESCRIPTOR_POOL), &vk_pool);
	if (res) {
		ERR_FAIL_COND_V_MSG(res, VK_NULL_HANDLE, vformat("Couldn't create Vulkan descriptor pool (VkResult error %d).", res));
	}

	return vk_pool;
}

void RenderingDeviceDriverVulkan::_descriptor_set_pool_unreference(DescriptorSetPools::Iterator p_pool_sets_it, VkDescriptorPool p_vk_descriptor_pool, int p_linear_pool_index) {
	HashMap<VkDescriptorPool, uint32_t>::Iterator pool_rcs_it = p_pool_sets_it->value.find(p_vk_descriptor_pool);
	pool_rcs_it->value--;
	if (pool_rcs_it->value == 0) {
		vkDestroyDescriptorPool(vk_device, p_vk_descriptor_pool, VKC::get_allocation_callbacks(VK_OBJECT_TYPE_DESCRIPTOR_POOL));
		p_pool_sets_it->value.erase(p_vk_descriptor_pool);
		if (p_pool_sets_it->value.is_empty()) {
			if (linear_descriptor_pools_enabled && p_linear_pool_index >= 0) {
				linear_descriptor_set_pools[p_linear_pool_index].remove(p_pool_sets_it);
			} else {
				descriptor_set_pools.remove(p_pool_sets_it);
			}
		}
	}
}

RDD::UniformSetID RenderingDeviceDriverVulkan::uniform_set_create(VectorView<BoundUniform> p_uniforms, ShaderID p_shader, uint32_t p_set_index, int p_linear_pool_index) {
	if (!linear_descriptor_pools_enabled) {
		p_linear_pool_index = -1;
	}
	DescriptorSetPoolKey pool_key;

	// We first gather dynamic arrays in a local array because TightLocalVector's
	// growth is not efficient when the number of elements is unknown.
	const BufferInfo *dynamic_buffers[MAX_DYNAMIC_BUFFERS];
	uint32_t num_dynamic_buffers = 0u;

	// Immutable samplers will be skipped so we need to track the number of vk_writes used.
	VkWriteDescriptorSet *vk_writes = ALLOCA_ARRAY(VkWriteDescriptorSet, p_uniforms.size());
	uint32_t writes_amount = 0;
	uint32_t variable_descriptor_count = 0;
	for (uint32_t i = 0; i < p_uniforms.size(); i++) {
		const BoundUniform &uniform = p_uniforms[i];

		vk_writes[writes_amount] = {};
		vk_writes[writes_amount].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;

		bool add_write = true;
		uint32_t num_descriptors = 1;

		switch (uniform.type) {
			case UNIFORM_TYPE_SAMPLER: {
				num_descriptors = uniform.ids.size();

				if (uniform.immutable_sampler && immutable_samplers_enabled) {
					add_write = false;
				} else {
					VkDescriptorImageInfo *vk_img_infos = ALLOCA_ARRAY(VkDescriptorImageInfo, num_descriptors);

					for (uint32_t j = 0; j < num_descriptors; j++) {
						vk_img_infos[j] = {};
						vk_img_infos[j].sampler = (VkSampler)uniform.ids[j].id;
						vk_img_infos[j].imageView = VK_NULL_HANDLE;
						vk_img_infos[j].imageLayout = VK_IMAGE_LAYOUT_UNDEFINED;
					}

					vk_writes[writes_amount].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER;
					vk_writes[writes_amount].pImageInfo = vk_img_infos;
				}
			} break;
			case UNIFORM_TYPE_SAMPLER_WITH_TEXTURE: {
				num_descriptors = uniform.ids.size() / 2;
				VkDescriptorImageInfo *vk_img_infos = ALLOCA_ARRAY(VkDescriptorImageInfo, num_descriptors);

				for (uint32_t j = 0; j < num_descriptors; j++) {
#ifdef DEBUG_ENABLED
					if (((const TextureInfo *)uniform.ids[j * 2 + 1].id)->transient) {
						ERR_PRINT("TEXTURE_USAGE_TRANSIENT_BIT texture must not be used for sampling in a shader.");
					}
#endif
					vk_img_infos[j] = {};
					vk_img_infos[j].sampler = (VkSampler)uniform.ids[j * 2 + 0].id;
					vk_img_infos[j].imageView = ((const TextureInfo *)uniform.ids[j * 2 + 1].id)->vk_view;
					vk_img_infos[j].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
				}

				vk_writes[writes_amount].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
				vk_writes[writes_amount].pImageInfo = vk_img_infos;
			} break;
			case UNIFORM_TYPE_TEXTURE: {
				num_descriptors = uniform.ids.size();
				VkDescriptorImageInfo *vk_img_infos = ALLOCA_ARRAY(VkDescriptorImageInfo, num_descriptors);

				for (uint32_t j = 0; j < num_descriptors; j++) {
#ifdef DEBUG_ENABLED
					if (((const TextureInfo *)uniform.ids[j].id)->transient) {
						ERR_PRINT("TEXTURE_USAGE_TRANSIENT_BIT texture must not be used for sampling in a shader.");
					}
#endif
					vk_img_infos[j] = {};
					vk_img_infos[j].imageView = ((const TextureInfo *)uniform.ids[j].id)->vk_view;
					vk_img_infos[j].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
				}

				vk_writes[writes_amount].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
				vk_writes[writes_amount].pImageInfo = vk_img_infos;
			} break;
			case UNIFORM_TYPE_IMAGE: {
				num_descriptors = uniform.ids.size();
				VkDescriptorImageInfo *vk_img_infos = ALLOCA_ARRAY(VkDescriptorImageInfo, num_descriptors);

				for (uint32_t j = 0; j < num_descriptors; j++) {
#ifdef DEBUG_ENABLED
					if (((const TextureInfo *)uniform.ids[j].id)->transient) {
						ERR_PRINT("TEXTURE_USAGE_TRANSIENT_BIT texture must not be used for sampling in a shader.");
					}
#endif
					vk_img_infos[j] = {};
					vk_img_infos[j].imageView = ((const TextureInfo *)uniform.ids[j].id)->vk_view;
					vk_img_infos[j].imageLayout = VK_IMAGE_LAYOUT_GENERAL;
				}

				vk_writes[writes_amount].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
				vk_writes[writes_amount].pImageInfo = vk_img_infos;
			} break;
			case UNIFORM_TYPE_TEXTURE_BUFFER: {
				num_descriptors = uniform.ids.size();
				VkDescriptorBufferInfo *vk_buf_infos = ALLOCA_ARRAY(VkDescriptorBufferInfo, num_descriptors);
				VkBufferView *vk_buf_views = ALLOCA_ARRAY(VkBufferView, num_descriptors);

				for (uint32_t j = 0; j < num_descriptors; j++) {
					const BufferInfo *buf_info = (const BufferInfo *)uniform.ids[j].id;
					vk_buf_infos[j] = {};
					vk_buf_infos[j].buffer = buf_info->vk_buffer;
					vk_buf_infos[j].range = buf_info->size;

					vk_buf_views[j] = buf_info->vk_view;
				}

				vk_writes[writes_amount].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER;
				vk_writes[writes_amount].pBufferInfo = vk_buf_infos;
				vk_writes[writes_amount].pTexelBufferView = vk_buf_views;
			} break;
			case UNIFORM_TYPE_SAMPLER_WITH_TEXTURE_BUFFER: {
				num_descriptors = uniform.ids.size() / 2;
				VkDescriptorImageInfo *vk_img_infos = ALLOCA_ARRAY(VkDescriptorImageInfo, num_descriptors);
				VkDescriptorBufferInfo *vk_buf_infos = ALLOCA_ARRAY(VkDescriptorBufferInfo, num_descriptors);
				VkBufferView *vk_buf_views = ALLOCA_ARRAY(VkBufferView, num_descriptors);

				for (uint32_t j = 0; j < num_descriptors; j++) {
					vk_img_infos[j] = {};
					vk_img_infos[j].sampler = (VkSampler)uniform.ids[j * 2 + 0].id;

					const BufferInfo *buf_info = (const BufferInfo *)uniform.ids[j * 2 + 1].id;
					vk_buf_infos[j] = {};
					vk_buf_infos[j].buffer = buf_info->vk_buffer;
					vk_buf_infos[j].range = buf_info->size;

					vk_buf_views[j] = buf_info->vk_view;
				}

				vk_writes[writes_amount].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER;
				vk_writes[writes_amount].pImageInfo = vk_img_infos;
				vk_writes[writes_amount].pBufferInfo = vk_buf_infos;
				vk_writes[writes_amount].pTexelBufferView = vk_buf_views;
			} break;
			case UNIFORM_TYPE_IMAGE_BUFFER: {
				CRASH_NOW_MSG("Unimplemented!"); // TODO.
			} break;
			case UNIFORM_TYPE_UNIFORM_BUFFER: {
				const BufferInfo *buf_info = (const BufferInfo *)uniform.ids[0].id;
				VkDescriptorBufferInfo *vk_buf_info = ALLOCA_SINGLE(VkDescriptorBufferInfo);
				*vk_buf_info = {};
				vk_buf_info->buffer = buf_info->vk_buffer;
				vk_buf_info->offset = buf_info->offset;
				vk_buf_info->range = buf_info->size;

				ERR_FAIL_COND_V_MSG(buf_info->is_dynamic(), UniformSetID(),
						"Sent a buffer with BUFFER_USAGE_DYNAMIC_PERSISTENT_BIT but binding (" + itos(uniform.binding) + "), set (" + itos(p_set_index) + ") is UNIFORM_TYPE_UNIFORM_BUFFER instead of UNIFORM_TYPE_UNIFORM_BUFFER_DYNAMIC.");

				vk_writes[writes_amount].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
				vk_writes[writes_amount].pBufferInfo = vk_buf_info;
			} break;
			case UNIFORM_TYPE_UNIFORM_BUFFER_DYNAMIC: {
				const BufferInfo *buf_info = (const BufferInfo *)uniform.ids[0].id;
				VkDescriptorBufferInfo *vk_buf_info = ALLOCA_SINGLE(VkDescriptorBufferInfo);
				*vk_buf_info = {};
				vk_buf_info->buffer = buf_info->vk_buffer;
				vk_buf_info->offset = buf_info->offset;
				vk_buf_info->range = buf_info->size;

				ERR_FAIL_COND_V_MSG(!buf_info->is_dynamic(), UniformSetID(),
						"Sent a buffer without BUFFER_USAGE_DYNAMIC_PERSISTENT_BIT but binding (" + itos(uniform.binding) + "), set (" + itos(p_set_index) + ") is UNIFORM_TYPE_UNIFORM_BUFFER_DYNAMIC instead of UNIFORM_TYPE_UNIFORM_BUFFER.");
				ERR_FAIL_COND_V_MSG(num_dynamic_buffers >= MAX_DYNAMIC_BUFFERS, UniformSetID(),
						"Uniform set exceeded the limit of dynamic/persistent buffers. (" + itos(MAX_DYNAMIC_BUFFERS) + ").");

				dynamic_buffers[num_dynamic_buffers++] = buf_info;
				vk_writes[writes_amount].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
				vk_writes[writes_amount].pBufferInfo = vk_buf_info;
			} break;
			case UNIFORM_TYPE_STORAGE_BUFFER: {
				const BufferInfo *buf_info = (const BufferInfo *)uniform.ids[0].id;
				VkDescriptorBufferInfo *vk_buf_info = ALLOCA_SINGLE(VkDescriptorBufferInfo);
				*vk_buf_info = {};
				vk_buf_info->buffer = buf_info->vk_buffer;
				vk_buf_info->offset = buf_info->offset;
				vk_buf_info->range = buf_info->size;

				ERR_FAIL_COND_V_MSG(buf_info->is_dynamic(), UniformSetID(),
						"Sent a buffer with BUFFER_USAGE_DYNAMIC_PERSISTENT_BIT but binding (" + itos(uniform.binding) + "), set (" + itos(p_set_index) + ") is UNIFORM_TYPE_STORAGE_BUFFER instead of UNIFORM_TYPE_STORAGE_BUFFER_DYNAMIC.");

				vk_writes[writes_amount].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
				vk_writes[writes_amount].pBufferInfo = vk_buf_info;
			} break;
			case UNIFORM_TYPE_STORAGE_BUFFER_DYNAMIC: {
				const BufferInfo *buf_info = (const BufferInfo *)uniform.ids[0].id;
				VkDescriptorBufferInfo *vk_buf_info = ALLOCA_SINGLE(VkDescriptorBufferInfo);
				*vk_buf_info = {};
				vk_buf_info->buffer = buf_info->vk_buffer;
				vk_buf_info->offset = buf_info->offset;
				vk_buf_info->range = buf_info->size;

				ERR_FAIL_COND_V_MSG(!buf_info->is_dynamic(), UniformSetID(),
						"Sent a buffer without BUFFER_USAGE_DYNAMIC_PERSISTENT_BIT but binding (" + itos(uniform.binding) + "), set (" + itos(p_set_index) + ") is UNIFORM_TYPE_STORAGE_BUFFER_DYNAMIC instead of UNIFORM_TYPE_STORAGE_BUFFER.");
				ERR_FAIL_COND_V_MSG(num_dynamic_buffers >= MAX_DYNAMIC_BUFFERS, UniformSetID(),
						"Uniform set exceeded the limit of dynamic/persistent buffers. (" + itos(MAX_DYNAMIC_BUFFERS) + ").");

				dynamic_buffers[num_dynamic_buffers++] = buf_info;
				vk_writes[writes_amount].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC;
				vk_writes[writes_amount].pBufferInfo = vk_buf_info;
			} break;
			case UNIFORM_TYPE_INPUT_ATTACHMENT: {
				num_descriptors = uniform.ids.size();
				VkDescriptorImageInfo *vk_img_infos = ALLOCA_ARRAY(VkDescriptorImageInfo, num_descriptors);

				for (uint32_t j = 0; j < uniform.ids.size(); j++) {
					vk_img_infos[j] = {};
					vk_img_infos[j].imageView = ((const TextureInfo *)uniform.ids[j].id)->vk_view;
					vk_img_infos[j].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
				}

				vk_writes[writes_amount].descriptorType = VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT;
				vk_writes[writes_amount].pImageInfo = vk_img_infos;
			} break;
			case UNIFORM_TYPE_ACCELERATION_STRUCTURE: {
				const AccelerationStructureInfo *accel_info = (const AccelerationStructureInfo *)uniform.ids[0].id;
				if (ptlas_capabilities.enabled) {
					// tlas_create() makes only partitioned TLASes in this mode.
					DEV_ASSERT(accel_info->partitioned);
					VkWriteDescriptorSetPartitionedAccelerationStructureNV *ptlas_write = ALLOCA_SINGLE(VkWriteDescriptorSetPartitionedAccelerationStructureNV);
					*ptlas_write = {};
					ptlas_write->sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET_PARTITIONED_ACCELERATION_STRUCTURE_NV;
					ptlas_write->accelerationStructureCount = 1;
					ptlas_write->pAccelerationStructures = &accel_info->cached_device_address;
					vk_writes[i].descriptorType = VK_DESCRIPTOR_TYPE_PARTITIONED_ACCELERATION_STRUCTURE_NV;
					vk_writes[i].pNext = ptlas_write;
					break;
				}
				VkWriteDescriptorSetAccelerationStructureKHR *acceleration_structure_write = ALLOCA_SINGLE(VkWriteDescriptorSetAccelerationStructureKHR);
				*acceleration_structure_write = {};
				acceleration_structure_write->sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET_ACCELERATION_STRUCTURE_KHR;
				acceleration_structure_write->accelerationStructureCount = 1;
				acceleration_structure_write->pAccelerationStructures = &accel_info->vk_acceleration_structure;

				vk_writes[i].descriptorType = VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR;
				vk_writes[i].pNext = acceleration_structure_write;
			} break;
			default: {
				DEV_ASSERT(false);
			}
		}

		if (add_write) {
			vk_writes[writes_amount].dstBinding = uniform.binding;
			vk_writes[writes_amount].descriptorCount = num_descriptors;
			if (uniform.variable_count) {
				ERR_FAIL_COND_V_MSG(variable_descriptor_count > 0, UniformSetID(), "Trying to create a uniform set with multiple bindings that are variable. Only the last binding can be variable!");

				variable_descriptor_count = num_descriptors;
			}

			writes_amount++;
		}

		ERR_FAIL_COND_V_MSG(pool_key.uniform_type[uniform.type] == MAX_UNIFORM_POOL_ELEMENT, UniformSetID(), "Uniform set reached the limit of bindings for the same type (" + itos(MAX_UNIFORM_POOL_ELEMENT) + ").");
		pool_key.uniform_type[uniform.type] += num_descriptors;
	}

	bool linear_pool = p_linear_pool_index >= 0;
	DescriptorSetPools::Iterator pool_sets_it = linear_pool ? linear_descriptor_set_pools[p_linear_pool_index].find(pool_key) : descriptor_set_pools.find(pool_key);
	if (!pool_sets_it) {
		if (linear_pool) {
			pool_sets_it = linear_descriptor_set_pools[p_linear_pool_index].insert(pool_key, HashMap<VkDescriptorPool, uint32_t>());
		} else {
			pool_sets_it = descriptor_set_pools.insert(pool_key, HashMap<VkDescriptorPool, uint32_t>());
		}
	}

	VkDescriptorSetAllocateInfo descriptor_set_allocate_info = {};
	descriptor_set_allocate_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
	descriptor_set_allocate_info.descriptorSetCount = 1;
	const ShaderInfo *shader_info = (const ShaderInfo *)p_shader.id;
	descriptor_set_allocate_info.pSetLayouts = &shader_info->vk_descriptor_set_layouts[p_set_index];

	VkDescriptorSetVariableDescriptorCountAllocateInfo variable_count_info = {};
	if (variable_descriptor_count > 0) {
		variable_count_info.pNext = nullptr;
		variable_count_info.descriptorSetCount = 1;
		variable_count_info.pDescriptorCounts = &variable_descriptor_count;
		variable_count_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_VARIABLE_DESCRIPTOR_COUNT_ALLOCATE_INFO;

		descriptor_set_allocate_info.pNext = &variable_count_info;
	}

	VkDescriptorSet vk_descriptor_set = VK_NULL_HANDLE;
	for (KeyValue<VkDescriptorPool, uint32_t> &E : pool_sets_it->value) {
		if (E.value < max_descriptor_sets_per_pool) {
			descriptor_set_allocate_info.descriptorPool = E.key;
			VkResult res = vkAllocateDescriptorSets(vk_device, &descriptor_set_allocate_info, &vk_descriptor_set);

			// Break early on success.
			if (res == VK_SUCCESS) {
				break;
			}

			// "Fragmented pool" and "out of memory pool" errors are handled by creating more pools. Any other error is unexpected.
			if (res != VK_ERROR_FRAGMENTED_POOL && res != VK_ERROR_OUT_OF_POOL_MEMORY) {
				ERR_FAIL_V_MSG(UniformSetID(), vformat("Couldn't allocate Vulkan descriptor sets (VkResult error %d).", res));
			}
		}
	}

	// Create a new pool when no allocations could be made from the existing pools.
	if (vk_descriptor_set == VK_NULL_HANDLE) {
		descriptor_set_allocate_info.descriptorPool = _descriptor_set_pool_create(pool_key, linear_pool);
		VkResult res = vkAllocateDescriptorSets(vk_device, &descriptor_set_allocate_info, &vk_descriptor_set);

		// All errors are unexpected at this stage.
		if (res) {
			vkDestroyDescriptorPool(vk_device, descriptor_set_allocate_info.descriptorPool, VKC::get_allocation_callbacks(VK_OBJECT_TYPE_DESCRIPTOR_POOL));
			ERR_FAIL_V_MSG(UniformSetID(), vformat("Couldn't allocate Vulkan descriptor sets (VkResult error %d).", res));
		}
	}

	DEV_ASSERT(descriptor_set_allocate_info.descriptorPool != VK_NULL_HANDLE && vk_descriptor_set != VK_NULL_HANDLE);
	pool_sets_it->value[descriptor_set_allocate_info.descriptorPool]++;

	for (uint32_t i = 0; i < writes_amount; i++) {
		vk_writes[i].dstSet = vk_descriptor_set;
	}
	vkUpdateDescriptorSets(vk_device, writes_amount, vk_writes, 0, nullptr);

	// Bookkeep.

	UniformSetInfo *usi = VersatileResource::allocate<UniformSetInfo>(resources_allocator);
	usi->vk_descriptor_set = vk_descriptor_set;
	if (p_linear_pool_index >= 0) {
		usi->vk_linear_descriptor_pool = descriptor_set_allocate_info.descriptorPool;
	} else {
		usi->vk_descriptor_pool = descriptor_set_allocate_info.descriptorPool;
	}
	usi->pool_sets_it = pool_sets_it;
	usi->dynamic_buffers.resize(num_dynamic_buffers);
	for (uint32_t i = 0u; i < num_dynamic_buffers; ++i) {
		usi->dynamic_buffers[i] = dynamic_buffers[i];
	}

	return UniformSetID(usi);
}

void RenderingDeviceDriverVulkan::uniform_set_free(UniformSetID p_uniform_set) {
	UniformSetInfo *usi = (UniformSetInfo *)p_uniform_set.id;

	if (usi->vk_linear_descriptor_pool) {
		// Nothing to do. All sets are freed at once using vkResetDescriptorPool.
		//
		// We can NOT decrease the reference count (i.e. call _descriptor_set_pool_unreference())
		// because the pool is linear (i.e. the freed set can't be recycled) and further calls to
		// _descriptor_set_pool_find_or_create() need usi->pool_sets_it->value to stay so that we can
		// tell if the pool has ran out of space and we need to create a new pool.
	} else {
		vkFreeDescriptorSets(vk_device, usi->vk_descriptor_pool, 1, &usi->vk_descriptor_set);
		_descriptor_set_pool_unreference(usi->pool_sets_it, usi->vk_descriptor_pool, -1);
	}

	VersatileResource::free(resources_allocator, usi);
}

bool RenderingDeviceDriverVulkan::uniform_sets_have_linear_pools() const {
	return true;
}

uint32_t RenderingDeviceDriverVulkan::uniform_sets_get_dynamic_offsets(VectorView<UniformSetID> p_uniform_sets, ShaderID p_shader, uint32_t p_first_set_index, uint32_t p_set_count) const {
	uint32_t mask = 0u;
	uint32_t shift = 0u;
#ifdef DEV_ENABLED
	uint32_t curr_dynamic_offset = 0u;
#endif

	for (uint32_t i = 0; i < p_set_count; i++) {
		const UniformSetInfo *usi = (const UniformSetInfo *)p_uniform_sets[i].id;
		// At this point this assert should already have been validated.
		DEV_ASSERT(curr_dynamic_offset + usi->dynamic_buffers.size() <= MAX_DYNAMIC_BUFFERS);

		for (const BufferInfo *dynamic_buffer : usi->dynamic_buffers) {
			DEV_ASSERT(dynamic_buffer->frame_idx < 16u);
			mask |= dynamic_buffer->frame_idx << shift;
			shift += 4u;
		}
#ifdef DEV_ENABLED
		curr_dynamic_offset += usi->dynamic_buffers.size();
#endif
	}

	return mask;
}

void RenderingDeviceDriverVulkan::linear_uniform_set_pools_reset(int p_linear_pool_index) {
	if (linear_descriptor_pools_enabled) {
		DescriptorSetPools &pools_to_reset = linear_descriptor_set_pools[p_linear_pool_index];
		DescriptorSetPools::Iterator curr_pool = pools_to_reset.begin();

		while (curr_pool != pools_to_reset.end()) {
			HashMap<VkDescriptorPool, uint32_t>::Iterator curr_pair = curr_pool->value.begin();
			while (curr_pair != curr_pool->value.end()) {
				vkResetDescriptorPool(vk_device, curr_pair->key, 0);
				curr_pair->value = 0;
				++curr_pair;
			}
			++curr_pool;
		}
	}
}

// ----- COMMANDS -----

void RenderingDeviceDriverVulkan::command_uniform_set_prepare_for_use(CommandBufferID p_cmd_buffer, UniformSetID p_uniform_set, ShaderID p_shader, uint32_t p_set_index) {
}

/******************/
/**** TRANSFER ****/
/******************/

static_assert(ARRAYS_COMPATIBLE_FIELDWISE(RDD::BufferCopyRegion, VkBufferCopy));

static void _texture_subresource_range_to_vk(const RDD::TextureSubresourceRange &p_subresources, VkImageSubresourceRange *r_vk_subreources) {
	*r_vk_subreources = {};
	r_vk_subreources->aspectMask = (VkImageAspectFlags)p_subresources.aspect;
	r_vk_subreources->baseMipLevel = p_subresources.base_mipmap;
	r_vk_subreources->levelCount = p_subresources.mipmap_count;
	r_vk_subreources->baseArrayLayer = p_subresources.base_layer;
	r_vk_subreources->layerCount = p_subresources.layer_count;
}

static void _texture_subresource_layers_to_vk(const RDD::TextureSubresourceLayers &p_subresources, VkImageSubresourceLayers *r_vk_subreources) {
	*r_vk_subreources = {};
	r_vk_subreources->aspectMask = (VkImageAspectFlags)p_subresources.aspect;
	r_vk_subreources->mipLevel = p_subresources.mipmap;
	r_vk_subreources->baseArrayLayer = p_subresources.base_layer;
	r_vk_subreources->layerCount = p_subresources.layer_count;
}

static void _buffer_texture_copy_region_to_vk(const RDD::BufferTextureCopyRegion &p_copy_region, uint32_t p_buffer_row_length, VkBufferImageCopy *r_vk_copy_region) {
	*r_vk_copy_region = {};
	r_vk_copy_region->bufferOffset = p_copy_region.buffer_offset;
	r_vk_copy_region->bufferRowLength = p_buffer_row_length;
	r_vk_copy_region->imageSubresource.aspectMask = (VkImageAspectFlags)(1 << p_copy_region.texture_subresource.aspect);
	r_vk_copy_region->imageSubresource.mipLevel = p_copy_region.texture_subresource.mipmap;
	r_vk_copy_region->imageSubresource.baseArrayLayer = p_copy_region.texture_subresource.layer;
	r_vk_copy_region->imageSubresource.layerCount = 1;
	r_vk_copy_region->imageOffset.x = p_copy_region.texture_offset.x;
	r_vk_copy_region->imageOffset.y = p_copy_region.texture_offset.y;
	r_vk_copy_region->imageOffset.z = p_copy_region.texture_offset.z;
	r_vk_copy_region->imageExtent.width = p_copy_region.texture_region_size.x;
	r_vk_copy_region->imageExtent.height = p_copy_region.texture_region_size.y;
	r_vk_copy_region->imageExtent.depth = p_copy_region.texture_region_size.z;
}

static void _texture_copy_region_to_vk(const RDD::TextureCopyRegion &p_copy_region, VkImageCopy *r_vk_copy_region) {
	*r_vk_copy_region = {};
	_texture_subresource_layers_to_vk(p_copy_region.src_subresources, &r_vk_copy_region->srcSubresource);
	r_vk_copy_region->srcOffset.x = p_copy_region.src_offset.x;
	r_vk_copy_region->srcOffset.y = p_copy_region.src_offset.y;
	r_vk_copy_region->srcOffset.z = p_copy_region.src_offset.z;
	_texture_subresource_layers_to_vk(p_copy_region.dst_subresources, &r_vk_copy_region->dstSubresource);
	r_vk_copy_region->dstOffset.x = p_copy_region.dst_offset.x;
	r_vk_copy_region->dstOffset.y = p_copy_region.dst_offset.y;
	r_vk_copy_region->dstOffset.z = p_copy_region.dst_offset.z;
	r_vk_copy_region->extent.width = p_copy_region.size.x;
	r_vk_copy_region->extent.height = p_copy_region.size.y;
	r_vk_copy_region->extent.depth = p_copy_region.size.z;
}

void RenderingDeviceDriverVulkan::command_clear_buffer(CommandBufferID p_cmd_buffer, BufferID p_buffer, uint64_t p_offset, uint64_t p_size) {
	const CommandBufferInfo *command_buffer = (const CommandBufferInfo *)p_cmd_buffer.id;
	const BufferInfo *buf_info = (const BufferInfo *)p_buffer.id;
	vkCmdFillBuffer(command_buffer->vk_command_buffer, buf_info->vk_buffer, buf_info->offset + p_offset, _buffer_range_size(buf_info, p_offset, p_size), 0);
}

void RenderingDeviceDriverVulkan::command_copy_buffer(CommandBufferID p_cmd_buffer, BufferID p_src_buffer, BufferID p_dst_buffer, VectorView<BufferCopyRegion> p_regions) {
	const CommandBufferInfo *command_buffer = (const CommandBufferInfo *)p_cmd_buffer.id;
	const BufferInfo *src_buf_info = (const BufferInfo *)p_src_buffer.id;
	const BufferInfo *dst_buf_info = (const BufferInfo *)p_dst_buffer.id;
	const VkBufferCopy *vk_regions = (const VkBufferCopy *)p_regions.ptr();
	if (src_buf_info->offset != 0 || dst_buf_info->offset != 0) {
		VkBufferCopy *moved_regions = ALLOCA_ARRAY(VkBufferCopy, p_regions.size());
		for (uint32_t i = 0; i < p_regions.size(); i++) {
			moved_regions[i] = vk_regions[i];
			moved_regions[i].srcOffset += src_buf_info->offset;
			moved_regions[i].dstOffset += dst_buf_info->offset;
		}
		vk_regions = moved_regions;
	}
	vkCmdCopyBuffer(command_buffer->vk_command_buffer, src_buf_info->vk_buffer, dst_buf_info->vk_buffer, p_regions.size(), vk_regions);
}

void RenderingDeviceDriverVulkan::command_copy_texture(CommandBufferID p_cmd_buffer, TextureID p_src_texture, TextureLayout p_src_texture_layout, TextureID p_dst_texture, TextureLayout p_dst_texture_layout, VectorView<TextureCopyRegion> p_regions) {
	VkImageCopy *vk_copy_regions = ALLOCA_ARRAY(VkImageCopy, p_regions.size());
	for (uint32_t i = 0; i < p_regions.size(); i++) {
		_texture_copy_region_to_vk(p_regions[i], &vk_copy_regions[i]);
	}

	const CommandBufferInfo *command_buffer = (const CommandBufferInfo *)p_cmd_buffer.id;
	const TextureInfo *src_tex_info = (const TextureInfo *)p_src_texture.id;
	const TextureInfo *dst_tex_info = (const TextureInfo *)p_dst_texture.id;

#ifdef DEBUG_ENABLED
	if (src_tex_info->transient) {
		ERR_PRINT("TEXTURE_USAGE_TRANSIENT_BIT p_src_texture must not be used in command_copy_texture.");
	}
	if (dst_tex_info->transient) {
		ERR_PRINT("TEXTURE_USAGE_TRANSIENT_BIT p_dst_texture must not be used in command_copy_texture.");
	}
#endif

	vkCmdCopyImage(command_buffer->vk_command_buffer, src_tex_info->vk_view_create_info.image, RD_TO_VK_LAYOUT[p_src_texture_layout], dst_tex_info->vk_view_create_info.image, RD_TO_VK_LAYOUT[p_dst_texture_layout], p_regions.size(), vk_copy_regions);
}

void RenderingDeviceDriverVulkan::command_resolve_texture(CommandBufferID p_cmd_buffer, TextureID p_src_texture, TextureLayout p_src_texture_layout, uint32_t p_src_layer, uint32_t p_src_mipmap, TextureID p_dst_texture, TextureLayout p_dst_texture_layout, uint32_t p_dst_layer, uint32_t p_dst_mipmap) {
	const CommandBufferInfo *command_buffer = (const CommandBufferInfo *)p_cmd_buffer.id;
	const TextureInfo *src_tex_info = (const TextureInfo *)p_src_texture.id;
	const TextureInfo *dst_tex_info = (const TextureInfo *)p_dst_texture.id;

	VkImageResolve vk_resolve = {};
	vk_resolve.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
	vk_resolve.srcSubresource.mipLevel = p_src_mipmap;
	vk_resolve.srcSubresource.baseArrayLayer = p_src_layer;
	vk_resolve.srcSubresource.layerCount = 1;
	vk_resolve.dstSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
	vk_resolve.dstSubresource.mipLevel = p_dst_mipmap;
	vk_resolve.dstSubresource.baseArrayLayer = p_dst_layer;
	vk_resolve.dstSubresource.layerCount = 1;
	vk_resolve.extent.width = MAX(1u, src_tex_info->vk_create_info.extent.width >> p_src_mipmap);
	vk_resolve.extent.height = MAX(1u, src_tex_info->vk_create_info.extent.height >> p_src_mipmap);
	vk_resolve.extent.depth = MAX(1u, src_tex_info->vk_create_info.extent.depth >> p_src_mipmap);

#ifdef DEBUG_ENABLED
	if (src_tex_info->transient) {
		ERR_PRINT("TEXTURE_USAGE_TRANSIENT_BIT p_src_texture must not be used in command_resolve_texture. Use a resolve store action pass instead.");
	}
	if (dst_tex_info->transient) {
		ERR_PRINT("TEXTURE_USAGE_TRANSIENT_BIT p_dst_texture must not be used in command_resolve_texture.");
	}
#endif

	vkCmdResolveImage(command_buffer->vk_command_buffer, src_tex_info->vk_view_create_info.image, RD_TO_VK_LAYOUT[p_src_texture_layout], dst_tex_info->vk_view_create_info.image, RD_TO_VK_LAYOUT[p_dst_texture_layout], 1, &vk_resolve);
}

void RenderingDeviceDriverVulkan::command_clear_color_texture(CommandBufferID p_cmd_buffer, TextureID p_texture, TextureLayout p_texture_layout, const Color &p_color, const TextureSubresourceRange &p_subresources) {
	VkClearColorValue vk_color = {};
	memcpy(&vk_color.float32, p_color.components, sizeof(VkClearColorValue::float32));

	VkImageSubresourceRange vk_subresources = {};
	_texture_subresource_range_to_vk(p_subresources, &vk_subresources);

	const CommandBufferInfo *command_buffer = (const CommandBufferInfo *)p_cmd_buffer.id;
	const TextureInfo *tex_info = (const TextureInfo *)p_texture.id;
#ifdef DEBUG_ENABLED
	if (tex_info->transient) {
		ERR_PRINT("TEXTURE_USAGE_TRANSIENT_BIT p_texture must not be used in command_clear_color_texture. Use a clear store action pass instead.");
	}
#endif
	vkCmdClearColorImage(command_buffer->vk_command_buffer, tex_info->vk_view_create_info.image, RD_TO_VK_LAYOUT[p_texture_layout], &vk_color, 1, &vk_subresources);
}

void RenderingDeviceDriverVulkan::command_clear_depth_stencil_texture(CommandBufferID p_cmd_buffer, TextureID p_texture, TextureLayout p_texture_layout, float p_depth, uint8_t p_stencil, const TextureSubresourceRange &p_subresources) {
	VkClearDepthStencilValue vk_depth_stencil = {};
	vk_depth_stencil.depth = p_depth;
	vk_depth_stencil.stencil = p_stencil;

	VkImageSubresourceRange vk_subresources = {};
	_texture_subresource_range_to_vk(p_subresources, &vk_subresources);

	const CommandBufferInfo *command_buffer = (const CommandBufferInfo *)p_cmd_buffer.id;
	const TextureInfo *tex_info = (const TextureInfo *)p_texture.id;
#ifdef DEBUG_ENABLED
	if (tex_info->transient) {
		ERR_PRINT("TEXTURE_USAGE_TRANSIENT_BIT p_texture must not be used in command_clear_depth_stencil_texture. Use a clear store action pass instead.");
	}
#endif
	vkCmdClearDepthStencilImage(command_buffer->vk_command_buffer, tex_info->vk_view_create_info.image, RD_TO_VK_LAYOUT[p_texture_layout], &vk_depth_stencil, 1, &vk_subresources);
}

void RenderingDeviceDriverVulkan::command_copy_buffer_to_texture(CommandBufferID p_cmd_buffer, BufferID p_src_buffer, TextureID p_dst_texture, TextureLayout p_dst_texture_layout, VectorView<BufferTextureCopyRegion> p_regions) {
	const TextureInfo *tex_info = (const TextureInfo *)p_dst_texture.id;

	if (tex_info->is_subsampled) {
		// Subsampled images can't be copied into, only used as attachments to a framebuffer.
		return;
	}

	uint32_t pixel_size = get_image_format_pixel_size(tex_info->rd_format);
	uint32_t block_size = get_compressed_image_format_block_byte_size(tex_info->rd_format);
	uint32_t block_w, block_h;
	get_compressed_image_format_block_dimensions(tex_info->rd_format, block_w, block_h);

	VkBufferImageCopy *vk_copy_regions = ALLOCA_ARRAY(VkBufferImageCopy, p_regions.size());
	for (uint32_t i = 0; i < p_regions.size(); i++) {
		_buffer_texture_copy_region_to_vk(p_regions[i], p_regions[i].row_pitch * block_w / (pixel_size * block_size), &vk_copy_regions[i]);
	}

	const CommandBufferInfo *command_buffer = (const CommandBufferInfo *)p_cmd_buffer.id;
	const BufferInfo *buf_info = (const BufferInfo *)p_src_buffer.id;
#ifdef DEBUG_ENABLED
	if (tex_info->transient) {
		ERR_PRINT("TEXTURE_USAGE_TRANSIENT_BIT p_dst_texture must not be used in command_copy_buffer_to_texture.");
	}
#endif
	for (uint32_t i = 0; i < p_regions.size(); i++) {
		vk_copy_regions[i].bufferOffset += buf_info->offset;
	}
	vkCmdCopyBufferToImage(command_buffer->vk_command_buffer, buf_info->vk_buffer, tex_info->vk_view_create_info.image, RD_TO_VK_LAYOUT[p_dst_texture_layout], p_regions.size(), vk_copy_regions);
}

void RenderingDeviceDriverVulkan::command_copy_texture_to_buffer(CommandBufferID p_cmd_buffer, TextureID p_src_texture, TextureLayout p_src_texture_layout, BufferID p_dst_buffer, VectorView<BufferTextureCopyRegion> p_regions) {
	const TextureInfo *tex_info = (const TextureInfo *)p_src_texture.id;

	uint32_t pixel_size = get_image_format_pixel_size(tex_info->rd_format);
	uint32_t block_size = get_compressed_image_format_block_byte_size(tex_info->rd_format);
	uint32_t block_w, block_h;
	get_compressed_image_format_block_dimensions(tex_info->rd_format, block_w, block_h);

	VkBufferImageCopy *vk_copy_regions = ALLOCA_ARRAY(VkBufferImageCopy, p_regions.size());
	for (uint32_t i = 0; i < p_regions.size(); i++) {
		_buffer_texture_copy_region_to_vk(p_regions[i], p_regions[i].row_pitch * block_w / (pixel_size * block_size), &vk_copy_regions[i]);
	}

	const CommandBufferInfo *command_buffer = (const CommandBufferInfo *)p_cmd_buffer.id;
	const BufferInfo *buf_info = (const BufferInfo *)p_dst_buffer.id;
#ifdef DEBUG_ENABLED
	if (tex_info->transient) {
		ERR_PRINT("TEXTURE_USAGE_TRANSIENT_BIT p_src_texture must not be used in command_copy_texture_to_buffer.");
	}
#endif
	for (uint32_t i = 0; i < p_regions.size(); i++) {
		vk_copy_regions[i].bufferOffset += buf_info->offset;
	}
	vkCmdCopyImageToBuffer(command_buffer->vk_command_buffer, tex_info->vk_view_create_info.image, RD_TO_VK_LAYOUT[p_src_texture_layout], buf_info->vk_buffer, p_regions.size(), vk_copy_regions);
}

/******************/
/**** PIPELINE ****/
/******************/

void RenderingDeviceDriverVulkan::pipeline_free(PipelineID p_pipeline) {
#if defined(DEBUG_ENABLED) || defined(DEV_ENABLED)
	{
		MutexLock lock(breadcrumb_pipeline_names_mutex);
		breadcrumb_pipeline_names.erase((uint64_t)p_pipeline.id);
	}
#endif
	vkDestroyPipeline(vk_device, (VkPipeline)p_pipeline.id, VKC::get_allocation_callbacks(VK_OBJECT_TYPE_PIPELINE));
}

// ----- BINDING -----

void RenderingDeviceDriverVulkan::command_bind_push_constants(CommandBufferID p_cmd_buffer, ShaderID p_shader, uint32_t p_dst_first_index, VectorView<uint32_t> p_data) {
	const CommandBufferInfo *command_buffer = (const CommandBufferInfo *)p_cmd_buffer.id;
	const ShaderInfo *shader_info = (const ShaderInfo *)p_shader.id;
	vkCmdPushConstants(command_buffer->vk_command_buffer, shader_info->vk_pipeline_layout, shader_info->vk_push_constant_stages, p_dst_first_index * sizeof(uint32_t), p_data.size() * sizeof(uint32_t), p_data.ptr());
}

// ----- CACHE -----

int RenderingDeviceDriverVulkan::caching_instance_count = 0;

uint64_t RenderingDeviceDriverVulkan::PipelineCacheBackend::part_create(const uint8_t *p_data, uint64_t p_size) {
	VkPipelineCacheCreateInfo cache_info = {};
	cache_info.sType = VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO;
	cache_info.initialDataSize = p_size;
	cache_info.pInitialData = p_size ? p_data : nullptr;
	VkPipelineCache vk_cache = VK_NULL_HANDLE;
	const VkResult err = vkCreatePipelineCache(vk_device, &cache_info, VKC::get_allocation_callbacks(VK_OBJECT_TYPE_PIPELINE_CACHE), &vk_cache);
	if (err != VK_SUCCESS) {
		WARN_PRINT_ONCE(vformat("vkCreatePipelineCache failed with error %d.", err));
		return 0;
	}
	return (uint64_t)vk_cache;
}

uint64_t RenderingDeviceDriverVulkan::PipelineCacheBackend::part_get_size(uint64_t p_part) {
	size_t size = 0;
	const VkResult err = vkGetPipelineCacheData(vk_device, (VkPipelineCache)p_part, &size, nullptr);
	ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, 0, vformat("Couldn't get Vulkan pipeline cache data (VkResult error %d).", err));
	return size;
}

bool RenderingDeviceDriverVulkan::PipelineCacheBackend::part_get_data(uint64_t p_part, Vector<uint8_t> &r_data) {
	// A pipeline made between the two calls grows the data past the size asked for (VK_INCOMPLETE): ask again.
	for (int i = 0; i < 4; i++) {
		size_t size = part_get_size(p_part);
		if (size == 0) {
			return false;
		}
		r_data.resize_uninitialized(size);
		const VkResult err = vkGetPipelineCacheData(vk_device, (VkPipelineCache)p_part, &size, r_data.ptrw());
		if (err == VK_SUCCESS) {
			r_data.resize(size);
			return true;
		}
		ERR_FAIL_COND_V_MSG(err != VK_INCOMPLETE, false, vformat("Couldn't get Vulkan pipeline cache data (VkResult error %d).", err));
	}
	return false;
}

void RenderingDeviceDriverVulkan::PipelineCacheBackend::part_free(uint64_t p_part) {
	vkDestroyPipelineCache(vk_device, (VkPipelineCache)p_part, VKC::get_allocation_callbacks(VK_OBJECT_TYPE_PIPELINE_CACHE));
}

RenderingDeviceDriverVulkan::PipelineCachePart::PipelineCachePart(PipelineCacheStore &p_store, uint64_t p_key, bool p_use) {
	if (p_use && p_store.is_open()) {
		store = &p_store;
		key = p_key;
		vk_cache = (VkPipelineCache)store->acquire(key);
	}
}

RenderingDeviceDriverVulkan::PipelineCachePart::~PipelineCachePart() {
	if (store) {
		store->release(key);
	}
}

bool RenderingDeviceDriverVulkan::pipeline_cache_create(const String &p_directory, uint64_t p_max_size) {
	if (caching_instance_count) {
		WARN_PRINT("There's already a RenderingDeviceDriverVulkan instance doing PSO caching. Only one can at the same time. This one won't.");
		return false;
	}

	// What makes a driver's cache data unusable by another. Drivers check their own header too, but not all of this.
	Vector<uint8_t> device;
	const uint32_t identity[4] = { physical_device_properties.vendorID, physical_device_properties.deviceID, physical_device_properties.driverVersion, uint32_t(sizeof(void *)) };
	device.resize(sizeof(identity) + VK_UUID_SIZE);
	memcpy(device.ptrw(), identity, sizeof(identity));
	memcpy(device.ptrw() + sizeof(identity), physical_device_properties.pipelineCacheUUID, VK_UUID_SIZE);

	pipeline_cache_backend.set_device(vk_device);
	if (!pipeline_cache_store.open(&pipeline_cache_backend, p_directory, device, p_max_size)) {
		WARN_PRINT(vformat("Can't keep a pipeline cache in %s.", p_directory));
		return false;
	}
	caching_instance_count++;
	const PipelineCacheStore::Statistics statistics = pipeline_cache_store.get_statistics();
	print_verbose(vformat("Startup PSO cache (%.1f MiB in %d parts)", statistics.bytes / (1024.0 * 1024.0), statistics.parts));
	return true;
}

void RenderingDeviceDriverVulkan::pipeline_cache_save(uint64_t p_min_growth, bool p_closing) {
	pipeline_cache_store.save(p_min_growth, p_closing);
	if (p_closing) {
		const PipelineCacheStore::Statistics statistics = pipeline_cache_store.get_statistics();
		print_verbose(vformat("PSO cache: %.1f MiB in %d parts, %d used by this launch (%d of them from earlier ones), %d dropped as unused for the longest", statistics.bytes / (1024.0 * 1024.0), statistics.parts, statistics.used, statistics.used_from_disk, statistics.evicted));
	}
}

void RenderingDeviceDriverVulkan::pipeline_cache_free() {
	DEV_ASSERT(pipeline_cache_store.is_open());
	pipeline_cache_store.close();

	DEV_ASSERT(caching_instance_count > 0);
	caching_instance_count--;
}

uint64_t RenderingDeviceDriverVulkan::_rt_pipeline_cache_key(VectorView<PipelineShader> p_shaders) {
	uint64_t key = 0;
	for (uint32_t i = 0; i < p_shaders.size(); i++) {
		const uint64_t spirv_hash = ((const ShaderInfo *)p_shaders[i].shader.id)->spirv_hash;
		key = _pipeline_cache_key_add(key, &spirv_hash, sizeof(spirv_hash));
	}
	return key;
}

bool RenderingDeviceDriverVulkan::_rt_pipeline_cache_enabled() {
	static const bool enabled = OS::get_singleton()->get_environment("BERLENGA_RT_PIPELINE_CACHE") != "none";
	return enabled;
}

void RenderingDeviceDriverVulkan::_rt_library_destroy(RaytracingPipelineID p_library) {
	{
		MutexLock lock(rt_library_cache_keys_mutex);
		rt_library_cache_keys.erase(p_library.id);
	}
	vkDestroyPipeline(vk_device, (VkPipeline)p_library.id, nullptr);
}

/*******************/
/**** RENDERING ****/
/*******************/

// ----- SUBPASS -----

// RDD::AttachmentLoadOp == VkAttachmentLoadOp.
static_assert(ENUM_MEMBERS_EQUAL(RDD::ATTACHMENT_LOAD_OP_LOAD, VK_ATTACHMENT_LOAD_OP_LOAD));
static_assert(ENUM_MEMBERS_EQUAL(RDD::ATTACHMENT_LOAD_OP_CLEAR, VK_ATTACHMENT_LOAD_OP_CLEAR));
static_assert(ENUM_MEMBERS_EQUAL(RDD::ATTACHMENT_LOAD_OP_DONT_CARE, VK_ATTACHMENT_LOAD_OP_DONT_CARE));

// RDD::AttachmentStoreOp == VkAttachmentStoreOp.
static_assert(ENUM_MEMBERS_EQUAL(RDD::ATTACHMENT_STORE_OP_STORE, VK_ATTACHMENT_STORE_OP_STORE));
static_assert(ENUM_MEMBERS_EQUAL(RDD::ATTACHMENT_STORE_OP_DONT_CARE, VK_ATTACHMENT_STORE_OP_DONT_CARE));

// Assuming Vulkan and RDD's are backed by uint32_t in:
// - VkSubpassDescription2::pPreserveAttachments and RDD::Subpass::preserve_attachments.
// - VkRenderPassCreateInfo2KHR::pCorrelatedViewMasks and p_view_correlation_mask.

static void _attachment_reference_to_vk(const RDD::AttachmentReference &p_attachment_reference, VkAttachmentReference2KHR *r_vk_attachment_reference) {
	*r_vk_attachment_reference = {};
	r_vk_attachment_reference->sType = VK_STRUCTURE_TYPE_ATTACHMENT_REFERENCE_2_KHR;
	r_vk_attachment_reference->attachment = p_attachment_reference.attachment;
	r_vk_attachment_reference->layout = RD_TO_VK_LAYOUT[p_attachment_reference.layout];
	r_vk_attachment_reference->aspectMask = (VkImageAspectFlags)p_attachment_reference.aspect;
}

RDD::RenderPassID RenderingDeviceDriverVulkan::render_pass_create(VectorView<Attachment> p_attachments, VectorView<Subpass> p_subpasses, VectorView<SubpassDependency> p_subpass_dependencies, uint32_t p_view_count, AttachmentReference p_fragment_density_map_attachment) {
	// These are only used if we use multiview but we need to define them in scope.
	const uint32_t view_mask = (1 << p_view_count) - 1;
	const uint32_t correlation_mask = (1 << p_view_count) - 1;

	VkAttachmentDescription2KHR *vk_attachments = ALLOCA_ARRAY(VkAttachmentDescription2KHR, p_attachments.size());
	for (uint32_t i = 0; i < p_attachments.size(); i++) {
		vk_attachments[i] = {};
		vk_attachments[i].sType = VK_STRUCTURE_TYPE_ATTACHMENT_DESCRIPTION_2_KHR;
		vk_attachments[i].format = RD_TO_VK_FORMAT[p_attachments[i].format];
		vk_attachments[i].samples = _ensure_supported_sample_count(p_attachments[i].samples);
		vk_attachments[i].loadOp = (VkAttachmentLoadOp)p_attachments[i].load_op;
		vk_attachments[i].storeOp = (VkAttachmentStoreOp)p_attachments[i].store_op;
		vk_attachments[i].stencilLoadOp = (VkAttachmentLoadOp)p_attachments[i].stencil_load_op;
		vk_attachments[i].stencilStoreOp = (VkAttachmentStoreOp)p_attachments[i].stencil_store_op;
		vk_attachments[i].initialLayout = RD_TO_VK_LAYOUT[p_attachments[i].initial_layout];
		vk_attachments[i].finalLayout = RD_TO_VK_LAYOUT[p_attachments[i].final_layout];
	}

	VkSubpassDescription2KHR *vk_subpasses = ALLOCA_ARRAY(VkSubpassDescription2KHR, p_subpasses.size());
	for (uint32_t i = 0; i < p_subpasses.size(); i++) {
		VkAttachmentReference2KHR *vk_subpass_input_attachments = ALLOCA_ARRAY(VkAttachmentReference2KHR, p_subpasses[i].input_references.size());
		for (uint32_t j = 0; j < p_subpasses[i].input_references.size(); j++) {
			_attachment_reference_to_vk(p_subpasses[i].input_references[j], &vk_subpass_input_attachments[j]);
		}

		VkAttachmentReference2KHR *vk_subpass_color_attachments = ALLOCA_ARRAY(VkAttachmentReference2KHR, p_subpasses[i].color_references.size());
		for (uint32_t j = 0; j < p_subpasses[i].color_references.size(); j++) {
			_attachment_reference_to_vk(p_subpasses[i].color_references[j], &vk_subpass_color_attachments[j]);
		}

		VkAttachmentReference2KHR *vk_subpass_resolve_attachments = ALLOCA_ARRAY(VkAttachmentReference2KHR, p_subpasses[i].resolve_references.size());
		for (uint32_t j = 0; j < p_subpasses[i].resolve_references.size(); j++) {
			_attachment_reference_to_vk(p_subpasses[i].resolve_references[j], &vk_subpass_resolve_attachments[j]);
		}

		VkAttachmentReference2KHR *vk_subpass_depth_stencil_attachment = nullptr;
		if (p_subpasses[i].depth_stencil_reference.attachment != AttachmentReference::UNUSED) {
			vk_subpass_depth_stencil_attachment = ALLOCA_SINGLE(VkAttachmentReference2KHR);
			_attachment_reference_to_vk(p_subpasses[i].depth_stencil_reference, vk_subpass_depth_stencil_attachment);
		}

		vk_subpasses[i] = {};
		vk_subpasses[i].sType = VK_STRUCTURE_TYPE_SUBPASS_DESCRIPTION_2_KHR;
		vk_subpasses[i].pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
		vk_subpasses[i].viewMask = p_view_count == 1 ? 0 : view_mask;
		vk_subpasses[i].inputAttachmentCount = p_subpasses[i].input_references.size();
		vk_subpasses[i].pInputAttachments = vk_subpass_input_attachments;
		vk_subpasses[i].colorAttachmentCount = p_subpasses[i].color_references.size();
		vk_subpasses[i].pColorAttachments = vk_subpass_color_attachments;
		vk_subpasses[i].pResolveAttachments = vk_subpass_resolve_attachments;
		vk_subpasses[i].pDepthStencilAttachment = vk_subpass_depth_stencil_attachment;
		vk_subpasses[i].preserveAttachmentCount = p_subpasses[i].preserve_attachments.size();
		vk_subpasses[i].pPreserveAttachments = p_subpasses[i].preserve_attachments.ptr();

		// Fragment shading rate.
		if (fsr_capabilities.attachment_supported && p_subpasses[i].fragment_shading_rate_reference.attachment != AttachmentReference::UNUSED) {
			VkAttachmentReference2KHR *vk_subpass_fsr_attachment = ALLOCA_SINGLE(VkAttachmentReference2KHR);
			*vk_subpass_fsr_attachment = {};
			vk_subpass_fsr_attachment->sType = VK_STRUCTURE_TYPE_ATTACHMENT_REFERENCE_2_KHR;
			vk_subpass_fsr_attachment->attachment = p_subpasses[i].fragment_shading_rate_reference.attachment;
			vk_subpass_fsr_attachment->layout = VK_IMAGE_LAYOUT_FRAGMENT_SHADING_RATE_ATTACHMENT_OPTIMAL_KHR;

			VkFragmentShadingRateAttachmentInfoKHR *vk_fsr_info = ALLOCA_SINGLE(VkFragmentShadingRateAttachmentInfoKHR);
			*vk_fsr_info = {};
			vk_fsr_info->sType = VK_STRUCTURE_TYPE_FRAGMENT_SHADING_RATE_ATTACHMENT_INFO_KHR;
			vk_fsr_info->pNext = vk_subpasses[i].pNext;
			vk_fsr_info->pFragmentShadingRateAttachment = vk_subpass_fsr_attachment;
			vk_fsr_info->shadingRateAttachmentTexelSize.width = p_subpasses[i].fragment_shading_rate_texel_size.x;
			vk_fsr_info->shadingRateAttachmentTexelSize.height = p_subpasses[i].fragment_shading_rate_texel_size.y;

			vk_subpasses[i].pNext = vk_fsr_info;
		}

		// Depth resolve.
		if (framebuffer_depth_resolve && p_subpasses[i].depth_resolve_reference.attachment != AttachmentReference::UNUSED) {
			VkAttachmentReference2KHR *vk_subpass_depth_resolve_attachment = ALLOCA_SINGLE(VkAttachmentReference2KHR);
			*vk_subpass_depth_resolve_attachment = {};
			vk_subpass_depth_resolve_attachment->sType = VK_STRUCTURE_TYPE_ATTACHMENT_REFERENCE_2_KHR;
			vk_subpass_depth_resolve_attachment->attachment = p_subpasses[i].depth_resolve_reference.attachment;
			vk_subpass_depth_resolve_attachment->layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

			VkSubpassDescriptionDepthStencilResolveKHR *vk_depth_resolve_info = ALLOCA_SINGLE(VkSubpassDescriptionDepthStencilResolveKHR);
			*vk_depth_resolve_info = {};
			vk_depth_resolve_info->sType = VK_STRUCTURE_TYPE_SUBPASS_DESCRIPTION_DEPTH_STENCIL_RESOLVE;
			vk_depth_resolve_info->pNext = vk_subpasses[i].pNext;
			vk_depth_resolve_info->depthResolveMode = depth_resolve_mode;
			vk_depth_resolve_info->stencilResolveMode = depth_resolve_stencil_mode;
			vk_depth_resolve_info->pDepthStencilResolveAttachment = vk_subpass_depth_resolve_attachment;

			vk_subpasses[i].pNext = vk_depth_resolve_info;
		}
	}

	VkSubpassDependency2KHR *vk_subpass_dependencies = ALLOCA_ARRAY(VkSubpassDependency2KHR, p_subpass_dependencies.size());
	for (uint32_t i = 0; i < p_subpass_dependencies.size(); i++) {
		vk_subpass_dependencies[i] = {};
		vk_subpass_dependencies[i].sType = VK_STRUCTURE_TYPE_SUBPASS_DEPENDENCY_2;
		vk_subpass_dependencies[i].srcSubpass = p_subpass_dependencies[i].src_subpass;
		vk_subpass_dependencies[i].dstSubpass = p_subpass_dependencies[i].dst_subpass;
		vk_subpass_dependencies[i].srcStageMask = _rd_to_vk_pipeline_stages(p_subpass_dependencies[i].src_stages);
		vk_subpass_dependencies[i].dstStageMask = _rd_to_vk_pipeline_stages(p_subpass_dependencies[i].dst_stages);
		vk_subpass_dependencies[i].srcAccessMask = _rd_to_vk_access_flags(p_subpass_dependencies[i].src_access);
		vk_subpass_dependencies[i].dstAccessMask = _rd_to_vk_access_flags(p_subpass_dependencies[i].dst_access);
	}

	VkRenderPassCreateInfo2KHR create_info = {};
	create_info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO_2_KHR;
	create_info.attachmentCount = p_attachments.size();
	create_info.pAttachments = vk_attachments;
	create_info.subpassCount = p_subpasses.size();
	create_info.pSubpasses = vk_subpasses;
	create_info.dependencyCount = p_subpass_dependencies.size();
	create_info.pDependencies = vk_subpass_dependencies;
	create_info.correlatedViewMaskCount = p_view_count == 1 ? 0 : 1;
	create_info.pCorrelatedViewMasks = p_view_count == 1 ? nullptr : &correlation_mask;

	// Multiview.
	if (p_view_count > 1 && device_functions.CreateRenderPass2KHR == nullptr) {
		// This is only required when not using vkCreateRenderPass2.
		// We add it if vkCreateRenderPass2KHR is not supported,
		// resulting this in being passed to our vkCreateRenderPass fallback.

		uint32_t *vk_view_masks = ALLOCA_ARRAY(uint32_t, p_subpasses.size());
		for (uint32_t i = 0; i < p_subpasses.size(); i++) {
			vk_view_masks[i] = view_mask;
		}

		VkRenderPassMultiviewCreateInfo *multiview_create_info = ALLOCA_SINGLE(VkRenderPassMultiviewCreateInfo);
		*multiview_create_info = {};
		multiview_create_info->sType = VK_STRUCTURE_TYPE_RENDER_PASS_MULTIVIEW_CREATE_INFO;
		multiview_create_info->subpassCount = p_subpasses.size();
		multiview_create_info->pViewMasks = vk_view_masks;
		multiview_create_info->correlationMaskCount = 1;
		multiview_create_info->pCorrelationMasks = &correlation_mask;

		create_info.pNext = multiview_create_info;
	}

	// Fragment density map.
	bool uses_fragment_density_map = fdm_capabilities.attachment_supported && p_fragment_density_map_attachment.attachment != AttachmentReference::UNUSED;
	if (uses_fragment_density_map) {
		VkRenderPassFragmentDensityMapCreateInfoEXT *vk_fdm_info = ALLOCA_SINGLE(VkRenderPassFragmentDensityMapCreateInfoEXT);
		vk_fdm_info->sType = VK_STRUCTURE_TYPE_RENDER_PASS_FRAGMENT_DENSITY_MAP_CREATE_INFO_EXT;
		vk_fdm_info->fragmentDensityMapAttachment.attachment = p_fragment_density_map_attachment.attachment;
		vk_fdm_info->fragmentDensityMapAttachment.layout = RD_TO_VK_LAYOUT[p_fragment_density_map_attachment.layout];
		vk_fdm_info->pNext = create_info.pNext;
		create_info.pNext = vk_fdm_info;
	}

	VkRenderPass vk_render_pass = VK_NULL_HANDLE;
	VkResult res = _create_render_pass(vk_device, &create_info, VKC::get_allocation_callbacks(VK_OBJECT_TYPE_RENDER_PASS), &vk_render_pass);
	ERR_FAIL_COND_V_MSG(res, RenderPassID(), vformat("Couldn't create Vulkan render pass (VkResult error %d).", res));

	RenderPassInfo *render_pass = VersatileResource::allocate<RenderPassInfo>(resources_allocator);
	render_pass->vk_render_pass = vk_render_pass;
	render_pass->uses_fragment_density_map = uses_fragment_density_map;
	return RenderPassID(render_pass);
}

void RenderingDeviceDriverVulkan::render_pass_free(RenderPassID p_render_pass) {
	RenderPassInfo *render_pass = (RenderPassInfo *)(p_render_pass.id);
	vkDestroyRenderPass(vk_device, render_pass->vk_render_pass, VKC::get_allocation_callbacks(VK_OBJECT_TYPE_RENDER_PASS));
	VersatileResource::free<RenderPassInfo>(resources_allocator, render_pass);
}

// ----- COMMANDS -----

static_assert(ARRAYS_COMPATIBLE_FIELDWISE(RDD::RenderPassClearValue, VkClearValue));

void RenderingDeviceDriverVulkan::command_begin_render_pass(CommandBufferID p_cmd_buffer, RenderPassID p_render_pass, FramebufferID p_framebuffer, CommandBufferType p_cmd_buffer_type, const Rect2i &p_rect, VectorView<RenderPassClearValue> p_clear_values) {
	CommandBufferInfo *command_buffer = (CommandBufferInfo *)(p_cmd_buffer.id);
	RenderPassInfo *render_pass = (RenderPassInfo *)(p_render_pass.id);
	Framebuffer *framebuffer = (Framebuffer *)(p_framebuffer.id);

	if (framebuffer->swap_chain_acquired) {
		// Insert a barrier to wait for the acquisition of the framebuffer before the render pass begins.
		VkImageMemoryBarrier image_barrier = {};
		image_barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
		image_barrier.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
		image_barrier.newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
		image_barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
		image_barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
		image_barrier.image = framebuffer->swap_chain_image;
		image_barrier.subresourceRange = framebuffer->swap_chain_image_subresource_range;
		vkCmdPipelineBarrier(command_buffer->vk_command_buffer, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, 0, 0, nullptr, 0, nullptr, 1, &image_barrier);
		framebuffer->swap_chain_acquired = false;
	}

	VkRenderPassBeginInfo render_pass_begin = {};
	render_pass_begin.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
	render_pass_begin.renderPass = render_pass->vk_render_pass;
	render_pass_begin.framebuffer = framebuffer->vk_framebuffer;

	render_pass_begin.renderArea.offset.x = p_rect.position.x;
	render_pass_begin.renderArea.offset.y = p_rect.position.y;
	render_pass_begin.renderArea.extent.width = p_rect.size.x;
	render_pass_begin.renderArea.extent.height = p_rect.size.y;

	render_pass_begin.clearValueCount = p_clear_values.size();
	render_pass_begin.pClearValues = (const VkClearValue *)p_clear_values.ptr();

	VkSubpassContents vk_subpass_contents = p_cmd_buffer_type == COMMAND_BUFFER_TYPE_PRIMARY ? VK_SUBPASS_CONTENTS_INLINE : VK_SUBPASS_CONTENTS_SECONDARY_COMMAND_BUFFERS;
	vkCmdBeginRenderPass(command_buffer->vk_command_buffer, &render_pass_begin, vk_subpass_contents);

	command_buffer->active_framebuffer = framebuffer;
	command_buffer->active_render_pass = render_pass;

#if PRINT_NATIVE_COMMANDS
	print_line(vformat("vkCmdBeginRenderPass Pass 0x%uX Framebuffer 0x%uX", p_render_pass.id, p_framebuffer.id));
#endif
}

void RenderingDeviceDriverVulkan::command_end_render_pass(CommandBufferID p_cmd_buffer) {
	CommandBufferInfo *command_buffer = (CommandBufferInfo *)(p_cmd_buffer.id);
	DEV_ASSERT(command_buffer->active_framebuffer != nullptr && "A framebuffer must be active.");
	DEV_ASSERT(command_buffer->active_render_pass != nullptr && "A render pass must be active.");

	if (device_functions.EndRenderPass2KHR != nullptr && fdm_capabilities.offset_supported && command_buffer->active_render_pass->uses_fragment_density_map) {
		LocalVector<VkOffset2D> fragment_density_offsets;
		if (VulkanHooks::get_singleton() != nullptr) {
			VulkanHooks::get_singleton()->get_fragment_density_offsets(fragment_density_offsets, fdm_capabilities.offset_granularity);
		}
		if (fragment_density_offsets.size() > 0) {
			VkSubpassFragmentDensityMapOffsetEndInfoQCOM offset_info = {};
			offset_info.sType = VK_STRUCTURE_TYPE_SUBPASS_FRAGMENT_DENSITY_MAP_OFFSET_END_INFO_QCOM;
			offset_info.pFragmentDensityOffsets = fragment_density_offsets.ptr();
			offset_info.fragmentDensityOffsetCount = fragment_density_offsets.size();

			VkSubpassEndInfo subpass_end_info = {};
			subpass_end_info.sType = VK_STRUCTURE_TYPE_SUBPASS_END_INFO;
			subpass_end_info.pNext = &offset_info;

			device_functions.EndRenderPass2KHR(command_buffer->vk_command_buffer, &subpass_end_info);
		} else {
			vkCmdEndRenderPass(command_buffer->vk_command_buffer);
		}
	} else {
		vkCmdEndRenderPass(command_buffer->vk_command_buffer);
	}

	command_buffer->active_render_pass = nullptr;
	command_buffer->active_framebuffer = nullptr;

#if PRINT_NATIVE_COMMANDS
	print_line("vkCmdEndRenderPass");
#endif
}

void RenderingDeviceDriverVulkan::command_next_render_subpass(CommandBufferID p_cmd_buffer, CommandBufferType p_cmd_buffer_type) {
	const CommandBufferInfo *command_buffer = (const CommandBufferInfo *)p_cmd_buffer.id;
	VkSubpassContents vk_subpass_contents = p_cmd_buffer_type == COMMAND_BUFFER_TYPE_PRIMARY ? VK_SUBPASS_CONTENTS_INLINE : VK_SUBPASS_CONTENTS_SECONDARY_COMMAND_BUFFERS;
	vkCmdNextSubpass(command_buffer->vk_command_buffer, vk_subpass_contents);
}

void RenderingDeviceDriverVulkan::command_render_set_viewport(CommandBufferID p_cmd_buffer, VectorView<Rect2i> p_viewports) {
	const CommandBufferInfo *command_buffer = (const CommandBufferInfo *)p_cmd_buffer.id;
	VkViewport *vk_viewports = ALLOCA_ARRAY(VkViewport, p_viewports.size());
	for (uint32_t i = 0; i < p_viewports.size(); i++) {
		vk_viewports[i] = {};
		vk_viewports[i].x = p_viewports[i].position.x;
		vk_viewports[i].y = p_viewports[i].position.y;
		vk_viewports[i].width = p_viewports[i].size.x;
		vk_viewports[i].height = p_viewports[i].size.y;
		vk_viewports[i].minDepth = 0.0f;
		vk_viewports[i].maxDepth = 1.0f;
	}
	vkCmdSetViewport(command_buffer->vk_command_buffer, 0, p_viewports.size(), vk_viewports);
}

void RenderingDeviceDriverVulkan::command_render_set_scissor(CommandBufferID p_cmd_buffer, VectorView<Rect2i> p_scissors) {
	const CommandBufferInfo *command_buffer = (const CommandBufferInfo *)p_cmd_buffer.id;
	vkCmdSetScissor(command_buffer->vk_command_buffer, 0, p_scissors.size(), (VkRect2D *)p_scissors.ptr());
}

void RenderingDeviceDriverVulkan::command_render_clear_attachments(CommandBufferID p_cmd_buffer, VectorView<AttachmentClear> p_attachment_clears, VectorView<Rect2i> p_rects) {
	const CommandBufferInfo *command_buffer = (const CommandBufferInfo *)p_cmd_buffer.id;

	VkClearAttachment *vk_clears = ALLOCA_ARRAY(VkClearAttachment, p_attachment_clears.size());
	for (uint32_t i = 0; i < p_attachment_clears.size(); i++) {
		vk_clears[i] = {};
		memcpy(&vk_clears[i].clearValue, &p_attachment_clears[i].value, sizeof(VkClearValue));
		vk_clears[i].colorAttachment = p_attachment_clears[i].color_attachment;
		vk_clears[i].aspectMask = p_attachment_clears[i].aspect;
	}

	VkClearRect *vk_rects = ALLOCA_ARRAY(VkClearRect, p_rects.size());
	for (uint32_t i = 0; i < p_rects.size(); i++) {
		vk_rects[i] = {};
		vk_rects[i].rect.offset.x = p_rects[i].position.x;
		vk_rects[i].rect.offset.y = p_rects[i].position.y;
		vk_rects[i].rect.extent.width = p_rects[i].size.x;
		vk_rects[i].rect.extent.height = p_rects[i].size.y;
		vk_rects[i].baseArrayLayer = 0;
		vk_rects[i].layerCount = 1;
	}

	vkCmdClearAttachments(command_buffer->vk_command_buffer, p_attachment_clears.size(), vk_clears, p_rects.size(), vk_rects);
}

void RenderingDeviceDriverVulkan::command_bind_render_pipeline(CommandBufferID p_cmd_buffer, PipelineID p_pipeline) {
	const CommandBufferInfo *command_buffer = (const CommandBufferInfo *)p_cmd_buffer.id;
	vkCmdBindPipeline(command_buffer->vk_command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, (VkPipeline)p_pipeline.id);
}

void RenderingDeviceDriverVulkan::command_bind_render_uniform_sets(CommandBufferID p_cmd_buffer, VectorView<UniformSetID> p_uniform_sets, ShaderID p_shader, uint32_t p_first_set_index, uint32_t p_set_count, uint32_t p_dynamic_offsets) {
	if (p_set_count == 0) {
		return;
	}

	thread_local LocalVector<VkDescriptorSet> sets;
	sets.clear();
	sets.resize(p_set_count);

	uint32_t dynamic_offsets[MAX_DYNAMIC_BUFFERS];
	uint32_t shift = 0u;
	uint32_t curr_dynamic_offset = 0u;

	for (uint32_t i = 0; i < p_set_count; i++) {
		const UniformSetInfo *usi = (const UniformSetInfo *)p_uniform_sets[i].id;

		sets[i] = usi->vk_descriptor_set;

		// At this point this assert should already have been validated.
		DEV_ASSERT(curr_dynamic_offset + usi->dynamic_buffers.size() <= MAX_DYNAMIC_BUFFERS);

		const uint32_t dynamic_offset_count = usi->dynamic_buffers.size();
		for (uint32_t j = 0u; j < dynamic_offset_count; ++j) {
			const uint32_t frame_idx = (p_dynamic_offsets >> shift) & 0xFu;
			shift += 4u;
			dynamic_offsets[curr_dynamic_offset++] = uint32_t(frame_idx * usi->dynamic_buffers[j]->size);
		}
	}

	const CommandBufferInfo *command_buffer = (const CommandBufferInfo *)p_cmd_buffer.id;
	const ShaderInfo *shader_info = (const ShaderInfo *)p_shader.id;
	vkCmdBindDescriptorSets(command_buffer->vk_command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, shader_info->vk_pipeline_layout, p_first_set_index, p_set_count, &sets[0], curr_dynamic_offset, dynamic_offsets);
}

// BERLENGA_SKIP_GPU=1: raster draws are left out; 2: compute dispatches, traces and acceleration structure
// builds too (records and vertices that a dispatch would write hold nothing valid). The scene's processor work stays (its
// culling, lists and recording), but for these calls, for profiling where a software Vulkan driver would draw a frame
// a minute. Pictures are empty, and with 2 so is all that is read back. The pipelines left unused are made of empty shaders.
static bool _skip_gpu(int p_level) {
	static const int level = OS::get_singleton()->get_environment("BERLENGA_SKIP_GPU").to_int();
	return level >= p_level;
}

// The shader of a pipeline that BERLENGA_SKIP_GPU leaves unused: void main() {}. The big ones take a software driver
// minutes each to compile, and what waits for a pipeline (ground captures, a mesh's first draw) then never comes.
// Null for the stages whose shaders stay (mesh, tessellation).
static VkShaderModule _empty_shader_module(VkDevice p_device, VkShaderStageFlagBits p_stage) {
	uint32_t model = 0;
	uint32_t mode[6] = {};
	uint32_t mode_words = 0;
	if (p_stage == VK_SHADER_STAGE_FRAGMENT_BIT) {
		model = 4;
		const uint32_t origin[3] = { (3 << 16) | 16, 1, 7 }; // OpExecutionMode %1 OriginUpperLeft
		memcpy(mode, origin, sizeof(origin));
		mode_words = 3;
	} else if (p_stage == VK_SHADER_STAGE_COMPUTE_BIT) {
		model = 5;
		const uint32_t size[6] = { (6 << 16) | 16, 1, 17, 1, 1, 1 }; // OpExecutionMode %1 LocalSize 1 1 1
		memcpy(mode, size, sizeof(size));
		mode_words = 6;
	} else if (p_stage != VK_SHADER_STAGE_VERTEX_BIT) {
		return VK_NULL_HANDLE;
	}
	LocalVector<uint32_t> code;
	const uint32_t head[] = {
		0x07230203, 0x00010000, 0, 5, 0,
		(2 << 16) | 17, 1, // OpCapability Shader
		(3 << 16) | 14, 0, 1, // OpMemoryModel Logical GLSL450
		(5 << 16) | 15, model, 1, 0x6e69616d, 0, // OpEntryPoint %1 "main"
	};
	const uint32_t body[] = {
		(2 << 16) | 19, 2, // %2 = OpTypeVoid
		(3 << 16) | 33, 3, 2, // %3 = OpTypeFunction %2
		(5 << 16) | 54, 2, 1, 0, 3, // %1 = OpFunction %2 None %3
		(2 << 16) | 248, 4, // %4 = OpLabel
		(1 << 16) | 253, // OpReturn
		(1 << 16) | 56, // OpFunctionEnd
	};
	for (uint32_t word : head) {
		code.push_back(word);
	}
	for (uint32_t i = 0; i < mode_words; i++) {
		code.push_back(mode[i]);
	}
	for (uint32_t word : body) {
		code.push_back(word);
	}
	VkShaderModuleCreateInfo info = {};
	info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
	info.codeSize = code.size() * sizeof(uint32_t);
	info.pCode = code.ptr();
	VkShaderModule module = VK_NULL_HANDLE;
	vkCreateShaderModule(p_device, &info, VKC::get_allocation_callbacks(VK_OBJECT_TYPE_SHADER_MODULE), &module);
	return module;
}

void RenderingDeviceDriverVulkan::command_render_draw(CommandBufferID p_cmd_buffer, uint32_t p_vertex_count, uint32_t p_instance_count, uint32_t p_base_vertex, uint32_t p_first_instance) {
	if (_skip_gpu(1)) {
		return;
	}
	const CommandBufferInfo *command_buffer = (const CommandBufferInfo *)p_cmd_buffer.id;
	vkCmdDraw(command_buffer->vk_command_buffer, p_vertex_count, p_instance_count, p_base_vertex, p_first_instance);
}

void RenderingDeviceDriverVulkan::command_render_draw_indexed(CommandBufferID p_cmd_buffer, uint32_t p_index_count, uint32_t p_instance_count, uint32_t p_first_index, int32_t p_vertex_offset, uint32_t p_first_instance) {
	if (_skip_gpu(1)) {
		return;
	}
	const CommandBufferInfo *command_buffer = (const CommandBufferInfo *)p_cmd_buffer.id;
	vkCmdDrawIndexed(command_buffer->vk_command_buffer, p_index_count, p_instance_count, p_first_index, p_vertex_offset, p_first_instance);
}

void RenderingDeviceDriverVulkan::command_render_draw_indexed_indirect(CommandBufferID p_cmd_buffer, BufferID p_indirect_buffer, uint64_t p_offset, uint32_t p_draw_count, uint32_t p_stride) {
	if (_skip_gpu(1)) {
		return;
	}
	const CommandBufferInfo *command_buffer = (const CommandBufferInfo *)p_cmd_buffer.id;
	const BufferInfo *buf_info = (const BufferInfo *)p_indirect_buffer.id;
	if (lavapipe_count_ones) {
		const BufferInfo *ones_info = (const BufferInfo *)lavapipe_count_ones.id;
		vkCmdDrawIndexedIndirectCount(command_buffer->vk_command_buffer, buf_info->vk_buffer, buf_info->offset + p_offset, ones_info->vk_buffer, ones_info->offset, p_draw_count, MAX(p_stride, uint32_t(sizeof(VkDrawIndexedIndirectCommand))));
		return;
	}
	vkCmdDrawIndexedIndirect(command_buffer->vk_command_buffer, buf_info->vk_buffer, buf_info->offset + p_offset, p_draw_count, p_stride);
}

void RenderingDeviceDriverVulkan::command_render_draw_indexed_indirect_count(CommandBufferID p_cmd_buffer, BufferID p_indirect_buffer, uint64_t p_offset, BufferID p_count_buffer, uint64_t p_count_buffer_offset, uint32_t p_max_draw_count, uint32_t p_stride) {
	if (_skip_gpu(1)) {
		return;
	}
	const CommandBufferInfo *command_buffer = (const CommandBufferInfo *)p_cmd_buffer.id;
	const BufferInfo *indirect_buf_info = (const BufferInfo *)p_indirect_buffer.id;
	const BufferInfo *count_buf_info = (const BufferInfo *)p_count_buffer.id;
	vkCmdDrawIndexedIndirectCount(command_buffer->vk_command_buffer, indirect_buf_info->vk_buffer, indirect_buf_info->offset + p_offset, count_buf_info->vk_buffer, count_buf_info->offset + p_count_buffer_offset, p_max_draw_count, p_stride);
}

void RenderingDeviceDriverVulkan::command_render_draw_indirect(CommandBufferID p_cmd_buffer, BufferID p_indirect_buffer, uint64_t p_offset, uint32_t p_draw_count, uint32_t p_stride) {
	if (_skip_gpu(1)) {
		return;
	}
	const CommandBufferInfo *command_buffer = (const CommandBufferInfo *)p_cmd_buffer.id;
	const BufferInfo *buf_info = (const BufferInfo *)p_indirect_buffer.id;
	if (lavapipe_count_ones) {
		const BufferInfo *ones_info = (const BufferInfo *)lavapipe_count_ones.id;
		vkCmdDrawIndirectCount(command_buffer->vk_command_buffer, buf_info->vk_buffer, buf_info->offset + p_offset, ones_info->vk_buffer, ones_info->offset, p_draw_count, MAX(p_stride, uint32_t(sizeof(VkDrawIndirectCommand))));
		return;
	}
	vkCmdDrawIndirect(command_buffer->vk_command_buffer, buf_info->vk_buffer, buf_info->offset + p_offset, p_draw_count, p_stride);
}

void RenderingDeviceDriverVulkan::command_render_draw_indirect_count(CommandBufferID p_cmd_buffer, BufferID p_indirect_buffer, uint64_t p_offset, BufferID p_count_buffer, uint64_t p_count_buffer_offset, uint32_t p_max_draw_count, uint32_t p_stride) {
	if (_skip_gpu(1)) {
		return;
	}
	const CommandBufferInfo *command_buffer = (const CommandBufferInfo *)p_cmd_buffer.id;
	const BufferInfo *indirect_buf_info = (const BufferInfo *)p_indirect_buffer.id;
	const BufferInfo *count_buf_info = (const BufferInfo *)p_count_buffer.id;
	vkCmdDrawIndirectCount(command_buffer->vk_command_buffer, indirect_buf_info->vk_buffer, indirect_buf_info->offset + p_offset, count_buf_info->vk_buffer, count_buf_info->offset + p_count_buffer_offset, p_max_draw_count, p_stride);
}

void RenderingDeviceDriverVulkan::command_render_draw_mesh_tasks(CommandBufferID p_cmd_buffer, uint32_t p_x, uint32_t p_y, uint32_t p_z) {
	if (_skip_gpu(1)) {
		return;
	}
	const CommandBufferInfo *command_buffer = (const CommandBufferInfo *)p_cmd_buffer.id;
	device_functions.CmdDrawMeshTasksEXT(command_buffer->vk_command_buffer, p_x, p_y, p_z);
}

void RenderingDeviceDriverVulkan::command_render_draw_mesh_tasks_indirect(CommandBufferID p_cmd_buffer, BufferID p_indirect_buffer, uint64_t p_offset, uint32_t p_draw_count, uint32_t p_stride) {
	if (_skip_gpu(1)) {
		return;
	}
	const CommandBufferInfo *command_buffer = (const CommandBufferInfo *)p_cmd_buffer.id;
	const BufferInfo *buf_info = (const BufferInfo *)p_indirect_buffer.id;
	device_functions.CmdDrawMeshTasksIndirectEXT(command_buffer->vk_command_buffer, buf_info->vk_buffer, buf_info->offset + p_offset, p_draw_count, p_stride);
}

void RenderingDeviceDriverVulkan::command_render_draw_mesh_tasks_indirect_count(CommandBufferID p_cmd_buffer, BufferID p_indirect_buffer, uint64_t p_offset, BufferID p_count_buffer, uint64_t p_count_buffer_offset, uint32_t p_max_draw_count, uint32_t p_stride) {
	if (_skip_gpu(1)) {
		return;
	}
	const CommandBufferInfo *command_buffer = (const CommandBufferInfo *)p_cmd_buffer.id;
	const BufferInfo *indirect_buf_info = (const BufferInfo *)p_indirect_buffer.id;
	const BufferInfo *count_buf_info = (const BufferInfo *)p_count_buffer.id;
	device_functions.CmdDrawMeshTasksIndirectCountEXT(command_buffer->vk_command_buffer, indirect_buf_info->vk_buffer, indirect_buf_info->offset + p_offset, count_buf_info->vk_buffer, count_buf_info->offset + p_count_buffer_offset, p_max_draw_count, p_stride);
}

const RDD::MeshShaderCapabilities &RenderingDeviceDriverVulkan::get_mesh_shader_capabilities() {
	return mesh_shader_capabilities;
}

void RenderingDeviceDriverVulkan::command_render_bind_vertex_buffers(CommandBufferID p_cmd_buffer, uint32_t p_binding_count, const BufferID *p_buffers, const uint64_t *p_offsets, uint64_t p_dynamic_offsets) {
	const CommandBufferInfo *command_buffer = (const CommandBufferInfo *)p_cmd_buffer.id;
	VkBuffer *vk_buffers = ALLOCA_ARRAY(VkBuffer, p_binding_count);
	uint64_t *vk_offsets = ALLOCA_ARRAY(uint64_t, p_binding_count);
	for (uint32_t i = 0; i < p_binding_count; i++) {
		const BufferInfo *buf_info = (const BufferInfo *)p_buffers[i].id;
		uint64_t offset = buf_info->offset + p_offsets[i];
		if (buf_info->is_dynamic()) {
			uint64_t frame_idx = p_dynamic_offsets & 0x3; // Assuming max 4 frames.
			p_dynamic_offsets >>= 2;
			offset += frame_idx * buf_info->size;
		}
		vk_buffers[i] = buf_info->vk_buffer;
		vk_offsets[i] = offset;
	}
	vkCmdBindVertexBuffers(command_buffer->vk_command_buffer, 0, p_binding_count, vk_buffers, vk_offsets);
}

void RenderingDeviceDriverVulkan::command_render_bind_index_buffer(CommandBufferID p_cmd_buffer, BufferID p_buffer, IndexBufferFormat p_format, uint64_t p_offset) {
	const CommandBufferInfo *command_buffer = (const CommandBufferInfo *)p_cmd_buffer.id;
	const BufferInfo *buf_info = (const BufferInfo *)p_buffer.id;
	vkCmdBindIndexBuffer(command_buffer->vk_command_buffer, buf_info->vk_buffer, buf_info->offset + p_offset, p_format == INDEX_BUFFER_FORMAT_UINT16 ? VK_INDEX_TYPE_UINT16 : VK_INDEX_TYPE_UINT32);
}

void RenderingDeviceDriverVulkan::command_render_set_blend_constants(CommandBufferID p_cmd_buffer, const Color &p_constants) {
	const CommandBufferInfo *command_buffer = (const CommandBufferInfo *)p_cmd_buffer.id;
	vkCmdSetBlendConstants(command_buffer->vk_command_buffer, p_constants.components);
}

void RenderingDeviceDriverVulkan::command_render_set_line_width(CommandBufferID p_cmd_buffer, float p_width) {
	const CommandBufferInfo *command_buffer = (const CommandBufferInfo *)p_cmd_buffer.id;
	vkCmdSetLineWidth(command_buffer->vk_command_buffer, p_width);
}

// ----- PIPELINE -----

static const VkPrimitiveTopology RD_TO_VK_PRIMITIVE[RDD::RENDER_PRIMITIVE_MAX] = {
	VK_PRIMITIVE_TOPOLOGY_POINT_LIST,
	VK_PRIMITIVE_TOPOLOGY_LINE_LIST,
	VK_PRIMITIVE_TOPOLOGY_LINE_LIST_WITH_ADJACENCY,
	VK_PRIMITIVE_TOPOLOGY_LINE_STRIP,
	VK_PRIMITIVE_TOPOLOGY_LINE_STRIP_WITH_ADJACENCY,
	VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
	VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST_WITH_ADJACENCY,
	VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP,
	VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP_WITH_ADJACENCY,
	VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP,
	VK_PRIMITIVE_TOPOLOGY_PATCH_LIST,
};

// RDD::PolygonCullMode == VkCullModeFlagBits.
static_assert(ENUM_MEMBERS_EQUAL(RDD::POLYGON_CULL_DISABLED, VK_CULL_MODE_NONE));
static_assert(ENUM_MEMBERS_EQUAL(RDD::POLYGON_CULL_FRONT, VK_CULL_MODE_FRONT_BIT));
static_assert(ENUM_MEMBERS_EQUAL(RDD::POLYGON_CULL_BACK, VK_CULL_MODE_BACK_BIT));

// RDD::StencilOperation == VkStencilOp.
static_assert(ENUM_MEMBERS_EQUAL(RDD::STENCIL_OP_KEEP, VK_STENCIL_OP_KEEP));
static_assert(ENUM_MEMBERS_EQUAL(RDD::STENCIL_OP_ZERO, VK_STENCIL_OP_ZERO));
static_assert(ENUM_MEMBERS_EQUAL(RDD::STENCIL_OP_REPLACE, VK_STENCIL_OP_REPLACE));
static_assert(ENUM_MEMBERS_EQUAL(RDD::STENCIL_OP_INCREMENT_AND_CLAMP, VK_STENCIL_OP_INCREMENT_AND_CLAMP));
static_assert(ENUM_MEMBERS_EQUAL(RDD::STENCIL_OP_DECREMENT_AND_CLAMP, VK_STENCIL_OP_DECREMENT_AND_CLAMP));
static_assert(ENUM_MEMBERS_EQUAL(RDD::STENCIL_OP_INVERT, VK_STENCIL_OP_INVERT));
static_assert(ENUM_MEMBERS_EQUAL(RDD::STENCIL_OP_INCREMENT_AND_WRAP, VK_STENCIL_OP_INCREMENT_AND_WRAP));
static_assert(ENUM_MEMBERS_EQUAL(RDD::STENCIL_OP_DECREMENT_AND_WRAP, VK_STENCIL_OP_DECREMENT_AND_WRAP));

// RDD::LogicOperation == VkLogicOp.
static_assert(ENUM_MEMBERS_EQUAL(RDD::LOGIC_OP_CLEAR, VK_LOGIC_OP_CLEAR));
static_assert(ENUM_MEMBERS_EQUAL(RDD::LOGIC_OP_AND, VK_LOGIC_OP_AND));
static_assert(ENUM_MEMBERS_EQUAL(RDD::LOGIC_OP_AND_REVERSE, VK_LOGIC_OP_AND_REVERSE));
static_assert(ENUM_MEMBERS_EQUAL(RDD::LOGIC_OP_COPY, VK_LOGIC_OP_COPY));
static_assert(ENUM_MEMBERS_EQUAL(RDD::LOGIC_OP_AND_INVERTED, VK_LOGIC_OP_AND_INVERTED));
static_assert(ENUM_MEMBERS_EQUAL(RDD::LOGIC_OP_NO_OP, VK_LOGIC_OP_NO_OP));
static_assert(ENUM_MEMBERS_EQUAL(RDD::LOGIC_OP_XOR, VK_LOGIC_OP_XOR));
static_assert(ENUM_MEMBERS_EQUAL(RDD::LOGIC_OP_OR, VK_LOGIC_OP_OR));
static_assert(ENUM_MEMBERS_EQUAL(RDD::LOGIC_OP_NOR, VK_LOGIC_OP_NOR));
static_assert(ENUM_MEMBERS_EQUAL(RDD::LOGIC_OP_EQUIVALENT, VK_LOGIC_OP_EQUIVALENT));
static_assert(ENUM_MEMBERS_EQUAL(RDD::LOGIC_OP_INVERT, VK_LOGIC_OP_INVERT));
static_assert(ENUM_MEMBERS_EQUAL(RDD::LOGIC_OP_OR_REVERSE, VK_LOGIC_OP_OR_REVERSE));
static_assert(ENUM_MEMBERS_EQUAL(RDD::LOGIC_OP_COPY_INVERTED, VK_LOGIC_OP_COPY_INVERTED));
static_assert(ENUM_MEMBERS_EQUAL(RDD::LOGIC_OP_OR_INVERTED, VK_LOGIC_OP_OR_INVERTED));
static_assert(ENUM_MEMBERS_EQUAL(RDD::LOGIC_OP_NAND, VK_LOGIC_OP_NAND));
static_assert(ENUM_MEMBERS_EQUAL(RDD::LOGIC_OP_SET, VK_LOGIC_OP_SET));

// RDD::BlendFactor == VkBlendFactor.
static_assert(ENUM_MEMBERS_EQUAL(RDD::BLEND_FACTOR_ZERO, VK_BLEND_FACTOR_ZERO));
static_assert(ENUM_MEMBERS_EQUAL(RDD::BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ONE));
static_assert(ENUM_MEMBERS_EQUAL(RDD::BLEND_FACTOR_SRC_COLOR, VK_BLEND_FACTOR_SRC_COLOR));
static_assert(ENUM_MEMBERS_EQUAL(RDD::BLEND_FACTOR_ONE_MINUS_SRC_COLOR, VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR));
static_assert(ENUM_MEMBERS_EQUAL(RDD::BLEND_FACTOR_DST_COLOR, VK_BLEND_FACTOR_DST_COLOR));
static_assert(ENUM_MEMBERS_EQUAL(RDD::BLEND_FACTOR_ONE_MINUS_DST_COLOR, VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR));
static_assert(ENUM_MEMBERS_EQUAL(RDD::BLEND_FACTOR_SRC_ALPHA, VK_BLEND_FACTOR_SRC_ALPHA));
static_assert(ENUM_MEMBERS_EQUAL(RDD::BLEND_FACTOR_ONE_MINUS_SRC_ALPHA, VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA));
static_assert(ENUM_MEMBERS_EQUAL(RDD::BLEND_FACTOR_DST_ALPHA, VK_BLEND_FACTOR_DST_ALPHA));
static_assert(ENUM_MEMBERS_EQUAL(RDD::BLEND_FACTOR_ONE_MINUS_DST_ALPHA, VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA));
static_assert(ENUM_MEMBERS_EQUAL(RDD::BLEND_FACTOR_CONSTANT_COLOR, VK_BLEND_FACTOR_CONSTANT_COLOR));
static_assert(ENUM_MEMBERS_EQUAL(RDD::BLEND_FACTOR_ONE_MINUS_CONSTANT_COLOR, VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_COLOR));
static_assert(ENUM_MEMBERS_EQUAL(RDD::BLEND_FACTOR_CONSTANT_ALPHA, VK_BLEND_FACTOR_CONSTANT_ALPHA));
static_assert(ENUM_MEMBERS_EQUAL(RDD::BLEND_FACTOR_ONE_MINUS_CONSTANT_ALPHA, VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_ALPHA));
static_assert(ENUM_MEMBERS_EQUAL(RDD::BLEND_FACTOR_SRC_ALPHA_SATURATE, VK_BLEND_FACTOR_SRC_ALPHA_SATURATE));
static_assert(ENUM_MEMBERS_EQUAL(RDD::BLEND_FACTOR_SRC1_COLOR, VK_BLEND_FACTOR_SRC1_COLOR));
static_assert(ENUM_MEMBERS_EQUAL(RDD::BLEND_FACTOR_ONE_MINUS_SRC1_COLOR, VK_BLEND_FACTOR_ONE_MINUS_SRC1_COLOR));
static_assert(ENUM_MEMBERS_EQUAL(RDD::BLEND_FACTOR_SRC1_ALPHA, VK_BLEND_FACTOR_SRC1_ALPHA));
static_assert(ENUM_MEMBERS_EQUAL(RDD::BLEND_FACTOR_ONE_MINUS_SRC1_ALPHA, VK_BLEND_FACTOR_ONE_MINUS_SRC1_ALPHA));

// RDD::BlendOperation == VkBlendOp.
static_assert(ENUM_MEMBERS_EQUAL(RDD::BLEND_OP_ADD, VK_BLEND_OP_ADD));
static_assert(ENUM_MEMBERS_EQUAL(RDD::BLEND_OP_SUBTRACT, VK_BLEND_OP_SUBTRACT));
static_assert(ENUM_MEMBERS_EQUAL(RDD::BLEND_OP_REVERSE_SUBTRACT, VK_BLEND_OP_REVERSE_SUBTRACT));
static_assert(ENUM_MEMBERS_EQUAL(RDD::BLEND_OP_MINIMUM, VK_BLEND_OP_MIN));
static_assert(ENUM_MEMBERS_EQUAL(RDD::BLEND_OP_MAXIMUM, VK_BLEND_OP_MAX));

// The stages re-spirv parsed of the last shader on each pipeline thread, kept while pipelines are being made (a
// shader's variants come one after another), then let go once no pipeline has been made for a few seconds (begin_segment()): a parsed
// stage is many times its SPIR-V, and holding one per worker thread kept up to ~170 MB after the first frames.
static struct {
	Mutex mutex;
	struct Entry {
		uint64_t serial = 0;
		// Every stage of the shader: a pipeline asks for its stages in turn, so holding only the last one asked for
		// re-parsed (inlined) each stage for every pipeline of a two-stage shader.
		LocalVector<std::shared_ptr<respv::Shader>> stages;
	};
	HashMap<Thread::ID, Entry> entries;
	std::atomic<uint64_t> last_use_usec{ 0 };
	std::atomic<bool> held{ false };
} respv_parse_cache;

// SPIR-V from the way a shader container packs it.
bool RenderingDeviceDriverVulkan::_unpack_stage(const PackedStage &p_stage, Vector<uint8_t> &r_spirv) {
	Vector<uint8_t> decompressed;
	const bool compressed = p_stage.decompressed_size > 0;
	if (compressed) {
		decompressed.resize(p_stage.decompressed_size);
		if (!RenderingShaderContainer::decompress_code(p_stage.code.ptr(), p_stage.code.size(), p_stage.flags, decompressed.ptrw(), decompressed.size())) {
			return false;
		}
	}
	const Vector<uint8_t> &code = compressed ? decompressed : p_stage.code;
	if (!(p_stage.flags & RenderingShaderContainerVulkan::COMPRESSION_FLAG_SMOLV)) {
		r_spirv = code;
	} else {
		r_spirv.resize(smolv::GetDecodedBufferSize(code.ptr(), code.size()));
		if (r_spirv.is_empty() || !smolv::Decode(code.ptr(), code.size(), r_spirv.ptrw(), r_spirv.size())) {
			return false;
		}
	}
#ifdef DEBUG_ENABLED
	// BERLENGA_MEDIUMP_16=1 runs `mediump` in 16 bits, as phones do, on a GPU or a CPU driver that would use 32: a shader that
	// needs more shows it without a phone.
	static const bool mediump_16 = OS::get_singleton()->has_environment("BERLENGA_MEDIUMP_16");
	LocalVector<uint32_t> half_spirv;
	if (mediump_16 && SPIRVRelaxedToHalf::convert((const uint32_t *)r_spirv.ptr(), r_spirv.size() / sizeof(uint32_t), half_spirv)) {
		r_spirv.resize(half_spirv.size() * sizeof(uint32_t));
		memcpy(r_spirv.ptrw(), half_spirv.ptr(), r_spirv.size());
	}
#endif
	return true;
}

bool RenderingDeviceDriverVulkan::_unpack_respv_stage(const PackedStage &p_stage, Vector<uint8_t> &r_spirv) const {
	if (!_unpack_stage(p_stage, r_spirv)) {
		return false;
	}
	if (moltenvk_msl32_fences_unsupported) {
		_spirv_lower_msl32_memory_ops(r_spirv, false);
	}
	return true;
}

std::shared_ptr<respv::Shader> RenderingDeviceDriverVulkan::_respv_parsed_stage(const ShaderInfo *p_shader_info, uint32_t p_stage) const {
	const Thread::ID thread = Thread::get_caller_id();
	respv_parse_cache.last_use_usec.store(OS::get_singleton()->get_ticks_usec(), std::memory_order_relaxed);
	{
		MutexLock lock(respv_parse_cache.mutex);
		const auto *e = respv_parse_cache.entries.getptr(thread);
		if (e && e->serial == p_shader_info->respv_serial && p_stage < e->stages.size() && e->stages[p_stage]) {
			return e->stages[p_stage];
		}
	}
	Vector<uint8_t> spirv;
	_unpack_respv_stage(p_shader_info->respv_stages[p_stage], spirv); // It unpacked when the shader was made.
	std::shared_ptr<respv::Shader> parsed = std::make_shared<respv::Shader>(spirv.ptr(), spirv.size(), true);
	{
		MutexLock lock(respv_parse_cache.mutex);
		auto &e = respv_parse_cache.entries[thread];
		if (e.serial != p_shader_info->respv_serial) {
			e.serial = p_shader_info->respv_serial;
			e.stages.clear(); // the stages it replaces are freed here, or by their last user
		}
		if (e.stages.size() <= p_stage) {
			e.stages.resize(p_stage + 1);
		}
		e.stages[p_stage] = parsed;
		respv_parse_cache.held.store(true, std::memory_order_relaxed);
	}
	return parsed;
}

void RenderingDeviceDriverVulkan::_respv_parse_cache_release_idle() {
	if (!respv_parse_cache.held.load(std::memory_order_relaxed)) {
		return;
	}
	const uint64_t now = OS::get_singleton()->get_ticks_usec();
	if (now - respv_parse_cache.last_use_usec.load(std::memory_order_relaxed) < 3000000) {
		return;
	}
	MutexLock lock(respv_parse_cache.mutex);
	respv_parse_cache.entries.clear(); // a thread still using one keeps its own reference
	respv_parse_cache.held.store(false, std::memory_order_relaxed);
}

RDD::PipelineID RenderingDeviceDriverVulkan::render_pipeline_create(
		ShaderID p_shader,
		VertexFormatID p_vertex_format,
		RenderPrimitive p_render_primitive,
		PipelineRasterizationState p_rasterization_state,
		PipelineMultisampleState p_multisample_state,
		PipelineDepthStencilState p_depth_stencil_state,
		PipelineColorBlendState p_blend_state,
		VectorView<int32_t> p_color_attachments,
		BitField<PipelineDynamicStateFlags> p_dynamic_state,
		RenderPassID p_render_pass,
		uint32_t p_render_subpass,
		VectorView<PipelineSpecializationConstant> p_specialization_constants) {
	// Vertex.
	const VkPipelineVertexInputStateCreateInfo *vertex_input_state_create_info = nullptr;
	if (p_vertex_format.id) {
		const VertexFormatInfo *vf_info = (const VertexFormatInfo *)p_vertex_format.id;
		vertex_input_state_create_info = &vf_info->vk_create_info;
	} else {
		VkPipelineVertexInputStateCreateInfo *null_vertex_input_state = ALLOCA_SINGLE(VkPipelineVertexInputStateCreateInfo);
		*null_vertex_input_state = {};
		null_vertex_input_state->sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
		vertex_input_state_create_info = null_vertex_input_state;
	}

	// Input assembly.
	VkPipelineInputAssemblyStateCreateInfo input_assembly_create_info = {};
	input_assembly_create_info.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
	input_assembly_create_info.topology = RD_TO_VK_PRIMITIVE[p_render_primitive];
	input_assembly_create_info.primitiveRestartEnable = (p_render_primitive == RENDER_PRIMITIVE_TRIANGLE_STRIPS_WITH_RESTART_INDEX);

	// Tessellation.
	VkPipelineTessellationStateCreateInfo tessellation_create_info = {};
	tessellation_create_info.sType = VK_STRUCTURE_TYPE_PIPELINE_TESSELLATION_STATE_CREATE_INFO;
	ERR_FAIL_COND_V_MSG(
			physical_device_properties.limits.maxTessellationPatchSize > 0 && (p_rasterization_state.patch_control_points < 1 || p_rasterization_state.patch_control_points > physical_device_properties.limits.maxTessellationPatchSize),
			PipelineID(),
			vformat("Invalid Vulkan tessellation patch control point count: %d. It must be between 1 and %d.",
					p_rasterization_state.patch_control_points,
					physical_device_properties.limits.maxTessellationPatchSize));
	tessellation_create_info.patchControlPoints = p_rasterization_state.patch_control_points;

	// Viewport.
	VkPipelineViewportStateCreateInfo viewport_state_create_info = {};
	viewport_state_create_info.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
	viewport_state_create_info.viewportCount = 1; // If VR extensions are supported at some point, this will have to be customizable in the framebuffer format.
	viewport_state_create_info.scissorCount = 1;

	// Rasterization.
	VkPipelineRasterizationStateCreateInfo rasterization_state_create_info = {};
	rasterization_state_create_info.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
	rasterization_state_create_info.depthClampEnable = p_rasterization_state.enable_depth_clamp;
	rasterization_state_create_info.rasterizerDiscardEnable = p_rasterization_state.discard_primitives;
	rasterization_state_create_info.polygonMode = p_rasterization_state.wireframe ? VK_POLYGON_MODE_LINE : VK_POLYGON_MODE_FILL;
	rasterization_state_create_info.cullMode = (PolygonCullMode)p_rasterization_state.cull_mode;
	rasterization_state_create_info.frontFace = (p_rasterization_state.front_face == POLYGON_FRONT_FACE_CLOCKWISE ? VK_FRONT_FACE_CLOCKWISE : VK_FRONT_FACE_COUNTER_CLOCKWISE);
	rasterization_state_create_info.depthBiasEnable = p_rasterization_state.depth_bias_enabled;
	rasterization_state_create_info.depthBiasConstantFactor = p_rasterization_state.depth_bias_constant_factor;
	rasterization_state_create_info.depthBiasClamp = p_rasterization_state.depth_bias_clamp;
	rasterization_state_create_info.depthBiasSlopeFactor = p_rasterization_state.depth_bias_slope_factor;
	rasterization_state_create_info.lineWidth = p_rasterization_state.line_width;

	// Multisample.
	VkPipelineMultisampleStateCreateInfo multisample_state_create_info = {};
	multisample_state_create_info.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
	multisample_state_create_info.rasterizationSamples = _ensure_supported_sample_count(p_multisample_state.sample_count);
	multisample_state_create_info.sampleShadingEnable = p_multisample_state.enable_sample_shading;
	multisample_state_create_info.minSampleShading = p_multisample_state.min_sample_shading;
	if (p_multisample_state.sample_mask.size()) {
		static_assert(ARRAYS_COMPATIBLE(uint32_t, VkSampleMask));
		multisample_state_create_info.pSampleMask = p_multisample_state.sample_mask.ptr();
	} else {
		multisample_state_create_info.pSampleMask = nullptr;
	}
	multisample_state_create_info.alphaToCoverageEnable = p_multisample_state.enable_alpha_to_coverage;
	multisample_state_create_info.alphaToOneEnable = p_multisample_state.enable_alpha_to_one;

	// Depth stencil.

	VkPipelineDepthStencilStateCreateInfo depth_stencil_state_create_info = {};
	depth_stencil_state_create_info.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
	depth_stencil_state_create_info.depthTestEnable = p_depth_stencil_state.enable_depth_test;
	depth_stencil_state_create_info.depthWriteEnable = p_depth_stencil_state.enable_depth_write;
	depth_stencil_state_create_info.depthCompareOp = (VkCompareOp)p_depth_stencil_state.depth_compare_operator;
	depth_stencil_state_create_info.depthBoundsTestEnable = p_depth_stencil_state.enable_depth_range;
	depth_stencil_state_create_info.stencilTestEnable = p_depth_stencil_state.enable_stencil;

	depth_stencil_state_create_info.front.failOp = (VkStencilOp)p_depth_stencil_state.front_op.fail;
	depth_stencil_state_create_info.front.passOp = (VkStencilOp)p_depth_stencil_state.front_op.pass;
	depth_stencil_state_create_info.front.depthFailOp = (VkStencilOp)p_depth_stencil_state.front_op.depth_fail;
	depth_stencil_state_create_info.front.compareOp = (VkCompareOp)p_depth_stencil_state.front_op.compare;
	depth_stencil_state_create_info.front.compareMask = p_depth_stencil_state.front_op.compare_mask;
	depth_stencil_state_create_info.front.writeMask = p_depth_stencil_state.front_op.write_mask;
	depth_stencil_state_create_info.front.reference = p_depth_stencil_state.front_op.reference;

	depth_stencil_state_create_info.back.failOp = (VkStencilOp)p_depth_stencil_state.back_op.fail;
	depth_stencil_state_create_info.back.passOp = (VkStencilOp)p_depth_stencil_state.back_op.pass;
	depth_stencil_state_create_info.back.depthFailOp = (VkStencilOp)p_depth_stencil_state.back_op.depth_fail;
	depth_stencil_state_create_info.back.compareOp = (VkCompareOp)p_depth_stencil_state.back_op.compare;
	depth_stencil_state_create_info.back.compareMask = p_depth_stencil_state.back_op.compare_mask;
	depth_stencil_state_create_info.back.writeMask = p_depth_stencil_state.back_op.write_mask;
	depth_stencil_state_create_info.back.reference = p_depth_stencil_state.back_op.reference;

	depth_stencil_state_create_info.minDepthBounds = p_depth_stencil_state.depth_range_min;
	depth_stencil_state_create_info.maxDepthBounds = p_depth_stencil_state.depth_range_max;

	// Blend state.

	VkPipelineColorBlendStateCreateInfo color_blend_state_create_info = {};
	color_blend_state_create_info.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
	color_blend_state_create_info.logicOpEnable = p_blend_state.enable_logic_op;
	color_blend_state_create_info.logicOp = (VkLogicOp)p_blend_state.logic_op;

	VkPipelineColorBlendAttachmentState *vk_attachment_states = ALLOCA_ARRAY(VkPipelineColorBlendAttachmentState, p_color_attachments.size());
	{
		for (uint32_t i = 0; i < p_color_attachments.size(); i++) {
			vk_attachment_states[i] = {};
			if (p_color_attachments[i] != ATTACHMENT_UNUSED) {
				vk_attachment_states[i].blendEnable = p_blend_state.attachments[i].enable_blend;

				vk_attachment_states[i].srcColorBlendFactor = (VkBlendFactor)p_blend_state.attachments[i].src_color_blend_factor;
				vk_attachment_states[i].dstColorBlendFactor = (VkBlendFactor)p_blend_state.attachments[i].dst_color_blend_factor;
				vk_attachment_states[i].colorBlendOp = (VkBlendOp)p_blend_state.attachments[i].color_blend_op;

				vk_attachment_states[i].srcAlphaBlendFactor = (VkBlendFactor)p_blend_state.attachments[i].src_alpha_blend_factor;
				vk_attachment_states[i].dstAlphaBlendFactor = (VkBlendFactor)p_blend_state.attachments[i].dst_alpha_blend_factor;
				vk_attachment_states[i].alphaBlendOp = (VkBlendOp)p_blend_state.attachments[i].alpha_blend_op;

				if (p_blend_state.attachments[i].write_r) {
					vk_attachment_states[i].colorWriteMask |= VK_COLOR_COMPONENT_R_BIT;
				}
				if (p_blend_state.attachments[i].write_g) {
					vk_attachment_states[i].colorWriteMask |= VK_COLOR_COMPONENT_G_BIT;
				}
				if (p_blend_state.attachments[i].write_b) {
					vk_attachment_states[i].colorWriteMask |= VK_COLOR_COMPONENT_B_BIT;
				}
				if (p_blend_state.attachments[i].write_a) {
					vk_attachment_states[i].colorWriteMask |= VK_COLOR_COMPONENT_A_BIT;
				}
			}
		}
	}
	color_blend_state_create_info.attachmentCount = p_color_attachments.size();
	color_blend_state_create_info.pAttachments = vk_attachment_states;

	color_blend_state_create_info.blendConstants[0] = p_blend_state.blend_constant.r;
	color_blend_state_create_info.blendConstants[1] = p_blend_state.blend_constant.g;
	color_blend_state_create_info.blendConstants[2] = p_blend_state.blend_constant.b;
	color_blend_state_create_info.blendConstants[3] = p_blend_state.blend_constant.a;

	// Dynamic state.

	VkPipelineDynamicStateCreateInfo dynamic_state_create_info = {};
	dynamic_state_create_info.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;

	static const uint32_t MAX_DYN_STATE_COUNT = 9;
	VkDynamicState *vk_dynamic_states = ALLOCA_ARRAY(VkDynamicState, MAX_DYN_STATE_COUNT);
	uint32_t vk_dynamic_states_count = 0;

	vk_dynamic_states[vk_dynamic_states_count] = VK_DYNAMIC_STATE_VIEWPORT; // Viewport and scissor are always dynamic.
	vk_dynamic_states_count++;
	vk_dynamic_states[vk_dynamic_states_count] = VK_DYNAMIC_STATE_SCISSOR;
	vk_dynamic_states_count++;
	if (p_dynamic_state.has_flag(DYNAMIC_STATE_LINE_WIDTH)) {
		vk_dynamic_states[vk_dynamic_states_count] = VK_DYNAMIC_STATE_LINE_WIDTH;
		vk_dynamic_states_count++;
	}
	if (p_dynamic_state.has_flag(DYNAMIC_STATE_DEPTH_BIAS)) {
		vk_dynamic_states[vk_dynamic_states_count] = VK_DYNAMIC_STATE_DEPTH_BIAS;
		vk_dynamic_states_count++;
	}
	if (p_dynamic_state.has_flag(DYNAMIC_STATE_BLEND_CONSTANTS)) {
		vk_dynamic_states[vk_dynamic_states_count] = VK_DYNAMIC_STATE_BLEND_CONSTANTS;
		vk_dynamic_states_count++;
	}
	if (p_dynamic_state.has_flag(DYNAMIC_STATE_DEPTH_BOUNDS)) {
		vk_dynamic_states[vk_dynamic_states_count] = VK_DYNAMIC_STATE_DEPTH_BOUNDS;
		vk_dynamic_states_count++;
	}
	if (p_dynamic_state.has_flag(DYNAMIC_STATE_STENCIL_COMPARE_MASK)) {
		vk_dynamic_states[vk_dynamic_states_count] = VK_DYNAMIC_STATE_STENCIL_COMPARE_MASK;
		vk_dynamic_states_count++;
	}
	if (p_dynamic_state.has_flag(DYNAMIC_STATE_STENCIL_WRITE_MASK)) {
		vk_dynamic_states[vk_dynamic_states_count] = VK_DYNAMIC_STATE_STENCIL_WRITE_MASK;
		vk_dynamic_states_count++;
	}
	if (p_dynamic_state.has_flag(DYNAMIC_STATE_STENCIL_REFERENCE)) {
		vk_dynamic_states[vk_dynamic_states_count] = VK_DYNAMIC_STATE_STENCIL_REFERENCE;
		vk_dynamic_states_count++;
	}
	DEV_ASSERT(vk_dynamic_states_count <= MAX_DYN_STATE_COUNT);

	dynamic_state_create_info.dynamicStateCount = vk_dynamic_states_count;
	dynamic_state_create_info.pDynamicStates = vk_dynamic_states;

	void *graphics_pipeline_nextptr = nullptr;

	if (fsr_capabilities.attachment_supported) {
		// Fragment shading rate.
		// If FSR is used, this defines how the different FSR types are combined.
		// combinerOps[0] decides how we use the output of pipeline and primitive (drawcall) FSR.
		// combinerOps[1] decides how we use the output of combinerOps[0] and our attachment FSR.

		VkPipelineFragmentShadingRateStateCreateInfoKHR *fsr_create_info = ALLOCA_SINGLE(VkPipelineFragmentShadingRateStateCreateInfoKHR);
		*fsr_create_info = {};
		fsr_create_info->sType = VK_STRUCTURE_TYPE_PIPELINE_FRAGMENT_SHADING_RATE_STATE_CREATE_INFO_KHR;
		fsr_create_info->fragmentSize = { 4, 4 };
		fsr_create_info->combinerOps[0] = VK_FRAGMENT_SHADING_RATE_COMBINER_OP_KEEP_KHR; // We don't use pipeline/primitive FSR so this really doesn't matter.
		fsr_create_info->combinerOps[1] = VK_FRAGMENT_SHADING_RATE_COMBINER_OP_REPLACE_KHR; // Always use the outcome of attachment FSR if enabled.
		if (p_rasterization_state.full_rate_shading) {
			// Berlenga: the pipeline's own 1x1 kept over the attachment (KEEP needs no non-trivial combiner support; with
			// no pipeline shading rate support the fragment size is ignored and the draw shades at 1x1 anyway).
			fsr_create_info->fragmentSize = { 1, 1 };
			fsr_create_info->combinerOps[1] = VK_FRAGMENT_SHADING_RATE_COMBINER_OP_KEEP_KHR;
		}

		graphics_pipeline_nextptr = fsr_create_info;
	}

	// Finally, pipeline create info.

	const ShaderInfo *shader_info = (const ShaderInfo *)p_shader.id;

	VkGraphicsPipelineCreateInfo pipeline_create_info = {};

	pipeline_create_info.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
	pipeline_create_info.pNext = graphics_pipeline_nextptr;
	pipeline_create_info.stageCount = shader_info->vk_stages_create_info.size();

	ERR_FAIL_COND_V_MSG(pipeline_create_info.stageCount == 0, PipelineID(),
			"Can't create Vulkan pipeline without shader module. Make sure shader modules are destroyed only after all associated pipelines are created.");
	VkPipelineShaderStageCreateInfo *vk_pipeline_stages = ALLOCA_ARRAY(VkPipelineShaderStageCreateInfo, shader_info->vk_stages_create_info.size());

	thread_local std::vector<uint8_t> respv_optimized_data;
	thread_local LocalVector<respv::SpecConstant> respv_spec_constants;
	thread_local LocalVector<VkShaderModule> respv_shader_modules;
	thread_local LocalVector<VkSpecializationMapEntry> specialization_entries;

#if RECORD_PIPELINE_STATISTICS
	thread_local LocalVector<uint64_t> respv_run_time;
	thread_local LocalVector<uint64_t> respv_size;
	uint32_t stage_count = shader_info->vk_stages_create_info.size();
	respv_run_time.clear();
	respv_size.clear();
	respv_run_time.resize_initialized(stage_count);
	respv_size.resize_initialized(stage_count);
#endif

	respv_shader_modules.clear();
	specialization_entries.clear();

	for (uint32_t i = 0; i < shader_info->vk_stages_create_info.size(); i++) {
		vk_pipeline_stages[i] = shader_info->vk_stages_create_info[i];

		if (p_specialization_constants.size()) {
			bool use_pipeline_spec_constants = true;
			const respv::Shader *respv_shader = nullptr;
			std::shared_ptr<respv::Shader> respv_parsed;
			if (i < shader_info->respv_stages.size() && !shader_info->respv_stages[i].code.is_empty()) {
				respv_parsed = _respv_parsed_stage(shader_info, i);
				respv_shader = respv_parsed->empty() ? nullptr : respv_parsed.get();
			}
			if (respv_shader) {
#if RECORD_PIPELINE_STATISTICS
				uint64_t respv_start_time = OS::get_singleton()->get_ticks_usec();
#endif
				// Attempt to optimize the shader using re-spirv before relying on the driver.
				respv_spec_constants.resize(p_specialization_constants.size());
				for (uint32_t j = 0; j < p_specialization_constants.size(); j++) {
					respv_spec_constants[j].specId = p_specialization_constants[j].constant_id;
					respv_spec_constants[j].values.resize(1);
					respv_spec_constants[j].values[0] = p_specialization_constants[j].int_value;
				}

				respv::Options respv_options;
#if RESPV_DONT_REMOVE_DEAD_CODE
				respv_options.removeDeadCode = false;
#endif
				if (respv::Optimizer::run(*respv_shader, respv_spec_constants.ptr(), respv_spec_constants.size(), respv_optimized_data, respv_options)) {
#if RESPV_VERBOSE
					String spec_constants;
					for (uint32_t j = 0; j < p_specialization_constants.size(); j++) {
						spec_constants += vformat("%d: %d", p_specialization_constants[j].constant_id, p_specialization_constants[j].int_value);
						if (j < p_specialization_constants.size() - 1) {
							spec_constants += ", ";
						}
					}

					print_line(vformat("re-spirv transformed the shader from %d bytes to %d bytes with constants %s (%d).", respv_shader->inlinedSpirvWords.size() * sizeof(uint32_t), respv_optimized_data.size(), spec_constants, p_shader.id));
#endif

					// Create the shader module with the optimized output.
					Aftermath::get_singleton()->register_shader(AFTERMATH_SHADER_SPIRV,
							reinterpret_cast<const uint8_t *>(respv_optimized_data.data()), respv_optimized_data.size());
					VkShaderModule shader_module = VK_NULL_HANDLE;
					VkShaderModuleCreateInfo shader_module_create_info = {};
					shader_module_create_info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
					shader_module_create_info.pCode = (const uint32_t *)(respv_optimized_data.data());
					shader_module_create_info.codeSize = respv_optimized_data.size();
					VkResult err = vkCreateShaderModule(vk_device, &shader_module_create_info, VKC::get_allocation_callbacks(VK_OBJECT_TYPE_SHADER_MODULE), &shader_module);
					if (err == VK_SUCCESS) {
						// Replace the module used in the creation info.
						vk_pipeline_stages[i].module = shader_module;
						respv_shader_modules.push_back(shader_module);
						use_pipeline_spec_constants = false;
					}

#if RECORD_PIPELINE_STATISTICS
					respv_run_time[i] = OS::get_singleton()->get_ticks_usec() - respv_start_time;
					respv_size[i] = respv_optimized_data.size();
#endif
				} else {
#if RESPV_VERBOSE
					print_line("re-spirv failed to optimize the shader.");
#endif
				}
			}

			if (use_pipeline_spec_constants) {
				// Use specialization constants through the driver.
				if (specialization_entries.is_empty()) {
					specialization_entries.resize(p_specialization_constants.size());
					for (uint32_t j = 0; j < p_specialization_constants.size(); j++) {
						specialization_entries[j] = {};
						specialization_entries[j].constantID = p_specialization_constants[j].constant_id;
						specialization_entries[j].offset = (const char *)&p_specialization_constants[j].int_value - (const char *)p_specialization_constants.ptr();
						specialization_entries[j].size = sizeof(uint32_t);
					}
				}

				VkSpecializationInfo *specialization_info = ALLOCA_SINGLE(VkSpecializationInfo);
				*specialization_info = {};
				specialization_info->dataSize = p_specialization_constants.size() * sizeof(PipelineSpecializationConstant);
				specialization_info->pData = p_specialization_constants.ptr();
				specialization_info->mapEntryCount = specialization_entries.size();
				specialization_info->pMapEntries = specialization_entries.ptr();

				vk_pipeline_stages[i].pSpecializationInfo = specialization_info;
			}
		}

		if (vk_pipeline_stages[i].module == VK_NULL_HANDLE) {
			// No re-spirv module for a stage whose plain module was never made (shader_create_from_container()): make
			// it now from the kept SPIR-V, for this pipeline only.
			Vector<uint8_t> spirv;
			_unpack_respv_stage(shader_info->respv_stages[i], spirv);
			VkShaderModuleCreateInfo shader_module_create_info = {};
			shader_module_create_info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
			shader_module_create_info.codeSize = spirv.size();
			shader_module_create_info.pCode = (const uint32_t *)(spirv.ptr());
			VkShaderModule shader_module = VK_NULL_HANDLE;
			VkResult err = vkCreateShaderModule(vk_device, &shader_module_create_info, VKC::get_allocation_callbacks(VK_OBJECT_TYPE_SHADER_MODULE), &shader_module);
			if (err != VK_SUCCESS) {
				for (VkShaderModule vk_module : respv_shader_modules) {
					vkDestroyShaderModule(vk_device, vk_module, VKC::get_allocation_callbacks(VK_OBJECT_TYPE_SHADER_MODULE));
				}
				respv_shader_modules.clear();
				ERR_FAIL_V_MSG(PipelineID(), vformat("Error (%d) creating a deferred shader module.", err));
			}
			vk_pipeline_stages[i].module = shader_module;
			respv_shader_modules.push_back(shader_module);
		}
	}

	if (p_rasterization_state.discard_primitives) {
		// Nothing is rasterized: a pipeline without fragment state may not have a fragment stage (VUID 06894).
		uint32_t kept = 0;
		for (uint32_t i = 0; i < pipeline_create_info.stageCount; i++) {
			if (vk_pipeline_stages[i].stage != VK_SHADER_STAGE_FRAGMENT_BIT) {
				vk_pipeline_stages[kept++] = vk_pipeline_stages[i];
			}
		}
		pipeline_create_info.stageCount = kept;
	}
	if (_skip_gpu(1)) {
		for (uint32_t i = 0; i < pipeline_create_info.stageCount; i++) {
			if (const VkShaderModule empty_module = _empty_shader_module(vk_device, vk_pipeline_stages[i].stage)) {
				vk_pipeline_stages[i].module = empty_module;
				respv_shader_modules.push_back(empty_module);
			}
		}
	}

	const RenderPassInfo *render_pass = (const RenderPassInfo *)(p_render_pass.id);
	pipeline_create_info.pStages = vk_pipeline_stages;
	pipeline_create_info.pVertexInputState = vertex_input_state_create_info;
	pipeline_create_info.pInputAssemblyState = &input_assembly_create_info;
	pipeline_create_info.pTessellationState = &tessellation_create_info;
	pipeline_create_info.pViewportState = &viewport_state_create_info;
	pipeline_create_info.pRasterizationState = &rasterization_state_create_info;
	pipeline_create_info.pMultisampleState = &multisample_state_create_info;
	pipeline_create_info.pDepthStencilState = &depth_stencil_state_create_info;
	pipeline_create_info.pColorBlendState = &color_blend_state_create_info;
	pipeline_create_info.pDynamicState = &dynamic_state_create_info;
	pipeline_create_info.layout = shader_info->vk_pipeline_layout;
	pipeline_create_info.renderPass = render_pass->vk_render_pass;
	pipeline_create_info.subpass = p_render_subpass;

#if RECORD_PIPELINE_STATISTICS
	uint64_t pipeline_start_time = OS::get_singleton()->get_ticks_usec();
#endif

	VkPipeline vk_pipeline = VK_NULL_HANDLE;
	const PipelineCachePart cache_part(pipeline_cache_store, shader_info->spirv_hash);
	VkResult err = vkCreateGraphicsPipelines(vk_device, cache_part, 1, &pipeline_create_info, VKC::get_allocation_callbacks(VK_OBJECT_TYPE_PIPELINE), &vk_pipeline);

	// Don't print error for VK_ERROR_UNKNOWN on Adreno 660.
	if (unlikely(err == VK_ERROR_UNKNOWN && driver_workarounds.dont_print_on_render_pipeline_creation_failure)) {
		return PipelineID();
	}

	ERR_FAIL_COND_V_MSG(err, PipelineID(), vformat("Couldn't create Vulkan graphics pipelines (VkResult error %d).", err));

#if RECORD_PIPELINE_STATISTICS
	{
		MutexLock lock(pipeline_statistics.file_access_mutex);
		uint64_t pipeline_creation_time = OS::get_singleton()->get_ticks_usec() - pipeline_start_time;
		for (uint32_t i = 0; i < shader_info->vk_stages_create_info.size(); i++) {
			PackedStringArray csv_array = {
				shader_info->name,
				String::num_uint64(hash_murmur3_buffer(shader_info->spirv_stage_bytes[i].ptr(), shader_info->spirv_stage_bytes[i].size())),
				String::num_uint64(i),
				String::num_uint64(respv_size[i] > 0),
				String::num_uint64(shader_info->original_stage_size[i]),
				String::num_uint64(respv_size[i] > 0 ? respv_size[i] : shader_info->spirv_stage_bytes[i].size()),
				String::num_uint64(respv_run_time[i] + pipeline_creation_time)
			};

			pipeline_statistics.file_access->store_csv_line(csv_array);
		}

		pipeline_statistics.file_access->flush();
	}
#endif

	// Destroy any modules created temporarily by re-spirv.
	for (VkShaderModule vk_module : respv_shader_modules) {
		vkDestroyShaderModule(vk_device, vk_module, VKC::get_allocation_callbacks(VK_OBJECT_TYPE_SHADER_MODULE));
	}

	return PipelineID(vk_pipeline);
}

/********************/
/**** RAYTRACING ****/
/********************/

// RDD::AccelerationStructureFlagBits == VkBuildAccelerationStructureFlagBitsKHR.
static_assert(ENUM_MEMBERS_EQUAL(RDD::ACCELERATION_STRUCTURE_ALLOW_UPDATE_BIT, VK_BUILD_ACCELERATION_STRUCTURE_ALLOW_UPDATE_BIT_KHR));
static_assert(ENUM_MEMBERS_EQUAL(RDD::ACCELERATION_STRUCTURE_ALLOW_COMPACTION_BIT, VK_BUILD_ACCELERATION_STRUCTURE_ALLOW_COMPACTION_BIT_KHR));
static_assert(ENUM_MEMBERS_EQUAL(RDD::ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT, VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR));
static_assert(ENUM_MEMBERS_EQUAL(RDD::ACCELERATION_STRUCTURE_PREFER_FAST_BUILD_BIT, VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_BUILD_BIT_KHR));
static_assert(ENUM_MEMBERS_EQUAL(RDD::ACCELERATION_STRUCTURE_LOW_MEMORY_BIT, VK_BUILD_ACCELERATION_STRUCTURE_LOW_MEMORY_BIT_KHR));

// RDD::AccelerationStructureGeometryFlagBits == VkGeometryFlagsKHR.
static_assert(ENUM_MEMBERS_EQUAL(RDD::ACCELERATION_STRUCTURE_GEOMETRY_OPAQUE_BIT, VK_GEOMETRY_OPAQUE_BIT_KHR));
static_assert(ENUM_MEMBERS_EQUAL(RDD::ACCELERATION_STRUCTURE_GEOMETRY_NO_DUPLICATE_ANY_HIT_INVOCATION_BIT, VK_GEOMETRY_NO_DUPLICATE_ANY_HIT_INVOCATION_BIT_KHR));

#if VULKAN_RAYTRACING_ENABLED
// Tracing a BLAS of linear swept spheres needs the pipeline, and each of its libraries, to allow them: a 64-bit
// VkPipelineCreateFlags2 bit, which replaces the create info's flags once chained.
void RenderingDeviceDriverVulkan::_rt_pipeline_allow_swept_spheres(VkRayTracingPipelineCreateInfoKHR &r_create_info, VkPipelineCreateFlags2CreateInfoKHR &r_flags2) {
	if (!raytracing_capabilities.linear_swept_spheres_support) {
		return;
	}
	r_flags2 = {};
	r_flags2.sType = VK_STRUCTURE_TYPE_PIPELINE_CREATE_FLAGS_2_CREATE_INFO_KHR;
	r_flags2.pNext = r_create_info.pNext;
	r_flags2.flags = VkPipelineCreateFlags2KHR(r_create_info.flags) | VK_PIPELINE_CREATE_2_RAY_TRACING_ALLOW_SPHERES_AND_LINEAR_SWEPT_SPHERES_BIT_NV;
	r_create_info.pNext = &r_flags2;
}

// Tracing a cluster BLAS needs the pipeline, and each of its libraries, to allow them.
void RenderingDeviceDriverVulkan::_rt_pipeline_allow_clusters(VkRayTracingPipelineCreateInfoKHR &r_create_info, VkRayTracingPipelineClusterAccelerationStructureCreateInfoNV &r_clusters) {
	if (!cluster_capabilities.supported || cluster_capabilities.dry_run) {
		return;
	}
	r_clusters = {};
	r_clusters.sType = VK_STRUCTURE_TYPE_RAY_TRACING_PIPELINE_CLUSTER_ACCELERATION_STRUCTURE_CREATE_INFO_NV;
	r_clusters.pNext = const_cast<void *>(r_create_info.pNext);
	r_clusters.allowClusterAccelerationStructure = VK_TRUE;
	r_create_info.pNext = &r_clusters;
}
#endif

RDD::AccelerationStructureID RenderingDeviceDriverVulkan::blas_create(VectorView<AccelerationStructureGeometry> p_geometries, BitField<AccelerationStructureFlagBits> p_flags) {
#if VULKAN_RAYTRACING_ENABLED
	// Opacity micromaps: the attachments and their usages live as long as the structure, since every build and
	// refit reads them through the geometries.
	bool has_micromap = false;
	uint32_t micromap_usage_total = 0;
	for (uint32_t i = 0; i < p_geometries.size(); i++) {
		if (p_geometries[i].type == AccelerationStructureGeometry::TYPE_TRIANGLES && p_geometries[i].geometry.triangles.micromap) {
			ERR_FAIL_COND_V_MSG(!opacity_micromap_capabilities.supported, AccelerationStructureID(), "Vulkan opacity micromaps are not supported by this device.");
			has_micromap = true;
			micromap_usage_total += p_geometries[i].geometry.triangles.micromap_usage_count;
		}
	}

	AccelerationStructureInfo *accel_info = VersatileResource::allocate<AccelerationStructureInfo>(resources_allocator);

	accel_info->geometries.resize(p_geometries.size());
	accel_info->range_infos.resize(p_geometries.size());
	if (has_micromap) {
		accel_info->micromap_attachments.resize(p_geometries.size());
		accel_info->micromap_usages.resize(micromap_usage_total);
	}
	for (uint32_t i = 0; i < p_geometries.size(); i++) {
		if (p_geometries[i].type == AccelerationStructureGeometry::TYPE_LINEAR_SWEPT_SPHERES) {
			ERR_FAIL_COND_V_MSG(!raytracing_capabilities.linear_swept_spheres_support, AccelerationStructureID(), "Vulkan linear swept spheres are not supported by this device.");
			accel_info->lss_data.resize(p_geometries.size());
			break;
		}
	}
	uint32_t micromap_usage_next = 0;

	thread_local LocalVector<uint32_t> max_primitive_counts;
	max_primitive_counts.resize(p_geometries.size());

	for (uint32_t i = 0; i < p_geometries.size(); i++) {
		const AccelerationStructureGeometry &geometry = p_geometries[i];

		VkAccelerationStructureGeometryKHR &vk_geometry = accel_info->geometries[i];
		vk_geometry = {};
		vk_geometry.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR;
		vk_geometry.flags = geometry.flags;

		uint32_t primitive_count = 0;
		switch (geometry.type) {
			case AccelerationStructureGeometry::TYPE_TRIANGLES: {
				const AccelerationStructureGeometry::Triangles &t = geometry.geometry.triangles;
				vk_geometry.geometryType = VK_GEOMETRY_TYPE_TRIANGLES_KHR;
				vk_geometry.geometry.triangles.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR;
				vk_geometry.geometry.triangles.vertexFormat = RD_TO_VK_FORMAT[t.vertex_format];
				vk_geometry.geometry.triangles.vertexData.deviceAddress = buffer_get_device_address(t.vertex_buffer) + t.vertex_offset;
				vk_geometry.geometry.triangles.vertexStride = t.vertex_stride;
				// Number of vertices in vertexData minus one, aka max vertex index.
				vk_geometry.geometry.triangles.maxVertex = (t.vertex_count ? (t.vertex_count - 1) : 0);

				if (t.index_buffer != BufferID()) {
					vk_geometry.geometry.triangles.indexType = (t.index_format == INDEX_BUFFER_FORMAT_UINT16 ? VK_INDEX_TYPE_UINT16 : VK_INDEX_TYPE_UINT32);
					vk_geometry.geometry.triangles.indexData.deviceAddress = buffer_get_device_address(t.index_buffer) + t.index_offset;
					primitive_count = t.index_count / 3;
				} else {
					vk_geometry.geometry.triangles.indexType = VK_INDEX_TYPE_NONE_KHR;
					primitive_count = t.vertex_count / 3;
				}

				if (t.transform_buffer != BufferID()) {
					vk_geometry.geometry.triangles.transformData.deviceAddress = buffer_get_device_address(t.transform_buffer) + t.transform_offset;
				}

				if (t.micromap) {
					const MicromapInfo *micromap_info = (const MicromapInfo *)t.micromap.id;
					// A geometry whose primitives all take special indices references no entry: no usage counts.
					VkMicromapUsageEXT *usages = t.micromap_usage_count > 0 ? accel_info->micromap_usages.ptr() + micromap_usage_next : nullptr;
					for (uint32_t j = 0; j < t.micromap_usage_count; j++) {
						usages[j].count = t.micromap_usages[j].count;
						usages[j].subdivisionLevel = t.micromap_usages[j].subdivision_level;
						usages[j].format = t.micromap_usages[j].format;
					}
					VkAccelerationStructureTrianglesOpacityMicromapEXT &attachment = accel_info->micromap_attachments[i];
					attachment = {};
					attachment.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_TRIANGLES_OPACITY_MICROMAP_EXT;
					attachment.indexType = t.micromap_index_format == INDEX_BUFFER_FORMAT_UINT16 ? VK_INDEX_TYPE_UINT16 : VK_INDEX_TYPE_UINT32;
					attachment.indexBuffer.deviceAddress = buffer_get_device_address(t.micromap_index_buffer) + t.micromap_index_offset;
					attachment.indexStride = t.micromap_index_format == INDEX_BUFFER_FORMAT_UINT16 ? sizeof(uint16_t) : sizeof(uint32_t);
					attachment.baseTriangle = 0;
					attachment.usageCountsCount = t.micromap_usage_count;
					attachment.pUsageCounts = usages;
					attachment.micromap = micromap_info->vk_micromap;
					vk_geometry.geometry.triangles.pNext = &attachment;
					micromap_usage_next += t.micromap_usage_count;
				}
			} break;

			case AccelerationStructureGeometry::TYPE_AABBS: {
				const AccelerationStructureGeometry::Aabbs &a = geometry.geometry.aabbs;
				ERR_FAIL_COND_V_MSG(a.stride < 24, AccelerationStructureID(), "AABB stride must be at least 24 bytes (two float3: min, max).");
				vk_geometry.geometryType = VK_GEOMETRY_TYPE_AABBS_KHR;
				vk_geometry.geometry.aabbs.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_AABBS_DATA_KHR;
				vk_geometry.geometry.aabbs.pNext = nullptr;
				vk_geometry.geometry.aabbs.data.deviceAddress = buffer_get_device_address(a.buffer) + a.offset;
				vk_geometry.geometry.aabbs.stride = a.stride;
				primitive_count = a.count;
			} break;

			case AccelerationStructureGeometry::TYPE_LINEAR_SWEPT_SPHERES: {
				// The swept spheres hang off the geometry itself; its union stays unused.
				const AccelerationStructureGeometry::LinearSweptSpheres &l = geometry.geometry.swept_spheres;
				VkAccelerationStructureGeometryLinearSweptSpheresDataNV &lss = accel_info->lss_data[i];
				lss = {};
				lss.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_LINEAR_SWEPT_SPHERES_DATA_NV;
				const VkDeviceAddress points = buffer_get_device_address(l.buffer) + l.offset;
				lss.vertexFormat = VK_FORMAT_R32G32B32_SFLOAT;
				lss.vertexData.deviceAddress = points;
				lss.vertexStride = l.stride;
				lss.radiusFormat = VK_FORMAT_R32_SFLOAT;
				lss.radiusData.deviceAddress = points + 12;
				lss.radiusStride = l.stride;
				lss.indexType = VK_INDEX_TYPE_UINT32;
				lss.indexData.deviceAddress = buffer_get_device_address(l.index_buffer) + l.index_offset;
				lss.indexStride = sizeof(uint32_t);
				lss.indexingMode = VK_RAY_TRACING_LSS_INDEXING_MODE_SUCCESSIVE_NV;
				lss.endCapsMode = VK_RAY_TRACING_LSS_PRIMITIVE_END_CAPS_MODE_CHAINED_NV;
				vk_geometry.geometryType = VK_GEOMETRY_TYPE_LINEAR_SWEPT_SPHERES_NV;
				vk_geometry.pNext = &lss;
				primitive_count = l.segment_count;
			} break;
		}

		VkAccelerationStructureBuildRangeInfoKHR &vk_range_info = accel_info->range_infos[i];
		vk_range_info = {};
		vk_range_info.primitiveCount = primitive_count;

		max_primitive_counts[i] = primitive_count;
	}

	accel_info->build_info = {};
	accel_info->build_info.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR;
	accel_info->build_info.type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
	accel_info->build_info.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
	accel_info->build_info.pGeometries = accel_info->geometries.ptr();
	accel_info->build_info.geometryCount = p_geometries.size();
	accel_info->build_info.flags = p_flags;

	VkAccelerationStructureBuildSizesInfoKHR size_info = {};
	size_info.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR;

	device_functions.GetAccelerationStructureBuildSizesKHR(vk_device, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &accel_info->build_info, max_primitive_counts.ptr(), &size_info);
	if (!_acceleration_structure_create(VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR, size_info, accel_info)) {
		// No storage (out of device memory): a structure without one would reach the driver as a null build target.
		VersatileResource::free(resources_allocator, accel_info);
		return AccelerationStructureID();
	}

	return AccelerationStructureID(accel_info);
#else
	return AccelerationStructureID();
#endif
}

#if VULKAN_RAYTRACING_ENABLED
static _FORCE_INLINE_ void _store_transform_transposed_3x4(const Transform3D &p_mtx, VkTransformMatrixKHR &r_mtx) {
	r_mtx.matrix[0][0] = p_mtx.basis.rows[0][0];
	r_mtx.matrix[0][1] = p_mtx.basis.rows[0][1];
	r_mtx.matrix[0][2] = p_mtx.basis.rows[0][2];
	r_mtx.matrix[0][3] = p_mtx.origin.x;
	r_mtx.matrix[1][0] = p_mtx.basis.rows[1][0];
	r_mtx.matrix[1][1] = p_mtx.basis.rows[1][1];
	r_mtx.matrix[1][2] = p_mtx.basis.rows[1][2];
	r_mtx.matrix[1][3] = p_mtx.origin.y;
	r_mtx.matrix[2][0] = p_mtx.basis.rows[2][0];
	r_mtx.matrix[2][1] = p_mtx.basis.rows[2][1];
	r_mtx.matrix[2][2] = p_mtx.basis.rows[2][2];
	r_mtx.matrix[2][3] = p_mtx.origin.z;
}
#endif

RDD::AccelerationStructureID RenderingDeviceDriverVulkan::tlas_create(uint32_t p_max_instance_count, BitField<AccelerationStructureFlagBits> p_flags) {
#if VULKAN_RAYTRACING_ENABLED
	AccelerationStructureInfo *accel_info = VersatileResource::allocate<AccelerationStructureInfo>(resources_allocator);

	accel_info->geometries.resize_initialized(1);
	accel_info->geometries[0].sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR;
	accel_info->geometries[0].geometryType = VK_GEOMETRY_TYPE_INSTANCES_KHR;
	accel_info->geometries[0].geometry.instances.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR;

	accel_info->build_info = {};
	accel_info->build_info.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR;
	accel_info->build_info.flags = p_flags;
	accel_info->build_info.geometryCount = 1;
	accel_info->build_info.pGeometries = &accel_info->geometries[0];
	accel_info->build_info.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
	accel_info->build_info.type = VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR;

	VkAccelerationStructureBuildSizesInfoKHR size_info = {};
	size_info.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR;
	device_functions.GetAccelerationStructureBuildSizesKHR(vk_device, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &accel_info->build_info, &p_max_instance_count, &size_info);

	accel_info->range_infos.resize_initialized(1);

	if (!_acceleration_structure_create(VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR, size_info, accel_info)) {
		VersatileResource::free(resources_allocator, accel_info);
		return AccelerationStructureID();
	}
	return AccelerationStructureID(accel_info);
#else
	return AccelerationStructureID();
#endif
}

void RenderingDeviceDriverVulkan::acceleration_structure_instance_write(uint8_t *r_driver_instance, const AccelerationStructureInstance &p_instance) {
#if VULKAN_RAYTRACING_ENABLED
	VkAccelerationStructureInstanceKHR *vk_instance = (VkAccelerationStructureInstanceKHR *)r_driver_instance;
	_store_transform_transposed_3x4(p_instance.transform, vk_instance->transform);
	vk_instance->instanceCustomIndex = p_instance.id;
	vk_instance->mask = p_instance.mask;
	vk_instance->instanceShaderBindingTableRecordOffset = p_instance.hit_sbt_offset;
	vk_instance->flags = p_instance.flags;

	if (p_instance.blas) {
		const AccelerationStructureInfo *blas_info = (const AccelerationStructureInfo *)p_instance.blas.id;
		vk_instance->accelerationStructureReference = blas_info->cached_device_address;
		if (cluster_capabilities.dry_run) {
			if (blas_info->cached_device_address != 0) {
				if (cluster_dry_run_stand_in == 0) {
					cluster_dry_run_stand_in = blas_info->cached_device_address;
				}
			} else if (cluster_dry_run_stand_in != 0) {
				// A cluster BLAS that was never built. Lavapipe's traversal can crash in a TLAS with many inactive
				// instances (no structure, or mask 0), so it holds a real one, shrunk to a point.
				vk_instance->accelerationStructureReference = cluster_dry_run_stand_in;
				for (int row = 0; row < 3; row++) {
					for (int column = 0; column < 3; column++) {
						vk_instance->transform.matrix[row][column] *= 1e-6f;
					}
				}
			}
		}
	} else {
		vk_instance->accelerationStructureReference = 0;
	}
#endif
}

#if VULKAN_RAYTRACING_ENABLED
static VkDeviceAddress _align_up_address(VkDeviceAddress address, VkDeviceAddress alignment) {
	return (address + (alignment - 1)) & ~(alignment - 1);
}
#endif

bool RenderingDeviceDriverVulkan::_acceleration_structure_create(VkAccelerationStructureTypeKHR p_type, VkAccelerationStructureBuildSizesInfoKHR p_size_info, AccelerationStructureInfo *r_accel_info) {
#if VULKAN_RAYTRACING_ENABLED
	// Scratch address must be a multiple of minAccelerationStructureScratchOffsetAlignment.
	r_accel_info->scratch_alignment = acceleration_structure_capabilities.min_acceleration_structure_scratch_offset_alignment;
	// When ALLOW_UPDATE is requested, scratch must accommodate the larger of build/update sizes
	// because the same scratch buffer is reused for both code paths.
	VkDeviceSize required_scratch = p_size_info.buildScratchSize;
	if (r_accel_info->build_info.flags & VK_BUILD_ACCELERATION_STRUCTURE_ALLOW_UPDATE_BIT_KHR) {
		required_scratch = MAX(required_scratch, p_size_info.updateScratchSize);
	}
	r_accel_info->scratch_size = required_scratch + r_accel_info->scratch_alignment;
	r_accel_info->full_storage_size = p_size_info.accelerationStructureSize;
	return _acceleration_structure_create_storage(p_type, p_size_info.accelerationStructureSize, r_accel_info, (r_accel_info->build_info.flags & VK_BUILD_ACCELERATION_STRUCTURE_ALLOW_COMPACTION_BIT_KHR) != 0);
#else
	return false;
#endif
}

// Creates the buffer and the structure in it, and points the build at them.
// p_to_compact: the full-size storage of a structure built to be compacted, in the build pool (MEMORY_POOL_AS_BUILD).
bool RenderingDeviceDriverVulkan::_acceleration_structure_create_storage(VkAccelerationStructureTypeKHR p_type, VkDeviceSize p_size, AccelerationStructureInfo *r_accel_info, bool p_to_compact) {
#if VULKAN_RAYTRACING_ENABLED
	RDD::BufferID buffer = _buffer_create(p_size, RDD::BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT | RDD::BUFFER_USAGE_STORAGE_BIT | RDD::BUFFER_USAGE_DEVICE_ADDRESS_BIT, RDD::MEMORY_ALLOCATION_TYPE_GPU, UINT64_MAX, p_to_compact);
	ERR_FAIL_COND_V(!buffer, false);

	VkAccelerationStructureCreateInfoKHR accel_create_info = {};
	accel_create_info.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR;
	accel_create_info.type = p_type;
	accel_create_info.size = p_size;
	accel_create_info.buffer = ((const BufferInfo *)buffer.id)->vk_buffer;
	accel_create_info.offset = ((const BufferInfo *)buffer.id)->offset;
	VkAccelerationStructureKHR vk_acceleration_structure = VK_NULL_HANDLE;
	VkResult err = device_functions.CreateAccelerationStructureKHR(vk_device, &accel_create_info, nullptr, &vk_acceleration_structure);
	if (err) {
		buffer_free(buffer);
		ERR_FAIL_V_MSG(false, vformat("Couldn't create Vulkan raytracing acceleration structure (VkResult error %d).", err));
	}
	r_accel_info->buffer = buffer;
	r_accel_info->vk_acceleration_structure = vk_acceleration_structure;
	r_accel_info->storage_size = p_size;
	r_accel_info->build_info.dstAccelerationStructure = vk_acceleration_structure;
	r_accel_info->cached_device_address = buffer_get_device_address(buffer);
	if (rt_validation_tracker) {
		rt_validation_tracker->add(r_accel_info->cached_device_address, p_type == VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR);
	}
	return true;
#else
	return false;
#endif
}

void RenderingDeviceDriverVulkan::acceleration_structure_free(AccelerationStructureID p_acceleration_structure) {
#if VULKAN_RAYTRACING_ENABLED
	AccelerationStructureInfo *accel_info = (AccelerationStructureInfo *)p_acceleration_structure.id;
	ERR_FAIL_NULL_MSG(accel_info, "Vulkan raytracing acceleration structure input parameter is not valid.");
	if (rt_validation_tracker) {
		rt_validation_tracker->erase(accel_info->cached_device_address);
	}
	if (accel_info->cached_device_address == cluster_dry_run_stand_in) {
		cluster_dry_run_stand_in = 0;
	}
	if (accel_info->buffer) {
		buffer_free(accel_info->buffer);
	}
	if (accel_info->vk_acceleration_structure) {
		device_functions.DestroyAccelerationStructureKHR(vk_device, accel_info->vk_acceleration_structure, nullptr);
	}
	VersatileResource::free(resources_allocator, accel_info);
#endif
}

uint32_t RenderingDeviceDriverVulkan::acceleration_structure_get_scratch_size_bytes(AccelerationStructureID p_acceleration_structure) {
	AccelerationStructureInfo *accel_info = (AccelerationStructureInfo *)p_acceleration_structure.id;
	ERR_FAIL_NULL_V_MSG(accel_info, 0, "Vulkan raytracing acceleration structure input parameter is not valid.");
	return accel_info->scratch_size;
}

bool RenderingDeviceDriverVulkan::acceleration_structure_compaction_is_supported() {
#if VULKAN_RAYTRACING_ENABLED
	return device_functions.CmdCopyAccelerationStructureKHR != nullptr && device_functions.CmdWriteAccelerationStructuresPropertiesKHR != nullptr;
#else
	return false;
#endif
}

RDD::QueryPoolID RenderingDeviceDriverVulkan::acceleration_structure_size_query_pool_create(uint32_t p_query_count) {
#if VULKAN_RAYTRACING_ENABLED
	VkQueryPoolCreateInfo query_pool_create_info = {};
	query_pool_create_info.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
	query_pool_create_info.queryType = VK_QUERY_TYPE_ACCELERATION_STRUCTURE_COMPACTED_SIZE_KHR;
	query_pool_create_info.queryCount = p_query_count;

	VkQueryPool vk_query_pool = VK_NULL_HANDLE;
	VkResult err = vkCreateQueryPool(vk_device, &query_pool_create_info, VKC::get_allocation_callbacks(VK_OBJECT_TYPE_QUERY_POOL), &vk_query_pool);
	ERR_FAIL_COND_V_MSG(err, QueryPoolID(), vformat("Couldn't create the acceleration structure size query pool (VkResult error %d).", err));
	return RDD::QueryPoolID(vk_query_pool);
#else
	return QueryPoolID();
#endif
}

void RenderingDeviceDriverVulkan::acceleration_structure_size_query_pool_free(QueryPoolID p_pool_id) {
	vkDestroyQueryPool(vk_device, (VkQueryPool)p_pool_id.id, VKC::get_allocation_callbacks(VK_OBJECT_TYPE_QUERY_POOL));
}

void RenderingDeviceDriverVulkan::acceleration_structure_size_query_pool_get_results(QueryPoolID p_pool_id, uint32_t p_query_count, uint64_t *r_results) {
	// The frame that wrote them has finished, so the wait returns at once; it only guards against reading garbage.
	VkResult err = vkGetQueryPoolResults(vk_device, (VkQueryPool)p_pool_id.id, 0, p_query_count, sizeof(uint64_t) * p_query_count, r_results, sizeof(uint64_t), VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT);
	if (err != VK_SUCCESS) {
		memset(r_results, 0, sizeof(uint64_t) * p_query_count);
	}
}

uint64_t RenderingDeviceDriverVulkan::acceleration_structure_get_size_bytes(AccelerationStructureID p_acceleration_structure) {
	const AccelerationStructureInfo *accel_info = (const AccelerationStructureInfo *)p_acceleration_structure.id;
	ERR_FAIL_NULL_V(accel_info, 0);
	return accel_info->storage_size;
}

// Moves the BLAS into new storage of p_size bytes; its old storage becomes a structure of its own with nothing to build.
RDD::AccelerationStructureID RenderingDeviceDriverVulkan::_blas_move_storage(AccelerationStructureInfo *p_accel_info, VkDeviceSize p_size) {
#if VULKAN_RAYTRACING_ENABLED
	AccelerationStructureInfo *old = VersatileResource::allocate<AccelerationStructureInfo>(resources_allocator);
	old->vk_acceleration_structure = p_accel_info->vk_acceleration_structure;
	old->buffer = p_accel_info->buffer;
	old->cached_device_address = p_accel_info->cached_device_address;
	old->storage_size = p_accel_info->storage_size;
	old->full_storage_size = p_accel_info->storage_size;
	old->scratch_alignment = p_accel_info->scratch_alignment;
	old->scratch_size = 0;
	old->build_info = {};

	// Back to full size (blas_restore_full_storage) means another build and compaction: the build pool again.
	if (!_acceleration_structure_create_storage(VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR, p_size, p_accel_info, p_size >= p_accel_info->full_storage_size)) {
		// Keep the old storage: the BLAS stays as it was.
		p_accel_info->vk_acceleration_structure = old->vk_acceleration_structure;
		p_accel_info->buffer = old->buffer;
		p_accel_info->cached_device_address = old->cached_device_address;
		p_accel_info->storage_size = old->storage_size;
		p_accel_info->build_info.dstAccelerationStructure = old->vk_acceleration_structure;
		VersatileResource::free(resources_allocator, old);
		return AccelerationStructureID();
	}
	return AccelerationStructureID(old);
#else
	return AccelerationStructureID();
#endif
}

RDD::AccelerationStructureID RenderingDeviceDriverVulkan::blas_compact_relocate(AccelerationStructureID p_acceleration_structure, uint64_t p_size) {
	AccelerationStructureInfo *accel_info = (AccelerationStructureInfo *)p_acceleration_structure.id;
	ERR_FAIL_NULL_V(accel_info, AccelerationStructureID());
	ERR_FAIL_COND_V(p_size == 0 || p_size > accel_info->storage_size, AccelerationStructureID());
	return _blas_move_storage(accel_info, p_size);
}

RDD::AccelerationStructureID RenderingDeviceDriverVulkan::blas_restore_full_storage(AccelerationStructureID p_acceleration_structure) {
	AccelerationStructureInfo *accel_info = (AccelerationStructureInfo *)p_acceleration_structure.id;
	ERR_FAIL_NULL_V(accel_info, AccelerationStructureID());
	if (accel_info->storage_size >= accel_info->full_storage_size) {
		return AccelerationStructureID();
	}
	return _blas_move_storage(accel_info, accel_info->full_storage_size);
}

void RenderingDeviceDriverVulkan::acceleration_structure_debug_record_build(AccelerationStructureID p_acceleration_structure, bool p_update, uint64_t p_frame) {
	if (!rt_validation_tracker) {
		return;
	}
	const AccelerationStructureInfo *accel_info = (const AccelerationStructureInfo *)p_acceleration_structure.id;
	ERR_FAIL_NULL_MSG(accel_info, "Vulkan raytracing acceleration structure input parameter is not valid.");

	void *stack[RTValidationTracker::MAX_STACK_FRAMES];
	// Skip this function so the stack starts in RenderingDevice.
	const uint32_t stack_size = backtrace_capture(stack, RTValidationTracker::MAX_STACK_FRAMES, 1);
	const RTValidationTracker::BuildOperation operation = p_update ? RTValidationTracker::BUILD_OPERATION_UPDATE : RTValidationTracker::BUILD_OPERATION_BUILD;
	rt_validation_tracker->record_build(accel_info->cached_device_address, operation, p_frame, Span<void *>(stack, stack_size));
}

VkStridedDeviceAddressRegionKHR RenderingDeviceDriverVulkan::_sbt_to_vk_strided_device_address_region(const ShaderBindingTable &p_sbt) {
	VkStridedDeviceAddressRegionKHR vk_strided_device_address_region = {};
	if (p_sbt.buffer) {
		vk_strided_device_address_region.deviceAddress = buffer_get_device_address(p_sbt.buffer) + p_sbt.offset;
		vk_strided_device_address_region.stride = p_sbt.stride;
		vk_strided_device_address_region.size = p_sbt.size;

		DEV_ASSERT((vk_strided_device_address_region.deviceAddress & (raytracing_capabilities.shader_group_base_alignment - 1)) == 0 && "Shader binding table address must be aligned to API_TRAIT_SHADER_GROUP_BASE_ALIGNMENT.");
		DEV_ASSERT((vk_strided_device_address_region.stride & (raytracing_capabilities.shader_group_handle_alignment - 1)) == 0 && "Shader binding table stride must be aligned to API_TRAIT_SHADER_GROUP_HANDLE_ALIGNMENT.");
	}
	return vk_strided_device_address_region;
}

// ----- COMMANDS -----

void RenderingDeviceDriverVulkan::command_build_blas(CommandBufferID p_cmd_buffer, AccelerationStructureID p_acceleration_structure, BufferID p_scratch_buffer, uint64_t p_scratch_offset) {
#if VULKAN_RAYTRACING_ENABLED
	if (_skip_gpu(2)) {
		return;
	}
	const CommandBufferInfo *command_buffer = (const CommandBufferInfo *)p_cmd_buffer.id;
	AccelerationStructureInfo *accel_info = (AccelerationStructureInfo *)p_acceleration_structure.id;

	VkAccelerationStructureBuildGeometryInfoKHR *build_info = &accel_info->build_info;
	build_info->mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
	build_info->srcAccelerationStructure = VK_NULL_HANDLE;
	build_info->dstAccelerationStructure = accel_info->vk_acceleration_structure;
	VkDeviceAddress scratch_address = buffer_get_device_address(p_scratch_buffer) + p_scratch_offset;
	build_info->scratchData.deviceAddress = _align_up_address(scratch_address, accel_info->scratch_alignment);

	const VkAccelerationStructureBuildRangeInfoKHR *range_infos = accel_info->range_infos.ptr();

	vkCmdBuildAccelerationStructuresKHR(command_buffer->vk_command_buffer, 1, build_info, &range_infos);
#endif
}

void RenderingDeviceDriverVulkan::command_update_blas(CommandBufferID p_cmd_buffer, AccelerationStructureID p_acceleration_structure, BufferID p_scratch_buffer, uint64_t p_scratch_offset) {
#if VULKAN_RAYTRACING_ENABLED
	if (_skip_gpu(2)) {
		return;
	}
	const CommandBufferInfo *command_buffer = (const CommandBufferInfo *)p_cmd_buffer.id;
	AccelerationStructureInfo *accel_info = (AccelerationStructureInfo *)p_acceleration_structure.id;

	VkAccelerationStructureBuildGeometryInfoKHR *build_info = &accel_info->build_info;
	build_info->mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_UPDATE_KHR;
	build_info->srcAccelerationStructure = accel_info->vk_acceleration_structure;
	build_info->dstAccelerationStructure = accel_info->vk_acceleration_structure;
	VkDeviceAddress scratch_address = buffer_get_device_address(p_scratch_buffer) + p_scratch_offset;
	build_info->scratchData.deviceAddress = _align_up_address(scratch_address, accel_info->scratch_alignment);

	const VkAccelerationStructureBuildRangeInfoKHR *range_infos = accel_info->range_infos.ptr();

	device_functions.CmdBuildAccelerationStructuresKHR(command_buffer->vk_command_buffer, 1, build_info, &range_infos);
#endif
}

void RenderingDeviceDriverVulkan::command_acceleration_structure_size_query_reset(CommandBufferID p_cmd_buffer, QueryPoolID p_pool_id, uint32_t p_first_query, uint32_t p_query_count) {
	const CommandBufferInfo *command_buffer = (const CommandBufferInfo *)p_cmd_buffer.id;
	vkCmdResetQueryPool(command_buffer->vk_command_buffer, (VkQueryPool)p_pool_id.id, p_first_query, p_query_count);
}

void RenderingDeviceDriverVulkan::command_acceleration_structure_write_compacted_size(CommandBufferID p_cmd_buffer, AccelerationStructureID p_acceleration_structure, QueryPoolID p_pool_id, uint32_t p_query) {
#if VULKAN_RAYTRACING_ENABLED
	const CommandBufferInfo *command_buffer = (const CommandBufferInfo *)p_cmd_buffer.id;
	const AccelerationStructureInfo *accel_info = (const AccelerationStructureInfo *)p_acceleration_structure.id;
	device_functions.CmdWriteAccelerationStructuresPropertiesKHR(command_buffer->vk_command_buffer, 1, &accel_info->vk_acceleration_structure, VK_QUERY_TYPE_ACCELERATION_STRUCTURE_COMPACTED_SIZE_KHR, (VkQueryPool)p_pool_id.id, p_query);
#endif
}

void RenderingDeviceDriverVulkan::command_copy_acceleration_structure_compact(CommandBufferID p_cmd_buffer, AccelerationStructureID p_src, AccelerationStructureID p_dst) {
#if VULKAN_RAYTRACING_ENABLED
	if (_skip_gpu(2)) {
		return;
	}
	const CommandBufferInfo *command_buffer = (const CommandBufferInfo *)p_cmd_buffer.id;
	VkCopyAccelerationStructureInfoKHR copy_info = {};
	copy_info.sType = VK_STRUCTURE_TYPE_COPY_ACCELERATION_STRUCTURE_INFO_KHR;
	copy_info.src = ((const AccelerationStructureInfo *)p_src.id)->vk_acceleration_structure;
	copy_info.dst = ((const AccelerationStructureInfo *)p_dst.id)->vk_acceleration_structure;
	copy_info.mode = VK_COPY_ACCELERATION_STRUCTURE_MODE_COMPACT_KHR;
	device_functions.CmdCopyAccelerationStructureKHR(command_buffer->vk_command_buffer, &copy_info);
#endif
}

// ----- OPACITY MICROMAP -----

const RDD::OpacityMicromapCapabilities &RenderingDeviceDriverVulkan::get_opacity_micromap_capabilities() {
	return opacity_micromap_capabilities;
}

#if VULKAN_RAYTRACING_ENABLED
static void _micromap_usages_to_vk(VectorView<RDD::MicromapUsage> p_usages, TightLocalVector<VkMicromapUsageEXT> &r_usages) {
	r_usages.resize(p_usages.size());
	for (uint32_t i = 0; i < p_usages.size(); i++) {
		r_usages[i].count = p_usages[i].count;
		r_usages[i].subdivisionLevel = p_usages[i].subdivision_level;
		r_usages[i].format = p_usages[i].format;
	}
}

static VkMicromapBuildInfoEXT _micromap_build_info(const TightLocalVector<VkMicromapUsageEXT> &p_usages) {
	VkMicromapBuildInfoEXT build_info = {};
	build_info.sType = VK_STRUCTURE_TYPE_MICROMAP_BUILD_INFO_EXT;
	build_info.type = VK_MICROMAP_TYPE_OPACITY_MICROMAP_EXT;
	build_info.flags = VK_BUILD_MICROMAP_PREFER_FAST_TRACE_BIT_EXT;
	build_info.mode = VK_BUILD_MICROMAP_MODE_BUILD_EXT;
	build_info.usageCountsCount = p_usages.size();
	build_info.pUsageCounts = p_usages.ptr();
	build_info.triangleArrayStride = sizeof(VkMicromapTriangleEXT);
	return build_info;
}
#endif

void RenderingDeviceDriverVulkan::micromap_get_build_sizes(VectorView<MicromapUsage> p_usages, uint64_t &r_size, uint64_t &r_scratch_size) {
	r_size = 0;
	r_scratch_size = 0;
#if VULKAN_RAYTRACING_ENABLED
	ERR_FAIL_COND_MSG(!opacity_micromap_capabilities.supported, "Vulkan opacity micromaps are not supported by this device.");
	TightLocalVector<VkMicromapUsageEXT> usages;
	_micromap_usages_to_vk(p_usages, usages);
	const VkMicromapBuildInfoEXT build_info = _micromap_build_info(usages);
	VkMicromapBuildSizesInfoEXT size_info = {};
	size_info.sType = VK_STRUCTURE_TYPE_MICROMAP_BUILD_SIZES_INFO_EXT;
	vkGetMicromapBuildSizesEXT(vk_device, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &build_info, &size_info);
	r_size = size_info.micromapSize;
	// The build aligns the scratch's address up, so the size carries the alignment.
	r_scratch_size = size_info.buildScratchSize + acceleration_structure_capabilities.min_acceleration_structure_scratch_offset_alignment;
#endif
}

RDD::MicromapID RenderingDeviceDriverVulkan::micromap_create(BufferID p_storage, uint64_t p_size, VectorView<MicromapUsage> p_usages) {
#if VULKAN_RAYTRACING_ENABLED
	ERR_FAIL_COND_V_MSG(!opacity_micromap_capabilities.supported, MicromapID(), "Vulkan opacity micromaps are not supported by this device.");
	ERR_FAIL_COND_V(!p_storage, MicromapID());
	MicromapInfo *micromap_info = VersatileResource::allocate<MicromapInfo>(resources_allocator);
	_micromap_usages_to_vk(p_usages, micromap_info->usages);
	const VkMicromapBuildInfoEXT build_info = _micromap_build_info(micromap_info->usages);
	VkMicromapBuildSizesInfoEXT size_info = {};
	size_info.sType = VK_STRUCTURE_TYPE_MICROMAP_BUILD_SIZES_INFO_EXT;
	vkGetMicromapBuildSizesEXT(vk_device, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &build_info, &size_info);
	if (size_info.micromapSize > p_size) {
		VersatileResource::free(resources_allocator, micromap_info);
		ERR_FAIL_V_MSG(MicromapID(), "The micromap's storage is smaller than the driver's size for its usages.");
	}

	VkMicromapCreateInfoEXT create_info = {};
	create_info.sType = VK_STRUCTURE_TYPE_MICROMAP_CREATE_INFO_EXT;
	create_info.buffer = ((const BufferInfo *)p_storage.id)->vk_buffer;
	create_info.offset = ((const BufferInfo *)p_storage.id)->offset;
	create_info.size = size_info.micromapSize;
	create_info.type = VK_MICROMAP_TYPE_OPACITY_MICROMAP_EXT;
	const VkResult err = vkCreateMicromapEXT(vk_device, &create_info, nullptr, &micromap_info->vk_micromap);
	if (err != VK_SUCCESS) {
		VersatileResource::free(resources_allocator, micromap_info);
		ERR_FAIL_V_MSG(MicromapID(), vformat("Couldn't create a Vulkan opacity micromap (VkResult error %d).", err));
	}
	return MicromapID(micromap_info);
#else
	return MicromapID();
#endif
}

void RenderingDeviceDriverVulkan::micromap_free(MicromapID p_micromap) {
#if VULKAN_RAYTRACING_ENABLED
	MicromapInfo *micromap_info = (MicromapInfo *)p_micromap.id;
	ERR_FAIL_NULL(micromap_info);
	if (micromap_info->vk_micromap != VK_NULL_HANDLE) {
		vkDestroyMicromapEXT(vk_device, micromap_info->vk_micromap, nullptr);
	}
	VersatileResource::free(resources_allocator, micromap_info);
#endif
}

void RenderingDeviceDriverVulkan::command_build_micromap(CommandBufferID p_cmd_buffer, const MicromapBuild &p_build) {
#if VULKAN_RAYTRACING_ENABLED
	const CommandBufferInfo *command_buffer = (const CommandBufferInfo *)p_cmd_buffer.id;
	MicromapInfo *micromap_info = (MicromapInfo *)p_build.micromap.id;
	ERR_FAIL_NULL(micromap_info);

	// The micromap build stage and its accesses exist only in synchronization2, and the render graph's barriers
	// are synchronization1. A full memory dependency on each side (all commands, memory writes to memory reads and
	// writes) is the synchronization1 form that covers them: the inputs the bake wrote before, the micromap the BLAS
	// builds read after. A micromap is built once per bake, so the coarse barriers cost little.
	VkMemoryBarrier memory_barrier = {};
	memory_barrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
	memory_barrier.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
	memory_barrier.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
	vkCmdPipelineBarrier(command_buffer->vk_command_buffer, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 1, &memory_barrier, 0, nullptr, 0, nullptr);

	VkMicromapBuildInfoEXT build_info = _micromap_build_info(micromap_info->usages);
	build_info.dstMicromap = micromap_info->vk_micromap;
	build_info.data.deviceAddress = buffer_get_device_address(p_build.data_buffer) + p_build.data_offset;
	build_info.triangleArray.deviceAddress = buffer_get_device_address(p_build.triangle_buffer) + p_build.triangle_offset;
	// The acceleration structure scratch alignment applies to micromap builds as well.
	build_info.scratchData.deviceAddress = _align_up_address(buffer_get_device_address(p_build.scratch_buffer), acceleration_structure_capabilities.min_acceleration_structure_scratch_offset_alignment);
	vkCmdBuildMicromapsEXT(command_buffer->vk_command_buffer, 1, &build_info);

	vkCmdPipelineBarrier(command_buffer->vk_command_buffer, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 1, &memory_barrier, 0, nullptr, 0, nullptr);
#endif
}

// ----- CLUSTER ACCELERATION STRUCTURES -----

const RDD::ClusterAccelerationStructureCapabilities &RenderingDeviceDriverVulkan::get_cluster_acceleration_structure_capabilities() {
	return cluster_capabilities;
}

#if VULKAN_RAYTRACING_ENABLED
// The Vulkan inputs of an operation. Cluster structures can't be refitted, so animated ones are rebuilt every frame
// from templates; trace speed still wins, as the build is cheap at cluster granularity (vk_animated_clusters).
struct ClusterVkInputs {
	VkClusterAccelerationStructureTriangleClusterInputNV triangles = {};
	VkClusterAccelerationStructureClustersBottomLevelInputNV bottom_level = {};
	VkClusterAccelerationStructureMoveObjectsInputNV move = {};
	VkClusterAccelerationStructureInputInfoNV info = {};
};

static void _cluster_vk_inputs(const RDD::ClusterOperationLimits &p_limits, ClusterVkInputs &r_inputs) {
	r_inputs.info.sType = VK_STRUCTURE_TYPE_CLUSTER_ACCELERATION_STRUCTURE_INPUT_INFO_NV;
	r_inputs.info.maxAccelerationStructureCount = p_limits.max_count;
	r_inputs.info.flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR;
	if (p_limits.allow_opacity_micromaps) {
		r_inputs.info.flags |= VK_BUILD_ACCELERATION_STRUCTURE_ALLOW_CLUSTER_OPACITY_MICROMAPS_BIT_NV;
	}
	r_inputs.info.opMode = p_limits.implicit_destinations ? VK_CLUSTER_ACCELERATION_STRUCTURE_OP_MODE_IMPLICIT_DESTINATIONS_NV : VK_CLUSTER_ACCELERATION_STRUCTURE_OP_MODE_EXPLICIT_DESTINATIONS_NV;
	if (p_limits.operation == RDD::CLUSTER_OPERATION_MOVE_OBJECTS) {
		r_inputs.move.sType = VK_STRUCTURE_TYPE_CLUSTER_ACCELERATION_STRUCTURE_MOVE_OBJECTS_INPUT_NV;
		r_inputs.move.type = VK_CLUSTER_ACCELERATION_STRUCTURE_TYPE_TRIANGLE_CLUSTER_NV;
		r_inputs.move.noMoveOverlap = VK_TRUE; // Scratch to pool: never overlapping.
		r_inputs.move.maxMovedBytes = p_limits.max_moved_bytes;
		r_inputs.info.flags = 0;
		r_inputs.info.opType = VK_CLUSTER_ACCELERATION_STRUCTURE_OP_TYPE_MOVE_OBJECTS_NV;
		r_inputs.info.opInput.pMoveObjects = &r_inputs.move;
		return;
	}
	if (p_limits.operation == RDD::CLUSTER_OPERATION_BUILD_BOTTOM_LEVEL) {
		r_inputs.bottom_level.sType = VK_STRUCTURE_TYPE_CLUSTER_ACCELERATION_STRUCTURE_CLUSTERS_BOTTOM_LEVEL_INPUT_NV;
		r_inputs.bottom_level.maxTotalClusterCount = p_limits.max_total_clusters;
		r_inputs.bottom_level.maxClusterCountPerAccelerationStructure = p_limits.max_clusters_per_blas;
		r_inputs.info.opType = VK_CLUSTER_ACCELERATION_STRUCTURE_OP_TYPE_BUILD_CLUSTERS_BOTTOM_LEVEL_NV;
		r_inputs.info.opInput.pClustersBottomLevel = &r_inputs.bottom_level;
		return;
	}
	r_inputs.triangles.sType = VK_STRUCTURE_TYPE_CLUSTER_ACCELERATION_STRUCTURE_TRIANGLE_CLUSTER_INPUT_NV;
	r_inputs.triangles.vertexFormat = VK_FORMAT_R32G32B32_SFLOAT;
	r_inputs.triangles.maxGeometryIndexValue = p_limits.max_geometry_index;
	r_inputs.triangles.maxClusterUniqueGeometryCount = 1;
	r_inputs.triangles.maxClusterTriangleCount = p_limits.max_cluster_triangles;
	r_inputs.triangles.maxClusterVertexCount = p_limits.max_cluster_vertices;
	r_inputs.triangles.maxTotalTriangleCount = p_limits.max_total_triangles;
	r_inputs.triangles.maxTotalVertexCount = p_limits.max_total_vertices;
	// Lossless positions: the traced triangles are exactly the mesh's.
	r_inputs.triangles.minPositionTruncateBitCount = 0;
	if (p_limits.operation == RDD::CLUSTER_OPERATION_BUILD_TEMPLATES) {
		r_inputs.info.opType = VK_CLUSTER_ACCELERATION_STRUCTURE_OP_TYPE_BUILD_TRIANGLE_CLUSTER_TEMPLATE_NV;
	} else if (p_limits.operation == RDD::CLUSTER_OPERATION_BUILD_TRIANGLES) {
		r_inputs.info.opType = VK_CLUSTER_ACCELERATION_STRUCTURE_OP_TYPE_BUILD_TRIANGLE_CLUSTER_NV;
	} else {
		r_inputs.info.opType = VK_CLUSTER_ACCELERATION_STRUCTURE_OP_TYPE_INSTANTIATE_TRIANGLE_CLUSTER_NV;
	}
	r_inputs.info.opInput.pTriangleClusters = &r_inputs.triangles;
}

static uint32_t _cluster_vk_geometry_flags(BitField<RDD::AccelerationStructureGeometryFlagBits> p_flags) {
	uint32_t flags = 0;
	if (p_flags.has_flag(RDD::ACCELERATION_STRUCTURE_GEOMETRY_OPAQUE_BIT)) {
		flags |= VK_CLUSTER_ACCELERATION_STRUCTURE_GEOMETRY_OPAQUE_BIT_NV;
	}
	if (p_flags.has_flag(RDD::ACCELERATION_STRUCTURE_GEOMETRY_NO_DUPLICATE_ANY_HIT_INVOCATION_BIT)) {
		flags |= VK_CLUSTER_ACCELERATION_STRUCTURE_GEOMETRY_NO_DUPLICATE_ANYHIT_INVOCATION_BIT_NV;
	}
	return flags;
}
#endif

// Explicit: r_size is the worst case of one structure. Implicit: the size of the block of all of them.
void RenderingDeviceDriverVulkan::cluster_get_build_sizes(const ClusterOperationLimits &p_limits, uint64_t &r_size, uint64_t &r_scratch_size) {
	r_size = 0;
	r_scratch_size = 0;
#if VULKAN_RAYTRACING_ENABLED
	ERR_FAIL_COND_MSG(!cluster_capabilities.supported, "Vulkan cluster acceleration structures are not supported by this device.");
	if (cluster_capabilities.dry_run) {
		// Close to what a real device answers, so pools and budgets fill at a realistic pace.
		uint64_t one = 64 + uint64_t(p_limits.max_cluster_triangles) * 24 + uint64_t(p_limits.max_cluster_vertices) * 12;
		if (p_limits.operation == CLUSTER_OPERATION_BUILD_BOTTOM_LEVEL) {
			one = 256 + uint64_t(p_limits.max_clusters_per_blas) * 96;
		} else if (p_limits.operation == CLUSTER_OPERATION_MOVE_OBJECTS) {
			one = 0;
		}
		one = STEPIFY(one, uint64_t(cluster_capabilities.bottom_level_alignment));
		r_size = p_limits.implicit_destinations ? one * p_limits.max_count : one;
		r_scratch_size = one + cluster_capabilities.scratch_alignment;
		return;
	}
	ClusterVkInputs inputs;
	_cluster_vk_inputs(p_limits, inputs);
	VkAccelerationStructureBuildSizesInfoKHR sizes = {};
	sizes.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR;
	vkGetClusterAccelerationStructureBuildSizesNV(vk_device, &inputs.info, &sizes);
	r_size = sizes.accelerationStructureSize;
	// The build aligns the scratch's address up, so the size carries the alignment.
	r_scratch_size = sizes.buildScratchSize + cluster_capabilities.scratch_alignment;
#endif
}

void RenderingDeviceDriverVulkan::cluster_encode_template(const ClusterTemplateRecord &p_record, uint8_t *r_dst) {
#if VULKAN_RAYTRACING_ENABLED
	VkClusterAccelerationStructureBuildTriangleClusterTemplateInfoNV info = {};
	info.clusterID = p_record.cluster_id;
	info.triangleCount = p_record.triangle_count;
	info.vertexCount = p_record.vertex_count;
	info.positionTruncateBitCount = 0;
	info.indexType = p_record.index_32_bit ? VK_CLUSTER_ACCELERATION_STRUCTURE_INDEX_FORMAT_32BIT_NV : VK_CLUSTER_ACCELERATION_STRUCTURE_INDEX_FORMAT_16BIT_NV;
	info.baseGeometryIndexAndGeometryFlags.geometryIndex = p_record.geometry_index;
	info.baseGeometryIndexAndGeometryFlags.geometryFlags = _cluster_vk_geometry_flags(p_record.geometry_flags);
	info.indexBufferStride = p_record.index_32_bit ? 4 : 2;
	info.indexBuffer = p_record.index_address;
	// No positions: instantiations give them. No bounds limit: wind moves the clusters freely.
	info.vertexBuffer = 0;
	info.instantiationBoundingBoxLimit = 0;
	if (p_record.opacity_micromap_address != 0) {
		info.opacityMicromapArray = p_record.opacity_micromap_address;
		info.opacityMicromapIndexBuffer = p_record.opacity_micromap_index_address;
		info.opacityMicromapIndexType = VK_CLUSTER_ACCELERATION_STRUCTURE_INDEX_FORMAT_32BIT_NV;
		info.opacityMicromapIndexBufferStride = sizeof(int32_t);
	}
	memcpy(r_dst, &info, sizeof(info));
#endif
}

void RenderingDeviceDriverVulkan::cluster_encode_triangles(const ClusterTriangleRecord &p_record, uint8_t *r_dst) {
#if VULKAN_RAYTRACING_ENABLED
	VkClusterAccelerationStructureBuildTriangleClusterInfoNV info = {};
	info.clusterID = p_record.cluster_id;
	info.triangleCount = p_record.triangle_count;
	info.vertexCount = p_record.vertex_count;
	info.positionTruncateBitCount = 0; // Lossless, as the templates.
	info.indexType = p_record.index_size == 1 ? VK_CLUSTER_ACCELERATION_STRUCTURE_INDEX_FORMAT_8BIT_NV : (p_record.index_size == 4 ? VK_CLUSTER_ACCELERATION_STRUCTURE_INDEX_FORMAT_32BIT_NV : VK_CLUSTER_ACCELERATION_STRUCTURE_INDEX_FORMAT_16BIT_NV);
	info.baseGeometryIndexAndGeometryFlags.geometryIndex = p_record.geometry_index;
	info.baseGeometryIndexAndGeometryFlags.geometryFlags = _cluster_vk_geometry_flags(p_record.geometry_flags);
	info.indexBufferStride = uint16_t(p_record.index_size);
	info.vertexBufferStride = uint16_t(p_record.vertex_stride);
	info.indexBuffer = p_record.index_address;
	info.vertexBuffer = p_record.vertex_address;
	// The index format and stride whether or not there is a micromap (0 disables it), so records written on the GPU
	// from one prototype need only the two addresses (cluster_get_triangle_record_layout()).
	info.opacityMicromapIndexType = VK_CLUSTER_ACCELERATION_STRUCTURE_INDEX_FORMAT_32BIT_NV;
	info.opacityMicromapIndexBufferStride = sizeof(int32_t);
	if (p_record.opacity_micromap_address != 0) {
		info.opacityMicromapArray = p_record.opacity_micromap_address;
		info.opacityMicromapIndexBuffer = p_record.opacity_micromap_index_address;
	}
	memcpy(r_dst, &info, sizeof(info));
#endif
}

RenderingDeviceDriver::ClusterTriangleRecordLayout RenderingDeviceDriverVulkan::cluster_get_triangle_record_layout() {
	ClusterTriangleRecordLayout layout;
#if VULKAN_RAYTRACING_ENABLED
	using Info = VkClusterAccelerationStructureBuildTriangleClusterInfoNV;
	// The counts are C bit fields after clusterFlags: find their word and bits from the struct itself.
	auto bit_of = [](const Info &p_info, uint32_t &r_word, uint32_t &r_shift) {
		const uint32_t *words = reinterpret_cast<const uint32_t *>(&p_info);
		for (uint32_t w = 0; w < sizeof(Info) / 4; w++) {
			if (words[w] != 0) {
				r_word = w;
				r_shift = 0;
				while (((words[w] >> r_shift) & 1u) == 0) {
					r_shift++;
				}
				return true;
			}
		}
		return false;
	};
	Info probe = {};
	probe.triangleCount = 1;
	uint32_t triangle_word = 0;
	uint32_t vertex_word = 0;
	bool ok = bit_of(probe, triangle_word, layout.triangle_count_shift);
	probe = {};
	probe.vertexCount = 1;
	ok = ok && bit_of(probe, vertex_word, layout.vertex_count_shift);
	ERR_FAIL_COND_V(!ok || triangle_word != vertex_word, ClusterTriangleRecordLayout());
	static_assert(sizeof(Info) % 4 == 0 && offsetof(Info, indexBuffer) % 4 == 0 && offsetof(Info, vertexBuffer) % 4 == 0);
	static_assert(offsetof(Info, opacityMicromapArray) % 4 == 0 && offsetof(Info, opacityMicromapIndexBuffer) % 4 == 0);
	layout.size = sizeof(Info);
	layout.cluster_id_offset = offsetof(Info, clusterID);
	layout.counts_offset = triangle_word * 4;
	layout.index_address_offset = offsetof(Info, indexBuffer);
	layout.vertex_address_offset = offsetof(Info, vertexBuffer);
	layout.opacity_micromap_address_offset = offsetof(Info, opacityMicromapArray);
	layout.opacity_micromap_index_address_offset = offsetof(Info, opacityMicromapIndexBuffer);
#endif
	return layout;
}

void RenderingDeviceDriverVulkan::cluster_encode_instantiate(const ClusterInstantiateRecord &p_record, uint8_t *r_dst) {
#if VULKAN_RAYTRACING_ENABLED
	VkClusterAccelerationStructureInstantiateClusterInfoNV info = {};
	info.clusterIdOffset = p_record.cluster_id_offset;
	info.geometryIndexOffset = p_record.geometry_index_offset;
	info.clusterTemplateAddress = p_record.template_address;
	info.vertexBuffer.startAddress = p_record.vertex_address;
	info.vertexBuffer.strideInBytes = p_record.vertex_stride;
	memcpy(r_dst, &info, sizeof(info));
#endif
}

void RenderingDeviceDriverVulkan::cluster_encode_bottom_level(const ClusterBottomLevelRecord &p_record, uint8_t *r_dst) {
#if VULKAN_RAYTRACING_ENABLED
	VkClusterAccelerationStructureBuildClustersBottomLevelInfoNV info = {};
	info.clusterReferencesCount = p_record.cluster_count;
	info.clusterReferencesStride = sizeof(uint64_t);
	info.clusterReferences = p_record.cluster_addresses;
	memcpy(r_dst, &info, sizeof(info));
#endif
}

void RenderingDeviceDriverVulkan::cluster_encode_move(uint64_t p_src_address, uint8_t *r_dst) {
#if VULKAN_RAYTRACING_ENABLED
	VkClusterAccelerationStructureMoveObjectsInfoNV info = {};
	info.srcAccelerationStructure = p_src_address;
	memcpy(r_dst, &info, sizeof(info));
#endif
}

RDD::AccelerationStructureID RenderingDeviceDriverVulkan::blas_create_from_cluster(uint64_t p_address) {
#if VULKAN_RAYTRACING_ENABLED
	ERR_FAIL_COND_V_MSG(!cluster_capabilities.supported, AccelerationStructureID(), "Vulkan cluster acceleration structures are not supported by this device.");
	ERR_FAIL_COND_V(p_address == 0, AccelerationStructureID());
	// Only its address is used: TLAS records point at the cluster BLAS. No handle, storage or build inputs.
	AccelerationStructureInfo *accel_info = VersatileResource::allocate<AccelerationStructureInfo>(resources_allocator);
	accel_info->cached_device_address = cluster_capabilities.dry_run ? 0 : p_address; // 0: an inactive instance.
	accel_info->scratch_alignment = 1;
	accel_info->scratch_size = 0;
	return AccelerationStructureID(accel_info);
#else
	return AccelerationStructureID();
#endif
}

/**************************/
/**** PARTITIONED TLAS ****/
/**************************/

const RDD::PartitionedTLASCapabilities &RenderingDeviceDriverVulkan::get_partitioned_tlas_capabilities() {
	return ptlas_capabilities;
}

RDD::AccelerationStructureID RenderingDeviceDriverVulkan::ptlas_create(uint32_t p_max_instance_count, uint32_t p_partition_count, uint32_t p_max_per_partition, BitField<AccelerationStructureFlagBits> p_flags) {
#if VULKAN_RAYTRACING_ENABLED
	ERR_FAIL_COND_V_MSG(!ptlas_capabilities.enabled, AccelerationStructureID(), "Vulkan partitioned acceleration structures are not enabled.");
	ERR_FAIL_COND_V(p_partition_count == 0 || p_partition_count > ptlas_capabilities.max_partition_count, AccelerationStructureID());
	AccelerationStructureInfo *accel_info = VersatileResource::allocate<AccelerationStructureInfo>(resources_allocator);
	accel_info->partitioned = true;
	VkPartitionedAccelerationStructureInstancesInputNV &input = accel_info->ptlas_input;
	input = {};
	input.sType = VK_STRUCTURE_TYPE_PARTITIONED_ACCELERATION_STRUCTURE_INSTANCES_INPUT_NV;
	// Update and compaction don't apply: every build already starts from the previous one.
	input.flags = VkBuildAccelerationStructureFlagsKHR(p_flags) & (VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR | VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_BUILD_BIT_KHR | VK_BUILD_ACCELERATION_STRUCTURE_LOW_MEMORY_BIT_KHR);
	input.instanceCount = MAX(p_max_instance_count, 1u);
	input.maxInstancePerPartitionCount = MAX(MIN(p_max_per_partition, input.instanceCount), 1u);
	input.partitionCount = p_partition_count;
	input.maxInstanceInGlobalPartitionCount = input.instanceCount;
	// Instances are written relative to their partition's origin and placed by its translation (ptlas_encode_translation).
	VkPartitionedAccelerationStructureFlagsNV ptlas_flags = {};
	ptlas_flags.sType = VK_STRUCTURE_TYPE_PARTITIONED_ACCELERATION_STRUCTURE_FLAGS_NV;
	ptlas_flags.enablePartitionTranslation = VK_TRUE;
	accel_info->ptlas_flags = ptlas_flags;
	input.pNext = &accel_info->ptlas_flags;

	VkAccelerationStructureBuildSizesInfoKHR size_info = {};
	size_info.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR;
	vkGetPartitionedAccelerationStructuresBuildSizesNV(vk_device, &input, &size_info);

	accel_info->scratch_alignment = acceleration_structure_capabilities.min_acceleration_structure_scratch_offset_alignment;
	// One scratch buffer serves builds from empty and builds on top of the previous one.
	accel_info->scratch_size = MAX(size_info.buildScratchSize, size_info.updateScratchSize) + accel_info->scratch_alignment;
	accel_info->full_storage_size = size_info.accelerationStructureSize;
	accel_info->storage_size = size_info.accelerationStructureSize;
	accel_info->buffer = buffer_create(size_info.accelerationStructureSize, RDD::BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT | RDD::BUFFER_USAGE_STORAGE_BIT | RDD::BUFFER_USAGE_DEVICE_ADDRESS_BIT, RDD::MEMORY_ALLOCATION_TYPE_GPU, UINT64_MAX);
	if (!accel_info->buffer) {
		VersatileResource::free(resources_allocator, accel_info);
		ERR_FAIL_V_MSG(AccelerationStructureID(), "Couldn't create the storage of a partitioned TLAS.");
	}
	accel_info->cached_device_address = buffer_get_device_address(accel_info->buffer);
	if (rt_validation_tracker) {
		rt_validation_tracker->add(accel_info->cached_device_address, true);
	}
	return AccelerationStructureID(accel_info);
#else
	return AccelerationStructureID();
#endif
}

void RenderingDeviceDriverVulkan::ptlas_encode_write(uint8_t *r_dst, const AccelerationStructureInstance &p_instance, uint32_t p_index, uint32_t p_partition) {
#if VULKAN_RAYTRACING_ENABLED
	VkPartitionedAccelerationStructureWriteInstanceDataNV record = {};
	_store_transform_transposed_3x4(p_instance.transform, record.transform);
	record.instanceID = p_instance.id;
	record.instanceMask = p_instance.mask;
	record.instanceContributionToHitGroupIndex = p_instance.hit_sbt_offset;
	// The same bits as VkGeometryInstanceFlagBitsKHR, below the explicit bounding box one.
	record.instanceFlags = VkPartitionedAccelerationStructureInstanceFlagsNV(uint32_t(p_instance.flags) & 0xF);
	record.instanceIndex = p_index;
	record.partitionIndex = p_partition == PTLAS_GLOBAL_PARTITION ? VK_PARTITIONED_ACCELERATION_STRUCTURE_PARTITION_INDEX_GLOBAL_NV : p_partition;
	// No BLAS disables the instance.
	record.accelerationStructure = p_instance.blas ? ((const AccelerationStructureInfo *)p_instance.blas.id)->cached_device_address : 0;
	memcpy(r_dst, &record, sizeof(record));
#endif
}

void RenderingDeviceDriverVulkan::ptlas_encode_update(uint8_t *r_dst, const AccelerationStructureInstance &p_instance, uint32_t p_index) {
#if VULKAN_RAYTRACING_ENABLED
	VkPartitionedAccelerationStructureUpdateInstanceDataNV record = {};
	record.instanceIndex = p_index;
	record.instanceContributionToHitGroupIndex = p_instance.hit_sbt_offset;
	record.accelerationStructure = p_instance.blas ? ((const AccelerationStructureInfo *)p_instance.blas.id)->cached_device_address : 0;
	memcpy(r_dst, &record, sizeof(record));
#endif
}

void RenderingDeviceDriverVulkan::ptlas_encode_translation(uint8_t *r_dst, uint32_t p_partition, const Vector3 &p_translation) {
#if VULKAN_RAYTRACING_ENABLED
	VkPartitionedAccelerationStructureWritePartitionTranslationDataNV record = {};
	record.partitionIndex = p_partition == PTLAS_GLOBAL_PARTITION ? VK_PARTITIONED_ACCELERATION_STRUCTURE_PARTITION_INDEX_GLOBAL_NV : p_partition;
	record.partitionTranslation[0] = float(p_translation.x);
	record.partitionTranslation[1] = float(p_translation.y);
	record.partitionTranslation[2] = float(p_translation.z);
	memcpy(r_dst, &record, sizeof(record));
#endif
}

void RenderingDeviceDriverVulkan::ptlas_encode_header(uint8_t *r_dst, BufferID p_buffer, uint64_t p_writes_offset, uint32_t p_write_count, uint64_t p_updates_offset, uint32_t p_update_count, uint64_t p_translations_offset, uint32_t p_translation_count) {
#if VULKAN_RAYTRACING_ENABLED
	const VkDeviceAddress base = buffer_get_device_address(p_buffer);
	VkBuildPartitionedAccelerationStructureIndirectCommandNV commands[3] = {};
	uint32_t count = 0;
	if (p_write_count > 0) {
		commands[count].opType = VK_PARTITIONED_ACCELERATION_STRUCTURE_OP_TYPE_WRITE_INSTANCE_NV;
		commands[count].argCount = p_write_count;
		commands[count].argData.startAddress = base + p_writes_offset;
		commands[count].argData.strideInBytes = sizeof(VkPartitionedAccelerationStructureWriteInstanceDataNV);
		count++;
	}
	if (p_update_count > 0) {
		commands[count].opType = VK_PARTITIONED_ACCELERATION_STRUCTURE_OP_TYPE_UPDATE_INSTANCE_NV;
		commands[count].argCount = p_update_count;
		commands[count].argData.startAddress = base + p_updates_offset;
		commands[count].argData.strideInBytes = sizeof(VkPartitionedAccelerationStructureUpdateInstanceDataNV);
		count++;
	}
	if (p_translation_count > 0) {
		commands[count].opType = VK_PARTITIONED_ACCELERATION_STRUCTURE_OP_TYPE_WRITE_PARTITION_TRANSLATION_NV;
		commands[count].argCount = p_translation_count;
		commands[count].argData.startAddress = base + p_translations_offset;
		commands[count].argData.strideInBytes = sizeof(VkPartitionedAccelerationStructureWritePartitionTranslationDataNV);
		count++;
	}
	memset(r_dst, 0, ptlas_capabilities.header_size);
	memcpy(r_dst, commands, sizeof(commands));
	memcpy(r_dst + sizeof(commands), &count, sizeof(count));
#endif
}

RDD::PTLASRecordDifference RenderingDeviceDriverVulkan::ptlas_compare_writes(const uint8_t *p_a, const uint8_t *p_b) {
#if VULKAN_RAYTRACING_ENABLED
	if (memcmp(p_a, p_b, sizeof(VkPartitionedAccelerationStructureWriteInstanceDataNV)) == 0) {
		return PTLAS_RECORD_SAME;
	}
	VkPartitionedAccelerationStructureWriteInstanceDataNV a;
	VkPartitionedAccelerationStructureWriteInstanceDataNV b;
	memcpy(&a, p_a, sizeof(a));
	memcpy(&b, p_b, sizeof(b));
	// An update record can't revive a disabled instance or disable one.
	if (a.accelerationStructure == 0 || b.accelerationStructure == 0) {
		return PTLAS_RECORD_DIFFERENT;
	}
	a.instanceContributionToHitGroupIndex = b.instanceContributionToHitGroupIndex;
	a.accelerationStructure = b.accelerationStructure;
	return memcmp(&a, &b, sizeof(a)) == 0 ? PTLAS_RECORD_BLAS_ONLY : PTLAS_RECORD_DIFFERENT;
#else
	return PTLAS_RECORD_DIFFERENT;
#endif
}

void RenderingDeviceDriverVulkan::command_build_clusters(CommandBufferID p_cmd_buffer, const ClusterBuild &p_build) {
#if VULKAN_RAYTRACING_ENABLED
	ERR_FAIL_COND(!cluster_capabilities.supported || cluster_capabilities.dry_run);
	if (p_build.count == 0) {
		return;
	}
	const CommandBufferInfo *command_buffer = (const CommandBufferInfo *)p_cmd_buffer.id;

	// Synchronization1 has no stage for cluster builds' indirect reads; a full memory dependency on each side covers
	// the vertex buffers written before (captures, merges) and the TLAS build and traces after, as for micromaps.
	VkMemoryBarrier memory_barrier = {};
	memory_barrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
	memory_barrier.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
	memory_barrier.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
	vkCmdPipelineBarrier(command_buffer->vk_command_buffer, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 1, &memory_barrier, 0, nullptr, 0, nullptr);

	ClusterVkInputs inputs;
	_cluster_vk_inputs(p_build.limits, inputs);
	uint32_t record_size = cluster_capabilities.instantiate_record_size;
	if (p_build.limits.operation == CLUSTER_OPERATION_BUILD_TEMPLATES) {
		record_size = cluster_capabilities.template_record_size;
	} else if (p_build.limits.operation == CLUSTER_OPERATION_BUILD_TRIANGLES) {
		record_size = cluster_capabilities.triangle_record_size;
	} else if (p_build.limits.operation == CLUSTER_OPERATION_BUILD_BOTTOM_LEVEL) {
		record_size = cluster_capabilities.bottom_level_record_size;
	} else if (p_build.limits.operation == CLUSTER_OPERATION_MOVE_OBJECTS) {
		record_size = cluster_capabilities.move_record_size;
	}

	VkClusterAccelerationStructureCommandsInfoNV command_info = {};
	command_info.sType = VK_STRUCTURE_TYPE_CLUSTER_ACCELERATION_STRUCTURE_COMMANDS_INFO_NV;
	command_info.input = inputs.info;
	command_info.scratchData = _align_up_address(p_build.scratch, cluster_capabilities.scratch_alignment);
	if (p_build.limits.implicit_destinations) {
		ERR_FAIL_COND(p_build.implicit_data == 0);
		command_info.dstImplicitData = p_build.implicit_data;
	}
	command_info.dstAddressesArray.deviceAddress = p_build.dst_addresses;
	command_info.dstAddressesArray.stride = sizeof(uint64_t);
	command_info.dstAddressesArray.size = uint64_t(p_build.count) * sizeof(uint64_t);
	command_info.srcInfosArray.deviceAddress = p_build.src_records;
	command_info.srcInfosArray.stride = record_size;
	command_info.srcInfosArray.size = uint64_t(p_build.count) * record_size;
	if (p_build.dst_sizes != 0) {
		command_info.dstSizesArray.deviceAddress = p_build.dst_sizes;
		command_info.dstSizesArray.stride = sizeof(uint32_t);
		command_info.dstSizesArray.size = uint64_t(p_build.count) * sizeof(uint32_t);
	}
	// srcInfosCount is an address the count is read from (clamped to maxAccelerationStructureCount); 0 takes
	// maxAccelerationStructureCount.
	command_info.srcInfosCount = p_build.src_count;
	command_info.input.maxAccelerationStructureCount = p_build.count;
	vkCmdBuildClusterAccelerationStructureIndirectNV(command_buffer->vk_command_buffer, &command_info);

	vkCmdPipelineBarrier(command_buffer->vk_command_buffer, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 1, &memory_barrier, 0, nullptr, 0, nullptr);
#endif
}

void RenderingDeviceDriverVulkan::command_build_tlas(CommandBufferID p_cmd_buffer, AccelerationStructureID p_acceleration_structure, BufferID p_scratch_buffer, uint64_t p_scratch_offset, BufferID p_instance_buffer, uint32_t p_instance_offset, uint32_t p_instance_count) {
#if VULKAN_RAYTRACING_ENABLED
	if (_skip_gpu(2)) {
		return;
	}
	const CommandBufferInfo *command_buffer = (const CommandBufferInfo *)p_cmd_buffer.id;
	AccelerationStructureInfo *accel_info = (AccelerationStructureInfo *)p_acceleration_structure.id;

	if (accel_info->partitioned) {
		// The instance buffer holds the header of ptlas_encode_header(); the count says whether to start from nothing.
		const VkDeviceAddress header = buffer_get_device_address(p_instance_buffer) + p_instance_offset;
		VkBuildPartitionedAccelerationStructureInfoNV ptlas_build = {};
		ptlas_build.sType = VK_STRUCTURE_TYPE_BUILD_PARTITIONED_ACCELERATION_STRUCTURE_INFO_NV;
		ptlas_build.input = accel_info->ptlas_input;
		ptlas_build.srcAccelerationStructureData = p_instance_count == PTLAS_BUILD_FROM_EMPTY ? 0 : accel_info->cached_device_address;
		ptlas_build.dstAccelerationStructureData = accel_info->cached_device_address;
		ptlas_build.scratchData = _align_up_address(buffer_get_device_address(p_scratch_buffer) + p_scratch_offset, accel_info->scratch_alignment);
		ptlas_build.srcInfos = header;
		ptlas_build.srcInfosCount = header + 3 * sizeof(VkBuildPartitionedAccelerationStructureIndirectCommandNV);
		vkCmdBuildPartitionedAccelerationStructuresNV(command_buffer->vk_command_buffer, &ptlas_build);
		return;
	}

	accel_info->geometries[0].geometry.instances.data.deviceAddress = buffer_get_device_address(p_instance_buffer) + p_instance_offset;
	accel_info->range_infos[0].primitiveCount = p_instance_count;

	VkAccelerationStructureBuildGeometryInfoKHR *build_info = &accel_info->build_info;
	VkDeviceAddress scratch_address = buffer_get_device_address(p_scratch_buffer) + p_scratch_offset;
	build_info->scratchData.deviceAddress = _align_up_address(scratch_address, accel_info->scratch_alignment);

	const VkAccelerationStructureBuildRangeInfoKHR *range_infos = accel_info->range_infos.ptr();

	device_functions.CmdBuildAccelerationStructuresKHR(command_buffer->vk_command_buffer, 1, build_info, &range_infos);
#endif
}

void RenderingDeviceDriverVulkan::command_bind_raytracing_pipeline(CommandBufferID p_cmd_buffer, RaytracingPipelineID p_pipeline) {
#if defined(DEBUG_ENABLED) || defined(DEV_ENABLED)
	_breadcrumb_pipeline_bind(p_cmd_buffer, (uint64_t)p_pipeline.id);
#endif
	const CommandBufferInfo *command_buffer = (const CommandBufferInfo *)p_cmd_buffer.id;
	vkCmdBindPipeline(command_buffer->vk_command_buffer, VK_PIPELINE_BIND_POINT_RAY_TRACING_KHR, (VkPipeline)p_pipeline.id);
}

void RenderingDeviceDriverVulkan::command_bind_raytracing_uniform_set(CommandBufferID p_cmd_buffer, UniformSetID p_uniform_set, ShaderID p_shader, uint32_t p_set_index) {
	const CommandBufferInfo *command_buffer = (const CommandBufferInfo *)p_cmd_buffer.id;
	const ShaderInfo *shader_info = (const ShaderInfo *)p_shader.id;
	const UniformSetInfo *usi = (const UniformSetInfo *)p_uniform_set.id;
	vkCmdBindDescriptorSets(command_buffer->vk_command_buffer, VK_PIPELINE_BIND_POINT_RAY_TRACING_KHR, shader_info->vk_pipeline_layout, p_set_index, 1, &usi->vk_descriptor_set, 0, nullptr);
}

void RenderingDeviceDriverVulkan::command_trace_rays(CommandBufferID p_cmd_buffer, const ShaderBindingTable &p_raygen_sbt, const ShaderBindingTable &p_miss_sbt, const ShaderBindingTable &p_hit_sbt, const ShaderBindingTable &p_callable_sbt, uint32_t p_width, uint32_t p_height, uint32_t p_depth) {
#if VULKAN_RAYTRACING_ENABLED
	if (_skip_gpu(2)) {
		return;
	}
	const CommandBufferInfo *command_buffer = (const CommandBufferInfo *)p_cmd_buffer.id;
	VkStridedDeviceAddressRegionKHR raygen_sbt = _sbt_to_vk_strided_device_address_region(p_raygen_sbt);
	VkStridedDeviceAddressRegionKHR miss_sbt = _sbt_to_vk_strided_device_address_region(p_miss_sbt);
	VkStridedDeviceAddressRegionKHR hit_sbt = _sbt_to_vk_strided_device_address_region(p_hit_sbt);
	VkStridedDeviceAddressRegionKHR callable_sbt = _sbt_to_vk_strided_device_address_region(p_callable_sbt);
	device_functions.CmdTraceRaysKHR(command_buffer->vk_command_buffer, &raygen_sbt, &miss_sbt, &hit_sbt, &callable_sbt, p_width, p_height, p_depth);
#endif
}

// --- PIPELINE ---

// Upper bound for PathPayload (36 bytes: packed_rt[3] + 6 more uint/float fields) / HitAttribs
// (<=20 bytes); required by VkRayTracingPipelineInterfaceCreateInfoKHR whenever pipeline
// libraries are used. Keep in sync with raytracing_inc.glsl / raytracing_common_inc.glsl.
#if VULKAN_RAYTRACING_ENABLED
static const uint32_t RT_LIBRARY_MAX_PAYLOAD_SIZE = 36;
static const uint32_t RT_LIBRARY_SURFACE_PAYLOAD_SIZE = 12 * 4; // RT_SURFACE_WORDS more with rendering/pathtracing/shared_hit_lighting.
static const uint32_t RT_LIBRARY_MAX_HIT_ATTRIBUTE_SIZE = 24;
#endif

// The library of one hit group, or with p_callable_shader_index set (and an empty p_hit_group), of one callable.
RDD::RaytracingPipelineID RenderingDeviceDriverVulkan::_rt_get_or_build_hit_group_library(VectorView<PipelineShader> p_shaders, const HitGroup &p_hit_group, uint32_t p_callable_shader_index, uint32_t p_max_trace_recursion_depth, ShaderID p_layout_defining_shader) {
	auto _sub = [&](uint32_t p_index) -> RTHitGroupLibraryKey::Sub {
		RTHitGroupLibraryKey::Sub sub;
		if (p_index == UINT32_MAX) {
			return sub;
		}
		const PipelineShader &shader = p_shaders[p_index];
		sub.shader_id = shader.shader.id;
		sub.specialization_constants.resize(shader.specialization_constants.size());
		for (uint32_t i = 0; i < shader.specialization_constants.size(); i++) {
			sub.specialization_constants.write[i] = shader.specialization_constants[i];
		}
		return sub;
	};

	RTHitGroupLibraryKey key;
	key.closest_hit = _sub(p_hit_group.closest_hit_shader_index);
	key.any_hit = _sub(p_hit_group.any_hit_shader_index);
	key.intersection = _sub(p_hit_group.intersection_shader_index);
	key.callable = _sub(p_callable_shader_index);
	key.max_trace_recursion_depth = p_max_trace_recursion_depth;
	key.layout_hash = ((const ShaderInfo *)p_layout_defining_shader.id)->layout_hash;

	{
		MutexLock lock(rt_hit_group_library_cache_mutex);
		RaytracingPipelineID *cached = rt_hit_group_library_cache.getptr(key);
		if (cached) {
			_rt_library_ref_locked(*cached); // The caller's, until its link holds the library (or fails).
			return *cached;
		}
	}

	// Minimal shader list for just this hit group (at most 3 entries) — a library build must not
	// pull in every other material's shader stages from the caller's full flat p_shaders array.
	LocalVector<PipelineShader> lib_shaders;
	HitGroup lib_hit_group;
	auto _remap = [&](uint32_t p_index) -> uint32_t {
		if (p_index == UINT32_MAX) {
			return UINT32_MAX;
		}
		lib_shaders.push_back(p_shaders[p_index]);
		return lib_shaders.size() - 1;
	};
	lib_hit_group.closest_hit_shader_index = _remap(p_hit_group.closest_hit_shader_index);
	lib_hit_group.any_hit_shader_index = _remap(p_hit_group.any_hit_shader_index);
	lib_hit_group.intersection_shader_index = _remap(p_hit_group.intersection_shader_index);
	const uint32_t lib_callable = _remap(p_callable_shader_index);

	// Unlocked: the (possibly slow) driver call shouldn't stall other threads' cache lookups. If
	// another thread built the same key concurrently, this build loses the race below and is destroyed.
	const uint64_t lib_start_usec = rt_library_log_enabled ? OS::get_singleton()->get_ticks_usec() : 0;
	RaytracingPipelineID lib = lib_callable != UINT32_MAX
			? _rt_pipeline_library_create(lib_shaders, VectorView<HitGroup>(), VectorView<uint32_t>(lib_callable), p_max_trace_recursion_depth, p_layout_defining_shader)
			: _rt_pipeline_library_create(lib_shaders, VectorView<HitGroup>(lib_hit_group), VectorView<uint32_t>(), p_max_trace_recursion_depth, p_layout_defining_shader);
	if (rt_library_log_enabled) {
		// BERLENGA_RT_LIBRARY_LOG: one line per library the driver built, with the SPIR-V of its stages, so two
		// launches' lines tell a changed shader (new spirv) from a pipeline cache that missed (same spirv, slow again).
		String spirv;
		for (const PipelineShader &shader : lib_shaders) {
			spirv += vformat("%s%016x", spirv.is_empty() ? "" : ",", ((const ShaderInfo *)shader.shader.id)->spirv_hash);
		}
		print_line(vformat("RT_LIBRARY %.1f ms spirv=%s%s", (OS::get_singleton()->get_ticks_usec() - lib_start_usec) / 1000.0, spirv, _pipeline_stats_shaders_label(lib_shaders)));
	}
	if (lib) {
		MutexLock lock(rt_hit_group_library_cache_mutex);
		RaytracingPipelineID *existing = rt_hit_group_library_cache.getptr(key);
		if (existing) {
			_rt_library_destroy(lib); // Never linked.
			_rt_library_ref_locked(*existing);
			return *existing;
		}
		rt_hit_group_library_cache[key] = lib;
		_rt_library_ref_locked(lib); // The cache's.
		_rt_library_ref_locked(lib); // The caller's.
	}
	return lib;
}

bool RenderingDeviceDriverVulkan::_rt_parallel_library_builds() const {
	// Off on a CPU device (lavapipe) unless asked: it keeps each library's code in system memory, gigabytes at a time.
	static const bool enabled = bool(ProjectSettings::get_singleton()->get_setting("rendering/pathtracing/precompile/parallel_hit_groups", true)) &&
			(physical_device_properties.deviceType != VK_PHYSICAL_DEVICE_TYPE_CPU || bool(ProjectSettings::get_singleton()->get_setting("rendering/pathtracing/precompile/on_cpu_device", false)));
	return enabled;
}

template <typename F>
void RenderingDeviceDriverVulkan::_rt_parallel_for(uint32_t p_count, F &p_fn) {
	// The caller works through the indices too, beside threads of its own up to half the hardware threads, at most 8
	// (Unreal's precompile pool takes three quarters while loading; these builds also run during play); plain
	// threads, since the caller is often a worker pool task already.
	const uint32_t threads = MIN((uint32_t)CLAMP(OS::get_singleton()->get_processor_count() / 2, 1, 8), p_count);
	const uint32_t helpers = threads > 1 ? threads - 1 : 0;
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
	Thread *helper_threads = memnew_arr(Thread, helpers);
	// Low priority: the game's own threads come first, so a build in the background cannot slow a frame.
	Thread::Settings low_priority;
	low_priority.priority = Thread::PRIORITY_LOW;
	for (uint32_t t = 0; t < helpers; t++) {
		helper_threads[t].start(&Shared::run, &shared, low_priority);
	}
	Shared::run(&shared);
	for (uint32_t t = 0; t < helpers; t++) {
		helper_threads[t].wait_to_finish();
	}
	memdelete_arr(helper_threads);
}

#if VULKAN_RAYTRACING_ENABLED
// BERLENGA_EMPTY_TRACE=1: every ray tracing pipeline has its own groups, but of shaders that do nothing. The processor's
// share of a path traced frame is all there (gathering, structure builds, bindings) and the picture is not. On a software
// renderer that is the way to time a scene whose shaders take minutes to compile and more memory than there is.
static VkPipeline _rt_create_empty_pipeline(VkDevice p_device, PFN_vkCreateRayTracingPipelinesKHR p_create, VkPipelineLayout p_layout, uint32_t p_raygens, uint32_t p_misses, uint32_t p_hit_groups, uint32_t p_callables, uint32_t p_max_recursion) {
	constexpr uint32_t STAGES = 3;
	const uint32_t models[STAGES] = { 5313, 5317, 5318 }; // RayGenerationKHR, MissKHR, CallableKHR.
	const VkShaderStageFlagBits stage_bits[STAGES] = { VK_SHADER_STAGE_RAYGEN_BIT_KHR, VK_SHADER_STAGE_MISS_BIT_KHR, VK_SHADER_STAGE_CALLABLE_BIT_KHR };
	VkPipelineShaderStageCreateInfo stages[STAGES] = {};
	for (uint32_t i = 0; i < STAGES; i++) {
		// void main() {}
		const uint32_t code[] = {
			0x07230203, 0x00010400, 0, 5, 0,
			(2 << 16) | 17, 4479, // OpCapability RayTracingKHR
			(6 << 16) | 10, 0x5f565053, 0x5f52484b, 0x5f796172, 0x63617274, 0x00676e69, // OpExtension "SPV_KHR_ray_tracing"
			(3 << 16) | 14, 0, 1, // OpMemoryModel Logical GLSL450
			(5 << 16) | 15, models[i], 1, 0x6e69616d, 0, // OpEntryPoint %1 "main"
			(2 << 16) | 19, 2, // %2 = OpTypeVoid
			(3 << 16) | 33, 3, 2, // %3 = OpTypeFunction %2
			(5 << 16) | 54, 2, 1, 0, 3, // %1 = OpFunction %2 None %3
			(2 << 16) | 248, 4, // %4 = OpLabel
			(1 << 16) | 253, // OpReturn
			(1 << 16) | 56, // OpFunctionEnd
		};
		VkShaderModuleCreateInfo module_info = {};
		module_info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
		module_info.codeSize = sizeof(code);
		module_info.pCode = code;
		stages[i].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
		stages[i].stage = stage_bits[i];
		stages[i].pName = "main";
		vkCreateShaderModule(p_device, &module_info, nullptr, &stages[i].module);
	}
	LocalVector<VkRayTracingShaderGroupCreateInfoKHR> groups;
	const uint32_t counts[4] = { p_raygens, p_misses, p_hit_groups, p_callables };
	const uint32_t general[4] = { 0, 1, VK_SHADER_UNUSED_KHR, 2 };
	for (uint32_t kind = 0; kind < 4; kind++) {
		for (uint32_t i = 0; i < counts[kind]; i++) {
			VkRayTracingShaderGroupCreateInfoKHR group = {};
			group.sType = VK_STRUCTURE_TYPE_RAY_TRACING_SHADER_GROUP_CREATE_INFO_KHR;
			group.type = kind == 2 ? VK_RAY_TRACING_SHADER_GROUP_TYPE_TRIANGLES_HIT_GROUP_KHR : VK_RAY_TRACING_SHADER_GROUP_TYPE_GENERAL_KHR;
			group.generalShader = general[kind];
			group.closestHitShader = VK_SHADER_UNUSED_KHR;
			group.anyHitShader = VK_SHADER_UNUSED_KHR;
			group.intersectionShader = VK_SHADER_UNUSED_KHR;
			groups.push_back(group);
		}
	}
	VkRayTracingPipelineCreateInfoKHR info = {};
	info.sType = VK_STRUCTURE_TYPE_RAY_TRACING_PIPELINE_CREATE_INFO_KHR;
	info.layout = p_layout;
	info.stageCount = STAGES;
	info.pStages = stages;
	info.groupCount = groups.size();
	info.pGroups = groups.ptr();
	info.maxPipelineRayRecursionDepth = p_max_recursion;
	VkPipeline pipeline = VK_NULL_HANDLE;
	const VkResult err = p_create(p_device, VK_NULL_HANDLE, VK_NULL_HANDLE, 1, &info, nullptr, &pipeline);
	for (VkPipelineShaderStageCreateInfo &stage : stages) {
		vkDestroyShaderModule(p_device, stage.module, nullptr);
	}
	ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, VK_NULL_HANDLE, vformat("Couldn't create an empty ray tracing pipeline (VkResult error %d).", err));
	return pipeline;
}
#endif

RDD::PipelineSpecializationConstant RenderingDeviceDriverVulkan::_rt_read_constant(const PipelineShader &p_shader, const PipelineSpecializationConstant &p_constant) {
	PipelineSpecializationConstant constant = p_constant;
	const ShaderInfo *shader_info = (const ShaderInfo *)p_shader.shader.id;
	if (shader_info->stage_constant_bits.size() != shader_info->vk_stages_create_info.size()) {
		return constant; // A stage that couldn't be read.
	}
	for (uint32_t i = 0; i < shader_info->vk_stages_create_info.size(); i++) {
		if (shader_info->vk_stages_create_info[i].stage & RD_STAGE_TO_VK_SHADER_STAGE_BITS[p_shader.shader_stage]) {
			constant.int_value &= shader_info->stage_constant_bits[i].get_bits(constant.constant_id);
			break;
		}
	}
	return constant;
}

RDD::RaytracingPipelineID RenderingDeviceDriverVulkan::raytracing_pipeline_create(VectorView<PipelineShader> p_shaders, VectorView<uint32_t> p_raygen_shader_indices, VectorView<uint32_t> p_miss_shader_indices, VectorView<HitGroup> p_hit_groups, VectorView<uint32_t> p_callable_shader_indices, uint32_t p_max_trace_recursion_depth, ShaderID p_layout_defining_shader) {
#if VULKAN_RAYTRACING_ENABLED
	static const bool empty_trace = OS::get_singleton()->get_environment("BERLENGA_EMPTY_TRACE") == "1";
	if (empty_trace) {
		return RaytracingPipelineID(_rt_create_empty_pipeline(vk_device, device_functions.CreateRaytracingPipelinesKHR, ((const ShaderInfo *)p_layout_defining_shader.id)->vk_pipeline_layout, p_raygen_shader_indices.size(), p_miss_shader_indices.size(), p_hit_groups.size(), p_callable_shader_indices.size(), p_max_trace_recursion_depth));
	}
	// Each stage with only the bits it reads of its specialization constants. The path tracer packs its settings and the
	// scene's features into one constant for every hit group; with all of its bits, wet leaves coming close compiled two
	// dozen materials again although only one shader asks for them.
	LocalVector<LocalVector<PipelineSpecializationConstant>> read_constants;
	read_constants.resize(p_shaders.size());
	LocalVector<PipelineShader> read_shaders;
	LocalVector<uint32_t> read_index; // Per shader of the caller, its place in read_shaders. Equal stages share one.
	for (uint32_t i = 0; i < p_shaders.size(); i++) {
		for (uint32_t k = 0; k < p_shaders[i].specialization_constants.size(); k++) {
			read_constants[i].push_back(_rt_read_constant(p_shaders[i], p_shaders[i].specialization_constants[k]));
		}
		PipelineShader shader = p_shaders[i];
		shader.specialization_constants = read_constants[i];
		uint32_t place = 0;
		for (; place < read_shaders.size(); place++) {
			const PipelineShader &other = read_shaders[place];
			bool equal = other.shader.id == shader.shader.id && other.shader_stage == shader.shader_stage && other.specialization_constants.size() == shader.specialization_constants.size();
			for (uint32_t k = 0; equal && k < shader.specialization_constants.size(); k++) {
				equal = other.specialization_constants[k] == shader.specialization_constants[k];
			}
			if (equal) {
				break;
			}
		}
		if (place == read_shaders.size()) {
			read_shaders.push_back(shader);
		}
		read_index.push_back(place);
	}
	LocalVector<uint32_t> read_raygen_indices;
	LocalVector<uint32_t> read_miss_indices;
	LocalVector<uint32_t> read_callable_indices;
	LocalVector<HitGroup> read_hit_groups;
	for (uint32_t i = 0; i < p_raygen_shader_indices.size(); i++) {
		read_raygen_indices.push_back(read_index[p_raygen_shader_indices[i]]);
	}
	for (uint32_t i = 0; i < p_miss_shader_indices.size(); i++) {
		read_miss_indices.push_back(read_index[p_miss_shader_indices[i]]);
	}
	for (uint32_t i = 0; i < p_callable_shader_indices.size(); i++) {
		read_callable_indices.push_back(read_index[p_callable_shader_indices[i]]);
	}
	for (uint32_t i = 0; i < p_hit_groups.size(); i++) {
		HitGroup hit_group = p_hit_groups[i];
		for (uint32_t *index : { &hit_group.closest_hit_shader_index, &hit_group.any_hit_shader_index, &hit_group.intersection_shader_index }) {
			if (*index != UINT32_MAX) {
				*index = read_index[*index];
			}
		}
		read_hit_groups.push_back(hit_group);
	}
	p_shaders = read_shaders;
	p_raygen_shader_indices = read_raygen_indices;
	p_miss_shader_indices = read_miss_indices;
	p_callable_shader_indices = read_callable_indices;
	p_hit_groups = read_hit_groups;

	// Own groups (raygen + miss only): deduped subset of p_shaders, remapped to fresh indices.
	// Hit groups never end up here directly — each is content-cached as its own library below,
	// so an unchanged hit group across calls is a cache hit, not a recompile.
	LocalVector<PipelineShader> own_shaders;
	LocalVector<uint32_t> own_raygen_indices;
	LocalVector<uint32_t> own_miss_indices;
	HashMap<uint32_t, uint32_t> remap;

	auto _remap = [&](uint32_t p_original_index) -> uint32_t {
		uint32_t *existing = remap.getptr(p_original_index);
		if (existing) {
			return *existing;
		}
		uint32_t new_index = own_shaders.size();
		own_shaders.push_back(p_shaders[p_original_index]);
		remap[p_original_index] = new_index;
		return new_index;
	};

	for (uint32_t i = 0; i < p_raygen_shader_indices.size(); i++) {
		own_raygen_indices.push_back(_remap(p_raygen_shader_indices[i]));
	}
	for (uint32_t i = 0; i < p_miss_shader_indices.size(); i++) {
		own_miss_indices.push_back(_remap(p_miss_shader_indices[i]));
	}

	// PT_PIPELINE lines give one "pipeline" time for libraries and link together; this splits them.
	const uint64_t libraries_start_usec = OS::get_singleton()->get_ticks_usec();
	const uint64_t libraries_built_before = rt_library_build_count.get();

	// A hit group with no shaders has no stage for a library of its own (a library needs at least one stage,
	// VUID-VkRayTracingPipelineCreateInfoKHR-pLibraryInfo-07999): it is one of the link's own groups instead, and
	// the group handles are remapped to the caller's order (rt_group_remaps).
	auto _is_empty = [](const HitGroup &p_hg) {
		return p_hg.closest_hit_shader_index == UINT32_MAX && p_hg.any_hit_shader_index == UINT32_MAX && p_hg.intersection_shader_index == UINT32_MAX;
	};
	uint32_t empty_count = 0;
	for (uint32_t i = 0; i < p_hit_groups.size(); i++) {
		empty_count += _is_empty(p_hit_groups[i]) ? 1 : 0;
	}

	// Hit group libraries, then callable libraries: the link appends library groups in this order, after its own.
	// Entries of empty hit groups stay null and are left out of the link.
	LocalVector<RaytracingPipelineID> libraries;
	libraries.resize(p_hit_groups.size() + p_callable_shader_indices.size());
	// Each library taken from the cache carries one reference for this build: the linked pipeline keeps them, or they
	// are let go when the build fails.
	struct AcquiredLibraries {
		RenderingDeviceDriverVulkan *driver = nullptr;
		LocalVector<RaytracingPipelineID> list;
		~AcquiredLibraries() {
			if (list.is_empty()) {
				return;
			}
			MutexLock lock(driver->rt_hit_group_library_cache_mutex);
			for (const RaytracingPipelineID &library : list) {
				driver->_rt_library_unref_locked(library);
			}
		}
	} acquired;
	acquired.driver = this;
	auto _keep_with = [&](RaytracingPipelineID p_linked) {
		if (!p_linked) {
			return; // The references go with `acquired`.
		}
		MutexLock lock(rt_hit_group_library_cache_mutex);
		rt_linked_libraries[p_linked.id] = acquired.list;
		acquired.list.clear();
	};
	if (_rt_parallel_library_builds()) {
		// Each distinct hit group's library compiles on its own thread, then one link (DXR collections /
		// VK_KHR_pipeline_library; docs/ideas/pipeline-precompilation.md). Hit groups naming the same shaders build
		// once: the empty and pending groups repeat many times.
		LocalVector<uint32_t> unique_of;
		unique_of.resize(p_hit_groups.size());
		LocalVector<uint32_t> uniques;
		HashMap<uint64_t, LocalVector<uint32_t>> by_hash;
		for (uint32_t i = 0; i < p_hit_groups.size(); i++) {
			const HitGroup &hg = p_hit_groups[i];
			if (_is_empty(hg)) {
				unique_of[i] = UINT32_MAX;
				continue;
			}
			const uint64_t h = hash_murmur3_one_32(hg.intersection_shader_index, hash_murmur3_one_32(hg.any_hit_shader_index, hash_murmur3_one_32(hg.closest_hit_shader_index)));
			LocalVector<uint32_t> &same_hash = by_hash[h];
			uint32_t found = UINT32_MAX;
			for (uint32_t u : same_hash) {
				const HitGroup &other = p_hit_groups[uniques[u]];
				if (other.closest_hit_shader_index == hg.closest_hit_shader_index && other.any_hit_shader_index == hg.any_hit_shader_index && other.intersection_shader_index == hg.intersection_shader_index) {
					found = u;
					break;
				}
			}
			if (found == UINT32_MAX) {
				found = uniques.size();
				uniques.push_back(i);
				same_hash.push_back(found);
			}
			unique_of[i] = found;
		}
		LocalVector<RaytracingPipelineID> unique_libraries;
		unique_libraries.resize(uniques.size());
		auto build = [&](uint32_t u) {
			unique_libraries[u] = _rt_get_or_build_hit_group_library(p_shaders, p_hit_groups[uniques[u]], UINT32_MAX, p_max_trace_recursion_depth, p_layout_defining_shader);
		};
		_rt_parallel_for(uniques.size(), build);
		for (const RaytracingPipelineID &library : unique_libraries) {
			if (library) {
				acquired.list.push_back(library);
			}
		}
		for (uint32_t i = 0; i < p_hit_groups.size(); i++) {
			if (unique_of[i] == UINT32_MAX) {
				continue; // Empty: one of the link's own groups.
			}
			libraries[i] = unique_libraries[unique_of[i]];
			if (!libraries[i]) {
				return RaytracingPipelineID();
			}
		}
	} else {
		for (uint32_t i = 0; i < p_hit_groups.size(); i++) {
			if (_is_empty(p_hit_groups[i])) {
				continue; // One of the link's own groups.
			}
			libraries[i] = _rt_get_or_build_hit_group_library(p_shaders, p_hit_groups[i], UINT32_MAX, p_max_trace_recursion_depth, p_layout_defining_shader);
			if (!libraries[i]) {
				return RaytracingPipelineID();
			}
			acquired.list.push_back(libraries[i]);
		}
	}
	// Callable libraries (already unique), on threads like the hit groups when those are.
	auto build_callable = [&](uint32_t i) {
		libraries[p_hit_groups.size() + i] = _rt_get_or_build_hit_group_library(p_shaders, HitGroup(), p_callable_shader_indices[i], p_max_trace_recursion_depth, p_layout_defining_shader);
	};
	if (_rt_parallel_library_builds()) {
		_rt_parallel_for(p_callable_shader_indices.size(), build_callable);
	} else {
		for (uint32_t i = 0; i < p_callable_shader_indices.size(); i++) {
			build_callable(i);
		}
	}
	for (uint32_t i = 0; i < p_callable_shader_indices.size(); i++) {
		if (libraries[p_hit_groups.size() + i]) {
			acquired.list.push_back(libraries[p_hit_groups.size() + i]);
		}
	}
	for (uint32_t i = 0; i < p_callable_shader_indices.size(); i++) {
		if (!libraries[p_hit_groups.size() + i]) {
			return RaytracingPipelineID();
		}
	}

	// The empty hit groups (the link's own) and the libraries that remain, in the caller's order.
	LocalVector<HitGroup> own_empty_hit_groups;
	own_empty_hit_groups.resize(empty_count);
	if (empty_count > 0) {
		LocalVector<RaytracingPipelineID> linked_libraries;
		for (const RaytracingPipelineID &library : libraries) {
			if (library) {
				linked_libraries.push_back(library);
			}
		}
		libraries = linked_libraries;
	}
	// Caller's group index -> Vulkan group index of the link, given where the link puts raygen and miss groups
	// (p_general_first: the link's own empty groups, then the general library's raygen and miss groups).
	const uint32_t raygen_count = p_raygen_shader_indices.size();
	const uint32_t miss_count = p_miss_shader_indices.size();
	auto _register_remap = [&](RaytracingPipelineID p_linked, bool p_general_first) {
		if (!p_linked || empty_count == 0) {
			return;
		}
		LocalVector<uint32_t> group_map;
		group_map.resize(raygen_count + miss_count + p_hit_groups.size() + p_callable_shader_indices.size());
		const uint32_t general_at = p_general_first ? empty_count : 0;
		const uint32_t empty_at = p_general_first ? 0 : raygen_count + miss_count;
		uint32_t next_empty = empty_at;
		uint32_t next_library = empty_count + raygen_count + miss_count;
		for (uint32_t i = 0; i < raygen_count + miss_count; i++) {
			group_map[i] = general_at + i;
		}
		for (uint32_t i = 0; i < p_hit_groups.size(); i++) {
			group_map[raygen_count + miss_count + i] = _is_empty(p_hit_groups[i]) ? next_empty++ : next_library++;
		}
		for (uint32_t i = 0; i < p_callable_shader_indices.size(); i++) {
			group_map[raygen_count + miss_count + p_hit_groups.size() + i] = next_library++;
		}
		MutexLock lock(rt_group_remap_mutex);
		rt_group_remaps[p_linked.id] = group_map;
	};

	if (_rt_general_library_enabled()) {
		// Raygen and miss from a library of their own, cached like the hit groups, so the link compiles nothing:
		// its groups keep their order (the first library's groups come first, as the link's own groups did).
		bool in_order = true;
		for (uint32_t i = 0; i < own_raygen_indices.size(); i++) {
			in_order = in_order && own_raygen_indices[i] == i;
		}
		for (uint32_t i = 0; i < own_miss_indices.size(); i++) {
			in_order = in_order && own_miss_indices[i] == own_raygen_indices.size() + i;
		}
		if (in_order && own_shaders.size() == own_raygen_indices.size() + own_miss_indices.size()) {
			const RaytracingPipelineID general = _rt_get_or_build_general_library(own_shaders, own_raygen_indices.size(), p_max_trace_recursion_depth, p_layout_defining_shader);
			if (!general) {
				return RaytracingPipelineID();
			}
			acquired.list.push_back(general);
			libraries.insert(0, general);
			const uint64_t link_start_usec = OS::get_singleton()->get_ticks_usec();
			const RaytracingPipelineID linked = _rt_pipeline_link(VectorView<PipelineShader>(), VectorView<uint32_t>(), VectorView<uint32_t>(), VectorView<HitGroup>(own_empty_hit_groups), libraries, p_max_trace_recursion_depth, p_layout_defining_shader);
			_rt_link_timing_print(libraries.size(), rt_library_build_count.get() - libraries_built_before, link_start_usec - libraries_start_usec, OS::get_singleton()->get_ticks_usec() - link_start_usec, false);
			_register_remap(linked, true);
			_keep_with(linked);
			return linked;
		}
	}
	const uint64_t link_start_usec = OS::get_singleton()->get_ticks_usec();
	const RaytracingPipelineID linked = _rt_pipeline_link(own_shaders, own_raygen_indices, own_miss_indices, VectorView<HitGroup>(own_empty_hit_groups), libraries, p_max_trace_recursion_depth, p_layout_defining_shader);
	_rt_link_timing_print(libraries.size(), rt_library_build_count.get() - libraries_built_before, link_start_usec - libraries_start_usec, OS::get_singleton()->get_ticks_usec() - link_start_usec, own_shaders.size() > 0);
	_register_remap(linked, false);
	_keep_with(linked);
	return linked;
#else
	return RaytracingPipelineID();
#endif
}

void RenderingDeviceDriverVulkan::_rt_link_timing_print(uint32_t p_libraries, uint64_t p_built, uint64_t p_libraries_usec, uint64_t p_link_usec, bool p_own_stages) {
	static const bool cache_links = bool(ProjectSettings::get_singleton()->get_setting("rendering/pathtracing/precompile/cache_links", true));
	// Built libraries count every thread's builds meanwhile, so it is exact only while one pipeline builds at a time.
	print_line(vformat("RT_LINK libraries %d built %d in %.1f ms, link %.1f ms (%s, cache %s)", p_libraries, p_built, p_libraries_usec / 1000.0, p_link_usec / 1000.0, p_own_stages ? "own raygen/miss stages" : "libraries only", (p_own_stages || cache_links) && _rt_pipeline_cache_enabled() && pipeline_cache_store.is_open() ? "on" : "off"));
}

bool RenderingDeviceDriverVulkan::_rt_general_library_enabled() const {
	// Not on a CPU device unless asked: lavapipe (Mesa 25) traces a wrong image when the ray generation shader comes
	// from a library (the same pipeline linked from own stages is right).
	static const bool enabled = bool(ProjectSettings::get_singleton()->get_setting("rendering/pathtracing/precompile/general_shader_library", true)) &&
			(physical_device_properties.deviceType != VK_PHYSICAL_DEVICE_TYPE_CPU || bool(ProjectSettings::get_singleton()->get_setting("rendering/pathtracing/precompile/on_cpu_device", false)));
	return enabled;
}

RDD::RaytracingPipelineID RenderingDeviceDriverVulkan::_rt_get_or_build_general_library(VectorView<PipelineShader> p_shaders, uint32_t p_raygen_count, uint32_t p_max_trace_recursion_depth, ShaderID p_layout_defining_shader) {
	RTGeneralLibraryKey key;
	key.raygen_count = p_raygen_count;
	key.max_trace_recursion_depth = p_max_trace_recursion_depth;
	LocalVector<uint32_t> general_indices;
	for (uint32_t i = 0; i < p_shaders.size(); i++) {
		RTHitGroupLibraryKey::Sub sub;
		sub.shader_id = p_shaders[i].shader.id;
		sub.specialization_constants.resize(p_shaders[i].specialization_constants.size());
		for (uint32_t k = 0; k < p_shaders[i].specialization_constants.size(); k++) {
			sub.specialization_constants.write[k] = p_shaders[i].specialization_constants[k];
		}
		key.shaders.push_back(sub);
		general_indices.push_back(i);
	}
	{
		MutexLock lock(rt_hit_group_library_cache_mutex);
		RaytracingPipelineID *cached = rt_general_library_cache.getptr(key);
		if (cached) {
			_rt_library_ref_locked(*cached);
			return *cached;
		}
	}
	// Unlocked, as for the hit groups: a concurrent build of the same key only wastes its library.
	RaytracingPipelineID lib = _rt_pipeline_library_create(p_shaders, VectorView<HitGroup>(), VectorView<uint32_t>(), p_max_trace_recursion_depth, p_layout_defining_shader, general_indices);
	if (lib) {
		MutexLock lock(rt_hit_group_library_cache_mutex);
		RaytracingPipelineID *existing = rt_general_library_cache.getptr(key);
		if (existing) {
			_rt_library_destroy(lib);
			_rt_library_ref_locked(*existing);
			return *existing;
		}
		rt_general_library_cache[key] = lib;
		_rt_library_ref_locked(lib); // The cache's.
		_rt_library_ref_locked(lib); // The caller's.
	}
	return lib;
}

RDD::RaytracingPipelineID RenderingDeviceDriverVulkan::_rt_pipeline_library_create(VectorView<PipelineShader> p_shaders, VectorView<HitGroup> p_hit_groups, VectorView<uint32_t> p_callable_shader_indices, uint32_t p_max_trace_recursion_depth, ShaderID p_layout_defining_shader, VectorView<uint32_t> p_general_shader_indices) {
#if VULKAN_RAYTRACING_ENABLED
	VkPipelineShaderStageCreateInfo *stages = ALLOCA_ARRAY(VkPipelineShaderStageCreateInfo, p_shaders.size());

	for (uint32_t i = 0; i < p_shaders.size(); i++) {
		const PipelineShader &shader = p_shaders[i];
		const ShaderInfo *shader_info = (const ShaderInfo *)shader.shader.id;
		bool found_shader_stage = false;

		for (uint32_t j = 0; j < shader_info->vk_stages_create_info.size(); j++) {
			const VkPipelineShaderStageCreateInfo &create_info = shader_info->vk_stages_create_info[j];
			if (create_info.stage & RD_STAGE_TO_VK_SHADER_STAGE_BITS[shader.shader_stage]) {
				ERR_FAIL_COND_V_MSG(create_info.module == VK_NULL_HANDLE, RaytracingPipelineID(), vformat("Ray tracing stage %s of shader \"%s\" has no shader module.", String(SHADER_STAGE_NAMES[shader.shader_stage]), shader_info->name));
				stages[i] = create_info;

				if (shader.specialization_constants.size()) {
					VkSpecializationMapEntry *specialization_map_entries = ALLOCA_ARRAY(VkSpecializationMapEntry, shader.specialization_constants.size());
					for (uint32_t k = 0; k < shader.specialization_constants.size(); k++) {
						specialization_map_entries[k] = {};
						specialization_map_entries[k].constantID = shader.specialization_constants[k].constant_id;
						specialization_map_entries[k].offset = (const char *)&shader.specialization_constants[k].int_value - (const char *)shader.specialization_constants.ptr();
						specialization_map_entries[k].size = sizeof(uint32_t);
					}

					VkSpecializationInfo *specialization_info = ALLOCA_SINGLE(VkSpecializationInfo);
					specialization_info->dataSize = shader.specialization_constants.size() * sizeof(PipelineSpecializationConstant);
					specialization_info->pData = shader.specialization_constants.ptr();
					specialization_info->mapEntryCount = shader.specialization_constants.size();
					specialization_info->pMapEntries = specialization_map_entries;

					stages[i].pSpecializationInfo = specialization_info;
				}

				found_shader_stage = true;
				break;
			}
		}

		ERR_FAIL_COND_V_MSG(!found_shader_stage, RaytracingPipelineID(), vformat("Shader \"%s\" doesn't have a stage compatible with the specified raytracing PipelineShaderStage.", shader_info->name));
	}

	// General groups (raygen, miss) first, then the hit groups, then the callables (a library holds one kind).
	const uint32_t general_count = p_general_shader_indices.size();
	const uint32_t callable_from = general_count + p_hit_groups.size();
	const uint32_t group_count = callable_from + p_callable_shader_indices.size();
	VkRayTracingShaderGroupCreateInfoKHR *shader_groups = ALLOCA_ARRAY(VkRayTracingShaderGroupCreateInfoKHR, group_count);
	for (uint32_t i = 0; i < general_count + p_callable_shader_indices.size(); i++) {
		VkRayTracingShaderGroupCreateInfoKHR &vk_shader_group = shader_groups[i < general_count ? i : callable_from + (i - general_count)];
		vk_shader_group = {};
		vk_shader_group.sType = VK_STRUCTURE_TYPE_RAY_TRACING_SHADER_GROUP_CREATE_INFO_KHR;
		vk_shader_group.type = VK_RAY_TRACING_SHADER_GROUP_TYPE_GENERAL_KHR;
		vk_shader_group.generalShader = i < general_count ? p_general_shader_indices[i] : p_callable_shader_indices[i - general_count];
		vk_shader_group.closestHitShader = VK_SHADER_UNUSED_KHR;
		vk_shader_group.anyHitShader = VK_SHADER_UNUSED_KHR;
		vk_shader_group.intersectionShader = VK_SHADER_UNUSED_KHR;
	}
	for (uint32_t i = 0; i < p_hit_groups.size(); i++) {
		const HitGroup &hit_group = p_hit_groups[i];

		VkRayTracingShaderGroupCreateInfoKHR &vk_shader_group = shader_groups[general_count + i];
		vk_shader_group = {};
		vk_shader_group.sType = VK_STRUCTURE_TYPE_RAY_TRACING_SHADER_GROUP_CREATE_INFO_KHR;
		vk_shader_group.type = hit_group.intersection_shader_index != UINT32_MAX ? VK_RAY_TRACING_SHADER_GROUP_TYPE_PROCEDURAL_HIT_GROUP_KHR : VK_RAY_TRACING_SHADER_GROUP_TYPE_TRIANGLES_HIT_GROUP_KHR;
		vk_shader_group.generalShader = VK_SHADER_UNUSED_KHR;
		vk_shader_group.closestHitShader = hit_group.closest_hit_shader_index;
		vk_shader_group.anyHitShader = hit_group.any_hit_shader_index;
		vk_shader_group.intersectionShader = hit_group.intersection_shader_index;
	}

	const ShaderInfo *layout_defining_shader_info = (const ShaderInfo *)p_layout_defining_shader.id;

	VkRayTracingPipelineInterfaceCreateInfoKHR library_interface = {};
	library_interface.sType = VK_STRUCTURE_TYPE_RAY_TRACING_PIPELINE_INTERFACE_CREATE_INFO_KHR;
	library_interface.maxPipelineRayPayloadSize = RT_LIBRARY_MAX_PAYLOAD_SIZE + (GLOBAL_GET("rendering/pathtracing/shared_hit_lighting") ? RT_LIBRARY_SURFACE_PAYLOAD_SIZE : 0);
	library_interface.maxPipelineRayHitAttributeSize = RT_LIBRARY_MAX_HIT_ATTRIBUTE_SIZE;

	VkRayTracingPipelineCreateInfoKHR pipeline_create_info = {};
	pipeline_create_info.sType = VK_STRUCTURE_TYPE_RAY_TRACING_PIPELINE_CREATE_INFO_KHR;
	pipeline_create_info.flags = VK_PIPELINE_CREATE_LIBRARY_BIT_KHR;
	// Tracing a BLAS that carries an opacity micromap needs the pipeline, and each of its libraries, to declare it.
	if (opacity_micromap_capabilities.supported) {
		pipeline_create_info.flags |= VK_PIPELINE_CREATE_RAY_TRACING_OPACITY_MICROMAP_BIT_EXT;
	}
	pipeline_create_info.layout = layout_defining_shader_info->vk_pipeline_layout;
	pipeline_create_info.stageCount = p_shaders.size();
	pipeline_create_info.pStages = stages;
	pipeline_create_info.groupCount = group_count;
	pipeline_create_info.pGroups = shader_groups;
	pipeline_create_info.maxPipelineRayRecursionDepth = p_max_trace_recursion_depth;
	pipeline_create_info.pLibraryInterface = &library_interface;
	VkPipelineCreateFlags2CreateInfoKHR flags2_info = {};
	_rt_pipeline_allow_swept_spheres(pipeline_create_info, flags2_info);
	VkRayTracingPipelineClusterAccelerationStructureCreateInfoNV clusters_info = {};
	_rt_pipeline_allow_clusters(pipeline_create_info, clusters_info);

	if (pipeline_stats_enabled && device_functions.GetPipelineExecutablePropertiesKHR) {
		pipeline_create_info.flags |= VK_PIPELINE_CREATE_CAPTURE_STATISTICS_BIT_KHR;
	}

	VkPipeline vk_pipeline = VK_NULL_HANDLE;
	rt_library_build_count.increment();
	const uint64_t cache_key = _rt_pipeline_cache_key(p_shaders);
	const PipelineCachePart cache_part(pipeline_cache_store, cache_key, _rt_pipeline_cache_enabled());
	VkResult err = device_functions.CreateRaytracingPipelinesKHR(vk_device, VK_NULL_HANDLE, cache_part, 1, &pipeline_create_info, nullptr, &vk_pipeline);
	ERR_FAIL_COND_V_MSG(err, RaytracingPipelineID(), vformat("Couldn't create Vulkan raytracing pipeline library (VkResult error %d).", err));
	{
		MutexLock lock(rt_library_cache_keys_mutex);
		rt_library_cache_keys[(uint64_t)vk_pipeline] = cache_key;
	}
	if (pipeline_stats_enabled) {
		// Groups: general (raygen, miss) first, then hit groups (in the order the hit group slots were added), then callables.
		_pipeline_stats_dump(vk_pipeline, vformat("rt_library general=%d hit_groups=%d callables=%d", p_general_shader_indices.size(), p_hit_groups.size(), p_callable_shader_indices.size()) + _pipeline_stats_shaders_label(p_shaders), shader_groups, group_count);
	}

	return RaytracingPipelineID(vk_pipeline);
#else
	return RaytracingPipelineID();
#endif
}

RDD::RaytracingPipelineID RenderingDeviceDriverVulkan::_rt_pipeline_link(VectorView<PipelineShader> p_shaders, VectorView<uint32_t> p_raygen_shader_indices, VectorView<uint32_t> p_miss_shader_indices, VectorView<HitGroup> p_own_hit_groups, VectorView<RaytracingPipelineID> p_libraries, uint32_t p_max_trace_recursion_depth, ShaderID p_layout_defining_shader) {
#if VULKAN_RAYTRACING_ENABLED
	VkPipelineShaderStageCreateInfo *stages = ALLOCA_ARRAY(VkPipelineShaderStageCreateInfo, p_shaders.size());

	for (uint32_t i = 0; i < p_shaders.size(); i++) {
		const PipelineShader &shader = p_shaders[i];
		const ShaderInfo *shader_info = (const ShaderInfo *)shader.shader.id;
		bool found_shader_stage = false;

		for (uint32_t j = 0; j < shader_info->vk_stages_create_info.size(); j++) {
			const VkPipelineShaderStageCreateInfo &create_info = shader_info->vk_stages_create_info[j];
			if (create_info.stage & RD_STAGE_TO_VK_SHADER_STAGE_BITS[shader.shader_stage]) {
				ERR_FAIL_COND_V_MSG(create_info.module == VK_NULL_HANDLE, RaytracingPipelineID(), vformat("Ray tracing stage %s of shader \"%s\" has no shader module.", String(SHADER_STAGE_NAMES[shader.shader_stage]), shader_info->name));
				stages[i] = create_info;

				if (shader.specialization_constants.size()) {
					VkSpecializationMapEntry *specialization_map_entries = ALLOCA_ARRAY(VkSpecializationMapEntry, shader.specialization_constants.size());
					for (uint32_t k = 0; k < shader.specialization_constants.size(); k++) {
						specialization_map_entries[k] = {};
						specialization_map_entries[k].constantID = shader.specialization_constants[k].constant_id;
						specialization_map_entries[k].offset = (const char *)&shader.specialization_constants[k].int_value - (const char *)shader.specialization_constants.ptr();
						specialization_map_entries[k].size = sizeof(uint32_t);
					}

					VkSpecializationInfo *specialization_info = ALLOCA_SINGLE(VkSpecializationInfo);
					specialization_info->dataSize = shader.specialization_constants.size() * sizeof(PipelineSpecializationConstant);
					specialization_info->pData = shader.specialization_constants.ptr();
					specialization_info->mapEntryCount = shader.specialization_constants.size();
					specialization_info->pMapEntries = specialization_map_entries;

					stages[i].pSpecializationInfo = specialization_info;
				}

				found_shader_stage = true;
				break;
			}
		}

		ERR_FAIL_COND_V_MSG(!found_shader_stage, RaytracingPipelineID(), vformat("Shader \"%s\" doesn't have a stage compatible with the specified raytracing PipelineShaderStage.", shader_info->name));
	}

	// Own groups only (raygen + miss + default hit group); library groups are appended by the link.
	uint32_t own_group_count = p_raygen_shader_indices.size() + p_miss_shader_indices.size() + p_own_hit_groups.size();
	VkRayTracingShaderGroupCreateInfoKHR *shader_groups = ALLOCA_ARRAY(VkRayTracingShaderGroupCreateInfoKHR, own_group_count);

	for (uint32_t i = 0; i < p_raygen_shader_indices.size(); i++) {
		VkRayTracingShaderGroupCreateInfoKHR &vk_shader_group = shader_groups[i];
		vk_shader_group = {};
		vk_shader_group.sType = VK_STRUCTURE_TYPE_RAY_TRACING_SHADER_GROUP_CREATE_INFO_KHR;
		vk_shader_group.type = VK_RAY_TRACING_SHADER_GROUP_TYPE_GENERAL_KHR;
		vk_shader_group.generalShader = p_raygen_shader_indices[i];
		vk_shader_group.closestHitShader = VK_SHADER_UNUSED_KHR;
		vk_shader_group.anyHitShader = VK_SHADER_UNUSED_KHR;
		vk_shader_group.intersectionShader = VK_SHADER_UNUSED_KHR;
	}

	for (uint32_t i = 0; i < p_miss_shader_indices.size(); i++) {
		VkRayTracingShaderGroupCreateInfoKHR &vk_shader_group = shader_groups[p_raygen_shader_indices.size() + i];
		vk_shader_group = {};
		vk_shader_group.sType = VK_STRUCTURE_TYPE_RAY_TRACING_SHADER_GROUP_CREATE_INFO_KHR;
		vk_shader_group.type = VK_RAY_TRACING_SHADER_GROUP_TYPE_GENERAL_KHR;
		vk_shader_group.generalShader = p_miss_shader_indices[i];
		vk_shader_group.closestHitShader = VK_SHADER_UNUSED_KHR;
		vk_shader_group.anyHitShader = VK_SHADER_UNUSED_KHR;
		vk_shader_group.intersectionShader = VK_SHADER_UNUSED_KHR;
	}

	for (uint32_t i = 0; i < p_own_hit_groups.size(); i++) {
		const HitGroup &hit_group = p_own_hit_groups[i];

		VkRayTracingShaderGroupCreateInfoKHR &vk_shader_group = shader_groups[p_raygen_shader_indices.size() + p_miss_shader_indices.size() + i];
		vk_shader_group = {};
		vk_shader_group.sType = VK_STRUCTURE_TYPE_RAY_TRACING_SHADER_GROUP_CREATE_INFO_KHR;
		vk_shader_group.type = hit_group.intersection_shader_index != UINT32_MAX ? VK_RAY_TRACING_SHADER_GROUP_TYPE_PROCEDURAL_HIT_GROUP_KHR : VK_RAY_TRACING_SHADER_GROUP_TYPE_TRIANGLES_HIT_GROUP_KHR;
		vk_shader_group.generalShader = VK_SHADER_UNUSED_KHR;
		vk_shader_group.closestHitShader = hit_group.closest_hit_shader_index;
		vk_shader_group.anyHitShader = hit_group.any_hit_shader_index;
		vk_shader_group.intersectionShader = hit_group.intersection_shader_index;
	}

	VkPipeline *library_handles = ALLOCA_ARRAY(VkPipeline, p_libraries.size());
	for (uint32_t i = 0; i < p_libraries.size(); i++) {
		library_handles[i] = (VkPipeline)p_libraries[i].id;
	}

	VkPipelineLibraryCreateInfoKHR library_info = {};
	library_info.sType = VK_STRUCTURE_TYPE_PIPELINE_LIBRARY_CREATE_INFO_KHR;
	library_info.libraryCount = p_libraries.size();
	library_info.pLibraries = library_handles;

	const ShaderInfo *layout_defining_shader_info = (const ShaderInfo *)p_layout_defining_shader.id;

	VkRayTracingPipelineInterfaceCreateInfoKHR library_interface = {};
	library_interface.sType = VK_STRUCTURE_TYPE_RAY_TRACING_PIPELINE_INTERFACE_CREATE_INFO_KHR;
	library_interface.maxPipelineRayPayloadSize = RT_LIBRARY_MAX_PAYLOAD_SIZE + (GLOBAL_GET("rendering/pathtracing/shared_hit_lighting") ? RT_LIBRARY_SURFACE_PAYLOAD_SIZE : 0);
	library_interface.maxPipelineRayHitAttributeSize = RT_LIBRARY_MAX_HIT_ATTRIBUTE_SIZE;

	VkRayTracingPipelineCreateInfoKHR pipeline_create_info = {};
	pipeline_create_info.sType = VK_STRUCTURE_TYPE_RAY_TRACING_PIPELINE_CREATE_INFO_KHR;
	pipeline_create_info.layout = layout_defining_shader_info->vk_pipeline_layout;
	pipeline_create_info.stageCount = p_shaders.size();
	pipeline_create_info.pStages = p_shaders.size() ? stages : nullptr;
	pipeline_create_info.groupCount = own_group_count;
	pipeline_create_info.pGroups = own_group_count ? shader_groups : nullptr;
	pipeline_create_info.maxPipelineRayRecursionDepth = p_max_trace_recursion_depth;
	pipeline_create_info.pLibraryInfo = &library_info;
	pipeline_create_info.pLibraryInterface = &library_interface;
	if (opacity_micromap_capabilities.supported) {
		pipeline_create_info.flags |= VK_PIPELINE_CREATE_RAY_TRACING_OPACITY_MICROMAP_BIT_EXT;
	}
	VkPipelineCreateFlags2CreateInfoKHR flags2_info = {};
	_rt_pipeline_allow_swept_spheres(pipeline_create_info, flags2_info);
	VkRayTracingPipelineClusterAccelerationStructureCreateInfoNV clusters_info = {};
	_rt_pipeline_allow_clusters(pipeline_create_info, clusters_info);

	// A link of libraries alone used to skip the cache (its key held the library handles, so each relink only added
	// a copy). On the 4090 that link is 5-25 s per variant and was redone on every launch (14 Dec run, two identical
	// launches); drivers key a linked pipeline on its libraries' content (Mesa RADV radv_rt_pipeline_hash hashes each
	// library's sha1), so cached links can hit next launch. rendering/pathtracing/precompile/cache_links turns it off.
	static const bool cache_links = bool(ProjectSettings::get_singleton()->get_setting("rendering/pathtracing/precompile/cache_links", true));
	uint64_t cache_key = _rt_pipeline_cache_key(p_shaders);
	{
		MutexLock lock(rt_library_cache_keys_mutex);
		for (uint32_t i = 0; i < p_libraries.size(); i++) {
			const uint64_t *library_key = rt_library_cache_keys.getptr(p_libraries[i].id);
			const uint64_t part = library_key ? *library_key : 0;
			cache_key = _pipeline_cache_key_add(cache_key, &part, sizeof(part));
		}
	}
	const PipelineCachePart cache_part(pipeline_cache_store, cache_key, (p_shaders.size() || cache_links) && _rt_pipeline_cache_enabled());

	if (pipeline_stats_enabled && device_functions.GetPipelineExecutablePropertiesKHR) {
		pipeline_create_info.flags |= VK_PIPELINE_CREATE_CAPTURE_STATISTICS_BIT_KHR;
	}

	VkPipeline vk_pipeline = VK_NULL_HANDLE;
	VkResult err = device_functions.CreateRaytracingPipelinesKHR(vk_device, VK_NULL_HANDLE, cache_part, 1, &pipeline_create_info, nullptr, &vk_pipeline);
	ERR_FAIL_COND_V_MSG(err, RaytracingPipelineID(), vformat("Couldn't link Vulkan raytracing pipeline (VkResult error %d).", err));
	if (pipeline_stats_enabled) {
		// Own groups only (raygen, miss, then own hit groups); each library's groups were printed when it was made.
		_pipeline_stats_dump(vk_pipeline, vformat("rt_linked raygen=%d miss=%d own_hit_groups=%d libraries=%d", p_raygen_shader_indices.size(), p_miss_shader_indices.size(), p_own_hit_groups.size(), p_libraries.size()) + _pipeline_stats_shaders_label(p_shaders), shader_groups, own_group_count);
	}

	return RaytracingPipelineID(vk_pipeline);
#else
	return RaytracingPipelineID();
#endif
}

void RenderingDeviceDriverVulkan::raytracing_pipeline_free(RaytracingPipelineID p_pipeline) {
#if defined(DEBUG_ENABLED) || defined(DEV_ENABLED)
	{
		MutexLock lock(breadcrumb_pipeline_names_mutex);
		breadcrumb_pipeline_names.erase((uint64_t)p_pipeline.id);
	}
#endif
#if VULKAN_RAYTRACING_ENABLED
	{
		MutexLock lock(rt_group_remap_mutex);
		rt_group_remaps.erase(p_pipeline.id);
	}
	vkDestroyPipeline(vk_device, (VkPipeline)p_pipeline.id, nullptr);
	{
		// RenderingDevice frees a pipeline once the frames that used it are done, so its libraries can go now.
		MutexLock lock(rt_hit_group_library_cache_mutex);
		HashMap<uint64_t, LocalVector<RaytracingPipelineID>>::Iterator it = rt_linked_libraries.find(p_pipeline.id);
		if (it != rt_linked_libraries.end()) {
			for (const RaytracingPipelineID &library : it->value) {
				_rt_library_unref_locked(library);
			}
			rt_linked_libraries.remove(it);
		}
	}
#endif
}

void RenderingDeviceDriverVulkan::_rt_library_ref_locked(RaytracingPipelineID p_library) {
#if VULKAN_RAYTRACING_ENABLED
	uint32_t *refs = rt_library_refs.getptr(p_library.id);
	if (refs) {
		(*refs)++;
	} else {
		rt_library_refs.insert(p_library.id, 1);
	}
#endif
}

void RenderingDeviceDriverVulkan::_rt_library_unref_locked(RaytracingPipelineID p_library) {
#if VULKAN_RAYTRACING_ENABLED
	HashMap<uint64_t, uint32_t>::Iterator it = rt_library_refs.find(p_library.id);
	ERR_FAIL_COND_MSG(it == rt_library_refs.end(), "Ray tracing pipeline library released more often than it was held.");
	if (--it->value > 0) {
		return;
	}
	rt_library_refs.remove(it);
	_rt_library_destroy(p_library);
#endif
}

bool RenderingDeviceDriverVulkan::raytracing_pipeline_get_shader_group_handles(RaytracingPipelineID p_pipeline, uint32_t p_group_index_offset, VectorView<uint32_t> p_group_indices, uint8_t *r_data, uint32_t p_data_stride_bytes) {
#if VULKAN_RAYTRACING_ENABLED
	ERR_FAIL_COND_V_MSG(
			p_data_stride_bytes < raytracing_capabilities.shader_group_handle_size,
			false,
			vformat("Data stride (%d) must be greater than or equal to the size of the shader group handles (%d).", p_data_stride_bytes, raytracing_capabilities.shader_group_handle_size));

	// The caller's group order, as the link placed the groups (rt_group_remaps; absent: the same order).
	LocalVector<uint32_t> group_map;
	{
		MutexLock lock(rt_group_remap_mutex);
		const LocalVector<uint32_t> *found = rt_group_remaps.getptr(p_pipeline.id);
		if (found) {
			group_map = *found;
		}
	}
	for (uint32_t i = 0; i < p_group_indices.size(); i++) {
		uint32_t group = p_group_index_offset + p_group_indices[i];
		if (!group_map.is_empty()) {
			ERR_FAIL_UNSIGNED_INDEX_V(group, group_map.size(), false);
			group = group_map[group];
		}
		VkResult err = device_functions.GetRayTracingShaderGroupHandlesKHR(vk_device, (VkPipeline)p_pipeline.id, group, 1, raytracing_capabilities.shader_group_handle_size, r_data);
		ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, false, vformat("Couldn't get Vulkan raytracing shader group handles (VkResult error %d).", err));
		r_data += p_data_stride_bytes;
	}
	return true;
#else
	return false;
#endif
}

/*****************/
/**** COMPUTE ****/
/*****************/

// ----- COMMANDS -----

void RenderingDeviceDriverVulkan::command_bind_compute_pipeline(CommandBufferID p_cmd_buffer, PipelineID p_pipeline) {
#if defined(DEBUG_ENABLED) || defined(DEV_ENABLED)
	_breadcrumb_pipeline_bind(p_cmd_buffer, (uint64_t)p_pipeline.id);
#endif
	const CommandBufferInfo *command_buffer = (const CommandBufferInfo *)p_cmd_buffer.id;
	vkCmdBindPipeline(command_buffer->vk_command_buffer, VK_PIPELINE_BIND_POINT_COMPUTE, (VkPipeline)p_pipeline.id);
}

void RenderingDeviceDriverVulkan::command_bind_compute_uniform_sets(CommandBufferID p_cmd_buffer, VectorView<UniformSetID> p_uniform_sets, ShaderID p_shader, uint32_t p_first_set_index, uint32_t p_set_count, uint32_t p_dynamic_offsets) {
	if (p_set_count == 0) {
		return;
	}

	thread_local LocalVector<VkDescriptorSet> sets;
	sets.clear();
	sets.resize(p_set_count);

	uint32_t dynamic_offsets[MAX_DYNAMIC_BUFFERS];
	uint32_t shift = 0u;
	uint32_t curr_dynamic_offset = 0u;

	for (uint32_t i = 0; i < p_set_count; i++) {
		const UniformSetInfo *usi = (const UniformSetInfo *)p_uniform_sets[i].id;

		sets[i] = usi->vk_descriptor_set;

		// At this point this assert should already have been validated.
		DEV_ASSERT(curr_dynamic_offset + usi->dynamic_buffers.size() <= MAX_DYNAMIC_BUFFERS);

		const uint32_t dynamic_offset_count = usi->dynamic_buffers.size();
		for (uint32_t j = 0u; j < dynamic_offset_count; ++j) {
			const uint32_t frame_idx = (p_dynamic_offsets >> shift) & 0xFu;
			shift += 4u;
			dynamic_offsets[curr_dynamic_offset++] = uint32_t(frame_idx * usi->dynamic_buffers[j]->size);
		}
	}

	const CommandBufferInfo *command_buffer = (const CommandBufferInfo *)p_cmd_buffer.id;
	const ShaderInfo *shader_info = (const ShaderInfo *)p_shader.id;
	vkCmdBindDescriptorSets(command_buffer->vk_command_buffer, VK_PIPELINE_BIND_POINT_COMPUTE, shader_info->vk_pipeline_layout, p_first_set_index, p_set_count, &sets[0], curr_dynamic_offset, dynamic_offsets);
}

void RenderingDeviceDriverVulkan::command_compute_dispatch(CommandBufferID p_cmd_buffer, uint32_t p_x_groups, uint32_t p_y_groups, uint32_t p_z_groups) {
	if (_skip_gpu(2)) {
		return;
	}
	const CommandBufferInfo *command_buffer = (const CommandBufferInfo *)p_cmd_buffer.id;
	vkCmdDispatch(command_buffer->vk_command_buffer, p_x_groups, p_y_groups, p_z_groups);
}

void RenderingDeviceDriverVulkan::command_compute_dispatch_indirect(CommandBufferID p_cmd_buffer, BufferID p_indirect_buffer, uint64_t p_offset) {
	if (_skip_gpu(2)) {
		return;
	}
	const CommandBufferInfo *command_buffer = (const CommandBufferInfo *)p_cmd_buffer.id;
	const BufferInfo *buf_info = (const BufferInfo *)p_indirect_buffer.id;
	vkCmdDispatchIndirect(command_buffer->vk_command_buffer, buf_info->vk_buffer, buf_info->offset + p_offset);
}

// ----- PIPELINE -----

// BERLENGA_PIPELINE_STATS: which shaders and specialization constants a ray tracing pipeline holds, so a line can be
// matched to a material and to the scene's real RT flags (constant 0) and hit group kind (constant 1).
String RenderingDeviceDriverVulkan::_pipeline_stats_shaders_label(VectorView<PipelineShader> p_shaders) {
	String names;
	for (uint32_t i = 0; i < p_shaders.size(); i++) {
		const String name = String(((const ShaderInfo *)p_shaders[i].shader.id)->name).replace(" ", "_");
		if (!names.split(",").has(name)) {
			names += (names.is_empty() ? "" : ",") + name;
		}
	}
	String spec;
	if (p_shaders.size()) {
		for (uint32_t k = 0; k < p_shaders[0].specialization_constants.size(); k++) {
			spec += vformat("%sc%d=0x%x", spec.is_empty() ? "" : ",", p_shaders[0].specialization_constants[k].constant_id, p_shaders[0].specialization_constants[k].int_value);
		}
	}
	return vformat(" shaders=%s spec=%s", names.is_empty() ? String("-") : names, spec.is_empty() ? String("-") : spec);
}

void RenderingDeviceDriverVulkan::_pipeline_stats_dump(VkPipeline p_pipeline, const String &p_kind, const VkRayTracingShaderGroupCreateInfoKHR *p_groups, uint32_t p_group_count) {
	// BERLENGA_PIPELINE_STATS: one PIPELINE_STATS line per executable the driver reports (its own statistic names,
	// spaces as _), then for ray tracing pipelines one RT_GROUP_STACK line with each group's stack bytes
	// (g<i>=general/closest/any/intersection, - where the group has no such shader).
	if (p_pipeline == VK_NULL_HANDLE) {
		return;
	}
	const uint64_t id = (uint64_t)p_pipeline;
	if (!device_functions.GetPipelineExecutablePropertiesKHR || !device_functions.GetPipelineExecutableStatisticsKHR) {
		static bool warned = false;
		if (!warned) {
			warned = true;
			print_line("PIPELINE_STATS unsupported: the driver has no VK_KHR_pipeline_executable_properties (RT_GROUP_STACK lines only).");
		}
	} else {
		VkPipelineInfoKHR pipeline_info = {};
		pipeline_info.sType = VK_STRUCTURE_TYPE_PIPELINE_INFO_KHR;
		pipeline_info.pipeline = p_pipeline;
		uint32_t exe_count = 0;
		device_functions.GetPipelineExecutablePropertiesKHR(vk_device, &pipeline_info, &exe_count, nullptr);
		LocalVector<VkPipelineExecutablePropertiesKHR> exes;
		exes.resize(exe_count);
		for (VkPipelineExecutablePropertiesKHR &e : exes) {
			e = {};
			e.sType = VK_STRUCTURE_TYPE_PIPELINE_EXECUTABLE_PROPERTIES_KHR;
		}
		if (exe_count) {
			device_functions.GetPipelineExecutablePropertiesKHR(vk_device, &pipeline_info, &exe_count, exes.ptr());
		}
		for (uint32_t i = 0; i < exe_count; i++) {
			VkPipelineExecutableInfoKHR exe_info = {};
			exe_info.sType = VK_STRUCTURE_TYPE_PIPELINE_EXECUTABLE_INFO_KHR;
			exe_info.pipeline = p_pipeline;
			exe_info.executableIndex = i;
			uint32_t stat_count = 0;
			device_functions.GetPipelineExecutableStatisticsKHR(vk_device, &exe_info, &stat_count, nullptr);
			LocalVector<VkPipelineExecutableStatisticKHR> stats;
			stats.resize(stat_count);
			for (VkPipelineExecutableStatisticKHR &st : stats) {
				st = {};
				st.sType = VK_STRUCTURE_TYPE_PIPELINE_EXECUTABLE_STATISTIC_KHR;
			}
			if (stat_count) {
				device_functions.GetPipelineExecutableStatisticsKHR(vk_device, &exe_info, &stat_count, stats.ptr());
			}
			String line = vformat("PIPELINE_STATS 0x%x %s exe=%d name=\"%s\" stages=0x%x subgroup=%d", id, p_kind, i, String::utf8(exes[i].name), (uint64_t)exes[i].stages, exes[i].subgroupSize);
			for (uint32_t j = 0; j < stat_count; j++) {
				const VkPipelineExecutableStatisticKHR &st = stats[j];
				String value;
				switch (st.format) {
					case VK_PIPELINE_EXECUTABLE_STATISTIC_FORMAT_BOOL32_KHR:
						value = st.value.b32 ? "true" : "false";
						break;
					case VK_PIPELINE_EXECUTABLE_STATISTIC_FORMAT_INT64_KHR:
						value = itos(st.value.i64);
						break;
					case VK_PIPELINE_EXECUTABLE_STATISTIC_FORMAT_UINT64_KHR:
						value = String::num_uint64(st.value.u64);
						break;
					case VK_PIPELINE_EXECUTABLE_STATISTIC_FORMAT_FLOAT64_KHR:
						value = String::num(st.value.f64);
						break;
					default:
						value = "?";
						break;
				}
				line += " " + String::utf8(st.name).replace(" ", "_") + "=" + value;
			}
			print_line(line);
		}
		if (exe_count == 0) {
			print_line(vformat("PIPELINE_STATS 0x%x %s no executables reported", id, p_kind));
		}
	}
	if (p_group_count && device_functions.GetRayTracingShaderGroupStackSizeKHR) {
		String line = vformat("RT_GROUP_STACK 0x%x %s", id, p_kind);
		for (uint32_t g = 0; g < p_group_count; g++) {
			const VkRayTracingShaderGroupCreateInfoKHR &grp = p_groups[g];
			const uint32_t shaders[4] = { grp.generalShader, grp.closestHitShader, grp.anyHitShader, grp.intersectionShader };
			const VkShaderGroupShaderKHR kinds[4] = { VK_SHADER_GROUP_SHADER_GENERAL_KHR, VK_SHADER_GROUP_SHADER_CLOSEST_HIT_KHR, VK_SHADER_GROUP_SHADER_ANY_HIT_KHR, VK_SHADER_GROUP_SHADER_INTERSECTION_KHR };
			line += vformat(" g%d=", g);
			for (int k = 0; k < 4; k++) {
				line += (k ? "/" : "") + (shaders[k] == VK_SHADER_UNUSED_KHR ? String("-") : String::num_uint64(device_functions.GetRayTracingShaderGroupStackSizeKHR(vk_device, p_pipeline, g, kinds[k])));
			}
		}
		print_line(line);
	}
}

RDD::PipelineID RenderingDeviceDriverVulkan::compute_pipeline_create(ShaderID p_shader, VectorView<PipelineSpecializationConstant> p_specialization_constants) {
	const ShaderInfo *shader_info = (const ShaderInfo *)p_shader.id;

	VkComputePipelineCreateInfo pipeline_create_info = {};
	pipeline_create_info.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
	pipeline_create_info.stage = shader_info->vk_stages_create_info[0];
	pipeline_create_info.layout = shader_info->vk_pipeline_layout;

	if (p_specialization_constants.size()) {
		VkSpecializationMapEntry *specialization_map_entries = ALLOCA_ARRAY(VkSpecializationMapEntry, p_specialization_constants.size());
		for (uint32_t i = 0; i < p_specialization_constants.size(); i++) {
			specialization_map_entries[i] = {};
			specialization_map_entries[i].constantID = p_specialization_constants[i].constant_id;
			specialization_map_entries[i].offset = (const char *)&p_specialization_constants[i].int_value - (const char *)p_specialization_constants.ptr();
			specialization_map_entries[i].size = sizeof(uint32_t);
		}

		VkSpecializationInfo *specialization_info = ALLOCA_SINGLE(VkSpecializationInfo);
		*specialization_info = {};
		specialization_info->dataSize = p_specialization_constants.size() * sizeof(PipelineSpecializationConstant);
		specialization_info->pData = p_specialization_constants.ptr();
		specialization_info->mapEntryCount = p_specialization_constants.size();
		specialization_info->pMapEntries = specialization_map_entries;

		pipeline_create_info.stage.pSpecializationInfo = specialization_info;
	}

	if (pipeline_stats_enabled && device_functions.GetPipelineExecutablePropertiesKHR) {
		pipeline_create_info.flags |= VK_PIPELINE_CREATE_CAPTURE_STATISTICS_BIT_KHR;
	}

	VkPipeline vk_pipeline = VK_NULL_HANDLE;
	const PipelineCachePart cache_part(pipeline_cache_store, shader_info->spirv_hash);
	VkShaderModule empty_module = VK_NULL_HANDLE;
	if (_skip_gpu(2)) {
		empty_module = _empty_shader_module(vk_device, VK_SHADER_STAGE_COMPUTE_BIT);
		pipeline_create_info.stage.module = empty_module;
		pipeline_create_info.stage.pNext = nullptr;
	}
	VkResult err = vkCreateComputePipelines(vk_device, cache_part, 1, &pipeline_create_info, VKC::get_allocation_callbacks(VK_OBJECT_TYPE_PIPELINE), &vk_pipeline);
	vkDestroyShaderModule(vk_device, empty_module, VKC::get_allocation_callbacks(VK_OBJECT_TYPE_SHADER_MODULE));
	ERR_FAIL_COND_V_MSG(err, PipelineID(), vformat("Couldn't create Vulkan compute pipelines (VkResult error %d).", err));
	if (pipeline_stats_enabled) {
		_pipeline_stats_dump(vk_pipeline, "compute " + shader_info->name, nullptr, 0);
	}

	return PipelineID(vk_pipeline);
}

/*****************/
/**** QUERIES ****/
/*****************/

// ----- TIMESTAMP -----

RDD::QueryPoolID RenderingDeviceDriverVulkan::timestamp_query_pool_create(uint32_t p_query_count) {
	VkQueryPoolCreateInfo query_pool_create_info = {};
	query_pool_create_info.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
	query_pool_create_info.queryType = VK_QUERY_TYPE_TIMESTAMP;
	query_pool_create_info.queryCount = p_query_count;

	VkQueryPool vk_query_pool = VK_NULL_HANDLE;
	vkCreateQueryPool(vk_device, &query_pool_create_info, VKC::get_allocation_callbacks(VK_OBJECT_TYPE_QUERY_POOL), &vk_query_pool);
	return RDD::QueryPoolID(vk_query_pool);
}

void RenderingDeviceDriverVulkan::timestamp_query_pool_free(QueryPoolID p_pool_id) {
	vkDestroyQueryPool(vk_device, (VkQueryPool)p_pool_id.id, VKC::get_allocation_callbacks(VK_OBJECT_TYPE_QUERY_POOL));
}

void RenderingDeviceDriverVulkan::timestamp_query_pool_get_results(QueryPoolID p_pool_id, uint32_t p_query_count, uint64_t *r_results) {
	// Vulkan leaves the results of queries that are not available as they are (VK_NOT_READY). They must read as 0, not as an
	// older frame's.
	memset(r_results, 0, sizeof(uint64_t) * p_query_count);
	vkGetQueryPoolResults(vk_device, (VkQueryPool)p_pool_id.id, 0, p_query_count, sizeof(uint64_t) * p_query_count, r_results, sizeof(uint64_t), VK_QUERY_RESULT_64_BIT);
}

uint64_t RenderingDeviceDriverVulkan::timestamp_query_result_to_time(uint64_t p_result) {
	// This sucks because timestampPeriod multiplier is a float, while the timestamp is 64 bits nanosecs.
	// So, in cases like nvidia which give you enormous numbers and 1 as multiplier, multiplying is next to impossible.
	// Need to do 128 bits fixed point multiplication to get the right value.

	auto mult64to128 = [](uint64_t u, uint64_t v, uint64_t &h, uint64_t &l) {
		uint64_t u1 = (u & 0xffffffff);
		uint64_t v1 = (v & 0xffffffff);
		uint64_t t = (u1 * v1);
		uint64_t w3 = (t & 0xffffffff);
		uint64_t k = (t >> 32);

		u >>= 32;
		t = (u * v1) + k;
		k = (t & 0xffffffff);
		uint64_t w1 = (t >> 32);

		v >>= 32;
		t = (u1 * v) + k;
		k = (t >> 32);

		h = (u * v) + w1 + k;
		l = (t << 32) + w3;
	};

	uint64_t shift_bits = 16;
	uint64_t h = 0, l = 0;
	mult64to128(p_result, uint64_t(double(physical_device_properties.limits.timestampPeriod) * double(1 << shift_bits)), h, l);
	l >>= shift_bits;
	l |= h << (64 - shift_bits);

	return l;
}

void RenderingDeviceDriverVulkan::command_timestamp_query_pool_reset(CommandBufferID p_cmd_buffer, QueryPoolID p_pool_id, uint32_t p_query_count) {
	const CommandBufferInfo *command_buffer = (const CommandBufferInfo *)p_cmd_buffer.id;
	vkCmdResetQueryPool(command_buffer->vk_command_buffer, (VkQueryPool)p_pool_id.id, 0, p_query_count);
}

void RenderingDeviceDriverVulkan::command_timestamp_write(CommandBufferID p_cmd_buffer, QueryPoolID p_pool_id, uint32_t p_index) {
	const CommandBufferInfo *command_buffer = (const CommandBufferInfo *)p_cmd_buffer.id;
	vkCmdWriteTimestamp(command_buffer->vk_command_buffer, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, (VkQueryPool)p_pool_id.id, p_index);
}

static constexpr VkQueryPipelineStatisticFlags RDD_VK_PIPELINE_STATISTICS = VK_QUERY_PIPELINE_STATISTIC_INPUT_ASSEMBLY_PRIMITIVES_BIT |
		VK_QUERY_PIPELINE_STATISTIC_VERTEX_SHADER_INVOCATIONS_BIT | VK_QUERY_PIPELINE_STATISTIC_CLIPPING_PRIMITIVES_BIT |
		VK_QUERY_PIPELINE_STATISTIC_FRAGMENT_SHADER_INVOCATIONS_BIT | VK_QUERY_PIPELINE_STATISTIC_COMPUTE_SHADER_INVOCATIONS_BIT;

RDD::QueryPoolID RenderingDeviceDriverVulkan::pipeline_statistics_query_pool_create(uint32_t p_query_count) {
	if (!requested_device_features.pipelineStatisticsQuery) {
		return QueryPoolID();
	}
	VkQueryPoolCreateInfo query_pool_create_info = {};
	query_pool_create_info.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
	query_pool_create_info.queryType = VK_QUERY_TYPE_PIPELINE_STATISTICS;
	query_pool_create_info.queryCount = p_query_count;
	// Written in bit order, which is the order of RDD::PipelineStatistic.
	query_pool_create_info.pipelineStatistics = RDD_VK_PIPELINE_STATISTICS;

	VkQueryPool vk_query_pool = VK_NULL_HANDLE;
	if (vkCreateQueryPool(vk_device, &query_pool_create_info, VKC::get_allocation_callbacks(VK_OBJECT_TYPE_QUERY_POOL), &vk_query_pool) != VK_SUCCESS) {
		return QueryPoolID();
	}
	return RDD::QueryPoolID(vk_query_pool);
}

void RenderingDeviceDriverVulkan::pipeline_statistics_query_pool_free(QueryPoolID p_pool_id) {
	vkDestroyQueryPool(vk_device, (VkQueryPool)p_pool_id.id, VKC::get_allocation_callbacks(VK_OBJECT_TYPE_QUERY_POOL));
}

bool RenderingDeviceDriverVulkan::pipeline_statistics_query_pool_get_results(QueryPoolID p_pool_id, uint32_t p_query_count, uint64_t *r_results) {
	const VkDeviceSize stride = sizeof(uint64_t) * PIPELINE_STATISTIC_MAX;
	return vkGetQueryPoolResults(vk_device, (VkQueryPool)p_pool_id.id, 0, p_query_count, stride * p_query_count, r_results, stride, VK_QUERY_RESULT_64_BIT) == VK_SUCCESS;
}

void RenderingDeviceDriverVulkan::command_pipeline_statistics_query_pool_reset(CommandBufferID p_cmd_buffer, QueryPoolID p_pool_id, uint32_t p_query_count) {
	const CommandBufferInfo *command_buffer = (const CommandBufferInfo *)p_cmd_buffer.id;
	vkCmdResetQueryPool(command_buffer->vk_command_buffer, (VkQueryPool)p_pool_id.id, 0, p_query_count);
}

void RenderingDeviceDriverVulkan::command_begin_query(CommandBufferID p_cmd_buffer, QueryPoolID p_pool_id, uint32_t p_index) {
	const CommandBufferInfo *command_buffer = (const CommandBufferInfo *)p_cmd_buffer.id;
	vkCmdBeginQuery(command_buffer->vk_command_buffer, (VkQueryPool)p_pool_id.id, p_index, 0);
}

void RenderingDeviceDriverVulkan::command_end_query(CommandBufferID p_cmd_buffer, QueryPoolID p_pool_id, uint32_t p_index) {
	const CommandBufferInfo *command_buffer = (const CommandBufferInfo *)p_cmd_buffer.id;
	vkCmdEndQuery(command_buffer->vk_command_buffer, (VkQueryPool)p_pool_id.id, p_index);
}

/****************/
/**** LABELS ****/
/****************/

void RenderingDeviceDriverVulkan::command_begin_label(CommandBufferID p_cmd_buffer, const char *p_label_name, const Color &p_color) {
#if defined(DEBUG_ENABLED) || defined(DEV_ENABLED)
	// Labels are only recorded between commands (never inside a render pass), where a buffer fill is allowed.
	_insert_breadcrumb(p_cmd_buffer, BreadcrumbMarker::GPU_LABEL, p_label_name);
#endif
	const CommandBufferInfo *command_buffer = (const CommandBufferInfo *)p_cmd_buffer.id;
	const RenderingContextDriverVulkan::Functions &functions = context_driver->functions_get();
	if (!functions.CmdBeginDebugUtilsLabelEXT) {
		if (functions.CmdDebugMarkerBeginEXT) {
			// Debug marker extensions.
			VkDebugMarkerMarkerInfoEXT marker;
			marker.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_LABEL_EXT;
			marker.pNext = nullptr;
			marker.pMarkerName = p_label_name;
			marker.color[0] = p_color[0];
			marker.color[1] = p_color[1];
			marker.color[2] = p_color[2];
			marker.color[3] = p_color[3];
			functions.CmdDebugMarkerBeginEXT(command_buffer->vk_command_buffer, &marker);
		}
		return;
	}
	VkDebugUtilsLabelEXT label;
	label.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_LABEL_EXT;
	label.pNext = nullptr;
	label.pLabelName = p_label_name;
	label.color[0] = p_color[0];
	label.color[1] = p_color[1];
	label.color[2] = p_color[2];
	label.color[3] = p_color[3];
	functions.CmdBeginDebugUtilsLabelEXT(command_buffer->vk_command_buffer, &label);
}

void RenderingDeviceDriverVulkan::command_end_label(CommandBufferID p_cmd_buffer) {
	const CommandBufferInfo *command_buffer = (const CommandBufferInfo *)p_cmd_buffer.id;
	const RenderingContextDriverVulkan::Functions &functions = context_driver->functions_get();
	if (!functions.CmdEndDebugUtilsLabelEXT) {
		if (functions.CmdDebugMarkerEndEXT) {
			// Debug marker extensions.
			functions.CmdDebugMarkerEndEXT(command_buffer->vk_command_buffer);
		}
		return;
	}
	functions.CmdEndDebugUtilsLabelEXT(command_buffer->vk_command_buffer);
}

/****************/
/**** DEBUG *****/
/****************/
void RenderingDeviceDriverVulkan::command_insert_breadcrumb(CommandBufferID p_cmd_buffer, uint32_t p_data) {
#if defined(DEBUG_ENABLED) || defined(DEV_ENABLED)
	_insert_breadcrumb(p_cmd_buffer, p_data, nullptr);
#endif
}

#if defined(DEBUG_ENABLED) || defined(DEV_ENABLED)
void RenderingDeviceDriverVulkan::_breadcrumb_name_pipeline(uint64_t p_pipeline, const String &p_name) {
	MutexLock lock(breadcrumb_pipeline_names_mutex);
	breadcrumb_pipeline_names[p_pipeline] = p_name.utf8();
}

// Compute and ray tracing work writes no breadcrumb of its own, and runs outside the labels the render graph opens
// for some of it: each bind of a named pipeline (--gpu-markers names them after their shaders) writes one.
void RenderingDeviceDriverVulkan::_breadcrumb_pipeline_bind(CommandBufferID p_cmd_buffer, uint64_t p_pipeline) {
	CharString name;
	{
		MutexLock lock(breadcrumb_pipeline_names_mutex);
		if (breadcrumb_pipeline_names.is_empty()) {
			return;
		}
		const CharString *n = breadcrumb_pipeline_names.getptr(p_pipeline);
		if (n == nullptr) {
			return;
		}
		name = *n;
	}
	_insert_breadcrumb(p_cmd_buffer, BreadcrumbMarker::GPU_LABEL, name.get_data());
}

void RenderingDeviceDriverVulkan::_insert_breadcrumb(CommandBufferID p_cmd_buffer, uint32_t p_data, const char *p_label) {
	if (p_data == BreadcrumbMarker::NONE) {
		return;
	}

	const CommandBufferInfo *command_buffer = (const CommandBufferInfo *)p_cmd_buffer.id;
	if (Engine::get_singleton()->is_accurate_breadcrumbs_enabled()) {
		// Force a full barrier so commands are not executed in parallel.
		// This will mean that the last breadcrumb to see was actually the
		// last (group of) command to be executed (hence, the one causing the crash).
		VkMemoryBarrier memoryBarrier;
		memoryBarrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
		memoryBarrier.pNext = nullptr;
		memoryBarrier.srcAccessMask = VK_ACCESS_INDIRECT_COMMAND_READ_BIT |
				VK_ACCESS_INDEX_READ_BIT |
				VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT |
				VK_ACCESS_UNIFORM_READ_BIT |
				VK_ACCESS_INPUT_ATTACHMENT_READ_BIT |
				VK_ACCESS_SHADER_READ_BIT |
				VK_ACCESS_SHADER_WRITE_BIT |
				VK_ACCESS_COLOR_ATTACHMENT_READ_BIT |
				VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
				VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
				VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT |
				VK_ACCESS_TRANSFER_READ_BIT |
				VK_ACCESS_TRANSFER_WRITE_BIT |
				VK_ACCESS_HOST_READ_BIT |
				VK_ACCESS_HOST_WRITE_BIT;
		memoryBarrier.dstAccessMask = VK_ACCESS_INDIRECT_COMMAND_READ_BIT |
				VK_ACCESS_INDEX_READ_BIT |
				VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT |
				VK_ACCESS_UNIFORM_READ_BIT |
				VK_ACCESS_INPUT_ATTACHMENT_READ_BIT |
				VK_ACCESS_SHADER_READ_BIT |
				VK_ACCESS_SHADER_WRITE_BIT |
				VK_ACCESS_COLOR_ATTACHMENT_READ_BIT |
				VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
				VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
				VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT |
				VK_ACCESS_TRANSFER_READ_BIT |
				VK_ACCESS_TRANSFER_WRITE_BIT |
				VK_ACCESS_HOST_READ_BIT |
				VK_ACCESS_HOST_WRITE_BIT;

		vkCmdPipelineBarrier(
				command_buffer->vk_command_buffer,
				VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
				VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
				0, 1u, &memoryBarrier, 0u, nullptr, 0u, nullptr);
	}

	// We write to a circular buffer. If you're getting barrier sync errors here,
	// increase the value of BREADCRUMB_BUFFER_ENTRIES.
	MutexLock breadcrumb_lock(breadcrumb_write_mutex);
	const uint32_t slot = breadcrumb_offset / (sizeof(uint32_t) * 2u);
	if (slot < breadcrumb_labels.size()) {
		breadcrumb_labels[slot] = p_label ? CharString(p_label) : CharString();
	}
	vkCmdFillBuffer(command_buffer->vk_command_buffer, ((BufferInfo *)breadcrumb_buffer.id)->vk_buffer, breadcrumb_offset, sizeof(uint32_t), breadcrumb_id++);
	vkCmdFillBuffer(command_buffer->vk_command_buffer, ((BufferInfo *)breadcrumb_buffer.id)->vk_buffer, breadcrumb_offset + sizeof(uint32_t), sizeof(uint32_t), p_data);
	breadcrumb_offset += sizeof(uint32_t) * 2u;
	if (breadcrumb_offset >= BREADCRUMB_BUFFER_ENTRIES * sizeof(uint32_t) * 2u) {
		breadcrumb_offset = 0u;
	}
}
#endif

void *RenderingDeviceDriverVulkan::command_buffer_get_native_handle(CommandBufferID p_cmd_buffer) {
	const CommandBufferInfo *cmd_buf_info = (const CommandBufferInfo *)p_cmd_buffer.id;
	return (void *)cmd_buf_info->vk_command_buffer;
}

void RenderingDeviceDriverVulkan::on_device_lost() const {
	Aftermath::get_singleton()->emit_marker(AFTERMATH_MARKER_ON_DEVICE_LOST);

	if (device_functions.GetDeviceFaultInfoEXT == nullptr) {
		_err_print_error(FUNCTION_STR, __FILE__, __LINE__, "VK_EXT_device_fault not available.");
		return;
	}

	VkDeviceFaultCountsEXT fault_counts = {};
	fault_counts.sType = VK_STRUCTURE_TYPE_DEVICE_FAULT_COUNTS_EXT;
	VkResult vkres = device_functions.GetDeviceFaultInfoEXT(vk_device, &fault_counts, nullptr);

	if (vkres != VK_SUCCESS) {
		_err_print_error(FUNCTION_STR, __FILE__, __LINE__, "vkGetDeviceFaultInfoEXT returned " + itos(vkres) + " when getting fault count, skipping VK_EXT_device_fault report...");
		return;
	}

	String err_msg;
	VkDeviceFaultInfoEXT fault_info = {};
	fault_info.sType = VK_STRUCTURE_TYPE_DEVICE_FAULT_INFO_EXT;
	fault_info.pVendorInfos = fault_counts.vendorInfoCount
			? (VkDeviceFaultVendorInfoEXT *)memalloc(fault_counts.vendorInfoCount * sizeof(VkDeviceFaultVendorInfoEXT))
			: nullptr;
	fault_info.pAddressInfos =
			fault_counts.addressInfoCount
			? (VkDeviceFaultAddressInfoEXT *)memalloc(fault_counts.addressInfoCount * sizeof(VkDeviceFaultAddressInfoEXT))
			: nullptr;
	// Ask for the vendor's binary crash dump too. Passing a smaller vendorBinarySize than the driver
	// reported (e.g. 0) makes the call return VK_INCOMPLETE, which used to drop the whole report.
	if (!device_fault_vendor_binary_support) {
		fault_counts.vendorBinarySize = 0;
	}
	fault_info.pVendorBinaryData = fault_counts.vendorBinarySize ? memalloc(fault_counts.vendorBinarySize) : nullptr;
	vkres = device_functions.GetDeviceFaultInfoEXT(vk_device, &fault_counts, &fault_info);
	// VK_INCOMPLETE still fills what fit: report it rather than skip it.
	if (vkres != VK_SUCCESS && vkres != VK_INCOMPLETE) {
		_err_print_error(FUNCTION_STR, __FILE__, __LINE__, "vkGetDeviceFaultInfoEXT returned " + itos(vkres) + " when getting fault info, skipping VK_EXT_device_fault report...");
	} else {
		err_msg += "** Report from VK_EXT_device_fault **";
		err_msg += "\nDescription: " + String(fault_info.description);
		err_msg += "\nVendor infos:";
		for (uint32_t vd = 0; vd < fault_counts.vendorInfoCount; ++vd) {
			const VkDeviceFaultVendorInfoEXT *vendor_info = &fault_info.pVendorInfos[vd];
			err_msg += "\nInfo " + itos(vd);
			err_msg += "\n   Description: " + String(vendor_info->description);
			err_msg += "\n   Fault code : " + itos(vendor_info->vendorFaultCode);
			err_msg += "\n   Fault data : " + itos(vendor_info->vendorFaultData);
		}

		static constexpr const char *addressTypeNames[] = {
			"NONE",
			"READ_INVALID",
			"WRITE_INVALID",
			"EXECUTE_INVALID",
			"INSTRUCTION_POINTER_UNKNOWN",
			"INSTRUCTION_POINTER_INVALID",
			"INSTRUCTION_POINTER_FAULT",
		};
		err_msg += "\nAddresses info:";
		for (uint32_t ad = 0; ad < fault_counts.addressInfoCount; ++ad) {
			const VkDeviceFaultAddressInfoEXT *addr_info = &fault_info.pAddressInfos[ad];
			// From https://registry.khronos.org/vulkan/specs/1.3-extensions/man/html/VkDeviceFaultAddressInfoEXT.html
			const VkDeviceAddress precision_mask = addr_info->addressPrecision ? addr_info->addressPrecision - 1 : 0;
			const VkDeviceAddress lower = (addr_info->reportedAddress & ~precision_mask);
			const VkDeviceAddress upper = (addr_info->reportedAddress | precision_mask);
			err_msg += "\nInfo " + itos(ad);
			err_msg += "\n   Type            : " + String(addressTypeNames[addr_info->addressType]);
			err_msg += "\n   Reported address: " + itos(addr_info->reportedAddress);
			err_msg += "\n   Lower address   : " + itos(lower);
			err_msg += "\n   Upper address   : " + itos(upper);
			err_msg += "\n   Precision       : " + itos(addr_info->addressPrecision);
#ifdef DEBUG_ENABLED
			if (addr_info->addressType >= VK_DEVICE_FAULT_ADDRESS_TYPE_READ_INVALID_EXT && addr_info->addressType <= VK_DEVICE_FAULT_ADDRESS_TYPE_EXECUTE_INVALID_EXT) {
				err_msg += "\n   Buffer          : " + buffer_describe_device_address(addr_info->reportedAddress);
			}
#endif
		}
	}

	if (vkres == VK_INCOMPLETE) {
		err_msg += "\n(vkGetDeviceFaultInfoEXT returned VK_INCOMPLETE: the report above may be partial.)";
	}

	if (fault_info.pVendorBinaryData && fault_counts.vendorBinarySize > 0 && (vkres == VK_SUCCESS || vkres == VK_INCOMPLETE)) {
		const String dump_path = OS::get_singleton()->get_user_data_dir().path_join("logs").path_join(vformat("device_fault_%d.bin", (int64_t)OS::get_singleton()->get_unix_time()));
		Ref<DirAccess> da = DirAccess::create(DirAccess::ACCESS_FILESYSTEM);
		da->make_dir_recursive(dump_path.get_base_dir());
		Ref<FileAccess> f = FileAccess::open(dump_path, FileAccess::WRITE);
		if (f.is_valid()) {
			f->store_buffer((const uint8_t *)fault_info.pVendorBinaryData, fault_counts.vendorBinarySize);
			err_msg += "\nVendor binary crash dump (" + itos(fault_counts.vendorBinarySize) + " bytes) saved to: " + dump_path;
		} else {
			err_msg += "\nVendor binary crash dump (" + itos(fault_counts.vendorBinarySize) + " bytes) could not be saved to: " + dump_path;
		}
	}

	_err_print_error(FUNCTION_STR, __FILE__, __LINE__, err_msg);

	if (fault_info.pVendorBinaryData) {
		memfree(fault_info.pVendorBinaryData);
	}
	if (fault_info.pVendorInfos) {
		memfree(fault_info.pVendorInfos);
	}
	if (fault_info.pAddressInfos) {
		memfree(fault_info.pAddressInfos);
	}

	_err_print_error(FUNCTION_STR, __FILE__, __LINE__, context_driver->get_driver_and_device_memory_report());
}

void RenderingDeviceDriverVulkan::print_lost_device_info() {
	_print_breadcrumbs();
	on_device_lost();
}

// The GPU's progress as its breadcrumbs show it: after a device loss, and while a wait for the GPU outlasts
// BERLENGA_GPU_WAIT_REPORT_S (fence_wait), when the device is still alive and the GPU may still be writing them.
void RenderingDeviceDriverVulkan::_print_breadcrumbs() {
#if defined(DEBUG_ENABLED) || defined(DEV_ENABLED)
	if (breadcrumb_buffer == BufferID()) {
		return;
	}
	{
		String error_msg = "Printing last known breadcrumbs in reverse order (last executed first).";
		if (!Engine::get_singleton()->is_accurate_breadcrumbs_enabled()) {
			error_msg += "\nSome of them might be inaccurate. Try running with --accurate-breadcrumbs for precise information.";
		}
		_err_print_error(FUNCTION_STR, __FILE__, __LINE__, error_msg);
	}

	uint8_t *breadcrumb_ptr = nullptr;
	VkResult map_result = VK_SUCCESS;

	vmaFlushAllocation(allocator, ((BufferInfo *)breadcrumb_buffer.id)->allocation.handle, 0, BREADCRUMB_BUFFER_ENTRIES * sizeof(uint32_t) * 2u);
	vmaInvalidateAllocation(allocator, ((BufferInfo *)breadcrumb_buffer.id)->allocation.handle, 0, BREADCRUMB_BUFFER_ENTRIES * sizeof(uint32_t) * 2u);
	{
		void *ptr = nullptr;
		map_result = vmaMapMemory(allocator, ((BufferInfo *)breadcrumb_buffer.id)->allocation.handle, &ptr);
		breadcrumb_ptr = reinterpret_cast<uint8_t *>(ptr);
	}

	if (breadcrumb_ptr && map_result == VK_SUCCESS) {
		uint32_t last_breadcrumb_offset = 0;
		{
			_err_print_error_asap("Searching last breadcrumb. We've sent up to ID: " + itos(breadcrumb_id - 1u));

			// Scan the whole buffer to find the offset with the highest ID.
			// That means that was the last one to be written.
			//
			// We use "breadcrumb_id - id" to account for wraparound.
			// e.g. breadcrumb_id = 2 and id = 4294967294; then 2 - 4294967294 = 4.
			// The one with the smallest difference is the closest to breadcrumb_id, which means it's
			// the last written command.
			uint32_t biggest_id = 0u;
			uint32_t smallest_id_diff = std::numeric_limits<uint32_t>::max();
			const uint32_t *breadcrumb_ptr32 = reinterpret_cast<const uint32_t *>(breadcrumb_ptr);
			for (size_t i = 0u; i < BREADCRUMB_BUFFER_ENTRIES; ++i) {
				const uint32_t id = breadcrumb_ptr32[i * 2u];
				const uint32_t id_diff = breadcrumb_id - id;
				if (id_diff < smallest_id_diff) {
					biggest_id = i;
					smallest_id_diff = id_diff;
				}
			}

			_err_print_error_asap("Last breadcrumb ID found: " + itos(breadcrumb_ptr32[biggest_id * 2u]));

			last_breadcrumb_offset = biggest_id * sizeof(uint32_t) * 2u;
		}

		const size_t entries_to_print = 8u; // Note: The value is arbitrary.
		for (size_t i = 0u; i < entries_to_print; ++i) {
			const uint32_t last_breadcrumb = *reinterpret_cast<uint32_t *>(breadcrumb_ptr + last_breadcrumb_offset + sizeof(uint32_t));
			const uint32_t phase = last_breadcrumb & uint32_t(~((1 << 16) - 1));
			const uint32_t user_data = last_breadcrumb & ((1 << 16) - 1);
			String error_msg = "Last known breadcrumb: ";

			switch (phase) {
				case BreadcrumbMarker::ALPHA_PASS:
					error_msg += "ALPHA_PASS";
					break;
				case BreadcrumbMarker::BLIT_PASS:
					error_msg += "BLIT_PASS";
					break;
				case BreadcrumbMarker::DEBUG_PASS:
					error_msg += "DEBUG_PASS";
					break;
				case BreadcrumbMarker::LIGHTMAPPER_PASS:
					error_msg += "LIGHTMAPPER_PASS";
					break;
				case BreadcrumbMarker::OPAQUE_PASS:
					error_msg += "OPAQUE_PASS";
					break;
				case BreadcrumbMarker::POST_PROCESSING_PASS:
					error_msg += "POST_PROCESSING_PASS";
					break;
				case BreadcrumbMarker::REFLECTION_PROBES:
					error_msg += "REFLECTION_PROBES";
					break;
				case BreadcrumbMarker::SHADOW_PASS_CUBE:
					error_msg += "SHADOW_PASS_CUBE";
					break;
				case BreadcrumbMarker::SHADOW_PASS_DIRECTIONAL:
					error_msg += "SHADOW_PASS_DIRECTIONAL";
					break;
				case BreadcrumbMarker::SKY_PASS:
					error_msg += "SKY_PASS";
					break;
				case BreadcrumbMarker::TRANSPARENT_PASS:
					error_msg += "TRANSPARENT_PASS";
					break;
				case BreadcrumbMarker::UI_PASS:
					error_msg += "UI_PASS";
					break;
				case BreadcrumbMarker::GPU_LABEL: {
					const uint32_t slot = last_breadcrumb_offset / (sizeof(uint32_t) * 2u);
					error_msg += "GPU_LABEL \"" + (slot < breadcrumb_labels.size() ? String::utf8(breadcrumb_labels[slot].get_data()) : String()) + "\"";
				} break;
				default:
					error_msg += "UNKNOWN_BREADCRUMB(" + itos((uint32_t)phase) + ')';
					break;
			}

			if (user_data != 0) {
				error_msg += " | User data: " + itos(user_data);
			}

			_err_print_error_asap(error_msg);

			if (last_breadcrumb_offset == 0u) {
				// Decrement last_breadcrumb_idx, wrapping underflow.
				last_breadcrumb_offset = BREADCRUMB_BUFFER_ENTRIES * sizeof(uint32_t) * 2u;
			}
			last_breadcrumb_offset -= sizeof(uint32_t) * 2u;
		}

		vmaUnmapMemory(allocator, ((BufferInfo *)breadcrumb_buffer.id)->allocation.handle);
		breadcrumb_ptr = nullptr;
	} else {
		_err_print_error(FUNCTION_STR, __FILE__, __LINE__, "Couldn't map breadcrumb buffer. VkResult = " + itos(map_result));
	}
#endif
}

inline String RenderingDeviceDriverVulkan::get_vulkan_result(VkResult err) {
#if defined(DEBUG_ENABLED) || defined(DEV_ENABLED)
	if (err == VK_ERROR_OUT_OF_HOST_MEMORY) {
		return "VK_ERROR_OUT_OF_HOST_MEMORY";
	} else if (err == VK_ERROR_OUT_OF_DEVICE_MEMORY) {
		return "VK_ERROR_OUT_OF_DEVICE_MEMORY";
	} else if (err == VK_ERROR_DEVICE_LOST) {
		return "VK_ERROR_DEVICE_LOST";
	} else if (err == VK_ERROR_SURFACE_LOST_KHR) {
		return "VK_ERROR_SURFACE_LOST_KHR";
	} else if (err == VK_ERROR_FULL_SCREEN_EXCLUSIVE_MODE_LOST_EXT) {
		return "VK_ERROR_FULL_SCREEN_EXCLUSIVE_MODE_LOST_EXT";
	}
#endif
	return itos(err);
}

/********************/
/**** SUBMISSION ****/
/********************/

void RenderingDeviceDriverVulkan::begin_segment(uint32_t p_frame_index, uint32_t p_frames_drawn) {
	// Per-frame segments are not required in Vulkan.
#ifdef DEBUG_ENABLED
	addressed_buffers_mutex.lock();
	addressed_buffers_frame = p_frames_drawn;
	addressed_buffers_mutex.unlock();
#endif
	_respv_parse_cache_release_idle();
}

void RenderingDeviceDriverVulkan::end_segment() {
	// Per-frame segments are not required in Vulkan.
}

/**************/
/**** MISC ****/
/**************/

void RenderingDeviceDriverVulkan::set_object_name(ObjectType p_type, ID p_driver_id, const String &p_name) {
	switch (p_type) {
		case OBJECT_TYPE_TEXTURE: {
			const TextureInfo *tex_info = (const TextureInfo *)p_driver_id.id;
			if (tex_info->allocation.handle) {
				_set_object_name(VK_OBJECT_TYPE_IMAGE, (uint64_t)tex_info->vk_view_create_info.image, p_name);
			}
			_set_object_name(VK_OBJECT_TYPE_IMAGE_VIEW, (uint64_t)tex_info->vk_view, p_name + " View");
		} break;
		case OBJECT_TYPE_SAMPLER: {
			_set_object_name(VK_OBJECT_TYPE_SAMPLER, p_driver_id.id, p_name);
		} break;
		case OBJECT_TYPE_BUFFER: {
			const BufferInfo *buf_info = (const BufferInfo *)p_driver_id.id;
#ifdef DEBUG_ENABLED
			if (buf_info->device_address != 0) {
				MutexLock lock(addressed_buffers_mutex);
				RBMap<uint64_t, AddressedBuffer>::Element *E = addressed_buffers.find(buf_info->device_address);
				if (E) {
					E->value().name = p_name;
				}
			}
#endif
			if (buf_info->shared == nullptr && !buf_info->part) {
				_set_object_name(VK_OBJECT_TYPE_BUFFER, (uint64_t)buf_info->vk_buffer, p_name);
			}
			if (buf_info->vk_view) {
				_set_object_name(VK_OBJECT_TYPE_BUFFER_VIEW, (uint64_t)buf_info->vk_view, p_name + " View");
			}
		} break;
		case OBJECT_TYPE_SHADER: {
			const ShaderInfo *shader_info = (const ShaderInfo *)p_driver_id.id;
			for (uint32_t i = 0; i < shader_info->vk_descriptor_set_layouts.size(); i++) {
				_set_object_name(VK_OBJECT_TYPE_DESCRIPTOR_SET_LAYOUT, (uint64_t)shader_info->vk_descriptor_set_layouts[i], p_name);
			}
			_set_object_name(VK_OBJECT_TYPE_PIPELINE_LAYOUT, (uint64_t)shader_info->vk_pipeline_layout, p_name + " Pipeline Layout");
		} break;
		case OBJECT_TYPE_UNIFORM_SET: {
			const UniformSetInfo *usi = (const UniformSetInfo *)p_driver_id.id;
			_set_object_name(VK_OBJECT_TYPE_DESCRIPTOR_SET, (uint64_t)usi->vk_descriptor_set, p_name);
		} break;
		case OBJECT_TYPE_PIPELINE: {
			_set_object_name(VK_OBJECT_TYPE_PIPELINE, (uint64_t)p_driver_id.id, p_name);
#if defined(DEBUG_ENABLED) || defined(DEV_ENABLED)
			_breadcrumb_name_pipeline((uint64_t)p_driver_id.id, p_name);
#endif
		} break;
		case OBJECT_TYPE_ACCELERATION_STRUCTURE: {
			const AccelerationStructureInfo *asi = (const AccelerationStructureInfo *)p_driver_id.id;
			// A cluster BLAS view (blas_create_from_cluster()) has no handle to name.
			if (asi->vk_acceleration_structure != VK_NULL_HANDLE) {
				_set_object_name(VK_OBJECT_TYPE_ACCELERATION_STRUCTURE_KHR, (uint64_t)asi->vk_acceleration_structure, p_name);
			}
#ifdef DEBUG_ENABLED
			if (asi->buffer) {
				MutexLock lock(addressed_buffers_mutex);
				RBMap<uint64_t, AddressedBuffer>::Element *E = addressed_buffers.find(((const BufferInfo *)asi->buffer.id)->device_address);
				if (E) {
					E->value().name = p_name;
				}
			}
#endif
			if (rt_validation_tracker) {
				rt_validation_tracker->set_name(asi->cached_device_address, p_name);
			}
		} break;
		case OBJECT_TYPE_RAYTRACING_PIPELINE: {
			_set_object_name(VK_OBJECT_TYPE_PIPELINE, (uint64_t)p_driver_id.id, p_name);
#if defined(DEBUG_ENABLED) || defined(DEV_ENABLED)
			_breadcrumb_name_pipeline((uint64_t)p_driver_id.id, p_name);
#endif
		} break;
		default: {
			DEV_ASSERT(false);
		}
	}
}

uint64_t RenderingDeviceDriverVulkan::get_resource_native_handle(DriverResource p_type, ID p_driver_id) {
	switch (p_type) {
		case DRIVER_RESOURCE_LOGICAL_DEVICE: {
			return (uint64_t)vk_device;
		}
		case DRIVER_RESOURCE_PHYSICAL_DEVICE: {
			return (uint64_t)physical_device;
		}
		case DRIVER_RESOURCE_TOPMOST_OBJECT: {
			return (uint64_t)context_driver->instance_get();
		}
		case DRIVER_RESOURCE_COMMAND_QUEUE: {
			const CommandQueue *queue_info = (const CommandQueue *)p_driver_id.id;
			return (uint64_t)queue_families[queue_info->queue_family][queue_info->queue_index].queue;
		}
		case DRIVER_RESOURCE_QUEUE_FAMILY: {
			return uint32_t(p_driver_id.id) - 1;
		}
		case DRIVER_RESOURCE_TEXTURE: {
			const TextureInfo *tex_info = (const TextureInfo *)p_driver_id.id;
			return (uint64_t)tex_info->vk_view_create_info.image;
		}
		case DRIVER_RESOURCE_TEXTURE_VIEW: {
			const TextureInfo *tex_info = (const TextureInfo *)p_driver_id.id;
			return (uint64_t)tex_info->vk_view;
		}
		case DRIVER_RESOURCE_TEXTURE_DATA_FORMAT: {
			const TextureInfo *tex_info = (const TextureInfo *)p_driver_id.id;
			return (uint64_t)tex_info->vk_view_create_info.format;
		}
		case DRIVER_RESOURCE_TEXTURE_DEVICE_MEMORY: {
			const TextureInfo *tex_info = (const TextureInfo *)p_driver_id.id;
			return (uint64_t)tex_info->allocation.info.deviceMemory;
		} break;
		case DRIVER_RESOURCE_TEXTURE_USAGE_FLAGS: {
			const TextureInfo *tex_info = (const TextureInfo *)p_driver_id.id;
			return (uint64_t)tex_info->vk_create_info.usage;
		} break;
		case DRIVER_RESOURCE_SAMPLER:
		case DRIVER_RESOURCE_UNIFORM_SET:
		case DRIVER_RESOURCE_BUFFER:
		case DRIVER_RESOURCE_COMPUTE_PIPELINE:
		case DRIVER_RESOURCE_RENDER_PIPELINE: {
			return p_driver_id.id;
		}
		default: {
			return 0;
		}
	}
}

uint64_t RenderingDeviceDriverVulkan::get_total_memory_used() {
	const VkPhysicalDeviceMemoryProperties *memory_properties = nullptr;
	vmaGetMemoryProperties(allocator, &memory_properties);

	VmaBudget *budgets = ALLOCA_ARRAY(VmaBudget, memory_properties->memoryHeapCount);
	vmaGetHeapBudgets(allocator, budgets);

	uint64_t total_memory_used = 0;
	for (uint32_t i = 0; i < memory_properties->memoryHeapCount; i++) {
		total_memory_used += budgets[i].statistics.allocationBytes;
	}

	return total_memory_used;
}

void RenderingDeviceDriverVulkan::get_allocator_memory_info(uint64_t &r_allocation_bytes, uint32_t &r_allocation_count, uint64_t &r_block_bytes, uint32_t &r_block_count) {
	r_allocation_bytes = 0;
	r_allocation_count = 0;
	r_block_bytes = 0;
	r_block_count = 0;
	const VkPhysicalDeviceMemoryProperties *memory_properties = nullptr;
	vmaGetMemoryProperties(allocator, &memory_properties);
	VmaBudget *budgets = ALLOCA_ARRAY(VmaBudget, memory_properties->memoryHeapCount);
	vmaGetHeapBudgets(allocator, budgets);
	for (uint32_t i = 0; i < memory_properties->memoryHeapCount; i++) {
		if (!(memory_properties->memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT)) {
			continue;
		}
		r_allocation_bytes += budgets[i].statistics.allocationBytes;
		r_allocation_count += budgets[i].statistics.allocationCount;
		r_block_bytes += budgets[i].statistics.blockBytes;
		r_block_count += budgets[i].statistics.blockCount;
	}
}

void RenderingDeviceDriverVulkan::get_allocator_free_ranges(uint32_t &r_range_count, uint64_t &r_largest_range) {
	r_range_count = 0;
	r_largest_range = 0;
	const VkPhysicalDeviceMemoryProperties *memory_properties = nullptr;
	vmaGetMemoryProperties(allocator, &memory_properties);
	VmaTotalStatistics stats = {};
	vmaCalculateStatistics(allocator, &stats);
	for (uint32_t i = 0; i < memory_properties->memoryHeapCount; i++) {
		if (!(memory_properties->memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT)) {
			continue;
		}
		r_range_count += stats.memoryHeap[i].unusedRangeCount;
		r_largest_range = MAX(r_largest_range, uint64_t(stats.memoryHeap[i].unusedRangeSizeMax));
	}
}

void RenderingDeviceDriverVulkan::get_shared_buffer_info(uint64_t &r_used_bytes, uint32_t &r_range_count, uint64_t &r_shared_bytes, uint32_t &r_shared_count) {
	MutexLock lock(shared_buffers_mutex);
	r_used_bytes = shared_buffers_used;
	r_range_count = shared_buffers_range_count;
	r_shared_bytes = shared_buffers_size;
	r_shared_count = shared_buffers_count;
}

void RenderingDeviceDriverVulkan::get_video_memory_info(uint64_t &r_budget, uint64_t &r_usage) {
	r_budget = 0;
	r_usage = 0;
	const VkPhysicalDeviceMemoryProperties *memory_properties = nullptr;
	vmaGetMemoryProperties(allocator, &memory_properties);

	VmaBudget *budgets = ALLOCA_ARRAY(VmaBudget, memory_properties->memoryHeapCount);
	vmaGetHeapBudgets(allocator, budgets);

	for (uint32_t i = 0; i < memory_properties->memoryHeapCount; i++) {
		if (!(memory_properties->memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT)) {
			continue;
		}
		if (memory_budget_support) {
			// The driver's figures: what this process may use, given what others hold,
			// and what the whole process (not only this allocator) uses now.
			r_budget += budgets[i].budget;
			r_usage += budgets[i].usage;
		} else {
			// No driver figures: the heap's size, and this allocator's own memory blocks.
			r_budget += memory_properties->memoryHeaps[i].size;
			r_usage += budgets[i].statistics.blockBytes;
		}
	}
}

uint64_t RenderingDeviceDriverVulkan::get_lazily_memory_used() {
	return vmaCalculateLazilyAllocatedBytes(allocator);
}

uint64_t RenderingDeviceDriverVulkan::limit_get(Limit p_limit) {
	const VkPhysicalDeviceLimits &limits = physical_device_properties.limits;
	uint64_t safe_unbounded = ((uint64_t)1 << 30);
	switch (p_limit) {
		case LIMIT_MAX_BOUND_UNIFORM_SETS:
			return limits.maxBoundDescriptorSets;
		case LIMIT_MAX_FRAMEBUFFER_COLOR_ATTACHMENTS:
			return limits.maxColorAttachments;
		case LIMIT_MAX_TEXTURES_PER_UNIFORM_SET:
			return limits.maxDescriptorSetSampledImages;
		case LIMIT_MAX_SAMPLERS_PER_UNIFORM_SET:
			return limits.maxDescriptorSetSamplers;
		case LIMIT_MAX_STORAGE_BUFFERS_PER_UNIFORM_SET:
			return limits.maxDescriptorSetStorageBuffers;
		case LIMIT_MAX_STORAGE_IMAGES_PER_UNIFORM_SET:
			return limits.maxDescriptorSetStorageImages;
		case LIMIT_MAX_UNIFORM_BUFFERS_PER_UNIFORM_SET:
			return limits.maxDescriptorSetUniformBuffers;
		case LIMIT_MAX_DRAW_INDEXED_INDEX:
			return limits.maxDrawIndexedIndexValue;
		case LIMIT_MAX_FRAMEBUFFER_HEIGHT:
			return limits.maxFramebufferHeight;
		case LIMIT_MAX_FRAMEBUFFER_WIDTH:
			return limits.maxFramebufferWidth;
		case LIMIT_MAX_TEXTURE_ARRAY_LAYERS:
			return limits.maxImageArrayLayers;
		case LIMIT_MAX_TEXTURE_SIZE_1D:
			return limits.maxImageDimension1D;
		case LIMIT_MAX_TEXTURE_SIZE_2D:
			return limits.maxImageDimension2D;
		case LIMIT_MAX_TEXTURE_SIZE_3D:
			return limits.maxImageDimension3D;
		case LIMIT_MAX_TEXTURE_SIZE_CUBE:
			return limits.maxImageDimensionCube;
		case LIMIT_MAX_TEXTURES_PER_SHADER_STAGE:
			return limits.maxPerStageDescriptorSampledImages;
		case LIMIT_MAX_SAMPLERS_PER_SHADER_STAGE:
			return limits.maxPerStageDescriptorSamplers;
		case LIMIT_MAX_STORAGE_BUFFERS_PER_SHADER_STAGE:
			return limits.maxPerStageDescriptorStorageBuffers;
		case LIMIT_MAX_STORAGE_IMAGES_PER_SHADER_STAGE:
			return limits.maxPerStageDescriptorStorageImages;
		case LIMIT_MAX_UNIFORM_BUFFERS_PER_SHADER_STAGE:
			return limits.maxPerStageDescriptorUniformBuffers;
		case LIMIT_MAX_PUSH_CONSTANT_SIZE:
			return limits.maxPushConstantsSize;
		case LIMIT_MAX_UNIFORM_BUFFER_SIZE:
			return limits.maxUniformBufferRange;
		case LIMIT_MAX_VERTEX_INPUT_ATTRIBUTE_OFFSET:
			return limits.maxVertexInputAttributeOffset;
		case LIMIT_MAX_VERTEX_INPUT_ATTRIBUTES:
			return limits.maxVertexInputAttributes;
		case LIMIT_MAX_VERTEX_INPUT_BINDINGS:
			return limits.maxVertexInputBindings;
		case LIMIT_MAX_VERTEX_INPUT_BINDING_STRIDE:
			return limits.maxVertexInputBindingStride;
		case LIMIT_MIN_UNIFORM_BUFFER_OFFSET_ALIGNMENT:
			return limits.minUniformBufferOffsetAlignment;
		case LIMIT_MAX_COMPUTE_WORKGROUP_COUNT_X:
			return limits.maxComputeWorkGroupCount[0];
		case LIMIT_MAX_COMPUTE_WORKGROUP_COUNT_Y:
			return limits.maxComputeWorkGroupCount[1];
		case LIMIT_MAX_COMPUTE_WORKGROUP_COUNT_Z:
			return limits.maxComputeWorkGroupCount[2];
		case LIMIT_MAX_COMPUTE_WORKGROUP_INVOCATIONS:
			return limits.maxComputeWorkGroupInvocations;
		case LIMIT_MAX_COMPUTE_WORKGROUP_SIZE_X:
			return limits.maxComputeWorkGroupSize[0];
		case LIMIT_MAX_COMPUTE_WORKGROUP_SIZE_Y:
			return limits.maxComputeWorkGroupSize[1];
		case LIMIT_MAX_COMPUTE_WORKGROUP_SIZE_Z:
			return limits.maxComputeWorkGroupSize[2];
		case LIMIT_MAX_COMPUTE_SHARED_MEMORY_SIZE:
			return limits.maxComputeSharedMemorySize;
		case LIMIT_MAX_VIEWPORT_DIMENSIONS_X:
			return limits.maxViewportDimensions[0];
		case LIMIT_MAX_VIEWPORT_DIMENSIONS_Y:
			return limits.maxViewportDimensions[1];
		case LIMIT_SUBGROUP_SIZE:
			return subgroup_capabilities.size;
		case LIMIT_SUBGROUP_MIN_SIZE:
			return subgroup_capabilities.min_size;
		case LIMIT_SUBGROUP_MAX_SIZE:
			return subgroup_capabilities.max_size;
		case LIMIT_SUBGROUP_IN_SHADERS:
			return subgroup_capabilities.supported_stages_flags_rd();
		case LIMIT_SUBGROUP_OPERATIONS:
			return subgroup_capabilities.supported_operations_flags_rd();
		case LIMIT_CONCURRENT_INVOCATIONS:
			return concurrent_invocations;
		case LIMIT_MAX_SHADER_VARYINGS:
			// The Vulkan spec states that built in varyings like gl_FragCoord should count against this, but in
			// practice, that doesn't seem to be the case. The validation layers don't even complain.
			return MIN(limits.maxVertexOutputComponents / 4, limits.maxFragmentInputComponents / 4);
		default: {
#ifdef DEV_ENABLED
			WARN_PRINT("Returning maximum value for unknown limit " + itos(p_limit) + ".");
#endif
			return safe_unbounded;
		}
	}
}

uint64_t RenderingDeviceDriverVulkan::api_trait_get(ApiTrait p_trait) {
	switch (p_trait) {
		case API_TRAIT_TEXTURE_TRANSFER_ALIGNMENT:
			return (uint64_t)MAX((uint64_t)16, physical_device_properties.limits.optimalBufferCopyOffsetAlignment);
		case API_TRAIT_SHADER_CHANGE_INVALIDATION:
			return (uint64_t)SHADER_CHANGE_INVALIDATION_INCOMPATIBLE_SETS_PLUS_CASCADE;
		case API_TRAIT_ACCELERATION_STRUCTURE_INSTANCE_SIZE:
			// Partitioned TLASes take write records: callers that write the regular layout themselves step aside.
			return ptlas_capabilities.enabled ? sizeof(VkPartitionedAccelerationStructureWriteInstanceDataNV) : sizeof(VkAccelerationStructureInstanceKHR);
		case API_TRAIT_SHADER_GROUP_HANDLE_SIZE:
			return raytracing_capabilities.shader_group_handle_size;
		case API_TRAIT_SHADER_GROUP_HANDLE_ALIGNMENT:
			return raytracing_capabilities.shader_group_handle_alignment;
		case API_TRAIT_SHADER_GROUP_BASE_ALIGNMENT:
			return raytracing_capabilities.shader_group_base_alignment;
		default:
			return RenderingDeviceDriver::api_trait_get(p_trait);
	}
}

// Which spelling of shader execution reordering the path tracer's shaders use where the device has both: NVIDIA's
// VK_NV_ray_tracing_invocation_reorder unless BERLENGA_PT_SER_EXTENSION=ext (or there is no NV one). Read once.
bool RenderingDeviceDriverVulkan::_ser_prefer_nv(bool p_ext_available) {
	static const String choice = OS::get_singleton()->get_environment("BERLENGA_PT_SER_EXTENSION").strip_edges().to_lower();
	return !(p_ext_available && choice == "ext");
}

bool RenderingDeviceDriverVulkan::has_feature(Features p_feature) {
	switch (p_feature) {
		case SUPPORTS_HALF_FLOAT:
			return !lavapipe_fp16_miscompile && has_feature(SUPPORTS_SHADER_16_BIT_TYPES);
		case SUPPORTS_SHADER_16_BIT_TYPES:
			return shader_capabilities.shader_float16_is_supported && physical_device_features.shaderInt16 && storage_buffer_capabilities.storage_buffer_16_bit_access_is_supported;
		case SUPPORTS_FRAGMENT_SHADER_WITH_ONLY_SIDE_EFFECTS:
			return true;
		case SUPPORTS_BUFFER_DEVICE_ADDRESS:
			return buffer_device_address_support;
		case SUPPORTS_DRAW_INDIRECT_COUNT:
			return draw_indirect_count_support;
		case SUPPORTS_BUFFER_RANGES:
			return true;
		case SUPPORTS_MULTI_DRAW_INDIRECT:
			return physical_device_features.multiDrawIndirect;
		case SUPPORTS_DEPTH_CLAMP:
			return physical_device_features.depthClamp;
		case SUPPORTS_BUFFER_INT64_ATOMICS:
			return buffer_int64_atomics_support;
		case SUPPORTS_RASTER_SETS_IN_COMPUTE:
			return true;
		case SUPPORTS_DRAW_INDIRECT_FIRST_INSTANCE:
			return physical_device_features.drawIndirectFirstInstance;
		case SUPPORTS_STORAGE_IMAGE_WITHOUT_FORMAT:
			return physical_device_features.shaderStorageImageReadWithoutFormat && physical_device_features.shaderStorageImageWriteWithoutFormat;
		case SUPPORTS_PARTIAL_DEPTH_COPIES:
			return true;
		case SUPPORTS_IMAGE_ATOMIC_32_BIT:
#if (defined(MACOS_ENABLED) || defined(APPLE_EMBEDDED_ENABLED))
			// MoltenVK has previously had issues with 32-bit atomics on images.
			return false;
#else
			return true;
#endif
		case SUPPORTS_VULKAN_MEMORY_MODEL:
			return vulkan_memory_model_support && vulkan_memory_model_device_scope_support;
		case SUPPORTS_FRAMEBUFFER_DEPTH_RESOLVE:
			return framebuffer_depth_resolve;
		case SUPPORTS_POINT_SIZE:
			return true;
		case SUPPORTS_RAY_QUERY:
			return acceleration_structure_capabilities.acceleration_structure_support && ray_query_support;
		case SUPPORTS_RAYTRACING_PIPELINE:
			return acceleration_structure_capabilities.acceleration_structure_support && raytracing_capabilities.raytracing_pipeline_support;
		case SUPPORTS_HDR_OUTPUT:
#if defined(WINDOWS_ENABLED)
			// When using a Vulkan swapchain on Windows, some configurations
			// involving integrated GPU hardware do not function correctly
			// with HDR output.
			return false;
#elif defined(APPLE_EMBEDDED_ENABLED)
			// HDR output with Vulkan currently does not function correctly on iOS. (Tested on iPhone 13 Pro, iOS 26.3.1(a))
			return false;
#else
			return context_driver->is_colorspace_supported();
#endif // defined(WINDOWS_ENABLED)
		case SUPPORTS_SHADER_DEVICE_CLOCK:
			return shader_capabilities.shader_device_clock_is_supported;
		case SUPPORTS_VERTEX_PIPELINE_STORES:
			return physical_device_features.vertexPipelineStoresAndAtomics;
		case SUPPORTS_FRAGMENT_PIPELINE_STORES:
			return physical_device_features.fragmentStoresAndAtomics;
		case SUPPORTS_RAYTRACING_INVOCATION_REORDER:
			return raytracing_capabilities.raytracing_pipeline_support && (raytracing_capabilities.invocation_reorder_support || raytracing_capabilities.invocation_reorder_nv_support);
		case SUPPORTS_RAYTRACING_INVOCATION_REORDER_NV:
			return raytracing_capabilities.raytracing_pipeline_support && raytracing_capabilities.invocation_reorder_nv_support && _ser_prefer_nv(raytracing_capabilities.invocation_reorder_support);
		case SUPPORTS_RAYTRACING_LINEAR_SWEPT_SPHERES:
			return raytracing_capabilities.linear_swept_spheres_support;
		case SUPPORTS_COMPUTE_SHADER_DERIVATIVES:
			return shader_capabilities.compute_derivative_quads_is_supported;
		default:
			return false;
	}
}

const RDD::MultiviewCapabilities &RenderingDeviceDriverVulkan::get_multiview_capabilities() {
	return multiview_capabilities;
}

const RDD::FragmentShadingRateCapabilities &RenderingDeviceDriverVulkan::get_fragment_shading_rate_capabilities() {
	return fsr_capabilities;
}

const RDD::FragmentDensityMapCapabilities &RenderingDeviceDriverVulkan::get_fragment_density_map_capabilities() {
	return fdm_capabilities;
}

String RenderingDeviceDriverVulkan::get_api_name() const {
	return "Vulkan";
}

String RenderingDeviceDriverVulkan::get_api_version() const {
	uint32_t api_version = physical_device_properties.apiVersion;
	return vformat("%d.%d.%d", VK_API_VERSION_MAJOR(api_version), VK_API_VERSION_MINOR(api_version), VK_API_VERSION_PATCH(api_version));
}

String RenderingDeviceDriverVulkan::get_pipeline_cache_uuid() const {
	return pipeline_cache_id;
}

const RDD::Capabilities &RenderingDeviceDriverVulkan::get_capabilities() const {
	return device_capabilities;
}

const RenderingShaderContainerFormat &RenderingDeviceDriverVulkan::get_shader_container_format() const {
	return shader_container_format;
}

bool RenderingDeviceDriverVulkan::is_composite_alpha_supported(CommandQueueID p_queue) const {
	if (has_comp_alpha.has((uint64_t)p_queue.id)) {
		return has_comp_alpha[(uint64_t)p_queue.id];
	}
	return false;
}

RenderingDeviceDriver::DriverWorkarounds RenderingDeviceDriverVulkan::get_driver_workarounds() const {
	return driver_workarounds;
}

/******************/

RenderingDeviceDriverVulkan::RenderingDeviceDriverVulkan(RenderingContextDriverVulkan *p_context_driver) {
	DEV_ASSERT(p_context_driver != nullptr);

	context_driver = p_context_driver;
	max_descriptor_sets_per_pool = GLOBAL_GET("rendering/rendering_device/vulkan/max_descriptors_per_pool");
}

RenderingDeviceDriverVulkan::~RenderingDeviceDriverVulkan() {
#if defined(STREAMLINE_ENABLED)
	if (is_main_device && Streamline::get_singleton()) {
		Streamline::get_singleton()->emit_marker(STREAMLINE_MARKER_BEFORE_DEVICE_DESTROY);
	}
#endif
	Aftermath::get_singleton()->emit_marker(AFTERMATH_MARKER_BEFORE_DEVICE_DESTROY);

#if defined(DEBUG_ENABLED) || defined(DEV_ENABLED)
	if (breadcrumb_buffer != BufferID()) {
		buffer_free(breadcrumb_buffer);
	}
#endif
	if (lavapipe_count_ones) {
		buffer_free(lavapipe_count_ones);
	}

	_shared_buffer_pools_finalize();
	for (HashMap<uint32_t, VmaPool> &pools : memory_pools) {
		for (const KeyValue<uint32_t, VmaPool> &E : pools) {
			vmaDestroyPool(allocator, E.value);
		}
		pools.clear();
	}
	vmaDestroyAllocator(allocator);

	// Destroy linearly allocated descriptor pools.
	for (KeyValue<int, DescriptorSetPools> &pool_map : linear_descriptor_set_pools) {
		for (KeyValue<DescriptorSetPoolKey, HashMap<VkDescriptorPool, uint32_t>> pools : pool_map.value) {
			for (KeyValue<VkDescriptorPool, uint32_t> descriptor_pool : pools.value) {
				vkDestroyDescriptorPool(vk_device, descriptor_pool.key, VKC::get_allocation_callbacks(VK_OBJECT_TYPE_DESCRIPTOR_POOL));
			}
		}
	}

	if (vk_device != VK_NULL_HANDLE) {
		vkDestroyDevice(vk_device, VKC::get_allocation_callbacks(VK_OBJECT_TYPE_DEVICE));
	}
}
