/**************************************************************************/
/*  render_raytracing.h                                                   */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

#pragma once

#include "core/math/transform_3d.h"
#include "core/string/string_name.h"
#include "core/templates/a_hash_map.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/templates/local_vector.h"
#include "core/templates/rid_owner.h"
#include "core/templates/vector.h"
#include "servers/rendering/renderer_rd/bindless_block.h"
#include "servers/rendering/renderer_rd/forward_clustered/render_raytracing_build_budget.h"
#include "servers/rendering/renderer_rd/forward_clustered/render_raytracing_material_hold.h"
#include "servers/rendering/renderer_rd/forward_clustered/render_raytracing_capture.h"
#include "servers/rendering/renderer_rd/forward_clustered/render_raytracing_clusters.h"
#include "servers/rendering/renderer_rd/forward_clustered/render_raytracing_debug.h"
#include "servers/rendering/renderer_rd/forward_clustered/render_raytracing_plan.h"
#include "servers/rendering/renderer_rd/forward_clustered/render_raytracing_scheduler.h"
#include "servers/rendering/renderer_rd/forward_clustered/render_raytracing_sun_clearance.h"
#include "servers/rendering/renderer_rd/forward_clustered/render_raytracing_tet_cage.h"
#include "servers/rendering/renderer_rd/forward_clustered/render_raytracing_validation.h" // IWYU pragma: keep. Class layout depends on RT_VALIDATION_ENABLED.
#include "servers/rendering/renderer_rd/shaders/raytracing/capture_bounds.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/raytracing/capture_ease.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/raytracing/emissive_pool.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/raytracing/multimesh_merge.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/raytracing/multimesh_tlas_records.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/raytracing/opacity_micromap.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/raytracing/plant_poses.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/raytracing/raytracing_path_sort.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/raytracing/raytracing_rr_guide_flatten.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/raytracing/raytracing_sky_composite.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/raytracing/raytracing_volume_majorants.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/raytracing/rest_patch_bake.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/raytracing/rest_records_compact.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/raytracing/sky_importance.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/raytracing/swept_spheres.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/raytracing/tet_cage_transforms.glsl.gen.h"
#include "servers/rendering/renderer_rd/storage_rd/texture_storage.h"
#include "servers/rendering/rendering_device.h"
#include "servers/rendering/rendering_server_types.h"

#define RB_TEX_RAYTRACING SNAME("raytracing")
#define RB_TEX_RT_DEPTH SNAME("rt_depth")
#define RB_TEX_RT_MEDIUM SNAME("rt_medium")
#define RB_TEX_RT_SKY SNAME("rt_sky")
#define RB_TEX_RT_SKY_WEIGHT SNAME("rt_sky_weight")
#define RB_TEX_RT_SKY_MASK SNAME("rt_sky_mask")
#define RB_TEX_RT_SKY_MASK_SOURCE SNAME("rt_sky_mask_source")

#define RB_SCOPE_RT_TIMING SNAME("rt_timing")
#define RB_TEX_RT_TIMING SNAME("ticks")

#define RB_SCOPE_DLSS_RR SNAME("dlss_rr")
#define RB_TEX_DLSS_RR_DIFFUSE_ALBEDO SNAME("diffuse_albedo")
#define RB_TEX_DLSS_RR_SPECULAR_ALBEDO SNAME("specular_albedo")
#define RB_TEX_DLSS_RR_NORMAL_ROUGHNESS SNAME("normal_roughness")
#define RB_TEX_DLSS_RR_SPECULAR_MOTION_VECTORS SNAME("specular_motion_vectors")

// The ray-traced GI tier (docs/ideas/raster-selective-rt-tier.md): the gather's raw samples and the denoiser's
// images, all at the gather's (block) resolution. RGBA16F.
#define RB_SCOPE_RT_GI SNAME("rt_gi")
#define RB_TEX_RT_GI_RAW_RADIANCE SNAME("raw_radiance")
#define RB_TEX_RT_GI_RAW_DIRECTION SNAME("raw_direction")
#define RB_TEX_RT_GI_HISTORY_0A SNAME("history_0a") // L0 radiance SH (rgb), history length
#define RB_TEX_RT_GI_HISTORY_1A SNAME("history_1a") // luma L1 SH (xyz), the surface plane's offset from the camera
#define RB_TEX_RT_GI_HISTORY_0B SNAME("history_0b")
#define RB_TEX_RT_GI_HISTORY_1B SNAME("history_1b")
#define RB_TEX_RT_GI_NORMAL_A SNAME("normal_a") // the history's surface normal, octahedral, view space
#define RB_TEX_RT_GI_NORMAL_B SNAME("normal_b")
#define RB_TEX_RT_GI_TEMP_0 SNAME("temp_0")
#define RB_TEX_RT_GI_TEMP_1 SNAME("temp_1")

class RenderDataRD;
class RenderSceneBuffersRD;
struct RTViewFrustum;

namespace RendererRD {
class MaterialStorage;
class MeshStorage;
} // namespace RendererRD

class RenderGeometryInstance;

namespace RendererSceneRenderImplementation {

class RenderForwardClustered;
class SceneShaderRaytracing;
class RTDisplacementDicer;

// Must match GLSL GeometryData (std430, 176 bytes, 8-byte alignment).
struct alignas(8) RT_GeometryData {
	uint64_t vertex_buffer_address;
	uint64_t attribute_buffer_address;
	uint64_t index_buffer_address;
	uint32_t vertex_count;
	uint32_t position_stride;
	uint32_t normal_byte_offset;
	uint32_t normal_stride;
	uint32_t tangent_byte_offset;
	uint32_t tangent_stride;
	uint32_t attribute_stride;
	uint32_t uv_byte_offset;
	uint32_t uv_scale_packed;
	uint32_t index_format;
	uint32_t primitive_count;
	uint32_t flags;
	float aabb_size_x;
	float aabb_size_y;
	float aabb_size_z;
	uint32_t color_byte_offset;
	float aabb_pos_x;
	float aabb_pos_y;
	float aabb_pos_z;
	// For deformed geometry: previous-frame position buffer used for motion vectors.
	uint32_t prev_vertex_buffer_address_lo;
	uint32_t prev_vertex_buffer_address_hi;
	uint32_t layers;
	uint32_t instance_uniforms_ofs;
	uint32_t uv2_byte_offset;
	uint32_t uv2_scale_packed;
	uint32_t instance_data_primitive_divisor;
	uint64_t instance_data_address;
	uint32_t instance_data_layout; // See rt_pack_instance_data_layout().
	uint32_t debug_state; // See RTDynamicGeometryDebug::pack().
	uint32_t material_index; // See rt_pack_material_index().
	uint32_t material_flags;
	// With RT_GEOM_FLAG_REST: byte offset from vertex_buffer_address of the rest block, the vertex() inputs of a
	// capture in the same layout as the positions and TBN before it.
	uint32_t rest_byte_offset;
	// The CUSTOM0-3 vertex attributes in the attribute buffer: bits 0-7 byte offset of the first present one, then per
	// attribute 4 bits (bit 3 present, bits 0-2 its RSE::ArrayCustomFormat). Packed by rt_pack_custom_layout().
	uint32_t custom_layout;
	// A cached LOD level built from streamed geometry pages (docs/ideas/geometry-streaming-pool.md "Step 5b"): its
	// clusters' page table (RTClusterLod::page_clusters_address), which hit shaders with RT_STREAMED_CLUSTERS read
	// the hit triangle's attributes through. 0 for everything else.
	uint64_t streamed_clusters_address;
	// A cached LOD level: its triangle table (RTClusterLod::level_triangles_address), from which emissive light
	// sampling draws the level's triangles (primitive_count is then the level's triangle count). 0: primitive_count
	// triangles from the start of the index buffer.
	uint64_t emissive_triangles_address;
};
static_assert(sizeof(RT_GeometryData) == 176, "RT_GeometryData must be 176 bytes for std430");

// Marks an absent field in RT_GeometryData::instance_data_layout.
static constexpr uint32_t RT_INSTANCE_DATA_FIELD_NONE = 0xFF;

// Packs an instance record layout: bits 0-7 stride, 8-15 color offset, 16-23 custom offset, all in floats.
// Offsets of UINT32_MAX mean the field is absent. Must match fetch_instance_field() in raytracing_hit_inc.glsl.
constexpr uint32_t rt_pack_instance_data_layout(uint32_t p_stride, uint32_t p_color_offset, uint32_t p_custom_offset) {
	return (p_stride & 0xFF) |
			((p_color_offset == UINT32_MAX ? RT_INSTANCE_DATA_FIELD_NONE : (p_color_offset & 0xFF)) << 8) |
			((p_custom_offset == UINT32_MAX ? RT_INSTANCE_DATA_FIELD_NONE : (p_custom_offset & 0xFF)) << 16);
}

// First touch this frame of a cache entry shared by viewports. Query it up front; commit only once the touch got past
// every early return, so an aborted touch can't keep a later viewport from doing the frame's work.
class RTFrameTouch {
	uint32_t &stamp;
	const uint32_t frame;

public:
	RTFrameTouch(uint32_t &r_stamp, uint32_t p_frame) :
			stamp(r_stamp), frame(p_frame) {}
	// True until a touch of this frame was committed.
	bool is_first() const { return stamp != frame; }
	// Marks the frame's work as done.
	void commit() { stamp = frame; }
};

// Per-instance motion data for velocity computation (matches GLSL InstanceMotionData, 48 bytes).
struct RT_InstanceMotionData {
	float prev_object_to_world[12]; // Previous object-to-world (mat3x4, transposed 3x4).
};
static_assert(sizeof(RT_InstanceMotionData) == 48, "RT_InstanceMotionData must be 48 bytes");

// Must match GLSL MaterialData (std430, 160 bytes). Bitfields fill from the low bit on every supported compiler,
// which test_render_raytracing.h checks; GLSL unpacks them with the accessors in raytracing_data_inc.glsl.
struct alignas(16) RT_MaterialData {
	// Bits of the bindless texture index (GLSL rt_texture_index()) in every *_texture; 0 = white.
	static constexpr uint32_t TEXTURE_INDEX_BITS = 24;

	struct {
		uint32_t index : TEXTURE_INDEX_BITS;
		uint32_t instance_transparency : 8; // 0 in RTMaterialTable; GLSL rt_entry_material() fills it from RT_GeometryData::material_index.
	} albedo_texture;
	struct {
		uint32_t index : TEXTURE_INDEX_BITS;
		uint32_t backlight_g : 8; // See rt_material_set_backlight().
	} normal_texture;
	struct { // texture_roughness, or texture_orm for ORMMaterial3D.
		uint32_t index : TEXTURE_INDEX_BITS;
		uint32_t channel : 8; // RTTextureChannel (GLSL rt_texture_channel()).
	} roughness_texture;
	struct {
		uint32_t index : TEXTURE_INDEX_BITS;
		uint32_t backlight_b : 8; // See rt_material_set_backlight().
	} emission_texture;
	float albedo_color[4];
	float emission_color[3];
	float emission_strength;
	float uv1_scale[3];
	float normal_map_depth; // Strength [0..N], default 1.0 (not Z-depth).
	float uv1_offset[3];
	struct { // BaseMaterial3D scalars in [0, 1] as unorm8 (GLSL rt_material_surface_params()), see rt_unorm8().
		uint32_t roughness : 8;
		uint32_t metallic : 8;
		uint32_t specular : 8; // Dielectric specular, default 0.5 -> F0 = 0.04.
		uint32_t backlight_r : 8; // See rt_material_set_backlight().
	} surface_params;
	// UV2 transform, fp16 (see rt_material_set_packed_uv()): identity unless triplanar or applied by the vertex stage.
	struct {
		uint32_t x : 16;
		uint32_t y : 16;
	} uv2_scale_xy;
	uint32_t flags;
	uint64_t uniform_address; // BDA for custom shader uniform buffer (0 = none).
	struct { // fp16 triplanar per-axis blend exponents, default 1.0.
		uint32_t uv1 : 16;
		uint32_t uv2 : 16;
	} blend_sharpness;
	struct { // fp16 BaseMaterial3D distance_fade_min_distance, distance_fade_max_distance.
		uint32_t min_distance : 16;
		uint32_t max_distance : 16;
	} distance_fade;
	struct {
		uint32_t proximity_fade_distance : 16; // fp16 BaseMaterial3D proximity_fade_distance.
		uint32_t clearcoat : 8; // unorm8 BaseMaterial3D clearcoat, 0 without the feature (GLSL rt_material_clearcoat()).
		uint32_t clearcoat_roughness : 8; // unorm8 BaseMaterial3D clearcoat_roughness.
	} proximity_fade_clearcoat;
	struct { // fp16, modulo 1.
		uint32_t x : 16;
		uint32_t y : 16;
	} uv2_offset_xy;
	struct { // fp16, offset modulo 1.
		uint32_t scale : 16;
		uint32_t offset : 16;
	} uv2_scale_offset_z;
	struct { // texture_metallic, or texture_orm for ORMMaterial3D.
		uint32_t index : TEXTURE_INDEX_BITS;
		uint32_t channel : 8; // RTTextureChannel (GLSL rt_texture_channel()).
	} metallic_texture;
	struct { // texture_ambient_occlusion (or texture_orm) when AO is enabled; 0 (white) otherwise.
		uint32_t index : TEXTURE_INDEX_BITS;
		uint32_t channel : 8; // RTTextureChannel (GLSL rt_texture_channel()).
	} ao_texture;
	struct {
		uint32_t emission_indirect : 16; // fp16 BaseMaterial3D emission_indirect_energy: emission weight on indirect paths.
		uint32_t transmission : 8; // unorm8 BaseMaterial3D transmission (GLSL rt_material_transmission()), 0 = none.
		uint32_t ior : 8; // Index of refraction with RT_MAT_FLAG_VOLUME, see rt_material_set_medium().
	} emission_indirect_transmission;
	// BaseMaterial3D's layer textures, 0 (white) when absent; the top bits are unused.
	struct { // texture_clearcoat: red scales clearcoat, green clearcoat_roughness.
		uint32_t index : TEXTURE_INDEX_BITS;
		uint32_t unused : 8;
	} clearcoat_texture;
	struct { // texture_backlight: added to backlight, as raster (GLSL material_backlight()).
		uint32_t index : TEXTURE_INDEX_BITS;
		uint32_t unused : 8;
	} backlight_texture;
	struct { // texture_transmission: red scales transmission.
		uint32_t index : TEXTURE_INDEX_BITS;
		uint32_t unused : 8;
	} transmission_texture;
	uint32_t medium; // Extinction of the medium behind RT_MAT_FLAG_VOLUME surfaces, see rt_material_set_medium().
	struct { // Scattering in that medium, see rt_material_set_scatter(); black albedo: none.
		uint32_t albedo_r : 8; // unorm8 single-scatter albedo, the share of extinction that scatters.
		uint32_t albedo_g : 8;
		uint32_t albedo_b : 8;
		uint32_t anisotropy : 8; // Henyey-Greenstein g, unorm8 of (g + 1) / 2.
	} scatter;
	struct { // BaseMaterial3D subsurface scattering (GLSL rt_material_subsurface()), 0 strength = none.
		uint32_t strength : 8; // unorm8 subsurface_scattering_strength.
		uint32_t skin : 1; // Skin Mode: measured skin's per-channel radii.
		// BaseMaterial3D Wetness (GLSL rt_material_wetness()), see material-wetness.md.
		uint32_t wetness_porosity : 8; // unorm8 wetness_porosity.
		uint32_t wetness_amount : 8; // unorm8 wetness_amount.
		uint32_t wetness : 1; // The feature is on.
		uint32_t wetness_from_weather : 1; // Wetness = amount times the weather map's (RT_PARAM_WETNESS_*).
		// BaseMaterial3D Snow (GLSL rt_material_snow()), see docs/ideas/snow.md; amount and slope in hair_crown_z.
		uint32_t snow : 1; // The feature is on.
		uint32_t snow_from_weather : 1; // Cover = amount times the snow map's (RT_PARAM_SNOW_*).
		// GroundSurface3D's patch (docs/ideas/ground-deform.md): turned-ground tint from RT_PARAM_GROUND_DEFORM_*.
		uint32_t ground_deform : 1;
		// The terrain round the patch: only the ground's pore water (the far lattice) from RT_PARAM_GROUND_WET_MAP.
		uint32_t ground_terrain : 1;
		// BaseMaterial3D Mud (docs/ideas/mud.md, stage 3b): a vehicle's body mud from the instance uniforms.
		uint32_t mud : 1;
	} subsurface;
	struct { // texture_subsurface_scattering: red scales the strength.
		uint32_t index : TEXTURE_INDEX_BITS;
		uint32_t wetness_canopy : 1; // BaseMaterial3D wetness_canopy: the canopy's water (RT_PARAM_RAIN_MAP) and beads.
		uint32_t snow_on_body : 1; // BaseMaterial3D snow_on_body: the body's snow from instance uniform slot 12.
		uint32_t glaze : 1; // BaseMaterial3D glaze: clear ice from freezing rain (RT_PARAM_RAIN_MAP alpha).
		uint32_t wetness_moving : 1; // BaseMaterial3D wetness_moving: slipstream and wiper from instance uniform slots 13, 14.
		uint32_t camera_cutout : 1; // The shader cuts itself round the player (material_uses_camera_cutout()).
		uint32_t ground_clod : 1; // BaseMaterial3D ground_mud_clod: the ground's tint at the instance and the mud scan.
		uint32_t wetness_body : 1; // BaseMaterial3D wetness_body: the body's water from instance uniform slot 15.
		uint32_t unused : 1;
	} subsurface_texture;
	// BaseMaterial3D Hair (RT_MAT_FLAG_HAIR), see rt_material_set_hair() and GLSL rt_material_hair().
	struct {
		uint32_t roughness : 8; // unorm8 hair_roughness: longitudinal roughness beta_m.
		uint32_t radial_roughness : 8; // unorm8 hair_radial_roughness: azimuthal roughness beta_n.
		uint32_t tilt : 8; // unorm8 of (hair_cuticle_tilt + 10) / 20, degrees.
		uint32_t direction : 2; // BaseMaterial3D::HairDirection.
		uint32_t melanin : 1; // HAIR_COLOR_MELANIN: absorption from `absorption`, else from the albedo.
		uint32_t cards : 1; // hair_cards: light passes through, no folding back.
		uint32_t standing_water : 1; // BaseMaterial3D wetness_standing_water: puddles in the relief (any material).
		uint32_t standing_relief : 3; // its wetness_standing_relief, (n + 1) * 4 mm
	} hair;
	uint32_t hair_absorption; // rt_medium_code() of the melanin absorption per fibre diameter.
	struct { // texture_hair_mask: where the surface is hair; 0 (white) = everywhere.
		uint32_t index : TEXTURE_INDEX_BITS;
		uint32_t channel : 8; // RTTextureChannel.
	} hair_mask_texture;
	struct { // fp16 hair_crown, object space.
		uint32_t x : 16;
		uint32_t y : 16;
	} hair_crown_xy;
	struct {
		uint32_t z : 16;
		uint32_t snow_amount : 8; // unorm8 BaseMaterial3D snow_amount.
		uint32_t snow_max_slope : 8; // unorm8 of snow_max_slope / 90 degrees.
	} hair_crown_z;
	// How shadow rays decide a custom shader's surface without running it (GLSL rt_material_albedo_opacity()).
	struct {
		uint32_t threshold : 16; // fp16 alpha_scissor_threshold.
		// render_mode rt_opacity_albedo with alpha scissor and nothing else that lets light through or cuts: the
		// shadow is hit group 0's alpha test (texture_albedo.a * albedo.a at UV1) against the threshold.
		uint32_t albedo : 1;
		uint32_t unused : 15;
	} shadow_opacity;
	// A thin caster (RT_MAT_BLEND_CLASS_THIN): the light it lets through, unorm10 rgb (linear), and bit 31 when known: a
	// BaseMaterial3D's from its colours, a custom shader's from its uniform rt_thin_caster_light (GLSL rt_entry_thin_light()).
	// Bit 30: times the vertex colour, with thin_light_worn at vertex alpha 0.65 and thin_light_dead at 0 (the uniforms
	// rt_thin_caster_light as a vec4 with w = 1, rt_thin_caster_light_worn and rt_thin_caster_light_dead).
	// A BaseMaterial3D has flags there instead: bit 30 of thin_light_worn, the vertex colour's alpha says nothing; bit 30 of
	// thin_light_dead, times the mean of its albedo texture.
	uint32_t thin_light;
	uint32_t thin_light_worn;
	uint32_t thin_light_dead;
};
static_assert(sizeof(RT_MaterialData) == 192, "RT_MaterialData must be 192 bytes for std430, with every bitfield struct in one uint");
static_assert(BindlessBlock::MAX_BINDLESS_TEXTURES <= (1u << RT_MaterialData::TEXTURE_INDEX_BITS), "Bindless texture indices must fit RT_MaterialData textures");

// p_value clamped to [0, 1] as GLSL unpackUnorm4x8() reads one byte.
constexpr uint32_t rt_unorm8(float p_value) {
	return uint32_t((p_value < 0.0f ? 0.0f : (p_value > 1.0f ? 1.0f : p_value)) * 255.0f + 0.5f);
}

// RT_MaterialData::albedo_texture.instance_transparency of an instance drawn with p_alpha (force_alpha * parent_fade_alpha), 0 = opaque.
constexpr uint32_t rt_instance_transparency(float p_alpha) {
	return 255u - rt_unorm8(p_alpha);
}

// Stores BaseMaterial3D's roughness, metallic and specular in r_mat.surface_params.
constexpr void rt_material_set_surface_params(RT_MaterialData &r_mat, float p_roughness, float p_metallic, float p_specular) {
	r_mat.surface_params.roughness = rt_unorm8(p_roughness);
	r_mat.surface_params.metallic = rt_unorm8(p_metallic);
	r_mat.surface_params.specular = rt_unorm8(p_specular);
}

// Medium code of absorption coefficients p_sigma (per metre): 9-bit log codes per channel
// (0: none, else 2^(-12 + 24 * (c - 1) / 510)) with bit 29 set, so the code is never 0 and, read as
// a float, is a normal finite number (it rides in the path payload's bsdf_pdf; GLSL rt_medium_absorption()).
inline uint32_t rt_medium_code(const float p_sigma[3]) {
	uint32_t code = 1u << 29;
	for (int i = 0; i < 3; i++) {
		uint32_t c = 0;
		if (p_sigma[i] >= 0.000244140625f) {
			const float t = (Math::log2(p_sigma[i]) + 12.0f) / 24.0f * 510.0f + 1.0f;
			c = uint32_t(CLAMP(t + 0.5f, 1.0f, 511.0f));
		}
		code |= c << (9 * i);
	}
	return code;
}

// The medium behind a Transmission surface that is not thin-walled (RT_MAT_FLAG_VOLUME): index of
// refraction p_ior (stored 1 to 3 in steps of 2/255) and absorption from glTF KHR_materials_volume,
// attenuation colour p_color reached at p_distance metres: sigma = -ln(color) / distance per channel
// (none when p_distance is 0).
inline void rt_material_set_medium(RT_MaterialData &r_mat, float p_ior, const float p_color[3], float p_distance) {
	r_mat.emission_indirect_transmission.ior = rt_unorm8((p_ior - 1.0f) * 0.5f);
	float sigma[3] = { 0.0f, 0.0f, 0.0f };
	if (p_distance > 0.0f) {
		for (int i = 0; i < 3; i++) {
			sigma[i] = -Math::log(CLAMP(p_color[i], 1e-4f, 1.0f)) / p_distance;
		}
	}
	r_mat.medium = rt_medium_code(sigma);
}

// Stores BaseMaterial3D's back light colour (sRGB unorm8 per channel, GLSL rt_material_backlight()) in
// the spare bytes of surface_params, normal_texture and emission_texture. Black: no back lighting.
// Scattering in a medium from glTF KHR_materials_scatter (volumetric mode): the multi-scatter albedo
// p_color (linear) times p_strength, mapped to the single-scatter albedo for anisotropy p_g by Kulla and
// Conty's fit (2017), so the medium looks p_color after many bounces whatever g is.
inline void rt_material_set_scatter(RT_MaterialData &r_mat, const float p_color[3], float p_strength, float p_g) {
	const float g = CLAMP(p_g, -0.99f, 0.99f);
	uint32_t albedo[3];
	for (int i = 0; i < 3; i++) {
		const float ms = CLAMP(p_color[i], 0.0f, 1.0f) * CLAMP(p_strength, 0.0f, 1.0f);
		float s = 1.0f;
		if (ms > 0.0f) {
			s = CLAMP(4.09712f + 4.20863f * ms - Math::sqrt(9.59217f + 41.6808f * ms + 17.7126f * ms * ms), 0.0f, 1.0f);
		}
		albedo[i] = rt_unorm8((1.0f - s * s) / (1.0f - g * s * s));
	}
	r_mat.scatter.albedo_r = albedo[0];
	r_mat.scatter.albedo_g = albedo[1];
	r_mat.scatter.albedo_b = albedo[2];
	r_mat.scatter.anisotropy = rt_unorm8((g + 1.0f) * 0.5f);
}

constexpr void rt_material_set_backlight(RT_MaterialData &r_mat, float p_r, float p_g, float p_b) {
	r_mat.surface_params.backlight_r = rt_unorm8(p_r);
	r_mat.normal_texture.backlight_g = rt_unorm8(p_g);
	r_mat.emission_texture.backlight_b = rt_unorm8(p_b);
}

// BaseMaterial3D Hair: Chiang et al. 2016 fibre scattering in the path tracer (the caller sets
// RT_MAT_FLAG_HAIR). p_melanin_mode takes the
// absorption from eumelanin p_melanin and pheomelanin share p_redness (Chiang's normalised mapping, as
// Cycles' Principled Hair), else the hit shader derives it from the albedo. p_tilt_deg is clamped to
// [-10, 10] degrees.
inline void rt_material_set_hair(RT_MaterialData &r_mat, float p_roughness, float p_radial_roughness, float p_tilt_deg,
		uint32_t p_direction, bool p_melanin_mode, float p_melanin, float p_redness, bool p_cards, const Vector3 &p_crown) {
	r_mat.hair.roughness = rt_unorm8(p_roughness);
	r_mat.hair.radial_roughness = rt_unorm8(p_radial_roughness);
	r_mat.hair.tilt = rt_unorm8((p_tilt_deg + 10.0f) / 20.0f);
	r_mat.hair.direction = p_direction & 3u;
	r_mat.hair.melanin = p_melanin_mode ? 1u : 0u;
	r_mat.hair.cards = p_cards ? 1u : 0u;
	float sigma[3] = { 0.0f, 0.0f, 0.0f };
	if (p_melanin_mode) {
		// Eumelanin and pheomelanin absorption per fibre diameter, Cycles' Principled Hair values.
		const float eu[3] = { 0.506f, 0.841f, 1.653f };
		const float pheo[3] = { 0.343f, 0.733f, 1.924f };
		const float m = -Math::log(MAX(1.0f - CLAMP(p_melanin, 0.0f, 1.0f), 1e-4f));
		const float red = CLAMP(p_redness, 0.0f, 1.0f);
		for (int i = 0; i < 3; i++) {
			sigma[i] = m * (1.0f - red) * eu[i] + m * red * pheo[i];
		}
	}
	r_mat.hair_absorption = rt_medium_code(sigma);
	r_mat.hair_crown_xy.x = Math::make_half_float(p_crown.x);
	r_mat.hair_crown_xy.y = Math::make_half_float(p_crown.y);
	r_mat.hair_crown_z.z = Math::make_half_float(p_crown.z);
}

// Stores BaseMaterial3D's clearcoat and clearcoat_roughness (0 clearcoat: no coat).
constexpr void rt_material_set_clearcoat(RT_MaterialData &r_mat, float p_clearcoat, float p_roughness) {
	r_mat.proximity_fade_clearcoat.clearcoat = rt_unorm8(p_clearcoat);
	r_mat.proximity_fade_clearcoat.clearcoat_roughness = rt_unorm8(p_roughness);
}

// BaseMaterial3D::TextureChannel values (matches GLSL RT_TEXTURE_CHANNEL_* in raytracing_data_inc.glsl).
enum RTTextureChannel : uint32_t {
	RT_TEXTURE_CHANNEL_RED,
	RT_TEXTURE_CHANNEL_GREEN,
	RT_TEXTURE_CHANNEL_BLUE,
	RT_TEXTURE_CHANNEL_ALPHA,
	RT_TEXTURE_CHANNEL_GRAYSCALE,
};

// Inverse of BaseMaterial3D's texture channel masks: one-hot, or thirds for grayscale.
constexpr RTTextureChannel rt_texture_channel_from_mask(float p_r, float p_g, float p_b, float p_a) {
	if (p_r > 0.0f && p_g > 0.0f) {
		return RT_TEXTURE_CHANNEL_GRAYSCALE;
	}
	if (p_g > 0.0f) {
		return RT_TEXTURE_CHANNEL_GREEN;
	}
	if (p_b > 0.0f) {
		return RT_TEXTURE_CHANNEL_BLUE;
	}
	return p_a > 0.0f ? RT_TEXTURE_CHANNEL_ALPHA : RT_TEXTURE_CHANNEL_RED;
}

// Stores the fp16 addressing fields. Material textures always repeat in RT, so the UV2 offset is
// reduced modulo 1, which keeps its fp16 error below 2^-11.
inline void rt_material_set_packed_uv(RT_MaterialData &r_mat, float p_uv1_blend_sharpness,
		const Vector3 &p_uv2_scale, const Vector3 &p_uv2_offset, float p_uv2_blend_sharpness) {
	const Vector3 offset = p_uv2_offset - p_uv2_offset.floor();
	r_mat.uv2_scale_xy.x = Math::make_half_float(p_uv2_scale.x);
	r_mat.uv2_scale_xy.y = Math::make_half_float(p_uv2_scale.y);
	r_mat.uv2_offset_xy.x = Math::make_half_float(offset.x);
	r_mat.uv2_offset_xy.y = Math::make_half_float(offset.y);
	r_mat.uv2_scale_offset_z.scale = Math::make_half_float(p_uv2_scale.z);
	r_mat.uv2_scale_offset_z.offset = Math::make_half_float(offset.z);
	r_mat.blend_sharpness.uv1 = Math::make_half_float(p_uv1_blend_sharpness);
	r_mat.blend_sharpness.uv2 = Math::make_half_float(p_uv2_blend_sharpness);
}

// White, rough, non-emissive dielectric with identity UV transforms and no textures.
inline RT_MaterialData rt_material_data_default() {
	RT_MaterialData d = {};
	for (int i = 0; i < 4; i++) {
		d.albedo_color[i] = 1.0f;
	}
	for (int i = 0; i < 3; i++) {
		d.uv1_scale[i] = 1.0f;
	}
	d.normal_map_depth = 1.0f;
	d.emission_indirect_transmission.emission_indirect = Math::make_half_float(1.0f);
	rt_material_set_surface_params(d, 1.0f, 0.0f, 0.5f);
	rt_material_set_packed_uv(d, 1.0f, Vector3(1, 1, 1), Vector3(), 1.0f);
	return d;
}

// Low bits of RT_GeometryData::material_index holding the RTMaterialTable index.
static constexpr uint32_t RT_MATERIAL_INDEX_MASK = (1u << RT_MaterialData::TEXTURE_INDEX_BITS) - 1;

// RT_GeometryData::material_index: the RTMaterialTable index, with the instance transparency (see
// rt_instance_transparency()) in the bits it occupies in RT_MaterialData::albedo_texture. Must match rt_entry_material().
constexpr uint32_t rt_pack_material_index(uint32_t p_table_index, uint32_t p_instance_transparency) {
	return (p_table_index & RT_MATERIAL_INDEX_MASK) | (p_instance_transparency << RT_MaterialData::TEXTURE_INDEX_BITS);
}

// Persistent GPU copy of the material cache, indexed by RT_GeometryData::material_index and shared by every view.
// Entry 0 is the default material. Only entries set since the last upload are uploaded.
class RTMaterialTable {
public:
	// Entries [begin, end) uploaded with one buffer update.
	struct Range {
		uint32_t begin = 0;
		uint32_t end = 0;
	};
	// Dirty runs separated by at most this many clean entries are uploaded as one range.
	static constexpr uint32_t MERGE_GAP = 8;

