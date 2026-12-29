// Custom shader globals for RT hit groups (closest-hit and any-hit).
// Include under #ifdef RT_CUSTOM_HIT_GROUP, outside main().
// Requires: bindless_textures[] and rt_entry_material() already declared.

layout(buffer_reference, std140) readonly buffer CustomMaterialUniforms{
	/* RT_CUSTOM_UNIFORM_MEMBERS */
};

// Shared vertex/fragment built-ins at global scope so that the vertex function,
// texture #defines, and fragment_globals functions can all access them.
// Assigned to real hit values in main() before use.
CustomMaterialUniforms material = CustomMaterialUniforms(uint64_t(0));
// IN_ANY_HIT: a constant, so the compiler drops the branch the stage never takes (a material can keep its any-hit
// pass to the coverage and the light let through, the shading left to the closest hit). The shadow callable runs the
// any-hit's code for ray query candidates (raytracing_any_hit_body_inc.glsl), so it is the any-hit too.
#if defined(RT_STAGE_ANY_HIT) || defined(RT_STAGE_CALLABLE)
const bool rt_in_any_hit = true;
#elif defined(RT_MEDIUM_PROBE_LIGHT) && defined(RT_STAGE_CLOSEST_HIT)
// Also true in the closest hit for a probe that only asks for a medium's surface (MEDIUM_PROBE_FLAG): set in main().
bool rt_in_any_hit = false;
#else
const bool rt_in_any_hit = false;
#endif
MaterialData rt_mat; // Assigned in main() before rt_run_fragment_shader() is called.
vec3 vertex = vec3(0.0);
vec3 normal = vec3(0.0, 0.0, 1.0);
vec3 tangent = vec3(1.0, 0.0, 0.0);
vec3 binormal = vec3(0.0, 1.0, 0.0);
vec2 uv_interp = vec2(0.0);
vec2 uv2_interp = vec2(0.0);
vec4 color_interp = vec4(1.0);
vec3 view = vec3(0.0, 0.0, -1.0);
mat4 read_model_matrix = mat4(1.0);
mat3 model_normal_matrix = mat3(1.0);
// Writable so vertex code can override them (billboard shaders).
mat4 rt_modelview_matrix = mat4(1.0);
mat3 rt_modelview_normal_matrix = mat3(1.0);
mat4 read_view_matrix = mat4(1.0);
mat4 inv_view_matrix = mat4(1.0);
mat4 projection_matrix = mat4(1.0);
mat4 inv_projection_matrix = mat4(1.0);
float global_time = 0.0;
vec2 read_viewport_size = vec2(1.0);
bool rt_front_facing = true;
vec2 rt_screen_uv = vec2(0.0);
vec4 rt_frag_coord = vec4(0.0);
bool rt_in_shadow_pass = false;
float rt_stochastic_random = 0.5; // STOCHASTIC_RANDOM, from the path's random state (raytracing_custom_fragment_inc.glsl)
float alpha_antialiasing_edge = 0.0;
vec2 alpha_texture_coordinate = vec2(0.0);
// Vertex-stage built-ins with no RT equivalent; writes are discarded.
vec4 position = vec4(0.0);
vec4 instance_custom = vec4(0.0); // Filled by hit setup only when the material uses INSTANCE_CUSTOM.
// ASSEMBLY_MATRIX: a part's owner's object-to-world (RenderingServer.mesh_set_parts); of anything else its MODEL_MATRIX.
mat4 assembly_matrix = mat4(1.0);
// ASSEMBLY_PART_MATRIX: a part's own transform in its owner's space; the identity for anything else.
mat4 assembly_part_matrix = mat4(1.0);
// ASSEMBLY_CUSTOM: the owner record's custom data (FLAG_ASSEMBLY), else the MultiMesh record's; filled by hit setup
// only when the material uses INSTANCE_CUSTOM or ASSEMBLY_CUSTOM.
vec4 assembly_custom = vec4(0.0);
float rt_point_size = 1.0;
// IN_SHAPED_HIT: the traced surface is a capture, which went through vertex() already and keeps its own position and
// frame, so vertex() need only fill the varyings. False for a rested grass copy, whose frame is vertex()'s.
bool rt_shaped_hit = false;
// RT_KEEP_0 to 2: what vertex() stored of this copy with its capture or its rest record.
uvec4 rt_keep_0 = uvec4(0u);
uvec4 rt_keep_1 = uvec4(0u);
uvec4 rt_keep_2 = uvec4(0u);
bool rt_in_rest = false; // IN_RT_REST: a rested grass copy's hit (FLAG_REST_VARIANT).
vec3 rt_previous_vertex; // PREVIOUS_VERTEX: written by vertex(), unused here.
int rt_rest_variant = -1; // RT_REST_VARIANT / RT_REST_TRANSFORM: read only by the rest record pass.
mat4 rt_rest_transform = mat4(1.0);
float rt_displacement = 0.0; // Read by tessellated displacement only.
int rt_instance_id = 0;
int rt_vertex_id = 0;
float roughness = 0.5;
uvec4 bone_attrib = uvec4(0);
vec4 weight_attrib = vec4(0.0);
vec4 custom0_attrib = vec4(0.0);
vec4 custom1_attrib = vec4(0.0);
vec4 custom2_attrib = vec4(0.0);
vec4 custom3_attrib = vec4(0.0);
vec3 eye_offset = vec3(0.0);
float global_prev_time = 0.0;

