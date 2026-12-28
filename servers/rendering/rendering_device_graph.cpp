/**************************************************************************/
/*  rendering_device_graph.cpp                                            */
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

#include "rendering_device_graph.h"

#include "core/config/engine.h"
#include "core/os/os.h"
#include "servers/rendering/rendering_perf_features.h"

#define PRINT_RENDER_GRAPH 0
#define FORCE_FULL_ACCESS_BITS 0
#define PRINT_RESOURCE_TRACKER_TOTAL 0
#define PRINT_COMMAND_RECORDING 0

// Prints the total number of bytes used for draw lists in a frame.
#define PRINT_DRAW_LIST_STATS 0

RenderingDeviceGraph::RenderingDeviceGraph() {
	driver_honors_barriers = false;
	driver_clears_with_copy_engine = false;
}

RenderingDeviceGraph::~RenderingDeviceGraph() {
}

String RenderingDeviceGraph::_usage_to_string(ResourceUsage p_usage) {
	switch (p_usage) {
		case RESOURCE_USAGE_NONE:
			return "None";
		case RESOURCE_USAGE_COPY_FROM:
			return "Copy From";
		case RESOURCE_USAGE_COPY_TO:
			return "Copy To";
		case RESOURCE_USAGE_RESOLVE_FROM:
			return "Resolve From";
		case RESOURCE_USAGE_RESOLVE_TO:
			return "Resolve To";
		case RESOURCE_USAGE_UNIFORM_BUFFER_READ:
			return "Uniform Buffer Read";
		case RESOURCE_USAGE_INDIRECT_BUFFER_READ:
			return "Indirect Buffer Read";
		case RESOURCE_USAGE_TEXTURE_BUFFER_READ:
			return "Texture Buffer Read";
		case RESOURCE_USAGE_TEXTURE_BUFFER_READ_WRITE:
			return "Texture Buffer Read Write";
		case RESOURCE_USAGE_STORAGE_BUFFER_READ:
			return "Storage Buffer Read";
		case RESOURCE_USAGE_STORAGE_BUFFER_READ_WRITE:
			return "Storage Buffer Read Write";
		case RESOURCE_USAGE_VERTEX_BUFFER_READ:
			return "Vertex Buffer Read";
		case RESOURCE_USAGE_INDEX_BUFFER_READ:
			return "Index Buffer Read";
		case RESOURCE_USAGE_TEXTURE_SAMPLE:
			return "Texture Sample";
		case RESOURCE_USAGE_STORAGE_IMAGE_READ:
			return "Storage Image Read";
		case RESOURCE_USAGE_STORAGE_IMAGE_READ_WRITE:
			return "Storage Image Read Write";
		case RESOURCE_USAGE_ATTACHMENT_COLOR_READ_WRITE:
			return "Attachment Color Read Write";
		case RESOURCE_USAGE_ATTACHMENT_DEPTH_STENCIL_READ_WRITE:
			return "Attachment Depth Stencil Read Write";
		case RESOURCE_USAGE_GENERAL:
			return "General";
		default:
			ERR_FAIL_V_MSG("Invalid", vformat("Invalid resource usage %d.", p_usage));
	}
}

bool RenderingDeviceGraph::join_buffer_usages(ResourceUsage p_held, ResourceUsage p_usage, ResourceUsage &r_usage, BitField<RDD::BarrierAccessBits> &r_second_access) {
	r_usage = p_held;
	if (p_held == p_usage) {
		return false;
	}
	// The write stays the tracked usage: what comes after the list has to wait for it.
	const bool take_new = _is_write_usage(p_usage) && !_is_write_usage(p_held);
	if (take_new) {
		r_usage = p_usage;
	}
	r_second_access = r_second_access | _usage_to_access_bits(take_new ? p_held : p_usage);
	return take_new;
}

void RenderingDeviceGraph::_add_list_second_usage(InstructionList &r_list, ResourceTracker *p_tracker, ResourceUsage &r_list_usage, ResourceUsage p_usage) {
	if (!p_tracker->is_buffer()) {
		// A texture has one layout during a list.
#ifdef DEV_ENABLED
		ERR_FAIL_MSG(vformat("A texture can't have more than one type of usage in the same list. Its usage is %s and the requested usage is %s.", _usage_to_string(r_list_usage), _usage_to_string(p_usage)));
#else
		return;
#endif
	}
	if (join_buffer_usages(r_list_usage, p_usage, r_list_usage, r_list.second_access)) {
		const int64_t index = r_list.command_trackers.find(p_tracker);
		ERR_FAIL_COND(index < 0);
		r_list.command_tracker_usages[index] = p_usage;
	}
}

void RenderingDeviceGraph::_add_list_second_access(const InstructionList &p_list, RecordedCommand *r_command) {
	if (p_list.second_access.is_empty()) {
		return;
	}
	// The write may lie behind a barrier that made it visible to the tracked usage only, so it is named again.
	r_command->memory_barrier.src_access = r_command->memory_barrier.src_access | RDD::BARRIER_ACCESS_MEMORY_WRITE_BIT;
	r_command->memory_barrier.dst_access = r_command->memory_barrier.dst_access | p_list.second_access;
}

bool RenderingDeviceGraph::_is_write_usage(ResourceUsage p_usage) {
	switch (p_usage) {
		case RESOURCE_USAGE_COPY_FROM:
		case RESOURCE_USAGE_RESOLVE_FROM:
		case RESOURCE_USAGE_UNIFORM_BUFFER_READ:
		case RESOURCE_USAGE_INDIRECT_BUFFER_READ:
		case RESOURCE_USAGE_TEXTURE_BUFFER_READ:
		case RESOURCE_USAGE_STORAGE_BUFFER_READ:
		case RESOURCE_USAGE_VERTEX_BUFFER_READ:
		case RESOURCE_USAGE_INDEX_BUFFER_READ:
		case RESOURCE_USAGE_TEXTURE_SAMPLE:
		case RESOURCE_USAGE_STORAGE_IMAGE_READ:
		case RESOURCE_USAGE_ATTACHMENT_FRAGMENT_SHADING_RATE_READ:
		case RESOURCE_USAGE_ATTACHMENT_FRAGMENT_DENSITY_MAP_READ:
		case RESOURCE_USAGE_ACCELERATION_STRUCTURE_READ:
			return false;
		case RESOURCE_USAGE_COPY_TO:
		case RESOURCE_USAGE_RESOLVE_TO:
		case RESOURCE_USAGE_TEXTURE_BUFFER_READ_WRITE:
		case RESOURCE_USAGE_STORAGE_BUFFER_READ_WRITE:
		case RESOURCE_USAGE_STORAGE_IMAGE_READ_WRITE:
		case RESOURCE_USAGE_ATTACHMENT_COLOR_READ_WRITE:
		case RESOURCE_USAGE_ATTACHMENT_DEPTH_STENCIL_READ_WRITE:
		case RESOURCE_USAGE_GENERAL:
		case RESOURCE_USAGE_ACCELERATION_STRUCTURE_READ_WRITE:
			return true;
		default:
			DEV_ASSERT(false && "Invalid resource tracker usage.");
			return false;
	}
}

RDD::TextureLayout RenderingDeviceGraph::_usage_to_image_layout(ResourceUsage p_usage) {
	switch (p_usage) {
		case RESOURCE_USAGE_COPY_FROM:
			return RDD::TEXTURE_LAYOUT_COPY_SRC_OPTIMAL;
		case RESOURCE_USAGE_COPY_TO:
			return RDD::TEXTURE_LAYOUT_COPY_DST_OPTIMAL;
		case RESOURCE_USAGE_RESOLVE_FROM:
			return RDD::TEXTURE_LAYOUT_RESOLVE_SRC_OPTIMAL;
		case RESOURCE_USAGE_RESOLVE_TO:
			return RDD::TEXTURE_LAYOUT_RESOLVE_DST_OPTIMAL;
		case RESOURCE_USAGE_TEXTURE_SAMPLE:
			return RDD::TEXTURE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
		case RESOURCE_USAGE_STORAGE_IMAGE_READ:
		case RESOURCE_USAGE_STORAGE_IMAGE_READ_WRITE:
			return RDD::TEXTURE_LAYOUT_STORAGE_OPTIMAL;
		case RESOURCE_USAGE_ATTACHMENT_COLOR_READ_WRITE:
			return RDD::TEXTURE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
		case RESOURCE_USAGE_ATTACHMENT_DEPTH_STENCIL_READ_WRITE:
			return RDD::TEXTURE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
		case RESOURCE_USAGE_ATTACHMENT_FRAGMENT_SHADING_RATE_READ:
			return RDD::TEXTURE_LAYOUT_FRAGMENT_SHADING_RATE_ATTACHMENT_OPTIMAL;
		case RESOURCE_USAGE_ATTACHMENT_FRAGMENT_DENSITY_MAP_READ:
			return RDD::TEXTURE_LAYOUT_FRAGMENT_DENSITY_MAP_ATTACHMENT_OPTIMAL;
		case RESOURCE_USAGE_GENERAL:
			return RDD::TEXTURE_LAYOUT_GENERAL;
		case RESOURCE_USAGE_NONE:
			return RDD::TEXTURE_LAYOUT_UNDEFINED;
		default:
			DEV_ASSERT(false && "Invalid resource tracker usage or not an image usage.");
			return RDD::TEXTURE_LAYOUT_UNDEFINED;
	}
}

RDD::BarrierAccessBits RenderingDeviceGraph::_usage_to_access_bits(ResourceUsage p_usage) {
#if FORCE_FULL_ACCESS_BITS
	return RDD::BarrierAccessBits(RDD::BARRIER_ACCESS_MEMORY_READ_BIT | RDD::BARRIER_ACCESS_MEMORY_WRITE_BIT);
#else
	switch (p_usage) {
		case RESOURCE_USAGE_NONE:
			return RDD::BarrierAccessBits(0);
		case RESOURCE_USAGE_COPY_FROM:
			return RDD::BARRIER_ACCESS_COPY_READ_BIT;
		case RESOURCE_USAGE_COPY_TO:
			return RDD::BARRIER_ACCESS_COPY_WRITE_BIT;
		case RESOURCE_USAGE_RESOLVE_FROM:
			return RDD::BARRIER_ACCESS_RESOLVE_READ_BIT;
		case RESOURCE_USAGE_RESOLVE_TO:
			return RDD::BARRIER_ACCESS_RESOLVE_WRITE_BIT;
		case RESOURCE_USAGE_UNIFORM_BUFFER_READ:
			return RDD::BARRIER_ACCESS_UNIFORM_READ_BIT;
		case RESOURCE_USAGE_INDIRECT_BUFFER_READ:
			return RDD::BARRIER_ACCESS_INDIRECT_COMMAND_READ_BIT;
		case RESOURCE_USAGE_ACCELERATION_STRUCTURE_READ:
			return RDD::BARRIER_ACCESS_ACCELERATION_STRUCTURE_READ_BIT;
		case RESOURCE_USAGE_STORAGE_BUFFER_READ:
		case RESOURCE_USAGE_STORAGE_IMAGE_READ:
		case RESOURCE_USAGE_TEXTURE_BUFFER_READ:
		case RESOURCE_USAGE_TEXTURE_SAMPLE:
			return RDD::BARRIER_ACCESS_SHADER_READ_BIT;
		case RESOURCE_USAGE_TEXTURE_BUFFER_READ_WRITE:
		case RESOURCE_USAGE_STORAGE_BUFFER_READ_WRITE:
		case RESOURCE_USAGE_STORAGE_IMAGE_READ_WRITE:
			return RDD::BarrierAccessBits(RDD::BARRIER_ACCESS_SHADER_READ_BIT | RDD::BARRIER_ACCESS_SHADER_WRITE_BIT);
		case RESOURCE_USAGE_VERTEX_BUFFER_READ:
			return RDD::BARRIER_ACCESS_VERTEX_ATTRIBUTE_READ_BIT;
		case RESOURCE_USAGE_INDEX_BUFFER_READ:
			return RDD::BARRIER_ACCESS_INDEX_READ_BIT;
		case RESOURCE_USAGE_ATTACHMENT_COLOR_READ_WRITE:
			return RDD::BarrierAccessBits(RDD::BARRIER_ACCESS_COLOR_ATTACHMENT_READ_BIT | RDD::BARRIER_ACCESS_COLOR_ATTACHMENT_WRITE_BIT);
		case RESOURCE_USAGE_ATTACHMENT_DEPTH_STENCIL_READ_WRITE:
			return RDD::BarrierAccessBits(RDD::BARRIER_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | RDD::BARRIER_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT);
		case RESOURCE_USAGE_ATTACHMENT_FRAGMENT_SHADING_RATE_READ:
			return RDD::BARRIER_ACCESS_FRAGMENT_SHADING_RATE_ATTACHMENT_READ_BIT;
		case RESOURCE_USAGE_ATTACHMENT_FRAGMENT_DENSITY_MAP_READ:
			return RDD::BARRIER_ACCESS_FRAGMENT_DENSITY_MAP_ATTACHMENT_READ_BIT;
		case RESOURCE_USAGE_GENERAL:
			return RDD::BarrierAccessBits(RDD::BARRIER_ACCESS_MEMORY_READ_BIT | RDD::BARRIER_ACCESS_MEMORY_WRITE_BIT);
		case RESOURCE_USAGE_ACCELERATION_STRUCTURE_READ_WRITE:
			return RDD::BarrierAccessBits(RDD::BARRIER_ACCESS_ACCELERATION_STRUCTURE_READ_BIT | RDD::BARRIER_ACCESS_ACCELERATION_STRUCTURE_WRITE_BIT);
		default:
			DEV_ASSERT(false && "Invalid usage.");
			return RDD::BarrierAccessBits(0);
	}
#endif
}

bool RenderingDeviceGraph::_check_command_intersection(ResourceTracker *p_resource_tracker, int32_t p_previous_command_index, int32_t p_command_index) const {
	if (p_resource_tracker->usage != RESOURCE_USAGE_ATTACHMENT_COLOR_READ_WRITE && p_resource_tracker->usage != RESOURCE_USAGE_ATTACHMENT_DEPTH_STENCIL_READ_WRITE) {
		// We don't check possible intersections for usages that aren't consecutive color or depth writes.
		return true;
	}

	const uint32_t previous_command_data_offset = command_data_offsets[p_previous_command_index];
	const uint32_t current_command_data_offset = command_data_offsets[p_command_index];
	const RecordedDrawListCommand &previous_draw_list_command = *reinterpret_cast<const RecordedDrawListCommand *>(&command_data[previous_command_data_offset]);
	const RecordedDrawListCommand &current_draw_list_command = *reinterpret_cast<const RecordedDrawListCommand *>(&command_data[current_command_data_offset]);
	if (previous_draw_list_command.type != RecordedCommand::TYPE_DRAW_LIST || current_draw_list_command.type != RecordedCommand::TYPE_DRAW_LIST) {
		// We don't check possible intersections if both commands aren't draw lists.
		return true;
	}

	// We check if the region used by both draw lists have an intersection.
	return previous_draw_list_command.region.intersects(current_draw_list_command.region);
}

bool RenderingDeviceGraph::_check_command_partial_coverage(ResourceTracker *p_resource_tracker, int32_t p_command_index) const {
	if (p_resource_tracker->usage != RESOURCE_USAGE_ATTACHMENT_COLOR_READ_WRITE && p_resource_tracker->usage != RESOURCE_USAGE_ATTACHMENT_DEPTH_STENCIL_READ_WRITE) {
		// We don't check for partial coverage in usages that aren't attachment writes.
		return false;
	}

	const uint32_t command_data_offset = command_data_offsets[p_command_index];
	const RecordedDrawListCommand &draw_list_command = *reinterpret_cast<const RecordedDrawListCommand *>(&command_data[command_data_offset]);
	if (draw_list_command.type != RecordedCommand::TYPE_DRAW_LIST) {
		// We don't check for partial coverage on commands that aren't draw lists.
		return false;
	}

	Rect2i texture_region(Point2i(0, 0), p_resource_tracker->texture_size);
	return !draw_list_command.region.encloses(texture_region);
}

int32_t RenderingDeviceGraph::_add_to_command_list(int32_t p_command_index, int32_t p_list_index) {
	DEV_ASSERT(p_command_index < int32_t(command_count));
	DEV_ASSERT(p_list_index < int32_t(command_list_nodes.size()));

	int32_t next_index = int32_t(command_list_nodes.size());
	command_list_nodes.resize(next_index + 1);

	RecordedCommandListNode &new_node = command_list_nodes[next_index];
	new_node.command_index = p_command_index;
	new_node.next_list_index = p_list_index;
	return next_index;
}

void RenderingDeviceGraph::_add_adjacent_command(int32_t p_previous_command_index, int32_t p_command_index, BitField<RDD::PipelineStageBits> p_stages, BitField<RDD::PipelineStageBits> &r_previous_stages) {
	const uint32_t previous_command_data_offset = command_data_offsets[p_previous_command_index];
	RecordedCommand &previous_command = *reinterpret_cast<RecordedCommand *>(&command_data[previous_command_data_offset]);
	previous_command.adjacent_command_list_index = _add_to_command_list(p_command_index, previous_command.adjacent_command_list_index);
	previous_command.next_stages = previous_command.next_stages | p_stages;
	r_previous_stages = r_previous_stages | previous_command.self_stages;
}

void RenderingDeviceGraph::_add_adjacent_command(int32_t p_previous_command_index, int32_t p_command_index, RecordedCommand *r_command) {
	_add_adjacent_command(p_previous_command_index, p_command_index, r_command->self_stages, r_command->previous_stages);
	r_command->pre_raster_previous_stages = r_command->pre_raster_previous_stages | r_command->previous_stages;
}

BitField<RDD::PipelineStageBits> RenderingDeviceGraph::_stages_after_pre_raster(BitField<RDD::PipelineStageBits> p_stages) {
	constexpr int64_t PRE_RASTER_STAGES = RDD::PIPELINE_STAGE_DRAW_INDIRECT_BIT | RDD::PIPELINE_STAGE_VERTEX_INPUT_BIT | RDD::PIPELINE_STAGE_VERTEX_SHADER_BIT |
			RDD::PIPELINE_STAGE_TESSELLATION_CONTROL_SHADER_BIT | RDD::PIPELINE_STAGE_TESSELLATION_EVALUATION_SHADER_BIT | RDD::PIPELINE_STAGE_GEOMETRY_SHADER_BIT |
			RDD::PIPELINE_STAGE_TASK_SHADER_BIT | RDD::PIPELINE_STAGE_MESH_SHADER_BIT;
	return BitField<RDD::PipelineStageBits>(int64_t(p_stages) & ~PRE_RASTER_STAGES);
}

int32_t RenderingDeviceGraph::_add_to_slice_read_list(int32_t p_command_index, Rect2i p_subresources, int32_t p_list_index) {
	DEV_ASSERT(p_command_index < int32_t(command_count));
	DEV_ASSERT(p_list_index < int32_t(read_slice_list_nodes.size()));

	int32_t next_index = int32_t(read_slice_list_nodes.size());
	read_slice_list_nodes.resize(next_index + 1);

	RecordedSliceListNode &new_node = read_slice_list_nodes[next_index];
	new_node.command_index = p_command_index;
	new_node.next_list_index = p_list_index;
	new_node.subresources = p_subresources;
	return next_index;
}

int32_t RenderingDeviceGraph::_add_to_write_list(int32_t p_command_index, Rect2i p_subresources, int32_t p_list_index, bool p_partial_coverage) {
	DEV_ASSERT(p_command_index < int32_t(command_count));
	DEV_ASSERT(p_list_index < int32_t(write_slice_list_nodes.size()));

	int32_t next_index = int32_t(write_slice_list_nodes.size());
	write_slice_list_nodes.resize(next_index + 1);

	RecordedSliceListNode &new_node = write_slice_list_nodes[next_index];
	new_node.command_index = p_command_index;
	new_node.next_list_index = p_list_index;
	new_node.subresources = p_subresources;
	new_node.partial_coverage = p_partial_coverage;
	return next_index;
}

// Ensures all commands are 8-byte aligned.
#define GRAPH_ALIGN(x) (((x) + 7u) & 0xFFFFFFF8u)

RenderingDeviceGraph::RecordedCommand *RenderingDeviceGraph::_allocate_command(uint32_t p_command_size, int32_t &r_command_index) {
	uint32_t command_data_offset = command_data.size();
	command_data_offset = GRAPH_ALIGN(command_data_offset);
	command_data_offsets.push_back(command_data_offset);
	command_data.resize(command_data_offset + p_command_size);
	r_command_index = command_count++;
	RecordedCommand *new_command = reinterpret_cast<RecordedCommand *>(&command_data[command_data_offset]);
	*new_command = RecordedCommand();
	return new_command;
}

RenderingDeviceGraph::DrawListInstruction *RenderingDeviceGraph::_allocate_draw_list_instruction(uint32_t p_instruction_size) {
	uint32_t draw_list_data_offset = draw_instruction_list.data.size();
	draw_list_data_offset = GRAPH_ALIGN(draw_list_data_offset);
	draw_instruction_list.data.resize(draw_list_data_offset + p_instruction_size);
	return reinterpret_cast<DrawListInstruction *>(&draw_instruction_list.data[draw_list_data_offset]);
}

RenderingDeviceGraph::ComputeListInstruction *RenderingDeviceGraph::_allocate_compute_list_instruction(uint32_t p_instruction_size) {
	uint32_t compute_list_data_offset = compute_instruction_list.data.size();
	compute_list_data_offset = GRAPH_ALIGN(compute_list_data_offset);
	compute_instruction_list.data.resize(compute_list_data_offset + p_instruction_size);
	return reinterpret_cast<ComputeListInstruction *>(&compute_instruction_list.data[compute_list_data_offset]);
}

void RenderingDeviceGraph::_check_discardable_attachment_dependency(ResourceTracker *p_resource_tracker, int32_t p_previous_command_index, int32_t p_command_index) {
	if (!p_resource_tracker->is_discardable) {
		return;
	}

	// Check if the command is a a draw list that clears the attachment completely. If it is, we don't need to modify the previous draw list.
	uint32_t command_offset = command_data_offsets[p_command_index];
	RecordedDrawListCommand *draw_list_command = reinterpret_cast<RecordedDrawListCommand *>(&command_data[command_offset]);
	if (draw_list_command->type == RecordedCommand::TYPE_DRAW_LIST) {
		ResourceTracker **trackers = draw_list_command->trackers();
		for (uint32_t i = 0; i < draw_list_command->trackers_count; i++) {
			if (trackers[i] == p_resource_tracker && draw_list_command->load_ops()[i] == RDD::ATTACHMENT_LOAD_OP_CLEAR) {
				return;
			}
		}
	}

	// Check if the previous command is a draw list.
	uint32_t previous_command_offset = command_data_offsets[p_previous_command_index];
	RecordedDrawListCommand *previous_draw_list_command = reinterpret_cast<RecordedDrawListCommand *>(&command_data[previous_command_offset]);
	if (previous_draw_list_command->type != RecordedCommand::TYPE_DRAW_LIST) {
		return;
	}

	// Search for the tracker inside the draw list command and modify the store operation accordingly.
	ResourceTracker **trackers = previous_draw_list_command->trackers();
	for (uint32_t i = 0; i < previous_draw_list_command->trackers_count; i++) {
		if (trackers[i] == p_resource_tracker) {
			previous_draw_list_command->store_ops()[i] = RDD::ATTACHMENT_STORE_OP_STORE;
			return;
		}
	}
}

RenderingDeviceGraph::RaytracingListInstruction *RenderingDeviceGraph::_allocate_raytracing_list_instruction(uint32_t p_instruction_size) {
	uint32_t raytracing_list_data_offset = raytracing_instruction_list.data.size();
	raytracing_instruction_list.data.resize(raytracing_list_data_offset + p_instruction_size);
	return reinterpret_cast<RaytracingListInstruction *>(&raytracing_instruction_list.data[raytracing_list_data_offset]);
}

void RenderingDeviceGraph::_add_scope_command(int32_t p_command_index) {
	AsyncScopeCommand scope_command;
	scope_command.command_index = p_command_index;
	scope_command.group = async_scope;
	async_scope_commands.push_back(scope_command);
	if (command_scope_group.size() <= uint32_t(p_command_index)) {
		command_scope_group.resize_initialized(p_command_index + 1);
	}
	command_scope_group[p_command_index] = uint8_t(async_scope + 1);
}