	// Sorts r_dirty (duplicates allowed) into r_ranges, merging runs at most p_max_gap entries apart.
	static void merge_ranges(LocalVector<uint32_t> &r_dirty, uint32_t p_max_gap, LocalVector<Range> &r_ranges);

	// Stores p_data in entry p_index for the next upload(), growing the table with default materials.
	void set(uint32_t p_index, const RT_MaterialData &p_data);
	// Uploads the entries set since the last upload; recreates the buffer when the table outgrew it.
	void upload();
	// Frees the buffer and drops every entry.
	void reset();
	// Storage buffer of the table; null before the first upload().
	RID get_buffer() const { return buffer; }
	// Entries by table index, as last set.
	Span<RT_MaterialData> get_entries() const { return Span<RT_MaterialData>(entries.ptr(), entries.size()); }

	~RTMaterialTable() { reset(); }

private:
	LocalVector<RT_MaterialData> entries;
	LocalVector<uint32_t> dirty;
	LocalVector<Range> ranges;
	RID buffer;
	uint32_t capacity = 0; // In entries.

	void _grow(uint32_t p_size);
};

// Light types for raytracing (matches GLSL RT_LIGHT_TYPE_* defines).
enum RTLightType : uint32_t {
	RT_LIGHT_TYPE_OMNI = 0,
	RT_LIGHT_TYPE_DIRECTIONAL = 1,
	RT_LIGHT_TYPE_SPOT = 3,
};

// Bindless index meaning "no projector" (the default white texture, matches GLSL RT_LIGHT_NO_PROJECTOR).
static constexpr uint32_t RT_LIGHT_NO_PROJECTOR = 0u;

// Must match GLSL RTLightPacked (std430, 64 bytes), unpacked by lights_get() in raytracing_lights_inc.glsl.
// Bitfields fill from the low bit (checked in test_render_raytracing.h). Positional-only fields stay zero for directional lights.
struct alignas(16) RT_LightData {
	float position[3]; // World position (omni/spot) or normalized direction (directional).
	float range; // Omni/spot range, 0 for infinite.
	struct { // fp16 HDR emission (color * energy).
		uint32_t r : 16;
		uint32_t g : 16;
	} emission_rg;
	struct { // fp16.
		uint32_t b : 16;
		uint32_t radius : 16; // Size (omni/spot) or angular radius in radians (directional).
	} emission_b_radius;
	struct { // fp16 multipliers.
		uint32_t specular : 16;
		uint32_t indirect : 16;
	} energy;
	struct {
		uint32_t cull_mask : 20; // light_cull_mask, tested against instance layers.
		uint32_t type : 2; // RTLightType.
		uint32_t unused : 2;
		uint32_t shadow_ray_mask : 8; // TLAS mask for shadow rays.
	} masks;
	struct { // fp16.
		uint32_t attenuation : 16; // Distance attenuation exponent (omni/spot).
		uint32_t shadow_opacity : 16; // 0 skips the shadow ray; otherwise blends traced transmittance towards 1.
	} attenuation_shadow;
	struct { // fp16, spot only.
		uint32_t one_minus_cos : 16; // 1 - cos(spot angle), precise for narrow cones.
		uint32_t inv_attenuation : 16; // 1 / spot attenuation.
	} spot;
	// snorm16 rotation quaternion (omni/spot): the spot cone points along local -Z, and it orients the projector.
	struct {
		uint32_t x : 16;
		uint32_t y : 16;
	} orientation_xy;
	struct {
		uint32_t z : 16;
		uint32_t w : 16;
	} orientation_zw;
	struct {
		uint32_t index : RT_MaterialData::TEXTURE_INDEX_BITS; // Bindless sRGB projector, RT_LIGHT_NO_PROJECTOR when unset.
		uint32_t unused : 8;
	} projector_texture;
	uint32_t reserved[3]; // Directional projector: float corner u, v (metres, relative to rt_origin), fp16 size u, v. Positional: float volumetric fog energy - 1 in [0]. Keeps the 64-byte stride.
};
static_assert(sizeof(RT_LightData) == 64, "RT_LightData must be 64 bytes for std430, with every bitfield struct in one uint");

// fp16 as GLSL unpackHalf2x16() reads it, clamped to the finite range so bright lights don't become inf.
inline uint16_t rt_half(float p_value) {
	return Math::make_half_float(CLAMP(p_value, -65504.0f, 65504.0f));
}

// snorm16 as GLSL unpackSnorm2x16() reads it.
inline uint16_t rt_snorm16(float p_value) {
	return uint16_t(int16_t(Math::round(CLAMP(p_value, -1.0f, 1.0f) * 32767.0f)));
}

enum {
	// Lights in the traced light buffer, at most. The shaders pick a positional light
	// through a world grid of per-cell light lists with resampled importance sampling
	// (raytracing_lights_inc.glsl), so a pixel's cost doesn't grow with the count.
	RT_LIGHTS_MAX = 4096,
	// Light reuse (binding 51): a header of 4 uints and a remap of RT_LIGHTS_MAX, then per pixel
	// and frame a reservoir of RT_LIGHT_REUSE_STRIDE uints. Must match raytracing_lights_inc.glsl.
	RT_LIGHT_REUSE_HEADER = 4 + RT_LIGHTS_MAX,
	RT_LIGHT_REUSE_STRIDE = 6,
	// Indirect light reuse (binding 52): a header of 4 uints, then per pixel two frames of
	// reservoirs and one surface record. Must match raytracing_indirect_reuse_inc.glsl.
	RT_INDIRECT_REUSE_HEADER = 12, // words 4-9: the variable rate's request counters (raytracing_indirect_reuse_inc.glsl)
	RT_INDIRECT_REUSE_STRIDE = 13,
	RT_INDIRECT_REUSE_RECORD = 43,
	RT_INDIRECT_REUSE_SLOTS = 3, // two frames of reservoirs and the temporal pass's
	RT_INDIRECT_REUSE_PAIR_VIS = 6, // uints a pixel: the paired shifts' transmittance, half RGB, per pairing table
	RT_INDIRECT_REUSE_PAIR_SIZE = 254, // pairing tables' side (texels); even, offsets fit in int8
	RT_INDIRECT_REUSE_PAIR_VIS_SELECT = 17, // with neighbour selection: every table's transmittance, then the tables chosen
	RT_INDIRECT_REUSE_PAIR_TABLES = 8, // 3 used without neighbour selection (rendering/pathtracing/indirect_reuse_neighbor_selection)
	RT_INDIRECT_REUSE_PAIR_UINTS = 4, // uints a texel: the tables' (dx, dy) as int8, two tables a uint
	RT_INDIRECT_REUSE_GUIDE_ENTRIES = 32768, // path guiding cells after the light remap (rendering/pathtracing/indirect_reuse_guiding)
	RT_INDIRECT_REUSE_GUIDE_UINTS = 36,
	// The sky's importance map (binding 55; raytracing_sky_nee_inc.glsl, sky_importance.glsl): a header of 4 floats,
	// then the levels of an equal-area octahedral grid from RT_SKY_IMPORTANCE_SIZE square down to one texel.
	RT_SKY_IMPORTANCE_SIZE = 128,
	RT_SKY_IMPORTANCE_LEVELS = 8,
	RT_SKY_IMPORTANCE_FLOATS = 4 + (RT_SKY_IMPORTANCE_SIZE * RT_SKY_IMPORTANCE_SIZE * 4) / 3,
	// The light grid (binding 42): cells at most, and list entries at most (the cell
	// size grows until the lists fit).
	RT_LIGHT_GRID_MAX_CELLS = 32768,
	RT_LIGHT_GRID_MAX_ENTRIES = 1 << 20,
	RT_LIGHT_GRID_HEADER = 12,
	// The grid spans at most this far from the camera on each axis, in metres; lights reaching
	// past it are also listed for the points outside it.
	RT_LIGHT_GRID_HALF_EXTENT = 256,
	// The light visibility memory (binding 44): (place, light) pairs of two uints, then
	// per-place lists of recently visible lights (a key and 8 entries), then the frame's pending
	// outcomes (two uints a pair, 8 a list) that the fold before the next trace merges. Must match
	// RT_LIGHT_VIS_PAIRS / RT_LIGHT_VIS_LISTS / RT_LIGHT_VIS_UINTS in raytracing_lights_inc.glsl. 8.25 MiB.
	RT_LIGHT_VISIBILITY_PAIRS = 1 << 18,
	RT_LIGHT_VISIBILITY_LISTS = 1 << 16,
	RT_LIGHT_VISIBILITY_UINTS = RT_LIGHT_VISIBILITY_PAIRS * 4 + RT_LIGHT_VISIBILITY_LISTS * 17,
	// Radiance cache (binding 45, raytracing_radiance_cache_inc.glsl): 16 uints an entry.
	RT_RADIANCE_CACHE_ENTRIES = 1 << 18,
	RT_RADIANCE_CACHE_UINTS = RT_RADIANCE_CACHE_ENTRIES * 16,
	RT_BOUNCE_COUNT_UINTS = 8, // The last words of the buffer: where bounces ended (raygen, RT_BOUNCE_COUNT_WORDS).
	// ORCA's per-frame map after the cells (RT_ORCA_ENTRIES / RT_ORCA_BASE in raytracing_radiance_cache_inc.glsl):
	// 8 uints an entry, 8 MiB, made only once ORCA is wanted.
	RT_ORCA_ENTRIES = 1 << 18,
	RT_ORCA_UINTS = RT_ORCA_ENTRIES * 8,
	// Water caustics map (binding 46, raytracing_caustics_inc.glsl): three cascades of three slots,
	// RES x RES texels for cascade 0 and RES_OUTER x RES_OUTER for the other two, 3 uints a texel,
	// then 4 uints a slot of header. Must match the shader's. 13.5 MiB, and 9 MiB more for the lamp maps.
	RT_CAUSTICS_RES = 512,
	RT_CAUSTICS_RES_OUTER = 256,
	RT_CAUSTICS_CASCADES = 3,
	// The sun's cascades and header, then three slots of four lamp maps (256 texels across) and their headers
	// (raytracing_caustics_inc.glsl).
	RT_CAUSTICS_LAMPS = 4,
	RT_CAUSTICS_LAMP_RES = 256,
	// Then three slots of the tiles that met water, 16 x 16 a cascade (rendering/pathtracing/caustics_by_need).
	RT_CAUSTICS_TILES = 16,
	// Then three slots of which tiles hold photons, a bit each (rendering/pathtracing/caustics_lookup_by_tile).
	RT_CAUSTICS_LIT_TILES = 64,
	RT_CAUSTICS_UINTS = RT_CAUSTICS_RES * RT_CAUSTICS_RES * 3 * 3 + (RT_CAUSTICS_CASCADES - 1) * RT_CAUSTICS_RES_OUTER * RT_CAUSTICS_RES_OUTER * 3 * 3 + 12 + 3 * RT_CAUSTICS_LAMPS * RT_CAUSTICS_LAMP_RES * RT_CAUSTICS_LAMP_RES * 3 + 3 * RT_CAUSTICS_LAMPS * 4 + 3 * RT_CAUSTICS_CASCADES * RT_CAUSTICS_TILES * RT_CAUSTICS_TILES + 3 * RT_CAUSTICS_CASCADES * RT_CAUSTICS_LIT_TILES * RT_CAUSTICS_LIT_TILES / 32,
	// Then the column map for light shafts in the water (rendering/pathtracing/caustics_volume): three slots of
	// VOLUME_RES x VOLUME_RES texels, 4 uints a texel (3 MiB, allocated with the rest so the setting can turn at run time).
	RT_CAUSTICS_VOLUME_RES = 256,
	// Last, the medium the camera is in, 4 uints a slot (rendering/pathtracing/camera_medium_once).
	RT_CAUSTICS_VOLUME_UINTS = RT_CAUSTICS_UINTS + 3 * RT_CAUSTICS_VOLUME_RES * RT_CAUSTICS_VOLUME_RES * 4 + 3 * 4,
	// Emissive surfaces sampled as lights (appended to the light grid buffer, header [9]): at
	// most this many per frame, the strongest at the camera; the rest are found by bounce rays only.
	RT_EMISSIVE_MAX = 1024,
	RT_EMISSIVE_HEADER = 12,
	// Their triangles, picked by the light they send: at most this many, in at most this many bins of consecutive ones,
	// summed in groups (emissive_pool.glsl).
	RT_EMISSIVE_TRIANGLES_MAX = 1 << 21,
	RT_EMISSIVE_BINS_MAX = 1 << 18,
	RT_EMISSIVE_GROUP = 256,
	RT_EMISSIVE_ENTRY_UINTS = 16,
	// The points on them drawn each frame before the trace (emissive_pool.glsl; raytracing_emissive_inc.glsl), at the end of
	// the light grid buffer, header [10].
	RT_EMISSIVE_POOL_RECORDS = 65536,
	RT_EMISSIVE_POOL_UINTS = 8,
	RT_EMISSIVE_POOL_GROUP = 64,
};

constexpr uint32_t RT_OFFSET_NONE = 0xFFFFFFFFu;

enum {
	RT_CACHE_CHUNK_SIZE = 256,
	RT_CACHE_CHUNK_SHIFT = 8,
	RT_CACHE_CHUNK_MASK = 255,
};

// Material flags for RT (matches GLSL RT_MAT_FLAG_* in raytracing_data_inc.glsl).
enum {
	RT_MAT_FLAG_HAS_NORMAL_MAP = 1u,
	RT_MAT_FLAG_HAS_EMISSION_TEX = 2u,
	RT_MAT_FLAG_POINT_FILTER = 4u,
	RT_MAT_FLAG_TRIPLANAR = 8u,
	RT_MAT_FLAG_TRIPLANAR_WORLD = 16u,
	RT_MAT_FLAG_DEPTH_DRAW_ALWAYS = 32u,
	RT_MAT_FLAG_UNSHADED = 64u,
	RT_MAT_FLAG_TRANSPARENT = 128u,
	RT_MAT_FLAG_ALPHA_SCISSOR = 256u,
	RT_MAT_FLAG_PROXIMITY_FADE = 512u,
	RT_MAT_FLAG_DISTANCE_FADE = 1024u,
	RT_MAT_FLAG_FOG_DISABLED = 2048u,
	RT_MAT_FLAG_NO_RAY_QUERY_ALPHA = 4096u,
	RT_MAT_FLAG_EMISSION_ADD = 8192u,
	RT_MAT_FLAG_EMISSION_UV2 = 16384u,
	RT_MAT_FLAG_UV2_TRIPLANAR = 32768u,
	RT_MAT_FLAG_UV2_TRIPLANAR_WORLD = 65536u,
	// Opaque material traced as transparent only because of the instance fade; it ignores material alpha like raster.
	RT_MAT_FLAG_INSTANCE_FADE = 131072u,
	// The material asks for anisotropic filtering (texture_filter *_ANISOTROPIC). Without it the ray-cone
	// gradients are sampled isotropically, as raster does.
	RT_MAT_FLAG_ANISOTROPIC = 262144u,
	// Refraction-enabled BaseMaterial3D: transmission is 1 - alpha and the surface is drawn opaque (raster ref_amount).
	RT_MAT_FLAG_TRANSMISSION_FROM_ALPHA = 524288u,
	// BaseMaterial3D Transmission or Refraction: light passes straight through (shadow rays too).
	RT_MAT_FLAG_TRANSMISSIVE = 1048576u,
	// BaseMaterial3D back lighting: shadow rays keep the light it passes through.
	RT_MAT_FLAG_BACKLIT = 2097152u,
	// Custom shader writing TRANSMISSION or BACKLIGHT: its any-hit evaluates the fragment for shadow rays.
	RT_MAT_FLAG_CUSTOM_TRANSMITTANCE = 4194304u,
	// BaseMaterial3D Transmission with thin_walled off: the surface bounds a medium that refracts and absorbs.
	RT_MAT_FLAG_VOLUME = 8388608u,
	// BaseMaterial3D Hair: fibre scattering (Chiang et al. 2016) where the hair mask is set, see rt_material_set_hair().
	RT_MAT_FLAG_HAIR = 16777216u,
	// Multi-bit fields fill the top bits so new single-bit flags can grow upward.
	// Blend class of transparent surfaces (bits 25-27); opaque surfaces leave 0.
	RT_MAT_BLEND_CLASS_SHIFT = 25u,
	RT_MAT_BLEND_CLASS_MIX = 0u,
	RT_MAT_BLEND_CLASS_ADD = 1u,
	RT_MAT_BLEND_CLASS_SUB = 2u,
	RT_MAT_BLEND_CLASS_OIT = 3u,
	RT_MAT_BLEND_CLASS_MUL = 4u,
	RT_MAT_BLEND_CLASS_PREMULT = 5u,
	RT_MAT_BLEND_CLASS_THIN = 6u, // An opaque surface that passes little light (render_mode rt_thin_caster).
	// Diffuse mode (bits 28-29) and specular mode (bits 30-31), matching GODOT_DIFFUSE_* / GODOT_SPECULAR_* in brdf_inc.glsl.
	RT_MAT_DIFFUSE_MODE_SHIFT = 28u,
	RT_MAT_SPECULAR_MODE_SHIFT = 30u,
	RT_MAT_DIFFUSE_LAMBERT = 0u,
	RT_MAT_DIFFUSE_BURLEY = 1u,
	RT_MAT_DIFFUSE_LAMBERT_WRAP = 2u,
	RT_MAT_DIFFUSE_TOON = 3u,
	RT_MAT_SPECULAR_SCHLICK_GGX = 0u,
	RT_MAT_SPECULAR_TOON = 1u,
	RT_MAT_SPECULAR_DISABLED = 2u,
};

// Packs an RT_MAT_DIFFUSE_* and an RT_MAT_SPECULAR_* value into material flag bits.
constexpr uint32_t rt_material_shading_mode_flags(uint32_t p_diffuse_mode, uint32_t p_specular_mode) {
	return (p_diffuse_mode << RT_MAT_DIFFUSE_MODE_SHIFT) | (p_specular_mode << RT_MAT_SPECULAR_MODE_SHIFT);
}

// RT_MAT_FLAG_* emission bits for a BaseMaterial3D. UV2 addressing bits are only set when
// emission samples UV2, the one HG0 texture that can.
constexpr uint32_t rt_material_emission_flags(bool p_add, bool p_on_uv2, bool p_uv2_triplanar, bool p_uv2_world_triplanar) {
	uint32_t flags = p_add ? uint32_t(RT_MAT_FLAG_EMISSION_ADD) : 0u;
	if (p_on_uv2) {
		flags |= RT_MAT_FLAG_EMISSION_UV2;
		if (p_uv2_triplanar) {
			flags |= RT_MAT_FLAG_UV2_TRIPLANAR;
			if (p_uv2_world_triplanar) {
				flags |= RT_MAT_FLAG_UV2_TRIPLANAR_WORLD;
			}
		}
	}
	return flags;
}

// True when a surface with these RT_MAT_FLAG_* bits can write the pixel's velocity: opaque surfaces,
// and transparent ones that can become the dominant peel layer in shade_and_bounce given
// rendering/pathtracing/transparency_dominant_layer_alpha (0 = never). Add/Sub layers report zero
// peel alpha, so only depth_draw_always lets them win.
constexpr bool rt_material_can_own_velocity(uint32_t p_flags, float p_dominant_layer_alpha) {
	if (!(p_flags & RT_MAT_FLAG_TRANSPARENT) || (p_flags & RT_MAT_FLAG_DEPTH_DRAW_ALWAYS)) {
		return true;
	}
	const uint32_t blend_class = (p_flags >> RT_MAT_BLEND_CLASS_SHIFT) & 7u;
	return p_dominant_layer_alpha > 0.0f && blend_class != RT_MAT_BLEND_CLASS_ADD && blend_class != RT_MAT_BLEND_CLASS_SUB;
}

// Index format for RT geometry (matches GLSL fetch_indices).
enum {
	RT_INDEX_FORMAT_UINT16 = 0,
	RT_INDEX_FORMAT_UINT32 = 1,
	RT_INDEX_FORMAT_NONE = 2,
};

enum {
	RT_GEOM_FLAG_COMPRESSED = 1u,
	RT_GEOM_FLAG_PROCEDURAL = 2u,
	// Set when the BLAS uses a vertex buffer the renderer writes: skinning, blend shapes, vertex capture, merged MultiMesh / particle bakes.
	RT_GEOM_FLAG_DEFORMED = 4u,
	// Positions and TBN come from the vertex capture pass; hit shaders must not re-apply vertex() displacement.
	RT_GEOM_FLAG_CAPTURED = 8u,
	// UVs in the attribute buffer are unorm16; independent of RT_GEOM_FLAG_COMPRESSED (deformed copies are uncompressed).
	RT_GEOM_FLAG_COMPRESSED_UV = 16u,
	// A triangle hit the ray tracer reports as front facing is a raster back face (FRONT_FACING false).
	RT_GEOM_FLAG_FACING_INVERTED = 32u,
	// The material flips the normal of back faces, like raster DO_SIDE_CHECK (cull_front and cull_disabled).
	RT_GEOM_FLAG_SIDE_CHECK = 64u,
	// SHADOW_CASTING_SETTING_SELF_SHADOWING receiver: its shadow rays keep the self-shadow group bit.
	RT_GEOM_FLAG_SELF_SHADOWING = 128u,
	// Captured geometry that also keeps, at rest_byte_offset, its vertex() inputs, on which hit shaders re-run vertex(), or
	// for a material that writes RT_KEEP_0 those values of each copy.
	RT_GEOM_FLAG_REST = 256u,
	// A merged MultiMesh whose instance records start with the 3x4 transform baked into its BLAS: hit shaders read it
	// and run vertex() in the instance's own space with MODEL_MATRIX = node x instance, as raster does.
	RT_GEOM_FLAG_INSTANCE_XFORM = 512u,
	// A cage tet entry shared by every record of a MultiMesh: the record is the cage record table's entry for the hit
	// instance (RaytracingParams::rt_cage_records), not the primitive's.
	RT_GEOM_FLAG_CAGE_RECORD = 1024u,
	// A merged MultiMesh of N copies of a V-vertex source: the attribute buffer is the source's, read at vertex i % V
	// (rt_attribute_vertex()), V = vertex_count / (primitive_count / instance_data_primitive_divisor).
	RT_GEOM_FLAG_SHARED_ATTRIBUTES = 2048u,
	// A grass rest variant entry shared by every rested copy of it (render_mode rt_vertex_rest_variants): the cage
	// record table names the row's tile slot in the rest tile table (RaytracingParams::rt_rest_tiles), which gives the
	// hit the copy (the tile's live list), its instance data and its RT_REST_TRANSFORM.
	RT_GEOM_FLAG_REST_VARIANT = 4096u,
	// A cluster LOD hierarchy copy whose surface streams (rendering/streaming/hit_streaming): closest hits report the
	// group they hit (RTClusters::register_streamed_geometry(), rt_geometry_hit_report()).
	RT_GEOM_FLAG_STREAMED_HIERARCHY = 8192u,
	// A mesh part under MultiMesh records (RenderingServer.mesh_set_parts): instance_data_address is its
	// RTAssemblyRecords, which gives the hit its part record (colour, INSTANCE_CUSTOM) and its owner record
	// (ASSEMBLY_CUSTOM). The copy index (primitive / instance_data_primitive_divisor) is the part record, or with
	// RTAssemblyRecords::parts the owner record x parts + the part record (a capture of every record's parts).
	RT_GEOM_FLAG_ASSEMBLY = 16384u, // 4096 = REST_VARIANT (PR 536), 8192 = streamed hierarchy (geometry streaming).
	// A dice mesh (RTDisplacementDicer): prev_vertex_buffer_address holds each triangle's base triangle (uint32), not
	// previous positions, which its points do not have.
	RT_GEOM_FLAG_DICED = 65536u, // 32768 = REST_PATCH, below.
	// A grass patch: a rested grass tile's live blades in one BLAS (RenderRaytracing::_rest_tile_patch()). The entry's
	// fields describe the patch's own triangles; instance_data_layout is the tile's slot in the rest tile table,
	// instance_data_primitive_divisor a blade's triangles, and rest_byte_offset how many entries before this one the
	// tile's first variant entry is (raytracing_rest_patch_inc.glsl).
	RT_GEOM_FLAG_REST_PATCH = 32768u,
	// With RT_GEOM_FLAG_INSTANCE_XFORM: the records are the parts of one mesh instance (RenderingServer.mesh_set_parts),
	// which owns them, not copies of their own: ASSEMBLY_MATRIX is the node's and ASSEMBLY_PART_MATRIX the record's.
	// Also of rigged plants, whose records are bones: raster gives them the node's too.
	RT_GEOM_FLAG_SINGLE_OWNER = 131072u,
};

// Must match the hit shaders' read of an RT_GEOM_FLAG_ASSEMBLY entry (raytracing_hit_inc.glsl, assembly_records()).
struct RTAssemblyRecords {
	uint64_t part_address = 0; // The part records' instance data (instance_data_address layout), 0: none.
	uint64_t owner_address = 0; // The owner records' (record 0 is the entry's own owner record when parts is 0).
	uint32_t part_layout = 0; // rt_pack_instance_data_layout() of each.
	uint32_t owner_layout = 0;
	uint32_t parts = 0; // Part records per owner record in the copy index; 0: the owner record is record 0.
	float part_scale = 1.0f; // Growth of each kept part record about its origin (RTMergeBakeInputs::record_scale).
	// A capture of some owner records only (RenderRaytracing::RecordSplit): its r-th owner record is word r here; 0: r.
	uint64_t owner_list_address = 0;
	uint32_t pad[2] = {};
};
static_assert(sizeof(RTAssemblyRecords) == 48, "Must match assembly_records() in raytracing_hit_inc.glsl.");

// Facing state of the path traced triangles of one TLAS instance.
struct RTTriangleFacing {
	uint32_t instance_flags = 0; // TLAS TRIANGLE_FACING_CULL_DISABLE and TRIANGLE_FLIP_FACING bits.
	uint32_t geometry_flags = 0; // RT_GEOM_FLAG_FACING_INVERTED and RT_GEOM_FLAG_SIDE_CHECK.
};

// Facing of triangles drawn with p_cull_mode, matching the rasterizer: culling follows the winding in mesh space, while
// FRONT_FACING follows the winding on screen, or in mesh space when p_preserve_front_facing (preserve_front_facing_when_mirrored).
// The ray tracer decides facing in BLAS space. p_raster_mirror is the mirror flag the rasterizer culls the instance
// with; p_tlas_mirror is true when the TLAS instance transform has a negative determinant.
constexpr RTTriangleFacing rt_triangle_facing(RSE::CullMode p_cull_mode, bool p_raster_mirror, bool p_tlas_mirror, bool p_preserve_front_facing) {
	// Without TRIANGLE_FLIP_FACING, the ray tracer's front face is the rasterizer's back face.
	const bool cull_front = p_cull_mode == RSE::CULL_MODE_FRONT;
	const bool space_mirrored = p_raster_mirror != p_tlas_mirror;
	const bool screen_mirrored = p_raster_mirror && !p_preserve_front_facing;
	RTTriangleFacing facing;
	facing.instance_flags = (cull_front == space_mirrored ? uint32_t(RD::ACCELERATION_STRUCTURE_INSTANCE_TRIANGLE_FLIP_FACING_BIT) : 0u) |
			(p_cull_mode == RSE::CULL_MODE_DISABLED ? uint32_t(RD::ACCELERATION_STRUCTURE_INSTANCE_TRIANGLE_FACING_CULL_DISABLE_BIT) : 0u);
	facing.geometry_flags = (cull_front != screen_mirrored ? uint32_t(RT_GEOM_FLAG_FACING_INVERTED) : 0u) |
			(p_cull_mode != RSE::CULL_MODE_BACK ? uint32_t(RT_GEOM_FLAG_SIDE_CHECK) : 0u);
	return facing;
}

// TLAS instance mask layout. Scene TLAS: bit 0 = opaque camera lane, bit 1 = bounce lane (opaque surfaces the camera
// sees or that cast shadows), bits 2-7 = shadow-caster groups. Transparent TLAS: bit 1 = blended surfaces the camera sees.
enum : uint8_t {
	RT_VIS_BIT = 0x01,
	RT_BOUNCE_BIT = 0x02,
	RT_MASK_TRANSPARENT = 0x02,
	RT_SHADOW_GROUPS_MASK = 0xFC,
};

// Volume TLAS instance masks (matches GLSL RT_VOLUME_MASK_*). Free bits are reserved for light volumes.
enum : uint8_t {
	RT_VOLUME_MASK_DECAL = 0x01,
};

// Bindless index of an unset decal texture (matches GLSL RT_DECAL_NO_TEXTURE).
static constexpr uint32_t RT_DECAL_NO_TEXTURE = 0xFFFFFFFFu;

// Must match GLSL RTDecalData (std430, 176 bytes). World space.
struct alignas(16) RT_DecalData {
	float world_to_box[12]; // Rows of the world to unit box (x/z in [0, 1], y in [-1, 1]) affine transform.
	float normal_basis[12]; // Columns (xyz, w unused) of the orthonormal decal basis.
	float normal[3]; // Projection direction (decal +Y).
	float normal_fade;
	float modulate[4]; // Linear; alpha includes distance fade.
	float emission_energy; // Includes distance fade.
	float albedo_mix;
	float upper_fade;
	float lower_fade;
	uint32_t textures[4]; // Bindless indices, indexed by RSE::DecalTexture; RT_DECAL_NO_TEXTURE when unset.
	uint32_t mask;
	uint32_t pad[3];
};
static_assert(sizeof(RT_DecalData) == 176, "RT_DecalData must be 176 bytes for std430");
static_assert(RSE::DECAL_TEXTURE_MAX == 4, "RT_DecalData::textures must cover every RSE::DecalTexture");

// Per-instance state for procedural RT geometry. Heap-allocated, only exists for procedural instances.
struct RTProceduralState {
	AABB culling_aabb;
	PackedFloat32Array aabb_data; // N * 6 floats (min/max per AABB). Empty = single AABB.
	bool expose_bounds = false;
	bool dirty = true;
	RID blas;
	RID gpu_buffer;
	uint32_t gpu_buffer_capacity = 0; // Bytes, grow-only.
	uint64_t gpu_buffer_address = 0; // BDA (0 = not exposed).
	uint32_t aabb_count = 0;
};

// Fixed-size pages of row-major 3x4 BLAS build transforms, shared by all BLASes.
// Pages are never resized: RD frees a BLAS together with the buffers it was built from.
class RTBlasTransformPool {
public:
	static constexpr uint32_t MATRIX_SIZE = 12 * sizeof(float);
	static constexpr uint32_t SLOTS_PER_PAGE = 1024;

	// One matrix inside a page.
	struct Slot {
		RID buffer;
		uint32_t offset = 0; // Byte offset of the matrix in `buffer`; 16-byte aligned.

		bool is_valid() const { return buffer.is_valid(); }
	};

