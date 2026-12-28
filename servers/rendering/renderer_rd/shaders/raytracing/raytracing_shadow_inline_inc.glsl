// Inline shadow rays: VK_KHR_ray_query visibility with the shadow-ray any-hit's exact decisions.
//
// A shadow ray only asks whether, and how much, light gets through, so it needs no closest-hit shader, no
// payload and no shader binding table lookup. Traced inline, the traversal loop runs in the calling shader:
// no any-hit shader is launched per candidate, nothing is written to or read back from a payload, and the
// caller's live state does not have to be saved around a nested traceRayEXT (NVIDIA, "Best Practices for
// Using NVIDIA RTX Ray Tracing", 2022/2023: minimise live state across trace calls and any-hit work;
// AMD RDNA Performance Guide: terminate opaque shadow rays at the first hit; Arm, Vulkanised 2026 "Mobile
// Ray Tracing Demystified": ray queries for low-material-count work such as shadows and AO). See
// docs/ideas/inline-shadow-rays.md.
//
// Every candidate is decided exactly as hit group 0's any-hit in scene_raytracing_raygen.glsl decides it for
// a shadow ray (StandardMaterial3D alpha, its UV1 transform and triplanar mapping, point filtering, the
// instance fade, transparent coverage, transmission and back lighting, a medium's absorption), at the base
// texture level the any-hit reads. Keep the two in step. A candidate of any other hit group (a custom shader's own:
// its fragment() decides alpha, scissor threshold, TRANSMISSION or BACKLIGHT) is handed to that hit group's shadow
// callable (RT_INLINE_SHADOW_CALLABLES, scene_raytracing_raygen.glsl #[callable]), which runs the hit group's own
// any-hit code on it, so plants and other custom casters stay inline. A candidate only a pipeline shader can answer
// (a procedural primitive's intersection shader; a swept sphere in a custom hit group; any custom hit group when the
// pipeline has no callables) stops the query and returns false: the caller then traces the ray through the pipeline,
// so the image never changes, only the cost.
//
// Requires GL_EXT_ray_query, raytracing_hit_inc.glsl, raytracing_entry_material_inc.glsl and
// raytracing_material_eval_inc.glsl; the includer declares tlas, geometries[] and materials[].

#ifdef RT_INLINE_SHADOW_CALLABLES
layout(location = 1) callableDataEXT RTShadowCallData rt_shadow_call;
#endif

#ifndef RT_SHADOW_QUERY_TRANSMISSION
#define RT_SHADOW_QUERY_TRANSMISSION rt_material_feature(RT_MATERIAL_FEATURE_TRANSMISSION)
#define RT_SHADOW_QUERY_BACK_LIGHTING rt_material_feature(RT_MATERIAL_FEATURE_BACK_LIGHTING)
#define RT_SHADOW_QUERY_REFRACTION rt_material_feature(RT_MATERIAL_FEATURE_REFRACTION)
#endif

// The light let through so far, rounded as the traced shadow ray's payload holds it between any-hits.
vec3 rt_inline_shadow_payload_round(vec3 p_transmittance) {
	return rt_shadow_payload_round(p_transmittance);
}

#if defined(RT_INLINE_SHADOW_CALLABLES) && defined(RT_SHADOW_CALL_BATCH)
// The gathered candidates (rt_shadow_call.candidates[0, p_count)) decided by their hit groups' shadow callables: one
// call per hit group, for all of its candidates (a mask, no reordering). True when one blocks the ray; p_transmittance
// is the light the rest let through. Transmittance multiplies, so the order does not matter.
bool rt_inline_shadow_call_batch(uint p_count, uint p_thin_share_code, inout vec3 p_transmittance) {
	uint pending = (1u << p_count) - 1u;
	while (pending != 0u) {
		const uint sbt_record = rt_shadow_call.candidates[findLSB(pending)].sbt_record;
		uint mask = 0u;
		for (uint i = 0u; i < p_count; i++) {
			if ((pending & (1u << i)) != 0u && rt_shadow_call.candidates[i].sbt_record == sbt_record) {
				mask |= 1u << i;
			}
		}
		pending &= ~mask;
		rt_shadow_call.mask = mask;
		rt_shadow_call.throughput = p_transmittance;
		rt_shadow_call.flags = p_thin_share_code << RT_SHADOW_CALL_SHARE_SHIFT;
		executeCallableEXT(sbt_record, 1);
		p_transmittance = rt_shadow_call.throughput;
		if (rt_shadow_call.flags == RT_SHADOW_CALL_ACCEPT) {
			return true;
		}
	}
	return false;
}
#endif

