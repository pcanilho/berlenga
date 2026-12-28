// The radiance cache before the hit program (rendering/pathtracing/radiance_cache_before_hit). With shader execution
// reordering the ray generation shader holds the hit before any hit program runs (hitObjectTraceRayEXT). A bounce the
// cache ends needs only the cell's light, so it is read here: no reorder, no hit program, whose code (a whole copy of
// the lighting in every material's hit group) the shader cores would have to fetch for nothing. NVIDIA names both
// halves: end what can end before the reorder ("Shader Execution Reordering" whitepaper, early termination) and keep the
// instruction cache small ("Improving GPU Performance by Reducing Instruction Cache Misses", 2024).
//
// Key, tests and result are the closest hit's (rt_rc_end_before_material()), so the picture is the same. Whatever this
// cannot tell cheaply goes on to the hit program, which looks up again: swept spheres and procedural hits, ORCA, indirect
// reuse.
//
// Requires: raytracing_hit_inc.glsl, raytracing_emissive_inc.glsl, geometries[], payload, the radiance cache.

// The hit in plain words, set by RT_HIT_OBJECT_LOAD. A grass patch's hit is turned into its blade's (below).
uint rt_ho_entry = 0u;
uint rt_ho_primitive = 0u;
int rt_ho_instance = 0;
uint rt_ho_kind = 0u;
vec2 rt_ho_bary = vec2(0.0);
mat4x3 rt_ho_object_to_world = mat4x3(1.0);
mat4x3 rt_ho_world_to_object = mat4x3(1.0);

#undef RT_HIT_GEOMETRY_IDX
#undef RT_OBJECT_TO_WORLD
#undef RT_WORLD_TO_OBJECT
#undef RT_INSTANCE_ID
#define RT_HIT_GEOMETRY_IDX rt_ho_entry
#define RT_OBJECT_TO_WORLD rt_ho_object_to_world
#define RT_WORLD_TO_OBJECT rt_ho_world_to_object
#define RT_INSTANCE_ID rt_ho_instance
#undef RT_REST_HIT_PRIMITIVE
#undef RT_REST_PRIMITIVE_TYPE
#undef RT_REST_SET_ENTRY
#define RT_REST_HIT_PRIMITIVE rt_ho_primitive
#define RT_REST_PRIMITIVE_TYPE uint
#define RT_REST_SET_ENTRY(m_entry) (rt_ho_entry = (m_entry))
#include "raytracing_emissive_inc.glsl"
#include "raytracing_rest_patch_inc.glsl"

#ifdef USE_SER
#if defined(RT_CLUSTERS) && defined(RT_SER_NV) // GLSL has no such call for an EXT hit object.
#define RT_HIT_OBJECT_PRIMITIVE(m_hit) uint(hitObjectGetPrimitiveIndexEXT(m_hit) + max(hitObjectGetClusterIdNV(m_hit), 0))
#else
#define RT_HIT_OBJECT_PRIMITIVE(m_hit) uint(hitObjectGetPrimitiveIndexEXT(m_hit))
#endif
layout(location = 1) hitObjectAttributeEXT vec2 rt_ho_attribs;
// Hit objects cannot be handed to a function.
#define RT_HIT_OBJECT_LOAD(m_hit)                                                                              \
	{                                                                                                          \
		rt_ho_kind = hitObjectGetHitKindEXT(m_hit);                                                            \
		rt_ho_entry = uint(hitObjectGetInstanceCustomIndexEXT(m_hit) + hitObjectGetGeometryIndexEXT(m_hit)); \
		rt_ho_primitive = RT_HIT_OBJECT_PRIMITIVE(m_hit);                                                      \
		rt_ho_instance = int(hitObjectGetInstanceIdEXT(m_hit));                                                \
		rt_ho_object_to_world = hitObjectGetObjectToWorldEXT(m_hit);                                           \
		if (rt_ho_kind == gl_HitKindFrontFacingTriangleEXT || rt_ho_kind == gl_HitKindBackFacingTriangleEXT) { \
			/* A procedural hit's attributes are of another size. */                                           \
			hitObjectGetAttributesEXT(m_hit, 1);                                                               \
			rt_ho_bary = rt_ho_attribs;                                                                        \
		}                                                                                                      \
	}
#endif

