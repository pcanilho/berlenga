// Visibility resolve (docs/ideas/visibility-buffer.md, phase 2): the colour pass of a material's static opaque
// surfaces as one full-screen triangle per material instead of their triangles. Each pixel reads its triangle from
// the visibility IDs (the prepass's MODE_VISIBILITY_IDS), pulls the triangle's three vertices from the mesh buffers
// as the input assembler would (programmable vertex pulling), runs the vertex stage body on each, interpolates its
// outputs with perspective-correct barycentrics at the pixel centre and runs the fragment stage as the forward draw.
//
// Derivatives: a 2x2 quad shades each distinct triangle of this material it covers once, all four lanes evaluating
// that triangle's plane (so helper lanes extrapolate it as raster's helpers do); each lane keeps its own triangle's
// result. A quad inside one triangle shades once. Lanes of other materials or of no geometry take part as helpers would
// and discard at the end, once every derivative is taken.
//
// Included at the end of the fragment stage (MODE_VISIBILITY_RESOLVE), after the material's globals.

#extension GL_EXT_buffer_reference : require
#extension GL_EXT_buffer_reference_uvec2 : require
#extension GL_KHR_shader_subgroup_quad : require

layout(set = 1, binding = 54) uniform utexture2D visibility_ids_texture;

// One per instance data index (the IDs' x low 24 bits minus 1); see RenderForwardClustered::_visibility_resolve_fill().
struct VisibilityResolveAttribute {
	uvec2 address; // 0: not supplied, the input assembler's default for the location
	uint offset; // bytes, the buffer's offset plus the attribute's
	uint stride_format; // stride in the low 16 bits, VISIBILITY_RESOLVE_FORMAT_* above
};

struct VisibilityResolveElement {
	uint material; // the resolve draw's key (push constant instance_index), 0: drawn forward
	uint index_format; // 0: none (vertex i = 3 primitive + corner), 1: 16 bit, 2: 32 bit
	uvec2 index_address;
	uint uv_offset; // the forward draw's push constant uv_offset
	uint pad0;
	uint pad1;
	uint pad2;
	VisibilityResolveAttribute attributes[10]; // locations 0-9: vertex, normal/tangent, tangent, color, uv, uv2, custom0-3
};

layout(set = 1, binding = 55, std430) restrict readonly buffer VisibilityResolveElements {
	VisibilityResolveElement data[];
}
visibility_resolve_elements;

layout(buffer_reference, std430, buffer_reference_align = 4) readonly buffer VisibilityResolveWords {
	uint v[];
};

#define VISIBILITY_RESOLVE_FORMAT_R32G32B32_SFLOAT 0u
#define VISIBILITY_RESOLVE_FORMAT_R32G32_SFLOAT 1u
#define VISIBILITY_RESOLVE_FORMAT_R32G32B32A32_SFLOAT 2u
#define VISIBILITY_RESOLVE_FORMAT_R16G16B16A16_UNORM 3u
#define VISIBILITY_RESOLVE_FORMAT_R16G16_UNORM 4u
#define VISIBILITY_RESOLVE_FORMAT_R8G8B8A8_UNORM 5u
#define VISIBILITY_RESOLVE_FORMAT_R8G8B8A8_SNORM 6u
#define VISIBILITY_RESOLVE_FORMAT_R16G16_SFLOAT 7u
#define VISIBILITY_RESOLVE_FORMAT_R16G16B16A16_SFLOAT 8u
#define VISIBILITY_RESOLVE_FORMAT_R32_SFLOAT 9u
#define VISIBILITY_RESOLVE_FORMAT_R32G32_SFLOAT_AS_4 10u

// The default buffers the forward draw binds for a location the surface lacks (MeshStorage::mesh_default_rd_buffers),
// as the input assembler expands them to vec4.
vec4 visibility_resolve_default(uint p_location) {
	switch (p_location) {
		case 0u:
			return vec4(0.0, 0.0, 0.0, 1.0);
		case 1u:
			return vec4(1.0, 0.0, 0.0, 1.0);
		case 2u:
			return vec4(1.0, 0.0, 0.0, 0.0);
		case 3u:
			return vec4(1.0);
		case 4u:
		case 5u:
			return vec4(0.0, 0.0, 0.0, 1.0);
		default:
			return vec4(0.0);
	}
}

