/**************************************************************************/
/*  rendering_device_graph.h                                              */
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
#include "servers/rendering/rendering_device_commons.h"
#include "servers/rendering/rendering_device_driver.h"

#include "core/templates/hash_set.h"

#ifdef DEV_ENABLED
#include "core/templates/rb_map.h"
#endif

// Buffer barriers have not shown any significant improvement or shown to be
// even detrimental to performance. However, there are currently some known
// cases where using them can solve problems that using singular memory
// barriers does not, probably due to driver issues (see comment on PR #84976
// https://github.com/godotengine/godot/pull/84976#issuecomment-1878566830).

#define USE_BUFFER_BARRIERS 1

class RenderingDeviceGraph {
public:
	struct RaytracingListInstruction {
		enum Type {
			TYPE_NONE,
			TYPE_BIND_PIPELINE,
			TYPE_BIND_UNIFORM_SET,
			TYPE_SET_PUSH_CONSTANT,
			TYPE_TRACE_RAYS,
			TYPE_UNIFORM_SET_PREPARE_FOR_USE,
		};

		Type type = TYPE_NONE;
	};

	struct ComputeListInstruction {
		enum Type {
			TYPE_NONE,
			TYPE_BIND_PIPELINE,
			TYPE_BIND_UNIFORM_SETS,
			TYPE_DISPATCH,
			TYPE_DISPATCH_INDIRECT,
			TYPE_SET_PUSH_CONSTANT,
			TYPE_UNIFORM_SET_PREPARE_FOR_USE
		};

		Type type = TYPE_NONE;
	};

	struct DrawListInstruction {
		enum Type {
			TYPE_NONE,
			TYPE_BIND_INDEX_BUFFER,
			TYPE_BIND_PIPELINE,
			TYPE_BIND_UNIFORM_SETS,
			TYPE_BIND_VERTEX_BUFFERS,
			TYPE_CLEAR_ATTACHMENTS,
			TYPE_DRAW,
			TYPE_DRAW_INDEXED,
			TYPE_DRAW_INDIRECT,
			TYPE_DRAW_INDEXED_INDIRECT,
			TYPE_DRAW_INDEXED_INDIRECT_COUNT,
			TYPE_DRAW_MESH_TASKS,
			TYPE_DRAW_MESH_TASKS_INDIRECT,
			TYPE_EXECUTE_COMMANDS,
			TYPE_NEXT_SUBPASS,
			TYPE_SET_BLEND_CONSTANTS,
			TYPE_SET_LINE_WIDTH,
			TYPE_SET_PUSH_CONSTANT,
			TYPE_SET_SCISSOR,
			TYPE_SET_VIEWPORT,
			TYPE_UNIFORM_SET_PREPARE_FOR_USE
		};

		Type type = TYPE_NONE;
	};

	// Async groups of a planned frame: the acceleration structure build batch, and the commands of each async scope
	// (the sky's, the froxel fog's, the screen-space effects'; async-lighting.md; the path tracer's screen sky drawn after
	// the trace, pt-sky-after-trace.md).
	enum AsyncGroup {
		ASYNC_GROUP_AS_BATCH,
		ASYNC_GROUP_SCOPE,
		ASYNC_GROUP_SCOPE_FOG,
		ASYNC_GROUP_SCOPE_SCREEN,
		ASYNC_GROUP_SCOPE_SKY_SCREEN,
		ASYNC_GROUP_MAX,
	};

	struct RecordedCommand {
		enum Type {
			TYPE_NONE,
			TYPE_BOTTOM_LEVEL_ACCELERATION_STRUCTURE_BUILD,
			TYPE_TOP_LEVEL_ACCELERATION_STRUCTURE_BUILD,
			TYPE_BUFFER_CLEAR,
			TYPE_BUFFER_COPY,
			TYPE_BUFFER_GET_DATA,
			TYPE_BUFFER_UPDATE,
			TYPE_COMPUTE_LIST,
			TYPE_RAYTRACING_LIST,
			TYPE_DRAW_LIST,
			TYPE_TEXTURE_CLEAR_COLOR,
			TYPE_TEXTURE_CLEAR_DEPTH_STENCIL,
			TYPE_TEXTURE_COPY,
			TYPE_TEXTURE_GET_DATA,
			TYPE_TEXTURE_RESOLVE,
			TYPE_TEXTURE_UPDATE,
			TYPE_CAPTURE_TIMESTAMP,
			TYPE_DRIVER_CALLBACK,
			TYPE_BOTTOM_LEVEL_ACCELERATION_STRUCTURE_UPDATE,
			TYPE_ACCELERATION_STRUCTURE_BUILD_BATCH,
			TYPE_FULL_BARRIER,
			TYPE_MICROMAP_BUILD,
			TYPE_CLUSTER_BUILD,
			TYPE_MAX
		};

		Type type = TYPE_NONE;
		int32_t adjacent_command_list_index = -1;
		RDD::MemoryAccessBarrier memory_barrier;
		RDD::MemoryAccessBarrier pre_raster_memory_barrier; // Of what a draw list's vertex work reads, with pass overlap.
		int32_t normalization_barrier_index = -1;
		int normalization_barrier_count = 0;
		int32_t transition_barrier_index = -1;
		int32_t transition_barrier_count = 0;
#if USE_BUFFER_BARRIERS
		int32_t buffer_barrier_index = -1;
		int32_t buffer_barrier_count = 0;
#endif
		int32_t acceleration_structure_barrier_index = -1;
		int32_t acceleration_structure_barrier_count = 0;
		int32_t label_index = -1;
		BitField<RDD::PipelineStageBits> previous_stages = {};
		BitField<RDD::PipelineStageBits> pre_raster_previous_stages = {}; // What a draw list's vertex work waits for, with pass overlap.
		bool split_barriers = false; // Pass overlap: what a draw list's vertex work reads has a barrier of its own, as have a compute list's indirect sizes.
		BitField<RDD::PipelineStageBits> next_stages = {};
		BitField<RDD::PipelineStageBits> self_stages = {};
	};

	struct RecordedBufferCopy {
		RDD::BufferID source;
		RDD::BufferCopyRegion region;
	};

	struct RecordedBufferToTextureCopy {
		RDD::BufferID from_buffer;
		RDD::BufferTextureCopyRegion region;
	};

	struct RecordedAccelerationStructureBuild {
		enum Type {
			TYPE_BLAS_BUILD,
			TYPE_BLAS_UPDATE,
			TYPE_TLAS_BUILD,
			TYPE_BLAS_COMPACT_COPY, // From source into acceleration_structure.
			TYPE_SIZE_QUERY_RESET, // Queries query_index to query_index + instance_count of query_pool.
			TYPE_COMPACTED_SIZE_QUERY, // The compacted size of acceleration_structure into query_index of query_pool.
		};

		Type type = TYPE_BLAS_BUILD;
		bool barrier_before = false;
		RDD::AccelerationStructureID acceleration_structure;
		RDD::BufferID scratch_buffer;
		uint64_t scratch_offset = 0;
		RDD::BufferID instance_buffer;
		uint32_t instance_offset = 0;
		uint32_t instance_count = 0;
		RDD::AccelerationStructureID source;
		RDD::QueryPoolID query_pool;
		uint32_t query_index = 0;
	};

	enum ResourceUsage {
		RESOURCE_USAGE_NONE,
		RESOURCE_USAGE_COPY_FROM,
		RESOURCE_USAGE_COPY_TO,
		RESOURCE_USAGE_RESOLVE_FROM,
		RESOURCE_USAGE_RESOLVE_TO,
		RESOURCE_USAGE_UNIFORM_BUFFER_READ,
		RESOURCE_USAGE_INDIRECT_BUFFER_READ,
		RESOURCE_USAGE_TEXTURE_BUFFER_READ,
		RESOURCE_USAGE_TEXTURE_BUFFER_READ_WRITE,
		RESOURCE_USAGE_STORAGE_BUFFER_READ,
		RESOURCE_USAGE_STORAGE_BUFFER_READ_WRITE,
		RESOURCE_USAGE_VERTEX_BUFFER_READ,
		RESOURCE_USAGE_INDEX_BUFFER_READ,
		RESOURCE_USAGE_TEXTURE_SAMPLE,
		RESOURCE_USAGE_STORAGE_IMAGE_READ,
		RESOURCE_USAGE_STORAGE_IMAGE_READ_WRITE,
		RESOURCE_USAGE_ATTACHMENT_COLOR_READ_WRITE,
		RESOURCE_USAGE_ATTACHMENT_DEPTH_STENCIL_READ_WRITE,
		RESOURCE_USAGE_ATTACHMENT_FRAGMENT_SHADING_RATE_READ,
		RESOURCE_USAGE_ATTACHMENT_FRAGMENT_DENSITY_MAP_READ,
		RESOURCE_USAGE_GENERAL,
		RESOURCE_USAGE_ACCELERATION_STRUCTURE_READ,
		RESOURCE_USAGE_ACCELERATION_STRUCTURE_READ_WRITE,
		RESOURCE_USAGE_MAX
	};

	// One region out of a texture. A command holds any number of them into one texture, from any textures: they don't wait
	// for each other, so their regions must not overlap.
	struct TextureCopy {
		RDD::TextureID from_texture;
		RDD::TextureCopyRegion region;
	};

