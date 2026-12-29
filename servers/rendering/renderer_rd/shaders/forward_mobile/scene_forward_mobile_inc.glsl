#define M_PI 3.14159265359
#define MAX_VIEWS 2

#include "../decal_data_inc.glsl"
#include "../oct_inc.glsl"
#include "../scene_data_inc.glsl"

#if !defined(MODE_RENDER_DEPTH) || defined(MODE_RENDER_MATERIAL) || defined(MODE_RENDER_SDF) || defined(TANGENT_USED) || defined(NORMAL_MAP_USED) || defined(BENT_NORMAL_MAP_USED) || defined(LIGHT_ANISOTROPY_USED)
#ifndef NORMAL_USED
#define NORMAL_USED
#endif
#endif

#define USING_MOBILE_RENDERER

layout(push_constant, std430) uniform DrawCall {
	uint uv_offset;
	uint instance_index;
	uint multimesh_motion_vectors_current_offset;
	uint multimesh_motion_vectors_previous_offset;
	// Mesh parts (RenderingServer.mesh_set_parts, docs/ideas/plant-assemblies.md), as in scene_forward_clustered_inc.glsl:
	// the part's word (MeshStorage::multimesh_get_assembly_word()), the first list slot of this draw's level of detail and
	// the part records each record draws there.
	uint assembly;
	uint assembly_band_base;
	uint assembly_band_parts;
#ifdef UBERSHADER
	uint sc_packed_0;
	uint sc_packed_1;
	float sc_packed_2;
	uint sc_packed_3;
	uint uc_packed_0;
#endif
}
draw_call;

/* Specialization Constants */

#ifdef UBERSHADER

#define POLYGON_CULL_DISABLED 0
#define POLYGON_CULL_FRONT 1
#define POLYGON_CULL_BACK 2

// Pull the constants from the draw call's push constants.
uint sc_packed_0() {
	return draw_call.sc_packed_0;
}

uint sc_packed_1() {
	return draw_call.sc_packed_1;
}

float sc_packed_2() {
	return draw_call.sc_packed_2;
}

uint sc_packed_3() {
	return draw_call.sc_packed_3;
}

uint uc_cull_mode() {
	return (draw_call.uc_packed_0 >> 0) & 3U;
}

#else

// Pull the constants from the pipeline's specialization constants.
layout(constant_id = 0) const uint pso_sc_packed_0 = 0;
layout(constant_id = 1) const uint pso_sc_packed_1 = 0;
layout(constant_id = 2) const float pso_sc_packed_2 = 2.0;
layout(constant_id = 4) const uint pso_sc_packed_3 = 0;

uint sc_packed_0() {
	return pso_sc_packed_0;
}

uint sc_packed_1() {
	return pso_sc_packed_1;
}

float sc_packed_2() {
	return pso_sc_packed_2;
}

uint sc_packed_3() {
	return pso_sc_packed_3;
}

#endif

bool sc_use_light_projector() {
	return ((sc_packed_0() >> 0) & 1U) != 0;
}

bool sc_use_light_soft_shadows() {
	return ((sc_packed_0() >> 1) & 1U) != 0;
}

bool sc_use_directional_soft_shadows() {
	return ((sc_packed_0() >> 2) & 1U) != 0;
}

bool sc_decal_use_mipmaps() {
	return ((sc_packed_0() >> 3) & 1U) != 0;
}

bool sc_projector_use_mipmaps() {
	return ((sc_packed_0() >> 4) & 1U) != 0;
}

bool sc_disable_fog() {
	return ((sc_packed_0() >> 5) & 1U) != 0;
}

bool sc_use_depth_fog() {
	return ((sc_packed_0() >> 6) & 1U) != 0;
}

bool sc_use_fog_aerial_perspective() {
	return ((sc_packed_0() >> 7) & 1U) != 0;
}

bool sc_use_fog_sun_scatter() {
	return ((sc_packed_0() >> 8) & 1U) != 0;
}

bool sc_use_fog_height_density() {
	return ((sc_packed_0() >> 9) & 1U) != 0;
}

bool sc_use_lightmap_bicubic_filter() {
	return ((sc_packed_0() >> 10) & 1U) != 0;
}

bool sc_use_material_debanding() {
	return ((sc_packed_0() >> 11) & 1U) != 0;
}

