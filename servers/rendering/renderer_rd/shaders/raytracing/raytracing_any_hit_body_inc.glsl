// The any-hit's decision for one candidate, shared by the any-hit shader and by the shadow callable (ray queries'
// custom hit group candidates, raytracing_shadow_inline_inc.glsl), so the two can never decide differently.
// Included as the body of a function or main(). The includer defines:
//   RT_AH_IGNORE                 drop the candidate (ignoreIntersectionEXT in the any-hit); a plain return accepts it
//   RT_OBJECT_TO_WORLD, RT_WORLD_RAY_ORIGIN, RT_WORLD_RAY_DIRECTION, RT_HIT_T (raytracing_inc.glsl)
//   attribs, RT_HIT_GEOMETRY_IDX, RT_HIT_PRIMITIVE_ID, payload (the shadow throughput and ray flags)

	uint geometry_idx = RT_HIT_GEOMETRY_IDX;
	// Decide from the flags word alone where it can, before the geometry record and the whole material are read:
	// without opaque shadow traversal, shadow rays run this for every candidate (gl_RayFlagsNoOpaqueEXT), most of
	// them opaque.
	uint entry_flags = rt_entry_material_flags(geometry_idx);
	bool transparent = (entry_flags & RT_MAT_FLAG_TRANSPARENT) != 0u;
	bool alpha_scissor = (entry_flags & RT_MAT_FLAG_ALPHA_SCISSOR) != 0u;
	// The sky's visibility ray (SKY_SHADOW_FLAG) passes nothing a bounce ray would stop at: no light through glass or
	// back-lit leaves, which the bounce finds the sky past as vertices of their own. Blended surfaces filter it by
	// their coverage, as the layers a bounce ray peels do (it meets them only when bounces peel: RT_SKY_VISIBILITY_MASK).
	bool light_shadow = is_shadow_ray(payload.packed_bounces_flags) && (payload.packed_bounces_flags & SKY_SHADOW_FLAG) == 0u;
	bool filters_light = light_shadow || (transparent && is_shadow_ray(payload.packed_bounces_flags));
#ifdef RT_OPAQUE_SHADOW_TRAVERSAL
	// Blended, faded, glass and back-lit surfaces lose the opaque geometry flag only so light shadow rays filter
	// through them (_rt_geometry_opaque()); every other ray, the sky's visibility ray included, accepts them as the
	// flag did.
	if (!alpha_scissor && !filters_light) {
		return;
	}
#endif
	// Thin glass lets shadow rays through; other rays hit it as an opaque surface.
	bool shadow_transmission = rt_material_feature(RT_MATERIAL_FEATURE_TRANSMISSION);
	bool shadow_back_lighting = rt_material_feature(RT_MATERIAL_FEATURE_BACK_LIGHTING);
	bool transmissive_shadow = !transparent && !alpha_scissor && light_shadow &&
			(((entry_flags & RT_MAT_FLAG_TRANSMISSIVE) != 0u && shadow_transmission) || ((entry_flags & RT_MAT_FLAG_BACKLIT) != 0u && shadow_back_lighting) ||
					((entry_flags & RT_MAT_FLAG_CUSTOM_TRANSMITTANCE) != 0u && (shadow_transmission || shadow_back_lighting)));
	if (!transparent && !alpha_scissor && !transmissive_shadow) {
		return; // Ordinary opaque shadow candidate: accept immediately.
	}
#ifdef RT_REST_VARIANTS
	// Everything above is the material's, the same for a grass patch; from here on the blade's own hit.
	rt_rest_patch_resolve();
#ifdef RT_LSS
#ifdef RT_STAGE_ANY_HIT
	rt_hit_primitive = rt_rest_patch_hit ? gl_PrimitiveID : rt_hit_primitive;
#endif
#endif
	geometry_idx = RT_HIT_GEOMETRY_IDX;
#endif
#if defined(RT_LEAF_COUNT) && defined(RT_STAGE_ANY_HIT)
	if (light_shadow) {
		rt_leaf_count(alpha_scissor ? RT_LEAF_COUNT_CUT_SHADERS : (rt_is_thin_caster(entry_flags) ? RT_LEAF_COUNT_THIN_SHADERS : RT_LEAF_COUNT_OTHER_SHADERS));
	}