float visibility_resolve_unorm16(uint p_word, uint p_shift) {
	return float((p_word >> p_shift) & 0xFFFFu) / 65535.0;
}

// The vec4 the input assembler gives location p_location for vertex p_vertex.
vec4 visibility_resolve_fetch(VisibilityResolveElement p_element, uint p_location, uint p_vertex) {
	VisibilityResolveAttribute a = p_element.attributes[p_location];
	if (a.address == uvec2(0u)) {
		return visibility_resolve_default(p_location);
	}
	uint byte_offset = a.offset + p_vertex * (a.stride_format & 0xFFFFu);
	// Offsets and strides of Godot's vertex formats are multiples of 4.
	VisibilityResolveWords w = VisibilityResolveWords(a.address);
	uint i = byte_offset >> 2u;
	switch (a.stride_format >> 16u) {
		case VISIBILITY_RESOLVE_FORMAT_R32G32B32_SFLOAT:
			return vec4(uintBitsToFloat(w.v[i]), uintBitsToFloat(w.v[i + 1u]), uintBitsToFloat(w.v[i + 2u]), 1.0);
		case VISIBILITY_RESOLVE_FORMAT_R32G32_SFLOAT:
			return vec4(uintBitsToFloat(w.v[i]), uintBitsToFloat(w.v[i + 1u]), 0.0, 1.0);
		case VISIBILITY_RESOLVE_FORMAT_R32G32B32A32_SFLOAT:
			return vec4(uintBitsToFloat(w.v[i]), uintBitsToFloat(w.v[i + 1u]), uintBitsToFloat(w.v[i + 2u]), uintBitsToFloat(w.v[i + 3u]));
		case VISIBILITY_RESOLVE_FORMAT_R16G16B16A16_UNORM: {
			uint w0 = w.v[i];
			uint w1 = w.v[i + 1u];
			return vec4(visibility_resolve_unorm16(w0, 0u), visibility_resolve_unorm16(w0, 16u), visibility_resolve_unorm16(w1, 0u), visibility_resolve_unorm16(w1, 16u));
		}
		case VISIBILITY_RESOLVE_FORMAT_R16G16_UNORM: {
			uint w0 = w.v[i];
			return vec4(visibility_resolve_unorm16(w0, 0u), visibility_resolve_unorm16(w0, 16u), 0.0, 1.0);
		}
		case VISIBILITY_RESOLVE_FORMAT_R8G8B8A8_UNORM:
			return unpackUnorm4x8(w.v[i]);
		case VISIBILITY_RESOLVE_FORMAT_R8G8B8A8_SNORM:
			return unpackSnorm4x8(w.v[i]);
		case VISIBILITY_RESOLVE_FORMAT_R16G16_SFLOAT:
			return vec4(unpackHalf2x16(w.v[i]), 0.0, 1.0);
		case VISIBILITY_RESOLVE_FORMAT_R16G16B16A16_SFLOAT:
			return vec4(unpackHalf2x16(w.v[i]), unpackHalf2x16(w.v[i + 1u]));
		case VISIBILITY_RESOLVE_FORMAT_R32_SFLOAT:
			return vec4(uintBitsToFloat(w.v[i]), 0.0, 0.0, 1.0);
		default:
			return visibility_resolve_default(p_location);
	}
}

uint visibility_resolve_vertex_index(VisibilityResolveElement p_element, uint p_primitive, uint p_corner) {
	uint k = p_primitive * 3u + p_corner;
	if (p_element.index_format == 1u) {
		uint word = VisibilityResolveWords(p_element.index_address).v[k >> 1u];
		return (k & 1u) != 0u ? (word >> 16u) : (word & 0xFFFFu);
	} else if (p_element.index_format == 2u) {
		return VisibilityResolveWords(p_element.index_address).v[k];
	}
	return k;
}

