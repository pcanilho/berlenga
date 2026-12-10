// ReSTIR PT, the trace's side (docs/ideas/restir-pt.md, step 2): the hooks the closest hit calls at the camera
// ray's first hit (x1), so the reuse passes (raytracing_indirect_reuse_inc.glsl) can shade its bounce from the
// reservoirs. Each hook folds away with rendering/pathtracing/indirect_reuse off (rt_ir_enabled() tests the
// specialization constant RT_FLAG_INDIRECT_REUSE_ENABLED first), leaving the hit shader as it was.
//
// A first hit is deferred only where the reuse can evaluate its BSDF exactly from the record: no hair, subsurface,
// anisotropy, coat, own specular normal (snow glints), transmission or back light, and rough enough not to be a
// mirror. Its emission, directional and other lights, transmission and peel layers, the DLSS-RR guides and primary
// surface replacement stay in the trace.

// Slice 4b: a positional light's sample in the unified reservoir is the light's index and the two random numbers u
// its cone sample took; it moves to another surface by replaying u there (random replay, Jacobian 1 in primary
// sample space). Its value at a surface: the light's unshadowed contribution through the BSDF, as
// lights_evaluate_positional() takes it, from p_origin (the surface's shadow ray origin). r_L, r_dist: the shadow ray.
vec3 rt_pt_light_unshadowed(RTLightData light, vec3 p_origin, vec3 N, vec3 Ng, vec3 V, MaterialProperties p_material, vec2 u, uint p_layers,
		out vec3 r_L, out float r_dist) {
	r_L = N;
	r_dist = 0.0;
	if ((light.light_masks & p_layers & 0xFFFFFu) == 0u) {
		return vec3(0.0);
	}
	vec3 to_light = light.position - p_origin;
	float dist_sq = dot(to_light, to_light);
	if (light.max_range_squared != 0.0 && dist_sq > light.max_range_squared) {
		return vec3(0.0);
	}
	float dist = sqrt(dist_sq);
	vec3 L;
	if (light.radius <= 0.01) {
		L = to_light / max(dist, 0.0001);
		r_dist = dist;
	} else {
		LightSample ls = lights_prepare_sample(p_origin, light);
		float light_pdf;
		L = lights_sample_cone(ls, u, light_pdf);
		float t_center = dot(to_light, L);
		vec3 perp = to_light - t_center * L;
		r_dist = max(0.0, t_center - sqrt(max(0.0, light.radius * light.radius - dot(perp, perp))));
	}
	r_L = L;
	float spot_atten = 1.0;
	if (light.type == RT_LIGHT_TYPE_SPOT) {
		float one_minus_scos = 1.0 + dot(L, lights_rotate(light.orientation, vec3(0.0, 0.0, -1.0)));
		if (one_minus_scos >= light.one_minus_cos_spot) {
			return vec3(0.0);
		}
		spot_atten = 1.0 - pow(max(1e-4, one_minus_scos / light.one_minus_cos_spot), light.inv_spot_attenuation);
	}
	vec3 projector_color = lights_projector_color(light, -to_light / max(dist, 0.0001));
	if (all(lessThanEqual(projector_color, vec3(0.0)))) {
		return vec3(0.0);
	}
	vec3 brdf_diffuse, brdf_specular;
	evalCombinedBRDFSeparate(N, L, V, p_material, brdf_diffuse, brdf_specular);
	LightSample ls_atten;
	ls_atten.distance_sq = dist_sq;
	float atten = lights_get_attenuation(ls_atten, light.inv_max_range, light.attenuation) * spot_atten;
	vec3 c = max(brdf_diffuse + brdf_specular * lights_get_specular_multiplier(light.specular_amount, p_material.roughness), vec3(0.0)) *
			light.emission * projector_color * atten;
	if (rt_caustics_enabled()) {
		c *= rt_caustics_lamp_ratio(light, p_origin);
	}
	return c;
}