	struct ResourceTracker {
		uint32_t reference_count = 0;
		int64_t command_frame = -1;
		BitField<RDD::PipelineStageBits> previous_frame_stages = {};
		BitField<RDD::PipelineStageBits> current_frame_stages = {};
		BitField<RDD::PipelineStageBits> previous_frame_write_stages = {};
		BitField<RDD::PipelineStageBits> current_frame_write_stages = {};
		bool previous_frame_waited = false; // A read waits for them already (pass overlap: a write after it does too).
		int32_t read_full_command_list_index = -1;
		int32_t read_slice_command_list_index = -1;
		int32_t write_command_or_list_index = -1;
		int32_t draw_list_index = -1;
		ResourceUsage draw_list_usage = RESOURCE_USAGE_NONE;
		// Pass overlap, kept on a slice's parent for the whole texture. The draw list being recorded, and whether its vertex
		// work reads the resource.
		int32_t pre_raster_list_index = -1;
		bool pre_raster = false;
		// The last barrier, if there was one: what it waited for, the stages it made the resource visible to and its command
		// (-1: of an earlier frame).
		bool barrier_known = false;
		bool barrier_in_many_commands = false; // Slices had theirs in other commands than barrier_command_index, or frames.
		BitField<RDD::PipelineStageBits> barrier_previous_stages = {};
		BitField<RDD::PipelineStageBits> barrier_visible_stages = {};
		int32_t barrier_command_index = -1;
		int32_t compute_list_index = -1;
		int32_t raytracing_list_index = -1;
		ResourceUsage compute_list_usage = RESOURCE_USAGE_NONE;
		ResourceUsage raytracing_list_usage = RESOURCE_USAGE_NONE;
		ResourceUsage usage = RESOURCE_USAGE_NONE;
		BitField<RDD::BarrierAccessBits> usage_access = {};
		BitField<RDD::BarrierAccessBits> written_access = {}; // A buffer's last write, whenever that was,
		BitField<RDD::PipelineStageBits> written_stages = {}; // and the stages of its command.
		RDD::BufferID buffer_driver_id;
		RDD::TextureID texture_driver_id;
		RDD::AccelerationStructureID acceleration_structure_driver_id;
		RDD::TextureSubresourceRange texture_subresources;
		Size2i texture_size;
		uint32_t texture_usage = 0;
		int32_t texture_slice_command_index = -1;
		ResourceTracker *parent = nullptr;
		ResourceTracker *dirty_shared_list = nullptr;
		ResourceTracker *next_shared = nullptr;
		Rect2i texture_slice_or_dirty_rect;
		bool in_parent_dirty_list = false;
		bool write_command_list_enabled = false;
		bool is_discardable = false;
		bool written = false; // By a command of any frame so far: never cleared.
		bool buffer_group = false; // Stands for several buffers that are written and read together: buffer_driver_id is 0.
		int64_t written_frame = -1; // tracking_frame of the last write.
		// The last frame with reads the graph was not told of one by one (add_settled_read()), and their stages.
		int64_t settled_read_frame = -1;
		int64_t settled_write_frame = -1; // The last frame that wrote it with such reads in that frame or the one before.
		BitField<RDD::PipelineStageBits> settled_read_stages = {};

		_FORCE_INLINE_ bool is_buffer() const { return buffer_driver_id.id != 0 || buffer_group; }

		_FORCE_INLINE_ void reset_if_outdated(int64_t new_command_frame) {
			if (new_command_frame != command_frame) {
				command_frame = new_command_frame;
				previous_frame_stages = current_frame_stages;
				current_frame_stages.clear();
				previous_frame_write_stages = current_frame_write_stages;
				current_frame_write_stages.clear();
				previous_frame_waited = false;
				barrier_command_index = -1;
				pre_raster_list_index = -1;
				read_full_command_list_index = -1;
				read_slice_command_list_index = -1;
				write_command_or_list_index = -1;
				draw_list_index = -1;
				compute_list_index = -1;
				raytracing_list_index = -1;
				texture_slice_command_index = -1;
				write_command_list_enabled = false;
			}
		}
	};

	typedef RDD::RenderPassID (*RenderPassCreationFunction)(RenderingDeviceDriver *p_driver, VectorView<RDD::AttachmentLoadOp> p_load_ops, VectorView<RDD::AttachmentStoreOp> p_store_ops, void *p_user_data);

	struct FramebufferStorage {
		RDD::FramebufferID framebuffer;
		RDD::RenderPassID render_pass;
	};

	struct FramebufferCache {
		uint32_t width = 0;
		uint32_t height = 0;
		LocalVector<RDD::TextureID> textures;
		LocalVector<ResourceTracker *> trackers;
		LocalVector<uint32_t> texel_bytes; // Of each attachment, all samples and layers. For the pass census.
		HashMap<uint64_t, FramebufferStorage> storage_map;
		void *render_pass_creation_user_data = nullptr;
	};

	struct CommandBufferPool {
		// Provided by RenderingDevice.
		RDD::CommandPoolID pool;

		// Created internally by RenderingDeviceGraph.
		LocalVector<RDD::CommandBufferID> buffers;
		LocalVector<RDD::SemaphoreID> semaphores;
		uint32_t buffers_used = 0;

		// Parallel recording (see RenderingDeviceGraph::set_parallel_recording). A command pool's buffers can't be
		// recorded on two threads at once, so every extra segment has its own pool. The buffers used this frame are
		// submitted right after the frame's main command buffer, in the same submission and in order.
		LocalVector<RDD::CommandPoolID> parallel_pools;
		LocalVector<RDD::CommandBufferID> parallel_buffers;
		uint32_t parallel_buffers_used = 0;

		// Planned frames (parallel recording or async compute): the main queue submissions in order, each a range of
		// submit_buffers (the frame's main command buffer first). Empty when the frame was recorded serially, which
		// leaves buffers/semaphores above in charge.
		struct Submission {
			uint32_t first_buffer = 0;
			uint32_t buffer_count = 0;
			uint8_t signal_async_forks = 0; // Bit g: after it, the async queue runs async_buffers[g].
			uint8_t wait_async_joins = 0; // Bit g: waits for async_buffers[g].
			bool signal_tail = false; // After it, the frame's tail begins: signals tail_semaphores (frame overlap).
		};
		LocalVector<RDD::CommandBufferID> submit_buffers;
		LocalVector<Submission> submissions;

		// Async compute: one command buffer per async group on the compute queue, each between its fork and join
		// semaphores. async_order lists the groups used this frame in the order they go to the async queue.
		RDD::CommandPoolID async_pool;
		RDD::CommandBufferID async_buffers[ASYNC_GROUP_MAX];
		// The later pieces of the acceleration structure batch's group, each its own submission after async_buffers'.
		LocalVector<RDD::CommandBufferID> async_batch_buffers;
		uint32_t async_batch_buffers_used = 0;
		RDD::SemaphoreID async_fork_semaphores[ASYNC_GROUP_MAX];
		RDD::SemaphoreID async_join_semaphores[ASYNC_GROUP_MAX];
		uint8_t async_order[ASYNC_GROUP_MAX] = {};
		uint32_t async_order_count = 0;

		// Frame overlap (async-frame-overlap.md): the submission where this frame's tail begins signals one semaphore
		// per group; the next frame's early groups wait on theirs instead of a fork, and its first submission on the
		// rest, so each is waited once. early_groups: this frame's groups that wait on the previous frame's tail.
		// Entry ASYNC_GROUP_MAX is the prefix's: the frame's leading copies that feed early groups (prefix_buffer) run on
		// prefix_group's queue after it and signal prefix_semaphore, which the first main submission waits on.
		RDD::SemaphoreID tail_semaphores[ASYNC_GROUP_MAX + 1];
		bool tail_signalled = false;
		uint8_t early_groups = 0;
		RDD::CommandBufferID prefix_buffer;
		RDD::SemaphoreID prefix_semaphore;
		int8_t prefix_group = -1; // -1: no prefix this frame.
	};

	struct WorkaroundsState {
		bool draw_list_found = false;
	};

	enum AttachmentOperation {
		// Loads or ignores if the attachment is discardable.
		ATTACHMENT_OPERATION_DEFAULT,
		// Clear the attachment to a value.
		ATTACHMENT_OPERATION_CLEAR,
		// Ignore any contents from the attachment.
		ATTACHMENT_OPERATION_IGNORE,
	};

private:
	struct InstructionList {
		LocalVector<uint8_t> data;
		LocalVector<ResourceTracker *> command_trackers;
		LocalVector<ResourceUsage> command_tracker_usages;
		BitField<RDD::PipelineStageBits> stages = {};
		BitField<RDD::BarrierAccessBits> second_access = {}; // Reads of buffers the list also uses another way (join_buffer_usages()).
		int32_t index = 0;
		bool settled_reads = false; // It reads buffers add_settled_read() left out of command_trackers.

		void clear() {
			data.clear();
			command_trackers.clear();
			command_tracker_usages.clear();
			stages.clear();
			second_access.clear();
			settled_reads = false;
		}
	};

	struct ComputeInstructionList : InstructionList {
#if defined(DEBUG_ENABLED) || defined(DEV_ENABLED)
		uint32_t breadcrumb;
#endif
	};

	struct RaytracingInstructionList : InstructionList {
		// No extra contents.
	};

	struct DrawInstructionList : InstructionList {
		FramebufferCache *framebuffer_cache = nullptr;
		RDD::RenderPassID render_pass;
		RDD::FramebufferID framebuffer;
		Rect2i region;
		LocalVector<AttachmentOperation> attachment_operations;
		LocalVector<RDD::RenderPassClearValue> attachment_clear_values;

#if defined(DEBUG_ENABLED) || defined(DEV_ENABLED)
		uint32_t breadcrumb;
#endif
		bool split_cmd_buffer = false;
	};

	struct RecordedCommandSort {
		uint32_t level = 0;
		uint32_t priority = 0;
		int32_t index = -1;

		RecordedCommandSort() = default;

