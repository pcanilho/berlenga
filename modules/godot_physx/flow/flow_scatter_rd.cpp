/**************************************************************************/
/*  flow_scatter_rd.cpp                                                   */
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

#include "flow_scatter_rd.h"

#include "core/config/project_settings.h"
#include "servers/rendering/renderer_rd/renderer_scene_render_rd.h"
#include "servers/rendering/renderer_rd/storage_rd/light_storage.h"
#include "servers/rendering/renderer_rd/storage_rd/texture_storage.h"
#include "servers/rendering/rendering_device.h"
#include "servers/rendering/rendering_device_binds.h"
#include "servers/rendering/rendering_server_globals.h"

namespace {

// Shared by both passes (binding 5 in each), spliced in where a pass has @PARAMS_BLOCK@. A plain string, not a
// macro: a raw string literal can't span lines inside a #define on GCC / Clang (MSVC took it).
const char *PARAMS_BLOCK = R"(
layout(set = 0, binding = 5, std140) uniform Params {
	mat4 inv_view_projection; // clip -> world meters
	vec4 camera; // xyz meters; w: units per meter
	uvec4 level[10]; // NvFlowSparseLevelParams
	vec4 block_size; // Flow units; w: step scale (cells)
	ivec4 counts; // x: layerAndLevel, y: lights, z: shadow steps, w: max steps
	vec4 world_min; // Flow units
	vec4 world_max;
	vec4 albedo; // rgb; w: strength
	vec4 misc; // x: sigma per meter per unit smoke, y: anisotropy, z: shadow reach (m), w: 1 = sample light shadows
	ivec4 size; // xy: the frame; zw: the scattering texture (the frame / res.x)
	ivec4 res; // x: frame pixels per scattering texel, each way; y: frame index (jitter); z: 1 = temporal blending, w: 1 = a history to blend
	vec4 ambient; // rgb: ambient color (linear, * energy); w: sky contribution
	vec4 sky; // xy: the sky octmap's uv border; z: its last mip; w: 1 = ambient light on, plus sky energy * 2 (see below)
	vec4 sky_xform[3]; // rows: world direction -> sky direction
	mat4 world_to_view; // meters -> the view space Godot's directional light buffer is in
	mat4 view_to_world;
	ivec4 sun; // x: directional lights to use (0: none); y: 1 = sample their shadow cascades; z: 1 = diffuse transmission
	mat4 prev_view_projection; // world meters -> the previous frame's clip space (temporal blending)
	vec4 sun_map_xform[3]; // rows: world meters -> the sun's volumetric shadow map (u, v, depth in 0..1)
	vec4 sun_map; // xyz: world direction toward the light it is built from; w: 1 = present
	vec4 sky_map_xform[3]; // rows: world meters -> the sky's volumetric shadow map (built looking down)
	vec4 sky_map; // x: single-scattering albedo; y: ground albedo; z: weight of the scattering orders past the octaves; w: 1 = present
	vec4 ground; // rgb: the ground's colour (linear), which the ground albedo scales
} p;

// The world distance (meters) to what a frame pixel shows (reverse Z: 0 is the far plane), at most
// SKY_DISTANCE: it is kept in a 16-bit float, whose largest value is 65504, and a larger one (the sky)
// would no longer match itself there, so the sky's texels would neither blend over time nor upsample.
const float SKY_DISTANCE = 60000.0;
float scene_distance(ivec2 frame_px, float depth) {
	if (depth <= 1e-7) {
		return SKY_DISTANCE;
	}
	vec2 uv = (vec2(frame_px) + 0.5) / vec2(p.size.xy);
	vec4 h = p.inv_view_projection * vec4(uv * 2.0 - 1.0, depth, 1.0);
	return min(length(h.xyz / h.w - p.camera.xyz), SKY_DISTANCE);
}
)";

// The light behind the gas that comes through it by multiple scattering (needs background_tex and the parameters).
const char *DIFFUSE_BLOCK = R"(
// The beam's spread as it crosses the gas, over the gas's depth.
const float DIFFUSE_SPREAD = 0.33;

// The view direction through a frame pixel (unit length).
vec3 pixel_dir(vec2 frame_px) {
	vec2 uv = frame_px / vec2(p.size.xy);
	vec4 h = p.inv_view_projection * vec4(uv * 2.0 - 1.0, 1.0, 1.0);
	return normalize(h.xyz / h.w - p.camera.xyz);
}

// A bright, forward-scattering gas passes the scene behind it on, not only along its direct beam (Beer's law,
// what Flow draws) but scattered on through it, spread out: diffuse transmission. Two-stream with the
// similarity relations (Meador and Weaver 1980; tau' = (1 - g) w tau scattering, (1 - w) tau absorption): the
// total transmittance 1 / (1 + 3/4 tau'), absorbed by diffusion theory's exp(-sqrt(3 tau_a (tau_a + tau'))). The
// scattered part beyond the direct beam comes from the scene behind, blurred by its spread: Premoze et al. 2004
// blur the background by the beam's spatial spread (taken here as a third of the gas's depth crossed), sampled
// from the frame behind with a disk of taps, as phenomenological transparency blurs it (McGuire and Mara 2017).
// Of the light the gas sends toward the camera, that share is the scene behind rather than the gas's own
// lighting, so it replaces that much of the gas's light (where the scene behind looks like the gas's own light,
// nothing changes: blue sky behind a cloud, or shadowed snow behind powder, shows through).
vec3 diffuse_transmission(ivec2 px, float coverage, vec3 light, float scene_dist) {
	float t_beam = 1.0 - coverage;
	float tau = -log(max(t_beam, 1e-4));
	vec3 w = clamp(p.albedo.rgb * p.sky_map.x, vec3(0.0), vec3(0.999));
	float g = p.misc.y;
	vec3 tau_s = (1.0 - g) * w * tau;
	vec3 tau_a = (1.0 - w) * tau;
	vec3 t_total = exp(-sqrt(3.0 * tau_a * (tau_a + tau_s))) / (1.0 + 0.75 * tau_s);
	vec3 share = clamp(t_total - t_beam, vec3(0.0), vec3(coverage));
	if (max(share.r, max(share.g, share.b)) < 1e-3) {
		return vec3(0.0);
	}
	// The gas's depth crossed (meters, at smoke 1) and the blur's radius in pixels at the scene's distance.
	float depth_m = tau / max(p.misc.x, 1e-3);
	float spread = clamp(depth_m * DIFFUSE_SPREAD, 0.0, 20.0);
	vec2 fp = vec2(px) + 0.5;
	float px_angle = max(length(pixel_dir(fp + vec2(1.0, 0.0)) - pixel_dir(fp)), 1e-6);
	float radius = clamp(spread / (max(min(scene_dist, 1000.0), 0.1) * px_angle), 0.0, 96.0);
	vec2 inv_size = 1.0 / vec2(p.size.xy);
	const vec2 DISK[12] = vec2[](vec2(-0.326, -0.406), vec2(-0.840, -0.074), vec2(-0.696, 0.457), vec2(-0.203, 0.621), vec2(0.962, -0.195), vec2(0.473, -0.480), vec2(0.519, 0.767), vec2(0.185, -0.893), vec2(0.507, 0.064), vec2(0.896, 0.412), vec2(-0.322, -0.933), vec2(-0.792, -0.598));
	vec3 bg = textureLod(background_tex, fp * inv_size, 0.0).rgb;
	for (int i = 0; i < 12; i++) {
		bg += textureLod(background_tex, (fp + DISK[i] * radius) * inv_size, 0.0).rgb;
	}
	bg *= 1.0 / 13.0;
	return share * (bg - light);
}
)";

const char *SCATTER_SHADER = R"(
#[compute]
#version 450

#ifdef LIGHT_PASS
layout(local_size_x = 4, local_size_y = 4, local_size_z = 4) in;
#else
layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;
#endif
@PARAMS_BLOCK@

// Flow's density atlas (r: temperature, b: sun light, a: smoke) and its
// sparse table; see NvFlowShader.hlsli for the lookups ported below.
layout(set = 0, binding = 0) uniform sampler3D density_tex;
layout(set = 0, binding = 1, std430) restrict readonly buffer Table {
	uint table_data[];
};
layout(set = 0, binding = 2) uniform sampler2D depth_tex;
// The scattered light (rgb) and the scene distance its texel stands for (a,
// meters), at the scattering resolution; the upsample pass adds it to the frame.
#ifndef DRAW_PASS
layout(set = 0, binding = 3, rgba16f) uniform restrict writeonly image2D scatter_img;
#endif

struct Light {
	vec4 position_range;
	vec4 color_decay;
	vec4 direction_cutoff;
	vec4 spot;
	mat4 shadow_matrix;
	vec4 atlas_rect;
	vec4 shadow; // x: opacity, y: bias, zw: omni flip offset
};
layout(set = 0, binding = 4, std430) restrict readonly buffer Lights {
	Light lights[];
};

// Godot's shadow atlas (omni: dual paraboloid; spot: projected).
layout(set = 0, binding = 6) uniform sampler2D shadow_atlas;

// Godot's directional lights for this frame (as light_data_inc.glsl; std140, view space) and their
// shadow cascades, as its volumetric fog reads them.
struct DirectionalLightData {
	vec3 direction; // toward the light
	float energy;
	vec3 color;
	float size;
	float specular;
	uint mask;
	float softshadow_angle;
	float soft_shadow_scale;
	bool blend_splits;
	float shadow_opacity;
	float fade_from;
	float fade_to;
	uvec2 pad;
	uint bake_mode;
	float volumetric_fog_energy;
	vec4 shadow_bias;
	vec4 shadow_normal_bias;
	vec4 shadow_transmittance_bias;
	vec4 shadow_z_range;
	vec4 shadow_soft_reach;
	vec4 shadow_split_offsets;
	mat4 shadow_matrix1;
	mat4 shadow_matrix2;
	mat4 shadow_matrix3;
	mat4 shadow_matrix4;
	vec2 uv_scale1;
	vec2 uv_scale2;
	vec2 uv_scale3;
	vec2 uv_scale4;
	vec4 projector_rect;
	vec4 projector_u;
	vec4 projector_v;
	vec4 volume_shadow_u;
	vec4 volume_shadow_v;
	vec4 volume_shadow_w;
	vec4 smoke_shadow_u;
	vec4 smoke_shadow_v;
	vec4 smoke_shadow_w;
	vec4 smoke_shadow_params;
};
layout(set = 0, binding = 8, std140) uniform DirectionalLights {
	DirectionalLightData data[MAX_DIRECTIONAL_LIGHTS];
} directional_lights;
layout(set = 0, binding = 9) uniform sampler2D directional_shadow_atlas;
#ifndef SHADOW_PASS
// The gas's optical depth from the sun's side (the volumetric shadow map, see the shadow pass below).
layout(set = 0, binding = 11) uniform sampler3D sun_map_tex;
// The same from straight above: the gas between a point and the sky.
layout(set = 0, binding = 12) uniform sampler3D sky_map_tex;
#endif

// The sky's radiance octmap (Godot's reflections and volumetric fog read it).
#ifdef SKY_ARRAY
layout(set = 0, binding = 7) uniform sampler2DArray sky_tex;
#else
layout(set = 0, binding = 7) uniform sampler2D sky_tex;
#endif

vec2 oct_wrap(vec2 v) {
	return (1.0 - abs(v.yx)) * mix(vec2(-1.0), vec2(1.0), greaterThanEqual(v.xy, vec2(0.0)));
}

// As oct_inc.glsl's vec3_to_oct_with_border.
vec2 sky_uv(vec3 n) {
	n /= (abs(n.x) + abs(n.y) + abs(n.z));
	vec2 uv = n.z >= 0.0 ? n.xy : oct_wrap(n.xy);
	uv = uv * 0.5 + 0.5;
	return uv * p.sky.y + p.sky.x;
}

vec3 sky_radiance(vec3 world_dir, float lod) {
	vec3 d = vec3(dot(p.sky_xform[0].xyz, world_dir), dot(p.sky_xform[1].xyz, world_dir), dot(p.sky_xform[2].xyz, world_dir));
#ifdef SKY_ARRAY
	return textureLod(sky_tex, vec3(sky_uv(d), lod), 0.0).rgb;
#else
	return textureLod(sky_tex, sky_uv(d), lod).rgb;
#endif
}

// The average light of the sky's upper (side 1) or lower (side -1) half, as the gas takes it in from all
// around: five taps (straight up or down and four at 30 degrees from the horizon) two mips above the last.
// The last mip alone averages the whole sphere, sky and ground together, and loses the sky's blue.
vec3 sky_hemisphere(float side) {
	float lod = max(p.sky.z - 4.0, 0.0);
	const float c = 0.8660254;
	const float e = 0.5;
	return (sky_radiance(vec3(0.0, side, 0.0), lod) + sky_radiance(vec3(c, e * side, 0.0), lod) + sky_radiance(vec3(-c, e * side, 0.0), lod) + sky_radiance(vec3(0.0, e * side, c), lod) + sky_radiance(vec3(0.0, e * side, -c), lod)) * 0.2;
}

#define BLOCK_DIM_BITS (p.level[1].xyz)
#define TABLE_DIM_LESS_ONE (p.level[2].xyz)
#define TABLE_DIM_BITS_X (p.level[3].x)
#define TABLE_DIM_BITS_XY (p.level[3].y)
#define LOCATION_OFFSET (p.level[3].w)
#define BLOCK_LEVEL_OFFSET_GLOBAL (p.level[4].z)
#define DIM_INV (uintBitsToFloat(p.level[7].xyz))

const uint NO_BLOCK = 0xFFFFFFFFu;

uint location_to_block(ivec4 loc) {
	uvec3 bucket = uvec3(loc.xyz) & TABLE_DIM_LESS_ONE;
	uint bucket1d = (bucket.z << TABLE_DIM_BITS_XY) | (bucket.y << TABLE_DIM_BITS_X) | bucket.x;
	uint range_begin = table_data[(bucket1d << 1u) + 0u];
	uint range_end = table_data[(bucket1d << 1u) + 1u];
	for (uint b = range_begin; b < range_end; b++) {
		uint i = (b << 2u) + LOCATION_OFFSET;
		if (int(table_data[i + 0u]) == loc.x && int(table_data[i + 1u]) == loc.y && int(table_data[i + 2u]) == loc.z && int(table_data[i + 3u]) == loc.w) {
			return b;
		}
	}
	return NO_BLOCK;
}

// One block lookup remembered (consecutive samples mostly share a block).
struct Accessor {
	ivec4 location;
	ivec3 offset; // virtual cell -> atlas texel
	bool valid;
};

void accessor_update(inout Accessor a, ivec4 loc) {
	if (loc == a.location) {
		return;
	}
	a.location = loc;
	uint b = location_to_block(loc);
	a.valid = false;
	if (b != NO_BLOCK) {
		uint v = table_data[b + BLOCK_LEVEL_OFFSET_GLOBAL];
		a.valid = (v >> 31u) != 0u;
		ivec3 base = ivec3(int((v << 1u) | 1u) & 0xFFF, int((v >> 10u) | 1u) & 0x7FF, int((v >> 20u) | 1u) & 0x7FF);
		a.offset = base - (loc.xyz << ivec3(BLOCK_DIM_BITS));
	}
}

// The density atlas at a point (Flow units); false where no block holds gas.
bool gas_at(vec3 pos, vec3 cell_inv, inout Accessor a, out vec4 r_gas) {
	vec3 vidxf = pos * cell_inv;
	ivec4 loc = ivec4(ivec3(floor(vidxf)) >> ivec3(BLOCK_DIM_BITS), p.counts.x);
	accessor_update(a, loc);
	if (!a.valid) {
		r_gas = vec4(0.0);
		return false;
	}
	r_gas = textureLod(density_tex, (vidxf + vec3(a.offset)) * DIM_INV, 0.0);
	return true;
}

