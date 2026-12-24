/**************************************************************************/
/*  plant_impostor.cpp                                                    */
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


// Octahedral impostors (Brucks, "Octahedral Impostors", 2018; docs/ideas/vegetation-lod-streaming.md):
// a plant baked from a grid of directions over the upper hemisphere into an atlas, drawn far away
// as one quad that blends the three nearest views. Raster only: VegetationField3D gives the path
// tracer the real mesh, which keeps depth and shadows.

#include "plant_generator.h"
#include "plant_species.h"
#include "grass_field_3d.h"

#include "modules/terrain_deform/scan_texture_bc7.h"
#include "modules/weather/weather_map_3d.h"

#include "core/object/worker_thread_pool.h"
#include "core/templates/sort_array.h"
#include "core/os/mutex.h"
#include "core/os/os.h"
#include "scene/resources/multimesh.h"
#include "servers/rendering/rendering_device.h"
#include "servers/rendering/rendering_server.h"

#include <ommlod.h>

namespace {

// Hemi-octahedral map (Brucks): a direction with y >= 0 to [-1, 1]^2 and back.
Vector2 hemi_encode(Vector3 p_d) {
	p_d.y = MAX(p_d.y, 0.0f);
	const float s = Math::abs(p_d.x) + p_d.y + Math::abs(p_d.z);
	const Vector2 p(p_d.x / s, p_d.z / s);
	return Vector2(p.x + p.y, p.x - p.y);
}

Vector3 hemi_decode(const Vector2 &p_g) {
	const Vector2 p((p_g.x + p_g.y) * 0.5f, (p_g.x - p_g.y) * 0.5f);
	return Vector3(p.x, 1.0f - Math::abs(p.x) - Math::abs(p.y), p.y).normalized();
}

// The frame's right and up axes; the shader builds the same ones.
void frame_basis(const Vector3 &p_d, Vector3 &r_right, Vector3 &r_up) {
	r_right = Math::abs(p_d.y) > 0.999f ? Vector3(1, 0, 0) : Vector3(0, 1, 0).cross(p_d).normalized();
	r_up = p_d.cross(r_right);
}

// Full octahedral normal encoding to [0, 1]^2 (Cigolle et al., "A Survey of Efficient
// Representations for Independent Unit Vectors", JCGT 2014).
Vector2 oct_encode(const Vector3 &p_n) {
	const float s = Math::abs(p_n.x) + Math::abs(p_n.y) + Math::abs(p_n.z);
	Vector2 p(p_n.x / s, p_n.y / s);
	if (p_n.z < 0.0f) {
		p = Vector2((1.0f - Math::abs(p.y)) * (p.x >= 0.0f ? 1.0f : -1.0f), (1.0f - Math::abs(p.x)) * (p.y >= 0.0f ? 1.0f : -1.0f));
	}
	return p * 0.5f + Vector2(0.5f, 0.5f);
}

Vector3 oct_decode(const Vector2 &p_e) {
	const Vector2 e = p_e * 2.0f - Vector2(1, 1);
	Vector3 n(e.x, e.y, 1.0f - Math::abs(e.x) - Math::abs(e.y));
	const float t = MAX(-n.z, 0.0f);
	n.x += n.x >= 0.0f ? -t : t;
	n.y += n.y >= 0.0f ? -t : t;
	return n.normalized();
}

float srgb_to_linear(float p_c) {
	return p_c <= 0.04045f ? p_c / 12.92f : Math::pow((p_c + 0.055f) / 1.055f, 2.4f);
}

float linear_to_srgb(float p_c) {
	p_c = CLAMP(p_c, 0.0f, 1.0f);
	return p_c <= 0.0031308f ? p_c * 12.92f : 1.055f * Math::pow(p_c, 1.0f / 2.4f) - 0.055f;
}

Vector3 to_linear(const Color &p_c) {
	return Vector3(srgb_to_linear(p_c.r), srgb_to_linear(p_c.g), srgb_to_linear(p_c.b));
}

// A uniform as the material draws it: its own value, else its shader's default (get_shader_parameter() is nil for a
// uniform the material never set, though the shader draws it at its declared default).
Variant param_value(const Ref<ShaderMaterial> &p_mat, const StringName &p_name) {
	if (p_mat.is_null()) {
		return Variant();
	}
	const Variant v = p_mat->get_shader_parameter(p_name);
	if (v.get_type() != Variant::NIL || p_mat->get_shader().is_null()) {
		return v;
	}
	return RS::get_singleton()->shader_get_parameter_default(p_mat->get_shader()->get_rid(), p_name);
}

float param_float(const Ref<ShaderMaterial> &p_mat, const StringName &p_name, float p_default) {
	const Variant v = param_value(p_mat, p_name);
	return v.get_type() == Variant::FLOAT || v.get_type() == Variant::INT ? float(v) : p_default;
}

Color param_color(const Ref<ShaderMaterial> &p_mat, const StringName &p_name, const Color &p_default) {
	const Variant v = param_value(p_mat, p_name);
	if (v.get_type() == Variant::COLOR) {
		return v;
	}
	if (v.get_type() == Variant::VECTOR3) {
		const Vector3 c = v;
		return Color(c.x, c.y, c.z);
	}
	return p_default;
}

// Whether the material's shader declares a uniform (set on the material or left at its default).
bool shader_declares(const Ref<ShaderMaterial> &p_mat, const String &p_name) {
	if (p_mat.is_null() || p_mat->get_shader().is_null()) {
		return false;
	}
	List<PropertyInfo> uniforms;
	p_mat->get_shader()->get_shader_uniform_list(&uniforms);
	for (const PropertyInfo &pi : uniforms) {
		if (pi.name == p_name) {
			return true;
		}
	}
	return false;
}

Ref<Image> param_image(const Ref<ShaderMaterial> &p_mat, const StringName &p_name) {
	if (p_mat.is_null()) {
		return Ref<Image>();
	}
	Ref<Texture2D> tex = p_mat->get_shader_parameter(p_name);
	if (tex.is_null()) {
		return Ref<Image>();
	}
	Ref<Image> img = tex->get_image();
	if (img.is_null() || img->is_empty()) {
		return Ref<Image>();
	}
	img = img->duplicate();
	if (img->is_compressed()) {
		img->decompress();
	}
	img->clear_mipmaps();
	img->convert(Image::FORMAT_RGBA8);
	return img;
}

Color sample_bilinear(const Ref<Image> &p_img, Vector2 p_uv) {
	const int w = p_img->get_width();
	const int h = p_img->get_height();
	const float x = (p_uv.x - Math::floor(p_uv.x)) * w - 0.5f;
	const float y = (p_uv.y - Math::floor(p_uv.y)) * h - 0.5f;
	const int x0 = int(Math::floor(x));
	const int y0 = int(Math::floor(y));
	const float fx = x - x0;
	const float fy = y - y0;
	auto px = [&](int p_x, int p_y) {
		return p_img->get_pixel(CLAMP(p_x, 0, w - 1), CLAMP(p_y, 0, h - 1));
	};
	return px(x0, y0).lerp(px(x0 + 1, y0), fx).lerp(px(x0, y0 + 1).lerp(px(x0 + 1, y0 + 1), fx), fy);
}

// CUSTOM0's first channel per vertex, whatever its format (empty when the surface has none).
PackedFloat32Array custom0_red(const Ref<Mesh> &p_mesh, int p_surface, const Array &p_arrays) {
	PackedFloat32Array out;
	const Ref<ArrayMesh> am = p_mesh;
	if (am.is_null() || !(am->surface_get_format(p_surface) & Mesh::ARRAY_FORMAT_CUSTOM0)) {
		return out;
	}
	const int fmt = int((am->surface_get_format(p_surface) >> Mesh::ARRAY_FORMAT_CUSTOM0_SHIFT) & Mesh::ARRAY_FORMAT_CUSTOM_MASK);
	const int n = PackedVector3Array(p_arrays[Mesh::ARRAY_VERTEX]).size();
	const Variant c = p_arrays[Mesh::ARRAY_CUSTOM0];
	if (c.get_type() == Variant::PACKED_FLOAT32_ARRAY) {
		const PackedFloat32Array f = c;
		const int stride = fmt == Mesh::ARRAY_CUSTOM_R_FLOAT ? 1 : (fmt == Mesh::ARRAY_CUSTOM_RG_FLOAT ? 2 : (fmt == Mesh::ARRAY_CUSTOM_RGB_FLOAT ? 3 : 4));
		if (f.size() >= n * stride) {
			out.resize(n);
			for (int k = 0; k < n; k++) {
				out.write[k] = f[k * stride];
			}
		}
	} else if (c.get_type() == Variant::PACKED_BYTE_ARRAY) {
		const PackedByteArray b = c;
		if (fmt == Mesh::ARRAY_CUSTOM_RGBA8_UNORM && b.size() >= n * 4) {
			out.resize(n);
			for (int k = 0; k < n; k++) {
				out.write[k] = b[k * 4] / 255.0f;
			}
		} else if (fmt == Mesh::ARRAY_CUSTOM_RGBA8_SNORM && b.size() >= n * 4) {
			out.resize(n);
			for (int k = 0; k < n; k++) {
				out.write[k] = MAX(int8_t(b[k * 4]) / 127.0f, -1.0f);
			}
		} else if ((fmt == Mesh::ARRAY_CUSTOM_RG_HALF || fmt == Mesh::ARRAY_CUSTOM_RGBA_HALF) && b.size() >= n * (fmt == Mesh::ARRAY_CUSTOM_RG_HALF ? 4 : 8)) {
			const int stride = fmt == Mesh::ARRAY_CUSTOM_RG_HALF ? 4 : 8;
			out.resize(n);
			for (int k = 0; k < n; k++) {
				out.write[k] = Math::half_to_float(uint16_t(b[k * stride]) | (uint16_t(b[k * stride + 1]) << 8));
			}
		}
	}
	return out;
}

// Where a part stands in its plant (ArrayMesh.parts): one MultiMesh record.
struct BakeRecord {
	Transform3D transform;
	Vector3 lean; // The way a tree's shoot leans its leaves' normals out, or zero.
	float occlusion = 0.0f; // Its crown's shade of the sky.
};

struct BakeSurface {
	PackedVector3Array verts;
	PackedVector3Array normals;
	PackedColorArray colors;
	PackedVector2Array uvs;
	PackedInt32Array indices;
	PackedFloat32Array occlusion; // Per vertex: the share of sky the crown hides there (TreeGenerator's crown occlusion), or empty.
	Vector3 base; // Linear.
	Vector3 back; // Linear back light colour, when there is no back light texture.
	Vector3 dead; // Linear.
	Ref<Image> albedo;
	Ref<Image> backlight;
	Ref<Image> ao; // A BaseMaterial3D's ambient occlusion (a tree's far hull reads its crown's shade of the sky through one).
	int ao_channel = 0;
	// An alpha-scissor cut-out (BaseMaterial3D's, or a shader converted from one): samples whose albedo alpha is
	// under it are not leaf. -1: no cut (the plant shader's cards are their outline).
	float cut = -1.0f;
	bool hashed = false; // alpha hash: the cut is a per-sample dither (so coverage is the alpha on average)
	float base_alpha = 1.0f;
	bool tinted = true; // the vertex colour, and with it a MultiMesh's instance colour, tints the albedo
	bool wear = true; // the plant shader's wear in vertex alpha (yellow, then brown); not BaseMaterial3D's
	Vector2 uv_scale = Vector2(1, 1);
	Vector2 uv_offset;
	Vector3 under = Vector3(1, 1, 1); // Its leaf_under: a measured lower face's albedo over the upper's (then no leaf_underside).
	float underside = 0.0f; // The tree leaf shader's leaf_underside: a leaf's back is paler (the BACK of the card).
	float tint = 0.0f; // The tree leaf shader's crown_tint_variation: how much of each tree's hashed crown tone this surface takes.
	bool leaf = false; // The tree leaf shader's surface: what the seasons colour and drop (the rest is wood).
	float specular = 0.5f;
	float occlusion_on = 0.0f; // The tree leaf shader's crown_occlusion_on.
	Vector<BakeRecord> records; // A part's surface: once at each (for_each_posed()). Empty: as it is.
	int first_index = 0; // Of the record's triangles, counted on through all of them.
};

// Each surface as it stands in the plant: a part's once at every record, posed in a copy of its own. Laid out as one mesh
// (PlantGenerator::flatten_parts()) a 35 m spruce is twelve million triangles, several gigabytes while it is baked.
template <typename F>
void for_each_posed(const LocalVector<BakeSurface> &p_surfaces, F p_function) {
	for (const BakeSurface &s : p_surfaces) {
		if (s.records.is_empty()) {
			p_function(s);
			continue;
		}
		BakeSurface posed = s;
		posed.records.clear();
		const int count = s.verts.size();
		posed.normals.resize(count);
		const Vector3 *v = s.verts.ptr();
		const Vector3 *n = s.normals.size() == count ? s.normals.ptr() : nullptr;
		Vector3 *pv = posed.verts.ptrw();
		Vector3 *pn = posed.normals.ptrw();
		float *po = posed.occlusion.size() ? posed.occlusion.ptrw() : nullptr;
		for (const BakeRecord &record : s.records) {
			const bool leans = record.lean.length_squared() > 0.25f;
			const Vector3 out = leans ? record.lean.normalized() : Vector3();
			for (int i = 0; i < count; i++) {
				pv[i] = record.transform.xform(v[i]);
				Vector3 local = n ? n[i] : Vector3(0, 1, 0);
				if (leans) {
					local = local.lerp(local.dot(out) < 0.0f ? -out : out, 0.55f);
				}
				pn[i] = n ? record.transform.basis.xform(local).normalized() : local;
				if (po) {
					po[i] = record.occlusion;
				}
			}
			p_function(posed);
			posed.first_index += s.indices.size();
		}
	}
}

// The ray planes' and cards' back light (light through over the albedo) as their texture holds it: over this. A thin leaf
// passes more red than its upper face reflects (aspen 2.4 times), and the crown's shade can raise it further.
constexpr float RAY_BACK_MAX = 4.0f;

// One shaded point of the plant, as the plant shader colours it (no lighting).
struct BakeSample {
	Vector3 albedo; // Linear.
	Vector3 normal; // Object space, towards the viewer.
	Vector3 back; // Light through over the albedo, as the material's BACKLIGHT.
	float visibility = 1.0f; // Sky visibility (1 - crown occlusion): the material's AO.
	float tint = 0.0f; // The share of the per-tree crown tone (BakeSurface::tint).
	float depth = -1e30f; // Towards the viewer, from the centre.
	bool leaf = false; // A leaf's (BakeSurface::leaf).
	bool wood = false; // Wood stands here, whether or not a leaf hides it.
};

// A sample's dither in triangle p_t: the pixel's noise turned by the golden ratio per triangle, so that cards lying over
// each other are cut independently, as the hash cuts them when drawn. With one value a pixel, the leaves behind showed
// through only where the front card's alpha was the lower one, and a crown of many layers lost a tenth of its cover.
float layer_dither(float p_noise, int p_t) {
	const float x = (p_noise - Math::floor(p_noise)) + float((p_t / 3) & 1023) * 0.61803399f;
	return x - Math::floor(x);
}

// False where the surface is cut out (no leaf there).
bool shade(const BakeSurface &p_s, const Vector3 &p_bary, int p_i0, int p_i1, int p_i2, const Vector3 &p_view, float p_dither, BakeSample &r_out) {
	Color col(1, 1, 1, 1);
	if (p_s.colors.size()) {
		col = p_s.colors[p_i0] * p_bary.x + p_s.colors[p_i1] * p_bary.y + p_s.colors[p_i2] * p_bary.z;
	}
	Vector3 albedo = p_s.base * Vector3(col.r, col.g, col.b);
	Vector3 back = p_s.back;
	float alpha = p_s.base_alpha;
	if (p_s.uvs.size() && (p_s.albedo.is_valid() || p_s.backlight.is_valid() || p_s.ao.is_valid())) {
		const Vector2 uv = (p_s.uvs[p_i0] * p_bary.x + p_s.uvs[p_i1] * p_bary.y + p_s.uvs[p_i2] * p_bary.z) * p_s.uv_scale + p_s.uv_offset;
		if (p_s.albedo.is_valid()) {
			const Color t = sample_bilinear(p_s.albedo, uv);
			albedo *= to_linear(t);
			alpha *= t.a;
		}
		if (p_s.backlight.is_valid()) {
			const Color b = sample_bilinear(p_s.backlight, uv);
			back = Vector3(b.r, b.g, b.b);
		}
		if (p_s.ao.is_valid()) {
			r_out.visibility = CLAMP(sample_bilinear(p_s.ao, uv)[p_s.ao_channel], 0.0f, 1.0f);
		}
	}
	// Wear, as the plant shader: yellow, then brown.
	const float dead = p_s.wear ? 1.0f - col.a : 0.0f;
	if ((p_s.cut >= 0.0f && alpha < p_s.cut) || (p_s.hashed && alpha <= p_dither)) {
		return false;
	}
	if (dead > 0.0f) {
		const float luma = albedo.dot(Vector3(0.2126f, 0.7152f, 0.0722f));
		const Vector3 yellow = Vector3(0.30f, 0.20f, 0.025f) * CLAMP(luma * 8.0f, 0.6f, 1.4f);
		const Vector3 brown = p_s.dead * CLAMP(luma * 6.0f, 0.55f, 1.5f);
		const float t = Math::smoothstep(0.35f, 0.85f, dead);
		albedo = albedo.lerp(yellow.lerp(brown, t), Math::smoothstep(0.0f, 0.5f, dead));
		back *= 1.0f - 0.7f * dead;
	}
	Vector3 n = p_s.normals.size() ? (p_s.normals[p_i0] * p_bary.x + p_s.normals[p_i1] * p_bary.y + p_s.normals[p_i2] * p_bary.z) : Vector3();
	if (n.length_squared() < 1e-12f) {
		const Vector3 a = p_s.verts[p_i0];
		n = (p_s.verts[p_i1] - a).cross(p_s.verts[p_i2] - a);
	}
	n.normalize();
	if (n.dot(p_view) < 0.0f) {
		n = -n; // Two sided, as the plant shader draws it.
		albedo *= p_s.under;
		back /= p_s.under; // Light through is the leaf's, whatever face is seen.
		if (p_s.underside > 0.0f) {
			// The tree leaf shader's !FRONT_FACING: a leaf's underside is paler and greyer.
			const float l = albedo.dot(Vector3(0.299f, 0.587f, 0.114f));
			albedo = albedo.lerp(Vector3(0.93f, 1.04f, 0.9f) * l * 1.2f, p_s.underside);
		}
	}
	r_out.tint = p_s.tint;
	if (p_s.occlusion.size()) {
		r_out.visibility = 1.0f - CLAMP(p_s.occlusion[p_i0] * p_bary.x + p_s.occlusion[p_i1] * p_bary.y + p_s.occlusion[p_i2] * p_bary.z, 0.0f, 1.0f);
	}
	r_out.albedo = albedo;
	r_out.normal = n;
	r_out.back = back;
	return true;
}

// Each surface of p_mesh as the bake shades it: its arrays, and what its material (the plant shader, a BaseMaterial3D,
// or a shader converted from one) colours it with.
void gather_bake_surfaces(const Ref<Mesh> &p_mesh, LocalVector<BakeSurface> &r_surfaces) {
	for (int i = 0; i < p_mesh->get_surface_count(); i++) {
		const Array arrays = p_mesh->surface_get_arrays(i);
		BakeSurface s;
		s.verts = arrays[Mesh::ARRAY_VERTEX];
		s.normals = arrays[Mesh::ARRAY_NORMAL];
		s.colors = arrays[Mesh::ARRAY_COLOR];
		s.uvs = arrays[Mesh::ARRAY_TEX_UV];
		s.indices = arrays[Mesh::ARRAY_INDEX];
		if (s.verts.is_empty()) {
			continue;
		}
		if (s.indices.is_empty()) {
			s.indices.resize(s.verts.size());
			for (int k = 0; k < s.verts.size(); k++) {
				s.indices.write[k] = k;
			}
		}
		const Ref<Material> any_mat = p_mesh->surface_get_material(i);
		const Ref<ShaderMaterial> mat = any_mat;
		s.base = to_linear(param_color(mat, SNAME("base_color"), Color(1, 1, 1)));
		const Ref<BaseMaterial3D> std_mat = any_mat;
		if (std_mat.is_valid()) {
			// A standard material: its albedo colour and texture (vertex colours count only when it uses them).
			s.base = to_linear(std_mat->get_albedo());
			s.base_alpha = std_mat->get_albedo().a;
			s.wear = false;
			if (std_mat->get_feature(BaseMaterial3D::FEATURE_BACKLIGHT)) {
				s.back = to_linear(std_mat->get_backlight());
				const Ref<Texture2D> bt = std_mat->get_texture(BaseMaterial3D::TEXTURE_BACKLIGHT);
				if (bt.is_valid() && bt->get_image().is_valid()) {
					Ref<Image> bi = bt->get_image()->duplicate();
					if (bi->is_compressed()) {
						bi->decompress();
					}
					bi->clear_mipmaps();
					bi->convert(bi->get_format() >= Image::FORMAT_RF && bi->get_format() <= Image::FORMAT_RGBE9995 ? Image::FORMAT_RGBAF : Image::FORMAT_RGBA8);
					s.backlight = bi;
				}
			}
			const Ref<Texture2D> at = std_mat->get_feature(BaseMaterial3D::FEATURE_AMBIENT_OCCLUSION) && !std_mat->get_flag(BaseMaterial3D::FLAG_AO_ON_UV2) ? std_mat->get_texture(BaseMaterial3D::TEXTURE_AMBIENT_OCCLUSION) : Ref<Texture2D>();
			if (at.is_valid() && at->get_image().is_valid()) {
				Ref<Image> ai = at->get_image()->duplicate();
				if (ai->is_compressed()) {
					ai->decompress();
				}
				ai->clear_mipmaps();
				ai->convert(Image::FORMAT_RGBA8);
				s.ao = ai;
				s.ao_channel = std_mat->get_ao_texture_channel() == BaseMaterial3D::TEXTURE_CHANNEL_GRAYSCALE ? 0 : int(std_mat->get_ao_texture_channel());
			}
			s.uv_scale = Vector2(std_mat->get_uv1_scale().x, std_mat->get_uv1_scale().y);
			s.uv_offset = Vector2(std_mat->get_uv1_offset().x, std_mat->get_uv1_offset().y);
			if (std_mat->get_transparency() == BaseMaterial3D::TRANSPARENCY_ALPHA_SCISSOR) {
				s.cut = std_mat->get_alpha_scissor_threshold();
			} else if (std_mat->get_transparency() == BaseMaterial3D::TRANSPARENCY_ALPHA_HASH) {
				s.hashed = true; // a sample is leaf with the probability of its alpha, as the hash draws it
			}
			if (!std_mat->get_flag(BaseMaterial3D::FLAG_ALBEDO_FROM_VERTEX_COLOR)) {
				s.colors = PackedColorArray();
				s.tinted = false;
			}
			const Ref<Texture2D> tex = std_mat->get_texture(BaseMaterial3D::TEXTURE_ALBEDO);
			if (tex.is_valid()) {
				Ref<Image> img = tex->get_image();
				if (img.is_valid() && !img->is_empty()) {
					img = img->duplicate();
					if (img->is_compressed()) {
						img->decompress();
					}
					img->clear_mipmaps();
					img->convert(Image::FORMAT_RGBA8);
					s.albedo = img;
				}
			}
		}
		if (!shader_declares(mat, "base_color") && shader_declares(mat, "albedo") && shader_declares(mat, "texture_albedo")) {
			// A shader converted from a BaseMaterial3D (the trees' leaves and bark): its uniforms keep BaseMaterial3D's
			// names, and its code says whether vertex colours tint the albedo.
			// Uniforms the material never set are drawn at the shader's default.
			const Color a = param_color(mat, SNAME("albedo"), Color(1, 1, 1));
			s.base = to_linear(a);
			s.base_alpha = a.a;
			s.wear = false;
			s.albedo = param_image(mat, SNAME("texture_albedo"));
			const Variant us = param_value(mat, SNAME("uv1_scale"));
			const Variant uo = param_value(mat, SNAME("uv1_offset"));
			if (us.get_type() == Variant::VECTOR3) {
				s.uv_scale = Vector2(Vector3(us).x, Vector3(us).y);
			}
			if (uo.get_type() == Variant::VECTOR3) {
				s.uv_offset = Vector2(Vector3(uo).x, Vector3(uo).y);
			}
			const Variant cut = param_value(mat, SNAME("alpha_scissor_threshold"));
			if (cut.get_type() == Variant::FLOAT && mat->get_shader()->get_code().contains("ALPHA_SCISSOR_THRESHOLD")) {
				s.cut = cut;
			} else if (mat->get_shader()->get_code().contains("ALPHA_HASH_SCALE")) {
				s.hashed = true; // the trees' needle sprays: without it each spray's whole card counted as needles
			}
			if (!mat->get_shader()->get_code().contains("albedo_tex *= COLOR")) {
				s.colors = PackedColorArray();
				s.tinted = false;
			}
			const Variant bl = param_value(mat, SNAME("backlight"));
			if (bl.get_type() == Variant::COLOR) {
				s.back = to_linear(Color(bl));
			}
			s.backlight = param_image(mat, SNAME("texture_backlight"));
		} else if (std_mat.is_null()) {
			s.back = to_linear(param_color(mat, SNAME("backlight_color"), Color(0, 0, 0)));
		}
		s.dead = to_linear(param_color(mat, SNAME("dead_color"), Color(0.36f, 0.24f, 0.11f)));
		if (mat.is_valid() && mat->get_shader().is_valid()) {
			const String code = mat->get_shader()->get_code();
			// The tree leaf shader (TreeGenerator): crown occlusion in CUSTOM0.r is its AO (sky light only; the uniform says
			// so, never the shader's text, which changed once and left every impostor without its crown's shade), a leaf's
			// underside is paler, and each tree's crown takes a tone hashed from its position, which the impostor
			// shader hashes alike from the instance's (the bake keeps where it applies).
			const float occ_on = shader_declares(mat, "crown_occlusion_on") ? param_float(mat, SNAME("crown_occlusion_on"), 0.0f) : 0.0f;
			s.occlusion_on = occ_on;
			if (occ_on > 0.0f) {
				s.occlusion = custom0_red(p_mesh, i, arrays);
				for (float &o : s.occlusion) {
					o *= occ_on;
				}
			}
			s.leaf = shader_declares(mat, "leaf_underside");
			const Variant under = mat->get_shader_parameter(SNAME("leaf_under"));
			if (under.get_type() == Variant::VECTOR3) {
				s.under = Vector3(under).maxf(1e-3f);
			} else if (shader_declares(mat, "leaf_underside") && code.contains("!FRONT_FACING")) {
				s.underside = param_float(mat, SNAME("leaf_underside"), 0.0f);
			}
			if (shader_declares(mat, "crown_tint_variation") && code.contains("ALBEDO *= crown_tone")) {
				s.tint = CLAMP(param_float(mat, SNAME("crown_tint_variation"), 0.0f), 0.0f, 1.0f);
			}
		}
		if (!shader_declares(mat, "dead_color")) {
			s.wear = false; // not the plant shader (a rock's, a standard material): its vertex alpha is not wear
		}
		if (s.albedo.is_null()) {
			s.albedo = param_image(mat, SNAME("albedo_tex"));
		}
		if (s.backlight.is_null()) {
			s.backlight = param_image(mat, SNAME("backlight_tex"));
		}
		s.specular = std_mat.is_valid() ? float(std_mat->get_specular()) : param_float(mat, SNAME("specular"), 0.5f);
		r_surfaces.push_back(s);
	}
}

// What a four-number fit of a crown's light by the sun's direction misses, over the whole crown. Leaves seen with the sun
// behind the camera are the ones it reaches (the hot spot), and round to the far side the share falls ever slower: a curve
// in the cosine between camera and sun, where the fit is a line. Drawn by the line alone, a birch had 0.87 of its light with
// the sun behind the camera, 0.73 with the sun behind the tree, and 1.0 between. This is the mean of the baked over the
// fitted light as 1, c, c^2 and the sun's height squared, by least squares over every view and direction.
struct SunCurve {
	double m[4][5] = {};
	void add(double p_true, double p_fitted, double p_cos, double p_height, double p_weight) {
		const double b[4] = { p_fitted, p_fitted * p_cos, p_fitted * p_cos * p_cos, p_fitted * p_height * p_height };
		for (int i = 0; i < 4; i++) {
			for (int j = 0; j < 4; j++) {
				m[i][j] += p_weight * b[i] * b[j];
			}
			m[i][4] += p_weight * b[i] * p_true;
		}
	}
	Vector4 solve() const {
		double a[4][5];
		memcpy(a, m, sizeof(a));
		for (int i = 0; i < 4; i++) {
			a[i][i] *= 1.0 + 1e-6;
			if (a[i][i] < 1e-12) {
				return Vector4(1, 0, 0, 0);
			}
			for (int k = i + 1; k < 4; k++) {
				const double f = a[k][i] / a[i][i];
				for (int j = i; j < 5; j++) {
					a[k][j] -= f * a[i][j];
				}
			}
		}
		double x[4];
		for (int i = 3; i >= 0; i--) {
			x[i] = a[i][4];
			for (int j = i + 1; j < 4; j++) {
				x[i] -= a[i][j] * x[j];
			}
			x[i] /= a[i][i];
		}
		return Vector4(x[0], x[1], x[2], x[3]);
	}
};

// The surfaces of a tree's instanced shoots (ArrayMesh.parts), each with the records it stands at. False for parts the
// plant shader draws, whose records and pivots say more than where a part stands: flatten_parts() lays those out.
bool gather_part_surfaces(const Ref<ArrayMesh> &p_mesh, LocalVector<BakeSurface> &r_surfaces) {
	const TypedArray<MultiMesh> parts = p_mesh->get_parts();
	LocalVector<BakeSurface> found;
	for (int k = 0; k < parts.size(); k++) {
		const Ref<MultiMesh> mm = parts[k];
		const Ref<ArrayMesh> part = mm.is_valid() ? Ref<ArrayMesh>(mm->get_mesh()) : Ref<ArrayMesh>();
		if (part.is_null() || mm->get_transform_format() != MultiMesh::TRANSFORM_3D) {
			return false;
		}
		const PackedFloat32Array buffer = RS::get_singleton()->multimesh_get_buffer(mm->get_rid());
		const int stride = 12 + (mm->is_using_colors() ? 4 : 0) + (mm->is_using_custom_data() ? 4 : 0);
		const float *b = buffer.ptr();
		for (int i = 0; i < part->get_surface_count(); i++) {
			const Ref<ShaderMaterial> mat = part->surface_get_material(i);
			if ((part->surface_get_format(i) & Mesh::ARRAY_FORMAT_CUSTOM0) || (mat.is_valid() && mat->get_shader().is_valid() && int(mat->get_shader()->get_meta(SNAME("_plant_shader_key"), -1)) >= 0)) {
				return false;
			}
		}
		LocalVector<BakeSurface> surfaces;
		gather_bake_surfaces(part, surfaces);
		if (int(surfaces.size()) != part->get_surface_count()) {
			return false;
		}
		for (uint32_t i = 0; i < surfaces.size(); i++) {
			BakeSurface &s = surfaces[i];
			// A tree's shoots carry per record their crown's shade of the sky (w) and the way they lean (rgb).
			const bool shaded = mm->is_using_custom_data() && param_float(part->surface_get_material(i), SNAME("shoot_parts"), 0.0f) > 0.5f;
			s.records.resize(buffer.size() / stride);
			BakeRecord *records = s.records.ptrw();
			for (int n = 0; n < s.records.size(); n++) {
				const float *f = b + int64_t(n) * stride;
				records[n].transform = Transform3D(f[0], f[1], f[2], f[4], f[5], f[6], f[8], f[9], f[10], f[3], f[7], f[11]);
				if (shaded) {
					records[n].lean = Vector3(f[stride - 4], f[stride - 3], f[stride - 2]);
					records[n].occlusion = CLAMP(f[stride - 1], 0.0f, 1.0f) * s.occlusion_on;
				}
			}
			if (shaded && s.occlusion_on > 0.0f) {
				s.occlusion.resize(s.verts.size());
			}
			if (s.records.size()) {
				found.push_back(s);
			}
		}
	}
	for (const BakeSurface &s : found) {
		r_surfaces.push_back(s);
	}
	return true;
}

// Mips of the normal atlas for filtered light: each texel the coverage-weighted mean of its four children's mean
// normals (direction from r_normal.xy, length from r_shade.b), so a far view sees the leaves' spread of normals
// growing, as a pixel over many leaves does, instead of a mean of octahedral codes (Han et al., "Frequency Domain
// Normal Map Filtering", SIGGRAPH 2007: the mean normal's length is what a lobe of normals filters down to).
// Depth and back light average with the same weights.
void filter_normal_mips(const Ref<Image> &p_albedo, Ref<Image> &r_normal, Ref<Image> &r_shade) {
	const int levels = r_normal->get_mipmap_count() + 1;
	uint8_t *nd = r_normal->ptrw();
	uint8_t *sd = r_shade->ptrw();
	const uint8_t *ad = p_albedo->ptr();
	for (int l = 1; l < levels; l++) {
		int64_t po = 0, ps = 0, co = 0, cs = 0;
		int pw = 0, ph = 0, cw = 0, ch = 0;
		r_normal->get_mipmap_offset_size_and_dimensions(l - 1, po, ps, pw, ph);
		r_normal->get_mipmap_offset_size_and_dimensions(l, co, cs, cw, ch);
		for (int y = 0; y < ch; y++) {
			for (int x = 0; x < cw; x++) {
				Vector3 m;
				float w_sum = 0.0f;
				float depth = 0.0f;
				float back = 0.0f;
				for (int k = 0; k < 4; k++) {
					const int sx = MIN(x * 2 + (k & 1), pw - 1);
					const int sy = MIN(y * 2 + (k >> 1), ph - 1);
					const int64_t q = po + (int64_t(sy) * pw + sx) * 4;
					const float w = ad[q + 3] / 255.0f + 1e-3f; // the child's coverage (the albedo's mips share its layout)
					m += oct_decode(Vector2(nd[q], nd[q + 1]) / 255.0f) * (sd[q + 2] / 255.0f) * w;
					depth += nd[q + 2] * w;
					back += nd[q + 3] * w;
					w_sum += w;
				}
				m /= w_sum;
				const float len = MIN(m.length(), 1.0f);
				const Vector2 e = oct_encode(len > 1e-6f ? m / m.length() : Vector3(0, 0, 1));
				const int64_t o = co + (int64_t(y) * cw + x) * 4;
				nd[o] = uint8_t(Math::round(CLAMP(e.x, 0.0f, 1.0f) * 255.0f));
				nd[o + 1] = uint8_t(Math::round(CLAMP(e.y, 0.0f, 1.0f) * 255.0f));
				nd[o + 2] = uint8_t(Math::round(depth / w_sum));
				nd[o + 3] = uint8_t(Math::round(back / w_sum));
				sd[o + 2] = uint8_t(Math::round(len * 255.0f));
			}
		}
	}
}

// Mips of the albedo atlas and of the shade atlas's sky light and crown tone: each texel the coverage-weighted mean of
// its four children, the colour in linear light (premultiplied averaging: Porter and Duff 1984). A plain mean counts the
// empty texels round a plant as black, and a tree a few pixels tall, most of its frame empty, went near black.
void filter_colour_mips(Ref<Image> &r_albedo, Ref<Image> &r_shade) {
	const int levels = r_albedo->get_mipmap_count() + 1;
	float to_linear[256];
	for (int i = 0; i < 256; i++) {
		to_linear[i] = Color(i / 255.0f, 0, 0).srgb_to_linear().r;
	}
	uint8_t *ad = r_albedo->ptrw();
	uint8_t *sd = r_shade.is_valid() ? r_shade->ptrw() : nullptr;
	for (int l = 1; l < levels; l++) {
		int64_t po = 0, ps = 0, co = 0, cs = 0;
		int pw = 0, ph = 0, cw = 0, ch = 0;
		r_albedo->get_mipmap_offset_size_and_dimensions(l - 1, po, ps, pw, ph);
		r_albedo->get_mipmap_offset_size_and_dimensions(l, co, cs, cw, ch);
		for (int y = 0; y < ch; y++) {
			for (int x = 0; x < cw; x++) {
				float colour[3] = {};
				float shade[2] = {};
				float w_sum = 0.0f;
				for (int k = 0; k < 4; k++) {
					const int sx = MIN(x * 2 + (k & 1), pw - 1);
					const int sy = MIN(y * 2 + (k >> 1), ph - 1);
					const int64_t q = po + (int64_t(sy) * pw + sx) * 4;
					const float w = ad[q + 3] / 255.0f + 1e-3f;
					for (int c = 0; c < 3; c++) {
						colour[c] += to_linear[ad[q + c]] * w;
					}
					if (sd) {
						shade[0] += sd[q] * w;
						shade[1] += sd[q + 1] * w;
					}
					w_sum += w;
				}
				const int64_t o = co + (int64_t(y) * cw + x) * 4;
				for (int c = 0; c < 3; c++) {
					ad[o + c] = uint8_t(Math::round(CLAMP(linear_to_srgb(colour[c] / w_sum), 0.0f, 1.0f) * 255.0f));
				}
				if (sd) {
					sd[o] = uint8_t(Math::round(shade[0] / w_sum));
					sd[o + 1] = uint8_t(Math::round(shade[1] / w_sum));
				}
			}
		}
	}
}

// Mips of the sun atlas: its coefficients are linear, so each texel is the coverage-weighted mean of its four children.
void filter_sun_mips(const Ref<Image> &p_albedo, Ref<Image> &r_sun) {
	const uint8_t *ad = p_albedo->ptr();
	uint8_t *sd = r_sun->ptrw();
	for (int l = 1; l <= p_albedo->get_mipmap_count(); l++) {
		int64_t po = 0, ps = 0, co = 0, cs = 0;
		int pw = 0, ph = 0, cw = 0, ch = 0;
		p_albedo->get_mipmap_offset_size_and_dimensions(l - 1, po, ps, pw, ph);
		p_albedo->get_mipmap_offset_size_and_dimensions(l, co, cs, cw, ch);
		for (int y = 0; y < ch; y++) {
			for (int x = 0; x < cw; x++) {
				float sum[4] = {};
				float w_sum = 0.0f;
				for (int k = 0; k < 4; k++) {
					const int sx = MIN(x * 2 + (k & 1), pw - 1);
					const int sy = MIN(y * 2 + (k >> 1), ph - 1);
					const int64_t q = po + (int64_t(sy) * pw + sx) * 4;
					const float w = ad[q + 3] / 255.0f + 1e-3f;
					for (int c = 0; c < 4; c++) {
						sum[c] += sd[q + c] * w;
					}
					w_sum += w;
				}
				const int64_t o = co + (int64_t(y) * cw + x) * 4;
				for (int c = 0; c < 4; c++) {
					sd[o + c] = uint8_t(Math::round(sum[c] / w_sum));
				}
			}
		}
	}
}

// Rescales each mip's coverage so that as many texels pass the alpha test as at the top level
// (Castaño, "Computing Alpha Mipmaps", 2010): otherwise thin stems and leaves fade away with
// distance.
void keep_coverage(Ref<Image> &r_img, float p_threshold) {
	const int levels = r_img->get_mipmap_count() + 1;
	auto coverage = [&](int p_level, float p_scale) {
		int64_t ofs = 0;
		int64_t bytes = 0;
		int w = 0;
		int h = 0;
		r_img->get_mipmap_offset_size_and_dimensions(p_level, ofs, bytes, w, h);
		const uint8_t *d = r_img->ptr() + ofs;
		int pass = 0;
		for (int i = 0; i < w * h; i++) {
			pass += d[i * 4 + 3] / 255.0f * p_scale > p_threshold;
		}
		return float(pass) / float(MAX(w * h, 1));
	};
	const float want = coverage(0, 1.0f);
	Vector<uint8_t> data = r_img->get_data();
	for (int l = 1; l < levels; l++) {
		float lo = 0.0f;
		float hi = 4.0f;
		for (int it = 0; it < 12; it++) {
			const float mid = (lo + hi) * 0.5f;
			(coverage(l, mid) < want ? lo : hi) = mid;
		}
		const float scale = (lo + hi) * 0.5f;
		int64_t ofs = 0;
		int64_t bytes = 0;
		int w = 0;
		int h = 0;
		r_img->get_mipmap_offset_size_and_dimensions(l, ofs, bytes, w, h);
		uint8_t *d = data.ptrw() + ofs;
		for (int i = 0; i < w * h; i++) {
			d[i * 4 + 3] = uint8_t(CLAMP(Math::round(d[i * 4 + 3] * scale), 0.0f, 255.0f));
		}
	}
	r_img = Image::create_from_data(r_img->get_width(), r_img->get_height(), true, r_img->get_format(), data);
}

template <typename F>
void call_frame(void *p_userdata, uint32_t p_index) {
	(*static_cast<F *>(p_userdata))(p_index);
}

// The leaves' own light over the sky, for baking shade into proxies of a crown (add_ray_planes(), add_ray_cards()): 13
// directions over the sky weighted by their cosine to the zenith, and the plant's parts drawn into a depth map seen
// from each (a shadow map, as bakers take ambient occlusion), a leaf lit along one where nothing of the parts lies above.
struct CrownLight {
	static constexpr int DIRS = 13;
	// The texels of a direction's depth map, squared, fitted to the plant's outline: leaves and needles shade each other
	// within a few centimetres (8 mm texels on a 30 m spruce; 3 cm ones lit an aspen's cards a tenth too much).
	static constexpr int sm = 2048;
	int sm_w[DIRS];
	int sm_h[DIRS];
	float sm_texel[DIRS];
	float sm_bias[DIRS]; // lit within two texels of the top (the depth map's slope over a texel, a leaf's own card)
	Vector3 dirs[DIRS];
	float wts[DIRS];
	Vector3 sm_r[DIRS];
	Vector3 sm_u[DIRS];
	Vector3 centre;
	float sm_far[DIRS]; // Half the plant's depth along the direction: a map's 16 bits span it (0.5 mm on a 35 m tree).
	LocalVector<uint16_t> sm_depth; // level() of what the light meets first.
	// With p_through: level() of where the light ends, on the second leaf it meets or the first thing that lets nothing
	// through, and what a leaf passes on of it.
	LocalVector<uint16_t> sm_end;
	Vector3 passed;

