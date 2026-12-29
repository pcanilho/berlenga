/**************************************************************************/
/*  physx_flow_render_effect.cpp                                          */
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

#include "physx_flow_render_effect.h"

#include "../godot_physx_render_thread.h"
#include "../nodes/physx_compositor_effects.h"
#include "../nodes/physx_light_shafts_effect.h"
#include "flow_backend.h"
#include "physx_flow_3d.h"

#include "core/config/project_settings.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/3d/camera_3d.h"
#include "scene/resources/3d/world_3d.h"
#include "servers/rendering/renderer_rd/framebuffer_cache_rd.h"
#include "servers/rendering/renderer_rd/renderer_scene_render_rd.h"
#include "servers/rendering/renderer_rd/storage_rd/render_data_rd.h"
#include "servers/rendering/renderer_rd/storage_rd/render_scene_buffers_rd.h"
#include "servers/rendering/renderer_rd/storage_rd/render_scene_data_rd.h"
#include "servers/rendering/rendering_device.h"
#include "servers/rendering/rendering_device_binds.h"
#include "servers/rendering/rendering_server.h"
#include "servers/rendering/rendering_server_globals.h"
#include "servers/rendering/storage/render_data.h"

LocalVector<PhysXFlow3D *> PhysXFlowRenderEffect::flows;
Mutex PhysXFlowRenderEffect::flows_mutex;
HashMap<ObjectID, int> PhysXFlowRenderEffect::worlds;

namespace {

Ref<PhysXFlowRenderEffect> shared_effect;

const char *COPY_SHADER = R"(
#[compute]
#version 450

layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;

// The source is sampled, not loaded as an image: the Mobile renderer's color
// buffer can't be a storage image.
layout(set = 0, binding = 0) uniform sampler2D src;
layout(set = 0, binding = 1, rgba16f) uniform restrict image2D dst;

layout(push_constant, std430) uniform Params {
	ivec2 size;
	float scale; // on rgb
	float keep_alpha; // 1: the destination keeps its own alpha
} params;

void main() {
	ivec2 p = ivec2(gl_GlobalInvocationID.xy);
	if (p.x >= params.size.x || p.y >= params.size.y) {
		return;
	}
	vec4 c = texelFetch(src, p, 0);
	if (params.keep_alpha > 0.5) {
		c.a = imageLoad(dst, p).a;
	}
	imageStore(dst, p, vec4(c.rgb * params.scale, c.a));
}
)";

// Writes the gas, drawn on a copy of the frame, back into a frame that can't be
// written from a compute pass (the Mobile renderer's): a fullscreen draw.
const char *WRITE_BACK_SHADER = R"(
#[vertex]
#version 450
void main() {
	vec2 p = vec2((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2);
	gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
#[fragment]
#version 450
layout(set = 0, binding = 0) uniform sampler2D src;
layout(push_constant, std430) uniform Params {
	float scale; // on rgb
	float pad[3];
} params;
layout(location = 0) out vec4 frag;
void main() {
	vec4 c = texelFetch(src, ivec2(gl_FragCoord.xy), 0);
	frag = vec4(c.rgb * params.scale, c.a);
}
)";

// Gas at a lower resolution, only over the part of the frame it covers (docs/ideas/physx-mobile.md "Drawing the gas").
// First the frame's depth and colour there: of the pixels a texel stands for, the nearest depth and the farthest take
// turns in a checkerboard, so that both sides of an edge have a texel nearby.
const char *LOW_START_SHADER = R"(
#[compute]
#version 450
layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;
layout(set = 0, binding = 0) uniform sampler2D depth_tex;
layout(set = 0, binding = 1) uniform sampler2D frame_tex;
layout(set = 0, binding = 2, r32f) uniform restrict writeonly image2D low_depth;
layout(set = 0, binding = 3, rgba16f) uniform restrict writeonly image2D low_gas;
layout(set = 0, binding = 4, rgba16f) uniform restrict writeonly image2D low_behind;
layout(push_constant, std430) uniform Params {
	ivec2 origin; // of the part, in texels
	ivec2 size; // of the part, in texels
	ivec2 frame;
	int divisor;
	float scale; // the frame's colour to full brightness
} params;
void main() {
	ivec2 p = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(p, params.size))) {
		return;
	}
	ivec2 t = p + params.origin;
	ivec2 a = min(t * params.divisor, params.frame - 1);
	ivec2 b = min(t * params.divisor + params.divisor - 1, params.frame - 1);
	vec4 d = vec4(texelFetch(depth_tex, a, 0).r, texelFetch(depth_tex, ivec2(b.x, a.y), 0).r, texelFetch(depth_tex, ivec2(a.x, b.y), 0).r, texelFetch(depth_tex, b, 0).r);
	bool nearest = ((t.x + t.y) & 1) == 0; // (Reverse Z: the largest.)
	float depth = nearest ? max(max(d.x, d.y), max(d.z, d.w)) : min(min(d.x, d.y), min(d.z, d.w));
	vec3 c = texelFetch(frame_tex, a, 0).rgb + texelFetch(frame_tex, ivec2(b.x, a.y), 0).rgb + texelFetch(frame_tex, ivec2(a.x, b.y), 0).rgb + texelFetch(frame_tex, b, 0).rgb;
	imageStore(low_depth, p, vec4(depth));
	imageStore(low_gas, p, vec4(0.0, 0.0, 0.0, 1.0)); // light added, light let through
	imageStore(low_behind, p, vec4(c * (0.25 * params.scale), 1.0));
}
)";

