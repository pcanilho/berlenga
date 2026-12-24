// This file is part of Berlenga. SPDX-License-Identifier: MPL-2.0
// rendering/pathtracing/shared_hit_lighting: two-step shading. A material's closest hit ends with the surface it evaluated
// packed into the payload; the raygen then points the same hit object at one shared hit group (RT_HIT_STEP_LIGHT) and
// executes it again, which unpacks the surface and runs shade_and_bounce(). So the paths' hits run one copy of the lighting,
// not one a material. (HLSL proposal 0027, "Shader Execution Reordering": SetShaderTableIndex() and its unified surface
// shader; Unreal Engine's material hit shaders return a packed payload the same way, Tatarchuk et al., "Ray Tracing in
// Fortnite", Ray Tracing Gems II, 2021, ch. 48.) Design and sizes: docs/ideas/pt-shared-hit-lighting.md.
//
// Only what the material made of the hit is here: the lighting step reads the triangle again, and the ray, its distance and
// the path in the payload are the same for both executions. A surface with a lobe that has no words here (a medium, hair,
// subsurface, anisotropy under a coat, a specular normal of its own, premultiplied alpha) asks for its whole shader instead, as a cheap
// camera hit does (FULL_HIT_ASKED). Colours are 16 bit floats, as the path's own light in the payload; directions are octahedral, 2 x 16
// bits, as the payload's.

#define RT_SURFACE_SKIN 2u
#define RT_SURFACE_CACHE_TRIED 4u // the radiance cache was looked up before the material (rt_rc_pre_tried)
#define RT_SURFACE_CACHE_LIGHT 8u // and it held light
#define RT_SURFACE_NORMAL 16u // word 11 is the geometry normal the material gave the hit (a rested grass copy)
#define RT_SURFACE_COAT_NORMAL 32u // word 11 is the coat's normal
#define RT_SURFACE_COAT_ON_NORMAL 64u // the coat lies on the surface's normal
#define RT_SURFACE_ANISO 128u // the coat's 16 bits hold the anisotropy (7) and its tangent's angle round the normal (9)

uint rt_surface_dir(vec3 d) {
	return packUnorm2x16(vec3_to_oct(d));
}

vec3 rt_surface_undir(uint w) {
	return oct_to_vec3(unpackUnorm2x16(w) * 2.0 - 1.0);
}

vec3 rt_surface_light(vec3 c) {
	return clamp(c, vec3(0.0), vec3(65504.0));
}

// A frame round n from n alone, the same in both steps (Duff et al., "Building an Orthonormal Basis, Revisited", JCGT 2017).
mat2x3 rt_surface_frame(vec3 n) {
	const float s = n.z >= 0.0 ? 1.0 : -1.0;
	const float a = -1.0 / (s + n.z);
	const float b = n.x * n.y * a;
	return mat2x3(vec3(1.0 + s * n.x * n.x * a, s * b, -s * n.x), vec3(b, s + n.y * n.y * a, -n.y));
}

#define RT_SURFACE_TURN (512.0 / 6.283185307)

uint rt_surface_aniso(uint p_normal, vec4 p_aniso) {
	const vec2 t = p_aniso.xyz * rt_surface_frame(rt_surface_undir(p_normal));
	const uint angle = uint(int(floor(atan(t.y, t.x) * RT_SURFACE_TURN + 0.5))) & 511u;
	return max(uint(p_aniso.w * 127.0 + 0.5), 1u) | (angle << 7u);
}

