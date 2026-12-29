/**************************************************************************/
/*  rendering_device.cpp                                                  */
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

#include "rendering_device.h"

#include "core/os/slow_call_trace.h"
#include "rendering_device.compat.inc"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/os/frame_cpu_stats.h"
#include "core/os/os.h"
#include "core/profiling/profiling.h"
#include "core/templates/fixed_vector.h"
#include "core/version.h"
#include "servers/rendering/index_list_sort.h"
#include "servers/rendering/renderer_rd/pipeline_hash_map_rd.h"
#include "servers/rendering/renderer_rd/uniform_set_cache_rd.h"
#include "servers/rendering/rendering_compile_counters.h"
#include "servers/rendering/rendering_device_binds.h"
#include "servers/rendering/rendering_perf_features.h"
#include "servers/rendering/rendering_shader_container.h"
#include "servers/rendering/shader_include_db.h"

#include "modules/modules_enabled.gen.h"

#ifdef __GLIBC__
#include <malloc.h>
#endif
#include <atomic>

#ifdef MODULE_GLSLANG_ENABLED
#include "modules/glslang/shader_compile.h"
#endif

#ifdef STREAMLINE_ENABLED
#include "drivers/streamline/streamline_context.h"
#endif

#define FORCE_SEPARATE_PRESENT_QUEUE 0
#define PRINT_FRAMEBUFFER_FORMAT 0

#define ERR_RENDER_THREAD_MSG String("This function (") + String(__func__) + String(") can only be called from the render thread. ")
#define ERR_RENDER_THREAD_GUARD() ERR_FAIL_COND_MSG(render_thread_id != Thread::get_caller_id(), ERR_RENDER_THREAD_MSG);
#define ERR_RENDER_THREAD_GUARD_V(m_ret) ERR_FAIL_COND_V_MSG(render_thread_id != Thread::get_caller_id(), (m_ret), ERR_RENDER_THREAD_MSG);

// A CPU device (lavapipe) compiles pipelines with LLVM on whichever thread asks, and each compile
// leaves hundreds of MB of free pages in that thread's malloc arena. glibc keeps them, so a burst
// of first-frame compiles grows the process by gigabytes while the main thread waits. Hand the free
// pages back after a compile, at most once a second. GPU devices never get here.
static void _cpu_device_trim_heap() {
#ifdef __GLIBC__
	static std::atomic<uint64_t> last_trim_usec{ 0 };
	const uint64_t now = OS::get_singleton()->get_ticks_usec();
	uint64_t last = last_trim_usec.load(std::memory_order_relaxed);
	if (now - last < 1000000 || !last_trim_usec.compare_exchange_strong(last, now, std::memory_order_relaxed)) {
		return;
	}
	malloc_trim(0);
#endif
}

/**************************/
/**** HELPER FUNCTIONS ****/
/**************************/

static String _get_device_vendor_name(const RenderingContextDriver::Device &p_device) {
	switch (p_device.vendor) {
		case RenderingContextDriver::Vendor::VENDOR_AMD:
			return "AMD";
		case RenderingContextDriver::Vendor::VENDOR_IMGTEC:
			return "ImgTec";
		case RenderingContextDriver::Vendor::VENDOR_APPLE:
			return "Apple";
		case RenderingContextDriver::Vendor::VENDOR_NVIDIA:
			return "NVIDIA";
		case RenderingContextDriver::Vendor::VENDOR_ARM:
			return "ARM";
		case RenderingContextDriver::Vendor::VENDOR_MICROSOFT:
			return "Microsoft";
		case RenderingContextDriver::Vendor::VENDOR_QUALCOMM:
			return "Qualcomm";
		case RenderingContextDriver::Vendor::VENDOR_INTEL:
			return "Intel";
		default:
			return "Unknown";
	}
}

static String _get_device_type_name(const RenderingContextDriver::Device &p_device) {
	switch (p_device.type) {
		case RenderingContextDriver::DEVICE_TYPE_INTEGRATED_GPU:
			return "Integrated";
		case RenderingContextDriver::DEVICE_TYPE_DISCRETE_GPU:
			return "Discrete";
		case RenderingContextDriver::DEVICE_TYPE_VIRTUAL_GPU:
			return "Virtual";
		case RenderingContextDriver::DEVICE_TYPE_CPU:
			return "CPU";
		case RenderingContextDriver::DEVICE_TYPE_OTHER:
		default:
			return "Other";
	}
}

static uint32_t _get_device_type_score(const RenderingContextDriver::Device &p_device) {
	static const bool prefer_integrated = OS::get_singleton()->get_user_prefers_integrated_gpu();
	switch (p_device.type) {
		case RenderingContextDriver::DEVICE_TYPE_INTEGRATED_GPU:
			return prefer_integrated ? 5 : 4;
		case RenderingContextDriver::DEVICE_TYPE_DISCRETE_GPU:
			return prefer_integrated ? 4 : 5;
		case RenderingContextDriver::DEVICE_TYPE_VIRTUAL_GPU:
			return 3;
		case RenderingContextDriver::DEVICE_TYPE_CPU:
			return 2;
		case RenderingContextDriver::DEVICE_TYPE_OTHER:
		default:
			return 1;
	}
}

static uint32_t _decode_hit_sbt_range_offset(RD::HitShaderBindingTableRange p_range) {
	return uint32_t(uint64_t(p_range) & 0xFFFFFFFF);
}

static uint32_t _decode_hit_sbt_range_count(RD::HitShaderBindingTableRange p_range) {
	return uint32_t((uint64_t(p_range) >> 32) & 0xFFFFFFFF);
}

static RD::HitShaderBindingTableRange _encode_hit_sbt_range(uint32_t p_offset, uint32_t p_count) {
	return RD::HitShaderBindingTableRange((uint64_t(p_count) << 32) | uint64_t(p_offset));
}

/**************************/
/**** RENDERING DEVICE ****/
/**************************/

// When true, the command graph will attempt to reorder the rendering commands submitted by the user based on the dependencies detected from
// the commands automatically. This should improve rendering performance in most scenarios at the cost of some extra CPU overhead.
//
// This behavior can be disabled if it's suspected that the graph is not detecting dependencies correctly and more control over the order of
// the commands is desired (e.g. debugging).

#define RENDER_GRAPH_REORDER 1

// Synchronization barriers are issued between the graph's levels only with the necessary amount of detail to achieve the correct result. If
// it's suspected that the graph is not doing this correctly, full barriers can be issued instead that will block all types of operations
// between the synchronization levels. This setting will have a very negative impact on performance when enabled, so it's only intended for
// debugging purposes.

#define RENDER_GRAPH_FULL_BARRIERS 0

// The command graph can automatically issue secondary command buffers and record them on background threads when they reach an arbitrary
// size threshold. This can be very beneficial towards reducing the time the main thread takes to record all the rendering commands. However,
// this setting is not enabled by default as it's been shown to cause some strange issues with certain IHVs that have yet to be understood.

#define SECONDARY_COMMAND_BUFFERS_PER_FRAME 0

RenderingDevice *RenderingDevice::singleton = nullptr;

RenderingDevice *RenderingDevice::get_singleton() {
	return singleton;
}

/***************************/
/**** ID INFRASTRUCTURE ****/
/***************************/

void RenderingDevice::_add_dependency(RID p_id, RID p_depends_on) {
	_THREAD_SAFE_METHOD_

	HashSet<RID> *set = dependency_map.getptr(p_depends_on);
	if (set == nullptr) {
		set = &dependency_map.insert(p_depends_on, HashSet<RID>())->value;
	}
	set->insert(p_id);

	set = reverse_dependency_map.getptr(p_id);
	if (set == nullptr) {
		set = &reverse_dependency_map.insert(p_id, HashSet<RID>())->value;
	}
	set->insert(p_depends_on);
}

void RenderingDevice::_remove_dependency(RID p_id, RID p_depends_on) {
	_THREAD_SAFE_METHOD_

	HashSet<RID> *set = dependency_map.getptr(p_depends_on);
	if (set != nullptr) {
		set->erase(p_id);
	}

	set = reverse_dependency_map.getptr(p_id);
	if (set != nullptr) {
		set->erase(p_depends_on);
	}
}

void RenderingDevice::_free_dependencies(RID p_id) {
	_THREAD_SAFE_METHOD_

	// Direct dependencies must be freed.

	HashMap<RID, HashSet<RID>>::Iterator E = dependency_map.find(p_id);
	if (E) {
		while (E->value.size()) {
			free_rid(*E->value.begin());
		}
		dependency_map.remove(E);
	}

	// Reverse dependencies must be unreferenced.
	E = reverse_dependency_map.find(p_id);

	if (E) {
		for (const RID &F : E->value) {
			HashMap<RID, HashSet<RID>>::Iterator G = dependency_map.find(F);
			ERR_CONTINUE(!G);
			ERR_CONTINUE(!G->value.has(p_id));
			G->value.erase(p_id);
		}

		reverse_dependency_map.remove(E);
	}
}

void RenderingDevice::_replace_dependency(RID p_dependent, RID p_old_dependency, RID p_new_dependency) {
	// Remove the edge: p_old_dependency -> p_dependent.
	{
		HashSet<RID> *set = dependency_map.getptr(p_old_dependency);
		if (set) {
			set->erase(p_dependent);
		}
	}

	// Remove the reverse edge: p_dependent -> p_old_dependency.
	{
		HashSet<RID> *set = reverse_dependency_map.getptr(p_dependent);
		if (set) {
			set->erase(p_old_dependency);
		}
	}

	// Add the new edge: p_new_dependency -> p_dependent.
	_add_dependency(p_dependent, p_new_dependency);
}

/*******************************/
/**** SHADER INFRASTRUCTURE ****/
/*******************************/

Vector<uint8_t> RenderingDevice::shader_compile_spirv_from_source(ShaderStage p_stage, const String &p_source_code, ShaderLanguage p_language, String *r_error, bool p_allow_cache, const RenderingShaderContainerFormat *p_target_format) {
	switch (p_language) {
#ifdef MODULE_GLSLANG_ENABLED
		case ShaderLanguage::SHADER_LANGUAGE_GLSL: {
			const RenderingShaderContainerFormat &format = p_target_format ? *p_target_format : driver->get_shader_container_format();
			ShaderLanguageVersion language_version = format.get_shader_language_version();
			ShaderSpirvVersion spirv_version = format.get_shader_spirv_version();
			return compile_glslang_shader(p_stage, ShaderIncludeDB::parse_include_files(p_source_code), language_version, spirv_version, r_error);
		}
#endif
		default:
			ERR_FAIL_V_MSG(Vector<uint8_t>(), "Shader language is not supported.");
	}
}

RID RenderingDevice::shader_create_from_spirv(const Vector<ShaderStageSPIRVData> &p_spirv, const String &p_shader_name) {
	Vector<uint8_t> bytecode = shader_compile_binary_from_spirv(p_spirv, p_shader_name);
	ERR_FAIL_COND_V(bytecode.is_empty(), RID());
	return shader_create_from_bytecode(bytecode);
}

/********************************/
/**** ACCELERATION STRUCTURE ****/
/********************************/

Error RenderingDevice::_acceleration_structure_scratch_buffer_create(AccelerationStructure *p_acceleration_structure) {
	uint64_t scratch_size = driver->acceleration_structure_get_scratch_size_bytes(p_acceleration_structure->driver_id);

	if (p_acceleration_structure->scratch_buffer) {
		uint64_t scratch_buffer_size = driver->buffer_get_allocation_size(p_acceleration_structure->scratch_buffer);
		if (scratch_buffer_size < scratch_size) {
			Buffer to_dispose = Buffer();
			to_dispose.driver_id = p_acceleration_structure->scratch_buffer;
			DEV_ASSERT(scratch_buffer_size <= UINT32_MAX);
			to_dispose.size = scratch_buffer_size;
			frames[_dispose_frame()].buffers_to_dispose_of.push_back(to_dispose);
			p_acceleration_structure->scratch_buffer = RDD::BufferID();
		}
	}

	if (!p_acceleration_structure->scratch_buffer) {
		p_acceleration_structure->scratch_buffer = driver->buffer_create(scratch_size, RDD::BUFFER_USAGE_KEEP_RESIDENT_BIT | RDD::BUFFER_USAGE_STORAGE_BIT | RDD::BUFFER_USAGE_DEVICE_ADDRESS_BIT, RDD::MEMORY_ALLOCATION_TYPE_GPU, frames_drawn);
		ERR_FAIL_COND_V(!p_acceleration_structure->scratch_buffer, ERR_CANT_CREATE);

		buffer_memory.add(scratch_size);
	}

	return OK;
}

void RenderingDevice::_blas_remove_tlas_dependencies(AccelerationStructure *p_blas, RID p_blas_id) {
	for (RID id : p_blas->acceleration_structure_dependencies) {
		AccelerationStructure *tlas = acceleration_structure_owner.get_or_null(id);
		ERR_FAIL_NULL(tlas);
		ERR_FAIL_COND(tlas->type != ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL);

		tlas->invalidated = true;
		tlas->acceleration_structure_dependencies.erase(p_blas_id);
	}

	p_blas->acceleration_structure_dependencies.clear();
}

void RenderingDevice::_tlas_remove_blas_dependencies(AccelerationStructure *p_tlas, RID p_tlas_id) {
	for (RID id : p_tlas->acceleration_structure_dependencies) {
		AccelerationStructure *blas = acceleration_structure_owner.get_or_null(id);
		ERR_FAIL_NULL(blas);
		ERR_FAIL_COND(blas->type != ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL);

		blas->acceleration_structure_dependencies.erase(p_tlas_id);
	}

	p_tlas->acceleration_structure_dependencies.clear();
}

Error RenderingDevice::_tlas_validate_instances(const AccelerationStructure *p_tlas, Span<AccelerationStructureInstance> p_instances) {
	ERR_FAIL_COND_V_MSG(p_instances.size() > p_tlas->max_instance_count, ERR_INVALID_PARAMETER, "Exceeded the maximum amount of instances allowed in the TLAS.");

	RID last_blas;
	for (uint32_t i = 0; i < p_instances.size(); i++) {
		const AccelerationStructureInstance &instance = p_instances[i];
		if (!instance.blas.is_valid() || instance.mask == 0) {
			continue;
		}
		ERR_FAIL_COND_V_MSG(!instance.hit_sbt_range, ERR_INVALID_PARAMETER, "Instance " + itos(i) + " has an invalid hit shader binding table range.");
		if (instance.blas == last_blas) {
			continue;
		}

		const AccelerationStructure *blas = acceleration_structure_owner.get_or_null(instance.blas);
		ERR_FAIL_NULL_V_MSG(blas, ERR_INVALID_PARAMETER, "Instance " + itos(i) + " references a BLAS that is not valid.");
		ERR_FAIL_COND_V(blas->type != RDD::ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL, ERR_INVALID_PARAMETER);
		ERR_FAIL_COND_V_MSG(blas->invalidated, ERR_INVALID_PARAMETER, "BLAS either has not been built yet, or has been invalidated by an operation and needs to be rebuilt.");
		last_blas = instance.blas;
	}
	return OK;
}

RID RenderingDevice::blas_create(Span<AccelerationStructureGeometry> p_geometries, BitField<AccelerationStructureFlagBits> p_flags, bool p_compact) {
	ERR_FAIL_COND_V_MSG(!has_feature(SUPPORTS_RAYTRACING_PIPELINE) && !has_feature(SUPPORTS_RAY_QUERY), RID(), "The current rendering device has neither raytracing pipeline nor ray query support.");

	LocalVector<RDD::AccelerationStructureGeometry> rdd_geometries;
	rdd_geometries.resize(p_geometries.size());

	Vector<RDG::ResourceTracker *> draw_trackers;
	HashSet<RID> untracked_buffers;

	for (uint64_t i = 0; i < p_geometries.size(); i++) {
		const AccelerationStructureGeometry &rd_geometry = p_geometries[i];

		RDD::AccelerationStructureGeometry &rdd_geometry = rdd_geometries[i];
		rdd_geometry.flags = rd_geometry.flags;

		switch (rd_geometry.type) {
			case AccelerationStructureGeometry::TYPE_TRIANGLES: {
				const AccelerationStructureGeometry::Triangles &t_in = rd_geometry.geometry.triangles;
				RDD::AccelerationStructureGeometry::Triangles &t_out = rdd_geometry.geometry.triangles;

				if (t_in.index_buffer.is_valid()) {
					ERR_FAIL_COND_V_MSG((t_in.index_count % 3) != 0, RID(), "An indexed geometry must have an index count that is a multiple of 3.");
				} else {
					ERR_FAIL_COND_V_MSG((t_in.vertex_count % 3) != 0, RID(), "A non-indexed geometry must have a vertex count that is a multiple of 3.");
				}

				Buffer *vertex_buffer = vertex_buffer_owner.get_or_null(t_in.vertex_buffer);
				ERR_FAIL_NULL_V(vertex_buffer, RID());

				ERR_FAIL_COND_V_MSG((t_in.vertex_offset + t_in.vertex_count * t_in.vertex_stride) > vertex_buffer->size, RID(), "The specified vertex offset and count are outside the range of the vertex buffer.");
				ERR_FAIL_COND_V_MSG(t_in.vertex_format >= DataFormat::DATA_FORMAT_MAX, RID(), "An invalid vertex format was specified.");

				rdd_geometry.type = RDD::AccelerationStructureGeometry::TYPE_TRIANGLES;
				t_out.vertex_buffer = vertex_buffer->driver_id;
				t_out.vertex_offset = t_in.vertex_offset;
				t_out.vertex_stride = t_in.vertex_stride;
				t_out.vertex_count = t_in.vertex_count;
				t_out.vertex_format = t_in.vertex_format;

				if (vertex_buffer->draw_tracker != nullptr) {
					draw_trackers.push_back(vertex_buffer->draw_tracker);
				} else {
					untracked_buffers.insert(t_in.vertex_buffer);
				}

				_check_transfer_worker_buffer(vertex_buffer);

				if (t_in.index_buffer.is_valid()) {
					IndexBuffer *index_buffer = index_buffer_owner.get_or_null(t_in.index_buffer);
					ERR_FAIL_NULL_V(index_buffer, RID());

					uint32_t index_stride = (index_buffer->format == INDEX_BUFFER_FORMAT_UINT32 ? sizeof(uint32_t) : sizeof(uint16_t));
					ERR_FAIL_COND_V_MSG((t_in.index_offset + t_in.index_count * index_stride) > index_buffer->size, RID(), "The specified index offset and count are outside the range of the index buffer.");
					ERR_FAIL_COND_V_MSG(index_buffer->max_index != 0xFFFFFFFFu && index_buffer->max_index >= t_in.vertex_count, RID(), "The index buffer contains an index that is outside the specified vertex range.");

					t_out.index_buffer = index_buffer->driver_id;
					t_out.index_offset = t_in.index_offset;
					t_out.index_count = t_in.index_count;
					t_out.index_format = index_buffer->format;

					if (index_buffer->draw_tracker != nullptr) {
						draw_trackers.push_back(index_buffer->draw_tracker);
					} else {
						untracked_buffers.insert(t_in.index_buffer);
					}

					_check_transfer_worker_buffer(index_buffer);
				} else {
					// Non-indexed: clear index fields to avoid undefined data.
					t_out.index_buffer = RDD::BufferID();
					t_out.index_offset = 0;
					t_out.index_count = 0;
					t_out.index_format = {};
				}

				// An opacity micromap: the BLAS build reads its storage and the index buffer.
				t_out.micromap = RDD::MicromapID();
				t_out.micromap_index_buffer = RDD::BufferID();
				t_out.micromap_index_offset = 0;
				t_out.micromap_index_format = INDEX_BUFFER_FORMAT_UINT32;
				t_out.micromap_usages = nullptr;
				t_out.micromap_usage_count = 0;
				if (t_in.micromap.is_valid()) {
					Micromap *micromap = micromap_owner.get_or_null(t_in.micromap);
					ERR_FAIL_NULL_V_MSG(micromap, RID(), "The geometry's micromap is not a valid micromap.");
					Buffer *micromap_index_buffer = storage_buffer_owner.get_or_null(t_in.micromap_index_buffer);
					ERR_FAIL_NULL_V_MSG(micromap_index_buffer, RID(), "The geometry's micromap index buffer must be a valid storage buffer.");
					ERR_FAIL_COND_V_MSG(!micromap_index_buffer->usage.has_flag(RDD::BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT) || !micromap_index_buffer->usage.has_flag(RDD::BUFFER_USAGE_DEVICE_ADDRESS_BIT), RID(), "The micromap index buffer must be created with BUFFER_CREATION_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT and BUFFER_CREATION_DEVICE_ADDRESS_BIT.");
					const uint32_t primitive_count = t_in.index_buffer.is_valid() ? t_in.index_count / 3 : t_in.vertex_count / 3;
					ERR_FAIL_COND_V_MSG(t_in.micromap_index_offset + uint64_t(primitive_count) * sizeof(uint32_t) > micromap_index_buffer->size, RID(), "The micromap index buffer is smaller than one index per primitive.");
					t_out.micromap = micromap->driver_id;
					t_out.micromap_index_buffer = micromap_index_buffer->driver_id;
					t_out.micromap_index_offset = t_in.micromap_index_offset;
					t_out.micromap_usages = t_in.micromap_usages.ptr();
					t_out.micromap_usage_count = t_in.micromap_usages.size();
					draw_trackers.push_back(micromap->storage.draw_tracker);
					draw_trackers.push_back(micromap_index_buffer->draw_tracker);
					_check_transfer_worker_buffer(micromap_index_buffer);
				}

				t_out.transform_buffer = RDD::BufferID();
				t_out.transform_offset = 0;
				if (t_in.transform_buffer.is_valid()) {
					Buffer *transform_buffer = storage_buffer_owner.get_or_null(t_in.transform_buffer);
					ERR_FAIL_NULL_V_MSG(transform_buffer, RID(), "The transform buffer must be a valid storage buffer.");
					ERR_FAIL_COND_V_MSG((t_in.transform_offset % 16) != 0, RID(), "The transform offset must be 16-byte aligned.");
					ERR_FAIL_COND_V_MSG((t_in.transform_offset + 12 * sizeof(float)) > transform_buffer->size, RID(), "The specified transform offset is outside the range of the transform buffer.");

					t_out.transform_buffer = transform_buffer->driver_id;
					t_out.transform_offset = t_in.transform_offset;

					if (transform_buffer->draw_tracker != nullptr) {
						draw_trackers.push_back(transform_buffer->draw_tracker);
					} else {
						untracked_buffers.insert(t_in.transform_buffer);
					}

					_check_transfer_worker_buffer(transform_buffer);
				}
			} break;

			case AccelerationStructureGeometry::TYPE_AABBS: {
				const AccelerationStructureGeometry::Aabbs &a_in = rd_geometry.geometry.aabbs;
				RDD::AccelerationStructureGeometry::Aabbs &a_out = rdd_geometry.geometry.aabbs;

				ERR_FAIL_COND_V_MSG(a_in.count == 0, RID(), "An AABB geometry must have at least one AABB.");
				ERR_FAIL_COND_V_MSG(a_in.stride < 24, RID(), "AABB stride must be at least 24 bytes (two float3: min, max).");

				Buffer *aabb_buffer = storage_buffer_owner.get_or_null(a_in.buffer);
				ERR_FAIL_NULL_V_MSG(aabb_buffer, RID(), "The AABB buffer must be a valid storage buffer.");
				ERR_FAIL_COND_V_MSG((a_in.offset + a_in.count * a_in.stride) > aabb_buffer->size, RID(), "The specified AABB offset/count/stride are outside the range of the AABB buffer.");

				rdd_geometry.type = RDD::AccelerationStructureGeometry::TYPE_AABBS;
				a_out.buffer = aabb_buffer->driver_id;
				a_out.offset = a_in.offset;
				a_out.stride = a_in.stride;
				a_out.count = a_in.count;

				if (aabb_buffer->draw_tracker != nullptr) {
					draw_trackers.push_back(aabb_buffer->draw_tracker);
				} else {
					untracked_buffers.insert(a_in.buffer);
				}

				_check_transfer_worker_buffer(aabb_buffer);
			} break;

			case AccelerationStructureGeometry::TYPE_LINEAR_SWEPT_SPHERES: {
				const AccelerationStructureGeometry::LinearSweptSpheres &l_in = rd_geometry.geometry.swept_spheres;
				RDD::AccelerationStructureGeometry::LinearSweptSpheres &l_out = rdd_geometry.geometry.swept_spheres;

				ERR_FAIL_COND_V_MSG(!has_feature(SUPPORTS_RAYTRACING_LINEAR_SWEPT_SPHERES), RID(), "The current rendering device has no linear swept spheres.");
				ERR_FAIL_COND_V_MSG(l_in.segment_count == 0 || l_in.point_count < 2, RID(), "A swept spheres geometry needs at least one segment.");
				ERR_FAIL_COND_V_MSG(l_in.stride < 16, RID(), "Swept sphere point stride must be at least 16 bytes (float3 centre, float radius).");

				Buffer *point_buffer = storage_buffer_owner.get_or_null(l_in.buffer);
				ERR_FAIL_NULL_V_MSG(point_buffer, RID(), "The swept sphere point buffer must be a valid storage buffer.");
				ERR_FAIL_COND_V_MSG((uint64_t(l_in.offset) + uint64_t(l_in.point_count) * l_in.stride) > point_buffer->size, RID(), "The swept sphere points are outside their buffer.");
				Buffer *segment_buffer = storage_buffer_owner.get_or_null(l_in.index_buffer);
				ERR_FAIL_NULL_V_MSG(segment_buffer, RID(), "The swept sphere segment buffer must be a valid storage buffer.");
				ERR_FAIL_COND_V_MSG((uint64_t(l_in.index_offset) + uint64_t(l_in.segment_count) * 4u) > segment_buffer->size, RID(), "The swept sphere segments are outside their buffer.");

				rdd_geometry.type = RDD::AccelerationStructureGeometry::TYPE_LINEAR_SWEPT_SPHERES;
				l_out.buffer = point_buffer->driver_id;
				l_out.offset = l_in.offset;
				l_out.stride = l_in.stride;
				l_out.point_count = l_in.point_count;
				l_out.index_buffer = segment_buffer->driver_id;
				l_out.index_offset = l_in.index_offset;
				l_out.segment_count = l_in.segment_count;

				for (Buffer *buffer : { point_buffer, segment_buffer }) {
					if (buffer->draw_tracker != nullptr) {
						draw_trackers.push_back(buffer->draw_tracker);
					}
					_check_transfer_worker_buffer(buffer);
				}
				if (point_buffer->draw_tracker == nullptr) {
					untracked_buffers.insert(l_in.buffer);
				}
				if (segment_buffer->draw_tracker == nullptr) {
					untracked_buffers.insert(l_in.index_buffer);
				}
			} break;
		}
	}

	AccelerationStructure acceleration_structure;
	acceleration_structure.type = RDD::ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL;
	// Static fast-trace structures are compacted after their build. Fast-build structures without ALLOW_UPDATE are rebuilt
	// whenever they change, so they stay as they are; updatable ones are compacted when dynamic compaction is on.
	BitField<AccelerationStructureFlagBits> flags = p_flags;
	const bool updatable = flags.has_flag(ACCELERATION_STRUCTURE_ALLOW_UPDATE_BIT);
	const bool static_compactable = !updatable && !flags.has_flag(ACCELERATION_STRUCTURE_PREFER_FAST_BUILD_BIT);
	if (p_compact && acceleration_structure_compaction.enabled && (static_compactable || (updatable && acceleration_structure_compaction.dynamic_enabled))) {
		flags.set_flag(ACCELERATION_STRUCTURE_ALLOW_COMPACTION_BIT);
		acceleration_structure.compactable = true;
	} else {
		flags.clear_flag(ACCELERATION_STRUCTURE_ALLOW_COMPACTION_BIT);
	}
	acceleration_structure.driver_id = driver->blas_create(rdd_geometries, flags);
	ERR_FAIL_COND_V_MSG(!acceleration_structure.driver_id, RID(), "Failed to create BLAS.");

	acceleration_structure.draw_tracker = RDG::resource_tracker_create();
	acceleration_structure.draw_tracker->acceleration_structure_driver_id = acceleration_structure.driver_id;
	// Assume we are going to build this acceleration structure
	acceleration_structure.draw_tracker->usage = RDG::RESOURCE_USAGE_ACCELERATION_STRUCTURE_READ_WRITE;

	acceleration_structure.draw_trackers = std::move(draw_trackers);
	acceleration_structure.untracked_buffers = std::move(untracked_buffers);

	RID id = acceleration_structure_owner.make_rid(acceleration_structure);
#ifdef DEV_ENABLED
	set_resource_name(id, "RID:" + itos(id.get_id()));
#endif

	for (uint32_t i = 0; i < p_geometries.size(); i++) {
		const AccelerationStructureGeometry &geometry = p_geometries[i];
		switch (geometry.type) {
			case AccelerationStructureGeometry::TYPE_TRIANGLES: {
				_add_dependency(id, geometry.geometry.triangles.vertex_buffer);
				if (geometry.geometry.triangles.index_buffer.is_valid()) {
					_add_dependency(id, geometry.geometry.triangles.index_buffer);
				}
				if (geometry.geometry.triangles.transform_buffer.is_valid()) {
					_add_dependency(id, geometry.geometry.triangles.transform_buffer);
				}
				if (geometry.geometry.triangles.micromap.is_valid()) {
					_add_dependency(id, geometry.geometry.triangles.micromap);
					_add_dependency(id, geometry.geometry.triangles.micromap_index_buffer);
				}
			} break;
			case AccelerationStructureGeometry::TYPE_AABBS: {
				_add_dependency(id, geometry.geometry.aabbs.buffer);
			} break;
			case AccelerationStructureGeometry::TYPE_LINEAR_SWEPT_SPHERES: {
				_add_dependency(id, geometry.geometry.swept_spheres.buffer);
				_add_dependency(id, geometry.geometry.swept_spheres.index_buffer);
			} break;
		}
	}

	return id;
}

BitField<RDD::BufferUsageBits> RenderingDevice::_creation_to_usage_bits(BitField<RD::BufferCreationBits> p_creation_bits) {
	BitField<RDD::BufferUsageBits> usage = 0;

	if (p_creation_bits.has_flag(BUFFER_CREATION_AS_STORAGE_BIT)) {
		usage.set_flag(RDD::BUFFER_USAGE_STORAGE_BIT);
	}

	if (p_creation_bits.has_flag(BUFFER_CREATION_DEVICE_ADDRESS_BIT)) {
#ifdef DEBUG_ENABLED
		ERR_FAIL_COND_V_MSG(!has_feature(SUPPORTS_BUFFER_DEVICE_ADDRESS), 0,
				"The GPU doesn't support buffer address flag.");
#endif
		usage.set_flag(RDD::BUFFER_USAGE_DEVICE_ADDRESS_BIT);
	}

	if (p_creation_bits.has_flag(BUFFER_CREATION_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT)) {
#ifdef DEBUG_ENABLED
		ERR_FAIL_COND_V_MSG(!has_feature(SUPPORTS_RAYTRACING_PIPELINE) && !has_feature(SUPPORTS_RAY_QUERY), 0,
				"The GPU doesn't support acceleration structure build input flag.");
#endif
		usage.set_flag(RDD::BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT);
	}

	return usage;
}

RID RenderingDevice::tlas_create(uint32_t p_max_instance_count, BitField<AccelerationStructureFlagBits> p_flags) {
	ERR_FAIL_COND_V_MSG(!has_feature(SUPPORTS_RAYTRACING_PIPELINE) && !has_feature(SUPPORTS_RAY_QUERY), RID(), "The current rendering device has neither raytracing pipeline nor ray query support.");

	AccelerationStructure acceleration_structure;
	acceleration_structure.type = RDD::ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL;
	// Before the partitioned state: it sizes its partitions from it (left at 0, every TLAS got one partition holding
	// one instance, and every instance went to the global partition).
	acceleration_structure.max_instance_count = p_max_instance_count;
	if (_ptlas_enabled()) {
		// Partitioned mode: every TLAS is one, so acceleration structure uniforms all take the same descriptor type.
		_ptlas_state_create(&acceleration_structure);
		acceleration_structure.driver_id = driver->ptlas_create(p_max_instance_count, acceleration_structure.ptlas->partition_count, acceleration_structure.ptlas->max_per_partition, p_flags);
		if (!acceleration_structure.driver_id) {
			memdelete(acceleration_structure.ptlas);
		}
	} else {
		acceleration_structure.driver_id = driver->tlas_create(p_max_instance_count, p_flags);
	}
	ERR_FAIL_COND_V_MSG(!acceleration_structure.driver_id, RID(), "Failed to create TLAS.");

	acceleration_structure.draw_tracker = RDG::resource_tracker_create();
	acceleration_structure.draw_tracker->acceleration_structure_driver_id = acceleration_structure.driver_id;
	// Assume we are going to build this acceleration structure
	acceleration_structure.draw_tracker->usage = RDG::RESOURCE_USAGE_ACCELERATION_STRUCTURE_READ_WRITE;

	acceleration_structure.max_instance_count = p_max_instance_count;
	// A new TLAS holds no records yet, so no old storage waits for it.
	acceleration_structure.relocation_serial = acceleration_structure_compaction.relocation_serial;

	RID id = acceleration_structure_owner.make_rid(acceleration_structure);
	acceleration_structure_compaction.tlases.insert(id);
#ifdef DEV_ENABLED
	set_resource_name(id, "RID:" + itos(id.get_id()));
#endif
	return id;
}

const RDD::OpacityMicromapCapabilities &RenderingDevice::get_opacity_micromap_capabilities() const {
	return driver->get_opacity_micromap_capabilities();
}

RID RenderingDevice::micromap_create(Span<MicromapUsage> p_usages) {
	ERR_FAIL_COND_V_MSG(!driver->get_opacity_micromap_capabilities().supported, RID(), "The current rendering device has no opacity micromap support.");
	ERR_FAIL_COND_V_MSG(p_usages.is_empty(), RID(), "A micromap needs at least one entry.");

	uint64_t size = 0;
	uint64_t scratch_size = 0;
	driver->micromap_get_build_sizes(VectorView<MicromapUsage>(p_usages.ptr(), p_usages.size()), size, scratch_size);
	ERR_FAIL_COND_V_MSG(size == 0, RID(), "The driver gave no size for the micromap.");

	Micromap micromap;
	micromap.size = size;
	micromap.scratch_size = scratch_size;
	micromap.storage.size = size;
	micromap.storage.usage = RDD::BUFFER_USAGE_MICROMAP_STORAGE_BIT | RDD::BUFFER_USAGE_STORAGE_BIT;
	if (driver->get_cluster_acceleration_structure_capabilities().supported) {
		micromap.storage.usage.set_flag(RDD::BUFFER_USAGE_DEVICE_ADDRESS_BIT); // Cluster templates reference it by address.
	}
	micromap.storage.driver_id = driver->buffer_create(size, micromap.storage.usage, RDD::MEMORY_ALLOCATION_TYPE_GPU, frames_drawn);
	ERR_FAIL_COND_V(!micromap.storage.driver_id, RID());
	buffer_memory.add(micromap.storage.size);
	micromap.driver_id = driver->micromap_create(micromap.storage.driver_id, size, VectorView<MicromapUsage>(p_usages.ptr(), p_usages.size()));
	if (!micromap.driver_id) {
		buffer_memory.sub(micromap.storage.size);
		driver->buffer_free(micromap.storage.driver_id);
		ERR_FAIL_V_MSG(RID(), "Failed to create the micromap.");
	}
	micromap.storage.draw_tracker = RDG::resource_tracker_create();
	micromap.storage.draw_tracker->buffer_driver_id = micromap.storage.driver_id;

	RID id = micromap_owner.make_rid(micromap);
#ifdef DEV_ENABLED
	set_resource_name(id, "RID:" + itos(id.get_id()));
#endif
	return id;
}

Error RenderingDevice::micromap_build(RID p_micromap, RID p_data_buffer, uint64_t p_data_offset, RID p_triangle_buffer, uint64_t p_triangle_offset) {
	ERR_RENDER_THREAD_GUARD_V(ERR_UNAVAILABLE);
	ERR_FAIL_COND_V_MSG(_any_list_active(), ERR_INVALID_PARAMETER, "Building a micromap is forbidden while a draw, compute or raytracing list is being recorded.");

	Micromap *micromap = micromap_owner.get_or_null(p_micromap);
	ERR_FAIL_NULL_V_MSG(micromap, ERR_INVALID_PARAMETER, "The micromap is not valid.");
	Buffer *data_buffer = _get_buffer_from_owner(p_data_buffer);
	Buffer *triangle_buffer = _get_buffer_from_owner(p_triangle_buffer);
	ERR_FAIL_NULL_V_MSG(data_buffer, ERR_INVALID_PARAMETER, "The micromap's data buffer is not a valid buffer.");
	ERR_FAIL_NULL_V_MSG(triangle_buffer, ERR_INVALID_PARAMETER, "The micromap's triangle buffer is not a valid buffer.");
	for (const Buffer *input : { data_buffer, triangle_buffer }) {
		ERR_FAIL_COND_V_MSG(!input->usage.has_flag(RDD::BUFFER_USAGE_MICROMAP_BUILD_INPUT_READ_ONLY_BIT) || !input->usage.has_flag(RDD::BUFFER_USAGE_DEVICE_ADDRESS_BIT), ERR_INVALID_PARAMETER, "The micromap's inputs must be created with BUFFER_CREATION_MICROMAP_BUILD_INPUT_READ_ONLY_BIT and BUFFER_CREATION_DEVICE_ADDRESS_BIT.");
	}
	ERR_FAIL_COND_V(p_data_offset >= data_buffer->size || p_triangle_offset >= triangle_buffer->size, ERR_INVALID_PARAMETER);
	ERR_FAIL_COND_V_MSG(p_data_offset % 256 != 0 || p_triangle_offset % 256 != 0, ERR_INVALID_PARAMETER, "The micromap's data and triangle offsets must be multiples of 256.");
	_check_transfer_worker_buffer(data_buffer);
	_check_transfer_worker_buffer(triangle_buffer);

	// The scratch lives for this frame's build alone; its size includes the driver's alignment.
	Buffer scratch;
	scratch.size = MAX(micromap->scratch_size, uint64_t(4));
	scratch.driver_id = driver->buffer_create(scratch.size, RDD::BUFFER_USAGE_STORAGE_BIT | RDD::BUFFER_USAGE_DEVICE_ADDRESS_BIT, RDD::MEMORY_ALLOCATION_TYPE_GPU, frames_drawn);
	ERR_FAIL_COND_V(!scratch.driver_id, ERR_CANT_CREATE);
	buffer_memory.add(scratch.size);
	frames[_dispose_frame()].buffers_to_dispose_of.push_back(scratch);

	RDD::MicromapBuild build;
	build.micromap = micromap->driver_id;
	build.data_buffer = data_buffer->driver_id;
	build.data_offset = p_data_offset;
	build.triangle_buffer = triangle_buffer->driver_id;
	build.triangle_offset = p_triangle_offset;
	build.scratch_buffer = scratch.driver_id;

	thread_local LocalVector<RDG::ResourceTracker *> sources;
	sources.clear();
	if (data_buffer->draw_tracker != nullptr) {
		sources.push_back(data_buffer->draw_tracker);
	}
	if (triangle_buffer->draw_tracker != nullptr && triangle_buffer->draw_tracker != data_buffer->draw_tracker) {
		sources.push_back(triangle_buffer->draw_tracker);
	}
	draw_graph.add_micromap_build(build, micromap->storage.draw_tracker, sources);
	return OK;
}

uint64_t RenderingDevice::micromap_get_size(RID p_micromap) {
	Micromap *micromap = micromap_owner.get_or_null(p_micromap);
	ERR_FAIL_NULL_V(micromap, 0);
	return micromap->size;
}

uint64_t RenderingDevice::micromap_get_device_address(RID p_micromap) {
	ERR_RENDER_THREAD_GUARD_V(0);
	Micromap *micromap = micromap_owner.get_or_null(p_micromap);
	ERR_FAIL_NULL_V(micromap, 0);
	if (!micromap->storage.usage.has_flag(RDD::BUFFER_USAGE_DEVICE_ADDRESS_BIT)) {
		return 0;
	}
	return driver->buffer_get_device_address(micromap->storage.driver_id);
}

const RDD::MeshShaderCapabilities &RenderingDevice::get_mesh_shader_capabilities() const {
	return driver->get_mesh_shader_capabilities();
}

const RDD::ClusterAccelerationStructureCapabilities &RenderingDevice::get_cluster_acceleration_structure_capabilities() const {
	return driver->get_cluster_acceleration_structure_capabilities();
}

void RenderingDevice::cluster_get_build_sizes(const ClusterOperationLimits &p_limits, uint64_t &r_size, uint64_t &r_scratch_size) {
	driver->cluster_get_build_sizes(p_limits, r_size, r_scratch_size);
}

void RenderingDevice::cluster_encode_template(const ClusterTemplateRecord &p_record, uint8_t *r_dst) {
	driver->cluster_encode_template(p_record, r_dst);
}

void RenderingDevice::cluster_encode_triangles(const ClusterTriangleRecord &p_record, uint8_t *r_dst) {
	driver->cluster_encode_triangles(p_record, r_dst);
}

RenderingDevice::ClusterTriangleRecordLayout RenderingDevice::cluster_get_triangle_record_layout() {
	return driver->cluster_get_triangle_record_layout();
}

void RenderingDevice::cluster_encode_instantiate(const ClusterInstantiateRecord &p_record, uint8_t *r_dst) {
	driver->cluster_encode_instantiate(p_record, r_dst);
}

void RenderingDevice::cluster_encode_bottom_level(const ClusterBottomLevelRecord &p_record, uint8_t *r_dst) {
	driver->cluster_encode_bottom_level(p_record, r_dst);
}

void RenderingDevice::cluster_encode_move(uint64_t p_src_address, uint8_t *r_dst) {
	driver->cluster_encode_move(p_src_address, r_dst);
}

Error RenderingDevice::cluster_build(const ClusterBuildInfo &p_build) {
	ERR_RENDER_THREAD_GUARD_V(ERR_UNAVAILABLE);
	ERR_FAIL_COND_V_MSG(!driver->get_cluster_acceleration_structure_capabilities().supported, ERR_UNAVAILABLE, "The current rendering device has no cluster acceleration structures.");
	ERR_FAIL_COND_V_MSG(_any_list_active(), ERR_INVALID_PARAMETER, "Building clusters is forbidden while a draw, compute or raytracing list is being recorded.");
	if (p_build.count == 0) {
		return OK;
	}
	ERR_FAIL_COND_V(p_build.limits.max_count < p_build.count, ERR_INVALID_PARAMETER);

	const RDD::ClusterAccelerationStructureCapabilities &caps = driver->get_cluster_acceleration_structure_capabilities();
	uint32_t record_size = caps.instantiate_record_size;
	if (p_build.limits.operation == CLUSTER_OPERATION_BUILD_TEMPLATES) {
		record_size = caps.template_record_size;
	} else if (p_build.limits.operation == CLUSTER_OPERATION_BUILD_TRIANGLES) {
		record_size = caps.triangle_record_size;
	} else if (p_build.limits.operation == CLUSTER_OPERATION_BUILD_BOTTOM_LEVEL) {
		record_size = caps.bottom_level_record_size;
	} else if (p_build.limits.operation == CLUSTER_OPERATION_MOVE_OBJECTS) {
		record_size = caps.move_record_size;
		ERR_FAIL_COND_V_MSG(p_build.limits.implicit_destinations, ERR_INVALID_PARAMETER, "Cluster moves take explicit destinations.");
		ERR_FAIL_COND_V_MSG(p_build.limits.max_moved_bytes == 0, ERR_INVALID_PARAMETER, "Cluster moves need limits.max_moved_bytes.");
	}

	Buffer *records = _get_buffer_from_owner(p_build.records);
	Buffer *dst_addresses = _get_buffer_from_owner(p_build.dst_addresses);
	Buffer *scratch = _get_buffer_from_owner(p_build.scratch);
	ERR_FAIL_NULL_V_MSG(records, ERR_INVALID_PARAMETER, "The cluster records are not a valid buffer.");
	ERR_FAIL_NULL_V_MSG(dst_addresses, ERR_INVALID_PARAMETER, "The cluster destination addresses are not a valid buffer.");
	ERR_FAIL_NULL_V_MSG(scratch, ERR_INVALID_PARAMETER, "The cluster scratch is not a valid buffer.");
	const bool implicit = p_build.limits.implicit_destinations;
	for (const Buffer *input : { records, dst_addresses }) {
		if (implicit && input == dst_addresses) {
			ERR_FAIL_COND_V(!input->usage.has_flag(RDD::BUFFER_USAGE_DEVICE_ADDRESS_BIT), ERR_INVALID_PARAMETER);
			continue;
		}
		ERR_FAIL_COND_V_MSG(!input->usage.has_flag(RDD::BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT) || !input->usage.has_flag(RDD::BUFFER_USAGE_DEVICE_ADDRESS_BIT), ERR_INVALID_PARAMETER, "Cluster build inputs must be created with BUFFER_CREATION_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT and BUFFER_CREATION_DEVICE_ADDRESS_BIT.");
	}
	uint64_t implicit_data = 0;
	if (implicit) {
		Buffer *storage = _get_buffer_from_owner(p_build.implicit_storage);
		ERR_FAIL_NULL_V_MSG(storage, ERR_INVALID_PARAMETER, "Implicit cluster destinations need a valid cluster storage buffer.");
		ERR_FAIL_COND_V_MSG(!storage->usage.has_flag(RDD::BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT), ERR_INVALID_PARAMETER, "The implicit cluster block must be created with BUFFER_CREATION_CLUSTER_STORAGE_BIT.");
		uint64_t block_size = 0;
		uint64_t scratch_size = 0;
		driver->cluster_get_build_sizes(p_build.limits, block_size, scratch_size);
		ERR_FAIL_COND_V_MSG(p_build.implicit_offset + block_size + caps.cluster_alignment > storage->size, ERR_INVALID_PARAMETER, "The implicit cluster block is too small for the operation's limits.");
		const uint64_t alignment = MAX(uint64_t(caps.cluster_alignment), uint64_t(1));
		const uint64_t base = driver->buffer_get_device_address(storage->driver_id) + p_build.implicit_offset;
		implicit_data = (base + alignment - 1) / alignment * alignment;
	}
	ERR_FAIL_COND_V(!scratch->usage.has_flag(RDD::BUFFER_USAGE_DEVICE_ADDRESS_BIT), ERR_INVALID_PARAMETER);
	ERR_FAIL_COND_V(p_build.records_offset + uint64_t(p_build.count) * record_size > records->size, ERR_INVALID_PARAMETER);
	ERR_FAIL_COND_V(p_build.dst_addresses_offset + uint64_t(p_build.count) * sizeof(uint64_t) > dst_addresses->size, ERR_INVALID_PARAMETER);
	ERR_FAIL_COND_V_MSG(p_build.dst_addresses_offset % sizeof(uint64_t) != 0, ERR_INVALID_PARAMETER, "Cluster destination addresses must be 8-byte aligned.");
	_check_transfer_worker_buffer(records);
	_check_transfer_worker_buffer(dst_addresses);

	RDD::ClusterBuild build;
	build.limits = p_build.limits;
	build.count = p_build.count;
	build.src_records = driver->buffer_get_device_address(records->driver_id) + p_build.records_offset;
	build.dst_addresses = driver->buffer_get_device_address(dst_addresses->driver_id) + p_build.dst_addresses_offset;
	build.scratch = driver->buffer_get_device_address(scratch->driver_id);
	build.implicit_data = implicit_data;
	if (p_build.count_buffer.is_valid()) {
		Buffer *count_buffer = _get_buffer_from_owner(p_build.count_buffer);
		ERR_FAIL_NULL_V_MSG(count_buffer, ERR_INVALID_PARAMETER, "The cluster record count is not a valid buffer.");
		ERR_FAIL_COND_V_MSG(!count_buffer->usage.has_flag(RDD::BUFFER_USAGE_DEVICE_ADDRESS_BIT), ERR_INVALID_PARAMETER, "The cluster record count buffer must be created with BUFFER_CREATION_DEVICE_ADDRESS_BIT.");
		ERR_FAIL_COND_V(p_build.count_offset % sizeof(uint32_t) != 0 || p_build.count_offset + sizeof(uint32_t) > count_buffer->size, ERR_INVALID_PARAMETER);
		_check_transfer_worker_buffer(count_buffer);
		build.src_count = driver->buffer_get_device_address(count_buffer->driver_id) + p_build.count_offset;
	}
	if (p_build.dst_sizes.is_valid()) {
		Buffer *dst_sizes = _get_buffer_from_owner(p_build.dst_sizes);
		ERR_FAIL_NULL_V_MSG(dst_sizes, ERR_INVALID_PARAMETER, "The cluster destination sizes are not a valid buffer.");
		ERR_FAIL_COND_V_MSG(!dst_sizes->usage.has_flag(RDD::BUFFER_USAGE_DEVICE_ADDRESS_BIT), ERR_INVALID_PARAMETER, "The cluster destination sizes buffer must be created with BUFFER_CREATION_DEVICE_ADDRESS_BIT.");
		ERR_FAIL_COND_V(p_build.dst_sizes_offset % sizeof(uint32_t) != 0 || p_build.dst_sizes_offset + uint64_t(p_build.count) * sizeof(uint32_t) > dst_sizes->size, ERR_INVALID_PARAMETER);
		_check_transfer_worker_buffer(dst_sizes);
		build.dst_sizes = driver->buffer_get_device_address(dst_sizes->driver_id) + p_build.dst_sizes_offset;
	}
	if (caps.dry_run) {
		// What the build would report: consecutive structures in the implicit block, each of the worst-case size.
		uint64_t size = 0;
		uint64_t scratch_size = 0;
		driver->cluster_get_build_sizes(p_build.limits, size, scratch_size);
		const uint64_t one = implicit ? size / p_build.limits.max_count : size;
		if (implicit) {
			LocalVector<uint64_t> addresses;
			addresses.resize(p_build.count);
			for (uint32_t i = 0; i < p_build.count; i++) {
				addresses[i] = implicit_data + i * one;
			}
			buffer_update(p_build.dst_addresses, uint32_t(p_build.dst_addresses_offset), addresses.size() * sizeof(uint64_t), addresses.ptr());
		}
		if (p_build.dst_sizes.is_valid()) {
			LocalVector<uint32_t> sizes;
			sizes.resize(p_build.count);
			for (uint32_t i = 0; i < p_build.count; i++) {
				sizes[i] = uint32_t(one);
			}
			buffer_update(p_build.dst_sizes, uint32_t(p_build.dst_sizes_offset), sizes.size() * sizeof(uint32_t), sizes.ptr());
		}
		return OK;
	}
	draw_graph.add_cluster_build(build);
	return OK;
}

RID RenderingDevice::blas_create_from_cluster(RID p_storage, uint64_t p_offset) {
	ERR_FAIL_COND_V_MSG(!driver->get_cluster_acceleration_structure_capabilities().supported, RID(), "The current rendering device has no cluster acceleration structures.");
	Buffer *storage = _get_buffer_from_owner(p_storage);
	ERR_FAIL_NULL_V_MSG(storage, RID(), "The cluster storage is not a valid buffer.");
	ERR_FAIL_COND_V_MSG(!storage->usage.has_flag(RDD::BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT), RID(), "The cluster storage must be created with BUFFER_CREATION_CLUSTER_STORAGE_BIT.");
	ERR_FAIL_COND_V(p_offset >= storage->size, RID());

	AccelerationStructure acceleration_structure;
	acceleration_structure.type = RDD::ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL;
	acceleration_structure.driver_id = driver->blas_create_from_cluster(driver->buffer_get_device_address(storage->driver_id) + p_offset);
	ERR_FAIL_COND_V(!acceleration_structure.driver_id, RID());
	// Built by cluster_build(), never by this BLAS: TLAS builds may reference it at once.
	acceleration_structure.invalidated = false;
	acceleration_structure.cluster_view = true;
	RID id = acceleration_structure_owner.make_rid(acceleration_structure);
	if (_ptlas_enabled()) {
		// Rebuilt in place every frame: partitioned TLASes write its instances at each build.
		ptlas_cluster_views.insert(id);
	}
	// Freeing the storage frees the view with it.
	_add_dependency(id, p_storage);
	return id;
}

bool RenderingDevice::acceleration_structure_is_valid(RID p_acceleration_structure) {
	return acceleration_structure_owner.owns(p_acceleration_structure);
}

static constexpr const char *ACCELERATION_STRUCTURE_BUILD_IN_LIST_ERROR = "Acceleration structures can't be built while a draw, compute or raytracing list is being created.";

Error RenderingDevice::blas_build(RID p_blas) {
	ERR_RENDER_THREAD_GUARD_V(ERR_UNAVAILABLE);
	ERR_FAIL_COND_V_MSG(_any_list_active(), ERR_INVALID_PARAMETER, ACCELERATION_STRUCTURE_BUILD_IN_LIST_ERROR);

	AccelerationStructure *blas = acceleration_structure_owner.get_or_null(p_blas);
	ERR_FAIL_NULL_V_MSG(blas, ERR_INVALID_PARAMETER, "BLAS argument is not valid.");

	Error err = _acceleration_structure_scratch_buffer_create(blas);
	ERR_FAIL_COND_V(err != OK, err);

	_blas_restore_full_storage(blas);
	draw_graph.add_blas_build(blas->driver_id, blas->scratch_buffer, blas->draw_tracker, blas->draw_trackers);
	driver->acceleration_structure_debug_record_build(blas->driver_id, false, frames_drawn);

	blas->invalidated = false;
	blas->build_serial = ++acceleration_structure_build_serial;
	blas->topology_serial = blas->build_serial;
	_blas_remove_tlas_dependencies(blas, p_blas);
	_ptlas_note_rebuilt(p_blas);
	if (blas->compactable) {
		acceleration_structure_compaction.backlog.push_back({ p_blas, blas->topology_serial });
	}

	return OK;
}

Error RenderingDevice::blas_update(RID p_blas) {
	ERR_RENDER_THREAD_GUARD_V(ERR_UNAVAILABLE);
	ERR_FAIL_COND_V_MSG(_any_list_active(), ERR_INVALID_PARAMETER, ACCELERATION_STRUCTURE_BUILD_IN_LIST_ERROR);

	AccelerationStructure *blas = acceleration_structure_owner.get_or_null(p_blas);
	ERR_FAIL_NULL_V_MSG(blas, ERR_INVALID_PARAMETER, "BLAS argument is not valid.");
	// A refit reads the previous build; refitting a BLAS that never built would traverse uninitialized memory.
	ERR_FAIL_COND_V_MSG(blas->invalidated, ERR_INVALID_PARAMETER, "BLAS has never been built; build it before updating it.");
	if (blas->compacted && blas->compacted_frame == frames_drawn) {
		// A batch of this frame copies it into compacted storage, and nothing orders this tracked refit after that
		// untracked copy: build it instead, into full storage.
		return blas_build(p_blas);
	}

	Error err = _acceleration_structure_scratch_buffer_create(blas);
	ERR_FAIL_COND_V(err != OK, err);

	draw_graph.add_blas_update(blas->driver_id, blas->scratch_buffer, blas->draw_tracker, blas->draw_trackers);
	driver->acceleration_structure_debug_record_build(blas->driver_id, true, frames_drawn);

	blas->invalidated = false;
	blas->build_serial = ++acceleration_structure_build_serial;
	_blas_remove_tlas_dependencies(blas, p_blas);
	_ptlas_note_rebuilt(p_blas);

	return OK;
}

Error RenderingDevice::tlas_build(RID p_tlas, Span<AccelerationStructureInstance> p_instances) {
	ERR_RENDER_THREAD_GUARD_V(ERR_UNAVAILABLE);
	ERR_FAIL_COND_V_MSG(_any_list_active(), ERR_INVALID_PARAMETER, ACCELERATION_STRUCTURE_BUILD_IN_LIST_ERROR);

	AccelerationStructure *tlas = acceleration_structure_owner.get_or_null(p_tlas);
	ERR_FAIL_NULL_V_MSG(tlas, ERR_INVALID_PARAMETER, "TLAS argument is not valid.");

	// Nothing may change before validation passes: a rejected build leaves the TLAS invalidated,
	// so binding it is refused instead of tracing last frame's instances against this frame's data.
	Error err = _tlas_validate_instances(tlas, p_instances);
	if (err == OK) {
		err = _acceleration_structure_scratch_buffer_create(tlas);
	}
	if (err != OK) {
		tlas->invalidated = true;
		return err;
	}

	thread_local LocalVector<RDG::ResourceTracker *> draw_trackers;
	draw_trackers.clear();
	RDG::RecordedAccelerationStructureBuild build;
	if (tlas->ptlas) {
		bool skip = false;
		err = _ptlas_write(tlas, p_tlas, p_instances, Span<uint32_t>(), true, Vector3(), &draw_trackers, build, skip);
		if (err != OK) {
			tlas->invalidated = true;
			return err;
		}
		if (skip) {
			// Nothing changed: the structure stays as built.
			tlas->relocation_serial = acceleration_structure_compaction.relocation_serial;
			return OK;
		}
	} else {
		err = _tlas_write_instances(tlas, p_tlas, p_instances, &draw_trackers, build);
	}
	ERR_FAIL_COND_V(err != OK, err);

	draw_graph.add_tlas_build(tlas->driver_id, tlas->scratch_buffer, build.instance_buffer, build.instance_offset, build.instance_count, tlas->draw_tracker, draw_trackers);
	driver->acceleration_structure_debug_record_build(tlas->driver_id, false, frames_drawn);
	tlas->build_serial = ++acceleration_structure_build_serial;
	tlas->relocation_serial = acceleration_structure_compaction.relocation_serial;

	return OK;
}

// Takes p_size bytes of a CPU-visible instance buffer of p_tlas that the GPU is done with.
Error RenderingDevice::_tlas_instance_staging(AccelerationStructure *p_tlas, uint32_t p_size, uint32_t &r_buffer_index, uint32_t &r_offset) {
	uint32_t instance_size = driver->api_trait_get(RDD::API_TRAIT_ACCELERATION_STRUCTURE_INSTANCE_SIZE);
	uint32_t instance_buffer_size = instance_size * p_tlas->max_instance_count;
	if (p_tlas->ptlas) {
		// After the write records (at most one per instance; an instance updated instead takes a smaller update record
		// in its place): one translation record per partition when the build origin moves, the header, each block
		// aligned. Without the translations a build that moved the origin of many partitions overran the buffer.
		const RDD::PartitionedTLASCapabilities &caps = driver->get_partitioned_tlas_capabilities();
		const uint64_t translations = uint64_t(p_tlas->ptlas->partition_count) * caps.translation_record_size;
		const uint64_t size = uint64_t(instance_buffer_size) + translations + caps.header_size + 4 * MAX(caps.record_alignment, 1u);
		ERR_FAIL_COND_V(size > UINT32_MAX, ERR_OUT_OF_MEMORY);
		instance_buffer_size = uint32_t(size);
	}
	ERR_FAIL_COND_V(p_size > instance_buffer_size, ERR_INVALID_PARAMETER);

	uint32_t instance_buffer_offset = 0;
	const uint32_t instance_buffer_used_size = p_size;

	uint32_t instance_buffer_index = UINT32_MAX;
	for (uint32_t i = 0; i < p_tlas->instance_buffers.size(); i++) {
		AccelerationStructure::InstanceBuffer &instance_buffer = p_tlas->instance_buffers[i];

		if ((frames_drawn - instance_buffer.frame_used) >= frames.size()) {
			instance_buffer.frame_used = frames_drawn;
			instance_buffer.used_size = 0;
		}

		if (frames_drawn == instance_buffer.frame_used && (instance_buffer.used_size + instance_buffer_used_size) <= instance_buffer_size) {
			instance_buffer_offset = instance_buffer.used_size;
			instance_buffer.used_size += instance_buffer_used_size;
			instance_buffer_index = i;
			break;
		}
	}

	if (instance_buffer_index == UINT32_MAX) {
		// Transfer destination too: records written on the GPU (TLASBuild::appended_records) are copied after the others.
		RDD::BufferID instance_buffer_driver_id = driver->buffer_create(instance_buffer_size, RDD::BUFFER_USAGE_TRANSFER_FROM_BIT | RDD::BUFFER_USAGE_TRANSFER_TO_BIT | RDD::BUFFER_USAGE_DEVICE_ADDRESS_BIT | RDD::BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT, RDD::MEMORY_ALLOCATION_TYPE_CPU, frames_drawn);
		ERR_FAIL_COND_V(!instance_buffer_driver_id, ERR_CANT_CREATE);

		uint8_t *data_ptr = driver->buffer_map(instance_buffer_driver_id);
		if (unlikely(!data_ptr)) {
			driver->buffer_free(instance_buffer_driver_id);
			ERR_FAIL_V(ERR_CANT_CREATE);
		}

		buffer_memory.add(instance_buffer_size);

		AccelerationStructure::InstanceBuffer instance_buffer;
		instance_buffer.driver_id = instance_buffer_driver_id;
		instance_buffer.frame_used = frames_drawn;
		instance_buffer.used_size = 0;
		instance_buffer.data_ptr = data_ptr;

		instance_buffer_index = p_tlas->instance_buffers.size();
		p_tlas->instance_buffers.push_back(instance_buffer);
	}

	r_buffer_index = instance_buffer_index;
	r_offset = instance_buffer_offset;
	return OK;
}

// Writes p_instances to an instance buffer of p_tlas and fills the instance fields of r_build. With r_blas_trackers, p_tlas
// is linked to the BLASes of the instances and the trackers of newly linked ones are appended; without, nothing is linked.
Error RenderingDevice::_tlas_write_instances(AccelerationStructure *p_tlas, RID p_tlas_id, Span<AccelerationStructureInstance> p_instances, LocalVector<RDG::ResourceTracker *> *r_blas_trackers, RDG::RecordedAccelerationStructureBuild &r_build, uint32_t p_extra) {
	uint32_t instance_size = driver->api_trait_get(RDD::API_TRAIT_ACCELERATION_STRUCTURE_INSTANCE_SIZE);
	// The build reads this frame's buffer, so the keyed one is out of date.
	p_tlas->keyed.valid = false;

	uint32_t instance_buffer_index = 0;
	uint32_t instance_buffer_offset = 0;
	// Room for p_extra records after them (TLASBuild::appended_records).
	Error err = _tlas_instance_staging(p_tlas, instance_size * (p_instances.size() + p_extra), instance_buffer_index, instance_buffer_offset);
	ERR_FAIL_COND_V(err != OK, err);

	AccelerationStructure::InstanceBuffer &instance_buffer = p_tlas->instance_buffers[instance_buffer_index];

	_tlas_remove_blas_dependencies(p_tlas, p_tlas_id);
#ifdef DEV_ENABLED
	p_tlas->batch_blases.clear();
#endif

	// Build instances into a small stack chunk and memcpy each full chunk to the
	// persistently-mapped (write-combined) GPU buffer. Scattered field writes to
	// WC memory are orders of magnitude slower than a bulk copy.
	constexpr uint32_t CHUNK_BYTES = 16384;
	alignas(16) uint8_t chunk[CHUNK_BYTES];
	ERR_FAIL_COND_V(instance_size == 0 || instance_size > CHUNK_BYTES, ERR_BUG);
	const uint32_t chunk_capacity = CHUNK_BYTES / instance_size;
	uint32_t chunk_count = 0;
	uint8_t *instance_dst = instance_buffer.data_ptr + instance_buffer_offset;

	// Instances often share a BLAS (e.g. volume boxes); validate and register each BLAS only once per run.
	RID last_blas;
	RDD::AccelerationStructureID last_blas_driver_id;

	uint32_t written = 0;
	for (uint32_t i = 0; i < p_instances.size(); i++) {
		const AccelerationStructureInstance &rd_instance = p_instances[i];
		// No ray can hit an instance with mask 0, so it's left out of the build. Kept, it's legal but costs build
		// and traversal time, and some drivers fault on it.
		if (rd_instance.mask == 0) {
			continue;
		}
		written++;

		RDD::AccelerationStructureInstance rdd_instance;
		rdd_instance.transform = rd_instance.transform;
		rdd_instance.id = rd_instance.id;
		rdd_instance.mask = rd_instance.mask;
		rdd_instance.hit_sbt_offset = _decode_hit_sbt_range_offset(rd_instance.hit_sbt_range);
		rdd_instance.flags = rd_instance.flags;

		if (rd_instance.blas.is_valid() && rd_instance.blas == last_blas) {
			rdd_instance.blas = last_blas_driver_id;
		} else if (rd_instance.blas.is_valid()) {
			// Validated by _tlas_validate_instances().
			AccelerationStructure *blas = acceleration_structure_owner.get_or_null(rd_instance.blas);
			rdd_instance.blas = blas->driver_id;
			last_blas = rd_instance.blas;
			last_blas_driver_id = blas->driver_id;

			if (r_blas_trackers == nullptr) {
#ifdef DEV_ENABLED
				p_tlas->batch_blases.push_back(rd_instance.blas);
#endif
			} else if (!p_tlas->acceleration_structure_dependencies.has(rd_instance.blas)) {
				p_tlas->acceleration_structure_dependencies.insert(rd_instance.blas);
				blas->acceleration_structure_dependencies.insert(p_tlas_id);

				if (blas->draw_tracker != nullptr) {
					r_blas_trackers->push_back(blas->draw_tracker);
				}
			}
		}

		driver->acceleration_structure_instance_write(chunk + instance_size * chunk_count, rdd_instance);
		if (++chunk_count == chunk_capacity) {
			memcpy(instance_dst, chunk, instance_size * chunk_count);
			instance_dst += instance_size * chunk_count;
			chunk_count = 0;
		}
	}
	memcpy(instance_dst, chunk, instance_size * chunk_count);

	r_build.instance_buffer = instance_buffer.driver_id;
	r_build.instance_offset = instance_buffer_offset;
	r_build.instance_count = written;
	p_tlas->invalidated = false;

	return OK;
}

// Writes the instances at p_changed keys into the keyed GPU buffer of p_tlas (every instance when it isn't valid) and
// fills the instance fields of r_build. Each live instance has a record at a position; a removed one gives its
// position to the last record, so the records stay packed. Changed records are staged and copied in one command.
Error RenderingDevice::_tlas_write_keyed(AccelerationStructure *p_tlas, Span<AccelerationStructureInstance> p_instances, Span<uint32_t> p_changed, RDG::RecordedAccelerationStructureBuild &r_build, uint32_t p_extra) {
	ERR_FAIL_COND_V_MSG(uint64_t(p_instances.size()) + p_extra > p_tlas->max_instance_count, ERR_INVALID_PARAMETER, "Exceeded the maximum amount of instances allowed in the TLAS.");
	const uint32_t instance_size = driver->api_trait_get(RDD::API_TRAIT_ACCELERATION_STRUCTURE_INSTANCE_SIZE);
	AccelerationStructure::Keyed &keyed = p_tlas->keyed;

	if (!keyed.buffer) {
		const uint64_t size = uint64_t(instance_size) * MAX(p_tlas->max_instance_count, 1u);
		keyed.buffer = driver->buffer_create(size, RDD::BUFFER_USAGE_TRANSFER_TO_BIT | RDD::BUFFER_USAGE_DEVICE_ADDRESS_BIT | RDD::BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT, RDD::MEMORY_ALLOCATION_TYPE_GPU, frames_drawn);
		ERR_FAIL_COND_V(!keyed.buffer, ERR_CANT_CREATE);
		buffer_memory.add(size);
		keyed.valid = false;
	}

	// Records written before a BLAS moved hold its old address.
	const bool all = !keyed.valid || keyed.relocation_serial != acceleration_structure_compaction.relocation_serial;
	// Invalid until this build is recorded, so a failure below makes the next build write everything.
	keyed.valid = false;
	keyed.touched.clear();
	if (all) {
		keyed.keys.clear();
		keyed.records.clear();
		keyed.positions.clear();
	}

	const auto remove = [&](uint32_t p_key) {
		const uint32_t position = keyed.positions[p_key];
		keyed.positions[p_key] = UINT32_MAX;
		const uint32_t last = keyed.keys.size() - 1;
		if (position != last) {
			const uint32_t moved_key = keyed.keys[last];
			keyed.keys[position] = moved_key;
			keyed.positions[moved_key] = position;
			memcpy(keyed.records.ptr() + uint64_t(position) * instance_size, keyed.records.ptr() + uint64_t(last) * instance_size, instance_size);
			keyed.touched.push_back(position);
		}
		keyed.keys.resize(last);
		keyed.records.resize(uint64_t(last) * instance_size);
	};

	// Keys past the end are gone.
	for (uint32_t key = p_instances.size(); key < keyed.positions.size(); key++) {
		if (keyed.positions[key] != UINT32_MAX) {
			remove(key);
		}
	}
	const uint32_t old_key_count = keyed.positions.size();
	keyed.positions.resize(p_instances.size());
	for (uint32_t key = old_key_count; key < p_instances.size(); key++) {
		keyed.positions[key] = UINT32_MAX;
	}

	RID last_blas;
	RDD::AccelerationStructureID last_blas_driver_id;
	const auto write = [&](uint32_t p_key) -> Error {
		const AccelerationStructureInstance &rd_instance = p_instances[p_key];
		if (rd_instance.mask == 0 || !rd_instance.blas.is_valid()) {
			if (keyed.positions[p_key] != UINT32_MAX) {
				remove(p_key);
			}
			return OK;
		}
		ERR_FAIL_COND_V_MSG(!rd_instance.hit_sbt_range, ERR_INVALID_PARAMETER, "Instance " + itos(p_key) + " has an invalid hit shader binding table range.");
		if (rd_instance.blas != last_blas) {
			const AccelerationStructure *blas = acceleration_structure_owner.get_or_null(rd_instance.blas);
			ERR_FAIL_NULL_V_MSG(blas, ERR_INVALID_PARAMETER, "Instance " + itos(p_key) + " references a BLAS that is not valid.");
			ERR_FAIL_COND_V(blas->type != RDD::ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL, ERR_INVALID_PARAMETER);
			ERR_FAIL_COND_V_MSG(blas->invalidated, ERR_INVALID_PARAMETER, "BLAS either has not been built yet, or has been invalidated by an operation and needs to be rebuilt.");
			last_blas = rd_instance.blas;
			last_blas_driver_id = blas->driver_id;
		}

		RDD::AccelerationStructureInstance rdd_instance;
		rdd_instance.transform = rd_instance.transform;
		rdd_instance.id = rd_instance.id;
		rdd_instance.mask = rd_instance.mask;
		rdd_instance.hit_sbt_offset = _decode_hit_sbt_range_offset(rd_instance.hit_sbt_range);
		rdd_instance.flags = rd_instance.flags;
		rdd_instance.blas = last_blas_driver_id;

		uint32_t position = keyed.positions[p_key];
		if (position == UINT32_MAX) {
			position = keyed.keys.size();
			keyed.keys.push_back(p_key);
			keyed.records.resize(uint64_t(position + 1) * instance_size);
			keyed.positions[p_key] = position;
		}
		driver->acceleration_structure_instance_write(keyed.records.ptr() + uint64_t(position) * instance_size, rdd_instance);
		keyed.touched.push_back(position);
		return OK;
	};

	if (all) {
		for (uint32_t key = 0; key < p_instances.size(); key++) {
			Error err = write(key);
			ERR_FAIL_COND_V(err != OK, err);
		}
	} else {
		for (const uint32_t key : p_changed) {
			ERR_FAIL_COND_V(key >= p_instances.size(), ERR_INVALID_PARAMETER);
			Error err = write(key);
			ERR_FAIL_COND_V(err != OK, err);
		}
	}

	// Stage the touched records still in use, coalesced into runs of positions.
	const uint32_t count = keyed.keys.size();
	sort_unique_indices(keyed.touched);
	uint32_t staged = keyed.touched.size();
	while (staged > 0 && keyed.touched[staged - 1] >= count) {
		staged--; // Of records gone since.
	}
	keyed.touched.resize(staged);

	if (staged > 0) {
		uint32_t buffer_index = 0;
		uint32_t offset = 0;
		Error err = _tlas_instance_staging(p_tlas, staged * instance_size, buffer_index, offset);
		ERR_FAIL_COND_V(err != OK, err);
		const AccelerationStructure::InstanceBuffer &staging = p_tlas->instance_buffers[buffer_index];

		thread_local LocalVector<RDG::RecordedBufferCopy> copies;
		copies.clear();
		uint8_t *dst = staging.data_ptr + offset;
		uint32_t i = 0;
		while (i < staged) {
			uint32_t run = 1;
			while (i + run < staged && keyed.touched[i + run] == keyed.touched[i] + run) {
				run++;
			}
			// Bulk copies: write-combined memory is slow to write field by field.
			memcpy(dst, keyed.records.ptr() + uint64_t(keyed.touched[i]) * instance_size, uint64_t(run) * instance_size);
			RDG::RecordedBufferCopy copy;
			copy.source = staging.driver_id;
			copy.region.src_offset = offset + uint64_t(i) * instance_size;
			copy.region.dst_offset = uint64_t(keyed.touched[i]) * instance_size;
			copy.region.size = uint64_t(run) * instance_size;
			copies.push_back(copy);
			dst += uint64_t(run) * instance_size;
			i += run;
		}

		if (!acceleration_structure_batch.copies_recorded) {
			// The previous builds may still read the buffers the copies write.
			draw_graph.add_full_barrier();
			acceleration_structure_batch.copies_recorded = true;
		}
		draw_graph.add_buffer_update_untracked(keyed.buffer, copies);
	}

#ifdef DEV_ENABLED
	p_tlas->batch_blases.clear();
#endif
	r_build.instance_buffer = keyed.buffer;
	r_build.instance_offset = 0;
	r_build.instance_count = count;
	p_tlas->invalidated = false;
	keyed.valid = true;
	keyed.relocation_serial = acceleration_structure_compaction.relocation_serial;
	return OK;
}

bool RenderingDevice::_any_list_active() const {
	return draw_list.active || compute_list.active || raytracing_list.active;
}

// Replaces the shared scratch buffer with one doubled until it holds p_size bytes, capped at max_size unless p_size
// alone exceeds it. Builds recorded with the old one keep it until their frame is done.
Error RenderingDevice::_acceleration_structure_scratch_grow(uint64_t p_size) {
	constexpr uint64_t INITIAL_SIZE = 1000 * 1000;
	AccelerationStructureScratch &scratch = acceleration_structure_scratch;
	uint64_t size = MAX(scratch.size * 2, INITIAL_SIZE);
	while (size < p_size) {
		size *= 2;
	}
	size = MIN(size, scratch.max_size);
	if (size < p_size) {
		WARN_PRINT_ONCE(vformat("An acceleration structure build needs %d MB of scratch memory, more than rendering/rendering_device/acceleration_structure/max_scratch_buffer_size_mb. The scratch buffer was grown to fit.", (p_size + 999999) / 1000000));
		size = p_size;
	}
	return _acceleration_structure_scratch_reallocate(size);
}

// Replaces the shared scratch buffer with a p_size one. Builds recorded with the old one keep it until their frame is
// done.
Error RenderingDevice::_acceleration_structure_scratch_reallocate(uint64_t p_size) {
	AccelerationStructureScratch &scratch = acceleration_structure_scratch;
	if (scratch.buffer) {
		Buffer to_dispose;
		to_dispose.driver_id = scratch.buffer;
		DEV_ASSERT(scratch.size <= UINT32_MAX);
		to_dispose.size = scratch.size;
		frames[_dispose_frame()].buffers_to_dispose_of.push_back(to_dispose);
		scratch.buffer = RDD::BufferID();
		scratch.size = 0;
	}

	scratch.buffer = driver->buffer_create(p_size, RDD::BUFFER_USAGE_KEEP_RESIDENT_BIT | RDD::BUFFER_USAGE_STORAGE_BIT | RDD::BUFFER_USAGE_DEVICE_ADDRESS_BIT, RDD::MEMORY_ALLOCATION_TYPE_GPU, frames_drawn);
	ERR_FAIL_COND_V(!scratch.buffer, ERR_CANT_CREATE);
	scratch.size = p_size;
	scratch.used = 0;
	scratch.sizer.record_resize(OS::get_singleton()->get_ticks_msec());

	buffer_memory.add(p_size);

	return OK;
}

// Shrinks the shared scratch buffer when the batches of the last minute used only a fraction of it, so a load spike
// (a streamed cell, the first frames) doesn't hold up to max_scratch_buffer_size_mb for the session. Between batches.
void RenderingDevice::_acceleration_structure_scratch_trim() {
	AccelerationStructureScratch &scratch = acceleration_structure_scratch;
	if (!scratch.buffer) {
		return;
	}
	const uint64_t size = scratch.sizer.get_shrink_size(scratch.size, OS::get_singleton()->get_ticks_msec());
	if (size > 0) {
		_acceleration_structure_scratch_reallocate(size);
	}
}

// Places the scratch range of r_build in the shared scratch buffer and appends r_build to the batch.
Error RenderingDevice::_acceleration_structure_batch_push(RDG::RecordedAccelerationStructureBuild &r_build) {
	AccelerationStructureScratch &scratch = acceleration_structure_scratch;
	const uint64_t size = driver->acceleration_structure_get_scratch_size_bytes(r_build.acceleration_structure);
	bool barrier = acceleration_structure_batch.barrier_pending;
	uint64_t offset = barrier ? 0 : scratch.used;
	if (offset + size > scratch.size) {
		if (scratch.size < scratch.max_size || size > scratch.size) {
			// No build uses the new buffer yet, so it needs no barrier of its own.
			Error err = _acceleration_structure_scratch_grow(size);
			ERR_FAIL_COND_V(err != OK, err);
		} else {
			barrier = true;
			scratch.batch_rollovers++;
		}
		offset = 0;
	}

	r_build.barrier_before = barrier;
	r_build.scratch_buffer = scratch.buffer;
	r_build.scratch_offset = offset;
	scratch.used = offset + size;
	scratch.batch_peak = MAX(scratch.batch_peak, scratch.used);
	acceleration_structure_batch.barrier_pending = false;
	acceleration_structure_batch.builds.push_back(r_build);
	return OK;
}

Error RenderingDevice::_blas_batch_add(RID p_blas, bool p_refit) {
	AccelerationStructure *blas = acceleration_structure_owner.get_or_null(p_blas);
	ERR_FAIL_NULL_V_MSG(blas, ERR_INVALID_PARAMETER, "BLAS argument is not valid.");
	ERR_FAIL_COND_V(blas->type != RDD::ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL, ERR_INVALID_PARAMETER);
	// The builds of a batch run concurrently, so a second build of the same BLAS would race the first.
	ERR_FAIL_COND_V_MSG(blas->build_serial == acceleration_structure_build_serial, ERR_INVALID_PARAMETER, "BLAS appears more than once in the batch.");

	// A refit reads the previous build, which a BLAS that never built doesn't have.
	const bool refit = p_refit && !blas->invalidated;
	if (!refit) {
		_blas_restore_full_storage(blas);
	}
	RDG::RecordedAccelerationStructureBuild build;
	build.type = refit ? RDG::RecordedAccelerationStructureBuild::TYPE_BLAS_UPDATE : RDG::RecordedAccelerationStructureBuild::TYPE_BLAS_BUILD;
	build.acceleration_structure = blas->driver_id;
	Error err = _acceleration_structure_batch_push(build);
	ERR_FAIL_COND_V(err != OK, err);
	driver->acceleration_structure_debug_record_build(blas->driver_id, refit, frames_drawn);

	blas->invalidated = false;
	blas->build_serial = acceleration_structure_build_serial;
	if (!refit) {
		blas->topology_serial = blas->build_serial;
	}
	_blas_remove_tlas_dependencies(blas, p_blas);
	_ptlas_note_rebuilt(p_blas);
	if (blas->compactable && !refit) {
		acceleration_structure_compaction.backlog.push_back({ p_blas, blas->topology_serial });
	}
	return OK;
}

Error RenderingDevice::_tlas_batch_add(const TLASBuild &p_build) {
	AccelerationStructure *tlas = acceleration_structure_owner.get_or_null(p_build.tlas);
	ERR_FAIL_NULL_V_MSG(tlas, ERR_INVALID_PARAMETER, "TLAS argument is not valid.");

	RDG::RecordedAccelerationStructureBuild build;
	build.type = RDG::RecordedAccelerationStructureBuild::TYPE_TLAS_BUILD;
	build.acceleration_structure = tlas->driver_id;
	Error err = OK;
	const uint32_t extra = p_build.appended_records.is_valid() ? p_build.appended_count : 0;
	if (tlas->ptlas) {
		ERR_FAIL_COND_V_MSG(extra > 0 && p_build.appended_first != p_build.instances.size(), ERR_INVALID_PARAMETER, vformat("Partitioned TLAS records written on the GPU start at instance %d, but there are %d instances.", p_build.appended_first, p_build.instances.size()));
		bool skip = false;
		err = _ptlas_write(tlas, p_build.tlas, p_build.instances, p_build.changed, !p_build.keyed, p_build.origin, nullptr, build, skip, extra > 0 ? p_build.appended_records : RID(), extra);
		if (err == OK && skip) {
			tlas->build_serial = acceleration_structure_build_serial;
			tlas->relocation_serial = acceleration_structure_compaction.relocation_serial;
			return OK;
		}
	} else if (p_build.keyed) {
		err = _tlas_write_keyed(tlas, p_build.instances, p_build.changed, build, extra);
	} else {
		err = _tlas_validate_instances(tlas, p_build.instances);
		if (err == OK) {
			ERR_FAIL_COND_V_MSG(uint64_t(p_build.instances.size()) + extra > tlas->max_instance_count, ERR_INVALID_PARAMETER, "Exceeded the maximum amount of instances allowed in the TLAS.");
			err = _tlas_write_instances(tlas, p_build.tlas, p_build.instances, nullptr, build, extra);
		}
	}
	if (err == OK && extra > 0 && !tlas->ptlas) {
		err = _tlas_record_appended(p_build, build);
	}
	if (err == OK) {
		err = _acceleration_structure_batch_push(build);
	}
	if (err != OK) {
		tlas->invalidated = true;
		return err;
	}
	driver->acceleration_structure_debug_record_build(tlas->driver_id, false, frames_drawn);

	tlas->build_serial = acceleration_structure_build_serial;
	tlas->relocation_serial = acceleration_structure_compaction.relocation_serial;
	return OK;
}

// Copies the records p_build appends after the ones just written for it into r_build's instance buffer, and counts them.
Error RenderingDevice::_tlas_record_appended(const TLASBuild &p_build, RDG::RecordedAccelerationStructureBuild &r_build) {
	const String api = get_device_api_name();
	ERR_FAIL_COND_V_MSG(api != "Vulkan" && api != "D3D12", ERR_UNAVAILABLE, "TLAS records written on the GPU need Vulkan or D3D12.");
	Buffer *source = _get_buffer_from_owner(p_build.appended_records);
	ERR_FAIL_NULL_V_MSG(source, ERR_INVALID_PARAMETER, "TLAS appended records buffer is not valid.");
	const uint32_t instance_size = driver->api_trait_get(RDD::API_TRAIT_ACCELERATION_STRUCTURE_INSTANCE_SIZE);
	ERR_FAIL_COND_V_MSG(uint64_t(p_build.appended_count) * instance_size > source->size, ERR_INVALID_PARAMETER, "TLAS appended records buffer is smaller than its records.");
	ERR_FAIL_COND_V_MSG(r_build.instance_count != p_build.appended_first, ERR_INVALID_PARAMETER, vformat("TLAS appended records start at %d, but %d instances got a record.", p_build.appended_first, r_build.instance_count));

	thread_local LocalVector<RDG::RecordedBufferCopy> copies;
	copies.clear();
	RDG::RecordedBufferCopy copy;
	copy.source = source->driver_id;
	copy.region.src_offset = 0;
	copy.region.dst_offset = r_build.instance_offset + uint64_t(r_build.instance_count) * instance_size;
	copy.region.size = uint64_t(p_build.appended_count) * instance_size;
	copies.push_back(copy);
	// After the commands that wrote them, and after the keyed records' own staging copies.
	draw_graph.add_full_barrier();
	acceleration_structure_batch.copies_recorded = true;
	draw_graph.add_buffer_update_untracked(r_build.instance_buffer, copies);
	r_build.instance_count += p_build.appended_count;
	return OK;
}

uint32_t RenderingDevice::acceleration_structure_get_instance_size() const {
	return driver->api_trait_get(RDD::API_TRAIT_ACCELERATION_STRUCTURE_INSTANCE_SIZE);
}

uint64_t RenderingDevice::acceleration_structure_get_memory_size(RID p_acceleration_structure) {
	const AccelerationStructure *as = acceleration_structure_owner.get_or_null(p_acceleration_structure);
	return as ? driver->acceleration_structure_get_size_bytes(as->driver_id) : 0;
}

Error RenderingDevice::acceleration_structure_instance_encode(const AccelerationStructureInstance &p_instance, uint8_t *r_record) {
	ERR_RENDER_THREAD_GUARD_V(ERR_UNAVAILABLE);
	ERR_FAIL_NULL_V(r_record, ERR_INVALID_PARAMETER);
	ERR_FAIL_COND_V_MSG(!p_instance.hit_sbt_range, ERR_INVALID_PARAMETER, "Instance has an invalid hit shader binding table range.");
	const AccelerationStructure *blas = acceleration_structure_owner.get_or_null(p_instance.blas);
	ERR_FAIL_NULL_V_MSG(blas, ERR_INVALID_PARAMETER, "Instance references a BLAS that is not valid.");
	ERR_FAIL_COND_V(blas->type != RDD::ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL, ERR_INVALID_PARAMETER);
	RDD::AccelerationStructureInstance rdd_instance;
	rdd_instance.transform = p_instance.transform;
	rdd_instance.id = p_instance.id;
	rdd_instance.mask = p_instance.mask;
	rdd_instance.hit_sbt_offset = _decode_hit_sbt_range_offset(p_instance.hit_sbt_range);
	rdd_instance.flags = p_instance.flags;
	rdd_instance.blas = blas->driver_id;
	if (_ptlas_enabled()) {
		// A write record in the global partition; the GPU writer sets the instance index.
		driver->ptlas_encode_write(r_record, rdd_instance, 0, RDD::PTLAS_GLOBAL_PARTITION);
	} else {
		driver->acceleration_structure_instance_write(r_record, rdd_instance);
	}
	return OK;
}

uint64_t RenderingDevice::acceleration_structure_get_relocation_serial() const {
	return acceleration_structure_compaction.relocation_serial;
}

// Records BLAS builds, BLAS refits and then TLAS builds as one untracked command, behind a full barrier: the builds wait
// for every command recorded before them. Nothing tracks what they build, so the caller orders the commands using it
// with untracked_barrier(). The structures don't reference each other either, so rebuilding a BLAS doesn't invalidate
// the TLASes built from it: they must be rebuilt before they are used again. A refit of a BLAS that was never built is
// recorded as a build, and a BLAS may appear only once. Scratch memory comes from one shared buffer that doubles when
// full, up to rendering/rendering_device/acceleration_structure/max_scratch_buffer_size_mb or the size of the largest
// single build. A structure that can't be built is skipped and left unbuilt; the first error is returned.
Error RenderingDevice::acceleration_structure_build_batch(Span<RID> p_blas_builds, Span<RID> p_blas_refits, Span<TLASBuild> p_tlas_builds, bool p_async_compute) {
	ERR_RENDER_THREAD_GUARD_V(ERR_UNAVAILABLE);
	ERR_FAIL_COND_V_MSG(_any_list_active(), ERR_INVALID_PARAMETER, ACCELERATION_STRUCTURE_BUILD_IN_LIST_ERROR);

	acceleration_structure_build_serial++;
	acceleration_structure_batch.builds.clear();
	acceleration_structure_batch.barrier_pending = false;
	acceleration_structure_batch.copies_recorded = false;
	acceleration_structure_scratch.used = 0;
	acceleration_structure_scratch.batch_peak = 0;
	acceleration_structure_scratch.batch_rollovers = 0;

	Error first_err = OK;
	const auto keep_first_error = [&first_err](Error p_err) {
		first_err = first_err != OK ? first_err : p_err;
	};
	// First, so that this batch's TLASes take the compacted storage.
	_acceleration_structure_compaction_record_copies(p_blas_builds);
	for (const RID &blas : p_blas_builds) {
		keep_first_error(_blas_batch_add(blas, false));
	}
	for (const RID &blas : p_blas_refits) {
		keep_first_error(_blas_batch_add(blas, true));
	}
	// The TLAS builds read the BLASes built before them.
	acceleration_structure_batch.barrier_pending = !acceleration_structure_batch.builds.is_empty();
	for (const TLASBuild &build : p_tlas_builds) {
		keep_first_error(_tlas_batch_add(build));
	}
	_acceleration_structure_compaction_record_queries();

	if (!acceleration_structure_batch.builds.is_empty()) {
		// Also covers the scratch memory and structures still used by earlier batches.
		draw_graph.add_full_barrier();
		_acceleration_structure_batch_divide();
		draw_graph.add_acceleration_structure_build_batch(acceleration_structure_batch.builds, p_async_compute, acceleration_structure_batch.piece_starts);
	}
	acceleration_structure_scratch.sizer.record_peak(acceleration_structure_scratch.batch_peak, OS::get_singleton()->get_ticks_msec());
	return first_err;
}

// Divides a large batch into pieces the graph submits one by one. Windows resets a GPU whose current submission doesn't end
// within about 2 s of being asked to yield, and a camera cut can bring enough builds for that once video memory runs short.
// The scratch memory of a build stands for its work.
void RenderingDevice::_acceleration_structure_batch_divide() {
	LocalVector<uint32_t> &piece_starts = acceleration_structure_batch.piece_starts;
	piece_starts.clear();
	// RD_AS_SUBMISSION_SCRATCH_KB overrides the setting, in kilobytes: the test scenes' batches are far below a megabyte.
	static const uint64_t env_size = uint64_t(MAX(int64_t(0), OS::get_singleton()->get_environment("RD_AS_SUBMISSION_SCRATCH_KB").to_int())) * 1000;
	const uint64_t piece_size = env_size > 0 ? env_size : uint64_t(MAX(0, int(GLOBAL_GET_CACHED(int, "rendering/rendering_device/acceleration_structure/submission_scratch_size_mb")))) * 1000 * 1000;
	if (piece_size == 0) {
		return;
	}
	const LocalVector<RDG::RecordedAccelerationStructureBuild> &builds = acceleration_structure_batch.builds;
	const auto work_of = [&](const RDG::RecordedAccelerationStructureBuild &p_build) -> uint64_t {
		switch (p_build.type) {
			case RDG::RecordedAccelerationStructureBuild::TYPE_BLAS_BUILD:
			case RDG::RecordedAccelerationStructureBuild::TYPE_BLAS_UPDATE:
			case RDG::RecordedAccelerationStructureBuild::TYPE_TLAS_BUILD:
				return driver->acceleration_structure_get_scratch_size_bytes(p_build.acceleration_structure);
			default:
				return 0;
		}
	};
	uint64_t total = 0;
	for (const RDG::RecordedAccelerationStructureBuild &build : builds) {
		total += work_of(build);
	}
	if (total <= piece_size) {
		return;
	}
	// Each piece aims at an even share of what is left, so that what doesn't fit in one doesn't pile up in the last.
	uint64_t left = total;
	uint64_t target = MAX(piece_size, Math::division_round_up(left, uint64_t(ACCELERATION_STRUCTURE_BATCH_PIECES_MAX)));
	uint64_t piece = 0;
	for (uint32_t i = 0; i < builds.size(); i++) {
		const uint64_t work = work_of(builds[i]);
		// A build larger than a piece gets one of its own.
		if (piece > 0 && work > 0 && piece + work > target && piece_starts.size() + 1 < ACCELERATION_STRUCTURE_BATCH_PIECES_MAX) {
			piece_starts.push_back(i);
			left -= piece;
			target = MAX(piece_size, Math::division_round_up(left, uint64_t(ACCELERATION_STRUCTURE_BATCH_PIECES_MAX - piece_starts.size())));
			piece = 0;
		}
		piece += work;
	}
	if (!piece_starts.is_empty()) {
		print_verbose(vformat("Acceleration structure builds: %d in %d submissions, %.1f MB of scratch.", builds.size(), piece_starts.size() + 1, total / 1000000.0));
	}
}

RenderingDevice::AccelerationStructureScratchUsage RenderingDevice::acceleration_structure_get_scratch_usage() const {
	return { acceleration_structure_scratch.batch_peak, acceleration_structure_scratch.size, acceleration_structure_scratch.batch_rollovers };
}

RenderingDevice::AccelerationStructureCompactionStats RenderingDevice::acceleration_structure_get_compaction_stats() const {
	AccelerationStructureCompactionStats stats = acceleration_structure_compaction.stats;
	stats.pending = acceleration_structure_compaction.backlog.size() + acceleration_structure_compaction.pending.size();
	for (const Frame &f : frames) {
		stats.pending += f.compaction_queries.size();
	}
	stats.retired = acceleration_structure_compaction.retired.size();
	return stats;
}

// A fresh build doesn't fit in compacted storage: the BLAS goes back to storage of its full build size, and is compacted
// again after this build.
void RenderingDevice::_blas_restore_full_storage(AccelerationStructure *p_blas) {
	if (!p_blas->compacted) {
		return;
	}
	const RDD::AccelerationStructureID old_storage = driver->blas_restore_full_storage(p_blas->driver_id);
	if (!old_storage) {
		return;
	}
	p_blas->compacted = false;
	AccelerationStructureCompaction &compaction = acceleration_structure_compaction;
	compaction.relocation_serial++;
	compaction.retired.push_back({ old_storage, compaction.relocation_serial });
}

// Records the compacting copies whose sizes came back, each into storage of that size, and moves the BLASes into it.
void RenderingDevice::_acceleration_structure_compaction_record_copies(Span<RID> p_blas_builds) {
	AccelerationStructureCompaction &compaction = acceleration_structure_compaction;
	if (compaction.pending.is_empty()) {
		return;
	}

	uint32_t copies = 0;
	uint32_t kept = 0;
	for (uint32_t i = 0; i < compaction.pending.size(); i++) {
		const AccelerationStructureCompaction::Pending pending = compaction.pending[i];
		if (copies >= AccelerationStructureCompaction::COPIES_PER_BATCH) {
			compaction.pending[kept++] = pending;
			continue;
		}
		AccelerationStructure *blas = acceleration_structure_owner.get_or_null(pending.blas);
		// Freed, or built again since its size was asked: the newer build has its own query. Refits since keep the size.
		if (blas == nullptr || blas->compacted || blas->invalidated || blas->topology_serial != pending.build_serial) {
			continue;
		}
		// Built again in this batch: the same.
		bool rebuilt = false;
		for (const RID &rid : p_blas_builds) {
			if (rid == pending.blas) {
				rebuilt = true;
				break;
			}
		}
		const uint64_t before = driver->acceleration_structure_get_size_bytes(blas->driver_id);
		if (rebuilt || pending.size == 0 || pending.size > before || (pending.size == before && !compaction.move_all)) {
			continue;
		}
		const RDD::AccelerationStructureID old_storage = driver->blas_compact_relocate(blas->driver_id, pending.size);
		if (!old_storage) {
			continue;
		}
		if (copies == 0) {
			compaction.relocation_serial++;
		}
		RDG::RecordedAccelerationStructureBuild copy;
		copy.type = RDG::RecordedAccelerationStructureBuild::TYPE_BLAS_COMPACT_COPY;
		copy.source = old_storage;
		copy.acceleration_structure = blas->driver_id;
		acceleration_structure_batch.builds.push_back(copy);
		driver->acceleration_structure_debug_record_build(blas->driver_id, false, frames_drawn);

		blas->compacted = true;
		blas->compacted_frame = frames_drawn;
		compaction.retired.push_back({ old_storage, compaction.relocation_serial });
		compaction.stats.compacted++;
		compaction.stats.bytes_before += before;
		compaction.stats.bytes_after += pending.size;
		copies++;
	}
	compaction.pending.resize(kept);
	if (copies > 0) {
		print_verbose(vformat("BLAS compaction: %d structures moved (%d in all, %.1f MB to %.1f MB).", copies, compaction.stats.compacted, double(compaction.stats.bytes_before) / 1e6, double(compaction.stats.bytes_after) / 1e6));
		// The builds and TLAS builds after them read or write other structures, but the TLASes reference the copies.
		acceleration_structure_batch.barrier_pending = true;
	}
}

// Asks for the compacted sizes of the BLASes built so far, behind a barrier so their builds are done.
void RenderingDevice::_acceleration_structure_compaction_record_queries() {
	AccelerationStructureCompaction &compaction = acceleration_structure_compaction;
	if (compaction.backlog.is_empty()) {
		return;
	}
	print_verbose(vformat("BLAS compaction: asking %d sizes.", compaction.backlog.size()));
	Frame &f = frames[frame];
	const uint32_t first = f.compaction_queries.size();
	uint32_t count = 0;
	uint32_t taken = 0;
	for (; taken < compaction.backlog.size() && first + count < AccelerationStructureCompaction::QUERIES_PER_FRAME; taken++) {
		const AccelerationStructureCompaction::Query query = compaction.backlog[taken];
		const AccelerationStructure *blas = acceleration_structure_owner.get_or_null(query.blas);
		if (blas == nullptr || blas->compacted || blas->invalidated || blas->topology_serial != query.build_serial) {
			continue;
		}
		if (count == 0) {
			RDG::RecordedAccelerationStructureBuild reset;
			reset.type = RDG::RecordedAccelerationStructureBuild::TYPE_SIZE_QUERY_RESET;
			reset.query_pool = f.compaction_query_pool;
			reset.query_index = first;
			acceleration_structure_batch.builds.push_back(reset);
		}
		RDG::RecordedAccelerationStructureBuild write;
		write.type = RDG::RecordedAccelerationStructureBuild::TYPE_COMPACTED_SIZE_QUERY;
		write.barrier_before = count == 0;
		write.acceleration_structure = blas->driver_id;
		write.query_pool = f.compaction_query_pool;
		write.query_index = first + count;
		acceleration_structure_batch.builds.push_back(write);
		f.compaction_queries.push_back(query);
		count++;
	}
	if (count > 0) {
		// The reset covers this batch's queries.
		for (int64_t i = int64_t(acceleration_structure_batch.builds.size()) - 1; i >= 0; i--) {
			RDG::RecordedAccelerationStructureBuild &entry = acceleration_structure_batch.builds[i];
			if (entry.type == RDG::RecordedAccelerationStructureBuild::TYPE_SIZE_QUERY_RESET && entry.query_index == first) {
				entry.instance_count = count;
				break;
			}
		}
	}
	// What didn't fit waits for the next batch.
	uint32_t kept = 0;
	for (uint32_t i = taken; i < compaction.backlog.size(); i++) {
		compaction.backlog[kept++] = compaction.backlog[i];
	}
	compaction.backlog.resize(kept);
}

// The frame is done: reads its compacted sizes, and frees old storage no TLAS points at any more.
void RenderingDevice::_acceleration_structure_compaction_begin_frame() {
	AccelerationStructureCompaction &compaction = acceleration_structure_compaction;
	if (!compaction.enabled) {
		return;
	}
	Frame &f = frames[frame];
	if (!f.compaction_queries.is_empty()) {
		thread_local LocalVector<uint64_t> sizes;
		sizes.resize(f.compaction_queries.size());
		driver->acceleration_structure_size_query_pool_get_results(f.compaction_query_pool, f.compaction_queries.size(), sizes.ptr());
		uint64_t asked = 0;
		uint64_t current = 0;
		for (uint32_t i = 0; i < f.compaction_queries.size(); i++) {
			compaction.pending.push_back({ f.compaction_queries[i].blas, f.compaction_queries[i].build_serial, sizes[i] });
			asked += sizes[i];
			const AccelerationStructure *blas = acceleration_structure_owner.get_or_null(f.compaction_queries[i].blas);
			current += blas ? driver->acceleration_structure_get_size_bytes(blas->driver_id) : 0;
		}
		print_verbose(vformat("BLAS compaction: %d sizes back, %.2f MB compacted of %.2f MB.", f.compaction_queries.size(), double(asked) / 1e6, double(current) / 1e6));
		f.compaction_queries.clear();
	}

	if (compaction.retired.is_empty()) {
		return;
	}
	uint64_t caught_up = compaction.relocation_serial;
	for (const RID &rid : compaction.tlases) {
		const AccelerationStructure *tlas = acceleration_structure_owner.get_or_null(rid);
		if (tlas != nullptr) {
			caught_up = MIN(caught_up, tlas->relocation_serial);
		}
	}
	uint32_t kept = 0;
	for (uint32_t i = 0; i < compaction.retired.size(); i++) {
		const AccelerationStructureCompaction::Retired retired = compaction.retired[i];
		if (retired.relocation_serial <= caught_up) {
			// Freed once this frame is done again, after every command recorded so far.
			AccelerationStructure storage;
			storage.type = RDD::ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL;
			storage.driver_id = retired.storage;
			f.acceleration_structures_to_dispose_of.push_back(storage);
		} else {
			compaction.retired[kept++] = retired;
		}
	}
	compaction.retired.resize(kept);
}

void RenderingDevice::untracked_barrier() {
	ERR_RENDER_THREAD_GUARD();
	ERR_FAIL_COND_MSG(_any_list_active(), "Barriers can't be recorded while a draw, compute or raytracing list is being created.");

	draw_graph.add_full_barrier();
}

#ifdef DEV_ENABLED
void RenderingDevice::tlas_get_stale_blases(RID p_tlas, LocalVector<RID> &r_stale) {
	ERR_RENDER_THREAD_GUARD();

	const AccelerationStructure *tlas = acceleration_structure_owner.get_or_null(p_tlas);
	ERR_FAIL_NULL(tlas);
	for (const RID &blas_id : tlas->batch_blases) {
		const AccelerationStructure *blas = acceleration_structure_owner.get_or_null(blas_id);
		if (blas == nullptr || blas->build_serial > tlas->build_serial) {
			r_stale.push_back(blas_id);
		}
	}
}
#endif

/**********************************/
/**** HIT SHADER BINDING TABLE ****/
/**********************************/

RDD::BufferID RenderingDevice::_hit_sbt_buffer_create(uint32_t p_buffer_size) {
	RDD::BufferID buffer = driver->buffer_create(p_buffer_size, RDD::BUFFER_USAGE_TRANSFER_TO_BIT | RDD::BUFFER_USAGE_DEVICE_ADDRESS_BIT | RDD::BUFFER_USAGE_SHADER_BINDING_TABLE_BIT, RDD::MEMORY_ALLOCATION_TYPE_GPU, frames_drawn);
	if (buffer) {
		buffer_memory.add(p_buffer_size);
	}

	return buffer;
}

Error RenderingDevice::_hit_sbt_buffer_update(HitShaderBindingTable *p_hit_sbt, RID p_hit_sbt_id, RDD::ShaderBindingTable &r_sbt, RDD::ShaderBindingTable &r_callable_sbt) {
	uint32_t shader_group_handle_size = driver->api_trait_get(RDD::API_TRAIT_SHADER_GROUP_HANDLE_SIZE);
	uint32_t shader_group_handle_alignment = driver->api_trait_get(RDD::API_TRAIT_SHADER_GROUP_HANDLE_ALIGNMENT);
	uint32_t shader_group_stride = STEPIFY(shader_group_handle_size, shader_group_handle_alignment);

	uint32_t buffer_size = p_hit_sbt->hit_group_indices.size() * shader_group_stride;

	if (p_hit_sbt->size != buffer_size) {
		RDD::BufferID buffer = _hit_sbt_buffer_create(buffer_size);
		ERR_FAIL_COND_V(!buffer, ERR_CANT_CREATE);

		RDG::resource_tracker_free(p_hit_sbt->draw_tracker);
		frames[_dispose_frame()].buffers_to_dispose_of.push_back(*p_hit_sbt);

		p_hit_sbt->driver_id = buffer;
		p_hit_sbt->size = buffer_size;
		p_hit_sbt->draw_tracker = RDG::resource_tracker_create();
		p_hit_sbt->draw_tracker->buffer_driver_id = buffer;

		_hit_sbt_add_dirty_range(p_hit_sbt, 0, p_hit_sbt->used_hit_group_count);
	}

	const bool has_callables = !p_hit_sbt->hit_group_callable_groups.is_empty();
	if (has_callables && p_hit_sbt->callable_buffer.size != buffer_size) {
		RDD::BufferID buffer = _hit_sbt_buffer_create(buffer_size);
		ERR_FAIL_COND_V(!buffer, ERR_CANT_CREATE);
		if (p_hit_sbt->callable_buffer.driver_id) {
			RDG::resource_tracker_free(p_hit_sbt->callable_buffer.draw_tracker);
			frames[_dispose_frame()].buffers_to_dispose_of.push_back(p_hit_sbt->callable_buffer);
		}
		p_hit_sbt->callable_buffer.driver_id = buffer;
		p_hit_sbt->callable_buffer.size = buffer_size;
		p_hit_sbt->callable_buffer.usage = RDD::BUFFER_USAGE_TRANSFER_TO_BIT | RDD::BUFFER_USAGE_DEVICE_ADDRESS_BIT | RDD::BUFFER_USAGE_SHADER_BINDING_TABLE_BIT;
		p_hit_sbt->callable_buffer.draw_tracker = RDG::resource_tracker_create();
		p_hit_sbt->callable_buffer.draw_tracker->buffer_driver_id = buffer;
		_hit_sbt_add_dirty_range(p_hit_sbt, 0, p_hit_sbt->used_hit_group_count);
	}

	if (p_hit_sbt->first_dirty_index != UINT32_MAX) {
		uint32_t count = p_hit_sbt->last_dirty_index - p_hit_sbt->first_dirty_index;
		uint32_t offset = shader_group_stride * p_hit_sbt->first_dirty_index;
		uint32_t size = shader_group_stride * count;

		thread_local LocalVector<uint8_t> data;
		data.resize(size);

		bool success = driver->raytracing_pipeline_get_shader_group_handles(
				p_hit_sbt->raytracing_pipeline,
				p_hit_sbt->index_offset,
				VectorView<uint32_t>(p_hit_sbt->hit_group_indices.ptr() + p_hit_sbt->first_dirty_index, count),
				data.ptr(),
				shader_group_stride);
		ERR_FAIL_COND_V(!success, ERR_CANT_CREATE);

		Error err = _buffer_update(p_hit_sbt, p_hit_sbt_id, offset, size, data.ptr());
		ERR_FAIL_COND_V(err != OK, err);

		if (has_callables) {
			// Record i: the callable of hit record i's hit group, or zeros (never called) where it has none.
			memset(data.ptr(), 0, size);
			const uint32_t callable_group_count = p_hit_sbt->hit_group_callable_groups.size();
			for (uint32_t i = 0; i < count; i++) {
				const uint32_t hit_group = p_hit_sbt->hit_group_indices[p_hit_sbt->first_dirty_index + i];
				const uint32_t group = hit_group < callable_group_count ? p_hit_sbt->hit_group_callable_groups[hit_group] : UINT32_MAX;
				if (group == UINT32_MAX) {
					continue;
				}
				success = driver->raytracing_pipeline_get_shader_group_handles(p_hit_sbt->raytracing_pipeline, group, VectorView<uint32_t>(0u), data.ptr() + i * shader_group_stride, shader_group_stride);
				ERR_FAIL_COND_V(!success, ERR_CANT_CREATE);
			}
			err = _buffer_update(&p_hit_sbt->callable_buffer, p_hit_sbt_id, offset, size, data.ptr());
			ERR_FAIL_COND_V(err != OK, err);
		}

		p_hit_sbt->first_dirty_index = UINT32_MAX;
		p_hit_sbt->last_dirty_index = 0;
	}

	r_sbt.buffer = p_hit_sbt->driver_id;
	r_sbt.offset = 0;
	r_sbt.stride = shader_group_stride;
	r_sbt.size = buffer_size;

	r_callable_sbt = RDD::ShaderBindingTable();
	if (has_callables) {
		r_callable_sbt.buffer = p_hit_sbt->callable_buffer.driver_id;
		r_callable_sbt.stride = shader_group_stride;
		r_callable_sbt.size = buffer_size;
	}

	return OK;
}

void RenderingDevice::_hit_sbt_add_dirty_range(HitShaderBindingTable *p_hit_sbt, uint32_t p_offset, uint32_t p_count) {
	p_hit_sbt->first_dirty_index = MIN(p_hit_sbt->first_dirty_index, p_offset);
	p_hit_sbt->last_dirty_index = MAX(p_hit_sbt->last_dirty_index, p_offset + p_count);
}

RID RenderingDevice::hit_sbt_create(RID p_raytracing_pipeline, uint32_t p_initial_hit_group_capacity) {
	ERR_FAIL_COND_V_MSG(!has_feature(SUPPORTS_RAYTRACING_PIPELINE) && !has_feature(SUPPORTS_RAY_QUERY), RID(), "The current rendering device has neither raytracing pipeline nor ray query support.");

	RaytracingPipeline *raytracing_pipeline = raytracing_pipeline_owner.get_or_null(p_raytracing_pipeline);
	ERR_FAIL_NULL_V(raytracing_pipeline, RID());
	ERR_FAIL_COND_V(p_initial_hit_group_capacity == 0, RID());

	uint32_t shader_group_size = driver->api_trait_get(RDD::API_TRAIT_SHADER_GROUP_HANDLE_SIZE);

	HitShaderBindingTable hit_sbt;
	hit_sbt.size = p_initial_hit_group_capacity * shader_group_size;
	hit_sbt.driver_id = _hit_sbt_buffer_create(hit_sbt.size);
	ERR_FAIL_COND_V(!hit_sbt.driver_id, RID());

	hit_sbt.draw_tracker = RDG::resource_tracker_create();
	hit_sbt.draw_tracker->buffer_driver_id = hit_sbt.driver_id;

	hit_sbt.raytracing_pipeline_id = p_raytracing_pipeline;
	hit_sbt.raytracing_pipeline = raytracing_pipeline->driver_id;
	hit_sbt.index_offset = raytracing_pipeline->raygen_shader_count + raytracing_pipeline->miss_shader_count;
	hit_sbt.raytracing_pipeline_hit_group_count = raytracing_pipeline->hit_group_count;
	hit_sbt.hit_group_callable_groups = raytracing_pipeline->hit_group_callable_groups;
	hit_sbt.hit_group_indices.resize_initialized(p_initial_hit_group_capacity);

	RID id = hit_sbt_owner.make_rid(hit_sbt);
#ifdef DEV_ENABLED
	set_resource_name(id, "RID:" + itos(id.get_id()));
#endif
	_add_dependency(id, p_raytracing_pipeline);

	return id;
}

Error RenderingDevice::hit_sbt_set_pipeline(RID p_hit_sbt, RID p_raytracing_pipeline) {
	ERR_RENDER_THREAD_GUARD_V(ERR_UNAVAILABLE);

	HitShaderBindingTable *hit_sbt = hit_sbt_owner.get_or_null(p_hit_sbt);
	ERR_FAIL_NULL_V(hit_sbt, ERR_INVALID_PARAMETER);

	if (hit_sbt->raytracing_pipeline_id != p_raytracing_pipeline) {
		RaytracingPipeline *raytracing_pipeline = raytracing_pipeline_owner.get_or_null(p_raytracing_pipeline);
		ERR_FAIL_NULL_V(raytracing_pipeline, ERR_INVALID_PARAMETER);
		ERR_FAIL_COND_V_MSG(raytracing_pipeline->hit_group_count < hit_sbt->raytracing_pipeline_hit_group_count, ERR_INVALID_PARAMETER, "The new pipeline must be a superset of the existing pipeline.");

		_remove_dependency(p_hit_sbt, hit_sbt->raytracing_pipeline_id);

		hit_sbt->raytracing_pipeline_id = p_raytracing_pipeline;
		hit_sbt->raytracing_pipeline = raytracing_pipeline->driver_id;
		hit_sbt->index_offset = raytracing_pipeline->raygen_shader_count + raytracing_pipeline->miss_shader_count;
		hit_sbt->raytracing_pipeline_hit_group_count = raytracing_pipeline->hit_group_count;
		hit_sbt->hit_group_callable_groups = raytracing_pipeline->hit_group_callable_groups;

		_add_dependency(p_hit_sbt, p_raytracing_pipeline);

		_hit_sbt_add_dirty_range(hit_sbt, 0, hit_sbt->used_hit_group_count);
	}

	return OK;
}

RD::HitShaderBindingTableRange RenderingDevice::hit_sbt_range_alloc(RID p_hit_sbt, uint32_t p_hit_group_count) {
	ERR_RENDER_THREAD_GUARD_V(ERR_UNAVAILABLE);

	HitShaderBindingTable *hit_sbt = hit_sbt_owner.get_or_null(p_hit_sbt);
	ERR_FAIL_NULL_V(hit_sbt, RD::HitShaderBindingTableRange());
	ERR_FAIL_COND_V(p_hit_group_count == 0, RD::HitShaderBindingTableRange());

	uint32_t offset;

	HitShaderBindingTable::FreeList::Element *free_list_elem = hit_sbt->free_list.lower_bound(p_hit_group_count);
	if (free_list_elem) {
		uint32_t free_count = free_list_elem->key();
		RBSet<uint32_t> &free_offsets = free_list_elem->value();
		RBSet<uint32_t>::Element *free_offset_elem = free_offsets.front();
		DEV_ASSERT(free_offset_elem);

		offset = free_offset_elem->get();

		free_offsets.erase(free_offset_elem);
		if (free_offsets.is_empty()) {
			hit_sbt->free_list.erase(free_list_elem);
		}
		hit_sbt->reverse_free_list.erase(offset);

		uint32_t remaining = free_count - p_hit_group_count;
		if (remaining > 0) {
			uint32_t new_offset = offset + p_hit_group_count;
			hit_sbt->free_list[remaining].insert(new_offset);
			hit_sbt->reverse_free_list[new_offset] = remaining;
		}
	} else {
		offset = hit_sbt->used_hit_group_count;
		hit_sbt->used_hit_group_count += p_hit_group_count;

		if (hit_sbt->hit_group_indices.size() < hit_sbt->used_hit_group_count) {
			hit_sbt->hit_group_indices.resize_initialized(MAX(hit_sbt->hit_group_indices.size() * 2, hit_sbt->used_hit_group_count));
		}
	}

	_hit_sbt_add_dirty_range(hit_sbt, offset, p_hit_group_count);

	return _encode_hit_sbt_range(offset, p_hit_group_count);
}

Error RenderingDevice::hit_sbt_range_free(RID p_hit_sbt, HitShaderBindingTableRange p_range) {
	ERR_RENDER_THREAD_GUARD_V(ERR_UNAVAILABLE);

	HitShaderBindingTable *hit_sbt = hit_sbt_owner.get_or_null(p_hit_sbt);
	ERR_FAIL_NULL_V(hit_sbt, ERR_INVALID_PARAMETER);
	ERR_FAIL_COND_V(!p_range, ERR_INVALID_PARAMETER);

	uint32_t offset = _decode_hit_sbt_range_offset(p_range);
	uint32_t count = _decode_hit_sbt_range_count(p_range);

	ERR_FAIL_COND_V((offset + count) > hit_sbt->used_hit_group_count, ERR_INVALID_PARAMETER);

	HitShaderBindingTable::ReverseFreeList::Element *next_reverse_free_list_elem = hit_sbt->reverse_free_list.lower_bound(offset);
	if (next_reverse_free_list_elem) {
		HitShaderBindingTable::ReverseFreeList::Element *prev_reverse_free_list_elem = next_reverse_free_list_elem->prev();
		if (prev_reverse_free_list_elem) {
			uint32_t prev_free_offset = prev_reverse_free_list_elem->key();
			uint32_t prev_free_count = prev_reverse_free_list_elem->value();

			if ((prev_free_offset + prev_free_count) == offset) {
				offset = prev_free_offset;
				count += prev_free_count;

				HitShaderBindingTable::FreeList::Element *prev_free_list_elem = hit_sbt->free_list.find(prev_free_count);
				DEV_ASSERT(prev_free_list_elem);

				prev_free_list_elem->value().erase(prev_free_offset);
				if (prev_free_list_elem->value().is_empty()) {
					hit_sbt->free_list.erase(prev_free_list_elem);
				}

				hit_sbt->reverse_free_list.erase(prev_reverse_free_list_elem);
			}
		}

		uint32_t next_free_offset = next_reverse_free_list_elem->key();
		uint32_t next_free_count = next_reverse_free_list_elem->value();

		if ((offset + count) == next_free_offset) {
			count += next_free_count;

			HitShaderBindingTable::FreeList::Element *next_free_list_elem = hit_sbt->free_list.find(next_free_count);
			DEV_ASSERT(next_free_list_elem);

			next_free_list_elem->value().erase(next_free_offset);
			if (next_free_list_elem->value().is_empty()) {
				hit_sbt->free_list.erase(next_free_list_elem);
			}

			hit_sbt->reverse_free_list.erase(next_reverse_free_list_elem);
		}
	}

	if ((offset + count) == hit_sbt->used_hit_group_count) {
		hit_sbt->used_hit_group_count = offset;
	} else {
		hit_sbt->free_list[count].insert(offset);
		hit_sbt->reverse_free_list[offset] = count;
	}

	return OK;
}

Error RenderingDevice::hit_sbt_range_update(RID p_hit_sbt, HitShaderBindingTableRange p_range, uint32_t p_offset, Span<uint32_t> p_hit_group_indices) {
	ERR_RENDER_THREAD_GUARD_V(ERR_UNAVAILABLE);

	HitShaderBindingTable *hit_sbt = hit_sbt_owner.get_or_null(p_hit_sbt);
	ERR_FAIL_NULL_V(hit_sbt, ERR_INVALID_PARAMETER);
	ERR_FAIL_COND_V(!p_range, ERR_INVALID_PARAMETER);

	uint32_t offset = _decode_hit_sbt_range_offset(p_range);
	uint32_t count = _decode_hit_sbt_range_count(p_range);

	ERR_FAIL_COND_V((offset + count) > hit_sbt->used_hit_group_count, ERR_INVALID_PARAMETER);
	ERR_FAIL_COND_V((p_offset + p_hit_group_indices.size()) > count, ERR_INVALID_PARAMETER);

#ifdef DEBUG_ENABLED
	for (uint32_t i = 0; i < p_hit_group_indices.size(); i++) {
		ERR_FAIL_COND_V(p_hit_group_indices[i] >= hit_sbt->raytracing_pipeline_hit_group_count, ERR_INVALID_PARAMETER);
	}
#endif

	memcpy(hit_sbt->hit_group_indices.ptrw() + (offset + p_offset), p_hit_group_indices.ptr(), sizeof(uint32_t) * p_hit_group_indices.size());

	_hit_sbt_add_dirty_range(hit_sbt, offset + p_offset, p_hit_group_indices.size());

	return OK;
}

/***************************/
/**** BUFFER MANAGEMENT ****/
/***************************/

RenderingDevice::Buffer *RenderingDevice::_get_buffer_from_owner(RID p_buffer) {
	// Asked thousands of times a frame, mostly of storage buffers: one lookup an owner, theirs first.
	if (Buffer *buffer = storage_buffer_owner.get_or_null(p_buffer)) {
		return buffer;
	}
	if (Buffer *buffer = vertex_buffer_owner.get_or_null(p_buffer)) {
		return buffer;
	}
	if (Buffer *buffer = index_buffer_owner.get_or_null(p_buffer)) {
		return buffer;
	}
	if (Buffer *buffer = uniform_buffer_owner.get_or_null(p_buffer)) {
		return buffer;
	}
	DEV_ASSERT(!texture_buffer_owner.owns(p_buffer) && "FIXME: Broken.");
	return nullptr;
}

Error RenderingDevice::_buffer_initialize(Buffer *p_buffer, Span<uint8_t> p_data, uint32_t p_required_align) {
	uint32_t transfer_worker_offset;
	TransferWorker *transfer_worker = _acquire_transfer_worker(p_data.size(), p_required_align, transfer_worker_offset);
	p_buffer->transfer_worker_index = transfer_worker->index;
	p_buffer->contents_worker_index = transfer_worker->index;

	{
		MutexLock lock(transfer_worker->operations_mutex);
		p_buffer->transfer_worker_operation = ++transfer_worker->operations_counter;
	}

	// Copy to the worker's staging buffer.
	uint8_t *data_ptr = driver->buffer_map(transfer_worker->staging_buffer);
	ERR_FAIL_NULL_V(data_ptr, ERR_CANT_CREATE);

	memcpy(data_ptr + transfer_worker_offset, p_data.ptr(), p_data.size());
	driver->buffer_unmap(transfer_worker->staging_buffer);

	// Copy from the staging buffer to the real buffer.
	RDD::BufferCopyRegion region;
	region.src_offset = transfer_worker_offset;
	region.dst_offset = 0;
	region.size = p_data.size();
	driver->command_copy_buffer(transfer_worker->command_buffer, transfer_worker->staging_buffer, p_buffer->driver_id, region);

	_release_transfer_worker(transfer_worker);

	return OK;
}

Error RenderingDevice::_insert_staging_block(StagingBuffers &p_staging_buffers) {
	StagingBufferBlock block;

	block.driver_id = driver->buffer_create(p_staging_buffers.block_size, p_staging_buffers.usage_bits, RDD::MEMORY_ALLOCATION_TYPE_CPU, frames_drawn);
	ERR_FAIL_COND_V(!block.driver_id, ERR_CANT_CREATE);

	block.frame_used = 0;
	block.fill_amount = 0;
	block.data_ptr = driver->buffer_map(block.driver_id);

	if (block.data_ptr == nullptr) {
		driver->buffer_free(block.driver_id);
		return ERR_CANT_CREATE;
	}

	p_staging_buffers.blocks.insert(p_staging_buffers.current, block);
	return OK;
}

Error RenderingDevice::_staging_buffer_allocate(StagingBuffers &p_staging_buffers, uint32_t p_amount, uint32_t p_required_align, uint32_t &r_alloc_offset, uint32_t &r_alloc_size, StagingRequiredAction &r_required_action, bool p_can_segment) {
	// Determine a block to use.

	r_alloc_size = p_amount;
	r_required_action = STAGING_REQUIRED_ACTION_NONE;

	while (true) {
		r_alloc_offset = 0;

		// See if we can use current block.
		if (p_staging_buffers.blocks[p_staging_buffers.current].frame_used == frames_drawn) {
			// We used this block this frame, let's see if there is still room.

			uint32_t write_from = p_staging_buffers.blocks[p_staging_buffers.current].fill_amount;

			{
				uint32_t align_remainder = write_from % p_required_align;
				if (align_remainder != 0) {
					write_from += p_required_align - align_remainder;
				}
			}

			int32_t available_bytes = int32_t(p_staging_buffers.block_size) - int32_t(write_from);

			if ((int32_t)p_amount < available_bytes) {
				// All is good, we should be ok, all will fit.
				r_alloc_offset = write_from;
			} else if (p_can_segment && available_bytes >= (int32_t)p_required_align) {
				// Ok all won't fit but at least we can fit a chunkie.
				// All is good, update what needs to be written to.
				r_alloc_offset = write_from;
				r_alloc_size = available_bytes - (available_bytes % p_required_align);

			} else {
				// Can't fit it into this buffer.
				// Will need to try next buffer.

				p_staging_buffers.current = (p_staging_buffers.current + 1) % p_staging_buffers.blocks.size();

				// Before doing anything, though, let's check that we didn't manage to fill all blocks.
				// Possible in a single frame.
				if (p_staging_buffers.blocks[p_staging_buffers.current].frame_used == frames_drawn) {
					// Guess we did.. ok, let's see if we can insert a new block.
					if ((uint64_t)p_staging_buffers.blocks.size() * p_staging_buffers.block_size < p_staging_buffers.max_size) {
						// We can, so we are safe.
						Error err = _insert_staging_block(p_staging_buffers);
						if (err) {
							return err;
						}
						// Claim for this frame.
						p_staging_buffers.blocks.write[p_staging_buffers.current].frame_used = frames_drawn;
					} else {
						// Ok, worst case scenario, all the staging buffers belong to this frame
						// and this frame is not even done.
						// If this is the main thread, it means the user is likely loading a lot of resources at once,.
						// Otherwise, the thread should just be blocked until the next frame (currently unimplemented).
						r_required_action = STAGING_REQUIRED_ACTION_FLUSH_AND_STALL_ALL;
					}

				} else {
					// Not from current frame, so continue and try again.
					continue;
				}
			}

		} else if (p_staging_buffers.blocks[p_staging_buffers.current].frame_used <= frames_drawn - frames.size()) {
			// This is an old block, which was already processed, let's reuse.
			p_staging_buffers.blocks.write[p_staging_buffers.current].frame_used = frames_drawn;
			p_staging_buffers.blocks.write[p_staging_buffers.current].fill_amount = 0;
		} else {
			// This block may still be in use, let's not touch it unless we have to, so.. can we create a new one?
			if ((uint64_t)p_staging_buffers.blocks.size() * p_staging_buffers.block_size < p_staging_buffers.max_size) {
				// We are still allowed to create a new block, so let's do that and insert it for current pos.
				Error err = _insert_staging_block(p_staging_buffers);
				if (err) {
					return err;
				}
				// Claim for this frame.
				p_staging_buffers.blocks.write[p_staging_buffers.current].frame_used = frames_drawn;
			} else {
				// Oops, we are out of room and we can't create more.
				// Let's flush older frames.
				// The logic here is that if a game is loading a lot of data from the main thread, it will need to be stalled anyway.
				// If loading from a separate thread, we can block that thread until next frame when more room is made (not currently implemented, though).
				r_required_action = STAGING_REQUIRED_ACTION_STALL_PREVIOUS;
			}
		}

		// All was good, break.
		break;
	}

	p_staging_buffers.used = true;
	if (unlikely(SlowCallTrace::enabled) && &p_staging_buffers == &upload_staging_buffers && is_main_instance) {
		SlowCallTrace::note_upload(r_alloc_size);
	}

	return OK;
}

void RenderingDevice::_staging_buffer_execute_required_action(StagingBuffers &p_staging_buffers, StagingRequiredAction p_required_action) {
	switch (p_required_action) {
		case STAGING_REQUIRED_ACTION_NONE: {
			// Do nothing.
		} break;
		case STAGING_REQUIRED_ACTION_FLUSH_AND_STALL_ALL: {
			SlowGpuWait gpu_wait(&p_staging_buffers == &upload_staging_buffers ? "upload staging buffer full this frame (flush and stall all)" : "download staging buffer full this frame (flush and stall all)", (uint64_t)p_staging_buffers.blocks.size() * p_staging_buffers.block_size);
			_flush_and_stall_for_all_frames();

			// Clear the whole staging buffer.
			for (int i = 0; i < p_staging_buffers.blocks.size(); i++) {
				p_staging_buffers.blocks.write[i].frame_used = 0;
				p_staging_buffers.blocks.write[i].fill_amount = 0;
			}

			// Claim for current frame.
			p_staging_buffers.blocks.write[p_staging_buffers.current].frame_used = frames_drawn;
		} break;
		case STAGING_REQUIRED_ACTION_STALL_PREVIOUS: {
			SlowGpuWait gpu_wait(&p_staging_buffers == &upload_staging_buffers ? "upload staging buffer full over the frames in flight (stall previous)" : "download staging buffer full over the frames in flight (stall previous)", (uint64_t)p_staging_buffers.blocks.size() * p_staging_buffers.block_size);
			_stall_for_previous_frames();

			for (int i = 0; i < p_staging_buffers.blocks.size(); i++) {
				// Clear all blocks but the ones from this frame.
				int block_idx = (i + p_staging_buffers.current) % p_staging_buffers.blocks.size();
				if (p_staging_buffers.blocks[block_idx].frame_used == frames_drawn) {
					break; // Ok, we reached something from this frame, abort.
				}

				p_staging_buffers.blocks.write[block_idx].frame_used = 0;
				p_staging_buffers.blocks.write[block_idx].fill_amount = 0;
			}

			// Claim for current frame.
			p_staging_buffers.blocks.write[p_staging_buffers.current].frame_used = frames_drawn;
		} break;
		default: {
			DEV_ASSERT(false && "Unknown required action.");
		} break;
	}
}

Error RenderingDevice::buffer_copy(RID p_src_buffer, RID p_dst_buffer, uint32_t p_src_offset, uint32_t p_dst_offset, uint32_t p_size) {
	ERR_RENDER_THREAD_GUARD_V(ERR_UNAVAILABLE);

	ERR_FAIL_COND_V_MSG(draw_list.active, ERR_INVALID_PARAMETER,
			"Copying buffers is forbidden during creation of a draw list.");
	ERR_FAIL_COND_V_MSG(compute_list.active, ERR_INVALID_PARAMETER,
			"Copying buffers is forbidden during creation of a compute list.");
	ERR_FAIL_COND_V_MSG(raytracing_list.active, ERR_INVALID_PARAMETER,
			"Copying buffers is forbidden during creation of a raytracing list.");

	Buffer *src_buffer = _get_buffer_from_owner(p_src_buffer);
	if (!src_buffer) {
		ERR_FAIL_V_MSG(ERR_INVALID_PARAMETER, "Source buffer argument is not a valid buffer of any type.");
	}

	Buffer *dst_buffer = _get_buffer_from_owner(p_dst_buffer);
	if (!dst_buffer) {
		ERR_FAIL_V_MSG(ERR_INVALID_PARAMETER, "Destination buffer argument is not a valid buffer of any type.");
	}

	// Validate the copy's dimensions for both buffers.
	ERR_FAIL_COND_V_MSG((p_size + p_src_offset) > src_buffer->size, ERR_INVALID_PARAMETER, "Size is larger than the source buffer.");
	ERR_FAIL_COND_V_MSG((p_size + p_dst_offset) > dst_buffer->size, ERR_INVALID_PARAMETER, "Size is larger than the destination buffer.");

	_check_transfer_worker_buffer(src_buffer);
	_check_transfer_worker_buffer(dst_buffer);

	// Perform the copy.
	RDD::BufferCopyRegion region;
	region.src_offset = p_src_offset;
	region.dst_offset = p_dst_offset;
	region.size = p_size;

	if (_buffer_make_mutable(dst_buffer, p_dst_buffer)) {
		// The destination buffer must be mutable to be used as a copy destination.
		draw_graph.add_synchronization();
	}

	const bool labelled = _unlabelled_copy_label_begin(dst_buffer, p_dst_buffer, "copy");
	draw_graph.add_buffer_copy(src_buffer->driver_id, src_buffer->draw_tracker, dst_buffer->driver_id, dst_buffer->draw_tracker, region);
	if (labelled) {
		draw_graph.end_label();
	}

	return OK;
}

// Copies recorded outside any label are named after their buffer when it has a name, so GPU markers and the pass census
// show whose uploads they are (frame-graph.md).
bool RenderingDevice::_unlabelled_copy_label_begin(const Buffer *p_buffer, RID p_buffer_id, const char *p_kind) {
	if (!draw_graph.wants_list_names()) {
		return false;
	}
	// Unnamed buffers share one name (one label per buffer would flood the census); the dispatch next to them is named.
	const String name = p_buffer->debug_name.is_empty() ? vformat("Unlabelled %s", p_kind) : vformat("Unlabelled %s (%s)", p_kind, p_buffer->debug_name);
	const CharString chars = name.utf8();
	draw_graph.begin_label(chars.span(), Color(0.5, 0.5, 0.5, 1.0));
	return true;
}

Error RenderingDevice::_buffer_update(Buffer *p_buffer, RID p_buffer_id, uint32_t p_offset, uint32_t p_size, const void *p_data) {
	const BufferUpdateRange range = { p_offset, p_size, p_data };
	return _buffer_update_ranges(p_buffer, p_buffer_id, range);
}

Error RenderingDevice::_buffer_update_ranges(Buffer *p_buffer, RID p_buffer_id, VectorView<BufferUpdateRange> p_ranges) {
	for (uint32_t i = 0; i < p_ranges.size(); i++) {
		copy_bytes_count += p_ranges[i].size;
	}

	if (p_buffer->usage.has_flag(RDD::BUFFER_USAGE_DYNAMIC_PERSISTENT_BIT)) {
		uint8_t *dst_data = driver->buffer_persistent_map_advance(p_buffer->driver_id, frames_drawn);

		for (uint32_t i = 0; i < p_ranges.size(); i++) {
			memcpy(dst_data + p_ranges[i].offset, p_ranges[i].data, p_ranges[i].size);
		}
		direct_copy_count++;
		buffer_flush(p_buffer_id);
		return OK;
	}

	_check_transfer_worker_buffer(p_buffer);

	thread_local LocalVector<RDG::RecordedBufferCopy> command_buffer_copies_vector;
	command_buffer_copies_vector.clear();

	const uint32_t required_align = 32;
	for (uint32_t i = 0; i < p_ranges.size(); i++) {
		const BufferUpdateRange &range = p_ranges[i];
		const uint8_t *src_data = reinterpret_cast<const uint8_t *>(range.data);
		// Submitting may get chunked for various reasons, so convert this to a task.
		size_t to_submit = range.size;
		size_t submit_from = 0;
		while (to_submit > 0) {
			uint32_t block_write_offset;
			uint32_t block_write_amount;
			StagingRequiredAction required_action;

			Error err = _staging_buffer_allocate(upload_staging_buffers, MIN(to_submit, upload_staging_buffers.block_size), required_align, block_write_offset, block_write_amount, required_action);
			if (err) {
				return err;
			}

			if (!command_buffer_copies_vector.is_empty() && required_action == STAGING_REQUIRED_ACTION_FLUSH_AND_STALL_ALL) {
				if (_buffer_make_mutable(p_buffer, p_buffer_id)) {
					// The buffer must be mutable to be used as a copy destination.
					draw_graph.add_synchronization();
				}

				const bool labelled = _unlabelled_copy_label_begin(p_buffer, p_buffer_id, "copy");
				draw_graph.add_buffer_update(p_buffer->driver_id, p_buffer->draw_tracker, command_buffer_copies_vector);
				if (labelled) {
					draw_graph.end_label();
				}
				command_buffer_copies_vector.clear();
			}

			_staging_buffer_execute_required_action(upload_staging_buffers, required_action);

			// Copy to staging buffer.
			memcpy(upload_staging_buffers.blocks[upload_staging_buffers.current].data_ptr + block_write_offset, src_data + submit_from, block_write_amount);

			// Insert a command to copy this.
			RDD::BufferCopyRegion region;
			region.src_offset = block_write_offset;
			region.dst_offset = submit_from + range.offset;
			region.size = block_write_amount;

			RDG::RecordedBufferCopy buffer_copy;
			buffer_copy.source = upload_staging_buffers.blocks[upload_staging_buffers.current].driver_id;
			buffer_copy.region = region;
			command_buffer_copies_vector.push_back(buffer_copy);

			upload_staging_buffers.blocks.write[upload_staging_buffers.current].fill_amount = block_write_offset + block_write_amount;

			to_submit -= block_write_amount;
			submit_from += block_write_amount;
		}
	}

	if (!command_buffer_copies_vector.is_empty()) {
		if (_buffer_make_mutable(p_buffer, p_buffer_id)) {
			// The buffer must be mutable to be used as a copy destination.
			draw_graph.add_synchronization();
		}

		const bool labelled = _unlabelled_copy_label_begin(p_buffer, p_buffer_id, "copy");
		draw_graph.add_buffer_update(p_buffer->driver_id, p_buffer->draw_tracker, command_buffer_copies_vector);
		if (labelled) {
			draw_graph.end_label();
		}
	}

	gpu_copy_count++;

	return OK;
}

Error RenderingDevice::buffer_update(RID p_buffer, uint32_t p_offset, uint32_t p_size, const void *p_data, bool p_skip_check) {
	ERR_RENDER_THREAD_GUARD_V(ERR_UNAVAILABLE);

	ERR_FAIL_COND_V_MSG(draw_list.active && !p_skip_check, ERR_INVALID_PARAMETER,
			"Updating buffers is forbidden during creation of a draw list.");
	ERR_FAIL_COND_V_MSG(compute_list.active && !p_skip_check, ERR_INVALID_PARAMETER,
			"Updating buffers is forbidden during creation of a compute list.");
	ERR_FAIL_COND_V_MSG(raytracing_list.active && !p_skip_check, ERR_INVALID_PARAMETER,
			"Updating buffers is forbidden during creation of a raytracing list.");

	Buffer *buffer = _get_buffer_from_owner(p_buffer);
	ERR_FAIL_NULL_V_MSG(buffer, ERR_INVALID_PARAMETER, "Buffer argument is not a valid buffer of any type.");
	ERR_FAIL_COND_V_MSG(p_offset + p_size > buffer->size, ERR_INVALID_PARAMETER, "Attempted to write buffer (" + itos((p_offset + p_size) - buffer->size) + " bytes) past the end.");

	return _buffer_update(buffer, p_buffer, p_offset, p_size, p_data);
}

Error RenderingDevice::buffer_update_ranges(RID p_buffer, VectorView<BufferUpdateRange> p_ranges) {
	ERR_RENDER_THREAD_GUARD_V(ERR_UNAVAILABLE);

	ERR_FAIL_COND_V_MSG(draw_list.active || compute_list.active || raytracing_list.active, ERR_INVALID_PARAMETER,
			"Updating buffers is forbidden during creation of a draw, compute or raytracing list.");

	Buffer *buffer = _get_buffer_from_owner(p_buffer);
	ERR_FAIL_NULL_V_MSG(buffer, ERR_INVALID_PARAMETER, "Buffer argument is not a valid buffer of any type.");
	for (uint32_t i = 0; i < p_ranges.size(); i++) {
		ERR_FAIL_COND_V_MSG((uint64_t)p_ranges[i].offset + p_ranges[i].size > buffer->size, ERR_INVALID_PARAMETER, "Attempted to write past the end of a buffer.");
	}

	return _buffer_update_ranges(buffer, p_buffer, p_ranges);
}

Error RenderingDevice::driver_callback_add(RDD::DriverCallback p_callback, void *p_userdata, VectorView<CallbackResource> p_resources, bool p_after_all_recorded) {
	ERR_RENDER_THREAD_GUARD_V(ERR_UNAVAILABLE);

	ERR_FAIL_COND_V_MSG(draw_list.active, ERR_INVALID_PARAMETER,
			"Driver callback is forbidden during creation of a draw list.");
	ERR_FAIL_COND_V_MSG(compute_list.active, ERR_INVALID_PARAMETER,
			"Driver callback is forbidden during creation of a compute list.");
	ERR_FAIL_COND_V_MSG(raytracing_list.active, ERR_INVALID_PARAMETER,
			"Driver callback is forbidden during creation of a raytracing list.");

	thread_local LocalVector<RDG::ResourceTracker *> trackers;
	thread_local LocalVector<RDG::ResourceUsage> usages;

	uint32_t resource_count = p_resources.size();
	trackers.resize(resource_count);
	usages.resize(resource_count);

	if (resource_count > 0) {
		for (uint32_t i = 0; i < p_resources.size(); i++) {
			const CallbackResource &cr = p_resources[i];
			switch (cr.type) {
				case CALLBACK_RESOURCE_TYPE_BUFFER: {
					Buffer *buffer = _get_buffer_from_owner(cr.rid);
					if (!buffer) {
						ERR_FAIL_V_MSG(ERR_INVALID_PARAMETER, vformat("Argument %d is not a valid buffer of any type.", i));
					}
					if (_buffer_make_mutable(buffer, cr.rid)) {
						draw_graph.add_synchronization();
					}
					trackers[i] = buffer->draw_tracker;
					usages[i] = (RDG::ResourceUsage)cr.usage;
				} break;
				case CALLBACK_RESOURCE_TYPE_TEXTURE: {
					Texture *texture = texture_owner.get_or_null(cr.rid);
					if (!texture) {
						ERR_FAIL_V_MSG(ERR_INVALID_PARAMETER, vformat("Argument %d is not a valid texture.", i));
					}
					if (_texture_make_mutable(texture, cr.rid)) {
						draw_graph.add_synchronization();
					}
					trackers[i] = texture->draw_tracker;
					usages[i] = (RDG::ResourceUsage)cr.usage;
				} break;
				default: {
					CRASH_NOW_MSG("Invalid callback resource type.");
				} break;
			}
		}
	}

	if (p_after_all_recorded) {
		draw_graph.add_synchronization();
	}
	draw_graph.add_driver_callback(p_callback, p_userdata, trackers, usages);

	return OK;
}

String RenderingDevice::get_perf_report() const {
	String perf_report_text;
	perf_report_text += " gpu:" + String::num_int64(gpu_copy_count);
	perf_report_text += " direct:" + String::num_int64(direct_copy_count);
	perf_report_text += " bytes:" + String::num_int64(copy_bytes_count);

	perf_report_text += " lazily alloc:" + String::num_int64(driver->get_lazily_memory_used());
	return perf_report_text;
}

void RenderingDevice::update_perf_report() {
	prev_gpu_copy_count = gpu_copy_count;
	prev_copy_bytes_count = copy_bytes_count;
	gpu_copy_count = 0;
	direct_copy_count = 0;
	copy_bytes_count = 0;
}

Error RenderingDevice::buffer_clear(RID p_buffer, uint32_t p_offset, uint32_t p_size) {
	ERR_RENDER_THREAD_GUARD_V(ERR_UNAVAILABLE);

	ERR_FAIL_COND_V_MSG((p_size % 4) != 0, ERR_INVALID_PARAMETER,
			"Size must be a multiple of four.");
	ERR_FAIL_COND_V_MSG(draw_list.active, ERR_INVALID_PARAMETER,
			"Updating buffers in is forbidden during creation of a draw list.");
	ERR_FAIL_COND_V_MSG(compute_list.active, ERR_INVALID_PARAMETER,
			"Updating buffers is forbidden during creation of a compute list.");
	ERR_FAIL_COND_V_MSG(raytracing_list.active, ERR_INVALID_PARAMETER,
			"Updating buffers is forbidden during creation of a raytracing list.");

	Buffer *buffer = _get_buffer_from_owner(p_buffer);
	if (!buffer) {
		ERR_FAIL_V_MSG(ERR_INVALID_PARAMETER, "Buffer argument is not a valid buffer of any type.");
	}

	ERR_FAIL_COND_V_MSG(p_offset + p_size > buffer->size, ERR_INVALID_PARAMETER,
			"Attempted to write buffer (" + itos((p_offset + p_size) - buffer->size) + " bytes) past the end.");

	_check_transfer_worker_buffer(buffer);

	if (_buffer_make_mutable(buffer, p_buffer)) {
		// The destination buffer must be mutable to be used as a clear destination.
		draw_graph.add_synchronization();
	}

	const bool labelled = _unlabelled_copy_label_begin(buffer, p_buffer, "clear");
	draw_graph.add_buffer_clear(buffer->driver_id, buffer->draw_tracker, p_offset, p_size);
	if (labelled) {
		draw_graph.end_label();
	}

	return OK;
}

Vector<uint8_t> RenderingDevice::buffer_get_data(RID p_buffer, uint32_t p_offset, uint32_t p_size) {
	ERR_RENDER_THREAD_GUARD_V(Vector<uint8_t>());

	Buffer *buffer = _get_buffer_from_owner(p_buffer);
	if (!buffer) {
		ERR_FAIL_V_MSG(Vector<uint8_t>(), "Buffer is either invalid or this type of buffer can't be retrieved.");
	}

	// Size of buffer to retrieve.
	if (!p_size) {
		p_size = buffer->size;
	} else {
		ERR_FAIL_COND_V_MSG(p_size + p_offset > buffer->size, Vector<uint8_t>(),
				"Size is larger than the buffer.");
	}

	RDD::BufferID tmp_buffer = driver->buffer_create(buffer->size, RDD::BUFFER_USAGE_TRANSFER_TO_BIT, RDD::MEMORY_ALLOCATION_TYPE_CPU, frames_drawn);
	ERR_FAIL_COND_V(!tmp_buffer, Vector<uint8_t>());

	RDD::BufferCopyRegion region;
	region.src_offset = p_offset;
	region.size = p_size;

	LocalVector<BufferRead> reads;
	reads.push_back({ buffer, region });
	if (!_read_buffers_aside(reads, tmp_buffer)) {
		_check_transfer_worker_buffer(buffer);
		draw_graph.add_buffer_get_data(buffer->driver_id, buffer->draw_tracker, tmp_buffer, region);

		// Flush everything so memory can be safely mapped.
		SlowGpuWait gpu_wait("buffer_get_data (synchronous readback)", p_size);
		_flush_and_stall_for_all_frames();
	}

	uint8_t *buffer_mem = driver->buffer_map(tmp_buffer);
	ERR_FAIL_NULL_V(buffer_mem, Vector<uint8_t>());

	Vector<uint8_t> buffer_data;
	{
		buffer_data.resize(p_size);
		uint8_t *w = buffer_data.ptrw();
		memcpy(w, buffer_mem, p_size);
	}

	driver->buffer_unmap(tmp_buffer);

	driver->buffer_free(tmp_buffer);

	return buffer_data;
}

void RenderingDevice::buffers_get_data(const LocalVector<RID> &p_buffers, LocalVector<Vector<uint8_t>> &r_data) {
	r_data.clear();
	r_data.resize(p_buffers.size());
	ERR_RENDER_THREAD_GUARD();

	constexpr uint64_t ALIGN = 16;
	uint64_t total = 0;
	for (const RID &rid : p_buffers) {
		const Buffer *buffer = _get_buffer_from_owner(rid);
		ERR_CONTINUE_MSG(!buffer, "Buffer is either invalid or this type of buffer can't be retrieved.");
		total += Math::division_round_up(uint64_t(buffer->size), ALIGN) * ALIGN;
	}
	if (total == 0) {
		return;
	}
	const RDD::BufferID tmp_buffer = driver->buffer_create(total, RDD::BUFFER_USAGE_TRANSFER_TO_BIT, RDD::MEMORY_ALLOCATION_TYPE_CPU, frames_drawn);
	ERR_FAIL_COND(!tmp_buffer);

	uint64_t offset = 0;
	LocalVector<BufferRead> reads;
	for (const RID &rid : p_buffers) {
		Buffer *buffer = _get_buffer_from_owner(rid);
		if (!buffer) {
			continue;
		}
		RDD::BufferCopyRegion region;
		region.dst_offset = offset;
		region.size = buffer->size;
		reads.push_back({ buffer, region });
		offset += Math::division_round_up(uint64_t(buffer->size), ALIGN) * ALIGN;
	}

	if (!_read_buffers_aside(reads, tmp_buffer)) {
		for (const BufferRead &read : reads) {
			_check_transfer_worker_buffer(read.buffer);
			draw_graph.add_buffer_get_data(read.buffer->driver_id, read.buffer->draw_tracker, tmp_buffer, read.region);
		}
		SlowGpuWait gpu_wait("buffers_get_data (synchronous readback)", total);
		_flush_and_stall_for_all_frames();
	}

	const uint8_t *mem = driver->buffer_map(tmp_buffer);
	if (mem) {
		offset = 0;
		for (uint32_t i = 0; i < p_buffers.size(); i++) {
			const Buffer *buffer = _get_buffer_from_owner(p_buffers[i]);
			if (!buffer) {
				continue;
			}
			r_data[i].resize(buffer->size);
			memcpy(r_data[i].ptrw(), mem + offset, buffer->size);
			offset += Math::division_round_up(uint64_t(buffer->size), ALIGN) * ALIGN;
		}
		driver->buffer_unmap(tmp_buffer);
	}
	driver->buffer_free(tmp_buffer);
	ERR_FAIL_NULL(mem);
}

Error RenderingDevice::buffer_get_data_async(RID p_buffer, const Callable &p_callback, uint32_t p_offset, uint32_t p_size) {
	ERR_RENDER_THREAD_GUARD_V(ERR_UNAVAILABLE);

	Buffer *buffer = _get_buffer_from_owner(p_buffer);
	if (buffer == nullptr) {
		ERR_FAIL_V_MSG(ERR_INVALID_PARAMETER, "Buffer is either invalid or this type of buffer can't be retrieved.");
	}

	if (p_size == 0) {
		p_size = buffer->size;
	}

	ERR_FAIL_COND_V_MSG(p_size + p_offset > buffer->size, ERR_INVALID_PARAMETER, "Size is larger than the buffer.");
	ERR_FAIL_COND_V_MSG(!p_callback.is_valid(), ERR_INVALID_PARAMETER, "Callback must be valid.");

	if (downloads_landing) {
		downloads_asked_landing.push_back({ p_buffer, p_callback, p_offset, p_size, false });
		return OK;
	}

	_check_transfer_worker_buffer(buffer);

	BufferGetDataRequest get_data_request;
	get_data_request.callback = p_callback;
	get_data_request.frame_local_index = frames[frame].download_buffer_copy_regions.size();
	get_data_request.size = p_size;

	const uint32_t required_align = 32;
	uint32_t block_write_offset;
	uint32_t block_write_amount;
	StagingRequiredAction required_action;
	uint32_t to_submit = p_size;
	uint32_t submit_from = 0;
	while (to_submit > 0) {
		Error err = _staging_buffer_allocate(download_staging_buffers, MIN(to_submit, download_staging_buffers.block_size), required_align, block_write_offset, block_write_amount, required_action);
		if (err) {
			return err;
		}

		const bool flush_all = required_action == STAGING_REQUIRED_ACTION_FLUSH_AND_STALL_ALL;
		const bool flush_frames = get_data_request.frame_local_count > 0 && flush_all;
		if (flush_frames) {
			if (_buffer_make_mutable(buffer, p_buffer)) {
				// The buffer must be mutable to be used as a copy source.
				draw_graph.add_synchronization();
			}

			for (uint32_t i = 0; i < get_data_request.frame_local_count; i++) {
				uint32_t local_index = get_data_request.frame_local_index + i;
				draw_graph.add_buffer_get_data(buffer->driver_id, buffer->draw_tracker, frames[frame].download_buffer_staging_buffers[local_index], frames[frame].download_buffer_copy_regions[local_index]);
			}

			// The staging memory is about to be used again: the wait below reads out what it holds of this buffer.
			BufferGetDataRequest part = get_data_request;
			part.callback = Callable();
			frames[frame].download_buffer_get_data_requests.push_back(part);
		}

		_staging_buffer_execute_required_action(download_staging_buffers, required_action);

		if (flush_frames) {
			get_data_request.landed = download_landed;
			get_data_request.landed_size = submit_from;
			download_landed = Vector<uint8_t>();
			get_data_request.frame_local_count = 0;
		}
		if (flush_all) {
			get_data_request.frame_local_index = frames[frame].download_buffer_copy_regions.size(); // The wait emptied them.
		}

		RDD::BufferCopyRegion region;
		region.src_offset = submit_from + p_offset;
		region.dst_offset = block_write_offset;
		region.size = block_write_amount;

		frames[frame].download_buffer_staging_buffers.push_back(download_staging_buffers.blocks[download_staging_buffers.current].driver_id);
		frames[frame].download_buffer_copy_regions.push_back(region);
		get_data_request.frame_local_count++;

		download_staging_buffers.blocks.write[download_staging_buffers.current].fill_amount = block_write_offset + block_write_amount;

		to_submit -= block_write_amount;
		submit_from += block_write_amount;
	}

	if (get_data_request.frame_local_count > 0) {
		if (_buffer_make_mutable(buffer, p_buffer)) {
			// The buffer must be mutable to be used as a copy source.
			draw_graph.add_synchronization();
		}

		for (uint32_t i = 0; i < get_data_request.frame_local_count; i++) {
			uint32_t local_index = get_data_request.frame_local_index + i;
			draw_graph.add_buffer_get_data(buffer->driver_id, buffer->draw_tracker, frames[frame].download_buffer_staging_buffers[local_index], frames[frame].download_buffer_copy_regions[local_index]);
		}

		frames[frame].download_buffer_get_data_requests.push_back(get_data_request);
	}

	return OK;
}

uint64_t RenderingDevice::buffer_get_device_address(RID p_buffer) {
	ERR_RENDER_THREAD_GUARD_V(0);

	Buffer *buffer = _get_buffer_from_owner(p_buffer);
	ERR_FAIL_NULL_V_MSG(buffer, 0, "Buffer argument is not a valid buffer of any type.");
	ERR_FAIL_COND_V_MSG(!buffer->usage.has_flag(RDD::BUFFER_USAGE_DEVICE_ADDRESS_BIT), 0, "Buffer was not created with device address flag.");
	// Reads through the address aren't tracked, so the frame must wait for the initial upload here.
	_check_transfer_worker_buffer(buffer);

	if (buffer->device_address == 0) {
		buffer->device_address = driver->buffer_get_device_address(buffer->driver_id);
	}
	return buffer->device_address;
}

uint32_t RenderingDevice::buffer_group_create() {
	ERR_RENDER_THREAD_GUARD_V(UINT32_MAX);

	RDG::ResourceTracker *tracker = RDG::resource_tracker_create();
	tracker->buffer_group = true;
	tracker->reference_count = 1; // The group's own.
	for (uint32_t i = 0; i < buffer_groups.size(); i++) {
		if (buffer_groups[i] == nullptr) {
			buffer_groups[i] = tracker;
			return i;
		}
	}
	buffer_groups.push_back(tracker);
	return buffer_groups.size() - 1;
}

void RenderingDevice::_group_tracker_release(RDG::ResourceTracker *p_tracker) {
	p_tracker->reference_count--;
	if (p_tracker->reference_count == 0) {
		RDG::resource_tracker_free(p_tracker);
	}
}

void RenderingDevice::buffer_group_free(uint32_t p_group) {
	ERR_RENDER_THREAD_GUARD();
	ERR_FAIL_UNSIGNED_INDEX(p_group, buffer_groups.size());
	ERR_FAIL_NULL(buffer_groups[p_group]);

	_group_tracker_release(buffer_groups[p_group]); // Its buffers keep it until the last of them is freed.
	buffer_groups[p_group] = nullptr;
}

bool RenderingDevice::buffer_join_group(RID p_buffer, uint32_t p_group) {
	ERR_RENDER_THREAD_GUARD_V(false);
	ERR_FAIL_UNSIGNED_INDEX_V(p_group, buffer_groups.size(), false);
	ERR_FAIL_NULL_V(buffer_groups[p_group], false);

	Buffer *buffer = storage_buffer_owner.get_or_null(p_buffer);
	ERR_FAIL_NULL_V_MSG(buffer, false, "Only storage buffers can join a group.");
	if (!draw_graph.buffers_grouped()) {
		return false;
	}
	ERR_FAIL_COND_V_MSG(buffer->draw_tracker == nullptr || buffer->draw_tracker->command_frame != -1 || dependency_map.has(p_buffer), false, "A buffer joins a group before anything uses it.");
	RDG::resource_tracker_free(buffer->draw_tracker);
	buffer->draw_tracker = buffer_groups[p_group];
	buffer->draw_tracker->reference_count++;
	return true;
}

String RenderingDevice::buffer_describe_device_address(uint64_t p_address) const {
	return driver->buffer_describe_device_address(p_address);
}

#ifdef DEBUG_ENABLED
void RenderingDevice::buffer_get_device_address_ranges(LocalVector<BufferAddressRange> &r_ranges) {
	ERR_RENDER_THREAD_GUARD();

	r_ranges.clear();
	const auto append = [&](auto &p_owner) {
		for (const RID &rid : p_owner.get_owned_list()) {
			const Buffer *buffer = p_owner.get_or_null(rid);
			if (buffer && !buffer->is_range && buffer->usage.has_flag(RDD::BUFFER_USAGE_DEVICE_ADDRESS_BIT)) {
				r_ranges.push_back({ rid, driver->buffer_get_device_address(buffer->driver_id), buffer->size });
			}
		}
	};
	append(vertex_buffer_owner);
	append(index_buffer_owner);
	append(uniform_buffer_owner);
	append(storage_buffer_owner);
	append(texture_buffer_owner);
	r_ranges.sort();
}
#endif

uint8_t *RenderingDevice::buffer_persistent_map_advance(RID p_buffer) {
	ERR_RENDER_THREAD_GUARD_V(0);

	Buffer *buffer = _get_buffer_from_owner(p_buffer);
	ERR_FAIL_NULL_V_MSG(buffer, nullptr, "Buffer argument is not a valid buffer of any type.");
	direct_copy_count++;
	return driver->buffer_persistent_map_advance(buffer->driver_id, frames_drawn);
}

void RenderingDevice::buffer_flush(RID p_buffer) {
	ERR_RENDER_THREAD_GUARD();

	Buffer *buffer = _get_buffer_from_owner(p_buffer);
	ERR_FAIL_NULL_MSG(buffer, "Buffer argument is not a valid buffer of any type.");
	driver->buffer_flush(buffer->driver_id);
}

RID RenderingDevice::storage_buffer_create(uint32_t p_size_bytes, Span<uint8_t> p_data, BitField<StorageBufferUsage> p_usage, BitField<BufferCreationBits> p_creation_bits, CreationSite p_site) {
	ERR_FAIL_COND_V(p_data.size() && (uint32_t)p_data.size() != p_size_bytes, RID());

	Buffer buffer;
	buffer.size = p_size_bytes;
	buffer.usage = (RDD::BUFFER_USAGE_TRANSFER_FROM_BIT | RDD::BUFFER_USAGE_TRANSFER_TO_BIT | RDD::BUFFER_USAGE_STORAGE_BIT);
	if (p_creation_bits.has_flag(BUFFER_CREATION_DYNAMIC_PERSISTENT_BIT)) {
		buffer.usage.set_flag(RDD::BUFFER_USAGE_DYNAMIC_PERSISTENT_BIT);

		// This is a precaution: Persistent buffers are meant for frequent CPU -> GPU transfers.
		// Writing to this buffer from GPU might cause sync issues if both CPU & GPU try to write at the
		// same time. It's probably fine (since CPU always advances the pointer before writing) but let's
		// stick to the known/intended use cases and scream if we deviate from it.
		buffer.usage.clear_flag(RDD::BUFFER_USAGE_TRANSFER_TO_BIT);
	}
	if (p_usage.has_flag(STORAGE_BUFFER_USAGE_DISPATCH_INDIRECT)) {
		buffer.usage.set_flag(RDD::BUFFER_USAGE_INDIRECT_BIT);
	}
	if (p_creation_bits.has_flag(BUFFER_CREATION_DEVICE_ADDRESS_BIT)) {
#ifdef DEBUG_ENABLED
		ERR_FAIL_COND_V_MSG(!has_feature(SUPPORTS_BUFFER_DEVICE_ADDRESS), RID(),
				"The GPU doesn't support buffer address flag.");
#endif

		buffer.usage.set_flag(RDD::BUFFER_USAGE_DEVICE_ADDRESS_BIT);
	}
	if (p_creation_bits.has_flag(BUFFER_CREATION_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT)) {
#ifdef DEBUG_ENABLED
		ERR_FAIL_COND_V_MSG(!has_feature(SUPPORTS_RAYTRACING_PIPELINE) && !has_feature(SUPPORTS_RAY_QUERY), RID(),
				"The GPU doesn't support acceleration structure build input flag.");
#endif
		buffer.usage.set_flag(RDD::BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT);
	}
	if (p_creation_bits.has_flag(BUFFER_CREATION_MICROMAP_BUILD_INPUT_READ_ONLY_BIT)) {
		ERR_FAIL_COND_V_MSG(!driver->get_opacity_micromap_capabilities().supported, RID(), "The GPU doesn't support opacity micromaps.");
		buffer.usage.set_flag(RDD::BUFFER_USAGE_MICROMAP_BUILD_INPUT_READ_ONLY_BIT);
	}
	if (p_creation_bits.has_flag(BUFFER_CREATION_CLUSTER_STORAGE_BIT)) {
		ERR_FAIL_COND_V_MSG(!driver->get_cluster_acceleration_structure_capabilities().supported, RID(), "The GPU doesn't support cluster acceleration structures.");
		buffer.usage.set_flag(RDD::BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT);
		buffer.usage.set_flag(RDD::BUFFER_USAGE_DEVICE_ADDRESS_BIT);
	}

	buffer.driver_id = driver->buffer_create(buffer.size, buffer.usage, RDD::MEMORY_ALLOCATION_TYPE_GPU, frames_drawn);
	ERR_FAIL_COND_V(!buffer.driver_id, RID());

	// Storage buffers are assumed to be mutable.
	buffer.draw_tracker = RDG::resource_tracker_create();
	buffer.draw_tracker->buffer_driver_id = buffer.driver_id;

	if (p_data.size()) {
		_buffer_initialize(&buffer, p_data);
	}

	buffer_memory.add(buffer.size);

	buffer.creation_site = p_site;
	RID id = storage_buffer_owner.make_rid(buffer);
#ifdef DEV_ENABLED
	set_resource_name(id, "RID:" + itos(id.get_id()));
#endif
	return id;
}

RID RenderingDevice::texture_buffer_create(uint32_t p_size_elements, DataFormat p_format, Span<uint8_t> p_data, CreationSite p_site) {
	uint32_t element_size = get_format_vertex_size(p_format);
	ERR_FAIL_COND_V_MSG(element_size == 0, RID(), "Format requested is not supported for texture buffers");
	uint64_t size_bytes = uint64_t(element_size) * p_size_elements;

	ERR_FAIL_COND_V(p_data.size() && (uint32_t)p_data.size() != size_bytes, RID());

	Buffer texture_buffer;
	texture_buffer.size = size_bytes;
	BitField<RDD::BufferUsageBits> usage = (RDD::BUFFER_USAGE_TRANSFER_FROM_BIT | RDD::BUFFER_USAGE_TRANSFER_TO_BIT | RDD::BUFFER_USAGE_TEXEL_BIT);
	texture_buffer.driver_id = driver->buffer_create(size_bytes, usage, RDD::MEMORY_ALLOCATION_TYPE_GPU, frames_drawn);
	ERR_FAIL_COND_V(!texture_buffer.driver_id, RID());

	// Texture buffers are assumed to be immutable unless they don't have initial data.
	if (p_data.is_empty()) {
		texture_buffer.draw_tracker = RDG::resource_tracker_create();
		texture_buffer.draw_tracker->buffer_driver_id = texture_buffer.driver_id;
	}

	bool ok = driver->buffer_set_texel_format(texture_buffer.driver_id, p_format);
	if (!ok) {
		driver->buffer_free(texture_buffer.driver_id);
		ERR_FAIL_V(RID());
	}

	if (p_data.size()) {
		_buffer_initialize(&texture_buffer, p_data);
	}

	buffer_memory.add(size_bytes);

	texture_buffer.creation_site = p_site;
	RID id = texture_buffer_owner.make_rid(texture_buffer);
#ifdef DEV_ENABLED
	set_resource_name(id, "RID:" + itos(id.get_id()));
#endif
	return id;
}

/*****************/
/**** TEXTURE ****/
/*****************/

RID RenderingDevice::texture_create(const TextureFormat &p_format, const TextureView &p_view, const Vector<Vector<uint8_t>> &p_data, CreationSite p_site) {
	// Some adjustments will happen.
	TextureFormat format = p_format;

	if (format.shareable_formats.size()) {
		ERR_FAIL_COND_V_MSG(!format.shareable_formats.has(format.format), RID(),
				"If supplied a list of shareable formats, the current format must be present in the list");
		ERR_FAIL_COND_V_MSG(p_view.format_override != DATA_FORMAT_MAX && !format.shareable_formats.has(p_view.format_override), RID(),
				"If supplied a list of shareable formats, the current view format override must be present in the list");
	}

	ERR_FAIL_INDEX_V(format.texture_type, RDD::TEXTURE_TYPE_MAX, RID());

	ERR_FAIL_COND_V_MSG(format.width < 1, RID(), "Width must be equal or greater than 1 for all textures");

	if (format.texture_type != TEXTURE_TYPE_1D && format.texture_type != TEXTURE_TYPE_1D_ARRAY) {
		ERR_FAIL_COND_V_MSG(format.height < 1, RID(), "Height must be equal or greater than 1 for 2D and 3D textures");
	}

	if (format.texture_type == TEXTURE_TYPE_3D) {
		ERR_FAIL_COND_V_MSG(format.depth < 1, RID(), "Depth must be equal or greater than 1 for 3D textures");
	}

	ERR_FAIL_COND_V(format.mipmaps < 1, RID());

	if (format.texture_type == TEXTURE_TYPE_1D_ARRAY || format.texture_type == TEXTURE_TYPE_2D_ARRAY || format.texture_type == TEXTURE_TYPE_CUBE_ARRAY || format.texture_type == TEXTURE_TYPE_CUBE) {
		ERR_FAIL_COND_V_MSG(format.array_layers < 1, RID(),
				"Number of layers must be equal or greater than 1 for arrays and cubemaps.");
		ERR_FAIL_COND_V_MSG((format.texture_type == TEXTURE_TYPE_CUBE_ARRAY || format.texture_type == TEXTURE_TYPE_CUBE) && (format.array_layers % 6) != 0, RID(),
				"Cubemap and cubemap array textures must provide a layer number that is multiple of 6");
		ERR_FAIL_COND_V_MSG(((format.texture_type == TEXTURE_TYPE_CUBE_ARRAY || format.texture_type == TEXTURE_TYPE_CUBE)) && (format.width != format.height), RID(),
				"Cubemap and cubemap array textures must have equal width and height.");
		ERR_FAIL_COND_V_MSG(format.array_layers > driver->limit_get(LIMIT_MAX_TEXTURE_ARRAY_LAYERS), RID(), "Number of layers exceeds device maximum.");
	} else {
		format.array_layers = 1;
	}

	ERR_FAIL_INDEX_V(format.samples, TEXTURE_SAMPLES_MAX, RID());

	ERR_FAIL_COND_V_MSG(format.usage_bits == 0, RID(), "No usage bits specified (at least one is needed)");

	format.height = format.texture_type != TEXTURE_TYPE_1D && format.texture_type != TEXTURE_TYPE_1D_ARRAY ? format.height : 1;
	format.depth = format.texture_type == TEXTURE_TYPE_3D ? format.depth : 1;

	uint64_t size_max = 0;
	switch (format.texture_type) {
		case TEXTURE_TYPE_1D:
		case TEXTURE_TYPE_1D_ARRAY:
			size_max = driver->limit_get(LIMIT_MAX_TEXTURE_SIZE_1D);
			break;
		case TEXTURE_TYPE_2D:
		case TEXTURE_TYPE_2D_ARRAY:
			size_max = driver->limit_get(LIMIT_MAX_TEXTURE_SIZE_2D);
			break;
		case TEXTURE_TYPE_CUBE:
		case TEXTURE_TYPE_CUBE_ARRAY:
			size_max = driver->limit_get(LIMIT_MAX_TEXTURE_SIZE_CUBE);
			break;
		case TEXTURE_TYPE_3D:
			size_max = driver->limit_get(LIMIT_MAX_TEXTURE_SIZE_3D);
			break;
		case TEXTURE_TYPE_MAX:
			break;
	}
	ERR_FAIL_COND_V_MSG(format.width > size_max || format.height > size_max || format.depth > size_max, RID(), "Texture dimensions exceed device maximum.");

	uint32_t required_mipmaps = get_image_required_mipmaps(format.width, format.height, format.depth);

	ERR_FAIL_COND_V_MSG(required_mipmaps < format.mipmaps, RID(),
			"Too many mipmaps requested for texture format and dimensions (" + itos(format.mipmaps) + "), maximum allowed: (" + itos(required_mipmaps) + ").");

	Vector<Vector<uint8_t>> data = p_data;
	bool immediate_flush = false;

	// If this is a VRS texture, we make sure that it is created with valid initial data. This prevents a crash on Qualcomm Snapdragon XR2 Gen 1
	// (used in Quest 2, Quest Pro, Pico 4, HTC Vive XR Elite and others) where the driver will read the texture before we've had time to finish updating it.
	if (data.is_empty() && (p_format.usage_bits & TEXTURE_USAGE_VRS_ATTACHMENT_BIT)) {
		immediate_flush = true;
		for (uint32_t i = 0; i < format.array_layers; i++) {
			uint32_t required_size = get_image_format_required_size(format.format, format.width, format.height, format.depth, format.mipmaps);
			Vector<uint8_t> layer;
			layer.resize(required_size);
			layer.fill(255);
			data.push_back(layer);
		}
	}

	uint32_t forced_usage_bits = _texture_vrs_method_to_usage_bits();
	if (data.size()) {
		ERR_FAIL_COND_V_MSG(data.size() != (int)format.array_layers, RID(),
				"Default supplied data for image format is of invalid length (" + itos(data.size()) + "), should be (" + itos(format.array_layers) + ").");

		for (uint32_t i = 0; i < format.array_layers; i++) {
			uint32_t required_size = get_image_format_required_size(format.format, format.width, format.height, format.depth, format.mipmaps);
			ERR_FAIL_COND_V_MSG((uint32_t)data[i].size() != required_size, RID(),
					"Data for slice index " + itos(i) + " (mapped to layer " + itos(i) + ") differs in size (supplied: " + itos(data[i].size()) + ") than what is required by the format (" + itos(required_size) + ").");
		}

		ERR_FAIL_COND_V_MSG(format.usage_bits & TEXTURE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, RID(),
				"Textures created as depth attachments can't be initialized with data directly. Use RenderingDevice::texture_update() instead.");

		if (!(format.usage_bits & TEXTURE_USAGE_CAN_UPDATE_BIT)) {
			forced_usage_bits |= TEXTURE_USAGE_CAN_UPDATE_BIT;
		}
	}

	{
		// Validate that this image is supported for the intended use.
		bool cpu_readable = (format.usage_bits & RDD::TEXTURE_USAGE_CPU_READ_BIT);
		BitField<RDD::TextureUsageBits> supported_usage = driver->texture_get_usages_supported_by_format(format.format, cpu_readable);

		String format_text = "'" + String(FORMAT_NAMES[format.format]) + "'";

		if ((format.usage_bits & TEXTURE_USAGE_SAMPLING_BIT) && !supported_usage.has_flag(TEXTURE_USAGE_SAMPLING_BIT)) {
			ERR_FAIL_V_MSG(RID(), "Format " + format_text + " does not support usage as sampling texture.");
		}
		if ((format.usage_bits & TEXTURE_USAGE_COLOR_ATTACHMENT_BIT) && !supported_usage.has_flag(TEXTURE_USAGE_COLOR_ATTACHMENT_BIT)) {
			ERR_FAIL_V_MSG(RID(), "Format " + format_text + " does not support usage as color attachment.");
		}
		if ((format.usage_bits & TEXTURE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT) && !supported_usage.has_flag(TEXTURE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT)) {
			ERR_FAIL_V_MSG(RID(), "Format " + format_text + " does not support usage as depth-stencil attachment.");
		}
		if ((format.usage_bits & TEXTURE_USAGE_STORAGE_BIT) && !supported_usage.has_flag(TEXTURE_USAGE_STORAGE_BIT)) {
			ERR_FAIL_V_MSG(RID(), "Format " + format_text + " does not support usage as storage image.");
		}
		if ((format.usage_bits & TEXTURE_USAGE_STORAGE_ATOMIC_BIT) && !supported_usage.has_flag(TEXTURE_USAGE_STORAGE_ATOMIC_BIT)) {
			ERR_FAIL_V_MSG(RID(), "Format " + format_text + " does not support usage as atomic storage image.");
		}
		if ((format.usage_bits & TEXTURE_USAGE_VRS_ATTACHMENT_BIT) && !supported_usage.has_flag(TEXTURE_USAGE_VRS_ATTACHMENT_BIT)) {
			ERR_FAIL_V_MSG(RID(), "Format " + format_text + " does not support usage as variable shading rate attachment.");
		}
	}

	// Transfer and validate view info.

	RDD::TextureView tv;
	if (p_view.format_override == DATA_FORMAT_MAX) {
		tv.format = format.format;
	} else {
		ERR_FAIL_INDEX_V(p_view.format_override, DATA_FORMAT_MAX, RID());
		tv.format = p_view.format_override;
	}
	ERR_FAIL_INDEX_V(p_view.swizzle_r, TEXTURE_SWIZZLE_MAX, RID());
	ERR_FAIL_INDEX_V(p_view.swizzle_g, TEXTURE_SWIZZLE_MAX, RID());
	ERR_FAIL_INDEX_V(p_view.swizzle_b, TEXTURE_SWIZZLE_MAX, RID());
	ERR_FAIL_INDEX_V(p_view.swizzle_a, TEXTURE_SWIZZLE_MAX, RID());
	tv.swizzle_r = p_view.swizzle_r;
	tv.swizzle_g = p_view.swizzle_g;
	tv.swizzle_b = p_view.swizzle_b;
	tv.swizzle_a = p_view.swizzle_a;

	// Create.

	const bool clear_on_first_use = format.clear_on_first_use && data.is_empty() && !(format.usage_bits & TEXTURE_USAGE_TRANSIENT_BIT);
	if (clear_on_first_use && !(format.usage_bits & TEXTURE_USAGE_CAN_COPY_TO_BIT)) {
		forced_usage_bits |= TEXTURE_USAGE_CAN_COPY_TO_BIT;
	}

	Texture texture;
	format.usage_bits |= forced_usage_bits;
	texture.driver_id = driver->texture_create(format, tv);
	ERR_FAIL_COND_V(!texture.driver_id, RID());
	texture.type = format.texture_type;
	texture.format = format.format;
	texture.width = format.width;
	texture.height = format.height;
	texture.depth = format.depth;
	texture.layers = format.array_layers;
	texture.mipmaps = format.mipmaps;
	texture.base_mipmap = 0;
	texture.base_layer = 0;
	texture.is_resolve_buffer = format.is_resolve_buffer;
	texture.is_discardable = format.is_discardable;
	texture.is_subsampled = format.is_subsampled;
	texture.usage_flags = format.usage_bits & ~forced_usage_bits;
	texture.samples = format.samples;
	texture.allowed_shared_formats = format.shareable_formats;
	texture.has_initial_data = !data.is_empty();

	if (driver->api_trait_get(RDD::API_TRAIT_TEXTURE_OUTPUTS_REQUIRE_CLEARS)) {
		// Check if a clear for this texture must be performed the first time it's used if the driver requires explicit clears after initialization.
		texture.pending_clear = !texture.has_initial_data && (format.usage_bits & (TEXTURE_USAGE_STORAGE_BIT | TEXTURE_USAGE_COLOR_ATTACHMENT_BIT | TEXTURE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT));
	}
	texture.pending_clear = texture.pending_clear || clear_on_first_use;

	if ((format.usage_bits & (TEXTURE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | TEXTURE_USAGE_DEPTH_RESOLVE_ATTACHMENT_BIT))) {
		texture.read_aspect_flags.set_flag(RDD::TEXTURE_ASPECT_DEPTH_BIT);
		texture.barrier_aspect_flags.set_flag(RDD::TEXTURE_ASPECT_DEPTH_BIT);
		if (format_has_stencil(format.format)) {
			texture.barrier_aspect_flags.set_flag(RDD::TEXTURE_ASPECT_STENCIL_BIT);
		}
	} else {
		texture.read_aspect_flags.set_flag(RDD::TEXTURE_ASPECT_COLOR_BIT);
		texture.barrier_aspect_flags.set_flag(RDD::TEXTURE_ASPECT_COLOR_BIT);
	}

	texture.bound = false;

	// Textures are only assumed to be immutable if they have initial data and none of the other bits that indicate write usage are enabled.
	bool texture_mutable_by_default = texture.usage_flags & (TEXTURE_USAGE_COLOR_ATTACHMENT_BIT | TEXTURE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | TEXTURE_USAGE_DEPTH_RESOLVE_ATTACHMENT_BIT | TEXTURE_USAGE_STORAGE_BIT | TEXTURE_USAGE_STORAGE_ATOMIC_BIT);
	if (data.is_empty() || texture_mutable_by_default) {
		_texture_make_mutable(&texture, RID());
	}

	texture_memory.add(driver->texture_get_allocation_size(texture.driver_id));

	texture.creation_site = p_site;
	RID id = texture_owner.make_rid(texture);
#ifdef DEV_ENABLED
	set_resource_name(id, "RID:" + itos(id.get_id()));
#endif

	if (data.size()) {
		const bool use_general_in_copy_queues = driver->api_trait_get(RDD::API_TRAIT_USE_GENERAL_IN_COPY_QUEUES);
		const RDD::TextureLayout dst_layout = use_general_in_copy_queues ? RDD::TEXTURE_LAYOUT_GENERAL : RDD::TEXTURE_LAYOUT_COPY_DST_OPTIMAL;
		for (uint32_t i = 0; i < format.array_layers; i++) {
			_texture_initialize(id, i, data[i], dst_layout, immediate_flush);
		}

		if (texture.draw_tracker != nullptr) {
			texture.draw_tracker->usage = use_general_in_copy_queues ? RDG::RESOURCE_USAGE_GENERAL : RDG::RESOURCE_USAGE_COPY_TO;
		}
	}

	return id;
}

RID RenderingDevice::texture_create_shared(const TextureView &p_view, RID p_with_texture) {
	Texture *src_texture = texture_owner.get_or_null(p_with_texture);
	ERR_FAIL_NULL_V(src_texture, RID());

	if (src_texture->owner.is_valid()) { // Ahh this is a share. The RenderingDeviceDriver needs the actual owner.
		p_with_texture = src_texture->owner;
		src_texture = texture_owner.get_or_null(src_texture->owner);
		ERR_FAIL_NULL_V(src_texture, RID()); // This is a bug.
	}

	// Create view.

	Texture texture = *src_texture;
	texture.slice_trackers = nullptr;
	texture.shared_fallback = nullptr;

	RDD::TextureView tv;
	bool create_shared = true;
	bool raw_reintepretation = false;
	if (p_view.format_override == DATA_FORMAT_MAX || p_view.format_override == texture.format) {
		tv.format = texture.format;
	} else {
		ERR_FAIL_INDEX_V(p_view.format_override, DATA_FORMAT_MAX, RID());

		ERR_FAIL_COND_V_MSG(!texture.allowed_shared_formats.has(p_view.format_override), RID(),
				"Format override is not in the list of allowed shareable formats for original texture.");
		tv.format = p_view.format_override;
		create_shared = driver->texture_can_make_shared_with_format(texture.driver_id, p_view.format_override, raw_reintepretation);
	}
	tv.swizzle_r = p_view.swizzle_r;
	tv.swizzle_g = p_view.swizzle_g;
	tv.swizzle_b = p_view.swizzle_b;
	tv.swizzle_a = p_view.swizzle_a;

	if (create_shared) {
		texture.driver_id = driver->texture_create_shared(texture.driver_id, tv);
	} else {
		// The regular view will use the same format as the main texture.
		RDD::TextureView regular_view = tv;
		regular_view.format = src_texture->format;
		texture.driver_id = driver->texture_create_shared(texture.driver_id, regular_view);

		// Create the independent texture for the alias.
		RDD::TextureFormat alias_format = texture.texture_format();
		alias_format.format = tv.format;
		alias_format.usage_bits = TEXTURE_USAGE_SAMPLING_BIT | TEXTURE_USAGE_CAN_COPY_TO_BIT;

		_texture_check_shared_fallback(src_texture);
		_texture_check_shared_fallback(&texture);

		texture.shared_fallback->texture = driver->texture_create(alias_format, tv);
		texture.shared_fallback->raw_reinterpretation = raw_reintepretation;
		texture_memory.add(driver->texture_get_allocation_size(texture.shared_fallback->texture));

		RDG::ResourceTracker *tracker = RDG::resource_tracker_create();
		tracker->texture_driver_id = texture.shared_fallback->texture;
		tracker->texture_size = Size2i(texture.width, texture.height);
		tracker->texture_subresources = texture.barrier_range();
		tracker->texture_usage = alias_format.usage_bits;
		tracker->is_discardable = texture.is_discardable;
		tracker->reference_count = 1;
		texture.shared_fallback->texture_tracker = tracker;
		texture.shared_fallback->revision = 0;

		if (raw_reintepretation && src_texture->shared_fallback->buffer.id == 0) {
			// For shared textures of the same size, we create the buffer on the main texture if it doesn't have it already.
			_texture_create_reinterpret_buffer(src_texture);
		}
	}

	ERR_FAIL_COND_V(!texture.driver_id, RID());

	if (texture.draw_tracker != nullptr) {
		texture.draw_tracker->reference_count++;
	}

	texture.owner = p_with_texture;
	RID id = texture_owner.make_rid(texture);
#ifdef DEV_ENABLED
	set_resource_name(id, "RID:" + itos(id.get_id()));
#endif
	_add_dependency(id, p_with_texture);

	return id;
}

RID RenderingDevice::texture_create_from_extension(TextureType p_type, DataFormat p_format, TextureSamples p_samples, BitField<RenderingDevice::TextureUsageBits> p_usage, uint64_t p_image, uint64_t p_width, uint64_t p_height, uint64_t p_depth, uint64_t p_layers, uint64_t p_mipmaps) {
	// This method creates a texture object using a VkImage created by an extension, module or other external source (OpenXR uses this).

	Texture texture;
	texture.type = p_type;
	texture.format = p_format;
	texture.samples = p_samples;
	texture.width = p_width;
	texture.height = p_height;
	texture.depth = p_depth;
	texture.layers = p_layers;
	texture.mipmaps = p_mipmaps;
	texture.usage_flags = p_usage;
	texture.base_mipmap = 0;
	texture.base_layer = 0;
	texture.allowed_shared_formats.push_back(RD::DATA_FORMAT_R8G8B8A8_UNORM);
	texture.allowed_shared_formats.push_back(RD::DATA_FORMAT_R8G8B8A8_SRGB);

	if (p_usage.has_flag(TEXTURE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT) || p_usage.has_flag(TEXTURE_USAGE_DEPTH_RESOLVE_ATTACHMENT_BIT)) {
		texture.read_aspect_flags.set_flag(RDD::TEXTURE_ASPECT_DEPTH_BIT);
		texture.barrier_aspect_flags.set_flag(RDD::TEXTURE_ASPECT_DEPTH_BIT);
		/*if (format_has_stencil(p_format.format)) {
			texture.barrier_aspect_flags.set_flag(RDD::TEXTURE_ASPECT_STENCIL_BIT);
		}*/
	} else {
		texture.read_aspect_flags.set_flag(RDD::TEXTURE_ASPECT_COLOR_BIT);
		texture.barrier_aspect_flags.set_flag(RDD::TEXTURE_ASPECT_COLOR_BIT);
	}

	texture.driver_id = driver->texture_create_from_extension(p_image, p_type, p_format, p_layers, (texture.usage_flags & (TEXTURE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | TEXTURE_USAGE_DEPTH_RESOLVE_ATTACHMENT_BIT)), p_mipmaps);
	ERR_FAIL_COND_V(!texture.driver_id, RID());

	_texture_make_mutable(&texture, RID());

	RID id = texture_owner.make_rid(texture);
#ifdef DEV_ENABLED
	set_resource_name(id, "RID:" + itos(id.get_id()));
#endif

	return id;
}

RID RenderingDevice::texture_create_shared_from_slice(const TextureView &p_view, RID p_with_texture, uint32_t p_layer, uint32_t p_mipmap, uint32_t p_mipmaps, TextureSliceType p_slice_type, uint32_t p_layers) {
	Texture *src_texture = texture_owner.get_or_null(p_with_texture);
	ERR_FAIL_NULL_V(src_texture, RID());

	if (src_texture->owner.is_valid()) { // // Ahh this is a share. The RenderingDeviceDriver needs the actual owner.
		p_with_texture = src_texture->owner;
		src_texture = texture_owner.get_or_null(src_texture->owner);
		ERR_FAIL_NULL_V(src_texture, RID()); // This is a bug.
	}

	ERR_FAIL_COND_V_MSG(p_slice_type == TEXTURE_SLICE_CUBEMAP && (src_texture->type != TEXTURE_TYPE_CUBE && src_texture->type != TEXTURE_TYPE_CUBE_ARRAY), RID(),
			"Can only create a cubemap slice from a cubemap or cubemap array mipmap");

	ERR_FAIL_COND_V_MSG(p_slice_type == TEXTURE_SLICE_3D && src_texture->type != TEXTURE_TYPE_3D, RID(),
			"Can only create a 3D slice from a 3D texture");

	ERR_FAIL_COND_V_MSG(p_slice_type == TEXTURE_SLICE_2D_ARRAY && (src_texture->type != TEXTURE_TYPE_2D_ARRAY), RID(),
			"Can only create an array slice from a 2D array mipmap");

	// Create view.

	ERR_FAIL_UNSIGNED_INDEX_V(p_mipmap, src_texture->mipmaps, RID());
	ERR_FAIL_COND_V(p_mipmap + p_mipmaps > src_texture->mipmaps, RID());
	ERR_FAIL_UNSIGNED_INDEX_V(p_layer, src_texture->layers, RID());

	int slice_layers = 1;
	if (p_layers != 0) {
		ERR_FAIL_COND_V_MSG(p_layers > 1 && p_slice_type != TEXTURE_SLICE_2D_ARRAY, RID(), "layer slicing only supported for 2D arrays");
		ERR_FAIL_COND_V_MSG(p_layer + p_layers > src_texture->layers, RID(), "layer slice is out of bounds");
		slice_layers = p_layers;
	} else if (p_slice_type == TEXTURE_SLICE_2D_ARRAY) {
		ERR_FAIL_COND_V_MSG(p_layer != 0, RID(), "layer must be 0 when obtaining a 2D array mipmap slice");
		slice_layers = src_texture->layers;
	} else if (p_slice_type == TEXTURE_SLICE_CUBEMAP) {
		slice_layers = 6;
	}

	Texture texture = *src_texture;
	texture.slice_trackers = nullptr;
	texture.shared_fallback = nullptr;

	get_image_format_required_size(texture.format, texture.width, texture.height, texture.depth, p_mipmap + 1, &texture.width, &texture.height);
	texture.mipmaps = p_mipmaps;
	texture.layers = slice_layers;
	texture.base_mipmap = p_mipmap;
	texture.base_layer = p_layer;

	if (p_slice_type == TEXTURE_SLICE_2D) {
		texture.type = TEXTURE_TYPE_2D;
	} else if (p_slice_type == TEXTURE_SLICE_3D) {
		texture.type = TEXTURE_TYPE_3D;
	}

	RDD::TextureView tv;
	bool create_shared = true;
	bool raw_reintepretation = false;
	if (p_view.format_override == DATA_FORMAT_MAX || p_view.format_override == texture.format) {
		tv.format = texture.format;
	} else {
		ERR_FAIL_INDEX_V(p_view.format_override, DATA_FORMAT_MAX, RID());

		ERR_FAIL_COND_V_MSG(!texture.allowed_shared_formats.has(p_view.format_override), RID(),
				"Format override is not in the list of allowed shareable formats for original texture.");
		tv.format = p_view.format_override;
		create_shared = driver->texture_can_make_shared_with_format(texture.driver_id, p_view.format_override, raw_reintepretation);
	}

	tv.swizzle_r = p_view.swizzle_r;
	tv.swizzle_g = p_view.swizzle_g;
	tv.swizzle_b = p_view.swizzle_b;
	tv.swizzle_a = p_view.swizzle_a;

	if (p_slice_type == TEXTURE_SLICE_CUBEMAP) {
		ERR_FAIL_COND_V_MSG(p_layer >= src_texture->layers, RID(),
				"Specified layer is invalid for cubemap");
		ERR_FAIL_COND_V_MSG((p_layer % 6) != 0, RID(),
				"Specified layer must be a multiple of 6.");
	}

	if (create_shared) {
		texture.driver_id = driver->texture_create_shared_from_slice(src_texture->driver_id, tv, p_slice_type, p_layer, slice_layers, p_mipmap, p_mipmaps);
	} else {
		// The regular view will use the same format as the main texture.
		RDD::TextureView regular_view = tv;
		regular_view.format = src_texture->format;
		texture.driver_id = driver->texture_create_shared_from_slice(src_texture->driver_id, regular_view, p_slice_type, p_layer, slice_layers, p_mipmap, p_mipmaps);

		// Create the independent texture for the slice.
		RDD::TextureSubresourceRange slice_range = texture.barrier_range();
		slice_range.base_mipmap = 0;
		slice_range.base_layer = 0;

		RDD::TextureFormat slice_format = texture.texture_format();
		slice_format.width = MAX(texture.width >> p_mipmap, 1U);
		slice_format.height = MAX(texture.height >> p_mipmap, 1U);
		slice_format.depth = MAX(texture.depth >> p_mipmap, 1U);
		slice_format.format = tv.format;
		slice_format.usage_bits = TEXTURE_USAGE_SAMPLING_BIT | TEXTURE_USAGE_CAN_COPY_TO_BIT;

		_texture_check_shared_fallback(src_texture);
		_texture_check_shared_fallback(&texture);

		texture.shared_fallback->texture = driver->texture_create(slice_format, tv);
		texture.shared_fallback->raw_reinterpretation = raw_reintepretation;
		texture_memory.add(driver->texture_get_allocation_size(texture.shared_fallback->texture));

		RDG::ResourceTracker *tracker = RDG::resource_tracker_create();
		tracker->texture_driver_id = texture.shared_fallback->texture;
		tracker->texture_size = Size2i(texture.width, texture.height);
		tracker->texture_subresources = slice_range;
		tracker->texture_usage = slice_format.usage_bits;
		tracker->is_discardable = slice_format.is_discardable;
		tracker->reference_count = 1;
		texture.shared_fallback->texture_tracker = tracker;
		texture.shared_fallback->revision = 0;

		if (raw_reintepretation && src_texture->shared_fallback->buffer.id == 0) {
			// For shared texture slices, we create the buffer on the slice if the source texture has no reinterpretation buffer.
			_texture_create_reinterpret_buffer(&texture);
		}
	}

	ERR_FAIL_COND_V(!texture.driver_id, RID());

	const Rect2i slice_rect(p_mipmap, p_layer, p_mipmaps, slice_layers);
	texture.owner = p_with_texture;
	texture.slice_type = p_slice_type;
	texture.slice_rect = slice_rect;

	// If parent is mutable, make slice mutable by default.
	if (src_texture->draw_tracker != nullptr) {
		texture.draw_tracker = nullptr;
		_texture_make_mutable(&texture, RID());
	}

	RID id = texture_owner.make_rid(texture);
#ifdef DEV_ENABLED
	set_resource_name(id, "RID:" + itos(id.get_id()));
#endif
	_add_dependency(id, p_with_texture);

	return id;
}

static _ALWAYS_INLINE_ void _copy_region(uint8_t const *__restrict p_src, uint8_t *__restrict p_dst, uint32_t p_src_x, uint32_t p_src_y, uint32_t p_src_w, uint32_t p_src_h, uint32_t p_src_full_w, uint32_t p_dst_pitch, uint32_t p_unit_size) {
	uint32_t src_offset = (p_src_y * p_src_full_w + p_src_x) * p_unit_size;
	uint32_t dst_offset = 0;
	for (uint32_t y = p_src_h; y > 0; y--) {
		uint8_t const *__restrict src = p_src + src_offset;
		uint8_t *__restrict dst = p_dst + dst_offset;
		for (uint32_t x = p_src_w * p_unit_size; x > 0; x--) {
			*dst = *src;
			src++;
			dst++;
		}
		src_offset += p_src_full_w * p_unit_size;
		dst_offset += p_dst_pitch;
	}
}

static _ALWAYS_INLINE_ void _copy_region_block_or_regular(const uint8_t *p_read_ptr, uint8_t *p_write_ptr, uint32_t p_x, uint32_t p_y, uint32_t p_width, uint32_t p_region_w, uint32_t p_region_h, uint32_t p_block_w, uint32_t p_block_h, uint32_t p_dst_pitch, uint32_t p_pixel_size, uint32_t p_block_size) {
	if (p_block_w != 1 || p_block_h != 1) {
		// Block format.
		uint32_t xb = p_x / p_block_w;
		uint32_t yb = p_y / p_block_h;
		uint32_t wb = p_width / p_block_w;
		uint32_t region_wb = p_region_w / p_block_w;
		uint32_t region_hb = p_region_h / p_block_h;
		_copy_region(p_read_ptr, p_write_ptr, xb, yb, region_wb, region_hb, wb, p_dst_pitch, p_block_size);
	} else {
		// Regular format.
		_copy_region(p_read_ptr, p_write_ptr, p_x, p_y, p_region_w, p_region_h, p_width, p_dst_pitch, p_pixel_size);
	}
}

uint32_t RenderingDevice::_texture_layer_count(Texture *p_texture) const {
	switch (p_texture->type) {
		case TEXTURE_TYPE_CUBE:
		case TEXTURE_TYPE_CUBE_ARRAY:
			return p_texture->layers * 6;
		default:
			return p_texture->layers;
	}
}

uint32_t greatest_common_denominator(uint32_t a, uint32_t b) {
	// Euclidean algorithm.
	uint32_t t;
	while (b != 0) {
		t = b;
		b = a % b;
		a = t;
	}

	return a;
}

uint32_t least_common_multiple(uint32_t a, uint32_t b) {
	if (a == 0 || b == 0) {
		return 0;
	}

	return (a / greatest_common_denominator(a, b)) * b;
}

uint32_t RenderingDevice::_texture_alignment(Texture *p_texture) const {
	uint32_t alignment = get_compressed_image_format_block_byte_size(p_texture->format);
	if (alignment == 1) {
		alignment = get_image_format_pixel_size(p_texture->format);
	}

	return least_common_multiple(alignment, driver->api_trait_get(RDD::API_TRAIT_TEXTURE_TRANSFER_ALIGNMENT));
}

Error RenderingDevice::_texture_initialize(RID p_texture, uint32_t p_layer, const Vector<uint8_t> &p_data, RDD::TextureLayout p_dst_layout, bool p_immediate_flush) {
	Texture *texture = texture_owner.get_or_null(p_texture);
	ERR_FAIL_NULL_V(texture, ERR_INVALID_PARAMETER);

	if (texture->owner != RID()) {
		p_texture = texture->owner;
		texture = texture_owner.get_or_null(texture->owner);
		ERR_FAIL_NULL_V(texture, ERR_BUG); // This is a bug.
	}

	uint32_t layer_count = _texture_layer_count(texture);
	ERR_FAIL_COND_V(p_layer >= layer_count, ERR_INVALID_PARAMETER);

	uint32_t width, height;
	uint32_t tight_mip_size = get_image_format_required_size(texture->format, texture->width, texture->height, texture->depth, texture->mipmaps, &width, &height);
	uint32_t required_size = tight_mip_size;
	uint32_t required_align = _texture_alignment(texture);

	ERR_FAIL_COND_V_MSG(required_size != (uint32_t)p_data.size(), ERR_INVALID_PARAMETER,
			"Required size for texture update (" + itos(required_size) + ") does not match data supplied size (" + itos(p_data.size()) + ").");

	uint32_t block_w, block_h;
	get_compressed_image_format_block_dimensions(texture->format, block_w, block_h);

	uint32_t pixel_size = get_image_format_pixel_size(texture->format);
	uint32_t block_size = get_compressed_image_format_block_byte_size(texture->format);

	// The algorithm operates on two passes, one to figure out the total size the staging buffer will require to allocate and another one where the copy is actually performed.
	uint32_t staging_worker_offset = 0;
	uint32_t staging_local_offset = 0;
	TransferWorker *transfer_worker = nullptr;
	const uint8_t *read_ptr = p_data.ptr();
	uint8_t *write_ptr = nullptr;
	for (uint32_t pass = 0; pass < 2; pass++) {
		const bool copy_pass = (pass == 1);
		if (copy_pass) {
			transfer_worker = _acquire_transfer_worker(staging_local_offset, required_align, staging_worker_offset);
			texture->transfer_worker_index = transfer_worker->index;

			{
				MutexLock lock(transfer_worker->operations_mutex);
				texture->transfer_worker_operation = ++transfer_worker->operations_counter;
			}

			staging_local_offset = 0;

			write_ptr = driver->buffer_map(transfer_worker->staging_buffer);
			ERR_FAIL_NULL_V(write_ptr, ERR_CANT_CREATE);

			if (driver->api_trait_get(RDD::API_TRAIT_HONORS_PIPELINE_BARRIERS)) {
				// Transition the texture to the optimal layout.
				RDD::TextureBarrier tb;
				tb.texture = texture->driver_id;
				tb.dst_access = RDD::BARRIER_ACCESS_COPY_WRITE_BIT;
				tb.prev_layout = RDD::TEXTURE_LAYOUT_UNDEFINED;
				tb.next_layout = p_dst_layout;
				tb.subresources.aspect = texture->barrier_aspect_flags;
				tb.subresources.mipmap_count = texture->mipmaps;
				tb.subresources.base_layer = p_layer;
				tb.subresources.layer_count = 1;
				driver->command_pipeline_barrier(transfer_worker->command_buffer, RDD::PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, RDD::PIPELINE_STAGE_COPY_BIT, {}, {}, tb, {});
			}
		}

		uint32_t mipmap_offset = 0;
		uint32_t logic_width = texture->width;
		uint32_t logic_height = texture->height;
		for (uint32_t mm_i = 0; mm_i < texture->mipmaps; mm_i++) {
			uint32_t depth = 0;
			uint32_t image_total = get_image_format_required_size(texture->format, texture->width, texture->height, texture->depth, mm_i + 1, &width, &height, &depth);

			const uint8_t *read_ptr_mipmap = read_ptr + mipmap_offset;
			tight_mip_size = image_total - mipmap_offset;

			for (uint32_t z = 0; z < depth; z++) {
				if (required_align > 0) {
					uint32_t align_offset = staging_local_offset % required_align;
					if (align_offset != 0) {
						staging_local_offset += required_align - align_offset;
					}
				}

				uint32_t pitch = get_compressed_image_format_pixels_shifted(texture->format, width * pixel_size * block_w);
				uint32_t pitch_step = driver->api_trait_get(RDD::API_TRAIT_TEXTURE_DATA_ROW_PITCH_STEP);
				pitch = STEPIFY(pitch, pitch_step);
				uint32_t to_allocate = get_compressed_image_format_pixels_shifted(texture->format, pitch * height);

				if (copy_pass) {
					const uint8_t *read_ptr_mipmap_layer = read_ptr_mipmap + (tight_mip_size / depth) * z;
					uint64_t staging_buffer_offset = staging_worker_offset + staging_local_offset;
					uint8_t *write_ptr_mipmap_layer = write_ptr + staging_buffer_offset;
					_copy_region_block_or_regular(read_ptr_mipmap_layer, write_ptr_mipmap_layer, 0, 0, width, width, height, block_w, block_h, pitch, pixel_size, block_size);

					RDD::BufferTextureCopyRegion copy_region;
					copy_region.buffer_offset = staging_buffer_offset;
					copy_region.row_pitch = pitch;
					copy_region.texture_subresource.aspect = texture->read_aspect_flags.has_flag(RDD::TEXTURE_ASPECT_DEPTH_BIT) ? RDD::TEXTURE_ASPECT_DEPTH : RDD::TEXTURE_ASPECT_COLOR;
					copy_region.texture_subresource.mipmap = mm_i;
					copy_region.texture_subresource.layer = p_layer;
					copy_region.texture_offset = Vector3i(0, 0, z);
					copy_region.texture_region_size = Vector3i(logic_width, logic_height, 1);
					driver->command_copy_buffer_to_texture(transfer_worker->command_buffer, transfer_worker->staging_buffer, texture->driver_id, p_dst_layout, copy_region);
				}

				staging_local_offset += to_allocate;
			}

			mipmap_offset = image_total;
			logic_width = MAX(1u, logic_width >> 1);
			logic_height = MAX(1u, logic_height >> 1);
		}

		if (copy_pass) {
			driver->buffer_unmap(transfer_worker->staging_buffer);

			// If the texture does not have a tracker, it means it must be transitioned to the sampling state.
			if (texture->draw_tracker == nullptr && driver->api_trait_get(RDD::API_TRAIT_HONORS_PIPELINE_BARRIERS)) {
				RDD::TextureBarrier tb;
				tb.texture = texture->driver_id;
				tb.src_access = RDD::BARRIER_ACCESS_COPY_WRITE_BIT;
				tb.dst_access = RDD::BARRIER_ACCESS_SHADER_READ_BIT; // No draw has a barrier for it: nothing else shows it to them.
				tb.prev_layout = p_dst_layout;
				tb.next_layout = RDD::TEXTURE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
				tb.subresources.aspect = texture->barrier_aspect_flags;
				tb.subresources.mipmap_count = texture->mipmaps;
				tb.subresources.base_layer = p_layer;
				tb.subresources.layer_count = 1;
				transfer_worker->texture_barriers.push_back(tb);
			}

			if (p_immediate_flush) {
				_end_transfer_worker(transfer_worker);
				_submit_transfer_worker(transfer_worker);
				_wait_for_transfer_worker(transfer_worker);
			}

			_release_transfer_worker(transfer_worker);
		}
	}

	return OK;
}

Error RenderingDevice::texture_update(RID p_texture, uint32_t p_layer, const Vector<uint8_t> &p_data) {
	ERR_RENDER_THREAD_GUARD_V(ERR_UNAVAILABLE);

	ERR_FAIL_COND_V_MSG(draw_list.active, ERR_INVALID_PARAMETER, "Updating textures is forbidden during creation of a draw list.");
	ERR_FAIL_COND_V_MSG(compute_list.active, ERR_INVALID_PARAMETER, "Updating textures is forbidden during creation of a compute list.");
	ERR_FAIL_COND_V_MSG(raytracing_list.active, ERR_INVALID_PARAMETER, "Updating textures is forbidden during creation of a raytracing list.");

	Texture *texture = texture_owner.get_or_null(p_texture);
	ERR_FAIL_NULL_V(texture, ERR_INVALID_PARAMETER);

	if (texture->owner != RID()) {
		p_texture = texture->owner;
		texture = texture_owner.get_or_null(texture->owner);
		ERR_FAIL_NULL_V(texture, ERR_BUG); // This is a bug.
	}

	ERR_FAIL_COND_V_MSG(texture->bound, ERR_CANT_ACQUIRE_RESOURCE,
			"Texture can't be updated while a draw list that uses it as part of a framebuffer is being created. Ensure the draw list is finalized (and that the color/depth texture using it is not set to `RenderingDevice.FINAL_ACTION_CONTINUE`) to update this texture.");

	ERR_FAIL_COND_V_MSG(!(texture->usage_flags & TEXTURE_USAGE_CAN_UPDATE_BIT), ERR_INVALID_PARAMETER, "Texture requires the `RenderingDevice.TEXTURE_USAGE_CAN_UPDATE_BIT` to be set to be updatable.");

	uint32_t layer_count = _texture_layer_count(texture);
	ERR_FAIL_COND_V(p_layer >= layer_count, ERR_INVALID_PARAMETER);

	uint32_t width, height;
	uint32_t tight_mip_size = get_image_format_required_size(texture->format, texture->width, texture->height, texture->depth, texture->mipmaps, &width, &height);
	uint32_t required_size = tight_mip_size;
	uint32_t required_align = _texture_alignment(texture);

	ERR_FAIL_COND_V_MSG(required_size != (uint32_t)p_data.size(), ERR_INVALID_PARAMETER,
			"Required size for texture update (" + itos(required_size) + ") does not match data supplied size (" + itos(p_data.size()) + ").");

	// Clear the texture if the driver requires it during its first use.
	_texture_check_pending_clear(p_texture, texture);

	_check_transfer_worker_texture(texture);

	uint32_t block_w, block_h;
	get_compressed_image_format_block_dimensions(texture->format, block_w, block_h);

	uint32_t pixel_size = get_image_format_pixel_size(texture->format);
	uint32_t block_size = get_compressed_image_format_block_byte_size(texture->format);

	uint32_t region_size = texture_upload_region_size_px;

	const uint8_t *read_ptr = p_data.ptr();

	thread_local LocalVector<RDG::RecordedBufferToTextureCopy> command_buffer_to_texture_copies_vector;
	command_buffer_to_texture_copies_vector.clear();

	// Indicate the texture will get modified for the shared texture fallback.
	_texture_update_shared_fallback(p_texture, texture, true);

	uint32_t mipmap_offset = 0;

	uint32_t logic_width = texture->width;
	uint32_t logic_height = texture->height;

	for (uint32_t mm_i = 0; mm_i < texture->mipmaps; mm_i++) {
		uint32_t depth = 0;
		uint32_t image_total = get_image_format_required_size(texture->format, texture->width, texture->height, texture->depth, mm_i + 1, &width, &height, &depth);

		const uint8_t *read_ptr_mipmap = read_ptr + mipmap_offset;
		tight_mip_size = image_total - mipmap_offset;

		for (uint32_t z = 0; z < depth; z++) {
			const uint8_t *read_ptr_mipmap_layer = read_ptr_mipmap + (tight_mip_size / depth) * z;
			for (uint32_t y = 0; y < height; y += region_size) {
				for (uint32_t x = 0; x < width; x += region_size) {
					uint32_t region_w = MIN(region_size, width - x);
					uint32_t region_h = MIN(region_size, height - y);

					uint32_t region_logic_w = MIN(region_size, logic_width - x);
					uint32_t region_logic_h = MIN(region_size, logic_height - y);

					uint32_t region_pitch = get_compressed_image_format_pixels_shifted(texture->format, region_w * pixel_size * block_w);
					uint32_t pitch_step = driver->api_trait_get(RDD::API_TRAIT_TEXTURE_DATA_ROW_PITCH_STEP);
					region_pitch = STEPIFY(region_pitch, pitch_step);
					uint32_t to_allocate = region_pitch * region_h;
					uint32_t alloc_offset = 0, alloc_size = 0;
					StagingRequiredAction required_action;
					Error err = _staging_buffer_allocate(upload_staging_buffers, to_allocate, required_align, alloc_offset, alloc_size, required_action, false);
					ERR_FAIL_COND_V(err, ERR_CANT_CREATE);

					if (!command_buffer_to_texture_copies_vector.is_empty() && required_action == STAGING_REQUIRED_ACTION_FLUSH_AND_STALL_ALL) {
						if (_texture_make_mutable(texture, p_texture)) {
							// The texture must be mutable to be used as a copy destination.
							draw_graph.add_synchronization();
						}

						// If the staging buffer requires flushing everything, we submit the command early and clear the current vector.
						draw_graph.add_texture_update(texture->driver_id, texture->draw_tracker, command_buffer_to_texture_copies_vector);
						command_buffer_to_texture_copies_vector.clear();
					}

					_staging_buffer_execute_required_action(upload_staging_buffers, required_action);

					uint8_t *write_ptr = upload_staging_buffers.blocks[upload_staging_buffers.current].data_ptr + alloc_offset;

					ERR_FAIL_COND_V(region_w % block_w, ERR_BUG);
					ERR_FAIL_COND_V(region_h % block_h, ERR_BUG);

					_copy_region_block_or_regular(read_ptr_mipmap_layer, write_ptr, x, y, width, region_w, region_h, block_w, block_h, region_pitch, pixel_size, block_size);

					RDD::BufferTextureCopyRegion copy_region;
					copy_region.buffer_offset = alloc_offset;
					copy_region.row_pitch = region_pitch;
					copy_region.texture_subresource.aspect = texture->read_aspect_flags.has_flag(RDD::TEXTURE_ASPECT_DEPTH_BIT) ? RDD::TEXTURE_ASPECT_DEPTH : RDD::TEXTURE_ASPECT_COLOR;
					copy_region.texture_subresource.mipmap = mm_i;
					copy_region.texture_subresource.layer = p_layer;
					copy_region.texture_offset = Vector3i(x, y, z);
					copy_region.texture_region_size = Vector3i(region_logic_w, region_logic_h, 1);

					RDG::RecordedBufferToTextureCopy buffer_to_texture_copy;
					buffer_to_texture_copy.from_buffer = upload_staging_buffers.blocks[upload_staging_buffers.current].driver_id;
					buffer_to_texture_copy.region = copy_region;
					command_buffer_to_texture_copies_vector.push_back(buffer_to_texture_copy);

					upload_staging_buffers.blocks.write[upload_staging_buffers.current].fill_amount = alloc_offset + alloc_size;
				}
			}
		}

		mipmap_offset = image_total;
		logic_width = MAX(1u, logic_width >> 1);
		logic_height = MAX(1u, logic_height >> 1);
	}

	if (_texture_make_mutable(texture, p_texture)) {
		// The texture must be mutable to be used as a copy destination.
		draw_graph.add_synchronization();
	}

	draw_graph.add_texture_update(texture->driver_id, texture->draw_tracker, command_buffer_to_texture_copies_vector);

	return OK;
}

void RenderingDevice::_texture_check_shared_fallback(Texture *p_texture) {
	if (p_texture->shared_fallback == nullptr) {
		p_texture->shared_fallback = memnew(Texture::SharedFallback);
	}
}

void RenderingDevice::_texture_update_shared_fallback(RID p_texture_rid, Texture *p_texture, bool p_for_writing) {
	if (p_texture->shared_fallback == nullptr) {
		// This texture does not use any of the shared texture fallbacks.
		return;
	}

	if (p_texture->owner.is_valid()) {
		Texture *owner_texture = texture_owner.get_or_null(p_texture->owner);
		ERR_FAIL_NULL(owner_texture);
		if (p_for_writing) {
			// Only the main texture is used for writing when using the shared fallback.
			owner_texture->shared_fallback->revision++;
		} else if (p_texture->shared_fallback->revision != owner_texture->shared_fallback->revision) {
			// Copy the contents of the main texture into the shared texture fallback slice. Update the revision.
			_texture_copy_shared(p_texture->owner, owner_texture, p_texture_rid, p_texture);
			p_texture->shared_fallback->revision = owner_texture->shared_fallback->revision;
		}
	} else if (p_for_writing) {
		// Increment the revision of the texture so shared texture fallback slices must be updated.
		p_texture->shared_fallback->revision++;
	}
}

void RenderingDevice::_texture_free_shared_fallback(Texture *p_texture) {
	if (p_texture->shared_fallback != nullptr) {
		if (p_texture->shared_fallback->texture_tracker != nullptr) {
			RDG::resource_tracker_free(p_texture->shared_fallback->texture_tracker);
		}

		if (p_texture->shared_fallback->buffer_tracker != nullptr) {
			RDG::resource_tracker_free(p_texture->shared_fallback->buffer_tracker);
		}

		if (p_texture->shared_fallback->texture.id != 0) {
			texture_memory.sub(driver->texture_get_allocation_size(p_texture->shared_fallback->texture));
			driver->texture_free(p_texture->shared_fallback->texture);
		}

		if (p_texture->shared_fallback->buffer.id != 0) {
			buffer_memory.sub(driver->buffer_get_allocation_size(p_texture->shared_fallback->buffer));
			driver->buffer_free(p_texture->shared_fallback->buffer);
		}

		memdelete(p_texture->shared_fallback);
		p_texture->shared_fallback = nullptr;
	}
}

void RenderingDevice::_texture_copy_shared(RID p_src_texture_rid, Texture *p_src_texture, RID p_dst_texture_rid, Texture *p_dst_texture) {
	// The only type of copying allowed is from the main texture to the slice texture, as slice textures are not allowed to be used for writing when using this fallback.
	DEV_ASSERT(p_src_texture != nullptr);
	DEV_ASSERT(p_dst_texture != nullptr);
	DEV_ASSERT(p_src_texture->owner.is_null());
	DEV_ASSERT(p_dst_texture->owner == p_src_texture_rid);

	bool src_made_mutable = _texture_make_mutable(p_src_texture, p_src_texture_rid);
	bool dst_made_mutable = _texture_make_mutable(p_dst_texture, p_dst_texture_rid);
	if (src_made_mutable || dst_made_mutable) {
		draw_graph.add_synchronization();
	}

	if (p_dst_texture->shared_fallback->raw_reinterpretation) {
		// If one of the textures is a main texture and they have a reinterpret buffer, we prefer using that as it's guaranteed to be big enough to hold
		// anything and it's how the shared textures that don't use slices are created.
		bool src_has_buffer = p_src_texture->shared_fallback->buffer.id != 0;
		bool dst_has_buffer = p_dst_texture->shared_fallback->buffer.id != 0;
		bool from_src = p_src_texture->owner.is_null() && src_has_buffer;
		bool from_dst = p_dst_texture->owner.is_null() && dst_has_buffer;
		if (!from_src && !from_dst) {
			// If neither texture passed the condition, we just pick whichever texture has a reinterpretation buffer.
			from_src = src_has_buffer;
			from_dst = dst_has_buffer;
		}

		// Pick the buffer and tracker to use from the right texture.
		RDD::BufferID shared_buffer;
		RDG::ResourceTracker *shared_buffer_tracker = nullptr;
		if (from_src) {
			shared_buffer = p_src_texture->shared_fallback->buffer;
			shared_buffer_tracker = p_src_texture->shared_fallback->buffer_tracker;
		} else if (from_dst) {
			shared_buffer = p_dst_texture->shared_fallback->buffer;
			shared_buffer_tracker = p_dst_texture->shared_fallback->buffer_tracker;
		} else {
			DEV_ASSERT(false && "This path should not be reachable.");
		}

		// Copying each mipmap from main texture to a buffer and then to the slice texture.
		thread_local LocalVector<RDD::BufferTextureCopyRegion> get_data_vector;
		thread_local LocalVector<RDG::RecordedBufferToTextureCopy> update_vector;
		get_data_vector.clear();
		update_vector.clear();

		uint32_t buffer_size = 0;
		uint32_t transfer_alignment = driver->api_trait_get(RDD::API_TRAIT_TEXTURE_TRANSFER_ALIGNMENT);

		for (uint32_t i = 0; i < p_dst_texture->layers; i++) {
			for (uint32_t j = 0; j < p_dst_texture->mipmaps; j++) {
				// FIXME: When using reinterpretation buffers, the only texture aspect supported is color. Depth or stencil contents won't get copied.
				RDD::TextureSubresource texture_subresource;
				texture_subresource.aspect = RDD::TEXTURE_ASPECT_COLOR;
				texture_subresource.layer = i;
				texture_subresource.mipmap = j;

				RDD::TextureCopyableLayout copyable_layout;
				driver->texture_get_copyable_layout(p_dst_texture->shared_fallback->texture, texture_subresource, &copyable_layout);

				uint32_t mipmap = p_dst_texture->base_mipmap + j;

				RDD::BufferTextureCopyRegion get_data_region;
				get_data_region.buffer_offset = STEPIFY(buffer_size, transfer_alignment);
				get_data_region.row_pitch = copyable_layout.row_pitch;
				get_data_region.texture_subresource.aspect = RDD::TEXTURE_ASPECT_COLOR;
				get_data_region.texture_subresource.layer = p_dst_texture->base_layer + i;
				get_data_region.texture_subresource.mipmap = mipmap;
				get_data_region.texture_region_size.x = MAX(1U, p_src_texture->width >> mipmap);
				get_data_region.texture_region_size.y = MAX(1U, p_src_texture->height >> mipmap);
				get_data_region.texture_region_size.z = MAX(1U, p_src_texture->depth >> mipmap);
				get_data_vector.push_back(get_data_region);

				RDG::RecordedBufferToTextureCopy update_copy;
				update_copy.from_buffer = shared_buffer;
				update_copy.region.buffer_offset = get_data_region.buffer_offset;
				update_copy.region.row_pitch = get_data_region.row_pitch;
				update_copy.region.texture_subresource.aspect = RDD::TEXTURE_ASPECT_COLOR;
				update_copy.region.texture_subresource.layer = texture_subresource.layer;
				update_copy.region.texture_subresource.mipmap = texture_subresource.mipmap;
				update_copy.region.texture_region_size.x = get_data_region.texture_region_size.x;
				update_copy.region.texture_region_size.y = get_data_region.texture_region_size.y;
				update_copy.region.texture_region_size.z = get_data_region.texture_region_size.z;
				update_vector.push_back(update_copy);

				buffer_size = get_data_region.buffer_offset + copyable_layout.size;
			}
		}

		DEV_ASSERT(buffer_size <= driver->buffer_get_allocation_size(shared_buffer));

		draw_graph.add_texture_get_data(p_src_texture->driver_id, p_src_texture->draw_tracker, shared_buffer, get_data_vector, shared_buffer_tracker);
		draw_graph.add_texture_update(p_dst_texture->shared_fallback->texture, p_dst_texture->shared_fallback->texture_tracker, update_vector, shared_buffer_tracker);
	} else {
		// Raw reinterpretation is not required. Use a regular texture copy.
		RDD::TextureCopyRegion copy_region;
		copy_region.src_subresources.aspect = p_src_texture->read_aspect_flags;
		copy_region.src_subresources.base_layer = p_dst_texture->base_layer;
		copy_region.src_subresources.layer_count = p_dst_texture->layers;
		copy_region.dst_subresources.aspect = p_dst_texture->read_aspect_flags;
		copy_region.dst_subresources.base_layer = 0;
		copy_region.dst_subresources.layer_count = copy_region.src_subresources.layer_count;

		// Copying each mipmap from main texture to to the slice texture.
		thread_local LocalVector<RDG::TextureCopy> copies;
		copies.clear();
		for (uint32_t i = 0; i < p_dst_texture->mipmaps; i++) {
			uint32_t mipmap = p_dst_texture->base_mipmap + i;
			copy_region.src_subresources.mipmap = mipmap;
			copy_region.dst_subresources.mipmap = i;
			copy_region.size.x = MAX(1U, p_src_texture->width >> mipmap);
			copy_region.size.y = MAX(1U, p_src_texture->height >> mipmap);
			copy_region.size.z = MAX(1U, p_src_texture->depth >> mipmap);
			copies.push_back({ p_src_texture->driver_id, copy_region });
		}

		draw_graph.add_texture_copies(copies, p_src_texture->draw_tracker, p_dst_texture->shared_fallback->texture, p_dst_texture->shared_fallback->texture_tracker);
	}
}

void RenderingDevice::_texture_create_reinterpret_buffer(Texture *p_texture) {
	uint64_t row_pitch_step = driver->api_trait_get(RDD::API_TRAIT_TEXTURE_DATA_ROW_PITCH_STEP);
	uint64_t transfer_alignment = driver->api_trait_get(RDD::API_TRAIT_TEXTURE_TRANSFER_ALIGNMENT);
	uint32_t pixel_bytes = get_image_format_pixel_size(p_texture->format);
	uint32_t row_pitch = STEPIFY(p_texture->width * pixel_bytes, row_pitch_step);
	uint64_t buffer_size = STEPIFY(pixel_bytes * row_pitch * p_texture->height * p_texture->depth, transfer_alignment);
	p_texture->shared_fallback->buffer = driver->buffer_create(buffer_size, RDD::BUFFER_USAGE_TRANSFER_FROM_BIT | RDD::BUFFER_USAGE_TRANSFER_TO_BIT, RDD::MEMORY_ALLOCATION_TYPE_GPU, frames_drawn);
	buffer_memory.add(driver->buffer_get_allocation_size(p_texture->shared_fallback->buffer));

	RDG::ResourceTracker *tracker = RDG::resource_tracker_create();
	tracker->buffer_driver_id = p_texture->shared_fallback->buffer;
	p_texture->shared_fallback->buffer_tracker = tracker;
}

uint32_t RenderingDevice::_texture_vrs_method_to_usage_bits() const {
	switch (vrs_method) {
		case VRS_METHOD_FRAGMENT_SHADING_RATE:
			return RDD::TEXTURE_USAGE_VRS_FRAGMENT_SHADING_RATE_BIT;
		case VRS_METHOD_FRAGMENT_DENSITY_MAP:
			return RDD::TEXTURE_USAGE_VRS_FRAGMENT_DENSITY_MAP_BIT;
		default:
			return 0;
	}
}

void RenderingDevice::_texture_ensure_shareable_format(RID p_texture, const DataFormat &p_shareable_format) {
	Texture *texture = texture_owner.get_or_null(p_texture);
	ERR_FAIL_NULL(texture);
	if (!texture->allowed_shared_formats.has(p_shareable_format)) {
		texture->allowed_shared_formats.push_back(p_shareable_format);
	}
}

void RenderingDevice::_texture_check_pending_clear(RID p_texture_rid, Texture *p_texture) {
	DEV_ASSERT(p_texture != nullptr);

	if (!p_texture->pending_clear) {
		return;
	}

	bool clear = true;
	p_texture->pending_clear = false;

	if (p_texture->owner.is_valid()) {
		// Check the owner texture instead if it exists.
		p_texture_rid = p_texture->owner;
		p_texture = texture_owner.get_or_null(p_texture_rid);
		clear = p_texture->pending_clear;
	}

	if (p_texture != nullptr && clear) {
		if (p_texture->usage_flags & (TEXTURE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | TEXTURE_USAGE_DEPTH_RESOLVE_ATTACHMENT_BIT)) {
			_texture_clear_depth_stencil(p_texture_rid, p_texture, 0.0f, 0, 0, p_texture->mipmaps, 0, p_texture->layers);
		} else {
			_texture_clear_color(p_texture_rid, p_texture, Color(), 0, p_texture->mipmaps, 0, p_texture->layers);
		}
		p_texture->pending_clear = false;
	}
}

void RenderingDevice::_texture_clear_color(RID p_texture_rid, Texture *p_texture, const Color &p_color, uint32_t p_base_mipmap, uint32_t p_mipmaps, uint32_t p_base_layer, uint32_t p_layers) {
	_check_transfer_worker_texture(p_texture);

	RDD::TextureSubresourceRange range;
	range.aspect = RDD::TEXTURE_ASPECT_COLOR_BIT;
	range.base_mipmap = p_texture->base_mipmap + p_base_mipmap;
	range.mipmap_count = p_mipmaps;
	range.base_layer = p_texture->base_layer + p_base_layer;
	range.layer_count = p_layers;

	// Indicate the texture will get modified for the shared texture fallback.
	_texture_update_shared_fallback(p_texture_rid, p_texture, true);

	if (_texture_make_mutable(p_texture, p_texture_rid)) {
		// The texture must be mutable to be used as a clear destination.
		draw_graph.add_synchronization();
	}

	draw_graph.add_texture_clear_color(p_texture->driver_id, p_texture->draw_tracker, p_color, range);
}

void RenderingDevice::_texture_clear_depth_stencil(RID p_texture_rid, Texture *p_texture, float p_depth, uint8_t p_stencil, uint32_t p_base_mipmap, uint32_t p_mipmaps, uint32_t p_base_layer, uint32_t p_layers) {
	_check_transfer_worker_texture(p_texture);

	RDD::TextureSubresourceRange range;
	if (format_has_depth(p_texture->format)) {
		range.aspect.set_flag(RDD::TEXTURE_ASPECT_DEPTH_BIT);
	}
	if (format_has_stencil(p_texture->format)) {
		range.aspect.set_flag(RDD::TEXTURE_ASPECT_STENCIL_BIT);
	}
	range.base_mipmap = p_texture->base_mipmap + p_base_mipmap;
	range.mipmap_count = p_mipmaps;
	range.base_layer = p_texture->base_layer + p_base_layer;
	range.layer_count = p_layers;

	// Indicate the texture will get modified for the shared texture fallback.
	_texture_update_shared_fallback(p_texture_rid, p_texture, true);

	if (_texture_make_mutable(p_texture, p_texture_rid)) {
		// The texture must be mutable to be used as a clear destination.
		draw_graph.add_synchronization();
	}

	draw_graph.add_texture_clear_depth_stencil(p_texture->driver_id, p_texture->draw_tracker, p_depth, p_stencil, range);
}

Vector<uint8_t> RenderingDevice::texture_get_data(RID p_texture, uint32_t p_layer) {
	ERR_RENDER_THREAD_GUARD_V(Vector<uint8_t>());

	Texture *tex = texture_owner.get_or_null(p_texture);
	ERR_FAIL_NULL_V(tex, Vector<uint8_t>());

	ERR_FAIL_COND_V_MSG(tex->bound, Vector<uint8_t>(),
			"Texture can't be retrieved while a draw list that uses it as part of a framebuffer is being created. Ensure the draw list is finalized (and that the color/depth texture using it is not set to `RenderingDevice.FINAL_ACTION_CONTINUE`) to retrieve this texture.");
	ERR_FAIL_COND_V_MSG(!(tex->usage_flags & TEXTURE_USAGE_CAN_COPY_FROM_BIT), Vector<uint8_t>(),
			"Texture requires the `RenderingDevice.TEXTURE_USAGE_CAN_COPY_FROM_BIT` to be set to be retrieved.");

	ERR_FAIL_COND_V(p_layer >= tex->layers, Vector<uint8_t>());

	// Clear the texture if the driver requires it during its first use.
	_texture_check_pending_clear(p_texture, tex);

	_check_transfer_worker_texture(tex);

	if (tex->usage_flags & TEXTURE_USAGE_CPU_READ_BIT) {
		return driver->texture_get_data(tex->driver_id, p_layer);
	} else {
		RDD::TextureAspect aspect = tex->read_aspect_flags.has_flag(RDD::TEXTURE_ASPECT_DEPTH_BIT) ? RDD::TEXTURE_ASPECT_DEPTH : RDD::TEXTURE_ASPECT_COLOR;
		uint32_t mip_alignment = driver->api_trait_get(RDD::API_TRAIT_TEXTURE_TRANSFER_ALIGNMENT);
		uint32_t buffer_size = 0;

		thread_local LocalVector<RDD::TextureCopyableLayout> mip_layouts;
		thread_local LocalVector<RDD::BufferTextureCopyRegion> copy_regions;
		mip_layouts.resize(tex->mipmaps);
		copy_regions.resize(tex->mipmaps);

		for (uint32_t i = 0; i < tex->mipmaps; i++) {
			RDD::TextureSubresource subres;
			subres.aspect = aspect;
			subres.layer = p_layer;
			subres.mipmap = i;

			RDD::TextureCopyableLayout &mip_layout = mip_layouts[i];
			driver->texture_get_copyable_layout(tex->driver_id, subres, &mip_layout);

			uint32_t mip_offset = STEPIFY(buffer_size, mip_alignment);
			buffer_size = mip_offset + mip_layout.size;

			RDD::BufferTextureCopyRegion &copy_region = copy_regions[i];
			copy_region.buffer_offset = mip_offset;
			copy_region.row_pitch = mip_layout.row_pitch;
			copy_region.texture_subresource.aspect = aspect;
			copy_region.texture_subresource.mipmap = i;
			copy_region.texture_subresource.layer = p_layer;
			copy_region.texture_region_size.x = MAX(1u, tex->width >> i);
			copy_region.texture_region_size.y = MAX(1u, tex->height >> i);
			copy_region.texture_region_size.z = MAX(1u, tex->depth >> i);
		}

		RDD::BufferID tmp_buffer = driver->buffer_create(buffer_size, RDD::BUFFER_USAGE_TRANSFER_TO_BIT, RDD::MEMORY_ALLOCATION_TYPE_CPU, frames_drawn);
		ERR_FAIL_COND_V(!tmp_buffer, Vector<uint8_t>());

		if (_texture_make_mutable(tex, p_texture)) {
			// The texture must be mutable to be used as a copy source due to layout transitions.
			draw_graph.add_synchronization();
		}

		draw_graph.add_texture_get_data(tex->driver_id, tex->draw_tracker, tmp_buffer, copy_regions);

		// Flush everything so memory can be safely mapped.
		{
			SlowGpuWait gpu_wait("texture_get_data (synchronous readback)", buffer_size);
			_flush_and_stall_for_all_frames();
		}

		const uint8_t *read_ptr = driver->buffer_map(tmp_buffer);
		ERR_FAIL_NULL_V(read_ptr, Vector<uint8_t>());

		uint32_t block_w = 0;
		uint32_t block_h = 0;
		get_compressed_image_format_block_dimensions(tex->format, block_w, block_h);

		Vector<uint8_t> buffer_data;
		uint32_t tight_buffer_size = get_image_format_required_size(tex->format, tex->width, tex->height, tex->depth, tex->mipmaps);
		buffer_data.resize(tight_buffer_size);

		uint8_t *write_ptr = buffer_data.ptrw();

		for (uint32_t i = 0; i < tex->mipmaps; i++) {
			uint32_t width = 0, height = 0, depth = 0;

			uint32_t tight_mip_size = get_image_format_required_size(
					tex->format,
					MAX(1u, tex->width >> i),
					MAX(1u, tex->height >> i),
					MAX(1u, tex->depth >> i),
					1,
					&width,
					&height,
					&depth);

			uint32_t row_count = (height / block_h) * depth;
			uint32_t tight_row_pitch = tight_mip_size / row_count;

			const uint8_t *rp = read_ptr + copy_regions[i].buffer_offset;
			uint32_t row_pitch = mip_layouts[i].row_pitch;

			if (tight_row_pitch == row_pitch) {
				// Same row pitch, we can copy directly.
				memcpy(write_ptr, rp, tight_mip_size);
				write_ptr += tight_mip_size;
			} else {
				// Copy row-by-row to erase padding.
				for (uint32_t j = 0; j < row_count; j++) {
					memcpy(write_ptr, rp, tight_row_pitch);
					rp += row_pitch;
					write_ptr += tight_row_pitch;
				}
			}
		}

		driver->buffer_unmap(tmp_buffer);
		driver->buffer_free(tmp_buffer);

		return buffer_data;
	}
}

Error RenderingDevice::texture_get_data_async(RID p_texture, uint32_t p_layer, const Callable &p_callback) {
	ERR_RENDER_THREAD_GUARD_V(ERR_UNAVAILABLE);

	Texture *tex = texture_owner.get_or_null(p_texture);
	ERR_FAIL_NULL_V(tex, ERR_INVALID_PARAMETER);

	ERR_FAIL_COND_V_MSG(tex->bound, ERR_INVALID_PARAMETER, "Texture can't be retrieved while a draw list that uses it as part of a framebuffer is being created. Ensure the draw list is finalized (and that the color/depth texture using it is not set to `RenderingDevice.FINAL_ACTION_CONTINUE`) to retrieve this texture.");
	ERR_FAIL_COND_V_MSG(!(tex->usage_flags & TEXTURE_USAGE_CAN_COPY_FROM_BIT), ERR_INVALID_PARAMETER, "Texture requires the `RenderingDevice.TEXTURE_USAGE_CAN_COPY_FROM_BIT` to be set to be retrieved.");
	ERR_FAIL_COND_V(p_layer >= tex->layers, ERR_INVALID_PARAMETER);

	if (downloads_landing) {
		downloads_asked_landing.push_back({ p_texture, p_callback, p_layer, 0, true });
		return OK;
	}

	// Clear the texture if the driver requires it during its first use.
	_texture_check_pending_clear(p_texture, tex);

	_check_transfer_worker_texture(tex);

	if (_texture_make_mutable(tex, p_texture)) {
		// The texture must be mutable to be used as a copy source due to layout transitions.
		draw_graph.add_synchronization();
	}

	TextureGetDataRequest get_data_request;
	get_data_request.callback = p_callback;
	get_data_request.frame_local_index = frames[frame].download_buffer_texture_copy_regions.size();
	get_data_request.width = tex->width;
	get_data_request.height = tex->height;
	get_data_request.depth = tex->depth;
	get_data_request.format = tex->format;
	get_data_request.mipmaps = tex->mipmaps;

	uint32_t block_w, block_h;
	get_compressed_image_format_block_dimensions(tex->format, block_w, block_h);

	uint32_t w, h, d;
	uint32_t pixel_size = get_image_format_pixel_size(tex->format);
	uint32_t required_align = driver->api_trait_get(RDD::API_TRAIT_TEXTURE_TRANSFER_ALIGNMENT);
	uint32_t pitch_step = driver->api_trait_get(RDD::API_TRAIT_TEXTURE_DATA_ROW_PITCH_STEP);
	uint32_t region_size = texture_download_region_size_px;
	uint32_t logic_w = tex->width;
	uint32_t logic_h = tex->height;
	uint32_t mipmap_offset = 0;
	uint32_t block_write_offset;
	uint32_t block_write_amount;
	StagingRequiredAction required_action;
	for (uint32_t i = 0; i < tex->mipmaps; i++) {
		uint32_t image_total = get_image_format_required_size(tex->format, tex->width, tex->height, tex->depth, i + 1, &w, &h, &d);
		uint32_t tight_mip_size = image_total - mipmap_offset;
		for (uint32_t z = 0; z < d; z++) {
			for (uint32_t y = 0; y < h; y += region_size) {
				for (uint32_t x = 0; x < w; x += region_size) {
					uint32_t region_w = MIN(region_size, w - x);
					uint32_t region_h = MIN(region_size, h - y);
					ERR_FAIL_COND_V(region_w % block_w, ERR_BUG);
					ERR_FAIL_COND_V(region_h % block_h, ERR_BUG);

					uint32_t region_logic_w = MIN(region_size, logic_w - x);
					uint32_t region_logic_h = MIN(region_size, logic_h - y);
					uint32_t region_pitch = get_compressed_image_format_pixels_shifted(tex->format, region_w * pixel_size * block_w);
					region_pitch = STEPIFY(region_pitch, pitch_step);

					uint32_t to_allocate = region_pitch * region_h;
					Error err = _staging_buffer_allocate(download_staging_buffers, to_allocate, required_align, block_write_offset, block_write_amount, required_action, false);
					ERR_FAIL_COND_V(err, ERR_CANT_CREATE);

					const bool flush_all = required_action == STAGING_REQUIRED_ACTION_FLUSH_AND_STALL_ALL;
					const bool flush_frames = get_data_request.frame_local_count > 0 && flush_all;
					if (flush_frames) {
						for (uint32_t j = 0; j < get_data_request.frame_local_count; j++) {
							uint32_t local_index = get_data_request.frame_local_index + j;
							draw_graph.add_texture_get_data(tex->driver_id, tex->draw_tracker, frames[frame].download_texture_staging_buffers[local_index], frames[frame].download_buffer_texture_copy_regions[local_index]);
						}

						// As in buffer_get_data_async(): the wait below reads out what the staging memory holds of this texture.
						TextureGetDataRequest part = get_data_request;
						part.callback = Callable();
						frames[frame].download_texture_get_data_requests.push_back(part);
					}

					_staging_buffer_execute_required_action(download_staging_buffers, required_action);

					if (flush_frames) {
						get_data_request.landed = download_landed;
						download_landed = Vector<uint8_t>();
						get_data_request.frame_local_count = 0;
					}
					if (flush_all) {
						get_data_request.frame_local_index = frames[frame].download_buffer_texture_copy_regions.size(); // The wait emptied them.
					}

					RDD::BufferTextureCopyRegion copy_region;
					copy_region.buffer_offset = block_write_offset;
					copy_region.row_pitch = region_pitch;
					copy_region.texture_subresource.aspect = tex->read_aspect_flags.has_flag(RDD::TEXTURE_ASPECT_DEPTH_BIT) ? RDD::TEXTURE_ASPECT_DEPTH : RDD::TEXTURE_ASPECT_COLOR;
					copy_region.texture_subresource.mipmap = i;
					copy_region.texture_subresource.layer = p_layer;
					copy_region.texture_offset = Vector3i(x, y, z);
					copy_region.texture_region_size = Vector3i(region_logic_w, region_logic_h, 1);
					frames[frame].download_texture_staging_buffers.push_back(download_staging_buffers.blocks[download_staging_buffers.current].driver_id);
					frames[frame].download_buffer_texture_copy_regions.push_back(copy_region);
					frames[frame].download_texture_mipmap_offsets.push_back(mipmap_offset + (tight_mip_size / d) * z);
					get_data_request.frame_local_count++;

					download_staging_buffers.blocks.write[download_staging_buffers.current].fill_amount = block_write_offset + block_write_amount;
				}
			}
		}

		mipmap_offset = image_total;
		logic_w = MAX(1u, logic_w >> 1);
		logic_h = MAX(1u, logic_h >> 1);
	}

	if (get_data_request.frame_local_count > 0) {
		for (uint32_t i = 0; i < get_data_request.frame_local_count; i++) {
			uint32_t local_index = get_data_request.frame_local_index + i;
			draw_graph.add_texture_get_data(tex->driver_id, tex->draw_tracker, frames[frame].download_texture_staging_buffers[local_index], frames[frame].download_buffer_texture_copy_regions[local_index]);
		}

		frames[frame].download_texture_get_data_requests.push_back(get_data_request);
	}

	return OK;
}

bool RenderingDevice::texture_is_shared(RID p_texture) {
	ERR_RENDER_THREAD_GUARD_V(false);

	Texture *tex = texture_owner.get_or_null(p_texture);
	ERR_FAIL_NULL_V(tex, false);
	return tex->owner.is_valid();
}

bool RenderingDevice::texture_is_valid(RID p_texture) {
	ERR_RENDER_THREAD_GUARD_V(false);

	return texture_owner.owns(p_texture);
}

RD::TextureFormat RenderingDevice::texture_get_format(RID p_texture) {
	ERR_RENDER_THREAD_GUARD_V(TextureFormat());

	Texture *tex = texture_owner.get_or_null(p_texture);
	ERR_FAIL_NULL_V(tex, TextureFormat());

	TextureFormat tf;

	tf.format = tex->format;
	tf.width = tex->width;
	tf.height = tex->height;
	tf.depth = tex->depth;
	tf.array_layers = tex->layers;
	tf.mipmaps = tex->mipmaps;
	tf.texture_type = tex->type;
	tf.samples = tex->samples;
	tf.usage_bits = tex->usage_flags;
	tf.shareable_formats = tex->allowed_shared_formats;
	tf.is_resolve_buffer = tex->is_resolve_buffer;
	tf.is_discardable = tex->is_discardable;

	return tf;
}

Size2i RenderingDevice::texture_size(RID p_texture) {
	ERR_RENDER_THREAD_GUARD_V(Size2i());

	Texture *tex = texture_owner.get_or_null(p_texture);
	ERR_FAIL_NULL_V(tex, Size2i());
	return Size2i(tex->width, tex->height);
}

#ifndef DISABLE_DEPRECATED
uint64_t RenderingDevice::texture_get_native_handle(RID p_texture) {
	return get_driver_resource(DRIVER_RESOURCE_TEXTURE, p_texture);
}
#endif

Error RenderingDevice::texture_copy(RID p_from_texture, RID p_to_texture, const Vector3 &p_from, const Vector3 &p_to, const Vector3 &p_size, uint32_t p_src_mipmap, uint32_t p_dst_mipmap, uint32_t p_src_layer, uint32_t p_dst_layer) {
	const TextureCopyRegion copy = { p_from_texture, p_from, p_to, p_size, p_src_mipmap, p_dst_mipmap, p_src_layer, p_dst_layer };
	return texture_copy_regions(p_to_texture, Span<TextureCopyRegion>(&copy, 1));
}

Error RenderingDevice::texture_copy_regions(RID p_to_texture, Span<TextureCopyRegion> p_copies) {
	ERR_RENDER_THREAD_GUARD_V(ERR_UNAVAILABLE);
	ERR_FAIL_COND_V(p_copies.is_empty(), ERR_INVALID_PARAMETER);

	Texture *dst_tex = texture_owner.get_or_null(p_to_texture);
	ERR_FAIL_NULL_V(dst_tex, ERR_INVALID_PARAMETER);

	ERR_FAIL_COND_V_MSG(dst_tex->bound, ERR_INVALID_PARAMETER,
			"Destination texture can't be copied while a draw list that uses it as part of a framebuffer is being created. Ensure the draw list is finalized (and that the color/depth texture using it is not set to `RenderingDevice.FINAL_ACTION_CONTINUE`) to copy this texture.");
	ERR_FAIL_COND_V_MSG(!(dst_tex->usage_flags & TEXTURE_USAGE_CAN_COPY_TO_BIT), ERR_INVALID_PARAMETER,
			"Destination texture requires the `RenderingDevice.TEXTURE_USAGE_CAN_COPY_TO_BIT` to be set to be retrieved.");

	// Every region is checked before the first is recorded.
	for (const TextureCopyRegion &copy : p_copies) {
		Texture *src_tex = texture_owner.get_or_null(copy.from_texture);
		ERR_FAIL_NULL_V(src_tex, ERR_INVALID_PARAMETER);

		ERR_FAIL_COND_V_MSG(src_tex->bound, ERR_INVALID_PARAMETER,
				"Source texture can't be copied while a draw list that uses it as part of a framebuffer is being created. Ensure the draw list is finalized (and that the color/depth texture using it is not set to `RenderingDevice.FINAL_ACTION_CONTINUE`) to copy this texture.");
		ERR_FAIL_COND_V_MSG(!(src_tex->usage_flags & TEXTURE_USAGE_CAN_COPY_FROM_BIT), ERR_INVALID_PARAMETER,
				"Source texture requires the `RenderingDevice.TEXTURE_USAGE_CAN_COPY_FROM_BIT` to be set to be retrieved.");

		ERR_FAIL_COND_V(copy.size.x == 0, ERR_INVALID_PARAMETER);
		ERR_FAIL_COND_V(copy.size.y == 0, ERR_INVALID_PARAMETER);
		ERR_FAIL_COND_V(copy.size.z == 0, ERR_INVALID_PARAMETER);

		uint32_t src_width, src_height, src_depth;
		get_image_format_required_size(src_tex->format, src_tex->width, src_tex->height, src_tex->depth, copy.src_mipmap + 1, &src_width, &src_height, &src_depth);

		ERR_FAIL_COND_V(copy.from.x < 0 || copy.from.x + copy.size.x > src_width, ERR_INVALID_PARAMETER);
		ERR_FAIL_COND_V(copy.from.y < 0 || copy.from.y + copy.size.y > src_height, ERR_INVALID_PARAMETER);
		ERR_FAIL_COND_V(copy.from.z < 0 || copy.from.z + copy.size.z > src_depth, ERR_INVALID_PARAMETER);
		ERR_FAIL_COND_V(copy.src_mipmap >= src_tex->mipmaps, ERR_INVALID_PARAMETER);
		ERR_FAIL_COND_V(copy.src_layer >= src_tex->layers, ERR_INVALID_PARAMETER);

		uint32_t dst_width, dst_height, dst_depth;
		get_image_format_required_size(dst_tex->format, dst_tex->width, dst_tex->height, dst_tex->depth, copy.dst_mipmap + 1, &dst_width, &dst_height, &dst_depth);

		ERR_FAIL_COND_V(copy.to.x < 0 || copy.to.x + copy.size.x > dst_width, ERR_INVALID_PARAMETER);
		ERR_FAIL_COND_V(copy.to.y < 0 || copy.to.y + copy.size.y > dst_height, ERR_INVALID_PARAMETER);
		ERR_FAIL_COND_V(copy.to.z < 0 || copy.to.z + copy.size.z > dst_depth, ERR_INVALID_PARAMETER);
		ERR_FAIL_COND_V(copy.dst_mipmap >= dst_tex->mipmaps, ERR_INVALID_PARAMETER);
		ERR_FAIL_COND_V(copy.dst_layer >= dst_tex->layers, ERR_INVALID_PARAMETER);

		ERR_FAIL_COND_V_MSG(src_tex->read_aspect_flags != dst_tex->read_aspect_flags, ERR_INVALID_PARAMETER,
				"Source and destination texture must be of the same type (color or depth).");
	}

	// Clear the textures if the driver requires it during its first use.
	_texture_check_pending_clear(p_to_texture, dst_tex);
	_check_transfer_worker_texture(dst_tex);

	// Indicate the texture will get modified for the shared texture fallback.
	_texture_update_shared_fallback(p_to_texture, dst_tex, true);

	// The textures must be mutable to be used in the copy operation.
	bool made_mutable = _texture_make_mutable(dst_tex, p_to_texture);

	LocalVector<RDG::TextureCopy> regions;
	LocalVector<RDG::ResourceTracker *> trackers;
	regions.resize(p_copies.size());
	for (uint32_t i = 0; i < p_copies.size(); i++) {
		const TextureCopyRegion &copy = p_copies[i];
		Texture *src_tex = texture_owner.get_or_null(copy.from_texture);
		_texture_check_pending_clear(copy.from_texture, src_tex);

		_check_transfer_worker_texture(src_tex);

		RDD::TextureCopyRegion &copy_region = regions[i].region;
		regions[i].from_texture = src_tex->driver_id;
		copy_region.src_subresources.aspect = src_tex->read_aspect_flags;
		copy_region.src_subresources.mipmap = copy.src_mipmap;
		copy_region.src_subresources.base_layer = copy.src_layer;
		copy_region.src_subresources.layer_count = 1;
		copy_region.src_offset = copy.from;

		copy_region.dst_subresources.aspect = dst_tex->read_aspect_flags;
		copy_region.dst_subresources.mipmap = copy.dst_mipmap;
		copy_region.dst_subresources.base_layer = copy.dst_layer;
		copy_region.dst_subresources.layer_count = 1;
		copy_region.dst_offset = copy.to;

		copy_region.size = copy.size;

		made_mutable = _texture_make_mutable(src_tex, copy.from_texture) || made_mutable;
		if (!trackers.has(src_tex->draw_tracker)) {
			trackers.push_back(src_tex->draw_tracker);
		}
	}
	if (made_mutable) {
		draw_graph.add_synchronization();
	}

	draw_graph.add_texture_copies(regions, trackers, dst_tex->driver_id, dst_tex->draw_tracker);

	return OK;
}

Error RenderingDevice::texture_resolve_multisample(RID p_from_texture, RID p_to_texture) {
	ERR_RENDER_THREAD_GUARD_V(ERR_UNAVAILABLE);

	Texture *src_tex = texture_owner.get_or_null(p_from_texture);
	ERR_FAIL_NULL_V(src_tex, ERR_INVALID_PARAMETER);

	ERR_FAIL_COND_V_MSG(src_tex->bound, ERR_INVALID_PARAMETER,
			"Source texture can't be copied while a draw list that uses it as part of a framebuffer is being created. Ensure the draw list is finalized (and that the color/depth texture using it is not set to `RenderingDevice.FINAL_ACTION_CONTINUE`) to copy this texture.");
	ERR_FAIL_COND_V_MSG(!(src_tex->usage_flags & TEXTURE_USAGE_CAN_COPY_FROM_BIT), ERR_INVALID_PARAMETER,
			"Source texture requires the `RenderingDevice.TEXTURE_USAGE_CAN_COPY_FROM_BIT` to be set to be retrieved.");

	ERR_FAIL_COND_V_MSG(src_tex->type != TEXTURE_TYPE_2D, ERR_INVALID_PARAMETER, "Source texture must be 2D (or a slice of a 3D/Cube texture)");
	ERR_FAIL_COND_V_MSG(src_tex->samples == TEXTURE_SAMPLES_1, ERR_INVALID_PARAMETER, "Source texture must be multisampled.");

	Texture *dst_tex = texture_owner.get_or_null(p_to_texture);
	ERR_FAIL_NULL_V(dst_tex, ERR_INVALID_PARAMETER);

	ERR_FAIL_COND_V_MSG(dst_tex->bound, ERR_INVALID_PARAMETER,
			"Destination texture can't be copied while a draw list that uses it as part of a framebuffer is being created. Ensure the draw list is finalized (and that the color/depth texture using it is not set to `RenderingDevice.FINAL_ACTION_CONTINUE`) to copy this texture.");
	ERR_FAIL_COND_V_MSG(!(dst_tex->usage_flags & TEXTURE_USAGE_CAN_COPY_TO_BIT), ERR_INVALID_PARAMETER,
			"Destination texture requires the `RenderingDevice.TEXTURE_USAGE_CAN_COPY_TO_BIT` to be set to be retrieved.");

	ERR_FAIL_COND_V_MSG(dst_tex->type != TEXTURE_TYPE_2D, ERR_INVALID_PARAMETER, "Destination texture must be 2D (or a slice of a 3D/Cube texture).");
	ERR_FAIL_COND_V_MSG(dst_tex->samples != TEXTURE_SAMPLES_1, ERR_INVALID_PARAMETER, "Destination texture must not be multisampled.");

	ERR_FAIL_COND_V_MSG(src_tex->format != dst_tex->format, ERR_INVALID_PARAMETER, "Source and Destination textures must be the same format.");
	ERR_FAIL_COND_V_MSG(src_tex->width != dst_tex->width && src_tex->height != dst_tex->height && src_tex->depth != dst_tex->depth, ERR_INVALID_PARAMETER, "Source and Destination textures must have the same dimensions.");

	ERR_FAIL_COND_V_MSG(src_tex->read_aspect_flags != dst_tex->read_aspect_flags, ERR_INVALID_PARAMETER,
			"Source and destination texture must be of the same type (color or depth).");

	// Indicate the texture will get modified for the shared texture fallback.
	_texture_update_shared_fallback(p_to_texture, dst_tex, true);

	// Clear the textures if the driver requires it during its first use.
	_texture_check_pending_clear(p_from_texture, src_tex);
	_texture_check_pending_clear(p_to_texture, dst_tex);

	_check_transfer_worker_texture(src_tex);
	_check_transfer_worker_texture(dst_tex);

	// The textures must be mutable to be used in the resolve operation.
	bool src_made_mutable = _texture_make_mutable(src_tex, p_from_texture);
	bool dst_made_mutable = _texture_make_mutable(dst_tex, p_to_texture);
	if (src_made_mutable || dst_made_mutable) {
		draw_graph.add_synchronization();
	}

	draw_graph.add_texture_resolve(src_tex->driver_id, src_tex->draw_tracker, dst_tex->driver_id, dst_tex->draw_tracker, src_tex->base_layer, src_tex->base_mipmap, dst_tex->base_layer, dst_tex->base_mipmap);

	return OK;
}

void RenderingDevice::texture_set_discardable(RID p_texture, bool p_discardable) {
	ERR_RENDER_THREAD_GUARD();

	Texture *texture = texture_owner.get_or_null(p_texture);
	ERR_FAIL_NULL(texture);

	texture->is_discardable = p_discardable;

	if (texture->draw_tracker != nullptr) {
		texture->draw_tracker->is_discardable = p_discardable;
	}

	if (texture->shared_fallback != nullptr && texture->shared_fallback->texture_tracker != nullptr) {
		texture->shared_fallback->texture_tracker->is_discardable = p_discardable;
	}
}

bool RenderingDevice::texture_is_discardable(RID p_texture) {
	ERR_RENDER_THREAD_GUARD_V(false);

	Texture *texture = texture_owner.get_or_null(p_texture);
	ERR_FAIL_NULL_V(texture, false);

	return texture->is_discardable;
}

Error RenderingDevice::texture_clear(RID p_texture, const Color &p_color, uint32_t p_base_mipmap, uint32_t p_mipmaps, uint32_t p_base_layer, uint32_t p_layers) {
	ERR_RENDER_THREAD_GUARD_V(ERR_UNAVAILABLE);

	Texture *src_tex = texture_owner.get_or_null(p_texture);
	ERR_FAIL_NULL_V(src_tex, ERR_INVALID_PARAMETER);

	ERR_FAIL_COND_V_MSG(src_tex->bound, ERR_INVALID_PARAMETER,
			"Source texture can't be cleared while a draw list that uses it as part of a framebuffer is being created. Ensure the draw list is finalized (and that the color/depth texture using it is not set to `RenderingDevice.FINAL_ACTION_CONTINUE`) to clear this texture.");

	ERR_FAIL_COND_V(p_layers == 0, ERR_INVALID_PARAMETER);
	ERR_FAIL_COND_V(p_mipmaps == 0, ERR_INVALID_PARAMETER);

	ERR_FAIL_COND_V_MSG(!(src_tex->usage_flags & TEXTURE_USAGE_CAN_COPY_TO_BIT), ERR_INVALID_PARAMETER,
			"Source texture requires the `RenderingDevice.TEXTURE_USAGE_CAN_COPY_TO_BIT` to be set to be cleared.");

	ERR_FAIL_COND_V(p_base_mipmap + p_mipmaps > src_tex->mipmaps, ERR_INVALID_PARAMETER);
	ERR_FAIL_COND_V(p_base_layer + p_layers > src_tex->layers, ERR_INVALID_PARAMETER);

	// Clear the texture if the driver requires it during its first use.
	_texture_check_pending_clear(p_texture, src_tex);

	_texture_clear_color(p_texture, src_tex, p_color, p_base_mipmap, p_mipmaps, p_base_layer, p_layers);

	return OK;
}

bool RenderingDevice::texture_is_format_supported_for_usage(DataFormat p_format, BitField<RenderingDevice::TextureUsageBits> p_usage) const {
	ERR_FAIL_INDEX_V(p_format, DATA_FORMAT_MAX, false);

	bool cpu_readable = (p_usage & RDD::TEXTURE_USAGE_CPU_READ_BIT);
	BitField<TextureUsageBits> supported = driver->texture_get_usages_supported_by_format(p_format, cpu_readable);
	bool any_unsupported = (((int64_t)supported) | ((int64_t)p_usage)) != ((int64_t)supported);
	return !any_unsupported;
}

/*********************/
/**** FRAMEBUFFER ****/
/*********************/

RDD::RenderPassID RenderingDevice::_render_pass_create(RenderingDeviceDriver *p_driver, const Vector<AttachmentFormat> &p_attachments, const Vector<FramebufferPass> &p_passes, VectorView<RDD::AttachmentLoadOp> p_load_ops, VectorView<RDD::AttachmentStoreOp> p_store_ops, uint32_t p_view_count, VRSMethod p_vrs_method, int32_t p_vrs_attachment, Size2i p_vrs_texel_size, Vector<TextureSamples> *r_samples) {
	// NOTE:
	// Before the refactor to RenderingDevice-RenderingDeviceDriver, there was commented out code to
	// specify dependencies to external subpasses. Since it had been unused for a long timel it wasn't ported
	// to the new architecture.

	LocalVector<int32_t> attachment_last_pass;
	attachment_last_pass.resize(p_attachments.size());

	if (p_view_count > 1) {
		const RDD::MultiviewCapabilities &capabilities = p_driver->get_multiview_capabilities();

		// This only works with multiview!
		ERR_FAIL_COND_V_MSG(!capabilities.is_supported, RDD::RenderPassID(), "Multiview not supported");

		// Make sure we limit this to the number of views we support.
		ERR_FAIL_COND_V_MSG(p_view_count > capabilities.max_view_count, RDD::RenderPassID(), "Hardware does not support requested number of views for Multiview render pass");
	}

	LocalVector<RDD::Attachment> attachments;
	LocalVector<uint32_t> attachment_remap;

	for (int i = 0; i < p_attachments.size(); i++) {
		if (p_attachments[i].usage_flags == AttachmentFormat::UNUSED_ATTACHMENT) {
			attachment_remap.push_back(RDD::AttachmentReference::UNUSED);
			continue;
		}

		ERR_FAIL_INDEX_V(p_attachments[i].format, DATA_FORMAT_MAX, RDD::RenderPassID());
		ERR_FAIL_INDEX_V(p_attachments[i].samples, TEXTURE_SAMPLES_MAX, RDD::RenderPassID());
		ERR_FAIL_COND_V_MSG(!(p_attachments[i].usage_flags & (TEXTURE_USAGE_COLOR_ATTACHMENT_BIT | TEXTURE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | TEXTURE_USAGE_DEPTH_RESOLVE_ATTACHMENT_BIT | TEXTURE_USAGE_INPUT_ATTACHMENT_BIT | TEXTURE_USAGE_VRS_ATTACHMENT_BIT)),
				RDD::RenderPassID(), "Texture format for index (" + itos(i) + ") requires an attachment (color, depth-stencil, input or VRS) bit set.");

		RDD::Attachment description;
		description.format = p_attachments[i].format;
		description.samples = p_attachments[i].samples;

		// We can setup a framebuffer where we write to our VRS texture to set it up.
		// We make the assumption here that if our texture is actually used as our VRS attachment.
		// It is used as such for each subpass. This is fairly certain seeing the restrictions on subpasses.
		bool is_vrs = (p_attachments[i].usage_flags & TEXTURE_USAGE_VRS_ATTACHMENT_BIT) && i == p_vrs_attachment;
		if (is_vrs) {
			description.load_op = RDD::ATTACHMENT_LOAD_OP_LOAD;
			description.store_op = RDD::ATTACHMENT_STORE_OP_DONT_CARE;
			description.stencil_load_op = RDD::ATTACHMENT_LOAD_OP_DONT_CARE;
			description.stencil_store_op = RDD::ATTACHMENT_STORE_OP_DONT_CARE;
			description.initial_layout = _vrs_layout_from_method(p_vrs_method);
			description.final_layout = _vrs_layout_from_method(p_vrs_method);
		} else {
			if (p_attachments[i].usage_flags & TEXTURE_USAGE_COLOR_ATTACHMENT_BIT) {
				description.load_op = p_load_ops[i];
				description.store_op = p_store_ops[i];
				description.stencil_load_op = RDD::ATTACHMENT_LOAD_OP_DONT_CARE;
				description.stencil_store_op = RDD::ATTACHMENT_STORE_OP_DONT_CARE;
				description.initial_layout = RDD::TEXTURE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
				description.final_layout = RDD::TEXTURE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
			} else if (p_attachments[i].usage_flags & TEXTURE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT) {
				description.load_op = p_load_ops[i];
				description.store_op = p_store_ops[i];
				description.stencil_load_op = p_load_ops[i];
				description.stencil_store_op = p_store_ops[i];
				description.initial_layout = RDD::TEXTURE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
				description.final_layout = RDD::TEXTURE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
			} else if (p_attachments[i].usage_flags & TEXTURE_USAGE_DEPTH_RESOLVE_ATTACHMENT_BIT) {
				description.load_op = p_load_ops[i];
				description.store_op = p_store_ops[i];
				description.stencil_load_op = p_load_ops[i];
				description.stencil_store_op = p_store_ops[i];
				description.initial_layout = RDD::TEXTURE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
				description.final_layout = RDD::TEXTURE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
			} else {
				description.load_op = RDD::ATTACHMENT_LOAD_OP_DONT_CARE;
				description.store_op = RDD::ATTACHMENT_STORE_OP_DONT_CARE;
				description.stencil_load_op = RDD::ATTACHMENT_LOAD_OP_DONT_CARE;
				description.stencil_store_op = RDD::ATTACHMENT_STORE_OP_DONT_CARE;
				description.initial_layout = RDD::TEXTURE_LAYOUT_UNDEFINED;
				description.final_layout = RDD::TEXTURE_LAYOUT_UNDEFINED;
			}
		}

		attachment_last_pass[i] = -1;
		attachment_remap.push_back(attachments.size());
		attachments.push_back(description);
	}

	LocalVector<RDD::Subpass> subpasses;
	subpasses.resize(p_passes.size());
	LocalVector<RDD::SubpassDependency> subpass_dependencies;

	for (int i = 0; i < p_passes.size(); i++) {
		const FramebufferPass *pass = &p_passes[i];
		RDD::Subpass &subpass = subpasses[i];

		TextureSamples texture_samples = TEXTURE_SAMPLES_1;
		bool is_multisample_first = true;

		for (int j = 0; j < pass->color_attachments.size(); j++) {
			int32_t attachment = pass->color_attachments[j];
			RDD::AttachmentReference reference;
			if (attachment == ATTACHMENT_UNUSED) {
				reference.attachment = RDD::AttachmentReference::UNUSED;
				reference.layout = RDD::TEXTURE_LAYOUT_UNDEFINED;
			} else {
				ERR_FAIL_INDEX_V_MSG(attachment, p_attachments.size(), RDD::RenderPassID(), "Invalid framebuffer format attachment(" + itos(attachment) + "), in pass (" + itos(i) + "), color attachment (" + itos(j) + ").");
				ERR_FAIL_COND_V_MSG(!(p_attachments[attachment].usage_flags & TEXTURE_USAGE_COLOR_ATTACHMENT_BIT), RDD::RenderPassID(), "Invalid framebuffer format attachment(" + itos(attachment) + "), in pass (" + itos(i) + "), it's marked as depth, but it's not usable as color attachment.");
				ERR_FAIL_COND_V_MSG(attachment_last_pass[attachment] == i, RDD::RenderPassID(), "Invalid framebuffer format attachment(" + itos(attachment) + "), in pass (" + itos(i) + "), it already was used for something else before in this pass.");

				if (is_multisample_first) {
					texture_samples = p_attachments[attachment].samples;
					is_multisample_first = false;
				} else {
					ERR_FAIL_COND_V_MSG(texture_samples != p_attachments[attachment].samples, RDD::RenderPassID(), "Invalid framebuffer format attachment(" + itos(attachment) + "), in pass (" + itos(i) + "), if an attachment is marked as multisample, all of them should be multisample and use the same number of samples.");
				}
				reference.attachment = attachment_remap[attachment];
				reference.layout = RDD::TEXTURE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
				attachment_last_pass[attachment] = i;
			}
			reference.aspect = RDD::TEXTURE_ASPECT_COLOR_BIT;
			subpass.color_references.push_back(reference);
		}

		for (int j = 0; j < pass->input_attachments.size(); j++) {
			int32_t attachment = pass->input_attachments[j];
			RDD::AttachmentReference reference;
			if (attachment == ATTACHMENT_UNUSED) {
				reference.attachment = RDD::AttachmentReference::UNUSED;
				reference.layout = RDD::TEXTURE_LAYOUT_UNDEFINED;
			} else {
				ERR_FAIL_INDEX_V_MSG(attachment, p_attachments.size(), RDD::RenderPassID(), "Invalid framebuffer format attachment(" + itos(attachment) + "), in pass (" + itos(i) + "), input attachment (" + itos(j) + ").");
				ERR_FAIL_COND_V_MSG(!(p_attachments[attachment].usage_flags & TEXTURE_USAGE_INPUT_ATTACHMENT_BIT), RDD::RenderPassID(), "Invalid framebuffer format attachment(" + itos(attachment) + "), in pass (" + itos(i) + "), it isn't marked as an input texture.");
				ERR_FAIL_COND_V_MSG(attachment_last_pass[attachment] == i, RDD::RenderPassID(), "Invalid framebuffer format attachment(" + itos(attachment) + "), in pass (" + itos(i) + "), it already was used for something else before in this pass.");
				reference.attachment = attachment_remap[attachment];
				reference.layout = RDD::TEXTURE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
				attachment_last_pass[attachment] = i;
			}
			reference.aspect = RDD::TEXTURE_ASPECT_COLOR_BIT;
			subpass.input_references.push_back(reference);
		}

		if (pass->resolve_attachments.size() > 0) {
			ERR_FAIL_COND_V_MSG(pass->resolve_attachments.size() != pass->color_attachments.size(), RDD::RenderPassID(), "The amount of resolve attachments (" + itos(pass->resolve_attachments.size()) + ") must match the number of color attachments (" + itos(pass->color_attachments.size()) + ").");
			ERR_FAIL_COND_V_MSG(texture_samples == TEXTURE_SAMPLES_1, RDD::RenderPassID(), "Resolve attachments specified, but color attachments are not multisample.");
		}
		for (int j = 0; j < pass->resolve_attachments.size(); j++) {
			int32_t attachment = pass->resolve_attachments[j];
			attachments[attachment].load_op = RDD::ATTACHMENT_LOAD_OP_DONT_CARE;

			RDD::AttachmentReference reference;
			if (attachment == ATTACHMENT_UNUSED) {
				reference.attachment = RDD::AttachmentReference::UNUSED;
				reference.layout = RDD::TEXTURE_LAYOUT_UNDEFINED;
			} else {
				ERR_FAIL_INDEX_V_MSG(attachment, p_attachments.size(), RDD::RenderPassID(), "Invalid framebuffer format attachment(" + itos(attachment) + "), in pass (" + itos(i) + "), resolve attachment (" + itos(j) + ").");
				ERR_FAIL_COND_V_MSG(pass->color_attachments[j] == ATTACHMENT_UNUSED, RDD::RenderPassID(), "Invalid framebuffer format attachment(" + itos(attachment) + "), in pass (" + itos(i) + "), resolve attachment (" + itos(j) + "), the respective color attachment is marked as unused.");
				ERR_FAIL_COND_V_MSG(!(p_attachments[attachment].usage_flags & TEXTURE_USAGE_COLOR_ATTACHMENT_BIT), RDD::RenderPassID(), "Invalid framebuffer format attachment(" + itos(attachment) + "), in pass (" + itos(i) + "), resolve attachment, it isn't marked as a color texture.");
				ERR_FAIL_COND_V_MSG(attachment_last_pass[attachment] == i, RDD::RenderPassID(), "Invalid framebuffer format attachment(" + itos(attachment) + "), in pass (" + itos(i) + "), it already was used for something else before in this pass.");
				bool multisample = p_attachments[attachment].samples > TEXTURE_SAMPLES_1;
				ERR_FAIL_COND_V_MSG(multisample, RDD::RenderPassID(), "Invalid framebuffer format attachment(" + itos(attachment) + "), in pass (" + itos(i) + "), resolve attachments can't be multisample.");
				reference.attachment = attachment_remap[attachment];
				reference.layout = RDD::TEXTURE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL; // RDD::TEXTURE_LAYOUT_SHADER_READ_ONLY_OPTIMAL
				attachment_last_pass[attachment] = i;
			}
			reference.aspect = RDD::TEXTURE_ASPECT_COLOR_BIT;
			subpass.resolve_references.push_back(reference);
		}

		if (pass->depth_attachment != ATTACHMENT_UNUSED) {
			int32_t attachment = pass->depth_attachment;
			ERR_FAIL_INDEX_V_MSG(attachment, p_attachments.size(), RDD::RenderPassID(), "Invalid framebuffer depth format attachment(" + itos(attachment) + "), in pass (" + itos(i) + "), depth attachment.");
			ERR_FAIL_COND_V_MSG(!(p_attachments[attachment].usage_flags & TEXTURE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT), RDD::RenderPassID(), "Invalid framebuffer depth format attachment(" + itos(attachment) + "), in pass (" + itos(i) + "), it's marked as depth, but it's not a depth attachment.");
			ERR_FAIL_COND_V_MSG(attachment_last_pass[attachment] == i, RDD::RenderPassID(), "Invalid framebuffer depth format attachment(" + itos(attachment) + "), in pass (" + itos(i) + "), it already was used for something else before in this pass.");
			subpass.depth_stencil_reference.attachment = attachment_remap[attachment];
			subpass.depth_stencil_reference.layout = RDD::TEXTURE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
			attachment_last_pass[attachment] = i;

			if (is_multisample_first) {
				texture_samples = p_attachments[attachment].samples;
				is_multisample_first = false;
			} else {
				ERR_FAIL_COND_V_MSG(texture_samples != p_attachments[attachment].samples, RDD::RenderPassID(), "Invalid framebuffer depth format attachment(" + itos(attachment) + "), in pass (" + itos(i) + "), if an attachment is marked as multisample, all of them should be multisample and use the same number of samples including the depth.");
			}

			if (pass->depth_resolve_attachment != ATTACHMENT_UNUSED) {
				attachment = pass->depth_resolve_attachment;

				// As our fallbacks are handled outside of our pass, we should never be setting up a render pass with a depth resolve attachment when not supported.
				ERR_FAIL_COND_V_MSG(!p_driver->has_feature(SUPPORTS_FRAMEBUFFER_DEPTH_RESOLVE), RDD::RenderPassID(), "Invalid framebuffer depth format attachment(" + itos(attachment) + "), in pass (" + itos(i) + "), a depth resolve attachment was supplied when driver doesn't support this feature.");

				ERR_FAIL_INDEX_V_MSG(attachment, p_attachments.size(), RDD::RenderPassID(), "Invalid framebuffer depth resolve format attachment(" + itos(attachment) + "), in pass (" + itos(i) + "), depth resolve attachment.");
				ERR_FAIL_COND_V_MSG(!(p_attachments[attachment].usage_flags & TEXTURE_USAGE_DEPTH_RESOLVE_ATTACHMENT_BIT), RDD::RenderPassID(), "Invalid framebuffer depth resolve format attachment(" + itos(attachment) + "), in pass (" + itos(i) + "), it's marked as depth, but it's not a depth resolve attachment.");
				ERR_FAIL_COND_V_MSG(attachment_last_pass[attachment] == i, RDD::RenderPassID(), "Invalid framebuffer depth resolve format attachment(" + itos(attachment) + "), in pass (" + itos(i) + "), it already was used for something else before in this pass.");

				subpass.depth_resolve_reference.attachment = attachment_remap[attachment];
				subpass.depth_resolve_reference.layout = RDD::TEXTURE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
				attachment_last_pass[attachment] = i;
			}

		} else {
			subpass.depth_stencil_reference.attachment = RDD::AttachmentReference::UNUSED;
			subpass.depth_stencil_reference.layout = RDD::TEXTURE_LAYOUT_UNDEFINED;
		}

		if (p_vrs_method == VRS_METHOD_FRAGMENT_SHADING_RATE && p_vrs_attachment >= 0) {
			int32_t attachment = p_vrs_attachment;
			ERR_FAIL_INDEX_V_MSG(attachment, p_attachments.size(), RDD::RenderPassID(), "Invalid framebuffer VRS format attachment(" + itos(attachment) + "), in pass (" + itos(i) + "), VRS attachment.");
			ERR_FAIL_COND_V_MSG(!(p_attachments[attachment].usage_flags & TEXTURE_USAGE_VRS_ATTACHMENT_BIT), RDD::RenderPassID(), "Invalid framebuffer VRS format attachment(" + itos(attachment) + "), in pass (" + itos(i) + "), it's marked as VRS, but it's not a VRS attachment.");
			ERR_FAIL_COND_V_MSG(attachment_last_pass[attachment] == i, RDD::RenderPassID(), "Invalid framebuffer VRS attachment(" + itos(attachment) + "), in pass (" + itos(i) + "), it already was used for something else before in this pass.");

			subpass.fragment_shading_rate_reference.attachment = attachment_remap[attachment];
			subpass.fragment_shading_rate_reference.layout = RDD::TEXTURE_LAYOUT_FRAGMENT_SHADING_RATE_ATTACHMENT_OPTIMAL;
			subpass.fragment_shading_rate_texel_size = p_vrs_texel_size;

			attachment_last_pass[attachment] = i;
		}

		for (int j = 0; j < pass->preserve_attachments.size(); j++) {
			int32_t attachment = pass->preserve_attachments[j];

			ERR_FAIL_COND_V_MSG(attachment == ATTACHMENT_UNUSED, RDD::RenderPassID(), "Invalid framebuffer format attachment(" + itos(attachment) + "), in pass (" + itos(i) + "), preserve attachment (" + itos(j) + "). Preserve attachments can't be unused.");

			ERR_FAIL_INDEX_V_MSG(attachment, p_attachments.size(), RDD::RenderPassID(), "Invalid framebuffer format attachment(" + itos(attachment) + "), in pass (" + itos(i) + "), preserve attachment (" + itos(j) + ").");

			if (attachment_last_pass[attachment] != i) {
				// Preserve can still be used to keep depth or color from being discarded after use.
				attachment_last_pass[attachment] = i;
				subpasses[i].preserve_attachments.push_back(attachment);
			}
		}

		if (r_samples) {
			r_samples->push_back(texture_samples);
		}

		if (i > 0) {
			RDD::SubpassDependency dependency;
			dependency.src_subpass = i - 1;
			dependency.dst_subpass = i;
			dependency.src_stages = (RDD::PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | RDD::PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | RDD::PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT);
			dependency.dst_stages = (RDD::PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | RDD::PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | RDD::PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT | RDD::PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
			dependency.src_access = (RDD::BARRIER_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | RDD::BARRIER_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT);
			dependency.dst_access = (RDD::BARRIER_ACCESS_COLOR_ATTACHMENT_READ_BIT | RDD::BARRIER_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | RDD::BARRIER_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | RDD::BARRIER_ACCESS_INPUT_ATTACHMENT_READ_BIT);
			subpass_dependencies.push_back(dependency);
		}
	}

	RDD::AttachmentReference fragment_density_map_attachment_reference;
	if (p_vrs_method == VRS_METHOD_FRAGMENT_DENSITY_MAP && p_vrs_attachment >= 0) {
		fragment_density_map_attachment_reference.attachment = p_vrs_attachment;
		fragment_density_map_attachment_reference.layout = RDD::TEXTURE_LAYOUT_FRAGMENT_DENSITY_MAP_ATTACHMENT_OPTIMAL;
	}

	RDD::RenderPassID render_pass = p_driver->render_pass_create(attachments, subpasses, subpass_dependencies, p_view_count, fragment_density_map_attachment_reference);
	ERR_FAIL_COND_V(!render_pass, RDD::RenderPassID());

	return render_pass;
}

RDD::RenderPassID RenderingDevice::_render_pass_create_from_graph(RenderingDeviceDriver *p_driver, VectorView<RDD::AttachmentLoadOp> p_load_ops, VectorView<RDD::AttachmentStoreOp> p_store_ops, void *p_user_data) {
	DEV_ASSERT(p_driver != nullptr);
	DEV_ASSERT(p_user_data != nullptr);

	// The graph delegates the creation of the render pass to the user according to the load and store ops that were determined as necessary after
	// resolving the dependencies between commands. This function creates a render pass for the framebuffer accordingly.
	const FramebufferFormatKey *key = (const FramebufferFormatKey *)(p_user_data);
	return _render_pass_create(p_driver, key->attachments, key->passes, p_load_ops, p_store_ops, key->view_count, key->vrs_method, key->vrs_attachment, key->vrs_texel_size);
}

RDG::ResourceUsage RenderingDevice::_vrs_usage_from_method(VRSMethod p_method) {
	switch (p_method) {
		case VRS_METHOD_FRAGMENT_SHADING_RATE:
			return RDG::RESOURCE_USAGE_ATTACHMENT_FRAGMENT_SHADING_RATE_READ;
		case VRS_METHOD_FRAGMENT_DENSITY_MAP:
			return RDG::RESOURCE_USAGE_ATTACHMENT_FRAGMENT_DENSITY_MAP_READ;
		default:
			return RDG::RESOURCE_USAGE_NONE;
	}
}

RDD::PipelineStageBits RenderingDevice::_vrs_stages_from_method(VRSMethod p_method) {
	switch (p_method) {
		case VRS_METHOD_FRAGMENT_SHADING_RATE:
			return RDD::PIPELINE_STAGE_FRAGMENT_SHADING_RATE_ATTACHMENT_BIT;
		case VRS_METHOD_FRAGMENT_DENSITY_MAP:
			return RDD::PIPELINE_STAGE_FRAGMENT_DENSITY_PROCESS_BIT;
		default:
			return RDD::PipelineStageBits(0);
	}
}

RDD::TextureLayout RenderingDevice::_vrs_layout_from_method(VRSMethod p_method) {
	switch (p_method) {
		case VRS_METHOD_FRAGMENT_SHADING_RATE:
			return RDD::TEXTURE_LAYOUT_FRAGMENT_SHADING_RATE_ATTACHMENT_OPTIMAL;
		case VRS_METHOD_FRAGMENT_DENSITY_MAP:
			return RDD::TEXTURE_LAYOUT_FRAGMENT_DENSITY_MAP_ATTACHMENT_OPTIMAL;
		default:
			return RDD::TEXTURE_LAYOUT_UNDEFINED;
	}
}

void RenderingDevice::_vrs_detect_method() {
	const RDD::FragmentShadingRateCapabilities &fsr_capabilities = driver->get_fragment_shading_rate_capabilities();
	const RDD::FragmentDensityMapCapabilities &fdm_capabilities = driver->get_fragment_density_map_capabilities();
	if (fsr_capabilities.attachment_supported) {
		vrs_method = VRS_METHOD_FRAGMENT_SHADING_RATE;
	} else if (fdm_capabilities.attachment_supported) {
		vrs_method = VRS_METHOD_FRAGMENT_DENSITY_MAP;
	}

	switch (vrs_method) {
		case VRS_METHOD_FRAGMENT_SHADING_RATE:
			vrs_format = DATA_FORMAT_R8_UINT;
			// Arm asks for 8x8 tiles, the finer grid being faster in the colour pass (Arm GPU Best Practices, 7.11).
			vrs_texel_size = (device.vendor == RenderingContextDriver::Vendor::VENDOR_ARM ? Vector2i(8, 8) : Vector2i(16, 16)).clamp(fsr_capabilities.min_texel_size, fsr_capabilities.max_texel_size);
			vrs_attachment_drawable = fsr_capabilities.attachment_drawable;
			vrs_max_fragment_size = fsr_capabilities.max_fragment_size.max(Size2i(1, 1));
			break;
		case VRS_METHOD_FRAGMENT_DENSITY_MAP:
			vrs_format = DATA_FORMAT_R8G8_UNORM;
			vrs_texel_size = Vector2i(32, 32).clamp(fdm_capabilities.min_texel_size, fdm_capabilities.max_texel_size);
			vrs_subsampled_only = !fdm_capabilities.non_subsampled_images_supported;
			break;
		default:
			break;
	}
}

RD::VRSMethod RenderingDevice::vrs_get_method() const {
	return vrs_method;
}

RD::DataFormat RenderingDevice::vrs_get_format() const {
	return vrs_format;
}

Size2i RenderingDevice::vrs_get_texel_size() const {
	return vrs_texel_size;
}

RenderingDevice::FramebufferFormatID RenderingDevice::framebuffer_format_create(const Vector<AttachmentFormat> &p_format, uint32_t p_view_count, int32_t p_fragment_density_map_attachment) {
	FramebufferPass pass;
	for (int i = 0; i < p_format.size(); i++) {
		if (p_format[i].usage_flags & TEXTURE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT) {
			pass.depth_attachment = i;
		} else if (p_format[i].usage_flags & TEXTURE_USAGE_DEPTH_RESOLVE_ATTACHMENT_BIT) {
			pass.depth_resolve_attachment = i;
		} else {
			pass.color_attachments.push_back(i);
		}
	}

	Vector<FramebufferPass> passes;
	passes.push_back(pass);
	return framebuffer_format_create_multipass(p_format, passes, p_view_count, p_fragment_density_map_attachment);
}

RenderingDevice::FramebufferFormatID RenderingDevice::framebuffer_format_create_multipass(const Vector<AttachmentFormat> &p_attachments, const Vector<FramebufferPass> &p_passes, uint32_t p_view_count, int32_t p_vrs_attachment) {
	_THREAD_SAFE_METHOD_

	FramebufferFormatKey key;
	key.attachments = p_attachments;
	key.passes = p_passes;
	key.view_count = p_view_count;
	key.vrs_method = vrs_method;
	key.vrs_attachment = p_vrs_attachment;
	key.vrs_texel_size = vrs_texel_size;

	const RBMap<FramebufferFormatKey, FramebufferFormatID>::Element *E = framebuffer_format_cache.find(key);
	if (E) {
		// Exists, return.
		return E->get();
	}

	Vector<TextureSamples> samples;
	LocalVector<RDD::AttachmentLoadOp> load_ops;
	LocalVector<RDD::AttachmentStoreOp> store_ops;
	for (int64_t i = 0; i < p_attachments.size(); i++) {
		load_ops.push_back(RDD::ATTACHMENT_LOAD_OP_CLEAR);
		store_ops.push_back(RDD::ATTACHMENT_STORE_OP_STORE);
	}

	RDD::RenderPassID render_pass = _render_pass_create(driver, p_attachments, p_passes, load_ops, store_ops, p_view_count, vrs_method, p_vrs_attachment, vrs_texel_size, &samples); // Actions don't matter for this use case.
	if (!render_pass) { // Was likely invalid.
		return INVALID_ID;
	}

	FramebufferFormatID id = FramebufferFormatID(framebuffer_format_cache.size()) | (FramebufferFormatID(ID_TYPE_FRAMEBUFFER_FORMAT) << FramebufferFormatID(ID_BASE_SHIFT));
	E = framebuffer_format_cache.insert(key, id);

	FramebufferFormat fb_format;
	fb_format.E = E;
	fb_format.render_pass = render_pass;
	fb_format.pass_samples = samples;
	fb_format.view_count = p_view_count;
	framebuffer_formats[id] = fb_format;

#if PRINT_FRAMEBUFFER_FORMAT
	print_line("FRAMEBUFFER FORMAT:", id, "ATTACHMENTS:", p_attachments.size(), "PASSES:", p_passes.size());
	for (RD::AttachmentFormat attachment : p_attachments) {
		print_line("FORMAT:", attachment.format, "SAMPLES:", attachment.samples, "USAGE FLAGS:", attachment.usage_flags);
	}
#endif

	return id;
}

RenderingDevice::FramebufferFormatID RenderingDevice::framebuffer_format_create_empty(TextureSamples p_samples) {
	_THREAD_SAFE_METHOD_

	FramebufferFormatKey key;
	key.passes.push_back(FramebufferPass());

	const RBMap<FramebufferFormatKey, FramebufferFormatID>::Element *E = framebuffer_format_cache.find(key);
	if (E) {
		// Exists, return.
		return E->get();
	}

	LocalVector<RDD::Subpass> subpass;
	subpass.resize(1);

	RDD::RenderPassID render_pass = driver->render_pass_create({}, subpass, {}, 1, RDD::AttachmentReference());
	ERR_FAIL_COND_V(!render_pass, FramebufferFormatID());

	FramebufferFormatID id = FramebufferFormatID(framebuffer_format_cache.size()) | (FramebufferFormatID(ID_TYPE_FRAMEBUFFER_FORMAT) << FramebufferFormatID(ID_BASE_SHIFT));

	E = framebuffer_format_cache.insert(key, id);

	FramebufferFormat fb_format;
	fb_format.E = E;
	fb_format.render_pass = render_pass;
	fb_format.pass_samples.push_back(p_samples);
	framebuffer_formats[id] = fb_format;

#if PRINT_FRAMEBUFFER_FORMAT
	print_line("FRAMEBUFFER FORMAT:", id, "ATTACHMENTS: EMPTY");
#endif

	return id;
}

RenderingDevice::TextureSamples RenderingDevice::framebuffer_format_get_texture_samples(FramebufferFormatID p_format, uint32_t p_pass) {
	_THREAD_SAFE_METHOD_

	HashMap<FramebufferFormatID, FramebufferFormat>::Iterator E = framebuffer_formats.find(p_format);
	ERR_FAIL_COND_V(!E, TEXTURE_SAMPLES_1);
	ERR_FAIL_COND_V(p_pass >= uint32_t(E->value.pass_samples.size()), TEXTURE_SAMPLES_1);

	return E->value.pass_samples[p_pass];
}

bool RenderingDevice::framebuffer_format_has_stencil(FramebufferFormatID p_format, uint32_t p_pass) {
	_THREAD_SAFE_METHOD_

	HashMap<FramebufferFormatID, FramebufferFormat>::Iterator E = framebuffer_formats.find(p_format);
	ERR_FAIL_COND_V(!E, false);
	const FramebufferFormatKey &key = E->value.E->key();
	ERR_FAIL_COND_V(p_pass >= uint32_t(key.passes.size()), false);
	const int32_t attachment = key.passes[p_pass].depth_attachment;
	return attachment >= 0 && attachment < key.attachments.size() && format_has_stencil(key.attachments[attachment].format);
}

RenderingDevice::DataFormat RenderingDevice::framebuffer_format_get_depth_format(FramebufferFormatID p_format, uint32_t p_pass) {
	_THREAD_SAFE_METHOD_

	HashMap<FramebufferFormatID, FramebufferFormat>::Iterator E = framebuffer_formats.find(p_format);
	ERR_FAIL_COND_V(!E, DATA_FORMAT_MAX);
	const FramebufferFormatKey &key = E->value.E->key();
	ERR_FAIL_COND_V(p_pass >= uint32_t(key.passes.size()), DATA_FORMAT_MAX);
	const int32_t attachment = key.passes[p_pass].depth_attachment;
	return attachment >= 0 && attachment < key.attachments.size() ? key.attachments[attachment].format : DATA_FORMAT_MAX;
}

uint32_t RenderingDevice::framebuffer_format_get_color_attachment_count(FramebufferFormatID p_format, uint32_t p_pass) {
	_THREAD_SAFE_METHOD_

	HashMap<FramebufferFormatID, FramebufferFormat>::Iterator E = framebuffer_formats.find(p_format);
	ERR_FAIL_COND_V(!E, 0);
	ERR_FAIL_COND_V(p_pass >= uint32_t(E->value.E->key().passes.size()), 0);

	return E->value.E->key().passes[p_pass].color_attachments.size();
}

RID RenderingDevice::framebuffer_create_empty(const Size2i &p_size, TextureSamples p_samples, FramebufferFormatID p_format_check) {
	_THREAD_SAFE_METHOD_

	Framebuffer framebuffer;
	framebuffer.format_id = framebuffer_format_create_empty(p_samples);
	ERR_FAIL_COND_V(p_format_check != INVALID_FORMAT_ID && framebuffer.format_id != p_format_check, RID());
	framebuffer.size = p_size;
	framebuffer.view_count = 1;

	RDG::FramebufferCache *framebuffer_cache = RDG::framebuffer_cache_create();
	framebuffer_cache->width = p_size.width;
	framebuffer_cache->height = p_size.height;
	framebuffer.framebuffer_cache = framebuffer_cache;

	RID id = framebuffer_owner.make_rid(framebuffer);
#ifdef DEV_ENABLED
	set_resource_name(id, "RID:" + itos(id.get_id()));
#endif

	// This relies on the fact that HashMap will not change the address of an object after it's been inserted into the container.
	framebuffer_cache->render_pass_creation_user_data = (void *)(&framebuffer_formats[framebuffer.format_id].E->key());

	return id;
}

RID RenderingDevice::framebuffer_create(const Vector<RID> &p_texture_attachments, FramebufferFormatID p_format_check, uint32_t p_view_count) {
	_THREAD_SAFE_METHOD_

	FramebufferPass pass;

	for (int i = 0; i < p_texture_attachments.size(); i++) {
		Texture *texture = texture_owner.get_or_null(p_texture_attachments[i]);

		ERR_FAIL_COND_V_MSG(texture && texture->layers != p_view_count, RID(), "Layers of our texture doesn't match view count for this framebuffer");

		if (texture != nullptr) {
			_check_transfer_worker_texture(texture);
		}

		if (texture && texture->usage_flags & TEXTURE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT) {
			pass.depth_attachment = i;
		} else if (texture && texture->usage_flags & TEXTURE_USAGE_DEPTH_RESOLVE_ATTACHMENT_BIT) {
			pass.depth_resolve_attachment = i;
		} else if (texture && texture->usage_flags & TEXTURE_USAGE_VRS_ATTACHMENT_BIT) {
			// Prevent the VRS attachment from being added to the color_attachments.
		} else {
			if (texture && texture->is_resolve_buffer) {
				pass.resolve_attachments.push_back(i);
			} else {
				pass.color_attachments.push_back(texture ? i : ATTACHMENT_UNUSED);
			}
		}
	}

	Vector<FramebufferPass> passes;
	passes.push_back(pass);

	return framebuffer_create_multipass(p_texture_attachments, passes, p_format_check, p_view_count);
}

RID RenderingDevice::framebuffer_create_multipass(const Vector<RID> &p_texture_attachments, const Vector<FramebufferPass> &p_passes, FramebufferFormatID p_format_check, uint32_t p_view_count) {
	_THREAD_SAFE_METHOD_

	Vector<AttachmentFormat> attachments;
	LocalVector<RDD::TextureID> textures;
	LocalVector<RDG::ResourceTracker *> trackers;
	int32_t vrs_attachment = -1;
	attachments.resize(p_texture_attachments.size());
	Size2i size;
	bool size_set = false;
	for (int i = 0; i < p_texture_attachments.size(); i++) {
		AttachmentFormat af;
		Texture *texture = texture_owner.get_or_null(p_texture_attachments[i]);
		if (!texture) {
			af.usage_flags = AttachmentFormat::UNUSED_ATTACHMENT;
			trackers.push_back(nullptr);
		} else {
			ERR_FAIL_COND_V_MSG(texture->layers != p_view_count, RID(), "Layers of our texture doesn't match view count for this framebuffer");

			_check_transfer_worker_texture(texture);

			if (i != 0 && texture->usage_flags & TEXTURE_USAGE_VRS_ATTACHMENT_BIT) {
				// Detect if the texture is the fragment density map and it's not the first attachment.
				vrs_attachment = i;
			}

			if (!size_set) {
				size.width = texture->width;
				size.height = texture->height;
				size_set = true;
			} else if (texture->usage_flags & TEXTURE_USAGE_VRS_ATTACHMENT_BIT) {
				// If this is not the first attachment we assume this is used as the VRS attachment.
				// In this case this texture will be 1/16th the size of the color attachment.
				// So we skip the size check.
			} else {
				ERR_FAIL_COND_V_MSG((uint32_t)size.width != texture->width || (uint32_t)size.height != texture->height, RID(),
						"All textures in a framebuffer should be the same size.");
			}

			af.format = texture->format;
			af.samples = texture->samples;
			af.usage_flags = texture->usage_flags;

			_texture_make_mutable(texture, p_texture_attachments[i]);

			textures.push_back(texture->driver_id);
			trackers.push_back(texture->draw_tracker);
		}
		attachments.write[i] = af;
	}

	ERR_FAIL_COND_V_MSG(!size_set, RID(), "All attachments unused.");

	FramebufferFormatID format_id = framebuffer_format_create_multipass(attachments, p_passes, p_view_count, vrs_attachment);
	if (format_id == INVALID_ID) {
		return RID();
	}

	ERR_FAIL_COND_V_MSG(p_format_check != INVALID_ID && format_id != p_format_check, RID(),
			"The format used to check this framebuffer differs from the intended framebuffer format.");

	Framebuffer framebuffer;
	framebuffer.format_id = format_id;
	framebuffer.texture_ids = p_texture_attachments;
	framebuffer.size = size;
	framebuffer.view_count = p_view_count;

	RDG::FramebufferCache *framebuffer_cache = RDG::framebuffer_cache_create();
	framebuffer_cache->width = size.width;
	framebuffer_cache->height = size.height;
	framebuffer_cache->textures = textures;
	framebuffer_cache->trackers = trackers;
	for (const AttachmentFormat &af : attachments) {
		const bool used = af.usage_flags != AttachmentFormat::UNUSED_ATTACHMENT;
		framebuffer_cache->texel_bytes.push_back(used ? get_image_format_pixel_size(af.format) * TEXTURE_SAMPLES_COUNT[af.samples] * p_view_count : 0);
	}
	framebuffer.framebuffer_cache = framebuffer_cache;

	RID id = framebuffer_owner.make_rid(framebuffer);
#ifdef DEV_ENABLED
	set_resource_name(id, "RID:" + itos(id.get_id()));
#endif

	for (int i = 0; i < p_texture_attachments.size(); i++) {
		if (p_texture_attachments[i].is_valid()) {
			_add_dependency(id, p_texture_attachments[i]);
		}
	}

	// This relies on the fact that HashMap will not change the address of an object after it's been inserted into the container.
	framebuffer_cache->render_pass_creation_user_data = (void *)(&framebuffer_formats[framebuffer.format_id].E->key());

	return id;
}

RenderingDevice::FramebufferFormatID RenderingDevice::framebuffer_get_format(RID p_framebuffer) {
	_THREAD_SAFE_METHOD_

	Framebuffer *framebuffer = framebuffer_owner.get_or_null(p_framebuffer);
	ERR_FAIL_NULL_V(framebuffer, INVALID_ID);

	return framebuffer->format_id;
}

Size2 RenderingDevice::framebuffer_get_size(RID p_framebuffer) {
	_THREAD_SAFE_METHOD_

	Framebuffer *framebuffer = framebuffer_owner.get_or_null(p_framebuffer);
	ERR_FAIL_NULL_V(framebuffer, Size2(0, 0));

	return framebuffer->size;
}

bool RenderingDevice::framebuffer_is_valid(RID p_framebuffer) const {
	_THREAD_SAFE_METHOD_

	return framebuffer_owner.owns(p_framebuffer);
}

void RenderingDevice::framebuffer_set_invalidation_callback(RID p_framebuffer, InvalidationCallback p_callback, void *p_userdata) {
	_THREAD_SAFE_METHOD_

	Framebuffer *framebuffer = framebuffer_owner.get_or_null(p_framebuffer);
	ERR_FAIL_NULL(framebuffer);

	framebuffer->invalidated_callback = p_callback;
	framebuffer->invalidated_callback_userdata = p_userdata;
}

/*****************/
/**** SAMPLER ****/
/*****************/

RID RenderingDevice::sampler_create(const SamplerState &p_state) {
	_THREAD_SAFE_METHOD_

	ERR_FAIL_INDEX_V(p_state.repeat_u, SAMPLER_REPEAT_MODE_MAX, RID());
	ERR_FAIL_INDEX_V(p_state.repeat_v, SAMPLER_REPEAT_MODE_MAX, RID());
	ERR_FAIL_INDEX_V(p_state.repeat_w, SAMPLER_REPEAT_MODE_MAX, RID());
	ERR_FAIL_INDEX_V(p_state.compare_op, COMPARE_OP_MAX, RID());
	ERR_FAIL_INDEX_V(p_state.border_color, SAMPLER_BORDER_COLOR_MAX, RID());

	RDD::SamplerID sampler = driver->sampler_create(p_state);
	ERR_FAIL_COND_V(!sampler, RID());

	RID id = sampler_owner.make_rid(sampler);
#ifdef DEV_ENABLED
	set_resource_name(id, "RID:" + itos(id.get_id()));
#endif
	return id;
}

bool RenderingDevice::sampler_is_format_supported_for_filter(DataFormat p_format, SamplerFilter p_sampler_filter) const {
	_THREAD_SAFE_METHOD_

	ERR_FAIL_INDEX_V(p_format, DATA_FORMAT_MAX, false);

	return driver->sampler_is_format_supported_for_filter(p_format, p_sampler_filter);
}

/***********************/
/**** VERTEX BUFFER ****/
/***********************/

RID RenderingDevice::vertex_buffer_create(uint32_t p_size_bytes, Span<uint8_t> p_data, BitField<BufferCreationBits> p_creation_bits, CreationSite p_site) {
	ERR_FAIL_COND_V(p_data.size() && (uint32_t)p_data.size() != p_size_bytes, RID());

	Buffer buffer;
	buffer.size = p_size_bytes;
	buffer.usage = RDD::BUFFER_USAGE_TRANSFER_FROM_BIT | RDD::BUFFER_USAGE_TRANSFER_TO_BIT | RDD::BUFFER_USAGE_VERTEX_BIT;
	if (p_creation_bits.has_flag(BUFFER_CREATION_AS_STORAGE_BIT)) {
		buffer.usage.set_flag(RDD::BUFFER_USAGE_STORAGE_BIT);
	}
	if (p_creation_bits.has_flag(BUFFER_CREATION_DYNAMIC_PERSISTENT_BIT)) {
		buffer.usage.set_flag(RDD::BUFFER_USAGE_DYNAMIC_PERSISTENT_BIT);

		// Persistent buffers expect frequent CPU -> GPU writes, so GPU writes should avoid the same path.
		buffer.usage.clear_flag(RDD::BUFFER_USAGE_TRANSFER_TO_BIT);
	}
	if (p_creation_bits.has_flag(BUFFER_CREATION_DEVICE_ADDRESS_BIT)) {
		buffer.usage.set_flag(RDD::BUFFER_USAGE_DEVICE_ADDRESS_BIT);
	}
	if (p_creation_bits.has_flag(BUFFER_CREATION_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT)) {
		buffer.usage.set_flag(RDD::BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT);
	}
	buffer.driver_id = driver->buffer_create(buffer.size, buffer.usage, RDD::MEMORY_ALLOCATION_TYPE_GPU, frames_drawn);
	ERR_FAIL_COND_V(!buffer.driver_id, RID());

	// Vertex buffers are assumed to be immutable unless they don't have initial data or they've been marked for storage explicitly.
	if (p_data.is_empty() || p_creation_bits.has_flag(BUFFER_CREATION_AS_STORAGE_BIT) || p_creation_bits.has_flag(BUFFER_CREATION_DYNAMIC_PERSISTENT_BIT)) {
		buffer.draw_tracker = RDG::resource_tracker_create();
		buffer.draw_tracker->buffer_driver_id = buffer.driver_id;
	}

	if (p_data.size()) {
		_buffer_initialize(&buffer, p_data);
	}

	buffer_memory.add(buffer.size);

	buffer.creation_site = p_site;
	RID id = vertex_buffer_owner.make_rid(buffer);
#ifdef DEV_ENABLED
	set_resource_name(id, "RID:" + itos(id.get_id()));
#endif
	return id;
}

// Internally reference counted, this ID is warranted to be unique for the same description, but needs to be freed as many times as it was allocated.
RenderingDevice::VertexFormatID RenderingDevice::vertex_format_create(const Vector<VertexAttribute> &p_vertex_descriptions) {
	_THREAD_SAFE_METHOD_

	VertexDescriptionKey key;
	key.vertex_formats = p_vertex_descriptions;

	VertexFormatID *idptr = vertex_format_cache.getptr(key);
	if (idptr) {
		return *idptr;
	}

	VertexAttributeBindingsMap bindings;
	bool has_implicit = false;
	bool has_explicit = false;
	Vector<VertexAttribute> vertex_descriptions = p_vertex_descriptions;
	HashSet<int> used_locations;
	for (int i = 0; i < vertex_descriptions.size(); i++) {
		VertexAttribute &attr = vertex_descriptions.write[i];
		ERR_CONTINUE(attr.format >= DATA_FORMAT_MAX);
		ERR_FAIL_COND_V(used_locations.has(attr.location), INVALID_ID);

		ERR_FAIL_COND_V_MSG(get_format_vertex_size(attr.format) == 0, INVALID_ID,
				vformat("Data format for attribute (%d), '%s', is not valid for a vertex array.", attr.location, String(FORMAT_NAMES[attr.format])));

		if (attr.binding == UINT32_MAX) {
			attr.binding = i; // Implicitly assigned binding
			has_implicit = true;
		} else {
			has_explicit = true;
		}
		ERR_FAIL_COND_V_MSG(!(has_implicit ^ has_explicit), INVALID_ID, "Vertex attributes must use either all explicit or all implicit bindings.");

		const VertexAttributeBinding *existing = bindings.getptr(attr.binding);
		if (!existing) {
			bindings.insert(attr.binding, VertexAttributeBinding(attr.stride, attr.frequency));
		} else {
			ERR_FAIL_COND_V_MSG(existing->stride != attr.stride, INVALID_ID,
					vformat("Vertex attributes with binding (%d) have an inconsistent stride.", attr.binding));
			ERR_FAIL_COND_V_MSG(existing->frequency != attr.frequency, INVALID_ID,
					vformat("Vertex attributes with binding (%d) have an inconsistent frequency.", attr.binding));
		}

		used_locations.insert(attr.location);
	}

	RDD::VertexFormatID driver_id = driver->vertex_format_create(vertex_descriptions, bindings);
	ERR_FAIL_COND_V(!driver_id, 0);

	VertexFormatID id = (vertex_format_cache.size() | ((int64_t)ID_TYPE_VERTEX_FORMAT << ID_BASE_SHIFT));
	vertex_format_cache[key] = id;
	VertexDescriptionCache &ce = vertex_formats.insert(id, VertexDescriptionCache())->value;
	ce.vertex_formats = vertex_descriptions;
	ce.bindings = std::move(bindings);
	ce.driver_id = driver_id;
	return id;
}

RID RenderingDevice::vertex_array_create(uint32_t p_vertex_count, VertexFormatID p_vertex_format, const Vector<RID> &p_src_buffers, const Vector<uint64_t> &p_offsets) {
	_THREAD_SAFE_METHOD_

	ERR_FAIL_COND_V(!vertex_formats.has(p_vertex_format), RID());
	const VertexDescriptionCache &vd = vertex_formats[p_vertex_format];

	VertexArray vertex_array;

	if (p_offsets.is_empty()) {
		vertex_array.offsets.resize_initialized(p_src_buffers.size());
	} else {
		ERR_FAIL_COND_V(p_offsets.size() != p_src_buffers.size(), RID());
		vertex_array.offsets = p_offsets;
	}

	vertex_array.vertex_count = p_vertex_count;
	vertex_array.description = p_vertex_format;
	vertex_array.max_instances_allowed = 0xFFFFFFFF; // By default as many as you want.
	vertex_array.buffers.resize(p_src_buffers.size());

	HashSet<RID> unique_buffers;
	unique_buffers.reserve(p_src_buffers.size());

	for (const VertexAttribute &atf : vd.vertex_formats) {
		ERR_FAIL_COND_V_MSG(atf.binding >= p_src_buffers.size(), RID(), vformat("Vertex attribute location (%d) is missing a buffer for binding (%d).", atf.location, atf.binding));
		RID buf = p_src_buffers[atf.binding];
		ERR_FAIL_COND_V(!vertex_buffer_owner.owns(buf), RID());

		Buffer *buffer = vertex_buffer_owner.get_or_null(buf);

		// Validate with buffer.
		{
			uint32_t element_size = get_format_vertex_size(atf.format);
			ERR_FAIL_COND_V(element_size == 0, RID()); // Should never happen since this was prevalidated.

			if (atf.frequency == VERTEX_FREQUENCY_VERTEX) {
				// Validate size for regular drawing.
				uint64_t total_size = uint64_t(atf.stride) * (p_vertex_count - 1) + atf.offset + element_size;
				ERR_FAIL_COND_V_MSG(total_size > buffer->size, RID(),
						vformat("Vertex attribute (%d) will read past the end of the buffer.", atf.location));

			} else {
				// Validate size for instances drawing.
				uint64_t available = buffer->size - atf.offset;
				ERR_FAIL_COND_V_MSG(available < element_size, RID(),
						vformat("Vertex attribute (%d) uses instancing, but it's just too small.", atf.location));

				uint32_t instances_allowed = available / atf.stride;

				// The remaining space might be able to fit another instance.
				if ((available % atf.stride) >= element_size) {
					++instances_allowed;
				}

				vertex_array.max_instances_allowed = MIN(instances_allowed, vertex_array.max_instances_allowed);
			}
		}

		vertex_array.buffers.write[atf.binding] = buffer->driver_id;

		if (unique_buffers.has(buf)) {
			// No need to add dependencies multiple times.
			continue;
		}

		unique_buffers.insert(buf);

		if (buffer->draw_tracker != nullptr) {
			vertex_array.draw_trackers.push_back(buffer->draw_tracker);
		} else {
			vertex_array.untracked_buffers.insert(buf);
		}

		if (buffer->transfer_worker_index >= 0) {
			vertex_array.transfer_worker_indices.push_back(buffer->transfer_worker_index);
			vertex_array.transfer_worker_operations.push_back(buffer->transfer_worker_operation);
		}
	}

	RID id = vertex_array_owner.make_rid(vertex_array);
	for (const RID &buf : unique_buffers) {
		_add_dependency(id, buf);
	}

	return id;
}

RID RenderingDevice::index_buffer_create(uint32_t p_index_count, IndexBufferFormat p_format, Span<uint8_t> p_data, bool p_use_restart_indices, BitField<BufferCreationBits> p_creation_bits, CreationSite p_site) {
	ERR_FAIL_COND_V(p_index_count == 0, RID());

	IndexBuffer index_buffer;
	index_buffer.format = p_format;
	index_buffer.supports_restart_indices = p_use_restart_indices;
	index_buffer.index_count = p_index_count;
	uint32_t size_bytes = p_index_count * ((p_format == INDEX_BUFFER_FORMAT_UINT16) ? 2 : 4);
#ifdef DEBUG_ENABLED
	if (p_data.size()) {
		index_buffer.max_index = 0;
		ERR_FAIL_COND_V_MSG((uint32_t)p_data.size() != size_bytes, RID(),
				"Default index buffer initializer array size (" + itos(p_data.size()) + ") does not match format required size (" + itos(size_bytes) + ").");
		const uint8_t *r = p_data.ptr();
		if (p_format == INDEX_BUFFER_FORMAT_UINT16) {
			const uint16_t *index16 = (const uint16_t *)r;
			for (uint32_t i = 0; i < p_index_count; i++) {
				if (p_use_restart_indices && index16[i] == 0xFFFF) {
					continue; // Restart index, ignore.
				}
				index_buffer.max_index = MAX(index16[i], index_buffer.max_index);
			}
		} else {
			const uint32_t *index32 = (const uint32_t *)r;
			for (uint32_t i = 0; i < p_index_count; i++) {
				if (p_use_restart_indices && index32[i] == 0xFFFFFFFF) {
					continue; // Restart index, ignore.
				}
				index_buffer.max_index = MAX(index32[i], index_buffer.max_index);
			}
		}
	} else {
		index_buffer.max_index = 0xFFFFFFFF;
	}
#else
	index_buffer.max_index = 0xFFFFFFFF;
#endif
	index_buffer.size = size_bytes;
	index_buffer.usage = (RDD::BUFFER_USAGE_TRANSFER_FROM_BIT | RDD::BUFFER_USAGE_TRANSFER_TO_BIT | RDD::BUFFER_USAGE_INDEX_BIT);
	if (p_creation_bits.has_flag(BUFFER_CREATION_AS_STORAGE_BIT)) {
		index_buffer.usage.set_flag(RDD::BUFFER_USAGE_STORAGE_BIT);
	}
	if (p_creation_bits.has_flag(BUFFER_CREATION_DEVICE_ADDRESS_BIT)) {
		index_buffer.usage.set_flag(RDD::BUFFER_USAGE_DEVICE_ADDRESS_BIT);
	}
	if (p_creation_bits.has_flag(BUFFER_CREATION_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT)) {
		index_buffer.usage.set_flag(RDD::BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT);
	}
	index_buffer.driver_id = driver->buffer_create(index_buffer.size, index_buffer.usage, RDD::MEMORY_ALLOCATION_TYPE_GPU, frames_drawn);
	ERR_FAIL_COND_V(!index_buffer.driver_id, RID());

	// Index buffers are assumed to be immutable unless they don't have initial data.
	if (p_data.is_empty()) {
		index_buffer.draw_tracker = RDG::resource_tracker_create();
		index_buffer.draw_tracker->buffer_driver_id = index_buffer.driver_id;
	}

	if (p_data.size()) {
		_buffer_initialize(&index_buffer, p_data);
	}

	buffer_memory.add(index_buffer.size);

	index_buffer.creation_site = p_site;
	RID id = index_buffer_owner.make_rid(index_buffer);
#ifdef DEV_ENABLED
	set_resource_name(id, "RID:" + itos(id.get_id()));
#endif
	return id;
}

RID RenderingDevice::index_buffer_create_range(RID p_index_buffer, uint32_t p_first_index, uint32_t p_index_count, CreationSite p_site) {
	_THREAD_SAFE_METHOD_

	const IndexBuffer *whole = index_buffer_owner.get_or_null(p_index_buffer);
	ERR_FAIL_NULL_V(whole, RID());
	ERR_FAIL_COND_V_MSG(whole->is_range || whole->draw_tracker != nullptr, RID(), "Only an index buffer made with its data, and not a part of one itself, can have parts.");
	ERR_FAIL_COND_V(p_index_count == 0 || uint64_t(p_first_index) + p_index_count > whole->index_count, RID());
	const uint32_t index_size = whole->format == INDEX_BUFFER_FORMAT_UINT16 ? 2 : 4;
	ERR_FAIL_COND_V((uint64_t(p_first_index) * index_size) % BUFFER_RANGE_ALIGNMENT != 0, RID());

	IndexBuffer range = *whole; // The upload it waits for (transfer_worker_operation) included.
	range.is_range = true;
	range.index_count = p_index_count;
	range.size = p_index_count * index_size;
	range.driver_id = driver->buffer_create_range(whole->driver_id, uint64_t(p_first_index) * index_size, range.size);
	ERR_FAIL_COND_V(!range.driver_id, RID());
	range.debug_name = String();
	range.creation_site = p_site;

	RID id = index_buffer_owner.make_rid(range);
	_add_dependency(id, p_index_buffer);
	return id;
}

RID RenderingDevice::index_array_create(RID p_index_buffer, uint32_t p_index_offset, uint32_t p_index_count) {
	_THREAD_SAFE_METHOD_

	ERR_FAIL_COND_V(!index_buffer_owner.owns(p_index_buffer), RID());

	IndexBuffer *index_buffer = index_buffer_owner.get_or_null(p_index_buffer);

	ERR_FAIL_COND_V(p_index_count == 0, RID());
	ERR_FAIL_COND_V(p_index_offset + p_index_count > index_buffer->index_count, RID());

	IndexArray index_array;
	index_array.max_index = index_buffer->max_index;
	index_array.driver_id = index_buffer->driver_id;
	index_array.draw_tracker = index_buffer->draw_tracker;
	index_array.offset = p_index_offset;
	index_array.indices = p_index_count;
	index_array.format = index_buffer->format;
	index_array.supports_restart_indices = index_buffer->supports_restart_indices;
	index_array.transfer_worker_index = index_buffer->transfer_worker_index;
	index_array.transfer_worker_operation = index_buffer->transfer_worker_operation;

	RID id = index_array_owner.make_rid(index_array);
	_add_dependency(id, p_index_buffer);
	return id;
}

/****************/
/**** SHADER ****/
/****************/

// Keep the values in sync with the `UniformType` enum (file rendering_device_commons.h).
static const char *SHADER_UNIFORM_NAMES[RenderingDevice::UNIFORM_TYPE_MAX] = {
	"Sampler",
	"CombinedSampler", // UNIFORM_TYPE_SAMPLER_WITH_TEXTURE
	"Texture",
	"Image",
	"TextureBuffer",
	"SamplerTextureBuffer",
	"ImageBuffer",
	"UniformBuffer",
	"StorageBuffer",
	"InputAttachment",
	"UniformBufferDynamic",
	"StorageBufferDynamic",
};

String RenderingDevice::_shader_uniform_debug(RID p_shader, int p_set) {
	String ret;
	const Shader *shader = shader_owner.get_or_null(p_shader);
	ERR_FAIL_NULL_V(shader, String());
	for (int i = 0; i < shader->uniform_sets.size(); i++) {
		if (p_set >= 0 && i != p_set) {
			continue;
		}
		for (int j = 0; j < shader->uniform_sets[i].size(); j++) {
			const ShaderUniform &ui = shader->uniform_sets[i][j];
			if (!ret.is_empty()) {
				ret += "\n";
			}
			ret += "Set: " + itos(i) + " Binding: " + itos(ui.binding) + " Type: " + SHADER_UNIFORM_NAMES[ui.type] + " Writable: " + (ui.writable ? "Y" : "N") + " Length: " + itos(ui.length);
		}
	}
	return ret;
}

Vector<uint8_t> RenderingDevice::shader_compile_binary_from_spirv(const Vector<ShaderStageSPIRVData> &p_spirv, const String &p_shader_name) {
	const RenderingShaderContainerFormat &container_format = driver->get_shader_container_format();
	Ref<RenderingShaderContainer> shader_container = container_format.create_container();
	ERR_FAIL_COND_V(shader_container.is_null(), Vector<uint8_t>());

	// Compile shader binary from SPIR-V.
	bool code_compiled = shader_container->set_code_from_spirv(p_shader_name, p_spirv);
	ERR_FAIL_COND_V_MSG(!code_compiled, Vector<uint8_t>(), vformat("Failed to compile code to native for SPIR-V."));

	return shader_container->to_bytes();
}

RID RenderingDevice::shader_create_from_bytecode(const Vector<uint8_t> &p_shader_binary, RID p_placeholder) {
	// Immutable samplers :
	// Expanding api when creating shader to allow passing optionally a set of immutable samplers
	// keeping existing api but extending it by sending an empty set.
	Vector<PipelineImmutableSampler> immutable_samplers;
	return shader_create_from_bytecode_with_samplers(p_shader_binary, p_placeholder, immutable_samplers);
}

RID RenderingDevice::shader_create_from_bytecode_with_samplers(const Vector<uint8_t> &p_shader_binary, RID p_placeholder, const Vector<PipelineImmutableSampler> &p_immutable_samplers) {
	Ref<RenderingShaderContainer> shader_container = driver->get_shader_container_format().create_container();
	ERR_FAIL_COND_V(shader_container.is_null(), RID());

	bool parsed_container = shader_container->from_bytes(p_shader_binary);
	ERR_FAIL_COND_V_MSG(!parsed_container, RID(), "Failed to parse shader container from binary.");

	Vector<RDD::ImmutableSampler> driver_immutable_samplers;
	for (const PipelineImmutableSampler &source_sampler : p_immutable_samplers) {
		RDD::ImmutableSampler driver_sampler;
		driver_sampler.type = source_sampler.uniform_type;
		driver_sampler.binding = source_sampler.binding;

		for (uint32_t j = 0; j < source_sampler.get_id_count(); j++) {
			RDD::SamplerID *sampler_driver_id = sampler_owner.get_or_null(source_sampler.get_id(j));
			driver_sampler.ids.push_back(*sampler_driver_id);
		}

		driver_immutable_samplers.append(driver_sampler);
	}

	RDD::ShaderID shader_id = driver->shader_create_from_container(shader_container, driver_immutable_samplers);
	ERR_FAIL_COND_V(!shader_id, RID());

	_THREAD_SAFE_METHOD_

	// All good, let's create modules.

	RID id;
	if (p_placeholder.is_null()) {
		id = shader_owner.make_rid();
	} else {
		id = p_placeholder;
	}

	Shader *shader = shader_owner.get_or_null(id);
	ERR_FAIL_NULL_V(shader, RID());

	*((ShaderReflection *)shader) = shader_container->get_shader_reflection();
	shader->name.clear();
	shader->name.append_utf8(shader_container->shader_name);
	shader->driver_id = shader_id;
	shader->layout_hash = driver->shader_get_layout_hash(shader_id);
	for (const RenderingShaderContainer::Shader &stage : shader_container->shaders) {
		shader->largest_stage_size = MAX(shader->largest_stage_size, MAX(stage.code_decompressed_size, uint32_t(stage.code_compressed_bytes.size())));
	}

	for (int i = 0; i < shader->uniform_sets.size(); i++) {
		uint32_t format = 0; // No format, default.

		if (shader->uniform_sets[i].size()) {
			// Sort and hash.

			shader->uniform_sets.write[i].sort();

			UniformSetFormat usformat;
			usformat.uniforms = shader->uniform_sets[i];
			RBMap<UniformSetFormat, uint32_t>::Element *E = uniform_set_format_cache.find(usformat);
			if (E) {
				format = E->get();
			} else {
				format = uniform_set_format_cache.size() + 1;
				uniform_set_format_cache.insert(usformat, format);
			}
		}

		shader->set_formats.push_back(format);

		uint64_t pre_raster_bindings = 0;
		for (const ShaderUniform &uniform : shader->uniform_sets[i]) {
			pre_raster_bindings |= uniform.pre_raster ? uint64_t(1) << MIN(uniform.binding, 63u) : 0;
		}
		shader->pre_raster_bindings.push_back(pre_raster_bindings);
	}

	for (ShaderStage stage : shader->stages_vector) {
		switch (stage) {
			case SHADER_STAGE_VERTEX:
				shader->stage_bits.set_flag(RDD::PIPELINE_STAGE_VERTEX_SHADER_BIT);
				break;
			case SHADER_STAGE_FRAGMENT:
				shader->stage_bits.set_flag(RDD::PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
				break;
			case SHADER_STAGE_TESSELATION_CONTROL:
				shader->stage_bits.set_flag(RDD::PIPELINE_STAGE_TESSELLATION_CONTROL_SHADER_BIT);
				break;
			case SHADER_STAGE_TESSELATION_EVALUATION:
				shader->stage_bits.set_flag(RDD::PIPELINE_STAGE_TESSELLATION_EVALUATION_SHADER_BIT);
				break;
			case SHADER_STAGE_COMPUTE:
				shader->stage_bits.set_flag(RDD::PIPELINE_STAGE_COMPUTE_SHADER_BIT);
				break;
			case SHADER_STAGE_RAYGEN:
			case SHADER_STAGE_ANY_HIT:
			case SHADER_STAGE_CLOSEST_HIT:
			case SHADER_STAGE_MISS:
			case SHADER_STAGE_INTERSECTION:
			case SHADER_STAGE_CALLABLE:
				shader->stage_bits.set_flag(RDD::PIPELINE_STAGE_RAY_TRACING_SHADER_BIT);
				break;
			case SHADER_STAGE_TASK:
				shader->stage_bits.set_flag(RDD::PIPELINE_STAGE_TASK_SHADER_BIT);
				break;
			case SHADER_STAGE_MESH:
				shader->stage_bits.set_flag(RDD::PIPELINE_STAGE_MESH_SHADER_BIT);
				break;
			default:
				DEV_ASSERT(false && "Unknown shader stage.");
				break;
		}
	}

#ifdef DEV_ENABLED
	set_resource_name(id, "RID:" + itos(id.get_id()));
#endif
	return id;
}

void RenderingDevice::shader_destroy_modules(RID p_shader) {
	Shader *shader = shader_owner.get_or_null(p_shader);
	ERR_FAIL_NULL(shader);
	driver->shader_destroy_modules(shader->driver_id);
}

RID RenderingDevice::shader_create_placeholder() {
	_THREAD_SAFE_METHOD_

	Shader shader;
	return shader_owner.make_rid(shader);
}

uint64_t RenderingDevice::shader_get_vertex_input_attribute_mask(RID p_shader) {
	_THREAD_SAFE_METHOD_

	const Shader *shader = shader_owner.get_or_null(p_shader);
	ERR_FAIL_NULL_V(shader, 0);
	return shader->vertex_input_mask;
}

/******************/
/**** UNIFORMS ****/
/******************/

RID RenderingDevice::uniform_buffer_create(uint32_t p_size_bytes, Span<uint8_t> p_data, BitField<BufferCreationBits> p_creation_bits, CreationSite p_site) {
	ERR_FAIL_COND_V(p_data.size() && (uint32_t)p_data.size() != p_size_bytes, RID());

	Buffer buffer;
	buffer.size = p_size_bytes;
	buffer.usage = (RDD::BUFFER_USAGE_TRANSFER_TO_BIT | RDD::BUFFER_USAGE_UNIFORM_BIT);
	if (p_creation_bits.has_flag(BUFFER_CREATION_DEVICE_ADDRESS_BIT)) {
		buffer.usage.set_flag(RDD::BUFFER_USAGE_DEVICE_ADDRESS_BIT);
	}
	if (p_creation_bits.has_flag(BUFFER_CREATION_DYNAMIC_PERSISTENT_BIT)) {
		buffer.usage.set_flag(RDD::BUFFER_USAGE_DYNAMIC_PERSISTENT_BIT);

		// This is a precaution: Persistent buffers are meant for frequent CPU -> GPU transfers.
		// Writing to this buffer from GPU might cause sync issues if both CPU & GPU try to write at the
		// same time. It's probably fine (since CPU always advances the pointer before writing) but let's
		// stick to the known/intended use cases and scream if we deviate from it.
		buffer.usage.clear_flag(RDD::BUFFER_USAGE_TRANSFER_TO_BIT);
	}
	buffer.driver_id = driver->buffer_create(buffer.size, buffer.usage, RDD::MEMORY_ALLOCATION_TYPE_GPU, frames_drawn);
	ERR_FAIL_COND_V(!buffer.driver_id, RID());

	// Uniform buffers are assumed to be immutable unless they don't have initial data.
	if (p_data.is_empty()) {
		buffer.draw_tracker = RDG::resource_tracker_create();
		buffer.draw_tracker->buffer_driver_id = buffer.driver_id;
	}

	if (p_data.size()) {
		_buffer_initialize(&buffer, p_data);
	}

	buffer_memory.add(buffer.size);

	buffer.creation_site = p_site;
	RID id = uniform_buffer_owner.make_rid(buffer);
#ifdef DEV_ENABLED
	set_resource_name(id, "RID:" + itos(id.get_id()));
#endif
	return id;
}

void RenderingDevice::_uniform_set_update_shared(UniformSet *p_uniform_set) {
	for (UniformSet::SharedTexture shared : p_uniform_set->shared_textures_to_update) {
		Texture *texture = texture_owner.get_or_null(shared.texture);
		ERR_CONTINUE(texture == nullptr);
		_texture_update_shared_fallback(shared.texture, texture, shared.writing);
	}
}

void RenderingDevice::_uniform_set_update_clears(UniformSet *p_uniform_set) {
	if (p_uniform_set->pending_clear_textures.is_empty()) {
		return;
	}

	for (RID texture_id : p_uniform_set->pending_clear_textures) {
		Texture *texture = texture_owner.get_or_null(texture_id);
		if (texture != nullptr) {
			_texture_check_pending_clear(texture_id, texture);
		}
	}

	p_uniform_set->pending_clear_textures.clear();
}

RID RenderingDevice::uniform_set_create(const VectorView<RD::Uniform> &p_uniforms, RID p_shader, uint32_t p_shader_set, bool p_linear_pool) {
	_THREAD_SAFE_METHOD_

	ERR_FAIL_COND_V(p_uniforms.size() == 0, RID());

	Shader *shader = shader_owner.get_or_null(p_shader);
	ERR_FAIL_NULL_V(shader, RID());

	ERR_FAIL_COND_V_MSG(p_shader_set >= (uint32_t)shader->uniform_sets.size() || shader->uniform_sets[p_shader_set].is_empty(), RID(),
			"Desired set (" + itos(p_shader_set) + ") not used by shader.");
	// See that all sets in shader are satisfied.

	const Vector<ShaderUniform> &set = shader->uniform_sets[p_shader_set];

	uint32_t uniform_count = p_uniforms.size();
	const Uniform *uniforms = p_uniforms.ptr();

	uint32_t set_uniform_count = set.size();
	const ShaderUniform *set_uniforms = set.ptr();

	LocalVector<RDD::BoundUniform> driver_uniforms;
	driver_uniforms.resize(set_uniform_count);

	// Used for verification to make sure a uniform set does not use a framebuffer bound texture.
	LocalVector<UniformSet::AttachableTexture> attachable_textures;
	Vector<RDG::ResourceTracker *> draw_trackers;
	Vector<RDG::ResourceUsage> draw_trackers_usage;
	LocalVector<uint32_t> draw_trackers_binding;
	HashMap<RID, RDG::ResourceUsage> untracked_usage;
	Vector<UniformSet::SharedTexture> shared_textures_to_update;
	LocalVector<RID> pending_clear_textures;
	Vector<RID> acceleration_structures;

	for (uint32_t i = 0; i < set_uniform_count; i++) {
		const ShaderUniform &set_uniform = set_uniforms[i];
		int uniform_idx = -1;
		for (int j = 0; j < (int)uniform_count; j++) {
			if (uniforms[j].binding == set_uniform.binding) {
				uniform_idx = j;
				break;
			}
		}
		ERR_FAIL_COND_V_MSG(uniform_idx == -1, RID(),
				"All the shader bindings for the given set must be covered by the uniforms provided. Binding (" + itos(set_uniform.binding) + "), set (" + itos(p_shader_set) + ") was not provided.");

		const Uniform &uniform = uniforms[uniform_idx];

		ERR_FAIL_INDEX_V(uniform.uniform_type, RD::UNIFORM_TYPE_MAX, RID());
		ERR_FAIL_COND_V_MSG(uniform.uniform_type != set_uniform.type, RID(), "Shader '" + shader->name + "' Mismatch uniform type for binding (" + itos(set_uniform.binding) + "), set (" + itos(p_shader_set) + "). Expected '" + SHADER_UNIFORM_NAMES[set_uniform.type] + "', supplied: '" + SHADER_UNIFORM_NAMES[uniform.uniform_type] + "'.");

		RDD::BoundUniform &driver_uniform = driver_uniforms[i];
		driver_uniform.type = uniform.uniform_type;
		driver_uniform.binding = uniform.binding;

		// Mark immutable samplers to be skipped when creating uniform set.
		driver_uniform.immutable_sampler = uniform.immutable_sampler;
		driver_uniform.variable_count = uniform.variable_count;

		switch (uniform.uniform_type) {
			case UNIFORM_TYPE_SAMPLER: {
				// Skip count validation for unbounded arrays (bindless).
				if (!set_uniform.unbounded && uniform.get_id_count() != (uint32_t)set_uniform.length) {
					if (set_uniform.length > 1) {
						ERR_FAIL_V_MSG(RID(), "Sampler (binding: " + itos(uniform.binding) + ") is an array of (" + itos(set_uniform.length) + ") sampler elements, so it should be provided equal number of sampler IDs to satisfy it (IDs provided: " + itos(uniform.get_id_count()) + ").");
					} else {
						ERR_FAIL_V_MSG(RID(), "Sampler (binding: " + itos(uniform.binding) + ") should provide one ID referencing a sampler (IDs provided: " + itos(uniform.get_id_count()) + ").");
					}
				}

				for (uint32_t j = 0; j < uniform.get_id_count(); j++) {
					RDD::SamplerID *sampler_driver_id = sampler_owner.get_or_null(uniform.get_id(j));
					ERR_FAIL_NULL_V_MSG(sampler_driver_id, RID(), "Sampler (binding: " + itos(uniform.binding) + ", index " + itos(j) + ") is not a valid sampler.");

					driver_uniform.ids.push_back(*sampler_driver_id);
				}
			} break;
			case UNIFORM_TYPE_SAMPLER_WITH_TEXTURE: {
				// Skip count validation for unbounded arrays (bindless).
				if (!set_uniform.unbounded && uniform.get_id_count() != (uint32_t)set_uniform.length * 2) {
					if (set_uniform.length > 1) {
						ERR_FAIL_V_MSG(RID(), "SamplerTexture (binding: " + itos(uniform.binding) + ") is an array of (" + itos(set_uniform.length) + ") sampler&texture elements, so it should provided twice the amount of IDs (sampler,texture pairs) to satisfy it (IDs provided: " + itos(uniform.get_id_count()) + ").");
					} else {
						ERR_FAIL_V_MSG(RID(), "SamplerTexture (binding: " + itos(uniform.binding) + ") should provide two IDs referencing a sampler and then a texture (IDs provided: " + itos(uniform.get_id_count()) + ").");
					}
				}

				for (uint32_t j = 0; j < uniform.get_id_count(); j += 2) {
					RDD::SamplerID *sampler_driver_id = sampler_owner.get_or_null(uniform.get_id(j + 0));
					ERR_FAIL_NULL_V_MSG(sampler_driver_id, RID(), "SamplerBuffer (binding: " + itos(uniform.binding) + ", index " + itos(j + 1) + ") is not a valid sampler.");

					RID texture_id = uniform.get_id(j + 1);
					Texture *texture = texture_owner.get_or_null(texture_id);
					ERR_FAIL_NULL_V_MSG(texture, RID(), "Texture (binding: " + itos(uniform.binding) + ", index " + itos(j) + ") is not a valid texture.");

					ERR_FAIL_COND_V_MSG(texture->type != set_uniform.texture_type, RID(),
							"Texture (binding: " + itos(uniform.binding) + ", index " + itos(j) + ") needs to have the same type as the uniform.");

					ERR_FAIL_COND_V_MSG(!(texture->usage_flags & TEXTURE_USAGE_SAMPLING_BIT), RID(),
							"Texture (binding: " + itos(uniform.binding) + ", index " + itos(j) + ") needs the TEXTURE_USAGE_SAMPLING_BIT usage flag set in order to be used as uniform.");

					if ((texture->usage_flags & (TEXTURE_USAGE_COLOR_ATTACHMENT_BIT | TEXTURE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | TEXTURE_USAGE_DEPTH_RESOLVE_ATTACHMENT_BIT | TEXTURE_USAGE_INPUT_ATTACHMENT_BIT))) {
						UniformSet::AttachableTexture attachable_texture;
						attachable_texture.bind = set_uniform.binding;
						attachable_texture.texture = texture->owner.is_valid() ? texture->owner : uniform.get_id(j + 1);
						attachable_textures.push_back(attachable_texture);
					}

					if (texture->pending_clear) {
						pending_clear_textures.push_back(texture_id);
					}

					RDD::TextureID driver_id = texture->driver_id;
					RDG::ResourceTracker *tracker = texture->draw_tracker;
					if (texture->shared_fallback != nullptr && texture->shared_fallback->texture.id != 0) {
						driver_id = texture->shared_fallback->texture;
						tracker = texture->shared_fallback->texture_tracker;
						shared_textures_to_update.push_back({ false, texture_id });
					}

					if (tracker != nullptr) {
						draw_trackers.push_back(tracker);
						draw_trackers_usage.push_back(RDG::RESOURCE_USAGE_TEXTURE_SAMPLE);
					} else {
						untracked_usage[texture_id] = RDG::RESOURCE_USAGE_TEXTURE_SAMPLE;
					}

					DEV_ASSERT(!texture->owner.is_valid() || texture_owner.get_or_null(texture->owner));

					driver_uniform.ids.push_back(*sampler_driver_id);
					driver_uniform.ids.push_back(driver_id);
					_check_transfer_worker_texture(texture);
				}
			} break;
			case UNIFORM_TYPE_TEXTURE: {
				// Skip count validation for unbounded arrays (bindless).
				if (!set_uniform.unbounded && uniform.get_id_count() != (uint32_t)set_uniform.length) {
					if (set_uniform.length > 1) {
						ERR_FAIL_V_MSG(RID(), "Texture (binding: " + itos(uniform.binding) + ") is an array of (" + itos(set_uniform.length) + ") textures, so it should be provided equal number of texture IDs to satisfy it (IDs provided: " + itos(uniform.get_id_count()) + ").");
					} else {
						ERR_FAIL_V_MSG(RID(), "Texture (binding: " + itos(uniform.binding) + ") should provide one ID referencing a texture (IDs provided: " + itos(uniform.get_id_count()) + ").");
					}
				}

				for (uint32_t j = 0; j < uniform.get_id_count(); j++) {
					RID texture_id = uniform.get_id(j);
					Texture *texture = texture_owner.get_or_null(texture_id);
					ERR_FAIL_NULL_V_MSG(texture, RID(), "Texture (binding: " + itos(uniform.binding) + ", index " + itos(j) + ") is not a valid texture.");

					ERR_FAIL_COND_V_MSG(texture->type != set_uniform.texture_type, RID(),
							"Texture (binding: " + itos(uniform.binding) + ", index " + itos(j) + ") needs to have the same type as the uniform.");

					ERR_FAIL_COND_V_MSG(!(texture->usage_flags & TEXTURE_USAGE_SAMPLING_BIT), RID(),
							"Texture (binding: " + itos(uniform.binding) + ", index " + itos(j) + ") needs the TEXTURE_USAGE_SAMPLING_BIT usage flag set in order to be used as uniform.");

					if ((texture->usage_flags & (TEXTURE_USAGE_COLOR_ATTACHMENT_BIT | TEXTURE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | TEXTURE_USAGE_DEPTH_RESOLVE_ATTACHMENT_BIT | TEXTURE_USAGE_INPUT_ATTACHMENT_BIT))) {
						UniformSet::AttachableTexture attachable_texture;
						attachable_texture.bind = set_uniform.binding;
						attachable_texture.texture = texture->owner.is_valid() ? texture->owner : uniform.get_id(j);
						attachable_textures.push_back(attachable_texture);
					}

					if (texture->pending_clear) {
						pending_clear_textures.push_back(texture_id);
					}

					RDD::TextureID driver_id = texture->driver_id;
					RDG::ResourceTracker *tracker = texture->draw_tracker;
					if (texture->shared_fallback != nullptr && texture->shared_fallback->texture.id != 0) {
						driver_id = texture->shared_fallback->texture;
						tracker = texture->shared_fallback->texture_tracker;
						shared_textures_to_update.push_back({ false, texture_id });
					}

					if (tracker != nullptr) {
						draw_trackers.push_back(tracker);
						draw_trackers_usage.push_back(RDG::RESOURCE_USAGE_TEXTURE_SAMPLE);
					} else {
						untracked_usage[texture_id] = RDG::RESOURCE_USAGE_TEXTURE_SAMPLE;
					}

					DEV_ASSERT(!texture->owner.is_valid() || texture_owner.get_or_null(texture->owner));

					driver_uniform.ids.push_back(driver_id);
					_check_transfer_worker_texture(texture);
				}
			} break;
			case UNIFORM_TYPE_IMAGE: {
				if (uniform.get_id_count() != (uint32_t)set_uniform.length) {
					if (set_uniform.length > 1) {
						ERR_FAIL_V_MSG(RID(), "Image (binding: " + itos(uniform.binding) + ") is an array of (" + itos(set_uniform.length) + ") textures, so it should be provided equal number of texture IDs to satisfy it (IDs provided: " + itos(uniform.get_id_count()) + ").");
					} else {
						ERR_FAIL_V_MSG(RID(), "Image (binding: " + itos(uniform.binding) + ") should provide one ID referencing a texture (IDs provided: " + itos(uniform.get_id_count()) + ").");
					}
				}

				for (uint32_t j = 0; j < uniform.get_id_count(); j++) {
					RID texture_id = uniform.get_id(j);
					Texture *texture = texture_owner.get_or_null(texture_id);

					ERR_FAIL_NULL_V_MSG(texture, RID(),
							"Image (binding: " + itos(uniform.binding) + ", index " + itos(j) + ") is not a valid texture.");

					ERR_FAIL_COND_V_MSG(texture->type != set_uniform.texture_type, RID(),
							"Image (binding: " + itos(uniform.binding) + ", index " + itos(j) + ") needs to have the same texture type as the uniform.");

					if (likely(set_uniform.texture_format != RD::DATA_FORMAT_MAX) && unlikely(texture->format != set_uniform.texture_format)) {
						print_verbose("Image (binding: " + itos(uniform.binding) + ", index " + itos(j) + ") needs to have the same texture format as the uniform (expected: " + String(FORMAT_NAMES[set_uniform.texture_format]) + ", actual: " + String(FORMAT_NAMES[texture->format]) + ").");
					}

					ERR_FAIL_COND_V_MSG(!(texture->usage_flags & TEXTURE_USAGE_STORAGE_BIT), RID(),
							"Image (binding: " + itos(uniform.binding) + ", index " + itos(j) + ") needs the TEXTURE_USAGE_STORAGE_BIT usage flag set in order to be used as uniform.");

					if (texture->owner.is_null() && texture->shared_fallback != nullptr) {
						shared_textures_to_update.push_back({ true, texture_id });
					}

					if (texture->pending_clear) {
						pending_clear_textures.push_back(texture_id);
					}

					if (_texture_make_mutable(texture, texture_id)) {
						// The texture must be mutable as a layout transition will be required.
						draw_graph.add_synchronization();
					}

					if (texture->draw_tracker != nullptr) {
						draw_trackers.push_back(texture->draw_tracker);

						if (set_uniform.writable) {
							draw_trackers_usage.push_back(RDG::RESOURCE_USAGE_STORAGE_IMAGE_READ_WRITE);
						} else {
							draw_trackers_usage.push_back(RDG::RESOURCE_USAGE_STORAGE_IMAGE_READ);
						}
					}

					DEV_ASSERT(!texture->owner.is_valid() || texture_owner.get_or_null(texture->owner));

					driver_uniform.ids.push_back(texture->driver_id);
					_check_transfer_worker_texture(texture);
				}
			} break;
			case UNIFORM_TYPE_TEXTURE_BUFFER: {
				if (uniform.get_id_count() != (uint32_t)set_uniform.length) {
					if (set_uniform.length > 1) {
						ERR_FAIL_V_MSG(RID(), "Buffer (binding: " + itos(uniform.binding) + ") is an array of (" + itos(set_uniform.length) + ") texture buffer elements, so it should be provided equal number of texture buffer IDs to satisfy it (IDs provided: " + itos(uniform.get_id_count()) + ").");
					} else {
						ERR_FAIL_V_MSG(RID(), "Buffer (binding: " + itos(uniform.binding) + ") should provide one ID referencing a texture buffer (IDs provided: " + itos(uniform.get_id_count()) + ").");
					}
				}

				for (uint32_t j = 0; j < uniform.get_id_count(); j++) {
					RID buffer_id = uniform.get_id(j);
					Buffer *buffer = texture_buffer_owner.get_or_null(buffer_id);
					ERR_FAIL_NULL_V_MSG(buffer, RID(), "Texture Buffer (binding: " + itos(uniform.binding) + ", index " + itos(j) + ") is not a valid texture buffer.");

					if (set_uniform.writable && _buffer_make_mutable(buffer, buffer_id)) {
						// The buffer must be mutable if it's used for writing.
						draw_graph.add_synchronization();
					}

					if (buffer->draw_tracker != nullptr) {
						draw_trackers.push_back(buffer->draw_tracker);

						if (set_uniform.writable) {
							draw_trackers_usage.push_back(RDG::RESOURCE_USAGE_TEXTURE_BUFFER_READ_WRITE);
						} else {
							draw_trackers_usage.push_back(RDG::RESOURCE_USAGE_TEXTURE_BUFFER_READ);
						}
					} else {
						untracked_usage[buffer_id] = RDG::RESOURCE_USAGE_TEXTURE_BUFFER_READ;
					}

					driver_uniform.ids.push_back(buffer->driver_id);
					_check_transfer_worker_buffer(buffer);
				}
			} break;
			case UNIFORM_TYPE_SAMPLER_WITH_TEXTURE_BUFFER: {
				if (uniform.get_id_count() != (uint32_t)set_uniform.length * 2) {
					if (set_uniform.length > 1) {
						ERR_FAIL_V_MSG(RID(), "SamplerBuffer (binding: " + itos(uniform.binding) + ") is an array of (" + itos(set_uniform.length) + ") sampler buffer elements, so it should provided twice the amount of IDs (sampler,buffer pairs) to satisfy it (IDs provided: " + itos(uniform.get_id_count()) + ").");
					} else {
						ERR_FAIL_V_MSG(RID(), "SamplerBuffer (binding: " + itos(uniform.binding) + ") should provide two IDs referencing a sampler and then a texture buffer (IDs provided: " + itos(uniform.get_id_count()) + ").");
					}
				}

				for (uint32_t j = 0; j < uniform.get_id_count(); j += 2) {
					RDD::SamplerID *sampler_driver_id = sampler_owner.get_or_null(uniform.get_id(j + 0));
					ERR_FAIL_NULL_V_MSG(sampler_driver_id, RID(), "SamplerBuffer (binding: " + itos(uniform.binding) + ", index " + itos(j + 1) + ") is not a valid sampler.");

					RID buffer_id = uniform.get_id(j + 1);
					Buffer *buffer = texture_buffer_owner.get_or_null(buffer_id);
					ERR_FAIL_NULL_V_MSG(buffer, RID(), "SamplerBuffer (binding: " + itos(uniform.binding) + ", index " + itos(j + 1) + ") is not a valid texture buffer.");

					if (buffer->draw_tracker != nullptr) {
						draw_trackers.push_back(buffer->draw_tracker);
						draw_trackers_usage.push_back(RDG::RESOURCE_USAGE_TEXTURE_BUFFER_READ);
					} else {
						untracked_usage[buffer_id] = RDG::RESOURCE_USAGE_TEXTURE_BUFFER_READ;
					}

					driver_uniform.ids.push_back(*sampler_driver_id);
					driver_uniform.ids.push_back(buffer->driver_id);
					_check_transfer_worker_buffer(buffer);
				}
			} break;
			case UNIFORM_TYPE_IMAGE_BUFFER: {
				// Todo.
			} break;
			case UNIFORM_TYPE_UNIFORM_BUFFER:
			case UNIFORM_TYPE_UNIFORM_BUFFER_DYNAMIC: {
				ERR_FAIL_COND_V_MSG(uniform.get_id_count() != 1, RID(),
						"Uniform buffer supplied (binding: " + itos(uniform.binding) + ") must provide one ID (" + itos(uniform.get_id_count()) + " provided).");

				RID buffer_id = uniform.get_id(0);
				Buffer *buffer = uniform_buffer_owner.get_or_null(buffer_id);
				ERR_FAIL_NULL_V_MSG(buffer, RID(), "Uniform buffer supplied (binding: " + itos(uniform.binding) + ") is invalid.");

				ERR_FAIL_COND_V_MSG(buffer->size < (uint32_t)set_uniform.length, RID(),
						"Uniform buffer supplied (binding: " + itos(uniform.binding) + ") size (" + itos(buffer->size) + ") is smaller than size of shader uniform: (" + itos(set_uniform.length) + ").");

				if (buffer->draw_tracker != nullptr) {
					draw_trackers.push_back(buffer->draw_tracker);
					draw_trackers_usage.push_back(RDG::RESOURCE_USAGE_UNIFORM_BUFFER_READ);
				} else {
					untracked_usage[buffer_id] = RDG::RESOURCE_USAGE_UNIFORM_BUFFER_READ;
				}

				driver_uniform.ids.push_back(buffer->driver_id);
				_check_transfer_worker_buffer(buffer);
			} break;
			case UNIFORM_TYPE_STORAGE_BUFFER:
			case UNIFORM_TYPE_STORAGE_BUFFER_DYNAMIC: {
				ERR_FAIL_COND_V_MSG(uniform.get_id_count() != 1, RID(),
						"Storage buffer supplied (binding: " + itos(uniform.binding) + ") must provide one ID (" + itos(uniform.get_id_count()) + " provided).");

				Buffer *buffer = nullptr;

				RID buffer_id = uniform.get_id(0);
				if (storage_buffer_owner.owns(buffer_id)) {
					buffer = storage_buffer_owner.get_or_null(buffer_id);
				} else if (vertex_buffer_owner.owns(buffer_id)) {
					buffer = vertex_buffer_owner.get_or_null(buffer_id);

					ERR_FAIL_COND_V_MSG(!(buffer->usage.has_flag(RDD::BUFFER_USAGE_STORAGE_BIT)), RID(), "Vertex buffer supplied (binding: " + itos(uniform.binding) + ") was not created with storage flag.");
				} else if (index_buffer_owner.owns(buffer_id)) {
					buffer = index_buffer_owner.get_or_null(buffer_id);

					ERR_FAIL_COND_V_MSG(!(buffer->usage.has_flag(RDD::BUFFER_USAGE_STORAGE_BIT)), RID(), "Index buffer supplied (binding: " + itos(uniform.binding) + ") was not created with storage flag.");
				}
				ERR_FAIL_NULL_V_MSG(buffer, RID(), "Storage buffer supplied (binding: " + itos(uniform.binding) + ") is invalid.");

				// If 0, then it's sized on link time.
				ERR_FAIL_COND_V_MSG(set_uniform.length > 0 && buffer->size != (uint32_t)set_uniform.length, RID(),
						"Storage buffer supplied (binding: " + itos(uniform.binding) + ") size (" + itos(buffer->size) + ") does not match size of shader uniform: (" + itos(set_uniform.length) + ").");

				const bool writable = set_uniform.writable && !buffer->stand_in;
				if (writable && _buffer_make_mutable(buffer, buffer_id)) {
					// The buffer must be mutable if it's used for writing.
					draw_graph.add_synchronization();
				}

				if (buffer->draw_tracker != nullptr) {
					draw_trackers.push_back(buffer->draw_tracker);

					if (writable) {
						draw_trackers_usage.push_back(RDG::RESOURCE_USAGE_STORAGE_BUFFER_READ_WRITE);
					} else {
						draw_trackers_usage.push_back(RDG::RESOURCE_USAGE_STORAGE_BUFFER_READ);
					}
				} else {
					untracked_usage[buffer_id] = RDG::RESOURCE_USAGE_STORAGE_BUFFER_READ;
				}

				driver_uniform.ids.push_back(buffer->driver_id);
				_check_transfer_worker_buffer(buffer);
			} break;
			case UNIFORM_TYPE_INPUT_ATTACHMENT: {
				ERR_FAIL_COND_V_MSG(shader->pipeline_type != PIPELINE_TYPE_RASTERIZATION, RID(), "InputAttachment (binding: " + itos(uniform.binding) + ") supplied for non-render shader (this is not allowed).");

				if (uniform.get_id_count() != (uint32_t)set_uniform.length) {
					if (set_uniform.length > 1) {
						ERR_FAIL_V_MSG(RID(), "InputAttachment (binding: " + itos(uniform.binding) + ") is an array of (" + itos(set_uniform.length) + ") textures, so it should be provided equal number of texture IDs to satisfy it (IDs provided: " + itos(uniform.get_id_count()) + ").");
					} else {
						ERR_FAIL_V_MSG(RID(), "InputAttachment (binding: " + itos(uniform.binding) + ") should provide one ID referencing a texture (IDs provided: " + itos(uniform.get_id_count()) + ").");
					}
				}

				for (uint32_t j = 0; j < uniform.get_id_count(); j++) {
					RID texture_id = uniform.get_id(j);
					Texture *texture = texture_owner.get_or_null(texture_id);

					ERR_FAIL_NULL_V_MSG(texture, RID(),
							"InputAttachment (binding: " + itos(uniform.binding) + ", index " + itos(j) + ") is not a valid texture.");

					ERR_FAIL_COND_V_MSG(!(texture->usage_flags & TEXTURE_USAGE_SAMPLING_BIT), RID(),
							"InputAttachment (binding: " + itos(uniform.binding) + ", index " + itos(j) + ") needs the TEXTURE_USAGE_SAMPLING_BIT usage flag set in order to be used as uniform.");

					DEV_ASSERT(!texture->owner.is_valid() || texture_owner.get_or_null(texture->owner));

					driver_uniform.ids.push_back(texture->driver_id);
					_check_transfer_worker_texture(texture);
				}
			} break;
			case UNIFORM_TYPE_ACCELERATION_STRUCTURE: {
				ERR_FAIL_COND_V_MSG(uniform.get_id_count() != 1, RID(),
						"Acceleration structure supplied (binding: " + itos(uniform.binding) + ") must provide one ID (" + itos(uniform.get_id_count()) + " provided).");

				RID accel_id = uniform.get_id(0);
				AccelerationStructure *accel = acceleration_structure_owner.get_or_null(accel_id);
				ERR_FAIL_NULL_V_MSG(accel, RID(), "Acceleration Structure supplied (binding: " + itos(uniform.binding) + ") is invalid.");

				if (accel->draw_tracker != nullptr) {
					draw_trackers.push_back(accel->draw_tracker);
					// Acceleration structure is never going to be writable from raytracing shaders
					draw_trackers_usage.push_back(RDG::RESOURCE_USAGE_ACCELERATION_STRUCTURE_READ);
				}

				driver_uniform.ids.push_back(accel->driver_id);
				acceleration_structures.push_back(accel_id);
			} break;
			default: {
			}
		}

		while (draw_trackers_binding.size() < uint32_t(draw_trackers.size())) {
			draw_trackers_binding.push_back(uniform.binding);
		}
	}

	RDD::UniformSetID driver_uniform_set = driver->uniform_set_create(driver_uniforms, shader->driver_id, p_shader_set, p_linear_pool ? frame : -1);
	ERR_FAIL_COND_V(!driver_uniform_set, RID());

	UniformSet uniform_set;
	uniform_set.driver_id = driver_uniform_set;
	uniform_set.format = shader->set_formats[p_shader_set];
	uniform_set.attachable_textures = attachable_textures;
	uniform_set.draw_trackers = draw_trackers;
	uniform_set.draw_trackers_usage = draw_trackers_usage;
	uniform_set.draw_trackers_binding = draw_trackers_binding;
	uniform_set.untracked_usage = untracked_usage;
	uniform_set.shared_textures_to_update = shared_textures_to_update;
	uniform_set.pending_clear_textures = pending_clear_textures;
	uniform_set.acceleration_structures = acceleration_structures;
	uniform_set.shader_set = p_shader_set;
	uniform_set.shader_id = p_shader;
	uniform_set.is_linear_pool = p_linear_pool;

	// Store the original uniforms so the set can be re-created if a texture is replaced.
	uniform_set.bound_uniforms.resize(uniform_count);
	for (uint32_t i = 0; i < uniform_count; i++) {
		uniform_set.bound_uniforms[i] = uniforms[i];
	}

	RID id = uniform_set_owner.make_rid(uniform_set);
#ifdef DEV_ENABLED
	set_resource_name(id, "RID:" + itos(id.get_id()));
#endif
	// Add dependencies.
	_add_dependency(id, p_shader);
	for (uint32_t i = 0; i < uniform_count; i++) {
		const Uniform &uniform = uniforms[i];
		int id_count = uniform.get_id_count();
		for (int j = 0; j < id_count; j++) {
			_add_dependency(id, uniform.get_id(j));
		}
	}

	return id;
}

bool RenderingDevice::uniform_set_is_valid(RID p_uniform_set) {
	_THREAD_SAFE_METHOD_

	return uniform_set_owner.owns(p_uniform_set);
}

void RenderingDevice::uniform_set_set_invalidation_callback(RID p_uniform_set, InvalidationCallback p_callback, void *p_userdata) {
	_THREAD_SAFE_METHOD_

	UniformSet *us = uniform_set_owner.get_or_null(p_uniform_set);
	ERR_FAIL_NULL(us);
	us->invalidated_callback = p_callback;
	us->invalidated_callback_userdata = p_userdata;
}

bool RenderingDevice::uniform_sets_have_linear_pools() const {
	return driver->uniform_sets_have_linear_pools();
}

/*******************/
/**** PIPELINES ****/
/*******************/

RenderingDevice::BigPipelineLock::BigPipelineLock(RenderingDevice *p_device, const Shader *p_shader) {
	if (!p_device->big_pipelines_one_at_a_time || p_shader->largest_stage_size < BIG_SHADER_STAGE_SIZE) {
		return;
	}
	mutex = &p_device->big_pipeline_mutex;
	mutex->lock();
	print_verbose(vformat("Pipeline of a big shader, one at a time: %s, %d KB.", p_shader->name, p_shader->largest_stage_size / 1024));
}

RenderingDevice::BigPipelineLock::~BigPipelineLock() {
	if (mutex) {
		mutex->unlock();
	}
}

RID RenderingDevice::render_pipeline_create(RID p_shader, FramebufferFormatID p_framebuffer_format, VertexFormatID p_vertex_format, RenderPrimitive p_render_primitive, const PipelineRasterizationState &p_rasterization_state, const PipelineMultisampleState &p_multisample_state, const PipelineDepthStencilState &p_depth_stencil_state, const PipelineColorBlendState &p_blend_state, BitField<PipelineDynamicStateFlags> p_dynamic_state_flags, uint32_t p_for_render_pass, const Vector<PipelineSpecializationConstant> &p_specialization_constants) {
	// Needs a shader.
	Shader *shader = shader_owner.get_or_null(p_shader);
	ERR_FAIL_NULL_V(shader, RID());
	ERR_FAIL_COND_V_MSG(shader->pipeline_type != PIPELINE_TYPE_RASTERIZATION, RID(),
			"Only render shaders can be used in render pipelines");

	// Validate pre-raster shader. One of stages must be vertex shader or mesh shader.
	const bool mesh_shading = shader->stage_bits.has_flag(RDD::PIPELINE_STAGE_MESH_SHADER_BIT);
	ERR_FAIL_COND_V_MSG(!shader->stage_bits.has_flag(RDD::PIPELINE_STAGE_VERTEX_SHADER_BIT) && !mesh_shading, RID(), "Pre-raster shader (vertex or mesh shader) is not provided for pipeline creation.");
	ERR_FAIL_COND_V_MSG(mesh_shading && !driver->get_mesh_shader_capabilities().supported, RID(), "Mesh shaders are not supported by this device.");
	// A mesh shader makes its own vertices: no vertex input.
	ERR_FAIL_COND_V_MSG(mesh_shading && p_vertex_format != INVALID_ID, RID(), "A mesh shading pipeline takes no vertex format.");

	FramebufferFormat fb_format;
	{
		_THREAD_SAFE_METHOD_

		if (p_framebuffer_format == INVALID_ID) {
			// If nothing provided, use an empty one (no attachments).
			p_framebuffer_format = framebuffer_format_create(Vector<AttachmentFormat>());
		}
		ERR_FAIL_COND_V(!framebuffer_formats.has(p_framebuffer_format), RID());
		fb_format = framebuffer_formats[p_framebuffer_format];
	}

	// Validate shader vs. framebuffer.
	{
		ERR_FAIL_COND_V_MSG(p_for_render_pass >= uint32_t(fb_format.E->key().passes.size()), RID(), "Render pass requested for pipeline creation (" + itos(p_for_render_pass) + ") is out of bounds");
		const FramebufferPass &pass = fb_format.E->key().passes[p_for_render_pass];
		uint32_t output_mask = 0;
		for (int i = 0; i < pass.color_attachments.size(); i++) {
			if (pass.color_attachments[i] != ATTACHMENT_UNUSED) {
				output_mask |= 1 << i;
			}
		}
		// A shader may leave some of the pass's colour attachments unwritten (an alpha pass that keeps the motion vector
		// target for the few surfaces that write it, while the rest draw with shaders that have no such output): the
		// pipeline then masks those attachments' writes (below), as WebGPU allows and Dawn implements ("Set writemask to
		// 0 when no fs output matches color state"), since Vulkan leaves an unwritten output's value undefined. Writing a
		// location the pass has no attachment for stays an error.
		ERR_FAIL_COND_V_MSG((shader->fragment_output_mask & ~output_mask) != 0, RID(),
				"Mismatch fragment shader output mask (" + itos(shader->fragment_output_mask) + ") and framebuffer color output mask (" + itos(output_mask) + ") when binding both in render pipeline: the shader writes attachments the pass does not have.");
	}

	RDD::VertexFormatID driver_vertex_format;
	if (p_vertex_format != INVALID_ID) {
		// Uses vertices, else it does not.
		const VertexDescriptionCache *vd;
		{
			_THREAD_SAFE_METHOD_
			vd = vertex_formats.getptr(p_vertex_format);
		}
		ERR_FAIL_NULL_V(vd, RID());

		driver_vertex_format = vd->driver_id;

		// Validate with inputs.
		for (uint32_t i = 0; i < 64; i++) {
			if (!(shader->vertex_input_mask & ((uint64_t)1) << i)) {
				continue;
			}
			bool found = false;
			for (int j = 0; j < vd->vertex_formats.size(); j++) {
				if (vd->vertex_formats[j].location == i) {
					found = true;
					break;
				}
			}

			ERR_FAIL_COND_V_MSG(!found, RID(),
					"Shader vertex input location (" + itos(i) + ") not provided in vertex input description for pipeline creation.");
		}

	} else {
		ERR_FAIL_COND_V_MSG(shader->vertex_input_mask != 0, RID(),
				"Shader contains vertex inputs, but no vertex input description was provided for pipeline creation.");
	}

	ERR_FAIL_INDEX_V(p_render_primitive, RENDER_PRIMITIVE_MAX, RID());

	ERR_FAIL_INDEX_V(p_rasterization_state.cull_mode, 3, RID());

	if (p_multisample_state.sample_mask.size()) {
		// Use sample mask.
		ERR_FAIL_COND_V((int)TEXTURE_SAMPLES_COUNT[p_multisample_state.sample_count] != p_multisample_state.sample_mask.size(), RID());
	}

	ERR_FAIL_INDEX_V(p_depth_stencil_state.depth_compare_operator, COMPARE_OP_MAX, RID());

	ERR_FAIL_INDEX_V(p_depth_stencil_state.front_op.fail, STENCIL_OP_MAX, RID());
	ERR_FAIL_INDEX_V(p_depth_stencil_state.front_op.pass, STENCIL_OP_MAX, RID());
	ERR_FAIL_INDEX_V(p_depth_stencil_state.front_op.depth_fail, STENCIL_OP_MAX, RID());
	ERR_FAIL_INDEX_V(p_depth_stencil_state.front_op.compare, COMPARE_OP_MAX, RID());

	ERR_FAIL_INDEX_V(p_depth_stencil_state.back_op.fail, STENCIL_OP_MAX, RID());
	ERR_FAIL_INDEX_V(p_depth_stencil_state.back_op.pass, STENCIL_OP_MAX, RID());
	ERR_FAIL_INDEX_V(p_depth_stencil_state.back_op.depth_fail, STENCIL_OP_MAX, RID());
	ERR_FAIL_INDEX_V(p_depth_stencil_state.back_op.compare, COMPARE_OP_MAX, RID());

	ERR_FAIL_INDEX_V(p_blend_state.logic_op, LOGIC_OP_MAX, RID());

	const FramebufferPass &pass = fb_format.E->key().passes[p_for_render_pass];
	ERR_FAIL_COND_V(p_blend_state.attachments.size() < pass.color_attachments.size(), RID());
	for (int i = 0; i < pass.color_attachments.size(); i++) {
		if (pass.color_attachments[i] != ATTACHMENT_UNUSED) {
			ERR_FAIL_INDEX_V(p_blend_state.attachments[i].src_color_blend_factor, BLEND_FACTOR_MAX, RID());
			ERR_FAIL_INDEX_V(p_blend_state.attachments[i].dst_color_blend_factor, BLEND_FACTOR_MAX, RID());
			ERR_FAIL_INDEX_V(p_blend_state.attachments[i].color_blend_op, BLEND_OP_MAX, RID());

			ERR_FAIL_INDEX_V(p_blend_state.attachments[i].src_alpha_blend_factor, BLEND_FACTOR_MAX, RID());
			ERR_FAIL_INDEX_V(p_blend_state.attachments[i].dst_alpha_blend_factor, BLEND_FACTOR_MAX, RID());
			ERR_FAIL_INDEX_V(p_blend_state.attachments[i].alpha_blend_op, BLEND_OP_MAX, RID());
		}
	}

	for (int i = 0; i < shader->specialization_constants.size(); i++) {
		const ShaderSpecializationConstant &sc = shader->specialization_constants[i];
		for (int j = 0; j < p_specialization_constants.size(); j++) {
			const PipelineSpecializationConstant &psc = p_specialization_constants[j];
			if (psc.constant_id == sc.constant_id) {
				ERR_FAIL_COND_V_MSG(psc.type != sc.type, RID(), "Specialization constant provided for id (" + itos(sc.constant_id) + ") is of the wrong type.");
				break;
			}
		}
	}

	// Attachments the fragment shader does not write keep what they hold (see the output mask check above).
	const PipelineColorBlendState *blend_state = &p_blend_state;
	PipelineColorBlendState masked_blend_state;
	for (int i = 0; i < pass.color_attachments.size(); i++) {
		if (pass.color_attachments[i] == ATTACHMENT_UNUSED || (shader->fragment_output_mask & (1u << i))) {
			continue;
		}
		if (blend_state == &p_blend_state) {
			masked_blend_state = p_blend_state;
			blend_state = &masked_blend_state;
		}
		PipelineColorBlendState::Attachment &attachment = masked_blend_state.attachments.write[i];
		attachment.enable_blend = false;
		attachment.write_r = false;
		attachment.write_g = false;
		attachment.write_b = false;
		attachment.write_a = false;
	}

	RenderPipeline pipeline;
	BigPipelineLock big_pipeline_lock(this, shader);
	if (_cpu_device_serializes_pipelines()) {
		cpu_device_pipeline_compile_lock.read_lock();
	}
	pipeline.driver_id = driver->render_pipeline_create(
			shader->driver_id,
			driver_vertex_format,
			p_render_primitive,
			p_rasterization_state,
			p_multisample_state,
			p_depth_stencil_state,
			*blend_state,
			pass.color_attachments,
			p_dynamic_state_flags,
			fb_format.render_pass,
			p_for_render_pass,
			p_specialization_constants);
	if (_cpu_device_serializes_pipelines()) {
		cpu_device_pipeline_compile_lock.read_unlock();
		_cpu_device_trim_heap();
	}

	// Don't print error when it's expected.
	if (unlikely(!pipeline.driver_id && driver->get_driver_workarounds().dont_print_on_render_pipeline_creation_failure)) {
		return RID();
	}

	ERR_FAIL_COND_V(!pipeline.driver_id, RID());

	if (pipeline_cache_enabled) {
		update_pipeline_cache();
	}

	pipeline.shader = p_shader;
	pipeline.shader_driver_id = shader->driver_id;
	pipeline.shader_layout_hash = shader->layout_hash;
	pipeline.set_formats = shader->set_formats;
	pipeline.pre_raster_bindings = shader->pre_raster_bindings;
	pipeline.push_constant_size = shader->push_constant_size;
	pipeline.stage_bits = shader->stage_bits;

#ifdef DEBUG_ENABLED
	pipeline.validation.dynamic_state = p_dynamic_state_flags;
	pipeline.validation.framebuffer_format = p_framebuffer_format;
	pipeline.validation.render_pass = p_for_render_pass;
	pipeline.validation.vertex_format = p_vertex_format;
	pipeline.validation.uses_restart_indices = p_render_primitive == RENDER_PRIMITIVE_TRIANGLE_STRIPS_WITH_RESTART_INDEX;

	static const uint32_t primitive_divisor[RENDER_PRIMITIVE_MAX] = {
		1, 2, 1, 1, 1, 3, 1, 1, 1, 1, 1
	};
	pipeline.validation.primitive_divisor = primitive_divisor[p_render_primitive];
	static const uint32_t primitive_minimum[RENDER_PRIMITIVE_MAX] = {
		1,
		2,
		2,
		2,
		2,
		3,
		3,
		3,
		3,
		3,
		1,
	};
	pipeline.validation.primitive_minimum = primitive_minimum[p_render_primitive];
#endif

	// Create ID to associate with this pipeline.
	RID id = render_pipeline_owner.make_rid(pipeline);
	{
		_THREAD_SAFE_METHOD_

#ifdef DEV_ENABLED
		set_resource_name(id, "RID:" + itos(id.get_id()));
#endif
		// Now add all the dependencies.
		_add_dependency(id, p_shader);
	}

	return id;
}

bool RenderingDevice::render_pipeline_is_valid(RID p_pipeline) {
	_THREAD_SAFE_METHOD_

	return render_pipeline_owner.owns(p_pipeline);
}

RID RenderingDevice::compute_pipeline_create(RID p_shader, const Vector<PipelineSpecializationConstant> &p_specialization_constants) {
	Shader *shader;

	{
		_THREAD_SAFE_METHOD_

		// Needs a shader.
		shader = shader_owner.get_or_null(p_shader);
		ERR_FAIL_NULL_V(shader, RID());

		ERR_FAIL_COND_V_MSG(shader->pipeline_type != PIPELINE_TYPE_COMPUTE, RID(),
				"Non-compute shaders can't be used in compute pipelines");
	}

	for (int i = 0; i < shader->specialization_constants.size(); i++) {
		const ShaderSpecializationConstant &sc = shader->specialization_constants[i];
		for (int j = 0; j < p_specialization_constants.size(); j++) {
			const PipelineSpecializationConstant &psc = p_specialization_constants[j];
			if (psc.constant_id == sc.constant_id) {
				ERR_FAIL_COND_V_MSG(psc.type != sc.type, RID(), "Specialization constant provided for id (" + itos(sc.constant_id) + ") is of the wrong type.");
				break;
			}
		}
	}

	ComputePipeline pipeline;
	BigPipelineLock big_pipeline_lock(this, shader);
	if (_cpu_device_serializes_pipelines()) {
		cpu_device_pipeline_compile_lock.read_lock();
	}
	pipeline.driver_id = driver->compute_pipeline_create(shader->driver_id, p_specialization_constants);
	if (_cpu_device_serializes_pipelines()) {
		cpu_device_pipeline_compile_lock.read_unlock();
		_cpu_device_trim_heap();
	}
	ERR_FAIL_COND_V_MSG(!pipeline.driver_id, RID(), vformat("The compute pipeline of shader \"%s\" was not created.", shader->name));
	if (Engine::get_singleton()->is_gpu_markers_enabled()) {
		// Named after its shader, so a device loss names the compute work it stopped in (the breadcrumbs).
		driver->set_object_name(RDD::OBJECT_TYPE_PIPELINE, pipeline.driver_id, shader->name);
	}

	if (pipeline_cache_enabled) {
		update_pipeline_cache();
	}

	pipeline.shader = p_shader;
	pipeline.shader_driver_id = shader->driver_id;
	pipeline.shader_layout_hash = shader->layout_hash;
	pipeline.set_formats = shader->set_formats;
	pipeline.push_constant_size = shader->push_constant_size;
	pipeline.local_group_size[0] = shader->compute_local_size[0];
	pipeline.local_group_size[1] = shader->compute_local_size[1];
	pipeline.local_group_size[2] = shader->compute_local_size[2];

	// Create ID to associate with this pipeline.
	RID id = compute_pipeline_owner.make_rid(pipeline);
	{
		_THREAD_SAFE_METHOD_

#ifdef DEV_ENABLED
		set_resource_name(id, "RID:" + itos(id.get_id()));
#endif
		// Now add all the dependencies.
		_add_dependency(id, p_shader);
	}

	return id;
}

bool RenderingDevice::compute_pipeline_is_valid(RID p_pipeline) {
	_THREAD_SAFE_METHOD_

	return compute_pipeline_owner.owns(p_pipeline);
}

Error RenderingDevice::_raytracing_pipeline_create_sbt_buffer(RDD::RaytracingPipelineID p_raytracing_pipeline, uint32_t p_raygen_shader_count, uint32_t p_miss_shader_count, Buffer &r_sbt_buffer) {
	// Ray generation and miss shader group handles are placed next to each other in the same buffer.

	uint32_t shader_group_handle_size = driver->api_trait_get(RDD::API_TRAIT_SHADER_GROUP_HANDLE_SIZE);
	uint32_t shader_group_handle_alignment = driver->api_trait_get(RDD::API_TRAIT_SHADER_GROUP_HANDLE_ALIGNMENT);
	uint32_t shader_group_base_alignment = driver->api_trait_get(RDD::API_TRAIT_SHADER_GROUP_BASE_ALIGNMENT);

	uint32_t shader_group_stride = STEPIFY(shader_group_handle_size, shader_group_handle_alignment);
	uint32_t raygen_shader_group_stride = STEPIFY(shader_group_stride, shader_group_base_alignment);

	// Make sure to reserve a full base-aligned slot for every raygen shader.
	uint32_t raygen_sbt_size = p_raygen_shader_count * raygen_shader_group_stride;
	uint32_t miss_sbt_offset = STEPIFY(raygen_sbt_size, shader_group_base_alignment);
	// Reserve handle-aligned slots for miss shaders.
	uint32_t miss_sbt_size = p_miss_shader_count * shader_group_stride;

	r_sbt_buffer.size = miss_sbt_offset + miss_sbt_size;
	r_sbt_buffer.driver_id = driver->buffer_create(r_sbt_buffer.size, RDD::BUFFER_USAGE_TRANSFER_TO_BIT | RDD::BUFFER_USAGE_SHADER_BINDING_TABLE_BIT | RDD::BUFFER_USAGE_DEVICE_ADDRESS_BIT, RDD::MEMORY_ALLOCATION_TYPE_GPU, frames_drawn);
	ERR_FAIL_COND_V(!r_sbt_buffer.driver_id, ERR_CANT_CREATE);

	thread_local LocalVector<uint8_t> sbt_data;
	sbt_data.resize(r_sbt_buffer.size);

	thread_local LocalVector<uint32_t> raygen_shader_group_indices;
	raygen_shader_group_indices.resize(p_raygen_shader_count);
	for (uint32_t i = 0; i < p_raygen_shader_count; i++) {
		raygen_shader_group_indices[i] = i;
	}
	bool success = driver->raytracing_pipeline_get_shader_group_handles(p_raytracing_pipeline, 0, VectorView<uint32_t>(raygen_shader_group_indices), sbt_data.ptr(), raygen_shader_group_stride);
	if (unlikely(!success)) {
		driver->buffer_free(r_sbt_buffer.driver_id);
		ERR_FAIL_V(ERR_CANT_CREATE);
	}

	thread_local LocalVector<uint32_t> miss_shader_group_indices;
	miss_shader_group_indices.resize(p_miss_shader_count);
	for (uint32_t i = 0; i < p_miss_shader_count; i++) {
		miss_shader_group_indices[i] = i;
	}
	success = driver->raytracing_pipeline_get_shader_group_handles(p_raytracing_pipeline, p_raygen_shader_count, VectorView<uint32_t>(miss_shader_group_indices), sbt_data.ptr() + miss_sbt_offset, shader_group_stride);
	if (unlikely(!success)) {
		driver->buffer_free(r_sbt_buffer.driver_id);
		ERR_FAIL_V(ERR_CANT_CREATE);
	}

	Error err = _buffer_initialize(&r_sbt_buffer, sbt_data);
	if (unlikely(err != OK)) {
		driver->buffer_free(r_sbt_buffer.driver_id);
		ERR_FAIL_V(err);
	}

	buffer_memory.add(r_sbt_buffer.size);

	return OK;
}

RID RenderingDevice::raytracing_pipeline_create(Span<PipelineShader> p_raygen_shaders, Span<PipelineShader> p_miss_shaders, Span<HitGroup> p_hit_groups, uint32_t p_max_trace_recursion_depth) {
	ERR_FAIL_COND_V_MSG(!has_feature(SUPPORTS_RAYTRACING_PIPELINE) && !has_feature(SUPPORTS_RAY_QUERY), RID(), "The current rendering device has neither raytracing pipeline nor ray query support.");

	struct PipelineShaderKey : PipelineShader {
		ShaderStage shader_stage = {};

		uint32_t hash() const {
			uint32_t h = hash_murmur3_one_64(shader.get_id());
			h = hash_murmur3_one_32(shader_stage, h);

			for (uint32_t i = 0; i < specialization_constants.size(); i++) {
				const PipelineSpecializationConstant &specialization_constant = specialization_constants[i];
				h = hash_murmur3_one_32(specialization_constant.type, h);
				h = hash_murmur3_one_32(specialization_constant.constant_id, h);
				h = hash_murmur3_one_32(specialization_constant.int_value, h);
			}

			return hash_fmix32(h);
		}

		bool operator==(const PipelineShaderKey &p_rhs) const {
			if (shader != p_rhs.shader) {
				return false;
			}
			if (shader_stage != p_rhs.shader_stage) {
				return false;
			}
			if (specialization_constants != p_rhs.specialization_constants) {
				return false;
			}
			return true;
		}
	};

	thread_local LocalVector<RDD::PipelineShader> shaders;
	thread_local AHashMap<PipelineShaderKey, uint32_t> shader_indices;
	thread_local LocalVector<uint32_t> raygen_and_miss_shader_indices;
	thread_local LocalVector<RDD::HitGroup> hit_groups;
	// Callables, each shader once, and per hit group the index of its own in that list (UINT32_MAX: none).
	thread_local LocalVector<uint32_t> callable_shader_indices;
	thread_local LocalVector<uint32_t> hit_group_callables;
	shaders.clear();
	shader_indices.clear();
	raygen_and_miss_shader_indices.clear();
	hit_groups.clear();
	callable_shader_indices.clear();
	hit_group_callables.clear();

	RID layout_defining_shader_rid;
	RDD::ShaderID layout_defining_shader_driver_id;
	uint32_t layout_defining_shader_layout_hash = 0;
	Vector<uint32_t> layout_defining_shader_set_formats;
	uint32_t layout_defining_shader_push_constant_size = 0;

	// ===== Region 1: locked shader bookkeeping =====
	{
		_THREAD_SAFE_METHOD_

		Shader *layout_defining_shader = nullptr;

		auto _get_shader_index = [&](const PipelineShader &p_shader, ShaderStage p_shader_stage) -> uint32_t {
			PipelineShaderKey shader_key;
			shader_key.shader = p_shader.shader;
			shader_key.specialization_constants = p_shader.specialization_constants;
			shader_key.shader_stage = p_shader_stage;

			uint32_t &index = shader_indices[shader_key];
			if (!index) {
				Shader *shader = shader_owner.get_or_null(p_shader.shader);
				ERR_FAIL_NULL_V(shader, UINT32_MAX);
				ERR_FAIL_COND_V_MSG(shader->pipeline_type != PIPELINE_TYPE_RAYTRACING, UINT32_MAX, "Only raytracing shaders can be used in raytracing pipelines.");
				ERR_FAIL_COND_V_MSG(!(shader->stages_bits & (1 << p_shader_stage)), UINT32_MAX, "Shader does not contain the required stage.");

				for (int i = 0; i < shader->specialization_constants.size(); i++) {
					const ShaderSpecializationConstant &sc = shader->specialization_constants[i];
					for (int j = 0; j < p_shader.specialization_constants.size(); j++) {
						const PipelineSpecializationConstant &psc = p_shader.specialization_constants[j];
						if (psc.constant_id == sc.constant_id) {
							ERR_FAIL_COND_V_MSG(psc.type != sc.type, UINT32_MAX, "Specialization constant provided for id (" + itos(sc.constant_id) + ") is of the wrong type.");
							break;
						}
					}
				}

				if (layout_defining_shader) {
					bool compatible_layout = true;

					for (uint32_t i = 0; i < MIN(layout_defining_shader->set_formats.size(), shader->set_formats.size()); i++) {
						if (layout_defining_shader->set_formats[i] != shader->set_formats[i]) {
							compatible_layout = false;
							break;
						}
					}

					if (layout_defining_shader->push_constant_size != shader->push_constant_size || layout_defining_shader->push_constant_stages != shader->push_constant_stages) {
						compatible_layout = false;
					}

					ERR_FAIL_COND_V_MSG(!compatible_layout, UINT32_MAX, "All shaders must have compatible layouts.");
				}

				if (!layout_defining_shader || layout_defining_shader->set_formats.size() < shader->set_formats.size()) {
					layout_defining_shader_rid = p_shader.shader;
					layout_defining_shader = shader;
				}

				index = shaders.size() + 1;

				RDD::PipelineShader rdd_shader;
				rdd_shader.shader = shader->driver_id;
				rdd_shader.shader_stage = p_shader_stage;
				rdd_shader.specialization_constants = p_shader.specialization_constants;
				shaders.push_back(rdd_shader);
			}

			return index - 1;
		};

		for (uint32_t i = 0; i < p_raygen_shaders.size(); i++) {
			uint32_t raygen_shader_index = _get_shader_index(p_raygen_shaders[i], SHADER_STAGE_RAYGEN);
			ERR_FAIL_COND_V(raygen_shader_index == UINT32_MAX, RID());
			raygen_and_miss_shader_indices.push_back(raygen_shader_index);
		}

		for (uint32_t i = 0; i < p_miss_shaders.size(); i++) {
			uint32_t miss_shader_index = _get_shader_index(p_miss_shaders[i], SHADER_STAGE_MISS);
			ERR_FAIL_COND_V(miss_shader_index == UINT32_MAX, RID());
			raygen_and_miss_shader_indices.push_back(miss_shader_index);
		}

		for (uint32_t i = 0; i < p_hit_groups.size(); i++) {
			const HitGroup &hit_group = p_hit_groups[i];

			RDD::HitGroup rdd_hit_group;

			if (hit_group.closest_hit_shader.is_valid()) {
				rdd_hit_group.closest_hit_shader_index = _get_shader_index(hit_group.closest_hit_shader, SHADER_STAGE_CLOSEST_HIT);
				ERR_FAIL_COND_V(rdd_hit_group.closest_hit_shader_index == UINT32_MAX, RID());
			}

			if (hit_group.any_hit_shader.is_valid()) {
				rdd_hit_group.any_hit_shader_index = _get_shader_index(hit_group.any_hit_shader, SHADER_STAGE_ANY_HIT);
				ERR_FAIL_COND_V(rdd_hit_group.any_hit_shader_index == UINT32_MAX, RID());
			}

			if (hit_group.intersection_shader.is_valid()) {
				rdd_hit_group.intersection_shader_index = _get_shader_index(hit_group.intersection_shader, SHADER_STAGE_INTERSECTION);
				ERR_FAIL_COND_V(rdd_hit_group.intersection_shader_index == UINT32_MAX, RID());
			}

			uint32_t callable = UINT32_MAX;
			if (hit_group.callable_shader.is_valid()) {
				const uint32_t shader_index = _get_shader_index(hit_group.callable_shader, SHADER_STAGE_CALLABLE);
				ERR_FAIL_COND_V(shader_index == UINT32_MAX, RID());
				for (uint32_t j = 0; j < callable_shader_indices.size(); j++) {
					if (callable_shader_indices[j] == shader_index) {
						callable = j;
						break;
					}
				}
				if (callable == UINT32_MAX) {
					callable = callable_shader_indices.size();
					callable_shader_indices.push_back(shader_index);
				}
			}
			hit_group_callables.push_back(callable);

			hit_groups.push_back(rdd_hit_group);
		}

		ERR_FAIL_NULL_V(layout_defining_shader, RID());

		// Snapshot the layout-defining shader's relevant fields under the lock so
		// we don't need the Shader* (which lives in shader_owner) during the
		// unlocked driver call.
		layout_defining_shader_driver_id = layout_defining_shader->driver_id;
		layout_defining_shader_layout_hash = layout_defining_shader->layout_hash;
		layout_defining_shader_set_formats = layout_defining_shader->set_formats;
		layout_defining_shader_push_constant_size = layout_defining_shader->push_constant_size;
	}

	// ===== Region 2: unlocked driver raytracing_pipeline_create =====
	RaytracingPipeline pipeline;
	if (_cpu_device_serializes_pipelines()) {
		cpu_device_pipeline_compile_lock.write_lock();
	}
	pipeline.driver_id = driver->raytracing_pipeline_create(
			shaders,
			VectorView(raygen_and_miss_shader_indices.ptr(), p_raygen_shaders.size()),
			VectorView(raygen_and_miss_shader_indices.ptr() + p_raygen_shaders.size(), p_miss_shaders.size()),
			hit_groups,
			callable_shader_indices,
			p_max_trace_recursion_depth,
			layout_defining_shader_driver_id);
	if (_cpu_device_serializes_pipelines()) {
		cpu_device_pipeline_compile_lock.write_unlock();
	}

	ERR_FAIL_COND_V(!pipeline.driver_id, RID());
	if (Engine::get_singleton()->is_gpu_markers_enabled()) {
		driver->set_object_name(RDD::OBJECT_TYPE_RAYTRACING_PIPELINE, pipeline.driver_id, "Ray tracing pipeline");
	}

	pipeline.layout_defining_shader = layout_defining_shader_rid;
	pipeline.layout_defining_shader_driver_id = layout_defining_shader_driver_id;
	pipeline.layout_defining_shader_layout_hash = layout_defining_shader_layout_hash;
	pipeline.set_formats = layout_defining_shader_set_formats;
	pipeline.push_constant_size = layout_defining_shader_push_constant_size;

	Error err = _raytracing_pipeline_create_sbt_buffer(pipeline.driver_id, p_raygen_shaders.size(), p_miss_shaders.size(), pipeline.sbt_buffer);
	if (unlikely(err != OK)) {
		driver->raytracing_pipeline_free(pipeline.driver_id);
		ERR_FAIL_V(RID());
	}

	pipeline.raygen_shader_count = p_raygen_shaders.size();
	pipeline.miss_shader_count = p_miss_shaders.size();
	pipeline.hit_group_count = p_hit_groups.size();
	if (!callable_shader_indices.is_empty()) {
		// Callable groups follow the raygen, miss and hit groups (RenderingDeviceDriver::raytracing_pipeline_create()).
		const uint32_t first_callable_group = pipeline.raygen_shader_count + pipeline.miss_shader_count + pipeline.hit_group_count;
		pipeline.hit_group_callable_groups.resize(hit_group_callables.size());
		for (uint32_t i = 0; i < hit_group_callables.size(); i++) {
			pipeline.hit_group_callable_groups.write[i] = hit_group_callables[i] == UINT32_MAX ? UINT32_MAX : first_callable_group + hit_group_callables[i];
		}
	}

	// ===== Region 3: locked RID registration =====
	RID id;
	{
		_THREAD_SAFE_METHOD_

		if (pipeline_cache_enabled) {
			update_pipeline_cache();
		}

		id = raytracing_pipeline_owner.make_rid(pipeline);
#ifdef DEV_ENABLED
		set_resource_name(id, "RID:" + itos(id.get_id()));
#endif

		for (uint32_t i = 0; i < p_raygen_shaders.size(); i++) {
			_add_dependency(id, p_raygen_shaders[i].shader);
		}
		for (uint32_t i = 0; i < p_miss_shaders.size(); i++) {
			_add_dependency(id, p_miss_shaders[i].shader);
		}
		for (uint32_t i = 0; i < p_hit_groups.size(); i++) {
			const HitGroup &hit_group = p_hit_groups[i];

			if (hit_group.closest_hit_shader.is_valid()) {
				_add_dependency(id, hit_group.closest_hit_shader.shader);
			}

			if (hit_group.any_hit_shader.is_valid()) {
				_add_dependency(id, hit_group.any_hit_shader.shader);
			}

			if (hit_group.intersection_shader.is_valid()) {
				_add_dependency(id, hit_group.intersection_shader.shader);
			}

			if (hit_group.callable_shader.is_valid()) {
				_add_dependency(id, hit_group.callable_shader.shader);
			}
		}
	}

	return id;
}

bool RenderingDevice::raytracing_pipeline_is_valid(RID p_pipeline) {
	return raytracing_pipeline_owner.owns(p_pipeline);
}

/****************/
/**** SCREEN ****/
/****************/

uint32_t RenderingDevice::_get_swap_chain_desired_count() const {
	return MAX(2U, uint32_t(GLOBAL_GET_CACHED(uint32_t, "rendering/rendering_device/vsync/swapchain_image_count")));
}

Error RenderingDevice::screen_create(DisplayServerEnums::WindowID p_screen) {
	_THREAD_SAFE_METHOD_

	RenderingContextDriver::SurfaceID surface = context->surface_get_from_window(p_screen);
	ERR_FAIL_COND_V_MSG(surface == 0, ERR_CANT_CREATE, "A surface was not created for the screen.");

	HashMap<DisplayServerEnums::WindowID, RDD::SwapChainID>::ConstIterator it = screen_swap_chains.find(p_screen);
	ERR_FAIL_COND_V_MSG(it != screen_swap_chains.end(), ERR_CANT_CREATE, "A swap chain was already created for the screen.");

	RDD::SwapChainID swap_chain = driver->swap_chain_create(surface);
	ERR_FAIL_COND_V_MSG(swap_chain.id == 0, ERR_CANT_CREATE, "Unable to create swap chain.");

	screen_swap_chains[p_screen] = swap_chain;

	return OK;
}

Error RenderingDevice::screen_prepare_for_drawing(DisplayServerEnums::WindowID p_screen) {
	_THREAD_SAFE_METHOD_

	// After submitting work, acquire the swapchain image(s).
	HashMap<DisplayServerEnums::WindowID, RDD::SwapChainID>::ConstIterator it = screen_swap_chains.find(p_screen);
	ERR_FAIL_COND_V_MSG(it == screen_swap_chains.end(), ERR_CANT_CREATE, "A swap chain was not created for the screen.");

	// Erase the framebuffer corresponding to this screen from the map in case any of the operations fail.
	screen_framebuffers.erase(p_screen);

	// If this frame has already queued this swap chain for presentation, we present it and remove it from the pending list.
	uint32_t to_present_index = 0;
	while (to_present_index < frames[frame].swap_chains_to_present.size()) {
		if (frames[frame].swap_chains_to_present[to_present_index] == it->value) {
			driver->command_queue_execute_and_present(present_queue, {}, {}, {}, {}, it->value);
			frames[frame].swap_chains_to_present.remove_at(to_present_index);
		} else {
			to_present_index++;
		}
	}

	bool resize_required = false;
	RDD::FramebufferID framebuffer = driver->swap_chain_acquire_framebuffer(main_queue, it->value, resize_required);
	if (resize_required) {
		// Flush everything so nothing can be using the swap chain before resizing it.
		_flush_and_stall_for_all_frames();

		Error err = driver->swap_chain_resize(main_queue, it->value, _get_swap_chain_desired_count());
		if (err != OK) {
			// Resize is allowed to fail silently because the window can be minimized.
			return err;
		}

		framebuffer = driver->swap_chain_acquire_framebuffer(main_queue, it->value, resize_required);
	}

	if (framebuffer.id == 0) {
		// Some drivers like NVIDIA are fast enough to invalidate the swap chain between resizing and acquisition (GH-94104).
		// This typically occurs during continuous window resizing operations, especially if done quickly.
		// Allow this to fail silently since it has no visual consequences.
		return ERR_CANT_CREATE;
	}

	// Store the framebuffer that will be used next to draw to this screen.
	screen_framebuffers[p_screen] = framebuffer;
	frames[frame].swap_chains_to_present.push_back(it->value);

	return OK;
}

int RenderingDevice::screen_get_width(DisplayServerEnums::WindowID p_screen) const {
	_THREAD_SAFE_METHOD_

	RenderingContextDriver::SurfaceID surface = context->surface_get_from_window(p_screen);
	ERR_FAIL_COND_V_MSG(surface == 0, 0, "A surface was not created for the screen.");
	return context->surface_get_width(surface);
}

int RenderingDevice::screen_get_height(DisplayServerEnums::WindowID p_screen) const {
	_THREAD_SAFE_METHOD_

	RenderingContextDriver::SurfaceID surface = context->surface_get_from_window(p_screen);
	ERR_FAIL_COND_V_MSG(surface == 0, 0, "A surface was not created for the screen.");
	return context->surface_get_height(surface);
}

int RenderingDevice::screen_get_pre_rotation_degrees(DisplayServerEnums::WindowID p_screen) const {
	_THREAD_SAFE_METHOD_

	HashMap<DisplayServerEnums::WindowID, RDD::SwapChainID>::ConstIterator it = screen_swap_chains.find(p_screen);
	ERR_FAIL_COND_V_MSG(it == screen_swap_chains.end(), ERR_CANT_CREATE, "A swap chain was not created for the screen.");

	return driver->swap_chain_get_pre_rotation_degrees(it->value);
}

RenderingDevice::FramebufferFormatID RenderingDevice::screen_get_framebuffer_format(DisplayServerEnums::WindowID p_screen) const {
	_THREAD_SAFE_METHOD_

	HashMap<DisplayServerEnums::WindowID, RDD::SwapChainID>::ConstIterator it = screen_swap_chains.find(p_screen);
	ERR_FAIL_COND_V_MSG(it == screen_swap_chains.end(), INVALID_ID, "Screen was never prepared.");

	DataFormat format = driver->swap_chain_get_format(it->value);
	ERR_FAIL_COND_V(format == DATA_FORMAT_MAX, INVALID_ID);

	AttachmentFormat attachment;
	attachment.format = format;
	attachment.samples = TEXTURE_SAMPLES_1;
	attachment.usage_flags = TEXTURE_USAGE_COLOR_ATTACHMENT_BIT;
	Vector<AttachmentFormat> screen_attachment;
	screen_attachment.push_back(attachment);
	return const_cast<RenderingDevice *>(this)->framebuffer_format_create(screen_attachment);
}

RenderingDevice::ColorSpace RenderingDevice::screen_get_color_space(DisplayServerEnums::WindowID p_screen) const {
	_THREAD_SAFE_METHOD_

	HashMap<DisplayServerEnums::WindowID, RDD::SwapChainID>::ConstIterator it = screen_swap_chains.find(p_screen);
	ERR_FAIL_COND_V_MSG(it == screen_swap_chains.end(), COLOR_SPACE_MAX, "Screen was never prepared.");

	ColorSpace color_space = driver->swap_chain_get_color_space(it->value);
	ERR_FAIL_COND_V_MSG(color_space == COLOR_SPACE_MAX, COLOR_SPACE_MAX, "Unknown color space.");
	return color_space;
}

bool RenderingDevice::screen_get_hdr_output_supported(DisplayServerEnums::WindowID p_screen) const {
	_THREAD_SAFE_METHOD_

	HashMap<DisplayServerEnums::WindowID, RDD::SwapChainID>::ConstIterator it = screen_swap_chains.find(p_screen);
	ERR_FAIL_COND_V_MSG(it == screen_swap_chains.end(), false, "Screen was never prepared.");

	return driver->swap_chain_get_hdr_output_supported(it->value);
}

Error RenderingDevice::screen_free(DisplayServerEnums::WindowID p_screen) {
	_THREAD_SAFE_METHOD_

	HashMap<DisplayServerEnums::WindowID, RDD::SwapChainID>::ConstIterator it = screen_swap_chains.find(p_screen);
	ERR_FAIL_COND_V_MSG(it == screen_swap_chains.end(), FAILED, "Screen was never created.");

	// Flush everything so nothing can be using the swap chain before erasing it.
	_flush_and_stall_for_all_frames();

	const DisplayServerEnums::WindowID screen = it->key;
	const RDD::SwapChainID swap_chain = it->value;
	driver->swap_chain_free(swap_chain);
	screen_framebuffers.erase(screen);
	screen_swap_chains.erase(screen);

	return OK;
}

/*******************/
/**** DRAW LIST ****/
/*******************/

RenderingDevice::DrawListID RenderingDevice::draw_list_begin_for_screen(DisplayServerEnums::WindowID p_screen, const Color &p_clear_color) {
	ERR_RENDER_THREAD_GUARD_V(INVALID_ID);

	ERR_FAIL_COND_V_MSG(draw_list.active, INVALID_ID, "Only one draw list can be active at the same time.");
	ERR_FAIL_COND_V_MSG(compute_list.active, INVALID_ID, "Only one draw/compute list can be active at the same time.");
	ERR_FAIL_COND_V_MSG(raytracing_list.active, INVALID_ID, "Only one draw/raytracing list can be active at the same time.");

	RenderingContextDriver::SurfaceID surface = context->surface_get_from_window(p_screen);
	HashMap<DisplayServerEnums::WindowID, RDD::SwapChainID>::ConstIterator sc_it = screen_swap_chains.find(p_screen);
	HashMap<DisplayServerEnums::WindowID, RDD::FramebufferID>::ConstIterator fb_it = screen_framebuffers.find(p_screen);
	ERR_FAIL_COND_V_MSG(surface == 0, 0, "A surface was not created for the screen.");
	ERR_FAIL_COND_V_MSG(sc_it == screen_swap_chains.end(), INVALID_ID, "Screen was never prepared.");
	ERR_FAIL_COND_V_MSG(fb_it == screen_framebuffers.end(), INVALID_ID, "Framebuffer was never prepared.");

	Rect2i viewport = Rect2i(0, 0, context->surface_get_width(surface), context->surface_get_height(surface));

	// The surface's size is written by the thread that resizes the window, so it can already hold
	// the next size while this frame's swap chain image still has the old one. A render area larger
	// than the image makes the GPU write past it (a device fault while a window border is dragged),
	// so the area never exceeds the image the swap chain was created with.
	Size2i extent = driver->swap_chain_get_extent(sc_it->value);
	if (extent.width > 0 && extent.height > 0) {
		const int rotation = driver->swap_chain_get_pre_rotation_degrees(sc_it->value);
		if (rotation == 90 || rotation == 270) {
			SWAP(extent.width, extent.height);
		}
		viewport.size = viewport.size.min(extent);
	}

	_draw_list_start(viewport);
#ifdef DEBUG_ENABLED
	draw_list_framebuffer_format = screen_get_framebuffer_format(p_screen);
#endif
	draw_list_subpass_count = 1;

	RDD::RenderPassClearValue clear_value;
	clear_value.color = p_clear_color;

	RDD::RenderPassID render_pass = driver->swap_chain_get_render_pass(sc_it->value);
	draw_graph.add_draw_list_begin(render_pass, fb_it->value, viewport, RDG::ATTACHMENT_OPERATION_CLEAR, clear_value, RDD::PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, RDD::BreadcrumbMarker::BLIT_PASS, split_swapchain_into_its_own_cmd_buffer);

	draw_graph.add_draw_list_set_viewport(viewport);
	draw_graph.add_draw_list_set_scissor(viewport);

	return int64_t(ID_TYPE_DRAW_LIST) << ID_BASE_SHIFT;
}

RenderingDevice::DrawListID RenderingDevice::_draw_list_begin_bind(RID p_framebuffer, BitField<DrawFlags> p_draw_flags, const Vector<Color> &p_clear_color_values, float p_clear_depth_value, uint32_t p_clear_stencil_value, const Rect2 &p_region, uint32_t p_breadcrumb) {
	return draw_list_begin(p_framebuffer, p_draw_flags, p_clear_color_values, p_clear_depth_value, p_clear_stencil_value, p_region, p_breadcrumb);
}

RenderingDevice::DrawListID RenderingDevice::draw_list_begin(RID p_framebuffer, BitField<DrawFlags> p_draw_flags, VectorView<Color> p_clear_color_values, float p_clear_depth_value, uint32_t p_clear_stencil_value, const Rect2 &p_region, uint32_t p_breadcrumb) {
	ERR_RENDER_THREAD_GUARD_V(INVALID_ID);

	ERR_FAIL_COND_V_MSG(draw_list.active, INVALID_ID, "Only one draw list can be active at the same time.");

	Framebuffer *framebuffer = framebuffer_owner.get_or_null(p_framebuffer);
	ERR_FAIL_NULL_V(framebuffer, INVALID_ID);

	const FramebufferFormatKey *framebuffer_key;
	{
		_THREAD_SAFE_METHOD_
		framebuffer_key = &framebuffer_formats[framebuffer->format_id].E->key();
	}

	Point2i viewport_offset;
	Point2i viewport_size = framebuffer->size;

	if (p_region != Rect2() && p_region != Rect2(Vector2(), viewport_size)) { // Check custom region.
		Rect2i viewport(viewport_offset, viewport_size);
		Rect2i regioni = p_region;
		if (!((regioni.position.x >= viewport.position.x) && (regioni.position.y >= viewport.position.y) &&
					((regioni.position.x + regioni.size.x) <= (viewport.position.x + viewport.size.x)) &&
					((regioni.position.y + regioni.size.y) <= (viewport.position.y + viewport.size.y)))) {
			ERR_FAIL_V_MSG(INVALID_ID, "When supplying a custom region, it must be contained within the framebuffer rectangle");
		}

		viewport_offset = regioni.position;
		viewport_size = regioni.size;
	}

	thread_local LocalVector<RDG::AttachmentOperation> operations;
	thread_local LocalVector<RDD::RenderPassClearValue> clear_values;
	thread_local LocalVector<RDG::ResourceTracker *> resource_trackers;
	thread_local LocalVector<RDG::ResourceUsage> resource_usages;
	BitField<RDD::PipelineStageBits> stages = {};
	operations.resize(framebuffer->texture_ids.size());
	clear_values.resize(framebuffer->texture_ids.size());
	resource_trackers.clear();
	resource_usages.clear();
	stages.clear();

	uint32_t color_index = 0;
	for (int i = 0; i < framebuffer->texture_ids.size(); i++) {
		RID texture_rid = framebuffer->texture_ids[i];
		Texture *texture = texture_owner.get_or_null(texture_rid);
		if (texture == nullptr) {
			operations[i] = RDG::ATTACHMENT_OPERATION_DEFAULT;
			clear_values[i] = RDD::RenderPassClearValue();
			continue;
		}

		// Clear the texture if the driver requires it during its first use.
		_texture_check_pending_clear(texture_rid, texture);

		// Indicate the texture will get modified for the shared texture fallback.
		_texture_update_shared_fallback(texture_rid, texture, true);

		RDG::AttachmentOperation operation = RDG::ATTACHMENT_OPERATION_DEFAULT;
		RDD::RenderPassClearValue clear_value;
		if (framebuffer_key->vrs_attachment == i && (texture->usage_flags & TEXTURE_USAGE_VRS_ATTACHMENT_BIT)) {
			resource_trackers.push_back(texture->draw_tracker);
			resource_usages.push_back(_vrs_usage_from_method(framebuffer_key->vrs_method));
			stages.set_flag(_vrs_stages_from_method(framebuffer_key->vrs_method));
		} else if (texture->usage_flags & TEXTURE_USAGE_COLOR_ATTACHMENT_BIT) {
			if (p_draw_flags.has_flag(DrawFlags(DRAW_CLEAR_COLOR_0 << color_index))) {
				ERR_FAIL_COND_V_MSG(color_index >= p_clear_color_values.size(), INVALID_ID, vformat("Color texture (%d) was specified to be cleared but no color value was provided.", color_index));
				operation = RDG::ATTACHMENT_OPERATION_CLEAR;
				clear_value.color = p_clear_color_values[color_index];
			} else if (p_draw_flags.has_flag(DrawFlags(DRAW_IGNORE_COLOR_0 << color_index))) {
				operation = RDG::ATTACHMENT_OPERATION_IGNORE;
			}

			resource_trackers.push_back(texture->draw_tracker);
			resource_usages.push_back(RDG::RESOURCE_USAGE_ATTACHMENT_COLOR_READ_WRITE);
			stages.set_flag(RDD::PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
			color_index++;
		} else if (texture->usage_flags & (TEXTURE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | TEXTURE_USAGE_DEPTH_RESOLVE_ATTACHMENT_BIT)) {
			if (p_draw_flags.has_flag(DRAW_CLEAR_DEPTH) || p_draw_flags.has_flag(DRAW_CLEAR_STENCIL)) {
				operation = RDG::ATTACHMENT_OPERATION_CLEAR;
				clear_value.depth = p_clear_depth_value;
				clear_value.stencil = p_clear_stencil_value;
			} else if (p_draw_flags.has_flag(DRAW_IGNORE_DEPTH) || p_draw_flags.has_flag(DRAW_IGNORE_STENCIL)) {
				operation = RDG::ATTACHMENT_OPERATION_IGNORE;
			}

			resource_trackers.push_back(texture->draw_tracker);
			resource_usages.push_back(RDG::RESOURCE_USAGE_ATTACHMENT_DEPTH_STENCIL_READ_WRITE);
			stages.set_flag(RDD::PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT);
			stages.set_flag(RDD::PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT);
			if (texture->usage_flags & TEXTURE_USAGE_DEPTH_RESOLVE_ATTACHMENT_BIT) {
				stages.set_flag(RDD::PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT); // Where the resolve writes.
			}
		}

		operations[i] = operation;
		clear_values[i] = clear_value;
	}

	draw_graph.add_draw_list_begin(framebuffer->framebuffer_cache, Rect2i(viewport_offset, viewport_size), operations, clear_values, stages, p_breadcrumb);
	for (uint32_t i = 0; i < resource_trackers.size(); i++) {
		// The fragments' work, but for a density map: the tiles are laid out by it.
		const bool pre_raster = resource_usages[i] != RDG::RESOURCE_USAGE_ATTACHMENT_COLOR_READ_WRITE && resource_usages[i] != RDG::RESOURCE_USAGE_ATTACHMENT_DEPTH_STENCIL_READ_WRITE;
		draw_graph.add_draw_list_usage(resource_trackers[i], resource_usages[i], pre_raster);
	}

	// Mark textures as bound.
	draw_list_bound_textures.clear();

	for (int i = 0; i < framebuffer->texture_ids.size(); i++) {
		Texture *texture = texture_owner.get_or_null(framebuffer->texture_ids[i]);
		if (texture == nullptr) {
			continue;
		}

		texture->bound = true;
		draw_list_bound_textures.push_back(framebuffer->texture_ids[i]);
	}

	_draw_list_start(Rect2i(viewport_offset, viewport_size));
#ifdef DEBUG_ENABLED
	draw_list_framebuffer_format = framebuffer->format_id;
#endif
	draw_list_current_subpass = 0;
	draw_list_subpass_count = framebuffer_key->passes.size();

	Rect2i viewport_rect(viewport_offset, viewport_size);
	draw_graph.add_draw_list_set_viewport(viewport_rect);
	draw_graph.add_draw_list_set_scissor(viewport_rect);

	return int64_t(ID_TYPE_DRAW_LIST) << ID_BASE_SHIFT;
}

#ifndef DISABLE_DEPRECATED
Error RenderingDevice::draw_list_begin_split(RID p_framebuffer, uint32_t p_splits, DrawListID *r_split_ids, InitialAction p_initial_color_action, FinalAction p_final_color_action, InitialAction p_initial_depth_action, FinalAction p_final_depth_action, const Vector<Color> &p_clear_color_values, float p_clear_depth, uint32_t p_clear_stencil, const Rect2 &p_region, const Vector<RID> &p_storage_textures) {
	ERR_FAIL_V_MSG(ERR_UNAVAILABLE, "Deprecated. Split draw lists are used automatically by RenderingDevice.");
}
#endif

void RenderingDevice::draw_list_set_blend_constants(DrawListID p_list, const Color &p_color) {
	ERR_RENDER_THREAD_GUARD();

	ERR_FAIL_COND(!draw_list.active);

	draw_graph.add_draw_list_set_blend_constants(p_color);
}

void RenderingDevice::draw_list_bind_render_pipeline(DrawListID p_list, RID p_render_pipeline) {
	ERR_RENDER_THREAD_GUARD();

	ERR_FAIL_COND(!draw_list.active);

	const RenderPipeline *pipeline = render_pipeline_owner.get_or_null(p_render_pipeline);
	ERR_FAIL_NULL(pipeline);
#ifdef DEBUG_ENABLED
	ERR_FAIL_COND(pipeline->validation.framebuffer_format != draw_list_framebuffer_format && pipeline->validation.render_pass != draw_list_current_subpass);
#endif

	if (p_render_pipeline == draw_list.state.pipeline) {
		return; // Redundant state, return.
	}

	draw_list.state.pipeline = p_render_pipeline;

	draw_graph.add_draw_list_bind_pipeline(pipeline->driver_id, pipeline->stage_bits);

	if (draw_list.state.pipeline_shader != pipeline->shader) {
		// Shader changed, so descriptor sets may become incompatible.

		uint32_t pcount = pipeline->set_formats.size(); // Formats count in this pipeline.
		draw_list.state.set_count = MAX(draw_list.state.set_count, pcount);
		const uint32_t *pformats = pipeline->set_formats.ptr(); // Pipeline set formats.

		uint32_t first_invalid_set = UINT32_MAX; // All valid by default.
		if (pipeline->push_constant_size != draw_list.state.pipeline_push_constant_size) {
			// All sets must be invalidated as the pipeline layout is not compatible if the push constant range is different.
			draw_list.state.pipeline_push_constant_size = pipeline->push_constant_size;
			first_invalid_set = 0;
		} else {
			switch (driver->api_trait_get(RDD::API_TRAIT_SHADER_CHANGE_INVALIDATION)) {
				case RDD::SHADER_CHANGE_INVALIDATION_ALL_BOUND_UNIFORM_SETS: {
					first_invalid_set = 0;
				} break;
				case RDD::SHADER_CHANGE_INVALIDATION_INCOMPATIBLE_SETS_PLUS_CASCADE: {
					for (uint32_t i = 0; i < pcount; i++) {
						if (draw_list.state.sets[i].pipeline_expected_format != pformats[i]) {
							first_invalid_set = i;
							break;
						}
					}
				} break;
				case RDD::SHADER_CHANGE_INVALIDATION_ALL_OR_NONE_ACCORDING_TO_LAYOUT_HASH: {
					if (draw_list.state.pipeline_shader_layout_hash != pipeline->shader_layout_hash) {
						first_invalid_set = 0;
					}
				} break;
			}
		}

		if (pipeline->push_constant_size) {
#ifdef DEBUG_ENABLED
			draw_list.validation.pipeline_push_constant_supplied = false;
#endif
		}

		for (uint32_t i = 0; i < pcount; i++) {
			draw_list.state.sets[i].bound = draw_list.state.sets[i].bound && i < first_invalid_set;
			draw_list.state.sets[i].pipeline_expected_format = pformats[i];
		}

		for (uint32_t i = pcount; i < draw_list.state.set_count; i++) {
			// Unbind the ones above (not used) if exist.
			draw_list.state.sets[i].bound = false;
		}

		draw_list.state.set_count = pcount; // Update set count.

		for (uint32_t i = 0; i < pcount; i++) {
			DrawList::SetState &set = draw_list.state.sets[i];
			set.pre_raster_bindings = pipeline->pre_raster_bindings[i];
			if (set.bound && (set.pre_raster_bindings & ~set.pre_raster_tracked) != 0) {
				// A set that stays bound, and this shader's vertex work reads more of it than the last one's.
				const UniformSet *uniform_set = uniform_set_owner.get_or_null(set.uniform_set);
				if (uniform_set != nullptr) {
					_draw_list_track_uniform_set(i, uniform_set);
				}
			}
		}

		draw_list.state.pipeline_shader = pipeline->shader;
		draw_list.state.pipeline_shader_driver_id = pipeline->shader_driver_id;
		draw_list.state.pipeline_shader_layout_hash = pipeline->shader_layout_hash;
	}

#ifdef DEBUG_ENABLED
	// Update render pass pipeline info.
	draw_list.validation.pipeline_active = true;
	draw_list.validation.pipeline_dynamic_state = pipeline->validation.dynamic_state;
	draw_list.validation.pipeline_vertex_format = pipeline->validation.vertex_format;
	draw_list.validation.pipeline_mesh_shading = pipeline->stage_bits.has_flag(RDD::PIPELINE_STAGE_MESH_SHADER_BIT);
	draw_list.validation.pipeline_uses_restart_indices = pipeline->validation.uses_restart_indices;
	draw_list.validation.pipeline_primitive_divisor = pipeline->validation.primitive_divisor;
	draw_list.validation.pipeline_primitive_minimum = pipeline->validation.primitive_minimum;
	draw_list.validation.pipeline_push_constant_size = pipeline->push_constant_size;
#endif
}

void RenderingDevice::draw_list_bind_uniform_set(DrawListID p_list, RID p_uniform_set, uint32_t p_index) {
	ERR_RENDER_THREAD_GUARD();

#ifdef DEBUG_ENABLED
	ERR_FAIL_COND_MSG(p_index >= driver->limit_get(LIMIT_MAX_BOUND_UNIFORM_SETS) || p_index >= MAX_UNIFORM_SETS,
			"Attempting to bind a descriptor set (" + itos(p_index) + ") greater than what the hardware supports (" + itos(driver->limit_get(LIMIT_MAX_BOUND_UNIFORM_SETS)) + ").");
#endif

	ERR_FAIL_COND(!draw_list.active);

	const UniformSet *uniform_set = uniform_set_owner.get_or_null(p_uniform_set);
	ERR_FAIL_NULL(uniform_set);

	if (p_index > draw_list.state.set_count) {
		draw_list.state.set_count = p_index;
	}

	draw_list.state.sets[p_index].uniform_set_driver_id = uniform_set->driver_id; // Update set pointer.
	draw_list.state.sets[p_index].bound = false; // Needs rebind.
	draw_list.state.sets[p_index].uniform_set_format = uniform_set->format;
	draw_list.state.sets[p_index].uniform_set = p_uniform_set;

#ifdef DEBUG_ENABLED
	{ // Validate that textures bound are not attached as framebuffer bindings.
		uint32_t attachable_count = uniform_set->attachable_textures.size();
		const UniformSet::AttachableTexture *attachable_ptr = uniform_set->attachable_textures.ptr();
		uint32_t bound_count = draw_list_bound_textures.size();
		const RID *bound_ptr = draw_list_bound_textures.ptr();
		for (uint32_t i = 0; i < attachable_count; i++) {
			for (uint32_t j = 0; j < bound_count; j++) {
				ERR_FAIL_COND_MSG(attachable_ptr[i].texture == bound_ptr[j],
						"Attempted to use the same texture in framebuffer attachment and a uniform (set: " + itos(p_index) + ", binding: " + itos(attachable_ptr[i].bind) + "), this is not allowed.");
			}
		}
	}
#endif
}

void RenderingDevice::draw_list_bind_vertex_array(DrawListID p_list, RID p_vertex_array) {
	ERR_RENDER_THREAD_GUARD();

	ERR_FAIL_COND(!draw_list.active);

	VertexArray *vertex_array = vertex_array_owner.get_or_null(p_vertex_array);
	ERR_FAIL_NULL(vertex_array);

	if (draw_list.state.vertex_array == p_vertex_array) {
		return; // Already set.
	}

	_check_transfer_worker_vertex_array(vertex_array);

	draw_list.state.vertex_array = p_vertex_array;

#ifdef DEBUG_ENABLED
	draw_list.validation.vertex_format = vertex_array->description;
	draw_list.validation.vertex_max_instances_allowed = vertex_array->max_instances_allowed;
#endif
	draw_list.validation.vertex_array_size = vertex_array->vertex_count;

	draw_graph.add_draw_list_bind_vertex_buffers(vertex_array->buffers, vertex_array->offsets);

	for (int i = 0; i < vertex_array->draw_trackers.size(); i++) {
		draw_graph.add_draw_list_usage(vertex_array->draw_trackers[i], RDG::RESOURCE_USAGE_VERTEX_BUFFER_READ);
	}
}

void RenderingDevice::draw_list_bind_vertex_buffers_format(DrawListID p_list, VertexFormatID p_vertex_format, uint32_t p_vertex_count, const Span<RID> &p_vertex_buffers, const Span<uint64_t> &p_offsets) {
	ERR_RENDER_THREAD_GUARD();

	ERR_FAIL_COND(!draw_list.active);

	const VertexDescriptionCache *vertex_description;
	{
		_THREAD_SAFE_METHOD_
		vertex_description = vertex_formats.getptr(p_vertex_format);
	}
	ERR_FAIL_NULL_MSG(vertex_description, "Supplied vertex format does not exist.");

	Span<uint64_t> offsets_span = p_offsets;
	FixedVector<uint64_t, 32> offsets;
	if (offsets_span.is_empty()) {
		offsets.resize_initialized(p_vertex_buffers.size());
		offsets_span = offsets;
	} else {
		ERR_FAIL_COND_MSG(offsets_span.size() != p_vertex_buffers.size(),
				"Number of vertex buffer offsets (" + itos(offsets_span.size()) + ") does not match number of vertex buffers (" + itos(p_vertex_buffers.size()) + ").");
	}

	FixedVector<RDD::BufferID, 32> driver_buffers;
	driver_buffers.resize_initialized(p_vertex_buffers.size());

	FixedVector<RDG::ResourceTracker *, 32> draw_trackers;

#if DEBUG_ENABLED
	uint32_t max_instances_allowed = 0xFFFFFFFF;
#endif

	for (uint32_t i = 0; i < p_vertex_buffers.size(); i++) {
		RID buffer_rid = p_vertex_buffers[i];
		if (buffer_rid.is_null()) {
			// The buffer array can be sparse.
			continue;
		}
		ERR_FAIL_COND_MSG(!vertex_buffer_owner.owns(buffer_rid), "Vertex buffer at index " + itos(i) + " is invalid.");

		Buffer *buffer = vertex_buffer_owner.get_or_null(buffer_rid);
		ERR_FAIL_NULL(buffer);

		_check_transfer_worker_buffer(buffer);

#if DEBUG_ENABLED
		uint64_t binding_offset = offsets_span[i];
		ERR_FAIL_COND_MSG(binding_offset > buffer->size, "Vertex buffer offset for attachment (" + itos(i) + ") exceeds buffer size.");

		const VertexAttribute &attribute = vertex_description->vertex_formats[i];
		uint32_t element_size = get_format_vertex_size(attribute.format);
		ERR_FAIL_COND_MSG(element_size == 0, "Vertex attribute format for attachment (" + itos(i) + ") is invalid.");

		uint64_t attribute_offset = binding_offset + attribute.offset;
		ERR_FAIL_COND_MSG(attribute_offset > buffer->size, "Vertex attribute offset for attachment (" + itos(i) + ") exceeds buffer size.");
		ERR_FAIL_COND_MSG(attribute_offset + element_size > buffer->size,
				"Vertex buffer (" + itos(i) + ") will read past the end of the buffer.");

		if (attribute.frequency == VERTEX_FREQUENCY_VERTEX) {
			ERR_FAIL_COND_MSG(p_vertex_count == 0, "Vertex count must be greater than 0 when binding vertex buffers.");

			uint64_t required_size = attribute_offset + element_size;
			if (p_vertex_count > 1) {
				required_size += uint64_t(attribute.stride) * (uint64_t(p_vertex_count) - 1);
			}

			ERR_FAIL_COND_MSG(required_size > buffer->size,
					"Vertex buffer (" + itos(i) + ") will read past the end of the buffer.");
		} else {
			uint64_t available = buffer->size - attribute_offset;
			ERR_FAIL_COND_MSG(available < element_size,
					"Vertex buffer (" + itos(i) + ") uses instancing, but it's just too small.");

			uint32_t instances_allowed = attribute.stride == 0 ? 0 : uint32_t(buffer->size / attribute.stride);
			max_instances_allowed = MIN(instances_allowed, max_instances_allowed);
		}
#endif

		driver_buffers[i] = buffer->driver_id;

		if (buffer->draw_tracker != nullptr) {
			draw_trackers.push_back(buffer->draw_tracker);
		}
	}

	draw_list.state.vertex_array = RID();

	draw_graph.add_draw_list_bind_vertex_buffers(driver_buffers, offsets_span);

	for (RDG::ResourceTracker *tracker : draw_trackers) {
		draw_graph.add_draw_list_usage(tracker, RDG::RESOURCE_USAGE_VERTEX_BUFFER_READ);
	}

	draw_list.validation.vertex_array_size = p_vertex_count;

#ifdef DEBUG_ENABLED
	draw_list.validation.vertex_format = p_vertex_format;
	draw_list.validation.vertex_max_instances_allowed = max_instances_allowed;
#endif
}

void RenderingDevice::draw_list_bind_index_array(DrawListID p_list, RID p_index_array) {
	ERR_RENDER_THREAD_GUARD();

	ERR_FAIL_COND(!draw_list.active);

	IndexArray *index_array = index_array_owner.get_or_null(p_index_array);
	ERR_FAIL_NULL(index_array);

	if (draw_list.state.index_array == p_index_array) {
		return; // Already set.
	}

	_check_transfer_worker_index_array(index_array);

	draw_list.state.index_array = p_index_array;
#ifdef DEBUG_ENABLED
	draw_list.validation.index_array_max_index = index_array->max_index;
#endif
	draw_list.validation.index_array_count = index_array->indices;

	const uint64_t offset_bytes = index_array->offset * (index_array->format == INDEX_BUFFER_FORMAT_UINT16 ? sizeof(uint16_t) : sizeof(uint32_t));
	draw_graph.add_draw_list_bind_index_buffer(index_array->driver_id, index_array->format, offset_bytes);

	if (index_array->draw_tracker != nullptr) {
		draw_graph.add_draw_list_usage(index_array->draw_tracker, RDG::RESOURCE_USAGE_INDEX_BUFFER_READ);
	}
}

void RenderingDevice::draw_list_bind_index_buffer(DrawListID p_list, RID p_index_buffer, uint32_t p_first_index, uint32_t p_index_count) {
	ERR_RENDER_THREAD_GUARD();

	ERR_FAIL_COND(!draw_list.active);

	IndexBuffer *index_buffer = index_buffer_owner.get_or_null(p_index_buffer);
	ERR_FAIL_NULL(index_buffer);
	ERR_FAIL_COND(p_index_count == 0 || uint64_t(p_first_index) + p_index_count > index_buffer->index_count);

	_check_transfer_worker_buffer(index_buffer);

	draw_list.state.index_array = RID();
#ifdef DEBUG_ENABLED
	draw_list.validation.index_array_max_index = index_buffer->max_index;
#endif
	draw_list.validation.index_array_count = p_index_count;

	const uint64_t offset_bytes = p_first_index * (index_buffer->format == INDEX_BUFFER_FORMAT_UINT16 ? sizeof(uint16_t) : sizeof(uint32_t));
	draw_graph.add_draw_list_bind_index_buffer(index_buffer->driver_id, index_buffer->format, offset_bytes);

	if (index_buffer->draw_tracker != nullptr) {
		draw_graph.add_draw_list_usage(index_buffer->draw_tracker, RDG::RESOURCE_USAGE_INDEX_BUFFER_READ);
	}
}

void RenderingDevice::draw_list_set_line_width(DrawListID p_list, float p_width) {
	ERR_RENDER_THREAD_GUARD();

	ERR_FAIL_COND(!draw_list.active);

	draw_graph.add_draw_list_set_line_width(p_width);
}

void RenderingDevice::draw_list_set_push_constant(DrawListID p_list, const void *p_data, uint32_t p_data_size) {
	ERR_RENDER_THREAD_GUARD();

	ERR_FAIL_COND(!draw_list.active);

#ifdef DEBUG_ENABLED
	ERR_FAIL_COND_MSG(p_data_size != draw_list.validation.pipeline_push_constant_size,
			"This render pipeline requires (" + itos(draw_list.validation.pipeline_push_constant_size) + ") bytes of push constant data, supplied: (" + itos(p_data_size) + ")");
#endif

	draw_graph.add_draw_list_set_push_constant(draw_list.state.pipeline_shader_driver_id, p_data, p_data_size);

#ifdef DEBUG_ENABLED
	draw_list.validation.pipeline_push_constant_supplied = true;
#endif
}

void RenderingDevice::draw_list_draw(DrawListID p_list, bool p_use_indices, uint32_t p_instances, uint32_t p_procedural_vertices) {
	ERR_RENDER_THREAD_GUARD();

	ERR_FAIL_COND(!draw_list.active);

#ifdef DEBUG_ENABLED
	ERR_FAIL_COND_MSG(!draw_list.validation.pipeline_active,
			"No render pipeline was set before attempting to draw.");
	if (draw_list.validation.pipeline_vertex_format != INVALID_ID) {
		// Pipeline uses vertices, validate format.
		ERR_FAIL_COND_MSG(draw_list.validation.vertex_format == INVALID_ID,
				"No vertex array was bound, and render pipeline expects vertices.");
		// Make sure format is right.
		ERR_FAIL_COND_MSG(draw_list.validation.pipeline_vertex_format != draw_list.validation.vertex_format,
				"The vertex format used to create the pipeline does not match the vertex format bound.");
		// Make sure number of instances is valid.
		ERR_FAIL_COND_MSG(p_instances > draw_list.validation.vertex_max_instances_allowed,
				"Number of instances requested (" + itos(p_instances) + " is larger than the maximum number supported by the bound vertex array (" + itos(draw_list.validation.vertex_max_instances_allowed) + ").");
	}

	if (draw_list.validation.pipeline_push_constant_size > 0) {
		// Using push constants, check that they were supplied.
		ERR_FAIL_COND_MSG(!draw_list.validation.pipeline_push_constant_supplied,
				"The shader in this pipeline requires a push constant to be set before drawing, but it's not present.");
	}

#endif

#ifdef DEBUG_ENABLED
	for (uint32_t i = 0; i < draw_list.state.set_count; i++) {
		if (draw_list.state.sets[i].pipeline_expected_format == 0) {
			// Nothing expected by this pipeline.
			continue;
		}

		if (draw_list.state.sets[i].pipeline_expected_format != draw_list.state.sets[i].uniform_set_format) {
			if (draw_list.state.sets[i].uniform_set_format == 0) {
				ERR_FAIL_MSG(vformat("Uniforms were never supplied for set (%d) at the time of drawing, which are required by the pipeline.", i));
			} else if (uniform_set_owner.owns(draw_list.state.sets[i].uniform_set)) {
				UniformSet *us = uniform_set_owner.get_or_null(draw_list.state.sets[i].uniform_set);
				const String us_info = us ? vformat("(%d):\n%s\n", i, _shader_uniform_debug(us->shader_id, us->shader_set)) : vformat("(%d, which was just freed) ", i);
				ERR_FAIL_MSG(vformat("Uniforms supplied for set %sare not the same format as required by the pipeline shader. Pipeline shader requires the following bindings:\n%s", us_info, _shader_uniform_debug(draw_list.state.pipeline_shader)));
			} else {
				ERR_FAIL_MSG(vformat("Uniforms supplied for set (%d, which was just freed) are not the same format as required by the pipeline shader. Pipeline shader requires the following bindings:\n%s", i, _shader_uniform_debug(draw_list.state.pipeline_shader)));
			}
		}
	}
#endif
	thread_local LocalVector<RDD::UniformSetID> valid_descriptor_ids;
	valid_descriptor_ids.clear();
	valid_descriptor_ids.resize(draw_list.state.set_count);
	uint32_t valid_set_count = 0;
	uint32_t first_set_index = 0;
	uint32_t last_set_index = 0;
	bool found_first_set = false;

	for (uint32_t i = 0; i < draw_list.state.set_count; i++) {
		if (draw_list.state.sets[i].pipeline_expected_format == 0) {
			continue; // Nothing expected by this pipeline.
		}

		if (!draw_list.state.sets[i].bound && !found_first_set) {
			first_set_index = i;
			found_first_set = true;
		}
		// Prepare descriptor sets if the API doesn't use pipeline barriers.
		if (!driver->api_trait_get(RDD::API_TRAIT_HONORS_PIPELINE_BARRIERS)) {
			draw_graph.add_draw_list_uniform_set_prepare_for_use(draw_list.state.pipeline_shader_driver_id, draw_list.state.sets[i].uniform_set_driver_id, i);
		}
	}

	// Bind descriptor sets.
	for (uint32_t i = first_set_index; i < draw_list.state.set_count; i++) {
		if (draw_list.state.sets[i].pipeline_expected_format == 0) {
			continue; // Nothing expected by this pipeline.
		}

		if (!draw_list.state.sets[i].bound) {
			// Batch contiguous descriptor sets in a single call.
			if (descriptor_set_batching) {
				// All good, see if this requires re-binding.
				if (valid_set_count > 0 && i - last_set_index > 1) {
					// If the descriptor sets are not contiguous, bind the previous ones and start a new batch.
					draw_graph.add_draw_list_bind_uniform_sets(draw_list.state.pipeline_shader_driver_id, valid_descriptor_ids, first_set_index, valid_set_count);

					first_set_index = i;
					valid_set_count = 1;
					valid_descriptor_ids[0] = draw_list.state.sets[i].uniform_set_driver_id;
				} else {
					// Otherwise, keep storing in the current batch.
					valid_descriptor_ids[valid_set_count] = draw_list.state.sets[i].uniform_set_driver_id;
					valid_set_count++;
				}

				UniformSet *uniform_set = uniform_set_owner.get_or_null(draw_list.state.sets[i].uniform_set);
				ERR_FAIL_NULL(uniform_set);
				_uniform_set_update_shared(uniform_set);
				_uniform_set_update_clears(uniform_set);

				_draw_list_track_uniform_set(i, uniform_set);
				draw_list.state.sets[i].bound = true;

				last_set_index = i;
			} else {
				draw_graph.add_draw_list_bind_uniform_set(draw_list.state.pipeline_shader_driver_id, draw_list.state.sets[i].uniform_set_driver_id, i);
			}
		}
	}

	// Bind the remaining batch.
	if (descriptor_set_batching && valid_set_count > 0) {
		draw_graph.add_draw_list_bind_uniform_sets(draw_list.state.pipeline_shader_driver_id, valid_descriptor_ids, first_set_index, valid_set_count);
	}

	if (p_use_indices) {
#ifdef DEBUG_ENABLED
		ERR_FAIL_COND_MSG(p_procedural_vertices > 0,
				"Procedural vertices can't be used together with indices.");

		ERR_FAIL_COND_MSG(!draw_list.validation.index_array_count,
				"Draw command requested indices, but no index buffer was set.");

		ERR_FAIL_COND_MSG(draw_list.validation.pipeline_uses_restart_indices != draw_list.validation.index_buffer_uses_restart_indices,
				"The usage of restart indices in index buffer does not match the render primitive in the pipeline.");
#endif
		uint32_t to_draw = draw_list.validation.index_array_count;

#ifdef DEBUG_ENABLED
		ERR_FAIL_COND_MSG(to_draw < draw_list.validation.pipeline_primitive_minimum,
				"Too few indices (" + itos(to_draw) + ") for the render primitive set in the render pipeline (" + itos(draw_list.validation.pipeline_primitive_minimum) + ").");

		ERR_FAIL_COND_MSG((to_draw % draw_list.validation.pipeline_primitive_divisor) != 0,
				"Index amount (" + itos(to_draw) + ") must be a multiple of the amount of indices required by the render primitive (" + itos(draw_list.validation.pipeline_primitive_divisor) + ").");
#endif

		draw_graph.add_draw_list_draw_indexed(to_draw, p_instances, 0);
	} else {
		uint32_t to_draw;

		if (p_procedural_vertices > 0) {
			to_draw = p_procedural_vertices;
		} else {
#ifdef DEBUG_ENABLED
			ERR_FAIL_COND_MSG(draw_list.validation.pipeline_vertex_format == INVALID_ID,
					"Draw command lacks indices, but pipeline format does not use vertices.");
#endif
			to_draw = draw_list.validation.vertex_array_size;
		}

#ifdef DEBUG_ENABLED
		ERR_FAIL_COND_MSG(to_draw < draw_list.validation.pipeline_primitive_minimum,
				"Too few vertices (" + itos(to_draw) + ") for the render primitive set in the render pipeline (" + itos(draw_list.validation.pipeline_primitive_minimum) + ").");

		ERR_FAIL_COND_MSG((to_draw % draw_list.validation.pipeline_primitive_divisor) != 0,
				"Vertex amount (" + itos(to_draw) + ") must be a multiple of the amount of vertices required by the render primitive (" + itos(draw_list.validation.pipeline_primitive_divisor) + ").");
#endif

		draw_graph.add_draw_list_draw(to_draw, p_instances);
	}

	draw_list.state.draw_count++;
}

void RenderingDevice::draw_list_add_buffer_read(DrawListID p_list, RID p_buffer, BitField<RDD::PipelineStageBits> p_stages) {
	ERR_RENDER_THREAD_GUARD();

	ERR_FAIL_COND(!draw_list.active);

	Buffer *buffer = storage_buffer_owner.get_or_null(p_buffer);
	ERR_FAIL_NULL_MSG(buffer, "Only storage buffers can be declared.");

	if (buffer->draw_tracker != nullptr && !draw_graph.add_settled_read(buffer->draw_tracker, p_stages, false)) {
		draw_graph.add_draw_list_usage(buffer->draw_tracker, RDG::RESOURCE_USAGE_STORAGE_BUFFER_READ);
	}
	_check_transfer_worker_buffer(buffer);
}

void RenderingDevice::draw_list_draw_indirect(DrawListID p_list, bool p_use_indices, RID p_buffer, uint32_t p_offset, uint32_t p_draw_count, uint32_t p_stride) {
	_draw_list_draw_indirect(p_list, p_use_indices, p_buffer, p_offset, p_draw_count, p_stride, -1);
}

void RenderingDevice::draw_list_draw_indexed_indirect_count(DrawListID p_list, RID p_buffer, uint32_t p_offset, uint32_t p_count_offset, uint32_t p_max_draw_count, uint32_t p_stride, RID p_count_buffer) {
	ERR_FAIL_COND_MSG(!driver->has_feature(SUPPORTS_DRAW_INDIRECT_COUNT), "Indirect draws with a GPU count are not supported on this device.");
	_draw_list_draw_indirect(p_list, true, p_buffer, p_offset, p_max_draw_count, p_stride, int64_t(p_count_offset), p_count_buffer);
}

void RenderingDevice::_draw_list_draw_indirect(DrawListID p_list, bool p_use_indices, RID p_buffer, uint32_t p_offset, uint32_t p_draw_count, uint32_t p_stride, int64_t p_count_offset, RID p_count_buffer) {
	ERR_RENDER_THREAD_GUARD();

	ERR_FAIL_COND(!draw_list.active);

	Buffer *buffer = storage_buffer_owner.get_or_null(p_buffer);
	ERR_FAIL_NULL(buffer);

	ERR_FAIL_COND_MSG(!buffer->usage.has_flag(RDD::BUFFER_USAGE_INDIRECT_BIT), "Buffer provided was not created to do indirect dispatch.");
	Buffer *count_buffer = p_count_buffer.is_valid() ? storage_buffer_owner.get_or_null(p_count_buffer) : buffer;
	ERR_FAIL_NULL(count_buffer);
	ERR_FAIL_COND_MSG(!count_buffer->usage.has_flag(RDD::BUFFER_USAGE_INDIRECT_BIT), "Count buffer provided was not created to do indirect dispatch.");

#ifdef DEBUG_ENABLED
	ERR_FAIL_COND_MSG(!draw_list.validation.pipeline_active,
			"No render pipeline was set before attempting to draw.");
	if (draw_list.validation.pipeline_vertex_format != INVALID_ID) {
		// Pipeline uses vertices, validate format.
		ERR_FAIL_COND_MSG(draw_list.validation.vertex_format == INVALID_ID,
				"No vertex array was bound, and render pipeline expects vertices.");
		// Make sure format is right.
		ERR_FAIL_COND_MSG(draw_list.validation.pipeline_vertex_format != draw_list.validation.vertex_format,
				"The vertex format used to create the pipeline does not match the vertex format bound.");
	}

	if (draw_list.validation.pipeline_push_constant_size > 0) {
		// Using push constants, check that they were supplied.
		ERR_FAIL_COND_MSG(!draw_list.validation.pipeline_push_constant_supplied,
				"The shader in this pipeline requires a push constant to be set before drawing, but it's not present.");
	}
#endif

#ifdef DEBUG_ENABLED
	for (uint32_t i = 0; i < draw_list.state.set_count; i++) {
		if (draw_list.state.sets[i].pipeline_expected_format == 0) {
			// Nothing expected by this pipeline.
			continue;
		}

		if (draw_list.state.sets[i].pipeline_expected_format != draw_list.state.sets[i].uniform_set_format) {
			if (draw_list.state.sets[i].uniform_set_format == 0) {
				ERR_FAIL_MSG(vformat("Uniforms were never supplied for set (%d) at the time of drawing, which are required by the pipeline.", i));
			} else if (uniform_set_owner.owns(draw_list.state.sets[i].uniform_set)) {
				UniformSet *us = uniform_set_owner.get_or_null(draw_list.state.sets[i].uniform_set);
				const String us_info = us ? vformat("(%d):\n%s\n", i, _shader_uniform_debug(us->shader_id, us->shader_set)) : vformat("(%d, which was just freed) ", i);
				ERR_FAIL_MSG(vformat("Uniforms supplied for set %sare not the same format as required by the pipeline shader. Pipeline shader requires the following bindings:\n%s", us_info, _shader_uniform_debug(draw_list.state.pipeline_shader)));
			} else {
				ERR_FAIL_MSG(vformat("Uniforms supplied for set (%d, which was just freed) are not the same format as required by the pipeline shader. Pipeline shader requires the following bindings:\n%s", i, _shader_uniform_debug(draw_list.state.pipeline_shader)));
			}
		}
	}
#endif

	// Prepare descriptor sets if the API doesn't use pipeline barriers.
	if (!driver->api_trait_get(RDD::API_TRAIT_HONORS_PIPELINE_BARRIERS)) {
		for (uint32_t i = 0; i < draw_list.state.set_count; i++) {
			if (draw_list.state.sets[i].pipeline_expected_format == 0) {
				// Nothing expected by this pipeline.
				continue;
			}

			draw_graph.add_draw_list_uniform_set_prepare_for_use(draw_list.state.pipeline_shader_driver_id, draw_list.state.sets[i].uniform_set_driver_id, i);
		}
	}

	// Bind descriptor sets.
	for (uint32_t i = 0; i < draw_list.state.set_count; i++) {
		if (draw_list.state.sets[i].pipeline_expected_format == 0) {
			continue; // Nothing expected by this pipeline.
		}
		if (!draw_list.state.sets[i].bound) {
			// All good, see if this requires re-binding.
			draw_graph.add_draw_list_bind_uniform_set(draw_list.state.pipeline_shader_driver_id, draw_list.state.sets[i].uniform_set_driver_id, i);

			UniformSet *uniform_set = uniform_set_owner.get_or_null(draw_list.state.sets[i].uniform_set);
			ERR_FAIL_NULL(uniform_set);
			_uniform_set_update_shared(uniform_set);
			_uniform_set_update_clears(uniform_set);

			_draw_list_track_uniform_set(i, uniform_set);

			draw_list.state.sets[i].bound = true;
		}
	}

	if (p_use_indices) {
#ifdef DEBUG_ENABLED
		ERR_FAIL_COND_MSG(!draw_list.validation.index_array_count,
				"Draw command requested indices, but no index buffer was set.");

		ERR_FAIL_COND_MSG(draw_list.validation.pipeline_uses_restart_indices != draw_list.validation.index_buffer_uses_restart_indices,
				"The usage of restart indices in index buffer does not match the render primitive in the pipeline.");
#endif

		ERR_FAIL_COND_MSG(p_offset + 20 > buffer->size, "Offset provided (+20) is past the end of buffer.");

		if (p_count_offset >= 0) {
			ERR_FAIL_COND_MSG(uint64_t(p_count_offset) + 4 > count_buffer->size, "Count offset provided (+4) is past the end of the count buffer.");
			draw_graph.add_draw_list_draw_indexed_indirect_count(buffer->driver_id, p_offset, uint32_t(p_count_offset), p_draw_count, p_stride, count_buffer->driver_id);
		} else {
			draw_graph.add_draw_list_draw_indexed_indirect(buffer->driver_id, p_offset, p_draw_count, p_stride);
		}
	} else {
		ERR_FAIL_COND_MSG(p_offset + 16 > buffer->size, "Offset provided (+16) is past the end of buffer.");

		draw_graph.add_draw_list_draw_indirect(buffer->driver_id, p_offset, p_draw_count, p_stride);
	}

	draw_list.state.draw_count++;

	if (buffer->draw_tracker != nullptr) {
		draw_graph.add_draw_list_usage(buffer->draw_tracker, RDG::RESOURCE_USAGE_INDIRECT_BUFFER_READ);
	}
	if (count_buffer != buffer && count_buffer->draw_tracker != nullptr) {
		draw_graph.add_draw_list_usage(count_buffer->draw_tracker, RDG::RESOURCE_USAGE_INDIRECT_BUFFER_READ);
	}

	_check_transfer_worker_buffer(buffer);
	if (count_buffer != buffer) {
		_check_transfer_worker_buffer(count_buffer);
	}
}

// Tells the draw graph of a bound set's resources, and which of them the vertex work reads: those alone are waited for before it.
void RenderingDevice::_draw_list_track_uniform_set(uint32_t p_index, const UniformSet *p_uniform_set) {
	DrawList::SetState &set = draw_list.state.sets[p_index];
	set.pre_raster_tracked = set.pre_raster_bindings;
	draw_graph.add_draw_list_usages(p_uniform_set->draw_trackers, p_uniform_set->draw_trackers_usage, p_uniform_set->draw_trackers_binding, set.pre_raster_bindings);
}

// The shared part of the mesh task draws: validation and the uniform sets the pipeline expects. False on an error.
bool RenderingDevice::_draw_list_prepare_mesh_tasks() {
	ERR_FAIL_COND_V(!draw_list.active, false);
#ifdef DEBUG_ENABLED
	ERR_FAIL_COND_V_MSG(!draw_list.validation.pipeline_active, false, "No render pipeline was set before attempting to draw.");
	ERR_FAIL_COND_V_MSG(!draw_list.validation.pipeline_mesh_shading, false, "Mesh task draws need a mesh shading pipeline.");
	if (draw_list.validation.pipeline_push_constant_size > 0) {
		ERR_FAIL_COND_V_MSG(!draw_list.validation.pipeline_push_constant_supplied, false,
				"The shader in this pipeline requires a push constant to be set before drawing, but it's not present.");
	}
	for (uint32_t i = 0; i < draw_list.state.set_count; i++) {
		if (draw_list.state.sets[i].pipeline_expected_format == 0) {
			continue;
		}
		ERR_FAIL_COND_V_MSG(draw_list.state.sets[i].pipeline_expected_format != draw_list.state.sets[i].uniform_set_format, false,
				vformat("Uniforms supplied for set (%d) are missing or not the format the mesh shading pipeline requires.", i));
	}
#endif
	if (!driver->api_trait_get(RDD::API_TRAIT_HONORS_PIPELINE_BARRIERS)) {
		for (uint32_t i = 0; i < draw_list.state.set_count; i++) {
			if (draw_list.state.sets[i].pipeline_expected_format == 0) {
				continue;
			}
			draw_graph.add_draw_list_uniform_set_prepare_for_use(draw_list.state.pipeline_shader_driver_id, draw_list.state.sets[i].uniform_set_driver_id, i);
		}
	}
	for (uint32_t i = 0; i < draw_list.state.set_count; i++) {
		if (draw_list.state.sets[i].pipeline_expected_format == 0) {
			continue;
		}
		if (!draw_list.state.sets[i].bound) {
			draw_graph.add_draw_list_bind_uniform_set(draw_list.state.pipeline_shader_driver_id, draw_list.state.sets[i].uniform_set_driver_id, i);
			UniformSet *uniform_set = uniform_set_owner.get_or_null(draw_list.state.sets[i].uniform_set);
			ERR_FAIL_NULL_V(uniform_set, false);
			_uniform_set_update_shared(uniform_set);
			_uniform_set_update_clears(uniform_set);
			_draw_list_track_uniform_set(i, uniform_set);
			draw_list.state.sets[i].bound = true;
		}
	}
	return true;
}

void RenderingDevice::draw_list_draw_mesh_tasks(DrawListID p_list, uint32_t p_x, uint32_t p_y, uint32_t p_z) {
	ERR_RENDER_THREAD_GUARD();
	if (p_x == 0 || p_y == 0 || p_z == 0) {
		return;
	}
	if (!_draw_list_prepare_mesh_tasks()) {
		return;
	}
	draw_graph.add_draw_list_draw_mesh_tasks(p_x, p_y, p_z);
	draw_list.state.draw_count++;
}

void RenderingDevice::draw_list_draw_mesh_tasks_indirect(DrawListID p_list, RID p_buffer, uint32_t p_offset, uint32_t p_draw_count, uint32_t p_stride) {
	ERR_RENDER_THREAD_GUARD();
	Buffer *buffer = storage_buffer_owner.get_or_null(p_buffer);
	ERR_FAIL_NULL(buffer);
	ERR_FAIL_COND_MSG(!buffer->usage.has_flag(RDD::BUFFER_USAGE_INDIRECT_BIT), "Buffer provided was not created to do indirect dispatch.");
	const uint32_t stride = p_stride ? p_stride : 12u;
	ERR_FAIL_COND_MSG(p_draw_count == 0 || uint64_t(p_offset) + uint64_t(p_draw_count - 1) * stride + 12 > buffer->size, "The indirect records run past the end of the buffer.");
	if (!_draw_list_prepare_mesh_tasks()) {
		return;
	}
	draw_graph.add_draw_list_draw_mesh_tasks_indirect(buffer->driver_id, p_offset, p_draw_count, stride);
	draw_list.state.draw_count++;
	if (buffer->draw_tracker != nullptr) {
		draw_graph.add_draw_list_usage(buffer->draw_tracker, RDG::RESOURCE_USAGE_INDIRECT_BUFFER_READ);
	}
	_check_transfer_worker_buffer(buffer);
}

void RenderingDevice::draw_list_set_viewport(DrawListID p_list, const Rect2 &p_rect) {
	ERR_FAIL_COND(!draw_list.active);

	if (p_rect.get_area() == 0) {
		return;
	}

	draw_list.viewport = p_rect;
	draw_graph.add_draw_list_set_viewport(p_rect);
}

void RenderingDevice::draw_list_enable_scissor(DrawListID p_list, const Rect2 &p_rect) {
	ERR_RENDER_THREAD_GUARD();

	ERR_FAIL_COND(!draw_list.active);

	Rect2i rect = p_rect;
	rect.position += draw_list.viewport.position;

	rect = draw_list.viewport.intersection(rect);

	if (rect.get_area() == 0) {
		return;
	}

	draw_graph.add_draw_list_set_scissor(rect);
}

void RenderingDevice::draw_list_disable_scissor(DrawListID p_list) {
	ERR_RENDER_THREAD_GUARD();

	ERR_FAIL_COND(!draw_list.active);

	draw_graph.add_draw_list_set_scissor(draw_list.viewport);
}

uint32_t RenderingDevice::draw_list_get_current_pass() {
	ERR_RENDER_THREAD_GUARD_V(0);

	return draw_list_current_subpass;
}

RenderingDevice::DrawListID RenderingDevice::draw_list_switch_to_next_pass() {
	ERR_RENDER_THREAD_GUARD_V(INVALID_ID);

	ERR_FAIL_COND_V(!draw_list.active, INVALID_FORMAT_ID);
	ERR_FAIL_COND_V(draw_list_current_subpass >= draw_list_subpass_count - 1, INVALID_FORMAT_ID);

	draw_list_current_subpass++;

	Rect2i viewport;
	_draw_list_end(&viewport);

	draw_graph.add_draw_list_next_subpass(RDD::COMMAND_BUFFER_TYPE_PRIMARY);

	_draw_list_start(viewport);

	return int64_t(ID_TYPE_DRAW_LIST) << ID_BASE_SHIFT;
}

#ifndef DISABLE_DEPRECATED
Error RenderingDevice::draw_list_switch_to_next_pass_split(uint32_t p_splits, DrawListID *r_split_ids) {
	ERR_FAIL_V_MSG(ERR_UNAVAILABLE, "Deprecated. Split draw lists are used automatically by RenderingDevice.");
}
#endif

void RenderingDevice::_draw_list_start(const Rect2i &p_viewport) {
	draw_list.viewport = p_viewport;
	draw_list.active = true;
}

void RenderingDevice::_draw_list_end(Rect2i *r_last_viewport) {
	if (r_last_viewport) {
		*r_last_viewport = draw_list.viewport;
	}

	draw_list = DrawList();
}

void RenderingDevice::draw_list_end() {
	ERR_RENDER_THREAD_GUARD();

	ERR_FAIL_COND_MSG(!draw_list.active, "Immediate draw list is already inactive.");

	draw_graph.add_draw_list_end();

	_draw_list_end();

	for (uint32_t i = 0; i < draw_list_bound_textures.size(); i++) {
		Texture *texture = texture_owner.get_or_null(draw_list_bound_textures[i]);
		ERR_CONTINUE(!texture); // Wtf.
		if (texture->usage_flags & TEXTURE_USAGE_COLOR_ATTACHMENT_BIT) {
			texture->bound = false;
		}
		if (texture->usage_flags & TEXTURE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT) {
			texture->bound = false;
		}
		if (texture->usage_flags & TEXTURE_USAGE_DEPTH_RESOLVE_ATTACHMENT_BIT) {
			texture->bound = false;
		}
	}

	draw_list_bound_textures.clear();
}

/***************************/
/**** RAYTRACING LISTS ****/
/**************************/

RenderingDevice::RaytracingListID RenderingDevice::raytracing_list_begin() {
	ERR_RENDER_THREAD_GUARD_V(INVALID_ID);

	ERR_FAIL_COND_V_MSG(!has_feature(SUPPORTS_RAYTRACING_PIPELINE), INVALID_ID, "The current rendering device has no raytracing pipeline support.");

	ERR_FAIL_COND_V_MSG(draw_list.active, INVALID_ID, "Only one draw/raytracing list can be active at the same time.");
	ERR_FAIL_COND_V_MSG(compute_list.active, INVALID_ID, "Only one compute/raytracing list can be active at the same time.");
	ERR_FAIL_COND_V_MSG(raytracing_list.active, INVALID_ID, "Only one raytracing list can be active at the same time.");

	raytracing_list.active = true;

	draw_graph.add_raytracing_list_begin();

	return ID_TYPE_RAYTRACING_LIST;
}

void RenderingDevice::raytracing_list_bind_raytracing_pipeline(RaytracingListID p_list, RID p_raytracing_pipeline) {
	ERR_RENDER_THREAD_GUARD();

	ERR_FAIL_COND(p_list != ID_TYPE_RAYTRACING_LIST);
	ERR_FAIL_COND(!raytracing_list.active);

	RaytracingPipeline *pipeline = raytracing_pipeline_owner.get_or_null(p_raytracing_pipeline);
	ERR_FAIL_NULL(pipeline);

	if (p_raytracing_pipeline == raytracing_list.state.pipeline) {
		return; // Redundant state, return.
	}

	_check_transfer_worker_buffer(&pipeline->sbt_buffer);

	raytracing_list.state.pipeline = p_raytracing_pipeline;
	raytracing_list.state.pipeline_driver_id = pipeline->driver_id;
	raytracing_list.state.sbt_buffer = pipeline->sbt_buffer.driver_id;
	raytracing_list.state.raygen_shader_count = pipeline->raygen_shader_count;
	raytracing_list.state.miss_shader_count = pipeline->miss_shader_count;

	draw_graph.add_raytracing_list_bind_pipeline(pipeline->driver_id);

	if (raytracing_list.state.layout_defining_shader != pipeline->layout_defining_shader) {
		// Shader changed, so descriptor sets may become incompatible.

		uint32_t pcount = pipeline->set_formats.size(); // Formats count in this pipeline.
		raytracing_list.state.set_count = MAX(raytracing_list.state.set_count, pcount);
		const uint32_t *pformats = pipeline->set_formats.ptr(); // Pipeline set formats.

		uint32_t first_invalid_set = UINT32_MAX; // All valid by default.
		switch (driver->api_trait_get(RDD::API_TRAIT_SHADER_CHANGE_INVALIDATION)) {
			case RDD::SHADER_CHANGE_INVALIDATION_ALL_BOUND_UNIFORM_SETS: {
				first_invalid_set = 0;
			} break;
			case RDD::SHADER_CHANGE_INVALIDATION_INCOMPATIBLE_SETS_PLUS_CASCADE: {
				for (uint32_t i = 0; i < pcount; i++) {
					if (raytracing_list.state.sets[i].pipeline_expected_format != pformats[i]) {
						first_invalid_set = i;
						break;
					}
				}
			} break;
			case RDD::SHADER_CHANGE_INVALIDATION_ALL_OR_NONE_ACCORDING_TO_LAYOUT_HASH: {
				if (raytracing_list.state.layout_defining_shader_layout_hash != pipeline->layout_defining_shader_layout_hash) {
					first_invalid_set = 0;
				}
			} break;
		}

		for (uint32_t i = 0; i < pcount; i++) {
			raytracing_list.state.sets[i].bound = raytracing_list.state.sets[i].bound && i < first_invalid_set;
			raytracing_list.state.sets[i].pipeline_expected_format = pformats[i];
		}

		for (uint32_t i = pcount; i < raytracing_list.state.set_count; i++) {
			// Unbind the ones above (not used) if exist.
			raytracing_list.state.sets[i].bound = false;
		}

		raytracing_list.state.set_count = pcount; // Update set count.

		if (pipeline->push_constant_size) {
#ifdef DEBUG_ENABLED
			raytracing_list.validation.pipeline_push_constant_supplied = false;
#endif
		}

		raytracing_list.state.layout_defining_shader = pipeline->layout_defining_shader;
		raytracing_list.state.layout_defining_shader_driver_id = pipeline->layout_defining_shader_driver_id;
		raytracing_list.state.layout_defining_shader_layout_hash = pipeline->layout_defining_shader_layout_hash;
	}

#ifdef DEBUG_ENABLED
	// Update raytracing pass pipeline info.
	raytracing_list.validation.pipeline_active = true;
	raytracing_list.validation.pipeline_push_constant_size = pipeline->push_constant_size;
#endif
}

void RenderingDevice::raytracing_list_bind_uniform_set(RaytracingListID p_list, RID p_uniform_set, uint32_t p_index) {
	ERR_RENDER_THREAD_GUARD();

	ERR_FAIL_COND(p_list != ID_TYPE_RAYTRACING_LIST);
	ERR_FAIL_COND(!raytracing_list.active);

#ifdef DEBUG_ENABLED
	ERR_FAIL_COND_MSG(p_index >= driver->limit_get(LIMIT_MAX_BOUND_UNIFORM_SETS) || p_index >= MAX_UNIFORM_SETS,
			"Attempting to bind a descriptor set (" + itos(p_index) + ") greater than what the hardware supports (" + itos(driver->limit_get(LIMIT_MAX_BOUND_UNIFORM_SETS)) + ").");
#endif

	UniformSet *uniform_set = uniform_set_owner.get_or_null(p_uniform_set);
	ERR_FAIL_NULL(uniform_set);

#ifdef DEBUG_ENABLED
	// Validate the acceleration structures.
	for (RID acceleration_structure_id : uniform_set->acceleration_structures) {
		AccelerationStructure *acceleration_structure = acceleration_structure_owner.get_or_null(acceleration_structure_id);
		ERR_FAIL_NULL(acceleration_structure);
		ERR_FAIL_COND_MSG(acceleration_structure->invalidated, "Acceleration structure either has not been built yet, or has been invalidated by an operation and needs to be rebuilt.");
	}
#endif

	if (p_index > raytracing_list.state.set_count) {
		raytracing_list.state.set_count = p_index;
	}

	raytracing_list.state.sets[p_index].uniform_set_driver_id = uniform_set->driver_id; // Update set pointer.
	raytracing_list.state.sets[p_index].bound = false; // Needs rebind.
	raytracing_list.state.sets[p_index].uniform_set_format = uniform_set->format;
	raytracing_list.state.sets[p_index].uniform_set = p_uniform_set;
}

void RenderingDevice::raytracing_list_set_push_constant(RaytracingListID p_list, const void *p_data, uint32_t p_data_size) {
	ERR_RENDER_THREAD_GUARD();

	ERR_FAIL_COND(p_list != ID_TYPE_RAYTRACING_LIST);
	ERR_FAIL_COND(!raytracing_list.active);

	ERR_FAIL_COND_MSG(p_data_size > MAX_PUSH_CONSTANT_SIZE, "Push constants can't be bigger than 128 bytes to maintain compatibility.");

#ifdef DEBUG_ENABLED
	ERR_FAIL_COND_MSG(p_data_size != raytracing_list.validation.pipeline_push_constant_size,
			"This raytracing pipeline requires (" + itos(raytracing_list.validation.pipeline_push_constant_size) + ") bytes of push constant data, supplied: (" + itos(p_data_size) + ")");
#endif

	draw_graph.add_raytracing_list_set_push_constant(raytracing_list.state.layout_defining_shader_driver_id, p_data, p_data_size);

	// Store it in the state in case we need to restart the raytracing list.
	memcpy(raytracing_list.state.push_constant_data, p_data, p_data_size);
	raytracing_list.state.push_constant_size = p_data_size;

#ifdef DEBUG_ENABLED
	raytracing_list.validation.pipeline_push_constant_supplied = true;
#endif
}

void RenderingDevice::raytracing_list_trace_rays(RaytracingListID p_list, uint32_t p_raygen_shader_index, RID p_hit_sbt, uint32_t p_width, uint32_t p_height, uint32_t p_depth) {
	ERR_RENDER_THREAD_GUARD();

	ERR_FAIL_COND(p_list != ID_TYPE_RAYTRACING_LIST);
	ERR_FAIL_COND(!raytracing_list.active);

#ifdef DEBUG_ENABLED
	ERR_FAIL_NULL_MSG(shader_owner.get_or_null(raytracing_list.state.layout_defining_shader), "No shader was set before attempting to trace rays.");
	ERR_FAIL_NULL_MSG(raytracing_pipeline_owner.get_or_null(raytracing_list.state.pipeline), "No raytracing pipeline was set before attempting to trace rays.");
#endif

#ifdef DEBUG_ENABLED

	ERR_FAIL_COND_MSG(!raytracing_list.validation.pipeline_active, "No raytracing pipeline was set before attempting to draw.");

	if (raytracing_list.validation.pipeline_push_constant_size > 0) {
		// Using push constants, check that they were supplied.
		ERR_FAIL_COND_MSG(!raytracing_list.validation.pipeline_push_constant_supplied,
				"The shader in this pipeline requires a push constant to be set before drawing, but it's not present.");
	}

#endif

#ifdef DEBUG_ENABLED
	for (uint32_t i = 0; i < raytracing_list.state.set_count; i++) {
		if (raytracing_list.state.sets[i].pipeline_expected_format == 0) {
			// Nothing expected by this pipeline.
			continue;
		}

		if (raytracing_list.state.sets[i].pipeline_expected_format != raytracing_list.state.sets[i].uniform_set_format) {
			if (raytracing_list.state.sets[i].uniform_set_format == 0) {
				ERR_FAIL_MSG("Uniforms were never supplied for set (" + itos(i) + ") at the time of drawing, which are required by the pipeline.");
			} else if (uniform_set_owner.owns(raytracing_list.state.sets[i].uniform_set)) {
				UniformSet *us = uniform_set_owner.get_or_null(raytracing_list.state.sets[i].uniform_set);
				ERR_FAIL_MSG("Uniforms supplied for set (" + itos(i) + "):\n" + _shader_uniform_debug(us->shader_id, us->shader_set) + "\nare not the same format as required by the pipeline shader. Pipeline shader requires the following bindings:\n" + _shader_uniform_debug(raytracing_list.state.layout_defining_shader));
			} else {
				ERR_FAIL_MSG("Uniforms supplied for set (" + itos(i) + ", which was just freed) are not the same format as required by the pipeline shader. Pipeline shader requires the following bindings:\n" + _shader_uniform_debug(raytracing_list.state.layout_defining_shader));
			}
		}
	}
#endif

	// Prepare descriptor sets if the API doesn't use pipeline barriers.
	if (!driver->api_trait_get(RDD::API_TRAIT_HONORS_PIPELINE_BARRIERS)) {
		for (uint32_t i = 0; i < raytracing_list.state.set_count; i++) {
			if (raytracing_list.state.sets[i].pipeline_expected_format == 0) {
				// Nothing expected by this pipeline.
				continue;
			}

			draw_graph.add_raytracing_list_uniform_set_prepare_for_use(raytracing_list.state.layout_defining_shader_driver_id, raytracing_list.state.sets[i].uniform_set_driver_id, i);
		}
	}

	// Bind descriptor sets.
	for (uint32_t i = 0; i < raytracing_list.state.set_count; i++) {
		if (raytracing_list.state.sets[i].pipeline_expected_format == 0) {
			continue; // Nothing expected by this pipeline.
		}
		if (!raytracing_list.state.sets[i].bound) {
			// All good, see if this requires re-binding.
			draw_graph.add_raytracing_list_bind_uniform_set(raytracing_list.state.layout_defining_shader_driver_id, raytracing_list.state.sets[i].uniform_set_driver_id, i);

			UniformSet *uniform_set = uniform_set_owner.get_or_null(raytracing_list.state.sets[i].uniform_set);
			_uniform_set_update_shared(uniform_set);
			// Before the trace: a texture it is the first to write would otherwise be cleared by the next pass that reads it.
			_uniform_set_update_clears(uniform_set);

			draw_graph.add_raytracing_list_usages(uniform_set->draw_trackers, uniform_set->draw_trackers_usage);

			raytracing_list.state.sets[i].bound = true;
		}
	}

	uint32_t shader_group_handle_size = driver->api_trait_get(RDD::API_TRAIT_SHADER_GROUP_HANDLE_SIZE);
	uint32_t shader_group_handle_alignment = driver->api_trait_get(RDD::API_TRAIT_SHADER_GROUP_HANDLE_ALIGNMENT);
	uint32_t shader_group_base_alignment = driver->api_trait_get(RDD::API_TRAIT_SHADER_GROUP_BASE_ALIGNMENT);

	uint32_t shader_group_stride = STEPIFY(shader_group_handle_size, shader_group_handle_alignment);
	uint32_t raygen_shader_group_stride = STEPIFY(shader_group_stride, shader_group_base_alignment);

	ERR_FAIL_COND(p_raygen_shader_index >= raytracing_list.state.raygen_shader_count);

	RDD::ShaderBindingTable raygen_sbt;
	raygen_sbt.buffer = raytracing_list.state.sbt_buffer;
	raygen_sbt.offset = p_raygen_shader_index * raygen_shader_group_stride;
	raygen_sbt.stride = raygen_shader_group_stride;
	raygen_sbt.size = raygen_shader_group_stride;

	RDD::ShaderBindingTable miss_sbt;
	miss_sbt.buffer = raytracing_list.state.sbt_buffer;
	miss_sbt.offset = STEPIFY(raytracing_list.state.raygen_shader_count * raygen_shader_group_stride, shader_group_base_alignment);
	miss_sbt.stride = shader_group_stride;
	miss_sbt.size = raytracing_list.state.miss_shader_count * shader_group_stride;

	HitShaderBindingTable *hit_sbt = hit_sbt_owner.get_or_null(p_hit_sbt);
	ERR_FAIL_NULL(hit_sbt);
	ERR_FAIL_COND(hit_sbt->raytracing_pipeline != raytracing_list.state.pipeline_driver_id);

	RDD::ShaderBindingTable rdd_hit_sbt;
	RDD::ShaderBindingTable rdd_callable_sbt;
	Error err = _hit_sbt_buffer_update(hit_sbt, p_hit_sbt, rdd_hit_sbt, rdd_callable_sbt);
	ERR_FAIL_COND(err != OK);

	if (hit_sbt->draw_tracker != nullptr) {
		draw_graph.add_raytracing_list_usage(hit_sbt->draw_tracker, RDG::RESOURCE_USAGE_STORAGE_BUFFER_READ);
	}
	if (rdd_callable_sbt.buffer && hit_sbt->callable_buffer.draw_tracker != nullptr) {
		draw_graph.add_raytracing_list_usage(hit_sbt->callable_buffer.draw_tracker, RDG::RESOURCE_USAGE_STORAGE_BUFFER_READ);
	}

	draw_graph.add_raytracing_list_trace_rays(raygen_sbt, miss_sbt, rdd_hit_sbt, rdd_callable_sbt, p_width, p_height, p_depth);
	raytracing_list.state.trace_count++;
}

void RenderingDevice::raytracing_list_end() {
	ERR_RENDER_THREAD_GUARD();

	ERR_FAIL_COND(!raytracing_list.active);

	draw_graph.add_raytracing_list_end();

	raytracing_list = RaytracingList();
}

/***********************/
/**** COMPUTE LISTS ****/
/***********************/

RenderingDevice::ComputeListID RenderingDevice::compute_list_begin() {
	ERR_RENDER_THREAD_GUARD_V(INVALID_ID);

	ERR_FAIL_COND_V_MSG(compute_list.active, INVALID_ID, "Only one compute list can be active at the same time.");
	ERR_FAIL_COND_V_MSG(raytracing_list.active, INVALID_ID, "Only one raytracing list can be active at the same time.");

	compute_list.active = true;

	draw_graph.add_compute_list_begin();

	return ID_TYPE_COMPUTE_LIST;
}

void RenderingDevice::mark_frame_tail() {
	ERR_RENDER_THREAD_GUARD();
	draw_graph.mark_frame_tail();
}

void RenderingDevice::compute_list_set_debug_name(ComputeListID p_list, const String &p_name) {
	ERR_RENDER_THREAD_GUARD();
	if (draw_graph.wants_list_names()) {
		draw_graph.name_compute_list(p_name);
	}
}

void RenderingDevice::compute_list_bind_compute_pipeline(ComputeListID p_list, RID p_compute_pipeline) {
	ERR_RENDER_THREAD_GUARD();

	ERR_FAIL_COND(p_list != ID_TYPE_COMPUTE_LIST);
	ERR_FAIL_COND(!compute_list.active);

	const ComputePipeline *pipeline = compute_pipeline_owner.get_or_null(p_compute_pipeline);
	ERR_FAIL_NULL(pipeline);

	if (p_compute_pipeline == compute_list.state.pipeline) {
		return; // Redundant state, return.
	}

	compute_list.state.pipeline = p_compute_pipeline;

	draw_graph.add_compute_list_bind_pipeline(pipeline->driver_id);
	if (draw_graph.wants_list_names()) {
		const Shader *shader = shader_owner.get_or_null(pipeline->shader);
		draw_graph.name_compute_list("Unlabelled compute (" + (shader && !shader->name.is_empty() ? shader->name : "shader " + itos(pipeline->shader.get_id())) + ")");
	}

	if (compute_list.state.pipeline_shader != pipeline->shader) {
		// Shader changed, so descriptor sets may become incompatible.

		uint32_t pcount = pipeline->set_formats.size(); // Formats count in this pipeline.
		compute_list.state.set_count = MAX(compute_list.state.set_count, pcount);
		const uint32_t *pformats = pipeline->set_formats.ptr(); // Pipeline set formats.

		uint32_t first_invalid_set = UINT32_MAX; // All valid by default.
		switch (driver->api_trait_get(RDD::API_TRAIT_SHADER_CHANGE_INVALIDATION)) {
			case RDD::SHADER_CHANGE_INVALIDATION_ALL_BOUND_UNIFORM_SETS: {
				first_invalid_set = 0;
			} break;
			case RDD::SHADER_CHANGE_INVALIDATION_INCOMPATIBLE_SETS_PLUS_CASCADE: {
				for (uint32_t i = 0; i < pcount; i++) {
					if (compute_list.state.sets[i].pipeline_expected_format != pformats[i]) {
						first_invalid_set = i;
						break;
					}
				}
			} break;
			case RDD::SHADER_CHANGE_INVALIDATION_ALL_OR_NONE_ACCORDING_TO_LAYOUT_HASH: {
				if (compute_list.state.pipeline_shader_layout_hash != pipeline->shader_layout_hash) {
					first_invalid_set = 0;
				}
			} break;
		}

		for (uint32_t i = 0; i < pcount; i++) {
			compute_list.state.sets[i].bound = compute_list.state.sets[i].bound && i < first_invalid_set;
			compute_list.state.sets[i].pipeline_expected_format = pformats[i];
		}

		for (uint32_t i = pcount; i < compute_list.state.set_count; i++) {
			// Unbind the ones above (not used) if exist.
			compute_list.state.sets[i].bound = false;
		}

		compute_list.state.set_count = pcount; // Update set count.

		if (pipeline->push_constant_size) {
#ifdef DEBUG_ENABLED
			compute_list.validation.pipeline_push_constant_supplied = false;
#endif
		}

		compute_list.state.pipeline_shader = pipeline->shader;
		compute_list.state.pipeline_shader_driver_id = pipeline->shader_driver_id;
		compute_list.state.pipeline_shader_layout_hash = pipeline->shader_layout_hash;
		compute_list.state.local_group_size[0] = pipeline->local_group_size[0];
		compute_list.state.local_group_size[1] = pipeline->local_group_size[1];
		compute_list.state.local_group_size[2] = pipeline->local_group_size[2];
	}

#ifdef DEBUG_ENABLED
	// Update compute pass pipeline info.
	compute_list.validation.pipeline_active = true;
	compute_list.validation.pipeline_push_constant_size = pipeline->push_constant_size;
#endif
}

void RenderingDevice::compute_list_bind_uniform_set(ComputeListID p_list, RID p_uniform_set, uint32_t p_index) {
	ERR_RENDER_THREAD_GUARD();

	ERR_FAIL_COND(p_list != ID_TYPE_COMPUTE_LIST);
	ERR_FAIL_COND(!compute_list.active);

#ifdef DEBUG_ENABLED
	ERR_FAIL_COND_MSG(p_index >= driver->limit_get(LIMIT_MAX_BOUND_UNIFORM_SETS) || p_index >= MAX_UNIFORM_SETS,
			"Attempting to bind a descriptor set (" + itos(p_index) + ") greater than what the hardware supports (" + itos(driver->limit_get(LIMIT_MAX_BOUND_UNIFORM_SETS)) + ").");
#endif

	UniformSet *uniform_set = uniform_set_owner.get_or_null(p_uniform_set);
	ERR_FAIL_NULL(uniform_set);

	if (p_index > compute_list.state.set_count) {
		compute_list.state.set_count = p_index;
	}

	compute_list.state.sets[p_index].uniform_set_driver_id = uniform_set->driver_id; // Update set pointer.
	compute_list.state.sets[p_index].bound = false; // Needs rebind.
	compute_list.state.sets[p_index].uniform_set_format = uniform_set->format;
	compute_list.state.sets[p_index].uniform_set = p_uniform_set;

#if 0
	{ // Validate that textures bound are not attached as framebuffer bindings.
		uint32_t attachable_count = uniform_set->attachable_textures.size();
		const RID *attachable_ptr = uniform_set->attachable_textures.ptr();
		uint32_t bound_count = draw_list_bound_textures.size();
		const RID *bound_ptr = draw_list_bound_textures.ptr();
		for (uint32_t i = 0; i < attachable_count; i++) {
			for (uint32_t j = 0; j < bound_count; j++) {
				ERR_FAIL_COND_MSG(attachable_ptr[i] == bound_ptr[j],
						"Attempted to use the same texture in framebuffer attachment and a uniform set, this is not allowed.");
			}
		}
	}
#endif
}

void RenderingDevice::compute_list_set_push_constant(ComputeListID p_list, const void *p_data, uint32_t p_data_size) {
	ERR_RENDER_THREAD_GUARD();

	ERR_FAIL_COND(p_list != ID_TYPE_COMPUTE_LIST);
	ERR_FAIL_COND(!compute_list.active);
	ERR_FAIL_COND_MSG(p_data_size > MAX_PUSH_CONSTANT_SIZE, "Push constants can't be bigger than 128 bytes to maintain compatibility.");

#ifdef DEBUG_ENABLED
	ERR_FAIL_COND_MSG(p_data_size != compute_list.validation.pipeline_push_constant_size,
			"This compute pipeline requires (" + itos(compute_list.validation.pipeline_push_constant_size) + ") bytes of push constant data, supplied: (" + itos(p_data_size) + ")");
#endif

	draw_graph.add_compute_list_set_push_constant(compute_list.state.pipeline_shader_driver_id, p_data, p_data_size);

	// Store it in the state in case we need to restart the compute list.
	memcpy(compute_list.state.push_constant_data, p_data, p_data_size);
	compute_list.state.push_constant_size = p_data_size;

#ifdef DEBUG_ENABLED
	compute_list.validation.pipeline_push_constant_supplied = true;
#endif
}

void RenderingDevice::compute_list_dispatch(ComputeListID p_list, uint32_t p_x_groups, uint32_t p_y_groups, uint32_t p_z_groups) {
	ERR_RENDER_THREAD_GUARD();

	ERR_FAIL_COND(p_list != ID_TYPE_COMPUTE_LIST);
	ERR_FAIL_COND(!compute_list.active);

#ifdef DEBUG_ENABLED
	ERR_FAIL_COND_MSG(p_x_groups == 0, "Dispatch amount of X compute groups (" + itos(p_x_groups) + ") is zero.");
	ERR_FAIL_COND_MSG(p_z_groups == 0, "Dispatch amount of Z compute groups (" + itos(p_z_groups) + ") is zero.");
	ERR_FAIL_COND_MSG(p_y_groups == 0, "Dispatch amount of Y compute groups (" + itos(p_y_groups) + ") is zero.");
	ERR_FAIL_COND_MSG(p_x_groups > driver->limit_get(LIMIT_MAX_COMPUTE_WORKGROUP_COUNT_X),
			"Dispatch amount of X compute groups (" + itos(p_x_groups) + ") is larger than device limit (" + itos(driver->limit_get(LIMIT_MAX_COMPUTE_WORKGROUP_COUNT_X)) + ")");
	ERR_FAIL_COND_MSG(p_y_groups > driver->limit_get(LIMIT_MAX_COMPUTE_WORKGROUP_COUNT_Y),
			"Dispatch amount of Y compute groups (" + itos(p_y_groups) + ") is larger than device limit (" + itos(driver->limit_get(LIMIT_MAX_COMPUTE_WORKGROUP_COUNT_Y)) + ")");
	ERR_FAIL_COND_MSG(p_z_groups > driver->limit_get(LIMIT_MAX_COMPUTE_WORKGROUP_COUNT_Z),
			"Dispatch amount of Z compute groups (" + itos(p_z_groups) + ") is larger than device limit (" + itos(driver->limit_get(LIMIT_MAX_COMPUTE_WORKGROUP_COUNT_Z)) + ")");
#endif

#ifdef DEBUG_ENABLED

	ERR_FAIL_COND_MSG(!compute_list.validation.pipeline_active, "No compute pipeline was set before attempting to draw.");

	if (compute_list.validation.pipeline_push_constant_size > 0) {
		// Using push constants, check that they were supplied.
		ERR_FAIL_COND_MSG(!compute_list.validation.pipeline_push_constant_supplied,
				"The shader in this pipeline requires a push constant to be set before drawing, but it's not present.");
	}

#endif

#ifdef DEBUG_ENABLED
	for (uint32_t i = 0; i < compute_list.state.set_count; i++) {
		if (compute_list.state.sets[i].pipeline_expected_format == 0) {
			// Nothing expected by this pipeline.
			continue;
		}

		if (compute_list.state.sets[i].pipeline_expected_format != compute_list.state.sets[i].uniform_set_format) {
			if (compute_list.state.sets[i].uniform_set_format == 0) {
				ERR_FAIL_MSG("Uniforms were never supplied for set (" + itos(i) + ") at the time of drawing, which are required by the pipeline.");
			} else if (uniform_set_owner.owns(compute_list.state.sets[i].uniform_set)) {
				UniformSet *us = uniform_set_owner.get_or_null(compute_list.state.sets[i].uniform_set);
				ERR_FAIL_MSG("Uniforms supplied for set (" + itos(i) + "):\n" + _shader_uniform_debug(us->shader_id, us->shader_set) + "\nare not the same format as required by the pipeline shader. Pipeline shader requires the following bindings:\n" + _shader_uniform_debug(compute_list.state.pipeline_shader));
			} else {
				ERR_FAIL_MSG("Uniforms supplied for set (" + itos(i) + ", which was just freed) are not the same format as required by the pipeline shader. Pipeline shader requires the following bindings:\n" + _shader_uniform_debug(compute_list.state.pipeline_shader));
			}
		}
	}
#endif
	thread_local LocalVector<RDD::UniformSetID> valid_descriptor_ids;
	valid_descriptor_ids.clear();
	valid_descriptor_ids.resize(compute_list.state.set_count);

	uint32_t valid_set_count = 0;
	uint32_t first_set_index = 0;
	uint32_t last_set_index = 0;
	bool found_first_set = false;

	for (uint32_t i = 0; i < compute_list.state.set_count; i++) {
		if (compute_list.state.sets[i].pipeline_expected_format == 0) {
			// Nothing expected by this pipeline.
			continue;
		}

		if (!compute_list.state.sets[i].bound && !found_first_set) {
			first_set_index = i;
			found_first_set = true;
		}
		// Prepare descriptor sets if the API doesn't use pipeline barriers.
		if (!driver->api_trait_get(RDD::API_TRAIT_HONORS_PIPELINE_BARRIERS)) {
			draw_graph.add_compute_list_uniform_set_prepare_for_use(compute_list.state.pipeline_shader_driver_id, compute_list.state.sets[i].uniform_set_driver_id, i);
		}
	}

	// Bind descriptor sets.
	for (uint32_t i = first_set_index; i < compute_list.state.set_count; i++) {
		if (compute_list.state.sets[i].pipeline_expected_format == 0) {
			continue; // Nothing expected by this pipeline.
		}

		if (!compute_list.state.sets[i].bound) {
			// Descriptor set batching
			if (descriptor_set_batching) {
				// All good, see if this requires re-binding.
				if (valid_set_count > 0 && i - last_set_index > 1) {
					// If the descriptor sets are not contiguous, bind the previous ones and start a new batch.
					draw_graph.add_compute_list_bind_uniform_sets(compute_list.state.pipeline_shader_driver_id, valid_descriptor_ids, first_set_index, valid_set_count);

					first_set_index = i;
					valid_set_count = 1;
					valid_descriptor_ids[0] = compute_list.state.sets[i].uniform_set_driver_id;
				} else {
					// Otherwise, keep storing in the current batch.
					valid_descriptor_ids[valid_set_count] = compute_list.state.sets[i].uniform_set_driver_id;
					valid_set_count++;
				}

				last_set_index = i;
			} else {
				draw_graph.add_compute_list_bind_uniform_set(compute_list.state.pipeline_shader_driver_id, compute_list.state.sets[i].uniform_set_driver_id, i);
			}
			UniformSet *uniform_set = uniform_set_owner.get_or_null(compute_list.state.sets[i].uniform_set);
			_uniform_set_update_shared(uniform_set);
			_uniform_set_update_clears(uniform_set);

			draw_graph.add_compute_list_usages(uniform_set->draw_trackers, uniform_set->draw_trackers_usage);
			compute_list.state.sets[i].bound = true;
		}
	}

	// Bind the remaining batch.
	if (valid_set_count > 0) {
		draw_graph.add_compute_list_bind_uniform_sets(compute_list.state.pipeline_shader_driver_id, valid_descriptor_ids, first_set_index, valid_set_count);
	}
	draw_graph.add_compute_list_dispatch(p_x_groups, p_y_groups, p_z_groups);
	draw_graph.census_add_threads(uint64_t(p_x_groups) * p_y_groups * p_z_groups * compute_list.state.local_group_size[0] * compute_list.state.local_group_size[1] * compute_list.state.local_group_size[2]);
	compute_list.state.dispatch_count++;
}

void RenderingDevice::compute_list_dispatch_threads(ComputeListID p_list, uint32_t p_x_threads, uint32_t p_y_threads, uint32_t p_z_threads) {
	ERR_RENDER_THREAD_GUARD();

	ERR_FAIL_COND(p_list != ID_TYPE_COMPUTE_LIST);
	ERR_FAIL_COND(!compute_list.active);

#ifdef DEBUG_ENABLED
	ERR_FAIL_COND_MSG(p_x_threads == 0, "Dispatch amount of X compute threads (" + itos(p_x_threads) + ") is zero.");
	ERR_FAIL_COND_MSG(p_y_threads == 0, "Dispatch amount of Y compute threads (" + itos(p_y_threads) + ") is zero.");
	ERR_FAIL_COND_MSG(p_z_threads == 0, "Dispatch amount of Z compute threads (" + itos(p_z_threads) + ") is zero.");
#endif

#ifdef DEBUG_ENABLED

	ERR_FAIL_COND_MSG(!compute_list.validation.pipeline_active, "No compute pipeline was set before attempting to draw.");

	if (compute_list.validation.pipeline_push_constant_size > 0) {
		// Using push constants, check that they were supplied.
		ERR_FAIL_COND_MSG(!compute_list.validation.pipeline_push_constant_supplied,
				"The shader in this pipeline requires a push constant to be set before drawing, but it's not present.");
	}

#endif

	compute_list_dispatch(p_list, Math::division_round_up(p_x_threads, compute_list.state.local_group_size[0]), Math::division_round_up(p_y_threads, compute_list.state.local_group_size[1]), Math::division_round_up(p_z_threads, compute_list.state.local_group_size[2]));
}

void RenderingDevice::compute_list_dispatch_indirect(ComputeListID p_list, RID p_buffer, uint32_t p_offset) {
	ERR_RENDER_THREAD_GUARD();

	ERR_FAIL_COND(p_list != ID_TYPE_COMPUTE_LIST);
	ERR_FAIL_COND(!compute_list.active);

	Buffer *buffer = storage_buffer_owner.get_or_null(p_buffer);
	ERR_FAIL_NULL(buffer);

	ERR_FAIL_COND_MSG(!buffer->usage.has_flag(RDD::BUFFER_USAGE_INDIRECT_BIT), "Buffer provided was not created to do indirect dispatch.");

	ERR_FAIL_COND_MSG(p_offset + 12 > buffer->size, "Offset provided (+12) is past the end of buffer.");

#ifdef DEBUG_ENABLED

	ERR_FAIL_COND_MSG(!compute_list.validation.pipeline_active, "No compute pipeline was set before attempting to draw.");

	if (compute_list.validation.pipeline_push_constant_size > 0) {
		// Using push constants, check that they were supplied.
		ERR_FAIL_COND_MSG(!compute_list.validation.pipeline_push_constant_supplied,
				"The shader in this pipeline requires a push constant to be set before drawing, but it's not present.");
	}

#endif

#ifdef DEBUG_ENABLED
	for (uint32_t i = 0; i < compute_list.state.set_count; i++) {
		if (compute_list.state.sets[i].pipeline_expected_format == 0) {
			// Nothing expected by this pipeline.
			continue;
		}

		if (compute_list.state.sets[i].pipeline_expected_format != compute_list.state.sets[i].uniform_set_format) {
			if (compute_list.state.sets[i].uniform_set_format == 0) {
				ERR_FAIL_MSG("Uniforms were never supplied for set (" + itos(i) + ") at the time of drawing, which are required by the pipeline.");
			} else if (uniform_set_owner.owns(compute_list.state.sets[i].uniform_set)) {
				UniformSet *us = uniform_set_owner.get_or_null(compute_list.state.sets[i].uniform_set);
				ERR_FAIL_MSG("Uniforms supplied for set (" + itos(i) + "):\n" + _shader_uniform_debug(us->shader_id, us->shader_set) + "\nare not the same format as required by the pipeline shader. Pipeline shader requires the following bindings:\n" + _shader_uniform_debug(compute_list.state.pipeline_shader));
			} else {
				ERR_FAIL_MSG("Uniforms supplied for set (" + itos(i) + ", which was just freed) are not the same format as required by the pipeline shader. Pipeline shader requires the following bindings:\n" + _shader_uniform_debug(compute_list.state.pipeline_shader));
			}
		}
	}
#endif
	thread_local LocalVector<RDD::UniformSetID> valid_descriptor_ids;
	valid_descriptor_ids.clear();
	valid_descriptor_ids.resize(compute_list.state.set_count);

	uint32_t valid_set_count = 0;
	uint32_t first_set_index = 0;
	uint32_t last_set_index = 0;
	bool found_first_set = false;

	for (uint32_t i = 0; i < compute_list.state.set_count; i++) {
		if (compute_list.state.sets[i].pipeline_expected_format == 0) {
			// Nothing expected by this pipeline.
			continue;
		}

		if (!compute_list.state.sets[i].bound && !found_first_set) {
			first_set_index = i;
			found_first_set = true;
		}

		// Prepare descriptor sets if the API doesn't use pipeline barriers.
		if (!driver->api_trait_get(RDD::API_TRAIT_HONORS_PIPELINE_BARRIERS)) {
			draw_graph.add_compute_list_uniform_set_prepare_for_use(compute_list.state.pipeline_shader_driver_id, compute_list.state.sets[i].uniform_set_driver_id, i);
		}
	}

	// Bind descriptor sets.
	for (uint32_t i = first_set_index; i < compute_list.state.set_count; i++) {
		if (compute_list.state.sets[i].pipeline_expected_format == 0) {
			continue; // Nothing expected by this pipeline.
		}

		if (!compute_list.state.sets[i].bound) {
			// All good, see if this requires re-binding.
			if (valid_set_count > 0 && i - last_set_index > 1) {
				// If the descriptor sets are not contiguous, bind the previous ones and start a new batch.
				draw_graph.add_compute_list_bind_uniform_sets(compute_list.state.pipeline_shader_driver_id, valid_descriptor_ids, first_set_index, valid_set_count);

				first_set_index = i;
				valid_set_count = 1;
				valid_descriptor_ids[0] = compute_list.state.sets[i].uniform_set_driver_id;
			} else {
				// Otherwise, keep storing in the current batch.
				valid_descriptor_ids[valid_set_count] = compute_list.state.sets[i].uniform_set_driver_id;
				valid_set_count++;
			}

			last_set_index = i;

			UniformSet *uniform_set = uniform_set_owner.get_or_null(compute_list.state.sets[i].uniform_set);
			_uniform_set_update_shared(uniform_set);
			_uniform_set_update_clears(uniform_set);

			draw_graph.add_compute_list_usages(uniform_set->draw_trackers, uniform_set->draw_trackers_usage);
			compute_list.state.sets[i].bound = true;
		}
	}

	// Bind the remaining batch.
	if (valid_set_count > 0) {
		draw_graph.add_compute_list_bind_uniform_sets(compute_list.state.pipeline_shader_driver_id, valid_descriptor_ids, first_set_index, valid_set_count);
	}

	draw_graph.add_compute_list_dispatch_indirect(buffer->driver_id, p_offset);
	compute_list.state.dispatch_count++;

	if (buffer->draw_tracker != nullptr) {
		draw_graph.add_compute_list_usage(buffer->draw_tracker, RDG::RESOURCE_USAGE_INDIRECT_BUFFER_READ);
	}

	_check_transfer_worker_buffer(buffer);
}

void RenderingDevice::compute_list_add_buffer_usage(ComputeListID p_list, RID p_buffer, bool p_write) {
	ERR_RENDER_THREAD_GUARD();

	ERR_FAIL_COND(p_list != ID_TYPE_COMPUTE_LIST);
	ERR_FAIL_COND(!compute_list.active);

	Buffer *buffer = storage_buffer_owner.get_or_null(p_buffer);
	ERR_FAIL_NULL_MSG(buffer, "Only storage buffers can be declared.");

	if (p_write && _buffer_make_mutable(buffer, p_buffer)) {
		draw_graph.add_synchronization();
	}
	if (buffer->draw_tracker != nullptr && (p_write || !draw_graph.add_settled_read(buffer->draw_tracker, RDD::PIPELINE_STAGE_COMPUTE_SHADER_BIT, true))) {
		draw_graph.add_compute_list_usage(buffer->draw_tracker, p_write ? RDG::RESOURCE_USAGE_STORAGE_BUFFER_READ_WRITE : RDG::RESOURCE_USAGE_STORAGE_BUFFER_READ);
	}
	_check_transfer_worker_buffer(buffer);
}

void RenderingDevice::compute_list_add_barrier(ComputeListID p_list) {
	ERR_RENDER_THREAD_GUARD();

	compute_list_barrier_state = compute_list.state;
	compute_list_end();
	compute_list_begin();

	if (compute_list_barrier_state.pipeline.is_valid()) {
		compute_list_bind_compute_pipeline(p_list, compute_list_barrier_state.pipeline);
	}

	for (uint32_t i = 0; i < compute_list_barrier_state.set_count; i++) {
		if (compute_list_barrier_state.sets[i].uniform_set.is_valid()) {
			compute_list_bind_uniform_set(p_list, compute_list_barrier_state.sets[i].uniform_set, i);
		}
	}

	if (compute_list_barrier_state.push_constant_size > 0) {
		compute_list_set_push_constant(p_list, compute_list_barrier_state.push_constant_data, compute_list_barrier_state.push_constant_size);
	}
}

void RenderingDevice::compute_list_end() {
	ERR_RENDER_THREAD_GUARD();

	ERR_FAIL_COND(!compute_list.active);

	draw_graph.add_compute_list_end();

	compute_list = ComputeList();
}

#ifndef DISABLE_DEPRECATED
void RenderingDevice::barrier(BitField<BarrierMask> p_from, BitField<BarrierMask> p_to) {
	WARN_PRINT("Deprecated. Barriers are automatically inserted by RenderingDevice.");
}

void RenderingDevice::full_barrier() {
	WARN_PRINT("Deprecated. Barriers are automatically inserted by RenderingDevice.");
}
#endif

/*************************/
/**** TRANSFER WORKER ****/
/*************************/

static uint32_t _get_alignment_offset(uint32_t p_offset, uint32_t p_required_align) {
	uint32_t alignment_offset = (p_required_align > 0) ? (p_offset % p_required_align) : 0;
	if (alignment_offset != 0) {
		// If a particular alignment is required, add the offset as part of the required size.
		alignment_offset = p_required_align - alignment_offset;
	}

	return alignment_offset;
}

RenderingDevice::TransferWorker *RenderingDevice::_acquire_transfer_worker(uint32_t p_transfer_size, uint32_t p_required_align, uint32_t &r_staging_offset) {
	// Find the first worker that is not currently executing anything and has enough size for the transfer.
	// If no workers are available, we make a new one. If we're not allowed to make new ones, we wait until one of them is available.
	TransferWorker *transfer_worker = nullptr;
	uint32_t available_list_index = 0;
	bool transfer_worker_busy = true;
	bool transfer_worker_full = true;
	{
		MutexLock pool_lock(transfer_worker_pool_mutex);

		// If no workers are available and we've reached the max pool capacity, wait until one of them becomes available.
		bool transfer_worker_pool_full = transfer_worker_pool_size >= transfer_worker_pool_max_size;
		while (transfer_worker_pool_available_list.is_empty() && transfer_worker_pool_full) {
			transfer_worker_pool_condition.wait(pool_lock);
		}

		// Look at all available workers first.
		for (uint32_t i = 0; i < transfer_worker_pool_available_list.size(); i++) {
			uint32_t worker_index = transfer_worker_pool_available_list[i];
			TransferWorker *candidate_worker = transfer_worker_pool[worker_index];
			candidate_worker->thread_mutex.lock();

			// Figure out if the worker can fit the transfer.
			uint32_t alignment_offset = _get_alignment_offset(candidate_worker->staging_buffer_size_in_use, p_required_align);
			uint32_t required_size = candidate_worker->staging_buffer_size_in_use + p_transfer_size + alignment_offset;
			bool candidate_worker_busy = candidate_worker->submitted;
			bool candidate_worker_full = required_size > candidate_worker->staging_buffer_size_allocated;
			bool pick_candidate = false;
			if (!candidate_worker_busy && !candidate_worker_full) {
				// A worker that can fit the transfer and is not waiting for a previous execution is the best possible candidate.
				pick_candidate = true;
			} else if (!candidate_worker_busy) {
				// The worker can't fit the transfer but it's not currently doing anything.
				// We pick it as a possible candidate if the current one is busy.
				pick_candidate = transfer_worker_busy;
			} else if (!candidate_worker_full) {
				// The worker can fit the transfer but it's currently executing previous work.
				// We pick it as a possible candidate if the current one is both busy and full.
				pick_candidate = transfer_worker_busy && transfer_worker_full;
			} else if (transfer_worker == nullptr) {
				// The worker can't fit the transfer and it's currently executing work, so it's the worst candidate.
				// We only pick if no candidate has been picked yet.
				pick_candidate = true;
			}

			if (pick_candidate) {
				if (transfer_worker != nullptr) {
					// Release the lock for the worker that was picked previously.
					transfer_worker->thread_mutex.unlock();
				}

				// Keep the lock active for this worker.
				transfer_worker = candidate_worker;
				transfer_worker_busy = candidate_worker_busy;
				transfer_worker_full = candidate_worker_full;
				available_list_index = i;

				if (!transfer_worker_busy && !transfer_worker_full) {
					// Best possible candidate, stop searching early.
					break;
				}
			} else {
				// Release the lock for the candidate.
				candidate_worker->thread_mutex.unlock();
			}
		}

		if (transfer_worker != nullptr) {
			// A worker was picked, remove it from the available list.
			transfer_worker_pool_available_list.remove_at(available_list_index);
		} else {
			DEV_ASSERT(!transfer_worker_pool_full && "A transfer worker should never be created when the pool is full.");

			// No existing worker was picked, we create a new one.
			uint32_t transfer_worker_index = transfer_worker_pool_size;
			++transfer_worker_pool_size;

			transfer_worker = memnew(TransferWorker);
			transfer_worker->command_fence = driver->fence_create();
			transfer_worker->command_pool = driver->command_pool_create(transfer_queue_family, RDD::COMMAND_BUFFER_TYPE_PRIMARY);
			transfer_worker->command_buffer = driver->command_buffer_create(transfer_worker->command_pool);
			transfer_worker->index = transfer_worker_index;
			transfer_worker_pool[transfer_worker_index] = transfer_worker;
			transfer_worker_operation_used_by_draw[transfer_worker_index] = 0;
			transfer_worker->thread_mutex.lock();
		}
	}

	if (transfer_worker->submitted) {
		// Wait for the worker if the command buffer was submitted but it hasn't finished processing yet.
		_wait_for_transfer_worker(transfer_worker);
	}

	uint32_t alignment_offset = _get_alignment_offset(transfer_worker->staging_buffer_size_in_use, p_required_align);
	transfer_worker->max_transfer_size = MAX(transfer_worker->max_transfer_size, p_transfer_size);

	uint32_t required_size = transfer_worker->staging_buffer_size_in_use + p_transfer_size + alignment_offset;
	if (required_size > transfer_worker->staging_buffer_size_allocated) {
		// If there's not enough bytes to use on the staging buffer, we submit everything pending from the worker and wait for the work to be finished.
		if (transfer_worker->recording) {
			_end_transfer_worker(transfer_worker);
			_submit_transfer_worker(transfer_worker);
		}

		if (transfer_worker->submitted) {
			_wait_for_transfer_worker(transfer_worker);
		}

		alignment_offset = 0;

		// If the staging buffer can't fit the transfer, we recreate the buffer.
		const uint32_t expected_buffer_size_minimum = 16 * 1024;
		uint32_t expected_buffer_size = MAX(transfer_worker->max_transfer_size, expected_buffer_size_minimum);
		if (expected_buffer_size > transfer_worker->staging_buffer_size_allocated) {
			if (transfer_worker->staging_buffer.id != 0) {
				driver->buffer_free(transfer_worker->staging_buffer);
			}

			uint32_t new_staging_buffer_size = Math::next_power_of_2(expected_buffer_size);
			transfer_worker->staging_buffer_size_allocated = new_staging_buffer_size;
			transfer_worker->staging_buffer = driver->buffer_create(new_staging_buffer_size, RDD::BUFFER_USAGE_TRANSFER_FROM_BIT, RDD::MEMORY_ALLOCATION_TYPE_CPU, frames_drawn);
		}
	}

	// Add the alignment before storing the offset that will be returned.
	transfer_worker->staging_buffer_size_in_use += alignment_offset;

	// Store the offset to return and increment the current size.
	r_staging_offset = transfer_worker->staging_buffer_size_in_use;
	transfer_worker->staging_buffer_size_in_use += p_transfer_size;

	if (!transfer_worker->recording) {
		// Begin the command buffer if the worker wasn't recording yet.
		driver->command_buffer_begin(transfer_worker->command_buffer);
		transfer_worker->recording = true;
	}

	return transfer_worker;
}

void RenderingDevice::_release_transfer_worker(TransferWorker *p_transfer_worker) {
	p_transfer_worker->thread_mutex.unlock();

	transfer_worker_pool_mutex.lock();
	transfer_worker_pool_available_list.push_back(p_transfer_worker->index);
	transfer_worker_pool_mutex.unlock();
	transfer_worker_pool_condition.notify_one();
}

void RenderingDevice::_end_transfer_worker(TransferWorker *p_transfer_worker) {
	driver->command_buffer_end(p_transfer_worker->command_buffer);
	p_transfer_worker->recording = false;
}

void RenderingDevice::_submit_transfer_worker(TransferWorker *p_transfer_worker, VectorView<RDD::SemaphoreID> p_signal_semaphores) {
	driver->command_queue_execute_and_present(transfer_queue, {}, p_transfer_worker->command_buffer, p_signal_semaphores, p_transfer_worker->command_fence, {});

	for (uint32_t i = 0; i < p_signal_semaphores.size(); i++) {
		// Indicate the frame should wait on these semaphores before executing the main command buffer.
		frames[frame].semaphores_to_wait_on.push_back(p_signal_semaphores[i]);
	}

	p_transfer_worker->submitted = true;

	{
		MutexLock lock(p_transfer_worker->operations_mutex);
		p_transfer_worker->operations_submitted = p_transfer_worker->operations_counter;
	}
}

void RenderingDevice::_wait_for_transfer_worker(TransferWorker *p_transfer_worker, const char *p_reason) {
	const bool on_render_thread = Thread::get_caller_id() == render_thread_id;
	if (on_render_thread) {
		stall_gpu_wait_since_usec.set(OS::get_singleton()->get_ticks_usec());
	}
	SlowGpuWait gpu_wait(p_reason, p_transfer_worker->staging_buffer_size_in_use);
	driver->fence_wait(p_transfer_worker->command_fence);
	if (on_render_thread) {
		stall_gpu_wait_since_usec.set(0);
	}
	driver->command_pool_reset(p_transfer_worker->command_pool);
	p_transfer_worker->staging_buffer_size_in_use = 0;
	p_transfer_worker->submitted = false;

	{
		MutexLock lock(p_transfer_worker->operations_mutex);
		p_transfer_worker->operations_processed = p_transfer_worker->operations_submitted;
	}

	_flush_barriers_for_transfer_worker(p_transfer_worker);
}

void RenderingDevice::_flush_barriers_for_transfer_worker(TransferWorker *p_transfer_worker) {
	// Caller must have already acquired the mutex for the worker.
	if (!p_transfer_worker->texture_barriers.is_empty()) {
		MutexLock transfer_worker_lock(transfer_worker_pool_texture_barriers_mutex);
		for (uint32_t i = 0; i < p_transfer_worker->texture_barriers.size(); i++) {
			transfer_worker_pool_texture_barriers.push_back(p_transfer_worker->texture_barriers[i]);
		}

		p_transfer_worker->texture_barriers.clear();
	}
}

void RenderingDevice::_check_transfer_worker_operation(uint32_t p_transfer_worker_index, uint64_t p_transfer_worker_operation) {
	TransferWorker *transfer_worker = transfer_worker_pool[p_transfer_worker_index];
	MutexLock lock(transfer_worker->operations_mutex);
	uint64_t &dst_operation = transfer_worker_operation_used_by_draw[transfer_worker->index];
	dst_operation = MAX(dst_operation, p_transfer_worker_operation);
}

void RenderingDevice::_check_transfer_worker_buffer(Buffer *p_buffer) {
	if (p_buffer->transfer_worker_index >= 0) {
		_check_transfer_worker_operation(p_buffer->transfer_worker_index, p_buffer->transfer_worker_operation);
		p_buffer->transfer_worker_index = -1;
	}
}

void RenderingDevice::_check_transfer_worker_texture(Texture *p_texture) {
	if (p_texture->transfer_worker_index >= 0) {
		_check_transfer_worker_operation(p_texture->transfer_worker_index, p_texture->transfer_worker_operation);
		p_texture->transfer_worker_index = -1;
	}
}

void RenderingDevice::_check_transfer_worker_vertex_array(VertexArray *p_vertex_array) {
	if (!p_vertex_array->transfer_worker_indices.is_empty()) {
		for (int i = 0; i < p_vertex_array->transfer_worker_indices.size(); i++) {
			_check_transfer_worker_operation(p_vertex_array->transfer_worker_indices[i], p_vertex_array->transfer_worker_operations[i]);
		}

		p_vertex_array->transfer_worker_indices.clear();
		p_vertex_array->transfer_worker_operations.clear();
	}
}

void RenderingDevice::_check_transfer_worker_index_array(IndexArray *p_index_array) {
	if (p_index_array->transfer_worker_index >= 0) {
		_check_transfer_worker_operation(p_index_array->transfer_worker_index, p_index_array->transfer_worker_operation);
		p_index_array->transfer_worker_index = -1;
	}
}

void RenderingDevice::_submit_transfer_workers(RDD::CommandBufferID p_draw_command_buffer) {
	MutexLock transfer_worker_lock(transfer_worker_pool_mutex);
	for (uint32_t i = 0; i < transfer_worker_pool_size; i++) {
		TransferWorker *worker = transfer_worker_pool[i];
		if (p_draw_command_buffer) {
			MutexLock lock(worker->operations_mutex);
			if (worker->operations_processed >= transfer_worker_operation_used_by_draw[worker->index]) {
				// The operation used by the draw has already been processed, we don't need to wait on the worker.
				continue;
			}
		}

		{
			MutexLock lock(worker->thread_mutex);
			if (worker->recording) {
				VectorView<RDD::SemaphoreID> semaphores = p_draw_command_buffer ? frames[frame].transfer_worker_semaphores[i] : VectorView<RDD::SemaphoreID>();
				_end_transfer_worker(worker);
				_submit_transfer_worker(worker, semaphores);
			}

			if (p_draw_command_buffer) {
				_flush_barriers_for_transfer_worker(worker);
			}
		}
	}
}

void RenderingDevice::_submit_transfer_barriers(RDD::CommandBufferID p_draw_command_buffer) {
	MutexLock transfer_worker_lock(transfer_worker_pool_texture_barriers_mutex);
	if (!transfer_worker_pool_texture_barriers.is_empty()) {
		driver->command_pipeline_barrier(p_draw_command_buffer, RDD::PIPELINE_STAGE_COPY_BIT, RDD::PIPELINE_STAGE_ALL_COMMANDS_BIT, {}, {}, transfer_worker_pool_texture_barriers, {});
		transfer_worker_pool_texture_barriers.clear();
	}
}

void RenderingDevice::_wait_for_transfer_workers() {
	MutexLock transfer_worker_lock(transfer_worker_pool_mutex);
	for (uint32_t i = 0; i < transfer_worker_pool_size; i++) {
		TransferWorker *worker = transfer_worker_pool[i];
		MutexLock lock(worker->thread_mutex);
		if (worker->submitted) {
			_wait_for_transfer_worker(worker);
		}
	}
}

// Copies buffers into p_dst (memory the processor reads) on the transfer queue and waits for that copy alone. Reading
// them with the frame's commands would end the frame early and wait for every frame in flight, 40 to 90 ms with a slow
// card, and whichever node makes the next server call pays for a read a worker thread asked for. Only for buffers that
// still hold what they were made with, whatever the card is still drawing. Else false, with nothing done.
// docs/ideas/buffer-reads-aside.md.
bool RenderingDevice::_read_buffers_aside(const LocalVector<BufferRead> &p_reads, RDD::BufferID p_dst) {
	perf_feature_add(PERF_BUFFER_READS, 1);
	// Direct3D 12 without enhanced barriers moves a buffer between states to copy it, which a copy queue can't do.
	bool aside = is_main_instance && driver->api_trait_get(RDD::API_TRAIT_HONORS_PIPELINE_BARRIERS);
	for (const BufferRead &read : p_reads) {
		const Buffer *buffer = read.buffer;
		// Made with contents (the graph can't see what is written through a device address: buffers made empty are for that),
		// and neither the processor nor a command wrote it since.
		aside = aside && buffer->contents_worker_index >= 0 && !buffer->usage.has_flag(RDD::BUFFER_USAGE_DYNAMIC_PERSISTENT_BIT) && (buffer->draw_tracker == nullptr || !buffer->draw_tracker->written);
	}
	if (!aside) {
		return false;
	}

	// Their first contents may still be on the way.
	for (const BufferRead &read : p_reads) {
		TransferWorker *worker = transfer_worker_pool[read.buffer->contents_worker_index];
		MutexLock worker_lock(worker->thread_mutex);
		{
			MutexLock lock(worker->operations_mutex);
			if (worker->operations_processed >= read.buffer->transfer_worker_operation) {
				continue;
			}
		}
		if (worker->recording) {
			_end_transfer_worker(worker);
			_submit_transfer_worker(worker);
		}
		if (worker->submitted) {
			_wait_for_transfer_worker(worker);
		}
	}

	uint32_t staging_offset = 0;
	TransferWorker *worker = _acquire_transfer_worker(16, 16, staging_offset); // For its command buffer: p_dst takes the data.
	const RDD::MemoryAccessBarrier uploads = { RDD::BARRIER_ACCESS_COPY_WRITE_BIT, RDD::BARRIER_ACCESS_COPY_READ_BIT };
	driver->command_pipeline_barrier(worker->command_buffer, RDD::PIPELINE_STAGE_COPY_BIT, RDD::PIPELINE_STAGE_COPY_BIT, uploads, {}, {}, {});
	for (const BufferRead &read : p_reads) {
		driver->command_copy_buffer(worker->command_buffer, read.buffer->driver_id, p_dst, read.region);
	}
	_end_transfer_worker(worker);
	_submit_transfer_worker(worker);
	_wait_for_transfer_worker(worker, "transfer worker fence (buffers read aside)");
	_release_transfer_worker(worker);
	perf_feature_add(PERF_BUFFER_READS_ASIDE, 1);
	return true;
}

void RenderingDevice::_free_transfer_workers() {
	MutexLock transfer_worker_lock(transfer_worker_pool_mutex);
	for (uint32_t i = 0; i < transfer_worker_pool_size; i++) {
		TransferWorker *worker = transfer_worker_pool[i];
		driver->fence_free(worker->command_fence);
		driver->buffer_free(worker->staging_buffer);
		driver->command_pool_free(worker->command_pool);
		memdelete(worker);
	}

	transfer_worker_pool_size = 0;
}

/***********************/
/**** COMMAND GRAPH ****/
/***********************/

bool RenderingDevice::_texture_make_mutable(Texture *p_texture, RID p_texture_id) {
	if (p_texture->draw_tracker != nullptr) {
		// Texture already has a tracker.
		return false;
	} else {
		if (p_texture->owner.is_valid()) {
			// Texture has an owner.
			Texture *owner_texture = texture_owner.get_or_null(p_texture->owner);
			ERR_FAIL_NULL_V(owner_texture, false);

			if (owner_texture->draw_tracker != nullptr) {
				// Create a tracker for this dependency in particular.
				if (p_texture->slice_type == TEXTURE_SLICE_MAX) {
					// Shared texture.
					p_texture->draw_tracker = owner_texture->draw_tracker;
					p_texture->draw_tracker->reference_count++;
				} else {
					// Slice texture.
					if (owner_texture->slice_trackers == nullptr) {
						owner_texture->slice_trackers = memnew((HashMap<Rect2i, RDG::ResourceTracker *>));
					}
					HashMap<Rect2i, RDG::ResourceTracker *>::ConstIterator draw_tracker_iterator = owner_texture->slice_trackers->find(p_texture->slice_rect);
					RDG::ResourceTracker *draw_tracker = nullptr;
					if (draw_tracker_iterator != owner_texture->slice_trackers->end()) {
						// Reuse the tracker at the matching rectangle.
						draw_tracker = draw_tracker_iterator->value;
					} else {
						// Create a new tracker and store it on the map.
						draw_tracker = RDG::resource_tracker_create();
						draw_tracker->parent = owner_texture->draw_tracker;
						draw_tracker->texture_driver_id = p_texture->driver_id;
						draw_tracker->texture_size = Size2i(p_texture->width, p_texture->height);
						draw_tracker->texture_subresources = p_texture->barrier_range();
						draw_tracker->texture_usage = p_texture->usage_flags;
						draw_tracker->texture_slice_or_dirty_rect = p_texture->slice_rect;
						(*owner_texture->slice_trackers)[p_texture->slice_rect] = draw_tracker;
					}

					p_texture->draw_tracker = draw_tracker;
					p_texture->draw_tracker->reference_count++;
				}

				if (p_texture_id.is_valid()) {
					_dependencies_make_mutable(p_texture_id, p_texture->draw_tracker);
				}
			} else {
				// Delegate this to the owner instead, as it'll make all its dependencies mutable.
				_texture_make_mutable(owner_texture, p_texture->owner);
			}
		} else {
			// Regular texture.
			p_texture->draw_tracker = RDG::resource_tracker_create();
			p_texture->draw_tracker->texture_driver_id = p_texture->driver_id;
			p_texture->draw_tracker->texture_size = Size2i(p_texture->width, p_texture->height);
			p_texture->draw_tracker->texture_subresources = p_texture->barrier_range();
			p_texture->draw_tracker->texture_usage = p_texture->usage_flags;
			p_texture->draw_tracker->is_discardable = p_texture->is_discardable;
			p_texture->draw_tracker->reference_count = 1;

			if (p_texture_id.is_valid()) {
				if (p_texture->has_initial_data) {
					// If the texture was initialized with initial data but wasn't made mutable from the start, assume the texture sampling usage.
					p_texture->draw_tracker->usage = RDG::RESOURCE_USAGE_TEXTURE_SAMPLE;
				}

				_dependencies_make_mutable(p_texture_id, p_texture->draw_tracker);
			}
		}

		return true;
	}
}

void RenderingDevice::storage_buffer_set_stand_in(RID p_buffer) {
	_THREAD_SAFE_METHOD_

	Buffer *buffer = storage_buffer_owner.get_or_null(p_buffer);
	ERR_FAIL_NULL(buffer);
	buffer->stand_in = true;
}

bool RenderingDevice::_buffer_make_mutable(Buffer *p_buffer, RID p_buffer_id) {
	if (p_buffer->draw_tracker != nullptr) {
		// Buffer already has a tracker.
		return false;
	} else {
		// Create a tracker for the buffer and make all its dependencies mutable.
		p_buffer->draw_tracker = RDG::resource_tracker_create();
		p_buffer->draw_tracker->buffer_driver_id = p_buffer->driver_id;
		if (p_buffer_id.is_valid()) {
			_dependencies_make_mutable(p_buffer_id, p_buffer->draw_tracker);
		}

		return true;
	}
}

bool RenderingDevice::_vertex_array_make_mutable(VertexArray *p_vertex_array, RID p_resource_id, RDG::ResourceTracker *p_resource_tracker) {
	if (!p_vertex_array->untracked_buffers.has(p_resource_id)) {
		// Vertex array thinks the buffer is already tracked or does not use it.
		return false;
	} else {
		// Vertex array is aware of the buffer but it isn't being tracked.
		p_vertex_array->draw_trackers.push_back(p_resource_tracker);
		p_vertex_array->untracked_buffers.erase(p_resource_id);
		return true;
	}
}

bool RenderingDevice::_index_array_make_mutable(IndexArray *p_index_array, RDG::ResourceTracker *p_resource_tracker) {
	if (p_index_array->draw_tracker != nullptr) {
		// Index array already has a tracker.
		return false;
	} else {
		// Index array should assign the tracker from the buffer.
		p_index_array->draw_tracker = p_resource_tracker;
		return true;
	}
}

bool RenderingDevice::_uniform_set_make_mutable(UniformSet *p_uniform_set, RID p_resource_id, RDG::ResourceTracker *p_resource_tracker) {
	HashMap<RID, RDG::ResourceUsage>::Iterator E = p_uniform_set->untracked_usage.find(p_resource_id);
	if (!E) {
		// Uniform set thinks the resource is already tracked or does not use it.
		return false;
	} else {
		// Uniform set has seen the resource but hasn't added its tracker yet.
		p_uniform_set->draw_trackers.push_back(p_resource_tracker);
		p_uniform_set->draw_trackers_usage.push_back(E->value);
		p_uniform_set->untracked_usage.remove(E);
		return true;
	}
}

bool RenderingDevice::_acceleration_structure_make_mutable(AccelerationStructure *p_acceleration_structure, RID p_resource_id, RDG::ResourceTracker *p_resource_tracker) {
	if (!p_acceleration_structure->untracked_buffers.has(p_resource_id)) {
		// Acceleration structure thinks the buffer is already tracked or does not use it.
		return false;
	} else {
		// Acceleration structure is aware of the buffer but it isn't being tracked.
		p_acceleration_structure->draw_trackers.push_back(p_resource_tracker);
		p_acceleration_structure->untracked_buffers.erase(p_resource_id);
		return true;
	}
}

bool RenderingDevice::_dependency_make_mutable(RID p_id, RID p_resource_id, RDG::ResourceTracker *p_resource_tracker) {
	if (texture_owner.owns(p_id)) {
		Texture *texture = texture_owner.get_or_null(p_id);
		return _texture_make_mutable(texture, p_id);
	} else if (vertex_array_owner.owns(p_id)) {
		VertexArray *vertex_array = vertex_array_owner.get_or_null(p_id);
		return _vertex_array_make_mutable(vertex_array, p_resource_id, p_resource_tracker);
	} else if (index_array_owner.owns(p_id)) {
		IndexArray *index_array = index_array_owner.get_or_null(p_id);
		return _index_array_make_mutable(index_array, p_resource_tracker);
	} else if (uniform_set_owner.owns(p_id)) {
		UniformSet *uniform_set = uniform_set_owner.get_or_null(p_id);
		return _uniform_set_make_mutable(uniform_set, p_resource_id, p_resource_tracker);
	} else if (acceleration_structure_owner.owns(p_id)) {
		AccelerationStructure *acceleration_structure = acceleration_structure_owner.get_or_null(p_id);
		return _acceleration_structure_make_mutable(acceleration_structure, p_resource_id, p_resource_tracker);
	} else {
		DEV_ASSERT(false && "Unknown resource type to make mutable.");
		return false;
	}
}

bool RenderingDevice::_dependencies_make_mutable_recursive(RID p_id, RDG::ResourceTracker *p_resource_tracker) {
	bool made_mutable = false;
	HashMap<RID, HashSet<RID>>::Iterator E = dependency_map.find(p_id);
	if (E) {
		for (RID rid : E->value) {
			made_mutable = _dependency_make_mutable(rid, p_id, p_resource_tracker) || made_mutable;
		}
	}

	return made_mutable;
}

bool RenderingDevice::_dependencies_make_mutable(RID p_id, RDG::ResourceTracker *p_resource_tracker) {
	_THREAD_SAFE_METHOD_
	return _dependencies_make_mutable_recursive(p_id, p_resource_tracker);
}

/**************************/
/**** FRAME MANAGEMENT ****/
/**************************/

void RenderingDevice::free_rid(RID p_rid) {
	ERR_RENDER_THREAD_GUARD();

	_free_dependencies(p_rid); // Recursively erase dependencies first, to avoid potential API problems.
	_free_internal(p_rid);
}

void RenderingDevice::_free_internal(RID p_id) {
#ifdef DEV_ENABLED
	String resource_name;
	if (resource_names.has(p_id)) {
		resource_name = resource_names[p_id];
		resource_names.erase(p_id);
	}
#endif

	// Push everything so it's disposed of next time this frame index is processed (means, it's safe to do it).
	if (texture_owner.owns(p_id)) {
		Texture *texture = texture_owner.get_or_null(p_id);
		_check_transfer_worker_texture(texture);

		RDG::ResourceTracker *draw_tracker = texture->draw_tracker;
		if (draw_tracker != nullptr) {
			draw_tracker->reference_count--;
			if (draw_tracker->reference_count == 0) {
				RDG::resource_tracker_free(draw_tracker);

				if (texture->owner.is_valid() && (texture->slice_type != TEXTURE_SLICE_MAX)) {
					// If this was a texture slice, erase the tracker from the map.
					Texture *owner_texture = texture_owner.get_or_null(texture->owner);
					if (owner_texture != nullptr && owner_texture->slice_trackers != nullptr) {
						owner_texture->slice_trackers->erase(texture->slice_rect);

						if (owner_texture->slice_trackers->is_empty()) {
							memdelete(owner_texture->slice_trackers);
							owner_texture->slice_trackers = nullptr;
						}
					}
				}
			}
		}

		frames[_dispose_frame()].textures_to_dispose_of.push_back(*texture);
		texture_owner.free(p_id);
	} else if (framebuffer_owner.owns(p_id)) {
		Framebuffer *framebuffer = framebuffer_owner.get_or_null(p_id);
		frames[_dispose_frame()].framebuffers_to_dispose_of.push_back(*framebuffer);

		if (framebuffer->invalidated_callback != nullptr) {
			framebuffer->invalidated_callback(framebuffer->invalidated_callback_userdata);
		}

		framebuffer_owner.free(p_id);
	} else if (sampler_owner.owns(p_id)) {
		RDD::SamplerID sampler_driver_id = *sampler_owner.get_or_null(p_id);
		frames[_dispose_frame()].samplers_to_dispose_of.push_back(sampler_driver_id);
		sampler_owner.free(p_id);
	} else if (vertex_buffer_owner.owns(p_id)) {
		Buffer *vertex_buffer = vertex_buffer_owner.get_or_null(p_id);
		_check_transfer_worker_buffer(vertex_buffer);

		RDG::resource_tracker_free(vertex_buffer->draw_tracker);
		frames[_dispose_frame()].buffers_to_dispose_of.push_back(*vertex_buffer);
		vertex_buffer_owner.free(p_id);
	} else if (vertex_array_owner.owns(p_id)) {
		vertex_array_owner.free(p_id);
	} else if (index_buffer_owner.owns(p_id)) {
		IndexBuffer *index_buffer = index_buffer_owner.get_or_null(p_id);
		_check_transfer_worker_buffer(index_buffer);

		RDG::resource_tracker_free(index_buffer->draw_tracker);
		frames[_dispose_frame()].buffers_to_dispose_of.push_back(*index_buffer);
		index_buffer_owner.free(p_id);
	} else if (index_array_owner.owns(p_id)) {
		index_array_owner.free(p_id);
	} else if (shader_owner.owns(p_id)) {
		Shader *shader = shader_owner.get_or_null(p_id);
		if (shader->driver_id) { // Not placeholder?
			frames[_dispose_frame()].shaders_to_dispose_of.push_back(*shader);
		}
		shader_owner.free(p_id);
	} else if (uniform_buffer_owner.owns(p_id)) {
		Buffer *uniform_buffer = uniform_buffer_owner.get_or_null(p_id);
		_check_transfer_worker_buffer(uniform_buffer);

		RDG::resource_tracker_free(uniform_buffer->draw_tracker);
		frames[_dispose_frame()].buffers_to_dispose_of.push_back(*uniform_buffer);
		uniform_buffer_owner.free(p_id);
	} else if (texture_buffer_owner.owns(p_id)) {
		Buffer *texture_buffer = texture_buffer_owner.get_or_null(p_id);
		_check_transfer_worker_buffer(texture_buffer);

		RDG::resource_tracker_free(texture_buffer->draw_tracker);
		frames[_dispose_frame()].buffers_to_dispose_of.push_back(*texture_buffer);
		texture_buffer_owner.free(p_id);
	} else if (storage_buffer_owner.owns(p_id)) {
		Buffer *storage_buffer = storage_buffer_owner.get_or_null(p_id);
		_check_transfer_worker_buffer(storage_buffer);

		if (storage_buffer->draw_tracker != nullptr && storage_buffer->draw_tracker->buffer_group) {
			_group_tracker_release(storage_buffer->draw_tracker);
		} else {
			RDG::resource_tracker_free(storage_buffer->draw_tracker);
		}
		frames[_dispose_frame()].buffers_to_dispose_of.push_back(*storage_buffer);
		storage_buffer_owner.free(p_id);
	} else if (uniform_set_owner.owns(p_id)) {
		UniformSet *uniform_set = uniform_set_owner.get_or_null(p_id);
		frames[_dispose_frame()].uniform_sets_to_dispose_of.push_back(*uniform_set);
		// Kept here: once the set is freed, a loading thread can make another in its slot.
		InvalidationCallback invalidated_callback = uniform_set->invalidated_callback;
		void *invalidated_callback_userdata = uniform_set->invalidated_callback_userdata;
		uniform_set_owner.free(p_id);

		if (invalidated_callback != nullptr) {
			invalidated_callback(invalidated_callback_userdata);
		}
	} else if (render_pipeline_owner.owns(p_id)) {
		RenderPipeline *pipeline = render_pipeline_owner.get_or_null(p_id);
		frames[_dispose_frame()].render_pipelines_to_dispose_of.push_back(*pipeline);
		render_pipeline_owner.free(p_id);
	} else if (compute_pipeline_owner.owns(p_id)) {
		ComputePipeline *pipeline = compute_pipeline_owner.get_or_null(p_id);
		frames[_dispose_frame()].compute_pipelines_to_dispose_of.push_back(*pipeline);
		compute_pipeline_owner.free(p_id);
	} else if (acceleration_structure_owner.owns(p_id)) {
		AccelerationStructure *acceleration_structure = acceleration_structure_owner.get_or_null(p_id);
		if (acceleration_structure->type == ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL) {
			_blas_remove_tlas_dependencies(acceleration_structure, p_id);
		} else if (acceleration_structure->type == ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL) {
			_tlas_remove_blas_dependencies(acceleration_structure, p_id);
			acceleration_structure_compaction.tlases.erase(p_id);
		}
		_ptlas_free(acceleration_structure, p_id);
		RDG::resource_tracker_free(acceleration_structure->draw_tracker);
		frames[_dispose_frame()].acceleration_structures_to_dispose_of.push_back(*acceleration_structure);
		acceleration_structure_owner.free(p_id);
	} else if (micromap_owner.owns(p_id)) {
		Micromap *micromap = micromap_owner.get_or_null(p_id);
		RDG::resource_tracker_free(micromap->storage.draw_tracker);
		micromap->storage.draw_tracker = nullptr;
		frames[_dispose_frame()].micromaps_to_dispose_of.push_back(micromap->driver_id);
		frames[_dispose_frame()].buffers_to_dispose_of.push_back(micromap->storage);
		micromap_owner.free(p_id);
	} else if (raytracing_pipeline_owner.owns(p_id)) {
		RaytracingPipeline *pipeline = raytracing_pipeline_owner.get_or_null(p_id);
		// The shader binding table is filled by a transfer worker (_buffer_initialize) when the pipeline is made. A
		// pipeline freed before any trace bound it (a variant built on a worker and dropped, or made as the app quits)
		// would have its buffer disposed of while that copy is still unsubmitted; the copy then wrote freed memory
		// once the transfer workers were flushed. Make the frame wait for the copy, as every other buffer's free does.
		_check_transfer_worker_buffer(&pipeline->sbt_buffer);
		frames[_dispose_frame()].raytracing_pipelines_to_dispose_of.push_back(*pipeline);
		raytracing_pipeline_owner.free(p_id);
	} else if (hit_sbt_owner.owns(p_id)) {
		HitShaderBindingTable *hit_sbt = hit_sbt_owner.get_or_null(p_id);
		RDG::resource_tracker_free(hit_sbt->draw_tracker);
		frames[_dispose_frame()].buffers_to_dispose_of.push_back(*hit_sbt);
		if (hit_sbt->callable_buffer.driver_id) {
			RDG::resource_tracker_free(hit_sbt->callable_buffer.draw_tracker);
			frames[_dispose_frame()].buffers_to_dispose_of.push_back(hit_sbt->callable_buffer);
		}
		hit_sbt_owner.free(p_id);
	} else {
#ifdef DEV_ENABLED
		ERR_PRINT("Attempted to free invalid ID: " + itos(p_id.get_id()) + " " + resource_name);
#else
		ERR_PRINT("Attempted to free invalid ID: " + itos(p_id.get_id()));
#endif
	}

	frames_pending_resources_for_processing = uint32_t(frames.size());
}

void RenderingDevice::texture_replace_rid(RID p_old_texture, RID p_new_texture) {
	_THREAD_SAFE_METHOD_
	ERR_FAIL_COND(p_old_texture == p_new_texture);

	Texture *old_texture = texture_owner.get_or_null(p_old_texture);
	ERR_FAIL_NULL(old_texture);
	Texture *new_texture = texture_owner.get_or_null(p_new_texture);
	ERR_FAIL_NULL(new_texture);

	// We must snapshot the set because we'll be mutating the dependency map.
	LocalVector<RID> dependent_uniform_sets;
	{
		HashSet<RID> *deps = dependency_map.getptr(p_old_texture);
		if (deps) {
			for (const RID &dep : *deps) {
				if (uniform_set_owner.owns(dep)) {
					dependent_uniform_sets.push_back(dep);
				}
			}
		}
	}

	// For each dependent uniform set, re-create its driver-level descriptor set
	// with the new texture, then queue the old descriptor set for deferred deletion.
	for (const RID &us_rid : dependent_uniform_sets) {
		UniformSet *us = uniform_set_owner.get_or_null(us_rid);
		ERR_CONTINUE(!us);

		if (us->bound_uniforms.is_empty()) {
			// This uniform set wasn't created with stored bindings so it can't be patched.
			free_rid(us_rid);
			continue;
		}

		Shader *shader = shader_owner.get_or_null(us->shader_id);
		if (!shader || !shader->driver_id) {
			// Shader is gone; the uniform set is orphaned. Free like normal.
			free_rid(us_rid);
			continue;
		}

		// Patch the bound uniforms.
		bool patched = false;
		for (uint32_t i = 0; i < us->bound_uniforms.size(); i++) {
			Uniform &u = us->bound_uniforms[i];
			uint32_t id_count = u.get_id_count();
			for (uint32_t j = 0; j < id_count; j++) {
				if (u.get_id(j) == p_old_texture) {
					u.set_id(j, p_new_texture);
					patched = true;
				}
			}
		}

		if (!patched) {
			// This set didn't actually reference the old texture. Skip.
			continue;
		}

		VectorView<Uniform> uniforms_view(us->bound_uniforms.ptr(), us->bound_uniforms.size());
		RID new_us_rid = uniform_set_create(uniforms_view, us->shader_id, us->shader_set, us->is_linear_pool);

		if (new_us_rid.is_null()) {
			ERR_PRINT("Failed to re-create uniform set during texture replacement.");
			continue;
		}

		UniformSet *new_us = uniform_set_owner.get_or_null(new_us_rid);
		ERR_CONTINUE(!new_us);

		// Create a temporary UniformSet with only the driver_id so it gets freed.
		UniformSet old_us_for_disposal;
		old_us_for_disposal.driver_id = us->driver_id;
		frames[_dispose_frame()].uniform_sets_to_dispose_of.push_back(old_us_for_disposal);

		// Copy new data in.
		us->driver_id = new_us->driver_id;
		us->format = new_us->format;
		us->attachable_textures = new_us->attachable_textures;
		us->draw_trackers = new_us->draw_trackers;
		us->draw_trackers_usage = new_us->draw_trackers_usage;
		us->draw_trackers_binding = new_us->draw_trackers_binding;
		us->untracked_usage = new_us->untracked_usage;
		us->shared_textures_to_update = new_us->shared_textures_to_update;
		us->pending_clear_textures = new_us->pending_clear_textures;
		us->bound_uniforms = new_us->bound_uniforms;

		// Replace old texture dependency with new.
		_replace_dependency(us_rid, p_old_texture, p_new_texture);

		// Update the UniformSetCacheRD entry if this set was created through the cache.
		UniformSetCacheRD *const uniform_set_cache = UniformSetCacheRD::get_singleton();
		if (uniform_set_cache->is_cache_invalidation_callback(us->invalidated_callback)) {
			uniform_set_cache->texture_replaced_in_uniform_set(us->invalidated_callback_userdata, p_old_texture, p_new_texture);
		}

		// Since the real driver id is used by the original set, clear the temporary set's driver id.
		new_us->driver_id = RDD::UniformSetID();

		// Remove its dependency entries and free the temporary RID.
		HashMap<RID, HashSet<RID>>::Iterator rev_it = reverse_dependency_map.find(new_us_rid);
		if (rev_it) {
			for (const RID &dep_on : rev_it->value) {
				HashSet<RID> *fwd = dependency_map.getptr(dep_on);
				if (fwd) {
					fwd->erase(new_us_rid);
				}
			}
			reverse_dependency_map.remove(rev_it);
		}
		HashMap<RID, HashSet<RID>>::Iterator fwd_it = dependency_map.find(new_us_rid);
		if (fwd_it) {
			dependency_map.remove(fwd_it);
		}

		uniform_set_owner.free(new_us_rid);
	}

	free_rid(p_old_texture);

	frames_pending_resources_for_processing = uint32_t(frames.size());
}

// The full list of resources that can be named is in the VkObjectType enum.
// We just expose the resources that are owned and can be accessed easily.
void RenderingDevice::set_resource_name(RID p_id, const String &p_name) {
	_THREAD_SAFE_METHOD_

	if (texture_owner.owns(p_id)) {
		Texture *texture = texture_owner.get_or_null(p_id);
		texture->debug_name = p_name;
		driver->set_object_name(RDD::OBJECT_TYPE_TEXTURE, texture->driver_id, p_name);
	} else if (framebuffer_owner.owns(p_id)) {
		//Framebuffer *framebuffer = framebuffer_owner.get_or_null(p_id);
		// Not implemented for now as the relationship between Framebuffer and RenderPass is very complex.
	} else if (sampler_owner.owns(p_id)) {
		RDD::SamplerID sampler_driver_id = *sampler_owner.get_or_null(p_id);
		driver->set_object_name(RDD::OBJECT_TYPE_SAMPLER, sampler_driver_id, p_name);
	} else if (vertex_buffer_owner.owns(p_id)) {
		Buffer *vertex_buffer = vertex_buffer_owner.get_or_null(p_id);
		vertex_buffer->debug_name = p_name;
		driver->set_object_name(RDD::OBJECT_TYPE_BUFFER, vertex_buffer->driver_id, p_name);
	} else if (index_buffer_owner.owns(p_id)) {
		IndexBuffer *index_buffer = index_buffer_owner.get_or_null(p_id);
		index_buffer->debug_name = p_name;
		driver->set_object_name(RDD::OBJECT_TYPE_BUFFER, index_buffer->driver_id, p_name);
	} else if (shader_owner.owns(p_id)) {
		Shader *shader = shader_owner.get_or_null(p_id);
		driver->set_object_name(RDD::OBJECT_TYPE_SHADER, shader->driver_id, p_name);
	} else if (uniform_buffer_owner.owns(p_id)) {
		Buffer *uniform_buffer = uniform_buffer_owner.get_or_null(p_id);
		uniform_buffer->debug_name = p_name;
		driver->set_object_name(RDD::OBJECT_TYPE_BUFFER, uniform_buffer->driver_id, p_name);
	} else if (texture_buffer_owner.owns(p_id)) {
		Buffer *texture_buffer = texture_buffer_owner.get_or_null(p_id);
		texture_buffer->debug_name = p_name;
		driver->set_object_name(RDD::OBJECT_TYPE_BUFFER, texture_buffer->driver_id, p_name);
	} else if (storage_buffer_owner.owns(p_id)) {
		Buffer *storage_buffer = storage_buffer_owner.get_or_null(p_id);
		storage_buffer->debug_name = p_name;
		driver->set_object_name(RDD::OBJECT_TYPE_BUFFER, storage_buffer->driver_id, p_name);
	} else if (uniform_set_owner.owns(p_id)) {
		UniformSet *uniform_set = uniform_set_owner.get_or_null(p_id);
		driver->set_object_name(RDD::OBJECT_TYPE_UNIFORM_SET, uniform_set->driver_id, p_name);
	} else if (render_pipeline_owner.owns(p_id)) {
		RenderPipeline *pipeline = render_pipeline_owner.get_or_null(p_id);
		driver->set_object_name(RDD::OBJECT_TYPE_PIPELINE, pipeline->driver_id, p_name);
	} else if (compute_pipeline_owner.owns(p_id)) {
		ComputePipeline *pipeline = compute_pipeline_owner.get_or_null(p_id);
		driver->set_object_name(RDD::OBJECT_TYPE_PIPELINE, pipeline->driver_id, p_name);
	} else if (acceleration_structure_owner.owns(p_id)) {
		AccelerationStructure *acceleration_structure = acceleration_structure_owner.get_or_null(p_id);
		driver->set_object_name(RDD::OBJECT_TYPE_ACCELERATION_STRUCTURE, acceleration_structure->driver_id, p_name);
		acceleration_structure->debug_name = p_name;
	} else if (micromap_owner.owns(p_id)) {
		Micromap *micromap = micromap_owner.get_or_null(p_id);
		driver->set_object_name(RDD::OBJECT_TYPE_BUFFER, micromap->storage.driver_id, p_name);
	} else if (raytracing_pipeline_owner.owns(p_id)) {
		RaytracingPipeline *pipeline = raytracing_pipeline_owner.get_or_null(p_id);
		driver->set_object_name(RDD::OBJECT_TYPE_RAYTRACING_PIPELINE, pipeline->driver_id, p_name);
	} else if (hit_sbt_owner.owns(p_id)) {
		HitShaderBindingTable *hit_sbt = hit_sbt_owner.get_or_null(p_id);
		driver->set_object_name(RDD::OBJECT_TYPE_BUFFER, hit_sbt->driver_id, p_name);
	} else {
		ERR_PRINT("Attempted to name invalid ID: " + itos(p_id.get_id()));
		return;
	}
#ifdef DEV_ENABLED
	resource_names[p_id] = p_name;
#endif
}

void RenderingDevice::_draw_command_begin_label(String p_label_name, const Color &p_color) {
	draw_command_begin_label(p_label_name.utf8().span(), p_color);
}

void RenderingDevice::draw_command_begin_label(const Span<char> p_label_name, const Color &p_color) {
	ERR_RENDER_THREAD_GUARD();
	if (stall_thread_started) {
		_stall_note_label(String::utf8(p_label_name.ptr(), p_label_name.size()));
	}

	if (!context->is_debug_utils_enabled()) {
		if (Engine::get_singleton() && Engine::get_singleton()->is_gpu_markers_enabled()) {
			WARN_PRINT_ONCE("GPU markers are unavailable for this rendering driver or build.");
		}
		return;
	}

	if (draw_command_label_prefix.is_empty()) {
		draw_graph.begin_label(p_label_name, p_color);
		return;
	}

	const CharString prefixed = (draw_command_label_prefix + " / " + String::utf8(p_label_name)).utf8();
	draw_graph.begin_label(prefixed.span(), p_color);
}

#ifndef DISABLE_DEPRECATED
void RenderingDevice::draw_command_insert_label(String p_label_name, const Color &p_color) {
	WARN_PRINT("Deprecated. Inserting labels no longer applies due to command reordering.");
}
#endif

void RenderingDevice::draw_command_end_label() {
	ERR_RENDER_THREAD_GUARD();

	draw_graph.end_label();
}

void RenderingDevice::draw_command_set_label_prefix(const String &p_prefix) {
	ERR_RENDER_THREAD_GUARD();

	draw_command_label_prefix = p_prefix;
}

void RenderingDevice::set_async_compute_scope(bool p_enable, AsyncComputeScope p_scope) {
	ERR_RENDER_THREAD_GUARD();
	ERR_FAIL_INDEX(p_scope, ASYNC_COMPUTE_SCOPE_MAX);
	static const RDG::AsyncGroup groups[ASYNC_COMPUTE_SCOPE_MAX] = { RDG::ASYNC_GROUP_SCOPE, RDG::ASYNC_GROUP_SCOPE_FOG, RDG::ASYNC_GROUP_SCOPE_SCREEN, RDG::ASYNC_GROUP_SCOPE_SKY_SCREEN };
	const bool lane = p_scope == ASYNC_COMPUTE_SCOPE_SKY || (p_scope == ASYNC_COMPUTE_SCOPE_SKY_SCREEN ? async_compute_sky_screen_lane : async_compute_lighting_lanes);
	if (!p_enable && async_scope_timestamped && draw_graph.get_async_scope() >= 0) {
		// The lane's last interval ends here, on its own queue ('>' names are not printed as passes).
		capture_timestamp(">end");
	}
	async_scope_timestamped = false;
	draw_graph.set_async_scope(p_enable && async_compute_queue && lane, groups[p_scope]);
}

void RenderingDevice::set_async_sky_detached(bool p_detached, bool p_band) {
	ERR_RENDER_THREAD_GUARD();
	draw_graph.set_sky_scope_detached(p_detached, p_band);
}

String RenderingDevice::get_device_vendor_name() const {
	return _get_device_vendor_name(device);
}

String RenderingDevice::get_device_name() const {
	return device.name;
}

RenderingDeviceEnums::DeviceType RenderingDevice::get_device_type() const {
	return RenderingDeviceEnums::DeviceType(device.type);
}

String RenderingDevice::get_device_api_name() const {
	return driver->get_api_name();
}

bool RenderingDevice::is_composite_alpha_supported() const {
	return driver->is_composite_alpha_supported(main_queue);
}

String RenderingDevice::get_device_api_version() const {
	return driver->get_api_version();
}

String RenderingDevice::get_device_pipeline_cache_uuid() const {
	return driver->get_pipeline_cache_uuid();
}

RenderingDevice::DriverWorkarounds RenderingDevice::get_driver_workarounds() const {
	return driver->get_driver_workarounds();
}

void RenderingDevice::swap_buffers(bool p_present) {
	ERR_RENDER_THREAD_GUARD();

	stall_frames.increment();
	if (!stall_thread_started && is_main_instance) {
		stall_thread_started = true;
		stall_thread.start(&RenderingDevice::_stall_reporter_thread, this);
	}

	if (memory_report_interval > 0 && is_main_instance && frames_drawn > 0 && frames_drawn % memory_report_interval == 0) {
		_log_memory_report();
	}

	GodotProfileZoneGroupedFirst(_profile_zone, "_end_frame");
	if (is_main_instance) {
		FrameCpuStats::pass("(RD graph compile and record)");
	}
	_end_frame();

	GodotProfileZoneGrouped(_profile_zone, "_execute_frame");
	if (is_main_instance) {
		FrameCpuStats::pass("(RD submit and present)");
	}
	_execute_frame(p_present);
	if (is_main_instance) {
		FrameCpuStats::pass("(RD next frame: pacing wait, frees)");
	}

	// Advance to the next frame and begin recording again.
	frame = (frame + 1) % frames.size();
	dispose_count_at_advance = _dispose_count(frame);

	GodotProfileZoneGrouped(_profile_zone, "_begin_frame");
	_begin_frame(true);
	if (is_main_instance) {
		FrameCpuStats::pass(String());
	}
}

void RenderingDevice::submit() {
	ERR_RENDER_THREAD_GUARD();
	ERR_FAIL_COND_MSG(is_main_instance, "Only local devices can submit and sync.");
	ERR_FAIL_COND_MSG(local_device_processing, "device already submitted, call sync to wait until done.");

	_end_frame();
	_execute_frame(false);
	local_device_processing = true;
}

void RenderingDevice::sync() {
	ERR_RENDER_THREAD_GUARD();
	ERR_FAIL_COND_MSG(is_main_instance, "Only local devices can submit and sync.");
	ERR_FAIL_COND_MSG(!local_device_processing, "sync can only be called after a submit");

	SlowGpuWait gpu_wait("local device sync (waits for its own submission)");
	_begin_frame(true);
	local_device_processing = false;
}

void RenderingDevice::_free_pending_resources(int p_frame) {
	// Free in dependency usage order, so nothing weird happens.
	// Pipelines.
	while (frames[p_frame].render_pipelines_to_dispose_of.front()) {
		RenderPipeline *pipeline = &frames[p_frame].render_pipelines_to_dispose_of.front()->get();

		driver->pipeline_free(pipeline->driver_id);

		frames[p_frame].render_pipelines_to_dispose_of.pop_front();
	}

	while (frames[p_frame].compute_pipelines_to_dispose_of.front()) {
		ComputePipeline *pipeline = &frames[p_frame].compute_pipelines_to_dispose_of.front()->get();

		driver->pipeline_free(pipeline->driver_id);

		frames[p_frame].compute_pipelines_to_dispose_of.pop_front();
	}

	while (frames[p_frame].raytracing_pipelines_to_dispose_of.front()) {
		RaytracingPipeline *pipeline = &frames[p_frame].raytracing_pipelines_to_dispose_of.front()->get();

		driver->buffer_free(pipeline->sbt_buffer.driver_id);
		buffer_memory.sub(pipeline->sbt_buffer.size);

		driver->raytracing_pipeline_free(pipeline->driver_id);

		frames[p_frame].raytracing_pipelines_to_dispose_of.pop_front();
	}

	// Acceleration structures.
	while (frames[p_frame].acceleration_structures_to_dispose_of.front()) {
		AccelerationStructure &acceleration_structure = frames[p_frame].acceleration_structures_to_dispose_of.front()->get();

		driver->acceleration_structure_free(acceleration_structure.driver_id);

		if (acceleration_structure.scratch_buffer) {
			buffer_memory.sub(driver->buffer_get_allocation_size(acceleration_structure.scratch_buffer));
			driver->buffer_free(acceleration_structure.scratch_buffer);
		}

		if (!acceleration_structure.instance_buffers.is_empty()) {
			uint32_t instance_buffer_size = driver->api_trait_get(RDD::API_TRAIT_ACCELERATION_STRUCTURE_INSTANCE_SIZE) * acceleration_structure.max_instance_count;
			for (AccelerationStructure::InstanceBuffer &instance_buffer : acceleration_structure.instance_buffers) {
				driver->buffer_unmap(instance_buffer.driver_id);
				driver->buffer_free(instance_buffer.driver_id);
			}

			buffer_memory.sub(instance_buffer_size * acceleration_structure.instance_buffers.size());
		}

		if (acceleration_structure.keyed.buffer) {
			buffer_memory.sub(uint64_t(driver->api_trait_get(RDD::API_TRAIT_ACCELERATION_STRUCTURE_INSTANCE_SIZE)) * MAX(acceleration_structure.max_instance_count, 1u));
			driver->buffer_free(acceleration_structure.keyed.buffer);
		}

		frames[p_frame].acceleration_structures_to_dispose_of.pop_front();
	}

	// Micromaps, once the structures that read them are gone.
	while (frames[p_frame].micromaps_to_dispose_of.front()) {
		driver->micromap_free(frames[p_frame].micromaps_to_dispose_of.front()->get());
		frames[p_frame].micromaps_to_dispose_of.pop_front();
	}

	// Uniform sets.
	while (frames[p_frame].uniform_sets_to_dispose_of.front()) {
		UniformSet *uniform_set = &frames[p_frame].uniform_sets_to_dispose_of.front()->get();

		driver->uniform_set_free(uniform_set->driver_id);

		frames[p_frame].uniform_sets_to_dispose_of.pop_front();
	}

	// Shaders.
	while (frames[p_frame].shaders_to_dispose_of.front()) {
		Shader *shader = &frames[p_frame].shaders_to_dispose_of.front()->get();

		driver->shader_free(shader->driver_id);

		frames[p_frame].shaders_to_dispose_of.pop_front();
	}

	// Samplers.
	while (frames[p_frame].samplers_to_dispose_of.front()) {
		RDD::SamplerID sampler = frames[p_frame].samplers_to_dispose_of.front()->get();

		driver->sampler_free(sampler);

		frames[p_frame].samplers_to_dispose_of.pop_front();
	}

	// Framebuffers.
	while (frames[p_frame].framebuffers_to_dispose_of.front()) {
		Framebuffer *framebuffer = &frames[p_frame].framebuffers_to_dispose_of.front()->get();
		draw_graph.framebuffer_cache_free(driver, framebuffer->framebuffer_cache);
		frames[p_frame].framebuffers_to_dispose_of.pop_front();
	}

	// Textures.
	while (frames[p_frame].textures_to_dispose_of.front()) {
		Texture *texture = &frames[p_frame].textures_to_dispose_of.front()->get();
		if (texture->bound) {
			WARN_PRINT("Deleted a texture while it was bound.");
		}

		_texture_free_shared_fallback(texture);

		texture_memory.sub(driver->texture_get_allocation_size(texture->driver_id));
		driver->texture_free(texture->driver_id);

		frames[p_frame].textures_to_dispose_of.pop_front();
	}

	// Buffers.
	while (frames[p_frame].buffers_to_dispose_of.front()) {
		Buffer &buffer = frames[p_frame].buffers_to_dispose_of.front()->get();
		driver->buffer_free(buffer.driver_id);
		if (!buffer.is_range) {
			buffer_memory.sub(buffer.size);
		}

		frames[p_frame].buffers_to_dispose_of.pop_front();
	}

	if (frames_pending_resources_for_processing > 0u) {
		--frames_pending_resources_for_processing;
	}
}

uint32_t RenderingDevice::get_frame_delay() const {
	return frames.size();
}

uint64_t RenderingDevice::get_memory_usage(MemoryType p_type) const {
	switch (p_type) {
		case MEMORY_BUFFERS: {
			return buffer_memory.get();
		}
		case MEMORY_TEXTURES: {
			return texture_memory.get();
		}
		case MEMORY_TOTAL: {
			return driver->get_total_memory_used();
		}
		case MEMORY_ACCELERATION_STRUCTURES: {
			// Summed on demand: a report, not a per-frame counter.
			const LocalVector<RID> owned = acceleration_structure_owner.get_owned_list();
			uint64_t total = 0;
			for (const RID &rid : owned) {
				const AccelerationStructure *as = const_cast<RenderingDevice *>(this)->acceleration_structure_owner.get_or_null(rid);
				if (as && as->driver_id) {
					total += driver->acceleration_structure_get_size_bytes(as->driver_id);
				}
			}
			return total;
		}
		default: {
			DEV_ASSERT(false);
			return 0;
		}
	}
}

// The name a resource goes by in the memory report: its own, or the place in the code that made it.
static String _report_name(const String &p_debug_name, const RenderingDevice::CreationSite &p_site) {
	if (!p_debug_name.is_empty()) {
		return p_debug_name;
	}
	if (p_site.file == nullptr) {
		return "(unnamed) from a script or extension";
	}
	return vformat("(unnamed) %s:%d", String::utf8(p_site.file).replace_char('\\', '/').get_file(), p_site.line);
}

void RenderingDevice::_log_memory_report() {
	_THREAD_SAFE_METHOD_

	struct Entry {
		uint64_t size = 0;
		String name;
		uint32_t width = 0;
		uint32_t height = 0;
		uint32_t layers = 0;
		uint32_t mipmaps = 0;
		DataFormat format = DATA_FORMAT_MAX;
		bool operator<(const Entry &p_other) const { return size > p_other.size; }
	};
	LocalVector<Entry> entries;
	uint64_t render_buffer_bytes = 0;
	uint64_t other_bytes = 0;
	uint32_t render_buffer_count = 0;
	for (const RID &rid : texture_owner.get_owned_list()) {
		const Texture *texture = texture_owner.get_or_null(rid);
		if (texture == nullptr) {
			continue;
		}
		uint64_t size = 0;
		if (texture->owner.is_null() && texture->driver_id) {
			size += driver->texture_get_allocation_size(texture->driver_id);
		}
		if (texture->shared_fallback != nullptr && texture->shared_fallback->texture) {
			size += driver->texture_get_allocation_size(texture->shared_fallback->texture);
		}
		if (size == 0) {
			continue;
		}
		Entry entry;
		entry.size = size;
		entry.name = _report_name(texture->debug_name, texture->creation_site);
		entry.width = texture->width;
		entry.height = texture->height;
		entry.layers = texture->layers;
		entry.mipmaps = texture->mipmaps;
		entry.format = texture->format;
		if (entry.name.begins_with("RenderBuffer")) {
			render_buffer_bytes += size;
			render_buffer_count++;
		} else {
			other_bytes += size;
		}
		entries.push_back(entry);
	}
	entries.sort();
	const double mb = 1.0 / (1024.0 * 1024.0);
	print_line(vformat("RD memory (frame %d): total %.1f MB, textures %.1f MB (render buffers %.1f MB in %d, other %.1f MB), buffers %.1f MB, acceleration structures %.1f MB.",
			int64_t(frames_drawn), driver->get_total_memory_used() * mb, (render_buffer_bytes + other_bytes) * mb, render_buffer_bytes * mb, render_buffer_count,
			other_bytes * mb, buffer_memory.get() * mb, get_memory_usage(MEMORY_ACCELERATION_STRUCTURES) * mb));
	{
		// Where the card's memory goes beyond the resources above: the allocator's blocks hold the allocations and the
		// free space between them; the process usage the driver reports (VK_EXT_memory_budget) adds what the driver
		// allocates outside the allocator (pipelines, descriptor heaps, internal buffers, DLSS/NGX, the swapchain). A tool
		// such as nvidia-smi adds the other processes on the card.
		uint64_t video_budget = 0;
		uint64_t video_usage = 0;
		driver->get_video_memory_info(video_budget, video_usage);
		uint64_t allocation_bytes = 0;
		uint64_t block_bytes = 0;
		uint32_t allocation_count = 0;
		uint32_t block_count = 0;
		driver->get_allocator_memory_info(allocation_bytes, allocation_count, block_bytes, block_count);
		print_line(vformat("  video memory: process %.1f MB of budget %.1f MB; allocator blocks %.1f MB in %d, allocations %.1f MB in %d, free inside blocks %.1f MB; outside the allocator %.1f MB.",
				video_usage * mb, video_budget * mb, block_bytes * mb, block_count, allocation_bytes * mb, allocation_count,
				(int64_t(block_bytes) - int64_t(allocation_bytes)) * mb, (int64_t(video_usage) - int64_t(block_bytes)) * mb));
		uint32_t free_ranges = 0;
		uint64_t largest_free = 0;
		driver->get_allocator_free_ranges(free_ranges, largest_free);
		if (free_ranges > 0) {
			// Fragmentation check: the free space above split into ranges. A mean range far below the largest
			// allocations being made means freed holes new allocations can't reuse.
			const int64_t free_bytes = int64_t(block_bytes) - int64_t(allocation_bytes);
			print_line(vformat("  free inside blocks: %d ranges, largest %.1f MB, mean %.2f MB.", free_ranges, largest_free * mb,
					free_bytes > 0 ? double(free_bytes) / free_ranges * mb : 0.0));
		}
		uint64_t shared_used = 0;
		uint32_t shared_ranges = 0;
		uint64_t shared_bytes = 0;
		uint32_t shared_count = 0;
		driver->get_shared_buffer_info(shared_used, shared_ranges, shared_bytes, shared_count);
		if (shared_count > 0) {
			print_line(vformat("  small buffers: %d, %.1f MB, in %d shared buffers of %.1f MB.", shared_ranges, shared_used * mb, shared_count, shared_bytes * mb));
		}
	}
	const uint32_t shown = MIN(entries.size(), 32u);
	for (uint32_t i = 0; i < shown; i++) {
		const Entry &e = entries[i];
		print_line(vformat("  %8.1f MB  %dx%d x%d mips %d  format %d  %s", e.size * mb, e.width, e.height, e.layers, e.mipmaps, int(e.format), e.name));
	}

	// The largest buffers (storage buffers hold the path tracer's per-pixel state: reservoirs, G-buffer, caches).
	entries.clear();
	RID_Owner<Buffer, true> *buffer_owners[] = { &storage_buffer_owner, &uniform_buffer_owner, &texture_buffer_owner, &vertex_buffer_owner };
	const char *buffer_kinds[] = { "storage", "uniform", "texture", "vertex" };
	for (uint32_t k = 0; k < 4; k++) {
		RID_Owner<Buffer, true> *owner = buffer_owners[k];
		for (const RID &rid : owner->get_owned_list()) {
			const Buffer *buffer = owner->get_or_null(rid);
			if (buffer == nullptr || !buffer->driver_id) {
				continue;
			}
			Entry entry;
			entry.size = driver->buffer_get_allocation_size(buffer->driver_id);
			entry.name = String(buffer_kinds[k]) + " " + _report_name(buffer->debug_name, buffer->creation_site);
			entries.push_back(entry);
		}
	}
	for (const RID &rid : index_buffer_owner.get_owned_list()) {
		const IndexBuffer *buffer = index_buffer_owner.get_or_null(rid);
		if (buffer == nullptr || !buffer->driver_id || buffer->is_range) {
			continue;
		}
		Entry entry;
		entry.size = driver->buffer_get_allocation_size(buffer->driver_id);
		entry.name = String("index ") + _report_name(buffer->debug_name, buffer->creation_site);
		entries.push_back(entry);
	}
	entries.sort();
	const uint32_t buffers_shown = MIN(entries.size(), 16u);
	for (uint32_t i = 0; i < buffers_shown; i++) {
		print_line(vformat("  %8.1f MB  buffer %s", entries[i].size * mb, entries[i].name));
	}

	// Buffers the RID owners don't hold but buffer_memory counts: TLAS instance staging, acceleration structure scratch,
	// keyed TLAS records.
	uint64_t owned_bytes = 0;
	for (const Entry &e : entries) {
		owned_bytes += e.size;
	}
	uint64_t staging_bytes = 0;
	uint32_t staging_count = 0;
	uint32_t staging_most = 0;
	uint64_t as_scratch_bytes = 0;
	uint64_t keyed_bytes = 0;
	const uint64_t instance_size = driver->api_trait_get(RDD::API_TRAIT_ACCELERATION_STRUCTURE_INSTANCE_SIZE);
	for (const RID &rid : acceleration_structure_owner.get_owned_list()) {
		const AccelerationStructure *as = acceleration_structure_owner.get_or_null(rid);
		if (as == nullptr) {
			continue;
		}
		staging_bytes += uint64_t(as->instance_buffers.size()) * instance_size * as->max_instance_count;
		staging_count += as->instance_buffers.size();
		staging_most = MAX(staging_most, as->instance_buffers.size());
		if (as->scratch_buffer) {
			as_scratch_bytes += driver->buffer_get_allocation_size(as->scratch_buffer);
		}
		if (as->keyed.buffer) {
			keyed_bytes += instance_size * MAX(as->max_instance_count, 1u);
		}
	}
	print_line(vformat("  buffers outside the RID owners: %.1f MB (TLAS instance staging %.1f MB in %d buffers, at most %d on one TLAS; BLAS/TLAS own scratch %.1f MB; shared build scratch %.1f MB; keyed TLAS records %.1f MB)",
			(int64_t(buffer_memory.get()) - int64_t(owned_bytes)) * mb, staging_bytes * mb, staging_count, staging_most, as_scratch_bytes * mb,
			acceleration_structure_scratch.size * mb, keyed_bytes * mb));

	// The same buffers grouped by name without its " [key]" part: a leak of many small buffers shows as a group whose
	// count keeps growing.
	HashMap<String, Entry> groups;
	for (const Entry &e : entries) {
		const int bracket = e.name.find(" [");
		const String key = bracket >= 0 ? e.name.substr(0, bracket) : e.name;
		Entry &group = groups[key];
		group.name = key;
		group.size += e.size;
		group.width++; // The count.
	}
	LocalVector<Entry> grouped;
	for (const KeyValue<String, Entry> &kv : groups) {
		grouped.push_back(kv.value);
	}
	grouped.sort();
	const uint32_t groups_shown = MIN(grouped.size(), 16u);
	for (uint32_t i = 0; i < groups_shown; i++) {
		print_line(vformat("  %8.1f MB  in %d buffers  %s", grouped[i].size * mb, grouped[i].width, grouped[i].name));
	}

	// One machine-readable line of budget categories (docs/ideas/vram-budget.md), for gates and run-to-run comparison.
	// Buffers fall into a category by their name's prefix; "unattributed" is whatever nobody named yet.
	uint64_t cat_mesh = 0;
	uint64_t cat_multimesh = 0;
	uint64_t cat_rt_geometry = 0;
	uint64_t cat_pt_state = 0;
	uint64_t cat_geometry_pool = 0; // docs/ideas/geometry-streaming-pool.md
	uint64_t cat_geometry_root = 0;
	uint64_t cat_clas_pool = 0; // Persistent CLAS of streamed groups: acceleration structures kept in a buffer.
	uint64_t cat_level_blas_pool = 0; // Cached cluster LOD level BLASes (rendering/streaming/level_blas_pool_mb).
	uint64_t cat_unattributed = 0;
	uint64_t cat_other_buffers = 0;
	for (const Entry &e : entries) {
		const int space = e.name.find(" ");
		const String name = space >= 0 ? e.name.substr(space + 1) : e.name; // Without the buffer kind.
		if (name.begins_with("Geometry pool")) {
			cat_geometry_pool += e.size;
		} else if (name.begins_with("Geometry root")) {
			cat_geometry_root += e.size;
		} else if (name.begins_with("CLAS pool")) {
			cat_clas_pool += e.size;
		} else if (name.begins_with("Level BLAS pool")) {
			cat_level_blas_pool += e.size;
		} else if (name.begins_with("Mesh ") || name.begins_with("Skeleton")) {
			cat_mesh += e.size;
		} else if (name.begins_with("MultiMesh")) {
			cat_multimesh += e.size;
		} else if (name.begins_with("RT MM") || name.begins_with("RT vertex capture") || name.begins_with("RT cage") || name.begins_with("RT deformed") ||
				name.begins_with("RT cluster") || name.begins_with("RT OMM") || name.begins_with("RT swept sphere") || name.begins_with("RT procedural") ||
				name.begins_with("RT BLAS") || name.begins_with("RT grass rest records")) {
			// Grass rest records are the copies' rest transforms and variants, geometry the hits read in place of a
			// capture (render_raytracing.cpp, RestTile), so they count with it rather than as path tracer state.
			cat_rt_geometry += e.size;
		} else if (name.begins_with("RT ")) {
			cat_pt_state += e.size;
		} else if (name.begins_with("(unnamed)")) {
			cat_unattributed += e.size;
		} else {
			cat_other_buffers += e.size;
		}
	}
	uint64_t cat_blas = 0;
	uint64_t cat_blas_captured = 0;
	uint64_t cat_tlas = 0;
	for (const RID &rid : acceleration_structure_owner.get_owned_list()) {
		const AccelerationStructure *as = acceleration_structure_owner.get_or_null(rid);
		if (as == nullptr || !as->driver_id) {
			continue;
		}
		const uint64_t size = driver->acceleration_structure_get_size_bytes(as->driver_id);
		if (as->type == RDD::ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL) {
			cat_tlas += size;
		} else if (as->debug_name.contains("captured")) {
			cat_blas_captured += size;
		} else {
			cat_blas += size;
		}
	}
	{
		uint64_t video_budget = 0;
		uint64_t video_usage = 0;
		driver->get_video_memory_info(video_budget, video_usage);
		uint64_t allocation_bytes = 0;
		uint64_t block_bytes = 0;
		uint32_t allocation_count = 0;
		uint32_t block_count = 0;
		driver->get_allocator_memory_info(allocation_bytes, allocation_count, block_bytes, block_count);
		const int64_t scratch_staging = int64_t(buffer_memory.get()) - int64_t(owned_bytes);
		print_line(vformat("RD memory categories (MB, frame %d): process=%.1f outside_allocator=%.1f allocator_free=%.1f render_targets=%.1f textures=%.1f blas=%.1f blas_captured=%.1f tlas=%.1f rt_geometry=%.1f mesh=%.1f multimesh=%.1f pt_state=%.1f scratch_staging=%.1f other_buffers=%.1f unattributed=%.1f geometry_pool=%.1f geometry_root=%.1f clas_pool=%.1f level_blas_pool=%.1f compiles_in_flight=%d",
				int64_t(frames_drawn), video_usage * mb, (int64_t(video_usage) - int64_t(block_bytes)) * mb, (int64_t(block_bytes) - int64_t(allocation_bytes)) * mb,
				render_buffer_bytes * mb, other_bytes * mb, cat_blas * mb, cat_blas_captured * mb, cat_tlas * mb, cat_rt_geometry * mb, cat_mesh * mb, cat_multimesh * mb,
				cat_pt_state * mb, scratch_staging * mb, cat_other_buffers * mb, cat_unattributed * mb, cat_geometry_pool * mb, cat_geometry_root * mb, cat_clas_pool * mb, cat_level_blas_pool * mb,
				// Pipelines still compiling: memory still rises as they land (a hit group brings its surfaces into the ray
				// traced scene), so a growth gate judges only the samples after warm-up (tools/vram_gate.py).
				int64_t(pipeline_hash_map_rd_compilations_in_flight.get() + rendering_rt_compiles_in_flight.get())));
	}

	// Acceleration structures grouped the same way, with how many of each group live in compacted storage.
	HashMap<String, Entry> as_groups;
	for (const RID &rid : acceleration_structure_owner.get_owned_list()) {
		const AccelerationStructure *as = acceleration_structure_owner.get_or_null(rid);
		if (as == nullptr || !as->driver_id) {
			continue;
		}
		const String name = as->debug_name.is_empty() ? String(as->type == RDD::ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL ? "(unnamed TLAS)" : "(unnamed BLAS)") : as->debug_name;
		const int bracket = name.find(" [");
		const String key = bracket >= 0 ? name.substr(0, bracket) : name;
		Entry &group = as_groups[key];
		group.name = key;
		group.size += driver->acceleration_structure_get_size_bytes(as->driver_id);
		group.width++; // The count.
		group.height += as->compacted ? 1 : 0;
		group.layers += as->compactable ? 1 : 0;
	}
	grouped.clear();
	for (const KeyValue<String, Entry> &kv : as_groups) {
		grouped.push_back(kv.value);
	}
	grouped.sort();
	const uint32_t as_groups_shown = MIN(grouped.size(), 16u);
	for (uint32_t i = 0; i < as_groups_shown; i++) {
		print_line(vformat("  %8.1f MB  in %d acceleration structures (%d compactable, %d compacted)  %s", grouped[i].size * mb, grouped[i].width, grouped[i].layers, grouped[i].height, grouped[i].name));
	}
}

uint64_t RenderingDevice::get_video_memory_budget() const {
	uint64_t budget = 0;
	uint64_t usage = 0;
	driver->get_video_memory_info(budget, usage);
	return budget;
}

uint64_t RenderingDevice::get_video_memory_usage() const {
	uint64_t budget = 0;
	uint64_t usage = 0;
	driver->get_video_memory_info(budget, usage);
	return usage;
}

void RenderingDevice::_on_project_settings_changed() {
	recording_settings_dirty.set();
}

void RenderingDevice::_update_recording_settings() {
	if (recording_settings_follow) {
		const bool parallel = bool(GLOBAL_GET("rendering/rendering_device/parallel_command_recording")) && device.type != RenderingContextDriver::DEVICE_TYPE_CPU;
		draw_graph.set_parallel_recording(parallel, 0);
	}
	if (async_settings_follow && async_compute_queue) {
		// The queue exists only if async compute was on at launch; the setting can then turn its use off and on.
		const bool async = GLOBAL_GET("rendering/rendering_device/async_compute");
		draw_graph.set_async_compute(async ? async_compute_queue_family : RDD::CommandQueueFamilyID());
	}
	if (async_fill_settings_follow) {
		draw_graph.set_async_fill(GLOBAL_GET("rendering/rendering_device/async_compute_fill"));
	}
	if (async_builds_settings_follow) {
		draw_graph.set_async_builds_beside_draws(GLOBAL_GET("rendering/rendering_device/async_compute_builds_beside_draws"));
	}
	if (async_quiet_settings_follow) {
		draw_graph.set_async_quiet(GLOBAL_GET("rendering/rendering_device/async_compute_quiet_main_queue"));
	}
	if (frame_overlap_settings_follow) {
		draw_graph.set_frame_overlap(GLOBAL_GET("rendering/rendering_device/async_compute_frame_overlap"));
	}
	if (engine_order_settings_follow) {
		draw_graph.set_engine_order(GLOBAL_GET("rendering/rendering_device/engine_order"));
	}
	if (pass_overlap_settings_follow) {
		draw_graph.set_pass_overlap(GLOBAL_GET("rendering/rendering_device/pass_overlap"));
	}
}

uint32_t RenderingDevice::_dispose_count(int p_frame) const {
	const Frame &f = frames[p_frame];
	return f.buffers_to_dispose_of.size() + f.textures_to_dispose_of.size() + f.framebuffers_to_dispose_of.size() + f.samplers_to_dispose_of.size() +
			f.shaders_to_dispose_of.size() + f.uniform_sets_to_dispose_of.size() + f.render_pipelines_to_dispose_of.size() + f.compute_pipelines_to_dispose_of.size() +
			f.acceleration_structures_to_dispose_of.size() + f.micromaps_to_dispose_of.size() + f.raytracing_pipelines_to_dispose_of.size();
}

void RenderingDevice::_begin_frame(bool p_presented) {
	GodotProfileZoneGroupedFirst(_profile_zone, "_stall_for_frame");
	// Before writing to this frame, wait for it to be finished.
	if (unlikely(FrameCpuStats::enabled()) && p_presented && is_main_instance) {
		// Frame CPU split: the frame pacing wait (the GPU is still on the frame this one reuses).
		const uint64_t wait_begin = OS::get_singleton()->get_ticks_usec();
		_stall_for_frame(frame);
		FrameCpuStats::add(FrameCpuStats::DRAW_END_FRAME_WAIT, OS::get_singleton()->get_ticks_usec() - wait_begin);
	} else {
		_stall_for_frame(frame);
	}

	if (unlikely(SlowCallTrace::enabled) && is_main_instance) {
		SlowCallTrace::frame_uploads_done();
	}

	if (recording_settings_dirty.is_set()) {
		recording_settings_dirty.clear();
		_update_recording_settings();
	}

	if (command_pool_reset_enabled) {
		GodotProfileZoneGrouped(_profile_zone, "driver->command_pool_reset");
		bool reset = driver->command_pool_reset(frames[frame].command_pool);
		ERR_FAIL_COND(!reset);
	}

	if (p_presented) {
		GodotProfileZoneGrouped(_profile_zone, "update_perf_report");
		update_perf_report();
		driver->linear_uniform_set_pools_reset(frame);
	}

	// Begin recording on the frame's command buffers.
	GodotProfileZoneGrouped(_profile_zone, "driver->begin_segment");
	driver->begin_segment(frame, frames_drawn++);
	GodotProfileZoneGrouped(_profile_zone, "driver->command_buffer_begin");
	driver->command_buffer_begin(frames[frame].command_buffer);

	// Reset the graph.
	GodotProfileZoneGrouped(_profile_zone, "draw_graph.begin");
	draw_graph.begin();

	// Erase pending resources.
	GodotProfileZoneGrouped(_profile_zone, "_free_pending_resources");
	static const bool lifetime_selftest = OS::get_singleton()->get_environment("BERLENGA_RD_LIFETIME_SELFTEST") == "1";
	// On the first frame from 8 that came through swap_buffers() (a stall for all frames also begins a frame, with
	// no advance, so a fixed frame number can miss the window).
	static bool lifetime_selftest_done = false;
	if (lifetime_selftest && !lifetime_selftest_done && dispose_count_at_advance >= 0 && frames_drawn >= 8) {
		lifetime_selftest_done = true;
		// Proves the check below fires: a buffer queued here would be freed before the frames in flight finish.
		Buffer probe;
		probe.driver_id = driver->buffer_create(256, RDD::BUFFER_USAGE_STORAGE_BIT, RDD::MEMORY_ALLOCATION_TYPE_GPU, frames_drawn);
		probe.size = 256;
		buffer_memory.add(probe.size);
		frames[frame].buffers_to_dispose_of.push_back(probe);
		// A free through _dispose_frame() in the same window (as a download callback's) must not count.
		Buffer routed;
		routed.driver_id = driver->buffer_create(256, RDD::BUFFER_USAGE_STORAGE_BIT, RDD::MEMORY_ALLOCATION_TYPE_GPU, frames_drawn);
		routed.size = 256;
		buffer_memory.add(routed.size);
		frames[_dispose_frame()].buffers_to_dispose_of.push_back(routed);
	}
	if (dispose_count_at_advance >= 0) {
		const uint32_t now = _dispose_count(frame);
		if (now > uint32_t(dispose_count_at_advance)) {
			lifetime_violations++;
			if (lifetime_violations <= 8) {
				ERR_PRINT(vformat("RD lifetime: %d resource(s) were queued for disposal on frame %d after it came round and before its pending frees; they are freed now while the frames still in flight may use them. Queue them on frames[_dispose_frame()], not frames[frame].", now - uint32_t(dispose_count_at_advance), frames_drawn));
			}
		}
		dispose_count_at_advance = -1;
	}
	_free_pending_resources(frame);
	_acceleration_structure_compaction_begin_frame();
	// After this frame's pending resources are freed: a shrunk scratch buffer goes to this frame's list and is freed
	// when the frame comes round again, after the frames still in flight (which may build with it) have finished.
	_acceleration_structure_scratch_trim();

	// Advance staging buffers if used.
	if (upload_staging_buffers.used) {
		upload_staging_buffers.current = (upload_staging_buffers.current + 1) % upload_staging_buffers.blocks.size();
		upload_staging_buffers.used = false;
	}

	if (download_staging_buffers.used) {
		download_staging_buffers.current = (download_staging_buffers.current + 1) % download_staging_buffers.blocks.size();
		download_staging_buffers.used = false;
	}

	if (frames[frame].timestamp_count) {
		driver->timestamp_query_pool_get_results(frames[frame].timestamp_pool, frames[frame].timestamp_count, frames[frame].timestamp_result_values.ptr());
		driver->command_timestamp_query_pool_reset(frames[frame].command_buffer, frames[frame].timestamp_pool, frames[frame].timestamp_count);
		if (frames[frame].pipeline_statistics_pool) {
			_accumulate_pipeline_statistics();
			driver->command_pipeline_statistics_query_pool_reset(frames[frame].command_buffer, frames[frame].pipeline_statistics_pool, frames[frame].timestamp_count);
		}
		SWAP(frames[frame].timestamp_names, frames[frame].timestamp_result_names);
		SWAP(frames[frame].timestamp_cpu_values, frames[frame].timestamp_cpu_result_values);
	}

	// A flush in the middle of a frame (texture_get_data()) begins the same frame again and reads its timestamps here.
	// The next frame's slot is then empty when that one was flushed too, and the flushed results are the latest: they
	// are served until newer ones come, or a program that reads an image back every frame would never see a GPU time.
	const bool has_timestamps = frames[frame].timestamp_count > 0;
	if (has_timestamps || (p_presented && !timestamp_results_flushed)) {
		timestamp_results_frame = frame;
	}
	timestamp_results_flushed = !p_presented && (has_timestamps || timestamp_results_flushed);
	if (has_timestamps || p_presented) { // A flush with none of its own leaves the results already read in place.
		frames[frame].timestamp_result_count = frames[frame].timestamp_count;
	}
	frames[frame].timestamp_count = 0;
	frames[frame].index = Engine::get_singleton()->get_frames_drawn();

	// Downloads that callbacks asked for while others landed. (Not where a full wait begins the frame again: a download may be
	// halfway through its parts there.)
	if (p_presented && !downloads_asked_landing.is_empty()) {
		LocalVector<DownloadAskedLanding> asked = std::move(downloads_asked_landing);
		downloads_asked_landing.clear();
		for (const DownloadAskedLanding &download : asked) {
			if (download.texture) {
				texture_get_data_async(download.rid, download.offset_or_layer, download.callback);
			} else {
				buffer_get_data_async(download.rid, download.callback, download.offset_or_layer, download.size);
			}
		}
	}
}

void RenderingDevice::_end_frame(bool p_frame_goes_on) {
	if (draw_list.active) {
		ERR_PRINT("Found open draw list at the end of the frame, this should never happen (further drawing will likely not work).");
	}

	if (compute_list.active) {
		ERR_PRINT("Found open compute list at the end of the frame, this should never happen (further compute will likely not work).");
	}

	if (raytracing_list.active) {
		ERR_PRINT("Found open raytracing list at the end of the frame, this should never happen (further raytracing will likely not work).");
	}

	// The command buffer must be copied into a stack variable as the driver workarounds can change the command buffer in use.
	RDD::CommandBufferID command_buffer = frames[frame].command_buffer;
	GodotProfileZoneGroupedFirst(_profile_zone, "_submit_transfer_workers");
	_submit_transfer_workers(command_buffer);
	GodotProfileZoneGrouped(_profile_zone, "_submit_transfer_barriers");
	_submit_transfer_barriers(command_buffer);

	GodotProfileZoneGrouped(_profile_zone, "draw_graph.end");
	if (p_frame_goes_on) {
		draw_graph.carry_discardable_attachments();
	} else {
		draw_graph.clear_carried_attachments();
	}
	// RD_FULL_BARRIERS=1: every level waits for all earlier work (a test for a missing dependency: frames that change
	// with it point at one).
	static const bool full_barriers_env = OS::get_singleton()->get_environment("RD_FULL_BARRIERS").to_int() != 0;
	draw_graph.end(RENDER_GRAPH_REORDER == 1, RENDER_GRAPH_FULL_BARRIERS == 1 || full_barriers_env, command_buffer, frames[frame].command_buffer_pool);
	GodotProfileZoneGrouped(_profile_zone, "driver->command_buffer_end");
	driver->command_buffer_end(command_buffer);
	GodotProfileZoneGrouped(_profile_zone, "driver->end_segment");
	driver->end_segment();
}

void RenderingDevice::execute_chained_cmds(bool p_present_swap_chain, RenderingDeviceDriver::FenceID p_draw_fence,
		RenderingDeviceDriver::SemaphoreID p_dst_draw_semaphore_to_signal) {
	// Execute command buffers and use semaphores to wait on the execution of the previous one.
	// Normally there's only one command buffer, but driver workarounds can force situations where
	// there'll be more.
	uint32_t command_buffer_count = 1;
	RDG::CommandBufferPool &buffer_pool = frames[frame].command_buffer_pool;
	if (buffer_pool.buffers_used > 0) {
		command_buffer_count += buffer_pool.buffers_used;
		buffer_pool.buffers_used = 0;
	}

	thread_local LocalVector<RDD::SwapChainID> swap_chains;
	swap_chains.clear();

	// Instead of having just one command; we have potentially many (which had to be split due to an
	// Adreno workaround on mobile, only if the workaround is active). Thus we must execute all of them
	// and chain them together via semaphores as dependent executions.
	thread_local LocalVector<RDD::SemaphoreID> wait_semaphores;
	wait_semaphores = frames[frame].semaphores_to_wait_on;

	// Frame overlap (async-frame-overlap.md): the previous frame signalled one semaphore per group where its tail
	// began. This frame's early groups go to their queues first, each waiting on its own, beside that tail; the first
	// main queue submission waits on the rest, so every one is waited once.
	RDG::CommandBufferPool *previous_pool = frames.size() > 1 ? &frames[(frame + frames.size() - 1) % frames.size()].command_buffer_pool : nullptr;
	const uint8_t early_groups = (previous_pool && previous_pool->tail_signalled && !buffer_pool.submissions.is_empty()) ? buffer_pool.early_groups : uint8_t(0);
	// The prefix (the leading copies early groups read) goes first on their queue, after the previous tail began when
	// it was signalled; the first main submission waits for it.
	const int8_t prefix_group = buffer_pool.submissions.is_empty() ? int8_t(-1) : buffer_pool.prefix_group;
	const bool previous_tail = previous_pool && previous_pool->tail_signalled;
	// An async group's submissions: one, or one per piece of a divided acceleration structure batch.
	const auto execute_async_group = [&](uint32_t p_group, RDD::SemaphoreID p_wait) {
		const uint32_t later_pieces = p_group == RDG::ASYNC_GROUP_AS_BATCH ? buffer_pool.async_batch_buffers_used : 0;
		for (uint32_t p = 0; p <= later_pieces; p++) {
			driver->command_queue_execute_and_present(async_compute_group_queues[p_group],
					p == 0 ? VectorView<RDD::SemaphoreID>(p_wait) : VectorView<RDD::SemaphoreID>(),
					p == 0 ? buffer_pool.async_buffers[p_group] : buffer_pool.async_batch_buffers[p - 1],
					p == later_pieces ? VectorView<RDD::SemaphoreID>(buffer_pool.async_join_semaphores[p_group]) : VectorView<RDD::SemaphoreID>(), RDD::FenceID(), {});
		}
	};
	if (prefix_group >= 0) {
		const RDD::SemaphoreID prefix_wait = previous_tail ? previous_pool->tail_semaphores[RDG::ASYNC_GROUP_MAX] : RDD::SemaphoreID();
		driver->command_queue_execute_and_present(async_compute_group_queues[prefix_group], prefix_wait ? VectorView<RDD::SemaphoreID>(prefix_wait) : VectorView<RDD::SemaphoreID>(), buffer_pool.prefix_buffer, buffer_pool.prefix_semaphore, RDD::FenceID(), {});
		wait_semaphores.push_back(buffer_pool.prefix_semaphore);
	} else if (previous_tail) {
		wait_semaphores.push_back(previous_pool->tail_semaphores[RDG::ASYNC_GROUP_MAX]);
	}
	if (previous_tail) {
		for (uint32_t g = 0; g < RDG::ASYNC_GROUP_MAX; g++) {
			if (early_groups & (1u << g)) {
				execute_async_group(g, previous_pool->tail_semaphores[g]);
			} else {
				wait_semaphores.push_back(previous_pool->tail_semaphores[g]);
			}
		}
		previous_pool->tail_signalled = false;
	}

	if (!buffer_pool.submissions.is_empty()) {
		// A planned frame (parallel recording, async compute): its main queue submissions in order, the async compute
		// batch between the fork and the join. Submissions on one queue are ordered by the barriers they record, as
		// one command buffer would be; the semaphores order the two queues.
		DEV_ASSERT(command_buffer_count == 1);
		buffer_pool.parallel_buffers_used = 0;
		const uint32_t submission_count = buffer_pool.submissions.size();
		// Groups planned early whose previous tail was not signalled fork from the first submission instead.
		const uint8_t early_fallback = buffer_pool.early_groups & ~early_groups;
		for (uint32_t i = 0; i < submission_count; i++) {
			const RDG::CommandBufferPool::Submission &submission = buffer_pool.submissions[i];
			const bool last = i == submission_count - 1;
			const uint8_t signal_forks = submission.signal_async_forks | (i == 0 ? early_fallback : uint8_t(0));
			for (uint32_t g = 0; g < RDG::ASYNC_GROUP_MAX; g++) {
				if (submission.wait_async_joins & (1u << g)) {
					wait_semaphores.push_back(buffer_pool.async_join_semaphores[g]);
				}
			}
			thread_local LocalVector<RDD::SemaphoreID> signal_semaphores;
			signal_semaphores.clear();
			for (uint32_t g = 0; g < RDG::ASYNC_GROUP_MAX; g++) {
				if (signal_forks & (1u << g)) {
					signal_semaphores.push_back(buffer_pool.async_fork_semaphores[g]);
				}
			}
			if (submission.signal_tail && frames.size() > 1 && buffer_pool.tail_semaphores[0]) {
				for (uint32_t g = 0; g <= RDG::ASYNC_GROUP_MAX; g++) {
					signal_semaphores.push_back(buffer_pool.tail_semaphores[g]);
				}
				buffer_pool.tail_signalled = true;
			}
			if (last && p_dst_draw_semaphore_to_signal) {
				signal_semaphores.push_back(p_dst_draw_semaphore_to_signal);
			}
			if (last && p_present_swap_chain) {
				swap_chains = frames[frame].swap_chains_to_present;
			}
			driver->command_queue_execute_and_present(main_queue, wait_semaphores, VectorView<RDD::CommandBufferID>(&buffer_pool.submit_buffers[submission.first_buffer], submission.buffer_count),
					signal_semaphores, last ? p_draw_fence : RDD::FenceID(), last ? VectorView<RDD::SwapChainID>(swap_chains) : VectorView<RDD::SwapChainID>());
			wait_semaphores.clear();
			// The groups forked here, in the async queue's order (the order of their forks).
			for (uint32_t k = 0; k < buffer_pool.async_order_count; k++) {
				const uint32_t g = buffer_pool.async_order[k];
				if (signal_forks & (1u << g)) {
					execute_async_group(g, buffer_pool.async_fork_semaphores[g]);
				}
			}
		}
		buffer_pool.submissions.clear();
		frames[frame].semaphores_to_wait_on.clear();
		return;
	}

	for (uint32_t i = 0; i < command_buffer_count; i++) {
		RDD::CommandBufferID command_buffer;
		RDD::SemaphoreID signal_semaphore;
		RDD::FenceID signal_fence;
		if (i > 0) {
			command_buffer = buffer_pool.buffers[i - 1];
		} else {
			command_buffer = frames[frame].command_buffer;
		}

		if (i == (command_buffer_count - 1)) {
			// This is the last command buffer, it should signal the semaphore & fence.
			signal_semaphore = p_dst_draw_semaphore_to_signal;
			signal_fence = p_draw_fence;

			if (p_present_swap_chain) {
				// Just present the swap chains as part of the last command execution.
				swap_chains = frames[frame].swap_chains_to_present;
			}
		} else {
			signal_semaphore = buffer_pool.semaphores[i];
			// Semaphores always need to be signaled if it's not the last command buffer.
		}

		driver->command_queue_execute_and_present(main_queue, wait_semaphores, command_buffer,
				signal_semaphore ? signal_semaphore : VectorView<RDD::SemaphoreID>(), signal_fence,
				swap_chains);

		// Make the next command buffer wait on the semaphore signaled by this one.
		wait_semaphores.resize(1);
		wait_semaphores[0] = signal_semaphore;
	}

	frames[frame].semaphores_to_wait_on.clear();
}

void RenderingDevice::_execute_frame(bool p_present) {
	// Check whether this frame should present the swap chains and in which queue.
	const bool frame_can_present = p_present && !frames[frame].swap_chains_to_present.is_empty();
	const bool separate_present_queue = main_queue != present_queue;

	// The semaphore is required if the frame can be presented and a separate present queue is used;
	// since the separate queue will wait for that semaphore before presenting.
	const RDD::SemaphoreID semaphore = (frame_can_present && separate_present_queue)
			? frames[frame].semaphore
			: RDD::SemaphoreID(nullptr);
	const bool present_swap_chain = frame_can_present && !separate_present_queue;

	execute_chained_cmds(present_swap_chain, frames[frame].fence, semaphore);
	// Indicate the fence has been signaled so the next time the frame's contents need to be
	// used, the CPU needs to wait on the work to be completed.
	frames[frame].fence_signaled = true;

	if (frame_can_present) {
		if (separate_present_queue) {
			// Issue the presentation separately if the presentation queue is different from the main queue.
			driver->command_queue_execute_and_present(present_queue, frames[frame].semaphore, {}, {}, {}, frames[frame].swap_chains_to_present);
		}

		frames[frame].swap_chains_to_present.clear();
	}
}

// Of the arrays downloads leave to later ones (DownloadArrays): from how many bytes on they are kept (the allocator hands
// out smaller ones at no cost worth saving), how many (those a reader still holds are among them, and a valley's waters hold
// some fifty), for how many frames without a download that uses them, and how many bytes of them may lie idle: downloads
// whose size changes every frame each leave one that no other can use.
static constexpr uint32_t DOWNLOAD_ARRAY_SIZE_MIN = 16384;
static constexpr uint32_t DOWNLOAD_ARRAYS_MAX = 128;
static constexpr uint64_t DOWNLOAD_ARRAY_FRAMES_MAX = 120;
static constexpr uint64_t DOWNLOAD_ARRAYS_IDLE_BYTES_MAX = 64 * 1024 * 1024;

Vector<uint8_t> RenderingDevice::DownloadArrays::take(uint32_t p_size) {
	Vector<uint8_t> data;
	if (p_size >= DOWNLOAD_ARRAY_SIZE_MIN) {
		perf_feature_add(PERF_DOWNLOADS_LARGE, 1);
		for (uint32_t i = 0; i < kept.size(); i++) {
			if (kept[i].data.size() == int64_t(p_size) && !kept[i].data.is_shared()) {
				data = std::move(kept[i].data);
				kept.remove_at_unordered(i);
				perf_feature_add(PERF_DOWNLOADS_REUSED, 1);
				return data;
			}
		}
	}
	data.resize_uninitialized(p_size);
	return data;
}

void RenderingDevice::DownloadArrays::give(const Vector<uint8_t> &p_data, uint64_t p_frame) {
	if (p_data.size() < int64_t(DOWNLOAD_ARRAY_SIZE_MIN)) {
		return;
	}
	if (kept.size() >= DOWNLOAD_ARRAYS_MAX) {
		uint32_t oldest = 0;
		for (uint32_t i = 1; i < kept.size(); i++) {
			if (kept[i].frame < kept[oldest].frame) {
				oldest = i;
			}
		}
		kept.remove_at_unordered(oldest);
	}
	kept.push_back({ p_data, p_frame });
}

void RenderingDevice::DownloadArrays::trim(uint64_t p_frame) {
	uint64_t idle_bytes = 0; // Of those nobody else holds: letting go of the others frees nothing.
	for (uint32_t i = kept.size(); i > 0; i--) {
		if (p_frame - kept[i - 1].frame > DOWNLOAD_ARRAY_FRAMES_MAX) {
			kept.remove_at_unordered(i - 1);
		} else if (!kept[i - 1].data.is_shared()) {
			idle_bytes += kept[i - 1].data.size();
		}
	}
	while (idle_bytes > DOWNLOAD_ARRAYS_IDLE_BYTES_MAX) {
		int64_t oldest = -1;
		for (uint32_t i = 0; i < kept.size(); i++) {
			if (!kept[i].data.is_shared() && (oldest < 0 || kept[i].frame < kept[oldest].frame)) {
				oldest = i;
			}
		}
		if (oldest < 0) {
			break;
		}
		idle_bytes -= MIN(idle_bytes, uint64_t(kept[oldest].data.size())); // A reader may have let go of one since the sum.
		kept.remove_at_unordered(oldest);
	}
}

void RenderingDevice::_stall_for_frame(uint32_t p_frame) {
	if (frames[p_frame].fence_signaled) {
		GodotProfileZoneGroupedFirst(_profile_zone, "driver->fence_wait");
		stall_gpu_wait_since_usec.set(OS::get_singleton()->get_ticks_usec());
		driver->fence_wait(frames[p_frame].fence);
		stall_gpu_wait_since_usec.set(0);
		frames[p_frame].fence_signaled = false;
		download_arrays.trim(frames_drawn);

		// Flush any pending requests for asynchronous buffer downloads.
		if (!frames[p_frame].download_buffer_get_data_requests.is_empty()) {
			GodotProfileZoneGrouped(_profile_zone, "flush asynchronous buffer downloads");
			for (uint32_t i = 0; i < frames[p_frame].download_buffer_get_data_requests.size(); i++) {
				const BufferGetDataRequest &request = frames[p_frame].download_buffer_get_data_requests[i];
				PackedByteArray packed_byte_array;
				if (request.landed_size > 0) {
					packed_byte_array = request.landed;
					packed_byte_array.resize(request.size);
				} else {
					packed_byte_array = download_arrays.take(request.size);
				}

				uint32_t array_offset = request.landed_size;
				for (uint32_t j = 0; j < request.frame_local_count; j++) {
					uint32_t local_index = request.frame_local_index + j;
					const RDD::BufferCopyRegion &region = frames[p_frame].download_buffer_copy_regions[local_index];
					uint8_t *buffer_data = driver->buffer_map(frames[p_frame].download_buffer_staging_buffers[local_index]);
					memcpy(&packed_byte_array.write[array_offset], &buffer_data[region.dst_offset], region.size);
					driver->buffer_unmap(frames[p_frame].download_buffer_staging_buffers[local_index]);
					array_offset += region.size;
				}

				if (request.callback.is_null()) {
					download_landed = packed_byte_array; // A part: its request goes on with it.
				} else {
					const bool landing_already = downloads_landing; // A callback may itself wait for frames.
					downloads_landing = true;
					request.callback.call(packed_byte_array);
					downloads_landing = landing_already;
					download_arrays.give(packed_byte_array, frames_drawn);
				}
			}

			frames[p_frame].download_buffer_staging_buffers.clear();
			frames[p_frame].download_buffer_copy_regions.clear();
			frames[p_frame].download_buffer_get_data_requests.clear();
		}

		// Flush any pending requests for asynchronous texture downloads.
		if (!frames[p_frame].download_texture_get_data_requests.is_empty()) {
			GodotProfileZoneGrouped(_profile_zone, "flush asynchronous texture downloads");
			for (uint32_t i = 0; i < frames[p_frame].download_texture_get_data_requests.size(); i++) {
				const TextureGetDataRequest &request = frames[p_frame].download_texture_get_data_requests[i];
				uint32_t texture_size = get_image_format_required_size(request.format, request.width, request.height, request.depth, request.mipmaps);
				PackedByteArray packed_byte_array;
				if (!request.landed.is_empty()) {
					packed_byte_array = request.landed;
					packed_byte_array.resize(texture_size);
				} else {
					packed_byte_array = download_arrays.take(texture_size);
				}

				// Find the block size of the texture's format.
				uint32_t block_w = 0;
				uint32_t block_h = 0;
				get_compressed_image_format_block_dimensions(request.format, block_w, block_h);

				uint32_t block_size = get_compressed_image_format_block_byte_size(request.format);
				uint32_t pixel_size = get_image_format_pixel_size(request.format);
				uint32_t region_size = texture_download_region_size_px;

				for (uint32_t j = 0; j < request.frame_local_count; j++) {
					uint32_t local_index = request.frame_local_index + j;
					const RDD::BufferTextureCopyRegion &region = frames[p_frame].download_buffer_texture_copy_regions[local_index];
					uint32_t w = STEPIFY(request.width >> region.texture_subresource.mipmap, block_w);
					uint32_t h = STEPIFY(request.height >> region.texture_subresource.mipmap, block_h);
					uint32_t region_w = MIN(region_size, w - region.texture_offset.x);
					uint32_t region_h = MIN(region_size, h - region.texture_offset.y);

					uint8_t *buffer_data = driver->buffer_map(frames[p_frame].download_texture_staging_buffers[local_index]);
					const uint8_t *read_ptr = buffer_data + region.buffer_offset;
					uint8_t *write_ptr = packed_byte_array.ptrw() + frames[p_frame].download_texture_mipmap_offsets[local_index];
					uint32_t unit_size = pixel_size;
					if (block_w != 1 || block_h != 1) {
						unit_size = block_size;
					}

					write_ptr += ((region.texture_offset.y / block_h) * (w / block_w) + (region.texture_offset.x / block_w)) * unit_size;
					for (uint32_t y = region_h / block_h; y > 0; y--) {
						memcpy(write_ptr, read_ptr, (region_w / block_w) * unit_size);
						write_ptr += (w / block_w) * unit_size;
						read_ptr += region.row_pitch;
					}

					driver->buffer_unmap(frames[p_frame].download_texture_staging_buffers[local_index]);
				}

				if (request.callback.is_null()) {
					download_landed = packed_byte_array; // A part: its request goes on with it.
				} else {
					const bool landing_already = downloads_landing; // A callback may itself wait for frames.
					downloads_landing = true;
					request.callback.call(packed_byte_array);
					downloads_landing = landing_already;
					download_arrays.give(packed_byte_array, frames_drawn);
				}
			}

			GodotProfileZoneGrouped(_profile_zone, "clear buffers");
			frames[p_frame].download_texture_staging_buffers.clear();
			frames[p_frame].download_buffer_texture_copy_regions.clear();
			frames[p_frame].download_texture_mipmap_offsets.clear();
			frames[p_frame].download_texture_get_data_requests.clear();
		}
	}
}

void RenderingDevice::_stall_for_previous_frames() {
	for (uint32_t i = 0; i < frames.size(); i++) {
		_stall_for_frame(i);
	}
}

void RenderingDevice::_flush_and_stall_for_all_frames(bool p_begin_frame) {
	_stall_for_previous_frames();
	_end_frame(p_begin_frame);
	_execute_frame(false);

	if (p_begin_frame) {
		_begin_frame();
	} else {
		_stall_for_frame(frame);
	}
}

Error RenderingDevice::initialize(RenderingContextDriver *p_context, DisplayServerEnums::WindowID p_main_window) {
	ERR_RENDER_THREAD_GUARD_V(ERR_UNAVAILABLE);

	Error err;
	RenderingContextDriver::SurfaceID main_surface = 0;
	is_main_instance = (singleton == this) && (p_main_window != DisplayServerEnums::INVALID_WINDOW_ID);
	if (p_main_window != DisplayServerEnums::INVALID_WINDOW_ID) {
		// Retrieve the surface from the main window if it was specified.
		main_surface = p_context->surface_get_from_window(p_main_window);
		ERR_FAIL_COND_V(main_surface == 0, FAILED);
	}

	context = p_context;
	driver = context->driver_create();

	print_verbose("Devices:");
	int32_t device_index = Engine::get_singleton()->get_gpu_index();
	const uint32_t device_count = context->device_get_count();
	const bool device_index_out_of_range = (device_index >= int32_t(device_count));
	const bool detect_device = (device_index < 0) || device_index_out_of_range;

	if (device_index_out_of_range) {
		WARN_PRINT(vformat("The specified GPU index %d is out of range on this system (0-%d). Falling back to automatic device selection.", device_index, device_count - 1));
	}

	uint32_t device_type_score = 0;
	for (uint32_t i = 0; i < device_count; i++) {
		RenderingContextDriver::Device device_option = context->device_get(i);
		String name = device_option.name;
		String vendor = _get_device_vendor_name(device_option);
		String type = _get_device_type_name(device_option);
		bool present_supported = main_surface != 0 ? context->device_supports_present(i, main_surface) : false;
		print_verbose("  #" + itos(i) + ": " + vendor + " " + name + " - " + (present_supported ? "Supported" : "Unsupported") + ", " + type);
		if (detect_device && (present_supported || main_surface == 0)) {
			// If a window was specified, present must be supported by the device to be available as an option.
			// Assign a score for each type of device and prefer the device with the higher score.
			uint32_t option_score = _get_device_type_score(device_option);
			if (option_score > device_type_score) {
				device_index = i;
				device_type_score = option_score;
			}
		}
	}

	ERR_FAIL_COND_V_MSG((device_index < 0) || (device_index >= int32_t(device_count)), ERR_CANT_CREATE, "None of the devices supports both graphics and present queues.");

	uint32_t frame_count = 1;
	if (main_surface != 0) {
		frame_count = MAX(2U, uint32_t(GLOBAL_GET("rendering/rendering_device/vsync/frame_queue_size")));
	}

	frame = 0;
	max_timestamp_query_elements = GLOBAL_GET("debug/settings/profiler/max_timestamp_query_elements");
	{
		const String pipeline_statistics_env = OS::get_singleton()->get_environment("RD_PIPELINE_STATS");
		pipeline_statistics = !pipeline_statistics_env.is_empty() && pipeline_statistics_env != "0";
	}

	device = context->device_get(device_index);
	big_pipelines_one_at_a_time = OS::get_singleton()->has_feature("mobile") || OS::get_singleton()->has_environment("BERLENGA_BIG_PIPELINES_ONE_AT_A_TIME");
	driver->set_is_main_device(singleton == this);
	err = driver->initialize(device_index, frame_count);
	ERR_FAIL_COND_V_MSG(err != OK, FAILED, "Failed to initialize driver for device.");

	if (is_main_instance) {
		// Only the singleton instance with a display should print this information.
		String rendering_method;
		if (OS::get_singleton()->get_current_rendering_method() == "mobile") {
			rendering_method = "Forward Mobile";
		} else if (OS::get_singleton()->get_current_rendering_method() == "forward_plus") {
			rendering_method = "Forward+";
		} else {
			rendering_method = "Unknown";
		}

		// Output our device version.
		String streamline_enabled = "";
#ifdef STREAMLINE_ENABLED
		streamline_enabled = (StreamlineContext::get().slInit != nullptr ? " - Streamline" : "");
#endif
		Engine::get_singleton()->print_header(vformat("%s %s - %s%s - Using Device #%d: %s - %s", get_device_api_name(), get_device_api_version(), rendering_method, streamline_enabled, device_index, _get_device_vendor_name(device), device.name));
	}

	// Pick the main queue family. It is worth noting we explicitly do not request the transfer bit, as apparently the specification defines
	// that the existence of either the graphics or compute bit implies that the queue can also do transfer operations, but it is optional
	// to indicate whether it supports them or not with the dedicated transfer bit if either is set.
	BitField<RDD::CommandQueueFamilyBits> main_queue_bits = {};
	main_queue_bits.set_flag(RDD::COMMAND_QUEUE_FAMILY_GRAPHICS_BIT);
	main_queue_bits.set_flag(RDD::COMMAND_QUEUE_FAMILY_COMPUTE_BIT);

#if !FORCE_SEPARATE_PRESENT_QUEUE
	// Needing to use a separate queue for presentation is an edge case that remains to be seen what hardware triggers it at all.
	main_queue_family = driver->command_queue_family_get(main_queue_bits, main_surface);
	if (!main_queue_family && (main_surface != 0))
#endif
	{
		// If it was not possible to find a main queue that supports the surface, we attempt to get two different queues instead.
		main_queue_family = driver->command_queue_family_get(main_queue_bits);
		present_queue_family = driver->command_queue_family_get(BitField<RDD::CommandQueueFamilyBits>(), main_surface);
		ERR_FAIL_COND_V(!present_queue_family, FAILED);
	}

	ERR_FAIL_COND_V(!main_queue_family, FAILED);

	// Create the main queue.
	main_queue = driver->command_queue_create(main_queue_family, true);
	ERR_FAIL_COND_V(!main_queue, FAILED);

	transfer_queue_family = driver->command_queue_family_get(RDD::COMMAND_QUEUE_FAMILY_TRANSFER_BIT);
	if (!transfer_queue_family) {
		// Use main queue family if transfer queue family is not supported.
		transfer_queue_family = main_queue_family;
	}

	// Create the transfer queue.
	transfer_queue = driver->command_queue_create(transfer_queue_family);
	ERR_FAIL_COND_V(!transfer_queue, FAILED);

	{
		// Async compute queue: only from a compute family of its own (NVIDIA and AMD expose one), where it runs
		// beside the main queue. RD_ASYNC_COMPUTE=0 turns it off; RD_ASYNC_COMPUTE=force also uses the main family
		// (a second virtual queue: the split submissions and semaphores run, without overlap, for testing).
		bool enabled = GLOBAL_GET("rendering/rendering_device/async_compute");
		const String env = OS::get_singleton()->get_environment("RD_ASYNC_COMPUTE");
		const bool force = env == "force";
		if (!env.is_empty() && !force) {
			enabled = env.to_int() != 0;
		}
		if (enabled || force) {
			BitField<RDD::CommandQueueFamilyBits> compute_bits = {};
			compute_bits.set_flag(RDD::COMMAND_QUEUE_FAMILY_COMPUTE_BIT);
			RDD::CommandQueueFamilyID family = driver->command_queue_family_get(compute_bits);
			if (family && (family != main_queue_family || force)) {
				async_compute_queue = driver->command_queue_create(family);
				if (async_compute_queue) {
					async_compute_queue_family = family;
					if (family != main_queue_family) {
						// Buffers are shared below. Images too where sharing is free: NVIDIA ignores VkSharingMode ("Vulkan dos and don'ts"), so
						// CONCURRENT costs nothing there. Elsewhere CONCURRENT may turn off compression, so images stay
						// exclusive and passes that use images stay on the main queue (async-sky.md).
						// RD_ASYNC_COMPUTE_IMAGES=1 shares them on any vendor, for testing.
						const String images_env = OS::get_singleton()->get_environment("RD_ASYNC_COMPUTE_IMAGES");
						const bool share_images = images_env.is_empty() ? device.vendor == RenderingContextDriver::Vendor::VENDOR_NVIDIA : images_env.to_int() != 0;
						if (share_images) {
							const RDD::CommandQueueFamilyID families[2] = { main_queue_family, family };
							driver->texture_set_sharing_queue_families(VectorView<RDD::CommandQueueFamilyID>(families, 2));
							async_compute_images_shared = true;
						}
					} else {
						async_compute_images_shared = true; // One family: nothing to share.
					}
				}
			}
		}
		// Buffers are shared by every family that touches them, without ownership transfers (none to lose: buffers have no
		// compression). The transfer family writes their first contents and reads them back (_read_buffers_aside()): were it
		// left out, what it reads would be undefined on a card where it is a family of its own.
		{
			const RDD::CommandQueueFamilyID families[3] = { main_queue_family, transfer_queue_family, async_compute_queue ? async_compute_queue_family : main_queue_family };
			driver->buffer_set_sharing_queue_families(VectorView<RDD::CommandQueueFamilyID>(families, 3));
		}
		if (async_compute_queue) {
			// One queue per long-lived lane: the AS batch takes the first, the sky its own where there is one, the fog and the screen-space
			// effects get their own where the family has more hardware queues (each group's barriers would otherwise
			// wait for everything before it on a shared queue, so the opaque pass would wait for the sky's march).
			// With one hardware queue they go async only when forced (a test of the split, not of the overlap).
			for (uint32_t g = 0; g < RDG::ASYNC_GROUP_MAX; g++) {
				async_compute_group_queues[g] = async_compute_queue;
			}
			const uint32_t hardware_queues = driver->command_queue_family_get_hardware_queue_count(async_compute_queue_family);
			async_compute_lighting_lanes = hardware_queues >= 2 || force;
			// RD_ASYNC_COMPUTE_QUEUES=N: at most N async queues (groups beyond share the first), for A/Bs of the split.
			const String queues_env = OS::get_singleton()->get_environment("RD_ASYNC_COMPUTE_QUEUES");
			const uint32_t queue_cap = queues_env.is_empty() ? UINT32_MAX : uint32_t(MAX(1, queues_env.to_int()));
			const auto may_add_queue = [&]() { return 1 + async_compute_extra_queues.size() < queue_cap; };
			if (hardware_queues >= 2 && may_add_queue()) {
				RDD::CommandQueueID fog_queue = driver->command_queue_create(async_compute_queue_family);
				if (fog_queue) {
					async_compute_extra_queues.push_back(fog_queue);
					async_compute_group_queues[RDG::ASYNC_GROUP_SCOPE_FOG] = fog_queue;
					async_compute_group_queues[RDG::ASYNC_GROUP_SCOPE_SCREEN] = fog_queue;
				} else {
					async_compute_lighting_lanes = force;
				}
				if (fog_queue && hardware_queues >= 3 && may_add_queue()) {
					RDD::CommandQueueID screen_queue = driver->command_queue_create(async_compute_queue_family);
					if (screen_queue) {
						async_compute_extra_queues.push_back(screen_queue);
						async_compute_group_queues[RDG::ASYNC_GROUP_SCOPE_SCREEN] = screen_queue;
					}
				}
			}
			// The path tracer's screen sky (pt-sky-after-trace.md) runs beside the trace, past the octmap passes and the
			// fog the trace waits for: on a shared queue they would wait behind it. Its own hardware queue (virtual
			// queues share the least used one), or forced.
			async_compute_sky_screen_lane = force;
			if (hardware_queues >= 2 + async_compute_extra_queues.size() && may_add_queue()) {
				RDD::CommandQueueID sky_screen_queue = driver->command_queue_create(async_compute_queue_family);
				if (sky_screen_queue) {
					async_compute_extra_queues.push_back(sky_screen_queue);
					async_compute_group_queues[RDG::ASYNC_GROUP_SCOPE_SKY_SCREEN] = sky_screen_queue;
					async_compute_sky_screen_lane = true;
				}
			}
			// The sky group (the radiance map, its time-sliced band) apart from the acceleration structure batch: on one
			// queue the sky waited for every build (path tracer, 4090 trace 8 Dec: 5.3 ms of builds, then the band).
			if (hardware_queues >= 2 + async_compute_extra_queues.size() && may_add_queue()) {
				RDD::CommandQueueID sky_queue = driver->command_queue_create(async_compute_queue_family);
				if (sky_queue) {
					async_compute_extra_queues.push_back(sky_queue);
					async_compute_group_queues[RDG::ASYNC_GROUP_SCOPE] = sky_queue;
				}
			}
		}
		if (async_compute_queue) {
			// Which groups share a hardware queue (frame overlap: a group runs after its own queue's earlier work).
			uint8_t lanes[RDG::ASYNC_GROUP_MAX] = {};
			for (uint32_t g = 0; g < RDG::ASYNC_GROUP_MAX; g++) {
				lanes[g] = uint8_t(g);
				for (uint32_t h = 0; h < g; h++) {
					if (async_compute_group_queues[h] == async_compute_group_queues[g]) {
						lanes[g] = lanes[h];
						break;
					}
				}
			}
			draw_graph.set_async_group_lanes(lanes);
		}
		print_verbose(vformat("RenderingDevice: async compute %s%s, %d queues.", async_compute_queue ? (async_compute_queue_family != main_queue_family ? "on (compute queue family)" : "on (main queue family, forced)") : "off", async_compute_queue && async_compute_images_shared ? ", images too" : "", async_compute_queue ? 1 + async_compute_extra_queues.size() : 0));
	}

	if (present_queue_family) {
		// Create the present queue.
		present_queue = driver->command_queue_create(present_queue_family);
		ERR_FAIL_COND_V(!present_queue, FAILED);
	} else {
		// Use main queue as the present queue.
		present_queue = main_queue;
		present_queue_family = main_queue_family;
	}

	// Use the processor count as the max amount of transfer workers that can be created.
	transfer_worker_pool_max_size = OS::get_singleton()->get_processor_count();

	// Pre-allocate to avoid locking a mutex when indexing into them.
	transfer_worker_pool.resize(transfer_worker_pool_max_size);
	transfer_worker_operation_used_by_draw.resize(transfer_worker_pool_max_size);

	frames.resize(frame_count);

	// Create data for all the frames.
	bool frame_failed = false;
	for (uint32_t i = 0; i < frames.size(); i++) {
		frames[i].index = 0;

		// Create command pool, command buffers, semaphores and fences.
		frames[i].command_pool = driver->command_pool_create(main_queue_family, RDD::COMMAND_BUFFER_TYPE_PRIMARY);
		if (!frames[i].command_pool) {
			frame_failed = true;
			break;
		}
		frames[i].command_buffer = driver->command_buffer_create(frames[i].command_pool);
		if (!frames[i].command_buffer) {
			frame_failed = true;
			break;
		}
		frames[i].semaphore = driver->semaphore_create();
		if (!frames[i].semaphore) {
			frame_failed = true;
			break;
		}
		frames[i].fence = driver->fence_create();
		if (!frames[i].fence) {
			frame_failed = true;
			break;
		}
		frames[i].fence_signaled = false;

		// Create query pool.
		frames[i].timestamp_pool = driver->timestamp_query_pool_create(max_timestamp_query_elements);
		frames[i].timestamp_names.resize(max_timestamp_query_elements);
		frames[i].timestamp_cpu_values.resize(max_timestamp_query_elements);
		frames[i].timestamp_count = 0;
		frames[i].timestamp_result_names.resize(max_timestamp_query_elements);
		frames[i].timestamp_cpu_result_values.resize(max_timestamp_query_elements);
		frames[i].timestamp_result_values.resize(max_timestamp_query_elements);
		frames[i].timestamp_result_count = 0;
		if (pipeline_statistics) {
			frames[i].pipeline_statistics_pool = driver->pipeline_statistics_query_pool_create(max_timestamp_query_elements);
			frames[i].pipeline_statistics_values.resize(max_timestamp_query_elements * RDD::PIPELINE_STATISTIC_MAX);
			if (!frames[i].pipeline_statistics_pool && i == 0) {
				WARN_PRINT("RD_PIPELINE_STATS: this device has no pipeline statistics queries.");
			}
		}

		// Assign the main queue family and command pool to the command buffer pool.
		frames[i].command_buffer_pool.pool = frames[i].command_pool;

		// Create the semaphores for the transfer workers.
		frames[i].transfer_worker_semaphores.resize(transfer_worker_pool_max_size);
		for (uint32_t j = 0; j < transfer_worker_pool_max_size; j++) {
			frames[i].transfer_worker_semaphores[j] = driver->semaphore_create();
			if (!frames[i].transfer_worker_semaphores[j]) {
				frame_failed = true;
				break;
			}
		}
	}
	if (frame_failed) {
		// Clean up created data.
		for (uint32_t i = 0; i < frames.size(); i++) {
			if (frames[i].command_pool) {
				driver->command_pool_free(frames[i].command_pool);
			}
			if (frames[i].semaphore) {
				driver->semaphore_free(frames[i].semaphore);
			}
			if (frames[i].fence) {
				driver->fence_free(frames[i].fence);
			}
			if (frames[i].timestamp_pool) {
				driver->timestamp_query_pool_free(frames[i].timestamp_pool);
			}
			if (frames[i].pipeline_statistics_pool) {
				driver->pipeline_statistics_query_pool_free(frames[i].pipeline_statistics_pool);
			}
			for (uint32_t j = 0; j < frames[i].transfer_worker_semaphores.size(); j++) {
				if (frames[i].transfer_worker_semaphores[j]) {
					driver->semaphore_free(frames[i].transfer_worker_semaphores[j]);
				}
			}
		}
		frames.clear();
		ERR_FAIL_V_MSG(FAILED, "Failed to create frame data.");
	}

	// Start from frame count, so everything else is immediately old.
	frames_drawn = frames.size();

	// Initialize recording on the first frame.
	driver->begin_segment(frame, frames_drawn++);
	driver->command_buffer_begin(frames[0].command_buffer);

	// Create draw graph and start it initialized as well.
	draw_graph.initialize(driver, &_render_pass_create_from_graph, frames.size(), main_queue_family, SECONDARY_COMMAND_BUFFERS_PER_FRAME);
	{
		// Replay the frame's graph into several command buffers on worker threads (docs/ideas/frame-graph.md).
		// RD_PARALLEL_RECORDING=0/1 overrides the setting for A/B runs; =force cuts even small frames (as many
		// segments as threads allow), so the cloud's small test scenes take the parallel path.
		// A CPU device (lavapipe) records slower on several threads than on one (measured: segments busy 8.8 ms for a
		// frame recorded in 2.5 ms on one thread), so it keeps serial recording unless forced.
		bool parallel_recording = bool(GLOBAL_GET("rendering/rendering_device/parallel_command_recording")) && device.type != RenderingContextDriver::DEVICE_TYPE_CPU;
		const String parallel_recording_env = OS::get_singleton()->get_environment("RD_PARALLEL_RECORDING");
		const bool parallel_recording_force = parallel_recording_env == "force";
		if (!parallel_recording_env.is_empty()) {
			parallel_recording = parallel_recording_force || parallel_recording_env.to_int() != 0;
		}
		draw_graph.set_parallel_recording(parallel_recording, parallel_recording_force ? 1 : 0);
		draw_graph.set_async_compute(async_compute_queue ? async_compute_queue_family : RDD::CommandQueueFamilyID());
		// ALAP placement beside async groups (async-lighting.md): RD_ASYNC_FILL=0/1 overrides the setting.
		const String fill_env = OS::get_singleton()->get_environment("RD_ASYNC_FILL");
		draw_graph.set_async_fill(fill_env.is_empty() ? bool(GLOBAL_GET("rendering/rendering_device/async_compute_fill")) : fill_env.to_int() != 0);
		async_fill_settings_follow = fill_env.is_empty();
		// Copies and dispatches kept out of the async windows (frame-graph.md): RD_ASYNC_QUIET=0/1 overrides the setting.
		const String quiet_env = OS::get_singleton()->get_environment("RD_ASYNC_QUIET");
		draw_graph.set_async_quiet(quiet_env.is_empty() ? bool(GLOBAL_GET("rendering/rendering_device/async_compute_quiet_main_queue")) : quiet_env.to_int() != 0);
		async_quiet_settings_follow = quiet_env.is_empty();
		// Structure builds with no draw beside them on the main queue (frame-graph.md): RD_ASYNC_BUILDS_BESIDE_DRAWS=0/1
		// overrides the setting.
		const String builds_env = OS::get_singleton()->get_environment("RD_ASYNC_BUILDS_BESIDE_DRAWS");
		draw_graph.set_async_builds_beside_draws(builds_env.is_empty() ? bool(GLOBAL_GET("rendering/rendering_device/async_compute_builds_beside_draws")) : builds_env.to_int() != 0);
		async_builds_settings_follow = builds_env.is_empty();
		// Async groups beside the previous frame's tail (async-frame-overlap.md): RD_FRAME_OVERLAP=0/1 overrides the setting.
		// GPU markers on: name what is recorded outside every label (unlabelled compute and copies).
		draw_graph.set_list_names(context->is_debug_utils_enabled());
		const String overlap_env = OS::get_singleton()->get_environment("RD_FRAME_OVERLAP");
		draw_graph.set_frame_overlap(overlap_env.is_empty() ? bool(GLOBAL_GET("rendering/rendering_device/async_compute_frame_overlap")) : overlap_env.to_int() != 0);
		frame_overlap_settings_follow = overlap_env.is_empty();
		// Fewest copy/draw/dispatch changes per frame (barrier-load.md): RD_ENGINE_ORDER=0/1 overrides the setting.
		const String engine_order_env = OS::get_singleton()->get_environment("RD_ENGINE_ORDER");
		draw_graph.set_engine_order(engine_order_env.is_empty() ? bool(GLOBAL_GET("rendering/rendering_device/engine_order")) : engine_order_env.to_int() != 0);
		engine_order_settings_follow = engine_order_env.is_empty();
		// A pass's vertex work beside the last pass's fragments (pass-overlap.md): RD_PASS_OVERLAP=0/1 overrides the setting.
		const String pass_overlap_env = OS::get_singleton()->get_environment("RD_PASS_OVERLAP");
		draw_graph.set_pass_overlap(pass_overlap_env.is_empty() ? bool(GLOBAL_GET("rendering/rendering_device/pass_overlap")) : pass_overlap_env.to_int() != 0);
		pass_overlap_settings_follow = pass_overlap_env.is_empty();
		// Without an environment override both follow their settings at run time too, so an A/B can switch them
		// between shots of one launch (two launches differ by more than the switch: the scene's own phases).
		recording_settings_follow = parallel_recording_env.is_empty();
		async_settings_follow = OS::get_singleton()->get_environment("RD_ASYNC_COMPUTE").is_empty();
		if (is_main_instance && (recording_settings_follow || async_settings_follow || async_fill_settings_follow || async_quiet_settings_follow || async_builds_settings_follow || frame_overlap_settings_follow || pass_overlap_settings_follow) && ProjectSettings::get_singleton()) {
			ProjectSettings::get_singleton()->connect("settings_changed", callable_mp(this, &RenderingDevice::_on_project_settings_changed));
		}
		draw_graph.set_profile_async(OS::get_singleton()->get_environment("RD_PROFILE_ASYNC").to_int() != 0);
		draw_graph.set_pass_census(uint32_t(MAX(0, OS::get_singleton()->get_environment("RD_PASS_CENSUS").to_int())));
		const String graph_stats_env = OS::get_singleton()->get_environment("RD_GRAPH_STATS");
		const String graph_stats_every_env = OS::get_singleton()->get_environment("RD_GRAPH_STATS_EVERY");
		draw_graph.set_stats_logging(!graph_stats_env.is_empty(), graph_stats_env.to_int() >= 2, graph_stats_env.to_int() >= 3, graph_stats_every_env.is_empty() ? 120 : uint32_t(MAX(1, graph_stats_every_env.to_int())));
		const String memory_report_env = OS::get_singleton()->get_environment("RD_MEMORY_REPORT");
		if (!memory_report_env.is_empty()) {
			memory_report_interval = MAX(memory_report_env.to_int(), 0);
			if (memory_report_interval == 0) {
				memory_report_interval = 300;
			}
		}
		print_verbose(vformat("RenderingDevice: parallel command recording %s.", parallel_recording ? "on" : "off"));
	}
	draw_graph.begin();

	for (uint32_t i = 0; i < frames.size(); i++) {
		// Reset all queries in a query pool before doing any operations with them..
		driver->command_timestamp_query_pool_reset(frames[0].command_buffer, frames[i].timestamp_pool, max_timestamp_query_elements);
		if (frames[i].pipeline_statistics_pool) {
			driver->command_pipeline_statistics_query_pool_reset(frames[0].command_buffer, frames[i].pipeline_statistics_pool, max_timestamp_query_elements);
		}
	}
	draw_graph.set_pipeline_statistics(frames.size() > 0 && frames[0].pipeline_statistics_pool);

	// Convert block size from KB.
	upload_staging_buffers.block_size = GLOBAL_GET("rendering/rendering_device/staging_buffer/block_size_kb");
	upload_staging_buffers.block_size = MAX(4u, upload_staging_buffers.block_size);
	upload_staging_buffers.block_size *= 1024;

	// Convert staging buffer size from MB.
	upload_staging_buffers.max_size = GLOBAL_GET("rendering/rendering_device/staging_buffer/max_size_mb");
	upload_staging_buffers.max_size = MAX(1u, upload_staging_buffers.max_size);
	upload_staging_buffers.max_size *= 1024 * 1024;
	upload_staging_buffers.max_size = MAX(upload_staging_buffers.max_size, upload_staging_buffers.block_size * 4);

	// Copy the sizes to the download staging buffers.
	download_staging_buffers.block_size = upload_staging_buffers.block_size;
	download_staging_buffers.max_size = upload_staging_buffers.max_size;

	// Buffer sizes are tracked in 32 bits.
	const int64_t scratch_max_mb = CLAMP(int64_t(GLOBAL_GET("rendering/rendering_device/acceleration_structure/max_scratch_buffer_size_mb")), 1, 4095);
	acceleration_structure_scratch.max_size = uint64_t(scratch_max_mb) * 1000 * 1000;

	acceleration_structure_compaction.enabled = bool(GLOBAL_GET("rendering/rendering_device/acceleration_structure/compaction")) &&
			(has_feature(SUPPORTS_RAYTRACING_PIPELINE) || has_feature(SUPPORTS_RAY_QUERY)) && driver->acceleration_structure_compaction_is_supported();
	acceleration_structure_compaction.move_all = OS::get_singleton()->get_environment("RD_BLAS_COMPACTION_MOVE_ALL") == "1";
	acceleration_structure_compaction.dynamic_enabled = bool(GLOBAL_GET("rendering/rendering_device/acceleration_structure/dynamic_compaction"));
	const String dynamic_compaction_env = OS::get_singleton()->get_environment("RD_BLAS_DYNAMIC_COMPACTION");
	if (!dynamic_compaction_env.is_empty()) {
		acceleration_structure_compaction.dynamic_enabled = dynamic_compaction_env.to_int() != 0;
	}
	for (uint32_t i = 0; i < frames.size() && acceleration_structure_compaction.enabled; i++) {
		frames[i].compaction_query_pool = driver->acceleration_structure_size_query_pool_create(AccelerationStructureCompaction::QUERIES_PER_FRAME);
		if (!frames[i].compaction_query_pool) {
			acceleration_structure_compaction.enabled = false;
		}
	}

	texture_upload_region_size_px = GLOBAL_GET("rendering/rendering_device/staging_buffer/texture_upload_region_size_px");
	texture_upload_region_size_px = Math::nearest_power_of_2_templated(texture_upload_region_size_px);

	texture_download_region_size_px = GLOBAL_GET("rendering/rendering_device/staging_buffer/texture_download_region_size_px");
	texture_download_region_size_px = Math::nearest_power_of_2_templated(texture_download_region_size_px);

	// Ensure current staging block is valid and at least one per frame exists.
	upload_staging_buffers.current = 0;
	upload_staging_buffers.used = false;
	upload_staging_buffers.usage_bits = RDD::BUFFER_USAGE_TRANSFER_FROM_BIT;

	download_staging_buffers.current = 0;
	download_staging_buffers.used = false;
	download_staging_buffers.usage_bits = RDD::BUFFER_USAGE_TRANSFER_TO_BIT;

	for (uint32_t i = 0; i < frames.size(); i++) {
		// Staging was never used, create the blocks.
		err = _insert_staging_block(upload_staging_buffers);
		ERR_FAIL_COND_V(err, FAILED);

		err = _insert_staging_block(download_staging_buffers);
		ERR_FAIL_COND_V(err, FAILED);
	}

	draw_list = DrawList();
	compute_list = ComputeList();
	raytracing_list = RaytracingList();

	bool project_pipeline_cache_enable = GLOBAL_GET("rendering/rendering_device/pipeline_cache/enable");
	if (is_main_instance && project_pipeline_cache_enable) {
		// Only the instance that is not a local device and is also the singleton is allowed to manage a pipeline cache.
		// Not keyed by engine build: the driver keeps one part per shader, keyed on its contents, so builds share the
		// parts of the shaders they have in common, and the parts no build used for the longest go when it is full.
		const String name = vformat("pipelines.%s.%s%s",
				OS::get_singleton()->get_current_rendering_method(),
				device.name.validate_filename().replace_char(' ', '_').to_lower(),
				Engine::get_singleton()->is_editor_hint() ? ".editor" : "");
		const String base_directory = "user://vulkan";
		Ref<DirAccess> da = DirAccess::open(base_directory);
		if (da.is_valid()) {
			// Older engines kept one "<name>[.<build>].cache" file per build. Once no such build ran for a while, it goes.
			const uint64_t now = OS::get_singleton()->get_unix_time();
			for (const String &file : da->get_files()) {
				if (file.begins_with(name + ".") && file.ends_with(".cache") && now > FileAccess::get_modified_time(base_directory.path_join(file)) + 14 * 24 * 3600) {
					da->remove(file);
				}
			}
		}
		const uint64_t max_size = uint64_t(int(GLOBAL_GET("rendering/rendering_device/pipeline_cache/max_size_mb"))) * 1024 * 1024;
		pipeline_cache_enabled = driver->pipeline_cache_create(base_directory.path_join(name), max_size);
	}

	// Find the best method available for VRS on the current hardware.
	_vrs_detect_method();

	return OK;
}

void RenderingDevice::update_pipeline_cache(bool p_closing) {
	// Not under _thread_safe_: reading the driver's cache waits for any pipeline another thread is compiling against
	// it, and holding the device lock meanwhile stalled every thread that touched the device, the render thread with
	// them. The size check and the save run on a worker task, at most one at a time.
	if (p_closing) {
		WorkerThreadPool::TaskID task = WorkerThreadPool::INVALID_TASK_ID;
		{
			MutexLock lock(pipeline_cache_mutex);
			task = pipeline_cache_save_task;
			pipeline_cache_save_task = WorkerThreadPool::INVALID_TASK_ID;
		}
		if (task != WorkerThreadPool::INVALID_TASK_ID) {
			WorkerThreadPool::get_singleton()->wait_for_task_completion(task);
		}
		driver->pipeline_cache_save(0, true);
		return;
	}

	MutexLock lock(pipeline_cache_mutex);
	if (pipeline_cache_save_task != WorkerThreadPool::INVALID_TASK_ID) {
		if (!WorkerThreadPool::get_singleton()->is_task_completed(pipeline_cache_save_task)) {
			// We can't save until the currently running save is done. We'll retry next time; worst case, we'll save when exiting.
			return;
		}
		WorkerThreadPool::get_singleton()->wait_for_task_completion(pipeline_cache_save_task);
		pipeline_cache_save_task = WorkerThreadPool::INVALID_TASK_ID;
	}
	// Pipelines come in bursts while a scene loads: one check per half second covers them.
	const uint64_t now = OS::get_singleton()->get_ticks_usec();
	if (now - pipeline_cache_check_usec < 500000) {
		return;
	}
	pipeline_cache_check_usec = now;
	pipeline_cache_save_task = WorkerThreadPool::get_singleton()->add_native_task(&_save_pipeline_cache, this, false, "PipelineCacheSave");
}

void RenderingDevice::_save_pipeline_cache(void *p_data) {
	const float save_chunk_size_mb = GLOBAL_GET("rendering/rendering_device/pipeline_cache/save_chunk_size_mb");
	static_cast<RenderingDevice *>(p_data)->driver->pipeline_cache_save(uint64_t(save_chunk_size_mb * 1024.0f * 1024.0f), false);
}

template <typename T>
void RenderingDevice::_free_rids(T &p_owner, const char *p_type) {
	LocalVector<RID> owned = p_owner.get_owned_list();
	if (owned.size()) {
		if (owned.size() == 1) {
			WARN_PRINT(vformat("1 RID of type \"%s\" was leaked.", p_type));
		} else {
			WARN_PRINT(vformat("%d RIDs of type \"%s\" were leaked.", owned.size(), p_type));
		}
		for (const RID &rid : owned) {
#ifdef DEV_ENABLED
			if (resource_names.has(rid)) {
				print_line(String(" - ") + resource_names[rid]);
			}
#endif
			if (p_owner.owns(rid)) { // Not gone with one before it, as a part of an index buffer goes with the whole.
				free_rid(rid);
			}
		}
	}
}

// Adds the frame's counts per timestamp name (query i spans timestamps i to i + 1, as the GPU profile names its passes);
// prints the averages per frame about once a second. Run with --gpu-profile so passes have their timestamps.
void RenderingDevice::_accumulate_pipeline_statistics() {
	Frame &f = frames[frame];
	if (!driver->pipeline_statistics_query_pool_get_results(f.pipeline_statistics_pool, f.timestamp_count, f.pipeline_statistics_values.ptr())) {
		return;
	}
	for (uint32_t i = 0; i < f.timestamp_count; i++) {
		const String &name = f.timestamp_names[i];
		if (name.is_empty() || name[0] == '<' || name[0] == '>') {
			continue;
		}
		PipelineStatisticsSums *sums = pipeline_statistics_sums.getptr(name);
		if (!sums) {
			sums = &pipeline_statistics_sums.insert(name, PipelineStatisticsSums())->value;
		}
		for (uint32_t s = 0; s < RDD::PIPELINE_STATISTIC_MAX; s++) {
			sums->values[s] += f.pipeline_statistics_values[i * RDD::PIPELINE_STATISTIC_MAX + s];
		}
	}
	pipeline_statistics_frames++;
	const uint64_t now = OS::get_singleton()->get_ticks_usec();
	if (pipeline_statistics_print_usec == 0) {
		pipeline_statistics_print_usec = now;
	}
	if (now - pipeline_statistics_print_usec < 1000000) {
		return;
	}
	print_line(vformat("PIPELINE STATS (per frame, %d frames): input primitives, vertex invocations, rasterized primitives, fragment invocations, compute invocations", pipeline_statistics_frames));
	const double n = double(pipeline_statistics_frames);
	for (const KeyValue<String, PipelineStatisticsSums> &E : pipeline_statistics_sums) {
		const uint64_t *v = E.value.values;
		print_line(vformat("\t-%s: ia=%d vs=%d prims=%d fs=%d cs=%d", E.key, int64_t(v[0] / n), int64_t(v[1] / n), int64_t(v[2] / n), int64_t(v[3] / n), int64_t(v[4] / n)));
	}
	pipeline_statistics_sums.clear();
	pipeline_statistics_frames = 0;
	pipeline_statistics_print_usec = now;
}

void RenderingDevice::_stall_note_label(const String &p_label) {
	MutexLock lock(stall_label_mutex);
	stall_last_label = p_label;
}

void RenderingDevice::_stall_reporter_thread(void *p_self) {
	RenderingDevice *self = static_cast<RenderingDevice *>(p_self);
	const String env = OS::get_singleton()->get_environment("BERLENGA_STALL_REPORT_S");
	// Off by default in the editor, which draws only when something changes.
	const uint64_t report_s = env.is_empty() ? (Engine::get_singleton()->is_editor_hint() ? 0u : 20u) : uint64_t(MAX(env.to_int(), (int64_t)0));
	if (report_s == 0) {
		return;
	}
	uint64_t last_frames = self->stall_frames.get();
	uint64_t last_change_usec = OS::get_singleton()->get_ticks_usec();
	uint64_t next_report_s = report_s;
	while (!self->stall_thread_exit.is_set()) {
		OS::get_singleton()->delay_usec(250000);
		const uint64_t frames_now = self->stall_frames.get();
		const uint64_t now = OS::get_singleton()->get_ticks_usec();
		if (frames_now != last_frames || OS::get_singleton()->is_in_low_processor_usage_mode()) {
			last_frames = frames_now;
			last_change_usec = now;
			next_report_s = report_s;
			continue;
		}
		const uint64_t stalled_s = (now - last_change_usec) / 1000000u;
		if (stalled_s < next_report_s) {
			continue;
		}
		next_report_s = stalled_s + 60u;
		String label;
		{
			MutexLock lock(self->stall_label_mutex);
			label = self->stall_last_label;
		}
		const uint64_t wait_since = self->stall_gpu_wait_since_usec.get();
		const String where = wait_since != 0
				? vformat("waiting on the GPU for %d s (see the GPU wait lines)", (now - wait_since) / 1000000u)
				: String("not waiting on the GPU: a CPU-side stall (a lock, a loop, or work done on the render thread)");
		_err_print_error_asap(vformat("Frame stall: no frame drawn for %d s (frames drawn %d). The render thread is %s. Last pass recorded: \"%s\".", stalled_s, frames_now, where, label), ERR_HANDLER_WARNING);
	}
}

void RenderingDevice::capture_timestamp(const String &p_name) {
	ERR_RENDER_THREAD_GUARD();
	if (stall_thread_started) {
		_stall_note_label(p_name);
	}

	ERR_FAIL_COND_MSG(draw_list.active && draw_list.state.draw_count > 0, "Capturing timestamps during draw list creation is not allowed. Offending timestamp was: " + p_name);
	ERR_FAIL_COND_MSG(compute_list.active && compute_list.state.dispatch_count > 0, "Capturing timestamps during compute list creation is not allowed. Offending timestamp was: " + p_name);
	ERR_FAIL_COND_MSG(raytracing_list.active && raytracing_list.state.trace_count > 0, "Capturing timestamps during raytracing list creation is not allowed. Offending timestamp was: " + p_name);
	ERR_FAIL_COND_MSG(frames[frame].timestamp_count >= max_timestamp_query_elements, vformat("Tried capturing more timestamps than the configured maximum (%d). You can increase this limit in the project settings under 'Debug/Settings' called 'Max Timestamp Query Elements'.", max_timestamp_query_elements));

	// Async-aware profiling (RD_PROFILE_ASYNC=1): a timestamp in an async scope runs on the scope's queue and is named
	// after its lane, "[sky] Sky Half Res"; the profile times each lane on its own (no pipeline statistics there).
	const int32_t scope = draw_graph.is_profile_async() ? draw_graph.get_async_scope() : -1;
	draw_graph.add_capture_timestamp(frames[frame].timestamp_pool, frames[frame].timestamp_count, scope >= 0 ? RDD::QueryPoolID() : frames[frame].pipeline_statistics_pool);
	if (scope >= 0) {
		static const char *const lane_names[RDG::ASYNC_GROUP_MAX] = { "as batch", "sky", "fog", "screen", "sky screen" };
		async_scope_timestamped = true;
		frames[frame].timestamp_names[frames[frame].timestamp_count] = vformat("[%s] %s", lane_names[scope], p_name);
	} else {
		frames[frame].timestamp_names[frames[frame].timestamp_count] = p_name;
	}

	frames[frame].timestamp_cpu_values[frames[frame].timestamp_count] = OS::get_singleton()->get_ticks_usec();
	frames[frame].timestamp_count++;
}

uint64_t RenderingDevice::get_driver_resource(DriverResource p_resource, RID p_rid, uint64_t p_index) {
	ERR_RENDER_THREAD_GUARD_V(0);

	uint64_t driver_id = 0;
	switch (p_resource) {
		case DRIVER_RESOURCE_LOGICAL_DEVICE:
		case DRIVER_RESOURCE_PHYSICAL_DEVICE:
		case DRIVER_RESOURCE_TOPMOST_OBJECT:
			break;
		case DRIVER_RESOURCE_COMMAND_QUEUE:
			driver_id = main_queue.id;
			break;
		case DRIVER_RESOURCE_QUEUE_FAMILY:
			driver_id = main_queue_family.id;
			break;
		case DRIVER_RESOURCE_TEXTURE:
		case DRIVER_RESOURCE_TEXTURE_VIEW:
		case DRIVER_RESOURCE_TEXTURE_DATA_FORMAT:
		case DRIVER_RESOURCE_TEXTURE_DEVICE_MEMORY:
		case DRIVER_RESOURCE_TEXTURE_USAGE_FLAGS: {
			Texture *tex = texture_owner.get_or_null(p_rid);
			ERR_FAIL_NULL_V(tex, 0);

			driver_id = tex->driver_id.id;
		} break;
		case DRIVER_RESOURCE_SAMPLER: {
			RDD::SamplerID *sampler_driver_id = sampler_owner.get_or_null(p_rid);
			ERR_FAIL_NULL_V(sampler_driver_id, 0);

			driver_id = (*sampler_driver_id).id;
		} break;
		case DRIVER_RESOURCE_UNIFORM_SET: {
			UniformSet *uniform_set = uniform_set_owner.get_or_null(p_rid);
			ERR_FAIL_NULL_V(uniform_set, 0);

			driver_id = uniform_set->driver_id.id;
		} break;
		case DRIVER_RESOURCE_BUFFER: {
			Buffer *buffer = nullptr;
			if (vertex_buffer_owner.owns(p_rid)) {
				buffer = vertex_buffer_owner.get_or_null(p_rid);
			} else if (index_buffer_owner.owns(p_rid)) {
				buffer = index_buffer_owner.get_or_null(p_rid);
			} else if (uniform_buffer_owner.owns(p_rid)) {
				buffer = uniform_buffer_owner.get_or_null(p_rid);
			} else if (texture_buffer_owner.owns(p_rid)) {
				buffer = texture_buffer_owner.get_or_null(p_rid);
			} else if (storage_buffer_owner.owns(p_rid)) {
				buffer = storage_buffer_owner.get_or_null(p_rid);
			}
			ERR_FAIL_NULL_V(buffer, 0);

			driver_id = buffer->driver_id.id;
		} break;
		case DRIVER_RESOURCE_COMPUTE_PIPELINE: {
			ComputePipeline *compute_pipeline = compute_pipeline_owner.get_or_null(p_rid);
			ERR_FAIL_NULL_V(compute_pipeline, 0);

			driver_id = compute_pipeline->driver_id.id;
		} break;
		case DRIVER_RESOURCE_RENDER_PIPELINE: {
			RenderPipeline *render_pipeline = render_pipeline_owner.get_or_null(p_rid);
			ERR_FAIL_NULL_V(render_pipeline, 0);

			driver_id = render_pipeline->driver_id.id;
		} break;
		default: {
			ERR_FAIL_V(0);
		} break;
	}

	return driver->get_resource_native_handle(p_resource, driver_id);
}

String RenderingDevice::get_driver_and_device_memory_report() const {
	return context->get_driver_and_device_memory_report();
}

String RenderingDevice::get_tracked_object_name(uint32_t p_type_index) const {
	return context->get_tracked_object_name(p_type_index);
}

uint64_t RenderingDevice::get_tracked_object_type_count() const {
	return context->get_tracked_object_type_count();
}

uint64_t RenderingDevice::get_driver_total_memory() const {
	return context->get_driver_total_memory();
}

uint64_t RenderingDevice::get_driver_allocation_count() const {
	return context->get_driver_allocation_count();
}

uint64_t RenderingDevice::get_driver_memory_by_object_type(uint32_t p_type) const {
	return context->get_driver_memory_by_object_type(p_type);
}

uint64_t RenderingDevice::get_driver_allocs_by_object_type(uint32_t p_type) const {
	return context->get_driver_allocs_by_object_type(p_type);
}

uint64_t RenderingDevice::get_device_total_memory() const {
	return context->get_device_total_memory();
}

uint64_t RenderingDevice::get_device_allocation_count() const {
	return context->get_device_allocation_count();
}

uint64_t RenderingDevice::get_device_memory_by_object_type(uint32_t type) const {
	return context->get_device_memory_by_object_type(type);
}

uint64_t RenderingDevice::get_device_allocs_by_object_type(uint32_t type) const {
	return context->get_device_allocs_by_object_type(type);
}

// For work of many small objects: one timestamp for all of it, where one each would make every object wait for the one
// before it, and the profile show that wait.
void RenderingDevice::capture_shared_timestamp(const String &p_name) {
	ERR_RENDER_THREAD_GUARD();
	const uint32_t count = frames[frame].timestamp_count;
	if (count == 0 || frames[frame].timestamp_names[count - 1] != p_name) {
		capture_timestamp(p_name);
	}
}

uint32_t RenderingDevice::get_captured_timestamps_count() const {
	ERR_RENDER_THREAD_GUARD_V(0);
	return frames[timestamp_results_frame].timestamp_result_count;
}

uint64_t RenderingDevice::get_captured_timestamps_frame() const {
	ERR_RENDER_THREAD_GUARD_V(0);
	return frames[timestamp_results_frame].index;
}

uint64_t RenderingDevice::get_captured_timestamp_gpu_time(uint32_t p_index) const {
	ERR_RENDER_THREAD_GUARD_V(0);
	ERR_FAIL_UNSIGNED_INDEX_V(p_index, frames[timestamp_results_frame].timestamp_result_count, 0);
	return driver->timestamp_query_result_to_time(frames[timestamp_results_frame].timestamp_result_values[p_index]);
}

uint64_t RenderingDevice::get_captured_timestamp_cpu_time(uint32_t p_index) const {
	ERR_RENDER_THREAD_GUARD_V(0);
	ERR_FAIL_UNSIGNED_INDEX_V(p_index, frames[timestamp_results_frame].timestamp_result_count, 0);
	return frames[timestamp_results_frame].timestamp_cpu_result_values[p_index];
}

String RenderingDevice::get_captured_timestamp_name(uint32_t p_index) const {
	ERR_FAIL_UNSIGNED_INDEX_V(p_index, frames[timestamp_results_frame].timestamp_result_count, String());
	return frames[timestamp_results_frame].timestamp_result_names[p_index];
}

uint64_t RenderingDevice::limit_get(Limit p_limit) const {
	return driver->limit_get(p_limit);
}

void RenderingDevice::finalize() {
	ERR_RENDER_THREAD_GUARD();

	if (stall_thread_started) {
		stall_thread_exit.set();
		stall_thread.wait_to_finish();
		stall_thread_started = false;
	}

	if (!frames.is_empty()) {
		// Wait for all frames to have finished rendering.
		_flush_and_stall_for_all_frames(false);
	}

	// Wait for transfer workers to finish.
	_submit_transfer_workers();
	_wait_for_transfer_workers();

	// Delete everything the graph has created.
	draw_graph.finalize();

	// Free all resources.
	_free_rids(render_pipeline_owner, "Pipeline");
	_free_rids(compute_pipeline_owner, "Compute");
	_free_rids(raytracing_pipeline_owner, "RaytracingPipeline");
	_free_rids(acceleration_structure_owner, "AccelerationStructure");
	_free_rids(micromap_owner, "Micromap");
	_free_rids(hit_sbt_owner, "HitShaderBindingTable");
	_free_rids(uniform_set_owner, "UniformSet");
	_free_rids(texture_buffer_owner, "TextureBuffer");
	_free_rids(storage_buffer_owner, "StorageBuffer");
	_free_rids(uniform_buffer_owner, "UniformBuffer");
	_free_rids(shader_owner, "Shader");
	_free_rids(index_array_owner, "IndexArray");
	_free_rids(index_buffer_owner, "IndexBuffer");
	_free_rids(vertex_array_owner, "VertexArray");
	_free_rids(vertex_buffer_owner, "VertexBuffer");
	_free_rids(framebuffer_owner, "Framebuffer");
	_free_rids(sampler_owner, "Sampler");
	{
		// For textures it's a bit more difficult because they may be shared.
		LocalVector<RID> owned = texture_owner.get_owned_list();
		if (owned.size()) {
			if (owned.size() == 1) {
				WARN_PRINT("1 RID of type \"Texture\" was leaked.");
			} else {
				WARN_PRINT(vformat("%d RIDs of type \"Texture\" were leaked.", owned.size()));
			}
			LocalVector<RID> owned_non_shared;
			// Free shared first.
			for (const RID &texture_rid : owned) {
				if (texture_is_shared(texture_rid)) {
#ifdef DEV_ENABLED
					if (resource_names.has(texture_rid)) {
						print_line(String(" - ") + resource_names[texture_rid]);
					}
#endif
					free_rid(texture_rid);
				} else {
					owned_non_shared.push_back(texture_rid);
				}
			}
			// Free non shared second, this will avoid an error trying to free unexisting textures due to dependencies.
			for (const RID &texture_rid : owned_non_shared) {
#ifdef DEV_ENABLED
				if (resource_names.has(texture_rid)) {
					print_line(String(" - ") + resource_names[texture_rid]);
				}
#endif
				free_rid(texture_rid);
			}
		}
	}

	// Erase the transfer workers after all resources have been freed.
	_free_transfer_workers();

	// Old BLAS storage left after compaction.
	for (const AccelerationStructureCompaction::Retired &retired : acceleration_structure_compaction.retired) {
		AccelerationStructure storage;
		storage.type = RDD::ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL;
		storage.driver_id = retired.storage;
		frames[_dispose_frame()].acceleration_structures_to_dispose_of.push_back(storage);
	}
	acceleration_structure_compaction.retired.clear();

	// Free everything pending.
	for (uint32_t i = 0; i < frames.size(); i++) {
		int f = (frame + i) % frames.size();
		_free_pending_resources(f);
		driver->command_pool_free(frames[i].command_pool);
		driver->timestamp_query_pool_free(frames[i].timestamp_pool);
		if (frames[i].pipeline_statistics_pool) {
			driver->pipeline_statistics_query_pool_free(frames[i].pipeline_statistics_pool);
		}
		if (frames[i].compaction_query_pool) {
			driver->acceleration_structure_size_query_pool_free(frames[i].compaction_query_pool);
		}
		driver->semaphore_free(frames[i].semaphore);
		driver->fence_free(frames[i].fence);

		RDG::CommandBufferPool &buffer_pool = frames[i].command_buffer_pool;
		for (uint32_t j = 0; j < buffer_pool.buffers.size(); j++) {
			driver->semaphore_free(buffer_pool.semaphores[j]);
		}
		for (uint32_t j = 0; j < buffer_pool.parallel_pools.size(); j++) {
			driver->command_pool_free(buffer_pool.parallel_pools[j]);
		}
		buffer_pool.parallel_pools.clear();
		buffer_pool.parallel_buffers.clear();
		if (buffer_pool.async_pool) {
			driver->command_pool_free(buffer_pool.async_pool);
			for (uint32_t g = 0; g < RDG::ASYNC_GROUP_MAX; g++) {
				driver->semaphore_free(buffer_pool.async_fork_semaphores[g]);
				driver->semaphore_free(buffer_pool.async_join_semaphores[g]);
			}
			buffer_pool.async_pool = RDD::CommandPoolID();
			buffer_pool.async_batch_buffers.clear();
		}
		if (buffer_pool.tail_semaphores[0]) {
			for (uint32_t g = 0; g <= RDG::ASYNC_GROUP_MAX; g++) {
				driver->semaphore_free(buffer_pool.tail_semaphores[g]);
				buffer_pool.tail_semaphores[g] = RDD::SemaphoreID();
			}
		}
		if (buffer_pool.prefix_semaphore) {
			driver->semaphore_free(buffer_pool.prefix_semaphore);
			buffer_pool.prefix_semaphore = RDD::SemaphoreID();
		}

		for (uint32_t j = 0; j < frames[i].transfer_worker_semaphores.size(); j++) {
			driver->semaphore_free(frames[i].transfer_worker_semaphores[j]);
		}
	}

	if (pipeline_cache_enabled) {
		update_pipeline_cache(true);
		driver->pipeline_cache_free();
	}

	frames.clear();

	for (int i = 0; i < upload_staging_buffers.blocks.size(); i++) {
		driver->buffer_unmap(upload_staging_buffers.blocks[i].driver_id);
		driver->buffer_free(upload_staging_buffers.blocks[i].driver_id);
	}

	for (int i = 0; i < download_staging_buffers.blocks.size(); i++) {
		driver->buffer_unmap(download_staging_buffers.blocks[i].driver_id);
		driver->buffer_free(download_staging_buffers.blocks[i].driver_id);
	}

	if (acceleration_structure_scratch.buffer) {
		driver->buffer_free(acceleration_structure_scratch.buffer);
		buffer_memory.sub(acceleration_structure_scratch.size);
		acceleration_structure_scratch.buffer = RDD::BufferID();
		acceleration_structure_scratch.size = 0;
	}

	while (vertex_formats.size()) {
		HashMap<VertexFormatID, VertexDescriptionCache>::Iterator temp = vertex_formats.begin();
		driver->vertex_format_free(temp->value.driver_id);
		vertex_formats.remove(temp);
	}

	for (KeyValue<FramebufferFormatID, FramebufferFormat> &E : framebuffer_formats) {
		driver->render_pass_free(E.value.render_pass);
	}
	framebuffer_formats.clear();

	// Delete the swap chains created for the screens.
	for (const KeyValue<DisplayServerEnums::WindowID, RDD::SwapChainID> &it : screen_swap_chains) {
		driver->swap_chain_free(it.value);
	}

	screen_swap_chains.clear();

	// Delete the command queues.
	if (present_queue) {
		if (main_queue != present_queue) {
			// Only delete the present queue if it's unique.
			driver->command_queue_free(present_queue);
		}

		present_queue = RDD::CommandQueueID();
	}

	for (RDD::CommandQueueID queue : async_compute_extra_queues) {
		driver->command_queue_free(queue);
	}
	async_compute_extra_queues.clear();
	if (async_compute_queue) {
		driver->command_queue_free(async_compute_queue);
		async_compute_queue = RDD::CommandQueueID();
	}

	if (transfer_queue) {
		if (main_queue != transfer_queue) {
			// Only delete the transfer queue if it's unique.
			driver->command_queue_free(transfer_queue);
		}

		transfer_queue = RDD::CommandQueueID();
	}

	if (main_queue) {
		driver->command_queue_free(main_queue);
		main_queue = RDD::CommandQueueID();
	}

	// Delete the driver once everything else has been deleted.
	if (driver != nullptr) {
		context->driver_free(driver);
		driver = nullptr;
	}

	// All these should be clear at this point.
	ERR_FAIL_COND(dependency_map.size());
	ERR_FAIL_COND(reverse_dependency_map.size());
}

void RenderingDevice::_set_max_fps(int p_max_fps) {
	for (const KeyValue<DisplayServerEnums::WindowID, RDD::SwapChainID> &it : screen_swap_chains) {
		driver->swap_chain_set_max_fps(it.value, p_max_fps);
	}
}

RenderingDevice *RenderingDevice::create_local_device() {
	RenderingDevice *rd = memnew(RenderingDevice);
	if (rd->initialize(context) != OK) {
		memdelete(rd);
		return nullptr;
	}
	return rd;
}

bool RenderingDevice::has_feature(const Features p_feature) const {
	// Some features can be deduced from the capabilities without querying the driver and looking at the capabilities.
	switch (p_feature) {
		case SUPPORTS_MULTIVIEW: {
			const RDD::MultiviewCapabilities &multiview_capabilities = driver->get_multiview_capabilities();
			return multiview_capabilities.is_supported && multiview_capabilities.max_view_count > 1;
		}
		case SUPPORTS_ATTACHMENT_VRS: {
			const RDD::FragmentShadingRateCapabilities &fsr_capabilities = driver->get_fragment_shading_rate_capabilities();
			const RDD::FragmentDensityMapCapabilities &fdm_capabilities = driver->get_fragment_density_map_capabilities();
			return fsr_capabilities.attachment_supported || fdm_capabilities.attachment_supported;
		}
		default:
			return driver->has_feature(p_feature);
	}
}

void RenderingDevice::_bind_methods() {
	ClassDB::bind_method(D_METHOD("texture_create", "format", "view", "data"), &RenderingDevice::_texture_create, DEFVAL(Array()));
	ClassDB::bind_method(D_METHOD("texture_create_shared", "view", "with_texture"), &RenderingDevice::_texture_create_shared);
	ClassDB::bind_method(D_METHOD("texture_create_shared_from_slice", "view", "with_texture", "layer", "mipmap", "mipmaps", "slice_type"), &RenderingDevice::_texture_create_shared_from_slice, DEFVAL(1), DEFVAL(TEXTURE_SLICE_2D));
	ClassDB::bind_method(D_METHOD("texture_create_from_extension", "type", "format", "samples", "usage_flags", "image", "width", "height", "depth", "layers", "mipmaps"), &RenderingDevice::texture_create_from_extension, DEFVAL(1));

	ClassDB::bind_method(D_METHOD("texture_update", "texture", "layer", "data"), &RenderingDevice::texture_update);
	ClassDB::bind_method(D_METHOD("texture_get_data", "texture", "layer"), &RenderingDevice::texture_get_data);
	ClassDB::bind_method(D_METHOD("texture_get_data_async", "texture", "layer", "callback"), &RenderingDevice::texture_get_data_async);

	ClassDB::bind_method(D_METHOD("texture_is_format_supported_for_usage", "format", "usage_flags"), &RenderingDevice::texture_is_format_supported_for_usage);

	ClassDB::bind_method(D_METHOD("texture_is_shared", "texture"), &RenderingDevice::texture_is_shared);
	ClassDB::bind_method(D_METHOD("texture_is_valid", "texture"), &RenderingDevice::texture_is_valid);

	ClassDB::bind_method(D_METHOD("texture_set_discardable", "texture", "discardable"), &RenderingDevice::texture_set_discardable);
	ClassDB::bind_method(D_METHOD("texture_is_discardable", "texture"), &RenderingDevice::texture_is_discardable);

	ClassDB::bind_method(D_METHOD("texture_copy", "from_texture", "to_texture", "from_pos", "to_pos", "size", "src_mipmap", "dst_mipmap", "src_layer", "dst_layer"), &RenderingDevice::texture_copy);
	ClassDB::bind_method(D_METHOD("texture_clear", "texture", "color", "base_mipmap", "mipmap_count", "base_layer", "layer_count"), &RenderingDevice::texture_clear);
	ClassDB::bind_method(D_METHOD("texture_resolve_multisample", "from_texture", "to_texture"), &RenderingDevice::texture_resolve_multisample);

	ClassDB::bind_method(D_METHOD("texture_get_format", "texture"), &RenderingDevice::_texture_get_format);
#ifndef DISABLE_DEPRECATED
	ClassDB::bind_method(D_METHOD("texture_get_native_handle", "texture"), &RenderingDevice::texture_get_native_handle);
#endif

	ClassDB::bind_method(D_METHOD("framebuffer_format_create", "attachments", "view_count"), &RenderingDevice::_framebuffer_format_create, DEFVAL(1));
	ClassDB::bind_method(D_METHOD("framebuffer_format_create_multipass", "attachments", "passes", "view_count"), &RenderingDevice::_framebuffer_format_create_multipass, DEFVAL(1));
	ClassDB::bind_method(D_METHOD("framebuffer_format_create_empty", "samples"), &RenderingDevice::framebuffer_format_create_empty, DEFVAL(TEXTURE_SAMPLES_1));
	ClassDB::bind_method(D_METHOD("framebuffer_format_get_texture_samples", "format", "render_pass"), &RenderingDevice::framebuffer_format_get_texture_samples, DEFVAL(0));
	ClassDB::bind_method(D_METHOD("framebuffer_create", "textures", "validate_with_format", "view_count"), &RenderingDevice::_framebuffer_create, DEFVAL(INVALID_FORMAT_ID), DEFVAL(1));
	ClassDB::bind_method(D_METHOD("framebuffer_create_multipass", "textures", "passes", "validate_with_format", "view_count"), &RenderingDevice::_framebuffer_create_multipass, DEFVAL(INVALID_FORMAT_ID), DEFVAL(1));
	ClassDB::bind_method(D_METHOD("framebuffer_create_empty", "size", "samples", "validate_with_format"), &RenderingDevice::framebuffer_create_empty, DEFVAL(TEXTURE_SAMPLES_1), DEFVAL(INVALID_FORMAT_ID));
	ClassDB::bind_method(D_METHOD("framebuffer_get_format", "framebuffer"), &RenderingDevice::framebuffer_get_format);
	ClassDB::bind_method(D_METHOD("framebuffer_is_valid", "framebuffer"), &RenderingDevice::framebuffer_is_valid);

	ClassDB::bind_method(D_METHOD("sampler_create", "state"), &RenderingDevice::_sampler_create);
	ClassDB::bind_method(D_METHOD("sampler_is_format_supported_for_filter", "format", "sampler_filter"), &RenderingDevice::sampler_is_format_supported_for_filter);

	ClassDB::bind_method(D_METHOD("vertex_buffer_create", "size_bytes", "data", "creation_bits"), &RenderingDevice::_vertex_buffer_create, DEFVAL(Vector<uint8_t>()), DEFVAL(0));
	ClassDB::bind_method(D_METHOD("vertex_format_create", "vertex_descriptions"), &RenderingDevice::_vertex_format_create);
	ClassDB::bind_method(D_METHOD("vertex_array_create", "vertex_count", "vertex_format", "src_buffers", "offsets"), &RenderingDevice::_vertex_array_create, DEFVAL(Vector<int64_t>()));

	ClassDB::bind_method(D_METHOD("index_buffer_create", "size_indices", "format", "data", "use_restart_indices", "creation_bits"), &RenderingDevice::_index_buffer_create, DEFVAL(Vector<uint8_t>()), DEFVAL(false), DEFVAL(0));
	ClassDB::bind_method(D_METHOD("index_array_create", "index_buffer", "index_offset", "index_count"), &RenderingDevice::index_array_create);

	ClassDB::bind_method(D_METHOD("shader_compile_spirv_from_source", "shader_source", "allow_cache"), &RenderingDevice::_shader_compile_spirv_from_source, DEFVAL(true));
	ClassDB::bind_method(D_METHOD("shader_compile_binary_from_spirv", "spirv_data", "name"), &RenderingDevice::_shader_compile_binary_from_spirv, DEFVAL(""));
	ClassDB::bind_method(D_METHOD("shader_create_from_spirv", "spirv_data", "name"), &RenderingDevice::_shader_create_from_spirv, DEFVAL(""));
	ClassDB::bind_method(D_METHOD("shader_create_from_bytecode", "binary_data", "placeholder_rid"), &RenderingDevice::shader_create_from_bytecode, DEFVAL(RID()));
	ClassDB::bind_method(D_METHOD("shader_create_placeholder"), &RenderingDevice::shader_create_placeholder);

	ClassDB::bind_method(D_METHOD("shader_get_vertex_input_attribute_mask", "shader"), &RenderingDevice::shader_get_vertex_input_attribute_mask);

	ClassDB::bind_method(D_METHOD("uniform_buffer_create", "size_bytes", "data", "creation_bits"), &RenderingDevice::_uniform_buffer_create, DEFVAL(Vector<uint8_t>()), DEFVAL(0));
	ClassDB::bind_method(D_METHOD("storage_buffer_create", "size_bytes", "data", "usage", "creation_bits"), &RenderingDevice::_storage_buffer_create, DEFVAL(Vector<uint8_t>()), DEFVAL(0), DEFVAL(0));
	ClassDB::bind_method(D_METHOD("texture_buffer_create", "size_bytes", "format", "data"), &RenderingDevice::_texture_buffer_create, DEFVAL(Vector<uint8_t>()));

	ClassDB::bind_method(D_METHOD("uniform_set_create", "uniforms", "shader", "shader_set"), &RenderingDevice::_uniform_set_create);
	ClassDB::bind_method(D_METHOD("uniform_set_is_valid", "uniform_set"), &RenderingDevice::uniform_set_is_valid);

	ClassDB::bind_method(D_METHOD("buffer_copy", "src_buffer", "dst_buffer", "src_offset", "dst_offset", "size"), &RenderingDevice::buffer_copy);
	ClassDB::bind_method(D_METHOD("buffer_update", "buffer", "offset", "size_bytes", "data"), &RenderingDevice::_buffer_update_bind);
	ClassDB::bind_method(D_METHOD("buffer_clear", "buffer", "offset", "size_bytes"), &RenderingDevice::buffer_clear);
	ClassDB::bind_method(D_METHOD("buffer_get_data", "buffer", "offset_bytes", "size_bytes"), &RenderingDevice::buffer_get_data, DEFVAL(0), DEFVAL(0));
	ClassDB::bind_method(D_METHOD("buffer_get_data_async", "buffer", "callback", "offset_bytes", "size_bytes"), &RenderingDevice::buffer_get_data_async, DEFVAL(0), DEFVAL(0));
	ClassDB::bind_method(D_METHOD("buffer_get_device_address", "buffer"), &RenderingDevice::buffer_get_device_address);

	ClassDB::bind_method(D_METHOD("render_pipeline_create", "shader", "framebuffer_format", "vertex_format", "primitive", "rasterization_state", "multisample_state", "stencil_state", "color_blend_state", "dynamic_state_flags", "for_render_pass", "specialization_constants"), &RenderingDevice::_render_pipeline_create, DEFVAL(0), DEFVAL(0), DEFVAL(TypedArray<RDPipelineSpecializationConstant>()));
	ClassDB::bind_method(D_METHOD("render_pipeline_is_valid", "render_pipeline"), &RenderingDevice::render_pipeline_is_valid);

	ClassDB::bind_method(D_METHOD("compute_pipeline_create", "shader", "specialization_constants"), &RenderingDevice::_compute_pipeline_create, DEFVAL(TypedArray<RDPipelineSpecializationConstant>()));
	ClassDB::bind_method(D_METHOD("compute_pipeline_is_valid", "compute_pipeline"), &RenderingDevice::compute_pipeline_is_valid);

	ClassDB::bind_method(D_METHOD("raytracing_pipeline_create", "raygen_shaders", "miss_shaders", "hit_groups", "max_trace_recursion_depth"), &RenderingDevice::_raytracing_pipeline_create);
	ClassDB::bind_method(D_METHOD("raytracing_pipeline_is_valid", "raytracing_pipeline"), &RenderingDevice::raytracing_pipeline_is_valid);

	ClassDB::bind_method(D_METHOD("blas_create", "geometries", "flags"), &RenderingDevice::_blas_create);
	ClassDB::bind_method(D_METHOD("tlas_create", "max_instance_count", "flags"), &RenderingDevice::tlas_create);
	ClassDB::bind_method(D_METHOD("blas_build", "blas"), &RenderingDevice::blas_build);
	ClassDB::bind_method(D_METHOD("tlas_build", "tlas", "instances"), &RenderingDevice::_tlas_build);

	ClassDB::bind_method(D_METHOD("hit_sbt_create", "raytracing_pipeline", "initial_hit_group_capacity"), &RenderingDevice::hit_sbt_create);
	ClassDB::bind_method(D_METHOD("hit_sbt_set_pipeline", "hit_sbt", "raytracing_pipeline"), &RenderingDevice::hit_sbt_set_pipeline);

	ClassDB::bind_method(D_METHOD("hit_sbt_range_alloc", "hit_sbt", "hit_group_count"), &RenderingDevice::hit_sbt_range_alloc);
	ClassDB::bind_method(D_METHOD("hit_sbt_range_free", "hit_sbt", "range"), &RenderingDevice::hit_sbt_range_free);
	ClassDB::bind_method(D_METHOD("hit_sbt_range_update", "hit_sbt", "range", "offset", "hit_group_indices"), &RenderingDevice::_hit_sbt_range_update);

	ClassDB::bind_method(D_METHOD("screen_get_width", "screen"), &RenderingDevice::screen_get_width, DEFVAL(DisplayServerEnums::MAIN_WINDOW_ID));
	ClassDB::bind_method(D_METHOD("screen_get_height", "screen"), &RenderingDevice::screen_get_height, DEFVAL(DisplayServerEnums::MAIN_WINDOW_ID));
	ClassDB::bind_method(D_METHOD("screen_get_framebuffer_format", "screen"), &RenderingDevice::screen_get_framebuffer_format, DEFVAL(DisplayServerEnums::MAIN_WINDOW_ID));

	ClassDB::bind_method(D_METHOD("draw_list_begin_for_screen", "screen", "clear_color"), &RenderingDevice::draw_list_begin_for_screen, DEFVAL(DisplayServerEnums::MAIN_WINDOW_ID), DEFVAL(Color()));

	ClassDB::bind_method(D_METHOD("draw_list_begin", "framebuffer", "draw_flags", "clear_color_values", "clear_depth_value", "clear_stencil_value", "region", "breadcrumb"), &RenderingDevice::_draw_list_begin_bind, DEFVAL(DRAW_DEFAULT_ALL), DEFVAL(Vector<Color>()), DEFVAL(1.0), DEFVAL(0), DEFVAL(Rect2()), DEFVAL(0));
#ifndef DISABLE_DEPRECATED
	ClassDB::bind_method(D_METHOD("draw_list_begin_split", "framebuffer", "splits", "initial_color_action", "final_color_action", "initial_depth_action", "final_depth_action", "clear_color_values", "clear_depth", "clear_stencil", "region", "storage_textures"), &RenderingDevice::_draw_list_begin_split, DEFVAL(Vector<Color>()), DEFVAL(1.0), DEFVAL(0), DEFVAL(Rect2()), DEFVAL(TypedArray<RID>()));
#endif

	ClassDB::bind_method(D_METHOD("draw_list_set_blend_constants", "draw_list", "color"), &RenderingDevice::draw_list_set_blend_constants);
	ClassDB::bind_method(D_METHOD("draw_list_bind_render_pipeline", "draw_list", "render_pipeline"), &RenderingDevice::draw_list_bind_render_pipeline);
	ClassDB::bind_method(D_METHOD("draw_list_bind_uniform_set", "draw_list", "uniform_set", "set_index"), &RenderingDevice::draw_list_bind_uniform_set);
	ClassDB::bind_method(D_METHOD("draw_list_bind_vertex_array", "draw_list", "vertex_array"), &RenderingDevice::draw_list_bind_vertex_array);
	ClassDB::bind_method(D_METHOD("draw_list_bind_vertex_buffers_format", "draw_list", "vertex_format", "vertex_count", "vertex_buffers", "offsets"), &RenderingDevice::_draw_list_bind_vertex_buffers_format, DEFVAL(Vector<int64_t>()));
	ClassDB::bind_method(D_METHOD("draw_list_bind_index_array", "draw_list", "index_array"), &RenderingDevice::draw_list_bind_index_array);
	ClassDB::bind_method(D_METHOD("draw_list_set_push_constant", "draw_list", "buffer", "size_bytes"), &RenderingDevice::_draw_list_set_push_constant);

	ClassDB::bind_method(D_METHOD("draw_list_draw", "draw_list", "use_indices", "instances", "procedural_vertex_count"), &RenderingDevice::draw_list_draw, DEFVAL(0));
	ClassDB::bind_method(D_METHOD("draw_list_draw_indirect", "draw_list", "use_indices", "buffer", "offset", "draw_count", "stride"), &RenderingDevice::draw_list_draw_indirect, DEFVAL(0), DEFVAL(1), DEFVAL(0));
	ClassDB::bind_method(D_METHOD("draw_list_draw_mesh_tasks", "draw_list", "x", "y", "z"), &RenderingDevice::draw_list_draw_mesh_tasks, DEFVAL(1), DEFVAL(1));
	ClassDB::bind_method(D_METHOD("draw_list_draw_mesh_tasks_indirect", "draw_list", "buffer", "offset", "draw_count", "stride"), &RenderingDevice::draw_list_draw_mesh_tasks_indirect, DEFVAL(0), DEFVAL(1), DEFVAL(0));
	ClassDB::bind_method(D_METHOD("is_mesh_shading_supported"), &RenderingDevice::is_mesh_shading_supported);

	ClassDB::bind_method(D_METHOD("draw_list_enable_scissor", "draw_list", "rect"), &RenderingDevice::draw_list_enable_scissor, DEFVAL(Rect2()));
	ClassDB::bind_method(D_METHOD("draw_list_disable_scissor", "draw_list"), &RenderingDevice::draw_list_disable_scissor);

	ClassDB::bind_method(D_METHOD("draw_list_switch_to_next_pass"), &RenderingDevice::draw_list_switch_to_next_pass);
#ifndef DISABLE_DEPRECATED
	ClassDB::bind_method(D_METHOD("draw_list_switch_to_next_pass_split", "splits"), &RenderingDevice::_draw_list_switch_to_next_pass_split);
#endif

	ClassDB::bind_method(D_METHOD("draw_list_end"), &RenderingDevice::draw_list_end);

	ClassDB::bind_method(D_METHOD("compute_list_begin"), &RenderingDevice::compute_list_begin);
	ClassDB::bind_method(D_METHOD("compute_list_bind_compute_pipeline", "compute_list", "compute_pipeline"), &RenderingDevice::compute_list_bind_compute_pipeline);
	ClassDB::bind_method(D_METHOD("compute_list_set_push_constant", "compute_list", "buffer", "size_bytes"), &RenderingDevice::_compute_list_set_push_constant);
	ClassDB::bind_method(D_METHOD("compute_list_bind_uniform_set", "compute_list", "uniform_set", "set_index"), &RenderingDevice::compute_list_bind_uniform_set);
	ClassDB::bind_method(D_METHOD("compute_list_dispatch", "compute_list", "x_groups", "y_groups", "z_groups"), &RenderingDevice::compute_list_dispatch);
	ClassDB::bind_method(D_METHOD("compute_list_dispatch_indirect", "compute_list", "buffer", "offset"), &RenderingDevice::compute_list_dispatch_indirect);
	ClassDB::bind_method(D_METHOD("compute_list_add_barrier", "compute_list"), &RenderingDevice::compute_list_add_barrier);
	ClassDB::bind_method(D_METHOD("compute_list_end"), &RenderingDevice::compute_list_end);

	ClassDB::bind_method(D_METHOD("raytracing_list_begin"), &RenderingDevice::raytracing_list_begin);
	ClassDB::bind_method(D_METHOD("raytracing_list_bind_raytracing_pipeline", "raytracing_list", "raytracing_pipeline"), &RenderingDevice::raytracing_list_bind_raytracing_pipeline);
	ClassDB::bind_method(D_METHOD("raytracing_list_set_push_constant", "raytracing_list", "buffer", "size_bytes"), &RenderingDevice::_raytracing_list_set_push_constant);
	ClassDB::bind_method(D_METHOD("raytracing_list_bind_uniform_set", "raytracing_list", "uniform_set", "set_index"), &RenderingDevice::raytracing_list_bind_uniform_set);
	ClassDB::bind_method(D_METHOD("raytracing_list_trace_rays", "raytracing_list", "raygen_shader_index", "hit_sbt", "width", "height", "depth"), &RenderingDevice::raytracing_list_trace_rays);
	ClassDB::bind_method(D_METHOD("raytracing_list_end"), &RenderingDevice::raytracing_list_end);

	ClassDB::bind_method(D_METHOD("free_rid", "rid"), &RenderingDevice::free_rid);

	ClassDB::bind_method(D_METHOD("capture_timestamp", "name"), &RenderingDevice::capture_timestamp);
	ClassDB::bind_method(D_METHOD("get_captured_timestamps_count"), &RenderingDevice::get_captured_timestamps_count);
	ClassDB::bind_method(D_METHOD("get_captured_timestamps_frame"), &RenderingDevice::get_captured_timestamps_frame);
	ClassDB::bind_method(D_METHOD("get_captured_timestamp_gpu_time", "index"), &RenderingDevice::get_captured_timestamp_gpu_time);
	ClassDB::bind_method(D_METHOD("get_captured_timestamp_cpu_time", "index"), &RenderingDevice::get_captured_timestamp_cpu_time);
	ClassDB::bind_method(D_METHOD("get_captured_timestamp_name", "index"), &RenderingDevice::get_captured_timestamp_name);

	ClassDB::bind_method(D_METHOD("has_feature", "feature"), &RenderingDevice::has_feature);
	ClassDB::bind_method(D_METHOD("limit_get", "limit"), &RenderingDevice::limit_get);
	ClassDB::bind_method(D_METHOD("get_frame_delay"), &RenderingDevice::get_frame_delay);
	ClassDB::bind_method(D_METHOD("submit"), &RenderingDevice::submit);
	ClassDB::bind_method(D_METHOD("sync"), &RenderingDevice::sync);

#ifndef DISABLE_DEPRECATED
	ClassDB::bind_method(D_METHOD("barrier", "from", "to"), &RenderingDevice::barrier, DEFVAL(BARRIER_MASK_ALL_BARRIERS), DEFVAL(BARRIER_MASK_ALL_BARRIERS));
	ClassDB::bind_method(D_METHOD("full_barrier"), &RenderingDevice::full_barrier);
#endif

	ClassDB::bind_method(D_METHOD("create_local_device"), &RenderingDevice::create_local_device);

	ClassDB::bind_method(D_METHOD("set_resource_name", "id", "name"), &RenderingDevice::set_resource_name);

	ClassDB::bind_method(D_METHOD("draw_command_begin_label", "name", "color"), &RenderingDevice::_draw_command_begin_label);
#ifndef DISABLE_DEPRECATED
	ClassDB::bind_method(D_METHOD("draw_command_insert_label", "name", "color"), &RenderingDevice::draw_command_insert_label);
#endif
	ClassDB::bind_method(D_METHOD("draw_command_end_label"), &RenderingDevice::draw_command_end_label);

	ClassDB::bind_method(D_METHOD("get_device_vendor_name"), &RenderingDevice::get_device_vendor_name);
	ClassDB::bind_method(D_METHOD("get_device_name"), &RenderingDevice::get_device_name);
	ClassDB::bind_method(D_METHOD("get_device_pipeline_cache_uuid"), &RenderingDevice::get_device_pipeline_cache_uuid);

	ClassDB::bind_method(D_METHOD("get_memory_usage", "type"), &RenderingDevice::get_memory_usage);
	ClassDB::bind_method(D_METHOD("get_video_memory_budget"), &RenderingDevice::get_video_memory_budget);
	ClassDB::bind_method(D_METHOD("get_video_memory_usage"), &RenderingDevice::get_video_memory_usage);

	ClassDB::bind_method(D_METHOD("get_driver_resource", "resource", "rid", "index"), &RenderingDevice::get_driver_resource);

	ClassDB::bind_method(D_METHOD("get_perf_report"), &RenderingDevice::get_perf_report);

	ClassDB::bind_method(D_METHOD("get_driver_and_device_memory_report"), &RenderingDevice::get_driver_and_device_memory_report);
	ClassDB::bind_method(D_METHOD("get_tracked_object_name", "type_index"), &RenderingDevice::get_tracked_object_name);
	ClassDB::bind_method(D_METHOD("get_tracked_object_type_count"), &RenderingDevice::get_tracked_object_type_count);
	ClassDB::bind_method(D_METHOD("get_driver_total_memory"), &RenderingDevice::get_driver_total_memory);
	ClassDB::bind_method(D_METHOD("get_driver_allocation_count"), &RenderingDevice::get_driver_allocation_count);
	ClassDB::bind_method(D_METHOD("get_driver_memory_by_object_type", "type"), &RenderingDevice::get_driver_memory_by_object_type);
	ClassDB::bind_method(D_METHOD("get_driver_allocs_by_object_type", "type"), &RenderingDevice::get_driver_allocs_by_object_type);
	ClassDB::bind_method(D_METHOD("get_device_total_memory"), &RenderingDevice::get_device_total_memory);
	ClassDB::bind_method(D_METHOD("get_device_allocation_count"), &RenderingDevice::get_device_allocation_count);
	ClassDB::bind_method(D_METHOD("get_device_memory_by_object_type", "type"), &RenderingDevice::get_device_memory_by_object_type);
	ClassDB::bind_method(D_METHOD("get_device_allocs_by_object_type", "type"), &RenderingDevice::get_device_allocs_by_object_type);

	BIND_ENUM_CONSTANT(RenderingDeviceEnums::DEVICE_TYPE_OTHER);
	BIND_ENUM_CONSTANT(RenderingDeviceEnums::DEVICE_TYPE_INTEGRATED_GPU);
	BIND_ENUM_CONSTANT(RenderingDeviceEnums::DEVICE_TYPE_DISCRETE_GPU);
	BIND_ENUM_CONSTANT(RenderingDeviceEnums::DEVICE_TYPE_VIRTUAL_GPU);
	BIND_ENUM_CONSTANT(RenderingDeviceEnums::DEVICE_TYPE_CPU);
	BIND_ENUM_CONSTANT(RenderingDeviceEnums::DEVICE_TYPE_MAX);

	BIND_ENUM_CONSTANT(DRIVER_RESOURCE_LOGICAL_DEVICE);
	BIND_ENUM_CONSTANT(DRIVER_RESOURCE_PHYSICAL_DEVICE);
	BIND_ENUM_CONSTANT(DRIVER_RESOURCE_TOPMOST_OBJECT);
	BIND_ENUM_CONSTANT(DRIVER_RESOURCE_COMMAND_QUEUE);
	BIND_ENUM_CONSTANT(DRIVER_RESOURCE_QUEUE_FAMILY);
	BIND_ENUM_CONSTANT(DRIVER_RESOURCE_TEXTURE);
	BIND_ENUM_CONSTANT(DRIVER_RESOURCE_TEXTURE_VIEW);
	BIND_ENUM_CONSTANT(DRIVER_RESOURCE_TEXTURE_DATA_FORMAT);
	BIND_ENUM_CONSTANT(DRIVER_RESOURCE_TEXTURE_DEVICE_MEMORY);
	BIND_ENUM_CONSTANT(DRIVER_RESOURCE_TEXTURE_USAGE_FLAGS);
	BIND_ENUM_CONSTANT(DRIVER_RESOURCE_SAMPLER);
	BIND_ENUM_CONSTANT(DRIVER_RESOURCE_UNIFORM_SET);
	BIND_ENUM_CONSTANT(DRIVER_RESOURCE_BUFFER);
	BIND_ENUM_CONSTANT(DRIVER_RESOURCE_COMPUTE_PIPELINE);
	BIND_ENUM_CONSTANT(DRIVER_RESOURCE_RENDER_PIPELINE);
#ifndef DISABLE_DEPRECATED
	BIND_ENUM_CONSTANT(DRIVER_RESOURCE_VULKAN_DEVICE);
	BIND_ENUM_CONSTANT(DRIVER_RESOURCE_VULKAN_PHYSICAL_DEVICE);
	BIND_ENUM_CONSTANT(DRIVER_RESOURCE_VULKAN_INSTANCE);
	BIND_ENUM_CONSTANT(DRIVER_RESOURCE_VULKAN_QUEUE);
	BIND_ENUM_CONSTANT(DRIVER_RESOURCE_VULKAN_QUEUE_FAMILY_INDEX);
	BIND_ENUM_CONSTANT(DRIVER_RESOURCE_VULKAN_IMAGE);
	BIND_ENUM_CONSTANT(DRIVER_RESOURCE_VULKAN_IMAGE_VIEW);
	BIND_ENUM_CONSTANT(DRIVER_RESOURCE_VULKAN_IMAGE_NATIVE_TEXTURE_FORMAT);
	BIND_ENUM_CONSTANT(DRIVER_RESOURCE_VULKAN_SAMPLER);
	BIND_ENUM_CONSTANT(DRIVER_RESOURCE_VULKAN_DESCRIPTOR_SET);
	BIND_ENUM_CONSTANT(DRIVER_RESOURCE_VULKAN_BUFFER);
	BIND_ENUM_CONSTANT(DRIVER_RESOURCE_VULKAN_COMPUTE_PIPELINE);
	BIND_ENUM_CONSTANT(DRIVER_RESOURCE_VULKAN_RENDER_PIPELINE);
#endif

	BIND_ENUM_CONSTANT(DATA_FORMAT_R4G4_UNORM_PACK8);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R4G4B4A4_UNORM_PACK16);
	BIND_ENUM_CONSTANT(DATA_FORMAT_B4G4R4A4_UNORM_PACK16);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R5G6B5_UNORM_PACK16);
	BIND_ENUM_CONSTANT(DATA_FORMAT_B5G6R5_UNORM_PACK16);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R5G5B5A1_UNORM_PACK16);
	BIND_ENUM_CONSTANT(DATA_FORMAT_B5G5R5A1_UNORM_PACK16);
	BIND_ENUM_CONSTANT(DATA_FORMAT_A1R5G5B5_UNORM_PACK16);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R8_UNORM);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R8_SNORM);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R8_USCALED);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R8_SSCALED);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R8_UINT);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R8_SINT);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R8_SRGB);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R8G8_UNORM);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R8G8_SNORM);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R8G8_USCALED);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R8G8_SSCALED);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R8G8_UINT);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R8G8_SINT);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R8G8_SRGB);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R8G8B8_UNORM);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R8G8B8_SNORM);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R8G8B8_USCALED);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R8G8B8_SSCALED);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R8G8B8_UINT);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R8G8B8_SINT);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R8G8B8_SRGB);
	BIND_ENUM_CONSTANT(DATA_FORMAT_B8G8R8_UNORM);
	BIND_ENUM_CONSTANT(DATA_FORMAT_B8G8R8_SNORM);
	BIND_ENUM_CONSTANT(DATA_FORMAT_B8G8R8_USCALED);
	BIND_ENUM_CONSTANT(DATA_FORMAT_B8G8R8_SSCALED);
	BIND_ENUM_CONSTANT(DATA_FORMAT_B8G8R8_UINT);
	BIND_ENUM_CONSTANT(DATA_FORMAT_B8G8R8_SINT);
	BIND_ENUM_CONSTANT(DATA_FORMAT_B8G8R8_SRGB);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R8G8B8A8_UNORM);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R8G8B8A8_SNORM);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R8G8B8A8_USCALED);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R8G8B8A8_SSCALED);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R8G8B8A8_UINT);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R8G8B8A8_SINT);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R8G8B8A8_SRGB);
	BIND_ENUM_CONSTANT(DATA_FORMAT_B8G8R8A8_UNORM);
	BIND_ENUM_CONSTANT(DATA_FORMAT_B8G8R8A8_SNORM);
	BIND_ENUM_CONSTANT(DATA_FORMAT_B8G8R8A8_USCALED);
	BIND_ENUM_CONSTANT(DATA_FORMAT_B8G8R8A8_SSCALED);
	BIND_ENUM_CONSTANT(DATA_FORMAT_B8G8R8A8_UINT);
	BIND_ENUM_CONSTANT(DATA_FORMAT_B8G8R8A8_SINT);
	BIND_ENUM_CONSTANT(DATA_FORMAT_B8G8R8A8_SRGB);
	BIND_ENUM_CONSTANT(DATA_FORMAT_A8B8G8R8_UNORM_PACK32);
	BIND_ENUM_CONSTANT(DATA_FORMAT_A8B8G8R8_SNORM_PACK32);
	BIND_ENUM_CONSTANT(DATA_FORMAT_A8B8G8R8_USCALED_PACK32);
	BIND_ENUM_CONSTANT(DATA_FORMAT_A8B8G8R8_SSCALED_PACK32);
	BIND_ENUM_CONSTANT(DATA_FORMAT_A8B8G8R8_UINT_PACK32);
	BIND_ENUM_CONSTANT(DATA_FORMAT_A8B8G8R8_SINT_PACK32);
	BIND_ENUM_CONSTANT(DATA_FORMAT_A8B8G8R8_SRGB_PACK32);
	BIND_ENUM_CONSTANT(DATA_FORMAT_A2R10G10B10_UNORM_PACK32);
	BIND_ENUM_CONSTANT(DATA_FORMAT_A2R10G10B10_SNORM_PACK32);
	BIND_ENUM_CONSTANT(DATA_FORMAT_A2R10G10B10_USCALED_PACK32);
	BIND_ENUM_CONSTANT(DATA_FORMAT_A2R10G10B10_SSCALED_PACK32);
	BIND_ENUM_CONSTANT(DATA_FORMAT_A2R10G10B10_UINT_PACK32);
	BIND_ENUM_CONSTANT(DATA_FORMAT_A2R10G10B10_SINT_PACK32);
	BIND_ENUM_CONSTANT(DATA_FORMAT_A2B10G10R10_UNORM_PACK32);
	BIND_ENUM_CONSTANT(DATA_FORMAT_A2B10G10R10_SNORM_PACK32);
	BIND_ENUM_CONSTANT(DATA_FORMAT_A2B10G10R10_USCALED_PACK32);
	BIND_ENUM_CONSTANT(DATA_FORMAT_A2B10G10R10_SSCALED_PACK32);
	BIND_ENUM_CONSTANT(DATA_FORMAT_A2B10G10R10_UINT_PACK32);
	BIND_ENUM_CONSTANT(DATA_FORMAT_A2B10G10R10_SINT_PACK32);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R16_UNORM);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R16_SNORM);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R16_USCALED);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R16_SSCALED);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R16_UINT);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R16_SINT);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R16_SFLOAT);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R16G16_UNORM);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R16G16_SNORM);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R16G16_USCALED);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R16G16_SSCALED);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R16G16_UINT);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R16G16_SINT);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R16G16_SFLOAT);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R16G16B16_UNORM);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R16G16B16_SNORM);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R16G16B16_USCALED);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R16G16B16_SSCALED);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R16G16B16_UINT);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R16G16B16_SINT);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R16G16B16_SFLOAT);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R16G16B16A16_UNORM);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R16G16B16A16_SNORM);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R16G16B16A16_USCALED);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R16G16B16A16_SSCALED);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R16G16B16A16_UINT);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R16G16B16A16_SINT);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R16G16B16A16_SFLOAT);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R32_UINT);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R32_SINT);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R32_SFLOAT);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R32G32_UINT);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R32G32_SINT);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R32G32_SFLOAT);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R32G32B32_UINT);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R32G32B32_SINT);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R32G32B32_SFLOAT);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R32G32B32A32_UINT);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R32G32B32A32_SINT);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R32G32B32A32_SFLOAT);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R64_UINT);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R64_SINT);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R64_SFLOAT);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R64G64_UINT);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R64G64_SINT);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R64G64_SFLOAT);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R64G64B64_UINT);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R64G64B64_SINT);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R64G64B64_SFLOAT);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R64G64B64A64_UINT);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R64G64B64A64_SINT);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R64G64B64A64_SFLOAT);
	BIND_ENUM_CONSTANT(DATA_FORMAT_B10G11R11_UFLOAT_PACK32);
	BIND_ENUM_CONSTANT(DATA_FORMAT_E5B9G9R9_UFLOAT_PACK32);
	BIND_ENUM_CONSTANT(DATA_FORMAT_D16_UNORM);
	BIND_ENUM_CONSTANT(DATA_FORMAT_X8_D24_UNORM_PACK32);
	BIND_ENUM_CONSTANT(DATA_FORMAT_D32_SFLOAT);
	BIND_ENUM_CONSTANT(DATA_FORMAT_S8_UINT);
	BIND_ENUM_CONSTANT(DATA_FORMAT_D16_UNORM_S8_UINT);
	BIND_ENUM_CONSTANT(DATA_FORMAT_D24_UNORM_S8_UINT);
	BIND_ENUM_CONSTANT(DATA_FORMAT_D32_SFLOAT_S8_UINT);
	BIND_ENUM_CONSTANT(DATA_FORMAT_BC1_RGB_UNORM_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_BC1_RGB_SRGB_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_BC1_RGBA_UNORM_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_BC1_RGBA_SRGB_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_BC2_UNORM_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_BC2_SRGB_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_BC3_UNORM_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_BC3_SRGB_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_BC4_UNORM_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_BC4_SNORM_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_BC5_UNORM_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_BC5_SNORM_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_BC6H_UFLOAT_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_BC6H_SFLOAT_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_BC7_UNORM_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_BC7_SRGB_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_ETC2_R8G8B8_UNORM_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_ETC2_R8G8B8_SRGB_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_ETC2_R8G8B8A1_UNORM_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_ETC2_R8G8B8A1_SRGB_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_ETC2_R8G8B8A8_UNORM_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_ETC2_R8G8B8A8_SRGB_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_EAC_R11_UNORM_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_EAC_R11_SNORM_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_EAC_R11G11_UNORM_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_EAC_R11G11_SNORM_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_ASTC_4x4_UNORM_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_ASTC_4x4_SRGB_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_ASTC_5x4_UNORM_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_ASTC_5x4_SRGB_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_ASTC_5x5_UNORM_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_ASTC_5x5_SRGB_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_ASTC_6x5_UNORM_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_ASTC_6x5_SRGB_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_ASTC_6x6_UNORM_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_ASTC_6x6_SRGB_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_ASTC_8x5_UNORM_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_ASTC_8x5_SRGB_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_ASTC_8x6_UNORM_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_ASTC_8x6_SRGB_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_ASTC_8x8_UNORM_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_ASTC_8x8_SRGB_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_ASTC_10x5_UNORM_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_ASTC_10x5_SRGB_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_ASTC_10x6_UNORM_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_ASTC_10x6_SRGB_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_ASTC_10x8_UNORM_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_ASTC_10x8_SRGB_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_ASTC_10x10_UNORM_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_ASTC_10x10_SRGB_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_ASTC_12x10_UNORM_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_ASTC_12x10_SRGB_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_ASTC_12x12_UNORM_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_ASTC_12x12_SRGB_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_G8B8G8R8_422_UNORM);
	BIND_ENUM_CONSTANT(DATA_FORMAT_B8G8R8G8_422_UNORM);
	BIND_ENUM_CONSTANT(DATA_FORMAT_G8_B8_R8_3PLANE_420_UNORM);
	BIND_ENUM_CONSTANT(DATA_FORMAT_G8_B8R8_2PLANE_420_UNORM);
	BIND_ENUM_CONSTANT(DATA_FORMAT_G8_B8_R8_3PLANE_422_UNORM);
	BIND_ENUM_CONSTANT(DATA_FORMAT_G8_B8R8_2PLANE_422_UNORM);
	BIND_ENUM_CONSTANT(DATA_FORMAT_G8_B8_R8_3PLANE_444_UNORM);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R10X6_UNORM_PACK16);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R10X6G10X6_UNORM_2PACK16);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R10X6G10X6B10X6A10X6_UNORM_4PACK16);
	BIND_ENUM_CONSTANT(DATA_FORMAT_G10X6B10X6G10X6R10X6_422_UNORM_4PACK16);
	BIND_ENUM_CONSTANT(DATA_FORMAT_B10X6G10X6R10X6G10X6_422_UNORM_4PACK16);
	BIND_ENUM_CONSTANT(DATA_FORMAT_G10X6_B10X6_R10X6_3PLANE_420_UNORM_3PACK16);
	BIND_ENUM_CONSTANT(DATA_FORMAT_G10X6_B10X6R10X6_2PLANE_420_UNORM_3PACK16);
	BIND_ENUM_CONSTANT(DATA_FORMAT_G10X6_B10X6_R10X6_3PLANE_422_UNORM_3PACK16);
	BIND_ENUM_CONSTANT(DATA_FORMAT_G10X6_B10X6R10X6_2PLANE_422_UNORM_3PACK16);
	BIND_ENUM_CONSTANT(DATA_FORMAT_G10X6_B10X6_R10X6_3PLANE_444_UNORM_3PACK16);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R12X4_UNORM_PACK16);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R12X4G12X4_UNORM_2PACK16);
	BIND_ENUM_CONSTANT(DATA_FORMAT_R12X4G12X4B12X4A12X4_UNORM_4PACK16);
	BIND_ENUM_CONSTANT(DATA_FORMAT_G12X4B12X4G12X4R12X4_422_UNORM_4PACK16);
	BIND_ENUM_CONSTANT(DATA_FORMAT_B12X4G12X4R12X4G12X4_422_UNORM_4PACK16);
	BIND_ENUM_CONSTANT(DATA_FORMAT_G12X4_B12X4_R12X4_3PLANE_420_UNORM_3PACK16);
	BIND_ENUM_CONSTANT(DATA_FORMAT_G12X4_B12X4R12X4_2PLANE_420_UNORM_3PACK16);
	BIND_ENUM_CONSTANT(DATA_FORMAT_G12X4_B12X4_R12X4_3PLANE_422_UNORM_3PACK16);
	BIND_ENUM_CONSTANT(DATA_FORMAT_G12X4_B12X4R12X4_2PLANE_422_UNORM_3PACK16);
	BIND_ENUM_CONSTANT(DATA_FORMAT_G12X4_B12X4_R12X4_3PLANE_444_UNORM_3PACK16);
	BIND_ENUM_CONSTANT(DATA_FORMAT_G16B16G16R16_422_UNORM);
	BIND_ENUM_CONSTANT(DATA_FORMAT_B16G16R16G16_422_UNORM);
	BIND_ENUM_CONSTANT(DATA_FORMAT_G16_B16_R16_3PLANE_420_UNORM);
	BIND_ENUM_CONSTANT(DATA_FORMAT_G16_B16R16_2PLANE_420_UNORM);
	BIND_ENUM_CONSTANT(DATA_FORMAT_G16_B16_R16_3PLANE_422_UNORM);
	BIND_ENUM_CONSTANT(DATA_FORMAT_G16_B16R16_2PLANE_422_UNORM);
	BIND_ENUM_CONSTANT(DATA_FORMAT_G16_B16_R16_3PLANE_444_UNORM);
	BIND_ENUM_CONSTANT(DATA_FORMAT_ASTC_4x4_SFLOAT_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_ASTC_5x4_SFLOAT_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_ASTC_5x5_SFLOAT_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_ASTC_6x5_SFLOAT_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_ASTC_6x6_SFLOAT_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_ASTC_8x5_SFLOAT_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_ASTC_8x6_SFLOAT_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_ASTC_8x8_SFLOAT_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_ASTC_10x5_SFLOAT_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_ASTC_10x6_SFLOAT_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_ASTC_10x8_SFLOAT_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_ASTC_10x10_SFLOAT_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_ASTC_12x10_SFLOAT_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_ASTC_12x12_SFLOAT_BLOCK);
	BIND_ENUM_CONSTANT(DATA_FORMAT_MAX);

#ifndef DISABLE_DEPRECATED
	BIND_BITFIELD_FLAG(BARRIER_MASK_VERTEX);
	BIND_BITFIELD_FLAG(BARRIER_MASK_FRAGMENT);
	BIND_BITFIELD_FLAG(BARRIER_MASK_COMPUTE);
	BIND_BITFIELD_FLAG(BARRIER_MASK_TRANSFER);
	BIND_BITFIELD_FLAG(BARRIER_MASK_RASTER);
	BIND_BITFIELD_FLAG(BARRIER_MASK_ALL_BARRIERS);
	BIND_BITFIELD_FLAG(BARRIER_MASK_NO_BARRIER);
#endif

	BIND_ENUM_CONSTANT(TEXTURE_TYPE_1D);
	BIND_ENUM_CONSTANT(TEXTURE_TYPE_2D);
	BIND_ENUM_CONSTANT(TEXTURE_TYPE_3D);
	BIND_ENUM_CONSTANT(TEXTURE_TYPE_CUBE);
	BIND_ENUM_CONSTANT(TEXTURE_TYPE_1D_ARRAY);
	BIND_ENUM_CONSTANT(TEXTURE_TYPE_2D_ARRAY);
	BIND_ENUM_CONSTANT(TEXTURE_TYPE_CUBE_ARRAY);
	BIND_ENUM_CONSTANT(TEXTURE_TYPE_MAX);

	BIND_ENUM_CONSTANT(TEXTURE_SAMPLES_1);
	BIND_ENUM_CONSTANT(TEXTURE_SAMPLES_2);
	BIND_ENUM_CONSTANT(TEXTURE_SAMPLES_4);
	BIND_ENUM_CONSTANT(TEXTURE_SAMPLES_8);
	BIND_ENUM_CONSTANT(TEXTURE_SAMPLES_16);
	BIND_ENUM_CONSTANT(TEXTURE_SAMPLES_32);
	BIND_ENUM_CONSTANT(TEXTURE_SAMPLES_64);
	BIND_ENUM_CONSTANT(TEXTURE_SAMPLES_MAX);

	BIND_BITFIELD_FLAG(TEXTURE_USAGE_SAMPLING_BIT);
	BIND_BITFIELD_FLAG(TEXTURE_USAGE_COLOR_ATTACHMENT_BIT);
	BIND_BITFIELD_FLAG(TEXTURE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT);
	BIND_BITFIELD_FLAG(TEXTURE_USAGE_DEPTH_RESOLVE_ATTACHMENT_BIT);
	BIND_BITFIELD_FLAG(TEXTURE_USAGE_STORAGE_BIT);
	BIND_BITFIELD_FLAG(TEXTURE_USAGE_STORAGE_ATOMIC_BIT);
	BIND_BITFIELD_FLAG(TEXTURE_USAGE_CPU_READ_BIT);
	BIND_BITFIELD_FLAG(TEXTURE_USAGE_CAN_UPDATE_BIT);
	BIND_BITFIELD_FLAG(TEXTURE_USAGE_CAN_COPY_FROM_BIT);
	BIND_BITFIELD_FLAG(TEXTURE_USAGE_CAN_COPY_TO_BIT);
	BIND_BITFIELD_FLAG(TEXTURE_USAGE_INPUT_ATTACHMENT_BIT);

	BIND_ENUM_CONSTANT(TEXTURE_SWIZZLE_IDENTITY);
	BIND_ENUM_CONSTANT(TEXTURE_SWIZZLE_ZERO);
	BIND_ENUM_CONSTANT(TEXTURE_SWIZZLE_ONE);
	BIND_ENUM_CONSTANT(TEXTURE_SWIZZLE_R);
	BIND_ENUM_CONSTANT(TEXTURE_SWIZZLE_G);
	BIND_ENUM_CONSTANT(TEXTURE_SWIZZLE_B);
	BIND_ENUM_CONSTANT(TEXTURE_SWIZZLE_A);
	BIND_ENUM_CONSTANT(TEXTURE_SWIZZLE_MAX);

	BIND_ENUM_CONSTANT(TEXTURE_SLICE_2D);
	BIND_ENUM_CONSTANT(TEXTURE_SLICE_CUBEMAP);
	BIND_ENUM_CONSTANT(TEXTURE_SLICE_3D);

	BIND_ENUM_CONSTANT(SAMPLER_FILTER_NEAREST);
	BIND_ENUM_CONSTANT(SAMPLER_FILTER_LINEAR);
	BIND_ENUM_CONSTANT(SAMPLER_REPEAT_MODE_REPEAT);
	BIND_ENUM_CONSTANT(SAMPLER_REPEAT_MODE_MIRRORED_REPEAT);
	BIND_ENUM_CONSTANT(SAMPLER_REPEAT_MODE_CLAMP_TO_EDGE);
	BIND_ENUM_CONSTANT(SAMPLER_REPEAT_MODE_CLAMP_TO_BORDER);
	BIND_ENUM_CONSTANT(SAMPLER_REPEAT_MODE_MIRROR_CLAMP_TO_EDGE);
	BIND_ENUM_CONSTANT(SAMPLER_REPEAT_MODE_MAX);

	BIND_ENUM_CONSTANT(SAMPLER_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK);
	BIND_ENUM_CONSTANT(SAMPLER_BORDER_COLOR_INT_TRANSPARENT_BLACK);
	BIND_ENUM_CONSTANT(SAMPLER_BORDER_COLOR_FLOAT_OPAQUE_BLACK);
	BIND_ENUM_CONSTANT(SAMPLER_BORDER_COLOR_INT_OPAQUE_BLACK);
	BIND_ENUM_CONSTANT(SAMPLER_BORDER_COLOR_FLOAT_OPAQUE_WHITE);
	BIND_ENUM_CONSTANT(SAMPLER_BORDER_COLOR_INT_OPAQUE_WHITE);
	BIND_ENUM_CONSTANT(SAMPLER_BORDER_COLOR_MAX);

	BIND_ENUM_CONSTANT(VERTEX_FREQUENCY_VERTEX);
	BIND_ENUM_CONSTANT(VERTEX_FREQUENCY_INSTANCE);

	BIND_ENUM_CONSTANT(INDEX_BUFFER_FORMAT_UINT16);
	BIND_ENUM_CONSTANT(INDEX_BUFFER_FORMAT_UINT32);

	BIND_BITFIELD_FLAG(STORAGE_BUFFER_USAGE_DISPATCH_INDIRECT);

	BIND_BITFIELD_FLAG(BUFFER_CREATION_DEVICE_ADDRESS_BIT);
	BIND_BITFIELD_FLAG(BUFFER_CREATION_AS_STORAGE_BIT);
	// Not exposed on purpose. This flag is too dangerous to be exposed to regular GD users.
	//BIND_BITFIELD_FLAG(BUFFER_CREATION_DYNAMIC_PERSISTENT_BIT);
	BIND_BITFIELD_FLAG(BUFFER_CREATION_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT);

	BIND_BITFIELD_FLAG(ACCELERATION_STRUCTURE_ALLOW_UPDATE_BIT);
	BIND_BITFIELD_FLAG(ACCELERATION_STRUCTURE_ALLOW_COMPACTION_BIT);
	BIND_BITFIELD_FLAG(ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT);
	BIND_BITFIELD_FLAG(ACCELERATION_STRUCTURE_PREFER_FAST_BUILD_BIT);
	BIND_BITFIELD_FLAG(ACCELERATION_STRUCTURE_LOW_MEMORY_BIT);

	BIND_BITFIELD_FLAG(ACCELERATION_STRUCTURE_GEOMETRY_OPAQUE_BIT);
	BIND_BITFIELD_FLAG(ACCELERATION_STRUCTURE_GEOMETRY_NO_DUPLICATE_ANY_HIT_INVOCATION_BIT);

	BIND_BITFIELD_FLAG(ACCELERATION_STRUCTURE_INSTANCE_TRIANGLE_FACING_CULL_DISABLE_BIT);
	BIND_BITFIELD_FLAG(ACCELERATION_STRUCTURE_INSTANCE_TRIANGLE_FLIP_FACING_BIT);
	BIND_BITFIELD_FLAG(ACCELERATION_STRUCTURE_INSTANCE_FORCE_OPAQUE_BIT);
	BIND_BITFIELD_FLAG(ACCELERATION_STRUCTURE_INSTANCE_FORCE_NO_OPAQUE_BIT);

	BIND_ENUM_CONSTANT(UNIFORM_TYPE_SAMPLER); //for sampling only (sampler GLSL type)
	BIND_ENUM_CONSTANT(UNIFORM_TYPE_SAMPLER_WITH_TEXTURE); // for sampling only); but includes a texture); (samplerXX GLSL type)); first a sampler then a texture
	BIND_ENUM_CONSTANT(UNIFORM_TYPE_TEXTURE); //only texture); (textureXX GLSL type)
	BIND_ENUM_CONSTANT(UNIFORM_TYPE_IMAGE); // storage image (imageXX GLSL type)); for compute mostly
	BIND_ENUM_CONSTANT(UNIFORM_TYPE_TEXTURE_BUFFER); // buffer texture (or TBO); textureBuffer type)
	BIND_ENUM_CONSTANT(UNIFORM_TYPE_SAMPLER_WITH_TEXTURE_BUFFER); // buffer texture with a sampler(or TBO); samplerBuffer type)
	BIND_ENUM_CONSTANT(UNIFORM_TYPE_IMAGE_BUFFER); //texel buffer); (imageBuffer type)); for compute mostly
	BIND_ENUM_CONSTANT(UNIFORM_TYPE_UNIFORM_BUFFER); //regular uniform buffer (or UBO).
	BIND_ENUM_CONSTANT(UNIFORM_TYPE_STORAGE_BUFFER); //storage buffer ("buffer" qualifier) like UBO); but supports storage); for compute mostly
	BIND_ENUM_CONSTANT(UNIFORM_TYPE_INPUT_ATTACHMENT); //used for sub-pass read/write); for mobile mostly
	BIND_ENUM_CONSTANT(UNIFORM_TYPE_UNIFORM_BUFFER_DYNAMIC); // Exposed in case a BUFFER_CREATION_DYNAMIC_PERSISTENT_BIT buffer created by C++ makes it into GD users.
	BIND_ENUM_CONSTANT(UNIFORM_TYPE_STORAGE_BUFFER_DYNAMIC); // Exposed in case a BUFFER_CREATION_DYNAMIC_PERSISTENT_BIT buffer created by C++ makes it into GD users.
	BIND_ENUM_CONSTANT(UNIFORM_TYPE_ACCELERATION_STRUCTURE); //acceleration structure (TLAS)); for raytracing
	BIND_ENUM_CONSTANT(UNIFORM_TYPE_MAX);

	BIND_ENUM_CONSTANT(RENDER_PRIMITIVE_POINTS);
	BIND_ENUM_CONSTANT(RENDER_PRIMITIVE_LINES);
	BIND_ENUM_CONSTANT(RENDER_PRIMITIVE_LINES_WITH_ADJACENCY);
	BIND_ENUM_CONSTANT(RENDER_PRIMITIVE_LINESTRIPS);
	BIND_ENUM_CONSTANT(RENDER_PRIMITIVE_LINESTRIPS_WITH_ADJACENCY);
	BIND_ENUM_CONSTANT(RENDER_PRIMITIVE_TRIANGLES);
	BIND_ENUM_CONSTANT(RENDER_PRIMITIVE_TRIANGLES_WITH_ADJACENCY);
	BIND_ENUM_CONSTANT(RENDER_PRIMITIVE_TRIANGLE_STRIPS);
	BIND_ENUM_CONSTANT(RENDER_PRIMITIVE_TRIANGLE_STRIPS_WITH_AJACENCY);
	BIND_ENUM_CONSTANT(RENDER_PRIMITIVE_TRIANGLE_STRIPS_WITH_RESTART_INDEX);
	BIND_ENUM_CONSTANT(RENDER_PRIMITIVE_TESSELATION_PATCH);
	BIND_ENUM_CONSTANT(RENDER_PRIMITIVE_MAX);

	BIND_ENUM_CONSTANT(POLYGON_CULL_DISABLED);
	BIND_ENUM_CONSTANT(POLYGON_CULL_FRONT);
	BIND_ENUM_CONSTANT(POLYGON_CULL_BACK);

	BIND_ENUM_CONSTANT(POLYGON_FRONT_FACE_CLOCKWISE);
	BIND_ENUM_CONSTANT(POLYGON_FRONT_FACE_COUNTER_CLOCKWISE);

	BIND_ENUM_CONSTANT(STENCIL_OP_KEEP);
	BIND_ENUM_CONSTANT(STENCIL_OP_ZERO);
	BIND_ENUM_CONSTANT(STENCIL_OP_REPLACE);
	BIND_ENUM_CONSTANT(STENCIL_OP_INCREMENT_AND_CLAMP);
	BIND_ENUM_CONSTANT(STENCIL_OP_DECREMENT_AND_CLAMP);
	BIND_ENUM_CONSTANT(STENCIL_OP_INVERT);
	BIND_ENUM_CONSTANT(STENCIL_OP_INCREMENT_AND_WRAP);
	BIND_ENUM_CONSTANT(STENCIL_OP_DECREMENT_AND_WRAP);
	BIND_ENUM_CONSTANT(STENCIL_OP_MAX); //not an actual operator); just the amount of operators :D

	BIND_ENUM_CONSTANT(COMPARE_OP_NEVER);
	BIND_ENUM_CONSTANT(COMPARE_OP_LESS);
	BIND_ENUM_CONSTANT(COMPARE_OP_EQUAL);
	BIND_ENUM_CONSTANT(COMPARE_OP_LESS_OR_EQUAL);
	BIND_ENUM_CONSTANT(COMPARE_OP_GREATER);
	BIND_ENUM_CONSTANT(COMPARE_OP_NOT_EQUAL);
	BIND_ENUM_CONSTANT(COMPARE_OP_GREATER_OR_EQUAL);
	BIND_ENUM_CONSTANT(COMPARE_OP_ALWAYS);
	BIND_ENUM_CONSTANT(COMPARE_OP_MAX);

	BIND_ENUM_CONSTANT(LOGIC_OP_CLEAR);
	BIND_ENUM_CONSTANT(LOGIC_OP_AND);
	BIND_ENUM_CONSTANT(LOGIC_OP_AND_REVERSE);
	BIND_ENUM_CONSTANT(LOGIC_OP_COPY);
	BIND_ENUM_CONSTANT(LOGIC_OP_AND_INVERTED);
	BIND_ENUM_CONSTANT(LOGIC_OP_NO_OP);
	BIND_ENUM_CONSTANT(LOGIC_OP_XOR);
	BIND_ENUM_CONSTANT(LOGIC_OP_OR);
	BIND_ENUM_CONSTANT(LOGIC_OP_NOR);
	BIND_ENUM_CONSTANT(LOGIC_OP_EQUIVALENT);
	BIND_ENUM_CONSTANT(LOGIC_OP_INVERT);
	BIND_ENUM_CONSTANT(LOGIC_OP_OR_REVERSE);
	BIND_ENUM_CONSTANT(LOGIC_OP_COPY_INVERTED);
	BIND_ENUM_CONSTANT(LOGIC_OP_OR_INVERTED);
	BIND_ENUM_CONSTANT(LOGIC_OP_NAND);
	BIND_ENUM_CONSTANT(LOGIC_OP_SET);
	BIND_ENUM_CONSTANT(LOGIC_OP_MAX); //not an actual operator); just the amount of operators :D

	BIND_ENUM_CONSTANT(BLEND_FACTOR_ZERO);
	BIND_ENUM_CONSTANT(BLEND_FACTOR_ONE);
	BIND_ENUM_CONSTANT(BLEND_FACTOR_SRC_COLOR);
	BIND_ENUM_CONSTANT(BLEND_FACTOR_ONE_MINUS_SRC_COLOR);
	BIND_ENUM_CONSTANT(BLEND_FACTOR_DST_COLOR);
	BIND_ENUM_CONSTANT(BLEND_FACTOR_ONE_MINUS_DST_COLOR);
	BIND_ENUM_CONSTANT(BLEND_FACTOR_SRC_ALPHA);
	BIND_ENUM_CONSTANT(BLEND_FACTOR_ONE_MINUS_SRC_ALPHA);
	BIND_ENUM_CONSTANT(BLEND_FACTOR_DST_ALPHA);
	BIND_ENUM_CONSTANT(BLEND_FACTOR_ONE_MINUS_DST_ALPHA);
	BIND_ENUM_CONSTANT(BLEND_FACTOR_CONSTANT_COLOR);
	BIND_ENUM_CONSTANT(BLEND_FACTOR_ONE_MINUS_CONSTANT_COLOR);
	BIND_ENUM_CONSTANT(BLEND_FACTOR_CONSTANT_ALPHA);
	BIND_ENUM_CONSTANT(BLEND_FACTOR_ONE_MINUS_CONSTANT_ALPHA);
	BIND_ENUM_CONSTANT(BLEND_FACTOR_SRC_ALPHA_SATURATE);
	BIND_ENUM_CONSTANT(BLEND_FACTOR_SRC1_COLOR);
	BIND_ENUM_CONSTANT(BLEND_FACTOR_ONE_MINUS_SRC1_COLOR);
	BIND_ENUM_CONSTANT(BLEND_FACTOR_SRC1_ALPHA);
	BIND_ENUM_CONSTANT(BLEND_FACTOR_ONE_MINUS_SRC1_ALPHA);
	BIND_ENUM_CONSTANT(BLEND_FACTOR_MAX);

	BIND_ENUM_CONSTANT(BLEND_OP_ADD);
	BIND_ENUM_CONSTANT(BLEND_OP_SUBTRACT);
	BIND_ENUM_CONSTANT(BLEND_OP_REVERSE_SUBTRACT);
	BIND_ENUM_CONSTANT(BLEND_OP_MINIMUM);
	BIND_ENUM_CONSTANT(BLEND_OP_MAXIMUM);
	BIND_ENUM_CONSTANT(BLEND_OP_MAX);

	BIND_BITFIELD_FLAG(DYNAMIC_STATE_LINE_WIDTH);
	BIND_BITFIELD_FLAG(DYNAMIC_STATE_DEPTH_BIAS);
	BIND_BITFIELD_FLAG(DYNAMIC_STATE_BLEND_CONSTANTS);
	BIND_BITFIELD_FLAG(DYNAMIC_STATE_DEPTH_BOUNDS);
	BIND_BITFIELD_FLAG(DYNAMIC_STATE_STENCIL_COMPARE_MASK);
	BIND_BITFIELD_FLAG(DYNAMIC_STATE_STENCIL_WRITE_MASK);
	BIND_BITFIELD_FLAG(DYNAMIC_STATE_STENCIL_REFERENCE);

#ifndef DISABLE_DEPRECATED
	BIND_ENUM_CONSTANT(INITIAL_ACTION_LOAD);
	BIND_ENUM_CONSTANT(INITIAL_ACTION_CLEAR);
	BIND_ENUM_CONSTANT(INITIAL_ACTION_DISCARD);
	BIND_ENUM_CONSTANT(INITIAL_ACTION_MAX);
	BIND_ENUM_CONSTANT(INITIAL_ACTION_CLEAR_REGION);
	BIND_ENUM_CONSTANT(INITIAL_ACTION_CLEAR_REGION_CONTINUE);
	BIND_ENUM_CONSTANT(INITIAL_ACTION_KEEP);
	BIND_ENUM_CONSTANT(INITIAL_ACTION_DROP);
	BIND_ENUM_CONSTANT(INITIAL_ACTION_CONTINUE);

	BIND_ENUM_CONSTANT(FINAL_ACTION_STORE);
	BIND_ENUM_CONSTANT(FINAL_ACTION_DISCARD);
	BIND_ENUM_CONSTANT(FINAL_ACTION_MAX);
	BIND_ENUM_CONSTANT(FINAL_ACTION_READ);
	BIND_ENUM_CONSTANT(FINAL_ACTION_CONTINUE);
#endif

	BIND_ENUM_CONSTANT(SHADER_STAGE_VERTEX);
	BIND_ENUM_CONSTANT(SHADER_STAGE_FRAGMENT);
	BIND_ENUM_CONSTANT(SHADER_STAGE_TESSELATION_CONTROL);
	BIND_ENUM_CONSTANT(SHADER_STAGE_TESSELATION_EVALUATION);
	BIND_ENUM_CONSTANT(SHADER_STAGE_COMPUTE);
	BIND_ENUM_CONSTANT(SHADER_STAGE_RAYGEN);
	BIND_ENUM_CONSTANT(SHADER_STAGE_ANY_HIT);
	BIND_ENUM_CONSTANT(SHADER_STAGE_CLOSEST_HIT);
	BIND_ENUM_CONSTANT(SHADER_STAGE_MISS);
	BIND_ENUM_CONSTANT(SHADER_STAGE_INTERSECTION);
	BIND_ENUM_CONSTANT(SHADER_STAGE_TASK);
	BIND_ENUM_CONSTANT(SHADER_STAGE_MESH);
	BIND_ENUM_CONSTANT(SHADER_STAGE_CALLABLE);
	BIND_ENUM_CONSTANT(SHADER_STAGE_MAX);
	BIND_ENUM_CONSTANT(SHADER_STAGE_VERTEX_BIT);
	BIND_ENUM_CONSTANT(SHADER_STAGE_FRAGMENT_BIT);
	BIND_ENUM_CONSTANT(SHADER_STAGE_TESSELATION_CONTROL_BIT);
	BIND_ENUM_CONSTANT(SHADER_STAGE_TESSELATION_EVALUATION_BIT);
	BIND_ENUM_CONSTANT(SHADER_STAGE_COMPUTE_BIT);
	BIND_ENUM_CONSTANT(SHADER_STAGE_RAYGEN_BIT);
	BIND_ENUM_CONSTANT(SHADER_STAGE_ANY_HIT_BIT);
	BIND_ENUM_CONSTANT(SHADER_STAGE_CLOSEST_HIT_BIT);
	BIND_ENUM_CONSTANT(SHADER_STAGE_MISS_BIT);
	BIND_ENUM_CONSTANT(SHADER_STAGE_INTERSECTION_BIT);
	BIND_ENUM_CONSTANT(SHADER_STAGE_TASK_BIT);
	BIND_ENUM_CONSTANT(SHADER_STAGE_MESH_BIT);
	BIND_ENUM_CONSTANT(SHADER_STAGE_CALLABLE_BIT);

	BIND_ENUM_CONSTANT(SHADER_LANGUAGE_GLSL);
	BIND_ENUM_CONSTANT(SHADER_LANGUAGE_HLSL);

	BIND_ENUM_CONSTANT(PIPELINE_SPECIALIZATION_CONSTANT_TYPE_BOOL);
	BIND_ENUM_CONSTANT(PIPELINE_SPECIALIZATION_CONSTANT_TYPE_INT);
	BIND_ENUM_CONSTANT(PIPELINE_SPECIALIZATION_CONSTANT_TYPE_FLOAT);

	BIND_ENUM_CONSTANT(SUPPORTS_METALFX_SPATIAL);
	BIND_ENUM_CONSTANT(SUPPORTS_METALFX_TEMPORAL);
	BIND_ENUM_CONSTANT(SUPPORTS_BUFFER_DEVICE_ADDRESS);
	BIND_ENUM_CONSTANT(SUPPORTS_IMAGE_ATOMIC_32_BIT);
	BIND_ENUM_CONSTANT(SUPPORTS_RAY_QUERY);
	BIND_ENUM_CONSTANT(SUPPORTS_RAYTRACING_PIPELINE);
	BIND_ENUM_CONSTANT(SUPPORTS_HDR_OUTPUT);
	BIND_ENUM_CONSTANT(SUPPORTS_SHADER_DEVICE_CLOCK);
	BIND_ENUM_CONSTANT(SUPPORTS_RAYTRACING_INVOCATION_REORDER);
	BIND_ENUM_CONSTANT(SUPPORTS_RAYTRACING_LINEAR_SWEPT_SPHERES);
	BIND_ENUM_CONSTANT(SUPPORTS_COMPUTE_SHADER_DERIVATIVES);
	BIND_ENUM_CONSTANT(SUPPORTS_RAYTRACING_INVOCATION_REORDER_NV);
	BIND_ENUM_CONSTANT(SUPPORTS_VERTEX_PIPELINE_STORES);
	BIND_ENUM_CONSTANT(SUPPORTS_STORAGE_IMAGE_WITHOUT_FORMAT);
	BIND_ENUM_CONSTANT(SUPPORTS_FRAGMENT_PIPELINE_STORES);
	BIND_ENUM_CONSTANT(SUPPORTS_PARTIAL_DEPTH_COPIES);

	BIND_ENUM_CONSTANT(LIMIT_MAX_BOUND_UNIFORM_SETS);
	BIND_ENUM_CONSTANT(LIMIT_MAX_FRAMEBUFFER_COLOR_ATTACHMENTS);
	BIND_ENUM_CONSTANT(LIMIT_MAX_TEXTURES_PER_UNIFORM_SET);
	BIND_ENUM_CONSTANT(LIMIT_MAX_SAMPLERS_PER_UNIFORM_SET);
	BIND_ENUM_CONSTANT(LIMIT_MAX_STORAGE_BUFFERS_PER_UNIFORM_SET);
	BIND_ENUM_CONSTANT(LIMIT_MAX_STORAGE_IMAGES_PER_UNIFORM_SET);
	BIND_ENUM_CONSTANT(LIMIT_MAX_UNIFORM_BUFFERS_PER_UNIFORM_SET);
	BIND_ENUM_CONSTANT(LIMIT_MAX_DRAW_INDEXED_INDEX);
	BIND_ENUM_CONSTANT(LIMIT_MAX_FRAMEBUFFER_HEIGHT);
	BIND_ENUM_CONSTANT(LIMIT_MAX_FRAMEBUFFER_WIDTH);
	BIND_ENUM_CONSTANT(LIMIT_MAX_TEXTURE_ARRAY_LAYERS);
	BIND_ENUM_CONSTANT(LIMIT_MAX_TEXTURE_SIZE_1D);
	BIND_ENUM_CONSTANT(LIMIT_MAX_TEXTURE_SIZE_2D);
	BIND_ENUM_CONSTANT(LIMIT_MAX_TEXTURE_SIZE_3D);
	BIND_ENUM_CONSTANT(LIMIT_MAX_TEXTURE_SIZE_CUBE);
	BIND_ENUM_CONSTANT(LIMIT_MAX_TEXTURES_PER_SHADER_STAGE);
	BIND_ENUM_CONSTANT(LIMIT_MAX_SAMPLERS_PER_SHADER_STAGE);
	BIND_ENUM_CONSTANT(LIMIT_MAX_STORAGE_BUFFERS_PER_SHADER_STAGE);
	BIND_ENUM_CONSTANT(LIMIT_MAX_STORAGE_IMAGES_PER_SHADER_STAGE);
	BIND_ENUM_CONSTANT(LIMIT_MAX_UNIFORM_BUFFERS_PER_SHADER_STAGE);
	BIND_ENUM_CONSTANT(LIMIT_MAX_PUSH_CONSTANT_SIZE);
	BIND_ENUM_CONSTANT(LIMIT_MAX_UNIFORM_BUFFER_SIZE);
	BIND_ENUM_CONSTANT(LIMIT_MAX_VERTEX_INPUT_ATTRIBUTE_OFFSET);
	BIND_ENUM_CONSTANT(LIMIT_MAX_VERTEX_INPUT_ATTRIBUTES);
	BIND_ENUM_CONSTANT(LIMIT_MAX_VERTEX_INPUT_BINDINGS);
	BIND_ENUM_CONSTANT(LIMIT_MAX_VERTEX_INPUT_BINDING_STRIDE);
	BIND_ENUM_CONSTANT(LIMIT_MIN_UNIFORM_BUFFER_OFFSET_ALIGNMENT);
	BIND_ENUM_CONSTANT(LIMIT_MAX_COMPUTE_SHARED_MEMORY_SIZE);
	BIND_ENUM_CONSTANT(LIMIT_MAX_COMPUTE_WORKGROUP_COUNT_X);
	BIND_ENUM_CONSTANT(LIMIT_MAX_COMPUTE_WORKGROUP_COUNT_Y);
	BIND_ENUM_CONSTANT(LIMIT_MAX_COMPUTE_WORKGROUP_COUNT_Z);
	BIND_ENUM_CONSTANT(LIMIT_MAX_COMPUTE_WORKGROUP_INVOCATIONS);
	BIND_ENUM_CONSTANT(LIMIT_MAX_COMPUTE_WORKGROUP_SIZE_X);
	BIND_ENUM_CONSTANT(LIMIT_MAX_COMPUTE_WORKGROUP_SIZE_Y);
	BIND_ENUM_CONSTANT(LIMIT_MAX_COMPUTE_WORKGROUP_SIZE_Z);
	BIND_ENUM_CONSTANT(LIMIT_MAX_VIEWPORT_DIMENSIONS_X);
	BIND_ENUM_CONSTANT(LIMIT_MAX_VIEWPORT_DIMENSIONS_Y);
	BIND_ENUM_CONSTANT(LIMIT_METALFX_TEMPORAL_SCALER_MIN_SCALE);
	BIND_ENUM_CONSTANT(LIMIT_METALFX_TEMPORAL_SCALER_MAX_SCALE);

	BIND_ENUM_CONSTANT(MEMORY_TEXTURES);
	BIND_ENUM_CONSTANT(MEMORY_BUFFERS);
	BIND_ENUM_CONSTANT(MEMORY_TOTAL);
	BIND_ENUM_CONSTANT(MEMORY_ACCELERATION_STRUCTURES);

	BIND_CONSTANT(INVALID_ID);
	BIND_CONSTANT(INVALID_FORMAT_ID);

	BIND_ENUM_CONSTANT(NONE);
	BIND_ENUM_CONSTANT(REFLECTION_PROBES);
	BIND_ENUM_CONSTANT(SKY_PASS);
	BIND_ENUM_CONSTANT(LIGHTMAPPER_PASS);
	BIND_ENUM_CONSTANT(SHADOW_PASS_DIRECTIONAL);
	BIND_ENUM_CONSTANT(SHADOW_PASS_CUBE);
	BIND_ENUM_CONSTANT(OPAQUE_PASS);
	BIND_ENUM_CONSTANT(ALPHA_PASS);
	BIND_ENUM_CONSTANT(TRANSPARENT_PASS);
	BIND_ENUM_CONSTANT(POST_PROCESSING_PASS);
	BIND_ENUM_CONSTANT(BLIT_PASS);
	BIND_ENUM_CONSTANT(UI_PASS);
	BIND_ENUM_CONSTANT(DEBUG_PASS);

	BIND_BITFIELD_FLAG(DRAW_DEFAULT_ALL);
	BIND_BITFIELD_FLAG(DRAW_CLEAR_COLOR_0);
	BIND_BITFIELD_FLAG(DRAW_CLEAR_COLOR_1);
	BIND_BITFIELD_FLAG(DRAW_CLEAR_COLOR_2);
	BIND_BITFIELD_FLAG(DRAW_CLEAR_COLOR_3);
	BIND_BITFIELD_FLAG(DRAW_CLEAR_COLOR_4);
	BIND_BITFIELD_FLAG(DRAW_CLEAR_COLOR_5);
	BIND_BITFIELD_FLAG(DRAW_CLEAR_COLOR_6);
	BIND_BITFIELD_FLAG(DRAW_CLEAR_COLOR_7);
	BIND_BITFIELD_FLAG(DRAW_CLEAR_COLOR_MASK);
	BIND_BITFIELD_FLAG(DRAW_CLEAR_COLOR_ALL);
	BIND_BITFIELD_FLAG(DRAW_IGNORE_COLOR_0);
	BIND_BITFIELD_FLAG(DRAW_IGNORE_COLOR_1);
	BIND_BITFIELD_FLAG(DRAW_IGNORE_COLOR_2);
	BIND_BITFIELD_FLAG(DRAW_IGNORE_COLOR_3);
	BIND_BITFIELD_FLAG(DRAW_IGNORE_COLOR_4);
	BIND_BITFIELD_FLAG(DRAW_IGNORE_COLOR_5);
	BIND_BITFIELD_FLAG(DRAW_IGNORE_COLOR_6);
	BIND_BITFIELD_FLAG(DRAW_IGNORE_COLOR_7);
	BIND_BITFIELD_FLAG(DRAW_IGNORE_COLOR_MASK);
	BIND_BITFIELD_FLAG(DRAW_IGNORE_COLOR_ALL);
	BIND_BITFIELD_FLAG(DRAW_CLEAR_DEPTH);
	BIND_BITFIELD_FLAG(DRAW_IGNORE_DEPTH);
	BIND_BITFIELD_FLAG(DRAW_CLEAR_STENCIL);
	BIND_BITFIELD_FLAG(DRAW_IGNORE_STENCIL);
	BIND_BITFIELD_FLAG(DRAW_CLEAR_ALL);
	BIND_BITFIELD_FLAG(DRAW_IGNORE_ALL);
}

void RenderingDevice::make_current() {
	render_thread_id = Thread::get_caller_id();
}

RenderingDevice::~RenderingDevice() {
	finalize();

	if (singleton == this) {
		singleton = nullptr;
	}
}

RenderingDevice::RenderingDevice() {
	if (singleton == nullptr) {
		singleton = this;
	}

	render_thread_id = Thread::get_caller_id();
}

/*****************/
/**** BINDERS ****/
/*****************/

RID RenderingDevice::_texture_create(const Ref<RDTextureFormat> &p_format, const Ref<RDTextureView> &p_view, const TypedArray<PackedByteArray> &p_data) {
	ERR_FAIL_COND_V(p_format.is_null(), RID());
	ERR_FAIL_COND_V(p_view.is_null(), RID());
	Vector<Vector<uint8_t>> data;
	for (int i = 0; i < p_data.size(); i++) {
		Vector<uint8_t> byte_slice = p_data[i];
		ERR_FAIL_COND_V(byte_slice.is_empty(), RID());
		data.push_back(byte_slice);
	}
	return texture_create(p_format->base, p_view->base, data);
}

RID RenderingDevice::_texture_create_shared(const Ref<RDTextureView> &p_view, RID p_with_texture) {
	ERR_FAIL_COND_V(p_view.is_null(), RID());

	return texture_create_shared(p_view->base, p_with_texture);
}

RID RenderingDevice::_texture_create_shared_from_slice(const Ref<RDTextureView> &p_view, RID p_with_texture, uint32_t p_layer, uint32_t p_mipmap, uint32_t p_mipmaps, TextureSliceType p_slice_type) {
	ERR_FAIL_COND_V(p_view.is_null(), RID());

	return texture_create_shared_from_slice(p_view->base, p_with_texture, p_layer, p_mipmap, p_mipmaps, p_slice_type);
}

Ref<RDTextureFormat> RenderingDevice::_texture_get_format(RID p_rd_texture) {
	Ref<RDTextureFormat> rtf;
	rtf.instantiate();
	rtf->base = texture_get_format(p_rd_texture);

	return rtf;
}

RenderingDevice::FramebufferFormatID RenderingDevice::_framebuffer_format_create(const TypedArray<RDAttachmentFormat> &p_attachments, uint32_t p_view_count) {
	Vector<AttachmentFormat> attachments;
	attachments.resize(p_attachments.size());

	for (int i = 0; i < p_attachments.size(); i++) {
		Ref<RDAttachmentFormat> af = p_attachments[i];
		ERR_FAIL_COND_V(af.is_null(), INVALID_FORMAT_ID);
		attachments.write[i] = af->base;
	}
	return framebuffer_format_create(attachments, p_view_count);
}

RenderingDevice::FramebufferFormatID RenderingDevice::_framebuffer_format_create_multipass(const TypedArray<RDAttachmentFormat> &p_attachments, const TypedArray<RDFramebufferPass> &p_passes, uint32_t p_view_count) {
	Vector<AttachmentFormat> attachments;
	attachments.resize(p_attachments.size());

	for (int i = 0; i < p_attachments.size(); i++) {
		Ref<RDAttachmentFormat> af = p_attachments[i];
		ERR_FAIL_COND_V(af.is_null(), INVALID_FORMAT_ID);
		attachments.write[i] = af->base;
	}

	Vector<FramebufferPass> passes;
	for (int i = 0; i < p_passes.size(); i++) {
		Ref<RDFramebufferPass> pass = p_passes[i];
		ERR_CONTINUE(pass.is_null());
		passes.push_back(pass->base);
	}

	return framebuffer_format_create_multipass(attachments, passes, p_view_count);
}

RID RenderingDevice::_framebuffer_create(const TypedArray<RID> &p_textures, FramebufferFormatID p_format_check, uint32_t p_view_count) {
	Vector<RID> textures = Variant(p_textures);
	return framebuffer_create(textures, p_format_check, p_view_count);
}

RID RenderingDevice::_framebuffer_create_multipass(const TypedArray<RID> &p_textures, const TypedArray<RDFramebufferPass> &p_passes, FramebufferFormatID p_format_check, uint32_t p_view_count) {
	Vector<RID> textures = Variant(p_textures);
	Vector<FramebufferPass> passes;
	for (int i = 0; i < p_passes.size(); i++) {
		Ref<RDFramebufferPass> pass = p_passes[i];
		ERR_CONTINUE(pass.is_null());
		passes.push_back(pass->base);
	}
	return framebuffer_create_multipass(textures, passes, p_format_check, p_view_count);
}

RID RenderingDevice::_sampler_create(const Ref<RDSamplerState> &p_state) {
	ERR_FAIL_COND_V(p_state.is_null(), RID());

	return sampler_create(p_state->base);
}

RenderingDevice::VertexFormatID RenderingDevice::_vertex_format_create(const TypedArray<RDVertexAttribute> &p_vertex_formats) {
	Vector<VertexAttribute> descriptions;
	descriptions.resize(p_vertex_formats.size());

	for (int i = 0; i < p_vertex_formats.size(); i++) {
		Ref<RDVertexAttribute> af = p_vertex_formats[i];
		ERR_FAIL_COND_V(af.is_null(), INVALID_FORMAT_ID);
		descriptions.write[i] = af->base;
	}
	return vertex_format_create(descriptions);
}

RID RenderingDevice::_vertex_array_create(uint32_t p_vertex_count, VertexFormatID p_vertex_format, const TypedArray<RID> &p_src_buffers, const Vector<int64_t> &p_offsets) {
	Vector<RID> buffers = Variant(p_src_buffers);

	Vector<uint64_t> offsets;
	offsets.resize(p_offsets.size());
	for (int i = 0; i < p_offsets.size(); i++) {
		offsets.write[i] = p_offsets[i];
	}

	return vertex_array_create(p_vertex_count, p_vertex_format, buffers, offsets);
}

void RenderingDevice::_draw_list_bind_vertex_buffers_format(DrawListID p_list, VertexFormatID p_vertex_format, uint32_t p_vertex_count, const TypedArray<RID> &p_vertex_buffers, const Vector<int64_t> &p_offsets) {
	Vector<RID> buffers = Variant(p_vertex_buffers);

	Vector<uint64_t> offsets;
	offsets.resize(p_offsets.size());
	for (int i = 0; i < p_offsets.size(); i++) {
		offsets.write[i] = p_offsets[i];
	}

	draw_list_bind_vertex_buffers_format(p_list, p_vertex_format, p_vertex_count, buffers, offsets);
}

Ref<RDShaderSPIRV> RenderingDevice::_shader_compile_spirv_from_source(const Ref<RDShaderSource> &p_source, bool p_allow_cache) {
	ERR_FAIL_COND_V(p_source.is_null(), Ref<RDShaderSPIRV>());

	Ref<RDShaderSPIRV> bytecode;
	bytecode.instantiate();
	for (int i = 0; i < RD::SHADER_STAGE_MAX; i++) {
		String error;

		ShaderStage stage = ShaderStage(i);
		String source = p_source->get_stage_source(stage);

		if (!source.is_empty()) {
			Vector<uint8_t> spirv = shader_compile_spirv_from_source(stage, source, p_source->get_language(), &error, p_allow_cache);
			bytecode->set_stage_bytecode(stage, spirv);
			bytecode->set_stage_compile_error(stage, error);
		}
	}
	return bytecode;
}

Vector<uint8_t> RenderingDevice::_shader_compile_binary_from_spirv(const Ref<RDShaderSPIRV> &p_spirv, const String &p_shader_name) {
	ERR_FAIL_COND_V(p_spirv.is_null(), Vector<uint8_t>());

	Vector<ShaderStageSPIRVData> stage_data;
	for (int i = 0; i < RD::SHADER_STAGE_MAX; i++) {
		ShaderStage stage = ShaderStage(i);
		ShaderStageSPIRVData sd;
		sd.shader_stage = stage;
		String error = p_spirv->get_stage_compile_error(stage);
		ERR_FAIL_COND_V_MSG(!error.is_empty(), Vector<uint8_t>(), "Can't create a shader from an errored bytecode. Check errors in source bytecode.");
		sd.spirv = p_spirv->get_stage_bytecode(stage);
		if (sd.spirv.is_empty()) {
			continue;
		}
		stage_data.push_back(sd);
	}

	return shader_compile_binary_from_spirv(stage_data, p_shader_name);
}

RID RenderingDevice::_shader_create_from_spirv(const Ref<RDShaderSPIRV> &p_spirv, const String &p_shader_name) {
	ERR_FAIL_COND_V(p_spirv.is_null(), RID());

	Vector<ShaderStageSPIRVData> stage_data;
	for (int i = 0; i < RD::SHADER_STAGE_MAX; i++) {
		ShaderStage stage = ShaderStage(i);
		ShaderStageSPIRVData sd;
		sd.shader_stage = stage;
		String error = p_spirv->get_stage_compile_error(stage);
		ERR_FAIL_COND_V_MSG(!error.is_empty(), RID(), "Can't create a shader from an errored bytecode. Check errors in source bytecode.");
		sd.spirv = p_spirv->get_stage_bytecode(stage);
		if (sd.spirv.is_empty()) {
			continue;
		}
		stage_data.push_back(sd);
	}
	return shader_create_from_spirv(stage_data);
}

RID RenderingDevice::_uniform_set_create(const TypedArray<RDUniform> &p_uniforms, RID p_shader, uint32_t p_shader_set) {
	LocalVector<Uniform> uniforms;
	uniforms.resize(p_uniforms.size());
	for (int i = 0; i < p_uniforms.size(); i++) {
		Ref<RDUniform> uniform = p_uniforms[i];
		ERR_FAIL_COND_V(uniform.is_null(), RID());
		uniforms[i] = uniform->base;
	}
	return uniform_set_create(uniforms, p_shader, p_shader_set);
}

Error RenderingDevice::_buffer_update_bind(RID p_buffer, uint32_t p_offset, uint32_t p_size, const Vector<uint8_t> &p_data) {
	return buffer_update(p_buffer, p_offset, p_size, p_data.ptr());
}

RID RenderingDevice::_blas_create(const TypedArray<RDAccelerationStructureGeometry> &p_geometries, BitField<AccelerationStructureFlagBits> p_flags) {
	thread_local LocalVector<AccelerationStructureGeometry> geometries;
	geometries.resize(p_geometries.size());

	for (int i = 0; i < p_geometries.size(); i++) {
		Ref<RDAccelerationStructureGeometry> geometry = p_geometries[i];
		ERR_FAIL_COND_V(geometry.is_null(), RID());
		geometries[i] = geometry->base;
	}

	return blas_create(geometries, p_flags);
}

Error RenderingDevice::_tlas_build(RID p_tlas, const TypedArray<RDAccelerationStructureInstance> &p_instances) {
	thread_local LocalVector<AccelerationStructureInstance> instances;
	instances.resize(p_instances.size());

	for (int i = 0; i < p_instances.size(); i++) {
		Ref<RDAccelerationStructureInstance> instance = p_instances[i];
		ERR_FAIL_COND_V(instance.is_null(), ERR_INVALID_PARAMETER);
		instances[i] = instance->base;
	}

	return tlas_build(p_tlas, instances);
}

Error RenderingDevice::_hit_sbt_range_update(RID p_hit_sbt, HitShaderBindingTableRange p_range, uint32_t p_offset, const Vector<int32_t> &p_hit_group_indices) {
	return hit_sbt_range_update(p_hit_sbt, p_range, p_offset, Span<int32_t>(p_hit_group_indices).reinterpret<uint32_t>());
}

static Vector<RenderingDevice::PipelineSpecializationConstant> _get_spec_constants(const TypedArray<RDPipelineSpecializationConstant> &p_constants) {
	Vector<RenderingDevice::PipelineSpecializationConstant> ret;
	ret.resize(p_constants.size());
	for (int i = 0; i < p_constants.size(); i++) {
		Ref<RDPipelineSpecializationConstant> c = p_constants[i];
		ERR_CONTINUE(c.is_null());
		RenderingDevice::PipelineSpecializationConstant &sc = ret.write[i];
		Variant value = c->get_value();
		switch (value.get_type()) {
			case Variant::BOOL: {
				sc.type = RD::PIPELINE_SPECIALIZATION_CONSTANT_TYPE_BOOL;
				sc.bool_value = value;
			} break;
			case Variant::INT: {
				sc.type = RD::PIPELINE_SPECIALIZATION_CONSTANT_TYPE_INT;
				sc.int_value = value;
			} break;
			case Variant::FLOAT: {
				sc.type = RD::PIPELINE_SPECIALIZATION_CONSTANT_TYPE_FLOAT;
				sc.float_value = value;
			} break;
			default: {
			}
		}

		sc.constant_id = c->get_constant_id();
	}
	return ret;
}

RID RenderingDevice::_render_pipeline_create(RID p_shader, FramebufferFormatID p_framebuffer_format, VertexFormatID p_vertex_format, RenderPrimitive p_render_primitive, const Ref<RDPipelineRasterizationState> &p_rasterization_state, const Ref<RDPipelineMultisampleState> &p_multisample_state, const Ref<RDPipelineDepthStencilState> &p_depth_stencil_state, const Ref<RDPipelineColorBlendState> &p_blend_state, BitField<PipelineDynamicStateFlags> p_dynamic_state_flags, uint32_t p_for_render_pass, const TypedArray<RDPipelineSpecializationConstant> &p_specialization_constants) {
	PipelineRasterizationState rasterization_state;
	if (p_rasterization_state.is_valid()) {
		rasterization_state = p_rasterization_state->base;
	}

	PipelineMultisampleState multisample_state;
	if (p_multisample_state.is_valid()) {
		multisample_state = p_multisample_state->base;
		for (int i = 0; i < p_multisample_state->sample_masks.size(); i++) {
			int64_t mask = p_multisample_state->sample_masks[i];
			multisample_state.sample_mask.push_back(mask);
		}
	}

	PipelineDepthStencilState depth_stencil_state;
	if (p_depth_stencil_state.is_valid()) {
		depth_stencil_state = p_depth_stencil_state->base;
	}

	PipelineColorBlendState color_blend_state;
	if (p_blend_state.is_valid()) {
		color_blend_state = p_blend_state->base;
		for (int i = 0; i < p_blend_state->attachments.size(); i++) {
			Ref<RDPipelineColorBlendStateAttachment> attachment = p_blend_state->attachments[i];
			if (attachment.is_valid()) {
				color_blend_state.attachments.push_back(attachment->base);
			}
		}
	}

	return render_pipeline_create(p_shader, p_framebuffer_format, p_vertex_format, p_render_primitive, rasterization_state, multisample_state, depth_stencil_state, color_blend_state, p_dynamic_state_flags, p_for_render_pass, _get_spec_constants(p_specialization_constants));
}

RID RenderingDevice::_compute_pipeline_create(RID p_shader, const TypedArray<RDPipelineSpecializationConstant> &p_specialization_constants = TypedArray<RDPipelineSpecializationConstant>()) {
	return compute_pipeline_create(p_shader, _get_spec_constants(p_specialization_constants));
}

RID RenderingDevice::_raytracing_pipeline_create(const TypedArray<RDPipelineShader> &p_raygen_shaders, const TypedArray<RDPipelineShader> &p_miss_shaders, const TypedArray<RDHitGroup> &p_hit_groups, uint32_t p_max_trace_recursion_depth) {
	thread_local LocalVector<PipelineShader> raygen_and_miss_shaders;
	thread_local LocalVector<HitGroup> hit_groups;
	raygen_and_miss_shaders.clear();
	hit_groups.clear();

	auto _get_shader = [&](const RDPipelineShader *p_shader) -> PipelineShader {
		PipelineShader shader = p_shader->base;
		shader.specialization_constants = _get_spec_constants(p_shader->specialization_constants);
		return shader;
	};

	for (int i = 0; i < p_raygen_shaders.size(); i++) {
		Ref<RDPipelineShader> raygen_shader = p_raygen_shaders[i];
		ERR_FAIL_COND_V(raygen_shader.is_null(), RID());

		raygen_and_miss_shaders.push_back(_get_shader(*raygen_shader));
	}

	for (int i = 0; i < p_miss_shaders.size(); i++) {
		Ref<RDPipelineShader> miss_shader = p_miss_shaders[i];
		ERR_FAIL_COND_V(miss_shader.is_null(), RID());

		raygen_and_miss_shaders.push_back(_get_shader(*miss_shader));
	}

	for (int i = 0; i < p_hit_groups.size(); i++) {
		Ref<RDHitGroup> rd_hit_group = p_hit_groups[i];
		ERR_FAIL_COND_V(rd_hit_group.is_null(), RID());

		HitGroup hit_group;
		if (rd_hit_group->closest_hit_shader.is_valid()) {
			hit_group.closest_hit_shader = _get_shader(*rd_hit_group->closest_hit_shader);
		}
		if (rd_hit_group->any_hit_shader.is_valid()) {
			hit_group.any_hit_shader = _get_shader(*rd_hit_group->any_hit_shader);
		}
		if (rd_hit_group->intersection_shader.is_valid()) {
			hit_group.intersection_shader = _get_shader(*rd_hit_group->intersection_shader);
		}

		hit_groups.push_back(hit_group);
	}

	return raytracing_pipeline_create(
			Span<PipelineShader>(raygen_and_miss_shaders.ptr(), p_raygen_shaders.size()),
			Span<PipelineShader>(raygen_and_miss_shaders.ptr() + p_raygen_shaders.size(), p_miss_shaders.size()),
			hit_groups,
			p_max_trace_recursion_depth);
}

#ifndef DISABLE_DEPRECATED
Vector<int64_t> RenderingDevice::_draw_list_begin_split(RID p_framebuffer, uint32_t p_splits, InitialAction p_initial_color_action, FinalAction p_final_color_action, InitialAction p_initial_depth_action, FinalAction p_final_depth_action, const Vector<Color> &p_clear_color_values, float p_clear_depth, uint32_t p_clear_stencil, const Rect2 &p_region, const TypedArray<RID> &p_storage_textures) {
	ERR_FAIL_V_MSG(Vector<int64_t>(), "Deprecated. Split draw lists are used automatically by RenderingDevice.");
}

Vector<int64_t> RenderingDevice::_draw_list_switch_to_next_pass_split(uint32_t p_splits) {
	ERR_FAIL_V_MSG(Vector<int64_t>(), "Deprecated. Split draw lists are used automatically by RenderingDevice.");
}
#endif

void RenderingDevice::_draw_list_set_push_constant(DrawListID p_list, const Vector<uint8_t> &p_data, uint32_t p_data_size) {
	ERR_FAIL_COND(p_data_size > (uint32_t)p_data.size());
	draw_list_set_push_constant(p_list, p_data.ptr(), p_data_size);
}

void RenderingDevice::_compute_list_set_push_constant(ComputeListID p_list, const Vector<uint8_t> &p_data, uint32_t p_data_size) {
	ERR_FAIL_COND(p_data_size > (uint32_t)p_data.size());
	compute_list_set_push_constant(p_list, p_data.ptr(), p_data_size);
}

void RenderingDevice::_raytracing_list_set_push_constant(RaytracingListID p_list, const Vector<uint8_t> &p_data, uint32_t p_data_size) {
	ERR_FAIL_COND(p_data_size > (uint32_t)p_data.size());
	raytracing_list_set_push_constant(p_list, p_data.ptr(), p_data_size);
}

static_assert(ENUM_MEMBERS_EQUAL(RD::CALLBACK_RESOURCE_USAGE_NONE, RDG::RESOURCE_USAGE_NONE));
static_assert(ENUM_MEMBERS_EQUAL(RD::CALLBACK_RESOURCE_USAGE_COPY_FROM, RDG::RESOURCE_USAGE_COPY_FROM));
static_assert(ENUM_MEMBERS_EQUAL(RD::CALLBACK_RESOURCE_USAGE_COPY_TO, RDG::RESOURCE_USAGE_COPY_TO));
static_assert(ENUM_MEMBERS_EQUAL(RD::CALLBACK_RESOURCE_USAGE_RESOLVE_FROM, RDG::RESOURCE_USAGE_RESOLVE_FROM));
static_assert(ENUM_MEMBERS_EQUAL(RD::CALLBACK_RESOURCE_USAGE_RESOLVE_TO, RDG::RESOURCE_USAGE_RESOLVE_TO));
static_assert(ENUM_MEMBERS_EQUAL(RD::CALLBACK_RESOURCE_USAGE_UNIFORM_BUFFER_READ, RDG::RESOURCE_USAGE_UNIFORM_BUFFER_READ));
static_assert(ENUM_MEMBERS_EQUAL(RD::CALLBACK_RESOURCE_USAGE_INDIRECT_BUFFER_READ, RDG::RESOURCE_USAGE_INDIRECT_BUFFER_READ));
static_assert(ENUM_MEMBERS_EQUAL(RD::CALLBACK_RESOURCE_USAGE_TEXTURE_BUFFER_READ, RDG::RESOURCE_USAGE_TEXTURE_BUFFER_READ));
static_assert(ENUM_MEMBERS_EQUAL(RD::CALLBACK_RESOURCE_USAGE_TEXTURE_BUFFER_READ_WRITE, RDG::RESOURCE_USAGE_TEXTURE_BUFFER_READ_WRITE));
static_assert(ENUM_MEMBERS_EQUAL(RD::CALLBACK_RESOURCE_USAGE_STORAGE_BUFFER_READ, RDG::RESOURCE_USAGE_STORAGE_BUFFER_READ));
static_assert(ENUM_MEMBERS_EQUAL(RD::CALLBACK_RESOURCE_USAGE_STORAGE_BUFFER_READ_WRITE, RDG::RESOURCE_USAGE_STORAGE_BUFFER_READ_WRITE));
static_assert(ENUM_MEMBERS_EQUAL(RD::CALLBACK_RESOURCE_USAGE_VERTEX_BUFFER_READ, RDG::RESOURCE_USAGE_VERTEX_BUFFER_READ));
static_assert(ENUM_MEMBERS_EQUAL(RD::CALLBACK_RESOURCE_USAGE_INDEX_BUFFER_READ, RDG::RESOURCE_USAGE_INDEX_BUFFER_READ));
static_assert(ENUM_MEMBERS_EQUAL(RD::CALLBACK_RESOURCE_USAGE_TEXTURE_SAMPLE, RDG::RESOURCE_USAGE_TEXTURE_SAMPLE));
static_assert(ENUM_MEMBERS_EQUAL(RD::CALLBACK_RESOURCE_USAGE_STORAGE_IMAGE_READ, RDG::RESOURCE_USAGE_STORAGE_IMAGE_READ));
static_assert(ENUM_MEMBERS_EQUAL(RD::CALLBACK_RESOURCE_USAGE_STORAGE_IMAGE_READ_WRITE, RDG::RESOURCE_USAGE_STORAGE_IMAGE_READ_WRITE));
static_assert(ENUM_MEMBERS_EQUAL(RD::CALLBACK_RESOURCE_USAGE_ATTACHMENT_COLOR_READ_WRITE, RDG::RESOURCE_USAGE_ATTACHMENT_COLOR_READ_WRITE));
static_assert(ENUM_MEMBERS_EQUAL(RD::CALLBACK_RESOURCE_USAGE_ATTACHMENT_DEPTH_STENCIL_READ_WRITE, RDG::RESOURCE_USAGE_ATTACHMENT_DEPTH_STENCIL_READ_WRITE));
static_assert(ENUM_MEMBERS_EQUAL(RD::CALLBACK_RESOURCE_USAGE_GENERAL, RDG::RESOURCE_USAGE_GENERAL));
static_assert(ENUM_MEMBERS_EQUAL(RD::CALLBACK_RESOURCE_USAGE_MAX, RDG::RESOURCE_USAGE_MAX));