		bool operator<(const RecordedCommandSort &p_other) const {
			if (level < p_other.level) {
				return true;
			} else if (level > p_other.level) {
				return false;
			}

			if (priority < p_other.priority) {
				return true;
			} else if (priority > p_other.priority) {
				return false;
			}

			return index < p_other.index;
		}
	};

	struct RecordedCommandListNode {
		int32_t command_index = -1;
		int32_t next_list_index = -1;
	};

	struct RecordedSliceListNode {
		int32_t command_index = -1;
		int32_t next_list_index = -1;
		Rect2i subresources;
		bool partial_coverage = false;
	};

	struct RecordedBottomLevelAccelerationStructureBuildCommand : RecordedCommand {
		RDD::AccelerationStructureID acceleration_structure;
		RDD::BufferID scratch_buffer;
	};

	struct RecordedTopLevelAccelerationStructureBuildCommand : RecordedCommand {
		RDD::AccelerationStructureID acceleration_structure;
		RDD::BufferID scratch_buffer;
		RDD::BufferID instance_buffer;
		uint32_t instance_offset = 0;
		uint32_t instance_count = 0;
	};

	struct RecordedMicromapBuildCommand : RecordedCommand {
		RDD::MicromapBuild build;
	};

	struct RecordedClusterBuildCommand : RecordedCommand {
		RDD::ClusterBuild build;
	};

	struct RecordedAccelerationStructureBuildBatchCommand : RecordedCommand {
		uint32_t build_count = 0;
		bool async_compute = false; // May run on the async compute queue (see set_async_compute).
		bool new_submission = false; // The next piece of the batch before it: it begins a queue submission of its own.
		bool divided = false; // A piece of a divided batch, the first one included.

		_FORCE_INLINE_ RecordedAccelerationStructureBuild *builds() {
			return reinterpret_cast<RecordedAccelerationStructureBuild *>(&this[1]);
		}

		_FORCE_INLINE_ const RecordedAccelerationStructureBuild *builds() const {
			return reinterpret_cast<const RecordedAccelerationStructureBuild *>(&this[1]);
		}
	};

	struct RecordedBufferClearCommand : RecordedCommand {
		RDD::BufferID buffer;
		uint32_t offset = 0;
		uint32_t size = 0;
	};

	struct RecordedBufferCopyCommand : RecordedCommand {
		RDD::BufferID source;
		RDD::BufferID destination;
		RDD::BufferCopyRegion region;
	};

	struct RecordedBufferGetDataCommand : RecordedCommand {
		RDD::BufferID source;
		RDD::BufferID destination;
		RDD::BufferCopyRegion region;
	};

	struct RecordedBufferUpdateCommand : RecordedCommand {
		RDD::BufferID destination;
		uint32_t buffer_copies_count = 0;

		_FORCE_INLINE_ RecordedBufferCopy *buffer_copies() {
			return reinterpret_cast<RecordedBufferCopy *>(&this[1]);
		}

		_FORCE_INLINE_ const RecordedBufferCopy *buffer_copies() const {
			return reinterpret_cast<const RecordedBufferCopy *>(&this[1]);
		}
	};

	struct RecordedDriverCallbackCommand : RecordedCommand {
		RDD::DriverCallback callback;
		void *userdata = nullptr;
	};

	struct RecordedRaytracingListCommand : RecordedCommand {
		uint32_t instruction_data_size = 0;

		_FORCE_INLINE_ uint8_t *instruction_data() {
			return reinterpret_cast<uint8_t *>(&this[1]);
		}

		_FORCE_INLINE_ const uint8_t *instruction_data() const {
			return reinterpret_cast<const uint8_t *>(&this[1]);
		}
	};

	struct RecordedComputeListCommand : RecordedCommand {
		uint32_t instruction_data_size = 0;
		uint32_t breadcrumb = 0;

		_FORCE_INLINE_ uint8_t *instruction_data() {
			return reinterpret_cast<uint8_t *>(&this[1]);
		}

		_FORCE_INLINE_ const uint8_t *instruction_data() const {
			return reinterpret_cast<const uint8_t *>(&this[1]);
		}
	};

	struct RecordedDrawListCommand : RecordedCommand {
		FramebufferCache *framebuffer_cache = nullptr;
		RDD::FramebufferID framebuffer;
		RDD::RenderPassID render_pass;
		uint32_t instruction_data_size = 0;
		RDD::CommandBufferType command_buffer_type;
		Rect2i region;
		uint32_t clear_values_count = 0;
		uint32_t trackers_count = 0;

#if defined(DEBUG_ENABLED) || defined(DEV_ENABLED)
		uint32_t breadcrumb = 0;
#endif
		bool split_cmd_buffer = false;

		_FORCE_INLINE_ RDD::RenderPassClearValue *clear_values() {
			return reinterpret_cast<RDD::RenderPassClearValue *>(&this[1]);
		}

		_FORCE_INLINE_ const RDD::RenderPassClearValue *clear_values() const {
			return reinterpret_cast<const RDD::RenderPassClearValue *>(&this[1]);
		}

		_FORCE_INLINE_ ResourceTracker **trackers() {
			return reinterpret_cast<ResourceTracker **>(&clear_values()[clear_values_count]);
		}

		_FORCE_INLINE_ ResourceTracker *const *trackers() const {
			return reinterpret_cast<ResourceTracker *const *>(&clear_values()[clear_values_count]);
		}

		_FORCE_INLINE_ RDD::AttachmentLoadOp *load_ops() {
			return reinterpret_cast<RDD::AttachmentLoadOp *>(&trackers()[trackers_count]);
		}

		_FORCE_INLINE_ const RDD::AttachmentLoadOp *load_ops() const {
			return reinterpret_cast<const RDD::AttachmentLoadOp *>(&trackers()[trackers_count]);
		}

		_FORCE_INLINE_ RDD::AttachmentStoreOp *store_ops() {
			return reinterpret_cast<RDD::AttachmentStoreOp *>(&load_ops()[trackers_count]);
		}

		_FORCE_INLINE_ const RDD::AttachmentStoreOp *store_ops() const {
			return reinterpret_cast<const RDD::AttachmentStoreOp *>(&load_ops()[trackers_count]);
		}

		_FORCE_INLINE_ uint8_t *instruction_data() {
			return reinterpret_cast<uint8_t *>(&store_ops()[trackers_count]);
		}

		_FORCE_INLINE_ const uint8_t *instruction_data() const {
			return reinterpret_cast<const uint8_t *>(&store_ops()[trackers_count]);
		}
	};

	struct RecordedTextureClearColorCommand : RecordedCommand {
		RDD::TextureID texture;
		RDD::TextureSubresourceRange range;
		Color color;
	};

	struct RecordedTextureClearDepthStencilCommand : RecordedCommand {
		RDD::TextureID texture;
		RDD::TextureSubresourceRange range;
		float depth;
		uint8_t stencil;
	};

	struct RecordedTextureCopyCommand : RecordedCommand {
		RDD::TextureID to_texture;
		uint32_t texture_copies_count = 0;

		_FORCE_INLINE_ TextureCopy *texture_copies() {
			return reinterpret_cast<TextureCopy *>(&this[1]);
		}

		_FORCE_INLINE_ const TextureCopy *texture_copies() const {
			return reinterpret_cast<const TextureCopy *>(&this[1]);
		}
	};

	struct RecordedTextureGetDataCommand : RecordedCommand {
		RDD::TextureID from_texture;
		RDD::BufferID to_buffer;
		uint32_t buffer_texture_copy_regions_count = 0;

		_FORCE_INLINE_ RDD::BufferTextureCopyRegion *buffer_texture_copy_regions() {
			return reinterpret_cast<RDD::BufferTextureCopyRegion *>(&this[1]);
		}

		_FORCE_INLINE_ const RDD::BufferTextureCopyRegion *buffer_texture_copy_regions() const {
			return reinterpret_cast<const RDD::BufferTextureCopyRegion *>(&this[1]);
		}
	};

	struct RecordedTextureResolveCommand : RecordedCommand {
		RDD::TextureID from_texture;
		RDD::TextureID to_texture;
		uint32_t src_layer = 0;
		uint32_t src_mipmap = 0;
		uint32_t dst_layer = 0;
		uint32_t dst_mipmap = 0;
	};

	struct RecordedTextureUpdateCommand : RecordedCommand {
		RDD::TextureID to_texture;
		uint32_t buffer_to_texture_copies_count = 0;

		_FORCE_INLINE_ RecordedBufferToTextureCopy *buffer_to_texture_copies() {
			return reinterpret_cast<RecordedBufferToTextureCopy *>(&this[1]);
		}

		_FORCE_INLINE_ const RecordedBufferToTextureCopy *buffer_to_texture_copies() const {
			return reinterpret_cast<const RecordedBufferToTextureCopy *>(&this[1]);
		}
	};

	struct RecordedCaptureTimestampCommand : RecordedCommand {
		RDD::QueryPoolID pool;
		uint32_t index = 0;
		// With RD_PIPELINE_STATS: the pipeline statistics query of the same index starts here (and the one before ends),
		// so query i counts the work between timestamps i and i + 1.
		RDD::QueryPoolID statistics_pool;
	};

	struct DrawListBindIndexBufferInstruction : DrawListInstruction {
		RDD::BufferID buffer;
		RenderingDeviceCommons::IndexBufferFormat format;
		uint32_t offset = 0;
	};

	struct DrawListBindPipelineInstruction : DrawListInstruction {
		RDD::PipelineID pipeline;
	};

	struct DrawListBindUniformSetsInstruction : DrawListInstruction {
		RDD::ShaderID shader;
		uint32_t first_set_index = 0;
		uint32_t set_count = 0;
		uint32_t dynamic_offsets_mask = 0u;

