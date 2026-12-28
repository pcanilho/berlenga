#[vertex]

#version 450

#VERSION_DEFINES

layout(location = 0) out vec2 uv_interp;

layout(push_constant, std430) uniform Params {
	mat3 orientation;
	vec4 projection; // only applicable if not multiview
	vec3 position;
	float time;
	vec2 pad;
	float luminance_multiplier;
	float brightness_multiplier;
	float res_luminance_multiplier;
	bool float_color_dither;
	vec2 half_res_jitter;
}
params;

void main() {
	vec2 base_arr[3] = vec2[](vec2(-1.0, -3.0), vec2(-1.0, 1.0), vec2(3.0, 1.0));
	uv_interp = base_arr[gl_VertexIndex];
	gl_Position = vec4(uv_interp, 0.0, 1.0);
}

#[fragment]

#version 450

#VERSION_DEFINES

#include "../oct_inc.glsl"

#extension GL_EXT_control_flow_attributes : require
// Material loops written [[dont_unroll]] (ShaderCompiler, DefaultIdentifierActions::loop_attributes).
#define SHADER_LOOP_DONT_UNROLL [[dont_unroll]]

#ifdef USE_MULTIVIEW
#extension GL_EXT_multiview : enable
#define ViewIndex gl_ViewIndex
#endif

#define M_PI 3.14159265359

layout(location = 0) in vec2 uv_interp;

layout(push_constant, std430) uniform Params {
	mat3 orientation;
	vec4 projection; // only applicable if not multiview
	vec3 position;
	float time;
	vec2 border_size;
	float luminance_multiplier;
	float brightness_multiplier;
	float res_luminance_multiplier;
	bool float_color_dither;
	vec2 half_res_jitter; // uv; not 0: the reprojected half resolution pass is kept unjittered, and read at the TAA jitter here
}
params;

#include "../samplers_inc.glsl"
#include "../float_color_dither_inc.glsl"

layout(set = 0, binding = 0) uniform texture2DArray volumetric_fog_noise;

layout(set = 0, binding = 1, std430) restrict readonly buffer GlobalShaderUniformData {
	vec4 data[];
}
global_shader_uniforms;

layout(set = 0, binding = 2, std140) uniform SkySceneData {
	mat4 combined_reprojection[2];
	mat4 view_inv_projections[2];
	vec4 view_eye_offsets[2];

	bool volumetric_fog_enabled; // 4 - 4
	float volumetric_fog_inv_length; // 4 - 8
	float volumetric_fog_detail_spread; // 4 - 12
	float volumetric_fog_sky_affect; // 4 - 16

	bool fog_enabled; // 4 - 20
	float fog_sky_affect; // 4 - 24
	float fog_density; // 4 - 28
	float fog_sun_scatter; // 4 - 32

	vec3 fog_light_color; // 12 - 44
	float fog_aerial_perspective; // 4 - 48

	float z_far; // 4 - 52
	uint directional_light_count; // 4 - 56
	bool fog_use_legacy_blending; // 4 - 60
	uint volumetric_fog_sampling; // 4 - 64

	uint frame_number; // 4 - 68
	uint reprojection_block; // 4 - 72
	uint reprojection_period; // 4 - 76
	uint reproject_tile; // 4 - 80

	vec4 reproject_to_prev[3];
	vec4 reproject_prev_projection;

	vec4 far_panorama_origin; // where the far panorama was drawn from; w 1 if there is one
	vec4 far_panorama_band; // its lowest and highest elevation (radians), height and width (texels)

	vec2 hidden_mask_scale; // the screen's size over the hidden mask's block
	uint reprojection_block_height;
	float pad_hidden_mask;
	vec4 reproject_uv; // the half resolution pass's uv to the screen's: scale, offset
}
sky_scene_data;

struct DirectionalLightData {
	vec4 direction_energy;
	vec4 color_size;
	bool enabled;
};