bool sc_multimesh() {
	return ((sc_packed_0() >> 12) & 1U) != 0;
}

bool sc_multimesh_format_2d() {
	return ((sc_packed_0() >> 13) & 1U) != 0;
}

bool sc_multimesh_has_color() {
	return ((sc_packed_0() >> 14) & 1U) != 0;
}

bool sc_multimesh_has_custom_data() {
	return ((sc_packed_0() >> 15) & 1U) != 0;
}

bool sc_scene_use_ambient_cubemap() {
	return ((sc_packed_0() >> 16) & 1U) != 0;
}

bool sc_scene_use_reflection_cubemap() {
	return ((sc_packed_0() >> 17) & 1U) != 0;
}

bool sc_scene_roughness_limiter_enabled() {
	return ((sc_packed_0() >> 18) & 1U) != 0;
}

bool sc_material_feedback() {
	return ((sc_packed_0() >> 19) & 1U) != 0;
}

uint sc_soft_shadow_samples() {
	return (sc_packed_0() >> 20) & 63U;
}

uint sc_penumbra_shadow_samples() {
	return (sc_packed_0() >> 26) & 63U;
}

uint sc_directional_soft_shadow_samples() {
	return (sc_packed_1() >> 0) & 63U;
}

uint sc_directional_penumbra_shadow_samples() {
	return (sc_packed_1() >> 6) & 63U;
}

#define SHADER_COUNT_NONE 0
#define SHADER_COUNT_SINGLE 1
#define SHADER_COUNT_MULTIPLE 2

uint option_to_count(uint option, uint bound) {
	switch (option) {
		case SHADER_COUNT_NONE:
			return 0;
		case SHADER_COUNT_SINGLE:
			return 1;
		case SHADER_COUNT_MULTIPLE:
			return bound;
	}
}

uint sc_omni_lights(uint bound) {
	uint option = (sc_packed_1() >> 12) & 3U;
	return option_to_count(option, bound);
}

uint sc_spot_lights(uint bound) {
	uint option = (sc_packed_1() >> 14) & 3U;
	return option_to_count(option, bound);
}

uint sc_area_lights(uint bound) {
	uint option = (sc_packed_1() >> 16) & 3U;
	return option_to_count(option, bound);
}

uint sc_reflection_probes(uint bound) {
	uint option = (sc_packed_1() >> 18) & 3U;
	return option_to_count(option, bound);
}

uint sc_directional_lights(uint bound) {
	uint option = (sc_packed_1() >> 20) & 3U;
	return option_to_count(option, bound);
}

uint sc_decals(uint bound) {
	if (((sc_packed_1() >> 22) & 1U) != 0) {
		return bound;
	} else {
		return 0;
	}
}

bool sc_directional_light_blend_split(uint i) {
	return ((sc_packed_1() >> (23 + i)) & 1U) != 0;
}

// SDFGI probes (rendering/global_illumination/sdfgi/mobile/enabled).
bool sc_use_sdfgi() {
	return (sc_packed_3() & 1U) != 0;
}

// Screen-space ambient occlusion (Environment.ssao_enabled), from the depth prepass.
bool sc_use_ssao() {
	return (sc_packed_3() & 2U) != 0;
}

#ifdef SUN_AND_SKY_IN_VERTEX
#define FIRST_DIRECTIONAL_LIGHT 1u // The material's vertex() has the first one's light (vertex_sun_light()).
#else
#define FIRST_DIRECTIONAL_LIGHT 0u
#endif

#ifdef SUN_AND_SKY_IN_VERTEX
// Whether the material's vertex() takes the sky's light: not where a lightmap, SDFGI, a reflection probe or ambient
// occlusion changes it at each pixel. Both stages must agree.
bool sc_sky_in_vertex() {
#ifdef USE_LIGHTMAP
	return false;
#else
	return !sc_use_sdfgi() && !sc_use_ssao() && sc_reflection_probes(8) == 0u;
#endif
}
#endif

// Screen-space sun shadows (rendering/lights_and_shadows/mobile/screen_space_shadows), from the depth prepass.
bool sc_use_screen_space_shadows() {
	return (sc_packed_3() & 4U) != 0;
}

// The color buffer is B10G11R11.
bool sc_float_color_dither() {
	return (sc_packed_3() & 8U) != 0;
}

