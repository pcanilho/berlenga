/**************************************************************************/
/*  rendering_device_driver_vulkan.h                                      */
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

#include "core/templates/hash_map.h"
#include "core/templates/paged_allocator.h"
#include "core/templates/rb_map.h"
#include "core/templates/safe_refcount.h"
#include "drivers/vulkan/rendering_context_driver_vulkan.h"
#include "drivers/vulkan/rendering_shader_container_vulkan.h"
#include "servers/rendering/pipeline_cache_store.h"
#include "servers/rendering/rendering_device_driver.h"
#include "servers/rendering/spirv_constant_bits.h"

#ifdef DEBUG_ENABLED
#ifndef _MSC_VER
#define _DEBUG
#endif
#endif
#include <thirdparty/re-spirv/re-spirv.h>
#include <thirdparty/vulkan/vk_mem_alloc.h>

#include <drivers/vulkan/godot_vulkan.h>

#include <memory>

class FileAccess;

// Design principles:
// - Vulkan structs are zero-initialized and fields not requiring a non-zero value are omitted (except in cases where expresivity reasons apply).
class RenderingDeviceDriverVulkan : public RenderingDeviceDriver {
	/*****************/
	/**** GENERIC ****/
	/*****************/

	struct CommandQueue;
	struct SwapChain;
	struct CommandBufferInfo;
	struct RenderPassInfo;
	struct Framebuffer;

	struct Queue {
		VkQueue queue = VK_NULL_HANDLE;
		uint32_t virtual_count = 0;
		BinaryMutex submit_mutex;
	};

	struct SubgroupCapabilities {
		uint32_t size = 0;
		uint32_t min_size = 0;
		uint32_t max_size = 0;
		VkShaderStageFlags supported_stages = 0;
		VkSubgroupFeatureFlags supported_operations = 0;
		VkBool32 quad_operations_in_all_stages = false;
		bool size_control_is_supported = false;

		uint32_t supported_stages_flags_rd() const;
		String supported_stages_desc() const;
		uint32_t supported_operations_flags_rd() const;
		String supported_operations_desc() const;
	};

	struct ShaderCapabilities {
		bool shader_float16_is_supported = false;
		bool shader_int8_is_supported = false;
		bool shader_device_clock_is_supported = false;
		bool compute_derivative_quads_is_supported = false; // VK_KHR_ or VK_NV_compute_shader_derivatives.
		bool compute_derivatives_khr = false; // The KHR extension is the one enabled (SPIR-V says SPV_KHR_...).
	};

	struct StorageBufferCapabilities {
		bool storage_buffer_16_bit_access_is_supported = false;
		bool uniform_and_storage_buffer_16_bit_access_is_supported = false;
		bool storage_push_constant_16_is_supported = false;
		bool storage_input_output_16 = false;
	};

	struct AccelerationStructureCapabilities {
		bool acceleration_structure_support = false;
		uint32_t min_acceleration_structure_scratch_offset_alignment = 0;
	};

	struct RaytracingCapabilities {
		bool raytracing_pipeline_support = false;
		uint32_t shader_group_handle_size = 0;
		uint32_t shader_group_handle_alignment = 0;
		uint32_t shader_group_handle_size_aligned = 0;
		uint32_t shader_group_base_alignment = 0;
		bool validation = false;
		bool invocation_reorder_support = false; // VK_EXT_ray_tracing_invocation_reorder (shader execution reordering).
		bool invocation_reorder_nv_support = false; // VK_NV_ray_tracing_invocation_reorder (the same, NVIDIA's spelling).
		bool linear_swept_spheres_support = false; // VK_NV_ray_tracing_linear_swept_spheres with VK_KHR_maintenance5.
	};

	struct DescriptorIndexingCapabilities {
		bool shader_sampled_image_array_non_uniform_indexing = false;
		bool descriptor_binding_partially_bound = false;
		bool descriptor_binding_variable_descriptor_count = false;
		bool runtime_descriptor_array = false;
	};

	struct DeviceFunctions {
		PFN_vkCreateSwapchainKHR CreateSwapchainKHR = nullptr;
		PFN_vkDestroySwapchainKHR DestroySwapchainKHR = nullptr;
		PFN_vkGetSwapchainImagesKHR GetSwapchainImagesKHR = nullptr;
		PFN_vkAcquireNextImageKHR AcquireNextImageKHR = nullptr;
		PFN_vkQueuePresentKHR QueuePresentKHR = nullptr;
		PFN_vkCreateRenderPass2KHR CreateRenderPass2KHR = nullptr;
		PFN_vkCmdEndRenderPass2KHR EndRenderPass2KHR = nullptr;

		// Debug marker extensions.
		PFN_vkCmdDebugMarkerBeginEXT CmdDebugMarkerBeginEXT = nullptr;
		PFN_vkCmdDebugMarkerEndEXT CmdDebugMarkerEndEXT = nullptr;
		PFN_vkCmdDebugMarkerInsertEXT CmdDebugMarkerInsertEXT = nullptr;
		PFN_vkDebugMarkerSetObjectNameEXT DebugMarkerSetObjectNameEXT = nullptr;

		// Debug device fault.
		PFN_vkGetDeviceFaultInfoEXT GetDeviceFaultInfoEXT = nullptr;

		// Raytracing extensions.
		PFN_vkCreateAccelerationStructureKHR CreateAccelerationStructureKHR = nullptr;
		PFN_vkDestroyAccelerationStructureKHR DestroyAccelerationStructureKHR = nullptr;
		PFN_vkGetAccelerationStructureBuildSizesKHR GetAccelerationStructureBuildSizesKHR = nullptr;
		PFN_vkCmdBuildAccelerationStructuresKHR CmdBuildAccelerationStructuresKHR = nullptr;
		PFN_vkCmdCopyAccelerationStructureKHR CmdCopyAccelerationStructureKHR = nullptr;
		PFN_vkCmdWriteAccelerationStructuresPropertiesKHR CmdWriteAccelerationStructuresPropertiesKHR = nullptr;
		PFN_vkCreateRayTracingPipelinesKHR CreateRaytracingPipelinesKHR = nullptr;
		PFN_vkGetRayTracingShaderGroupHandlesKHR GetRayTracingShaderGroupHandlesKHR = nullptr;
		PFN_vkCmdTraceRaysKHR CmdTraceRaysKHR = nullptr;
		PFN_vkGetRayTracingShaderGroupStackSizeKHR GetRayTracingShaderGroupStackSizeKHR = nullptr;

		// Mesh shading (VK_EXT_mesh_shader). Loaded per device like the other extension commands: a static MoltenVK
		// (macOS, iOS) does not export them, so a direct call fails to link there.
		PFN_vkCmdDrawMeshTasksEXT CmdDrawMeshTasksEXT = nullptr;
		PFN_vkCmdDrawMeshTasksIndirectEXT CmdDrawMeshTasksIndirectEXT = nullptr;
		PFN_vkCmdDrawMeshTasksIndirectCountEXT CmdDrawMeshTasksIndirectCountEXT = nullptr;

		// BERLENGA_PIPELINE_STATS: the driver's own per-executable statistics (VK_KHR_pipeline_executable_properties).
		PFN_vkGetPipelineExecutablePropertiesKHR GetPipelineExecutablePropertiesKHR = nullptr;
		PFN_vkGetPipelineExecutableStatisticsKHR GetPipelineExecutableStatisticsKHR = nullptr;
	};
	// BERLENGA_PIPELINE_STATS (environment, read at startup): print the driver's statistics for every ray tracing and
	// compute pipeline it creates (registers, spills, ... as the driver names them) and each RT group's stack size.
	bool pipeline_stats_enabled = false;
	void _pipeline_stats_dump(VkPipeline p_pipeline, const String &p_kind, const VkRayTracingShaderGroupCreateInfoKHR *p_groups, uint32_t p_group_count);
	String _pipeline_stats_shaders_label(VectorView<PipelineShader> p_shaders);
	// Debug marker extensions.
	VkDebugReportObjectTypeEXT _convert_to_debug_report_objectType(VkObjectType p_object_type);

