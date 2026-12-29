/**************************************************************************/
/*  rendering_device.h                                                    */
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
#include "core/os/condition_variable.h"
#include "core/os/rw_lock.h"
#include "core/os/thread_safe.h"
#include "core/templates/local_vector.h"
#include "core/templates/rb_map.h"
#include "core/templates/rb_set.h"
#include "core/templates/rid_owner.h"
#include "core/variant/type_info.h"
#include "core/variant/typed_array.h"
#include "servers/display/display_server_enums.h"
#include "servers/rendering/rendering_device_commons.h"
#include "servers/rendering/rendering_device_driver.h"
#include "servers/rendering/rendering_device_enums.h"
#include "servers/rendering/rendering_device_graph.h"
#include "servers/rendering/rendering_device_ptlas_zones.h"
#include "servers/rendering/rendering_device_rt_scratch_sizer.h"

class RDTextureFormat;
class RDTextureView;
class RDAttachmentFormat;
class RDSamplerState;
class RDVertexAttribute;
class RDShaderSource;
class RDShaderSPIRV;
class RDUniform;
class RDPipelineRasterizationState;
class RDPipelineMultisampleState;
class RDPipelineDepthStencilState;
class RDPipelineColorBlendState;
class RDFramebufferPass;
class RDPipelineSpecializationConstant;
class RDAccelerationStructureGeometry;
class RDAccelerationStructureInstance;
class RDPipelineShader;
class RDHitGroup;

class RenderingDevice : public RenderingDeviceCommons {
	GDCLASS(RenderingDevice, Object)

	_THREAD_SAFE_CLASS_

private:
	Thread::ID render_thread_id;

public:
	typedef int64_t DrawListID;
	typedef int64_t ComputeListID;
	typedef int64_t RaytracingListID;

	typedef void (*InvalidationCallback)(void *);

private:
	static RenderingDevice *singleton;

	RenderingContextDriver *context = nullptr;
	RenderingDeviceDriver *driver = nullptr;
	RenderingContextDriver::Device device;

	bool local_device_processing = false;
	bool is_main_instance = false;

	// Stall reporter (main instance): a thread that, when no frame has been drawn for BERLENGA_STALL_REPORT_S seconds
	// (default 20, 0 off), says whether the render thread is waiting on the GPU or stuck on the CPU, and the last pass
	// it recorded. A GPU queue waiting on a signal that never comes, or a CPU-side stall, is otherwise silent.
	SafeNumeric<uint64_t> stall_frames;
	SafeNumeric<uint64_t> stall_gpu_wait_since_usec;
	Mutex stall_label_mutex;
	String stall_last_label;
	Thread stall_thread;
	SafeFlag stall_thread_exit;
	bool stall_thread_started = false;
	static void _stall_reporter_thread(void *p_self);
	void _stall_note_label(const String &p_label);

protected:
	static void _bind_methods();

#ifndef DISABLE_DEPRECATED
	RID _shader_create_from_bytecode_bind_compat_79606(const Vector<uint8_t> &p_shader_binary);
	RID _texture_create_from_extension_compat_105570(TextureType p_type, DataFormat p_format, TextureSamples p_samples, BitField<RenderingDevice::TextureUsageBits> p_usage, uint64_t p_image, uint64_t p_width, uint64_t p_height, uint64_t p_depth, uint64_t p_layers);
	static void _bind_compatibility_methods();
#endif

	/***************************/
	/**** ID INFRASTRUCTURE ****/
	/***************************/
public:
	//base numeric ID for all types
	enum {
		INVALID_FORMAT_ID = -1
	};

	enum IDType {
		ID_TYPE_FRAMEBUFFER_FORMAT,
		ID_TYPE_VERTEX_FORMAT,
		ID_TYPE_DRAW_LIST,
		ID_TYPE_COMPUTE_LIST = 4,
		ID_TYPE_RAYTRACING_LIST = 5,
		ID_TYPE_MAX,
		ID_BASE_SHIFT = 58, // 5 bits for ID types.
		ID_MASK = (ID_BASE_SHIFT - 1),
	};

private:
	HashMap<RID, HashSet<RID>> dependency_map; // IDs to IDs that depend on it.
	HashMap<RID, HashSet<RID>> reverse_dependency_map; // Same as above, but in reverse.

	void _add_dependency(RID p_id, RID p_depends_on);
	void _remove_dependency(RID p_id, RID p_depends_on);
	void _free_dependencies(RID p_id);
	void _replace_dependency(RID p_dependent, RID p_old_dependency, RID p_new_dependency);

private:
	/***************************/
	/**** BUFFER MANAGEMENT ****/
	/***************************/

	// These are temporary buffers on CPU memory that hold
	// the information until the CPU fetches it and places it
	// either on GPU buffers, or images (textures). It ensures
	// updates are properly synchronized with whatever the
	// GPU is doing.
	//
	// The logic here is as follows, only 3 of these
	// blocks are created at the beginning (one per frame)
	// they can each belong to a frame (assigned to current when
	// used) and they can only be reused after the same frame is
	// recycled.
	//
	// When CPU requires to allocate more than what is available,
	// more of these buffers are created. If a limit is reached,
	// then a fence will ensure will wait for blocks allocated
	// in previous frames are processed. If that fails, then
	// another fence will ensure everything pending for the current
	// frame is processed (effectively stalling).
	//
	// See the comments in the code to understand better how it works.

	enum StagingRequiredAction {
		STAGING_REQUIRED_ACTION_NONE,
		STAGING_REQUIRED_ACTION_FLUSH_AND_STALL_ALL,
		STAGING_REQUIRED_ACTION_STALL_PREVIOUS,
	};

	struct StagingBufferBlock {
		RDD::BufferID driver_id;
		uint64_t frame_used = 0;
		uint32_t fill_amount = 0;
		uint8_t *data_ptr = nullptr;
	};

	struct StagingBuffers {
		Vector<StagingBufferBlock> blocks;
		int current = 0;
		uint32_t block_size = 0;
		uint64_t max_size = 0;
		BitField<RDD::BufferUsageBits> usage_bits = {};
		bool used = false;
	};

	Error _staging_buffer_allocate(StagingBuffers &p_staging_buffers, uint32_t p_amount, uint32_t p_required_align, uint32_t &r_alloc_offset, uint32_t &r_alloc_size, StagingRequiredAction &r_required_action, bool p_can_segment = true);
	void _staging_buffer_execute_required_action(StagingBuffers &p_staging_buffers, StagingRequiredAction p_required_action);
	Error _insert_staging_block(StagingBuffers &p_staging_buffers);

	StagingBuffers upload_staging_buffers;
	StagingBuffers download_staging_buffers;

public:
	// Where in the engine's code a buffer or texture was created. Each create call fills it in through a default argument
	// evaluated at the caller (what std::source_location does, which C++17 lacks), so the RD_MEMORY_REPORT log can place
	// a resource that nobody named with set_resource_name.
	struct CreationSite {
		const char *file = nullptr;
		int line = 0;

		static constexpr CreationSite current(const char *p_file = __builtin_FILE(), int p_line = __builtin_LINE()) {
			CreationSite site;
			site.file = p_file;
			site.line = p_line;
			return site;
		}
		// Resources made from a script or an extension, where the caller's place in the code isn't known.
		static constexpr CreationSite script() {
			return CreationSite();
		}
	};

private:
	struct Buffer {
		RDD::BufferID driver_id;
		uint32_t size = 0;
		BitField<RDD::BufferUsageBits> usage = {};
		RDG::ResourceTracker *draw_tracker = nullptr;
		uint64_t device_address = 0; // Kept from the first buffer_get_device_address().
		int32_t transfer_worker_index = -1;
		uint64_t transfer_worker_operation = 0;
		int32_t contents_worker_index = -1; // As transfer_worker_index, but kept when a frame uses the buffer. -1: made empty.
		bool stand_in = false; // storage_buffer_set_stand_in()
		bool is_range = false; // A part of another buffer, whose memory it uses (index_buffer_create_range()).
		String debug_name; // Set by set_resource_name; read by the RD_MEMORY_REPORT log.
		CreationSite creation_site; // Stands in for the name in that log until there is one.
	};

	Buffer *_get_buffer_from_owner(RID p_buffer);
	LocalVector<RDG::ResourceTracker *> buffer_groups; // Null: a freed group's place.
	static void _group_tracker_release(RDG::ResourceTracker *p_tracker);
	Error _buffer_initialize(Buffer *p_buffer, Span<uint8_t> p_data, uint32_t p_required_align = 32);

	void update_perf_report();
	// Flag for batching descriptor sets.
	bool descriptor_set_batching = true;
	// When true, the final draw call that copies our offscreen result into the Swapchain is put into its
	// own cmd buffer, so that the whole rendering can start early instead of having to wait for the
	// swapchain semaphore to be signaled (which causes bubbles).
	bool split_swapchain_into_its_own_cmd_buffer = true;
	uint32_t gpu_copy_count = 0;
	uint32_t direct_copy_count = 0;
	uint32_t copy_bytes_count = 0;
	uint32_t prev_gpu_copy_count = 0;
	uint32_t prev_copy_bytes_count = 0;

	RID_Owner<Buffer, true> uniform_buffer_owner;
	RID_Owner<Buffer, true> storage_buffer_owner;
	RID_Owner<Buffer, true> texture_buffer_owner;

	// A download larger than what is left of the staging memory goes in parts. A part is a request without a callback: the
	// wait that frees the memory reads it into download_landed, and the request goes on with that.
	struct BufferGetDataRequest {
		uint32_t frame_local_index = 0;
		uint32_t frame_local_count = 0;
		Callable callback;
		uint32_t size = 0;
		Vector<uint8_t> landed;
		uint32_t landed_size = 0; // Bytes of it that have landed.
	};
	Vector<uint8_t> download_landed;

	// The arrays large asynchronous downloads landed in, for the next ones of the same size. A callback may keep the array
	// it was given; it is written again only once nobody else holds it, so a reader that swaps its last download for each new
	// one goes round two arrays instead of taking and giving back megabytes at every download.
	struct DownloadArrays {
		struct Kept {
			Vector<uint8_t> data;
			uint64_t frame = 0;
		};
		LocalVector<Kept> kept;

		// An array of p_size bytes with anything in it.
		Vector<uint8_t> take(uint32_t p_size);
		void give(const Vector<uint8_t> &p_data, uint64_t p_frame);
		void trim(uint64_t p_frame);
	};
	DownloadArrays download_arrays;

public:
	struct BufferUpdateRange {
		uint32_t offset = 0;
		uint32_t size = 0;
		const void *data = nullptr;
	};

private:
	Error _buffer_update(Buffer *p_buffer, RID p_buffer_id, uint32_t p_offset, uint32_t p_size, const void *p_data);
	Error _buffer_update_ranges(Buffer *p_buffer, RID p_buffer_id, VectorView<BufferUpdateRange> p_ranges);
	bool _unlabelled_copy_label_begin(const Buffer *p_buffer, RID p_buffer_id, const char *p_kind);

public:
	Error buffer_copy(RID p_src_buffer, RID p_dst_buffer, uint32_t p_src_offset, uint32_t p_dst_offset, uint32_t p_size);
	/**
	 * @brief Updates the given GPU buffer at offset and size with the given CPU data.
	 * @remarks
	 *	Buffer update is queued into the render graph. The render graph will reorder this operation so
	 *	that it happens together with other buffer_update() in bulk and before rendering operations
	 *	(or compute dispatches) that need it.
	 *
	 *	This means that the following will not work as intended:
	 *	@code
	 *		buffer_update(buffer_a, ..., data_source_x, ...);
	 *		draw_list_draw(buffer_a);							// render data_render_x.
	 *		buffer_update(buffer_a, ..., data_source_y, ...);
	 *		draw_list_draw(buffer_a);							// render data_source_y.
	 *	@endcode
	 *
	 *	Because it will be *reordered* to become the following:
	 *	@code
	 *		buffer_update(buffer_a, ..., data_source_x, ...);
	 *		buffer_update(buffer_a, ..., data_source_y, ...);
	 *		draw_list_draw(buffer_a); // render data_source_y. <-- Oops! should be data_source_x
	 *		draw_list_draw(buffer_a); // render data_source_y.
	 *	@endcode
	 *
	 *	When p_skip_check = true, we will perform checks to prevent this situation from happening
	 *	(buffer_update must not be called while creating a draw or compute list).
	 *	Do NOT set it to false for user-facing public API because users had trouble understanding
	 *  this problem when manually creating draw lists.
	 *
	 *  Godot internally can set p_skip_check = true when it believes it will only update
	 *  the buffer once and it needs to be done while a draw/compute list is being created.
	 *
	 *  Important: The Vulkan & Metal APIs do not allow issuing copies while inside a RenderPass.
	 *  We can do it because Godot's render graph will reorder them.
	 *
	 * @param p_buffer		GPU buffer to update.
	 * @param p_offset		Offset in bytes (relative to p_buffer).
	 * @param p_size		Size in bytes of the data.
	 * @param p_data		CPU data to transfer to GPU.
	 *						Pointer can be deleted after buffer_update returns.
	 * @param p_skip_check	Must always be false for user-facing public API. See remarks.
	 * @return				Status result of the operation.
	 */
	Error buffer_update(RID p_buffer, uint32_t p_offset, uint32_t p_size, const void *p_data, bool p_skip_check = false);
	// Several ranges of a buffer in one command (one buffer_update() each would wait for the one before). No two may overlap.
	Error buffer_update_ranges(RID p_buffer, VectorView<BufferUpdateRange> p_ranges);
	Error buffer_clear(RID p_buffer, uint32_t p_offset, uint32_t p_size);
	Vector<uint8_t> buffer_get_data(RID p_buffer, uint32_t p_offset = 0, uint32_t p_size = 0); // This causes stall, only use to retrieve large buffers for saving.
	void buffers_get_data(const LocalVector<RID> &p_buffers, LocalVector<Vector<uint8_t>> &r_data); // Several whole buffers for one stall. One that can't be read comes back empty.
	Error buffer_get_data_async(RID p_buffer, const Callable &p_callback, uint32_t p_offset = 0, uint32_t p_size = 0);
	uint64_t buffer_get_device_address(RID p_buffer);
	// Buffers that one pass writes and others then read together, thousands of them: the frame graph follows a group as one,
	// with one barrier (docs/ideas/settled-buffers.md). A buffer joins right after its creation, before anything uses or binds
	// it. False (and tracked alone) where the driver keeps a state per buffer.
	uint32_t buffer_group_create();
	void buffer_group_free(uint32_t p_group);
	bool buffer_join_group(RID p_buffer, uint32_t p_group);
	bool are_buffers_grouped() const { return draw_graph.buffers_grouped(); }
	String buffer_describe_device_address(uint64_t p_address) const; // For error reports; empty where not tracked.
	uint8_t *buffer_persistent_map_advance(RID p_buffer);
	void buffer_flush(RID p_buffer);

#ifdef DEBUG_ENABLED
	struct BufferAddressRange {
		RID buffer;
		uint64_t address = 0;
		uint64_t size = 0;

		bool operator<(const BufferAddressRange &p_other) const { return address < p_other.address; }
	};
	void buffer_get_device_address_ranges(LocalVector<BufferAddressRange> &r_ranges);
#endif

private:
	/******************/
	/**** CALLBACK ****/
	/******************/

public:
	enum CallbackResourceType {
		CALLBACK_RESOURCE_TYPE_TEXTURE,
		CALLBACK_RESOURCE_TYPE_BUFFER,
	};

	enum CallbackResourceUsage {
		CALLBACK_RESOURCE_USAGE_NONE,
		CALLBACK_RESOURCE_USAGE_COPY_FROM,
		CALLBACK_RESOURCE_USAGE_COPY_TO,
		CALLBACK_RESOURCE_USAGE_RESOLVE_FROM,
		CALLBACK_RESOURCE_USAGE_RESOLVE_TO,
		CALLBACK_RESOURCE_USAGE_UNIFORM_BUFFER_READ,
		CALLBACK_RESOURCE_USAGE_INDIRECT_BUFFER_READ,
		CALLBACK_RESOURCE_USAGE_TEXTURE_BUFFER_READ,
		CALLBACK_RESOURCE_USAGE_TEXTURE_BUFFER_READ_WRITE,
		CALLBACK_RESOURCE_USAGE_STORAGE_BUFFER_READ,
		CALLBACK_RESOURCE_USAGE_STORAGE_BUFFER_READ_WRITE,
		CALLBACK_RESOURCE_USAGE_VERTEX_BUFFER_READ,
		CALLBACK_RESOURCE_USAGE_INDEX_BUFFER_READ,
		CALLBACK_RESOURCE_USAGE_TEXTURE_SAMPLE,
		CALLBACK_RESOURCE_USAGE_STORAGE_IMAGE_READ,
		CALLBACK_RESOURCE_USAGE_STORAGE_IMAGE_READ_WRITE,
		CALLBACK_RESOURCE_USAGE_ATTACHMENT_COLOR_READ_WRITE,
		CALLBACK_RESOURCE_USAGE_ATTACHMENT_DEPTH_STENCIL_READ_WRITE,
		CALLBACK_RESOURCE_USAGE_ATTACHMENT_FRAGMENT_SHADING_RATE_READ,
		CALLBACK_RESOURCE_USAGE_ATTACHMENT_FRAGMENT_DENSITY_MAP_READ,
		CALLBACK_RESOURCE_USAGE_GENERAL,
		CALLBACK_RESOURCE_USAGE_ACCELERATION_STRUCTURE_READ,
		CALLBACK_RESOURCE_USAGE_ACCELERATION_STRUCTURE_READ_WRITE,
		CALLBACK_RESOURCE_USAGE_MAX
	};

	struct CallbackResource {
		RID rid;
		CallbackResourceType type = CALLBACK_RESOURCE_TYPE_TEXTURE;
		CallbackResourceUsage usage = CALLBACK_RESOURCE_USAGE_NONE;
	};

	// p_after_all_recorded: the callback runs after every command recorded before it and before every
	// command recorded after it, whatever resources they use (the graph otherwise reorders by resource).
	Error driver_callback_add(RDD::DriverCallback p_callback, void *p_userdata, VectorView<CallbackResource> p_resources, bool p_after_all_recorded = false);

	/*****************/
	/**** TEXTURE ****/
	/*****************/

