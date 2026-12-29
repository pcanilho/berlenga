/**************************************************************************/
/*  register_types.cpp                                                    */
/**************************************************************************/
/*                         This file is part of:                          */
/*                                BERLENGA                                */
/*                          https://berlenga.dev                          */
/**************************************************************************/
/* Copyright (c) 2026-present Paulo Canilho and Berlenga contributors.    */
/*                                                                        */
/* This Source Code Form is subject to the terms of the Mozilla Public    */
/* License, v. 2.0. If a copy of the MPL was not distributed with this    */
/* file, You can obtain one at https://mozilla.org/MPL/2.0/.              */
/*                                                                        */
/* Portions Copyright (c) 2014-present Godot Engine contributors (see     */
/* AUTHORS.md) and (c) 2007-2014 Juan Linietsky, Ariel Manzur, under the  */
/* MIT license in LICENSE.txt.                                            */
/**************************************************************************/

#include "register_types.h"

#include "climate_recipe.h"
#include "landscape_3d.h"
#include "terrain_breakline.h"
#include "terrain_sculpt_layer_3d.h"
#include "terrain_brush_3d.h"
#include "terrain_guide_3d.h"
#include "terrain_river_3d.h"
#include "terrain_data_map_3d.h"
#include "terrain_deformer_3d.h"
#include "terrain_generator_3d.h"

#include "core/config/project_settings.h"
#include "core/object/class_db.h"

