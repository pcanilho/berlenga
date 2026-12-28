// Shared definitions for raytracing shaders (raygen, miss, closest_hit, any_hit).
// Must be included before scene_data_inc.glsl since it defines MAX_VIEWS.
#include "../oct_inc.glsl"

#include "../oct_inc.glsl"

#define MAX_VIEWS 2

// The tables hits read by the dozen (light visibility memory, radiance cache, caustics maps). What a trace reads in them
// the fold dispatch before it wrote; what it adds goes through atomics into counters nothing reads until the next fold.
// So they need no coherent, which would make every read skip the shader core's own cache for the one the whole GPU
// shares. The exception is a slot that changes hands during the trace: a plain read of its key or stamp may be old, so
// whoever claims one decides by atomics, which see the real ones (lights_vis_record(), rt_rc_write_key()).
#ifdef RT_COHERENT_TABLES
#define RT_TABLE_COHERENT coherent
#else
#define RT_TABLE_COHERENT
#endif

// Per-geometry entry (geometries, materials, motion) of a hit. A TLAS instance's custom index is its
// first entry; multi-geometry BLASes store one entry per geometry, in geometry order.
// A shadow ray query candidate handed to its hit group's shadow callable (scene_raytracing_raygen.glsl #[callable]).
// It is live across the call in the caller's stack, so it stays small (NVIDIA's path tracing best practices: small
// payloads, little live state across calls). With RT_SHADOW_CALL_COMPACT (rendering/pathtracing/shadow_call_compact)
// the callable inverts the instance transform itself instead of receiving it (48 B), and the flags word carries the
// result back: 112 B instead of 164.
#ifdef RT_SHADOW_CALL_BATCH
// rendering/pathtracing/inline_shadow_call_batch (N > 0): the query gathers up to N custom hit group candidates while it
// traverses
// and calls each hit group's shadow callable once, after the traversal, for all of that group's candidates (multi-hit
// traversal as prefetching: Wald 2026, "Ordered Front-to-back Any-Hit Traversal in RTX"). Nothing is called inside the
// traversal loop, so the query's own state is not kept across a call, and a ray an opaque caster blocks calls nothing.
#ifndef RT_SHADOW_CALL_BATCH_MAX
#define RT_SHADOW_CALL_BATCH_MAX 2u
#endif
struct RTShadowCallCandidate {
	mat4x3 object_to_world;
	float hit_t;
	uint geometry_idx;
	uint primitive;
	uint flags; // RT_SHADOW_CALL_FRONT_FACING.
	vec2 bary;
	int instance_id;
	uint sbt_record; // Caller only: the hit group whose callable decides it.
};
struct RTShadowCallData {
	vec3 ray_origin;
	uint mask; // In: the candidates this call decides (bits), all of this callable's hit group.
	vec3 ray_direction;
	uint ray_flags; // In: the shadow ray's input flags (rt_shadow_input_flags).
	vec3 throughput; // In: the light let through so far. Out: after these candidates.
	uint flags; // In: rt_thin_shadow_share_code() << RT_SHADOW_CALL_SHARE_SHIFT. Out: RT_SHADOW_CALL_ACCEPT when one of them blocks the ray.
	RTShadowCallCandidate candidates[RT_SHADOW_CALL_BATCH_MAX];
};
#else
struct RTShadowCallData {
	mat4x3 object_to_world;
#ifndef RT_SHADOW_CALL_COMPACT
	mat4x3 world_to_object;
#endif
	vec3 ray_origin;
	float hit_t;
	vec3 ray_direction;
	uint geometry_idx;
	vec3 throughput; // In: the light let through so far. Out: after this candidate.
	uint primitive;
	vec2 bary;
	int instance_id;
	uint flags; // In: RT_SHADOW_CALL_FRONT_FACING, _SIMILAR_MEDIUM, _THIN_PASSED, the share code. Out, with RT_SHADOW_CALL_COMPACT: RT_SHADOW_CALL_*.
#ifndef RT_SHADOW_CALL_COMPACT
	uint result; // Out: RT_SHADOW_CALL_*.
#endif
};
#endif
#define RT_SHADOW_CALL_FRONT_FACING 1u
#define RT_SHADOW_CALL_SIMILAR_MEDIUM 2u // In: the ray's SHADOW_SIMILAR_MEDIUM_FLAG.
#define RT_SHADOW_CALL_THIN_PASSED 4u // In: the ray's SHADOW_THIN_PASSED_FLAG.
#define RT_SHADOW_CALL_SHARE_SHIFT 16u // In: above it, rt_thin_shadow_share_code().
#define RT_SHADOW_CALL_IGNORE 0u // The light goes on past it (throughput updated).
#define RT_SHADOW_CALL_ACCEPT 1u // It blocks the ray.

#if defined(RT_STAGE_SHADE) && defined(RT_STAGE_CLOSEST_HIT)
// rendering/pathtracing/path_core 2 (wavefront): a material's shade kernel, its closest hit's code compiled as a compute
// shader (scene_raytracing_raygen.glsl #[closest_hit], RT_STAGE_CLOSEST_HIT stays set). It shades a hit the extend pass
// recorded (rt_wf_record()), so the hit built-ins are the record's, set by the kernel's main() before the hit's code runs:
// the same values the closest hit would have read, so the same shading.
int rt_sh_custom_index = 0;
int rt_sh_geometry_index = 0;
int rt_sh_primitive = 0;
int rt_sh_cluster = -1;
int rt_sh_instance = 0;
uint rt_sh_hit_kind = 0xFEu;
float rt_sh_hit_t = 0.0;
mat4x3 rt_sh_object_to_world = mat4x3(1.0);
mat4x3 rt_sh_world_to_object = mat4x3(1.0);
vec3 rt_sh_ray_origin = vec3(0.0);
vec3 rt_sh_ray_dir = vec3(0.0, 0.0, 1.0);
uvec2 rt_sh_pixel = uvec2(0u);
#define gl_HitTEXT rt_sh_hit_t
#define gl_WorldRayOriginEXT rt_sh_ray_origin
#define gl_WorldRayDirectionEXT rt_sh_ray_dir
#define gl_ObjectToWorldEXT rt_sh_object_to_world
#define gl_WorldToObjectEXT rt_sh_world_to_object
#define gl_PrimitiveID rt_sh_primitive
#define gl_InstanceCustomIndexEXT rt_sh_custom_index
#define gl_GeometryIndexEXT rt_sh_geometry_index
#define gl_InstanceID rt_sh_instance
#define gl_HitKindEXT rt_sh_hit_kind
#define gl_ClusterIDNV rt_sh_cluster
#define gl_HitKindFrontFacingTriangleEXT 0xFEu
#define gl_HitKindBackFacingTriangleEXT 0xFFu
// As the extend pass launched it: the band's rows from offset_y, the frame's columns in the launch's word 6 (as the
// path core's passes carry it), so RT_LAUNCH_ID and RT_LAUNCH_SIZE are the pixel's and the frame's.
#define gl_LaunchIDEXT uvec3(rt_sh_pixel.x, rt_sh_pixel.y - rt_launch_band.offset_y, 0u)
#define gl_LaunchSizeEXT uvec3(rt_launch_band.orca_width_seed & 0xffffu, rt_launch_band.height, 1u)
// No nested traces in a compute shader: the hit's shadow and sky rays wait for the resume pass (rt_shadow_resolve(),
// rt_sky_visibility()), and these switches are never on where the wavefront runs (RenderRaytracing::path_wavefront_wanted()).
#undef USE_SER
#undef USE_RAY_QUERY_SHADOWS
#undef RT_INLINE_SHADOW_CALLABLES
#endif

#if defined(RT_REST_VARIANTS) && !defined(RT_STAGE_SHADE) && (defined(RT_STAGE_CLOSEST_HIT) || defined(RT_STAGE_ANY_HIT))
// A material with rest variants (rt_vertex_rest_variants): the hit built-ins that raytracing_rest_patch_inc.glsl can turn
// into a blade's are read into these first, by the hit's main().
int rt_rh_custom_index;
int rt_rh_geometry_index;
int rt_rh_primitive;
int rt_rh_instance;
mat4x3 rt_rh_object_to_world;
mat4x3 rt_rh_world_to_object;
void rt_rest_load_hit() {
	rt_rh_custom_index = gl_InstanceCustomIndexEXT;
	rt_rh_geometry_index = gl_GeometryIndexEXT;
	rt_rh_primitive = gl_PrimitiveID;
	rt_rh_instance = gl_InstanceID;
	rt_rh_object_to_world = gl_ObjectToWorldEXT;
	rt_rh_world_to_object = gl_WorldToObjectEXT;
}
#define gl_InstanceCustomIndexEXT rt_rh_custom_index
#define gl_GeometryIndexEXT rt_rh_geometry_index
#define gl_PrimitiveID rt_rh_primitive
#define gl_InstanceID rt_rh_instance
#define gl_ObjectToWorldEXT rt_rh_object_to_world
#define gl_WorldToObjectEXT rt_rh_world_to_object
#endif

