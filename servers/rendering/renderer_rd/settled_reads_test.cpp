/**************************************************************************/
/*  settled_reads_test.cpp                                                */
/**************************************************************************/
/*                         This file is part of:                          */
/*                                BERLENGA                                */
/*                          https://berlenga.dev                          */
/**************************************************************************/
/* Copyright (c) 2026-present Paulo Canilho and Berlenga contributors.    */
/*                                                                        */
/* This Source Code Form is subject to the terms of the Mozilla Public    */
/* License, v. 2.0. If a copy of the MPL was not distributed with this    */
/* file, You can obtain one at https://mozilla.org/MPL/2.0/.              */
/*                                                                        */
/* Portions Copyright (c) 2014-present Godot Engine contributors (see     */
/* AUTHORS.md) and (c) 2007-2014 Juan Linietsky, Ariel Manzur, under the  */
/* MIT license in LICENSE.txt.                                            */
/**************************************************************************/

#include "settled_reads_test.h"

#include "servers/rendering/rendering_device.h"
#include "servers/rendering/rendering_perf_features.h"

static const char *SETTLED_VERTEX = R"(#version 450
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_buffer_reference_uvec2 : require
layout(buffer_reference, std430) readonly buffer Words {
	uint data[];
};
layout(push_constant, std430) uniform Params {
	uvec2 address;
	uvec2 pad;
}
params;
layout(location = 0) flat out uint value;
void main() {
	value = Words(params.address).data[0];
	gl_Position = vec4(gl_VertexIndex == 1 ? 3.0 : -1.0, gl_VertexIndex == 2 ? 3.0 : -1.0, 0.5, 1.0);
}
)";

static const char *SETTLED_FRAGMENT = R"(#version 450
layout(location = 0) flat in uint value;
layout(location = 0) out uint color;
void main() {
	color = value;
}
)";

static const char *SETTLED_COMPUTE = R"(#version 450
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_buffer_reference_uvec2 : require
layout(local_size_x = 1) in;
layout(buffer_reference, std430) readonly buffer Words {
	uint data[];
};
layout(set = 0, binding = 0, std430) restrict writeonly buffer Out {
	uint value;
};
layout(push_constant, std430) uniform Params {
	uvec2 address;
	uvec2 pad;
}
params;
void main() {
	value = Words(params.address).data[0];
}
)";

