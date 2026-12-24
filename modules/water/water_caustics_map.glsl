/* clang-format off */
#[vertex]
#version 450

// Light-space caustic map -- the real-time-rendering analog of a shadow map.
// Renders the water grid from an ORTHOGRAPHIC projection along the sun
// direction (not a fixed floor_y plane), producing a 2D texture indexed by
// light-space XY that's independent of what's actually receiving the light.
// Any receiving surface (a flat floor, a wall, an uneven terrain, a
// submerged prop) samples this SAME texture by projecting its own world
// position into the same light-space basis -- exactly how a shadow map
// lookup works, and the reason this generalizes where the old flat-floor-
// intersection technique couldn't (a wall has almost no XZ variation, which
// is all the old technique looked at; light-space position captures a
// wall's real variation instead).
//
// A genuine RenderingDevice graphics (draw) pipeline, not a SubViewport --
// this module already does 100% of its other GPU work via direct RD compute
// dispatch (see water_ripple.glsl et al.), and a real, confirmed bug this
// session found is that adding a second live SubViewport (its own World3D +
// Camera3D rendering every frame) corrupts the MAIN viewport's transparent-
// object rendering in this engine fork -- disabling the SubViewport was the
// one change that fixed the "floor washes to white" bug; nothing at the
// shader or Environment level did. This pass sidesteps that bug class
// entirely by never creating a second Viewport at all.

layout(set = 0, binding = 0, std140) uniform Params {
	vec4 sun_dir_ior;       // xyz sun_direction (unit, pointing FROM sun TOWARD scene), w ior
	vec4 light_right_ext;   // xyz light-space "right" basis vector (unit), w half_extent (world units)
	vec4 light_up_refdepth; // xyz light-space "up" basis vector (unit), w reference_depth (world units along the refracted ray)
	vec4 ripple_domain;     // xy ripple layer's domain size, z 1 if per-cell depth is set, w shallow_fade_depth
	vec4 ocean_domain;      // xy ocean layer's domain size, zw unused
	vec4 viewport_wh;       // xy render target size in pixels, z the foam's shade, w patches a side of the grid
	vec4 light_origin;      // xyz center of the projected map, w quads a side of the grid
};

layout(set = 0, binding = 1) uniform sampler2D ripple_height_tex;
layout(set = 0, binding = 2) uniform sampler2D ocean_height_tex;

// Still-water depth over the ripple domain (see water_inc.glsl): light only
// passes through water, and the ocean chop fades out over the shallows the
// same way the rendered surface does.
layout(set = 0, binding = 3) uniform sampler2D cell_depth_tex;

float depth_at(vec2 xz) {
	vec2 uv = xz / ripple_domain.xy + 0.5;
	// ripple_domain.z: +1 per-cell depth is set, +2 the water carries on past
	// the grid (rendered out there: render_extent).
	bool has_depth = mod(ripple_domain.z, 2.0) > 0.5;
	bool outside = any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0)));
	if (outside && ripple_domain.z < 1.5) {
		return 0.0; // the water ends at the grid (a pool's walls, a lake's banks)
	}
	if (outside && !has_depth) {
		return 1e6; // open water
	}
	// Per-cell depth carries on past the grid edge (the map spans a little
	// more than one ocean tile, see _rt_build_caustics_grid), the same way
	// the surface material treats it.
	return texture(cell_depth_tex, clamp(uv, vec2(0.0), vec2(1.0))).r;
}

// The rendered chop fades out over shallow_fade_depth so it can't cut
// through the sand, but the waves still arrive there: the light keeps
// focusing into caustics right up to the shore, fading only over the last
// 30 cm.
float ocean_fade(vec2 xz) {
	return smoothstep(0.0, min(max(ripple_domain.w, 1e-3), 0.3), depth_at(xz));
}

// The grid is one small patch of indices, drawn once an instance for each patch of the grid (viewport_wh.w patches a side
// of CAUSTICS_PATCH_QUADS quads) and once more for the water mask. Its points come from the vertex and instance numbers,
// so no vertex buffer holds them. Quads past the grid's last row have no area.
const int CAUSTICS_PATCH_QUADS = 32; // WaterSolverGPU::CAUSTICS_PATCH_QUADS
const float CAUSTICS_TILE_MARGIN = 1.25; // WaterSolverGPU::CAUSTICS_TILE_MARGIN

// The triangle that clears the map ahead of an indirect draw, which may turn out empty (RendererRD::VisibleDraws).
layout(constant_id = 0) const bool CLEAR = false;

layout(location = 0) out vec2 v_flat_xz;
// 0 = refracted caustics, 1 = the flat water mask (see main()).
layout(location = 1) flat out int v_mode;