	// In modern APIs, the concept of textures may not exist;
	// instead there is the image (the memory pretty much,
	// the view (how the memory is interpreted) and the
	// sampler (how it's sampled from the shader).
	//
	// Texture here includes the first two stages, but
	// It's possible to create textures sharing the image
	// but with different views. The main use case for this
	// is textures that can be read as both SRGB/Linear,
	// or slices of a texture (a mipmap, a layer, a 3D slice)
	// for a framebuffer to render into it.

	struct Texture {
		struct SharedFallback {
			uint32_t revision = 1;
			RDD::TextureID texture;
			RDG::ResourceTracker *texture_tracker = nullptr;
			RDD::BufferID buffer;
			RDG::ResourceTracker *buffer_tracker = nullptr;
			bool raw_reinterpretation = false;
		};

		RDD::TextureID driver_id;

		TextureType type = TEXTURE_TYPE_MAX;
		DataFormat format = DATA_FORMAT_MAX;
		TextureSamples samples = TEXTURE_SAMPLES_MAX;
		TextureSliceType slice_type = TEXTURE_SLICE_MAX;
		Rect2i slice_rect;
		uint32_t width = 0;
		uint32_t height = 0;
		uint32_t depth = 0;
		uint32_t layers = 0;
		uint32_t mipmaps = 0;
		uint32_t usage_flags = 0;
		uint32_t base_mipmap = 0;
		uint32_t base_layer = 0;

		Vector<DataFormat> allowed_shared_formats;

		bool is_resolve_buffer = false;
		bool is_discardable = false;
		bool is_subsampled = false;
		bool has_initial_data = false;
		bool pending_clear = false;

		BitField<RDD::TextureAspectBits> read_aspect_flags = {};
		BitField<RDD::TextureAspectBits> barrier_aspect_flags = {};
		bool bound = false; // Bound to framebuffer.
		RID owner;
		String debug_name; // Set by set_resource_name; read by the RD_MEMORY_REPORT log.
		CreationSite creation_site; // Stands in for the name in that log until there is one.

		RDG::ResourceTracker *draw_tracker = nullptr;
		HashMap<Rect2i, RDG::ResourceTracker *> *slice_trackers = nullptr;
		SharedFallback *shared_fallback = nullptr;
		int32_t transfer_worker_index = -1;
		uint64_t transfer_worker_operation = 0;

		RDD::TextureSubresourceRange barrier_range() const {
			RDD::TextureSubresourceRange r;
			r.aspect = barrier_aspect_flags;
			r.base_mipmap = base_mipmap;
			r.mipmap_count = mipmaps;
			r.base_layer = base_layer;
			r.layer_count = layers;
			return r;
		}

		TextureFormat texture_format() const {
			TextureFormat tf;
			tf.format = format;
			tf.width = width;
			tf.height = height;
			tf.depth = depth;
			tf.array_layers = layers;
			tf.mipmaps = mipmaps;
			tf.texture_type = type;
			tf.samples = samples;
			tf.usage_bits = usage_flags;
			tf.shareable_formats = allowed_shared_formats;
			tf.is_resolve_buffer = is_resolve_buffer;
			tf.is_discardable = is_discardable;
			return tf;
		}
	};

	RID_Owner<Texture, true> texture_owner;
	uint32_t texture_upload_region_size_px = 0;
	uint32_t texture_download_region_size_px = 0;

	uint32_t _texture_layer_count(Texture *p_texture) const;
	uint32_t _texture_alignment(Texture *p_texture) const;
	Error _texture_initialize(RID p_texture, uint32_t p_layer, const Vector<uint8_t> &p_data, RDD::TextureLayout p_dst_layout, bool p_immediate_flush);
	void _texture_check_shared_fallback(Texture *p_texture);
	void _texture_update_shared_fallback(RID p_texture_rid, Texture *p_texture, bool p_for_writing);
	void _texture_free_shared_fallback(Texture *p_texture);
	void _texture_copy_shared(RID p_src_texture_rid, Texture *p_src_texture, RID p_dst_texture_rid, Texture *p_dst_texture);
	void _texture_create_reinterpret_buffer(Texture *p_texture);
	void _texture_check_pending_clear(RID p_texture_rid, Texture *p_texture);
	void _texture_clear_color(RID p_texture_rid, Texture *p_texture, const Color &p_color, uint32_t p_base_mipmap, uint32_t p_mipmaps, uint32_t p_base_layer, uint32_t p_layers);
	void _texture_clear_depth_stencil(RID p_texture_rid, Texture *p_texture, float p_depth, uint8_t p_stencil, uint32_t p_base_mipmap, uint32_t p_mipmaps, uint32_t p_base_layer, uint32_t p_layers);
	uint32_t _texture_vrs_method_to_usage_bits() const;
	void _texture_ensure_shareable_format(RID p_texture, const DataFormat &p_shareable_format);

	struct TextureGetDataRequest {
		uint32_t frame_local_index = 0;
		uint32_t frame_local_count = 0;
		Callable callback;
		uint32_t width = 0;
		uint32_t height = 0;
		uint32_t depth = 0;
		uint32_t mipmaps = 0;
		RDD::DataFormat format = RDD::DATA_FORMAT_MAX;
		Vector<uint8_t> landed; // As in BufferGetDataRequest, each region in its place.
	};

	// A callback may ask for the next download. The lists it would go into are being read out then, and the frame's commands
	// may not have begun, so it is recorded once they have.
	struct DownloadAskedLanding {
		RID rid;
		Callable callback;
		uint32_t offset_or_layer = 0;
		uint32_t size = 0;
		bool texture = false;
	};
	LocalVector<DownloadAskedLanding> downloads_asked_landing;
	bool downloads_landing = false;

public:
	struct TextureView {
		DataFormat format_override = DATA_FORMAT_MAX; // // Means, use same as format.
		TextureSwizzle swizzle_r = TEXTURE_SWIZZLE_R;
		TextureSwizzle swizzle_g = TEXTURE_SWIZZLE_G;
		TextureSwizzle swizzle_b = TEXTURE_SWIZZLE_B;
		TextureSwizzle swizzle_a = TEXTURE_SWIZZLE_A;

		bool operator==(const TextureView &p_other) const {
			if (format_override != p_other.format_override) {
				return false;
			} else if (swizzle_r != p_other.swizzle_r) {
				return false;
			} else if (swizzle_g != p_other.swizzle_g) {
				return false;
			} else if (swizzle_b != p_other.swizzle_b) {
				return false;
			} else if (swizzle_a != p_other.swizzle_a) {
				return false;
			} else {
				return true;
			}
		}
	};

	RID texture_create(const TextureFormat &p_format, const TextureView &p_view, const Vector<Vector<uint8_t>> &p_data = Vector<Vector<uint8_t>>(), CreationSite p_site = CreationSite::current());
	RID texture_create_shared(const TextureView &p_view, RID p_with_texture);
	RID texture_create_from_extension(TextureType p_type, DataFormat p_format, TextureSamples p_samples, BitField<RenderingDevice::TextureUsageBits> p_usage, uint64_t p_image, uint64_t p_width, uint64_t p_height, uint64_t p_depth, uint64_t p_layers, uint64_t p_mipmaps = 1);
	RID texture_create_shared_from_slice(const TextureView &p_view, RID p_with_texture, uint32_t p_layer, uint32_t p_mipmap, uint32_t p_mipmaps = 1, TextureSliceType p_slice_type = TEXTURE_SLICE_2D, uint32_t p_layers = 0);
	Error texture_update(RID p_texture, uint32_t p_layer, const Vector<uint8_t> &p_data);
	Vector<uint8_t> texture_get_data(RID p_texture, uint32_t p_layer); // CPU textures will return immediately, while GPU textures will most likely force a flush
	Error texture_get_data_async(RID p_texture, uint32_t p_layer, const Callable &p_callback);

	bool texture_is_format_supported_for_usage(DataFormat p_format, BitField<TextureUsageBits> p_usage) const;
	bool texture_is_shared(RID p_texture);
	bool texture_is_valid(RID p_texture);
	TextureFormat texture_get_format(RID p_texture);
	Size2i texture_size(RID p_texture);
#ifndef DISABLE_DEPRECATED
	uint64_t texture_get_native_handle(RID p_texture);
#endif

	Error texture_copy(RID p_from_texture, RID p_to_texture, const Vector3 &p_from, const Vector3 &p_to, const Vector3 &p_size, uint32_t p_src_mipmap, uint32_t p_dst_mipmap, uint32_t p_src_layer, uint32_t p_dst_layer);
	struct TextureCopyRegion {
		RID from_texture;
		Vector3 from;
		Vector3 to;
		Vector3 size;
		uint32_t src_mipmap = 0;
		uint32_t dst_mipmap = 0;
		uint32_t src_layer = 0;
		uint32_t dst_layer = 0;
	};
	// Many regions into one texture as one command. Calls to texture_copy() with the same destination wait for each other;
	// these don't, so their regions must not overlap.
	Error texture_copy_regions(RID p_to_texture, Span<TextureCopyRegion> p_copies);
	Error texture_clear(RID p_texture, const Color &p_color, uint32_t p_base_mipmap, uint32_t p_mipmaps, uint32_t p_base_layer, uint32_t p_layers);
	Error texture_resolve_multisample(RID p_from_texture, RID p_to_texture);

	void texture_set_discardable(RID p_texture, bool p_discardable);
	bool texture_is_discardable(RID p_texture);

public:
	/*************/
	/**** VRS ****/
	/*************/

	enum VRSMethod {
		VRS_METHOD_NONE,
		VRS_METHOD_FRAGMENT_SHADING_RATE,
		VRS_METHOD_FRAGMENT_DENSITY_MAP,
	};

private:
	VRSMethod vrs_method = VRS_METHOD_NONE;
	DataFormat vrs_format = DATA_FORMAT_MAX;
	Size2i vrs_texel_size;
	bool vrs_attachment_drawable = true; // Berlenga: see vrs_is_attachment_drawable().
	bool vrs_subsampled_only = false; // Berlenga: see vrs_needs_subsampled_images().
	Size2i vrs_max_fragment_size = Size2i(1, 1); // Berlenga: the coarsest fragment the rate attachment can ask for.

	static RDG::ResourceUsage _vrs_usage_from_method(VRSMethod p_method);
	static RDD::PipelineStageBits _vrs_stages_from_method(VRSMethod p_method);
	static RDD::TextureLayout _vrs_layout_from_method(VRSMethod p_method);
	void _vrs_detect_method();

public:
	VRSMethod vrs_get_method() const;
	DataFormat vrs_get_format() const;
	Size2i vrs_get_texel_size() const;
	bool vrs_is_attachment_drawable() const { return vrs_attachment_drawable; } // Berlenga: the rate image can also be a color attachment (not on Direct3D 12).
	bool vrs_needs_subsampled_images() const { return vrs_subsampled_only; } // Berlenga: only passes whose attachments are all subsampled may take the density map (TextureFormat::is_subsampled).
	Size2i vrs_get_max_fragment_size() const { return vrs_max_fragment_size; }

	/*********************/
	/**** FRAMEBUFFER ****/
	/*********************/

	// In modern APIs, generally, framebuffers work similar to how they
	// do in OpenGL, with the exception that
	// the "format" (RDD::RenderPassID) is not dynamic
	// and must be more or less the same as the one
	// used for the render pipelines.

	struct AttachmentFormat {
		enum : uint32_t {
			UNUSED_ATTACHMENT = 0xFFFFFFFF
		};
		DataFormat format;
		TextureSamples samples;
		uint32_t usage_flags;
		AttachmentFormat() {
			format = DATA_FORMAT_R8G8B8A8_UNORM;
			samples = TEXTURE_SAMPLES_1;
			usage_flags = 0;
		}
	};

	struct FramebufferPass {
		Vector<int32_t> color_attachments;
		Vector<int32_t> input_attachments;
		Vector<int32_t> resolve_attachments;
		Vector<int32_t> preserve_attachments;
		int32_t depth_attachment = ATTACHMENT_UNUSED;
		int32_t depth_resolve_attachment = ATTACHMENT_UNUSED;
	};

	typedef int64_t FramebufferFormatID;

private:
	struct FramebufferFormatKey {
		Vector<AttachmentFormat> attachments;
		Vector<FramebufferPass> passes;
		uint32_t view_count = 1;
		VRSMethod vrs_method = VRS_METHOD_NONE;
		int32_t vrs_attachment = ATTACHMENT_UNUSED;
		Size2i vrs_texel_size;

		bool operator<(const FramebufferFormatKey &p_key) const {
			if (vrs_texel_size != p_key.vrs_texel_size) {
				return vrs_texel_size < p_key.vrs_texel_size;
			}

			if (vrs_attachment != p_key.vrs_attachment) {
				return vrs_attachment < p_key.vrs_attachment;
			}

			if (vrs_method != p_key.vrs_method) {
				return vrs_method < p_key.vrs_method;
			}

			if (view_count != p_key.view_count) {
				return view_count < p_key.view_count;
			}

			uint32_t pass_size = passes.size();
			uint32_t key_pass_size = p_key.passes.size();
			if (pass_size != key_pass_size) {
				return pass_size < key_pass_size;
			}
			const FramebufferPass *pass_ptr = passes.ptr();
			const FramebufferPass *key_pass_ptr = p_key.passes.ptr();

			for (uint32_t i = 0; i < pass_size; i++) {
				{ // Compare color attachments.
					uint32_t attachment_size = pass_ptr[i].color_attachments.size();
					uint32_t key_attachment_size = key_pass_ptr[i].color_attachments.size();
					if (attachment_size != key_attachment_size) {
						return attachment_size < key_attachment_size;
					}
					const int32_t *pass_attachment_ptr = pass_ptr[i].color_attachments.ptr();
					const int32_t *key_pass_attachment_ptr = key_pass_ptr[i].color_attachments.ptr();

					for (uint32_t j = 0; j < attachment_size; j++) {
						if (pass_attachment_ptr[j] != key_pass_attachment_ptr[j]) {
							return pass_attachment_ptr[j] < key_pass_attachment_ptr[j];
						}
					}
				}
				{ // Compare input attachments.
					uint32_t attachment_size = pass_ptr[i].input_attachments.size();
					uint32_t key_attachment_size = key_pass_ptr[i].input_attachments.size();
					if (attachment_size != key_attachment_size) {
						return attachment_size < key_attachment_size;
					}
					const int32_t *pass_attachment_ptr = pass_ptr[i].input_attachments.ptr();
					const int32_t *key_pass_attachment_ptr = key_pass_ptr[i].input_attachments.ptr();

					for (uint32_t j = 0; j < attachment_size; j++) {
						if (pass_attachment_ptr[j] != key_pass_attachment_ptr[j]) {
							return pass_attachment_ptr[j] < key_pass_attachment_ptr[j];
						}
					}
				}
				{ // Compare resolve attachments.
					uint32_t attachment_size = pass_ptr[i].resolve_attachments.size();
					uint32_t key_attachment_size = key_pass_ptr[i].resolve_attachments.size();
					if (attachment_size != key_attachment_size) {
						return attachment_size < key_attachment_size;
					}
					const int32_t *pass_attachment_ptr = pass_ptr[i].resolve_attachments.ptr();
					const int32_t *key_pass_attachment_ptr = key_pass_ptr[i].resolve_attachments.ptr();

					for (uint32_t j = 0; j < attachment_size; j++) {
						if (pass_attachment_ptr[j] != key_pass_attachment_ptr[j]) {
							return pass_attachment_ptr[j] < key_pass_attachment_ptr[j];
						}
					}
				}
				{ // Compare preserve attachments.
					uint32_t attachment_size = pass_ptr[i].preserve_attachments.size();
					uint32_t key_attachment_size = key_pass_ptr[i].preserve_attachments.size();
					if (attachment_size != key_attachment_size) {
						return attachment_size < key_attachment_size;
					}
					const int32_t *pass_attachment_ptr = pass_ptr[i].preserve_attachments.ptr();
					const int32_t *key_pass_attachment_ptr = key_pass_ptr[i].preserve_attachments.ptr();

					for (uint32_t j = 0; j < attachment_size; j++) {
						if (pass_attachment_ptr[j] != key_pass_attachment_ptr[j]) {
							return pass_attachment_ptr[j] < key_pass_attachment_ptr[j];
						}
					}
				}
				if (pass_ptr[i].depth_attachment != key_pass_ptr[i].depth_attachment) {
					return pass_ptr[i].depth_attachment < key_pass_ptr[i].depth_attachment;
				}
			}

			int as = attachments.size();
			int bs = p_key.attachments.size();
			if (as != bs) {
				return as < bs;
			}

			const AttachmentFormat *af_a = attachments.ptr();
			const AttachmentFormat *af_b = p_key.attachments.ptr();
			for (int i = 0; i < as; i++) {
				const AttachmentFormat &a = af_a[i];
				const AttachmentFormat &b = af_b[i];
				if (a.format != b.format) {
					return a.format < b.format;
				}
				if (a.samples != b.samples) {
					return a.samples < b.samples;
				}
				if (a.usage_flags != b.usage_flags) {
					return a.usage_flags < b.usage_flags;
				}
			}

			return false; // Equal.
		}
	};

	static RDD::RenderPassID _render_pass_create(RenderingDeviceDriver *p_driver, const Vector<AttachmentFormat> &p_attachments, const Vector<FramebufferPass> &p_passes, VectorView<RDD::AttachmentLoadOp> p_load_ops, VectorView<RDD::AttachmentStoreOp> p_store_ops, uint32_t p_view_count = 1, VRSMethod p_vrs_method = VRS_METHOD_NONE, int32_t p_vrs_attachment = -1, Size2i p_vrs_texel_size = Size2i(), Vector<TextureSamples> *r_samples = nullptr);
	static RDD::RenderPassID _render_pass_create_from_graph(RenderingDeviceDriver *p_driver, VectorView<RDD::AttachmentLoadOp> p_load_ops, VectorView<RDD::AttachmentStoreOp> p_store_ops, void *p_user_data);

	// This is a cache and it's never freed, it ensures
	// IDs for a given format are always unique.
	RBMap<FramebufferFormatKey, FramebufferFormatID> framebuffer_format_cache;
	struct FramebufferFormat {
		const RBMap<FramebufferFormatKey, FramebufferFormatID>::Element *E;
		RDD::RenderPassID render_pass; // Here for constructing shaders, never used, see section (7.2. Render Pass Compatibility from Vulkan spec).
		Vector<TextureSamples> pass_samples;
		uint32_t view_count = 1; // Number of views.
	};