	// Stores p_matrix (12 floats) in a free slot, adding a page when none is left.
	Slot allocate(const float *p_matrix);
	// Returns r_slot to the pool and invalidates it. Free the BLAS built from it first.
	void release(Slot &r_slot);
	// Frees every page. RD also frees any BLAS still built from them.
	void clear();
	// Pages currently allocated.
	uint32_t get_page_count() const { return pages.size(); }

private:
	LocalVector<RID> pages;
	LocalVector<Slot> free_slots;
};

// The buffers the device addresses of one RT_GeometryData were taken from, so validation can tell a stale address
// from one into a live buffer. Set through _rt_buffer_address().
struct RTGeometrySources {
	RID vertex;
	RID attribute;
	RID index;
	RID prev_vertex;
	RID instance_data;
};

struct RTSurfaceData {
	RID blas;
	// Maps compressed positions to mesh space during the BLAS build; invalid when uncompressed.
	RTBlasTransformPool::Slot blas_transform;
	RT_GeometryData geometry = {};
	RTGeometrySources sources;
	bool is_compressed = false;
	uint64_t blas_size = 0;
};

// Identifies a multi-geometry BLAS: a mesh and the subset of its surfaces merged into one TLAS instance.
struct RTMeshGroupKey {
	uint64_t mesh_id = 0; // Full RID id, so a recycled mesh slot never matches.
	uint64_t surface_mask = 0; // Bit i set when surface i is a member.
	uint64_t opaque_mask = 0; // Bit i set when member i is built with the opaque geometry flag.
	uint64_t omm_key = 0; // The opacity micromaps its members carry (_omm_group_key); 0 for none.

	bool operator==(const RTMeshGroupKey &p_other) const {
		return mesh_id == p_other.mesh_id && surface_mask == p_other.surface_mask && opaque_mask == p_other.opaque_mask && omm_key == p_other.omm_key;
	}

	uint32_t hash() const {
		return hash_fmix32(hash_murmur3_one_64(omm_key, hash_murmur3_one_64(opaque_mask, hash_murmur3_one_64(surface_mask, hash_murmur3_one_64(mesh_id)))));
	}
};

// Multi-geometry BLAS shared by every instance that merges the same surfaces of a mesh.
struct RTMeshGroupEntry {
	RID blas;
	LocalVector<RTBlasTransformPool::Slot> transforms; // Per member; invalid for uncompressed members.
	LocalVector<RT_GeometryData> geometries; // In BLAS geometry order (ascending surface index).
	LocalVector<RTGeometrySources> sources; // Parallel to `geometries`.
	LocalVector<uint32_t> surface_counters; // Per member; any change rebuilds the BLAS.
	LocalVector<uint64_t> omm_serials; // Per member: the opacity micromap its geometry carries (RTOmmEntry::serial), or 0.
	uint64_t last_used = 0; // Use stamp; picks the variant to drop when a mesh has too many.
};

// For each surface, writes the index of the first surface with an equal key, or its own index when
// it has no equal predecessor or is not groupable. Quadratic, meant for the surfaces of one instance.
void rt_assign_surface_groups(Span<RTSurfaceGroupKey> p_keys, LocalVector<uint32_t> &r_leaders);

struct RTDecalCandidate {
	uint32_t source = 0;
	float score = 0.0f;
	float sort_key = 0.0f; // Lower is drawn on top.
};

// Inputs for a surface backed by a per-frame-deformed vertex buffer.
struct RTOmmEntry;

struct RTDeformedGeometrySource {
	RID *cache_handle = nullptr; // RTDeformedCacheEntry handle of the surface; a new entry is made when it isn't valid.
	// Vertex buffer (object-space positions) the BLAS is built / refit against. Invalid for a capture not recorded
	// this view: its entry already holds the capture, so there is nothing to copy.
	RID current_vb;
	uint32_t current_vb_offset = 0; // Byte offset of the surface's positions in `current_vb`.
	bool captured = false; // Vertex capture output (RT_GEOM_FLAG_CAPTURED). Only `change_stamp` tells captures apart.
	RTVertexCapture::RestBlock rest_block = RTVertexCapture::REST_NONE; // What the capture also holds.
	bool force_rebuild = false; // Rebuild the BLAS even when a refit would do.
	bool rebuild_only = false; // Never refitted (RT_BLAS_UPDATE_REBUILD): its BLAS is made without ALLOW_UPDATE.
	bool rebuilds_only = false; // Every update is a rebuild (rt_blas_rebuild, dice meshes): its BLAS prefers fast builds.
	RID prev_vb; // Previous-frame positions for motion vectors. Optional.
	uint64_t change_stamp = 0; // Changes when `current_vb` contents change.
	uint64_t cache_key = 0; // Caller-defined cache identity.
	uint32_t cache_version = 0; // Changes when the resource behind `cache_key` is recycled.
	uint32_t surface_counter = 0; // Changes when the underlying mesh surface changes.
	// A captured render_mode hair_strands surface on a device with linear swept spheres: traced as swept
	// spheres when its triangles are laid out as two crossed strips per point (process_deformed_surface).
	bool swept_spheres = false;
	// Mesh LOD level whose indices the BLAS takes (rendering/pathtracing/mesh_lod; captures only: a level indexes the
	// mesh's own vertices, which the capture holds whole).
	uint32_t lod = 0;
	// A built opacity micromap of the surface's LOD 0 triangles (captured surfaces, render_raytracing_omm.cpp): the
	// capture keeps the mesh's triangle order, so the classic BLAS carries it.
	RTOmmEntry *omm = nullptr;
	// The built micromap over the surface's cluster LOD hierarchy triangles (RTOmmKey::hierarchy): with it, a copy
	// with a LOD 0 micromap may trace its hierarchy's cut too (RTClusters::use()).
	RTOmmEntry *omm_hierarchy = nullptr;
	// The capture is of the surface's dice mesh (tessellated displacement): its geometry comes from that mesh surface,
	// its topology changes every capture, and its points have no previous positions of their own.
	void *dice_surface = nullptr;
	// Cluster LOD (RTClusterLod): the frame's view and the instance's transform; no view, no cut.
	const RTClusterLodView *cluster_lod_view = nullptr;
	Transform3D cluster_lod_transform;

	// False for static surfaces, which are traced from their mesh buffers.
	bool is_deformed() const { return captured || current_vb.is_valid(); }
};

struct RTMaterialData {
	alignas(16) RT_MaterialData data = {};
	uint32_t table_index = 0; // Entry in RTMaterialTable; 0 is the default material.
	uint32_t global_buffer_index = UINT32_MAX;
	uint32_t rt_sbt_offset = 0;
	bool is_custom_shader = false;
	bool thin_caster = false; // A BaseMaterial3D whose back light passes at most RT_THIN_CASTER_MAX of the light.
	float alpha_scissor_threshold = 0.5f; // A custom shader's alpha_scissor_threshold uniform (opacity micromaps).
	RID uniform_buffer; // Buffer pointer for mats > 512 bytes.
	uint32_t uniform_buffer_size = 0;
	// Those it had in earlier frames, oldest first, with the frame they were replaced in: written again once no frame in
	// flight reads them, so a material that changes every frame (water_time) makes and frees no buffer a frame.
	struct SpareUniformBuffer {
		RID buffer;
		uint64_t frame = 0;
	};
	LocalVector<SpareUniformBuffer> spare_uniform_buffers;
	uint32_t uniform_pool_slot = UINT32_MAX; // Index into the material UBO pool, or UINT32_MAX (unused)
	RID albedo_texture_rd;
	RID normal_texture_rd;
	RID orm_texture_rd;
	RID emission_texture_rd;
};

// A traced surface of one mesh instance while it is planned, before grouping.
struct RTSurfaceRecord {
	RTPlanSurface surface; // Written to the plan once grouped.
	RTSurfaceGroupKey key; // Decides the surface's group.
};

// Per-instance scratch of the TLAS plan, kept to avoid per-frame allocations. One per concurrent planner.
struct RTPlanScratch {
	LocalVector<RTSurfaceRecord> records; // Traced surfaces of the instance being planned.
	LocalVector<RTSurfaceGroupKey> group_keys; // Key of each record, in record order.
	LocalVector<uint32_t> group_leaders; // Per record: the first record of its group.
	LocalVector<uint32_t> group_cursors; // Per leader: its group's next member position.
	LocalVector<uint32_t> group_order; // Records in plan order.
	// Per shader: its global_uniforms_stamp of global_uniform_stamps_frame, of the globals with no region, and one for
	// each region the others have.
	struct GlobalUniformStamps {
		const void *traits = nullptr;
		uint64_t stamp = 0;
		LocalVector<RTVertexCapture::GlobalRegionStamp> regions;
	};
	LocalVector<GlobalUniformStamps> global_uniform_stamps;
	uint64_t global_uniform_stamps_frame = UINT64_MAX; // Frame global_uniform_stamps belongs to.
};

// Scratch of planning a view's instances on the worker pool, then serially for the deferred ones.
struct RTPlanWorkspace {
	RTPlanScratch serial; // Used by the serial pass.
	LocalVector<RTPlanScratch> chunks; // One per worker chunk.
	LocalVector<uint8_t> deferred; // Per instance: whether a worker deferred its plan to the serial pass.
};

struct RTCacheEntry {
	RTSurfaceData *ptr = nullptr;
	uint32_t last_used_frame = 0;
	uint32_t cached_counter = 0;
	uint32_t cached_rid_version = 0;
	uint8_t failed_attempts = 0;
	uint32_t waited_frame = UINT32_MAX; // Counted in RTBuildMemoryBudget then,
	float waited_distance = 0.0f; // from this far.
	uint64_t size_bytes = 0;
};

// The owner records of a MultiMesh that keep a capture, split from those that rest (plant-assemblies.md steps 7c, 7e).
struct RTRecordSplit {
	LocalVector<uint32_t> captured; // Owner records that keep the capture, ascending.
	LocalVector<uint8_t> rests; // Per owner record: 1 rests.
	// Per owner record: 1 when it rests only for the capture budget, and so, where its mesh has bone parts
	// (mesh_set_rt_bone_parts()), is traced as rigid parts at its bones' poses instead of rigid whole in its bind
	// pose: it keeps swaying without a capture (rigid-part-trees.md).
	LocalVector<uint8_t> bone_parts;
	// Per owner record: 1 when its joints would open under half a pixel as bone parts (multimesh_set_rt_bone_part_error()),
	// so it is posed as parts rather than captured, whatever the budget.
	LocalVector<uint8_t> posed_anyway;
	// Per owner record, when posed as bone parts with bone_part_merge on (multimesh_set_rt_bone_merges()): the merge
	// level it takes (0 none) and how far (0-255) its parts blend toward the next level's poses before switching.
	LocalVector<uint8_t> merge_level;
	LocalVector<uint8_t> merge_blend;
	uint64_t hash = 0; // Of `captured`: a capture of another set is rebuilt (RTVertexCapture::Stamps::records).
	uint64_t owner = 0; // The owner MultiMesh's RID id (RenderRaytracing::plant_coverage keys), 0 for `copies`.
	// The copies of a plain MultiMesh (vertex_capture_triangle_budget): those that rest follow their tetrahedral cages.
	bool copies = false;
	// Per record, how far (0-255) its capture is on its way to its cage's shape (capture_ease.glsl): a plant eases
	// out of its leaves' own motion before it rests, and into it once it is captured. Empty: none is.
	LocalVector<uint8_t> cage_blend;
	uint32_t cage_blends_hash = 0; // Of the captured ones' (0: none is on its way).
	// Scratch while the budget is worked out: each record's squared distance, and whether it rests whatever the budget.
	LocalVector<float> distance_squared;
	LocalVector<uint8_t> rests_anyway;
	// Per record, 1 when only its primary-hit coverage rests it, and whether one of those is within the budget's distance:
	// its owner's rows are counted each frame then, so that it wakes once it shows again (coverage_register()).
	LocalVector<uint8_t> rests_hidden;
	bool needs_coverage = false;
};

// Vertex capture held by a cache entry; later viewports of `frame` reuse it instead of recapturing.
struct RTCaptureState {
	uint32_t frame = UINT32_MAX; // Frame the capture was recorded in.
	uint64_t stamp = 0; // Unique per recorded capture; 0 before the first one.
	RTVertexCapture::Stamps inputs; // Inputs of vertex() when the capture was recorded.
	// The owner records the capture holds when it holds some only (hash 0: all of them). Traced until a capture of
	// the budget's new set is recorded, the others resting meanwhile, so a change of set never drops a frame.
	RTRecordSplit records;
	// What the capture before it held, in the same terms: where each copy's last positions are.
	LocalVector<uint32_t> captured_before;
	uint64_t records_hash_before = 0;
};

// BLAS cache entry for a surface driven by a per-frame-deformed vertex buffer.
//
// The skinned vertex buffer is owned by the engine's MeshInstance system and may
// be freed/reallocated outside our control. To decouple BLAS lifetime from that
// (and keep last-frame positions alive for motion vectors) we copy the skinned VB
// into our own buffers each frame:
//   * owned_vb_full mirrors the skinned VB layout (positions + N + T) and is what
//     the BLAS and the hit shader read from this frame.
//   * prev_pos_vb stores the previous-frame positions only (float3 packed) for the
//     motion-vector path. Updated from owned_vb_full's position section each frame
//     before owned_vb_full is overwritten with the new skinned data.
struct RTDeformedCacheEntry {
	RTSurfaceData *ptr = nullptr;
	uint32_t last_used_frame = 0;
	uint64_t cached_change_stamp = 0;
	uint32_t cached_key_version = 0;
	uint32_t cached_surface_counter = 0;
	uint32_t cached_lod = 0; // The mesh LOD level owned_ib holds (RTDeformedGeometrySource::lod).
	bool cached_rebuild_only = false; // RTDeformedGeometrySource::rebuild_only at the time of build.
	uint64_t cached_buffer_id = 0; // RID id of the deformed vertex buffer at the time of build.
	uint64_t cached_omm_serial = 0; // RTOmmEntry::serial the BLAS carries, 0 for none.
	RID cached_cluster_dag; // The cluster LOD hierarchy's index buffer owned_ib copies (RTClusterLod), else invalid.
	bool blas_built_once = false; // True once the BLAS has been fully built; subsequent ticks can refit.

	RID owned_vb_full;
	uint32_t owned_vb_full_capacity = 0; // Bytes; grow-only.
	bool owned_vb_storage = false; // owned_vb_full is also a storage buffer (swept spheres read it).
	RID prev_pos_vb;
	uint64_t prev_pos_vb_address = 0; // Device address of prev_pos_vb, taken when it is allocated.
	uint32_t prev_pos_vb_capacity = 0; // Bytes; grow-only.
	// Copy of the mesh index buffer: RD frees a BLAS with its input buffers, so the BLAS must not read mesh-owned memory.
	RID owned_ib;
	uint32_t owned_ib_index_count = 0;
	RD::IndexBufferFormat owned_ib_format = RD::INDEX_BUFFER_FORMAT_UINT16;
	uint32_t cached_vertex_count = 0;
	uint32_t cached_full_size = 0;
	bool prev_pos_seeded = false; // False until the first owned->prev copy has run.
	bool prev_pos_current = false; // prev_pos_vb already equals the positions in owned_vb_full.
	bool diced = false; // prev_pos_vb holds a dice mesh's base triangles instead (RT_GEOM_FLAG_DICED).

	RTCaptureState capture; // Vertex capture held by this entry, for captured mesh surfaces.

	// Linear swept spheres of a strand surface (RTDeformedGeometrySource::swept_spheres): one point (centre,
	// radius) per four vertices, written from each new capture, and one segment per four triangles, the index
	// of its first point. Both are invalid while the surface is traced as triangles.
	RID lss_points;
	RID lss_segments;
	uint32_t lss_point_count = 0;
	uint32_t lss_segment_count = 0;
	bool lss_checked = false; // The surface's index layout was checked (since its last BLAS rebuild).
	// ptr->blas is a dice mesh's cluster BLAS (RTDisplacementDicer::get_cluster_blas()), owned by the dicer.
	bool dice_cluster = false;

	// Cluster BLAS rebuilt every frame (RTClusters), or null: ptr->blas is then that cluster BLAS's view, owned by
	// RTClusters and never freed as a plain BLAS.
	RTClusterInstance *cluster_instance = nullptr;
};

// A surface whose raster vertex() output is captured for the path tracer this frame.
// Made by `RenderRaytracing::prepare_vertex_captures`, drawn by the renderer, consumed by `build_tlas`.
struct RTCaptureRequest {
	const void *surf = nullptr; // RenderForwardClustered::GeometryInstanceSurfaceDataCache.
	RTVertexCapture::Layout layout; // Points and TBN block written by the capture draw.
	uint32_t arena_offset = 0; // Byte offset of the capture in the capture arena.
	bool recorded = false; // Set by the renderer once the capture draw is recorded; unrecorded requests count as pending.
	bool committed = false; // Set by build_tlas once the recorded capture replaced the surface's kept capture.
	void *cage_corners = nullptr; // Mesh surface drawn in place of the surface's own: its tetrahedral cage's corners.
	bool rest_records = false; // The rest record pass of a grass tile (RenderRaytracing::RestTile): 64 bytes a copy.
	// Mesh surface drawn in place of the surface's own: its dice mesh (tessellated displacement), drawn with the
	// vertex count the dicing wrote (RenderRaytracing::get_dice_draw_args).
	void *dice_surface = nullptr;
	// A MultiMesh record diced on its own (near the camera): the drawn instance the dice mesh is captured as, written
	// alone (DrawParams::vertex_count 0). UINT32_MAX for a mesh surface's dice mesh.
	uint32_t dice_record = UINT32_MAX;
	// Written in place of the capture arena, from its start: a rest record pass writes straight into its tile's next
	// records (RestTile::next_records), so its copies never take arena space.
	RID output;
};

// The path tracer's mesh LOD of a view (rendering/pathtracing/mesh_lod): threshold 0 = full detail.
struct RTLodView {
	float threshold = 0.0f;
	float distance_multiplier = 1.0f;
	bool orthogonal = false;
	Vector3 camera;
};

// Inputs of the plan passes of one view, read once per frame. Plans read engine state only through these and
// RenderRaytracing's read-only lookups, and write only their own arena records, so they can run on worker threads.
struct RTPlanContext {
	RendererRD::MeshStorage *mesh_storage = nullptr; // Read only.
	RendererRD::MaterialStorage *material_storage = nullptr; // Read only.
	const SceneShaderRaytracing *rt_shader = nullptr;
	const LocalVector<RTCaptureRequest> *captures = nullptr; // The view's capture requests; null while they are prepared.
	RTPlanVersions versions; // Global versions of the frame.
	RTVertexCapture::Stamps view_stamps; // Per-view capture inputs: frame, camera, mode and instance uniform versions.
	uint32_t rt_flags = 0; // SceneShaderRaytracing::RT_FLAG_* of the pipeline the view is traced with.
	uint32_t camera_visible_layers = 0xFFFFFFFFu; // Camera lane input of the instance masks.
	RTVertexCapture::Mode capture_mode = RTVertexCapture::MODE_DISABLED;
	const RTViewFrustum *frustum = nullptr; // Camera frustum of the view while its captures are prepared, else null.
	RTLodView lod; // The path tracer's mesh LOD of the view (rendering/pathtracing/mesh_lod).
	// Plans may update caches at their isolated points: material misses and first shader dependency analysis.
	bool allow_mutation = false;
};

// Per-instance records the merge bake reads: a MultiMesh or a 3D particle system.
struct RTInstanceSource {
	RID base; // MultiMesh or Particles RID.
	RID gpu_buffer; // Records: row-major 3x4 transform, then optional color and custom data.
	uint32_t count = 0; // Instances to bake.
	uint32_t stride = 0; // Floats per record.
	uint32_t current_offset = 0; // First record of this frame, in records (motion vector double buffering).
	uint32_t prev_offset = 0; // First record of the previous frame; equals current_offset when records aren't double buffered.
	uint32_t color_offset = UINT32_MAX; // Float offset of the instance color in a record; UINT32_MAX without colors.
	uint32_t custom_offset = UINT32_MAX; // Float offset of INSTANCE_CUSTOM in a record; UINT32_MAX without custom data.
	uint32_t trail_steps = 1; // Records per particle of a particle system with trails; particle_trails shaders read them all.
	bool several_records = false; // Drawn with several records a copy (_rt_drawn_instances()): particle trails, instance bones.
	uint64_t last_change = 0; // Changes whenever the records do.
	Vector3 dead_position; // Node-space point dead particles and unused copies collapse to; keeps BLAS bounds near the emitter, or the used copies.
	bool particles = false; // Particle systems have no triangle cap and no CPU fallback.
	bool world_space = false; // Records are already in world space; the TLAS instance uses identity.
	bool instanced = false; // multimesh_set_rt_instanced(): one TLAS entry per record, never a merged BLAS.
	bool merged = false; // multimesh_set_rt_merged(): one merged BLAS whatever the triangle cap (unless instanced).
	float offscreen_cull = 0.0f; // multimesh_set_rt_offscreen_cull(): degrees; records this small and off screen stay out.
};

// One billboard entry of multimesh_merge.glsl (std430 layout). Bases are columns in MultiMesh node space.
struct RTMergeBillboardParams {
	float facing[3][4] = {}; // Facing basis before particle rotation and scaling.
	float node_basis[3][4] = {}; // Node basis; keep_scale reads world scale from node_basis * instance basis.
	float fixed_size[4] = {}; // fixed_size scale at instance origin o: dot(xyz, o) + w.
	uint32_t mode = 0; // RenderingBillboard::Mode.
	uint32_t keep_scale = 0; // Non-zero to keep the instance world scale.
	uint32_t fixed_size_enabled = 0; // Non-zero to apply fixed_size.
	uint32_t custom_offset = UINT32_MAX; // Float offset of INSTANCE_CUSTOM in an instance record; UINT32_MAX without custom data.

	bool operator==(const RTMergeBillboardParams &p_other) const { return memcmp(this, &p_other, sizeof(*this)) == 0; }
	bool operator!=(const RTMergeBillboardParams &p_other) const { return !(*this == p_other); }
};
static_assert(sizeof(RTMergeBillboardParams) == 128, "Must match BillboardParams in multimesh_merge.glsl.");

// Per-frame inputs of a merged bake, besides the instance records.
struct RTMergeBakeInputs {
	uint32_t billboard_index = UINT32_MAX; // Into RTViewportState::merge_billboards; UINT32_MAX when not camera-dependent.
	uint32_t prev_billboard_index = UINT32_MAX; // Same, for the previous camera and node transform.
	bool bake_motion = false; // Also bake previous-frame positions for motion vectors.
	// The entry holds vertex() output captured in TLAS instance space instead of transformed mesh vertices.
	bool captured = false;
	// Byte offset of this view's capture in the capture arena; RT_OFFSET_NONE keeps the entry's last bake.
	uint32_t capture_offset = RT_OFFSET_NONE;
	RTVertexCapture::RestBlock rest_block = RTVertexCapture::REST_NONE; // What the capture also holds.
	bool rebuilds_only = false; // RTDeformedGeometrySource::rebuilds_only.
	// Mesh LOD level whose index buffer the merged BLAS replicates (rendering/pathtracing/mesh_lod): the level the
	// rasterizer draws the MultiMesh at. Its vertices are the whole mesh's, so a capture serves every level.
	uint32_t lod = 0;
	// A mesh part's thinned level (RenderRaytracing::assembly_parts()): every kept part record grows by this about its
	// origin, sqrt(part records / kept), as the vertex shader grows it. 1: none.
	float record_scale = 1.0f;
	// The source surface's opacity micromap, built (opacity-micromaps.md, merged MultiMeshes): a copy's triangles are the
	// source's in order, so the merged BLAS carries it through its per-triangle index replicated per copy. Used at LOD 0
	// or a level whose indices are the full mesh's (mesh_surface_lod_matches_base()). Null: none.
	RTOmmEntry *omm = nullptr;
};

// Replicated indices of one source surface and LOD, held by the merged MultiMesh entries tracing it (refs). copies
// only grows: a merge with more copies starts a bigger buffer, older entries keep theirs until they let it go.
struct RTSharedReplicatedIndices {
	RID buffer;
	uint32_t copies = 0; // Copies the buffer holds indices for.
	uint32_t refs = 0;
	bool filled = false; // Written by a merge dispatch (MergeShader::BAKE_INDICES_ONLY).
	bool retired = false; // A bigger buffer replaced it for new entries; freed with its last ref.
};

// Cache entry for a per-(MultiMesh, surface) merged BLAS.
// Vertex data (positions, normals, tangents, mesh attributes) is baked per instance; instance
// color and custom data are read from the instance records at hit time.
struct RTMergedMMEntry {
	// Merged vertex buffer: [float3 pos × N*V] + [packed TBN × N*V] (if mesh has normals).
	// The BLAS reads only the position section; the hit shader reads TBN via normal_byte_offset.
	RID merged_vtx_buffer;
	uint32_t vtx_capacity_bytes = 0;

	// Attributes (UVs, colours, CUSTOM0-3) are not copied: the hit reads the source mesh's at the copy's own vertex
	// (RT_GEOM_FLAG_SHARED_ATTRIBUTES), like a dynamic BLAS that only writes positions.

	// Replicated index buffer (uint32, copy r's indices offset by r * V), shared by every merge of the same source
	// surface and LOD: this entry's BLAS reads its first N * I indices. Null if non-indexed.
	RTSharedReplicatedIndices *shared_indices = nullptr;
	uint32_t index_count = 0; // Source indices per copy (0 if non-indexed): this entry's BLAS reads last_mm_count of them.
	// The micromap's per-triangle index replicated per copy (RTMergeBakeInputs::omm), shared like the indices; and the
	// serial of the micromap the BLAS was built with (0: none).
	RTSharedReplicatedIndices *omm_indices = nullptr;
	uint64_t omm_serial = 0;

	RID prev_pos_buffer; // Previous-frame float3 positions (N*V) for motion vectors.
	uint64_t prev_pos_address = 0; // Device address of prev_pos_buffer, taken when it is allocated.
	uint32_t prev_pos_capacity_bytes = 0;
	uint32_t motion_frame = UINT32_MAX; // Frame prev_pos_buffer was baked for; stale on any other frame.

	RID blas;
	RD::AccelerationStructureGeometry blas_geometry; // What blas was created over: a plant's one BLAS takes it too (RenderRaytracing::PlantBlas).
	BitField<RD::AccelerationStructureFlagBits> blas_flags = 0;
	uint64_t bake_serial = 0; // Another one with every bake.
	bool blas_behind = false; // The last bakes went to its plant's BLAS alone: built before it is traced again.
	uint32_t last_mm_count = 0;
	uint32_t last_surface_counter = 0;
	RTVertexCapture::RestBlock last_rest_block = RTVertexCapture::REST_NONE; // The merged buffer's (RTMergeBakeInputs::rest_block).
	uint32_t last_lod = 0; // The LOD level the replicated index buffer holds (RTMergeBakeInputs::lod).
	uint32_t last_used_frame = 0;
	// The frames a view bound this capture entry for its trace: the last, and the first without a break before it
	// (UINT32_MAX: never). The budgets' idle age counts from there (_rt_merged_mm_idle_frames()).
	uint32_t bound_frame = UINT32_MAX;
	uint32_t bound_since = UINT32_MAX;
	uint64_t cached_mm_last_change = 0;
	uint64_t source_id = 0; // Full RID id of the MultiMesh or particles it was built from: freed with them (prepare_frame).
	bool blas_built_once = false;
	bool indexed = false; // selects MODE_INDEXED vs MODE_NON_INDEXED variant
	RTSurfaceData surface; // Traced geometry over the merged buffers, without motion vectors or BLAS.
	bool surface_valid = false; // Cleared by structure changes; `surface` is rebuilt by the next traced use.
	RTMergeBillboardParams baked_billboard; // Billboard inputs of the last bake (camera-dependent entries only).
	RTCaptureState capture; // Vertex capture held by this entry, for captured MultiMesh and particle surfaces.
	// The capture budget's estimate of this entry's per-copy geometry (_update_capture_budget's formula: LOD 0, 20 B a
	// vertex, 64 B a triangle, per copy), against which the measured bytes calibrate the budget.
	uint64_t estimate_bytes = 0;
	// The memory of `blas`, for _measure_capture_memory(): of that structure, at that relocation serial.
	RID measured_blas;
	uint64_t measured_serial = UINT64_MAX;
	uint64_t measured_bytes = 0;
	// Cluster BLAS rebuilt every frame (RTClusters), or null: blas is then that cluster BLAS's view, owned by
	// RTClusters and never freed as a plain BLAS.
	RTClusterInstance *cluster_instance = nullptr;
};

// Surface of one geometry instance of a base resource: a camera-dependent merged MultiMesh surface (the bake
// depends on the node transform, so instances sharing a MultiMesh get separate entries), or a captured surface.
struct RTMMSurfaceKey {
	uint64_t multimesh_id = 0; // Full RID id of the MultiMesh or mesh, so a recycled slot never matches.
	uint64_t instance_id = 0; // Geometry instance identity.
	uint32_t surface_index = 0; // Mesh surface index.

	bool operator==(const RTMMSurfaceKey &p_other) const {
		return multimesh_id == p_other.multimesh_id && instance_id == p_other.instance_id && surface_index == p_other.surface_index;
	}

	uint32_t hash() const {
		return hash_fmix32(hash_murmur3_one_32(surface_index, hash_murmur3_one_64(instance_id, hash_murmur3_one_64(multimesh_id))));
	}
};

// Where an incremental prune of a HashMap<RTMMSurfaceKey, RID> resumes next frame.
struct RTHandleMapCursor {
	RTMMSurfaceKey key; // Next entry to check; the sweep restarts from the first entry when it is gone.
	bool valid = false; // False when the next check starts from the first entry.
};

// Incremental sweep over a RID_Owner: a snapshot of its RIDs, walked a bounded slice per frame.
struct RTPoolSweep {
	LocalVector<RID> pending; // RIDs owned when the snapshot was taken; freed ones fail get_or_null.
	uint32_t cursor = 0; // Next index into pending.
};

// Opacity micromaps (render_raytracing_omm.cpp, docs/ideas/opacity-micromaps.md). One micromap per mesh surface
// contents and alpha input of the hit group 0 alpha test, shared by every instance that traces them.
struct RTOmmKey {
	uint64_t mesh_id = 0; // Full RID id, so a recycled mesh slot never matches.
	uint32_t surface_index = 0;
	uint32_t surface_counter = 0; // The surface's RT invalidation counter.
	uint64_t texture_id = 0; // The RD texture the any-hit samples for alpha.
	uint32_t uv_scale[2] = {}; // Float bits.
	uint32_t uv_offset[2] = {};
	uint32_t albedo_alpha = 0;
	uint32_t threshold = 0;
	uint32_t opaque_unknown = 0; // 1: the shader may cut elsewhere (render_mode rt_opacity_albedo), opaque is unknown-opaque.
	// 1: over the surface's cluster LOD hierarchy triangles (MeshStorage::mesh_surface_get_cluster_dag's index buffer)
	// instead of LOD 0's, for the hierarchy's cluster templates (docs/ideas/cluster-opacity-micromaps.md "Hierarchy").
	uint32_t hierarchy = 0;

	bool operator==(const RTOmmKey &p_other) const {
		return hierarchy == p_other.hierarchy && mesh_id == p_other.mesh_id && surface_index == p_other.surface_index && surface_counter == p_other.surface_counter && texture_id == p_other.texture_id &&
				uv_scale[0] == p_other.uv_scale[0] && uv_scale[1] == p_other.uv_scale[1] && uv_offset[0] == p_other.uv_offset[0] && uv_offset[1] == p_other.uv_offset[1] &&
				albedo_alpha == p_other.albedo_alpha && threshold == p_other.threshold && opaque_unknown == p_other.opaque_unknown;
	}