// Then the gas over the frame, blended by the GPU's blend unit: of the four texels around a pixel, those at its own depth
// (a joint bilateral upsample, Kopf et al. 2007), or the one nearest to it where none is (Jansen and Bavoil 2011).
const char *LOW_BLEND_SHADER = R"(
#[vertex]
#version 450
void main() {
	vec2 p = vec2((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2);
	gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
#[fragment]
#version 450
layout(set = 0, binding = 0) uniform sampler2D depth_tex;
layout(set = 0, binding = 1) uniform sampler2D low_depth;
layout(set = 0, binding = 2) uniform sampler2D low_gas;
layout(push_constant, std430) uniform Params {
	ivec2 origin;
	ivec2 size;
	ivec2 frame;
	int divisor;
	float scale; // full brightness to the frame's colour
} params;
layout(location = 0) out vec4 frag;
const float SAME_SURFACE = 0.05; // of the distance
void main() {
	vec2 f = gl_FragCoord.xy / float(params.divisor) - vec2(params.origin) - 0.5;
	ivec2 base = ivec2(floor(f));
	vec2 w = f - vec2(base);
	vec4 c[4];
	float most = 0.0;
	for (int k = 0; k < 4; k++) {
		c[k] = texelFetch(low_gas, clamp(base + ivec2(k & 1, k >> 1), ivec2(0), params.size - 1), 0);
		most = max(most, max(1.0 - c[k].a, max(c[k].r, max(c[k].g, c[k].b))));
	}
	if (most <= 0.0) {
		discard; // no gas round here: most of the part
	}
	float d = texelFetch(depth_tex, ivec2(gl_FragCoord.xy), 0).r;
	vec4 sum = vec4(0.0);
	float total = 0.0;
	vec4 closest = vec4(0.0, 0.0, 0.0, 1.0);
	float closest_gap = 1e30;
	for (int k = 0; k < 4; k++) {
		ivec2 o = ivec2(k & 1, k >> 1);
		ivec2 q = clamp(base + o, ivec2(0), params.size - 1);
		float dl = texelFetch(low_depth, q, 0).r;
		// (Depth falls with the distance: a share of one is that share of the other.)
		float gap = abs(dl - d) / max(max(dl, d), 1e-7);
		if (gap < SAME_SURFACE) {
			float weight = (o.x == 1 ? w.x : 1.0 - w.x) * (o.y == 1 ? w.y : 1.0 - w.y) + 1e-4;
			sum += c[k] * weight;
			total += weight;
		}
		if (gap < closest_gap) {
			closest_gap = gap;
			closest = c[k];
		}
	}
	vec4 gas = total > 0.0 ? sum / total : closest;
	frag = vec4(gas.rgb * params.scale, gas.a);
}
)";

// Godot's column-vector matrix as Flow's row-vector one: Flow's row i is
// Godot's column i, which is exactly Projection's memory layout.
void to_flow(const Projection &p_m, float r_out[16]) {
	for (int c = 0; c < 4; c++) {
		for (int r = 0; r < 4; r++) {
			r_out[c * 4 + r] = (float)p_m.columns[c][r];
		}
	}
}

} // namespace

void PhysXFlowRenderEffect::register_flow(PhysXFlow3D *p_flow) {
	MutexLock lock(flows_mutex);
	if (flows.find(p_flow) < 0) {
		flows.push_back(p_flow);
	}
}

void PhysXFlowRenderEffect::unregister_flow(PhysXFlow3D *p_flow) {
	// Waits for a frame drawing it: after this the render thread never touches it.
	MutexLock lock(flows_mutex);
	flows.erase(p_flow);
}

namespace {

} // namespace

void PhysXFlowRenderEffect::attach_world(World3D *p_world) {
	ERR_FAIL_NULL(p_world);
	worlds[p_world->get_instance_id()]++;
}