	HashMap<FramebufferFormatID, FramebufferFormat> framebuffer_formats;

	struct Framebuffer {
		FramebufferFormatID format_id;
		uint32_t storage_mask = 0;
		Vector<RID> texture_ids;
		InvalidationCallback invalidated_callback = nullptr;
		void *invalidated_callback_userdata = nullptr;
		RDG::FramebufferCache *framebuffer_cache = nullptr;
		Size2 size;
		uint32_t view_count;
	};

	RID_Owner<Framebuffer, true> framebuffer_owner;

public:
	// This ID is warranted to be unique for the same formats, does not need to be freed
	FramebufferFormatID framebuffer_format_create(const Vector<AttachmentFormat> &p_format, uint32_t p_view_count = 1, int32_t p_vrs_attachment = -1);
	FramebufferFormatID framebuffer_format_create_multipass(const Vector<AttachmentFormat> &p_attachments, const Vector<FramebufferPass> &p_passes, uint32_t p_view_count = 1, int32_t p_vrs_attachment = -1);
	FramebufferFormatID framebuffer_format_create_empty(TextureSamples p_samples = TEXTURE_SAMPLES_1);
	TextureSamples framebuffer_format_get_texture_samples(FramebufferFormatID p_format, uint32_t p_pass = 0);
	// The pass's color attachments (blend states must cover them).
	uint32_t framebuffer_format_get_color_attachment_count(FramebufferFormatID p_format, uint32_t p_pass = 0);
	bool framebuffer_format_has_stencil(FramebufferFormatID p_format, uint32_t p_pass = 0);
	DataFormat framebuffer_format_get_depth_format(FramebufferFormatID p_format, uint32_t p_pass = 0); // DATA_FORMAT_MAX: no depth.

	RID framebuffer_create(const Vector<RID> &p_texture_attachments, FramebufferFormatID p_format_check = INVALID_ID, uint32_t p_view_count = 1);
	RID framebuffer_create_multipass(const Vector<RID> &p_texture_attachments, const Vector<FramebufferPass> &p_passes, FramebufferFormatID p_format_check = INVALID_ID, uint32_t p_view_count = 1);
	RID framebuffer_create_empty(const Size2i &p_size, TextureSamples p_samples = TEXTURE_SAMPLES_1, FramebufferFormatID p_format_check = INVALID_ID);
	bool framebuffer_is_valid(RID p_framebuffer) const;
	void framebuffer_set_invalidation_callback(RID p_framebuffer, InvalidationCallback p_callback, void *p_userdata);

	FramebufferFormatID framebuffer_get_format(RID p_framebuffer);
	Size2 framebuffer_get_size(RID p_framebuffer);

	/*****************/
	/**** SAMPLER ****/
	/*****************/
private:
	RID_Owner<RDD::SamplerID, true> sampler_owner;

public:
	RID sampler_create(const SamplerState &p_state);
	bool sampler_is_format_supported_for_filter(DataFormat p_format, SamplerFilter p_sampler_filter) const;

	/**********************/
	/**** VERTEX ARRAY ****/
	/**********************/

	typedef int64_t VertexFormatID;

private:
	// Vertex buffers in Vulkan are similar to how
	// they work in OpenGL, except that instead of
	// an attribute index, there is a buffer binding
	// index (for binding the buffers in real-time)
	// and a location index (what is used in the shader).
	//
	// This mapping is done here internally, and it's not
	// exposed.

	RID_Owner<Buffer, true> vertex_buffer_owner;

	struct VertexDescriptionKey {
		Vector<VertexAttribute> vertex_formats;

		bool operator==(const VertexDescriptionKey &p_key) const {
			int vdc = vertex_formats.size();
			int vdck = p_key.vertex_formats.size();

			if (vdc != vdck) {
				return false;
			} else {
				const VertexAttribute *a_ptr = vertex_formats.ptr();
				const VertexAttribute *b_ptr = p_key.vertex_formats.ptr();
				for (int i = 0; i < vdc; i++) {
					const VertexAttribute &a = a_ptr[i];
					const VertexAttribute &b = b_ptr[i];

					if (a.location != b.location) {
						return false;
					}
					if (a.offset != b.offset) {
						return false;
					}
					if (a.format != b.format) {
						return false;
					}
					if (a.stride != b.stride) {
						return false;
					}
					if (a.frequency != b.frequency) {
						return false;
					}
				}
				return true; // They are equal.
			}
		}

		uint32_t hash() const {
			int vdc = vertex_formats.size();
			uint32_t h = hash_murmur3_one_32(vdc);
			const VertexAttribute *ptr = vertex_formats.ptr();
			for (int i = 0; i < vdc; i++) {
				const VertexAttribute &vd = ptr[i];
				h = hash_murmur3_one_32(vd.location, h);
				h = hash_murmur3_one_32(vd.offset, h);
				h = hash_murmur3_one_32(vd.format, h);
				h = hash_murmur3_one_32(vd.stride, h);
				h = hash_murmur3_one_32(vd.frequency, h);
			}
			return hash_fmix32(h);
		}
	};

	struct VertexDescriptionHash {
		static _FORCE_INLINE_ uint32_t hash(const VertexDescriptionKey &p_key) {
			return p_key.hash();
		}
	};

	// This is a cache and it's never freed, it ensures that
	// ID used for a specific format always remain the same.
	HashMap<VertexDescriptionKey, VertexFormatID, VertexDescriptionHash> vertex_format_cache;

	struct VertexDescriptionCache {
		Vector<VertexAttribute> vertex_formats;
		VertexAttributeBindingsMap bindings;
		RDD::VertexFormatID driver_id;
	};

	HashMap<VertexFormatID, VertexDescriptionCache> vertex_formats;

	struct VertexArray {
		RID buffer;
		VertexFormatID description;
		int vertex_count = 0;
		uint32_t max_instances_allowed = 0;

		Vector<RDD::BufferID> buffers; // Not owned, just referenced.
		Vector<RDG::ResourceTracker *> draw_trackers; // Not owned, just referenced.
		Vector<uint64_t> offsets;
		Vector<int32_t> transfer_worker_indices;
		Vector<uint64_t> transfer_worker_operations;
		HashSet<RID> untracked_buffers;
	};

	RID_Owner<VertexArray, true> vertex_array_owner;

	struct IndexBuffer : public Buffer {
		uint32_t max_index = 0; // Used for validation.
		uint32_t index_count = 0;
		IndexBufferFormat format = INDEX_BUFFER_FORMAT_UINT16;
		bool supports_restart_indices = false;
	};

	RID_Owner<IndexBuffer, true> index_buffer_owner;

	struct IndexArray {
		uint32_t max_index = 0; // Remember the maximum index here too, for validation.
		RDD::BufferID driver_id; // Not owned, inherited from index buffer.
		RDG::ResourceTracker *draw_tracker = nullptr; // Not owned, inherited from index buffer.
		uint32_t offset = 0;
		uint32_t indices = 0;
		IndexBufferFormat format = INDEX_BUFFER_FORMAT_UINT16;
		bool supports_restart_indices = false;
		int32_t transfer_worker_index = -1;
		uint64_t transfer_worker_operation = 0;
	};

	RID_Owner<IndexArray, true> index_array_owner;

public:
	enum BufferCreationBits {
		BUFFER_CREATION_DEVICE_ADDRESS_BIT = (1 << 0),
		BUFFER_CREATION_AS_STORAGE_BIT = (1 << 1),
		BUFFER_CREATION_DYNAMIC_PERSISTENT_BIT = (1 << 2),
		BUFFER_CREATION_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT = (1 << 3),
		// The buffer holds an opacity micromap's states or triangle array, read by micromap_build(). Its base
		// address is a multiple of 256, as the build's input addresses must be.
		BUFFER_CREATION_MICROMAP_BUILD_INPUT_READ_ONLY_BIT = (1 << 4),
		// The buffer holds cluster acceleration structures (templates, CLAS, cluster BLASes) that cluster_build()
		// writes at explicit addresses in it. Needs get_cluster_acceleration_structure_capabilities().supported.
		BUFFER_CREATION_CLUSTER_STORAGE_BIT = (1 << 5),
	};

	enum StorageBufferUsage {
		STORAGE_BUFFER_USAGE_DISPATCH_INDIRECT = (1 << 0),
	};

	RID vertex_buffer_create(uint32_t p_size_bytes, Span<uint8_t> p_data = {}, BitField<BufferCreationBits> p_creation_bits = 0, CreationSite p_site = CreationSite::current());
	RID _vertex_buffer_create(uint32_t p_size_bytes, const Vector<uint8_t> &p_data, BitField<BufferCreationBits> p_creation_bits = 0) {
		return vertex_buffer_create(p_size_bytes, p_data, p_creation_bits, CreationSite::script());
	}

	// This ID is warranted to be unique for the same formats, does not need to be freed
	VertexFormatID vertex_format_create(const Vector<VertexAttribute> &p_vertex_descriptions);
	RID vertex_array_create(uint32_t p_vertex_count, VertexFormatID p_vertex_format, const Vector<RID> &p_src_buffers, const Vector<uint64_t> &p_offsets = Vector<uint64_t>());

	RID index_buffer_create(uint32_t p_index_count, IndexBufferFormat p_format, Span<uint8_t> p_data = {}, bool p_use_restart_indices = false, BitField<BufferCreationBits> p_creation_bits = 0, CreationSite p_site = CreationSite::current());
	// A part of an immutable index buffer as an index buffer of its own, in the same memory: draws can take the whole and
	// everything else the part. p_first_index is at a multiple of BUFFER_RANGE_ALIGNMENT bytes. Freed before p_index_buffer,
	// or with it. Updating a part does not hold back draws from the whole. Only with SUPPORTS_BUFFER_RANGES.
	RID index_buffer_create_range(RID p_index_buffer, uint32_t p_first_index, uint32_t p_index_count, CreationSite p_site = CreationSite::current());
	RID _index_buffer_create(uint32_t p_index_count, IndexBufferFormat p_format, const Vector<uint8_t> &p_data, bool p_use_restart_indices = false, BitField<BufferCreationBits> p_creation_bits = 0) {
		return index_buffer_create(p_index_count, p_format, p_data, p_use_restart_indices, p_creation_bits, CreationSite::script());
	}

	RID index_array_create(RID p_index_buffer, uint32_t p_index_offset, uint32_t p_index_count);

private:
	BitField<RDD::BufferUsageBits> _creation_to_usage_bits(BitField<BufferCreationBits> p_creation_bits);

	/****************/
	/**** SHADER ****/
	/****************/

	// Some APIs (e.g., Vulkan) specifies a really complex behavior for the application
	// in order to tell when descriptor sets need to be re-bound (or not).
	// "When binding a descriptor set (see Descriptor Set Binding) to set
	//  number N, if the previously bound descriptor sets for sets zero
	//  through N-1 were all bound using compatible pipeline layouts,
	//  then performing this binding does not disturb any of the lower numbered sets.
	//  If, additionally, the previous bound descriptor set for set N was
	//  bound using a pipeline layout compatible for set N, then the bindings
	//  in sets numbered greater than N are also not disturbed."
	// As a result, we need to figure out quickly when something is no longer "compatible".
	// in order to avoid costly rebinds.

private:
	struct UniformSetFormat {
		Vector<ShaderUniform> uniforms;

		_FORCE_INLINE_ bool operator<(const UniformSetFormat &p_other) const {
			if (uniforms.size() != p_other.uniforms.size()) {
				return uniforms.size() < p_other.uniforms.size();
			}
			for (int i = 0; i < uniforms.size(); i++) {
				if (uniforms[i] < p_other.uniforms[i]) {
					return true;
				} else if (p_other.uniforms[i] < uniforms[i]) {
					return false;
				}
			}
			return false;
		}
	};

	// Always grows, never shrinks, ensuring unique IDs, but we assume
	// the amount of formats will never be a problem, as the amount of shaders
	// in a game is limited.
	RBMap<UniformSetFormat, uint32_t> uniform_set_format_cache;

	// Shaders in Vulkan are just pretty much
	// precompiled blocks of SPIR-V bytecode. They
	// are most likely not really compiled to host
	// assembly until a pipeline is created.
	//
	// When supplying the shaders, this implementation
	// will use the reflection abilities of glslang to
	// understand and cache everything required to
	// create and use the descriptor sets (Vulkan's
	// biggest pain).
	//
	// Additionally, hashes are created for every set
	// to do quick validation and ensuring the user
	// does not submit something invalid.

	struct Shader : public ShaderReflection {
		String name; // Used for debug.
		RDD::ShaderID driver_id;
		uint32_t layout_hash = 0;
		BitField<RDD::PipelineStageBits> stage_bits = {};
		Vector<uint32_t> set_formats;
		Vector<uint64_t> pre_raster_bindings; // Of each set, a bit for each binding the vertex work names. The last bit: 63 and up.
		uint32_t largest_stage_size = 0; // Bytes of the code handed to the driver.
	};

	String _shader_uniform_debug(RID p_shader, int p_set = -1);

	RID_Owner<Shader, true> shader_owner;

#ifndef DISABLE_DEPRECATED
public:
	enum BarrierMask{
		BARRIER_MASK_VERTEX = 1,
		BARRIER_MASK_FRAGMENT = 8,
		BARRIER_MASK_COMPUTE = 2,
		BARRIER_MASK_TRANSFER = 4,

		BARRIER_MASK_RASTER = BARRIER_MASK_VERTEX | BARRIER_MASK_FRAGMENT, // 9,
		BARRIER_MASK_ALL_BARRIERS = 0x7FFF, // all flags set
		BARRIER_MASK_NO_BARRIER = 0x8000,
	};

	enum InitialAction{
		INITIAL_ACTION_LOAD,
		INITIAL_ACTION_CLEAR,
		INITIAL_ACTION_DISCARD,
		INITIAL_ACTION_MAX,
		INITIAL_ACTION_CLEAR_REGION = INITIAL_ACTION_CLEAR,
		INITIAL_ACTION_CLEAR_REGION_CONTINUE = INITIAL_ACTION_CLEAR,
		INITIAL_ACTION_KEEP = INITIAL_ACTION_LOAD,
		INITIAL_ACTION_DROP = INITIAL_ACTION_DISCARD,
		INITIAL_ACTION_CONTINUE = INITIAL_ACTION_LOAD,
	};

	enum FinalAction{
		FINAL_ACTION_STORE,
		FINAL_ACTION_DISCARD,
		FINAL_ACTION_MAX,
		FINAL_ACTION_READ = FINAL_ACTION_STORE,
		FINAL_ACTION_CONTINUE = FINAL_ACTION_STORE,
	};

	void barrier(BitField<BarrierMask> p_from = BARRIER_MASK_ALL_BARRIERS, BitField<BarrierMask> p_to = BARRIER_MASK_ALL_BARRIERS);
	void full_barrier();
	void draw_command_insert_label(String p_label_name, const Color &p_color = Color(1, 1, 1, 1));
	Error draw_list_begin_split(RID p_framebuffer, uint32_t p_splits, DrawListID *r_split_ids, InitialAction p_initial_color_action, FinalAction p_final_color_action, InitialAction p_initial_depth_action, FinalAction p_final_depth_action, const Vector<Color> &p_clear_color_values = Vector<Color>(), float p_clear_depth = 1.0, uint32_t p_clear_stencil = 0, const Rect2 &p_region = Rect2(), const Vector<RID> &p_storage_textures = Vector<RID>());
	Error draw_list_switch_to_next_pass_split(uint32_t p_splits, DrawListID *r_split_ids);
	Vector<int64_t> _draw_list_begin_split(RID p_framebuffer, uint32_t p_splits, InitialAction p_initial_color_action, FinalAction p_final_color_action, InitialAction p_initial_depth_action, FinalAction p_final_depth_action, const Vector<Color> &p_clear_color_values = Vector<Color>(), float p_clear_depth = 1.0, uint32_t p_clear_stencil = 0, const Rect2 &p_region = Rect2(), const TypedArray<RID> &p_storage_textures = TypedArray<RID>());
	Vector<int64_t> _draw_list_switch_to_next_pass_split(uint32_t p_splits);

private:
	void _draw_list_end_bind_compat_81356(BitField<BarrierMask> p_post_barrier);
	void _compute_list_end_bind_compat_81356(BitField<BarrierMask> p_post_barrier);
	void _barrier_bind_compat_81356(BitField<BarrierMask> p_from, BitField<BarrierMask> p_to);

	void _draw_list_end_bind_compat_84976(BitField<BarrierMask> p_post_barrier);
	void _compute_list_end_bind_compat_84976(BitField<BarrierMask> p_post_barrier);
	InitialAction _convert_initial_action_84976(InitialAction p_old_initial_action);
	FinalAction _convert_final_action_84976(FinalAction p_old_final_action);
	DrawListID _draw_list_begin_bind_compat_84976(RID p_framebuffer, InitialAction p_initial_color_action, FinalAction p_final_color_action, InitialAction p_initial_depth_action, FinalAction p_final_depth_action, const Vector<Color> &p_clear_color_values, float p_clear_depth, uint32_t p_clear_stencil, const Rect2 &p_region, const TypedArray<RID> &p_storage_textures);
	ComputeListID _compute_list_begin_bind_compat_84976(bool p_allow_draw_overlap);
	Error _buffer_update_bind_compat_84976(RID p_buffer, uint32_t p_offset, uint32_t p_size, const Vector<uint8_t> &p_data, BitField<BarrierMask> p_post_barrier);
	Error _buffer_clear_bind_compat_84976(RID p_buffer, uint32_t p_offset, uint32_t p_size, BitField<BarrierMask> p_post_barrier);
	Error _texture_update_bind_compat_84976(RID p_texture, uint32_t p_layer, const Vector<uint8_t> &p_data, BitField<BarrierMask> p_post_barrier);
	Error _texture_copy_bind_compat_84976(RID p_from_texture, RID p_to_texture, const Vector3 &p_from, const Vector3 &p_to, const Vector3 &p_size, uint32_t p_src_mipmap, uint32_t p_dst_mipmap, uint32_t p_src_layer, uint32_t p_dst_layer, BitField<BarrierMask> p_post_barrier);
	Error _texture_clear_bind_compat_84976(RID p_texture, const Color &p_color, uint32_t p_base_mipmap, uint32_t p_mipmaps, uint32_t p_base_layer, uint32_t p_layers, BitField<BarrierMask> p_post_barrier);
	Error _texture_resolve_multisample_bind_compat_84976(RID p_from_texture, RID p_to_texture, BitField<BarrierMask> p_post_barrier);