	VkDevice vk_device = VK_NULL_HANDLE;
	RenderingContextDriverVulkan *context_driver = nullptr;
	RTValidationTracker *rt_validation_tracker = nullptr;
	RenderingContextDriver::Device context_device = {};
	uint32_t frame_count = 1;
	VkPhysicalDevice physical_device = VK_NULL_HANDLE;
	VkPhysicalDeviceProperties physical_device_properties = {};
	VkPhysicalDeviceFeatures physical_device_features = {};
	VkPhysicalDeviceFeatures requested_device_features = {};
	HashMap<CharString, bool> requested_device_extensions;
	HashSet<CharString> enabled_device_extension_names;
	TightLocalVector<TightLocalVector<Queue>> queue_families;
	TightLocalVector<VkQueueFamilyProperties> queue_family_properties;
	RDD::Capabilities device_capabilities;
	SubgroupCapabilities subgroup_capabilities;
	MultiviewCapabilities multiview_capabilities;
	FragmentShadingRateCapabilities fsr_capabilities;
	FragmentDensityMapCapabilities fdm_capabilities;
	ShaderCapabilities shader_capabilities;
	StorageBufferCapabilities storage_buffer_capabilities;
	RenderingShaderContainerFormatVulkan shader_container_format;
	bool buffer_device_address_support = false;
	bool draw_indirect_count_support = false;
	bool buffer_int64_atomics_support = false;
	// Mesa lavapipe (up to at least 25.2 and main, Dec 2026): handle_draw_indirect() in lvp_execute.c never clears the
	// count buffer the previous vkCmdDraw*IndirectCount left in its pipe_draw_indirect_info, so a plain indirect draw
	// after a count draw in the same command buffer draws min(that stale count, drawCount) times: none when it is 0.
	// Plain indirect draws there go through the count path with a count that never limits (lavapipe_count_ones).
	bool lavapipe_stale_indirect_count = false;
	// Mesa lavapipe 25.2 (LLVM 20) miscompiles the Mobile scene shader's half-precision variant: a StandardMaterial3D
	// lit by the Burley diffuse and Schlick-GGX lobes loses its direct light (dark and flat) once the shader also holds a
	// discard and a third texture fetch, while the same shader built with 32-bit floats, or without either of those, is
	// lit correctly. Half floats are reported missing there, so Mobile builds its FP32 variants (what Forward+ uses).
	// BERLENGA_LAVAPIPE_FP16=1 keeps them on, to recheck a newer Mesa.
	bool lavapipe_fp16_miscompile = false;
	// MoltenVK 1.4.0 and later translate SPIR-V for MSL 3.2 whenever the OS offers it, and SPIRV-Cross then writes a
	// memory barrier with no execution scope (GLSL memoryBarrier*(), groupMemoryBarrier()) as atomic_thread_fence and a
	// Coherent variable as coherent(device) / memory_coherence_device. The MSL specification (3.2, sections 6.16.3 and 2.9)
	// gives both to Apple silicon only: on Intel and AMD Macs the Metal compiler stops with "AIR builtin function was
	// called but no definition was found" and every compute pipeline with such a barrier fails. On those GPUs the SPIR-V is
	// rewritten to what SPIRV-Cross emitted before MSL 3.2 (_spirv_lower_msl32_memory_ops()).
	// BERLENGA_MVK_KEEP_MSL32_FENCES=1 keeps the SPIR-V as it is, to recheck a newer MoltenVK.
	bool moltenvk_msl32_fences_unsupported = false;
	BufferID lavapipe_count_ones;
	bool vulkan_memory_model_support = false;
	bool vulkan_memory_model_device_scope_support = false;
	AccelerationStructureCapabilities acceleration_structure_capabilities;
	OpacityMicromapCapabilities opacity_micromap_capabilities;
	ClusterAccelerationStructureCapabilities cluster_capabilities;
	uint64_t cluster_dry_run_stand_in = 0; // BERLENGA_CLUSTER_DRY_RUN: a real BLAS, held by instances of cluster BLASes.
	MeshShaderCapabilities mesh_shader_capabilities;
	PartitionedTLASCapabilities ptlas_capabilities;
	// LIMIT_CONCURRENT_INVOCATIONS: from VK_NV_shader_sm_builtins or VK_AMD_shader_core_properties, 0 when neither.
	uint64_t concurrent_invocations = 0;
	bool ray_query_support = false;
	RaytracingCapabilities raytracing_capabilities;
	DescriptorIndexingCapabilities descriptor_indexing_capabilities;
	bool pipeline_cache_control_support = false;
	bool device_fault_support = false;
	bool memory_budget_support = false;
	bool memory_priority_support = false;
	bool pageable_memory_support = false;
	bool device_fault_vendor_binary_support = false;
	bool framebuffer_depth_resolve = false;
	VkResolveModeFlagBits depth_resolve_mode = VK_RESOLVE_MODE_SAMPLE_ZERO_BIT;
	VkResolveModeFlagBits depth_resolve_stencil_mode = VK_RESOLVE_MODE_NONE;
#if defined(VK_TRACK_DEVICE_MEMORY)
	bool device_memory_report_support = false;
#endif
#if defined(SWAPPY_FRAME_PACING_ENABLED)
	// Swappy frame pacer for Android.
	bool swappy_frame_pacer_enable = false;
	uint8_t swappy_mode = 2; // See default value for display/window/frame_pacing/android/swappy_mode.
#endif
	DeviceFunctions device_functions;

	struct PendingFlushes {
		LocalVector<VmaAllocation> allocations;
		LocalVector<VkDeviceSize> offsets;
		LocalVector<VkDeviceSize> sizes;
	};

	PendingFlushes pending_flushes;

	struct PipelineStatistics {
		Ref<FileAccess> file_access;
		Mutex file_access_mutex;
	};

	PipelineStatistics pipeline_statistics;
	DriverWorkarounds driver_workarounds;

	void _register_requested_device_extension(const CharString &p_extension_name, bool p_required);
	Error _initialize_device_extensions();
	void _check_driver_workarounds(const VkPhysicalDeviceProperties &p_device_properties, const VkPhysicalDeviceDriverPropertiesKHR *p_driver_properties);
	void _get_device_properties();
	Error _check_device_features();
	Error _check_device_capabilities();
	void _choose_vrs_capabilities();
	Error _add_queue_create_info(LocalVector<VkDeviceQueueCreateInfo> &r_queue_create_info);
	Error _initialize_device(const LocalVector<VkDeviceQueueCreateInfo> &p_queue_create_info);
	Error _initialize_allocator();
	Error _initialize_pipeline_cache();
	VkResult _create_render_pass(VkDevice p_device, const VkRenderPassCreateInfo2 *p_create_info, const VkAllocationCallbacks *p_allocator, VkRenderPass *p_render_pass);
	bool _release_image_semaphore(CommandQueue *p_command_queue, uint32_t p_semaphore_index, bool p_release_on_swap_chain);
	bool _recreate_image_semaphore(CommandQueue *p_command_queue, uint32_t p_semaphore_index, bool p_release_on_swap_chain);
	void _set_object_name(VkObjectType p_object_type, uint64_t p_object_handle, String p_object_name);

public:
	Error initialize(uint32_t p_device_index, uint32_t p_frame_count) override final;

private:
	/****************/
	/**** MEMORY ****/
	/****************/

	VmaAllocator allocator = nullptr;
	enum MemoryPool {
		MEMORY_POOL_SMALL,
		MEMORY_POOL_MEDIUM,
		// Acceleration structures built to be compacted keep their full-size storage only until the compacted copy lands
		// (NVIDIA RTXMU: build and compacted results apart). In blocks of their own, the holes they leave never split the
		// blocks long-lived buffers and compacted structures live in.
		MEMORY_POOL_AS_BUILD,
		// When video memory runs short, the system moves the blocks of the lowest priority out first. Acceleration
		// structures, opacity micromaps and scratch memory (BUFFER_USAGE_KEEP_RESIDENT_BIT) go last: builds read and write
		// them so often that one frame's builds with memory short took over 2 s, about what Windows takes for a hang. A
		// priority belongs to a whole block, so they get blocks of their own. Only with memory_priority_support.
		MEMORY_POOL_KEEP_RESIDENT,
		MEMORY_POOL_MAX,
	};
	HashMap<uint32_t, VmaPool> memory_pools[MEMORY_POOL_MAX]; // By memory type.
	VmaPool _find_or_create_memory_pool(MemoryPool p_pool, uint32_t p_mem_type_index);
	bool memory_by_size = true; // rendering/rendering_device/vulkan/memory_by_size
	bool _can_have_own_memory();
	BufferID _buffer_create(uint64_t p_size, BitField<BufferUsageBits> p_usage, MemoryAllocationType p_allocation_type, uint64_t p_frames_drawn, bool p_as_build_pool);

private:
#if defined(DEBUG_ENABLED) || defined(DEV_ENABLED)
	// It's a circular buffer.
	BufferID breadcrumb_buffer;
	uint32_t breadcrumb_offset = 0u;
	uint32_t breadcrumb_id = 0u;
	// The GPU label (--gpu-markers) each breadcrumb slot was written for, printed on a device loss: the passes
	// that have no breadcrumb of their own (compute and ray tracing lists) are then named by their labels.
	LocalVector<CharString> breadcrumb_labels;
	// The render graph may record several command buffers at once (parallel recording): slots are taken under it.
	Mutex breadcrumb_write_mutex;
	void _insert_breadcrumb(CommandBufferID p_cmd_buffer, uint32_t p_data, const char *p_label);
	// Pipelines named for the breadcrumbs (by their shaders, with --gpu-markers): a bind writes one with the name.
	Mutex breadcrumb_pipeline_names_mutex;
	HashMap<uint64_t, CharString> breadcrumb_pipeline_names;
	void _breadcrumb_name_pipeline(uint64_t p_pipeline, const String &p_name);
	void _breadcrumb_pipeline_bind(CommandBufferID p_cmd_buffer, uint64_t p_pipeline);
#endif

public:
	/*****************/
	/**** BUFFERS ****/
	/*****************/
	struct SharedBuffer;