// Its smoke alone.
bool smoke_at(vec3 pos, vec3 cell_inv, inout Accessor a, out float r_smoke) {
	vec4 gas;
	bool found = gas_at(pos, cell_inv, a, gas);
	r_smoke = gas.a;
	return found;
}

bool intersect_box(vec3 ro, vec3 rd_inv, vec3 bmin, vec3 bmax, out float t0, out float t1) {
	vec3 a = (bmin - ro) * rd_inv;
	vec3 b = (bmax - ro) * rd_inv;
	vec3 lo = min(a, b);
	vec3 hi = max(a, b);
	t0 = max(max(lo.x, lo.y), lo.z);
	t1 = min(min(hi.x, hi.y), hi.z);
	return t1 > max(t0, 0.0);
}

// Soft edge of a shadow in the gas, as Godot's volumetric fog (INV_FOG_FADE).
const float SHADOW_FADE = 10.0;

// How much of a light reaches pos_m (meters) past scene objects: its shadow, read
// from Godot's shadow atlas like volumetric_fog_process.glsl does.
float light_shadow(Light L, vec3 pos_m) {
	float opacity = L.shadow.x;
	if (opacity <= 0.001) {
		return 1.0;
	}
	float inv_range = 1.0 / L.position_range.w;
	if (L.direction_cutoff.w < -1.5) {
		// Omni: dual paraboloid.
		vec4 uv_rect = L.atlas_rect;
		vec3 local = (L.shadow_matrix * vec4(pos_m, 1.0)).xyz;
		float shadow_len = length(local);
		vec3 dir = shadow_len > 0.0 ? local / shadow_len : vec3(0.0, 0.0, 1.0);
		if (dir.z >= 0.0) {
			uv_rect.xy += L.shadow.zw;
		}
		dir.z = 1.0 + abs(dir.z);
		vec3 pos = vec3(dir.xy / dir.z, shadow_len - L.shadow.y);
		pos.z = 1.0 - pos.z * inv_range;
		pos.xy = uv_rect.xy + (pos.xy * 0.5 + 0.5) * uv_rect.zw;
		float depth = textureLod(shadow_atlas, pos.xy, 0.0).r;
		return mix(1.0 - opacity, 1.0, exp(min(0.0, pos.z - depth) / inv_range * SHADOW_FADE));
	}
	// Spot: projected.
	vec4 splane = L.shadow_matrix * vec4(pos_m, 1.0);
	splane.z -= L.shadow.y;
	float w = abs(splane.w) > 1e-6 ? splane.w : (splane.w >= 0.0 ? 1e-6 : -1e-6);
	splane /= w;
	vec2 uv = splane.xy * L.atlas_rect.zw + L.atlas_rect.xy;
	float depth = textureLod(shadow_atlas, uv, 0.0).r;
	return mix(1.0 - opacity, 1.0, exp(min(0.0, splane.z - depth) / inv_range * SHADOW_FADE));
}

// How much of directional light i reaches view-space point vpos past scene objects: its shadow cascades,
// as volumetric_fog_process.glsl reads them.
float sun_shadow(uint i, vec3 vpos) {
	float opacity = directional_lights.data[i].shadow_opacity;
	if (opacity <= 0.001 || p.sun.y == 0) {
		return 1.0;
	}
	float depth_z = -vpos.z;
	vec4 v = vec4(vpos, 1.0);
	vec4 coord;
	float z_range;
	if (depth_z < directional_lights.data[i].shadow_split_offsets.x) {
		coord = directional_lights.data[i].shadow_matrix1 * v;
		z_range = directional_lights.data[i].shadow_z_range.x;
	} else if (depth_z < directional_lights.data[i].shadow_split_offsets.y) {
		coord = directional_lights.data[i].shadow_matrix2 * v;
		z_range = directional_lights.data[i].shadow_z_range.y;
	} else if (depth_z < directional_lights.data[i].shadow_split_offsets.z) {
		coord = directional_lights.data[i].shadow_matrix3 * v;
		z_range = directional_lights.data[i].shadow_z_range.z;
	} else {
		coord = directional_lights.data[i].shadow_matrix4 * v;
		z_range = directional_lights.data[i].shadow_z_range.w;
	}
	coord /= coord.w;
	float depth = textureLod(directional_shadow_atlas, coord.xy, 0.0).r;
	float shadow = exp(min(0.0, coord.z - depth) * z_range * SHADOW_FADE);
	shadow = mix(shadow, 1.0, smoothstep(directional_lights.data[i].fade_from, directional_lights.data[i].fade_to, vpos.z));
	return mix(1.0 - opacity, 1.0, shadow);
}

// Light arriving through optical depth tau, single scattering plus the multiple-scattering octaves of
// Wrenninge et al. 2013 and Hillaire 2016 (octave i: scattering and extinction scaled by 0.5^i), so
// dense smoke isn't black on its far side as single scattering makes it.
// Henyey-Greenstein, normalized over the sphere (1 / 4 pi when isotropic), as Godot's volumetric fog and
// the path tracer (rt_volume_hg) weigh a light's scattering. (Ambient light comes from all around: no phase.)
float hg_phase(float c, float g) {
	float g2 = g * g;
	return (1.0 - g2) / (4.0 * 3.14159265 * pow(max(1.0 + g2 - 2.0 * g * c, 1e-4), 1.5));
}

// The multiple-scattering octaves (Wrenninge et al. 2013), times the single-scattering albedo per channel: the
// gas's colour times its scattering albedo (sky_map.x), as the path tracer weighs each scatter. Octave i stands
// for higher scattering orders, so it is weighed by that albedo to the i-th power relative to 0.9: the colour
// compounds over the orders as it does under path tracing (a grey-blue gas turns bluer and darker inside, a
// near-white one such as snow powder keeps nearly all of its many-times-scattered light). The orders past the
// third come as one more, wider octave: a geometric series in sky_map.z times the albedo.
// Fitted to the path tracer (docs/ideas/physx.md, "Flow raster light matches path tracing, refit"), each
// light on its own on test puffs under a real sky:
// - SUN_MS_GAIN: the octaves' light, over their sum.
// - SKY_MS_SHARE: the sky's and the ground's light already arrive from all around, so the octaves overcount it;
//   this share of it is left.
// - SKY_GAIN: the sky's light against the sun's (the path tracer's sky-only and sun-and-sky puffs, by colour as
//   well as brightness: too little sky leaves the gas neutral grey where the path tracer's has the sky's blue).
// - SKY_OCCLUSION: the sky reaches a point from the whole hemisphere, mostly along shorter paths out of the
//   gas than the one straight up the sky map holds.
// The densest smoke the gas is taken as: the path tracer's density majorant (RTSparseVolume::density_majorant),
// which clamps the smoke it tracks to it, and Flow's own opacity march (patched, misc/physx_patches 0010).
const float SMOKE_MAX = 2.0;
const int SHADOW_SLICES_MAX = 128; // _fit_shadow's cap
const float SUN_MS_GAIN = 1.0;
const float SKY_MS_SHARE = 0.08;
const float AMBIENT_ORDER_KEEP = 0.68;
// The single-scattering albedo the ambient terms were fitted at (test puffs, 0.75 to 0.92 by channel).
const float AMBIENT_FIT_ALBEDO = 0.85;
const float SKY_GAIN = 3.0;
// Fitted on test puffs lit from the side and from behind the camera: 0, the octaves scatter evenly.
const float MS_ECCENTRICITY = 0.0;
const float SKY_OCCLUSION = 0.15;
// The share of a point's sky and ground that lies toward the camera, past the gas the view ray crossed (a point
// at the foot of a cloud sees open sky and sunlit ground in front of it, not only the cloud above and its shadow
// below; as Unreal's cloud ambient occlusion widens its aperture from straight up to a hemisphere).
const float SKY_OPENING = 0.5;

// A light's in-scattering through optical depth tau, cos(view, light) c: single scattering and the octaves,
// each with its own phase. The orders past the first need gas around the point to scatter in: tau_around is
// the gas along the light's line through the point (both ways), and where it is thin the light is single
// scattering only (a powder-style ramp, as Schneider 2015 darkens thin cloud edges), so wisps stay see-through
// as under path tracing while the lit face of a deep cloud keeps its many-times-scattered light. Each
// scattering order spreads the light further from the light's direction, so octave i
// takes the anisotropy g * MS_ECCENTRICITY^i (Wrenninge et al. 2013's eccentricity attenuation, as Frostbite's
// clouds, Hillaire 2016): a cloud lit from behind the camera, where the first scattering's forward-leaning phase
// sends little back, still glows with its many-times-scattered light, as under path tracing.
// The single-scattering albedo per channel (raygen.glsl: smoke_color * albedo at each scatter).
vec3 ss_albedo() {
	return p.albedo.rgb * p.sky_map.x;
}
// The orders past the third: the sum over n >= 3 of q^n, q = sky_map.z * albedo.
vec3 octave_tail(vec3 alb, float k) {
	vec3 q = min(k * alb, vec3(0.98));
	return q * q * q / (1.0 - q);
}
// The orders past the third fade with depth no slower than diffusion theory allows: exp(-kappa tau), kappa =
// sqrt(3 (1 - w)(1 - w g)), the transport coefficient (as the sky's light below), where a fixed 1/8 left the far
// side of a dense cloud lit from behind it bright white against the path tracer's shaded blue-grey.
// Fitted against the path tracer on dense test puffs lit from in front and from behind, at albedo 0.9 and 0.99
// (docs/ideas/physx.md, "High-albedo gas: raster refit"): the octaves' slower fade (0.5, 0.25, 1/8 of the optical
// depth, Wrenninge et al.'s slab model) lit the shaded side of thick gas from inside, 20 to 30 levels brighter
// than the path tracer, which loses that light out of the gas's sides. Octave 1 fades as fast as the single
// scattering, octave 2 at 0.6 of it, and the tail at three times the transport coefficient, never under 1/2.
const float MS_OCTAVE1_FADE = 1.0;
const float MS_OCTAVE2_FADE = 0.6;
const float MS_TAIL_KAPPA = 3.0;
const float MS_TAIL_FADE_MIN = 0.5;
vec3 ms_light(float tau, float tau_around, float c, float g) {
	vec3 alb = ss_albedo();
	vec3 a = alb * (1.0 / 0.9);
	float thick = 1.0 - exp(-2.0 * tau_around);
	float e = MS_ECCENTRICITY;
	return (hg_phase(c, g) * exp(-tau) + thick * (hg_phase(c, g * e) * 0.5 * a * exp(-MS_OCTAVE1_FADE * tau) + hg_phase(c, g * e * e) * 0.25 * a * a * exp(-MS_OCTAVE2_FADE * tau) + hg_phase(c, g * e * e * e) * octave_tail(alb, p.sky_map.z) * exp(-max(MS_TAIL_KAPPA * sqrt(3.0 * (1.0 - alb) * (1.0 - alb * p.misc.y)), vec3(MS_TAIL_FADE_MIN)) * tau))) * (alb * SUN_MS_GAIN);
}

// The light from all around (sky above, ground below) through optical depth tau.
// Light arriving from all around is lost inside the gas only as fast as the gas absorbs it: by diffusion theory
// it fades with depth as exp(-tau sqrt(3 (1 - w)(1 - w g))) (the transport coefficient, as in Jensen et al.
// 2001's dipole), so in bright gas it reaches far deeper than in grey smoke, and deeper again in the channels
// the gas absorbs least (white gas under a blue sky goes blue inside, as under path tracing). The fit above
// holds for gas up to AMBIENT_FIT_ALBEDO; brighter gas lets the light in that much deeper.
vec3 ms_ambient(float tau_in, float tau_around_in) {
	vec3 alb = ss_albedo();
	vec3 a = alb * (1.0 / 0.9);
	float g = p.misc.y;
	float w0 = AMBIENT_FIT_ALBEDO;
	vec3 reach = min(sqrt(max((1.0 - alb) * (1.0 - alb * g), vec3(1e-5)) / ((1.0 - w0) * (1.0 - w0 * g))), vec3(1.0));
	vec3 tau = tau_in * reach;
	vec3 thick = vec3(1.0 - exp(-2.0 * tau_around_in));
	return SKY_MS_SHARE * (exp(-tau) + thick * (0.5 * a * exp(-0.5 * tau) + 0.25 * a * a * exp(-0.25 * tau) + octave_tail(alb, AMBIENT_ORDER_KEEP) * exp(-0.125 * tau))) * alb;
}

float ign(vec2 px) {
	return fract(52.9829189 * fract(dot(px, vec2(0.06711056, 0.00583715))));
}

// The ambient light reaching the gas from all around, as Godot's volumetric fog has it:
// the ambient color mixed with the sky (one isotropic tap up, one along the scattering
// direction, weighed by the anisotropy) by the sky contribution.
// ambient_down: the light from below (the sky's lower half: the ground it stands for, often bright snow), which
// lights the underside of the gas as the path tracer's bounces off the ground do.
bool gas_ambient(out vec3 ambient, out vec3 ambient_down) {
	bool ambient_on = p.sky.w > 0.5;
	ambient = vec3(0.0);
	ambient_down = vec3(0.0);
	if (ambient_on) {
		ambient = p.ambient.rgb;
		ambient_down = p.ambient.rgb;
		if (p.ambient.w > 0.0) {
			float sky_energy = p.sky.w - 1.0;
			vec3 isotropic = sky_hemisphere(1.0);
			vec3 isotropic_down = sky_hemisphere(-1.0);
			// Each half evenly (no tap along the view for the anisotropy: most of the light is scattered many
			// times, which spreads it evenly, and a tap toward the horizon greyed the sky's blue).
			ambient = mix(ambient, isotropic * sky_energy, p.ambient.w);
			ambient_down = mix(ambient_down, isotropic_down * sky_energy, p.ambient.w);
		}
	}
	return ambient_on;
}

