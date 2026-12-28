/**************************************************************************/
/*  rendering_rt_material_state.h                                         */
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

#include "core/typedefs.h"

#include <cstring>

// BaseMaterial3D state for the path tracer, packed into the PARAM_NAME material parameter.
struct RTBaseMaterialState {
	static constexpr const char *PARAM_NAME = "rt_base_material_state";

	uint32_t uv1_triplanar : 1;
	uint32_t uv1_world_triplanar : 1;
	uint32_t uv2_triplanar : 1;
	uint32_t uv2_world_triplanar : 1;
	uint32_t uv2_vertex_transform : 1;
	uint32_t proximity_fade : 1;
	uint32_t distance_fade_mode : 2; // BaseMaterial3D::DistanceFadeMode.
	uint32_t emission : 1;
	uint32_t emission_add : 1;
	uint32_t emission_on_uv2 : 1;
	uint32_t orm : 1;
	uint32_t ambient_occlusion : 1;
	uint32_t roughness_texture_channel : 3; // BaseMaterial3D::TextureChannel.
	uint32_t texture_filter : 3; // BaseMaterial3D::TextureFilter.
	uint32_t clearcoat : 1;
	uint32_t backlight : 1;
	uint32_t transmission : 1;
	uint32_t refraction : 1;
	uint32_t transmission_volume : 1; // Transmission with thin_walled off: the surface bounds a medium.
	uint32_t subsurface_scattering : 1;
	uint32_t subsurface_skin : 1; // FLAG_SUBSURFACE_MODE_SKIN.
	uint32_t hair : 1;
	uint32_t hair_melanin : 1; // BaseMaterial3D::HAIR_COLOR_MELANIN.
	uint32_t hair_direction : 2; // BaseMaterial3D::HairDirection.
	uint32_t hair_cards : 1;
	uint32_t wetness : 1;
	// Second word.
	uint32_t wetness_from_weather : 1; // BaseMaterial3D wetness_from_weather: wetness times the weather map's.
	uint32_t snow : 1; // BaseMaterial3D Snow.
	uint32_t snow_from_weather : 1; // BaseMaterial3D snow_from_weather: cover from SnowCover3D's snow map.
	uint32_t ground_deform_patch : 1; // BaseMaterial3D Ground Deform on GroundSurface3D's patch: turned-ground tint.
	uint32_t ground_deform_terrain : 1; // BaseMaterial3D Ground Deform off the patch: the ground's pore water only.
	uint32_t mud : 1; // BaseMaterial3D Mud: a vehicle's body mud from its instance uniforms (docs/ideas/mud.md, stage 3b).
	uint32_t wetness_canopy : 1; // BaseMaterial3D wetness_canopy: a leaf's intercepted water and beads (docs/ideas/rain.md).
	uint32_t snow_on_body : 1; // BaseMaterial3D snow_on_body: a moving body's own snow from instance uniform slot 12.
	uint32_t glaze : 1; // BaseMaterial3D glaze: clear ice from freezing rain, the rain map's alpha (docs/ideas/trees.md 5be).
	uint32_t normal_map : 1; // BaseMaterial3D normal_enabled: its texture_normal stays set when it is off.
	uint32_t wetness_moving : 1; // BaseMaterial3D wetness_moving: the slipstream and wiper from instance uniform slots 13 and 14.
	uint32_t wetness_standing_water : 1; // BaseMaterial3D wetness_standing_water: puddles in the relief (docs/ideas/rain.md).
	uint32_t ground_mud_clod : 1; // BaseMaterial3D ground_mud_clod: a clod in the mud scan and its ground's tint (GroundClods3D).
	uint32_t wetness_body : 1; // BaseMaterial3D wetness_body: a body's own water (rain, wading) from instance uniform slot 15.
	uint32_t albedo_from_vertex_color : 1; // BaseMaterial3D vertex_color_use_as_albedo.
	uint32_t vertex_color_srgb : 1; // BaseMaterial3D vertex_color_is_srgb.
	uint32_t unused : 16;

	RTBaseMaterialState() { std::memset(this, 0, sizeof(*this)); }

	int64_t encode() const {
		uint64_t packed;
		std::memcpy(&packed, this, sizeof(packed));
		return int64_t(packed);
	}

	static RTBaseMaterialState decode(int64_t p_packed) {
		RTBaseMaterialState state;
		const uint64_t packed = uint64_t(p_packed);
		std::memcpy(static_cast<void *>(&state), &packed, sizeof(packed));
		return state;
	}
};

static_assert(sizeof(RTBaseMaterialState) == sizeof(uint64_t), "RTBaseMaterialState must pack into 64 bits.");