#endif
	GeometryData geom = geometries[geometry_idx];
	rt_resolve_streamed(geom, uint(RT_HIT_PRIMITIVE_ID));
	MaterialData mat = rt_entry_material(geometry_idx);
	// A custom shader that bounds a medium (TRANSMISSION and IOR) and cuts its outline with ALPHA_SCISSOR (water's
	// shoreline): decided once its fragment has run (below), where it passes the light through its medium as an
	// unscissored one does. Taken as an opaque scissored caster, the sun reached a bed under water only past the
	// water's own TLAS mask (water casts no raster shadows), with none of the water's absorption on the way down.
	bool scissored_medium_candidate = alpha_scissor && !transparent && light_shadow &&
			(mat.flags & RT_MAT_FLAG_CUSTOM_TRANSMITTANCE) != 0u && shadow_transmission;

	uint i0, i1, i2;
	get_triangle_indices(geom, i0, i1, i2);
	vec3 bary = vec3(1.0 - attribs.x - attribs.y, attribs.x, attribs.y);
#if defined(RT_OMM_2STATE_EMULATE) && defined(RT_STAGE_ANY_HIT)
	// Debug (BERLENGA_RT_OMM_2STATE_EMULATE), for devices without micromaps: a two-state ray's alpha test at its
	// micro-triangle's centre, as opacity_micromap.glsl bakes the state of an undecided one.
	if (alpha_scissor && (gl_IncomingRayFlagsEXT & 0x400u) != 0u && mat.albedo_texture != 0u) {
		const vec2 omm_uv0 = fetch_uv(geom, i0, i1, i2, vec3(1.0, 0.0, 0.0));
		const vec2 omm_size = vec2(textureSize(sampler2D(bindless_textures[nonuniformEXT(rt_texture_index(mat.albedo_texture))], SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT), 0)) * mat.uv1_scale.xy;
		const vec2 omm_e1 = (fetch_uv(geom, i0, i1, i2, vec3(0.0, 1.0, 0.0)) - omm_uv0) * omm_size;
		const vec2 omm_e2 = (fetch_uv(geom, i0, i1, i2, vec3(0.0, 0.0, 1.0)) - omm_uv0) * omm_size;
		const float omm_texels = 0.5 * abs(omm_e1.x * omm_e2.y - omm_e1.y * omm_e2.x);
		const float omm_n = exp2(clamp(ceil(log2(max(omm_texels / RT_OMM_2STATE_EMULATE, 1.0)) * 0.5), 1.0, 10.0));
		const vec2 omm_cell = floor(bary.yz * omm_n);
		const vec2 omm_in = bary.yz * omm_n - omm_cell;
		const vec2 omm_centre = (omm_cell + (omm_in.x + omm_in.y > 1.0 ? 2.0 / 3.0 : 1.0 / 3.0)) / omm_n;
		bary = vec3(1.0 - omm_centre.x - omm_centre.y, omm_centre);
	}
#endif

	float hit_alpha = 1.0;
	vec3 hit_tint = vec3(1.0);
	float hit_premul = 1.0; // PREMUL_ALPHA_FACTOR
	float scissor_threshold = -1.0;
	MaterialLayerTextures hit_layers = material_layer_textures_none();

#if defined(RT_CUSTOM_HIT_GROUP) && !defined(RT_ALBEDO_OPACITY)
	// Compute hit data inline (cannot include closest_hit_common_inc here).
	uint rt_geometry_idx = geometry_idx;
	vec2 rt_uv = fetch_uv(geom, i0, i1, i2, bary);
	vec2 rt_uv2 = fetch_uv2(geom, i0, i1, i2, bary);
	TBNResult ah_tbn = fetch_tbn(geom, i0, i1, i2, bary);

	mat3 model_rotation = mat3(RT_OBJECT_TO_WORLD);
	mat3 normal_matrix = mat3(
			normalize(model_rotation[0]),
			normalize(model_rotation[1]),
			normalize(model_rotation[2]));

	vec3 rt_normal = normalize(normal_matrix * ah_tbn.normal);
	vec3 rt_tangent = normalize(normal_matrix * ah_tbn.tangent);
	vec3 rt_bitangent = cross(rt_normal, rt_tangent) * ah_tbn.bitangent_sign;

	bool rt_front_face = rt_triangle_front_facing(geom);
	rt_normal = rt_side_checked_normal(geom, rt_normal, rt_front_face);

	vec3 rt_hit_pos = RT_WORLD_RAY_ORIGIN + RT_WORLD_RAY_DIRECTION * RT_HIT_T;
	vec4 rt_color = fetch_color(geom, i0, i1, i2, bary);