// What a ray query found.
struct RTShadowQuery {
	vec3 transmittance; // The coloured light that reaches the end of the ray, 0 where something stops it.
	bool thin_passed; // It went through a thin caster.
	uint entry; // What stopped it, RT_SHADOW_HIT_NONE when nothing did,
	uint primitive; // its triangle
	float hit_t; // and its distance.
};

// One shadow ray as a query with p_ray_flags. False when a candidate needs a pipeline shader: r_query is then undefined
// and the caller traces the ray. p_thin_share_code: rt_thin_shadow_share_code(), 0 for a ray that stops at thin casters.
// p_to_sky: the sky's visibility ray, which passes nothing a bounce ray would stop at (SKY_SHADOW_FLAG in the any-hit).
bool rt_inline_shadow_query(vec3 p_origin, vec3 p_direction, float p_t_min, float p_t_max, uint p_mask, uint p_ray_flags, uint p_thin_share_code, bool p_to_sky, out RTShadowQuery r_query) {
	vec3 transmittance = vec3(1.0);
	const uint thin_share_code = p_thin_share_code;
	const float thin_share = rt_thin_shadow_share_decode(thin_share_code);
	bool thin_passed = false; // A thin caster was filtered through (one that stops the ray ends it dark anyway).
	bool needs_pipeline = false;
	const bool shadow_transmission = RT_SHADOW_QUERY_TRANSMISSION;
	const bool shadow_back_lighting = RT_SHADOW_QUERY_BACK_LIGHTING;

	// The texture state the caller's own hit set up (ray cone level, gradients): material_uv_sample() below
	// overwrites it for the candidates' base-level reads, so it is put back afterwards.
	const bool saved_tex_grad = rt_tex_grad;
	const vec2 saved_tex_dx = rt_tex_dx;
	const vec2 saved_tex_dy = rt_tex_dy;
	const float saved_tex_lod = rt_tex_lod;
	const bool saved_tex_aniso = rt_tex_aniso;

	// p_ray_flags are the traced shadow ray's: geometry that lets no light through ends the query in traversal under
	// opaque shadow traversal (RT_SHADOW_OPACITY_RAY_FLAGS); every other candidate comes back here. Without it all do,
	// and an opaque one ends the query on its first return (TerminateOnFirstHit).
	rayQueryEXT rq;
	rayQueryInitializeEXT(rq, tlas, p_ray_flags, p_mask, p_origin, p_t_min, p_direction, p_t_max);
#if defined(RT_INLINE_SHADOW_CALLABLES) && defined(RT_SHADOW_CALL_BATCH)
	uint gathered = 0u; // Custom hit group candidates waiting in rt_shadow_call.candidates.
	rt_shadow_call.ray_origin = p_origin;
	rt_shadow_call.ray_direction = p_direction;
	rt_shadow_call.ray_flags = rt_shadow_input_flags;
#endif

	while (rayQueryProceedEXT(rq)) {
		if (!RT_RQ_IS_TRIANGLE(rq)) {
			needs_pipeline = true; // A procedural primitive: only its intersection shader knows where it is.
			break;
		}
		const uint geometry_idx = RT_RQ_GEOMETRY_IDX(rq, false);
		const uint entry_flags = rt_entry_material_flags(geometry_idx);
		const bool transparent = (entry_flags & RT_MAT_FLAG_TRANSPARENT) != 0u;
		const bool alpha_scissor = (entry_flags & RT_MAT_FLAG_ALPHA_SCISSOR) != 0u;
		const bool transmissive_shadow = !p_to_sky && !transparent && !alpha_scissor &&
				(((entry_flags & RT_MAT_FLAG_TRANSMISSIVE) != 0u && shadow_transmission) || ((entry_flags & RT_MAT_FLAG_BACKLIT) != 0u && shadow_back_lighting) ||
						((entry_flags & RT_MAT_FLAG_CUSTOM_TRANSMITTANCE) != 0u && (shadow_transmission || shadow_back_lighting)));
		if (!transparent && !alpha_scissor && !transmissive_shadow) {
			rayQueryConfirmIntersectionEXT(rq); // Ordinary opaque caster: the any-hit accepts it at once.
			continue;
		}
		thin_passed = thin_passed || rt_is_thin_caster(entry_flags);
		// The hit record a traced ray would take.
		const uint sbt_record = rayQueryGetIntersectionInstanceShaderBindingTableRecordOffsetEXT(rq, false) + RT_SBT_STRIDE * uint(rayQueryGetIntersectionGeometryIndexEXT(rq, false));
		// A custom shader whose cut-out is the albedo's (render_mode rt_opacity_albedo) and that nothing else lets
		// light through: hit group 0's alpha test below, against its own threshold, instead of its callable.
		float scissor_threshold = 0.5;
		bool albedo_opacity = false;
		if (sbt_record >= RT_SBT_DEFAULT_RECORDS && alpha_scissor && !transparent) {
			const uint shadow_opacity = materials[geometries[geometry_idx].material_index & RT_MATERIAL_INDEX_MASK].shadow_opacity;
			albedo_opacity = (shadow_opacity & RT_MAT_SHADOW_OPACITY_ALBEDO) != 0u;
			scissor_threshold = albedo_opacity ? unpackHalf2x16(shadow_opacity).x : 0.5;
		}
		// No custom shader in the scene has anything to say to a shadow ray (_shadow_fallback_unused()): neither its callable
		// nor the traced ray is compiled in. What still comes here is an instance that fades in or out, whose cover is the
		// fade's alone.
		const bool own_shader = sbt_record >= RT_SBT_DEFAULT_RECORDS && !albedo_opacity;
		const bool fade_only = RT_SCENE_ELIDES(RT_FLAG_SCENE_NO_SHADOW_FALLBACK) && own_shader;
		if (fade_only && !transparent) {
			rayQueryConfirmIntersectionEXT(rq); // First traced this frame: solid until the next, which traces its shadows.
			continue;
		}
		if (!RT_SCENE_ELIDES(RT_FLAG_SCENE_NO_SHADOW_FALLBACK) && p_to_sky && own_shader) {
			needs_pipeline = true; // The callables answer for light, not for the sky.
			break;
		}
		if (!RT_SCENE_ELIDES(RT_FLAG_SCENE_NO_SHADOW_FALLBACK) && own_shader) {
			// A custom shader's hit group: its any-hit runs the shader's fragment().
#ifdef RT_INLINE_SHADOW_CALLABLES
#ifdef RT_LSS
			if (rayQueryIsLSSHitNV(rq, false)) {
				needs_pipeline = true; // The callable has no swept sphere state (rt_lss_resolve()).
				break;
			}
#endif
#ifdef RT_SHADOW_CALL_BATCH
			// Gathered: decided after the traversal, by one call per hit group. A full batch is decided now, to make
			// room (exact, and needs no pipeline fallback, which shadow_fallback_elision may have left out).
			if (gathered == RT_SHADOW_CALL_BATCH_MAX) {
				rt_shadow_call.ray_flags |= thin_passed ? SHADOW_THIN_PASSED_FLAG : 0u;
				const bool blocked = rt_inline_shadow_call_batch(gathered, thin_share_code, transmittance);
				gathered = 0u;
				if (blocked) {
					rayQueryConfirmIntersectionEXT(rq); // Any committed hit ends a shadow ray dark.
					continue;
				}
			}
			rt_shadow_call.candidates[gathered].object_to_world = rayQueryGetIntersectionObjectToWorldEXT(rq, false);
			rt_shadow_call.candidates[gathered].hit_t = rayQueryGetIntersectionTEXT(rq, false);
			rt_shadow_call.candidates[gathered].geometry_idx = geometry_idx;
			rt_shadow_call.candidates[gathered].primitive = uint(RT_RQ_PRIMITIVE(rq, false));
			rt_shadow_call.candidates[gathered].flags = rayQueryGetIntersectionFrontFaceEXT(rq, false) ? RT_SHADOW_CALL_FRONT_FACING : 0u;
			rt_shadow_call.candidates[gathered].bary = RT_RQ_BARYCENTRICS(rq, false);
			rt_shadow_call.candidates[gathered].instance_id = rayQueryGetIntersectionInstanceIdEXT(rq, false);
			rt_shadow_call.candidates[gathered].sbt_record = sbt_record;
			gathered++;
			continue;
#else
			// Its own any-hit code, through the callable record beside its hit record (the same index).
			rt_shadow_call.object_to_world = rayQueryGetIntersectionObjectToWorldEXT(rq, false);
#ifndef RT_SHADOW_CALL_COMPACT
			rt_shadow_call.world_to_object = rayQueryGetIntersectionWorldToObjectEXT(rq, false);
#endif
			rt_shadow_call.ray_origin = p_origin;
			rt_shadow_call.hit_t = rayQueryGetIntersectionTEXT(rq, false);
			rt_shadow_call.ray_direction = p_direction;
			rt_shadow_call.geometry_idx = geometry_idx;
			rt_shadow_call.throughput = transmittance;
			rt_shadow_call.primitive = uint(RT_RQ_PRIMITIVE(rq, false));
			rt_shadow_call.bary = RT_RQ_BARYCENTRICS(rq, false);
			rt_shadow_call.instance_id = rayQueryGetIntersectionInstanceIdEXT(rq, false);
			rt_shadow_call.flags = (rayQueryGetIntersectionFrontFaceEXT(rq, false) ? RT_SHADOW_CALL_FRONT_FACING : 0u) |
					((rt_shadow_input_flags & SHADOW_SIMILAR_MEDIUM_FLAG) != 0u ? RT_SHADOW_CALL_SIMILAR_MEDIUM : 0u) |
					(thin_passed ? RT_SHADOW_CALL_THIN_PASSED : 0u) | (thin_share_code << RT_SHADOW_CALL_SHARE_SHIFT);
#ifdef RT_SHADOW_CALL_COMPACT
			executeCallableEXT(sbt_record, 1);
			transmittance = rt_shadow_call.throughput;
			if (rt_shadow_call.flags == RT_SHADOW_CALL_ACCEPT) {
#else
			rt_shadow_call.result = RT_SHADOW_CALL_ACCEPT;
			executeCallableEXT(sbt_record, 1);
			transmittance = rt_shadow_call.throughput;
			if (rt_shadow_call.result == RT_SHADOW_CALL_ACCEPT) {
#endif
				rayQueryConfirmIntersectionEXT(rq);
			}
			continue;
#endif // RT_SHADOW_CALL_BATCH
#else
			needs_pipeline = true;
			break;
#endif
		}

		// Hit group 0 (and an rt_opacity_albedo custom shader): StandardMaterial3D alpha, as the any-hit evaluates it.
		GeometryData geom = geometries[geometry_idx];
		rt_resolve_streamed(geom, RT_RQ_PRIMITIVE(rq, false));
		const MaterialData mat = rt_entry_material(geometry_idx);
		const vec2 candidate_bary = RT_RQ_BARYCENTRICS(rq, false);
		const vec3 bary = vec3(1.0 - candidate_bary.x - candidate_bary.y, candidate_bary.x, candidate_bary.y);
		const float hit_t = rayQueryGetIntersectionTEXT(rq, false);
		uint i0, i1, i2;
		get_triangle_indices_ex(geom, RT_RQ_PRIMITIVE(rq, false), i0, i1, i2);

		const vec3 world_pos = p_origin + p_direction * hit_t;
		vec3 world_normal = vec3(0.0, 1.0, 0.0);
		if ((mat.flags & RT_MAT_FLAG_TRIPLANAR) != 0u) {
			// Only triplanar needs a normal.
			TBNResult tbn = fetch_tbn(geom, i0, i1, i2, bary);
			world_normal = normalize(mat3(rayQueryGetIntersectionObjectToWorldEXT(rq, false)) * tbn.normal);
		}
		const MaterialUV muv = material_uv_channel_from_world_base_lod(material_uv1_channel(mat), fetch_uv(geom, i0, i1, i2, bary),
				world_pos, world_normal, rayQueryGetIntersectionWorldToObjectEXT(rq, false));
		const vec4 albedo_tex = material_uv_sample(mat.albedo_texture, muv, mat.flags);
		float hit_alpha = albedo_tex.a * mat.albedo_color.a;
		vec3 hit_tint = clamp(albedo_tex.rgb * mat.albedo_color.rgb, vec3(0.0), vec3(1.0));

		if (transmissive_shadow) {
			// Glass and back-lit cloth or leaves: the light they let through, tinted.
			transmittance *= rt_material_shadow_transmittance(mat, hit_tint, hit_alpha, material_layer_textures(mat, muv), shadow_transmission, shadow_back_lighting);
			const bool front_face = rayQueryGetIntersectionFrontFaceEXT(rq, false) != ((geom.flags & FLAG_FACING_INVERTED) != 0u);
			if ((mat.flags & RT_MAT_FLAG_VOLUME) != 0u && RT_SHADOW_QUERY_REFRACTION && !front_face) {
				// Leaving a medium: absorbed all the way from the shaded point (Beer-Lambert).
				transmittance *= rt_medium_shadow_transmittance(rt_material_medium(mat), rt_material_scatter(mat),
						(rt_shadow_input_flags & SHADOW_SIMILAR_MEDIUM_FLAG) != 0u, hit_t);
			}
			transmittance = rt_inline_shadow_payload_round(transmittance);
			if (!rt_shadow_transmittance_goes_on(transmittance, p_origin, p_direction, uint(rayQueryGetIntersectionInstanceIdEXT(rq, false)), geometry_idx, uint(RT_RQ_PRIMITIVE(rq, false)), thin_passed ? thin_share : 0.0)) {
				rayQueryConfirmIntersectionEXT(rq);
			}
			continue;
		}

		if (fade_only) {
			hit_alpha = 1.0;
			hit_tint = vec3(1.0);
		}
		hit_alpha = rt_entry_alpha(mat, hit_alpha, scissor_threshold);
		const uint blend_class = (mat.flags & RT_MAT_BLEND_CLASS_MASK) >> RT_MAT_BLEND_CLASS_SHIFT;
		// No PREMUL_ALPHA_FACTOR to apply: a transparent custom shader, the only kind that writes one, never gets here.
		if (blend_class == RT_BLEND_CLASS_PREMULT && hit_alpha > 1e-6) {
			hit_tint = clamp(hit_tint / hit_alpha, vec3(0.0), vec3(1.0));
		}
		if ((mat.flags & RT_MAT_FLAG_INSTANCE_FADE) != 0u) {
			if (hit_alpha <= 0.0) {
				continue;
			}
		} else if (!transparent && hit_alpha < scissor_threshold) {
			continue; // Cut out.
		}
		if (transparent && hit_alpha < (1.0 / 255.0) &&
				blend_class != RT_BLEND_CLASS_PREMULT && blend_class != RT_BLEND_CLASS_MUL &&
				(mat.flags & RT_MAT_FLAG_DEPTH_DRAW_ALWAYS) == 0u) {
			continue;
		}
		if (transparent) {
			// Coverage filters the light by (1 - alpha), tinted: the expected value of a coverage coin flip.
			float shadow_alpha = clamp(hit_alpha, 0.0, 1.0);
			vec3 shadow_tint = mix(vec3(1.0), hit_tint, shadow_alpha);
			if (p_to_sky) {
				// What the peeled layer lets through, as the any-hit gives it to the sky's ray.
				shadow_tint = vec3(1.0);
				if (blend_class == RT_BLEND_CLASS_MUL) {
					shadow_alpha = clamp(1.0 - dot(hit_tint, vec3(0.2126, 0.7152, 0.0722)), 0.0, 1.0);
				} else if (blend_class == RT_BLEND_CLASS_ADD || blend_class == RT_BLEND_CLASS_SUB) {
					shadow_alpha = 0.0;
				}
			}
			if (shadow_alpha < 0.999) {
				transmittance *= (1.0 - shadow_alpha) * shadow_tint;
				transmittance = rt_inline_shadow_payload_round(transmittance);
				if (rt_shadow_transmittance_goes_on(transmittance, p_origin, p_direction, uint(rayQueryGetIntersectionInstanceIdEXT(rq, false)), geometry_idx, uint(RT_RQ_PRIMITIVE(rq, false)), thin_passed ? thin_share : 0.0)) {
					continue;
				}
			}
		}
		rayQueryConfirmIntersectionEXT(rq);
	}

	rt_tex_grad = saved_tex_grad;
	rt_tex_dx = saved_tex_dx;
	rt_tex_dy = saved_tex_dy;
	rt_tex_lod = saved_tex_lod;
	rt_tex_aniso = saved_tex_aniso;

	r_query.transmittance = vec3(0.0);
	r_query.thin_passed = thin_passed;
	r_query.entry = RT_SHADOW_HIT_NONE;
	r_query.primitive = 0u;
	r_query.hit_t = p_t_max;
	if (needs_pipeline) {
		return false;
	}
	if (rayQueryGetIntersectionTypeEXT(rq, true) != gl_RayQueryCommittedIntersectionNoneEXT) {
		// A caster that lets no light through: the gathered candidates need no call.
		r_query.entry = RT_RQ_GEOMETRY_IDX(rq, true);
		r_query.primitive = uint(RT_RQ_PRIMITIVE(rq, true));
		r_query.hit_t = rayQueryGetIntersectionTEXT(rq, true);
		return true;
	}
#if defined(RT_INLINE_SHADOW_CALLABLES) && defined(RT_SHADOW_CALL_BATCH)
	rt_shadow_call.ray_flags |= thin_passed ? SHADOW_THIN_PASSED_FLAG : 0u;
	if (!RT_SCENE_ELIDES(RT_FLAG_SCENE_NO_SHADOW_FALLBACK) && gathered > 0u && rt_inline_shadow_call_batch(gathered, thin_share_code, transmittance)) {
		return true;
	}
#endif
	r_query.transmittance = transmittance;
	return true;
}