#ifdef RT_REST_VARIANTS
#ifdef RT_STAGE_CALLABLE
#define RT_REST_HIT_PRIMITIVE rt_call_primitive
#define RT_REST_PRIMITIVE_TYPE uint
#define RT_REST_SET_ENTRY(m_entry) (rt_call_geometry_idx = (m_entry))
#else
#define RT_REST_HIT_PRIMITIVE gl_PrimitiveID
#define RT_REST_PRIMITIVE_TYPE int
#define RT_REST_SET_ENTRY(m_entry) (gl_InstanceCustomIndexEXT = int(m_entry) - gl_GeometryIndexEXT)
#endif
#endif

#ifdef RT_STAGE_CALLABLE
// The shadow callable (scene_raytracing_raygen.glsl #[callable]) runs a hit group's any-hit for a ray query candidate:
// the hit's built-ins come from its callable data, copied into these by its main().
uint rt_call_geometry_idx = 0u;
uint rt_call_primitive = 0u;
int rt_call_instance_id = 0;
float rt_call_hit_t = 0.0;
vec3 rt_call_ray_origin = vec3(0.0);
vec3 rt_call_ray_direction = vec3(0.0, 0.0, 1.0);
mat4x3 rt_call_object_to_world = mat4x3(1.0);
mat4x3 rt_call_world_to_object = mat4x3(1.0);
bool rt_call_front_facing = true;
#define RT_HIT_GEOMETRY_IDX rt_call_geometry_idx
#define RT_HIT_PRIMITIVE_ID rt_call_primitive
#define RT_OBJECT_TO_WORLD rt_call_object_to_world
#define RT_WORLD_TO_OBJECT rt_call_world_to_object
#define RT_WORLD_RAY_ORIGIN rt_call_ray_origin
#define RT_WORLD_RAY_DIRECTION rt_call_ray_direction
#define RT_HIT_T rt_call_hit_t
#define RT_INSTANCE_ID rt_call_instance_id
#else
#define RT_HIT_GEOMETRY_IDX (gl_InstanceCustomIndexEXT + gl_GeometryIndexEXT)
// Hit built-ins, which the shadow callable replaces with its own (above).
#define RT_OBJECT_TO_WORLD gl_ObjectToWorldEXT
#define RT_WORLD_TO_OBJECT gl_WorldToObjectEXT
#define RT_WORLD_RAY_ORIGIN gl_WorldRayOriginEXT
#define RT_WORLD_RAY_DIRECTION gl_WorldRayDirectionEXT
#define RT_HIT_T gl_HitTEXT
#define RT_INSTANCE_ID gl_InstanceID
#endif
#define RT_RQ_GEOMETRY_IDX(m_rq, m_committed) uint(rayQueryGetIntersectionInstanceCustomIndexEXT(m_rq, m_committed) + rayQueryGetIntersectionGeometryIndexEXT(m_rq, m_committed))

#ifdef RT_CLUSTERS
// Cluster BLASes (RTX Mega Geometry, render_raytracing_clusters.cpp): a cluster's ID is the index of its first
// triangle in the geometry (copy r of a merge adds r times the surface's triangle count), so the triangle's index
// is the primitive within its cluster plus that. Plain BLASes report gl_ClusterIDNoneNV (-1).
#extension GL_NV_cluster_acceleration_structure : require
#if defined(RT_STAGE_CLOSEST_HIT) || defined(RT_STAGE_ANY_HIT)
#define RT_GL_PRIMITIVE_ID (gl_PrimitiveID + max(gl_ClusterIDNV, 0))
#endif
#define RT_RQ_TRIANGLE_PRIMITIVE(m_rq, m_committed) (rayQueryGetIntersectionPrimitiveIndexEXT(m_rq, m_committed) + max(rayQueryGetIntersectionClusterIdNV(m_rq, m_committed), 0))
#else
#define RT_RQ_TRIANGLE_PRIMITIVE(m_rq, m_committed) rayQueryGetIntersectionPrimitiveIndexEXT(m_rq, m_committed)
#endif
#ifndef RT_GL_PRIMITIVE_ID
#define RT_GL_PRIMITIVE_ID gl_PrimitiveID
#endif

#ifdef RT_LSS
// Linear swept spheres (strand hair on devices that have them, render_raytracing.cpp): segment j of a strand
// surface is the round tube around triangles 4j..4j+3 of its two crossed strips (four vertices a point, the
// first strip's two sides first). A hit u along the segment reads its attributes on the first strip's centre
// line: triangle 4j (v0, v0+1, v0+4) up to the middle, 4j+1 (v0+1, v0+5, v0+4) after, with barycentrics of
// their second and third vertices.
int rt_lss_triangle(int p_segment, float p_u) {
	return p_segment * 4 + (p_u < 0.5 ? 0 : 1);
}
vec2 rt_lss_barycentrics(float p_u) {
	return p_u < 0.5 ? vec2(0.5, p_u) : vec2(p_u - 0.5, 0.5);
}
// Ray query candidates and commits that are swept spheres, as their strip triangle.
#define RT_RQ_IS_TRIANGLE(m_rq) (rayQueryGetIntersectionTypeEXT(m_rq, false) == gl_RayQueryCandidateIntersectionTriangleEXT || rayQueryIsLSSHitNV(m_rq, false))
#define RT_RQ_PRIMITIVE(m_rq, m_committed) (rayQueryIsLSSHitNV(m_rq, m_committed) ? rt_lss_triangle(rayQueryGetIntersectionPrimitiveIndexEXT(m_rq, m_committed), rayQueryGetIntersectionLSSHitValueNV(m_rq, m_committed)) : RT_RQ_TRIANGLE_PRIMITIVE(m_rq, m_committed))
#define RT_RQ_BARYCENTRICS(m_rq, m_committed) (rayQueryIsLSSHitNV(m_rq, m_committed) ? rt_lss_barycentrics(rayQueryGetIntersectionLSSHitValueNV(m_rq, m_committed)) : rayQueryGetIntersectionBarycentricsEXT(m_rq, m_committed))
#else
#define RT_RQ_IS_TRIANGLE(m_rq) (rayQueryGetIntersectionTypeEXT(m_rq, false) == gl_RayQueryCandidateIntersectionTriangleEXT)
#define RT_RQ_PRIMITIVE(m_rq, m_committed) RT_RQ_TRIANGLE_PRIMITIVE(m_rq, m_committed)
#define RT_RQ_BARYCENTRICS(m_rq, m_committed) rayQueryGetIntersectionBarycentricsEXT(m_rq, m_committed)
#endif

#ifndef PI
#define PI 3.141592653589f
#endif