// The light a point of gas at pos (Flow units) scatters toward -dir (dir: from the eye toward the point), per
// unit of its opacity: the lights, the sun and the sky around it. transmittance: how much of the gas between it
// and the eye lets the view through (the march's), g: the anisotropy its phase functions take.
// r_open (LIGHT_PASS): what is added where all of the view gets through, for a transmittance of 0.
#ifdef LIGHT_PASS
vec3 gas_in_light(vec3 pos, vec3 dir, float transmittance, float g, bool ambient_on, vec3 ambient, vec3 ambient_down, vec3 cell_inv, inout Accessor light_acc, out vec3 r_open) {
	vec3 ground_open = vec3(0.0);
	r_open = vec3(0.0);
#else
vec3 gas_in_light(vec3 pos, vec3 dir, float transmittance, float g, bool ambient_on, vec3 ambient, vec3 ambient_down, vec3 cell_inv, inout Accessor light_acc) {
#endif
	float upm = p.camera.w;
	float sigma = p.misc.x / upm; // per Flow unit, per unit smoke
	int light_count = p.counts.y;
	int shadow_steps = p.counts.z;
	vec3 in_light = vec3(0.0);
	vec3 pos_m = pos / upm;
	// The light the ground below sends up: the sun on it (in the gas's shadow), added in the sun loop, and
	// the sky's lower half.
	// With a ground albedo the ground is lit by the sky above (its own lower half is a stand-in ground,
	// often a dull brown, where a real snowfield under a blue sky is blue-white).
	vec3 ground_light = p.sky_map.y > 0.0 ? ambient * (p.sky_map.y * p.ground.rgb) : ambient_down;
	// The gas above and below the point, from the sky's map (-1: not known).
	float od_above = -1.0;
	float od_below = -1.0;
	float gas_floor_y = p.world_min.y / upm; // the ground under the point: the box's floor unless the sky's map knows better
#ifndef SHADOW_PASS
	if (ambient_on && p.sky_map.w > 0.5) {
		vec4 pm = vec4(pos_m, 1.0);
		vec3 sky_uvw = vec3(dot(p.sky_map_xform[0], pm), dot(p.sky_map_xform[1], pm), dot(p.sky_map_xform[2], pm));
		if (all(greaterThanEqual(sky_uvw, vec3(0.0))) && all(lessThanEqual(sky_uvw, vec3(1.0)))) {
			// All the gas above in one fetch; below, the whole column's depth less what lies above.
			od_above = textureLod(sky_map_tex, sky_uvw, 0.0).r;
			float od_column = textureLod(sky_map_tex, vec3(sky_uvw.xy, 1.0), 0.0).r;
			od_below = max(od_column - od_above, 0.0);
			// The bottom of the gas under the point (where the column stops gaining depth), found by bisection:
			// gas lying on the ground ends at the ground, so that is where the ground below it is lit.
			float lo = sky_uvw.z;
			float hi = 1.0;
			for (int k = 0; k < 6; k++) {
				float mid = 0.5 * (lo + hi);
				if (textureLod(sky_map_tex, vec3(sky_uvw.xy, mid), 0.0).r < od_column - 0.01) {
					lo = mid;
				} else {
					hi = mid;
				}
			}
			gas_floor_y = pos_m.y + (hi - sky_uvw.z) / p.sky_map_xform[2].y;
		}
	}
#endif
	for (int l = 0; l < light_count; l++) {
		Light L = lights[l];
		vec3 to_light = L.position_range.xyz - pos_m;
		float d = length(to_light);
		float range = L.position_range.w;
		if (d >= range || d <= 0.0) {
			continue;
		}
		vec3 ldir = to_light / d;
		// Godot's own omni falloff (light_functions / scene_forward).
		float nd = d / range;
		nd *= nd;
		nd *= nd;
		nd = max(1.0 - nd, 0.0);
		float atten = nd * nd * pow(max(d, 0.0001), -L.color_decay.w);
		if (L.direction_cutoff.w > -1.5) {
			float cutoff = L.direction_cutoff.w;
			float scos = max(dot(-ldir, L.direction_cutoff.xyz), cutoff);
			float rim = max(0.0001, (1.0 - scos) / (1.0 - cutoff));
			atten *= 1.0 - pow(rim, L.spot.x);
		}
		if (atten <= 0.0) {
			continue;
		}
		if (p.misc.w > 0.5) {
			// Scene objects between the light and the point.
			atten *= light_shadow(L, pos_m);
			if (atten <= 0.0) {
				continue;
			}
		}
		// Gas between the point and the light.
		float light_tau = 0.0;
		if (shadow_steps > 0) {
			float reach = min(d, p.misc.z) * upm;
			float ds = reach / float(shadow_steps);
			float od = 0.0;
			for (int s = 0; s < shadow_steps; s++) {
				float ls;
				smoke_at(pos + ldir * (ds * (float(s) + 0.5)), cell_inv, light_acc, ls);
				od += min(ls, SMOKE_MAX);
			}
			light_tau = od * sigma * ds;
		}
		in_light += L.color_decay.rgb * (atten * ms_light(light_tau, light_tau, dot(dir, ldir), g));
	}
	if (p.sun.x > 0) {
		vec3 vpos = (p.world_to_view * vec4(pos_m, 1.0)).xyz;
		for (int i = 0; i < p.sun.x; i++) {
			float fog_energy = directional_lights.data[i].volumetric_fog_energy;
			if (fog_energy <= 0.001) {
				continue;
			}
			vec3 ldir = normalize(mat3(p.view_to_world) * directional_lights.data[i].direction);
#ifndef SHADOW_PASS
			if (ambient_on && p.sky_map.y > 0.0 && ldir.y > 0.0) {
				// The sunlit ground below the point, in the gas's own shadow. On a slope the box's floor lies under
				// the snow, deep in the cloud's shadow, which darkened the gas toward its base.
				// The ground lies somewhere at or below both, and is not known here: of the box's floor (right
				// under gas floating above flat ground) and the gas's bottom (right for gas lying on a slope), the
				// better lit.
				float ground_sun_t = 1.0;
				float front_sun_t = 1.0;
				if (p.sun_map.w > 0.5 && dot(ldir, p.sun_map.xyz) > 0.9999) {
					// A sample off the sun's map (it is fitted to the gas, not to the box) tells nothing: it is
					// skipped; with both off it, the ground is out of the gas's shadow. (Taking an off-map sample as
					// lit let it outvote a shadowed one at the map's side.)
					float best = -1.0;
					for (int k = 0; k < 2; k++) {
						vec4 gm = vec4(pos_m.x, k == 0 ? p.world_min.y / upm : max(gas_floor_y, p.world_min.y / upm), pos_m.z, 1.0);
						vec3 g_uvw = vec3(dot(p.sun_map_xform[0], gm), dot(p.sun_map_xform[1], gm), dot(p.sun_map_xform[2], gm));
						if (all(greaterThanEqual(g_uvw.xy, vec2(0.0))) && all(lessThanEqual(g_uvw.xy, vec2(1.0)))) {
							// Below the map's last slice: all of its column lies toward the sun.
							best = max(best, exp(-textureLod(sun_map_tex, vec3(g_uvw.xy, clamp(g_uvw.z, 0.0, 1.0)), 0.0).r));
						}
					}
					ground_sun_t = best >= 0.0 ? best : 1.0;
					// The ground the point sees toward the camera, past its foot (two heights out): sunlit when the sun
					// is behind the camera, in the gas's own shadow when the sun is behind the gas. Taking it as always
					// lit gave the shaded foot of a back-lit cloud the sunlit snow's glow, 30 to 50 levels over the
					// path tracer.
					float gy = max(gas_floor_y, p.world_min.y / upm);
					vec2 hz = -dir.xz;
					hz = dot(hz, hz) > 1e-8 ? normalize(hz) : vec2(0.0);
					vec2 gxz = pos_m.xz + hz * (max(pos_m.y - gy, 1.0) * 2.0);
					vec4 fm = vec4(gxz.x, gy, gxz.y, 1.0);
					vec3 f_uvw = vec3(dot(p.sun_map_xform[0], fm), dot(p.sun_map_xform[1], fm), dot(p.sun_map_xform[2], fm));
					if (all(greaterThanEqual(f_uvw.xy, vec2(0.0))) && all(lessThanEqual(f_uvw.xy, vec2(1.0)))) {
						front_sun_t = exp(-textureLod(sun_map_tex, vec3(f_uvw.xy, clamp(f_uvw.z, 0.0, 1.0)), 0.0).r);
					}
				}
				// Of the ground the point sees, the part toward the camera (as far as the gas between them lets it see)
				// is that ground, the rest the ground below it.
				ground_light += directional_lights.data[i].color * (directional_lights.data[i].energy * fog_energy * ldir.y * mix(ground_sun_t, front_sun_t, transmittance) * p.sky_map.y) * p.ground.rgb;
#ifdef LIGHT_PASS
				ground_open += directional_lights.data[i].color * (directional_lights.data[i].energy * fog_energy * ldir.y * (front_sun_t - ground_sun_t) * p.sky_map.y) * p.ground.rgb;
#endif
			}
#endif
			float atten = sun_shadow(uint(i), vpos);
			if (atten <= 0.0) {
				continue;
			}
			float light_tau = 0.0;
			// The gas on along the sun's line past the point (the sun map's whole column less the gas
			// toward the sun): with it, how much gas surrounds the point to scatter light on.
			float tau_beyond = 0.0;
			vec3 map_uvw = vec3(-1.0);
#ifndef SHADOW_PASS
			if (p.sun_map.w > 0.5 && dot(ldir, p.sun_map.xyz) > 0.9999) {
				vec4 pm = vec4(pos_m, 1.0);
				map_uvw = vec3(dot(p.sun_map_xform[0], pm), dot(p.sun_map_xform[1], pm), dot(p.sun_map_xform[2], pm));
			}
			if (all(greaterThanEqual(map_uvw, vec3(0.0))) && all(lessThanEqual(map_uvw, vec3(1.0)))) {
				// All the gas toward the sun in one fetch (Frostbite's volumetric shadow maps).
				light_tau = textureLod(sun_map_tex, map_uvw, 0.0).r;
				tau_beyond = max(textureLod(sun_map_tex, vec3(map_uvw.xy, 1.0), 0.0).r - light_tau, 0.0);
			} else
#endif
			if (shadow_steps > 0) {
				float ds = p.misc.z * upm / float(shadow_steps);
				float od = 0.0;
				for (int s = 0; s < shadow_steps; s++) {
					float ls;
					smoke_at(pos + ldir * (ds * (float(s) + 0.5)), cell_inv, light_acc, ls);
					od += min(ls, SMOKE_MAX);
				}
				light_tau = od * sigma * ds;
			}
			in_light += directional_lights.data[i].color * (directional_lights.data[i].energy * fog_energy * atten * ms_light(light_tau, light_tau + tau_beyond, dot(dir, ldir), g));
		}
	}
	if (ambient_on) {
		// How much of the sky the point sees: the gas straight above it (a short march up).
		vec3 sky_t = ms_ambient(0.0, 0.0);
		vec3 ground_t = sky_t;
		if (od_above >= 0.0) {
			// Straight up is not the only way out: a point near the face toward the camera also sees the sky past
			// it, over about half its hemisphere, as far as the gas between it and the camera lets through.
			// The orders past the first scatter in the gas all along the vertical through the point (both ways, as
			// the sun's take the gas along its line): the top of a deep cloud glows with the light its body sends
			// back up, where judged by the gas above alone it drew single scattering only, dark.
			float od_around = (od_above + od_below) * SKY_OCCLUSION;
			sky_t = ms_ambient(od_above * SKY_OCCLUSION * (1.0 - SKY_OPENING * transmittance), od_around);
			ground_t = ms_ambient(od_below * SKY_OCCLUSION, od_around);
#ifdef LIGHT_PASS
			r_open = (ambient * ((ms_ambient(od_above * SKY_OCCLUSION * (1.0 - SKY_OPENING), od_around) - sky_t) * SKY_GAIN) + ground_open * ground_t) * 0.5;
#endif
		} else
		if (shadow_steps > 0) {
			float ds = p.misc.z * upm / float(shadow_steps);
			float od = 0.0;
			for (int s = 0; s < shadow_steps; s++) {
				float ls;
				smoke_at(pos + vec3(0.0, ds * (float(s) + 0.5), 0.0), cell_inv, light_acc, ls);
				od += min(ls, SMOKE_MAX);
			}
			// Multiple scattering, approximated as in Wrenninge et al. 2013 ("Oz: the great and
			// volumetric") and Hillaire 2016 (Frostbite sky and clouds): octaves of ever weaker,
			// ever less attenuated light, so dense smoke isn't black inside as single scattering
			// makes it.
			sky_t = ms_ambient(od * sigma * ds, od * sigma * ds);
		}
		// Each half of the sphere around the point: the sky above, the ground below.
		in_light += (ambient * (sky_t * SKY_GAIN) + ground_light * ground_t) * 0.5;
	}
	return in_light;
}

#if defined(DRAW_PASS) || defined(LIGHT_PASS)
// The gas drawn in one march (run() with p_draw): its own colour as Flow's ray march has it (misc/physx_patches 0010),
// and the light it scatters, from the same samples.
layout(set = 0, binding = 13, std140) uniform GasColour {
	vec4 ramp[RAMP_POINTS]; // rgb by temperature
	vec4 conf; // x: 1 / the temperature range; y: 1 = the ramp isn't black; z: 1 = density.b dims it, 2 = the sun's map does; w: 1 = light to scatter
	vec4 dim; // x: the least that is left of it; y: the share of the gas's optical depth that dims it; zw: from where to where toward the sun, meters
	vec4 light_origin; // meters: the light grid's low corner; w: its voxel size
	vec4 light_size; // xyz: its voxels in use
	vec4 light_inv; // xyz: 1 / (its voxel size x its texture's size)
} colour;

#endif

#if defined(LIGHT_PASS) || defined(DRAW_PASS) || defined(SHADOW_PASS)
// Per brick of BRICK cells of the density atlas, how many bricks away the nearest gas is, 0 where it holds some
// (OCCUPANCY_SHADER).
layout(set = 0, binding = 15) uniform sampler3D occupancy_tex;
#endif

#ifdef DRAW_PASS
// The light the gas scatters toward the eye, per unit of its opacity (LIGHT_PASS), as base 2 logarithms: where none of the view
// gets through to it, and where all of it does.
layout(set = 0, binding = 10) uniform sampler3D light_tex;
layout(set = 0, binding = 16) uniform sampler3D light_open_tex;

vec3 own_colour(vec4 gas, vec3 pos) {
	if (colour.conf.y < 0.5) {
		return vec3(0.0);
	}
	float at = clamp(gas.r * colour.conf.x, 0.0, 1.0) * float(RAMP_POINTS - 1);
	int k = min(int(at), RAMP_POINTS - 2);
	vec3 c = mix(colour.ramp[k].rgb, colour.ramp[k + 1].rgb, at - float(k));
	if (colour.conf.z > 1.5) {
		if (max(c.r, max(c.g, c.b)) > 0.0) {
			vec4 at_m = vec4(pos / p.camera.w, 1.0);
			vec3 uvw = clamp(vec3(dot(p.sun_map_xform[0], at_m), dot(p.sun_map_xform[1], at_m), dot(p.sun_map_xform[2], at_m)), vec3(0.0), vec3(1.0));
			vec2 toward = uvw.z - colour.dim.zw * length(p.sun_map_xform[2].xyz);
			float od = textureLod(sun_map_tex, vec3(uvw.xy, toward.x), 0.0).r;
			if (toward.y > 0.0) {
				od = max(od - textureLod(sun_map_tex, vec3(uvw.xy, toward.y), 0.0).r, 0.0);
			}
			c *= mix(exp(-colour.dim.y * od), 1.0, colour.dim.x);
		}
	} else if (colour.conf.z > 0.5) {
		c *= max(gas.b, 0.0);
	}
	return c;
}

// Flow's own march steps three quarters of a cell, and fire shows a longer step.
const float DRAW_STEP = 0.75;

// PCG (Jarzynski and Olano, "Hash Functions for GPU Rendering", JCGT 2020), as in Flow's march.
float white_noise(ivec2 px) {
	uint state = (uint(px.x) ^ (uint(px.y) << 16u)) * 747796405u + 2891336453u;
	uint word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
	return float(((word >> 22u) ^ word) & 0xFFFFu) / 65536.0;
}

// r_transmittance: what the gas lets through. r_light: the scattered light alone, per unit of opacity.
vec3 march(ivec2 px, ivec2 frame_px, float depth, out float r_transmittance, out vec3 r_light) {
	r_transmittance = 1.0;
	r_light = vec3(0.0);
#elif !defined(LIGHT_PASS)
vec3 march(ivec2 px, ivec2 frame_px, float depth) {
#endif
#ifndef LIGHT_PASS
	float upm = p.camera.w;
	vec2 uv = (vec2(frame_px) + 0.5) / vec2(p.size.xy);

	// The view ray, in Flow units, out to the scene (reverse Z: 0 is the far plane).
	vec4 near_h = p.inv_view_projection * vec4(uv * 2.0 - 1.0, 1.0, 1.0);
	vec4 far_h = p.inv_view_projection * vec4(uv * 2.0 - 1.0, max(depth, 1e-7), 1.0);
	vec3 cam = p.camera.xyz * upm;
	vec3 hit = far_h.xyz / far_h.w * upm;
	vec3 dir = hit - near_h.xyz / near_h.w * upm;
	float dir_len = length(dir);
	if (dir_len <= 0.0) {
		return vec3(0.0);
	}
	dir /= dir_len;
	float scene_t = depth > 1e-7 ? length(hit - cam) : 1e20;

	vec3 rd_inv = 1.0 / dir;
	float t0;
	float t1;
	if (!intersect_box(cam, rd_inv, p.world_min.xyz, p.world_max.xyz, t0, t1)) {
		return vec3(0.0);
	}
	t0 = max(t0, 0.0);
	t1 = min(t1, scene_t);
	if (t1 <= t0) {
		return vec3(0.0);
	}

	vec3 block = p.block_size.xyz;
	vec3 cell = block / vec3(p.level[0].xyz + 1u);
	vec3 cell_inv = 1.0 / cell;
	float step_len = min(min(cell.x, cell.y), cell.z) * p.block_size.w;
#ifdef DRAW_PASS
	step_len *= DRAW_STEP;
#endif
	float sigma = p.misc.x / upm; // per Flow unit, per unit smoke
#ifndef DRAW_PASS
	float g = p.misc.y;
#endif

	Accessor view_acc;
	view_acc.location = ivec4(0x40000000);
	view_acc.valid = false;
#ifndef DRAW_PASS
	Accessor light_acc;
	light_acc.location = ivec4(0x40000000);
	light_acc.valid = false;

	vec3 ambient;
	vec3 ambient_down;
	bool ambient_on = gas_ambient(ambient, ambient_down);
#endif

	float transmittance = 1.0;
	vec3 sum = vec3(0.0);
#ifdef DRAW_PASS
	vec3 own = vec3(0.0);
	bool scatters = colour.conf.w > 0.5;
	ivec3 brick = ivec3(-1);
	float empty = 0.0;
	vec3 cell_dir_inv = cell * rd_inv; // Flow units along the ray for a cell each way
#endif
	// The first step's offset: interleaved gradient noise (Jimenez 2014), moved every frame when the
	// result is blended over time, so the step pattern averages out instead of showing as bands.
	// Each step covers its own stretch of the ray, the last one cut short at the scene (stratified: the
	// sample falls at the same jittered place in every stretch), so the march neither skips the stretch
	// before its first sample nor runs a whole step past the scene.
#ifdef DRAW_PASS
	// (Nothing blends these over time, and gradient noise shows in fire as a weave: white noise, as Flow's own march.)
	float jitter = white_noise(px);
#else
	float jitter = ign(vec2(px) + (p.res.z != 0 ? 5.588238 * float(p.res.y & 63) : 0.0));
#endif
	float seg = t0;
	// The step budget counts the samples in gas only: a ray grazing the ground crosses long stretches of allocated
	// but empty blocks (the terrain floor's tiles, the air around the cloud) one cheap fetch a step, and with every
	// step counted it ran out there before reaching the gas, which then drew unlit, a dark band along its base
	// stepped by blocks. A hard cap of four times the budget bounds the empty stretches.
	int lit_steps = 0;
	for (int i = 0; lit_steps < p.counts.w && i < 4 * p.counts.w && seg < t1; i++) {
		float dt = min(step_len, t1 - seg);
		float t = seg + jitter * dt;
		vec3 pos = cam + dir * t;
#ifdef DRAW_PASS
		vec3 vidxf = pos * cell_inv;
		accessor_update(view_acc, ivec4(ivec3(floor(vidxf)) >> ivec3(BLOCK_DIM_BITS), p.counts.x));
		bool found = view_acc.valid;
		vec4 gas = vec4(0.0);
		if (found) {
			vec3 atlas = vidxf + vec3(view_acc.offset);
			ivec3 here = ivec3(atlas) / BRICK;
			if (here != brick) {
				brick = here;
				empty = texelFetch(occupancy_tex, brick, 0).r;
			}
			if (empty > 0.5) {
				// Nothing in this brick or the ones round it: on to where the ray leaves them, or its block.
				vec3 b_far = (mix(vec3(brick) - empty + 1.0, vec3(brick) + empty, greaterThan(dir, vec3(0.0))) * float(BRICK) - atlas) * cell_dir_inv;
				vec3 l_far = (mix(vec3(view_acc.location.xyz), vec3(view_acc.location.xyz + 1), greaterThan(dir, vec3(0.0))) * block - pos) * rd_inv;
				vec3 leave = min(b_far, l_far);
				seg = t + max(min(min(leave.x, leave.y), leave.z), 0.0) + step_len * 0.01;
				continue;
			}
			gas = textureLod(density_tex, atlas * DIM_INV, 0.0);
		}
		float smoke = gas.a;
#else
		float smoke;
		bool found = smoke_at(pos, cell_inv, view_acc, smoke);
#endif
		if (!found) {
			// An empty block: jump to where the ray leaves it.
			vec3 bmin = vec3(view_acc.location.xyz) * block;
			float b0;
			float b1;
			intersect_box(cam, rd_inv, bmin, bmin + block, b0, b1);
			seg = max(b1, t) + step_len * 0.01;
			continue;
		}
		if (smoke > 0.001) {
			lit_steps++;
			float alpha = 1.0 - exp(-min(smoke, SMOKE_MAX) * sigma * dt);
#ifdef DRAW_PASS
			float shows = transmittance * alpha;
			if (scatters) {
				vec3 at = (pos / upm - colour.light_origin.xyz) * colour.light_inv.xyz;
				sum += shows * exp2(mix(textureLod(light_tex, at, 0.0).rgb, textureLod(light_open_tex, at, 0.0).rgb, transmittance));
			}
			own += shows * own_colour(gas, pos);
#else
			vec3 in_light = gas_in_light(pos, dir, transmittance, g, ambient_on, ambient, ambient_down, cell_inv, light_acc);
			sum += transmittance * alpha * in_light;
#endif
			transmittance *= 1.0 - alpha;
			if (transmittance < 0.01) {
				break;
			}
		}
		seg += dt;
	}
	// Per unit of opacity (the upsample weighs it by Flow's own coverage).
	float opacity = 1.0 - transmittance;
#ifdef DRAW_PASS
	// The march stops at a hundredth: that much more or less, spread over the whole range, isn't seen; an edge there is.
	float whole = opacity > 1e-4 ? min(opacity / 0.99, 1.0) : 0.0;
	r_transmittance = 1.0 - whole;
	r_light = opacity > 1e-4 ? sum * p.albedo.w / opacity : vec3(0.0);
	return opacity > 1e-4 ? own * (whole / opacity) : vec3(0.0);
#endif
	return opacity > 1e-4 ? sum * p.albedo.w / opacity : vec3(0.0);
}
#endif

#ifdef SHADOW_PASS
// The gas's volumetric shadow map from the sun (Params p plus the box below; Frostbite's volumetric shadow
// maps, Hillaire 2015): per texel across the light, the optical depth from the sun's side of the box to each
// of its depth slices, so a point anywhere in or behind the gas reads the gas toward the sun in one fetch.
layout(set = 0, binding = 10, std140) uniform ShadowBox {
	vec4 origin; // meters: the box corner on the sun's side
	vec4 axis_u; // meters: the box's edges (u, v across the light; w along it, away from the sun)
	vec4 axis_v;
	vec4 axis_w;
	ivec4 res; // x: texels each way; y: steps along the light; z: depth slices
} box;
layout(set = 0, binding = 11, r16f) uniform restrict writeonly image3D shadow_img;

void main() {
	ivec2 px = ivec2(gl_GlobalInvocationID.xy);
	if (px.x >= box.res.x || px.y >= box.res.x) {
		return;
	}
	float upm = p.camera.w;
	vec3 cell = p.block_size.xyz / vec3(p.level[0].xyz + 1u);
	vec3 cell_inv = 1.0 / cell;
	int steps = max(box.res.y, 1);
	int slices = min(max(box.res.z, 1), SHADOW_SLICES_MAX);
	float ds = length(box.axis_w.xyz) / float(steps); // meters
	float sigma_ds = p.misc.x * ds;
	vec3 rd = box.axis_w.xyz * upm;
	rd = mix(rd, vec3(1e-6), lessThan(abs(rd), vec3(1e-6))); // straight down: no infinite distances below
	vec3 rd_inv = 1.0 / rd;
	// The texel's mean transmittance over its footprint, not the one column through its middle: four columns
	// on a rotated grid (a prefiltered shadow map, as Unreal's cloud shadow map is filtered spatially). One
	// column per texel aliased the gas's edge into a stair-stepped, hard-edged shadow on the ground.
	const vec2 SUB[4] = vec2[](vec2(-0.125, -0.375), vec2(0.375, -0.125), vec2(0.125, 0.375), vec2(-0.375, 0.125));
	// All four go down together, a slice at a time: one after the other they kept every slice in an array, more than a
	// phone's registers hold.
	vec3 ro[4];
	int at[4];
	float od[4];
	for (int j = 0; j < 4; j++) {
		vec2 uv = (vec2(px) + 0.5 + SUB[j]) / float(box.res.x);
		ro[j] = (box.origin.xyz + box.axis_u.xyz * uv.x + box.axis_v.xyz * uv.y) * upm;
		at[j] = 0;
		od[j] = 0.0;
	}
	Accessor a;
	a.location = ivec4(0x40000000);
	a.valid = false;
	ivec3 brick = ivec3(-1);
	float empty = 0.0;
	bvec3 up = greaterThan(rd, vec3(0.0));
	// Fixed steps along the light, jumping over the blocks Flow's sparse table holds no gas in, and in the others over
	// the bricks with none (the view march does the same); each slice takes the optical depth up to its middle.
	for (int k = 0; k < slices; k++) {
		int end = int(ceil((float(k) + 0.5) / float(slices) * float(steps) - 0.5)); // the first sample past the slice's middle
		float trans = 0.0;
		for (int j = 0; j < 4; j++) {
			int i = at[j];
			while (i < min(end, steps)) {
				float w = (float(i) + 0.5) / float(steps);
				vec3 pos = ro[j] + rd * w;
				vec3 vidxf = pos * cell_inv;
				accessor_update(a, ivec4(ivec3(floor(vidxf)) >> ivec3(BLOCK_DIM_BITS), p.counts.x));
				vec3 leave = (mix(vec3(a.location.xyz), vec3(a.location.xyz + 1), up) * p.block_size.xyz - pos) * rd_inv;
				if (a.valid) {
					vec3 atlas = vidxf + vec3(a.offset);
					ivec3 here = ivec3(atlas) / BRICK;
					if (here != brick) {
						brick = here;
						empty = texelFetch(occupancy_tex, brick, 0).r;
					}
					if (empty < 0.5) {
						od[j] += min(textureLod(density_tex, atlas * DIM_INV, 0.0).a, SMOKE_MAX) * sigma_ds;
						i++;
						continue;
					}
					leave = min(leave, (mix(vec3(brick) - empty + 1.0, vec3(brick) + empty, up) * float(BRICK) - atlas) * cell * rd_inv);
				}
				// No gas in this block, or in this brick and the ones round it: on to the first sample past them.
				i = max(i + 1, int(ceil((w + min(min(leave.x, leave.y), leave.z)) * float(steps) - 0.5)));
			}
			at[j] = i;
			trans += 0.25 * exp(-od[j]);
		}
		// Stored as optical depth again (the readers take exp(-od)).
		imageStore(shadow_img, ivec3(px, k), vec4(-log(max(trans, 1e-6))));
	}
}
#elif defined(GLOW_PASS)
// The gas glow grid (LightStorage::GasGlow): per voxel over the gas, the sun's and the lights' light it scatters (as the
// view march lights the gas, but evenly all around: phase isotropic, seen from below) times its opacity, and its
// opacity. The mips are
// built after; the opaque pass cone-traces them for the light the gas sends onto the surfaces around it.
layout(set = 0, binding = 13, std140) uniform GlowBox {
	vec4 origin; // meters: the grid's low corner; w: its voxel size (meters)
	ivec4 dims; // xyz: voxels
} glow_box;
layout(set = 0, binding = 14, rgba16f) uniform restrict writeonly image3D glow_img;

void main() {
	ivec3 v = ivec3(gl_GlobalInvocationID.xyz);
	if (any(greaterThanEqual(v, glow_box.dims.xyz))) {
		return;
	}
	float upm = p.camera.w;
	vec3 cell_inv = vec3(p.level[0].xyz + 1u) / p.block_size.xyz;
	float vox = glow_box.origin.w;
	vec3 center = (glow_box.origin.xyz + (vec3(v) + 0.5) * vox) * upm;
	// The voxel's mean smoke, from eight samples over it (a voxel spans several of Flow's cells).
	Accessor a;
	a.location = ivec4(0x40000000);
	a.valid = false;
	float smoke = 0.0;
	for (int k = 0; k < 8; k++) {
		vec3 o = vec3((k & 1) != 0 ? 0.25 : -0.25, (k & 2) != 0 ? 0.25 : -0.25, (k & 4) != 0 ? 0.25 : -0.25);
		float s;
		smoke_at(center + o * (vox * upm), cell_inv, a, s);
		smoke += min(s, SMOKE_MAX);
	}
	smoke *= 0.125;
	if (smoke <= 0.001) {
		imageStore(glow_img, v, vec4(0.0));
		return;
	}
	float alpha = 1.0 - exp(-smoke * p.misc.x * vox);
	// The sun's and the lights' light only: the sky's passes through the gas by scattering, and the gas reflects the
	// light around it (the sunlit ground's), both of which the opaque pass takes from the gas's optical depth (see
	// gas_glow in scene_forward_clustered.glsl).
	Accessor la;
	la.location = ivec4(0x40000000);
	la.valid = false;
	vec3 light = gas_in_light(center, vec3(0.0, -1.0, 0.0), 1.0, 0.0, false, vec3(0.0), vec3(0.0), cell_inv, la);
	imageStore(glow_img, v, vec4(light * (alpha * p.albedo.w), alpha));
}
#elif defined(LIGHT_PASS)
// The gas's light on a grid over it, which the march then reads at every step (an in-scattering lighting cache, as Unreal's
// heterogeneous volumes keep; Nubis Cubed's light voxel grid, SIGGRAPH 2023). It changes slowly over the gas, and costs
// far more than a step.
const float LIGHT_LEAST = 1e-4;
layout(set = 0, binding = 14, rgba16f) uniform restrict writeonly image3D light_img;
layout(set = 0, binding = 16, rgba16f) uniform restrict writeonly image3D light_open_img;

// Which of the 4 x 4 x 4 squares of two voxels each way round the group's voxels hold gas (one more than it on each side), and
// the sky's light, the same for all.
shared uint gas_near[2];
shared vec3 sky_up;
shared vec3 sky_down;

void main() {
	float upm = p.camera.w;
	vec3 cell_inv = vec3(p.level[0].xyz + 1u) / p.block_size.xyz;
	float vox = colour.light_origin.w;
	if (gl_LocalInvocationIndex == 0u) {
		gas_near[0] = 0u;
		gas_near[1] = 0u;
		vec3 up;
		vec3 down;
		gas_ambient(up, down);
		sky_up = up;
		sky_down = down;
	}
	barrier();
	Accessor a;
	a.location = ivec4(0x40000000);
	a.valid = false;
	// Up to four cells a time: one linear fetch between the (up to eight) bricks they lie in is below 1 where any holds gas.
	vec3 square = colour.light_origin.xyz * upm * cell_inv + vec3(ivec3(gl_WorkGroupID) * 4 + (ivec3(gl_LocalInvocationID) - 1) * 2) * (vox * upm * cell_inv);
	float wide = 2.0 * vox * upm * cell_inv.x;
	int n = max(int(round(wide)) / BRICK, 1);
	wide /= float(n);
	bool near = false;
	for (int i = 0; i < n * n * n && !near; i++) {
		vec3 mid = square + (vec3(i % n, (i / n) % n, i / (n * n)) + 0.5) * wide;
		accessor_update(a, ivec4(ivec3(floor(mid)) >> ivec3(BLOCK_DIM_BITS), p.counts.x));
		near = a.valid && textureLod(occupancy_tex, (mid + vec3(a.offset)) / (float(BRICK) * vec3(textureSize(occupancy_tex, 0))), 0.0).r < 0.999;
	}
	if (near) {
		atomicOr(gas_near[gl_LocalInvocationIndex >> 5u], 1u << (gl_LocalInvocationIndex & 31u));
	}
	barrier();
	ivec3 v = ivec3(gl_GlobalInvocationID);
	if (any(greaterThanEqual(v, ivec3(colour.light_size.xyz)))) {
		return;
	}
	// Only where a step in gas may read it: with gas less than a voxel from its middle.
	ivec3 first = (ivec3(gl_LocalInvocationID) + 1) >> 1;
	uint around[2] = uint[](0u, 0u);
	for (int k = 0; k < 8; k++) {
		ivec3 s = first + (ivec3(k, k >> 1, k >> 2) & 1);
		uint at = uint(s.x + s.y * 4 + s.z * 16);
		around[at >> 5u] |= 1u << (at & 31u);
	}
	if (((around[0] & gas_near[0]) | (around[1] & gas_near[1])) == 0u) {
		return;
	}
	vec3 center = (colour.light_origin.xyz + (vec3(v) + 0.5) * vox) * upm;
	vec3 open;
	vec3 light = gas_in_light(center, normalize(center - p.camera.xyz * upm + vec3(1e-4)), 0.0, p.misc.y, p.sky.w > 0.5, sky_up, sky_down, cell_inv, a, open);
	// Kept as logarithms: light fades exponentially with the gas it crosses, much of it within a voxel, and the mean of two
	// voxels' light would put a sunlit haze over the dense gas behind a plume's edge.
	imageStore(light_img, v, vec4(log2(max(light, vec3(LIGHT_LEAST))), 1.0));
	imageStore(light_open_img, v, vec4(log2(max(light + open, vec3(LIGHT_LEAST))), 1.0));
}
#elif defined(DRAW_PASS)
layout(set = 0, binding = 3, rgba16f) uniform restrict image2D color_img;
layout(set = 0, binding = 14) uniform sampler2D background_tex;
@DIFFUSE_BLOCK@

void main() {
	ivec2 px = ivec2(gl_GlobalInvocationID.xy);
	if (px.x >= p.size.x || px.y >= p.size.y) {
		return;
	}
	float depth = texelFetch(depth_tex, px, 0).r;
	float transmittance;
	vec3 light;
	vec3 own = march(px, px, depth, transmittance, light);
	float opacity = 1.0 - transmittance;
	if (opacity <= 0.0) {
		return;
	}
	vec4 c = imageLoad(color_img, px);
	c = vec4(own + light * opacity + c.rgb * transmittance, c.a * transmittance);
	if (p.sun.z != 0 && any(greaterThan(light, vec3(0.0)))) {
		c.rgb = max(c.rgb + diffuse_transmission(px, opacity, light, scene_distance(px, depth)), vec3(0.0));
	}
	imageStore(color_img, px, c);
}
#else
void main() {
	ivec2 px = ivec2(gl_GlobalInvocationID.xy);
	if (px.x >= p.size.z || px.y >= p.size.w) {
		return;
	}
	// The frame pixel this texel stands for: the middle of its res x res footprint.
	int r = p.res.x;
	ivec2 frame_px = min(px * r + r / 2, p.size.xy - 1);
	float depth = texelFetch(depth_tex, frame_px, 0).r;
	imageStore(scatter_img, px, vec4(march(px, frame_px, depth), scene_distance(frame_px, depth)));
}
#endif
)";

// Temporal blending of the scattered light at the scattering resolution (as Frostbite's and Godot's
// volumetric fog keep a history): this frame's texel over its reprojected history, the history clamped
// to this frame's 3x3 neighbourhood (Karis 2014) and dropped where the scene distance moved.
// The gas glow grid's next mip: each voxel the mean of the eight below it.
const char *GLOW_MIP_SHADER = R"(
#[compute]
#version 450

layout(local_size_x = 4, local_size_y = 4, local_size_z = 4) in;
layout(set = 0, binding = 0, rgba16f) uniform restrict readonly image3D src_img;
layout(set = 0, binding = 1, rgba16f) uniform restrict writeonly image3D dst_img;

void main() {
	ivec3 d = ivec3(gl_GlobalInvocationID.xyz);
	if (any(greaterThanEqual(d, imageSize(dst_img)))) {
		return;
	}
	ivec3 last = imageSize(src_img) - 1;
	vec4 sum = vec4(0.0);
	for (int k = 0; k < 8; k++) {
		sum += imageLoad(src_img, min(d * 2 + ivec3(k & 1, (k >> 1) & 1, (k >> 2) & 1), last));
	}
	imageStore(dst_img, d, sum * 0.125);
}
)";