layout(set = 0, binding = 3, std140) uniform DirectionalLights {
	DirectionalLightData data[MAX_DIRECTIONAL_LIGHT_DATA_STRUCTS];
}
directional_lights;

#ifdef MATERIAL_UNIFORMS_USED
/* clang-format off */
layout(set = 1, binding = 0, std140) uniform MaterialUniforms {
#MATERIAL_UNIFORMS
} material;
/* clang-format on */
#endif

layout(set = 2, binding = 0) uniform texture2D radiance;
#ifdef USE_CUBEMAP_PASS
layout(set = 2, binding = 1) uniform texture2D half_res;
layout(set = 2, binding = 2) uniform texture2D quarter_res;
#elif defined(USE_MULTIVIEW)
layout(set = 2, binding = 1) uniform texture2DArray half_res;
layout(set = 2, binding = 2) uniform texture2DArray quarter_res;
#else
layout(set = 2, binding = 1) uniform texture2D half_res;
layout(set = 2, binding = 2) uniform texture2D quarter_res;
#endif

#if defined(USES_HALF_RES_COLOR) && !defined(USE_CUBEMAP_PASS) && !defined(USE_MULTIVIEW) && !defined(USE_HALF_RES_PASS) && !defined(USE_QUARTER_RES_PASS)
#define READS_SKY_RESOLVE
#define SKY_RESOLVE_SAMPLER sampler2D(half_res, SAMPLER_LINEAR_CLAMP)
#include "sky_resolve_inc.glsl"
#endif

// The far panorama (sky.cpp, rendering/environment/sky/far_panorama): what a sky's half resolution pass drew with
// AT_PANORAMA_PASS round the horizon, premultiplied colour and transmittance, and the distance (REPROJECTION_DEPTH).
layout(set = 2, binding = 3) uniform texture2D far_panorama_color;
layout(set = 2, binding = 4) uniform texture2D far_panorama_depth;

// The blocks of last frame's screen with no sky near them (sky_hidden_mask.glsl), for the reprojected half resolution
// pass; black in the others.
layout(set = 2, binding = 5) uniform texture2D hidden_mask;

layout(set = 3, binding = 0) uniform texture3D volumetric_fog_texture;

#ifdef USE_CUBEMAP_PASS
#define AT_CUBEMAP_PASS true
#else
#define AT_CUBEMAP_PASS false
#endif

#ifdef USE_HALF_RES_PASS
#define AT_HALF_RES_PASS true
#else
#define AT_HALF_RES_PASS false
#endif

#ifdef USE_QUARTER_RES_PASS
#define AT_QUARTER_RES_PASS true
#else
#define AT_QUARTER_RES_PASS false
#endif

#ifdef USE_PANORAMA_PASS
#define AT_PANORAMA_PASS true
#else
#define AT_PANORAMA_PASS false
#endif

// The far panorama's texel of a direction: azimuth across (from -Z toward +X, a whole turn), elevation down the band.
// x outside 0 to 1 (with y) where the band does not hold the direction or there is no panorama.
vec2 sky_far_panorama_uv(vec3 p_dir) {
	vec4 band = sky_scene_data.far_panorama_band;
	if (sky_scene_data.far_panorama_origin.w < 0.5 || band.z < 1.0) {
		return vec2(-1.0);
	}
	float v = (asin(clamp(p_dir.y, -1.0, 1.0)) - band.x) / (band.y - band.x);
	float half_texel = 0.5 / band.z;
	if (v < half_texel || v > 1.0 - half_texel) {
		return vec2(-1.0);
	}
	return vec2(fract(atan(p_dir.x, -p_dir.z) * (0.5 / M_PI) + 1.0), v);
}