#if defined(RT_STAGE_CLOSEST_HIT)
bool rt_pt_x1_here = false; // the camera ray's opaque hit (not a peel layer) is being shaded
bool rt_pt_lobe_armed = false; // this sample's x1 bounce goes to the reservoirs
vec3 rt_pt_throughput = vec3(0.0); // the throughput before x1's BSDF

bool rt_pt_x1_eligible(MaterialProperties p_material) {
	return p_material.hair <= 0.0 && p_material.subsurface <= 0.5 && p_material.anisotropy == 0.0 &&
			dot(p_material.specularNormal, p_material.specularNormal) == 0.0 && p_material.clearcoat <= 0.0 &&
			p_material.transmissivness <= 0.0 && dot(p_material.backlight, p_material.backlight) == 0.0 &&
			p_material.roughness > SINGULAR_ROUGHNESS_MAX;
}

// sample_surface_lobe(), once it picks a reflection lobe: p_throughput is the path's before the pick.
void rt_pt_lobe_taken(uint p_total_bounces, MaterialProperties p_material, float p_trans, float p_back, vec3 p_throughput) {
	if (p_total_bounces == 0u && p_trans <= 0.0 && p_back <= 0.0 && rt_ir_enabled() && rt_pt_x1_here && rt_pt_x1_eligible(p_material)) {
		rt_pt_lobe_armed = true;
		rt_pt_throughput = p_throughput;
	}
}

// Step 3 (random replay): the top of sample_surface_continuation(). In the trace, the camera hit's random number state
// before its lobe pick goes to the record, so a replay from another surface (RT_PASS_IR_REPLAY, which hands the
// state back through the payload) picks the same lobe with the same numbers.
void rt_pt_lobe_begin(PathState ps) {
	if (rt_ir_enabled() && RT_IN_TRACE && rt_pt_x1_here && get_total_bounces(ps.packed_bounces_flags) == 0u) {
		rt_ir.data[rt_ir_phys(rt_ir_record_base(ivec2(RT_LAUNCH_ID.xy)) + 25u)] = ps.rng_state;
	}
}

// The density of the bounce direction over all of x1's lobes (surface_continuation_pdf()), for the initial reservoir.
void rt_pt_x1_pdf(float p_pdf) {
	if (rt_pt_lobe_armed) {
		rt_ir.data[rt_ir_phys(rt_ir_record_base(ivec2(RT_LAUNCH_ID.xy)) + 14u)] = floatBitsToUint(p_pdf);
	}
}

float surface_continuation_pdf(vec3 N, vec3 V, vec3 L, MaterialProperties material);

// Step 5, lean ReSTIR PG (rt_ir_guide_*(), raytracing_indirect_reuse_inc.glsl). A camera hit whose bounce goes to the
// reservoirs, rough enough for the reuse to share it, in a cell fitted from enough kept samples, is guided: its bounce
// follows the cell's mixture with probability RT_IR_GUIDE_ALPHA and the BSDF's draw otherwise, so every density at the
// hit (the bounce's, recorded for the initial reservoir and the emission and sky weights, and the light samples' MIS
// weights in shade_local_surface()) is the one-sample MIS mixture of both (rt_pt_continuation_pdf()). Decided once,
// before the hit shades its lights (rt_pt_guide_prepare()). Off in replays and with the setting off.
bool rt_pt_guided = false;
IRGuide rt_pt_guide_cell;

void rt_pt_guide_prepare(vec3 p_hit_pos, vec3 N, MaterialProperties p_material) {
	if (!rt_pt_x1_here || !RT_IN_TRACE || RT_GET_MAX_BOUNCES() == 0u || !rt_pt_x1_eligible(p_material) ||
			p_material.roughness < RT_IR_MIN_ROUGHNESS) {
		return;
	}
	uint base = rt_ir_guide_find(p_hit_pos, N, false);
	if (base == ~0u) {
		return;
	}
	rt_pt_guide_cell = rt_ir_guide_load(base);
	rt_pt_guided = rt_pt_guide_cell.n >= RT_IR_GUIDE_MIN;
}