// How far each brick of the density atlas is from gas, in bricks, so that rays step over the air round a plume, which is
// most of its blocks (empty space skipping by Chebyshev distance: Deakin and Knoll, "Accelerated Volume Rendering with
// Chebyshev Distance Maps", 2019; Mueller's "Smolder", SIGGRAPH 2026, steps over empty bricks too). First which bricks hold
// any, then the distance one axis after another.
const char *OCCUPANCY_SHADER = R"(
#[compute]
#version 450

layout(local_size_x = 4, local_size_y = 4, local_size_z = 4) in;
layout(set = 0, binding = 0) uniform sampler3D src_tex; // the density atlas, or the last pass's distances
layout(set = 0, binding = 1, r16f) uniform restrict writeonly image3D dst_img;
layout(push_constant, std430) uniform Pass {
	ivec4 axis; // xyz: the axis to look along; w: 1 = from the density atlas
} pass;

const int REACH = 4; // bricks

void main() {
	ivec3 b = ivec3(gl_GlobalInvocationID.xyz);
	ivec3 size = imageSize(dst_img);
	if (any(greaterThanEqual(b, size))) {
		return;
	}
	float result;
	if (pass.axis.w != 0) {
		// A sample in the brick reads up to a cell beyond it each way: BRICK + 2 cells, two a fetch (a linear fetch between
		// eight cells is above zero where any of them is).
		vec3 size_inv = 1.0 / vec3(textureSize(src_tex, 0));
		const int N = BRICK / 2 + 1;
		float smoke = 0.0;
		for (int z = 0; z < N; z++) {
			for (int y = 0; y < N; y++) {
				for (int x = 0; x < N; x++) {
					smoke = max(smoke, textureLod(src_tex, vec3(b * BRICK + ivec3(x, y, z) * 2) * size_inv, 0.0).a);
				}
			}
		}
		result = smoke > 0.001 * 0.125 ? 0.0 : float(REACH + 1);
	} else {
		result = texelFetch(src_tex, b, 0).r;
		for (int d = 1; d <= REACH; d++) {
			ivec3 lo = b - pass.axis.xyz * d;
			ivec3 hi = b + pass.axis.xyz * d;
			if (all(greaterThanEqual(lo, ivec3(0)))) {
				result = min(result, max(float(d), texelFetch(src_tex, lo, 0).r));
			}
			if (all(lessThan(hi, size))) {
				result = min(result, max(float(d), texelFetch(src_tex, hi, 0).r));
			}
		}
	}
	imageStore(dst_img, b, vec4(result));
}
)";