// Global so rt_run_fragment_shader() can `return` on discard and keep its outputs.
vec3 albedo = vec3(1.0);
float alpha = 1.0;
float metallic = 0.0;
float specular = 0.5;
vec3 emission = vec3(0.0);
// BAKE_OUTPUT0..3 have no bake pass here (render_material()'s, Forward+ only): written and dropped.
vec4 bake_output_unused;
uvec2 page_feedback = uvec2(0u); // PAGE_FEEDBACK: a page this hit wants (0 none); the camera's hits store it
bool needs_full_hit = false; // NEEDS_FULL_HIT: a cheap hit (RT_CHEAP_HIT_GROUP) that only the whole shader can shade
float emission_indirect = 1.0;
vec3 normal_map = vec3(0.5, 0.5, 1.0);
vec3 bent_normal_map = vec3(0.5, 0.5, 1.0); // written by BENT_NORMAL_MAP, unused: the path tracer traces the ambient light itself
float normal_map_depth = 1.0;
float ao = 1.0;
float ao_light_affect = 0.0;
vec3 backlight = vec3(0.0);
float transmission = 0.0; // TRANSMISSION: light let straight through, tinted by albedo (thin-walled).
float ior = 0.0; // IOR: with TRANSMISSION, the IOR of the medium the surface bounds (below 1: thin).
vec3 absorption = vec3(0.0); // ABSORPTION: that medium's absorption per metre.
vec3 scattering = vec3(0.0); // SCATTERING: that medium's scattering per metre.
float scattering_anisotropy = 0.0; // SCATTERING_ANISOTROPY: its phase function's g (-1 back, 1 forward).
float hair = 0.0; // HAIR: the share of the surface that is hair fibres (raytracing_hair_inc.glsl).
vec3 hair_absorption = vec3(-1.0); // HAIR_ABSORPTION: per fibre diameter; negative = from ALBEDO.
vec2 hair_roughness = vec2(0.3); // HAIR_ROUGHNESS: longitudinal and azimuthal roughness.
float sss_strength = 0.0;
float rim = 0.0;
float rim_tint = 0.0;
float clearcoat = 0.0;
float clearcoat_roughness = 0.0;
vec3 specular_normal = vec3(0.0); // SPECULAR_NORMAL: view-space normal for the base specular lobe only (zero: NORMAL).
float anisotropy = 0.0;
vec2 anisotropy_flow = vec2(1.0, 0.0);
float alpha_scissor_threshold = -1.0; // Negative until the shader writes ALPHA_SCISSOR_THRESHOLD; 0 keeps every texel, as in raster.
float alpha_hash_scale = 1.0;
float opaque_prepass_threshold_out = 0.99; // OPAQUE_PREPASS_THRESHOLD: raster only
vec3 light_vertex = vec3(0.0);
float directional_shadow_offset = 0.0; // DIRECTIONAL_SHADOW_OFFSET: raster shadow maps only
vec2 streaming_uv = vec2(0.0); // STREAMING_UV: raster texture streaming feedback only (the path tracer makes its own requests)
float positional_shadow_offset = 0.0; // POSITIONAL_SHADOW_OFFSET: raster shadow maps only
// SUN_SHADOW: the path tracer traces a surface's own faces, so only relief marched with relief_sun_direction()
// (parallax, no faces to trace) sets it here; it scales the sun's light at this hit (rt_relief_sun_visibility).
float sun_shadow = 1.0;
vec4 ground_bounce = vec4(0.0); // GROUND_BOUNCE: raster only, the path tracer meets the ground itself
float ground_sun = 1.0; // GROUND_SUN: as GROUND_BOUNCE
float sky_visibility = 1.0; // SKY_VISIBILITY: as GROUND_BOUNCE
// sun_direction(): zero under the path tracer, which traces real shadows, so a per-pixel shadow march is skipped.
vec3 sun_direction() {
	return vec3(0.0);
}
// sun_visibility(world_position), sun_visibility_off_screen(): a ray toward the first light when it is directional, and
// its projector (the clouds' shadow), as the raster's shadow map answers. The point is absolute, the trace is not.
// Black in a compute shade kernel (rendering/pathtracing/path_core 2), which can trace nothing.
vec3 sun_visibility(vec3 p_world) {
#ifdef RT_STAGE_SHADE
	return vec3(0.0);
#else
#ifdef RT_STAGE_CLOSEST_HIT
	if (uint(get_rt_param(RT_PARAM_LIGHT_COUNT)) > 0u && lights_get_type(0u) == RT_LIGHT_TYPE_DIRECTIONAL) {
		RTLightData sun = lights_get(0u);
		vec3 lit = lights_directional_projector_color(sun, p_world - rt_origin.xyz);
		if (sun.shadow_opacity > 0.001) {
			uvec3 at = floatBitsToUint(p_world);
			uint rng = pcg_hash(at.x ^ pcg_hash(at.y ^ pcg_hash(at.z))); // the path's own random numbers do not move
			vec3 to_sun = -normalize(sun.position);
			// Not lights_shadow_transmittance(): that one moves its origin off the surface that was hit.
			vec3 from = p_world - rt_origin.xyz + to_sun * 0.01;
			vec3 traced = lights_trace_shadow_ray(from, to_sun, 10000.0, sun.light_masks >> 24u, rng);
			traced *= rt_volume_transmittance(from, to_sun, 10000.0, rng);
			lit *= mix(vec3(1.0), traced, sun.shadow_opacity);
		}
		return lit;
	}
#endif
	return vec3(1.0);
#endif
}