	struct BufferInfo {
		VkBuffer vk_buffer = VK_NULL_HANDLE;
		uint64_t offset = 0; // Where the buffer starts in vk_buffer: not 0 only for a range of a shared buffer or of another one.
		struct {
			VmaAllocation handle = nullptr;
			uint64_t size = UINT64_MAX;
		} allocation;
		uint64_t size = 0;
		VkDeviceAddress device_address = 0; // 0 unless created with BUFFER_USAGE_DEVICE_ADDRESS_BIT.
		VkBufferView vk_view = VK_NULL_HANDLE; // For texel buffers.
		// If dynamic buffer, then its range is [0; RenderingDeviceDriverVulkan::frame_count)
		// else it's UINT32_MAX.
		uint32_t frame_idx = UINT32_MAX;
		SharedBuffer *shared = nullptr; // The shared buffer this one is a range of (allocation.handle is null then).
		VmaVirtualAllocation shared_range = VK_NULL_HANDLE;
		bool part = false; // buffer_create_range(): vk_buffer belongs to another buffer, which outlives this one.

		bool is_dynamic() const { return frame_idx != UINT32_MAX; }
	};

#ifdef DEBUG_ENABLED
	// The buffers shaders can read by address, and the last ones freed: a lost device's report (on_device_lost()) and
	// the path tracer's address check (BERLENGA_PT_CHECK_ADDRESSES) name the buffer behind an address with them.
	struct AddressedBuffer {
		uint64_t address = 0;
		uint64_t size = 0;
		uint64_t created_frame = 0;
		uint64_t freed_frame = 0;
		String name;
	};
	static constexpr uint32_t FREED_BUFFERS_KEPT = 16384;
	mutable Mutex addressed_buffers_mutex;
	RBMap<uint64_t, AddressedBuffer> addressed_buffers; // Live, by address.
	LocalVector<AddressedBuffer> freed_buffers; // A ring of the last FREED_BUFFERS_KEPT.
	uint64_t freed_buffer_count = 0;
	uint64_t addressed_buffers_frame = 0;
	void _addressed_buffer_add(uint64_t p_address, uint64_t p_size);
#endif

	// Small device-local buffers are ranges of a few larger ones (docs/ideas/shared-small-buffers.md): tens of thousands
	// of long-lived small allocations would otherwise keep every memory block of the allocator from emptying, and each
	// would cost a VkBuffer and an allocation of its own. Nothing above the driver sees the difference.
	static constexpr uint64_t SHARED_BUFFER_RANGE_MAX_SIZE = 64 * 1024;
	static constexpr uint64_t SHARED_BUFFER_MIN_SIZE = 256 * 1024;
	static constexpr uint64_t SHARED_BUFFER_MAX_SIZE = 4 * 1024 * 1024;

	struct SharedBufferPool;

	struct SharedBuffer {
		SharedBufferPool *pool = nullptr;
		BufferInfo *buffer = nullptr; // Holds the memory.
		VmaVirtualBlock ranges = VK_NULL_HANDLE;
		uint64_t used = 0;
		uint64_t refused_size = UINT64_MAX; // The smallest request that found no room since a range was last freed.
	};

	struct SharedBufferPool {
		LocalVector<SharedBuffer *> buffers; // First fit, so the later ones empty.
		uint64_t size = 0;
	};

	BinaryMutex shared_buffers_mutex; // Buffers are created on loading threads too.
	HashMap<uint32_t, SharedBufferPool *> shared_buffer_pools; // By usage flags.
	uint64_t shared_buffers_size = 0;
	uint64_t shared_buffers_used = 0;
	uint32_t shared_buffers_count = 0;
	uint32_t shared_buffers_range_count = 0;

	// Barriers and clears of "the whole buffer" end where the range does, not where the shared buffer does.
	static uint64_t _buffer_range_size(const BufferInfo *p_buf_info, uint64_t p_offset, uint64_t p_size) {
		return p_buf_info->shared != nullptr && p_size == BUFFER_WHOLE_SIZE ? p_buf_info->size - p_offset : p_size;
	}
	static bool _buffer_can_share(uint64_t p_size, BitField<BufferUsageBits> p_usage, MemoryAllocationType p_allocation_type);
	BufferID _shared_buffer_range_create(uint64_t p_size, BitField<BufferUsageBits> p_usage, uint64_t p_alignment);
	void _shared_buffer_range_free(BufferInfo *p_buf_info);
	void _shared_buffer_destroy(SharedBuffer *p_shared);
	void _shared_buffer_pools_finalize();

	struct BufferDynamicInfo : BufferInfo {
		uint8_t *persistent_ptr = nullptr;
#ifdef DEBUG_ENABLED
		// For tracking that a persistent buffer isn't mapped twice in the same frame.
		uint64_t last_frame_mapped = 0;
#endif
	};

	virtual BufferID buffer_create(uint64_t p_size, BitField<BufferUsageBits> p_usage, MemoryAllocationType p_allocation_type, uint64_t p_frames_drawn) override final;
	virtual void buffer_set_sharing_queue_families(VectorView<CommandQueueFamilyID> p_families) override final;
	virtual void texture_set_sharing_queue_families(VectorView<CommandQueueFamilyID> p_families) override final;
	LocalVector<uint32_t> buffer_sharing_queue_family_indices; // Two or more: buffers are created CONCURRENT.
	LocalVector<uint32_t> texture_sharing_queue_family_indices; // Two or more: images are created CONCURRENT.
	virtual bool buffer_set_texel_format(BufferID p_buffer, DataFormat p_format) override final;
	virtual void buffer_free(BufferID p_buffer) override final;
	virtual BufferID buffer_create_range(BufferID p_buffer, uint64_t p_offset, uint64_t p_size) override final;
	virtual uint64_t buffer_get_allocation_size(BufferID p_buffer) override final;
	virtual String buffer_describe_device_address(uint64_t p_address) const override final;
	virtual uint8_t *buffer_map(BufferID p_buffer) override final;
	virtual void buffer_unmap(BufferID p_buffer) override final;
	virtual uint8_t *buffer_persistent_map_advance(BufferID p_buffer, uint64_t p_frames_drawn) override final;
	virtual uint64_t buffer_get_dynamic_offsets(Span<BufferID> p_buffers) override final;
	virtual void buffer_flush(BufferID p_buffer) override final;
	virtual uint64_t buffer_get_device_address(BufferID p_buffer) override final;

	/*****************/
	/**** TEXTURE ****/
	/*****************/

	struct TextureInfo {
		VkImage vk_image = VK_NULL_HANDLE;
		VkImageView vk_view = VK_NULL_HANDLE;
		DataFormat rd_format = DATA_FORMAT_MAX;
		VkImageCreateInfo vk_create_info = {};
		VkImageViewCreateInfo vk_view_create_info = {};
		struct {
			VmaAllocation handle = nullptr;
			VmaAllocationInfo info = {};
		} allocation; // All 0/null if just a view.
		bool is_subsampled = false;
#ifdef DEBUG_ENABLED
		bool created_from_extension = false;
		bool transient = false;
#endif
	};

	VkSampleCountFlagBits _ensure_supported_sample_count(TextureSamples p_requested_sample_count);

public:
	virtual TextureID texture_create(const TextureFormat &p_format, const TextureView &p_view) override final;
	virtual TextureID texture_create_from_extension(uint64_t p_native_texture, TextureType p_type, DataFormat p_format, uint32_t p_array_layers, bool p_depth_stencil, uint32_t p_mipmaps) override final;
	virtual TextureID texture_create_shared(TextureID p_original_texture, const TextureView &p_view) override final;
	virtual TextureID texture_create_shared_from_slice(TextureID p_original_texture, const TextureView &p_view, TextureSliceType p_slice_type, uint32_t p_layer, uint32_t p_layers, uint32_t p_mipmap, uint32_t p_mipmaps) override final;
	virtual void texture_free(TextureID p_texture) override final;
	virtual uint64_t texture_get_allocation_size(TextureID p_texture) override final;
	virtual void texture_get_copyable_layout(TextureID p_texture, const TextureSubresource &p_subresource, TextureCopyableLayout *r_layout) override final;
	virtual Vector<uint8_t> texture_get_data(TextureID p_texture, uint32_t p_layer) override final;
	virtual BitField<TextureUsageBits> texture_get_usages_supported_by_format(DataFormat p_format, bool p_cpu_readable) override final;
	virtual bool texture_can_make_shared_with_format(TextureID p_texture, DataFormat p_format, bool &r_raw_reinterpretation) override final;

	/*****************/
	/**** SAMPLER ****/
	/*****************/
public:
	virtual SamplerID sampler_create(const SamplerState &p_state) final override;
	virtual void sampler_free(SamplerID p_sampler) final override;
	virtual bool sampler_is_format_supported_for_filter(DataFormat p_format, SamplerFilter p_filter) override final;

	/**********************/
	/**** VERTEX ARRAY ****/
	/**********************/
private:
	struct VertexFormatInfo {
		TightLocalVector<VkVertexInputBindingDescription> vk_bindings;
		TightLocalVector<VkVertexInputAttributeDescription> vk_attributes;
		VkPipelineVertexInputStateCreateInfo vk_create_info = {};
	};

public:
	virtual VertexFormatID vertex_format_create(Span<VertexAttribute> p_vertex_attribs, const VertexAttributeBindingsMap &p_vertex_bindings) override final;
	virtual void vertex_format_free(VertexFormatID p_vertex_format) override final;

	/******************/
	/**** BARRIERS ****/
	/******************/

	virtual void command_pipeline_barrier(
			CommandBufferID p_cmd_buffer,
			BitField<PipelineStageBits> p_src_stages,
			BitField<PipelineStageBits> p_dst_stages,
			VectorView<MemoryAccessBarrier> p_memory_barriers,
			VectorView<BufferBarrier> p_buffer_barriers,
			VectorView<TextureBarrier> p_texture_barriers,
			VectorView<AccelerationStructureBarrier> p_acceleration_structure_barriers) override final;