// ============================================================================
// RT_PARAMS INDICES - Must match RT_PARAM_* in scene_shader_raytracing.h
// ============================================================================
// rt_params is a vec4 uniform array of RT_PARAM_COUNT floats, injected from SceneShaderRaytracing
// Access: rt_params[idx >> 2][idx & 3] or get_rt_param(idx)
#define RT_PARAM_VIS_MODE 0 // rt_params[0].x - Debug visualization mode (0 = disabled)
#define RT_PARAM_SAMPLE_COUNT 1 // rt_params[0].y - Samples per pixel
#define RT_PARAM_MAX_BOUNCES 2 // rt_params[0].z - Maximum ray bounces
#define RT_PARAM_DENOISER 3 // rt_params[0].w - Denoiser selection (0=none, 1=DLSS RR)
#define RT_PARAM_MAX_TRANSPARENCY_LAYERS 4 // rt_params[1].x - primary-segment peel budget for all blend modes (0 = transparency off)
#define RT_PARAM_TRANSPARENCY_MAX_BOUNCE 5 // rt_params[1].y - last bounce with transparency handling
#define RT_PARAM_TRANSPARENT_COUNT 6 // rt_params[1].z - instances in the unified TLAS transparent camera lane
#define RT_PARAM_TRANSPARENCY_INDIRECT_RANGE 7 // rt_params[1].w - max peel distance on non-singular bounces (0 = unlimited)
#define RT_PARAM_TRANSPARENCY_INDIRECT_FADE 8 // rt_params[2].x - fade-out length before that range (0 = hard cutoff)
#define RT_PARAM_SKY_SCREEN_ENABLED 9 // rt_params[2].y - primary-ray misses read the screen-space sky instead of the octmap
#define RT_PARAM_VOLUMETRIC_FOG_INV_LENGTH 10 // rt_params[2].z - 1 / fog length, 0 = volumetric fog disabled
#define RT_PARAM_VOLUMETRIC_FOG_DETAIL_SPREAD 11 // rt_params[2].w - 1 / detail spread
#define RT_PARAM_VOLUMETRIC_FOG_SKY_AFFECT 12 // rt_params[3].x
#define RT_PARAM_FOG_USE_LEGACY_BLENDING 13 // rt_params[3].y
#define RT_PARAM_LIGHT_COUNT 14 // rt_params[3].z - Number of active lights in light buffer
#define RT_PARAM_FRAME_INDEX 15 // rt_params[3].w - Frame counter for temporal variation
#define RT_PARAM_DECAL_COUNT 16 // rt_params[4].x - decals in the decal volume TLAS
#define RT_PARAM_DECAL_MODE 17 // rt_params[4].y - RT_DECAL_MODE_*: which path vertices receive decals
#define RT_PARAM_TRANSPARENCY_DOMINANT_LAYER_ALPHA 18 // rt_params[4].z - min alpha of the first peel layer to own depth/velocity (0 = never)
#define RT_PARAM_MAX_TRANSPARENCY_LAYERS_REFLECTION 19 // rt_params[4].w - peel budget on singular (mirror) bounce segments
#define RT_PARAM_MAX_TRANSPARENCY_LAYERS_INDIRECT 20 // rt_params[5].x - peel budget on other indirect segments
#define RT_PARAM_SELF_SHADOW_MASK 21 // rt_params[5].y - TLAS shadow group bit of SELF_SHADOWING casters (low byte, 0 = none) and the tiny far lane bit (next byte, rt_tiny_bit())
#define RT_PARAM_VOLUMETRIC_FOG_SAMPLING 22 // rt_params[5].z - VOLUMETRIC_FOG_SAMPLING_* froxel lookup filter
#define RT_PARAM_MATERIAL_FEATURES 23 // rt_params[5].w - RT_MATERIAL_FEATURE_* bits of the traced material features
#define RT_MATERIAL_FEATURE_CLEARCOAT 1u // rendering/pathtracing/clearcoat
#define RT_MATERIAL_FEATURE_BACK_LIGHTING 2u // rendering/pathtracing/back_lighting
#define RT_MATERIAL_FEATURE_TRANSMISSION 4u // rendering/pathtracing/transmission
#define RT_MATERIAL_FEATURE_REFRACTION 8u // rendering/pathtracing/refraction
#define RT_MATERIAL_FEATURE_SUBSURFACE 16u // rendering/pathtracing/subsurface_scattering
#define RT_MATERIAL_FEATURE_HAIR 32u // rendering/pathtracing/hair
#define RT_MATERIAL_FEATURE_MEDIA 64u // some traced material can bound a medium (not a setting)
#define RT_MATERIAL_FEATURE_SER_HINTS 128u // rendering/pathtracing/ser_coherence_hints
#define RT_MATERIAL_FEATURE_BOUNCE_HIT_GROUPS 256u // rendering/pathtracing/bounce_hit_groups
#define RT_MATERIAL_FEATURE_BOUNCE_LIGHT_SELECTION 512u // rendering/pathtracing/bounce_light_selection
#define RT_MATERIAL_FEATURE_SER_TERMINATION_HINT 1024u // rendering/pathtracing/ser_termination_hint
#define RT_MATERIAL_FEATURE_SPECULAR_FILTERING 2048u // rendering/pathtracing/specular_filtering: footprint NDF filtering (shade_and_bounce())
#define RT_MATERIAL_FEATURE_SKY_RAY_BY_SHARE 32768u // rendering/pathtracing/sky_ray_by_share (rt_shadow_ray_chance())
#define RT_MATERIAL_FEATURE_SKY_VISIBILITY_2STATE 4096u // rendering/pathtracing/opacity_micromap_2state_sky_visibility (RT_SKY_VISIBILITY_RAY_FLAGS)
#define RT_MATERIAL_FEATURE_CHEAP_CAMERA_HITS 8192u // rendering/pathtracing/cheap_camera_hits
#define RT_MATERIAL_FEATURE_DIFFUSE_HIT_GROUPS 16384u // rendering/pathtracing/diffuse_hit_groups
#define RT_MATERIAL_FEATURE_CACHE_BEFORE_HIT 524288u // rendering/pathtracing/radiance_cache_before_hit (raytracing_hit_object_inc.glsl)
#define RT_MATERIAL_FEATURE_SER_THIN_SHADOW_HINT 65536u // rendering/pathtracing/ser_thin_shadow_hint (rt_thin_shadow_vertex_filters())
#define RT_MATERIAL_FEATURE_THIN_SHARE_BY_THROUGHPUT 131072u // rendering/pathtracing/thin_shadow_share_by_throughput (rt_thin_shadow_vertex_share())
#define RT_MATERIAL_FEATURE_THIN_LIGHT_BY_MATERIAL 262144u // rendering/pathtracing/thin_shadow_light_by_material (lights_trace_thin_walk())
#define RT_MATERIAL_FEATURE_THIN_LIGHT_COVERED 1048576u // fire, mud or snow may lie on plants now: herbs ask their shader (rt_entry_thin_light())
#define RT_MATERIAL_FEATURE_HAZE_RAY_BY_SHARE 2097152u // rendering/pathtracing/haze_ray_by_share (rt_volume_direct())

// RT_PARAM_VIS_MODE values. Must match Environment::PathtracingDebugMode.
#define RT_VIS_TRANSPARENCY_LAYERS 23
#define RT_VIS_DYNAMIC_GEOMETRY 29
#define RT_VIS_TEXTURE_MIP 30