void RenderingDeviceGraph::_add_command_to_graph(ResourceTracker **p_resource_trackers, ResourceUsage *p_resource_usages, uint32_t p_resource_count, int32_t p_command_index, RecordedCommand *r_command) {
	// Pass overlap (docs/ideas/pass-overlap.md): a tile GPU works on a pass's geometry while it still shades the pass before,
	// unless a barrier makes the vertex work wait too. So a draw list has two: one for what its vertex work reads, as before,
	// and one for the rest (attachments, what the fragments sample) that only the stages after it wait behind. The same goes for
	// a compute list with an indirect dispatch: that stage comes before all vertex work, so waiting there holds it back too.
	const BitField<RDD::PipelineStageBits> late_stages = _stages_after_pre_raster(r_command->self_stages);
	const bool draw_list = r_command->type == RecordedCommand::TYPE_DRAW_LIST;
	const bool compute_list = r_command->type == RecordedCommand::TYPE_COMPUTE_LIST && compute_instruction_list.second_access.is_empty();
	r_command->split_barriers = pass_overlap && (draw_list || compute_list) && !late_stages.is_empty() && int64_t(late_stages) != int64_t(r_command->self_stages);
	const bool split = r_command->split_barriers;

	// Assign the next stages derived from the stages the command requires first.
	r_command->next_stages = split ? late_stages : r_command->self_stages;
	if (split) {
		// A buffer the list reads in a second way: whether its vertex work does isn't known, so both barriers name it, the late
		// one without the accesses that only vertex work has (its stages have none of them).
		constexpr int64_t PRE_RASTER_ACCESS = RDD::BARRIER_ACCESS_INDIRECT_COMMAND_READ_BIT | RDD::BARRIER_ACCESS_INDEX_READ_BIT | RDD::BARRIER_ACCESS_VERTEX_ATTRIBUTE_READ_BIT;
		r_command->pre_raster_memory_barrier = r_command->memory_barrier;
		r_command->memory_barrier.dst_access = BitField<RDD::BarrierAccessBits>(int64_t(r_command->memory_barrier.dst_access) & ~PRE_RASTER_ACCESS);
		if (r_command->memory_barrier.dst_access.is_empty()) {
			r_command->memory_barrier = RDD::MemoryAccessBarrier();
		}
	}

	if (async_scope >= 0) {
		switch (r_command->type) {
			// What a compute queue can record (copies, fills and updates are transfer work every compute queue has).
			case RecordedCommand::TYPE_COMPUTE_LIST:
			case RecordedCommand::TYPE_TEXTURE_COPY:
			case RecordedCommand::TYPE_TEXTURE_CLEAR_COLOR:
			case RecordedCommand::TYPE_BUFFER_COPY:
			case RecordedCommand::TYPE_BUFFER_CLEAR:
			case RecordedCommand::TYPE_BUFFER_UPDATE: {
				_add_scope_command(p_command_index);
			} break;
			case RecordedCommand::TYPE_CAPTURE_TIMESTAMP: {
				// Async-aware profiling (RD_PROFILE_ASYNC): the timestamp goes on the scope's queue, between its passes.
				if (profile_async) {
					_add_scope_command(p_command_index);
				}
			} break;
			default: {
			} break;
		}
	}
	const auto scope_group_of = [&](int32_t p_index) -> int32_t {
		return uint32_t(p_index) < command_scope_group.size() ? int32_t(command_scope_group[p_index]) - 1 : -1;
	};
	if (frame_overlap) {
		// Frame overlap: what the frame's tail uses (every command recorded after the mark) and what each async group
		// uses, for the next frame's check (async-frame-overlap.md).
		const int32_t scope_group = scope_group_of(p_command_index);
		const bool async_batch = r_command->type == RecordedCommand::TYPE_ACCELERATION_STRUCTURE_BUILD_BATCH && reinterpret_cast<const RecordedAccelerationStructureBuildBatchCommand *>(r_command)->async_compute;
		const int32_t tracker_group = scope_group >= 0 ? scope_group : (async_batch ? int32_t(ASYNC_GROUP_AS_BATCH) : -1);
		const bool in_tail = frame_tail_command_index >= 0 && p_command_index >= frame_tail_command_index;
		if (previous_tail_valid) {
			// Whether a copy here could move into the next frame's prefix, beside the previous frame's tail.
			const uint32_t previous = tracker_set_current ^ 1;
			bool conflict = false;
			for (uint32_t i = 0; i < p_resource_count && !conflict; i++) {
				// (A settled read is in no set: any of the last frame's counts.)
				conflict = tail_trackers[previous].has(p_resource_trackers[i]) || (p_resource_trackers[i]->settled_read_frame >= 0 && p_resource_trackers[i]->settled_read_frame >= tracking_frame - 1);
				for (uint32_t h = 0; h < ASYNC_GROUP_MAX && !conflict; h++) {
					conflict = (previous_late_groups & (1u << h)) && group_trackers[previous][h].has(p_resource_trackers[i]);
				}
			}
			if (command_tail_conflict.size() <= uint32_t(p_command_index)) {
				command_tail_conflict.resize(p_command_index + 1);
			}
			command_tail_conflict[p_command_index] = conflict ? 1 : 0;
		}
		for (uint32_t i = 0; i < p_resource_count; i++) {
			if (tracker_group >= 0) {
				group_trackers[tracker_set_current][tracker_group].insert(p_resource_trackers[i]);
			}
			if (in_tail) {
				tail_trackers[tracker_set_current].insert(p_resource_trackers[i]);
			}
		}
	}
	// Recorded outside every scope, a timestamp or full barrier leaves the sky scope's commands out of what it waits for.
	const bool skip_sky_scoped = (sky_scope_detached || sky_band_detached) && async_scope < 0 && !command_scope_group.is_empty();
	// Both sky groups: the screen passes and the radiance map's time-sliced band (async-sky.md), which writes a
	// texture kept between frames that only the map's composition reads, through its own edge.
	const auto is_sky_group = [&](int32_t p_group) {
		return (sky_scope_detached && p_group == ASYNC_GROUP_SCOPE_SKY_SCREEN) || (sky_band_detached && p_group == ASYNC_GROUP_SCOPE);
	};
	const auto is_sky_scoped = [&](int32_t p_index) {
		return is_sky_group(scope_group_of(p_index));
	};
	const bool scoped_timestamp = profile_async && async_scope >= 0 && r_command->type == RecordedCommand::TYPE_CAPTURE_TIMESTAMP;

	if (command_label_index >= 0) {
		// If a label is active, tag the command with the label.
		r_command->label_index = command_label_index;
	}

	if (scoped_timestamp) {
		// A timestamp on a scope's queue orders only that scope's commands: those since its last timestamp before it,
		// the ones after it (below). The main queue's timestamps don't wait for it.
		const int32_t previous = scope_timestamp_index[async_scope];
		for (int64_t k = int64_t(async_scope_commands.size()) - 2; k >= 0; k--) {
			const AsyncScopeCommand &scope_command = async_scope_commands[k];
			if (scope_command.command_index <= previous) {
				break;
			}
			if (scope_command.group == async_scope) {
				_add_adjacent_command(scope_command.command_index, p_command_index, r_command);
			}
		}
		if (previous >= 0) {
			_add_adjacent_command(previous, p_command_index, r_command);
		}
		scope_timestamp_index[async_scope] = p_command_index;
	} else if (r_command->type == RecordedCommand::TYPE_CAPTURE_TIMESTAMP) {
		// All previous commands starting from the previous timestamp should be adjacent to this command. With
		// async-aware profiling, not the scopes' commands, which keep timestamps of their own.
		int32_t start_command_index = uint32_t(MAX(command_timestamp_index, 0));
		for (int32_t i = start_command_index; i < p_command_index; i++) {
			const int32_t group = scope_group_of(i);
			if ((skip_sky_scoped && is_sky_group(group)) || (profile_async && group >= 0)) {
				continue;
			}
			_add_adjacent_command(i, p_command_index, r_command);
		}

		// Make this command the new active timestamp command.
		command_timestamp_index = p_command_index;
	} else if (command_timestamp_index >= 0) {
		// Timestamp command should be adjacent to this command.
		_add_adjacent_command(command_timestamp_index, p_command_index, r_command);
	}
	if (!scoped_timestamp && async_scope >= 0 && scope_timestamp_index[async_scope] >= 0 && scope_group_of(p_command_index) == async_scope) {
		// After the scope's last timestamp on its queue.
		_add_adjacent_command(scope_timestamp_index[async_scope], p_command_index, r_command);
	}

	if (command_synchronization_pending) {
		// All previous commands should be adjacent to this command.
		int32_t start_command_index = uint32_t(MAX(command_synchronization_index, 0));
		const bool skip_sky = skip_sky_scoped && synchronization_from_full_barrier && r_command->type == RecordedCommand::TYPE_FULL_BARRIER;
		for (int32_t i = start_command_index; i < p_command_index; i++) {
			if (skip_sky && is_sky_scoped(i)) {
				continue;
			}
			_add_adjacent_command(i, p_command_index, r_command);
		}

		command_synchronization_index = p_command_index;
		command_synchronization_pending = false;
	} else if (command_synchronization_index >= 0) {
		// Synchronization command should be adjacent to this command.
		_add_adjacent_command(command_synchronization_index, p_command_index, r_command);
	}

	if (r_command->type == RecordedCommand::TYPE_COMPUTE_LIST) {
		frame_compute_list_commands.push_back(p_command_index);
	} else if (r_command->type == RecordedCommand::TYPE_RAYTRACING_LIST && !frame_compute_list_commands.is_empty()) {
		// Ray tracing shaders read memory through buffer device addresses (vertex, index and material data, and whatever
		// those point to), which the graph can't see as resource usages. Treat every compute list recorded earlier in the
		// frame as a possible writer, so a trace never starts while one of them is still running. Without this, a trace
		// could overlap compute work it had no tracked dependency on and fault on a device address.
		// The screen sky's passes, detached (pt-sky-after-trace.md), write only tracked textures: the trace runs beside them.
		for (int32_t compute_command_index : frame_compute_list_commands) {
			if (skip_sky_scoped && is_sky_scoped(compute_command_index)) {
				continue;
			}
			_add_adjacent_command(compute_command_index, p_command_index, r_command);
		}
		r_command->memory_barrier.src_access = r_command->memory_barrier.src_access | RDD::BARRIER_ACCESS_SHADER_WRITE_BIT;
		r_command->memory_barrier.dst_access = r_command->memory_barrier.dst_access | RDD::BARRIER_ACCESS_SHADER_READ_BIT;
	}

	// Whole resources come before slices, whatever order the list bound them in. When one list reads a texture and a slice
	// of it, the texture's own transition then covers the slice. The other way round, the slice's transition would look
	// like a write that the same command has to wait for.
	for (uint32_t n = 0; n < p_resource_count * 2; n++) {
		const bool slices = n >= p_resource_count;
		const uint32_t i = slices ? n - p_resource_count : n;
		ResourceTracker *resource_tracker = p_resource_trackers[i];
		DEV_ASSERT(resource_tracker != nullptr);
		if ((resource_tracker->parent != nullptr) != slices) {
			continue;
		}

		resource_tracker->reset_if_outdated(tracking_frame);

		const RDD::TextureSubresourceRange &subresources = resource_tracker->texture_subresources;
		const Rect2i resource_tracker_rect(subresources.base_mipmap, subresources.base_layer, subresources.mipmap_count, subresources.layer_count);
		Rect2i search_tracker_rect = resource_tracker_rect;

		ResourceUsage new_resource_usage = p_resource_usages[i];
		bool write_usage = _is_write_usage(new_resource_usage);
		resource_tracker->written |= write_usage;
		BitField<RDD::BarrierAccessBits> new_usage_access = _usage_to_access_bits(new_resource_usage);
		if (new_resource_usage == RESOURCE_USAGE_ATTACHMENT_DEPTH_STENCIL_READ_WRITE && (resource_tracker->texture_usage & RDD::TEXTURE_USAGE_DEPTH_RESOLVE_ATTACHMENT_BIT)) {
			// A render pass resolves depth where it writes color (Vulkan 1.3, 8.4 "Render Pass Load, Store and Resolve").
			new_usage_access = new_usage_access | RDD::BARRIER_ACCESS_COLOR_ATTACHMENT_READ_BIT | RDD::BARRIER_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
		}
		bool is_resource_a_slice = resource_tracker->parent != nullptr;

		ResourceTracker *root_tracker = is_resource_a_slice ? resource_tracker->parent : resource_tracker;
		const bool pre_raster = split && (draw_list ? root_tracker->pre_raster : new_resource_usage == RESOURCE_USAGE_INDIRECT_BUFFER_READ);
		BitField<RDD::PipelineStageBits> &previous_stages = pre_raster ? r_command->pre_raster_previous_stages : r_command->previous_stages;
		RDD::MemoryAccessBarrier &memory_barrier = pre_raster ? r_command->pre_raster_memory_barrier : r_command->memory_barrier;
		const BitField<RDD::PipelineStageBits> waiting_stages = split && !pre_raster ? late_stages : r_command->self_stages;
		bool group_barrier = false;
		const int32_t barrier_count_before = r_command->normalization_barrier_count + r_command->transition_barrier_count + r_command->buffer_barrier_count + r_command->acceleration_structure_barrier_count;
		if (is_resource_a_slice) {
			// This resource depends on a parent resource.
			resource_tracker->parent->reset_if_outdated(tracking_frame);

			if (resource_tracker->texture_slice_command_index != p_command_index) {
				// Indicate this slice has been used by this command.
				resource_tracker->texture_slice_command_index = p_command_index;
			}

			// A texture cleared or copied to whole, then used by slices alone, must not keep its copy layout: every slice would
			// return to it, and wait on that copy, in every frame.
			const bool parent_only_copied_to = resource_tracker->parent->usage == RESOURCE_USAGE_COPY_TO && new_resource_usage != RESOURCE_USAGE_COPY_TO && resource_tracker->parent->dirty_shared_list == nullptr;
			if (resource_tracker->parent->usage == RESOURCE_USAGE_NONE || parent_only_copied_to) {
				if (resource_tracker->parent->texture_driver_id.id != 0) {
					// If the resource is a texture, we transition it entirely to the layout determined by the first slice that uses it.
					_add_texture_barrier_to_command(resource_tracker->parent->texture_driver_id, resource_tracker->parent->usage_access, new_usage_access, resource_tracker->parent->usage, new_resource_usage, resource_tracker->parent->texture_subresources, pre_raster, command_normalization_barriers, r_command->normalization_barrier_index, r_command->normalization_barrier_count);
				}

				// If the parent hasn't been used yet, we assign the usage of the slice to the entire resource.
				resource_tracker->parent->usage = new_resource_usage;
				resource_tracker->parent->usage_access.clear(); // The copy was waited for above.

				// Also assign the usage to the slice and consider it a write operation. Consider the parent's current usage access as its own.
				resource_tracker->usage = new_resource_usage;
				resource_tracker->usage_access = resource_tracker->parent->usage_access;
				write_usage = true;

				// Indicate the area that should be tracked is the entire resource.
				const RDD::TextureSubresourceRange &parent_subresources = resource_tracker->parent->texture_subresources;
				search_tracker_rect = Rect2i(parent_subresources.base_mipmap, parent_subresources.base_layer, parent_subresources.mipmap_count, parent_subresources.layer_count);
			} else if (resource_tracker->in_parent_dirty_list) {
				if (resource_tracker->parent->usage == new_resource_usage) {
					// The slice will be transitioned to the resource of the parent and can be deleted from the dirty list.
					ResourceTracker *previous_tracker = nullptr;
					ResourceTracker *current_tracker = resource_tracker->parent->dirty_shared_list;
					bool initialized_dirty_rect = false;
					while (current_tracker != nullptr) {
						current_tracker->reset_if_outdated(tracking_frame);

						if (current_tracker == resource_tracker) {
							current_tracker->in_parent_dirty_list = false;

							if (previous_tracker != nullptr) {
								previous_tracker->next_shared = current_tracker->next_shared;
							} else {
								resource_tracker->parent->dirty_shared_list = current_tracker->next_shared;
							}

							current_tracker = current_tracker->next_shared;
						} else {
							if (initialized_dirty_rect) {
								resource_tracker->parent->texture_slice_or_dirty_rect = resource_tracker->parent->texture_slice_or_dirty_rect.merge(current_tracker->texture_slice_or_dirty_rect);
							} else {
								resource_tracker->parent->texture_slice_or_dirty_rect = current_tracker->texture_slice_or_dirty_rect;
								initialized_dirty_rect = true;
							}

							previous_tracker = current_tracker;
							current_tracker = current_tracker->next_shared;
						}
					}
				}
			} else {
				if (resource_tracker->parent->dirty_shared_list != nullptr && resource_tracker->parent->texture_slice_or_dirty_rect.intersects(resource_tracker->texture_slice_or_dirty_rect)) {
					// There's an intersection with the current dirty area of the parent and the slice. We must verify if the intersection is against a slice
					// that was used in this command or not. Any slice we can find that wasn't used by this command must be reverted to the layout of the parent.
					ResourceTracker *previous_tracker = nullptr;
					ResourceTracker *current_tracker = resource_tracker->parent->dirty_shared_list;
					bool initialized_dirty_rect = false;
					while (current_tracker != nullptr) {
						current_tracker->reset_if_outdated(tracking_frame);

						if (current_tracker->texture_slice_or_dirty_rect.intersects(resource_tracker->texture_slice_or_dirty_rect)) {
							if (current_tracker->command_frame == tracking_frame && current_tracker->texture_slice_command_index == p_command_index) {
								ERR_FAIL_MSG("Texture slices that overlap can't be used in the same command.");
							} else {
								// Delete the slice from the dirty list and revert it to the usage of the parent.
								if (current_tracker->texture_driver_id.id != 0) {
									// This command doesn't read what it hands back, and may not even have the stages that do: a later
									// command does, without a barrier of its own.
									const BitField<RDD::BarrierAccessBits> handed_back_access = new_usage_access | RDD::BARRIER_ACCESS_MEMORY_READ_BIT;
									_add_texture_barrier_to_command(current_tracker->texture_driver_id, current_tracker->usage_access, handed_back_access, current_tracker->usage, resource_tracker->parent->usage, current_tracker->texture_subresources, pre_raster, command_normalization_barriers, r_command->normalization_barrier_index, r_command->normalization_barrier_count);

									// Merge the area of the slice with the current tracking area of the command and indicate it's a write usage as well.
									search_tracker_rect = search_tracker_rect.merge(current_tracker->texture_slice_or_dirty_rect);
									write_usage = true;
								}

								current_tracker->in_parent_dirty_list = false;

								if (previous_tracker != nullptr) {
									previous_tracker->next_shared = current_tracker->next_shared;
								} else {
									resource_tracker->parent->dirty_shared_list = current_tracker->next_shared;
								}

								current_tracker = current_tracker->next_shared;
							}
						} else {
							// Recalculate the dirty rect of the parent so the deleted slices are excluded.
							if (initialized_dirty_rect) {
								resource_tracker->parent->texture_slice_or_dirty_rect = resource_tracker->parent->texture_slice_or_dirty_rect.merge(current_tracker->texture_slice_or_dirty_rect);
							} else {
								resource_tracker->parent->texture_slice_or_dirty_rect = current_tracker->texture_slice_or_dirty_rect;
								initialized_dirty_rect = true;
							}

							previous_tracker = current_tracker;
							current_tracker = current_tracker->next_shared;
						}
					}
				}

				// If it wasn't in the list, assume the usage is the same as the parent. Consider the parent's current usage access as its own.
				resource_tracker->usage = resource_tracker->parent->usage;
				resource_tracker->usage_access = resource_tracker->parent->usage_access;

				if (resource_tracker->usage != new_resource_usage) {
					// Insert to the dirty list if the requested usage is different.
					resource_tracker->next_shared = resource_tracker->parent->dirty_shared_list;
					resource_tracker->parent->dirty_shared_list = resource_tracker;
					resource_tracker->in_parent_dirty_list = true;
					if (resource_tracker->parent->dirty_shared_list != nullptr) {
						resource_tracker->parent->texture_slice_or_dirty_rect = resource_tracker->parent->texture_slice_or_dirty_rect.merge(resource_tracker->texture_slice_or_dirty_rect);
					} else {
						resource_tracker->parent->texture_slice_or_dirty_rect = resource_tracker->texture_slice_or_dirty_rect;
					}
				}
			}
		} else {
			ResourceTracker *current_tracker = resource_tracker->dirty_shared_list;
			if (current_tracker != nullptr) {
				// Consider the usage as write if we must transition any of the slices.
				write_usage = true;
			}

			while (current_tracker != nullptr) {
				current_tracker->reset_if_outdated(tracking_frame);

				if (current_tracker->texture_driver_id.id != 0) {
					// Transition all slices to the layout of the parent resource.
					_add_texture_barrier_to_command(current_tracker->texture_driver_id, current_tracker->usage_access, new_usage_access, current_tracker->usage, resource_tracker->usage, current_tracker->texture_subresources, pre_raster, command_normalization_barriers, r_command->normalization_barrier_index, r_command->normalization_barrier_count);
				}

				current_tracker->in_parent_dirty_list = false;
				current_tracker = current_tracker->next_shared;
			}

			resource_tracker->dirty_shared_list = nullptr;
		}

		// Use the resource's parent tracker directly for all search operations.
		bool resource_has_parent = resource_tracker->parent != nullptr;
		ResourceTracker *search_tracker = resource_has_parent ? resource_tracker->parent : resource_tracker;
		bool different_usage = resource_tracker->usage != new_resource_usage;
		bool write_usage_after_write = (write_usage && search_tracker->write_command_or_list_index >= 0);
		if (different_usage || write_usage_after_write) {
			// A barrier must be pushed if the usage is different of it's a write usage and there was already a command that wrote to this resource previously.
			if (resource_tracker->texture_driver_id.id != 0) {
				if (resource_tracker->usage_access.is_empty()) {
					// FIXME: If the tracker does not know the previous type of usage, assume the generic memory write one.
					// Tracking access bits across texture slices can be tricky, so this failsafe can be removed once that's improved.
					resource_tracker->usage_access = RDD::BARRIER_ACCESS_MEMORY_WRITE_BIT;
				}

				_add_texture_barrier_to_command(resource_tracker->texture_driver_id, resource_tracker->usage_access, new_usage_access, resource_tracker->usage, new_resource_usage, resource_tracker->texture_subresources, pre_raster, command_transition_barriers, r_command->transition_barrier_index, r_command->transition_barrier_count);
			} else if (resource_tracker->is_buffer()) {
				if (!_is_write_usage(resource_tracker->usage)) {
					// From one way of reading to another (a storage buffer, then vertices). The barrier of the first showed the
					// write to its own stages alone, and nothing waits for a read: this one starts at the write as well.
					resource_tracker->usage_access = resource_tracker->usage_access | resource_tracker->written_access;
					previous_stages = previous_stages | resource_tracker->written_stages;
				}
#if USE_BUFFER_BARRIERS
				if (resource_tracker->buffer_group) {
					group_barrier = driver_honors_barriers; // The memory barrier covers all of them.
				} else {
					_add_buffer_barrier_to_command(resource_tracker->buffer_driver_id, resource_tracker->usage_access, new_usage_access, pre_raster, r_command->buffer_barrier_index, r_command->buffer_barrier_count);
				}
#endif
				// Memory barriers are pushed regardless of buffer barriers being used or not.
				memory_barrier.src_access = memory_barrier.src_access | resource_tracker->usage_access;
				memory_barrier.dst_access = memory_barrier.dst_access | new_usage_access;
			} else if (resource_tracker->acceleration_structure_driver_id.id != 0) {
				// Make sure the acceleration structure has been built before accessing it from raytracing shaders.
				_add_acceleration_structure_barrier_to_command(resource_tracker->acceleration_structure_driver_id, resource_tracker->usage_access, new_usage_access, pre_raster, command_acceleration_structure_barriers, r_command->acceleration_structure_barrier_index, r_command->acceleration_structure_barrier_count);
				memory_barrier.src_access = memory_barrier.src_access | resource_tracker->usage_access;
				memory_barrier.dst_access = memory_barrier.dst_access | new_usage_access;
			} else {
				DEV_ASSERT(false && "Resource tracker does not contain a valid buffer or texture ID.");
			}
		}

		// Always update the access of the tracker according to the latest usage.
		resource_tracker->usage_access = new_usage_access;
		if (_is_write_usage(new_resource_usage)) {
			resource_tracker->written_access = new_usage_access;
			resource_tracker->written_stages = r_command->self_stages;
			resource_tracker->written_frame = tracking_frame;
		}

		// Always accumulate the stages of the tracker with the commands that use it.
		search_tracker->current_frame_stages = search_tracker->current_frame_stages | r_command->self_stages;

		if (_is_write_usage(new_resource_usage)) {
			search_tracker->current_frame_write_stages = search_tracker->current_frame_write_stages | r_command->self_stages;
		}

		const bool has_barrier = group_barrier || r_command->normalization_barrier_count + r_command->transition_barrier_count + r_command->buffer_barrier_count + r_command->acceleration_structure_barrier_count > barrier_count_before;
		BitField<RDD::PipelineStageBits> resource_previous_stages = {};
		if (!search_tracker->previous_frame_stages.is_empty()) {
			// Add to the command the stages the tracker was used on in the previous frame.
			if (!pass_overlap || has_barrier || write_usage) {
				resource_previous_stages = search_tracker->previous_frame_stages;
				search_tracker->previous_frame_stages.clear();
			} else if (!search_tracker->previous_frame_waited) {
				// A read of what the last frame read too: vertex work has only that frame's writes to wait for.
				r_command->previous_stages = r_command->previous_stages | search_tracker->previous_frame_stages;
				resource_previous_stages = search_tracker->previous_frame_write_stages;
				search_tracker->previous_frame_waited = true;
			}
		}

		// The stages of this command that an earlier one's barrier must cover: none of the vertex work's when the resource has
		// a barrier here, or (a buffer) when a reader's barrier made it visible, not its writer's.
		const bool buffer_read_in_place = resource_tracker->is_buffer() && !driver_buffers_require_transitions;
		const BitField<RDD::PipelineStageBits> adjacent_stages = split && (has_barrier || buffer_read_in_place) ? late_stages : waiting_stages;

		if (different_usage) {
			// Even if the usage of the resource isn't a write usage explicitly, a different usage implies a transition and it should therefore be considered a write.
			// In the case of buffers however, this is not exactly necessary if the driver does not consider different buffer usages as different states.
			write_usage = write_usage || bool(resource_tracker->texture_driver_id) || driver_buffers_require_transitions;
			resource_tracker->usage = new_resource_usage;
		}

		bool write_usage_has_partial_coverage = !different_usage && _check_command_partial_coverage(resource_tracker, p_command_index);
		if (search_tracker->write_command_or_list_index >= 0) {
			if (search_tracker->write_command_list_enabled) {
				// Make this command adjacent to any commands that wrote to this resource and intersect with the slice if it applies.
				// For buffers or textures that never use slices, this list will only be one element long at most.
				int32_t previous_write_list_index = -1;
				int32_t write_list_index = search_tracker->write_command_or_list_index;
				while (write_list_index >= 0) {
					const RecordedSliceListNode &write_list_node = write_slice_list_nodes[write_list_index];
					if (!resource_has_parent || search_tracker_rect.intersects(write_list_node.subresources)) {
						if (write_list_node.command_index == p_command_index) {
							ERR_FAIL_COND_MSG(!resource_has_parent, "Command can't have itself as a dependency.");
						} else if (!write_list_node.partial_coverage || _check_command_intersection(resource_tracker, write_list_node.command_index, p_command_index)) {
							_check_discardable_attachment_dependency(search_tracker, write_list_node.command_index, p_command_index);

							// Command is dependent on this command. Add this command to the adjacency list of the write command.
							_add_adjacent_command(write_list_node.command_index, p_command_index, adjacent_stages, resource_previous_stages);

							if (resource_has_parent && write_usage && search_tracker_rect.encloses(write_list_node.subresources) && !write_usage_has_partial_coverage) {
								// Eliminate redundant writes from the list.
								if (previous_write_list_index >= 0) {
									RecordedSliceListNode &previous_list_node = write_slice_list_nodes[previous_write_list_index];
									previous_list_node.next_list_index = write_list_node.next_list_index;
								} else {
									search_tracker->write_command_or_list_index = write_list_node.next_list_index;
								}

								write_list_index = write_list_node.next_list_index;
								continue;
							}
						}
					}

					previous_write_list_index = write_list_index;
					write_list_index = write_list_node.next_list_index;
				}
			} else {
				// The index is just the latest command index that wrote to the resource.
				if (search_tracker->write_command_or_list_index == p_command_index) {
					// A slice read by the command that just transitioned its whole parent (a draw list sampling a texture
					// and a slice of it, as the Mobile opaque pass does with the sky's radiance and its first layer): the
					// command's own barrier already covers the slice, as in the write list above.
					ERR_FAIL_COND_MSG(!resource_has_parent, "Command can't have itself as a dependency.");
				} else {
					_check_discardable_attachment_dependency(search_tracker, search_tracker->write_command_or_list_index, p_command_index);
					_add_adjacent_command(search_tracker->write_command_or_list_index, p_command_index, adjacent_stages, resource_previous_stages);
				}
			}
		}

		if (write_usage) {
			bool use_write_list = resource_has_parent || write_usage_has_partial_coverage;
			if (use_write_list) {
				if (!search_tracker->write_command_list_enabled && search_tracker->write_command_or_list_index >= 0) {
					// Write command list was not being used but there was a write command recorded. Add a new node with the entire parent resource's subresources and the recorded command index to the list.
					const RDD::TextureSubresourceRange &tracker_subresources = search_tracker->texture_subresources;
					Rect2i tracker_rect(tracker_subresources.base_mipmap, tracker_subresources.base_layer, tracker_subresources.mipmap_count, tracker_subresources.layer_count);
					search_tracker->write_command_or_list_index = _add_to_write_list(search_tracker->write_command_or_list_index, tracker_rect, -1, false);
				}

				search_tracker->write_command_or_list_index = _add_to_write_list(p_command_index, search_tracker_rect, search_tracker->write_command_or_list_index, write_usage_has_partial_coverage);
				search_tracker->write_command_list_enabled = true;
			} else {
				search_tracker->write_command_or_list_index = p_command_index;
				search_tracker->write_command_list_enabled = false;
			}

			// We add this command to the adjacency list of all commands that were reading from the entire resource.
			int32_t read_full_command_list_index = search_tracker->read_full_command_list_index;
			while (read_full_command_list_index >= 0) {
				int32_t read_full_command_index = command_list_nodes[read_full_command_list_index].command_index;
				int32_t read_full_next_index = command_list_nodes[read_full_command_list_index].next_list_index;
				if (read_full_command_index == p_command_index) {
					if (!resource_has_parent) {
						// Only slices are allowed to be in different usages in the same command as they are guaranteed to have no overlap in the same command.
						ERR_FAIL_MSG("Command can't have itself as a dependency.");
					}
				} else {
					// Add this command to the adjacency list of each command that was reading this resource.
					_add_adjacent_command(read_full_command_index, p_command_index, adjacent_stages, resource_previous_stages);
				}

				read_full_command_list_index = read_full_next_index;
			}

			// And to those of the lists that read it as a settled buffer (add_settled_read()): which of them did isn't known.
			if (search_tracker->settled_read_frame >= 0) {
				if (search_tracker->settled_read_frame == tracking_frame) {
					for (int32_t settled_read_command : settled_read_commands) {
						_add_adjacent_command(settled_read_command, p_command_index, adjacent_stages, resource_previous_stages);
					}
				}
				if (search_tracker->settled_read_frame >= tracking_frame - 1) {
					search_tracker->settled_write_frame = tracking_frame;
				}
				resource_previous_stages = resource_previous_stages | search_tracker->settled_read_stages;
				search_tracker->settled_read_frame = -1;
				search_tracker->settled_read_stages.clear();
			}

			if (!use_write_list) {
				// Clear the full list if this resource is not a slice.
				search_tracker->read_full_command_list_index = -1;
			}

			// We add this command to the adjacency list of all commands that were reading from resource slices.
			int32_t previous_slice_command_list_index = -1;
			int32_t read_slice_command_list_index = search_tracker->read_slice_command_list_index;
			while (read_slice_command_list_index >= 0) {
				const RecordedSliceListNode &read_list_node = read_slice_list_nodes[read_slice_command_list_index];
				if (!use_write_list || search_tracker_rect.encloses(read_list_node.subresources)) {
					if (previous_slice_command_list_index >= 0) {
						// Erase this element and connect the previous one to the next element.
						read_slice_list_nodes[previous_slice_command_list_index].next_list_index = read_list_node.next_list_index;
					} else {
						// Erase this element from the head of the list.
						DEV_ASSERT(search_tracker->read_slice_command_list_index == read_slice_command_list_index);
						search_tracker->read_slice_command_list_index = read_list_node.next_list_index;
					}

					// Advance to the next element.
					read_slice_command_list_index = read_list_node.next_list_index;
				} else {
					previous_slice_command_list_index = read_slice_command_list_index;
					read_slice_command_list_index = read_list_node.next_list_index;
				}

				if (!resource_has_parent || search_tracker_rect.intersects(read_list_node.subresources)) {
					// Add this command to the adjacency list of each command that was reading this resource.
					// We only add the dependency if there's an intersection between slices or this resource isn't a slice.
					_add_adjacent_command(read_list_node.command_index, p_command_index, adjacent_stages, resource_previous_stages);
				}
			}
		} else if (resource_has_parent) {
			// We add a read dependency to the tracker to indicate this command reads from the resource slice.
			search_tracker->read_slice_command_list_index = _add_to_slice_read_list(p_command_index, resource_tracker_rect, search_tracker->read_slice_command_list_index);
		} else {
			// We add a read dependency to the tracker to indicate this command reads from the entire resource.
			search_tracker->read_full_command_list_index = _add_to_command_list(p_command_index, search_tracker->read_full_command_list_index);
		}

		if (pre_raster && !has_barrier && _is_write_usage(new_resource_usage) && !resource_previous_stages.is_empty()) {
			// Written as in the last frame, so without a transition: the wait for that frame needs a barrier to stand in.
			memory_barrier.src_access = memory_barrier.src_access | new_usage_access;
			memory_barrier.dst_access = memory_barrier.dst_access | new_usage_access;
		}
		previous_stages = previous_stages | resource_previous_stages;
		if (driver_honors_barriers) {
			_track_barrier_visibility(root_tracker, is_resource_a_slice, has_barrier, waiting_stages, resource_previous_stages, new_resource_usage, p_command_index, r_command, previous_stages, memory_barrier);
		}
	}

	if (split) {
		// Nothing for the vertex work to wait for: whatever a list's second usages named is in the other barrier.
		if (r_command->pre_raster_previous_stages.is_empty()) {
			r_command->pre_raster_memory_barrier = RDD::MemoryAccessBarrier();
		}
	}
}

// Pass overlap: a barrier may leave out the vertex work of the draw list it stands before. Remembers what each barrier made
// its resource visible to, and gives a later draw list that needs more a barrier from the same writer.
void RenderingDeviceGraph::_track_barrier_visibility(ResourceTracker *p_root_tracker, bool p_slice, bool p_has_barrier, BitField<RDD::PipelineStageBits> p_stages, BitField<RDD::PipelineStageBits> p_previous_stages, ResourceUsage p_usage, int32_t p_command_index, RecordedCommand *r_command, BitField<RDD::PipelineStageBits> &r_previous_stages, RDD::MemoryAccessBarrier &r_memory_barrier) {
	if (p_has_barrier) {
		// A slice's barrier leaves the rest of its texture as it was: only what both reached counts for the whole.
		p_root_tracker->barrier_in_many_commands = p_slice && p_root_tracker->barrier_known && (p_root_tracker->barrier_in_many_commands || p_root_tracker->barrier_command_index != p_command_index);
		if (!p_slice || !p_root_tracker->barrier_known) {
			p_root_tracker->barrier_visible_stages = p_stages;
			p_root_tracker->barrier_previous_stages.clear();
		}
		p_root_tracker->barrier_visible_stages = BitField<RDD::PipelineStageBits>(int64_t(p_root_tracker->barrier_visible_stages) & int64_t(p_stages));
		p_root_tracker->barrier_previous_stages = p_root_tracker->barrier_previous_stages | p_previous_stages;
		if (p_root_tracker->texture_driver_id.id != 0) {
			// A layout transition is over for the stages that waited behind it, so they are what comes before a next barrier.
			p_root_tracker->barrier_previous_stages = p_root_tracker->barrier_previous_stages | p_stages;
		}
		p_root_tracker->barrier_known = true;
		p_root_tracker->barrier_command_index = p_command_index;
		return;
	}
	if (!p_root_tracker->barrier_known) {
		return;
	}
	if (!r_command->split_barriers && !p_root_tracker->is_buffer()) {
		return; // (A buffer: a compute list may read it as an earlier draw list did, whose barrier didn't reach compute work.)
	}

	constexpr int64_t SHADER_STAGES = RDD::PIPELINE_STAGE_VERTEX_SHADER_BIT | RDD::PIPELINE_STAGE_TESSELLATION_CONTROL_SHADER_BIT | RDD::PIPELINE_STAGE_TESSELLATION_EVALUATION_SHADER_BIT |
			RDD::PIPELINE_STAGE_GEOMETRY_SHADER_BIT | RDD::PIPELINE_STAGE_TASK_SHADER_BIT | RDD::PIPELINE_STAGE_MESH_SHADER_BIT | RDD::PIPELINE_STAGE_FRAGMENT_SHADER_BIT |
			RDD::PIPELINE_STAGE_COMPUTE_SHADER_BIT | RDD::PIPELINE_STAGE_RAY_TRACING_SHADER_BIT;
	int64_t usage_stages = 0;
	switch (p_usage) {
		case RESOURCE_USAGE_VERTEX_BUFFER_READ:
		case RESOURCE_USAGE_INDEX_BUFFER_READ: {
			usage_stages = RDD::PIPELINE_STAGE_VERTEX_INPUT_BIT;
		} break;
		case RESOURCE_USAGE_INDIRECT_BUFFER_READ: {
			usage_stages = RDD::PIPELINE_STAGE_DRAW_INDIRECT_BIT;
		} break;
		case RESOURCE_USAGE_ATTACHMENT_COLOR_READ_WRITE:
		case RESOURCE_USAGE_ATTACHMENT_DEPTH_STENCIL_READ_WRITE:
		case RESOURCE_USAGE_ATTACHMENT_FRAGMENT_SHADING_RATE_READ:
		case RESOURCE_USAGE_ATTACHMENT_FRAGMENT_DENSITY_MAP_READ: {
			return; // Read in the one place every barrier for that usage covers.
		}
		default: {
			usage_stages = SHADER_STAGES;
		} break;
	}
	const int64_t missing_stages = usage_stages & int64_t(p_stages) & ~int64_t(p_root_tracker->barrier_visible_stages);
	if (missing_stages == 0) {
		return;
	}

	const bool in_this_frame = p_root_tracker->texture_driver_id.id != 0 && p_root_tracker->barrier_command_index >= 0;
	if (in_this_frame) {
		// This frame's transition, which counts as a write: this command comes after it, so its barrier can cover both.
		RecordedCommand *barrier_command = reinterpret_cast<RecordedCommand *>(&command_data[command_data_offsets[p_root_tracker->barrier_command_index]]);
		barrier_command->next_stages = barrier_command->next_stages | BitField<RDD::PipelineStageBits>(missing_stages);
	}
	if (!in_this_frame || p_slice || p_root_tracker->barrier_in_many_commands) {
		// The barrier was in an earlier frame, or that of the part read here may have been: slices each have their own.
		r_previous_stages = r_previous_stages | (p_root_tracker->barrier_previous_stages.is_empty() ? BitField<RDD::PipelineStageBits>(RDD::PIPELINE_STAGE_ALL_COMMANDS_BIT) : p_root_tracker->barrier_previous_stages);
		r_memory_barrier.src_access = r_memory_barrier.src_access | RDD::BARRIER_ACCESS_MEMORY_WRITE_BIT;
		r_memory_barrier.dst_access = r_memory_barrier.dst_access | _usage_to_access_bits(p_usage);
	}
	if (!p_slice) {
		p_root_tracker->barrier_visible_stages = p_root_tracker->barrier_visible_stages | BitField<RDD::PipelineStageBits>(missing_stages);
	}
}

void RenderingDeviceGraph::_add_texture_barrier_to_command(RDD::TextureID p_texture_id, BitField<RDD::BarrierAccessBits> p_src_access, BitField<RDD::BarrierAccessBits> p_dst_access, ResourceUsage p_prev_usage, ResourceUsage p_next_usage, RDD::TextureSubresourceRange p_subresources, bool p_pre_raster, LocalVector<RecordedBarrier<RDD::TextureBarrier>> &r_barrier_vector, int32_t &r_barrier_index, int32_t &r_barrier_count) {
	if (!driver_honors_barriers) {
		return;
	}

	if (r_barrier_index < 0) {
		r_barrier_index = r_barrier_vector.size();
	}

	RecordedBarrier<RDD::TextureBarrier> texture_barrier;
	texture_barrier.pre_raster = p_pre_raster;
	texture_barrier.texture = p_texture_id;
	texture_barrier.src_access = p_src_access;
	texture_barrier.dst_access = p_dst_access;
	texture_barrier.prev_layout = _usage_to_image_layout(p_prev_usage);
	texture_barrier.next_layout = _usage_to_image_layout(p_next_usage);
	texture_barrier.subresources = p_subresources;
	r_barrier_vector.push_back(texture_barrier);
	r_barrier_count++;
}

#if USE_BUFFER_BARRIERS
void RenderingDeviceGraph::_add_buffer_barrier_to_command(RDD::BufferID p_buffer_id, BitField<RDD::BarrierAccessBits> p_src_access, BitField<RDD::BarrierAccessBits> p_dst_access, bool p_pre_raster, int32_t &r_barrier_index, int32_t &r_barrier_count) {
	if (!driver_honors_barriers) {
		return;
	}

	if (r_barrier_index < 0) {
		r_barrier_index = command_buffer_barriers.size();
	}

	RecordedBarrier<RDD::BufferBarrier> buffer_barrier;
	buffer_barrier.pre_raster = p_pre_raster;
	buffer_barrier.buffer = p_buffer_id;
	buffer_barrier.src_access = p_src_access;
	buffer_barrier.dst_access = p_dst_access;
	buffer_barrier.offset = 0;
	buffer_barrier.size = RDD::BUFFER_WHOLE_SIZE;
	command_buffer_barriers.push_back(buffer_barrier);
	r_barrier_count++;
}
#endif

void RenderingDeviceGraph::_add_acceleration_structure_barrier_to_command(RDD::AccelerationStructureID p_acceleration_structure_id, BitField<RDD::BarrierAccessBits> p_src_access, BitField<RDD::BarrierAccessBits> p_dst_access, bool p_pre_raster, LocalVector<RecordedBarrier<RDD::AccelerationStructureBarrier>> &r_barrier_vector, int32_t &r_barrier_index, int32_t &r_barrier_count) {
	if (!driver_honors_barriers) {
		return;
	}

	if (r_barrier_index < 0) {
		r_barrier_index = r_barrier_vector.size();
	}

	RecordedBarrier<RDD::AccelerationStructureBarrier> accel_barrier;
	accel_barrier.pre_raster = p_pre_raster;
	accel_barrier.acceleration_structure = p_acceleration_structure_id;
	accel_barrier.src_access = p_src_access;
	accel_barrier.dst_access = p_dst_access;
	accel_barrier.offset = 0;
	accel_barrier.size = RDD::BUFFER_WHOLE_SIZE;
	r_barrier_vector.push_back(accel_barrier);
	r_barrier_count++;
}

void RenderingDeviceGraph::_run_acceleration_structure_build_batch(RDD::CommandBufferID p_command_buffer, const RecordedAccelerationStructureBuild *p_builds, uint32_t p_build_count) {
	// Generic memory access, as acceleration structure reads are not allowed in global memory barriers on every driver.
	RDD::MemoryAccessBarrier build_barrier;
	build_barrier.src_access = RDD::BARRIER_ACCESS_MEMORY_WRITE_BIT;
	build_barrier.dst_access = RDD::BARRIER_ACCESS_MEMORY_READ_BIT | RDD::BARRIER_ACCESS_MEMORY_WRITE_BIT;

	for (uint32_t i = 0; i < p_build_count; i++) {
		const RecordedAccelerationStructureBuild &build = p_builds[i];
		if (build.barrier_before && driver_honors_barriers) {
			driver->command_pipeline_barrier(p_command_buffer, RDD::PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT, RDD::PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT, build_barrier, {}, {}, {});
		}

		switch (build.type) {
			case RecordedAccelerationStructureBuild::TYPE_BLAS_BUILD: {
				driver->command_build_blas(p_command_buffer, build.acceleration_structure, build.scratch_buffer, build.scratch_offset);
			} break;
			case RecordedAccelerationStructureBuild::TYPE_BLAS_UPDATE: {
				driver->command_update_blas(p_command_buffer, build.acceleration_structure, build.scratch_buffer, build.scratch_offset);
			} break;
			case RecordedAccelerationStructureBuild::TYPE_TLAS_BUILD: {
				driver->command_build_tlas(p_command_buffer, build.acceleration_structure, build.scratch_buffer, build.scratch_offset, build.instance_buffer, build.instance_offset, build.instance_count);
			} break;
			case RecordedAccelerationStructureBuild::TYPE_BLAS_COMPACT_COPY: {
				driver->command_copy_acceleration_structure_compact(p_command_buffer, build.source, build.acceleration_structure);
			} break;
			case RecordedAccelerationStructureBuild::TYPE_SIZE_QUERY_RESET: {
				driver->command_acceleration_structure_size_query_reset(p_command_buffer, build.query_pool, build.query_index, build.instance_count);
			} break;
			case RecordedAccelerationStructureBuild::TYPE_COMPACTED_SIZE_QUERY: {
				driver->command_acceleration_structure_write_compacted_size(p_command_buffer, build.acceleration_structure, build.query_pool, build.query_index);
			} break;
		}
	}
}

void RenderingDeviceGraph::_run_raytracing_list_command(RDD::CommandBufferID p_command_buffer, const uint8_t *p_instruction_data, uint32_t p_instruction_data_size) {
	uint32_t instruction_data_cursor = 0;
	while (instruction_data_cursor < p_instruction_data_size) {
		DEV_ASSERT((instruction_data_cursor + sizeof(RaytracingListInstruction)) <= p_instruction_data_size);

		const RaytracingListInstruction *instruction = reinterpret_cast<const RaytracingListInstruction *>(&p_instruction_data[instruction_data_cursor]);
		switch (instruction->type) {
			case RaytracingListInstruction::TYPE_BIND_PIPELINE: {
				const RaytracingListBindPipelineInstruction *bind_pipeline_instruction = reinterpret_cast<const RaytracingListBindPipelineInstruction *>(instruction);
				driver->command_bind_raytracing_pipeline(p_command_buffer, bind_pipeline_instruction->pipeline);
				instruction_data_cursor += sizeof(RaytracingListBindPipelineInstruction);
			} break;
			case RaytracingListInstruction::TYPE_BIND_UNIFORM_SET: {
				const RaytracingListBindUniformSetInstruction *bind_uniform_set_instruction = reinterpret_cast<const RaytracingListBindUniformSetInstruction *>(instruction);
				driver->command_bind_raytracing_uniform_set(p_command_buffer, bind_uniform_set_instruction->uniform_set, bind_uniform_set_instruction->shader, bind_uniform_set_instruction->set_index);
				instruction_data_cursor += sizeof(RaytracingListBindUniformSetInstruction);
			} break;
			case RaytracingListInstruction::TYPE_TRACE_RAYS: {
				const RaytracingListTraceRaysInstruction *trace_rays_instruction = reinterpret_cast<const RaytracingListTraceRaysInstruction *>(instruction);
				driver->command_trace_rays(p_command_buffer, trace_rays_instruction->raygen_sbt, trace_rays_instruction->miss_sbt, trace_rays_instruction->hit_sbt, trace_rays_instruction->callable_sbt, trace_rays_instruction->width, trace_rays_instruction->height, trace_rays_instruction->depth);
				instruction_data_cursor += sizeof(RaytracingListTraceRaysInstruction);
			} break;
			case RaytracingListInstruction::TYPE_SET_PUSH_CONSTANT: {
				const RaytracingListSetPushConstantInstruction *set_push_constant_instruction = reinterpret_cast<const RaytracingListSetPushConstantInstruction *>(instruction);
				const VectorView push_constant_data_view(reinterpret_cast<const uint32_t *>(set_push_constant_instruction->data()), set_push_constant_instruction->size / sizeof(uint32_t));
				driver->command_bind_push_constants(p_command_buffer, set_push_constant_instruction->shader, 0, push_constant_data_view);
				instruction_data_cursor += sizeof(RaytracingListSetPushConstantInstruction);
				instruction_data_cursor += set_push_constant_instruction->size;
			} break;
			case RaytracingListInstruction::TYPE_UNIFORM_SET_PREPARE_FOR_USE: {
				const RaytracingListUniformSetPrepareForUseInstruction *uniform_set_prepare_for_use_instruction = reinterpret_cast<const RaytracingListUniformSetPrepareForUseInstruction *>(instruction);
				driver->command_uniform_set_prepare_for_use(p_command_buffer, uniform_set_prepare_for_use_instruction->uniform_set, uniform_set_prepare_for_use_instruction->shader, uniform_set_prepare_for_use_instruction->set_index);
				instruction_data_cursor += sizeof(RaytracingListUniformSetPrepareForUseInstruction);
			} break;
			default:
				DEV_ASSERT(false && "Unknown raytracing list instruction type.");
				return;
		}
	}
}

void RenderingDeviceGraph::_run_compute_list_command(RDD::CommandBufferID p_command_buffer, const uint8_t *p_instruction_data, uint32_t p_instruction_data_size) {
	uint32_t instruction_data_cursor = 0;
	while (instruction_data_cursor < p_instruction_data_size) {
		DEV_ASSERT((instruction_data_cursor + sizeof(ComputeListInstruction)) <= p_instruction_data_size);

		const ComputeListInstruction *instruction = reinterpret_cast<const ComputeListInstruction *>(&p_instruction_data[instruction_data_cursor]);
		switch (instruction->type) {
			case ComputeListInstruction::TYPE_BIND_PIPELINE: {
				const ComputeListBindPipelineInstruction *bind_pipeline_instruction = reinterpret_cast<const ComputeListBindPipelineInstruction *>(instruction);
				driver->command_bind_compute_pipeline(p_command_buffer, bind_pipeline_instruction->pipeline);
				instruction_data_cursor += sizeof(ComputeListBindPipelineInstruction);
			} break;
			case ComputeListInstruction::TYPE_BIND_UNIFORM_SETS: {
				const ComputeListBindUniformSetsInstruction *bind_uniform_sets_instruction = reinterpret_cast<const ComputeListBindUniformSetsInstruction *>(instruction);
				driver->command_bind_compute_uniform_sets(p_command_buffer, VectorView<RDD::UniformSetID>(bind_uniform_sets_instruction->uniform_set_ids(), bind_uniform_sets_instruction->set_count), bind_uniform_sets_instruction->shader, bind_uniform_sets_instruction->first_set_index, bind_uniform_sets_instruction->set_count, bind_uniform_sets_instruction->dynamic_offsets_mask);
				instruction_data_cursor += sizeof(ComputeListBindUniformSetsInstruction) + sizeof(RDD::UniformSetID) * bind_uniform_sets_instruction->set_count;
			} break;
			case ComputeListInstruction::TYPE_DISPATCH: {
				const ComputeListDispatchInstruction *dispatch_instruction = reinterpret_cast<const ComputeListDispatchInstruction *>(instruction);
				driver->command_compute_dispatch(p_command_buffer, dispatch_instruction->x_groups, dispatch_instruction->y_groups, dispatch_instruction->z_groups);
				instruction_data_cursor += sizeof(ComputeListDispatchInstruction);
			} break;
			case ComputeListInstruction::TYPE_DISPATCH_INDIRECT: {
				const ComputeListDispatchIndirectInstruction *dispatch_indirect_instruction = reinterpret_cast<const ComputeListDispatchIndirectInstruction *>(instruction);
				driver->command_compute_dispatch_indirect(p_command_buffer, dispatch_indirect_instruction->buffer, dispatch_indirect_instruction->offset);
				instruction_data_cursor += sizeof(ComputeListDispatchIndirectInstruction);
			} break;
			case ComputeListInstruction::TYPE_SET_PUSH_CONSTANT: {
				const ComputeListSetPushConstantInstruction *set_push_constant_instruction = reinterpret_cast<const ComputeListSetPushConstantInstruction *>(instruction);
				const VectorView push_constant_data_view(reinterpret_cast<const uint32_t *>(set_push_constant_instruction->data()), set_push_constant_instruction->size / sizeof(uint32_t));
				driver->command_bind_push_constants(p_command_buffer, set_push_constant_instruction->shader, 0, push_constant_data_view);
				instruction_data_cursor += sizeof(ComputeListSetPushConstantInstruction);
				instruction_data_cursor += set_push_constant_instruction->size;
			} break;
			case ComputeListInstruction::TYPE_UNIFORM_SET_PREPARE_FOR_USE: {
				const ComputeListUniformSetPrepareForUseInstruction *uniform_set_prepare_for_use_instruction = reinterpret_cast<const ComputeListUniformSetPrepareForUseInstruction *>(instruction);
				driver->command_uniform_set_prepare_for_use(p_command_buffer, uniform_set_prepare_for_use_instruction->uniform_set, uniform_set_prepare_for_use_instruction->shader, uniform_set_prepare_for_use_instruction->set_index);
				instruction_data_cursor += sizeof(ComputeListUniformSetPrepareForUseInstruction);
			} break;
			default:
				DEV_ASSERT(false && "Unknown compute list instruction type.");
				return;
		}

		instruction_data_cursor = GRAPH_ALIGN(instruction_data_cursor);
	}
}