	FramebufferFormatID _screen_get_framebuffer_format_bind_compat_87340() const;

	DrawListID _draw_list_begin_bind_compat_90993(RID p_framebuffer, InitialAction p_initial_color_action, FinalAction p_final_color_action, InitialAction p_initial_depth_action, FinalAction p_final_depth_action, const Vector<Color> &p_clear_color_values, float p_clear_depth, uint32_t p_clear_stencil, const Rect2 &p_region);

	DrawListID _draw_list_begin_bind_compat_98670(RID p_framebuffer, InitialAction p_initial_color_action, FinalAction p_final_color_action, InitialAction p_initial_depth_action, FinalAction p_final_depth_action, const Vector<Color> &p_clear_color_values, float p_clear_depth, uint32_t p_clear_stencil, const Rect2 &p_region, uint32_t p_breadcrumb);

	RID _uniform_buffer_create_bind_compat_101561(uint32_t p_size_bytes, const Vector<uint8_t> &p_data);
	RID _vertex_buffer_create_bind_compat_101561(uint32_t p_size_bytes, const Vector<uint8_t> &p_data, bool p_use_as_storage);
	RID _index_buffer_create_bind_compat_101561(uint32_t p_size_indices, IndexBufferFormat p_format, const Vector<uint8_t> &p_data, bool p_use_restart_indices);
	RID _storage_buffer_create_bind_compat_101561(uint32_t p_size, const Vector<uint8_t> &p_data, BitField<StorageBufferUsage> p_usage);
#endif

public:
	RenderingDeviceDriver *get_device_driver() const { return driver; }
	RenderingContextDriver *get_context_driver() const { return context; }

	const RDD::Capabilities &get_device_capabilities() const { return driver->get_capabilities(); }

	bool has_feature(const Features p_feature) const;

	// p_target_format: another driver's, when the shader is baked for it (its SPIR-V version can differ).
	Vector<uint8_t> shader_compile_spirv_from_source(ShaderStage p_stage, const String &p_source_code, ShaderLanguage p_language = SHADER_LANGUAGE_GLSL, String *r_error = nullptr, bool p_allow_cache = true, const RenderingShaderContainerFormat *p_target_format = nullptr);
	Vector<uint8_t> shader_compile_binary_from_spirv(const Vector<ShaderStageSPIRVData> &p_spirv, const String &p_shader_name = "");

	RID shader_create_from_spirv(const Vector<ShaderStageSPIRVData> &p_spirv, const String &p_shader_name = "");
	RID shader_create_from_bytecode(const Vector<uint8_t> &p_shader_binary, RID p_placeholder = RID());
	RID shader_create_placeholder();
	void shader_destroy_modules(RID p_shader);

	uint64_t shader_get_vertex_input_attribute_mask(RID p_shader);

	/******************/
	/**** UNIFORMS ****/
	/******************/
	String get_perf_report() const;

	/*****************/
	/**** BUFFERS ****/
	/*****************/

	RID uniform_buffer_create(uint32_t p_size_bytes, Span<uint8_t> p_data = {}, BitField<BufferCreationBits> p_creation_bits = 0, CreationSite p_site = CreationSite::current());
	RID _uniform_buffer_create(uint32_t p_size_bytes, const Vector<uint8_t> &p_data, BitField<BufferCreationBits> p_creation_bits = 0) {
		return uniform_buffer_create(p_size_bytes, p_data, p_creation_bits, CreationSite::script());
	}

	RID storage_buffer_create(uint32_t p_size_bytes, Span<uint8_t> p_data = {}, BitField<StorageBufferUsage> p_usage = 0, BitField<BufferCreationBits> p_creation_bits = 0, CreationSite p_site = CreationSite::current());
	// The buffer only fills a binding of shaders that never write it in the passes it is bound to. Without this, a pass that
	// binds it where the shader declares a writable buffer waits for every other pass that does.
	void storage_buffer_set_stand_in(RID p_buffer);
	RID _storage_buffer_create(uint32_t p_size_bytes, const Vector<uint8_t> &p_data, BitField<StorageBufferUsage> p_usage = 0, BitField<BufferCreationBits> p_creation_bits = 0) {
		return storage_buffer_create(p_size_bytes, p_data, p_usage, p_creation_bits, CreationSite::script());
	}

	RID texture_buffer_create(uint32_t p_size_elements, DataFormat p_format, Span<uint8_t> p_data = {}, CreationSite p_site = CreationSite::current());
	RID _texture_buffer_create(uint32_t p_size_elements, DataFormat p_format, const Vector<uint8_t> &p_data) {
		return texture_buffer_create(p_size_elements, p_format, p_data, CreationSite::script());
	}

	struct Uniform {
		UniformType uniform_type = UNIFORM_TYPE_IMAGE;
		uint32_t binding = 0; // Binding index as specified in shader.
		// This flag specifies that this is an immutable sampler to be set when creating pipeline layout.
		bool immutable_sampler = false;
		// This flag specifies that this uniform uses descriptor indexing. Note that his can only be used by the last uniform in the set.
		bool variable_count = false;

	private:
		// In most cases only one ID is provided per binding, so avoid allocating memory unnecessarily for performance.
		RID id; // If only one is provided, this is used.
		Vector<RID> ids; // If multiple ones are provided, this is used instead.

	public:
		_FORCE_INLINE_ uint32_t get_id_count() const {
			return (id.is_valid() ? 1 : ids.size());
		}

		_FORCE_INLINE_ RID get_id(uint32_t p_idx) const {
			if (id.is_valid()) {
				ERR_FAIL_COND_V(p_idx != 0, RID());
				return id;
			} else {
				return ids[p_idx];
			}
		}
		_FORCE_INLINE_ void set_id(uint32_t p_idx, RID p_id) {
			if (id.is_valid()) {
				ERR_FAIL_COND(p_idx != 0);
				id = p_id;
			} else {
				ids.write[p_idx] = p_id;
			}
		}

		_FORCE_INLINE_ void append_id(RID p_id) {
			if (ids.is_empty()) {
				if (id == RID()) {
					id = p_id;
				} else {
					ids.push_back(id);
					ids.push_back(p_id);
					id = RID();
				}
			} else {
				ids.push_back(p_id);
			}
		}

		_FORCE_INLINE_ void clear_ids() {
			id = RID();
			ids.clear();
		}

		_FORCE_INLINE_ Uniform(UniformType p_type, int p_binding, RID p_id) {
			uniform_type = p_type;
			binding = p_binding;
			id = p_id;
		}
		_FORCE_INLINE_ Uniform(UniformType p_type, int p_binding, const Vector<RID> &p_ids) {
			uniform_type = p_type;
			binding = p_binding;
			ids = p_ids;
		}
		_FORCE_INLINE_ Uniform() = default;
	};

	typedef Uniform PipelineImmutableSampler;
	RID shader_create_from_bytecode_with_samplers(const Vector<uint8_t> &p_shader_binary, RID p_placeholder = RID(), const Vector<PipelineImmutableSampler> &p_immutable_samplers = Vector<PipelineImmutableSampler>());

private:
	static const uint32_t MAX_UNIFORM_SETS = 16;
	static const uint32_t MAX_PUSH_CONSTANT_SIZE = 128;

	// This structure contains the descriptor set. They _need_ to be allocated
	// for a shader (and will be erased when this shader is erased), but should
	// work for other shaders as long as the hash matches. This covers using
	// them in shader variants.
	//
	// Keep also in mind that you can share buffers between descriptor sets, so
	// the above restriction is not too serious.

	struct UniformSet {
		uint32_t format = 0;
		RID shader_id;
		uint32_t shader_set = 0;
		RDD::UniformSetID driver_id;
		struct AttachableTexture {
			uint32_t bind = 0;
			RID texture;
		};

		struct SharedTexture {
			uint32_t writing = 0;
			RID texture;
		};

		LocalVector<AttachableTexture> attachable_textures; // Used for validation.
		Vector<RDG::ResourceTracker *> draw_trackers;
		Vector<RDG::ResourceUsage> draw_trackers_usage;
		LocalVector<uint32_t> draw_trackers_binding; // Shorter than the trackers when some came later: those count as read by any stage.
		HashMap<RID, RDG::ResourceUsage> untracked_usage;
		LocalVector<SharedTexture> shared_textures_to_update;
		LocalVector<RID> pending_clear_textures;
		Vector<RID> acceleration_structures; // Used for validation.
		InvalidationCallback invalidated_callback = nullptr;
		void *invalidated_callback_userdata = nullptr;

		// Stored for uniform set re-creation during texture replacement.
		LocalVector<Uniform> bound_uniforms;
		bool is_linear_pool = false;
	};

	RID_Owner<UniformSet, true> uniform_set_owner;

	void _uniform_set_update_shared(UniformSet *p_uniform_set);
	void _uniform_set_update_clears(UniformSet *p_uniform_set);

public:
	/** Bake a set of uniforms that can be bound at runtime with the given shader.
	 * @remark				Setting p_linear_pool = true while keeping the RID around for longer than the current frame will result in undefined behavior.
	 * @param p_uniforms	The uniforms to bake into a set.
	 * @param p_shader		The shader you intend to bind these uniforms with.
	 * @param p_set_index	The set. Should be in range [0; 4)
	 *						The value 4 comes from physical_device_properties.limits.maxBoundDescriptorSets. Vulkan only guarantees maxBoundDescriptorSets >= 4 (== 4 is very common on Mobile).
	 * @param p_linear_pool	If you call this function every frame (and free the returned RID within the same frame!), set it to true for better performance.
	 *						If you plan on keeping the return value around for more than one frame (e.g. Sets that are created once and reused forever) you MUST set it to false.
	 * @return				Baked descriptor set.
	 */
	RID uniform_set_create(const VectorView<Uniform> &p_uniforms, RID p_shader, uint32_t p_shader_set, bool p_linear_pool = false);
	bool uniform_set_is_valid(RID p_uniform_set);
	void uniform_set_set_invalidation_callback(RID p_uniform_set, InvalidationCallback p_callback, void *p_userdata);

	bool uniform_sets_have_linear_pools() const;

	/*******************/
	/**** PIPELINES ****/
	/*******************/

	// Render pipeline contains ALL the
	// information required for drawing.
	// This includes all the rasterizer state
	// as well as shader used, framebuffer format,
	// etc.
	// While the pipeline is just a single object
	// (VkPipeline) a lot of values are also saved
	// here to do validation (vulkan does none by
	// default) and warn the user if something
	// was not supplied as intended.
private:
	struct RenderPipeline {
		// Cached values for validation.
#ifdef DEBUG_ENABLED
		struct Validation {
			FramebufferFormatID framebuffer_format;
			uint32_t render_pass = 0;
			uint32_t dynamic_state = 0;
			VertexFormatID vertex_format;
			bool uses_restart_indices = false;
			uint32_t primitive_minimum = 0;
			uint32_t primitive_divisor = 0;
		} validation;
#endif
		// Actual pipeline.
		RID shader;
		RDD::ShaderID shader_driver_id;
		uint32_t shader_layout_hash = 0;
		Vector<uint32_t> set_formats;
		Vector<uint64_t> pre_raster_bindings;
		RDD::PipelineID driver_id;
		BitField<RDD::PipelineStageBits> stage_bits = {};
		uint32_t push_constant_size = 0;
	};

	RID_Owner<RenderPipeline, true> render_pipeline_owner;

	bool pipeline_cache_enabled = false;
	WorkerThreadPool::TaskID pipeline_cache_save_task = WorkerThreadPool::INVALID_TASK_ID;
	uint64_t pipeline_cache_check_usec = 0;
	// Guards the fields above, never held across a driver call. The driver's cache reads wait while another thread
	// compiles a pipeline against that cache (minutes for a large ray tracing pipeline), so they run on the save task
	// and under no lock the render thread takes.
	Mutex pipeline_cache_mutex;

	static void _save_pipeline_cache(void *p_data);

	struct ComputePipeline {
		RID shader;
		RDD::ShaderID shader_driver_id;
		uint32_t shader_layout_hash = 0;
		Vector<uint32_t> set_formats;
		Vector<uint64_t> pre_raster_bindings;
		RDD::PipelineID driver_id;
		uint32_t push_constant_size = 0;
		uint32_t local_group_size[3] = { 0, 0, 0 };
	};

	RID_Owner<ComputePipeline, true> compute_pipeline_owner;

	struct RaytracingPipeline {
		RID layout_defining_shader;
		RDD::ShaderID layout_defining_shader_driver_id;
		uint32_t layout_defining_shader_layout_hash = 0;
		Vector<uint32_t> set_formats;
		RDD::RaytracingPipelineID driver_id;
		uint32_t push_constant_size = 0;
		Buffer sbt_buffer;
		uint32_t raygen_shader_count = 0;
		uint32_t miss_shader_count = 0;
		uint32_t hit_group_count = 0;
		// Per hit group, the pipeline group index of its callable shader (UINT32_MAX: none). Empty when no hit group
		// has one.
		Vector<uint32_t> hit_group_callable_groups;
	};

	Error _raytracing_pipeline_create_sbt_buffer(RDD::RaytracingPipelineID p_raytracing_pipeline, uint32_t p_raygen_shader_count, uint32_t p_miss_shader_count, Buffer &r_sbt_buffer);

	RID_Owner<RaytracingPipeline, true> raytracing_pipeline_owner;

public:
	RID render_pipeline_create(RID p_shader, FramebufferFormatID p_framebuffer_format, VertexFormatID p_vertex_format, RenderPrimitive p_render_primitive, const PipelineRasterizationState &p_rasterization_state, const PipelineMultisampleState &p_multisample_state, const PipelineDepthStencilState &p_depth_stencil_state, const PipelineColorBlendState &p_blend_state, BitField<PipelineDynamicStateFlags> p_dynamic_state_flags = 0, uint32_t p_for_render_pass = 0, const Vector<PipelineSpecializationConstant> &p_specialization_constants = Vector<PipelineSpecializationConstant>());
	bool render_pipeline_is_valid(RID p_pipeline);

	RID compute_pipeline_create(RID p_shader, const Vector<PipelineSpecializationConstant> &p_specialization_constants = Vector<PipelineSpecializationConstant>());
	bool compute_pipeline_is_valid(RID p_pipeline);

	struct PipelineShader {
		RID shader;
		Vector<PipelineSpecializationConstant> specialization_constants;

		bool is_valid() const {
			return shader.is_valid();
		}
	};

	struct HitGroup {
		PipelineShader closest_hit_shader;
		PipelineShader any_hit_shader;
		PipelineShader intersection_shader;
		// Optional. A hit SBT keeps a callable shader binding table beside its hit records: record i of it calls the
		// callable of the hit group in hit record i, so a shader that only has an instance's hit SBT record offset (a
		// ray query candidate's) runs that hit group's own code with executeCallableEXT(record offset, ...).
		PipelineShader callable_shader;
	};

	RID raytracing_pipeline_create(Span<PipelineShader> p_raygen_shaders, Span<PipelineShader> p_miss_shaders, Span<HitGroup> p_hit_groups, uint32_t p_max_trace_recursion_depth);
	bool raytracing_pipeline_is_valid(RID p_pipeline);

	void update_pipeline_cache(bool p_closing = false);

private:
	/****************/
	/**** SCREEN ****/
	/****************/
	HashMap<DisplayServerEnums::WindowID, RDD::SwapChainID> screen_swap_chains;
	HashMap<DisplayServerEnums::WindowID, RDD::FramebufferID> screen_framebuffers;

	uint32_t _get_swap_chain_desired_count() const;

public:
	Error screen_create(DisplayServerEnums::WindowID p_screen = DisplayServerEnums::MAIN_WINDOW_ID);
	Error screen_prepare_for_drawing(DisplayServerEnums::WindowID p_screen = DisplayServerEnums::MAIN_WINDOW_ID);
	int screen_get_width(DisplayServerEnums::WindowID p_screen = DisplayServerEnums::MAIN_WINDOW_ID) const;
	int screen_get_height(DisplayServerEnums::WindowID p_screen = DisplayServerEnums::MAIN_WINDOW_ID) const;
	int screen_get_pre_rotation_degrees(DisplayServerEnums::WindowID p_screen = DisplayServerEnums::MAIN_WINDOW_ID) const;
	FramebufferFormatID screen_get_framebuffer_format(DisplayServerEnums::WindowID p_screen = DisplayServerEnums::MAIN_WINDOW_ID) const;
	ColorSpace screen_get_color_space(DisplayServerEnums::WindowID p_screen = DisplayServerEnums::MAIN_WINDOW_ID) const;
	bool screen_get_hdr_output_supported(DisplayServerEnums::WindowID p_screen = DisplayServerEnums::MAIN_WINDOW_ID) const;
	Error screen_free(DisplayServerEnums::WindowID p_screen = DisplayServerEnums::MAIN_WINDOW_ID);

private:
	/********************************/
	/**** ACCELERATION STRUCTURE ****/
	/********************************/

	// A partitioned TLAS's instances as the driver last got them (partitioned mode, rendering_device_ptlas.cpp).
	struct PTLASState {
		static constexpr uint32_t GLOBAL = RDD::PTLAS_GLOBAL_PARTITION;
		static constexpr uint32_t NONE = UINT32_MAX;

		uint32_t partition_count = 0;
		uint32_t max_per_partition = 0;
		bool built = false; // The structure holds a build to start from.
		uint32_t builds = 0;
		uint64_t relocation_serial = 0;
		uint64_t rebuilt_cursor = 0; // Of RenderingDevice::ptlas_rebuilt.
		uint32_t key_count = 0; // Instances of the last build: keys past it are dead.
		// Records the GPU wrote (TLASBuild::appended_records) in the last build: keys [gpu_first, gpu_first + gpu_count).
		// The CPU never links them; a later build disables the ones it doesn't write again.
		uint32_t gpu_first = 0;
		uint32_t gpu_count = 0;