	/****************/
	/**** FENCES ****/
	/****************/

private:
	struct Fence {
		VkFence vk_fence = VK_NULL_HANDLE;
		CommandQueue *queue_signaled_from = nullptr;
	};

public:
	virtual FenceID fence_create() override final;
	virtual Error fence_wait(FenceID p_fence) override final;
	virtual void fence_free(FenceID p_fence) override final;

	/********************/
	/**** SEMAPHORES ****/
	/********************/

	virtual SemaphoreID semaphore_create() override final;
	virtual void semaphore_free(SemaphoreID p_semaphore) override final;

	/******************/
	/**** COMMANDS ****/
	/******************/

	// ----- QUEUE FAMILY -----

	virtual CommandQueueFamilyID command_queue_family_get(BitField<CommandQueueFamilyBits> p_cmd_queue_family_bits, RenderingContextDriver::SurfaceID p_surface = 0) override final;

	// ----- QUEUE -----
private:
	struct CommandQueue {
		LocalVector<VkSemaphore> image_semaphores;
		LocalVector<SwapChain *> image_semaphores_swap_chains;
		LocalVector<uint32_t> pending_semaphores_for_execute;
		LocalVector<uint32_t> pending_semaphores_for_fence;
		LocalVector<uint32_t> free_image_semaphores;
		LocalVector<Pair<Fence *, uint32_t>> image_semaphores_for_fences;
		uint32_t queue_family = 0;
		uint32_t queue_index = 0;
	};

public:
	virtual CommandQueueID command_queue_create(CommandQueueFamilyID p_cmd_queue_family, bool p_identify_as_main_queue = false) override final;
	virtual uint32_t command_queue_family_get_hardware_queue_count(CommandQueueFamilyID p_cmd_queue_family) override final;
	virtual Error command_queue_execute_and_present(CommandQueueID p_cmd_queue, VectorView<SemaphoreID> p_wait_semaphores, VectorView<CommandBufferID> p_cmd_buffers, VectorView<SemaphoreID> p_cmd_semaphores, FenceID p_cmd_fence, VectorView<SwapChainID> p_swap_chains) override final;
	virtual void command_queue_free(CommandQueueID p_cmd_queue) override final;

private:
	// ----- POOL -----

	struct CommandPool {
		VkCommandPool vk_command_pool = VK_NULL_HANDLE;
		CommandBufferType buffer_type = COMMAND_BUFFER_TYPE_PRIMARY;
		LocalVector<CommandBufferInfo *> command_buffers_created;
	};

public:
	virtual CommandPoolID command_pool_create(CommandQueueFamilyID p_cmd_queue_family, CommandBufferType p_cmd_buffer_type) override final;
	virtual bool command_pool_reset(CommandPoolID p_cmd_pool) override final;
	virtual void command_pool_free(CommandPoolID p_cmd_pool) override final;

private:
	// ----- BUFFER -----

	struct CommandBufferInfo {
		VkCommandBuffer vk_command_buffer = VK_NULL_HANDLE;
		Framebuffer *active_framebuffer = nullptr;
		RenderPassInfo *active_render_pass = nullptr;
	};

public:
	virtual CommandBufferID command_buffer_create(CommandPoolID p_cmd_pool) override final;
	virtual bool command_buffer_begin(CommandBufferID p_cmd_buffer) override final;
	virtual bool command_buffer_begin_secondary(CommandBufferID p_cmd_buffer, RenderPassID p_render_pass, uint32_t p_subpass, FramebufferID p_framebuffer) override final;
	virtual void command_buffer_end(CommandBufferID p_cmd_buffer) override final;
	virtual void command_buffer_execute_secondary(CommandBufferID p_cmd_buffer, VectorView<CommandBufferID> p_secondary_cmd_buffers) override final;

	/********************/
	/**** SWAP CHAIN ****/
	/********************/

private:
	struct SwapChain {
		VkSwapchainKHR vk_swapchain = VK_NULL_HANDLE;
		RenderingContextDriver::SurfaceID surface = RenderingContextDriver::SurfaceID();
		VkFormat format = VK_FORMAT_UNDEFINED;
		VkColorSpaceKHR color_space = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
		RDD::ColorSpace rdd_color_space = RDD::COLOR_SPACE_REC709_NONLINEAR_SRGB;
		TightLocalVector<VkImage> images;
		TightLocalVector<VkImageView> image_views;
		TightLocalVector<VkSemaphore> present_semaphores;
		TightLocalVector<FramebufferID> framebuffers;
		LocalVector<CommandQueue *> command_queues_acquired;
		LocalVector<uint32_t> command_queues_acquired_semaphores;
		RenderPassID render_pass;
		int pre_transform_rotation_degrees = 0;
		// The size the swap chain's images were created with, which can lag the surface's size
		// while the window is being resized from another thread.
		Size2i extent;
		uint32_t image_index = 0;
#ifdef ANDROID_ENABLED
		uint64_t refresh_duration = 0;
		bool swappy_paced = false;
#endif
	};

	bool _determine_swap_chain_format(RenderingContextDriver::SurfaceID p_surface, VkFormat &r_format, VkColorSpaceKHR &r_color_space, RDD::ColorSpace &r_rdd_color_space);
	void _swap_chain_release(SwapChain *p_swap_chain);
#ifdef SWAPPY_FRAME_PACING_ENABLED
	void _swappy_update_rate(const SwapChain *p_swap_chain);
#endif

public:
	virtual SwapChainID swap_chain_create(RenderingContextDriver::SurfaceID p_surface) override final;
	virtual Error swap_chain_resize(CommandQueueID p_cmd_queue, SwapChainID p_swap_chain, uint32_t p_desired_framebuffer_count) override final;
	virtual FramebufferID swap_chain_acquire_framebuffer(CommandQueueID p_cmd_queue, SwapChainID p_swap_chain, bool &r_resize_required) override final;
	virtual RenderPassID swap_chain_get_render_pass(SwapChainID p_swap_chain) override final;
	virtual int swap_chain_get_pre_rotation_degrees(SwapChainID p_swap_chain) override final;
	virtual Size2i swap_chain_get_extent(SwapChainID p_swap_chain) override final;
	virtual DataFormat swap_chain_get_format(SwapChainID p_swap_chain) override final;
	virtual ColorSpace swap_chain_get_color_space(SwapChainID p_swap_chain) override final;
	virtual bool swap_chain_get_hdr_output_supported(SwapChainID p_swap_chain) override final;
	virtual void swap_chain_set_max_fps(SwapChainID p_swap_chain, int p_max_fps) override final;
	virtual void swap_chain_free(SwapChainID p_swap_chain) override final;

private:
	/*********************/
	/**** FRAMEBUFFER ****/
	/*********************/

	struct Framebuffer {
		VkFramebuffer vk_framebuffer = VK_NULL_HANDLE;

		// Only filled in if the framebuffer uses a fragment density map with offsets. Unused otherwise.
		uint32_t fragment_density_map_offsets_layers = 0;

		// Only filled in by a framebuffer created by a swap chain. Unused otherwise.
		VkImage swap_chain_image = VK_NULL_HANDLE;
		VkImageSubresourceRange swap_chain_image_subresource_range = {};
		bool swap_chain_acquired = false;
	};

public:
	virtual FramebufferID framebuffer_create(RenderPassID p_render_pass, VectorView<TextureID> p_attachments, uint32_t p_width, uint32_t p_height) override final;
	virtual void framebuffer_free(FramebufferID p_framebuffer) override final;

	/****************/
	/**** SHADER ****/
	/****************/
private:
	struct PackedStage {
		Vector<uint8_t> code;
		uint32_t flags = 0; // RenderingShaderContainer's
		uint32_t decompressed_size = 0; // 0: not compressed
	};

	struct ShaderInfo {
		String name;
		VkShaderStageFlags vk_push_constant_stages = 0;
		TightLocalVector<VkPipelineShaderStageCreateInfo> vk_stages_create_info;
		TightLocalVector<VkDescriptorSetLayout> vk_descriptor_set_layouts;
		// Each stage's SPIR-V (compute has none) for re-spirv, parsed again when a pipeline is made: a parsed respv::Shader is many
		// times its SPIR-V, and keeping one per shader held gigabytes in scenes with many materials. As the shader
		// container packs it (SMOL-V and Zstandard), about a tenth of the SPIR-V. Empty: no re-spirv.
		TightLocalVector<PackedStage> respv_stages;
		uint64_t respv_serial = 0; // tells the pipeline threads' parse caches apart from a freed shader's
		TightLocalVector<Vector<uint8_t>> spirv_stage_bytes;
		TightLocalVector<uint64_t> original_stage_size;
		uint64_t spirv_hash = 0; // Of all stages' SPIR-V: the shader's part of the pipeline cache.
		// Ray tracing stages, in the order of vk_stages_create_info: the bits each reads of its specialization constants.
		LocalVector<SPIRVConstantBits> stage_constant_bits;
		uint64_t layout_hash = 0; // Of what vk_pipeline_layout holds: shaders with equal ones have identically defined layouts.
		VkPipelineLayout vk_pipeline_layout = VK_NULL_HANDLE;
	};