		_FORCE_INLINE_ RDD::UniformSetID *uniform_set_ids() {
			return reinterpret_cast<RDD::UniformSetID *>(&this[1]);
		}

		_FORCE_INLINE_ const RDD::UniformSetID *uniform_set_ids() const {
			return reinterpret_cast<const RDD::UniformSetID *>(&this[1]);
		}
	};

	struct DrawListBindVertexBuffersInstruction : DrawListInstruction {
		uint32_t vertex_buffers_count = 0;
		uint64_t dynamic_offsets_mask = 0;

		_FORCE_INLINE_ RDD::BufferID *vertex_buffers() {
			return reinterpret_cast<RDD::BufferID *>(&this[1]);
		}

		_FORCE_INLINE_ const RDD::BufferID *vertex_buffers() const {
			return reinterpret_cast<const RDD::BufferID *>(&this[1]);
		}

		_FORCE_INLINE_ uint64_t *vertex_buffer_offsets() {
			return reinterpret_cast<uint64_t *>(&vertex_buffers()[vertex_buffers_count]);
		}

		_FORCE_INLINE_ const uint64_t *vertex_buffer_offsets() const {
			return reinterpret_cast<const uint64_t *>(&vertex_buffers()[vertex_buffers_count]);
		}
	};

	struct DrawListClearAttachmentsInstruction : DrawListInstruction {
		uint32_t attachments_clear_count = 0;
		uint32_t attachments_clear_rect_count = 0;

		_FORCE_INLINE_ RDD::AttachmentClear *attachments_clear() {
			return reinterpret_cast<RDD::AttachmentClear *>(&this[1]);
		}

		_FORCE_INLINE_ const RDD::AttachmentClear *attachments_clear() const {
			return reinterpret_cast<const RDD::AttachmentClear *>(&this[1]);
		}

		_FORCE_INLINE_ Rect2i *attachments_clear_rect() {
			return reinterpret_cast<Rect2i *>(&attachments_clear()[attachments_clear_count]);
		}

		_FORCE_INLINE_ const Rect2i *attachments_clear_rect() const {
			return reinterpret_cast<const Rect2i *>(&attachments_clear()[attachments_clear_count]);
		}
	};

	struct DrawListDrawInstruction : DrawListInstruction {
		uint32_t vertex_count = 0;
		uint32_t instance_count = 0;
	};

	struct DrawListDrawIndexedInstruction : DrawListInstruction {
		uint32_t index_count = 0;
		uint32_t instance_count = 0;
		uint32_t first_index = 0;
	};

	struct DrawListDrawIndirectInstruction : DrawListInstruction {
		RDD::BufferID buffer;
		uint32_t offset = 0;
		uint32_t draw_count = 0;
		uint32_t stride = 0;
	};

	struct DrawListDrawMeshTasksInstruction : DrawListInstruction {
		uint32_t group_count[3] = {};
	};

	struct DrawListDrawIndexedIndirectInstruction : DrawListInstruction {
		RDD::BufferID buffer;
		uint32_t offset = 0;
		uint32_t draw_count = 0;
		uint32_t stride = 0;
	};

	struct DrawListDrawIndexedIndirectCountInstruction : DrawListInstruction {
		RDD::BufferID buffer;
		uint32_t offset = 0;
		RDD::BufferID count_buffer; // Holds the count at count_offset (may be buffer).
		uint32_t count_offset = 0;
		uint32_t max_draw_count = 0;
		uint32_t stride = 0;
	};

	struct DrawListEndRenderPassInstruction : DrawListInstruction {
		// No contents.
	};

	struct DrawListExecuteCommandsInstruction : DrawListInstruction {
		RDD::CommandBufferID command_buffer;
	};

	struct DrawListSetPushConstantInstruction : DrawListInstruction {
		uint32_t size = 0;
		RDD::ShaderID shader;

		_FORCE_INLINE_ uint8_t *data() {
			return reinterpret_cast<uint8_t *>(&this[1]);
		}

		_FORCE_INLINE_ const uint8_t *data() const {
			return reinterpret_cast<const uint8_t *>(&this[1]);
		}
	};

	struct DrawListNextSubpassInstruction : DrawListInstruction {
		RDD::CommandBufferType command_buffer_type;
	};

	struct DrawListSetBlendConstantsInstruction : DrawListInstruction {
		Color color;
	};

	struct DrawListSetLineWidthInstruction : DrawListInstruction {
		float width;
	};

	struct DrawListSetScissorInstruction : DrawListInstruction {
		Rect2i rect;
	};

	struct DrawListSetViewportInstruction : DrawListInstruction {
		Rect2i rect;
	};

	struct DrawListUniformSetPrepareForUseInstruction : DrawListInstruction {
		RDD::UniformSetID uniform_set;
		RDD::ShaderID shader;
		uint32_t set_index = 0;
	};

	struct RaytracingListBuildAccelerationStructureInstruction : RaytracingListInstruction {
		RDD::AccelerationStructureID acceleration_structure;
		RDD::AccelerationStructureType acceleration_structure_type;
	};

	struct RaytracingListBindPipelineInstruction : RaytracingListInstruction {
		RDD::RaytracingPipelineID pipeline;
	};

	struct RaytracingListBindUniformSetInstruction : RaytracingListInstruction {
		RDD::UniformSetID uniform_set;
		RDD::ShaderID shader;
		uint32_t set_index = 0;
	};

	struct RaytracingListSetPushConstantInstruction : RaytracingListInstruction {
		uint32_t size = 0;
		RDD::ShaderID shader;

		_FORCE_INLINE_ uint8_t *data() {
			return reinterpret_cast<uint8_t *>(&this[1]);
		}

		_FORCE_INLINE_ const uint8_t *data() const {
			return reinterpret_cast<const uint8_t *>(&this[1]);
		}
	};

	struct RaytracingListTraceRaysInstruction : RaytracingListInstruction {
		RDD::ShaderBindingTable raygen_sbt;
		RDD::ShaderBindingTable miss_sbt;
		RDD::ShaderBindingTable hit_sbt;
		RDD::ShaderBindingTable callable_sbt;
		uint32_t width = 0;
		uint32_t height = 0;
		uint32_t depth = 0;
	};

	struct RaytracingListUniformSetPrepareForUseInstruction : RaytracingListInstruction {
		RDD::UniformSetID uniform_set;
		RDD::ShaderID shader;
		uint32_t set_index = 0;
	};

	struct ComputeListBindPipelineInstruction : ComputeListInstruction {
		RDD::PipelineID pipeline;
	};

	struct ComputeListBindUniformSetsInstruction : ComputeListInstruction {
		RDD::ShaderID shader;
		uint32_t first_set_index = 0;
		uint32_t set_count = 0;
		uint32_t dynamic_offsets_mask = 0u;

		_FORCE_INLINE_ RDD::UniformSetID *uniform_set_ids() {
			return reinterpret_cast<RDD::UniformSetID *>(&this[1]);
		}

		_FORCE_INLINE_ const RDD::UniformSetID *uniform_set_ids() const {
			return reinterpret_cast<const RDD::UniformSetID *>(&this[1]);
		}
	};

	struct ComputeListDispatchInstruction : ComputeListInstruction {
		uint32_t x_groups = 0;
		uint32_t y_groups = 0;
		uint32_t z_groups = 0;
	};

	struct ComputeListDispatchIndirectInstruction : ComputeListInstruction {
		RDD::BufferID buffer;
		uint32_t offset = 0;
	};

	struct ComputeListSetPushConstantInstruction : ComputeListInstruction {
		uint32_t size = 0;
		RDD::ShaderID shader;

		_FORCE_INLINE_ uint8_t *data() {
			return reinterpret_cast<uint8_t *>(&this[1]);
		}

		_FORCE_INLINE_ const uint8_t *data() const {
			return reinterpret_cast<const uint8_t *>(&this[1]);
		}
	};

	struct ComputeListUniformSetPrepareForUseInstruction : ComputeListInstruction {
		RDD::UniformSetID uniform_set;
		RDD::ShaderID shader;
		uint32_t set_index = 0;
	};

	// A barrier a command waits behind, and whether a draw list's vertex work is what waits.
	template <typename T>
	struct RecordedBarrier : public T {
		bool pre_raster = false;
	};

	struct BarrierGroup {
		BitField<RDD::PipelineStageBits> src_stages = {};
		BitField<RDD::PipelineStageBits> dst_stages = {};
		RDD::MemoryAccessBarrier memory_barrier;
		LocalVector<RDD::TextureBarrier> normalization_barriers;
		LocalVector<RDD::TextureBarrier> transition_barriers;
#if USE_BUFFER_BARRIERS
		LocalVector<RDD::BufferBarrier> buffer_barriers;
#endif
		LocalVector<RDD::AccelerationStructureBarrier> acceleration_structure_barriers;

		void clear() {
			src_stages.clear();
			dst_stages.clear();
			memory_barrier.src_access.clear();
			memory_barrier.dst_access.clear();
			normalization_barriers.clear();
			transition_barriers.clear();
#if USE_BUFFER_BARRIERS
			buffer_barriers.clear();
#endif
			acceleration_structure_barriers.clear();
		}
	};

	struct SecondaryCommandBuffer {
		LocalVector<uint8_t> instruction_data;
		RDD::CommandBufferID command_buffer;
		RDD::CommandPoolID command_pool;
		RDD::RenderPassID render_pass;
		RDD::FramebufferID framebuffer;
		WorkerThreadPool::TaskID task;
	};

	struct Frame {
		TightLocalVector<SecondaryCommandBuffer> secondary_command_buffers;
		uint32_t secondary_command_buffers_used = 0;
	};