void RenderingDeviceGraph::_get_draw_list_render_pass_and_framebuffer(const RecordedDrawListCommand *p_draw_list_command, RDD::RenderPassID &r_render_pass, RDD::FramebufferID &r_framebuffer) {
	DEV_ASSERT(p_draw_list_command->trackers_count <= 21 && "Max number of attachments that can be encoded into the key.");

	// Build a unique key from the load and store ops for each attachment.
	const RDD::AttachmentLoadOp *load_ops = p_draw_list_command->load_ops();
	const RDD::AttachmentStoreOp *store_ops = p_draw_list_command->store_ops();
	uint64_t key = 0;
	for (uint32_t i = 0; i < p_draw_list_command->trackers_count; i++) {
		key |= uint64_t(load_ops[i]) << (i * 3);
		key |= uint64_t(store_ops[i]) << (i * 3 + 2);
	}

	// Check the storage map if the render pass and the framebuffer needs to be created.
	FramebufferCache *framebuffer_cache = p_draw_list_command->framebuffer_cache;
	HashMap<uint64_t, FramebufferStorage>::Iterator it = framebuffer_cache->storage_map.find(key);
	if (it == framebuffer_cache->storage_map.end()) {
		FramebufferStorage storage;
		VectorView<RDD::AttachmentLoadOp> load_ops_view(load_ops, p_draw_list_command->trackers_count);
		VectorView<RDD::AttachmentStoreOp> store_ops_view(store_ops, p_draw_list_command->trackers_count);
		storage.render_pass = render_pass_creation_function(driver, load_ops_view, store_ops_view, framebuffer_cache->render_pass_creation_user_data);
		ERR_FAIL_COND(!storage.render_pass);

		storage.framebuffer = driver->framebuffer_create(storage.render_pass, framebuffer_cache->textures, framebuffer_cache->width, framebuffer_cache->height);
		ERR_FAIL_COND(!storage.framebuffer);

		it = framebuffer_cache->storage_map.insert(key, storage);
	}

	r_render_pass = it->value.render_pass;
	r_framebuffer = it->value.framebuffer;
}

#if PRINT_DRAW_LIST_STATS
static uint32_t draw_list_total_size = 0;
#endif

void RenderingDeviceGraph::_run_draw_list_command(RDD::CommandBufferID p_command_buffer, const uint8_t *p_instruction_data, uint32_t p_instruction_data_size) {
#if PRINT_DRAW_LIST_STATS
	draw_list_total_size += p_instruction_data_size;
#endif

	uint32_t instruction_data_cursor = 0;
	while (instruction_data_cursor < p_instruction_data_size) {
		DEV_ASSERT((instruction_data_cursor + sizeof(DrawListInstruction)) <= p_instruction_data_size);

		const DrawListInstruction *instruction = reinterpret_cast<const DrawListInstruction *>(&p_instruction_data[instruction_data_cursor]);
		switch (instruction->type) {
			case DrawListInstruction::TYPE_BIND_INDEX_BUFFER: {
				const DrawListBindIndexBufferInstruction *bind_index_buffer_instruction = reinterpret_cast<const DrawListBindIndexBufferInstruction *>(instruction);
				driver->command_render_bind_index_buffer(p_command_buffer, bind_index_buffer_instruction->buffer, bind_index_buffer_instruction->format, bind_index_buffer_instruction->offset);
				instruction_data_cursor += sizeof(DrawListBindIndexBufferInstruction);
			} break;
			case DrawListInstruction::TYPE_BIND_PIPELINE: {
				const DrawListBindPipelineInstruction *bind_pipeline_instruction = reinterpret_cast<const DrawListBindPipelineInstruction *>(instruction);
				driver->command_bind_render_pipeline(p_command_buffer, bind_pipeline_instruction->pipeline);
				instruction_data_cursor += sizeof(DrawListBindPipelineInstruction);
			} break;
			case DrawListInstruction::TYPE_BIND_UNIFORM_SETS: {
				const DrawListBindUniformSetsInstruction *bind_uniform_sets_instruction = reinterpret_cast<const DrawListBindUniformSetsInstruction *>(instruction);
				driver->command_bind_render_uniform_sets(p_command_buffer, VectorView<RDD::UniformSetID>(bind_uniform_sets_instruction->uniform_set_ids(), bind_uniform_sets_instruction->set_count), bind_uniform_sets_instruction->shader, bind_uniform_sets_instruction->first_set_index, bind_uniform_sets_instruction->set_count, bind_uniform_sets_instruction->dynamic_offsets_mask);
				instruction_data_cursor += sizeof(DrawListBindUniformSetsInstruction) + sizeof(RDD::UniformSetID) * bind_uniform_sets_instruction->set_count;
			} break;
			case DrawListInstruction::TYPE_BIND_VERTEX_BUFFERS: {
				const DrawListBindVertexBuffersInstruction *bind_vertex_buffers_instruction = reinterpret_cast<const DrawListBindVertexBuffersInstruction *>(instruction);
				driver->command_render_bind_vertex_buffers(p_command_buffer, bind_vertex_buffers_instruction->vertex_buffers_count, bind_vertex_buffers_instruction->vertex_buffers(), bind_vertex_buffers_instruction->vertex_buffer_offsets(), bind_vertex_buffers_instruction->dynamic_offsets_mask);
				instruction_data_cursor += sizeof(DrawListBindVertexBuffersInstruction);
				instruction_data_cursor += sizeof(RDD::BufferID) * bind_vertex_buffers_instruction->vertex_buffers_count;
				instruction_data_cursor += sizeof(uint64_t) * bind_vertex_buffers_instruction->vertex_buffers_count;
			} break;
			case DrawListInstruction::TYPE_CLEAR_ATTACHMENTS: {
				const DrawListClearAttachmentsInstruction *clear_attachments_instruction = reinterpret_cast<const DrawListClearAttachmentsInstruction *>(instruction);
				const VectorView attachments_clear_view(clear_attachments_instruction->attachments_clear(), clear_attachments_instruction->attachments_clear_count);
				const VectorView attachments_clear_rect_view(clear_attachments_instruction->attachments_clear_rect(), clear_attachments_instruction->attachments_clear_rect_count);
				driver->command_render_clear_attachments(p_command_buffer, attachments_clear_view, attachments_clear_rect_view);
				instruction_data_cursor += sizeof(DrawListClearAttachmentsInstruction);
				instruction_data_cursor += sizeof(RDD::AttachmentClear) * clear_attachments_instruction->attachments_clear_count;
				instruction_data_cursor += sizeof(Rect2i) * clear_attachments_instruction->attachments_clear_rect_count;
			} break;
			case DrawListInstruction::TYPE_DRAW: {
				const DrawListDrawInstruction *draw_instruction = reinterpret_cast<const DrawListDrawInstruction *>(instruction);
				driver->command_render_draw(p_command_buffer, draw_instruction->vertex_count, draw_instruction->instance_count, 0, 0);
				instruction_data_cursor += sizeof(DrawListDrawInstruction);
			} break;
			case DrawListInstruction::TYPE_DRAW_INDEXED: {
				const DrawListDrawIndexedInstruction *draw_indexed_instruction = reinterpret_cast<const DrawListDrawIndexedInstruction *>(instruction);
				driver->command_render_draw_indexed(p_command_buffer, draw_indexed_instruction->index_count, draw_indexed_instruction->instance_count, draw_indexed_instruction->first_index, 0, 0);
				instruction_data_cursor += sizeof(DrawListDrawIndexedInstruction);
			} break;
			case DrawListInstruction::TYPE_DRAW_INDIRECT: {
				const DrawListDrawIndirectInstruction *draw_indirect_instruction = reinterpret_cast<const DrawListDrawIndirectInstruction *>(instruction);
				driver->command_render_draw_indirect(p_command_buffer, draw_indirect_instruction->buffer, draw_indirect_instruction->offset, draw_indirect_instruction->draw_count, draw_indirect_instruction->stride);
				instruction_data_cursor += sizeof(DrawListDrawIndirectInstruction);
			} break;
			case DrawListInstruction::TYPE_DRAW_INDEXED_INDIRECT: {
				const DrawListDrawIndexedIndirectInstruction *draw_indexed_indirect_instruction = reinterpret_cast<const DrawListDrawIndexedIndirectInstruction *>(instruction);
				driver->command_render_draw_indexed_indirect(p_command_buffer, draw_indexed_indirect_instruction->buffer, draw_indexed_indirect_instruction->offset, draw_indexed_indirect_instruction->draw_count, draw_indexed_indirect_instruction->stride);
				instruction_data_cursor += sizeof(DrawListDrawIndexedIndirectInstruction);
			} break;
			case DrawListInstruction::TYPE_DRAW_INDEXED_INDIRECT_COUNT: {
				const DrawListDrawIndexedIndirectCountInstruction *count_instruction = reinterpret_cast<const DrawListDrawIndexedIndirectCountInstruction *>(instruction);
				driver->command_render_draw_indexed_indirect_count(p_command_buffer, count_instruction->buffer, count_instruction->offset, count_instruction->count_buffer, count_instruction->count_offset, count_instruction->max_draw_count, count_instruction->stride);
				instruction_data_cursor += sizeof(DrawListDrawIndexedIndirectCountInstruction);
			} break;
			case DrawListInstruction::TYPE_DRAW_MESH_TASKS: {
				const DrawListDrawMeshTasksInstruction *mesh_instruction = reinterpret_cast<const DrawListDrawMeshTasksInstruction *>(instruction);
				driver->command_render_draw_mesh_tasks(p_command_buffer, mesh_instruction->group_count[0], mesh_instruction->group_count[1], mesh_instruction->group_count[2]);
				instruction_data_cursor += sizeof(DrawListDrawMeshTasksInstruction);
			} break;
			case DrawListInstruction::TYPE_DRAW_MESH_TASKS_INDIRECT: {
				const DrawListDrawIndirectInstruction *mesh_indirect_instruction = reinterpret_cast<const DrawListDrawIndirectInstruction *>(instruction);
				driver->command_render_draw_mesh_tasks_indirect(p_command_buffer, mesh_indirect_instruction->buffer, mesh_indirect_instruction->offset, mesh_indirect_instruction->draw_count, mesh_indirect_instruction->stride);
				instruction_data_cursor += sizeof(DrawListDrawIndirectInstruction);
			} break;
			case DrawListInstruction::TYPE_EXECUTE_COMMANDS: {
				const DrawListExecuteCommandsInstruction *execute_commands_instruction = reinterpret_cast<const DrawListExecuteCommandsInstruction *>(instruction);
				driver->command_buffer_execute_secondary(p_command_buffer, execute_commands_instruction->command_buffer);
				instruction_data_cursor += sizeof(DrawListExecuteCommandsInstruction);
			} break;
			case DrawListInstruction::TYPE_NEXT_SUBPASS: {
				const DrawListNextSubpassInstruction *next_subpass_instruction = reinterpret_cast<const DrawListNextSubpassInstruction *>(instruction);
				driver->command_next_render_subpass(p_command_buffer, next_subpass_instruction->command_buffer_type);
				instruction_data_cursor += sizeof(DrawListNextSubpassInstruction);
			} break;
			case DrawListInstruction::TYPE_SET_BLEND_CONSTANTS: {
				const DrawListSetBlendConstantsInstruction *set_blend_constants_instruction = reinterpret_cast<const DrawListSetBlendConstantsInstruction *>(instruction);
				driver->command_render_set_blend_constants(p_command_buffer, set_blend_constants_instruction->color);
				instruction_data_cursor += sizeof(DrawListSetBlendConstantsInstruction);
			} break;
			case DrawListInstruction::TYPE_SET_LINE_WIDTH: {
				const DrawListSetLineWidthInstruction *set_line_width_instruction = reinterpret_cast<const DrawListSetLineWidthInstruction *>(instruction);
				driver->command_render_set_line_width(p_command_buffer, set_line_width_instruction->width);
				instruction_data_cursor += sizeof(DrawListSetLineWidthInstruction);
			} break;
			case DrawListInstruction::TYPE_SET_PUSH_CONSTANT: {
				const DrawListSetPushConstantInstruction *set_push_constant_instruction = reinterpret_cast<const DrawListSetPushConstantInstruction *>(instruction);
				const VectorView push_constant_data_view(reinterpret_cast<const uint32_t *>(set_push_constant_instruction->data()), set_push_constant_instruction->size / sizeof(uint32_t));
				driver->command_bind_push_constants(p_command_buffer, set_push_constant_instruction->shader, 0, push_constant_data_view);
				instruction_data_cursor += sizeof(DrawListSetPushConstantInstruction);
				instruction_data_cursor += set_push_constant_instruction->size;
			} break;
			case DrawListInstruction::TYPE_SET_SCISSOR: {
				const DrawListSetScissorInstruction *set_scissor_instruction = reinterpret_cast<const DrawListSetScissorInstruction *>(instruction);
				driver->command_render_set_scissor(p_command_buffer, set_scissor_instruction->rect);
				instruction_data_cursor += sizeof(DrawListSetScissorInstruction);
			} break;
			case DrawListInstruction::TYPE_SET_VIEWPORT: {
				const DrawListSetViewportInstruction *set_viewport_instruction = reinterpret_cast<const DrawListSetViewportInstruction *>(instruction);
				driver->command_render_set_viewport(p_command_buffer, set_viewport_instruction->rect);
				instruction_data_cursor += sizeof(DrawListSetViewportInstruction);
			} break;
			case DrawListInstruction::TYPE_UNIFORM_SET_PREPARE_FOR_USE: {
				const DrawListUniformSetPrepareForUseInstruction *uniform_set_prepare_for_use_instruction = reinterpret_cast<const DrawListUniformSetPrepareForUseInstruction *>(instruction);
				driver->command_uniform_set_prepare_for_use(p_command_buffer, uniform_set_prepare_for_use_instruction->uniform_set, uniform_set_prepare_for_use_instruction->shader, uniform_set_prepare_for_use_instruction->set_index);
				instruction_data_cursor += sizeof(DrawListUniformSetPrepareForUseInstruction);
			} break;
			default:
				DEV_ASSERT(false && "Unknown draw list instruction type.");
				return;
		}

		instruction_data_cursor = GRAPH_ALIGN(instruction_data_cursor);
	}
}

void RenderingDeviceGraph::_add_draw_list_begin(FramebufferCache *p_framebuffer_cache, RDD::RenderPassID p_render_pass, RDD::FramebufferID p_framebuffer, Rect2i p_region, VectorView<AttachmentOperation> p_attachment_operations, VectorView<RDD::RenderPassClearValue> p_attachment_clear_values, BitField<RDD::PipelineStageBits> p_stages, uint32_t p_breadcrumb, bool p_split_cmd_buffer) {
	DEV_ASSERT(p_attachment_operations.size() == p_attachment_clear_values.size());

	draw_instruction_list.clear();
	draw_instruction_list.index++;
	draw_instruction_list.framebuffer_cache = p_framebuffer_cache;
	draw_instruction_list.render_pass = p_render_pass;
	draw_instruction_list.framebuffer = p_framebuffer;
	draw_instruction_list.region = p_region;
	draw_instruction_list.stages = p_stages;
	draw_instruction_list.attachment_operations.resize(p_attachment_operations.size());
	draw_instruction_list.attachment_clear_values.resize(p_attachment_clear_values.size());

	for (uint32_t i = 0; i < p_attachment_operations.size(); i++) {
		draw_instruction_list.attachment_operations[i] = p_attachment_operations[i];
		draw_instruction_list.attachment_clear_values[i] = p_attachment_clear_values[i];
	}

	draw_instruction_list.split_cmd_buffer = p_split_cmd_buffer;

#if defined(DEBUG_ENABLED) || defined(DEV_ENABLED)
	draw_instruction_list.breadcrumb = p_breadcrumb;
#endif
}

void RenderingDeviceGraph::_run_secondary_command_buffer_task(const SecondaryCommandBuffer *p_secondary) {
	driver->command_buffer_begin_secondary(p_secondary->command_buffer, p_secondary->render_pass, 0, p_secondary->framebuffer);
	_run_draw_list_command(p_secondary->command_buffer, p_secondary->instruction_data.ptr(), p_secondary->instruction_data.size());
	driver->command_buffer_end(p_secondary->command_buffer);
}

void RenderingDeviceGraph::_wait_for_secondary_command_buffer_tasks() {
	for (uint32_t i = 0; i < frames[frame].secondary_command_buffers_used; i++) {
		WorkerThreadPool::TaskID &task = frames[frame].secondary_command_buffers[i].task;
		if (task != WorkerThreadPool::INVALID_TASK_ID) {
			WorkerThreadPool::get_singleton()->wait_for_task_completion(task);
			task = WorkerThreadPool::INVALID_TASK_ID;
		}
	}
}

void RenderingDeviceGraph::_run_render_commands(int32_t p_level, const RecordedCommandSort *p_sorted_commands, uint32_t p_sorted_commands_count, RDD::CommandBufferID &r_command_buffer, CommandBufferPool &r_command_buffer_pool, int32_t &r_current_label_index, int32_t &r_current_label_level) {
	for (uint32_t i = 0; i < p_sorted_commands_count; i++) {
		const uint32_t command_index = p_sorted_commands[i].index;
		const uint32_t command_data_offset = command_data_offsets[command_index];
		const RecordedCommand *command = reinterpret_cast<const RecordedCommand *>(&command_data[command_data_offset]);
		_run_label_command_change(r_command_buffer, command->label_index, p_level, false, true, &p_sorted_commands[i], p_sorted_commands_count - i, r_current_label_index, r_current_label_level);

		switch (command->type) {
			case RecordedCommand::TYPE_BOTTOM_LEVEL_ACCELERATION_STRUCTURE_BUILD: {
				const RecordedBottomLevelAccelerationStructureBuildCommand *blas_build_command = reinterpret_cast<const RecordedBottomLevelAccelerationStructureBuildCommand *>(command);
				driver->command_build_blas(r_command_buffer, blas_build_command->acceleration_structure, blas_build_command->scratch_buffer, 0);
			} break;
			case RecordedCommand::TYPE_BOTTOM_LEVEL_ACCELERATION_STRUCTURE_UPDATE: {
				const RecordedBottomLevelAccelerationStructureBuildCommand *blas_update_command = reinterpret_cast<const RecordedBottomLevelAccelerationStructureBuildCommand *>(command);
				driver->command_update_blas(r_command_buffer, blas_update_command->acceleration_structure, blas_update_command->scratch_buffer, 0);
			} break;
			case RecordedCommand::TYPE_TOP_LEVEL_ACCELERATION_STRUCTURE_BUILD: {
				const RecordedTopLevelAccelerationStructureBuildCommand *tlas_build_command = reinterpret_cast<const RecordedTopLevelAccelerationStructureBuildCommand *>(command);
				driver->command_build_tlas(r_command_buffer, tlas_build_command->acceleration_structure, tlas_build_command->scratch_buffer, 0, tlas_build_command->instance_buffer, tlas_build_command->instance_offset, tlas_build_command->instance_count);
			} break;
			case RecordedCommand::TYPE_ACCELERATION_STRUCTURE_BUILD_BATCH: {
				const RecordedAccelerationStructureBuildBatchCommand *batch_command = reinterpret_cast<const RecordedAccelerationStructureBuildBatchCommand *>(command);
				_run_acceleration_structure_build_batch(r_command_buffer, batch_command->builds(), batch_command->build_count);
			} break;
			case RecordedCommand::TYPE_FULL_BARRIER: {
				// The barrier itself is recorded with the level, from the command's stages and memory barrier.
			} break;
			case RecordedCommand::TYPE_MICROMAP_BUILD: {
				const RecordedMicromapBuildCommand *micromap_build_command = reinterpret_cast<const RecordedMicromapBuildCommand *>(command);
				driver->command_build_micromap(r_command_buffer, micromap_build_command->build);
			} break;
			case RecordedCommand::TYPE_CLUSTER_BUILD: {
				const RecordedClusterBuildCommand *cluster_build_command = reinterpret_cast<const RecordedClusterBuildCommand *>(command);
				driver->command_build_clusters(r_command_buffer, cluster_build_command->build);
			} break;
			case RecordedCommand::TYPE_BUFFER_CLEAR: {
				const RecordedBufferClearCommand *buffer_clear_command = reinterpret_cast<const RecordedBufferClearCommand *>(command);
				driver->command_clear_buffer(r_command_buffer, buffer_clear_command->buffer, buffer_clear_command->offset, buffer_clear_command->size);
			} break;
			case RecordedCommand::TYPE_BUFFER_COPY: {
				const RecordedBufferCopyCommand *buffer_copy_command = reinterpret_cast<const RecordedBufferCopyCommand *>(command);
				driver->command_copy_buffer(r_command_buffer, buffer_copy_command->source, buffer_copy_command->destination, buffer_copy_command->region);
			} break;
			case RecordedCommand::TYPE_BUFFER_GET_DATA: {
				const RecordedBufferGetDataCommand *buffer_get_data_command = reinterpret_cast<const RecordedBufferGetDataCommand *>(command);
				driver->command_copy_buffer(r_command_buffer, buffer_get_data_command->source, buffer_get_data_command->destination, buffer_get_data_command->region);
			} break;
			case RecordedCommand::TYPE_BUFFER_UPDATE: {
				const RecordedBufferUpdateCommand *buffer_update_command = reinterpret_cast<const RecordedBufferUpdateCommand *>(command);
				const RecordedBufferCopy *command_buffer_copies = buffer_update_command->buffer_copies();
				for (uint32_t j = 0; j < buffer_update_command->buffer_copies_count; j++) {
					driver->command_copy_buffer(r_command_buffer, command_buffer_copies[j].source, buffer_update_command->destination, command_buffer_copies[j].region);
				}
			} break;
			case RecordedCommand::TYPE_DRIVER_CALLBACK: {
				const RecordedDriverCallbackCommand *driver_callback_command = reinterpret_cast<const RecordedDriverCallbackCommand *>(command);
				driver_callback_command->callback(driver, r_command_buffer, driver_callback_command->userdata);
			} break;
			case RecordedCommand::TYPE_RAYTRACING_LIST: {
				const RecordedRaytracingListCommand *raytracing_list_command = reinterpret_cast<const RecordedRaytracingListCommand *>(command);
				_run_raytracing_list_command(r_command_buffer, raytracing_list_command->instruction_data(), raytracing_list_command->instruction_data_size);
			} break;
			case RecordedCommand::TYPE_COMPUTE_LIST: {
				if (driver_workarounds.avoid_compute_after_draw && workarounds_state.draw_list_found) {
					// Avoid compute after draw workaround. Refer to the comment that enables this in the Vulkan driver for more information.
					workarounds_state.draw_list_found = false;

					// Create or reuse a command buffer and finish recording the current one.
					_end_statistics_query(r_command_buffer);
					driver->command_buffer_end(r_command_buffer);

					while (r_command_buffer_pool.buffers_used >= r_command_buffer_pool.buffers.size()) {
						RDD::CommandBufferID command_buffer = driver->command_buffer_create(r_command_buffer_pool.pool);
						RDD::SemaphoreID command_semaphore = driver->semaphore_create();
						r_command_buffer_pool.buffers.push_back(command_buffer);
						r_command_buffer_pool.semaphores.push_back(command_semaphore);
					}

					// Start recording on the next usable command buffer from the pool.
					uint32_t command_buffer_index = r_command_buffer_pool.buffers_used++;
					r_command_buffer = r_command_buffer_pool.buffers[command_buffer_index];
					driver->command_buffer_begin(r_command_buffer);
				}

				const RecordedComputeListCommand *compute_list_command = reinterpret_cast<const RecordedComputeListCommand *>(command);
				_run_compute_list_command(r_command_buffer, compute_list_command->instruction_data(), compute_list_command->instruction_data_size);
			} break;
			case RecordedCommand::TYPE_DRAW_LIST: {
				if (driver_workarounds.avoid_compute_after_draw) {
					// Indicate that a draw list was encountered for the workaround.
					workarounds_state.draw_list_found = true;
				}

				const RecordedDrawListCommand *draw_list_command = reinterpret_cast<const RecordedDrawListCommand *>(command);

				if (draw_list_command->split_cmd_buffer && replay_allows_split) {
					// Create or reuse a command buffer and finish recording the current one.
					_end_statistics_query(r_command_buffer);
					driver->command_buffer_end(r_command_buffer);

					while (r_command_buffer_pool.buffers_used >= r_command_buffer_pool.buffers.size()) {
						RDD::CommandBufferID command_buffer = driver->command_buffer_create(r_command_buffer_pool.pool);
						RDD::SemaphoreID command_semaphore = driver->semaphore_create();
						r_command_buffer_pool.buffers.push_back(command_buffer);
						r_command_buffer_pool.semaphores.push_back(command_semaphore);
					}

					// Start recording on the next usable command buffer from the pool.
					uint32_t command_buffer_index = r_command_buffer_pool.buffers_used++;
					r_command_buffer = r_command_buffer_pool.buffers[command_buffer_index];
					driver->command_buffer_begin(r_command_buffer);
				}

				const VectorView clear_values(draw_list_command->clear_values(), draw_list_command->clear_values_count);
#if defined(DEBUG_ENABLED) || defined(DEV_ENABLED)
				driver->command_insert_breadcrumb(r_command_buffer, draw_list_command->breadcrumb);
#endif
				RDD::RenderPassID render_pass;
				RDD::FramebufferID framebuffer;
				if (draw_list_command->framebuffer_cache != nullptr) {
					_get_draw_list_render_pass_and_framebuffer(draw_list_command, render_pass, framebuffer);
				} else {
					render_pass = draw_list_command->render_pass;
					framebuffer = draw_list_command->framebuffer;
				}

				if (framebuffer && render_pass) {
					driver->command_begin_render_pass(r_command_buffer, render_pass, framebuffer, draw_list_command->command_buffer_type, draw_list_command->region, clear_values);
					_run_draw_list_command(r_command_buffer, draw_list_command->instruction_data(), draw_list_command->instruction_data_size);
					driver->command_end_render_pass(r_command_buffer);
				}
			} break;
			case RecordedCommand::TYPE_TEXTURE_CLEAR_COLOR: {
				const RecordedTextureClearColorCommand *texture_clear_color_command = reinterpret_cast<const RecordedTextureClearColorCommand *>(command);
				driver->command_clear_color_texture(r_command_buffer, texture_clear_color_command->texture, RDD::TEXTURE_LAYOUT_COPY_DST_OPTIMAL, texture_clear_color_command->color, texture_clear_color_command->range);
			} break;
			case RecordedCommand::TYPE_TEXTURE_CLEAR_DEPTH_STENCIL: {
				const RecordedTextureClearDepthStencilCommand *texture_clear_depth_stencil_command = reinterpret_cast<const RecordedTextureClearDepthStencilCommand *>(command);
				driver->command_clear_depth_stencil_texture(r_command_buffer, texture_clear_depth_stencil_command->texture, RDD::TEXTURE_LAYOUT_COPY_DST_OPTIMAL, texture_clear_depth_stencil_command->depth, texture_clear_depth_stencil_command->stencil, texture_clear_depth_stencil_command->range);
			} break;
			case RecordedCommand::TYPE_TEXTURE_COPY: {
				const RecordedTextureCopyCommand *texture_copy_command = reinterpret_cast<const RecordedTextureCopyCommand *>(command);
				const TextureCopy *copies = texture_copy_command->texture_copies();
				for (uint32_t j = 0; j < texture_copy_command->texture_copies_count; j++) {
					driver->command_copy_texture(r_command_buffer, copies[j].from_texture, RDD::TEXTURE_LAYOUT_COPY_SRC_OPTIMAL, texture_copy_command->to_texture, RDD::TEXTURE_LAYOUT_COPY_DST_OPTIMAL, copies[j].region);
				}
			} break;
			case RecordedCommand::TYPE_TEXTURE_GET_DATA: {
				const RecordedTextureGetDataCommand *texture_get_data_command = reinterpret_cast<const RecordedTextureGetDataCommand *>(command);
				const VectorView<RDD::BufferTextureCopyRegion> command_buffer_texture_copy_regions_view(texture_get_data_command->buffer_texture_copy_regions(), texture_get_data_command->buffer_texture_copy_regions_count);
				driver->command_copy_texture_to_buffer(r_command_buffer, texture_get_data_command->from_texture, RDD::TEXTURE_LAYOUT_COPY_SRC_OPTIMAL, texture_get_data_command->to_buffer, command_buffer_texture_copy_regions_view);
			} break;
			case RecordedCommand::TYPE_TEXTURE_RESOLVE: {
				const RecordedTextureResolveCommand *texture_resolve_command = reinterpret_cast<const RecordedTextureResolveCommand *>(command);
				driver->command_resolve_texture(r_command_buffer, texture_resolve_command->from_texture, RDD::TEXTURE_LAYOUT_RESOLVE_SRC_OPTIMAL, texture_resolve_command->src_layer, texture_resolve_command->src_mipmap, texture_resolve_command->to_texture, RDD::TEXTURE_LAYOUT_RESOLVE_DST_OPTIMAL, texture_resolve_command->dst_layer, texture_resolve_command->dst_mipmap);
			} break;
			case RecordedCommand::TYPE_TEXTURE_UPDATE: {
				const RecordedTextureUpdateCommand *texture_update_command = reinterpret_cast<const RecordedTextureUpdateCommand *>(command);
				const RecordedBufferToTextureCopy *command_buffer_to_texture_copies = texture_update_command->buffer_to_texture_copies();
				for (uint32_t j = 0; j < texture_update_command->buffer_to_texture_copies_count; j++) {
					driver->command_copy_buffer_to_texture(r_command_buffer, command_buffer_to_texture_copies[j].from_buffer, texture_update_command->to_texture, RDD::TEXTURE_LAYOUT_COPY_DST_OPTIMAL, command_buffer_to_texture_copies[j].region);
				}
			} break;
			case RecordedCommand::TYPE_CAPTURE_TIMESTAMP: {
				const RecordedCaptureTimestampCommand *texture_capture_timestamp_command = reinterpret_cast<const RecordedCaptureTimestampCommand *>(command);
				driver->command_timestamp_write(r_command_buffer, texture_capture_timestamp_command->pool, texture_capture_timestamp_command->index);
				if (texture_capture_timestamp_command->statistics_pool) {
					_end_statistics_query(r_command_buffer);
					driver->command_begin_query(r_command_buffer, texture_capture_timestamp_command->statistics_pool, texture_capture_timestamp_command->index);
					statistics_active_pool = texture_capture_timestamp_command->statistics_pool;
					statistics_active_index = texture_capture_timestamp_command->index;
				}
			} break;
			default: {
				DEV_ASSERT(false && "Unknown recorded command type.");
				return;
			}
		}
	}
}

void RenderingDeviceGraph::_run_label_command_change(RDD::CommandBufferID p_command_buffer, int32_t p_new_label_index, int32_t p_new_level, bool p_ignore_previous_value, bool p_use_label_for_empty, const RecordedCommandSort *p_sorted_commands, uint32_t p_sorted_commands_count, int32_t &r_current_label_index, int32_t &r_current_label_level) {
	if (command_label_count == 0) {
		// Ignore any label operations if no labels were pushed.
		return;
	}

	if (p_ignore_previous_value || p_new_label_index != r_current_label_index || p_new_level != r_current_label_level) {
		if (!p_ignore_previous_value && (p_use_label_for_empty || r_current_label_index >= 0 || r_current_label_level >= 0)) {
			// End the current label.
			driver->command_end_label(p_command_buffer);
		}

		String label_name;
		Color label_color;
		if (p_new_label_index >= 0) {
			const char *label_chars = &command_label_chars[command_label_offsets[p_new_label_index]];
			label_name.append_utf8(label_chars);
			label_color = command_label_colors[p_new_label_index];
		} else if (p_use_label_for_empty) {
			label_name = "Command Graph";
			label_color = Color(1, 1, 1, 1);
		} else {
			return;
		}

		// Add the level to the name.
		label_name += " (L" + itos(p_new_level) + ")";

		if (p_sorted_commands != nullptr && p_sorted_commands_count > 0) {
			// Analyze the commands in the level that have the same label to detect what type of operations are performed.
			bool copy_commands = false;
			bool compute_commands = false;
			bool draw_commands = false;
			bool custom_commands = false;
			for (uint32_t i = 0; i < p_sorted_commands_count; i++) {
				const uint32_t command_index = p_sorted_commands[i].index;
				const uint32_t command_data_offset = command_data_offsets[command_index];
				const RecordedCommand *command = reinterpret_cast<RecordedCommand *>(&command_data[command_data_offset]);
				if (command->label_index != p_new_label_index) {
					break;
				}

				switch (command->type) {
					case RecordedCommand::TYPE_BUFFER_CLEAR:
					case RecordedCommand::TYPE_BUFFER_COPY:
					case RecordedCommand::TYPE_BUFFER_GET_DATA:
					case RecordedCommand::TYPE_BUFFER_UPDATE:
					case RecordedCommand::TYPE_TEXTURE_CLEAR_COLOR:
					case RecordedCommand::TYPE_TEXTURE_CLEAR_DEPTH_STENCIL:
					case RecordedCommand::TYPE_TEXTURE_COPY:
					case RecordedCommand::TYPE_TEXTURE_GET_DATA:
					case RecordedCommand::TYPE_TEXTURE_RESOLVE:
					case RecordedCommand::TYPE_TEXTURE_UPDATE: {
						copy_commands = true;
					} break;
					case RecordedCommand::TYPE_COMPUTE_LIST: {
						compute_commands = true;
					} break;
					case RecordedCommand::TYPE_DRAW_LIST: {
						draw_commands = true;
					} break;
					case RecordedCommand::TYPE_DRIVER_CALLBACK: {
						custom_commands = true;
					} break;
					default: {
						// Ignore command.
					} break;
				}

				if (copy_commands && compute_commands && draw_commands && custom_commands) {
					// There's no more command types to find.
					break;
				}
			}

			if (copy_commands || compute_commands || draw_commands || custom_commands) {
				// Add the operations to the name.
				bool plus_after_copy = copy_commands && (compute_commands || draw_commands || custom_commands);
				bool plus_after_compute = compute_commands && (draw_commands || custom_commands);
				bool plus_after_draw = draw_commands && custom_commands;
				label_name += " (";
				label_name += copy_commands ? "Copy" : "";
				label_name += plus_after_copy ? "+" : "";
				label_name += compute_commands ? "Compute" : "";
				label_name += plus_after_compute ? "+" : "";
				label_name += draw_commands ? "Draw" : "";
				label_name += plus_after_draw ? "+" : "";
				label_name += custom_commands ? "Custom" : "";
				label_name += ")";
			}
		}

		// Start the new label.
		CharString label_name_utf8 = label_name.utf8();
		driver->command_begin_label(p_command_buffer, label_name_utf8.get_data(), label_color);

		r_current_label_index = p_new_label_index;
		r_current_label_level = p_new_level;
	}
}

void RenderingDeviceGraph::_boost_priority_for_render_commands(RecordedCommandSort *p_sorted_commands, uint32_t p_sorted_commands_count, uint32_t &r_boosted_priority) {
	if (p_sorted_commands_count == 0) {
		return;
	}

	const uint32_t boosted_priority_value = 0;
	if (r_boosted_priority > 0) {
		bool perform_sort = false;
		for (uint32_t j = 0; j < p_sorted_commands_count; j++) {
			if (p_sorted_commands[j].priority == r_boosted_priority) {
				p_sorted_commands[j].priority = boosted_priority_value;
				perform_sort = true;
			}
		}

		if (perform_sort) {
			SortArray<RecordedCommandSort> command_sorter;
			command_sorter.sort(p_sorted_commands, p_sorted_commands_count);
		}
	}

	if (p_sorted_commands[p_sorted_commands_count - 1].priority != boosted_priority_value) {
		r_boosted_priority = p_sorted_commands[p_sorted_commands_count - 1].priority;
	}
}