	static uint32_t hash(const RTOmmKey &p_key) {
		uint32_t h = hash_murmur3_one_64(p_key.mesh_id);
		h = hash_murmur3_one_32(p_key.surface_index, h);
		h = hash_murmur3_one_32(p_key.surface_counter, h);
		h = hash_murmur3_one_64(p_key.texture_id, h);
		h = hash_murmur3_one_32(p_key.uv_scale[0], h);
		h = hash_murmur3_one_32(p_key.uv_scale[1], h);
		h = hash_murmur3_one_32(p_key.uv_offset[0], h);
		h = hash_murmur3_one_32(p_key.uv_offset[1], h);
		h = hash_murmur3_one_32(p_key.albedo_alpha, h);
		h = hash_murmur3_one_32(p_key.threshold, h);
		h = hash_murmur3_one_32(p_key.opaque_unknown, h);
		h = hash_murmur3_one_32(p_key.hierarchy, h);
		return hash_fmix32(h);
	}
};

struct RTOmmEntry {
	enum State {
		STATE_QUEUED, // Waits for its setup pass.
		STATE_SETUP, // The setup pass ran; its readback is in flight.
		STATE_BUILT, // The micromap is built; BLASes may carry it.
		STATE_FAILED, // Not baked (its surface or texture went away, or an allocation failed); the any-hit decides.
	};
	RTOmmKey key;
	State state = STATE_QUEUED;
	uint64_t serial = 0; // Unique over the run; mesh group keys refer to it by this.
	uint64_t ticket = 0; // The readback in flight.
	uint64_t built_frame = 0; // RD frame of the build; cluster templates read it by address only from the next one.
	uint32_t primitive_count = 0;
	uint32_t last_used_frame = 0;
	RID setup_buffer;
	RID micromap;
	RID index_buffer; // One int32 a primitive: a micromap entry or a special index.
	LocalVector<RD::MicromapUsage> index_usages; // The primitives' references per level, special indices left out.
	// Each primitive's subdivision level (0: a special index), so a BLAS over a subset of the primitives (a plain
	// cached cluster LOD level) can give the exact usage counts VK_EXT_opacity_micromap requires.
	LocalVector<uint8_t> primitive_levels;
	RTSurfaceData *surface = nullptr; // The surface's own BLAS with the micromap, for single-surface and expanded MultiMesh instances.
	LocalVector<RTMeshGroupKey> groups; // The mesh group BLASes that carry it.
	LocalVector<RID> deformed_blases; // Captured surfaces' classic BLASes built with it (RD frees them with it).
	uint32_t descriptors = 0;
	uint32_t special_primitives = 0;
	uint64_t micromap_bytes = 0;
	uint64_t known = 0; // Micro-triangles, from the bake's counts.
	uint64_t unknown = 0;
};

struct RTOmmPyramid {
	RID buffer;
	uint32_t level_count = 0;
	uint32_t last_used_frame = 0;
};

struct RTOmmReadback {
	uint64_t ticket = 0;
	bool stats = false;
	PackedByteArray data;
};

struct RTMaterialCacheEntry {
	RTMaterialData *ptr = nullptr;
	uint32_t last_used_frame = 0;
	uint32_t slot_checked_frame = 0; // Frame the hit group slot of a custom shader was last found current.
	uint16_t cached_counter = 0;
	uint32_t cached_rid_version = 0;
};

// Lookup key for per-viewport raytracing state.
//
// Shared viewports can trace different worlds into the same render buffers.
// The viewport RID keeps their TLAS / SSBO state separate.
struct RTViewportStateKey {
	RenderSceneBuffersRD *render_buffers = nullptr;
	RID viewport;
	RID environment;

	bool operator==(const RTViewportStateKey &p_other) const {
		return render_buffers == p_other.render_buffers &&
				viewport == p_other.viewport &&
				environment == p_other.environment;
	}

	bool operator!=(const RTViewportStateKey &p_other) const {
		return !(*this == p_other);
	}

	uint32_t hash() const {
		uint32_t h = hash_murmur3_one_64((uint64_t)(uintptr_t)render_buffers);
		h = hash_murmur3_one_64(viewport.get_id(), h);
		h = hash_murmur3_one_64(environment.get_id(), h);
		return hash_fmix32(h);
	}

	RTViewportStateKey() {}
	RTViewportStateKey(RenderSceneBuffersRD *p_render_buffers, RID p_viewport, RID p_environment) :
			render_buffers(p_render_buffers), viewport(p_viewport), environment(p_environment) {}
};

// Per-frame table compressing 20-bit render layers into the six
// shadow-caster group bits of the 8-bit TLAS instance mask. Two layer masks share a group iff they intersect the same
// subset of this frame's light shadow_caster_masks.
// SELF_SHADOWING casters get one extra group that only rays from SELF_SHADOWING receivers keep (RT_PARAM_SELF_SHADOW_MASK).
struct RTShadowGroupTable {
	LocalVector<uint32_t> caster_masks; // Distinct light shadow_caster_masks this frame.
	LocalVector<uint32_t> group_signatures; // Per group: which caster_masks it intersects.
	HashMap<uint32_t, uint32_t> signature_to_group;
	uint8_t self_shadow_bit = 0; // Group bit of SELF_SHADOWING casters; 0 when none this frame.
	// rendering/pathtracing/tiny_far_cull: the last group's bit becomes a camera-only lane. Tiny far instances move to it,
	// so camera rays still meet them while shadow and bounce rays do not (RenderRaytracing::_apply_tiny_far_cull()).
	// Set before reset(). A frame that needs the bit for its own casters takes it back: right shadows before cheaper ones.
	bool tiny_enabled = false;
	uint8_t tiny_bit = 0;

	static constexpr uint8_t group_bit(uint32_t p_group) { return uint8_t(1u << (2u + p_group)); }
	uint32_t group_capacity() const { return tiny_bit ? 5u : 6u; }

	void reset() {
		caster_masks.clear();
		group_signatures.clear();
		signature_to_group.clear();
		self_shadow_bit = 0;
		tiny_bit = tiny_enabled ? group_bit(5) : 0;
	}

	// Must run before group_bits_for_layers, so world groups never fill the slot or merge into it.
	void reserve_self_shadow_group() {
		ERR_FAIL_COND(!group_signatures.is_empty());
		self_shadow_bit = group_bit(0);
		group_signatures.push_back(0);
	}

	uint8_t self_shadow_bits_for_layers(uint32_t p_layers) {
		ERR_FAIL_COND_V(self_shadow_bit == 0, 0);
		group_signatures[0] |= signature_for_layers(p_layers);
		return self_shadow_bit;
	}

	void register_caster_mask(uint32_t p_caster_mask) {
		if (caster_masks.find(p_caster_mask) != -1) {
			return;
		}
		if (caster_masks.size() >= 31) {
			WARN_PRINT_ONCE("Raytracing: more than 31 distinct light shadow caster masks in a frame; extra lights will hit every shadow-caster group.");
			return;
		}
		caster_masks.push_back(p_caster_mask);
	}

	uint32_t signature_for_layers(uint32_t p_layers) const {
		uint32_t sig = 0;
		for (uint32_t i = 0; i < caster_masks.size(); i++) {
			if (p_layers & caster_masks[i]) {
				sig |= 1u << i;
			}
		}
		return sig;
	}

	// Lazily allocates a group per signature, the tiny lane's bit last; past 6 groups, merges into the
	// last one (conservative: shadows may over-cast, never go missing).
	uint8_t group_bits_for_layers(uint32_t p_layers) {
		uint32_t sig = signature_for_layers(p_layers);
		const uint32_t *found = signature_to_group.getptr(sig);
		uint32_t group;
		if (found) {
			group = *found;
		} else if (group_signatures.size() < 6u) {
			if (group_signatures.size() == group_capacity()) {
				tiny_bit = 0;
			}
			group = group_signatures.size();
			group_signatures.push_back(sig);
			signature_to_group.insert(sig, group);
		} else {
			WARN_PRINT_ONCE("Raytracing: more shadow-caster layer groups in a frame than the TLAS mask holds; merging (shadows may over-cast).");
			group = 5;
			group_signatures[group] |= sig;
			signature_to_group.insert(sig, group);
		}
		return group_bit(group);
	}

	uint8_t ray_mask_for_caster_mask(uint32_t p_caster_mask) const {
		int64_t idx = caster_masks.find(p_caster_mask);
		if (idx < 0) {
			return RT_SHADOW_GROUPS_MASK & ~tiny_bit; // Unregistered (overflow): hit every group.
		}
		uint8_t mask = 0;
		for (uint32_t g = 0; g < group_signatures.size(); g++) {
			if (group_signatures[g] & (1u << (uint32_t)idx)) {
				mask |= group_bit(g);
			}
		}
		return mask;
	}
};

// The entries of the main TLAS on the tiny lane (RTShadowGroupTable::tiny_bit). Only the build sees the lane's mask: every
// entry has its own mask back after it, so whatever writes an entry between two builds, wholly or in part, needs to know
// nothing of the lane.
struct RTTinyLane {
	LocalVector<uint8_t> own_masks; // By entry: its own mask when the last build had it on the lane, else 0.

	bool has(uint32_t p_entry) const { return p_entry < own_masks.size() && own_masks[p_entry] != 0; }

	// Room for p_count entries: after it, move() of different ones may run on several threads.
	void reserve(uint32_t p_count) {
		const uint32_t old_size = own_masks.size();
		if (p_count > old_size) {
			own_masks.resize(p_count);
			memset(own_masks.ptr() + old_size, 0, p_count - old_size);
		}
	}

	// Returns true when the entry's mask is not the one the last build had.
	bool move(uint32_t p_entry, uint8_t &r_mask, bool p_onto, uint8_t p_tiny_bit) {
		const bool was_on = has(p_entry);
		if (p_onto) {
			reserve(p_entry + 1);
			own_masks[p_entry] = r_mask;
			r_mask = p_tiny_bit;
		} else if (was_on) {
			own_masks[p_entry] = 0;
		}
		return p_onto != was_on;
	}

	// After the build.
	void restore(LocalVector<RD::AccelerationStructureInstance> &r_entries) const {
		for (uint32_t i = 0; i < MIN(own_masks.size(), r_entries.size()); i++) {
			if (own_masks[i] != 0) {
				r_entries[i].mask = own_masks[i];
			}
		}
	}
};

struct RTPersistentInstances; // render_raytracing_persistent.h
struct RTTlasScratch;

// The poses of a view's plants that rest or follow their cage (plant_poses.glsl, docs/ideas/resting-parts-sway.md).
struct RTPlantPoses {
	struct Range {
		uint32_t first = 0;
		uint32_t count = 0;
		uint32_t frame = 0; // The last one with a pose.
		bool keeps = false; // Its plants' RT_KEEP values lie beside their poses.
	};
	struct Group { // As Group in plant_poses.glsl.
		float o[12] = {};
		float rest_inverse[12] = {};
		uint32_t point_word = 0;
		uint32_t point_stride = 0;
		uint32_t first_pose = 0;
		uint32_t first = 0;
		uint32_t count = 0;
		uint32_t has_history = 0;
		uint32_t keep_word = UINT32_MAX;
		uint32_t pad = 0;
	};
	static_assert(sizeof(Group) == 128, "Must match Group in plant_poses.glsl.");
	struct Entry { // As Entry in plant_poses.glsl.
		uint32_t pose = 0;
		uint32_t id = 0;
		uint32_t mask_word = 0;
		uint32_t sbt_flags_word = 0;
		uint32_t blas[2] = {};
		uint32_t pad[2] = {};
	};
	static_assert(sizeof(Entry) == 32, "Must match Entry in plant_poses.glsl.");
	AHashMap<const void *, Range> ranges; // By surface cache: its MultiMesh's poses, one a drawn instance, kept between frames.
	uint32_t end = 0; // Of the ranges given out.
	uint32_t frame = 0; // Frames with poses.
	uint32_t written = 0; // The last whose poses the GPU was given to write.
	LocalVector<Group> groups; // This frame's.
	uint32_t count = 0; // Their poses.
	LocalVector<uint32_t> range_places; // Where in ranges the n-th captured plant was last frame.
	AHashMap<uint32_t, Range> by_assembly; // This frame's, by assembly group.
	uint64_t assembly_hash = 0; // Of by_assembly, and the one the kept entries were gathered for.
	uint64_t kept_hash = 0;
	uint64_t kept_relocation = UINT64_MAX;
	LocalVector<Entry> entries; // The slots' first, on the GPU while they stay as they are, then this frame's.
	uint32_t kept = 0;
	bool upload_kept = true;
	LocalVector<uint32_t> held_entries; // Out of the CPU's records during the build, and their masks.
	LocalVector<uint8_t> held_masks;
	Vector3 origin; // The trace origin last frame's poses are relative to, and this frame's.
	Vector3 origin_before;
	bool lost = false; // The buffer was made anew: no history.
	RID pose_buffer;
	uint32_t pose_capacity = 0; // Poses a frame.
	RID group_buffer;
	uint32_t group_capacity = 0;
	RID entry_buffer;
	uint32_t entry_capacity = 0; // Entries.

	void free_buffers() {
		for (RID *rid : { &pose_buffer, &group_buffer, &entry_buffer }) {
			if (rid->is_valid()) {
				RD::get_singleton()->free_rid(*rid);
				*rid = RID();
			}
		}
	}
};

// Per-viewport raytracing state.
//
// Each viewport has its own visibility set (frustum/LOD/visibility ranges), so
// the TLAS instance composition and per-instance SSBO contents differ across
// viewports. Sharing them caused the wrong `gl_InstanceCustomIndexEXT` to
// resolve to the wrong `geometries[]` / `materials[]` entries, dereferencing
// stale BDAs and faulting the GPU.
//
// Lifetime is tied to a `RenderSceneBuffersRD`: created lazily on first
// `build_tlas` for that viewport, freed via `RenderRaytracing::free_viewport_state`
// from `RenderBufferDataForwardClustered::free_data()`.
// The records of a displacing MultiMesh surface diced on their own in a view (RenderRaytracing::_apply_dice_records()),
// as hashes; 0: none.
struct RTDiceRecordSet {
	uint64_t wanted = 0; // Queued this frame.
	uint64_t collapsed = 0; // Left out of the merged capture last recorded; another set asks for it again until it is.
	uint64_t last_frame = 0;
};

struct RTViewportState {
	RenderSceneBuffersRD *render_buffers = nullptr;
	RTTraceContent trace_content; // Of its last trace, for the trace's dispatch sizing.
	uint32_t traced_features = 0; // RT_MATERIAL_FEATURE_* bits its last trace ran with (BERLENGA_PT_DISPATCH_LOG).
	float traced_thin_share = 0.0f; // rendering/pathtracing/thin_shadow_ray_share as traced, 0: off (the same log).
	RID tlas;
	uint32_t tlas_max_instances = 0;
	// This frame's cage block (RenderRaytracing::CageJob): TLAS index of its first record, and the device address of
	// the table giving each of its records' MultiMesh record (RT_GEOM_FLAG_CAGE_RECORD entries read it).
	uint32_t cage_record_first = 0;
	uint64_t cage_record_table_address = 0;
	uint32_t cage_record_sources_word = 0; // Where the per-record sources start in the record table (words); 0 without.
	uint64_t rest_tile_table_address = 0; // This frame's rest tile table (RenderRaytracing::rest_tile_table).
	uint32_t cage_record_poses_word = 0; // Where the per-record poses start in the record table (words); 0 without.
	RTPlantPoses plant_poses;
	RID tlas_transparent;
	uint32_t tlas_transparent_max_instances = 0;

	// Owned per state: the raster path's recycled scene UBO slots can race a
	// later pass's buffer_update against this state's in-flight RT dispatch.
	RID scene_ubo;
	uint32_t transparent_instance_count = 0;
	RTShadowGroupTable shadow_groups;

	RID geometry_buffer;
	uint32_t geometry_buffer_capacity = 0;
	RID motion_index_buffer;
	uint32_t motion_index_buffer_capacity = 0;
	RID motion_transform_buffer;
	uint32_t motion_transform_buffer_capacity = 0;

	// Camera-dependent merged MultiMesh surfaces, baked against this viewport's camera.
	HashMap<RTMMSurfaceKey, RID> billboard_mm_entries; // Handles into merged_mm_pool.
	RTHandleMapCursor billboard_mm_prune;
	LocalVector<RTMergeBillboardParams> merge_billboards; // This frame's entries, indexed by the merge push constant.
	RID merge_billboard_buffer;
	uint32_t merge_billboard_buffer_capacity = 0;

	// This frame's RT_GEOM_FLAG_ASSEMBLY entries' records (mesh parts under MultiMesh records), read by address. A
	// capture's owner record list (RTAssemblyRecords::owner_list_address) takes whole entries of it, 12 words each.
	LocalVector<RTAssemblyRecords> assembly_records;
	RID assembly_records_buffer;
	uint32_t assembly_records_capacity = 0; // In entries.
	uint64_t assembly_records_address = 0;
	// The instance records of MultiMesh copies captured without the rest of theirs (RenderRaytracing::CopySplit).
	LocalVector<float> split_records;
	RID split_records_buffer;
	uint32_t split_records_capacity = 0; // In floats.
	uint64_t split_records_address = 0;

	// Camera-dependent vertex captures, captured with this viewport's camera. Handles into deformed_pool for
	// meshes, into merged_mm_pool for MultiMesh and particle surfaces.
	HashMap<RTMMSurfaceKey, RID> capture_entries;
	HashMap<RTMMSurfaceKey, RID> captured_mm_entries;
	HashMap<const void *, RTDiceRecordSet> dice_record_sets; // By surface cache; kept across frames.
	RTHandleMapCursor capture_prune;
	RTHandleMapCursor captured_mm_prune;

	// Instance plans: plan_arenas[plan_current] is this frame's, the other last frame's.
	RTPlanArena plan_arenas[2];
	uint32_t plan_current = 0;
	uint64_t plan_frame = UINT64_MAX; // Frame plan_arenas[plan_current] was opened in.
	uint32_t plan_rt_flags = 0; // RTPlanContext::rt_flags the plans were made with.
	LocalVector<uint32_t> plan_lookup; // By instance rt_index: its record in last frame's arena, see rt_plan_lookup().

	// Persistent instance slots (rendering/pathtracing/persistent_instances); null while off.
	RTPersistentInstances *persistent = nullptr;

	RID light_buffer;
	uint32_t light_buffer_capacity = 0; // Lights.
	RID light_grid_buffer;
	// Light visibility memory (binding 44): a hash table of (place, light) -> recent
	// shadow-ray hits and tries, which light selection reads. Kept across frames.
	RID light_visibility_buffer;
	RID radiance_cache_buffer;
	// Binding 62: primary-hit coverage per plant record (RenderRaytracing::coverage_*), live while records are counted.
	RID coverage_buffer;
	uint32_t coverage_buffer_capacity = 0;
	bool coverage_live = false;
	uint32_t coverage_counter_offset = 0; // Byte offset of the counters, after the header.
	uint32_t coverage_slot_count = 0;
	// The path queue (binding 60, rendering/pathtracing/path_core 1 and 2): planes of path_queue_paths paths, the pool of
	// whole rows the path core runs at a time (RenderRaytracing::path_pool_paths()), a 16-byte stand-in (0) while unused.
	RID path_queue_buffer;
	uint32_t path_queue_paths = 0;
	uint64_t path_queue_bytes = 0;
	// rendering/pathtracing/path_core 2 (the wavefront): the paths its passes take, the pool's (the queue holds its region
	// after the planes, RenderRaytracing::RT_PATH_WAVEFRONT_*; 0 while unused), its shade kernels' indirect dispatches,
	// this frame's set-0 uniforms (its kernels' sets are made from them), and whether simulated gas is in this frame.
	uint32_t path_wf_capacity = 0;
	RID path_wf_args_buffer;
	// Binding 64 (rendering/pathtracing/cheap_camera_hits): where camera hits needed the whole shader (rt_cheap_refused).
	RID cheap_refused_buffer;
	Vector<RD::Uniform> scene_uniforms;
	bool volume_active = false;
	// The buffer also holds ORCA's per-frame map after the cells (RenderRaytracing::orca_wanted()).
	bool radiance_cache_has_orca = false;
	// Water caustics map (binding 46): made when first enabled, kept.
	RID caustics_buffer;
	uint32_t caustics_slot = 0; // written this frame
	bool caustics_history = false; // last frame wrote a slot
	bool caustics_ready = false; // something can trace this frame's photons: the trace, or their own variant once it is built
	bool caustics_active = false; // this frame writes a slot
	// Light reuse (binding 51, ReSTIR DI; raytracing_lights_inc.glsl): per-pixel reservoirs for two
	// frames, made at the internal size while enabled.
	RID light_reuse_buffer;
	Size2i light_reuse_size;
	uint32_t light_reuse_slot = 0; // written this frame
	bool light_reuse_history = false; // last frame wrote a slot at this size and anchor
	Vector3 light_reuse_origin; // the anchor last frame's reservoirs are relative to
	LocalVector<RID> light_reuse_lights; // light instances by index, last frame
	// Indirect light reuse (binding 52, ReSTIR GI; raytracing_indirect_reuse_inc.glsl): per-pixel
	// reservoirs for two frames and surface records, made at the internal size while enabled.
	RID indirect_reuse_buffer;
	Size2i indirect_reuse_size;
	uint32_t indirect_reuse_pair_vis = 0; // uints a pixel of the paired shifts' transmittances the buffer holds
	uint32_t indirect_reuse_slot = 0; // written this frame
	bool indirect_reuse_history = false; // last frame wrote a slot at this size and anchor
	Vector3 indirect_reuse_origin;
	LocalVector<RID> indirect_reuse_lights; // light instances by index, last frame
	// The sky's importance map (binding 55; rendering/pathtracing/sky_light_sampling), rebuilt each traced frame.
	RID sky_importance_buffer;
	uint32_t light_grid_buffer_capacity = 0; // uints.
	// The frame's bins of emissive triangles (0: none) and whether points are drawn on them (_update_emissive_pool()).
	uint32_t emissive_bins = 0;
	bool emissive_pool_wanted = false;
	RID volume_params_buffer; // RTVolumeParams and the blocks' densest texels (raytracing_volume_inc.glsl), binding 49.
	uint32_t volume_params_blocks = 0; // blocks it has room for
	uint64_t volume_majorants_version = 0; // the gas its maxima are of (RTSparseVolume::version), 0: none
	RID params_buffer;
	RID scene_uniform_set;

	RID fog_shadows_ubo;
	RID fog_shadows_uniform_set;

	// Decal volumes: one instance per selected decal, queried inline from closest-hit.
	RID decal_tlas;
	uint32_t decal_tlas_max_instances = 0;
	RID decal_buffer;
	uint32_t decal_buffer_capacity = 0; // Bytes; grow-only.
	uint32_t decal_count = 0;
	HashSet<RID> selected_decals; // Last frame's selection while over budget (hysteresis).

	uint32_t frame_counter = 0;
	uint32_t frames_untraced = 0; // Frames drawn raster since the last trace.

	// Camera-relative tracing: every position the trace sees is world minus this anchor, the
	// grid point nearest the camera on a grid of rendering/pathtracing/relative_origin_grid metres
	// (x and z). It moves only when the camera is 3/4 of a cell away. Zero when the setting is 0.
	Vector3 rt_origin;
	// The first directional light with a shadow, for BERLENGA_PT_RAY_COST (render_raytracing_ray_cost.h).
	Vector3 first_sun_direction; // towards it, zero without one
	float first_sun_radius = 0.0f; // radians
	bool sun_clearance_wanted = false; // rendering/pathtracing/sun_clearance_map: the haze's sun rays ask it this frame.
	LocalVector<AABB> shadow_caster_boxes; // World boxes of this frame's instances (empty: casts none), with it wanted.
	RTSunClearance sun_clearance;
	RID sun_clearance_texture;
	float sun_clearance_share = 0.0f; // Of the air it calls clear.
	uint8_t first_sun_mask = 0;
	bool rt_origin_valid = false;
	Vector3 build_eye; // The camera of the last TLAS build (RTTlasBuilder::_expect_after_cut()).
	bool build_eye_valid = false;

	// Off-screen cull band of MultiMeshes with multimesh_set_rt_offscreen_cull(): the camera frustum's side planes
	// widened by RT_CULL_BAND_GUARD degrees a side. Redone only when the camera turns or moves past the limits below,
	// so instances keep their persistent slots between; invalid for orthographic cameras.
	bool cull_band_valid = false;
	Transform3D cull_band_camera;
	// rendering/pathtracing/tiny_far_cull, set by build_tlas() for _apply_tiny_far_cull(): the eye (trace space), the
	// tangent of the angle an instance's bounding sphere must stay under, and the sun shadows' stretch.
	bool tiny_cull_valid = false;
	Vector3 tiny_cull_eye;
	float tiny_cull_tan = 0.0f;
	float tiny_cull_stretch = 1.0f;
	RTTinyLane tiny_lane;
	uint32_t tiny_culled = 0; // Entries on the tiny lane after the last build (render info).
	Plane cull_band_planes[4];

	// Set per frame: the screen-space sky texture was drawn and primary-ray
	// misses should read it instead of the prefiltered radiance octmap.
	bool sky_screen_enabled = false;
	// Set per frame with it: the screen sky is drawn after the trace (docs/ideas/pt-sky-after-trace.md). Misses leave
	// it out and write their throughput to RB_TEX_RT_SKY_WEIGHT; sky_after_trace_composite() adds sky x weight.
	bool sky_after_trace = false;
	Color default_bg_color; // The viewport clear color (ENV_BG_CLEAR_COLOR), from update_scene_ubo().
	// The transparent pass's traced light cache (#72): two image pairs, written in turn, and this frame's sky and bounce
	// rays, one a block of light_cache_block^3 cells (rendering/pathtracing/transparent_lighting/bounce_block).
	RID light_cache[5];
	Vector3i light_cache_size;
	int light_cache_block = 1;
	uint32_t light_cache_write = 0;
	bool light_cache_history = false;
	bool light_cache_active = false;
	bool light_cache_wanted = false; // Transparents that read it are drawn, or were lately, and its passes' pipeline is built.
	// Frames since a transparent was drawn. The grid is kept up for LIGHT_CACHE_KEPT_FRAMES, so a puff of smoke or a pane
	// that leaves the view for a moment comes back to settled cells.
	static constexpr uint32_t LIGHT_CACHE_KEPT_FRAMES = 30;
	uint32_t light_cache_idle_frames = LIGHT_CACHE_KEPT_FRAMES;
	float light_cache_near = 0.5;
	float light_cache_far = 150.0;
};

class RenderRaytracing {
	friend class RTDisplacementDicer;
	friend class RenderForwardClustered;
	friend class RenderForwardClusteredPT;
	friend class RTTlasBuilder;
	friend struct RTPersistentInstances;

	RTTlasScratch *tlas_scratch = nullptr; // The TLAS builder's lists, kept between builds.
	void _free_tlas_scratch();

	RenderForwardClustered *owner = nullptr;
	SceneShaderRaytracing *shader = nullptr;
	BindlessBlock *bindless_block = nullptr;

	RID bindless_uniform_set;

	// Caching (chunked sparse caches indexed by RID low bits / 256).
	Vector<RTCacheEntry *> surface_chunks;
	// Coarser levels of static surfaces, keyed (surface cache key << 8) | level; see process_surface_lod.
	HashMap<uint64_t, RTCacheEntry> surface_lod_cache;
	// A skinned surface's bone parts grouped by one merge level (multimesh_set_rt_bone_merges(); rigid-part-trees.md
	// step 5): the parts posed by one bone, traced as one BLAS of one geometry per part.
	struct RTBoneGroupSet {
		uint64_t reps_hash = 0; // Of the level's representatives: other ones regroup.
		uint32_t cached_counter = 0;
		uint32_t cached_rid_version = 0;
		uint32_t last_used_frame = 0;
		LocalVector<uint32_t> rep; // Per group: the bone that poses it.
		LocalVector<LocalVector<uint32_t>> parts; // Per group: its parts, in BLAS geometry order.
		// Per group of two parts or more: its BLAS and its geometries (one group entry); single parts trace their own.
		LocalVector<RTMeshGroupEntry> entries;
	};
	HashMap<uint64_t, RTBoneGroupSet> bone_group_sets; // Keys (surface cache key << 8) | level.
	// Cached cuts of static surfaces' cluster LOD hierarchies (rendering/pathtracing/cluster_lod_static): per surface
	// the levels' object-space error thresholds, and per (surface, level) a BLAS over that cut's own index buffer. See
	// get_dag_levels() and process_surface_dag_level().
public:
	static constexpr uint32_t DAG_MAX_LEVELS = 8;
	static constexpr uint32_t DAG_LOD_FLAG = 0x40; // _surface_lod's code for a cached hierarchy level (low bits: level).
	struct RTDagLevels {
		RID dag_index_buffer; // The hierarchy these levels were cut from (a rebuilt mesh has a new one).
		uint32_t level_count = 0; // Coarser levels; level 0 is the mesh itself.
		float threshold[DAG_MAX_LEVELS] = {};
		uint32_t triangles[DAG_MAX_LEVELS] = {};
		bool streamed = false; // Path traced pages: level 0 (the leaves) is a cached level built from pages too.
	};

private:
	struct RTDagLevelEntry {
		RTCacheEntry cache;
		RID index_buffer;
		// With cluster acceleration structures: the level as a cluster BLAS of RTClusters' pool (not owned), hit
		// shading reading the hierarchy's own index buffer. cluster_unsupported: the mesh can't (compressed positions).
		RTSurfaceData *cluster_ptr = nullptr;
		RID cluster_dag_index_buffer;
		// The mesh's buffers the cluster entry's addresses came from, and its vertex buffer as the level builds read it,
		// kept from creation: a streamed surface's later frames take them from here instead of the mesh's accessors,
		// which would make released buffers resident again (rendering/streaming/release_mesh_buffers).
		RTGeometrySources mesh_sources;
		RID vertex_buffer;
		uint32_t vertex_offset = 0;
		uint32_t vertex_stride = 0;
		bool cluster_unsupported = false;
		// A plain level's micromap references: its triangles' entries copied from the hierarchy's micromap index
		// buffer, and the micromap's serial (0: built without one).
		RID omm_index_buffer;
		uint64_t omm_serial = 0;
	};
	HashMap<uint32_t, RTDagLevels> dag_levels;
	HashMap<uint64_t, RTDagLevelEntry> dag_level_cache;
	void _free_dag_level(RTDagLevelEntry &r_entry);
	void _free_dag_level_cluster(RTDagLevelEntry &r_entry);
	void _free_dag_level_plain(RTDagLevelEntry &r_entry);
	uint32_t surface_evict_cursor = 0; // Next surface_chunks chunk _evict_surfaces checks.
	HashSet<uint32_t> captured_surface_keys; // Static cache keys of surfaces traced through a capture; their bare BLAS goes once unused.
	Vector<RTMaterialCacheEntry *> material_chunks;

	// Texture streaming (TextureStreaming): the feedback index of each material table entry (UINT32_MAX: none),
	// read by rt_streaming_report() so path traced hits report the mips they sample, as raster fragments do.
	RID streaming_index_buffer;
	uint32_t streaming_index_capacity = 0; // Entries; grow-only.
	LocalVector<uint32_t> streaming_index;
	uint32_t streaming_index_frame = UINT32_MAX;
	void _update_streaming_feedback();
	static void _texture_replaced_listener(void *p_self, RID p_old, RID p_new);