// True when p_vis_mode traces transparency peels: normal shading, and the debug views that show transparent layers.
bool rt_debug_keeps_transparency(int p_vis_mode) {
	return p_vis_mode == 0 || p_vis_mode == RT_VIS_TRANSPARENCY_LAYERS || p_vis_mode == RT_VIS_DYNAMIC_GEOMETRY;
}
// The transparent pass's traced light cache (#72, scene_raytracing_raygen.glsl plight_update)
#define RT_PARAM_PLIGHT_NEAR 25 // the grid's depth range (view distance, metres)
#define RT_PARAM_PLIGHT_FAR 26
#define RT_PARAM_PLIGHT_STATE 27 // bit 0: the image pair written this frame; bit 1: last frame's is valid
#define RT_PARAM_PLIGHT_BOUNCE 28 // one sky / bounce ray a block of this many cells across (1, 2, 4); 0: none
#define RT_PARAM_PLIGHT_TILE 29 // pixels a cell across (8, more at large sizes)
#define RT_PARAM_LIGHT_VISIBILITY 30 // 1: light selection reads and feeds the light visibility memory (raytracing_lights_inc.glsl)
#define RT_PARAM_RADIANCE_CACHE 31 // 1: bounce paths read and train the radiance cache, 2: at every bounce (radiance_cache_every_bounce), plus radiance_cache_fine_levels (raytracing_radiance_cache_inc.glsl)
#define RT_PARAM_BG_COLOR_R 32 // camera-ray background for color environments (linear, energy applied)
#define RT_PARAM_BG_COLOR_G 33
#define RT_PARAM_BG_COLOR_B 34
#define RT_PARAM_BG_COLOR_ENABLED 35
// Water caustics for the first directional light (raytracing_caustics_inc.glsl)
#define RT_PARAM_CAUSTICS_STATE 36 // 0 off, else 1 + the slot written + 4 when last frame's is valid
#define RT_PARAM_CAUSTICS_SIZE 37 // the area's width, metres
#define RT_PARAM_SSS_SCALE 38 // subsurface scattering radius at strength 1, metres
#define RT_PARAM_WETNESS_MAP 39 // WeatherMap3D state map, bindless index (green = wetness)
#define RT_PARAM_WETNESS_RECT_X 40 // its world XZ rect; width 0 = no weather map
#define RT_PARAM_WETNESS_RECT_Y 41
#define RT_PARAM_WETNESS_RECT_W 42
#define RT_PARAM_WETNESS_RECT_H 43
#define RT_PARAM_LIGHT_REUSE 44 // 0 off, else 1 + the reservoir slot written + 2 when last frame's is valid (raytracing_lights_inc.glsl)
#define RT_PARAM_SNOW_MAP 45 // SnowCover3D snow map, bindless index (depth m, albedo, wetness, density / 1000)
#define RT_PARAM_SNOW_RECT_X 46 // its world XZ rect; width 0 = no snowpack
#define RT_PARAM_SNOW_RECT_Y 47
#define RT_PARAM_SNOW_RECT_W 48
#define RT_PARAM_SNOW_RECT_H 49
#define RT_PARAM_SNOW_WORLD_MAP 50 // SnowCover3D world tier map, same channels; drawn outside the near square
#define RT_PARAM_SNOW_WORLD_RECT_X 51 // its world XZ rect; width 0 = none
#define RT_PARAM_SNOW_WORLD_RECT_Y 52
#define RT_PARAM_SNOW_WORLD_RECT_W 53
#define RT_PARAM_SNOW_WORLD_RECT_H 54
#define RT_PARAM_SNOW_CATCH_MAP 55
#define RT_PARAM_INDIRECT_REUSE 56 // 0 off, else 1 + the reservoir slot written + 2 when last frame's is valid (raytracing_indirect_reuse_inc.glsl)
#define RT_PARAM_SNOW_EXACT_GLINTS 57 // 1: every snow grain is a facet, per ray (snow_grain_facet in the raygen)
#define RT_PARAM_TRANSMISSION_BOUNCES 58 // extra path segments for transmission past the first (glass, ice, water), outside max bounces
#define RT_PARAM_GROUND_DEFORM_MAP 60 // GroundSurface3D deform map (dent, rim, albedo and roughness factors), 0 = none
#define RT_PARAM_GROUND_DEFORM_X 61 // its world XZ origin and size
#define RT_PARAM_GROUND_DEFORM_Z 62
#define RT_PARAM_GROUND_DEFORM_SIZE 63
#define RT_PARAM_CONTACT_WET_MAP 64 // WeatherMap3D contact wetness (weather_contact_map, R), 0 = none
#define RT_PARAM_CONTACT_WET_X 65 // its world XZ origin and side
#define RT_PARAM_CONTACT_WET_Z 66
#define RT_PARAM_CONTACT_WET_SIZE 67
#define RT_PARAM_GROUND_WET_MAP 69 // GroundSurface3D pore water map (wetness, sheen; last row its rect), 0 = none
#define RT_PARAM_GROUND_RIPPLE_MAP 68 // GroundSurface3D ripple map for far ripples (sand stage 3), 0 = none
#define RT_PARAM_GROUND_NEAR_MAP 70 // GroundSurface3D finer near field (mud stage 0), as the deform map, 0 = none
#define RT_PARAM_GROUND_NEAR_X 71 // its world XZ origin and size
#define RT_PARAM_GROUND_NEAR_Z 72
#define RT_PARAM_GROUND_NEAR_SIZE 73
#define RT_PARAM_VEHICLE_MUD_SPLATS 74 // PhysXVehicle3D stuck clods (mud stage 4b), bindless index, 0 = none
// WeatherMap3D's precipitation phase (weather_precip_phase): the rain share at a height for the raindrop rings
#define RT_PARAM_PRECIP_TEMPERATURE 75 // air temperature at the reference ground height (C)
#define RT_PARAM_PRECIP_LAPSE 76 // its fall with height (K/m)
#define RT_PARAM_PRECIP_HUMIDITY 77 // relative humidity, 0..1
#define RT_PARAM_PRECIP_GROUND 78 // the reference ground height (m, world)
#define RT_PARAM_RAIN_MAP 79 // WeatherMap3D's rain map (weather_rain_map, rect = RT_PARAM_WETNESS_RECT_*): G canopy wetness; 0 = none
#define RT_PARAM_HAZE_SIGMA 80 // WeatherMap3D aerosol haze as a traced medium: extinction (1/m) at the base, 0 = none
#define RT_PARAM_HAZE_ALBEDO 81
#define RT_PARAM_HAZE_HEIGHT 82 // scale height (m)
#define RT_PARAM_HAZE_BASE 83 // base height, relative to rt_origin
#define RT_PARAM_HAZE_REACH 84 // how far rays that reach the sky carry it (the sky's own aerosol starts there)
#define RT_PARAM_PRECIP_NOSE 85 // WeatherMap3D's warm layer aloft (weather_warm_nose): peak (C)
#define RT_PARAM_PRECIP_NOSE_BASE 86 // and base (m above RT_PARAM_PRECIP_GROUND)
#define RT_PARAM_CUTOUT_X 92 // the camera cut-out (camera_cutout global): target (world), radius (m, 0 none), floor (world m)
#define RT_PARAM_CUTOUT_Y 93
#define RT_PARAM_CUTOUT_Z 94
#define RT_PARAM_CUTOUT_RADIUS 95
#define RT_PARAM_CUTOUT_FLOOR 96
#define RT_PARAM_RAIN_FALLBACK 87 // with no weather map, the rain RainFall3D falls (mm/h liquid)
#define RT_PARAM_WATER_IMPACTS 88 // footsteps in standing water: (bindless index + 1) * 32 + live count; 0 none
#define RT_PARAM_OMM_SHADOW_FOOTPRINT 90 // opacity_micromap_2state_shadow_footprint: pixel footprint (m) from which light shadow rays read micromaps two-state (0 = off)
#define RT_PARAM_WIND_MAP 89 // WeatherMap3D's 10 m wind (weather_wind_map, m/s in rg) over the wetness rect; 0 none
#define RT_PARAM_CLOUD_SKY_MAP 97 // WeatherMap3D's cloud sky map (weather_cloud_sky_map); 0 none
#define RT_PARAM_CLOUD_SKY_X 98 // its corner (world x, z); it spans RT_CLOUD_SKY_EXTENT
#define RT_PARAM_CLOUD_SKY_Z 99
#define RT_CLOUD_SKY_EXTENT 32768.0 // m, WeatherMap3D::kLightGridExtent
#define RT_PARAM_GROUND_MUD_ALBEDO 100 // the mud scan (material.cpp ground_mud_detail()): bindless indices, 0 none
#define RT_PARAM_GROUND_MUD_NORMAL 101
#define RT_PARAM_GROUND_MUD_ROUGHNESS 102
#define RT_PARAM_GROUND_MUD_HEIGHT 103
#define RT_PARAM_GROUND_MUD_SCALE 104 // 1 / tile (1 / m); 0 none
#define RT_PARAM_GROUND_MUD_NORMAL_STRENGTH 105
#define RT_PARAM_GROUND_MUD_ROUGHNESS_MEAN 106 // 0: no roughness detail
#define RT_PARAM_RADIANCE_CACHE_BEFORE_MATERIAL 107 // 1: a bounce the radiance cache ends skips its material (rt_rc_end_before_material())
#define RT_PARAM_GROUND_SAND_SCAN_ALBEDO 108 // the sand scans (material.cpp ground_sand_detail()): bindless indices, 0 none
#define RT_PARAM_GROUND_SAND_SCAN_NORMAL 109
#define RT_PARAM_GROUND_SAND_SCAN_ROUGHNESS 110
#define RT_PARAM_GROUND_SAND_SCAN_SCALE 111
#define RT_PARAM_GROUND_SAND_SCAN_NORMAL_STRENGTH 112
#define RT_PARAM_GROUND_SAND_SCAN_ROUGHNESS_MEAN 113
#define RT_PARAM_GROUND_BEACH_SCAN_ALBEDO 114
#define RT_PARAM_GROUND_BEACH_SCAN_NORMAL 115
#define RT_PARAM_GROUND_BEACH_SCAN_ROUGHNESS 116
#define RT_PARAM_GROUND_BEACH_SCAN_SCALE 117
#define RT_PARAM_GROUND_BEACH_SCAN_NORMAL_STRENGTH 118
#define RT_PARAM_GROUND_BEACH_SCAN_ROUGHNESS_MEAN 119
#define RT_PARAM_GROUND_BEACH_SEA_LEVEL 120 // the beach band (m)
#define RT_PARAM_GROUND_BEACH_HEIGHT 121
#define RT_PARAM_GROUND_SAND_SCAN_HEIGHT 122 // the sand and beach scans' height maps
#define RT_PARAM_GROUND_BEACH_SCAN_HEIGHT 123
#define RT_PARAM_THIN_SHADOW_SHARE 124 // thin_shadow_ray_share: the light shadow rays that filter through thin casters; the rest take them as solid (0 = off)
#define RT_PARAM_TEXTURE_MIPMAP_BIAS 125 // the render buffers' sampler mipmap bias (bindings 16-27)
#define RT_PARAM_DLSS_RR_CURVED_MIRRORS 126 // 1: specular motion and surface replacement follow mirror curvature
#define RT_PARAM_SHADOW_ROULETTE 127 // shadow_transmittance_roulette: light share below which shadow rays play roulette (0 = off)
#define RT_PARAM_BOUNCE_RATE 128 // bounce_ray_rate: share of the samples that light what their first bounce hits, in 64ths
#define RT_PARAM_SUN_CLEARANCE_MAP 129 // sun_clearance_map (RTSunClearance): bindless index, 0 none
#define RT_PARAM_SUN_CLEARANCE_SLOPE_X 130 // the first directional light's x / y and z / y
#define RT_PARAM_SUN_CLEARANCE_SLOPE_Z 131
#define RT_PARAM_SUN_CLEARANCE_CORNER_X 132 // the map's corner, slid along the light to height 0
#define RT_PARAM_SUN_CLEARANCE_CORNER_Z 133
#define RT_PARAM_SUN_CLEARANCE_INV_CELL 134
#define RT_PARAM_SUN_CLEARANCE_TOP 135 // above it nothing in the scene casts a shadow
#define RT_VIS_MIRROR_GUIDES 31