	void build(const LocalVector<BakeSurface> &p_surfaces, const Vector3 &p_centre, const Vector3 &p_half, const StringName &p_task, bool p_through = false) {
		centre = p_centre;
		if (p_through) {
			p_through = false;
			for (const BakeSurface &s : p_surfaces) {
				p_through = p_through || s.back != Vector3() || s.backlight.is_valid();
			}
		}
		int nd = 0;
		dirs[nd] = Vector3(0, 1, 0);
		wts[nd++] = 0.12f;
		const float elev[3] = { 70.0f, 45.0f, 20.0f };
		const float ring_w[3] = { 0.26f, 0.34f, 0.28f };
		for (int r = 0; r < 3; r++) {
			const float e = Math::deg_to_rad(elev[r]);
			for (int k = 0; k < 4; k++) {
				const float az = Math::TAU * (float(k) + 0.5f * float(r & 1)) / 4.0f;
				dirs[nd] = Vector3(Math::cos(e) * Math::cos(az), Math::sin(e), Math::cos(e) * Math::sin(az));
				wts[nd++] = Math::sin(e) * ring_w[r] / 4.0f;
			}
		}
		float wsum = 0.0f;
		for (int d = 0; d < DIRS; d++) {
			wsum += wts[d];
		}
		for (int d = 0; d < DIRS; d++) {
			wts[d] /= wsum;
		}
		sm_depth.resize(DIRS * sm * sm);
		for (int d = 0; d < DIRS; d++) {
			sm_r[d] = Math::abs(dirs[d].y) > 0.999f ? Vector3(1, 0, 0) : Vector3(0, 1, 0).cross(dirs[d]).normalized();
			sm_u[d] = dirs[d].cross(sm_r[d]);
			// As many texels, spent on the box as seen along the direction: a spruce is ten times as high as wide.
			const float half_r = MAX(sm_r[d].abs().dot(p_half), 0.01f);
			const float half_u = MAX(sm_u[d].abs().dot(p_half), 0.01f);
			sm_texel[d] = 2.0f * Math::sqrt(half_r * half_u) / sm;
			do {
				sm_texel[d] *= 1.01f;
				sm_w[d] = int(Math::ceil(2.0f * half_r / sm_texel[d])) + 2;
				sm_h[d] = int(Math::ceil(2.0f * half_u / sm_texel[d])) + 2;
			} while (int64_t(sm_w[d]) * sm_h[d] > int64_t(sm) * sm);
			sm_bias[d] = 2.0f * sm_texel[d];
			sm_far[d] = dirs[d].abs().dot(p_half) + 0.01f;
		}
		sm_end.resize(p_through ? sm_depth.size() : 0);
		Vector3 passed_sum[DIRS];
		int64_t passed_count[DIRS] = {};
		auto draw_shadow = [&](uint32_t p_d) {
			uint16_t *depth = map(sm_depth, p_d);
			uint16_t *end = p_through ? map(sm_end, p_d) : nullptr;
			const int w = sm_w[p_d];
			const int h = sm_h[p_d];
			memset(depth, 0, sizeof(uint16_t) * w * h);
			if (end) {
				memset(end, 0, sizeof(uint16_t) * w * h);
			}
			for_each_posed(p_surfaces, [&](const BakeSurface &s) {
				for (int t = 0; t + 2 < s.indices.size(); t += 3) {
					const int i0 = s.indices[t];
					const int i1 = s.indices[t + 1];
					const int i2 = s.indices[t + 2];
					const Vector3 a = project(s.verts[i0], p_d);
					const Vector3 b = project(s.verts[i1], p_d);
					const Vector3 c = project(s.verts[i2], p_d);
					const float area = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
					if (Math::abs(area) < 1e-12f) {
						continue;
					}
					const int x0 = MAX(int(Math::floor(MIN(a.x, MIN(b.x, c.x)))), 0);
					const int x1 = MIN(int(Math::ceil(MAX(a.x, MAX(b.x, c.x)))), w - 1);
					const int y0 = MAX(int(Math::floor(MIN(a.y, MIN(b.y, c.y)))), 0);
					const int y1 = MIN(int(Math::ceil(MAX(a.y, MAX(b.y, c.y)))), h - 1);
					for (int y = y0; y <= y1; y++) {
						for (int x = x0; x <= x1; x++) {
							const float px = x + 0.5f;
							const float py = y + 0.5f;
							const float w0 = ((b.x - px) * (c.y - py) - (b.y - py) * (c.x - px)) / area;
							const float w1 = ((c.x - px) * (a.y - py) - (c.y - py) * (a.x - px)) / area;
							const float w2 = 1.0f - w0 - w1;
							if (w0 < 0.0f || w1 < 0.0f || w2 < 0.0f) {
								continue;
							}
							const uint16_t z = level(a.z * w0 + b.z * w1 + c.z * w2, p_d);
							uint16_t &out = depth[y * w + x];
							if (z <= (end ? end[y * w + x] : out)) {
								continue;
							}
							const float ign = 0.06711056f * px + 0.00583715f * py;
							const float ign2 = 52.9829189f * (ign - Math::floor(ign));
							BakeSample hit;
							if (!shade(s, Vector3(w0, w1, w2), i0, i1, i2, dirs[p_d], layer_dither(ign2, s.first_index + t), hit)) {
								continue;
							}
							if (end) {
								const Vector3 through = hit.albedo * hit.back;
								if (through == Vector3()) {
									end[y * w + x] = z;
								} else {
									end[y * w + x] = MIN(MAX(end[y * w + x], out), z);
									passed_sum[p_d] += through;
									passed_count[p_d]++;
								}
							}
							out = MAX(out, z);
						}
					}
				}
			});
		};
		WorkerThreadPool::GroupID group = WorkerThreadPool::get_singleton()->add_native_group_task(&call_frame<decltype(draw_shadow)>, &draw_shadow, DIRS, -1, true, p_task);
		WorkerThreadPool::get_singleton()->wait_for_group_task_completion(group);
		int64_t count = 0;
		passed = Vector3();
		for (int d = 0; d < DIRS; d++) {
			passed += passed_sum[d];
			count += passed_count[d];
		}
		passed = (passed / float(MAX(count, int64_t(1)))).clampf(0.0f, 1.0f);
	}
	// p_v: object space. x, y: depth map texels; z: along the direction (towards the light).
	Vector3 project(const Vector3 &p_v, int p_d) const {
		const Vector3 q = p_v - centre;
		return Vector3(q.dot(sm_r[p_d]) / sm_texel[p_d] + 0.5f * sm_w[p_d], q.dot(sm_u[p_d]) / sm_texel[p_d] + 0.5f * sm_h[p_d], q.dot(dirs[p_d]));
	}
	// A height along a direction (project()'s z) as a map holds it: 0 where nothing is.
	uint16_t level(float p_z, int p_d) const {
		return uint16_t(1.5f + CLAMP(p_z / sm_far[p_d] * 0.5f + 0.5f, 0.0f, 1.0f) * 65534.0f);
	}
	float height(uint16_t p_level, int p_d) const {
		return p_level ? ((p_level - 1) / 65534.0f * 2.0f - 1.0f) * sm_far[p_d] : -1e30f;
	}
	uint16_t *map(LocalVector<uint16_t> &r_maps, int p_d) const {
		return r_maps.ptr() + int64_t(p_d) * sm * sm;
	}
	// The highest of what is drawn into p_maps along a direction, over p_p (project()).
	float top(const LocalVector<uint16_t> &p_maps, const Vector3 &p_p, int p_d) const {
		const int x = CLAMP(int(p_p.x), 0, sm_w[p_d] - 1);
		const int y = CLAMP(int(p_p.y), 0, sm_h[p_d] - 1);
		return height(p_maps[int64_t(p_d) * sm * sm + int64_t(y) * sm_w[p_d] + x], p_d);
	}
	// p_q: from the centre.
	bool leaf_lit(const Vector3 &p_q, int p_d) const {
		const Vector3 p = project(p_q + centre, p_d);
		return p.z >= top(sm_depth, p, p_d) - sm_bias[p_d];
	}
	// The share of a direction's light that gets there: all of it, what one leaf passes on, or none. The path tracer's
	// shadow rays are filtered by each leaf they cross; the second one of a green crown leaves 1 to 2%, taken as none.
	// Without the first a birch, whose leaves pass a tenth of the light, had a sixth too little light through its leaves.
	// p_n: the leaf's normal. A map's texel holds the leaf's height at its middle, off by the leaf's slope over half a texel
	// (slope-scaled bias); two texels for every leaf lit needles that stand right behind others.
	Vector3 light_at(const Vector3 &p_q, const Vector3 &p_n, int p_d) const {
		const Vector3 p = project(p_q + centre, p_d);
		const float c = MAX(Math::abs(p_n.dot(dirs[p_d])), 0.1f);
		const float bias = sm_texel[p_d] * MIN(0.25f + 0.75f * Math::sqrt(MAX(1.0f - c * c, 0.0f)) / c, 4.0f);
		if (p.z >= top(sm_depth, p, p_d) - bias) {
			return Vector3(1, 1, 1);
		}
		return !sm_end.is_empty() && p.z >= top(sm_end, p, p_d) - bias ? passed : Vector3();
	}
	// A direction's weight on a side facing p_n: the sky's (its cosine to the zenith, wts) times Lambert's to the side.
	// Zero for a direction behind the side.
	float side_weight(int p_d, const Vector3 &p_n) const {
		return wts[p_d] * MAX(dirs[p_d].dot(p_n), 0.0f);
	}
	// A direction's weight in the light through a leaf seen on its side facing p_n, as the material's BACKLIGHT draws it:
	// whole from behind, and 1 - N.L of it from the front (raster's and the path tracer's formula alike).
	float through_weight(int p_d, const Vector3 &p_n) const {
		return wts[p_d] * (1.0f - MAX(dirs[p_d].dot(p_n), 0.0f));
	}
	// The sun's height as the fit counts it: a crown keeps its light until the sun stands high, then loses it fast.
	static constexpr float SUN_HIGH = 0.4f; // the directions' mean of y^4
	// How much of the sun leaves facing every way, seen from p_view, turn to it: the phase function of Lambert flakes
	// (Heitz et al. 2015), 1 with the sun behind the camera. Never quite 0, so what is fitted over it stays bounded.
	static float turned(float p_cos) {
		const float c = CLAMP(p_cos, -1.0f, 1.0f);
		const float angle = Math::acos(c);
		return (Math::sin(angle) + (float(Math::PI) - angle) * c) / float(Math::PI) + 0.03f;
	}
	// The directions' least-squares fit by 1, x, y^4 - SUN_HIGH, z: r_fit[c][d] weighs direction d's value in coefficient
	// c. With p_view, of the values over turned().
	void sun_fit(float (&r_fit)[4][DIRS], const Vector3 *p_view = nullptr) const {
		double m[4][4 + DIRS] = {};
		for (int d = 0; d < DIRS; d++) {
			const double w = p_view ? turned(dirs[d].dot(*p_view)) : 1.0f;
			const double y2 = dirs[d].y * dirs[d].y;
			const double b[4] = { w, w * dirs[d].x, w * (y2 * y2 - SUN_HIGH), w * dirs[d].z };
			for (int i = 0; i < 4; i++) {
				for (int j = 0; j < 4; j++) {
					m[i][j] += b[i] * b[j];
				}
				m[i][4 + d] = b[i];
			}
		}
		// Gauss-Jordan; the normal matrix is positive definite, so no pivoting.
		for (int i = 0; i < 4; i++) {
			const double inv = 1.0 / m[i][i];
			for (int j = 0; j < 4 + DIRS; j++) {
				m[i][j] *= inv;
			}
			for (int k = 0; k < 4; k++) {
				const double f = m[k][i];
				for (int j = 0; j < 4 + DIRS && k != i; j++) {
					m[k][j] -= f * m[i][j];
				}
			}
		}
		for (int c = 0; c < 4; c++) {
			for (int d = 0; d < DIRS; d++) {
				r_fit[c][d] = float(m[c][4 + d]);
			}
		}
	}
};

// How a crown glints: which way its leaves face, and their materials' gloss, each by its leaves' area.
struct LeafGloss {
	Vector2 facing = Vector2(0.5f, 0.5f); // the leaves' area seen from the side and from above, over their area
	float specular = 0.5f;
};

LeafGloss leaf_gloss(const LocalVector<BakeSurface> &p_surfaces) {
	double area = 0.0, side = 0.0, above = 0.0, specular = 0.0;
	for_each_posed(p_surfaces, [&](const BakeSurface &s) {
		for (int t = 0; t + 2 < s.indices.size(); t += 3) {
			const int i0 = s.indices[t];
			const int i1 = s.indices[t + 1];
			const int i2 = s.indices[t + 2];
			const Vector3 cross = (s.verts[i1] - s.verts[i0]).cross(s.verts[i2] - s.verts[i0]);
			const double a = cross.length();
			const Vector3 n = (s.normals.size() ? s.normals[i0] + s.normals[i1] + s.normals[i2] : cross).normalized();
			area += a;
			side += a * 0.5 * (Math::abs(n.x) + Math::abs(n.z));
			above += a * Math::abs(n.y);
			specular += a * s.specular;
		}
	});
	LeafGloss g;
	if (area > 0.0) {
		g.facing = Vector2(side / area, above / area);
		g.specular = specular / area;
	}
	return g;
}

} // namespace

