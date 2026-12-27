/**************************************************************************/
/*  water_foam_table.cpp                                                  */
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

#include "water_foam_table.h"

#include "water_foam_shared.h"
#include "water_foam_table.glsl.gen.h"

#include "core/object/callable_mp.h"
#include "scene/resources/texture_rd.h"
#include "servers/rendering/rendering_device_binds.h"
#include "servers/rendering/rendering_server.h"

namespace {

constexpr int SIZE = 1024;
constexpr int LAYERS = 3;
constexpr int LEVELS = 11;

RID build_pipeline(RenderingDevice *p_rd, const String &p_text, RID &r_shader) {
	Ref<RDShaderFile> file;
	file.instantiate();
	ERR_FAIL_COND_V_MSG(file->parse_versions_from_text(p_text) != OK, RID(), "Water: the foam table's shader failed to compile.");
	r_shader = p_rd->shader_create_from_spirv(file->get_spirv_stages());
	ERR_FAIL_COND_V(r_shader.is_null(), RID());
	p_rd->set_resource_name(r_shader, "Foam table");
	return p_rd->compute_pipeline_create(r_shader);
}

void free_table(RID p_texture) {
	if (p_texture.is_valid() && RD::get_singleton() != nullptr) {
		RD::get_singleton()->free_rid(p_texture);
	}
}

// Owns the texture it shows.
class WaterFoamTable : public Texture2DArrayRD {
	GDSOFTCLASS(WaterFoamTable, Texture2DArrayRD);

	RID texture;

public:
	Ref<Texture2D> lattice;
	Ref<Texture2D> fbm;

	void bake();
	~WaterFoamTable() {
		if (texture.is_valid()) {
			set_texture_rd_rid(RID());
			RS::get_singleton()->call_on_render_thread(callable_mp_static(&free_table).bind(texture));
		}
	}
};

void WaterFoamTable::bake() {
	RenderingDevice *rd = RD::get_singleton();
	ERR_FAIL_NULL(rd);
	RD::TextureFormat tf;
	tf.format = RD::DATA_FORMAT_R8G8B8A8_UNORM;
	tf.texture_type = RD::TEXTURE_TYPE_2D_ARRAY;
	tf.width = SIZE;
	tf.height = SIZE;
	tf.array_layers = LAYERS;
	tf.mipmaps = LEVELS;
	tf.usage_bits = RD::TEXTURE_USAGE_STORAGE_BIT | RD::TEXTURE_USAGE_SAMPLING_BIT | RD::TEXTURE_USAGE_CAN_COPY_FROM_BIT;
	texture = rd->texture_create(tf, RD::TextureView());
	ERR_FAIL_COND(texture.is_null());
	rd->set_resource_name(texture, "Foam table");

	// The pattern's text without its two uniforms, which are bound here as plain GLSL.
	String shared = String(WATER_FOAM_SHARED_GLSL);
	for (const char *line : { "uniform sampler2D wf_lattice : filter_nearest, repeat_enable;", "uniform sampler2D wf_fbm_table : filter_linear_mipmap, repeat_enable;" }) {
		ERR_FAIL_COND(!shared.contains(line));
		shared = shared.replace(line, "");
	}
	const String text = String(water_foam_table_shader_glsl);
	const String place = "//WATER_FOAM_SHARED\n";
	ERR_FAIL_COND(!text.contains(place));
	RID shaders[2];
	const RID pattern = build_pipeline(rd, text.replace(place, "#define MODE_PATTERN\n#define RENDERER_MOBILE 1\n#define RENDERER_COMPATIBILITY 2\n#define CURRENT_RENDERER 0\nlayout(set = 0, binding = 0) uniform sampler2D wf_lattice;\nlayout(set = 0, binding = 1) uniform sampler2D wf_fbm_table;\n" + shared), shaders[0]);
	const RID halve = build_pipeline(rd, text.replace(place, ""), shaders[1]);

	RD::SamplerState ss;
	ss.repeat_u = RD::SAMPLER_REPEAT_MODE_REPEAT;
	ss.repeat_v = RD::SAMPLER_REPEAT_MODE_REPEAT;
	const RID nearest = rd->sampler_create(ss);
	ss.mag_filter = RD::SAMPLER_FILTER_LINEAR;
	ss.min_filter = RD::SAMPLER_FILTER_LINEAR;
	ss.mip_filter = RD::SAMPLER_FILTER_LINEAR;
	const RID linear = rd->sampler_create(ss);

	if (pattern.is_valid() && halve.is_valid()) {
		RID views[LEVELS];
		RID sets[LEVELS];
		for (int i = 0; i < LEVELS; i++) {
			views[i] = rd->texture_create_shared_from_slice(RD::TextureView(), texture, 0, i, 1, RD::TEXTURE_SLICE_2D_ARRAY, LAYERS);
			Vector<RD::Uniform> uniforms;
			if (i == 0) {
				uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 0, Vector<RID>({ nearest, RS::get_singleton()->texture_get_rd_texture(lattice->get_rid()) })));
				uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 1, Vector<RID>({ linear, RS::get_singleton()->texture_get_rd_texture(fbm->get_rid()) })));
			} else {
				uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 2, Vector<RID>({ linear, views[i - 1] })));
			}
			uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_IMAGE, 3, views[i]));
			sets[i] = rd->uniform_set_create(uniforms, shaders[i == 0 ? 0 : 1], 0);
		}
		rd->draw_command_begin_label("Foam table");
		for (int i = 0; i < LEVELS; i++) {
			RD::ComputeListID list = rd->compute_list_begin();
			rd->compute_list_bind_compute_pipeline(list, i == 0 ? pattern : halve);
			rd->compute_list_bind_uniform_set(list, sets[i], 0);
			rd->compute_list_dispatch_threads(list, MAX(SIZE >> i, 1), MAX(SIZE >> i, 1), LAYERS);
			rd->compute_list_end();
		}
		rd->draw_command_end_label();
		for (int i = LEVELS - 1; i >= 0; i--) {
			rd->free_rid(sets[i]);
			rd->free_rid(views[i]);
		}
	}
	rd->free_rid(nearest);
	rd->free_rid(linear);
	for (const RID &shader : shaders) {
		if (shader.is_valid()) {
			rd->free_rid(shader); // and its pipeline
		}
	}
	set_texture_rd_rid(texture);
	lattice.unref();
	fbm.unref();
}

} // namespace

Ref<TextureLayered> water_foam_table() {
	static ObjectID cached;
	const Ref<TextureLayered> alive(ObjectDB::get_instance<TextureLayered>(cached));
	if (alive.is_valid()) {
		return alive;
	}
	Ref<WaterFoamTable> table;
	table.instantiate();
	table->lattice = water_foam_lattice();
	table->fbm = water_foam_fbm();
	RS::get_singleton()->call_on_render_thread(callable_mp(table.ptr(), &WaterFoamTable::bake));
	cached = table->get_instance_id();
	return table;
}