void PhysXFlowRenderEffect::detach_world(const ObjectID &p_world) {
	int *count = worlds.getptr(p_world);
	if (count == nullptr || --(*count) > 0) {
		return;
	}
	worlds.erase(p_world);
	PhysXCompositorEffects::uninstall(p_world, get_shared());
	PhysXCompositorEffects::uninstall(p_world, PhysXFlowTracedEffect::get_shared());
}

void PhysXFlowRenderEffect::install(World3D *p_world, Camera3D *p_camera) {
	ERR_FAIL_NULL(p_world);
	ERR_FAIL_COND(!worlds.has(p_world->get_instance_id()));
	PhysXCompositorEffects::install(p_world, p_camera, get_shared(), PhysXCompositorEffects::ORDER_FLOW);
	PhysXCompositorEffects::install(p_world, p_camera, PhysXFlowTracedEffect::get_shared(), PhysXCompositorEffects::ORDER_FLOW);
}

void PhysXFlowRenderEffect::prepare_traced(const RenderData *p_render_data) {
	const RenderDataRD *rd_data = dynamic_cast<const RenderDataRD *>(p_render_data);
	RenderSceneDataRD *scene = p_render_data ? Object::cast_to<RenderSceneDataRD>(p_render_data->get_render_scene_data()) : nullptr;
	if (rd_data == nullptr || scene == nullptr || !rd_data->environment.is_valid() || RendererSceneRenderRD::get_singleton() == nullptr ||
			!RendererSceneRenderRD::get_singleton()->environment_get_pathtracing_enabled(rd_data->environment) ||
			!GLOBAL_GET_CACHED(bool, "rendering/pathtracing/simulated_gas")) {
		return;
	}
	MutexLock lock(flows_mutex);
	const Vector3 eye = scene->get_cam_transform().origin;
	PhysXFlow3D *nearest = nullptr;
	real_t best = 0.0;
	for (PhysXFlow3D *flow : flows) {
		if (flow->is_drawing_hidden()) {
			continue;
		}
		const real_t d = eye.distance_squared_to(flow->get_draw_center());
		if (nearest == nullptr || d < best) {
			nearest = flow;
			best = d;
		}
	}
	// One traced volume per frame for now; the others keep Flow's own ray march.
	if (nearest != nullptr) {
		nearest->prepare_traced();
	}
}

Ref<PhysXFlowTracedEffect> PhysXFlowTracedEffect::shared_traced;

Ref<PhysXFlowTracedEffect> PhysXFlowTracedEffect::get_shared() {
	if (shared_traced.is_null()) {
		shared_traced.instantiate();
	}
	return shared_traced;
}

void PhysXFlowTracedEffect::free_shared() {
	shared_traced.unref();
}

PhysXFlowTracedEffect::PhysXFlowTracedEffect() {
	set_effect_callback_type(EFFECT_CALLBACK_TYPE_PRE_OPAQUE);
	set_supports_dynamic_resolution(true); // reads and writes no buffer
	RenderingServer::get_singleton()->compositor_effect_set_callback(get_rid(), RSE::COMPOSITOR_EFFECT_CALLBACK_TYPE_PRE_OPAQUE, callable_mp(this, &PhysXFlowTracedEffect::_render));
}

void PhysXFlowTracedEffect::_render(int p_callback_type, const RenderData *p_render_data) {
	PhysXFlowRenderEffect::prepare_traced(p_render_data);
}

Ref<Compositor> PhysXFlowRenderEffect::get_world_compositor(const Ref<World3D> &p_world) {
	return p_world.is_valid() ? p_world->get_compositor() : Ref<Compositor>();
}

void PhysXFlowRenderEffect::_bind_methods() {
	ClassDB::bind_static_method("PhysXFlowRenderEffect", D_METHOD("get_world_compositor", "world"), &PhysXFlowRenderEffect::get_world_compositor);
}

Ref<PhysXFlowRenderEffect> PhysXFlowRenderEffect::get_shared() {
	if (shared_effect.is_null()) {
		shared_effect.instantiate();
	}
	return shared_effect;
}

void PhysXFlowRenderEffect::free_shared() {
	shared_effect.unref();
}

PhysXFlowRenderEffect::PhysXFlowRenderEffect() {
	set_effect_callback_type(EFFECT_CALLBACK_TYPE_POST_TRANSPARENT);
	set_access_resolved_color(true);
	set_supports_dynamic_resolution(true);
	set_access_resolved_depth(true);
	// Straight to C++, instead of the script-facing _render_callback.
	RenderingServer::get_singleton()->compositor_effect_set_callback(get_rid(), RSE::COMPOSITOR_EFFECT_CALLBACK_TYPE_POST_TRANSPARENT, callable_mp(this, &PhysXFlowRenderEffect::_render));
}