	bool rt_library_log_enabled = false; // BERLENGA_RT_LIBRARY_LOG
	// The constant's value with only the bits the shader's stage reads.
	static PipelineSpecializationConstant _rt_read_constant(const PipelineShader &p_shader, const PipelineSpecializationConstant &p_constant);
	static bool _unpack_stage(const PackedStage &p_stage, Vector<uint8_t> &r_spirv);
	bool _unpack_respv_stage(const PackedStage &p_stage, Vector<uint8_t> &r_spirv) const; // as shader_create_from_container() leaves it
	std::shared_ptr<respv::Shader> _respv_parsed_stage(const ShaderInfo *p_shader_info, uint32_t p_stage) const;
	static void _respv_parse_cache_release_idle();

public:
	static void _spirv_rename_compute_derivatives_extension(Vector<uint8_t> &r_spirv);
	static void _spirv_lower_msl32_memory_ops(Vector<uint8_t> &r_spirv, bool p_compute);

	virtual ShaderID shader_create_from_container(const Ref<RenderingShaderContainer> &p_shader_container, const Vector<ImmutableSampler> &p_immutable_samplers) override final;
	virtual void shader_free(ShaderID p_shader) override final;

	virtual void shader_destroy_modules(ShaderID p_shader) override final;
	/*********************/
	/**** UNIFORM SET ****/
	/*********************/

	// Descriptor sets require allocation from a pool.
	// The documentation on how to use pools properly
	// is scarce, and the documentation is strange.
	//
	// Basically, you can mix and match pools as you
	// like, but you'll run into fragmentation issues.
	// Because of this, the recommended approach is to
	// create a pool for every descriptor set type, as
	// this prevents fragmentation.
	//
	// This is implemented here as a having a list of
	// pools (each can contain up to 64 sets) for each
	// set layout. The amount of sets for each type
	// is used as the key.

private:
	static const uint32_t MAX_UNIFORM_POOL_ELEMENT = 65535;

	struct DescriptorSetPoolKey {
		uint16_t uniform_type[UNIFORM_TYPE_MAX] = {};

		bool operator<(const DescriptorSetPoolKey &p_other) const {
			return memcmp(uniform_type, p_other.uniform_type, sizeof(uniform_type)) < 0;
		}
	};

	using DescriptorSetPools = RBMap<DescriptorSetPoolKey, HashMap<VkDescriptorPool, uint32_t>>;
	DescriptorSetPools descriptor_set_pools;
	uint32_t max_descriptor_sets_per_pool = 0;

	HashMap<int, DescriptorSetPools> linear_descriptor_set_pools;
	bool linear_descriptor_pools_enabled = true;
	VkDescriptorPool _descriptor_set_pool_create(const DescriptorSetPoolKey &p_key, bool p_linear_pool);
	void _descriptor_set_pool_unreference(DescriptorSetPools::Iterator p_pool_sets_it, VkDescriptorPool p_vk_descriptor_pool, int p_linear_pool_index);

	// Global flag to toggle usage of immutable sampler when creating pipeline layouts.
	// It cannot change after creating the PSOs, since we need to skipping samplers when creating uniform sets.
	bool immutable_samplers_enabled = true;

	struct UniformSetInfo {
		VkDescriptorSet vk_descriptor_set = VK_NULL_HANDLE;
		VkDescriptorPool vk_descriptor_pool = VK_NULL_HANDLE;
		VkDescriptorPool vk_linear_descriptor_pool = VK_NULL_HANDLE;
		DescriptorSetPools::Iterator pool_sets_it;
		TightLocalVector<BufferInfo const *, uint32_t> dynamic_buffers;
	};

	bool adreno_5xx_empty_descriptor_set_layout_workaround = false;

public:
	virtual UniformSetID uniform_set_create(VectorView<BoundUniform> p_uniforms, ShaderID p_shader, uint32_t p_set_index, int p_linear_pool_index) override final;
	virtual void linear_uniform_set_pools_reset(int p_linear_pool_index) override final;
	virtual void uniform_set_free(UniformSetID p_uniform_set) override final;
	virtual bool uniform_sets_have_linear_pools() const override final;
	virtual uint32_t uniform_sets_get_dynamic_offsets(VectorView<UniformSetID> p_uniform_sets, ShaderID p_shader, uint32_t p_first_set_index, uint32_t p_set_count) const override final;

	// ----- COMMANDS -----

	virtual void command_uniform_set_prepare_for_use(CommandBufferID p_cmd_buffer, UniformSetID p_uniform_set, ShaderID p_shader, uint32_t p_set_index) override final;

	/******************/
	/**** TRANSFER ****/
	/******************/

	virtual void command_clear_buffer(CommandBufferID p_cmd_buffer, BufferID p_buffer, uint64_t p_offset, uint64_t p_size) override final;
	virtual void command_copy_buffer(CommandBufferID p_cmd_buffer, BufferID p_src_buffer, BufferID p_dst_buffer, VectorView<BufferCopyRegion> p_regions) override final;

	virtual void command_copy_texture(CommandBufferID p_cmd_buffer, TextureID p_src_texture, TextureLayout p_src_texture_layout, TextureID p_dst_texture, TextureLayout p_dst_texture_layout, VectorView<TextureCopyRegion> p_regions) override final;
	virtual void command_resolve_texture(CommandBufferID p_cmd_buffer, TextureID p_src_texture, TextureLayout p_src_texture_layout, uint32_t p_src_layer, uint32_t p_src_mipmap, TextureID p_dst_texture, TextureLayout p_dst_texture_layout, uint32_t p_dst_layer, uint32_t p_dst_mipmap) override final;
	virtual void command_clear_color_texture(CommandBufferID p_cmd_buffer, TextureID p_texture, TextureLayout p_texture_layout, const Color &p_color, const TextureSubresourceRange &p_subresources) override final;
	virtual void command_clear_depth_stencil_texture(CommandBufferID p_cmd_buffer, TextureID p_texture, TextureLayout p_texture_layout, float p_depth, uint8_t p_stencil, const TextureSubresourceRange &p_subresources) override final;

	virtual void command_copy_buffer_to_texture(CommandBufferID p_cmd_buffer, BufferID p_src_buffer, TextureID p_dst_texture, TextureLayout p_dst_texture_layout, VectorView<BufferTextureCopyRegion> p_regions) override final;
	virtual void command_copy_texture_to_buffer(CommandBufferID p_cmd_buffer, TextureID p_src_texture, TextureLayout p_src_texture_layout, BufferID p_dst_buffer, VectorView<BufferTextureCopyRegion> p_regions) override final;

	/******************/
	/**** PIPELINE ****/
	/******************/
private:
	class PipelineCacheBackend : public PipelineCacheStore::Backend {
		VkDevice vk_device = VK_NULL_HANDLE;

	public:
		virtual uint64_t part_create(const uint8_t *p_data, uint64_t p_size) override;
		virtual uint64_t part_get_size(uint64_t p_part) override;
		virtual bool part_get_data(uint64_t p_part, Vector<uint8_t> &r_data) override;
		virtual void part_free(uint64_t p_part) override;

		void set_device(VkDevice p_device) { vk_device = p_device; }
	};

	// A shader's part of the pipeline cache, held while a pipeline is made with it.
	class PipelineCachePart {
		PipelineCacheStore *store = nullptr;
		uint64_t key = 0;
		VkPipelineCache vk_cache = VK_NULL_HANDLE;

	public:
		operator VkPipelineCache() const { return vk_cache; }

		PipelineCachePart(PipelineCacheStore &p_store, uint64_t p_key, bool p_use = true);
		~PipelineCachePart();
		PipelineCachePart(const PipelineCachePart &) = delete;
		PipelineCachePart &operator=(const PipelineCachePart &) = delete;
	};

	static int caching_instance_count;
	PipelineCacheBackend pipeline_cache_backend;
	PipelineCacheStore pipeline_cache_store; // After its backend: goes first.
	String pipeline_cache_id;
	// A linked ray tracing pipeline's part is keyed by what it links: the key of each library made.
	Mutex rt_library_cache_keys_mutex;
	HashMap<uint64_t, uint64_t> rt_library_cache_keys;
	void _rt_library_destroy(RaytracingPipelineID p_library);
	static uint64_t _rt_pipeline_cache_key(VectorView<PipelineShader> p_shaders);
	// BERLENGA_RT_PIPELINE_CACHE=none: ray tracing pipelines are made without the cache, to time their compiles.
	static bool _rt_pipeline_cache_enabled();
	SafeNumeric<uint64_t> rt_library_build_count; // RT pipeline libraries created, for the RT_LINK timing line.
	void _rt_link_timing_print(uint32_t p_libraries, uint64_t p_built, uint64_t p_libraries_usec, uint64_t p_link_usec, bool p_own_stages);
	HashMap<uint64_t, bool> has_comp_alpha;

public:
	virtual void pipeline_free(PipelineID p_pipeline) override final;

	// ----- BINDING -----

	virtual void command_bind_push_constants(CommandBufferID p_cmd_buffer, ShaderID p_shader, uint32_t p_first_index, VectorView<uint32_t> p_data) override final;

	// ----- CACHE -----

	virtual bool pipeline_cache_create(const String &p_directory, uint64_t p_max_size) override final;
	virtual void pipeline_cache_save(uint64_t p_min_growth, bool p_closing) override final;
	virtual void pipeline_cache_free() override final;

