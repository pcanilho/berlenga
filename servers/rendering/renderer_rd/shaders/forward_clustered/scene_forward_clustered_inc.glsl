#extension GL_EXT_control_flow_attributes : require
// Material loops written [[dont_unroll]] (ShaderCompiler, DefaultIdentifierActions::loop_attributes).
#define SHADER_LOOP_DONT_UNROLL [[dont_unroll]]

#define M_PI 3.14159265359
#define M_TAU 6.28318530718
#define ROUGHNESS_MAX_LOD 5

#define MAX_VOXEL_GI_INSTANCES 8
#define MAX_VIEWS 2

#extension GL_KHR_shader_subgroup_ballot : enable
#extension GL_KHR_shader_subgroup_arithmetic : enable

#include "../cluster_data_inc.glsl"
#include "../decal_data_inc.glsl"
#include "../oct_inc.glsl"
#include "../scene_data_inc.glsl"

#if !defined(MODE_RENDER_DEPTH) || defined(MODE_RENDER_MATERIAL) || defined(MODE_RENDER_SDF) || defined(MODE_RENDER_NORMAL_ROUGHNESS) || defined(MODE_RENDER_VOXEL_GI) || defined(TANGENT_USED) || defined(NORMAL_MAP_USED) || defined(BENT_NORMAL_MAP_USED) || defined(LIGHT_ANISOTROPY_USED)
#ifndef NORMAL_USED
#define NORMAL_USED
#endif
#endif

// The versions a light's cascades are drawn with in one pass (sc_shadow_views()): PASS_MODE_SHADOW's plain depth pass
// alone. Every other version leaves out the cascade's index and the four clip distances, vertex outputs it never needs.
#if defined(MODE_RENDER_DEPTH) && !defined(MODE_DUAL_PARABOLOID) && !defined(MODE_RENDER_NORMAL_ROUGHNESS) && !defined(MODE_RENDER_MATERIAL) && !defined(MODE_RENDER_SDF) && !defined(MODE_RT_CAPTURE) && !defined(MODE_VISIBILITY_IDS) && !defined(MOTION_VECTORS) && !defined(USE_MULTIVIEW)
#define SHADOW_VIEWS_USED
#endif

#if !defined(TANGENT_USED) && (defined(NORMAL_MAP_USED) || defined(BENT_NORMAL_MAP_USED) || defined(LIGHT_ANISOTROPY_USED))
#define TANGENT_USED
#endif

// IN_CLUSTER_PAGES: this draw takes streamed page clusters (geometry streaming step 4, the paged mesh variants), whose
// simplification already keeps a foliage surface's covered area (docs/ideas/cluster-blas-main.md, "Leaves").
#ifdef MESH_PAGES
#define in_cluster_pages true
#else
#define in_cluster_pages false
#endif