// ============================================================================
// PATHTRACING PAYLOAD (32 bytes, fp16/unorm-packed)
// ============================================================================
// Radiance (r) and throughput (T) interleaved as fp16 into 3 uints:
//   [0]=rg, [1]=bR, [2]=GB  (packHalf2x16 pairs).
// The next-bounce origin is not stored: raygen reconstructs it from the
// current ray and hit_t as `offset_ray_origin(ray_origin + ray_dir * hit_t,
// offset_normal, hit_t)`. The offset normal and next direction are stored as
// 16-bit unorm octahedral pairs (effective angular error <~0.001 deg,
// below the 8-bit normal quantization baked into offset_ray_origin).
// Use PathState + path_pack/path_unpack for fp32 working copies.

#ifdef RT_SHARED_HIT_LIGHTING
#define RT_SURFACE_WORDS 12 // RT_LIBRARY_SURFACE_PAYLOAD_SIZE must hold them (rendering_device_driver_vulkan.cpp)
#define RT_SURFACE_FLAGS 8 // the word that says what the others hold; the raygen clears it before each trace
#define RT_SURFACE_READY 1u // a material step left a surface to light
#endif

struct PathPayload {
	uint packed_rt[3]; // 12 bytes - radiance+throughput interleaved as fp16
	uint packed_bounces_flags; //  4 bytes - flag bits 7-31 (below), [diffuse:3][total:4]
	uint rng_state; //  4 bytes - RNG state for PCG
	float hit_t; //  4 bytes - surface distance, even on termination; -1 on a scene miss
	uint oct_offset_nrm; //  4 bytes - packUnorm2x16(vec3_to_oct(offset normal))
	uint oct_next_dir; //  4 bytes - packUnorm2x16(vec3_to_oct(next direction)); peel-ray input: SCENE_DEPTH, see path_pack_peel()
	float bsdf_pdf; //  4 bytes - solid-angle density the ray's direction was drawn with at a vertex that also sampled emissive surfaces; 0: none (emission counts in full). Lowest bit: rt_sky_mark_pdf()
#ifdef RT_SHARED_HIT_LIGHTING
	uint surface[RT_SURFACE_WORDS]; // the surface a material step hands to the lighting step (raytracing_hit_surface_inc.glsl)
#endif
};

// What a hit keeps of its payload across a ray of its own. The surface words are none of it: only the lighting step has read
// them by then (rt_surface_load()), and 48 bytes a thread need not live across every shadow ray.
#ifdef RT_SHARED_HIT_LIGHTING
struct PathPayloadKept {
	uvec4 a;
	uvec4 b;
	float bsdf_pdf;
};
PathPayloadKept rt_payload_keep(PathPayload p) {
	return PathPayloadKept(uvec4(p.packed_rt[0], p.packed_rt[1], p.packed_rt[2], p.packed_bounces_flags),
			uvec4(p.rng_state, floatBitsToUint(p.hit_t), p.oct_offset_nrm, p.oct_next_dir), p.bsdf_pdf);
}
void rt_payload_restore(inout PathPayload p, PathPayloadKept k) {
	p.packed_rt[0] = k.a.x;
	p.packed_rt[1] = k.a.y;
	p.packed_rt[2] = k.a.z;
	p.packed_bounces_flags = k.a.w;
	p.rng_state = k.b.x;
	p.hit_t = uintBitsToFloat(k.b.y);
	p.oct_offset_nrm = k.b.z;
	p.oct_next_dir = k.b.w;
	p.bsdf_pdf = k.bsdf_pdf;
}
#else
#define PathPayloadKept PathPayload
#define rt_payload_keep(m_payload) m_payload
#define rt_payload_restore(m_payload, m_kept) m_payload = m_kept
#endif

// Set by payload_set_cone_width(), cleared by path_pack(): oct_next_dir holds the ray cone's width
// at the ray's origin (texture level of detail), not a direction. Bit 14.
const uint CONE_WIDTH_FLAG = (1u << 14);
// The camera cut-out probe rides in the payload's hit_t (the flag bits are all taken): raygen sends
// -(t_cut + CUTOUT_PROBE_BASE), a miss leaves it, and a surface that opens in the cut answers -(CUTOUT_REPORT_SCALE * t),
// below -CUTOUT_REPORTED for every t past the ray's start. Scaled by a power of two, t comes back exact: added to 1e6 it
// was rounded to 6 cm, so in bands the ray met the same surface again until its layers ran out, and in the bands between
// it passed whatever lay just behind.
const float CUTOUT_PROBE_BASE = 2.0;
const float CUTOUT_REPORTED = 1.0e6;
const float CUTOUT_REPORT_SCALE = 1099511627776.0; // 2^40
// Surfaces a camera ray passes in the cut before it goes on from the cut's end, through everything short of it.
const uint CUTOUT_MAX_LAYERS = 32u;

// The camera segment's payload hit_t from a cheap hit that needs the whole shader (RT_CHEAP_HIT_GROUP): -(FULL_HIT_SCALE
// * t), exact as the scale is a power of two, and below -FULL_HIT_ASKED, which no cut-out answer reaches (2^40 * t).
const float FULL_HIT_ASKED = 1.8446744073709552e19; // 2^64
const float FULL_HIT_SCALE = 1.2089258196146292e24; // 2^80
// Set by path_pack_peel(), cleared by path_pack(): oct_next_dir holds the peel ray's SCENE_DEPTH, not a direction.
const uint PEEL_SCENE_DEPTH_FLAG = (1u << 7);
const uint PEEL_RAY_FLAG = (1u << 28);
const uint PEEL_FIRST_LAYER_FLAG = (1u << 29);
const uint PEEL_HAS_CONTINUATION_FLAG = (1u << 30);
const uint PEEL_DEPTH_BARRIER_HIT_FLAG = (1u << 31);

// Unpacked fp32 working copy of the payload.
struct PathState {
	vec3 radiance;
	vec3 throughput;
	uint packed_bounces_flags;
	uint rng_state;
	float hit_t;
	vec3 offset_normal;
	vec3 next_ray_dir;
	float bsdf_pdf; // See PathPayload::bsdf_pdf.
};

PathState path_unpack(PathPayload p) {
	PathState s;
	vec2 rg = unpackHalf2x16(p.packed_rt[0]);
	vec2 bR = unpackHalf2x16(p.packed_rt[1]);
	vec2 GB = unpackHalf2x16(p.packed_rt[2]);
	s.radiance = max(vec3(rg.x, rg.y, bR.x), vec3(0.0));
	s.throughput = max(vec3(bR.y, GB.x, GB.y), vec3(0.0));
	s.packed_bounces_flags = p.packed_bounces_flags;
	s.rng_state = p.rng_state;
	s.hit_t = p.hit_t;
	s.offset_normal = oct_to_vec3(unpackUnorm2x16(p.oct_offset_nrm) * 2.0 - 1.0);
	s.next_ray_dir = oct_to_vec3(unpackUnorm2x16(p.oct_next_dir) * 2.0 - 1.0);
	s.bsdf_pdf = p.bsdf_pdf;
	return s;
}

void path_pack(inout PathPayload p, PathState s) {
	const float FP16_MAX = 65504.0;
	vec3 r = clamp(s.radiance, vec3(0.0), vec3(FP16_MAX));
	vec3 t = clamp(s.throughput, vec3(0.0), vec3(FP16_MAX));
	p.packed_rt[0] = packHalf2x16(vec2(r.r, r.g));
	p.packed_rt[1] = packHalf2x16(vec2(r.b, t.r));
	p.packed_rt[2] = packHalf2x16(vec2(t.g, t.b));
	p.packed_bounces_flags = s.packed_bounces_flags & ~(PEEL_SCENE_DEPTH_FLAG | CONE_WIDTH_FLAG);
	p.rng_state = s.rng_state;
	p.hit_t = s.hit_t;
	p.oct_offset_nrm = packUnorm2x16(vec3_to_oct(s.offset_normal));
	p.oct_next_dir = packUnorm2x16(vec3_to_oct(s.next_ray_dir));
	p.bsdf_pdf = s.bsdf_pdf;
}

// Replaces the radiance path_pack() stored, with the same clamp and rounding, and keeps the throughput beside it.
void payload_set_radiance(inout PathPayload p, vec3 p_radiance) {
	vec3 r = clamp(p_radiance, vec3(0.0), vec3(65504.0));
	p.packed_rt[0] = packHalf2x16(vec2(r.r, r.g));
	p.packed_rt[1] = (p.packed_rt[1] & 0xffff0000u) | (packHalf2x16(vec2(r.b, 0.0)) & 0xffffu);
}