	/*******************/
	/**** RENDERING ****/
	/*******************/

private:
	// ----- SUBPASS -----

	struct RenderPassInfo {
		VkRenderPass vk_render_pass = VK_NULL_HANDLE;
		bool uses_fragment_density_map = false;
	};

public:
	virtual RenderPassID render_pass_create(VectorView<Attachment> p_attachments, VectorView<Subpass> p_subpasses, VectorView<SubpassDependency> p_subpass_dependencies, uint32_t p_view_count, AttachmentReference p_fragment_density_map_attachment) override final;
	virtual void render_pass_free(RenderPassID p_render_pass) override final;

	// ----- COMMANDS -----

	virtual void command_begin_render_pass(CommandBufferID p_cmd_buffer, RenderPassID p_render_pass, FramebufferID p_framebuffer, CommandBufferType p_cmd_buffer_type, const Rect2i &p_rect, VectorView<RenderPassClearValue> p_clear_values) override final;
	virtual void command_end_render_pass(CommandBufferID p_cmd_buffer) override final;
	virtual void command_next_render_subpass(CommandBufferID p_cmd_buffer, CommandBufferType p_cmd_buffer_type) override final;
	virtual void command_render_set_viewport(CommandBufferID p_cmd_buffer, VectorView<Rect2i> p_viewports) override final;
	virtual void command_render_set_scissor(CommandBufferID p_cmd_buffer, VectorView<Rect2i> p_scissors) override final;
	virtual void command_render_clear_attachments(CommandBufferID p_cmd_buffer, VectorView<AttachmentClear> p_attachment_clears, VectorView<Rect2i> p_rects) override final;

	// Binding.
	virtual void command_bind_render_pipeline(CommandBufferID p_cmd_buffer, PipelineID p_pipeline) override final;
	virtual void command_bind_render_uniform_sets(CommandBufferID p_cmd_buffer, VectorView<UniformSetID> p_uniform_sets, ShaderID p_shader, uint32_t p_first_set_index, uint32_t p_set_count, uint32_t p_dynamic_offsets) override final;

	// Drawing.
	virtual void command_render_draw(CommandBufferID p_cmd_buffer, uint32_t p_vertex_count, uint32_t p_instance_count, uint32_t p_base_vertex, uint32_t p_first_instance) override final;
	virtual void command_render_draw_indexed(CommandBufferID p_cmd_buffer, uint32_t p_index_count, uint32_t p_instance_count, uint32_t p_first_index, int32_t p_vertex_offset, uint32_t p_first_instance) override final;
	virtual void command_render_draw_indexed_indirect(CommandBufferID p_cmd_buffer, BufferID p_indirect_buffer, uint64_t p_offset, uint32_t p_draw_count, uint32_t p_stride) override final;
	virtual void command_render_draw_indexed_indirect_count(CommandBufferID p_cmd_buffer, BufferID p_indirect_buffer, uint64_t p_offset, BufferID p_count_buffer, uint64_t p_count_buffer_offset, uint32_t p_max_draw_count, uint32_t p_stride) override final;
	virtual void command_render_draw_indirect(CommandBufferID p_cmd_buffer, BufferID p_indirect_buffer, uint64_t p_offset, uint32_t p_draw_count, uint32_t p_stride) override final;
	virtual void command_render_draw_indirect_count(CommandBufferID p_cmd_buffer, BufferID p_indirect_buffer, uint64_t p_offset, BufferID p_count_buffer, uint64_t p_count_buffer_offset, uint32_t p_max_draw_count, uint32_t p_stride) override final;
	virtual void command_render_draw_mesh_tasks(CommandBufferID p_cmd_buffer, uint32_t p_x, uint32_t p_y, uint32_t p_z) override final;
	virtual void command_render_draw_mesh_tasks_indirect(CommandBufferID p_cmd_buffer, BufferID p_indirect_buffer, uint64_t p_offset, uint32_t p_draw_count, uint32_t p_stride) override final;
	virtual void command_render_draw_mesh_tasks_indirect_count(CommandBufferID p_cmd_buffer, BufferID p_indirect_buffer, uint64_t p_offset, BufferID p_count_buffer, uint64_t p_count_buffer_offset, uint32_t p_max_draw_count, uint32_t p_stride) override final;

	// Buffer binding.
	virtual void command_render_bind_vertex_buffers(CommandBufferID p_cmd_buffer, uint32_t p_binding_count, const BufferID *p_buffers, const uint64_t *p_offsets, uint64_t p_dynamic_offsets) override final;
	virtual void command_render_bind_index_buffer(CommandBufferID p_cmd_buffer, BufferID p_buffer, IndexBufferFormat p_format, uint64_t p_offset) override final;

	// Dynamic state.
	virtual void command_render_set_blend_constants(CommandBufferID p_cmd_buffer, const Color &p_constants) override final;
	virtual void command_render_set_line_width(CommandBufferID p_cmd_buffer, float p_width) override final;

	// ----- PIPELINE -----

	virtual PipelineID render_pipeline_create(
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
			VectorView<PipelineSpecializationConstant> p_specialization_constants) override final;

	/*****************/
	/**** COMPUTE ****/
	/*****************/

	// ----- COMMANDS -----

	// Binding.
	virtual void command_bind_compute_pipeline(CommandBufferID p_cmd_buffer, PipelineID p_pipeline) override final;
	virtual void command_bind_compute_uniform_sets(CommandBufferID p_cmd_buffer, VectorView<UniformSetID> p_uniform_sets, ShaderID p_shader, uint32_t p_first_set_index, uint32_t p_set_count, uint32_t p_dynamic_offsets) override final;

	// Dispatching.
	virtual void command_compute_dispatch(CommandBufferID p_cmd_buffer, uint32_t p_x_groups, uint32_t p_y_groups, uint32_t p_z_groups) override final;
	virtual void command_compute_dispatch_indirect(CommandBufferID p_cmd_buffer, BufferID p_indirect_buffer, uint64_t p_offset) override final;

	// ----- PIPELINE -----

	virtual PipelineID compute_pipeline_create(ShaderID p_shader, VectorView<PipelineSpecializationConstant> p_specialization_constants) override final;

	/********************/
	/**** RAYTRACING ****/
	/********************/

	// ----- ACCELERATION STRUCTURE -----

	struct AccelerationStructureInfo {
		VkAccelerationStructureKHR vk_acceleration_structure = VK_NULL_HANDLE;
		// Buffer used for the structure
		RDD::BufferID buffer;
		VkDeviceAddress cached_device_address = 0;
		// Bytes of storage: the build size, or the compacted size once compacted.
		VkDeviceSize storage_size = 0;
		VkDeviceSize full_storage_size = 0;

		// Alignment of the scratch buffer for building the structure
		uint32_t scratch_alignment;
		// Size of the scratch buffer for building the structure
		uint32_t scratch_size;

		// Required for building
		TightLocalVector<VkAccelerationStructureGeometryKHR> geometries;
		VkAccelerationStructureBuildGeometryInfoKHR build_info;
		TightLocalVector<VkAccelerationStructureBuildRangeInfoKHR> range_infos;
		// Per geometry, chained into its triangles when it carries an opacity micromap.
		TightLocalVector<VkAccelerationStructureTrianglesOpacityMicromapEXT> micromap_attachments;
		TightLocalVector<VkMicromapUsageEXT> micromap_usages;
		// Per geometry, chained into it when it is linear swept spheres.
		TightLocalVector<VkAccelerationStructureGeometryLinearSweptSpheresDataNV> lss_data;
		// A partitioned TLAS (ptlas_create()): no handle, its storage is bound by address.
		bool partitioned = false;
		VkPartitionedAccelerationStructureInstancesInputNV ptlas_input = {};
		VkPartitionedAccelerationStructureFlagsNV ptlas_flags = {}; // Chained to ptlas_input.
	};

	struct MicromapInfo {
		VkMicromapEXT vk_micromap = VK_NULL_HANDLE;
		TightLocalVector<VkMicromapUsageEXT> usages;
	};

	void _rt_pipeline_allow_swept_spheres(VkRayTracingPipelineCreateInfoKHR &r_create_info, VkPipelineCreateFlags2CreateInfoKHR &r_flags2);
	void _rt_pipeline_allow_clusters(VkRayTracingPipelineCreateInfoKHR &r_create_info, VkRayTracingPipelineClusterAccelerationStructureCreateInfoNV &r_clusters);
	virtual AccelerationStructureID blas_create(VectorView<AccelerationStructureGeometry> p_geometries, BitField<AccelerationStructureFlagBits> p_flags) override final;
	virtual AccelerationStructureID tlas_create(uint32_t p_max_instance_count, BitField<AccelerationStructureFlagBits> p_flags) override final;
	virtual void acceleration_structure_instance_write(uint8_t *r_driver_instance, const AccelerationStructureInstance &p_instance) override final;
	virtual void acceleration_structure_free(AccelerationStructureID p_acceleration_structure) override final;
	virtual uint32_t acceleration_structure_get_scratch_size_bytes(AccelerationStructureID p_acceleration_structure) override final;
	virtual void acceleration_structure_debug_record_build(AccelerationStructureID p_acceleration_structure, bool p_update, uint64_t p_frame) override final;