#ifdef USE_COMPUTE_RASTER
// scene_compute_raster.glsl: a dispatch holds many draws, so a workgroup finds its own and loads it here.
struct DrawCall {
#elif defined(MODE_RT_CAPTURE)
// One call draws many captures: each vertex loads its own (rt_capture_load_call()).
struct DrawCall {
#else
layout(push_constant, std430) uniform DrawCall {
#endif
	uint instance_index;
	uint uv_offset;
	uint multimesh_motion_vectors_current_offset;
	uint multimesh_motion_vectors_previous_offset;
	// Mesh parts (RenderingServer.mesh_set_parts, docs/ideas/plant-assemblies.md): bits 0-23 the part records drawn per
	// MultiMesh record (0: not a part under MultiMesh records), 24-26 vec4s per part record, 27 part records with
	// colour, 28 with custom data, 29 a part of a single instance's mesh (its transform is the assembly's), 30-31 the
	// parts' thinning step.
	uint assembly;
	// A mesh part under records (RenderForwardClustered::assembly_thin_parts()): bits 30-31 of assembly the thinning
	// step; the draw's first record slot (its LOD band's list start) and the part records each record draws.
	uint assembly_band_base;
	uint assembly_band_parts;
#ifdef UBERSHADER
	uint sc_packed_0;
	uint sc_packed_1;
	uint sc_packed_2;
	uint uc_packed_0;
#endif
#ifdef USE_MESH_SHADING
	uvec2 meshlet_address; // The surface's meshlet buffer (scene_forward_clustered_mesh_inc.glsl).
	uint meshlet_first;
	uint meshlet_count;
	uint mesh_flags;
	uint mesh_recheck_offset; // Prepass phase 2: the draw's first entry in mesh_recheck_list, its mesh_recheck_args record.
	uint mesh_recheck_slot;
	uint mesh_instance_count; // Copies drawn: task lanes walk meshlet_count x mesh_instance_count (meshlet fastest).
	float mesh_cull_margin; // Model-space reach of the vertex code past the rest pose (a declared bound): grows every sphere.
	uint mesh_pad_0;
	uint mesh_pad_1;
	uint mesh_pad_2;
#endif
#ifdef USE_COMPUTE_RASTER
	uint raster_flags; // RASTER_FLAG_* (scene_compute_raster.glsl)
	uvec2 meshlet_address; // The surface's meshlet buffer.
	uint meshlet_first;
	uint meshlet_count;
	uvec2 transforms_address; // The buffers of set 2.
	uvec2 states_address;
	uvec2 parts_address; // Not a part under records: any that can be read.
	uint raster_pack; // Copies per workgroup, over 1 only for a level of one small meshlet.
	uint raster_cull_list; // 1 + the draw's cull list offset, for the visibility IDs (compute_raster_visibility_inc.glsl).
	uint raster_clusters; // Drawn by clusters: 1 + its first command, 0: whole.
	uint raster_cluster_sums; // The first of its commands' sums.
	uint raster_cluster_table; // The word of the meshlet buffer where the clusters' table starts.
	uint raster_pad;
#endif
}
#if defined(USE_COMPUTE_RASTER) || defined(MODE_RT_CAPTURE)
;
DrawCall draw_call;
#else
draw_call;
#endif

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

uint uc_cull_mode() {
	return (draw_call.uc_packed_0 >> 0) & 3U;
}

#else

// Pull the constants from the pipeline's specialization constants.
layout(constant_id = 0) const uint pso_sc_packed_0 = 0;
layout(constant_id = 1) const uint pso_sc_packed_1 = 0;

uint sc_packed_0() {
	return pso_sc_packed_0;
}

uint sc_packed_1() {
	return pso_sc_packed_1;
}

#endif

bool sc_use_forward_gi() {
	return ((sc_packed_0() >> 0) & 1U) != 0;
}

bool sc_use_light_projector() {
	return ((sc_packed_0() >> 1) & 1U) != 0;
}

bool sc_use_light_soft_shadows() {
	return ((sc_packed_0() >> 2) & 1U) != 0;
}

bool sc_use_directional_soft_shadows() {
	return ((sc_packed_0() >> 3) & 1U) != 0;
}

bool sc_decal_use_mipmaps() {
	return ((sc_packed_0() >> 4) & 1U) != 0;
}

bool sc_projector_use_mipmaps() {
	return ((sc_packed_0() >> 5) & 1U) != 0;
}

bool sc_use_depth_fog() {
	return ((sc_packed_0() >> 6) & 1U) != 0;
}

bool sc_use_lightmap_bicubic_filter() {
	return ((sc_packed_0() >> 7) & 1U) != 0;
}

uint sc_soft_shadow_samples() {
	return (sc_packed_0() >> 8) & 63U;
}

uint sc_penumbra_shadow_samples() {
	return (sc_packed_0() >> 14) & 63U;
}

uint sc_directional_soft_shadow_samples() {
	return (sc_packed_0() >> 20) & 63U;
}

uint sc_directional_penumbra_shadow_samples() {
	return (sc_packed_0() >> 26) & 63U;
}

bool sc_multimesh() {
	return ((sc_packed_1() >> 0) & 1U) != 0;
}

bool sc_multimesh_format_2d() {
	return ((sc_packed_1() >> 1) & 1U) != 0;
}

bool sc_multimesh_has_color() {
	return ((sc_packed_1() >> 2) & 1U) != 0;
}

bool sc_multimesh_has_custom_data() {
	return ((sc_packed_1() >> 3) & 1U) != 0;
}

bool sc_fog_use_legacy_blending() {
	return ((sc_packed_1() >> 4) & 1U) != 0;
}

bool sc_cluster_has_area_light() {
	return ((sc_packed_1() >> 5) & 1U) != 0;
}

// Material debug view (Environment.pathtracing_debug_mode value), 0 when disabled.
uint sc_material_debug_mode() {
	return (sc_packed_1() >> 6) & 31U;
}

// VOLUMETRIC_FOG_SAMPLING_* value.
uint sc_volumetric_fog_sampling() {
	return (sc_packed_1() >> 11) & 3U;
}

bool sc_material_feedback() {
	return ((sc_packed_1() >> 13) & 1U) != 0;
}

// None of a region gate's regions reaches this draw (shader_set_region_gate): REGION_REACHn is false and the code behind
// it compiles out.
bool sc_region_off(uint p_gate) {
#ifdef REGION_GATES
	return ((sc_packed_1() >> (21U + p_gate)) & 1U) != 0;
#else
	return false;
#endif
}

// render_material()'s bake pass: IN_BAKE_PASS is a constant of the pipeline, so a page's bake carries none of the code
// for the view.
bool sc_bake_pass() {
	return ((sc_packed_1() >> 29) & 1U) != 0;
}

// A lamp's shadow whose casters are clamped to its near plane: what lies closer than 2.5 cm (LAMP_SHADOW_NEAR) goes here.
bool sc_shadow_near_cut() {
	return ((sc_packed_1() >> 30) & 1U) != 0;
}

// The camera cut-out cannot reach this draw: CAMERA_CUTOUT_REACH is false and its discard compiles out.
bool sc_camera_cutout_off() {
	return ((sc_packed_1() >> 14) & 1U) != 0;
}

// Set in the normal-roughness prepass that writes triangle IDs (docs/ideas/visibility-buffer.md); the output itself is
// its own shader version (MODE_VISIBILITY_IDS), so this only keeps those pipelines apart in the key.
bool sc_visibility_ids() {
	return ((sc_packed_1() >> 15) & 1U) != 0;
}

// Colour pass (depth EQUAL, no depth writes) of a surface the depth prepass drew with the same cut-outs: its alpha test
// and record crossfade already decided which pixels hold its depth, so the colour pass skips them (UE 5.8's "masked
// materials only in early Z" default). docs/ideas/gpu-driven-plants.md, step 5l.
bool sc_color_after_prepass() {
	return ((sc_packed_1() >> 18) & 1U) != 0;
}

// Every record's instance state was written this frame, for both of its halves (docs/ideas/gpu-driven-plants.md, step 5n):
// INSTANCE_STATE_VALID is a constant and what vertex() does without a state compiles out.
bool sc_instance_state_valid() {
	return ((sc_packed_1() >> 19) & 1U) != 0;
}

// The draw is fading (visibility range) and stays opaque: its fragments are discarded by a dither (no discard otherwise,
// so early depth tests stay for every other draw).
bool sc_dither_fade() {
	return ((sc_packed_1() >> 17) & 1U) != 0;
}

// The motion pass draws a MultiMesh whose vertices, records and transform are last frame's: the CPU knows it per draw, so
// vertex() gives last frame's position in its one call (PREVIOUS_VERTEX), with no test, no second set of attributes and
// transforms to read, and no second call compiled in.
bool sc_motion_one_call() {
	return ((sc_packed_1() >> 20) & 1U) != 0;
}

// A directional light's cascades drawn in one pass over the atlas (docs/ideas/shadow-caching.md, single-pass
// cascades): each instance takes its cascade's scene data from ShadowViews and is placed in that cascade's rectangle.
bool sc_shadow_views() {
	return ((sc_packed_1() >> 16) & 1U) != 0;
}

float sc_luminance_multiplier() {
	// Not used in clustered renderer but we share some code with the mobile renderer that requires this.
	return 1.0;
}

layout(constant_id = 2) const bool sc_emulate_point_size = false;

#ifdef POINT_SIZE_USED

#define VERTEX_INDEX (sc_emulate_point_size ? gl_InstanceIndex : gl_VertexIndex)
#define INSTANCE_INDEX (sc_emulate_point_size ? (gl_VertexIndex / 6) : gl_InstanceIndex)

#else

#define VERTEX_INDEX gl_VertexIndex
#define INSTANCE_INDEX gl_InstanceIndex

#endif

#define REFLECTION_MULTIPLIER 1.0

#define SDFGI_MAX_CASCADES 8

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
// Single-pass cascades: the cascade of an instance (bits 0-1, free since the stride left the flags), or for a GPU-culled
// MultiMesh draw (bit 2) its records' cascades are in its list. Bit 2 also marks indirect MultiMeshes, which have no cull
// list, so read it with one only. Bits 16-23 hold an animated MultiMesh's bone count, as a particle's trail.
#define INSTANCE_FLAGS_SHADOW_VIEW_SHIFT 0
#define INSTANCE_FLAGS_SHADOW_VIEW_MASK 3
#define INSTANCE_FLAGS_SHADOW_VIEW_FROM_CULL (1 << 2)
// A lone mesh drawn by its clusters for the visibility resolve (docs/ideas/software-raster.md): each cluster's draw
// carries its first triangle as its first instance (multimesh_cull.glsl, MODE_CLUSTER_FILL), not an instance offset.
// Bit 17, as particle trails only use bits 16-23 for MultiMeshes and particles.
#define INSTANCE_FLAGS_CLUSTER_TRIANGLE_BASE (1 << 17)
// A raster dice mesh's draw: DISPLACEMENT_SPACING from the scene's dice spacing. Lone meshes only, as bit 17: on particles and
// MultiMeshes the bit belongs to the trail's or the bones' count, so read it with !sc_multimesh().
#define INSTANCE_FLAGS_DICED (1 << 18)
// draw_call.assembly_band_base of a MultiMesh copy's dice mesh draw (never a mesh part's): its instance is shared with
// the undiced copies, so the draw says it.
#define ASSEMBLY_BAND_BASE_DICED 0xFFFFFFFFu
#define INSTANCE_FLAGS_PARTICLE_TRAIL_SHIFT 16
#define INSTANCE_FLAGS_FADE_SHIFT 24
//3 bits of stride
#define INSTANCE_FLAGS_PARTICLE_TRAIL_MASK 0xFF

#define SCREEN_SPACE_EFFECTS_FLAGS_USE_SSAO (1 << 0)
#define SCREEN_SPACE_EFFECTS_FLAGS_USE_SSIL (1 << 1)
#define SCREEN_SPACE_EFFECTS_FLAGS_USE_SSR (1 << 2)
#define SCREEN_SPACE_EFFECTS_FLAGS_RESOLVE_SSR (1 << 3)
#define SCREEN_SPACE_EFFECTS_FLAGS_RAYTRACED_GI (1 << 4) // the GI buffers hold the ray traced tier's light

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

#define SDFGI_DATA_SET 0
#define SDFGI_DATA_BINDING 14
#include "../scene_forward_sdfgi_data_inc.glsl"

layout(set = 0, binding = 15) uniform sampler DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP;

layout(set = 0, binding = 16) uniform texture2D best_fit_normal_texture;

layout(set = 0, binding = 17) uniform texture2D dfg;

layout(set = 0, binding = 18) uniform sampler2D ltc_lut1;

layout(set = 0, binding = 19) uniform sampler2D ltc_lut2;

layout(set = 0, binding = 20) uniform texture2D area_light_atlas;

layout(set = 0, binding = 21) uniform texture2DArray volumetric_fog_noise;

// A directional light's shadow through participating media (LightStorage::VolumeShadow): the optical depth
// from the light's side over the medium's box (u, v across the light, depth along it).
layout(set = 0, binding = 22) uniform texture3D volume_shadow_texture;
// The light gas scatters onto the surfaces around it (see gas_glow in scene_forward_clustered.glsl).
layout(set = 0, binding = 23) uniform texture3D gas_glow_texture;
layout(set = 0, binding = 24, std140) uniform GasGlowDataBlock {
	GasGlowData data;
}
gas_glow_data;
// The clouds' sky visibility (WeatherMap3D's cloud sky map): red the clear sky's share reaching the ground through
// the clouds, green the column's optical depth, blue its height, alpha its transmission straight up (mipmapped);
// see cloud_sky_light and cloud_far_sun in cloud_sky_inc.glsl.
layout(set = 0, binding = 25) uniform texture2D cloud_sky_texture;
layout(set = 0, binding = 26, std140) uniform CloudSkyDataBlock {
	vec4 rect; // corner x, z, 1 / size, the followed point's height
	vec4 info; // x: 1 when on
}
cloud_sky_data;
// The particle smoke's transmittance map along the sun (LightStorage::SmokeShadow; smoke_shadow_inc.glsl).
layout(set = 0, binding = 27) uniform texture2D smoke_shadow_a;
layout(set = 0, binding = 28) uniform texture2D smoke_shadow_b;
#ifdef LAMP_SMOKE_SHADOWS
// The particle smoke's shadow maps of omni and spot lights (LightStorage::LampSmokeShadow; smoke_shadow_lamps_inc.glsl).
layout(set = 0, binding = 29) uniform texture2D lamp_smoke_shadow_atlas;
#endif
/* Set 1: Render Pass (changes per render pass) */

layout(set = 1, binding = 0, std140) uniform SceneDataBlock {
	SceneData data;
	SceneData prev_data;
}
scene_data_block;

// Merged shadow passes (sc_shadow_views()), of a sun's cascades or of the lamps' faces: per view, its rectangle of the
// target in clip space (x min, x max, y min, y max, over w) and its scene data (RenderForwardClustered::SHADOW_VIEWS_*).
// A pass over lamps (records.x) lists its instances in ShadowRecordList: from element records.y on, the instance data each
// draws with, and its view in the top 8 bits.
layout(set = 1, binding = 49, std140) restrict readonly buffer ShadowViews {
	uvec4 records;
	vec4 rect[128];
	vec4 origin[128]; // xy: the target's pixel its fragment coordinates count from
	SceneData data[];
}
shadow_views;

struct ImplementationData {
	uint cluster_shift;
	uint cluster_width;
	uint cluster_type_size;
	uint max_cluster_element_count_div_32;

