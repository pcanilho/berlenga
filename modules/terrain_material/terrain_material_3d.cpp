/**************************************************************************/
/*  terrain_material_3d.cpp                                               */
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

#include "terrain_material_3d.h"

#include "core/config/project_settings.h"
#include "core/io/config_file.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/image.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/worker_thread_pool.h"
#include "core/os/mutex.h"
#include "core/templates/hashfuncs.h"
#include "core/templates/local_vector.h"
#include "scene/resources/image_texture.h"
#include "servers/rendering/rendering_perf_features.h"
#include "servers/rendering/rendering_server.h"
#include "servers/rendering/scan_texture_limit.h"

#include "modules/terrain_deform/landscape_3d.h"
#include "modules/terrain_deform/scan_texture_bc7.h"
#include "modules/terrain_deform/terrain_generator_3d.h"
#include "modules/vegetation/grass_field_3d.h"

// --- TerrainMaterialLayer -----------------------------------------------------------------------------------------

#define LAYER_SETTER(m_type, m_name) \
	void TerrainMaterialLayer::set_##m_name(m_type p_value) { \
		m_name = p_value; \
		emit_changed(); \
	}

void TerrainMaterialLayer::set_albedo_texture(const Ref<Texture2D> &p_value) {
	albedo_texture = p_value;
	albedo_mean_valid = false;
	emit_changed();
}

void TerrainMaterialLayer::set_roughness_texture(const Ref<Texture2D> &p_value) {
	roughness_texture = p_value;
	roughness_mean_valid = false;
	emit_changed();
}

void TerrainMaterialLayer::set_detail_only(bool p_enable) {
	detail_only = p_enable;
	emit_changed();
}

// Mean of a texture over a 64x64 reduction (linear: sRGB decoded for colour), white without a readable image.
static Color _texture_mean(const Ref<Texture2D> &p_texture, bool p_srgb) {
	Color mean(1, 1, 1);
	if (p_texture.is_null()) {
		return mean;
	}
	Ref<Image> img = p_texture->get_image();
	if (img.is_null() || img->is_empty()) {
		return mean;
	}
	img = img->duplicate();
	if (img->is_compressed()) {
		img->decompress();
	}
	img->clear_mipmaps();
	img->convert(Image::FORMAT_RGBA8);
	img->resize(64, 64, Image::INTERPOLATE_BILINEAR);
	double sum[3] = { 0.0, 0.0, 0.0 };
	for (int y = 0; y < 64; y++) {
		for (int x = 0; x < 64; x++) {
			const Color c = p_srgb ? img->get_pixel(x, y).srgb_to_linear() : img->get_pixel(x, y);
			sum[0] += c.r;
			sum[1] += c.g;
			sum[2] += c.b;
		}
	}
	for (int k = 0; k < 3; k++) {
		mean[k] = float(MAX(sum[k] / 4096.0, 1e-3));
	}
	return mean;
}

float TerrainMaterialLayer::get_roughness_mean() const {
	if (!roughness_mean_valid) {
		roughness_mean = _texture_mean(roughness_texture, false).g;
		roughness_mean_valid = true;
	}
	return roughness_mean;
}

Color TerrainMaterialLayer::get_albedo_mean() const {
	if (!albedo_mean_valid) {
		albedo_mean = _texture_mean(albedo_texture, true);
		albedo_mean_valid = true;
	}
	return albedo_mean;
}
LAYER_SETTER(const Ref<Texture2D> &, normal_texture)
LAYER_SETTER(const Ref<Texture2D> &, height_texture)
LAYER_SETTER(const Color &, color)

void TerrainMaterialLayer::set_roughness(float p_roughness) {
	roughness = CLAMP(p_roughness, 0.0f, 1.0f);
	emit_changed();
}

void TerrainMaterialLayer::set_normal_strength(float p_strength) {
	normal_strength = MAX(p_strength, 0.0f);
	emit_changed();
}

void TerrainMaterialLayer::set_tile_size(float p_size) {
	tile_size = MAX(p_size, 0.01f);
	emit_changed();
}

void TerrainMaterialLayer::set_porosity(float p_porosity) {
	porosity = CLAMP(p_porosity, 0.0f, 1.0f);
	emit_changed();
}

void TerrainMaterialLayer::set_displacement(float p_metres) {
	displacement = MAX(p_metres, 0.0f);
	emit_changed();
}

void TerrainMaterialLayer::set_displacement_midlevel(float p_midlevel) {
	displacement_midlevel = CLAMP(p_midlevel, 0.0f, 1.0f);
	emit_changed();
}

void TerrainMaterialLayer::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_albedo_texture", "texture"), &TerrainMaterialLayer::set_albedo_texture);
	ClassDB::bind_method(D_METHOD("get_albedo_texture"), &TerrainMaterialLayer::get_albedo_texture);
	ClassDB::bind_method(D_METHOD("set_normal_texture", "texture"), &TerrainMaterialLayer::set_normal_texture);
	ClassDB::bind_method(D_METHOD("get_normal_texture"), &TerrainMaterialLayer::get_normal_texture);
	ClassDB::bind_method(D_METHOD("set_roughness_texture", "texture"), &TerrainMaterialLayer::set_roughness_texture);
	ClassDB::bind_method(D_METHOD("get_roughness_texture"), &TerrainMaterialLayer::get_roughness_texture);
	ClassDB::bind_method(D_METHOD("set_height_texture", "texture"), &TerrainMaterialLayer::set_height_texture);
	ClassDB::bind_method(D_METHOD("get_height_texture"), &TerrainMaterialLayer::get_height_texture);
	ClassDB::bind_method(D_METHOD("set_color", "color"), &TerrainMaterialLayer::set_color);
	ClassDB::bind_method(D_METHOD("get_color"), &TerrainMaterialLayer::get_color);
	ClassDB::bind_method(D_METHOD("set_roughness", "roughness"), &TerrainMaterialLayer::set_roughness);
	ClassDB::bind_method(D_METHOD("get_roughness"), &TerrainMaterialLayer::get_roughness);
	ClassDB::bind_method(D_METHOD("set_normal_strength", "strength"), &TerrainMaterialLayer::set_normal_strength);
	ClassDB::bind_method(D_METHOD("get_normal_strength"), &TerrainMaterialLayer::get_normal_strength);
	ClassDB::bind_method(D_METHOD("set_tile_size", "metres"), &TerrainMaterialLayer::set_tile_size);
	ClassDB::bind_method(D_METHOD("get_tile_size"), &TerrainMaterialLayer::get_tile_size);
	ClassDB::bind_method(D_METHOD("set_porosity", "porosity"), &TerrainMaterialLayer::set_porosity);
	ClassDB::bind_method(D_METHOD("set_detail_only", "enable"), &TerrainMaterialLayer::set_detail_only);
	ClassDB::bind_method(D_METHOD("is_detail_only"), &TerrainMaterialLayer::is_detail_only);
	ClassDB::bind_method(D_METHOD("get_roughness_mean"), &TerrainMaterialLayer::get_roughness_mean);
	ClassDB::bind_method(D_METHOD("get_albedo_mean"), &TerrainMaterialLayer::get_albedo_mean);
	ClassDB::bind_method(D_METHOD("get_porosity"), &TerrainMaterialLayer::get_porosity);
	ClassDB::bind_method(D_METHOD("set_displacement", "metres"), &TerrainMaterialLayer::set_displacement);
	ClassDB::bind_method(D_METHOD("get_displacement"), &TerrainMaterialLayer::get_displacement);
	ClassDB::bind_method(D_METHOD("set_displacement_midlevel", "midlevel"), &TerrainMaterialLayer::set_displacement_midlevel);
	ClassDB::bind_method(D_METHOD("get_displacement_midlevel"), &TerrainMaterialLayer::get_displacement_midlevel);

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "albedo_texture", PROPERTY_HINT_RESOURCE_TYPE, "Texture2D"), "set_albedo_texture", "get_albedo_texture");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "normal_texture", PROPERTY_HINT_RESOURCE_TYPE, "Texture2D"), "set_normal_texture", "get_normal_texture");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "roughness_texture", PROPERTY_HINT_RESOURCE_TYPE, "Texture2D"), "set_roughness_texture", "get_roughness_texture");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "height_texture", PROPERTY_HINT_RESOURCE_TYPE, "Texture2D"), "set_height_texture", "get_height_texture");
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "color"), "set_color", "get_color");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "roughness", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_roughness", "get_roughness");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "normal_strength", PROPERTY_HINT_RANGE, "0,4,0.01"), "set_normal_strength", "get_normal_strength");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "tile_size", PROPERTY_HINT_RANGE, "0.01,100,0.01,or_greater,suffix:m"), "set_tile_size", "get_tile_size");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "porosity", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_porosity", "get_porosity");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "displacement", PROPERTY_HINT_RANGE, "0,1,0.001,or_greater,suffix:m"), "set_displacement", "get_displacement");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "displacement_midlevel", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_displacement_midlevel", "get_displacement_midlevel");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "detail_only"), "set_detail_only", "is_detail_only");
}

// --- TerrainMaterial3D --------------------------------------------------------------------------------------------

static const char *LAYER_NAMES[TerrainMaterial3D::LAYER_MAX] = { "rock", "scree", "soil", "alluvium", "sand" };
static const char *OVERLAY_NAMES[TerrainMaterial3D::OVERLAY_MAX] = { "rock_variant", "cliff", "cured", "bare_soil", "bare_alluvium", "bank", "trail", "bed", "beach", "mud", "burn", "bare_cold", "snow" };
// Which layers each overlay sits on and the mask (a component of the layer function's om or om2) that carries it.
// Overlays apply in this order, so a later one wins where masks overlap (a cliff face over the rock variant, mud over a trail).
#define TM_L(m_layer) (1 << TerrainMaterial3D::m_layer)
static const int OVERLAY_PARENTS[TerrainMaterial3D::OVERLAY_MAX] = {
	TM_L(LAYER_ROCK), TM_L(LAYER_ROCK), TM_L(LAYER_SOIL) | TM_L(LAYER_ALLUVIUM), TM_L(LAYER_SOIL), TM_L(LAYER_ALLUVIUM),
	TM_L(LAYER_SOIL) | TM_L(LAYER_ALLUVIUM), TM_L(LAYER_SOIL) | TM_L(LAYER_ALLUVIUM), TM_L(LAYER_ALLUVIUM), TM_L(LAYER_SAND),
	TM_L(LAYER_SOIL) | TM_L(LAYER_ALLUVIUM), TM_L(LAYER_SOIL) | TM_L(LAYER_ALLUVIUM), TM_L(LAYER_SOIL) | TM_L(LAYER_ALLUVIUM), 0
};
#undef TM_L
static const char *OVERLAY_MASK[TerrainMaterial3D::OVERLAY_MAX] = { "om.y", "om.x", "om.x", "om.y", "om.y", "om.w", "om2.y", "om2.x", "om.x", "om.z", "om2.z", "om2.w", "" };
static const Color LAYER_DEFAULT_COLORS[TerrainMaterial3D::LAYER_MAX] = {
	Color(0.36, 0.35, 0.33), Color(0.41, 0.40, 0.37), Color(0.2, 0.22, 0.1), Color(0.28, 0.27, 0.16), Color(0.7, 0.62, 0.46)
};
static const char *SURFACE_NAMES[TerrainMaterial3D::SURFACE_MAX] = { "asphalt", "paving", "gravel", "concrete" };
// The surface slots' defaults (docs/ideas/survey-terrain.md, item 1), sRGB of a measured mean solar reflectance: aged
// asphalt 0.12 (new 0.05, 0.15-0.20 after some years: US EPA "Cool Pavements", Table 2), concrete pavers 0.23 in situ
// (Karam et al. 2024, Table 3), gravel 0.20 (chip seal's, an exposed aggregate, EPA Table 2: no gravel measurement
// found), aged portland cement concrete 0.30 (0.40 new, 0.25 after five years, EPA Table 2).
static const Color SURFACE_DEFAULT_COLORS[TerrainMaterial3D::SURFACE_MAX] = {
	Color(0.381, 0.381, 0.381), Color(0.53, 0.513, 0.497), Color(0.505, 0.483, 0.445), Color(0.59, 0.584, 0.567)
};
// Porosity (how much water darkens it, the wetness model's input): dense asphalt is mixed to 4% air voids (AASHTO R 35),
// concrete a little more open at its face, pavers wet through their sand joints, loose crushed gravel 35-45% voids
// (ASTM C29).
static const float SURFACE_DEFAULT_POROSITY[TerrainMaterial3D::SURFACE_MAX] = { 0.05f, 0.15f, 0.4f, 0.1f };

// The surface slots the class table uses (bit per slot), so the shader holds only those layers' code.
int TerrainMaterial3D::_used_surfaces() const {
	if (class_targets.is_null()) {
		return 0;
	}
	int used = 0;
	for (int i = 0; i < surface_classes.size(); i++) {
		const int t = surface_classes[i];
		if (t >= TARGET_ASPHALT && t < TARGET_MAX) {
			used |= 1 << (t - TARGET_ASPHALT);
		}
	}
	return used;
}

// The surface class map's code in the fragment (docs/ideas/survey-terrain.md, item 1), at the tokens the fragment
// leaves for it; none of it without a map, so a material without one compiles as before.
void TerrainMaterial3D::_surface_class_code(String &r_code, int p_used) const {
	const bool on = class_targets.is_valid();
	const bool tint = surface_tint_texture.is_valid();
	String decl, vt, apply, riser, eval, mean, blend, tintc, sground;
	if (on || tint) {
		decl = "\tfloat tm_sf_b = 0.0; // the surface slots' share of the blend\n";
	}
	if (on) {
		// Pages hold the blend but not the slots' share: the class map again, for the effects that keep off sealed ground.
		vt = "\t\t\t\t{\n\t\t\t\t\tvec4 sc_n, sc_f;\n\t\t\t\t\tfloat sc_s, sc_r;\n\t\t\t\t\ttm_surface_class(wp, tm_fp0, sc_n, sc_s, sc_f, sc_r);\n"
			 "\t\t\t\t\ttm_sf_b = clamp(dot(sc_f, vec4(1.0)), 0.0, 1.0);\n\t\t\t\t\tw[2] *= 1.0 - tm_sf_b;\n\t\t\t\t}\n";
		// A mapped class takes its share from the rules (their weights times what the map leaves them), plus its own.
		apply = "\tvec4 tm_sfw = vec4(0.0);\n\t{\n\t\tvec4 sc_n;\n\t\tfloat sc_s, sc_r;\n\t\ttm_surface_class(wp, tm_fp0, sc_n, sc_s, tm_sfw, sc_r);\n"
				"\t\tw[0] = w[0] * sc_r + sc_n.x;\n\t\tw[1] = w[1] * sc_r + sc_n.y;\n\t\tw[2] = w[2] * sc_r + sc_n.z;\n\t\tw[3] = w[3] * sc_r + sc_n.w;\n\t\tw[4] = w[4] * sc_r + sc_s;\n\t}\n";
		// Risers are rock whatever lies on the tread, paving too.
		riser = "\t\t\tw[0] += dot(tm_sfw, vec4(tm_riser));\n\t\t\ttm_sfw *= 1.0 - tm_riser;\n";
		sground = "(1.0 - tm_sf_b) * ";
		for (int i = 0; i < SURFACE_MAX; i++) {
			if (!(p_used & (1 << i))) {
				continue;
			}
			const String n = String("sf_") + SURFACE_NAMES[i];
			const char *ch = "xyzw";
			const String k = itos(i);
			eval += vformat("\tvec3 tm_sfa%s = vec3(0.0);\n\tfloat tm_sfr%s = 1.0;\n\tvec3 tm_sfd%s = vec3(0.0);\n\tfloat tm_sfh%s = -1e9;\n\tfloat tm_sfm%s = 0.0;\n", k, k, k, k, k);
			eval += vformat("\tif (tm_sfw.%c > 1e-3) {\n\t\tfloat h;\n\t\ttm_%s(wp, tm_pn, cliff, tm_dpx, tm_dpy, tm_xi, tm_lc, tm_lc_dn, tm_sfa%s, tm_sfr%s, tm_sfd%s, h, tm_sfm%s);\n\t\ttm_sfh%s = tm_sfw.%c + h * tm_blend_depth * 2.0;\n\t\ttop = max(top, tm_sfh%s);\n\t}\n", ch[i], n, k, k, k, k, k, ch[i], k);
			blend += vformat("\t{\n\t\tfloat b = tm_sfw.%c > 1e-3 ? max(tm_sfh%s - top + tm_hb_depth, 0.0) : 0.0;\n\t\ttotal += b;\n\t\talbedo += tm_sfa%s * b;\n\t\trough += tm_sfr%s * b;\n\t\tdn += tm_sfd%s * b;\n\t\tporosity += tm_%s_porosity * b;\n\t\ttm_disp_m += tm_sfm%s * b;\n\t\ttm_sf_b += b;\n", ch[i], k, k, k, k, n, k);
			if (tint) {
				blend += vformat("\t\ttm_tmean += tm_%s_tint_mean * b;\n", n);
			}
			blend += "\t}\n";
		}
		tintc += "\ttm_sf_b /= total;\n";
	}
	if (tint) {
		// The tint map (OMPV's colour map; aerial imagery): the blend keeps its detail and its mean becomes the map's colour.
		String means;
		for (int i = 0; i < LAYER_MAX; i++) {
			means += String(i ? ", " : "") + "tm_" + LAYER_NAMES[i] + "_tint_mean";
		}
		eval = "\tvec3 tm_tmean = vec3(0.0);\n\tvec3 tm_lmean[5] = vec3[5](" + means + ");\n" + eval;
		mean = "\t\ttm_tmean += tm_lmean[i] * b;\n";
		tintc += "\t{\n\t\tvec4 st = tm_surface_tint(wp, tm_fp0);\n\t\tif (st.a > 0.0) {\n\t\t\tvec3 m = tm_tmean / total;\n"
				 "\t\t\talbedo *= mix(vec3(1.0), clamp(st.rgb / max(m, vec3(1e-3)), vec3(0.0), vec3(4.0)), clamp(st.a, 0.0, 1.0));\n\t\t}\n\t}\n";
	}
	r_code = r_code.replace("TM_SC_DECL", decl).replace("TM_SC_VT", vt).replace("TM_SC_APPLY", apply).replace("TM_SC_RISER", riser);
	r_code = r_code.replace("TM_SC_EVAL", eval).replace("TM_SC_MEAN", mean).replace("TM_SC_BLEND", blend).replace("TM_SC_TINT", tintc).replace("TM_SC_SGROUND", sground);
}

// tm_vn() from a table (rendering/terrain/material/noise_from_table): the lattice's random values stand in a 512 x 512
// layer, each height of the lattice reads it shifted by (37, 178) (the usual 3D value noise from one 2D table, Quilez): level
// ground repeats after 512 cells, and of all shifts this one leaves the farthest nearest repeat on a slope, 69 cells. A
// texel holds the four corners round its cell and the next texel the four above them: two reads, no filtering, so the
// fraction keeps its full precision where the texture unit's own would step at 1/256. Two byte texels, not one of
// integers: the path tracer's materials read colour textures only.
static constexpr int TM_VN_CELLS = 512;
static constexpr int TM_VN_STEP_X = 37;
static constexpr int TM_VN_STEP_Z = 178;
// The numbers in here are the three above.
static const char *tm_vn_table_code = R"(uniform sampler2D tm_vn_table : filter_nearest, repeat_disable;
float tm_vn(vec3 p) {
	vec3 i = floor(p);
	vec3 f = p - i;
	f = f * f * (3.0 - 2.0 * f);
	ivec3 q = ivec3(i);
	ivec2 cell = (q.xz + q.y * ivec2(37, 178)) & ivec2(511);
	cell.x *= 2;
	vec4 h = mix(texelFetch(tm_vn_table, cell, 0), texelFetch(tm_vn_table, cell + ivec2(1, 0), 0), f.y);
	vec2 e = mix(h.xy, h.zw, f.z);
	return mix(e.x, e.y, f.x);
}
)";

// The stones' and joints' cells: the point and the hash of one from one read. Every second value both ways, so no two cells
// share one.
static const char *tm_rd_near_cell_table_code = R"(vec4 tm_rd_near_cell(vec3 p, vec3 f, int i) {
	ivec3 o = ivec3(i % 3, (i / 3) % 3, i / 9) - 1;
	ivec3 q = ivec3(p) + o;
	ivec2 cell = (q.xz * 2 + q.y * ivec2(37, 178)) & ivec2(511);
	vec4 h = texelFetch(tm_vn_table, ivec2(cell.x * 2, cell.y), 0);
	return vec4(vec3(o) + h.xyz * 0.8 + 0.1 - f, h.w * (255.0 / 256.0) + h.x * (1.0 / 256.0));
}
)";

// tm_rd_near() from a list (candidates a box, as in Heckbert 1982, locally sorted search): for each half cell (an octant) the ten of the 27 cells whose points are nearest to its middle, so
// a search reads 12 texels where it read 31 and sorts ten points instead of 27. The cells' points come from the table above,
// so all the lists there can be are these: 512 x 256 cells of 8 octants. An entry is two texels: ten offsets of 6 bits (2 an
// axis, 0 to 2) in two words of 30, whose top two bits hold how near to the middle the eleventh point can be, in 16 steps.
// Forward+ only: 8 MB.
static constexpr int TM_NEAR_KEEP = 10;
static constexpr float TM_NEAR_REACH = 0.98f; // the middle to the eleventh point, in cells: at least 0.984 over the whole table
static constexpr float TM_NEAR_REACH_STEP = 0.0245f;
// The numbers in here are the ones above.
static const char *tm_rd_near_list_code = R"(uniform sampler2D tm_rd_near_list : filter_nearest, repeat_disable;
vec4 tm_rd_near_at(ivec2 cell, vec3 f, uint list) {
	ivec3 o = ivec3(uvec3(list, list >> 2u, list >> 4u) & uvec3(3u)) - 1;
	ivec2 at = (cell + o.xz * 2 + o.y * ivec2(37, 178)) & ivec2(511);
	vec4 h = texelFetch(tm_vn_table, ivec2(at.x * 2, at.y), 0);
	return vec4(vec3(o) + h.xyz * 0.8 + 0.1 - f, h.w * (255.0 / 256.0) + h.x * (1.0 / 256.0));
}
uint tm_rd_near_offset(uvec2 list, uint i) {
	return i < 5u ? list.x >> (i * 6u) : list.y >> (i * 6u - 30u);
}
TmRdNear tm_rd_near(vec3 p) {
	vec3 i = floor(p);
	vec3 f = p - i;
	ivec3 q = ivec3(i);
	ivec2 cell = (q.xz * 2 + q.y * ivec2(37, 178)) & ivec2(511);
	vec3 half_cell = step(0.5, f);
	ivec3 oct = ivec3(half_cell);
	ivec2 at = ivec2(cell.x * 4 + oct.x, cell.y * 2 + oct.y + oct.z * 2);
	uvec4 lo = uvec4(texelFetch(tm_rd_near_list, at, 0) * 255.0 + 0.5);
	uvec4 hi = uvec4(texelFetch(tm_rd_near_list, at + ivec2(2, 0), 0) * 255.0 + 0.5);
	uvec2 list = uvec2(lo.x, hi.x) | (uvec2(lo.y, hi.y) << uvec2(8u)) | (uvec2(lo.z, hi.z) << uvec2(16u)) | (uvec2(lo.w, hi.w) << uvec2(24u));
	// The five nearest by keys, as in the search of all 27.
	uvec4 k = uvec4(0x7f000000u);
	uint k5 = 0x7f000000u;
	[[dont_unroll]] for (uint c = 0u; c < 10u; c++) {
		vec4 a = tm_rd_near_at(cell, f, tm_rd_near_offset(list, c));
		uint key = (floatBitsToUint(dot(a.xyz, a.xyz)) & ~31u) | c;
		uint low = min(k.x, key);
		key = max(k.x, key);
		k.x = low;
		low = min(k.y, key);
		key = max(k.y, key);
		k.y = low;
		low = min(k.z, key);
		key = max(k.z, key);
		k.z = low;
		low = min(k.w, key);
		key = max(k.w, key);
		k.w = low;
		k5 = min(k5, key);
	}
	TmRdNear n;
	n.q0 = p;
	n.c0 = tm_rd_near_at(cell, f, tm_rd_near_offset(list, k.x & 31u));
	n.c1 = tm_rd_near_at(cell, f, tm_rd_near_offset(list, k.y & 31u));
	n.c2 = tm_rd_near_at(cell, f, tm_rd_near_offset(list, k.z & 31u));
	n.c3 = tm_rd_near_at(cell, f, tm_rd_near_offset(list, k.w & 31u));
	// A point left out is no nearer to p than its distance from the middle less p's own.
	float left_out = 0.98 + 0.0245 * float((list.x >> 30u) | ((list.y >> 30u) << 2u));
	n.reach = min(sqrt(uintBitsToFloat(k5 & ~31u)), left_out - distance(f, 0.25 + 0.5 * half_cell));
	return n;
}
)";

// The warp of the stones' cells: three noises, each two texels that stay the same over a cell of about a metre. Held packed,
// as they lie in the table: nine numbers through the march, where the hashes' corners and cells are 33.
static const char *tm_rd_warp_table_code = R"(struct TmRdWarp {
	uvec3 cell; // the texel of each noise
	uvec3 lo;
	uvec3 hi;
};
TmRdWarp tm_rd_warp_none() {
	TmRdWarp c;
	c.cell = uvec3(0xffffffffu); // no texel
	c.lo = c.hi = uvec3(0u);
	return c;
}
uint tm_rd_warp_cell(vec3 i) {
	ivec3 q = ivec3(i);
	uvec2 cell = uvec2((q.xz + q.y * ivec2(37, 178)) & ivec2(511));
	return cell.x | (cell.y << 16u);
}
uvec2 tm_rd_warp_texels(uint cell) {
	ivec2 at = ivec2(int(cell & 0xffffu) * 2, int(cell >> 16u));
	return uvec2(packUnorm4x8(texelFetch(tm_vn_table, at, 0)), packUnorm4x8(texelFetch(tm_vn_table, at + ivec2(1, 0), 0)));
}
float tm_rd_corners(uint lo, uint hi, vec3 f) { // as tm_vn()
	f = f * f * (3.0 - 2.0 * f);
	vec4 h = mix(unpackUnorm4x8(lo), unpackUnorm4x8(hi), f.y);
	vec2 e = mix(h.xy, h.zw, f.z);
	return mix(e.x, e.y, f.x);
}
vec3 tm_rd_stone_warp(vec3 q, inout TmRdWarp c) {
	vec3 a0 = q * 0.37, a1 = q * 0.41 + 5.0, a2 = q * 0.33 + 9.0;
	vec3 i0 = floor(a0), i1 = floor(a1), i2 = floor(a2);
	uvec3 cell = uvec3(tm_rd_warp_cell(i0), tm_rd_warp_cell(i1), tm_rd_warp_cell(i2));
	if (cell != c.cell) {
		c.cell = cell;
		uvec2 t0 = tm_rd_warp_texels(cell.x), t1 = tm_rd_warp_texels(cell.y), t2 = tm_rd_warp_texels(cell.z);
		c.lo = uvec3(t0.x, t1.x, t2.x);
		c.hi = uvec3(t0.y, t1.y, t2.y);
	}
	return (vec3(tm_rd_corners(c.lo.x, c.hi.x, a0 - i0), tm_rd_corners(c.lo.y, c.hi.y, a1 - i1), tm_rd_corners(c.lo.z, c.hi.z, a2 - i2)) - 0.5) * 0.9;
}
)";

static Ref<ImageTexture> tm_vn_table;
static Ref<ImageTexture> tm_near_list;

static Mutex tm_vn_table_mutex; // materials are made on loading threads too

static Ref<ImageTexture> _noise_table() {
	MutexLock lock(tm_vn_table_mutex);
	if (tm_vn_table.is_null()) {
		constexpr int N = TM_VN_CELLS;
		LocalVector<uint8_t> cells;
		cells.resize(N * N);
		// Every value equally often, in shuffled order (Fisher and Yates): the noise's mean is exactly one half.
		uint32_t state = 0x9E3779B9u;
		for (int i = 0; i < N * N; i++) {
			state = state * 1664525u + 1013904223u;
			const uint32_t j = uint32_t((uint64_t(hash_murmur3_one_32(state)) * uint64_t(i + 1)) >> 32);
			cells[i] = cells[j];
			cells[j] = uint8_t(i & 255);
		}
		Vector<uint8_t> data;
		data.resize(N * 2 * N * 4);
		uint8_t *w = data.ptrw();
		for (int z = 0; z < N; z++) {
			for (int x = 0; x < N * 2; x++) {
				const int up = x & 1;
				for (int k = 0; k < 4; k++) {
					const int cx = ((x >> 1) + (k & 1) + up * TM_VN_STEP_X) & (N - 1);
					const int cz = (z + (k >> 1) + up * TM_VN_STEP_Z) & (N - 1);
					*w++ = cells[cz * N + cx];
				}
			}
		}
		tm_vn_table = ImageTexture::create_from_image(Image::create_from_data(N * 2, N, false, Image::FORMAT_RGBA8, data));
	}
	return tm_vn_table;
}

struct NearListRows {
	const uint8_t *r; // the table, two texels a cell
	uint8_t *w;
};

// One row of cells (every second row of the table), eight octants each.
static void _near_list_row(void *p_rows, uint32_t p_row) {
	constexpr int N = TM_VN_CELLS;
	const uint8_t *r = static_cast<NearListRows *>(p_rows)->r;
	uint8_t *w = static_cast<NearListRows *>(p_rows)->w;
	const int cz = int(p_row) * 2;
	for (int cx = 0; cx < N; cx++) {
		float px[27], py[27], pz[27];
		for (int i = 0; i < 27; i++) {
			const int ox = i % 3 - 1, oy = (i / 3) % 3 - 1, oz = i / 9 - 1;
			const uint8_t *t = r + (((cz + oz * 2 + oy * TM_VN_STEP_Z) & (N - 1)) * N * 2 + ((cx + ox * 2 + oy * TM_VN_STEP_X) & (N - 1)) * 2) * 4;
			px[i] = float(ox) + float(t[0]) * (0.8f / 255.0f) + 0.1f;
			py[i] = float(oy) + float(t[1]) * (0.8f / 255.0f) + 0.1f;
			pz[i] = float(oz) + float(t[2]) * (0.8f / 255.0f) + 0.1f;
		}
		for (int oct = 0; oct < 8; oct++) {
			const float mx = 0.25f + 0.5f * float(oct & 1), my = 0.25f + 0.5f * float((oct >> 1) & 1), mz = 0.25f + 0.5f * float(oct >> 2);
			float dist[TM_NEAR_KEEP + 1]; // squared, nearest first, and the eleventh
			int id[TM_NEAR_KEEP + 1];
			int held = 0;
			for (int i = 0; i < 27; i++) {
				const float d = (px[i] - mx) * (px[i] - mx) + (py[i] - my) * (py[i] - my) + (pz[i] - mz) * (pz[i] - mz);
				if (held > TM_NEAR_KEEP && d >= dist[TM_NEAR_KEEP]) {
					continue;
				}
				int at = held > TM_NEAR_KEEP ? TM_NEAR_KEEP : held++;
				for (; at > 0 && dist[at - 1] > d; at--) {
					dist[at] = dist[at - 1];
					id[at] = id[at - 1];
				}
				dist[at] = d;
				id[at] = i;
			}
			uint32_t list[2] = { 0, 0 };
			for (int i = 0; i < TM_NEAR_KEEP; i++) {
				const uint32_t o = uint32_t(id[i] % 3) | (uint32_t((id[i] / 3) % 3) << 2) | (uint32_t(id[i] / 9) << 4);
				list[i / 5] |= o << ((i % 5) * 6);
			}
			// Outside the 27 cells no point is nearer to the middle than 1.35. Rounded down: a list may promise less.
			const float left_out = MIN(Math::sqrt(dist[TM_NEAR_KEEP]), 1.35f);
			const uint32_t step = uint32_t(CLAMP(int(Math::floor((left_out - TM_NEAR_REACH) / TM_NEAR_REACH_STEP)), 0, 15));
			list[0] |= (step & 3u) << 30;
			list[1] |= (step >> 2) << 30;
			for (int half = 0; half < 2; half++) {
				uint8_t *t = w + ((cz * 2 + (oct >> 1)) * N * 4 + cx * 4 + (oct & 1) + half * 2) * 4;
				for (int b = 0; b < 4; b++) {
					t[b] = uint8_t(list[half] >> (b * 8));
				}
			}
		}
	}
}

// The lists tm_rd_near_list_code reads, from the table's own bytes: 28 million distances, half a second on one core, so
// on all of them. Not under the lock: the wait may run another material's task on this thread.
static Ref<ImageTexture> _near_list() {
	const Ref<ImageTexture> table = _noise_table();
	{
		MutexLock lock(tm_vn_table_mutex);
		if (tm_near_list.is_valid()) {
			return tm_near_list;
		}
	}
	constexpr int N = TM_VN_CELLS;
	const Vector<uint8_t> cells = table->get_image()->get_data();
	Vector<uint8_t> data;
	data.resize(N * 4 * N * 2 * 4);
	NearListRows rows = { cells.ptr(), data.ptrw() };
	WorkerThreadPool *pool = WorkerThreadPool::get_singleton();
	pool->wait_for_group_task_completion(pool->add_native_group_task(_near_list_row, &rows, N / 2, -1, true, SNAME("TerrainMaterial3D stones")));
	const Ref<ImageTexture> made = ImageTexture::create_from_image(Image::create_from_data(N * 4, N * 2, false, Image::FORMAT_RGBA8, data));
	MutexLock lock(tm_vn_table_mutex);
	if (tm_near_list.is_null()) {
		tm_near_list = made;
	}
	return tm_near_list;
}

// tm_cl_scale() from what the landscape worked out at the near ground's lattice (GroundSurface3D::_update_relief_scale(), a
// quarter of a metre apart by default; the limit changes over some two metres).
static const char *const tm_cl_scale_map_code = R"(global uniform sampler2D ground_deform_relief_scale : hint_default_white, filter_linear, repeat_disable;
vec2 tm_cl_scale(vec3 p, vec2 k, float tn, vec3 m) {
	return min(k, textureLod(ground_deform_relief_scale, (p.xz - ground_deform_height_rect.xy) / ground_deform_height_rect.zw, 0.0).rg);
}
)";

static bool _relief_scale_from_map() {
	return bool(ProjectSettings::get_singleton()->get_setting("rendering/terrain/material/relief_scale_from_map", true));
}

static bool _noise_from_table() {
	return bool(ProjectSettings::get_singleton()->get_setting("rendering/terrain/material/noise_from_table", true));
}

// The code from p_from to p_to stays for Compatibility, whose materials have no texture unit to spare.
static void _noise_from_table_code(String &r_code, const String &p_from, const String &p_to, const String &p_table_code, const String &p_where = "CURRENT_RENDERER != RENDERER_COMPATIBILITY") {
	const int from = r_code.find(p_from);
	if (from < 0) {
		return; // no rock detail in this material
	}
	const int to = r_code.find(p_to, from);
	ERR_FAIL_COND(to < 0);
	r_code = r_code.substr(0, from) + "#if " + p_where + "\n" + p_table_code + "#else\n" + r_code.substr(from, to - from) + "#endif\n" + r_code.substr(to);
}

void TerrainMaterial3D::free_shared() {
	tm_vn_table.unref();
	tm_near_list.unref();
}

// The Compatibility renderer's tier (docs/ideas/terrain-material.md, "Compatibility"). OpenGL ES 3.0 promises 16
// fragment texture units and the GLES3 renderer keeps the top 11 for its own (shadows, sky, reflections: the
// max_texture_image_units - N binds in rasterizer_scene_gles3.cpp), so a material has five. The full material reads
// about sixty, and only samplers a program actually reads count, so the tier compiles systems out instead of binding
// fewer: after each system's presence global (its rect, z 0 = none) a #define under CURRENT_RENDERER pins it to
// "none", and the system's code folds away with its samplers, as Unreal's feature-level switches and Unity's
// shader_feature keywords build a lower tier from one source. The units left after the material's own textures go
// to the systems below in order (the ground's look first); the rest stay out on Compatibility. The other renderers
// are unchanged.
static const int TM_COMPAT_MATERIAL_UNITS = 5;
static void _compatibility_tier_code(String &r_code) {
	struct System {
		const char *global; // presence global, pinned to vec4(0.0) when out
		int units; // samplers it reads
	};
	// Kept while units are left, in this order.
	static const System ranked[] = {
		{ "terrain_climate_rect", 1 }, // bare soil and cured cover by climate
		{ "terrain_geology_rect", 1 }, // rock types
		{ "terrain_cliff_rect", 2 }, // cliff faces and their foot
	};
	// Always out on Compatibility: their data come from compute passes the renderer lacks (deformation, snow,
	// weather, ripples, scans, page cache), or they cost more units than the tier has.
	static const char *out[] = {
		"crop_ground_rect", "forest_floor_rect", "grass_graze_rect", "grass_ground_params", "grass_ground_rect", "grass_mow_rect",
		"ground_beach_band", "ground_beach_scan_params", "ground_deform_height_rect", "ground_deform_land_rect", "ground_deform_near_rect",
		"ground_deform_rect", "ground_mud_params", "ground_ripple_rect", "ground_sand_scan_params", "ground_wear_rect", "rock_contact_rect",
		"rock_far_cover_rect", "snow_map_rect", "snow_world_rect", "terrain_bank_relief", "terrain_canopy_rect", "terrain_cliff_relief",
		"terrain_cover_rect", "terrain_dune_cover_rect", "terrain_frost_rect", "terrain_sand_interdune_rect", "terrain_sky_near_rect",
		"terrain_sky_rect", "terrain_stand_rect", "terrain_tile_flow_rect", "terrain_vt_params", "vegetation_far_rect", "weather_contact_rect",
		"weather_map_rect", "weather_spray_rect"
	};
	// The material's own textures (layer and overlay scans) come first.
	int units = TM_COMPAT_MATERIAL_UNITS;
	for (int at = r_code.find("\nuniform sampler"); at >= 0; at = r_code.find("\nuniform sampler", at + 1)) {
		units--;
	}
	units += 2; // tm_gc_near and tm_gc_far, counted above, are pinned off below
	// The pore water map (GroundSurface3D, written on the CPU) keeps its unit: wetness, cracks, ice, salt and sand
	// shares all read it, and its rect rides in its own last row, so it has no presence global to pin.
	if (r_code.contains("global uniform sampler2D ground_wet_map")) {
		units--;
	}
	Vector<String> pinned;
	for (const System &sys : ranked) {
		if (sys.units <= units) {
			units -= sys.units;
		} else {
			pinned.push_back(sys.global);
		}
	}
	for (const char *g : out) {
		pinned.push_back(g);
	}
	if (units < 0) {
		WARN_PRINT_ONCE(vformat("TerrainMaterial3D: on Compatibility the material's own textures need %d texture units more than the %d a material has on OpenGL ES 3.0; devices with only 16 may draw it wrong.", -units, TM_COMPAT_MATERIAL_UNITS));
	}
	for (const String &g : pinned) {
		const int at = r_code.find("global uniform vec4 " + g + ";");
		if (at < 0) {
			continue; // that system's code is not in this material
		}
		const int eol = r_code.find("\n", at);
		r_code = r_code.insert(eol + 1, vformat("#if CURRENT_RENDERER == RENDERER_COMPATIBILITY\n#define %s vec4(0.0)\n#endif\n", g));
	}
	// Systems without a presence global: the rock field's ground cover (a material switch) and the forest litter scans
	// (read wherever the litter is). Each call or switch is pinned after its declaration.
	struct After {
		const char *decl;
		const char *define;
	};
	static const After afters[] = {
		{ "uniform bool tm_gc_on = false;", "#define tm_gc_on false" },
		{ "vec3 forest_floor(vec3 world_pos, vec3 albedo) {", "#define forest_floor(m_world_pos, m_albedo) (m_albedo)" },
	};
	for (const After &a : afters) {
		const int at = r_code.find(a.decl);
		if (at < 0) {
			continue;
		}
		// After the declaration line, or after the function's closing brace.
		const int eol = String(a.decl).ends_with("{") ? r_code.find("\n}\n", at) + 2 : r_code.find("\n", at);
		r_code = r_code.insert(eol + 1, vformat("#if CURRENT_RENDERER == RENDERER_COMPATIBILITY\n%s\n#endif\n", a.define));
	}
}

// The effects drawn over the ground that live in a region of the world, by the global shader parameter that says where
// (RenderingServer.shader_set_region_gate): a draw none of a gate's regions reaches compiles their code out. "rect":
// the effect is nothing outside its rect; "set": it reaches past it (a clamped or faded edge), so only its absence
// closes the gate.
static const char *const region_gate_list[RSE::SHADER_REGION_GATE_MAX] = {
	"snow_map_rect,snow_world_rect",
	"ground_deform_rect:set,ground_ripple_rect:set,ground_wet_map:set",
	"weather_map_rect:set,weather_contact_rect:set",
	"grass_ground_rect:set",
	"crop_ground_rect,forest_floor_rect,vegetation_far_rect",
	"terrain_stand_rect,terrain_frost_rect,rock_contact_rect",
	"weather_spray_rect",
	"terrain_canopy_rect,terrain_cover_rect,rock_far_cover_rect",
};

// Each effect already asks whether its region is there: the gate joins that question, so closing it takes the branch
// the effect has for "none here".
static void _region_gate_code(String &r_code) {
	for (int i = 0; i < RSE::SHADER_REGION_GATE_MAX; i++) {
		const String reach = "REGION_REACH" + itos(i);
		for (const String &region : String(region_gate_list[i]).split(",")) {
			const String name = region.get_slicec(':', 0);
			if (name == "ground_wet_map") {
				continue;
			}
			r_code = r_code.replace(name + ".z > 0.0", "(" + reach + " && " + name + ".z > 0.0)");
			r_code = r_code.replace(name + ".z <= 0.0", "(!" + reach + " || " + name + ".z <= 0.0)");
		}
	}
	// The wet map has no rect: its size says whether it holds blocks.
	const String size = "ivec2 ts = textureSize(ground_wet_map, 0);\n\tif (";
	r_code = r_code.replace(size, size + "!REGION_REACH1 || ");
}

// Diagnostic (rendering/terrain/virtual_texture/raster_leave_out_test): parts of the page shader left out of its code, so the
// time they take is the difference between two frames. The first bits are the region gates' effects (region_gate_list), the
// rest what no gate holds.
enum {
	LEAVE_OUT_STONES = RSE::SHADER_REGION_GATE_MAX, // the scree stones' parallax, normals and colour
	LEAVE_OUT_LEDGES, // the relief's own normal and its ledges' shadow
	LEAVE_OUT_GLITTER, // the sand's
	LEAVE_OUT_HILLS, // the hills' far shadow and the sky they hide, and the light the ground sends back
	LEAVE_OUT_GRAINS, // the ground detail's grains past their reach
	LEAVE_OUT_MAX,
};
static void _leave_out(String &r_code, uint32_t p_parts) {
	const struct {
		int bit;
		const char *test;
		const char *never;
	} parts[] = {
		{ LEAVE_OUT_STONES, "if (tm_vt ? TM_STONES_READ && ", "if (tm_vt ? false && " },
		{ LEAVE_OUT_LEDGES, "TM_PAGE_FACE", "" },
		{ LEAVE_OUT_LEDGES, "if (!IN_RAY_TRACING && (tm_cl_p.w > 0.0", "if (false && (tm_cl_p.w > 0.0" },
		{ LEAVE_OUT_GLITTER, "float sg = TM_FAR ? 0.0", "float sg = true ? 0.0" },
		{ LEAVE_OUT_HILLS, "if (terrain_sun_horizon_size.z > 0.0 && (", "if (false && (" },
		{ LEAVE_OUT_HILLS, "if (terrain_sky_rect.z > 0.0 && tm_sky_occlusion", "if (false && tm_sky_occlusion" },
		{ LEAVE_OUT_GRAINS, "if (tm_gc_on) {", "if (false) {" },
	};
	for (const auto &p : parts) {
		if (p_parts & (1u << p.bit)) {
			if (!r_code.contains(p.test)) {
				print_line(vformat("TerrainMaterial3D: this material has no part %d to leave out (\"%s\").", p.bit, p.test));
			}
			r_code = r_code.replace(p.test, p.never);
		}
	}
}

static void _region_gates_set(const Ref<Shader> &p_shader) {
	for (int i = 0; i < RSE::SHADER_REGION_GATE_MAX; i++) {
		RS::get_singleton()->shader_set_region_gate(p_shader->get_rid(), i, String(region_gate_list[i]).split(","));
	}
}

String TerrainMaterial3D::_generate_shader_code(GroundShader p_kind) const {
	const bool p_page_shader = p_kind != GROUND_SHADER_FULL;
	String c;
	c += "// TerrainMaterial3D (docs/ideas/terrain-material.md). Generated: edit the material, not this code.\n";
	c += "shader_type spatial;\nrender_mode cull_back;\n\n";
	c += TerrainGenerator3D::get_geology_shader_code();
	c += TerrainGenerator3D::get_sand_shader_code();
	c += R"(
// The dune tone's noise: the same hash and value noise as the ground's (material.cpp ground_ripple_hash and
// ground_ripple_vn), so the tone meets the GroundSurface3D patch's without a seam.
float tm_dune_hash(ivec2 p_c, uint p_s) {
	uint h = (uint(p_c.x) * 0x8da6b343u) ^ (uint(p_c.y) * 0xd8163841u) ^ (p_s * 0xcb1ab31fu);
	h = (h ^ (h >> 16u)) * 0x7feb352du;
	h = (h ^ (h >> 15u)) * 0x846ca68bu;
	h ^= h >> 16u;
	return float(h >> 8u) * (1.0 / 16777216.0);
}
float tm_dune_vn(vec2 p_p, uint p_s) {
	vec2 i = floor(p_p);
	vec2 f = p_p - i;
	vec2 u = f * f * (3.0 - 2.0 * f);
	ivec2 c = ivec2(i);
	return mix(mix(tm_dune_hash(c, p_s), tm_dune_hash(c + ivec2(1, 0), p_s), u.x), mix(tm_dune_hash(c + ivec2(0, 1), p_s), tm_dune_hash(c + ivec2(1, 1), p_s), u.x), u.y);
}
// The coarse lag's share on an interdune flat (the dune tone's lag term): the floors between dunes, flat, patchy.
float tm_dune_lag(vec2 p_xz, float p_normal_y, float p_interdune) {
	if (p_interdune < 0.0) {
		return 0.0;
	}
	float thin = p_interdune;
	return thin * smoothstep(0.93, 0.98, p_normal_y) * mix(0.45, 1.0, tm_dune_vn(p_xz / 23.0, 43u));
}
// Granule ripples (megaripples) on that lag: the coarse grains the wind cannot lift creep up into long, low ripples
// 0.5 to 2 m apart and up to 5 cm high (ripple index about 25), broad crests armoured with coarse granules over
// troughs of finer sand (Sharp 1963; Ellwood, Evans and Wilson 1975; Yizhaq 2008; Lammel et al. 2018). In plan the
// crests are sinuous and fork in Y-junctions, and each fades out along its length over a few metres. Crests run
// across p_wind, the dune-building wind (unit, x and z). p_weight: the lag's share; p_fp: the pixel's footprint (m),
// crests closer than about four pixels fade to their mean tone. Returns the slope (dh/dx, dh/dz); p_tint: the albedo
// factor (the crests' coarse grains, paler than the troughs' fines).
// The phase (in wavelengths): the spacing wanders between about 0.5 and 2 m (a warp along the wind whose slope adds
// to or takes from the 1.1 m mean) and the crests bend over metres; they end by tapering out (no phase defects:
// a defect's closed contours read as small rimmed pits).
float tm_granule_phase(vec2 p_xz, vec2 p_k, vec2 p_t) {
	float along = dot(p_xz, p_k);
	float across = dot(p_xz, p_t);
	float s = along / 1.1 + 2.5 * tm_dune_vn(vec2(along / 6.0, across / 5.0), 52u) + 1.2 * tm_dune_vn(p_xz / 9.0, 51u);
	return s;
}
vec2 tm_granule_ripples(vec2 p_xz, float p_weight, vec2 p_wind, float p_fp, out vec3 p_tint) {
	p_tint = vec3(1.0);
	if (p_weight <= 0.0 || dot(p_wind, p_wind) < 0.5) {
		return vec2(0.0);
	}
	vec2 k = p_wind;
	vec2 t = vec2(-k.y, k.x);
	float along = dot(p_xz, k);
	float across = dot(p_xz, t);
	// Crests tens of wavelengths long that taper out at their ends (or merge at a fork).
	float amp = p_weight * smoothstep(0.15, 0.5, tm_dune_vn(vec2(along / 3.0, across / 15.0), 53u));
	if (amp <= 0.0) {
		return vec2(0.0);
	}
	// The slope from the phase's own gradient (the warp turns the crests), by differences.
	float e = 0.03;
	float s = tm_granule_phase(p_xz, k, t);
	vec2 gs = vec2(tm_granule_phase(p_xz + vec2(e, 0.0), k, t) - s, tm_granule_phase(p_xz + vec2(0.0, e), k, t) - s);
	gs /= e;
	float c = 0.5 + 0.5 * cos(6.2831853 * s);
	// Resolved by the local spacing (1 / |grad s|).
	float lam = 1.0 / max(length(gs), 0.3);
	float resolved = 1.0 - smoothstep(0.15 * lam, 0.3 * lam, p_fp);
	vec3 crest = vec3(1.08, 1.05, 0.99);
	vec3 trough = vec3(0.95, 0.92, 0.87);
	// About a third of a ripple's length is crest: the unresolved pixel takes the mean.
	vec3 rt = mix(trough, crest, smoothstep(0.35, 0.8, c));
	vec3 mt = mix(trough, crest, 0.4);
	p_tint = mix(vec3(1.0), mix(mt, rt, resolved), amp);
	// Low and rounded (h = 0.04 amp c, slopes under 7 degrees, so a low sun leaves no hard-edged dark troughs):
	// dh/dp = 0.04 amp dc/ds grad s.
	float dhds = 0.04 * amp * (-3.14159265 * sin(6.2831853 * s));
	return resolved * dhds * gs;
}
// Dune-scale sand colour (docs/ideas/sand.md, "Dune-scale tone"): three of the changes a dune field shows from afar.
// Rubefaction: iron-oxide coats redden grains that have lain still for millennia (Walker 1979; Pye and Tsoar 2009),
// patchy over hundreds of metres and strongest on the stable sand of the interdunes. Interdune flats: the
// wind strips the fine sand and leaves a coarser, darker lag (Sharp 1963; Lancaster 1995). Slip faces: grain flows of
// fine, well-sorted sand, paler than the windward slope (Bagnold 1941). p_interdune: the interdune floor's share
// (TerrainGenerator3D.get_sand_interdune_at()), below 0 off the dune fields or unknown (only the slip faces show there).
vec3 tm_dune_tone(vec2 p_xz, float p_normal_y, float p_interdune) {
	vec3 t = vec3(1.0);
	if (p_interdune >= 0.0) {
		float thin = p_interdune;
		float age = smoothstep(0.25, 0.7, 0.65 * tm_dune_vn(p_xz / 420.0, 41u) + 0.35 * tm_dune_vn(p_xz / 130.0, 42u));
		t *= mix(vec3(1.0), vec3(1.15, 0.93, 0.78), age * (0.7 + 0.3 * thin));
		float lag = tm_dune_lag(p_xz, p_normal_y, p_interdune);
		t *= mix(vec3(1.0), vec3(0.84, 0.74, 0.62), lag);
	}
	// Slopes of about 29 to 33 degrees: the slip face at the sand's repose.
	float slip = smoothstep(0.78, 0.84, p_normal_y) * (1.0 - smoothstep(0.88, 0.93, p_normal_y));
	t *= mix(vec3(1.0), vec3(1.08, 1.07, 1.05), slip);
	return t;
}
)";
	// Soil bare of plants by the climate's dryness (WorldContracts::bare_share_for_precipitation, shared below): the soil
	// and alluvium layers' colours are a vegetated topsoil (olive); in a dry climate most of it is bare soil.
	c += R"(
global uniform sampler2D terrain_climate_map : hint_default_black, filter_linear; // TerrainDataMap3D: g precipitation m a year
global uniform vec4 terrain_climate_rect;
global uniform float sea_tide; // the sea's tide now, m over the mean level (PhysXWaterSurface3D)
global uniform vec4 weather_climate; // WeatherMap3D's season climate: x precipitation mm a year, y soil moisture, z air temperature C, w 1 when set
uniform bool tm_bare_on = true;
uniform vec4 tm_bare_soil_color : source_color = vec4(0.49, 0.40, 0.33, 1.0);
uniform vec4 tm_bare_alluvium_color : source_color = vec4(0.60, 0.55, 0.49, 1.0);
// The bare patches where the cause is cold (frost-shattered regolith), WorldContracts::climate_bare_cold_fraction_at.
uniform vec4 tm_bare_cold_color : source_color = vec4(0.47, 0.45, 0.42, 1.0);
uniform vec4 tm_cured_cover_color : source_color = vec4(0.52, 0.45, 0.30, 1.0);
// The cover between the bare patches on cold ground (July under about 11 C): no sward but a low mat of mosses, lichens
// and cushion plants (WorldContracts::tundra_cover_for_july, GLSL wc_climate_tundra; its colour WorldContracts::
// tundra_cover_color, set from the property).
uniform vec4 tm_tundra_cover_color : source_color = vec4(0.33, 0.31, 0.22, 1.0);
)";
	// The shared bare-soil rule and patches (WorldContracts::climate_bare_shader_code(): wc_climate_bare, wc_bare_patch,
	// wc_climate_cured), the same the grass fields thin their blades by; before the grass ground code, whose turf cures
	// by wc_climate_cured (it checks WC_CLIMATE_CODE).
	c += WorldContracts::climate_bare_shader_code();
	if (grass_tint_enabled) {
		c += GrassField3D::get_ground_shader_code();
	}
	const bool detail = !detail_code.is_empty() && detail_octaves > 0;
	if (detail) {
		c += detail_code;
	}
	// The engine's weather lines, the same text BaseMaterial3D writes into its own shader.
	// The engine's camera cut-out (the span between the camera and its subject, which the path tracer also skips).
	c += BaseMaterial3D::get_camera_cutout_shader_code();
	if (wetness_enabled) {
		c += BaseMaterial3D::get_wetness_shader_code();
	}
	if (snow_enabled) {
		c += BaseMaterial3D::get_snow_shader_code();
		// Whether snow_cover_at() may give this ground any cover: the same reads, without the noise that draws it. True
		// wherever the cover is above zero (it is a product with the depth read here, or a crown's load).
		c += R"(
uint tm_oct_pack(vec3 n) {
	n /= abs(n.x) + abs(n.y) + abs(n.z);
	vec2 o = n.y >= 0.0 ? n.xz : (1.0 - abs(n.zx)) * vec2(n.x >= 0.0 ? 1.0 : -1.0, n.z >= 0.0 ? 1.0 : -1.0);
	return packSnorm2x16(o);
}

vec3 tm_oct_unpack(uint p) {
	vec2 o = unpackSnorm2x16(p);
	vec3 n = vec3(o.x, 1.0 - abs(o.x) - abs(o.y), o.y);
	float t = max(-n.y, 0.0);
	n.x += n.x >= 0.0 ? -t : t;
	n.z += n.z >= 0.0 ? -t : t;
	return normalize(n);
}

bool tm_snow_here(vec3 p) {
	if (!snow_near_lies && !snow_world_lies) {
		return false;
	}
	if (snow_world_rect.z > 0.0) {
		vec2 wuv = (p.xz - snow_world_rect.xy) / snow_world_rect.zw;
		if (all(greaterThanEqual(wuv, vec2(0.0))) && all(lessThanEqual(wuv, vec2(1.0))) && snow_map_bspline(snow_world_map, wuv).r > 0.0) {
			return true;
		}
	}
	if (snow_map_rect.z > 0.0) {
		vec2 nuv = (p.xz - snow_map_rect.xy) / snow_map_rect.zw;
		if (all(greaterThanEqual(nuv, vec2(0.0))) && all(lessThanEqual(nuv, vec2(1.0)))) {
			vec4 held = textureLod(snow_catch_map, nuv, 0.0); // g a crown's load, b its closure
			return (held.g > 0.0 && held.b > 0.0) || snow_map_bspline(snow_map, nuv).r > 0.0;
		}
	}
	return false;
}
)";
	}
	if (ground_deform_enabled) {
		c += BaseMaterial3D::get_ground_deform_shader_code();
		// Whether anything pressed, dug, laid, wetted or cracked the ground here, or its sand carries real ripples: what no
		// page holds. The bed's own roughness (ground_deform.glsl runoff_rough(), up to 3 mm) is no mark: it changes no
		// colour (ground_deform_mud_d() starts at 8 mm), and its slope goes on top of the page's normal.
		c += R"(
bool tm_patch_touched(vec2 p_xz) {
	if (ground_deform_rect.z <= 0.0) {
		return false;
	}
	vec4 d = ground_deform_sample(p_xz);
	if (abs(d.r) > 0.006 || d.g > 1e-5 || abs(d.b - 1.0) > 0.01 || abs(d.a - 1.0) > 0.01) {
		return true;
	}
	vec4 cs = ground_crack_state(p_xz);
	return (cs.x > 0.0 && cs.y > 0.0) || ground_deposit_state(p_xz).x > 0.0 || ground_sand_share(p_xz) > 0.0;
}
// The field's slope alone (its depression's gradient, dx and dz), over one texel as the patch's own normal has it.
vec2 tm_patch_slope(vec2 p_xz) {
	float e = max(mix(ground_deform_rect.w, ground_deform_near_rect.w, ground_deform_near_weight(p_xz)), 1e-3);
	return vec2(ground_deform_sample(p_xz + vec2(e, 0.0)).r - ground_deform_sample(p_xz - vec2(e, 0.0)).r,
			ground_deform_sample(p_xz + vec2(0.0, e)).r - ground_deform_sample(p_xz - vec2(0.0, e)).r) / (2.0 * e);
}
)";
	}
	// What Landscape3D publishes (relief for the far relief filter and the terracettes, the stand map for trails and
	// burns), read with or without far_blend.
	c += R"(
global uniform sampler2D terrain_stand_map : hint_default_black, filter_linear; // Landscape3D: r trail wear, g fresh rooting, b burn (1 - years / 10.2, 0 never), a soil turned by a height edit
global uniform vec4 terrain_stand_rect;
global uniform vec4 terrain_cliff_relief; // Landscape3D: cliff_relief (m), grid spacing (m), grid origin (x, z); x 0 = none
global uniform vec4 terrain_bank_relief; // Landscape3D: bank_relief (m) in x (0 = none), terracette_relief (share) in y
)";
	// The plant cover seen from afar (vegetation publishes it; rect width 0 = none: the ground stays as it is) and the
	// rock field's maps. Declared with or without far_blend: the frost sorting and contact rings read them near too.
	{
		c += R"(
global uniform sampler2D terrain_cover_map : hint_default_black, filter_linear; // rgb sRGB cover colour, a cover share
global uniform vec4 terrain_cover_rect;
global uniform sampler2D rock_contact_map : hint_default_black, filter_linear; // RockField3D: r damp ring, g banked fines
global uniform sampler2D rock_far_cover_map : hint_default_black, filter_linear; // RockField3D far tier: rgb stone colour, a cover
global uniform sampler2D rock_far_reach_map : hint_default_black, filter_linear; // RockField3D: rg the fade's start and end, 8 m a step (2040 m at 1)
global uniform sampler2D terrain_frost_map : hint_default_black, filter_linear; // RockField3D frost_sorting: r gate, g stone share, b dome
global uniform vec4 terrain_frost_rect; // its origin (x, z) and size (m); size 0 = none
global uniform vec4 rock_far_cover_rect;
global uniform vec4 rock_contact_rect;
uniform float tm_far_start = 300.0;
uniform float tm_far_fade = 150.0;
)";
		if (far_blend_enabled && far_start_from_vegetation) {
			// Where a streaming VegetationField3D's placed plants end (0: none streams).
			c += "global uniform float vegetation_near_radius;\n";
		}
	}
	if (canopy_far_enabled) {
		// The canopy map (VegetationField3D; contract in docs/ideas/far-ring-occlusion-streaming.md, "Canopy map").
		c += R"(
global uniform sampler2D terrain_canopy_map : hint_default_black, filter_linear; // r closure, g top over ground / 64 m, b conifer share, a leaves on
global uniform sampler2D terrain_canopy_color : hint_default_black, filter_linear; // rgb sRGB crowns from above, a closure
global uniform vec4 terrain_canopy_rect; // x, z, width, depth (m); width 0: no map
uniform float tm_canopy_start = 5000.0;
uniform float tm_canopy_fade = 1000.0;
uniform float tm_canopy_shade = 0.8;
uniform float tm_canopy_specular = 0.42;
)";
		if (canopy_start_from_trees) {
			// Where the vegetation's trees end (VegetationField3D.get_tree_reach; 0: none published).
			c += "global uniform float vegetation_tree_reach;\n";
		}
	}
	// Landscape3D's cliff relief share round the camera (its face weight): no soil on a shelf between walls.
	c += "global uniform sampler2D terrain_cliff_map : hint_default_black, filter_linear;\nglobal uniform vec4 terrain_cliff_rect; // origin (x, z), size (m); size 0 = none\n";
	c += "global uniform sampler2D terrain_cliff_foot_map : hint_default_black, filter_linear; // the foot's height under each wall texel (Landscape3D), over terrain_cliff_rect\n";
	c += "uniform float tm_varnish = 1.0; // desert varnish on dry-climate faces (wc_varnish), 0 off\n";
	// The shared cliff varnish (WorldContracts::cliff_varnish_shader_code: the kit's wall pieces read the same).
	c += WorldContracts::cliff_varnish_shader_code();
	if (sky_occlusion_enabled) {
		// The ground's sky occlusion (TerrainGenerator3D.sky_occlusion; rect width 0 = none).
		c += R"(
global uniform sampler2DArray terrain_sky_map : filter_linear; // the seen sky's nine harmonics, 4 + 4 + 1
global uniform vec4 terrain_sky_rect;
global uniform vec4 terrain_sky_full; // the whole sky's
global uniform vec4 terrain_sky_full2;
global uniform float terrain_sky_full3;
global uniform float terrain_sky_below; // the mean light the sky's lower half holds
global uniform sampler2D terrain_ground_albedo : hint_default_black, filter_linear; // the level ground's albedo over terrain_sky_rect, 0 not known yet
// On a large world the whole-world grid above is coarse, and a window of fine nodes follows the camera, its tiles
// stored by index modulo the window (toroidal, so the texture repeats): rect = window x, z, size; grid = the
// nodes' origin x, z, spacing and the texture's side in texels.
global uniform sampler2DArray terrain_sky_near_map : filter_linear, repeat_enable;
global uniform vec4 terrain_sky_near_rect;
global uniform vec4 terrain_sky_near_grid;
uniform float tm_sky_occlusion = 1.0;
// Far sun shadows (TerrainGenerator3D.sun_shadows; size zero = none): the ground's horizon tangent toward the sun on a
// grid turned to the sun's azimuth, frame (to the sun x, z, s0, t0), size (span s, span t, on).
global uniform sampler2D terrain_sun_horizon_map : filter_linear, repeat_disable;
global uniform vec4 terrain_sun_horizon_frame;
global uniform vec4 terrain_sun_horizon_size;
global uniform sampler2D terrain_sun_near_map : filter_linear, repeat_disable;
global uniform vec4 terrain_sun_near_frame;
global uniform vec4 terrain_sun_near_size;
uniform float tm_far_shadow_start = 150.0;

// Irradiance on n from nine harmonics (Ramamoorthi and Hanrahan 2001), the basis of TerrainSky::sh_basis.
float tm_sky_irradiance(vec4 a, vec4 b, float c, vec3 n) {
	return 3.141593 * 0.282095 * a.x
			+ 2.094395 * 0.488603 * (a.y * n.y + a.z * n.z + a.w * n.x)
			+ 0.785398 * (1.092548 * (b.x * n.x * n.y + b.y * n.y * n.z + b.w * n.x * n.z)
					+ 0.315392 * b.z * (3.0 * n.z * n.z - 1.0) + 0.546274 * c * (n.x * n.x - n.y * n.y));
}
)";
	}
	c += R"(
uniform bool tm_geology = true;
uniform bool tm_dune_tone_on = true;
uniform bool tm_granule_on = true;
uniform float tm_sea_level = 0.0;
uniform float tm_beach_height = 2.5;
uniform float tm_rock_cos = 0.766;
uniform float tm_cliff_cos = 0.643;
uniform float tm_rock_detail_scale = 1.0;
uniform float tm_scree_blocks_distance = 0.0;
uniform float tm_alluvium_area = 5.5;
uniform float tm_blend_depth = 0.2;
uniform int tm_detail_octaves = 4;
uniform float tm_wetness = 1.0;
uniform float tm_face_weathering = 1.0; // rock faces weathered by aspect: lichen, moss, seep streaks (0 off)
uniform float tm_latitude = 46.0; // degrees, north positive: which aspects are shaded
uniform float tm_snow = 1.0;
uniform float tm_snow_max_slope = 60.0;

// The grains past where RockField3D's ground detail stops drawing them (set_ground_cover): each class's cover of the
// shore in two maps round the camera, drawn as the grains' aggregate look (Meng et al. 2015): single grains while a
// pixel resolves them, their mean colour once it does not, so the real stones hand over without a line.
uniform bool tm_gc_on = false;
uniform sampler2D tm_gc_near : filter_linear, repeat_disable;
uniform sampler2D tm_gc_far : filter_linear, repeat_disable;
uniform vec4 tm_gc_near_rect = vec4(0.0, 0.0, 1.0, 1.0); // origin x, z and size, m
uniform vec4 tm_gc_far_rect = vec4(0.0, 0.0, 1.0, 1.0);
uniform vec3 tm_gc_reach = vec3(0.0); // where each class's real stones stop (pebbles, gravel, fine), m
uniform vec3 tm_gc_band = vec3(1.0); // the band they hand over in (the class's cell size), m
uniform vec3 tm_gc_size = vec3(0.05, 0.03, 0.015); // each class's mean size, m
uniform vec3 tm_gc_colors[8]; // the rock types' mean albedo (linear)

vec3 tm_gc_hash3(vec2 c) {
	// Hash without sine (Hoskins).
	vec3 p3 = fract(vec3(c.xyx) * vec3(0.1031, 0.1030, 0.0973));
	p3 += dot(p3, p3.yzx + 33.33);
	return fract((p3.xxy + p3.yzz) * p3.zyx);
}

float tm_gc_noise(vec2 p) {
	vec2 i = floor(p);
	vec2 f = fract(p);
	f = f * f * (3.0 - 2.0 * f);
	return mix(mix(tm_gc_hash3(i).x, tm_gc_hash3(i + vec2(1.0, 0.0)).x, f.x), mix(tm_gc_hash3(i + vec2(0.0, 1.0)).x, tm_gc_hash3(i + vec2(1.0, 1.0)).x, f.x), f.y);
}

// The rock type's colour at uv in a cover map: the type is a category (alpha's top bits), so it is never filtered
// as a number; the four texels round uv each give their type's colour, weighted bilinearly and by their cover (a
// texel with no stones has no say). Read from the nearest texel alone, the type switched colour along the 8 m texels'
// edges: stepped blocks lighter and darker over the open ground. Manual bilinear filtering of an index map, as
// index-map terrains blend their material ids (Terrain3D's shader design: four control-map reads, weighted by hand).
vec3 tm_gc_type_color(sampler2D m, vec2 uv) {
	ivec2 sz = textureSize(m, 0);
	vec2 t = clamp(uv, 0.0, 1.0) * vec2(sz) - 0.5;
	vec2 b = floor(t);
	vec2 f = t - b;
	vec3 c = vec3(0.0);
	float w = 0.0;
	for (int j = 0; j < 2; j++) {
		for (int i = 0; i < 2; i++) {
			ivec2 q = clamp(ivec2(b) + ivec2(i, j), ivec2(0), sz - 1);
			vec4 s = texelFetch(m, q, 0);
			float wb = (i == 0 ? 1.0 - f.x : f.x) * (j == 0 ? 1.0 - f.y : f.y) * (s.r + s.g + s.b + 1e-3);
			c += tm_gc_colors[clamp(int(s.a * 255.0 + 0.5) / 32, 0, 7)] * wb;
			w += wb;
		}
	}
	return c / max(w, 1e-6);
}

// The cover (rgb: pebbles, gravel, fine, as area fractions) and the stones' colour at xz: the near map, faded into the
// far one over its outer eighth.
vec3 tm_gc_cover(vec2 xz, out vec3 stone) {
	vec2 un = (xz - tm_gc_near_rect.xy) / tm_gc_near_rect.zw;
	vec2 uf = (xz - tm_gc_far_rect.xy) / tm_gc_far_rect.zw;
	vec2 en = min(un, 1.0 - un);
	float wn = smoothstep(0.0, 0.125, min(en.x, en.y));
	vec2 ef = min(uf, 1.0 - uf);
	float wf = smoothstep(0.0, 0.03, min(ef.x, ef.y));
	vec3 c = texture(tm_gc_far, uf).rgb * wf;
	stone = wn < 1.0 ? tm_gc_type_color(tm_gc_far, uf) : vec3(0.0);
	if (wn > 0.0) {
		c = mix(c, texture(tm_gc_near, un).rgb, wn);
		stone = mix(stone, tm_gc_type_color(tm_gc_near, un), wn);
	}
	return c * 0.5;
}

// One class's grains at p (a cell 1.25 grains wide holds at most one, a share of cells filled for the cover):
// whether p is on one, its tone and its dome's normal (world). fp: the pixel's footprint.
float tm_gc_grain(vec2 p_world, float s, float cover, out float tone, out vec3 gn) {
	// Each class on its own lattice, turned off the world's axes (an axis-aligned lattice of near-regular grains beat
	// against the pixel grid in stripes from above).
	float ang = fract(s * 137.508) * 6.2831853;
	mat2 rot = mat2(vec2(cos(ang), sin(ang)), vec2(-sin(ang), cos(ang)));
	vec2 p = rot * p_world;
	float g = 1.25 * s;
	vec2 cell = floor(p / g);
	vec3 h = tm_gc_hash3(cell + 0.5 * s);
	tone = 0.7 + 0.5 * h.z;
	gn = vec3(0.0, 1.0, 0.0);
	if (h.x >= cover * 1.99) {
		return 0.0;
	}
	float r = 0.5 * s * (0.75 + 0.5 * fract(h.y * 7.13));
	vec2 o = (cell + 0.5 + (h.xy - 0.5) * 0.35) * g;
	vec2 d = (p - o) / r;
	float q = dot(d, d);
	if (q >= 1.0) {
		return 0.0;
	}
	float z = sqrt(1.0 - q);
	vec2 dw = transpose(rot) * d;
	gn = normalize(vec3(dw.x, z * 1.2, dw.y));
	tone *= 0.55 + 0.45 * z; // darker toward its foot (the grains round it and the bed)
	return 1.0;
}
)";
	// The most the layers' relief moves the ground (vertex()'s DISPLACEMENT), so the engine fades it out and stops
	// tessellating where it is under a pixel (rendering/pathtracing/displacement_fade_start_pixels).
	c += "uniform float displacement_max = 0.0;\n";
	for (int i = 0; i < LAYER_MAX; i++) {
		const Ref<TerrainMaterialLayer> &l = layers[i];
		c += vformat("uniform vec4 tm_%s_color : source_color = vec4(1.0);\n", LAYER_NAMES[i]);
		c += vformat("uniform float tm_%s_roughness = 0.9;\nuniform float tm_%s_normal = 1.0;\nuniform float tm_%s_scale = 0.25;\nuniform float tm_%s_porosity = 0.7;\n", LAYER_NAMES[i], LAYER_NAMES[i], LAYER_NAMES[i], LAYER_NAMES[i]);
		// The scan's relief in metres over its height map's range, and the map's value at the undisplaced surface.
		c += vformat("uniform vec2 tm_%s_disp = vec2(0.0, 0.5);\n", LAYER_NAMES[i]);
		if (l.is_valid() && l->get_albedo_texture().is_valid()) {
			c += vformat("uniform sampler2D tm_%s_albedo_tex : source_color, filter_linear_mipmap_anisotropic, repeat_enable;\n", LAYER_NAMES[i]);
			c += vformat("uniform vec3 tm_%s_albedo_mean = vec3(1.0);\n", LAYER_NAMES[i]);
		}
		if (l.is_valid() && l->get_normal_texture().is_valid()) {
			c += vformat("uniform sampler2D tm_%s_normal_tex : hint_normal, filter_linear_mipmap_anisotropic, repeat_enable;\n", LAYER_NAMES[i]);
		}
		if (l.is_valid() && l->get_roughness_texture().is_valid()) {
			c += vformat("uniform sampler2D tm_%s_roughness_tex : hint_default_white, filter_linear_mipmap_anisotropic, repeat_enable;\n", LAYER_NAMES[i]);
			c += vformat("uniform float tm_%s_roughness_mean = 1.0;\n", LAYER_NAMES[i]);
		}
		if (l.is_valid() && l->get_height_texture().is_valid()) {
			c += vformat("uniform sampler2D tm_%s_height_tex : hint_default_black, filter_linear_mipmap, repeat_enable;\n", LAYER_NAMES[i]);
		}
	}
	if (marking_texture.is_valid()) {
		c += "uniform sampler2D tm_mk_map : filter_linear, repeat_disable;\nuniform vec4 tm_mk_rect = vec4(0.0, 0.0, 1.0, 1.0);\nuniform vec4 tm_mk_paint[16];\n";
	}
	// The surface class map (docs/ideas/survey-terrain.md, item 1): the targets' index map, with mips by the most common
	// target (_rebuild_class_targets), the surface slots its table uses, and the tint map.
	const int sf_used = _used_surfaces();
	if (class_targets.is_valid()) {
		c += "uniform sampler2D tm_sc_map : filter_nearest_mipmap, repeat_disable;\nuniform vec4 tm_sc_rect = vec4(0.0, 0.0, 1.0, 1.0);\n";
		for (int i = 0; i < SURFACE_MAX; i++) {
			if (!(sf_used & (1 << i))) {
				continue;
			}
			const Ref<TerrainMaterialLayer> &l = surfaces[i];
			const String n = String("sf_") + SURFACE_NAMES[i];
			c += vformat("uniform vec4 tm_%s_color : source_color = vec4(1.0);\nuniform float tm_%s_roughness = 0.9;\nuniform float tm_%s_normal = 1.0;\nuniform float tm_%s_scale = 0.25;\nuniform float tm_%s_porosity = 0.1;\nuniform vec2 tm_%s_disp = vec2(0.0, 0.5);\n", n, n, n, n, n, n);
			if (l.is_valid() && l->get_albedo_texture().is_valid()) {
				c += vformat("uniform sampler2D tm_%s_albedo_tex : source_color, filter_linear_mipmap_anisotropic, repeat_enable;\nuniform vec3 tm_%s_albedo_mean = vec3(1.0);\n", n, n);
			}
			if (l.is_valid() && l->get_normal_texture().is_valid()) {
				c += vformat("uniform sampler2D tm_%s_normal_tex : hint_normal, filter_linear_mipmap_anisotropic, repeat_enable;\n", n);
			}
			if (l.is_valid() && l->get_roughness_texture().is_valid()) {
				c += vformat("uniform sampler2D tm_%s_roughness_tex : hint_default_white, filter_linear_mipmap_anisotropic, repeat_enable;\nuniform float tm_%s_roughness_mean = 1.0;\n", n, n);
			}
			if (l.is_valid() && l->get_height_texture().is_valid()) {
				c += vformat("uniform sampler2D tm_%s_height_tex : hint_default_black, filter_linear_mipmap, repeat_enable;\n", n);
			}
		}
	}
	if (surface_tint_texture.is_valid()) {
		c += "uniform sampler2D tm_st_map : source_color, filter_linear_mipmap, repeat_disable;\nuniform vec4 tm_st_rect = vec4(0.0, 0.0, 1.0, 1.0);\n";
		for (int i = 0; i < TARGET_MAX; i++) {
			if (i >= TARGET_ASPHALT && !(sf_used & (1 << (i - TARGET_ASPHALT)))) {
				continue;
			}
			c += vformat("uniform vec3 tm_%s_tint_mean = vec3(0.2);\n", i < LAYER_MAX ? String(LAYER_NAMES[i]) : String("sf_") + SURFACE_NAMES[i - TARGET_ASPHALT]);
		}
	}
	for (int i = 0; i < OVERLAY_MAX; i++) {
		const Ref<TerrainMaterialLayer> &l = overlays[i];
		if (l.is_null()) {
			continue;
		}
		const String n = String("ov_") + OVERLAY_NAMES[i];
		c += vformat("uniform float tm_%s_normal = 1.0;\nuniform float tm_%s_scale = 0.25;\nuniform vec2 tm_%s_disp = vec2(0.0, 0.5);\n", n, n, n);
		if (l->get_albedo_texture().is_valid()) {
			c += vformat("uniform sampler2D tm_%s_albedo_tex : source_color, filter_linear_mipmap_anisotropic, repeat_enable;\nuniform vec3 tm_%s_albedo_mean = vec3(1.0);\n", n, n);
		}
		if (l->get_normal_texture().is_valid()) {
			c += vformat("uniform sampler2D tm_%s_normal_tex : hint_normal, filter_linear_mipmap_anisotropic, repeat_enable;\n", n);
		}
		if (l->get_roughness_texture().is_valid()) {
			c += vformat("uniform sampler2D tm_%s_roughness_tex : hint_default_white, filter_linear_mipmap_anisotropic, repeat_enable;\nuniform float tm_%s_roughness_mean = 1.0;\n", n, n);
		}
		if (l->get_height_texture().is_valid()) {
			c += vformat("uniform sampler2D tm_%s_height_tex : hint_default_black, filter_linear_mipmap, repeat_enable;\n", n);
		}
	}
	// World-space texturing: plain XZ on gentle ground; on faces past about 35 degrees, multi-planar: planes tilted 50
	// and 90 degrees (130 and 180 under overhangs) in eight aspects 45 degrees apart, the two tilts and two aspects
	// round the normal blended (up to four, mostly one or two). Biplanar's axis planes (Quilez 2020) stretched a scan
	// by 1 / cos of the angle between the face and its plane, up to 1.4 on a 45 degree slope and 1.7 at a diagonal
	// aspect, and blended two stretched copies into smears down the fall line; here a face is never more than about 20
	// degrees off a plane at full weight (about 1.06), 1.3 at worst between 35 and 50 degrees. Planes are fixed, so the
	// coordinates do not swirl with the normal; each carries its tangent, bitangent and normal for normal maps and
	// footprints.
	c += R"(
uniform bool tm_face_multiplanar = true;

struct TmProj {
	vec2 uv0;
	vec2 uv1;
	vec2 uv2;
	vec2 uv3;
	vec3 t0;
	vec3 t1;
	vec3 t2;
	vec3 t3;
	vec3 b0;
	vec3 b1;
	vec3 b2;
	vec3 b3;
	vec3 d0;
	vec3 d1;
	vec3 d2;
	vec3 d3;
	float w0;
	float w1;
	float w2;
	float w3;
};

// One plane: tilt (radians from the vertical normal) toward aspect index k (k * 45 degrees from +X toward +Z).
void tm_plane(vec3 p, float tilt, int k, float scale, out vec2 uv, out vec3 t, out vec3 b, out vec3 d) {
	float st = sin(tilt);
	float ct = cos(tilt);
	if (abs(st) < 1e-3) {
		// The top plane (and the bottom one under an overhang): plain XZ, as gentle ground, so there is no seam.
		t = vec3(1.0, 0.0, 0.0);
		b = vec3(0.0, 0.0, ct > 0.0 ? 1.0 : -1.0);
		d = vec3(0.0, ct > 0.0 ? 1.0 : -1.0, 0.0);
	} else {
		float a = float(k) * 0.78539816;
		vec2 h = vec2(cos(a), sin(a));
		d = vec3(st * h.x, ct, st * h.y);
		t = vec3(-h.y, 0.0, h.x);
		b = cross(t, d);
	}
	uv = vec2(dot(p, t), dot(p, b)) * scale;
}

// A second uniform number, independent of xi, for a choice whose result multiplies another chosen read: the expected
// product of two one-tap estimates is the product of their filtered values only when their random numbers are
// independent (Pharr et al. 2024, sec. 4); a number derived from xi by a shift (a Cranley-Patterson rotation) makes the
// two choices functions of each other and the product converges to something else. A PCG hash of xi's bits
// (Jarzynski and Olano, JCGT 9(3) 2020). Negative stays negative (no stochastic filtering).
float tm_xi_stream(float xi) {
	if (xi < 0.0) {
		return -1.0;
	}
	uint v = floatBitsToUint(xi) ^ 0xbb67ae85u;
	v = v * 747796405u + 2891336453u;
	v = ((v >> ((v >> 28u) + 4u)) ^ v) * 277803737u;
	v = (v >> 22u) ^ v;
	return float(v >> 8u) * (1.0 / 16777216.0);
}

// Stochastic texture filtering's choice among up to four weights (Pharr et al. 2024, eq. 5): the one chosen with
// probability equal to its weight takes their whole sum, the others none, and xi is rescaled into [0, 1) inside the
// chosen interval for the next choice (eq. 6). A negative xi leaves the weights as they are.
vec4 tm_pick4(vec4 w, inout float xi) {
	if (xi < 0.0) {
		return w;
	}
	float s = w.x + w.y + w.z + w.w;
	float u = xi * s;
	float c = 0.0;
	int last = 0;
	for (int k = 0; k < 4; k++) {
		if (w[k] > 0.0) {
			last = k;
		}
	}
	for (int k = 0; k < 4; k++) {
		if (w[k] > 0.0 && (u < c + w[k] || k == last)) {
			xi = clamp((u - c) / w[k], 0.0, 0.99999994);
			vec4 r = vec4(0.0);
			r[k] = s;
			return r;
		}
		c += w[k];
	}
	return w;
}

TmProj tm_projection(vec3 p, vec3 n, float scale, bool cliff) {
	TmProj r;
	r.uv0 = p.xz * scale;
	r.t0 = vec3(1.0, 0.0, 0.0);
	r.b0 = vec3(0.0, 0.0, 1.0);
	r.d0 = vec3(0.0, 1.0, 0.0);
	r.uv1 = r.uv0;
	r.uv2 = r.uv0;
	r.uv3 = r.uv0;
	r.t1 = r.t0;
	r.t2 = r.t0;
	r.t3 = r.t0;
	r.b1 = r.b0;
	r.b2 = r.b0;
	r.b3 = r.b0;
	r.d1 = r.d0;
	r.d2 = r.d0;
	r.d3 = r.d0;
	r.w0 = 1.0;
	r.w1 = 0.0;
	r.w2 = 0.0;
	r.w3 = 0.0;
	if (!cliff) {
		return r;
	}
	if (!tm_face_multiplanar) {
		// Biplanar (the before frame of TerrainMaterial3D.face_multiplanar): the normal's two dominant axis planes.
		vec3 a = abs(n);
		int ma = (a.x > a.y && a.x > a.z) ? 0 : ((a.y > a.z) ? 1 : 2);
		int mi = (a.x < a.y && a.x < a.z) ? 0 : ((a.y < a.z) ? 1 : 2);
		int me = 3 - mi - ma;
		vec3 e[3] = vec3[3](vec3(1.0, 0.0, 0.0), vec3(0.0, 1.0, 0.0), vec3(0.0, 0.0, 1.0));
		r.t0 = e[(ma + 1) % 3];
		r.b0 = e[(ma + 2) % 3];
		r.d0 = e[ma];
		r.t1 = e[(me + 1) % 3];
		r.b1 = e[(me + 2) % 3];
		r.d1 = e[me];
		r.uv0 = vec2(dot(p, r.t0), dot(p, r.b0)) * scale;
		r.uv1 = vec2(dot(p, r.t1), dot(p, r.b1)) * scale;
		vec2 w = vec2(a[ma], a[me]);
		w = clamp((w - 0.5773) / (1.0 - 0.5773), 0.0, 1.0);
		w = w * w * w * w;
		float sw = w.x + w.y;
		r.w0 = sw > 1e-12 ? w.x / sw : 1.0;
		r.w1 = sw > 1e-12 ? w.y / sw : 0.0;
		return r;
	}
	// The normal's tilt from the vertical and its aspect.
	float s = acos(clamp(n.y, -1.0, 1.0)) * 57.29578;
	float lo, hi, wu;
	if (s < 50.0) {
		// Top until 35 degrees (where faces start; the gentle ground's plain XZ), the 50 degree plane by 50.
		lo = 0.0;
		hi = 50.0;
		wu = smoothstep(35.0, 50.0, s);
	} else if (s < 90.0) {
		lo = 50.0;
		hi = 90.0;
		wu = smoothstep(60.0, 80.0, s);
	} else if (s < 130.0) {
		lo = 90.0;
		hi = 130.0;
		wu = smoothstep(100.0, 120.0, s);
	} else {
		lo = 130.0;
		hi = 180.0;
		wu = smoothstep(145.0, 165.0, s);
	}
	float as = atan(n.z, n.x) / 0.78539816;
	if (length(n.xz) < 1e-4) {
		as = 0.0;
	}
	float af = floor(as);
	float fa = as - af;
	int k0 = (int(af) % 8 + 8) % 8;
	int k1 = (k0 + 1) % 8;
	float wa = smoothstep(0.25, 0.75, fa);
	float tl = radians(lo);
	float th = radians(hi);
	// A pole (the top or bottom plane) is one plane whatever the aspect: its two aspect weights go to one sample.
	bool pole_lo = lo < 1.0;
	bool pole_hi = hi > 179.0;
	r.w0 = (1.0 - wu) * (pole_lo ? 1.0 : 1.0 - wa);
	r.w1 = pole_lo ? 0.0 : (1.0 - wu) * wa;
	r.w2 = wu * (pole_hi ? 1.0 : 1.0 - wa);
	r.w3 = pole_hi ? 0.0 : wu * wa;
	// Planes under 1% of the blend are dropped and the rest renormalised: every texture of every layer is sampled
	// once per plane kept, and the smoothstep tails left a third or fourth plane at a few tenths of a percent over
	// wide bands of a face.
	vec4 wq = vec4(r.w0, r.w1, r.w2, r.w3);
	wq *= step(0.01, wq);
	wq /= max(wq.x + wq.y + wq.z + wq.w, 1e-6);
	r.w0 = wq.x;
	r.w1 = wq.y;
	r.w2 = wq.z;
	r.w3 = wq.w;
	tm_plane(p, tl, k0, scale, r.uv0, r.t0, r.b0, r.d0);
	if (r.w1 > 0.0) {
		tm_plane(p, tl, k1, scale, r.uv1, r.t1, r.b1, r.d1);
	}
	if (r.w2 > 0.0) {
		tm_plane(p, th, k0, scale, r.uv2, r.t2, r.b2, r.d2);
	}
	if (r.w3 > 0.0) {
		tm_plane(p, th, k1, scale, r.uv3, r.t3, r.b3, r.d3);
	}
	return r;
}

// Value noise for the layers' large-scale breakup (no textures needed).
// An integer hash of the lattice point: the sin() hash loses its precision once its argument reaches the
// thousands (fine octaves a few hundred metres from the origin), and its value lattice turned into diagonal ripples.
float tm_vn_hash(vec3 p) {
	uvec3 q = uvec3(ivec3(p));
	uint h = (q.x * 1597334677u) ^ (q.y * 3812015801u) ^ (q.z * 2741598763u);
	h ^= h >> 16u;
	h *= 0x7feb352du;
	h ^= h >> 15u;
	h *= 0x846ca68bu;
	h ^= h >> 16u;
	return float(h >> 8u) * (1.0 / 16777216.0);
}
// tm_vn: computed
// The eight corners from one copy of the hash, in a kept loop: this noise is called from about a hundred places, and
// drivers inline every call, so its size is paid each time (docs/ideas/pt-code-size.md).
float tm_vn(vec3 p) {
	vec3 i = floor(p);
	vec3 f = fract(p);
	f = f * f * (3.0 - 2.0 * f);
	float r = 0.0;
	[[dont_unroll]] for (int k = 0; k < 8; k++) {
		vec3 o = vec3(ivec3(k, k >> 1, k >> 2) & ivec3(1));
		vec3 w = mix(1.0 - f, f, o);
		r += tm_vn_hash(i + o) * (w.x * w.y * w.z);
	}
	return r;
}
// tm_vn: end
// Crisp drip stripes (ink streaks and varnish run down a face as sharp-edged stripes of their own width, not as a
// blur): one stripe or none in each cell of width C along the face's horizontal u, at its own place and width
// (wmin..wmax metres), meandering a little down the fall line; the edge filtered over the pixel's footprint fp (a
// box-filtered step, Apodaca and Gritz 2000), and the cells fade to their mean cover once a pixel spans one.
// t: 0 at the stripes' top, 1 where the longest run out; each runs out at its own length and narrows toward its end.
// 0..1 cover.
float tm_drip_1d(float u, float y, float t, float fp, float seed, float C, float wmin, float wmax) {
	u += 0.3 * C * (tm_vn(vec3(u / (3.0 * C), y * 0.12, seed)) - 0.5);
	float ci = floor(u / C);
	float h1 = tm_vn_hash(vec3(ci, seed, 3.0));
	float h2 = tm_vn_hash(vec3(ci, seed, 5.0));
	float h3 = tm_vn_hash(vec3(ci, seed, 7.0));
	float h4 = tm_vn_hash(vec3(ci, seed, 11.0));
	// Thin trickles run out soon and stain less; only the broad stripes run the full length (a thin dark line ruled
	// metres down a face read as a scratch).
	float tt = t / (0.25 + 0.75 * mix(h4, h3, 0.7));
	float present = step(0.4, h1) * step(tt, 1.0);
	// Water stains swell and pinch down their run and wander a little (a stripe of one width ruled straight down read
	// as a scratch or a stretched texture).
	float w = mix(wmin, wmax, h3 * h3) * (1.0 - 0.7 * smoothstep(0.3, 1.0, tt)) * (0.6 + 0.8 * tm_vn(vec3(ci * 3.1, y / 0.9, seed + 2.0)));
	float centre = (ci + 0.15 + 0.7 * h2) * C + 0.4 * C * (tm_vn(vec3(ci * 5.7, y / 1.8, seed + 4.0)) - 0.5);
	float aa = max(max(0.5 * fp, 0.15 * w), 0.002); // half the footprint, or a stain's feathered edge
	// The stripe's share of the footprint (a pulse box-filtered exactly, Apodaca and Gritz 2000): a stripe narrower than
	// the pixel fades with its width. Each fades down its run as its water spreads and dries. Edged by smoothstep over the footprint, a 5 cm trickle drew as a half-dark line a
	// whole pixel wide down metres of face, a scratch.
	float cov = present * (0.55 + 0.45 * h3) * (1.0 - 0.7 * smoothstep(0.0, 1.0, tt)) * max(min(centre + 0.5 * w, u + aa) - max(centre - 0.5 * w, u - aa), 0.0) / (2.0 * aa);
	float mean = 0.6 * 0.5 * (wmin + wmax) / C * (1.0 - smoothstep(0.35, 1.0, t));
	return mix(cov, mean, smoothstep(0.3 * C, C, fp));
}
// On a face: u along the face's horizontal, x on faces turned toward z, z on faces turned toward x (a coordinate
// along the face's own tangent swirled with every bump of the relief), blended between.
float tm_drip(vec3 p, vec3 n, float t, float fp, float seed, float C, float wmin, float wmax) {
	float k = smoothstep(0.35, 0.65, abs(n.x) / (abs(n.x) + abs(n.z) + 1e-5));
	float a = k < 1.0 ? tm_drip_1d(p.x, p.y, t, fp, seed, C, wmin, wmax) : 0.0;
	float b = k > 0.0 ? tm_drip_1d(p.z, p.y, t, fp, seed + 17.0, C, wmin, wmax) : 0.0;
	return mix(a, b, k);
}
// Crustose lichen colonies (Desbenoit, Galin and Akkouche 2004, "Simulating and modeling lichen growth": thalli grow
// out from a centre by aggregation, so the margin is fractal and lobed, never a regular polygon; neighbours meet and
// fuse; the old centre weathers paler or dies back while the young rim is darker and denser, edged by the black
// prothallus). Here a cellular field (Worley 1996) of thalli, one or none per S cell in a colony, each a disc of its
// own size whose margin is pushed in and out by two octaves of noise in the plane (lobes 10 to 30 cm and 3 to 8 cm,
// so no two share an outline), fused with their neighbours by a smooth minimum (Quilez's smin) instead of overlapping
// as decals; the edge filtered over the footprint. Colonies: the chance of a thallus in a cell follows a 2.5 m noise
// at the cell's centre (w3: the coordinate out of the plane), more where shift is higher (shaded faces).
// x: cover 0..1, y: whether the nearest thallus is the yellow-green kind (yellow_bias its share), z: the young rim
// band just inside the margin (0..1), w: tone (each thallus its own, the centre paler).
float tm_ros_dens(vec2 c, float w3, float shift) {
	// Colonies with edges of their own (a soft threshold scattered single thalli evenly over the whole face): dense
	// inside, where thalli crowd and fuse, bare rock between.
	return 0.97 * smoothstep(0.5 - shift, 0.58 - shift, 0.7 * tm_vn(vec3(c * 0.22, w3 * 0.22) + 13.0) + 0.3 * tm_vn(vec3(c * 0.8, w3 * 0.8) + 19.0));
}
vec4 tm_rosettes(vec2 q, float w3, float shift, float yellow_bias, float fp) {
	// One thallus a cell at most, cells of 15 cm: inside a colony thalli of 5 to 11 cm crowd until they touch and fuse into
	// a mosaic with gaps (Armstrong 2011, crustose colonies). Cells of 0.4 m with mostly 3 to 6 cm thalli scattered
	// lone round dots evenly 40 cm apart, which read as a regular pattern of white spots across a face.
	const float S = 0.15;
	vec2 g = q / S;
	vec2 i = floor(g);
	float aa = max(fp, 0.002);
	// The margin's lobes, in metres: shared by every thallus (where two meet they fuse along it).
	float close = 1.0 - smoothstep(0.03, 0.12, fp);
	float lobe = (tm_vn(vec3(q * 7.0, w3 * 7.0) + 5.0) - 0.5) * 0.16 + (tm_vn(vec3(q * 22.0, w3 * 22.0) + 9.0) - 0.5) * 0.06 * close;
	float e = 1e3; // signed distance to the fused margin, metres (negative inside)
	float best = 1e3;
	float yel = 0.0;
	float tone = 1.0;
	float rel = 1.0;
	for (int j = -1; j <= 1; j++) {
		for (int k = -1; k <= 1; k++) {
			vec2 c = i + vec2(float(j), float(k));
			float h0 = tm_vn_hash(vec3(c, 91.0));
			if (h0 < tm_ros_dens((c + 0.5) * S, w3, shift)) {
				float h1 = tm_vn_hash(vec3(c, 93.0));
				float h2 = tm_vn_hash(vec3(c, 95.0));
				float h3 = tm_vn_hash(vec3(c, 97.0));
				vec2 d = (g - (c + 0.15 + 0.7 * vec2(h1, h2))) * S;
				// Radii 5 to 11 cm, touching their neighbours in 15 cm cells (thalli of every age; diameter grows about linearly with age, a fraction of a
				// millimetre a year, so even centuries-old thalli of map lichen stay within 10 to 30 cm across; Innes 1985,
				// "Lichenometry"). Up to 0.6 m they read as flat painted discs across a face.
				float rad = 0.05 + 0.06 * h3;
				float ei = length(d) - rad + lobe * min(rad * 2.5, 1.0);
				// Fuse (smooth minimum over 4 cm).
				float hk = clamp(0.5 + 0.5 * (e - ei) / 0.04, 0.0, 1.0);
				e = mix(e, ei, hk) - 0.04 * hk * (1.0 - hk);
				if (ei < best) {
					best = ei;
					yel = step(1.0 - yellow_bias, fract(h0 * 17.3 + h3)) * step(0.35, h3);
					tone = 0.82 + 0.3 * fract(h1 * 31.7 + h2);
					rel = clamp(length(d) / max(rad, 1e-3), 0.0, 1.0);
				}
			}
		}
	}
	float cov = 1.0 - smoothstep(-aa, aa, e);
	// The young rim: a band 1 to 4 cm inside the margin (a pixel's width further off, then faded with distance).
	float band = (1.0 - smoothstep(0.0, max(0.03, 1.5 * aa), -e)) * cov * (1.0 - smoothstep(0.05, 0.2, fp));
	// The old centre paler and thinner.
	tone *= 1.0 + 0.18 * (1.0 - smoothstep(0.0, 0.7, rel));
	vec4 r = vec4(cov, yel, band, tone);
	// Past the cell's size the thalli average out to their mean cover.
	float far = smoothstep(0.15, 0.6, fp / S);
	return far > 0.0 ? mix(r, vec4(0.55 * tm_ros_dens(q, w3, shift), yellow_bias * 0.6, 0.0, 1.0), far) : r; // a colony's crowded cover
}

// Sand glitter (docs/ideas/terrain-material.md, "Sand glitter"): a few of the quartz grains (clean cleavage and
// crystal faces, mica flakes) are near-mirror facets that flash where they reflect the sun, the glitter Journey's
// sand drew from a random grain normal per pixel (Edwards, GDC 2013). Here physically counted: 0.5 mm grains, a quarter of
// them facets with GGX alpha 0.4 normals, so the flashes stay on their grains as the sun and camera hold still and
// thin out with distance (a pixel's facets are a smaller share of it) instead of turning to noise.
uint tm_sg_hash(ivec3 q, uint p_salt) {
	uint h = (uint(q.x) * 73856093u) ^ (uint(q.y) * 19349663u) ^ (uint(q.z) * 83492791u) ^ (p_salt * 2654435761u);
	h ^= h >> 16u;
	h *= 0x7feb352du;
	h ^= h >> 15u;
	h *= 0x846ca68bu;
	h ^= h >> 16u;
	return h;
}
vec3 tm_sg_tilt(vec3 p_n, float p_r1, float p_r2) {
	float tan2 = 0.16 * p_r1 / max(1.0 - p_r1, 1e-3);
	float ct = inversesqrt(1.0 + tan2);
	float st = sqrt(max(1.0 - ct * ct, 0.0));
	vec3 t = normalize(cross(p_n, abs(p_n.y) < 0.99 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0)));
	vec3 b = cross(p_n, t);
	float phi = 6.2831853 * p_r2;
	return normalize(p_n * ct + (t * cos(phi) + b * sin(phi)) * st);
}
// How many of the facets in a pixel's footprint mirror the sun, as the share of a sharp coat lobe (alpha 0.011) on the
// half vector that draws them: count = facets in the footprint x the chance one's normal lies within the sun's disc of
// the half vector (GGX alpha 0.4 facets), Poisson drawn per footprint cell (the counting of Zirr and Kaplanyan 2016 /
// Deliot and Belcour 2023 with the sun as the one light). Each such facet adds its share of the pixel times the sun's
// radiance. The draw is fixed per cell, so raster and the path tracer (whose samples share the pixel's cell) show the
// same flashes, and the tracer's image converges to them instead of to per-sample speckle. Zero: no flash.
float tm_sg_coat(vec3 p_wp, vec3 p_n, vec3 p_l, vec3 p_v, float p_fp, float p_share) {
	vec3 h = normalize(p_l + p_v);
	float noh = dot(p_n, h);
	float voh = max(dot(p_v, h), 0.05);
	if (noh <= 0.0 || dot(p_n, p_l) <= 0.0) {
		return 0.0;
	}
	const float grain = 0.0005;
	float fp = max(p_fp, grain);
	// sr a facet catches the sun over: the sun's disc (0.53 degree) blurred by the facets' own curvature to some 1.6
	// degrees across. Wider (it was 3 degrees) dims every flash in proportion, below what a near-flat quartz face
	// mirroring the sun gives: they vanished at 640 wide.
	const float omega_acc = 6.0e-4;
	float dd = noh * noh * (0.16 - 1.0) + 1.0;
	float df = 0.16 / (3.14159265 * dd * dd);
	// Facets: a quarter of the grains' area (cleavage and crystal faces, several to a grain).
	float lam = 0.25 * (fp / grain) * (fp / grain) * df * noh * omega_acc / (4.0 * voh);
	float level = floor(log2(fp / grain));
	uint hh = tm_sg_hash(ivec3(floor(p_wp / (grain * exp2(level)))), uint(level) + 11u);
	float r0 = float(hh & 0xffffu) / 65536.0;
	float r1 = (float(hh >> 16u) + 0.5) / 65536.0;
	// Poisson draw without a loop (the path tracer's hit shader stays small): the CDF up to three facets below a
	// mean of 1.5, the normal approximation above it.
	float k = 0.0;
	if (lam < 1.5) {
		float e = exp(-lam);
		k = r0 > e ? 1.0 : 0.0;
		k += r0 > e * (1.0 + lam) ? 1.0 : 0.0;
		k += r0 > e * (1.0 + lam + 0.5 * lam * lam) ? 1.0 : 0.0;
	} else {
		k = max(round(lam + sqrt(lam) * sqrt(-2.0 * log(r1)) * cos(6.2831853 * r0)), 0.0);
	}
	if (k <= 0.0) {
		return 0.0;
	}
	// Pixel radiance over the coat's peak response: k facets of (grain / footprint)^2 of the pixel, each the sun's
	// irradiance spread over the facet's catch (1 / omega_acc) against D_GGX(alpha 0.011) at its peak times the coat's
	// visibility (0.25 / LoH^2).
	float loh = max(dot(p_l, h), 0.1);
	float area = (grain / fp) * (grain / fp);
	return clamp(k * area * p_share / omega_acc / (1.0 / (3.14159265 * 0.011 * 0.011) * 0.25 / (loh * loh)), 0.0, 1.0);
}

// A tangent-space normal from a projection plane as a world-space perturbation (whiteout-style: added to the
// geometric normal along the plane's two axes).
vec3 tm_perturb(vec2 nt, vec3 t, vec3 b) {
	return nt.x * t + nt.y * b;
}
// Layer textures without visible tiling: hex-tiling (Mikkelsen 2022, "Practical Real-Time Hex-Tiling", after Heitz and
// Neyret 2018). The plane is cut into a triangle grid; each vertex owns a copy of the texture at its own random offset
// and rotation, and a pixel blends the three copies of its triangle by barycentric weights sharpened so mostly one
// copy shows. Gradients are rotated with the coordinates, so the mips stay right across the seams, and normal maps
// rotate their xy back into the layer's axes.
vec2 tm_hex_hash(ivec2 v) {
	uint h = uint(v.x) * 0x8DA6B343u ^ uint(v.y) * 0xD8163841u;
	h ^= h >> 13u;
	h *= 0x5BD1E995u;
	h ^= h >> 15u;
	return vec2(float(h & 0xFFFFu), float(h >> 16u)) / 65535.0;
}
)";
	c += R"(
// The share of the soil bare at p, 0 with no climate (the shared rule, wc_climate_bare above).
float tm_climate_bare(vec3 p) {
	return tm_bare_on ? wc_climate_bare(p) : 0.0;
}
// The share of the soil's plant cover cured to straw by the dry season (wc_climate_cured above).
float tm_climate_cured(vec3 p) {
	return tm_bare_on ? wc_climate_cured(p) : 0.0;
}
// Burn scars. The stand map's burn channel b is 1 - years since the fire / 10.2 (0 never burnt). Burnt ground is char
// and ash over the soil: fresh char has an albedo of about 0.04 to 0.06 and white ash of a complete burn 0.3 or more,
// which wind and the first rains strip within months (Roy and Landmann 2005; Pereira et al. 2015, "Ash and soil
// properties after fire"). The surface darkening of a burn then fades over one to three years as the field layer
// regrows through it, in patches from surviving roots and seed, not as one even fade (Lentile et al. 2006; MODIS
// burn albedo recovery, Gatebe et al. 2014). Returns the share of the pixel still reading burnt.
float tm_burn_cover(vec3 p, float b) {
	float age = (1.0 - b) * 10.2;
	// Regrowth patches about 1.5 m and 5 m across: some ground closes over in the first season, some lies black for three.
	float n = 0.6 * tm_vn(p * 0.67 + 131.0) + 0.4 * tm_vn(p * 0.2 + 137.0);
	float left = 1.0 - smoothstep(0.4, 3.0, age + (n - 0.5) * 2.2);
	// The scar's edge breaks up over a few metres (the fire went out in tongues and unburnt islands).
	float edge = smoothstep(0.35, 0.6, b * 6.0 * (0.75 + 0.5 * tm_vn(p * 0.33 + 139.0)));
	return clamp(left * edge, 0.0, 1.0);
}
// How much of the ground at p is soil a height edit turned over (a: the stand map's a, at uv in it; ny the ground's
// upness): all of it, not in patches as boar root, thinning to scattered clods at its edge, none past a rock slope.
float tm_turned_cover(vec3 p, float a, vec2 uv, float ny) {
	if (a <= 0.0) {
		return 0.0;
	}
	vec2 e = min(uv, 1.0 - uv);
	float n = tm_vn(p * 1.3 + 23.0) * 0.5 + tm_vn(p * 4.1 + 3.0) * 0.5;
	return smoothstep(0.4, 0.6, a + (n - 0.5) * 0.8 * (1.0 - a)) * smoothstep(0.3, 0.45, ny) * smoothstep(0.0, 0.06, min(e.x, e.y));
}
// Freshly turned humus, moist: the middle of its clods' light and dark.
const vec3 TM_HUMUS = vec3(0.086, 0.066, 0.047);
// The burnt ground's colour: char, with grey-white ash in drifts in the first months. Ash is burnt vegetation's: none
// where an edit turned the soil (p_turned; a charge leaves soot).
vec3 tm_burn_tint(vec3 p, float b, float p_turned) {
	float age = (1.0 - b) * 10.2;
	float ash = (1.0 - smoothstep(0.05, 0.4, age)) * smoothstep(0.45, 0.7, tm_vn(p * 0.9 + 149.0)) * (1.0 - smoothstep(0.0, 0.3, p_turned));
	vec3 char_col = vec3(0.052, 0.047, 0.042) * (0.8 + 0.4 * tm_vn(p * 3.1 + 151.0));
	return mix(char_col, vec3(0.32, 0.31, 0.29), ash);
}
// The cured cover's colour at p (its mean tm_cured_cover_color): a dry sward is not one straw tone but standing straw,
// grey weathered litter (dead grass greys within a season as it weathers) and soil between the tussocks, a quarter of
// the ground or so in a semi-arid sward. Tussocks about 0.35 m, blades and gaps under them at 0.1 m, fresher and greyer
// patches over 1.4 m; each scale fades to its mean once a pixel covers it.
vec3 tm_cured_cover(vec3 p, float fp, vec3 soil) {
	float t1 = tm_vn(p * 2.8 + 71.0);
	float t2 = tm_vn(p * 9.0 + 83.0);
	float t3 = tm_vn(p * 0.7 + 97.0);
	float t4 = tm_vn(p * 0.3 + 113.0);
	// Each octave fades to its mean once a pixel spans a quarter of its size (a 0.36 m tussock by 0.14 m pixels): faded
	// at a pixel's size, as before, it aliased into smooth bands under the temporal filter from 30 m on.
	float n1 = 1.0 - smoothstep(0.04, 0.14, fp);
	float n2 = 1.0 - smoothstep(0.012, 0.045, fp);
	float n3 = 1.0 - smoothstep(0.15, 0.5, fp);
	vec3 straw = tm_cured_cover_color.rgb * vec3(1.16, 1.14, 1.04);
	vec3 litter = tm_cured_cover_color.rgb * vec3(0.8, 0.88, 1.08);
	vec3 c = mix(straw, litter, clamp(0.4 + (t3 - 0.5) * 1.6 * n3 + (t2 - 0.5) * 0.7 * n2, 0.0, 1.0));
	// Clumps and swales a few metres across, fuller and sparser, what a dry sward shows from afar where the tussocks
	// have faded to their mean (one flat colour there read as paint).
	c *= 0.72 + 0.56 * t4;
	// Each tussock lit on top and shaded at its base (the clump's own self-shadow, the grain of a bunchgrass sward from
	// a few metres), the bare ground between them showing through: at 0.28 the cover read as flat mustard blobs.
	float tuft = 1.0 - smoothstep(0.36, 0.66, t1);
	c *= mix(0.96, 0.62 + 0.68 * tuft, n1) * mix(1.0, 0.75 + 0.5 * t2, n2);
	float gap = mix(0.32 + 0.4 * (0.5 - t4), smoothstep(0.48, 0.6, t1 + (t2 - 0.5) * 0.3 * n2), n1);
	return mix(c, soil, gap * 0.95);
}
)";
	// Terracettes as relief: the shared step (WorldContracts::terracette_step, which Landscape3D and the plants' roots
	// read too), gated to open soil by the generator's geology.
	c += WorldContracts::terracette_shader_code();
	c += R"(
// The share of the ground at p that a height edit did not turn over (the stand map's a): what years of grazing and rain cut
// into a slope is gone from a fresh crater or spoil heap.
float tm_unturned(vec3 p) {
	if (terrain_stand_rect.z <= 0.0) {
		return 1.0;
	}
	vec2 uv = (p.xz - terrain_stand_rect.xy) / terrain_stand_rect.zw;
	if (any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0)))) {
		return 1.0;
	}
	return 1.0 - smoothstep(0.0, 0.5, textureLod(terrain_stand_map, uv, 0.0).a);
}
// At p (world, the undisplaced ground's height in y) on ground of gradient grad: x the steps' height over the ground
// (m), y the change of the slope's steepness, box-filtered over width metres along the fall line. Its share is
// terrain_bank_relief.y (Landscape3D.terracette_relief).
// The steps filtered over width as LEADR mapping filters displacement (Dupuy et al. 2013, ACM TOG 32(6), sec. 4.2):
// box filtered, the steps still drew from afar as stripes along the contours while a pixel spanned a few of them, so
// their height (and with it their slopes) is scaled by tm_terracette_eta, from 8 pixels a step down to 4; the slope
// variance no longer drawn goes into the roughness (tm_terracette_var). As the cliff beds (Paulo's pick, 3 Dec).
float tm_terracette_eta(vec2 grad, float width) {
	float d = max(0.5 * width * length(grad) / 2.0, 0.004); // half the footprint in steps, as wc_terracette_step
	return 1.0 - smoothstep(0.0625, 0.125, d);
}
vec2 tm_terracette(vec3 p, vec2 grad, float width) {
	float share = terrain_bank_relief.y;
	if (share > 0.0 && tm_geology && terrain_geology_rect.z > 0.0) {
		share *= wc_terracette_soil(terrain_geology(p));
	}
	if (share > 0.0) {
		share *= tm_unturned(p);
	}
	float eta = tm_terracette_eta(grad, width);
	return eta > 0.0 ? wc_terracette_step(p, grad, width, share * eta) : vec2(0.0);
}
// The slope variance the faded steps leave out at p: their slope at a quarter of a step's run, squared, times 1 - eta^2.
float tm_terracette_var(vec3 p, vec2 grad, float width) {
	float eta = tm_terracette_eta(grad, width);
	if (eta >= 1.0 || terrain_bank_relief.y <= 0.0) {
		return 0.0;
	}
	float share = terrain_bank_relief.y;
	if (tm_geology && terrain_geology_rect.z > 0.0) {
		share *= wc_terracette_soil(terrain_geology(p));
	}
	share *= tm_unturned(p);
	float sl = length(grad) * wc_terracette_step(p, grad, 0.25 / max(length(grad), 0.05), share).y;
	return sl * sl * (1.0 - eta * eta);
}
)";
	// Godot passes a sampler to a function only with one filter/repeat/hint setting per function, so the hex sampler
	// is written once per kind of map: albedo (source_color), normal, roughness and height.
	{
		const String hex = R"(vec4 tm_hex(sampler2D t, vec2 uv, vec2 dx, vec2 dy, bool nmap, float xi) {
	// Footprints past half a tile all take the last mips anyway; unbounded ones (a face seen edge on: the cone
	// stretches by 1 / cos up to 20 times) sent anisotropic filtering out of range, black patches over the cliffs.
	dx *= min(1.0, 0.5 / max(length(dx), 1e-8));
	dy *= min(1.0, 0.5 / max(length(dy), 1e-8));
	vec2 st = uv * 1.7320508; // triangles some two thirds of a texture tile on a side: smaller cut features apart
	vec2 sk = vec2(st.x - 0.57735027 * st.y, 1.15470054 * st.y);
	ivec2 b = ivec2(floor(sk));
	vec3 tmp = vec3(fract(sk), 0.0);
	tmp.z = 1.0 - tmp.x - tmp.y;
	float sg = step(0.0, -tmp.z);
	float s2 = 2.0 * sg - 1.0;
	vec3 w = vec3(-tmp.z * s2, sg - tmp.y * s2, sg - tmp.x * s2);
	int si = int(sg);
	ivec2 v[3] = ivec2[3](b + ivec2(si, si), b + ivec2(si, 1 - si), b + ivec2(1 - si, si));
	w = w * w * w * w;
	w /= max(w.x + w.y + w.z, 1e-6);
	// Taps under 1% of the blend are skipped and the rest renormalised (Mikkelsen, "Practical Real-Time Hex-Tiling",
	// JCGT 11(3) 2022: the sharpened weights leave one or two taps over most of the plane): 1.95 taps a sample on
	// average instead of 3, at most 2% of the weight moved to the other tiles of the same scan.
	w *= step(0.01, w);
	w /= max(w.x + w.y + w.z, 1e-6);
	if (xi >= 0.0) {
		// Stochastic texture filtering (Pharr et al. 2024, eq. 5): the one tile chosen with probability equal to its
		// weight, whose average over frames is the blend above (docs/ideas/stochastic-texture-filtering.md).
		w = xi < w.x ? vec3(1.0, 0.0, 0.0) : (xi < w.x + w.y ? vec3(0.0, 1.0, 0.0) : vec3(0.0, 0.0, 1.0));
	}
	vec4 acc = vec4(0.0);
	for (int k = 0; k < 3; k++) {
		if (w[k] <= 0.0) {
			continue;
		}
		vec2 hh = tm_hex_hash(v[k]);
		float a = hh.x * 6.2831853;
		mat2 r = mat2(vec2(cos(a), sin(a)), vec2(-sin(a), cos(a)));
		vec4 c = textureGrad(t, r * uv + hh * 17.0, r * dx, r * dy);
		if (nmap) {
			vec2 nt = transpose(r) * (c.xy * 2.0 - 1.0);
			c.xy = nt * 0.5 + 0.5;
		}
		acc += c * w[k];
	}
	return acc;
}
)";
		const char *kinds[4] = { "a", "n", "r", "h" };
		for (int k = 0; k < 4; k++) {
			c += hex.replace("vec4 tm_hex(", String("vec4 tm_hex_") + kinds[k] + "(");
		}
	}
	// A scan's detail at this point (detail_only: albedo and roughness as ratios to their means), written into sd (albedo
	// ratio), sr (roughness ratio), sdn (normal perturbation) and sh (height), for a layer (tm_<name>) or an overlay
	// (tm_ov_<name>).
	auto scan_code = [](const String &p_n, const Ref<TerrainMaterialLayer> &p_l, bool p_macro) -> String {
		String o;
		const bool a = p_l.is_valid() && p_l->get_albedo_texture().is_valid();
		const bool nn = p_l.is_valid() && p_l->get_normal_texture().is_valid();
		const bool r = p_l.is_valid() && p_l->get_roughness_texture().is_valid();
		const bool h = p_l.is_valid() && p_l->get_height_texture().is_valid();
		o += vformat("\tTmProj pr = tm_projection(p, n, tm_%s_scale, cliff);\n", p_n);
		// Under stochastic filtering one projection for the colour reads (prw), chosen with the random number, which is
		// then rescaled for the hex tile choice (prx, Pharr et al. 2024, eq. 6). The height keeps every projection and
		// tile (pra): it decides the layer blend, which is not linear in it.
		o += "\tvec4 pra = vec4(pr.w0, pr.w1, pr.w2, pr.w3);\n\tfloat prx = xi;\n\tvec4 prw = tm_pick4(pra, prx);\n";
		o += "\tsd = vec3(1.0);\n\tsr = 1.0;\n\tsdn = vec3(0.0);\n\tsh = 0.5;\n\tsm = 0.0;\n";
		if (!(a || nn || r || h)) {
			return o;
		}
		// Each projection's sample (up to four on faces, tm_projection), its footprint in the plane's coordinates for
		// the hex-tiled samples' mips.
		// $W: the projection weights the reads take (p_pr + "w" under stochastic filtering, one of them chosen; p_pr +
		// "a": all of them), $X: the random number left for the hex tiles (negative: blend them all).
		auto each = [](const String &p_pr, const String &p_body, bool p_stochastic = true) -> String {
			String r;
			const String w = p_pr + (p_stochastic ? "w" : "a");
			for (int k = 0; k < 4; k++) {
				String b = p_body.replace("$W", w).replace("$X", p_stochastic ? p_pr + "x" : String("-1.0")).replace("$K", itos(k)).replace("$P", p_pr);
				r += vformat("\tif (%s[%d] > 0.0) {\n", w, k) + b + "\t}\n";
			}
			return r;
		};
		if (a) {
			// detail_only: the scan gives the detail around the layer's colour (divided by its own mean), so any scan
			// keeps the colour the geology and the layer set.
			o += "\tsd = vec3(0.0);\n";
			o += each("pr", vformat("\t\tsd += tm_hex_a(tm_%s_albedo_tex, $P.uv$K, vec2(dot(dpx, $P.t$K), dot(dpx, $P.b$K)) * tm_%s_scale, vec2(dot(dpy, $P.t$K), dot(dpy, $P.b$K)) * tm_%s_scale, false, $X).rgb * $W[$K];\n", p_n, p_n, p_n));
			o += vformat("\tsd /= tm_%s_albedo_mean;\n", p_n);
		}
		if (r) {
			// detail_only: around the layer's roughness too (scans' roughness maps follow no common scale: some wet mud
			// at 0.5, some dry rock at 0.95), so a dry layer is not glossy because its scan's map is.
			o += "\tsr = 0.0;\n";
			o += each("pr", vformat("\t\tsr += tm_hex_r(tm_%s_roughness_tex, $P.uv$K, vec2(dot(dpx, $P.t$K), dot(dpx, $P.b$K)) * tm_%s_scale, vec2(dot(dpy, $P.t$K), dot(dpy, $P.b$K)) * tm_%s_scale, false, $X).g * $W[$K];\n", p_n, p_n, p_n));
			o += vformat("\tsr /= tm_%s_roughness_mean;\n", p_n);
		}
		if (nn) {
			o += each("pr", vformat("\t\tvec3 nk = tm_hex_n(tm_%s_normal_tex, $P.uv$K, vec2(dot(dpx, $P.t$K), dot(dpx, $P.b$K)) * tm_%s_scale, vec2(dot(dpy, $P.t$K), dot(dpy, $P.b$K)) * tm_%s_scale, true, $X).xyz * 2.0 - 1.0;\n\t\tsdn += tm_perturb(nk.xy * tm_%s_normal, $P.t$K, $P.b$K) * $W[$K];\n", p_n, p_n, p_n, p_n));
		}
		if (p_macro && (a || nn)) {
			// The same scan again at six times its size (UE's landscape "macro variation", Far Cry 5's colour and detail
			// variation): a scan only holds the structure of its own tile, so from tens of metres a face or slope showed
			// its 2 m detail filtered to an even tone, with nothing at the metres scale (soft, flat walls). The macro
			// sample adds that scale's tone and relief; hex tiling keeps its repeats apart. Rock only: bare rock is near
			// self-similar over these scales (joints and fractures at every size), loose grains and stones are not (a
			// scree scan six times over is a field of flat boulders).
			o += vformat("\tTmProj pm = tm_projection(p, n, tm_%s_scale * 0.1667, cliff);\n", p_n);
			// Its own choice, from a number independent of the detail's: the two reads are multiplied below.
			o += "\tvec4 pma = vec4(pm.w0, pm.w1, pm.w2, pm.w3);\n\tfloat pmx = tm_xi_stream(xi);\n\tvec4 pmw = tm_pick4(pma, pmx);\n";
			if (a) {
				o += "\tvec3 macro_a = vec3(0.0);\n";
				o += each("pm", vformat("\t\tmacro_a += tm_hex_a(tm_%s_albedo_tex, $P.uv$K + 0.37, vec2(dot(dpx, $P.t$K), dot(dpx, $P.b$K)) * tm_%s_scale * 0.1667, vec2(dot(dpy, $P.t$K), dot(dpy, $P.b$K)) * tm_%s_scale * 0.1667, false, $X).rgb * $W[$K];\n", p_n, p_n, p_n));
				o += vformat("\tmacro_a /= tm_%s_albedo_mean;\n", p_n);
				o += "\tsd *= mix(vec3(1.0), macro_a, 0.6);\n";
			}
			if (nn) {
				o += each("pm", vformat("\t\tvec3 mk = tm_hex_n(tm_%s_normal_tex, $P.uv$K + 0.37, vec2(dot(dpx, $P.t$K), dot(dpx, $P.b$K)) * tm_%s_scale * 0.1667, vec2(dot(dpy, $P.t$K), dot(dpy, $P.b$K)) * tm_%s_scale * 0.1667, true, $X).xyz * 2.0 - 1.0;\n\t\tsdn += tm_perturb(mk.xy * tm_%s_normal * 0.7, $P.t$K, $P.b$K) * $W[$K];\n", p_n, p_n, p_n, p_n));
			}
		}
		if (h) {
			o += "\tsh = 0.0;\n";
			o += each("pr", vformat("\t\tsh += tm_hex_h(tm_%s_height_tex, $P.uv$K, vec2(dot(dpx, $P.t$K), dot(dpx, $P.b$K)) * tm_%s_scale, vec2(dot(dpy, $P.t$K), dot(dpy, $P.b$K)) * tm_%s_scale, false, $X).r * $W[$K];\n", p_n, p_n, p_n), false);
			// sm: the height in metres off the undisplaced surface, from the scan's own displacement and midlevel.
			o += vformat("\tsm = (sh - tm_%s_disp.y) * tm_%s_disp.x;\n", p_n, p_n);
		}
		return o;
	};
	// Overlay scans (docs/ideas/scan-textures.md): the same detail, for the layer functions to blend over their own.
	for (int i = 0; i < OVERLAY_MAX; i++) {
		if (overlays[i].is_null()) {
			continue;
		}
		const String n = String("ov_") + OVERLAY_NAMES[i];
		c += vformat("\nvoid tm_%s(vec3 p, vec3 n, bool cliff, vec3 dpx, vec3 dpy, float xi, out vec3 sd, out float sr, out vec3 sdn, out float sh, out float sm) {\n", n);
		c += scan_code(n, overlays[i], i == OVERLAY_CLIFF || i == OVERLAY_ROCK_VARIANT);
		c += "}\n";
	}
	// The layers' procedural terms that do not depend on the layer (tm_layer_common): the 9 m and 2.2 m tone patches
	// that break up a scan's repeats or an untextured layer's flat colour, and an untextured layer's clods and grit
	// (tone and bump). Inlined into each layer's function they were worked out again for every layer present and their
	// code copied five times, in the ground shader that outgrew the instruction cache (docs/ideas/terrain-virtual-texture.md,
	// "The ground shader's size").
	{
		bool any_clods = false;
		for (int i = 0; i < LAYER_MAX; i++) {
			any_clods = any_clods || (i != LAYER_SAND && !(layers[i].is_valid() && layers[i]->get_albedo_texture().is_valid()));
		}
		c += R"(
// x: the tone patches over 9 m and 2.2 m; y: the clods' tone; r_dn: the clods' bump (added to an untextured layer's).
vec2 tm_layer_common(vec3 p, vec3 n, vec3 dpx, vec3 dpy, out vec3 r_dn) {
	vec2 lc = vec2((0.84 + 0.32 * tm_vn(p / 9.0 + 31.0)) * (0.88 + 0.24 * tm_vn(p / 2.2 + 47.0)), 1.0);
	r_dn = vec3(0.0);
)";
		if (any_clods) {
			c += R"(	float fp = max(length(dpx), length(dpy));
	// Five octaves from 0.6 m to 1 cm, each turned against the last (a lattice kept square drew diagonal ripples), so
	// the ground holds detail down to the pixel close up instead of reading as smeared clouds; each fades out as the
	// footprint nears it (nothing shimmers), its bump by forward differences of the value noise.
	const float L[5] = float[5](0.6, 0.22, 0.08, 0.03, 0.011);
	const float A[5] = float[5](0.45, 0.4, 0.35, 0.3, 0.25);
	const mat3 R = mat3(vec3(0.00, 0.80, 0.60), vec3(-0.80, 0.36, -0.48), vec3(-0.60, -0.48, 0.64));
	mat3 rk = mat3(1.0);
	[[dont_unroll]] for (int k = 0; k < 5; k++) {
		float f = 1.0 - smoothstep(0.25 * L[k], 0.6 * L[k], fp);
		if (f <= 0.0) {
			break;
		}
		vec3 q = rk * p / L[k] + vec3(13.0 * float(k));
		float v0 = tm_vn(q);
		vec3 g = vec3(tm_vn(q + vec3(0.35, 0.0, 0.0)), tm_vn(q + vec3(0.0, 0.35, 0.0)), tm_vn(q + vec3(0.0, 0.0, 0.35))) - v0;
		g = transpose(rk) * g;
		g -= n * dot(g, n);
		r_dn -= g * A[k] * f;
		lc.y *= 1.0 + 0.14 * (v0 - 0.5) * f;
		rk = R * rk;
	}
)";
		}
		c += "\treturn lc;\n}\n";
	}
	// Per layer: albedo, roughness, normal perturbation and height at this point. om: the masks of the overlays on
	// this layer (OVERLAY_MASK), 0 where only the layer's own scan shows.
	for (int i = 0; i < LAYER_MAX; i++) {
		const Ref<TerrainMaterialLayer> &l = layers[i];
		const String n = LAYER_NAMES[i];
		const bool has_a = l.is_valid() && l->get_albedo_texture().is_valid();
		c += vformat("\nvoid tm_%s(vec3 p, vec3 n, bool cliff, vec3 dpx, vec3 dpy, float xi, vec4 om, vec4 om2, vec2 lc, vec3 lc_dn, out vec3 albedo, out float rough, out vec3 dn, out float h, out float dm) {\n", n);
		c += "\tvec3 sd;\n\tfloat sr;\n\tvec3 sdn;\n\tfloat sh;\n\tfloat sm;\n\t{\n";
		c += scan_code(n, l, i == LAYER_ROCK).replace("\n\t", "\n\t\t").replace("\tTmProj", "\t\tTmProj");
		c += "\t}\n";
		for (int k = 0; k < OVERLAY_MAX; k++) {
			if (overlays[k].is_null() || !(OVERLAY_PARENTS[k] & (1 << i))) {
				continue;
			}
			// Each overlay over the layer's own scan by its mask, height blended at the edge (Mishkinis 2013): where the
			// mask is part way the scan standing higher in its height map wins, so cracked crust or straw ends in clumps
			// and plates, not a soft cross-fade.
			c += vformat("\tif (%s > 1e-3) {\n", OVERLAY_MASK[k]);
			c += vformat("\t\tvec3 od;\n\t\tfloat orr;\n\t\tvec3 odn;\n\t\tfloat oh;\n\t\tfloat om_m;\n\t\ttm_ov_%s(p, n, cliff, dpx, dpy, xi, od, orr, odn, oh, om_m);\n", OVERLAY_NAMES[k]);
			c += vformat("\t\tfloat m = clamp(%s, 0.0, 1.0);\n", OVERLAY_MASK[k]);
			c += "\t\tfloat a1 = m + oh * tm_blend_depth;\n\t\tfloat a0 = 1.0 - m + sh * tm_blend_depth;\n\t\tfloat tp = max(a0, a1) - tm_blend_depth;\n";
			c += "\t\tfloat b1 = max(a1 - tp, 0.0);\n\t\tfloat b0 = max(a0 - tp, 0.0);\n\t\tfloat mm = b1 / max(b0 + b1, 1e-5);\n";
			c += "\t\tsd = mix(sd, od, mm);\n\t\tsr = mix(sr, orr, mm);\n\t\tsdn = mix(sdn, odn, mm);\n\t\tsh = mix(sh, oh, mm);\n\t\tsm = mix(sm, om_m, mm);\n\t}\n";
		}
		c += vformat("\talbedo = tm_%s_color.rgb * sd;\n\trough = min(tm_%s_roughness * sr, 1.0);\n\tdn = sdn;\n\th = sh;\n\tdm = sm;\n", n, n);
		if (has_a || i == LAYER_SAND) {
			// A scan repeats every tile_size (hex tiling hides the seams, not the sameness over tens of metres): the same
			// 9 m and 2.2 m tone patches as the untextured layers below break it up. Sand takes them with or without a
			// scan: a beach berm or dune face of one even tone read as a flat slab.
			c += "\talbedo *= lc.x;\n"; // tm_layer_common: the same for every layer, worked out once a pixel
		}
		if (!has_a && i != LAYER_SAND) {
			// A layer without textures is one flat colour (a meadow, bank or hillside read as a painted plane): the tone
			// patches and the clods' tone and bump from tm_layer_common (the same at a point for every layer: worked out
			// once a pixel, not again inside each layer's function).
			c += "\talbedo *= lc.x * lc.y;\n\tdn += lc_dn;\n";
		}
		if (i == LAYER_ROCK) {
			// Rock slopes and faces from afar: water and lichen stain them in streaks down the fall line and the beds
			// stand out as bands, so a pale face is not one even plane on which only the fine relief reads (crumpled
			// paper). The fine relief is eased there too: the layers' textures and bump are of ground seen from above.
			c += R"(	{
		float face = 1.0 - smoothstep(0.55, 0.85, n.y);
		if (face > 0.0) {
			// The streaks crisp, each its own width and length (stretched value noise read as smudges): stripes 0.1 to
			// 0.8 m wide in 2 m cells, starting at heights 10 m apart (a ledge or bed top) and running 3 to 10 m.
			float fp = max(length(dpx), length(dpy));
			float sy = p.y + 4.0 * tm_vn(vec3(p.x / 15.0, 0.0, p.z / 15.0) + 9.0);
			float band = floor(sy / 10.0);
			float below = 10.0 * (1.0 - fract(sy / 10.0)); // metres under the band's top
			float sk = tm_drip(p, n, below / (3.0 + 7.0 * tm_vn_hash(vec3(band, 61.0, 0.0))), fp, band * 1.7 + 71.0, 2.0, 0.1, 0.8);
			sk *= smoothstep(0.3, 0.55, tm_vn(vec3(p.x / 6.0, band * 3.1, p.z / 6.0) + 17.0));
			// From afar the streaks' mean: the same at every height. Each band's own mean (strongest at its top, fading
			// down its run, its own share of stained columns) changed at every band top, 10 m apart round the whole
			// face: a regular stack of horizontal lines from a distance (read as a texture stretched from above).
			// Their average over the bands: present 0.6 (h1 past 0.4), mean width 0.45 m in 2 m cells at 0.6 tone,
			// run 0.65 of the band (3 to 10 m of 10) with the mean fade 0.675 along it, column share about 0.4.
			sk = mix(sk, 0.6 * 0.6 * 0.45 / 2.0 * 0.65 * 0.675 * 0.4, smoothstep(0.6, 2.0, fp));
			float bed = tm_vn(vec3(p.x / 40.0, p.y / 0.9, p.z / 40.0) + 5.0);
			// The beds are 0.9 m: once a pixel spans a quarter of one they alias into a regular hatch of fine
			// horizontal lines across the whole face (it read as a texture stretched down the wall from above). They
			// fade to their mean by half a bed a pixel, as the streaks above are filtered by their footprint.
			bed = mix(bed, 0.5, smoothstep(0.225, 0.45, fp));
			// The scan (rock seen from above) drew soft wrinkles that read as draped cloth on a face: half its tone and
			// most of its bump give way there, the face's relief (Landscape3D cliff relief and its joint steps) shapes it.
			// With a face scan (the cliff overlay, om.x) the detail is a face's own (beds, joints, fractures, photographed
			// facing the wall), so none of it gives way: easing it left walls flat paint with streaks.
			float ease = face * (1.0 - TM_CLIFF_SCAN);
			albedo = mix(albedo, tm_rock_color.rgb, 0.5 * ease);
			albedo *= mix(1.0, (1.1 - 0.5 * sk) * (0.86 + 0.28 * bed) * (0.85 + 0.3 * tm_vn(p / 18.0 + 3.0)), face);
			dn *= 1.0 - 0.85 * ease;
		}
	}
)";
			c = c.replace("TM_CLIFF_SCAN", overlays[OVERLAY_CLIFF].is_valid() ? "clamp(om.x, 0.0, 1.0)" : "0.0"); // the cliff overlay's mask (OVERLAY_MASK)
		}
		c += "}\n";
	}
	// The surface class map's weights at a point (docs/ideas/survey-terrain.md, item 1): Activision's "one material per
	// vertex" (Advances 2023). The four texels round the point, each weighed by its bilinear distance, repeated targets
	// summed, the weights doubled and clamped to 1, so a class holds its whole texel but for a band at the edge where the
	// height blend decides. The lookup is jittered by up to 0.35 texel (their distortion map; value noise here) so the
	// edges do not follow the grid's steps, the jitter fading as a pixel spans texels; past that the mips (each the most
	// common target of the four under it) are point sampled at the pixel's footprint, as theirs. cn: rock, scree, soil,
	// alluvium; cs: sand; cf: the four surface slots; cr: what the rules keep (unmapped texels).
	if (class_targets.is_valid()) {
		c += R"(
void tm_surface_class(vec3 wp, float fp, out vec4 cn, out float cs, out vec4 cf, out float cr) {
	cn = vec4(0.0);
	cs = 0.0;
	cf = vec4(0.0);
	cr = 1.0;
	vec2 uv = (wp.xz - tm_sc_rect.xy) / tm_sc_rect.zw;
	if (any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0)))) {
		return;
	}
	ivec2 sz0 = textureSize(tm_sc_map, 0);
	float tx = tm_sc_rect.z / float(max(sz0.x, 1));
	// The map holds a full mip chain (Image::generate_mipmaps), so its last level is log2 of its larger side; counted
	// from the size because GLSL ES 3.0 (the Compatibility renderer) has no textureQueryLevels.
	int lv = int(clamp(floor(log2(max(fp / tx, 1.0))), 0.0, floor(log2(float(max(max(sz0.x, sz0.y), 1))))));
	ivec2 sz = textureSize(tm_sc_map, lv);
	float txl = tm_sc_rect.z / float(max(sz.x, 1));
	vec2 f = uv * vec2(sz) - 0.5;
	float jit = 0.35 * (1.0 - smoothstep(0.5 * txl, 2.0 * txl, fp));
	if (jit > 0.0) {
		f += (vec2(tm_vn(wp / txl + 3.0), tm_vn(wp / txl + 17.0)) - 0.5) * 2.0 * jit;
	}
	vec2 i0 = floor(f);
	vec2 a = f - i0;
	float wt[10] = float[10](0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0);
	for (int k = 0; k < 4; k++) {
		ivec2 q = clamp(ivec2(i0) + ivec2(k & 1, k >> 1), ivec2(0), sz - 1);
		int t = clamp(int(texelFetch(tm_sc_map, q, lv).r * 255.0 + 0.5), 0, 9);
		wt[t] += ((k & 1) == 1 ? a.x : 1.0 - a.x) * ((k >> 1) == 1 ? a.y : 1.0 - a.y);
	}
	for (int i = 0; i < 10; i++) {
		wt[i] = min(wt[i] * 2.0, 1.0);
	}
	cr = wt[0];
	cn = vec4(wt[1], wt[2], wt[3], wt[4]);
	cs = wt[5];
	cf = vec4(wt[6], wt[7], wt[8], wt[9]);
}
)";
		// The surface slots: layers like the natural ones, without overlays.
		for (int i = 0; i < SURFACE_MAX; i++) {
			if (!(sf_used & (1 << i))) {
				continue;
			}
			const Ref<TerrainMaterialLayer> &l = surfaces[i];
			const String n = String("sf_") + SURFACE_NAMES[i];
			const bool has_a = l.is_valid() && l->get_albedo_texture().is_valid();
			c += vformat("\nvoid tm_%s(vec3 p, vec3 n, bool cliff, vec3 dpx, vec3 dpy, float xi, vec2 lc, vec3 lc_dn, out vec3 albedo, out float rough, out vec3 dn, out float h, out float dm) {\n", n);
			c += "\tvec3 sd;\n\tfloat sr;\n\tvec3 sdn;\n\tfloat sh;\n\tfloat sm;\n";
			c += scan_code(n, l, false);
			c += vformat("\talbedo = tm_%s_color.rgb * sd;\n\trough = min(tm_%s_roughness * sr, 1.0);\n\tdn = sdn;\n\th = sh;\n\tdm = sm;\n", n, n);
			c += has_a ? "\talbedo *= lc.x;\n" : "\talbedo *= lc.x * lc.y;\n\tdn += lc_dn;\n";
			c += "}\n";
		}
	}
	if (surface_tint_texture.is_valid()) {
		// The tint map at the pixel's footprint (its mips), linear rgb and how much applies; none off the map.
		c += R"(
vec4 tm_surface_tint(vec3 wp, float fp) {
	vec2 uv = (wp.xz - tm_st_rect.xy) / tm_st_rect.zw;
	if (any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0)))) {
		return vec4(0.0);
	}
	float tx = tm_st_rect.z / float(max(textureSize(tm_st_map, 0).x, 1));
	return textureLod(tm_st_map, uv, log2(max(fp / tx, 1.0)));
}
)";
	}
	// Sand with no normal texture of its own: the surface's grain-scale relief (sorted grains, impact pits, a few
	// millimetres to some centimetres) as a bump from value noise with analytic derivatives (Quilez), three octaves,
	// each faded out as the pixel footprint nears its wavelength so it never shimmers. A light speckle of darker and
	// paler grains goes with it. Without it an untextured sand layer is one flat colour and the dunes' own shading
	// reads as smeared bands.
	{
		const Ref<TerrainMaterialLayer> &l = layers[LAYER_SAND];
		const bool grain = !(l.is_valid() && l->get_normal_texture().is_valid());
		c += R"(
vec3 tm_grain_n(vec2 x) {
	vec2 i = floor(x);
	vec2 f = x - i;
	vec2 u = f * f * (3.0 - 2.0 * f);
	vec2 du = 6.0 * f * (1.0 - f);
	ivec2 q = ivec2(i);
	float h[4];
	for (int k = 0; k < 4; k++) {
		uint hh = (uint(q.x + (k & 1)) * 0x8DA6B343u) ^ (uint(q.y + (k >> 1)) * 0xD8163841u);
		hh ^= hh >> 13u;
		hh *= 0x5BD1E995u;
		hh ^= hh >> 15u;
		h[k] = float(hh & 0xFFFFu) / 65535.0;
	}
	float e = h[0] - h[1] - h[2] + h[3];
	return vec3(h[0] + (h[1] - h[0]) * u.x + (h[2] - h[0]) * u.y + e * u.x * u.y, du * (vec2(h[1] - h[0], h[2] - h[0]) + e * u.yx));
}
)";
		if (grain) {
			c += R"(vec3 tm_sand_grain(vec3 p, float fp, inout vec3 albedo) {
	vec3 dn = vec3(0.0);
	// Dry sand has no relief of its own at these scales (its grains are under half a millimetre; the
	// centimetre relief is the wind ripples', GroundSurface3D): the octaves are mostly tone, with only a faint
	// tilt left. At full strength the 3.5 cm octave lit as an even stamp of dots under a low sun.
	const float L[3] = float[3](0.035, 0.014, 0.006);
	const float S[3] = float[3](0.0, 0.03, 0.03);
	for (int k = 0; k < 3; k++) {
		float f = 1.0 - smoothstep(0.25 * L[k], 0.6 * L[k], fp);
		if (f <= 0.0) {
			break;
		}
		vec3 v = tm_grain_n(p.xz / L[k] + vec2(17.0 * float(k), 5.0 * float(k)));
		dn -= vec3(v.y, 0.0, v.z) * S[k] * f;
		albedo *= 1.0 + (k == 2 ? 0.12 : 0.04) * (v.x - 0.5) * f;
	}
	return dn;
}
)";
		} else {
			c += "vec3 tm_sand_grain(vec3 p, float fp, inout vec3 albedo) {\n\treturn vec3(0.0);\n}\n";
		}
	}
	// Landscape3D's cliff relief: the shading normal per pixel from the same relief the vertices were pushed by
	// (Landscape3D::_cliff_offset, ported bit for bit), so ledges light cleanly whatever the triangles do. The mesh
	// hands the undisplaced point and scale in CUSTOM0 and the heightfield normal in CUSTOM1; other meshes leave
	// them zero and skip it.
	c += R"(
varying vec4 tm_cl_p; // the undisplaced point (landscape space), w the cliff relief's scale
varying vec4 tm_cl_n; // the heightfield normal, w the bank relief's scale
varying float tm_cl_kj; // the joint steps' scale (CUSTOM2.x)
varying vec3 tm_proj_n; // the heightfield's central-difference normal (CUSTOM2.yzw), for the texture projection
varying vec4 tm_tc_p; // the terracettes: xyz the undisplaced ground (world), w 1 where they are drawn
varying vec2 tm_tc_g; // and the heightfield's gradient there
float tm_cl_hash(int a, int b, int c) {
	uint h = uint(a) * 0x8DA6B343u ^ uint(b) * 0xD8163841u ^ uint(c) * 0xCB1AB31Fu;
	h ^= h >> 13u;
	h *= 0x5BD1E995u;
	h ^= h >> 15u;
	return float(h & 0xFFFFFFu) / float(0xFFFFFF);
}
// The eight corners hashed together: the lattice's three products once each, then two vectors of four. As a loop over the
// corners it ran five times the operations, some twenty times for a cliff's pixel and at every vertex of the relief.
float tm_cl_noise(vec3 p) {
	vec3 i = floor(p);
	vec3 f = p - i;
	f = f * f * (3.0 - 2.0 * f);
	uvec3 q = uvec3(ivec3(i) + ivec3(0, 0, 7919)) * uvec3(0x8DA6B343u, 0xD8163841u, 0xCB1AB31Fu);
	uvec4 h = uvec4(q.x, q.x + 0x8DA6B343u, q.x, q.x + 0x8DA6B343u) ^ uvec4(q.yy, uvec2(q.y + 0xD8163841u));
	uvec4 g = h ^ uvec4(q.z + 0xCB1AB31Fu);
	h ^= uvec4(q.z);
	h ^= h >> 13u;
	g ^= g >> 13u;
	h *= 0x5BD1E995u;
	g *= 0x5BD1E995u;
	h ^= h >> 15u;
	g ^= g >> 15u;
	vec4 v = mix(vec4(h & uvec4(0xFFFFFFu)), vec4(g & uvec4(0xFFFFFFu)), f.z);
	vec2 e = mix(v.xy, v.zw, f.y);
	return mix(e.x, e.y, f.x) / float(0xFFFFFF);
}
// The beds (Landscape3D::_cliff_offset): 12 m units of 1 to 5 beds of log-normal thickness, about one in four hard
// and proud, each bed's ledge swelling and breaking along the face. Returns the beds' offset; r_bed the bed's index.
float tm_cl_base(int b) {
	float hard = tm_cl_hash(b, 11, 3);
	return hard > 0.75 ? 0.6 + 1.4 * (hard - 0.75) * 4.0 : (hard - 0.4) * 0.9;
}
// The share of its base a bed stands out by here, 0 to 1.4.
float tm_cl_swell(vec3 p, int b) {
	float run = tm_cl_noise(vec3(p.x * 0.06, float(b) * 1.37, p.z * 0.06));
	return smoothstep(0.4, 0.7, run) * (0.6 + 0.8 * run);
}
float tm_cl_proud(vec3 p, int b) {
	return tm_cl_base(b) * tm_cl_swell(p, b);
}
float tm_cl_joint(vec3 p, int b) {
	float u = p.x * 0.8 + p.z * 0.6 + tm_cl_hash(b, 5, 1) * 4.5;
	int jb = int(floor(u / 4.5));
	float fu = u - float(jb) * 4.5;
	float j0 = tm_cl_hash(b, jb, 9) - 0.5, j1 = tm_cl_hash(b, jb + 1, 9) - 0.5;
	float tu = clamp((fu - 3.0) / 1.5, 0.0, 1.0);
	return 1.2 * mix(j0, j1, tu * tu * (3.0 - 2.0 * tu));
}
// The beds' and their joint blocks' offset, blended into the next bed's over the lip.
float tm_cl_beds(vec3 p, float p_steep, float p_relief, out int r_bed) {
	const float U = 12.0;
	float yb = p.y + (tm_cl_noise(p * 0.05) - 0.5) * 4.0 + (tm_cl_noise(p * 0.013 + vec3(5.0, 0.0, 2.0)) - 0.5) * 10.0;
	int unit = int(floor(yb / U));
	float fu0 = yb - float(unit) * U;
	int nb = 1 + int(tm_cl_hash(unit, 21, 4) * 4.999);
	float wb[5];
	float wsum = 0.0;
	for (int i = 0; i < 5; i++) {
		wb[i] = i < nb ? exp(1.1 * (tm_cl_hash(unit, i, 17) + tm_cl_hash(unit, i, 19) - 1.0) * 1.7) : 0.0;
		wsum += wb[i];
	}
	int bi = nb - 1;
	float lo = 0.0;
	float T = U;
	float acc = 0.0;
	bool found = false;
	for (int i = 0; i < 5; i++) {
		if (i < nb && !found) {
			float th = U * wb[i] / wsum;
			if (fu0 < acc + th || i == nb - 1) {
				bi = i;
				T = th;
				lo = acc;
				found = true;
			}
			acc += th;
		}
	}
	int bed = unit * 8 + bi;
	int bed_up = bi + 1 < nb ? bed + 1 : (unit + 1) * 8;
	// The bed under this one and its thickness (the last bed of the unit below for the first).
	int bed_dn = bed - 1;
	float T_dn = 0.0;
	if (bi > 0) {
		T_dn = U * wb[bi - 1] / wsum;
	} else {
		int nb_dn = 1 + int(tm_cl_hash(unit - 1, 21, 4) * 4.999);
		float ws_dn = 0.0;
		float wl = 0.0;
		for (int i = 0; i < 5; i++) {
			if (i < nb_dn) {
				wl = exp(1.1 * (tm_cl_hash(unit - 1, i, 17) + tm_cl_hash(unit - 1, i, 19) - 1.0) * 1.7);
				ws_dn += wl;
			}
		}
		bed_dn = (unit - 1) * 8 + nb_dn - 1;
		T_dn = U * wl / ws_dn;
	}
	float fy = fu0 - lo;
	float a0 = tm_cl_proud(p, bed) + tm_cl_joint(p, bed);
	// The next bed's noise only where its lip can reach: base and joint block are cheap and bound the step.
	float a_dn = tm_cl_joint(p, bed_dn), base_dn = tm_cl_base(bed_dn);
	float a1 = tm_cl_joint(p, bed_up), base_up = tm_cl_base(bed_up);
	// The lip rule of Landscape3D::_cliff_offset: at least 1.2 times the step, and long enough on a steep face that
	// the step leans out no further than the face leans back; what does not fit in the lower bed's top carries on into
	// the bottom of the bed above.
	float steep = min(p_steep, 6.0 * max(p_relief, 0.0));
	float o = a0;
	float most_dn = max(min(1.5, max(0.6, T_dn * 0.5)), max(1.2, 2.6 * steep) * max(abs(a0 - a_dn), abs(a0 - a_dn - 1.4 * base_dn)));
	if (fy < min(most_dn - T_dn, T * 0.9)) {
		a_dn += base_dn * tm_cl_swell(p, bed_dn);
		float d = a0 - a_dn;
		float req = max(min(1.5, max(0.6, T_dn * 0.5)), max(1.2 * abs(d), 2.6 * steep * abs(d)));
		float lo_dn = min(T_dn, req);
		float up_dn = req - lo_dn;
		if (up_dn > 0.0) {
			float carry = a_dn + d * (lo_dn / req);
			float lip_up = min(up_dn, T * 0.9);
			float tb = clamp(fy / lip_up, 0.0, 1.0);
			o = mix(carry, a0, tb * tb * (3.0 - 2.0 * tb));
		}
	}
	float most_up = max(min(1.5, max(0.6, T * 0.5)), max(1.2, 2.6 * steep) * max(abs(a1 - a0), abs(a1 + 1.4 * base_up - a0)));
	if (fy > T - most_up) {
		a1 += base_up * tm_cl_swell(p, bed_up);
		float d = a1 - a0;
		float req = max(min(1.5, max(0.6, T * 0.5)), max(1.2 * abs(d), 2.6 * steep * abs(d)));
		float lip = min(T, req);
		float target = req > lip ? a0 + d * (lip / req) : a1;
		float ty = clamp((fy - (T - lip)) / lip, 0.0, 1.0);
		o = mix(o, target, ty * ty * (3.0 - 2.0 * ty));
	}
	r_bed = bed;
	return o;
}
// The joint steps (Landscape3D::_joint_offset): a dipping set stacks blocks down the face, each lip standing out and
// its face leaning back under it; a steep set struck at 37 degrees changes the step from block to block.
float tm_cl_joint_amp(int blk, int col) {
	float h = tm_cl_hash(blk, col, 71);
	float on = tm_cl_hash(blk, col, 73) > 0.3 ? 1.0 : 0.25;
	return (0.25 + 0.6 * h * h) * on;
}
float tm_cl_joints(vec3 p, float steep) {
	const float SD = 2.4, SJ = 2.6;
	float sd = (p.y + 0.1 * p.x - 0.07 * p.z) / SD + 0.35 * (tm_cl_noise(p * 0.15 + vec3(4.0, 4.0, 4.0)) - 0.5);
	float sj = (0.799 * p.x + 0.602 * p.z) / SJ + 0.3 * (tm_cl_noise(p * 0.2 + vec3(9.0, 2.0, 6.0)) - 0.5);
	int cd = int(floor(sd));
	float fr = sd - float(cd);
	float b = 0.3 + 0.4 * tm_cl_hash(cd, 61, 5);
	int blk = cd * 2;
	float f = fr, T = SD;
	if (tm_cl_hash(cd, 67, 5) > 0.45) {
		if (fr < b) {
			f = fr / b;
			T = b * SD;
		} else {
			f = (fr - b) / (1.0 - b);
			T = (1.0 - b) * SD;
			blk += 1;
		}
	}
	int cj = int(floor(sj));
	float gj = sj - float(cj);
	float dist = min(gj, 1.0 - gj) * SJ;
	float seam = 0.5 * (1.0 - smoothstep(0.0, 0.6, dist));
	int cn = gj < 0.5 ? cj - 1 : cj + 1;
	float st = max(steep, 0.05);
	float A = min(mix(tm_cl_joint_amp(blk, cj), tm_cl_joint_amp(blk, cn), seam), 0.75 * T / st);
	// The step at the joint above over a lip of 0.6 m or more, as Landscape3D::_joint_offset.
	int blk_up;
	float T_up;
	if (blk == cd * 2 && tm_cl_hash(cd, 67, 5) > 0.45) {
		blk_up = blk + 1;
		T_up = (1.0 - b) * SD;
	} else {
		float b_up = 0.3 + 0.4 * tm_cl_hash(cd + 1, 61, 5);
		blk_up = (cd + 1) * 2;
		T_up = tm_cl_hash(cd + 1, 67, 5) > 0.45 ? b_up * SD : SD;
	}
	float A_up = min(mix(tm_cl_joint_amp(blk_up, cj), tm_cl_joint_amp(blk_up, cn), seam), 0.75 * T_up / st);
	float r = min(max(0.6, 0.6 * (A + A_up)), 0.45 * T);
	float u = f * T;
	if (u <= T - r) {
		return A * (f - 0.5);
	}
	float t = (u - (T - r)) / r;
	return mix(A * ((T - r) / T - 0.5), -0.5 * A_up, t * t * (3.0 - 2.0 * t));
}
// Without the joint steps (the overhang scale leaves them out, as Landscape3D::_cliff_scale).
float tm_cl_offset_nj(vec3 p, float steep, float k) {
	int bed;
	float o = tm_cl_beds(p, steep, k, bed);
	// Drawn out down the fall line on the steepest faces, as Landscape3D::_cliff_offset.
	vec3 pf = vec3(p.x, p.y * 0.25, p.z);
	float fl = smoothstep(0.25, 0.7, min(steep, 6.0 * max(k, 0.0)));
	// Each only where it counts: a full relief's cliffs, all over 50 degrees, take the second alone.
	float even = fl < 1.0 ? 0.5 * (tm_cl_noise(p * 0.7) - 0.5) + 0.2 * (tm_cl_noise(p * 2.1 + vec3(3.0, 1.0, 7.0)) - 0.5) : 0.0;
	float drawn = fl > 0.0 ? 0.5 * (tm_cl_noise(pf * 0.7) - 0.5) + 0.2 * (tm_cl_noise(pf * 2.1 + vec3(3.0, 1.0, 7.0)) - 0.5) : 0.0;
	return o + mix(even, drawn, fl);
}
float tm_cl_offset(vec3 p, float steep, float k) {
	return tm_cl_offset_nj(p, steep, k) + tm_cl_joints(p, steep);
}
// Seep streaks below the beds' ledges (cyanobacterial ink streaks on limestone, Tintenstriche; desert varnish in dry
// climates; Viles 1995, Dorn and Oberlander 1981): water runs off a proud bed's lip and down the face of the softer
// bed under it, staining drip lines that fade down the fall line. The same beds as tm_cl_beds. 0..1.
float tm_cl_seep(vec3 p, vec3 n, float fp) {
	const float U = 12.0;
	float yb = p.y + (tm_cl_noise(p * 0.05) - 0.5) * 4.0 + (tm_cl_noise(p * 0.013 + vec3(5.0, 0.0, 2.0)) - 0.5) * 10.0;
	int unit = int(floor(yb / U));
	float fu0 = yb - float(unit) * U;
	int nb = 1 + int(tm_cl_hash(unit, 21, 4) * 4.999);
	float wb[5];
	float wsum = 0.0;
	for (int i = 0; i < 5; i++) {
		wb[i] = i < nb ? exp(1.1 * (tm_cl_hash(unit, i, 17) + tm_cl_hash(unit, i, 19) - 1.0) * 1.7) : 0.0;
		wsum += wb[i];
	}
	int bi = nb - 1;
	float lo = 0.0;
	float T = U;
	float acc = 0.0;
	bool found = false;
	for (int i = 0; i < 5; i++) {
		if (i < nb && !found) {
			float th = U * wb[i] / wsum;
			if (fu0 < acc + th || i == nb - 1) {
				bi = i;
				T = th;
				lo = acc;
				found = true;
			}
			acc += th;
		}
	}
	int bed = unit * 8 + bi;
	int bed_up = bi + 1 < nb ? bed + 1 : (unit + 1) * 8;
	float below = T - (fu0 - lo); // metres under the top of this bed
	// Every bed top sheds a little water down the face; a proud ledge gathers and sheds the most.
	float ledge = 0.35 + 0.65 * clamp(1.5 * (tm_cl_proud(p, bed_up) - tm_cl_proud(p, bed)), 0.0, 1.0);
	// Wetter beds (joints feeding them) seep further.
	float L = 3.0 + 9.0 * tm_cl_hash(bed, 41, 3);
	// Drip lines from the lip: crisp stripes 5 to 22 cm wide, each running out at its own length, in groups along
	// the bed (a drip line feeds where the lip sheds); darkest at the lip.
	float t = below / L;
	float group = tm_cl_noise(vec3(p.x * 0.2, float(bed) * 0.53, p.z * 0.2));
	float lines = tm_drip(p, n, t, fp, float(bed) * 0.37 + 5.0, 0.9, 0.05, 0.22);
	return ledge * smoothstep(0.0, 0.15, below) * (0.55 + 0.45 * exp(-2.0 * t)) * lines * smoothstep(0.45, 0.7, group);
}
// The banks' slumps (Landscape3D::_bank_offset): scarps and toe lobes in 6 m units along the contour, hummocks.
float tm_bk_offset(vec3 p) {
	const float U = 6.0;
	float yb = p.y + (tm_cl_noise(p * 0.07 + vec3(11.0, 3.0, 5.0)) - 0.5) * 6.0;
	int unit = int(floor(yb / U));
	float t = yb / U - float(unit);
	float strength = 0.4 + 0.6 * tm_cl_hash(unit, 31, 7);
	float run = tm_cl_noise(vec3(p.x * 0.09, float(unit) * 1.71, p.z * 0.09));
	float amp = strength * smoothstep(0.35, 0.65, run);
	float tl = (t - 0.25) / 0.17, ts = (t - 0.78) / 0.12;
	float ends = smoothstep(0.0, 0.1, t) * (1.0 - smoothstep(0.9, 1.0, t));
	float o = amp * (0.9 * exp(-tl * tl) - exp(-ts * ts)) * ends;
	o += 0.35 * (tm_cl_noise(p * 0.35 + vec3(2.0, 9.0, 4.0)) - 0.5) + 0.15 * (tm_cl_noise(p * 1.1 + vec3(7.0, 2.0, 8.0)) - 0.5);
	return o;
}
// The relief's scales k (cliff, bank) eased where the offset changes too fast with height for the face to stay a
// heightfield (Landscape3D::_cliff_scale and _bank_scale), for meshes that displace on their own (the ground
// deformation patch); the landscape's chunks hand theirs in CUSTOM0 and CUSTOM1.
// m: the slope's unit horizontal normal; sampled down the surface's fall line as the landscape's.
// tm_cl_scale: computed
vec2 tm_cl_scale(vec3 p, vec2 k, float tn, vec3 m) {
	tn = min(tn, 6.0);
	vec3 st = m * (0.4 / max(tn, 0.1)) - vec3(0.0, 0.4, 0.0);
	float pc = 0.0, pb = 0.0;
	vec2 g = vec2(0.0);
	for (int i = -5; i <= 5; i++) {
		vec3 q = p + st * float(i);
		float oc = k.x > 0.0 ? tm_cl_offset_nj(q, terrain_cliff_relief.x * tn, terrain_cliff_relief.x) : 0.0;
		float ob = k.y > 0.0 ? tm_bk_offset(q) : 0.0;
		if (i > -5) {
			g = max(g, max(vec2(pc - oc, pb - ob), vec2(0.0)) / 0.4 * (1.0 - abs(float(i) - 0.5) / 5.5)); // only a fall folds
		}
		pc = oc;
		pb = ob;
	}
	return min(k, vec2(0.8, 0.6) / max(tn * g, vec2(1e-4)));
}
// tm_cl_scale: end
// Metres out of the face: k.x the cliff relief's scale, k.y the bank's.
// tn: the face's tan(slope) (the lip rule's, at the landscape's full relief scale as Landscape3D::_cliff_point; k
// arrives eased by Landscape3D::_cliff_scale in CUSTOM0).
// k.z the joint steps' (the cliff's scale without its overhang easing: the steps never overhang, Landscape3D::_joint_offset).
float tm_cl_disp(vec3 p, vec3 k, float tn) {
	return (k.x > 0.0 ? k.x * tm_cl_offset_nj(p, terrain_cliff_relief.x * tn, terrain_cliff_relief.x) : 0.0) + (k.y > 0.0 ? k.y * tm_bk_offset(p) : 0.0) + (k.z > 0.0 ? k.z * tm_cl_joints(p, terrain_cliff_relief.x * tn) : 0.0);
}
// The relief's normal at the undisplaced point p (landscape space), differenced over e (the pixel's footprint, so
// relief finer than a pixel fades instead of aliasing).
vec3 tm_cl_frame_normal(vec3 du, vec3 dv, vec3 nb) {
	vec3 nn = cross(dv, du); // faces along nb while the displaced frame keeps its orientation
	float l2 = dot(nn, nn);
	if (l2 <= 1e-12) {
		return nb;
	}
	nn *= inversesqrt(l2);
	// The relief's finest noise changes faster than the scale k (set per vertex over 0.4 m steps) allows for: where its
	// slope across the face folds the field within e, the differences turn the normal past the face's edge, a black
	// fleck under the sun with a white one beside it. A shading normal may not face away from its surface (Schussler
	// et al. 2017): past some 70 degrees from the heightfield's normal it hands over to that, wholly by the fold
	// itself (the frame turned over, nn against nb: the back of a fold, whose mirror image lit a dark streak).
	float cn = dot(nn, nb);
	return cn < 0.35 ? normalize(mix(nb, nn, smoothstep(0.0, 0.35, cn))) : nn;
}
// Two of the relief's normals at once from one call site: r_n0 at scale k0 over e0 (only if both), the result at
// scale k over e. The fragment shader wants both (the full relief's slope variance for the roughness, and the drawn
// normal); two calls were two inlined copies of the whole relief.
vec3 tm_cl_normals(vec3 p, vec3 nb, vec3 k0, float e0, bool both, vec3 k, float e, out vec3 r_n0) {
	vec3 m = normalize(vec3(nb.x, 0.0, nb.z));
	vec3 t1 = cross(nb, vec3(0.0, 1.0, 0.0));
	t1 = dot(t1, t1) > 1e-8 ? normalize(t1) : vec3(1.0, 0.0, 0.0);
	vec3 t2 = cross(t1, nb);
	float tn = length(nb.xz) / max(nb.y, 1e-3);
	// One call site in a loop kept a loop: four calls were four inlined copies of the whole relief (beds, joints,
	// noise), most of the ground shader's code, which outgrew the GPU's instruction cache (Nsight: "No Instructions"
	// the top stall of the ground's draw; NVIDIA 2024, reducing instruction cache misses).
	// Summed with signs, not stored in an array indexed by the loop (local memory on some GPUs).
	vec3 du0 = vec3(0.0), dv0 = vec3(0.0), du = vec3(0.0), dv = vec3(0.0);
	[[dont_unroll]] for (int i = both ? 0 : 4; i < 8; i++) {
		int j = i & 3;
		float ej = i < 4 ? e0 : e;
		vec3 q = j == 0 ? p + t1 * ej : (j == 1 ? p - t1 * ej : (j == 2 ? p + t2 * ej : p - t2 * ej));
		vec3 tp = q + m * tm_cl_disp(q, i < 4 ? k0 : k, tn);
		vec3 a = j == 0 ? tp : (j == 1 ? -tp : vec3(0.0));
		vec3 b = j == 2 ? tp : (j == 3 ? -tp : vec3(0.0));
		du0 += i < 4 ? a : vec3(0.0);
		dv0 += i < 4 ? b : vec3(0.0);
		du += i < 4 ? vec3(0.0) : a;
		dv += i < 4 ? vec3(0.0) : b;
	}
	r_n0 = both ? tm_cl_frame_normal(du0, dv0, nb) : nb;
	return tm_cl_frame_normal(du, dv, nb);
}
// The relief's normal at the undisplaced point p (landscape space), differenced over e (the pixel's footprint, so
// relief finer than a pixel fades instead of aliasing).
vec3 tm_cl_normal(vec3 p, vec3 nb, vec3 k, float e) {
	vec3 n0;
	return tm_cl_normals(p, nb, k, e, false, k, e, n0);
}
)";
	if (cliff_self_shadow) {
		// Ledge self-shadows (cliff_self_shadow): the shadow map holds the relief only at the finest level and
		// too coarsely for a 0.5 m ledge past a few tens of metres, so a short march toward the sun through the
		// same analytic relief, as relief mapping's shadow ray (Policarpo et al. 2005; Tatarchuk 2006, parallax
		// occlusion mapping) but against the procedural offset instead of a height texture. A sample q is above
		// the relief when its distance out along m (from the base plane through p) exceeds the offset at its
		// foot. The finest noise term is left out of the march: its shadows are smaller than the steps.
		c += R"(
// The coarse relief without its beds: the first noise, the banks and the joint steps (their ledges cast shadows).
float tm_cl_rest_coarse(vec3 p, vec3 k, float tn) {
	float o = 0.0;
	if (k.x > 0.0) {
		// Each noise only where it counts: the steepest faces, most of the marched ones, take the second alone.
		float fl = smoothstep(0.25, 0.7, min(terrain_cliff_relief.x * tn, 6.0 * max(terrain_cliff_relief.x, 0.0)));
		float even = fl < 1.0 ? 0.5 * (tm_cl_noise(p * 0.7) - 0.5) : 0.0;
		float drawn = fl > 0.0 ? 0.5 * (tm_cl_noise(vec3(p.x, p.y * 0.25, p.z) * 0.7) - 0.5) : 0.0;
		o = k.x * mix(even, drawn, fl);
	}
	return o + (k.y > 0.0 ? k.y * tm_bk_offset(p) : 0.0) + (k.z > 0.0 ? k.z * tm_cl_joints(p, terrain_cliff_relief.x * tn) : 0.0);
}
// The sun's rise over the relief: l toward the sun, nb the face's normal, m out of the face (horizontal). r_t: the ray's
// foot on the face's plane, per metre along it.
float tm_cl_rise(vec3 nb, vec3 m, vec3 l, out vec3 r_t) {
	float rise = dot(l, nb) / max(dot(m, nb), 0.3); // metres out of the face per metre along the ray
	r_t = l - m * rise;
	return rise;
}
// The sun's visibility over the relief at the undisplaced point p (landscape space): l toward the sun, e the pixel's
// footprint, j a 0-1 jitter for the steps. hz (the page bake): the relief's horizon toward the sun instead, the steepest
// angle over the face's plane at which it hides the sky, 0 to 1 for 0 to 90 degrees (horizon mapping, Max 1988): the
// pixel compares the sun's own angle with it (tm_cl_horizon_lit), so its height moves on between bakes.
float tm_cl_shadow(vec3 p, vec3 nb, vec3 k, vec3 l, float e, float j, bool hz) {
	vec3 m = normalize(vec3(nb.x, 0.0, nb.z));
	vec3 lt;
	float rise = tm_cl_rise(nb, m, l, lt);
	if (rise <= 0.02 && !hz) {
		return 1.0; // the face itself turns from the sun: its lighting and the shadow map have it
	}
	float run = max(length(lt), 1e-3);
	float tn = length(nb.xz) / max(nb.y, 1e-3);
	// Long enough to clear the relief's whole range (about 4 k) at that rise.
	float t_max = clamp(4.0 * (k.x + k.y + k.z) / max(rise, 0.02), 1.0, 16.0);
	// The most the relief without its beds can stand out (the noise 0.25; a bank 0.9, 0.175 and 0.075; half a joint
	// step's 0.85), and with them (a bed 2.8, tm_cl_proud, and its joint block 0.6).
	float rest = 0.25 * k.x + 1.15 * k.y + 0.425 * k.z;
	float top = rest + 3.4 * k.x;
	float vis = 1.0;
	float hs = 0.0; // the horizon's slope so far, out of the face per metre along the ray
	float o0 = 0.0;
	int steps = hz ? 40 : 12; // a page is not jittered from frame to frame
	// The first pass finds the ray's start on the relief: one copy of the relief's code for it and the march.
	[[dont_unroll]] for (int i = -1; i < steps; i++) {
		float u = (float(i) + j) / float(steps);
		float t = i < 0 ? 0.0 : max(t_max * u * u, 2.0 * e);
		float s = o0 + rise * t;
		// Soft over the sun's disc (0.53 degrees) or the pixel, whichever is wider.
		float w = max(t * 0.0093, e);
		// Wholly shaded already, or clear of all the relief from here on (the ray rises faster than w widens).
		if (i >= 0 && (hz ? top - o0 <= hs * t : (vis <= 0.0 || s - top >= 0.5 * w))) {
			break;
		}
		vec3 a = p + lt * t;
		int bed;
		float o = k.x > 0.0 ? k.x * tm_cl_beds(a, terrain_cliff_relief.x * tn, terrain_cliff_relief.x, bed) : 0.0;
		// Past the beds by more than the rest of the relief can reach: this step is lit without working it out.
		if (i < 0 || (hz ? o + rest - o0 > hs * t : s - o - rest < 0.5 * w)) {
			o += tm_cl_rest_coarse(a, k, tn);
			if (i < 0) {
				o0 = o;
			} else {
				hs = max(hs, (o - o0) / t);
				vis = min(vis, smoothstep(-w, w, s - o + 0.5 * w));
			}
		}
	}
	return hz ? atan(hs / run) / 1.5707963 : vis;
}
// The sun's visibility from a page's horizon h, over the sun's disc.
float tm_cl_horizon_lit(vec3 nb, vec3 l, float h) {
	vec3 lt;
	float rise = tm_cl_rise(nb, normalize(vec3(nb.x, 0.0, nb.z)), l, lt);
	if (rise <= 0.02) {
		return 1.0;
	}
	float run = max(length(lt), 1e-3);
	// The disc's width as the march has it (0.0093 of the ray), as an angle over the face; no narrower than the
	// horizon's 8 bits.
	float w = max(0.0093 * run / (run * run + rise * rise), 0.0062);
	return smoothstep(-w, w, atan(rise / run) - h * 1.5707963 + 0.5 * w);
}
)";
	}
	if (ground_deform_enabled) {
		// Landscape3D::_normal_at for the ground patch: the ENO normal (Landscape3D::_eno_slope) and the central-difference
		// normal (Landscape3D::_normal_central_at) at each of the landscape's grid nodes under the patch, which
		// GroundSurface3D works out from the ground's heights (xz of each, y from unit length; rect: the first node, in
		// grid units, and the count), blended bilinearly. Worked out here from the height map, the tent-filtered face
		// weights read 324 heights a vertex (GroundSurface3D::_update_land_normals).
		c += R"(
global uniform sampler2D ground_deform_land_n;
global uniform vec4 ground_deform_land_rect;
vec4 tm_cl_node(vec2 g) {
	ivec2 i = clamp(ivec2(g - ground_deform_land_rect.xy), ivec2(0), max(ivec2(ground_deform_land_rect.zw) - 1, ivec2(0)));
	return texelFetch(ground_deform_land_n, i, 0);
}
vec3 tm_cl_unit(vec2 v) {
	return vec3(v.x, sqrt(max(1.0 - dot(v, v), 0.0)), v.y);
}
vec3 tm_cl_land_n(vec2 xz) {
	vec2 f = (xz - terrain_cliff_relief.zw) / terrain_cliff_relief.y;
	vec2 g = floor(f);
	vec2 u = f - g;
	vec3 a = mix(tm_cl_unit(tm_cl_node(g).xy), tm_cl_unit(tm_cl_node(g + vec2(1.0, 0.0)).xy), u.x);
	vec3 b = mix(tm_cl_unit(tm_cl_node(g + vec2(0.0, 1.0)).xy), tm_cl_unit(tm_cl_node(g + vec2(1.0, 1.0)).xy), u.x);
	return normalize(mix(a, b, u.y));
}
// Its central-difference normal, for the texture projection on the patch.
vec3 tm_cl_land_cn(vec2 xz) {
	vec2 f = (xz - terrain_cliff_relief.zw) / terrain_cliff_relief.y;
	vec2 g = floor(f);
	vec2 u = f - g;
	vec3 a = mix(tm_cl_unit(tm_cl_node(g).zw), tm_cl_unit(tm_cl_node(g + vec2(1.0, 0.0)).zw), u.x);
	vec3 b = mix(tm_cl_unit(tm_cl_node(g + vec2(0.0, 1.0)).zw), tm_cl_unit(tm_cl_node(g + vec2(1.0, 1.0)).zw), u.x);
	return normalize(mix(a, b, u.y));
}
// The face weights (Landscape3D::_relief_weights): cliffs from about 50 degrees, banks from about 40.
vec2 tm_cl_weights(vec3 n) {
	float wt = 1.0 - clamp((n.y - 0.47) / (0.64 - 0.47), 0.0, 1.0);
	float wb = 1.0 - clamp((n.y - 0.643) / (0.766 - 0.643), 0.0, 1.0);
	wt = wt * wt * (3.0 - 2.0 * wt);
	wb = wb * wb * (3.0 - 2.0 * wb) * (1.0 - wt);
	return vec2(wt, wb);
}
// Tent-filtered over 1.5 times the relief's reach either way, as Landscape3D::_relief_weights_at (a fade within one
// cell at a sharp cliff foot folded the surface); none on soil an edit turned over, as there.
vec2 tm_cl_weights_at(vec2 xz) {
	float unturned = tm_unturned(vec3(xz.x, 0.0, xz.y));
	float r = 2.625 * max(terrain_cliff_relief.x, terrain_bank_relief.x);
	if (r < 0.25 * terrain_cliff_relief.y) {
		return tm_cl_weights(tm_cl_land_n(xz)) * unturned;
	}
	vec2 w = vec2(0.0);
	for (int j = 0; j < 3; j++) {
		for (int i = 0; i < 3; i++) {
			float t = (2.0 - abs(float(i) - 1.0)) * (2.0 - abs(float(j) - 1.0));
			w += tm_cl_weights(tm_cl_land_n(xz + vec2(float(i) - 1.0, float(j) - 1.0) * 2.0 * r)) * t;
		}
	}
	return w * (unturned / 16.0);
}
)";
	}
	if (rock_detail_enabled) {
		c += R"(
// Rock detail on steep faces and scree with no textures (rock_detail_enabled): a height in metres from 3D noise in
// world space, so no projection stretches on any face, turned into a normal by Mikkelsen's (2010) surface gradient.
// Faces: joint blocks (3D Worley cells stretched into beds about 1.2 m thick and joints 2.5 m apart, Priest 1993
// spacing), their cracks, and two octaves of roughness. Scree: loose angular stones 0.15 to 0.5 m in a bed of gravel
// and fines.
// pcg3d (Jarzynski and Olano 2020, Hash Functions for GPU Rendering) on the integer cell: exact at any distance from
// the origin, where the old fract(sin()) hash lost its precision and left patches of the same cell values.
vec3 tm_rd_hash3(vec3 p) {
	uvec3 v = uvec3(ivec3(floor(p))) * 1664525u + 1013904223u;
	v.x += v.y * v.z;
	v.y += v.z * v.x;
	v.z += v.x * v.y;
	v ^= v >> 16u;
	v.x += v.y * v.z;
	v.y += v.z * v.x;
	v.z += v.x * v.y;
	return vec3(v) * (1.0 / 4294967296.0);
}
// The four points nearest to q0 of a Worley field (one jittered point a cell), kept so that a march or the taps of a
// normal search the 27 cells once and not at every sample: a neighbour list with a skin (Verlet 1967). c0 to c3 hold
// the points from q0 and their cells' hashes, nearest first; reach is how near to q0 the fifth point can be. Moving by
// m brings any other point at most m nearer, so the two nearest at q are among the four while the second of them is
// within reach - m (tm_rd_near_pick).
struct TmRdNear {
	vec3 q0;
	float reach;
	vec4 c0;
	vec4 c1;
	vec4 c2;
	vec4 c3;
};
// Holds nothing: the first pick asks for a search.
TmRdNear tm_rd_near_none() {
	TmRdNear n;
	n.q0 = vec3(0.0);
	n.reach = -1.0;
	n.c0 = vec4(0.0);
	n.c1 = vec4(0.0);
	n.c2 = vec4(0.0);
	n.c3 = vec4(0.0);
	return n;
}
// The point of the cell numbered i (0 to 26, x fastest) around p, from p, and its hash; f = fract(p).
// tm_rd_near_cell: computed
vec4 tm_rd_near_cell(vec3 p, vec3 f, int i) {
	vec3 o = vec3(float(i % 3), float((i / 3) % 3), float(i / 9)) - 1.0;
	vec3 hsh = tm_rd_hash3(p + o);
	return vec4(o + hsh * 0.8 + 0.1 - f, hsh.x);
}
// tm_rd_near_cell: end
// tm_rd_near: computed
TmRdNear tm_rd_near(vec3 p) {
	vec3 i = floor(p);
	vec3 f = fract(p);
	// The five nearest, sorted by keys: the squared distance with the cell's number in its last five bits, so the sort
	// moves one word a point (min and max, no branch) and the four points kept are drawn again after it.
	uvec4 k = uvec4(0x7f000000u);
	uint k5 = 0x7f000000u;
	[[dont_unroll]] for (int c = 0; c < 27; c++) {
		vec4 a = tm_rd_near_cell(i, f, c);
		uint key = (floatBitsToUint(dot(a.xyz, a.xyz)) & ~31u) | uint(c);
		uint lo = min(k.x, key);
		key = max(k.x, key);
		k.x = lo;
		lo = min(k.y, key);
		key = max(k.y, key);
		k.y = lo;
		lo = min(k.z, key);
		key = max(k.z, key);
		k.z = lo;
		lo = min(k.w, key);
		key = max(k.w, key);
		k.w = lo;
		k5 = min(k5, key);
	}
	TmRdNear n;
	n.q0 = p;
	n.c0 = tm_rd_near_cell(i, f, int(k.x & 31u));
	n.c1 = tm_rd_near_cell(i, f, int(k.y & 31u));
	n.c2 = tm_rd_near_cell(i, f, int(k.z & 31u));
	n.c3 = tm_rd_near_cell(i, f, int(k.w & 31u));
	// Points outside the 27 cells: none nearer than a cell and its margin past the nearest border.
	vec3 m = min(f, 1.0 - f);
	n.reach = min(sqrt(uintBitsToFloat(k5 & ~31u)), 1.1 + min(m.x, min(m.y, m.z)));
	return n;
}
// tm_rd_near: end
// The nearest point to q (a) and the second (b), each from q, w its cell's hash. Negative: q is out of the list's
// reach, search again there.
float tm_rd_near_pick(TmRdNear n, vec3 q, out vec4 a, out vec4 b) {
	vec4 o = vec4(q - n.q0, 0.0);
	vec4 c0 = n.c0 - o, c1 = n.c1 - o, c2 = n.c2 - o, c3 = n.c3 - o;
	vec4 dd = vec4(dot(c0.xyz, c0.xyz), dot(c1.xyz, c1.xyz), dot(c2.xyz, c2.xyz), dot(c3.xyz, c3.xyz));
	bool sw = dd.y < dd.x;
	a = sw ? c1 : c0;
	b = sw ? c0 : c1;
	float da = min(dd.x, dd.y), db = max(dd.x, dd.y);
	bool n1 = dd.z < da, n2 = dd.z < db;
	b = n1 ? a : (n2 ? c2 : b);
	db = n1 ? da : (n2 ? dd.z : db);
	a = n1 ? c2 : a;
	da = min(da, dd.z);
	n1 = dd.w < da;
	n2 = dd.w < db;
	b = n1 ? a : (n2 ? c3 : b);
	db = n1 ? da : (n2 ? dd.w : db);
	a = n1 ? c3 : a;
	return n.reach - length(o.xyz) - sqrt(db);
}
// The same, searching first where the list does not reach.
void tm_rd_near_get(inout TmRdNear n, vec3 q, out vec4 a, out vec4 b) {
	if (tm_rd_near_pick(n, q, a, b) < 0.0) {
		n = tm_rd_near(q);
		tm_rd_near_pick(n, q, a, b);
	}
}
// tm_rd_noise: computed
float tm_rd_noise(vec3 p) {
	vec3 i = floor(p);
	vec3 f = fract(p);
	f = f * f * (3.0 - 2.0 * f);
	float r = 0.0;
	[[dont_unroll]] for (int k = 0; k < 8; k++) {
		vec3 o = vec3(ivec3(k, k >> 1, k >> 2) & ivec3(1));
		vec3 w = mix(1.0 - f, f, o);
		r += tm_rd_hash3(i + o).x * (w.x * w.y * w.z);
	}
	return r;
}
// tm_rd_noise: end
// Box-filtered pulse train (Apodaca and Gritz 2000, Advanced RenderMan ch. 11): the share of [x - w/2, x + w/2]
// inside cracks of width c (in periods) centred on every integer, so a pixel sees the cracks' area, never a line.
float tm_rd_cracks(float x, float c, float w) {
	w = max(w, 1e-4);
	float x0 = x - 0.5 * w + 0.5 * c, x1 = x + 0.5 * w + 0.5 * c;
	float i0 = floor(x0) * c + min(fract(x0), c), i1 = floor(x1) * c + min(fract(x1), c);
	return clamp((i1 - i0) / w, 0.0, 1.0);
}
// Frequency clamping (Norton, Rockwood and Skolmoski 1982): a feature of period per fades to its mean as a pixel
// spans a quarter to half of it, so nothing beats into moire at a distance or at a grazing angle.
float tm_rd_clamp(float w, float per) {
	return 1.0 - smoothstep(0.25, 0.5, w / per);
}
// One octave of scree stones, a and b the nearest two cells' points (tm_rd_near_pick): the stone's profile, 0 on the
// bed to 1 on the tallest tops; se = the distance inside the stone's outline (negative in the gaps).
// Each cell's polygon (straight borders: the distance to the bisector of the two nearest points, not F2 - F1, which
// bows the edges into rounded tiles) is inset by its own share of a cell, and only some cells hold a stone, so the
// stones stand apart in the bed instead of tiling it. A stone is an angular block: two broken faces at their own
// tilts meeting in a crest (the lower of two planes), steep sides, larger stones taller.
float tm_rd_stone1(vec4 a, vec4 b, float fill, float side, out float se) {
	float h2 = fract(a.w * 17.31), h4 = fract(a.w * 41.37);
	se = dot(0.5 * (a.xyz + b.xyz), normalize(b.xyz - a.xyz + 1e-5)) - mix(0.06, 0.24, h2 * h2);
	if (h4 > fill) {
		se = -0.5; // an empty cell: the bed
		return 0.0;
	}
	// Tumbled at all angles: faces tilted up to some 50 degrees, so a block shows a tall side and reads chunky,
	// not as a flat slab lying in the bed.
	vec3 g1 = (vec3(fract(a.w * 5.77), fract(a.w * 9.13), fract(a.w * 3.71)) - 0.5) * 3.4;
	vec3 g2 = (vec3(fract(a.w * 2.31), fract(a.w * 6.53), fract(a.w * 11.9)) - 0.5) * 3.4;
	float top = 0.35 + 0.55 * (1.0 - h2) + min(dot(-a.xyz, g1), dot(-a.xyz, g2) + 0.12);
	float sb = clamp(se / side, 0.0, 1.0);
	return clamp(top, 0.15, 1.0) * sb * (2.0 - sb);
}
// The corners of the three noise cells the stones' warp was last read in: lo and hi hold the corners at z and z + 1 (x
// fastest), one noise a column. A cell is over two stone cells wide and the samples of a pixel lie far closer, so nearly
// all of them read the corners held instead of hashing 24 again.
// tm_rd_warp: computed
struct TmRdWarp {
	mat3 cell;
	vec4 lo0;
	vec4 hi0;
	vec4 lo1;
	vec4 hi1;
	vec4 lo2;
	vec4 hi2;
};
TmRdWarp tm_rd_warp_none() {
	TmRdWarp c;
	c.cell = mat3(vec3(1e30), vec3(1e30), vec3(1e30)); // no point's cell
	c.lo0 = c.hi0 = c.lo1 = c.hi1 = c.lo2 = c.hi2 = vec4(0.0);
	return c;
}
// tm_rd_noise() from its eight corners, f = fract() of the point.
float tm_rd_corners(vec4 lo, vec4 hi, vec3 f) {
	f = f * f * (3.0 - 2.0 * f);
	vec4 z = mix(lo, hi, f.z);
	vec2 y = mix(z.xy, z.zw, f.y);
	return mix(y.x, y.y, f.x);
}
// The stones' cells warped so they fall in no rows: added to q, a point in cells of 0.45 m.
vec3 tm_rd_stone_warp(vec3 q, inout TmRdWarp c) {
	mat3 at = mat3(q * 0.37, q * 0.41 + 5.0, q * 0.33 + 9.0);
	mat3 cell = mat3(floor(at[0]), floor(at[1]), floor(at[2]));
	if (cell != c.cell) {
		c.cell = cell;
		[[dont_unroll]] for (int k = 0; k < 8; k++) {
			vec3 o = vec3(ivec3(k, k >> 1, k >> 2) & ivec3(1));
			vec3 h = vec3(tm_rd_hash3(cell[0] + o).x, tm_rd_hash3(cell[1] + o).x, tm_rd_hash3(cell[2] + o).x);
			vec4 at_k = vec4(equal(ivec4(k & 3), ivec4(0, 1, 2, 3)));
			vec4 lo = k < 4 ? at_k : vec4(0.0), hi = k < 4 ? vec4(0.0) : at_k;
			c.lo0 = mix(c.lo0, vec4(h.x), lo);
			c.hi0 = mix(c.hi0, vec4(h.x), hi);
			c.lo1 = mix(c.lo1, vec4(h.y), lo);
			c.hi1 = mix(c.hi1, vec4(h.y), hi);
			c.lo2 = mix(c.lo2, vec4(h.z), lo);
			c.hi2 = mix(c.hi2, vec4(h.z), hi);
		}
	}
	return (vec3(tm_rd_corners(c.lo0, c.hi0, at[0] - cell[0]), tm_rd_corners(c.lo1, c.hi1, at[1] - cell[1]), tm_rd_corners(c.lo2, c.hi2, at[2] - cell[2])) - 0.5) * 0.9;
}
// tm_rd_warp: end
// The chips' cells at q, a warped point in the blocks' cells.
vec3 tm_rd_chip_cells(vec3 q) {
	return q * 2.5 + 31.0;
}
// The scree's stones at p: blocks in cells of 0.45 m (about half the cells), chips in cells of 0.18 m between them
// (a second size class, as talus is poorly sorted), standing up to half as tall. id (the stone's hash) and se come from
// whichever stone is on top (se in the large cells' units). kc fades the chips by frequency clamping (1 up close); side
// is the width of the stones' sides in cells (0.05, steep; the shadow rays take wider ones, see tm_rd_pom). big and chip:
// the cells around the last sample, kept from one call to the next.
float tm_rd_stone(vec3 p, float kc, float side, inout TmRdNear big, inout TmRdNear chip, inout TmRdWarp warp, out float id, out float se) {
	vec3 q = p / (0.45 * tm_rock_detail_scale);
	q += tm_rd_stone_warp(q, warp);
	vec4 a, b;
	tm_rd_near_get(big, q, a, b);
	id = a.w;
	float top = tm_rd_stone1(a, b, 0.55, side, se);
	if (se > 0.05 || kc <= 0.0) {
		return top; // well inside a block (no chip can stand above it), or the chips are under a pixel
	}
	tm_rd_near_get(chip, tm_rd_chip_cells(q), a, b);
	float se2;
	float small = 0.45 * kc * tm_rd_stone1(a, b, 0.6, side, se2);
	id = small > top ? a.w : id;
	se = max(se, se2 / 2.5);
	return max(top, small);
}
// One block's relief (x, metres) and tone (y, 0 to 1) at q (metres over tm_rock_detail_scale), from its hash h and the
// vector c from q to its point in the stretched block space.
vec4 tm_rd_block(vec3 q, float h, vec3 c) {
	vec3 bh = vec3(h, fract(h * 7.13), fract(h * 13.7));
	float tilt = (tm_rd_noise(q * 0.6 + bh * 40.0) - 0.5) * 0.12;
	// Offsets and facets kept small (5 cm, some 4 degrees): across a shut joint the two blocks meet over a quarter
	// metre, and larger steps drew a crease along every border, a net of polygon outlines over a face seen close.
	vec3 bg = (vec3(bh.y, bh.z, fract(h * 29.3)) - 0.5) * vec3(0.14, 0.08, 0.14);
	float facet = dot(-c * vec3(2.6, 1.3, 3.4), bg);
	return vec4((bh.x - 0.5) * 0.05 + tilt + facet, h, 0.0, 0.0);
}
// Stones stand up to 0.3 m out of the bed: talus blocks are roughly as tall as they are wide (0.2 m read as flat
// slabs lying in the bed).
const float TM_RD_STONE_H = 0.3;
// Height (m) and shade (mean 1 over any area, so the detail never darkens the ground) at p. dx and dy are the axes of
// the pixel's footprint on the ground: the filter widths are anisotropic, long along a face seen edge-on.
// blocks: 0..1, the scree's stones (0 where real stones lie, only the gravel and fines bed left).
// face_n, big and chip: the joints', the blocks' and the chips' cells around the last sample (TmRdNear).
// stone_at: the stone at p (its profile, hash and the distance inside its outline, see tm_rd_stone), for its colour.
vec2 tm_rd_height(vec3 p, float face, float scree, float blocks, vec3 dx, vec3 dy, inout TmRdNear face_n, inout TmRdNear big, inout TmRdNear chip, inout TmRdWarp warp, out vec3 stone_at) {
	stone_at = vec3(0.0, 0.0, -0.5);
	float hgt = 0.0, shade = 1.0;
	float wmax = max(length(dx), length(dy)) / tm_rock_detail_scale;
	if (face > 0.0) {
		// Blocks bounded by bedding and joints: 3D Worley cells stretched along a regional strike (about 2.6 m along
		// it, 3.4 m across, 1.3 m between beds), warped, so the cracks run irregular and staggered, each block its
		// own shape, as jointed sedimentary and granitic walls break (Priest 1993: joint spacings vary widely within
		// a set). Straight parallel joint sets drew a regular grid of panels over whole faces.
		vec3 q = p / tm_rock_detail_scale;
		// One regional strike: an angle that varies over the ground, applied to world coordinates kilometres from
		// the origin, swung them by tens of metres per metre and crushed the blocks into dense black hatching.
		const vec2 da = vec2(0.766, 0.643), db = vec2(-0.643, 0.766);
		vec3 warp = vec3(tm_rd_noise(q * 0.21), tm_rd_noise(q * 0.23 + 3.0), tm_rd_noise(q * 0.19 + 7.0)) - 0.5;
		vec3 bq = vec3(dot(q.xz, da) / 2.6, q.y / 1.3, dot(q.xz, db) / 3.4) + warp * vec3(0.35, 0.5, 0.35);
		vec4 bc, bc2; // from bq to the nearest and second blocks' points, and their hashes
		tm_rd_near_get(face_n, bq, bc, bc2);
		vec3 bn = normalize(bc2.xyz - bc.xyz + 1e-5); // the normal of the border between them
		// Distance to the block's border in metres (half of F2 - F1, times the cells' mean size).
		float d = 0.5 * (length(bc2.xyz) - length(bc.xyz)) * 2.2;
		// Not every border is an open crack: bedding planes (borders facing up and down) run long and nearly all
		// open, cross joints are discontinuous and end against the beds (Priest 1993, joint persistence), so each
		// border between two blocks draws its own persistence from the pair; closed ones are hairlines or nothing,
		// and neighbouring blocks read as one larger mass instead of a paving of polygons.
		float pair = fract(sin(dot(vec2(min(bc.w, bc2.w), max(bc.w, bc2.w)), vec2(127.1, 311.7))) * 43758.5453);
		float bed = smoothstep(0.55, 0.85, abs(bn.y));
		// Joints come in sets (Priest 1993): bedding planes and steep cross joints. A border between two Worley
		// cells at neither attitude is an oblique cut no set makes; drawn open, those closed the cracks into rings
		// of polygons (a honeycomb over a sea cliff seen close). They stay shut, and every crack fades out along
		// its length where a noise says so, so the open ones end against each other instead of closing loops.
		float vert = 1.0 - smoothstep(0.1, 0.25, abs(bn.y));
		float set_k = max(smoothstep(0.8, 0.92, abs(bn.y)), vert);
		float persist = smoothstep(0.45, 0.6, tm_rd_noise(q * 0.45 + 31.0));
		float open = smoothstep(0.0, 0.25, mix(0.55, 0.9, bed) - pair) * set_k * persist;
		// Crack width wanders along the crack, 1 to 7 cm on open ones; a shut joint draws nothing (its hairline
		// outlined every cell).
		float cw = mix(0.0, mix(0.01, 0.07, tm_rd_noise(q * 0.9 + 11.0)), open);
		// The crack's share of the pixel: a box filter of the pixel's width over the crack's edge.
		float pw = wmax + 0.01;
		// Exact overlap of the pixel [d - pw/2, d + pw/2] with the crack [-cw/2, cw/2], so a crack narrower than a
		// pixel draws only its area (a hairline stays faint and continuous instead of breaking into dashes).
		float cov = clamp((min(d + 0.5 * pw, 0.5 * cw) - max(d - 0.5 * pw, -0.5 * cw)) / pw, 0.0, 1.0);
		// Cracks shade to 0.82 and the faces are lifted so the mean over the pattern stays 1 (cracks take some 4%
		// of a face, measured over the cells); past a block's size the pattern is gone to its mean.
		const float cov0 = 0.04;
		float kb = tm_rd_clamp(wmax, 1.2);
		float crack_shade = mix(1.0, mix(1.0, mix(0.9, 0.78, open), cov) / (1.0 - 0.18 * cov0), kb);
		// Block steps and crack relief are edges a pixel cannot hold: gone before one spans a crack's width.
		float kc = tm_rd_clamp(wmax, 0.2);
		// Per-block relief and tone for the nearest block and its neighbour across the border. Each block is its own
		// fracture face: a plane at its own tilt (up to some 4 degrees off the slope) through the block's point, so
		// neighbours catch the light differently, as the facets of a broken wall do.
		vec4 b1 = tm_rd_block(q, bc.w, bc.xyz);
		vec4 b2 = tm_rd_block(q, bc2.w, bc2.xyz);
		// Height and tone stay continuous across every border, so no line appears where no crack is (a step there
		// also drew broken dashed lines from the pixel quads' derivatives): across a tight joint the two blocks
		// blend into each other over a crease some 0.25 m wide; on an open crack each block rounds down into it.
		float wx = 0.5 * (1.0 - smoothstep(0.0, max(0.25, 2.0 * pw), d));
		vec4 tight = mix(b1, b2, wx);
		float edge = smoothstep(0.0, max(0.12, 2.0 * pw), d);
		float blk = kc * mix(tight.x, b1.x * edge, open);
		// Tone meets halfway inside an open crack.
		float tone = mix(tight.y, mix(0.5 * (b1.y + b2.y), b1.y, edge), open);
		float rough = tm_rd_clamp(wmax, 0.77) * (tm_rd_noise(q * 1.3) - 0.5) * 0.08 + tm_rd_clamp(wmax, 0.24) * (tm_rd_noise(q * 4.1) - 0.5) * 0.025;
		// Crack relief: the block's edge rounds down into the crack, at most some 34 degrees (depth 0.45 of the lip's
		// width; smoothstep's steepest slope is 1.5 / width). A 6 cm drop over 6 cm tilted the lips to some 56 degrees
		// and, under the near-field slope clamp, up to 76: on a sunlit sea cliff every lip turned from the sun and the
		// open joints drew as black lines. The lip widens with the pixel (2 pixels) so it never aliases.
		float lip = max(0.06, 2.0 * pw);
		float crel = kc * open * (smoothstep(0.0, lip, d) - 1.0) * min(0.06, 0.45 * lip);
		hgt += face * (crel + blk + rough);
		shade = mix(shade, crack_shade * (1.0 + kb * 0.14 * (tone - 0.5)), face);
	}
	if (scree > 0.0) {
		float id = 0.0, se = -0.5;
		float stone = 0.0;
		if (blocks > 0.0) {
			stone_at.x = tm_rd_stone(p, tm_rd_clamp(wmax, 0.18), 0.05, big, chip, warp, id, se);
			stone_at.yz = vec2(id, se);
			stone = blocks * stone_at.x;
		}
		float ks = tm_rd_clamp(wmax, 0.45);
		hgt += scree * ks * stone * TM_RD_STONE_H * tm_rock_detail_scale;
		// Each stone its own tone (fresher and older, lichened faces), mean 1; no darkened rim, which drew the
		// stones' outlines as grooves (paving). The bed between them is shaded by the stones themselves (parallax
		// shadows up close, the normal further off).
		float st_shade = mix(1.0, mix(1.0, 0.8 + 0.4 * id, step(0.0, se)), blocks);
		// Between the stones, a matrix of gravel and fines (talus is poorly sorted: Fuller-like grading, each size
		// filling the gaps of the next, so the clasts stand in a finer bed). Gravel: grit patches a few
		// centimetres across in the bed; fines: grain roughness under a centimetre. Each fades by frequency
		// clamping as the pixel grows, and the gap share comes from the stones' own profile.
		float gap = mix(1.0, 1.0 - smoothstep(0.0, 0.03, se), blocks);
		float kg = tm_rd_clamp(wmax, 0.045);
		float gs = 1.0;
		if (kg > 0.0 && gap > 0.0) {
			// Grit and gravel as noise, not cells: patches of coarser grains standing a little proud of the fines,
			// with no outlines (cells of any kind stamped a pattern of outlined polygons over the bed).
			// Fine noise on coordinates wrapped every 64 m: world positions a kilometre out, times a few dozen per
			// metre, leave a float too few bits for the lattice's fraction and the noise breaks into a grid of dots.
			vec3 pw = mod(p, 64.0);
			float gn = tm_rd_noise(pw * (22.0 / tm_rock_detail_scale) + 17.0);
			float gn2 = tm_rd_noise(pw * (57.0 / tm_rock_detail_scale) + 3.0);
			// Each octave fades by its own period (4.5 and 1.75 cm): past them they beat into rings.
			float k2 = tm_rd_clamp(wmax, 0.0175);
			gn = mix(0.5, gn, kg);
			gn2 = mix(0.5, gn2, k2);
			float gc = smoothstep(0.45, 0.8, 0.6 * gn + 0.4 * gn2);
			float kf = tm_rd_clamp(wmax, 0.0167);
			float fines = kf * (tm_rd_noise(pw * (60.0 / tm_rock_detail_scale)) - 0.5) * 0.004 * tm_rock_detail_scale;
			hgt += scree * gap * (kg * (gc * 0.01 - 0.003) * tm_rock_detail_scale + fines);
			// Grains lighter and darker at random (mean about 1).
			gs = mix(1.0, (0.92 + 0.08 * gc) * (0.88 + 0.24 * gn2) / 0.955, kg);
		}
		shade = mix(shade, mix(1.0, st_shade * mix(1.0, gs, gap), ks), scree);
	}
	return vec2(hgt, shade);
}
// The perturbed normal (surface gradient of the height field) and the shade; past the clamps only the mean is left.
vec3 tm_rock_detail(vec3 p, vec3 n, vec3 sn, float face, float scree, float blocks, vec3 dx, vec3 dy, inout TmRdNear big, inout TmRdNear chip, inout TmRdWarp warp, out float shade, out vec3 stone_at) {
	shade = 1.0;
	stone_at = vec3(0.0, 0.0, -0.5);
	float wmax = max(length(dx), length(dy)) / tm_rock_detail_scale;
	if (face + scree <= 1e-3 || wmax > 0.6) {
		return sn; // every feature has faded to its mean (shade 1, flat)
	}
	// The difference step grows with the pixel, so it never samples across an edge the pixel cannot resolve.
	// Within the pixel: a step wider than it reached across a stone's foot from the bed (or onto the bed from a
	// side) and flipped the normal from pixel to pixel, a saw-tooth fringe along the stones' bases.
	float e = max(0.0015, 0.5 * wmax * tm_rock_detail_scale);
	// The four heights from one call site (see tm_cl_normal): four inlined copies of the joints, stones and gravel.
	vec2 h0 = vec2(0.0);
	vec3 hxyz = vec3(0.0);
	TmRdNear face_n = tm_rd_near_none();
	[[dont_unroll]] for (int i = 0; i < 4; i++) {
		vec3 o = i == 1 ? vec3(1.0, 0.0, 0.0) : (i == 2 ? vec3(0.0, 1.0, 0.0) : (i == 3 ? vec3(0.0, 0.0, 1.0) : vec3(0.0)));
		vec3 st;
		vec2 hh = tm_rd_height(p + o * e, face, scree, blocks, dx, dy, face_n, big, chip, warp, st);
		h0 = i == 0 ? hh : h0;
		stone_at = i == 0 ? st : stone_at;
		hxyz += o * hh.x; // each axis's own sample (no vector indexed by the loop)
	}
	float hx = hxyz.x, hy = hxyz.y, hz = hxyz.z;
	vec3 grad = vec3(hx - h0.x, hy - h0.x, hz - h0.x) / e;
	vec3 sg = grad - n * dot(n, grad);
	// Once a pixel spans more than a few centimetres no detail tilts the normal past about 35 degrees: block edges
	// and crack lips are steeper than that over a few centimetres, and seen at a grazing angle or from afar those
	// slopes turned the normal away from every light, drawing hard black hatching over far faces. Up close the
	// stones keep their steep sides.
	float sgl = length(sg);
	sg *= min(1.0, mix(4.0, 0.7, smoothstep(0.01, 0.05, wmax)) / max(sgl, 1e-6));
	shade = h0.y;
	return normalize(sn - sg);
}
// A scree stone's colour (a factor on the scree's albedo) at p: each block its own grey, light to mid (weathered
// rinds differ), some fresh, paler and cooler breaks, a grain of crystals and pores, and crustose lichen in spots on
// the older blocks (grey-green, now and then yellow-green, as Rhizocarpon); the bed between them keeps its own
// colour. Each feature fades to its mean as the pixel grows past it (wmax, in rock-detail scales).
// stone_at: the stone there, as tm_rock_detail read it for the normal.
vec3 tm_rd_stone_color(vec3 p, float wmax, vec3 stone_at) {
	float ks = tm_rd_clamp(wmax, 0.45);
	if (ks <= 0.0) {
		return vec3(1.25);
	}
	float st = stone_at.x, hid = stone_at.y, se = stone_at.z;
	// The bed: dry fines, paler and a little warmer than the blocks' weathered faces (dust); 1.25 is the mean
	// over blocks and bed, which the far ground keeps once the stones fade.
	const vec3 bed = vec3(1.3, 1.27, 1.2);
	const vec3 mean = vec3(1.25);
	float on = smoothstep(0.0, 0.02, se) * step(1e-3, st);
	if (on <= 0.0) {
		return mix(mean, bed, ks);
	}
	float fresh = step(fract(hid * 7.71), 0.2);
	float tone = fract(hid * 3.37);
	vec3 col = mix(0.75, 1.5, tone) * mix(vec3(1.04, 1.0, 0.94), vec3(0.97, 1.0, 1.04), fract(hid * 19.3));
	col = mix(col, vec3(1.75, 1.78, 1.85), fresh);
	vec3 q = mod(p, 64.0) / tm_rock_detail_scale; // wrapped, as for the grit
	float kg = tm_rd_clamp(wmax, 0.006);
	col *= 1.0 + kg * (tm_rd_noise(q * 140.0) - 0.5) * 0.3 + tm_rd_clamp(wmax, 0.02) * (tm_rd_noise(q * 45.0 + 7.0) - 0.5) * 0.15;
	float kl = tm_rd_clamp(wmax, 0.05);
	float ln = 0.65 * tm_rd_noise(q * 14.0 + hid * 50.0) + 0.35 * tm_rd_noise(q * 38.0 + 11.0);
	float lichen = kl * (1.0 - fresh) * smoothstep(0.62, 0.68, ln) * step(0.35, fract(hid * 13.1));
	vec3 lc = fract(hid * 23.9) < 0.25 ? vec3(1.05, 1.15, 0.55) : vec3(1.1, 1.16, 1.0);
	col = mix(col, lc, lichen);
	return mix(mean, mix(bed, col, on), ks);
}
// Parallax occlusion mapping for the scree's stones (Tatarchuk 2006, Practical parallax occlusion mapping with
// approximate soft shadows), against the procedural stone profile instead of a height texture. The ground's mesh is
// the stones' tops; the gravel bed lies h below it. The view ray v steps down from p until it passes under a stone,
// then refines linearly between the last two steps. Returns the hit's ground position (on the base plane) and its
// depth below the mesh. j is a 0-1 jitter for the steps.
// Then the sun's visibility (sun) from there over the stones: l toward the sun (zero: not marched, 1), soft over a
// penumbra or the pixel sun_e, whichever is wider.
// Both marches, and the bisection between them, are one loop: the cells are searched only when the ray leaves the
// reach of the last search (TmRdNear), in the outer loop, and the inner one steps on the points held, so neighbouring
// rays search together (while-while traversal, Aila and Laine 2009) and the shader holds the stones once.
vec3 tm_rd_pom(vec3 p, vec3 n, vec3 v, float h, float j, float kc, float fp, vec3 l, float sun_e, inout TmRdNear big, inout TmRdNear chip, inout TmRdWarp warp, out float depth, out float sun) {
	float cells = 1.0 / (0.45 * tm_rock_detail_scale);
	float down = max(-dot(v, n), 0.08); // metres of depth per metre along the ray
	vec3 lat = v - n * dot(v, n); // the ray's drift across the plane per metre along it
	// Long enough to reach the bed, but never drifting more than a stone and a half across the plane.
	float t_max = min(h / down, 0.5 * tm_rock_detail_scale / max(length(lat), 1e-4));
	// Steps of at most 3 mm across the ground (or a pixel's footprint, where that is wider) (more the more grazing the view, as Tatarchuk 2006 scales them): a
	// step passing clean over a stone's corner or side drew the bed behind it, a comb of teeth along the stones'
	// outlines, wherever a step spanned more than a side's width.
	int steps = clamp(int(t_max * length(lat) / max(0.003 * tm_rock_detail_scale, fp)) + 8, 12, 96);
	float side = 0.05;
	float t0 = 0.0, d0 = 0.0, s0 = 0.0; // the last sample above the stones: along the ray, its depth, the surface's
	float t1 = 0.0, d1 = 0.0, s1 = 0.0; // and the first below
	float up = dot(l, n), latl = 1.0, st = 1.0, off = 0.0; // the sun's march
	vec3 p0 = p;
	vec3 hit = p;
	depth = 0.0;
	sun = 1.0;
	// The cells' warp turns slowly (its noise spans more than two cells): taken at both ends and the middle of a march
	// and a parabola between, under a pixel from its own value, where three noises a step were half the march's cost.
	vec3 w0 = tm_rd_stone_warp(p * cells, warp), wm = vec3(0.0), w1 = vec3(0.0);
	bool fresh = true;
	int mode = 0; // 0 down the view ray, 1 bisecting, 2 toward the sun, 3 done
	int i = 1;
	[[dont_unroll]] for (int k = 0; k < 160 && mode < 3; k++) {
		if (fresh) {
			fresh = false;
			wm = tm_rd_stone_warp((p0 + lat * (0.5 * t_max)) * cells, warp);
			w1 = tm_rd_stone_warp((p0 + lat * t_max) * cells, warp);
		}
		[[dont_unroll]] for (int m = 0; m < 160; m++) {
			float t = mode == 0 ? t_max * (float(i) - 1.0 + j) / float(steps - 1) : (mode == 1 ? 0.5 * (t0 + t1) : min((float(i) - off + 0.5) * st / latl, t_max));
			float u = t / t_max;
			vec3 q = (p0 + lat * t) * cells + w0 * ((1.0 - u) * (1.0 - 2.0 * u)) + wm * (4.0 * u * (1.0 - u)) + w1 * (u * (2.0 * u - 1.0));
			vec4 a, b;
			float d = mode == 2 ? depth - t * up : t * down; // the ray's depth there
			// The chips stand at most 0.45 of h above the bed. A sample over their tops (and over the penumbra's width, toward
			// the sun) reads the same without them, so their cells are neither searched nor read there (empty space skipped
			// under a bound on the height, as Tevs, Ihrke and Seidel 2008 do with a mip chain of maxima).
			// The bisection reads them always: its last guess needs the surface itself.
			// A penumbra some three times the sun's disc: at the disc's own width a stone's edge falling between two
			// steps cut the shadow's outline into saw teeth.
			float pen = mode == 2 ? max(t * 0.03, sun_e) : 0.0;
			bool chips = kc > 0.0 && (mode == 1 || d + pen >= h * (1.0 - 0.45 * kc));
			if (m == 0) { // the first sample brings the lists here, later ones leave for the outer loop
				tm_rd_near_get(big, q, a, b);
				if (chips) {
					tm_rd_near_get(chip, tm_rd_chip_cells(q), a, b);
				}
			}
			if (tm_rd_near_pick(big, q, a, b) < 0.0 && m > 0) {
				break;
			}
			// tm_rd_stone, on the lists held.
			float se;
			float top = tm_rd_stone1(a, b, 0.55, side, se);
			if (se <= 0.05 && chips) {
				if (tm_rd_near_pick(chip, tm_rd_chip_cells(q), a, b) < 0.0 && m > 0) {
					break;
				}
				top = max(top, 0.45 * kc * tm_rd_stone1(a, b, 0.6, side, se));
			}
			float s = h * (1.0 - top); // the surface's depth there
			i++;
			if (mode == 2) {
				sun = min(sun, smoothstep(-pen, pen, s - d + 0.002 * tm_rock_detail_scale));
				if (i > steps || sun <= 0.0) { // at the end, or in full shadow: no later sample can lighten it
					mode = 3;
					break;
				}
				continue;
			}
			if (d >= s) {
				t1 = t;
				d1 = d;
				s1 = s;
			} else {
				t0 = t;
				d0 = d;
				s0 = s;
			}
			float th = t_max; // the bed, where no step passes under a stone
			if (mode == 0) {
				if (d >= s) {
					// Between the previous step (above) and this one (below): a few bisections first (the stones' steep
					// sides fall within one step, and a single linear guess drew them as stacked layers), then the linear
					// guess between the last two.
					mode = 1;
					i = 0;
					continue;
				}
				if (i <= steps) {
					continue;
				}
			} else {
				if (i < 4) {
					continue;
				}
				th = mix(t0, t1, clamp((s0 - d0) / max((s0 - d0) - (s1 - d1), 1e-5), 0.0, 1.0));
			}
			hit = p + lat * th;
			depth = th * down;
			// On toward the sun.
			vec3 l_lat = l - n * up;
			latl = length(l_lat);
			if (dot(l, l) < 0.5 || up <= 0.02 || depth <= 1e-4 || latl < 1e-3) {
				mode = 3; // no sun, or overhead: the stones shade nothing beside them
				break;
			}
			mode = 2;
			i = 1;
			fresh = true;
			u = th / t_max;
			w0 = w0 * ((1.0 - u) * (1.0 - 2.0 * u)) + wm * (4.0 * u * (1.0 - u)) + w1 * (u * (2.0 * u - 1.0));
			p0 = hit;
			lat = l_lat;
			t_max = min(depth / up, 0.5 * tm_rock_detail_scale / latl);
			kc = 1.0;
			side = 0.15; // sides some 7 cm wide for the shadow, which softens its outline a little more
			// Steps on a lattice fixed in the world along the light (1 cm across the ground), not fractions of each
			// pixel's own ray: neighbouring pixels then sample the stones at the same points, and the shadow's outline no
			// longer breaks into a comb of teeth where a step lands just inside a stone for one pixel and just outside
			// for the next. Half a step out at least: a first sample at the start point itself compared the surface with
			// itself and shadowed it by half, drawing contour lines and a grid of dots wherever the lattice passed near.
			st = 0.01 * tm_rock_detail_scale;
			off = fract(dot(hit, l_lat / latl) / st);
			steps = min(int(ceil(t_max * latl / st)) + 1, 32);
			break;
		}
	}
	// Faded with the stones' height: where the scree thins into soil (a few per cent of a layer's weight) the stones
	// are millimetres tall and show nothing, but their shadow test, whose penumbra and bias do not shrink with them,
	// still cut full shadows into the soil: dark ovals a metre or two across in the raster and path-traced frames.
	sun = mix(1.0, sun, smoothstep(0.1, 0.4, h / (TM_RD_STONE_H * tm_rock_detail_scale)));
	return hit;
}
)";
	}
	// The virtual texture's pages (TerrainVirtualTexture, docs/ideas/terrain-virtual-texture.md): clipmap levels of
	// 64 x 64 pages, each level's window origin and page size in terrain_vt_levels, each page's atlas slot in
	// terrain_vt_indirection. Sampled at the pixel's footprint (its ray cone's ellipse on the ground, projected on the
	// plane the pages lie in) with explicit gradients (van Waveren 2009): the level whose texel spans the ellipse's
	// minor axis (or its major over the anisotropy), blended with the next coarser across the octave (trilinear by
	// two translations, as Far Cry 4's adaptive virtual texture). A level whose page is not baked yet steps coarser;
	// the coarsest covers the world.
	c += R"(
global uniform sampler2D terrain_vt_atlas0 : filter_linear_mipmap_anisotropic, repeat_disable;
global uniform sampler2D terrain_vt_atlas1 : filter_linear_mipmap_anisotropic, repeat_disable;
global uniform sampler2D terrain_vt_atlas2 : filter_linear_mipmap_anisotropic, repeat_disable;
global uniform sampler2D terrain_vt_atlas3 : filter_linear_mipmap_anisotropic, repeat_disable;
global uniform sampler2D terrain_vt_atlas4 : filter_linear_mipmap_anisotropic, repeat_disable;
global uniform sampler2D terrain_vt_atlas5 : filter_linear_mipmap_anisotropic, repeat_disable;
global uniform sampler2D terrain_vt_atlas6 : filter_linear_mipmap_anisotropic, repeat_disable;
global uniform sampler2D terrain_vt_atlas7 : filter_linear_mipmap, repeat_disable; // the relief: (metres / 0.5) + 0.5 (TerrainVirtualTexture::RELIEF_RANGE)
global uniform sampler2D terrain_vt_side_hash : filter_nearest, repeat_disable;
global uniform sampler2D terrain_vt_indirection : filter_nearest, repeat_disable;
global uniform sampler2D terrain_vt_levels : filter_nearest, repeat_disable;
global uniform vec4 terrain_vt_params; // x level 0's texel (m) over the 3D resolution scale, y levels, z the atlas's size (texels), w 1 when ready, 2 with the next coarser page read where one is missing
global uniform vec4 terrain_vt_sun; // xyz toward the sun the pages' ledge horizons are baked for, w 1 once every page holds one
global uniform vec4 terrain_vt_params2; // x the anisotropy the pages' borders allow, y the cosine of the steepest face read from pages, z 1 when the pages are block compressed, w 1 with side pages + 2 with page feedback

// A side page's slot from the hash table (open addressing, 8 linear probes, as TerrainVirtualTexture builds it);
// -1 when not resident. Entries: lateral, height and slab index; a = slot + 4096 (level * 4 + side), -1 empty.
int tm_vt_side_slot(int p_level, int p_side, ivec3 p_page) {
	uint h = (uint(p_page.x) * 73856093u) ^ (uint(p_page.y) * 19349663u) ^ (uint(p_page.z) * 83492791u) ^ (uint(p_level * 4 + p_side) * 2654435761u);
	h ^= h >> 13u;
	h *= 1540483477u;
	h ^= h >> 15u;
	float tag = float(p_level * 4 + p_side);
	for (int j = 0; j < 8; j++) {
		uint idx = (h + uint(j)) & 4095u;
		vec4 e = texelFetch(terrain_vt_side_hash, ivec2(int(idx & 63u), int(idx >> 6u)), 0);
		if (e.a < 0.0) {
			return -1;
		}
		if (e.xyz == vec3(p_page) && floor(e.a / 4096.0) == tag) {
			return int(e.a - tag * 4096.0);
		}
	}
	return -1;
}

// The page of level p_level at p_wp if resident: the slot's uv, the virtual-to-atlas scale and, on a side page, its
// expected depth (the bake's 3.b at this point). The coarser octave is the atlas's second mip (the hardware's
// trilinear filter), not another page. p_side -1: the pages from above through the clipmap; 0 to 3: +x, -x, +z, -z
// side pages.
bool tm_vt_find(int p_side, int p_level, vec3 p_wp, out vec2 r_uv, out float r_scale, out float r_depth) {
	r_uv = vec2(0.0);
	r_scale = 0.0;
	r_depth = 0.0;
	if (p_level >= int(terrain_vt_params.y)) {
		return false;
	}
	vec4 lv = texelFetch(terrain_vt_levels, ivec2(p_level, 0), 0);
	vec2 slot = vec2(-1.0);
	vec2 f = vec2(0.0);
	if (p_side < 0) {
		vec2 pg = (p_wp.xz - lv.xy) / lv.z;
		vec2 pf = floor(pg);
		ivec2 idx = ivec2(pf);
		if (idx.x >= 0 && idx.y >= 0 && idx.x < 64 && idx.y < 64) {
			vec4 e = texelFetch(terrain_vt_indirection, ivec2(idx.x, idx.y + p_level * 64), 0);
			if (e.b > 0.5) {
				slot = floor(e.rg * 255.0 + 0.5);
				// The page's rows run toward -z: the bake camera looks down with its up along -z.
				f = pg - pf;
				f.y = 1.0 - f.y;
				// Folded back and forth, not wrapped: a jump from 1 to 0 filters to values between that match no height,
				// so every contour line at a wrap ran the blend per pixel.
				r_depth = 1.0 - abs(2.0 * fract(p_wp.y / (2.0 * lv.z * (272.0 / 256.0))) - 1.0);
			}
		}
	} else {
		// Lateral (z on the x sides, x on the z sides), height, slab (along the side's axis) in pages. The bake
		// camera's right is up x its back (the side's normal): -z, +z, +x, -x; its rows run up.
		vec3 q = p_wp / lv.z;
		vec3 qs = p_side < 2 ? q.zyx : q.xyz;
		vec3 pf = floor(qs);
		int sl = tm_vt_side_slot(p_level, p_side, ivec3(pf));
		if (sl >= 0) {
			int pages = int(terrain_vt_params.z) / 272;
			slot = vec2(float(sl % pages), float(sl / pages));
			f = qs.xy - pf.xy;
			f.x = (p_side == 0 || p_side == 3) ? 1.0 - f.x : f.x;
			// The camera sits on the slab's outer face, a border out: the face's distance from it over the slot's
			// width.
			float b = 8.0 / 256.0;
			float d = (p_side == 0 || p_side == 2) ? (pf.z + 1.0 + b) - qs.z : qs.z - (pf.z - b);
			r_depth = d * (256.0 / 272.0);
		}
	}
	if (slot.x < 0.0) {
		return false;
	}
	r_uv = (slot * 272.0 + 8.0 + f * 256.0) / terrain_vt_params.z;
	r_scale = 256.0 / (lv.z * terrain_vt_params.z);
	return true;
}

// The page key a pixel at p_wp wants at level p_level, for the GPU page feedback (PAGE_FEEDBACK, read back by
// TerrainVirtualTexture): its 64-bit key (TerrainVirtualTexture::_key / _side_key, high word first) with the level
// + 1 in the top 4 bits, so 0 is no request. None for the coarsest level (always resident).
uvec2 tm_vt_key(int p_side, int p_level, vec3 p_wp) {
	if (p_level < 0 || p_level >= int(terrain_vt_params.y) - 1) {
		return uvec2(0u);
	}
	float ps = texelFetch(terrain_vt_levels, ivec2(p_level, 0), 0).z;
	uint l1 = uint(p_level + 1) << 28u;
	if (p_side < 0) {
		ivec2 pg = ivec2(floor(p_wp.xz / ps));
		uint x = uint(pg.x) & 0xFFFFFFFu;
		uint z = uint(pg.y) & 0xFFFFFFFu;
		return uvec2(l1 | (x >> 4u), (x << 28u) | z);
	}
	vec3 q = p_wp / ps;
	vec3 qs = p_side < 2 ? q.zyx : q.xyz;
	ivec3 pg = ivec3(floor(qs));
	uint a = uint(pg.x) & 0x7FFFFu;
	uint b = uint(pg.y) & 0x7FFFFu;
	uint s = uint(pg.z) & 0x7FFFFu;
	return uvec2(l1 | (uint(p_side + 1) << 25u) | (a << 6u) | (b >> 13u), (b << 19u) | s);
}

// The page at the pixel's footprint, in the bake's four layers: the level at the floor of the footprint's log2, read
// once per atlas with the hardware's trilinear filter between the page and its second mip (id Tech 5; Call of
// Duty's terrain keeps 2 mips in its physical textures). Its 8-texel borders hold the 8x anisotropic footprint.
// Compressed (params2.z 1): atlas 0 is BC3 (albedo's root, roughness), the others BC5 pairs (normal x z; porosity,
// baked; rock, scree; sand, bare; gully, till; depth, ledge horizon). Uncompressed, atlases 1 to 6 are the bake's layers 1,
// 1, 2, 2, 3, 3 and each second pair is the layer's .ba.
// The footprint in a page's own axes (u, v): from above x and -z; a side page its right and up.
void tm_vt_axes(int p_side, vec3 p_dx, vec3 p_dy, out vec2 r_dx, out vec2 r_dy) {
	if (p_side < 0) {
		r_dx = vec2(p_dx.x, -p_dx.z);
		r_dy = vec2(p_dy.x, -p_dy.z);
	} else {
		float sg = (p_side == 0 || p_side == 3) ? -1.0 : 1.0;
		r_dx = vec2(sg * (p_side < 2 ? p_dx.z : p_dx.x), p_dx.y);
		r_dy = vec2(sg * (p_side < 2 ? p_dy.z : p_dy.x), p_dy.y);
	}
}

// The page shader's report on the ground under a pixel, in the same feedback (level field 15, no page's): its 16 m cell,
// and p_need: 0 its page served it, 1 its page is missing for now, 2 it needs the blend for good (scree in parallax,
// moraine stones, prints), 3 its page holds another face, 4 no ground baked there; + 8 from the path tracer. With
// TERRAIN_VT_STATS 2 is told apart: 2 scree, stones or the ledges of the patch round a character, 5 the patch round a character (patch_pages off), 6 pressed, dug or
// wet ground on it, 7 too steep for a page from above.
// p_page: from the page shader (level field 14), which draws the pixel whatever it says; else (15) from the full one. From
// the path tracer 14 is a camera hit the short shader left, drawn from its page and what lies on it.
uvec2 tm_vt_report(int p_need, bool p_page, vec3 p_wp) {
	ivec2 pg = ivec2(floor(p_wp.xz / 16.0));
	uint x = uint(pg.x) & 0xFFFFFFFu;
	uint z = uint(pg.y) & 0xFFFFFFFu;
	return uvec2(((p_page ? 14u : 15u) << 28u) | (uint(p_need) << 24u) | (x >> 4u), (x << 28u) | z);
}

// For the statistics: a report from the ground round a character, whose hits take the short way through vertex(). The bit
// under the page's sign, which equals it in any world under 500,000 km.
uvec2 tm_vt_report_patch(uvec2 p_report, bool p_patch) {
	return uvec2(p_report.x, p_patch ? p_report.y ^ (1u << 26u) : p_report.y);
}

// For the statistics too: a hit the path tracer's short shader drew itself, from a page that is not its own. The same bit of x.
uvec2 tm_vt_report_short(uvec2 p_report, bool p_short) {
	return uvec2(p_short ? p_report.x ^ (1u << 22u) : p_report.x, p_report.y);
}

const int TM_VT_TAPS = 5;
// Pages whose texel (m) is finer than the stones of the scree need to be seen in parallax hold the scree without them: the
// shader that reads such a page adds the stones to it, at the pixel (fragment(), "Rock joints and loose stones"). 1 there.
float tm_vt_stones_apart(float p_texel) {
	return TM_STONES_APART;
}
// Down to this upward part of the normal (72 degrees) a side's hidden face reads the page from above: a texel there
// spans 1 / 0.31 of itself down the slope, inside the 4 texels its height is compared to.
const float TM_VT_ABOVE_NY = 0.31;

// p_side as tm_vt_find; p_dx and p_dy the footprint's world axes. r_key: the page wanted (tm_vt_key), resident or not.
// p_above: where a side's page holds another face than the pixel's (a ledge or a ridge in front of it in the slab), the
// page from above is read instead if it holds this one, at the same footprint: ground is a height over the plan, so
// only what lies under an overhang is hidden from there. Choosing the view that sees a face by a depth test is
// projective texturing's (Debevec et al. 1998). Not for faces too steep for the texels from above.
// p_coarser (path-traced diffuse bounces only): a page not resident at the footprint's level gives way to the next
// coarser one, a side page's to the pages from above, down to the coarsest level (always resident), instead of the
// blend per pixel. A bounce's footprint is already a ray cone's (RAY_PATH_FOOTPRINT), far wider than a page texel
// near the camera: the coarser page only blurs what the bounce blurs anyway (Assassin's Creed Shadows shades its
// terrain hits from a world-space atlas round the camera, Advances 2025; Unreal swaps in cheaper hit materials with
// its Ray Tracing Quality Switch).
// p_any (no blend per pixel to fall back on): no anisotropy or depth refusal, unbaked texels taken, coarser pages
// down to the coarsest; a slightly wrong page beats the material's defaults.
// p_retry (the raster's page shader): the reads of the full shader first, exactly; only where it would run the blend, a
// second try as p_any does. r3.a is then why the first one failed (else 0).
bool tm_vt_sample(int p_side, bool p_depth, bool p_above, bool p_coarser, bool p_any, bool p_retry, vec3 p_wp, vec3 p_dx, vec3 p_dy, out vec4 r0, out vec4 r1, out vec4 r2, out vec4 r3, out uvec2 r_key, out int r_side, out float r_bare) {
	r_bare = 0.0;
	r_key = uvec2(0u);
	r_side = p_side;
	vec2 dx, dy;
	tm_vt_axes(p_side, p_dx, p_dy, dx, dy);
	float la = length(dx);
	float lb = length(dy);
	// Footprints more anisotropic than the pages' borders allow (terrain_vt_params2.x, at most 7.5 for 8-texel
	// borders: the hardware filter would reach into the next slot's page, thin dark seams) take several reads along
	// the long axis, each within the borders (footprint assembly: Schilling et al. 1996, McCormack et al. 1999), so
	// the level still follows the short axis. TM_VT_TAPS reads cover the footprint's own limit (20:1, tm_dpy).
	float an = max(terrain_vt_params2.x, 1.0);
	bool above = p_above && p_side >= 0 && !p_any && !p_coarser;
	int taps = p_any || p_coarser ? 1 : int(clamp(ceil(max(la, lb) / max(an * min(la, lb), 1e-12)), 1.0, float(TM_VT_TAPS)));
	float fp = max(min(la, lb), max(la, lb) / (an * float(taps)));
	float lf = max(log2(max(fp, 1e-9) / terrain_vt_params.x), 0.0);
	r_key = tm_vt_key(p_side, int(floor(lf)), p_wp);
	// The footprint's own level not resident (still baking, or more pages wanted than the atlas holds): the next coarser
	// page (rendering/terrain/virtual_texture/next_coarser, terrain_vt_params.w 2), whose texels are the second mip the
	// filter already mixes in; else the blend per pixel, never a blurrier page (bounces: any coarser page, above).
	bool next = terrain_vt_params.w > 1.5;
	// p_any: a side page whose texels here hold no face that picks its side (the side bake discards the others and
	// leaves them cleared to zero) gives way to the pages from above, which hold every point of the ground. Taking
	// those empty texels made pages-only bounces read black ground (PC, 9 Dec: shaded ground 17% darker than with the
	// blend).
	// A footprint wider than the coarsest level's texel (a bounce's: RAY_PATH_FOOTPRINT is the hit's distance after a
	// diffuse scatter, so most bounce hits) reads the coarsest level, always resident, through its second mip: past
	// it there is no level to find, and pages-only bounces, with no blend to fall back on, read black ground (PC,
	// 9 Dec: shaded ground 17% darker than with the blend). Primary pixels keep their blend there.
	bool coarser = p_coarser || p_any;
	int levels = int(terrain_vt_params.y);
	bool any = p_any;
	int lv0 = coarser ? min(int(floor(lf)), levels - 1) : int(floor(lf));
	int lv = lv0;
	int side = p_side;
	float bc = terrain_vt_params2.z;
	float inv_taps = 1.0 / float(taps);
	vec3 rx = la > lb ? p_dx * inv_taps : p_dx; // one read's share of the footprint
	vec3 ry = la > lb ? p_dy : p_dy * inv_taps;
	vec3 along = la > lb ? p_dx : p_dy;
	r0 = r1 = r2 = r3 = vec4(0.0);
	float why = 3.0;
	float why0 = 0.0;
	float held = 0.0;
	int tap = 0;
	// One loop and one copy of the page's lookup and reads (each copy is inlined): a step finds and reads one of the
	// footprint's reads, or moves on to a coarser level or the pages from above.
	[[dont_unroll]] for (int it = 0; it < 2 * 16 + 5 * TM_VT_TAPS + 1; it++) {
		if (tap >= taps) {
			if (above && why == 2.0 && held < 0.5 * float(taps)) {
				// The first try again from the start, over the page from above.
				above = false;
				side = -1;
				tm_vt_axes(side, p_dx, p_dy, dx, dy);
				float ua = length(dx);
				float ub = length(dy);
				taps = int(clamp(ceil(max(ua, ub) / max(an * min(ua, ub), 1e-12)), 1.0, float(TM_VT_TAPS)));
				lf = max(log2(max(max(min(ua, ub), max(ua, ub) / (an * float(taps))), 1e-9) / terrain_vt_params.x), 0.0);
				lv0 = int(floor(lf));
				lv = lv0;
				r_key = tm_vt_key(side, lv, p_wp);
				inv_taps = 1.0 / float(taps);
				rx = ua > ub ? p_dx * inv_taps : p_dx;
				ry = ua > ub ? p_dy : p_dy * inv_taps;
				along = ua > ub ? p_dx : p_dy;
				why = 3.0;
				held = 0.0;
				tap = 0;
				r0 = r1 = r2 = r3 = vec4(0.0);
				r_bare = 0.0;
				continue;
			}
			if (!p_retry || any || held >= 0.5 * float(taps)) {
				break;
			}
			// The second try, one read over a footprint the borders hold.
			any = true;
			coarser = true;
			why0 = why;
			taps = 1;
			tap = 0;
			held = 0.0;
			inv_taps = 1.0;
			rx = p_dx;
			ry = p_dy;
			r0 = r1 = r2 = r3 = vec4(0.0);
			r_bare = 0.0;
			lf = max(log2(max(max(min(la, lb), max(la, lb) / an), 1e-9) / terrain_vt_params.x), 0.0);
			lv0 = min(int(floor(lf)), levels - 1);
			lv = lv0;
			side = p_side;
		}
		vec2 uv;
		float sc, dep;
		if (!tm_vt_find(side, lv, p_wp + along * ((float(tap) + 0.5) * inv_taps - 0.5), uv, sc, dep)) {
			why = 1.0;
			if (!coarser) {
				if (next && lv == lv0 && lv0 + 1 < levels) {
					lv++; // its page is not resident: the next coarser one, if that is
					continue;
				}
				lv = lv0;
				tap++; // over a page not resident: this read is left out
			} else if (lv + 1 < levels) {
				lv++;
			} else if (side >= 0) {
				side = -1;
				lv = lv0;
			} else {
				break;
			}
			continue;
		}
		tm_vt_axes(side, rx, ry, dx, dy);
		vec2 gx = dx * sc;
		vec2 gy = dy * sc;
		// Texels with no ground under them (the page's edge past the landscape, a side page's empty sky or faces of
		// another side) are not baked: every layer was cleared to zero there, so the filtered values are the baked
		// ones times the baked share (as premultiplied alpha), divided back out below. A read mostly off the baked
		// texels is left out.
#if CURRENT_RENDERER == RENDERER_MOBILE
		vec4 a0 = textureGrad(terrain_vt_atlas0, uv, gx, gy);
		float cov = a0.a;
#else
		vec4 a1 = textureGrad(terrain_vt_atlas1, uv, gx, gy);
		vec2 a2 = textureGrad(terrain_vt_atlas2, uv, gx, gy).rg;
		float cov = mix(a1.a, a2.g, bc);
#endif
		if (cov < (any && side < 0 ? 1e-3 : 0.5)) {
			if (any && side >= 0) {
				side = -1;
				lv = lv0;
			} else {
				tap++;
				lv = coarser ? lv : lv0;
			}
			continue;
		}
		tap++;
		lv = coarser ? lv : lv0; // the next read starts at its own level again
		float hz = 0.0;
#if CURRENT_RENDERER == RENDERER_MOBILE
		vec4 d0 = textureGrad(terrain_vt_atlas4, uv, gx, gy);
#endif
		if (side >= 0 || p_depth || (p_side >= 0 && !any && !coarser)) {
			// A side page holds the first face its camera met in the slab: another face of the slab (behind it, or a
			// ridge in front) reads a depth that is not its own and keeps the blend per pixel. From above (the relief's
			// ledges, a side's hidden face) the height, folded over the slot's width. 4 texels' tolerance (8-bit depth, BC error, the
			// filter's footprint on a tilted face).
#if CURRENT_RENDERER == RENDERER_MOBILE
			float off = abs(d0.b / cov - dep);
#else
			vec4 d0 = textureGrad(terrain_vt_atlas6, uv, gx, gy);
			float off = abs(mix(d0.b, d0.r, bc) / cov - dep);
#endif
			off *= 272.0;
			if (off > 4.0 && !any) {
				why = 2.0;
				continue;
			}
#if CURRENT_RENDERER == RENDERER_MOBILE
			hz = d0.a;
#else
			hz = mix(d0.a, d0.g, bc);
#endif
		}
#if CURRENT_RENDERER == RENDERER_MOBILE
		// Five atlases, not seven: the roughness rides with the porosity, the rest four channels to a block.
		vec2 n2 = textureGrad(terrain_vt_atlas1, uv, gx, gy).rg;
		vec4 a2 = textureGrad(terrain_vt_atlas2, uv, gx, gy);
		a2.rg = mix(a2.ba, a2.rg, bc);
		r0 += vec4(a0.rgb, a2.r);
		r1 += vec4(n2, a2.g, cov);
		r2 += textureGrad(terrain_vt_atlas3, uv, gx, gy);
		r3 += vec4(d0.rg, hz, 0.0);
#else
		vec4 a3 = textureGrad(terrain_vt_atlas3, uv, gx, gy);
		vec2 a4 = textureGrad(terrain_vt_atlas4, uv, gx, gy).rg;
		r0 += textureGrad(terrain_vt_atlas0, uv, gx, gy);
		r1 += vec4(a1.rg, mix(a1.b, a2.r, bc), cov);
		r2 += vec4(a3.rg, mix(a3.ba, a4, bc));
		r3 += vec4(textureGrad(terrain_vt_atlas5, uv, gx, gy).rg, hz, 0.0);
#endif
		held += 1.0;
		r_bare += tm_vt_stones_apart(1.0 / (sc * terrain_vt_params.z));
	}
	r_side = side;
	// Fewer than half the reads: the blend per pixel. a: why not (the debug view): 1 the level not resident, 2 another
	// face's depth, 3 not baked there.
	if (held < 0.5 * float(taps)) {
		r3 = vec4(0.0, 0.0, 0.0, why);
		return false;
	}
	r_bare /= held;
	float k = 1.0 / r1.a;
	r0 *= k;
	r1 *= k;
	r2 *= k;
	r3 *= k; // b: the ledges' horizon toward the sun
	r3.a = why0;
	return true;
}

// The page's normal, from its two stored components, in world space.
vec3 tm_vt_normal(vec2 p_stored, int p_side) {
	vec2 vt_n = p_stored * 2.0 - 1.0;
	// In the page's own axes: the component toward its camera is never negative there, so no sign is stored (one
	// filtered over a ledge's lip came out wrong for the texel between, a black pixel under the sun).
	float vt_nz = sqrt(max(1.0 - dot(vt_n, vt_n), 0.0));
	return normalize(p_side < 0 ? vec3(vt_n.x, vt_nz, vt_n.y) : (p_side < 2 ? vec3(p_side == 0 ? vt_nz : -vt_nz, vt_n.y, vt_n.x) : vec3(vt_n.x, vt_n.y, p_side == 2 ? vt_nz : -vt_nz)));
}

// The layer blend's relief at p_wp in metres off the undisplaced ground (the bake's BAKE_OUTPUT4, atlas 7), filtered
// to p_fp metres: the level whose texel spans p_fp (finer levels hold detail the spacing cannot carry, which would
// crawl as the dicing moves; NVIDIA's forest demo reads its displacement at the same footprint), blended toward the
// next octave by the atlas's second mip; a level not resident there gives way to coarser ones (the coarsest always
// is), so relief fades in rather than popping from flat. 0 without pages.
float tm_vt_displacement(vec3 p_wp, float p_fp) {
	if (terrain_vt_params.w < 0.5) {
		return 0.0;
	}
	float lf = max(log2(max(p_fp, 1e-9) / terrain_vt_params.x), 0.0);
	int levels = int(terrain_vt_params.y);
	vec2 uv;
	float sc, dep;
	for (int lv = min(int(floor(lf)), levels - 1); lv < levels; lv++) {
		if (tm_vt_find(-1, lv, p_wp, uv, sc, dep)) {
			return (textureLod(terrain_vt_atlas7, uv, clamp(lf - float(lv), 0.0, 1.0)).r - 0.5) * 0.5;
		}
	}
	return 0.0;
}
)";
	// Where the path tracer re-runs vertex() at a hit (IN_RAY_TRACING; its captures run it with that false) it keeps the
	// varyings alone, VERTEX and NORMAL being the traced surface's own: whatever only displaces is left out there.
	// GroundSurface3D's patch has no CUSTOM data and takes the landscape's from its maps below: not reading it leaves its four
	// fetches out of a path traced hit.
	const String no_custom = ground_deform_enabled ? "ground_deform_patch ? vec4(0.0) : " : "";
	c += "\nvoid vertex() {\n\tvec4 land_custom2 = " + no_custom + "CUSTOM2;\n\tvec4 land_custom3 = " + no_custom + "CUSTOM3;\n\ttm_cl_p = " + no_custom + "CUSTOM0;\n\ttm_cl_n = " + no_custom + "CUSTOM1;\n\ttm_cl_kj = land_custom2.x;\n\ttm_proj_n = land_custom2.yzw;\n";
	// The cliff and bank relief's displacement fades with distance as its normals do in the pixel stage (cl_eta: the
	// thinnest spacing, 2.4 m, from 8 pixels down to 4): the vertex eases back to the undisplaced point Landscape3D
	// gives in CUSTOM3 (LEADR filtering of a displacement, Dupuy et al. 2013; vertex morphing as in Activision's
	// Advances 2023 terrain). With the normals alone faded, the lips left in the mesh still drew a fine horizontal
	// hatch on far faces through their shadows and occlusion. The distance is the camera's in every pass (shadow
	// passes too: MAIN_CAM_INV_VIEW_MATRIX), its pixels per metre from Landscape3D (terrain_bank_relief.zw).
	c += R"(	if (!IN_RAY_TRACING && land_custom3.w > 0.5 && terrain_bank_relief.z > 0.0) {
		vec3 rf_w = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz;
		float rf_fp = IN_BAKE_PASS ? 2.0 / (abs(PROJECTION_MATRIX[1][1]) * VIEWPORT_SIZE.y) : (terrain_bank_relief.w > 0.5 ? 1.0 / terrain_bank_relief.z : distance(rf_w, MAIN_CAM_INV_VIEW_MATRIX[3].xyz) / terrain_bank_relief.z);
		float rf_eta = 1.0 - smoothstep(0.3, 0.6, rf_fp);
		if (rf_eta < 1.0) {
			VERTEX = mix(land_custom3.xyz, VERTEX, rf_eta);
			NORMAL = normalize(mix(CUSTOM1.xyz, NORMAL, rf_eta));
		}
	}
)";
	// Terracettes on the landscape's mesh (CUSTOM3 its undisplaced point in the chunk's own space, CUSTOM1 the
	// heightfield normal; CUSTOM0 is that point in landscape space, which MODEL_MATRIX would offset twice), filtered to
	// twice its vertex spacing (and wider with distance, where coarser levels draw): narrower, a grid of a metre or so
	// sampled each 3 m step at two or three vertices and drew them as a sawtooth along contours across its diagonals.
	c += R"(	tm_tc_p = vec4(0.0);
	tm_tc_g = vec2(0.0);
	if (terrain_bank_relief.y > 0.0 && land_custom3.w > 0.5 && dot(tm_cl_n.xyz, tm_cl_n.xyz) > 0.5) {
		vec3 tc_p = (MODEL_MATRIX * vec4(land_custom3.xyz, 1.0)).xyz;
		vec3 tc_n = normalize(mat3(MODEL_MATRIX) * tm_cl_n.xyz);
		vec2 tc_g = -tc_n.xz / max(tc_n.y, 0.05);
		tm_tc_p = vec4(tc_p, 1.0);
		tm_tc_g = tc_g;
		if (!IN_RAY_TRACING) {
			float tc_w = 2.0 * max(terrain_cliff_relief.y > 0.0 ? terrain_cliff_relief.y : 1.0, (IN_BAKE_PASS ? 2.0 / (abs(PROJECTION_MATRIX[1][1]) * VIEWPORT_SIZE.y) * terrain_bank_relief.z : distance(tc_p, MAIN_CAM_INV_VIEW_MATRIX[3].xyz)) / 64.0);
			float tc_o = tm_terracette(tc_p, tc_g, tc_w).x;
			VERTEX += inverse(mat3(MODEL_MATRIX)) * vec3(0.0, tc_o, 0.0);
		}
	}
)";
	if (ground_deform_enabled) {
		// Prints in the ground (GroundSurface3D): the terrain sinks under the printed patch, and the patch, drawn
		// with a copy of this material, takes the printed surface.
		// Not in the virtual texture's pages: they hold the ground where it lies, or every page baked near a character
		// would hold ground sunk by the skirt, whose depth matches nothing there.
		// At a path traced hit the landscape's varyings do not read VERTEX, and the patch's only its place in the world:
		// as ground_deform_vertex() has it, without its normal and the inverse of MODEL_MATRIX.
		c += R"(	if (!IN_BAKE_PASS && !IN_RAY_TRACING) {
		ground_deform_vertex(MODEL_MATRIX, VERTEX, NORMAL, TANGENT, BINORMAL);
	}
	vec3 gd_w = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz;
	if (IN_RAY_TRACING && ground_deform_patch && ground_deform_rect.z > 0.0) {
		gd_w.y = ground_deform_top(gd_w.xz) - 0.05 * (1.0 - ground_deform_lowered(gd_w.xz));
		if (ground_ripple_rect.z > 0.0) {
			gd_w.y += ground_ripple(gd_w.xz);
		}
	}
)";
		// Read, so the path tracer counts the parameter among what its capture depends on (GroundSurface3D bumps it
		// when the field's texture is rewritten in place, which alone recaptures nothing).
		c += "\tVERTEX.y += 0.0 * ground_deform_serial;\n";
		// The near patch takes the terracettes at its own grid, from the landscape's heightfield normal as the
		// landscape does (the patch's own follows prints).
		c += R"(	if (ground_deform_patch && terrain_bank_relief.y > 0.0 && terrain_cliff_relief.y > 0.0 && ground_deform_rect.z > 0.0) {
		vec3 tc_p = gd_w;
		vec3 tc_n = tm_cl_land_n(tc_p.xz);
		vec2 tc_g = -tc_n.xz / max(tc_n.y, 0.05);
		tm_tc_p = vec4(tc_p, 1.0);
		tm_tc_g = tc_g;
		if (!IN_RAY_TRACING) {
			float tc_o = tm_terracette(tc_p, tc_g, 2.0 * max(ground_deform_rect.w, 0.05)).x;
			VERTEX += inverse(mat3(MODEL_MATRIX)) * vec3(0.0, tc_o, 0.0);
		}
	}
)";
		// The patch carries no relief data of its own, so it takes the landscape's here: the same face weight, scale
		// and offset as Landscape3D::_cliff_point, its vertices pushed out as the landscape's are, and CUSTOM0 /
		// CUSTOM1's data for the pixel normal and ledge shadows. Without it the patch drew smooth faces near the camera over relief cliffs.
		// Landscape space is world space here (as for the stand map).
		// And the landscape under the patch steps back into the face as well as down: its relief is linear between
		// vertices a metre or so apart while the patch follows it closely, so it stood out of the patch on the ledges
		// and shaded the patch from the sun (dark faces near the camera).
		c += R"(	if (!IN_RAY_TRACING && !IN_BAKE_PASS && !ground_deform_patch && CUSTOM0.w + CUSTOM1.w > 0.0 && ground_deform_rect.z > 0.0) {
		float cl_lw = ground_deform_lowered((MODEL_MATRIX * vec4(VERTEX, 1.0)).xz);
		vec2 cl_mh = CUSTOM1.xz;
		if (cl_lw > 0.0 && dot(cl_mh, cl_mh) > 1e-8) {
			VERTEX -= vec3(cl_mh.x, 0.0, cl_mh.y) * inversesqrt(dot(cl_mh, cl_mh)) * (1.5 * (CUSTOM0.w + CUSTOM1.w) * cl_lw);
		}
	}
)";
		c += R"(	if (ground_deform_patch && terrain_cliff_relief.x > 0.0 && ground_deform_rect.z > 0.0) {
		vec3 cl_w = IN_RAY_TRACING ? gd_w : (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz; // with the terracettes
		if (terrain_cliff_relief.y > 0.0) {
			tm_proj_n = tm_cl_land_cn(cl_w.xz); // as tm_cl_n: the patch is only moved, never turned or scaled
		}
		// The landscape's own heightfield normal (its grid's ENO normals): the patch's over one field texel is
		// steeper next to a cliff's top and foot, so it put relief on faces the landscape leaves plain.
		vec3 cl_nw = terrain_cliff_relief.y > 0.0 ? tm_cl_land_n(cl_w.xz) : vec3(0.0, 1.0, 0.0);
		float cl_ml = length(cl_nw.xz);
		vec2 cl_wts = terrain_cliff_relief.y > 0.0 ? tm_cl_weights_at(cl_w.xz) : vec2(0.0);
		float cl_wt = cl_wts.x;
		float cl_wb = cl_wts.y;
		// The pixel's layers go by it too: by the patch's own normal, the wall of a print in level soil is steep enough for
		// bare rock.
		if (terrain_cliff_relief.y > 0.0) {
			tm_cl_n = vec4(cl_nw, 0.0);
		}
		if (cl_ml > 1e-4 && (cl_wt > 0.0 || (cl_wb > 0.0 && terrain_bank_relief.x > 0.0))) {
			vec3 cl_p = cl_w;
			vec3 cl_m = vec3(cl_nw.x, 0.0, cl_nw.z) / cl_ml;
			vec3 cl_k = vec3(terrain_cliff_relief.x * cl_wt, terrain_bank_relief.x * cl_wb, terrain_cliff_relief.x * cl_wt);
			// A hit eases them where it reads them, in the blend per pixel: eleven samples of the relief. The ledges' shadow
			// after the blend, which never runs path traced (sun_direction() is zero), would read them uneased.
			if (!IN_RAY_TRACING) {
				cl_k.xy = tm_cl_scale(cl_p, cl_k.xy, cl_ml / max(cl_nw.y, 1e-3), cl_m);
			}
			tm_cl_p = vec4(cl_p, cl_k.x);
			tm_cl_n = vec4(cl_nw, cl_k.y);
			tm_cl_kj = cl_k.z;
			if (!IN_RAY_TRACING) {
				mat4 cl_inv = inverse(MODEL_MATRIX);
				VERTEX = (cl_inv * vec4(cl_w + cl_m * tm_cl_disp(cl_p, cl_k, cl_ml / max(cl_nw.y, 1e-3)), 1.0)).xyz;
				// The vertex normal from the displaced surface around it, as the landscape's (the shadow map's normal
				// bias and the triangles' own lighting go by it).
				// A pass that keeps only depth has no use for it (but to push scanned relief out along).
				if (!IN_DEPTH_ONLY_PASS || DISPLACEMENT_SPACING > 0.0) {
					NORMAL = normalize(transpose(mat3(cl_inv)) * tm_cl_normal(cl_p, cl_nw, cl_k, 0.3));
				}
			}
		}
	}
)";
	}
	if (relief_displacement) {
		c += R"(	// The layers' scanned relief (docs/ideas/tessellated-displacement.md, "Terrain displacement"): on dice draws
	// (DISPLACEMENT_SPACING > 0: the path tracer's captures and raster's dice meshes alike), the pages' relief at the
	// dice spacing, along the normal. The mesh's own vertices (a metre or so apart) cannot carry centimetre relief,
	// so undiced draws keep none; faces steeper than the pages from above hold keep the cliff relief alone. The
	// normal stays the undisplaced one: the scans' normal maps already shade this relief.
	if (!IN_BAKE_PASS && DISPLACEMENT_SPACING > 0.0) {
		vec3 dp_w = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz;
		vec3 dp_n = normalize(mat3(MODEL_MATRIX) * (dot(CUSTOM1.xyz, CUSTOM1.xyz) > 0.5 ? CUSTOM1.xyz : NORMAL));
		if (dp_n.y > terrain_vt_params2.y) {
			DISPLACEMENT = tm_vt_displacement(dp_w, DISPLACEMENT_SPACING);
		}
	}
)";
	}
	c += "}\n";
	c += R"(
void fragment() {
	vec3 wp = (INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xyz;
	// Bounce level of detail (docs/ideas/pt-bounce-cost.md): past a diffuse bounce the path tracer's sample stands
	// for RAY_PATH_FOOTPRINT of ground, so every footprint below is at least that and the detail fades to its mean as it
	// does from afar. 0 on camera rays and after a mirror or glossy scatter (and in raster): their own pixel's.
)";
	c += bounce_lod ? "\tfloat tm_lod_fp = RAY_IS_DIFFUSE && !RAY_IS_PRIMARY ? RAY_PATH_FOOTPRINT : 0.0;\n" : "\tfloat tm_lod_fp = 0.0;\n";
	c += R"(	if (!IN_SHADOW_PASS && !IN_BAKE_PASS && camera_cutout.w > 0.0 && camera_cutout_discard(wp, INV_VIEW_MATRIX, PROJECTION_MATRIX, FRAGCOORD.xy)) {
		discard;
	}
	// Shadow maps and a depth pre-pass without normals keep only depth: none of the colour work below.
	if (!IN_DEPTH_ONLY_PASS) {
	vec3 wn = normalize((INV_VIEW_MATRIX * vec4(NORMAL, 0.0)).xyz);
	// The texture projection's normal. Landscape3D's vertex normals are one-sided at a kink (ENO), so a wall one cell
	// across gets flat normals at both its rows and was textured from above down its whole height (long vertical
	// smears). Its central-difference normal (CUSTOM2.yzw) sees the wall; where it is steeper than the pixel's
	// normal the projection turns to it. Meshes without it (zero) keep the pixel's normal.
	vec3 tm_pn = wn;
	vec3 tm_land_n = vec3(0.0, 2.0, 0.0); // that normal in the world, for the snow; above any normal where there is none
	if (dot(tm_proj_n, tm_proj_n) > 0.25) {
		vec3 pn = normalize(mat3(MODEL_MATRIX) * tm_proj_n);
		tm_land_n = pn;
		tm_pn = normalize(mix(wn, pn, smoothstep(0.0, 0.15, wn.y - pn.y)));
	}
	// A side page's bake (its camera's back is the side's normal) keeps only the faces that read that side's pages: the
	// pixels whose projection looks most along it (as below, where the pages are read). The bake pass draws both sides
	// of every face, so without this the camera's first face in the slab was as often a back face, the far wall of a
	// gully or another fold, and the faces that read the page found another face's depth.
	float bk_along = IN_BAKE_PASS ? dot(tm_pn, INV_VIEW_MATRIX[2].xyz) : 1.0;
	// A guard band of faces that look nearly as much along it (an atlas's gutter): the filter's footprint of a pixel at
	// the edge of its side's faces finds them baked.
	if (IN_BAKE_PASS && mod(terrain_vt_params2.w, 2.0) > 0.5 && INV_VIEW_MATRIX[2].y < 0.5 && bk_along < 0.8 * max(max(abs(tm_pn.x), abs(tm_pn.z)), tm_pn.y)) {
		discard;
	}
	// Biplanar projection from 35 degrees (cos 0.82), not the cliff slope (50): below that both of Quilez's weights
	// fall on the top axis anyway (the second axis's weight is zero under 35 degrees, so gentle ground costs no second
	// fetch), and plain XZ on a 40 to 50 degree slope stretched the scans by up to 1.6 along the fall line, with a
	// seam where the projection switched at 50.
	bool cliff = tm_pn.y < 0.82;
	// The pixel's footprint on the ground for the layers' texture gradients, as a ray cone's ellipse (Akenine-Moller
	// et al. 2019), as the rock detail takes it: the path tracer has no screen derivatives.
	// The bake pass (IN_BAKE_PASS: the virtual texture's pages) looks through an orthographic camera, straight down or
	// (side pages) level along x or z: its view is the camera's axis and a pixel's footprint the page's texel.
	float tm_pix = 2.0 / (abs(PROJECTION_MATRIX[1][1]) * VIEWPORT_SIZE.y);
	vec3 tm_view_v = IN_BAKE_PASS ? -INV_VIEW_MATRIX[2].xyz : wp - CAMERA_POSITION_WORLD;
	// The camera's distance for fades by distance; in the bake, the distance at which the main camera's pixel spans
	// the page's texel (terrain_bank_relief.z: Landscape3D's view distance per metre of footprint).
	float tm_cam_d = IN_BAKE_PASS ? tm_pix * max(terrain_bank_relief.z, 1.0) : length(wp - CAMERA_POSITION_WORLD);
	// Stochastic texture filtering (docs/ideas/stochastic-texture-filtering.md): with a temporal resolve after the frame
	// (TAA, DLSS) or the path tracer's own averaging, each blend of projections and hex tiles is read once, at the
	// projection and tile chosen with probability equal to its weight (Pharr et al. 2024). Negative: blend them all.
	float tm_xi = (STOCHASTIC_FILTERING && !IN_BAKE_PASS) ? STOCHASTIC_RANDOM : -1.0; // bakes keep the full blend
	vec3 tm_dpx, tm_dpy;
	{
		vec3 v = tm_view_v;
		float cone = max(length(v) * tm_pix, tm_lod_fp);
		v = normalize(v);
		vec3 t1 = cross(v, tm_pn);
		t1 = dot(t1, t1) > 1e-8 ? normalize(t1) : normalize(cross(tm_pn, vec3(1.0, 0.0, 0.0) + vec3(0.0, 0.0, 1.0) * step(0.9, abs(tm_pn.x))));
		tm_dpx = t1 * cone;
		tm_dpy = cross(tm_pn, t1) * cone / max(abs(dot(v, tm_pn)), 0.05);
	}
	// Layer weights. Geology from the generator: bare rock, scree on it, the rest soil, alluvium where much water
	// drains; without it, rock past the rock slope and soil elsewhere. Sand on the beach band above the sea.
	// The slope bands widen with the pixel's footprint: a far hill's mesh normal wanders by more than the band
	// within a pixel or two, and a narrow band drew thin rock-coloured lines along its slope contours there (the
	// far "swirls"). Close up they are as before.
	float tm_fp0 = max(length(tm_view_v) * tm_pix, tm_lod_fp);
	// The layers go by the heightfield's own slope where cliff relief displaced the mesh (CUSTOM1): by the displaced
	// faces' normal a ledge's flat tread took the soil, olive ladder strips under every lip on a grey cliff.
	vec3 tm_cn = dot(tm_cl_n.xyz, tm_cl_n.xyz) > 0.5 ? normalize(mat3(MODEL_MATRIX) * tm_cl_n.xyz) : wn;
TM_SNOW_KEEP	// The height blend's band widens with the pixel's footprint (about 0.1 m at 70 m to 1 m at 700 m at 1080p): a
	// pixel far off spans many of the stones and patches whose heights decide the blend, so it takes their mix. A
	// fixed band cut thin slivers and squiggles wherever two layers' weights were close (talus edges, rock
	// exposure), which beat into moire on far slopes.
	float tm_hb_fp = max(length(tm_view_v) * tm_pix, tm_lod_fp);
	// What the layer blend below leaves for the overlays after it (wetness, snow, the plant cover, ...).
	float w[5];
	vec3 alb[5];
	vec3 albedo = vec3(0.0);
	float rough = 1.0;
	vec3 sn = wn;
	float porosity = 0.0;
	float tm_till = 0.0;
	float tm_till_k = 0.0; // the moraine's stones over the turf, the share of the pixel they show in
	float tm_gully = 0.0;
	float tm_stone_h = 0.0;
	float tm_bare_g = 0.0;
	vec3 tm_macro_n = wn; // the surface's own normal, without the layers' fine bump
	float tm_sand_b = 0.0; // the sand's share of the blend, for its glitter
	float tm_stone_b = 0.0; // rock and scree's share, for the salt bloom
	float tm_rock_b = 0.0; // the rock layer's share, for the snow's facet rule
	float tm_sand_dry = 1.0;
	float tm_sand_all = 0.0; // the sand's share by the rules
	float tm_stones_apart = 0.0; // the share of the pixel's page reads that hold scree without its stones
	float tm_disp_m = 0.0; // the blend's relief in metres off the undisplaced ground (the bake's fifth output)
TM_SC_DECL	// The virtual texture (docs/ideas/terrain-virtual-texture.md): the blend read from its pages, baked by the bake
	// pass below. Faces steeper than max_slope keep the blend per pixel (side pages take the faces that look along x
	// or z), and so does what the pages cannot hold: scree in parallax near the camera, moraine stones over the turf,
	// ground opened by prints. The cliff and bank relief read pages (a depth check picks the right one of two
	// surfaces at a point) and keep their ledges' sun shadow per pixel (below the blend).
	bool tm_vt = false;
	float tm_cl_hz = 0.0; // the ledges' horizon toward the sun: the bake writes it, a page's pixel reads it
	vec3 tm_cl_lit_n = vec3(0.0); // the cliff relief's shaded normal per pixel, for its ledge shadow after the blend
	int tm_vt_side = -1;
	float tm_vt_why = -1.0; // the debug view's: -1 not tried, 0 read, else tm_vt_sample's reason (r3.a)
	bool tm_vt_relief = tm_cl_p.w > 0.0 || tm_cl_n.w > 0.0 || tm_cl_kj > 0.0;
	// TM_VT_ANY: hits with no blend per pixel to fall back on (path-traced bounces with bounce_pages_only, whose hit
	// group compiles RAY_IS_PRIMARY false and folds the blend away; every hit in the pages-only diagnostic) take
	// whatever page serves them, down to the coarsest.
	bool tm_vt_may = tm_pn.y > terrain_vt_params2.y TM_VT_GATE; // else the pages do not hold what is here
	if (!IN_BAKE_PASS && terrain_vt_params.w > 0.5 && (TM_VT_ANY || tm_vt_may)) {
		// A face that looks more along x or z than up reads that side's pages (the dominant triplanar axis).
		if (mod(terrain_vt_params2.w, 2.0) > 0.5 && tm_pn.y < max(abs(tm_pn.x), abs(tm_pn.z))) {
			tm_vt_side = abs(tm_pn.x) >= abs(tm_pn.z) ? (tm_pn.x > 0.0 ? 0 : 1) : (tm_pn.z > 0.0 ? 2 : 3);
		}
		vec4 vt0, vt1, vt2, vt3;
		uvec2 vt_key;
		int vt_read_side;
		bool vt_ok = tm_vt_sample(tm_vt_side, tm_vt_relief, tm_pn.y > TM_VT_ABOVE_NY, TM_VT_COARSER, (TM_VT_ANY && !TM_VT_PAGE), TM_VT_RETRY, wp, tm_dpx, tm_dpy, vt0, vt1, vt2, vt3, vt_key, vt_read_side, tm_stones_apart);
		// The page this pixel wanted, for the GPU page feedback (params2.w + 2: on).
		if (terrain_vt_params2.w > 1.5) {
			PAGE_FEEDBACK = vt_key;
		}
		tm_vt_why = vt3.a;
		if (vt_ok) {
			bool vt_whole = true; // the page holds all there is to see here
			TM_VT_SCREE_GATE
TM_VT_FACE_GATE
TM_PATCH_FACE			tm_vt_may = tm_vt_may && vt_whole;
			tm_vt = vt_whole || TM_VT_ANY;
			tm_cl_hz = vt3.b;
			if (tm_vt) {
				albedo = vt0.rgb * vt0.rgb;
				rough = vt0.a;
				sn = tm_vt_normal(vt1.xy, vt_read_side);
				// A steep face that fell back to the pages from above (a bounce: side pages are baked only near the
				// camera) reads what they hold, the ground seen from above round it: its colour, at the bounce's blur,
				// but not that ground's normal (up, not the face's). The face's own, as the blend's fades to at a
				// bounce's footprint.
				if (tm_vt_side >= 0 && vt_read_side < 0 && (vt3.a != 0.0 || TM_VT_COARSER || (TM_VT_ANY && !TM_VT_PAGE))) {
					sn = tm_macro_n;
				}
TM_PAGE_FACETM_PATCH_SLOPE				porosity = vt1.z;
				tm_rock_b = vt2.r;
				tm_stone_b = vt2.r + vt2.g;
				tm_sand_b = vt2.b;
				tm_sand_all = vt2.b;
				tm_till_k = vt3.g;
				tm_bare_g = vt2.a;
				tm_gully = vt3.r;
				w[0] = vt2.r;
				w[1] = vt2.g;
				w[4] = vt2.b;
				w[2] = max(1.0 - vt2.r - vt2.g - vt2.b, 0.0);
				w[3] = 0.0;
TM_SC_VT			}
		}
	}
	// Every other frame a pixel asks for no page and reports whether the page shader serves it (Landscape3D draws a tile
	// with that shader once all its pixels say so).
	// Odd columns of fragments, not of pixels: at a coarse shading rate every fragment's centre falls in an odd one.
	uint tm_vt_column = uint(FRAGCOORD.x / max(round(abs(dFdx(FRAGCOORD.x))), 1.0));
	// The path tracer's camera hits say so too (+ 8), only for the statistics (params2.w + 4: TERRAIN_VT_STATS).
	if (!IN_BAKE_PASS && RAY_IS_PRIMARY && terrain_vt_params.w > 0.5 && terrain_vt_params2.w > (IN_RAY_TRACING ? 3.5 : 1.5) && (tm_vt_column & 1u) == 1u) {
		PAGE_FEEDBACK = tm_vt_report((!TM_VT_LAYERED && !tm_vt_may ? (terrain_vt_params2.w > 3.5 ? TM_VT_NEED : 2) : (TM_VT_LAYERED && !tm_vt ? 2 : (tm_vt_why > 1.5 ? int(tm_vt_why + 1.5) : (tm_vt_why != 0.0 ? 1 : 0)))) + (IN_RAY_TRACING ? 8 : 0), TM_VT_PAGE, wp);
		TM_VT_PATCH_REPORT
		TM_VT_SHORT_REPORT
	}
	// Without a blend to fall back on (TM_VT_ANY) the blend is left out: in the bounce hit group (RAY_IS_PRIMARY false)
	// it folds away at compile time, and with it its registers. The pages-only diagnostic
	// (rendering/terrain/virtual_texture/pt_pages_only_test) does the same for every path-traced hit, to measure what
	// the blend's registers cost the hits that read pages: it loses detail, not for frames anyone looks at.
	// The path tracer's camera hits run a build without the blend first (TM_VT_CHEAP, constant there), which reads pages
	// exactly as this one does: the few hits no page serves ask for this one instead, so no detail is lost, and the rest
	// never load the blend's code or registers (as Unreal's Ray Tracing Quality Switch gives hits a cheaper material, but
	// chosen per hit and never seen).
	if (TM_VT_CHEAP && !tm_vt) {
		NEEDS_FULL_HIT = true;
	}
	// No page at all: before the first ones are baked (their pipelines still compiling), or with reads paused. Rock or soil by
	// the slope, each at its scan's mean, where the ground was black.
	if (TM_VT_ANY && !tm_vt) {
		w[0] = 1.0 - smoothstep(tm_rock_cos - 0.08, tm_rock_cos + 0.04, tm_cn.y);
		w[1] = 0.0;
		w[2] = 1.0 - w[0];
		w[3] = 0.0;
		w[4] = 0.0;
		albedo = mix(TM_MEAN_SOIL, TM_MEAN_ROCK, w[0]);
		rough = mix(tm_soil_roughness, tm_rock_roughness, w[0]);
		porosity = mix(tm_soil_porosity, tm_rock_porosity, w[0]);
		tm_rock_b = w[0];
		tm_stone_b = w[0];
	}
	if (!tm_vt && !TM_VT_ANY && !TM_VT_CHEAP) {
	float tm_sb = 1.0 + 2.0 * smoothstep(0.05, 0.6, tm_fp0);
	// The slope thresholds and the geology's rock edge are broken by noise (5 m and 1.3 m, the fine one faded out
	// as the pixel grows): taken as they are, rock and soil met along smooth contours, a clean cut-out edge between
	// grey and olive. Outcrops break up into tongues and islands.
	float tm_edge_n = (tm_vn(wp / 5.0 + 11.0) - 0.5) * 0.24 + (tm_vn(wp / 1.3 + 23.0) - 0.5) * 0.12 * (1.0 - smoothstep(0.03, 0.15, tm_fp0));
	// The layers go by the heightfield's own slope where cliff relief displaced the mesh (CUSTOM1): by the displaced
	// faces' normal a ledge's flat tread took the soil, olive ladder strips under every lip on a grey cliff.
	float tm_ny = tm_cn.y + tm_edge_n;
	float steep = 1.0 - smoothstep(tm_rock_cos - 0.08 * tm_sb, tm_rock_cos + 0.04 * tm_sb, tm_ny);
	float beach_sand = -1.0;
	tm_till = 0.0;
	tm_gully = 0.0;
	float tm_drain = -1e9; // the generator's log10 drainage area here (m2), for the channel beds' scan
	if (tm_geology && terrain_geology_rect.z > 0.0) {
		vec4 g = terrain_geology(wp);
		tm_drain = g.w;
		beach_sand = clamp(-g.x, 0.0, 1.0);
		// The generator knows where soil holds (Heimsath soil on slopes up to its repose); below its cells only
		// faces past the cliff slope are forced bare.
		float cliff_rock = 1.0 - smoothstep(tm_cliff_cos - 0.08 * tm_sb, tm_cliff_cos + 0.04 * tm_sb, tm_ny);
		float rock = max(smoothstep(0.2, 0.8, clamp(g.y, 0.0, 1.0) + tm_edge_n * 2.5), cliff_rock);
		// Moraine till (negative talus): unsorted debris under a thin soil, soil with stones through it (the height
		// blend lets the scree's stones stand out of the soil).
		float till = clamp(-g.z, 0.0, 1.0) * (1.0 - rock);
		tm_till = till;
		// Talus edges are lobed tongues of debris, not the geology map's smooth ovals: the cover is pushed in and
		// out by noise 7 to 40 m across, so a fan reads as lobes from afar. Not stretched down the fall line: turning
		// world coordinates by the pixel's own normal swung them by tens of metres per metre kilometres from the
		// origin, which drew moire swirls and speckle over far slopes.
		float sg = clamp(g.z, 0.0, 1.0);
		if (sg > 0.0) {
			vec3 sp = vec3(wp.x / 20.0, wp.y / 40.0, wp.z / 20.0);
			float edge = min(sg * 3.0, 1.0) * min((1.0 - sg) * 3.0, 1.0); // none inside the fan or off it
			sg = clamp(sg + edge * ((tm_vn(sp) - 0.5) * 0.9 + (tm_vn(sp * 3.1 + 7.0) - 0.5) * 0.3), 0.0, 1.0);
		}
		float scree = sg * (1.0 - rock) + 0.45 * till;
		float rest = max(1.0 - rock - scree, 0.0);
		// On a talus slope the ground between the stones is the debris's own fines (regolith), grey like the scree,
		// not the dark olive of a vegetated topsoil: rockfall keeps burying and stripping it, whatever depth of fine
		// material lies under it (a half-talus cone read olive all over, half its weight soil). Only the fan's
		// fringes and the till keep their soil; the sward grows on them by the generator's own rules.
		float regolith = smoothstep(0.05, 0.3, sg) * (1.0 - till);
		scree += rest * regolith;
		rest *= 1.0 - regolith;
		// Past the rock slope (40 degrees) beside a wall no soil holds, whatever the 8 m geology cell says: a steep gully
		// between a wall and its apron is thin grey debris (a smooth olive wedge with a hard edge at a cliff foot before), and
		// alluvium lies only on gentle ground (a channel's fill does not stand on a 45 degree gully floor).
		// Only beside walls and aprons (the geology's rock or scree near): open steep hillsides keep their soil and sward.
		float bare_near = steep * max(smoothstep(0.02, 0.2, clamp(g.y, 0.0, 1.0)), smoothstep(0.02, 0.2, clamp(g.z, 0.0, 1.0)));
		scree += rest * bare_near;
		rest *= 1.0 - bare_near;
		// Shelves inside a cliff (Landscape3D's cliff relief within 6 m, terrain_cliff_map): a ledge past 30 degrees
		// between walls holds rockfall debris, not topsoil (the geology's 8 m cells miss a wall's shelves, which took
		// flat olive islands with hard rims mid-face).
		if (rest > 0.0 && terrain_cliff_rect.z > 0.0) {
			vec2 rr = (wp.xz - terrain_cliff_rect.xy) / terrain_cliff_rect.zw;
			float ro = 6.0 / terrain_cliff_rect.z;
			float wall = max(max(textureLod(terrain_cliff_map, rr + vec2(ro, 0.0), 0.0).r, textureLod(terrain_cliff_map, rr - vec2(ro, 0.0), 0.0).r), max(textureLod(terrain_cliff_map, rr + vec2(0.0, ro), 0.0).r, textureLod(terrain_cliff_map, rr - vec2(0.0, ro), 0.0).r));
			wall = max(wall, textureLod(terrain_cliff_map, rr, 0.0).r);
			wall = smoothstep(0.05, 0.4, wall) * (1.0 - smoothstep(0.82, 0.9, tm_ny));
			wall *= all(greaterThan(rr, vec2(0.02))) && all(lessThan(rr, vec2(0.98))) ? 1.0 : 0.0;
			scree += rest * wall;
			rest *= 1.0 - wall;
		}
		// Fines settle only where the gradient falls off: floodplains and fan surfaces of a few degrees (fluvial fans
		// mostly under 5 degrees, debris-flow fans to about 15; Blair and McPherson 1994). Taken to 32 degrees, slopes
		// of 25 drew flat pale slabs of bare alluvium with hard edges on dry hillsides. The edge noise breaks the rim.
		float alluvium = smoothstep(tm_alluvium_area, tm_alluvium_area + 1.0, g.w) * smoothstep(0.92, 0.97, tm_cn.y + tm_edge_n * 0.15);
		// Rills and gullies (the droplet erosion's channels): the flow strips a channel's floor of its fines and soil
		// to a gravel lag (Poesen et al. 2003), the scree layer's stones and grit; below the slope break its load
		// settles as a fan of fresh fines (the alluvium layer). Rock floors stay rock.
		vec2 tm_gl = terrain_gully(wp, tm_cn.y);
		tm_gully = tm_gl.x * (1.0 - rock) * (0.8 + 0.4 * tm_vn(wp * 0.7 + 31.0));
		tm_gully = clamp(tm_gully, 0.0, 1.0);
		scree += rest * tm_gully;
		rest *= 1.0 - tm_gully;
		alluvium = max(alluvium, smoothstep(0.15, 0.8, tm_gl.y) * smoothstep(0.95, 0.985, tm_cn.y + tm_edge_n * 0.15));
		w[0] = rock;
		w[1] = scree;
		w[2] = rest * (1.0 - alluvium);
		w[3] = rest * alluvium;
	} else {
		w[0] = steep;
		w[1] = 0.0;
		w[2] = 1.0 - steep;
		w[3] = 0.0;
		// Layers by slope, but the beaches are still the generator's where it has a result: sand by height alone
		// covered every low floor near the sea, where the plants (which read the beach mask) found soil and grew.
		if (terrain_geology_rect.z > 0.0) {
			beach_sand = clamp(-terrain_geology(wp).x, 0.0, 1.0);
		}
	}
	// Sand under the sea, and on land where the generator made a beach (its geology's soil channel is -1..0 there);
	// without a generator, on anything below beach_height. A low coastal plain behind the beach keeps its soil.
	float sand = beach_sand >= 0.0 ? max(beach_sand, 1.0 - smoothstep(-0.2, 0.3, wp.y - tm_sea_level)) : 1.0 - smoothstep(tm_beach_height * 0.6, tm_beach_height, wp.y - tm_sea_level);
	// Loose ground within the swash's reach over the live sea level (the soaked band's runup, below) is wave-worked
	// beach sand: no topsoil holds where the swash and tide reach. The generator's beach can stop short of it on a
	// near-flat foreshore (its beach field ends along a contour a little over the 0.3 m above), which left a thin strip
	// of soil and alluvium meandering along the beach, drawn as a dark olive line. Soil and alluvium there are sand,
	// soaked with the band; rock and stones keep their own. Taken from the higher of the mean sea and the tide now: the
	// foreshore a falling tide lays bare is the intertidal zone, wave-worked sand all the same (with the live tide
	// alone, at low water the band dropped below the 0 m contour and the olive line came back along it).
	if (beach_sand >= 0.0) {
		float reach = mix(0.4, 0.9, tm_vn(vec3(wp.x / 23.0, 0.0, wp.z / 23.0)));
		sand = max(sand, (w[2] + w[3]) * (1.0 - smoothstep(reach, reach + 0.4, wp.y - tm_sea_level - max(sea_tide, 0.0))));
	}
	// Sand before steep faces shed it: no scree stones stand in the parallax on beaches, seabed or dunes, even where
	// a talus apron reaches under them (the stones would take the sand's colour and read as cracked sand plates).
	tm_sand_all = sand;
	// Sand the generator laid (beaches, dunes) holds past the rock slope: dune faces stand at the angle of repose
	// (34 degrees, 45 under marram).
	// Past 47 degrees no sand holds at all: a wide band (to 56) left sand half-mixed over the steeper folds of sea
	// cliffs behind beaches, pale sand-coloured curtains running up the rock.
	// Only where the generator laid sand outright: on the beach mask's fringe (its 16 m grid bilinear across a
	// cliff foot, half sand on a slope that stands metres over the beach) loose dry sand holds no steeper than its
	// angle of repose, about 34 degrees; there it drew as ragged tan patches up the foot of the cliffs.
	float sand_fringe = 1.0 - smoothstep(0.9, 1.0, beach_sand);
	float sand_gate = max(1.0 - smoothstep(0.682, 0.719, tm_cn.y), sand_fringe * (1.0 - smoothstep(0.799, 0.829, tm_cn.y)));
	// The dunes' own sand holds to their marram-held repose (45 degrees, terrain_dunes.h, which their 2 m grid
	// overshoots by a few degrees), so a held face stays sand and does not show the soil gate's turf on it (olive
	// patches on every steep dune face before the plants stood there). Off past 55 degrees.
	float tm_dune_hold = tm_geology && terrain_geology_rect.z > 0.0 ? smoothstep(0.9, 1.0, terrain_dune_cover(wp)) : 0.0;
	sand_gate = mix(sand_gate, 1.0 - smoothstep(0.574, 0.643, tm_cn.y), tm_dune_hold);
	float sand_steep = beach_sand > 0.0 ? mix(steep, sand_gate, beach_sand) : steep;
	sand *= 1.0 - sand_steep;
	for (int i = 0; i < 4; i++) {
		w[i] *= 1.0 - sand;
	}
	w[4] = sand;
TM_SC_APPLY	// Faces the surface itself stands steep on (cliff relief walls, joint and ledge risers, cut banks: the displaced
	// faces' normal past some 55 degrees) are rock, whatever the heightfield under them says: no loose layer holds
	// past its angle of repose (sand 34, scree 35 to 40, soil and alluvium less), and a riser drawn as the tread's
	// alluvium or beach sand read as flat tan walls with no rock in them. The treads keep the heightfield's layer.
	{
		float tm_riser = 1.0 - smoothstep(0.5, 0.62, tm_pn.y);
		if (tm_riser > 0.0) {
			float moved = 0.0;
			for (int i = 1; i < 5; i++) {
				moved += w[i] * tm_riser;
				w[i] *= 1.0 - tm_riser;
			}
			w[0] += moved;
TM_SC_RISER		}
	}
	// Each layer present, then height blending (Mishkinis 2013): near a transition the layer standing higher in its
	// height map wins, so stones poke through sand instead of a soft cross-fade.
	float rgh[5];
	vec3 dns[5];
	float hb[5];
	float dmv[5] = float[5](0.0, 0.0, 0.0, 0.0, 0.0); // each layer's relief in metres (the bake's displacement)
	float top = -1e9;
	tm_stone_h = 0.0;
	for (int i = 0; i < 5; i++) {
		alb[i] = vec3(0.0);
		rgh[i] = 1.0;
		dns[i] = vec3(0.0);
		hb[i] = -1e9;
	}
	// The overlay scans' masks (docs/ideas/scan-textures.md): rock faces past some 45 degrees take the face scan, and a
	// second rock scan in 25 m patches.
	vec3 tm_lc_dn;
	vec2 tm_lc = tm_layer_common(wp, tm_pn, tm_dpx, tm_dpy, tm_lc_dn); // once for every layer (see tm_layer_common)
	vec4 tm_om_rock = vec4(1.0 - smoothstep(0.55, 0.8, tm_pn.y), smoothstep(0.38, 0.62, 0.7 * tm_vn(wp / 25.0 + 71.0) + 0.3 * tm_vn(wp / 8.0 + 5.0)), 0.0, 0.0);
	vec4 tm_om2_rock = vec4(0.0);
	vec4 tm_om_scree = vec4(0.0);
	vec4 tm_om2_scree = vec4(0.0);
	if (w[0] > 1e-3) {
		vec3 a;
		float r;
		vec3 d;
		float h;
		float dm;
		tm_rock(wp, tm_pn, cliff, tm_dpx, tm_dpy, tm_xi, tm_om_rock, tm_om2_rock, tm_lc, tm_lc_dn, a, r, d, h, dm);
		dmv[0] = dm;
		alb[0] = a;
		rgh[0] = r;
		dns[0] = d;
		hb[0] = w[0] + h * tm_blend_depth * 2.0;
	}
	if (w[1] > 1e-3) {
		vec3 a;
		float r;
		vec3 d;
		float h;
		float dm;
		tm_scree(wp, tm_pn, cliff, tm_dpx, tm_dpy, tm_xi, tm_om_scree, tm_om2_scree, tm_lc, tm_lc_dn, a, r, d, h, dm);
		dmv[1] = dm;
		// Patches of fresher and older, lichened blocks: a tone that varies by about a fifth over 10 to 30 m (mean
		// kept), so a talus slope is not one flat colour at a distance (world coordinates, unrotated, as above).
		{
			vec3 sp = vec3(wp.x / 12.0, wp.y / 30.0, wp.z / 12.0);
			a *= 0.9 + 0.2 * tm_vn(sp + 3.0);
		}
		tm_stone_h = h;
		alb[1] = a;
		rgh[1] = r;
		dns[1] = d;
		hb[1] = w[1] + h * tm_blend_depth * 2.0;
	}
	float tm_bare_k = w[2] + w[3] > 1e-3 ? wc_bare_patch(wp, tm_climate_bare(wp), tm_fp0) : 0.0;
	// The bare patches by their cause: dry ground is a crust of fines that cracks, cold ground frost-shattered regolith
	// (angular gravel in silt, no crust); each its own scan and colour (WorldContracts::climate_bare_cold_fraction_at).
	float tm_bare_cf = tm_bare_k > 0.0 ? wc_climate_bare_cold(wp) : 0.0;
	float tm_bare_cold_k = tm_bare_k * tm_bare_cf * TM_BARE_COLD_SCAN;
	vec3 tm_bare_soil_rgb = mix(tm_bare_soil_color.rgb, tm_bare_cold_color.rgb, tm_bare_cf);
	vec3 tm_bare_alluvium_rgb = mix(tm_bare_alluvium_color.rgb, tm_bare_cold_color.rgb, tm_bare_cf);
	// The cover between them: a green sward where summers are warm, a moss and lichen mat where they are cold.
	float tm_tundra = tm_bare_on && w[2] + w[3] > 1e-3 ? wc_climate_tundra(wp) : 0.0;
	// The bare share of this pixel's ground, for the turf tint and far plant colour below: none over bare soil.
	tm_bare_g = tm_bare_k * clamp(w[2] + w[3], 0.0, 1.0);
	// The cover between the bare patches: the soil layer's colour is a green vegetated topsoil, which in a summer-dry
	// climate is straw through the dry season (the grasses cure), not the olive of a humid sward.
	float tm_cured = w[2] + w[3] > 1e-3 ? tm_climate_cured(wp) : 0.0;
	// Straw over the cover between the bare patches, the bare patches' own crust, and the turned soil of ruts and prints.
	float tm_om_mud = TM_OM_MUD;
	// Soil faces too steep for a sward to close over them (42 to 53 degrees by the surface's own normal: banks, slump
	// scarps, cut edges) show the soil's cut face.
	float tm_om_bank = 1.0 - smoothstep(0.6, 0.74, tm_pn.y);
	// Trails walked bare (the stand map's wear, before the trail's own tint and tread below).
	float tm_om_trail = 0.0;
	// Burn scars (the stand map's burn channel): char and ash over the soil, fading as the cover regrows.
	float tm_om_burn = 0.0;
	float tm_burn_b = 0.0;
	float tm_turned = 0.0;
	float tm_turned_scan = 0.0;
	if (terrain_stand_rect.z > 0.0) {
		vec2 suv = (wp.xz - terrain_stand_rect.xy) / terrain_stand_rect.zw;
		if (all(greaterThan(suv, vec2(0.0))) && all(lessThan(suv, vec2(1.0)))) {
			vec4 tm_st = textureLod(terrain_stand_map, suv, 0.0);
			tm_om_trail = smoothstep(0.28, 0.48, tm_st.r + (tm_vn(wp * vec3(2.2, 0.0, 2.2) + 31.0) - 0.5) * 0.4);
			if (tm_st.b > 0.01) {
				tm_burn_b = tm_st.b;
				tm_turned = tm_st.a;
				tm_om_burn = tm_burn_cover(wp, tm_st.b);
			}
			// Soil an edit turned over takes the scan of ruts' and prints' turned soil (crumbs and clods)
			// and its own colour; its scorch is laid on below, without the burnt litter's scan.
			tm_turned_scan = TM_MUD_SCAN * tm_turned_cover(wp, tm_st.a, suv, tm_macro_n.y);
			tm_om_mud = max(tm_om_mud, tm_turned_scan);
			tm_om_burn *= 1.0 - tm_turned_scan;
		}
	}
	vec4 tm_om_soil = vec4(tm_cured * (1.0 - tm_bare_k), tm_bare_k - tm_bare_cold_k, tm_om_mud, tm_om_bank);
	vec4 tm_om2_soil = vec4(0.0, tm_om_trail, tm_om_burn, tm_bare_cold_k);
	vec4 tm_om_alluvium = vec4(0.8 * tm_cured * (1.0 - tm_bare_k), tm_bare_k - tm_bare_cold_k, tm_om_mud, tm_om_bank);
	// Channel beds: where the drainage area is a hundred times the alluvium's threshold the flow keeps the fines moving
	// and leaves a bed of rounded gravel (bedload channels; Church 2006), on gentle ground.
	vec4 tm_om2_alluvium = vec4(tm_drain > -1e8 ? smoothstep(tm_alluvium_area + 1.5, tm_alluvium_area + 2.5, tm_drain) * smoothstep(0.9, 0.96, tm_cn.y) : 0.0, tm_om_trail, tm_om_burn, tm_bare_cold_k);
	// The beach: sand within a few metres of the sea (the swash, berm and seabed); dunes inland keep the sand's own.
	vec4 tm_om_sand = vec4(1.0 - smoothstep(tm_beach_height, tm_beach_height + 4.0, wp.y - tm_sea_level), 0.0, 0.0, 0.0);
	vec4 tm_om2_sand = vec4(0.0);
	if (w[2] > 1e-3) {
		vec3 a;
		float r;
		vec3 d;
		float h;
		float dm;
		tm_soil(wp, tm_pn, cliff, tm_dpx, tm_dpy, tm_xi, tm_om_soil, tm_om2_soil, tm_lc, tm_lc_dn, a, r, d, h, dm);
		dmv[2] = dm;
		vec3 a_scan = a;
		a *= mix(mix(mix(mix(tm_soil_color.rgb, tm_tundra_cover_color.rgb, tm_tundra), tm_cured_cover(wp, tm_fp0, tm_bare_soil_rgb), tm_cured), tm_bare_soil_rgb, tm_bare_k), tm_burn_tint(wp, tm_burn_b, tm_turned), tm_om_burn) / max(tm_soil_color.rgb, vec3(1e-3));
		a = mix(a, a_scan * TM_HUMUS / max(tm_soil_color.rgb, vec3(1e-3)), tm_turned_scan);
		alb[2] = a;
		rgh[2] = r;
		dns[2] = d;
		hb[2] = w[2] + h * tm_blend_depth * 2.0;
	}
	if (w[3] > 1e-3) {
		vec3 a;
		float r;
		vec3 d;
		float h;
		float dm;
		tm_alluvium(wp, tm_pn, cliff, tm_dpx, tm_dpy, tm_xi, tm_om_alluvium, tm_om2_alluvium, tm_lc, tm_lc_dn, a, r, d, h, dm);
		dmv[3] = dm;
		vec3 a_scan = a;
		a *= mix(mix(mix(mix(tm_alluvium_color.rgb, tm_tundra_cover_color.rgb, tm_tundra), tm_cured_cover(wp, tm_fp0, tm_bare_alluvium_rgb), 0.8 * tm_cured), tm_bare_alluvium_rgb, tm_bare_k), tm_burn_tint(wp, tm_burn_b, tm_turned), tm_om_burn) / max(tm_alluvium_color.rgb, vec3(1e-3));
		a = mix(a, a_scan * TM_HUMUS / max(tm_alluvium_color.rgb, vec3(1e-3)), tm_turned_scan);
		alb[3] = a;
		rgh[3] = r;
		dns[3] = d;
		hb[3] = w[3] + h * tm_blend_depth * 2.0;
	}
	if (w[4] > 1e-3) {
		vec3 a;
		float r;
		vec3 d;
		float h;
		float dm;
		tm_sand(wp, tm_pn, cliff, tm_dpx, tm_dpy, tm_xi, tm_om_sand, tm_om2_sand, tm_lc, tm_lc_dn, a, r, d, h, dm);
		dmv[4] = dm;
		d += tm_sand_grain(wp, tm_fp0, a);
		// The dune field's colour at this scale: redder old sand, coarse dark interdune flats, pale slip faces.
		float tm_sdepth = terrain_sand_interdune(wp);
		if (tm_dune_tone_on) {
			a *= tm_dune_tone(wp.xz, wn.y, tm_sdepth);
		}
		// Granule ripples on the interdune lag, across the dune-building wind.
		if (tm_granule_on) {
			vec3 gt;
			vec2 gs = tm_granule_ripples(wp.xz, tm_dune_lag(wp.xz, wn.y, tm_sdepth), terrain_sand_wind.xy, tm_fp0, gt);
			a *= gt;
			d -= vec3(gs.x, 0.0, gs.y);
		}
		alb[4] = a;
		rgh[4] = r;
		dns[4] = d;
		hb[4] = w[4] + h * tm_blend_depth * 2.0;
	}
TM_SC_EVAL	for (int i = 0; i < 5; i++) {
		top = max(top, hb[i]);
	}
	float total = 0.0;
	albedo = vec3(0.0);
	rough = 0.0;
	vec3 dn = vec3(0.0);
	porosity = 0.0;
	float por[5] = float[5](tm_rock_porosity, tm_scree_porosity, tm_soil_porosity, tm_alluvium_porosity, tm_sand_porosity);
	tm_sand_b = 0.0;
	tm_stone_b = 0.0;
	tm_rock_b = 0.0;
	tm_sand_dry = 1.0;
	float tm_hb_depth = mix(tm_blend_depth, max(tm_blend_depth, 1.0), smoothstep(0.1, 1.0, tm_hb_fp));
	for (int i = 0; i < 5; i++) {
		float b = w[i] > 1e-3 ? max(hb[i] - top + tm_hb_depth, 0.0) : 0.0;
		total += b;
		albedo += alb[i] * b;
		rough += rgh[i] * b;
		dn += dns[i] * b;
		porosity += por[i] * b;
		tm_disp_m += dmv[i] * b;
		tm_sand_b = i == 4 ? b : tm_sand_b;
		tm_stone_b += i < 2 ? b : 0.0;
		tm_rock_b = i == 0 ? b : tm_rock_b;
TM_SC_MEAN	}
TM_SC_BLEND	total = max(total, 1e-5);
	tm_sand_b /= total;
	tm_stone_b /= total;
	tm_rock_b /= total;
	albedo /= total;
	rough /= total;
	dn /= total;
	porosity /= total;
	tm_disp_m /= total;
TM_SC_TINT	sn = normalize(wn + dn);
	tm_macro_n = wn;
	if (tm_cl_p.w > 0.0 || tm_cl_n.w > 0.0 || tm_cl_kj > 0.0) {
		// Cliff and bank relief: the face's normal per pixel (see tm_cl_normal), with the layers' own detail on top.
		float cl_fp = max(length(tm_view_v) * tm_pix, tm_lod_fp);
		// The beds (2.4 m and thicker, with 0.6 m lips) and joint blocks cannot be drawn once a pixel spans half the
		// thinnest of them: differenced over the footprint, each lip still turned a band of normals, and from a
		// kilometre the face drew as a regular stack of horizontal lines (read as a texture stretched from above).
		// Even resolved, 2.4 m joints and beds a few pixels each read from afar as a fine horizontal hatch over the
		// whole face (Paulo's pick, 3 Dec: fade them with distance). Filtered as LEADR mapping filters displacement
		// (Dupuy et al. 2013, ACM TOG 32(6), sec. 4.2): the relief's height is scaled by eta, from 8 pixels to the
		// thinnest spacing (2.4 m) down to 4, so its slopes by eta; the slope variance it no longer draws, (1 - eta^2)
		// times its own, goes into the roughness (alpha^2 = 2 sigma^2, Beckmann), as the mean of what the pixel holds.
		float cl_eta = 1.0 - smoothstep(0.3, 0.6, cl_fp);
		vec3 cl_k0 = vec3(tm_cl_p.w, tm_cl_n.w, tm_cl_kj);
		vec3 cl_nb = normalize(tm_cl_n.xyz);
)";
	if (ground_deform_enabled) {
		c += R"(		if (IN_RAY_TRACING && ground_deform_patch) { // vertex() left the scales as the map gives them
			float cl_ml = max(length(cl_nb.xz), 1e-4);
			cl_k0.xy = tm_cl_scale(tm_cl_p.xyz, cl_k0.xy, cl_ml / max(cl_nb.y, 1e-3), vec3(cl_nb.x, 0.0, cl_nb.z) / cl_ml);
		}
)";
	}
	c += R"(		vec3 cl_kk = cl_k0 * cl_eta * (1.0 - smoothstep(0.6, 1.2, cl_fp));
		vec3 cl_nf;
		vec3 cl_n = tm_cl_normals(tm_cl_p.xyz, cl_nb, cl_k0, 0.6, cl_eta < 1.0, cl_kk, max(0.15, cl_fp), cl_nf);
		if (cl_eta < 1.0) {
			// The full relief's slope over a quarter of the thinnest spacing: its variance at the scale it was drawn.
			float cl_c = clamp(dot(cl_nf, cl_nb), 0.2, 1.0);
			float cl_var = (1.0 / (cl_c * cl_c) - 1.0) * (1.0 - cl_eta * cl_eta);
			float cl_a = rough * rough;
			rough = sqrt(sqrt(cl_a * cl_a + 2.0 * cl_var));
		}
		cl_n = normalize(mat3(MODEL_MATRIX) * cl_n);
		sn = normalize(cl_n + dn);
		tm_macro_n = cl_n;
)";
	if (cliff_self_shadow) {
		// Where the relief is still wider than a pixel and the pixel faces the sun. sun_direction() is zero under
		// the path tracer, which traces the displaced faces' own shadows.
		// The march itself runs once after the blend, for this path and the pages' (one inlined copy of it).
		c += R"(		tm_cl_lit_n = sn;
)";
	}
	c += R"(	}
)";
	// Terracettes per pixel: the steps' slope, filtered over the pixel's footprint (the geometry carries them as far as
	// its vertices resolve; this draws the tread edges finer and fades them out where a pixel covers a step).
	c += R"(	if (tm_tc_p.w > 0.5) {
		vec2 tc = tm_terracette(tm_tc_p.xyz, tm_tc_g, tm_fp0);
		float tc_var = tm_terracette_var(tm_tc_p.xyz, tm_tc_g, tm_fp0);
		if (tc_var > 0.0) {
			float tc_a = rough * rough; // alpha^2 = 2 sigma^2 (Beckmann)
			rough = sqrt(sqrt(tc_a * tc_a + 2.0 * tc_var));
		}
		if (tc.y != 0.0) {
			vec3 tc_n0 = normalize(vec3(-tm_tc_g.x, 1.0, -tm_tc_g.y));
			vec3 tc_n1 = normalize(vec3(-tm_tc_g.x * (1.0 + tc.y), 1.0, -tm_tc_g.y * (1.0 + tc.y)));
			sn = normalize(sn + tc_n1 - tc_n0);
			tm_macro_n = normalize(tm_macro_n + tc_n1 - tc_n0);
		}
	}
)";
	// Rock faces weathered by aspect (docs/ideas/terrain-material.md, "Rock faces weather by aspect"): lichen and moss
	// cover follows how little sun a face gets over the year, the heat load index's idea (McCune and Keon 2002: a
	// face's insolation from latitude, slope and aspect, folded toward the warmer afternoon side, south-west in the
	// north); shaded, damp aspects carry far more (Armstrong 1974; Pentecost 1980). Grey-green crusts, now and then
	// the yellow-green map lichen, dark moss on the most shaded, less steep ledges; seep streaks under the beds'
	// ledges (tm_cl_seep). North is -z.
	c += R"(	if (tm_face_weathering > 0.0) {
		float fw_rock = (w[0] + 0.5 * w[1]) / total;
		float fw_face = fw_rock * (1.0 - smoothstep(0.55, 0.85, tm_macro_n.y)) * tm_face_weathering;
		if (fw_face > 0.0) {
			float fw_lat = radians(clamp(tm_latitude, -89.0, 89.0));
			float fw_el = radians(90.0) - abs(fw_lat); // the equinox noon sun
			float fw_az = radians(tm_latitude >= 0.0 ? 200.0 : 340.0); // toward the equator, a little past noon
			vec3 fw_s = vec3(cos(fw_el) * sin(fw_az), sin(fw_el), -cos(fw_el) * cos(fw_az));
			float fw_ins = clamp(dot(tm_macro_n, fw_s), 0.0, 1.0);
			float shade = 1.0 - smoothstep(0.1, 0.7, fw_ins);
			// Fade the patch noise to its mean as the pixel grows past it.
			float fw_k = 1.0 - smoothstep(0.15, 0.6, tm_fp0);
			// Seep streaks under the ledges first (the lichen grows over and between them): dark ink stripes down the
			// fall line, darker and longer where the face is shaded (it stays wet longer).
			vec3 fw_p = tm_cl_p.w > 0.0 ? tm_cl_p.xyz : wp;
			float seep = tm_cl_seep(fw_p, wn, tm_fp0) * (1.0 - smoothstep(0.55, 0.8, tm_macro_n.y)) * fw_rock * tm_face_weathering;
			seep = mix(0.5 * seep, seep, fw_k);
			albedo = mix(albedo, albedo * vec3(0.62, 0.61, 0.59), seep * (0.45 + 0.3 * shade));
			// Desert varnish (docs/ideas/terrain-material.md, "Desert varnish on cliffs"; Dorn and Oberlander 1981, Dorn
			// 2009, Liu and Broecker 2000): a manganese and iron oxide film laid by dust and microbes over millennia on
			// faces that dry out between rare wettings (WorldContracts::varnish_for_precipitation, the stones' rule).
			// Manganese-black curtains hang down a face from where runoff pours over a ledge or the rim (Canyonlands'
			// "tapestry" walls: stripes a fraction of a metre to metres wide, tens of metres long), over a thin patchy
			// film on the whole face; iron orange-brown low on the face, in the band the talus and soil keep moist (the
			// foot's height from terrain_cliff_foot_map). Shaded faces stay damper and grow lichen instead.
			// A tint over the rock's own colour, not paint: the film is micrometres thick, so the stone's texture and
			// cracks still show through it.
			// The shared rule (WorldContracts::cliff_varnish_shader_code), which the cliff kit's wall pieces read too.
			float vv = clamp(tm_varnish * wc_varnish(wp) * fw_face, 0.0, 1.0);
			if (vv > 0.0) {
				vec4 vf = wc_cliff_varnish(fw_p, wn, tm_fp0, fw_k, shade, 1.0 - smoothstep(0.45, 0.7, tm_macro_n.y), vv, wc_cliff_above_foot(wp));
				albedo *= vf.rgb;
				rough = mix(rough, rough * 0.85, vf.a);
			}
			// Crustose lichen in colonies of rosettes: pale grey-white crusts (Lecanora, Aspicilia) on most faces, the
			// yellow-green map lichen (Rhizocarpon) on the sunnier ones, each thallus edged by its black prothallus
			// line. Colonies 3 m across hold rosettes 0.3 to 0.8 m; cover grows with shade.
			// Rosettes with crisp, filtered edges (value noise thresholded drew blocky blots); in the face's two
			// dominant planes like its textures. The crusts tint the rock toward their own colour rather than paint
			// over it, so its tone and cracks still show.
			TmProj fw_pr = tm_projection(wp, tm_pn, 1.0, true);
			float fw_shift = 0.2 * shade;
			float fw_yb = 0.3 * (1.0 - shade) * smoothstep(0.45, 0.65, tm_vn(wp * 0.21 + 77.0));
			vec4 ros = tm_rosettes(fw_pr.uv0, dot(wp, fw_pr.d0), fw_shift, fw_yb, tm_fp0) * fw_pr.w0;
			if (fw_pr.w1 > 0.0) {
				ros += tm_rosettes(fw_pr.uv1 + 7.31, dot(wp, fw_pr.d1), fw_shift, fw_yb, tm_fp0) * fw_pr.w1;
			}
			if (fw_pr.w2 > 0.0) {
				ros += tm_rosettes(fw_pr.uv2 + 3.17, dot(wp, fw_pr.d2), fw_shift, fw_yb, tm_fp0) * fw_pr.w2;
			}
			if (fw_pr.w3 > 0.0) {
				ros += tm_rosettes(fw_pr.uv3 + 5.53, dot(wp, fw_pr.d3), fw_shift, fw_yb, tm_fp0) * fw_pr.w3;
			}
			float lc = ros.x * fw_face * (1.0 - 0.8 * vv); // lichen needs frequent wetting (and its acids etch varnish)
			float yellow = ros.y;
			float fw_l = dot(albedo, vec3(0.3, 0.59, 0.11));
			// The map lichen a dull yellow-green (Rhizocarpon geographicum, about 5Y 6/6), not a bright yellow fleck.
			vec3 lcol = mix(vec3(0.86, 0.88, 0.8) * max(fw_l * 1.15, 0.2), vec3(0.36, 0.37, 0.24), yellow);
			lcol *= ros.w * (0.9 + 0.2 * mix(0.5, tm_vn(wp * 9.0 + 5.0), fw_k));
			// Close up a crust is a mosaic of areoles split by fine dark cracks (black between the map lichen's yellow ones).
			float fw_ar = (1.0 - smoothstep(0.0, 0.07, abs(tm_vn(wp * 28.0 + 3.0) - 0.5))) * (1.0 - smoothstep(0.006, 0.02, tm_fp0));
			lcol *= 1.0 - fw_ar * mix(0.25, 0.7, yellow);
			// The young rim darker and denser (the map lichen's black prothallus shows through at its edge).
			lcol *= 1.0 - ros.z * mix(0.22, 0.5, yellow);
			// A thin crust over the rock, not paint: its cover thins and thickens (the rock's tone and cracks show).
			float fw_a = 0.4 * (0.7 + 0.6 * mix(0.5, tm_vn(wp * 3.3 + 21.0), fw_k));
			albedo = mix(albedo, lcol, lc * fw_a * (0.75 + 0.35 * ros.z));
			rough = mix(rough, max(rough, 0.9), lc);
			// Moss on the shaded faces' treads and lips, where water and fines lodge: the relief's surface flatter than
			// the face around it (the heightfield's normal).
			// Faded with the pixel's footprint: a tread is a strip under a metre wide, and drawn on its own at a distance
			// it became a row of dark dashes under every ledge.
			float fw_tread = smoothstep(0.12, 0.35, tm_macro_n.y - tm_cn.y) * fw_k + smoothstep(0.55, 0.8, tm_macro_n.y);
			float moss = shade * shade * clamp(fw_tread, 0.0, 1.0) * smoothstep(0.35, 0.65, mix(0.55, 0.7 * tm_vn(wp * 0.5 + 51.0) + 0.3 * tm_vn(wp * 2.3 + 61.0), fw_k)) * fw_rock * tm_face_weathering;
			albedo = mix(albedo, vec3(0.12, 0.14, 0.07) * (0.8 + 0.4 * mix(0.5, tm_vn(wp * 6.0 + 2.0), fw_k)), moss * 0.7);
			rough = mix(rough, 0.95, moss);
		}
	}
)";
	if (detail) {
		c += R"(	// The generator's erosion detail below the vertex spacing, faded out where a pixel covers it.
	// The footprint's long axis (stretched by 1 / cos of the view to the ground, up to 10 times): a face seen edge-on
	// under a side sun drew the detail's octaves as fine diagonal hatching while the cone's width alone kept them.
	float footprint = max(length(tm_view_v) * tm_pix, tm_lod_fp);
	footprint /= max(abs(dot(normalize(tm_view_v), wn)), 0.1);
	// The detail's gullies run by the surface's own slope, not by the layers' fine bump (procedural clods or a scan's
	// normal map): fed those, the gullies' direction turned every few centimetres and drew blobs with hard rims, a
	// melted-wax look over any bare ground. Its tilt then goes on top of the bumped normal.
	// None on soil a height edit turned over: no rain has cut it yet.
	sn = normalize(sn + (terrain_detail_normal(wp, tm_macro_n, tm_detail_octaves, footprint) - tm_macro_n) * tm_unturned(wp));
)";
	}
	{
		// The layer blend ends here. In the bake pass it is the page (docs/ideas/terrain-virtual-texture.md):
		// 0: albedo (its square root, for the darks' precision in 8 bits), roughness; 1: the normal's x and z (y
		// from them: faces past the virtual texture's slope keep their own blend), porosity, 1 where baked;
		// 2: the rock, scree and sand shares and the bare share; 3: the gully floor and the moraine's stones over
		// the turf (where they show, the colour the page holds is the scree layer's: the turf is laid round them).
		const bool stone_h = layers[LAYER_SCREE].is_valid() && layers[LAYER_SCREE]->get_height_texture().is_valid();
		const String till_k = grass_tint_enabled ? (stone_h ? String("tm_till * smoothstep(0.5, 0.7, tm_stone_h)") : String("tm_till * 0.45")) : String("0.0");
		c += "\ttm_till_k = " + till_k + ";\n\t}\n";
	}
	if (rock_detail_enabled) {
		// Rock joints and loose stones where the ground is rock or scree (heightfield detail cannot reach steep faces).
		// The blend's pixels get both. A page holds the joints, and the stones too where its texels are coarse; one that leaves
		// the stones out (tm_vt_stones_apart()) gets them here. So no pixel runs the blend for the sake of its stones.
		c += R"(	if (tm_vt ? TM_STONES_READ && tm_stones_apart > 0.0 && w[1] > 1e-3 : !TM_VT_ANY && !TM_VT_CHEAP) {
		// The pixel's footprint on the ground as a ray cone's ellipse (Akenine-Moller et al. 2019, texture LOD for
		// ray tracing): the cone's width across the view, stretched by 1 / cos along it. No screen derivatives, so
		// the path tracer (which has none) filters exactly as the raster does.
		vec3 rd_v = tm_view_v;
		float rd_cone = max(length(rd_v) * tm_pix, tm_lod_fp);
		rd_v = normalize(rd_v);
		vec3 rd_t1 = cross(rd_v, wn);
		rd_t1 = dot(rd_t1, rd_t1) > 1e-8 ? normalize(rd_t1) : normalize(cross(wn, vec3(1.0, 0.0, 0.0) + vec3(0.0, 0.0, 1.0) * step(0.9, abs(wn.x))));
		vec3 rd_t2 = cross(wn, rd_t1);
		vec3 rd_dx = rd_t1 * rd_cone, rd_dy = rd_t2 * rd_cone / max(abs(dot(rd_v, wn)), 0.05);
		float rd_shade;
		TmRdNear rd_big = tm_rd_near_none(), rd_chip = tm_rd_near_none(); // the stones' cells: the march leaves them to the normal
		TmRdWarp rd_warp = tm_rd_warp_none();
		vec3 rd_stone;
		// Joints and beds on bare faces steeper than about 45 degrees (full past 57); gentler rock keeps the
		// generator's own detail.
		float rd_face = TM_VT_ANY || tm_vt ? 0.0 : clamp(w[0], 0.0, 1.0) * (1.0 - smoothstep(0.55, 0.72, wn.y));
		float rd_scree = clamp(w[1], 0.0, 1.0) * (1.0 - smoothstep(0.02, 0.25, tm_sand_all)) * (tm_vt ? tm_stones_apart : 1.0);
		// Inside scree_blocks_distance real stones (RockField3D's scree) lie on the talus: the shader keeps only their
		// bed of gravel and fines there, and its parallax blocks take over past it, over the last fifth.
		float rd_blocks = tm_scree_blocks_distance > 0.0 ? smoothstep(0.8 * tm_scree_blocks_distance, tm_scree_blocks_distance, tm_cam_d) : 1.0;
		if (IN_BAKE_PASS) {
			rd_scree *= 1.0 - tm_vt_stones_apart(tm_pix);
		}
		vec3 rd_p = wp;
		// Scree stones in parallax: full while a pixel spans under 3 cm, gone by 8 cm, where the stones themselves
		// have faded to their mean; past a few metres the steps grow with the pixel, so the far blocks keep their sides
		// (the normal alone drew them as flat slabs) at a bounded cost.
		// The footprint's long axis, not the cone's width: at a grazing angle the parallax of stones a pixel cannot
		// resolve along the view stretched into hard black hatching across far slopes.
		float rd_fp = max(length(rd_dx), length(rd_dy));
		float rd_h = IN_BAKE_PASS || (tm_vt && !RAY_IS_PRIMARY) ? 0.0 : TM_RD_STONE_H * tm_rock_detail_scale * rd_scree * rd_blocks * (1.0 - smoothstep(0.03, 0.08, rd_fp / tm_rock_detail_scale));
		if (rd_h > 0.002) {
			// No per-pixel jitter of the steps: the bisection finds the stones' sides without it, and jitter drew a
			// dither over the stones and their shadows wherever no temporal filter averages it out.
			const float rd_j = 0.5;
			float rd_depth, rd_sun;
			// The chips fade as in the normal (tm_rd_height): at full height past their clamp they beat into rings.
			// The stones shade the bed and each other from the sun, under the path tracer too (no faces to trace).
			rd_p = tm_rd_pom(wp, wn, rd_v, rd_h, rd_j, tm_rd_clamp(rd_fp / tm_rock_detail_scale, 0.18), rd_fp, relief_sun_direction(), rd_cone, rd_big, rd_chip, rd_warp, rd_depth, rd_sun);
			SUN_SHADOW *= rd_sun;
		}
		sn = tm_rock_detail(rd_p, wn, sn, rd_face, rd_scree, rd_blocks, rd_dx, rd_dy, rd_big, rd_chip, rd_warp, rd_shade, rd_stone);
		albedo *= rd_shade;
		if (rd_scree > 1e-3) {
			albedo *= mix(vec3(1.0), tm_rd_stone_color(rd_p, max(length(rd_dx), length(rd_dy)) / tm_rock_detail_scale, rd_stone), rd_scree * rd_blocks);
		}
	} else if (tm_vt && tm_stones_apart > 0.0) {
		// A hit that leaves the stones out (a diffuse bounce) takes their mean colour, as far ground does.
		float rd_blocks = tm_scree_blocks_distance > 0.0 ? smoothstep(0.8 * tm_scree_blocks_distance, tm_scree_blocks_distance, tm_cam_d) : 1.0;
		albedo *= 1.0 + 0.25 * tm_stones_apart * clamp(w[1], 0.0, 1.0) * (1.0 - smoothstep(0.02, 0.25, tm_sand_all)) * rd_blocks;
	}
)";
	}
	{
		if (cliff_self_shadow) {
			// Relief read from the pages (their normal and the faces' weathering hold the relief at the page's
			// texel): the ledges' shadow from the page's horizon toward the sun, one read. The blend per pixel marches
			// it, and so does the bake, for that horizon.
			// The blend per pixel tested its own normal right after the relief's (tm_cl_lit_n); the pages test theirs.
			// SUN_SHADOW multiplies: the rock detail's stones may have shaded it first.
			c += R"(	if (!IN_RAY_TRACING && (tm_cl_p.w > 0.0 || tm_cl_n.w > 0.0 || tm_cl_kj > 0.0)) { // the path tracer traces the ledges' own shadows
		float cl_fp = max(length(tm_view_v) * tm_pix, tm_lod_fp);
		float cl_eta = 1.0 - smoothstep(0.3, 0.6, cl_fp);
		vec3 cl_kk = vec3(tm_cl_p.w, tm_cl_n.w, tm_cl_kj) * cl_eta * (1.0 - smoothstep(0.6, 1.2, cl_fp));
		vec3 cl_l = IN_BAKE_PASS ? terrain_vt_sun.xyz : sun_direction();
		float cl_k = cl_kk.x + cl_kk.y + cl_kk.z;
		if (dot(cl_l, cl_l) > 0.5 && (IN_BAKE_PASS || dot(tm_vt ? sn : tm_cl_lit_n, cl_l) > 0.0) && cl_k > 0.5 * cl_fp) {
			vec3 cl_ll = normalize(inverse(mat3(MODEL_MATRIX)) * cl_l);
			float cl_j = fract(52.9829189 * fract(dot(FRAGCOORD.xy, vec2(0.06711056, 0.00583715))));
			vec3 cl_b = normalize(tm_cl_n.xyz);
			float cl_v;
			if (TM_PAGE_HORIZON) {
				cl_v = tm_cl_horizon_lit(cl_b, cl_ll, tm_cl_hz);
			} else {
				cl_v = tm_cl_shadow(tm_cl_p.xyz, cl_b, cl_kk, cl_ll, cl_fp, IN_BAKE_PASS ? 0.5 : cl_j, IN_BAKE_PASS);
			}
			if (IN_BAKE_PASS) {
				tm_cl_hz = cl_v;
			} else {
				SUN_SHADOW *= mix(1.0, cl_v, smoothstep(0.5 * cl_fp, cl_fp, cl_k));
			}
		}
	}
)";
		}
		c += "\tif (IN_BAKE_PASS) {\n";
		c += "\t\tvec3 bk_ax = INV_VIEW_MATRIX[2].xyz;\n\t\tvec3 bk_n = normalize(sn);\n";
		// In the page's axes (its camera's back the third, unsaid): detail bent past the camera's plane lies in it.
		c += "\t\tbk_n = normalize(bk_n - bk_ax * min(dot(bk_n, bk_ax), 0.0));\n";
		c += "\t\tvec2 bk_nn = bk_ax.y > 0.5 ? bk_n.xz : (abs(bk_ax.x) > 0.5 ? bk_n.zy : bk_n.xy);\n";
		// The Mobile renderer packs its pages into five atlases (TerrainVirtualTextureGPU's compact layout).
		c += "#if CURRENT_RENDERER == RENDERER_MOBILE\n";
		c += "\t\tBAKE_OUTPUT0 = vec4(sqrt(clamp(albedo, vec3(0.0), vec3(1.0))), 1.0);\n";
		c += "\t\tBAKE_OUTPUT1 = vec4(bk_nn * 0.5 + 0.5, clamp(rough, 0.0, 1.0), clamp(porosity, 0.0, 1.0));\n";
		c += "#else\n";
		c += "\t\tBAKE_OUTPUT0 = vec4(sqrt(clamp(albedo, vec3(0.0), vec3(1.0))), clamp(rough, 0.0, 1.0));\n";
		c += "\t\tBAKE_OUTPUT1 = vec4(bk_nn * 0.5 + 0.5, clamp(porosity, 0.0, 1.0), 1.0);\n";
		c += "#endif\n";
		c += "\t\tBAKE_OUTPUT2 = vec4(tm_rock_b, max(tm_stone_b - tm_rock_b, 0.0), tm_sand_b, clamp(tm_bare_g, 0.0, 1.0));\n";
		// 3.b: a side page's face: its depth from the bake camera over the slot's width; from above, the height over
		// the slot's width, wrapped (the relief's ledges: which of two surfaces at one point the page holds).
		c += "\t\tfloat bk_d = INV_VIEW_MATRIX[2].y > 0.5 ? 1.0 - abs(2.0 * fract(wp.y * PROJECTION_MATRIX[0][0] * 0.25) - 1.0) : clamp(dot(CAMERA_POSITION_WORLD - wp, INV_VIEW_MATRIX[2].xyz) * PROJECTION_MATRIX[0][0] * 0.5, 0.0, 1.0);\n";
		// 3.a: the ledges' horizon toward the sun.
		c += "\t\tBAKE_OUTPUT3 = vec4(clamp(tm_gully, 0.0, 1.0), clamp(tm_till_k, 0.0, 1.0), bk_d, tm_cl_hz);\n";
		// The blend's relief in metres (vertex()'s DISPLACEMENT reads it back from the pages, tm_vt_displacement).
		c += "\t\tBAKE_OUTPUT4 = tm_disp_m;\n";
		c += "\t}\n";
		c += "\tif (!IN_BAKE_PASS) {\n";
	}
	c += R"(	float tm_gc_spec = 1.0;
	float tm_gc_any = 0.0;
	if (tm_gc_on) {
		// Past each ground detail class's reach: its grains' aggregate (see tm_gc_cover).
		vec3 gc_v = wp - CAMERA_POSITION_WORLD;
		float gc_d = length(gc_v);
		vec3 gc_hid = smoothstep(tm_gc_reach - 0.25 * tm_gc_band, tm_gc_reach + 0.75 * tm_gc_band, vec3(gc_d));
		if (max(gc_hid.x, max(gc_hid.y, gc_hid.z)) > 0.0) {
			vec3 gc_type_col;
			vec3 gc_cov = tm_gc_cover(wp.xz, gc_type_col) * gc_hid;
			// No noise where no deposit lies: it only shapes the cover.
			if (max(gc_cov.x, max(gc_cov.y, gc_cov.z)) > 0.0) {
			// Patchy below the map's metre (two octaves): a deposit is never an even smear.
			float gc_patch = 0.7 + 0.45 * tm_gc_noise(wp.xz * 0.9) + 0.2 * (tm_gc_noise(wp.xz * 3.1 + 7.0) - 0.5);
			gc_cov *= gc_patch;
			// Where a deposit thins out its edge is ragged, not a smooth fade: the thin cover is cut by the same patch
			// noise (with a finer octave), so the aggregate's edge breaks up as the stones' own does.
			float gc_rag = tm_gc_noise(wp.xz * 0.6 + 3.0) - 0.5 + 0.6 * (tm_gc_noise(wp.xz * 1.7 + 11.0) - 0.5);
			gc_cov *= smoothstep(vec3(0.0), vec3(1.0), gc_cov * 8.0 + 1.5 * gc_rag);
			// And the mean is never flat: clusters a few grains wide, lighter and darker (a third octave).
			float gc_clump = 0.85 + 0.3 * tm_gc_noise(wp.xz * 5.3 + 1.0);
			if (max(gc_cov.x, max(gc_cov.y, gc_cov.z)) > 0.002) {
				vec3 gc_view = gc_v / max(gc_d, 1e-4);
				float gc_cv = max(abs(dot(gc_view, wn)), 0.05);
				float gc_fp = max(gc_d * 2.0 / (abs(PROJECTION_MATRIX[1][1]) * VIEWPORT_SIZE.y) / sqrt(max(gc_cv, 0.1)), tm_lod_fp); // across and along the view, their mean
				// Seen from the side the grains stand up off the bed and hide it (a grain about 0.6 of its width tall), and
				// a low sun puts the bed between them in their shade: the aggregate's view and light dependence (Meng et
				// al. 2015), as Poisson cover of grains whose shadow and silhouette lengthen with the tangent of the angle.
				float gc_tv = sqrt(1.0 - gc_cv * gc_cv) / gc_cv;
				vec3 gc_l = relief_sun_direction();
				float gc_ts = 0.0;
				float gc_back = 0.0;
				if (dot(gc_l, gc_l) > 0.5) {
					float cs = max(dot(gc_l, wn), 0.05);
					gc_ts = sqrt(max(1.0 - cs * cs, 0.0)) / cs;
					// Against a low sun the grains show the camera their shaded sides.
					vec3 lf = gc_l - wn * dot(gc_l, wn);
					vec3 vf = gc_view - wn * dot(gc_view, wn);
					gc_back = max(dot(normalize(lf + 1e-5), normalize(vf + 1e-5)), 0.0) * min(gc_ts / 2.0, 1.0);
				}
				// The grains carry the ground's dust (as the field's own grains do: half their colour from far off).
				vec3 gc_stone = mix(gc_type_col, albedo, 0.5);
				vec3 gc_n = vec3(0.0);
				float gc_any = 0.0;
				float gc_shade = 1.0;
				// Fine first, so the larger grains lie over them.
				for (int k = 2; k >= 0; k--) {
					float cov = gc_cov[k];
					if (cov <= 0.002) {
						continue;
					}
					float s = tm_gc_size[k];
					// Single grains while a pixel spans under about a third of one, their mean once it spans more than one (as the
					// drawn stones, which still speckle at a pixel each).
					float res = smoothstep(0.35, 1.2, gc_fp / s);
					float tone;
					vec3 gn;
					float hit = res < 1.0 ? tm_gc_grain(wp.xz, s, cov, tone, gn) : 0.0;
					// The mean: the share of the view the grains fill, at their mean tone (lit tops, shaded sides).
					// (0.8 and 0.75 matched to frames with every grain drawn, from above and at eye height.)
					float seen = 1.0 - exp(-0.8 * cov * (1.0 + 0.75 * gc_tv));
					float shaded = 1.0 - exp(-cov * 0.2 * gc_ts);
					float f = mix(hit, seen, res);
					float t = mix(tone, (0.95 - 0.15 * min(gc_ts / 3.0, 1.0)) * (1.0 - 0.3 * gc_back), res);
					albedo = mix(albedo, gc_stone * t * mix(1.0, gc_clump, res), f * mix(1.0, gc_clump, res));
					// The bed still seen lies partly in their shadow.
					gc_shade *= 1.0 - res * (1.0 - seen) * shaded;
					gc_n = mix(gc_n, gn - vec3(0.0, 1.0, 0.0), hit * (1.0 - res));
					gc_any = max(gc_any, f);
				}
				sn = normalize(sn + gc_n);
				SUN_SHADOW *= gc_shade;
				// The grains hide the bed's sheen, and being rough and in each other's shade send back little of their own
				// (their roughness goes on after the wet sand's gloss, below).
				tm_gc_spec = 1.0 - gc_any;
				tm_gc_any = gc_any;
			}
			}
		}
	}
)";
	if (far_blend_enabled) {
		c += "\tvec3 tm_bare = albedo;\n\tfloat tm_far_t = 0.0;\n\tfloat tm_far_cover = 0.0;\n";
	}
	if (ground_deform_enabled) {
		// The soil under the cover, for where the ground is broken open (below).
		c += "\tvec3 tm_soil = albedo;\n\tfloat tm_exposed = 0.0;\n";
	}
	// The bare ground under the cover, for the stand's trails and rooting (below).
	c += "\tvec3 tm_stand_bare = albedo;\n";
	if (grass_tint_enabled) {
		c += "\tvec3 tm_turf_less = albedo;\n\tvec4 tm_grass = grass_ground_state(wp);\n\tif (tm_bare_g < 1.0) {\n\t\talbedo = mix(grass_ground_at(wp, albedo, tm_grass, max(length(tm_view_v) * tm_pix, tm_lod_fp)), albedo, tm_bare_g);\n\t}\n"; // no turf on the bare patches (the blades skip them too)
		// Moraine till keeps its stones above the turf: the scree layer's tallest blocks stand out of the sward
		// (a grassed moraine is soil and grass with boulders through it, not a meadow).
		// Without a scree height map there are no blocks to pick out: the till keeps the stones' share as a tint.
		const bool stone_h = layers[LAYER_SCREE].is_valid() && layers[LAYER_SCREE]->get_height_texture().is_valid();
		// A page has them in its own colour: where they show the blend it was baked from is the scree layer's.
		c += "\tif (tm_till_k > 0.0) {\n\t\talbedo = mix(albedo, tm_vt ? tm_turf_less : alb[1], tm_till_k);\n\t}\n";
		// Plants thinned away by distance leave their colour on the ground (VegetationField3D).
		c += "\talbedo = mix(vegetation_far(wp, albedo, CAMERA_POSITION_WORLD), albedo, tm_bare_g);\n";
	}
	if (far_blend_enabled) {
		// Far ground: the bare ground under the plant cover's colour by its cover share, taking over from the near
		// grass tint and vegetation_far() between far_start and far_start + far_fade (one source for both: the
		// vegetation builds the cover map from the same colours). Before rain and snow, which still lie on it.
		// far_start_from_vegetation: the blend ends where a streaming field's placed plants end.
		c += far_start_from_vegetation ? "\tfloat tm_fs = vegetation_near_radius > 0.0 ? max(vegetation_near_radius - tm_far_fade, 0.0) : tm_far_start;\n" : "\tfloat tm_fs = tm_far_start;\n";
		c += R"(	if (terrain_cover_rect.z > 0.0) {
		float far_t = smoothstep(tm_fs, tm_fs + tm_far_fade, length(wp - CAMERA_POSITION_WORLD));
		vec2 cuv = (wp.xz - terrain_cover_rect.xy) / terrain_cover_rect.zw;
		if (far_t > 0.0 && all(greaterThanEqual(cuv, vec2(0.0))) && all(lessThanEqual(cuv, vec2(1.0)))) {
			vec4 cover = textureLod(terrain_cover_map, cuv, 0.0);
			vec3 cs = cover.rgb;
			vec3 cover_lin = mix(cs / 12.92, pow((cs + 0.055) / 1.055, vec3(2.4)), step(vec3(0.04045), cs));
)";
		if (grass_tint_enabled) {
			// The same sun-azimuth lobes as grass_ground()'s far sward (the bake of the blades): brighter looking
			// down-sun, darker into it, so the far cover and the grass fields agree at any heading.
			c += R"(			vec2 tm_to = wp.xz - grass_ground_view.xz;
			float tm_to_len = length(tm_to);
			if (grass_ground_sun.z > 0.0 && tm_to_len > 1e-3) {
				float c1 = dot(tm_to / tm_to_len, grass_ground_sun.xy);
				cover_lin *= max(1.0 + grass_ground_sun.z * (grass_ground_far_lobe1.rgb * c1 + grass_ground_far_lobe2.rgb * (2.0 * c1 * c1 - 1.0)), vec3(0.1));
			}
			// The cover map holds the far colour at a 30 degree sun; this scales it to the sun's elevation, as the
			// grass fields' own far colour does.
			cover_lin *= grass_ground_far_scale.rgb;
)";
		}
		// The cover map is 4 m texels blurred over 12 m: one flat colour per field. A canopy seen from afar is
		// clumps and gaps: tone varies over 12 m and 2 m (and 0.4 m while a pixel is finer than that), and where the
		// clumps thin the bare ground's own texture shows through, so far meadows and banks are not painted planes.
		c += R"(
			float tm_cv1 = tm_vn(wp * 0.083 + 5.0);
			float tm_cv2 = tm_vn(wp * 0.5 + 9.0);
			float tm_cv3 = TM_FAR ? 0.5 : mix(tm_vn(wp * 2.5 + 13.0), 0.5, smoothstep(0.1, 0.4, tm_hb_fp));
			cover_lin *= (0.8 + 0.4 * tm_cv1) * (0.86 + 0.28 * tm_cv2) * (0.9 + 0.2 * tm_cv3);
			cover_lin *= mix(vec3(1.06, 1.0, 0.86), vec3(0.95, 1.0, 1.08), tm_cv1);
			float tm_ca = cover.a * smoothstep(0.2, 0.5, 0.4 * tm_cv1 + 0.6 * tm_cv2);
			albedo = mix(albedo, mix(tm_bare, cover_lin, mix(cover.a, tm_ca, 0.6)), far_t);
			tm_far_t = far_t;
			tm_far_cover = cover.a;
		}
	}
)";
	}
	if (ground_deform_enabled) {
		// Ruts, digs, puddles and tracked mud open the meadow's cover: the soil layer's own colour shows there, its
		// edge broken by noise, before the turned ground's tint (darker, wet) goes over it. Before the stones' damp
		// soil below: the stones still sit in a print, and their damp ring stays on it (else a print in gravel shows
		// pale dry soil between them).
		c += R"(	tm_exposed = ground_deform_exposed(wp);
	if (tm_exposed > 0.0) {
		tm_exposed = clamp(tm_exposed * (0.75 + 0.5 * (TM_FAR ? 0.5 : tm_vn(wp * 6.0 + 11.0))), 0.0, 1.0);
		albedo = mix(albedo, tm_soil, tm_exposed);
	}
)";
	}
	// Rill and gully floors carry no sward (the flow scours it) and stay damp after rain: wet soil and gravel darken by
	// a fifth to a third (Lobell and Asner 2002), and read a little smoother.
	c += R"(	if (tm_gully > 0.0) {
		albedo = mix(albedo, tm_stand_bare * 0.78, tm_gully);
		rough = mix(rough, rough * 0.85, tm_gully);
	}
)";
	// The stand's worn trails and boar rooting (WorldStand through Landscape3D's stand map; docs/ideas/terrain-material.md).
	// A trail walked bare: the cover gone, the soil packed (Cole 1995; Liddle 1997: trampled soil is denser, its litter
	// and fine relief worn off), darker and browner, smoother, its clods pressed flat; the tread's edge broken by noise. Rooting: boar turn the topsoil over in patches (Bueno 2013; Welander 2000),
	// dark moist humus in loose clods, the cover gone, fading as it dries and the field layer closes over it (1 to 2
	// years). Neither on bare rock faces or sand. Ground detail lays the stones and vegetation the litter on both.
	// The cheap camera hit (TM_VT_CHEAP) only asks whether there is any here: the whole shader draws them. So do the salt
	// bloom, the rime and the snow below. Wetness and frost stay: a map read and a few sums, and rain covers all ground.
	c += R"(	if (terrain_stand_rect.z > 0.0) {
		vec2 suv = (wp.xz - terrain_stand_rect.xy) / terrain_stand_rect.zw;
		if (all(greaterThan(suv, vec2(0.0))) && all(lessThan(suv, vec2(1.0)))) {
			vec4 st = textureLod(terrain_stand_map, suv, 0.0);
			vec2 sedge = min(suv, 1.0 - suv);
			float sfade = smoothstep(0.0, 0.06, min(sedge.x, sedge.y));
			float sground = (1.0 - w[0]) * (1.0 - w[4]) * TM_SC_SGROUND smoothstep(0.55, 0.8, tm_macro_n.y) * sfade;
			if (TM_VT_CHEAP && ((st.r > 0.0 && sground > 0.0) || st.g > 0.0)) {
				NEEDS_FULL_HIT = true;
			}
			if (TM_FAR && st.r > 0.0 && sground > 0.0) {
				// The tread without its noise, prints and banks: their means over it (sampled over the noise).
				float tr = smoothstep(0.13, 0.63, st.r) * sground;
				float tdamp = 0.16 * smoothstep(0.5, 0.9, st.r);
				albedo = mix(albedo, mix(tm_stand_bare, vec3(0.085, 0.062, 0.042), 0.65) * mix(1.0, 0.62, tdamp), tr);
				rough = mix(rough, rough * mix(0.9, 0.7, tdamp), tr);
				sn = normalize(mix(sn, tm_macro_n, 0.55 * tr));
			}
			if (!TM_VT_CHEAP && !TM_FAR && st.r > 0.0 && sground > 0.0) {
				float tn = tm_vn(wp * vec3(2.2, 0.0, 2.2) + 31.0);
				// A tread's edge is fairly sharp (the sward stands right up to it), ragged at two scales.
				float tr = smoothstep(0.28, 0.48, st.r + (tn - 0.5) * 0.4 + (tm_vn(wp * 9.0 + 5.0) - 0.5) * 0.15) * sground;
				// Trodden soil as the sward's own paths draw it (grass_path_soil): compacted, darker and browner than
				// loose ground (Liddle 1997), damp in the hollows feet press into it.
				vec3 tpack = mix(tm_stand_bare, vec3(0.085, 0.062, 0.042), 0.65) * (0.85 + 0.3 * tm_vn(wp * 2.3 + 9.1));
				float tdamp = smoothstep(0.55, 0.75, tm_vn(wp * 0.7 + 4.4) * 0.7 + tm_vn(wp * 3.1) * 0.3) * smoothstep(0.5, 0.9, st.r);
				tpack *= mix(1.0, 0.62, tdamp);
				albedo = mix(albedo, tpack, tr);
				rough = mix(rough, rough * mix(0.9, 0.7, tdamp), tr);
				sn = normalize(mix(sn, tm_macro_n, 0.55 * tr));
				// The tread is worn down into the ground (a few to some 10 cm on a busy game trail; Cole 1995): its
				// banks as a normal from the wear map's slope, steeper where the sward's turf breaks off at the edge.
				vec2 sdu = vec2(1.0 / float(textureSize(terrain_stand_map, 0).x), 0.0);
				float stx = textureLod(terrain_stand_map, suv + sdu.xy, 0.0).r - textureLod(terrain_stand_map, suv - sdu.xy, 0.0).r;
				float stz = textureLod(terrain_stand_map, suv + sdu.yx, 0.0).r - textureLod(terrain_stand_map, suv - sdu.yx, 0.0).r;
				vec2 sgrad = vec2(stx, stz) / (2.0 * sdu.x * terrain_stand_rect.z); // wear per metre
				float tdepth = 0.08 * sground;
				vec2 tbank = tdepth * sgrad * (0.6 + 0.8 * tn);
				// The turf's broken edge: a narrow band of crumbled soil and torn roots under the lip, in its shade.
				float tedge = smoothstep(0.1, 0.45, tr) * (1.0 - smoothstep(0.55, 0.9, tr));
				albedo *= mix(1.0, 0.72 + 0.2 * tm_vn(wp * 14.0 + 2.0), tedge);
				// Hoof and foot pocking in the tread: shallow prints a hand across, softened where the soil is dry.
				vec3 hq = wp * 5.5;
				float h0 = tm_vn(hq + 17.0);
				float hx = tm_vn(hq + vec3(0.11, 0.0, 0.0) + 17.0);
				float hz = tm_vn(hq + vec3(0.0, 0.0, 0.11) + 17.0);
				vec2 hgrad = vec2(hx - h0, hz - h0) / 0.02 * 0.012; // about 1 cm deep
				sn = normalize(sn + vec3(tbank.x, 0.0, tbank.y) - vec3(hgrad.x, 0.0, hgrad.y) * smoothstep(0.4, 0.9, tr));
				albedo *= mix(1.0, 0.85 + 0.3 * h0, 0.6 * tr); // the prints hold damp and fines darker
				// Grit the feet have bared: coarse sand and small chips, lighter and darker, while a pixel resolves them.
				float tgrit = tm_vn(wp * 38.0 + 29.0);
				float tgr = (1.0 - smoothstep(0.01, 0.04, tm_hb_fp)) * tr;
				albedo *= mix(1.0, tgrit > 0.72 ? 1.35 : (tgrit < 0.25 ? 0.7 : 1.0), 0.7 * tgr);
			}
			// Soil a height edit turned over (a crater, a trench's spoil): all of it, not in patches, on its walls too
			// whatever lay there before, thinning to scattered clods at its edge.
			float turned = TM_VT_CHEAP ? 0.0 : tm_turned_cover(wp, st.a, suv, tm_macro_n.y);
			// The share of it the turned soil's scan is already on (soil and alluvium, not rock or scree).
			float tscan = TM_MUD_SCAN * smoothstep(0.0, 0.3, st.a) * clamp((w[2] + w[3]) / max(w[0] + w[1] + w[2] + w[3] + w[4], 1e-3), 0.0, 1.0);
			if (TM_FAR && st.g > 0.0 && max(sground, turned) > 0.0) {
				// Rooted or turned soil without its clods: the same means.
				float rt = st.a > 0.0 ? turned : smoothstep(0.18, 0.64, 0.5 * (0.6 + 0.5 * st.g)) * smoothstep(0.0, 0.25, st.g) * sground;
				vec3 humus = mix(mix(vec3(0.062, 0.046, 0.033), vec3(0.11, 0.085, 0.06), 0.19), tm_stand_bare * 0.75, (1.0 - st.g) * 0.6);
				humus = mix(humus, tm_stand_bare, tscan);
				float tlight = mix(0.84, clamp(dot(tm_stand_bare, vec3(0.333)) / dot(TM_HUMUS, vec3(0.333)), 0.3, 2.5), tscan);
				humus = mix(humus, tm_burn_tint(wp, st.b, 1.0) * tlight, st.b * smoothstep(0.0, 0.3, st.a));
				albedo = mix(albedo, humus, rt * mix(0.55, 1.0, st.g));
				rough = mix(rough, mix(0.97, 0.8, 0.5 * st.g), rt);
			}
			if (!TM_VT_CHEAP && !TM_FAR && st.g > 0.0 && max(sground, turned) > 0.0) {
				// Rooted in patches (a sounder works the ground in strips and pits), the patch's edge ragged.
				float rp = tm_vn(wp * 0.6 + 23.0) * 0.6 + tm_vn(wp * 2.1 + 3.0) * 0.4;
				float rt = smoothstep(0.32, 0.5, rp * (0.6 + 0.5 * st.g)) * smoothstep(0.0, 0.25, st.g) * sground;
				rt = st.a > 0.0 ? turned : rt;
				if (rt > 0.0) {
					// Clods: lumps a hand to a fist across, their faces catching the light.
					float e = 0.02;
					vec3 cq = wp * 7.0;
					float c0 = tm_vn(cq) + 0.5 * tm_vn(cq * 2.3 + 5.0);
					float cx = tm_vn(cq + vec3(e * 7.0, 0.0, 0.0)) + 0.5 * tm_vn((cq + vec3(e * 7.0, 0.0, 0.0)) * 2.3 + 5.0);
					float cz = tm_vn(cq + vec3(0.0, 0.0, e * 7.0)) + 0.5 * tm_vn((cq + vec3(0.0, 0.0, e * 7.0)) * 2.3 + 5.0);
					vec2 cg = vec2(cx - c0, cz - c0) / e * 0.05;
					float fresh = st.g;
					// Turned humus: dark and moist while fresh, greying as it dries; the bare soil's own tint kept.
					vec3 humus = mix(vec3(0.062, 0.046, 0.033), vec3(0.11, 0.085, 0.06), smoothstep(0.6, 1.4, c0));
					humus = mix(humus, tm_stand_bare * 0.75, (1.0 - fresh) * 0.6);
					// Overturned sods among the humus: the turf's own colour on the clods' tops, browning as they die.
					float sod = smoothstep(1.05, 1.25, c0) * smoothstep(0.4, 0.6, tm_vn(wp * 1.7 + 61.0));
					humus = mix(humus, albedo * vec3(0.8, 0.7, 0.55), sod * 0.7 * (1.0 - smoothstep(0.5, 0.9, st.a)));
					// With the turned soil's scan, its crumbs instead of the noise's clods.
					humus = mix(humus, tm_stand_bare, tscan);
					float tlight = mix(mix(0.75, 1.25, smoothstep(0.6, 1.4, c0)), clamp(dot(tm_stand_bare, vec3(0.333)) / dot(TM_HUMUS, vec3(0.333)), 0.3, 2.5), tscan);
					// The scorch on it: soot in the clods, over the soil's own light and dark.
					humus = mix(humus, tm_burn_tint(wp, st.b, 1.0) * tlight, st.b * smoothstep(0.0, 0.3, st.a));
					albedo = mix(albedo, humus, rt * mix(0.55, 1.0, fresh));
					rough = mix(rough, mix(0.97, 0.8, fresh * smoothstep(1.0, 0.5, c0)), rt);
					sn = normalize(sn - vec3(cg.x, 0.0, cg.y) * rt * mix(0.4, 1.0, fresh) * mix(1.0, 0.35, tscan));
				}
			}
		}
	}
)";
	// Frost-sorted ground (RockField3D frost_sorting, the same gate and stone share its stones are placed by): the fine
	// centres of sorted circles and stripes are frost boils, bare silt and clay heaved up each winter so no sward
	// holds, wet through the thaw (Washburn 1956; Walker et al. 2004, frost-boil ecosystems; Kessler and Werner 2003):
	// a pale grey-brown silt, darker and smoother wet. The stone borders take a gravel lag between the stones.
	c += R"(	if (terrain_frost_rect.z > 0.0) {
		vec2 fuv = (wp.xz - terrain_frost_rect.xy) / terrain_frost_rect.zw;
		if (all(greaterThanEqual(fuv, vec2(0.0))) && all(lessThanEqual(fuv, vec2(1.0)))) {
			vec3 fr = textureLod(terrain_frost_map, fuv, 0.0).rgb;
			vec2 fe = min(fuv, 1.0 - fuv);
			float fg = fr.r * smoothstep(0.0, 0.15, min(fe.x, fe.y)) * smoothstep(0.65, 0.85, wn.y); // the map's last 10 m fade (the far cover maps carry the borders' stones on)
			if (fg > 0.0) {
				// Frost heave domes the centres (b, RockField3D's dome share) about 30 cm over the stone borders (the
				// top of the 5 to 30 cm measured, so it reads at eye level): the normal bends by its slope from the
				// texels three either side.
				float fdx = 3.0 / float(textureSize(terrain_frost_map, 0).x);
				vec2 fdh = TM_FAR ? vec2(0.0) : vec2(textureLod(terrain_frost_map, fuv + vec2(fdx, 0.0), 0.0).b - textureLod(terrain_frost_map, fuv - vec2(fdx, 0.0), 0.0).b, textureLod(terrain_frost_map, fuv + vec2(0.0, fdx), 0.0).b - textureLod(terrain_frost_map, fuv - vec2(0.0, fdx), 0.0).b);
				fdh *= 0.3 / (2.0 * fdx * terrain_frost_rect.z);
				sn = normalize(sn - vec3(fdh.x, 0.0, fdh.y) * smoothstep(0.0, 0.15, min(fe.x, fe.y)));
				float fn = TM_FAR ? 0.5 : tm_vn(wp * 2.3 + 61.0);
				float fm = TM_FAR ? 0.66 : tm_vn(wp * 0.9 + 23.0); // 0.66: the mean of the bands it is read through below
				// Wide transitions: the fines thin out into the border over the share's whole range, as the sorting does.
				float centre = (1.0 - smoothstep(0.05, 0.65, fr.g + 0.2 * (fn - 0.5))) * fg;
				float border = smoothstep(0.35, 0.95, fr.g) * fg;
				float grain = TM_FAR ? 0.5 : tm_vn(wp * 19.0 + 7.0);
				// Silt and clay (a grey-brown, dry about 0.15 in this material's linear albedo; wet about 0.6 of that, darker than the stones round it as
				// in field photographs of sorted circles), drying out first in patches; a little of the ground's own colour stays (algal crusts, the last of the sward).
				vec3 silt = vec3(0.15, 0.13, 0.105) * (0.88 + 0.24 * grain) * mix(0.6, 1.0, smoothstep(0.6, 0.85, fm));
				// The crown drains and dries first; the margin against the stones stays wet and dark.
				silt *= mix(0.6, 1.25, smoothstep(0.1, 0.75, fr.b));
				albedo = mix(albedo, silt, 0.85 * centre);
				rough = mix(rough, mix(0.78, 0.92, smoothstep(0.6, 0.85, fm)), centre); // damp, not puddled: matte
				vec3 lag = vec3(0.15, 0.145, 0.135) * (0.75 + 0.5 * grain);
				albedo = mix(albedo, lag, 0.2 * border);
				rough = mix(rough, max(rough, 0.9), border);
			}
		}
	}
)";
	// Where stones sit (RockField3D.ground_contact): the soil beside them kept damp (darker, smoother: porous darkening
	// as for wet sand, Lagarde 2013) and the fines banked on their uphill side, a finer, browner skin with a little
	// grit, so a stone reads as sitting in the ground. Edges broken by noise; none on bare rock faces.
	c += R"(	if (rock_contact_rect.z > 0.0) {
		vec2 kuv = (wp.xz - rock_contact_rect.xy) / rock_contact_rect.zw;
		if (all(greaterThanEqual(kuv, vec2(0.0))) && all(lessThanEqual(kuv, vec2(1.0)))) {
			vec2 k = textureLod(rock_contact_map, kuv, 0.0).rg;
			if (max(k.r, k.g) > 0.0) { // no noise away from the stones
			float kn = TM_FAR ? 0.5 : tm_vn(wp * 3.1 + 17.0);
			float soft = smoothstep(0.5, 0.85, wn.y); // ground, not rock faces
			float damp = smoothstep(0.0, 0.8, k.r * (0.8 + 0.4 * kn)) * soft;
			float fines = smoothstep(0.15, 0.85, k.g * (0.7 + 0.6 * (TM_FAR ? 0.5 : tm_vn(wp * 7.3 + 5.0)))) * soft;
			float grit = TM_FAR ? 0.5 : tm_vn(wp * 38.0 + 3.0);
			vec3 fcol = albedo * vec3(0.72, 0.62, 0.48) * (grit > 0.74 ? 1.5 : (grit < 0.22 ? 0.65 : 1.0));
			albedo = mix(albedo, fcol, fines);
			albedo *= mix(1.0, 0.42, damp);
			rough = mix(rough, rough * 0.75, damp);
			}
		}
	}
)";
	// Far stones (RockField3D's far tier): past where the rockfall blocks and boulders thin out (whole to 300 m, thinned
	// to 600 m), their colour and plan cover from the rocks' 32 m map carries them out to 4 km, so a boulder field
	// stays a stony slope at range instead of fading to the bare layers. Fades at the map's edge.
	c += R"(	if (rock_far_cover_rect.z > 0.0) {
		vec2 fuv = (wp.xz - rock_far_cover_rect.xy) / rock_far_cover_rect.zw;
		if (all(greaterThanEqual(fuv, vec2(0.0))) && all(lessThanEqual(fuv, vec2(1.0)))) {
			vec4 fc = textureLod(rock_far_cover_map, fuv, 0.0);
			// From where that texel's drawn stones stop (a river bed's near its layer's radius; the rest 250 to 700 m).
			vec2 fr = textureLod(rock_far_reach_map, fuv, 0.0).rg * 2040.0;
			fr = fr.y > 0.0 ? fr : vec2(250.0, 700.0);
			float far_k = smoothstep(fr.x, max(fr.y, fr.x + 1.0), length(wp - CAMERA_POSITION_WORLD));
			vec2 edge = min(fuv, 1.0 - fuv);
			far_k *= smoothstep(0.0, 0.05, min(edge.x, edge.y));
			if (fc.a * far_k > 0.0) {
				float k = fc.a * far_k * 0.8 * (0.8 + 0.4 * tm_vn(wp * 0.03 + 41.0));
				albedo = mix(albedo, fc.rgb, k);
				rough = mix(rough, max(rough, 0.85), k);
			}
		}
	}
)";
	// Saturated sand: below the swash's reach (some 0.4 to 0.9 m over the still sea, wandering with the waves' runup)
	// and under the sea, beach and bar sand is wet through: darker and glossier (porous darkening, Lagarde 2013), so a
	// bar just awash reads as the sea's wet floor and not a pale dry plate laid on the water. Over the live sea level:
	// the mean one plus the tide now (sea_tide), so the band rises and falls with it.
	c += R"(	{
		float soaked = 0.0;
		if (w[4] > 0.0 && wp.y - tm_sea_level - sea_tide < 0.9) { // no noise off the sand or above the highest runup
			float runup = mix(0.4, 0.9, tm_vn(vec3(wp.x / 23.0, 0.0, wp.z / 23.0)));
			soaked = w[4] * (1.0 - smoothstep(runup * 0.6, runup, wp.y - tm_sea_level - sea_tide));
		}
		albedo *= mix(1.0, 0.55, soaked);
		rough = mix(rough, rough * 0.45, soaked);
		tm_sand_dry = 1.0 - soaked;
		// The grains past the ground detail's reach stay rough on a wet bed.
		rough = mix(rough, 0.72, tm_gc_any);
	}
)";
	if (ground_deform_enabled) {
		// Freshly turned ground is darker until it dries; the mud's detail as BaseMaterial3D draws it on the plain patch
		// (material.cpp ground_mud_prepare(), read once): its rims drier than its floors (step 3), a deep rut's subsoil
		// (step 6) and a tyre's smear in streaks along the rut (step 4).
		c += R"(	vec4 ground_d;
	vec4 ground_h4;
	vec4 ground_mud;
	ground_mud_prepare(wp, ground_d, ground_h4, ground_mud);
	vec2 gd = ground_mud_rim_tint(vec2(ground_d.b, ground_d.a < 0.0 ? 1.0 : ground_d.a), ground_mud_rim(ground_mud));
	albedo *= gd.x;
	rough = clamp(rough * gd.y, 0.0, 1.0);
	albedo = min(albedo * ground_mud_subsoil(wp.xz, ground_d.r, wn.y, ground_mud.x), vec3(0.9));
	{
		vec3 gts = ground_mud.x > 0.0 ? ground_tyre_smear(wp.xz, ground_d, ground_h4, sn.y, length(tm_dpx)) : vec3(0.0, 0.0, 1.0);
		if (gts.z != 1.0) {
			rough = clamp(rough * mix(1.0, gts.z, ground_mud.x), 0.02, 1.0);
			sn = normalize(sn - vec3(gts.x * ground_mud.x, 0.0, gts.y * ground_mud.x));
		}
	}
)";
		// Wind ripples past their real geometry (GroundSurface3D's 4 m window): the grown field's slope as a normal
		// over the sand of the patch, as BaseMaterial3D draws it, and past the patch over the dune field's sand
		// (far_ripples), by this material's sand share.
		c += "\tvec3 gr_sort;\n\tvec3 gr_far = ground_ripple_far_slope(wp.xz, length(tm_dpx), wn.y, tm_sand_b, gr_sort);\n\tsn = normalize(sn - vec3(gr_far.x, 0.0, gr_far.y));\n\talbedo *= gr_far.z * gr_sort;\n";
		// Rain pits (GroundSurface3D rain_pits), as BaseMaterial3D draws them: on this material's sand, none in prints.
		c += R"(	{
		vec4 gm6 = ground_sand_meta6();
		if (gm6.x > 0.0) {
			float gpt;
			vec2 gps = ground_rain_pits(wp.xz, gm6.x * tm_sand_b * (1.0 - smoothstep(0.003, 0.008, abs(ground_deform_relief(wp.xz)))), gm6.z, length(tm_dpx), gpt);
			albedo *= gpt;
			sn = normalize(sn - vec3(gps.x, 0.0, gps.y));
		}
	}
)";
	}
	c += "\tfloat metallic = 0.0;\n\tfloat specular = 0.5 * tm_gc_spec;\n";
	if (grass_tint_enabled) {
		// The sward hides the soil's sheen (GrassField3D): without it the meadow past the blades reads pale grey.
		c += "\tspecular = mix(grass_ground_specular_at(wp, specular, tm_grass), specular, tm_bare_g);\n";
	}
	if (far_blend_enabled) {
		// Past far_start the cover map hides the sheen by its cover share, as the sward does near.
		c += "\tspecular = mix(specular, mix(0.5, 0.1, tm_far_cover), tm_far_t);\n";
	}
	if (ground_deform_enabled) {
		// The opened soil keeps its sheen (the sward hid it; the ground detail's stones still cover it); standing water in ruts (mud stage 2) and the clay it
		// carries (round 3), as BaseMaterial3D draws them (material.cpp ground_water_look()).
		c += R"(	specular = mix(specular, 0.5 * tm_gc_spec, tm_exposed);
	{
		float gwd = ground_deform_water(wp);
		if (gwd > 0.0) {
			// The mud's lumps and the sand's ripples and grain under it fill first and a crest just clear of it stays
			// soaked (step 2, as material.cpp).
			float gring = ground_mud.y > gwd ? 1.0 - smoothstep(0.0, 0.006, ground_mud.y - gwd) : 0.0;
			gwd = max(gwd - ground_mud.y, 0.0);
			albedo *= mix(1.0, 0.52, gring * (1.0 - clamp(ground_wet_at(wp, wn).x, 0.0, 1.0)));
			rough = mix(rough, 0.25, gring);
			sn = normalize(mix(sn, wn, 0.5 * gring));
			vec4 gwl = ground_water_look(gwd, ground_wet_at(wp, wn).x, ground_deform_water_mud(wp));
			albedo *= gwl.x;
			rough = mix(rough, gwl.z, max(gwl.y, 0.85 * gwl.w));
			specular = mix(specular, 0.25, max(gwl.y, gwl.w));
			sn = normalize(mix(sn, wn, max(gwl.y, 0.6 * gwl.w)));
		}
	}
)";
	}
	if (marking_texture.is_valid()) {
		// Drawn lines (docs/ideas/survey-terrain.md, item 4): the stroke's rectangle distance from its two baked
		// distances, exact under bilinear filtering (each is linear over a texel), so edges and dash ends stay sharp;
		// antialiased over the pixel's footprint (Green 2007). A stroke thinner than the footprint is drawn a footprint
		// wide at its share of it (phone-wire AA, Persson 2012), so far lines fade instead of breaking up. Not in the
		// virtual texture's pages (IN_BAKE_PASS): they are drawn over them at the pixel's own resolution.
		c += R"(	if (!IN_BAKE_PASS) {
		vec2 mk_uv = (wp.xz - tm_mk_rect.xy) / tm_mk_rect.zw;
		if (all(greaterThanEqual(mk_uv, vec2(0.0))) && all(lessThanEqual(mk_uv, vec2(1.0)))) {
			vec4 mk = textureLod(tm_mk_map, mk_uv, 0.0);
			float mk_aa = max(tm_fp0, 1e-4);
			float mk_we = max(2.0 * mk.b, mk_aa);
			float mk_d = max(mk.r + mk.b - 0.5 * mk_we, mk.g);
			float mk_cov = (1.0 - smoothstep(-0.5 * mk_aa, 0.5 * mk_aa, mk_d)) * min(2.0 * mk.b / mk_we, 1.0);
			if (mk_cov > 1e-3) {
				ivec2 mk_sz = textureSize(tm_mk_map, 0);
				vec4 mk_p = tm_mk_paint[clamp(int(texelFetch(tm_mk_map, clamp(ivec2(mk_uv * vec2(mk_sz)), ivec2(0), mk_sz - 1), 0).a + 0.5), 0, 15)];
				albedo = mix(albedo, mk_p.rgb, mk_cov);
				rough = mix(rough, mk_p.a, mk_cov);
				porosity = mix(porosity, 0.0, mk_cov); // a sealed film
			}
		}
	}
)";
	}
	if (ground_deform_enabled) {
		// The ground's pore water (GroundSurface3D's wet map: a wet margin round still water, runoff, the swash) on the
		// terrain past the patch, as the path tracer already draws it (g_wet): never wetted twice with the rain's.
		c += "\tfloat tm_gwet = ground_mud_wetness(ground_wet_at(wp, wn).x, ground_mud_rim(ground_mud)); // rims dry first (mud and sand)\n";
		// Adhesion warts (GroundSurface3D adhesion_warts), as BaseMaterial3D draws them, on this material's sand.
		c += R"(	{
		vec4 gm7 = ground_sand_meta7();
		if (gm7.z > 0.0) {
			float gdamp = smoothstep(0.15, 0.3, tm_gwet);
			float gcap;
			vec2 gas = ground_adhesion_warts(wp.xz, gm7.z * gdamp * tm_sand_b, gm7.xy, length(tm_dpx), gcap);
			sn = normalize(sn - vec3(gas.x, 0.0, gas.y));
			tm_gwet *= 1.0 - 0.8 * gcap;
		}
	}
)";
	} else {
		c += "\tfloat tm_gwet = 0.0;\n";
	}
	if (wetness_enabled) {
		// Rain soaks the ground by each layer's porosity (Lagarde 2013), before snow lies on it.
		// On printed ground a wet track's water lies in its prints (ground_contact_shape()).
		c += ground_deform_enabled ? "\tfloat tm_wwet = weather_wetness_at(wp, ground_contact_shape(wp.xz));\n" : "\tfloat tm_wwet = weather_wetness_at(wp);\n";
		if (salt_bloom) {
			// Salt bloom on the sea cliffs' rock and scree (weather_salt_bloom_apply, as the rocks' shader): kept on steep
			// and overhanging faces, washed off the tops, patchy over 2.5 m, 0.9 m and 0.35 m (octaves turned against each other so the value noise's grid does not
			// show; the finest fades as the pixel nears it); a 4 cm crystal grain.
			c += "\tfloat tm_salt = weather_salt_at(wp) * tm_stone_b;\n\tif (TM_VT_CHEAP && tm_salt > 0.0) {\n\t\tNEEDS_FULL_HIT = true;\n\t}\n\tif (!TM_VT_CHEAP && tm_salt > 0.0) { // its noise only where there is salt\n\t\tweather_salt_bloom_apply(tm_salt, max(tm_wetness * tm_wwet, tm_gwet), (1.0 - 0.75 * smoothstep(0.25, 0.8, wn.y)), 0.5 * tm_vn(wp / 2.5 + 37.0) + 0.3 * tm_vn(wp.zyx / 0.9 + 53.0) + 0.2 * mix(0.5, tm_vn(wp.yxz / 0.35 + 71.0), 1.0 - smoothstep(0.08, 0.3, tm_fp0)), mix(0.5, tm_vn(wp / 0.04 + 89.0), 1.0 - smoothstep(0.01, 0.04, tm_fp0)), albedo, rough);\n\t}\n";
		}
		c += "\tweather_wetness_apply(max(tm_wetness * tm_wwet, tm_gwet), wn.y, metallic, porosity, albedo, rough);\n";
		// A film of rain water drowns the grains' facets.
		c += "\ttm_sand_dry *= 1.0 - smoothstep(0.05, 0.3, tm_wetness * tm_wwet);\n";
		// Hoarfrost on clear cold nights (WeatherMap3D dew_and_frost).
		c += "\tweather_frost_apply(weather_frost_at(wp), wn.y, albedo, rough);\n";
		c += R"(	vec2 tm_rime = weather_rime_at(wp) * (1.0 - smoothstep(0.5, 0.85, wn.y));
	if (TM_VT_CHEAP) {
		if (length(tm_rime) > 0.05) { // as weather_rime_apply()
			NEEDS_FULL_HIT = true;
		}
	} else {
		weather_rime_apply(tm_rime, wn, wp, albedo, rough);
	}
)";
	} else if (ground_deform_enabled) {
		c += "\t{\n\t\tfloat gw_f = mix(1.0, 0.2, porosity);\n\t\talbedo = mix(albedo, albedo * 0.525 / (1.0 - 0.475 * albedo), tm_gwet * smoothstep(0.0, 0.5, porosity)); // Lekner and Dorf 1988\n\t\trough *= mix(1.0, gw_f, 0.5 * tm_gwet);\n\t}\n";
	}
	if (ground_deform_enabled) {
		// The salt crust round still water in a dry climate (GroundSurface3D salt_crusts).
		c += "\tground_salt_apply(wp, wn.y, length(fwidth(wp.xz)), albedo, rough);\n";
	}
	if (snow_enabled) {
		// The snowpack over everything: slides off past its slope, settles first on the flattest facets of the
		// detail normal, then buries it; on steep faces (the heightfield's slope, tm_cn) in broken patches.
		c += R"(	float snow = 0.0;
	float snow_wet = 0.0;
	vec2 ground_snow = vec2(0.0); // the pack on level ground here: covered share, albedo
	if (TM_VT_CHEAP && !TM_SNOW_SHORT) {
		sn = normalize(sn);
		if (tm_snow > 0.0 && tm_snow_here(wp)) {
			NEEDS_FULL_HIT = true;
		}
	} else if (TM_VT_CHEAP && NEEDS_FULL_HIT) {
		sn = normalize(sn); // shaded again by the second hit, its snow with it
	} else {
		vec4 snow_s = snow_cover_at(wp);
		ground_snow = vec2(clamp(snow_s.x * tm_snow, 0.0, 1.0), snow_s.y);
		if (snow_s.x * tm_snow <= 0.0) { // no pack here: nothing below changes anything
			sn = normalize(sn);
		} else {
		// Held or shed by the projection's normal (tm_pn): on a wall one cell across the vertex normal is flat at
		// both rows and held snow down the wall's height in white smears.
		// At a path traced hit the three normals come packed (tm_snow_ng): nine registers through the whole shader else.
		vec3 snow_cn = IN_RAY_TRACING ? vec3(0.0, tm_snow_cn_y, 0.0) : tm_cn; // only its height is read there
		vec3 snow_mesh_n = IN_RAY_TRACING ? tm_oct_unpack(tm_snow_ng.x) : tm_pn;
		vec3 snow_face = snow_mesh_n.y < snow_cn.y ? snow_mesh_n : snow_cn;
		// Bare soil's relief is millimetres to a couple of centimetres (crumbs, crust, raindrop pits), finer than its
		// scan's detail normal draws it at this scale, so a fresh pack of a centimetre or two buries it about as soon
		// as it buries a sward: the thin pack's flattest-facets rule took the scan's normal for bare relief and left
		// bare patches brown under 1.6 cm of fresh snow while the turf round them was white. Taken by the bare share.
		// Gentle bedrock the same: a slab's relief is joints and pits of a few centimetres that a fresh pack fills
		// first (snow smooths the ground it lands on, depressions before knobs: Veitinger et al. 2014), while the
		// rule read the walls of the scan's joints (and of its macro variation's, a metre across) as steep facets and
		// left them bare, black cracks through 2 cm of snow. Faces keep the rule and their broken patches.
		float snow_slab = tm_rock_b * smoothstep(0.8, 0.92, snow_cn.y);
		vec3 snow_n = normalize(mix(sn, wn, 0.75 * max(tm_bare_g, snow_slab)));
		// Held or shed by the slope the pack lies on. A thin pack lies on the drawn face, its relief included (beds,
		// joints and terracettes, standing up to about a metre off the heightfield). A deeper one fills that relief
		// (snow smooths the terrain it covers, at scales up to its own depth: Veitinger et al. 2014), so it is held or
		// shed by the slope of the heightfield under it: on the drawn facets alone, every steep facet of the relief
		// shed its snow through a metre of pack, an even mask of bare blotches over a wall whatever its slope.
		vec3 snow_hf = IN_RAY_TRACING ? tm_oct_unpack(tm_snow_ng.y) : tm_cn;
		if (!IN_RAY_TRACING && dot(tm_proj_n, tm_proj_n) > 0.25) {
			vec3 snow_pn = normalize(mat3(MODEL_MATRIX) * tm_proj_n);
			snow_hf = snow_pn.y < snow_hf.y ? snow_pn : snow_hf;
		}
		float snow_depth = snow_pack_at(wp).x;
		// Past a pixel footprint of 0.3 to 0.6 m the face relief is LEADR-filtered and its mesh dropped (cl_eta,
		// RELIEF_FADE_M): its facets, and the detail normal's, are sub-pixel there, and a pack held or shed by them
		// sparkles as a white speckle along a distant crest. The pack follows the heightfield there too.
		float snow_far = smoothstep(0.3, 0.6, tm_fp0);
		vec3 snow_hold = normalize(mix(snow_mesh_n, snow_hf, max(smoothstep(0.1, 1.0, snow_depth), snow_far)));
		snow_n = normalize(mix(snow_n, snow_hf, snow_far));
		// The pack's own map has already shed what its cells' slopes cannot hold (SnowSlide's holding depth,
		// Bernhardt and Schulz 2010): where it still holds a pack, a second cut at the material's angle of repose
		// stripped it again wherever the face's slope crossed that angle, so a wall at 40 to 55 degrees came out as
		// the map of its slope's small variations, even blotches whatever the slope, curvature and wind. Measured
		// on very steep rock faces, snow lies at every angle (Sommer, Lehning and Mott 2015) and up to 80 degrees
		// (Wirz et al. 2011): where the map holds a pack, only faces past that shed it.
		// Not on ground the wind reaches unsheltered (Winstral Sx below 0): the steep faces measured holding snow
		// lie in the lee, where the wind deposits; an exposed convex rib is scoured to rock whatever the depth round
		// it (Winstral, Elder and Davis 2002; Mott, Schirmer, Bavay et al. 2010), so there the material's angle of
		// repose holds as for a thin pack.
		float snow_max = mix(tm_snow_max_slope, max(tm_snow_max_slope, 80.0), smoothstep(0.1, 0.5, snow_depth) * (1.0 - snow_exposure_at(wp)));
		snow = snow_cover_weight(snow_s.x * tm_snow, snow_max, snow_hold, snow_n, wp, snow_face, tm_fp0);
		// The cliff kit's recess: the face behind its rock pillars, seen through their joints, is not where the
		// pack lies (the pillars' tops carry it).
		snow *= 1.0 - snow_recess_at(wp);
		snow_wet = snow_s.z;
		snow_cover_apply(snow, snow_s.y, snow_wet, albedo, rough, metallic, specular);
)";
		if (overlays[OVERLAY_SNOW].is_valid()) {
			// The pack's own grain and crust from a scan (snow_02, docs/ideas/scan-textures.md): its normal over the
			// snow's smooth one and its roughness as a ratio round the pack's, both by the snow's share. Detail only:
			// the colour, sparkle and wetness stay the snow model's.
			c += R"(		vec3 snow_dn = vec3(0.0);
		if (snow > 1e-3 && !TM_FAR) {
			vec3 sv_d;
			float sv_r;
			float sv_h;
			float sv_m; // the scan's relief (step 3c displacement), unused here: the snow keeps its own surface
			tm_ov_snow(wp, snow_mesh_n, cliff, tm_dpx, tm_dpy, tm_xi, sv_d, sv_r, snow_dn, sv_h, sv_m);
			rough = clamp(rough * mix(1.0, sv_r, snow * (1.0 - snow_wet)), 0.02, 1.0);
		}
		sn = normalize(mix(sn, normalize(wn + snow_dn), snow));
)";
		} else {
			c += "\t\tsn = normalize(mix(sn, wn, snow));\n";
		}
		c += "\t\t}\n\t}\n";
	}
	if (canopy_far_enabled) {
		// Far forest band: past the trees' own forms the crowns are the ground's cover, by closure, over the snow too
		// (a closed stand hides the snow under it from afar; conifer crowns hold a little of their own). The crown
		// layer's top (dominant height x closure) is a surface of its own: its slope across stand edges and gaps tilts
		// the normal, so edges catch the sun or fall into shade. tm_canopy_shade: crowns seen across the slope show
		// their shaded sides and the gaps between them darker than the crowns' colour from above.
		// canopy_start_from_trees: the band is whole where the trees' thinned tail ends (the ground under the tail is
		// crowned too, under the trees), fading in over at most half that reach.
		c += canopy_start_from_trees ? R"(	float cn_fade = vegetation_tree_reach > 0.0 ? min(tm_canopy_fade, 0.5 * vegetation_tree_reach) : tm_canopy_fade;
	float cn_start = vegetation_tree_reach > 0.0 ? vegetation_tree_reach - cn_fade : tm_canopy_start;
)"
									 : R"(	float cn_fade = tm_canopy_fade;
	float cn_start = tm_canopy_start;
)";
		c += R"(	if (terrain_canopy_rect.z > 0.0) {
		float cn_t = smoothstep(cn_start, cn_start + cn_fade, length(wp - CAMERA_POSITION_WORLD));
		vec2 cn_uv = (wp.xz - terrain_canopy_rect.xy) / terrain_canopy_rect.zw;
		if (cn_t > 0.0 && all(greaterThanEqual(cn_uv, vec2(0.0))) && all(lessThanEqual(cn_uv, vec2(1.0)))) {
			vec4 cn_m = textureLod(terrain_canopy_map, cn_uv, 0.0);
			float cn_k = cn_m.r * cn_t;
			if (cn_k > 1e-3) {
				vec3 cn_s = textureLod(terrain_canopy_color, cn_uv, 0.0).rgb;
				vec3 cn_c = mix(cn_s / 12.92, pow((cn_s + 0.055) / 1.055, vec3(2.4)), step(vec3(0.04045), cn_s));
				vec2 cn_px = 1.0 / vec2(textureSize(terrain_canopy_map, 0));
				vec2 cn_cell = terrain_canopy_rect.zw * cn_px;
				vec4 cn_e = textureLod(terrain_canopy_map, cn_uv + vec2(cn_px.x, 0.0), 0.0);
				vec4 cn_w = textureLod(terrain_canopy_map, cn_uv - vec2(cn_px.x, 0.0), 0.0);
				vec4 cn_n = textureLod(terrain_canopy_map, cn_uv + vec2(0.0, cn_px.y), 0.0);
				vec4 cn_so = textureLod(terrain_canopy_map, cn_uv - vec2(0.0, cn_px.y), 0.0);
				float cn_gx = 64.0 * (cn_e.g * cn_e.r - cn_w.g * cn_w.r) / (2.0 * cn_cell.x);
				float cn_gz = 64.0 * (cn_n.g * cn_n.r - cn_so.g * cn_so.r) / (2.0 * cn_cell.y);
				vec3 cn_nrm = normalize(wn - vec3(cn_gx, 0.0, cn_gz));
)";
		if (snow_enabled) {
			c += "\t\t\t\tcn_c = mix(cn_c, vec3(0.8), snow * 0.25 * cn_m.b);\n";
		}
		c += R"(				albedo = mix(albedo, cn_c * tm_canopy_shade, cn_k);
				rough = mix(rough, 0.9, cn_k);
				specular = mix(specular, tm_canopy_specular, cn_k);
				sn = normalize(mix(sn, cn_nrm, cn_k));
			}
		}
	}
)";
	}
	c += R"(	ALBEDO = albedo;
	TM_VT_DEBUG
	ROUGHNESS = rough;
	METALLIC = metallic;
	SPECULAR = specular;
	NORMAL = normalize((VIEW_MATRIX * vec4(sn, 0.0)).xyz);
)";
	if (sky_occlusion_enabled) {
		// Raster ambient light sees only the sky the hills leave open (docs/ideas/terrain-material.md, "Sky
		// occlusion"): the irradiance of the sky this ground sees over that of the whole sky, both from nine
		// harmonics, on the shading normal. The path tracer finds the hills itself.
		// Far sun shadows (docs/ideas/terrain-material.md, "Far sun shadows"): past tm_far_shadow_start, where the
		// shadow cascades thin out and end, the ground's own horizon toward the sun shades it: lit while the sun
		// stands over the horizon's tangent, with a penumbra of the sun's half degree plus a grid cell's blur.
		// Raster only: the path tracer traces the hills' shadows itself.
		c += R"(#if !defined(RT)
	if (terrain_sun_horizon_size.z > 0.0 && (tm_far_shadow_start > 0.0 || tm_sky_occlusion > 0.0)) {
		vec3 fs_l = sun_direction();
		float fs_run = length(fs_l.xz);
		float fs_dist = length(wp - CAMERA_POSITION_WORLD);
		float fs_fade = tm_far_shadow_start > 0.0 ? smoothstep(tm_far_shadow_start, 2.0 * tm_far_shadow_start, fs_dist) : 0.0;
		// Nearer, only for the light the ground reflects (below).
		if (fs_run > 1e-4 && dot(fs_l, fs_l) > 0.5) {
			vec2 fs_d = terrain_sun_horizon_frame.xy;
			vec2 fs_st = vec2(dot(wp.xz, fs_d), dot(wp.xz, vec2(-fs_d.y, fs_d.x))) - terrain_sun_horizon_frame.zw;
			vec2 fs_uv = fs_st / terrain_sun_horizon_size.xy;
			if (all(greaterThanEqual(fs_uv, vec2(0.0))) && all(lessThanEqual(fs_uv, vec2(1.0)))) {
				vec2 fs_size = vec2(textureSize(terrain_sun_horizon_map, 0));
				// The tangent moved to the pixel's own height (the grid is 8 m: crests stand above it, hollows under it).
				vec3 fs_m = textureLod(terrain_sun_horizon_map, (fs_uv * (fs_size - 1.0) + 0.5) / fs_size, 0.0).rgb;
				float fs_hz = fs_m.r + (fs_m.b - wp.y) * fs_m.g;
				// A large world's whole-world grid is coarse (32 m): round the camera its fine window (8 m), faded in
				// over the window's outer 500 m so its edge never shows.
				if (terrain_sun_near_size.z > 0.0) {
					vec2 fn_d = terrain_sun_near_frame.xy;
					vec2 fn_st = vec2(dot(wp.xz, fn_d), dot(wp.xz, vec2(-fn_d.y, fn_d.x))) - terrain_sun_near_frame.zw;
					vec2 fn_edge = min(fn_st, terrain_sun_near_size.xy - fn_st);
					float fn_w = clamp(min(fn_edge.x, fn_edge.y) / 500.0, 0.0, 1.0);
					if (fn_w > 0.0) {
						vec2 fn_size = vec2(textureSize(terrain_sun_near_map, 0));
						vec3 fn_m = textureLod(terrain_sun_near_map, (fn_st / terrain_sun_near_size.xy * (fn_size - 1.0) + 0.5) / fn_size, 0.0).rgb;
						fs_hz = mix(fs_hz, fn_m.r + (fn_m.b - wp.y) * fn_m.g, fn_w);
					}
				}
				float fs_tan = fs_l.y / fs_run;
				// The sun's disc (0.53 degrees) and the grid's own smoothing widen the edge; a small bias keeps the
				// ground from shading itself on its own slope.
				float fs_lit = smoothstep(fs_hz - 0.006, fs_hz + 0.014, fs_tan);
				SUN_SHADOW *= mix(1.0, fs_lit, fs_fade);
				GROUND_SUN = fs_lit; // the ground round here is shaded by the same hills
			}
		}
	}
#endif
#if !defined(RT)
	if (terrain_sky_rect.z > 0.0 && tm_sky_occlusion > 0.0) {
		vec2 sky_size = vec2(textureSize(terrain_sky_map, 0).xy);
		vec2 sky_g = clamp((wp.xz - terrain_sky_rect.xy) / terrain_sky_rect.zw, 0.0, 1.0);
		vec2 sky_uv = (sky_g * (sky_size - 1.0) + 0.5) / sky_size;
		vec4 sky_a = textureLod(terrain_sky_map, vec3(sky_uv, 0.0), 0.0);
		vec4 sky_b = textureLod(terrain_sky_map, vec3(sky_uv, 1.0), 0.0);
		float sky_c = textureLod(terrain_sky_map, vec3(sky_uv, 2.0), 0.0).r;
		if (terrain_sky_near_rect.z > 0.0) {
			// The fine window, faded in over its outer 500 m so its edge never shows.
			vec2 sky_in = wp.xz - terrain_sky_near_rect.xy;
			vec2 sky_edge = min(sky_in, terrain_sky_near_rect.zw - sky_in);
			float sky_w = clamp(min(sky_edge.x, sky_edge.y) / 500.0, 0.0, 1.0);
			if (sky_w > 0.0) {
				vec2 sky_nuv = ((wp.xz - terrain_sky_near_grid.xy) / terrain_sky_near_grid.z + 0.5) / terrain_sky_near_grid.w;
				sky_a = mix(sky_a, textureLod(terrain_sky_near_map, vec3(sky_nuv, 0.0), 0.0), sky_w);
				sky_b = mix(sky_b, textureLod(terrain_sky_near_map, vec3(sky_nuv, 1.0), 0.0), sky_w);
				sky_c = mix(sky_c, textureLod(terrain_sky_near_map, vec3(sky_nuv, 2.0), 0.0).r, sky_w);
			}
		}
		float sky_seen = max(tm_sky_irradiance(sky_a, sky_b, sky_c, sn), 0.0);
		float sky_all = max(tm_sky_irradiance(terrain_sky_full, terrain_sky_full2, terrain_sky_full3, sn), 1e-4);
		SKY_VISIBILITY = mix(1.0, clamp(sky_seen / sky_all, 0.0, 1.0), tm_sky_occlusion); // not AO: global illumination finds the hills itself
		AO_LIGHT_AFFECT = 0.0;
		// Where this pixel does not see sky it sees ground, and the ground is lit: without that a face leaning over its
		// own foot was black (docs/ideas/terrain-material.md, "Light from the ground"). The sky fills (1 + n.y) / 2 of a
		// face's hemisphere over level ground, and of that the share seen past the horizons; the ground fills the rest.
		// It has the level ground's albedo, not this face's: a pale rock on dark turf gets the turf's light, and one on
		// snow the snow's. It gets the light that reaches level ground here, and lights itself in turn (the geometric
		// series over the share of its own hemisphere that is ground).
		float sky_half = 0.5 + 0.5 * sn.y;
		float sky_open = clamp(sky_seen / max(sky_all - 3.141593 * terrain_sky_below * (1.0 - sky_half), 1e-4), 0.0, 1.0);
		float sky_level = clamp(tm_sky_irradiance(sky_a, sky_b, sky_c, vec3(0.0, 1.0, 0.0)) / max(tm_sky_irradiance(terrain_sky_full, terrain_sky_full2, terrain_sky_full3, vec3(0.0, 1.0, 0.0)), 1e-4), 0.0, 1.0);
		vec2 ground_size = vec2(textureSize(terrain_ground_albedo, 0));
		vec3 ground_rho = textureLod(terrain_ground_albedo, (sky_g * (ground_size - 1.0) + 0.5) / ground_size, 0.0).rgb;
		ground_rho = dot(ground_rho, vec3(1.0)) > 0.0 ? ground_rho : albedo * (1.0 - metallic); // this pixel's until the map holds it
)";
		if (snow_enabled) {
			c += "\t\tground_rho = mix(ground_rho, vec3(ground_snow.y), ground_snow.x);\n";
		}
		c += R"(		GROUND_BOUNCE = vec4(ground_rho * sky_level / (1.0 - ground_rho * (1.0 - sky_level)), (1.0 - sky_half * sky_open) * tm_sky_occlusion);
	}
#endif
)";
	}
	if (grass_tint_enabled) {
		// The ground under the sward sees the sky through the blades (GrassField3D grass_ground_ao(): every layer's leaf
		// area, where the blades are drawn). Raster only, as the sky occlusion: the path tracer meets the blades.
		c += "#if !defined(RT)\n\tfloat sward_ao = mix(grass_ground_ao_at(wp, tm_grass.x), 1.0, tm_bare_g);\n\tAO *= sward_ao;\n";
		c += sky_occlusion_enabled ? "\tGROUND_BOUNCE.rgb *= sward_ao;\n#endif\n" : "#endif\n";
	}
	// Sand glitter on dry, open sand (not under grain cover, rain or snow). Under the path tracer the base specular
	// lies on the facet of the grain each sample hits; in raster the facets mirroring the sun are counted per pixel.
	c += String(R"(	{
		float sg = TM_FAR ? 0.0 : tm_sand_b * tm_gc_spec * tm_sand_dry)") + (snow_enabled ? " * (1.0 - step(0.5, snow))" : "") + R"(;
		if (sg > 0.01) {
			if (IN_PATH_TRACER) {
				// The pixel's flashes as in raster (the ray cone's footprint, back to the pixel's own width), each
				// sample taking the facet's mirror lobe with the chance of its share: the samples land on grains all
				// over the pixel, so a grain-scale hash is their uniform draw.
				vec3 sg_l = relief_sun_direction();
				float sg_fp = RAY_FOOTPRINT;
				if (dot(sg_l, sg_l) > 0.5 && sg_fp > 0.0) {
					vec3 sg_v = normalize((INV_VIEW_MATRIX * vec4(VIEW, 0.0)).xyz);
					sg_fp *= max(abs(dot(wn, sg_v)), 0.05);
					float coat = tm_sg_coat(wp, sn, sg_l, sg_v, sg_fp, sg);
					if (coat > 0.0 && float(tm_sg_hash(ivec3(floor(wp / 0.0005)), 3u) & 0xffffu) / 65536.0 < coat) {
						SPECULAR_NORMAL = normalize((VIEW_MATRIX * vec4(normalize(sg_l + sg_v), 0.0)).xyz);
						ROUGHNESS = 0.1;
					}
				}
			} else {
				// Raster: the flashes drawn as the coat's lobe turned onto the half vector, so they are shadowed and
				// lit as the sun is.
				vec3 sg_l = sun_direction();
				if (dot(sg_l, sg_l) > 0.5) {
					vec3 sg_v = normalize(CAMERA_POSITION_WORLD - wp);
					vec3 sg_h = normalize(sg_l + sg_v);
					float sg_pix = 2.0 / (abs(PROJECTION_MATRIX[1][1]) * VIEWPORT_SIZE.y);
					float sg_fp = PROJECTION_MATRIX[3][3] != 0.0 ? sg_pix : length(VERTEX) * sg_pix;
					float coat = tm_sg_coat(wp, sn, sg_l, sg_v, sg_fp, sg);
					{
						if (coat > 0.0) {
							vec3 sg_t = normalize(cross(abs(sn.z) < 0.99 ? vec3(0.0, 0.0, 1.0) : vec3(1.0, 0.0, 0.0), sn));
							vec3 vt = normalize((VIEW_MATRIX * vec4(sg_t, 0.0)).xyz);
							vec3 vb = normalize((VIEW_MATRIX * vec4(cross(sn, sg_t), 0.0)).xyz);
							vec3 f = normalize((VIEW_MATRIX * vec4(sg_h, 0.0)).xyz);
							mat3 tbf = mat3(vt, vb, f);
							if (abs(determinant(tbf)) > 1e-3) {
								// NORMAL becomes the facets' (the coat's normal) and NORMAL_MAP lands the base back on
								// the sand's.
								vec3 kk = inverse(tbf) * NORMAL;
								if (kk.z > 0.0) {
									kk /= length(kk);
									TANGENT = vt;
									BINORMAL = vb;
									NORMAL = f;
									NORMAL_MAP = vec3(kk.xy * 0.5 + 0.5, 1.0);
									NORMAL_MAP_DEPTH = 1.0;
									CLEARCOAT = clamp(coat, 0.0, 1.0);
									CLEARCOAT_ROUGHNESS = 0.1;
								}
							}
						}
					}
				}
			}
		}
	}
)";
	if (snow_enabled) {
		// Sparkle on dry snow. The ground has no mesh tangents, so the frame is built around the normal.
		c += R"(	if ((!TM_VT_CHEAP || TM_SNOW_SHORT) && !TM_FAR) {
		vec3 snow_t = normalize(cross(abs(sn.z) < 0.99 ? vec3(0.0, 0.0, 1.0) : vec3(1.0, 0.0, 0.0), sn));
		TANGENT = normalize((VIEW_MATRIX * vec4(snow_t, 0.0)).xyz);
		BINORMAL = normalize((VIEW_MATRIX * vec4(cross(sn, snow_t), 0.0)).xyz);
		float snow_pix = 2.0 / (abs(PROJECTION_MATRIX[1][1]) * VIEWPORT_SIZE.y);
		float snow_fp = PROJECTION_MATRIX[3][3] != 0.0 ? snow_pix : max(length(VERTEX) * snow_pix, tm_lod_fp);
		// At a path traced hit each grain is a facet of the base specular, which needs no coat lobe.
		snow_glint_apply_specular(wp, wn, snow_fp, snow, snow_wet, VIEW_MATRIX, TANGENT, BINORMAL, NORMAL, NORMAL_MAP, NORMAL_MAP_DEPTH, CLEARCOAT, CLEARCOAT_ROUGHNESS, ROUGHNESS, SPECULAR_NORMAL);
	}
)";
	}
	c += "\t}\n\t}\n}\n"; // !IN_BAKE_PASS, !IN_DEPTH_ONLY_PASS
	// The mud overlay's mask: GroundSurface3D's own mud (ruts, digs, wallows and laid mud where the soil is wet
	// enough to be mud; material.cpp ground_deform_mud()), where the ground deforms at all.
	c = c.replace("TM_OM_MUD", ground_deform_enabled ? "ground_deform_mud(wp)" : "0.0");
	c = c.replace("TM_MUD_SCAN", overlays[OVERLAY_MUD].is_valid() ? "1.0" : "0.0");
	// Without a cold scan the cold bare patches keep the dry one's scan (their colour still follows the cause).
	c = c.replace("TM_BARE_COLD_SCAN", overlays[OVERLAY_BARE_COLD].is_valid() ? "1.0" : "0.0");
	// The virtual texture's gates: the near patch over prints (a copy of this material) and ground the prints opened
	// take the blend per pixel; so does scree while its stones stand in parallax.
	// The virtual texture's page reads are left out of the shader when the setting is off: the head is then always
	// shaded per pixel, and the shader's compile cost is the per-pixel one.
	if (!bool(ProjectSettings::get_singleton()->get_setting("rendering/terrain/virtual_texture/enabled", true))) {
		c = c.replace("terrain_vt_params.w > 0.5", "false");
	}
	if (!bool(ProjectSettings::get_singleton()->get_setting("rendering/terrain/virtual_texture/side_pages", true))) {
		c = c.replace("mod(terrain_vt_params2.w, 2.0) > 0.5", "false");
	}
	const uint32_t leave_out = p_kind == GROUND_SHADER_PAGE ? uint32_t(int(ProjectSettings::get_singleton()->get_setting("rendering/terrain/virtual_texture/raster_leave_out_test", 0))) : 0;
	_leave_out(c, leave_out);
	// rendering/terrain/virtual_texture/debug_view. Reasons: ground read from the pages green (side pages teal); kept
	// per pixel, red a face past max_slope, magenta cliff or bank relief, yellow the rest (a page not baked, scree in
	// parallax, moraine stones, opened ground). Slope: the faces past max_slope by band, red to 60 degrees, blue to
	// 70, cyan to 80, orange past 80.
	const int vt_debug = int(ProjectSettings::get_singleton()->get_setting("rendering/terrain/virtual_texture/debug_view", 0));
	const String vt_steep = vt_debug == 2 ? "(tm_pn.y > 0.5 ? vec3(0.7, 0.1, 0.1) : (tm_pn.y > 0.342 ? vec3(0.1, 0.1, 0.7) : (tm_pn.y > 0.174 ? vec3(0.1, 0.6, 0.6) : vec3(0.8, 0.4, 0.0))))" : "vec3(0.7, 0.1, 0.1)";
	// Side: every pixel by why it reads no page: teal read from a side page, green from one above, orange the level not
	// resident, blue another face's depth, red not baked there, yellow kept per pixel after the read (scree, till),
	// grey not tried.
	if (vt_debug == 3) {
		c = c.replace("TM_VT_DEBUG", "{ ALBEDO = mix(vec3(dot(albedo, vec3(0.3, 0.59, 0.11))), tm_vt ? (tm_vt_side >= 0 ? vec3(0.1, 0.5, 0.6) : vec3(0.1, 0.6, 0.1)) : (tm_vt_why < -0.5 ? vec3(0.4) : (tm_vt_why < 0.5 ? vec3(0.7, 0.7, 0.1) : (tm_vt_why < 1.5 ? vec3(0.8, 0.4, 0.0) : (tm_vt_why < 2.5 ? vec3(0.1, 0.1, 0.7) : vec3(0.7, 0.1, 0.1))))), 0.85); }");
	}
	c = c.replace("TM_VT_DEBUG", vt_debug > 0 ? "ALBEDO = mix(vec3(dot(albedo, vec3(0.3, 0.59, 0.11))), tm_vt ? (tm_vt_side >= 0 ? vec3(0.1, 0.5, 0.6) : vec3(0.1, 0.6, 0.1)) : (tm_pn.y <= terrain_vt_params2.y ? " + vt_steep + " : (tm_cl_p.w > 0.0 || tm_cl_n.w > 0.0 || tm_cl_kj > 0.0 ? vec3(0.7, 0.1, 0.7) : vec3(0.7, 0.7, 0.1))), 0.85);" : "");
	// Path-traced diffuse bounces read coarser pages rather than the blend per pixel (tm_vt_sample).
	String vt_any;
	bool cheap_hit = false;
	bool short_coarser = false; // the short camera hit reads a coarser page and turns the patch's faces itself
	String pt_layered; // the camera's hits of the path tracer that a page does not serve whole, where they read pages alone
	{
		// Bounces fall back to coarser pages (the pages-only diagnostic: every path-traced hit, through TM_VT_ANY).
		const bool pages_only = bool(ProjectSettings::get_singleton()->get_setting("rendering/terrain/virtual_texture/pt_pages_only_test", false));
		const bool bounce = bool(ProjectSettings::get_singleton()->get_setting("rendering/terrain/virtual_texture/bounce_coarser", true));
		c = c.replace("TM_VT_COARSER", bounce ? "(tm_lod_fp > 0.0)" : "false");
		// Bounces without the blend (bounce_pages_only): with the bounce hit groups, RAY_IS_PRIMARY is false at compile
		// time there and the blend folds away; with one hit group it is a run-time test and only saves the work.
		const bool bounce_only = bool(ProjectSettings::get_singleton()->get_setting("rendering/terrain/virtual_texture/bounce_pages_only", true));
		const bool vt_on = bool(ProjectSettings::get_singleton()->get_setting("rendering/terrain/virtual_texture/enabled", true));
		const bool cheap_hits = bool(ProjectSettings::get_singleton()->get_setting("rendering/pathtracing/cheap_camera_hits", true));
		const bool patch_pages = bool(ProjectSettings::get_singleton()->get_setting("rendering/terrain/virtual_texture/patch_pages", true));
		cheap_hit = vt_on && vt_driven && (!ground_patch || patch_pages) && cheap_hits && !pages_only && !p_page_shader;
		c = c.replace("TM_VT_CHEAP", cheap_hit ? "RAY_CHEAP_HIT" : "false");
		// The short camera hit lays the snowpack and its sparkle itself: its page holds all they read of the ground (the
		// rock's and the bare soil's shares). Off, every snowy hit asks for the second one.
		c = c.replace("TM_SNOW_SHORT", bool(ProjectSettings::get_singleton()->get_setting("rendering/terrain/virtual_texture/short_hit_snow", true)) ? "true" : "false");
		if (cheap_hit && ground_patch) {
			// The patch's cheap build shades only what nothing has marked (tm_patch_touched() asks for the whole shader
			// elsewhere), where these all return their "nothing here": the mud, print and water code leaves it.
			c = c.replace("if (!ground_deform_patch || ground_deform_rect.z <= 0.0) {", "if (RAY_CHEAP_HIT || !ground_deform_patch || ground_deform_rect.z <= 0.0) {");
		}
		c = c.replace("TM_SNOW_KEEP", snow_enabled ? R"(	// For the snow at the end of the shader: the projection's normal and the steeper of the heightfield's two, packed.
	uvec2 tm_snow_ng = IN_RAY_TRACING ? uvec2(tm_oct_pack(tm_pn), tm_oct_pack(tm_land_n.y < tm_cn.y ? tm_land_n : tm_cn)) : uvec2(0u);
	float tm_snow_cn_y = tm_cn.y;
)" : "");
	// TM_FAR: past a diffuse scatter (bounce_lod) the overlays' noise, normals and glints are left out, their means
		// kept: a sample there stands for far more ground than they span. Constant in the diffuse hit groups
		// (rendering/pathtracing/diffuse_hit_groups), where their code goes too; mirrors keep everything.
		c = c.replace("TM_FAR", bounce_lod ? "(RAY_IS_DIFFUSE && !RAY_IS_PRIMARY)" : "false");
		// With always_pages the path tracer has no blend either: what the short camera hit leaves (or every camera hit
		// without one) reads its page or the next coarser one, and stones, ledges, prints, mud and water lie on top.
		if (!p_page_shader && vt_on && vt_driven && _always_pages()) {
			pt_layered = cheap_hit ? "(IN_RAY_TRACING && RAY_IS_PRIMARY && !RAY_CHEAP_HIT)" : "(IN_RAY_TRACING && RAY_IS_PRIMARY)";
		}
		// The short hit reads a coarser page as the second one would, instead of asking for it. The patch round a character
		// turns its faces to the relief's normal too, which it had to compare them to anyway; on the landscape that takes
		// 21 registers more, so its ledges still ask where another page than their own answers.
		short_coarser = cheap_hit && !pt_layered.is_empty() && bool(ProjectSettings::get_singleton()->get_setting("rendering/terrain/virtual_texture/short_hit_coarser", true));
		vt_any = !pt_layered.is_empty() ? (cheap_hit ? "(IN_RAY_TRACING && !RAY_CHEAP_HIT)" : "IN_RAY_TRACING") : !vt_on || !vt_driven ? "false" : (p_page_shader ? "(!IN_BAKE_PASS && (!IN_RAY_TRACING || !RAY_IS_PRIMARY))" : (pages_only ? "IN_RAY_TRACING" : (bounce_only ? "(!RAY_IS_PRIMARY)" : "false")));
	}
	// The material's feature switches compiled in (specialisation, not a uniform branch): a switch that is off takes
	// its code out of the shader, and with it the registers it held in every pass (the path tracer's hit shader
	// most). ground_deform_patch the same: ruts, prints and mud are drawn by GroundSurface3D's patch alone, a fifth to
	// a quarter of the hit shader's code (docs/ideas/pt-bounce-cost.md), so its copy has a shader of its own. Setting rendering/terrain/compiled_features (shader build time, on); off, they stay uniforms.
	if (bool(ProjectSettings::get_singleton()->get_setting("rendering/terrain/compiled_features", true))) {
		const struct {
			const char *name;
			bool value;
		} feats[] = { { "ground_deform_patch", ground_patch }, { "tm_geology", geology_enabled }, { "tm_dune_tone_on", sand_dune_tone }, { "tm_granule_on", sand_granule_ripples }, { "tm_bare_on", climate_bare_soil }, { "tm_face_multiplanar", face_multiplanar } };
		for (const auto &f : feats) {
			const String decl = vformat("uniform bool %s = ", f.name);
			const int at = c.find(decl);
			if (at < 0 && String(f.name) == "ground_deform_patch") {
				continue; // without ground_deform_enabled
			}
			ERR_CONTINUE_MSG(at < 0, vformat("TerrainMaterial3D: no uniform %s to compile in.", f.name));
			const int end = c.find(";", at);
			c = c.substr(0, at) + vformat("const bool %s = %s", f.name, f.value ? "true" : "false") + c.substr(end);
		}
	}
	// The page shader draws every pixel of its ground (rendering/terrain/virtual_texture/always_pages), marked ground too:
	// prints, mud and water lie on top of what the page holds, as they do on the blend.
	const bool always_pages = p_kind == GROUND_SHADER_PAGE && _always_pages();
	const String layered = always_pages ? String("!IN_RAY_TRACING") : (pt_layered.is_empty() ? String("false") : pt_layered);
	c = c.replace("TM_VT_LAYERED", layered);
	if (p_page_shader && !(always_pages && ground_patch)) {
		// Ruts, prints and mud leave the shader: the landscape has none, and on the patch round a character the pick
		// (tm_patch_touched()) keeps marked ground for the full shader. Only what the fragment calls: the vertex
		// function stays word for word the ground's own.
		c = c.replace("if (!ground_deform_patch || ground_deform_rect.z <= 0.0) {", "if (true) {");
	}
	if (p_kind == GROUND_SHADER_PICK) {
		// Depth only, no page asked for and nothing reported: a write would keep the depth test from running first.
		const String ask = "\t\t\tPAGE_FEEDBACK = vt_key;\n";
		// The report's block, found by what it writes: its condition may change.
		const int report_write = c.find("\t\tPAGE_FEEDBACK = tm_vt_report(");
		const int report = report_write < 0 ? -1 : c.rfind("\n\tif (", report_write) + 1;
		const int report_end = report < 0 ? -1 : c.find("\n\t}\n", report);
		const String guard = "\tif (!IN_DEPTH_ONLY_PASS) {\n";
		ERR_FAIL_COND_V(!c.contains(ask) || report <= 0 || report_end < 0 || !c.contains(guard), String());
		c = c.substr(0, report) + "\tif (!tm_vt_may || tm_vt_why != 0.0) {\n\t\tdiscard; // the blend per pixel draws it\n\t}\n" + c.substr(report_end + 4);
		c = c.replace(ask, "").replace(guard, "\tif (true) {\n");
	}
	_region_gate_code(c);
	for (int i = 0; i < RSE::SHADER_REGION_GATE_MAX; i++) {
		if (leave_out & (1u << i)) {
			c = c.replace("REGION_REACH" + itos(i), "false");
		}
	}
	const bool patch_pages = bool(ProjectSettings::get_singleton()->get_setting("rendering/terrain/virtual_texture/patch_pages", true));
	c = c.replace("TM_VT_GATE", !ground_deform_enabled || always_pages ? "" : (patch_pages ? "&& !(ground_deform_patch && tm_patch_touched(wp.xz))" : "&& !ground_deform_patch"));
	// The branch vertex() takes at a hit on the ground round a character: its place alone, no normal, tangent or CUSTOM.
	c = c.replace("\t\tTM_VT_PATCH_REPORT\n", ground_deform_enabled ? "\t\tif (IN_RAY_TRACING) {\n\t\t\tPAGE_FEEDBACK = tm_vt_report_patch(PAGE_FEEDBACK, ground_deform_patch && ground_deform_rect.z > 0.0);\n\t\t}\n" : "");
	// Why the pages do not hold it, for the statistics alone (tm_vt_report).
	c = c.replace("TM_VT_NEED", ground_deform_enabled ? (patch_pages ? "(tm_pn.y <= terrain_vt_params2.y ? 7 : (ground_deform_patch && tm_patch_touched(wp.xz) ? 6 : 2))" : "(tm_pn.y <= terrain_vt_params2.y ? 7 : (ground_deform_patch ? (tm_patch_touched(wp.xz) ? 6 : 5) : 2))") : "(tm_pn.y <= terrain_vt_params2.y ? 7 : 2)");
	// The patch follows cliff relief every few cm, the landscape its pages were baked from every metre or so: a ledge's
	// lip or a joint that turns away from the page's camera is a line there or missing. Where the relief's own normal is
	// not the page's (37 degrees apart; the layers' bumps bend it less) the blend draws the face.
	c = c.replace("TM_PATCH_FACE", ground_deform_enabled && patch_pages && !always_pages && !short_coarser ? R"(			if (ground_deform_patch && RAY_IS_PRIMARY && vt_whole && tm_vt_relief) {
				vec3 pf_k = vec3(tm_cl_p.w, tm_cl_n.w, tm_cl_kj) * (1.0 - smoothstep(0.3, 0.6, tm_fp0)) * (1.0 - smoothstep(0.6, 1.2, tm_fp0));
				vec3 pf_n = normalize(mat3(MODEL_MATRIX) * tm_cl_normal(tm_cl_p.xyz, normalize(tm_cl_n.xyz), pf_k, max(0.15, tm_fp0)));
				vt_whole = dot(pf_n, tm_vt_normal(vt1.xy, vt_read_side)) > 0.8;
			}
)" : "");
	c = c.replace("TM_VT_FACE_GATE\n", short_coarser && !ground_patch ? "\t\t\tif (RAY_CHEAP_HIT && tm_vt_relief && vt3.a != 0.0) {\n\t\t\t\tvt_whole = false;\n\t\t\t}\n" : "");
	c = c.replace("\t\tTM_VT_SHORT_REPORT\n", short_coarser ? "\t\tif (RAY_CHEAP_HIT) {\n\t\t\tPAGE_FEEDBACK = tm_vt_report_short(PAGE_FEEDBACK, tm_vt && tm_vt_why != 0.0);\n\t\t}\n" : "");
	// Drawn from pages alone, such a face takes their colour and the relief's own normal; the landscape's the same where the
	// page read shows another face (a ledge in front of it, or the ground from above).
	c = c.replace("TM_PAGE_FACE", layered != "false" ? vformat(R"(				if (%s && tm_vt_relief && RAY_IS_PRIMARY && (%s || vt3.a != 0.0)) {
					vec3 pf_k = vec3(tm_cl_p.w, tm_cl_n.w, tm_cl_kj) * (1.0 - smoothstep(0.3, 0.6, tm_fp0)) * (1.0 - smoothstep(0.6, 1.2, tm_fp0));
					vec3 pf_n = normalize(mat3(MODEL_MATRIX) * tm_cl_normal(tm_cl_p.xyz, normalize(tm_cl_n.xyz), pf_k, max(0.15, tm_fp0)));
					sn = normalize(mix(pf_n, sn, smoothstep(0.7, 0.85, dot(pf_n, sn))));
				}
)", short_coarser && ground_patch ? String("IN_RAY_TRACING") : layered, ground_deform_enabled ? "ground_deform_patch" : "false") : String());
	// The ledges' shadow from the page's horizon. With the blend per pixel to fall back on, the patch marches all of its own.
	// Drawn from pages alone it reads the horizon too, also where a page's depth is refused: there the page mostly holds the
	// same face as the coarser mesh has it, and marching those pixels took them further from the blend's picture.
	c = c.replace("TM_PAGE_HORIZON", ground_deform_enabled ? "TM_VT_ANY || (tm_vt && terrain_vt_sun.w > 0.5 && !ground_deform_patch)" : "TM_VT_ANY || (tm_vt && terrain_vt_sun.w > 0.5)");
	c = c.replace("TM_PATCH_SLOPE", ground_deform_enabled && patch_pages ? "\t\t\t\tif (ground_deform_patch && RAY_IS_PRIMARY && ground_deform_rect.z > 0.0) {\n\t\t\t\t\tvec2 vt_ps = tm_patch_slope(wp.xz);\n\t\t\t\t\tsn = normalize(sn + max(sn.y, 0.0) * vec3(vt_ps.x, 0.0, vt_ps.y));\n\t\t\t\t}\n" : "");
	// Scree whose stones a pixel resolves: the page holds it without them (tm_vt_stones_apart()) and the shader that reads the
	// page adds them; the path tracer's short camera hit has no code for them and asks for the whole one.
	c = c.replace("TM_STONES_APART", rock_detail_enabled ? "(p_texel < 0.08 * tm_rock_detail_scale ? 1.0 : 0.0)" : "0.0");
	c = c.replace("TM_STONES_READ", cheap_hit ? "(!RAY_CHEAP_HIT && (RAY_IS_PRIMARY || !RAY_IS_DIFFUSE))" : "(RAY_IS_PRIMARY || !RAY_IS_DIFFUSE)");
	// Wherever such a page is read, not only where the parallax reaches: past it the stones still have their colour and normals.
	c = c.replace("TM_VT_SCREE_GATE", rock_detail_enabled && cheap_hit ? "vt_whole = !RAY_CHEAP_HIT || vt2.g <= 1e-3 || tm_stones_apart <= 0.0;" : "");
	c = c.replace("TM_VT_ANY", vt_any);
	// A layer's mean colour: its scan's smallest mip, tinted by the layer; a scan that is only detail averages to the tint.
	for (const int i : { int(LAYER_ROCK), int(LAYER_SOIL) }) {
		const Ref<TerrainMaterialLayer> &l = layers[i];
		const String n = LAYER_NAMES[i];
		const bool scan = l.is_valid() && l->get_albedo_texture().is_valid() && !l->is_detail_only();
		c = c.replace("TM_MEAN_" + n.to_upper(), scan ? vformat("(tm_%s_color.rgb * textureLod(tm_%s_albedo_tex, vec2(0.5), 16.0).rgb)", n, n) : vformat("tm_%s_color.rgb", n));
	}
	c = c.replace("TM_VT_RETRY", short_coarser ? "(IN_RAY_TRACING && RAY_IS_PRIMARY)" : "TM_VT_PAGE");
	c = c.replace("TM_VT_PAGE", p_page_shader ? String("!IN_RAY_TRACING") : (pt_layered.is_empty() ? String("false") : pt_layered));
	_surface_class_code(c, sf_used);
	_compatibility_tier_code(c);
	if (_noise_from_table()) {
		_noise_from_table_code(c, "// tm_vn: computed\n", "// tm_vn: end\n", tm_vn_table_code);
		_noise_from_table_code(c, "// tm_rd_noise: computed\n", "// tm_rd_noise: end\n", "float tm_rd_noise(vec3 p) {\n\treturn tm_vn(p);\n}\n");
		_noise_from_table_code(c, "// tm_rd_near_cell: computed\n", "// tm_rd_near_cell: end\n", tm_rd_near_cell_table_code);
		_noise_from_table_code(c, "// tm_rd_warp: computed\n", "// tm_rd_warp: end\n", tm_rd_warp_table_code);
		_noise_from_table_code(c, "// tm_rd_near: computed\n", "// tm_rd_near: end\n", tm_rd_near_list_code, "CURRENT_RENDERER == RENDERER_FORWARD_PLUS");
	}
	if (ground_deform_enabled && _relief_scale_from_map()) {
		_noise_from_table_code(c, "// tm_cl_scale: computed\n", "// tm_cl_scale: end\n", tm_cl_scale_map_code);
	}
	// Setting rendering/terrain/material/compact_shader_loops (on): off, the loops written [[dont_unroll]] are left
	// to the compiler, which may unroll them (the size before, for A/B).
	if (!bool(ProjectSettings::get_singleton()->get_setting("rendering/terrain/material/compact_shader_loops", true))) {
		c = c.replace("[[dont_unroll]] ", "");
	}
	perf_feature_add(PERF_GROUND_SHADERS, 1);
	perf_feature_add(PERF_GROUND_SHADERS_SCALE_MAP, c.contains("textureLod(ground_deform_relief_scale") ? 1 : 0);
	perf_feature_add(PERF_GROUND_SHADERS_TABLE, c.contains("texelFetch(tm_vn_table") ? 1 : 0);
	return c;
}

void TerrainMaterial3D::_update_params() {
	_ground_color_check(false);
	if (_noise_from_table()) {
		set_shader_parameter("tm_vn_table", _noise_table());
		if (rock_detail_enabled && RenderingServer::get_singleton()->get_current_rendering_method() == "forward_plus") {
			set_shader_parameter("tm_rd_near_list", _near_list());
		}
	}
	set_shader_parameter("tm_geology", geology_enabled);
	set_shader_parameter("tm_dune_tone_on", sand_dune_tone);
	set_shader_parameter("tm_granule_on", sand_granule_ripples);
	set_shader_parameter("tm_sea_level", sea_level);
	set_shader_parameter("tm_beach_height", beach_height);
	set_shader_parameter("tm_rock_cos", Math::cos(Math::deg_to_rad(rock_slope)));
	set_shader_parameter("tm_cliff_cos", Math::cos(Math::deg_to_rad(cliff_slope)));
	set_shader_parameter("tm_rock_detail_scale", rock_detail_scale);
	set_shader_parameter("tm_scree_blocks_distance", scree_blocks_distance);
	set_shader_parameter("tm_gc_on", cover_near.is_valid() && cover_far.is_valid());
	if (cover_near.is_valid() && cover_far.is_valid()) {
		set_shader_parameter("tm_gc_near", cover_near);
		set_shader_parameter("tm_gc_far", cover_far);
		set_shader_parameter("tm_gc_near_rect", Vector4(cover_near_rect.position.x, cover_near_rect.position.y, cover_near_rect.size.x, cover_near_rect.size.y));
		set_shader_parameter("tm_gc_far_rect", Vector4(cover_far_rect.position.x, cover_far_rect.position.y, cover_far_rect.size.x, cover_far_rect.size.y));
		set_shader_parameter("tm_gc_reach", cover_reach);
		set_shader_parameter("tm_gc_band", cover_band);
		set_shader_parameter("tm_gc_size", cover_size);
		PackedVector3Array cols;
		cols.resize(8);
		for (int i = 0; i < 8; i++) {
			const Color c = i < cover_colors.size() ? cover_colors[i] : Color(0.35, 0.33, 0.3);
			cols.set(i, Vector3(c.r, c.g, c.b));
		}
		set_shader_parameter("tm_gc_colors", cols);
	}
	set_shader_parameter("tm_alluvium_area", alluvium_area);
	set_shader_parameter("tm_blend_depth", blend_depth);
	set_shader_parameter("tm_detail_octaves", detail_octaves);
	set_shader_parameter("tm_snow_max_slope", snow_max_slope);
	set_shader_parameter("tm_bare_on", climate_bare_soil);
	set_shader_parameter("tm_bare_soil_color", bare_soil_color);
	set_shader_parameter("tm_bare_alluvium_color", bare_alluvium_color);
	set_shader_parameter("tm_bare_cold_color", bare_cold_color);
	set_shader_parameter("tm_cured_cover_color", cured_cover_color);
	set_shader_parameter("tm_tundra_cover_color", tundra_cover_color);
	set_shader_parameter("tm_face_multiplanar", face_multiplanar);
	if (sky_occlusion_enabled) {
		set_shader_parameter("tm_sky_occlusion", sky_occlusion);
		set_shader_parameter("tm_far_shadow_start", far_shadow_start);
	}
	if (far_blend_enabled) {
		set_shader_parameter("tm_far_start", far_start);
		set_shader_parameter("tm_far_fade", far_fade);
	}
	if (canopy_far_enabled) {
		set_shader_parameter("tm_canopy_start", canopy_start);
		set_shader_parameter("tm_canopy_fade", canopy_fade);
		set_shader_parameter("tm_canopy_shade", canopy_shade);
		set_shader_parameter("tm_canopy_specular", canopy_specular);
	}
	set_shader_parameter("displacement_max", _get_displacement_max());
	for (int i = 0; i < LAYER_MAX; i++) {
		const String n = LAYER_NAMES[i];
		const Ref<TerrainMaterialLayer> &l = layers[i];
		set_shader_parameter("tm_" + n + "_color", l.is_valid() ? l->get_color() : LAYER_DEFAULT_COLORS[i]);
		set_shader_parameter("tm_" + n + "_roughness", l.is_valid() ? l->get_roughness() : 0.9f);
		set_shader_parameter("tm_" + n + "_normal", l.is_valid() ? l->get_normal_strength() : 1.0f);
		set_shader_parameter("tm_" + n + "_scale", 1.0f / (l.is_valid() ? l->get_tile_size() : 4.0f));
		set_shader_parameter("tm_" + n + "_porosity", l.is_valid() ? l->get_porosity() : 0.7f);
		set_shader_parameter("tm_" + n + "_disp", l.is_valid() && l->get_height_texture().is_valid() ? Vector2(l->get_displacement(), l->get_displacement_midlevel()) : Vector2(0.0f, 0.5f));
		if (l.is_valid()) {
			if (l->get_albedo_texture().is_valid()) {
				set_shader_parameter("tm_" + n + "_albedo_tex", l->get_albedo_texture());
				const Color m = l->is_detail_only() ? l->get_albedo_mean() : Color(1, 1, 1);
				set_shader_parameter("tm_" + n + "_albedo_mean", Vector3(m.r, m.g, m.b));
			}
			if (l->get_normal_texture().is_valid()) {
				set_shader_parameter("tm_" + n + "_normal_tex", l->get_normal_texture());
			}
			if (l->get_roughness_texture().is_valid()) {
				set_shader_parameter("tm_" + n + "_roughness_tex", l->get_roughness_texture());
				set_shader_parameter("tm_" + n + "_roughness_mean", l->is_detail_only() ? l->get_roughness_mean() : 1.0f);
			}
			if (l->get_height_texture().is_valid()) {
				set_shader_parameter("tm_" + n + "_height_tex", l->get_height_texture());
			}
		}
	}
	if (marking_texture.is_valid()) {
		set_shader_parameter("tm_mk_map", marking_texture);
		set_shader_parameter("tm_mk_rect", Vector4(marking_baked_rect.position.x, marking_baked_rect.position.y, marking_baked_rect.size.x, marking_baked_rect.size.y));
		PackedVector4Array paint;
		for (int i = 0; i < 16; i++) {
			const Color c = i < int(marking_palette.size()) ? marking_palette[i] : Color(0, 0, 0, 1);
			paint.push_back(Vector4(c.r, c.g, c.b, c.a));
		}
		set_shader_parameter("tm_mk_paint", paint);
	}
	if (class_targets_texture.is_valid()) {
		set_shader_parameter("tm_sc_map", class_targets_texture);
		set_shader_parameter("tm_sc_rect", Vector4(surface_class_rect.position.x, surface_class_rect.position.y, MAX(surface_class_rect.size.x, real_t(1e-3)), MAX(surface_class_rect.size.y, real_t(1e-3))));
		const int used = _used_surfaces();
		for (int i = 0; i < SURFACE_MAX; i++) {
			if (!(used & (1 << i))) {
				continue;
			}
			const String n = String("tm_sf_") + SURFACE_NAMES[i];
			const Ref<TerrainMaterialLayer> &l = surfaces[i];
			set_shader_parameter(n + "_color", l.is_valid() ? l->get_color() : SURFACE_DEFAULT_COLORS[i]);
			set_shader_parameter(n + "_roughness", l.is_valid() ? l->get_roughness() : 0.9f);
			set_shader_parameter(n + "_normal", l.is_valid() ? l->get_normal_strength() : 1.0f);
			set_shader_parameter(n + "_scale", 1.0f / (l.is_valid() ? l->get_tile_size() : 4.0f));
			set_shader_parameter(n + "_porosity", l.is_valid() ? l->get_porosity() : SURFACE_DEFAULT_POROSITY[i]);
			set_shader_parameter(n + "_disp", l.is_valid() && l->get_height_texture().is_valid() ? Vector2(l->get_displacement(), l->get_displacement_midlevel()) : Vector2(0.0f, 0.5f));
			if (l.is_valid()) {
				if (l->get_albedo_texture().is_valid()) {
					set_shader_parameter(n + "_albedo_tex", l->get_albedo_texture());
					const Color m = l->is_detail_only() ? l->get_albedo_mean() : Color(1, 1, 1);
					set_shader_parameter(n + "_albedo_mean", Vector3(m.r, m.g, m.b));
				}
				if (l->get_normal_texture().is_valid()) {
					set_shader_parameter(n + "_normal_tex", l->get_normal_texture());
				}
				if (l->get_roughness_texture().is_valid()) {
					set_shader_parameter(n + "_roughness_tex", l->get_roughness_texture());
					set_shader_parameter(n + "_roughness_mean", l->is_detail_only() ? l->get_roughness_mean() : 1.0f);
				}
				if (l->get_height_texture().is_valid()) {
					set_shader_parameter(n + "_height_tex", l->get_height_texture());
				}
			}
		}
	}
	if (surface_tint_texture.is_valid()) {
		set_shader_parameter("tm_st_map", surface_tint_texture);
		set_shader_parameter("tm_st_rect", Vector4(surface_tint_rect.position.x, surface_tint_rect.position.y, MAX(surface_tint_rect.size.x, real_t(1e-3)), MAX(surface_tint_rect.size.y, real_t(1e-3))));
		for (int i = 0; i < TARGET_MAX; i++) {
			const Color m = _layer_mean(i);
			set_shader_parameter(vformat("tm_%s_tint_mean", i < LAYER_MAX ? String(LAYER_NAMES[i]) : String("sf_") + SURFACE_NAMES[i - TARGET_ASPHALT]), Vector3(m.r, m.g, m.b));
		}
	}
	for (int i = 0; i < OVERLAY_MAX; i++) {
		const Ref<TerrainMaterialLayer> &l = overlays[i];
		if (l.is_null()) {
			continue;
		}
		const String n = String("tm_ov_") + OVERLAY_NAMES[i];
		set_shader_parameter(n + "_normal", l->get_normal_strength());
		set_shader_parameter(n + "_scale", 1.0f / l->get_tile_size());
		set_shader_parameter(n + "_disp", l->get_height_texture().is_valid() ? Vector2(l->get_displacement(), l->get_displacement_midlevel()) : Vector2(0.0f, 0.5f));
		if (l->get_albedo_texture().is_valid()) {
			set_shader_parameter(n + "_albedo_tex", l->get_albedo_texture());
			const Color m = l->is_detail_only() ? l->get_albedo_mean() : Color(1, 1, 1);
			set_shader_parameter(n + "_albedo_mean", Vector3(m.r, m.g, m.b));
		}
		if (l->get_normal_texture().is_valid()) {
			set_shader_parameter(n + "_normal_tex", l->get_normal_texture());
		}
		if (l->get_roughness_texture().is_valid()) {
			set_shader_parameter(n + "_roughness_tex", l->get_roughness_texture());
			set_shader_parameter(n + "_roughness_mean", l->is_detail_only() ? l->get_roughness_mean() : 1.0f);
		}
		if (l->get_height_texture().is_valid()) {
			set_shader_parameter(n + "_height_tex", l->get_height_texture());
		}
	}
	// The snow scan for every snow drawer (SnowSurface3D reads these globals; one scan, no private copies): its normal,
	// roughness and (1 / tile, normal strength, roughness mean, 1). A material without one leaves them as they are.
	const Ref<TerrainMaterialLayer> &snow_scan = overlays[OVERLAY_SNOW];
	if (snow_scan.is_valid() && snow_scan->get_normal_texture().is_valid()) {
		RenderingServer *rs = RenderingServer::get_singleton();
		rs->global_shader_parameter_set("snow_grain_normal", snow_scan->get_normal_texture()->get_rid());
		if (snow_scan->get_roughness_texture().is_valid()) {
			rs->global_shader_parameter_set("snow_grain_roughness", snow_scan->get_roughness_texture()->get_rid());
		}
		const float rm = snow_scan->get_roughness_texture().is_valid() ? snow_scan->get_roughness_mean() : 0.0f;
		rs->global_shader_parameter_set("snow_grain_params", Vector4(1.0f / snow_scan->get_tile_size(), snow_scan->get_normal_strength(), rm, 1.0f));
	}
	// The mud scan for the plain-material ground patch and the path tracer (material.cpp ground_mud_detail()): its
	// maps and (1 / tile, normal strength, roughness map mean or 0, 1). A material without one leaves them as they are.
	const Ref<TerrainMaterialLayer> &mud_scan = overlays[OVERLAY_MUD];
	if (mud_scan.is_valid() && mud_scan->get_albedo_texture().is_valid()) {
		RenderingServer *rs = RenderingServer::get_singleton();
		rs->global_shader_parameter_set("ground_mud_albedo", mud_scan->get_albedo_texture()->get_rid());
		if (mud_scan->get_normal_texture().is_valid()) {
			rs->global_shader_parameter_set("ground_mud_normal", mud_scan->get_normal_texture()->get_rid());
		}
		if (mud_scan->get_roughness_texture().is_valid()) {
			rs->global_shader_parameter_set("ground_mud_roughness", mud_scan->get_roughness_texture()->get_rid());
		}
		if (mud_scan->get_height_texture().is_valid()) {
			rs->global_shader_parameter_set("ground_mud_height", mud_scan->get_height_texture()->get_rid());
		}
		rs->global_shader_parameter_set("ground_mud_params", Vector4(1.0f / mud_scan->get_tile_size(), mud_scan->get_normal_texture().is_valid() ? mud_scan->get_normal_strength() : 0.0f, mud_scan->get_roughness_texture().is_valid() ? mud_scan->get_roughness_mean() : 0.0f, 1.0f));
	}
	// The sand scans for the plain-material ground patch's sand and the path tracer (material.cpp ground_sand_detail()):
	// the sand layer's scan and the beach overlay's, with the beach band (sea level, beach height) the shader's beach
	// mask uses, so prints on a beach carry the beach sand's grain and on dunes the sand layer's.
	{
		RenderingServer *rs = RenderingServer::get_singleton();
		const Ref<TerrainMaterialLayer> scans[2] = { layers[LAYER_SAND], overlays[OVERLAY_BEACH] };
		static const char *names[2][5] = { { "ground_sand_scan_albedo", "ground_sand_scan_normal", "ground_sand_scan_roughness", "ground_sand_scan_params", "ground_sand_scan_height" },
			{ "ground_beach_scan_albedo", "ground_beach_scan_normal", "ground_beach_scan_roughness", "ground_beach_scan_params", "ground_beach_scan_height" } };
		for (int k = 0; k < 2; k++) {
			const Ref<TerrainMaterialLayer> &l = scans[k];
			if (l.is_null() || l->get_albedo_texture().is_null()) {
				continue;
			}
			rs->global_shader_parameter_set(names[k][0], l->get_albedo_texture()->get_rid());
			if (l->get_normal_texture().is_valid()) {
				rs->global_shader_parameter_set(names[k][1], l->get_normal_texture()->get_rid());
			}
			if (l->get_roughness_texture().is_valid()) {
				rs->global_shader_parameter_set(names[k][2], l->get_roughness_texture()->get_rid());
			}
			if (l->get_height_texture().is_valid()) { // its puddles and drying (ground_mud_prepare())
				rs->global_shader_parameter_set(names[k][4], l->get_height_texture()->get_rid());
			}
			rs->global_shader_parameter_set(names[k][3], Vector4(1.0f / l->get_tile_size(), l->get_normal_texture().is_valid() ? l->get_normal_strength() : 0.0f, l->get_roughness_texture().is_valid() ? l->get_roughness_mean() : 0.0f, 1.0f));
		}
		if (overlays[OVERLAY_BEACH].is_valid() && overlays[OVERLAY_BEACH]->get_albedo_texture().is_valid()) {
			rs->global_shader_parameter_set("ground_beach_band", Vector4(sea_level, beach_height, 0.0f, 1.0f));
		}
	}
	// Copies of this material (GroundSurface3D's near patch) follow its parameters through this signal.
	emit_changed();
}

// Compile time and code size (docs/ideas/pipeline-precompilation.md, "Terrain material compile time";
// docs/ideas/terrain-virtual-texture.md, "The ground shader's size"): the repeated height evaluations of the rock
// detail and cliff relief normals are written as loops in the source above, one call site each, kept loops by
// [[dont_unroll]]; rendering/terrain/material/compact_shader_loops off leaves them to the compiler.
String TerrainMaterial3D::get_shader_code() const {
	return _generate_shader_code();
}

void TerrainMaterial3D::update_shader() {
	dirty = false;
	shader->set_code(get_shader_code());
	_region_gates_set(shader);
	if (page_shader.is_valid()) {
		page_shader->set_code(_generate_shader_code(GROUND_SHADER_PAGE));
		_region_gates_set(page_shader);
	}
	if (pick_shader.is_valid()) {
		pick_shader->set_code(_generate_shader_code(GROUND_SHADER_PICK));
	}
	_update_params();
}

void TerrainMaterial3D::_queue_update() {
	if (dirty) {
		return;
	}
	dirty = true;
	callable_mp(this, &TerrainMaterial3D::update_shader).call_deferred();
}

void TerrainMaterial3D::_layer_changed() {
	_queue_update();
}

void TerrainMaterial3D::set_layer(Layer p_layer, const Ref<TerrainMaterialLayer> &p_value) {
	ERR_FAIL_INDEX(p_layer, LAYER_MAX);
	const Callable cb = callable_mp(this, &TerrainMaterial3D::_layer_changed);
	if (layers[p_layer].is_valid() && layers[p_layer]->is_connected(CoreStringName(changed), cb)) {
		layers[p_layer]->disconnect(CoreStringName(changed), cb);
	}
	layers[p_layer] = p_value;
	if (p_value.is_valid() && !p_value->is_connected(CoreStringName(changed), cb)) {
		p_value->connect(CoreStringName(changed), cb);
	}
	update_shader();
}

Ref<TerrainMaterialLayer> TerrainMaterial3D::get_layer(Layer p_layer) const {
	ERR_FAIL_INDEX_V(p_layer, LAYER_MAX, Ref<TerrainMaterialLayer>());
	return layers[p_layer];
}

void TerrainMaterial3D::set_overlay(Overlay p_overlay, const Ref<TerrainMaterialLayer> &p_value) {
	ERR_FAIL_INDEX(p_overlay, OVERLAY_MAX);
	const Callable cb = callable_mp(this, &TerrainMaterial3D::_layer_changed);
	if (overlays[p_overlay].is_valid() && overlays[p_overlay]->is_connected(CoreStringName(changed), cb)) {
		overlays[p_overlay]->disconnect(CoreStringName(changed), cb);
	}
	overlays[p_overlay] = p_value;
	if (p_value.is_valid() && !p_value->is_connected(CoreStringName(changed), cb)) {
		p_value->connect(CoreStringName(changed), cb);
	}
	_queue_update();
}

Ref<TerrainMaterialLayer> TerrainMaterial3D::get_overlay(Overlay p_overlay) const {
	ERR_FAIL_INDEX_V(p_overlay, OVERLAY_MAX, Ref<TerrainMaterialLayer>());
	return overlays[p_overlay];
}

void TerrainMaterial3D::set_surface(Surface p_surface, const Ref<TerrainMaterialLayer> &p_value) {
	ERR_FAIL_INDEX(p_surface, SURFACE_MAX);
	const Callable cb = callable_mp(this, &TerrainMaterial3D::_layer_changed);
	if (surfaces[p_surface].is_valid() && surfaces[p_surface]->is_connected(CoreStringName(changed), cb)) {
		surfaces[p_surface]->disconnect(CoreStringName(changed), cb);
	}
	surfaces[p_surface] = p_value;
	if (p_value.is_valid() && !p_value->is_connected(CoreStringName(changed), cb)) {
		p_value->connect(CoreStringName(changed), cb);
	}
	_queue_update();
}

Ref<TerrainMaterialLayer> TerrainMaterial3D::get_surface(Surface p_surface) const {
	ERR_FAIL_INDEX_V(p_surface, SURFACE_MAX, Ref<TerrainMaterialLayer>());
	return surfaces[p_surface];
}

// The class codes turned into targets (target + 1, 0 none) once, with mips that keep, of each 2x2, the target most
// texels hold (ties to the lower target): an index map cannot be averaged, so its coarser levels are point sampled
// as Activision's are (docs/ideas/survey-terrain.md).
void TerrainMaterial3D::_rebuild_class_targets() {
	Ref<Image> codes, targets;
	Ref<ImageTexture> tex;
	if (surface_class_map.is_valid() && !surface_class_map->is_empty()) {
		Ref<Image> src = surface_class_map->duplicate();
		if (src->is_compressed()) {
			src->decompress();
		}
		const int w = src->get_width();
		const int h = src->get_height();
		PackedByteArray cb;
		cb.resize(w * h);
		uint8_t *cw = cb.ptrw();
		if (src->get_format() == Image::FORMAT_R8 || src->get_format() == Image::FORMAT_L8) {
			const PackedByteArray d = src->get_data();
			memcpy(cw, d.ptr(), w * h);
		} else {
			// The red channel holds the code, as an 8-bit value (a float image's red read as 0..255).
			for (int y = 0; y < h; y++) {
				for (int x = 0; x < w; x++) {
					cw[y * w + x] = uint8_t(CLAMP(int(Math::round(src->get_pixel(x, y).r * 255.0f)), 0, 255));
				}
			}
		}
		codes = Image::create_from_data(w, h, false, Image::FORMAT_R8, cb);
		uint8_t lut[256];
		for (int i = 0; i < 256; i++) {
			const int t = i < surface_classes.size() ? surface_classes[i] : TARGET_NONE;
			lut[i] = uint8_t(t >= 0 && t < TARGET_MAX ? t + 1 : 0);
		}
		targets = Image::create_from_data(w, h, false, Image::FORMAT_R8, cb);
		targets->generate_mipmaps();
		{
			PackedByteArray td = targets->get_data();
			uint8_t *t = td.ptrw();
			for (int i = 0; i < w * h; i++) {
				t[i] = lut[cw[i]];
			}
			int64_t pofs = 0, psize = 0;
			int pw = w, ph = h;
			for (int m = 1; m < targets->get_mipmap_count() + 1; m++) {
				int64_t ofs, size;
				int mw, mh;
				targets->get_mipmap_offset_size_and_dimensions(m, ofs, size, mw, mh);
				for (int y = 0; y < mh; y++) {
					for (int x = 0; x < mw; x++) {
						int count[TARGET_MAX + 1] = {};
						for (int k = 0; k < 4; k++) {
							const int sx = MIN(2 * x + (k & 1), pw - 1);
							const int sy = MIN(2 * y + (k >> 1), ph - 1);
							count[t[pofs + sy * pw + sx]]++;
						}
						int best = 0;
						for (int c = 1; c <= TARGET_MAX; c++) {
							if (count[c] > count[best]) {
								best = c;
							}
						}
						t[ofs + y * mw + x] = uint8_t(best);
					}
				}
				pofs = ofs;
				psize = size;
				pw = mw;
				ph = mh;
			}
			(void)psize;
			targets = Image::create_from_data(w, h, true, Image::FORMAT_R8, td);
		}
		tex = ImageTexture::create_from_image(targets);
	}
	{
		RWLockWrite guard(class_lock);
		class_codes = codes;
		class_targets = targets;
		class_targets_texture = tex;
	}
	if ((class_targets.is_valid() || surface_tint_texture.is_valid()) && !ground_color_registered) {
		WorldContracts::register_ground_color(this);
		ground_color_registered = true;
	}
	_ground_color_check(true);
	update_shader();
	emit_changed(); // Landscape3D re-bakes its virtual texture's pages
}

void TerrainMaterial3D::set_surface_class_map(const Ref<Image> &p_map) {
	surface_class_map = p_map;
	_rebuild_class_targets();
}

void TerrainMaterial3D::set_surface_class_rect(const Rect2 &p_rect) {
	surface_class_rect = p_rect;
	_update_params();
	emit_changed();
}

void TerrainMaterial3D::set_surface_classes(const PackedInt32Array &p_classes) {
	surface_classes = p_classes;
	if (surface_classes.size() > 256) {
		surface_classes.resize(256);
	}
	_rebuild_class_targets();
}

void TerrainMaterial3D::set_surface_class(int p_code, SurfaceTarget p_target) {
	ERR_FAIL_INDEX(p_code, 256);
	ERR_FAIL_COND(p_target < TARGET_NONE || p_target >= TARGET_MAX);
	const int old = surface_classes.size();
	if (p_code >= old) {
		surface_classes.resize(p_code + 1);
		for (int i = old; i <= p_code; i++) {
			surface_classes.set(i, TARGET_NONE);
		}
	}
	surface_classes.set(p_code, p_target);
	_rebuild_class_targets();
}

TerrainMaterial3D::SurfaceTarget TerrainMaterial3D::get_surface_class(int p_code) const {
	return p_code >= 0 && p_code < surface_classes.size() ? SurfaceTarget(surface_classes[p_code]) : TARGET_NONE;
}

void TerrainMaterial3D::set_surface_tint_map(const Ref<Image> &p_map) {
	surface_tint_map = p_map;
	Ref<ImageTexture> tex;
	if (p_map.is_valid() && !p_map->is_empty()) {
		Ref<Image> img = p_map->duplicate();
		if (img->is_compressed()) {
			img->decompress();
		}
		img->convert(Image::FORMAT_RGBA8);
		if (!img->has_mipmaps()) {
			img->generate_mipmaps();
		}
		tex = ImageTexture::create_from_image(img);
		RWLockWrite guard(class_lock);
		tint_image = img;
	} else {
		RWLockWrite guard(class_lock);
		tint_image.unref();
	}
	surface_tint_texture = tex;
	if (tex.is_valid() && !ground_color_registered) {
		WorldContracts::register_ground_color(this);
		ground_color_registered = true;
	}
	_ground_color_check(true);
	update_shader();
	emit_changed();
}

void TerrainMaterial3D::set_surface_tint_rect(const Rect2 &p_rect) {
	surface_tint_rect = p_rect;
	_update_params();
	emit_changed();
}

void TerrainMaterial3D::set_surface_plant_share(Surface p_surface, float p_share) {
	ERR_FAIL_INDEX(p_surface, SURFACE_MAX);
	surface_plant_share[p_surface] = CLAMP(p_share, 0.0f, 1.0f);
}

float TerrainMaterial3D::get_surface_plant_share(Surface p_surface) const {
	ERR_FAIL_INDEX_V(p_surface, SURFACE_MAX, 0.0f);
	return surface_plant_share[p_surface];
}

// The shader's weights (tm_surface_class) at the base level, without its jitter. Caller holds class_lock.
void TerrainMaterial3D::_class_weights_at(const Vector2 &p_xz, float r_weights[TARGET_MAX], float &r_rules) const {
	for (int i = 0; i < TARGET_MAX; i++) {
		r_weights[i] = 0.0f;
	}
	r_rules = 1.0f;
	if (class_targets.is_null() || surface_class_rect.size.x <= 0.0f || surface_class_rect.size.y <= 0.0f) {
		return;
	}
	const Vector2 uv = (p_xz - surface_class_rect.position) / surface_class_rect.size;
	if (uv.x < 0.0f || uv.y < 0.0f || uv.x > 1.0f || uv.y > 1.0f) {
		return;
	}
	const int w = class_targets->get_width();
	const int h = class_targets->get_height();
	const uint8_t *t = class_targets->ptr();
	const float fx = uv.x * w - 0.5f;
	const float fy = uv.y * h - 0.5f;
	const int x0 = int(Math::floor(fx));
	const int y0 = int(Math::floor(fy));
	const float ax = fx - x0;
	const float ay = fy - y0;
	float wt[TARGET_MAX + 1] = {};
	for (int k = 0; k < 4; k++) {
		const int x = CLAMP(x0 + (k & 1), 0, w - 1);
		const int y = CLAMP(y0 + (k >> 1), 0, h - 1);
		wt[MIN(int(t[y * w + x]), int(TARGET_MAX))] += ((k & 1) ? ax : 1.0f - ax) * ((k >> 1) ? ay : 1.0f - ay);
	}
	r_rules = MIN(wt[0] * 2.0f, 1.0f);
	for (int i = 0; i < TARGET_MAX; i++) {
		r_weights[i] = MIN(wt[i + 1] * 2.0f, 1.0f);
	}
}

// Caller holds class_lock. Linear rgb, a how much applies; a 0 off the map.
Color TerrainMaterial3D::_tint_at(const Vector2 &p_xz) const {
	if (tint_image.is_null() || surface_tint_rect.size.x <= 0.0f || surface_tint_rect.size.y <= 0.0f) {
		return Color(0, 0, 0, 0);
	}
	const Vector2 uv = (p_xz - surface_tint_rect.position) / surface_tint_rect.size;
	if (uv.x < 0.0f || uv.y < 0.0f || uv.x > 1.0f || uv.y > 1.0f) {
		return Color(0, 0, 0, 0);
	}
	const int w = tint_image->get_width();
	const int h = tint_image->get_height();
	const float fx = CLAMP(uv.x * w - 0.5f, 0.0f, float(w - 1));
	const float fy = CLAMP(uv.y * h - 0.5f, 0.0f, float(h - 1));
	const int x0 = int(fx), y0 = int(fy);
	const int x1 = MIN(x0 + 1, w - 1), y1 = MIN(y0 + 1, h - 1);
	const float ax = fx - x0, ay = fy - y0;
	const Color c = tint_image->get_pixel(x0, y0).lerp(tint_image->get_pixel(x1, y0), ax).lerp(tint_image->get_pixel(x0, y1).lerp(tint_image->get_pixel(x1, y1), ax), ay);
	const Color l = c.srgb_to_linear();
	return Color(l.r, l.g, l.b, c.a);
}

// A target's mean albedo (linear) as its layer function draws it from afar; a: its porosity.
// The largest relief a layer's height map can give, in metres (shader: (height - midlevel) * displacement), within what
// the pages hold.
float TerrainMaterial3D::_get_displacement_max() const {
	float bound = 0.0f;
	const auto add = [&bound](const Ref<TerrainMaterialLayer> &p_layer) {
		if (p_layer.is_valid() && p_layer->get_height_texture().is_valid()) {
			const float mid = p_layer->get_displacement_midlevel();
			bound = MAX(bound, Math::abs(p_layer->get_displacement()) * MAX(Math::abs(mid), Math::abs(1.0f - mid)));
		}
	};
	for (const Ref<TerrainMaterialLayer> &layer : layers) {
		add(layer);
	}
	for (const Ref<TerrainMaterialLayer> &overlay : overlays) {
		add(overlay);
	}
	for (const Ref<TerrainMaterialLayer> &surface : surfaces) {
		add(surface);
	}
	return MIN(bound, 0.25f); // Half of TerrainVirtualTexture::RELIEF_RANGE.
}

// Tells the readers of the ground's colour (WorldContracts::get_ground_color_version()) when a value
// contract_ground_albedo_at() reads changed, and not for the material's other setters. p_maps: the class, tint or paint
// maps changed.
void TerrainMaterial3D::_ground_color_check(bool p_maps) {
	uint32_t h = hash_murmur3_one_32(uint32_t(geology_enabled) | uint32_t(climate_bare_soil) << 1);
	for (const float v : { float(rock_slope), float(cliff_slope), float(alluvium_area), float(sea_level), float(beach_height) }) {
		h = hash_murmur3_one_float(v, h);
	}
	auto add = [&h](const Color &p_c) {
		for (int i = 0; i < 4; i++) {
			h = hash_murmur3_one_float(p_c[i], h);
		}
	};
	for (const Color &c : { tundra_cover_color, cured_cover_color, bare_soil_color, bare_alluvium_color, bare_cold_color }) {
		add(c);
	}
	for (int i = 0; i < TARGET_MAX; i++) {
		add(_layer_mean(i));
	}
	if ((p_maps || h != ground_color_hash) && ground_color_registered) {
		WorldContracts::ground_color_changed();
	}
	ground_color_hash = h;
}

Color TerrainMaterial3D::_layer_mean(int p_target) const {
	const bool natural = p_target < LAYER_MAX;
	const Ref<TerrainMaterialLayer> &l = natural ? layers[p_target] : surfaces[p_target - TARGET_ASPHALT];
	Color c = l.is_valid() ? l->get_color() : (natural ? LAYER_DEFAULT_COLORS[p_target] : SURFACE_DEFAULT_COLORS[p_target - TARGET_ASPHALT]);
	c = c.srgb_to_linear();
	if (l.is_valid() && l->get_albedo_texture().is_valid() && !l->is_detail_only()) {
		// The scan is the colour (tinted by the layer's): its own mean.
		const Color m = l->get_albedo_mean();
		c = Color(c.r * m.r, c.g * m.g, c.b * m.b);
	}
	c.a = l.is_valid() ? l->get_porosity() : (natural ? 0.7f : SURFACE_DEFAULT_POROSITY[p_target - TARGET_ASPHALT]);
	return c;
}

int TerrainMaterial3D::get_surface_class_at(const Vector3 &p_position) const {
	RWLockRead guard(class_lock);
	if (class_codes.is_null() || surface_class_rect.size.x <= 0.0f || surface_class_rect.size.y <= 0.0f) {
		return -1;
	}
	const Vector2 uv = (Vector2(p_position.x, p_position.z) - surface_class_rect.position) / surface_class_rect.size;
	if (uv.x < 0.0f || uv.y < 0.0f || uv.x > 1.0f || uv.y > 1.0f) {
		return -1;
	}
	const int w = class_codes->get_width();
	const int h = class_codes->get_height();
	const int x = CLAMP(int(uv.x * w), 0, w - 1);
	const int y = CLAMP(int(uv.y * h), 0, h - 1);
	return class_codes->ptr()[y * w + x];
}

PackedFloat32Array TerrainMaterial3D::get_surface_weights_at(const Vector3 &p_position) const {
	float wt[TARGET_MAX];
	float rules;
	{
		RWLockRead guard(class_lock);
		_class_weights_at(Vector2(p_position.x, p_position.z), wt, rules);
	}
	PackedFloat32Array out;
	out.resize(TARGET_MAX + 1);
	for (int i = 0; i < TARGET_MAX; i++) {
		out.set(i, wt[i]);
	}
	out.set(TARGET_MAX, rules);
	return out;
}

float TerrainMaterial3D::get_surface_plant_share_at(const Vector3 &p_position) const {
	float wt[TARGET_MAX];
	float rules;
	{
		RWLockRead guard(class_lock);
		_class_weights_at(Vector2(p_position.x, p_position.z), wt, rules);
	}
	float total = rules, grow = rules;
	for (int i = 0; i < TARGET_MAX; i++) {
		total += wt[i];
		grow += wt[i] * (i < LAYER_MAX ? 1.0f : surface_plant_share[i - TARGET_ASPHALT]);
	}
	return total > 1e-6f ? grow / total : 1.0f;
}

void TerrainMaterial3D::set_markings(const TypedArray<TerrainMarking> &p_markings) {
	markings = p_markings;
	bake_markings();
}

void TerrainMaterial3D::set_marking_rect(const Rect2 &p_rect) {
	marking_rect = p_rect;
	bake_markings();
}

void TerrainMaterial3D::set_marking_texel(float p_metres) {
	marking_texel = MAX(p_metres, 0.005f);
	bake_markings();
}

// The field over marking_rect (or the markings' bounds, grown by a metre), at marking_texel metres or coarser where
// that would pass 4096 texels a side. Paints in linear colour.
void TerrainMaterial3D::bake_markings() {
	Ref<Image> img;
	Ref<ImageTexture> tex;
	LocalVector<Color> palette;
	Rect2 r = marking_rect;
	if (!markings.is_empty()) {
		if (r.size.x <= 0.0f || r.size.y <= 0.0f) {
			r = TerrainMarking::bounds(markings).grow(1.0f);
		}
		const float tx = MAX(marking_texel, float(MAX(r.size.x, r.size.y)) / 4096.0f);
		const int w = MAX(1, int(Math::ceil(r.size.x / tx)));
		const int h = MAX(1, int(Math::ceil(r.size.y / tx)));
		r.size = Vector2(w * tx, h * tx);
		img = TerrainMarking::bake(markings, r, w, h, palette);
		for (Color &c : palette) {
			const float rough = c.a;
			c = c.srgb_to_linear();
			c.a = rough;
		}
		if (img.is_valid()) {
			tex = ImageTexture::create_from_image(img);
		}
	}
	const bool had = marking_texture.is_valid();
	{
		RWLockWrite guard(class_lock);
		marking_image = img;
		marking_palette = palette;
		marking_baked_rect = r;
	}
	marking_texture = tex;
	if (tex.is_valid() && !ground_color_registered) {
		WorldContracts::register_ground_color(this);
		ground_color_registered = true;
	}
	_ground_color_check(true);
	if (had != tex.is_valid()) {
		update_shader();
	} else {
		_update_params();
	}
	emit_changed();
}

// The paint over a point, 0 or 1: the field filtered as the shader filters it (bilinear, texel centres at half
// texels), without its antialiasing; the paint of the nearest texel. Under the class lock.
float TerrainMaterial3D::_marking_at(const Vector2 &p_xz, Color &r_paint) const {
	if (marking_image.is_null() || marking_baked_rect.size.x <= 0.0f || marking_palette.is_empty()) {
		return 0.0f;
	}
	const Vector2 uv = (p_xz - marking_baked_rect.position) / marking_baked_rect.size;
	if (uv.x < 0.0f || uv.y < 0.0f || uv.x > 1.0f || uv.y > 1.0f) {
		return 0.0f;
	}
	const int w = marking_image->get_width(), h = marking_image->get_height();
	const float fx = float(uv.x) * w - 0.5f, fy = float(uv.y) * h - 0.5f;
	const int x0 = int(Math::floor(fx)), y0 = int(Math::floor(fy));
	const float ax = fx - x0, ay = fy - y0;
	Color m;
	for (int k = 0; k < 4; k++) {
		const int x = CLAMP(x0 + (k & 1), 0, w - 1), y = CLAMP(y0 + (k >> 1), 0, h - 1);
		m += marking_image->get_pixel(x, y) * (((k & 1) ? ax : 1.0f - ax) * ((k >> 1) ? ay : 1.0f - ay));
	}
	if (MAX(m.r, m.g) >= 0.0f) {
		return 0.0f;
	}
	const Color n = marking_image->get_pixel(CLAMP(int(uv.x * w), 0, w - 1), CLAMP(int(uv.y * h), 0, h - 1));
	r_paint = marking_palette[CLAMP(int(n.a + 0.5f), 0, int(marking_palette.size()) - 1)];
	return 1.0f;
}

float TerrainMaterial3D::get_marking_coverage_at(const Vector3 &p_position) const {
	RWLockRead guard(class_lock);
	Color paint;
	return _marking_at(Vector2(p_position.x, p_position.z), paint);
}

// A scan's map from a file (no import: the art folders are .gdignore'd), mipmapped; grey keeps only its luminance
// (a green grass scan as the fibre detail of straw, whose colour the layer sets).
static Ref<Texture2D> _tm_scan_texture(const String &p_path, bool p_normal, bool p_grey) {
	if (!FileAccess::exists(p_path)) {
		return Ref<Texture2D>();
	}
	Ref<Image> img = Image::load_from_file(p_path);
	if (img.is_null() || img->is_empty()) {
		return Ref<Texture2D>();
	}
	scan_texture_limit(img);
	if (p_grey && !p_normal) {
		img->convert(Image::FORMAT_RGB8);
		const int w = img->get_width();
		const int h = img->get_height();
		for (int y = 0; y < h; y++) {
			for (int x = 0; x < w; x++) {
				const Color c = img->get_pixel(x, y);
				const float l = c.get_luminance();
				img->set_pixel(x, y, Color(l, l, l));
			}
		}
	}
	img->generate_mipmaps(p_normal);
	// Block compressed as an import would (scan_texture_bc7.h): BC5 for the normal map, BC7 for the rest.
	return p_normal ? scan_texture_create_normal(img) : scan_texture_create(img);
}

int TerrainMaterial3D::load_scan_set(const String &p_dir, const PackedStringArray &p_slots, const String &p_maps) {
	const String cfg_path = p_dir.path_join("scans.cfg");
	Ref<ConfigFile> cfg;
	cfg.instantiate();
	if (!DirAccess::dir_exists_absolute(p_dir) || cfg->load(cfg_path) != OK) {
		WARN_PRINT(vformat("TerrainMaterial3D: no scan set at '%s' (fetch the art first): every ground layer is drawn flat.", cfg_path));
		return 0;
	}
	int n = 0;
	const Vector<String> sections = cfg->get_sections();
	for (const String &sec : sections) {
		int layer = -1;
		int overlay = -1;
		int surface = -1;
		for (int i = 0; i < LAYER_MAX; i++) {
			if (sec == LAYER_NAMES[i]) {
				layer = i;
			}
		}
		for (int i = 0; i < SURFACE_MAX; i++) {
			if (sec == SURFACE_NAMES[i]) {
				surface = i;
			}
		}
		for (int i = 0; i < OVERLAY_MAX; i++) {
			if (sec == OVERLAY_NAMES[i]) {
				overlay = i;
			}
		}
		if (cfg->has_section_key(sec, "system")) {
			continue; // another system's scan (system="rocks": stones and caves), read by that system's own loader
		}
		if (layer < 0 && overlay < 0 && surface < 0) {
			WARN_PRINT(vformat("TerrainMaterial3D: unknown slot [%s] in %s.", sec, cfg_path));
			continue;
		}
		if (!p_slots.is_empty() && !p_slots.has(sec)) {
			continue;
		}
		const String scan = cfg->get_value(sec, "scan", "");
		const String maps = p_maps.is_empty() ? String(cfg->get_value(sec, "maps", "anrh")) : p_maps;
		const bool grey = cfg->get_value(sec, "grey", false);
		const String base = p_dir.path_join(scan).path_join(scan);
		Ref<TerrainMaterialLayer> l;
		if (layer >= 0 && layers[layer].is_valid()) {
			l = layers[layer]->duplicate();
		} else if (surface >= 0 && surfaces[surface].is_valid()) {
			l = surfaces[surface]->duplicate();
		} else {
			l.instantiate();
			if (layer >= 0) {
				l->set_color(LAYER_DEFAULT_COLORS[layer]);
			} else if (surface >= 0) {
				l->set_color(SURFACE_DEFAULT_COLORS[surface]);
				l->set_porosity(SURFACE_DEFAULT_POROSITY[surface]);
			}
		}
		if (maps.contains("a")) {
			l->set_albedo_texture(_tm_scan_texture(base + "_albedo.jpg", false, grey));
		}
		if (maps.contains("n")) {
			l->set_normal_texture(_tm_scan_texture(base + "_normal.jpg", true, false));
		}
		if (maps.contains("r")) {
			l->set_roughness_texture(_tm_scan_texture(base + "_roughness.jpg", false, false));
		}
		if (maps.contains("h")) {
			l->set_height_texture(_tm_scan_texture(base + "_height.jpg", false, false));
		}
		if (l->get_albedo_texture().is_null() && l->get_normal_texture().is_null()) {
			WARN_PRINT(vformat("TerrainMaterial3D: scan '%s' for [%s] not found under %s.", scan, sec, p_dir));
			continue;
		}
		l->set_tile_size(cfg->get_value(sec, "tile", l->get_tile_size()));
		l->set_normal_strength(cfg->get_value(sec, "normal", l->get_normal_strength()));
		l->set_displacement(cfg->get_value(sec, "displacement", l->get_displacement()));
		l->set_displacement_midlevel(cfg->get_value(sec, "midlevel", l->get_displacement_midlevel()));
		if (layer >= 0) {
			set_layer(Layer(layer), l);
		} else if (surface >= 0) {
			set_surface(Surface(surface), l);
		} else {
			set_overlay(Overlay(overlay), l);
		}
		n++;
	}
	scan_texture_print_stats("TerrainMaterial3D");
	return n;
}

#define MAT_SETTER(m_type, m_name, m_expr) \
	void TerrainMaterial3D::set_##m_name(m_type p_value) { \
		m_name = m_expr; \
		_update_params(); \
	}
#define MAT_SETTER_CODE(m_type, m_name) \
	void TerrainMaterial3D::set_##m_name(m_type p_value) { \
		m_name = p_value; \
		update_shader(); \
	}

MAT_SETTER_CODE(bool, geology_enabled)
MAT_SETTER_CODE(bool, sand_dune_tone)
MAT_SETTER_CODE(bool, sand_granule_ripples)
MAT_SETTER(float, sea_level, p_value)
MAT_SETTER(float, beach_height, MAX(p_value, 0.0f))
MAT_SETTER(float, rock_slope, CLAMP(p_value, 0.0f, 90.0f))
MAT_SETTER(float, cliff_slope, CLAMP(p_value, 0.0f, 90.0f))
MAT_SETTER(float, alluvium_area, p_value)
MAT_SETTER(float, blend_depth, MAX(p_value, 0.001f))
MAT_SETTER(int, detail_octaves, CLAMP(p_value, 0, 8))
MAT_SETTER(float, snow_max_slope, CLAMP(p_value, 0.0f, 90.0f))
MAT_SETTER_CODE(bool, climate_bare_soil)
MAT_SETTER(const Color &, bare_soil_color, p_value)
MAT_SETTER(const Color &, bare_alluvium_color, p_value)
MAT_SETTER(const Color &, bare_cold_color, p_value)
MAT_SETTER(const Color &, cured_cover_color, p_value)
MAT_SETTER(const Color &, tundra_cover_color, p_value)
MAT_SETTER_CODE(bool, face_multiplanar)
MAT_SETTER_CODE(const String &, detail_code)
MAT_SETTER_CODE(bool, grass_tint_enabled)
void TerrainMaterial3D::set_vt_driven(bool p_driven) {
	if (vt_driven != p_driven) {
		vt_driven = p_driven;
		if (get_shader() == shader) {
			update_shader();
		} else {
			// A copy still on its source's shader: one of its own if it needs one, once whoever made it is done with it.
			callable_mp(this, &TerrainMaterial3D::_keep_own_shader).call_deferred();
		}
	}
}

// The patch round a character shows ruts and prints, which no page holds: only with patch_pages does its shader know which of
// its pixels are unmarked.
bool TerrainMaterial3D::_page_material_allowed() const {
	return !ground_patch || bool(ProjectSettings::get_singleton()->get_setting("rendering/terrain/virtual_texture/patch_pages", true));
}

// All ground in raster from its pages: the page shader draws it whole, with no second shader for the pixels it once refused.
bool TerrainMaterial3D::_always_pages() const {
	return bool(ProjectSettings::get_singleton()->get_setting("rendering/terrain/virtual_texture/always_pages", true));
}

// The same material without the blend per pixel, for ground whose pages all serve it: a shader of its own, so its pixels
// do not carry the blend's registers and code. Its parameters follow this one's.
// p_flat: a diagnostic, the ground's own vertices with a plain grey surface: what the ground costs without its shader.
RID TerrainMaterial3D::get_page_material(bool p_flat) {
	if (!_page_material_allowed()) {
		return RID();
	}
	if (p_flat) {
		if (flat_material.is_null()) {
			Ref<Shader> flat_shader;
			flat_shader.instantiate();
			const String guard = "\tif (!IN_DEPTH_ONLY_PASS) {\n";
			flat_shader->set_code(_generate_shader_code(GROUND_SHADER_PAGE).replace(guard, "\tif (true) {\n\t\tALBEDO = vec3(0.2);\n\t\tROUGHNESS = 0.9;\n\t} else {\n"));
			flat_material.instantiate();
			flat_material->set_shader(flat_shader);
			for (const KeyValue<StringName, Variant> &kv : _get_shader_parameters()) {
				flat_material->set_shader_parameter(kv.key, kv.value);
			}
		}
		return flat_material->get_rid();
	}
	const bool always = _always_pages();
	const int leave_out = GLOBAL_GET_CACHED(int, "rendering/terrain/virtual_texture/raster_leave_out_test");
	if (page_material.is_valid() && (always != page_shader_always || leave_out != page_shader_leave_out)) {
		page_shader->set_code(_generate_shader_code(GROUND_SHADER_PAGE)); // the setting changed
		_region_gates_set(page_shader);
	}
	page_shader_always = always;
	page_shader_leave_out = leave_out;
	if (page_material.is_null()) {
		page_shader.instantiate();
		page_shader->set_code(_generate_shader_code(GROUND_SHADER_PAGE));
		_region_gates_set(page_shader);
		page_material.instantiate();
		page_material->set_shader(page_shader);
		for (const KeyValue<StringName, Variant> &kv : _get_shader_parameters()) {
			page_material->set_shader_parameter(kv.key, kv.value);
		}
	}
	if (page_material->get_next_pass() != get_next_pass()) {
		page_material->set_next_pass(get_next_pass());
	}
	if (page_material->get_render_priority() != get_render_priority()) {
		page_material->set_render_priority(get_render_priority());
	}
	return page_material->get_rid();
}

// The pixels get_page_material() draws, by what this one leaves: it discards those whose page is not held or does not hold
// what is there. For RenderingServer.instance_geometry_set_color_material().
RID TerrainMaterial3D::get_page_pick_material() {
	if (!_page_material_allowed()) {
		return RID();
	}
	if (pick_material.is_null()) {
		const String code = _generate_shader_code(GROUND_SHADER_PICK);
		if (code.is_empty()) {
			return RID(); // the ground is drawn whole, as without the split
		}
		pick_shader.instantiate();
		pick_shader->set_code(code);
		pick_material.instantiate();
		pick_material->set_shader(pick_shader);
		for (const KeyValue<StringName, Variant> &kv : _get_shader_parameters()) {
			pick_material->set_shader_parameter(kv.key, kv.value);
		}
	}
	return pick_material->get_rid();
}

void TerrainMaterial3D::_shader_parameter_set(const StringName &p_param, const Variant &p_value) {
	if (p_param == SNAME("ground_deform_patch") && ground_patch != bool(p_value)) {
		// Compiled in: a copy that becomes the patch's leaves the shader it shares with its source.
		ground_patch = bool(p_value);
		shader = Ref<Shader>(memnew(Shader));
		set_shader(shader);
		update_shader();
	}
	if (page_material.is_valid()) {
		page_material->set_shader_parameter(p_param, p_value);
	}
	if (pick_material.is_valid()) {
		pick_material->set_shader_parameter(p_param, p_value);
	}
	if (flat_material.is_valid()) {
		flat_material->set_shader_parameter(p_param, p_value);
	}
}

// RockField3D's ground detail cover (see the shader's tm_gc_cover): null maps turn it off.
void TerrainMaterial3D::set_ground_cover(const Ref<Texture2D> &p_near, const Ref<Texture2D> &p_far, const Rect2 &p_near_rect, const Rect2 &p_far_rect, const Vector3 &p_reach, const Vector3 &p_band, const Vector3 &p_size, const PackedColorArray &p_colors) {
	cover_near = p_near;
	cover_far = p_far;
	cover_near_rect = p_near_rect;
	cover_far_rect = p_far_rect;
	cover_reach = p_reach;
	cover_band = p_band;
	cover_size = p_size;
	cover_colors = p_colors;
	_update_params();
}

MAT_SETTER_CODE(bool, rock_detail_enabled)
MAT_SETTER_CODE(bool, relief_displacement)
MAT_SETTER(float, rock_detail_scale, CLAMP(p_value, 0.1f, 10.0f))
MAT_SETTER(float, scree_blocks_distance, MAX(p_value, 0.0f))
MAT_SETTER_CODE(bool, wetness_enabled)
MAT_SETTER_CODE(bool, salt_bloom)
MAT_SETTER_CODE(bool, snow_enabled)
MAT_SETTER_CODE(bool, ground_deform_enabled)
MAT_SETTER(float, far_start, MAX(p_value, 0.0f))
MAT_SETTER_CODE(bool, far_start_from_vegetation)
MAT_SETTER_CODE(bool, bounce_lod)
MAT_SETTER_CODE(bool, cliff_self_shadow)
MAT_SETTER(float, far_fade, MAX(p_value, 1.0f))
MAT_SETTER(float, canopy_start, MAX(p_value, 0.0f))
MAT_SETTER(float, canopy_fade, MAX(p_value, 1.0f))
MAT_SETTER(float, canopy_shade, CLAMP(p_value, 0.0f, 1.0f))
MAT_SETTER(float, canopy_specular, CLAMP(p_value, 0.0f, 1.0f))
void TerrainMaterial3D::set_canopy_start_from_trees(bool p_value) {
	canopy_start_from_trees = p_value;
	update_shader();
	_update_params();
}

void TerrainMaterial3D::set_canopy_far_enabled(bool p_value) {
	canopy_far_enabled = p_value;
	update_shader();
	_update_params();
}

void TerrainMaterial3D::set_sky_occlusion_enabled(bool p_enabled) {
	sky_occlusion_enabled = p_enabled;
	update_shader();
}

MAT_SETTER(float, sky_occlusion, CLAMP(p_value, 0.0f, 1.0f))
MAT_SETTER(float, far_shadow_start, MAX(p_value, 0.0f))

void TerrainMaterial3D::set_far_blend_enabled(bool p_enabled) {
	far_blend_enabled = p_enabled;
	update_shader();
	_update_params();
}

void TerrainMaterial3D::use_generator(Object *p_generator) {
	TerrainGenerator3D *gen = Object::cast_to<TerrainGenerator3D>(p_generator);
	ERR_FAIL_NULL_MSG(gen, "use_generator() needs a TerrainGenerator3D.");
	ERR_FAIL_COND_MSG(!gen->has_result(), "Run the generator's generate() first.");
	sea_level = gen->get_sea_level();
	set_detail_code(gen->get_detail_shader_code());
	generator_id = gen->get_instance_id();
	if (!ground_color_registered) {
		WorldContracts::register_ground_color(this);
		ground_color_registered = true;
	}
}

// The shader's layer weights (terrain material fragment) on level-of-detail-free ground: no edge noise, the narrow
// slope bands, the generator's heightfield normal; each layer at its mean colour (a scan is divided by its own mean, and
// the tone patches average to 1).
Color TerrainMaterial3D::contract_ground_albedo_at(const Vector3 &p_position) const {
	// The surface class map and tint (docs/ideas/survey-terrain.md, item 1), as the shader weighs them.
	float cw[TARGET_MAX];
	float rules = 1.0f;
	Color tint(0, 0, 0, 0);
	Color paint;
	float painted = 0.0f;
	{
		RWLockRead guard(class_lock);
		_class_weights_at(Vector2(p_position.x, p_position.z), cw, rules);
		tint = _tint_at(Vector2(p_position.x, p_position.z));
		painted = _marking_at(Vector2(p_position.x, p_position.z), paint);
	}
	auto finish = [&](const Color &p_c) -> Color {
		// The tint map's colour is the mean: the blend's own mean gives way to it by its alpha. Paint over both, sealed.
		const Color t = tint.a > 0.0f ? Color(Math::lerp(p_c.r, tint.r, tint.a), Math::lerp(p_c.g, tint.g, tint.a), Math::lerp(p_c.b, tint.b, tint.a), p_c.a) : p_c;
		return painted > 0.0f ? Color(paint.r, paint.g, paint.b, 0.0f) : t;
	};
	const TerrainGenerator3D *gen = Object::cast_to<TerrainGenerator3D>(ObjectDB::get_instance(generator_id));
	if (!gen || !gen->has_result()) {
		// No generator: the classes alone, where they hold the point.
		Color c(0, 0, 0, 0);
		float total = 0.0f;
		for (int i = 0; i < TARGET_MAX; i++) {
			if (cw[i] > 0.0f) {
				const Color m = _layer_mean(i);
				c += m * cw[i];
				total += cw[i];
			}
		}
		if (total <= 1e-6f) {
			return Color(0, 0, 0, -1); // a tint alone gives no porosity
		}
		return finish(c / total);
	}
	// The landscape drawing this generator may hold run-time edits (craters, trenches): their heights and marks.
	const Vector3 ed = Landscape3D::edits_for_source_at(gen, p_position);
	auto edited = [&](const Vector3 &p_at) {
		return ed == Vector3() ? 0.0f : float(Landscape3D::edits_for_source_at(gen, p_at).x);
	};
	const float y = gen->get_height(p_position) + ed.x;
	if (Math::is_nan(y)) {
		return Color(0, 0, 0, -1);
	}
	// The heightfield's normal over 2 m.
	const float e = 2.0f;
	const float hx0 = gen->get_height(p_position + Vector3(-e, 0, 0)) + edited(p_position + Vector3(-e, 0, 0));
	const float hx1 = gen->get_height(p_position + Vector3(e, 0, 0)) + edited(p_position + Vector3(e, 0, 0));
	const float hz0 = gen->get_height(p_position + Vector3(0, 0, -e)) + edited(p_position + Vector3(0, 0, -e));
	const float hz1 = gen->get_height(p_position + Vector3(0, 0, e)) + edited(p_position + Vector3(0, 0, e));
	float ny = 1.0f;
	if (!Math::is_nan(hx0 + hx1 + hz0 + hz1)) {
		ny = Vector3(hx0 - hx1, 2.0f * e, hz0 - hz1).normalized().y;
	}
	const float rock_cos = Math::cos(Math::deg_to_rad(rock_slope));
	const float cliff_cos = Math::cos(Math::deg_to_rad(cliff_slope));
	const float steep = 1.0f - Math::smoothstep(rock_cos - 0.08f, rock_cos + 0.04f, ny);
	float w[LAYER_MAX] = {};
	float beach_sand = -1.0f;
	const Color g = geology_enabled ? gen->get_material_geology_at(p_position) : Color(Math::NaN, 0, 0, 0);
	if (!Math::is_nan(g.r)) {
		beach_sand = CLAMP(-g.r, 0.0f, 1.0f);
		const float cliff_rock = 1.0f - Math::smoothstep(cliff_cos - 0.08f, cliff_cos + 0.04f, ny);
		const float rock = MAX(Math::smoothstep(0.2f, 0.8f, CLAMP(g.g, 0.0f, 1.0f)), cliff_rock);
		const float till = CLAMP(-g.b, 0.0f, 1.0f) * (1.0f - rock);
		const float sg = CLAMP(g.b, 0.0f, 1.0f);
		float scree = sg * (1.0f - rock) + 0.45f * till;
		float rest = MAX(1.0f - rock - scree, 0.0f);
		const float regolith = Math::smoothstep(0.05f, 0.3f, sg) * (1.0f - till);
		scree += rest * regolith;
		rest *= 1.0f - regolith;
		const float bare_near = steep * MAX(Math::smoothstep(0.02f, 0.2f, CLAMP(g.g, 0.0f, 1.0f)), Math::smoothstep(0.02f, 0.2f, sg));
		scree += rest * bare_near;
		rest *= 1.0f - bare_near;
		float alluvium = Math::smoothstep(alluvium_area, alluvium_area + 1.0f, g.a) * Math::smoothstep(0.92f, 0.97f, ny);
		// Rill and gully floors (as the shader, without its noise): gravel lag, fans of fines below.
		const Vector2 gl = gen->get_gully_at(p_position, ny);
		const float gully = gl.x * (1.0f - rock);
		scree += rest * gully;
		rest *= 1.0f - gully;
		alluvium = MAX(alluvium, float(Math::smoothstep(0.15f, 0.8f, float(gl.y)) * Math::smoothstep(0.95f, 0.985f, ny)));
		w[LAYER_ROCK] = rock;
		w[LAYER_SCREE] = scree;
		w[LAYER_SOIL] = rest * (1.0f - alluvium);
		w[LAYER_ALLUVIUM] = rest * alluvium;
	} else {
		w[LAYER_ROCK] = steep;
		w[LAYER_SOIL] = 1.0f - steep;
		// As the shader: the beaches stay the generator's with geology off.
		const Color gb = gen->get_material_geology_at(p_position);
		if (!Math::is_nan(gb.r)) {
			beach_sand = CLAMP(-gb.r, 0.0f, 1.0f);
		}
	}
	float sand = beach_sand >= 0.0f ? MAX(beach_sand, 1.0f - Math::smoothstep(-0.2f, 0.3f, y - sea_level)) : 1.0f - Math::smoothstep(beach_height * 0.6f, beach_height, y - sea_level);
	if (beach_sand >= 0.0f) {
		// The swash's reach is sand, as the shader has it (its mean reach, 0.65 m over the mean sea).
		sand = MAX(sand, (w[LAYER_SOIL] + w[LAYER_ALLUVIUM]) * (1.0f - Math::smoothstep(0.65f, 1.05f, y - sea_level)));
	}
	const float sand_fringe = 1.0f - Math::smoothstep(0.9f, 1.0f, beach_sand); // as the shader: repose on the mask's fringe
	const float dune_hold = geology_enabled ? Math::smoothstep(0.9f, 1.0f, gen->get_dune_cover_at(p_position.x, p_position.z)) : 0.0f; // as the shader: dune faces hold to their marram repose
	const float sand_gate = Math::lerp(MAX(1.0f - Math::smoothstep(0.682f, 0.719f, ny), sand_fringe * (1.0f - Math::smoothstep(0.799f, 0.829f, ny))), 1.0f - Math::smoothstep(0.574f, 0.643f, ny), dune_hold);
	const float sand_steep = beach_sand > 0.0f ? Math::lerp(steep, sand_gate, beach_sand) : steep;
	sand *= 1.0f - sand_steep;
	for (int i = 0; i < LAYER_SAND; i++) {
		w[i] *= 1.0f - sand;
	}
	w[LAYER_SAND] = sand;
	for (int i = 0; i < LAYER_MAX; i++) {
		w[i] = w[i] * rules + cw[i];
	}
	const float bare = climate_bare_soil ? MAX(WorldContracts::climate_bare_share_at(Vector3(p_position.x, y, p_position.z)), 0.0f) /* both shares follow the ground height */ : 0.0f;
	const float cured = climate_bare_soil ? MAX(WorldContracts::climate_cured_share_at(Vector3(p_position.x, y, p_position.z)), 0.0f) : 0.0f;
	const float tundra = climate_bare_soil ? WorldContracts::tundra_cover_for_july(WorldContracts::climate_july_at(Vector3(p_position.x, y, p_position.z))) : 0.0f;
	const float bare_cold = bare > 0.0f ? WorldContracts::climate_bare_cold_fraction_at(Vector3(p_position.x, y, p_position.z)) : 0.0f;
	Color c(0, 0, 0, 0);
	float total = 0.0f;
	for (int i = 0; i < LAYER_MAX; i++) {
		if (w[i] <= 0.0f) {
			continue;
		}
		const Ref<TerrainMaterialLayer> &l = layers[i];
		Color lc = (l.is_valid() ? l->get_color() : LAYER_DEFAULT_COLORS[i]).srgb_to_linear();
		if (tundra > 0.0f && (i == LAYER_SOIL || i == LAYER_ALLUVIUM)) {
			lc = lc.lerp(tundra_cover_color.srgb_to_linear(), tundra); // the cold ground's moss and lichen mat
		}
		if (cured > 0.0f && (i == LAYER_SOIL || i == LAYER_ALLUVIUM)) {
			lc = lc.lerp(cured_cover_color.srgb_to_linear(), i == LAYER_SOIL ? cured : 0.8f * cured); // the cover cured to straw
		}
		if (bare > 0.0f && (i == LAYER_SOIL || i == LAYER_ALLUVIUM)) {
			lc = lc.lerp((i == LAYER_SOIL ? bare_soil_color : bare_alluvium_color).lerp(bare_cold_color, bare_cold).srgb_to_linear(), bare); // the patches' mean, as the shader from afar
		}
		const float por = l.is_valid() ? l->get_porosity() : 0.7f;
		c.r += lc.r * w[i];
		c.g += lc.g * w[i];
		c.b += lc.b * w[i];
		c.a += por * w[i];
		total += w[i];
	}
	for (int i = TARGET_ASPHALT; i < TARGET_MAX; i++) {
		if (cw[i] > 0.0f) {
			const Color m = _layer_mean(i);
			c += m * cw[i];
			total += cw[i];
		}
	}
	if (total <= 1e-6f) {
		return Color(0, 0, 0, -1);
	}
	// The classes, tint and paint first: an edit's turned soil and scorch lie over all of them.
	Color out = finish(Color(c.r / total, c.g / total, c.b / total, c.a / total));
	if (ed.y > 0.0f || ed.z > 0.0f) {
		// The edits' marks as the shader draws them from the stand map, as means over a few metres: disturbed soil as
		// fresh turned humus (its clods' mean, 0.086 0.066 0.047), all of the ground from about half a mark up, scorch as
		// soot over it (0.052 0.047 0.042).
		const float dk = Math::smoothstep(0.2f, 0.8f, CLAMP(float(ed.y), 0.0f, 1.0f));
		out.r = Math::lerp(out.r, 0.086f, dk);
		out.g = Math::lerp(out.g, 0.066f, dk);
		out.b = Math::lerp(out.b, 0.047f, dk);
		const float sk = CLAMP(float(ed.z), 0.0f, 1.0f) * MAX(dk, (1.0f - w[LAYER_ROCK]) * (1.0f - w[LAYER_SAND] * 0.5f));
		out.r = Math::lerp(out.r, 0.052f, sk);
		out.g = Math::lerp(out.g, 0.047f, sk);
		out.b = Math::lerp(out.b, 0.042f, sk);
	}
	return out;
}

void TerrainMaterial3D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_ground_cover", "near", "far", "near_rect", "far_rect", "reach", "band", "size", "colors"), &TerrainMaterial3D::set_ground_cover);
	ClassDB::bind_method(D_METHOD("update_shader"), &TerrainMaterial3D::update_shader);
	ClassDB::bind_method(D_METHOD("get_shader_code"), &TerrainMaterial3D::get_shader_code);
	ClassDB::bind_method(D_METHOD("set_layer", "layer", "value"), &TerrainMaterial3D::set_layer);
	ClassDB::bind_method(D_METHOD("get_layer", "layer"), &TerrainMaterial3D::get_layer);
	ClassDB::bind_method(D_METHOD("set_overlay", "overlay", "value"), &TerrainMaterial3D::set_overlay);
	ClassDB::bind_method(D_METHOD("get_overlay", "overlay"), &TerrainMaterial3D::get_overlay);
	ClassDB::bind_method(D_METHOD("load_scan_set", "dir", "slots", "maps"), &TerrainMaterial3D::load_scan_set, DEFVAL(PackedStringArray()), DEFVAL(String()));
	ClassDB::bind_method(D_METHOD("use_generator", "generator"), &TerrainMaterial3D::use_generator);
	ClassDB::bind_method(D_METHOD("get_generator"), &TerrainMaterial3D::get_generator);
	ClassDB::bind_method(D_METHOD("get_ground_albedo_at", "position"), &TerrainMaterial3D::get_ground_albedo_at);
	ClassDB::bind_method(D_METHOD("set_surface", "surface", "value"), &TerrainMaterial3D::set_surface);
	ClassDB::bind_method(D_METHOD("get_surface", "surface"), &TerrainMaterial3D::get_surface);
	ClassDB::bind_method(D_METHOD("set_surface_class_map", "map"), &TerrainMaterial3D::set_surface_class_map);
	ClassDB::bind_method(D_METHOD("get_surface_class_map"), &TerrainMaterial3D::get_surface_class_map);
	ClassDB::bind_method(D_METHOD("set_surface_class_rect", "rect"), &TerrainMaterial3D::set_surface_class_rect);
	ClassDB::bind_method(D_METHOD("get_surface_class_rect"), &TerrainMaterial3D::get_surface_class_rect);
	ClassDB::bind_method(D_METHOD("set_surface_classes", "classes"), &TerrainMaterial3D::set_surface_classes);
	ClassDB::bind_method(D_METHOD("get_surface_classes"), &TerrainMaterial3D::get_surface_classes);
	ClassDB::bind_method(D_METHOD("set_surface_class", "code", "target"), &TerrainMaterial3D::set_surface_class);
	ClassDB::bind_method(D_METHOD("get_surface_class", "code"), &TerrainMaterial3D::get_surface_class);
	ClassDB::bind_method(D_METHOD("set_surface_tint_map", "map"), &TerrainMaterial3D::set_surface_tint_map);
	ClassDB::bind_method(D_METHOD("get_surface_tint_map"), &TerrainMaterial3D::get_surface_tint_map);
	ClassDB::bind_method(D_METHOD("set_surface_tint_rect", "rect"), &TerrainMaterial3D::set_surface_tint_rect);
	ClassDB::bind_method(D_METHOD("get_surface_tint_rect"), &TerrainMaterial3D::get_surface_tint_rect);
	ClassDB::bind_method(D_METHOD("set_surface_plant_share", "surface", "share"), &TerrainMaterial3D::set_surface_plant_share);
	ClassDB::bind_method(D_METHOD("get_surface_plant_share", "surface"), &TerrainMaterial3D::get_surface_plant_share);
	ClassDB::bind_method(D_METHOD("has_surface_classes"), &TerrainMaterial3D::has_surface_classes);
	ClassDB::bind_method(D_METHOD("set_markings", "markings"), &TerrainMaterial3D::set_markings);
	ClassDB::bind_method(D_METHOD("get_markings"), &TerrainMaterial3D::get_markings);
	ClassDB::bind_method(D_METHOD("set_marking_rect", "rect"), &TerrainMaterial3D::set_marking_rect);
	ClassDB::bind_method(D_METHOD("get_marking_rect"), &TerrainMaterial3D::get_marking_rect);
	ClassDB::bind_method(D_METHOD("set_marking_texel", "metres"), &TerrainMaterial3D::set_marking_texel);
	ClassDB::bind_method(D_METHOD("get_marking_texel"), &TerrainMaterial3D::get_marking_texel);
	ClassDB::bind_method(D_METHOD("bake_markings"), &TerrainMaterial3D::bake_markings);
	ClassDB::bind_method(D_METHOD("get_marking_field"), &TerrainMaterial3D::get_marking_field);
	ClassDB::bind_method(D_METHOD("get_marking_coverage_at", "position"), &TerrainMaterial3D::get_marking_coverage_at);
	ClassDB::bind_method(D_METHOD("get_surface_class_at", "position"), &TerrainMaterial3D::get_surface_class_at);
	ClassDB::bind_method(D_METHOD("get_surface_plant_share_at", "position"), &TerrainMaterial3D::get_surface_plant_share_at);
	ClassDB::bind_method(D_METHOD("get_surface_weights_at", "position"), &TerrainMaterial3D::get_surface_weights_at);
#define BIND_PROP(m_type, m_name, m_get, m_hint, m_hint_str) \
	ClassDB::bind_method(D_METHOD("set_" #m_name, "value"), &TerrainMaterial3D::set_##m_name); \
	ClassDB::bind_method(D_METHOD(#m_get), &TerrainMaterial3D::m_get); \
	ADD_PROPERTY(PropertyInfo(m_type, #m_name, m_hint, m_hint_str), "set_" #m_name, #m_get);

	for (int i = 0; i < LAYER_MAX; i++) {
		ADD_PROPERTYI(PropertyInfo(Variant::OBJECT, String(LAYER_NAMES[i]) + "_layer", PROPERTY_HINT_RESOURCE_TYPE, "TerrainMaterialLayer"), "set_layer", "get_layer", i);
	}
	ADD_GROUP("Overlay scans", "");
	for (int i = 0; i < OVERLAY_MAX; i++) {
		ADD_PROPERTYI(PropertyInfo(Variant::OBJECT, String(OVERLAY_NAMES[i]) + "_scan", PROPERTY_HINT_RESOURCE_TYPE, "TerrainMaterialLayer"), "set_overlay", "get_overlay", i);
	}
	ADD_GROUP("Markings", "marking");
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "markings", PROPERTY_HINT_ARRAY_TYPE, MAKE_RESOURCE_TYPE_HINT("TerrainMarking")), "set_markings", "get_markings");
	ADD_PROPERTY(PropertyInfo(Variant::RECT2, "marking_rect", PROPERTY_HINT_NONE, "suffix:m"), "set_marking_rect", "get_marking_rect");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "marking_texel", PROPERTY_HINT_RANGE, "0.005,1,0.005,or_greater,suffix:m"), "set_marking_texel", "get_marking_texel");
	ADD_GROUP("Surface classes", "");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "surface_class_map", PROPERTY_HINT_RESOURCE_TYPE, "Image"), "set_surface_class_map", "get_surface_class_map");
	ADD_PROPERTY(PropertyInfo(Variant::RECT2, "surface_class_rect", PROPERTY_HINT_NONE, "suffix:m"), "set_surface_class_rect", "get_surface_class_rect");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_INT32_ARRAY, "surface_classes"), "set_surface_classes", "get_surface_classes");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "surface_tint_map", PROPERTY_HINT_RESOURCE_TYPE, "Image"), "set_surface_tint_map", "get_surface_tint_map");
	ADD_PROPERTY(PropertyInfo(Variant::RECT2, "surface_tint_rect", PROPERTY_HINT_NONE, "suffix:m"), "set_surface_tint_rect", "get_surface_tint_rect");
	for (int i = 0; i < SURFACE_MAX; i++) {
		ADD_PROPERTYI(PropertyInfo(Variant::OBJECT, String(SURFACE_NAMES[i]) + "_surface", PROPERTY_HINT_RESOURCE_TYPE, "TerrainMaterialLayer"), "set_surface", "get_surface", i);
		ADD_PROPERTYI(PropertyInfo(Variant::FLOAT, String(SURFACE_NAMES[i]) + "_plant_share", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_surface_plant_share", "get_surface_plant_share", i);
	}
	ADD_GROUP("", "");
	BIND_PROP(Variant::BOOL, geology_enabled, is_geology_enabled, PROPERTY_HINT_NONE, "")
	BIND_PROP(Variant::BOOL, sand_dune_tone, is_sand_dune_tone, PROPERTY_HINT_NONE, "")
	BIND_PROP(Variant::BOOL, sand_granule_ripples, is_sand_granule_ripples, PROPERTY_HINT_NONE, "")
	BIND_PROP(Variant::FLOAT, sea_level, get_sea_level, PROPERTY_HINT_NONE, "suffix:m")
	BIND_PROP(Variant::FLOAT, beach_height, get_beach_height, PROPERTY_HINT_RANGE, "0,20,0.01,suffix:m")
	BIND_PROP(Variant::FLOAT, rock_slope, get_rock_slope, PROPERTY_HINT_RANGE, "0,90,0.1,degrees")
	BIND_PROP(Variant::FLOAT, cliff_slope, get_cliff_slope, PROPERTY_HINT_RANGE, "0,90,0.1,degrees")
	BIND_PROP(Variant::FLOAT, alluvium_area, get_alluvium_area, PROPERTY_HINT_RANGE, "2,10,0.01")
	BIND_PROP(Variant::FLOAT, blend_depth, get_blend_depth, PROPERTY_HINT_RANGE, "0.001,1,0.001")
	BIND_PROP(Variant::INT, detail_octaves, get_detail_octaves, PROPERTY_HINT_RANGE, "0,8")
	BIND_PROP(Variant::STRING, detail_code, get_detail_code, PROPERTY_HINT_MULTILINE_TEXT, "")
	BIND_PROP(Variant::BOOL, grass_tint_enabled, is_grass_tint_enabled, PROPERTY_HINT_NONE, "")
	ClassDB::bind_method(D_METHOD("set_vt_driven", "driven"), &TerrainMaterial3D::set_vt_driven);
	ClassDB::bind_method(D_METHOD("is_vt_driven"), &TerrainMaterial3D::is_vt_driven);
	ClassDB::bind_method(D_METHOD("set_page_draw", "mode"), &TerrainMaterial3D::set_page_draw);
	ClassDB::bind_method(D_METHOD("get_page_draw"), &TerrainMaterial3D::get_page_draw);
	ClassDB::bind_method(D_METHOD("get_page_material", "flat"), &TerrainMaterial3D::get_page_material, DEFVAL(false));
	ClassDB::bind_method(D_METHOD("get_page_pick_material"), &TerrainMaterial3D::get_page_pick_material);
	BIND_PROP(Variant::BOOL, rock_detail_enabled, is_rock_detail_enabled, PROPERTY_HINT_NONE, "")
	BIND_PROP(Variant::BOOL, relief_displacement, is_relief_displacement, PROPERTY_HINT_NONE, "")
	BIND_PROP(Variant::FLOAT, rock_detail_scale, get_rock_detail_scale, PROPERTY_HINT_RANGE, "0.1,10,0.01")
	BIND_PROP(Variant::FLOAT, scree_blocks_distance, get_scree_blocks_distance, PROPERTY_HINT_RANGE, "0,500,0.1,or_greater,suffix:m")
	BIND_PROP(Variant::BOOL, wetness_enabled, is_wetness_enabled, PROPERTY_HINT_NONE, "")
	BIND_PROP(Variant::BOOL, salt_bloom, is_salt_bloom, PROPERTY_HINT_NONE, "")
	BIND_PROP(Variant::BOOL, snow_enabled, is_snow_enabled, PROPERTY_HINT_NONE, "")
	BIND_PROP(Variant::FLOAT, snow_max_slope, get_snow_max_slope, PROPERTY_HINT_RANGE, "0,90,0.1,degrees")
	BIND_PROP(Variant::BOOL, climate_bare_soil, is_climate_bare_soil, PROPERTY_HINT_NONE, "")
	BIND_PROP(Variant::COLOR, bare_soil_color, get_bare_soil_color, PROPERTY_HINT_NONE, "")
	BIND_PROP(Variant::COLOR, bare_alluvium_color, get_bare_alluvium_color, PROPERTY_HINT_NONE, "")
	BIND_PROP(Variant::COLOR, bare_cold_color, get_bare_cold_color, PROPERTY_HINT_NONE, "")
	BIND_PROP(Variant::COLOR, cured_cover_color, get_cured_cover_color, PROPERTY_HINT_NONE, "")
	BIND_PROP(Variant::COLOR, tundra_cover_color, get_tundra_cover_color, PROPERTY_HINT_NONE, "")
	BIND_PROP(Variant::BOOL, face_multiplanar, is_face_multiplanar, PROPERTY_HINT_NONE, "")
	BIND_PROP(Variant::BOOL, ground_deform_enabled, is_ground_deform_enabled, PROPERTY_HINT_NONE, "")
	BIND_PROP(Variant::BOOL, sky_occlusion_enabled, is_sky_occlusion_enabled, PROPERTY_HINT_NONE, "")
	BIND_PROP(Variant::FLOAT, sky_occlusion, get_sky_occlusion, PROPERTY_HINT_RANGE, "0,1,0.01")
	BIND_PROP(Variant::FLOAT, far_shadow_start, get_far_shadow_start, PROPERTY_HINT_RANGE, "0,5000,1,or_greater,suffix:m")
	BIND_PROP(Variant::BOOL, far_blend_enabled, is_far_blend_enabled, PROPERTY_HINT_NONE, "")
	BIND_PROP(Variant::FLOAT, far_start, get_far_start, PROPERTY_HINT_RANGE, "0,5000,1,or_greater,suffix:m")
	BIND_PROP(Variant::FLOAT, far_fade, get_far_fade, PROPERTY_HINT_RANGE, "1,2000,1,or_greater,suffix:m")
	BIND_PROP(Variant::BOOL, far_start_from_vegetation, is_far_start_from_vegetation, PROPERTY_HINT_NONE, "")
	BIND_PROP(Variant::BOOL, bounce_lod, is_bounce_lod, PROPERTY_HINT_NONE, "")
	BIND_PROP(Variant::BOOL, canopy_far_enabled, is_canopy_far_enabled, PROPERTY_HINT_NONE, "")
	BIND_PROP(Variant::BOOL, canopy_start_from_trees, is_canopy_start_from_trees, PROPERTY_HINT_NONE, "")
	BIND_PROP(Variant::FLOAT, canopy_start, get_canopy_start, PROPERTY_HINT_RANGE, "0,20000,1,or_greater,suffix:m")
	BIND_PROP(Variant::FLOAT, canopy_fade, get_canopy_fade, PROPERTY_HINT_RANGE, "1,5000,1,or_greater,suffix:m")
	BIND_PROP(Variant::FLOAT, canopy_shade, get_canopy_shade, PROPERTY_HINT_RANGE, "0,1,0.01")
	BIND_PROP(Variant::FLOAT, canopy_specular, get_canopy_specular, PROPERTY_HINT_RANGE, "0,1,0.01")
	BIND_PROP(Variant::BOOL, cliff_self_shadow, is_cliff_self_shadow, PROPERTY_HINT_NONE, "")
#undef BIND_PROP

	BIND_ENUM_CONSTANT(LAYER_ROCK);
	BIND_ENUM_CONSTANT(LAYER_SCREE);
	BIND_ENUM_CONSTANT(LAYER_SOIL);
	BIND_ENUM_CONSTANT(LAYER_ALLUVIUM);
	BIND_ENUM_CONSTANT(LAYER_SAND);
	BIND_ENUM_CONSTANT(LAYER_MAX);
	BIND_ENUM_CONSTANT(OVERLAY_ROCK_VARIANT);
	BIND_ENUM_CONSTANT(OVERLAY_CLIFF);
	BIND_ENUM_CONSTANT(OVERLAY_CURED);
	BIND_ENUM_CONSTANT(OVERLAY_BARE_SOIL);
	BIND_ENUM_CONSTANT(OVERLAY_BARE_ALLUVIUM);
	BIND_ENUM_CONSTANT(OVERLAY_BANK);
	BIND_ENUM_CONSTANT(OVERLAY_TRAIL);
	BIND_ENUM_CONSTANT(OVERLAY_BED);
	BIND_ENUM_CONSTANT(OVERLAY_BEACH);
	BIND_ENUM_CONSTANT(OVERLAY_MUD);
	BIND_ENUM_CONSTANT(OVERLAY_BURN);
	BIND_ENUM_CONSTANT(OVERLAY_BARE_COLD);
	BIND_ENUM_CONSTANT(OVERLAY_SNOW);
	BIND_ENUM_CONSTANT(OVERLAY_MAX);
	BIND_ENUM_CONSTANT(SURFACE_ASPHALT);
	BIND_ENUM_CONSTANT(SURFACE_PAVING);
	BIND_ENUM_CONSTANT(SURFACE_GRAVEL);
	BIND_ENUM_CONSTANT(SURFACE_CONCRETE);
	BIND_ENUM_CONSTANT(SURFACE_MAX);
	BIND_ENUM_CONSTANT(TARGET_NONE);
	BIND_ENUM_CONSTANT(TARGET_ROCK);
	BIND_ENUM_CONSTANT(TARGET_SCREE);
	BIND_ENUM_CONSTANT(TARGET_SOIL);
	BIND_ENUM_CONSTANT(TARGET_ALLUVIUM);
	BIND_ENUM_CONSTANT(TARGET_SAND);
	BIND_ENUM_CONSTANT(TARGET_ASPHALT);
	BIND_ENUM_CONSTANT(TARGET_PAVING);
	BIND_ENUM_CONSTANT(TARGET_GRAVEL);
	BIND_ENUM_CONSTANT(TARGET_CONCRETE);
	BIND_ENUM_CONSTANT(TARGET_MAX);

	// Every instance builds its own shader, which is not a default: without this the default-value cache would
	// hold the first instance's (and warn about an instantiated object as a default).
	ADD_PROPERTY_DEFAULT("shader", Variant());
}

// The shader is generated from this material's own properties, but a scene stores it like any ShaderMaterial's,
// so loading one saved by an older build sets stale GLSL that hides every later change to the generated code.
// On any shader that is not this material's own: take it when it holds the code these properties generate (a
// duplicate() copy, which shares its source's shader), else go back to the own shader with fresh parameters.
void TerrainMaterial3D::_keep_own_shader() {
	const Ref<Shader> current = get_shader();
	if (current == shader) {
		return;
	}
	const String code = get_shader_code();
	if (current.is_valid() && current->get_code() == code) {
		shader = current;
		return;
	}
	set_shader(shader);
	update_shader();
}

// The shader and its parameters are written from this material's own properties (and the generator it reads), so a
// saved scene keeps only those: the generated shader is about 6,300 lines, and the parameters hold the generator's
// maps. Both are made again on load.
void TerrainMaterial3D::_get_property_list(List<PropertyInfo> *p_list) const {
	for (PropertyInfo &pi : *p_list) {
		if (pi.name == "shader" || pi.name.begins_with("shader_parameter/")) {
			pi.usage &= ~PROPERTY_USAGE_STORAGE;
		}
	}
}

TerrainMaterial3D::TerrainMaterial3D() {
	shader.instantiate();
	set_shader(shader);
	update_shader();
	connect_changed(callable_mp(this, &TerrainMaterial3D::_keep_own_shader), CONNECT_DEFERRED);
}

TerrainMaterial3D::~TerrainMaterial3D() {
	if (ground_color_registered) {
		WorldContracts::unregister_ground_color(this);
	}
}