// Cubic B-spline height (Sigg and Hadwiger, GPU Gems 2 ch. 20: four bilinear taps). Bilinear heights have
// slopes constant over each texel, which focus the light onto the texel edges as a square grid.
float ocean_h_cubic(vec2 uv) {
	vec2 res = max(ocean_domain.zw, vec2(1.0));
	vec2 p = uv * res - 0.5;
	vec2 i = floor(p);
	vec2 f = p - i;
	vec2 f2 = f * f;
	vec2 f3 = f2 * f;
	vec2 w0 = (1.0 - 3.0 * f + 3.0 * f2 - f3) / 6.0;
	vec2 w1 = (4.0 - 6.0 * f2 + 3.0 * f3) / 6.0;
	vec2 w2 = (1.0 + 3.0 * f + 3.0 * f2 - 3.0 * f3) / 6.0;
	vec2 w3 = f3 / 6.0;
	vec2 g0 = w0 + w1;
	vec2 g1 = w2 + w3;
	vec2 h0 = (i - 0.5 + w1 / g0) / res;
	vec2 h1 = (i + 1.5 + w3 / g1) / res;
	return g0.y * (g0.x * texture(ocean_height_tex, vec2(h0.x, h0.y)).r + g1.x * texture(ocean_height_tex, vec2(h1.x, h0.y)).r) +
			g1.y * (g0.x * texture(ocean_height_tex, vec2(h0.x, h1.y)).r + g1.x * texture(ocean_height_tex, vec2(h1.x, h1.y)).r);
}

float sample_h(vec2 world_xz) {
	// Ocean wraps (it's periodic -- that's what lets receivers tile the
	// map); ripples mirror past their grid, seam-free.
	vec2 uv_r = world_xz / ripple_domain.xy + 0.5;
	uv_r = 1.0 - abs(mod(uv_r, 2.0) - 1.0);
	vec2 uv_o = (world_xz + light_origin.xz) / ocean_domain.xy + 0.5; // repeat sampler; the ocean is anchored to the world, xz to the map's centre
	return texture(ripple_height_tex, uv_r).r + ocean_h_cubic(uv_o) * ocean_fade(world_xz);
}

void main() {
	if (CLEAR) {
		v_flat_xz = vec2(0.0);
		v_mode = 2;
		gl_Position = vec4(gl_VertexIndex == 1 ? 3.0 : -1.0, gl_VertexIndex == 2 ? 3.0 : -1.0, 0.0, 1.0);
		return;
	}
	const int patches = int(viewport_wh.w);
	const ivec2 corner = ivec2(gl_VertexIndex % (CAUSTICS_PATCH_QUADS + 1), gl_VertexIndex / (CAUSTICS_PATCH_QUADS + 1));
	if (gl_InstanceIndex == patches * patches) {
		// Last instance: the flat water surface projected straight along
		// the sun, unrefracted, writing the water mask into G. Every point on
		// one light-space line shares where that sun ray crosses the water's
		// height, so a receiver reads G at its own UV to know whether its
		// sunlight came through water -- the outside of a pool's wall lines up
		// with lit photons inside the pool, but its light never touched water.
		// Flat, so one patch over the whole grid covers it.
		v_flat_xz = (vec2(corner) / float(CAUSTICS_PATCH_QUADS) - 0.5) * ocean_domain.xy * CAUSTICS_TILE_MARGIN;
		v_mode = 1;
		vec3 flat_offset = vec3(v_flat_xz.x, 0.0, v_flat_xz.y);
		gl_Position = vec4(vec2(dot(flat_offset, light_right_ext.xyz), dot(flat_offset, light_up_refdepth.xyz)) / max(light_right_ext.w, 1e-3), 0.0, 1.0);
		return;
	}
	const int last = int(light_origin.w);
	const ivec2 point = min(ivec2(gl_InstanceIndex % patches, gl_InstanceIndex / patches) * CAUSTICS_PATCH_QUADS + corner, ivec2(last));
	vec2 xz = (vec2(point) / float(last) - 0.5) * ocean_domain.xy * CAUSTICS_TILE_MARGIN;
	float h = sample_h(xz);

	vec2 height_texel_size = ocean_domain.xy / max(ocean_domain.zw - vec2(1.0), vec2(1.0));
	float e = min(height_texel_size.x, height_texel_size.y) * 0.5;
	float hx1 = sample_h(xz + vec2(e, 0.0));
	float hx0 = sample_h(xz - vec2(e, 0.0));
	float hz1 = sample_h(xz + vec2(0.0, e));
	float hz0 = sample_h(xz - vec2(0.0, e));
	vec3 n = normalize(vec3(hx0 - hx1, 2.0 * e, hz0 - hz1));

	vec3 origin = light_origin.xyz;
	vec3 world_pos = origin + vec3(xz.x, h, xz.y);
	vec3 lin = normalize(sun_dir_ior.xyz);
	vec3 r = refract(lin, n, 1.0 / max(sun_dir_ior.w, 1.001));
	// Photon position after traveling a fixed reference distance along its
	// refracted path -- the standard practical caustic-map approximation
	// (one reference depth for the whole map, not a true per-receiver
	// intersection). Real caustic sharpness does vary with receiver depth in
	// reality too; this is the same tradeoff every real-time caustic-map
	// implementation makes.
	vec3 ref_point = world_pos + r * light_up_refdepth.w;

	vec3 light_right = light_right_ext.xyz;
	vec3 light_up = light_up_refdepth.xyz;
	float half_extent = max(light_right_ext.w, 1e-3);
	float lu = dot(ref_point - origin, light_right) / half_extent;
	float lv = dot(ref_point - origin, light_up) / half_extent;

	v_flat_xz = xz;
	v_mode = 0;
	gl_Position = vec4(lu, lv, 0.0, 1.0);
}

