// Shadows of directional lights through smoke and gas, shared by the Forward+ and Mobile scene shaders
// (docs/ideas/smoke-shadows-six-way.md). Needs directional_lights, volume_shadow_texture, smoke_shadow_a,
// smoke_shadow_b and SAMPLER_LINEAR_CLAMP declared before it.

// Directional light p_index through the participating media in its volume shadow (a volumetric shadow
// map of optical depth from the light's side), at view-space p_vertex.
float directional_volume_shadow(uint p_index, vec3 p_vertex) {
	vec4 u = directional_lights.data[p_index].volume_shadow_u;
	if (u == vec4(0.0)) {
		return 1.0;
	}
	vec4 v4 = vec4(p_vertex, 1.0);
	vec3 uvw = vec3(dot(v4, u), dot(v4, directional_lights.data[p_index].volume_shadow_v), dot(v4, directional_lights.data[p_index].volume_shadow_w));
	if (any(lessThan(uvw.xy, vec2(0.0))) || any(greaterThan(uvw.xy, vec2(1.0))) || uvw.z < 0.0) {
		return 1.0;
	}
	// Past the box, all of the medium: its last slice.
	float optical_depth = textureLod(sampler3D(volume_shadow_texture, SAMPLER_LINEAR_CLAMP), vec3(uvw.xy, min(uvw.z, 1.0)), 0.0).r;
	// A forward-scattering medium passes on more than its direct beam: the light it scatters within the
	// forward peak goes on toward the ground as if unscattered. The delta-Eddington scaling (Joseph, Wiscombe
	// and Weinman 1976): the peak's share f = g^2 of each scatter, w f of the extinction, is taken out of the
	// optical depth. A dark or isotropic medium keeps Beer's law.
	float w = uintBitsToFloat(directional_lights.data[p_index].pad.x);
	float g = uintBitsToFloat(directional_lights.data[p_index].pad.y);
	float direct = exp(-optical_depth * (1.0 - w * g * g));
	// A bright medium (snow powder, steam, white smoke) also lets through the light it scatters many times: the
	// two-stream total transmittance of a slab (direct and diffuse; Meador and Weaver 1980, with the similarity
	// relations), exp(-kappa tau_a') / (1 + 3/4 tau_s'), kappa^2 = 3 (1 + tau_s' / tau_a'), tau_s' = (1 - g) w tau
	// and tau_a' = (1 - w) tau. Beer's law alone left the ground under a white cloud as dark as under black smoke,
	// where the path tracer's is lit through it.
	float tau_s = (1.0 - g) * w * optical_depth;
	float tau_a = (1.0 - w) * optical_depth;
	float total = exp(-sqrt(3.0 * tau_a * (tau_a + tau_s))) / (1.0 + 0.75 * tau_s);
	return max(direct, total);
}

#define SMOKE_SHADOW_PI 3.14159265359

// Directional light p_index through the particle smoke in its smoke shadow map (LightStorage::SmokeShadow), at
// view-space p_vertex. The map holds, per texel, the optical depth t of the smoke along the light and its spread
// in depth z (0 at the nearest caster, 1 at the farthest):
// - one layer: (t, t z, -, 1 - front): a Beer shadow map (Hillaire 2016): smoke of even density from its front depth
//   to as far behind its mean depth. The front is kept by MAX blending, not worked out from a second moment: a variance
//   is a small difference of two large 16-bit sums, and their rounding broke it into speckles.
// - Fourier (Jansen and Bavoil 2010): a: (t, t cos 2pi z, t sin 2pi z, t cos 4pi z), b: (t sin 4pi z, t cos 6pi z,
//   t sin 6pi z): the optical depth's density along z as a Fourier series, integrated up to the surface.
float directional_smoke_shadow(uint p_index, vec3 p_vertex) {
	vec4 u = directional_lights.data[p_index].smoke_shadow_u;
	if (u == vec4(0.0)) {
		return 1.0;
	}
	vec4 v4 = vec4(p_vertex, 1.0);
	vec3 uvw = vec3(dot(v4, u), dot(v4, directional_lights.data[p_index].smoke_shadow_v), dot(v4, directional_lights.data[p_index].smoke_shadow_w));
	if (any(lessThan(uvw.xy, vec2(0.0))) || any(greaterThan(uvw.xy, vec2(1.0))) || uvw.z <= 0.0) {
		return 1.0; // outside the map, or nearer the light than every caster
	}
	vec4 a = textureLod(sampler2D(smoke_shadow_a, SAMPLER_LINEAR_CLAMP), uvw.xy, 0.0);
	float t = a.x;
	if (t < 1e-4) {
		return 1.0;
	}
	float z = uvw.z;
	float absorbed;
	if (directional_lights.data[p_index].smoke_shadow_params.x < 1.5) {
		float mean = a.y / t;
		// Beside an empty texel the filtered front moves toward 1: never past the mean.
		float front = min(1.0 - a.w, mean);
		absorbed = t * clamp((z - front) / max(2.0 * (mean - front), 1e-3), 0.0, 1.0);
	} else if (z >= 1.0) {
		absorbed = t; // past every caster
	} else {
		vec4 b = textureLod(sampler2D(smoke_shadow_b, SAMPLER_LINEAR_CLAMP), uvw.xy, 0.0);
		// Density along z: t + sum_k 2 (c_k cos 2pi k z + s_k sin 2pi k z), c_k and s_k the sums in the map, each
		// damped by a Hann window w_k = 0.5 (1 + cos(pi k / 4)) against the ringing of the truncated series.
		// Integrated from 0 to z: t z + sum_k w_k (c_k sin 2pi k z + s_k (1 - cos 2pi k z)) / (pi k).
		const vec3 window = vec3(0.853553, 0.5, 0.146447);
		vec3 c = vec3(a.y, a.w, b.y);
		vec3 s = vec3(a.z, b.x, b.z);
		vec3 k = vec3(1.0, 2.0, 3.0);
		vec3 phase = 2.0 * SMOKE_SHADOW_PI * k * z;
		vec3 terms = window * (c * sin(phase) + s * (1.0 - cos(phase))) / (SMOKE_SHADOW_PI * k);
		absorbed = clamp(t * z + terms.x + terms.y + terms.z, 0.0, t);
	}
	return exp(-absorbed);
}

#undef SMOKE_SHADOW_PI