// far_panorama(dir): the panorama's premultiplied colour and transmittance toward p_dir (as drawn from
// PANORAMA_ORIGIN), filtered; alpha -1 where it holds nothing.
vec4 sky_far_panorama(vec3 p_dir) {
	vec2 uv = sky_far_panorama_uv(p_dir);
	if (uv.x < 0.0) {
		return vec4(0.0, 0.0, 0.0, -1.0);
	}
	return textureLod(sampler2D(far_panorama_color, SAMPLER_LINEAR_REPEAT), uv, 0.0);
}

// far_panorama_depth(dir): the distance from PANORAMA_ORIGIN the panorama drew toward p_dir (its nearest texel), -1
// where it holds nothing.
float sky_far_panorama_depth(vec3 p_dir) {
	vec2 uv = sky_far_panorama_uv(p_dir);
	if (uv.x < 0.0) {
		return -1.0;
	}
	ivec2 size = ivec2(sky_scene_data.far_panorama_band.wz);
	ivec2 texel = clamp(ivec2(uv * vec2(size)), ivec2(0), size - 1);
	return texelFetch(sampler2D(far_panorama_depth, SAMPLER_NEAREST_CLAMP), texel, 0).r;
}

// QUARTER_RES_TABLE: the quarter resolution pass is a table of directions the sky shader lays out itself (sky.cpp,
// rendering/environment/sky/mobile/quarter_res_table), kept as the shader wrote it: no exposure, no luminance multiplier.
#if defined(SKY_QUARTER_RES_TABLE) && defined(USES_QUARTER_RES_TABLE) && !defined(USE_CUBEMAP_PASS) && !defined(USE_MULTIVIEW)
#define QUARTER_RES_IS_TABLE
#define QUARTER_RES_TABLE_SIZE SKY_QUARTER_RES_TABLE
#else
#define QUARTER_RES_TABLE_SIZE vec2(0.0)
#endif

vec4 sky_quarter_res_table(vec2 p_uv) {
#ifdef QUARTER_RES_IS_TABLE
	return textureLod(sampler2D(quarter_res, SAMPLER_LINEAR_REPEAT), p_uv, 0.0);
#else
	return vec4(0.0);
#endif
}

// REPROJECTION_SEGMENT and REPROJECTION_SEGMENTS: a compute pass may march each ray with several invocations, each
// over its own stretch, composited front to back (sky.cpp, SKY_SEGMENTED). Raster passes march the whole ray.
#ifndef SKY_SEGMENT_COUNT
#define SKY_SEGMENT_COUNT 1
#endif
#ifndef SKY_COMPUTE
#define sky_segment_index 0u
#endif
#ifndef SKY_SEGMENT_SHARE
// segment_front_transmittance(): nothing in front of a whole ray, or segments that do not share (sky.cpp).
float sky_segment_front_transmittance(float p_segment_transmittance) {
	return 1.0;
}
#endif

#GLOBALS

layout(location = 0) out vec4 frag_color;
#if defined(USE_HALF_RES_PASS) && !defined(USE_CUBEMAP_PASS) && !defined(USE_MULTIVIEW)
// The distance to what the pixel shows (REPROJECTION_DEPTH; 0 where unknown or clear), for the reprojection's
// resolve (sky_reproject.glsl). Only the 8x8 and 16x16 reprojection binds a target for it.
layout(location = 1) out float frag_reprojection_depth;
#endif

#ifdef USE_DEBANDING
// https://www.iryoku.com/next-generation-post-processing-in-call-of-duty-advanced-warfare
vec3 interleaved_gradient_noise(vec2 pos) {
	const vec3 magic = vec3(0.06711056f, 0.00583715f, 52.9829189f);
	float res = fract(magic.z * fract(dot(pos, magic.xy))) * 2.0 - 1.0;
	return vec3(res, -res, res) / 255.0;
}
#endif

#include "../volumetric_fog_sampling_inc.glsl"