void settled_reads_self_test(RenderingDevice *p_rd) {
	ERR_FAIL_NULL(p_rd);
	if (!p_rd->has_feature(RD::SUPPORTS_BUFFER_DEVICE_ADDRESS)) {
		print_line("SETTLED_READS_SELFTEST skipped: no device addresses.");
		return;
	}
	const auto make_shader = [&](const Vector<Pair<RD::ShaderStage, const char *>> &p_stages) {
		Vector<RD::ShaderStageSPIRVData> stages;
		for (const Pair<RD::ShaderStage, const char *> &source : p_stages) {
			RD::ShaderStageSPIRVData stage;
			stage.shader_stage = source.first;
			String error;
			stage.spirv = p_rd->shader_compile_spirv_from_source(source.first, source.second, RD::SHADER_LANGUAGE_GLSL, &error);
			ERR_FAIL_COND_V_MSG(stage.spirv.is_empty(), RID(), error);
			stages.push_back(stage);
		}
		return p_rd->shader_create_from_spirv(stages, "SettledReadsTest");
	};
	const RID draw_shader = make_shader({ { RD::SHADER_STAGE_VERTEX, SETTLED_VERTEX }, { RD::SHADER_STAGE_FRAGMENT, SETTLED_FRAGMENT } });
	const RID compute_shader = make_shader({ { RD::SHADER_STAGE_COMPUTE, SETTLED_COMPUTE } });
	if (draw_shader.is_null() || compute_shader.is_null()) {
		print_line("SETTLED_READS_SELFTEST FAIL: shaders");
		return;
	}

	RD::TextureFormat format;
	format.format = RD::DATA_FORMAT_R32_UINT;
	format.usage_bits = RD::TEXTURE_USAGE_COLOR_ATTACHMENT_BIT | RD::TEXTURE_USAGE_CAN_COPY_FROM_BIT;
	const RID texture = p_rd->texture_create(format, RD::TextureView());
	const RID framebuffer = p_rd->framebuffer_create({ texture });
	const RID draw_pipeline = p_rd->render_pipeline_create(draw_shader, p_rd->framebuffer_get_format(framebuffer), RD::INVALID_ID, RD::RENDER_PRIMITIVE_TRIANGLES, RD::PipelineRasterizationState(), RD::PipelineMultisampleState(), RD::PipelineDepthStencilState(), RD::PipelineColorBlendState::create_disabled());
	const RID compute_pipeline = p_rd->compute_pipeline_create(compute_shader);
	const RID out = p_rd->storage_buffer_create(16);
	const RID uniform_set = p_rd->uniform_set_create(Vector<RD::Uniform>{ RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 0, out) }, compute_shader, 0);
	// Written one from the other before the list that reads the last: the list comes late in the frame, and a write that
	// doesn't wait for it early.
	RID chain[4];
	for (RID &buffer : chain) {
		buffer = p_rd->storage_buffer_create(16);
	}

	uint32_t errors = 0;
	uint32_t checks = 0;
	int64_t settled = 0; // Writes that followed a read the graph had left out: the case this is about.
	for (const bool compute : { false, true }) {
		uint32_t held = compute ? 2000 : 1000;
		const uint32_t first[4] = { held, 0, 0, 0 };
		const RID buffer = p_rd->storage_buffer_create(sizeof(first), Span<uint8_t>(reinterpret_cast<const uint8_t *>(first), sizeof(first)), 0, RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT);
		const uint64_t address = p_rd->buffer_get_device_address(buffer);
		const uint32_t push[4] = { uint32_t(address), uint32_t(address >> 32), 0, 0 };
		// Each read back ends the frame graph's frame. A dozen between two writes, more than SETTLED_FRAMES.
		for (uint32_t i = 0; i < 48; i++) {
			const bool write = i % 12 == 11;
			p_rd->buffer_clear(chain[0], 0, 16);
			for (uint32_t c = 1; c < 4; c++) {
				p_rd->buffer_copy(chain[c - 1], chain[c], 0, 0, 16);
			}
			if (compute) {
				RD::ComputeListID list = p_rd->compute_list_begin();
				p_rd->compute_list_bind_compute_pipeline(list, compute_pipeline);
				p_rd->compute_list_bind_uniform_set(list, uniform_set, 0);
				p_rd->compute_list_add_buffer_usage(list, chain[3], false);
				p_rd->compute_list_add_buffer_usage(list, buffer, false);
				p_rd->compute_list_set_push_constant(list, push, sizeof(push));
				p_rd->compute_list_dispatch(list, 1, 1, 1);
				p_rd->compute_list_end();
			} else {
				RD::DrawListID list = p_rd->draw_list_begin(framebuffer);
				p_rd->draw_list_bind_render_pipeline(list, draw_pipeline);
				p_rd->draw_list_add_buffer_read(list, chain[3], RDD::PIPELINE_STAGE_VERTEX_SHADER_BIT);
				p_rd->draw_list_add_buffer_read(list, buffer, RDD::PIPELINE_STAGE_VERTEX_SHADER_BIT);
				p_rd->draw_list_set_push_constant(list, push, sizeof(push));
				p_rd->draw_list_draw(list, false, 1, 3);
				p_rd->draw_list_end();
			}
			const uint32_t want = held;
			if (write) {
				held++;
				p_rd->buffer_update(buffer, 0, sizeof(held), &held);
			}
			const Vector<uint8_t> got = compute ? p_rd->buffer_get_data(out, 0, 4) : p_rd->texture_get_data(texture, 0);
			const uint32_t value = got.size() >= 4 ? *reinterpret_cast<const uint32_t *>(got.ptr()) : 0;
			checks++;
			settled += write ? rendering_perf_features[PERF_ADDRESS_READS_SETTLED].load() : 0; // Set as the next frame began.
			if (value != want) {
				errors++;
				print_line(vformat("SETTLED_READS_SELFTEST %s list, frame %d%s: read %d, the buffer held %d", compute ? "compute" : "draw", i, write ? " (written after it)" : "", value, want));
			}
		}
		p_rd->free_rid(buffer);
	}

	for (const RID &rid : { uniform_set, compute_pipeline, draw_pipeline, framebuffer, texture, out, compute_shader, draw_shader }) {
		p_rd->free_rid(rid);
	}
	for (const RID &buffer : chain) {
		p_rd->free_rid(buffer);
	}
	print_line(vformat("SETTLED_READS_SELFTEST checks=%d settled_then_written=%d errors=%d", checks, settled, errors));
}