// The density of bounce direction L at this hit: the BSDF's (surface_continuation_pdf()), or the mixture at a guided hit.
float rt_pt_continuation_pdf(vec3 N, vec3 V, vec3 L, MaterialProperties p_material) {
	float p = surface_continuation_pdf(N, V, L, p_material);
	if (rt_pt_guided) {
		p = RT_IR_GUIDE_ALPHA * rt_ir_guide_pdf(rt_pt_guide_cell, L) + (1.0 - RT_IR_GUIDE_ALPHA) * p;
	}
	return p;
}

// The top of sample_surface_continuation() at a guided hit: whether the bounce follows the mixture. Then it is a rough
// reflection, taken as a diffuse bounce, and goes to the reservoirs (as rt_pt_lobe_taken()).
bool rt_pt_guide_draw(vec3 Ng, inout PathState ps) {
	if (!rt_pt_guided || rand(ps.rng_state) >= RT_IR_GUIDE_ALPHA) {
		return false;
	}
	vec3 u = vec3(rand(ps.rng_state), rand2(ps.rng_state));
	uint k = u.x < rt_pt_guide_cell.pi[0] ? 0u : 1u;
	ps.next_ray_dir = rt_ir_vmf_sample(rt_pt_guide_cell.mu[k], rt_pt_guide_cell.kappa[k], u.yz);
	ps.offset_normal = Ng;
	ps.packed_bounces_flags = inc_diffuse_bounce(ps.packed_bounces_flags) | LAST_BOUNCE_DIFFUSE_FLAG | NON_SINGULAR_PATH_FLAG;
	rt_pt_lobe_armed = true;
	rt_pt_throughput = ps.throughput;
	return true;
}

// The end of sample_surface_continuation() at a guided hit, either branch: the throughput the BSDF times the cosine over
// the mixture density p_pdf (rt_pt_continuation_pdf()); nothing from below the geometric plane.
void rt_pt_guide_weight(vec3 N, vec3 Ng, vec3 V, MaterialProperties p_material, float p_pdf, inout PathState ps) {
	if (!rt_pt_guided || !rt_pt_lobe_armed) {
		return;
	}
	vec3 L = ps.next_ray_dir;
	vec3 f = vec3(0.0);
	if (dot(Ng, L) > 0.0) {
		vec3 d;
		vec3 sp;
		evalCombinedBRDFSeparate(N, L, V, p_material, d, sp);
		f = max(d + sp, vec3(0.0));
	}
	ps.throughput = p_pdf > 0.0 ? rt_pt_throughput * f / p_pdf : vec3(0.0);
}

// Step 3b-2, hybrid shift (docs/ideas/restir-pt.md): the reuse passes replay paths from other surfaces, so the hit shaders
// run there too (any pass after the trace). The camera hit then samples its BSDF only (shade_and_bounce()); the next
// hit, x2, shades its own light with the path's stream as the trace did (shade_local_surface()), without the radiance
// cache, caustics, guides or any record or memory write, and rt_pt_x2_eval() reports its BSDF towards x3.
bool rt_pt_replaying() {
	return (RT_FLAGS & (RT_FLAG_INDIRECT_REUSE_ENABLED | RT_FLAG_IR_PASSES | RT_FLAG_IR_ENHANCED)) == (RT_FLAG_INDIRECT_REUSE_ENABLED | RT_FLAG_IR_PASSES | RT_FLAG_IR_ENHANCED);
}

// Whether x2 (the bounce's hit off a reused camera hit, p_flags its path's flags on arrival) may start a hybrid shift:
// a surface whose BSDF the reuse evaluates exactly and rough enough to be reconnected from (RT_IR_MIN_ROUGHNESS), whose
// path goes on (bounce limits) and does not end in the radiance cache (the rule shade_and_bounce() reads it by, without
// its training pixels). The same rule for the trace's path and a replayed one, so a shift lands on paths of its kind.
// Whether any hybrid sample can arise this frame (the same for every pixel). Not with guiding (step 5: it changes the
// camera hit's sampling per cell, which a replay elsewhere would not reproduce), and not with the radiance cache at
// every bounce (rendering/pathtracing/radiance_cache_every_bounce, on by default): a hybrid x2 must be at least
// RT_IR_MIN_ROUGHNESS, which is RT_RC_MIN_ROUGHNESS, so its path ends in the cache there and never reaches x3. On a
// lavapipe count (4 frames, 1 spp, Enhanced) the every-bounce cache leaves 0 hybrid samples where the first-bounce
// cache has 0.59% of pixels (glossy metal room) and 0.17% (night street). The two exclude each other; without a hybrid
// sample no reservoir is replayed (rt_ir_target_seen() replays hybrid samples only), so the reuse passes trace no
// replay, and the trace skips x2's record (rt_pt_x2_eval()).
bool rt_pt_hybrid_possible() {
	return rt_ir_enhanced() && !rt_ir_guiding() && !(rt_rc_enabled() && rt_rc_every_bounce());
}