#include "raytracing_custom_fragment_inc.glsl"

	hit_alpha = alpha;
	hit_tint = clamp(albedo, vec3(0.0), vec3(1.0));
	hit_premul = max(premul_alpha, 0.0);
	scissor_threshold = alpha_scissor_threshold;
	if (scissored_medium_candidate && ior >= 1.0 && transmission > 0.0) {
		if (hit_alpha < (scissor_threshold >= 0.0 ? scissor_threshold : 0.5)) {
			RT_AH_IGNORE; // cut out: no surface here
		}
		transmissive_shadow = true;
	}
	if (transmissive_shadow) {
		// TRANSMISSION and BACKLIGHT, as BaseMaterial3D's Transmission and Back Lighting.
		PathState shadow_ps = path_unpack(payload);
		if (rt_is_thin_caster(entry_flags)) {
			shadow_ps.packed_bounces_flags |= SHADOW_THIN_PASSED_FLAG;
		}
		shadow_ps.throughput *= rt_shadow_transmittance(hit_tint, shadow_transmission ? transmission : 0.0,
				shadow_back_lighting ? backlight : vec3(0.0), specular, metallic);
		if (ior >= 1.0 && shadow_transmission && rt_material_feature(RT_MATERIAL_FEATURE_REFRACTION) && !rt_front_face) {
			// Leaving the medium of IOR, ABSORPTION and SCATTERING: its extinction from the shaded point on (from a
			// scattering event of its similar medium, that medium's: sigma_s (1 - g^2) in place of sigma_s).
			vec3 ah_scattering = max(scattering, vec3(0.0));
			if ((shadow_ps.packed_bounces_flags & SHADOW_SIMILAR_MEDIUM_FLAG) != 0u) {
				ah_scattering *= rt_similar_scattering(clamp(scattering_anisotropy, -1.0, 1.0));
			}
			shadow_ps.throughput *= exp(-(max(absorption, vec3(0.0)) + ah_scattering) * RT_HIT_T);
		}
		const bool goes_on = rt_shadow_transmittance_goes_on(shadow_ps.throughput, RT_WORLD_RAY_ORIGIN, RT_WORLD_RAY_DIRECTION, uint(RT_INSTANCE_ID), geometry_idx, uint(RT_HIT_PRIMITIVE_ID), rt_thin_share_passed(shadow_ps));
		path_pack(payload, shadow_ps);
		if (goes_on) {
			RT_AH_IGNORE;
		}
		return;
	}
#else
	// HG0: StandardMaterial3D alpha evaluation. A custom shader whose cut-out is the albedo's (RT_ALBEDO_OPACITY: render_mode
	// rt_opacity_albedo, and nothing else that cuts it or lets light through) takes it too, against its own threshold:
	// the same answer as its fragment(), without running the rest of the material for it.
	{
		vec3 world_pos = RT_WORLD_RAY_ORIGIN + RT_WORLD_RAY_DIRECTION * RT_HIT_T;
		vec3 world_normal = vec3(0.0, 1.0, 0.0);
		if ((mat.flags & RT_MAT_FLAG_TRIPLANAR) != 0u) {
			// Only triplanar needs a normal, and fetching the frame is not free.
			TBNResult ah_tbn = fetch_tbn(geom, i0, i1, i2, bary);
			world_normal = normalize(mat3(RT_OBJECT_TO_WORLD) * ah_tbn.normal);
		}

		MaterialUV muv = material_uv_from_world(mat, geom, fetch_uv(geom, i0, i1, i2, bary), world_pos, world_normal);
		vec4 albedo_tex = material_uv_sample(mat.albedo_texture, muv, mat.flags);
		hit_alpha = albedo_tex.a * mat.albedo_color.a;
		hit_tint = clamp(albedo_tex.rgb * mat.albedo_color.rgb, vec3(0.0), vec3(1.0));
		if (transmissive_shadow) {
			hit_layers = material_layer_textures(mat, muv);
		}
	}
#ifdef RT_ALBEDO_OPACITY
	scissor_threshold = unpackHalf2x16(mat.shadow_opacity).x;