	RDD *driver = nullptr;
	RDD::DriverWorkarounds driver_workarounds;
	RenderPassCreationFunction render_pass_creation_function = nullptr;
	int64_t tracking_frame = 0;
	static constexpr int64_t SETTLED_FRAMES = 8; // More than any frame queue holds.
	LocalVector<int32_t> settled_read_commands; // This frame's lists with settled reads.
	int64_t address_reads = 0; // PERF_ADDRESS_READS and its settled part, this frame so far.
	int64_t address_reads_settled = 0;
	bool settled_reads_enabled = true;
	LocalVector<uint8_t> command_data;
	LocalVector<uint32_t> command_data_offsets;
	bool pass_overlap = true;
	LocalVector<RecordedBarrier<RDD::TextureBarrier>> command_normalization_barriers;
	LocalVector<RecordedBarrier<RDD::TextureBarrier>> command_transition_barriers;
	LocalVector<RecordedBarrier<RDD::BufferBarrier>> command_buffer_barriers;
	LocalVector<RecordedBarrier<RDD::AccelerationStructureBarrier>> command_acceleration_structure_barriers;
	LocalVector<char> command_label_chars;
	LocalVector<Color> command_label_colors;
	LocalVector<uint32_t> command_label_offsets;
	int32_t command_label_index = -1;
	LocalVector<int32_t> command_label_stack; // The labels around the current one.
	String unlabelled_list_name; // The current compute list's shader, while no label is open (name_compute_list).
	DrawInstructionList draw_instruction_list;
	ComputeInstructionList compute_instruction_list;
	RaytracingInstructionList raytracing_instruction_list;
	uint32_t command_count = 0;
	uint32_t command_label_count = 0;
	LocalVector<RecordedCommandListNode> command_list_nodes;
	LocalVector<RecordedSliceListNode> read_slice_list_nodes;
	LocalVector<RecordedSliceListNode> write_slice_list_nodes;
	// Discardable attachments (and their parents) drawn to by the graph being recorded, and those a graph flushed in the
	// middle of this frame stored: see carry_discardable_attachments(). Compared, never read through: they may be freed.
	LocalVector<const ResourceTracker *> discardable_attachments;
	HashSet<const ResourceTracker *> carried_attachments;
	int32_t command_timestamp_index = -1;
	int32_t command_synchronization_index = -1;
	LocalVector<int32_t> frame_compute_list_commands; // Compute lists recorded this frame, waited on by ray tracing lists.
	bool command_synchronization_pending = false;
	BarrierGroup barrier_group;
	struct ParallelSegment {
		uint32_t first_level = 0;
		uint32_t level_count = 0;
		uint32_t part = 0; // Main queue submission: one per stretch of levels between async forks and joins.
		RDD::CommandBufferID command_buffer;
		RDD::CommandPoolID command_pool; // Empty for the segment recorded into the frame's main command buffer.
		bool on_calling_thread = false;
		BarrierGroup barrier_group;
	};
	struct ParallelRecording {
		const RecordedCommandSort *sorted_commands = nullptr;
		const uint32_t *level_starts = nullptr; // level_count + 1 entries.
		ParallelSegment *segments = nullptr;
		const uint32_t *worker_segments = nullptr;
		bool full_barriers = false;
	};
	RDD::CommandQueueFamilyID command_queue_family;
	RDD::CommandQueueFamilyID async_compute_queue_family;
	bool async_compute = false;
	int8_t async_scope = -1; // Group that commands recorded now may join (set_async_scope), -1 for none.
	bool engine_order = true; // Order each level's commands for the fewest engine class changes (set_engine_order).
	bool async_fill = false; // Move main queue commands with slack beside the async groups (set_async_fill).
	bool async_builds_beside_draws = false; // Structure builds with no draw beside them stay on the main queue (set_async_builds_beside_draws).
	bool async_quiet = false; // Keep main queue copies and dispatches out of the async windows (set_async_quiet).
	// Frame overlap (async-frame-overlap.md): async groups with no main queue producer start at the previous frame's
	// tail (mark_frame_tail: before the upscale and Ray Reconstruction), beside that tail, when they touch nothing it
	// uses. Tracker sets per frame (current, previous): the main queue commands recorded after the mark, and each
	// group's commands.
	bool frame_overlap = false;
	int32_t frame_tail_command_index = -1;
	uint32_t batch_pieces = 0; // Commands of this frame with RecordedAccelerationStructureBuildBatchCommand::new_submission.
	uint32_t divided_batches = 0; // Recorded in this frame.
	uint32_t tracker_set_current = 0;
	HashSet<ResourceTracker *> tail_trackers[2];
	HashSet<ResourceTracker *> group_trackers[2][ASYNC_GROUP_MAX];
	bool previous_tail_valid = false; // The previous frame was planned with a tail cut.
	bool current_tail_valid = false;
	uint8_t previous_late_groups = 0; // The previous frame's groups that joined after its tail cut.
	uint8_t current_late_groups = 0;
	uint8_t group_lanes[ASYNC_GROUP_MAX] = {}; // The hardware queue each group runs on (set_async_group_lanes).
	uint64_t stats_early_groups = 0;
	uint64_t stats_hoisted_commands = 0;
	// Barrier load (RD_GRAPH_STATS): graph levels (each one waits for the one before), full barriers, and copy/compute
	// ping-pongs (a copy-only level next to a compute-only one: small per-dispatch uploads), summed and per-frame max.
	uint64_t stats_graph_levels = 0;
	uint64_t stats_full_barriers = 0;
	uint64_t stats_ping_pongs = 0;
	uint64_t stats_engine_switches = 0; // Changes of engine class between consecutive commands, in recording order.
	uint64_t stats_engine_switches_default = 0; // The same for the per-level type order with the boost (engine_order off).
	uint32_t stats_engine_switches_max = 0;
	uint32_t stats_graph_levels_max = 0;
	uint32_t stats_full_barriers_max = 0;
	uint32_t stats_ping_pongs_max = 0;
	bool list_names = false; // GPU markers on: name commands recorded outside any label after their shader or buffer.
	// Per command of this frame: it touches what the previous frame's tail or late groups used (frame overlap prefix).
	LocalVector<uint8_t> command_tail_conflict;
	struct AsyncScopeCommand {
		int32_t command_index = -1;
		int8_t group = -1;
	};
	LocalVector<AsyncScopeCommand> async_scope_commands; // This frame's commands recorded in an async scope.
	// Per command this frame: the async scope group it was recorded in, plus one (0: none). While sky_scope_detached is set, for the screen sky's (ASYNC_GROUP_SCOPE_SKY_SCREEN),
	// timestamps and full barriers recorded outside any scope don't wait for those (docs/ideas/pt-sky-after-trace.md):
	// they write only tracked textures, so their readers find them by their own edges, and the path tracer's trace
	// (between timestamps and behind a full barrier) runs beside them. Plain synchronizations (a buffer turning
	// mutable) still wait for them.
	LocalVector<uint8_t> command_scope_group;
	// Async-aware profiling (RD_PROFILE_ASYNC=1): timestamps recorded in a scope go on its queue and order only its
	// commands; the main queue's timestamps don't wait for scope commands. Per group, its last such timestamp.
	bool profile_async = false;
	static_assert(ASYNC_GROUP_MAX == 5, "scope_timestamp_index's initializer.");
	int32_t scope_timestamp_index[ASYNC_GROUP_MAX] = { -1, -1, -1, -1, -1 };
	void _add_scope_command(int32_t p_command_index);
	bool synchronization_from_full_barrier = false;
	bool sky_scope_detached = false; // The screen sky's group (ASYNC_GROUP_SCOPE_SKY_SCREEN).
	bool sky_band_detached = false; // The sky group (ASYNC_GROUP_SCOPE): the radiance map's time-sliced band.
	bool replay_allows_split = true; // False while a planned frame records: split draw lists stay in their segment.
	bool parallel_recording = false;
	bool pipeline_statistics = false;
	RDD::QueryPoolID statistics_active_pool; // The open pipeline statistics query, if any.
	uint32_t statistics_active_index = 0;
	void _end_statistics_query(RDD::CommandBufferID p_command_buffer);
	uint64_t parallel_recording_min_segment_bytes = 0;
	bool stats_logging = false;
	bool stats_overlap_details = false;
	bool stats_critical_chains = false;
	// Pass census (RD_PASS_CENSUS=N): per labelled pass (labels need --gpu-markers), the draw and compute lists,
	// direct and indirect draws, dispatches, pipeline binds and pipeline barrier calls recorded, printed every N frames
	// as a per-frame mean. Finds where a front-end bound frame spends its commands. Also the bytes of the attachments each
	// pass loads and stores, which is what a tile based GPU moves between its tiles and main memory (textures, geometry and
	// compute come on top).
	struct CensusRow {
		uint64_t lists = 0;
		uint64_t draws = 0;
		uint64_t indirect_calls = 0;
		uint64_t indirect_draws = 0;
		uint64_t dispatches = 0;
		uint64_t pipeline_binds = 0;
		uint64_t barrier_calls = 0;
		uint64_t full_barrier_calls = 0;
		uint64_t threads = 0; // Of direct dispatches.
		uint64_t load_bytes = 0; // Attachments read into and written out of tile memory: on a phone, traffic to main memory.
		uint64_t store_bytes = 0;
	};
	uint32_t census_period = 0;
	uint32_t census_frames = 0;
	HashMap<String, CensusRow> census_rows;
	BinaryMutex census_mutex;
	CensusRow census_list; // The draw or compute list being recorded.
	String _census_label(int32_t p_label_index) const;
	void _census_add_list(bool p_compute);
	void _census_add_attachments();
	void _census_print();
	uint64_t stats_frames = 0;
	uint32_t stats_interval = 120; // Frames between two reports (RD_GRAPH_STATS_EVERY).
	uint64_t stats_planned_frames = 0;
	uint64_t stats_segments = 0;
	uint64_t stats_async_frames = 0;
	uint64_t stats_async_scope_frames = 0; // Frames whose async scope group ran on the async queue.
	uint64_t stats_async_scope_missed = 0; // Frames with an async scope whose group stayed on the main queue.
	uint64_t stats_async_scope_levels = 0; // Main queue levels between the scope group's fork and join, summed.
	uint64_t stats_levels = 0; // Main queue levels of the frames with the scope group, summed.
	uint64_t stats_builds_kept = 0; // Frames whose structure builds stayed on the main queue (async_builds_beside_draws).
	uint64_t stats_quiet_levels = 0; // Main queue levels a fork was moved past (async_quiet), summed.
	uint64_t stats_fill_moved = 0; // Main queue commands moved beside an async group (async_fill), summed.
	uint64_t stats_lighting_frames = 0; // Frames whose fog or screen-space group ran on the async queue.
	uint64_t stats_recorded_bytes = 0;
	SafeNumeric<uint64_t> stats_segment_usec; // Sum over segments of their own recording time (parallel work).
	uint64_t stats_record_usec = 0; // Replay of all frames (planned or not), from the sorted graph to recorded buffers.
	ParallelRecording parallel_recording_state;
	bool driver_honors_barriers : 1;
	bool driver_clears_with_copy_engine : 1;
	bool driver_buffers_require_transitions : 1;
	WorkaroundsState workarounds_state;
	TightLocalVector<Frame> frames;
	uint32_t frame = 0;

#ifdef DEV_ENABLED
	RBMap<ResourceTracker *, uint32_t> write_dependency_counters;
#endif