// Peel ray setup. p_scene_depth: NDC depth of the segment's opaque hit, 0.0 = far.
void path_pack_peel(inout PathPayload p, PathState s, float p_scene_depth) {
	path_pack(p, s);
	p.packed_bounces_flags |= PEEL_SCENE_DEPTH_FLAG;
	p.oct_next_dir = floatBitsToUint(p_scene_depth);
}

#ifdef RT_DEBUG_ENABLED
bool rt_peel_scene_depth_lost = false; // A peel hit read SCENE_DEPTH after its payload was repacked.
#endif

// The ray cone's width at the ray's origin (Akenine-Moller et al., "Texture Level of Detail
// Strategies for Real-Time Ray Tracing", Ray Tracing Gems 2019): raygen sets it after path_pack()
// on the path's own segments. Without it (peel, shadow and query rays) the width is taken as
// p_default, the eye's. Hits must read it before their first path_pack().
void payload_set_cone_width(inout PathPayload p, float p_width) {
	p.packed_bounces_flags |= CONE_WIDTH_FLAG;
	p.oct_next_dir = floatBitsToUint(max(p_width, 0.0));
}
float payload_cone_width(PathPayload p, float p_default) {
	return (p.packed_bounces_flags & CONE_WIDTH_FLAG) != 0u ? uintBitsToFloat(p.oct_next_dir) : p_default;
}

// SCENE_DEPTH of a peel ray, 0.0 (far, no proximity fade) otherwise. Hits must read it before their first path_pack().
float payload_peel_scene_depth(PathPayload p) {
	if ((p.packed_bounces_flags & PEEL_SCENE_DEPTH_FLAG) != 0u) {
		return uintBitsToFloat(p.oct_next_dir);
	}
#ifdef RT_DEBUG_ENABLED
	rt_peel_scene_depth_lost = rt_peel_scene_depth_lost || (p.packed_bounces_flags & PEEL_RAY_FLAG) != 0u;
#endif
	return 0.0;
}

// Bounce count helpers. Bits 0-3: total, must hold RT_MAX_BOUNCES_LIMIT; bits 4-6: diffuse, must hold MAX_DIFFUSE_BOUNCES.
// Bit 7: PEEL_SCENE_DEPTH_FLAG. Bit 8: LAST_BOUNCE_DIFFUSE_FLAG. Bits 9-13: DLSS-RR guide rays and replacement. Bit 14: CONE_WIDTH_FLAG.
uint get_total_bounces(uint packed) {
	return packed & 0xFu;
}
uint get_diffuse_bounces(uint packed) {
	return (packed >> 4u) & 0x7u;
}

// Set once the path has scattered through anything but a (near-)singular lobe.
const uint NON_SINGULAR_PATH_FLAG = (1u << 15);
// Hit output on non-peel rays: the continuation crossed a medium's surface (RT_MAT_FLAG_VOLUME), and
// bsdf_pdf holds the medium code the ray is in now (0: none) instead of a density. Raygen clears both.
const uint MEDIUM_CHANGE_FLAG = (1u << 17);
// Hit output on non-peel rays: the continuation enters a subsurface scattering medium (sample_subsurface_entry()).
// bsdf_pdf holds the extinction code of 1 / radius per channel (rt_medium_code()) and this pixel's
// rt_medium_image the colour (unorm8 rgb); raygen walks the medium (rt_sss_walk()) and clears both.
const uint SSS_ENTER_FLAG = (1u << 19);
// Raygen input: a subsurface probe ray (rt_sss_probe()). The hit reports hit_t, its interpolated normal
// (oct_offset_nrm) and TLAS entry (oct_next_dir) without shading; a miss sets hit_t to -1.
const uint SSS_PROBE_FLAG = (1u << 20);
// Probe output: the probe left through a back face.
const uint SSS_PROBE_BACK_FACE_FLAG = (1u << 21);
// Raygen input, with CAUSTIC_PHOTON_FLAG (never with SSS_PROBE_FLAG, so the bit is free on the way in): a probe that
// only asks where a medium's surface is (rt_water_sky_direct(), rt_medium_gap_start()). With RT_MEDIUM_PROBE_LIGHT a
// custom closest hit runs its material's IN_ANY_HIT branch for it, the light path the shader keeps for any-hit
// (coverage, transmission, IOR, the medium), not the whole surface: NVIDIA's ray tracing best practices, simplified
// shading where the result needs less than primary visibility.
const uint MEDIUM_PROBE_FLAG = SSS_PROBE_BACK_FACE_FLAG;
// Medium code bit: the rest is the TLAS geometry entry of the medium's surface, whose material holds the
// medium (scattering included). Codes without it carry the extinction inline (rt_medium_absorption()).
// Either way the code read as a float is a normal finite number, so the payload carries it unchanged.
const uint RT_MEDIUM_CODE_GEOMETRY = (1u << 30);
// Inline code bit: the medium also scatters (a shader's SCATTERING); the hit that entered it left the
// single-scatter albedo and phase anisotropy in this pixel's rt_medium_image (rt_medium_scatter_pack()).
const uint RT_MEDIUM_CODE_SCATTER = (1u << 28);

// Single-scatter albedo (8 bits a channel) and phase anisotropy g (8 bits) in one uint.
uint rt_medium_scatter_pack(vec3 p_albedo, float p_g) {
	return packUnorm4x8(vec4(clamp(p_albedo, vec3(0.0), vec3(1.0)), clamp(p_g, -0.99, 0.99) * 0.5 + 0.5));
}

vec4 rt_medium_scatter_unpack(uint p_packed) {
	vec4 v = unpackUnorm4x8(p_packed);
	return vec4(v.rgb, v.a * 2.0 - 1.0);
}

// Absorption coefficients (per metre) of medium code p_code (C++ rt_medium_code()): 9-bit log codes per channel.
vec3 rt_medium_absorption(uint p_code) {
	uvec3 c = uvec3(p_code, p_code >> 9u, p_code >> 18u) & 511u;
	vec3 sigma = exp2(-12.0 + 24.0 * (vec3(c) - 1.0) / 510.0);
	return mix(vec3(0.0), sigma, greaterThan(c, uvec3(0u)));
}

// Inline medium code (C++ rt_medium_code()) of absorption coefficients p_sigma per metre.
uint rt_medium_code(vec3 p_sigma) {
	uvec3 c = uvec3(clamp(floor((log2(max(p_sigma, vec3(1e-30))) + 12.0) / 24.0 * 510.0 + 1.5), 1.0, 511.0));
	c = mix(uvec3(0u), c, greaterThanEqual(p_sigma, vec3(0.000244140625)));
	return (1u << 29) | c.x | (c.y << 9u) | (c.z << 18u);
}

// Beer-Lambert transmittance through p_distance of medium p_code (1 outside any medium, code 0).
vec3 rt_medium_transmittance(uint p_code, float p_distance) {
	return p_code == 0u ? vec3(1.0) : exp(-rt_medium_absorption(p_code) * max(p_distance, 0.0));
}

// The share of a medium's scattering that its similar medium keeps (scene_raytracing_raygen.glsl rt_medium_similar()).
float rt_similar_scattering(float p_g) {
	float forward = max(p_g, 0.0);
	return 1.0 - forward * forward;
}

// The same for a light's shadow ray that leaves the medium: p_similar takes the extinction of the similar medium
// (SHADOW_SIMILAR_MEDIUM_FLAG), sigma_a + sigma_s (1 - g^2). p_scatter: rt_material_scatter().
vec3 rt_medium_shadow_transmittance(uint p_code, vec4 p_scatter, bool p_similar, float p_distance) {
	vec3 sigma_t = p_code == 0u ? vec3(0.0) : rt_medium_absorption(p_code);
	if (p_similar) {
		sigma_t *= vec3(1.0) - p_scatter.rgb * (1.0 - rt_similar_scattering(p_scatter.w));
	}
	return exp(-sigma_t * max(p_distance, 0.0));
}

#define SINGULAR_ROUGHNESS_MAX 0.05
bool is_singular_path(uint packed) {
	return (packed & NON_SINGULAR_PATH_FLAG) == 0u;
}
uint pack_bounces(uint total, uint diffuse) {
	return total | (diffuse << 4u);
}
uint inc_total_bounce(uint packed) {
	return packed + 1u;
}
uint inc_diffuse_bounce(uint packed) {
	return packed + 0x11u;
} // +1 to both total and diffuse

// Set when the most recent scatter sampled the diffuse lobe, cleared when it sampled a specular one.
const uint LAST_BOUNCE_DIFFUSE_FLAG = (1u << 8);