	// Merged MultiMesh BLAS cache and compute shader.
	struct MergeShader {
		enum Mode {
			MODE_NON_INDEXED = 0,
			MODE_INDEXED = 1,
			MODE_MAX,
		};
		// Matches BAKE_* in multimesh_merge.glsl.
		enum BakeFlags : uint32_t {
			BAKE_TBN = 1u, // Bake normals and tangents.
			BAKE_CAPTURED = 2u, // Copy positions and TBN from a vertex capture instead of transforming mesh vertices.
			BAKE_REST = 4u, // With BAKE_CAPTURED: also copy the capture's rest block (vertex() inputs) after the TBN block.
			BAKE_INDICES_ONLY = 8u, // MODE_INDEXED: write instance_count copies of the indices, no vertices.
		};
		MultimeshMergeShaderRD shader;
		RID version;
		RID version_shader[MODE_MAX];
		RID pipeline[MODE_MAX];
	} mm_merge_shader;

	struct MMSurfaceHandles {
		LocalVector<RID> per_surface; // Grown on demand; entry per touched surface index.
		uint32_t mm_validator = 0; // High 32 bits of MM RID id at last access.

		// Resolve / grow storage for `p_surface_index`.
		RID &surface_handle(uint32_t p_surface_index) {
			if (p_surface_index >= per_surface.size()) {
				per_surface.resize(p_surface_index + 1);
			}
			return per_surface[p_surface_index];
		}
	};
	LocalVector<MMSurfaceHandles> mm_handles;

	RID_Owner<RTDeformedCacheEntry> deformed_pool;
	RID_Owner<RTMergedMMEntry> merged_mm_pool;
	LocalVector<RID> measured_mm_entries; // _measure_capture_memory()'s.
	RTPoolSweep deformed_sweep; // TTL eviction of deformed_pool.
	RTPoolSweep merged_mm_sweep; // TTL eviction of merged_mm_pool.
	uint64_t merged_mm_resident_bytes = 0; // Last measure of merged_mm_pool (_evict_merged_mm_over_budget).
	uint32_t merged_mm_budget_evicted = 0; // Entries the resident budget freed since the last RT_MEM_STATS line.

	RTDeformedCacheEntry *_access_deformed_slot(RID &r_handle);
	RTDeformedCacheEntry *_access_capture_entry(RID &r_handle);
	RTMergedMMEntry *_access_merged_mm_slot(RID &r_handle);
	RTMergedMMEntry *_access_captured_mm_entry(RID &r_handle);
	void _free_deformed_entry(RID p_handle);

	// Vertex capture. The arena holds one RTVertexCapture::Layout per request of the current view, the params
	// buffer one RTVertexCapture::DrawParams per request. Both are freed in cleanup_caches; the params buffer is
	// grow-only, the arena is sized by _reserve_capture_arena.
	// Captures are kept in pool entries: camera-independent ones here, camera-dependent ones per viewport.
	// Mesh surfaces use deformed_pool entries, MultiMesh and particle surfaces merged_mm_pool entries.
	RID capture_arena;
	uint32_t capture_arena_capacity = 0;
	// BERLENGA_TLAS_CPU_STATS: MultiMesh copies written on the CPU, a row each, by why the GPU record pass did not take them.
	uint64_t cpu_copy_rows[8] = {};
	uint64_t capture_arena_used = 0; // Bytes the current view's capture requests take.
	uint64_t capture_arena_window_peak = 0; // Largest view's arena size since capture_arena_window_start.
	uint64_t capture_arena_window_start = 0; // OS ticks in msec.
	void _reserve_capture_arena(uint64_t p_size);
	RID capture_params_buffer;
	uint32_t capture_params_capacity = 0;
	uint64_t capture_stamp_counter = 0;
	int32_t capture_mode = -1; // RTVertexCapture::Mode of the last prepared view; -1 before the first.
	uint32_t capture_mode_version = 0; // Bumped whenever capture_mode changes.
	uint32_t capture_code_version_counter = 0; // Source of RTVertexCapture::ShaderTraits::code_version.
	HashMap<RTMMSurfaceKey, RID> shared_capture_entries; // Handles into deformed_pool.
	HashMap<RTMMSurfaceKey, RID> shared_captured_mm_entries; // Handles into merged_mm_pool.
	RTHandleMapCursor shared_capture_prune;
	RTHandleMapCursor shared_captured_mm_prune;

	// Capture state of one surface for the current view.
	struct CaptureBinding {
		RID entry; // Owned by shared_capture_entries / shared_captured_mm_entries or the viewport's maps.
		bool merged = false; // `entry` is in merged_mm_pool (MultiMesh or particle surface), else in deformed_pool.
		uint32_t request = UINT32_MAX; // Capture recorded this view; UINT32_MAX keeps the entry's last capture.
		bool rebuild = false; // Rebuild the BLAS from the new capture instead of refitting it.
		bool rebuilds_only = false; // RTDeformedGeometrySource::rebuilds_only.
		bool keeps_capture = false; // A rebuild for another set of owner records only: the last capture is traced until then.
		RTVertexCapture::Stamps inputs; // Committed to the entry once the request is recorded.
		void *dice_surface = nullptr; // The entry is built from the surface's dice mesh (tessellated displacement).
		uint32_t dice_record = UINT32_MAX; // A MultiMesh record diced on its own; its binding is in dice_record_bindings.
		uint32_t next_record = UINT32_MAX; // The surface's next record binding in dice_record_bindings.
	};
	struct CaptureCandidate {
		const void *surf = nullptr; // RenderForwardClustered::GeometryInstanceSurfaceDataCache.
		CaptureBinding binding;
		RTVertexCapture::Layout layout;
		Transform3D transform; // Capture space to world space.
		Vector3 dead_position; // Capture-space point culled instances collapse to.
	};
	LocalVector<CaptureCandidate> capture_candidates; // Per-view scratch: captured surfaces that are out of date.
	LocalVector<RTVertexCapture::DrawParams> capture_params; // Per-view scratch.
	struct RecaptureStats {
		static constexpr uint32_t CAUSES = 6; // RTVertexCapture::Dependency's bits.
		int interval = 0;
		int frames = 0;
		uint64_t asked = 0;
		uint64_t rebuilds = 0;
		uint64_t other = 0;
		uint64_t causes[CAUSES] = {};
		HashMap<const void *, uint32_t> shaders;
		HashMap<StringName, uint64_t> globals;
	} recapture_stats;
	void _count_recapture(const void *p_surface_cache, const RTVertexCapture::Stamps &p_kept, const RTVertexCapture::Stamps &p_inputs, uint32_t p_dependencies, bool p_rebuild);
	void _print_recapture_stats();
	LocalVector<CaptureBinding> capture_bindings; // Per-view scratch, indexed by the surface's rt_capture_binding.
	uint64_t capture_view = 1; // Number of the view capture_bindings belongs to; bumped when they are cleared. Surfaces start at 0.
	// The view is_rest_surface() measures against (set_rest_view()).
	struct RestView {
		Vector<Plane> planes;
		Vector3 points[8];
		Vector3 camera;
		float distance = 0.0f; // rendering/pathtracing/vertex_capture_rest_distance; 0 never rests.
		// Directions the shadowing directional lights shine along (two at most), under rendering/pathtracing/mesh_lod:
		// an out-of-view plant whose shadow can fall in view keeps its sway (_rest_view_sees()).
		Vector3 suns[2];
		uint32_t sun_count = 0;
	} rest_view;
	// Whether p_box, or the shadow it can cast along a directional light down to below its base, is in view.
	bool _rest_view_sees(const AABB &p_box) const;
	// The capture memory budget's state for this frame (_update_capture_budget).
	// The capture budget's hysteresis band: the share of its room that must be free before the captures grow back.
	static constexpr double CAPTURE_BUDGET_HYSTERESIS = 0.1;
	struct CaptureBudget {
		uint32_t frame = UINT32_MAX;
		float distance_squared = Math::INF; // Far-rest surfaces in view from here on rest.
		float grow_distance_squared = Math::INF; // Where the captures fit with the hysteresis margin to spare.
		float fit_distance_squared = Math::INF; // Last frame's distance as found, before the hysteresis.
		float held_distance_squared = Math::INF; // Last frame's distance, kept within the hysteresis band.
		uint64_t estimate = 0; // Bytes the captured far-rest surfaces in view would take, of those weighed.
		uint64_t reserved = 0; // Estimated bytes of captures the budget cannot rest (within the rest distance, or not far-rest).
		uint64_t reserved_near = 0; // Far-rest surfaces within the rest distance: budgeted nearest first, not reserved (printed only).
		uint64_t reserved_never = 0; // Of which surfaces whose shader never rests.
		uint64_t budget = 0; // The budget in bytes this frame, 0 with no cap.
		// Measured bytes of the resident captured merged entries (buffers and BLASes) over their estimates, from the
		// previous frame (_measure_capture_memory): the budget compares estimate x ratio, so it holds on the device's
		// real BLAS sizes (larger before compaction, and per driver) rather than on the 64 B a triangle guess.
		float ratio = 1.0f;
		bool ratio_seeded = false;
		uint64_t cage_bytes = 0; // Measured BLAS bytes of the tetrahedral cages (_measure_capture_memory).
		uint64_t measured = 0; // Bytes of those entries.
		bool over = false;
		float copies_distance_squared = Math::INF; // Copies of plants that have cages rest on them from here on
		uint64_t copies_triangles = 0; // (vertex_capture_triangle_budget, this value).
	} capture_budget;
	struct CaptureBudgetCandidate {
		float distance_squared = 0.0f;
		uint64_t bytes = 0;
		bool operator<(const CaptureBudgetCandidate &p_other) const { return distance_squared < p_other.distance_squared; }
	};
	LocalVector<CaptureBudgetCandidate> capture_budget_candidates; // Storage kept from frame to frame.
	// A MultiMesh whose copies can rest one by one, on their cages; its costs are a copy's.
	struct CaptureBudgetCopies {
		const void *inst = nullptr;
		float distance_squared = 0.0f; // Of the nearest point of its box.
		uint32_t count = 0;
		uint64_t bytes = 0;
		uint64_t triangles = 0; // Its mesh parts' too, once summed.
		bool waits = false; // For a cage to be built.
		bool operator<(const CaptureBudgetCopies &p_other) const { return distance_squared < p_other.distance_squared; }
	};
	// A captured mesh part under MultiMesh records, its costs an owner record's.
	struct CaptureBudgetRecords {
		const void *inst = nullptr;
		const RTRecordSplit *split = nullptr; // Null: whole, unless its plants' stems are split (CopySplit).
		uint64_t bytes = 0;
		uint64_t triangles = 0;
		float distance_squared = 0.0f; // Of the nearest point of its box,
		uint32_t count = 0; // and its owner records, for one without a split.
	};
	struct CaptureBudgetCopy {
		float distance_squared = 0.0f;
		uint64_t triangles = 0;
		bool operator<(const CaptureBudgetCopy &p_other) const { return distance_squared < p_other.distance_squared; }
	};
	LocalVector<CaptureBudgetCopies> capture_budget_copies;
	struct CaptureBudgetPlace {
		float distance_squared = 0.0f;
		uint32_t index = 0; // In capture_budget_copies.
		bool operator<(const CaptureBudgetPlace &p_other) const { return distance_squared != p_other.distance_squared ? distance_squared < p_other.distance_squared : index < p_other.index; }
	};
	LocalVector<CaptureBudgetPlace> capture_budget_order;
	LocalVector<CaptureBudgetRecords> capture_budget_records;
	AHashMap<uint64_t, uint64_t> capture_budget_part_triangles; // By MultiMesh RID id, of its plants' parts.
	LocalVector<CaptureBudgetCopy> capture_budget_pool;
	// What a run of instances adds to the budget (_update_capture_budget_records()).
	struct CaptureBudgetChunk {
		struct Sums {
			uint64_t total = 0;
			uint64_t reserved = 0;
			uint64_t reserved_near = 0;
			uint64_t reserved_never = 0;
			uint32_t left_out = 0;
			uint32_t past_limit = 0;
		} sums;
		LocalVector<CaptureBudgetCandidate> candidates;
		LocalVector<CaptureBudgetCopies> copies;
		LocalVector<CaptureBudgetRecords> records;
		LocalVector<uint32_t> serial; // Instances left for the serial pass.
		LocalVector<uint32_t> cage_instances; // Instances with a surface that could rest on an animated cage.

		void clear() {
			sums = Sums();
			candidates.clear();
			copies.clear();
			records.clear();
			serial.clear();
			cage_instances.clear();
		}
	};
	static constexpr uint32_t CAPTURE_BUDGET_CHUNK_SIZE = 1024;
	static constexpr uint32_t CAGE_CAPTURE_CHUNK_SIZE = 128; // Fewer: most of those listed are captured.
	LocalVector<CaptureBudgetChunk> capture_budget_chunks;
	// The view's instances with a surface that could rest on an animated cage, as the budget found them, so that
	// _collect_cage_captures() need not ask every instance again. Not listed when the budget did not run for this view.
	LocalVector<uint32_t> cage_instances;
	bool cage_instances_listed = false;
	void _update_capture_budget(const RenderDataRD *p_render_data);
	bool _update_capture_budget_records(const RenderDataRD *p_render_data, float p_limit_squared, bool p_read_all = false);
	bool _copies_have_cages(const void *p_inst, uint32_t p_mode, bool &r_waits) const;
	void _budget_copies(uint64_t p_triangle_budget);
	void _measure_capture_memory(uint32_t p_frame);

public:
	// A captured mesh part under MultiMesh records, split by owner record (plant-assemblies.md step 7c): the records
	// that keep the capture (wind) and those that rest on the rested levels (7a) and far planes (7d). Built once a
	// frame with the capture budget, under rendering/pathtracing/mesh_lod, for parts whose shader may rest
	// (rt_vertex_far_rest), and read by the capture plan, the capture draw and the TLAS builder alike.
	using RecordSplit = RTRecordSplit;
	// The split of the owner records p_owner (a MultiMesh RID), or null: every owner record is captured as before.
	const RecordSplit *record_split(RID p_owner) const {
		return record_splits_frame == capture_budget.frame ? record_splits.getptr(p_owner.get_id()) : nullptr;
	}
	// How the copies of a plain MultiMesh of swaying plants are traced once vertex_capture_triangle_budget is full: the
	// nearest from their captures, the others on their tetrahedral cages. By its MultiMesh's RID id, this frame.
	struct CopySplit {
		enum State {
			WHOLE, // As without a split.
			WAITS, // Whole until its cages are built.
			RESTS, // Every copy on its cage.
			SPLIT, // `records.captured` captured, the others on their cages.
		};
		State state = WHOLE;
		const void *inst = nullptr; // The one instance it holds for: a second one of the same MultiMesh stays whole.
		uint64_t triangles = 0; // A copy's.
		RecordSplit records;
	};
	CopySplit::State copies_state(const void *p_inst) const;
	// The same of the plants p_inst is a mesh part of (RenderingServer.mesh_set_parts), whose stems the split holds for.
	CopySplit::State stems_state(const void *p_inst) const;
	// The split p_inst's captures are to hold this frame, or null: every copy, or none.
	const RecordSplit *copy_split(const void *p_inst) const;
	// The split a capture of p_surf holds: of its instance's copies, or of its owner records.
	const RecordSplit *capture_split(const void *p_surf) const;
	uint32_t copies_waiting = 0; // MultiMeshes waiting for their cages this frame: stills wait with them.
	// The split the captured merged entry p_entry holds, or null: it holds every owner record.
	const RecordSplit *held_record_split(RID p_entry) const {
		const RTMergedMMEntry *entry = const_cast<RID_Owner<RTMergedMMEntry> &>(merged_mm_pool).get_or_null(p_entry);
		return entry && entry->capture.records.hash != 0 ? &entry->capture.records : nullptr;
	}
	RID get_capture_records_buffer() const { return capture_records_buffer; }

	// Far aggregates of a mesh part's far planes under MultiMesh records (plant-assemblies.md step 7f, after NVIDIA's
	// forest demo groups): the owner records binned by ground cell of their origin (node space), fixed while the
	// records don't change. A group past its planes' distance traces one MultiMesh the renderer keeps for it (records:
	// owner record x part record, merged into one BLAS) in place of one TLAS row per plant.
	static constexpr float PLANE_AGGREGATE_CELL = 128.0f; // Meters (node units), the demo's group cell.
	struct PlaneAggregateGroup {
		AABB box; // The group's plants' boxes, node space.
		float max_scale = 0.0f; // The largest record scale in it.
		uint32_t list_first = 0; // Its owner records: PlaneAggregates::records[list_first, + list_count).
		uint32_t list_count = 0;
		RID multimesh; // Its aggregate, made when first taken; RID() before.
		uint32_t multimesh_parts = 0; // Part records per owner record the aggregate was made with.
	};
	struct PlaneAggregates {
		uint64_t owner_change = 0;
		uint64_t part_change = 0;
		uint32_t owner_count = 0;
		AABB plant_box;
		LocalVector<PlaneAggregateGroup> groups;
		LocalVector<uint32_t> records;
		uint32_t last_used_frame = 0;
	};
	// The groups of the owner records p_owner (a MultiMesh) for its part p_part's far planes; rebuilt when either's
	// records or the plant's box change. Null when the owner's records can't be read.
	PlaneAggregates *plane_aggregates(RID p_owner, RID p_part, const AABB &p_plant_box);
	// Group p_group's aggregate MultiMesh with p_parts part records per owner record, made on first use.
	RID plane_aggregate_multimesh(PlaneAggregates &p_aggregates, uint32_t p_group, RID p_owner, RID p_part, uint32_t p_parts);
	// This frame's aggregates taken and the plants they trace, for BERLENGA_PLANE_AGGREGATE_STATS=N (a line every N frames).
	uint32_t plane_aggregates_taken = 0;
	uint32_t plane_aggregate_plants = 0;

private:
	HashMap<uint64_t, PlaneAggregates> plane_aggregate_cache; // By owner and part MultiMesh RID ids.
	void _free_plane_aggregates(PlaneAggregates &p_aggregates);
	void _sweep_plane_aggregates(uint32_t p_frame);
	HashMap<uint64_t, RecordSplit> record_splits; // By owner MultiMesh RID id.
	AHashMap<uint64_t, CopySplit> copy_splits; // Refilled every frame. By MultiMesh RID id.
	// How each MultiMesh's copies were traced last frame, by its RID id: a captured copy keeps its place until another is
	// clearly nearer, and one that changes over eases from one shape to the other.
	struct CopyHold {
		enum Kind : uint8_t {
			WHOLE, // Every copy captured.
			RESTED, // None.
			SPLIT, // As `held` says.
		};
		enum Held : uint8_t {
			CAGED,
			CAPTURED,
			LEAVING, // Captured until its blend is full.
		};
		uint32_t frame = 0;
		Kind kind = WHOLE;
		LocalVector<uint8_t> held; // Per copy, and its RTRecordSplit::cage_blend.
		LocalVector<uint8_t> blend;
	};
	AHashMap<uint64_t, CopyHold> copy_holds;
	LocalVector<uint64_t> copy_holds_gone;
	static constexpr double CAGE_BLEND_SECONDS = 0.3; // A leaf's swing takes about 1 s.
	const CopyHold *_copy_hold(uint64_t p_multimesh) const;
	void _choose_copies(uint64_t p_multimesh, CopySplit &r_copies, float p_cutoff, uint32_t p_step, int64_t &r_leaving_triangles);
	uint32_t record_splits_frame = UINT32_MAX;
	RecordSplit *_record_split_of(const void *p_inst, const RTLodView &p_lod, bool p_with_stems = false);
	// Whether a rested mesh part under MultiMesh records keeps its persistent slot: every surface of it would be traced from
	// its rest mesh again, no owner record of it captured, none waiting on its coverage to wake.
	bool slot_parts_hold(const void *p_inst) const;
	// Whether what the instance's own mesh gives a slot's entries still stands: no surface of it changed since
	// p_mesh_version, and no cage or micromap of it landed or went since p_change (mesh_changes).
	bool slot_mesh_holds(const void *p_inst, uint32_t p_mesh_version, uint64_t p_change) const;
	bool _owner_rests_by_motion(const void *p_inst, const RTLodView &p_lod) const;

public:
	// Coverage feedback (NVIDIA's forest demo, forest_3/forest_6: docs/ideas/mega-geometry-forest.md item 8): each
	// traced plant record of a split owner counts the primary hits it took on a quarter pixel grid (binding 62), read
	// back; an in-view plant that covered under COVERAGE_REST_PIXELS last time (hidden behind others or the ground)
	// rests from its capture, and wakes again at COVERAGE_WAKE_PIXELS. rendering/pathtracing/coverage_rest.
	static constexpr uint32_t COVERAGE_REST_PIXELS = 2; // The demo's minimalScreenCoverage / animMinimalScreenCoverage.
	static constexpr uint32_t COVERAGE_WAKE_PIXELS = 4; // Hysteresis: a plant at the edge would flip its capture set.
	struct CoverageSlot {
		uint64_t owner = 0;
		uint32_t record = 0;
	};
	// Gives this frame's geometry entry p_entry (index in geometry_data) p_count counted slots, one per copy group of
	// p_copy_divisor copies (copy = the hit's instance_record()), for owner p_owner's records p_records[0..p_count).
	void coverage_register(uint32_t p_entry, uint64_t p_owner, const uint32_t *p_records, uint32_t p_count, uint32_t p_copy_divisor);
	static bool coverage_wanted();

private:
	LocalVector<uint32_t> coverage_entry_words; // From coverage_first_entry: per entry its first slot and copy divisor.
	uint32_t coverage_first_entry = UINT32_MAX;
	LocalVector<CoverageSlot> coverage_slots; // This frame's slots.
	struct PlantCoverage {
		LocalVector<uint16_t> pixels; // Per owner record: covered pixels at the last read-back; UINT16_MAX unmeasured.
		LocalVector<uint8_t> resting; // Per owner record: 1 while it rests for its coverage (the hysteresis' state).
		uint32_t frame = 0; // Frame the read-back was traced in.
	};
	HashMap<uint64_t, PlantCoverage> plant_coverage; // By owner MultiMesh RID id.
	HashMap<uint64_t, LocalVector<CoverageSlot>> coverage_pending; // By read-back ticket.
	struct CoverageReadback {
		uint64_t ticket = 0;
		PackedByteArray data;
	};
	LocalVector<CoverageReadback> coverage_readbacks;
	uint64_t coverage_next_ticket = 0;
	uint32_t coverage_stats_rested = 0; // BERLENGA_COVERAGE_STATS: plants this frame's splits rested for their coverage.
	static void _on_coverage_read(const PackedByteArray &p_data, uint64_t p_ticket);
	void _apply_coverage_readbacks();
	void _upload_coverage(RTViewportState *p_state);
	bool thin_light_covered = false; // RT_MATERIAL_FEATURE_THIN_LIGHT_COVERED this frame.
	// Which traced materials let light through, and what the hits' light rays ran at them (BERLENGA_PT_LEAF_COUNT).
	void _count_leaf_materials(const RTViewportState *p_state);
	static void _on_leaf_count_read(const PackedByteArray &p_data);
	static void _on_sky_evenness_read(const PackedByteArray &p_data);
	// The owner record lists the capture draws read (RTCaptureDraw::record_list), per view.
	LocalVector<uint32_t> capture_record_words;
	RID capture_records_buffer;
	uint32_t capture_records_capacity = 0;
	bool cage_allowed(const void *p_surf) const;
	// Tetrahedral cages (render_raytracing_tet_cage.h, docs/ideas/tetrahedral-cages.md): per mesh surface, its pieces
	// as one internal mesh, tet by tet, and one BLAS per tet over that tet's triangles, shared by every instance traced
	// through the cage. Each tet is one TLAS instance.
	struct RTCageSurface {
		RID mesh; // Internal mesh of the pieces; each tet's range holds an even number of triangles.
		RTSurfaceData surface; // The whole piece mesh's geometry.
		LocalVector<RID> tet_blas;
		LocalVector<RT_GeometryData> tet_geometry; // surface.geometry narrowed to each tet's triangles.
		LocalVector<Vector3> tet_center; // Rest centroid of each tet, in mesh space.
		AABB rest_aabb; // The cage's corners at rest, in mesh space: the box the LOD pick tests against the view.
		// Animation: the cage's corners as a point mesh carrying their nearest mesh vertex's vertex() inputs, padded to
		// whole triangles for the capture draw; four corners and the rest inverse (3x4, mesh space to the tet's unit
		// frame) per tet.
		RID point_mesh;
		uint32_t corner_count = 0;
		// Four more points after them, around the height its mesh parts hang at (RenderingServer.mesh_set_parts()): the
		// affine that takes them where vertex() does is the pose of the whole plant (docs/ideas/resting-parts-sway.md).
		uint32_t pose_first = 0;
		Transform3D pose_inverse; // From mesh space to their frame.
		LocalVector<uint32_t> tet_corners;
		LocalVector<float> tet_rest_inverse;
		uint32_t table_first = 0; // First tet in the shared tet table (cage_tet_buffer).
		uint64_t table_serial = 0; // The serial it was written to the shared tables with.
		uint32_t rid_version = 0;
		uint32_t surface_counter = 0;
		uint64_t serial = 0; // Of the build it holds, unique: rows kept from an earlier one never match (CageEntryKey).
		uint32_t last_used_frame = 0;
		uint64_t piece_triangles = 0;
		// Levels (docs/ideas/cage-lod.md): L0, coarser grids, then the rigid level (one tet: a BLAS over all of L0's
		// pieces, moved by the affine of a reference tet near the mesh's bottom). Their tets follow each other in
		// tet_blas, tet_geometry, tet_center, tet_corners and tet_rest_inverse: level l's are [level_first[l],
		// level_first[l + 1]). The captured corners are L0's, then those only coarser levels use.
		LocalVector<uint32_t> level_first;
		LocalVector<RID> level_meshes; // Coarser levels' piece meshes.
		LocalVector<RTGeometrySources> level_sources;
		RID rigid_blas;
		uint32_t fine_corners = 0;
		// Per level from 1 on and L0 corner: four corners and weights that interpolate the corner in that level
		// (first corner UINT32_MAX when none of its tets holds it).
		LocalVector<uint32_t> interp_corners;
		LocalVector<float> interp_weights;
		uint32_t level_table_first = 0; // First level in the shared level table (cage_level_buffer).
		uint32_t interp_table_first = 0; // First interpolation in the shared table (cage_interp_buffer).
		uint32_t level_count() const { return level_first.is_empty() ? 0 : level_first.size() - 1; }
		uint32_t level_tet_count(uint32_t p_level) const { return level_first[p_level + 1] - level_first[p_level]; }
		// Until it is built: the squared distance from the camera to the nearest instance that wanted it, as of the last
		// frame one did. The nearest is built and uploaded first.
		float wanted_distance_squared = 0.0f;
		uint32_t wanted_frame = 0;
		bool tried = false; // Its build started (false while queued).
		bool building = false; // Its build runs on a worker thread.
		bool built = false; // Its build ran and gave a cage; else the plain mesh is traced.
	};
	struct CageRequest {
		uint32_t cache_key = 0;
		RID mesh;
		uint32_t surface_index = 0;
	};
	HashMap<uint32_t, RTCageSurface *> cage_surfaces; // By surface cache key.
	uint64_t cage_bytes_key = 0; // The cages' structures and relocation serial capture_budget.cage_bytes was added up for.
	LocalVector<CageRequest> cage_requests;
	// How long a cage may wait: its wanted_distance_squared, or infinity when its surface went or nobody asks for it.
	float _cage_wait_rank(const CageRequest &p_request) const;
	// A cage build's CPU half, run on a worker thread (_cage_build_task): every level's cage and its pieces encoded as a
	// mesh surface. The render thread reads the mesh before and makes the meshes and BLASes after.
	struct CageBuildLevel {
		RTTetCage cage;
		RenderingServerTypes::SurfaceData pieces;
		LocalVector<uint32_t> first; // Per tet, its first piece triangle in the encoded indices (each range padded even).
		LocalVector<uint32_t> count; // Per tet, its piece triangles.
		bool ok = false;
	};
	struct CageBuild {
		CageRequest request;
		uint32_t rid_version = 0;
		uint32_t surface_counter = 0;
		// The source mesh, read back over the next frames without waiting for the GPU (rendering/pathtracing/
		// tet_cage_async_build): the parts still to come, and its key in _rt_cage_reads. The task starts once none is.
		RenderingServerTypes::SurfaceData source;
		uint32_t reading = 0;
		uint64_t source_bytes = 0;
		uint64_t read_ticket = 0;
		// Inputs, owned by the task while it runs.
		Array arrays; // The task's own, from source.
		uint64_t format = 0;
		uint64_t flags = 0; // The pieces' format flags.
		PackedInt32Array indices;
		LocalVector<Vector3> positions;
		LocalVector<uint32_t> cage_indices;
		uint32_t max_levels = 2;
		// Outputs: L0, then the coarser levels kept.
		LocalVector<CageBuildLevel> levels;
		uint64_t usec = 0; // Worker time.
		int64_t task = -1;
		bool waited = false;
		// Render thread: each level's piece mesh, uploaded one a view, then taken by the surface.
		LocalVector<RID> meshes;
		uint64_t uploaded_bytes = 0; // Of the levels uploaded so far (the last step's cost, _cage_step_bytes).
		uint64_t render_usec = 0;
	};
	LocalVector<CageBuild *> cage_builds; // Running or done, not yet finished on the render thread.
	bool tet_cages = false; // rendering/pathtracing/tet_cages.
	// Animated cages: per view, the rested surfaces whose cage corners are captured this frame.
	struct CageCapture {
		uint32_t request = 0;
		uint32_t arena_word = 0; // First float of its corners in the capture arena.
		uint32_t corner_stride = 0; // Points per drawn instance.
		uint32_t pose = UINT32_MAX; // Drawn instance 0's pose, when its plants' are worked out.
	};
	// The captured pose points of a MultiMesh's plants (RTCageSurface::pose_first), by plant mesh instance: what moves
	// the parts that rest while their stems follow their cage (plant_poses.glsl).
	struct PlantPoseCapture {
		const void *surf = nullptr;
		uint32_t capture = 0; // Its place in cage_captures.
		uint32_t assembly_group = 0; // GeometryInstance::set_assembly_group(); 0: no parts, only motion.
		uint32_t point_word = 0;
		uint32_t point_stride = 0; // Floats.
		uint32_t keep_word = UINT32_MAX; // First word of its copies' RT_KEEP values; UINT32_MAX: none.
		uint32_t count = 0; // Drawn instances.
		Transform3D pose_inverse;
		Transform3D capture_to_world;
	};
	LocalVector<PlantPoseCapture> plant_pose_captures; // This view's.
	// A surface whose cage corners _collect_cage_captures() captures, as if at the start of the arena.
	struct CageCaptureDraft {
		RTCaptureRequest request;
		RTVertexCapture::DrawParams params;
		PlantPoseCapture pose;
	};
	LocalVector<LocalVector<CageCaptureDraft>> cage_capture_drafts; // By chunk of the instances asked.
	struct PlantPosesShader {
		PlantPosesShaderRD shader;
		RID version;
		RID version_shader;
		RID pipeline;
	} plant_poses_shader;
	// Plants changing between their capture and their cage: each listed one's captured points go part of the way to where
	// its cage puts them (RTRecordSplit::cage_blend), once all of this view's captures are drawn.
	struct CaptureEase {
		uint32_t request = 0; // The plant's capture and its cage corners' (requests of this view).
		uint32_t corner_request = 0;
		struct Push { // As Params in capture_ease.glsl.
			float pose_inverse[12] = {};
			uint32_t position_word = 0;
			uint32_t tbn_word = 0;
			uint32_t rest_position_word = 0;
			uint32_t rest_tbn_word = 0;
			uint32_t count = 0;
			uint32_t tbn_stride = 0;
			uint32_t corner_word = 0;
			uint32_t rest_corner_word = 0;
			uint32_t pose_first = 0;
			uint32_t tet_first = 0;
			uint32_t tet_count = 0;
			float weight = 0.0f;
		} push;
		static_assert(sizeof(Push) == 96, "Must match Params in capture_ease.glsl.");
	};
	LocalVector<CaptureEase> capture_eases; // This view's.
	struct CaptureEaseShader {
		CaptureEaseShaderRD shader;
		RID version;
		RID version_shader;
		RID pipeline;
	} capture_ease_shader;
	void _collect_capture_eases(const LocalVector<RTCaptureRequest> &p_requests, uint64_t &r_arena_size);
	void _open_plant_poses(RTViewportState *p_state, const LocalVector<RTCaptureRequest> &p_requests);
	void _gather_plant_poses(RTViewportState *p_state, RTPersistentInstances *p_persistent);
	void _print_plant_pose_stats(const RTPlantPoses &p_poses, const RTPersistentInstances *p_persistent) const;
	enum PlantPoseMode : uint32_t {
		PLANT_POSE_POSES,
		PLANT_POSE_RECORDS,
		PLANT_POSE_MOTION,
	};
	bool _write_plant_poses(RTViewportState *p_state, Span<PlantPoseMode> p_modes, uint32_t p_record_first, uint32_t p_key_base);