	virtual bool acceleration_structure_compaction_is_supported() override final;
	virtual QueryPoolID acceleration_structure_size_query_pool_create(uint32_t p_query_count) override final;
	virtual void acceleration_structure_size_query_pool_free(QueryPoolID p_pool_id) override final;
	virtual void acceleration_structure_size_query_pool_get_results(QueryPoolID p_pool_id, uint32_t p_query_count, uint64_t *r_results) override final;
	virtual uint64_t acceleration_structure_get_size_bytes(AccelerationStructureID p_acceleration_structure) override final;
	virtual AccelerationStructureID blas_compact_relocate(AccelerationStructureID p_acceleration_structure, uint64_t p_size) override final;
	virtual AccelerationStructureID blas_restore_full_storage(AccelerationStructureID p_acceleration_structure) override final;

	// ----- OPACITY MICROMAP -----
	virtual const OpacityMicromapCapabilities &get_opacity_micromap_capabilities() override final;
	virtual void micromap_get_build_sizes(VectorView<MicromapUsage> p_usages, uint64_t &r_size, uint64_t &r_scratch_size) override final;
	virtual MicromapID micromap_create(BufferID p_storage, uint64_t p_size, VectorView<MicromapUsage> p_usages) override final;
	virtual void micromap_free(MicromapID p_micromap) override final;
	virtual const ClusterAccelerationStructureCapabilities &get_cluster_acceleration_structure_capabilities() override final;
	virtual const MeshShaderCapabilities &get_mesh_shader_capabilities() override final;
	virtual const PartitionedTLASCapabilities &get_partitioned_tlas_capabilities() override final;
	virtual AccelerationStructureID ptlas_create(uint32_t p_max_instance_count, uint32_t p_partition_count, uint32_t p_max_per_partition, BitField<AccelerationStructureFlagBits> p_flags) override final;
	virtual void ptlas_encode_write(uint8_t *r_dst, const AccelerationStructureInstance &p_instance, uint32_t p_index, uint32_t p_partition) override final;
	virtual void ptlas_encode_update(uint8_t *r_dst, const AccelerationStructureInstance &p_instance, uint32_t p_index) override final;
	virtual void ptlas_encode_translation(uint8_t *r_dst, uint32_t p_partition, const Vector3 &p_translation) override final;
	virtual void ptlas_encode_header(uint8_t *r_dst, BufferID p_buffer, uint64_t p_writes_offset, uint32_t p_write_count, uint64_t p_updates_offset, uint32_t p_update_count, uint64_t p_translations_offset, uint32_t p_translation_count) override final;
	virtual PTLASRecordDifference ptlas_compare_writes(const uint8_t *p_a, const uint8_t *p_b) override final;
	virtual void cluster_get_build_sizes(const ClusterOperationLimits &p_limits, uint64_t &r_size, uint64_t &r_scratch_size) override final;
	virtual void cluster_encode_template(const ClusterTemplateRecord &p_record, uint8_t *r_dst) override final;
	virtual void cluster_encode_triangles(const ClusterTriangleRecord &p_record, uint8_t *r_dst) override final;
	virtual ClusterTriangleRecordLayout cluster_get_triangle_record_layout() override final;
	virtual void cluster_encode_instantiate(const ClusterInstantiateRecord &p_record, uint8_t *r_dst) override final;
	virtual void cluster_encode_bottom_level(const ClusterBottomLevelRecord &p_record, uint8_t *r_dst) override final;
	virtual void cluster_encode_move(uint64_t p_src_address, uint8_t *r_dst) override final;
	virtual AccelerationStructureID blas_create_from_cluster(uint64_t p_address) override final;

private:
	bool _acceleration_structure_create(VkAccelerationStructureTypeKHR p_type, VkAccelerationStructureBuildSizesInfoKHR p_size_info, AccelerationStructureInfo *r_accel_info);
	bool _acceleration_structure_create_storage(VkAccelerationStructureTypeKHR p_type, VkDeviceSize p_size, AccelerationStructureInfo *r_accel_info, bool p_to_compact = false);
	AccelerationStructureID _blas_move_storage(AccelerationStructureInfo *p_accel_info, VkDeviceSize p_size);

private:
	VkStridedDeviceAddressRegionKHR _sbt_to_vk_strided_device_address_region(const ShaderBindingTable &p_sbt);

public:
	// ----- COMMANDS -----
	virtual void command_build_blas(CommandBufferID p_cmd_buffer, AccelerationStructureID p_acceleration_structure, BufferID p_scratch_buffer, uint64_t p_scratch_offset) override final;
	virtual void command_update_blas(CommandBufferID p_cmd_buffer, AccelerationStructureID p_acceleration_structure, BufferID p_scratch_buffer, uint64_t p_scratch_offset) override final;
	virtual void command_build_tlas(CommandBufferID p_cmd_buffer, AccelerationStructureID p_acceleration_structure, BufferID p_scratch_buffer, uint64_t p_scratch_offset, BufferID p_instance_buffer, uint32_t p_instance_offset, uint32_t p_instance_count) override final;
	virtual void command_acceleration_structure_size_query_reset(CommandBufferID p_cmd_buffer, QueryPoolID p_pool_id, uint32_t p_first_query, uint32_t p_query_count) override final;
	virtual void command_acceleration_structure_write_compacted_size(CommandBufferID p_cmd_buffer, AccelerationStructureID p_acceleration_structure, QueryPoolID p_pool_id, uint32_t p_query) override final;
	virtual void command_copy_acceleration_structure_compact(CommandBufferID p_cmd_buffer, AccelerationStructureID p_src, AccelerationStructureID p_dst) override final;
	virtual void command_build_micromap(CommandBufferID p_cmd_buffer, const MicromapBuild &p_build) override final;
	virtual void command_build_clusters(CommandBufferID p_cmd_buffer, const ClusterBuild &p_build) override final;
	virtual void command_bind_raytracing_pipeline(CommandBufferID p_cmd_buffer, RaytracingPipelineID p_pipeline) override final;
	virtual void command_bind_raytracing_uniform_set(CommandBufferID p_cmd_buffer, UniformSetID p_uniform_set, ShaderID p_shader, uint32_t p_set_index) override final;
	virtual void command_trace_rays(CommandBufferID p_cmd_buffer, const ShaderBindingTable &p_raygen_sbt, const ShaderBindingTable &p_miss_sbt, const ShaderBindingTable &p_hit_sbt, const ShaderBindingTable &p_callable_sbt, uint32_t p_width, uint32_t p_height, uint32_t p_depth) override final;

private:
	// VK_KHR_pipeline_library, automatically used by raytracing_pipeline_create()
	struct RTHitGroupLibraryKey {
		struct Sub {
			uint64_t shader_id = 0;
			Vector<PipelineSpecializationConstant> specialization_constants; // Owned copy; VectorView isn't safe to keep past the call.

			bool operator==(const Sub &p_rhs) const {
				return shader_id == p_rhs.shader_id && specialization_constants == p_rhs.specialization_constants;
			}
			bool operator!=(const Sub &p_rhs) const { return !(*this == p_rhs); }
		};
		Sub closest_hit, any_hit, intersection;
		Sub callable; // Set only in a callable shader's own library (no hit group then).
		uint32_t max_trace_recursion_depth = 0;
		uint64_t layout_hash = 0; // A library links only into pipelines whose layout is defined identically.

		static uint32_t _hash_sub(const Sub &p_sub, uint32_t h) {
			h = hash_murmur3_one_64(p_sub.shader_id, h);
			for (int i = 0; i < p_sub.specialization_constants.size(); i++) {
				const PipelineSpecializationConstant &sc = p_sub.specialization_constants[i];
				h = hash_murmur3_one_32(sc.type, h);
				h = hash_murmur3_one_32(sc.constant_id, h);
				h = hash_murmur3_one_32(sc.int_value, h);
			}
			return h;
		}

		uint32_t hash() const {
			uint32_t h = _hash_sub(closest_hit, 0);
			h = _hash_sub(any_hit, h);
			h = _hash_sub(intersection, h);
			h = _hash_sub(callable, h);
			h = hash_murmur3_one_32(max_trace_recursion_depth, h);
			h = hash_murmur3_one_64(layout_hash, h);
			return hash_fmix32(h);
		}
		bool operator==(const RTHitGroupLibraryKey &p_rhs) const {
			return closest_hit == p_rhs.closest_hit && any_hit == p_rhs.any_hit && intersection == p_rhs.intersection &&
					callable == p_rhs.callable && max_trace_recursion_depth == p_rhs.max_trace_recursion_depth &&
					layout_hash == p_rhs.layout_hash;
		}
	};
	HashMap<RTHitGroupLibraryKey, RaytracingPipelineID> rt_hit_group_library_cache;
	// The raygen and miss shaders as one library too, so a relink (a material added) only links: compiled in the link
	// they cost each rebuild seconds (docs/ideas/pipeline-precompilation.md, "Cold start: link once").
	struct RTGeneralLibraryKey {
		Vector<RTHitGroupLibraryKey::Sub> shaders; // Raygen shaders, then miss shaders.
		uint32_t raygen_count = 0;
		uint32_t max_trace_recursion_depth = 0;