const char *TEMPORAL_SHADER = R"(
#[compute]
#version 450

layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;
@PARAMS_BLOCK@
layout(set = 0, binding = 2) uniform sampler2D depth_tex;
layout(set = 0, binding = 3, rgba16f) uniform restrict readonly image2D scatter_img;
layout(set = 0, binding = 6) uniform sampler2D history_tex;
layout(set = 0, binding = 7, rgba16f) uniform restrict writeonly image2D history_out;

const float HISTORY_WEIGHT = 0.9;

void main() {
	ivec2 px = ivec2(gl_GlobalInvocationID.xy);
	ivec2 low = p.size.zw;
	if (px.x >= low.x || px.y >= low.y) {
		return;
	}
	vec4 cur = imageLoad(scatter_img, px);
	vec4 result = cur;
	if (p.res.w != 0) {
		vec3 mn = cur.rgb;
		vec3 mx = cur.rgb;
		for (int j = -1; j <= 1; j++) {
			for (int i = -1; i <= 1; i++) {
				vec3 c = imageLoad(scatter_img, clamp(px + ivec2(i, j), ivec2(0), low - 1)).rgb;
				mn = min(mn, c);
				mx = max(mx, c);
			}
		}
		int r = p.res.x;
		ivec2 frame_px = min(px * r + r / 2, p.size.xy - 1);
		float depth = max(texelFetch(depth_tex, frame_px, 0).r, 1e-7);
		vec2 uv = (vec2(frame_px) + 0.5) / vec2(p.size.xy);
		vec4 h = p.inv_view_projection * vec4(uv * 2.0 - 1.0, depth, 1.0);
		vec4 prev = p.prev_view_projection * vec4(h.xyz / h.w, 1.0);
		vec2 prev_uv = prev.xy / prev.w * 0.5 + 0.5;
		if (prev.w > 0.0 && all(greaterThanEqual(prev_uv, vec2(0.0))) && all(lessThanEqual(prev_uv, vec2(1.0)))) {
			vec4 hist = textureLod(history_tex, prev_uv, 0.0);
			float moved = abs(hist.a - cur.a) / max(cur.a, 0.01);
			if (moved < 0.1) {
				result.rgb = mix(cur.rgb, clamp(hist.rgb, mn, mx), HISTORY_WEIGHT);
			}
		}
	}
	imageStore(history_out, px, result);
}
)";

// Adds the scattered light to the frame. At a reduced scattering resolution
// each frame pixel blends its four nearest texels, but trusts a texel less the
// further its scene distance is from the pixel's own -- so the glow behind a
// pillar doesn't bleed onto the pillar's edge.
const char *UPSAMPLE_SHADER = R"(
#[compute]
#version 450

layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;
@PARAMS_BLOCK@
layout(set = 0, binding = 2) uniform sampler2D depth_tex;
layout(set = 0, binding = 3, rgba16f) uniform restrict readonly image2D scatter_img;
layout(set = 0, binding = 4, rgba16f) uniform restrict image2D color_img;
layout(set = 0, binding = 6) uniform sampler2D coverage_tex;
// The frame behind the gas (before Flow drew it), for the light that comes through by multiple scattering.
layout(set = 0, binding = 7) uniform sampler2D background_tex;

@DIFFUSE_BLOCK@
void main() {
	ivec2 px = ivec2(gl_GlobalInvocationID.xy);
	if (px.x >= p.size.x || px.y >= p.size.y) {
		return;
	}
	int r = p.res.x;
	vec3 light;
	if (r <= 1) {
		light = imageLoad(scatter_img, px).rgb;
	} else {
		float d = scene_distance(px, texelFetch(depth_tex, px, 0).r);
		// A joint bilateral upsample (Kopf et al. 2007): the 4x4 texels around the pixel, by a Gaussian
		// of their distance (wider and smoother than the bilinear tent, so the texel grid does not show
		// where the gas thins out) and by how close their scene distance is to the pixel's.
		// The gap a texel may have and still be the same surface: the slope of the pixel's own surface
		// across a texel or two (a floor seen at a grazing angle changes distance fast from row to row,
		// and its light must still blend there, or it steps at every texel row). Each way the smaller
		// of the two one-sided differences, so an edge next to the pixel does not widen it.
		ivec2 hi_px = p.size.xy - 1;
		float dxp = scene_distance(min(px + ivec2(r, 0), hi_px), texelFetch(depth_tex, min(px + ivec2(r, 0), hi_px), 0).r);
		float dxm = scene_distance(max(px - ivec2(r, 0), ivec2(0)), texelFetch(depth_tex, max(px - ivec2(r, 0), ivec2(0)), 0).r);
		float dyp = scene_distance(min(px + ivec2(0, r), hi_px), texelFetch(depth_tex, min(px + ivec2(0, r), hi_px), 0).r);
		float dym = scene_distance(max(px - ivec2(0, r), ivec2(0)), texelFetch(depth_tex, max(px - ivec2(0, r), ivec2(0)), 0).r);
		float slope = max(min(abs(dxp - d), abs(dxm - d)), min(abs(dyp - d), abs(dym - d))) / max(d, 0.01);
		float tolerance = 0.03 + 2.0 * slope;
		vec2 f = (vec2(px) + 0.5) / float(r) - 0.5;
		ivec2 base = ivec2(floor(f));
		ivec2 hi = p.size.zw - 1;
		vec3 sum = vec3(0.0);
		float total = 0.0;
		vec3 nearest = vec3(0.0);
		float nearest_gap = 1e30;
		for (int j = -1; j < 3; j++) {
			for (int i = -1; i < 3; i++) {
				vec4 t = imageLoad(scatter_img, clamp(base + ivec2(i, j), ivec2(0), hi));
				if (all(equal(t.rgb, vec3(0.0)))) {
					// A texel whose march found no gas (its ray met the scene first) has no light to give, rather
					// than a dark one: blended in, it darkened the gas along where it meets the ground.
					continue;
				}
				vec2 offset = vec2(base + ivec2(i, j)) - f;
				float spatial = exp(-dot(offset, offset) * (1.0 / (2.0 * 0.7 * 0.7)));
				float gap = abs(t.a - d) / max(d, 0.01);
				float g4 = gap / tolerance;
				g4 *= g4;
				float weight = spatial / (1.0 + g4 * g4);
				sum += t.rgb * weight;
				total += weight;
				if (gap < nearest_gap) {
					nearest_gap = gap;
					nearest = t.rgb;
				}
			}
		}
		light = total > 1e-4 ? sum / total : nearest;
	}
	// The light is the gas's own per unit of opacity; the opacity is Flow's, from the ray march that drew the
	// gas (its transmittance in alpha), so light and coverage come from the same samples: two marches with
	// their own jitter disagree at thin edges, where the light then fell short of the drawn gas as a dark,
	// dotted rim.
	float coverage = 1.0 - clamp(texelFetch(coverage_tex, px, 0).a, 0.0, 1.0);
	if (all(equal(light, vec3(0.0))) && coverage > 0.004) {
		// Gas Flow drew where this march found none: a sliver cut by the scene (gas lying on the ground, where
		// the two marches end at the surface a step apart). Its light is its neighbours' (a hole fill), or the
		// sliver shows Flow's own unlit colour as a dark seam along the ground.
		ivec2 c0 = px / max(r, 1);
		ivec2 hi = p.size.zw - 1;
		vec3 fill = vec3(0.0);
		float n = 0.0;
		for (int j = -2; j <= 2; j++) {
			for (int i = -2; i <= 2; i++) {
				vec3 t = imageLoad(scatter_img, clamp(c0 + ivec2(i, j), ivec2(0), hi)).rgb;
				if (any(greaterThan(t, vec3(0.0)))) {
					fill += t;
					n += 1.0;
				}
			}
		}
		light = n > 0.0 ? fill / n : light;
	}
	if (all(equal(light, vec3(0.0)))) {
		return;
	}
	vec4 c = imageLoad(color_img, px);
	c.rgb += light * coverage;
	if (p.sun.z != 0) {
		c.rgb = max(c.rgb + diffuse_transmission(px, coverage, light, scene_distance(px, texelFetch(depth_tex, px, 0).r)), vec3(0.0));
	}
	imageStore(color_img, px, c);
}
)";

// sizeof(LightStorage::DirectionalLightData) (private there): the std140 struct in the shader above.
constexpr uint32_t DIRECTIONAL_LIGHT_DATA_SIZE = 672;

constexpr int OCCUPANCY_BRICK = 4; // cells each way; even
constexpr int LIGHT_VOXELS = 64 * 64 * 64; // the light grid's, at most
constexpr int LIGHT_SIDE = 128; // and each way

constexpr uint32_t PARAMS_WORDS = 16 + 4 + 40 + 4 * 8 + 4 * 5 + 16 * 2 + 4 + 16 + 16 + 16 + 4;