	// In the order they were queued, and kept until the next view's are: while the same plants sway, frame after frame,
	// each finds its place without a hash lookup.
	AHashMap<const void *, CageCapture> cage_captures;
	bool cage_captures_listed = false; // They are this view's.
	uint32_t cage_captures_same = 0; // How many kept their place.
	const CageCapture *_find_cage_capture(const void *p_surf) const { return cage_captures_listed ? cage_captures.getptr(p_surf) : nullptr; }
	// Per drawn instance of an animated cage, the inputs of its tets' TLAS records (tet_cage_transforms.glsl). Its
	// tets are records record_first on of the cage block that follows the TLAS's other records; tet t's custom index
	// is entry_base + t.
	struct CageJob {
		float o[12] = {}; // Capture space to trace space, rows.
		uint32_t corner_word = 0;
		uint32_t level_first = 0; // First of its cage's levels in the level table.
		uint32_t level_count = 0;
		uint32_t record_first = 0;
		uint32_t entry_base = 0;
		uint32_t mask_word = 0; // The record's id and mask word, mask bits only.
		uint32_t sbt_flags_word = 0; // The record's hit group offset and flags word.
		uint32_t mm_record = 0; // Its MultiMesh record, for shared entries (RT_GEOM_FLAG_CAGE_RECORD).
		uint32_t record_count = 0; // Its level's tet count.
		uint32_t fine_corners = 0;
		uint32_t level = 0; // Picked on the CPU from read-back errors (docs/ideas/cage-lod.md).
		// Partitioned records: its partition (RD::acceleration_structure_tlas_place_gpu_records()); global by default.
		uint32_t partition = UINT32_MAX;
		uint32_t mm_source = 0; // Its MultiMesh's slot in the cage record sources, for entries shared across MultiMeshes.
		// CPU only: entry_base is a persistent row (RTPersistentInstances::RowBlock), not one of this frame's.
		uint32_t persistent_rows = 0;
		uint32_t pose = 0; // Its plant's pose plus one (PlantPoseCapture), 0 without.
		uint32_t pad = 0;
	};
	static_assert(sizeof(CageJob) == 112, "Must match Job in tet_cage_transforms.glsl.");
	// What the kept jobs of one MultiMesh surface share in a frame (RTPersistentInstances::CageRun). A kept job on the GPU
	// holds its place in it: corner_word is its drawn instance, record_first counts from the group's, mm_source is the group.
	struct CageGroup {
		uint32_t corner_word = 0;
		uint32_t corner_stride = 0; // Floats a copy.
		uint32_t level_first = 0;
		uint32_t record_first = 0;
		uint32_t mm_source = 0;
		uint32_t pose = 0; // Its first plant's pose plus one, 0 without.
		uint32_t live = 0; // 0: its jobs write nothing this frame.
		uint32_t pad = 0;
	};
	static_assert(sizeof(CageGroup) == 32, "Must match Group in tet_cage_transforms.glsl.");
	LocalVector<CageJob> cage_jobs;
	RTPersistentInstances *kept_mm_jobs = nullptr; // This view's slots, when the record pass runs their kept jobs from the GPU,
	uint32_t kept_mm_first = 0; // and the first record of theirs.
	RTPersistentInstances *kept_cages = nullptr; // This view's slots, when the cage pass runs their kept jobs from the GPU.
	uint32_t cage_record_count = 0; // Records in this view's cage block.
	uint32_t cage_record_count_last = 0; // The last TLAS build's cage tet records (RT_CAGE_LOD_STATS).
	uint64_t cage_jobs_by_level[4] = {}; // RT_CAGE_LOD_STATS: cage jobs and their tet records per level since the last line.
	uint64_t cage_records_by_level[4] = {};
	uint64_t cage_off_view_jobs_by_level[4] = {}; // Of those, the copies neither in view nor shadowing it.
	uint32_t cage_records_size = 0; // Bytes of one record in cage_records_buffer (the driver's instance record size).
	// Tet entries shared by every record of the MultiMesh surfaces of one cage, by CageEntryKey: their first entry.
	// Every word a shared tet entry takes from its copy, so MultiMeshes of one mesh (grass tiles) share one set.
	// Per level: a level's rows are pushed when its first copy uses it. With persistent instances, every level's rows are
	// one block kept between frames (RTPersistentInstances::RowBlock).
	struct CageEntryKey {
		const void *cage = nullptr;
		uint64_t cage_serial = 0; // Another cage may be built at the address, or another build land in it.
		const void *mat_data = nullptr;
		uint32_t geometry_flags = 0; // Facing and self-shadowing.
		uint32_t material_flags = 0;
		uint32_t layers = 0;
		uint32_t uniforms_ofs = 0;
		uint32_t material_slot = 0;
		uint32_t alpha_bits = 0;
		uint32_t record_layout = 0;
		uint32_t level = 0;
		bool operator==(const CageEntryKey &p_other) const {
			return cage == p_other.cage && cage_serial == p_other.cage_serial && mat_data == p_other.mat_data && geometry_flags == p_other.geometry_flags && material_flags == p_other.material_flags &&
					layers == p_other.layers && uniforms_ofs == p_other.uniforms_ofs && material_slot == p_other.material_slot && alpha_bits == p_other.alpha_bits &&
					record_layout == p_other.record_layout && level == p_other.level;
		}
		static uint32_t hash(const CageEntryKey &p_key) {
			uint32_t h = hash_murmur3_one_64(uint64_t(p_key.cage));
			h = hash_murmur3_one_64(p_key.cage_serial, h);
			h = hash_murmur3_one_64(uint64_t(p_key.mat_data), h);
			h = hash_murmur3_one_32(p_key.geometry_flags, h);
			h = hash_murmur3_one_32(p_key.material_flags, h);
			h = hash_murmur3_one_32(p_key.layers, h);
			h = hash_murmur3_one_32(p_key.uniforms_ofs, h);
			h = hash_murmur3_one_32(p_key.material_slot, h);
			h = hash_murmur3_one_32(p_key.alpha_bits, h);
			h = hash_murmur3_one_32(p_key.level, h);
			return hash_fmix32(hash_murmur3_one_32(p_key.record_layout, h));
		}
	};
	HashMap<CageEntryKey, uint32_t, CageEntryKey> cage_shared_entries;
	// The MultiMesh record buffers shared entries read their records from: per copy, its job's mm_source names one.
	// They follow the record table and its per-record sources in the table buffer (rt_cage_records.w).
	LocalVector<uint64_t> cage_record_sources;
	HashMap<uint64_t, uint32_t> cage_record_source_slots;
	uint32_t cage_record_sources_capacity = 0;
	LocalVector<uint32_t> cage_table_corners; // The shared tet table; a cage that goes leaves a hole (_update_cage_table()).
	LocalVector<float> cage_table_rest;
	LocalVector<uint32_t> cage_table_blas; // Per table tet, its BLAS address as the record holds it (two words).
	LocalVector<uint32_t> cage_table_levels; // Per level: first table tet, tet count, first tet within its cage, first interpolation.
	LocalVector<uint32_t> cage_table_interp; // Per interpolation: four corners, then four weights' bits.
	RID cage_level_buffer;
	RID cage_interp_buffer;
	uint32_t cage_level_capacity = 0;
	uint32_t cage_interp_capacity = 0;
	// Cage level of detail (docs/ideas/cage-lod.md): rendering/pathtracing/tet_cage_lod, tet_cage_lod_pixel_error,
	// env RT_CAGE_LOD (-1 keeps L0, 0 to 3 forces a level). Set per view in build_tlas.
	int32_t cage_lod_mode = -2; // -2: pick by error; -1: L0; 0 on: that level (clamped).
	float cage_lod_tolerance = 0.0f; // Pixel error times the size of a pixel at 1 m.
	Vector3 cage_lod_camera; // Trace space.
	// Per drawn copy (surface, drawn instance), its level and the last frame it was traced; the cage pass writes each
	// job's level errors and distance, read back a few frames later to pick the next levels.
	struct CageLod {
		uint8_t level = 0;
		uint32_t frame = 0;
	};
	// Side by side, as every copy's is read once a frame (_apply_cage_lod_readbacks()): the map gives a key's index.
	LocalVector<CageLod> cage_lods;
	LocalVector<uint32_t> cage_lods_free;
	HashMap<uint64_t, uint32_t> cage_lod_levels;
	CageLod *_find_cage_lod(uint64_t p_key) {
		const uint32_t *index = cage_lod_levels.getptr(p_key);
		return index ? &cage_lods[*index] : nullptr;
	}
	CageLod *_add_cage_lod(uint64_t p_key);
	// BERLENGA_TLAS_CPU_STATS: since the last RT_CAGE_CPU line.
	struct CageStats {
		uint32_t tables_written = 0;
		uint32_t cages_added = 0;
		uint64_t levels_read = 0;
		uint64_t level_lookups = 0;
	} cage_stats;
	// The keys of the last read-back in its order, and their indices: the next one's are nearly all the same, so few are
	// looked up again. Emptied when a level is dropped.
	struct CageLodSlot {
		uint64_t key = 0;
		uint32_t index = UINT32_MAX;
	};
	LocalVector<CageLodSlot> cage_lod_order;
	// Keys whose level this frame's read-backs changed, for the jobs kept in persistent slots (stage C4); base: the
	// changes cleared before (RTPersistentInstances::cage_lod_cursor counts the ones a view has taken).
	LocalVector<uint64_t> cage_lod_changed;
	uint64_t cage_lod_changed_base = 0;
	LocalVector<uint64_t> cage_job_keys; // Per job this view.
	LocalVector<float> cage_job_scales; // Per job this view: its tolerance factor.
	float cage_lod_off_view_scale = 1.0f; // rendering/pathtracing/tet_cage_lod_off_view_scale.
	struct CageLodReadback {
		uint64_t ticket = 0;
		PackedByteArray data;
	};
	struct CageLodPending {
		Vector<uint64_t> kept_keys; // Of the jobs kept on the GPU, whose errors come first (0: not live).
		Vector<float> kept_scales;
		LocalVector<uint64_t> keys; // Of the frame's own.
		LocalVector<float> scales; // Per job: its tolerance factor (tet_cage_lod_off_view_scale when off view, else 1).
		float tolerance = 0.0f;
	};
	HashMap<uint64_t, CageLodPending> cage_lod_pending;
	LocalVector<CageLodReadback> cage_lod_readbacks;
	uint64_t cage_lod_next_ticket = 1;
	RID cage_error_buffer;
	uint32_t cage_error_capacity = 0;
	static void _on_cage_errors_read(const PackedByteArray &p_data, uint64_t p_ticket);
	void _apply_cage_lod_readbacks();
	RID cage_tet_buffer;
	RID cage_rest_buffer;
	RID cage_blas_buffer;
	RID cage_job_buffer;
	RID cage_no_groups_buffer; // Bound for the frame's own jobs.
	RID cage_records_buffer; // The cage block, in the driver's record layout.
	RID cage_record_table_buffer; // Per cage block record, its job's mm_record (device address).
	uint64_t cage_record_table_address = 0;
	uint32_t cage_tet_capacity = 0;
	uint32_t cage_rest_capacity = 0;
	uint32_t cage_blas_capacity = 0;
	uint32_t cage_job_capacity = 0;
	uint32_t cage_records_capacity = 0; // Records.
	uint64_t cage_table_version = UINT64_MAX;
	uint64_t cage_table_relocation = UINT64_MAX;
	bool cage_gpu_records = false; // The driver's records are 64 bytes with Vulkan's layout and the pass is ready.
	struct CageShader {
		TetCageTransformsShaderRD shader;
		RID version;
		RID version_shader;
		RID pipeline;
	} cage_shader;
	struct SkyCompositeShader {
		RaytracingSkyCompositeShaderRD shader;
		RID version;
		RID version_shader;
		RID pipeline;
	} sky_composite_shader;
	struct GuideFlattenShader {
		RaytracingRrGuideFlattenShaderRD shader;
		RID version;
		RID version_shader;
		RID pipeline;
	} guide_flatten_shader;
	// The densest texel of each block of simulated gas (raytracing_volume_majorants.glsl).
	struct VolumeMajorantsShader {
		RaytracingVolumeMajorantsShaderRD shader;
		RID version;
		RID version_shader;
		RID pipeline;
	} volume_majorants_shader;
	// Instanced MultiMesh copies whose TLAS records the GPU writes from their record buffer
	// (rendering/pathtracing/gpu_tlas_records, multimesh_tlas_records.glsl; docs/ideas/gpu-tlas-records.md). Their
	// records sit in the cage block (record_first counts on from cage_record_count) and share one entry per level and
	// mirroring, which finds each copy's MultiMesh record in the cage record table.
	static constexpr uint32_t MM_RECORD_LEVELS = 8;
	struct MMRecordJob {
		float node[12] = {}; // Node transform, trace space, rows.
		float sphere[4] = {}; // Surface bounding sphere in mesh space.
		uint32_t record_first = 0; // This frame's jobs, until the pass places them (MMRecordPlace).
		uint32_t count = 0;
		uint32_t mm_first = 0; // Float offset of its first record in the MultiMesh buffer.
		uint32_t mm_stride = 0;
		uint32_t level_count = 1;
		uint32_t mask_word = 0;
		uint32_t sbt_flags_word[2] = {}; // Not mirrored, mirrored.
		uint32_t entries[2 * MM_RECORD_LEVELS] = {};
		uint32_t blas[2 * MM_RECORD_LEVELS] = {}; // Per level, the BLAS address words as a record holds them.
		float switches[MM_RECORD_LEVELS] = {};
		float cull_tan = 0.0f;
		uint32_t pad0 = 0;
		uint32_t mm_address[2] = {}; // Device address of its MultiMesh's record buffer (_address_mm_record_job()).
		// Partitioned records: its partition (RD::acceleration_structure_tlas_place_gpu_records()); global by default.
		uint32_t partition = UINT32_MAX;
		uint32_t tiny_mask_word = 0; // tiny_far_cull: the mask of a tiny copy, top 8 bits. 0: its copies keep theirs.
		uint32_t pad[2] = {};
	};
	static_assert(sizeof(MMRecordJob) == 288, "Must match Job in multimesh_tlas_records.glsl.");
	// A job's place in the pass's one dispatch, which finds a workgroup's job by first_group.
	struct MMRecordPlace {
		uint32_t first_group = 0;
		uint32_t record_first = 0;
		uint32_t job = 0;
	};
	struct MMRecordView {
		float planes[16] = {}; // Cull band side planes, trace space: normal, distance.
		float cull_eye[4] = {}; // Cull band camera, trace space; w: RT_CULL_BAND_MOVE.
		float lod_camera[4] = {}; // Trace space; w: 1 to pick levels by distance.
		float tiny_eye[4] = {}; // tiny_far_cull's camera, trace space; w: radius over distance below which a copy is tiny.
	};
	LocalVector<MMRecordJob> mm_record_jobs;
	LocalVector<RID> mm_record_job_buffers; // Per job, its MultiMesh's record buffer.
	static bool _address_mm_record_job(MMRecordJob &r_job, RID p_buffer);
	MMRecordView mm_record_view;
	RID mm_record_job_buffer;
	uint32_t mm_record_job_capacity = 0;
	RID mm_record_place_buffer;
	uint32_t mm_record_place_capacity = 0;
	RID mm_record_view_buffer;
	bool mm_gpu_records = false; // The pass is ready and the driver's records have a layout it writes.
	struct MMRecordsShader {
		MultimeshTlasRecordsShaderRD shader;
		RID version;
		RID version_shader;
		RID pipeline;
	} mm_records_shader;
	bool _write_mm_records(uint32_t p_key_base, uint32_t p_row_offset, uint32_t p_poses_word);
	// Grass rest variants (render_mode rt_vertex_rest_variants, RenderingServer.instance_set_rt_rest_variants;
	// docs/ideas/grass-rest-variants.md). Each variant (a one-copy MultiMesh the cull lists apart) is captured once with
	// IN_RT_REST; a tile past the rest distance then traces each copy as an instance of its variant's BLAS, through
	// node x record x RT_REST_TRANSFORM, instead of a capture of its own. The record pass writes each copy's variant and
	// transform into the tile's rest records, kept until its inputs change; rest_records_compact.glsl then lists the
	// live copies (those with a variant), and only those get TLAS records.
	struct RestTile {
		// The records the TLAS uses: 64 bytes a copy (RT_REST_TRANSFORM's rows, then RT_REST_VARIANT), then the live list,
		// 4 bytes a copy, then with `keeps` the RT_KEEP_* values, RTVertexCapture::KEPT_WORDS a copy.
		RID records;
		uint64_t address = 0;
		uint32_t copies = 0; // Copies the records hold.
		uint32_t capacity = 0; // Copies the buffer holds.
		uint32_t live = 0; // Copies on the live list, read back from the compaction.
		// The records of the latest record pass, until its live count is back: then they swap with the ones above, so a
		// tile keeps tracing while its records are redone.
		RID next_records;
		uint32_t next_copies = 0;
		uint32_t next_capacity = 0;
		uint32_t generation = 0; // Record passes copied in: a read-back count of an older one is dropped.
		RTVertexCapture::Stamps inputs; // Of the latest record pass.
		uint64_t multimesh = 0; // Its MultiMesh's id: a surface cache reused for another starts over.
		uint64_t set = 0; // Its variant set (RenderGeometryInstanceBase::rt_rest_variant_set) and its size when recorded.
		uint32_t variant_count = 0;
		bool keeps = false; // Its material writes RT_KEEP_0.
		uint32_t frame = 0; // Last frame it was listed.
		uint32_t recorded_frame = 0; // Frame of the latest record pass: refreshes go oldest first.
		Vector3 record_camera; // The main camera's position vertex() read in it (RT_REST_VIEW_ERROR).
		// The view whose camera its records follow (RestViewState::key), the last frame that view listed it, and its squared
		// distance then: of several views in a frame, the nearest.
		const void *view = nullptr;
		uint32_t view_frame = 0;
		float view_distance_squared = 0.0f;
		bool ready = false; // It has records with their live count.
		bool counting = false; // The latest record pass's live count is on its way back.
		// What places the live copies (rest_records_compact.glsl's hash) and the MultiMesh's last_change they were
		// recorded with, of the records traced and of the latest record pass.
		uint64_t hash = 0;
		uint64_t mm_change = 0;
		uint64_t next_mm_change = 0;
		uint32_t changed_frame = 0; // Frame its traced records last changed (kept ones don't count).
		// The next records are counted and differ, but place the same copies: the patch is traced with the records it was
		// baked from until the new ones are baked (_rest_tile_patch()), then both change in one frame.
		bool next_ready = false;
		uint32_t next_live = 0;
		uint64_t next_hash = 0;
		// Its grass patch (rendering/pathtracing/grass_patches; docs/ideas/grass-patches.md): the live copies of the
		// traced records baked into one BLAS. Traced only while patch_current and made of the set's variants as they are.
		RID patch_vertices; // float3 a vertex, vertices_per_blade a live copy.
		uint32_t patch_vertex_capacity = 0; // Vertices.
		RTSharedReplicatedIndices *patch_indices = nullptr;
		RID patch_blas;
		uint64_t patch_variants = 0; // RestPatchSet::version it was baked from.
		uint32_t patch_blades = 0;
		uint32_t patch_frame = 0; // Frame it was baked.
		Vector3i patch_origin; // In the node's space, whole metres: its vertices are relative to it (_rest_patch_origin()).
		bool patch_transient = false; // Baked while the view moved: not compacted.
		bool patch_current = false;
	};
	HashMap<const void *, RestTile> rest_tiles; // By surface cache.
	// Per variant set (RenderGeometryInstanceBase::rt_rest_variant_set): every variant captured when the TLAS was last
	// built. A tile rests on its variants only then (is_rest_surface()).
	HashMap<uint64_t, bool> rest_sets_ready;
	// This frame's record passes, written into their tiles' next records: request index and copies, per surface cache.
	struct RestRecordCopy {
		const void *surf = nullptr;
		uint32_t request = 0;
		uint32_t copies = 0;
		uint64_t set = 0;
		uint32_t variant_count = 0;
		RTVertexCapture::Stamps inputs;
		Vector3 camera;
		RID mm_buffer; // The MultiMesh's records, hashed with the rest records.
		uint32_t mm_first = 0;
		uint32_t mm_stride = 0;
		uint64_t mm_change = 0;
	};
	LocalVector<RestRecordCopy> rest_record_copies;
	// A tile whose records are missing or out of date (_collect_rest_records()).
	struct RestRecordCandidate {
		const void *surf = nullptr; // Its key in rest_tiles.
		RTVertexCapture::Layout layout;
		RTVertexCapture::Stamps inputs;
		Transform3D transform;
		float distance_squared = 0.0f;
		uint64_t set = 0;
		uint32_t variant_count = 0;
		bool refresh = false; // Has records already: after the tiles without, oldest first.
		uint32_t recorded_frame = 0;
		Vector3 camera;
		RID mm_buffer;
		uint32_t mm_first = 0;
		uint32_t mm_stride = 0;
		uint64_t mm_change = 0;
		bool operator<(const RestRecordCandidate &p_other) const {
			if (refresh != p_other.refresh) {
				return !refresh;
			}
			return refresh ? recorded_frame < p_other.recorded_frame : distance_squared < p_other.distance_squared;
		}
	};
	LocalVector<RestRecordCandidate> rest_record_candidates; // Kept for its storage, as measured_mm_entries is.
	// Live counts of the tiles compacted in one frame, read back a few frames later (_apply_rest_live_counts()).
	struct RestLivePending {
		LocalVector<const void *> tiles;
		LocalVector<uint32_t> generations;
	};
	HashMap<uint64_t, RestLivePending> rest_live_pending; // By read-back ticket.
	struct RestLiveReadback {
		uint64_t ticket = 0;
		PackedByteArray data;
	};
	LocalVector<RestLiveReadback> rest_live_readbacks;
	uint64_t rest_live_next_ticket = 0;
	RID rest_live_count_buffer;
	uint32_t rest_live_count_capacity = 0;
	// rendering/pathtracing/path_core 2's sort (raytracing_path_sort.glsl), and the bindless set of each shade kernel's
	// shader (BindlessBlock::create_uniform_set(): the block releases them when it swaps).
	struct PathSortShader {
		RaytracingPathSortShaderRD shader;
		RID version;
		RID version_shader;
		RID pipeline;
	} path_sort_shader;
	HashMap<RID, RID> path_wf_bindless_sets;
	struct RestCompactShader {
		RestRecordsCompactShaderRD shader;
		RID version;
		RID version_shader;
		RID pipeline;
	} rest_compact_shader;
	static void _on_rest_live_counts_read(const PackedByteArray &p_data, uint64_t p_ticket);
	void _apply_rest_live_counts();
	static void _radiance_cache_sample_read(const PackedByteArray &p_data);
	static void _bounce_count_read(const PackedByteArray &p_data);
	static void _take_next_rest_records(RestTile &r_tile);
	// Per variant's geometry instance: its captured entry, the BLAS rested copies trace. Kept from build to build while
	// its capture stays as it is (_keep_rest_variant()); one no build lists any more goes (_update_rest_sets_ready()).
	struct RestVariantGeometry {
		RT_GeometryData geometry;
		RTGeometrySources sources;
		RID blas;
		void *mesh_surface = nullptr;
		uint32_t surface_counter = 0;
		bool omm = false; // Its BLAS has an opacity micromap.
		uint64_t build = 0; // The last TLAS build that listed it (rest_variant_build).
		// What it was filled from: the same values mean the same geometry.
		const void *surf = nullptr; // Null: not to be kept.
		uint64_t generation = 0;
		RID entry;
		uint64_t bake_serial = 0;
	};
	// Entering a variant may move the others, and RestPatchSet::first points into it: nothing may be entered between
	// _update_rest_sets_ready() and the end of the TLAS build.
	AHashMap<const void *, RestVariantGeometry> rest_variant_geometry;
	uint64_t rest_variant_build = 0;
	uint32_t rest_variants_listed = 0; // Entries of rest_variant_geometry this build listed.
	bool _rest_variant_holds(const void *p_inst, const RestVariantGeometry &p_variant);
	bool _keep_rest_variant(const void *p_inst);
	LocalVector<uint32_t> rest_variant_table; // Per variant of a job: entry, mirrored entry, BLAS address (2 words).
	LocalVector<uint32_t> rest_tile_table; // Per tile slot: instance data address (2), layout, records address (2), first record, live list, pad.
	RID rest_variant_table_buffer;
	uint32_t rest_variant_table_capacity = 0;
	RID rest_tile_table_buffer;
	uint32_t rest_tile_table_capacity = 0;
	uint64_t rest_tile_table_address = 0;

	// Grass patches: what a variant set's tiles bake from this frame (_update_rest_sets_ready()). version changes when a
	// variant is captured again; 0: the set's tiles trace their copies as instances.
	struct RestPatchSet {
		uint64_t version = 0;
		bool settled = false; // No variant captured this frame: their positions are written.
		uint32_t vertex_count = 0; // Of a blade, the same for every variant.
		uint32_t primitive_count = 0;
		const RestVariantGeometry *first = nullptr;
		uint32_t variant_first = UINT32_MAX; // In rest_patch_variants, once a tile of the set is baked this frame.
	};
	HashMap<uint64_t, RestPatchSet> rest_patch_sets;
	struct RestVariantCapture {
		uint64_t serial = 0;
		uint32_t frame = 0;
	};
	AHashMap<const void *, RestVariantCapture> rest_variant_captures; // Each variant's last capture, by geometry instance.
	uint64_t rest_variant_serial = 0;
	struct RestPatchBake {
		RID output; // The patch's positions, or (without records) a blade mesh's shared indices.
		RID records;
		RID mm_buffer;
		uint32_t push[16] = {};
	};
	LocalVector<RestPatchBake> rest_patch_bakes; // This frame's.
	LocalVector<uint32_t> rest_patch_variants; // Addresses of the variants' positions, 2 words each.
	RID rest_patch_variant_buffer;
	uint32_t rest_patch_variant_capacity = 0;
	uint64_t rest_patch_triangles = 0; // Queued this frame (RT_REST_PATCH_TRIANGLES_PER_FRAME).
	// Tiles whose new records waited for that budget this frame, and in the last one: while any waits, no tile's records
	// are refreshed again, so every tile gets its turn.
	uint32_t rest_patches_waiting = 0;
	uint32_t rest_patches_waited = 0;
	// The path traced views that list rest tiles, by render buffers.
	struct RestViewState {
		const void *key = nullptr;
		uint32_t frame = 0; // Last frame it was drawn.
		Vector3 camera; // Its main camera then.
		Vector3 still_camera; // Where it last stood still.
		bool jumped = false; // It moved RT_REST_CUT_DISTANCE in that frame: again in the next one is speed, not a cut.
	};
	LocalVector<RestViewState> rest_views;
	// Frames since any view moved (RT_REST_PATCH_STILL_FRAMES), and since one appeared or jumped (RT_REST_CUT_FRAMES).
	// Both start out long ago.
	uint32_t rest_moved_frame = UINT32_MAX / 2;
	uint32_t rest_cut_frame = UINT32_MAX / 2;
	struct RestPatchShader {
		enum Mode {
			MODE_VERTICES,
			MODE_INDICES,
			MODE_MAX,
		};
		RestPatchBakeShaderRD shader;
		RID version;
		RID version_shader[MODE_MAX];
		RID pipeline[MODE_MAX];
	} rest_patch_shader;
	// Summed between two RT_GRASS_PATCHES lines (BERLENGA_TLAS_CPU_STATS).
	uint64_t rest_patch_stats[6] = {}; // Tiles and blades traced as patches, as instances; patches and triangles baked.
	bool _rest_tile_patch(RestTile &r_tile, const RTInstanceSource &p_source, const LocalVector<RenderGeometryInstance *> &p_variants, LocalVector<RID> &r_dirty_blas_list);
	void _bake_rest_patches();
	void _free_rest_patch(RestTile &r_tile);
	bool _rests_far(const void *p_surf) const;
	bool _rest_variants_ready(const void *p_surf) const;
	bool _rest_variants_waiting(const void *p_surf) const;
	bool _rest_distance_test(const void *p_surf, bool p_off_view) const;
	void _collect_rest_records(const RenderDataRD *p_render_data, const RTPlanContext &p_ctx, LocalVector<RTCaptureRequest> &r_requests, uint64_t &r_arena_size);
	void _upload_rest_tables(RTViewportState *p_state);
#ifdef DEBUG_ENABLED
	void _check_trace_addresses(const RTViewportState *p_state);
#endif
	void _free_rest_tiles();
	void _collect_cage_captures(const RenderDataRD *p_render_data, RTVertexCapture::Mode p_mode, LocalVector<RTCaptureRequest> &r_requests, uint64_t &r_arena_size);
	void _update_cage_table();
	bool _write_cage_transforms(RTViewportState *p_state, uint32_t p_key_base, RID p_tlas);
	// Partitioned TLASes: each GPU record job's partition in p_tlas's next build, by where it stands.
	void _place_gpu_record_jobs(RID p_tlas);
	// The sky's importance map for its light sample (sky_importance.glsl). Variant 1 reads an array radiance map.
	struct SkyImportanceShader {
		SkyImportanceShaderRD shader;
		RID version;
		RID version_shader[2];
		RID pipeline[2];
	} sky_importance_shader;
	void _update_sky_importance(RTViewportState *p_state, RID p_radiance_texture, float p_border_size, bool p_array, bool p_by_need);
	// The emissive surfaces' triangles summed by the light they send, and the frame's pool of points on them
	// (rendering/pathtracing/emissive_light_pool): emissive_pool.glsl.
	enum EmissivePoolMode {
		EMISSIVE_POOL_WEIGH,
		EMISSIVE_POOL_SUM,
		EMISSIVE_POOL_DRAW,
		EMISSIVE_POOL_MODES,
	};
	struct EmissivePoolShader {
		EmissivePoolShaderRD shader;
		RID version;
		RID version_shader[EMISSIVE_POOL_MODES];
		RID pipeline[EMISSIVE_POOL_MODES];
		RID bindless_set;
		uint64_t bindless_version = UINT64_MAX;
	} emissive_pool_shader;
	void _update_emissive_pool(RTViewportState *p_state);
	static void _rt_ir_pairing_tables(uint32_t *r_dst);
	void _free_cage_buffers();
	uint64_t cage_version = 0; // Changes whenever a cage lands or goes, or cages are switched: instances trace anew.
	bool _start_cage_build(const CageRequest &p_request, const RTCageSurface &p_cage, bool p_async);
	static void _cage_build_task(void *p_build);
	void _finish_cage_surface(CageBuild &p_build, RTCageSurface &r_cage, LocalVector<RID> &r_dirty_blas_list);
	void _wait_cage_builds();
	static void _on_cage_source_read(const PackedByteArray &p_data, uint32_t p_part, uint64_t p_ticket);
	void _run_cage_build(CageBuild *p_build);
	void _free_cage_build(CageBuild *p_build);
	bool _step_cage_build(CageBuild *p_build, LocalVector<RID> &r_dirty_blas_list, bool p_all);
	static uint64_t _cage_level_bytes(const CageBuildLevel &p_level);
	static uint64_t _cage_step_bytes(const CageBuild &p_build);
	void _build_requested_cages(LocalVector<RID> &r_dirty_blas_list);
	void _free_cage_surface(RTCageSurface &r_cage);
	void _evict_cage_surfaces(uint32_t p_frame);
	void _clear_capture_bindings();
	void _bind_capture(const void *p_surf, const CaptureBinding &p_binding);
	CaptureBinding *_capture_binding(const void *p_surf);
	void _update_capture_mode(RTVertexCapture::Mode p_mode);
	// Reads only, so plans call it on workers; r_scratch memoizes the per-shader global uniform stamp.
	static RTVertexCapture::Stamps _capture_inputs(RTPlanScratch &r_scratch, const void *p_surface_cache, uint32_t p_dependencies, const RTVertexCapture::Stamps &p_view, const RTVertexCapture::Stamps &p_kept, const RTVertexCapture::Layout &p_layout, uint64_t p_instances);
	RTCaptureState *_capture_state(const CaptureBinding &p_binding);
	const RTCaptureState *_peek_capture_state(const CaptureBinding &p_binding) const;
	void _reset_capture_entry(const CaptureBinding &p_binding);
	void _free_capture_entry_map(HashMap<RTMMSurfaceKey, RID> &r_map, bool p_merged);
	RID _surface_material_rid(const void *p_surf) const;
	RTMaterialData *_surface_material(const void *p_surf);
	// True when _commit_capture would return a binding for p_surf, without committing.
	bool _peek_captured(const void *p_surf, const LocalVector<RTCaptureRequest> &p_captures) const;
	void _count_moving_copies(const RTViewportState *p_state, const RenderDataRD *p_render_data, const LocalVector<RTCaptureRequest> &p_captures) const;
	CaptureBinding *_commit_capture(const void *p_surf, LocalVector<RTCaptureRequest> &r_captures, RTCaptureRequest *&r_recorded);
	CaptureBinding *_commit_binding(const void *p_surf, CaptureBinding *p_binding, LocalVector<RTCaptureRequest> &r_captures, RTCaptureRequest *&r_recorded);
	void _fill_captured_source(const void *p_surf, CaptureBinding &p_binding, const RTCaptureRequest *p_recorded, RTDeformedGeometrySource &r_source);
	bool _resolve_captured_source(const void *p_surf, LocalVector<RTCaptureRequest> &r_captures, RTDeformedGeometrySource &r_source);
	bool _resolve_captured_mm(const void *p_surf, LocalVector<RTCaptureRequest> &r_captures, RID &r_entry, RTSchedulerAction &r_action, RTMergeBakeInputs &r_bake);
	void _snapshot_captured_positions(RTMergedMMEntry &r_entry, uint32_t p_copies, uint32_t p_copies_per_record, uint32_t p_vertex_count, uint32_t p_surface_counter, uint32_t p_capture_offset);
	// Captured merges of this view, rebaked by copying their capture into the merged vertex buffer
	// (_build_merged_mm_blas()). Copied after the merge compute list, which RD forbids copies inside
	// (flush_merged_capture_copies()).
	struct MergedCaptureCopy {
		RID dst;
		uint32_t src_offset = 0;
		uint32_t bytes = 0;
	};
	LocalVector<MergedCaptureCopy> merged_capture_copies;
	void flush_merged_capture_copies();
	void _free_merged_mm_entry(RID p_handle);
	void _evict_merged_mm_entry(RID p_handle, uint32_t p_frame);
	void _print_mem_stats(uint32_t p_frame);
	void _evict_merged_mm_over_budget(uint32_t p_frame);
	uint32_t mem_stats_pending_surfaces = 0; // Summed over the frame's views for RT_MEM_STATS.
	uint64_t trace_primitives = 0; // Primitives and instances in this frame's TLAS (largest view), for the trace's dispatch sizing.
	uint32_t trace_instances = 0;

public:
	// What the last TLAS build put in the trace: the path tracer's dispatch sizing treats a sharp change (hair or a
	// dense mesh joining the trace, one scene swapped for another) as a new, unmeasured cost.
	uint64_t get_trace_primitives() const { return trace_primitives; }
	uint32_t get_trace_instances() const { return trace_instances; }
	void note_trace_content(uint64_t p_primitives, uint32_t p_instances) {
		trace_primitives = p_primitives;
		trace_instances = p_instances;
	}

private:
	RID &_shared_merged_mm_handle(const RTInstanceSource &p_source, uint32_t p_surface_key);