PhysXFlowRenderEffect::~PhysXFlowRenderEffect() {
	// Freed on the render thread, wherever the last reference goes.
	godot_physx_run_on_render_thread([this]() {
		RenderingDevice *rd = RenderingServer::get_singleton() ? RenderingServer::get_singleton()->get_rendering_device() : nullptr;
		if (rd != nullptr) {
			if (copy_pipeline.is_valid()) {
				rd->free_rid(copy_pipeline);
			}
			for (const KeyValue<int64_t, RID> &kv : write_back_pipelines) {
				rd->free_rid(kv.value);
			}
			for (const KeyValue<int64_t, RID> &kv : low_blend_pipelines) {
				rd->free_rid(kv.value);
			}
			if (low_start_pipeline.is_valid()) {
				rd->free_rid(low_start_pipeline);
			}
			for (RID r : { copy_shader, copy_sampler, write_back_shader, work, low_start_shader, low_blend_shader, low_depth, low_gas, low_behind }) {
				if (r.is_valid()) {
					rd->free_rid(r);
				}
			}
			scatter.free(rd);
			shimmer.free(rd);
		}
	});
}

bool PhysXFlowRenderEffect::_ensure_copy_pipeline(RenderingDevice *p_rd) {
	if (copy_pipeline.is_valid()) {
		return true;
	}
	if (copy_failed) {
		return false;
	}
	Ref<RDShaderFile> file;
	file.instantiate();
	if (file->parse_versions_from_text(COPY_SHADER) != OK) {
		copy_failed = true;
		ERR_FAIL_V_MSG(false, "PhysXFlowRenderEffect: copy shader failed to compile.");
	}
	copy_shader = p_rd->shader_create_from_spirv(file->get_spirv_stages());
	if (copy_shader.is_valid()) {
		copy_pipeline = p_rd->compute_pipeline_create(copy_shader);
	}
	Ref<RDShaderFile> write_file;
	write_file.instantiate();
	if (write_file->parse_versions_from_text(WRITE_BACK_SHADER) == OK) {
		write_back_shader = p_rd->shader_create_from_spirv(write_file->get_spirv_stages());
	}
	copy_sampler = p_rd->sampler_create(RD::SamplerState());
	copy_failed = !copy_pipeline.is_valid() || !write_back_shader.is_valid();
	ERR_FAIL_COND_V_MSG(copy_failed, false, "PhysXFlowRenderEffect: copy shaders failed to compile.");
	return true;
}

void PhysXFlowRenderEffect::copy_texture(RenderingDevice *p_rd, const RID &p_src, const RID &p_dst, const Size2i &p_size, float p_scale, bool p_keep_alpha) {
	if (!_ensure_copy_pipeline(p_rd)) {
		return;
	}
	RD::Uniform src(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 0, Vector<RID>({ copy_sampler, p_src }));
	RD::Uniform dst(RD::UNIFORM_TYPE_IMAGE, 1, p_dst);
	LocalVector<RD::Uniform> uniforms;
	uniforms.push_back(src);
	uniforms.push_back(dst);
	const RID set = p_rd->uniform_set_create(uniforms, copy_shader, 0);
	ERR_FAIL_COND(!set.is_valid());
	struct {
		int32_t size[2];
		float scale;
		float pad;
	} push = { { p_size.x, p_size.y }, p_scale, p_keep_alpha ? 1.0f : 0.0f };
	const RD::ComputeListID list = p_rd->compute_list_begin();
	p_rd->compute_list_bind_compute_pipeline(list, copy_pipeline);
	p_rd->compute_list_bind_uniform_set(list, set, 0);
	p_rd->compute_list_set_push_constant(list, &push, sizeof(push));
	p_rd->compute_list_dispatch(list, (p_size.x + 7) / 8, (p_size.y + 7) / 8, 1);
	p_rd->compute_list_end();
	p_rd->free_rid(set);
}

