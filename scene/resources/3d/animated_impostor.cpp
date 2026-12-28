/**************************************************************************/
/*  animated_impostor.cpp                                                 */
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

#include "animated_impostor.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/worker_thread_pool.h"
#include "scene/resources/image_texture.h"
#include "servers/rendering/rendering_server.h"
#include "servers/rendering/shader_include_db.h"

namespace {

constexpr int SAMPLES = 4; // Per texel side.
constexpr int LAYER_SIZE = 2048;
constexpr int TABLE_CELLS = 512; // Cells across the table's texture, three texels each.

// How a card is drawn, for its own shader and for a project's (AnimatedImpostor.material).
const char *CARD_INCLUDE_PATH = "berlenga/crowd_card.gdshaderinc";
const char *CARD_INCLUDE = R"(// A far crowd figure as a card (docs/ideas/crowd-impostors.md).
//
// shader_type spatial;
// render_mode cull_disabled;
// #include "berlenga/crowd_card.gdshaderinc"
// void vertex() {
//     CROWD_CARD_VERTEX;
// }
// void fragment() {
//     CROWD_CARD_FRAGMENT;
//     // ALBEDO, NORMAL, ROUGHNESS, METALLIC and LIGHT_VERTEX are the figure's here, and what isn't figure is discarded.
// }
//
// INSTANCE_CUSTOM: x the pose, y how far the card has faded in, z and w the figure's own, as COLOR is.

group_uniforms impostor; // Filled in by the engine.
uniform sampler2DArray impostor_albedo : source_color, filter_linear_mipmap, repeat_disable;
uniform sampler2DArray impostor_normal : filter_linear_mipmap, repeat_disable; // Normal x and y, depth, roughness.
uniform sampler2D impostor_cells : filter_nearest, repeat_disable;
uniform ivec4 impostor_grid; // Cells across and down a layer, views, tilts.
uniform vec4 impostor_cell; // Width, height and margin in texels, texels per metre.
uniform vec2 impostor_texel; // Of a layer's size.
uniform vec3 impostor_centre;
uniform float impostor_max_tilt;
uniform float impostor_depth;
uniform float impostor_metallic;
uniform float impostor_last_level;
uniform sampler2DArray impostor_tint : filter_linear_mipmap, repeat_disable; // Where the figure's own colour goes.
uniform int impostor_tinted; // Nowhere, everywhere, by impostor_tint.
uniform bool impostor_tint_srgb;
group_uniforms;

varying flat vec3 v_crowd_card; // Layer, depth in metres, fade.

// Where the figure's surface is, in world space: the card itself is flat.
#define CROWD_CARD_WORLD_POSITION ((INV_VIEW_MATRIX * vec4(LIGHT_VERTEX, 1.0)).xyz)

#define CROWD_CARD_VERTEX v_crowd_card = crowd_card_vertex(MODEL_MATRIX, MODELVIEW_MATRIX, PROJECTION_MATRIX, INSTANCE_CUSTOM, VERTEX, NORMAL, TANGENT, BINORMAL, UV)

#define CROWD_CARD_FRAGMENT crowd_card_fragment(UV, v_crowd_card, FRAGCOORD, VERTEX, TANGENT, BINORMAL, FRONT_FACING, COLOR, OUTPUT_IS_SRGB, NORMAL, ALBEDO, LIGHT_VERTEX, ROUGHNESS, METALLIC)

vec3 crowd_card_vertex(mat4 p_model, mat4 p_model_view, mat4 p_projection, vec4 p_custom, inout vec3 p_vertex, out vec3 r_normal, out vec3 r_tangent, out vec3 r_binormal, out vec2 r_uv) {
	mat3 to_view = mat3(p_model_view);
	vec3 centre = (p_model_view * vec4(impostor_centre, 1.0)).xyz;
	// Half of an omni light's shadow map is drawn with no projection at all: seen from its middle, like a perspective.
	bool parallel = p_projection[3][3] == 1.0 && !(abs(p_projection[0][0]) == 1.0 && abs(p_projection[1][1]) == 1.0);
	vec3 eye = normalize((parallel ? vec3(0.0, 0.0, 1.0) : -centre) * to_view);
	float step_round = TAU / float(impostor_grid.z);
	int view = int(floor(atan(eye.x, eye.z) / step_round + 0.5));
	view = (view + impostor_grid.z) % impostor_grid.z;
	float step_up = impostor_grid.w > 1 ? impostor_max_tilt / float(impostor_grid.w - 1) : 0.0;
	int tilt = step_up > 0.0 ? int(clamp(floor(asin(clamp(eye.y, -1.0, 1.0)) / step_up + 0.5), 0.0, float(impostor_grid.w - 1))) : 0;
	int cell = (int(p_custom.x + 0.5) * impostor_grid.w + tilt) * impostor_grid.z + view;

	ivec2 entry = ivec2((cell % 512) * 3, cell / 512);
	vec4 box = texelFetch(impostor_cells, entry, 0);
	vec4 cuts = texelFetch(impostor_cells, entry + ivec2(1, 0), 0);
	vec4 plane = texelFetch(impostor_cells, entry + ivec2(2, 0), 0);

	// Two corners of the octagon for each of the box's: moved along its width, or its height.
	bool right_side = p_vertex.x > 0.0;
	bool top_side = p_vertex.y > 0.0;
	float cut = cuts[(top_side ? 2 : 0) + (right_side ? 1 : 0)];
	vec2 at = vec2(right_side ? 1.0 : 0.0, top_side ? 1.0 : 0.0);
	if (p_vertex.z < 0.5) {
		at.x += right_side ? -cut : cut;
	} else {
		at.y += top_side ? -cut : cut;
	}
	vec2 q = mix(box.xy, box.zw, at);

	float a = float(view) * step_round;
	float b = float(tilt) * step_up;
	vec3 out_dir = vec3(sin(a) * cos(b), sin(b), cos(a) * cos(b));
	vec3 right = vec3(cos(a), 0.0, -sin(a));
	vec3 up = cross(out_dir, right);
	p_vertex = impostor_centre + right * q.x + up * q.y + out_dir * (plane.x + plane.y * q.x + plane.z * q.y);
	r_normal = out_dir;
	r_tangent = right;
	r_binormal = up;

	int per_layer = impostor_grid.x * impostor_grid.y;
	int place = cell % per_layer;
	vec2 corner = vec2(float(place % impostor_grid.x), float(place / impostor_grid.x)) * impostor_cell.xy + impostor_cell.z;
	r_uv = (corner + vec2(q.x - box.x, box.w - q.y) * impostor_cell.w) * impostor_texel;
	return vec3(float(cell / per_layer), impostor_depth * length(p_model[1].xyz), p_custom.y);
}

void crowd_card_fragment(vec2 p_uv, vec3 p_card, vec4 p_fragment, vec3 p_vertex, vec3 p_tangent, vec3 p_binormal, bool p_front, vec4 p_color, bool p_output_srgb, inout vec3 r_normal, out vec3 r_albedo, out vec3 r_position, out float r_roughness, out float r_metallic) {
	vec2 dx = dFdx(p_uv) / impostor_texel;
	vec2 dy = dFdy(p_uv) / impostor_texel;
	// One level, not a blend of two: half the reads.
	float level = clamp(floor(0.5 * log2(max(max(dot(dx, dx), dot(dy, dy)), 1e-8)) + 0.5), 0.0, impostor_last_level);
	vec3 at = vec3(p_uv, p_card.x);
	vec4 albedo = textureLod(impostor_albedo, at, level);
	if (albedo.a < 0.5) {
		discard;
	}
	// Fading in over the mesh, where the mesh itself can't fade (Jimenez 2014, interleaved gradient noise).
	if (p_card.z < 1.0 && p_card.z <= fract(52.9829189 * fract(dot(p_fragment.xy, vec2(0.06711056, 0.00583715))))) {
		discard;
	}
	vec4 surface = textureLod(impostor_normal, at, level);
	vec3 n;
	n.xy = surface.xy * (255.0 / 127.0) - 128.0 / 127.0;
	n.z = sqrt(max(1.0 - dot(n.xy, n.xy), 0.0));
	vec3 out_dir = p_front ? r_normal : -r_normal;
	r_position = p_vertex + out_dir * ((surface.z * 2.0 - 1.0) * p_card.y);
	r_normal = normalize(p_tangent * n.x + p_binormal * n.y + out_dir * n.z);
	r_albedo = albedo.rgb;
	if (impostor_tinted > 0) {
		vec3 tint = p_color.rgb;
		if (impostor_tint_srgb && !p_output_srgb) {
			tint = mix(pow((tint + 0.055) * (1.0 / 1.055), vec3(2.4)), tint * (1.0 / 12.92), lessThan(tint, vec3(0.04045)));
		}
		r_albedo *= impostor_tinted > 1 ? mix(vec3(1.0), tint, textureLod(impostor_tint, at, level).r) : tint;
	}
	r_roughness = surface.w;
	r_metallic = impostor_metallic;
}
)";