// This draw's turn to ask for pages (PAGE_FEEDBACK, PageFeedbackRD).
bool sc_page_feedback() {
	return (sc_packed_3() & 16U) != 0;
}

// Out of the camera cut-out's reach (CAMERA_CUTOUT_REACH).
bool sc_camera_cutout_off() {
	return (sc_packed_3() & 32U) != 0;
}

// None of a region gate's regions reaches this draw (shader_set_region_gate): REGION_REACHn is false.
bool sc_region_off(uint p_gate) {
	return ((sc_packed_3() >> (6U + p_gate)) & 1U) != 0;
}

// A surface with subsurface scattering in two draws: its reflections, then the light the blur spreads.
bool sc_sss_specular_only() {
	return (sc_packed_3() & 16384U) != 0;
}

bool sc_sss_diffuse_only() {
	return (sc_packed_3() & 32768U) != 0;
}

// vec4s per record of the MultiMesh's instance state, written this frame (INSTANCE_STATE_VALID); 0: none.
uint sc_instance_state_per() {
	return (sc_packed_3() >> 16U) & 7U;
}

// render_material()'s bake pass: IN_BAKE_PASS is a constant of the pipeline, so a page's bake carries none of the code
// for the view.
bool sc_bake_pass() {
	return (sc_packed_3() & 2097152U) != 0;
}

// Drawn at half the size each way (render_mode half_resolution): the depth copy has four pixels to this one.
bool sc_half_size() {
	return (sc_packed_3() & 4194304U) != 0;
}

// A lamp's shadow whose casters are clamped to its near plane: what lies closer than 2.5 cm (LAMP_SHADOW_NEAR) goes here.
bool sc_shadow_near_cut() {
	return (sc_packed_3() & 8388608U) != 0;
}

// No clouds over the scene: no directional light has a projector and there is no cloud sky map (cloud_sky_inc.glsl).
bool sc_clouds_off() {
	return (sc_packed_3() & 16777216U) != 0;
}
#define CLOUDS_OFF sc_clouds_off()

// A mesh part (draw_call.assembly).
bool sc_assembly() {
	return (sc_packed_3() & 1048576U) != 0;
}

// The draw is one triangle that shades what shade_once_buffers kept.
bool sc_shade_once() {
	return (sc_packed_3() & 2147483648U) != 0;
}

// The froxel volumetric fog (rendering/environment/volumetric_fog/mobile/enabled).
bool sc_use_volumetric_fog() {
	return ((sc_packed_1() >> 31) & 1U) != 0;
}

half sc_luminance_multiplier() {
	return half(sc_packed_2());
}

layout(constant_id = 3) const bool sc_emulate_point_size = false;

#ifdef POINT_SIZE_USED

#define VERTEX_INDEX (sc_emulate_point_size ? gl_InstanceIndex : gl_VertexIndex)
#define RAW_INSTANCE_INDEX (sc_emulate_point_size ? (gl_VertexIndex / 6) : gl_InstanceIndex)

#else

#define VERTEX_INDEX gl_VertexIndex
#define RAW_INSTANCE_INDEX gl_InstanceIndex

#endif

// INSTANCE_INDEX: the draw's instance, or for a GPU-culled MultiMesh the record its view's list names
// (vertex_instance_index, set at the top of the vertex stage's main()).
#define INSTANCE_INDEX vertex_instance_index

// Like the luminance multiplier, but only for the sky's radiance map and the reflection probes, whose format is the same
// for every viewport (RenderForwardMobile::_render_buffers_get_map_color_format()).
#ifdef LIGHT_MAPS_10_BIT
#define REFLECTION_MULTIPLIER 2.0
#else
#define REFLECTION_MULTIPLIER 1.0
#endif

/* Set 0: Base Pass (never changes) */

#include "../light_data_inc.glsl"

layout(set = 0, binding = 2) uniform sampler shadow_sampler;

#define INSTANCE_FLAGS_DYNAMIC (1 << 3)
#define INSTANCE_FLAGS_NON_UNIFORM_SCALE (1 << 4)
#define INSTANCE_FLAGS_USE_GI_BUFFERS (1 << 5)
#define INSTANCE_FLAGS_USE_SDFGI (1 << 6)
#define INSTANCE_FLAGS_USE_LIGHTMAP_CAPTURE (1 << 7)
#define INSTANCE_FLAGS_USE_LIGHTMAP (1 << 8)
#define INSTANCE_FLAGS_USE_SH_LIGHTMAP (1 << 9)
#define INSTANCE_FLAGS_USE_VOXEL_GI (1 << 10)
#define INSTANCE_FLAGS_PARTICLES (1 << 11)
#define INSTANCE_FLAGS_PARTICLE_TRAIL_SHIFT 16
//3 bits of stride
#define INSTANCE_FLAGS_PARTICLE_TRAIL_MASK 0xFF