bool rt_pt_x2_hybrid(vec3 p_hit_pos, float p_hit_t, MaterialProperties p_material, bool p_unshaded, uint p_flags) {
	if (p_unshaded || !rt_pt_hybrid_possible() || !rt_pt_x1_eligible(p_material) || p_material.roughness < RT_IR_MIN_ROUGHNESS) {
		return false;
	}
	if (get_total_bounces(p_flags) >= RT_GET_MAX_BOUNCES() || get_diffuse_bounces(p_flags) >= MAX_DIFFUSE_BOUNCES) {
		return false;
	}
	// The first-bounce cache (every bounce excluded above) reads x2 by the segment's length alone.
	return !(rt_rc_enabled() && p_material.roughness >= RT_RC_MIN_ROUGHNESS && !is_singular_path(p_flags) &&
			p_hit_t >= 0.5 * rt_rc_cell_size(p_hit_pos) && !rt_caustics_covers(p_hit_pos));
}

// The end of shade_and_bounce() at x2. In the trace (p_x2: the bounce of a reused sample, which went on along
// ps.next_ray_dir): the density of that direction and the BSDF times the cosine for it go to the record. In a replay
// (raygen hands over the direction from the ray's origin to x3 in next_ray_dir and its distance in hit_t, p_t_in, or
// the sky's direction and no distance): the same towards x3 in the payload, the throughput the BSDF, bsdf_pdf the
// density and next_ray_dir the roughness (its x; the payload keeps a unit direction). Either way RT_IR_SURFACE_FLAG
// then says whether x2 may start a hybrid shift (rt_pt_x2_hybrid()).
void rt_pt_x2_eval(vec3 p_hit_pos, vec3 Ng, float p_hit_t, MaterialProperties p_material, bool p_unshaded, vec3 N, vec3 V, uint p_flags_in,
		float p_t_in, bool p_x2, bool p_continued, inout PathState ps) {
	bool replay = rt_pt_replaying();
	if (!replay && !(p_x2 && p_continued && rt_ir_enabled())) {
		return;
	}
	ps.packed_bounces_flags &= ~RT_IR_SURFACE_FLAG;
	if (!replay && !rt_pt_hybrid_possible()) {
		return; // no hybrid sample this frame: nothing for x2's record
	}
	vec3 L = ps.next_ray_dir;
	if (replay) {
		L = p_t_in > 0.0 ? normalize(gl_WorldRayOriginEXT + ps.next_ray_dir * p_t_in - p_hit_pos) : ps.next_ray_dir;
		ps.throughput = vec3(0.0);
		ps.bsdf_pdf = 0.0;
		float r = clamp(p_material.roughness, 0.0, 1.0);
		ps.next_ray_dir = vec3(r, sqrt(1.0 - r * r), 0.0);
	}
	if (!rt_pt_x2_hybrid(p_hit_pos, p_hit_t, p_material, p_unshaded, p_flags_in)) {
		return;
	}
	vec3 f = vec3(0.0);
	if (dot(Ng, L) > 0.0) {
		vec3 d;
		vec3 sp;
		evalCombinedBRDFSeparate(N, L, V, p_material, d, sp);
		f = max(d + sp, vec3(0.0));
	}
	float pdf = surface_continuation_pdf(N, V, L, p_material);
	ps.packed_bounces_flags |= RT_IR_SURFACE_FLAG;
	if (replay) {
		ps.throughput = f;
		ps.bsdf_pdf = pdf;
	} else {
		uint b = rt_ir_record_base(ivec2(RT_LAUNCH_ID.xy));
		rt_ir.data[rt_ir_phys(b + 26u)] = floatBitsToUint(pdf);
		rt_ir.data[rt_ir_phys(b + 27u)] = floatBitsToUint(f.r);
		rt_ir.data[rt_ir_phys(b + 28u)] = floatBitsToUint(f.g);
		rt_ir.data[rt_ir_phys(b + 29u)] = floatBitsToUint(f.b);
	}
}