	uint ss_effects_flags;
	float ssao_light_affect;
	float ssao_ao_affect;
	float frag_coord_scale; // gl_FragCoord to screen (cluster) pixels: 1 but for a pass drawn at another size

	mat4 sdf_to_bounds;

	ivec3 sdf_offset;
	uint pad2;

	ivec3 sdf_size;
	bool gi_upscale_for_msaa;

	bool volumetric_fog_enabled;
	float volumetric_fog_inv_length;
	float volumetric_fog_detail_spread;
	uint volumetric_fog_pad;

	// The path tracer's light cache for transparents (#72): on, the grid's near
	// distance, 1 / log(far / near), and the particles' forward scattering (g).
	bool pt_light_cache_enabled;
	float pt_light_cache_near;
	float pt_light_cache_inv_log;
	float pt_particle_anisotropy;
};

layout(set = 1, binding = 1, std140) uniform ImplementationDataBlock {
	ImplementationData data;
}
implementation_data_block;

#define implementation_data implementation_data_block.data

struct InstanceData {
	mat3x4 transform;
	vec4 compressed_aabb_position_pad; // Only .xyz is used. .w is padding.
	vec3 compressed_aabb_size_pad; // Only .xyz is used. .w is padding.
	uint material_feedback_index; // Index into the material feedback buffer.
	vec4 uv_scale;
	uint flags;
	uint instance_uniforms_ofs; //base offset in global buffer for instance variables
	uint gi_offset; //GI information when using lightmapping (VCT or lightmap index)
	uint layer_mask;
	mat3x4 prev_transform;
	vec4 lightmap_uv_scale;
#ifdef USE_DOUBLE_PRECISION
	vec4 model_precision;
	vec4 prev_model_precision;
#endif
};

layout(set = 1, binding = 2, std430) buffer restrict readonly InstanceDataBuffer {
	InstanceData data[];
}
instances;

#ifdef USE_RADIANCE_OCTMAP_ARRAY

layout(set = 1, binding = 3) uniform texture2DArray radiance_octmap;

#else

layout(set = 1, binding = 3) uniform texture2D radiance_octmap;

#endif

layout(set = 1, binding = 4) uniform texture2DArray reflection_atlas;

layout(set = 1, binding = 5) uniform texture2D shadow_atlas;

layout(set = 1, binding = 6) uniform texture2D directional_shadow_atlas;

layout(set = 1, binding = 7) uniform texture2DArray lightmap_textures[MAX_LIGHTMAP_TEXTURES * 2];

layout(set = 1, binding = 8) uniform texture3D voxel_gi_textures[MAX_VOXEL_GI_INSTANCES];

layout(set = 1, binding = 9, std430) buffer restrict readonly ClusterBuffer {
	uint data[];
}
cluster_buffer;

layout(set = 1, binding = 10) uniform sampler decal_sampler;

layout(set = 1, binding = 11) uniform sampler light_projector_sampler;

layout(set = 1, binding = 12 + 0) uniform sampler SAMPLER_NEAREST_CLAMP;
layout(set = 1, binding = 12 + 1) uniform sampler SAMPLER_LINEAR_CLAMP;
layout(set = 1, binding = 12 + 2) uniform sampler SAMPLER_NEAREST_WITH_MIPMAPS_CLAMP;
layout(set = 1, binding = 12 + 3) uniform sampler SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP;
layout(set = 1, binding = 12 + 4) uniform sampler SAMPLER_NEAREST_WITH_MIPMAPS_ANISOTROPIC_CLAMP;
layout(set = 1, binding = 12 + 5) uniform sampler SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_CLAMP;
layout(set = 1, binding = 12 + 6) uniform sampler SAMPLER_NEAREST_REPEAT;
layout(set = 1, binding = 12 + 7) uniform sampler SAMPLER_LINEAR_REPEAT;
layout(set = 1, binding = 12 + 8) uniform sampler SAMPLER_NEAREST_WITH_MIPMAPS_REPEAT;
layout(set = 1, binding = 12 + 9) uniform sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT;
layout(set = 1, binding = 12 + 10) uniform sampler SAMPLER_NEAREST_WITH_MIPMAPS_ANISOTROPIC_REPEAT;
layout(set = 1, binding = 12 + 11) uniform sampler SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_REPEAT;

#ifdef MODE_RENDER_SDF

layout(r16ui, set = 1, binding = 24) uniform restrict writeonly uimage3D albedo_volume_grid;
layout(r32ui, set = 1, binding = 25) uniform restrict writeonly uimage3D emission_grid;
layout(r32ui, set = 1, binding = 26) uniform restrict writeonly uimage3D emission_aniso_grid;
layout(r32ui, set = 1, binding = 27) uniform restrict uimage3D geom_facing_grid;

//still need to be present for shaders that use it, so remap them to something
#define depth_buffer shadow_atlas
#define color_buffer shadow_atlas
#define normal_roughness_buffer shadow_atlas

#define multiviewSampler sampler2D
#define multiviewTexture texture2D
#else

#ifdef USE_MULTIVIEW
layout(set = 1, binding = 24) uniform texture2DArray depth_buffer;
layout(set = 1, binding = 25) uniform texture2DArray color_buffer;
layout(set = 1, binding = 26) uniform texture2DArray normal_roughness_buffer;
layout(set = 1, binding = 27) uniform texture2DArray ao_buffer;
layout(set = 1, binding = 28) uniform texture2DArray ambient_buffer;
layout(set = 1, binding = 29) uniform texture2DArray reflection_buffer;
#define multiviewSampler sampler2DArray
#define multiviewTexture texture2DArray
#else // USE_MULTIVIEW
layout(set = 1, binding = 24) uniform texture2D depth_buffer;
layout(set = 1, binding = 25) uniform texture2D color_buffer;
layout(set = 1, binding = 26) uniform texture2D normal_roughness_buffer;
layout(set = 1, binding = 27) uniform texture2D ao_buffer;
layout(set = 1, binding = 28) uniform texture2D ambient_buffer;
layout(set = 1, binding = 29) uniform texture2D reflection_buffer;
#define multiviewSampler sampler2D
#define multiviewTexture texture2D
#endif
layout(set = 1, binding = 30) uniform texture2DArray sdfgi_lightprobe_texture;
layout(set = 1, binding = 31) uniform texture3D sdfgi_occlusion_cascades;

struct VoxelGIData {
	mat4 xform; // 64 - 64