layout(set = 0, binding = 3, std430) restrict readonly buffer OmniLights {
	LightData data[];
}
omni_lights;

layout(set = 0, binding = 4, std430) restrict readonly buffer SpotLights {
	LightData data[];
}
spot_lights;

layout(set = 0, binding = 5, std430) restrict readonly buffer AreaLights {
	LightData data[];
}
area_lights;

layout(set = 0, binding = 6, std430) restrict readonly buffer ReflectionProbeData {
	ReflectionData data[];
}
reflections;

layout(set = 0, binding = 7, std140) uniform DirectionalLights {
	DirectionalLightData data[MAX_DIRECTIONAL_LIGHT_DATA_STRUCTS];
}
directional_lights;

#define LIGHTMAP_FLAG_USE_DIRECTION 1
#define LIGHTMAP_FLAG_USE_SPECULAR_DIRECTION 2

#define LIGHTMAP_SHADOWMASK_MODE_NONE 0
#define LIGHTMAP_SHADOWMASK_MODE_REPLACE 1
#define LIGHTMAP_SHADOWMASK_MODE_OVERLAY 2
#define LIGHTMAP_SHADOWMASK_MODE_ONLY 3

struct Lightmap {
	mat3 normal_xform;
	vec2 light_texture_size;
	float exposure_normalization;
	uint flags;
};

layout(set = 0, binding = 8, std140) restrict readonly buffer Lightmaps {
	Lightmap data[];
}
lightmaps;

struct LightmapCapture {
	vec4 sh[9];
};

layout(set = 0, binding = 9, std140) restrict readonly buffer LightmapCaptures {
	LightmapCapture data[];
}
lightmap_captures;

layout(set = 0, binding = 10) uniform texture2D decal_atlas;
layout(set = 0, binding = 11) uniform texture2D decal_atlas_srgb;

layout(set = 0, binding = 12, std430) restrict readonly buffer Decals {
	DecalData data[];
}
decals;

layout(set = 0, binding = 13, std430) restrict readonly buffer GlobalShaderUniformData {
	vec4 data[];
}
global_shader_uniforms;

layout(set = 0, binding = 14) uniform sampler DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP;

layout(set = 0, binding = 15) uniform sampler2D ltc_lut1;

layout(set = 0, binding = 16) uniform sampler2D ltc_lut2;

layout(set = 0, binding = 17) uniform texture2D area_light_atlas;

// The gas's volume shadow along the sun (LightStorage::VolumeShadow) and the particle smoke's transmittance map
// (LightStorage::SmokeShadow); see smoke_shadow_inc.glsl.
layout(set = 0, binding = 19) uniform texture3D volume_shadow_texture; // 18: the SDFGI block
layout(set = 0, binding = 20) uniform texture2D smoke_shadow_a;
layout(set = 0, binding = 21) uniform texture2D smoke_shadow_b;

// The clouds' sky visibility (WeatherMap3D's cloud sky map), as in scene_forward_clustered_inc.glsl; see cloud_sky_inc.glsl.
layout(set = 0, binding = 22) uniform texture2D cloud_sky_texture;
layout(set = 0, binding = 23, std140) uniform CloudSkyDataBlock {
	vec4 rect; // corner x, z, 1 / size, the followed point's height
	vec4 info; // x: 1 when on
}
cloud_sky_data;
#ifdef LAMP_SMOKE_SHADOWS
// The particle smoke's shadow maps of omni and spot lights (LightStorage::LampSmokeShadow; smoke_shadow_lamps_inc.glsl).
layout(set = 0, binding = 24) uniform texture2D lamp_smoke_shadow_atlas;
#endif

/* Set 1: Render Pass (changes per render pass) */

layout(set = 1, binding = 0, std140) uniform SceneDataBlock {
	SceneData data;
	SceneData prev_data;
}
scene_data_block;