// The material step's end: false where the surface needs its whole shader.
bool rt_surface_store(HitData h, bool p_own_normal, MaterialResult m) {
	const bool coat_on_normal = m.clearcoat > 0.0 && m.coat_normal == m.normal;
	const bool coat_normal = m.clearcoat > 0.0 && !coat_on_normal && dot(m.coat_normal, m.coat_normal) > 0.5;
	const bool aniso = m.aniso.w > 0.0;
	if (m.transmission > 0.0 || m.ior > 0.0 || m.subsurface > 0.0 || m.hair > 0.0 || (aniso && m.clearcoat > 0.0) || any(notEqual(m.specular_normal, vec3(0.0))) || (coat_normal && p_own_normal) || rt_premul_factor != 1.0) {
		return false;
	}
#ifdef RT_LSS
	if (rt_lss_hit) {
		return false; // a hit recorded again (NVIDIA's spelling) no longer knows its swept sphere
	}
#endif
	uint flags = RT_SURFACE_READY | (m.subsurface_skin ? RT_SURFACE_SKIN : 0u) | (p_own_normal ? RT_SURFACE_NORMAL : 0u) | (coat_normal ? RT_SURFACE_COAT_NORMAL : 0u);
	flags |= (coat_on_normal ? RT_SURFACE_COAT_ON_NORMAL : 0u) | (aniso ? RT_SURFACE_ANISO : 0u);
	flags |= rt_rc_pre_tried ? RT_SURFACE_CACHE_TRIED | (rt_rc_pre.w > 0.0 ? RT_SURFACE_CACHE_LIGHT : 0u) : 0u;
	const vec3 albedo = rt_surface_light(m.albedo);
	const vec3 emissive = rt_surface_light(m.emissive);
	const vec3 backlight = rt_surface_light(m.backlight);
	const vec3 cached = rt_surface_light(rt_rc_pre.rgb);
	payload.surface[0] = rt_surface_dir(m.normal);
	payload.surface[1] = packHalf2x16(albedo.rg);
	payload.surface[2] = packHalf2x16(vec2(albedo.b, m.alpha));
	// 0, 0.5 and 1 come back exact in the 10 bit fields.
	payload.surface[3] = uint(clamp(m.roughness, 0.0, 1.0) * 4095.0 + 0.5) | (uint(clamp(m.metalness, 0.0, 1.0) * 1022.0 + 0.5) << 12u) | (uint(clamp(m.specular, 0.0, 1.0) * 1022.0 + 0.5) << 22u);
	payload.surface[4] = packHalf2x16(emissive.rg);
	payload.surface[5] = packHalf2x16(vec2(emissive.b, m.emission_indirect));
	payload.surface[6] = packHalf2x16(backlight.rg);
	payload.surface[7] = packHalf2x16(vec2(backlight.b, cached.b));
	payload.surface[RT_SURFACE_FLAGS] = flags | (uint(rt_relief_sun_visibility * 255.0 + 0.5) << 8u) |
			((aniso ? rt_surface_aniso(payload.surface[0], m.aniso) : uint(m.clearcoat * 255.0 + 0.5) | (uint(m.clearcoat_roughness * 255.0 + 0.5) << 8u)) << 16u);
	payload.surface[9] = packHalf2x16(cached.rg);
	payload.surface[10] = rt_rc_pre_base;
	payload.surface[11] = rt_surface_dir(coat_normal ? m.coat_normal : h.geometry_normal);
	return true;
}

// The lighting step's start: the hit's geometry read again, and the surface.
void rt_surface_load(out HitData h, out MaterialResult m) {
	h = compute_hit_data();
	rt_triangle_shape(h);
	const uint flags = payload.surface[RT_SURFACE_FLAGS];
	if ((flags & RT_SURFACE_NORMAL) != 0u) {
		h.geometry_normal = rt_surface_undir(payload.surface[11]);
	}
	material_result_no_hair(m);
	if ((flags & RT_SURFACE_COAT_NORMAL) != 0u) {
		m.coat_normal = rt_surface_undir(payload.surface[11]);
	}
	m.normal = rt_surface_undir(payload.surface[0]);
	if ((flags & RT_SURFACE_COAT_ON_NORMAL) != 0u) {
		m.coat_normal = m.normal;
	}
	vec2 a = unpackHalf2x16(payload.surface[2]);
	m.albedo = vec3(unpackHalf2x16(payload.surface[1]), a.x);
	m.alpha = a.y;
	m.roughness = float(payload.surface[3] & 0xfffu) / 4095.0;
	m.metalness = min(float((payload.surface[3] >> 12u) & 0x3ffu) / 1022.0, 1.0);
	m.specular = min(float(payload.surface[3] >> 22u) / 1022.0, 1.0);
	a = unpackHalf2x16(payload.surface[5]);
	m.emissive = vec3(unpackHalf2x16(payload.surface[4]), a.x);
	m.emission_indirect = a.y;
	a = unpackHalf2x16(payload.surface[7]);
	m.backlight = vec3(unpackHalf2x16(payload.surface[6]), a.x);
	rt_relief_sun_visibility = float((flags >> 8u) & 0xffu) / 255.0;
	if ((flags & RT_SURFACE_ANISO) != 0u) {
		const float angle = float(flags >> 23u) / RT_SURFACE_TURN;
		m.aniso = vec4(rt_surface_frame(m.normal) * vec2(cos(angle), sin(angle)), float((flags >> 16u) & 127u) / 127.0);
		m.clearcoat = 0.0;
		m.clearcoat_roughness = 0.0;
	} else {
		m.clearcoat = float((flags >> 16u) & 0xffu) / 255.0;
		m.clearcoat_roughness = float(flags >> 24u) / 255.0;
	}
	rt_rc_pre_tried = (flags & RT_SURFACE_CACHE_TRIED) != 0u;
	rt_rc_pre = vec4(unpackHalf2x16(payload.surface[9]), a.y, (flags & RT_SURFACE_CACHE_LIGHT) != 0u ? 1.0 : 0.0);
	rt_rc_pre_base = payload.surface[10];
	// Read for good: nothing of it lives across the hit's own rays (rt_payload_keep()).
	[[unroll]] for (int i = 0; i < RT_SURFACE_WORDS; i++) {
		payload.surface[i] = 0u;
	}
	m.transmission = 0.0;
	m.ior = 0.0;
	m.medium = 0u;
	m.medium_scatter = 0u;
	m.subsurface = 0.0;
	m.subsurface_skin = (flags & RT_SURFACE_SKIN) != 0u;
}