bool PlantGenerator::can_make_impostor(const Ref<Mesh> &p_mesh) {
	if (p_mesh.is_null()) {
		return false;
	}
	for (int i = 0; i < p_mesh->get_surface_count(); i++) {
		const Ref<Material> m = p_mesh->surface_get_material(i);
		if (m.is_null() || Ref<BaseMaterial3D>(m).is_valid()) {
			continue;
		}
		const Ref<ShaderMaterial> sm = m;
		if (sm.is_null()) {
			return false;
		}
		const bool plant = shader_declares(sm, "base_color") && shader_declares(sm, "dead_color");
		const bool converted = !shader_declares(sm, "base_color") && shader_declares(sm, "albedo") && shader_declares(sm, "texture_albedo");
		if (!plant && !converted) {
			return false;
		}
	}
	return true;
}

Ref<ArrayMesh> PlantGenerator::make_impostor(const Ref<Mesh> &p_mesh, int p_frames, int p_frame_size) {
	return make_impostor_filtered(p_mesh, p_frames, p_frame_size, false);
}

Ref<ArrayMesh> PlantGenerator::make_impostor_filtered(const Ref<Mesh> &p_mesh, int p_frames, int p_frame_size, bool p_filtered_light, bool p_compressed, bool p_seasons) {
	ERR_FAIL_COND_V(p_mesh.is_null(), Ref<ArrayMesh>());
	LocalVector<BakeSurface> part_surfaces;
	bool parts_posed = false;
	if (Ref<ArrayMesh>(p_mesh).is_valid() && !Ref<ArrayMesh>(p_mesh)->get_parts().is_empty()) {
		// Instanced parts (ArrayMesh.parts): baked as the plant draws them, each part's leaves at every record.
		parts_posed = p_mesh->get_surface_count() > 0 && gather_part_surfaces(p_mesh, part_surfaces);
		const Ref<ArrayMesh> flat = parts_posed ? Ref<ArrayMesh>() : flatten_parts(p_mesh);
		if (flat.is_valid() && flat != p_mesh) {
			const Ref<ArrayMesh> impostor = make_impostor_filtered(flat, p_frames, p_frame_size, p_filtered_light, p_compressed, p_seasons);
			if (impostor.is_valid()) {
				// The plant itself, not the flat copy it was baked from: the impostor kept every leaf of that copy in
				// memory, drawn by no one but the path tracer, which draws the parts.
				impostor->set_meta(SNAME("impostor_of"), p_mesh);
			}
			return impostor;
		}
	}
	const int frames = CLAMP(p_frames, 2, 32);
	const int size = CLAMP(p_frame_size, 8, 512);
	constexpr int SS = 4; // Samples per texel side.
	const int hi = size * SS;

	LocalVector<BakeSurface> surfaces;
	gather_bake_surfaces(p_mesh, surfaces);
	for (const BakeSurface &s : part_surfaces) {
		surfaces.push_back(s);
	}
	ERR_FAIL_COND_V(surfaces.is_empty(), Ref<ArrayMesh>());
	// Coverage raised by half only for the plant shader, whose leaf cards grow with distance to keep their area; a
	// mesh drawn as it is (a tree's far mesh, a rock) keeps its true coverage, or its far crowns read fuller and darker,
	// and its cut is hashed (Wyman and McGuire 2017): a pixel stays with the chance of its coverage. At a 0.5 cut a
	// thin crown, a spruce a pixel or two wide, has no texel over it at any mip and the whole tree went.
	float coverage_boost = 1.0f;
	bool hashed_cut = true;
	for (int i = 0; i < p_mesh->get_surface_count(); i++) {
		const Ref<ShaderMaterial> sm = p_mesh->surface_get_material(i);
		if (shader_declares(sm, "base_color") && shader_declares(sm, "dead_color")) {
			coverage_boost = 2.0f; // the plant shader
			hashed_cut = false;
		}
	}

	AABB box = p_mesh->get_aabb();
	if (parts_posed) {
		Vector3 lo(1e30f, 1e30f, 1e30f);
		Vector3 hi_v = -lo;
		for_each_posed(surfaces, [&](const BakeSurface &s) {
			for (const Vector3 &v : s.verts) {
				lo = lo.min(v);
				hi_v = hi_v.max(v);
			}
		});
		box = AABB(lo, hi_v - lo);
	}
	const Vector3 centre = box.get_center();
	const float radius = MAX(box.size.length() * 0.5f, 0.01f);

	const int atlas = frames * size;
	Vector<uint8_t> albedo_data;
	Vector<uint8_t> normal_data;
	albedo_data.resize(atlas * atlas * 4);
	normal_data.resize(atlas * atlas * 4);
	memset(albedo_data.ptrw(), 0, albedo_data.size());
	memset(normal_data.ptrw(), 0, normal_data.size());
	// Sky visibility (the leaf shader's AO) and the share of the per-tree crown tone, for trees whose leaves carry them.
	bool has_shade = false;
	for (const BakeSurface &s : surfaces) {
		has_shade = has_shade || s.occlusion.size() || s.ao.is_valid() || s.tint > 0.0f;
	}
	// With filtered light, also the length of the texel's mean normal (1: one facing; near 0: leaves every way), so
	// the light is that of the leaves' spread of normals, not of their mean.
	has_shade = has_shade || p_filtered_light;
	// For a crown whose leaves turn and fall (VegetationField3D's far trees): the leaves' share of each texel's colour and
	// the cover its wood has alone, so that one picture is drawn in every season. The tone's share is the leaves' then.
	float leaf_tone = 0.0f;
	bool leaves = false;
	for (const BakeSurface &s : surfaces) {
		leaf_tone = s.leaf ? MAX(leaf_tone, s.tint) : leaf_tone;
		leaves = leaves || s.leaf;
	}
	const bool seasons = p_seasons && has_shade && leaves;
	Vector<uint8_t> shade_data;
	if (has_shade) {
		shade_data.resize(atlas * atlas * 4);
		memset(shade_data.ptrw(), 255, shade_data.size());
	}

	// The sun's own light in the crown: the share of a texel's visible leaves that no other leaf hides from the sun, for
	// every way the sun can stand (docs/ideas/impostors-hlod.md, "Sun in the crown"). A far tree's shadow map holds only
	// its impostor's one smooth surface, so without this every leaf on the sunny side stood in full sun. Only for
	// crowns: a solid's own form is in its normals.
	bool leafy = false;
	for (const BakeSurface &s : surfaces) {
		leafy = leafy || s.occlusion.size() || s.cut >= 0.0f || s.hashed || s.tint > 0.0f;
	}
	const bool has_sun = p_filtered_light && leafy;
	CrownLight crown;
	float lit_fit[4][CrownLight::DIRS] = {};
	// The leaves in the sun, and those weighed by their cosine to it (what a Lambert leaf reflects).
	Vector<uint8_t> sun_data[2];
	if (has_sun) {
		crown.build(surfaces, centre, box.size * 0.5f, SNAME("Bake plant impostor sun"), true);
		crown.sun_fit(lit_fit);
		for (Vector<uint8_t> &v : sun_data) {
			v.resize(atlas * atlas * 4);
			memset(v.ptrw(), 0, v.size());
		}
	}

	Vector<Color> rects; // Per frame: centre and half size in the frame's right and up axes.
	rects.resize(frames * frames);
	LocalVector<uint8_t> filled; // Texels with colour: covered, or bled into.
	filled.resize(atlas * atlas);
	memset(filled.ptr(), 0, filled.size());
	uint8_t *ad_ptr = albedo_data.ptrw();
	uint8_t *nd_ptr = normal_data.ptrw();
	uint8_t *sd_ptr = has_shade ? shade_data.ptrw() : nullptr;
	uint8_t *su_ptr[2] = { has_sun ? sun_data[0].ptrw() : nullptr, has_sun ? sun_data[1].ptrw() : nullptr };
	Color *rect_ptr = rects.ptrw();
	// The atlas holds how much light the leaves let through over what they reflect; its colour is one for the plant.
	const Vector3 LUMA(0.2126f, 0.7152f, 0.0722f);
	LocalVector<Vector3> frame_reflected, frame_through;
	frame_reflected.resize_initialized(frames * frames);
	frame_through.resize_initialized(frames * frames);
	LocalVector<Vector3> frame_wood; // Colour of the wood seen, and how much of it.
	LocalVector<float> frame_wood_w;
	frame_wood.resize_initialized(frames * frames);
	frame_wood_w.resize_initialized(frames * frames);
	struct FrameSun {
		double baked[2][CrownLight::DIRS] = {};
		double fitted[2][CrownLight::DIRS] = {};
	};
	LocalVector<FrameSun> frame_sun; // The light of each frame's leaves by direction, and as the shader reads it: SunCurve.
	frame_sun.resize(has_sun ? frames * frames : 0);
	// Each frame on its own worker: they write disjoint parts of the atlas.
	auto bake_frame = [&](uint32_t p_index) {
		const int fx = int(p_index) % frames;
		const int fy = int(p_index) / frames;
		LocalVector<BakeSample> samples;
		samples.resize(hi * hi);
		// Frame directions at the cells' centres, so the lowest ring looks a little down on the
		// plant rather than exactly edge-on (where flat leaves vanish).
		const Vector3 d = hemi_decode((Vector2(float(fx), float(fy)) + Vector2(0.5f, 0.5f)) / float(frames) * 2.0f - Vector2(1, 1));
		Vector3 right;
		Vector3 up;
		frame_basis(d, right, up);
		float facing_fit[4][CrownLight::DIRS] = {};
		if (has_sun) {
			crown.sun_fit(facing_fit, &d);
		}
		for (BakeSample &b : samples) {
			b = BakeSample();
		}
		// Orthographic, looking along -d; the frame fits the plant as seen from d (a texel of
		// margin), so a low wide plant fills its side views.
		Vector2 lo(1e30f, 1e30f);
		Vector2 hi_b(-1e30f, -1e30f);
		for_each_posed(surfaces, [&](const BakeSurface &s) {
			for (int k = 0; k < s.verts.size(); k++) {
				const Vector3 q = s.verts[k] - centre;
				const Vector2 e(q.dot(right), q.dot(up));
				lo = lo.min(e);
				hi_b = hi_b.max(e);
			}
		});
		Vector2 half = (hi_b - lo) * 0.5f;
		half = half.max(Vector2(radius, radius) * 0.02f) * (1.0f + 2.0f / size);
		const Vector2 mid = (hi_b + lo) * 0.5f;
		rect_ptr[fy * frames + fx] = Color(mid.x, mid.y, half.x, half.y);
		auto project = [&](const Vector3 &p_v) {
			const Vector3 q = p_v - centre;
			return Vector3(((q.dot(right) - mid.x) / half.x * 0.5f + 0.5f) * hi, (0.5f - (q.dot(up) - mid.y) / half.y * 0.5f) * hi, q.dot(d));
		};
		for_each_posed(surfaces, [&](const BakeSurface &s) {
			for (int t = 0; t + 2 < s.indices.size(); t += 3) {
				const int i0 = s.indices[t];
				const int i1 = s.indices[t + 1];
				const int i2 = s.indices[t + 2];
				const Vector3 a = project(s.verts[i0]);
				const Vector3 b = project(s.verts[i1]);
				const Vector3 c = project(s.verts[i2]);
				const float area = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
				if (Math::abs(area) < 1e-12f) {
					continue;
				}
				const int x0 = MAX(int(Math::floor(MIN(a.x, MIN(b.x, c.x)))), 0);
				const int x1 = MIN(int(Math::ceil(MAX(a.x, MAX(b.x, c.x)))), hi - 1);
				const int y0 = MAX(int(Math::floor(MIN(a.y, MIN(b.y, c.y)))), 0);
				const int y1 = MIN(int(Math::ceil(MAX(a.y, MAX(b.y, c.y)))), hi - 1);
				for (int y = y0; y <= y1; y++) {
					for (int x = x0; x <= x1; x++) {
						const float px = x + 0.5f;
						const float py = y + 0.5f;
						const float w0 = ((b.x - px) * (c.y - py) - (b.y - py) * (c.x - px)) / area;
						const float w1 = ((c.x - px) * (a.y - py) - (c.y - py) * (a.x - px)) / area;
						const float w2 = 1.0f - w0 - w1;
						if (w0 < 0.0f || w1 < 0.0f || w2 < 0.0f) {
							continue;
						}
						const float z = a.z * w0 + b.z * w1 + c.z * w2;
						BakeSample &out = samples[y * hi + x];
						out.wood = out.wood || !s.leaf;
						if (z <= out.depth) {
							continue;
						}
						BakeSample hit;
						// An ordered dither per sample (interleaved gradient noise, Jimenez 2014) for alpha-hashed cut-outs.
						const float ign = 0.06711056f * px + 0.00583715f * py;
						const float ign2 = 52.9829189f * (ign - Math::floor(ign));
						const float dither = layer_dither(ign2, s.first_index + t);
						if (!shade(s, Vector3(w0, w1, w2), i0, i1, i2, d, dither, hit)) {
							continue; // cut out: what lies behind shows through
						}
						hit.depth = z;
						hit.leaf = s.leaf;
						hit.wood = out.wood;
						out = hit;
					}
				}
			}
		});
		// Down to the frame's texels: coverage, and the mean of the covered samples.
		for (int y = 0; y < size; y++) {
			for (int x = 0; x < size; x++) {
				Vector3 alb;
				float alb_w = 0.0f;
				Vector3 n;
				Vector3 through; // Albedo times back light: what the leaves let through.
				float depth = 0.0f;
				float vis = 0.0f;
				float tint = 0.0f;
				float lit[2][CrownLight::DIRS] = {};
				float leaf_w = 0.0f;
				int wood = 0;
				int hits = 0;
				for (int sy = 0; sy < SS; sy++) {
					for (int sx = 0; sx < SS; sx++) {
						const BakeSample &b = samples[(y * SS + sy) * hi + x * SS + sx];
						if (b.depth > -1e29f) {
							Vector3 w(1, 1, 1);
							if (has_sun) {
								const float qr = ((x * SS + sx + 0.5f) / hi * 2.0f - 1.0f) * half.x + mid.x;
								const float qu = (1.0f - (y * SS + sy + 0.5f) / hi * 2.0f) * half.y + mid.y;
								const Vector3 q = right * qr + up * qu + d * b.depth;
								// The colour is that of the light leaving the texel: each sample weighed by the light it gets
								// (over the sky). A birch's white limbs stand in the shade of its leaves; a plain mean of colour
								// times a mean of light made its far crowns grey.
								w = Vector3(0.02f, 0.02f, 0.02f);
								for (int k = 0; k < CrownLight::DIRS; k++) {
									const Vector3 light = crown.light_at(q, b.normal, k);
									const float amount = light.dot(LUMA);
									w += light * crown.wts[k];
									lit[0][k] += amount;
									lit[1][k] += amount * MAX(b.normal.dot(crown.dirs[k]), 0.0f);
								}
							}
							alb += b.albedo * w;
							alb_w += w.dot(LUMA);
							n += b.normal;
							through += b.albedo * b.back * w;
							depth += b.depth;
							vis += b.visibility;
							tint += b.tint * w.dot(LUMA);
							if (b.leaf) {
								leaf_w += w.dot(LUMA);
							} else {
								frame_wood[p_index] += b.albedo * w;
								frame_wood_w[p_index] += w.dot(LUMA);
							}
							wood += b.wood ? 1 : 0;
							hits++;
						}
					}
				}
				const int64_t o = (int64_t(fy * size + y) * atlas + fx * size + x) * 4;
				if (hits == 0) {
					if (seasons) {
						sd_ptr[o + 3] = 0;
					}
					continue;
				}
				filled[o / 4] = 1;
				const float back_r = CLAMP(through.dot(LUMA) / MAX(alb.dot(LUMA), 1e-6f), 0.0f, p_filtered_light ? 1e6f : 2.0f);
				// As the shader draws it, colour times amount: white bark, which lets nothing through, has no say in the
				// colour of what the leaves let through.
				frame_reflected[p_index] += alb * back_r;
				frame_through[p_index] += through;
				alb = (alb / alb_w).minf(1.0f); // The light may be greener than white: leaves filter it.
				const float spread = MIN(n.length() / float(hits), 1.0f);
				n = n.length_squared() > 1e-12f ? n.normalized() : d;
				const Vector2 on = oct_encode(n);
				uint8_t *ad = ad_ptr + o;
				ad[0] = uint8_t(Math::round(linear_to_srgb(alb.x) * 255.0f));
				ad[1] = uint8_t(Math::round(linear_to_srgb(alb.y) * 255.0f));
				ad[2] = uint8_t(Math::round(linear_to_srgb(alb.z) * 255.0f));
				// Coverage raised by half (plant shader only, see coverage_boost): a leaf narrower than a texel still
				// passes the alpha test, as the mesh's leaf cards grow with distance to keep their area.
				ad[3] = uint8_t(Math::round(MIN(float(hits) / float(SS * SS) * coverage_boost, 1.0f) * 255.0f));
				uint8_t *nd = nd_ptr + o;
				nd[0] = uint8_t(Math::round(CLAMP(on.x, 0.0f, 1.0f) * 255.0f));
				nd[1] = uint8_t(Math::round(CLAMP(on.y, 0.0f, 1.0f) * 255.0f));
				nd[2] = uint8_t(Math::round(CLAMP(depth / float(hits) / radius * 0.5f + 0.5f, 0.0f, 1.0f) * 255.0f));
				// The light let through itself, which means over texels and views keep; its ratio to the albedo they do not
				// (white bark beside leaves that let through ten times what they reflect).
				nd[3] = uint8_t(Math::round(CLAMP(back_r * alb.dot(LUMA), 0.0f, 1.0f) * 255.0f));
				if (sd_ptr) {
					sd_ptr[o] = uint8_t(Math::round(CLAMP(vis / float(hits), 0.0f, 1.0f) * 255.0f));
					sd_ptr[o + 1] = uint8_t(Math::round(CLAMP((seasons ? leaf_w : tint) / alb_w, 0.0f, 1.0f) * 255.0f));
					sd_ptr[o + 2] = uint8_t(Math::round((p_filtered_light ? spread : 1.0f) * 255.0f));
					if (seasons) {
						sd_ptr[o + 3] = uint8_t(Math::round(float(wood) / float(SS * SS) * 255.0f));
					}
				}
				for (int c = 0; c < 8 && has_sun; c++) {
					float v = 0.0f;
					for (int k = 0; k < CrownLight::DIRS; k++) {
						v += (c < 4 ? lit_fit : facing_fit)[c & 3][k] * lit[c >> 2][k] / float(hits);
					}
					su_ptr[c >> 2][o + (c & 3)] = uint8_t(Math::round(CLAMP((c & 3) == 0 ? v : v * 0.25f + 0.5f, 0.0f, 1.0f) * 255.0f));
				}
				for (int k = 0; k < CrownLight::DIRS && has_sun; k++) {
					const Vector3 &l = crown.dirs[k];
					const float high = l.y * l.y * l.y * l.y - CrownLight::SUN_HIGH;
					for (int i = 0; i < 2; i++) {
						const uint8_t *u = su_ptr[i] + o;
						float v = u[0] / 255.0f + (u[1] / 255.0f * 4.0f - 2.0f) * l.x + (u[2] / 255.0f * 4.0f - 2.0f) * high + (u[3] / 255.0f * 4.0f - 2.0f) * l.z;
						v *= i ? CrownLight::turned(l.dot(d)) : 1.0f;
						frame_sun[p_index].fitted[i][k] += CLAMP(v, 0.0f, 1.0f) * hits;
						frame_sun[p_index].baked[i][k] += lit[i][k];
					}
				}
			}
		}
		// Bleed colour, normal and depth into the empty texels around the plant, inside the
		// frame, so filtering and mips do not pull in black.
		LocalVector<uint8_t> was;
		was.resize(size * size);
		for (int pass = 0; pass < 8; pass++) {
			for (int y = 0; y < size; y++) {
				for (int x = 0; x < size; x++) {
					was[y * size + x] = filled[int64_t(fy * size + y) * atlas + fx * size + x];
				}
			}
			for (int y = 0; y < size; y++) {
				for (int x = 0; x < size; x++) {
					const int64_t t = int64_t(fy * size + y) * atlas + fx * size + x;
					if (was[y * size + x]) {
						continue;
					}
					int sum[18] = {};
					int count = 0;
					for (int k = 0; k < 4; k++) {
						const int nx = x + (k == 0 ? -1 : (k == 1 ? 1 : 0));
						const int ny = y + (k == 2 ? -1 : (k == 3 ? 1 : 0));
						if (nx < 0 || ny < 0 || nx >= size || ny >= size || !was[ny * size + nx]) {
							continue;
						}
						const int64_t q = int64_t(fy * size + ny) * atlas + fx * size + nx;
						for (int ch = 0; ch < 3; ch++) {
							sum[ch] += ad_ptr[q * 4 + ch];
						}
						for (int ch = 0; ch < 4; ch++) {
							sum[3 + ch] += nd_ptr[q * 4 + ch];
						}
						if (sd_ptr) {
							sum[7] += sd_ptr[q * 4];
							sum[8] += sd_ptr[q * 4 + 1];
							sum[9] += sd_ptr[q * 4 + 2];
						}
						for (int ch = 0; ch < 8 && has_sun; ch++) {
							sum[10 + ch] += su_ptr[ch >> 2][q * 4 + (ch & 3)];
						}
						count++;
					}
					if (count) {
						for (int ch = 0; ch < 3; ch++) {
							ad_ptr[t * 4 + ch] = uint8_t(sum[ch] / count);
						}
						for (int ch = 0; ch < 4; ch++) {
							nd_ptr[t * 4 + ch] = uint8_t(sum[3 + ch] / count);
						}
						if (sd_ptr) {
							sd_ptr[t * 4] = uint8_t(sum[7] / count);
							sd_ptr[t * 4 + 1] = uint8_t(sum[8] / count);
							sd_ptr[t * 4 + 2] = uint8_t(sum[9] / count);
						}
						for (int ch = 0; ch < 8 && has_sun; ch++) {
							su_ptr[ch >> 2][t * 4 + (ch & 3)] = uint8_t(sum[10 + ch] / count);
						}
						filled[t] = 1;
					}
				}
			}
		}
		// The rest of the frame takes the plant's mean: coarse mips and their bilinear neighbours reach past the bleed.
		int64_t mean[19] = {};
		int64_t covered = 0;
		for (int y = 0; y < size; y++) {
			for (int x = 0; x < size; x++) {
				const int64_t t = int64_t(fy * size + y) * atlas + fx * size + x;
				const int64_t a = ad_ptr[t * 4 + 3];
				if (a == 0) {
					continue;
				}
				for (int ch = 0; ch < 4; ch++) {
					mean[ch] += ch < 3 ? ad_ptr[t * 4 + ch] * a : 0;
					mean[4 + ch] += nd_ptr[t * 4 + ch] * a;
					mean[8 + MIN(ch, 2)] += sd_ptr && ch < 3 ? sd_ptr[t * 4 + ch] * a : 0;
					mean[11 + ch] += has_sun ? su_ptr[0][t * 4 + ch] * a : 0;
					mean[15 + ch] += has_sun ? su_ptr[1][t * 4 + ch] * a : 0;
				}
				covered += a;
			}
		}
		for (int y = 0; y < size && covered > 0; y++) {
			for (int x = 0; x < size; x++) {
				const int64_t t = int64_t(fy * size + y) * atlas + fx * size + x;
				if (filled[t]) {
					continue;
				}
				for (int ch = 0; ch < 4; ch++) {
					nd_ptr[t * 4 + ch] = uint8_t(mean[4 + ch] / covered);
					if (has_sun) {
						su_ptr[0][t * 4 + ch] = uint8_t(mean[11 + ch] / covered);
						su_ptr[1][t * 4 + ch] = uint8_t(mean[15 + ch] / covered);
					}
					if (ch < 3) {
						ad_ptr[t * 4 + ch] = uint8_t(mean[ch] / covered);
						if (sd_ptr) {
							sd_ptr[t * 4 + ch] = uint8_t(mean[8 + ch] / covered);
						}
					}
				}
			}
		}
	};
	WorkerThreadPool::GroupID group = WorkerThreadPool::get_singleton()->add_native_group_task(&call_frame<decltype(bake_frame)>, &bake_frame, frames * frames, -1, true, SNAME("Bake plant impostor"));
	WorkerThreadPool::get_singleton()->wait_for_group_task_completion(group);

	Ref<Image> albedo_img = Image::create_from_data(atlas, atlas, false, Image::FORMAT_RGBA8, albedo_data);
	Ref<Image> normal_img = Image::create_from_data(atlas, atlas, false, Image::FORMAT_RGBA8, normal_data);
	albedo_img->generate_mipmaps();
	normal_img->generate_mipmaps();
	Ref<Image> shade_img;
	if (has_shade) {
		shade_img = Image::create_from_data(atlas, atlas, false, Image::FORMAT_RGBA8, shade_data);
		shade_img->generate_mipmaps();
		if (p_filtered_light) {
			filter_normal_mips(albedo_img, normal_img, shade_img);
		}
	}
	Ref<Image> sun_img[2];
	for (int i = 0; i < 2 && has_sun; i++) {
		sun_img[i] = Image::create_from_data(atlas, atlas, false, Image::FORMAT_RGBA8, sun_data[i]);
		sun_img[i]->generate_mipmaps();
		filter_sun_mips(albedo_img, sun_img[i]);
	}
	filter_colour_mips(albedo_img, shade_img);
	if (!hashed_cut) {
		keep_coverage(albedo_img, 0.5f); // The hash keeps the mean of the alpha, which the mips are.
	}

	// Block compressed, a quarter of the memory (as Hlod3D stores its impostors): BC7,
	// or ASTC 4x4 on devices without it, kept in the world cache. The mips are the ones baked above.
	auto atlas_texture = [p_compressed](const Ref<Image> &p_image) {
		return p_compressed ? scan_texture_create_baked(p_image) : ImageTexture::create_from_image(p_image);
	};
	Ref<ShaderMaterial> mat;
	mat.instantiate();
	mat->set_shader(_impostor_shader(p_filtered_light));
	mat->set_shader_parameter("hashed_cut", hashed_cut);
	mat->set_shader_parameter("impostor_albedo", atlas_texture(albedo_img));
	mat->set_shader_parameter("impostor_normal", atlas_texture(normal_img));
	if (has_shade) {
		mat->set_shader_parameter("impostor_shade", atlas_texture(shade_img));
		mat->set_shader_parameter("has_shade", true);
	}
	if (p_filtered_light) {
		// HLOD3D's impostors keep their sources' instance colours; a vegetation field packs none.
		bool tinted = false;
		for (const BakeSurface &s : surfaces) {
			tinted = tinted || s.tinted;
		}
		mat->set_shader_parameter("instance_tint", tinted);
	}
	if (has_sun) {
		mat->set_shader_parameter("impostor_sun", atlas_texture(sun_img[0]));
		mat->set_shader_parameter("impostor_sun_facing", atlas_texture(sun_img[1]));
		mat->set_shader_parameter("has_sun", true);
		mat->set_shader_parameter("half_size", box.size * 0.5f);
		const LeafGloss gloss = leaf_gloss(surfaces);
		mat->set_shader_parameter("leaf_facing", gloss.facing);
		mat->set_shader_parameter("leaf_specular", gloss.specular);
		SunCurve curve[2];
		for (int k = 0; k < frames * frames; k++) {
			const Vector3 d = hemi_decode((Vector2(k % frames, k / frames) + Vector2(0.5f, 0.5f)) / float(frames) * 2.0f - Vector2(1, 1));
			for (int l = 0; l < CrownLight::DIRS; l++) {
				for (int i = 0; i < 2; i++) {
					// A far tree is seen from the side: those views count most.
					curve[i].add(frame_sun[k].baked[i][l], frame_sun[k].fitted[i][l], d.dot(crown.dirs[l]), crown.dirs[l].y, 1.0 - 0.9 * d.y * d.y);
				}
			}
		}
		mat->set_shader_parameter("sun_curve", curve[0].solve());
		mat->set_shader_parameter("facing_curve", curve[1].solve());
	}
	Vector3 reflected, let_through;
	for (int k = 0; k < frames * frames; k++) {
		reflected += frame_reflected[k];
		let_through += frame_through[k];
	}
	if (let_through.dot(LUMA) > 1e-6f) {
		const Vector3 ratio = let_through / reflected.maxf(1e-6f);
		mat->set_shader_parameter("back_tint", ratio * (reflected.dot(LUMA) / let_through.dot(LUMA)));
	}
	if (seasons) {
		Vector3 wood;
		float wood_w = 0.0f;
		for (int k = 0; k < frames * frames; k++) {
			wood += frame_wood[k];
			wood_w += frame_wood_w[k];
		}
		mat->set_shader_parameter("has_seasons", true);
		mat->set_shader_parameter("wood_albedo", wood_w > 0.0f ? wood / wood_w : Vector3());
		mat->set_shader_parameter("leaf_tone", leaf_tone);
	}
	mat->set_shader_parameter("frames", float(frames));
	Ref<Image> rect_img = Image::create_empty(frames, frames, false, Image::FORMAT_RGBAF);
	for (int k = 0; k < frames * frames; k++) {
		rect_img->set_pixel(k % frames, k / frames, rects[k]);
	}
	mat->set_shader_parameter("frame_rects", ImageTexture::create_from_image(rect_img));
	mat->set_shader_parameter("centre", centre);
	mat->set_shader_parameter("radius", radius);
	// The source's wind response, so the far plant leans as the near one does.
	const Ref<ShaderMaterial> src = p_mesh->surface_get_material(0);
	if (src.is_valid()) {
		const Variant st = src->get_shader_parameter(SNAME("stiffness"));
		for (const StringName &k : { SNAME("wind_bend"), SNAME("wind_lin") }) {
			const Variant v = src->get_shader_parameter(k);
			if (v.get_type() == Variant::FLOAT) {
				mat->set_shader_parameter(k, v);
			}
		}
		const Variant h = src->get_shader_parameter(SNAME("height"));
		const Variant r = src->get_shader_parameter(SNAME("roughness"));
		if (st.get_type() == Variant::FLOAT) {
			mat->set_shader_parameter("stiffness", st);
		}
		if (h.get_type() == Variant::FLOAT) {
			mat->set_shader_parameter("height", h);
		}
		if (r.get_type() == Variant::FLOAT) {
			mat->set_shader_parameter("roughness", r);
		}
	}

	const Ref<BaseMaterial3D> src_std = p_mesh->surface_get_material(0);
	if (src_std.is_valid() && p_mesh->get_surface_count() == 1 && src_std->get_texture(BaseMaterial3D::TEXTURE_ROUGHNESS).is_null()) {
		mat->set_shader_parameter("roughness", src_std->get_roughness());
	}

	// One quad; the vertex shader turns it to the view.
	PackedVector3Array verts = { Vector3(-1, -1, 0), Vector3(1, -1, 0), Vector3(1, 1, 0), Vector3(-1, 1, 0) };
	PackedVector3Array normals = { Vector3(0, 0, 1), Vector3(0, 0, 1), Vector3(0, 0, 1), Vector3(0, 0, 1) };
	PackedInt32Array indices = { 0, 2, 1, 0, 3, 2 };
	Array arrays;
	arrays.resize(Mesh::ARRAY_MAX);
	arrays[Mesh::ARRAY_VERTEX] = verts;
	arrays[Mesh::ARRAY_NORMAL] = normals;
	arrays[Mesh::ARRAY_INDEX] = indices;
	Ref<ArrayMesh> mesh;
	mesh.instantiate();
	mesh->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays);
	mesh->surface_set_material(0, mat);
	mesh->set_custom_aabb(AABB(centre - Vector3(radius, radius, radius), Vector3(radius, radius, radius) * 2.0f));
	mesh->set_meta(SNAME("impostor_of"), p_mesh);
	return mesh;
}