// Engine order (barrier-load.md). On NVIDIA GPUs before Blackwell, a queue that changes between draw, dispatch and copy
// work changes "subchannel", and the front end waits for idle at each change ("Back-to-back mixing of draw, dispatch,
// and copy calls on the same queue" is a source of WFIs: NVIDIA, Advanced API Performance: Async Compute and Overlap;
// Nsight Graphics GPU Trace, Subchannel Switches). The 9 Dec 4090 traces count about one go-idle per subchannel switch.
// Commands of one graph level are independent, so any order within a level is valid; this picks, for the whole
// frame, the order of each level's engine classes that changes class the fewest times (a shortest path over the
// levels, the state being the class the previous level ended on). Within a class the type order stays as before.
RenderingDeviceGraph::EngineClass RenderingDeviceGraph::_engine_class(RecordedCommand::Type p_type) const {
	switch (p_type) {
		case RecordedCommand::TYPE_BUFFER_CLEAR:
		case RecordedCommand::TYPE_BUFFER_COPY:
		case RecordedCommand::TYPE_BUFFER_GET_DATA:
		case RecordedCommand::TYPE_BUFFER_UPDATE:
		case RecordedCommand::TYPE_TEXTURE_COPY:
		case RecordedCommand::TYPE_TEXTURE_GET_DATA:
		case RecordedCommand::TYPE_TEXTURE_RESOLVE:
		case RecordedCommand::TYPE_TEXTURE_UPDATE:
			return ENGINE_COPY;
		case RecordedCommand::TYPE_TEXTURE_CLEAR_COLOR:
		case RecordedCommand::TYPE_TEXTURE_CLEAR_DEPTH_STENCIL:
			return driver_clears_with_copy_engine ? ENGINE_COPY : ENGINE_GRAPHICS;
		case RecordedCommand::TYPE_DRAW_LIST:
			return ENGINE_GRAPHICS;
		case RecordedCommand::TYPE_COMPUTE_LIST:
		case RecordedCommand::TYPE_RAYTRACING_LIST:
		case RecordedCommand::TYPE_BOTTOM_LEVEL_ACCELERATION_STRUCTURE_BUILD:
		case RecordedCommand::TYPE_TOP_LEVEL_ACCELERATION_STRUCTURE_BUILD:
		case RecordedCommand::TYPE_BOTTOM_LEVEL_ACCELERATION_STRUCTURE_UPDATE:
		case RecordedCommand::TYPE_ACCELERATION_STRUCTURE_BUILD_BATCH:
		case RecordedCommand::TYPE_MICROMAP_BUILD:
		case RecordedCommand::TYPE_CLUSTER_BUILD:
			return ENGINE_COMPUTE;
		case RecordedCommand::TYPE_DRIVER_CALLBACK:
			return ENGINE_CALLBACK;
		case RecordedCommand::TYPE_NONE:
		case RecordedCommand::TYPE_CAPTURE_TIMESTAMP:
		case RecordedCommand::TYPE_FULL_BARRIER:
		case RecordedCommand::TYPE_MAX:
			return ENGINE_NONE;
	}
	return ENGINE_NONE;
}

uint32_t RenderingDeviceGraph::_count_engine_switches(const LocalVector<RecordedCommandSort> &p_sorted_commands, const LocalVector<uint32_t> &p_level_starts) const {
	uint32_t switches = 0;
	EngineClass last = ENGINE_NONE;
	for (uint32_t i = 0; i < p_sorted_commands.size(); i++) {
		const RecordedCommand *command = reinterpret_cast<const RecordedCommand *>(&command_data[command_data_offsets[p_sorted_commands[i].index]]);
		const EngineClass engine = _engine_class(command->type);
		if (engine == ENGINE_NONE) {
			continue;
		}
		switches += (last != ENGINE_NONE && last != engine) ? 1 : 0;
		last = engine;
	}
	return switches;
}

void RenderingDeviceGraph::_order_levels_by_engine(LocalVector<RecordedCommandSort> &r_sorted_commands, const LocalVector<uint32_t> &p_level_starts) {
	constexpr uint32_t STATES = ENGINE_CLASS_MAX + 1; // The class the order so far ends on, or ENGINE_NONE (none yet).
	constexpr uint32_t PRIORITY_BITS = 4; // The type's own priority (PriorityTable, below 16) stays in the low bits.
	const uint32_t level_count = p_level_starts.size() > 0 ? p_level_starts.size() - 1 : 0;
	if (level_count == 0) {
		return;
	}
	// Per level: the classes present, in their default order (copy, graphics, compute, callback).
	thread_local LocalVector<uint8_t> level_masks;
	level_masks.resize(level_count);
	for (uint32_t l = 0; l < level_count; l++) {
		uint8_t mask = 0;
		for (uint32_t i = p_level_starts[l]; i < p_level_starts[l + 1]; i++) {
			const RecordedCommand *command = reinterpret_cast<const RecordedCommand *>(&command_data[command_data_offsets[r_sorted_commands[i].index]]);
			const EngineClass engine = _engine_class(command->type);
			if (engine != ENGINE_NONE) {
				mask |= 1 << engine;
			}
		}
		level_masks[l] = mask;
	}

	// Shortest path. cost[s]: fewest changes so far ending on class s. Per level and end state, the permutation and the
	// state it came from, for the walk back. A permutation is stored as its classes, two bits each, plus its length.
	struct Step {
		uint8_t from = ENGINE_NONE;
		uint8_t order = 0;
		uint8_t length = 0;
	};
	thread_local LocalVector<Step> steps;
	steps.resize(level_count * STATES);
	uint32_t cost[STATES];
	for (uint32_t s = 0; s < STATES; s++) {
		cost[s] = s == ENGINE_NONE ? 0 : UINT32_MAX;
	}
	for (uint32_t l = 0; l < level_count; l++) {
		uint32_t next_cost[STATES];
		Step *level_steps = &steps[l * STATES];
		for (uint32_t s = 0; s < STATES; s++) {
			next_cost[s] = UINT32_MAX;
			level_steps[s] = Step();
		}
		uint8_t classes[ENGINE_CLASS_MAX];
		uint8_t length = 0;
		for (uint8_t c = 0; c < ENGINE_CLASS_MAX; c++) {
			if (level_masks[l] & (1 << c)) {
				classes[length++] = c;
			}
		}
		if (length == 0) {
			// Nothing that switches: the state passes through.
			for (uint32_t s = 0; s < STATES; s++) {
				next_cost[s] = cost[s];
				level_steps[s].from = s;
			}
		} else {
			// Every permutation, the default order first (lexicographic), so ties keep the default order.
			uint8_t perm[ENGINE_CLASS_MAX];
			for (uint8_t k = 0; k < length; k++) {
				perm[k] = classes[k];
			}
			while (true) {
				uint8_t packed = 0;
				for (uint8_t k = 0; k < length; k++) {
					packed |= perm[k] << (2 * k);
				}
				const uint8_t first = perm[0];
				const uint8_t last = perm[length - 1];
				for (uint32_t s = 0; s < STATES; s++) {
					if (cost[s] == UINT32_MAX) {
						continue;
					}
					const uint32_t c = cost[s] + (length - 1) + ((s != ENGINE_NONE && s != first) ? 1 : 0);
					if (c < next_cost[last]) {
						next_cost[last] = c;
						level_steps[last].from = s;
						level_steps[last].order = packed;
						level_steps[last].length = length;
					}
				}
				// Next lexicographic permutation.
				int i = int(length) - 2;
				while (i >= 0 && perm[i] >= perm[i + 1]) {
					i--;
				}
				if (i < 0) {
					break;
				}
				int j = int(length) - 1;
				while (perm[j] <= perm[i]) {
					j--;
				}
				SWAP(perm[i], perm[j]);
				for (int a = i + 1, b = int(length) - 1; a < b; a++, b--) {
					SWAP(perm[a], perm[b]);
				}
			}
		}
		for (uint32_t s = 0; s < STATES; s++) {
			cost[s] = next_cost[s];
		}
	}

	// Walk back from the cheapest end state, writing each level's class ranks into the priorities, then sort each level.
	uint32_t state = 0;
	for (uint32_t s = 1; s < STATES; s++) {
		if (cost[s] < cost[state]) {
			state = s;
		}
	}
	SortArray<RecordedCommandSort> command_sorter;
	for (int64_t l = int64_t(level_count) - 1; l >= 0; l--) {
		const Step step = steps[l * STATES + state];
		uint8_t rank[ENGINE_CLASS_MAX] = {};
		for (uint8_t k = 0; k < step.length; k++) {
			rank[(step.order >> (2 * k)) & 3] = k + 1;
		}
		const uint32_t start = p_level_starts[l];
		const uint32_t count = p_level_starts[l + 1] - start;
		for (uint32_t i = start; i < start + count; i++) {
			const RecordedCommand *command = reinterpret_cast<const RecordedCommand *>(&command_data[command_data_offsets[r_sorted_commands[i].index]]);
			const EngineClass engine = _engine_class(command->type);
			const uint32_t own = r_sorted_commands[i].priority & ((1 << PRIORITY_BITS) - 1);
			// Timestamps and full barriers first, as the type order has them (they are alone in their level).
			r_sorted_commands[i].priority = (engine == ENGINE_NONE ? 0 : uint32_t(rank[engine]) << PRIORITY_BITS) | own;
		}
		if (count > 1) {
			command_sorter.sort(&r_sorted_commands[start], count);
		}
		state = step.from;
	}
}

void RenderingDeviceGraph::_group_barriers_for_render_commands(RDD::CommandBufferID p_command_buffer, const RecordedCommandSort *p_sorted_commands, uint32_t p_sorted_commands_count, bool p_full_memory_barrier, BarrierGroup &r_barrier_group, bool p_async_queue) {
	if (!driver_honors_barriers) {
		return;
	}

	bool split = false;
	for (uint32_t i = 0; i < p_sorted_commands_count && !p_full_memory_barrier && !p_async_queue && !split; i++) {
		split = reinterpret_cast<const RecordedCommand *>(&command_data[command_data_offsets[p_sorted_commands[i].index]])->split_barriers;
	}
	if (split) {
		// What vertex work reads first: a texture's transition may follow a slice's, and all of one texture's are in one part.
		_record_barriers_part(p_command_buffer, p_sorted_commands, p_sorted_commands_count, false, r_barrier_group, false, BARRIER_PART_PRE_RASTER);
		_record_barriers_part(p_command_buffer, p_sorted_commands, p_sorted_commands_count, false, r_barrier_group, false, BARRIER_PART_REST);
	} else {
		_record_barriers_part(p_command_buffer, p_sorted_commands, p_sorted_commands_count, p_full_memory_barrier, r_barrier_group, p_async_queue, BARRIER_PART_ALL);
	}
}

void RenderingDeviceGraph::_record_barriers_part(RDD::CommandBufferID p_command_buffer, const RecordedCommandSort *p_sorted_commands, uint32_t p_sorted_commands_count, bool p_full_memory_barrier, BarrierGroup &r_barrier_group, bool p_async_queue, BarrierPart p_part) {
	const bool pre_raster_part = p_part == BARRIER_PART_PRE_RASTER;

	r_barrier_group.clear();
	r_barrier_group.src_stages = RDD::PIPELINE_STAGE_TOP_OF_PIPE_BIT;
	r_barrier_group.dst_stages = RDD::PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT;

	for (uint32_t i = 0; i < p_sorted_commands_count; i++) {
		const uint32_t command_index = p_sorted_commands[i].index;
		const uint32_t command_data_offset = command_data_offsets[command_index];
		const RecordedCommand *command = reinterpret_cast<RecordedCommand *>(&command_data[command_data_offset]);

#if PRINT_COMMAND_RECORDING
		print_line(vformat("Grouping barriers for #%d", command_index));
#endif

		if (pre_raster_part && !command->split_barriers) {
			continue;
		}
		const auto in_part = [&](bool p_pre_raster) {
			return p_part == BARRIER_PART_ALL || p_pre_raster == pre_raster_part;
		};

		// Merge command's stage bits with the barrier group.
		if (in_part(false)) {
			r_barrier_group.src_stages = r_barrier_group.src_stages | command->previous_stages;
			r_barrier_group.dst_stages = r_barrier_group.dst_stages | command->next_stages;
		}
		if (command->split_barriers && in_part(true)) {
			r_barrier_group.src_stages = r_barrier_group.src_stages | command->pre_raster_previous_stages;
			r_barrier_group.dst_stages = r_barrier_group.dst_stages | command->self_stages | command->next_stages;
			r_barrier_group.memory_barrier.src_access = r_barrier_group.memory_barrier.src_access | command->pre_raster_memory_barrier.src_access;
			r_barrier_group.memory_barrier.dst_access = r_barrier_group.memory_barrier.dst_access | command->pre_raster_memory_barrier.dst_access;
		}

		// Merge command's memory barrier bits with the barrier group.
		if (in_part(false)) {
			r_barrier_group.memory_barrier.src_access = r_barrier_group.memory_barrier.src_access | command->memory_barrier.src_access;
			r_barrier_group.memory_barrier.dst_access = r_barrier_group.memory_barrier.dst_access | command->memory_barrier.dst_access;
		}

		// Gather texture barriers.
		for (int32_t j = 0; j < command->normalization_barrier_count; j++) {
			const RecordedBarrier<RDD::TextureBarrier> &recorded_barrier = command_normalization_barriers[command->normalization_barrier_index + j];
			if (!in_part(recorded_barrier.pre_raster)) {
				continue;
			}
			r_barrier_group.normalization_barriers.push_back(recorded_barrier);
#if PRINT_COMMAND_RECORDING
			print_line(vformat("Normalization Barrier #%d", r_barrier_group.normalization_barriers.size() - 1));
#endif
		}

		for (int32_t j = 0; j < command->transition_barrier_count; j++) {
			const RecordedBarrier<RDD::TextureBarrier> &recorded_barrier = command_transition_barriers[command->transition_barrier_index + j];
			if (!in_part(recorded_barrier.pre_raster)) {
				continue;
			}
			r_barrier_group.transition_barriers.push_back(recorded_barrier);
#if PRINT_COMMAND_RECORDING
			print_line(vformat("Transition Barrier #%d", r_barrier_group.transition_barriers.size() - 1));
#endif
		}

#if USE_BUFFER_BARRIERS
		// Gather buffer barriers.
		for (int32_t j = 0; j < command->buffer_barrier_count; j++) {
			const RecordedBarrier<RDD::BufferBarrier> &recorded_barrier = command_buffer_barriers[command->buffer_barrier_index + j];
			if (!in_part(recorded_barrier.pre_raster)) {
				continue;
			}
			r_barrier_group.buffer_barriers.push_back(recorded_barrier);
		}
#endif

		// Gather acceleration structure barriers.
		for (int32_t j = 0; j < command->acceleration_structure_barrier_count; j++) {
			const RecordedBarrier<RDD::AccelerationStructureBarrier> &recorded_barrier = command_acceleration_structure_barriers[command->acceleration_structure_barrier_index + j];
			if (!in_part(recorded_barrier.pre_raster)) {
				continue;
			}
			r_barrier_group.acceleration_structure_barriers.push_back(recorded_barrier);
		}
	}

	if (p_full_memory_barrier) {
		r_barrier_group.src_stages = RDD::PIPELINE_STAGE_ALL_COMMANDS_BIT;
		r_barrier_group.dst_stages = RDD::PIPELINE_STAGE_ALL_COMMANDS_BIT;
		r_barrier_group.memory_barrier.src_access = RDD::BARRIER_ACCESS_MEMORY_READ_BIT | RDD::BARRIER_ACCESS_MEMORY_WRITE_BIT;
		r_barrier_group.memory_barrier.dst_access = RDD::BARRIER_ACCESS_MEMORY_READ_BIT | RDD::BARRIER_ACCESS_MEMORY_WRITE_BIT;
	}

	if (p_async_queue) {
		// On the async compute queue the graph's stages and accesses may name graphics work (the previous user of an
		// image was a draw), which a compute queue's barriers cannot. All commands with generic memory accesses keep
		// the same dependency; layouts and subresources are kept.
		const BitField<RDD::BarrierAccessBits> any_write = RDD::BARRIER_ACCESS_MEMORY_WRITE_BIT;
		const BitField<RDD::BarrierAccessBits> any_access = RDD::BARRIER_ACCESS_MEMORY_READ_BIT | RDD::BARRIER_ACCESS_MEMORY_WRITE_BIT;
		r_barrier_group.src_stages = RDD::PIPELINE_STAGE_ALL_COMMANDS_BIT;
		r_barrier_group.dst_stages = RDD::PIPELINE_STAGE_ALL_COMMANDS_BIT;
		if (!r_barrier_group.memory_barrier.src_access.is_empty() || !r_barrier_group.memory_barrier.dst_access.is_empty()) {
			r_barrier_group.memory_barrier.src_access = any_write;
			r_barrier_group.memory_barrier.dst_access = any_access;
		}
		for (RDD::TextureBarrier &barrier : r_barrier_group.normalization_barriers) {
			barrier.src_access = any_write;
			barrier.dst_access = any_access;
		}
		for (RDD::TextureBarrier &barrier : r_barrier_group.transition_barriers) {
			barrier.src_access = any_write;
			barrier.dst_access = any_access;
		}
#if USE_BUFFER_BARRIERS
		for (RDD::BufferBarrier &barrier : r_barrier_group.buffer_barriers) {
			barrier.src_access = any_write;
			barrier.dst_access = any_access;
		}
#endif
		for (RDD::AccelerationStructureBarrier &barrier : r_barrier_group.acceleration_structure_barriers) {
			barrier.src_access = any_write;
			barrier.dst_access = any_access;
		}
	}

	const bool is_memory_barrier_empty = r_barrier_group.memory_barrier.src_access.is_empty() && r_barrier_group.memory_barrier.dst_access.is_empty();
	const bool are_texture_barriers_empty = r_barrier_group.normalization_barriers.is_empty() && r_barrier_group.transition_barriers.is_empty();
#if USE_BUFFER_BARRIERS
	const bool are_buffer_barriers_empty = r_barrier_group.buffer_barriers.is_empty();
#else
	const bool are_buffer_barriers_empty = true;
#endif
	const bool are_acceleration_structure_barriers_empty = r_barrier_group.acceleration_structure_barriers.is_empty();
	if (is_memory_barrier_empty && are_texture_barriers_empty && are_buffer_barriers_empty && are_acceleration_structure_barriers_empty) {
		// Commands don't require synchronization.
		return;
	}

	const VectorView<RDD::MemoryAccessBarrier> memory_barriers = !is_memory_barrier_empty ? r_barrier_group.memory_barrier : VectorView<RDD::MemoryAccessBarrier>();
	const VectorView<RDD::TextureBarrier> texture_barriers = r_barrier_group.normalization_barriers.is_empty() ? r_barrier_group.transition_barriers : r_barrier_group.normalization_barriers;
#if USE_BUFFER_BARRIERS
	const VectorView<RDD::BufferBarrier> buffer_barriers = !are_buffer_barriers_empty ? r_barrier_group.buffer_barriers : VectorView<RDD::BufferBarrier>();
#else
	const VectorView<RDD::BufferBarrier> buffer_barriers = VectorView<RDD::BufferBarrier>();
#endif
	const VectorView<RDD::AccelerationStructureBarrier> acceleration_structure_barriers = !are_acceleration_structure_barriers_empty ? r_barrier_group.acceleration_structure_barriers : VectorView<RDD::AccelerationStructureBarrier>();

	driver->command_pipeline_barrier(p_command_buffer, r_barrier_group.src_stages, r_barrier_group.dst_stages, memory_barriers, buffer_barriers, texture_barriers, acceleration_structure_barriers);
	constexpr int64_t SHADING_STAGES = RDD::PIPELINE_STAGE_FRAGMENT_SHADER_BIT | RDD::PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | RDD::PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT | RDD::PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | RDD::PIPELINE_STAGE_ALL_GRAPHICS_BIT | RDD::PIPELINE_STAGE_ALL_COMMANDS_BIT;
	if (int64_t(r_barrier_group.src_stages) & SHADING_STAGES) {
		const bool holds_vertices = int64_t(_stages_after_pre_raster(r_barrier_group.dst_stages)) != int64_t(r_barrier_group.dst_stages) || r_barrier_group.dst_stages.has_flag(RDD::PIPELINE_STAGE_ALL_GRAPHICS_BIT) || r_barrier_group.dst_stages.has_flag(RDD::PIPELINE_STAGE_ALL_COMMANDS_BIT);
		perf_feature_add(PERF_SHADING_BARRIERS, 1);
		perf_feature_add(PERF_SHADING_BARRIERS_VERTEX, holds_vertices ? 1 : 0);
	}
	if (census_period > 0 && p_sorted_commands_count > 0) {
		// Attributed to the level's first command (its label).
		const RecordedCommand *first = reinterpret_cast<const RecordedCommand *>(&command_data[command_data_offsets[p_sorted_commands[0].index]]);
		const String label = _census_label(first->label_index) + (first->type == RecordedCommand::TYPE_COMPUTE_LIST ? " [compute]" : (first->type == RecordedCommand::TYPE_DRAW_LIST ? " [draw]" : " [other]"));
		MutexLock lock(census_mutex);
		CensusRow &row = census_rows[label];
		row.barrier_calls += 1;
		row.full_barrier_calls += p_full_memory_barrier ? 1 : 0;
	}

	bool separate_texture_barriers = !r_barrier_group.normalization_barriers.is_empty() && !r_barrier_group.transition_barriers.is_empty();
	if (separate_texture_barriers) {
		driver->command_pipeline_barrier(p_command_buffer, r_barrier_group.src_stages, r_barrier_group.dst_stages, VectorView<RDD::MemoryAccessBarrier>(), VectorView<RDD::BufferBarrier>(), r_barrier_group.transition_barriers, VectorView<RDD::AccelerationStructureBarrier>());
	}
}

// Parallel recording. Segments shorter than this many recorded bytes are not worth a command buffer and a task of
// their own: a draw with its binds is roughly 100 to 200 bytes, so this is a few hundred draws.
static constexpr uint64_t PARALLEL_RECORDING_MIN_SEGMENT_BYTES = 32 * 1024;
static constexpr uint32_t PARALLEL_RECORDING_MAX_SEGMENTS = 8;
// Pieces of acceleration structure batches that begin a submission in one frame; any more join the one before them.
static constexpr uint32_t BATCH_PIECES_MAX = 16;
// Fixed cost of any command besides its instruction stream (barrier gathering, label checks, the call itself).
static constexpr uint64_t PARALLEL_RECORDING_COMMAND_BYTES = 64;