// The camera ray's first hit (the same for every sample): the record the reuse passes shade it with.
void rt_pt_x1_record(vec3 p_hit_pos, vec3 p_prev_pos, vec3 N, vec3 Ng, MaterialProperties p_material) {
	uint b = rt_ir_record_base(ivec2(RT_LAUNCH_ID.xy));
	vec3 w = rt_pt_lobe_armed ? rt_pt_throughput : vec3(0.0);
	vec3 d = p_prev_pos - p_hit_pos;
	rt_ir.data[rt_ir_phys(b)] = packHalf2x16(w.rg);
	rt_ir.data[rt_ir_phys(b + 1u)] = packHalf2x16(vec2(w.b, p_material.roughness));
	rt_ir.data[rt_ir_phys(b + 2u)] = rt_ir_pack_dir(N);
	rt_ir.data[rt_ir_phys(b + 3u)] = rt_ir_pack_dir(Ng);
	rt_ir.data[rt_ir_phys(b + 4u)] = packHalf2x16(d.xy);
	rt_ir.data[rt_ir_phys(b + 5u)] = packHalf2x16(vec2(d.z, p_material.dielectricF0));
	rt_ir.data[rt_ir_phys(b + 10u)] = packHalf2x16(p_material.baseColor.rg);
	rt_ir.data[rt_ir_phys(b + 11u)] = packHalf2x16(vec2(p_material.baseColor.b, p_material.metalness));
	rt_ir.data[rt_ir_phys(b + 12u)] = packHalf2x16(p_material.energyCompensation.rg);
	// The modes take the high half: no coat is kept, since rt_pt_x1_eligible() surfaces have none.
	rt_ir.data[rt_ir_phys(b + 13u)] = (packHalf2x16(vec2(p_material.energyCompensation.b, 0.0)) & 0xFFFFu) |
			(((p_material.diffuseMode & 0xFFu) | ((p_material.specularMode & 0xFFu) << 8u)) << 16u);
}

// shade_local_surface(), at the camera ray's opaque hit with reuse on: whether this surface's positional lights go to
// the reservoirs (slice 4b), recording the surface's shadow rays for the reuse passes. Not under water caustics (their
// light stays the trace's) nor with light reuse (rendering/pathtracing/light_reuse, which keeps its own reservoirs).
bool rt_pt_defers_lights(vec3 p_hit_pos, vec3 p_origin, MaterialProperties p_material, uint p_layers, uint p_shadow_mask) {
	if (!rt_ir_enabled() || !rt_pt_x1_here) {
		return false;
	}
	uint b = rt_ir_record_base(ivec2(RT_LAUNCH_ID.xy));
	bool defer = RT_GET_MAX_BOUNCES() > 0u && rt_pt_x1_eligible(p_material) && !light_reuse_enabled() && !rt_caustics_covers(p_hit_pos);
	rt_ir.data[rt_ir_phys(b + 15u)] = 0u;
	rt_ir.data[rt_ir_phys(b + 23u)] = defer ? (0x80000000u | (p_shadow_mask & 0xFFu) | ((p_layers & 0xFFFFFu) << 8u)) : 0u;
	if (defer) {
		vec3 d = p_origin - p_hit_pos;
		rt_ir.data[rt_ir_phys(b + 24u)] = packHalf2x16(d.xy);
		rt_ir.data[rt_ir_phys(b + 22u)] = (rt_ir.data[rt_ir_phys(b + 22u)] & 0xFFFFu) | (packHalf2x16(vec2(0.0, d.z)) & 0xFFFF0000u);
	}
	return defer;
}