// The vertex stage's code, its globals mapped onto the resolve's (the fragment stage defines these as macros).
#undef projection_matrix
#undef inv_projection_matrix
#undef global_time
#undef global_prev_time
#undef global_previous_frame
#define global_time vs_global_time
#define global_prev_time vs_global_prev_time
#define global_previous_frame vs_global_previous_frame

// The forward draw's push constants, per element here (draw_call.instance_index is the resolve's material key).
struct VisibilityResolveDrawCall {
	uint instance_index;
	uint uv_offset;
	uint multimesh_motion_vectors_current_offset;
	uint multimesh_motion_vectors_previous_offset;
	uint assembly; // resolved surfaces are never mesh parts: 0
	uint assembly_band_base;
	uint assembly_band_parts;
};
VisibilityResolveDrawCall visibility_resolve_draw_call;
#define draw_call visibility_resolve_draw_call

#include "scene_forward_clustered_vertex_inc.glsl"

#undef draw_call
#undef global_time
#undef global_prev_time
#undef global_previous_frame
#define global_time scene_data_block.data.time
#define global_prev_time scene_data_block.prev_data.time
#define global_previous_frame false
#define projection_matrix scene_data.projection_matrix
#define inv_projection_matrix scene_data.inv_projection_matrix

// Runs the vertex stage on the three corners of p_primitive and sets the fragment stage's inputs at this pixel.
void visibility_resolve_triangle(uint p_instance, uint p_primitive, vec2 p_frag_xy) {
	VisibilityResolveElement element = visibility_resolve_elements.data[p_instance];
	visibility_resolve_draw_call.instance_index = p_instance;
	visibility_resolve_draw_call.uv_offset = element.uv_offset;
	visibility_resolve_draw_call.multimesh_motion_vectors_current_offset = 0u;
	visibility_resolve_draw_call.multimesh_motion_vectors_previous_offset = 0u;
	visibility_resolve_draw_call.assembly = 0u;
	visibility_resolve_draw_call.assembly_band_base = 0u;
	visibility_resolve_draw_call.assembly_band_parts = 0u;

	vec4 clip[3];
	vec3 c_vertex[3];
#ifdef NORMAL_USED
	vec3 c_normal[3];
#endif
#if defined(COLOR_USED)
	vec4 c_color[3];
#endif
#ifdef UV_USED
	vec2 c_uv[3];
#endif
#if defined(UV2_USED) || defined(USE_LIGHTMAP)
	vec2 c_uv2[3];
#endif
#ifdef TANGENT_USED
	vec3 c_tangent[3];
	vec3 c_binormal[3];
#endif
#ifdef MOTION_VECTORS
	vec4 c_screen[3];
	vec4 c_prev_screen[3];
#endif
	uint c_instance = 0u;
	SHADER_LOOP_DONT_UNROLL for (uint c = 0u; c < 3u; c++) { // one copy of vertex() in the code, not three
		uint vertex = visibility_resolve_vertex_index(element, p_primitive, c);
		vs_vertex_index = int(vertex);
		vertex_angle_attrib = visibility_resolve_fetch(element, 0u, vertex);
#if defined(NORMAL_USED) || defined(TANGENT_USED)
		axis_tangent_attrib = visibility_resolve_fetch(element, 1u, vertex);
#endif
#ifdef MOTION_VECTORS
		// Resolved surfaces are never skinned or blended: the previous vertex is the same one (as the raster vertex
		// format binds it).
		previous_vertex_attrib = vertex_angle_attrib;
#if defined(NORMAL_USED) || defined(TANGENT_USED)
		previous_normal_attrib = axis_tangent_attrib;
#endif
#endif
#if defined(COLOR_USED)
		color_attrib = visibility_resolve_fetch(element, 3u, vertex);
#endif
#ifdef UV_USED
		uv_attrib = visibility_resolve_fetch(element, 4u, vertex).xy;
#endif
#if defined(UV2_USED) || defined(USE_LIGHTMAP) || defined(MODE_RENDER_MATERIAL)
		uv2_attrib = visibility_resolve_fetch(element, 5u, vertex).xy;
#endif
#if defined(CUSTOM0_USED)
		custom0_attrib = visibility_resolve_fetch(element, 6u, vertex);
#endif
#if defined(CUSTOM1_USED)
		custom1_attrib = visibility_resolve_fetch(element, 7u, vertex);
#endif
#if defined(CUSTOM2_USED)
		custom2_attrib = visibility_resolve_fetch(element, 8u, vertex);
#endif
#if defined(CUSTOM3_USED)
		custom3_attrib = visibility_resolve_fetch(element, 9u, vertex);
#endif
		vertex_stage_main();
		clip[c] = vs_position;
		c_vertex[c] = vertex_interp;
#ifdef NORMAL_USED
		c_normal[c] = normal_interp;
#endif
#if defined(COLOR_USED)
		c_color[c] = color_interp;
#endif
#ifdef UV_USED
		c_uv[c] = uv_interp;
#endif
#if defined(UV2_USED) || defined(USE_LIGHTMAP)
		c_uv2[c] = uv2_interp;
#endif
#ifdef TANGENT_USED
		c_tangent[c] = tangent_interp;
		c_binormal[c] = binormal_interp;
#endif
#ifdef MOTION_VECTORS
		c_screen[c] = screen_position;
		c_prev_screen[c] = prev_screen_position;
#endif
		if (c == 0u) {
			c_instance = instance_index_interp; // flat: the provoking (first) vertex's
		}
#ifdef VISIBILITY_RESOLVE_VARYINGS_SAVE
		VISIBILITY_RESOLVE_VARYINGS_SAVE(c)
#endif
	}

	// Perspective-correct barycentrics of the pixel centre from the corners' clip positions (homogeneous 2D
	// rasterization, Olano and Greer 1997): solve sum(b_i * (x_i, y_i, w_i)) ~ (ndc.x, ndc.y, 1). Valid when a corner
	// is behind the eye, as clipping would leave it.
	// frag_coord_scale: 1, or with dynamic resolution the render size's part to the view (the scene shader's screen_uv).
	vec2 ndc = p_frag_xy * implementation_data.frag_coord_scale * scene_data_block.data.screen_pixel_size * 2.0 - 1.0;
	mat3 m = mat3(clip[0].xyw, clip[1].xyw, clip[2].xyw);
	vec3 l = inverse(m) * vec3(ndc, 1.0);
	vec3 b = l / (l.x + l.y + l.z);

	vertex_interp = b.x * c_vertex[0] + b.y * c_vertex[1] + b.z * c_vertex[2];
#ifdef NORMAL_USED
	normal_interp = b.x * c_normal[0] + b.y * c_normal[1] + b.z * c_normal[2];
#endif
#if defined(COLOR_USED)
	color_interp = b.x * c_color[0] + b.y * c_color[1] + b.z * c_color[2];
#endif
#ifdef UV_USED
	uv_interp = b.x * c_uv[0] + b.y * c_uv[1] + b.z * c_uv[2];
#endif
#if defined(UV2_USED) || defined(USE_LIGHTMAP)
	uv2_interp = b.x * c_uv2[0] + b.y * c_uv2[1] + b.z * c_uv2[2];
#endif
#ifdef TANGENT_USED
	tangent_interp = b.x * c_tangent[0] + b.y * c_tangent[1] + b.z * c_tangent[2];
	binormal_interp = b.x * c_binormal[0] + b.y * c_binormal[1] + b.z * c_binormal[2];
#endif
#ifdef MOTION_VECTORS
	screen_position = b.x * c_screen[0] + b.y * c_screen[1] + b.z * c_screen[2];
	prev_screen_position = b.x * c_prev_screen[0] + b.y * c_prev_screen[1] + b.z * c_prev_screen[2];
#endif
	instance_index_interp = c_instance;
#ifdef VISIBILITY_RESOLVE_VARYINGS_INTERPOLATE
	VISIBILITY_RESOLVE_VARYINGS_INTERPOLATE(b)
#endif

	vec4 clip_at = b.x * clip[0] + b.y * clip[1] + b.z * clip[2];
	vs_frag_coord = vec4(p_frag_xy, clip_at.z / clip_at.w, 1.0 / clip_at.w);
	// The rasterizer's facing: the sign of the triangle's area in framebuffer space. Resolved surfaces are never
	// mirrored, so their pipelines' front face is always clockwise (render_forward_clustered.cpp, pipeline_key.front_face).
	vs_front_facing = determinant(m) > 0.0;
}