// Whether the bounce about to be met could end in the cache at all: what is known before the hit is looked at.
bool rt_rc_may_end_before_hit(uint p_flags) {
#if defined(RT_CLUSTERS) && defined(USE_SER) && !defined(RT_SER_NV)
	return false; // A cluster hit's triangle cannot be told from an EXT hit object.
#endif
	return rt_material_feature(RT_MATERIAL_FEATURE_CACHE_BEFORE_HIT) && rt_rc_enabled() && get_total_bounces(p_flags) > 0u &&
			(rt_rc_every_bounce() || get_total_bounces(p_flags) == 1u) && rt_orca_phase() == 0u && (RT_FLAGS & RT_FLAG_INDIRECT_REUSE_ENABLED) == 0u &&
			(p_flags & (PEEL_RAY_FLAG | CAUSTIC_PHOTON_FLAG | GUIDE_RAY_FLAG | SSS_PROBE_FLAG | RT_IR_DIFFUSE_FLAG)) == 0u && !is_singular_path(p_flags) &&
			get_rt_param(RT_PARAM_RADIANCE_CACHE_BEFORE_MATERIAL) > 0.5 &&
			(!rt_rc_is_training_pixel(RT_LAUNCH_ID.xy) || (rt_rc_every_bounce() && rt_rc_training_ends(p_flags)));
}

// Ends the path at the loaded hit when its cell has light; the payload is then what the closest hit would have left.
bool rt_rc_end_before_hit(vec3 p_origin, vec3 p_dir, float p_t) {
	const uint flags = payload.packed_bounces_flags;
	if ((rt_ho_kind != gl_HitKindFrontFacingTriangleEXT && rt_ho_kind != gl_HitKindBackFacingTriangleEXT)) {
		return false;
	}
	const vec3 pos = p_origin + p_dir * p_t;
	const float reach = rt_rc_every_bounce() ? max(p_t, payload_cone_width(payload, rt_cone_eye_width()) + rt_cone_spread_angle() * p_t) : p_t;
	const float cell = rt_rc_cell_size_for(pos, reach);
	if (reach < 0.5 * cell || rt_caustics_bar_cache(pos, flags)) {
		return false;
	}
	rt_rest_patch_resolve();
	GeometryData geom = geometries[rt_ho_entry];
	const bool fog = (RT_FLAGS & RT_FLAG_FOG_ENABLED) != 0u;
	if ((geom.flags & FLAG_PROCEDURAL) != 0u || (fog && (rt_entry_material_flags(rt_ho_entry) & RT_MAT_FLAG_FOG_DISABLED) != 0u) ||
			(!(payload.bsdf_pdf > 0.0) && rt_emissive_entry_of(rt_ho_entry) != 0u)) {
		return false;
	}

	// The normal the cell is keyed on, as compute_hit_data().
	rt_resolve_streamed(geom, rt_ho_primitive);
	uint i0, i1, i2;
	get_triangle_indices_ex(geom, rt_ho_primitive, i0, i1, i2);
	TBNResult t0, t1, t2;
	fetch_tbn_vertices(geom, i0, i1, i2, t0, t1, t2);
	const vec3 object_normal = normalize((1.0 - rt_ho_bary.x - rt_ho_bary.y) * t0.normal + rt_ho_bary.x * t1.normal + rt_ho_bary.y * t2.normal);
	const mat3 rotation = mat3(rt_ho_object_to_world);
	vec3 normal = normalize(mat3(normalize(rotation[0]), normalize(rotation[1]), normalize(rotation[2])) * object_normal);
	normal = rt_side_checked_normal(geom, normal, (rt_ho_kind == gl_HitKindFrontFacingTriangleEXT) != ((geom.flags & FLAG_FACING_INVERTED) != 0u));

	uint base;
	bool shiny;
	const vec4 light = rt_rc_lookup(pos, normal, cell, base, shiny);
	if (light.w <= 0.0 || shiny) {
		return false;
	}
	rt_count_primary_coverage(rt_ho_entry, rt_ho_primitive);

	vec3 radiance = vec3(0.0);
	vec3 throughput = vec3(0.0);
	rt_rc_end_unpack(radiance, throughput);
	if (fog) {
		const vec4 segment = rt_env_fog_at(pos);
		radiance += throughput * segment.rgb;
		throughput *= segment.a;
	}
	rt_rc_end_pack(radiance, throughput, light.rgb, p_t, flags);
	return true;
}