bool RenderingDeviceGraph::_record_planned_frame(LocalVector<RecordedCommandSort> &r_sorted_commands, LocalVector<uint32_t> &r_level_starts, bool p_full_barriers, RDD::CommandBufferID p_main_command_buffer, CommandBufferPool &r_command_buffer_pool) {
	r_command_buffer_pool.parallel_buffers_used = 0;
	r_command_buffer_pool.submit_buffers.clear();
	r_command_buffer_pool.submissions.clear();
	r_command_buffer_pool.early_groups = 0;
	r_command_buffer_pool.prefix_group = -1;
	r_command_buffer_pool.async_batch_buffers_used = 0;
	if (!parallel_recording && !async_compute) {
		return false;
	}
	if (!command_queue_family || driver_workarounds.avoid_compute_after_draw) {
		// The workaround splits command buffers mid-frame itself.
		return false;
	}
#if defined(DEBUG_ENABLED) || defined(DEV_ENABLED)
	if (Engine::get_singleton()->is_accurate_breadcrumbs_enabled()) {
		// Accurate breadcrumbs need one recording order (the setting exists only in debug builds).
		return false;
	}
#endif

	// Async groups (async-sky.md): the frame's first acceleration structure build batch marked async, and the commands
	// recorded in the async scope. -1 for commands on the main queue.
	thread_local LocalVector<int8_t> command_groups;
	thread_local LocalVector<uint32_t> command_levels;
	bool group_used[ASYNC_GROUP_MAX] = {};
	if (async_compute) {
		command_groups.resize(command_count);
		memset(command_groups.ptr(), -1, command_count);
		for (uint32_t i = 0; i < r_sorted_commands.size(); i++) {
			const RecordedCommand *command = reinterpret_cast<const RecordedCommand *>(&command_data[command_data_offsets[r_sorted_commands[i].index]]);
			if (command->type != RecordedCommand::TYPE_ACCELERATION_STRUCTURE_BUILD_BATCH) {
				continue;
			}
			// With every piece of it: they follow it before any other batch, which waits for them.
			const RecordedAccelerationStructureBuildBatchCommand *batch_command = reinterpret_cast<const RecordedAccelerationStructureBuildBatchCommand *>(command);
			if (group_used[ASYNC_GROUP_AS_BATCH] && !batch_command->new_submission) {
				break;
			}
			if (batch_command->async_compute) {
				command_groups[r_sorted_commands[i].index] = ASYNC_GROUP_AS_BATCH;
				group_used[ASYNC_GROUP_AS_BATCH] = true;
			}
		}
		for (const AsyncScopeCommand &scope_command : async_scope_commands) {
			if (command_groups[scope_command.command_index] < 0) {
				command_groups[scope_command.command_index] = scope_command.group;
				group_used[scope_command.group] = true;
			}
		}
	}

	// Each group forks after the last main queue level any of its commands depends on, and joins before the first main
	// queue level that depends on any of them (level values are longest paths, so a group's own chain stays inside).
	// A group whose join would come before its fork (a main queue command between two of its commands, a timestamp
	// inside it) or that depends on the other group stays on the main queue this frame; the others are checked again
	// without it.
	uint32_t group_fork[ASYNC_GROUP_MAX] = {};
	uint32_t group_join[ASYNC_GROUP_MAX] = {};
	bool any_group = false;
	command_levels.clear();
	bool any_used = false;
	for (uint32_t g = 0; g < ASYNC_GROUP_MAX; g++) {
		any_used = any_used || group_used[g];
	}
	// Each group's fork (the level after its last main queue producer) and join (the level of its first main queue
	// reader), and whether it depends on another group.
	int32_t producer_by_group[ASYNC_GROUP_MAX][2] = {}; // The last edge into it from another group, for the stats.
	int32_t fork_by[ASYNC_GROUP_MAX] = {};
	int32_t join_by[ASYNC_GROUP_MAX] = {};
	// The stats' details, for two frames in a row: some passes take turns by even and odd frames.
	const bool stats_details_frame = stats_overlap_details && (stats_frames + 1) % stats_interval <= 1;
	const auto find_forks_and_joins = [&](bool *r_group_valid) {
		for (uint32_t g = 0; g < ASYNC_GROUP_MAX; g++) {
			group_fork[g] = 0;
			group_join[g] = UINT32_MAX;
			r_group_valid[g] = group_used[g];
		}
		for (uint32_t i = 0; i < command_count; i++) {
			const RecordedCommand *command = reinterpret_cast<const RecordedCommand *>(&command_data[command_data_offsets[i]]);
			const int32_t from_group = command_groups[i];
			int32_t adjacency_list_index = command->adjacent_command_list_index;
			while (adjacency_list_index >= 0) {
				const RecordedCommandListNode &node = command_list_nodes[adjacency_list_index];
				const int32_t to_group = command_groups[node.command_index];
				if (from_group != to_group) {
					if (from_group >= 0 && to_group >= 0) {
						r_group_valid[to_group] = false;
						producer_by_group[to_group][0] = i;
						producer_by_group[to_group][1] = node.command_index;
					} else if (to_group >= 0) {
						if (command_levels[i] + 1 > group_fork[to_group]) {
							group_fork[to_group] = command_levels[i] + 1;
							fork_by[to_group] = i;
						}
					} else {
						if (command_levels[node.command_index] < group_join[from_group]) {
							group_join[from_group] = command_levels[node.command_index];
							join_by[from_group] = node.command_index;
						}
					}
				}
				adjacency_list_index = node.next_list_index;
			}
		}
	};
	if (any_used) {
		command_levels.resize(command_count);
		for (uint32_t i = 0; i < r_sorted_commands.size(); i++) {
			command_levels[r_sorted_commands[i].index] = r_sorted_commands[i].level;
		}
		for (uint32_t attempt = 0; attempt <= ASYNC_GROUP_MAX; attempt++) {
			bool group_valid[ASYNC_GROUP_MAX];
			find_forks_and_joins(group_valid);
			bool changed = false;
			for (uint32_t g = 0; g < ASYNC_GROUP_MAX; g++) {
				if (group_used[g] && (!group_valid[g] || group_fork[g] > group_join[g])) {
					group_used[g] = false;
					changed = true;
					perf_feature_add(PERF_ASYNC_KEPT, 1);
					if (stats_details_frame) {
						const auto label_of = [&](int32_t p_index) -> String {
							const RecordedCommand *command = reinterpret_cast<const RecordedCommand *>(&command_data[command_data_offsets[p_index]]);
							return vformat("%s (command %d, type %d, level %d, group %d)", command->label_index >= 0 ? String::utf8(&command_label_chars[command_label_offsets[command->label_index]]) : String("?"), p_index, command->type, command_levels[p_index], command_groups[p_index]);
						};
						if (!group_valid[g]) {
							print_line(vformat("Render graph async group %d kept on the main queue: %s waits for %s, on another async queue.", g, label_of(producer_by_group[g][1]), label_of(producer_by_group[g][0])));
						} else {
							print_line(vformat("Render graph async group %d kept on the main queue: it waits for %s, after %s waits for it.", g, label_of(fork_by[g]), label_of(join_by[g])));
						}
					}
					for (uint32_t i = 0; i < command_count; i++) {
						if (command_groups[i] == int8_t(g)) {
							command_groups[i] = -1;
						}
					}
				}
			}
			if (!changed) {
				break;
			}
		}
		for (uint32_t g = 0; g < ASYNC_GROUP_MAX; g++) {
			any_group = any_group || group_used[g];
		}
	}

	// Filling the async windows (async-lighting.md, list scheduling): main queue commands that lead to no async group,
	// even through others, have slack before the groups' forks. They move after the latest fork, and every main command
	// is leveled again as its longest path from them, so the main queue has that work beside the groups instead of
	// running it before their forks (the depth pre-pass beside the fog, which forks after the shadows). Commands that
	// lead to a group keep their levels, so the forks stay; readers of the groups only move later, so the joins only move
	// later. Timestamps, callbacks and full barriers keep their place, as do commands nothing reads this frame. Barriers
	// were recorded with each command in program order, and every edge still runs forward, so they stay valid.
	uint32_t fill_moved = 0;
	if (any_group && async_fill) {
		uint32_t latest_fork = 0;
		for (uint32_t g = 0; g < ASYNC_GROUP_MAX; g++) {
			if (group_used[g] && group_fork[g] < group_join[g]) {
				latest_fork = MAX(latest_fork, group_fork[g]);
			}
		}
		if (latest_fork > 0) {
			thread_local LocalVector<uint8_t> leads_to_group;
			thread_local LocalVector<uint32_t> new_levels;
			leads_to_group.resize(command_count);
			memset(leads_to_group.ptr(), 0, command_count);
			new_levels.resize(command_count);
			// Sorted commands are in level order: walking them backwards visits every reader before what it reads.
			for (int64_t k = int64_t(r_sorted_commands.size()) - 1; k >= 0; k--) {
				const int32_t index = r_sorted_commands[k].index;
				const RecordedCommand *command = reinterpret_cast<const RecordedCommand *>(&command_data[command_data_offsets[index]]);
				bool leads = command_groups[index] >= 0;
				bool has_reader = false;
				int32_t adjacency_list_index = command->adjacent_command_list_index;
				while (adjacency_list_index >= 0) {
					const RecordedCommandListNode &node = command_list_nodes[adjacency_list_index];
					leads = leads || leads_to_group[node.command_index];
					has_reader = true;
					adjacency_list_index = node.next_list_index;
				}
				leads_to_group[index] = leads;
				new_levels[index] = command_levels[index];
				const bool pinned = command->type == RecordedCommand::TYPE_CAPTURE_TIMESTAMP || command->type == RecordedCommand::TYPE_DRIVER_CALLBACK || command->type == RecordedCommand::TYPE_FULL_BARRIER;
				// Quiet windows (frame-graph.md): only draws move beside the groups. A copy or a dispatch there makes the main
				// queue wait for idle while the async queue runs compute, and on NVIDIA that waits for the async dispatch
				// in flight to drain ("WFIs during simultaneous compute on both queues can result in synchronization across
				// the workloads", NVIDIA Advanced API Performance: Async Compute and Overlap).
				const bool movable = !async_quiet || command->type == RecordedCommand::TYPE_DRAW_LIST;
				if (!leads && !pinned && movable && has_reader && command_levels[index] < latest_fork) {
					new_levels[index] = latest_fork;
					fill_moved++;
				}
			}
			if (fill_moved > 0) {
				// Level again forward: a command comes after all it reads.
				for (uint32_t k = 0; k < r_sorted_commands.size(); k++) {
					const int32_t index = r_sorted_commands[k].index;
					const RecordedCommand *command = reinterpret_cast<const RecordedCommand *>(&command_data[command_data_offsets[index]]);
					int32_t adjacency_list_index = command->adjacent_command_list_index;
					while (adjacency_list_index >= 0) {
						const RecordedCommandListNode &node = command_list_nodes[adjacency_list_index];
						new_levels[node.command_index] = MAX(new_levels[node.command_index], new_levels[index] + 1);
						adjacency_list_index = node.next_list_index;
					}
				}
				for (uint32_t k = 0; k < r_sorted_commands.size(); k++) {
					const int32_t index = r_sorted_commands[k].index;
					DEV_ASSERT(!leads_to_group[index] || new_levels[index] == command_levels[index]);
					command_levels[index] = new_levels[index];
					r_sorted_commands[k].level = new_levels[index];
				}
				r_sorted_commands.sort();
				r_level_starts.clear();
				for (uint32_t i = 0; i < r_sorted_commands.size(); i++) {
					if (i == 0 || r_sorted_commands[i].level != r_sorted_commands[i - 1].level) {
						r_level_starts.push_back(i);
					}
				}
				r_level_starts.push_back(r_sorted_commands.size());
				if (engine_order) {
					// New levels: order them for the fewest engine changes again.
					_order_levels_by_engine(r_sorted_commands, r_level_starts);
				}
				bool group_valid[ASYNC_GROUP_MAX];
				find_forks_and_joins(group_valid);
			}
		}
	}

	// Structure builds nothing runs beside (frame-graph.md, "Structure builds with nothing beside them"): on the async queue
	// they would only add two semaphores and two more submissions to a frame whose main queue waits for them. Copies
	// and dispatches do not count: beside async compute they wait for it on NVIDIA. No group depends on another here,
	// so the others keep their forks and joins.
	bool builds_kept = false;
	if (async_builds_beside_draws && group_used[ASYNC_GROUP_AS_BATCH]) {
		bool any_draw = false;
		for (uint32_t i = 0; i < command_count && !any_draw; i++) {
			const RecordedCommand *command = reinterpret_cast<const RecordedCommand *>(&command_data[command_data_offsets[i]]);
			any_draw = command->type == RecordedCommand::TYPE_DRAW_LIST && command_groups[i] < 0 && command_levels[i] >= group_fork[ASYNC_GROUP_AS_BATCH] && command_levels[i] < group_join[ASYNC_GROUP_AS_BATCH];
		}
		if (!any_draw) {
			builds_kept = true;
			group_used[ASYNC_GROUP_AS_BATCH] = false;
			any_group = false;
			for (uint32_t i = 0; i < command_count; i++) {
				if (command_groups[i] == int8_t(ASYNC_GROUP_AS_BATCH)) {
					command_groups[i] = -1;
				}
			}
			for (uint32_t g = 0; g < ASYNC_GROUP_MAX; g++) {
				any_group = any_group || group_used[g];
			}
		}
	}

	// Frame overlap (async-frame-overlap.md): a group no main queue command of this frame feeds can start at the
	// previous frame's tail (its upscale, Ray Reconstruction and post) instead of after it, as RTXPT 1.9's async prefix
	// does, when it touches nothing that tail used, nor anything a group of that frame still running after the tail
	// began on another queue used (a group on its own queue runs after that frame's same group anyway).
	// A group fed only by the frame's leading buffer copies (the sky's uniforms, at level 0: nothing before them) starts
	// early too: those copies move into a prefix on the group's queue, after the previous frame's tail began, and the
	// first main queue submission waits for the prefix (a few copies). All such groups share one queue.
	uint8_t early_mask = 0;
	thread_local LocalVector<uint8_t> hoisted;
	thread_local LocalVector<uint32_t> producers;
	hoisted.clear();
	int8_t prefix_group = -1;
	char early_reason[ASYNC_GROUP_MAX] = {}; // For the RD_GRAPH_STATS=2 print: why a group did not start early.
	if (any_group && frame_overlap && previous_tail_valid) {
		const uint32_t previous = tracker_set_current ^ 1;
		// Full barriers order untracked memory (acceleration structure inputs, scratch); the sky's passes and the
		// buffers they read are all tracked, so their edges from a full barrier don't hold them back (a detached sky
		// is already left out of what a barrier waits for). A copy is a leading one when only full barriers come
		// before it.
		thread_local LocalVector<uint8_t> tracked_predecessor;
		tracked_predecessor.resize(command_count);
		memset(tracked_predecessor.ptr(), 0, command_count);
		for (uint32_t i = 0; i < command_count; i++) {
			const RecordedCommand *command = reinterpret_cast<const RecordedCommand *>(&command_data[command_data_offsets[i]]);
			if (command->type == RecordedCommand::TYPE_FULL_BARRIER) {
				continue;
			}
			for (int32_t a = command->adjacent_command_list_index; a >= 0; a = command_list_nodes[a].next_list_index) {
				tracked_predecessor[command_list_nodes[a].command_index] = 1;
			}
		}
		for (uint32_t g = 0; g < ASYNC_GROUP_MAX; g++) {
			if (!group_used[g]) {
				continue;
			}
			producers.clear();
			const bool sky_group = g == ASYNC_GROUP_SCOPE_SKY_SCREEN || g == ASYNC_GROUP_SCOPE;
			if (group_fork[g] != 0) {
				if (prefix_group >= 0 && group_lanes[prefix_group] != group_lanes[g]) {
					continue;
				}
				bool hoistable = true;
				for (uint32_t i = 0; i < command_count && hoistable; i++) {
					if (command_groups[i] >= 0) {
						continue;
					}
					const RecordedCommand *command = reinterpret_cast<const RecordedCommand *>(&command_data[command_data_offsets[i]]);
					for (int32_t a = command->adjacent_command_list_index; a >= 0; a = command_list_nodes[a].next_list_index) {
						if (command_groups[command_list_nodes[a].command_index] == int8_t(g)) {
							if (sky_group && command->type == RecordedCommand::TYPE_FULL_BARRIER) {
								break;
							}
							const bool copy = command->type == RecordedCommand::TYPE_BUFFER_UPDATE || command->type == RecordedCommand::TYPE_BUFFER_CLEAR || command->type == RecordedCommand::TYPE_BUFFER_COPY;
							const bool leading = !tracked_predecessor[i] && (sky_group || command_levels[i] == 0);
							hoistable = copy && leading && i < command_tail_conflict.size() && !command_tail_conflict[i];
							early_reason[g] = !copy ? 'p' : (!leading ? 'l' : (hoistable ? 0 : 'c'));
							producers.push_back(i);
							break;
						}
					}
				}
				if (!hoistable) {
					continue;
				}
			}
			bool conflict = false;
			for (ResourceTracker *tracker : group_trackers[tracker_set_current][g]) {
				if (tail_trackers[previous].has(tracker) || tracker->settled_write_frame == tracking_frame) {
					conflict = true;
					early_reason[g] = 't';
					break;
				}
				for (uint32_t h = 0; h < ASYNC_GROUP_MAX && !conflict; h++) {
					if ((previous_late_groups & (1u << h)) && group_lanes[h] != group_lanes[g] && group_trackers[previous][h].has(tracker)) {
						conflict = true;
						early_reason[g] = char('0' + h);
					}
				}
				if (conflict) {
					break;
				}
			}
			if (!conflict) {
				early_mask |= 1u << g;
				if (!producers.is_empty()) {
					if (hoisted.is_empty()) {
						hoisted.resize(command_count);
						memset(hoisted.ptr(), 0, command_count);
					}
					for (uint32_t i : producers) {
						hoisted[i] = 1;
					}
					prefix_group = prefix_group >= 0 ? prefix_group : int8_t(g);
				}
			}
		}
	}

	// Quiet windows: a group forks only after the run of main queue levels right after its fork that hold no draw
	// (frame setup copies, instance state dispatches), so those run before the async work instead of syncing with it.
	// Group commands never read main queue commands at or after their fork, so a later fork keeps every edge.
	if (any_group && async_quiet) {
		for (uint32_t g = 0; g < ASYNC_GROUP_MAX; g++) {
			if (!group_used[g] || (early_mask & (1u << g))) {
				continue;
			}
			uint32_t fork = group_fork[g];
			// The level ordinal holding level value fork (values can skip after the fill).
			uint32_t l = 0;
			while (l + 1 < r_level_starts.size() && r_sorted_commands[r_level_starts[l]].level < fork) {
				l++;
			}
			while (l + 1 < r_level_starts.size() && r_sorted_commands[r_level_starts[l]].level == fork && fork < group_join[g]) {
				bool any_main = false;
				bool any_draw = false;
				for (uint32_t i = r_level_starts[l]; i < r_level_starts[l + 1]; i++) {
					const int32_t index = r_sorted_commands[i].index;
					if (command_groups[index] >= 0) {
						continue;
					}
					const RecordedCommand *command = reinterpret_cast<const RecordedCommand *>(&command_data[command_data_offsets[index]]);
					any_main = true;
					const bool quiet_type = command->type == RecordedCommand::TYPE_COMPUTE_LIST || command->type == RecordedCommand::TYPE_BUFFER_CLEAR || command->type == RecordedCommand::TYPE_BUFFER_COPY || command->type == RecordedCommand::TYPE_BUFFER_UPDATE || command->type == RecordedCommand::TYPE_TEXTURE_CLEAR_COLOR || command->type == RecordedCommand::TYPE_TEXTURE_CLEAR_DEPTH_STENCIL || command->type == RecordedCommand::TYPE_TEXTURE_COPY || command->type == RecordedCommand::TYPE_TEXTURE_UPDATE;
					any_draw = any_draw || !quiet_type;
				}
				if (!any_main || any_draw) {
					break;
				}
				l++;
				fork = l + 1 < r_level_starts.size() ? r_sorted_commands[r_level_starts[l]].level : fork + 1;
			}
			fork = MIN(fork, group_join[g]);
			if (fork != group_fork[g]) {
				stats_quiet_levels += fork - group_fork[g];
				group_fork[g] = fork;
			}
		}
	}

	if (stats_logging) {
		stats_fill_moved += fill_moved;
		stats_builds_kept += builds_kept ? 1 : 0;
		bool scope_used = false;
		for (const AsyncScopeCommand &scope_command : async_scope_commands) {
			scope_used = scope_used || group_used[scope_command.group];
		}
		if (!async_scope_commands.is_empty() && !scope_used) {
			stats_async_scope_missed++;
		}
	}
	if (!parallel_recording && !any_group) {
		return false;
	}

	// Command buffers for the most segments a frame can have (the parts add up to four cuts, and one per piece of a
	// divided batch, whose pieces also stand apart from what comes before and after them), made before anything is
	// changed so a failure leaves the frame to the serial path.
	const uint32_t max_batch_pieces = MIN(batch_pieces, BATCH_PIECES_MAX);
	while (r_command_buffer_pool.parallel_pools.size() < PARALLEL_RECORDING_MAX_SEGMENTS + 2 * ASYNC_GROUP_MAX + 1 + max_batch_pieces + 2 * divided_batches) {
		RDD::CommandPoolID pool = driver->command_pool_create(command_queue_family, RDD::COMMAND_BUFFER_TYPE_PRIMARY);
		ERR_FAIL_COND_V(!pool, false);
		RDD::CommandBufferID buffer = driver->command_buffer_create(pool);
		ERR_FAIL_COND_V(!buffer, false);
		r_command_buffer_pool.parallel_pools.push_back(pool);
		r_command_buffer_pool.parallel_buffers.push_back(buffer);
	}
	if (frame_overlap && !r_command_buffer_pool.tail_semaphores[0]) {
		for (uint32_t g = 0; g <= ASYNC_GROUP_MAX; g++) {
			r_command_buffer_pool.tail_semaphores[g] = driver->semaphore_create();
			ERR_FAIL_COND_V(!r_command_buffer_pool.tail_semaphores[g], false);
		}
	}
	if (any_group && !r_command_buffer_pool.async_pool) {
		r_command_buffer_pool.async_pool = driver->command_pool_create(async_compute_queue_family, RDD::COMMAND_BUFFER_TYPE_PRIMARY);
		ERR_FAIL_COND_V(!r_command_buffer_pool.async_pool, false);
		for (uint32_t g = 0; g < ASYNC_GROUP_MAX; g++) {
			r_command_buffer_pool.async_buffers[g] = driver->command_buffer_create(r_command_buffer_pool.async_pool);
			r_command_buffer_pool.async_fork_semaphores[g] = driver->semaphore_create();
			r_command_buffer_pool.async_join_semaphores[g] = driver->semaphore_create();
			ERR_FAIL_COND_V(!r_command_buffer_pool.async_buffers[g] || !r_command_buffer_pool.async_fork_semaphores[g] || !r_command_buffer_pool.async_join_semaphores[g], false);
		}
	}
	while (group_used[ASYNC_GROUP_AS_BATCH] && r_command_buffer_pool.async_batch_buffers.size() < max_batch_pieces) {
		RDD::CommandBufferID buffer = driver->command_buffer_create(r_command_buffer_pool.async_pool);
		ERR_FAIL_COND_V(!buffer, false);
		r_command_buffer_pool.async_batch_buffers.push_back(buffer);
	}
	if (prefix_group >= 0 && !r_command_buffer_pool.prefix_buffer) {
		r_command_buffer_pool.prefix_buffer = driver->command_buffer_create(r_command_buffer_pool.async_pool);
		r_command_buffer_pool.prefix_semaphore = driver->semaphore_create();
		ERR_FAIL_COND_V(!r_command_buffer_pool.prefix_buffer || !r_command_buffer_pool.prefix_semaphore, false);
	}

	// Take the async commands out of the levels (keeping their order for their own command buffers), then find the
	// level indices of the forks and joins among the levels left. The main queue is cut there: each stretch between
	// two cuts is one submission, the one before a fork signals it, the one after a join waits on it.
	thread_local LocalVector<RecordedCommandSort> group_commands[ASYNC_GROUP_MAX];
	for (uint32_t g = 0; g < ASYNC_GROUP_MAX; g++) {
		group_commands[g].clear();
	}
	thread_local LocalVector<RecordedCommandSort> prefix_commands;
	prefix_commands.clear();
	uint32_t level_count = r_level_starts.size() - 1;
	thread_local LocalVector<uint32_t> cuts;
	cuts.clear();
	uint32_t fork_index[ASYNC_GROUP_MAX] = {};
	uint32_t join_index[ASYNC_GROUP_MAX] = {};
	if (any_group) {
		uint32_t kept = 0;
		for (uint32_t i = 0; i < r_sorted_commands.size(); i++) {
			const int8_t group = command_groups[r_sorted_commands[i].index];
			if (group >= 0) {
				group_commands[group].push_back(r_sorted_commands[i]);
			} else if (!hoisted.is_empty() && hoisted[r_sorted_commands[i].index]) {
				prefix_commands.push_back(r_sorted_commands[i]);
			} else {
				r_sorted_commands[kept++] = r_sorted_commands[i];
			}
		}
		r_sorted_commands.resize(kept);
		r_level_starts.clear();
		for (uint32_t i = 0; i < kept; i++) {
			if (i == 0 || r_sorted_commands[i].level != r_sorted_commands[i - 1].level) {
				r_level_starts.push_back(i);
			}
		}
		r_level_starts.push_back(kept);
		level_count = r_level_starts.size() - 1;
		// The first level left whose value is at least p_level_value (level_count past the end).
		const auto level_index_at = [&](uint32_t p_level_value) -> uint32_t {
			for (uint32_t l = 0; l < level_count; l++) {
				if (r_sorted_commands[r_level_starts[l]].level >= p_level_value) {
					return l;
				}
			}
			return level_count;
		};
		for (uint32_t g = 0; g < ASYNC_GROUP_MAX; g++) {
			if (!group_used[g]) {
				continue;
			}
			fork_index[g] = level_index_at(group_fork[g]);
			join_index[g] = group_join[g] == UINT32_MAX ? level_count : level_index_at(group_join[g]);
			DEV_ASSERT(fork_index[g] <= join_index[g]);
			// An early group waits on the previous frame's tail, not on a fork.
			if (!(early_mask & (1u << g)) && !cuts.has(fork_index[g])) {
				cuts.push_back(fork_index[g]);
			}
			if (!cuts.has(join_index[g])) {
				cuts.push_back(join_index[g]);
			}
		}
		cuts.sort();
		// The async queue runs the groups in the order of their forks.
		r_command_buffer_pool.async_order_count = 0;
		uint8_t ordered = 0;
		for (uint32_t c = 0; c < cuts.size(); c++) {
			for (uint32_t g = 0; g < ASYNC_GROUP_MAX; g++) {
				if (group_used[g] && fork_index[g] == cuts[c] && !(ordered & (1u << g))) {
					r_command_buffer_pool.async_order[r_command_buffer_pool.async_order_count++] = g;
					ordered |= 1u << g;
				}
			}
		}
		// Early groups have no fork cut; listed first, for the fallback that forks them from the first submission.
		for (uint32_t g = 0; g < ASYNC_GROUP_MAX; g++) {
			if (group_used[g] && !(ordered & (1u << g))) {
				for (uint32_t k = r_command_buffer_pool.async_order_count; k > 0; k--) {
					r_command_buffer_pool.async_order[k] = r_command_buffer_pool.async_order[k - 1];
				}
				r_command_buffer_pool.async_order[0] = g;
				r_command_buffer_pool.async_order_count++;
				ordered |= 1u << g;
			}
		}
	}
	// Frame overlap: the tail begins after the last main queue level holding a command recorded before the mark. A
	// submission ends there and signals the next frame's early groups.
	uint32_t tail_cut = UINT32_MAX;
	uint8_t late_groups = 0;
	if (frame_overlap && frame_tail_command_index >= 0) {
		tail_cut = 0;
		for (uint32_t l = 0; l < level_count; l++) {
			for (uint32_t i = r_level_starts[l]; i < r_level_starts[l + 1]; i++) {
				if (r_sorted_commands[i].index < frame_tail_command_index) {
					tail_cut = l + 1;
					break;
				}
			}
		}
		if (!cuts.has(tail_cut)) {
			cuts.push_back(tail_cut);
			cuts.sort();
		}
		for (uint32_t g = 0; g < ASYNC_GROUP_MAX; g++) {
			if (group_used[g] && join_index[g] > tail_cut) {
				late_groups |= 1u << g;
			}
		}
	}
	// A divided batch on the main queue: a submission ends before each of its later pieces, whose levels follow each other.
	if (batch_pieces > 0) {
		uint32_t pieces_left = max_batch_pieces;
		for (uint32_t i = 0, l = 0; i < r_sorted_commands.size() && pieces_left > 0; i++) {
			while (i >= r_level_starts[l + 1]) {
				l++;
			}
			const RecordedCommand *command = reinterpret_cast<const RecordedCommand *>(&command_data[command_data_offsets[r_sorted_commands[i].index]]);
			if (command->type == RecordedCommand::TYPE_ACCELERATION_STRUCTURE_BUILD_BATCH && reinterpret_cast<const RecordedAccelerationStructureBuildBatchCommand *>(command)->new_submission && !cuts.has(l)) {
				cuts.push_back(l);
				pieces_left--;
			}
		}
		cuts.sort();
	}
	const uint32_t part_count = cuts.size() + 1;
	// Part of level l: how many cuts are at or before it.
	const auto part_of_level = [&](uint32_t p_level) -> uint32_t {
		uint32_t part = 0;
		while (part < cuts.size() && cuts[part] <= p_level) {
			part++;
		}
		return part;
	};

	// Weigh the levels by recorded bytes; driver callbacks and the pieces of a divided batch keep their level on the
	// calling thread.
	thread_local LocalVector<uint64_t> level_weights;
	thread_local LocalVector<uint8_t> level_has_callback;
	thread_local LocalVector<uint8_t> level_has_piece;
	level_weights.resize(level_count);
	level_has_callback.resize(level_count);
	level_has_piece.resize(level_count);
	uint64_t total_weight = 0;
	for (uint32_t l = 0; l < level_count; l++) {
		uint64_t weight = 0;
		bool has_callback = false;
		bool has_piece = false;
		for (uint32_t i = r_level_starts[l]; i < r_level_starts[l + 1]; i++) {
			const RecordedCommand *command = reinterpret_cast<const RecordedCommand *>(&command_data[command_data_offsets[r_sorted_commands[i].index]]);
			weight += PARALLEL_RECORDING_COMMAND_BYTES;
			switch (command->type) {
				case RecordedCommand::TYPE_DRAW_LIST: {
					weight += reinterpret_cast<const RecordedDrawListCommand *>(command)->instruction_data_size;
				} break;
				case RecordedCommand::TYPE_COMPUTE_LIST: {
					weight += reinterpret_cast<const RecordedComputeListCommand *>(command)->instruction_data_size;
				} break;
				case RecordedCommand::TYPE_RAYTRACING_LIST: {
					weight += reinterpret_cast<const RecordedRaytracingListCommand *>(command)->instruction_data_size;
				} break;
				case RecordedCommand::TYPE_DRIVER_CALLBACK: {
					// Callbacks (DLSS, Streamline, compositor hooks) are recorded on the render thread, as before.
					has_callback = true;
				} break;
				case RecordedCommand::TYPE_ACCELERATION_STRUCTURE_BUILD_BATCH: {
					// A piece takes less time to record than to hand to another thread. It also keeps the first builds of a
					// run off several threads at once: Mesa makes its build pipelines then, and can return a
					// wrong one when two threads make the same one (vk_meta_cache_object()).
					has_piece = has_piece || reinterpret_cast<const RecordedAccelerationStructureBuildBatchCommand *>(command)->divided;
				} break;
				default: {
				} break;
			}
		}
		level_weights[l] = weight;
		level_has_callback[l] = has_callback;
		level_has_piece[l] = has_piece;
		total_weight += weight;
	}

	// Cut into segments: always at the fork and the join, and, with parallel recording, wherever a segment has
	// reached its share of the recorded bytes (never inside a level, so every barrier group stays with its level).
	uint64_t target_weight = UINT64_MAX;
	if (parallel_recording) {
		const uint32_t thread_count = WorkerThreadPool::get_singleton()->get_thread_count();
		const uint32_t max_segments = MAX(1u, MIN(PARALLEL_RECORDING_MAX_SEGMENTS, thread_count + 1));
		const uint64_t min_segment_bytes = parallel_recording_min_segment_bytes > 0 ? parallel_recording_min_segment_bytes : PARALLEL_RECORDING_MIN_SEGMENT_BYTES;
		target_weight = MAX(min_segment_bytes, total_weight / max_segments);
	}

	thread_local LocalVector<ParallelSegment> segments;
	segments.clear();
	// Every part gets at least one segment, empty where the part has no levels (part 0 then holds what was recorded
	// into the main command buffer before the graph; a later empty part still carries its submission's semaphores).
	uint64_t segment_weight = 0;
	for (uint32_t l = 0; l < level_count; l++) {
		const uint32_t part = part_of_level(l);
		while (segments.size() > 0 ? segments[segments.size() - 1].part + 1 < part : part > 0) {
			ParallelSegment empty;
			empty.first_level = l;
			empty.part = segments.size() > 0 ? segments[segments.size() - 1].part + 1 : 0;
			segments.push_back(empty);
		}
		if (segments.is_empty() || segments[segments.size() - 1].part != part || (segments[segments.size() - 1].level_count > 0 && (segment_weight >= target_weight || level_has_piece[l] != level_has_piece[l - 1]))) {
			ParallelSegment next;
			next.first_level = l;
			next.part = part;
			segments.push_back(next);
			segment_weight = 0;
		}
		ParallelSegment &current = segments[segments.size() - 1];
		current.level_count++;
		current.on_calling_thread = current.on_calling_thread || level_has_callback[l] || level_has_piece[l];
		segment_weight += level_weights[l];
	}
	if (segments.is_empty()) {
		segments.push_back(ParallelSegment());
	}
	while (segments[segments.size() - 1].part + 1 < part_count) {
		// The last joins need a submission after them even when nothing depends on their groups in this frame.
		ParallelSegment last;
		last.first_level = level_count;
		last.part = segments[segments.size() - 1].part + 1;
		segments.push_back(last);
	}

	const uint32_t segment_count = segments.size();
	if (segment_count < 2 && !any_group) {
		return false;
	}

	// Render passes and framebuffers are created on first use in the framebuffer cache. Create them all here, so
	// the segments only read the cache.
	for (uint32_t i = 0; i < command_count; i++) {
		const RecordedCommand *command = reinterpret_cast<const RecordedCommand *>(&command_data[command_data_offsets[i]]);
		if (command->type == RecordedCommand::TYPE_DRAW_LIST) {
			const RecordedDrawListCommand *draw_list_command = reinterpret_cast<const RecordedDrawListCommand *>(command);
			if (draw_list_command->framebuffer_cache != nullptr) {
				RDD::RenderPassID render_pass;
				RDD::FramebufferID framebuffer;
				_get_draw_list_render_pass_and_framebuffer(draw_list_command, render_pass, framebuffer);
			}
		}
	}

	ERR_FAIL_COND_V(segment_count - 1 > r_command_buffer_pool.parallel_pools.size(), false);

	// The first segment continues the frame's main command buffer; the others are submitted after it, in order.
	segments[0].command_buffer = p_main_command_buffer;
	for (uint32_t i = 1; i < segment_count; i++) {
		segments[i].command_pool = r_command_buffer_pool.parallel_pools[i - 1];
		segments[i].command_buffer = r_command_buffer_pool.parallel_buffers[i - 1];
	}

	// Close the label the frame opened in the main command buffer: every segment opens and closes its own.
	if (command_label_count > 0) {
		driver->command_end_label(p_main_command_buffer);
	}

	thread_local LocalVector<uint32_t> worker_segments;
	worker_segments.clear();
	for (uint32_t i = 0; i < segment_count; i++) {
		if (!parallel_recording) {
			segments[i].on_calling_thread = true;
		}
		if (!segments[i].on_calling_thread) {
			worker_segments.push_back(i);
		}
	}
	parallel_recording_state.sorted_commands = r_sorted_commands.ptr();
	parallel_recording_state.level_starts = r_level_starts.ptr();
	parallel_recording_state.segments = segments.ptr();
	parallel_recording_state.worker_segments = worker_segments.ptr();
	parallel_recording_state.full_barriers = p_full_barriers;
	replay_allows_split = false;
	WorkerThreadPool::GroupID group = WorkerThreadPool::INVALID_TASK_ID;
	if (!worker_segments.is_empty()) {
		group = WorkerThreadPool::get_singleton()->add_template_group_task(this, &RenderingDeviceGraph::_record_parallel_segment_task, &parallel_recording_state, worker_segments.size(), worker_segments.size(), true, SNAME("RenderGraphRecord"));
	}
	for (uint32_t i = 0; i < segment_count; i++) {
		if (segments[i].on_calling_thread) {
			_record_parallel_segment(segments[i]);
		}
	}

	if (any_group) {
		// Each group on the compute queue, its commands in graph order, each after its own barriers (made valid for a
		// compute queue). Dependencies on the main queue are the semaphores.
		driver->command_pool_reset(r_command_buffer_pool.async_pool);
		CommandBufferPool unused_command_buffer_pool;
		BarrierGroup async_barrier_group;
		for (uint32_t g = 0; g < ASYNC_GROUP_MAX; g++) {
			if (!group_used[g]) {
				continue;
			}
			RDD::CommandBufferID async_buffer = r_command_buffer_pool.async_buffers[g];
			driver->command_buffer_begin(async_buffer);
			int32_t current_label_index = -1;
			int32_t current_label_level = -1;
			_run_label_command_change(async_buffer, -1, -1, true, true, nullptr, 0, current_label_index, current_label_level);
			for (const RecordedCommandSort &command_sort : group_commands[g]) {
				const RecordedCommand *command = reinterpret_cast<const RecordedCommand *>(&command_data[command_data_offsets[command_sort.index]]);
				if (g == ASYNC_GROUP_AS_BATCH && command->type == RecordedCommand::TYPE_ACCELERATION_STRUCTURE_BUILD_BATCH && reinterpret_cast<const RecordedAccelerationStructureBuildBatchCommand *>(command)->new_submission && r_command_buffer_pool.async_batch_buffers_used < r_command_buffer_pool.async_batch_buffers.size()) {
					_run_label_command_change(async_buffer, -1, -1, false, false, nullptr, 0, current_label_index, current_label_level);
					driver->command_buffer_end(async_buffer);
					async_buffer = r_command_buffer_pool.async_batch_buffers[r_command_buffer_pool.async_batch_buffers_used++];
					driver->command_buffer_begin(async_buffer);
					current_label_index = -1;
					current_label_level = -1;
					_run_label_command_change(async_buffer, -1, -1, true, true, nullptr, 0, current_label_index, current_label_level);
				}
				_group_barriers_for_render_commands(async_buffer, &command_sort, 1, p_full_barriers, async_barrier_group, true);
				_run_render_commands(command_sort.level, &command_sort, 1, async_buffer, unused_command_buffer_pool, current_label_index, current_label_level);
			}
			_run_label_command_change(async_buffer, -1, -1, false, false, nullptr, 0, current_label_index, current_label_level);
			driver->command_buffer_end(async_buffer);
		}
		if (!prefix_commands.is_empty()) {
			// The prefix: the leading copies the early groups read, on their queue before them.
			RDD::CommandBufferID prefix_buffer = r_command_buffer_pool.prefix_buffer;
			driver->command_buffer_begin(prefix_buffer);
			int32_t current_label_index = -1;
			int32_t current_label_level = -1;
			_run_label_command_change(prefix_buffer, -1, -1, true, true, nullptr, 0, current_label_index, current_label_level);
			for (const RecordedCommandSort &command_sort : prefix_commands) {
				_group_barriers_for_render_commands(prefix_buffer, &command_sort, 1, p_full_barriers, async_barrier_group, true);
				_run_render_commands(command_sort.level, &command_sort, 1, prefix_buffer, unused_command_buffer_pool, current_label_index, current_label_level);
			}
			_run_label_command_change(prefix_buffer, -1, -1, false, false, nullptr, 0, current_label_index, current_label_level);
			driver->command_buffer_end(prefix_buffer);
		}
	}

	if (group != WorkerThreadPool::INVALID_TASK_ID) {
		WorkerThreadPool::get_singleton()->wait_for_group_task_completion(group);
	}
	replay_allows_split = true;

	for (uint32_t g = 0; any_group && g < ASYNC_GROUP_MAX; g++) {
		if (group_used[g]) {
			const uint32_t first = fork_index[g] < level_count ? r_level_starts[fork_index[g]] : r_sorted_commands.size();
			const uint32_t last = join_index[g] < level_count ? r_level_starts[join_index[g]] : r_sorted_commands.size();
			perf_feature_add(PERF_ASYNC_GROUPS, 1);
			perf_feature_add(PERF_ASYNC_BESIDE, last > first ? last - first : 0);
			perf_feature_add(PERF_ASYNC_EARLY, (early_mask >> g) & 1u);
		}
	}

	if (stats_logging) {
		stats_planned_frames++;
		stats_segments += segment_count;
		stats_async_frames += any_group ? 1 : 0;
		stats_async_scope_frames += group_used[ASYNC_GROUP_SCOPE] ? 1 : 0;
		stats_lighting_frames += group_used[ASYNC_GROUP_SCOPE_FOG] || group_used[ASYNC_GROUP_SCOPE_SCREEN] ? 1 : 0;
		if (stats_details_frame && frame_overlap) {
			String forks;
			for (uint32_t g = 0; g < ASYNC_GROUP_MAX; g++) {
				forks += group_used[g] ? vformat(" %d:%d%s", g, group_fork[g], (early_mask & (1u << g)) ? String("e") : (early_reason[g] ? String::chr(early_reason[g]) : String())) : String();
			}
			print_line(vformat("Render graph frame overlap: tail mark %d, tail cut %d of %d levels, previous tail %s, late groups %x, group forks (e = early, else why not: p/l producer not a leading copy, c producer or t group touches the previous tail, digit: that previous late group)%s", frame_tail_command_index, tail_cut == UINT32_MAX ? -1 : int64_t(tail_cut), level_count, previous_tail_valid ? "valid" : "none", late_groups, forks));
		}
		if (stats_details_frame) {
			// The labels of the async scope's commands, and of the main queue commands its fork and join enclose.
			const auto label_of = [&](uint32_t p_command_index) -> String {
				const RecordedCommand *command = reinterpret_cast<const RecordedCommand *>(&command_data[command_data_offsets[p_command_index]]);
				static const char *const type_names[RecordedCommand::TYPE_MAX] = { "none", "blas build", "tlas build", "buffer clear", "buffer copy", "buffer get data", "buffer update", "compute", "ray tracing", "draw", "texture clear", "depth clear", "texture copy", "texture get data", "texture resolve", "texture update", "timestamp", "driver callback", "blas update", "as batch", "full barrier", "micromap build" };
				const String type = command->type < RecordedCommand::TYPE_MAX ? String(type_names[command->type]) : String("?");
				return command->label_index >= 0 ? String::utf8(&command_label_chars[command_label_offsets[command->label_index]]) + " " + type : type;
			};
			const auto summarize = [&](const RecordedCommandSort *p_commands, uint32_t p_count) -> String {
				HashMap<String, uint32_t> counts;
				for (uint32_t i = 0; i < p_count; i++) {
					counts[label_of(p_commands[i].index)] += 1;
				}
				String text;
				for (const KeyValue<String, uint32_t> &E : counts) {
					text += vformat("%s%s x%d", text.is_empty() ? "" : ", ", E.key, E.value);
				}
				return text;
			};
			static const char *const group_names[ASYNC_GROUP_MAX] = { "as batch", "sky", "fog", "screen", "sky screen" };
			for (uint32_t g = ASYNC_GROUP_SCOPE; g < ASYNC_GROUP_MAX; g++) {
				if (!group_used[g]) {
					continue;
				}
				const uint32_t first = fork_index[g] < level_count ? r_level_starts[fork_index[g]] : r_sorted_commands.size();
				const uint32_t last = join_index[g] < level_count ? r_level_starts[join_index[g]] : r_sorted_commands.size();
				print_line(vformat("Render graph async scope %s: %s", group_names[g], summarize(group_commands[g].ptr(), group_commands[g].size())));
				print_line(vformat("Render graph beside it (levels %d to %d of %d, %d moved there): %s", fork_index[g], join_index[g], level_count, fill_moved, summarize(r_sorted_commands.ptr() + first, last - first)));
				{
					// The main queue commands that feed the group directly.
					HashMap<String, uint32_t> counts;
					for (uint32_t i = 0; i < command_count; i++) {
						if (command_groups[i] >= 0) {
							continue;
						}
						const RecordedCommand *command = reinterpret_cast<const RecordedCommand *>(&command_data[command_data_offsets[i]]);
						for (int32_t a = command->adjacent_command_list_index; a >= 0; a = command_list_nodes[a].next_list_index) {
							if (command_groups[command_list_nodes[a].command_index] == int8_t(g)) {
								counts[vformat("%s (level %d)", label_of(i), command_levels[i])] += 1;
								break;
							}
						}
					}
					String text;
					for (const KeyValue<String, uint32_t> &E : counts) {
						text += vformat("%s%s x%d", text.is_empty() ? "" : ", ", E.key, E.value);
					}
					print_line(vformat("Render graph its main queue producers: %s", text));
				}
				if (fork_index[g] > 0) {
					const uint32_t fork_first = r_level_starts[fork_index[g] - 1];
					print_line(vformat("Render graph level before the fork: %s", summarize(r_sorted_commands.ptr() + fork_first, first - fork_first)));
				}
				if (join_index[g] < level_count) {
					print_line(vformat("Render graph join level: %s", summarize(r_sorted_commands.ptr() + last, r_level_starts[join_index[g] + 1] - last)));
				}
			}
			if (stats_critical_chains) {
				// Each command's level and direct predecessors, then walk back from a command along the predecessor on
				// the highest level: the chain that sets when it can start.
				const uint32_t command_count = command_data_offsets.size();
				LocalVector<uint32_t> level_of;
				level_of.resize(command_count);
				for (uint32_t i = 0; i < command_count; i++) {
					level_of[i] = 0;
				}
				for (uint32_t i = 0; i < r_sorted_commands.size(); i++) {
					level_of[r_sorted_commands[i].index] = r_sorted_commands[i].level;
				}
				for (uint32_t g = 0; g < ASYNC_GROUP_MAX; g++) {
					for (const RecordedCommandSort &E : group_commands[g]) {
						level_of[E.index] = E.level;
					}
				}
				LocalVector<int32_t> last_predecessor;
				last_predecessor.resize(command_count);
				for (uint32_t i = 0; i < command_count; i++) {
					last_predecessor[i] = -1;
				}
				for (uint32_t i = 0; i < command_count; i++) {
					const RecordedCommand *command = reinterpret_cast<const RecordedCommand *>(&command_data[command_data_offsets[i]]);
					for (int32_t node = command->adjacent_command_list_index; node >= 0; node = command_list_nodes[node].next_list_index) {
						const int32_t next = command_list_nodes[node].command_index;
						if (last_predecessor[next] < 0 || level_of[i] > level_of[last_predecessor[next]]) {
							last_predecessor[next] = int32_t(i);
						}
					}
				}
				const auto group_of = [&](uint32_t p_index) -> String {
					const int32_t g = p_index < command_groups.size() ? command_groups[p_index] : -1;
					return g >= 0 ? vformat(" [%s]", group_names[g]) : String();
				};
				const auto print_chain = [&](const char *p_what, int32_t p_index) {
					String chain;
					for (int32_t c = p_index, steps = 0; c >= 0 && steps < 40; c = last_predecessor[c], steps++) {
						chain += vformat("%s%s L%d%s", chain.is_empty() ? "" : " <- ", label_of(c), level_of[c], group_of(c));
					}
					print_line(vformat("Render graph chain to %s: %s", p_what, chain));
				};
				for (uint32_t i = 0; i < r_sorted_commands.size(); i++) {
					const RecordedCommand *command = reinterpret_cast<const RecordedCommand *>(&command_data[command_data_offsets[r_sorted_commands[i].index]]);
					if (command->type == RecordedCommand::TYPE_RAYTRACING_LIST) {
						print_chain("the first ray trace", r_sorted_commands[i].index);
						break;
					}
				}
				if (!r_sorted_commands.is_empty()) {
					print_chain("the last level", r_sorted_commands[r_sorted_commands.size() - 1].index);
				}
			}
		}
		if (group_used[ASYNC_GROUP_SCOPE]) {
			// How much main queue work the scope's group can overlap: the levels between its fork and its join.
			stats_async_scope_levels += join_index[ASYNC_GROUP_SCOPE] - fork_index[ASYNC_GROUP_SCOPE];
			stats_levels += level_count;
		}
		stats_recorded_bytes += total_weight;
	}

	// One main queue submission per part, the segments of each in order.
	r_command_buffer_pool.parallel_buffers_used = segment_count - 1;
	for (uint32_t i = 0; i < segment_count; i++) {
		if (r_command_buffer_pool.submissions.is_empty() || segments[i].part != segments[i - 1].part) {
			CommandBufferPool::Submission submission;
			submission.first_buffer = r_command_buffer_pool.submit_buffers.size();
			// Part p ends at cuts[p] and starts at cuts[p - 1].
			const uint32_t part = segments[i].part;
			for (uint32_t g = 0; g < ASYNC_GROUP_MAX; g++) {
				if (!group_used[g]) {
					continue;
				}
				if (part < cuts.size() && fork_index[g] == cuts[part] && !(early_mask & (1u << g))) {
					submission.signal_async_forks |= 1u << g;
				}
				if (part > 0 && join_index[g] == cuts[part - 1]) {
					submission.wait_async_joins |= 1u << g;
				}
			}
			submission.signal_tail = tail_cut != UINT32_MAX && part < cuts.size() && cuts[part] == tail_cut;
			r_command_buffer_pool.submissions.push_back(submission);
		}
		r_command_buffer_pool.submit_buffers.push_back(segments[i].command_buffer);
		r_command_buffer_pool.submissions[r_command_buffer_pool.submissions.size() - 1].buffer_count++;
	}
	r_command_buffer_pool.early_groups = early_mask;
	r_command_buffer_pool.prefix_group = prefix_commands.is_empty() ? int8_t(-1) : prefix_group;
	if (tail_cut != UINT32_MAX) {
		current_tail_valid = true;
		current_late_groups = late_groups;
	}
	if (stats_logging) {
		for (uint32_t g = 0; g < ASYNC_GROUP_MAX; g++) {
			stats_early_groups += (early_mask >> g) & 1u;
		}
		stats_hoisted_commands += prefix_commands.size();
	}

	return true;
}

void RenderingDeviceGraph::_record_parallel_segment(ParallelSegment &r_segment) {
	const uint64_t begin_usec = stats_logging ? OS::get_singleton()->get_ticks_usec() : 0;
	const ParallelRecording &state = parallel_recording_state;
	RDD::CommandBufferID command_buffer = r_segment.command_buffer;
	if (r_segment.command_pool) {
		// The frame's previous use of this pool finished before the frame began (RenderingDevice waits on its fence).
		driver->command_pool_reset(r_segment.command_pool);
		driver->command_buffer_begin(command_buffer);
	}

	// Each segment opens and closes its own labels, so the label tree inside a segment is the serial one.
	int32_t current_label_index = -1;
	int32_t current_label_level = -1;
	const bool labels = r_segment.level_count > 0;
	if (labels) {
		_run_label_command_change(command_buffer, -1, -1, true, true, nullptr, 0, current_label_index, current_label_level);
	}

	// Split command buffers are excluded by the plan, so the pool is never used.
	CommandBufferPool unused_command_buffer_pool;
	for (uint32_t l = r_segment.first_level; l < r_segment.first_level + r_segment.level_count; l++) {
		const RecordedCommandSort *level_command_ptr = &state.sorted_commands[state.level_starts[l]];
		const uint32_t level_command_count = state.level_starts[l + 1] - state.level_starts[l];
		_group_barriers_for_render_commands(command_buffer, level_command_ptr, level_command_count, state.full_barriers, r_segment.barrier_group);
		_run_render_commands(level_command_ptr->level, level_command_ptr, level_command_count, command_buffer, unused_command_buffer_pool, current_label_index, current_label_level);
	}

	if (labels) {
		_run_label_command_change(command_buffer, -1, -1, false, false, nullptr, 0, current_label_index, current_label_level);
	}
	DEV_ASSERT(command_buffer == r_segment.command_buffer);

	if (r_segment.command_pool) {
		driver->command_buffer_end(command_buffer);
	}
	if (stats_logging) {
		stats_segment_usec.add(OS::get_singleton()->get_ticks_usec() - begin_usec);
	}
}

void RenderingDeviceGraph::_record_parallel_segment_task(uint32_t p_index, ParallelRecording *p_state) {
	_record_parallel_segment(p_state->segments[p_state->worker_segments[p_index]]);
}