void main() {
	ivec2 pixel = ivec2(gl_FragCoord.xy);
	uvec2 id = texelFetch(usampler2D(visibility_ids_texture, SAMPLER_NEAREST_CLAMP), pixel, 0).xy;
	uint instance = (id.x & 0xFFFFFFu) - 1u;
	// A GPU-culled MultiMesh record (y bit 31) carries no full primitive: drawn forward, never here. Bit 30: a pixel the
	// software rasterizer drew (software_raster.glsl), whose normal and roughness the prepass did not write: the
	// normal-roughness resolve (MODE_RENDER_NORMAL_ROUGHNESS) takes only those.
#ifdef MODE_RENDER_NORMAL_ROUGHNESS
	bool mine = id.x != 0u && (id.y & 0xC0000000u) == 0x40000000u && visibility_resolve_elements.data[instance].material == draw_call.instance_index;
#else
	bool mine = id.x != 0u && (id.y & 0x80000000u) == 0u && visibility_resolve_elements.data[instance].material == draw_call.instance_index;
#endif
	uvec2 key = mine ? uvec2(instance, id.y & 0x3FFFFFFFu) : uvec2(0xFFFFFFFFu);

	uvec2 quad_keys[4];
	quad_keys[0] = subgroupQuadBroadcast(key, 0u);
	quad_keys[1] = subgroupQuadBroadcast(key, 1u);
	quad_keys[2] = subgroupQuadBroadcast(key, 2u);
	quad_keys[3] = subgroupQuadBroadcast(key, 3u);
	if (quad_keys[0].x == 0xFFFFFFFFu && quad_keys[1].x == 0xFFFFFFFFu && quad_keys[2].x == 0xFFFFFFFFu && quad_keys[3].x == 0xFFFFFFFFu) {
		discard; // the whole quad: no derivative needs it
	}
#if defined(MODE_RENDER_NORMAL_ROUGHNESS)
	vec4 own_normal_roughness = vec4(0.0);
#elif defined(MODE_SEPARATE_SPECULAR)
	vec4 own_diffuse = vec4(0.0);
	vec4 own_specular = vec4(0.0);
#else
	vec4 own_color = vec4(0.0);
#endif
#ifdef MOTION_VECTORS
	vec4 own_motion = vec4(0.0);
#endif
	SHADER_LOOP_DONT_UNROLL for (uint q = 0u; q < 4u; q++) { // one copy of fragment() in the code, not four
		uvec2 k = quad_keys[q];
		bool skip = k.x == 0xFFFFFFFFu;
		for (uint p = 0u; p < q; p++) {
			skip = skip || all(equal(quad_keys[p], k));
		}
		if (skip) {
			continue; // quad-uniform: every lane of the quad has the same keys
		}
		visibility_resolve_triangle(k.x, k.y, gl_FragCoord.xy);
		fragment_shader(scene_data_block.data);
		if (all(equal(k, key))) {
#if defined(MODE_RENDER_NORMAL_ROUGHNESS)
			own_normal_roughness = normal_roughness_output_buffer;
#elif defined(MODE_SEPARATE_SPECULAR)
			own_diffuse = diffuse_buffer;
			own_specular = specular_buffer;
#else
			own_color = frag_color;
#endif
#ifdef MOTION_VECTORS
			own_motion = motion_vector;
#endif
		}
	}
	if (!mine) {
		discard; // another material's pixel: it only lent its lane to the quad's derivatives
	}
#if defined(MODE_RENDER_NORMAL_ROUGHNESS)
	normal_roughness_output_buffer = own_normal_roughness;
#elif defined(MODE_SEPARATE_SPECULAR)
	diffuse_buffer = own_diffuse;
	specular_buffer = own_specular;
#else
	frag_color = own_color;
#endif
#ifdef MOTION_VECTORS
	motion_vector = own_motion;
#endif
}