const char *CARD_SHADER = R"(shader_type spatial;
render_mode cull_disabled;
#include "berlenga/crowd_card.gdshaderinc"

void vertex() {
	CROWD_CARD_VERTEX;
}

void fragment() {
	CROWD_CARD_FRAGMENT;
}
)";

// Which impostor each project's material draws: its cards' parameters are the material's, so it can draw no other's.
Mutex card_materials_mutex;
HashMap<ObjectID, ObjectID> card_materials;

float linear_to_srgb(float p_c) {
	return p_c <= 0.0031308f ? 12.92f * p_c : 1.055f * Math::pow(p_c, 1.0f / 2.4f) - 0.055f;
}

uint8_t to_byte(float p_v) {
	return uint8_t(CLAMP(Math::round(p_v * 255.0f), 0.0f, 255.0f));
}

Color sample(const Ref<Image> &p_image, Vector2 p_uv) {
	const int w = p_image->get_width();
	const int h = p_image->get_height();
	const float x = Math::fposmod((float)p_uv.x, 1.0f) * w - 0.5f;
	const float y = Math::fposmod((float)p_uv.y, 1.0f) * h - 0.5f;
	const int x0 = int(Math::floor(x));
	const int y0 = int(Math::floor(y));
	const float fx = x - x0;
	const float fy = y - y0;
	const int x1 = Math::posmod(x0 + 1, w);
	const int y1 = Math::posmod(y0 + 1, h);
	const int xa = Math::posmod(x0, w);
	const int ya = Math::posmod(y0, h);
	return p_image->get_pixel(xa, ya).lerp(p_image->get_pixel(x1, ya), fx).lerp(p_image->get_pixel(xa, y1).lerp(p_image->get_pixel(x1, y1), fx), fy);
}

} // namespace

struct AnimatedImpostor::Bake {
	LocalVector<Surface> surfaces;
	const float *frames = nullptr;
	int bone_count = 0;
	struct Pose {
		int frame = 0;
		int next = 0;
		float weight = 0.0f;
	};
	LocalVector<Pose> poses;
	bool measure = true; // First only the frames' boxes, which set the scale; then the frames.
	LocalVector<Rect2> boxes; // Per cell, metres.
	Vector3 centre;
	Vector2i layer_size;
	uint8_t *albedo = nullptr; // Every layer with its mips, one after another.
	uint8_t *normal = nullptr;
	uint8_t *tint = nullptr; // A byte a texel, when some surfaces take the figure's colour and others don't.
	int64_t layer_bytes = 0;
	int64_t level_offsets[MIP_LEVELS] = {};
	float *table = nullptr;
};

int64_t AnimatedImpostor::_mesh_key(const Ref<Mesh> &p_mesh) {
	uint32_t h = hash_murmur3_one_32(p_mesh->get_surface_count());
	for (int i = 0; i < p_mesh->get_surface_count(); i++) {
		h = hash_murmur3_one_32(p_mesh->surface_get_array_len(i), h);
	}
	const AABB box = p_mesh->get_aabb();
	for (int i = 0; i < 3; i++) {
		h = hash_murmur3_one_32(uint32_t(int32_t(Math::round(box.position[i] * 100.0))), h);
		h = hash_murmur3_one_32(uint32_t(int32_t(Math::round(box.size[i] * 100.0))), h);
	}
	return hash_fmix32(h);
}

bool AnimatedImpostor::is_made_for(const Ref<Mesh> &p_mesh) const {
	return is_baked() && p_mesh.is_valid() && _mesh_key(p_mesh) == mesh_key;
}

// What the material looks like without its shader. Not empty: why it can't be had. p_look_supplied: the project's own
// card material adds what the pictures don't hold.
String AnimatedImpostor::_read_material(const Ref<Material> &p_material, bool p_look_supplied, Surface &r_surface) {
	auto readable = [](const Ref<Texture2D> &p_texture) -> Ref<Image> {
		Ref<Image> image = p_texture.is_valid() ? p_texture->get_image() : Ref<Image>();
		if (image.is_null() || image->is_empty()) {
			return Ref<Image>();
		}
		image = image->duplicate();
		if (image->is_compressed() && image->decompress() != OK) {
			return Ref<Image>();
		}
		image->convert(Image::FORMAT_RGBA8);
		// A frame's sample covers many of a large texture's texels.
		while (MAX(image->get_width(), image->get_height()) > 512) {
			image->shrink_x2();
		}
		image->clear_mipmaps();
		return image;
	};
	if (p_material.is_null()) {
		return String();
	}
	const Ref<BaseMaterial3D> base = p_material;
	if (base.is_valid()) {
		if (!p_look_supplied && base->get_shading_mode() == BaseMaterial3D::SHADING_MODE_UNSHADED) {
			return "is unshaded, and cards are lit unless AnimatedImpostor.material says otherwise";
		}
		if (!p_look_supplied && base->get_feature(BaseMaterial3D::FEATURE_EMISSION)) {
			return "glows, which cards don't keep without a material of their own (AnimatedImpostor.material)";
		}
		if (base->get_transparency() == BaseMaterial3D::TRANSPARENCY_ALPHA) {
			return "is see-through, and cards are cut out";
		}
		if (base->get_billboard_mode() != BaseMaterial3D::BILLBOARD_DISABLED || base->is_grow_enabled()) {
			return "moves its vertices";
		}
		r_surface.albedo = base->get_albedo().srgb_to_linear();
		r_surface.texture = readable(base->get_texture(BaseMaterial3D::TEXTURE_ALBEDO));
		r_surface.roughness = base->get_roughness();
		r_surface.roughness_texture = readable(base->get_texture(BaseMaterial3D::TEXTURE_ROUGHNESS));
		if (r_surface.roughness_texture.is_null()) {
			r_surface.roughness_texture = readable(base->get_texture(BaseMaterial3D::TEXTURE_ORM));
		} else {
			r_surface.roughness_channel = MIN(int(base->get_roughness_texture_channel()), 3);
		}
		r_surface.metallic = base->get_texture(BaseMaterial3D::TEXTURE_METALLIC).is_valid() ? 0.0f : base->get_metallic();
		r_surface.uv_scale = Vector2(base->get_uv1_scale().x, base->get_uv1_scale().y);
		r_surface.uv_offset = Vector2(base->get_uv1_offset().x, base->get_uv1_offset().y);
		r_surface.tinted = base->get_flag(BaseMaterial3D::FLAG_ALBEDO_FROM_VERTEX_COLOR);
		r_surface.colors_srgb = base->get_flag(BaseMaterial3D::FLAG_SRGB_VERTEX_COLOR);
		if (base->get_transparency() == BaseMaterial3D::TRANSPARENCY_ALPHA_SCISSOR) {
			r_surface.cut = base->get_alpha_scissor_threshold();
		} else if (base->get_transparency() != BaseMaterial3D::TRANSPARENCY_DISABLED) {
			r_surface.cut = 0.5f;
		}
		r_surface.cull_back = base->get_cull_mode() == BaseMaterial3D::CULL_BACK;
		r_surface.cull_front = base->get_cull_mode() == BaseMaterial3D::CULL_FRONT;
		return String();
	}
	const Ref<ShaderMaterial> material = p_material;
	if (material.is_null() || material->get_shader().is_null()) {
		return "is of a kind that can't be read";
	}
	// A shader that keeps the standard material's names (one converted from it).
	bool named = false;
	List<PropertyInfo> uniforms;
	material->get_shader()->get_shader_uniform_list(&uniforms);
	for (const PropertyInfo &uniform : uniforms) {
		named = named || uniform.name == "albedo" || uniform.name == "texture_albedo";
	}
	if (!named) {
		return "has a shader of its own, without the standard material's \"albedo\" or \"texture_albedo\": give bake() a standard material for this surface";
	}
	const String code = material->get_shader()->get_code();
	if (!p_look_supplied && code.contains("INSTANCE_CUSTOM")) {
		return "has a shader that gives each figure a look of its own (INSTANCE_CUSTOM), which the cards need a material of their own for (AnimatedImpostor.material)";
	}
	if (!p_look_supplied && (code.contains("EMISSION") || code.contains("unshaded"))) {
		return "has a shader that glows or isn't lit, which the cards need a material of their own for (AnimatedImpostor.material)";
	}
	r_surface.tinted = code.contains("COLOR");
	r_surface.colors_srgb = code.contains("pow((COLOR"); // As the standard material writes it.
	const Variant albedo = material->get_shader_parameter(SNAME("albedo"));
	if (albedo.get_type() == Variant::COLOR) {
		r_surface.albedo = Color(albedo).srgb_to_linear();
	}
	r_surface.texture = readable(material->get_shader_parameter(SNAME("texture_albedo")));
	const Variant roughness = material->get_shader_parameter(SNAME("roughness"));
	if (roughness.is_num()) {
		r_surface.roughness = roughness;
	}
	return String();
}