void PhysXFlowRenderEffect::_write_back(RenderingDevice *p_rd, const RID &p_src, const RID &p_color, const Size2i &p_size, float p_scale) {
	const RID framebuffer = FramebufferCacheRD::get_singleton()->get_cache(p_color);
	ERR_FAIL_COND(!framebuffer.is_valid());
	const RD::FramebufferFormatID format = p_rd->framebuffer_get_format(framebuffer);
	RID *pipeline = write_back_pipelines.getptr(format);
	if (pipeline == nullptr) {
		const RID created = p_rd->render_pipeline_create(write_back_shader, format, RD::INVALID_ID, RD::RENDER_PRIMITIVE_TRIANGLES, RD::PipelineRasterizationState(), RD::PipelineMultisampleState(), RD::PipelineDepthStencilState(), RD::PipelineColorBlendState::create_disabled());
		ERR_FAIL_COND(!created.is_valid());
		pipeline = &write_back_pipelines.insert(format, created)->value;
	}
	const RID set = p_rd->uniform_set_create(Vector<RD::Uniform>({ RD::Uniform(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 0, Vector<RID>({ copy_sampler, p_src })) }), write_back_shader, 0);
	ERR_FAIL_COND(!set.is_valid());
	const float push[4] = { p_scale, 0.0f, 0.0f, 0.0f };
	const RD::DrawListID list = p_rd->draw_list_begin(framebuffer, RD::DRAW_DEFAULT_ALL, Vector<Color>(), 1.0f, 0, Rect2i(Point2i(), p_size));
	p_rd->draw_list_bind_render_pipeline(list, *pipeline);
	p_rd->draw_list_bind_uniform_set(list, set, 0);
	p_rd->draw_list_set_push_constant(list, push, sizeof(push));
	p_rd->draw_list_draw(list, false, 1, 3);
	p_rd->draw_list_end();
	p_rd->free_rid(set);
}

bool PhysXFlowRenderEffect::_ensure_low(RenderingDevice *p_rd, const Size2i &p_size) {
	if (low_failed) {
		return false;
	}
	if (!low_start_pipeline.is_valid()) {
		Ref<RDShaderFile> start_file;
		start_file.instantiate();
		if (start_file->parse_versions_from_text(LOW_START_SHADER) == OK) {
			low_start_shader = p_rd->shader_create_from_spirv(start_file->get_spirv_stages());
		}
		Ref<RDShaderFile> blend_file;
		blend_file.instantiate();
		if (blend_file->parse_versions_from_text(LOW_BLEND_SHADER) == OK) {
			low_blend_shader = p_rd->shader_create_from_spirv(blend_file->get_spirv_stages());
		}
		if (low_start_shader.is_valid()) {
			low_start_pipeline = p_rd->compute_pipeline_create(low_start_shader);
		}
		low_failed = !low_start_pipeline.is_valid() || !low_blend_shader.is_valid();
		ERR_FAIL_COND_V_MSG(low_failed, false, "PhysXFlowRenderEffect: the low resolution shaders failed to compile.");
	}
	if (low_size == p_size && low_gas.is_valid()) {
		return true;
	}
	for (RID *r : { &low_depth, &low_gas, &low_behind }) {
		if (r->is_valid()) {
			p_rd->free_rid(*r);
		}
		RD::TextureFormat tf;
		tf.width = p_size.x;
		tf.height = p_size.y;
		tf.format = r == &low_depth ? RD::DATA_FORMAT_R32_SFLOAT : RD::DATA_FORMAT_R16G16B16A16_SFLOAT;
		tf.usage_bits = RD::TEXTURE_USAGE_STORAGE_BIT | RD::TEXTURE_USAGE_SAMPLING_BIT;
		*r = p_rd->texture_create(tf, RD::TextureView());
	}
	low_size = p_size;
	return low_depth.is_valid() && low_gas.is_valid() && low_behind.is_valid();
}

// The texels the gas may cover, in whole steps of 16, and at least as many as the last frame's unless far fewer are needed:
// a new size makes new textures, here, in Flow and in the scattering pass.
Rect2i PhysXFlowRenderEffect::_fit_low(const Rect2 &p_share, const Size2i &p_low) const {
	constexpr int STEP = 16;
	Point2i from((int)Math::floor(p_share.position.x * p_low.x), (int)Math::floor(p_share.position.y * p_low.y));
	Point2i to((int)Math::ceil(p_share.get_end().x * p_low.x), (int)Math::ceil(p_share.get_end().y * p_low.y));
	Rect2i part;
	for (int i = 0; i < 2; i++) {
		// (One texel more on each side for the blend's four.)
		from[i] = CLAMP(from[i] - 1, 0, p_low[i]) / STEP * STEP;
		to[i] = CLAMP(to[i] + 1, 0, p_low[i]);
		int size = MAX(MIN((to[i] - from[i] + STEP - 1) / STEP * STEP, p_low[i]), MIN(STEP, p_low[i]));
		if (low_size[i] <= p_low[i] && size <= low_size[i] && size * 2 > low_size[i]) {
			size = low_size[i];
		}
		part.size[i] = size;
		part.position[i] = MAX(MIN(from[i], p_low[i] - size), 0);
	}
	return part;
}

