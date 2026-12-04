// ReSTIR PT, the trace's side (docs/ideas/restir-pt.md, step 2): the hooks the closest hit calls at the camera
// ray's first hit (x1), so the reuse passes (raytracing_indirect_reuse_inc.glsl) can shade its bounce from the
// reservoirs. Each hook folds away with rendering/pathtracing/indirect_reuse off (rt_ir_enabled() tests the
// specialization constant RT_FLAG_INDIRECT_REUSE_ENABLED first), leaving the hit shader as it was.
//
// A first hit is deferred only where the reuse can evaluate its BSDF exactly from the record: no hair, subsurface,
// anisotropy, coat, own specular normal (snow glints), transmission or back light, and rough enough not to be a
// mirror. Its emission, directional and other lights, transmission and peel layers, the DLSS-RR guides and primary
// surface replacement stay in the trace.

#if defined(RT_STAGE_CLOSEST_HIT)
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
	if (p_total_bounces == 0u && p_trans <= 0.0 && p_back <= 0.0 && rt_ir_enabled() && rt_pt_x1_eligible(p_material)) {
		rt_pt_lobe_armed = true;
		rt_pt_throughput = p_throughput;
	}
}

// The density of the bounce direction over all of x1's lobes (surface_continuation_pdf()), for the initial reservoir.
void rt_pt_x1_pdf(float p_pdf) {
	if (rt_pt_lobe_armed) {
		rt_ir.data[rt_ir_record_base(ivec2(RT_LAUNCH_ID.xy)) + 18u] = floatBitsToUint(p_pdf);
	}
}

// The camera ray's first hit (the same for every sample): the record the reuse passes shade it with.
void rt_pt_x1_record(vec3 p_hit_pos, vec3 p_prev_pos, vec3 N, vec3 Ng, MaterialProperties p_material) {
	uint b = rt_ir_record_base(ivec2(RT_LAUNCH_ID.xy));
	vec3 w = rt_pt_lobe_armed ? rt_pt_throughput : vec3(0.0);
	vec3 d = p_prev_pos - p_hit_pos;
	rt_ir.data[b] = packHalf2x16(w.rg);
	rt_ir.data[b + 1u] = packHalf2x16(vec2(w.b, p_material.roughness));
	rt_ir.data[b + 2u] = rt_ir_pack_dir(N);
	rt_ir.data[b + 3u] = rt_ir_pack_dir(Ng);
	rt_ir.data[b + 4u] = packHalf2x16(d.xy);
	rt_ir.data[b + 5u] = packHalf2x16(vec2(d.z, 0.0));
	rt_ir.data[b + 10u] = packHalf2x16(p_material.baseColor.rg);
	rt_ir.data[b + 11u] = packHalf2x16(vec2(p_material.baseColor.b, p_material.metalness));
	rt_ir.data[b + 12u] = packHalf2x16(vec2(p_material.dielectricF0, p_material.clearcoat));
	rt_ir.data[b + 13u] = packHalf2x16(vec2(p_material.clearcoatAlpha, p_material.roughness));
	rt_ir.data[b + 14u] = packHalf2x16(p_material.energyCompensation.rg);
	rt_ir.data[b + 15u] = packHalf2x16(vec2(p_material.energyCompensation.b, 0.0));
	rt_ir.data[b + 16u] = rt_ir_pack_dir(p_material.coatNormal);
	rt_ir.data[b + 17u] = (p_material.diffuseMode & 0xFFu) | ((p_material.specularMode & 0xFFu) << 8u);
}
#endif