void AnimatedImpostor::_bake_pose(uint32_t p_pose, Bake *p_bake) {
	const Bake::Pose &pose = p_bake->poses[p_pose];
	LocalVector<Transform3D> skin;
	skin.resize(p_bake->bone_count);
	for (int b = 0; b < p_bake->bone_count; b++) {
		const float *m = p_bake->frames + (pose.frame * p_bake->bone_count + b) * 12;
		const float *n = p_bake->frames + (pose.next * p_bake->bone_count + b) * 12;
		float r[12];
		for (int i = 0; i < 12; i++) {
			r[i] = Math::lerp(m[i], n[i], pose.weight);
		}
		skin[b] = Transform3D(r[0], r[1], r[2], r[4], r[5], r[6], r[8], r[9], r[10], r[3], r[7], r[11]);
	}

	struct Posed {
		LocalVector<Vector3> vertices;
		LocalVector<Vector3> normals;
	};
	LocalVector<Posed> posed;
	posed.resize(p_bake->surfaces.size());
	for (uint32_t s = 0; s < p_bake->surfaces.size(); s++) {
		const Surface &surface = p_bake->surfaces[s];
		const int count = surface.vertices.size();
		posed[s].vertices.resize(count);
		posed[s].normals.resize(count);
		const int per = surface.bones.size() / MAX(count, 1);
		for (int v = 0; v < count; v++) {
			const Vector3 vertex = surface.vertices[v];
			const Vector3 normal = surface.normals.is_empty() ? Vector3() : surface.normals[v];
			Vector3 p;
			Vector3 n;
			float sum = 0.0f;
			for (int k = 0; k < per; k++) {
				const float w = surface.weights[v * per + k];
				const int b = surface.bones[v * per + k];
				if (w <= 0.0f || b < 0 || b >= p_bake->bone_count) {
					continue;
				}
				p += skin[b].xform(vertex) * w;
				n += skin[b].basis.xform(normal) * w;
				sum += w;
			}
			posed[s].vertices[v] = (sum > 0.0f ? p / sum : vertex) - p_bake->centre;
			posed[s].normals[v] = sum > 0.0f ? n : normal;
		}
	}

	struct Sample {
		float depth = -1e30f;
		float back = 1e30f; // The farthest surface under it.
		uint32_t surface = 0;
		uint32_t triangle = 0;
	};
	struct Texel {
		Vector3 albedo;
		Vector3 normal;
		float depth = 0.0f;
		float roughness = 0.0f;
		float tint = 0.0f;
		float alpha = 0.0f;
	};
	LocalVector<Sample> samples;
	LocalVector<Texel> texels;
	const int width = cell_size.x;
	const int height = cell_size.y;
	if (!p_bake->measure) {
		texels.resize(width * height);
	}

	for (int tilt = 0; tilt < baked_tilts; tilt++) {
		const float b = baked_tilts > 1 ? Math::deg_to_rad(baked_max_tilt) * tilt / (baked_tilts - 1) : 0.0f;
		for (int view = 0; view < baked_views; view++) {
			const int cell = (p_pose * baked_tilts + tilt) * baked_views + view;
			const float a = (float)Math::TAU * view / baked_views;
			const Vector3 out(Math::sin(a) * Math::cos(b), Math::sin(b), Math::cos(a) * Math::cos(b));
			const Vector3 right(Math::cos(a), 0, -Math::sin(a));
			const Vector3 up = out.cross(right);

			if (p_bake->measure) {
				Vector2 lo(1e30f, 1e30f);
				Vector2 hi = -lo;
				for (const Posed &p : posed) {
					for (const Vector3 &v : p.vertices) {
						const Vector2 e(v.dot(right), v.dot(up));
						lo = lo.min(e);
						hi = hi.max(e);
					}
				}
				p_bake->boxes[cell] = Rect2(lo, hi - lo);
				continue;
			}

			// The frame's box, a texel wider each way, at the top left inside the cell's margin.
			const Rect2 &box = p_bake->boxes[cell];
			const float texel = 1.0f / texels_per_metre;
			const Vector2 origin(box.position.x, box.position.y + box.size.y); // Top left, metres.
			const int inner_w = MIN(int(Math::ceil(box.size.x * texels_per_metre)), width - 2 * CELL_PAD);
			const int inner_h = MIN(int(Math::ceil(box.size.y * texels_per_metre)), height - 2 * CELL_PAD);
			const int sw = MAX(inner_w, 1) * SAMPLES;
			const int sh = MAX(inner_h, 1) * SAMPLES;
			const float per_sample = texel / SAMPLES;
			samples.resize(sw * sh);
			for (Sample &s : samples) {
				s = Sample();
			}
			auto project = [&](const Vector3 &p_v) {
				return Vector3((p_v.dot(right) - origin.x) / per_sample, (origin.y - p_v.dot(up)) / per_sample, p_v.dot(out));
			};
			auto weights_at = [&](const Vector3 &p_a, const Vector3 &p_b, const Vector3 &p_c, float p_area, float p_x, float p_y) {
				const float w0 = ((p_b.x - p_x) * (p_c.y - p_y) - (p_b.y - p_y) * (p_c.x - p_x)) / p_area;
				const float w1 = ((p_c.x - p_x) * (p_a.y - p_y) - (p_c.y - p_y) * (p_a.x - p_x)) / p_area;
				return Vector3(w0, w1, 1.0f - w0 - w1);
			};
			for (uint32_t s = 0; s < p_bake->surfaces.size(); s++) {
				const Surface &surface = p_bake->surfaces[s];
				const LocalVector<Vector3> &verts = posed[s].vertices;
				const int32_t *indices = surface.indices.ptr();
				for (int t = 0; t + 2 < surface.indices.size(); t += 3) {
					const Vector3 pa = project(verts[indices[t]]);
					const Vector3 pb = project(verts[indices[t + 1]]);
					const Vector3 pc = project(verts[indices[t + 2]]);
					const float area = (pb.x - pa.x) * (pc.y - pa.y) - (pb.y - pa.y) * (pc.x - pa.x);
					if (Math::abs(area) < 1e-9f) {
						continue;
					}
					// Front faces run clockwise on screen, whose y points down.
					const bool front = area > 0.0f;
					const bool drawn = front ? !surface.cull_front : !surface.cull_back;
					const int x0 = MAX(int(Math::ceil(MIN(pa.x, MIN(pb.x, pc.x)) - 0.5f)), 0);
					const int x1 = MIN(int(Math::floor(MAX(pa.x, MAX(pb.x, pc.x)) - 0.5f)), sw - 1);
					const int y0 = MAX(int(Math::ceil(MIN(pa.y, MIN(pb.y, pc.y)) - 0.5f)), 0);
					const int y1 = MIN(int(Math::floor(MAX(pa.y, MAX(pb.y, pc.y)) - 0.5f)), sh - 1);
					for (int y = y0; y <= y1; y++) {
						for (int x = x0; x <= x1; x++) {
							const Vector3 w = weights_at(pa, pb, pc, area, x + 0.5f, y + 0.5f);
							if (w.x < 0.0f || w.y < 0.0f || w.z < 0.0f) {
								continue;
							}
							const float z = pa.z * w.x + pb.z * w.y + pc.z * w.z;
							Sample &out_sample = samples[y * sw + x];
							const bool nearer = drawn && z > out_sample.depth;
							if (!nearer && z >= out_sample.back) {
								continue;
							}
							if (surface.cut >= 0.0f && surface.texture.is_valid() && !surface.uvs.is_empty()) {
								const Vector2 uv = surface.uvs[indices[t]] * w.x + surface.uvs[indices[t + 1]] * w.y + surface.uvs[indices[t + 2]] * w.z;
								if (sample(surface.texture, uv * surface.uv_scale + surface.uv_offset).a * surface.albedo.a < surface.cut) {
									continue;
								}
							}
							out_sample.back = MIN(out_sample.back, z);
							if (nearer) {
								out_sample.depth = z;
								out_sample.surface = s;
								out_sample.triangle = t;
							}
						}
					}
				}
			}

			// The plane through the middle of the body: least squares over what lies half way between its front and back.
			double sum[9] = {}; // 1, x, y, xx, xy, yy, z, xz, yz
			auto metres = [&](int p_x, int p_y) {
				return Vector2(origin.x + (p_x + 0.5f) * per_sample, origin.y - (p_y + 0.5f) * per_sample);
			};
			for (int y = 0; y < sh; y++) {
				for (int x = 0; x < sw; x++) {
					const Sample &s = samples[y * sw + x];
					if (s.depth < -1e29f) {
						continue;
					}
					const Vector2 q = metres(x, y);
					const double z = (s.depth + s.back) * 0.5f;
					const double add[9] = { 1.0, q.x, q.y, q.x * q.x, q.x * q.y, q.y * q.y, z, q.x * z, q.y * z };
					for (int i = 0; i < 9; i++) {
						sum[i] += add[i];
					}
				}
			}
			Vector3 plane;
			if (sum[0] > 0.0) {
				const double mx = sum[1] / sum[0];
				const double my = sum[2] / sum[0];
				const double mz = sum[6] / sum[0];
				const double xx = sum[3] / sum[0] - mx * mx + 1e-6;
				const double xy = sum[4] / sum[0] - mx * my;
				const double yy = sum[5] / sum[0] - my * my + 1e-6;
				const double xz = sum[7] / sum[0] - mx * mz;
				const double yz = sum[8] / sum[0] - my * mz;
				const double det = xx * yy - xy * xy;
				const float limit = 1.75f; // About 60 degrees off the eye: past that the card would be seen on edge.
				plane.y = det > 1e-12 ? CLAMP(float((xz * yy - yz * xy) / det), -limit, limit) : 0.0f;
				plane.z = det > 1e-12 ? CLAMP(float((yz * xx - xz * xy) / det), -limit, limit) : 0.0f;
				plane.x = float(mz - plane.y * mx - plane.z * my);
			}

			for (Texel &t : texels) {
				t = Texel();
			}
			for (int y = 0; y < sh / SAMPLES; y++) {
				for (int x = 0; x < sw / SAMPLES; x++) {
					Texel &t = texels[(y + CELL_PAD) * width + x + CELL_PAD];
					int hits = 0;
					for (int i = 0; i < SAMPLES * SAMPLES; i++) {
						const int sx = x * SAMPLES + i % SAMPLES;
						const int sy = y * SAMPLES + i / SAMPLES;
						const Sample &s = samples[sy * sw + sx];
						if (s.depth < -1e29f) {
							continue;
						}
						const Surface &surface = p_bake->surfaces[s.surface];
						const Posed &p = posed[s.surface];
						const int i0 = surface.indices[s.triangle];
						const int i1 = surface.indices[s.triangle + 1];
						const int i2 = surface.indices[s.triangle + 2];
						const Vector3 pa = project(p.vertices[i0]);
						const Vector3 pb = project(p.vertices[i1]);
						const Vector3 pc = project(p.vertices[i2]);
						const float area = (pb.x - pa.x) * (pc.y - pa.y) - (pb.y - pa.y) * (pc.x - pa.x);
						const Vector3 w = weights_at(pa, pb, pc, area, sx + 0.5f, sy + 0.5f);
						Color albedo = surface.albedo;
						float roughness = surface.roughness;
						if (!surface.uvs.is_empty()) {
							const Vector2 uv = (surface.uvs[i0] * w.x + surface.uvs[i1] * w.y + surface.uvs[i2] * w.z) * surface.uv_scale + surface.uv_offset;
							if (surface.texture.is_valid()) {
								albedo *= sample(surface.texture, uv).srgb_to_linear();
							}
							if (surface.roughness_texture.is_valid()) {
								roughness *= sample(surface.roughness_texture, uv)[surface.roughness_channel];
							}
						}
						if (!surface.colors.is_empty()) {
							const Color c = surface.colors[i0] * w.x + surface.colors[i1] * w.y + surface.colors[i2] * w.z;
							albedo *= surface.colors_srgb ? c.srgb_to_linear() : c;
						}
						Vector3 n = p.normals[i0] * w.x + p.normals[i1] * w.y + p.normals[i2] * w.z;
						if (n.length_squared() < 1e-12f) {
							n = (p.vertices[i2] - p.vertices[i0]).cross(p.vertices[i1] - p.vertices[i0]);
							n = area > 0.0f ? n : -n;
						} else if (area < 0.0f && !surface.cull_front) {
							n = -n; // A back face of a two-sided surface, as the scene shader turns it.
						}
						n.normalize();
						t.albedo += Vector3(albedo.r, albedo.g, albedo.b);
						t.normal += Vector3(n.dot(right), n.dot(up), n.dot(out));
						const Vector2 q = metres(sx, sy);
						t.depth += s.depth - (plane.x + plane.y * q.x + plane.z * q.y);
						t.roughness += roughness;
						t.tint += surface.tinted ? 1.0f : 0.0f;
						hits++;
					}
					if (hits > 0) {
						t.albedo /= hits;
						t.normal /= hits;
						t.depth /= hits;
						t.roughness /= hits;
						t.tint /= hits;
						t.alpha = float(hits) / (SAMPLES * SAMPLES);
					}
				}
			}

			// What the card has to cover: every texel the cut may keep at any level.
			int cx0 = width, cy0 = height, cx1 = -1, cy1 = -1;
			auto covered = [&](int p_x, int p_y) { return texels[p_y * width + p_x].alpha > 0.0f; };
			for (int y = 0; y < height; y++) {
				for (int x = 0; x < width; x++) {
					if (covered(x, y)) {
						cx0 = MIN(cx0, x);
						cy0 = MIN(cy0, y);
						cx1 = MAX(cx1, x);
						cy1 = MAX(cy1, y);
					}
				}
			}
			float *entry = p_bake->table + cell * CELL_FLOATS;
			if (cx1 >= 0) {
				// The table's box starts where the shader puts the cell's inner corner, so only its far sides follow the texels.
				const float bw = cx1 + 1 - CELL_PAD;
				const float bh = cy1 + 1 - CELL_PAD;
				entry[0] = origin.x;
				entry[1] = origin.y - bh * texel;
				entry[2] = origin.x + bw * texel;
				entry[3] = origin.y;
				for (int k = 0; k < 4; k++) { // Bottom left, bottom right, top left, top right.
					float cut = 0.5f;
					for (int y = cy0; y <= cy1; y++) {
						for (int x = cx0; x <= cx1; x++) {
							if (!covered(x, y)) {
								continue;
							}
							const float ex = (k & 1) ? (bw - (x + 1 - CELL_PAD)) / bw : (x - CELL_PAD) / bw;
							const float ey = (k & 2) ? (y - CELL_PAD) / bh : (bh - (y + 1 - CELL_PAD)) / bh;
							cut = MIN(cut, MAX(ex, 0.0f) + MAX(ey, 0.0f));
						}
					}
					entry[4 + k] = cut;
				}
			}
			entry[8] = plane.x;
			entry[9] = plane.y;
			entry[10] = plane.z;

			// The figure's colour and normals run on past its outline, so filtering takes in nothing else.
			LocalVector<bool> filled;
			filled.resize(width * height);
			for (int i = 0; i < width * height; i++) {
				filled[i] = texels[i].alpha > 0.0f;
			}
			for (bool grew = true; grew;) {
				grew = false;
				LocalVector<bool> was(filled);
				for (int y = 0; y < height; y++) {
					for (int x = 0; x < width; x++) {
						Texel &t = texels[y * width + x];
						if (was[y * width + x]) {
							continue;
						}
						int count = 0;
						for (int k = 0; k < 4; k++) {
							const int nx = x + (k == 0 ? -1 : (k == 1 ? 1 : 0));
							const int ny = y + (k == 2 ? -1 : (k == 3 ? 1 : 0));
							if (nx < 0 || ny < 0 || nx >= width || ny >= height || !was[ny * width + nx]) {
								continue;
							}
							const Texel &o = texels[ny * width + nx];
							t.albedo += o.albedo;
							t.normal += o.normal;
							t.depth += o.depth;
							t.roughness += o.roughness;
							t.tint += o.tint;
							count++;
						}
						if (count > 0) {
							t.albedo /= count;
							t.normal /= count;
							t.depth /= count;
							t.roughness /= count;
							t.tint /= count;
							filled[y * width + x] = true;
							grew = true;
						}
					}
				}
			}

			// Levels: means weighed by coverage, then the coverage itself brought back to the first level's share.
			const int per_layer = grid.x * grid.y;
			const int place = cell % per_layer;
			const int64_t layer = int64_t(cell / per_layer) * p_bake->layer_bytes;
			int kept = 0;
			for (const Texel &t : texels) {
				kept += t.alpha >= 0.5f ? 1 : 0;
			}
			int lw = width;
			int lh = height;
			LocalVector<Texel> level_texels(texels);
			for (int level = 0; level < MIP_LEVELS; level++) {
				if (level > 0) {
					LocalVector<Texel> next;
					next.resize((lw / 2) * (lh / 2));
					for (int y = 0; y < lh / 2; y++) {
						for (int x = 0; x < lw / 2; x++) {
							Texel &t = next[y * (lw / 2) + x];
							float total = 0.0f;
							for (int k = 0; k < 4; k++) {
								const Texel &o = level_texels[(y * 2 + (k >> 1)) * lw + x * 2 + (k & 1)];
								const float w = o.alpha + 1e-3f;
								t.albedo += o.albedo * w;
								t.normal += o.normal * w;
								t.depth += o.depth * w;
								t.roughness += o.roughness * w;
								t.tint += o.tint * w;
								t.alpha += o.alpha * 0.25f;
								total += w;
							}
							t.albedo /= total;
							t.normal /= total;
							t.depth /= total;
							t.roughness /= total;
							t.tint /= total;
						}
					}
					level_texels = next;
					lw /= 2;
					lh /= 2;
				}
				float boost = 1.0f;
				if (level > 0 && kept > 0) {
					LocalVector<float> alphas;
					for (const Texel &t : level_texels) {
						alphas.push_back(t.alpha);
					}
					alphas.sort();
					const int want = CLAMP(int(Math::round(float(kept) / (1 << (2 * level)))), 1, int(alphas.size()));
					boost = CLAMP(0.5f / MAX(alphas[alphas.size() - want], 1e-3f), 0.5f, 4.0f);
				}
				const int row_texels = p_bake->layer_size.x >> level;
				const int px = (place % grid.x) * lw;
				const int py = (place / grid.x) * lh;
				for (int y = 0; y < lh; y++) {
					uint8_t *ao = p_bake->albedo + layer + p_bake->level_offsets[level] + (int64_t(py + y) * row_texels + px) * 4;
					uint8_t *no = p_bake->normal + (ao - p_bake->albedo);
					for (int x = 0; x < lw; x++) {
						const Texel &t = level_texels[y * lw + x];
						ao[x * 4 + 0] = to_byte(linear_to_srgb(t.albedo.x));
						ao[x * 4 + 1] = to_byte(linear_to_srgb(t.albedo.y));
						ao[x * 4 + 2] = to_byte(linear_to_srgb(t.albedo.z));
						ao[x * 4 + 3] = to_byte(t.alpha * boost);
						Vector3 n = t.normal;
						n.z = MAX(n.z, 0.0f);
						n = n.length_squared() > 1e-8f ? n.normalized() : Vector3(0, 0, 1);
						no[x * 4 + 0] = uint8_t(Math::round(n.x * 127.0f + 128.0f)); // 128 is exactly none.
						no[x * 4 + 1] = uint8_t(Math::round(n.y * 127.0f + 128.0f));
						no[x * 4 + 2] = to_byte(CLAMP(t.depth / depth_range, -1.0f, 1.0f) * 0.5f + 0.5f);
						no[x * 4 + 3] = to_byte(t.roughness);
						if (p_bake->tint) {
							p_bake->tint[(ao - p_bake->albedo) / 4 + x] = to_byte(t.tint);
						}
					}
				}
			}
		}
	}
}