#endif
#endif
#ifndef RT_CUSTOM_HIT_GROUP
	if (transmissive_shadow) {
		// Glass and back-lit cloth or leaves: the light they let through, tinted (an even shadow, as
		// transparent casters give).
		PathState shadow_ps = path_unpack(payload);
		if (rt_is_thin_caster(entry_flags)) {
			shadow_ps.packed_bounces_flags |= SHADOW_THIN_PASSED_FLAG;
		}
		shadow_ps.throughput *= rt_material_shadow_transmittance(mat, hit_tint, hit_alpha, hit_layers, shadow_transmission, shadow_back_lighting);
		if ((mat.flags & RT_MAT_FLAG_VOLUME) != 0u && rt_material_feature(RT_MATERIAL_FEATURE_REFRACTION) && !rt_triangle_front_facing(geom)) {
			// Leaving a medium: the light was absorbed all the way from the shaded point (Beer-Lambert),
			// taken straight, without the bend of refraction (transmit shadows).
			shadow_ps.throughput *= rt_medium_shadow_transmittance(rt_material_medium(mat), rt_material_scatter(mat),
					(shadow_ps.packed_bounces_flags & SHADOW_SIMILAR_MEDIUM_FLAG) != 0u, RT_HIT_T);
		}
		const bool goes_on = rt_shadow_transmittance_goes_on(shadow_ps.throughput, RT_WORLD_RAY_ORIGIN, RT_WORLD_RAY_DIRECTION, uint(RT_INSTANCE_ID), geometry_idx, uint(RT_HIT_PRIMITIVE_ID), rt_thin_share_passed(shadow_ps));
		path_pack(payload, shadow_ps);
		if (goes_on) {
			RT_AH_IGNORE;
		}
		return;
	}
#endif
	hit_alpha = rt_entry_alpha(mat, hit_alpha, scissor_threshold >= 0.0 ? scissor_threshold : 0.5);

	uint blend_class = (mat.flags & RT_MAT_BLEND_CLASS_MASK) >> RT_MAT_BLEND_CLASS_SHIFT;
	if (blend_class == RT_BLEND_CLASS_PREMULT && hit_alpha > 1e-6) {
		hit_tint = clamp(hit_tint * hit_premul / hit_alpha, vec3(0.0), vec3(1.0));
	}

	if ((mat.flags & RT_MAT_FLAG_INSTANCE_FADE) != 0u) {
		// rt_entry_alpha() zeroes scissored texels; the fade alone never reaches 0 (fully faded entries are culled).
		if (hit_alpha <= 0.0) {
			RT_AH_IGNORE;
		}
	} else if (scissor_threshold >= 0.0) {
		if (hit_alpha < scissor_threshold) {
			RT_AH_IGNORE;
		}
	} else if (!transparent && hit_alpha < 0.5) {
		RT_AH_IGNORE;
	}
	// Alpha-0 texels of Mix/OIT/Add/Sub layers contribute nothing; skip them so
	// they don't spend a peel layer or take the first-layer depth/guide slot
	// from what's behind (glyph hull in front of its outline). Mul, and Premult
	// unless discarded (factor 0), carry light at alpha 0; depth_draw_always keeps raster's occlude-at-zero.
	if (transparent && hit_alpha < (1.0 / 255.0) &&
			(blend_class != RT_BLEND_CLASS_PREMULT || hit_premul <= 0.0) && blend_class != RT_BLEND_CLASS_MUL &&
			(mat.flags & RT_MAT_FLAG_DEPTH_DRAW_ALWAYS) == 0u) {
		RT_AH_IGNORE;
	}
	// Transparent shadow candidates filter the light by their coverage: the ray keeps
	// (1 - alpha) of it, tinted, in the throughput payload, the expected value of a
	// coverage coin flip without its noise. Clear glass casts an even, light shadow.
	// Geometries are built without duplicate any-hit calls, so each surface counts once.
	if (transparent && filters_light) {
		float shadow_alpha = clamp(hit_alpha, 0.0, 1.0);
		vec3 shadow_tint = mix(vec3(1.0), hit_tint, shadow_alpha);
		if (!light_shadow) {
			// The sky's ray: what the peeled layer lets through (peel_alpha in the closest hit), as its MIS partner sees it.
			shadow_tint = vec3(1.0);
			if (blend_class == RT_BLEND_CLASS_MUL) {
				shadow_alpha = clamp(1.0 - dot(hit_tint, vec3(0.2126, 0.7152, 0.0722)), 0.0, 1.0);
			} else if (blend_class == RT_BLEND_CLASS_ADD || blend_class == RT_BLEND_CLASS_SUB) {
				shadow_alpha = 0.0;
			}
		}
		if (shadow_alpha < 0.999) {
			PathState shadow_ps = path_unpack(payload);
			shadow_ps.throughput *= (1.0 - shadow_alpha) * shadow_tint;
			const bool goes_on = rt_shadow_transmittance_goes_on(shadow_ps.throughput, RT_WORLD_RAY_ORIGIN, RT_WORLD_RAY_DIRECTION, uint(RT_INSTANCE_ID), geometry_idx, uint(RT_HIT_PRIMITIVE_ID), rt_thin_share_passed(shadow_ps));
			path_pack(payload, shadow_ps);
			if (goes_on) {
				RT_AH_IGNORE;
			}
		}
	}