// The species keeps its meshes up to the range and draws impostors of them beyond it, through
// VegetationField3D's near/far cells (dithered crossfade; the path tracer gets the meshes).
void PlantGenerator::add_impostors(const Ref<Resource> &p_species, float p_range, int p_frames, int p_frame_size) {
	Ref<PlantSpecies> sp = p_species;
	ERR_FAIL_COND(sp.is_null());
	ERR_FAIL_COND_MSG(sp->get_near_meshes().size() > 0, "The species already has near meshes.");
	const TypedArray<Mesh> meshes = sp->get_meshes();
	TypedArray<Mesh> impostors;
	for (int i = 0; i < meshes.size(); i++) {
		const Ref<Mesh> m = meshes[i];
		impostors.push_back(m.is_valid() ? Ref<Mesh>(make_impostor_filtered(m, p_frames, p_frame_size, false, true)) : Ref<Mesh>());
	}
	sp->set_near_meshes(meshes);
	sp->set_meshes(impostors);
	sp->set_near_range(p_range);
}

Ref<Shader> PlantGenerator::impostor_shader;
Ref<Shader> PlantGenerator::impostor_shader_filtered;
Ref<Shader> PlantGenerator::ray_planes_shader;

// add_ray_planes()' material: the baked albedo (alpha: two-state coverage), normal and back light, cut as a
// BaseMaterial3D cuts (render_mode rt_opacity_albedo: the path tracer bakes its opacity micromap), with the tree leaf
// shader's per-tree crown tone hashed alike from the tree's foot (ASSEMBLY_MATRIX, TreeGenerator's leaf shader), so a
// far tree keeps its tone on its planes. No vertex(): the planes never move (they are traced past the wind's reach).
Ref<Shader> PlantGenerator::_ray_planes_shader() {
	static Mutex mutex;
	MutexLock lock(mutex);
	if (ray_planes_shader.is_valid()) {
		return ray_planes_shader;
	}
	Ref<Shader> shader;
	shader.instantiate();
	shader->set_code(R"(shader_type spatial;
render_mode cull_disabled, rt_opacity_albedo;

uniform vec4 albedo : source_color = vec4(1.0);
uniform sampler2D texture_albedo : source_color, filter_linear_mipmap_anisotropic, repeat_disable;
uniform sampler2D texture_normal : hint_normal, filter_linear_mipmap_anisotropic, repeat_disable;
uniform sampler2D texture_backlight : source_color, filter_linear_mipmap_anisotropic, repeat_disable;
uniform bool has_backlight = false;
uniform float alpha_scissor_threshold = 0.5;
uniform vec3 uv1_scale = vec3(1.0);
uniform vec3 uv1_offset = vec3(0.0);
uniform float roughness = 0.8;
uniform float crown_tint_variation = 0.0;
varying vec3 crown_tone;

void vertex() {
	UV = UV * uv1_scale.xy + uv1_offset.xy;
	crown_tone = vec3(1.0);
	if (crown_tint_variation > 0.0) {
		vec3 tree_root = ASSEMBLY_MATRIX[3].xyz;
		uvec2 crown_q = uvec2(ivec2(floor(tree_root.xz * 4.0)) + ivec2(1 << 20));
		uint crown_h = crown_q.x * 1597334677u ^ crown_q.y * 3812015801u;
		crown_h = (crown_h ^ (crown_h >> 15u)) * 2246822519u;
		crown_h ^= crown_h >> 13u;
		float crown_v = float(crown_h & 1023u) / 1023.0;
		float crown_u = float((crown_h >> 10u) & 1023u) / 1023.0;
		vec3 tone = mix(vec3(1.12, 1.03, 0.72), vec3(0.82, 0.95, 1.16), crown_u) * mix(0.72, 1.18, crown_v);
		crown_tone = mix(vec3(1.0), tone, crown_tint_variation);
	}
}

void fragment() {
	// The back faces' leaves lie in the atlas' lower row (the coverage, and so the alpha, is the same in both).
	vec2 uv = FRONT_FACING ? UV : UV + vec2(0.0, 0.5);
	vec4 a = texture(texture_albedo, uv) * albedo;
	ALBEDO = a.rgb * crown_tone;
	ALPHA = a.a;
	ALPHA_SCISSOR_THRESHOLD = alpha_scissor_threshold;
	NORMAL_MAP = texture(texture_normal, uv).rgb;
	ROUGHNESS = roughness;
	if (has_backlight) {
		BACKLIGHT = texture(texture_backlight, uv).rgb * 4.0; // RAY_BACK_MAX; over the albedo, which has the crown's tone
	}
}
)");
	ray_planes_shader = shader;
	return shader;
}