void AnimatedImpostor::_clear() {
	clip_poses.clear();
	cells.clear();
	albedo_images.clear();
	normal_images.clear();
	albedo_packed.clear();
	normal_packed.clear();
	tint_images.clear();
	tint_packed.clear();
	tint_mode = TINT_NONE;
	card_mesh.unref();
	card_material.unref();
	card_parameters.clear();
}

Error AnimatedImpostor::bake(const Ref<Mesh> &p_mesh, const Ref<BakedBoneAnimation> &p_animation, const PackedStringArray &p_clips, const TypedArray<BaseMaterial3D> &p_materials) {
	ERR_FAIL_COND_V(p_mesh.is_null(), ERR_INVALID_PARAMETER);
	ERR_FAIL_COND_V_MSG(p_animation.is_null() || p_animation->get_clip_count() == 0, ERR_INVALID_PARAMETER, "Bake the animation first (BakedBoneAnimation.bake()).");

	Bake bake;
	double metal_area = 0.0;
	double metal = 0.0;
	uint32_t tinted_surfaces = 0;
	bool tint_in_srgb = false;
	for (int i = 0; i < p_mesh->get_surface_count(); i++) {
		if (p_mesh->surface_get_primitive_type(i) != Mesh::PRIMITIVE_TRIANGLES) {
			continue;
		}
		const Array arrays = p_mesh->surface_get_arrays(i);
		Surface surface;
		surface.vertices = arrays[Mesh::ARRAY_VERTEX];
		if (surface.vertices.is_empty()) {
			continue;
		}
		surface.normals = arrays[Mesh::ARRAY_NORMAL];
		surface.uvs = arrays[Mesh::ARRAY_TEX_UV];
		surface.colors = arrays[Mesh::ARRAY_COLOR];
		surface.indices = arrays[Mesh::ARRAY_INDEX];
		surface.bones = arrays[Mesh::ARRAY_BONES];
		surface.weights = arrays[Mesh::ARRAY_WEIGHTS];
		ERR_FAIL_COND_V(surface.bones.size() != surface.weights.size(), ERR_INVALID_DATA);
		if (surface.indices.is_empty()) {
			surface.indices.resize(surface.vertices.size());
			for (int v = 0; v < surface.vertices.size(); v++) {
				surface.indices.write[v] = v;
			}
		}
		const Ref<Material> given = i < p_materials.size() ? Ref<Material>(p_materials[i]) : Ref<Material>();
		const String fault = _read_material(given.is_valid() ? given : p_mesh->surface_get_material(i), material.is_valid(), surface);
		ERR_FAIL_COND_V_MSG(!fault.is_empty(), ERR_UNAVAILABLE, vformat("No impostor: the material of surface %d %s.", i, fault));
		if (!surface.tinted) {
			surface.colors.clear();
		}
		tinted_surfaces += surface.tinted ? 1 : 0;
		tint_in_srgb = tint_in_srgb || (surface.tinted && surface.colors_srgb);
		for (int t = 0; t + 2 < surface.indices.size(); t += 3) {
			const Vector3 v0 = surface.vertices[surface.indices[t]];
			const double area = (surface.vertices[surface.indices[t + 1]] - v0).cross(surface.vertices[surface.indices[t + 2]] - v0).length();
			metal_area += area;
			metal += area * surface.metallic;
		}
		bake.surfaces.push_back(surface);
	}
	ERR_FAIL_COND_V_MSG(bake.surfaces.is_empty(), ERR_INVALID_DATA, "The mesh has no triangles.");
	for (const String &clip_name : p_clips) {
		ERR_FAIL_COND_V_MSG(p_animation->find_clip(clip_name) < 0, ERR_INVALID_PARAMETER, vformat("The baked animation has no clip \"%s\".", clip_name));
	}

	const PackedFloat32Array frames = p_animation->get_frames();
	const PackedFloat32Array clips = p_animation->get_clips();
	const PackedStringArray names = p_animation->get_clip_names();
	PackedInt32Array new_clip_poses;
	for (int c = 0; c < p_animation->get_clip_count(); c++) {
		const int first = int(clips[c * 4]);
		const int count = int(clips[c * 4 + 1]);
		const bool loops = clips[c * 4 + 3] > 0.5f;
		// A clip nobody asked for keeps one pose: its figures stand still in it, and never show another clip's.
		const bool chosen = p_clips.is_empty() || p_clips.has(names[c]);
		const int wanted = chosen ? MIN(poses, count) : 1;
		new_clip_poses.push_back(bake.poses.size());
		new_clip_poses.push_back(wanted);
		for (int i = 0; i < wanted; i++) {
			const float at = wanted == 1 ? 0.0f : (loops ? float(i) * count / wanted : float(i) * (count - 1) / (wanted - 1));
			Bake::Pose pose;
			pose.frame = first + MIN(int(at), count - 1);
			pose.next = first + (loops ? (int(at) + 1) % count : MIN(int(at) + 1, count - 1));
			pose.weight = at - int(at);
			bake.poses.push_back(pose);
		}
	}
	ERR_FAIL_COND_V_MSG(bake.poses.size() > 2048, ERR_INVALID_PARAMETER, vformat("%d poses are too many for an impostor (2,048): choose fewer clips, or fewer poses a clip.", bake.poses.size()));

	_clear(); // Until here a bake that fails leaves the last one.
	baked_views = views;
	baked_tilts = tilts;
	baked_max_tilt = max_tilt;
	metallic = metal_area > 0.0 ? metal / metal_area : 0.0f;
	bounds = p_animation->get_bounds();
	mesh_key = _mesh_key(p_mesh);
	bake.frames = frames.ptr();
	bake.bone_count = p_animation->get_bone_count();
	bake.centre = bounds.get_center();
	const int cell_count = bake.poses.size() * baked_tilts * baked_views;
	bake.boxes.resize(cell_count);
	auto run = [&](bool p_measure) {
		bake.measure = p_measure;
		const WorkerThreadPool::GroupID task = WorkerThreadPool::get_singleton()->add_template_group_task(this, &AnimatedImpostor::_bake_pose, &bake, bake.poses.size(), -1, true, SNAME("Bake animated impostor"));
		WorkerThreadPool::get_singleton()->wait_for_group_task_completion(task);
	};
	run(true);

	Vector2 largest(1e-3f, 1e-3f);
	for (const Rect2 &box : bake.boxes) {
		largest = largest.max(box.size);
	}
	const int cell_h = Math::division_round_up(MAX(frame_size, 16), 8) * 8;
	texels_per_metre = (cell_h - 2 * CELL_PAD) / largest.y;
	int cell_w = Math::division_round_up(int(Math::ceil(largest.x * texels_per_metre)) + 2 * CELL_PAD, 8) * 8;
	if (cell_w > 512) { // A long, low animal.
		texels_per_metre *= float(512 - 2 * CELL_PAD) / (cell_w - 2 * CELL_PAD);
		cell_w = 512;
	}
	cell_size = Vector2i(cell_w, cell_h);
	grid.x = MIN(LAYER_SIZE / cell_w, cell_count);
	grid.y = MIN(LAYER_SIZE / cell_h, Math::division_round_up(cell_count, grid.x));
	const int layers = Math::division_round_up(cell_count, grid.x * grid.y);
	depth_range = MAX(bounds.size.x, MAX(bounds.size.y, bounds.size.z)) * 0.25f;

	bake.layer_size = Vector2i(grid.x * cell_w, grid.y * cell_h);
	bake.layer_bytes = Image::get_image_data_size(bake.layer_size.x, bake.layer_size.y, Image::FORMAT_RGBA8, true);
	for (int level = 0; level < MIP_LEVELS; level++) {
		bake.level_offsets[level] = Image::get_image_mipmap_offset(bake.layer_size.x, bake.layer_size.y, Image::FORMAT_RGBA8, level);
	}
	Vector<uint8_t> albedo_bytes;
	Vector<uint8_t> normal_bytes;
	albedo_bytes.resize_initialized(bake.layer_bytes * layers);
	normal_bytes.resize_initialized(bake.layer_bytes * layers);
	cells.resize(cell_count * CELL_FLOATS);
	cells.fill(0.0f);
	bake.albedo = albedo_bytes.ptrw();
	bake.normal = normal_bytes.ptrw();
	bake.table = cells.ptrw();
	tint_mode = tinted_surfaces == 0 ? TINT_NONE : (tinted_surfaces == bake.surfaces.size() ? TINT_ALL : TINT_PARTS);
	tint_srgb = tint_in_srgb;
	Vector<uint8_t> tint_bytes;
	if (tint_mode == TINT_PARTS) {
		tint_bytes.resize_initialized(bake.layer_bytes / 4 * layers);
		bake.tint = tint_bytes.ptrw();
	}
	run(false);

	for (int layer = 0; layer < layers; layer++) {
		struct {
			const Vector<uint8_t> &bytes;
			TypedArray<Image> &images;
			TypedArray<PackedByteArray> &packed;
			Image::Format format;
			Image::UsedChannels channels;
		} const pictures[3] = {
			{ albedo_bytes, albedo_images, albedo_packed, Image::FORMAT_RGBA8, Image::USED_CHANNELS_RGBA },
			{ normal_bytes, normal_images, normal_packed, Image::FORMAT_RGBA8, Image::USED_CHANNELS_RGBA },
			{ tint_bytes, tint_images, tint_packed, Image::FORMAT_R8, Image::USED_CHANNELS_R },
		};
		for (int which = 0; which < (tint_mode == TINT_PARTS ? 3 : 2); which++) {
			const int64_t bytes = which == 2 ? bake.layer_bytes / 4 : bake.layer_bytes;
			Ref<Image> image = Image::create_from_data(bake.layer_size.x, bake.layer_size.y, true, pictures[which].format, pictures[which].bytes.slice(layer * bytes, (layer + 1) * bytes));
			ERR_FAIL_COND_V(image.is_null(), ERR_CANT_CREATE);
			pictures[which].images.push_back(image);
			if (Image::basis_universal_packer) {
				Image::BasisUniversalPackerParams params;
				params.uastc_level = 1;
				pictures[which].packed.push_back(Image::basis_universal_packer(image, pictures[which].channels, params));
			}
		}
	}
	{
		LocalVector<Ref<Image>> drawn;
		for (int layer = 0; layer < layers; layer++) {
			drawn.push_back(albedo_images[layer]);
		}
		card_coverage = _measure_card_coverage(drawn);
	}
	if (Image::basis_universal_packer && Image::basis_universal_unpacker) {
		for (int layer = 0; layer < layers; layer++) {
			albedo_images[layer] = Image::basis_universal_unpacker(albedo_packed[layer]);
			normal_images[layer] = Image::basis_universal_unpacker(normal_packed[layer]);
			if (tint_mode == TINT_PARTS) {
				tint_images[layer] = Image::basis_universal_unpacker(tint_packed[layer]);
			}
		}
	}
	clip_poses = new_clip_poses;
	emit_changed();
	return OK;
}