vec4 volumetric_fog_process(vec2 screen_uv) {
#ifdef USE_MULTIVIEW
	vec4 reprojected = sky_scene_data.combined_reprojection[ViewIndex] * vec4(screen_uv * 2.0 - 1.0, 0.0, 1.0); // Unproject at the far plane
	vec3 fog_pos = vec3(reprojected.xy / reprojected.w, 1.0) * 0.5 + 0.5;
#else
	vec3 fog_pos = vec3(screen_uv, 1.0);
#endif

	return volumetric_fog_sample(volumetric_fog_texture, volumetric_fog_noise, SAMPLER_LINEAR_CLAMP, fog_pos, sky_scene_data.volumetric_fog_sampling, uvec2(gl_FragCoord.xy), sky_scene_data.frame_number);
}

vec4 fog_process(vec3 view, vec3 sky_color) {
	vec3 fog_color = mix(sky_scene_data.fog_light_color, sky_color, sky_scene_data.fog_aerial_perspective);

	if (sky_scene_data.fog_sun_scatter > 0.001) {
		vec4 sun_scatter = vec4(0.0);
		float sun_total = 0.0;
		for (uint i = 0; i < sky_scene_data.directional_light_count; i++) {
			vec3 light_color = directional_lights.data[i].color_size.xyz * directional_lights.data[i].direction_energy.w;
			float light_amount = pow(max(dot(view, directional_lights.data[i].direction_energy.xyz), 0.0), 8.0) * M_PI;
			fog_color += light_color * light_amount * sky_scene_data.fog_sun_scatter;
		}
	}

	return vec4(fog_color, 1.0);
}

// Eberly approximation from https://seblagarde.wordpress.com/2014/12/01/inverse-trigonometric-functions-gpu-optimization-for-amd-gcn-architecture/.
// input [-1, 1] and output [0, PI]
float acos_approx(float p_x) {
	float x = abs(p_x);
	float res = -0.156583f * x + (M_PI / 2.0);
	res *= sqrt(1.0f - x);
	return (p_x >= 0.0) ? res : M_PI - res;
}

// Based on https://math.stackexchange.com/questions/1098487/atan2-faster-approximation
// but using the Eberly coefficients from https://seblagarde.wordpress.com/2014/12/01/inverse-trigonometric-functions-gpu-optimization-for-amd-gcn-architecture/.
float atan2_approx(float y, float x) {
	float a = min(abs(x), abs(y)) / max(abs(x), abs(y));
	float s = a * a;
	float poly = 0.0872929f;
	poly = -0.301895f + poly * s;
	poly = 1.0f + poly * s;
	poly = poly * a;

	float r = abs(y) > abs(x) ? (M_PI / 2.0) - poly : poly;
	r = x < 0.0 ? M_PI - r : r;
	r = y < 0.0 ? -r : r;

	return r;
}