void initialize_terrain_deform_module(ModuleInitializationLevel p_level) {
	if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE) {
		return;
	}
	GDREGISTER_CLASS(ClimateRecipe);
	GDREGISTER_CLASS(Landscape3D);
	GDREGISTER_CLASS(TerrainBreakline);
	GDREGISTER_CLASS(TerrainBrush3D);
	GDREGISTER_CLASS(TerrainSculptLayer3D);
	GDREGISTER_CLASS(TerrainRiver3D);
	GDREGISTER_CLASS(TerrainGuide3D);
	GDREGISTER_CLASS(TerrainDeformer3D);
	GDREGISTER_CLASS(TerrainDataMap3D);
	GDREGISTER_CLASS(TerrainGenerator3D);
	GDREGISTER_CLASS(TerrainVirtualTexture);
	// The ground material's runtime virtual texture (docs/ideas/terrain-virtual-texture.md): cache_pages per side of
	// the page atlas (256-texel pages), bake_budget pages baked a frame at most.
	GLOBAL_DEF("rendering/terrain/virtual_texture/enabled", true);
	// Read per frame: off, the shader reads no page and nothing bakes (the same shader: an A/B within one launch).
	GLOBAL_DEF("rendering/terrain/virtual_texture/reads", true);
	// Read per frame: the pages the colour pass asks for (GPU feedback, Forward+) lead; off, pages by distance only.
	GLOBAL_DEF("rendering/terrain/virtual_texture/feedback", true);
	// Read per frame: a pixel whose page is not in the cache reads the next coarser page if that one is, before it takes
	// the blend per pixel. Off, the blend.
	GLOBAL_DEF("rendering/terrain/virtual_texture/next_coarser", true);
	// Path-traced diffuse bounces read the next coarser resident page (down to the coarsest level) rather than the
	// blend per pixel when their own level is not resident. Read when the ground shader is built.
	GLOBAL_DEF("rendering/terrain/virtual_texture/bounce_coarser", true);
	// TerrainMaterial3D's feature switches (geology, dune tone, granule ripples, bare soil, face multiplanar) compiled
	// into its shader rather than read as uniforms. Read when the ground shader is built.
	GLOBAL_DEF("rendering/terrain/compiled_features", true);
	// TerrainMaterial3D's large loops (the relief's and rock detail's four height samples, Worley cells, the ledge
	// shadow) kept as loops ([[dont_unroll]]): the ground's fragment shader about a fifth smaller, against
	// instruction-cache misses. Off: the compiler may unroll them (A/B). Read when the ground shader is built.
	GLOBAL_DEF("rendering/terrain/material/compact_shader_loops", true);
	// TerrainMaterial3D's noise and its scree stones' cells read from one small table (2 MB) rather than hashed, eight times
	// a noise and 27 times a search. Off: hashed, as Compatibility always does. Read when the ground shader is built.
	GLOBAL_DEF("rendering/terrain/material/noise_from_table", true);
	// The near ground's cliff and bank relief (GroundSurface3D's patch): how far each vertex may move out before the relief
	// folds over itself is read from a small map of what the landscape worked out, rather than from eleven samples of the
	// relief a vertex in every pass. Read when the ground shader is built.
	GLOBAL_DEF("rendering/terrain/material/relief_scale_from_map", true);
	// Diagnostic only (frames lose detail): the path tracer's ground hit shader without the blend per pixel, to measure
	// what its registers cost. Read when the ground shader is built.
	GLOBAL_DEF("rendering/terrain/virtual_texture/pt_pages_only_test", false);
	// Raster: ground whose pages serve every pixel is drawn with a second shader, without the blend per pixel's code and
	// registers (Landscape3D picks it per tile from the page feedback).
	GLOBAL_DEF("rendering/terrain/virtual_texture/page_shader", true);
	// All of it, near the player too: every pixel in raster reads a page, a coarser one until its own is baked, and what no page
	// holds (stones, prints, mud, water) is drawn on top. Off: the pixels a page does not fit take the blend, told apart as
	// page_shader_split says.
	GLOBAL_DEF("rendering/terrain/virtual_texture/always_pages", true);
	// The path tracer's short camera hit lays snow itself; off, a snowy hit is traced again with the longer shader. Read when the
	// ground shader is built.
	GLOBAL_DEF("rendering/terrain/virtual_texture/short_hit_snow", true);
	// It also reads a coarser page itself where its own is not ready; off, such a hit is traced again too. Read as that one.
	GLOBAL_DEF("rendering/terrain/virtual_texture/short_hit_coarser", true);
	// The rest of the ground, with some pixels no page serves: that shader draws the pixels it can, the full one only the
	// others, told apart by a depth-only draw and the stencil. Off: the full one draws all of such a tile.
	GLOBAL_DEF("rendering/terrain/virtual_texture/page_shader_split", true);
	// Diagnostic only: that shader for all ground in view, whatever its pixels need (a page not held gives way to a coarser
	// one): the most it could save.
	GLOBAL_DEF("rendering/terrain/virtual_texture/raster_pages_only_test", false);
	// Diagnostic only: ground in view drawn plain grey: what its geometry and lighting cost without its shader.
	GLOBAL_DEF("rendering/terrain/virtual_texture/raster_flat_test", false);
	// Diagnostic only: parts left out of the page shader's code, one bit each, to time them by their absence: 1 snow, 2 prints,
	// mud and water, 4 rain and wetness, 8 grass tint, 16 crops, litter and far plants, 32 trails, frost and stones' feet, 64 sea
	// spray, 128 far cover and canopy, 256 scree stones in parallax, 512 ledges, 1024 sand glitter, 2048 the hills' shadow and
	// sky light, 4096 the ground detail's far grains. Read every frame; a change builds the shader again.
	GLOBAL_DEF(PropertyInfo(Variant::INT, "rendering/terrain/virtual_texture/raster_leave_out_test", PROPERTY_HINT_RANGE, "0,8191,1"), 0);
	// Path-traced bounces read pages only (coarser ones down to the coarsest), never the blend per pixel: in the bounce
	// hit groups (RAY_IS_PRIMARY false at compile time) the blend folds away. Read when the ground shader is built.
	GLOBAL_DEF("rendering/terrain/virtual_texture/bounce_pages_only", true);
	// The ground GroundSurface3D draws round a character reads pages too wherever nothing has marked it; off, all of it
	// takes the blend per pixel. Read when the ground shader is built.
	GLOBAL_DEF("rendering/terrain/virtual_texture/patch_pages", true);
	// Read per frame, raster: that ground's unmarked pixels are drawn with the page shader too, picked as page_shader_split does.
	GLOBAL_DEF("rendering/terrain/virtual_texture/patch_page_shader", false); // Slower on an RTX 4090 (docs/ideas/terrain-virtual-texture.md).
	// 30 x 30 = 900 slots, about 670 MB: the landscape bench's valley asks for about 490 pages at 1080p (99% of its pixels
	// for 360 of them), up to 1.8 times that at 1440p (docs/ideas/terrain-virtual-texture.md, "Cache size").
	GLOBAL_DEF(PropertyInfo(Variant::INT, "rendering/terrain/virtual_texture/cache_pages", PROPERTY_HINT_RANGE, "8,60,1"), 30);
	GLOBAL_DEF(PropertyInfo(Variant::INT, "rendering/terrain/virtual_texture/bake_budget", PROPERTY_HINT_RANGE, "1,64,1"), 16);
	// Read per frame, with always_pages: the bakes a frame once most of the view reads its page or the next coarser one.
	// A page is 0.68 ms on an RTX 4090 (24 Dec 2026), so 3 are 2 ms; bake_budget holds after a cut. 0: bake_budget always.
	GLOBAL_DEF(PropertyInfo(Variant::INT, "rendering/terrain/virtual_texture/bake_group_size", PROPERTY_HINT_RANGE, "1,4,1"), 4);
	GLOBAL_DEF(PropertyInfo(Variant::INT, "rendering/terrain/virtual_texture/steady_bake_budget", PROPERTY_HINT_RANGE, "0,64,1"), 3);
	// Phones: 16 x 16 = 256 slots, about 120 MB in the Mobile renderer's five atlases, for 720p of that valley (the pages go
	// with the pixels: some 220, 99% of them for 160), and few enough bakes that a frame keeps its time.
	GLOBAL_DEF("rendering/terrain/virtual_texture/cache_pages.mobile", 16);
	GLOBAL_DEF("rendering/terrain/virtual_texture/bake_budget.mobile", 4);
	// Pages compressed on the GPU as they bake: BC3 / BC5, 6 bytes a texel instead of 16; with the Mobile renderer 5 bytes,
	// ASTC and EAC where the GPU has no BC.
	GLOBAL_DEF("rendering/terrain/virtual_texture/compression", true);
	// Debug tint, read when the ground shader is built (start-up): Reasons, the ground read from the pages green and
	// why the rest keeps the blend per pixel; Slope, the steep faces kept per pixel by their slope band.
	GLOBAL_DEF(PropertyInfo(Variant::INT, "rendering/terrain/virtual_texture/debug_view", PROPERTY_HINT_ENUM, "Off,Reasons,Slope,Side"), 0);
	// Faces steeper than this keep the layer blend per pixel.
	// Faces that look more along x or z than up are paged in that axis's plane (side pages); off, faces past 50 degrees
	// keep the blend per pixel.
	GLOBAL_DEF("rendering/terrain/virtual_texture/side_pages", true);
	GLOBAL_DEF(PropertyInfo(Variant::FLOAT, "rendering/terrain/virtual_texture/max_slope", PROPERTY_HINT_RANGE, "10,90,1,suffix:\u00b0"), 90.0);
	// The world cache (world_cache.h): stage results kept on disk under a hash of their inputs.
	GLOBAL_DEF("world/cache/enabled", true);
	GLOBAL_DEF(PropertyInfo(Variant::STRING, "world/cache/path", PROPERTY_HINT_GLOBAL_DIR), "");
	// Landscape3D's stand map (worn trails, fresh rooting), declared so the terrain material compiles before it is
	// published (rect width 0 = none), whichever module registers first.
	const char *globals[4][2] = { { "terrain_stand_map", "sampler2D" }, { "terrain_stand_rect", "vec4" }, { "terrain_cliff_relief", "vec4" }, { "terrain_bank_relief", "vec4" } };
	for (int i = 0; i < 4; i++) {
		const String setting = String("shader_globals/") + globals[i][0];
		if (ProjectSettings::get_singleton()->has_setting(setting)) {
			continue;
		}
		Dictionary d;
		d["type"] = globals[i][1];
		d["value"] = String(globals[i][1]) == "vec4" ? Variant(Vector4()) : Variant("");
		GLOBAL_DEF(PropertyInfo(Variant::DICTIONARY, setting, PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), d);
	}
}

void uninitialize_terrain_deform_module(ModuleInitializationLevel p_level) {
}