		uint32_t hash() const {
			uint32_t h = hash_murmur3_one_32(raygen_count);
			for (int i = 0; i < shaders.size(); i++) {
				h = RTHitGroupLibraryKey::_hash_sub(shaders[i], h);
			}
			h = hash_murmur3_one_32(max_trace_recursion_depth, h);
			return hash_fmix32(h);
		}
		bool operator==(const RTGeneralLibraryKey &p_rhs) const {
			return raygen_count == p_rhs.raygen_count && max_trace_recursion_depth == p_rhs.max_trace_recursion_depth && shaders == p_rhs.shaders;
		}
	};
	HashMap<RTGeneralLibraryKey, RaytracingPipelineID> rt_general_library_cache; // Under rt_hit_group_library_cache_mutex.
	// Linked pipelines whose Vulkan group order differs from the caller's (raygen, miss, hit groups, callables):
	// empty hit groups are the link's own groups, since a library needs at least one stage
	// (VUID-VkRayTracingPipelineCreateInfoKHR-pLibraryInfo-07999). Caller's group index -> Vulkan group index.
	HashMap<uint64_t, LocalVector<uint32_t>> rt_group_remaps; // Under rt_group_remap_mutex.
	Mutex rt_group_remap_mutex;
	Mutex rt_hit_group_library_cache_mutex; // raytracing_pipeline_create() can run off the render thread (async compile lane) concurrently with other callers (e.g. bootstrap builds).
	// A pipeline library must outlive every pipeline linked from it: it is in use while one of them is (Vulkan spec,
	// "Pipeline Libraries"). Each library counts its holders, the cache (until its shader is freed), each linked
	// pipeline, and a build between taking it from the cache and linking; the last to let go destroys it. Under
	// rt_hit_group_library_cache_mutex.
	HashMap<uint64_t, uint32_t> rt_library_refs;
	HashMap<uint64_t, LocalVector<RaytracingPipelineID>> rt_linked_libraries; // Linked pipeline -> the libraries it holds.
	void _rt_library_ref_locked(RaytracingPipelineID p_library);
	void _rt_library_unref_locked(RaytracingPipelineID p_library);

	bool _rt_parallel_library_builds() const;
	template <typename F>
	static void _rt_parallel_for(uint32_t p_count, F &p_fn);
	RaytracingPipelineID _rt_get_or_build_hit_group_library(VectorView<PipelineShader> p_shaders, const HitGroup &p_hit_group, uint32_t p_callable_shader_index, uint32_t p_max_trace_recursion_depth, ShaderID p_layout_defining_shader);
	RaytracingPipelineID _rt_pipeline_library_create(VectorView<PipelineShader> p_shaders, VectorView<HitGroup> p_hit_groups, VectorView<uint32_t> p_callable_shader_indices, uint32_t p_max_trace_recursion_depth, ShaderID p_layout_defining_shader, VectorView<uint32_t> p_general_shader_indices = VectorView<uint32_t>());
	bool _rt_general_library_enabled() const;
	RaytracingPipelineID _rt_get_or_build_general_library(VectorView<PipelineShader> p_shaders, uint32_t p_raygen_count, uint32_t p_max_trace_recursion_depth, ShaderID p_layout_defining_shader);
	RaytracingPipelineID _rt_pipeline_link(VectorView<PipelineShader> p_shaders, VectorView<uint32_t> p_raygen_shader_indices, VectorView<uint32_t> p_miss_shader_indices, VectorView<HitGroup> p_own_hit_groups, VectorView<RaytracingPipelineID> p_libraries, uint32_t p_max_trace_recursion_depth, ShaderID p_layout_defining_shader);

public:
	virtual RaytracingPipelineID raytracing_pipeline_create(VectorView<PipelineShader> p_shaders, VectorView<uint32_t> p_raygen_shader_indices, VectorView<uint32_t> p_miss_shader_indices, VectorView<HitGroup> p_hit_groups, VectorView<uint32_t> p_callable_shader_indices, uint32_t p_max_trace_recursion_depth, ShaderID p_layout_defining_shader) override final;
	virtual void raytracing_pipeline_free(RaytracingPipelineID p_pipeline) override final;

	virtual bool raytracing_pipeline_get_shader_group_handles(RaytracingPipelineID p_pipeline, uint32_t p_group_index_offset, VectorView<uint32_t> p_group_indices, uint8_t *r_data, uint32_t p_data_stride_bytes) override final;

	/*****************/
	/**** QUERIES ****/
	/*****************/

	// ----- TIMESTAMP -----

	// Basic.
	virtual QueryPoolID timestamp_query_pool_create(uint32_t p_query_count) override final;
	virtual void timestamp_query_pool_free(QueryPoolID p_pool_id) override final;
	virtual void timestamp_query_pool_get_results(QueryPoolID p_pool_id, uint32_t p_query_count, uint64_t *r_results) override final;
	virtual uint64_t timestamp_query_result_to_time(uint64_t p_result) override final;

	// Commands.
	virtual void command_timestamp_query_pool_reset(CommandBufferID p_cmd_buffer, QueryPoolID p_pool_id, uint32_t p_query_count) override final;
	virtual void command_timestamp_write(CommandBufferID p_cmd_buffer, QueryPoolID p_pool_id, uint32_t p_index) override final;

	virtual QueryPoolID pipeline_statistics_query_pool_create(uint32_t p_query_count) override final;
	virtual void pipeline_statistics_query_pool_free(QueryPoolID p_pool_id) override final;
	virtual bool pipeline_statistics_query_pool_get_results(QueryPoolID p_pool_id, uint32_t p_query_count, uint64_t *r_results) override final;
	virtual void command_pipeline_statistics_query_pool_reset(CommandBufferID p_cmd_buffer, QueryPoolID p_pool_id, uint32_t p_query_count) override final;
	virtual void command_begin_query(CommandBufferID p_cmd_buffer, QueryPoolID p_pool_id, uint32_t p_index) override final;
	virtual void command_end_query(CommandBufferID p_cmd_buffer, QueryPoolID p_pool_id, uint32_t p_index) override final;

	/****************/
	/**** LABELS ****/
	/****************/

	virtual void command_begin_label(CommandBufferID p_cmd_buffer, const char *p_label_name, const Color &p_color) override final;
	virtual void command_end_label(CommandBufferID p_cmd_buffer) override final;

	/****************/
	/**** DEBUG *****/
	/****************/
	virtual void command_insert_breadcrumb(CommandBufferID p_cmd_buffer, uint32_t p_data) override final;
	virtual void *command_buffer_get_native_handle(CommandBufferID p_cmd_buffer) override final;
	void print_lost_device_info();
	void _print_breadcrumbs();
	void on_device_lost() const;
	static String get_vulkan_result(VkResult err);

	/********************/
	/**** SUBMISSION ****/
	/********************/

	virtual void begin_segment(uint32_t p_frame_index, uint32_t p_frames_drawn) override final;
	virtual void end_segment() override final;

	/**************/
	/**** MISC ****/
	/**************/

	virtual void set_object_name(ObjectType p_type, ID p_driver_id, const String &p_name) override final;
	virtual uint64_t get_resource_native_handle(DriverResource p_type, ID p_driver_id) override final;
	virtual uint64_t get_total_memory_used() override final;
	virtual uint64_t get_lazily_memory_used() override final;
	virtual void get_video_memory_info(uint64_t &r_budget, uint64_t &r_usage) override final;
	virtual void get_allocator_memory_info(uint64_t &r_allocation_bytes, uint32_t &r_allocation_count, uint64_t &r_block_bytes, uint32_t &r_block_count) override final;
	virtual void get_allocator_free_ranges(uint32_t &r_range_count, uint64_t &r_largest_range) override final;
	virtual void get_shared_buffer_info(uint64_t &r_used_bytes, uint32_t &r_range_count, uint64_t &r_shared_bytes, uint32_t &r_shared_count) override final;
	virtual uint64_t limit_get(Limit p_limit) override final;
	virtual uint64_t api_trait_get(ApiTrait p_trait) override final;
	static bool _ser_prefer_nv(bool p_ext_available);
	virtual bool has_feature(Features p_feature) override final;
	virtual const MultiviewCapabilities &get_multiview_capabilities() override final;
	virtual const FragmentShadingRateCapabilities &get_fragment_shading_rate_capabilities() override final;
	virtual const FragmentDensityMapCapabilities &get_fragment_density_map_capabilities() override final;
	virtual String get_api_name() const override final;
	virtual String get_api_version() const override final;
	virtual String get_pipeline_cache_uuid() const override final;
	virtual const Capabilities &get_capabilities() const override final;
	virtual const RenderingShaderContainerFormat &get_shader_container_format() const override final;

	virtual bool is_composite_alpha_supported(CommandQueueID p_queue) const override final;

	virtual DriverWorkarounds get_driver_workarounds() const override final;

private:
	/*********************/
	/**** BOOKKEEPING ****/
	/*********************/

	using VersatileResource = VersatileResourceTemplate<
			BufferInfo,
			TextureInfo,
			VertexFormatInfo,
			ShaderInfo,
			UniformSetInfo,
			RenderPassInfo,
			CommandBufferInfo,
			AccelerationStructureInfo,
			MicromapInfo>;
	PagedAllocator<VersatileResource, true> resources_allocator;

	/******************/

public:
	RenderingDeviceDriverVulkan(RenderingContextDriverVulkan *p_context_driver);
	virtual ~RenderingDeviceDriverVulkan();
};

using VKC = RenderingContextDriverVulkan;