#[fragment]
#version 450

layout(set = 0, binding = 0, std140) uniform Params {
	vec4 sun_dir_ior;
	vec4 light_right_ext;
	vec4 light_up_refdepth;
	vec4 ripple_domain;
	vec4 ocean_domain;
	vec4 viewport_wh;
	vec4 light_origin;
};

layout(set = 0, binding = 1) uniform sampler2D ripple_height_tex;
layout(set = 0, binding = 2) uniform sampler2D ocean_height_tex;
// Still-water depth over the ripple domain (see water_inc.glsl): light only
// passes through water, and the ocean chop fades out over the shallows the
// same way the rendered surface does.
layout(set = 0, binding = 3) uniform sampler2D cell_depth_tex;

float depth_at(vec2 xz) {
	vec2 uv = xz / ripple_domain.xy + 0.5;
	// ripple_domain.z: +1 per-cell depth is set, +2 the water carries on past
	// the grid (rendered out there: render_extent).
	bool has_depth = mod(ripple_domain.z, 2.0) > 0.5;
	bool outside = any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0)));
	if (outside && ripple_domain.z < 1.5) {
		return 0.0; // the water ends at the grid (a pool's walls, a lake's banks)
	}
	if (outside && !has_depth) {
		return 1e6; // open water
	}
	// Per-cell depth carries on past the grid edge (the map spans a little
	// more than one ocean tile, see _rt_build_caustics_grid), the same way
	// the surface material treats it.
	return texture(cell_depth_tex, clamp(uv, vec2(0.0), vec2(1.0))).r;
}

// The rendered chop fades out over shallow_fade_depth so it can't cut
// through the sand, but the waves still arrive there: the light keeps
// focusing into caustics right up to the shore, fading only over the last
// 30 cm.
float ocean_fade(vec2 xz) {
	return smoothstep(0.0, min(max(ripple_domain.w, 1e-3), 0.3), depth_at(xz));
}

// The foam on the surface (whitecaps in the ocean's rest coordinates, shore foam on the ripple grid): bubbles send
// most of the sun back up, so the bed under a foam patch is in its soft shade (docs/ideas/water.md, "Foam shade").
layout(set = 0, binding = 4) uniform sampler2D ocean_foam_tex;
layout(set = 0, binding = 5) uniform sampler2D shore_foam_tex;
// viewport_wh.z: of the sun a full foam cover stops (reflected back up and scattered sideways; PhysXWaterSurface3D's
// foam_shade, 0.8): whitewater's albedo is 0.5 to 0.6 (Whitlock et al. 1982; Koepke 1984) and the bubble layer
// scatters most of the rest out of the beam.

layout(location = 0) in vec2 v_flat_xz;
layout(location = 1) flat in int v_mode;

layout(location = 0) out vec4 out_color;

// Cubic B-spline height (Sigg and Hadwiger, GPU Gems 2 ch. 20: four bilinear taps). Bilinear heights have
// slopes constant over each texel, which focus the light onto the texel edges as a square grid.
float ocean_h_cubic(vec2 uv) {
	vec2 res = max(ocean_domain.zw, vec2(1.0));
	vec2 p = uv * res - 0.5;
	vec2 i = floor(p);
	vec2 f = p - i;
	vec2 f2 = f * f;
	vec2 f3 = f2 * f;
	vec2 w0 = (1.0 - 3.0 * f + 3.0 * f2 - f3) / 6.0;
	vec2 w1 = (4.0 - 6.0 * f2 + 3.0 * f3) / 6.0;
	vec2 w2 = (1.0 + 3.0 * f + 3.0 * f2 - 3.0 * f3) / 6.0;
	vec2 w3 = f3 / 6.0;
	vec2 g0 = w0 + w1;
	vec2 g1 = w2 + w3;
	vec2 h0 = (i - 0.5 + w1 / g0) / res;
	vec2 h1 = (i + 1.5 + w3 / g1) / res;
	return g0.y * (g0.x * texture(ocean_height_tex, vec2(h0.x, h0.y)).r + g1.x * texture(ocean_height_tex, vec2(h1.x, h0.y)).r) +
			g1.y * (g0.x * texture(ocean_height_tex, vec2(h0.x, h1.y)).r + g1.x * texture(ocean_height_tex, vec2(h1.x, h1.y)).r);
}