Ref<Shader> PlantGenerator::_impostor_shader(bool p_filtered_light) {
	static Mutex mutex; // Asked for on the workers that make plant sets.
	MutexLock lock(mutex);
	Ref<Shader> &cached = p_filtered_light ? impostor_shader_filtered : impostor_shader;
	if (cached.is_valid()) {
		return cached;
	}
	String code = "shader_type spatial;\nrender_mode cull_disabled;\n\n";
	if (p_filtered_light) {
		// The rebuilt surface is a mean of leaves, not a relief: the screen's own march for sun shadows drew blocks on it.
		code = code.replace("cull_disabled;", "cull_disabled, screen_space_shadows_disabled;");
		code += "#define FILTERED_LIGHT\n";
	}
	code += shader_common_code();
	code += R"(
uniform sampler2D impostor_albedo : source_color, filter_linear_mipmap, repeat_disable;
uniform sampler2D impostor_normal : filter_linear_mipmap, repeat_disable; // xy: octahedral normal, z: depth, w: the light let through (luminance).
uniform float frames = 8.0;
uniform sampler2D frame_rects : filter_nearest; // Per frame: centre and half size in its right and up axes.
uniform vec3 centre;
uniform float radius = 1.0;
uniform float roughness = 0.7;
uniform float stiffness = 1.0;
uniform float height = 0.3;
uniform float wind_bend = 0.0021; // The source's measured bend (PlantGenerator's plant shader).
uniform float wind_lin = 0.0;
uniform bool depth_offset = true; // Off: the quad's own depth (cheaper, but it cuts into the ground).
// A tree's leaves (TreeGenerator): r the sky visibility of the crown's inside (its AO), g the share of the per-tree
// crown tone the texel takes (leaves, not bark).
uniform vec3 back_tint = vec3(1.0); // the colour of the light let through, over the albedo (the atlas has its amount)
uniform sampler2D impostor_shade : hint_default_white, filter_linear_mipmap, repeat_disable;
uniform bool has_shade = false;
// A crown in its season: impostor_shade's g is the leaves' share of the texel's colour, its a the cover of the wood alone.
uniform bool has_seasons = false;
uniform vec3 wood_albedo = vec3(0.0);
uniform float leaf_tone = 0.0; // the share of the per-tree crown tone the leaves take
uniform vec3 leaf_tint = vec3(1.0); // the leaves' colour over the one baked
uniform float leaf_cover = 1.0; // from the wood alone (0) to the crown as baked (1)
uniform bool instance_tint = false; // the instance colour tints the albedo, as it does the source's
#ifdef FILTERED_LIGHT
// The share of the texel's leaves in the sun (the rest are in the shade of other leaves), by the direction to it in the
// plant's space: r + 4 (gba - 0.5) . (x, y^4 - 0.4, z) (CrownLight::sun_fit()).
uniform sampler2D impostor_sun : hint_default_white, filter_linear_mipmap, repeat_disable;
// The same, each leaf weighed by its cosine to the sun: what the texel's leaves reflect of it, over leaves_turned().
uniform sampler2D impostor_sun_facing : hint_default_white, filter_linear_mipmap, repeat_disable;
uniform bool has_sun = false;
uniform vec3 half_size = vec3(1.0); // of the plant's box, about centre
// What the four numbers miss over the whole crown: over 1, c, c^2 (c the cosine between camera and sun) and the sun's height
// squared.
uniform vec4 sun_curve = vec4(1.0, 0.0, 0.0, 0.0);
uniform vec4 facing_curve = vec4(1.0, 0.0, 0.0, 0.0);
uniform vec2 leaf_facing = vec2(0.5); // the leaves' area seen from the side and from above, over their area
uniform float leaf_specular = 0.5;
#endif
uniform bool hashed_cut = false; // cut by a stable hash, each pixel kept with the chance of its coverage, not at half

// Packed: a material has 32 varyings with the engine's own.
varying vec4 v_quad_uv0; // xy: metres on the quad, in the plant's space; zw: the point in frame 0
varying vec4 v_uv12; // the point in frames 1 and 2
varying flat vec4 v_f01; // the three nearest frames, with v_d0.w and v_d1.w
varying flat vec4 v_w; // the three frames' weights; w: vegetation_light_of()
varying flat vec4 v_d0; // the frames' directions, turned as the plant is (world, unnormalised); w: the third frame's x
varying flat vec4 v_d1; // w: its y
varying flat vec3 v_d2;
varying vec3 v_world;
// The plant's own transform, from vertex(): in a MultiMesh the MODEL_MATRIX of fragment() is the node's alone, so read
// there it lit every plant as if it had never been turned.
varying flat vec4 v_root; // the root (world); w: metres to a metre of the plant's space, with its far scale
varying flat vec4 v_nx; // the plant's normals to the world's (the inverse transpose, for a crown stretched to a surveyed one); w: the crown's tone
varying flat vec4 v_ny;
varying flat vec4 v_nz;
varying flat vec3 v_tint;
#ifdef FILTERED_LIGHT
varying float v_spread; // the length of the mean normal (fragment to light)
varying vec4 v_sun; // the leaves in the sun: w + xyz . the direction to it, y^4 for its height, in view space (fragment to light)
varying vec4 v_facing; // the same, weighed by their cosine to it
#endif

vec3 hemi_decode(vec2 g) {
	vec2 p = vec2(g.x + g.y, g.x - g.y) * 0.5;
	return normalize(vec3(p.x, 1.0 - abs(p.x) - abs(p.y), p.y));
}

vec3 frame_dir(vec2 f) {
	return hemi_decode((f + 0.5) / frames * 2.0 - 1.0);
}

vec2 hemi_encode(vec3 d) {
	d.y = max(d.y, 0.0);
	vec2 p = d.xz / (abs(d.x) + d.y + abs(d.z));
	return vec2(p.x + p.y, p.x - p.y);
}

void frame_basis(vec3 d, out vec3 r, out vec3 u) {
	r = abs(d.y) > 0.999 ? vec3(1.0, 0.0, 0.0) : normalize(cross(vec3(0.0, 1.0, 0.0), d));
	u = cross(d, r);
}

// Where the view ray through a point of the quad crosses frame f's plane, in the frame's UV.
vec2 frame_uv(vec2 f, vec3 p, vec3 ray, out vec3 d) {
	d = frame_dir(f);
	vec3 r;
	vec3 u;
	frame_basis(d, r, u);
	float dn = dot(ray, d);
	dn = abs(dn) < 1e-4 ? (dn < 0.0 ? -1e-4 : 1e-4) : dn;
	vec3 q = p + ray * (dot(centre - p, d) / dn) - centre;
	vec4 rect = texelFetch(frame_rects, ivec2(f), 0);
	return vec2(dot(q, r) - rect.x, rect.y - dot(q, u)) / rect.zw * 0.5 + 0.5;
}

vec3 oct_decode(vec2 e) {
	e = e * 2.0 - 1.0;
	vec3 n = vec3(e, 1.0 - abs(e.x) - abs(e.y));
	float t = max(-n.z, 0.0);
	n.xy += vec2(n.x >= 0.0 ? -t : t, n.y >= 0.0 ? -t : t);
	return normalize(n);
}

// Once per plant per frame, in compute (docs/ideas/gpu-driven-plants.md, step 1): the wind in the plant's frame and the
// far scale, as the plant shader's instance_state(). vertex() works them out itself where nothing wrote a state.
void instance_state() {
	vec3 root = MODEL_MATRIX[3].xyz;
	vec3 lw = inverse(mat3(MODEL_MATRIX)) * plant_wind(root, max(height, 0.05));
	float far_scale = INSTANCE_CUSTOM.y > 0.0 ? vegetation_far_scale(INSTANCE_CUSTOM, length(root - MAIN_CAM_INV_VIEW_MATRIX[3].xyz)) : 1.0;
	STATE_0 = vec4(lw, far_scale);
}

void vertex() {
	bool st = INSTANCE_STATE_VALID;
	mat3 to_local = inverse(mat3(MODEL_MATRIX));
	// Towards the viewer, in the plant's space: the camera, or the light's direction in an
	// orthographic shadow pass, so the shadow comes from the matching view.
	bool ortho = PROJECTION_MATRIX[3][3] == 1.0;
	vec3 cam_local = (inverse(MODEL_MATRIX) * vec4(INV_VIEW_MATRIX[3].xyz, 1.0)).xyz;
	vec3 to_view = ortho ? normalize(to_local * INV_VIEW_MATRIX[2].xyz) : normalize(cam_local - centre);
	vec3 r;
	vec3 u;
	vec3 view_d = normalize(vec3(to_view.x, max(to_view.y, 0.0), to_view.z) + vec3(0.0, 1e-4, 0.0));
	frame_basis(view_d, r, u);
	v_quad_uv0.xy = VERTEX.xy * radius;
	vec3 p = centre + (VERTEX.x * r + VERTEX.y * u) * radius;
	vec3 ray = ortho ? -to_view : normalize(p - cam_local);

	// The three nearest frames and their weights (Brucks).
	vec2 g = (hemi_encode(view_d) * 0.5 + 0.5) * frames - 0.5;
	vec2 base = clamp(floor(g), vec2(0.0), vec2(frames - 2.0));
	vec2 f = clamp(g - base, 0.0, 1.0);
	vec2 f2;
	if (f.x + f.y <= 1.0) {
		v_f01.xy = base;
		v_f01.zw = base + vec2(1.0, 0.0);
		f2 = base + vec2(0.0, 1.0);
		v_w.xyz = vec3(1.0 - f.x - f.y, f.x, f.y);
	} else {
		v_f01.xy = base + vec2(1.0, 1.0);
		v_f01.zw = base + vec2(1.0, 0.0);
		f2 = base + vec2(0.0, 1.0);
		v_w.xyz = vec3(f.x + f.y - 1.0, 1.0 - f.y, 1.0 - f.x);
	}
	vec3 d0;
	vec3 d1;
	vec3 d2;
	v_quad_uv0.zw = frame_uv(v_f01.xy, p, ray, d0);
	v_uv12.xy = frame_uv(v_f01.zw, p, ray, d1);
	v_uv12.zw = frame_uv(f2, p, ray, d2);
	v_d0 = vec4(mat3(MODEL_MATRIX) * d0, f2.x);
	v_d1 = vec4(mat3(MODEL_MATRIX) * d1, f2.y);
	v_d2 = mat3(MODEL_MATRIX) * d2;
	mat3 to_normal = transpose(to_local);
	v_nx.xyz = to_normal[0];
	v_ny.xyz = to_normal[1];
	v_nz.xyz = to_normal[2];

	// The plant's mean lean in the wind, as its mesh leans: the source's measured bend (PlantGenerator's plant_lean()),
	// each point turned about the root by the lean times its share of the height, as the mesh's parts are.
	vec3 wind = st ? INSTANCE_STATE_0.xyz : to_local * plant_wind(MODEL_MATRIX[3].xyz, max(height, 0.05));
	float ws = length(wind.xz);
	if (ws > 1e-4) {
		float sc = grass_wind.z > 0.0 ? grass_wind.z / 0.12 : 1.0;
		float ang = min(sc * (wind_lin > 0.0 ? wind_lin * ws : wind_bend * ws * ws), 1.1);
		float y = max(p.y, 0.0);
		p.xz += wind.xz / ws * sin(ang * clamp(y / max(height, 0.05), 0.0, 1.0)) * y;
	}
	// Far distance, as the plant shader: thinned by rank, the survivors grown a little.
	float far_scale = 1.0;
	v_w.w = vegetation_light_of(INSTANCE_CUSTOM.y);
	if (INSTANCE_CUSTOM.y > 0.0) {
		far_scale = st ? INSTANCE_STATE_0.w : vegetation_far_scale(INSTANCE_CUSTOM, length(MODEL_MATRIX[3].xyz - MAIN_CAM_INV_VIEW_MATRIX[3].xyz));
		p *= far_scale;
	}
	v_root = vec4(MODEL_MATRIX[3].xyz, length(MODEL_MATRIX[0].xyz) * far_scale);
	VERTEX = p;
	NORMAL = to_view;
	v_world = (MODEL_MATRIX * vec4(p, 1.0)).xyz;
	// The tree leaf shader's per-tree crown tone (TreeGenerator, trees.md 5bm), hashed alike from the tree's position.
	uvec2 crown_q = uvec2(ivec2(floor(MODEL_MATRIX[3].xz * 4.0)) + ivec2(1 << 20));
	uint crown_h = crown_q.x * 1597334677u ^ crown_q.y * 3812015801u;
	crown_h = (crown_h ^ (crown_h >> 15u)) * 2246822519u;
	crown_h ^= crown_h >> 13u;
	float crown_v = float(crown_h & 1023u) / 1023.0;
	float crown_u = float((crown_h >> 10u) & 1023u) / 1023.0;
	vec3 crown = mix(vec3(1.12, 1.03, 0.72), vec3(0.82, 0.95, 1.16), crown_u) * mix(0.72, 1.18, crown_v);
	v_nx.w = crown.x;
	v_ny.w = crown.y;
	v_nz.w = crown.z;
	v_tint = instance_tint ? COLOR.rgb : vec3(1.0);
}

// edge: half a texel of the coarser mip read, in the frame's uv. The frames touch, so a sample nearer to a frame's border
// took the next frame's leaves with it: a trunk's foot showed as dark specks over the crown's tip.
vec4 frame_tex(sampler2D tex, vec2 f, vec2 uv, vec2 dx, vec2 dy, float edge) {
	if (any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0)))) {
		return vec4(0.0);
	}
	return textureGrad(tex, (f + clamp(uv, vec2(edge), vec2(1.0 - edge))) / frames, dx / frames, dy / frames);
}

float hash_unit(uvec3 q) {
	uint h = q.x * 1597334677u ^ q.y * 3812015801u ^ q.z * 2798796415u;
	h = (h ^ (h >> 15u)) * 2246822519u;
	h = (h ^ (h >> 13u)) * 3266489917u;
	return float((h ^ (h >> 16u)) >> 8u) / 16777216.0;
}

// Hashed alpha testing (Wyman and McGuire 2017): a threshold uniform in (0, 1), fixed to the quad (and so to the plant)
// in cells about a pixel wide, blended between the two octaves around that so it does not flicker as the plant nears.
// The blend's own distribution is flattened again (their equation for the sum of two uniforms). p_size: a pixel's
// width on the quad; p_seed: the plant's.
float hashed_threshold(vec2 q, float p_size, uint p_seed) {
	float octave = log2(max(p_size, 1e-6));
	float lo = floor(octave);
	float f = octave - lo;
	float a = hash_unit(uvec3(uvec2(ivec2(floor(q / exp2(lo)))), p_seed));
	float b = hash_unit(uvec3(uvec2(ivec2(floor(q / exp2(lo + 1.0)))), p_seed + 1u));
	float x = mix(a, b, f);
	float m = min(f, 1.0 - f);
	float t;
	if (x < m) {
		t = x * x / max(2.0 * m * (1.0 - m), 1e-6);
	} else if (x < 1.0 - m) {
		t = (x - 0.5 * m) / (1.0 - m);
	} else {
		t = 1.0 - (1.0 - x) * (1.0 - x) / max(2.0 * m * (1.0 - m), 1e-6);
	}
	return clamp(t, 1.0 / 512.0, 1.0);
}

