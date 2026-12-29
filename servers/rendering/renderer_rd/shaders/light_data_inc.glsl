#define LIGHT_BAKE_DISABLED 0
#define LIGHT_BAKE_STATIC 1
#define LIGHT_BAKE_DYNAMIC 2

struct LightData { //this structure needs to be as packed as possible
	vec3 position;
	float inv_radius;

	vec3 direction;
	float size;

	vec3 color;
	float attenuation;

	mediump vec3 area_width; // omni and spot lights: their smoke shadow's rotation (smoke_shadow_lamps_inc.glsl)
	float cone_attenuation; // area lights: 1 / (range + diagonal/2)

	mediump vec3 area_height; // omni and spot lights: their smoke shadow's cone scale, row + 1 and fade
	float cone_angle; // area lights: max mipmaps

	float specular_amount;
	float shadow_opacity;
	float shadow_near_scale; // spot lights: how much farther than LAMP_SHADOW_NEAR their map starts, 1 or more
	float pad;

	vec4 atlas_rect; // rect in the shadow atlas
	mat4 shadow_matrix;
	float shadow_bias;
	float shadow_normal_bias;
	float transmittance_bias;
	float soft_shadow_size; // for spot, it's the size in uv coordinates of the light, for omni it's the span angle
	float soft_shadow_scale; // scales the shadow kernel for blurrier shadows
	uint mask;
	float volumetric_fog_energy;
	uint bake_mode;
	vec4 projector_rect; //projector rect in srgb decal atlas
};

#define REFLECTION_AMBIENT_DISABLED 0
#define REFLECTION_AMBIENT_ENVIRONMENT 1
#define REFLECTION_AMBIENT_COLOR 2

struct ReflectionData {
	vec3 box_extents;
	float index;
	vec3 box_offset;
	uint mask;
	vec3 ambient; // ambient color
	float intensity;
	float blend_distance;
	bool exterior;
	bool box_project;
	uint ambient_mode;
	float exposure_normalization;
	float pad0;
	float pad1;
	float pad2;
	//0-8 is intensity,8-9 is ambient, mode
	mat4 local_matrix; // up to here for spot and omni, rest is for directional
	// notes: for ambientblend, use distance to edge to blend between already existing global environment
};

struct DirectionalLightData {
	vec3 direction;
	float energy; // needs to be highp to avoid NaNs being created with high energy values (i.e. when using physical light units and over-exposing the image)
	vec3 color;
	float size;
	float specular;
	uint mask;
	float softshadow_angle; // The tangent of the angular radius (0: no size).
	float soft_shadow_scale;
	uint blend_splits; // Bit 0: on. The rest: where the cascades lie in the shadow atlas (sun_visibility_off_screen()).
	float shadow_opacity;
	float fade_from;
	float fade_to;
	uvec2 pad; // the volume shadow's medium: x albedo, y anisotropy (float bits)
	uint bake_mode;
	float volumetric_fog_energy;
	vec4 shadow_bias;
	vec4 shadow_normal_bias;
	vec4 shadow_transmittance_bias;
	vec4 shadow_z_range;
	vec4 shadow_soft_reach; // How far from a receiver, in metres, a sized sun's blockers are looked for.
	vec4 shadow_split_offsets;
	mat4 shadow_matrix1;
	mat4 shadow_matrix2;
	mat4 shadow_matrix3;
	mat4 shadow_matrix4;
	vec2 uv_scale1;
	vec2 uv_scale2;
	vec2 uv_scale3;
	vec2 uv_scale4;
	vec4 projector_rect; // In the sRGB decal atlas; zero without a projector.
	vec4 projector_u; // dot(vec4(view-space vertex, 1.0), projector_u) is the projector's u.
	vec4 projector_v;
	// The volume shadow (a volumetric shadow map, see LightStorage::VolumeShadow): view space -> its u, v, depth.
	vec4 volume_shadow_u; // all zero without one
	vec4 volume_shadow_v;
	vec4 volume_shadow_w;
	// The particle smoke shadow (see LightStorage::SmokeShadow): view space -> its u, v, depth; params x mode
	// (1 one layer, 2 Fourier), y depth range in metres.
	vec4 smoke_shadow_u; // all zero without one
	vec4 smoke_shadow_v;
	vec4 smoke_shadow_w;
	vec4 smoke_shadow_params;
};

// The gas's light onto the surfaces around it (a mipmapped voxel grid of the light it scatters and its opacity, see
// LightStorage::GasGlow): view space -> its u, v and w, and its medium.
struct GasGlowData {
	vec4 u; // all zero without one
	vec4 v;
	vec4 w;
	vec4 medium; // x: single-scattering albedo, y: anisotropy
};