void PhysXFlowRenderEffect::_low_start(RenderingDevice *p_rd, const RID &p_depth, const RID &p_color, const LowPush &p_push) {
	LocalVector<RD::Uniform> uniforms;
	uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 0, Vector<RID>({ copy_sampler, p_depth })));
	uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 1, Vector<RID>({ copy_sampler, p_color })));
	uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_IMAGE, 2, low_depth));
	uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_IMAGE, 3, low_gas));
	uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_IMAGE, 4, low_behind));
	const RID set = p_rd->uniform_set_create(uniforms, low_start_shader, 0);
	ERR_FAIL_COND(!set.is_valid());
	const RD::ComputeListID list = p_rd->compute_list_begin();
	p_rd->compute_list_bind_compute_pipeline(list, low_start_pipeline);
	p_rd->compute_list_bind_uniform_set(list, set, 0);
	p_rd->compute_list_set_push_constant(list, &p_push, sizeof(p_push));
	p_rd->compute_list_dispatch(list, (p_push.size[0] + 7) / 8, (p_push.size[1] + 7) / 8, 1);
	p_rd->compute_list_end();
	p_rd->free_rid(set);
}

void PhysXFlowRenderEffect::_low_blend(RenderingDevice *p_rd, const RID &p_depth, const RID &p_color, const LowPush &p_push) {
	const RID framebuffer = FramebufferCacheRD::get_singleton()->get_cache(p_color);
	ERR_FAIL_COND(!framebuffer.is_valid());
	const RD::FramebufferFormatID format = p_rd->framebuffer_get_format(framebuffer);
	RID *pipeline = low_blend_pipelines.getptr(format);
	if (pipeline == nullptr) {
		RD::PipelineColorBlendState blend;
		RD::PipelineColorBlendState::Attachment attachment;
		attachment.enable_blend = true;
		attachment.src_color_blend_factor = RD::BLEND_FACTOR_ONE;
		attachment.dst_color_blend_factor = RD::BLEND_FACTOR_SRC_ALPHA;
		attachment.src_alpha_blend_factor = RD::BLEND_FACTOR_ZERO;
		attachment.dst_alpha_blend_factor = RD::BLEND_FACTOR_ONE;
		blend.attachments.push_back(attachment);
		const RID created = p_rd->render_pipeline_create(low_blend_shader, format, RD::INVALID_ID, RD::RENDER_PRIMITIVE_TRIANGLES, RD::PipelineRasterizationState(), RD::PipelineMultisampleState(), RD::PipelineDepthStencilState(), blend);
		ERR_FAIL_COND(!created.is_valid());
		pipeline = &low_blend_pipelines.insert(format, created)->value;
	}
	LocalVector<RD::Uniform> uniforms;
	uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 0, Vector<RID>({ copy_sampler, p_depth })));
	uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 1, Vector<RID>({ copy_sampler, low_depth })));
	uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 2, Vector<RID>({ copy_sampler, low_gas })));
	const RID set = p_rd->uniform_set_create(uniforms, low_blend_shader, 0);
	ERR_FAIL_COND(!set.is_valid());
	const Rect2i part(p_push.origin[0] * p_push.divisor, p_push.origin[1] * p_push.divisor, p_push.size[0] * p_push.divisor, p_push.size[1] * p_push.divisor);
	const Rect2i region = part.intersection(Rect2i(0, 0, p_push.frame[0], p_push.frame[1]));
	const RD::DrawListID list = p_rd->draw_list_begin(framebuffer, RD::DRAW_DEFAULT_ALL, Vector<Color>(), 1.0f, 0, region);
	p_rd->draw_list_bind_render_pipeline(list, *pipeline);
	p_rd->draw_list_bind_uniform_set(list, set, 0);
	p_rd->draw_list_set_push_constant(list, &p_push, sizeof(p_push));
	p_rd->draw_list_draw(list, false, 1, 3);
	p_rd->draw_list_end();
	p_rd->free_rid(set);
}