	// Dynamic BLAS scheduling (particles, camera-dependent MultiMesh, vertex captures). Budgets are shared by all viewports of a frame.
	RTDynamicScheduler dynamic_scheduler;
	// Bounds of the points captured for scheduled items (capture_bounds.glsl), read back a few frames later for the
	// scheduler's refit-by-bounds rule (RTDynamicScheduler::apply_measured_area).
	struct CaptureBoundsShader {
		CaptureBoundsShaderRD shader;
		RID version;
		RID version_shader;
		RID pipeline;
	} capture_bounds_shader;
	// Must match Job and Chunk in capture_bounds.glsl (std430).
	struct CaptureBoundsJob {
		uint32_t position_word = 0;
		uint32_t point_count = 0;
		uint32_t pad[2] = {};
		uint32_t bounds_min[4] = {};
		uint32_t bounds_max[4] = {};
	};
	static_assert(sizeof(CaptureBoundsJob) == 48, "Must match Job in capture_bounds.glsl.");
	struct CaptureBoundsChunk {
		uint32_t job = 0;
		uint32_t first_point = 0;
		uint32_t point_count = 0;
		uint32_t pad = 0;
	};
	static_assert(sizeof(CaptureBoundsChunk) == 16, "Must match Chunk in capture_bounds.glsl.");
	LocalVector<RTSchedulerMeasureTag> capture_measure_tags; // Per capture request of this view.
	LocalVector<CaptureBoundsJob> capture_bounds_jobs; // Scratch.
	LocalVector<CaptureBoundsChunk> capture_bounds_chunks; // Scratch.
	struct CaptureBoundsReadback {
		uint64_t ticket = 0;
		PackedByteArray data;
	};
	HashMap<uint64_t, LocalVector<RTSchedulerMeasureTag>> capture_bounds_pending; // Per ticket, its jobs' tags.
	LocalVector<CaptureBoundsReadback> capture_bounds_readbacks;
	uint64_t capture_bounds_next_ticket = 1;
	RID capture_bounds_job_buffer;
	uint32_t capture_bounds_job_capacity = 0; // Bytes.
	RID capture_bounds_chunk_buffer;
	uint32_t capture_bounds_chunk_capacity = 0; // Bytes.
	static void _on_capture_bounds_read(const PackedByteArray &p_data, uint64_t p_ticket);
	void _apply_capture_bounds_readbacks();
	void _free_capture_bounds_buffers();
	RTCpuVisibilityEstimator cpu_visibility_estimator;
	uint64_t dynamic_scheduler_frame = UINT64_MAX;
	LocalVector<RTSchedulerItem> dynamic_items; // Per-viewport scratch.
	uint32_t captures_listed = 0; // This view, for the PERF_RT_CAPTURES counters.
	uint32_t captures_settled = 0;
	LocalVector<RTSchedulerAction> dynamic_actions; // Per-viewport scratch.
	void _begin_dynamic_scheduler_frame();
	void _schedule_dynamic_items(const RenderDataRD *p_render_data, const RTViewportState *p_state);

	// Dynamic Geometry debug view. Fed only while a viewport uses it; shared by viewports, since a BLAS updated by one is traced by all.
	RTDynamicGeometryDebug dynamic_geometry_debug;
	void _annotate_dynamic_geometry(const LocalVector<RID> &p_built, const LocalVector<RID> &p_refit);
	// Writes the scratch and capture arena use of the view just built to its render info.
	void _record_memory_info(const RenderDataRD *p_render_data) const;

	// Unconverged state traced during frame not_ready_frame, accumulated over its viewports.
	uint64_t not_ready_frame = UINT64_MAX;
	BitField<RSE::RenderingNotReadyReason> frame_not_ready_reasons;
	void _flag_not_ready(RSE::RenderingNotReadyReason p_reason);
	// Registers the light's projector texture as bindless; RT_LIGHT_NO_PROJECTOR when it has none.
	uint32_t _light_projector_texture(RID p_light);

	// Camera-independent merged particle surfaces, keyed by (particles, 0, surface ordinal).
	// Particles RIDs come from another allocator than MultiMesh ones, so they can't share mm_handles.
	HashMap<RTMMSurfaceKey, RID> particle_mm_entries; // Handles into merged_mm_pool.
	RTHandleMapCursor particle_mm_prune;

	// Multi-geometry BLASes of merged mesh surfaces. Not evicted by age: the RT instance set follows the
	// camera, so aging out would rebuild large BLASes when turning around.
	HashMap<RTMeshGroupKey, RTMeshGroupEntry> mesh_groups;
	uint64_t mesh_group_use_counter = 0;
	uint64_t mesh_group_build_first_use = 0; // mesh_group_use_counter when the current build_tlas started; newer variants are already in its TLAS.

	RTPlanWorkspace plan_workspace; // TLAS planning of the view being built.

	// Instance plans of the views, see render_raytracing_plan.h. Plans run before their apply pass, which keeps every
	// side effect; the context and arena of a view are opened once per frame.
	LocalVector<uint32_t> plan_capacities; // Scratch of _open_plan_arena.
	LocalVector<uint32_t> plan_rt_indices; // Scratch of _open_plan_arena.
	RTPlanContext _make_plan_context(const RenderDataRD *p_render_data, uint32_t p_rt_flags, const LocalVector<RTCaptureRequest> *p_captures) const;
	RTPlanArena &_open_plan_arena(RTViewportState *p_state, const RenderDataRD *p_render_data, const RTPlanContext &p_ctx);
	void _update_trace_origin(RTViewportState *p_state, const RenderDataRD *p_render_data);
	void _update_cull_band(RTViewportState *p_state, const RenderDataRD *p_render_data);
	void _update_tiny_cull(RTViewportState *p_state, const RenderDataRD *p_render_data);
	void _update_sun_clearance(RTViewportState *p_state, const Vector3 &p_eye, float p_reach, float *r_params);
	void _apply_tiny_far_cull(RTViewportState *p_state, RTPersistentInstances *p_persistent);

	// Persistent instance slots (render_raytracing_persistent.h).
	bool _persistent_wanted(const RenderDataRD *p_render_data) const;
	void _persistent_open(RTViewportState *p_state, const RenderDataRD *p_render_data, const RTPlanContext &p_ctx);
	void _persistent_finish(RTViewportState *p_state, LocalVector<RID> &r_dirty_blas_list, LocalVector<RID> &r_dirty_blas_update_list);
	void _persistent_queue_jobs(RTPersistentInstances &p);
	bool _persistent_keep_jobs(RTPersistentInstances &p);
	void _persistent_check_kept_jobs(const RTPersistentInstances &p, bool p_read_back);
	void _persistent_queue_cage_jobs(RTPersistentInstances &p);
	void _persistent_run_kept_cages(RTPersistentInstances &p, bool p_view_moved);
	void _persistent_send_kept_cages(RTPersistentInstances &p);
	void _persistent_free(RTViewportState *p_state);
	void _persistent_blas_freed(RID p_blas);
	bool _persistent_blas_referenced(RID p_blas) const;
	bool _persistent_cage_referenced(const RTCageSurface *p_cage) const;
	// Capture part of record p_index for p_inst (a RenderForwardClustered::GeometryInstanceForwardClustered): reused from
	// last frame's record when it had no capture surface, else planned. False when deferred.
	bool _plan_captures(const RTPlanContext &p_ctx, RTPlanScratch &r_scratch, const RTViewportState &p_state, const void *p_inst, RTPlanArena &r_arena, uint32_t p_index);
	bool _plan_capture_instance(const RTPlanContext &p_ctx, const void *p_inst, RTPlanArena &r_arena, uint32_t p_index);
	bool _plan_capture_dependencies(const RTPlanContext &p_ctx, const void *p_surf);
	// Frustum test of the captures of record p_index, plus apply's inputs and decision for those whose memo entry is live.
	void _evaluate_captures(const RTPlanContext &p_ctx, RTPlanScratch &r_scratch, const void *p_inst, RTPlanArena &r_arena, uint32_t p_index) const;
	// Kept capture of a live, unexpired entry; null when apply would allocate or reset it.
	const RTCaptureState *_peek_live_capture_state(RID p_entry, bool p_merged, uint32_t p_frame) const;
	// Binds or schedules the captures planned for p_inst in record p_index; memoizes their entries in the record.
	void _apply_capture_instance(const RTPlanContext &p_ctx, RTViewportState *p_state, const void *p_inst, RTPlanArena &r_arena, uint32_t p_index);
	bool _apply_dice_records(const RTPlanContext &p_ctx, RTViewportState *p_state, const void *p_inst, const RTInstanceSource &p_source, const RTPlanCapture &p_capture,
			const RTMMSurfaceKey &p_key, const Transform3D &p_capture_transform, const AABB &p_aabb);
	HashMap<RTMMSurfaceKey, RID> &_capture_entry_map(RTViewportState *p_state, uint8_t p_capture_flags);
	RID _resolve_capture_entry(RTViewportState *p_state, const RTMMSurfaceKey &p_key, RTPlanCapture &r_capture);
	const RTMaterialData *_plan_surface_material(const RTPlanContext &p_ctx, const void *p_surf, uint32_t &r_slot, uint16_t &r_counter);

	// Compression transforms of every compressed BLAS. Cleared last in cleanup_caches.
	RTBlasTransformPool blas_transform_pool;

	// p_omm: per member, the opacity micromap its geometry carries, or null; null for none at all.
	RTMeshGroupEntry *_process_mesh_group(const RTMeshGroupKey &p_key, Span<const RTPlanSurface> p_members, LocalVector<RID> &r_dirty_blas_list, RTOmmEntry *const *p_omm = nullptr);
	void _free_mesh_group(const RTMeshGroupKey &p_key);

	// Opacity micromaps (render_raytracing_omm.cpp), with rendering/pathtracing/opacity_micromaps.
	// Cluster acceleration structures (render_raytracing_clusters.cpp), with
	// rendering/pathtracing/cluster_acceleration_structures.
	RTClusters clusters;

	bool omm_enabled = false;
	float omm_scale = 2.0f;
	uint32_t omm_max_level = 10;
	HashMap<RTOmmKey, RTOmmEntry *, RTOmmKey> omm_entries;
	HashMap<uint64_t, RTOmmEntry *> omm_pending; // By readback ticket.
	LocalVector<RTOmmEntry *> omm_queue;
	LocalVector<RTOmmReadback> omm_readbacks;
	HashMap<RID, RTOmmPyramid> omm_pyramids; // By texture.
	uint64_t omm_next_serial = 1;
	uint64_t omm_next_ticket = 1;
	uint64_t omm_processed_frame = UINT64_MAX;
	// Changes when a micromap lands or goes, so persistent slots are written again with or without it.
	uint64_t omm_version = 0;
	// The mesh whose cage or micromap last landed or went, by RID id, and when (mesh_change): only the slots tracing it
	// are written again (slot_mesh_holds()). mesh_change_epoch: every slot, for a change of all of them at once.
	HashMap<uint64_t, uint64_t> mesh_changes;
	uint64_t mesh_change = 0;
	uint64_t mesh_change_epoch = 0;
	void _note_mesh_change(uint64_t p_mesh_id);
	bool dag_level_pending = false; // Set by process_surface_dag_level() while the level asked for is not built yet.
	// The memory new geometry may take a frame, and how far from the camera what is handled now is.
	RTBuildMemoryBudget build_budget;
	uint32_t build_budget_frame = UINT32_MAX;
	float build_distance = 0.0f;
	bool build_memory_short = false; // New geometry waits and video memory is nearly out: idle geometry is freed early.
	void _begin_build_budget(uint32_t p_frame);
	uint32_t _idle_frames_kept(uint32_t p_frames) const { return build_memory_short ? MIN(p_frames, 8u) : p_frames; }
	void _count_new_blas(RID p_blas, Span<RD::AccelerationStructureGeometry> p_geometries);
	RID _create_blas(Span<RD::AccelerationStructureGeometry> p_geometries, bool p_prefer_fast_build, bool p_allow_update, const String &p_name, LocalVector<RID> &r_dirty_blas_list);
	bool _note_memory_short();
	bool _admit_surface(const void *p_surf, uint32_t p_lod);
	bool _admit_cached(RTCacheEntry &r_entry, uint64_t p_triangles);
	RTSurfaceData *_built_surface_level(uint32_t p_cache_key, uint32_t p_mesh_rid_version, uint32_t p_surface_invalidation_counter, uint32_t p_lod);
	uint64_t omm_budget_bytes = 0; // rendering/pathtracing/opacity_micromap_budget_mb; 0 = none.
	uint64_t omm_live_bytes = 0; // Micromaps built and not yet released.
	RID omm_sampler;
	// MultiMesh records near enough to dice on their own, per surface this view: the merged capture collapses them
	// (capture_record_words) and each traces its own dice mesh as a TLAS instance of its own.
	// The sets are the view's (RTViewportState::dice_record_sets): each view dices by its own camera.
	RTViewportState *dice_view_state = nullptr; // The view prepare_vertex_captures() last ran for.
	bool has_dice_records(const void *p_surf) const { return dice_view_state && dice_view_state->dice_record_sets.has(p_surf); }
	struct DiceSkip {
		uint32_t request = UINT32_MAX; // The merged capture's request this view.
		uint32_t first = 0; // Records it collapses, in capture_record_words.
		uint32_t count = 0;
	};
	HashMap<const void *, DiceSkip> dice_skips; // Per-view scratch, by surface cache.
	LocalVector<CaptureBinding> dice_record_bindings; // Per-view scratch, chained by next_record.
	HashMap<const void *, uint32_t> dice_record_first; // Per-view scratch: a surface's first record binding.
	RTDisplacementDicer *dicer = nullptr; // Owned by the renderer; null where meshes have no device addresses.

	struct OmmShader {
		enum Mode {
			MODE_PYRAMID_BASE,
			MODE_PYRAMID_REDUCE,
			MODE_SETUP,
			MODE_BAKE,
			MODE_MAX,
		};
		OpacityMicromapShaderRD shader;
		RID version;
		RID version_shader[MODE_MAX];
		RID pipeline[MODE_MAX];
	} omm_shader;
	struct OmmStats {
		uint32_t baked = 0;
		uint32_t failed = 0;
		uint32_t over_budget = 0; // Surfaces the scene budget left without a micromap.
		uint64_t micromap_bytes = 0;
		uint64_t descriptors = 0;
		uint64_t primitives = 0;
		uint64_t special_primitives = 0;
		uint64_t blases = 0;
		uint64_t known = 0;
		uint64_t unknown = 0;
	} omm_stats;

	// Strand hair as linear swept spheres (RTDeformedGeometrySource::swept_spheres).
	struct SweptSpheresShader {
		SweptSpheresShaderRD shader;
		RID version;
		RID version_shader;
		RID pipeline;
	} lss_shader;
	bool lss_enabled = false; // The device has linear swept spheres and the project asks for them.
	bool _populate_swept_spheres_blas(void *p_mesh_surface, uint32_t p_vertex_count, uint64_t p_cache_key, bool p_rebuild_only, RTDeformedCacheEntry &r_entry, LocalVector<RID> &r_dirty_blas_list);
	void _update_swept_sphere_points(RTDeformedCacheEntry &r_entry);

	void _omm_initialize();
	void _omm_finalize();
	// Once a frame, before the walks: readbacks, expiry and this frame's setup passes.
	void _omm_process();
	// The micromap for surface p_surf (a RenderForwardClustered::GeometryInstanceSurfaceDataCache) traced with
	// p_material on a TLAS entry with p_material_flags and p_instance_alpha; queued for its bake when new. Null when the alpha test is not
	// the plain hit group 0 one the bake follows.
	// p_hierarchy: the micromap over the surface's cluster LOD hierarchy triangles (RTOmmKey::hierarchy).
	RTOmmEntry *_omm_request(const void *p_surf, uint32_t p_surface_counter, const RTMaterialData *p_material, uint32_t p_material_flags, float p_instance_alpha, bool p_hierarchy = false);
	// The built micromap of _omm_request, or null.
	RTOmmEntry *_omm_built(const void *p_surf, uint32_t p_surface_counter, const RTMaterialData *p_material, uint32_t p_material_flags, float p_instance_alpha, bool p_hierarchy = false);
	// p_plain's surface traced with the micromap of _omm_built when it has one, else p_plain.
	RTSurfaceData *_omm_surface(const void *p_surf, uint32_t p_surface_counter, const RTMaterialData *p_material, uint32_t p_material_flags, float p_instance_alpha, RTSurfaceData *p_plain, LocalVector<RID> &r_dirty_blas_list);
	static void _omm_attach(const RTOmmEntry *p_entry, RD::AccelerationStructureGeometry &r_geometry);
	// The mesh group key part for members carrying p_omm (null where none); 0 when none does.
	static uint64_t _omm_group_key(RTOmmEntry *const *p_omm, uint32_t p_count);
	bool _omm_pyramid(RID p_texture, uint32_t p_width, uint32_t p_height, RTOmmPyramid *&r_pyramid);
	void _omm_setup(RTOmmEntry *p_entry);
	void _omm_bake(RTOmmEntry *p_entry, const PackedByteArray &p_setup);
	bool _omm_referenced(const RTOmmEntry *p_entry) const;
	void _omm_release_entry(RTOmmEntry *p_entry);
	static void _on_omm_read(const PackedByteArray &p_data, uint64_t p_ticket, bool p_stats);
	// File-local geometry helpers of render_raytracing.cpp, for the bake and the micromap BLAS.
	static void _omm_fill_geometry(void *p_mesh_surface, RTSurfaceData *r_surf_data, RID &r_vertex_buffer, RID &r_attribute_buffer, RID &r_index_buffer);
	bool _omm_build_surface_blas(RTOmmEntry *p_entry, void *p_mesh_surface, LocalVector<RID> &r_dirty_blas_list);
	void _omm_free_surface_blas(RTOmmEntry *p_entry);
	void _trim_mesh_group_variants(uint64_t p_mesh_id);
	void _evict_dead_mesh_groups();

	LocalVector<uint32_t> material_free_slots;
	uint32_t next_material_slot = 0;
	uint64_t vram_used = 0;
	uint32_t cache_hits = 0;
	uint32_t cache_misses = 0;

	// Per-frame scratch arrays. Each unified-TLAS instance records its index
	// into geometry_data via gl_InstanceCustomIndexEXT.
	LocalVector<RT_GeometryData> geometry_data;
	// Opaque surfaces whose StandardMaterial3D emits, one per geometry_data entry, for
	// sampling them as lights (append_emissive_lights()).
	struct RTEmissiveCandidate {
		Transform3D transform;
		AABB world_box;
		float radiance = 0.0f; // luminance estimate of the emitted radiance
		uint32_t geometry_idx = 0;
		uint32_t triangles = 0;
		uint32_t facing = 0; // bit 0: emits from both sides (cull disabled), bit 1: from the back (cull front)
	};
	LocalVector<RTEmissiveCandidate> emissive_candidates;
	RTMaterialTable material_table;
	LocalVector<int32_t> motion_indices; // Per-instance: index into motion_transforms[], or -1.
	// Persistent instances only, parallel to geometry_data: the material cache slot of each entry (UINT32_MAX for none).
	LocalVector<uint32_t> geometry_material_slots;
	// Mesh buffer residency (geometry-streaming-pool.md "Step 5c"): the mesh buffers this frame's rows point into, in row
	// order (only while some surface can release them), so a persistent slot holds what its rows read.
	LocalVector<RID> row_buffer_rids;
	// Entries of the geometry buffer the last built view uploaded: persistent rows included.
	uint32_t geometry_row_count = 0;
	LocalVector<RT_InstanceMotionData> motion_transforms; // Compact: only moving instances.

	// World-space bounds of a TLAS instance's whole BLAS, for tiny_far_cull. Radius 0: not known, so it is never tiny.
	struct RTInstanceBounds {
		Vector3 center;
		float radius = 0.0f;

		RTInstanceBounds() {}
		RTInstanceBounds(const AABB &p_world) :
				center(p_world.get_center()), radius(float(p_world.size.length()) * 0.5f) {}
		// A box in the instance's own space: tighter than its world box when the instance is turned.
		RTInstanceBounds(const Transform3D &p_transform, const AABB &p_local) :
				center(p_transform.xform(p_local.get_center())),
				radius(float(p_local.size.length() * 0.5) * float(MAX(p_transform.basis.get_column(0).length(), MAX(p_transform.basis.get_column(1).length(), p_transform.basis.get_column(2).length())))) {}
	};

	struct RTInstanceArrays {
		LocalVector<RID> blass;
		LocalVector<Transform3D> transforms;
		LocalVector<uint32_t> flags;
		LocalVector<uint8_t> masks;
		LocalVector<uint32_t> sbt_offsets; // 0 = default material hit group
		LocalVector<uint32_t> custom_indices;
		LocalVector<RTInstanceBounds> bounds;

		void clear() {
			blass.clear();
			transforms.clear();
			flags.clear();
			masks.clear();
			sbt_offsets.clear();
			custom_indices.clear();
			bounds.clear();
		}

		// Like clear(), but also frees the allocations.
		void reset() {
			blass.reset();
			transforms.reset();
			flags.reset();
			masks.reset();
			sbt_offsets.reset();
			custom_indices.reset();
			bounds.reset();
		}

		// Drops the entries from p_size on.
		void truncate(uint32_t p_size) {
			blass.resize(p_size);
			transforms.resize(p_size);
			flags.resize(p_size);
			masks.resize(p_size);
			sbt_offsets.resize(p_size);
			custom_indices.resize(p_size);
			bounds.resize(p_size);
		}

		void push_copy(const RTInstanceArrays &p_src, uint32_t p_index, uint8_t p_mask) {
			blass.push_back(p_src.blass[p_index]);
			transforms.push_back(p_src.transforms[p_index]);
			flags.push_back(p_src.flags[p_index]);
			masks.push_back(p_mask);
			sbt_offsets.push_back(p_src.sbt_offsets[p_index]);
			custom_indices.push_back(p_src.custom_indices[p_index]);
			bounds.push_back(p_src.bounds[p_index]);
		}
	};
	RTInstanceArrays tlas_instances;
	RTInstanceArrays tlas_transparent_instances;

	// One BLAS a plant (rendering/pathtracing/merge_plant_parts; docs/ideas/plant-one-blas.md): the parts of a plant drawn
	// as mesh parts under MultiMesh records (RenderingServer.mesh_set_parts) as the geometries of one BLAS, under one TLAS
	// instance, instead of an instance a part whose boxes all span the plant. Its rows follow each other, one a geometry,
	// as the hit shaders index them. Resting plants with the same parts at the same levels share one. The captured plants
	// of a MultiMesh, whose parts hold one capture each of them all, get one too, updated in place of its parts' BLASes.
	struct PlantBlas {
		RID blas;
		LocalVector<RID> parts; // The parts' entries in merged_mm_pool, one a geometry, and the bakes it was built from.
		LocalVector<bool> opaque; // The geometries' opacity.
		LocalVector<uint64_t> serials;
		LocalVector<RID> part_blas; // The parts' own: another one is another structure.
		bool captured = false;
		uint64_t triangles = 0;
		uint64_t rebuild_triangles = 0; // Captured: of the parts the scheduler wanted rebuilt, not refitted, since its last build.
		uint32_t last_used_frame = 0;
		uint32_t built_frame = 0;
	};
	// A part's entry this frame, outside the slots (those are RTPersistentInstances::parts).
	struct PlantPart {
		uint32_t group = 0; // The plant mesh's instance: its parts share it (GeometryInstance::set_assembly_group()).
		uint32_t record = 0; // Its owner record: the plant. UINT32_MAX: a capture of all the group's captured ones.
		RID merged;
		uint32_t tlas = 0;
		uint32_t row = 0;
		bool alone = false; // Traced by its own entry only.
		uint64_t coverage_owner = 0; // The owner MultiMesh its pixels are counted for (coverage_register()); 0: none.
		const RecordSplit *coverage_records = nullptr; // Of a capture: its owner records, and the copies of one.
		uint32_t coverage_divisor = UINT32_MAX;
	};
	struct PlantRun; // In render_raytracing.cpp.
	// Entries of resting parts outside the slots, whole plants included: the plants whose pose moves them.
	struct PosedPart {
		uint32_t group = 0;
		uint32_t record = 0;
		uint32_t tlas = 0;
		uint32_t row = 0;
		uint32_t rows = 1;
	};
	LocalVector<PosedPart> posed_parts;
	HashMap<uint64_t, PlantBlas> plant_blas;
	LocalVector<PlantPart> plant_parts;
	uint64_t merged_bake_serial = 0; // RTMergedMMEntry::bake_serial.
	uint64_t static_bake_serial = 0; // Another one with every bake of a merged entry that isn't a capture,
	uint64_t plant_blas_serial = 0; // and its value when plant_blas was last held against it.
	uint32_t plant_parts_merged = 0; // This view's: part entries traced in their plant's.
	uint32_t plant_instances_saved = 0; // This view's: part entries left out of the TLAS, less the plants' own.
	uint64_t plant_blas_triangles = 0; // Queued to build this frame.
	uint32_t plant_blas_frame = UINT32_MAX;
	uint64_t plant_blas_stats[6] = {}; // Entries and parts entered as one, parts left as they were; triangles built; of the entries, captures; triangles refitted.
	void _sweep_plant_blas();
	void _drop_plant_blas(bool p_this_frame_only);
	PlantBlas *_plant_blas_for(const PlantRun *p_run, uint32_t p_count, LocalVector<RID> &r_dirty_blas_list, LocalVector<RID> &r_dirty_blas_update_list, bool &r_waits);
	void _count_plant_parts(const RTPersistentInstances *p_persistent) const;
	void _merge_plant_parts(RTViewportState *p_state, LocalVector<RID> &r_dirty_blas_list, LocalVector<RID> &r_dirty_blas_update_list);

	// Decal volumes. Every instance shares one AABB BLAS spanning the decal's uv_local box.
	RID decal_box_aabb_buffer;
	RID decal_box_blas;
	RTInstanceArrays decal_instances;
	LocalVector<RendererRD::TextureStorage::DecalSortInfo> decal_infos;
	LocalVector<RTDecalCandidate> decal_candidates;
	LocalVector<RTDecalCandidate> decal_sort_scratch;
	LocalVector<RT_DecalData> decal_data;