		// By instance index.
		LocalVector<uint8_t> records; // Last write record (a disabled one when dead).
		LocalVector<RID> blases; // Invalid when dead.
		LocalVector<uint32_t> partition; // GLOBAL when dead.
		LocalVector<uint32_t> position; // In its partition's key list (or `global`), NONE when in none.
		LocalVector<uint64_t> leaf; // Zone leaf it is counted in (PTLASZones), NO_NODE when not counted.
		LocalVector<uint32_t> last_op; // Build of the last record sent.
		LocalVector<uint8_t> streak; // Consecutive builds with a record sent.
		LocalVector<uint32_t> stamp; // Build that queued it.
		LocalVector<uint8_t> forced; // Its BLAS changed in place: write even when the record is the same.
		LocalVector<uint8_t> action; // This build's decision (rendering_device_ptlas.cpp, PTLASAction).
		LocalVector<uint32_t> user_next; // Instances sharing its BLAS.
		LocalVector<uint32_t> user_prev;

		HashMap<RID, uint32_t> users; // First instance using each BLAS.
		// Zones of the CPU's instances: owners hold partitions. Instances that move every build and the ones a full
		// partition can't take stay in the global partition, uncounted or counted.
		PTLASZones zones;
		// By partition.
		LocalVector<LocalVector<uint32_t>> partition_keys; // The CPU's live instances in it.
		LocalVector<uint64_t> partition_owner; // Its zone, NO_NODE when free.
		LocalVector<uint8_t> partition_gpu; // Holds records the GPU writes (acceleration_structure_tlas_place_gpu_records()).
		LocalVector<uint32_t> free_partitions;
		// GPU-written records' partitions: their zone -> partition, from the last placement. Placed again before every
		// build that has such records; a build without a placement lets them go.
		HashMap<uint64_t, uint32_t> gpu_zones;
		bool gpu_placed = false;
		// Partition translation (PartitionedTLASCapabilities::translation_record_size): records hold transforms
		// relative to their partition's origin (its zone's corner; the build origin for the GPU's partitions; the global
		// partition's last re-base), and each partition is placed by origin - the build's origin. A new build origin
		// rewrites translations only.
		LocalVector<Vector3> partition_origins;
		LocalVector<Vector3> partition_translations; // Last sent.
		LocalVector<uint8_t> partition_translation_sent;
		Vector3 global_origin;
		Vector3 global_translation;
		bool global_translation_sent = false;
		LocalVector<uint32_t> global; // Live instances in the global partition.

		LocalVector<uint32_t> queue; // This build's candidates.

		// Last build, for reports.
		uint32_t last_writes = 0;
		uint32_t last_updates = 0;
		uint32_t last_moved = 0; // Of the writes, the ones a zone split or merge moved.

		// A free partition for p_owner (a zone), GLOBAL when none is left; its records are relative to p_origin. A
		// partition given back this build may still hold instances: they are all queued, and go again.
		uint32_t take_partition(uint64_t p_owner, bool p_gpu, const Vector3 &p_origin);
		void give_back_partition(uint32_t p_partition);
		void give_back_gpu_partitions();
	};

	struct AccelerationStructure {
		// --- Shared ---
		RDD::AccelerationStructureID driver_id;
		RDD::AccelerationStructureType type = {};
		RDG::ResourceTracker *draw_tracker = nullptr;

		// BLAS/TLAS are weakly linked, as opposed to RD dependencies. Builds of acceleration_structure_build_batch() add no links.
		HashSet<RID> acceleration_structure_dependencies;
		bool invalidated = true;
		uint64_t build_serial = 0; // The acceleration_structure_build_serial of the last build or refit.
		// The build_serial of the last full build: refits keep the tree's shape, so a compacted size asked after the
		// build still holds after them (a refit of a compacted structure needs no more than its compacted size).
		uint64_t topology_serial = 0;
		uint64_t compacted_frame = UINT64_MAX; // frames_drawn when it moved into compacted storage.

		// Scratch buffer used by tracked builds, owned by the AS. Batched builds use acceleration_structure_scratch.
		RDD::BufferID scratch_buffer;

		// BLAS: built with ALLOW_COMPACTION, so it moves into compacted storage after its builds.
		bool compactable = false;
		// BLAS: lives in compacted storage now.
		bool compacted = false;
		// TLAS: acceleration_structure_compaction.relocation_serial when its instances last all pointed at current
		// BLAS storage. Old storage stays alive until every TLAS has caught up with it.
		uint64_t relocation_serial = 0;

		String debug_name; // Set by set_resource_name; read by the RD_MEMORY_REPORT log.

#ifdef DEV_ENABLED
		// TLAS last built by acceleration_structure_build_batch(): the BLASes its instances reference.
		LocalVector<RID> batch_blases;
#endif

		// --- Bottom Level ---
		Vector<RDG::ResourceTracker *> draw_trackers;
		HashSet<RID> untracked_buffers;

		// BLAS: a view of a cluster BLAS (blas_create_from_cluster()), rebuilt in place every frame.
		bool cluster_view = false;

		// --- Top Level ---
		uint32_t max_instance_count = 0;
		PTLASState *ptlas = nullptr; // Partitioned mode only.

		struct InstanceBuffer {
			RDD::BufferID driver_id;
			uint64_t frame_used = 0;
			uint32_t used_size = 0;
			uint8_t *data_ptr = nullptr;
		};

		LocalVector<InstanceBuffer> instance_buffers;

		// Keyed builds (TLASBuild::keyed): the instances live in a GPU buffer, densely packed, with a CPU copy of
		// their driver records so that one can move into another's place when it's removed.
		struct Keyed {
			RDD::BufferID buffer; // max_instance_count records.
			LocalVector<uint32_t> positions; // By key: where its record is, UINT32_MAX when it has none.
			LocalVector<uint32_t> keys; // By position.
			LocalVector<uint8_t> records; // By position.
			LocalVector<uint32_t> touched; // Positions written by the build.
			bool valid = false; // The buffer holds the records; false until the first keyed build.
			uint64_t relocation_serial = 0; // Records written before a BLAS moved point at its old storage.
		} keyed;
	};

	struct AccelerationStructureScratch {
		RDD::BufferID buffer;
		uint64_t size = 0;
		uint64_t max_size = 0;
		uint64_t used = 0;
		uint64_t batch_peak = 0;
		uint32_t batch_rollovers = 0;
		RenderingDeviceRTScratchSizer sizer; // Shrinks the buffer back after build spikes.
	};

	struct AccelerationStructureBatch {
		LocalVector<RDG::RecordedAccelerationStructureBuild> builds;
		LocalVector<uint32_t> piece_starts; // Builds that begin a queue submission of their own, after the first.
		bool barrier_pending = false;
		bool copies_recorded = false; // Keyed TLAS records were copied (behind a barrier) for this batch.
	};

	static constexpr uint32_t ACCELERATION_STRUCTURE_BATCH_PIECES_MAX = 8;
	void _acceleration_structure_batch_divide();

	AccelerationStructureScratch acceleration_structure_scratch;
	AccelerationStructureBatch acceleration_structure_batch;
	uint64_t acceleration_structure_build_serial = 0;

public:
	struct AccelerationStructureCompactionStats {
		uint32_t compacted = 0; // BLASes moved into compacted storage, ever.
		uint64_t bytes_before = 0; // Their storage before and after.
		uint64_t bytes_after = 0;
		uint32_t pending = 0; // Waiting for their size or their copy.
		uint32_t retired = 0; // Old storage not freed yet.
	};
	AccelerationStructureCompactionStats acceleration_structure_get_compaction_stats() const;
	// True when BLASes built with ALLOW_UPDATE are compacted too. Their periodic rebuilds would undo it each time, so
	// the path tracer refits them instead until their bounds grow (see RTSchedulerBudgets::refit_area_ratio).
	bool acceleration_structure_is_dynamic_compaction_enabled() const { return acceleration_structure_compaction.enabled && acceleration_structure_compaction.dynamic_enabled; }

	// Async scopes: the sky's passes (async-sky.md), the froxel fog update and the screen-space effects (async-lighting.md).
	// Each scope forms its own async group, with its own fork and join; the fog and screen-space scopes run on async
	// queues of their own, so they never wait behind the sky's long march.
	enum AsyncComputeScope {
		ASYNC_COMPUTE_SCOPE_SKY,
		ASYNC_COMPUTE_SCOPE_FOG,
		ASYNC_COMPUTE_SCOPE_SCREEN,
		// The sky's half and quarter resolution passes when the path tracer draws the screen sky after its trace
		// (pt-sky-after-trace.md): a group and a queue of their own, so the octmap passes the trace reads don't
		// queue behind them.
		ASYNC_COMPUTE_SCOPE_SKY_SCREEN,
		ASYNC_COMPUTE_SCOPE_MAX,
	};
	// Async compute for passes that use images: there is an async queue for the scope and images may be used on it.
	// The fog and screen-space scopes need a second hardware queue in the compute family (or RD_ASYNC_COMPUTE=force).
	bool has_async_compute_for_images(AsyncComputeScope p_scope = ASYNC_COMPUTE_SCOPE_SKY) const { return async_compute_queue && async_compute_images_shared && (p_scope == ASYNC_COMPUTE_SCOPE_SKY || (p_scope == ASYNC_COMPUTE_SCOPE_SKY_SCREEN ? async_compute_sky_screen_lane : async_compute_lighting_lanes)); }
	// Compute lists, copies, buffer updates and clears recorded while the scope is on may run on an async compute queue
	// (RenderingDeviceGraph: they form one async group with its own fork and join, or stay on the main queue when the
	// frame's graph does not allow it). Not nested.
	void set_async_compute_scope(bool p_enable, AsyncComputeScope p_scope = ASYNC_COMPUTE_SCOPE_SKY);
	// From now until the frame ends (or it is turned off), timestamps and untracked barriers recorded outside any scope
	// don't wait for the sky scope's commands, so work between them (the path tracer's trace) can run beside the sky's
	// passes; readers of the sky's textures still wait for them (pt-sky-after-trace.md). Per-pass profiling leaves it
	// off, so each sky pass keeps its own interval, unless the profile is async-aware.
	// p_band: the same for the sky group (ASYNC_GROUP_SCOPE), where the radiance map's time-sliced band runs; only the
	// map's composition, on the cycle's last frame, reads what it draws (async-sky.md).
	void set_async_sky_detached(bool p_detached, bool p_band = false);
	// RD_PROFILE_ASYNC=1: timestamps in an async scope run on its queue, named "[lane] pass"; main queue timestamps
	// don't wait for scope commands, so profiles keep the async overlap (frame-graph.md).
	bool is_profiling_async() const { return draw_graph.is_profile_async(); }

private:
	// BLAS compaction (NVIDIA's recipe): a static BLAS is built with ALLOW_COMPACTION, its compacted size is queried
	// after the build, read back once that frame is done, and a later batch copies it into storage of that size. The
	// copy is the same tree, so traces are unchanged. The RID stays; the storage address changes, so TLASes rewrite
	// their records and the old storage is freed once every TLAS has been rebuilt past it.
	struct AccelerationStructureCompaction {
		struct Query {
			RID blas;
			uint64_t build_serial = 0;
		};
		struct Pending {
			RID blas;
			uint64_t build_serial = 0;
			uint64_t size = 0;
		};
		struct Retired {
			RDD::AccelerationStructureID storage;
			uint64_t relocation_serial = 0;
		};
		static constexpr uint32_t QUERIES_PER_FRAME = 8192;
		static constexpr uint32_t COPIES_PER_BATCH = 1024;

		bool enabled = false;
		// rendering/rendering_device/acceleration_structure/dynamic_compaction: BLASes built with ALLOW_UPDATE
		// (deformed meshes, vegetation in wind) are compacted too, and their refits run in the compacted storage
		// (NVIDIA, Indiana Jones and the Great Circle, 2025). RD_BLAS_DYNAMIC_COMPACTION=0/1 overrides it.
		bool dynamic_enabled = false;
		// RD_BLAS_COMPACTION_MOVE_ALL=1: also move BLASes whose compacted size is no smaller, so the copies run on
		// drivers that don't compact (lavapipe) and tests can check the frames stay the same.
		bool move_all = false;
		LocalVector<Query> backlog; // Built, size not asked yet.
		LocalVector<Pending> pending; // Size known, copy not recorded yet.
		LocalVector<Retired> retired; // Old storage some TLAS may still point at.
		HashSet<RID> tlases;
		uint64_t relocation_serial = 0;
		AccelerationStructureCompactionStats stats;
	} acceleration_structure_compaction;

	void _acceleration_structure_compaction_begin_frame();
	void _acceleration_structure_compaction_record_copies(Span<RID> p_blas_builds);
	void _acceleration_structure_compaction_record_queries();
	void _blas_restore_full_storage(AccelerationStructure *p_blas);

	bool _any_list_active() const;
	Error _acceleration_structure_scratch_buffer_create(AccelerationStructure *p_acceleration_structure);
	Error _acceleration_structure_scratch_grow(uint64_t p_size);
	Error _acceleration_structure_scratch_reallocate(uint64_t p_size);
	void _acceleration_structure_scratch_trim();
	Error _acceleration_structure_batch_push(RDG::RecordedAccelerationStructureBuild &r_build);
	Error _blas_batch_add(RID p_blas, bool p_refit);
	void _blas_remove_tlas_dependencies(AccelerationStructure *p_blas, RID p_blas_id);
	void _tlas_remove_blas_dependencies(AccelerationStructure *p_tlas, RID p_tlas_id);

	RID_Owner<AccelerationStructure, true> acceleration_structure_owner;

	// An opacity micromap and the storage it lives in, which a BLAS build reads.
	struct Micromap {
		RDD::MicromapID driver_id;
		Buffer storage;
		uint64_t size = 0;
		uint64_t scratch_size = 0;
	};

	RID_Owner<Micromap, true> micromap_owner;

public:
	// RD-layer BLAS geometry entry. Mirrors RDD::AccelerationStructureGeometry
	// but uses RIDs instead of BufferIDs, and tracks dependencies on those
	// resources so the BLAS is invalidated / recreated appropriately.
	struct AccelerationStructureGeometry {
		enum Type {
			TYPE_TRIANGLES,
			TYPE_AABBS,
			TYPE_LINEAR_SWEPT_SPHERES,
		};

		struct Triangles {
			RID vertex_buffer;
			uint32_t vertex_offset = 0;
			uint32_t vertex_stride = 0;
			uint32_t vertex_count = 0;
			DataFormat vertex_format = DATA_FORMAT_MAX;
			RID index_buffer;
			uint32_t index_offset = 0;
			uint32_t index_count = 0;
			RID transform_buffer;
			uint32_t transform_offset = 0;
			// An opacity micromap of micromap_create(), read through one int32 per primitive (an entry of the
			// micromap or a MicromapSpecialIndex) from a storage buffer created with
			// BUFFER_CREATION_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT and BUFFER_CREATION_DEVICE_ADDRESS_BIT,
			// and the references the geometry makes per level and format.
			RID micromap;
			RID micromap_index_buffer;
			uint64_t micromap_index_offset = 0;
			Vector<MicromapUsage> micromap_usages;
		};

		// Procedural geometry: buffer of float3 (min, max) AABB pairs.
		struct Aabbs {
			RID buffer;
			uint32_t offset = 0;
			uint32_t stride = 24;
			uint32_t count = 0;
		};

		// RIDs have a non-trivial destructor, so the variants live in parallel
		// fields (not a C-style union). Only the fields matching `type` are
		// read by `blas_create()`. Kept inside a `Geometry` sub-struct so the
		// access syntax (`g.geometry.triangles.*`) matches the driver-layer
		// AccelerationStructureGeometry::geometry union.
		// Linear swept spheres (SUPPORTS_RAYTRACING_LINEAR_SWEPT_SPHERES): storage buffers with
		// BUFFER_CREATION_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT and BUFFER_CREATION_DEVICE_ADDRESS_BIT;
		// points of `stride` bytes (a float3 centre, then a float radius) and one uint32 per segment, the index of
		// its first point (the segment runs to the next point).
		struct LinearSweptSpheres {
			RID buffer;
			uint32_t offset = 0;
			uint32_t stride = 16;
			uint32_t point_count = 0;
			RID index_buffer;
			uint32_t index_offset = 0;
			uint32_t segment_count = 0;
		};

		struct Geometry {
			Triangles triangles;
			Aabbs aabbs;
			LinearSweptSpheres swept_spheres;
		};

		Type type = TYPE_TRIANGLES;
		BitField<AccelerationStructureGeometryFlagBits> flags = {};
		Geometry geometry;
	};

	// p_compact: false for a structure replaced soon, which compacting (acceleration_structure_get_relocation_serial())
	// would only cost.
	RID blas_create(Span<AccelerationStructureGeometry> p_geometries, BitField<AccelerationStructureFlagBits> p_flags, bool p_compact = true);
	RID tlas_create(uint32_t p_max_instance_count, BitField<AccelerationStructureFlagBits> p_flags);
	bool acceleration_structure_is_valid(RID p_acceleration_structure);

	// ----- OPACITY MICROMAPS -----
	//
	// Available when get_opacity_micromap_capabilities().supported, which rendering/pathtracing/opacity_micromaps
	// (restart) asks for. A micromap is sized for its entries' levels and formats at creation and built once from
	// two buffers created with BUFFER_CREATION_MICROMAP_BUILD_INPUT_READ_ONLY_BIT and BUFFER_CREATION_DEVICE_ADDRESS_BIT:
	// the packed states and one triangle_entry_size entry per micromap triangle, each read from an offset that is a
	// multiple of 256. A BLAS reads it through its triangles' micromap fields. Freeing a micromap frees the BLASes
	// that carry it. Not bound to scripts.
	const RDD::OpacityMicromapCapabilities &get_opacity_micromap_capabilities() const;
	RID micromap_create(Span<MicromapUsage> p_usages);
	Error micromap_build(RID p_micromap, RID p_data_buffer, uint64_t p_data_offset, RID p_triangle_buffer, uint64_t p_triangle_offset);
	uint64_t micromap_get_size(RID p_micromap);
	// The micromap's device address, for cluster templates (0 without cluster acceleration structures). Reads through
	// it are not tracked: use a micromap built in an earlier frame.
	uint64_t micromap_get_device_address(RID p_micromap);