RID compile(RenderingDevice *p_rd, const char *p_source, const char *p_name, bool p_sky_array = false, const char *p_pass_define = nullptr) {
	Ref<RDShaderFile> file;
	file.instantiate();
	String source = String(p_source).replace("@PARAMS_BLOCK@", PARAMS_BLOCK).replace("@DIFFUSE_BLOCK@", DIFFUSE_BLOCK);
	String defines = vformat("#define MAX_DIRECTIONAL_LIGHTS %d\n", (int)RendererSceneRender::MAX_DIRECTIONAL_LIGHTS);
	defines += vformat("#define BRICK %d\n", OCCUPANCY_BRICK);
	defines += vformat("#define RAMP_POINTS %d\n", (int)FlowBackend::Settings::COLORMAP_POINTS);
	if (p_sky_array) {
		defines += "#define SKY_ARRAY\n";
	}
	if (p_pass_define != nullptr) {
		defines += vformat("#define %s\n", p_pass_define);
	}
	source = source.replace("#version 450\n", "#version 450\n" + defines);
	ERR_FAIL_COND_V_MSG(file->parse_versions_from_text(source) != OK, RID(), vformat("PhysXFlow3D: light scattering %s shader failed to compile.", p_name));
	Ref<RDShaderSPIRV> spirv = file->get_spirv();
	ERR_FAIL_COND_V(spirv.is_null(), RID());
	const String err = spirv->get_stage_compile_error(RD::SHADER_STAGE_COMPUTE);
	ERR_FAIL_COND_V_MSG(!err.is_empty(), RID(), vformat("PhysXFlow3D: light scattering %s shader: %s", p_name, err));
	return p_rd->shader_create_from_spirv(file->get_spirv_stages());
}

} // namespace

bool FlowScatterRD::_ensure(RenderingDevice *p_rd) {
	if (pipeline.is_valid()) {
		return true;
	}
	if (failed) {
		return false;
	}
	failed = true;
	sky_array = RendererSceneRenderRD::get_singleton() != nullptr && RendererSceneRenderRD::get_singleton()->is_using_radiance_octmap_array();
	shader = compile(p_rd, SCATTER_SHADER, "scattering", sky_array);
	ERR_FAIL_COND_V(!shader.is_valid(), false);
	pipeline = p_rd->compute_pipeline_create(shader);
	ERR_FAIL_COND_V(!pipeline.is_valid(), false);
	shadow_shader = compile(p_rd, SCATTER_SHADER, "shadow map", sky_array, "SHADOW_PASS");
	ERR_FAIL_COND_V(!shadow_shader.is_valid(), false);
	shadow_pipeline = p_rd->compute_pipeline_create(shadow_shader);
	ERR_FAIL_COND_V(!shadow_pipeline.is_valid(), false);
	draw_shader = compile(p_rd, SCATTER_SHADER, "gas", sky_array, "DRAW_PASS");
	ERR_FAIL_COND_V(!draw_shader.is_valid(), false);
	draw_pipeline = p_rd->compute_pipeline_create(draw_shader);
	ERR_FAIL_COND_V(!draw_pipeline.is_valid(), false);
	light_shader = compile(p_rd, SCATTER_SHADER, "gas light", sky_array, "LIGHT_PASS");
	ERR_FAIL_COND_V(!light_shader.is_valid(), false);
	light_pipeline = p_rd->compute_pipeline_create(light_shader);
	ERR_FAIL_COND_V(!light_pipeline.is_valid(), false);
	occupancy_shader = compile(p_rd, OCCUPANCY_SHADER, "occupancy");
	ERR_FAIL_COND_V(!occupancy_shader.is_valid(), false);
	occupancy_pipeline = p_rd->compute_pipeline_create(occupancy_shader);
	ERR_FAIL_COND_V(!occupancy_pipeline.is_valid(), false);
	glow_shader = compile(p_rd, SCATTER_SHADER, "gas glow", sky_array, "GLOW_PASS");
	ERR_FAIL_COND_V(!glow_shader.is_valid(), false);
	glow_pipeline = p_rd->compute_pipeline_create(glow_shader);
	ERR_FAIL_COND_V(!glow_pipeline.is_valid(), false);
	glow_mip_shader = compile(p_rd, GLOW_MIP_SHADER, "gas glow mips");
	ERR_FAIL_COND_V(!glow_mip_shader.is_valid(), false);
	glow_mip_pipeline = p_rd->compute_pipeline_create(glow_mip_shader);
	ERR_FAIL_COND_V(!glow_mip_pipeline.is_valid(), false);
	temporal_shader = compile(p_rd, TEMPORAL_SHADER, "temporal");
	ERR_FAIL_COND_V(!temporal_shader.is_valid(), false);
	temporal_pipeline = p_rd->compute_pipeline_create(temporal_shader);
	ERR_FAIL_COND_V(!temporal_pipeline.is_valid(), false);
	upsample_shader = compile(p_rd, UPSAMPLE_SHADER, "upsample");
	ERR_FAIL_COND_V(!upsample_shader.is_valid(), false);
	upsample_pipeline = p_rd->compute_pipeline_create(upsample_shader);
	ERR_FAIL_COND_V(!upsample_pipeline.is_valid(), false);

	RD::SamplerState linear;
	linear.mag_filter = RD::SAMPLER_FILTER_LINEAR;
	linear.min_filter = RD::SAMPLER_FILTER_LINEAR;
	linear.repeat_u = RD::SAMPLER_REPEAT_MODE_CLAMP_TO_EDGE;
	linear.repeat_v = RD::SAMPLER_REPEAT_MODE_CLAMP_TO_EDGE;
	linear.repeat_w = RD::SAMPLER_REPEAT_MODE_CLAMP_TO_EDGE;
	linear_sampler = p_rd->sampler_create(linear);
	RD::SamplerState point;
	point_sampler = p_rd->sampler_create(point);
	RD::SamplerState shadow_state;
	shadow_state.mag_filter = RD::SAMPLER_FILTER_LINEAR;
	shadow_state.min_filter = RD::SAMPLER_FILTER_LINEAR;
	shadow_sampler = p_rd->sampler_create(shadow_state);
	RD::SamplerState sky_state;
	sky_state.mag_filter = RD::SAMPLER_FILTER_LINEAR;
	sky_state.min_filter = RD::SAMPLER_FILTER_LINEAR;
	sky_state.mip_filter = RD::SAMPLER_FILTER_LINEAR;
	sky_state.repeat_u = RD::SAMPLER_REPEAT_MODE_CLAMP_TO_EDGE;
	sky_state.repeat_v = RD::SAMPLER_REPEAT_MODE_CLAMP_TO_EDGE;
	sky_sampler = p_rd->sampler_create(sky_state);
	params_buffer = p_rd->uniform_buffer_create(PARAMS_WORDS * 4);
	colour_buffer = p_rd->uniform_buffer_create(sizeof(FlowBackend::ScatterSource::ramp) + 20 * sizeof(float));
	lights_buffer = p_rd->storage_buffer_create(MAX_LIGHTS * sizeof(Light));
	failed = false;
	return true;
}

void FlowScatterRD::run(RenderingDevice *p_rd, const FlowBackend::ScatterSource &p_source, const Params &p_params, const Light *p_lights, int p_light_count, const RID &p_depth, const RID &p_color, const RID &p_coverage, const RID &p_shadow_atlas, const Size2i &p_size, ShadowMap *r_shadow, GlowMap *r_glow, bool p_draw) {
	const bool scatter = p_light_count > 0 || p_params.ambient || p_params.directional_count > 0;
	if (!p_source.valid || (!scatter && !p_draw && (r_shadow == nullptr || !r_shadow->enabled)) || p_size.x <= 0 || p_size.y <= 0 || !_ensure(p_rd)) {
		return;
	}
	const int count = CLAMP(p_light_count, 0, MAX_LIGHTS);
	const int res = p_draw ? 1 : MAX(p_params.resolution_divisor, 1);
	const Size2i low((p_size.x + res - 1) / res, (p_size.y + res - 1) / res);
	if (!p_draw && (!scatter_texture.is_valid() || scatter_size != low)) {
		if (scatter_texture.is_valid()) {
			p_rd->free_rid(scatter_texture);
		}
		RD::TextureFormat tf;
		tf.format = RD::DATA_FORMAT_R16G16B16A16_SFLOAT;
		tf.width = low.x;
		tf.height = low.y;
		tf.usage_bits = RD::TEXTURE_USAGE_STORAGE_BIT | RD::TEXTURE_USAGE_SAMPLING_BIT;
		tf.clear_on_first_use = true; // a part of it is drawn under dynamic resolution, and it is filtered
		scatter_texture = p_rd->texture_create(tf, RD::TextureView());
		ERR_FAIL_COND(!scatter_texture.is_valid());
		scatter_size = low;
	}

	// Temporal blending: once a frame (a second view in the same frame marches without it), over the
	// history of the previous frame at the same scattering resolution.
	const uint64_t frame = RSG::rasterizer->get_frame_number();
	const bool temporal = p_params.temporal && scatter && !p_draw && frame != temporal_frame;
	if (temporal) {
		if (!history[0].is_valid() || history_size != low) {
			for (RID &h : history) {
				if (h.is_valid()) {
					p_rd->free_rid(h);
				}
				RD::TextureFormat tf;
				tf.format = RD::DATA_FORMAT_R16G16B16A16_SFLOAT;
				tf.width = low.x;
				tf.height = low.y;
				tf.usage_bits = RD::TEXTURE_USAGE_STORAGE_BIT | RD::TEXTURE_USAGE_SAMPLING_BIT;
				tf.clear_on_first_use = true; // a part of it is drawn under dynamic resolution, and it is filtered
				h = p_rd->texture_create(tf, RD::TextureView());
				ERR_FAIL_COND(!h.is_valid());
			}
			history_size = low;
			history_valid = false;
		}
		if (frame != temporal_frame + 1) {
			history_valid = false; // skipped a frame: the history is stale
		}
	} else if (p_params.temporal == false || !scatter) {
		history_valid = false;
	}
	const bool blend = temporal && history_valid;
	const Projection view_projection = p_params.inv_view_projection.inverse();

	uint32_t words[PARAMS_WORDS] = {};
	float *f = reinterpret_cast<float *>(words);
	int32_t *iw = reinterpret_cast<int32_t *>(words);
	uint32_t w = 0;
	for (int c = 0; c < 4; c++) {
		for (int r = 0; r < 4; r++) {
			f[w++] = (float)p_params.inv_view_projection.columns[c][r];
		}
	}
	f[w++] = (float)p_params.camera_position.x;
	f[w++] = (float)p_params.camera_position.y;
	f[w++] = (float)p_params.camera_position.z;
	f[w++] = FlowBackend::UNITS_PER_METER;
	for (int i = 0; i < 40; i++) {
		words[w++] = p_source.level[i];
	}
	f[w++] = p_source.block_size_world[0];
	f[w++] = p_source.block_size_world[1];
	f[w++] = p_source.block_size_world[2];
	f[w++] = MAX(p_params.step_scale, 0.25f);
	iw[w++] = p_source.layer_and_level;
	iw[w++] = count;
	iw[w++] = MAX(p_params.shadow_steps, 0);
	iw[w++] = MAX(p_params.max_steps, 1);
	for (int i = 0; i < 3; i++) {
		f[w++] = p_source.world_min[i];
	}
	w++;
	for (int i = 0; i < 3; i++) {
		f[w++] = p_source.world_max[i];
	}
	w++;
	f[w++] = p_params.color[0];
	f[w++] = p_params.color[1];
	f[w++] = p_params.color[2];
	f[w++] = p_params.strength;
	f[w++] = p_params.sigma;
	f[w++] = CLAMP(p_params.anisotropy, -0.95f, 0.95f);
	f[w++] = MAX(p_params.shadow_reach, 0.01f);
	f[w++] = (p_params.shadows && p_shadow_atlas.is_valid()) ? 1.0f : 0.0f;
	iw[w++] = p_size.x;
	iw[w++] = p_size.y;
	iw[w++] = low.x;
	iw[w++] = low.y;
	iw[w++] = res;
	iw[w++] = (int32_t)(frame & 0x7fffffff);
	iw[w++] = temporal ? 1 : 0;
	iw[w++] = blend ? 1 : 0;
	RendererRD::TextureStorage *ts = RendererRD::TextureStorage::get_singleton();
	RID sky = p_params.sky_radiance;
	if (sky.is_valid() && (!p_rd->texture_is_valid(sky) || (p_rd->texture_get_format(sky).texture_type == RD::TEXTURE_TYPE_2D_ARRAY) != sky_array)) {
		sky = RID();
	}
	const bool use_sky = p_params.ambient && sky.is_valid() && p_params.sky_contribution > 0.0f;
	if (!sky.is_valid()) {
		sky = ts->texture_rd_get_default(sky_array ? RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_2D_ARRAY_BLACK : RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_BLACK);
	}
	f[w++] = p_params.ambient ? p_params.ambient_color[0] : 0.0f;
	f[w++] = p_params.ambient ? p_params.ambient_color[1] : 0.0f;
	f[w++] = p_params.ambient ? p_params.ambient_color[2] : 0.0f;
	f[w++] = use_sky ? CLAMP(p_params.sky_contribution, 0.0f, 1.0f) : 0.0f;
	f[w++] = p_params.sky_border[0];
	f[w++] = p_params.sky_border[1];
	f[w++] = use_sky ? (float)MAX((int)p_rd->texture_get_format(sky).mipmaps - 1, 0) : 0.0f;
	// 0: no ambient; else 1 + the sky's energy.
	f[w++] = p_params.ambient ? 1.0f + MAX(p_params.sky_energy, 0.0f) : 0.0f;
	for (int r = 0; r < 3; r++) {
		const Vector3 row = p_params.sky_inverse.rows[r];
		f[w++] = row.x;
		f[w++] = row.y;
		f[w++] = row.z;
		w++;
	}
	const bool sun = p_params.directional_count > 0 && p_params.directional_buffer.is_valid();
	const bool sun_map = r_shadow != nullptr && r_shadow->enabled && _fit_shadow(p_source, p_params, *r_shadow, sun_slot);
	// The sky's map, for the ambient light: the gas above each point, looking straight down.
	ShadowMap sky_shadow;
	sky_shadow.to_light = Vector3(0, 1, 0);
	sky_shadow.enabled = scatter && p_params.ambient && p_params.shadow_steps > 0;
	const bool sky_map = sky_shadow.enabled && _fit_shadow(p_source, p_params, sky_shadow, sky_slot);
	const Projection to_view(p_params.world_to_view);
	const Projection to_world(p_params.world_to_view.affine_inverse());
	for (const Projection *m : { &to_view, &to_world }) {
		for (int c = 0; c < 4; c++) {
			for (int r = 0; r < 4; r++) {
				f[w++] = (float)m->columns[c][r];
			}
		}
	}
	iw[w++] = sun ? MIN(p_params.directional_count, (int)RendererSceneRender::MAX_DIRECTIONAL_LIGHTS) : 0;
	iw[w++] = (sun && p_params.directional_shadows && p_params.directional_shadow_atlas.is_valid()) ? 1 : 0;
	iw[w++] = (p_params.diffuse_transmission && p_params.background.is_valid()) ? 1 : 0;
	w++;
	for (int c = 0; c < 4; c++) {
		for (int r = 0; r < 4; r++) {
			f[w++] = (float)(blend ? prev_view_projection : view_projection).columns[c][r];
		}
	}
	for (int r = 0; r < 3; r++) {
		const Vector3 row = sun_map ? r_shadow->world_to_shadow.basis.rows[r] : Vector3();
		f[w++] = row.x;
		f[w++] = row.y;
		f[w++] = row.z;
		f[w++] = sun_map ? r_shadow->world_to_shadow.origin[r] : 0.0f;
	}
	const Vector3 map_to_light = sun_map ? r_shadow->to_light.normalized() : Vector3();
	f[w++] = map_to_light.x;
	f[w++] = map_to_light.y;
	f[w++] = map_to_light.z;
	f[w++] = sun_map ? 1.0f : 0.0f;
	for (int r = 0; r < 3; r++) {
		const Vector3 row = sky_map ? sky_shadow.world_to_shadow.basis.rows[r] : Vector3();
		f[w++] = row.x;
		f[w++] = row.y;
		f[w++] = row.z;
		f[w++] = sky_map ? sky_shadow.world_to_shadow.origin[r] : 0.0f;
	}
	f[w++] = CLAMP(p_params.scattering_albedo, 0.0f, 1.0f);
	f[w++] = CLAMP(p_params.ground_albedo, 0.0f, 1.0f);
	{
		// c in the scattering orders past the three octaves, a geometric series: the sum over n >= 3 of (c albedo)^n, c
		// the share of light a scatter keeps inside the gas (fitted with SUN_MS_GAIN to the path tracer on test puffs).
		f[w++] = 0.8f;
	}
	f[w++] = sky_map ? 1.0f : 0.0f;
	f[w++] = p_params.ground_color.r;
	f[w++] = p_params.ground_color.g;
	f[w++] = p_params.ground_color.b;
	f[w++] = 0.0f;
	ERR_FAIL_COND(w != PARAMS_WORDS);
	p_rd->buffer_update(params_buffer, 0, sizeof(words), words);
	if (count > 0) {
		p_rd->buffer_update(lights_buffer, 0, count * sizeof(Light), p_lights);
	}

	LocalVector<RD::Uniform> uniforms;
	uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 0, Vector<RID>({ linear_sampler, RID::from_uint64(p_source.density_rid) })));
	uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 1, RID::from_uint64(p_source.table_rid)));
	uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 2, Vector<RID>({ point_sampler, p_depth })));
	uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_IMAGE, 3, p_draw ? p_color : scatter_texture));
	uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 4, lights_buffer));
	uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_UNIFORM_BUFFER, 5, params_buffer));
	// Something must be bound even when the frame has no shadow atlas.
	const RID atlas = p_shadow_atlas.is_valid() ? p_shadow_atlas : RendererRD::TextureStorage::get_singleton()->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_DEPTH);
	uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 6, Vector<RID>({ shadow_sampler, atlas })));
	uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 7, Vector<RID>({ sky_sampler, sky })));
	// Godot's directional light buffer, or a stand-in of its size when no light uses this pass.
	if (!directional_dummy.is_valid()) {
		directional_dummy = p_rd->uniform_buffer_create(RendererSceneRender::MAX_DIRECTIONAL_LIGHTS * DIRECTIONAL_LIGHT_DATA_SIZE);
	}
	uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_UNIFORM_BUFFER, 8, sun ? p_params.directional_buffer : directional_dummy));
	const RID dir_atlas = (sun && p_params.directional_shadow_atlas.is_valid()) ? p_params.directional_shadow_atlas : ts->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_DEPTH);
	uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 9, Vector<RID>({ shadow_sampler, dir_atlas })));
	RENDER_TIMESTAMP("Gas light maps");
	if (p_draw || (sun_map && !sun_slot.kept) || (sky_map && !sky_slot.kept)) {
		_run_occupancy(p_rd, p_source, p_params);
		ERR_FAIL_COND(!occupancy[1].is_valid());
		uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 15, Vector<RID>({ linear_sampler, occupancy[1] })));
	}
	if (r_shadow != nullptr && r_shadow->enabled) {
		if (sun_map) {
			_run_shadow(p_rd, uniforms, *r_shadow, sun_slot);
		}
	}
	if (sky_map) {
		_run_shadow(p_rd, uniforms, sky_shadow, sky_slot);
	}
	uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 11, Vector<RID>({ linear_sampler, (sun_map && r_shadow->texture.is_valid()) ? r_shadow->texture : ts->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_3D_BLACK) })));
	uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 12, Vector<RID>({ linear_sampler, (sky_map && sky_shadow.texture.is_valid()) ? sky_shadow.texture : ts->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_3D_BLACK) })));
	if (!scatter && !p_draw) {
		return;
	}
	if (r_glow != nullptr && r_glow->enabled) {
		_run_glow(p_rd, p_source, uniforms, *r_glow);
	}
	if (p_draw) {
		float colour[FlowBackend::Settings::COLORMAP_POINTS * 4 + 20] = {};
		static_assert(sizeof(colour) == sizeof(p_source.ramp) + 20 * sizeof(float));
		memcpy(colour, p_source.ramp, sizeof(p_source.ramp));
		float *conf = colour + FlowBackend::Settings::COLORMAP_POINTS * 4;
		conf[0] = 1.0f / MAX(p_source.temperature_range, 1e-6f);
		conf[1] = p_source.own_colour ? 1.0f : 0.0f;
		// (The sun's map holds the same depth of gas toward the sun as Flow's own march there.)
		conf[2] = !p_source.self_shadow ? 0.0f : (sun_map ? 2.0f : 1.0f);
		conf[4] = p_source.self_shadow_least;
		conf[5] = p_source.self_shadow_share;
		conf[6] = p_source.self_shadow_from;
		conf[7] = p_source.self_shadow_to;
		const Vector3i light_voxels = scatter ? _fit_light(p_rd, p_source, conf + 8) : Vector3i();
		conf[3] = light_voxels.x > 0 ? 1.0f : 0.0f;
		p_rd->buffer_update(colour_buffer, 0, sizeof(colour), colour);
		uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_UNIFORM_BUFFER, 13, colour_buffer));
		RENDER_TIMESTAMP("Gas light grid");
		if (light_voxels.x > 0) {
			_run_light(p_rd, uniforms, light_voxels);
		}
		for (int i = 0; i < 2; i++) {
			uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, i == 0 ? 10 : 16, Vector<RID>({ linear_sampler, light_voxels.x > 0 ? light_grid[i] : ts->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_3D_BLACK) })));
		}
		uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 14, Vector<RID>({ linear_sampler, p_params.background.is_valid() ? p_params.background : ts->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_BLACK) })));
		RENDER_TIMESTAMP("Gas march");
		const RID draw_set = p_rd->uniform_set_create(uniforms, draw_shader, 0);
		ERR_FAIL_COND(!draw_set.is_valid());
		const RD::ComputeListID list = p_rd->compute_list_begin();
		p_rd->compute_list_bind_compute_pipeline(list, draw_pipeline);
		p_rd->compute_list_bind_uniform_set(list, draw_set, 0);
		p_rd->compute_list_dispatch(list, (p_size.x + 7) / 8, (p_size.y + 7) / 8, 1);
		p_rd->compute_list_end();
		p_rd->free_rid(draw_set);
		return;
	}
	const RID set = p_rd->uniform_set_create(uniforms, shader, 0);
	ERR_FAIL_COND(!set.is_valid());
	RID resolved = scatter_texture;
	RID temporal_set;
	if (temporal) {
		const RID prev = history[history_index];
		resolved = history[history_index ^ 1];
		LocalVector<RD::Uniform> tu;
		tu.push_back(RD::Uniform(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 2, Vector<RID>({ point_sampler, p_depth })));
		tu.push_back(RD::Uniform(RD::UNIFORM_TYPE_IMAGE, 3, scatter_texture));
		tu.push_back(RD::Uniform(RD::UNIFORM_TYPE_UNIFORM_BUFFER, 5, params_buffer));
		tu.push_back(RD::Uniform(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 6, Vector<RID>({ linear_sampler, prev })));
		tu.push_back(RD::Uniform(RD::UNIFORM_TYPE_IMAGE, 7, resolved));
		temporal_set = p_rd->uniform_set_create(tu, temporal_shader, 0);
		ERR_FAIL_COND(!temporal_set.is_valid());
		history_index ^= 1;
		history_valid = true;
		temporal_frame = frame;
		prev_view_projection = view_projection;
	}
	LocalVector<RD::Uniform> up;
	up.push_back(RD::Uniform(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 2, Vector<RID>({ point_sampler, p_depth })));
	up.push_back(RD::Uniform(RD::UNIFORM_TYPE_IMAGE, 3, resolved));
	up.push_back(RD::Uniform(RD::UNIFORM_TYPE_IMAGE, 4, p_color));
	up.push_back(RD::Uniform(RD::UNIFORM_TYPE_UNIFORM_BUFFER, 5, params_buffer));
	up.push_back(RD::Uniform(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 6, Vector<RID>({ point_sampler, p_coverage })));
	up.push_back(RD::Uniform(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 7, Vector<RID>({ linear_sampler, p_params.background.is_valid() ? p_params.background : p_coverage })));
	const RID up_set = p_rd->uniform_set_create(up, upsample_shader, 0);
	ERR_FAIL_COND(!up_set.is_valid());
	RD::ComputeListID list = p_rd->compute_list_begin();
	p_rd->compute_list_bind_compute_pipeline(list, pipeline);
	p_rd->compute_list_bind_uniform_set(list, set, 0);
	p_rd->compute_list_dispatch(list, (low.x + 7) / 8, (low.y + 7) / 8, 1);
	p_rd->compute_list_end();
	if (temporal_set.is_valid()) {
		list = p_rd->compute_list_begin();
		p_rd->compute_list_bind_compute_pipeline(list, temporal_pipeline);
		p_rd->compute_list_bind_uniform_set(list, temporal_set, 0);
		p_rd->compute_list_dispatch(list, (low.x + 7) / 8, (low.y + 7) / 8, 1);
		p_rd->compute_list_end();
	}
	list = p_rd->compute_list_begin();
	p_rd->compute_list_bind_compute_pipeline(list, upsample_pipeline);
	p_rd->compute_list_bind_uniform_set(list, up_set, 0);
	p_rd->compute_list_dispatch(list, (p_size.x + 7) / 8, (p_size.y + 7) / 8, 1);
	p_rd->compute_list_end();
	p_rd->free_rid(set);
	p_rd->free_rid(up_set);
	if (temporal_set.is_valid()) {
		p_rd->free_rid(temporal_set);
	}
}