void fragment() {
	vec2 f2 = vec2(v_d0.w, v_d1.w);
	// One set of derivatives for all three frames: they map the quad alike.
	vec2 dx = dFdx(v_quad_uv0.zw);
	vec2 dy = dFdy(v_quad_uv0.zw);
	float frame_texels = float(textureSize(impostor_albedo, 0).x) / frames;
	float edge = min(0.5 * exp2(ceil(log2(max(max(length(dx), length(dy)) * frame_texels, 1.0)))) / frame_texels, 0.5);
	// Texture streaming's mip feedback: the nearest frame's atlas coordinates (all three atlases share them).
	STREAMING_UV = (v_f01.xy + v_quad_uv0.zw) / frames;
	vec4 a0 = frame_tex(impostor_albedo, v_f01.xy, v_quad_uv0.zw, dx, dy, edge);
	vec4 a1 = frame_tex(impostor_albedo, v_f01.zw, v_uv12.xy, dx, dy, edge);
	vec4 a2 = frame_tex(impostor_albedo, f2, v_uv12.zw, dx, dy, edge);
	vec3 cw = v_w.xyz * vec3(a0.a, a1.a, a2.a);
	float cover = cw.x + cw.y + cw.z;
	vec3 wn = cw / max(cover, 1e-4);
	vec4 b0 = frame_tex(impostor_normal, v_f01.xy, v_quad_uv0.zw, dx, dy, edge);
	vec4 b1 = frame_tex(impostor_normal, v_f01.zw, v_uv12.xy, dx, dy, edge);
	vec4 b2 = frame_tex(impostor_normal, f2, v_uv12.zw, dx, dy, edge);
	vec3 albedo = a0.rgb * wn.x + a1.rgb * wn.y + a2.rgb * wn.z;
	vec3 albedo_baked = albedo;
	float sky_vis = 1.0;
	float leaves_left = 1.0;
	vec3 spread = vec3(1.0);
	if (has_shade) {
		vec4 s0 = frame_tex(impostor_shade, v_f01.xy, v_quad_uv0.zw, dx, dy, edge);
		vec4 s1 = frame_tex(impostor_shade, v_f01.zw, v_uv12.xy, dx, dy, edge);
		vec4 s2 = frame_tex(impostor_shade, f2, v_uv12.zw, dx, dy, edge);
		vec2 shade_s = s0.rg * wn.x + s1.rg * wn.y + s2.rg * wn.z;
		sky_vis = shade_s.x;
		float tone = shade_s.y;
		if (has_seasons) {
			// The leaves left, turned, over the wood that those gone no longer hide.
			float share = shade_s.y;
			vec3 leaf = max(albedo - (1.0 - share) * wood_albedo, vec3(0.0));
			float whole = cover;
			cover = mix(min(v_w.x * s0.a + v_w.y * s1.a + v_w.z * s2.a, whole), whole, leaf_cover);
			float left = clamp(leaf_cover * whole / max(cover, 1e-4), 0.0, 1.0); // of the share the leaves had
			albedo = leaf * leaf_tint * left + wood_albedo * (1.0 - share * left);
			leaves_left = left;
			tone = share * left * leaf_tone;
		}
		albedo *= mix(vec3(1.0), vec3(v_nx.w, v_ny.w, v_nz.w), vec3(tone));
		spread = vec3(s0.b, s1.b, s2.b);
	}
	albedo = vegetation_light_tint(albedo * v_tint, v_w.w);
	// The mean normal over the three frames, each its texel's mean (shorter where the leaves face every way).
	vec3 n_mean = oct_decode(b0.xy) * (wn.x * spread.x) + oct_decode(b1.xy) * (wn.y * spread.y) + oct_decode(b2.xy) * (wn.z * spread.z) + vec3(0.0, 1e-4, 0.0);
	vec3 n_local = normalize(n_mean);
#ifdef FILTERED_LIGHT
	v_spread = clamp(length(n_mean), 0.0, 1.0);
	v_sun = vec4(0.0);
	v_facing = vec4(0.0);
	if (has_sun) {
		vec4 u = frame_tex(impostor_sun, v_f01.xy, v_quad_uv0.zw, dx, dy, edge) * wn.x + frame_tex(impostor_sun, v_f01.zw, v_uv12.xy, dx, dy, edge) * wn.y + frame_tex(impostor_sun, f2, v_uv12.zw, dx, dy, edge) * wn.z;
		vec4 c = frame_tex(impostor_sun_facing, v_f01.xy, v_quad_uv0.zw, dx, dy, edge) * wn.x + frame_tex(impostor_sun_facing, v_f01.zw, v_uv12.xy, dx, dy, edge) * wn.y + frame_tex(impostor_sun_facing, f2, v_uv12.zw, dx, dy, edge) * wn.z;
		mat3 to_view = mat3(VIEW_MATRIX) * mat3(v_nx.xyz, v_ny.xyz, v_nz.xyz) / length(v_nx.xyz);
		vec3 g = u.gba * 4.0 - 2.0;
		v_sun = vec4(to_view * g, u.r - 0.4 * g.y);
		g = c.gba * 4.0 - 2.0;
		v_facing = vec4(to_view * g, c.r - 0.4 * g.y);
	}
#endif
	// Light let through, over the albedo of the same texels: what BACKLIGHT is.
	float back = (b0.w * wn.x + b1.w * wn.y + b2.w * wn.z) / max(dot(albedo_baked, vec3(0.2126, 0.7152, 0.0722)), 1e-3);
	// Pixel depth offset: the baked depth moves the fragment to the plant's surface, so the quad
	// meets the ground and the grass as the mesh would.
	float depth_local = ((b0.z * wn.x + b1.z * wn.y + b2.z * wn.z) * 2.0 - 1.0) * radius * v_root.w;
	// The shadow caster sits a little behind the surface it rebuilds from the light's frames, so
	// the camera's frames (which rebuild it slightly differently) do not shadow themselves.
	if (IN_SHADOW_PASS) {
		depth_local -= radius * 0.08 * v_root.w;
	}
	bool ortho = PROJECTION_MATRIX[3][3] == 1.0;
	vec3 ray = ortho ? vec3(0.0, 0.0, -1.0) : normalize(VERTEX);
	vec3 d_view = normalize((VIEW_MATRIX * vec4(v_d0.xyz * wn.x + v_d1.xyz * wn.y + v_d2 * wn.z, 0.0)).xyz);
	float along = max(dot(-ray, d_view), 0.2);
	vec3 surface = VERTEX - ray * depth_local / along;
#ifdef FILTERED_LIGHT
	if (IN_SHADOW_PASS && has_sun) {
		// A crown's own shade is in impostor_sun: it casts from where the light leaves its box, so on the ground (the
		// box's floor) and on what stands behind, never on itself.
		mat3 to_plant = mat3(v_nx.xyz, v_ny.xyz, v_nz.xyz) / max(v_root.w * length(v_nx.xyz), 1e-6); // the far scale out too
		vec3 q = ((INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xyz - v_root.xyz) * to_plant - centre;
		vec3 l = (mat3(INV_VIEW_MATRIX) * ray) * to_plant; // plant units a metre along the ray
		l = mix(l, vec3(1e-6), lessThan(abs(l), vec3(1e-6)));
		vec3 t = (sign(l) * half_size - q) / l;
		surface = VERTEX + ray * min(t.x, min(t.y, t.z));
	}
#endif
	vec4 clip = PROJECTION_MATRIX * vec4(surface, 1.0);
	DEPTH = depth_offset ? clip.z / clip.w : FRAGCOORD.z;
	// Light and shadows at the plant's surface too, not at the quad (which lies inside the plant
	// and would be in its own shadow).
	LIGHT_VERTEX = depth_offset ? surface : VERTEX;

	vec3 n_world = normalize(v_nx.xyz * n_local.x + v_ny.xyz * n_local.y + v_nz.xyz * n_local.z);
	NORMAL = normalize((VIEW_MATRIX * vec4(n_world, 0.0)).xyz);
	float rough = roughness;
	float metallic = 0.0;
	float specular = 0.35;
#ifdef FILTERED_LIGHT
	specular = has_sun ? leaf_specular : specular;
#endif
	vec3 fire_w = (INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xyz;
	float burnt = fire_foliage_apply(fire_state_at(fire_w.xz), clamp(fire_w.y - v_root.y, 0.0, 2.0 * radius), fract(v_quad_uv0.z * 37.0 + v_quad_uv0.w * 11.0), albedo, rough);
	back *= leaves_left * (1.0 - burnt);
	weather_wetness_apply(max(weather_wetness_at(v_world), weather_canopy_wetness_at(v_world)), n_world.y, metallic, 0.15, albedo, rough);
	weather_frost_apply(weather_frost_at(v_world), n_world.y, albedo, rough);
	weather_rime_apply(weather_rime_at(v_world), n_world, v_world, albedo, rough);
	vec4 snow_s = snow_cover_at(v_world);
	float snow = snow_cover_weight(snow_s.x, 60.0, n_world, n_world);
	snow_cover_apply(snow, snow_s.y, snow_s.z, albedo, rough, metallic, specular);
	// The card's cut-out by discard, not ALPHA: an ALPHA write makes the material transparent, and the path tracer then
	// drops its sky light (the trees' finding, 218cc4bcb7); a cut in the shader is the same edge.
	float cut = 0.5;
	if (hashed_cut) {
		// Hit shaders have no derivatives: a pixel there is the path's footprint, at least a texel.
		vec2 qx = dFdx(v_quad_uv0.xy);
		vec2 qy = dFdy(v_quad_uv0.xy);
		float px = max(length(qx), length(qy));
		if (px <= 0.0) {
			px = max(RAY_PATH_FOOTPRINT / max(v_root.w, 1e-6), 2.0 * radius * frames / float(textureSize(impostor_albedo, 0).x));
		}
		uvec2 seed = uvec2(ivec2(floor(v_root.xz * 16.0)));
		cut = hashed_threshold(v_quad_uv0.xy, px, (seed.x * 1597334677u) ^ (seed.y * 3812015801u));
	}
	if (cover < cut) {
		discard;
	}
	ALBEDO = albedo;
	AO = sky_vis;
	AO_LIGHT_AFFECT = 0.0;
	ROUGHNESS = rough;
	METALLIC = metallic;
	SPECULAR = specular;
	BACKLIGHT = back_tint * (back * (1.0 - snow));
}

#ifdef FILTERED_LIGHT
// A far crown is many leaves to a pixel, each facing its own way: its light is the mean of theirs, not the light of
// their mean normal (which, averaged over a texel's leaves, points about at the viewer and shades the whole crown
// alike). The clamped cosine to second order in Legendre polynomials (Ramamoorthi and Hanrahan 2001), each band
// attenuated by the texel's spread of normals taken as a von Mises-Fisher lobe whose mean length is v_spread (Han
// et al., "Frequency Domain Normal Map Filtering", SIGGRAPH 2007: band 1 by k, band 2 by 1 - 3 k / kappa, kappa from
// Banerjee et al. 2005, which makes it 2 k^2 / (3 - k^2)). Only the filtering's change is added to the exact cosine,
// so a texel of one facing (k = 1) shades exactly as the engine's Lambert. Back light as the engine's
// ((1 / pi - diffuse) times BACKLIGHT); specular GGX with the roughness widened by the spread (Toksvig 2005).
float leaves_turned(float c) { // CrownLight::turned()
	c = clamp(c, -1.0, 1.0);
	float angle = acos(c);
	return (sin(angle) + (PI - angle) * c) / PI + 0.03;
}

void light() {
	float k = v_spread;
	float x = dot(NORMAL, LIGHT);
	float p2 = 0.5 * (3.0 * x * x - 1.0);
	float band2 = 2.0 * k * k / (3.0 - k * k);
	float filtered = 0.5 * (k - 1.0) * x + 0.3125 * (band2 - 1.0) * p2;
	float nl = clamp(max(x, 0.0) + filtered, 0.0, 1.0);
	vec3 lc = LIGHT_COLOR * ATTENUATION;
	if (has_sun && LIGHT_IS_DIRECTIONAL) {
		// The crown's leaves as baked: those in the sun, and what they reflect of it; the rest passes through them.
		vec3 up = normalize(VIEW_MATRIX[1].xyz); // plants stand upright
		float ly = dot(LIGHT, up);
		vec3 sun = LIGHT + up * (ly * ly * ly * ly - ly);
		float vl = dot(VIEW, LIGHT);
		vec4 curve = vec4(1.0, vl, vl * vl, ly * ly);
		float lit = clamp(clamp(v_sun.w + dot(v_sun.xyz, sun), 0.0, 1.0) * dot(sun_curve, curve), 0.0, 1.0);
		nl = clamp((v_facing.w + dot(v_facing.xyz, sun)) * leaves_turned(vl) * dot(facing_curve, curve), 0.0, lit);
		DIFFUSE_LIGHT += lc * (nl / PI);
		DIFFUSE_LIGHT += lc * ((lit - nl) / PI) * BACKLIGHT;
		// The glint of leaves facing every way, on whichever side the sun strikes them: a single reflection off SGGX
		// microflakes (Heitz et al., "The SGGX Microflake Distribution", SIGGRAPH 2015), F D(h) / (4 sigma(view)), whose
		// matrix is the leaves' own facing, turned about the vertical, widened by their roughness.
		float alpha2 = ROUGHNESS * ROUGHNESS * ROUGHNESS * ROUGHNESS;
		vec2 s2 = mix(leaf_facing * leaf_facing, vec2(1.0), alpha2);
		vec3 half_way = normalize(VIEW + LIGHT);
		float hu = dot(half_way, up);
		float vu = dot(VIEW, up);
		float q = mix(1.0 / s2.x, 1.0 / s2.y, hu * hu);
		float flakes = 1.0 / (PI * s2.x * sqrt(s2.y) * q * q);
		float seen = sqrt(mix(s2.x, s2.y, vu * vu));
		float leaf_f0 = 0.16 * leaf_specular * leaf_specular;
		float lh = clamp(dot(LIGHT, half_way), 0.0, 1.0);
		float fresnel = leaf_f0 + (1.0 - leaf_f0) * pow(1.0 - lh, 5.0);
		// A rough leaf hides its own glint at a grazing angle (Smith's masking and shadowing, GGX), here on the leaves that
		// turn it to the camera, struck and seen at the same angle.
		float kept = lh / sqrt(mix(alpha2, 1.0, lh * lh));
		SPECULAR_LIGHT += lc * (lit * SPECULAR_AMOUNT * fresnel * flakes * kept / (4.0 * seen));
	} else {
		DIFFUSE_LIGHT += lc * (nl / PI);
		DIFFUSE_LIGHT += lc * ((1.0 - nl) / PI) * BACKLIGHT;

		float a2 = ROUGHNESS * ROUGHNESS;
		a2 = min(a2 * a2 + (1.0 - k) / max(k, 1e-3), 1.0);
		vec3 h = normalize(VIEW + LIGHT);
		float nh = max(dot(NORMAL, h), 0.0);
		float nv = max(dot(NORMAL, VIEW), 1e-4);
		float cnl = max(x, 0.0);
		float dd = nh * nh * (a2 - 1.0) + 1.0;
		float d = a2 / (PI * dd * dd);
		float vis = 0.5 / max(cnl * sqrt(nv * nv * (1.0 - a2) + a2) + nv * sqrt(cnl * cnl * (1.0 - a2) + a2), 1e-5);
		float f0 = 0.16 * 0.35 * 0.35; // the fragment's SPECULAR
		float f = f0 + (1.0 - f0) * pow(1.0 - max(dot(LIGHT, h), 0.0), 5.0);
		SPECULAR_LIGHT += lc * SPECULAR_AMOUNT * d * vis * f * cnl;
	}
}
#endif
)";
	cached.instantiate();
	cached->set_code(GrassField3D::add_camera_cutout(code));
	return cached;
}

// The last level of a plant in the path tracer (plant-assemblies.md step 7d; van Antwerpen et al., "Real-time Path
// Tracing of Massive Dynamic Foliage", 2026: three perpendicular opacity-micromap planes per plant). The mesh's parts,
// laid out flat, are baked orthographically onto three crossed planes through their box's centre (normals X, Y, Z),
// each the box's extent in its two axes: per texel, the coverage of the parts seen along the plane's normal, dithered
// to two states (an ordered 4 x 4 Bayer threshold, so a texel is solid with the probability of its coverage and the
// plane's opacity on average is the parts'), and the albedo, back light and tangent-space normal of the nearest leaf
// on the plane's front side. An alpha-scissor BaseMaterial3D draws them: the path tracer's opacity micromap bake turns
// the coverage into each plane's micromap. The error the planes are switched at (ArrayMesh.ray_planes_error) is the
// area-weighted mean distance of the parts' triangles to their nearest plane. False when the mesh has no parts or the
// bake can't read their materials.
bool PlantGenerator::wants_ray_proxies() {
	const String method = OS::get_singleton()->get_current_rendering_method();
	if (method == "mobile" || method == "gl_compatibility") {
		return false; // Neither has a path tracer.
	}
	const RenderingDevice *rd = RenderingDevice::get_singleton();
	return rd == nullptr || rd->has_feature(RenderingDevice::SUPPORTS_RAYTRACING_PIPELINE) || rd->has_feature(RenderingDevice::SUPPORTS_RAY_QUERY);
}

// add_ray_planes()' and add_ray_cards()' material: the atlases (BC7 where the build can encode it, else RGBA8; the
// faces seen from +n over those seen from -n)
// on _ray_planes_shader(), with the leaves' own roughness and crown tone.
Ref<ShaderMaterial> PlantGenerator::_ray_proxy_material(const Ref<Mesh> &p_leaves, float p_tint, bool p_back, int p_width, int p_height, const Vector<uint8_t> &p_albedo, const Vector<uint8_t> &p_normal, const Vector<uint8_t> &p_back_data) {
	// Block compression where this build has an encoder (BC7, on computers), as Hlod3D compresses its
	// impostor atlases: a quarter of RGBA8's memory, mips (the albedo's with their coverage kept) included. BC7 keeps
	// the dithered two-state alpha the opacity micromap bake reads (each 4 x 4 block's alpha endpoints 0 and 255).
	auto compressed = [](const Ref<Image> &p_img) {
		scan_image_compress_bc7(p_img);
		return p_img;
	};
	Ref<Image> albedo_img = Image::create_from_data(p_width, p_height, false, Image::FORMAT_RGBA8, p_albedo);
	albedo_img->generate_mipmaps();
	keep_coverage(albedo_img, 0.5f);
	Ref<Image> normal_img = Image::create_from_data(p_width, p_height, false, Image::FORMAT_RGBA8, p_normal);
	normal_img->generate_mipmaps();
	Ref<ShaderMaterial> mat;
	mat.instantiate();
	mat->set_shader(_ray_planes_shader());
	mat->set_shader_parameter("texture_albedo", ImageTexture::create_from_image(compressed(albedo_img)));
	mat->set_shader_parameter("texture_normal", ImageTexture::create_from_image(compressed(normal_img)));
	if (p_back) {
		Ref<Image> back_img = Image::create_from_data(p_width, p_height, false, Image::FORMAT_RGBA8, p_back_data);
		back_img->generate_mipmaps();
		mat->set_shader_parameter("texture_backlight", ImageTexture::create_from_image(compressed(back_img)));
		mat->set_shader_parameter("has_backlight", true);
	}
	// The leaves' own roughness and per-tree crown tone (TreeGenerator's leaf shader, or a BaseMaterial3D's roughness).
	const Ref<Material> leaf = p_leaves->surface_get_material(0);
	const Ref<BaseMaterial3D> leaf_std = leaf;
	const Ref<ShaderMaterial> leaf_sm = leaf;
	float roughness = 0.8f;
	if (leaf_std.is_valid()) {
		roughness = leaf_std->get_roughness();
	} else if (leaf_sm.is_valid()) {
		roughness = param_float(leaf_sm, SNAME("roughness"), roughness);
	}
	mat->set_shader_parameter("roughness", roughness);
	mat->set_shader_parameter("crown_tint_variation", p_tint);
	return mat;
}