void RenderingDeviceGraph::_print_render_commands(const RecordedCommandSort *p_sorted_commands, uint32_t p_sorted_commands_count) {
	for (uint32_t i = 0; i < p_sorted_commands_count; i++) {
		const uint32_t command_index = p_sorted_commands[i].index;
		const uint32_t command_level = p_sorted_commands[i].level;
		const uint32_t command_data_offset = command_data_offsets[command_index];
		const RecordedCommand *command = reinterpret_cast<RecordedCommand *>(&command_data[command_data_offset]);
		switch (command->type) {
			case RecordedCommand::TYPE_BUFFER_CLEAR: {
				const RecordedBufferClearCommand *buffer_clear_command = reinterpret_cast<const RecordedBufferClearCommand *>(command);
				print_line(command_index, "LEVEL", command_level, "BUFFER CLEAR DESTINATION", itos(buffer_clear_command->buffer.id));
			} break;
			case RecordedCommand::TYPE_BUFFER_COPY: {
				const RecordedBufferCopyCommand *buffer_copy_command = reinterpret_cast<const RecordedBufferCopyCommand *>(command);
				print_line(command_index, "LEVEL", command_level, "BUFFER COPY SOURCE", itos(buffer_copy_command->source.id), "DESTINATION", itos(buffer_copy_command->destination.id));
			} break;
			case RecordedCommand::TYPE_BUFFER_GET_DATA: {
				const RecordedBufferGetDataCommand *buffer_get_data_command = reinterpret_cast<const RecordedBufferGetDataCommand *>(command);
				print_line(command_index, "LEVEL", command_level, "BUFFER GET DATA DESTINATION", itos(buffer_get_data_command->destination.id));
			} break;
			case RecordedCommand::TYPE_BUFFER_UPDATE: {
				const RecordedBufferUpdateCommand *buffer_update_command = reinterpret_cast<const RecordedBufferUpdateCommand *>(command);
				print_line(command_index, "LEVEL", command_level, "BUFFER UPDATE DESTINATION", itos(buffer_update_command->destination.id), "COPIES", buffer_update_command->buffer_copies_count);
			} break;
			case RecordedCommand::TYPE_DRIVER_CALLBACK: {
				print_line(command_index, "LEVEL", command_level, "DRIVER CALLBACK");
			} break;
			case RecordedCommand::TYPE_ACCELERATION_STRUCTURE_BUILD_BATCH: {
				const RecordedAccelerationStructureBuildBatchCommand *batch_command = reinterpret_cast<const RecordedAccelerationStructureBuildBatchCommand *>(command);
				print_line(command_index, "LEVEL", command_level, "ACCELERATION STRUCTURE BUILD BATCH SIZE", batch_command->build_count);
			} break;
			case RecordedCommand::TYPE_FULL_BARRIER: {
				print_line(command_index, "LEVEL", command_level, "FULL BARRIER");
			} break;
			case RecordedCommand::TYPE_MICROMAP_BUILD: {
				print_line(command_index, "LEVEL", command_level, "MICROMAP BUILD");
			} break;
			case RecordedCommand::TYPE_CLUSTER_BUILD: {
				print_line(command_index, "LEVEL", command_level, "CLUSTER BUILD");
			} break;
			case RecordedCommand::TYPE_COMPUTE_LIST: {
				const RecordedComputeListCommand *compute_list_command = reinterpret_cast<const RecordedComputeListCommand *>(command);
				print_line(command_index, "LEVEL", command_level, "COMPUTE LIST SIZE", compute_list_command->instruction_data_size);
			} break;
			case RecordedCommand::TYPE_DRAW_LIST: {
				const RecordedDrawListCommand *draw_list_command = reinterpret_cast<const RecordedDrawListCommand *>(command);
				print_line(command_index, "LEVEL", command_level, "DRAW LIST SIZE", draw_list_command->instruction_data_size);
			} break;
			case RecordedCommand::TYPE_TEXTURE_CLEAR_COLOR: {
				const RecordedTextureClearColorCommand *texture_clear_color_command = reinterpret_cast<const RecordedTextureClearColorCommand *>(command);
				print_line(command_index, "LEVEL", command_level, "TEXTURE CLEAR COLOR", itos(texture_clear_color_command->texture.id), "COLOR", texture_clear_color_command->color);
			} break;
			case RecordedCommand::TYPE_TEXTURE_CLEAR_DEPTH_STENCIL: {
				const RecordedTextureClearDepthStencilCommand *texture_clear_depth_stencil_command = reinterpret_cast<const RecordedTextureClearDepthStencilCommand *>(command);
				print_line(command_index, "LEVEL", command_level, "TEXTURE CLEAR DEPTH STENCIL", itos(texture_clear_depth_stencil_command->texture.id), "DEPTH", rtos(texture_clear_depth_stencil_command->depth), "STENCIL", itos(texture_clear_depth_stencil_command->stencil));
			} break;
			case RecordedCommand::TYPE_TEXTURE_COPY: {
				const RecordedTextureCopyCommand *texture_copy_command = reinterpret_cast<const RecordedTextureCopyCommand *>(command);
				print_line(command_index, "LEVEL", command_level, "TEXTURE COPY FROM", itos(texture_copy_command->texture_copies()[0].from_texture.id), "COPIES", texture_copy_command->texture_copies_count, "TO", itos(texture_copy_command->to_texture.id));
			} break;
			case RecordedCommand::TYPE_TEXTURE_GET_DATA: {
				print_line(command_index, "LEVEL", command_level, "TEXTURE GET DATA");
			} break;
			case RecordedCommand::TYPE_TEXTURE_RESOLVE: {
				const RecordedTextureResolveCommand *texture_resolve_command = reinterpret_cast<const RecordedTextureResolveCommand *>(command);
				print_line(command_index, "LEVEL", command_level, "TEXTURE RESOLVE FROM", itos(texture_resolve_command->from_texture.id), "TO", itos(texture_resolve_command->to_texture.id));
			} break;
			case RecordedCommand::TYPE_TEXTURE_UPDATE: {
				const RecordedTextureUpdateCommand *texture_update_command = reinterpret_cast<const RecordedTextureUpdateCommand *>(command);
				print_line(command_index, "LEVEL", command_level, "TEXTURE UPDATE TO", itos(texture_update_command->to_texture.id));
			} break;
			case RecordedCommand::TYPE_CAPTURE_TIMESTAMP: {
				const RecordedCaptureTimestampCommand *texture_capture_timestamp_command = reinterpret_cast<const RecordedCaptureTimestampCommand *>(command);
				print_line(command_index, "LEVEL", command_level, "CAPTURE TIMESTAMP POOL", itos(texture_capture_timestamp_command->pool.id), "INDEX", texture_capture_timestamp_command->index);
			} break;
			default:
				DEV_ASSERT(false && "Unknown recorded command type.");
				return;
		}
	}
}

void RenderingDeviceGraph::_print_draw_list(const uint8_t *p_instruction_data, uint32_t p_instruction_data_size) {
	uint32_t instruction_data_cursor = 0;
	while (instruction_data_cursor < p_instruction_data_size) {
		DEV_ASSERT((instruction_data_cursor + sizeof(DrawListInstruction)) <= p_instruction_data_size);

		const DrawListInstruction *instruction = reinterpret_cast<const DrawListInstruction *>(&p_instruction_data[instruction_data_cursor]);
		switch (instruction->type) {
			case DrawListInstruction::TYPE_BIND_INDEX_BUFFER: {
				const DrawListBindIndexBufferInstruction *bind_index_buffer_instruction = reinterpret_cast<const DrawListBindIndexBufferInstruction *>(instruction);
				print_line("\tBIND INDEX BUFFER ID", itos(bind_index_buffer_instruction->buffer.id), "FORMAT", bind_index_buffer_instruction->format, "OFFSET", bind_index_buffer_instruction->offset);
				instruction_data_cursor += sizeof(DrawListBindIndexBufferInstruction);
			} break;
			case DrawListInstruction::TYPE_BIND_PIPELINE: {
				const DrawListBindPipelineInstruction *bind_pipeline_instruction = reinterpret_cast<const DrawListBindPipelineInstruction *>(instruction);
				print_line("\tBIND PIPELINE ID", itos(bind_pipeline_instruction->pipeline.id));
				instruction_data_cursor += sizeof(DrawListBindPipelineInstruction);
			} break;
			case DrawListInstruction::TYPE_BIND_UNIFORM_SETS: {
				const DrawListBindUniformSetsInstruction *bind_uniform_sets_instruction = reinterpret_cast<const DrawListBindUniformSetsInstruction *>(instruction);
				print_line("\tBIND UNIFORM SETS COUNT", bind_uniform_sets_instruction->set_count);
				for (uint32_t i = 0; i < bind_uniform_sets_instruction->set_count; i++) {
					print_line("\tBIND UNIFORM SET ID", itos(bind_uniform_sets_instruction->uniform_set_ids()[i].id), "START INDEX", bind_uniform_sets_instruction->first_set_index, "DYNAMIC_OFFSETS", bind_uniform_sets_instruction->dynamic_offsets_mask);
				}
				instruction_data_cursor += sizeof(DrawListBindUniformSetsInstruction) + sizeof(RDD::UniformSetID) * bind_uniform_sets_instruction->set_count;
			} break;
			case DrawListInstruction::TYPE_BIND_VERTEX_BUFFERS: {
				const DrawListBindVertexBuffersInstruction *bind_vertex_buffers_instruction = reinterpret_cast<const DrawListBindVertexBuffersInstruction *>(instruction);
				print_line("\tBIND VERTEX BUFFERS COUNT", bind_vertex_buffers_instruction->vertex_buffers_count);
				instruction_data_cursor += sizeof(DrawListBindVertexBuffersInstruction);
				instruction_data_cursor += sizeof(RDD::BufferID) * bind_vertex_buffers_instruction->vertex_buffers_count;
				instruction_data_cursor += sizeof(uint64_t) * bind_vertex_buffers_instruction->vertex_buffers_count;
			} break;
			case DrawListInstruction::TYPE_CLEAR_ATTACHMENTS: {
				const DrawListClearAttachmentsInstruction *clear_attachments_instruction = reinterpret_cast<const DrawListClearAttachmentsInstruction *>(instruction);
				print_line("\tATTACHMENTS CLEAR COUNT", clear_attachments_instruction->attachments_clear_count, "RECT COUNT", clear_attachments_instruction->attachments_clear_rect_count);
				instruction_data_cursor += sizeof(DrawListClearAttachmentsInstruction);
				instruction_data_cursor += sizeof(RDD::AttachmentClear) * clear_attachments_instruction->attachments_clear_count;
				instruction_data_cursor += sizeof(Rect2i) * clear_attachments_instruction->attachments_clear_rect_count;
			} break;
			case DrawListInstruction::TYPE_DRAW: {
				const DrawListDrawInstruction *draw_instruction = reinterpret_cast<const DrawListDrawInstruction *>(instruction);
				print_line("\tDRAW VERTICES", draw_instruction->vertex_count, "INSTANCES", draw_instruction->instance_count);
				instruction_data_cursor += sizeof(DrawListDrawInstruction);
			} break;
			case DrawListInstruction::TYPE_DRAW_INDEXED: {
				const DrawListDrawIndexedInstruction *draw_indexed_instruction = reinterpret_cast<const DrawListDrawIndexedInstruction *>(instruction);
				print_line("\tDRAW INDICES", draw_indexed_instruction->index_count, "INSTANCES", draw_indexed_instruction->instance_count, "FIRST INDEX", draw_indexed_instruction->first_index);
				instruction_data_cursor += sizeof(DrawListDrawIndexedInstruction);
			} break;
			case DrawListInstruction::TYPE_DRAW_INDIRECT: {
				const DrawListDrawIndirectInstruction *draw_indirect_instruction = reinterpret_cast<const DrawListDrawIndirectInstruction *>(instruction);
				print_line("\tDRAW INDIRECT BUFFER ID", itos(draw_indirect_instruction->buffer.id), "OFFSET", draw_indirect_instruction->offset, "DRAW COUNT", draw_indirect_instruction->draw_count, "STRIDE", draw_indirect_instruction->stride);
				instruction_data_cursor += sizeof(DrawListDrawIndirectInstruction);
			} break;
			case DrawListInstruction::TYPE_DRAW_INDEXED_INDIRECT: {
				const DrawListDrawIndexedIndirectInstruction *draw_indexed_indirect_instruction = reinterpret_cast<const DrawListDrawIndexedIndirectInstruction *>(instruction);
				print_line("\tDRAW INDEXED INDIRECT BUFFER ID", itos(draw_indexed_indirect_instruction->buffer.id), "OFFSET", draw_indexed_indirect_instruction->offset, "DRAW COUNT", draw_indexed_indirect_instruction->draw_count, "STRIDE", draw_indexed_indirect_instruction->stride);
				instruction_data_cursor += sizeof(DrawListDrawIndexedIndirectInstruction);
			} break;
			case DrawListInstruction::TYPE_DRAW_INDEXED_INDIRECT_COUNT: {
				const DrawListDrawIndexedIndirectCountInstruction *count_instruction = reinterpret_cast<const DrawListDrawIndexedIndirectCountInstruction *>(instruction);
				print_line("\tDRAW INDEXED INDIRECT COUNT BUFFER ID", itos(count_instruction->buffer.id), "OFFSET", count_instruction->offset, "COUNT BUFFER ID", itos(count_instruction->count_buffer.id), "COUNT OFFSET", count_instruction->count_offset, "MAX DRAW COUNT", count_instruction->max_draw_count);
				instruction_data_cursor += sizeof(DrawListDrawIndexedIndirectCountInstruction);
			} break;
			case DrawListInstruction::TYPE_DRAW_MESH_TASKS: {
				const DrawListDrawMeshTasksInstruction *mesh_instruction = reinterpret_cast<const DrawListDrawMeshTasksInstruction *>(instruction);
				print_line("\tDRAW MESH TASKS", mesh_instruction->group_count[0], mesh_instruction->group_count[1], mesh_instruction->group_count[2]);
				instruction_data_cursor += sizeof(DrawListDrawMeshTasksInstruction);
			} break;
			case DrawListInstruction::TYPE_DRAW_MESH_TASKS_INDIRECT: {
				const DrawListDrawIndirectInstruction *mesh_indirect_instruction = reinterpret_cast<const DrawListDrawIndirectInstruction *>(instruction);
				print_line("\tDRAW MESH TASKS INDIRECT BUFFER ID", itos(mesh_indirect_instruction->buffer.id), "OFFSET", mesh_indirect_instruction->offset, "DRAW COUNT", mesh_indirect_instruction->draw_count, "STRIDE", mesh_indirect_instruction->stride);
				instruction_data_cursor += sizeof(DrawListDrawIndirectInstruction);
			} break;
			case DrawListInstruction::TYPE_EXECUTE_COMMANDS: {
				print_line("\tEXECUTE COMMANDS");
				instruction_data_cursor += sizeof(DrawListExecuteCommandsInstruction);
			} break;
			case DrawListInstruction::TYPE_NEXT_SUBPASS: {
				print_line("\tNEXT SUBPASS");
				instruction_data_cursor += sizeof(DrawListNextSubpassInstruction);
			} break;
			case DrawListInstruction::TYPE_SET_BLEND_CONSTANTS: {
				const DrawListSetBlendConstantsInstruction *set_blend_constants_instruction = reinterpret_cast<const DrawListSetBlendConstantsInstruction *>(instruction);
				print_line("\tSET BLEND CONSTANTS COLOR", set_blend_constants_instruction->color);
				instruction_data_cursor += sizeof(DrawListSetBlendConstantsInstruction);
			} break;
			case DrawListInstruction::TYPE_SET_LINE_WIDTH: {
				const DrawListSetLineWidthInstruction *set_line_width_instruction = reinterpret_cast<const DrawListSetLineWidthInstruction *>(instruction);
				print_line("\tSET LINE WIDTH", set_line_width_instruction->width);
				instruction_data_cursor += sizeof(DrawListSetLineWidthInstruction);
			} break;
			case DrawListInstruction::TYPE_SET_PUSH_CONSTANT: {
				const DrawListSetPushConstantInstruction *set_push_constant_instruction = reinterpret_cast<const DrawListSetPushConstantInstruction *>(instruction);
				print_line("\tSET PUSH CONSTANT SIZE", set_push_constant_instruction->size);
				instruction_data_cursor += sizeof(DrawListSetPushConstantInstruction);
				instruction_data_cursor += set_push_constant_instruction->size;
			} break;
			case DrawListInstruction::TYPE_SET_SCISSOR: {
				const DrawListSetScissorInstruction *set_scissor_instruction = reinterpret_cast<const DrawListSetScissorInstruction *>(instruction);
				print_line("\tSET SCISSOR", set_scissor_instruction->rect);
				instruction_data_cursor += sizeof(DrawListSetScissorInstruction);
			} break;
			case DrawListInstruction::TYPE_SET_VIEWPORT: {
				const DrawListSetViewportInstruction *set_viewport_instruction = reinterpret_cast<const DrawListSetViewportInstruction *>(instruction);
				print_line("\tSET VIEWPORT", set_viewport_instruction->rect);
				instruction_data_cursor += sizeof(DrawListSetViewportInstruction);
			} break;
			case DrawListInstruction::TYPE_UNIFORM_SET_PREPARE_FOR_USE: {
				const DrawListUniformSetPrepareForUseInstruction *uniform_set_prepare_for_use_instruction = reinterpret_cast<const DrawListUniformSetPrepareForUseInstruction *>(instruction);
				print_line("\tUNIFORM SET PREPARE FOR USE ID", itos(uniform_set_prepare_for_use_instruction->uniform_set.id), "SHADER ID", itos(uniform_set_prepare_for_use_instruction->shader.id), "INDEX", uniform_set_prepare_for_use_instruction->set_index);
				instruction_data_cursor += sizeof(DrawListUniformSetPrepareForUseInstruction);
			} break;
			default:
				DEV_ASSERT(false && "Unknown draw list instruction type.");
				return;
		}

		instruction_data_cursor = GRAPH_ALIGN(instruction_data_cursor);
	}
}

void RenderingDeviceGraph::_print_raytracing_list(const uint8_t *p_instruction_data, uint32_t p_instruction_data_size) {
	uint32_t instruction_data_cursor = 0;
	while (instruction_data_cursor < p_instruction_data_size) {
		DEV_ASSERT((instruction_data_cursor + sizeof(RaytracingListInstruction)) <= p_instruction_data_size);

		const RaytracingListInstruction *instruction = reinterpret_cast<const RaytracingListInstruction *>(&p_instruction_data[instruction_data_cursor]);
		switch (instruction->type) {
			case RaytracingListInstruction::TYPE_BIND_PIPELINE: {
				const RaytracingListBindPipelineInstruction *bind_pipeline_instruction = reinterpret_cast<const RaytracingListBindPipelineInstruction *>(instruction);
				print_line("\tBIND PIPELINE ID", itos(bind_pipeline_instruction->pipeline.id));
				instruction_data_cursor += sizeof(RaytracingListBindPipelineInstruction);
			} break;
			case RaytracingListInstruction::TYPE_BIND_UNIFORM_SET: {
				const RaytracingListBindUniformSetInstruction *bind_uniform_set_instruction = reinterpret_cast<const RaytracingListBindUniformSetInstruction *>(instruction);
				print_line("\tBIND UNIFORM SET ID", itos(bind_uniform_set_instruction->uniform_set.id), "SHADER ID", itos(bind_uniform_set_instruction->shader.id));
				instruction_data_cursor += sizeof(RaytracingListBindUniformSetInstruction);
			} break;
			case RaytracingListInstruction::TYPE_SET_PUSH_CONSTANT: {
				const RaytracingListSetPushConstantInstruction *set_push_constant_instruction = reinterpret_cast<const RaytracingListSetPushConstantInstruction *>(instruction);
				print_line("\tSET PUSH CONSTANT SIZE", set_push_constant_instruction->size);
				instruction_data_cursor += sizeof(RaytracingListSetPushConstantInstruction);
				instruction_data_cursor += set_push_constant_instruction->size;
			} break;
			case RaytracingListInstruction::TYPE_TRACE_RAYS: {
				const RaytracingListTraceRaysInstruction *trace_rays_instruction = reinterpret_cast<const RaytracingListTraceRaysInstruction *>(instruction);
				print_line("\tTRACE RAYS WIDTH", itos(trace_rays_instruction->width), "HEIGHT", itos(trace_rays_instruction->height));
				instruction_data_cursor += sizeof(RaytracingListTraceRaysInstruction);
			} break;
			case RaytracingListInstruction::TYPE_UNIFORM_SET_PREPARE_FOR_USE: {
				const RaytracingListUniformSetPrepareForUseInstruction *uniform_set_prepare_for_use_instruction = reinterpret_cast<const RaytracingListUniformSetPrepareForUseInstruction *>(instruction);
				print_line("\tUNIFORM SET PREPARE FOR USE ID", itos(uniform_set_prepare_for_use_instruction->uniform_set.id), "SHADER ID", itos(uniform_set_prepare_for_use_instruction->shader.id), "INDEX", itos(uniform_set_prepare_for_use_instruction->set_index));
				instruction_data_cursor += sizeof(RaytracingListUniformSetPrepareForUseInstruction);
			} break;
			default:
				DEV_ASSERT(false && "Unknown raytracing list instruction type.");
				return;
		}
	}
}

void RenderingDeviceGraph::_print_compute_list(const uint8_t *p_instruction_data, uint32_t p_instruction_data_size) {
	uint32_t instruction_data_cursor = 0;
	while (instruction_data_cursor < p_instruction_data_size) {
		DEV_ASSERT((instruction_data_cursor + sizeof(ComputeListInstruction)) <= p_instruction_data_size);

		const ComputeListInstruction *instruction = reinterpret_cast<const ComputeListInstruction *>(&p_instruction_data[instruction_data_cursor]);
		switch (instruction->type) {
			case ComputeListInstruction::TYPE_BIND_PIPELINE: {
				const ComputeListBindPipelineInstruction *bind_pipeline_instruction = reinterpret_cast<const ComputeListBindPipelineInstruction *>(instruction);
				print_line("\tBIND PIPELINE ID", itos(bind_pipeline_instruction->pipeline.id));
				instruction_data_cursor += sizeof(ComputeListBindPipelineInstruction);
			} break;
			case ComputeListInstruction::TYPE_BIND_UNIFORM_SETS: {
				const ComputeListBindUniformSetsInstruction *bind_uniform_sets_instruction = reinterpret_cast<const ComputeListBindUniformSetsInstruction *>(instruction);
				print_line("\tBIND UNIFORM SETS COUNT", bind_uniform_sets_instruction->set_count);
				for (uint32_t i = 0; i < bind_uniform_sets_instruction->set_count; i++) {
					print_line("\tBIND UNIFORM SET ID", itos(bind_uniform_sets_instruction->uniform_set_ids()[i].id), "START INDEX", bind_uniform_sets_instruction->first_set_index, "DYNAMIC_OFFSETS", bind_uniform_sets_instruction->dynamic_offsets_mask);
				}
				instruction_data_cursor += sizeof(ComputeListBindUniformSetsInstruction) + sizeof(RDD::UniformSetID) * bind_uniform_sets_instruction->set_count;
			} break;
			case ComputeListInstruction::TYPE_DISPATCH: {
				const ComputeListDispatchInstruction *dispatch_instruction = reinterpret_cast<const ComputeListDispatchInstruction *>(instruction);
				print_line("\tDISPATCH", dispatch_instruction->x_groups, dispatch_instruction->y_groups, dispatch_instruction->z_groups);
				instruction_data_cursor += sizeof(ComputeListDispatchInstruction);
			} break;
			case ComputeListInstruction::TYPE_DISPATCH_INDIRECT: {
				const ComputeListDispatchIndirectInstruction *dispatch_indirect_instruction = reinterpret_cast<const ComputeListDispatchIndirectInstruction *>(instruction);
				print_line("\tDISPATCH INDIRECT BUFFER ID", itos(dispatch_indirect_instruction->buffer.id), "OFFSET", dispatch_indirect_instruction->offset);
				instruction_data_cursor += sizeof(ComputeListDispatchIndirectInstruction);
			} break;
			case ComputeListInstruction::TYPE_SET_PUSH_CONSTANT: {
				const ComputeListSetPushConstantInstruction *set_push_constant_instruction = reinterpret_cast<const ComputeListSetPushConstantInstruction *>(instruction);
				print_line("\tSET PUSH CONSTANT SIZE", set_push_constant_instruction->size);
				instruction_data_cursor += sizeof(ComputeListSetPushConstantInstruction);
				instruction_data_cursor += set_push_constant_instruction->size;
			} break;
			case ComputeListInstruction::TYPE_UNIFORM_SET_PREPARE_FOR_USE: {
				const ComputeListUniformSetPrepareForUseInstruction *uniform_set_prepare_for_use_instruction = reinterpret_cast<const ComputeListUniformSetPrepareForUseInstruction *>(instruction);
				print_line("\tUNIFORM SET PREPARE FOR USE ID", itos(uniform_set_prepare_for_use_instruction->uniform_set.id), "SHADER ID", itos(uniform_set_prepare_for_use_instruction->shader.id), "INDEX", itos(uniform_set_prepare_for_use_instruction->set_index));
				instruction_data_cursor += sizeof(ComputeListUniformSetPrepareForUseInstruction);
			} break;
			default:
				DEV_ASSERT(false && "Unknown compute list instruction type.");
				return;
		}

		instruction_data_cursor = GRAPH_ALIGN(instruction_data_cursor);
	}
}

void RenderingDeviceGraph::initialize(RDD *p_driver, RenderPassCreationFunction p_render_pass_creation_function, uint32_t p_frame_count, RDD::CommandQueueFamilyID p_secondary_command_queue_family, uint32_t p_secondary_command_buffers_per_frame) {
	DEV_ASSERT(p_driver != nullptr);
	DEV_ASSERT(p_render_pass_creation_function != nullptr);
	DEV_ASSERT(p_frame_count > 0);

	driver = p_driver;
	command_queue_family = p_secondary_command_queue_family;
	driver_workarounds = p_driver->get_driver_workarounds();
	render_pass_creation_function = p_render_pass_creation_function;
	frames.resize(p_frame_count);

	for (uint32_t i = 0; i < p_frame_count; i++) {
		frames[i].secondary_command_buffers.resize(p_secondary_command_buffers_per_frame);

		for (uint32_t j = 0; j < p_secondary_command_buffers_per_frame; j++) {
			SecondaryCommandBuffer &secondary = frames[i].secondary_command_buffers[j];
			secondary.command_pool = driver->command_pool_create(p_secondary_command_queue_family, RDD::COMMAND_BUFFER_TYPE_SECONDARY);
			secondary.command_buffer = driver->command_buffer_create(secondary.command_pool);
			secondary.task = WorkerThreadPool::INVALID_TASK_ID;
		}
	}

	driver_honors_barriers = driver->api_trait_get(RDD::API_TRAIT_HONORS_PIPELINE_BARRIERS);
	driver_clears_with_copy_engine = driver->api_trait_get(RDD::API_TRAIT_CLEARS_WITH_COPY_ENGINE);
	settled_reads_enabled = OS::get_singleton()->get_environment("BERLENGA_BUFFERS_APART") != "1"; // 1: every buffer followed alone, as before.
	driver_buffers_require_transitions = driver->api_trait_get(RDD::API_TRAIT_BUFFERS_REQUIRE_TRANSITIONS);
}

void RenderingDeviceGraph::finalize() {
	if (!frames.is_empty()) {
		_wait_for_secondary_command_buffer_tasks();
	}

	for (Frame &f : frames) {
		for (SecondaryCommandBuffer &secondary : f.secondary_command_buffers) {
			if (secondary.command_pool.id != 0) {
				driver->command_pool_free(secondary.command_pool);
			}
		}
	}

	frames.clear();
}

void RenderingDeviceGraph::begin() {
	// Frame overlap: this frame's sets become the previous frame's.
	frame_tail_command_index = -1;
	batch_pieces = 0;
	divided_batches = 0;
	previous_tail_valid = current_tail_valid;
	previous_late_groups = current_late_groups;
	current_tail_valid = false;
	current_late_groups = 0;
	tracker_set_current ^= 1;
	tail_trackers[tracker_set_current].clear();
	for (uint32_t g = 0; g < ASYNC_GROUP_MAX; g++) {
		group_trackers[tracker_set_current][g].clear();
	}
	command_data.clear();
	command_data_offsets.clear();
	command_normalization_barriers.clear();
	command_transition_barriers.clear();
	command_buffer_barriers.clear();
	command_acceleration_structure_barriers.clear();
	command_label_chars.clear();
	command_label_colors.clear();
	command_label_offsets.clear();
	command_list_nodes.clear();
	read_slice_list_nodes.clear();
	write_slice_list_nodes.clear();
	discardable_attachments.clear();
	command_count = 0;
	command_label_count = 0;
	command_timestamp_index = -1;
	command_synchronization_index = -1;
	frame_compute_list_commands.clear();
	async_scope_commands.clear();
	command_scope_group.clear();
	sky_scope_detached = false;
	sky_band_detached = false;
	for (int32_t &index : scope_timestamp_index) {
		index = -1;
	}
	command_synchronization_pending = false;
	command_label_index = -1;
	command_label_stack.clear();
	frames[frame].secondary_command_buffers_used = 0;
	draw_instruction_list.index = 0;
	compute_instruction_list.index = 0;
	tracking_frame++;
	settled_read_commands.clear();
	perf_feature_set(PERF_ADDRESS_READS, address_reads);
	perf_feature_set(PERF_ADDRESS_READS_SETTLED, address_reads_settled);
	address_reads = 0;
	address_reads_settled = 0;

#ifdef DEV_ENABLED
	write_dependency_counters.clear();
#endif
}

void RenderingDeviceGraph::add_blas_build(RDD::AccelerationStructureID p_acceleration_structure, RDD::BufferID p_scratch_buffer, ResourceTracker *p_dst_tracker, VectorView<ResourceTracker *> p_src_trackers) {
	int32_t command_index;
	RecordedBottomLevelAccelerationStructureBuildCommand *command = static_cast<RecordedBottomLevelAccelerationStructureBuildCommand *>(_allocate_command(sizeof(RecordedBottomLevelAccelerationStructureBuildCommand), command_index));
	command->type = RecordedCommand::TYPE_BOTTOM_LEVEL_ACCELERATION_STRUCTURE_BUILD;
	command->self_stages = RDD::PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT;
	command->acceleration_structure = p_acceleration_structure;
	command->scratch_buffer = p_scratch_buffer;

	thread_local LocalVector<ResourceTracker *> trackers;
	thread_local LocalVector<ResourceUsage> usages;

	// Sources and destination.
	uint32_t resource_count = p_src_trackers.size() + 1;
	trackers.resize(resource_count);
	usages.resize(resource_count);

	for (uint32_t i = 0; i < p_src_trackers.size(); ++i) {
		trackers[i] = p_src_trackers[i];
		usages[i] = RESOURCE_USAGE_STORAGE_BUFFER_READ;
	}

	trackers[resource_count - 1] = p_dst_tracker;
	usages[resource_count - 1] = RESOURCE_USAGE_ACCELERATION_STRUCTURE_READ_WRITE;

	_add_command_to_graph(trackers.ptr(), usages.ptr(), usages.size(), command_index, command);
}

void RenderingDeviceGraph::add_blas_update(RDD::AccelerationStructureID p_acceleration_structure, RDD::BufferID p_scratch_buffer, ResourceTracker *p_dst_tracker, VectorView<ResourceTracker *> p_src_trackers) {
	int32_t command_index;
	RecordedBottomLevelAccelerationStructureBuildCommand *command = static_cast<RecordedBottomLevelAccelerationStructureBuildCommand *>(_allocate_command(sizeof(RecordedBottomLevelAccelerationStructureBuildCommand), command_index));
	command->type = RecordedCommand::TYPE_BOTTOM_LEVEL_ACCELERATION_STRUCTURE_UPDATE;
	command->self_stages = RDD::PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT;
	command->acceleration_structure = p_acceleration_structure;
	command->scratch_buffer = p_scratch_buffer;

	thread_local LocalVector<ResourceTracker *> trackers;
	thread_local LocalVector<ResourceUsage> usages;

	uint32_t resource_count = p_src_trackers.size() + 1;
	trackers.resize(resource_count);
	usages.resize(resource_count);

	for (uint32_t i = 0; i < p_src_trackers.size(); ++i) {
		trackers[i] = p_src_trackers[i];
		usages[i] = RESOURCE_USAGE_STORAGE_BUFFER_READ;
	}

	trackers[resource_count - 1] = p_dst_tracker;
	usages[resource_count - 1] = RESOURCE_USAGE_ACCELERATION_STRUCTURE_READ_WRITE;

	_add_command_to_graph(trackers.ptr(), usages.ptr(), usages.size(), command_index, command);
}

void RenderingDeviceGraph::add_tlas_build(RDD::AccelerationStructureID p_acceleration_structure, RDD::BufferID p_scratch_buffer, RDD::BufferID p_instance_buffer, uint32_t p_instance_offset, uint32_t p_instance_count, ResourceTracker *p_dst_tracker, VectorView<ResourceTracker *> p_src_trackers) {
	int32_t command_index;
	RecordedTopLevelAccelerationStructureBuildCommand *command = static_cast<RecordedTopLevelAccelerationStructureBuildCommand *>(_allocate_command(sizeof(RecordedTopLevelAccelerationStructureBuildCommand), command_index));
	command->type = RecordedCommand::TYPE_TOP_LEVEL_ACCELERATION_STRUCTURE_BUILD;
	command->self_stages = RDD::PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT;
	command->acceleration_structure = p_acceleration_structure;
	command->scratch_buffer = p_scratch_buffer;
	command->instance_buffer = p_instance_buffer;
	command->instance_offset = p_instance_offset;
	command->instance_count = p_instance_count;

	thread_local LocalVector<ResourceTracker *> trackers;
	thread_local LocalVector<ResourceUsage> usages;

	// Sources and destination.
	uint32_t resource_count = p_src_trackers.size() + 1;
	trackers.resize(resource_count);
	usages.resize(resource_count);

	for (uint32_t i = 0; i < p_src_trackers.size(); ++i) {
		trackers[i] = p_src_trackers[i];
		usages[i] = RESOURCE_USAGE_ACCELERATION_STRUCTURE_READ;
	}

	trackers[resource_count - 1] = p_dst_tracker;
	usages[resource_count - 1] = RESOURCE_USAGE_ACCELERATION_STRUCTURE_READ_WRITE;

	_add_command_to_graph(trackers.ptr(), usages.ptr(), usages.size(), command_index, command);
}

void RenderingDeviceGraph::add_acceleration_structure_build_batch(VectorView<RecordedAccelerationStructureBuild> p_builds, bool p_async_compute, VectorView<uint32_t> p_piece_starts) {
	int32_t previous_index = -1;
	divided_batches += p_piece_starts.size() > 0 ? 1 : 0;
	for (uint32_t p = 0; p <= p_piece_starts.size(); p++) {
		const uint32_t first = p == 0 ? 0 : p_piece_starts[p - 1];
		const uint32_t last = p < p_piece_starts.size() ? p_piece_starts[p] : p_builds.size();
		DEV_ASSERT(first < last && last <= p_builds.size());

		const uint64_t command_size = sizeof(RecordedAccelerationStructureBuildBatchCommand) + (last - first) * sizeof(RecordedAccelerationStructureBuild);
		int32_t command_index;
		RecordedAccelerationStructureBuildBatchCommand *command = static_cast<RecordedAccelerationStructureBuildBatchCommand *>(_allocate_command(command_size, command_index));
		command->type = RecordedCommand::TYPE_ACCELERATION_STRUCTURE_BUILD_BATCH;
		command->self_stages = RDD::PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT;
		command->build_count = last - first;
		command->async_compute = p_async_compute;
		command->new_submission = p > 0;
		command->divided = p_piece_starts.size() > 0;

		RecordedAccelerationStructureBuild *builds = command->builds();
		for (uint32_t i = first; i < last; i++) {
			builds[i - first] = p_builds[i];
		}

		_add_command_to_graph(nullptr, nullptr, 0, command_index, command);
		if (previous_index >= 0) {
			// Only their order: the builds carry the barriers they need among themselves, whichever piece they are in.
			_add_adjacent_command(previous_index, command_index, command);
			batch_pieces++;
		}
		previous_index = command_index;
	}
}

void RenderingDeviceGraph::add_micromap_build(const RDD::MicromapBuild &p_build, ResourceTracker *p_dst_tracker, VectorView<ResourceTracker *> p_src_trackers) {
	DEV_ASSERT(p_dst_tracker != nullptr);

	int32_t command_index;
	RecordedMicromapBuildCommand *command = static_cast<RecordedMicromapBuildCommand *>(_allocate_command(sizeof(RecordedMicromapBuildCommand), command_index));
	command->type = RecordedCommand::TYPE_MICROMAP_BUILD;
	// Synchronization1 has no micromap build stage: the command waits and is waited on as all commands, and the
	// driver puts a full memory dependency on both sides of the build.
	command->self_stages = RDD::PIPELINE_STAGE_ALL_COMMANDS_BIT;
	command->build = p_build;

	thread_local LocalVector<ResourceTracker *> trackers;
	thread_local LocalVector<ResourceUsage> usages;

	const uint32_t resource_count = p_src_trackers.size() + 1;
	trackers.resize(resource_count);
	usages.resize(resource_count);
	for (uint32_t i = 0; i < p_src_trackers.size(); i++) {
		trackers[i] = p_src_trackers[i];
		usages[i] = RESOURCE_USAGE_STORAGE_BUFFER_READ;
	}
	trackers[resource_count - 1] = p_dst_tracker;
	usages[resource_count - 1] = RESOURCE_USAGE_STORAGE_BUFFER_READ_WRITE;

	_add_command_to_graph(trackers.ptr(), usages.ptr(), usages.size(), command_index, command);
}

void RenderingDeviceGraph::add_cluster_build(const RDD::ClusterBuild &p_build) {
	add_synchronization();

	int32_t command_index;
	RecordedClusterBuildCommand *command = static_cast<RecordedClusterBuildCommand *>(_allocate_command(sizeof(RecordedClusterBuildCommand), command_index));
	command->type = RecordedCommand::TYPE_CLUSTER_BUILD;
	// The driver puts a full memory dependency on both sides of the build; these stages order it in the graph.
	command->self_stages = RDD::PIPELINE_STAGE_ALL_COMMANDS_BIT;
	command->previous_stages = RDD::PIPELINE_STAGE_ALL_COMMANDS_BIT;
	command->build = p_build;
	_add_command_to_graph(nullptr, nullptr, 0, command_index, command);
	// Commands recorded after it, until the next synchronization, become adjacent to it; the ones after that wait too.
	command->next_stages = RDD::PIPELINE_STAGE_ALL_COMMANDS_BIT;
	add_synchronization();
}

void RenderingDeviceGraph::add_full_barrier() {
	add_synchronization();
	synchronization_from_full_barrier = true;

	int32_t command_index;
	RecordedCommand *command = _allocate_command(sizeof(RecordedCommand), command_index);
	command->type = RecordedCommand::TYPE_FULL_BARRIER;
	// Recorded commands only add the stages they use; earlier submissions need every stage.
	command->previous_stages = RDD::PIPELINE_STAGE_ALL_COMMANDS_BIT;
	command->memory_barrier.src_access = RDD::BARRIER_ACCESS_MEMORY_WRITE_BIT;
	command->memory_barrier.dst_access = RDD::BARRIER_ACCESS_MEMORY_READ_BIT | RDD::BARRIER_ACCESS_MEMORY_WRITE_BIT;
	_add_command_to_graph(nullptr, nullptr, 0, command_index, command);
	synchronization_from_full_barrier = false;
	// Only commands recorded before the next synchronization become adjacent; the ones after it must wait as well.
	command->next_stages = RDD::PIPELINE_STAGE_ALL_COMMANDS_BIT;
}

void RenderingDeviceGraph::add_buffer_clear(RDD::BufferID p_dst, ResourceTracker *p_dst_tracker, uint32_t p_offset, uint32_t p_size) {
	DEV_ASSERT(p_dst_tracker != nullptr);

	int32_t command_index;
	RecordedBufferClearCommand *command = static_cast<RecordedBufferClearCommand *>(_allocate_command(sizeof(RecordedBufferClearCommand), command_index));
	command->type = RecordedCommand::TYPE_BUFFER_CLEAR;
	command->buffer = p_dst;
	command->offset = p_offset;
	command->size = p_size;

	ResourceUsage usage;
	if (driver_clears_with_copy_engine) {
		command->self_stages = RDD::PIPELINE_STAGE_COPY_BIT;
		usage = RESOURCE_USAGE_COPY_TO;
	} else {
		// If the driver is uncapable of using the copy engine for clearing the buffer (e.g. D3D12), we must transition it to storage buffer read/write usage.
		command->self_stages = RDD::PIPELINE_STAGE_CLEAR_STORAGE_BIT;
		usage = RESOURCE_USAGE_STORAGE_BUFFER_READ_WRITE;
	}

	_add_command_to_graph(&p_dst_tracker, &usage, 1, command_index, command);
}