// Places the light grid over the gas: a voxel for each of its cells, or for two, four or more of them each way where that
// passes LIGHT_VOXELS or LIGHT_SIDE, on a lattice that stays put in the world. r_place: the shader's light_origin, light_size
// and light_inv.
Vector3i FlowScatterRD::_fit_light(RenderingDevice *p_rd, const FlowBackend::ScatterSource &p_source, float *r_place) {
	constexpr float inv = 1.0f / FlowBackend::UNITS_PER_METER;
	const Vector3 lo = Vector3(p_source.world_min[0], p_source.world_min[1], p_source.world_min[2]) * inv;
	const Vector3 hi = Vector3(p_source.world_max[0], p_source.world_max[1], p_source.world_max[2]) * inv;
	float cell = 1e30f;
	for (int a = 0; a < 3; a++) {
		cell = MIN(cell, p_source.block_size_world[a] / float(p_source.level[a] + 1u) * inv);
	}
	ERR_FAIL_COND_V(!(cell > 0.0f && cell < 1e29f) || !(hi - lo).is_finite(), Vector3i());
	float vox = cell;
	Vector3 first;
	Vector3i voxels;
	while (true) {
		// (Half a voxel more each way: a step at the box's edge reads between two voxels.)
		first = (lo / vox - Vector3(0.5, 0.5, 0.5)).floor();
		const Vector3 count = (hi / vox + Vector3(0.5, 0.5, 0.5)).ceil() - first;
		if (count[count.max_axis_index()] <= LIGHT_SIDE && count.x * count.y * count.z <= LIGHT_VOXELS) {
			voxels = Vector3i(count).maxi(1);
			break;
		}
		vox *= 2.0f;
	}
	// Grown in steps, never shrunk: a plume's box changes all the time, and several gases take turns.
	Vector3i size = light_size;
	for (int a = 0; a < 3; a++) {
		size[a] = MAX(size[a], (voxels[a] + 15) / 16 * 16);
	}
	for (RID &r : light_grid) {
		if (r.is_valid() && size == light_size) {
			continue;
		}
		if (r.is_valid()) {
			p_rd->free_rid(r);
		}
		RD::TextureFormat tf;
		tf.texture_type = RD::TEXTURE_TYPE_3D;
		tf.format = RD::DATA_FORMAT_R16G16B16A16_SFLOAT;
		tf.width = size.x;
		tf.height = size.y;
		tf.depth = size.z;
		tf.usage_bits = RD::TEXTURE_USAGE_STORAGE_BIT | RD::TEXTURE_USAGE_SAMPLING_BIT;
		tf.clear_on_first_use = true; // (only the voxels near gas are written)
		r = p_rd->texture_create(tf, RD::TextureView());
		ERR_FAIL_COND_V(!r.is_valid(), Vector3i());
	}
	light_size = size;
	for (int a = 0; a < 3; a++) {
		r_place[a] = first[a] * vox;
		r_place[4 + a] = voxels[a];
		r_place[8 + a] = 1.0f / (vox * size[a]);
	}
	r_place[3] = vox;
	return voxels;
}

void FlowScatterRD::_run_light(RenderingDevice *p_rd, const LocalVector<RD::Uniform> &p_uniforms, const Vector3i &p_voxels) {
	LocalVector<RD::Uniform> uniforms(p_uniforms);
	uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_IMAGE, 14, light_grid[0]));
	uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_IMAGE, 16, light_grid[1]));
	const RID set = p_rd->uniform_set_create(uniforms, light_shader, 0);
	ERR_FAIL_COND(!set.is_valid());
	const RD::ComputeListID list = p_rd->compute_list_begin();
	p_rd->compute_list_bind_compute_pipeline(list, light_pipeline);
	p_rd->compute_list_bind_uniform_set(list, set, 0);
	p_rd->compute_list_dispatch(list, (p_voxels.x + 3) / 4, (p_voxels.y + 3) / 4, (p_voxels.z + 3) / 4);
	p_rd->compute_list_end();
	p_rd->free_rid(set);
}

void FlowScatterRD::_run_occupancy(RenderingDevice *p_rd, const FlowBackend::ScatterSource &p_source, const Params &p_params) {
	const RID density = RID::from_uint64(p_source.density_rid);
	const RD::TextureFormat atlas = p_rd->texture_get_format(density);
	const Vector3i size((atlas.width + OCCUPANCY_BRICK - 1) / OCCUPANCY_BRICK, (atlas.height + OCCUPANCY_BRICK - 1) / OCCUPANCY_BRICK, (atlas.depth + OCCUPANCY_BRICK - 1) / OCCUPANCY_BRICK);
	if (!occupancy[1].is_valid() || occupancy_size != size) {
		for (RID &r : occupancy) {
			if (r.is_valid()) {
				p_rd->free_rid(r);
			}
			RD::TextureFormat tf;
			tf.texture_type = RD::TEXTURE_TYPE_3D;
			tf.format = RD::DATA_FORMAT_R16_SFLOAT;
			tf.width = size.x;
			tf.height = size.y;
			tf.depth = size.z;
			tf.usage_bits = RD::TEXTURE_USAGE_STORAGE_BIT | RD::TEXTURE_USAGE_SAMPLING_BIT;
			r = p_rd->texture_create(tf, RD::TextureView());
			ERR_FAIL_COND(!r.is_valid());
		}
		occupancy_size = size;
	} else if (p_params.gas != 0 && occupancy_gas == p_params.gas && occupancy_gas_steps == p_params.gas_steps) {
		return; // the gas hasn't stepped since
	}
	occupancy_gas = p_params.gas;
	occupancy_gas_steps = p_params.gas_steps;
	for (int i = 0; i < 4; i++) {
		LocalVector<RD::Uniform> uniforms;
		uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 0, Vector<RID>({ i == 0 ? linear_sampler : point_sampler, i == 0 ? density : occupancy[(i - 1) & 1] })));
		uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_IMAGE, 1, occupancy[i & 1]));
		const RID set = p_rd->uniform_set_create(uniforms, occupancy_shader, 0);
		ERR_FAIL_COND(!set.is_valid());
		const int32_t push[4] = { i == 1, i == 2, i == 3, i == 0 };
		const RD::ComputeListID list = p_rd->compute_list_begin();
		p_rd->compute_list_bind_compute_pipeline(list, occupancy_pipeline);
		p_rd->compute_list_bind_uniform_set(list, set, 0);
		p_rd->compute_list_set_push_constant(list, push, sizeof(push));
		p_rd->compute_list_dispatch(list, (size.x + 3) / 4, (size.y + 3) / 4, (size.z + 3) / 4);
		p_rd->compute_list_end();
		p_rd->free_rid(set);
	}
}