// What follows the sky() code: brightness, fog, the luminance multiplier. A function so the compute variant's
// segmented march (sky.cpp, SKY_SEGMENTED) runs it once on the segments' composite.
void sky_finish(vec3 color, float alpha, float reprojection_depth, vec3 cube_normal, vec2 uv, vec4 custom_fog) {
	frag_color.rgb = color;
	frag_color.a = alpha;
#if defined(USE_HALF_RES_PASS) && !defined(USE_CUBEMAP_PASS) && !defined(USE_MULTIVIEW)
	frag_reprojection_depth = reprojection_depth;
#endif
#if defined(USE_PANORAMA_PASS) || (defined(USE_QUARTER_RES_PASS) && defined(QUARTER_RES_IS_TABLE))
	return; // kept as the shader wrote it (no exposure, no fog): the passes that read it apply their own
#endif

	// Apply environment 'brightness' setting separately before fog to ensure consistent luminance.
	frag_color.rgb = frag_color.rgb * params.brightness_multiplier;

#if !defined(DISABLE_FOG) && !defined(USE_CUBEMAP_PASS)

	// The environment's fog lies over the whole sky, so only the pass that draws the sky to the screen adds it. The half and
	// quarter resolution passes are parts of that sky (HALF_RES_COLOR, QUARTER_RES_COLOR): fogged there too, a sky that adds
	// them up lay behind the same fog three times.
#if !defined(USE_HALF_RES_PASS) && !defined(USE_QUARTER_RES_PASS)
	// Draw "fixed" fog before volumetric fog to ensure volumetric fog can appear in front of the sky.
	if (sky_scene_data.fog_enabled) {
		vec4 fog = fog_process(cube_normal, frag_color.rgb);
		frag_color.rgb = mix(frag_color.rgb, fog.rgb, fog.a * sky_scene_data.fog_sky_affect);
	}

	if (sky_scene_data.volumetric_fog_enabled) {
		vec4 fog = volumetric_fog_process(uv);
		if (sky_scene_data.fog_use_legacy_blending) {
			frag_color.rgb = mix(frag_color.rgb, fog.rgb, (1.0 - fog.a) * sky_scene_data.volumetric_fog_sky_affect);
		} else {
			fog.rgb = frag_color.rgb * fog.a + fog.rgb;
			frag_color.rgb = mix(frag_color.rgb, fog.rgb, sky_scene_data.volumetric_fog_sky_affect);
		}
	}

#endif

	// FOG is the sky shader's own, written in the passes it chooses (AT_HALF_RES_PASS).
	if (custom_fog.a > 0.0) {
		frag_color.rgb = mix(frag_color.rgb, custom_fog.rgb, custom_fog.a);
	}

#endif // DISABLE_FOG

	// For mobile renderer we're multiplying by 0.5 as we're using a UNORM buffer.
	// For both mobile and clustered, we also bake in the exposure value for the environment and camera.
	frag_color.rgb = frag_color.rgb * params.luminance_multiplier;

	// Blending is disabled for Sky, so alpha doesn't blend.
	// Alpha is used for subsurface scattering so make sure it doesn't get applied to Sky.
	if (!AT_CUBEMAP_PASS && !AT_HALF_RES_PASS && !AT_QUARTER_RES_PASS) {
		frag_color.a = 0.0;
	}

#ifdef USE_DEBANDING
	frag_color.rgb += interleaved_gradient_noise(gl_FragCoord.xy) * params.luminance_multiplier;
#endif

	if (params.float_color_dither) {
		frag_color.rgb = float_color_dither(frag_color.rgb, float_color_dither_noise(gl_FragCoord.xy));
	}
}