bool PlantGenerator::add_ray_planes(const Ref<ArrayMesh> &p_mesh, int p_size) {
	ERR_FAIL_COND_V(p_mesh.is_null(), false);
	if (p_mesh->get_parts().is_empty()) {
		return false;
	}
	// The parts alone: the mesh's own surfaces (a tree's trunk and limbs) stay traced as they are.
	Ref<ArrayMesh> parts_only;
	parts_only.instantiate();
	parts_only->set_parts(p_mesh->get_parts());
	const Ref<ArrayMesh> flat = flatten_parts(parts_only);
	if (flat.is_null() || flat->get_surface_count() == 0 || !can_make_impostor(flat)) {
		return false;
	}
	LocalVector<BakeSurface> surfaces;
	gather_bake_surfaces(flat, surfaces);
	ERR_FAIL_COND_V(surfaces.is_empty(), false);
	const int size = CLAMP(p_size, 16, 1024);
	constexpr int SS = 4; // Samples per texel side.
	const int hi = size * SS;

	AABB box = flat->get_aabb();
	box = box.grow(MAX(box.get_longest_axis_size(), 0.01f) * 0.5f / size); // half a texel of margin
	const Vector3 centre = box.get_center();
	const Vector3 half = box.size * 0.5f;

	// Plane k: normal n, right r and up u with n = r x u, so a tangent r with binormal u (w = 1) unpacks the normal map.
	const Vector3 axes_n[3] = { Vector3(1, 0, 0), Vector3(0, 1, 0), Vector3(0, 0, 1) };
	const Vector3 axes_r[3] = { Vector3(0, 0, -1), Vector3(1, 0, 0), Vector3(1, 0, 0) };
	const Vector3 axes_u[3] = { Vector3(0, 1, 0), Vector3(0, 0, -1), Vector3(0, 1, 0) };

	const int atlas_w = size * 3;
	bool any_back = false;
	for (const BakeSurface &s : surfaces) {
		any_back = any_back || s.back != Vector3() || s.backlight.is_valid();
	}
	static const uint8_t bayer[16] = { 0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5 };

	// The crown's own shade. Traced, the shoots shade each other through the whole crown, while three planes through
	// its centre shade each other only where a ray crosses another plane, so baked with the leaves' albedo alone the
	// planes came out brighter than the shoots (lavapipe, 7 beech: about a quarter, under sun and under sky alike). As
	// prefiltered occlusion for aggregate geometry (Lacewell et al. 2008), each texel carries the visibility its
	// leaves have among the shoots, along 13 directions over the sky (weighted by their cosine to the zenith), split
	// between the lights the face seen reflects (its own side) and those it lets through (the other side, its back
	// light). The planes' own visibility there (the other two planes' coverage along the same directions) is traced
	// again at render time, so the face takes the ratio of the two, not the leaves' visibility itself (which would
	// count the planes' shade twice).
	CrownLight crown;
	crown.build(surfaces, centre, half, SNAME("Bake plant ray planes"));
	const Vector3 *dirs = crown.dirs;
	auto leaf_lit = [&](const Vector3 &p_q, int p_d) {
		return crown.leaf_lit(p_q, p_d);
	};
	// Per side of each plane (0: seen from +n, its front faces; 1: from -n) and texel: the leaves seen from that side
	// (albedo, normal, back light), their visibility to the lights the side reflects (its own half of the sky) and
	// transmits (the other half), and the leaf coverage (the same from either side).
	const int texels = size * size;
	const int layers = 6 * texels;
	LocalVector<Vector3> t_albedo;
	LocalVector<Vector3> t_normal;
	LocalVector<Vector3> t_back;
	LocalVector<float> t_vis_refl;
	LocalVector<float> t_vis_trans;
	LocalVector<float> t_cov;
	t_albedo.resize(layers);
	t_normal.resize(layers);
	t_back.resize(layers);
	t_vis_refl.resize(layers);
	t_vis_trans.resize(layers);
	t_cov.resize(3 * texels);
	for (int i = 0; i < layers; i++) {
		t_albedo[i] = Vector3();
		t_normal[i] = Vector3();
		t_back[i] = Vector3();
		t_vis_refl[i] = 1.0f;
		t_vis_trans[i] = 1.0f;
	}
	for (int i = 0; i < 3 * texels; i++) {
		t_cov[i] = 0.0f;
	}
	auto plane_half = [&](uint32_t p_k, float &r_hr, float &r_hu) {
		r_hr = MAX(Math::abs(half.dot(axes_r[p_k])), 1e-4f);
		r_hu = MAX(Math::abs(half.dot(axes_u[p_k])), 1e-4f);
	};

	auto bake_plane = [&](uint32_t p_k) {
		const Vector3 r = axes_r[p_k];
		const Vector3 u = axes_u[p_k];
		float hr, hu;
		plane_half(p_k, hr, hu);
		LocalVector<BakeSample> samples;
		samples.resize(hi * hi);
		LocalVector<Vector3> back_samples;
		back_samples.resize(hi * hi);
		for (int side = 0; side < 2; side++) {
			// Toward the viewer of this side: the leaves nearest it.
			const Vector3 n = side == 0 ? axes_n[p_k] : -axes_n[p_k];
			for (BakeSample &b : samples) {
				b = BakeSample();
			}
			auto project = [&](const Vector3 &p_v) {
				const Vector3 q = p_v - centre;
				return Vector3((q.dot(r) / hr * 0.5f + 0.5f) * hi, (0.5f - q.dot(u) / hu * 0.5f) * hi, q.dot(n));
			};
			for (const BakeSurface &s : surfaces) {
				for (int t = 0; t + 2 < s.indices.size(); t += 3) {
					const int i0 = s.indices[t];
					const int i1 = s.indices[t + 1];
					const int i2 = s.indices[t + 2];
					const Vector3 a = project(s.verts[i0]);
					const Vector3 b = project(s.verts[i1]);
					const Vector3 c = project(s.verts[i2]);
					const float area = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
					if (Math::abs(area) < 1e-12f) {
						continue;
					}
					const int x0 = MAX(int(Math::floor(MIN(a.x, MIN(b.x, c.x)))), 0);
					const int x1 = MIN(int(Math::ceil(MAX(a.x, MAX(b.x, c.x)))), hi - 1);
					const int y0 = MAX(int(Math::floor(MIN(a.y, MIN(b.y, c.y)))), 0);
					const int y1 = MIN(int(Math::ceil(MAX(a.y, MAX(b.y, c.y)))), hi - 1);
					for (int y = y0; y <= y1; y++) {
						for (int x = x0; x <= x1; x++) {
							const float px = x + 0.5f;
							const float py = y + 0.5f;
							const float w0 = ((b.x - px) * (c.y - py) - (b.y - py) * (c.x - px)) / area;
							const float w1 = ((c.x - px) * (a.y - py) - (c.y - py) * (a.x - px)) / area;
							const float w2 = 1.0f - w0 - w1;
							if (w0 < 0.0f || w1 < 0.0f || w2 < 0.0f) {
								continue;
							}
							const float z = a.z * w0 + b.z * w1 + c.z * w2;
							BakeSample &out = samples[y * hi + x];
							if (z <= out.depth) {
								continue;
							}
							const float ign = 0.06711056f * px + 0.00583715f * py;
							const float ign2 = 52.9829189f * (ign - Math::floor(ign));
							BakeSample hit;
							if (!shade(s, Vector3(w0, w1, w2), i0, i1, i2, n, layer_dither(ign2, t), hit)) {
								continue;
							}
							hit.depth = z;
							out = hit;
							back_samples[y * hi + x] = hit.albedo * hit.back; // light through; over the albedo below, as BACKLIGHT is
						}
					}
				}
			}
			for (int y = 0; y < size; y++) {
				for (int x = 0; x < size; x++) {
					Vector3 alb;
					Vector3 nrm;
					Vector3 back;
					float lit_refl = 0.0f;
					float lit_trans = 0.0f;
					int hits = 0;
					for (int sy = 0; sy < SS; sy++) {
						for (int sx = 0; sx < SS; sx++) {
							const int si = (y * SS + sy) * hi + x * SS + sx;
							const BakeSample &b = samples[si];
							if (b.depth <= -1e29f) {
								continue;
							}
							alb += b.albedo;
							nrm += b.normal;
							back += back_samples[si];
							// The leaf: the sample's place on the plane, out along this side's normal to its depth.
							const float qr = ((x * SS + sx + 0.5f) / hi - 0.5f) * 2.0f * hr;
							const float qu = (0.5f - (y * SS + sy + 0.5f) / hi) * 2.0f * hu;
							const Vector3 q = r * qr + u * qu + n * b.depth;
							for (int d = 0; d < 13; d++) {
								if (!leaf_lit(q, d)) {
									continue;
								}
								lit_refl += crown.side_weight(d, b.normal);
								lit_trans += crown.through_weight(d, b.normal);
							}
							hits++;
						}
					}
					if (hits == 0) {
						continue;
					}
					const int ti = (side * 3 + p_k) * texels + y * size + x;
					t_albedo[ti] = alb / float(hits);
					t_back[ti] = back / alb.maxf(1e-6f);
					t_normal[ti] = nrm;
					t_vis_refl[ti] = lit_refl / float(hits);
					t_vis_trans[ti] = lit_trans / float(hits);
					if (side == 0) {
						t_cov[p_k * texels + y * size + x] = float(hits) / float(SS * SS);
					}
				}
			}
		}
	};
	WorkerThreadPool::GroupID group = WorkerThreadPool::get_singleton()->add_native_group_task(&call_frame<decltype(bake_plane)>, &bake_plane, 3, -1, true, SNAME("Bake plant ray planes"));
	WorkerThreadPool::get_singleton()->wait_for_group_task_completion(group);

	// The planes' own visibility at a point of plane k along a direction: through the other two planes' leaf coverage
	// (the two-state alpha keeps the coverage on average).
	auto planes_trans = [&](uint32_t p_k, const Vector3 &p_q, int p_d) {
		float trans = 1.0f;
		for (uint32_t j = 0; j < 3; j++) {
			if (j == p_k) {
				continue;
			}
			const float dn = dirs[p_d].dot(axes_n[j]);
			if (Math::abs(dn) < 1e-5f) {
				continue;
			}
			const float t = -p_q.dot(axes_n[j]) / dn;
			if (t <= 0.0f) {
				continue;
			}
			const Vector3 h = p_q + dirs[p_d] * t;
			float hr, hu;
			plane_half(j, hr, hu);
			const float cr = h.dot(axes_r[j]) / hr;
			const float cu = h.dot(axes_u[j]) / hu;
			if (Math::abs(cr) >= 1.0f || Math::abs(cu) >= 1.0f) {
				continue;
			}
			const int tx = CLAMP(int((cr * 0.5f + 0.5f) * size), 0, size - 1);
			const int ty = CLAMP(int((0.5f - cu * 0.5f) * size), 0, size - 1);
			trans *= 1.0f - t_cov[j * texels + ty * size + tx];
		}
		return trans;
	};

	// The atlas: the three planes side by side, the faces seen from +n over those seen from -n.
	const int atlas_h = size * 2;
	Vector<uint8_t> albedo_data;
	Vector<uint8_t> normal_data;
	Vector<uint8_t> back_data;
	albedo_data.resize(atlas_w * atlas_h * 4);
	normal_data.resize(atlas_w * atlas_h * 4);
	back_data.resize(atlas_w * atlas_h * 4);
	memset(albedo_data.ptrw(), 0, albedo_data.size());
	memset(back_data.ptrw(), 0, back_data.size());
	uint8_t *ad_ptr = albedo_data.ptrw();
	uint8_t *nd_ptr = normal_data.ptrw();
	uint8_t *bd_ptr = back_data.ptrw();
	for (int i = 0; i < normal_data.size(); i += 4) {
		nd_ptr[i] = 128;
		nd_ptr[i + 1] = 128;
		nd_ptr[i + 2] = 255;
		nd_ptr[i + 3] = 255;
	}
	auto to_srgb8 = [](float p_v) {
		return uint8_t(Math::round(linear_to_srgb(CLAMP(p_v, 0.0f, 1.0f)) * 255.0f));
	};
	for (uint32_t k = 0; k < 3; k++) {
		const Vector3 r = axes_r[k];
		const Vector3 u = axes_u[k];
		float hr, hu;
		plane_half(k, hr, hu);
		for (int y = 0; y < size; y++) {
			for (int x = 0; x < size; x++) {
				const float coverage = t_cov[k * texels + y * size + x];
				if (coverage <= 0.0f) {
					continue;
				}
				const float qr = ((x + 0.5f) / size - 0.5f) * 2.0f * hr;
				const float qu = (0.5f - (y + 0.5f) / size) * 2.0f * hu;
				const Vector3 q = r * qr + u * qu;
				float trans[CrownLight::DIRS]; // the planes' visibility along each direction
				for (int d = 0; d < CrownLight::DIRS; d++) {
					trans[d] = planes_trans(k, q, d);
				}
				const float threshold = (bayer[(y & 3) * 4 + (x & 3)] + 0.5f) / 16.0f;
				for (int side = 0; side < 2; side++) {
					const int ti = (side * 3 + k) * texels + y * size + x;
					const Vector3 n = side == 0 ? axes_n[k] : -axes_n[k];
					const Vector3 nt = t_normal[ti].length_squared() > 1e-12f ? t_normal[ti].normalized() : n;
					// The light the side reflects and the light through it, each over the directions the material takes it
					// from, about the normal it is drawn with. A side with no sky (a horizontal plane's underside) keeps
					// the leaves as they are.
					float own_refl = 0.0f;
					float own_trans = 0.0f;
					float sky_refl = 0.0f;
					for (int d = 0; d < CrownLight::DIRS; d++) {
						own_refl += crown.side_weight(d, nt) * trans[d];
						own_trans += crown.through_weight(d, nt) * trans[d];
						sky_refl += crown.side_weight(d, nt);
					}
					const float ratio_refl = sky_refl > 1e-6f ? CLAMP(t_vis_refl[ti] / MAX(own_refl, 1e-3f), 0.0f, 4.0f) : 1.0f;
					const float ratio_trans = CLAMP(t_vis_trans[ti] / MAX(own_trans, 1e-3f), 0.0f, 4.0f);
					// Plain ratios: the light the leaves pass on to each other is traced between the planes, as between leaves.
					const Vector3 alb = t_albedo[ti] * ratio_refl;
					// Over the albedo written above, whose own ratio comes out again: the light through takes its side's alone.
					const Vector3 back = t_back[ti] * (ratio_trans / MAX(ratio_refl, 1e-3f) / RAY_BACK_MAX);
					const int64_t o = (int64_t(side * size + y) * atlas_w + k * size + x) * 4;
					uint8_t *ad = ad_ptr + o;
					ad[0] = to_srgb8(alb.x);
					ad[1] = to_srgb8(alb.y);
					ad[2] = to_srgb8(alb.z);
					ad[3] = coverage > threshold ? 255 : 0;
					// Tangent space of the face seen: the back face's normal is -n, its tangent and binormal stay.
					uint8_t *nd = nd_ptr + o;
					nd[0] = uint8_t(Math::round(CLAMP(nt.dot(r) * 0.5f + 0.5f, 0.0f, 1.0f) * 255.0f));
					nd[1] = uint8_t(Math::round(CLAMP(nt.dot(u) * 0.5f + 0.5f, 0.0f, 1.0f) * 255.0f));
					nd[2] = uint8_t(Math::round(CLAMP(nt.dot(n) * 0.5f + 0.5f, 0.0f, 1.0f) * 255.0f));
					uint8_t *bd = bd_ptr + o;
					bd[0] = to_srgb8(back.x);
					bd[1] = to_srgb8(back.y);
					bd[2] = to_srgb8(back.z);
					bd[3] = 255;
				}
			}
		}
	}

	// The error: the parts' area-weighted mean distance to their nearest plane.
	double weighted = 0.0;
	double total = 0.0;
	for (const BakeSurface &s : surfaces) {
		for (int t = 0; t + 2 < s.indices.size(); t += 3) {
			const Vector3 a = s.verts[s.indices[t]];
			const Vector3 b = s.verts[s.indices[t + 1]];
			const Vector3 c = s.verts[s.indices[t + 2]];
			const float area = (b - a).cross(c - a).length() * 0.5f;
			const Vector3 q = (a + b + c) / 3.0f - centre;
			weighted += double(area) * MIN(Math::abs(q.x), MIN(Math::abs(q.y), Math::abs(q.z)));
			total += area;
		}
	}
	const float error = total > 0.0 ? float(weighted / total) : 0.0f;
	if (error <= 0.0f) {
		return false;
	}

	float tint = 0.0f;
	for (const BakeSurface &s : surfaces) {
		tint = MAX(tint, s.tint);
	}
	const Ref<ShaderMaterial> mat = _ray_proxy_material(flat, tint, any_back, atlas_w, size * 2, albedo_data, normal_data, back_data);

	PackedVector3Array verts;
	PackedVector3Array normals;
	PackedFloat32Array tangents;
	PackedVector2Array uvs;
	PackedInt32Array indices;
	for (int k = 0; k < 3; k++) {
		const Vector3 r = axes_r[k] * Math::abs(half.dot(axes_r[k]));
		const Vector3 u = axes_u[k] * Math::abs(half.dot(axes_u[k]));
		const int base = verts.size();
		const Vector3 corners[4] = { centre - r + u, centre + r + u, centre + r - u, centre - r - u };
		const Vector2 corner_uv[4] = { Vector2(k, 0), Vector2(k + 1, 0), Vector2(k + 1, 1), Vector2(k, 1) };
		for (int c = 0; c < 4; c++) {
			verts.push_back(corners[c]);
			normals.push_back(axes_n[k]);
			uvs.push_back(Vector2(corner_uv[c].x / 3.0f, corner_uv[c].y * 0.5f)); // the front faces' row
			tangents.push_back(axes_r[k].x);
			tangents.push_back(axes_r[k].y);
			tangents.push_back(axes_r[k].z);
			tangents.push_back(1.0f);
		}
		// Godot's front faces wind clockwise seen from the front (+n).
		const int tri[6] = { 0, 1, 2, 0, 2, 3 };
		for (int t = 0; t < 6; t++) {
			indices.push_back(base + tri[t]);
		}
	}
	Array arrays;
	arrays.resize(Mesh::ARRAY_MAX);
	arrays[Mesh::ARRAY_VERTEX] = verts;
	arrays[Mesh::ARRAY_NORMAL] = normals;
	arrays[Mesh::ARRAY_TANGENT] = tangents;
	arrays[Mesh::ARRAY_TEX_UV] = uvs;
	arrays[Mesh::ARRAY_INDEX] = indices;
	Ref<ArrayMesh> planes;
	planes.instantiate();
	planes->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays);
	planes->surface_set_material(0, mat);
	planes->surface_set_name(0, "ray_planes");
	p_mesh->set_ray_planes(planes);
	p_mesh->set_ray_planes_error(error);
	return true;
}