struct InstanceData {
	highp mat3x4 transform;
	vec4 compressed_aabb_position_pad; // .xyz the compressed box; .w a GPU-culled MultiMesh's list offset + 1 (uint bits)
	vec3 compressed_aabb_size_pad; // Only .xyz is used.
	uint material_feedback_index; // Index into the material feedback buffer.
	vec4 uv_scale;
	uint flags;
	uint instance_uniforms_ofs; // Base offset in global buffer for instance variables.
	uint gi_offset; // GI information when using lightmapping (VCT or lightmap index).
	uint layer_mask;
	highp mat3x4 prev_transform;

	vec4 lightmap_uv_scale; // Doubles as uv_offset when needed.
	uvec2 reflection_probes;
	uvec2 omni_lights;
	uvec2 spot_lights;
	uvec2 area_lights;
	uvec2 decals;
	uvec2 padding;
#ifdef USE_DOUBLE_PRECISION
	vec4 model_precision;
	vec4 prev_model_precision;
#endif
};

layout(set = 1, binding = 1, std430) buffer restrict readonly InstanceDataBuffer {
	InstanceData data[];
}
instances;

#ifdef USE_RADIANCE_OCTMAP_ARRAY

layout(set = 1, binding = 2) uniform texture2DArray radiance_octmap;

#else

layout(set = 1, binding = 2) uniform texture2D radiance_octmap;

#endif

layout(set = 1, binding = 3) uniform texture2DArray reflection_atlas;

layout(set = 1, binding = 4) uniform texture2D shadow_atlas;

layout(set = 1, binding = 5) uniform texture2D directional_shadow_atlas;

// this needs to change to providing just the lightmap we're using..
layout(set = 1, binding = 6) uniform texture2DArray lightmap_textures[MAX_LIGHTMAP_TEXTURES * 2];

#ifdef USE_MULTIVIEW
layout(set = 1, binding = 9) uniform texture2DArray depth_buffer;
layout(set = 1, binding = 10) uniform texture2DArray color_buffer;
#define multiviewSampler sampler2DArray
#define multiviewTexture texture2DArray
#else
layout(set = 1, binding = 9) uniform texture2D depth_buffer;
layout(set = 1, binding = 10) uniform texture2D color_buffer;
#define multiviewSampler sampler2D
#define multiviewTexture texture2D
#endif // USE_MULTIVIEW

// Screen-space ambient occlusion (Environment.ssao_enabled; docs/ideas/mobile-ssao-water.md), from the depth prepass.
#ifdef USE_MULTIVIEW
layout(set = 1, binding = 33) uniform texture2DArray ao_buffer;
#else
layout(set = 1, binding = 33) uniform texture2D ao_buffer;
#endif
// Screen-space sun shadows of the first directional light (ScreenSpaceShadows), read where sc_use_screen_space_shadows().
// Two eyes have none, but declare it: their depth prepass is drawn with the set made for one view.
layout(set = 1, binding = 38) uniform texture2D screen_space_shadow;

// The varyings kept for a surface shaded once (render_mode shade_once), read where sc_shade_once().
layout(set = 1, binding = 39) uniform texture2D shade_once_buffers[SHADE_ONCE_MAX_TARGETS];

layout(set = 1, binding = 11) uniform sampler decal_sampler;

layout(set = 1, binding = 12) uniform sampler light_projector_sampler;

layout(set = 1, binding = 13 + 0) uniform sampler SAMPLER_NEAREST_CLAMP;
layout(set = 1, binding = 13 + 1) uniform sampler SAMPLER_LINEAR_CLAMP;
layout(set = 1, binding = 13 + 2) uniform sampler SAMPLER_NEAREST_WITH_MIPMAPS_CLAMP;
layout(set = 1, binding = 13 + 3) uniform sampler SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP;
layout(set = 1, binding = 13 + 4) uniform sampler SAMPLER_NEAREST_WITH_MIPMAPS_ANISOTROPIC_CLAMP;
layout(set = 1, binding = 13 + 5) uniform sampler SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_CLAMP;
layout(set = 1, binding = 13 + 6) uniform sampler SAMPLER_NEAREST_REPEAT;
layout(set = 1, binding = 13 + 7) uniform sampler SAMPLER_LINEAR_REPEAT;
layout(set = 1, binding = 13 + 8) uniform sampler SAMPLER_NEAREST_WITH_MIPMAPS_REPEAT;
layout(set = 1, binding = 13 + 9) uniform sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT;
layout(set = 1, binding = 13 + 10) uniform sampler SAMPLER_NEAREST_WITH_MIPMAPS_ANISOTROPIC_REPEAT;
layout(set = 1, binding = 13 + 11) uniform sampler SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_REPEAT;