void RenderingDeviceGraph::add_buffer_copy(RDD::BufferID p_src, ResourceTracker *p_src_tracker, RDD::BufferID p_dst, ResourceTracker *p_dst_tracker, RDD::BufferCopyRegion p_region) {
	// Source tracker is allowed to be null as it could be a read-only buffer.
	DEV_ASSERT(p_dst_tracker != nullptr);

	int32_t command_index;
	RecordedBufferCopyCommand *command = static_cast<RecordedBufferCopyCommand *>(_allocate_command(sizeof(RecordedBufferCopyCommand), command_index));
	command->type = RecordedCommand::TYPE_BUFFER_COPY;
	command->self_stages = RDD::PIPELINE_STAGE_COPY_BIT;
	command->source = p_src;
	command->destination = p_dst;
	command->region = p_region;

	ResourceTracker *trackers[2] = { p_dst_tracker, p_src_tracker };
	ResourceUsage usages[2] = { RESOURCE_USAGE_COPY_TO, RESOURCE_USAGE_COPY_FROM };
	_add_command_to_graph(trackers, usages, p_src_tracker != nullptr ? 2 : 1, command_index, command);
}

void RenderingDeviceGraph::add_buffer_get_data(RDD::BufferID p_src, ResourceTracker *p_src_tracker, RDD::BufferID p_dst, RDD::BufferCopyRegion p_region) {
	// Source tracker is allowed to be null as it could be a read-only buffer.
	int32_t command_index;
	RecordedBufferGetDataCommand *command = static_cast<RecordedBufferGetDataCommand *>(_allocate_command(sizeof(RecordedBufferGetDataCommand), command_index));
	command->type = RecordedCommand::TYPE_BUFFER_GET_DATA;
	command->self_stages = RDD::PIPELINE_STAGE_COPY_BIT;
	command->source = p_src;
	command->destination = p_dst;
	command->region = p_region;

	if (p_src_tracker != nullptr) {
		ResourceUsage usage = RESOURCE_USAGE_COPY_FROM;
		_add_command_to_graph(&p_src_tracker, &usage, 1, command_index, command);
	} else {
		_add_command_to_graph(nullptr, nullptr, 0, command_index, command);
	}
}

void RenderingDeviceGraph::add_buffer_update(RDD::BufferID p_dst, ResourceTracker *p_dst_tracker, VectorView<RecordedBufferCopy> p_buffer_copies) {
	DEV_ASSERT(p_dst_tracker != nullptr);

	size_t buffer_copies_size = p_buffer_copies.size() * sizeof(RecordedBufferCopy);
	uint64_t command_size = sizeof(RecordedBufferUpdateCommand) + buffer_copies_size;
	int32_t command_index;
	RecordedBufferUpdateCommand *command = static_cast<RecordedBufferUpdateCommand *>(_allocate_command(command_size, command_index));
	command->type = RecordedCommand::TYPE_BUFFER_UPDATE;
	command->self_stages = RDD::PIPELINE_STAGE_COPY_BIT;
	command->destination = p_dst;
	command->buffer_copies_count = p_buffer_copies.size();

	RecordedBufferCopy *buffer_copies = command->buffer_copies();
	for (uint32_t i = 0; i < command->buffer_copies_count; i++) {
		buffer_copies[i] = p_buffer_copies[i];
	}

	ResourceUsage buffer_usage = RESOURCE_USAGE_COPY_TO;
	_add_command_to_graph(&p_dst_tracker, &buffer_usage, 1, command_index, command);
}

void RenderingDeviceGraph::add_buffer_update_untracked(RDD::BufferID p_dst, VectorView<RecordedBufferCopy> p_buffer_copies) {
	size_t buffer_copies_size = p_buffer_copies.size() * sizeof(RecordedBufferCopy);
	uint64_t command_size = sizeof(RecordedBufferUpdateCommand) + buffer_copies_size;
	int32_t command_index;
	RecordedBufferUpdateCommand *command = static_cast<RecordedBufferUpdateCommand *>(_allocate_command(command_size, command_index));
	command->type = RecordedCommand::TYPE_BUFFER_UPDATE;
	command->self_stages = RDD::PIPELINE_STAGE_COPY_BIT;
	command->destination = p_dst;
	command->buffer_copies_count = p_buffer_copies.size();

	RecordedBufferCopy *buffer_copies = command->buffer_copies();
	for (uint32_t i = 0; i < command->buffer_copies_count; i++) {
		buffer_copies[i] = p_buffer_copies[i];
	}

	_add_command_to_graph(nullptr, nullptr, 0, command_index, command);
}

void RenderingDeviceGraph::add_driver_callback(RDD::DriverCallback p_callback, void *p_userdata, VectorView<ResourceTracker *> p_trackers, VectorView<RenderingDeviceGraph::ResourceUsage> p_usages) {
	DEV_ASSERT(p_trackers.size() == p_usages.size());

	int32_t command_index;
	RecordedDriverCallbackCommand *command = static_cast<RecordedDriverCallbackCommand *>(_allocate_command(sizeof(RecordedDriverCallbackCommand), command_index));
	command->type = RecordedCommand::TYPE_DRIVER_CALLBACK;
	command->callback = p_callback;
	command->userdata = p_userdata;
	_add_command_to_graph((ResourceTracker **)p_trackers.ptr(), (ResourceUsage *)p_usages.ptr(), p_trackers.size(), command_index, command);
}

void RenderingDeviceGraph::add_raytracing_list_begin() {
	raytracing_instruction_list.clear();
	raytracing_instruction_list.index++;
}

void RenderingDeviceGraph::add_raytracing_list_bind_pipeline(RDD::RaytracingPipelineID p_pipeline) {
	RaytracingListBindPipelineInstruction *instruction = reinterpret_cast<RaytracingListBindPipelineInstruction *>(_allocate_raytracing_list_instruction(sizeof(RaytracingListBindPipelineInstruction)));
	instruction->type = RaytracingListInstruction::TYPE_BIND_PIPELINE;
	instruction->pipeline = p_pipeline;
	raytracing_instruction_list.stages.set_flag(RDD::PIPELINE_STAGE_RAY_TRACING_SHADER_BIT);
}

void RenderingDeviceGraph::add_raytracing_list_bind_uniform_set(RDD::ShaderID p_shader, RDD::UniformSetID p_uniform_set, uint32_t set_index) {
	RaytracingListBindUniformSetInstruction *instruction = reinterpret_cast<RaytracingListBindUniformSetInstruction *>(_allocate_raytracing_list_instruction(sizeof(RaytracingListBindUniformSetInstruction)));
	instruction->type = RaytracingListInstruction::TYPE_BIND_UNIFORM_SET;
	instruction->shader = p_shader;
	instruction->uniform_set = p_uniform_set;
	instruction->set_index = set_index;
}

void RenderingDeviceGraph::add_raytracing_list_set_push_constant(RDD::ShaderID p_shader, const void *p_data, uint32_t p_data_size) {
	uint32_t instruction_size = sizeof(RaytracingListSetPushConstantInstruction) + p_data_size;
	RaytracingListSetPushConstantInstruction *instruction = reinterpret_cast<RaytracingListSetPushConstantInstruction *>(_allocate_raytracing_list_instruction(instruction_size));
	instruction->type = RaytracingListInstruction::TYPE_SET_PUSH_CONSTANT;
	instruction->size = p_data_size;
	instruction->shader = p_shader;
	memcpy(instruction->data(), p_data, p_data_size);
}

void RenderingDeviceGraph::add_raytracing_list_trace_rays(const RDD::ShaderBindingTable &p_raygen_sbt, const RDD::ShaderBindingTable &p_miss_sbt, const RDD::ShaderBindingTable &p_hit_sbt, const RDD::ShaderBindingTable &p_callable_sbt, uint32_t p_width, uint32_t p_height, uint32_t p_depth) {
	RaytracingListTraceRaysInstruction *instruction = reinterpret_cast<RaytracingListTraceRaysInstruction *>(_allocate_raytracing_list_instruction(sizeof(RaytracingListTraceRaysInstruction)));
	instruction->type = RaytracingListInstruction::TYPE_TRACE_RAYS;
	instruction->raygen_sbt = p_raygen_sbt;
	instruction->miss_sbt = p_miss_sbt;
	instruction->hit_sbt = p_hit_sbt;
	instruction->callable_sbt = p_callable_sbt;
	instruction->width = p_width;
	instruction->height = p_height;
	instruction->depth = p_depth;
}

void RenderingDeviceGraph::add_raytracing_list_uniform_set_prepare_for_use(RDD::ShaderID p_shader, RDD::UniformSetID p_uniform_set, uint32_t set_index) {
	RaytracingListUniformSetPrepareForUseInstruction *instruction = reinterpret_cast<RaytracingListUniformSetPrepareForUseInstruction *>(_allocate_raytracing_list_instruction(sizeof(RaytracingListUniformSetPrepareForUseInstruction)));
	instruction->type = RaytracingListInstruction::TYPE_UNIFORM_SET_PREPARE_FOR_USE;
	instruction->shader = p_shader;
	instruction->uniform_set = p_uniform_set;
	instruction->set_index = set_index;
}

void RenderingDeviceGraph::add_raytracing_list_usage(ResourceTracker *p_tracker, ResourceUsage p_usage) {
	DEV_ASSERT(p_tracker != nullptr);

	p_tracker->reset_if_outdated(tracking_frame);

	if (p_tracker->raytracing_list_index != raytracing_instruction_list.index) {
		raytracing_instruction_list.command_trackers.push_back(p_tracker);
		raytracing_instruction_list.command_tracker_usages.push_back(p_usage);
		p_tracker->raytracing_list_index = raytracing_instruction_list.index;
		p_tracker->raytracing_list_usage = p_usage;
	} else if (p_tracker->raytracing_list_usage != p_usage) {
		_add_list_second_usage(raytracing_instruction_list, p_tracker, p_tracker->raytracing_list_usage, p_usage);
	}
}

void RenderingDeviceGraph::add_raytracing_list_usages(VectorView<ResourceTracker *> p_trackers, VectorView<ResourceUsage> p_usages) {
	DEV_ASSERT(p_trackers.size() == p_usages.size());

	for (uint32_t i = 0; i < p_trackers.size(); i++) {
		add_raytracing_list_usage(p_trackers[i], p_usages[i]);
	}
}

void RenderingDeviceGraph::add_raytracing_list_end() {
	int32_t command_index;
	uint32_t instruction_data_size = raytracing_instruction_list.data.size();
	uint32_t command_size = sizeof(RecordedRaytracingListCommand) + instruction_data_size;
	RecordedRaytracingListCommand *command = static_cast<RecordedRaytracingListCommand *>(_allocate_command(command_size, command_index));
	command->type = RecordedCommand::TYPE_RAYTRACING_LIST;
	command->self_stages = raytracing_instruction_list.stages;
	command->instruction_data_size = instruction_data_size;
	memcpy(command->instruction_data(), raytracing_instruction_list.data.ptr(), instruction_data_size);
	_add_list_second_access(raytracing_instruction_list, command);
	_add_command_to_graph(raytracing_instruction_list.command_trackers.ptr(), raytracing_instruction_list.command_tracker_usages.ptr(), raytracing_instruction_list.command_trackers.size(), command_index, command);
}

void RenderingDeviceGraph::add_compute_list_begin(RDD::BreadcrumbMarker p_phase, uint32_t p_breadcrumb_data) {
	compute_instruction_list.clear();
#if defined(DEBUG_ENABLED) || defined(DEV_ENABLED)
	compute_instruction_list.breadcrumb = p_breadcrumb_data | (p_phase & ((1 << 16) - 1));
#endif
	compute_instruction_list.index++;
	unlabelled_list_name = String();
}

void RenderingDeviceGraph::name_compute_list(const String &p_shader_name) {
	if (unlabelled_list_name.is_empty()) {
		unlabelled_list_name = p_shader_name.is_empty() ? String("Unlabelled compute") : p_shader_name;
	}
}

void RenderingDeviceGraph::add_compute_list_bind_pipeline(RDD::PipelineID p_pipeline) {
	ComputeListBindPipelineInstruction *instruction = reinterpret_cast<ComputeListBindPipelineInstruction *>(_allocate_compute_list_instruction(sizeof(ComputeListBindPipelineInstruction)));
	instruction->type = ComputeListInstruction::TYPE_BIND_PIPELINE;
	census_list.pipeline_binds++;
	instruction->pipeline = p_pipeline;
	compute_instruction_list.stages.set_flag(RDD::PIPELINE_STAGE_COMPUTE_SHADER_BIT);
}

void RenderingDeviceGraph::add_compute_list_bind_uniform_set(RDD::ShaderID p_shader, RDD::UniformSetID p_uniform_set, uint32_t set_index) {
	add_compute_list_bind_uniform_sets(p_shader, VectorView(&p_uniform_set, 1), set_index, 1);
}

void RenderingDeviceGraph::add_compute_list_bind_uniform_sets(RDD::ShaderID p_shader, VectorView<RDD::UniformSetID> p_uniform_sets, uint32_t p_first_set_index, uint32_t p_set_count) {
	DEV_ASSERT(p_uniform_sets.size() >= p_set_count);

	uint32_t instruction_size = sizeof(ComputeListBindUniformSetsInstruction) + sizeof(RDD::UniformSetID) * p_set_count;
	ComputeListBindUniformSetsInstruction *instruction = reinterpret_cast<ComputeListBindUniformSetsInstruction *>(_allocate_compute_list_instruction(instruction_size));
	instruction->type = ComputeListInstruction::TYPE_BIND_UNIFORM_SETS;
	instruction->shader = p_shader;
	instruction->first_set_index = p_first_set_index;
	instruction->set_count = p_set_count;
	instruction->dynamic_offsets_mask = driver->uniform_sets_get_dynamic_offsets(p_uniform_sets, p_shader, p_first_set_index, p_set_count);

	RDD::UniformSetID *ids = instruction->uniform_set_ids();
	for (uint32_t i = 0; i < p_set_count; i++) {
		ids[i] = p_uniform_sets[i];
	}
}

void RenderingDeviceGraph::add_compute_list_dispatch(uint32_t p_x_groups, uint32_t p_y_groups, uint32_t p_z_groups) {
	ComputeListDispatchInstruction *instruction = reinterpret_cast<ComputeListDispatchInstruction *>(_allocate_compute_list_instruction(sizeof(ComputeListDispatchInstruction)));
	instruction->type = ComputeListInstruction::TYPE_DISPATCH;
	census_list.dispatches++;
	instruction->x_groups = p_x_groups;
	instruction->y_groups = p_y_groups;
	instruction->z_groups = p_z_groups;
}

void RenderingDeviceGraph::add_compute_list_dispatch_indirect(RDD::BufferID p_buffer, uint32_t p_offset) {
	ComputeListDispatchIndirectInstruction *instruction = reinterpret_cast<ComputeListDispatchIndirectInstruction *>(_allocate_compute_list_instruction(sizeof(ComputeListDispatchIndirectInstruction)));
	instruction->type = ComputeListInstruction::TYPE_DISPATCH_INDIRECT;
	census_list.dispatches++;
	instruction->buffer = p_buffer;
	instruction->offset = p_offset;
	compute_instruction_list.stages.set_flag(RDD::PIPELINE_STAGE_DRAW_INDIRECT_BIT);
}

void RenderingDeviceGraph::add_compute_list_set_push_constant(RDD::ShaderID p_shader, const void *p_data, uint32_t p_data_size) {
	uint32_t instruction_size = sizeof(ComputeListSetPushConstantInstruction) + p_data_size;
	ComputeListSetPushConstantInstruction *instruction = reinterpret_cast<ComputeListSetPushConstantInstruction *>(_allocate_compute_list_instruction(instruction_size));
	instruction->type = ComputeListInstruction::TYPE_SET_PUSH_CONSTANT;
	instruction->size = p_data_size;
	instruction->shader = p_shader;
	memcpy(instruction->data(), p_data, p_data_size);
}

void RenderingDeviceGraph::add_compute_list_uniform_set_prepare_for_use(RDD::ShaderID p_shader, RDD::UniformSetID p_uniform_set, uint32_t set_index) {
	ComputeListUniformSetPrepareForUseInstruction *instruction = reinterpret_cast<ComputeListUniformSetPrepareForUseInstruction *>(_allocate_compute_list_instruction(sizeof(ComputeListUniformSetPrepareForUseInstruction)));
	instruction->type = ComputeListInstruction::TYPE_UNIFORM_SET_PREPARE_FOR_USE;
	instruction->shader = p_shader;
	instruction->uniform_set = p_uniform_set;
	instruction->set_index = set_index;
}

void RenderingDeviceGraph::add_compute_list_usage(ResourceTracker *p_tracker, ResourceUsage p_usage) {
	DEV_ASSERT(p_tracker != nullptr);

	p_tracker->reset_if_outdated(tracking_frame);

	if (p_tracker->compute_list_index != compute_instruction_list.index) {
		compute_instruction_list.command_trackers.push_back(p_tracker);
		compute_instruction_list.command_tracker_usages.push_back(p_usage);
		p_tracker->compute_list_index = compute_instruction_list.index;
		p_tracker->compute_list_usage = p_usage;
	} else if (p_tracker->compute_list_usage != p_usage) {
		_add_list_second_usage(compute_instruction_list, p_tracker, p_tracker->compute_list_usage, p_usage);
	}
}

void RenderingDeviceGraph::add_compute_list_usages(VectorView<ResourceTracker *> p_trackers, VectorView<ResourceUsage> p_usages) {
	DEV_ASSERT(p_trackers.size() == p_usages.size());

	for (uint32_t i = 0; i < p_trackers.size(); i++) {
		add_compute_list_usage(p_trackers[i], p_usages[i]);
	}
}

String RenderingDeviceGraph::_census_label(int32_t p_label_index) const {
	return p_label_index >= 0 ? String::utf8(&command_label_chars[command_label_offsets[p_label_index]]) : String("(no label: run with --gpu-markers)");
}

void RenderingDeviceGraph::_census_add_list(bool p_compute) {
	if (census_period == 0) {
		return;
	}
	const String label = _census_label(command_label_index) + (p_compute ? " [compute]" : " [draw]");
	MutexLock lock(census_mutex);
	CensusRow &row = census_rows[label];
	row.lists += 1;
	row.draws += census_list.draws;
	row.indirect_calls += census_list.indirect_calls;
	row.indirect_draws += census_list.indirect_draws;
	row.dispatches += census_list.dispatches;
	row.pipeline_binds += census_list.pipeline_binds;
	row.threads += census_list.threads;
	census_list = CensusRow();
}

// Once the frame is recorded: a store is only certain when no later command is left that could read the attachment.
void RenderingDeviceGraph::_census_add_attachments() {
	MutexLock lock(census_mutex);
	for (uint32_t i = 0; i < command_count; i++) {
		const RecordedCommand *command = reinterpret_cast<const RecordedCommand *>(&command_data[command_data_offsets[i]]);
		if (command->type != RecordedCommand::TYPE_DRAW_LIST) {
			continue;
		}
		const RecordedDrawListCommand *draw_list = static_cast<const RecordedDrawListCommand *>(command);
		if (draw_list->framebuffer_cache == nullptr) {
			continue; // The window's own.
		}
		const LocalVector<uint32_t> &texel_bytes = draw_list->framebuffer_cache->texel_bytes;
		const uint64_t texels = uint64_t(draw_list->region.get_area());
		uint64_t load_bytes = 0;
		uint64_t store_bytes = 0;
		for (uint32_t a = 0; a < draw_list->trackers_count && a < texel_bytes.size(); a++) {
			load_bytes += draw_list->load_ops()[a] == RDD::ATTACHMENT_LOAD_OP_LOAD ? texels * texel_bytes[a] : 0;
			store_bytes += draw_list->store_ops()[a] == RDD::ATTACHMENT_STORE_OP_STORE ? texels * texel_bytes[a] : 0;
		}
		CensusRow &row = census_rows[_census_label(command->label_index) + " [draw]"];
		row.load_bytes += load_bytes;
		row.store_bytes += store_bytes;
	}
}

void RenderingDeviceGraph::_census_print() {
	MutexLock lock(census_mutex);
	struct Entry {
		String label;
		CensusRow row;
		bool operator<(const Entry &p_other) const {
			return weight() > p_other.weight();
		}
		uint64_t weight() const {
			return row.draws + row.indirect_calls + row.dispatches + row.barrier_calls + (row.load_bytes + row.store_bytes) / (1024 * 1024);
		}
	};
	LocalVector<Entry> entries;
	CensusRow total;
	for (const KeyValue<String, CensusRow> &E : census_rows) {
		entries.push_back({ E.key, E.value });
		total.lists += E.value.lists;
		total.draws += E.value.draws;
		total.indirect_calls += E.value.indirect_calls;
		total.indirect_draws += E.value.indirect_draws;
		total.dispatches += E.value.dispatches;
		total.pipeline_binds += E.value.pipeline_binds;
		total.barrier_calls += E.value.barrier_calls;
		total.full_barrier_calls += E.value.full_barrier_calls;
		total.threads += E.value.threads;
		total.load_bytes += E.value.load_bytes;
		total.store_bytes += E.value.store_bytes;
	}
	entries.sort();
	const double n = double(MAX(census_frames, 1u));
	const double mb = n * 1e6;
	print_line(vformat("PASS CENSUS (per frame, mean of %d frames): lists %.1f, draws %.1f, indirect calls %.1f (%.1f draws), dispatches %.1f, pipeline binds %.1f, barrier calls %.1f (%.1f full), compute threads %.0f, attachments loaded %.2f MB, stored %.2f MB",
			census_frames, total.lists / n, total.draws / n, total.indirect_calls / n, total.indirect_draws / n, total.dispatches / n, total.pipeline_binds / n, total.barrier_calls / n, total.full_barrier_calls / n, total.threads / n, total.load_bytes / mb, total.store_bytes / mb));
	for (uint32_t i = 0; i < entries.size() && i < 40; i++) {
		const CensusRow &r = entries[i].row;
		print_line(vformat("\t%s: lists %.1f, draws %.1f, indirect %.1f (%.1f draws), dispatches %.1f, binds %.1f, barriers %.1f (%.1f full), threads %.0f, load %.2f MB, store %.2f MB",
				entries[i].label, r.lists / n, r.draws / n, r.indirect_calls / n, r.indirect_draws / n, r.dispatches / n, r.pipeline_binds / n, r.barrier_calls / n, r.full_barrier_calls / n, r.threads / n, r.load_bytes / mb, r.store_bytes / mb));
	}
	census_rows.clear();
	census_frames = 0;
}

void RenderingDeviceGraph::add_compute_list_end() {
	// A list recorded outside any label is named after its first shader, so GPU markers and the census show its owner.
	const bool shader_label = command_label_index < 0 && !unlabelled_list_name.is_empty() && wants_list_names();
	if (shader_label) {
		const CharString name = unlabelled_list_name.utf8();
		begin_label(Span<char>(const_cast<char *>(name.get_data()), name.length()), Color(0.5, 0.5, 0.5, 1.0));
	}
	_census_add_list(true);
	int32_t command_index;
	uint32_t instruction_data_size = compute_instruction_list.data.size();
	uint32_t command_size = sizeof(RecordedComputeListCommand) + instruction_data_size;
	RecordedComputeListCommand *command = static_cast<RecordedComputeListCommand *>(_allocate_command(command_size, command_index));
	command->type = RecordedCommand::TYPE_COMPUTE_LIST;
	command->self_stages = compute_instruction_list.stages;
	command->instruction_data_size = instruction_data_size;
	memcpy(command->instruction_data(), compute_instruction_list.data.ptr(), instruction_data_size);
	_add_list_second_access(compute_instruction_list, command);
	_add_command_to_graph(compute_instruction_list.command_trackers.ptr(), compute_instruction_list.command_tracker_usages.ptr(), compute_instruction_list.command_trackers.size(), command_index, command);
	if (compute_instruction_list.settled_reads) {
		settled_read_commands.push_back(command_index);
	}
	if (shader_label) {
		end_label();
	}
}

void RenderingDeviceGraph::add_draw_list_begin(FramebufferCache *p_framebuffer_cache, Rect2i p_region, VectorView<AttachmentOperation> p_attachment_operations, VectorView<RDD::RenderPassClearValue> p_attachment_clear_values, BitField<RDD::PipelineStageBits> p_stages, uint32_t p_breadcrumb, bool p_split_cmd_buffer) {
	_add_draw_list_begin(p_framebuffer_cache, RDD::RenderPassID(), RDD::FramebufferID(), p_region, p_attachment_operations, p_attachment_clear_values, p_stages, p_breadcrumb, p_split_cmd_buffer);
}

void RenderingDeviceGraph::add_draw_list_begin(RDD::RenderPassID p_render_pass, RDD::FramebufferID p_framebuffer, Rect2i p_region, VectorView<AttachmentOperation> p_attachment_operations, VectorView<RDD::RenderPassClearValue> p_attachment_clear_values, BitField<RDD::PipelineStageBits> p_stages, uint32_t p_breadcrumb, bool p_split_cmd_buffer) {
	_add_draw_list_begin(nullptr, p_render_pass, p_framebuffer, p_region, p_attachment_operations, p_attachment_clear_values, p_stages, p_breadcrumb, p_split_cmd_buffer);
}

void RenderingDeviceGraph::add_draw_list_bind_index_buffer(RDD::BufferID p_buffer, RDD::IndexBufferFormat p_format, uint32_t p_offset) {
	DrawListBindIndexBufferInstruction *instruction = reinterpret_cast<DrawListBindIndexBufferInstruction *>(_allocate_draw_list_instruction(sizeof(DrawListBindIndexBufferInstruction)));
	instruction->type = DrawListInstruction::TYPE_BIND_INDEX_BUFFER;
	instruction->buffer = p_buffer;
	instruction->format = p_format;
	instruction->offset = p_offset;

	if (instruction->buffer.id != 0) {
		draw_instruction_list.stages.set_flag(RDD::PIPELINE_STAGE_VERTEX_INPUT_BIT);
	}
}

void RenderingDeviceGraph::add_draw_list_bind_pipeline(RDD::PipelineID p_pipeline, BitField<RDD::PipelineStageBits> p_pipeline_stage_bits) {
	DrawListBindPipelineInstruction *instruction = reinterpret_cast<DrawListBindPipelineInstruction *>(_allocate_draw_list_instruction(sizeof(DrawListBindPipelineInstruction)));
	instruction->type = DrawListInstruction::TYPE_BIND_PIPELINE;
	census_list.pipeline_binds++;
	instruction->pipeline = p_pipeline;
	draw_instruction_list.stages = draw_instruction_list.stages | p_pipeline_stage_bits;
}

void RenderingDeviceGraph::add_draw_list_bind_uniform_set(RDD::ShaderID p_shader, RDD::UniformSetID p_uniform_set, uint32_t set_index) {
	add_draw_list_bind_uniform_sets(p_shader, VectorView(&p_uniform_set, 1), set_index, 1);
}

void RenderingDeviceGraph::add_draw_list_bind_uniform_sets(RDD::ShaderID p_shader, VectorView<RDD::UniformSetID> p_uniform_sets, uint32_t p_first_index, uint32_t p_set_count) {
	DEV_ASSERT(p_uniform_sets.size() >= p_set_count);

	uint32_t instruction_size = sizeof(DrawListBindUniformSetsInstruction) + sizeof(RDD::UniformSetID) * p_set_count;
	DrawListBindUniformSetsInstruction *instruction = reinterpret_cast<DrawListBindUniformSetsInstruction *>(_allocate_draw_list_instruction(instruction_size));
	instruction->type = DrawListInstruction::TYPE_BIND_UNIFORM_SETS;
	instruction->shader = p_shader;
	instruction->first_set_index = p_first_index;
	instruction->set_count = p_set_count;
	instruction->dynamic_offsets_mask = driver->uniform_sets_get_dynamic_offsets(p_uniform_sets, p_shader, p_first_index, p_set_count);

	for (uint32_t i = 0; i < p_set_count; i++) {
		instruction->uniform_set_ids()[i] = p_uniform_sets[i];
	}
}

void RenderingDeviceGraph::add_draw_list_bind_vertex_buffers(Span<RDD::BufferID> p_vertex_buffers, Span<uint64_t> p_vertex_buffer_offsets) {
	DEV_ASSERT(p_vertex_buffers.size() == p_vertex_buffer_offsets.size());

	uint32_t instruction_size = sizeof(DrawListBindVertexBuffersInstruction) + sizeof(RDD::BufferID) * p_vertex_buffers.size() + sizeof(uint64_t) * p_vertex_buffer_offsets.size();
	DrawListBindVertexBuffersInstruction *instruction = reinterpret_cast<DrawListBindVertexBuffersInstruction *>(_allocate_draw_list_instruction(instruction_size));
	instruction->type = DrawListInstruction::TYPE_BIND_VERTEX_BUFFERS;
	instruction->vertex_buffers_count = p_vertex_buffers.size();
	instruction->dynamic_offsets_mask = driver->buffer_get_dynamic_offsets(p_vertex_buffers);

	RDD::BufferID *vertex_buffers = instruction->vertex_buffers();
	uint64_t *vertex_buffer_offsets = instruction->vertex_buffer_offsets();
	for (uint32_t i = 0; i < instruction->vertex_buffers_count; i++) {
		vertex_buffers[i] = p_vertex_buffers[i];
		vertex_buffer_offsets[i] = p_vertex_buffer_offsets[i];
	}

	if (instruction->vertex_buffers_count > 0) {
		draw_instruction_list.stages.set_flag(RDD::PIPELINE_STAGE_VERTEX_INPUT_BIT);
	}
}

void RenderingDeviceGraph::add_draw_list_clear_attachments(VectorView<RDD::AttachmentClear> p_attachments_clear, VectorView<Rect2i> p_attachments_clear_rect) {
	uint32_t instruction_size = sizeof(DrawListClearAttachmentsInstruction) + sizeof(RDD::AttachmentClear) * p_attachments_clear.size() + sizeof(Rect2i) * p_attachments_clear_rect.size();
	DrawListClearAttachmentsInstruction *instruction = reinterpret_cast<DrawListClearAttachmentsInstruction *>(_allocate_draw_list_instruction(instruction_size));
	instruction->type = DrawListInstruction::TYPE_CLEAR_ATTACHMENTS;
	instruction->attachments_clear_count = p_attachments_clear.size();
	instruction->attachments_clear_rect_count = p_attachments_clear_rect.size();

	RDD::AttachmentClear *attachments_clear = instruction->attachments_clear();
	Rect2i *attachments_clear_rect = instruction->attachments_clear_rect();
	for (uint32_t i = 0; i < instruction->attachments_clear_count; i++) {
		attachments_clear[i] = p_attachments_clear[i];
	}

	for (uint32_t i = 0; i < instruction->attachments_clear_rect_count; i++) {
		attachments_clear_rect[i] = p_attachments_clear_rect[i];
	}
}

void RenderingDeviceGraph::add_draw_list_draw(uint32_t p_vertex_count, uint32_t p_instance_count) {
	DrawListDrawInstruction *instruction = reinterpret_cast<DrawListDrawInstruction *>(_allocate_draw_list_instruction(sizeof(DrawListDrawInstruction)));
	instruction->type = DrawListInstruction::TYPE_DRAW;
	census_list.draws++;
	instruction->vertex_count = p_vertex_count;
	instruction->instance_count = p_instance_count;
}

void RenderingDeviceGraph::add_draw_list_draw_indexed(uint32_t p_index_count, uint32_t p_instance_count, uint32_t p_first_index) {
	DrawListDrawIndexedInstruction *instruction = reinterpret_cast<DrawListDrawIndexedInstruction *>(_allocate_draw_list_instruction(sizeof(DrawListDrawIndexedInstruction)));
	instruction->type = DrawListInstruction::TYPE_DRAW_INDEXED;
	census_list.draws++;
	instruction->index_count = p_index_count;
	instruction->instance_count = p_instance_count;
	instruction->first_index = p_first_index;
}

void RenderingDeviceGraph::add_draw_list_draw_indirect(RDD::BufferID p_buffer, uint32_t p_offset, uint32_t p_draw_count, uint32_t p_stride) {
	DrawListDrawIndirectInstruction *instruction = reinterpret_cast<DrawListDrawIndirectInstruction *>(_allocate_draw_list_instruction(sizeof(DrawListDrawIndirectInstruction)));
	instruction->type = DrawListInstruction::TYPE_DRAW_INDIRECT;
	census_list.indirect_calls++;
	census_list.indirect_draws += p_draw_count;
	instruction->buffer = p_buffer;
	instruction->offset = p_offset;
	instruction->draw_count = p_draw_count;
	instruction->stride = p_stride;
	draw_instruction_list.stages.set_flag(RDD::PIPELINE_STAGE_DRAW_INDIRECT_BIT);
}

void RenderingDeviceGraph::add_draw_list_draw_mesh_tasks(uint32_t p_x, uint32_t p_y, uint32_t p_z) {
	DrawListDrawMeshTasksInstruction *instruction = reinterpret_cast<DrawListDrawMeshTasksInstruction *>(_allocate_draw_list_instruction(sizeof(DrawListDrawMeshTasksInstruction)));
	instruction->type = DrawListInstruction::TYPE_DRAW_MESH_TASKS;
	instruction->group_count[0] = p_x;
	instruction->group_count[1] = p_y;
	instruction->group_count[2] = p_z;
}

void RenderingDeviceGraph::add_draw_list_draw_mesh_tasks_indirect(RDD::BufferID p_buffer, uint32_t p_offset, uint32_t p_draw_count, uint32_t p_stride) {
	DrawListDrawIndirectInstruction *instruction = reinterpret_cast<DrawListDrawIndirectInstruction *>(_allocate_draw_list_instruction(sizeof(DrawListDrawIndirectInstruction)));
	instruction->type = DrawListInstruction::TYPE_DRAW_MESH_TASKS_INDIRECT;
	instruction->buffer = p_buffer;
	instruction->offset = p_offset;
	instruction->draw_count = p_draw_count;
	instruction->stride = p_stride;
	draw_instruction_list.stages.set_flag(RDD::PIPELINE_STAGE_DRAW_INDIRECT_BIT);
}

void RenderingDeviceGraph::add_draw_list_draw_indexed_indirect(RDD::BufferID p_buffer, uint32_t p_offset, uint32_t p_draw_count, uint32_t p_stride) {
	DrawListDrawIndexedIndirectInstruction *instruction = reinterpret_cast<DrawListDrawIndexedIndirectInstruction *>(_allocate_draw_list_instruction(sizeof(DrawListDrawIndexedIndirectInstruction)));
	instruction->type = DrawListInstruction::TYPE_DRAW_INDEXED_INDIRECT;
	census_list.indirect_calls++;
	census_list.indirect_draws += p_draw_count;
	instruction->buffer = p_buffer;
	instruction->offset = p_offset;
	instruction->draw_count = p_draw_count;
	instruction->stride = p_stride;
	draw_instruction_list.stages.set_flag(RDD::PIPELINE_STAGE_DRAW_INDIRECT_BIT);
}

void RenderingDeviceGraph::add_draw_list_draw_indexed_indirect_count(RDD::BufferID p_buffer, uint32_t p_offset, uint32_t p_count_offset, uint32_t p_max_draw_count, uint32_t p_stride, RDD::BufferID p_count_buffer) {
	DrawListDrawIndexedIndirectCountInstruction *instruction = reinterpret_cast<DrawListDrawIndexedIndirectCountInstruction *>(_allocate_draw_list_instruction(sizeof(DrawListDrawIndexedIndirectCountInstruction)));
	instruction->type = DrawListInstruction::TYPE_DRAW_INDEXED_INDIRECT_COUNT;
	instruction->buffer = p_buffer;
	instruction->offset = p_offset;
	instruction->count_buffer = p_count_buffer;
	instruction->count_offset = p_count_offset;
	instruction->max_draw_count = p_max_draw_count;
	instruction->stride = p_stride;
	draw_instruction_list.stages.set_flag(RDD::PIPELINE_STAGE_DRAW_INDIRECT_BIT);
}

void RenderingDeviceGraph::add_draw_list_execute_commands(RDD::CommandBufferID p_command_buffer) {
	DrawListExecuteCommandsInstruction *instruction = reinterpret_cast<DrawListExecuteCommandsInstruction *>(_allocate_draw_list_instruction(sizeof(DrawListExecuteCommandsInstruction)));
	instruction->type = DrawListInstruction::TYPE_EXECUTE_COMMANDS;
	instruction->command_buffer = p_command_buffer;
}

void RenderingDeviceGraph::add_draw_list_next_subpass(RDD::CommandBufferType p_command_buffer_type) {
	DrawListNextSubpassInstruction *instruction = reinterpret_cast<DrawListNextSubpassInstruction *>(_allocate_draw_list_instruction(sizeof(DrawListNextSubpassInstruction)));
	instruction->type = DrawListInstruction::TYPE_NEXT_SUBPASS;
	instruction->command_buffer_type = p_command_buffer_type;
}

void RenderingDeviceGraph::add_draw_list_set_blend_constants(const Color &p_color) {
	DrawListSetBlendConstantsInstruction *instruction = reinterpret_cast<DrawListSetBlendConstantsInstruction *>(_allocate_draw_list_instruction(sizeof(DrawListSetBlendConstantsInstruction)));
	instruction->type = DrawListInstruction::TYPE_SET_BLEND_CONSTANTS;
	instruction->color = p_color;
}

void RenderingDeviceGraph::add_draw_list_set_line_width(float p_width) {
	DrawListSetLineWidthInstruction *instruction = reinterpret_cast<DrawListSetLineWidthInstruction *>(_allocate_draw_list_instruction(sizeof(DrawListSetLineWidthInstruction)));
	instruction->type = DrawListInstruction::TYPE_SET_LINE_WIDTH;
	instruction->width = p_width;
}

void RenderingDeviceGraph::add_draw_list_set_push_constant(RDD::ShaderID p_shader, const void *p_data, uint32_t p_data_size) {
	uint32_t instruction_size = sizeof(DrawListSetPushConstantInstruction) + p_data_size;
	DrawListSetPushConstantInstruction *instruction = reinterpret_cast<DrawListSetPushConstantInstruction *>(_allocate_draw_list_instruction(instruction_size));
	instruction->type = DrawListInstruction::TYPE_SET_PUSH_CONSTANT;
	instruction->size = p_data_size;
	instruction->shader = p_shader;
	memcpy(instruction->data(), p_data, p_data_size);
}