// In place of lights_evaluate_direct_lighting() where rt_pt_defers_lights(): one directional light and one positional
// light each sample (lights_evaluate_direct_lighting_per_group()). The positional light's sample is shaded here as
// usual, and recorded with its random numbers, density, transmittance and what it added (rt_pt_capture): raygen takes
// it back out of a sample whose camera hit is shaded from the reservoirs, and makes it a candidate there.
vec3 rt_pt_x1_lights(vec3 p_origin, vec3 N, vec3 V, MaterialProperties p_material, inout uint rng_state, uint p_light_count,
		uint p_layers, uint p_shadow_mask) {
	rt_pt_capture = true;
	rt_pt_cap_light = 0u;
	rt_pt_cap_u = vec2(0.0);
	rt_pt_cap_vis = vec3(-1.0);
	rt_pt_cap_added = vec3(0.0);
#ifdef RT_SHADOW_DEFER_NEE
	rt_pt_cap_req = RT_PT_CAP_NONE;
#endif
	vec3 lit = lights_evaluate_direct_lighting_per_group(p_origin, N, V, p_material, rng_state, false, p_light_count, p_layers, p_shadow_mask);
	rt_pt_capture = false;
	uint b = rt_ir_record_base(ivec2(RT_LAUNCH_ID.xy));
	vec3 added = rt_pt_cap_light != 0u ? rt_pt_cap_added : vec3(0.0);
	rt_ir.data[rt_ir_phys(b + 15u)] = 0x80000000u | rt_pt_cap_light;
	rt_ir.data[rt_ir_phys(b + 16u)] = packUnorm2x16(rt_pt_cap_u);
	rt_ir.data[rt_ir_phys(b + 17u)] = floatBitsToUint(rt_pt_cap_pdf);
	rt_ir.data[rt_ir_phys(b + 18u)] = floatBitsToUint(added.r);
	rt_ir.data[rt_ir_phys(b + 19u)] = floatBitsToUint(added.g);
	rt_ir.data[rt_ir_phys(b + 20u)] = floatBitsToUint(added.b);
	rt_ir.data[rt_ir_phys(b + 21u)] = packHalf2x16(rt_pt_cap_vis.rg);
	rt_ir.data[rt_ir_phys(b + 22u)] = (rt_ir.data[rt_ir_phys(b + 22u)] & 0xFFFF0000u) | (packHalf2x16(vec2(rt_pt_cap_vis.b, 0.0)) & 0xFFFFu);
	return lit;
}

#ifdef RT_SHADOW_DEFER_NEE
// After rt_shadow_resolve(): a captured positional sample whose shadow ray was queued (shadow_single_site) gets the
// transmittance and light rt_pt_x1_lights() could not know yet (it wrote none, -1: no candidate until now).
void rt_pt_x1_light_resolved() {
	if (rt_pt_cap_req != RT_PT_CAP_RESOLVED) {
		rt_pt_cap_req = RT_PT_CAP_NONE;
		return;
	}
	rt_pt_cap_req = RT_PT_CAP_NONE;
	uint b = rt_ir_record_base(ivec2(RT_LAUNCH_ID.xy));
	rt_ir.data[rt_ir_phys(b + 18u)] = floatBitsToUint(rt_pt_cap_added.r);
	rt_ir.data[rt_ir_phys(b + 19u)] = floatBitsToUint(rt_pt_cap_added.g);
	rt_ir.data[rt_ir_phys(b + 20u)] = floatBitsToUint(rt_pt_cap_added.b);
	rt_ir.data[rt_ir_phys(b + 21u)] = packHalf2x16(rt_pt_cap_vis.rg);
	rt_ir.data[rt_ir_phys(b + 22u)] = (rt_ir.data[rt_ir_phys(b + 22u)] & 0xFFFF0000u) | (packHalf2x16(vec2(rt_pt_cap_vis.b, 0.0)) & 0xFFFFu);
}
#endif
#endif