	// ----- CLUSTER ACCELERATION STRUCTURES -----
	//
	// RTX Mega Geometry's clusters (RDD::ClusterAccelerationStructureCapabilities), available when
	// get_cluster_acceleration_structure_capabilities().supported (the driver enables the extension wherever the
	// device has it). One cluster_build() runs one operation over `count` records (cluster_encode_*(), the
	// capabilities' record size apart) and writes each structure at the address the matching uint64 of
	// `dst_addresses` holds, in storage created with BUFFER_CREATION_CLUSTER_STORAGE_BIT. Records and addresses are
	// read from buffers created with BUFFER_CREATION_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT and
	// BUFFER_CREATION_DEVICE_ADDRESS_BIT, and
	// every address a record holds must come from such buffers too (or cluster storage). Those buffers must be
	// filled with buffer_update() or by GPU commands, not by data given at creation: the build tracks none of them, it
	// waits for every command recorded before it and every later command waits for it. Not bound to scripts.
	struct ClusterBuildInfo {
		ClusterOperationLimits limits; // As given to cluster_get_build_sizes() for the scratch.
		uint32_t count = 0;
		RID records;
		uint64_t records_offset = 0;
		RID dst_addresses;
		uint64_t dst_addresses_offset = 0;
		RID scratch; // A storage buffer of at least the scratch size, with BUFFER_CREATION_DEVICE_ADDRESS_BIT.
		// limits.implicit_destinations: cluster storage of at least the size query's size plus the capabilities'
		// cluster_alignment past implicit_offset; the build aligns the block up and writes each structure's address
		// to dst_addresses (which then needs only BUFFER_CREATION_DEVICE_ADDRESS_BIT).
		RID implicit_storage;
		uint64_t implicit_offset = 0;
		// Optional: a uint32 at count_offset in this buffer (BUFFER_CREATION_DEVICE_ADDRESS_BIT, filled by GPU
		// commands or buffer_update()) is the number of records to build, at most `count` (which then is the limit the
		// buffers are sized for). Lets compute passes decide the work without a readback.
		RID count_buffer;
		uint64_t count_offset = 0;
		// Optional: the build writes each structure's size in bytes (a uint32 each, `count` of them) at
		// dst_sizes_offset in this buffer (BUFFER_CREATION_DEVICE_ADDRESS_BIT). With implicit destinations that is
		// the real size of each CLAS, which a persistent pool allocates by.
		RID dst_sizes;
		uint64_t dst_sizes_offset = 0;
	};

	const RDD::ClusterAccelerationStructureCapabilities &get_cluster_acceleration_structure_capabilities() const;
	const RDD::MeshShaderCapabilities &get_mesh_shader_capabilities() const;
	bool is_mesh_shading_supported() const { return get_mesh_shader_capabilities().supported; }
	// Explicit destinations: r_size is the worst case of one structure, r_scratch_size for the whole operation.
	void cluster_get_build_sizes(const ClusterOperationLimits &p_limits, uint64_t &r_size, uint64_t &r_scratch_size);
	void cluster_encode_template(const ClusterTemplateRecord &p_record, uint8_t *r_dst);
	void cluster_encode_triangles(const ClusterTriangleRecord &p_record, uint8_t *r_dst);
	ClusterTriangleRecordLayout cluster_get_triangle_record_layout();
	void cluster_encode_instantiate(const ClusterInstantiateRecord &p_record, uint8_t *r_dst);
	void cluster_encode_bottom_level(const ClusterBottomLevelRecord &p_record, uint8_t *r_dst);
	// A move record: the CLAS at p_src_address moves to the build's destination address of the same index.
	void cluster_encode_move(uint64_t p_src_address, uint8_t *r_dst);
	Error cluster_build(const ClusterBuildInfo &p_build);
	// A BLAS for TLAS instances that is the cluster BLAS at p_offset in p_storage. It is never built; it is valid
	// as long as the caller keeps that cluster BLAS built (cluster_build() before each TLAS build that changes
	// it), and must be freed before p_storage.
	RID blas_create_from_cluster(RID p_storage, uint64_t p_offset);

	typedef int64_t HitShaderBindingTableRange;

	struct AccelerationStructureInstance {
		Transform3D transform;
		uint32_t id = 0;
		uint8_t mask = 0xFF;
		HitShaderBindingTableRange hit_sbt_range = 0;
		BitField<AccelerationStructureInstanceFlagBits> flags = {};
		RID blas;
	};

	Error blas_build(RID p_blas);
	Error blas_update(RID p_blas);
	Error tlas_build(RID p_tlas, Span<AccelerationStructureInstance> p_instances);

	struct TLASBuild {
		RID tlas;
		Span<AccelerationStructureInstance> instances;
		// Keyed build: the TLAS keeps its instances in a GPU buffer between builds, keyed by their index in
		// `instances`, and writes only the ones at `changed` (every one on its first keyed build, after a build that
		// wasn't keyed and after a failed one). Keys past the end of `instances` are removed, as are instances with
		// mask 0 or no BLAS. The order of the instances on the GPU doesn't follow the keys, so shaders mustn't read
		// the instance index. The caller must list an instance as changed when its BLAS is freed or rebuilt into a
		// new structure.
		bool keyed = false;
		Span<uint32_t> changed;
		// The world position the instance transforms are relative to (the caller's floating origin). Partitioned
		// TLASes keep their records relative to each partition and move only the partitions when it changes.
		Vector3 origin;
		// Records written on the GPU: the first appended_count records of appended_records, a storage buffer, in the
		// driver's own layout (acceleration_structure_instance_encode()), follow the records of `instances`. They start
		// at record appended_first, which must be the number of `instances` that get a record (a BLAS and a mask other
		// than 0), so shaders can tell them by their instance index; the build fails otherwise. Copied behind a full
		// barrier once the other records are written, so any command recorded before the batch may write them. The
		// TLAS's max instance count must hold both. Their BLASes aren't tracked: the caller keeps them alive and built,
		// and writes their addresses again when acceleration_structure_get_relocation_serial() changes (the records of
		// the build where it changed still point at the old storage, which lives until that frame is done).
		// Partitioned TLASes take write records (acceleration_structure_instance_encode() writes one): appended_first is
		// then instances.size(), record i has instance index appended_first + i, sits in the partition that
		// acceleration_structure_tlas_place_gpu_records() gave its group (or the global partition), and its transform is
		// relative to `origin` (those partitions, and the global partition while a build has such records, follow it).
		RID appended_records;
		uint32_t appended_count = 0;
		uint32_t appended_first = 0;
	};

	// The size of one instance record in the driver's layout, and p_instance written in it (for records written on
	// the GPU, TLASBuild::appended_records). Vulkan and D3D12 only.
	uint32_t acceleration_structure_get_instance_size() const;
	// Bytes the structure's memory takes (its compacted size once compacted); 0 for an unknown RID.
	uint64_t acceleration_structure_get_memory_size(RID p_acceleration_structure);
	// Every TLAS is partitioned (rendering/pathtracing/partitioned_tlas on a device that has the extension): records
	// written on the GPU are then partitioned write records.
	bool acceleration_structure_is_partitioned() const { return _ptlas_enabled(); }
	// Partitioned TLASes: the partitions of the records the GPU writes in p_tlas's next build (TLASBuild::appended_records),
	// so they don't all go to the global partition. They come in groups (a MultiMesh's copies, a cage's tets), each with
	// its center (relative to the build's origin, as their transforms are) and record count; r_partitions[i] gets
	// group i's partition, to write into its records. Groups share partitions by NVIDIA's zone rule (as many records
	// as a partition should hold: rendering_device_ptlas_zones.h); a group the partitions can't take gets the global
	// partition. Call before every build with such records; their transforms stay relative to the build's origin.
	void acceleration_structure_tlas_place_gpu_records(RID p_tlas, const Vector3 &p_origin, Span<Vector3> p_centers, Span<uint32_t> p_counts, uint32_t *r_partitions);
	Error acceleration_structure_instance_encode(const AccelerationStructureInstance &p_instance, uint8_t *r_record);
	// Bumped whenever a BLAS's storage moves (compaction), which changes the address its records hold.
	uint64_t acceleration_structure_get_relocation_serial() const;

	// With p_async_compute, the batch may run on the async compute queue (where there is one, and only the frame's first
	// such batch), overlapping the main queue's work recorded between the full barriers around it.
	Error acceleration_structure_build_batch(Span<RID> p_blas_builds, Span<RID> p_blas_refits, Span<TLASBuild> p_tlas_builds, bool p_async_compute = false);

	struct AccelerationStructureScratchUsage {
		uint64_t used = 0;
		uint64_t size = 0;
		uint32_t rollovers = 0;
	};
	AccelerationStructureScratchUsage acceleration_structure_get_scratch_usage() const;
	void untracked_barrier();
#ifdef DEV_ENABLED
	void tlas_get_stale_blases(RID p_tlas, LocalVector<RID> &r_stale);
#endif

private:
	Error _tlas_validate_instances(const AccelerationStructure *p_tlas, Span<AccelerationStructureInstance> p_instances);
	Error _tlas_batch_add(const TLASBuild &p_build);
	Error _tlas_record_appended(const TLASBuild &p_build, RDG::RecordedAccelerationStructureBuild &r_build);
	Error _tlas_instance_staging(AccelerationStructure *p_tlas, uint32_t p_size, uint32_t &r_buffer_index, uint32_t &r_offset);
	Error _tlas_write_keyed(AccelerationStructure *p_tlas, Span<AccelerationStructureInstance> p_instances, Span<uint32_t> p_changed, RDG::RecordedAccelerationStructureBuild &r_build, uint32_t p_extra = 0);
	Error _tlas_write_instances(AccelerationStructure *p_tlas, RID p_tlas_id, Span<AccelerationStructureInstance> p_instances, LocalVector<RDG::ResourceTracker *> *r_blas_trackers, RDG::RecordedAccelerationStructureBuild &r_build, uint32_t p_extra = 0);

	// Partitioned mode (RDD::PartitionedTLASCapabilities::enabled), rendering_device_ptlas.cpp.
	LocalVector<RID> ptlas_rebuilt; // BLASes built or refit in place, for the TLASes that reference them.
	uint64_t ptlas_rebuilt_base = 0; // Position of ptlas_rebuilt[0] in the whole log.
	HashSet<RID> ptlas_cluster_views;
	bool _ptlas_enabled() const;
	void _ptlas_note_rebuilt(RID p_blas);
	void _ptlas_state_create(AccelerationStructure *p_tlas);
	void _ptlas_free(AccelerationStructure *p_acceleration_structure, RID p_id);
	// Sends p_tlas the records of p_instances that changed since its last build (every key when p_all) and fills r_build;
	// r_skip when nothing changed, so there is nothing to build.
	Error _ptlas_write(AccelerationStructure *p_tlas, RID p_tlas_id, Span<AccelerationStructureInstance> p_instances, Span<uint32_t> p_changed, bool p_all, const Vector3 &p_origin, LocalVector<RDG::ResourceTracker *> *r_blas_trackers, RDG::RecordedAccelerationStructureBuild &r_build, bool &r_skip, RID p_gpu_records = RID(), uint32_t p_gpu_count = 0);

	/**********************************/
	/**** HIT SHADER BINDING TABLE ****/
	/**********************************/

	struct HitShaderBindingTable : Buffer {
		RID raytracing_pipeline_id;
		RDD::RaytracingPipelineID raytracing_pipeline;
		uint32_t index_offset = 0;
		uint32_t raytracing_pipeline_hit_group_count = 0;

		Vector<uint32_t> hit_group_indices;
		uint32_t used_hit_group_count = 0;

		// The callable records, one per hit record (RD::HitGroup::callable_shader); only when the pipeline has
		// callables.
		Vector<uint32_t> hit_group_callable_groups;
		Buffer callable_buffer;

		uint32_t first_dirty_index = UINT32_MAX;
		uint32_t last_dirty_index = 0;

		typedef RBMap<uint32_t, RBSet<uint32_t>> FreeList;
		typedef RBMap<uint32_t, uint32_t> ReverseFreeList;

		FreeList free_list;
		ReverseFreeList reverse_free_list;
	};

	RID_Owner<HitShaderBindingTable, true> hit_sbt_owner;

	RDD::BufferID _hit_sbt_buffer_create(uint32_t p_buffer_size);
	Error _hit_sbt_buffer_update(HitShaderBindingTable *p_hit_sbt, RID p_hit_sbt_id, RDD::ShaderBindingTable &r_sbt, RDD::ShaderBindingTable &r_callable_sbt);
	void _hit_sbt_add_dirty_range(HitShaderBindingTable *p_hit_sbt, uint32_t p_offset, uint32_t p_count);

public:
	RID hit_sbt_create(RID p_raytracing_pipeline, uint32_t p_initial_hit_group_capacity);
	Error hit_sbt_set_pipeline(RID p_hit_sbt, RID p_raytracing_pipeline);

	HitShaderBindingTableRange hit_sbt_range_alloc(RID p_hit_sbt, uint32_t p_hit_group_count);
	Error hit_sbt_range_free(RID p_hit_sbt, HitShaderBindingTableRange p_range);
	Error hit_sbt_range_update(RID p_hit_sbt, HitShaderBindingTableRange p_range, uint32_t p_hit_group_offset, Span<uint32_t> p_hit_group_indices);

	/*************************/
	/**** DRAW LISTS (II) ****/
	/*************************/

private:
	// Draw list contains both the command buffer
	// used for drawing as well as a LOT of
	// information used for validation. This
	// validation is cheap so most of it can
	// also run in release builds.

	struct DrawList {
		Rect2i viewport;
		bool active = false;

		struct SetState {
			uint32_t pipeline_expected_format = 0;
			uint32_t uniform_set_format = 0;
			RDD::UniformSetID uniform_set_driver_id;
			RID uniform_set;
			bool bound = false;
			uint64_t pre_raster_bindings = 0; // What the pipeline's vertex work reads of it,
			uint64_t pre_raster_tracked = 0; // and what the draw graph knows of since it was bound.
		};

		struct State {
			SetState sets[MAX_UNIFORM_SETS];
			uint32_t set_count = 0;
			RID pipeline;
			RID pipeline_shader;
			RDD::ShaderID pipeline_shader_driver_id;
			uint32_t pipeline_shader_layout_hash = 0;
			uint32_t pipeline_push_constant_size = 0;
			RID vertex_array;
			RID index_array;
			uint32_t draw_count = 0;
		} state;

#ifdef DEBUG_ENABLED
		struct Validation {
			// Actual render pass values.
			uint32_t dynamic_state = 0;
			VertexFormatID vertex_format = INVALID_ID;
			uint32_t vertex_array_size = 0;
			uint32_t vertex_max_instances_allowed = 0xFFFFFFFF;
			bool index_buffer_uses_restart_indices = false;
			uint32_t index_array_count = 0;
			uint32_t index_array_max_index = 0;
			Vector<uint32_t> set_formats;
			Vector<bool> set_bound;
			Vector<RID> set_rids;
			// Last pipeline set values.
			bool pipeline_active = false;
			uint32_t pipeline_dynamic_state = 0;
			VertexFormatID pipeline_vertex_format = INVALID_ID;
			bool pipeline_mesh_shading = false; // Drawn by draw_list_draw_mesh_tasks*() only.
			RID pipeline_shader;
			bool pipeline_uses_restart_indices = false;
			uint32_t pipeline_primitive_divisor = 0;
			uint32_t pipeline_primitive_minimum = 0;
			uint32_t pipeline_push_constant_size = 0;
			bool pipeline_push_constant_supplied = false;
		} validation;
#else
		struct Validation {
			uint32_t vertex_array_size = 0;
			uint32_t index_array_count = 0;
		} validation;
#endif
	};

	DrawList draw_list;
	uint32_t draw_list_subpass_count = 0;
#ifdef DEBUG_ENABLED
	FramebufferFormatID draw_list_framebuffer_format = INVALID_ID;
#endif
	uint32_t draw_list_current_subpass = 0;

	LocalVector<RID> draw_list_bound_textures;

	void _draw_list_start(const Rect2i &p_viewport);
	void _draw_list_end(Rect2i *r_last_viewport = nullptr);
	bool _draw_list_prepare_mesh_tasks();
	void _draw_list_track_uniform_set(uint32_t p_index, const UniformSet *p_uniform_set);

public:
	enum DrawFlags {
		DRAW_DEFAULT_ALL = 0,
		DRAW_CLEAR_COLOR_0 = (1 << 0),
		DRAW_CLEAR_COLOR_1 = (1 << 1),
		DRAW_CLEAR_COLOR_2 = (1 << 2),
		DRAW_CLEAR_COLOR_3 = (1 << 3),
		DRAW_CLEAR_COLOR_4 = (1 << 4),
		DRAW_CLEAR_COLOR_5 = (1 << 5),
		DRAW_CLEAR_COLOR_6 = (1 << 6),
		DRAW_CLEAR_COLOR_7 = (1 << 7),
		DRAW_CLEAR_COLOR_MASK = 0xFF,
		DRAW_CLEAR_COLOR_ALL = DRAW_CLEAR_COLOR_MASK,
		DRAW_IGNORE_COLOR_0 = (1 << 8),
		DRAW_IGNORE_COLOR_1 = (1 << 9),
		DRAW_IGNORE_COLOR_2 = (1 << 10),
		DRAW_IGNORE_COLOR_3 = (1 << 11),
		DRAW_IGNORE_COLOR_4 = (1 << 12),
		DRAW_IGNORE_COLOR_5 = (1 << 13),
		DRAW_IGNORE_COLOR_6 = (1 << 14),
		DRAW_IGNORE_COLOR_7 = (1 << 15),
		DRAW_IGNORE_COLOR_MASK = 0xFF00,
		DRAW_IGNORE_COLOR_ALL = DRAW_IGNORE_COLOR_MASK,
		DRAW_CLEAR_DEPTH = (1 << 16),
		DRAW_IGNORE_DEPTH = (1 << 17),
		DRAW_CLEAR_STENCIL = (1 << 18),
		DRAW_IGNORE_STENCIL = (1 << 19),
		DRAW_CLEAR_ALL = DRAW_CLEAR_COLOR_ALL | DRAW_CLEAR_DEPTH | DRAW_CLEAR_STENCIL,
		DRAW_IGNORE_ALL = DRAW_IGNORE_COLOR_ALL | DRAW_IGNORE_DEPTH | DRAW_IGNORE_STENCIL
	};