// Step 5d of docs/ideas/mega-geometry-forest.md (items 6-7): the level between a plant's parts and its three planes.
// The RTX Mega Geometry forest demo (nvpro-samples/vk_forest_ray_tracing, libs/ommlod) splits each plant's triangles
// into an OBB tree (principal axes, surface-area split) whose leaves are about targetOmmScale (5 in the demo) times the
// level's error across, and stands three crossed cards in each leaf whose opacity micromaps cut the leaves out. Here
// ommlod cuts the tree (its quads, one per pair of the leaf's axes), and each leaf's three cards are baked as
// add_ray_planes() bakes a crown's: the nearest leaf's albedo, normal and back light from either side, the two-state
// coverage the runtime micromap bake reads, and the leaves' own shade among the shoots over the cards' shade among
// themselves (Lacewell et al. 2008's prefiltered occlusion), so a card shades as the leaves it stands for.
bool PlantGenerator::add_ray_cards(const Ref<ArrayMesh> &p_mesh, float p_error, int p_atlas_size) {
	ERR_FAIL_COND_V(p_mesh.is_null(), false);
	ERR_FAIL_COND_V(!(p_error > 0.0f), false);
	if (p_mesh->get_parts().is_empty()) {
		return false;
	}
	Ref<ArrayMesh> parts_only;
	parts_only.instantiate();
	parts_only->set_parts(p_mesh->get_parts());
	const Ref<ArrayMesh> flat = flatten_parts(parts_only);
	if (flat.is_null() || flat->get_surface_count() == 0 || !can_make_impostor(flat)) {
		return false;
	}
	LocalVector<BakeSurface> surfaces;
	gather_bake_surfaces(flat, surfaces);
	ERR_FAIL_COND_V(surfaces.is_empty(), false);
	// 0: 2048 where this build can block-compress the atlases (_ray_proxy_material(): BC7 is a quarter of RGBA8, so
	// 2048 costs what 1024 did uncompressed and halves the texel), else 1024.
	const int atlas_w = CLAMP(p_atlas_size > 0 ? p_atlas_size : (scan_texture_have_bc7() ? 2048 : 1024), 64, 8192);

	// The shoots: each flat surface is one part's surface repeated at every record (flatten_parts()), unit_tris
	// triangles a record.
	LocalVector<uint32_t> unit_tris;
	{
		const TypedArray<MultiMesh> parts = p_mesh->get_parts();
		for (int k = 0; k < parts.size(); k++) {
			const Ref<MultiMesh> mm = parts[k];
			const Ref<Mesh> pm = mm.is_valid() ? mm->get_mesh() : Ref<Mesh>();
			if (pm.is_null() || mm->get_transform_format() != MultiMesh::TRANSFORM_3D || mm->get_instance_count() == 0) {
				continue;
			}
			for (int si = 0; si < pm->get_surface_count(); si++) {
				const Array a = pm->surface_get_arrays(si);
				const PackedInt32Array pi = a[Mesh::ARRAY_INDEX];
				if (!PackedVector3Array(a[Mesh::ARRAY_VERTEX]).is_empty()) {
					unit_tris.push_back(uint32_t(pi.size() / 3));
				}
			}
		}
	}
	ERR_FAIL_COND_V(unit_tris.size() != surfaces.size(), false);
	// The OBB tree over the shoots, not every leaf triangle (a beech's 7 million took ommlod 17 s on four cores, all on
	// one): each shoot stands in by SAMPLES of its triangles spread over it, and goes whole to the leaf most of them
	// land in. A shoot is a fraction of a leaf (leaves five times the error across), so leaves stay as ommlod cuts them.
	constexpr uint32_t SAMPLES = 4;
	LocalVector<LocalVector<float>> positions;
	LocalVector<LocalVector<uint32_t>> tri_indices;
	LocalVector<ommlod_MeshDesc> meshes;
	LocalVector<ommlod_OmmSourceEntry> sources;
	positions.resize(surfaces.size());
	tri_indices.resize(surfaces.size());
	uint32_t source_tris = 0;
	for (uint32_t s = 0; s < surfaces.size(); s++) {
		const BakeSurface &bs = surfaces[s];
		positions[s].resize(bs.verts.size() * 3);
		for (int v = 0; v < bs.verts.size(); v++) {
			positions[s][v * 3 + 0] = float(bs.verts[v].x);
			positions[s][v * 3 + 1] = float(bs.verts[v].y);
			positions[s][v * 3 + 2] = float(bs.verts[v].z);
		}
		const uint32_t tris = bs.indices.size() / 3;
		const uint32_t unit = MAX(unit_tris[s], 1u);
		ERR_FAIL_COND_V(tris % unit != 0, false);
		const uint32_t samples = MIN(unit, SAMPLES);
		for (uint32_t first = 0; first < tris; first += unit) {
			for (uint32_t k = 0; k < samples; k++) {
				const uint32_t tri = first + (k * unit + unit / 2) / samples;
				for (int c = 0; c < 3; c++) {
					tri_indices[s].push_back(uint32_t(bs.indices[tri * 3 + c]));
				}
			}
		}
		source_tris += tris;
		ommlod_MeshDesc desc = {};
		desc.vertexPositions = positions[s].ptr();
		desc.vertexCount = bs.verts.size();
		desc.vertexPositionsStride = sizeof(float) * 3;
		desc.indices = tri_indices[s].ptr();
		desc.triangleCount = tri_indices[s].size() / 3;
		meshes.push_back(desc);
		ommlod_OmmSourceEntry entry = {};
		entry.meshIndex = s;
		sources.push_back(entry);
	}
	if (source_tris == 0) {
		return false;
	}
	ommlod_OmmOptions options = ommlod_getDefaultOmmOptions();
	options.targetError = p_error;
	options.targetOmmScale = 5.0f; // The demo's (kOmmScale): leaves five times the error across.
	options.flags = ommlod_OmmFlagQuad; // Every leaf baked (the cards' own triangles are the point here, not bytes).
	ommlod_OmmResult result = {};
	if (ommlod_createOmmProxies(&result, meshes.ptr(), meshes.size(), sources.ptr(), sources.size(), &options) != 0 || result.ommCount == 0) {
		ommlod_destroyOmmResult(&result);
		return false;
	}
	// The leaves' axes, from their quads: per leaf six card triangles in emission order, two per quad, the quads over
	// the leaf's axes (x, y), (x, z), (y, z), a quad's first triangle running (-x -y), (+x -y), (+x +y).
	uint32_t groups = 0;
	for (size_t i = 0; i < result.ommCount; i++) {
		groups = MAX(groups, result.ommDescs[i].groupIndex + 1);
	}
	struct Leaf {
		Vector3 axis[3];
		uint32_t quads = 0;
		Vector3 centre;
		Vector3 half;
		LocalVector<Vector2i> tris; // (surface, first index)
	};
	LocalVector<Leaf> leaves;
	leaves.resize(groups);
	auto out_vertex = [&](uint32_t p_tri, int p_corner) {
		const uint32_t v = result.indices[p_tri * 3 + p_corner];
		return Vector3(result.vertexPositions[v * 3], result.vertexPositions[v * 3 + 1], result.vertexPositions[v * 3 + 2]);
	};
	for (size_t i = 0; i < result.ommCount; i++) {
		const ommlod_OmmDesc &d = result.ommDescs[i];
		Leaf &leaf = leaves[d.groupIndex];
		const uint32_t q = leaf.quads++;
		if (q != 0 && q != 2) {
			continue; // A quad's second triangle.
		}
		const Vector3 a = out_vertex(d.geometryTriangleIndex, 0);
		const Vector3 b = out_vertex(d.geometryTriangleIndex, 1);
		const Vector3 c = out_vertex(d.geometryTriangleIndex, 2);
		if (q == 0) {
			leaf.axis[0] = (b - a).normalized();
			leaf.axis[1] = (c - b).normalized();
		} else {
			leaf.axis[2] = (c - b).normalized();
		}
	}
	for (uint32_t s = 0, sample = 0; s < surfaces.size(); s++) {
		const uint32_t tris = surfaces[s].indices.size() / 3;
		const uint32_t unit = MAX(unit_tris[s], 1u);
		const uint32_t samples = MIN(unit, SAMPLES);
		for (uint32_t first = 0; first < tris; first += unit, sample += samples) {
			// The leaf most of the shoot's samples land in (the first of them on a tie).
			uint32_t best = UINT32_MAX;
			uint32_t best_votes = 0;
			for (uint32_t k = 0; k < samples; k++) {
				const uint32_t g = result.perSourceTriangleGroup[sample + k];
				uint32_t votes = 0;
				for (uint32_t j = 0; j < samples; j++) {
					votes += result.perSourceTriangleGroup[sample + j] == g ? 1 : 0;
				}
				if (g < groups && votes > best_votes) {
					best = g;
					best_votes = votes;
				}
			}
			if (best == UINT32_MAX) {
				continue;
			}
			for (uint32_t t = first; t < first + unit; t++) {
				leaves[best].tris.push_back(Vector2i(s, t * 3));
			}
		}
	}
	ommlod_destroyOmmResult(&result);

	// Each leaf's box on its axes, fitted to its own triangles (right-handed: z = x cross y, as the tree's quads are).
	uint32_t kept_leaves = 0;
	for (Leaf &leaf : leaves) {
		if (leaf.tris.is_empty() || leaf.quads != 6) {
			leaf.tris.clear();
			continue;
		}
		leaf.axis[2] = leaf.axis[0].cross(leaf.axis[1]).normalized();
		leaf.axis[1] = leaf.axis[2].cross(leaf.axis[0]).normalized();
		Vector3 lo(1e30f, 1e30f, 1e30f);
		Vector3 hi(-1e30f, -1e30f, -1e30f);
		for (const Vector2i &tri : leaf.tris) {
			const BakeSurface &bs = surfaces[tri.x];
			for (int c = 0; c < 3; c++) {
				const Vector3 v = bs.verts[bs.indices[tri.y + c]];
				const Vector3 l(v.dot(leaf.axis[0]), v.dot(leaf.axis[1]), v.dot(leaf.axis[2]));
				lo = lo.min(l);
				hi = hi.max(l);
			}
		}
		const Vector3 mid = (lo + hi) * 0.5f;
		leaf.centre = leaf.axis[0] * mid.x + leaf.axis[1] * mid.y + leaf.axis[2] * mid.z;
		leaf.half = ((hi - lo) * 0.5f).max(Vector3(1e-4f, 1e-4f, 1e-4f));
		kept_leaves++;
	}
	// Six triangles a leaf: worth a level only where they trace under half of the parts' triangles.
	if (kept_leaves == 0 || kept_leaves * 6 * 2 > source_tris) {
		return false;
	}

	// The cards: plane k of a leaf has normal axis k, right r and up u with n = r x u (the planes' convention, so a
	// tangent r with binormal u unpacks the normal map).
	struct Card {
		uint32_t leaf = 0;
		Vector3 n, r, u;
		float hr = 0.0f, hu = 0.0f;
		int w = 0, h = 0; // texels
		int x = 0, y = 0; // the front face's texels in the atlas (the back face's are Hf lower)
	};
	LocalVector<Card> cards;
	double area = 0.0;
	for (uint32_t l = 0; l < leaves.size(); l++) {
		const Leaf &leaf = leaves[l];
		if (leaf.tris.is_empty()) {
			continue;
		}
		const float hs[3] = { float(leaf.half.x), float(leaf.half.y), float(leaf.half.z) };
		for (int k = 0; k < 3; k++) {
			Card c;
			c.leaf = l;
			c.n = leaf.axis[k];
			c.r = leaf.axis[(k + 1) % 3];
			c.u = leaf.axis[(k + 2) % 3];
			c.hr = hs[(k + 1) % 3];
			c.hu = hs[(k + 2) % 3];
			area += 4.0 * c.hr * c.hu;
			cards.push_back(c);
		}
	}
	// The texel: a pixel where the cards are first taken (their error under RAY_PLANES_PIXELS = 4 pixels, MeshStorage::
	// ray_planes_take()), coarser only if the front faces would overflow three quarters of the atlas' upper half; then
	// shelves of tiles, tallest first, a gutter of G texels round each.
	constexpr int G = 2;
	float texel = MAX(p_error * 0.25f, float(Math::sqrt(area / (0.75 * atlas_w * atlas_w * 0.5))));
	LocalVector<uint32_t> order;
	order.resize(cards.size());
	int front_h = 0;
	for (int attempt = 0; attempt < 16; attempt++) {
		for (Card &c : cards) {
			c.w = MAX(2, int(Math::ceil(2.0f * c.hr / texel)));
			c.h = MAX(2, int(Math::ceil(2.0f * c.hu / texel)));
		}
		for (uint32_t i = 0; i < order.size(); i++) {
			order[i] = i;
		}
		struct TallerFirst {
			const Card *cards = nullptr;
			bool operator()(uint32_t a, uint32_t b) const { return cards[a].h > cards[b].h || (cards[a].h == cards[b].h && a < b); }
		};
		SortArray<uint32_t, TallerFirst> sorter;
		sorter.compare.cards = cards.ptr();
		sorter.sort(order.ptr(), order.size());
		int x = 0, y = 0, shelf = 0;
		bool fits = true;
		for (uint32_t i : order) {
			Card &c = cards[i];
			const int tw = c.w + 2 * G;
			if (tw > atlas_w) {
				fits = false;
				break;
			}
			if (x + tw > atlas_w) {
				y += shelf;
				x = 0;
				shelf = 0;
			}
			c.x = x + G;
			c.y = y + G;
			x += tw;
			shelf = MAX(shelf, c.h + 2 * G);
		}
		front_h = (y + shelf + 3) & ~3;
		if (fits && front_h <= atlas_w / 2) {
			break;
		}
		texel *= 1.15f;
		front_h = 0;
	}
	ERR_FAIL_COND_V_MSG(front_h == 0, false, "The plant's ray cards don't fit their atlas.");
	const int atlas_h = front_h * 2;

	AABB box = flat->get_aabb();
	CrownLight crown;
	crown.build(surfaces, box.get_center(), box.size * 0.5f, SNAME("Bake plant ray cards"));

	// Per card and side, each texel: as add_ray_planes() bakes a plane, with the leaf's triangles only.
	constexpr int SS = 4;
	LocalVector<uint32_t> card_first; // first texel of a card's front face in the per-texel arrays (back face after it)
	card_first.resize(cards.size());
	uint32_t texels = 0;
	for (uint32_t i = 0; i < cards.size(); i++) {
		card_first[i] = texels;
		texels += uint32_t(cards[i].w * cards[i].h) * 2;
	}
	LocalVector<Vector3> t_albedo;
	LocalVector<Vector3> t_normal;
	LocalVector<Vector3> t_back;
	LocalVector<float> t_vis_refl;
	LocalVector<float> t_vis_trans;
	LocalVector<float> t_cov;
	t_albedo.resize(texels);
	t_normal.resize(texels);
	t_back.resize(texels);
	t_vis_refl.resize(texels);
	t_vis_trans.resize(texels);
	t_cov.resize(texels / 2 + 1);
	auto bake_card = [&](uint32_t p_i) {
		const Card &card = cards[p_i];
		const Leaf &leaf = leaves[card.leaf];
		const int hw = card.w * SS;
		const int hh = card.h * SS;
		LocalVector<BakeSample> samples;
		samples.resize(hw * hh);
		LocalVector<Vector3> back_samples;
		back_samples.resize(hw * hh);
		const int face = card.w * card.h;
		const uint32_t cov_first = card_first[p_i] / 2;
		for (int i = 0; i < face; i++) {
			t_cov[cov_first + i] = 0.0f;
		}
		for (int side = 0; side < 2; side++) {
			const Vector3 n = side == 0 ? card.n : -card.n;
			for (BakeSample &b : samples) {
				b = BakeSample();
			}
			auto project = [&](const Vector3 &p_v) {
				const Vector3 q = p_v - leaf.centre;
				return Vector3((q.dot(card.r) / card.hr * 0.5f + 0.5f) * hw, (0.5f - q.dot(card.u) / card.hu * 0.5f) * hh, q.dot(n));
			};
			for (const Vector2i &tri : leaf.tris) {
				const BakeSurface &s = surfaces[tri.x];
				const int i0 = s.indices[tri.y];
				const int i1 = s.indices[tri.y + 1];
				const int i2 = s.indices[tri.y + 2];
				const Vector3 a = project(s.verts[i0]);
				const Vector3 b = project(s.verts[i1]);
				const Vector3 c = project(s.verts[i2]);
				const float tri_area = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
				if (Math::abs(tri_area) < 1e-12f) {
					continue;
				}
				const int x0 = MAX(int(Math::floor(MIN(a.x, MIN(b.x, c.x)))), 0);
				const int x1 = MIN(int(Math::ceil(MAX(a.x, MAX(b.x, c.x)))), hw - 1);
				const int y0 = MAX(int(Math::floor(MIN(a.y, MIN(b.y, c.y)))), 0);
				const int y1 = MIN(int(Math::ceil(MAX(a.y, MAX(b.y, c.y)))), hh - 1);
				for (int y = y0; y <= y1; y++) {
					for (int x = x0; x <= x1; x++) {
						const float px = x + 0.5f;
						const float py = y + 0.5f;
						const float w0 = ((b.x - px) * (c.y - py) - (b.y - py) * (c.x - px)) / tri_area;
						const float w1 = ((c.x - px) * (a.y - py) - (c.y - py) * (a.x - px)) / tri_area;
						const float w2 = 1.0f - w0 - w1;
						if (w0 < 0.0f || w1 < 0.0f || w2 < 0.0f) {
							continue;
						}
						const float z = a.z * w0 + b.z * w1 + c.z * w2;
						BakeSample &out = samples[y * hw + x];
						if (z <= out.depth) {
							continue;
						}
						const float ign = 0.06711056f * px + 0.00583715f * py;
						const float ign2 = 52.9829189f * (ign - Math::floor(ign));
						BakeSample hit;
						if (!shade(s, Vector3(w0, w1, w2), i0, i1, i2, n, layer_dither(ign2, tri.y), hit)) {
							continue;
						}
						hit.depth = z;
						out = hit;
						back_samples[y * hw + x] = hit.albedo * hit.back; // light through; over the albedo below, as BACKLIGHT is
					}
				}
			}
			for (int y = 0; y < card.h; y++) {
				for (int x = 0; x < card.w; x++) {
					Vector3 alb;
					Vector3 nrm;
					Vector3 back;
					float lit_refl = 0.0f;
					float lit_trans = 0.0f;
					int hits = 0;
					for (int sy = 0; sy < SS; sy++) {
						for (int sx = 0; sx < SS; sx++) {
							const int si = (y * SS + sy) * hw + x * SS + sx;
							const BakeSample &b = samples[si];
							if (b.depth <= -1e29f) {
								continue;
							}
							alb += b.albedo;
							nrm += b.normal;
							back += back_samples[si];
							const float qr = ((x * SS + sx + 0.5f) / hw - 0.5f) * 2.0f * card.hr;
							const float qu = (0.5f - (y * SS + sy + 0.5f) / hh) * 2.0f * card.hu;
							const Vector3 q = leaf.centre + card.r * qr + card.u * qu + n * b.depth - crown.centre;
							for (int d = 0; d < CrownLight::DIRS; d++) {
								if (!crown.leaf_lit(q, d)) {
									continue;
								}
								lit_refl += crown.side_weight(d, b.normal);
								lit_trans += crown.through_weight(d, b.normal);
							}
							hits++;
						}
					}
					const uint32_t ti = card_first[p_i] + side * face + y * card.w + x;
					if (hits == 0) {
						t_albedo[ti] = Vector3();
						t_normal[ti] = Vector3();
						t_back[ti] = Vector3();
						t_vis_refl[ti] = 1.0f;
						t_vis_trans[ti] = 1.0f;
						continue;
					}
					t_albedo[ti] = alb / float(hits);
					t_back[ti] = back / alb.maxf(1e-6f);
					t_normal[ti] = nrm;
					t_vis_refl[ti] = lit_refl / float(hits);
					t_vis_trans[ti] = lit_trans / float(hits);
					if (side == 0) {
						t_cov[cov_first + y * card.w + x] = float(hits) / float(SS * SS);
					}
				}
			}
		}
	};
	WorkerThreadPool::GroupID group = WorkerThreadPool::get_singleton()->add_native_group_task(&call_frame<decltype(bake_card)>, &bake_card, cards.size(), -1, true, SNAME("Bake plant ray cards"));
	WorkerThreadPool::get_singleton()->wait_for_group_task_completion(group);

	static const uint8_t bayer[16] = { 0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5 };
	// A texel's two-state alpha: its coverage over the atlas' Bayer threshold (the same test the atlas' alpha keeps).
	auto opaque = [&](uint32_t p_i, int p_x, int p_y) {
		const Card &c = cards[p_i];
		const float threshold = (bayer[((c.y + p_y) & 3) * 4 + ((c.x + p_x) & 3)] + 0.5f) / 16.0f;
		return t_cov[card_first[p_i] / 2 + p_y * c.w + p_x] > threshold;
	};
	// The cards' own shade among themselves, as traced: every card's opaque texels drawn into a depth map along each
	// direction (the crown's maps' projection), and a card texel lit along one where no card lies above it.
	LocalVector<uint16_t> own_depth;
	own_depth.resize(crown.sm_depth.size());
	auto draw_cards = [&](uint32_t p_d) {
		const int sm_w = crown.sm_w[p_d];
		const int sm_h = crown.sm_h[p_d];
		uint16_t *depth = crown.map(own_depth, p_d);
		memset(depth, 0, sizeof(uint16_t) * sm_w * sm_h);
		for (uint32_t i = 0; i < cards.size(); i++) {
			const Card &c = cards[i];
			const Vector3 centre = leaves[c.leaf].centre;
			const Vector3 corner = crown.project(centre - c.r * c.hr + c.u * c.hu, p_d); // texel (0, 0)'s corner
			const Vector3 step_x = crown.project(centre + c.r * (2.0f * c.hr / c.w - c.hr) + c.u * c.hu, p_d) - corner;
			const Vector3 step_y = crown.project(centre - c.r * c.hr + c.u * (c.hu - 2.0f * c.hu / c.h), p_d) - corner;
			const float det = step_x.x * step_y.y - step_x.y * step_y.x;
			if (Math::abs(det) < 1e-9f) {
				continue; // Edge-on along this direction.
			}
			Vector3 lo = corner;
			Vector3 hi = corner;
			const Vector3 far_corners[3] = { corner + step_x * c.w, corner + step_y * c.h, corner + step_x * c.w + step_y * c.h };
			for (const Vector3 &v : far_corners) {
				lo = lo.min(v);
				hi = hi.max(v);
			}
			const int x0 = MAX(int(Math::floor(lo.x)), 0);
			const int x1 = MIN(int(Math::ceil(hi.x)), sm_w - 1);
			const int y0 = MAX(int(Math::floor(lo.y)), 0);
			const int y1 = MIN(int(Math::ceil(hi.y)), sm_h - 1);
			for (int y = y0; y <= y1; y++) {
				for (int x = x0; x <= x1; x++) {
					const float px = x + 0.5f - corner.x;
					const float py = y + 0.5f - corner.y;
					const float fx = (px * step_y.y - py * step_y.x) / det;
					const float fy = (step_x.x * py - step_x.y * px) / det;
					const int tx = int(Math::floor(fx));
					const int ty = int(Math::floor(fy));
					if (tx < 0 || ty < 0 || tx >= c.w || ty >= c.h || !opaque(i, tx, ty)) {
						continue;
					}
					const uint16_t z = crown.level(corner.z + step_x.z * fx + step_y.z * fy, p_d);
					uint16_t &out = depth[y * sm_w + x];
					out = MAX(out, z);
				}
			}
		}
	};
	group = WorkerThreadPool::get_singleton()->add_native_group_task(&call_frame<decltype(draw_cards)>, &draw_cards, CrownLight::DIRS, -1, true, SNAME("Bake plant ray cards"));
	WorkerThreadPool::get_singleton()->wait_for_group_task_completion(group);
	auto card_lit = [&](const Vector3 &p_q, int p_d) {
		const Vector3 p = crown.project(p_q + crown.centre, p_d);
		return p.z >= crown.top(own_depth, p, p_d) - crown.sm_bias[p_d];
	};

	// The atlas, as add_ray_planes()' (the faces seen from +n over those seen from -n), each tile's gutter its edge's
	// colour with no coverage, so filtering at a tile's edge reads its own leaves.
	Vector<uint8_t> albedo_data;
	Vector<uint8_t> normal_data;
	Vector<uint8_t> back_data;
	albedo_data.resize(atlas_w * atlas_h * 4);
	normal_data.resize(atlas_w * atlas_h * 4);
	back_data.resize(atlas_w * atlas_h * 4);
	memset(albedo_data.ptrw(), 0, albedo_data.size());
	memset(back_data.ptrw(), 0, back_data.size());
	uint8_t *ad_ptr = albedo_data.ptrw();
	uint8_t *nd_ptr = normal_data.ptrw();
	uint8_t *bd_ptr = back_data.ptrw();
	for (int i = 0; i < normal_data.size(); i += 4) {
		nd_ptr[i] = 128;
		nd_ptr[i + 1] = 128;
		nd_ptr[i + 2] = 255;
		nd_ptr[i + 3] = 255;
	}
	bool any_back = false;
	float tint = 0.0f;
	for (const BakeSurface &s : surfaces) {
		any_back = any_back || s.back != Vector3() || s.backlight.is_valid();
		tint = MAX(tint, s.tint);
	}
	auto to_srgb8 = [](float p_v) {
		return uint8_t(Math::round(linear_to_srgb(CLAMP(p_v, 0.0f, 1.0f)) * 255.0f));
	};
	auto write_card = [&](uint32_t p_i) {
		const Card &card = cards[p_i];
		const Vector3 centre = leaves[card.leaf].centre - crown.centre;
		const int face = card.w * card.h;
		// Each side's light over what the traced cards leave it, reflected and through: as add_ray_planes(), but one
		// ratio of the sums a side. A texel's own swings with the few directions, and the mean of such ratios lies above
		// the ratio of the means: single texels passed twice a leaf's light, and the crown half as much again.
		float card_ratio[2][2];
		for (int side = 0; side < 2; side++) {
			const Vector3 n = side == 0 ? card.n : -card.n;
			float leaf_refl = 0.0f;
			float leaf_trans = 0.0f;
			float own_refl = 0.0f;
			float own_trans = 0.0f;
			for (int y = 0; y < card.h; y++) {
				for (int x = 0; x < card.w; x++) {
					const float coverage = t_cov[card_first[p_i] / 2 + y * card.w + x];
					if (coverage <= 0.0f) {
						continue;
					}
					const uint32_t ti = card_first[p_i] + side * face + y * card.w + x;
					const Vector3 nt = t_normal[ti].length_squared() > 1e-12f ? t_normal[ti].normalized() : n;
					const float qr = ((x + 0.5f) / card.w - 0.5f) * 2.0f * card.hr;
					const float qu = (0.5f - (y + 0.5f) / card.h) * 2.0f * card.hu;
					const Vector3 q = centre + card.r * qr + card.u * qu;
					leaf_refl += coverage * t_vis_refl[ti];
					leaf_trans += coverage * t_vis_trans[ti];
					for (int d = 0; d < CrownLight::DIRS; d++) {
						if (card_lit(q, d)) {
							own_refl += coverage * crown.side_weight(d, nt);
							own_trans += coverage * crown.through_weight(d, nt);
						}
					}
				}
			}
			// Unlit both ways (a side facing down): the leaves as they are.
			card_ratio[side][0] = own_refl > 1e-6f ? CLAMP(leaf_refl / own_refl, 0.0f, 4.0f) : 1.0f;
			card_ratio[side][1] = own_trans > 1e-6f ? CLAMP(leaf_trans / own_trans, 0.0f, 4.0f) : 1.0f;
		}
		for (int y = 0; y < card.h; y++) {
			for (int x = 0; x < card.w; x++) {
				const float coverage = t_cov[card_first[p_i] / 2 + y * card.w + x];
				if (coverage <= 0.0f) {
					continue;
				}
				const bool alpha = opaque(p_i, x, y);
				for (int side = 0; side < 2; side++) {
					const uint32_t ti = card_first[p_i] + side * face + y * card.w + x;
					const Vector3 n = side == 0 ? card.n : -card.n;
					const Vector3 nrm = t_normal[ti];
					const Vector3 nt = nrm.length_squared() > 1e-12f ? nrm.normalized() : n;
					const Vector3 alb = t_albedo[ti] * card_ratio[side][0];
					// Over the albedo written above, whose own ratio comes out again: the light through takes its side's alone.
					const Vector3 back = t_back[ti] * (card_ratio[side][1] / MAX(card_ratio[side][0], 1e-3f) / RAY_BACK_MAX);
					const uint8_t albedo8[4] = { to_srgb8(alb.x), to_srgb8(alb.y), to_srgb8(alb.z), uint8_t(alpha ? 255 : 0) };
					const uint8_t normal8[4] = { uint8_t(Math::round(CLAMP(nt.dot(card.r) * 0.5f + 0.5f, 0.0f, 1.0f) * 255.0f)), uint8_t(Math::round(CLAMP(nt.dot(card.u) * 0.5f + 0.5f, 0.0f, 1.0f) * 255.0f)), uint8_t(Math::round(CLAMP(nt.dot(n) * 0.5f + 0.5f, 0.0f, 1.0f) * 255.0f)), 255 };
					const uint8_t back8[4] = { to_srgb8(back.x), to_srgb8(back.y), to_srgb8(back.z), 255 };
					// The texel, and along the tile's edges its gutter (colour only).
					const int gx0 = x == 0 ? -G : 0;
					const int gx1 = x == card.w - 1 ? G : 0;
					const int gy0 = y == 0 ? -G : 0;
					const int gy1 = y == card.h - 1 ? G : 0;
					for (int oy = gy0; oy <= gy1; oy++) {
						for (int ox = gx0; ox <= gx1; ox++) {
							const int64_t o = (int64_t(side * front_h + card.y + y + oy) * atlas_w + card.x + x + ox) * 4;
							const bool own_texel = ox == 0 && oy == 0;
							memcpy(ad_ptr + o, albedo8, 3);
							ad_ptr[o + 3] = own_texel ? albedo8[3] : 0;
							memcpy(nd_ptr + o, normal8, 4);
							memcpy(bd_ptr + o, back8, 4);
						}
					}
				}
			}
		}
	};
	group = WorkerThreadPool::get_singleton()->add_native_group_task(&call_frame<decltype(write_card)>, &write_card, cards.size(), -1, true, SNAME("Bake plant ray cards"));
	WorkerThreadPool::get_singleton()->wait_for_group_task_completion(group);

	// The error: the parts' area-weighted mean distance to their leaf's nearest card.
	double weighted = 0.0;
	double total = 0.0;
	for (const Leaf &leaf : leaves) {
		for (const Vector2i &tri : leaf.tris) {
			const BakeSurface &s = surfaces[tri.x];
			const Vector3 a = s.verts[s.indices[tri.y]];
			const Vector3 b = s.verts[s.indices[tri.y + 1]];
			const Vector3 c = s.verts[s.indices[tri.y + 2]];
			const float tri_area = (b - a).cross(c - a).length() * 0.5f;
			const Vector3 q = (a + b + c) / 3.0f - leaf.centre;
			weighted += double(tri_area) * MIN(Math::abs(q.dot(leaf.axis[0])), MIN(Math::abs(q.dot(leaf.axis[1])), Math::abs(q.dot(leaf.axis[2]))));
			total += tri_area;
		}
	}
	// The level's error is that, or four texels where the atlas came out coarser: the level is taken at four pixels of
	// error, where a texel is then one pixel (a texel of a quarter of p_error, as it is laid out above).
	const float error = total > 0.0 ? MAX(float(weighted / total), 4.0f * texel) : 0.0f;
	if (error <= 0.0f) {
		return false;
	}

	const Ref<ShaderMaterial> mat = _ray_proxy_material(flat, tint, any_back, atlas_w, atlas_h, albedo_data, normal_data, back_data);
	PackedVector3Array verts;
	PackedVector3Array normals;
	PackedFloat32Array tangents;
	PackedVector2Array uvs;
	PackedInt32Array indices;
	for (const Card &card : cards) {
		const Vector3 centre = leaves[card.leaf].centre;
		const Vector3 r = card.r * card.hr;
		const Vector3 u = card.u * card.hu;
		const int base = verts.size();
		const Vector3 corners[4] = { centre - r + u, centre + r + u, centre + r - u, centre - r - u };
		const Vector2 corner_uv[4] = { Vector2(0, 0), Vector2(card.w, 0), Vector2(card.w, card.h), Vector2(0, card.h) };
		for (int c = 0; c < 4; c++) {
			verts.push_back(corners[c]);
			normals.push_back(card.n);
			uvs.push_back(Vector2((card.x + corner_uv[c].x) / atlas_w, (card.y + corner_uv[c].y) / atlas_h)); // the front faces' half
			tangents.push_back(card.r.x);
			tangents.push_back(card.r.y);
			tangents.push_back(card.r.z);
			tangents.push_back(1.0f);
		}
		const int tri[6] = { 0, 1, 2, 0, 2, 3 }; // clockwise seen from +n, Godot's front
		for (int t = 0; t < 6; t++) {
			indices.push_back(base + tri[t]);
		}
	}
	Array arrays;
	arrays.resize(Mesh::ARRAY_MAX);
	arrays[Mesh::ARRAY_VERTEX] = verts;
	arrays[Mesh::ARRAY_NORMAL] = normals;
	arrays[Mesh::ARRAY_TANGENT] = tangents;
	arrays[Mesh::ARRAY_TEX_UV] = uvs;
	arrays[Mesh::ARRAY_INDEX] = indices;
	Ref<ArrayMesh> out;
	out.instantiate();
	out->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays);
	out->surface_set_material(0, mat);
	out->surface_set_name(0, "ray_cards");
	p_mesh->set_ray_cards(out);
	p_mesh->set_ray_cards_error(error);
	return true;
}