// DLSS-RR primary surface replacement. A guide ray walks mirrors deterministically for the RR guides
// and carries no radiance; on return, raw payload fields hold the result (see dlss_rr_guide_hit()).
const uint GUIDE_RAY_FLAG = (1u << 9);
const uint GUIDE_LAST_FLAG = (1u << 10); //!< Raygen input: the hit must report itself, not continue.
const uint GUIDE_RESULT_FLAG = (1u << 11); //!< Hit output: the payload holds a guide result.
const uint GUIDE_MIRROR_FLAG = (1u << 12); //!< Hit output: replaceable mirror, continue along next_ray_dir.
// Set by a replaceable primary mirror; the path's next singular hit writes the replacement and clears it.
// Still set after that bounce, raygen falls back to a guide ray walk.
const uint DLSS_RR_REPLACE_PENDING_FLAG = (1u << 13);
// Output of the camera ray's hit and of its first layer's, cleared by raygen: the surface is sharp, and raygen owes the
// pixel its specular motion (dlss_rr_hand_over_specular_motion()); the layer's guides took the pixel's motion over.
const uint DLSS_RR_SHARP_FLAG = (1u << 10);
const uint DLSS_RR_LAYER_MOTION_FLAG = (1u << 11);

// Sample 0 flag (bit 24) - only write DLSS RR outputs on first sample
const uint SAMPLE_ZERO_FLAG = (1u << 24);
uint set_sample_zero(uint packed) {
	return packed | SAMPLE_ZERO_FLAG;
}
bool is_sample_zero(uint packed) {
	return (packed & SAMPLE_ZERO_FLAG) != 0u;
}

// Shadow ray flag (bit 25) - indicates this ray is a shadow/occlusion test
// Shadow ray input (with SHADOW_RAY_FLAG only; on peel rays the bit is PEEL_FIRST_LAYER_FLAG): the sky's visibility
// ray (raytracing_sky_nee_inc.glsl), which stops where a bounce ray would: glass, water, back-lit leaves and blended
// surfaces block it (a bounce ray finds the sky past them from its own vertex there), only cut-out holes let it through.
const uint SKY_SHADOW_FLAG = (1u << 29);
const uint SHADOW_RAY_FLAG = (1u << 25);
// Shadow ray input (on peel rays the bit is PEEL_HAS_CONTINUATION_FLAG): the ray starts at a scattering event of the
// similar medium (scene_raytracing_raygen.glsl rt_medium_similar()), so a scattering medium it leaves dims it by
// sigma_a + sigma_s (1 - g^2), the similar medium's extinction, not by the medium's own. Input of a path's segment too
// (raygen clears it): the path is in the similar medium, so the surface it meets there is lit through it.
const uint SHADOW_SIMILAR_MEDIUM_FLAG = (1u << 30);
// Shadow ray output (on camera and guide rays the bit is GUIDE_LAST_FLAG): the ray filtered through a thin caster
// (RT_BLEND_CLASS_THIN), so its light is divided by RT_PARAM_THIN_SHADOW_SHARE (rt_thin_shadow_weight()).
const uint SHADOW_THIN_PASSED_FLAG = (1u << 10);

// oct_offset_nrm of a shadow ray that asks what stopped it, before its trace; the closest hit puts the TLAS geometry
// entry there (without invocation reordering, whose hit object tells the caller itself).
#define RT_SHADOW_HIT_NONE 0xFFFFFFFFu
// A light's shadow ray carries that share in hit_t (0: it does not filter through thin casters, or draws no share).
// Returns it once the ray has passed one, else 0.
float rt_thin_share_passed(PathState p_ps) {
	return (p_ps.packed_bounces_flags & SHADOW_THIN_PASSED_FLAG) != 0u ? p_ps.hit_t : 0.0;
}
// The input flags the shadow rays a shader traces start with (SHADOW_SIMILAR_MEDIUM_FLAG); set around a light sample.
uint rt_shadow_input_flags = 0u;
uint set_shadow_ray(uint packed) {
	return packed | SHADOW_RAY_FLAG;
}
bool is_shadow_ray(uint packed) {
	return (packed & SHADOW_RAY_FLAG) != 0u;
}

const uint PRIMARY_MISS_FLAG = (1u << 27);
uint set_primary_miss(uint packed) {
	return packed | PRIMARY_MISS_FLAG;
}
bool is_primary_miss(uint packed) {
	return (packed & PRIMARY_MISS_FLAG) != 0u;
}

// Peel traces store per-layer alpha in the spare byte (bits 16-23).
// A peel hit's alpha, reported after its last path_pack(). It rides in the payload's rng_state, marked with
// PEEL_SCENE_DEPTH_FLAG (an input flag that path_pack() clears): the flags have no byte to spare, and bits 16-23
// belong to flags a layer's continuation carries on (MEDIUM_CHANGE_FLAG, CAUSTIC_PHOTON_FLAG, SSS_ENTER_FLAG...).
// Raygen draws the next layer's random numbers from a stream of its own.
void payload_set_peel_alpha(inout PathPayload p, float p_alpha) {
	p.rng_state = floatBitsToUint(clamp(p_alpha, 0.0, 1.0));
	p.packed_bounces_flags |= PEEL_SCENE_DEPTH_FLAG;
}
float payload_peel_alpha(PathPayload p) {
	return (p.packed_bounces_flags & PEEL_SCENE_DEPTH_FLAG) != 0u ? uintBitsToFloat(p.rng_state) : 0.0;
}

const uint PATH_TERMINATED_FLAG = (1u << 26);
uint set_path_terminated(uint packed) {
	return packed | PATH_TERMINATED_FLAG;
}
uint clear_path_terminated(uint packed) {
	return packed & ~PATH_TERMINATED_FLAG;
}
bool is_path_terminated(uint packed) {
	return (packed & PATH_TERMINATED_FLAG) != 0u;
}

// Bounce hit groups (rendering/pathtracing/bounce_hit_groups): each hit group is built a second time with this
// constant true, and the raygen sends every ray that is not primary there (rt_sbt_ray_type()), so in those builds
// rt_ray_is_primary() is false at compile time and the driver drops every branch for the camera's hit. A ray with
// an any-hit or closest-hit stage in a bounce group is never primary; a closest hit there is never a shadow ray's
// either (shadow rays skip closest hits), so it is past at least one bounce (rt_hit_bounces()).
#if defined(RT_STAGE_CLOSEST_HIT) || defined(RT_STAGE_ANY_HIT) || defined(RT_STAGE_INTERSECTION)
layout(constant_id = 1) const bool RT_BOUNCE_HIT_GROUP = false;
#else
const bool RT_BOUNCE_HIT_GROUP = false;
#endif

// Cheap hit groups (rendering/pathtracing/cheap_camera_hits): a material that reads RAY_CHEAP_HIT is built once more with
// this constant true. The camera segment traces with those first (RT_SBT_RAY_TYPE_CHEAP); a hit the cheap build cannot
// shade (NEEDS_FULL_HIT) answers so in hit_t and is traced again with the material's own hit group. Only the camera
// segment's loop in the raygen asks for them, since only it takes that answer.
#ifdef RT_STAGE_CLOSEST_HIT
layout(constant_id = 2) const bool RT_CHEAP_HIT_GROUP = false;
#else
const bool RT_CHEAP_HIT_GROUP = false;
#endif

// Diffuse hit groups (rendering/pathtracing/diffuse_hit_groups): a material that reads RAY_IS_DIFFUSE gets its bounce
// group once more with this constant true too, and rays past a diffuse scatter go there (rt_sbt_ray_type()), so
// rt_hit_ray_is_diffuse() is true at compile time and what the material draws only for sharper rays leaves the shader.
#ifdef RT_STAGE_CLOSEST_HIT
layout(constant_id = 3) const bool RT_DIFFUSE_HIT_GROUP = false;
#else
const bool RT_DIFFUSE_HIT_GROUP = false;
#endif

// Two-step shading (raytracing_hit_surface_inc.glsl): what this closest hit does of the hit's work.
#define RT_HIT_STEP_WHOLE 0u
#define RT_HIT_STEP_MATERIAL 1u // the material alone; the surface goes into the payload
#define RT_HIT_STEP_LIGHT 2u // the lighting alone, from that surface
#if defined(RT_STAGE_CLOSEST_HIT) && !defined(RT_STAGE_SHADE) && defined(RT_SHARED_HIT_LIGHTING)
layout(constant_id = 4) const uint RT_HIT_STEP = RT_HIT_STEP_WHOLE;
#else
const uint RT_HIT_STEP = RT_HIT_STEP_WHOLE;
#endif

// RAY_* shader built-ins. Shadow rays start from zeroed bounce state, so every query but RAY_IS_SHADOW excludes them.
// Peel rays report the segment they peel: transparent layers seen by the camera are primary.
bool rt_ray_is_primary(uint packed) {
	return !RT_BOUNCE_HIT_GROUP && !is_shadow_ray(packed) && get_total_bounces(packed) == 0u;
}