// The part of the cards the figures fill, over every frame: the rest is drawn for nothing.
float AnimatedImpostor::_measure_card_coverage(const LocalVector<Ref<Image>> &p_albedo) const {
	double card = 0.0;
	double figure = 0.0;
	for (int cell = 0; cell < cells.size() / CELL_FLOATS; cell++) {
		const float *e = cells.ptr() + cell * CELL_FLOATS;
		const double area = double(e[2] - e[0]) * (e[3] - e[1]) * texels_per_metre * texels_per_metre;
		double cut = 0.0;
		for (int k = 0; k < 4; k++) {
			cut += 0.5 * e[4 + k] * e[4 + k];
		}
		card += area * (1.0 - cut);
		const int per_layer = grid.x * grid.y;
		const uint8_t *data = p_albedo[cell / per_layer]->ptr();
		const int stride = p_albedo[cell / per_layer]->get_width();
		const int px = (cell % per_layer % grid.x) * cell_size.x;
		const int py = (cell % per_layer / grid.x) * cell_size.y;
		for (int y = 0; y < cell_size.y; y++) {
			for (int x = 0; x < cell_size.x; x++) {
				figure += data[(int64_t(py + y) * stride + px + x) * 4 + 3] >= 128 ? 1.0 : 0.0;
			}
		}
	}
	return card > 0.0 ? figure / card : 0.0f;
}