void PhysXFlowRenderEffect::_render(int p_callback_type, const RenderData *p_render_data) {
	MutexLock lock(flows_mutex);
	if (flows.is_empty() || p_render_data == nullptr) {
		return;
	}
	RenderSceneBuffersRD *buffers = Object::cast_to<RenderSceneBuffersRD>(p_render_data->get_render_scene_buffers().ptr());
	RenderSceneDataRD *scene = Object::cast_to<RenderSceneDataRD>(p_render_data->get_render_scene_data());
	RenderingDevice *rd = RenderingServer::get_singleton()->get_rendering_device();
	if (buffers == nullptr || scene == nullptr || rd == nullptr) {
		return;
	}
	// The part of the buffers this frame is drawn in: smaller than them under dynamic resolution. Every pass here reads
	// the frame by pixel, so the gas is drawn as for a frame of this size.
	const Size2i size = buffers->get_render_size();
	const Size2i whole = buffers->get_internal_size();
	// An XR camera renders its eyes as the layers of one frame, each with its
	// own projection (on top of the shared camera transform): every eye gets
	// its own pass, on its own slice of the color and depth.
	const uint32_t view_count = MAX(buffers->get_view_count(), 1u);
	if (size.x <= 0 || size.y <= 0 || !buffers->get_internal_texture().is_valid() || !buffers->get_depth_texture().is_valid()) {
		return;
	}
	if (!_ensure_copy_pipeline(rd)) {
		return;
	}

	// Each flow composites over what's drawn so far, so far ones go first.
	const Vector3 eye = scene->get_cam_transform().origin;
	LocalVector<PhysXFlow3D *> sorted;
	LocalVector<real_t> distance;
	for (PhysXFlow3D *flow : flows) {
		sorted.push_back(flow);
		distance.push_back(eye.distance_squared_to(flow->get_draw_center()));
	}
	for (uint32_t i = 1; i < sorted.size(); i++) {
		for (uint32_t j = i; j > 0 && distance[j - 1] < distance[j]; j--) {
			SWAP(distance[j - 1], distance[j]);
			SWAP(sorted[j - 1], sorted[j]);
		}
	}
	// Flow's world is in its own units: scale down to meters first.
	Projection to_meters;
	const real_t inv = 1.0 / FlowBackend::UNITS_PER_METER;
	to_meters.columns[0][0] = inv;
	to_meters.columns[1][1] = inv;
	to_meters.columns[2][2] = inv;
	const Projection world_to_camera = Projection(scene->get_cam_transform().affine_inverse());
	const Projection view = world_to_camera * to_meters;
	float view_f[16];
	to_flow(view, view_f);
	// Flow reads its targets with row 0 at clip-space +Y; Godot's are the
	// other way up (checked on screen: without this the plume is upside down).
	Projection y_flip;
	y_flip.columns[1][1] = -1.0;
	// The frame's lights and shadow atlas, for the scattering pass's shadows.
	const RenderDataRD *render_data_rd = dynamic_cast<const RenderDataRD *>(p_render_data);
	const float luminance = buffers->get_luminance_multiplier();

	for (uint32_t v = 0; v < view_count; v++) {
		const RID color = view_count > 1 ? buffers->get_internal_texture(v) : buffers->get_internal_texture();
		// (A screen-space fluid has written its surface into this depth: the gas
		// is marched up to the liquid.)
		const RID depth = view_count > 1 ? buffers->get_depth_texture(v) : buffers->get_depth_texture();
		if (!color.is_valid() || !depth.is_valid()) {
			continue;
		}
		// The projection the depth buffer was rendered with: Godot's camera
		// projection already carries its depth correction (reverse Z in 0..1, Y
		// as this target needs) and TAA jitter, so Flow reconstructs scene
		// positions from depth exactly. An eye's has the eye's offset in it.
		const Projection camera_projection = view_count > 1 ? scene->get_view_projection(v) : scene->get_cam_projection();
		float projection_f[16];
		to_flow(y_flip * camera_projection, projection_f);
		// For the light scattering pass: clip space (as the depth buffer has it)
		// straight back to world meters.
		const Projection inv_view_projection = (camera_projection * world_to_camera).inverse();
		const Vector3 view_eye = view_count > 1 ? scene->get_cam_transform().xform(scene->get_view_eye_offset(v)) : eye;

		// The gas is drawn straight into the frame when it can be written from a
		// compute pass (Forward+). The Mobile renderer's can't, and holds color
		// halved: the gas is drawn on a full-brightness RGBA16F copy then, written
		// back after.
		const bool direct = rd->texture_get_format(color).usage_bits & RD::TEXTURE_USAGE_STORAGE_BIT;
		if (!direct) {
			// Two passes over the whole frame, on phones each a trip through memory: only with gas in view.
			LocalVector<PhysXFlow3D *> drawn;
			bool shimmers = false;
			for (PhysXFlow3D *flow : sorted) {
				if (flow->will_draw(rd, inv_view_projection, view_count == 1)) {
					drawn.push_back(flow);
					shimmers = shimmers || flow->shimmers();
				}
			}
			const int divisor = CLAMP(GLOBAL_GET_CACHED(int, "physics/physx_3d/flow/mobile_resolution_divisor"), 1, 4);
			// (Hot air bends the whole frame behind it, at the frame's own resolution.)
			const bool low = divisor > 1 && !shimmers && !drawn.is_empty();
			if (drawn.is_empty() || low) {
				if (v == 0) {
					const RID backdrop = PhysXLightShaftsEffect::gas_backdrop(rd, whole);
					if (backdrop.is_valid()) {
						copy_texture(rd, color, backdrop, size);
					}
				}
			}
			if (low) {
				const Projection view_projection = camera_projection * world_to_camera;
				Rect2 share;
				for (uint32_t i = 0; i < drawn.size(); i++) {
					const Rect2 one = drawn[i]->get_view_share(view_projection);
					share = share.has_area() ? (one.has_area() ? share.merge(one) : share) : one;
				}
				const Size2i low_frame((size.x + divisor - 1) / divisor, (size.y + divisor - 1) / divisor);
				const Rect2i part = _fit_low(share, low_frame);
				if (_ensure_low(rd, part.size)) {
					LowPush push = { { part.position.x, part.position.y }, { part.size.x, part.size.y }, { size.x, size.y }, divisor, luminance };
					_low_start(rd, depth, color, push);
					// The camera's projection onto that part alone.
					Projection to_part;
					for (int i = 0; i < 2; i++) {
						const real_t from = 2.0 * part.position[i] * divisor / size[i] - 1.0;
						const real_t to = 2.0 * (part.position[i] + part.size[i]) * divisor / size[i] - 1.0;
						to_part.columns[i][i] = 2.0 / (to - from);
						to_part.columns[3][i] = -(to + from) / (to - from);
					}
					const Projection part_projection = to_part * camera_projection;
					to_flow(y_flip * part_projection, projection_f);
					const Projection inv_part_view_projection = (part_projection * world_to_camera).inverse();
					for (PhysXFlow3D *flow : drawn) {
						flow->render_rd(this, rd, view_f, projection_f, part.size, low_depth, low_gas, inv_part_view_projection, view_eye, render_data_rd != nullptr ? render_data_rd->lights : nullptr, render_data_rd != nullptr ? render_data_rd->shadow_atlas : RID(), render_data_rd != nullptr ? render_data_rd->environment : RID(), render_data_rd != nullptr ? render_data_rd->directional_light_count : 0u, scene->get_cam_transform().affine_inverse(), v == 0, v + 1 == view_count, low_behind);
					}
					push.scale = 1.0f / luminance;
					RENDER_TIMESTAMP("Gas blend");
					_low_blend(rd, depth, color, push);
					RENDER_TIMESTAMP("< Gas blend");
					continue;
				}
				// (Its shaders or textures could not be made: at the frame's resolution, as follows.)
			}
			if (drawn.is_empty()) {
				continue;
			}
		}
		RID target = color;
		if (!direct) {
			if (!work.is_valid() || work_size != whole) {
				if (work.is_valid()) {
					rd->free_rid(work);
				}
				RD::TextureFormat tf;
				tf.width = whole.x;
				tf.height = whole.y;
				tf.format = RD::DATA_FORMAT_R16G16B16A16_SFLOAT;
				tf.usage_bits = RD::TEXTURE_USAGE_STORAGE_BIT | RD::TEXTURE_USAGE_SAMPLING_BIT;
				tf.clear_on_first_use = true; // a part of it is drawn under dynamic resolution, and it is filtered
				work = rd->texture_create(tf, RD::TextureView());
				work_size = whole;
			}
			copy_texture(rd, color, work, size, luminance);
			target = work;
		}
		// The light shafts (drawn next) take their light from the frame without the
		// gas: glowing gas isn't the sun. (As the frame holds it: halved on Mobile.)
		// They draw one view, the first.
		if (v == 0) {
			const RID backdrop = PhysXLightShaftsEffect::gas_backdrop(rd, whole);
			if (backdrop.is_valid()) {
				copy_texture(rd, target, backdrop, size, direct ? 1.0f : 1.0f / luminance);
			}
		}
		for (PhysXFlow3D *flow : sorted) {
			flow->render_rd(this, rd, view_f, projection_f, size, depth, target, inv_view_projection, view_eye, render_data_rd != nullptr ? render_data_rd->lights : nullptr, render_data_rd != nullptr ? render_data_rd->shadow_atlas : RID(), render_data_rd != nullptr ? render_data_rd->environment : RID(), render_data_rd != nullptr ? render_data_rd->directional_light_count : 0u, scene->get_cam_transform().affine_inverse(), v == 0, v + 1 == view_count);
		}
		if (!direct) {
			_write_back(rd, work, color, size, 1.0f / luminance);
		}
	}
}