vec3 sun_visibility_off_screen(vec3 p_world) {
	return sun_visibility(p_world);
}
// relief_sun_direction(): toward the first light when it is directional (the sun the raster's SUN_SHADOW means).
vec3 relief_sun_direction() {
#ifdef RT_STAGE_CLOSEST_HIT
	if (uint(get_rt_param(RT_PARAM_LIGHT_COUNT)) > 0u && lights_get_type(0u) == RT_LIGHT_TYPE_DIRECTIONAL) {
		return -normalize(rt_light_buffer[0].position);
	}
#endif
	return vec3(0.0);
}
vec2 rt_point_coord = vec2(0.0);
float rt_depth = 0.0;
float premul_alpha = 1.0;
vec4 custom_radiance = vec4(0.0);
vec4 custom_irradiance = vec4(0.0);
// Six-way smoke maps (SIX_WAY_RTB/LBF): the path tracer shades the billboard from its ALBEDO and lights alone.
vec3 six_way_rtb = vec3(0.0);
vec3 six_way_lbf = vec3(0.0);
vec4 transmittance_color = vec4(0.0);
float transmittance_depth = 0.0;
float transmittance_boost = 0.0;
// Raster-only builtin. FOG writes are discarded.
vec4 fog = vec4(0.0);

#ifndef ViewIndex
#define ViewIndex 0
#endif
#ifndef SHADER_SPACE_FAR
#define SHADER_SPACE_FAR 0.0
#endif

// Screen/depth textures are unavailable in RT -- alias to bindless slot 0
// so shaders that reference them still compile (reads return dummy values).
// Use SCENE_DEPTH instead of hint_depth_texture for correct RT behavior.
#define depth_buffer bindless_textures[0]
#define color_buffer bindless_textures[0]
#define normal_roughness_buffer bindless_textures[0]

// The shader compiler wraps every normal-roughness lookup in this (scene_forward_clustered.glsl).
vec4 normal_roughness_compatibility(vec4 p_normal_roughness) {
	return p_normal_roughness;
}

// SCENE_DEPTH; far (0.0) except for primary transparent hits.
float rt_scene_depth = 0.0;

// No derivatives in hit shaders; non-zero keeps 1.0 / fwidth() finite.
const float RT_FWIDTH_EPSILON = 1e-6;

float rt_fwidth(float value) {
	return RT_FWIDTH_EPSILON;
}

vec2 rt_fwidth(vec2 value) {
	return vec2(RT_FWIDTH_EPSILON);
}

vec3 rt_fwidth(vec3 value) {
	return vec3(RT_FWIDTH_EPSILON);
}

vec4 rt_fwidth(vec4 value) {
	return vec4(RT_FWIDTH_EPSILON);
}

// dFdx/dFdy: none across a ray's hit either. Zero (a textureGrad() given them reads the finest mip, which the path
// tracer's many samples a pixel average anyway).
float rt_dfd(float value) {
	return 0.0;
}

vec2 rt_dfd(vec2 value) {
	return vec2(0.0);
}

vec3 rt_dfd(vec3 value) {
	return vec3(0.0);
}

vec4 rt_dfd(vec4 value) {
	return vec4(0.0);
}

#include "raytracing_custom_texture_inc.glsl"

/* RT_CUSTOM_TEXTURE_DEFINES */
/* RT_CUSTOM_FRAGMENT_GLOBALS */

/* RT_CUSTOM_VERTEX_FUNCTION */
/* RT_CUSTOM_FRAGMENT_FUNCTION */