int64_t AnimatedImpostor::get_texture_memory() const {
	int64_t bytes = 0;
	for (int i = 0; i < albedo_images.size(); i++) {
		bytes += Ref<Image>(albedo_images[i])->get_data_size() + Ref<Image>(normal_images[i])->get_data_size();
	}
	for (int i = 0; i < tint_images.size(); i++) {
		bytes += Ref<Image>(tint_images[i])->get_data_size();
	}
	return bytes;
}

int AnimatedImpostor::get_frame_layer(int p_pose, int p_tilt, int p_view) const {
	ERR_FAIL_COND_V(!is_baked(), 0);
	return ((p_pose * baked_tilts + p_tilt) * baked_views + p_view) / (grid.x * grid.y);
}

Rect2 AnimatedImpostor::get_frame_rect(int p_pose, int p_tilt, int p_view) const {
	const int cell = (p_pose * baked_tilts + p_tilt) * baked_views + p_view;
	ERR_FAIL_INDEX_V(cell, cells.size() / CELL_FLOATS, Rect2());
	const int place = cell % (grid.x * grid.y);
	const float *e = cells.ptr() + cell * CELL_FLOATS;
	return Rect2(Vector2(place % grid.x, place / grid.x) * Vector2(cell_size) + Vector2(CELL_PAD, CELL_PAD), Vector2(e[2] - e[0], e[3] - e[1]) * texels_per_metre);
}