	vec3 bounds; // 12 - 76
	float dynamic_range; // 4 - 80

	float bias; // 4 - 84
	float normal_bias; // 4 - 88
	bool blend_ambient; // 4 - 92
	uint mipmaps; // 4 - 96

	vec3 pad; // 12 - 108
	float exposure_normalization; // 4 - 112
};

// Screen-space sun shadows for directional light 0 (Bend Studio; white when not made this frame).
layout(set = 1, binding = 50) uniform texture2D screen_space_shadow;

layout(set = 1, binding = 32, std140) uniform VoxelGIs {
	VoxelGIData data[MAX_VOXEL_GI_INSTANCES];
}
voxel_gi_instances;

layout(set = 1, binding = 33) uniform texture3D volumetric_fog_texture;

#ifdef USE_MULTIVIEW
layout(set = 1, binding = 34) uniform texture2DArray ssil_buffer;
layout(set = 1, binding = 35) uniform texture2DArray ssr_buffer;
layout(set = 1, binding = 36) uniform texture2DArray ssr_mip_level_buffer;
#else
layout(set = 1, binding = 34) uniform texture2D ssil_buffer;
layout(set = 1, binding = 35) uniform texture2D ssr_buffer;
layout(set = 1, binding = 36) uniform texture2D ssr_mip_level_buffer;
#endif // USE_MULTIVIEW

// The path tracer's light cache for transparents (#72, scene_raytracing_raygen.glsl
// plight_update): irradiance and its luminance-weighted direction, a froxel grid.
layout(set = 1, binding = 37) uniform texture3D pt_light_cache_irradiance;
layout(set = 1, binding = 38) uniform texture3D pt_light_cache_direction;
// Two-layer refraction: the front screen-reading surfaces' depth (reverse Z; 0 where none), for the second-layer pass.
layout(set = 1, binding = 39) uniform texture2D peel_depth;
// The screen copy with the second layer in it (see peel_screen_ok()).
layout(set = 1, binding = 40) uniform texture2D color_buffer_peel;
// Two-layer refraction: the second layer's depth (reverse Z; 0 where none), for the transparent pass.
layout(set = 1, binding = 41) uniform texture2D peel_depth_second;
// Two-layer refraction: the front layer as it was shaded, colour times alpha and alpha (0 where nothing is reusable), for
// the transparent pass.
layout(set = 1, binding = 56) uniform texture2D peel_front_shade;
// Mesh shading occlusion: the depth prepass's farthest-depth pyramid (depth_pyramid.glsl, shared with the GPU-driven culling; black when not built; texels past the screen hold 0).
layout(set = 1, binding = 51) uniform texture2D mesh_hiz; // 43-46 GPU-driven plants, 47 terrain VT, 48-49 single-pass cascades, 50 grass shadow LOD.
// Two-phase prepass occlusion: meshlets phase 1 skipped (instance offset, meshlet), and per draw the mesh task
// group counts (x, y, z) then the number listed.
layout(set = 1, binding = 52, std430) restrict buffer MeshRecheckList {
	uvec2 data[];
}
mesh_recheck_list;
layout(set = 1, binding = 53, std430) restrict buffer MeshRecheckArgs {
	uint data[];
}
mesh_recheck_args;

#endif

vec4 normal_roughness_compatibility(vec4 p_normal_roughness) {
	float roughness = p_normal_roughness.w;
	if (roughness > 0.5) {
		roughness = 1.0 - roughness;
	}
	roughness /= (127.0 / 255.0);
	return vec4(normalize(p_normal_roughness.xyz * 2.0 - 1.0) * 0.5 + 0.5, roughness);
}

// https://google.github.io/filament/Filament.html#toc5.3.4.7
// Note: The roughness value is inverted
vec3 prefiltered_dfg(float lod, float NoV) {
	return textureLod(sampler2D(dfg, SAMPLER_LINEAR_CLAMP), vec2(NoV, 1.0 - lod), 0.0).rgb;
}

// Compute multiscatter compensation
// https://google.github.io/filament/Filament.html#listing_energycompensationimpl
vec3 get_energy_compensation(vec3 f0, float env) {
	return 1.0 + f0 * (1.0 / env - 1.0);
}

#ifdef TEXTURE_STREAMING
// Texture streaming material feedback buffer access
layout(set = 1, binding = 42, std430) buffer restrict MaterialFeedbackBuffer {
	uint data[];
}
material_feedback;
#endif

// Page feedback (PAGE_FEEDBACK, PageFeedbackRD): one request per 8 x 8 pixel cell, up to 3840 x 2160.
#define PAGE_FEEDBACK_CELLS (480u * 270u)
layout(set = 1, binding = 47, std430) buffer restrict writeonly PageFeedbackBuffer {
	uvec2 data[];
}
page_feedback_buffer;

/* Set 2 Skeleton & Instancing (can change per item) */

#ifdef USE_COMPUTE_RASTER

// clang-format off
layout(buffer_reference, std430, buffer_reference_align = 16) readonly buffer RasterVectors {
	vec4 data[];
};
// clang-format on
RasterVectors transforms;
RasterVectors instance_states;
RasterVectors assembly_parts;

#elif defined(MODE_VISIBILITY_RESOLVE) || defined(MODE_RT_CAPTURE)

#extension GL_EXT_buffer_reference : require
#extension GL_EXT_buffer_reference_uvec2 : require

// One draw shades many MultiMeshes: each pixel sets its own (visibility_resolve_inc.glsl). One call captures many:
// each vertex sets its own (rt_capture_inc.glsl).
// clang-format off
layout(buffer_reference, std430, buffer_reference_align = 16) readonly buffer VisibilityResolveVectors {
	vec4 data[];
};
// clang-format on
VisibilityResolveVectors transforms;
VisibilityResolveVectors instance_states;
VisibilityResolveVectors assembly_parts;

#else

layout(set = 2, binding = 0, std430) restrict readonly buffer Transforms {
	vec4 data[];
}
transforms;

// Instance state (docs/ideas/gpu-driven-plants.md): written by the material's instance_state() in compute once a frame.
// data[0]: vec4s per record, records, previous half's time stamp, current half's time stamp (0 records: none).
// Then the current half (records x vec4s), then the previous half.
layout(set = 2, binding = 1, std430) restrict readonly buffer InstanceStates {
	vec4 data[];
}
instance_states;

// The part records (owner space) of a mesh part drawn under MultiMesh records (draw_call.assembly): each record's
// instance draws every part record, record r's part k at instance r x parts + k.
layout(set = 2, binding = 2, std430) restrict readonly buffer AssemblyParts {
	vec4 data[];
}
assembly_parts;

#endif // !USE_COMPUTE_RASTER && !MODE_VISIBILITY_RESOLVE && !MODE_RT_CAPTURE

#define ASSEMBLY_PART_COUNT (draw_call.assembly & 0xFFFFFFu)
#define ASSEMBLY_PART_STRIDE ((draw_call.assembly >> 24u) & 7u)
#define ASSEMBLY_PART_HAS_COLOR ((draw_call.assembly & (1u << 27u)) != 0u)
#define ASSEMBLY_PART_HAS_CUSTOM ((draw_call.assembly & (1u << 28u)) != 0u)
#define ASSEMBLY_OWNER_SINGLE ((draw_call.assembly & (1u << 29u)) != 0u)

/* Set 3 User Material */