float sample_h(vec2 world_xz) {
	vec2 uv_r = world_xz / ripple_domain.xy + 0.5;
	uv_r = 1.0 - abs(mod(uv_r, 2.0) - 1.0);
	vec2 uv_o = (world_xz + light_origin.xz) / ocean_domain.xy + 0.5; // repeat sampler; the ocean is anchored to the world, xz to the map's centre
	return texture(ripple_height_tex, uv_r).r + ocean_h_cubic(uv_o) * ocean_fade(world_xz);
}

vec2 project_refracted_point(vec2 xz, out float incidence) {
	vec2 texel_size = ocean_domain.xy / max(ocean_domain.zw - vec2(1.0), vec2(1.0));
	float e = min(texel_size.x, texel_size.y) * 0.5;
	float h = sample_h(xz);
	float hx1 = sample_h(xz + vec2(e, 0.0));
	float hx0 = sample_h(xz - vec2(e, 0.0));
	float hz1 = sample_h(xz + vec2(0.0, e));
	float hz0 = sample_h(xz - vec2(0.0, e));
	vec3 n = normalize(vec3(hx0 - hx1, 2.0 * e, hz0 - hz1));
	vec3 origin = light_origin.xyz;
	vec3 world_pos = origin + vec3(xz.x, h, xz.y);
	vec3 lin = normalize(sun_dir_ior.xyz);
	vec3 refracted = refract(lin, n, 1.0 / max(sun_dir_ior.w, 1.001));
	incidence = max(dot(-lin, n), 0.0);
	vec3 ref_point = world_pos + refracted * light_up_refdepth.w;
	return vec2(dot(ref_point - origin, light_right_ext.xyz),
			dot(ref_point - origin, light_up_refdepth.xyz));
}

float wet_at(vec2 xz) {
	return clamp(depth_at(xz) * 20.0, 0.0, 1.0);
}

void main() {
	if (v_mode == 2) {
		out_color = vec4(0.0, 0.0, 0.0, 1.0);
		return;
	}
	if (v_mode == 1) {
		out_color = vec4(0.0, wet_at(v_flat_xz), 0.0, 0.0);
		return;
	}
	vec2 source_dx = dFdx(v_flat_xz);
	vec2 source_dy = dFdy(v_flat_xz);
	float incidence; // unused: the receivers' own sun light carries the surface's transmission
	vec2 refracted = project_refracted_point(v_flat_xz, incidence);
	vec2 refracted_dx = dFdx(refracted);
	vec2 refracted_dy = dFdy(refracted);

	float source_area = abs(source_dx.x * source_dy.y - source_dx.y * source_dy.x);
	float refracted_area = abs(refracted_dx.x * refracted_dy.y - refracted_dx.y * refracted_dy.x);
	float flat_projection_area = abs(light_right_ext.x * light_up_refdepth.z -
			light_right_ext.z * light_up_refdepth.x);
	float concentration = flat_projection_area * source_area / max(refracted_area, 1e-9);
	// Physical: the sun's irradiance at the reference depth over what a flat surface would let through there
	// (1 = even light, 0 = none reaches, far above 1 at a focus), summed over every part of the surface that
	// lands on the texel (additive blending), so where folds overlap their light adds. Held below 64 (a
	// half float's precision there is still a few percent). Receivers read R + (1 - G): the dry share of a texel
	// is lit evenly.
	vec2 uv_o = (v_flat_xz + light_origin.xz) / ocean_domain.xy + 0.5;
	vec2 uv_r = v_flat_xz / ripple_domain.xy + 0.5;
	// The cover the surface draws from each field (its smoothstep, and for the swash's foam the open lace that
	// physx_water_surface_3d's shore_foam_at draws: 0.5 g^2 + 0.1 g), not the raw amount.
	float foam = smoothstep(0.0, 1.0, texture(ocean_foam_tex, uv_o).r) * ocean_fade(v_flat_xz);
	if (all(greaterThanEqual(uv_r, vec2(0.0))) && all(lessThanEqual(uv_r, vec2(1.0)))) {
		float g = smoothstep(0.0, 1.0, texture(shore_foam_tex, uv_r).r);
		foam = max(foam, 0.5 * g * g + 0.1 * g);
	}
	float through = 1.0 - viewport_wh.z * clamp(foam, 0.0, 1.0);
	out_color = vec4(min(concentration, 64.0) * through * wet_at(v_flat_xz), 0.0, 0.0, 0.0);
}