Ref<Mesh> AnimatedImpostor::get_card_mesh() const {
	if (!is_baked() || card_mesh.is_valid()) {
		return card_mesh;
	}
	auto texture_of = [](const TypedArray<Image> &p_images) {
		Vector<Ref<Image>> images;
		for (int i = 0; i < p_images.size(); i++) {
			images.push_back(p_images[i]);
		}
		Ref<Texture2DArray> texture;
		texture.instantiate();
		texture->create_from_images(images);
		return texture;
	};
	const int cell_count = cells.size() / CELL_FLOATS;
	Ref<Image> table = Image::create_empty(TABLE_CELLS * 3, Math::division_round_up(cell_count, TABLE_CELLS), false, Image::FORMAT_RGBAH);
	for (int i = 0; i < cell_count * 3; i++) {
		const float *e = cells.ptr() + i * 4;
		table->set_pixel(i % (TABLE_CELLS * 3), i / (TABLE_CELLS * 3), Color(e[0], e[1], e[2], e[3]));
	}

	card_parameters.clear();
	card_parameters["impostor_albedo"] = texture_of(albedo_images);
	card_parameters["impostor_normal"] = texture_of(normal_images);
	if (tint_mode == TINT_PARTS) {
		card_parameters["impostor_tint"] = texture_of(tint_images);
	}
	card_parameters["impostor_tinted"] = int(tint_mode);
	card_parameters["impostor_tint_srgb"] = tint_srgb;
	card_parameters["impostor_cells"] = ImageTexture::create_from_image(table);
	card_parameters["impostor_grid"] = Vector4i(grid.x, grid.y, baked_views, baked_tilts);
	card_parameters["impostor_cell"] = Vector4(cell_size.x, cell_size.y, CELL_PAD, texels_per_metre);
	card_parameters["impostor_texel"] = Vector2(1, 1) / Vector2(grid * cell_size);
	card_parameters["impostor_centre"] = bounds.get_center();
	card_parameters["impostor_max_tilt"] = Math::deg_to_rad(baked_max_tilt);
	card_parameters["impostor_depth"] = depth_range;
	card_parameters["impostor_metallic"] = metallic;
	card_parameters["impostor_last_level"] = float(MIP_LEVELS - 1);

	// Each corner of the box twice, clockwise from the bottom left: moved up its side, then along its top or bottom.
	PackedVector3Array vertices = {
		Vector3(-1, -1, 0), Vector3(-1, -1, 1), Vector3(-1, 1, 1), Vector3(-1, 1, 0),
		Vector3(1, 1, 0), Vector3(1, 1, 1), Vector3(1, -1, 1), Vector3(1, -1, 0)
	};
	PackedInt32Array indices;
	for (int i = 1; i < 7; i++) {
		indices.append_array({ 0, i, i + 1 });
	}
	Array arrays;
	arrays.resize(Mesh::ARRAY_MAX);
	arrays[Mesh::ARRAY_VERTEX] = vertices;
	arrays[Mesh::ARRAY_INDEX] = indices;
	card_mesh.instantiate();
	card_mesh->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays);
	_update_card_material();
	card_mesh->set_custom_aabb(bounds.grow(MAX(bounds.size.x, bounds.size.z) * 0.1f));
	return card_mesh;
}

// The server alone gets them: in the material itself they would be saved with it, pictures and all.
bool AnimatedImpostor::_give_parameters(bool p_give) const {
	RenderingServer *rs = RenderingServer::get_singleton();
	MutexLock lock(card_materials_mutex);
	const ObjectID *owner = card_materials.getptr(material->get_instance_id());
	if (!p_give) {
		if (owner && *owner == get_instance_id()) {
			for (const KeyValue<StringName, Variant> &E : card_parameters) {
				rs->material_set_param(material->get_rid(), E.key, Variant());
			}
			card_materials.erase(material->get_instance_id());
		}
		return true;
	}
	ERR_FAIL_COND_V_MSG(owner && *owner != get_instance_id() && ObjectDB::get_instance(*owner) != nullptr, false, "This material draws another impostor's cards: give each AnimatedImpostor a duplicate of its own. Until then the cards keep the built-in look.");
	bool includes = false;
	if (material->get_shader().is_valid()) {
		List<PropertyInfo> uniforms;
		material->get_shader()->get_shader_uniform_list(&uniforms);
		for (const PropertyInfo &uniform : uniforms) {
			includes = includes || uniform.name == "impostor_cells";
		}
	}
	if (!includes) {
		if (material->get_shader().is_valid()) {
			WARN_PRINT(vformat("The impostor's material doesn't draw cards: its shader needs #include \"%s\", with CROWD_CARD_VERTEX in vertex() and CROWD_CARD_FRAGMENT in fragment(). Until then the cards keep the built-in look.", CARD_INCLUDE_PATH));
		}
		return false;
	}
	card_materials[material->get_instance_id()] = get_instance_id();
	for (const KeyValue<StringName, Variant> &E : card_parameters) {
		const Ref<Texture> texture = E.value;
		rs->material_set_param(material->get_rid(), E.key, texture.is_valid() ? Variant(texture->get_rid()) : E.value);
	}
	return true;
}

void AnimatedImpostor::_update_card_material() const {
	if (card_mesh.is_null()) {
		return; // get_card_mesh() asks for it.
	}
	if (material.is_valid() && _give_parameters(true)) {
		card_mesh->surface_set_material(0, material);
		return;
	}
	if (card_material.is_null()) {
		Ref<Shader> shader;
		shader.instantiate();
		shader->set_code(CARD_SHADER);
		card_material.instantiate();
		card_material->set_shader(shader);
		for (const KeyValue<StringName, Variant> &E : card_parameters) {
			card_material->set_shader_parameter(E.key, E.value);
		}
	}
	card_mesh->surface_set_material(0, card_material);
}

void AnimatedImpostor::_watch_material_shader() {
	const Ref<Shader> shader = material.is_valid() ? material->get_shader() : Ref<Shader>();
	if (shader == material_shader) {
		return;
	}
	if (material_shader.is_valid()) {
		material_shader->disconnect_changed(callable_mp(this, &AnimatedImpostor::_material_changed));
	}
	material_shader = shader;
	if (shader.is_valid()) {
		shader->connect_changed(callable_mp(this, &AnimatedImpostor::_material_changed));
	}
}

void AnimatedImpostor::_material_changed() {
	_watch_material_shader();
	_update_card_material();
}

void AnimatedImpostor::set_material(const Ref<ShaderMaterial> &p_material) {
	if (material == p_material) {
		return;
	}
	if (material.is_valid()) {
		material->disconnect_changed(callable_mp(this, &AnimatedImpostor::_material_changed));
		_give_parameters(false);
	}
	material = p_material;
	if (material.is_valid()) {
		material->connect_changed(callable_mp(this, &AnimatedImpostor::_material_changed));
	}
	_watch_material_shader();
	_update_card_material();
	emit_changed();
}

AnimatedImpostor::~AnimatedImpostor() {
	if (material.is_valid()) {
		_give_parameters(false);
	}
}

Dictionary AnimatedImpostor::_get_data() const {
	Dictionary data;
	if (!is_baked()) {
		return data;
	}
	data["clip_poses"] = clip_poses;
	data["views"] = baked_views;
	data["tilts"] = baked_tilts;
	data["max_tilt"] = baked_max_tilt;
	data["cell_size"] = cell_size;
	data["grid"] = grid;
	data["texels_per_metre"] = texels_per_metre;
	data["depth_range"] = depth_range;
	data["metallic"] = metallic;
	data["bounds"] = bounds;
	data["mesh_key"] = mesh_key;
	data["cells"] = cells;
	data["card_coverage"] = card_coverage;
	data["tint_mode"] = int(tint_mode);
	data["tint_srgb"] = tint_srgb;
	if (!albedo_packed.is_empty()) {
		data["albedo"] = albedo_packed;
		data["normal"] = normal_packed;
		data["tint"] = tint_packed;
	} else {
		data["albedo_images"] = albedo_images;
		data["normal_images"] = normal_images;
		data["tint_images"] = tint_images;
	}
	return data;
}