	/**
	 * @param p_clear_color Must use linear encoding when HDR 2D is active.
	 */
	DrawListID draw_list_begin_for_screen(DisplayServerEnums::WindowID p_screen = 0, const Color &p_clear_color = Color());
	/**
	 * @param p_clear_color_values Color values must use linear encoding when HDR 2D is active.
	 */
	DrawListID draw_list_begin(RID p_framebuffer, BitField<DrawFlags> p_draw_flags = DRAW_DEFAULT_ALL, VectorView<Color> p_clear_color_values = VectorView<Color>(), float p_clear_depth_value = 1.0f, uint32_t p_clear_stencil_value = 0, const Rect2 &p_region = Rect2(), uint32_t p_breadcrumb = 0);
	DrawListID _draw_list_begin_bind(RID p_framebuffer, BitField<DrawFlags> p_draw_flags = DRAW_DEFAULT_ALL, const Vector<Color> &p_clear_color_values = Vector<Color>(), float p_clear_depth_value = 1.0f, uint32_t p_clear_stencil_value = 0, const Rect2 &p_region = Rect2(), uint32_t p_breadcrumb = 0);

	void draw_list_set_blend_constants(DrawListID p_list, const Color &p_color);
	void draw_list_bind_render_pipeline(DrawListID p_list, RID p_render_pipeline);
	void draw_list_bind_uniform_set(DrawListID p_list, RID p_uniform_set, uint32_t p_index);
	void draw_list_bind_vertex_array(DrawListID p_list, RID p_vertex_array);
	void draw_list_bind_vertex_buffers_format(DrawListID p_list, VertexFormatID p_vertex_format, uint32_t p_vertex_count, const Span<RID> &p_vertex_buffers, const Span<uint64_t> &p_offsets = Vector<uint64_t>());
	void draw_list_bind_index_array(DrawListID p_list, RID p_index_array);
	// A range of an index buffer without an index array made for it.
	void draw_list_bind_index_buffer(DrawListID p_list, RID p_index_buffer, uint32_t p_first_index, uint32_t p_index_count);
	void draw_list_set_line_width(DrawListID p_list, float p_width);
	void draw_list_set_push_constant(DrawListID p_list, const void *p_data, uint32_t p_data_size);

	// A storage buffer the draws reach by device address rather than through a uniform set: declared so the frame graph
	// orders them after its writes. Counts as a read in the vertex stage (before rasterization), not in the fragment stage alone.
	// p_stages: those that read it.
	void draw_list_add_buffer_read(DrawListID p_list, RID p_buffer, BitField<RDD::PipelineStageBits> p_stages);
	void draw_list_draw(DrawListID p_list, bool p_use_indices, uint32_t p_instances = 1, uint32_t p_procedural_vertices = 0);
	void draw_list_draw_indirect(DrawListID p_list, bool p_use_indices, RID p_buffer, uint32_t p_offset = 0, uint32_t p_draw_count = 1, uint32_t p_stride = 0);
	// Indexed indirect draws, as many as the uint32 at p_count_offset in the same buffer says (at most p_max_draw_count).
	// p_count_buffer: the buffer holding the count (null: p_buffer), so commands and counts can sit in separate buffers.
	void draw_list_draw_indexed_indirect_count(DrawListID p_list, RID p_buffer, uint32_t p_offset, uint32_t p_count_offset, uint32_t p_max_draw_count, uint32_t p_stride, RID p_count_buffer = RID());

private:
	void _draw_list_draw_indirect(DrawListID p_list, bool p_use_indices, RID p_buffer, uint32_t p_offset, uint32_t p_draw_count, uint32_t p_stride, int64_t p_count_offset, RID p_count_buffer = RID());

public:
	// Mesh shading pipelines (is_mesh_shading_supported()): p_x * p_y * p_z task workgroups, or mesh workgroups
	// without a task stage. Indirect records are three uint32 group counts, p_stride bytes apart (0: 12).
	void draw_list_draw_mesh_tasks(DrawListID p_list, uint32_t p_x, uint32_t p_y = 1, uint32_t p_z = 1);
	void draw_list_draw_mesh_tasks_indirect(DrawListID p_list, RID p_buffer, uint32_t p_offset = 0, uint32_t p_draw_count = 1, uint32_t p_stride = 0);

	void draw_list_set_viewport(DrawListID p_list, const Rect2 &p_rect);
	void draw_list_enable_scissor(DrawListID p_list, const Rect2 &p_rect);
	void draw_list_disable_scissor(DrawListID p_list);

	uint32_t draw_list_get_current_pass();
	DrawListID draw_list_switch_to_next_pass();

	void draw_list_end();

private:
	/**************************/
	/**** RAYTRACING LISTS ****/
	/**************************/

	struct RaytracingList {
		bool active = false;
		struct SetState {
			uint32_t pipeline_expected_format = 0;
			uint32_t uniform_set_format = 0;
			RDD::UniformSetID uniform_set_driver_id;
			RID uniform_set;
			bool bound = false;
		};

		struct State {
			SetState sets[MAX_UNIFORM_SETS];
			uint32_t set_count = 0;
			RID pipeline;
			RDD::RaytracingPipelineID pipeline_driver_id;
			RID layout_defining_shader;
			RDD::ShaderID layout_defining_shader_driver_id;
			uint32_t layout_defining_shader_layout_hash = 0;
			uint8_t push_constant_data[MAX_PUSH_CONSTANT_SIZE] = {};
			uint32_t push_constant_size = 0;
			RDD::BufferID sbt_buffer;
			uint32_t raygen_shader_count = 0;
			uint32_t miss_shader_count = 0;
			uint32_t trace_count = 0;
		} state;

#ifdef DEBUG_ENABLED
		struct Validation {
			bool active = true; // Means command buffer was not closed, so you can keep adding things.
			Vector<uint32_t> set_formats;
			Vector<bool> set_bound;
			Vector<RID> set_rids;
			// Last pipeline set values.
			bool pipeline_active = false;
			RID pipeline_shader;
			uint32_t invalid_set_from = 0;
			uint32_t pipeline_push_constant_size = 0;
			bool pipeline_push_constant_supplied = false;
		} validation;
#endif
	};

	RaytracingList raytracing_list;
	RaytracingList::State raytracing_list_barrier_state;

public:
	RaytracingListID raytracing_list_begin();
	void raytracing_list_bind_raytracing_pipeline(RaytracingListID p_list, RID p_raytracing_pipeline);
	void raytracing_list_bind_uniform_set(RaytracingListID p_list, RID p_uniform_set, uint32_t p_index);
	void raytracing_list_set_push_constant(RaytracingListID p_list, const void *p_data, uint32_t p_data_size);
	void raytracing_list_trace_rays(RaytracingListID p_list, uint32_t p_raygen_shader_index, RID p_hit_sbt, uint32_t p_width, uint32_t p_height, uint32_t p_depth);
	void raytracing_list_end();

private:
	/***********************/
	/**** COMPUTE LISTS ****/
	/***********************/

	struct ComputeList {
		bool active = false;
		struct SetState {
			uint32_t pipeline_expected_format = 0;
			uint32_t uniform_set_format = 0;
			RDD::UniformSetID uniform_set_driver_id;
			RID uniform_set;
			bool bound = false;
		};

		struct State {
			SetState sets[MAX_UNIFORM_SETS];
			uint32_t set_count = 0;
			RID pipeline;
			RID pipeline_shader;
			RDD::ShaderID pipeline_shader_driver_id;
			uint32_t pipeline_shader_layout_hash = 0;
			uint32_t local_group_size[3] = { 0, 0, 0 };
			uint8_t push_constant_data[MAX_PUSH_CONSTANT_SIZE] = {};
			uint32_t push_constant_size = 0;
			uint32_t dispatch_count = 0;
		} state;

#ifdef DEBUG_ENABLED
		struct Validation {
			Vector<uint32_t> set_formats;
			Vector<bool> set_bound;
			Vector<RID> set_rids;
			// Last pipeline set values.
			bool pipeline_active = false;
			RID pipeline_shader;
			uint32_t invalid_set_from = 0;
			uint32_t pipeline_push_constant_size = 0;
			bool pipeline_push_constant_supplied = false;
		} validation;
#endif
	};

	ComputeList compute_list;
	ComputeList::State compute_list_barrier_state;

public:
	ComputeListID compute_list_begin();
	// Names the list in GPU markers and the pass census when it is recorded outside any label (C++ only; the default
	// is its first shader's name). Free when neither markers nor the census are on.
	void compute_list_set_debug_name(ComputeListID p_list, const String &p_name);
	// The frame's tail begins here (upscaling, Ray Reconstruction, post): the next frame's async work that needs nothing
	// the tail uses may start beside it (rendering/rendering_device/async_compute_frame_overlap). C++ only.
	void mark_frame_tail();
	void compute_list_bind_compute_pipeline(ComputeListID p_list, RID p_compute_pipeline);
	void compute_list_bind_uniform_set(ComputeListID p_list, RID p_uniform_set, uint32_t p_index);
	void compute_list_set_push_constant(ComputeListID p_list, const void *p_data, uint32_t p_data_size);
	void compute_list_dispatch(ComputeListID p_list, uint32_t p_x_groups, uint32_t p_y_groups, uint32_t p_z_groups);
	void compute_list_dispatch_threads(ComputeListID p_list, uint32_t p_x_threads, uint32_t p_y_threads, uint32_t p_z_threads);
	void compute_list_dispatch_indirect(ComputeListID p_list, RID p_buffer, uint32_t p_offset);
	void compute_list_add_barrier(ComputeListID p_list);
	// A storage buffer the bound pipeline reaches by device address (GL_EXT_buffer_reference) rather than through a
	// uniform set: declared so the frame graph orders and synchronises it like a bound one.
	void compute_list_add_buffer_usage(ComputeListID p_list, RID p_buffer, bool p_write);

	void compute_list_end();

private:
	/*************************/
	/**** TRANSFER WORKER ****/
	/*************************/

	struct TransferWorker {
		uint32_t index = 0;
		RDD::BufferID staging_buffer;
		uint32_t max_transfer_size = 0;
		uint32_t staging_buffer_size_in_use = 0;
		uint32_t staging_buffer_size_allocated = 0;
		RDD::CommandBufferID command_buffer;
		RDD::CommandPoolID command_pool;
		RDD::FenceID command_fence;
		LocalVector<RDD::TextureBarrier> texture_barriers;
		bool recording = false;
		bool submitted = false;
		BinaryMutex thread_mutex;
		uint64_t operations_processed = 0;
		uint64_t operations_submitted = 0;
		uint64_t operations_counter = 0;
		BinaryMutex operations_mutex;
	};

	TightLocalVector<TransferWorker *> transfer_worker_pool;
	uint32_t transfer_worker_pool_size = 0;
	uint32_t transfer_worker_pool_max_size = 1;
	TightLocalVector<uint64_t> transfer_worker_operation_used_by_draw;
	LocalVector<uint32_t> transfer_worker_pool_available_list;
	LocalVector<RDD::TextureBarrier> transfer_worker_pool_texture_barriers;
	BinaryMutex transfer_worker_pool_mutex;
	BinaryMutex transfer_worker_pool_texture_barriers_mutex;
	// On a CPU device a ray tracing pipeline compiles alone: it is linked into one program of every hit group, whose
	// compile takes gigabytes of system memory for minutes, and raster and compute pipelines compiling on other
	// threads at the same time stack their own memory on top of it. Those take the read side, the ray tracing pipeline
	// the write side. GPU devices take neither.
	RWLock cpu_device_pipeline_compile_lock;
	bool _cpu_device_serializes_pipelines() const { return device.type == RenderingContextDriver::DEVICE_TYPE_CPU; }
	// On a phone one big pipeline compiles at a time. A compiler that unrolls a long shader keeps up to gigabytes in blocks of
	// a few kilobytes, and several at once end the app: by the memory, or before that by the 65,530 maps Linux gives a process
	// (Android's allocator maps such blocks one by one once their size class is full). Unreal's documentation counts up
	// to 2 GB for each thread that compiles and advises fewer threads ("PSO Precaching").
	static constexpr uint32_t BIG_SHADER_STAGE_SIZE = 96 * 1024;
	BinaryMutex big_pipeline_mutex;
	bool big_pipelines_one_at_a_time = false;
	class BigPipelineLock {
		BinaryMutex *mutex = nullptr;

	public:
		BigPipelineLock(RenderingDevice *p_device, const Shader *p_shader);
		~BigPipelineLock();
	};
	ConditionVariable transfer_worker_pool_condition;

	TransferWorker *_acquire_transfer_worker(uint32_t p_transfer_size, uint32_t p_required_align, uint32_t &r_staging_offset);
	void _release_transfer_worker(TransferWorker *p_transfer_worker);
	void _end_transfer_worker(TransferWorker *p_transfer_worker);
	void _submit_transfer_worker(TransferWorker *p_transfer_worker, VectorView<RDD::SemaphoreID> p_signal_semaphores = VectorView<RDD::SemaphoreID>());
	void _wait_for_transfer_worker(TransferWorker *p_transfer_worker, const char *p_reason = "transfer worker fence (resource upload)");
	void _flush_barriers_for_transfer_worker(TransferWorker *p_transfer_worker);
	void _check_transfer_worker_operation(uint32_t p_transfer_worker_index, uint64_t p_transfer_worker_operation);
	void _check_transfer_worker_buffer(Buffer *p_buffer);
	void _check_transfer_worker_texture(Texture *p_texture);
	void _check_transfer_worker_vertex_array(VertexArray *p_vertex_array);
	void _check_transfer_worker_index_array(IndexArray *p_index_array);
	void _submit_transfer_workers(RDD::CommandBufferID p_draw_command_buffer = RDD::CommandBufferID());
	void _submit_transfer_barriers(RDD::CommandBufferID p_draw_command_buffer);
	void _wait_for_transfer_workers();
	struct BufferRead {
		Buffer *buffer = nullptr;
		RDD::BufferCopyRegion region;
	};
	bool _read_buffers_aside(const LocalVector<BufferRead> &p_reads, RDD::BufferID p_dst);
	void _free_transfer_workers();

	/***********************/
	/**** COMMAND GRAPH ****/
	/***********************/

	bool _texture_make_mutable(Texture *p_texture, RID p_texture_id);
	bool _buffer_make_mutable(Buffer *p_buffer, RID p_buffer_id);
	bool _vertex_array_make_mutable(VertexArray *p_vertex_array, RID p_resource_id, RDG::ResourceTracker *p_resource_tracker);
	bool _index_array_make_mutable(IndexArray *p_index_array, RDG::ResourceTracker *p_resource_tracker);
	bool _uniform_set_make_mutable(UniformSet *p_uniform_set, RID p_resource_id, RDG::ResourceTracker *p_resource_tracker);
	bool _acceleration_structure_make_mutable(AccelerationStructure *p_acceleration_structure, RID p_resource_id, RDG::ResourceTracker *p_resource_tracker);
	bool _dependency_make_mutable(RID p_id, RID p_resource_id, RDG::ResourceTracker *p_resource_tracker);
	bool _dependencies_make_mutable_recursive(RID p_id, RDG::ResourceTracker *p_resource_tracker);
	bool _dependencies_make_mutable(RID p_id, RDG::ResourceTracker *p_resource_tracker);

	RenderingDeviceGraph draw_graph;
	String draw_command_label_prefix;

	/**************************/
	/**** QUEUE MANAGEMENT ****/
	/**************************/

	RDD::CommandQueueFamilyID main_queue_family;
	RDD::CommandQueueFamilyID transfer_queue_family;
	RDD::CommandQueueFamilyID present_queue_family;
	RDD::CommandQueueID main_queue;
	RDD::CommandQueueID transfer_queue;
	RDD::CommandQueueID present_queue;
	// Async compute (docs/ideas/frame-graph.md): a compute-only queue family, used for the passes that opt in.
	RDD::CommandQueueFamilyID async_compute_queue_family;
	RDD::CommandQueueID async_compute_queue;
	// The queue each async group of a planned frame runs on: the AS batch and the sky on async_compute_queue, the fog
	// and screen-space groups on further hardware queues of the family where it has them (async-lighting.md).
	RDD::CommandQueueID async_compute_group_queues[RDG::ASYNC_GROUP_MAX];
	LocalVector<RDD::CommandQueueID> async_compute_extra_queues;
	bool async_compute_lighting_lanes = false; // The fog and screen-space scopes may go async.
	bool async_compute_sky_screen_lane = false; // The screen sky's scope has a queue of its own (or RD_ASYNC_COMPUTE=force).
	bool async_scope_timestamped = false; // A timestamp went on the current async scope's lane (RD_PROFILE_ASYNC).
	bool async_compute_images_shared = false; // Images may be used on the async queue (one family, or CONCURRENT).

	/**************************/
	/**** FRAME MANAGEMENT ****/
	/**************************/

	// This is the frame structure. There are normally
	// 3 of these (used for triple buffering), or 2
	// (double buffering). They are cycled constantly.
	//
	// It contains two command buffers, one that is
	// used internally for setting up (creating stuff)
	// and another used mostly for drawing.
	//
	// They also contains a list of things that need
	// to be disposed of when deleted, which can't
	// happen immediately due to the asynchronous
	// nature of the GPU. They will get deleted
	// when the frame is cycled.

	struct Frame {
		// List in usage order, from last to free to first to free.
		List<Buffer> buffers_to_dispose_of;
		List<Texture> textures_to_dispose_of;
		List<Framebuffer> framebuffers_to_dispose_of;
		List<RDD::SamplerID> samplers_to_dispose_of;
		List<Shader> shaders_to_dispose_of;
		List<UniformSet> uniform_sets_to_dispose_of;
		List<RenderPipeline> render_pipelines_to_dispose_of;
		List<ComputePipeline> compute_pipelines_to_dispose_of;
		List<AccelerationStructure> acceleration_structures_to_dispose_of;
		List<RDD::MicromapID> micromaps_to_dispose_of; // After the acceleration structures, which trace them.
		List<RaytracingPipeline> raytracing_pipelines_to_dispose_of;

		// Pending asynchronous data transfer for buffers.
		LocalVector<RDD::BufferID> download_buffer_staging_buffers;
		LocalVector<RDD::BufferCopyRegion> download_buffer_copy_regions;
		LocalVector<BufferGetDataRequest> download_buffer_get_data_requests;

		// Pending asynchronous data transfer for textures.
		LocalVector<RDD::BufferID> download_texture_staging_buffers;
		LocalVector<RDD::BufferTextureCopyRegion> download_buffer_texture_copy_regions;
		LocalVector<uint32_t> download_texture_mipmap_offsets;
		LocalVector<TextureGetDataRequest> download_texture_get_data_requests;