void RenderingDeviceGraph::add_draw_list_set_scissor(Rect2i p_rect) {
	DrawListSetScissorInstruction *instruction = reinterpret_cast<DrawListSetScissorInstruction *>(_allocate_draw_list_instruction(sizeof(DrawListSetScissorInstruction)));
	instruction->type = DrawListInstruction::TYPE_SET_SCISSOR;
	instruction->rect = p_rect;
}

void RenderingDeviceGraph::add_draw_list_set_viewport(Rect2i p_rect) {
	DrawListSetViewportInstruction *instruction = reinterpret_cast<DrawListSetViewportInstruction *>(_allocate_draw_list_instruction(sizeof(DrawListSetViewportInstruction)));
	instruction->type = DrawListInstruction::TYPE_SET_VIEWPORT;
	instruction->rect = p_rect;
}

void RenderingDeviceGraph::add_draw_list_uniform_set_prepare_for_use(RDD::ShaderID p_shader, RDD::UniformSetID p_uniform_set, uint32_t set_index) {
	DrawListUniformSetPrepareForUseInstruction *instruction = reinterpret_cast<DrawListUniformSetPrepareForUseInstruction *>(_allocate_draw_list_instruction(sizeof(DrawListUniformSetPrepareForUseInstruction)));
	instruction->type = DrawListInstruction::TYPE_UNIFORM_SET_PREPARE_FOR_USE;
	instruction->shader = p_shader;
	instruction->uniform_set = p_uniform_set;
	instruction->set_index = set_index;
}

void RenderingDeviceGraph::add_draw_list_usage(ResourceTracker *p_tracker, ResourceUsage p_usage, bool p_pre_raster) {
	p_tracker->reset_if_outdated(tracking_frame);

	ResourceTracker *root_tracker = p_tracker->parent != nullptr ? p_tracker->parent : p_tracker;
	root_tracker->reset_if_outdated(tracking_frame);
	root_tracker->pre_raster = p_pre_raster || (root_tracker->pre_raster_list_index == draw_instruction_list.index && root_tracker->pre_raster);
	root_tracker->pre_raster_list_index = draw_instruction_list.index;

	if (p_tracker->draw_list_index != draw_instruction_list.index) {
		draw_instruction_list.command_trackers.push_back(p_tracker);
		draw_instruction_list.command_tracker_usages.push_back(p_usage);
		p_tracker->draw_list_index = draw_instruction_list.index;
		p_tracker->draw_list_usage = p_usage;
	} else if (p_tracker->draw_list_usage != p_usage) {
		_add_list_second_usage(draw_instruction_list, p_tracker, p_tracker->draw_list_usage, p_usage);
	}
}

void RenderingDeviceGraph::add_draw_list_usages(VectorView<ResourceTracker *> p_trackers, VectorView<ResourceUsage> p_usages, VectorView<uint32_t> p_bindings, uint64_t p_pre_raster_bindings) {
	DEV_ASSERT(p_trackers.size() == p_usages.size());

	for (uint32_t i = 0; i < p_trackers.size(); i++) {
		const bool pre_raster = i >= p_bindings.size() || (p_pre_raster_bindings >> MIN(p_bindings[i], 63u)) & 1;
		add_draw_list_usage(p_trackers[i], p_usages[i], pre_raster);
	}
}

void RenderingDeviceGraph::add_draw_list_end() {
	_census_add_list(false);
	FramebufferCache *framebuffer_cache = draw_instruction_list.framebuffer_cache;
	int32_t command_index;
	uint32_t clear_values_size = sizeof(RDD::RenderPassClearValue) * draw_instruction_list.attachment_clear_values.size();
	uint32_t trackers_count = framebuffer_cache != nullptr ? framebuffer_cache->trackers.size() : 0;
	uint32_t trackers_and_ops_size = (sizeof(ResourceTracker *) + sizeof(RDD::AttachmentLoadOp) + sizeof(RDD::AttachmentStoreOp)) * trackers_count;
	uint32_t instruction_data_size = draw_instruction_list.data.size();
	uint32_t command_size = sizeof(RecordedDrawListCommand) + clear_values_size + trackers_and_ops_size + instruction_data_size;
	RecordedDrawListCommand *command = static_cast<RecordedDrawListCommand *>(_allocate_command(command_size, command_index));
	command->type = RecordedCommand::TYPE_DRAW_LIST;
	command->self_stages = draw_instruction_list.stages;
	command->framebuffer_cache = framebuffer_cache;
	command->render_pass = draw_instruction_list.render_pass;
	command->framebuffer = draw_instruction_list.framebuffer;
	command->instruction_data_size = instruction_data_size;
	command->command_buffer_type = RDD::COMMAND_BUFFER_TYPE_PRIMARY;
	command->region = draw_instruction_list.region;
#if defined(DEBUG_ENABLED) || defined(DEV_ENABLED)
	command->breadcrumb = draw_instruction_list.breadcrumb;
#endif
	command->split_cmd_buffer = draw_instruction_list.split_cmd_buffer;
	command->clear_values_count = draw_instruction_list.attachment_clear_values.size();
	command->trackers_count = trackers_count;

	// Initialize the load and store operations to their default behaviors. The store behavior will be modified if a command depends on the result of this render pass.
	uint32_t attachment_op_count = draw_instruction_list.attachment_operations.size();
	ResourceTracker **trackers = command->trackers();
	RDD::AttachmentLoadOp *load_ops = command->load_ops();
	RDD::AttachmentStoreOp *store_ops = command->store_ops();
	for (uint32_t i = 0; i < command->trackers_count; i++) {
		ResourceTracker *resource_tracker = framebuffer_cache->trackers[i];
		if (resource_tracker != nullptr) {
			if (i < command->clear_values_count && i < attachment_op_count && draw_instruction_list.attachment_operations[i] == ATTACHMENT_OPERATION_CLEAR) {
				load_ops[i] = RDD::ATTACHMENT_LOAD_OP_CLEAR;
			} else if (i < attachment_op_count && draw_instruction_list.attachment_operations[i] == ATTACHMENT_OPERATION_IGNORE) {
				load_ops[i] = RDD::ATTACHMENT_LOAD_OP_DONT_CARE;
			} else if (resource_tracker->is_discardable) {
				bool resource_has_parent = resource_tracker->parent != nullptr;
				ResourceTracker *search_tracker = resource_has_parent ? resource_tracker->parent : resource_tracker;
				search_tracker->reset_if_outdated(tracking_frame);
				bool resource_was_modified_this_frame = search_tracker->write_command_or_list_index >= 0 || carried_attachments.has(search_tracker);
				load_ops[i] = resource_was_modified_this_frame ? RDD::ATTACHMENT_LOAD_OP_LOAD : RDD::ATTACHMENT_LOAD_OP_DONT_CARE;
			} else {
				load_ops[i] = RDD::ATTACHMENT_LOAD_OP_LOAD;
			}

			store_ops[i] = resource_tracker->is_discardable ? RDD::ATTACHMENT_STORE_OP_DONT_CARE : RDD::ATTACHMENT_STORE_OP_STORE;
			if (resource_tracker->is_discardable) {
				discardable_attachments.push_back(resource_tracker->parent != nullptr ? resource_tracker->parent : resource_tracker);
			}
		} else {
			load_ops[i] = RDD::ATTACHMENT_LOAD_OP_DONT_CARE;
			store_ops[i] = RDD::ATTACHMENT_STORE_OP_DONT_CARE;
		}

		trackers[i] = resource_tracker;
	}

	RDD::RenderPassClearValue *clear_values = command->clear_values();
	for (uint32_t i = 0; i < command->clear_values_count; i++) {
		clear_values[i] = draw_instruction_list.attachment_clear_values[i];
	}

	memcpy(command->instruction_data(), draw_instruction_list.data.ptr(), instruction_data_size);
	_add_list_second_access(draw_instruction_list, command);
	_add_command_to_graph(draw_instruction_list.command_trackers.ptr(), draw_instruction_list.command_tracker_usages.ptr(), draw_instruction_list.command_trackers.size(), command_index, command);
	if (draw_instruction_list.settled_reads) {
		settled_read_commands.push_back(command_index);
	}
}

void RenderingDeviceGraph::add_texture_clear_color(RDD::TextureID p_dst, ResourceTracker *p_dst_tracker, const Color &p_color, const RDD::TextureSubresourceRange &p_range) {
	DEV_ASSERT(p_dst_tracker != nullptr);

	int32_t command_index;
	RecordedTextureClearColorCommand *command = static_cast<RecordedTextureClearColorCommand *>(_allocate_command(sizeof(RecordedTextureClearColorCommand), command_index));
	command->type = RecordedCommand::TYPE_TEXTURE_CLEAR_COLOR;
	command->texture = p_dst;
	command->color = p_color;
	command->range = p_range;

	ResourceUsage usage;
	if (driver_clears_with_copy_engine) {
		command->self_stages = RDD::PIPELINE_STAGE_COPY_BIT;
		usage = RESOURCE_USAGE_COPY_TO;
	} else {
		// If the driver is uncapable of using the copy engine for clearing the image (e.g. D3D12), we must either transition the
		// resource to a render target or a storage image as that's the only two ways it can perform the operation.
		if (p_dst_tracker->texture_usage & RDD::TEXTURE_USAGE_COLOR_ATTACHMENT_BIT) {
			command->self_stages = RDD::PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
			usage = RESOURCE_USAGE_ATTACHMENT_COLOR_READ_WRITE;
		} else {
			command->self_stages = RDD::PIPELINE_STAGE_CLEAR_STORAGE_BIT;
			usage = RESOURCE_USAGE_STORAGE_IMAGE_READ_WRITE;
		}
	}

	_add_command_to_graph(&p_dst_tracker, &usage, 1, command_index, command);
}

void RenderingDeviceGraph::add_texture_clear_depth_stencil(RDD::TextureID p_dst, ResourceTracker *p_dst_tracker, float p_depth, uint8_t p_stencil, const RDD::TextureSubresourceRange &p_range) {
	DEV_ASSERT(p_dst_tracker != nullptr);

	int32_t command_index;
	RecordedTextureClearDepthStencilCommand *command = static_cast<RecordedTextureClearDepthStencilCommand *>(_allocate_command(sizeof(RecordedTextureClearDepthStencilCommand), command_index));
	command->type = RecordedCommand::TYPE_TEXTURE_CLEAR_DEPTH_STENCIL;
	command->texture = p_dst;
	command->depth = p_depth;
	command->stencil = p_stencil;
	command->range = p_range;

	ResourceUsage usage;
	if (driver_clears_with_copy_engine) {
		command->self_stages = RDD::PIPELINE_STAGE_COPY_BIT;
		usage = RESOURCE_USAGE_COPY_TO;
	} else {
		// If the driver is uncapable of using the copy engine for clearing the image (e.g. D3D12), we must transition the
		// resource to a depth stencil as that's the only way it can perform the operation.
		command->self_stages = RDD::PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | RDD::PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
		usage = RESOURCE_USAGE_ATTACHMENT_DEPTH_STENCIL_READ_WRITE;
	}

	_add_command_to_graph(&p_dst_tracker, &usage, 1, command_index, command);
}

void RenderingDeviceGraph::add_texture_copies(VectorView<TextureCopy> p_copies, VectorView<ResourceTracker *> p_src_trackers, RDD::TextureID p_dst, ResourceTracker *p_dst_tracker) {
	DEV_ASSERT(p_dst_tracker != nullptr);

	int32_t command_index;
	uint64_t command_size = sizeof(RecordedTextureCopyCommand) + p_copies.size() * sizeof(TextureCopy);
	RecordedTextureCopyCommand *command = static_cast<RecordedTextureCopyCommand *>(_allocate_command(command_size, command_index));
	command->type = RecordedCommand::TYPE_TEXTURE_COPY;
	command->self_stages = RDD::PIPELINE_STAGE_COPY_BIT;
	command->to_texture = p_dst;
	command->texture_copies_count = p_copies.size();

	thread_local LocalVector<ResourceTracker *> trackers;
	thread_local LocalVector<ResourceUsage> usages;
	trackers.clear();
	usages.clear();
	trackers.push_back(p_dst_tracker);
	usages.push_back(RESOURCE_USAGE_COPY_TO);
	for (uint32_t i = 0; i < p_src_trackers.size(); i++) {
		DEV_ASSERT(p_src_trackers[i] != nullptr);
		trackers.push_back(p_src_trackers[i]);
		usages.push_back(RESOURCE_USAGE_COPY_FROM);
	}
	TextureCopy *copies = command->texture_copies();
	for (uint32_t i = 0; i < p_copies.size(); i++) {
		copies[i] = p_copies[i];
	}
	_add_command_to_graph(trackers.ptr(), usages.ptr(), trackers.size(), command_index, command);
}

void RenderingDeviceGraph::add_texture_get_data(RDD::TextureID p_src, ResourceTracker *p_src_tracker, RDD::BufferID p_dst, VectorView<RDD::BufferTextureCopyRegion> p_buffer_texture_copy_regions, ResourceTracker *p_dst_tracker) {
	DEV_ASSERT(p_src_tracker != nullptr);

	int32_t command_index;
	uint64_t command_size = sizeof(RecordedTextureGetDataCommand) + p_buffer_texture_copy_regions.size() * sizeof(RDD::BufferTextureCopyRegion);
	RecordedTextureGetDataCommand *command = static_cast<RecordedTextureGetDataCommand *>(_allocate_command(command_size, command_index));
	command->type = RecordedCommand::TYPE_TEXTURE_GET_DATA;
	command->self_stages = RDD::PIPELINE_STAGE_COPY_BIT;
	command->from_texture = p_src;
	command->to_buffer = p_dst;
	command->buffer_texture_copy_regions_count = p_buffer_texture_copy_regions.size();

	RDD::BufferTextureCopyRegion *buffer_texture_copy_regions = command->buffer_texture_copy_regions();
	for (uint32_t i = 0; i < command->buffer_texture_copy_regions_count; i++) {
		buffer_texture_copy_regions[i] = p_buffer_texture_copy_regions[i];
	}

	if (p_dst_tracker != nullptr) {
		// Add the optional destination tracker if it was provided.
		ResourceTracker *trackers[2] = { p_dst_tracker, p_src_tracker };
		ResourceUsage usages[2] = { RESOURCE_USAGE_COPY_TO, RESOURCE_USAGE_COPY_FROM };
		_add_command_to_graph(trackers, usages, 2, command_index, command);
	} else {
		ResourceUsage usage = RESOURCE_USAGE_COPY_FROM;
		_add_command_to_graph(&p_src_tracker, &usage, 1, command_index, command);
	}
}

void RenderingDeviceGraph::add_texture_resolve(RDD::TextureID p_src, ResourceTracker *p_src_tracker, RDD::TextureID p_dst, ResourceTracker *p_dst_tracker, uint32_t p_src_layer, uint32_t p_src_mipmap, uint32_t p_dst_layer, uint32_t p_dst_mipmap) {
	DEV_ASSERT(p_src_tracker != nullptr);
	DEV_ASSERT(p_dst_tracker != nullptr);

	int32_t command_index;
	RecordedTextureResolveCommand *command = static_cast<RecordedTextureResolveCommand *>(_allocate_command(sizeof(RecordedTextureResolveCommand), command_index));
	command->type = RecordedCommand::TYPE_TEXTURE_RESOLVE;
	command->self_stages = RDD::PIPELINE_STAGE_RESOLVE_BIT;
	command->from_texture = p_src;
	command->to_texture = p_dst;
	command->src_layer = p_src_layer;
	command->src_mipmap = p_src_mipmap;
	command->dst_layer = p_dst_layer;
	command->dst_mipmap = p_dst_mipmap;

	ResourceTracker *trackers[2] = { p_dst_tracker, p_src_tracker };
	ResourceUsage usages[2] = { RESOURCE_USAGE_RESOLVE_TO, RESOURCE_USAGE_RESOLVE_FROM };
	_add_command_to_graph(trackers, usages, 2, command_index, command);
}

void RenderingDeviceGraph::add_texture_update(RDD::TextureID p_dst, ResourceTracker *p_dst_tracker, VectorView<RecordedBufferToTextureCopy> p_buffer_copies, VectorView<ResourceTracker *> p_buffer_trackers) {
	DEV_ASSERT(p_dst_tracker != nullptr);

	int32_t command_index;
	uint64_t command_size = sizeof(RecordedTextureUpdateCommand) + p_buffer_copies.size() * sizeof(RecordedBufferToTextureCopy);
	RecordedTextureUpdateCommand *command = static_cast<RecordedTextureUpdateCommand *>(_allocate_command(command_size, command_index));
	command->type = RecordedCommand::TYPE_TEXTURE_UPDATE;
	command->self_stages = RDD::PIPELINE_STAGE_COPY_BIT;
	command->to_texture = p_dst;
	command->buffer_to_texture_copies_count = p_buffer_copies.size();

	RecordedBufferToTextureCopy *buffer_to_texture_copies = command->buffer_to_texture_copies();
	for (uint32_t i = 0; i < command->buffer_to_texture_copies_count; i++) {
		buffer_to_texture_copies[i] = p_buffer_copies[i];
	}

	if (p_buffer_trackers.size() > 0) {
		// Add the optional buffer trackers if they were provided.
		thread_local LocalVector<ResourceTracker *> trackers;
		thread_local LocalVector<ResourceUsage> usages;
		trackers.clear();
		usages.clear();
		for (uint32_t i = 0; i < p_buffer_trackers.size(); i++) {
			trackers.push_back(p_buffer_trackers[i]);
			usages.push_back(RESOURCE_USAGE_COPY_FROM);
		}

		trackers.push_back(p_dst_tracker);
		usages.push_back(RESOURCE_USAGE_COPY_TO);

		_add_command_to_graph(trackers.ptr(), usages.ptr(), trackers.size(), command_index, command);
	} else {
		ResourceUsage usage = RESOURCE_USAGE_COPY_TO;
		_add_command_to_graph(&p_dst_tracker, &usage, 1, command_index, command);
	}
}

void RenderingDeviceGraph::add_capture_timestamp(RDD::QueryPoolID p_query_pool, uint32_t p_index, RDD::QueryPoolID p_statistics_pool) {
	int32_t command_index;
	RecordedCaptureTimestampCommand *command = static_cast<RecordedCaptureTimestampCommand *>(_allocate_command(sizeof(RecordedCaptureTimestampCommand), command_index));
	command->type = RecordedCommand::TYPE_CAPTURE_TIMESTAMP;
	command->self_stages = 0;
	command->pool = p_query_pool;
	command->index = p_index;
	command->statistics_pool = p_statistics_pool;
	_add_command_to_graph(nullptr, nullptr, 0, command_index, command);
}

void RenderingDeviceGraph::_end_statistics_query(RDD::CommandBufferID p_command_buffer) {
	if (statistics_active_pool) {
		driver->command_end_query(p_command_buffer, statistics_active_pool, statistics_active_index);
		statistics_active_pool = RDD::QueryPoolID();
	}
}

void RenderingDeviceGraph::add_synchronization() {
	// Synchronization is only acknowledged if commands have been recorded on the graph already.
	if (command_count > 0) {
		command_synchronization_pending = true;
	}
}

void RenderingDeviceGraph::begin_label(const Span<char> &p_label_name, const Color &p_color) {
	uint32_t command_label_offset = command_label_chars.size();
	int command_label_size = p_label_name.size();
	command_label_chars.resize(command_label_offset + command_label_size + 1);
	memcpy(&command_label_chars[command_label_offset], p_label_name.ptr(), command_label_size);
	command_label_chars[command_label_offset + command_label_size] = '\0';
	command_label_colors.push_back(p_color);
	command_label_offsets.push_back(command_label_offset);
	command_label_stack.push_back(command_label_index);
	command_label_index = command_label_count;
	command_label_count++;
}

void RenderingDeviceGraph::end_label() {
	// What follows an inner label still belongs to the one around it.
	command_label_index = -1;
	if (!command_label_stack.is_empty()) {
		command_label_index = command_label_stack[command_label_stack.size() - 1];
		command_label_stack.resize(command_label_stack.size() - 1);
	}
}

void RenderingDeviceGraph::carry_discardable_attachments() {
	for (uint32_t i = 0; i < command_count; i++) {
		RecordedDrawListCommand *command = reinterpret_cast<RecordedDrawListCommand *>(&command_data[command_data_offsets[i]]);
		if (command->type != RecordedCommand::TYPE_DRAW_LIST) {
			continue;
		}
		for (uint32_t j = 0; j < command->trackers_count; j++) {
			if (command->trackers()[j] != nullptr) {
				command->store_ops()[j] = RDD::ATTACHMENT_STORE_OP_STORE;
			}
		}
	}
	for (const ResourceTracker *tracker : discardable_attachments) {
		carried_attachments.insert(tracker);
	}
}

void RenderingDeviceGraph::end(bool p_reorder_commands, bool p_full_barriers, RDD::CommandBufferID &r_command_buffer, CommandBufferPool &r_command_buffer_pool) {
	if (command_count == 0) {
		// No commands have been logged, do nothing.
		return;
	}

	thread_local LocalVector<RecordedCommandSort> commands_sorted;
	if (p_reorder_commands) {
		thread_local LocalVector<int64_t> command_stack;
		thread_local LocalVector<int32_t> sorted_command_indices;
		thread_local LocalVector<uint32_t> command_degrees;
		int32_t adjacency_list_index = 0;
		int32_t command_index;

		// Count all the incoming connections to every node by traversing their adjacency list.
		command_degrees.resize(command_count);
		memset(command_degrees.ptr(), 0, sizeof(uint32_t) * command_degrees.size());
		for (uint32_t i = 0; i < command_count; i++) {
			const RecordedCommand &recorded_command = *reinterpret_cast<const RecordedCommand *>(&command_data[command_data_offsets[i]]);
			adjacency_list_index = recorded_command.adjacent_command_list_index;
			while (adjacency_list_index >= 0) {
				const RecordedCommandListNode &command_list_node = command_list_nodes[adjacency_list_index];
				DEV_ASSERT((command_list_node.command_index != int32_t(i)) && "Command can't have itself as a dependency.");
				command_degrees[command_list_node.command_index] += 1;
				adjacency_list_index = command_list_node.next_list_index;
			}
		}

		// Push to the stack all nodes that have no incoming connections.
		command_stack.clear();
		for (uint32_t i = 0; i < command_count; i++) {
			if (command_degrees[i] == 0) {
				command_stack.push_back(i);
			}
		}

		sorted_command_indices.clear();
		while (!command_stack.is_empty()) {
			// Pop command from the stack.
			command_index = command_stack[command_stack.size() - 1];
			command_stack.resize(command_stack.size() - 1);

			// Add it to the sorted commands.
			sorted_command_indices.push_back(command_index);

			// Search for its adjacents and lower their degree for every visit. If the degree reaches zero, we push the command to the stack.
			const uint32_t command_data_offset = command_data_offsets[command_index];
			const RecordedCommand &recorded_command = *reinterpret_cast<const RecordedCommand *>(&command_data[command_data_offset]);
			adjacency_list_index = recorded_command.adjacent_command_list_index;
			while (adjacency_list_index >= 0) {
				const RecordedCommandListNode &command_list_node = command_list_nodes[adjacency_list_index];
				uint32_t &command_degree = command_degrees[command_list_node.command_index];
				DEV_ASSERT(command_degree > 0);
				command_degree--;
				if (command_degree == 0) {
					command_stack.push_back(command_list_node.command_index);
				}

				adjacency_list_index = command_list_node.next_list_index;
			}
		}

		// Batch buffer, texture, draw lists and compute operations together.
		const uint32_t PriorityTable[] = {
			0, // TYPE_NONE
			6, // TYPE_BOTTOM_LEVEL_ACCELERATION_STRUCTURE_BUILD
			6, // TYPE_TOP_LEVEL_ACCELERATION_STRUCTURE_BUILD
			1, // TYPE_BUFFER_CLEAR
			1, // TYPE_BUFFER_COPY
			1, // TYPE_BUFFER_GET_DATA
			1, // TYPE_BUFFER_UPDATE
			4, // TYPE_COMPUTE_LIST
			7, // TYPE_RAYTRACING_LIST
			3, // TYPE_DRAW_LIST
			2, // TYPE_TEXTURE_CLEAR_COLOR
			2, // TYPE_TEXTURE_CLEAR_DEPTH_STENCIL
			2, // TYPE_TEXTURE_COPY
			2, // TYPE_TEXTURE_GET_DATA
			2, // TYPE_TEXTURE_RESOLVE
			2, // TYPE_TEXTURE_UPDATE
			2, // TYPE_CAPTURE_TIMESTAMP
			5, // TYPE_DRIVER_CALLBACK
			6, // TYPE_BOTTOM_LEVEL_ACCELERATION_STRUCTURE_UPDATE
			6, // TYPE_ACCELERATION_STRUCTURE_BUILD_BATCH
			0, // TYPE_FULL_BARRIER
			6, // TYPE_MICROMAP_BUILD
			6, // TYPE_CLUSTER_BUILD
		};
		static_assert(std_size(PriorityTable) == RecordedCommand::TYPE_MAX, "PriorityTable must have one entry per RecordedCommand::Type");

		commands_sorted.clear();
		commands_sorted.resize(command_count);

		for (uint32_t i = 0; i < command_count; i++) {
			const int32_t sorted_command_index = sorted_command_indices[i];
			const uint32_t command_data_offset = command_data_offsets[sorted_command_index];
			const RecordedCommand recorded_command = *reinterpret_cast<const RecordedCommand *>(&command_data[command_data_offset]);
			const uint32_t next_command_level = commands_sorted[sorted_command_index].level + 1;
			adjacency_list_index = recorded_command.adjacent_command_list_index;
			while (adjacency_list_index >= 0) {
				const RecordedCommandListNode &command_list_node = command_list_nodes[adjacency_list_index];
				uint32_t &adjacent_command_level = commands_sorted[command_list_node.command_index].level;
				if (adjacent_command_level < next_command_level) {
					adjacent_command_level = next_command_level;
				}

				adjacency_list_index = command_list_node.next_list_index;
			}

			commands_sorted[sorted_command_index].index = sorted_command_index;
			commands_sorted[sorted_command_index].priority = PriorityTable[recorded_command.type];
		}
	} else {
		commands_sorted.clear();
		commands_sorted.resize(command_count);

		for (uint32_t i = 0; i < command_count; i++) {
			commands_sorted[i].index = i;
		}
	}

	_wait_for_secondary_command_buffer_tasks();

	if (command_count > 0) {
		int32_t current_label_index = -1;
		int32_t current_label_level = -1;
		_run_label_command_change(r_command_buffer, -1, -1, true, true, nullptr, 0, current_label_index, current_label_level);

		if (driver_workarounds.avoid_compute_after_draw) {
			// Reset the state of the workaround.
			workarounds_state.draw_list_found = false;
		}

#if PRINT_DRAW_LIST_STATS
		draw_list_total_size = 0;
#endif

		if (p_reorder_commands) {
#if PRINT_RENDER_GRAPH
			print_line("BEFORE SORT");
			_print_render_commands(commands_sorted.ptr(), command_count);
#endif

			commands_sorted.sort();

#if PRINT_RENDER_GRAPH
			print_line("AFTER SORT");
			_print_render_commands(commands_sorted.ptr(), command_count);
#endif

#if PRINT_COMMAND_RECORDING
			print_line(vformat("Recording %d commands", command_count));
#endif

			// Find the levels and boost priorities first. Boosting depends only on the order of the levels before, so
			// doing it ahead of recording gives the same order as doing it level by level.
			thread_local LocalVector<uint32_t> level_starts;
			level_starts.clear();
			// With engine order on, the levels are ordered together after this (_order_levels_by_engine); the stats
			// also count the frame as the boost alone would have ordered it.
			thread_local LocalVector<RecordedCommandSort> boosted_commands;
			const bool boost = !engine_order || stats_logging;
			if (engine_order && stats_logging) {
				boosted_commands = commands_sorted;
			}
			LocalVector<RecordedCommandSort> &boost_target = engine_order ? boosted_commands : commands_sorted;
			uint32_t boosted_priority = 0;
			uint32_t current_level = commands_sorted[0].level;
			uint32_t current_level_start = 0;
			for (uint32_t i = 0; i <= command_count; i++) {
				if (i == command_count || current_level != commands_sorted[i].level) {
					if (boost) {
						_boost_priority_for_render_commands(&boost_target[current_level_start], i - current_level_start, boosted_priority);
					}
					level_starts.push_back(current_level_start);
					if (i < command_count) {
						current_level = commands_sorted[i].level;
						current_level_start = i;
					}
				}
			}
			level_starts.push_back(command_count);
			if (engine_order) {
				_order_levels_by_engine(commands_sorted, level_starts);
			}

			if (stats_logging) {
				const uint32_t engine_switches = _count_engine_switches(commands_sorted, level_starts);
				stats_engine_switches += engine_switches;
				stats_engine_switches_default += engine_order ? _count_engine_switches(boosted_commands, level_starts) : engine_switches;
				stats_engine_switches_max = MAX(stats_engine_switches_max, engine_switches);
				// Barrier load: levels, full barriers and copy/compute ping-pongs of this frame.
				uint32_t full_barriers = 0;
				uint32_t ping_pongs = 0;
				int previous_kind = 0; // 1 copies only, 2 dispatches only, 0 anything else.
				for (uint32_t l = 0; l + 1 < level_starts.size(); l++) {
					bool copies = false;
					bool dispatches = false;
					bool other = false;
					for (uint32_t i = level_starts[l]; i < level_starts[l + 1]; i++) {
						const RecordedCommand *command = reinterpret_cast<const RecordedCommand *>(&command_data[command_data_offsets[commands_sorted[i].index]]);
						switch (command->type) {
							case RecordedCommand::TYPE_BUFFER_CLEAR:
							case RecordedCommand::TYPE_BUFFER_COPY:
							case RecordedCommand::TYPE_BUFFER_UPDATE:
							case RecordedCommand::TYPE_TEXTURE_CLEAR_COLOR:
							case RecordedCommand::TYPE_TEXTURE_COPY:
							case RecordedCommand::TYPE_TEXTURE_UPDATE:
								copies = true;
								break;
							case RecordedCommand::TYPE_COMPUTE_LIST:
								dispatches = true;
								break;
							case RecordedCommand::TYPE_FULL_BARRIER:
								full_barriers++;
								other = true;
								break;
							case RecordedCommand::TYPE_CAPTURE_TIMESTAMP:
								break;
							default:
								other = true;
								break;
						}
					}
					const int kind = other || (copies && dispatches) ? 0 : (copies ? 1 : (dispatches ? 2 : 0));
					ping_pongs += (kind != 0 && previous_kind != 0 && kind != previous_kind) ? 1 : 0;
					previous_kind = kind;
				}
				const uint32_t levels = level_starts.size() - 1;
				stats_graph_levels += levels;
				stats_full_barriers += full_barriers;
				stats_ping_pongs += ping_pongs;
				stats_graph_levels_max = MAX(stats_graph_levels_max, levels);
				stats_full_barriers_max = MAX(stats_full_barriers_max, full_barriers);
				stats_ping_pongs_max = MAX(stats_ping_pongs_max, ping_pongs);
			}

			if (census_period > 0) {
				_census_add_attachments();
				if (++census_frames >= census_period) {
					_census_print();
				}
			}
			if (stats_logging && ++stats_frames % stats_interval == 0) {
				print_line(vformat("Render graph: %d frames, %d planned (%.1f segments each, %d with async compute, %d with the async scope beside %.1f of %.1f main queue levels, %d with the scope kept on the main queue, %d with fog or screen-space groups, %d commands moved beside groups, forks moved past %d copy or dispatch levels, %d frames with the structure builds kept on the main queue, %d groups started beside the previous frame's tail, %d leading copies moved before them), %d KB recorded per planned frame, recording %.3f ms per frame (segments busy %.3f ms).",
						stats_frames, stats_planned_frames, stats_planned_frames ? double(stats_segments) / stats_planned_frames : 0.0, stats_async_frames, stats_async_scope_frames,
						stats_async_scope_frames ? double(stats_async_scope_levels) / stats_async_scope_frames : 0.0, stats_async_scope_frames ? double(stats_levels) / stats_async_scope_frames : 0.0, stats_async_scope_missed, stats_lighting_frames, stats_fill_moved, stats_quiet_levels, stats_builds_kept, stats_early_groups, stats_hoisted_commands,
						stats_planned_frames ? stats_recorded_bytes / stats_planned_frames / 1024 : 0, double(stats_record_usec) / 120000.0, double(stats_segment_usec.get()) / 120000.0));
				print_line(vformat("Render graph barriers: %.1f levels per frame (max %d), %.1f full barriers (max %d), %.1f copy/compute ping-pongs (max %d), %.1f engine switches (max %d; %.1f in type order), over 120 frames.",
						double(stats_graph_levels) / 120.0, stats_graph_levels_max, double(stats_full_barriers) / 120.0, stats_full_barriers_max, double(stats_ping_pongs) / 120.0, stats_ping_pongs_max,
						double(stats_engine_switches) / 120.0, stats_engine_switches_max, double(stats_engine_switches_default) / 120.0));
				stats_engine_switches = 0;
				stats_engine_switches_default = 0;
				stats_engine_switches_max = 0;
				stats_graph_levels = 0;
				stats_full_barriers = 0;
				stats_ping_pongs = 0;
				stats_graph_levels_max = 0;
				stats_full_barriers_max = 0;
				stats_ping_pongs_max = 0;
				stats_record_usec = 0;
				stats_segment_usec.set(0);
			}
			const uint64_t record_begin_usec = stats_logging ? OS::get_singleton()->get_ticks_usec() : 0;
			if (!pipeline_statistics && _record_planned_frame(commands_sorted, level_starts, p_full_barriers, r_command_buffer, r_command_buffer_pool)) {
				current_label_index = -1;
				current_label_level = -1;
			} else {
				for (uint32_t l = 0; l + 1 < level_starts.size(); l++) {
					RecordedCommandSort *level_command_ptr = &commands_sorted[level_starts[l]];
					uint32_t level_command_count = level_starts[l + 1] - level_starts[l];
					_group_barriers_for_render_commands(r_command_buffer, level_command_ptr, level_command_count, p_full_barriers, barrier_group);
					_run_render_commands(level_command_ptr->level, level_command_ptr, level_command_count, r_command_buffer, r_command_buffer_pool, current_label_index, current_label_level);
				}
			}
			if (stats_logging) {
				stats_record_usec += OS::get_singleton()->get_ticks_usec() - record_begin_usec;
			}

#if PRINT_RENDER_GRAPH
			print_line("COMMANDS", command_count, "LEVELS", current_level + 1);
#endif
		} else {
			for (uint32_t i = 0; i < command_count; i++) {
				_group_barriers_for_render_commands(r_command_buffer, &commands_sorted[i], 1, p_full_barriers, barrier_group);
				_run_render_commands(i, &commands_sorted[i], 1, r_command_buffer, r_command_buffer_pool, current_label_index, current_label_level);
			}
		}

		_run_label_command_change(r_command_buffer, -1, -1, false, false, nullptr, 0, current_label_index, current_label_level);
		_end_statistics_query(r_command_buffer); // The command buffer is submitted after this.

#if PRINT_DRAW_LIST_STATS
		print_line(vformat("Draw list %d bytes", draw_list_total_size));
#endif
#if PRINT_COMMAND_RECORDING
		print_line(vformat("Recorded %d commands", command_count));
#endif
	}

	// Advance the frame counter. It's not necessary to do this if no commands are recorded because that means no secondary command buffers were used.
	frame = (frame + 1) % frames.size();
}

#if PRINT_RESOURCE_TRACKER_TOTAL
static uint32_t resource_tracker_total = 0;
#endif

// A read of a buffer whose last write is many frames old, and which this stage has read since (docs/ideas/settled-buffers.md):
// nothing to wait for, no barrier to add. Only a later write must know of it, so the tracker keeps the frame and the stages,
// and the graph keeps the lists; the usual bookkeeping per buffer is left out. False: the list must name it as usual.
bool RenderingDeviceGraph::add_settled_read(ResourceTracker *p_tracker, BitField<RDD::PipelineStageBits> p_stages, bool p_compute_list) {
	address_reads++;
	if (!settled_reads_enabled || p_tracker->usage != RESOURCE_USAGE_STORAGE_BUFFER_READ || tracking_frame - p_tracker->written_frame < SETTLED_FRAMES || !p_tracker->barrier_known) {
		return false;
	}
	if ((int64_t(p_stages) & ~int64_t(p_tracker->barrier_visible_stages)) != 0) {
		return false; // The barrier after its write did not reach this stage: this list's will.
	}
	p_tracker->settled_read_frame = tracking_frame;
	p_tracker->settled_read_stages = p_tracker->settled_read_stages | p_stages;
	InstructionList &list = p_compute_list ? static_cast<InstructionList &>(compute_instruction_list) : static_cast<InstructionList &>(draw_instruction_list);
	list.settled_reads = true;
	address_reads_settled++;
	return true;
}

RenderingDeviceGraph::ResourceTracker *RenderingDeviceGraph::resource_tracker_create() {
#if PRINT_RESOURCE_TRACKER_TOTAL
	print_line("Resource trackers:", ++resource_tracker_total);
#endif
	return memnew(ResourceTracker);
}

void RenderingDeviceGraph::resource_tracker_free(ResourceTracker *p_tracker) {
	if (p_tracker == nullptr) {
		return;
	}

	if (p_tracker->in_parent_dirty_list) {
		// Delete the tracker from the parent's dirty linked list.
		if (p_tracker->parent->dirty_shared_list == p_tracker) {
			p_tracker->parent->dirty_shared_list = p_tracker->next_shared;
		} else {
			ResourceTracker *node = p_tracker->parent->dirty_shared_list;
			while (node != nullptr) {
				if (node->next_shared == p_tracker) {
					node->next_shared = p_tracker->next_shared;
					node = nullptr;
				} else {
					node = node->next_shared;
				}
			}
		}
	}

	memdelete(p_tracker);

#if PRINT_RESOURCE_TRACKER_TOTAL
	print_line("Resource trackers:", --resource_tracker_total);
#endif
}

RenderingDeviceGraph::FramebufferCache *RenderingDeviceGraph::framebuffer_cache_create() {
	return memnew(FramebufferCache);
}

void RenderingDeviceGraph::framebuffer_cache_free(RDD *p_driver, FramebufferCache *p_cache) {
	DEV_ASSERT(p_driver != nullptr);

	if (p_cache == nullptr) {
		return;
	}

	for (KeyValue<uint64_t, FramebufferStorage> &E : p_cache->storage_map) {
		p_driver->framebuffer_free(E.value.framebuffer);
		p_driver->render_pass_free(E.value.render_pass);
	}

	memdelete(p_cache);
}