void AnimatedImpostor::_set_data(const Dictionary &p_data) {
	_clear();
	const PackedInt32Array new_clip_poses = p_data.get("clip_poses", PackedInt32Array());
	if (new_clip_poses.is_empty()) {
		emit_changed();
		return;
	}
	baked_views = p_data.get("views", 1);
	baked_tilts = p_data.get("tilts", 1);
	baked_max_tilt = p_data.get("max_tilt", 0.0);
	cell_size = p_data.get("cell_size", Vector2i(16, 16));
	grid = p_data.get("grid", Vector2i(1, 1));
	texels_per_metre = p_data.get("texels_per_metre", 1.0);
	depth_range = p_data.get("depth_range", 1.0);
	metallic = p_data.get("metallic", 0.0);
	bounds = p_data.get("bounds", AABB());
	mesh_key = p_data.get("mesh_key", 0);
	cells = p_data.get("cells", PackedFloat32Array());
	card_coverage = p_data.get("card_coverage", 0.0);
	tint_mode = TintMode(CLAMP(int(p_data.get("tint_mode", 0)), 0, 2));
	tint_srgb = p_data.get("tint_srgb", false);
	ERR_FAIL_COND_MSG(baked_views < 1 || baked_tilts < 1 || grid.x < 1 || grid.y < 1 || cell_size.x < 1 || cell_size.y < 1 || !(texels_per_metre > 0.0f) || new_clip_poses.size() % 2 != 0, "The impostor's data is broken: bake it again.");
	int pose_count = 0;
	for (int i = 0; i < new_clip_poses.size(); i += 2) {
		ERR_FAIL_COND_MSG(new_clip_poses[i] < 0 || new_clip_poses[i + 1] < 1, "The impostor's data is broken: bake it again.");
		pose_count = MAX(pose_count, new_clip_poses[i] + new_clip_poses[i + 1]);
	}
	const int cell_count = pose_count * baked_tilts * baked_views;
	const int layers = Math::division_round_up(cell_count, grid.x * grid.y);
	ERR_FAIL_COND_MSG(cells.size() != cell_count * CELL_FLOATS, "The impostor's data is broken: bake it again.");
	struct {
		const char *name;
		TypedArray<Image> &images;
		TypedArray<PackedByteArray> &packed;
	} const pictures[3] = { { "albedo", albedo_images, albedo_packed }, { "normal", normal_images, normal_packed }, { "tint", tint_images, tint_packed } };
	for (int which = 0; which < (tint_mode == TINT_PARTS ? 3 : 2); which++) {
		if (p_data.has("albedo")) {
			ERR_FAIL_NULL_MSG(Image::basis_universal_unpacker, "This build has no Basis Universal module, which the impostor's textures need.");
			pictures[which].packed.assign(p_data.get(pictures[which].name, Array()));
			for (int i = 0; i < pictures[which].packed.size(); i++) {
				pictures[which].images.push_back(Image::basis_universal_unpacker(pictures[which].packed[i]));
			}
		} else {
			pictures[which].images.assign(p_data.get(String(pictures[which].name) + "_images", Array()));
		}
		ERR_FAIL_COND_MSG(pictures[which].images.size() != layers, "The impostor's data is broken: bake it again.");
		for (int i = 0; i < layers; i++) {
			ERR_FAIL_COND_MSG(Ref<Image>(pictures[which].images[i]).is_null(), "The impostor's data is broken: bake it again.");
		}
	}
	clip_poses = new_clip_poses;
	emit_changed();
}

void AnimatedImpostor::set_views(int p_views) {
	views = CLAMP(p_views, 1, 64);
}

void AnimatedImpostor::set_tilts(int p_tilts) {
	tilts = CLAMP(p_tilts, 1, 16);
}

void AnimatedImpostor::set_max_tilt(float p_degrees) {
	max_tilt = CLAMP(p_degrees, 0.0f, 89.0f);
}

void AnimatedImpostor::set_poses(int p_poses) {
	poses = CLAMP(p_poses, 1, 128);
}

void AnimatedImpostor::set_frame_size(int p_texels) {
	frame_size = CLAMP(p_texels, 16, 512);
}

void AnimatedImpostor::_bind_methods() {
	ShaderIncludeDB::register_built_in_include_file(CARD_INCLUDE_PATH, CARD_INCLUDE);

	ClassDB::bind_method(D_METHOD("bake", "mesh", "animation", "clips", "materials"), &AnimatedImpostor::bake, DEFVAL(PackedStringArray()), DEFVAL(TypedArray<BaseMaterial3D>()));
	ClassDB::bind_method(D_METHOD("set_material", "material"), &AnimatedImpostor::set_material);
	ClassDB::bind_method(D_METHOD("get_material"), &AnimatedImpostor::get_material);
	ClassDB::bind_method(D_METHOD("is_baked"), &AnimatedImpostor::is_baked);
	ClassDB::bind_method(D_METHOD("is_made_for", "mesh"), &AnimatedImpostor::is_made_for);
	ClassDB::bind_method(D_METHOD("set_views", "views"), &AnimatedImpostor::set_views);
	ClassDB::bind_method(D_METHOD("get_views"), &AnimatedImpostor::get_views);
	ClassDB::bind_method(D_METHOD("set_tilts", "tilts"), &AnimatedImpostor::set_tilts);
	ClassDB::bind_method(D_METHOD("get_tilts"), &AnimatedImpostor::get_tilts);
	ClassDB::bind_method(D_METHOD("set_max_tilt", "degrees"), &AnimatedImpostor::set_max_tilt);
	ClassDB::bind_method(D_METHOD("get_max_tilt"), &AnimatedImpostor::get_max_tilt);
	ClassDB::bind_method(D_METHOD("set_poses", "poses"), &AnimatedImpostor::set_poses);
	ClassDB::bind_method(D_METHOD("get_poses"), &AnimatedImpostor::get_poses);
	ClassDB::bind_method(D_METHOD("set_frame_size", "texels"), &AnimatedImpostor::set_frame_size);
	ClassDB::bind_method(D_METHOD("get_frame_size"), &AnimatedImpostor::get_frame_size);
	ClassDB::bind_method(D_METHOD("get_clip_poses"), &AnimatedImpostor::get_clip_poses);
	ClassDB::bind_method(D_METHOD("get_card_coverage"), &AnimatedImpostor::get_card_coverage);
	ClassDB::bind_method(D_METHOD("get_texture_memory"), &AnimatedImpostor::get_texture_memory);
	ClassDB::bind_method(D_METHOD("get_card_mesh"), &AnimatedImpostor::get_card_mesh);
	ClassDB::bind_method(D_METHOD("get_albedo_images"), &AnimatedImpostor::get_albedo_images);
	ClassDB::bind_method(D_METHOD("get_normal_images"), &AnimatedImpostor::get_normal_images);
	ClassDB::bind_method(D_METHOD("get_frame_rect", "pose", "tilt", "view"), &AnimatedImpostor::get_frame_rect);
	ClassDB::bind_method(D_METHOD("get_frame_layer", "pose", "tilt", "view"), &AnimatedImpostor::get_frame_layer);
	ClassDB::bind_method(D_METHOD("_set_data", "data"), &AnimatedImpostor::_set_data);
	ClassDB::bind_method(D_METHOD("_get_data"), &AnimatedImpostor::_get_data);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "views", PROPERTY_HINT_RANGE, "1,64,1"), "set_views", "get_views");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "tilts", PROPERTY_HINT_RANGE, "1,16,1"), "set_tilts", "get_tilts");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "max_tilt", PROPERTY_HINT_RANGE, "0,89,0.1,degrees"), "set_max_tilt", "get_max_tilt");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "poses", PROPERTY_HINT_RANGE, "1,128,1"), "set_poses", "get_poses");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "frame_size", PROPERTY_HINT_RANGE, "16,512,8,suffix:px"), "set_frame_size", "get_frame_size");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "material", PROPERTY_HINT_RESOURCE_TYPE, "ShaderMaterial"), "set_material", "get_material");
	ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "_data", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_STORAGE | PROPERTY_USAGE_INTERNAL), "_set_data", "_get_data");
}