void main() {
	vec2 uv = uv_interp * 0.5 + 0.5;
#if defined(USE_HALF_RES_PASS) && !defined(USE_CUBEMAP_PASS) && !defined(USE_MULTIVIEW)
	// Reprojected, the pass draws one screen pixel of each block. The projection turns the ray to it, so what is read at
	// the screen's uv (the quarter resolution pass, fog, SCREEN_UV) is read there too, not at the block's center: that
	// gave a whole block one color.
	uv = uv * sky_scene_data.reproject_uv.xy + sky_scene_data.reproject_uv.zw;
#endif
	vec3 cube_normal;
#if defined(USE_PANORAMA_PASS)
	{
		// The far panorama's texel (sky_far_panorama_uv() the other way round).
		vec4 band = sky_scene_data.far_panorama_band;
		float az = uv.x * 2.0 * M_PI;
		float el = mix(band.x, band.y, uv.y);
		cube_normal = vec3(sin(az) * cos(el), sin(el), -cos(az) * cos(el));
	}
#elif defined(USE_CUBEMAP_PASS)
	cube_normal = oct_to_vec3_with_border(uv, params.border_size.y);
#else
#ifdef USE_MULTIVIEW
	// In multiview our projection matrices will contain positional and rotational offsets that we need to properly unproject.
	vec4 unproject = vec4(uv_interp.x, uv_interp.y, 0.0, 1.0); // unproject at the far plane
	vec4 unprojected = sky_scene_data.view_inv_projections[ViewIndex] * unproject;
	cube_normal = unprojected.xyz / unprojected.w;

	// Unproject will give us the position between the eyes, need to re-offset
	cube_normal += sky_scene_data.view_eye_offsets[ViewIndex].xyz;
#else
	cube_normal.z = -1.0;
	cube_normal.x = (uv_interp.x + params.projection.x) / params.projection.y;
	cube_normal.y = (uv_interp.y + params.projection.z) / params.projection.w;
#ifdef USE_HALF_RES_PASS
	// rendering/environment/sky/reprojection_block 16x16 settled: one 4x4 tile in 16 takes its turn a frame (so each
	// pixel is drawn every 256 frames); a tile last frame's camera did not see is drawn whatever its turn, so what a
	// turn or a cut reveals fills at the 4x4 rate. The rest keep their history (sky_reproject.glsl), cleared here to
	// alpha -1 so the resolve knows which were drawn.
	if ((sky_scene_data.reproject_tile & 16u) != 0u) {
		ivec2 tq = ivec2(gl_FragCoord.xy) & 3;
		if (uint(tq.x + 4 * tq.y) != (sky_scene_data.reproject_tile & 15u) && (sky_scene_data.reproject_tile & 32u) != 0u) {
			vec3 pv = mat3(sky_scene_data.reproject_to_prev[0].xyz, sky_scene_data.reproject_to_prev[1].xyz, sky_scene_data.reproject_to_prev[2].xyz) * cube_normal;
			if (pv.z < -1e-5) {
				vec4 pp = sky_scene_data.reproject_prev_projection;
				vec2 prev_ndc = vec2(pv.x / -pv.z * pp.y - pp.x, pv.y / -pv.z * pp.w - pp.z);
				if (all(lessThanEqual(abs(prev_ndc), vec2(1.0)))) {
					discard;
				}
			}
		}
	}
#endif
#if defined(USE_HALF_RES_PASS) || defined(USE_QUARTER_RES_PASS)
	// rendering/environment/sky/skip_hidden: where last frame's opaque surfaces hid the sky, with none of it near, and
	// the history there has had all its samples, it is kept (cleared here as above). After 256 frames all of
	// it is drawn for 64 (sky.cpp), so the history is never missing where something moves aside, only older, and then bounded
	// by the first samples drawn there. The quarter resolution pass leaves out the same, but is drawn whole more often. Whole 2 x 2 quads, so what is drawn has its derivatives.
#ifdef USE_QUARTER_RES_PASS
	const uint skip_hidden = 128u;
#else
	const uint skip_hidden = 64u;
#endif
	if ((sky_scene_data.reproject_tile & skip_hidden) != 0u) {
		vec2 to_ndc = fwidth(uv_interp);
		vec2 center = uv_interp + (vec2((ivec2(gl_FragCoord.xy) >> 1) * 2 + 1) - gl_FragCoord.xy) * to_ndc;
		vec3 qv = vec3((center.x + params.projection.x) / params.projection.y, (center.y + params.projection.z) / params.projection.w, -1.0);
		vec3 pv = mat3(sky_scene_data.reproject_to_prev[0].xyz, sky_scene_data.reproject_to_prev[1].xyz, sky_scene_data.reproject_to_prev[2].xyz) * qv;
		if (pv.z < -1e-5) {
			vec4 pp = sky_scene_data.reproject_prev_projection;
			vec2 prev_ndc = vec2(pv.x / -pv.z * pp.y - pp.x, pv.y / -pv.z * pp.w - pp.z);
			// Clear of the edge by two of the mask's blocks: the resolve must have seen all four pixels.
			if (all(lessThanEqual(abs(prev_ndc), 1.0 - 4.0 / sky_scene_data.hidden_mask_scale))) {
				ivec2 last = textureSize(sampler2D(hidden_mask, SAMPLER_NEAREST_CLAMP), 0) - 1;
				ivec2 block = clamp(ivec2((prev_ndc * 0.5 + 0.5) * sky_scene_data.hidden_mask_scale), ivec2(0), last);
				vec2 mask = texelFetch(sampler2D(hidden_mask, SAMPLER_NEAREST_CLAMP), block, 0).rg;
				if (mask.r == 0.0 && mask.g * 255.0 > 192.5) {
					discard;
				}
			}
		}
	}
#endif
#endif
	cube_normal = mat3(params.orientation) * cube_normal;
	cube_normal = normalize(cube_normal);
#endif

	vec2 panorama_coords = vec2(atan2_approx(cube_normal.x, -cube_normal.z), acos_approx(cube_normal.y));

	if (panorama_coords.x < 0.0) {
		panorama_coords.x += M_PI * 2.0;
	}

	panorama_coords /= vec2(M_PI * 2.0, M_PI);

	vec3 color = vec3(0.0, 0.0, 0.0);
	float alpha = 1.0; // Only available to subpasses
	float reprojection_depth = 0.0;
	vec4 half_res_color = vec4(1.0);
	vec4 quarter_res_color = vec4(1.0);
	vec4 custom_fog = vec4(0.0);

#ifdef USE_CUBEMAP_PASS

#ifdef USES_HALF_RES_COLOR
	half_res_color = texture(sampler2D(half_res, SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP), vec3_to_oct_with_border(cube_normal, params.border_size));
#endif
#ifdef USES_QUARTER_RES_COLOR
	quarter_res_color = texture(sampler2D(quarter_res, SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP), vec3_to_oct_with_border(cube_normal, params.border_size));
#endif

#else

#ifdef USES_HALF_RES_COLOR
#ifdef USE_MULTIVIEW
	half_res_color = textureLod(sampler2DArray(half_res, SAMPLER_LINEAR_CLAMP), vec3(uv, ViewIndex), 0.0);
#else
#ifdef READS_SKY_RESOLVE
	if (params.half_res_jitter != vec2(0.0)) {
		half_res_color = sky_resolve_sample(uv + params.half_res_jitter, textureSize(SKY_RESOLVE_SAMPLER, 0));
	} else
#endif
	{
		half_res_color = textureLod(sampler2D(half_res, SAMPLER_LINEAR_CLAMP), uv, 0.0);
	}
#endif // USE_MULTIVIEW
#endif // USES_HALF_RES_COLOR

#if defined(USES_QUARTER_RES_COLOR) && !defined(QUARTER_RES_IS_TABLE)
#ifdef USE_MULTIVIEW
	quarter_res_color = textureLod(sampler2DArray(quarter_res, SAMPLER_LINEAR_CLAMP), vec3(uv, ViewIndex), 0.0);
#else
	quarter_res_color = textureLod(sampler2D(quarter_res, SAMPLER_LINEAR_CLAMP), uv, 0.0);
#endif // USE_MULTIVIEW
#endif // USES_QUARTER_RES_COLOR

#endif //USE_CUBEMAP_PASS

	// The lower resolution passes were written after the brightness (exposure) multiplier below, like the
	// luminance multiplier: undo it here, or a sky that adds them up takes the multiplier once per pass. Godot's
	// camera exposure multiplier is a pre-exposure (it scales lights and the sky before the buffers).
	float inv_brightness = params.brightness_multiplier > 0.0 ? 1.0 / params.brightness_multiplier : 0.0;
	// Only the color was scaled for its buffer, not the alpha.
	half_res_color.rgb *= inv_brightness / params.res_luminance_multiplier;
	quarter_res_color.rgb *= inv_brightness / params.res_luminance_multiplier;

	{
#CODE : SKY
	}

#ifdef SKY_SEGMENTED
	// One segment of a segmented march: the compute main() composites the segments, then calls sky_finish().
	sky_segment_out(color, alpha, reprojection_depth, cube_normal, uv, custom_fog);
#else
	sky_finish(color, alpha, reprojection_depth, cube_normal, uv, custom_fog);
#endif
}