// The hit SBT holds four records a hit group slot (SceneShaderRaytracing::RT_SBT_RAY_TYPES): traceRayEXT's
// sbtRecordOffset. Rays that are not primary take the bounce hit groups when the setting is on,
// past a diffuse scatter the diffuse ones (the bounce group again where a material has none).
// The records' stride is four as well: geometry g of a BLAS takes the g-th slot after its instance's. The first
// RT_SBT_DEFAULT_RECORDS are all the default material's hit group (slot 0).
#ifdef RT_SHARED_HIT_LIGHTING
#define RT_SBT_STRIDE 8u
#define RT_SBT_RAY_TYPE_STEP 4u // plus a ray type: that hit group, ended with the material (RT_HIT_STEP_MATERIAL)
#else
#define RT_SBT_STRIDE 4u
#endif
#define RT_SBT_DEFAULT_RECORDS 256u
#define RT_SBT_RAY_TYPE_BOUNCE 1u
#define RT_SBT_RAY_TYPE_CHEAP 2u // the camera segment's first try; the camera's own hit group where a material has no cheap one
#define RT_SBT_RAY_TYPE_DIFFUSE 3u
#define rt_sbt_ray_type(m_packed) ((rt_material_feature(RT_MATERIAL_FEATURE_BOUNCE_HIT_GROUPS) && !rt_ray_is_primary(m_packed)) ? (rt_material_feature(RT_MATERIAL_FEATURE_DIFFUSE_HIT_GROUPS) && rt_ray_is_diffuse(m_packed) ? RT_SBT_RAY_TYPE_DIFFUSE : RT_SBT_RAY_TYPE_BOUNCE) : 0u)
bool rt_ray_is_diffuse(uint packed) {
	return (packed & LAST_BOUNCE_DIFFUSE_FLAG) != 0u;
}
// The ray that made this hit (its payload's flags), for the material: never for a ray the hit sends on.
bool rt_hit_ray_is_diffuse(uint packed) {
	return RT_DIFFUSE_HIT_GROUP || rt_ray_is_diffuse(packed);
}
bool rt_ray_is_specular(uint packed) {
	return get_total_bounces(packed) > 0u && !rt_ray_is_diffuse(packed);
}
bool rt_ray_is_singular(uint packed) {
	return !is_shadow_ray(packed) && is_singular_path(packed);
}

// Bounce limits
#define MAX_DIFFUSE_BOUNCES 2u
#define MAX_DENOISER_SPECULAR_HIT_THRESHOLD 0.25

// DLSS-RR primary surface replacement only follows mirrors up to this roughness; rougher ones keep
// their own guides plus a spec MV.
#define DLSS_RR_REPLACEMENT_ROUGHNESS_MAX 0.01

// ============================================================================
// CONSTANTS
// ============================================================================
const uint OFFSET_NONE = 0xFFFFFFFFu;
const uint FLAG_COMPRESSED = 1u;
const uint FLAG_PROCEDURAL = 2u;
// Set when the BLAS uses a per-frame-deformed vertex buffer.
const uint FLAG_DEFORMED = 4u;
// Positions and TBN come from the vertex capture pass.
const uint FLAG_CAPTURED = 8u;
// UVs in the attribute buffer are unorm16, independent of FLAG_COMPRESSED.
const uint FLAG_COMPRESSED_UV = 16u;
// A triangle hit reported as front facing is a raster back face.
const uint FLAG_FACING_INVERTED = 32u;
// Back faces flip the normal, like raster DO_SIDE_CHECK.
const uint FLAG_SIDE_CHECK = 64u;
// SELF_SHADOWING receiver: its shadow rays keep RT_PARAM_SELF_SHADOW_MASK.
const uint FLAG_SELF_SHADOWING = 128u;
// Captured geometry that also keeps its vertex() inputs (the rest pose) at GeometryData::rest_byte_offset.
const uint FLAG_REST = 256u;
// A merged MultiMesh whose instance records start with the 3x4 transform baked into its BLAS (fetch_instance_transform()).
const uint FLAG_INSTANCE_XFORM = 512u;
// A cage tet entry shared by a MultiMesh's records: the record comes from the cage record table (rt_cage_records),
// and with no record address of its own (shared across MultiMeshes) the record buffer too.
const uint FLAG_CAGE_RECORD = 1024u;
// A merged MultiMesh of N copies of a V-vertex source whose attribute buffer is the source's (rt_attribute_vertex()).
const uint FLAG_SHARED_ATTRIBUTES = 2048u;
// A grass rest variant entry shared by every rested copy of it: the cage record table names the row's tile slot (rest
// tile table, rt_rest_tiles), which gives the copy (its live list from the slot's first record), the copy's instance
// data and its RT_REST_TRANSFORM.
const uint FLAG_REST_VARIANT = 4096u;
const uint FLAG_STREAMED_HIERARCHY = 8192u; // RT_GEOM_FLAG_STREAMED_HIERARCHY.
// A mesh part under MultiMesh records: instance_data_address is its RTAssemblyRecords (assembly_records()).
const uint FLAG_ASSEMBLY = 16384u;
// A dice mesh (raytracing_dice.glsl): its triangles are pieces of base triangles, triangle i of the one at i in the
// uints at prev_vertex_address. Base triangle t's corners are vertices 3t, 3t + 1 and 3t + 2.
const uint FLAG_DICED = 65536u; // RT_GEOM_FLAG_DICED.
// A rested grass tile's patch, every live blade in one BLAS (raytracing_rest_patch_inc.glsl): instance_data_layout is the
// tile's slot, instance_data_primitive_divisor the triangles of a blade, rest_byte_offset how many entries before this
// one the tile's first variant entry is. The other fields describe the patch's own triangles, for ray queries.
const uint FLAG_REST_PATCH = 32768u;
// The records are the parts of one mesh instance (RT_GEOM_FLAG_SINGLE_OWNER).
const uint FLAG_SINGLE_OWNER = 131072u;

// ============================================================================
// RANDOM NUMBER GENERATION - PCG (Permuted Congruential Generator)
// ============================================================================

// PCG random number generator - improved XSH-RR variant with better avalanche
uint pcg_hash(uint seed) {
	uint state = seed * 747796405u + 2891336453u;
	uint word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
	return (word >> 22u) ^ word;
}

// Initialize RNG state with improved mixing to eliminate patterns
uint init_rng(uvec2 pixel, uint frame, uint sample_idx) {
	// Use Wang hash for better mixing - eliminates linear patterns
	uint seed = pixel.x + pixel.y * 65536u + frame * 1000000u + sample_idx * 100000000u;
	return pcg_hash(seed);
}

// Random float in [0, 1)
float rand(inout uint state) {
	state = pcg_hash(state);
	// Keep 24 bits, float(state) would round the top values up to exactly 1.0.
	return float(state >> 8u) * (1.0 / 16777216.0);
}

// Random vec2 in [0, 1)
vec2 rand2(inout uint state) {
	return vec2(rand(state), rand(state));
}

// ============================================================================
// RAY ORIGIN OFFSET (prevents self-intersection)
// Wachter-Binder method: offsets in integer float representation so the
// displacement scales naturally with position magnitude.
// ============================================================================
float _offset_component(float p, float n_comp, int of_comp) {
	const float origin = 1.0 / 32.0;
	const float float_scale = 1.0 / 65536.0;
	int shifted = floatBitsToInt(p) + ((p >= 0.0) ? of_comp : -of_comp);
	float p_i = intBitsToFloat(shifted);
	return (abs(p) < origin) ? (p + float_scale * n_comp) : p_i;
}

// t is the length of the ray that found p. A position's error follows the magnitudes that
// went into it, not each component's own: on a floor at y near 0 with x and z kilometres out,
// y moved 1/65536 m while the hit itself is off by ULPs of x and z, and shadow and bounce rays
// started under the floor. So each component also moves at least a few ULPs of the largest
// coordinate and 1/65536 of the ray's length along n, whichever is more.
vec3 offset_ray_origin(vec3 p, vec3 n, float t) {
	const float int_scale = 256.0;
	const float floor_scale = 1.0 / 65536.0;
	ivec3 of = ivec3(int_scale * n);
	vec3 p_wb = vec3(
			_offset_component(p.x, n.x, of.x),
			_offset_component(p.y, n.y, of.y),
			_offset_component(p.z, n.z, of.z));
	float scale = max(max(max(abs(p.x), abs(p.y)), abs(p.z)) * (1.0 / 32.0), t);
	vec3 floor_offset = n * (floor_scale * scale);
	return mix(p_wb, p + floor_offset, greaterThan(abs(floor_offset), abs(p_wb - p)));
}

vec3 offset_ray_origin(vec3 p, vec3 n) {
	return offset_ray_origin(p, n, 0.0);
}