#ifdef TEXTURE_STREAMING
// Texture streaming material feedback buffer access
layout(set = 1, binding = 25, std430) buffer restrict MaterialFeedbackBuffer {
	uint data[];
}
material_feedback;
#endif

#ifdef PAGE_FEEDBACK_SUPPORTED
// Page feedback (PAGE_FEEDBACK, PageFeedbackRD): one request per 4 x 4 pixel cell, 8 x 8 in a view larger than 1920 x 1080.
#define PAGE_FEEDBACK_CELLS (480u * 270u)
#define PAGE_FEEDBACK_TURNS 8u
// Two words a cell, the request; after all of them one word a cell, the depth of the pixel that made it.
layout(set = 1, binding = 37, std430) buffer restrict PageFeedbackBuffer {
	uint data[];
}
page_feedback_buffer;
#endif

#ifdef MODE_RENDER_SDF
// SDFGI voxelisation (rendering/global_illumination/sdfgi/mobile/enabled): as Forward+'s MODE_RENDER_SDF.
layout(r16ui, set = 1, binding = 28) uniform restrict writeonly uimage3D albedo_volume_grid;
layout(r32ui, set = 1, binding = 29) uniform restrict writeonly uimage3D emission_grid;
layout(r32ui, set = 1, binding = 30) uniform restrict writeonly uimage3D emission_aniso_grid;
layout(r32ui, set = 1, binding = 31) uniform restrict uimage3D geom_facing_grid;
layout(set = 1, binding = 32, std140) uniform SDFRegion {
	mat4 sdf_to_bounds;
	ivec3 sdf_offset;
	uint sdf_pad0;
	ivec3 sdf_size;
	uint sdf_pad1;
}
sdf_region;
#endif

// Froxel volumetric fog (premultiplied in-scattering, transmittance), as Forward+ reads it.
layout(set = 1, binding = 26) uniform texture3D volumetric_fog_texture;
layout(set = 1, binding = 27) uniform texture2DArray volumetric_fog_noise;

// SDFGI probes (rendering/global_illumination/sdfgi/mobile/enabled), as Forward+ binds them.
#define SDFGI_MAX_CASCADES 8
#define SDFGI_DATA_SET 0
#define SDFGI_DATA_BINDING 18
#include "../scene_forward_sdfgi_data_inc.glsl"
layout(set = 1, binding = 34) uniform texture2DArray sdfgi_lightprobe_texture;
layout(set = 1, binding = 35) uniform texture3D sdfgi_occlusion_cascades;

/* Set 2 Skeleton & Instancing (can change per item) */

layout(set = 2, binding = 0, std430) restrict readonly buffer Transforms {
	vec4 data[];
}
transforms;

#ifdef INSTANCE_STATE_SUPPORTED
// Instance state (docs/ideas/mobile-instance-state.md): written by the material's instance_state() in compute once a
// frame. data[0]: vec4s per record, records, time stamps; then the current half (records x vec4s), then the previous.
layout(set = 2, binding = 1, std430) restrict readonly buffer InstanceStates {
	highp vec4 data[];
}
instance_states;
#endif

#ifdef ASSEMBLY_PARTS_SUPPORTED
// The part records (owner space) of a mesh part drawn under MultiMesh records: each record's instances go through them.
layout(set = 2, binding = 2, std430) restrict readonly buffer AssemblyParts {
	vec4 data[];
}
assembly_parts;
#define ASSEMBLY_PART_COUNT (sc_assembly() ? draw_call.assembly & 0xFFFFFFu : 0u)
#define ASSEMBLY_PART_STRIDE ((draw_call.assembly >> 24u) & 7u)
#define ASSEMBLY_PART_HAS_COLOR ((draw_call.assembly & (1u << 27u)) != 0u)
#define ASSEMBLY_PART_HAS_CUSTOM ((draw_call.assembly & (1u << 28u)) != 0u)
#endif
#define ASSEMBLY_OWNER_SINGLE (sc_assembly() && (draw_call.assembly & (1u << 29u)) != 0u)

/* Set 3 User Material */