		// The command pool used by the command buffer.
		RDD::CommandPoolID command_pool;

		// The command buffer used by the main thread when recording the frame.
		RDD::CommandBufferID command_buffer;

		// Signaled by the command buffer submission. Present must wait on this semaphore.
		RDD::SemaphoreID semaphore;

		// Signaled by the command buffer submission. Must wait on this fence before beginning command recording for the frame.
		RDD::FenceID fence;
		bool fence_signaled = false;

		// Semaphores the frame must wait on before executing the command buffer.
		LocalVector<RDD::SemaphoreID> semaphores_to_wait_on;

		// Swap chains prepared for drawing during the frame that must be presented.
		LocalVector<RDD::SwapChainID> swap_chains_to_present;

		// Semaphores the transfer workers can use to wait before rendering the frame.
		// This must have the same size of the transfer worker pool.
		TightLocalVector<RDD::SemaphoreID> transfer_worker_semaphores;

		// Extra command buffer pool used for driver workarounds or to reduce GPU bubbles by
		// splitting the final render pass to the swapchain into its own cmd buffer.
		RDG::CommandBufferPool command_buffer_pool;

		struct Timestamp {
			String description;
			uint64_t value = 0;
		};

		RDD::QueryPoolID timestamp_pool;

		// Compacted sizes of the BLASes built in this frame, read back when the frame comes round again.
		RDD::QueryPoolID compaction_query_pool;
		LocalVector<AccelerationStructureCompaction::Query> compaction_queries;

		TightLocalVector<String> timestamp_names;
		TightLocalVector<uint64_t> timestamp_cpu_values;
		uint32_t timestamp_count = 0;
		TightLocalVector<String> timestamp_result_names;
		TightLocalVector<uint64_t> timestamp_cpu_result_values;
		TightLocalVector<uint64_t> timestamp_result_values;
		uint32_t timestamp_result_count = 0;
		// RD_PIPELINE_STATS: one pipeline statistics query per timestamp, counting the work up to the next one.
		RDD::QueryPoolID pipeline_statistics_pool;
		TightLocalVector<uint64_t> pipeline_statistics_values;
		uint64_t index = 0;
	};

	// RD_PIPELINE_STATS=1: shader invocation and primitive counts per timestamp interval, printed about once a second
	// as averages per frame, named like the GPU profile's passes (docs/ideas/frame-graph.md).
	bool pipeline_statistics = false;
	struct PipelineStatisticsSums {
		uint64_t values[RDD::PIPELINE_STATISTIC_MAX] = {};
	};
	HashMap<String, PipelineStatisticsSums> pipeline_statistics_sums;
	uint32_t pipeline_statistics_frames = 0;
	uint64_t pipeline_statistics_print_usec = 0;
	void _accumulate_pipeline_statistics();

	uint32_t max_timestamp_query_elements = 0;

	int frame = 0;
	// The frame whose timestamp results the get_captured_timestamp_*() calls serve, and whether a flush in the middle of
	// a frame read them (_begin_frame()).
	int timestamp_results_frame = 0;
	bool timestamp_results_flushed = false;
	TightLocalVector<Frame> frames;
	uint64_t frames_drawn = 0;

	// Whenever logic/physics request a graphics operation (not just deleting a resource) that requires
	// us to flush all graphics commands, we must set frames_pending_resources_for_processing = frames.size().
	// This is important for when the user requested for the logic loop to still be updated while
	// graphics should not (e.g. headless Multiplayer servers, minimized windows that need to still
	// process something on the background).
	uint32_t frames_pending_resources_for_processing = 0u;

public:
	bool has_pending_resources_for_processing() const { return frames_pending_resources_for_processing != 0u; }

private:
	void _free_pending_resources(int p_frame);
	// GPU lifetime check (14 Dec, PR 503's scratch trim): a resource queued on the current frame's dispose lists after
	// the frame index advanced and before that frame's pending frees is freed at once, while the frames still in flight
	// may use it. Counts taken at the advance; _begin_frame compares them before freeing.
	uint32_t _dispose_count(int p_frame) const;
	int64_t dispose_count_at_advance = -1;
	// The frame whose dispose lists take a resource freed now. Between the advance and that frame's pending frees
	// (_begin_frame: _stall_for_frame runs the async download callbacks there, and those may free RIDs), the current
	// frame's lists are freed right after its old fence, before the frame just submitted has finished. Those frees
	// go on the frame just submitted instead, so they are freed once it has finished.
	uint32_t _dispose_frame() const { return dispose_count_at_advance >= 0 ? (frame + frames.size() - 1) % frames.size() : frame; }
	uint32_t lifetime_violations = 0;

	SafeNumeric<uint64_t> texture_memory;
	SafeNumeric<uint64_t> buffer_memory;

protected:
	void execute_chained_cmds(bool p_present_swap_chain,
			RenderingDeviceDriver::FenceID p_draw_fence,
			RenderingDeviceDriver::SemaphoreID p_dst_draw_semaphore_to_signal);

public:
	void _free_internal(RID p_id);
	void _begin_frame(bool p_presented = false);
	void _end_frame(bool p_frame_goes_on = false);
	void _execute_frame(bool p_present);
	void _stall_for_frame(uint32_t p_frame);
	void _stall_for_previous_frames();
	void _flush_and_stall_for_all_frames(bool p_begin_frame = true);

	template <typename T>
	void _free_rids(T &p_owner, const char *p_type);

#ifdef DEV_ENABLED
	HashMap<RID, String> resource_names;
#endif

public:
	Error initialize(RenderingContextDriver *p_context, DisplayServerEnums::WindowID p_main_window = DisplayServerEnums::INVALID_WINDOW_ID);
	void finalize();

	void _set_max_fps(int p_max_fps);

	void free_rid(RID p_rid);
	void texture_replace_rid(RID p_old_texture, RID p_new_texture);
#ifndef DISABLE_DEPRECATED
	[[deprecated("Use `free_rid()` instead.")]] void free(RID p_rid) {
		free_rid(p_rid);
	}
#endif // DISABLE_DEPRECATED

	/****************/
	/**** Timing ****/
	/****************/

	void capture_timestamp(const String &p_name);
	void capture_shared_timestamp(const String &p_name);
	uint32_t get_captured_timestamps_count() const;
	uint64_t get_captured_timestamps_frame() const;
	uint64_t get_captured_timestamp_gpu_time(uint32_t p_index) const;
	uint64_t get_captured_timestamp_cpu_time(uint32_t p_index) const;
	String get_captured_timestamp_name(uint32_t p_index) const;

	/****************/
	/**** LIMITS ****/
	/****************/

	uint64_t limit_get(Limit p_limit) const;

	void swap_buffers(bool p_present);

	uint32_t get_frame_delay() const;

	void submit();
	void sync();

	enum MemoryType {
		MEMORY_TEXTURES,
		MEMORY_BUFFERS,
		MEMORY_TOTAL,
		MEMORY_ACCELERATION_STRUCTURES, // Storage of every BLAS and TLAS alive (not their scratch or instance buffers).
	};

	uint64_t get_memory_usage(MemoryType p_type) const;

private:
	// RD_MEMORY_REPORT=N logs every N frames which textures hold video memory, split into per-viewport render buffers
	// (the candidates for transient aliasing) and everything else. Decides whether aliasing is worth building.
	uint32_t memory_report_interval = 0;
	// Parallel recording and async compute follow their project settings at run time unless an environment
	// variable overrides them (RD_PARALLEL_RECORDING, RD_ASYNC_COMPUTE).
	bool recording_settings_follow = false;
	bool async_settings_follow = false;
	bool async_fill_settings_follow = false; // rendering/rendering_device/async_compute_fill unless RD_ASYNC_FILL is set.
	bool async_builds_settings_follow = false; // rendering/rendering_device/async_compute_builds_beside_draws unless RD_ASYNC_BUILDS_BESIDE_DRAWS is set.
	bool async_quiet_settings_follow = false; // rendering/rendering_device/async_compute_quiet_main_queue unless RD_ASYNC_QUIET is set.
	bool engine_order_settings_follow = false; // rendering/rendering_device/engine_order unless RD_ENGINE_ORDER is set.
	bool pass_overlap_settings_follow = false; // rendering/rendering_device/pass_overlap unless RD_PASS_OVERLAP is set.
	bool frame_overlap_settings_follow = false; // rendering/rendering_device/async_compute_frame_overlap unless RD_FRAME_OVERLAP is set.
	SafeFlag recording_settings_dirty;
	void _on_project_settings_changed();
	void _update_recording_settings();
	void _log_memory_report();

public:
	uint64_t get_video_memory_budget() const;
	uint64_t get_video_memory_usage() const;

	RenderingDevice *create_local_device();

	void set_resource_name(RID p_id, const String &p_name);

	void _draw_command_begin_label(String p_label_name, const Color &p_color = Color(1, 1, 1, 1));
	void draw_command_begin_label(const Span<char> p_label_name, const Color &p_color = Color(1, 1, 1, 1));
	void draw_command_end_label();
	void draw_command_set_label_prefix(const String &p_prefix);

	String get_device_vendor_name() const;
	String get_device_name() const;
	RenderingDeviceEnums::DeviceType get_device_type() const;
	String get_device_api_name() const;
	String get_device_api_version() const;
	String get_device_pipeline_cache_uuid() const;

	DriverWorkarounds get_driver_workarounds() const;

	uint64_t get_frames_drawn() const { return frames_drawn; }

	bool is_composite_alpha_supported() const;

	uint64_t get_driver_resource(DriverResource p_resource, RID p_rid = RID(), uint64_t p_index = 0);

	String get_driver_and_device_memory_report() const;

	String get_tracked_object_name(uint32_t p_type_index) const;
	uint64_t get_tracked_object_type_count() const;

	uint64_t get_driver_total_memory() const;
	uint64_t get_driver_allocation_count() const;
	uint64_t get_driver_memory_by_object_type(uint32_t p_type) const;
	uint64_t get_driver_allocs_by_object_type(uint32_t p_type) const;

	uint64_t get_device_total_memory() const;
	uint64_t get_device_allocation_count() const;
	uint64_t get_device_memory_by_object_type(uint32_t p_type) const;
	uint64_t get_device_allocs_by_object_type(uint32_t p_type) const;

	static RenderingDevice *get_singleton();

	void make_current();

	RenderingDevice();
	~RenderingDevice();

private:
	/*****************/
	/**** BINDERS ****/
	/*****************/

	RID _texture_create(const Ref<RDTextureFormat> &p_format, const Ref<RDTextureView> &p_view, const TypedArray<PackedByteArray> &p_data = Array());
	RID _texture_create_shared(const Ref<RDTextureView> &p_view, RID p_with_texture);
	RID _texture_create_shared_from_slice(const Ref<RDTextureView> &p_view, RID p_with_texture, uint32_t p_layer, uint32_t p_mipmap, uint32_t p_mipmaps = 1, TextureSliceType p_slice_type = TEXTURE_SLICE_2D);
	Ref<RDTextureFormat> _texture_get_format(RID p_rd_texture);

	FramebufferFormatID _framebuffer_format_create(const TypedArray<RDAttachmentFormat> &p_attachments, uint32_t p_view_count);
	FramebufferFormatID _framebuffer_format_create_multipass(const TypedArray<RDAttachmentFormat> &p_attachments, const TypedArray<RDFramebufferPass> &p_passes, uint32_t p_view_count);
	RID _framebuffer_create(const TypedArray<RID> &p_textures, FramebufferFormatID p_format_check = INVALID_ID, uint32_t p_view_count = 1);
	RID _framebuffer_create_multipass(const TypedArray<RID> &p_textures, const TypedArray<RDFramebufferPass> &p_passes, FramebufferFormatID p_format_check = INVALID_ID, uint32_t p_view_count = 1);

	RID _sampler_create(const Ref<RDSamplerState> &p_state);

	VertexFormatID _vertex_format_create(const TypedArray<RDVertexAttribute> &p_vertex_formats);
	RID _vertex_array_create(uint32_t p_vertex_count, VertexFormatID p_vertex_format, const TypedArray<RID> &p_src_buffers, const Vector<int64_t> &p_offsets = Vector<int64_t>());
	void _draw_list_bind_vertex_buffers_format(DrawListID p_list, VertexFormatID p_vertex_format, uint32_t p_vertex_count, const TypedArray<RID> &p_vertex_buffers, const Vector<int64_t> &p_offsets = Vector<int64_t>());

	Ref<RDShaderSPIRV> _shader_compile_spirv_from_source(const Ref<RDShaderSource> &p_source, bool p_allow_cache = true);
	Vector<uint8_t> _shader_compile_binary_from_spirv(const Ref<RDShaderSPIRV> &p_bytecode, const String &p_shader_name = "");
	RID _shader_create_from_spirv(const Ref<RDShaderSPIRV> &p_spirv, const String &p_shader_name = "");

	RID _uniform_set_create(const TypedArray<RDUniform> &p_uniforms, RID p_shader, uint32_t p_shader_set);

	Error _buffer_update_bind(RID p_buffer, uint32_t p_offset, uint32_t p_size, const Vector<uint8_t> &p_data);

	RID _blas_create(const TypedArray<RDAccelerationStructureGeometry> &p_geometries, BitField<AccelerationStructureFlagBits> p_flags);
	Error _tlas_build(RID p_tlas, const TypedArray<RDAccelerationStructureInstance> &p_instances);

	Error _hit_sbt_range_update(RID p_hit_sbt, HitShaderBindingTableRange p_range, uint32_t p_offset, const Vector<int32_t> &p_hit_group_indices);

	RID _render_pipeline_create(RID p_shader, FramebufferFormatID p_framebuffer_format, VertexFormatID p_vertex_format, RenderPrimitive p_render_primitive, const Ref<RDPipelineRasterizationState> &p_rasterization_state, const Ref<RDPipelineMultisampleState> &p_multisample_state, const Ref<RDPipelineDepthStencilState> &p_depth_stencil_state, const Ref<RDPipelineColorBlendState> &p_blend_state, BitField<PipelineDynamicStateFlags> p_dynamic_state_flags, uint32_t p_for_render_pass, const TypedArray<RDPipelineSpecializationConstant> &p_specialization_constants);
	RID _compute_pipeline_create(RID p_shader, const TypedArray<RDPipelineSpecializationConstant> &p_specialization_constants);
	RID _raytracing_pipeline_create(const TypedArray<RDPipelineShader> &p_raygen_shaders, const TypedArray<RDPipelineShader> &p_miss_shaders, const TypedArray<RDHitGroup> &p_hit_groups, uint32_t p_max_trace_recursion_depth);

	void _draw_list_set_push_constant(DrawListID p_list, const Vector<uint8_t> &p_data, uint32_t p_data_size);
	void _compute_list_set_push_constant(ComputeListID p_list, const Vector<uint8_t> &p_data, uint32_t p_data_size);
	void _raytracing_list_set_push_constant(RaytracingListID p_list, const Vector<uint8_t> &p_data, uint32_t p_data_size);
};

VARIANT_ENUM_CAST_EXT(RenderingDeviceEnums::DeviceType, RenderingDevice::DeviceType)
VARIANT_ENUM_CAST(RenderingDevice::DriverResource)
VARIANT_ENUM_CAST(RenderingDevice::ShaderStage)
VARIANT_ENUM_CAST(RenderingDevice::ShaderLanguage)
VARIANT_ENUM_CAST(RenderingDevice::CompareOperator)
VARIANT_ENUM_CAST(RenderingDevice::DataFormat)
VARIANT_ENUM_CAST(RenderingDevice::TextureType)
VARIANT_ENUM_CAST(RenderingDevice::TextureSamples)
VARIANT_BITFIELD_CAST(RenderingDevice::TextureUsageBits)
VARIANT_ENUM_CAST(RenderingDevice::TextureSwizzle)
VARIANT_ENUM_CAST(RenderingDevice::TextureSliceType)
VARIANT_ENUM_CAST(RenderingDevice::SamplerFilter)
VARIANT_ENUM_CAST(RenderingDevice::SamplerRepeatMode)
VARIANT_ENUM_CAST(RenderingDevice::SamplerBorderColor)
VARIANT_ENUM_CAST(RenderingDevice::VertexFrequency)
VARIANT_ENUM_CAST(RenderingDevice::IndexBufferFormat)
VARIANT_BITFIELD_CAST(RenderingDevice::StorageBufferUsage)
VARIANT_BITFIELD_CAST(RenderingDevice::BufferCreationBits)
VARIANT_BITFIELD_CAST(RenderingDevice::AccelerationStructureFlagBits)
VARIANT_BITFIELD_CAST(RenderingDevice::AccelerationStructureGeometryFlagBits)
VARIANT_BITFIELD_CAST(RenderingDevice::AccelerationStructureInstanceFlagBits)
VARIANT_ENUM_CAST(RenderingDevice::UniformType)
VARIANT_ENUM_CAST(RenderingDevice::RenderPrimitive)
VARIANT_ENUM_CAST(RenderingDevice::PolygonCullMode)
VARIANT_ENUM_CAST(RenderingDevice::PolygonFrontFace)
VARIANT_ENUM_CAST(RenderingDevice::StencilOperation)
VARIANT_ENUM_CAST(RenderingDevice::LogicOperation)
VARIANT_ENUM_CAST(RenderingDevice::BlendFactor)
VARIANT_ENUM_CAST(RenderingDevice::BlendOperation)
VARIANT_BITFIELD_CAST(RenderingDevice::PipelineDynamicStateFlags)
VARIANT_ENUM_CAST(RenderingDevice::PipelineSpecializationConstantType)
VARIANT_ENUM_CAST(RenderingDevice::Limit)
VARIANT_ENUM_CAST(RenderingDevice::MemoryType)
VARIANT_ENUM_CAST(RenderingDevice::Features)
VARIANT_ENUM_CAST(RenderingDevice::BreadcrumbMarker)
VARIANT_BITFIELD_CAST(RenderingDevice::DrawFlags);

#ifndef DISABLE_DEPRECATED
VARIANT_BITFIELD_CAST(RenderingDevice::BarrierMask);
VARIANT_ENUM_CAST(RenderingDevice::InitialAction)
VARIANT_ENUM_CAST(RenderingDevice::FinalAction)
#endif

typedef RenderingDevice RD;