RID FlowScatterRD::get_background_copy(RenderingDevice *p_rd, const Size2i &p_size) {
	if (!background_copy.is_valid() || background_size != p_size) {
		if (background_copy.is_valid()) {
			p_rd->free_rid(background_copy);
		}
		RD::TextureFormat tf;
		tf.format = RD::DATA_FORMAT_R16G16B16A16_SFLOAT;
		tf.width = p_size.x;
		tf.height = p_size.y;
		tf.usage_bits = RD::TEXTURE_USAGE_STORAGE_BIT | RD::TEXTURE_USAGE_SAMPLING_BIT;
		tf.clear_on_first_use = true; // a part of it is drawn under dynamic resolution, and it is filtered
		background_copy = p_rd->texture_create(tf, RD::TextureView());
		background_size = p_size;
	}
	return background_copy;
}

// The gas's volumetric shadow map from the sun: the grid's box seen along the light, a texel per column of
// gas and a slice per depth band, holding the optical depth from the sun's side (Frostbite's volumetric
// shadow maps; Unreal's heterogeneous volumes shadow the scene the same way). The box is the gas's bounds,
// fit across and along the light. _fit_shadow places it (before the parameters go up, which carry it to the
// scattering pass); _run_shadow marches it.
bool FlowScatterRD::_fit_shadow(const FlowBackend::ScatterSource &p_source, const Params &p_params, ShadowMap &r_shadow, MapSlot &r_slot) {
	r_shadow.texture = RID();
	const Vector3 to_light = r_shadow.to_light.normalized();
	if (to_light.is_zero_approx()) {
		return false;
	}
	// The gas hasn't stepped since this map was made: the same map, also for a sun that has crept on by up to a tenth of
	// a degree (the next step, a fraction of a second away, takes its new place).
	constexpr real_t SAME_SUN = 0.0017; // radians
	const int per_texel = MAX(GLOBAL_GET_CACHED(int, "physics/physx_3d/flow/light_map_cells"), 1);
	r_slot.kept = p_params.gas != 0 && r_slot.gas == p_params.gas && r_slot.gas_steps == p_params.gas_steps && r_slot.sigma == p_params.sigma && r_slot.cells == per_texel && r_slot.texture.is_valid() && r_slot.to_light.distance_squared_to(to_light) < SAME_SUN * SAME_SUN;
	if (r_slot.kept) {
		r_shadow.world_to_shadow = r_slot.world_to_shadow;
		return true;
	}
	r_slot.gas = p_params.gas;
	r_slot.gas_steps = p_params.gas_steps;
	r_slot.sigma = p_params.sigma;
	r_slot.cells = per_texel;
	r_slot.to_light = to_light;
	const Vector3 along = -to_light; // away from the sun
	const Vector3 u_axis = (Math::abs(along.y) < 0.99f ? along.cross(Vector3(0, 1, 0)) : along.cross(Vector3(1, 0, 0))).normalized();
	const Vector3 v_axis = along.cross(u_axis).normalized();
	const float inv = 1.0f / FlowBackend::UNITS_PER_METER;
	const Vector3 lo = Vector3(p_source.world_min[0], p_source.world_min[1], p_source.world_min[2]) * inv;
	const Vector3 hi = Vector3(p_source.world_max[0], p_source.world_max[1], p_source.world_max[2]) * inv;
	Vector3 mn(1e30, 1e30, 1e30);
	Vector3 mx(-1e30, -1e30, -1e30);
	for (int c = 0; c < 8; c++) {
		const Vector3 corner((c & 1) ? hi.x : lo.x, (c & 2) ? hi.y : lo.y, (c & 4) ? hi.z : lo.z);
		const Vector3 q(corner.dot(u_axis), corner.dot(v_axis), corner.dot(along));
		mn = mn.min(q);
		mx = mx.max(q);
	}
	const Vector3 size = (mx - mn).maxf(0.01f);
	const Vector3 origin = u_axis * mn.x + v_axis * mn.y + along * mn.z;
	const Vector3 axes[4] = { origin, u_axis * size.x, v_axis * size.y, along * size.z };
	for (int a = 0; a < 4; a++) {
		r_slot.box_data[a * 4 + 0] = axes[a].x;
		r_slot.box_data[a * 4 + 1] = axes[a].y;
		r_slot.box_data[a * 4 + 2] = axes[a].z;
		r_slot.box_data[a * 4 + 3] = 0.0f;
	}
	int32_t *bi = reinterpret_cast<int32_t *>(r_slot.box_data + 16);
	// A step per gas cell along the light, a slice per light_map_cells (at least the asked-for counts at 2): coarser, each
	// step adds a dense cell's whole optical depth at once and the shading steps in bands across the gas.
	float cell = 1e30f;
	for (int a = 0; a < 3; a++) {
		cell = MIN(cell, p_source.block_size_world[a] / float(p_source.level[a] + 1u) * inv);
	}
	const float cells_along = cell < 1e29f ? size.z / MAX(cell, 1e-4f) : 0.0f;
	// A texel per two gas cells across at least (each texel averages four columns over its footprint): a
	// coarser map stair-steps the gas's edge on the ground. Phones take four, a quarter of the columns
	// (light_map_cells): the gas's shadow is a little softer.
	const float cells_across = cell < 1e29f ? MAX(size.x, size.y) / MAX(cell, 1e-4f) : 0.0f;
	bi[0] = CLAMP((int)Math::ceil(MAX(r_shadow.resolution * 2.0f, cells_across) / per_texel), 16, 256);
	bi[1] = CLAMP(MAX(r_shadow.steps, (int)Math::ceil(cells_along)), 4, 512);
	bi[2] = CLAMP((int)Math::ceil(MAX(r_shadow.slices * 2.0f, cells_along) / per_texel), 2, 128);
	bi[3] = 0;

	// World -> (u, v, depth) in 0..1.
	Transform3D xf;
	xf.basis.rows[0] = u_axis / size.x;
	xf.basis.rows[1] = v_axis / size.y;
	xf.basis.rows[2] = along / size.z;
	xf.origin = Vector3(-mn.x / size.x, -mn.y / size.y, -mn.z / size.z);
	r_shadow.world_to_shadow = xf;
	r_slot.world_to_shadow = xf;
	return true;
}

void FlowScatterRD::_run_shadow(RenderingDevice *p_rd, const LocalVector<RD::Uniform> &p_uniforms, ShadowMap &r_shadow, MapSlot &r_slot) {
	if (r_slot.kept) {
		r_shadow.texture = r_slot.texture;
		return;
	}
	if (!r_slot.box_buffer.is_valid()) {
		r_slot.box_buffer = p_rd->uniform_buffer_create(sizeof(r_slot.box_data));
	}
	const int32_t *bi = reinterpret_cast<const int32_t *>(r_slot.box_data + 16);
	const int res = bi[0];
	const int slices = bi[2];
	if (!r_slot.texture.is_valid() || r_slot.res != res || r_slot.slices != slices) {
		if (r_slot.texture.is_valid()) {
			p_rd->free_rid(r_slot.texture);
		}
		RD::TextureFormat tf;
		tf.texture_type = RD::TEXTURE_TYPE_3D;
		tf.format = RD::DATA_FORMAT_R16_SFLOAT;
		tf.width = res;
		tf.height = res;
		tf.depth = slices;
		tf.usage_bits = RD::TEXTURE_USAGE_STORAGE_BIT | RD::TEXTURE_USAGE_SAMPLING_BIT;
		r_slot.texture = p_rd->texture_create(tf, RD::TextureView());
		ERR_FAIL_COND(!r_slot.texture.is_valid());
		r_slot.res = res;
		r_slot.slices = slices;
	}
	p_rd->buffer_update(r_slot.box_buffer, 0, sizeof(r_slot.box_data), r_slot.box_data);

	LocalVector<RD::Uniform> uniforms;
	for (const RD::Uniform &u : p_uniforms) {
		if (u.binding != 11) {
			uniforms.push_back(u);
		}
	}
	uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_UNIFORM_BUFFER, 10, r_slot.box_buffer));
	uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_IMAGE, 11, r_slot.texture));
	const RID set = p_rd->uniform_set_create(uniforms, shadow_shader, 0);
	if (!set.is_valid()) {
		r_slot.gas = 0; // not made: nothing to keep
		ERR_FAIL_MSG("PhysXFlow3D: the gas's shadow map has no uniform set.");
	}
	RD::ComputeListID list = p_rd->compute_list_begin();
	p_rd->compute_list_bind_compute_pipeline(list, shadow_pipeline);
	p_rd->compute_list_bind_uniform_set(list, set, 0);
	p_rd->compute_list_dispatch(list, (res + 7) / 8, (res + 7) / 8, 1);
	p_rd->compute_list_end();
	p_rd->free_rid(set);
	r_shadow.texture = r_slot.texture;
}

void FlowScatterRD::_run_glow(RenderingDevice *p_rd, const FlowBackend::ScatterSource &p_source, const LocalVector<RD::Uniform> &p_uniforms, GlowMap &r_glow) {
	r_glow.texture = RID();
	const float inv = 1.0f / FlowBackend::UNITS_PER_METER;
	const Vector3 lo = Vector3(p_source.world_min[0], p_source.world_min[1], p_source.world_min[2]) * inv;
	const Vector3 hi = Vector3(p_source.world_max[0], p_source.world_max[1], p_source.world_max[2]) * inv;
	const Vector3 size = (hi - lo).maxf(0.01f);
	const int res = CLAMP(r_glow.resolution, 8, 128);
	// Voxels of a power of two times 1/16 m on a world-aligned lattice: the grid neither crawls nor shimmers as the
	// gas's box grows and moves, only stepping to the next voxel size when the box outgrows the grid.
	const float raw = MAX(size.x, MAX(size.y, size.z)) / float(res);
	const float vox = 0.0625f * Math::pow(2.0f, Math::ceil(Math::log2(MAX(raw / 0.0625f, 1.0f))));
	const Vector3 origin = (lo / vox).floor() * vox;
	const Vector3i dims(
			CLAMP((int)Math::ceil((hi.x - origin.x) / vox), 1, res + 2),
			CLAMP((int)Math::ceil((hi.y - origin.y) / vox), 1, res + 2),
			CLAMP((int)Math::ceil((hi.z - origin.z) / vox), 1, res + 2));
	const int largest = MAX(dims.x, MAX(dims.y, dims.z));
	const uint32_t levels = 1 + (uint32_t)Math::floor(Math::log2((float)largest));
	if (!glow_texture.is_valid() || glow_dims != dims) {
		for (const RID &m : glow_mips) {
			if (m.is_valid()) {
				p_rd->free_rid(m);
			}
		}
		glow_mips.clear();
		if (glow_texture.is_valid()) {
			p_rd->free_rid(glow_texture);
		}
		RD::TextureFormat tf;
		tf.texture_type = RD::TEXTURE_TYPE_3D;
		tf.format = RD::DATA_FORMAT_R16G16B16A16_SFLOAT;
		tf.width = dims.x;
		tf.height = dims.y;
		tf.depth = dims.z;
		tf.mipmaps = levels;
		tf.usage_bits = RD::TEXTURE_USAGE_STORAGE_BIT | RD::TEXTURE_USAGE_SAMPLING_BIT;
		glow_texture = p_rd->texture_create(tf, RD::TextureView());
		ERR_FAIL_COND(!glow_texture.is_valid());
		for (uint32_t l = 0; l < levels; l++) {
			glow_mips.push_back(p_rd->texture_create_shared_from_slice(RD::TextureView(), glow_texture, 0, l, 1, RD::TEXTURE_SLICE_3D));
			ERR_FAIL_COND(!glow_mips[l].is_valid());
		}
		glow_dims = dims;
	}
	if (!glow_box_buffer.is_valid()) {
		glow_box_buffer = p_rd->uniform_buffer_create(8 * sizeof(float));
	}
	float box[8] = { (float)origin.x, (float)origin.y, (float)origin.z, vox };
	int32_t *bi = reinterpret_cast<int32_t *>(box + 4);
	bi[0] = dims.x;
	bi[1] = dims.y;
	bi[2] = dims.z;
	bi[3] = 0;
	p_rd->buffer_update(glow_box_buffer, 0, sizeof(box), box);

	LocalVector<RD::Uniform> uniforms;
	for (const RD::Uniform &u : p_uniforms) {
		uniforms.push_back(u);
	}
	uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_UNIFORM_BUFFER, 13, glow_box_buffer));
	uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_IMAGE, 14, glow_mips[0]));
	const RID set = p_rd->uniform_set_create(uniforms, glow_shader, 0);
	ERR_FAIL_COND(!set.is_valid());
	RD::ComputeListID list = p_rd->compute_list_begin();
	p_rd->compute_list_bind_compute_pipeline(list, glow_pipeline);
	p_rd->compute_list_bind_uniform_set(list, set, 0);
	p_rd->compute_list_dispatch(list, (dims.x + 7) / 8, (dims.y + 7) / 8, dims.z);
	p_rd->compute_list_end();
	p_rd->free_rid(set);
	Vector3i d = dims;
	for (uint32_t l = 1; l < levels; l++) {
		d = Vector3i(MAX(d.x / 2, 1), MAX(d.y / 2, 1), MAX(d.z / 2, 1));
		LocalVector<RD::Uniform> mu;
		mu.push_back(RD::Uniform(RD::UNIFORM_TYPE_IMAGE, 0, glow_mips[l - 1]));
		mu.push_back(RD::Uniform(RD::UNIFORM_TYPE_IMAGE, 1, glow_mips[l]));
		const RID mset = p_rd->uniform_set_create(mu, glow_mip_shader, 0);
		ERR_FAIL_COND(!mset.is_valid());
		list = p_rd->compute_list_begin();
		p_rd->compute_list_bind_compute_pipeline(list, glow_mip_pipeline);
		p_rd->compute_list_bind_uniform_set(list, mset, 0);
		p_rd->compute_list_dispatch(list, (d.x + 3) / 4, (d.y + 3) / 4, (d.z + 3) / 4);
		p_rd->compute_list_end();
		p_rd->free_rid(mset);
	}

	// World -> (u, v, w) in 0..1.
	const Vector3 extent = Vector3(dims) * vox;
	Transform3D xf;
	xf.basis = Basis::from_scale(Vector3(1.0f / extent.x, 1.0f / extent.y, 1.0f / extent.z));
	xf.origin = Vector3(-origin.x / extent.x, -origin.y / extent.y, -origin.z / extent.z);
	r_glow.texture = glow_texture;
	r_glow.world_to_glow = xf;
}

void FlowScatterRD::free(RenderingDevice *p_rd) {
	if (p_rd == nullptr) {
		return;
	}
	for (RID &m : glow_mips) {
		if (m.is_valid()) {
			p_rd->free_rid(m);
		}
	}
	glow_mips.clear();
	glow_dims = Vector3i();
	for (RID *r : { &glow_pipeline, &glow_shader, &glow_mip_pipeline, &glow_mip_shader, &glow_texture, &glow_box_buffer }) {
		if (r->is_valid()) {
			p_rd->free_rid(*r);
			*r = RID();
		}
	}
	for (RID *r : { &pipeline, &shader, &upsample_pipeline, &upsample_shader, &scatter_texture, &linear_sampler, &point_sampler, &shadow_sampler, &sky_sampler, &params_buffer, &colour_buffer, &draw_pipeline, &draw_shader, &light_pipeline, &light_shader, &light_grid[0], &light_grid[1], &occupancy_pipeline, &occupancy_shader, &occupancy[0], &occupancy[1], &lights_buffer, &directional_dummy, &shadow_pipeline, &shadow_shader, &sun_slot.box_buffer, &sun_slot.texture, &sky_slot.box_buffer, &sky_slot.texture, &temporal_pipeline, &temporal_shader, &history[0], &history[1], &background_copy }) {
		if (r->is_valid()) {
			p_rd->free_rid(*r);
			*r = RID();
		}
	}
}