	static String _usage_to_string(ResourceUsage p_usage);
	static bool _is_write_usage(ResourceUsage p_usage);
	static void _add_list_second_usage(InstructionList &r_list, ResourceTracker *p_tracker, ResourceUsage &r_list_usage, ResourceUsage p_usage);
	static void _add_list_second_access(const InstructionList &p_list, RecordedCommand *r_command);
	static RDD::TextureLayout _usage_to_image_layout(ResourceUsage p_usage);
	static RDD::BarrierAccessBits _usage_to_access_bits(ResourceUsage p_usage);
	bool _check_command_intersection(ResourceTracker *p_resource_tracker, int32_t p_previous_command_index, int32_t p_command_index) const;
	bool _check_command_partial_coverage(ResourceTracker *p_resource_tracker, int32_t p_command_index) const;
	int32_t _add_to_command_list(int32_t p_command_index, int32_t p_list_index);
	void _add_adjacent_command(int32_t p_previous_command_index, int32_t p_command_index, RecordedCommand *r_command);
	void _add_adjacent_command(int32_t p_previous_command_index, int32_t p_command_index, BitField<RDD::PipelineStageBits> p_stages, BitField<RDD::PipelineStageBits> &r_previous_stages);
	static BitField<RDD::PipelineStageBits> _stages_after_pre_raster(BitField<RDD::PipelineStageBits> p_stages);
	int32_t _add_to_slice_read_list(int32_t p_command_index, Rect2i p_subresources, int32_t p_list_index);
	int32_t _add_to_write_list(int32_t p_command_index, Rect2i p_subresources, int32_t p_list_index, bool p_partial_coverage);
	RecordedCommand *_allocate_command(uint32_t p_command_size, int32_t &r_command_index);
	DrawListInstruction *_allocate_draw_list_instruction(uint32_t p_instruction_size);
	ComputeListInstruction *_allocate_compute_list_instruction(uint32_t p_instruction_size);
	void _check_discardable_attachment_dependency(ResourceTracker *p_resource_tracker, int32_t p_previous_command_index, int32_t p_command_index);
	RaytracingListInstruction *_allocate_raytracing_list_instruction(uint32_t p_instruction_size);
	void _add_command_to_graph(ResourceTracker **p_resource_trackers, ResourceUsage *p_resource_usages, uint32_t p_resource_count, int32_t p_command_index, RecordedCommand *r_command);
	void _track_barrier_visibility(ResourceTracker *p_root_tracker, bool p_slice, bool p_has_barrier, BitField<RDD::PipelineStageBits> p_stages, BitField<RDD::PipelineStageBits> p_previous_stages, ResourceUsage p_usage, int32_t p_command_index, RecordedCommand *r_command, BitField<RDD::PipelineStageBits> &r_previous_stages, RDD::MemoryAccessBarrier &r_memory_barrier);
	void _add_texture_barrier_to_command(RDD::TextureID p_texture_id, BitField<RDD::BarrierAccessBits> p_src_access, BitField<RDD::BarrierAccessBits> p_dst_access, ResourceUsage p_prev_usage, ResourceUsage p_next_usage, RDD::TextureSubresourceRange p_subresources, bool p_pre_raster, LocalVector<RecordedBarrier<RDD::TextureBarrier>> &r_barrier_vector, int32_t &r_barrier_index, int32_t &r_barrier_count);
#if USE_BUFFER_BARRIERS
	void _add_buffer_barrier_to_command(RDD::BufferID p_buffer_id, BitField<RDD::BarrierAccessBits> p_src_access, BitField<RDD::BarrierAccessBits> p_dst_access, bool p_pre_raster, int32_t &r_barrier_index, int32_t &r_barrier_count);
#endif
	void _add_acceleration_structure_barrier_to_command(RDD::AccelerationStructureID p_acceleration_structure_id, BitField<RDD::BarrierAccessBits> p_src_access, BitField<RDD::BarrierAccessBits> p_dst_access, bool p_pre_raster, LocalVector<RecordedBarrier<RDD::AccelerationStructureBarrier>> &r_barrier_vector, int32_t &r_barrier_index, int32_t &r_barrier_count);
	void _run_compute_list_command(RDD::CommandBufferID p_command_buffer, const uint8_t *p_instruction_data, uint32_t p_instruction_data_size);
	void _get_draw_list_render_pass_and_framebuffer(const RecordedDrawListCommand *p_draw_list_command, RDD::RenderPassID &r_render_pass, RDD::FramebufferID &r_framebuffer);
	void _run_raytracing_list_command(RDD::CommandBufferID p_command_buffer, const uint8_t *p_instruction_data, uint32_t p_instruction_data_size);
	void _run_acceleration_structure_build_batch(RDD::CommandBufferID p_command_buffer, const RecordedAccelerationStructureBuild *p_builds, uint32_t p_build_count);
	void _run_draw_list_command(RDD::CommandBufferID p_command_buffer, const uint8_t *p_instruction_data, uint32_t p_instruction_data_size);
	void _add_draw_list_begin(FramebufferCache *p_framebuffer_cache, RDD::RenderPassID p_render_pass, RDD::FramebufferID p_framebuffer, Rect2i p_region, VectorView<AttachmentOperation> p_attachment_operations, VectorView<RDD::RenderPassClearValue> p_attachment_clear_values, BitField<RDD::PipelineStageBits> p_stages, uint32_t p_breadcrumb, bool p_split_cmd_buffer);
	void _run_secondary_command_buffer_task(const SecondaryCommandBuffer *p_secondary);
	void _wait_for_secondary_command_buffer_tasks();
	void _run_render_commands(int32_t p_level, const RecordedCommandSort *p_sorted_commands, uint32_t p_sorted_commands_count, RDD::CommandBufferID &r_command_buffer, CommandBufferPool &r_command_buffer_pool, int32_t &r_current_label_index, int32_t &r_current_label_level);
	void _run_label_command_change(RDD::CommandBufferID p_command_buffer, int32_t p_new_label_index, int32_t p_new_level, bool p_ignore_previous_value, bool p_use_label_for_empty, const RecordedCommandSort *p_sorted_commands, uint32_t p_sorted_commands_count, int32_t &r_current_label_index, int32_t &r_current_label_level);
	void _boost_priority_for_render_commands(RecordedCommandSort *p_sorted_commands, uint32_t p_sorted_commands_count, uint32_t &r_boosted_priority);
	// Engine order (barrier-load.md): the hardware engine class a command runs on (copy, graphics, compute, callback),
	// or ENGINE_NONE for timestamps and full barriers, which switch nothing.
	enum EngineClass : uint8_t {
		ENGINE_COPY,
		ENGINE_GRAPHICS,
		ENGINE_COMPUTE,
		ENGINE_CALLBACK,
		ENGINE_CLASS_MAX,
		ENGINE_NONE = ENGINE_CLASS_MAX,
	};
	EngineClass _engine_class(RecordedCommand::Type p_type) const;
	void _order_levels_by_engine(LocalVector<RecordedCommandSort> &r_sorted_commands, const LocalVector<uint32_t> &p_level_starts);
	uint32_t _count_engine_switches(const LocalVector<RecordedCommandSort> &p_sorted_commands, const LocalVector<uint32_t> &p_level_starts) const;
	void _group_barriers_for_render_commands(RDD::CommandBufferID p_command_buffer, const RecordedCommandSort *p_sorted_commands, uint32_t p_sorted_commands_count, bool p_full_memory_barrier, BarrierGroup &r_barrier_group, bool p_async_queue = false);
	enum BarrierPart {
		BARRIER_PART_ALL,
		BARRIER_PART_PRE_RASTER,
		BARRIER_PART_REST,
	};
	void _record_barriers_part(RDD::CommandBufferID p_command_buffer, const RecordedCommandSort *p_sorted_commands, uint32_t p_sorted_commands_count, bool p_full_memory_barrier, BarrierGroup &r_barrier_group, bool p_async_queue, BarrierPart p_part);
	bool _record_planned_frame(LocalVector<RecordedCommandSort> &r_sorted_commands, LocalVector<uint32_t> &r_level_starts, bool p_full_barriers, RDD::CommandBufferID p_main_command_buffer, CommandBufferPool &r_command_buffer_pool);
	void _record_parallel_segment(ParallelSegment &r_segment);
	void _record_parallel_segment_task(uint32_t p_index, ParallelRecording *p_state);
	void _print_render_commands(const RecordedCommandSort *p_sorted_commands, uint32_t p_sorted_commands_count);
	void _print_draw_list(const uint8_t *p_instruction_data, uint32_t p_instruction_data_size);
	void _print_compute_list(const uint8_t *p_instruction_data, uint32_t p_instruction_data_size);
	void _print_raytracing_list(const uint8_t *p_instruction_data, uint32_t p_instruction_data_size);

public:
	RenderingDeviceGraph();
	~RenderingDeviceGraph();
	// Replay the sorted frame into several primary command buffers on worker threads (UE RDG "parallel execute",
	// the multiple-primaries option of Godot's render graph article). Commands, barriers and their order are
	// unchanged; only the command buffer boundaries move, at level boundaries.
	// p_min_segment_bytes: recorded bytes a segment needs before the next level starts a new one (0: the default).
	void set_parallel_recording(bool p_enabled, uint64_t p_min_segment_bytes = 0) {
		parallel_recording = p_enabled;
		parallel_recording_min_segment_bytes = p_min_segment_bytes;
	}
	// Run the frame's first acceleration structure build batch marked async on a compute queue of this family
	// (Frostbite/RDG opt-in async compute): the main queue signals after the levels before it and waits before the
	// first level that depends on it. An empty family turns it off.
	void set_async_compute(RDD::CommandQueueFamilyID p_family) {
		async_compute_queue_family = p_family;
		async_compute = bool(p_family);
	}
	bool is_async_compute() const { return async_compute; }
	// Compute lists, copies, buffer updates and clears recorded while on form the frame's async scope group: on the
	// async queue with their own fork and join when the frame's graph allows it (see _record_planned_frame).
	// p_group is ASYNC_GROUP_SCOPE or a later scope group; each forms its own group (and, in RenderingDevice, runs on
	// its own async queue where the hardware has several).
	void set_async_scope(bool p_enabled, AsyncGroup p_group = ASYNC_GROUP_SCOPE) { async_scope = p_enabled && async_compute && p_group >= ASYNC_GROUP_SCOPE && p_group < ASYNC_GROUP_MAX ? int8_t(p_group) : int8_t(-1); }
	// Timestamps and full barriers recorded from now on, outside any scope, leave this frame's sky scope commands out
	// of what they wait for (see command_scope_group). Cleared at the end of the frame.
	void set_sky_scope_detached(bool p_screen, bool p_band) {
		sky_scope_detached = p_screen;
		sky_band_detached = p_band;
	}
	void set_profile_async(bool p_enabled) { profile_async = p_enabled; }
	bool is_profile_async() const { return profile_async; }
	// The async scope group commands recorded now join (-1: none).
	int32_t get_async_scope() const { return async_scope; }
	// ALAP placement (async-lighting.md): in a planned frame with async groups, a main queue command that runs before a
	// group's fork, feeds no async group, and whose readers all come at or after that fork moves to the fork's level,
	// so the main queue has work beside the group.
	void set_async_fill(bool p_enabled) { async_fill = p_enabled; }
	// Engine order (barrier-load.md): order the commands of each level so the frame changes between copy, draw and
	// dispatch work as few times as it can (each change is a wait for idle on NVIDIA before Blackwell).
	void set_engine_order(bool p_enabled) { engine_order = p_enabled; }
	void set_async_quiet(bool p_enabled) { async_quiet = p_enabled; }
	// Structure builds go to the async queue only in a frame whose main queue has draws to run beside them (frame-graph.md).
	void set_async_builds_beside_draws(bool p_enabled) { async_builds_beside_draws = p_enabled; }
	void set_frame_overlap(bool p_enabled) { frame_overlap = p_enabled; }
	bool is_frame_overlap_enabled() const { return frame_overlap; }
	// Where the frame's tail begins (the first call of a frame counts).
	void mark_frame_tail() {
		if (frame_overlap && frame_tail_command_index < 0) {
			frame_tail_command_index = int32_t(command_count);
		}
	}
	void set_async_group_lanes(const uint8_t *p_lanes) {
		for (uint32_t g = 0; g < ASYNC_GROUP_MAX; g++) {
			group_lanes[g] = p_lanes[g];
		}
	}
	// Print how frames were recorded (segments, async batch) every 120 frames; RenderingDevice sets it from RD_GRAPH_STATS.
	// p_overlap_details (RD_GRAPH_STATS=2): on those frames also list what runs beside the async scope's group.
	// p_critical_chains (RD_GRAPH_STATS=3): also print, for the first ray trace and the frame's last level, the chain
	// of commands each waits for last (at each step the predecessor on the highest level), to find false waits.
	void set_pass_census(uint32_t p_period) { census_period = p_period; }
	void census_add_threads(uint64_t p_threads) { census_list.threads += p_threads; }
	void set_stats_logging(bool p_enabled, bool p_overlap_details = false, bool p_critical_chains = false, uint32_t p_interval = 120) {
		stats_logging = p_enabled;
		stats_interval = MAX(p_interval, 1u);
		stats_overlap_details = p_enabled && p_overlap_details;
		stats_critical_chains = stats_overlap_details && p_critical_chains;
	}
	bool is_parallel_recording() const { return parallel_recording; }
	// Pipeline statistics between timestamps (RD_PIPELINE_STATS): a query must begin and end in one command buffer,
	// so frames are recorded serially into the main command buffer (no parallel segments or async queues) and an open
	// query ends wherever recording moves to another command buffer.
	void set_pipeline_statistics(bool p_enabled) { pipeline_statistics = p_enabled; }
	void initialize(RDD *p_driver, RenderPassCreationFunction p_render_pass_creation_function, uint32_t p_frame_count, RDD::CommandQueueFamilyID p_secondary_command_queue_family, uint32_t p_secondary_command_buffers_per_frame);
	void finalize();
	void begin();
	void add_blas_build(RDD::AccelerationStructureID p_blas, RDD::BufferID p_scratch_buffer, ResourceTracker *p_dst_tracker, VectorView<ResourceTracker *> p_src_trackers);
	void add_blas_update(RDD::AccelerationStructureID p_blas, RDD::BufferID p_scratch_buffer, ResourceTracker *p_dst_tracker, VectorView<ResourceTracker *> p_src_trackers);
	void add_tlas_build(RDD::AccelerationStructureID p_tlas, RDD::BufferID p_scratch_buffer, RDD::BufferID p_instance_buffer, uint32_t p_instance_offset, uint32_t p_instance_count, ResourceTracker *p_dst_tracker, VectorView<ResourceTracker *> p_src_trackers);
	// p_piece_starts: where to divide the builds, in order. Each piece goes to its queue as a submission of its own, so that
	// an operating system that limits how long one may run (2 s on Windows) counts each by itself.
	void add_acceleration_structure_build_batch(VectorView<RecordedAccelerationStructureBuild> p_builds, bool p_async_compute = false, VectorView<uint32_t> p_piece_starts = VectorView<uint32_t>());
	void add_full_barrier();
	// The inputs are read and the micromap's storage written; the driver adds the barriers the micromap stage needs.
	void add_micromap_build(const RDD::MicromapBuild &p_build, ResourceTracker *p_dst_tracker, VectorView<ResourceTracker *> p_src_trackers);
	// A cluster operation reads and writes only through device addresses, so it tracks no resources: it waits for
	// every command recorded before it and every command recorded after it waits for it, as add_full_barrier().
	void add_cluster_build(const RDD::ClusterBuild &p_build);
	void add_buffer_clear(RDD::BufferID p_dst, ResourceTracker *p_dst_tracker, uint32_t p_offset, uint32_t p_size);
	void add_buffer_copy(RDD::BufferID p_src, ResourceTracker *p_src_tracker, RDD::BufferID p_dst, ResourceTracker *p_dst_tracker, RDD::BufferCopyRegion p_region);
	void add_buffer_get_data(RDD::BufferID p_src, ResourceTracker *p_src_tracker, RDD::BufferID p_dst, RDD::BufferCopyRegion p_region);
	void add_buffer_update(RDD::BufferID p_dst, ResourceTracker *p_dst_tracker, VectorView<RecordedBufferCopy> p_buffer_copies);
	// Copies without tracking: the caller orders them with full barriers.
	void add_buffer_update_untracked(RDD::BufferID p_dst, VectorView<RecordedBufferCopy> p_buffer_copies);
	void add_driver_callback(RDD::DriverCallback p_callback, void *p_userdata, VectorView<ResourceTracker *> p_trackers, VectorView<ResourceUsage> p_usages);
	void add_raytracing_list_begin();
	void add_raytracing_list_bind_pipeline(RDD::RaytracingPipelineID p_pipeline);
	void add_raytracing_list_bind_uniform_set(RDD::ShaderID p_shader, RDD::UniformSetID p_uniform_set, uint32_t set_index);
	void add_raytracing_list_set_push_constant(RDD::ShaderID p_shader, const void *p_data, uint32_t p_data_size);
	void add_raytracing_list_trace_rays(const RDD::ShaderBindingTable &p_raygen_sbt, const RDD::ShaderBindingTable &p_miss_sbt, const RDD::ShaderBindingTable &p_hit_sbt, const RDD::ShaderBindingTable &p_callable_sbt, uint32_t p_width, uint32_t p_height, uint32_t p_depth);
	void add_raytracing_list_uniform_set_prepare_for_use(RDD::ShaderID p_shader, RDD::UniformSetID p_uniform_set, uint32_t set_index);
	// A buffer used two ways in one list, as a storage buffer that also holds the list's indirect arguments: r_usage is
	// the one tracked (the write, if either writes), and the other's access is added to r_second_access, which the
	// list's barrier makes the earlier writes visible to. Returns whether p_usage takes p_held's place.
	static bool join_buffer_usages(ResourceUsage p_held, ResourceUsage p_usage, ResourceUsage &r_usage, BitField<RDD::BarrierAccessBits> &r_second_access);
	void add_raytracing_list_usage(ResourceTracker *p_tracker, ResourceUsage p_usage);
	void add_raytracing_list_usages(VectorView<ResourceTracker *> p_trackers, VectorView<ResourceUsage> p_usages);
	void add_raytracing_list_end();
	void add_compute_list_begin(RDD::BreadcrumbMarker p_phase = RDD::BreadcrumbMarker::NONE, uint32_t p_breadcrumb_data = 0);
	void add_compute_list_bind_pipeline(RDD::PipelineID p_pipeline);
	void add_compute_list_bind_uniform_set(RDD::ShaderID p_shader, RDD::UniformSetID p_uniform_set, uint32_t set_index);
	void add_compute_list_bind_uniform_sets(RDD::ShaderID p_shader, VectorView<RDD::UniformSetID> p_uniform_set, uint32_t p_first_set_index, uint32_t p_set_count);
	void add_compute_list_dispatch(uint32_t p_x_groups, uint32_t p_y_groups, uint32_t p_z_groups);
	void add_compute_list_dispatch_indirect(RDD::BufferID p_buffer, uint32_t p_offset);
	void add_compute_list_set_push_constant(RDD::ShaderID p_shader, const void *p_data, uint32_t p_data_size);
	void add_compute_list_uniform_set_prepare_for_use(RDD::ShaderID p_shader, RDD::UniformSetID p_uniform_set, uint32_t set_index);
	void add_compute_list_usage(ResourceTracker *p_tracker, ResourceUsage p_usage);
	void add_compute_list_usages(VectorView<ResourceTracker *> p_trackers, VectorView<ResourceUsage> p_usages);
	void add_compute_list_end();
	void add_draw_list_begin(FramebufferCache *p_framebuffer_cache, Rect2i p_region, VectorView<AttachmentOperation> p_attachment_operations, VectorView<RDD::RenderPassClearValue> p_attachment_clear_values, BitField<RDD::PipelineStageBits> p_stages, uint32_t p_breadcrumb = 0, bool p_split_cmd_buffer = false);
	void add_draw_list_begin(RDD::RenderPassID p_render_pass, RDD::FramebufferID p_framebuffer, Rect2i p_region, VectorView<AttachmentOperation> p_attachment_operations, VectorView<RDD::RenderPassClearValue> p_attachment_clear_values, BitField<RDD::PipelineStageBits> p_stages, uint32_t p_breadcrumb = 0, bool p_split_cmd_buffer = false);
	void add_draw_list_bind_index_buffer(RDD::BufferID p_buffer, RDD::IndexBufferFormat p_format, uint32_t p_offset);
	void add_draw_list_bind_pipeline(RDD::PipelineID p_pipeline, BitField<RDD::PipelineStageBits> p_pipeline_stage_bits);
	void add_draw_list_bind_uniform_set(RDD::ShaderID p_shader, RDD::UniformSetID p_uniform_set, uint32_t set_index);
	void add_draw_list_bind_uniform_sets(RDD::ShaderID p_shader, VectorView<RDD::UniformSetID> p_uniform_set, uint32_t p_first_index, uint32_t p_set_count);
	void add_draw_list_bind_vertex_buffers(Span<RDD::BufferID> p_vertex_buffers, Span<uint64_t> p_vertex_buffer_offsets);
	void add_draw_list_clear_attachments(VectorView<RDD::AttachmentClear> p_attachments_clear, VectorView<Rect2i> p_attachments_clear_rect);
	void add_draw_list_draw(uint32_t p_vertex_count, uint32_t p_instance_count);
	void add_draw_list_draw_indexed(uint32_t p_index_count, uint32_t p_instance_count, uint32_t p_first_index);
	void add_draw_list_draw_indirect(RDD::BufferID p_buffer, uint32_t p_offset, uint32_t p_draw_count, uint32_t p_stride);
	void add_draw_list_draw_mesh_tasks(uint32_t p_x, uint32_t p_y, uint32_t p_z);
	void add_draw_list_draw_mesh_tasks_indirect(RDD::BufferID p_buffer, uint32_t p_offset, uint32_t p_draw_count, uint32_t p_stride);
	void add_draw_list_draw_indexed_indirect(RDD::BufferID p_buffer, uint32_t p_offset, uint32_t p_draw_count, uint32_t p_stride);
	void add_draw_list_draw_indexed_indirect_count(RDD::BufferID p_buffer, uint32_t p_offset, uint32_t p_count_offset, uint32_t p_max_draw_count, uint32_t p_stride, RDD::BufferID p_count_buffer);
	void add_draw_list_execute_commands(RDD::CommandBufferID p_command_buffer);
	void add_draw_list_next_subpass(RDD::CommandBufferType p_command_buffer_type);
	void add_draw_list_set_blend_constants(const Color &p_color);
	void add_draw_list_set_line_width(float p_width);
	void add_draw_list_set_push_constant(RDD::ShaderID p_shader, const void *p_data, uint32_t p_data_size);
	void add_draw_list_set_scissor(Rect2i p_rect);
	void add_draw_list_set_viewport(Rect2i p_rect);
	void add_draw_list_uniform_set_prepare_for_use(RDD::ShaderID p_shader, RDD::UniformSetID p_uniform_set, uint32_t set_index);
	void add_draw_list_usage(ResourceTracker *p_tracker, ResourceUsage p_usage, bool p_pre_raster = true);
	// A bit of p_pre_raster_bindings for each binding the vertex work reads (the last bit: 63 and up). Trackers past the end of
	// p_bindings count as read by it.
	void add_draw_list_usages(VectorView<ResourceTracker *> p_trackers, VectorView<ResourceUsage> p_usages, VectorView<uint32_t> p_bindings, uint64_t p_pre_raster_bindings);
	// Pass overlap: a barrier in front of a draw list holds back its vertex work only for what that work reads. See
	// docs/ideas/pass-overlap.md.
	void set_pass_overlap(bool p_enabled) { pass_overlap = p_enabled; }
	void add_draw_list_end();
	void add_texture_clear_color(RDD::TextureID p_dst, ResourceTracker *p_dst_tracker, const Color &p_color, const RDD::TextureSubresourceRange &p_range);
	void add_texture_clear_depth_stencil(RDD::TextureID p_dst, ResourceTracker *p_dst_tracker, float p_depth, uint8_t p_stencil, const RDD::TextureSubresourceRange &p_range);
	void add_texture_copies(VectorView<TextureCopy> p_copies, VectorView<ResourceTracker *> p_src_trackers, RDD::TextureID p_dst, ResourceTracker *p_dst_tracker);
	void add_texture_get_data(RDD::TextureID p_src, ResourceTracker *p_src_tracker, RDD::BufferID p_dst, VectorView<RDD::BufferTextureCopyRegion> p_buffer_texture_copy_regions, ResourceTracker *p_dst_tracker = nullptr);
	void add_texture_resolve(RDD::TextureID p_src, ResourceTracker *p_src_tracker, RDD::TextureID p_dst, ResourceTracker *p_dst_tracker, uint32_t p_src_layer, uint32_t p_src_mipmap, uint32_t p_dst_layer, uint32_t p_dst_mipmap);
	void add_texture_update(RDD::TextureID p_dst, ResourceTracker *p_dst_tracker, VectorView<RecordedBufferToTextureCopy> p_buffer_copies, VectorView<ResourceTracker *> p_buffer_trackers = VectorView<ResourceTracker *>());
	void add_capture_timestamp(RDD::QueryPoolID p_query_pool, uint32_t p_index, RDD::QueryPoolID p_statistics_pool = RDD::QueryPoolID());
	void add_synchronization();
	// Labels in use this frame (GPU markers) or the pass census on: unlabelled compute lists then get their shader's name.
	bool wants_list_names() const { return command_label_index < 0 && (list_names || command_label_count > 0 || census_period > 0); }
	void set_list_names(bool p_enabled) { list_names = p_enabled; }
	void name_compute_list(const String &p_shader_name);
	void begin_label(const Span<char> &p_label_name, const Color &p_color);
	void end_label();
	// Before end(), when the frame goes on in another graph: its passes may read what this one drew, which this one can't
	// see. Discardable attachments are stored, and loaded by the next pass that draws to them.
	void carry_discardable_attachments();
	void clear_carried_attachments() { carried_attachments.clear(); }
	void end(bool p_reorder_commands, bool p_full_barriers, RDD::CommandBufferID &r_command_buffer, CommandBufferPool &r_command_buffer_pool);
	bool buffers_grouped() const { return settled_reads_enabled && !driver_buffers_require_transitions; }
	bool add_settled_read(ResourceTracker *p_tracker, BitField<RDD::PipelineStageBits> p_stages, bool p_compute_list);
	static ResourceTracker *resource_tracker_create();
	static void resource_tracker_free(ResourceTracker *p_tracker);
	static FramebufferCache *framebuffer_cache_create();
	static void framebuffer_cache_free(RDD *p_driver, FramebufferCache *p_cache);
};

using RDG = RenderingDeviceGraph;