	// Packed decals without distance fade, indexed by decal instance RID local index.
	struct DecalCacheEntry {
		RID instance; // Detects local index reuse.
		uint64_t version = 0; // DecalSortInfo::version at pack time.
		uint64_t bindless_version = 0; // BindlessBlock::get_version() at pack time.
		RT_DecalData data = {};
		Transform3D box_transform;
	};
	LocalVector<DecalCacheEntry> decal_cache;

	void _ensure_decal_box_blas();
	void _free_decal_box_blas();
	const DecalCacheEntry &_get_decal_cache_entry(const RendererRD::TextureStorage::DecalSortInfo &p_info);

	// Shared render buffers still get one state per viewport/world.
	HashMap<RTViewportStateKey, RTViewportState *> viewport_states;

	RTViewportState *_get_or_create_viewport_state(const RenderDataRD *p_render_data);
	RTViewportState *_get_viewport_state(const RenderDataRD *p_render_data) const;
	void _free_viewport_state_internal(RTViewportState *p_state);

	// Material UBO sub-allocation pool. One large device-address buffer divided
	// into fixed-size slots for performance reasons, and easier to debug.
	RID mat_ubo_pool_buffer;
	uint64_t mat_ubo_pool_bda = 0;
	LocalVector<uint32_t> mat_ubo_pool_free_slots;
	uint32_t mat_ubo_pool_free_count = 0;
	uint32_t mat_ubo_pool_next_slot = 0;

	void mat_ubo_pool_ensure_initialized();
	static bool _debug_skip_custom_hit_group(RID p_material);
	uint32_t mat_ubo_pool_allocate(); // Returns slot index or UINT32_MAX if pool is exhausted.
	void mat_ubo_pool_release(uint32_t p_slot);
	void mat_ubo_pool_update(uint32_t p_slot, const void *p_data, uint32_t p_size);
	uint64_t mat_ubo_pool_get_address(uint32_t p_slot) const;

	// Frees the uniform buffer of a material that didn't fit a pool slot.
	void _mat_free_dedicated_buffer(RTMaterialData *p_mat_data);

	// Cache helpers.
	static uint32_t get_rid_index(RID p_rid);
	static uint32_t get_rid_version(RID p_rid);
	RTCacheEntry *get_surface_cache_entry(uint32_t p_index);
	RTMaterialCacheEntry *get_material_cache_entry(uint32_t p_index);
	const RTMaterialCacheEntry *_find_material_cache_entry(uint32_t p_slot) const;
	uint32_t allocate_material_slot();

	// Material cache access split for planning. Custom-shader slots used last frame are checked by
	// _refresh_custom_shader_slots before planning; others are checked by process_material on first use.
	LocalVector<uint32_t> custom_material_slots; // Custom-shader material slots touched in material_frame.
	LocalVector<uint32_t> custom_material_slots_prev; // Same, for the frame before.
	HashMap<uint32_t, uint32_t> shadow_callable_slots; // Custom materials whose shadow needs their any-hit: slot -> frame last traced.
	HashMap<uint32_t, uint32_t> thin_told_slots; // The same for leaves and blades whose material tells the light they let through.
	uint32_t material_frame_count = 0; // Refreshes so far (the first two know no materials yet).
	uint32_t shadow_callable_clear_frames = 0; // Refreshes in a row with no material in shadow_callable_slots.
	uint32_t material_frame = UINT32_MAX; // Frame _refresh_custom_shader_slots last ran in.
	uint64_t material_slot_version = 0; // Bumped when a material's hit group slot changes; part of RTPlanKey::material_version.
	// Whether a cached material can bound a medium (RT_MATERIAL_FEATURE_MEDIA): scanned again when a material changes or
	// a cache entry is rebuilt.
	uint64_t material_rebuild_serial = 0; // Bumped by every rebuild in process_material().
	uint64_t media_scan_material_version = UINT64_MAX;
	uint64_t media_scan_rebuild_serial = UINT64_MAX;
	bool media_scan_found = true;
	bool media_scan_unknown = true; // Found only for a custom shader whose entry is not known yet.
	uint64_t media_seen_usec = 0; // When a material last bounded a medium for certain; 0 never.
	bool subsurface_scan_found = true; // Custom shaders only.
	bool thin_caster_scan_found = true; // BaseMaterial3D only.
	uint64_t blended_layers_seen_usec = 0; // When an acceleration structure last held a blended surface; 0 never.
	uint64_t local_lights_seen_usec = 0; // When an omni, spot or area light or an emissive surface last lit a view; 0 never.
	bool emission_in_use = false; // Whether a BaseMaterial3D had Emission on at the last look.
	bool _has_local_lights(const RenderDataRD *p_render_data);
	void _scan_material_media();
	bool _materials_bound_media();
	bool _materials_scatter_below_surface();
	bool _materials_cast_thin_shadows();
	void _touch_material_entry(RTMaterialCacheEntry &r_entry, uint32_t p_slot, uint32_t p_frame);
	bool _custom_shader_slot_current(RTMaterialCacheEntry &r_entry, RID p_material_rid, uint32_t p_frame);
	void _refresh_custom_shader_slots();
	// Cached material, or null when missing, stale, or its custom-shader slot wasn't checked this frame. r_slot is the
	// material cache slot, UINT32_MAX for the default material.
	const RTMaterialData *lookup_material(RID p_material_rid, uint16_t p_material_invalidation_counter, uint32_t &r_slot) const;
	// Marks the material in p_slot used this frame like process_material does; the default material for UINT32_MAX.
	RTMaterialData *touch_material(uint32_t p_slot);

	// Internal methods.
	// Surface BLAS cache key of p_surf: the mesh RID local index (MultiMeshes use their mesh) and the surface index.
	static void _surface_cache_key(const void *p_surf, uint32_t &r_cache_key, uint32_t &r_mesh_rid_version);
	RTSurfaceData *process_surface(
			const void *p_surf,
			uint32_t p_surface_invalidation_counter,
			const Transform3D &p_transform,
			LocalVector<RID> &r_dirty_blas_list);
	// process_surface with the cache key resolved by _surface_cache_key.
	RTSurfaceData *process_surface_cached(
			const void *p_surf,
			uint32_t p_cache_key,
			uint32_t p_mesh_rid_version,
			uint32_t p_surface_invalidation_counter,
			const Transform3D &p_transform,
			LocalVector<RID> &r_dirty_blas_list);
	RTSurfaceData *process_deformed_surface(
			void *p_mesh_surface,
			const struct RTDeformedGeometrySource &p_source,
			LocalVector<RID> &r_dirty_blas_list,
			LocalVector<RID> &r_dirty_blas_update_list);
	void _populate_surface_blas(
			void *p_mesh_surface,
			RID p_vertex_buffer_override,
			RID p_index_buffer_override,
			bool p_force_uncompressed,
			bool p_prefer_fast_build,
			bool p_allow_update,
			uint32_t p_cache_key,
			RTSurfaceData *r_surf_data,
			LocalVector<RID> &r_dirty_blas_list,
			uint32_t p_lod = 0,
			RTOmmEntry *p_omm = nullptr);
	// A static surface at one of Godot's mesh LOD levels (1 and up), shared by the instances tracing it.
	RTSurfaceData *process_surface_lod(
			const void *p_surf,
			uint32_t p_cache_key,
			uint32_t p_mesh_rid_version,
			uint32_t p_surface_invalidation_counter,
			uint32_t p_lod,
			LocalVector<RID> &r_dirty_blas_list);
	// One bone part of a skinned surface (MeshStorage::mesh_set_rt_bone_parts(); docs/ideas/rigid-part-trees.md): its
	// triangles in the bind pose from the reordered index buffer, shared by every instance posing it. In the level
	// cache, under its own keys.
	// The bone parts of a surface grouped by a merge level's representatives (p_reps, one per bone), each group of two
	// parts or more as one BLAS over its parts' index ranges (no index copies); nullptr when the parts aren't ready.
	const RTBoneGroupSet *process_bone_groups(
			const void *p_surf,
			uint32_t p_cache_key,
			uint32_t p_mesh_rid_version,
			uint32_t p_surface_invalidation_counter,
			uint32_t p_level,
			const int32_t *p_reps,
			uint32_t p_bones,
			LocalVector<RID> &r_dirty_blas_list);
	void _free_bone_group_set(RTBoneGroupSet &r_set);
	RTSurfaceData *process_surface_bone_part(
			const void *p_surf,
			uint32_t p_cache_key,
			uint32_t p_mesh_rid_version,
			uint32_t p_surface_invalidation_counter,
			uint32_t p_part,
			LocalVector<RID> &r_dirty_blas_list);
	// The cached levels of a static surface's cluster LOD hierarchy, or nullptr when it has none (or none coarser).
	const RTDagLevels *get_dag_levels(void *p_mesh_surface, uint32_t p_cache_key);
	float _streamed_level_error_scale() const;
	// A static surface at a cached cut of its hierarchy (level 1 and up), shared by the instances tracing it.
	RTSurfaceData *process_surface_dag_level(
			const void *p_surf,
			uint32_t p_cache_key,
			uint32_t p_mesh_rid_version,
			uint32_t p_surface_invalidation_counter,
			uint32_t p_level,
			LocalVector<RID> &r_dirty_blas_list,
			bool p_fallback = false, // p_fallback: only a level already built, nothing asked for.
			const RTClusterOmm *p_omm = nullptr); // The hierarchy's micromap its CLAS carry (RTClusters::use_static_level).
	void _evict_surface_lods(uint32_t p_frame);
	void _evict_surfaces(uint32_t p_frame);
	RTCacheEntry *_find_surface_cache_entry(uint32_t p_index) const;
	RTMaterialData *process_material(RID p_material_rid, uint16_t p_material_invalidation_counter);
	bool _build_merged_mm_blas(
			const RTInstanceSource &p_source,
			void *p_mesh_surface,
			uint32_t p_surface_counter,
			RTMergedMMEntry &r_entry,
			uint32_t p_cache_key,
			RTViewportState *p_state,
			const RTMergeBakeInputs &p_inputs,
			RTSchedulerAction p_action,
			RD::ComputeListID p_compute_list,
			LocalVector<RID> &r_dirty_blas_list,
			LocalVector<RID> &r_dirty_blas_update_list,
			RTSurfaceData *r_surf_data);
	void update_procedural_blas(RTProceduralState *p_state, LocalVector<RID> &r_dirty_blas_list);
	// Instances of the opaque or decal TLAS, and of the transparent TLAS, as handed to RD.
	LocalVector<RD::AccelerationStructureInstance> tlas_instance_scratch;
	// The anchor of the view being built (RTViewportState::rt_origin): TLAS, motion, light and
	// decal uploads subtract it.
	Vector3 trace_origin;
	LocalVector<RD::AccelerationStructureInstance> tlas_transparent_instance_scratch;
	// Creates r_tlas, or recreates it when p_instances outgrew it, and converts p_instances into r_instances.
	void _ensure_tlas(RID &r_tlas, uint32_t &r_max_instances, uint32_t p_count, const String &p_name);
	void _prepare_tlas(RID &r_tlas, uint32_t &r_max_instances, const RTInstanceArrays &p_instances, const String &p_name, LocalVector<RD::AccelerationStructureInstance> &r_instances, uint32_t p_extra = 0);
	// Prepares and builds r_tlas on its own, tracked by RD.
	Error _build_one_tlas(RID &r_tlas, uint32_t &r_max_instances, const RTInstanceArrays &p_instances, const String &p_name);
	// Builds the dirty BLASes and both TLASes in one batch, behind a full barrier. Nothing may read them before the
	// next untracked_barrier(). On error the TLASes are invalidated and must not be traced this frame.
	Error build_acceleration_structures(RTViewportState *p_state, const LocalVector<RID> &p_dirty_blas_list, const LocalVector<RID> &p_dirty_blas_update_list);
	void finalize_buffers(RTViewportState *p_state);
	void prepare_frame();

#ifdef RT_VALIDATION_ENABLED
	// Starts validation for the view being built and picks up the strict_validation setting.
	void _rtv_begin_view();
	// The buffer the uniform address of p_mat_data was taken from, or a null RID when it has none.
	RID _rtv_material_source(const RTMaterialData *p_mat_data) const;
	// Runs the strict checks on the tables of the view just built; false when the view must not be traced.
	bool _rtv_validate_view(const RTViewportState *p_state);

	// Strict validation only: parallel to geometry_data.
	LocalVector<RTGeometrySources> geometry_sources;

	// Strict validation only: every reused plan record is planned again into rtv_plan_arena and compared.
	RTPlanArena rtv_plan_arena;
	// Sizes rtv_plan_arena to one empty record like record p_index of p_arena, with its key.
	RTPlanArena &_rtv_replan_arena(const RTPlanArena &p_arena, uint32_t p_index);
	// Reports when record p_index differs in its TLAS or capture part from rtv_plan_arena's; p_planned false when deferred.
	void _rtv_check_reused_plan(const RTPlanArena &p_arena, uint32_t p_index, bool p_tlas_part, bool p_planned) const;
	void _rtv_check_reused_captures(const RTPlanContext &p_ctx, const void *p_inst, const RTPlanArena &p_arena, uint32_t p_index);
#endif

public:
	void initialize(RenderForwardClustered *p_owner);

	void cleanup_caches();

	// Value of the rendering/pathtracing/vertex_capture_mode project setting.
	static RTVertexCapture::Mode read_capture_mode();
	// True when p_surf (a RenderForwardClustered::GeometryInstanceSurfaceDataCache) of a mesh, 3D MultiMesh or 3D
	// particle system is vertex-captured under p_mode.
	static bool is_capture_surface(const void *p_surf, RTVertexCapture::Mode p_mode);
	// The level of detail the path tracer draws surface p_surf of instance p_inst at (RTLodView).
	static uint32_t surface_lod(const void *p_inst, const void *p_surf, const RTLodView &p_lod);
	// A mesh part under MultiMesh records (RenderingServer.mesh_set_parts): the part records each record draws in the
	// path tracer, thinned at the part's level of detail by raster's own rule; 0 for any other surface.
	static uint32_t assembly_parts(const void *p_inst, const void *p_surf, const RTLodView &p_lod);
	// True when p_surf's shader has rt_vertex_far_rest and its instance lies past
	// rendering/pathtracing/vertex_capture_rest_distance from the view set by set_rest_view(); with p_off_view, only
	// when it is also outside that view's frustum. Such a surface may be traced from its rest mesh.
	bool is_rest_surface(const void *p_surf, bool p_off_view) const;
	bool slot_rests_hold(const void *p_inst, uint32_t p_rest_mask, uint32_t p_cage_mask, uint32_t p_rest_merged_mask) const;
	// Whether every captured surface of the mesh instance keeps its last capture this frame, in a BLAS nothing rebuilds.
	// r_stamps names those captures; p_keep marks them used, for a slot that traces them without gathering them.
	bool mesh_captures_rest(const void *p_inst, uint64_t &r_stamps, bool p_keep);
	// Whether a persistent slot's captured merged surfaces are all bound to a capture this frame, and its rested ones to
	// none, as when it was written (stage C3); a mesh instance's all keep the captures it was written with. Checked once
	// the captures are recorded.
	bool slot_captures_hold(const RTPersistentInstances &p_persistent, const void *p_inst, const LocalVector<RTCaptureRequest> &p_captures);
	bool _cage_corners_captured(const void *p_inst, const void *p_surf) const;
	// The view is_rest_surface() measures against: the camera of p_render_data.
	void set_rest_view(const RenderDataRD *p_render_data);
	void _update_cage_lod(const RenderDataRD *p_render_data);
	// The cage p_surf (a static surface whose shader has rt_vertex_far_rest) is traced through while
	// rendering/pathtracing/tet_cages is on, or null: not caged, or its cage is queued (r_pending) and the plain mesh
	// stands in meanwhile.
	RTCageSurface *get_cage_surface(const void *p_surf, uint32_t p_surface_counter, bool &r_pending);
	// The capture of p_surf's cage corners this view, when its draw was recorded, else null.
	const CageCapture *get_cage_capture(const void *p_surf, const LocalVector<RTCaptureRequest> &p_requests) const;
	// Adds the tets of p_cage as records of the cage block, animated from its corners captured for drawn instance
	// p_drawn_instance; p_capture_to_world takes capture space to world space. Their custom indices start at
	// p_entry_base (that of L0's first tet, as the cage pass adds each level's offset in the cage); p_mask, p_sbt_offset
	// and p_flags as the CPU's records take them; p_pick from pick_cage_level(). Returns the job's first record.
	struct CageLevelPick {
		uint32_t level = 0;
		bool off_view = false; // Neither in view nor shadowing it.
	};
	// The level copy p_drawn_instance of p_surf traces at this view; p_world_box bounds it at rest, for the view test.
	CageLevelPick pick_cage_level(const void *p_surf, const RTCageSurface &p_cage, uint32_t p_drawn_instance, const AABB &p_world_box);
	uint32_t _cage_record_source(uint64_t p_mm_address);
	uint32_t add_cage_job(const void *p_surf, const RTCageSurface &p_cage, const CageCapture &p_capture, uint32_t p_drawn_instance, const Transform3D &p_capture_to_world, const CageLevelPick &p_pick, uint32_t p_entry_base,
			uint8_t p_mask, uint32_t p_sbt_offset, uint32_t p_flags, uint32_t p_mm_record, uint64_t p_mm_address = 0);
	bool has_cage_gpu_records() const { return cage_gpu_records; }
	bool has_mm_gpu_records() const { return mm_gpu_records; }
	// Queues the GPU-written records of p_count instanced MultiMesh copies (multimesh_tlas_records.glsl); returns the
	// first record's index in the cage block.
	uint32_t add_mm_record_job(const MMRecordJob &p_job, RID p_mm_buffer);
	// After the capture draws: copies this frame's rest records from the capture arena into their tiles' buffers.
	void ease_captures(const LocalVector<RTCaptureRequest> &p_requests);
	void copy_rest_records(const LocalVector<RTCaptureRequest> &p_requests);
	bool is_cage_animated_surface(const void *p_surf, RTVertexCapture::Mode p_mode) const;
	RTDisplacementDicer *get_dicer() const { return dicer; }
	void set_dicer(RTDisplacementDicer *p_dicer) { dicer = p_dicer; }
	// The MultiMesh records of p_surf diced on their own this view, with captures to trace: geometry sources for
	// RTTlasBuilder, which adds each as a TLAS instance of its own. r_records gets the drawn record of each.
	void get_dice_record_sources(const void *p_surf, LocalVector<RTCaptureRequest> &r_captures, LocalVector<RTDeformedGeometrySource> &r_sources, LocalVector<uint32_t> &r_records);
	// Changes whenever the vertex capture mode does; surfaces eligible for capture change with it.
	uint32_t get_capture_mode_version() const { return capture_mode_version; }

	// Collects the captured surfaces of this view whose capture is out of date and whose hit group is ready in
	// the p_rt_flags pipeline, lets the dynamic scheduler pick the ones recaptured this frame, assigns their arena
	// ranges and uploads their draw parameters.
	// Leaves `r_requests` empty when nothing needs capturing, or capture is disabled or unsupported.
	void prepare_vertex_captures(const RenderDataRD *p_render_data, uint32_t p_rt_flags, LocalVector<RTCaptureRequest> &r_requests);
	// After the capture draws: measures the bounds of the recorded captures the scheduler refits by bounds.
	void measure_capture_bounds(const LocalVector<RTCaptureRequest> &p_requests);
	// Storage buffer of RTVertexCapture::DrawParams, indexed by the capture draw's instance data index.
	RID get_capture_params_buffer() const { return capture_params_buffer; }
	// Storage buffer the capture draws write into.
	RID get_capture_arena() const { return capture_arena; }

	// Builds the view's TLAS. `r_captures` are the requests of `prepare_vertex_captures`, after the renderer recorded them;
	// the ones traced this view are marked committed.
	RTViewportState *build_tlas(const RenderDataRD *p_render_data, uint32_t p_rt_flags, LocalVector<RTCaptureRequest> &r_captures);
	void build_decal_volumes(RTViewportState *p_state, const RenderDataRD *p_render_data);
	uint32_t gather_lights(const RenderDataRD *p_render_data, const RTViewportState *p_state, RT_LightData *r_light_data, uint32_t p_max_lights, LocalVector<RID> *r_instances = nullptr, bool p_local_lights = true);
	// The world grid of positional light lists the shaders pick lights from (layout in
	// render_raytracing.cpp).
	static void build_light_grid(const RT_LightData *p_lights, uint32_t p_count, const Vector3 &p_camera, LocalVector<uint32_t> &r_grid);
	LocalVector<RT_LightData> rt_light_scratch;
	LocalVector<uint32_t> rt_light_grid_scratch;
	LocalVector<RID> rt_light_instances_scratch; // light instances by index (light reuse)
	LocalVector<uint32_t> rt_light_reuse_header_scratch;
	// Appends the emissive surfaces' section to the light grid array (layout in render_raytracing.cpp).
	void append_emissive_lights(const Vector3 &p_camera, const Vector3 &p_origin, bool p_sampled, LocalVector<uint32_t> &r_grid) const;
	// p_rt_flags: the pipeline variant the frame is traced with.
	void update_scene_ubo(RTViewportState *p_state, const RenderDataRD *p_render_data, const Size2i &p_screen_size, const Color &p_default_bg_color, uint32_t p_rt_flags);
	RID update_uniform_set(RTViewportState *p_state, const RenderDataRD *p_render_data, uint32_t p_rt_flags);

	void copy_output_texture(const RenderDataRD *p_render_data);
	void free_viewport_state(RenderSceneBuffersRD *p_render_buffers);

	// Raytracing output textures (stored on the render buffers via named scopes).
	void rt_ensure_textures(RenderSceneBuffersRD *p_render_buffers);
	bool rt_has_texture(RenderSceneBuffersRD *p_render_buffers) const;
	RID rt_get_texture(RenderSceneBuffersRD *p_render_buffers) const;
	bool rt_has_depth_texture(RenderSceneBuffersRD *p_render_buffers) const;
	RID rt_get_depth_texture(RenderSceneBuffersRD *p_render_buffers) const;

	// Screen-space sky, drawn before the trace so primary-ray misses can read
	// the real sky shader instead of the prefiltered radiance octmap.
	void rt_ensure_sky_texture(RenderSceneBuffersRD *p_render_buffers);
	bool rt_has_sky_texture(RenderSceneBuffersRD *p_render_buffers) const;
	RID rt_get_sky_texture(RenderSceneBuffersRD *p_render_buffers) const;
	RID rt_get_sky_framebuffer(RenderSceneBuffersRD *p_render_buffers) const;
	// The sky after the trace: rendering/pathtracing/sky_after_trace (RT_SKY_AFTER_TRACE=0/1 overrides it), with a
	// single view. The weight texture is made on first use.
	static bool sky_after_trace_wanted();
	void rt_ensure_sky_weight_texture(RenderSceneBuffersRD *p_render_buffers, bool p_used);
	// The after-trace sky's depth mask (pt-sky-after-trace.md "Sky mask"): the weight's alpha is 0 where camera rays
	// reached the sky, 1 elsewhere; copied into a D16 mask, the sky's own depth test (GREATER_OR_EQUAL at depth 0)
	// rejects every other pixel before shading, as the raster sky's test against scene depth does.
	static bool sky_after_trace_mask_wanted();
	// ORCA, a radiance cache rebuilt every frame (rendering/pathtracing/radiance_cache_per_frame,
	// docs/ideas/orca-radiance-cache.md): the trace runs as a sparse pass then a reconstruction pass, the map after the
	// history cache's cells in its buffer. Not with indirect light reuse or a depth composite.
	static bool orca_wanted(uint32_t p_rt_flags);
	// rendering/pathtracing/path_core 1 (docs/ideas/pt-core-occupancy.md, Form A): one dispatch per bounce, paths parked in
	// the path queue (binding 60) between them. Not with indirect light reuse (its state lives in the bounce loop), ORCA
	// or the RT GI tier; one sample a pixel (render_forward_clustered_pt.cpp checks the rest per frame).
	static bool path_core_wanted(uint32_t p_rt_flags);
	// The path queue's words a path: the raygen's RT_PQ_BASE_WORDS and RT_PQ_RECORD_WORDS a radiance cache record.
	static constexpr uint32_t RT_PATH_QUEUE_BASE_WORDS = 33;
	static constexpr uint32_t RT_PATH_QUEUE_RECORD_WORDS = 6;
	// The radiance cache training records of the paths in flight, a ring in binding 60 while no path core uses it
	// (scene_raytracing_raygen.glsl RT_RCR_*): 8 MB, four times that with radiance_cache_per_frame.
	static constexpr uint32_t RT_RC_RECORD_SLOTS = 65536;
	static constexpr uint32_t RT_RC_RECORD_SLOT_WORDS = 32;
	// rendering/pathtracing/path_core 2 (docs/ideas/pt-core-occupancy.md, Form B): the bounce passes as a wavefront, each
	// bounce of a band of rows in four steps: extend (trace, the closest hit records its hit), sort by hit group, one
	// compute shade kernel a hit group, resume (the rays the kernels cannot trace, then the segment's end). Path core 1's
	// conditions, and none of what the kernels leave out: inline shadow rays, a debug view or the timing heatmap; the
	// closest hit's shadow rays traced at its end (shadow_single_site, shadow_resolve_at_end). Simulated gas is checked a
	// frame at a time (render_forward_clustered_pt.cpp).
	static bool path_wavefront_wanted(uint32_t p_rt_flags);
	// Its region of the path queue (raytracing_common_inc.glsl RT_WF_*): after the planes of RT_PATH_WAVEFRONT_PLANE_WORDS
	// a path, a header of RT_PATH_WAVEFRONT_HEADER_WORDS, then 1 + RT_PATH_WAVEFRONT_FIELDS planes of the pool's paths.
	static constexpr uint32_t RT_PATH_WAVEFRONT_PLANE_WORDS = RT_PATH_QUEUE_BASE_WORDS + 4 * RT_PATH_QUEUE_RECORD_WORDS; // RT_PQ_FULL_WORDS
	static constexpr uint32_t RT_PATH_WAVEFRONT_KEYS = 8192; // RT_WF_KEYS: two a hit group slot
	static constexpr uint32_t RT_PATH_WAVEFRONT_HEADER_WORDS = 3 * RT_PATH_WAVEFRONT_KEYS; // RT_WF_HDR_WORDS
	static constexpr uint32_t RT_PATH_WAVEFRONT_FIELDS = 79; // RT_WF_FIELDS
	// The path core's pool (docs/ideas/pt-core-occupancy.md, "Bounded path pool"): it runs a pool of whole rows at a
	// time through every pass (camera, bounces, finish), so the queue holds a pool's paths, not a frame's. pbrt-v4's
	// wavefront integrator renders in batches of scanlines the same way; Laine et al. (HPG 2013) keep 1 Mi paths in
	// flight. 256 Ki paths (1080p in 8 pools) is several times what a 4090 keeps resident at the raygen's registers, and
	// keeps the queue inside the frame's pt_state budget: 60 MB with Form A, 144 MB with Form B.
	static constexpr uint32_t RT_PATH_POOL_PATHS = 1u << 18;
	// RT_PATH_POOL_PATHS, or the environment's BERLENGA_PT_PATH_POOL (paths, at least a row; for tests and memory A/Bs).
	static uint32_t path_pool_paths();
	// The sort of one band's recorded hits (raytracing_path_sort.glsl), then its shade kernels (p_band: the launch
	// band the kernels read, as the band's extend pass had it). After the extend pass's raytracing list, before resume.
	void path_wavefront_sort_and_shade(RTViewportState *p_state, uint32_t p_wf_flags, const uint32_t *p_band, uint32_t p_band_size, uint32_t p_paths);
	// The radiance map's time-sliced band (async-sky.md) runs beside the trace instead of ahead of it.
	static bool sky_band_beside_trace_wanted();
	RID rt_get_sky_mask_source(RenderSceneBuffersRD *p_render_buffers) const; // Weight view, alpha swizzled into red.
	RID rt_get_sky_mask_framebuffer(RenderSceneBuffersRD *p_render_buffers) const; // The mask alone.
	RID rt_get_sky_masked_framebuffer(RenderSceneBuffersRD *p_render_buffers) const; // Sky colour + the mask.
	// Adds the screen sky, drawn after the trace, times the trace's sky weight to the traced colour.
	void sky_after_trace_composite(RenderSceneBuffersRD *p_render_buffers);
	// Reads back the primary-hit coverage the trace counted (coverage_register()), after the trace.
	void coverage_after_trace(const RenderDataRD *p_render_data);

	// The light cache this frame's trace wrote, for the transparent pass: false when off.
	bool rt_get_light_cache(const RenderDataRD *p_render_data, RID &r_irradiance, RID &r_direction, float &r_near, float &r_far) const;

	// DLSS Ray Reconstruction guide buffers (stored on the render buffers).
	void dlss_rr_ensure_buffers(RenderSceneBuffersRD *p_render_buffers);
	void dlss_rr_free_buffers(RenderSceneBuffersRD *p_render_buffers);
	bool dlss_rr_has_buffers(RenderSceneBuffersRD *p_render_buffers) const;
	RID dlss_rr_get_diffuse_albedo(RenderSceneBuffersRD *p_render_buffers) const;
	RID dlss_rr_get_specular_albedo(RenderSceneBuffersRD *p_render_buffers) const;
	RID dlss_rr_get_normal_roughness(RenderSceneBuffersRD *p_render_buffers) const;
	RID dlss_rr_get_specular_motion_vectors(RenderSceneBuffersRD *p_render_buffers) const;
	// Fades the diffuse albedo guide toward grey where a pixel covers more than a leaf, before RR reads it
	// (rendering/pathtracing/rr_albedo_guide_flatten; forest demo item 17). p_projection is the trace's.
	void dlss_rr_flatten_albedo_guide(RenderSceneBuffersRD *p_render_buffers, const Projection &p_projection);

	BitField<RSE::RenderingNotReadyReason> get_not_ready_reasons() const;

#ifdef RT_VALIDATION_ENABLED
	// Under strict validation, false when a BLAS that a TLAS of p_state references was freed, rebuilt or refit after
	// the TLAS was built, so the trace must be skipped. Call right before tracing.
	bool rtv_validate_trace(const RTViewportState *p_state);
#endif

	SceneShaderRaytracing *get_shader() const { return shader; }
	// SceneShaderRaytracing::compute_scene_elision_flags() plus RT_FLAG_SCENE_NO_MEDIA while no material bounds a medium,
	// without RT_FLAG_SCENE_NO_HAIR while one scatters light below its surface, and plus RT_FLAG_SCENE_NO_LOCAL_LIGHTS
	// while only directional lights and the sky light the view: the traced variants' spec-constant elision bits.
	uint32_t scene_elision_flags(const RenderDataRD *p_render_data, uint32_t p_rt_flags);

	// Whether to draw this frame raster because hit shaders of the view's materials are still being linked
	// (RTMaterialHold). Registers the materials it finds, so they compile while nothing is traced yet.
	bool holds_for_materials(const RenderDataRD *p_render_data, uint32_t p_rt_flags, RTMaterialHold &r_hold);

	// A frame that isn't traced: what the next trace would reuse from the last one (reservoirs, caustics, the light grid)
	// is no longer last frame's, and may be another scene's.
	void forget_last_trace(const RenderDataRD *p_render_data);

	RID get_bindless_uniform_set() const { return bindless_uniform_set; }
	BindlessBlock *get_bindless_block() const { return bindless_block; }
	RID get_mat_ubo_pool_buffer() const { return mat_ubo_pool_buffer; }
	// Storage buffer of RTMaterialTable; null before the first view was finalized.
	RID get_material_buffer() const { return material_table.get_buffer(); }

	~RenderRaytracing();
};

} // namespace RendererSceneRenderImplementation
